// The RSP span (rsp_span.h, docs/PROFILING.md "The RSP span"): libdragon's
// side of it. The bookkeeping is rsp_span_track.c (pure, host-tested). Cold
// code: three calls a frame and one SP interrupt more. Its state is one
// struct in .bss (no small data: nothing behind it in .sdata or .sbss moves)
// and its arithmetic integer (no float constants, D37).

#include "rsp_span.h"

#if ENGINE_RSP_SPAN

#include <libdragon.h>
#include <rspq_constants.h>

// rsp_span_track.h mirrors these so that it builds without libdragon
_Static_assert(RSP_SPAN_SP_HALTED == SP_STATUS_HALTED && RSP_SPAN_SP_SIG_SYNCFULL == SP_STATUS_SIG_RDPSYNCFULL &&
               RSP_SPAN_SP_SIG_SYNCPOINT == SP_STATUS_SIG_SYNCPOINT &&
               RSP_SPAN_SP_SIG_HIGHPRI == SP_STATUS_SIG_HIGHPRI_RUNNING &&
               RSP_SPAN_DP_TMEM_BUSY == DP_STATUS_TMEM_BUSY && RSP_SPAN_DP_PIPE_BUSY == DP_STATUS_PIPE_BUSY &&
               RSP_SPAN_DP_END_VALID == DP_STATUS_END_VALID,
               "rsp_span_track.h: libdragon's SP or DP status bits differ");

// libdragon internal (rspq.c): the id of the last syncpoint the RSP reached,
// counted by libdragon's SP handler (rspq_sp_interrupt). The RSP raises a
// syncpoint's interrupt only once that handler has cleared the previous
// one's signal (RSPQ_CMD_TEST_WRITE_STATUS), so every id gets an interrupt
extern volatile int __rspq_syncpoints_done[4];

// The moving averages keep 32 times their value: the profiler's ~32 frames
#define EMA_SHIFT 5

static struct {
    RspSpanTrack   track;
    RspSpanStats   stats;
    RspSpanWindow *window;              // the attached measurement window, or NULL
    uint16_t       recent[RSP_SPAN_RECENT];   // the last spans (µs), for the running maximum
    uint32_t       avg_q, lag_q, load_q;      // the moving averages, << EMA_SHIFT
    uint32_t       last_start;          // the previous frame's start (ticks): the load's period
    uint32_t       ticks_per_8us;       // the tick counter's rate (375 on the N64): 32-bit conversions
    int            start_mark;          // the start syncpoint of the frame being handed over, 0: none
    bool           initialised, disabled;
#if ENGINE_RSP_SAMPLER
    RspSamplerCounts sampler;
    timer_link_t  *timer;
#endif
} rs;

// The syncpoint the RSP has reached, from interrupt context: libdragon's
// count, plus the one whose interrupt is pending. This handler runs before
// libdragon's (a handler registered later runs first), so the syncpoint it is
// called for still has its signal set; after libdragon's, the count would
// include it and the signal be clear: either order gives the same id
static inline int32_t reached_now(uint32_t sp_status) {
    return (int32_t)((uint32_t)__rspq_syncpoints_done[0] + ((sp_status & SP_STATUS_SIG_SYNCPOINT) ? 1u : 0u));
}

static void sp_handler(void) {
    rsp_span_track_reached(&rs.track, reached_now(*SP_STATUS), TICKS_READ());
}

void rsp_span_init(void) {
    if (rs.initialised) return;
    rsp_span_track_init(&rs.track, __rspq_syncpoints_done[0]);
    rs.ticks_per_8us = (uint32_t)(8ull * TICKS_PER_SECOND / 1000000u);
    // With interrupts off: libdragon links the new list node in at the head
    // before it fills the node's fields, and an SP interrupt in between would
    // call through garbage or skip rspq's own handler (interrupt.c,
    // __register_callback; vi.c guards its own list the same way)
    disable_interrupts();
    register_SP_handler(sp_handler);
    enable_interrupts();
    rs.initialised = true;
}

// Ticks to µs in 32 bits (TICKS_TO_US divides in 64): exact below 11 s,
// saturating above
static uint32_t ticks_us(uint32_t ticks) {
    return ticks < 0x20000000u ? ticks * 8u / rs.ticks_per_8us : 0xFFFFFFFFu;
}

// A span or lag over 16.7 s (a stalled RSP) counts as that: the moving
// averages keep 32 times their value in 32 bits
#define US_MAX 0x00FFFFFFu
static uint32_t us_clamped(uint32_t ticks) {
    const uint32_t us = ticks_us(ticks);
    return us < US_MAX ? us : US_MAX;
}

static void add_span(const RspSpanFrame *f) {
    const uint32_t span = us_clamped(f->t_end - f->t_start);
    const int32_t lag_ticks = TICKS_DISTANCE(f->t_submit, f->t_start);
    const uint32_t lag = lag_ticks > 0 ? us_clamped((uint32_t)lag_ticks) : 0;
    RspSpanStats *s = &rs.stats;
    if (rs.window) rsp_span_window_add(rs.window, f, span, lag);
    rs.recent[s->frames & (RSP_SPAN_RECENT - 1)] = (uint16_t)(span > 0xFFFF ? 0xFFFF : span);
    if (s->frames == 0) {
        rs.avg_q = span << EMA_SHIFT;
        rs.lag_q = lag << EMA_SHIFT;
    } else {
        rs.avg_q += span - (rs.avg_q >> EMA_SHIFT);
        rs.lag_q += lag - (rs.lag_q >> EMA_SHIFT);
        const uint32_t period = us_clamped(f->t_start - rs.last_start);
        if (period) rs.load_q += (span * 100u + period / 2) / period - (rs.load_q >> EMA_SHIFT);
    }
    rs.last_start = f->t_start;
    s->last_us = span;
    if (span > s->peak_us) s->peak_us = span;
    s->frames++;
}

// The frames the RSP has finished since the last call, oldest first
static void collect(void) {
    const int32_t done = __rspq_syncpoints_done[0];
    RspSpanFrame f;
    RspSpanPop r;
    while ((r = rsp_span_track_pop(&rs.track, done, &f)) == RSP_SPAN_TIMED || r == RSP_SPAN_LOST) {
        if (r == RSP_SPAN_TIMED) {
            add_span(&f);
        } else {
            rs.stats.lost++;
            if (rs.window) rs.window->lost++;
        }
    }
    if (rs.track.dropped) {
        rs.stats.lost += rs.track.dropped;
        if (rs.window) rs.window->lost += rs.track.dropped;
        rs.track.dropped = 0;
    }
}

void rsp_span_frame_start(void) {
    rs.start_mark = 0;
    if (!rs.initialised) return;
    collect();
    if (rs.disabled) return;
    // Behind everything the CPU queued before the frame (its rdpq_attach, the
    // last frame's SYNC_FULL), right before the frame's own commands
    rs.start_mark = rspq_syncpoint_new();
}

void rsp_span_frame_end(int end_syncpoint, uint32_t serial) {
    if (!rs.start_mark) return;
    rsp_span_track_submit(&rs.track, rs.start_mark, end_syncpoint, serial, TICKS_READ());
    rs.start_mark = 0;
}

void rsp_span_set_enabled(bool on) { rs.disabled = !on; }

void engine_rsp_span(RspSpanStats *out) {
    *out = rs.stats;
    out->available = rs.stats.frames > 0;
    out->enabled = rs.initialised && !rs.disabled;
    out->avg_us = rs.avg_q >> EMA_SHIFT;
    out->lag_avg_us = rs.lag_q >> EMA_SHIFT;
    out->load_pct = rs.load_q >> EMA_SHIFT;
    const uint32_t have = rs.stats.frames < RSP_SPAN_RECENT ? rs.stats.frames : RSP_SPAN_RECENT;
    out->max_us = 0;
    for (uint32_t i = 0; i < have; i++)
        if (rs.recent[i] > out->max_us) out->max_us = rs.recent[i];
}

void engine_rsp_span_reset_peak(void) { rs.stats.peak_us = 0; }

void rsp_span_window_attach(RspSpanWindow *w) {
    if (w) rsp_span_window_reset(w);
    rs.window = w;
}

void rsp_span_window_get(const RspSpanWindow *w, RspSpanSummary *out) {
    // The wall time is a difference of the 32-bit tick counter: right for a
    // window up to 91.6 s long (a benchmark step is 5 s, a long one 31 s)
    const uint32_t wall = w->n ? (uint32_t)TICKS_TO_US((uint64_t)(uint32_t)(w->t_last_end - w->t_first_start)) : 0;
    rsp_span_window_summary(w, wall, out);
}

#if ENGINE_RSP_SAMPLER

static void sampler_tick(int ovfl) {
    (void)ovfl;
    const uint32_t sp = *SP_STATUS, dp = *DP_STATUS, cur = *DP_CURRENT, end = *DP_END;
    rsp_span_sampler_count(&rs.sampler, rsp_span_track_in_span(&rs.track, reached_now(sp)), sp, dp, cur, end);
}

bool rsp_span_sampler_start(int hz) {
    if (rs.timer) return true;
    if (hz <= 0) hz = RSP_SPAN_SAMPLER_HZ;
    // Reference-counted (the joypad module has started it already): paired
    // with the timer_close() in rsp_span_sampler_stop(). new_timer() asserts
    // when the heap is out rather than returning NULL
    timer_init();
    rs.timer = new_timer(TIMER_TICKS(1000000 / hz), TF_CONTINUOUS, sampler_tick);
    return true;
}

void rsp_span_sampler_stop(void) {
    if (!rs.timer) return;
    delete_timer(rs.timer);
    rs.timer = NULL;
    timer_close();
}

bool rsp_span_sampler_running(void) { return rs.timer != NULL; }

void rsp_span_sampler_reset(void) {
    disable_interrupts();
    rs.sampler = (RspSamplerCounts){0};
    enable_interrupts();
}

void rsp_span_sampler_get(RspSamplerCounts *out) {
    disable_interrupts();
    *out = rs.sampler;
    enable_interrupts();
}

#endif

#endif

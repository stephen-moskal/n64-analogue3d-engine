#ifndef RSP_SPAN_TRACK_H
#define RSP_SPAN_TRACK_H

/*
 * The RSP span's bookkeeping (Phase 4 T2): the pure part of rsp_span.h,
 * host-tested (tests/host/test_rsp_span.c). No libdragon here; rsp_span.c
 * makes the calls and owns the state. Integers only: the instrument adds no
 * float constant to the small-data section (D37).
 *
 * A frame's span is the time from the RSP reaching the frame's start mark (a
 * syncpoint queued right before the frame's commands) to the RSP reaching its
 * end mark (the syncpoint queued right after them). Three parties write:
 *   - the SP interrupt (rsp_span_track_reached): every syncpoint the RSP
 *     reaches, with the time, into a log keyed by the syncpoint's id;
 *   - the CPU when it hands a frame to the RSP (rsp_span_track_submit): the
 *     frame's two ids, its serial and the time;
 *   - the CPU once a frame (rsp_span_track_pop): the frames whose end mark
 *     the RSP has reached, oldest first, timed from the log.
 * The log is keyed by id, not written per frame, because the RSP may reach a
 * frame's start mark before the CPU has recorded the frame: it runs commands
 * as soon as they are in its queue, without waiting for a flush.
 *
 * Syncpoint ids are libdragon's: they count up from 1, one per
 * rspq_syncpoint_new(), and every comparison here is a signed difference, so
 * they may wrap.
 */

#include <stdbool.h>
#include <stdint.h>

// Frames between submission and collection: the frame queue keeps at most
// four in flight (engine.c, FRAME_QUEUES); one past it forgets the oldest
#define RSP_SPAN_MARKS   8
// Syncpoints kept with their time (a power of two). Each frame takes two,
// every engine_call_after_rdp() one more: a frame whose marks are overwritten
// before it is collected (a scene switch that frees 30 textures) is counted
// lost, never mistimed
#define RSP_SPAN_LOG     32
// Spans a measurement window keeps for its maximum and 99th percentile (a
// power of two; a benchmark step measures 240 frames)
#define RSP_SPAN_WINDOW  256
_Static_assert((RSP_SPAN_MARKS & (RSP_SPAN_MARKS - 1)) == 0 && (RSP_SPAN_LOG & (RSP_SPAN_LOG - 1)) == 0 &&
               (RSP_SPAN_WINDOW & (RSP_SPAN_WINDOW - 1)) == 0, "rsp_span_track.h: ring sizes are powers of two");

// a - b for syncpoint ids that may have wrapped (libdragon's own test,
// rspq_syncpoint_check): negative while a comes before b
static inline int32_t rsp_span_id_diff(int32_t a, int32_t b) { return (int32_t)((uint32_t)a - (uint32_t)b); }

typedef struct {
    int32_t  start_id, end_id;      // the frame's two syncpoints
    uint32_t serial;                // the frame (engine_frame_serial() of the frame that recorded it)
    uint32_t t_submit;              // ticks when the CPU handed it over
} RspSpanMark;

typedef struct {
    // Written by the SP interrupt only
    volatile int32_t  log_id[RSP_SPAN_LOG];
    volatile uint32_t log_t[RSP_SPAN_LOG];
    volatile int32_t  logged;       // the last id logged
    // Written by the CPU only; read by the sampler's interrupt too
    RspSpanMark       mark[RSP_SPAN_MARKS];
    volatile uint32_t head, tail;   // frames submitted, frames collected: [tail, head) are in flight
    uint32_t          dropped;      // frames forgotten because the ring was full
} RspSpanTrack;

typedef struct {
    uint32_t serial;
    uint32_t t_submit, t_start, t_end;   // ticks
} RspSpanFrame;

typedef enum {
    RSP_SPAN_EMPTY,     // no frame in flight
    RSP_SPAN_PENDING,   // the oldest frame's end mark is not reached yet
    RSP_SPAN_TIMED,     // *out holds the oldest frame, now collected
    RSP_SPAN_LOST,      // the oldest frame is done but its marks left the log: collected, not timed
} RspSpanPop;

// done: the last syncpoint id reached so far (libdragon's count)
void rsp_span_track_init(RspSpanTrack *t, int32_t done);
// Interrupt: the RSP has reached every syncpoint up to `reached`, at `now`
void rsp_span_track_reached(RspSpanTrack *t, int32_t reached, uint32_t now);
// CPU: a frame handed to the RSP (its start and end syncpoints)
void rsp_span_track_submit(RspSpanTrack *t, int32_t start_id, int32_t end_id, uint32_t serial, uint32_t now);
// CPU: the oldest frame in flight, given the last syncpoint reached
RspSpanPop rsp_span_track_pop(RspSpanTrack *t, int32_t done, RspSpanFrame *out);
// Whether the RSP is between a frame's start and end marks when it has
// reached syncpoint `done` (the sampler, in its interrupt)
bool rsp_span_track_in_span(const RspSpanTrack *t, int32_t done);

// ---- A measurement window: the spans of a benchmark step ----
// The caller owns the storage (548 bytes) and attaches it
// (rsp_span_window_attach()): the engine keeps none of it

typedef struct {
    uint16_t us[RSP_SPAN_WINDOW];   // the last spans, µs (saturating at 65535)
    uint32_t n;                     // spans added since the reset
    uint32_t lost;                  // frames lost since the reset
    uint64_t sum_us, lag_sum_us;
    uint32_t t_first_start, t_last_end;   // ticks: the window's wall time
} RspSpanWindow;

typedef struct {
    uint32_t n;             // spans measured
    uint32_t lost;          // frames not timed
    uint32_t avg_us;        // over every span since the reset
    uint32_t max_us;        // over the last RSP_SPAN_WINDOW spans
    uint32_t p99_us;        // exceeded by 1 % of the last RSP_SPAN_WINDOW spans (as frametime.h's p99)
    uint32_t lag_avg_us;    // a frame handed over until the RSP starts it, averaged
    uint32_t busy_permille; // spans' sum over the wall time from the first start to the last end
} RspSpanSummary;

void rsp_span_window_reset(RspSpanWindow *w);
void rsp_span_window_add(RspSpanWindow *w, const RspSpanFrame *f, uint32_t span_us, uint32_t lag_us);
// wall_us: the window's wall time (t_last_end - t_first_start) in µs
void rsp_span_window_summary(const RspSpanWindow *w, uint32_t wall_us, RspSpanSummary *out);

// ---- The status sampler's accounting (rsp_span.h, ENGINE_RSP_SAMPLER) ----

// The SP_STATUS and DP_STATUS bits the classification reads, mirrored from
// libdragon so this file builds without it (rsp_span.c checks them)
#define RSP_SPAN_SP_HALTED        (1u << 0)     // SP_STATUS_HALTED: the RSP has nothing to run
#define RSP_SPAN_SP_SIG_SYNCFULL  (1u << 8)     // SIG1, rspq's SIG_RDPSYNCFULL: a SYNC_FULL not yet done
#define RSP_SPAN_SP_SIG_SYNCPOINT (1u << 9)     // SIG2, rspq's SIG_SYNCPOINT: a syncpoint not yet acknowledged
#define RSP_SPAN_SP_SIG_HIGHPRI   (1u << 10)    // SIG3, rspq's SIG_HIGHPRI_RUNNING: the high-priority queue runs
#define RSP_SPAN_DP_TMEM_BUSY     (1u << 4)     // DP_STATUS_TMEM_BUSY: a texture load (the pipeline may be idle)
#define RSP_SPAN_DP_PIPE_BUSY     (1u << 5)     // DP_STATUS_PIPE_BUSY
#define RSP_SPAN_DP_END_VALID     (1u << 9)     // DP_STATUS_END_VALID: a second buffer waits behind the current one

typedef enum {
    RSP_SAMPLE_IDLE,        // halted: nothing to run
    RSP_SAMPLE_AUDIO,       // in the high-priority queue (the audio mixer), running or halted waiting for the
                            // CPU to write the rest of the job
    RSP_SAMPLE_ALONE,       // running, the RDP idle with nothing queued: the RSP alone is the frame's path
    RSP_SAMPLE_WITH_RDP,    // running while the RDP draws, loads TMEM or has commands queued: overlapped, or
                            // waiting on it
    RSP_SAMPLE_CLASSES
} RspSampleClass;

typedef struct {
    uint32_t samples;
    uint32_t in_span[RSP_SAMPLE_CLASSES];   // taken while a frame's span was open
    uint32_t outside[RSP_SAMPLE_CLASSES];   // while none was
    uint32_t rdp_full;          // in a span, running, a second RDP buffer pending: the RSP a buffer ahead
    // In a span, running, SIG_RDPSYNCFULL set: a SYNC_FULL sent whose DP
    // interrupt the CPU has not acknowledged yet (the RDP has not finished up
    // to it). Not libdragon's hold flag (RDPQ_SYNCFULL_ONGOING, which lives in
    // DMEM). With the engine's Z clear (rdpq_fence()) it marks the RSP waiting
    // at the frame's start: for the previous frame's SYNC_FULL, then for its
    // own fence to finish on the RDP (docs/PROFILING.md, "The RSP span")
    uint32_t syncfull_pending;
    uint32_t rdp_busy;          // any time: the RDP drawing, loading TMEM or with commands queued
} RspSamplerCounts;

RspSampleClass rsp_span_classify(uint32_t sp_status, uint32_t dp_status, uint32_t dp_current, uint32_t dp_end);
void rsp_span_sampler_count(RspSamplerCounts *c, bool in_span, uint32_t sp_status, uint32_t dp_status,
                            uint32_t dp_current, uint32_t dp_end);

#endif

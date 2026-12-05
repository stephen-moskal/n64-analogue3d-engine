#ifndef ENGINE_RSP_SPAN_H
#define ENGINE_RSP_SPAN_H

/*
 * RSP time per frame: the RSP span (Phase 4 T2; docs/PROFILING.md, "The RSP
 * span"). A frame runs on three clocks: the CPU's work (the profiler), the
 * RDP's busy time (its hardware counters, profiler.h) and the RSP's time,
 * measured here, because libdragon's RSP profiler cannot be built at this pin.
 *
 * How: the engine queues a syncpoint right before each frame's commands, and
 * the frame queue already queues one right after them (engine.c). The RSP
 * raises an SP interrupt at each; this module's SP handler, run beside
 * libdragon's own, takes the time. A frame's span is the time from its start
 * mark to its end mark: how long the RSP took to run the frame's commands,
 * whatever the CPU did meanwhile. Frames queued ahead are measured one by one
 * and credited to the frame that recorded them; consecutive spans may abut.
 *
 * What a span includes. On the console it is, to within 0.2 ms, the RSP's
 * time before the RDP gets the frame's first command plus the RDP's busy
 * time: the frame's cost beside the CPU, not the RSP's work alone
 * (docs/RENDER_PATHS.md section 3; docs/BENCHMARKS.md "Phase 4 - T2"):
 *   - the RSP's work before the first release: after a SYNC_FULL (the end of
 *     the frame before, and the fence in this frame's Z clear) libdragon's RSP
 *     code keeps writing RDP commands but hands none to the RDP until its
 *     next RDP buffer switch (the current 64 KB buffer is full, or a block
 *     with RDP commands of its own runs) or the next SYNC_FULL: 2.3-2.7 ms a
 *     frame for sun-lit Tiny3D geometry, 5.2 ms with four point lights;
 *   - then the RDP's busy time: the RSP waits on the RDP at later buffer
 *     switches, and the span ends about when the RDP does;
 *   - the wait at the frame's start, small (0.23-0.31 ms): the Z clear's
 *     rdpq_fence() is a SYNC_FULL, which waits until the previous frame's
 *     SYNC_FULL is done on the RDP (and the last syncpoint acknowledged), then
 *     a wait for the RDP to go idle;
 *   - the audio mixer's high-priority jobs that land inside the frame (not
 *     while the RSP spins in the fence: those wait checks no high priority);
 *   - the CPU's interrupt latency at both marks, and at the fence, which waits
 *     for the start mark's interrupt to be acknowledged (a few µs; far more
 *     with the RDP validator on, which validates with interrupts off: D18).
 * The status sampler (ENGINE_RSP_SAMPLER, a benchmark build's option) splits
 * the span into the RSP running alone, running while the RDP has work
 * (overlapped, or waiting on it), the audio mixer and idle, and counts the
 * running samples taken with a SYNC_FULL pending: the wait at the fence.
 *
 * Measured only with the frame queue on (engine_set_frame_queue(), the
 * default): without it a frame's commands reach the RSP while the CPU is
 * still drawing, and the time between two marks would be the CPU's.
 *
 * Built into debug builds; release builds leave it out unless a game asks for
 * it with -DENGINE_RSP_SPAN=1 in its CFLAGS (its game.mk) and a clean build.
 * Without it every call below is an empty inline, engine_rsp_span() reports
 * available = false, and nothing is linked.
 *
 *   RspSpanStats s;
 *   engine_rsp_span(&s);
 *   if (s.available && s.max_us > 13333) ...   // over 80 % of a 60 FPS frame
 */

#include <stdbool.h>
#include <stdint.h>
#include "rsp_span_track.h"

#ifndef ENGINE_RSP_SPAN
#if defined(ENGINE_DEBUG) && ENGINE_DEBUG
#define ENGINE_RSP_SPAN 1
#else
#define ENGINE_RSP_SPAN 0
#endif
#endif

// The status sampler: a timer interrupt that reads SP_STATUS and DP_STATUS.
// Compiled only where asked for (the Makefile sets it for a boot benchmark
// that runs Bench = T3D): it links libdragon's timer code where a game's
// build would not, and each sample costs the CPU an interrupt
#ifndef ENGINE_RSP_SAMPLER
#define ENGINE_RSP_SAMPLER 0
#endif
// Its default rate: one sample every 250 µs, about 67 per frame at 60 FPS
#ifndef RSP_SPAN_SAMPLER_HZ
#define RSP_SPAN_SAMPLER_HZ 4000
#endif
// Spans the running maximum is taken over (RspSpanStats.max_us)
#define RSP_SPAN_RECENT 32

typedef struct {
    bool     available;     // built in, and at least one frame measured
    bool     enabled;       // the marks are queued (rsp_span_set_enabled)
    uint32_t frames;        // frames measured since boot
    uint32_t lost;          // frames handed over but not timed (their marks overwritten, the ring full)
    uint32_t last_us;       // the span of the frame measured last
    uint32_t avg_us;        // moving average over ~32 frames (as the profiler's slots)
    uint32_t max_us;        // the longest of the last RSP_SPAN_RECENT spans
    uint32_t peak_us;       // the longest since boot or engine_rsp_span_reset_peak()
    uint32_t lag_avg_us;    // moving average: a frame handed over until the RSP starts it
    uint32_t load_pct;      // moving average: a span over the time from its frame's start to the next one's
} RspSpanStats;

#if ENGINE_RSP_SPAN

// --- For a game: the RSP clock ---
void engine_rsp_span(RspSpanStats *out);
void engine_rsp_span_reset_peak(void);

// --- Measurement windows (a benchmark step) ---
// Every span measured from now on also goes into *w (reset here), until
// another window or NULL is attached. The caller owns the storage; detach it
// before freeing it. Its busy share needs a window under 91.6 s (the tick
// counter's 32 bits); its average and counts have no limit
void rsp_span_window_attach(RspSpanWindow *w);
void rsp_span_window_get(const RspSpanWindow *w, RspSpanSummary *out);

// --- On or off at run time (an A/B of the instrument's own cost) ---
void rsp_span_set_enabled(bool on);

// --- The engine's calls (engine.c) ---
void rsp_span_init(void);                   // after rdpq_init(): the SP handler
void rsp_span_frame_start(void);            // a frame's queue is about to run: the start mark
void rsp_span_frame_end(int end_syncpoint, uint32_t serial);   // the end mark queued after it

#else

static inline void engine_rsp_span(RspSpanStats *out) { *out = (RspSpanStats){0}; }
static inline void engine_rsp_span_reset_peak(void) {}
static inline void rsp_span_window_attach(RspSpanWindow *w) { (void)w; }
static inline void rsp_span_window_get(const RspSpanWindow *w, RspSpanSummary *out) {
    (void)w;
    *out = (RspSpanSummary){0};
}
static inline void rsp_span_set_enabled(bool on) { (void)on; }
static inline void rsp_span_init(void) {}
static inline void rsp_span_frame_start(void) {}
static inline void rsp_span_frame_end(int end_syncpoint, uint32_t serial) { (void)end_syncpoint; (void)serial; }

#endif

#if ENGINE_RSP_SPAN && ENGINE_RSP_SAMPLER

// --- The status sampler (benchmarks; off until started) ---
// A timer interrupt at `hz` (0: RSP_SPAN_SAMPLER_HZ) reads SP_STATUS and
// DP_STATUS and counts what the RSP does, inside frames' spans and outside
// them (RspSampleClass, rsp_span_track.h). Counts accumulate until reset
bool rsp_span_sampler_start(int hz);
void rsp_span_sampler_stop(void);
bool rsp_span_sampler_running(void);
void rsp_span_sampler_reset(void);
void rsp_span_sampler_get(RspSamplerCounts *out);

#else

static inline bool rsp_span_sampler_start(int hz) { (void)hz; return false; }
static inline void rsp_span_sampler_stop(void) {}
static inline bool rsp_span_sampler_running(void) { return false; }
static inline void rsp_span_sampler_reset(void) {}
static inline void rsp_span_sampler_get(RspSamplerCounts *out) { *out = (RspSamplerCounts){0}; }

#endif

#endif

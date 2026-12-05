#include "test.h"
#include "engine/rsp_span_track.h"
#include <string.h>

// The RSP span's bookkeeping (Phase 4 T2, src/engine/rsp_span_track.h): the
// syncpoint log the SP interrupt writes, the frames the CPU hands over and
// collects, frames queued ahead whose spans abut, lost marks, the window's
// statistics and the sampler's classification.

// One frame: its start and end syncpoints reached at t0 and t1
static void reach(RspSpanTrack *t, int32_t id, uint32_t now) { rsp_span_track_reached(t, id, now); }

static void test_one_frame(void) {
    RspSpanTrack t;
    RspSpanFrame f;
    rsp_span_track_init(&t, 10);
    CHECK(rsp_span_track_pop(&t, 10, &f) == RSP_SPAN_EMPTY);
    rsp_span_track_submit(&t, 11, 12, 1, 1000);
    CHECK(rsp_span_track_pop(&t, 10, &f) == RSP_SPAN_PENDING);
    reach(&t, 11, 1100);
    CHECK(rsp_span_track_in_span(&t, 11));
    CHECK(!rsp_span_track_in_span(&t, 10));
    CHECK(rsp_span_track_pop(&t, 11, &f) == RSP_SPAN_PENDING);
    reach(&t, 12, 1500);
    CHECK(!rsp_span_track_in_span(&t, 12));
    CHECK(rsp_span_track_pop(&t, 12, &f) == RSP_SPAN_TIMED);
    CHECK(f.serial == 1 && f.t_submit == 1000 && f.t_start == 1100 && f.t_end == 1500);
    CHECK(rsp_span_track_pop(&t, 12, &f) == RSP_SPAN_EMPTY);
}

// The RSP reaches the start mark before the CPU records the frame: the log
// keeps the time by id
static void test_start_before_submit(void) {
    RspSpanTrack t;
    RspSpanFrame f;
    rsp_span_track_init(&t, 0);
    reach(&t, 1, 200);
    rsp_span_track_submit(&t, 1, 2, 7, 150);
    reach(&t, 2, 900);
    CHECK(rsp_span_track_pop(&t, 2, &f) == RSP_SPAN_TIMED);
    CHECK(f.t_start == 200 && f.t_end == 900 && f.serial == 7);
}

// Frames queued ahead: three in flight, other syncpoints between them (the
// deferred calls'), spans that abut; each is credited to its own frame
static void test_queued_ahead(void) {
    RspSpanTrack t;
    RspSpanFrame f;
    rsp_span_track_init(&t, 100);
    rsp_span_track_submit(&t, 101, 102, 1, 0);
    rsp_span_track_submit(&t, 104, 105, 2, 50);          // 103: a deferred call's syncpoint
    rsp_span_track_submit(&t, 106, 107, 3, 60);
    reach(&t, 101, 100);
    reach(&t, 102, 300);
    reach(&t, 103, 300);
    reach(&t, 104, 300);                                 // abuts the first
    CHECK(rsp_span_track_in_span(&t, 104));
    CHECK(!rsp_span_track_in_span(&t, 103));
    CHECK(rsp_span_track_pop(&t, 104, &f) == RSP_SPAN_TIMED && f.serial == 1 && f.t_end - f.t_start == 200);
    CHECK(rsp_span_track_pop(&t, 104, &f) == RSP_SPAN_PENDING);
    reach(&t, 105, 700);
    reach(&t, 106, 710);
    reach(&t, 107, 800);
    CHECK(rsp_span_track_pop(&t, 107, &f) == RSP_SPAN_TIMED && f.serial == 2 && f.t_start == 300 && f.t_end == 700);
    CHECK(rsp_span_track_pop(&t, 107, &f) == RSP_SPAN_TIMED && f.serial == 3 && f.t_end - f.t_start == 90);
    CHECK(rsp_span_track_pop(&t, 107, &f) == RSP_SPAN_EMPTY);
}

// Interrupts off for a while: several ids reached at once get the time they
// are seen at; a repeated or older id changes nothing
static void test_coalesced(void) {
    RspSpanTrack t;
    RspSpanFrame f;
    rsp_span_track_init(&t, 5);
    rsp_span_track_submit(&t, 6, 8, 1, 0);
    reach(&t, 8, 400);
    reach(&t, 8, 999);
    reach(&t, 7, 999);
    CHECK(rsp_span_track_pop(&t, 8, &f) == RSP_SPAN_TIMED && f.t_start == 400 && f.t_end == 400);
}

// More syncpoints than the log holds before the frame is collected: lost,
// not mistimed; a ring over-full forgets the oldest frame
static void test_lost(void) {
    RspSpanTrack t;
    RspSpanFrame f;
    rsp_span_track_init(&t, 0);
    rsp_span_track_submit(&t, 1, 2, 1, 0);
    for (int32_t id = 1; id <= 2 + RSP_SPAN_LOG; id++) reach(&t, id, (uint32_t)id * 10);
    CHECK(rsp_span_track_pop(&t, 2 + RSP_SPAN_LOG, &f) == RSP_SPAN_LOST);
    CHECK(rsp_span_track_pop(&t, 2 + RSP_SPAN_LOG, &f) == RSP_SPAN_EMPTY);

    rsp_span_track_init(&t, 0);
    for (int i = 0; i < RSP_SPAN_MARKS + 2; i++) rsp_span_track_submit(&t, 2 * i + 1, 2 * i + 2, (uint32_t)i, 0);
    CHECK(t.dropped == 2);
    for (int32_t id = 1; id <= 2 * (RSP_SPAN_MARKS + 2); id++) reach(&t, id, (uint32_t)id);
    CHECK(rsp_span_track_pop(&t, 2 * (RSP_SPAN_MARKS + 2), &f) == RSP_SPAN_TIMED && f.serial == 2);
}

// Syncpoint ids wrap: every comparison is a signed difference
static void test_wrap(void) {
    RspSpanTrack t;
    RspSpanFrame f;
    rsp_span_track_init(&t, 0x7FFFFFFE);
    const int32_t a = 0x7FFFFFFF, b = (int32_t)0x80000000u;
    rsp_span_track_submit(&t, a, b, 9, 0);
    reach(&t, a, 10);
    CHECK(rsp_span_track_in_span(&t, a));
    CHECK(rsp_span_track_pop(&t, a, &f) == RSP_SPAN_PENDING);
    reach(&t, b, 30);
    CHECK(rsp_span_track_pop(&t, b, &f) == RSP_SPAN_TIMED && f.t_end - f.t_start == 20);
}

static void test_window(void) {
    RspSpanWindow w;
    RspSpanSummary s;
    rsp_span_window_reset(&w);
    rsp_span_window_summary(&w, 0, &s);
    CHECK(s.n == 0 && s.avg_us == 0 && s.p99_us == 0);
    // 240 spans of 1000 µs, the slowest three 9000, 8000, 7000: p99 is the
    // third largest (index 240 / 100 = 2 in descending order, frametime.c's)
    RspSpanFrame f = {0};
    for (int i = 0; i < 240; i++) {
        uint32_t us = i == 10 ? 9000 : i == 20 ? 8000 : i == 30 ? 7000 : 1000;
        f.t_start = (uint32_t)i * 2000;
        f.t_end = f.t_start + us;
        rsp_span_window_add(&w, &f, us, 50);
    }
    rsp_span_window_summary(&w, 239 * 2000 + 1000, &s);
    CHECK(s.n == 240 && s.max_us == 9000 && s.p99_us == 7000);
    CHECK(s.avg_us == (237 * 1000 + 24000 + 120) / 240);
    CHECK(s.lag_avg_us == 50);
    CHECK(s.busy_permille == 545);              // 261,000 µs of spans in 479,000 µs
    // Under 100 spans the 99th percentile is the maximum; a span over 16 bits saturates
    rsp_span_window_reset(&w);
    rsp_span_window_add(&w, &f, 70000, 0);
    rsp_span_window_add(&w, &f, 100, 0);
    rsp_span_window_summary(&w, 0, &s);
    CHECK(s.max_us == 0xFFFF && s.p99_us == 0xFFFF && s.busy_permille == 0);
}

static void test_classify(void) {
    const uint32_t halted = RSP_SPAN_SP_HALTED, highpri = RSP_SPAN_SP_SIG_HIGHPRI;
    CHECK(rsp_span_classify(halted, 0, 0, 0) == RSP_SAMPLE_IDLE);
    CHECK(rsp_span_classify(halted, RSP_SPAN_DP_PIPE_BUSY, 0, 8) == RSP_SAMPLE_IDLE);
    CHECK(rsp_span_classify(highpri, 0, 0, 0) == RSP_SAMPLE_AUDIO);
    // Halted inside an open mixer job: waiting for the CPU to write the rest of it
    CHECK(rsp_span_classify(halted | highpri, RSP_SPAN_DP_PIPE_BUSY, 0, 8) == RSP_SAMPLE_AUDIO);
    CHECK(rsp_span_classify(0, 0, 0x100, 0x100) == RSP_SAMPLE_ALONE);
    CHECK(rsp_span_classify(0, 0, 0x1000100, 0x2000100) == RSP_SAMPLE_ALONE);   // only the low 24 bits count
    CHECK(rsp_span_classify(0, RSP_SPAN_DP_PIPE_BUSY, 0x100, 0x100) == RSP_SAMPLE_WITH_RDP);
    CHECK(rsp_span_classify(0, 0, 0x100, 0x180) == RSP_SAMPLE_WITH_RDP);
    CHECK(rsp_span_classify(0, RSP_SPAN_DP_END_VALID, 0x100, 0x100) == RSP_SAMPLE_WITH_RDP);
    // A texture load handed over last: the pipeline idle, nothing left, TMEM busy
    CHECK(rsp_span_classify(0, RSP_SPAN_DP_TMEM_BUSY, 0x100, 0x100) == RSP_SAMPLE_WITH_RDP);

    RspSamplerCounts c;
    memset(&c, 0, sizeof(c));
    rsp_span_sampler_count(&c, true, RSP_SPAN_SP_SIG_SYNCFULL, RSP_SPAN_DP_END_VALID, 0, 0);
    rsp_span_sampler_count(&c, true, 0, 0, 4, 4);
    rsp_span_sampler_count(&c, false, halted, RSP_SPAN_DP_PIPE_BUSY, 4, 4);
    rsp_span_sampler_count(&c, true, highpri | RSP_SPAN_SP_SIG_SYNCFULL, RSP_SPAN_DP_END_VALID, 0, 0);
    CHECK(c.samples == 4);
    CHECK(c.in_span[RSP_SAMPLE_WITH_RDP] == 1 && c.in_span[RSP_SAMPLE_ALONE] == 1 && c.in_span[RSP_SAMPLE_AUDIO] == 1);
    CHECK(c.outside[RSP_SAMPLE_IDLE] == 1);
    CHECK(c.rdp_full == 1 && c.syncfull_pending == 1);     // the audio sample counts in neither
    CHECK(c.rdp_busy == 3);
    rsp_span_sampler_count(&c, false, halted, RSP_SPAN_DP_TMEM_BUSY, 4, 4);
    CHECK(c.rdp_busy == 4);
}

void run_rsp_span_tests(void) {
    RUN_TEST(test_one_frame);
    RUN_TEST(test_start_before_submit);
    RUN_TEST(test_queued_ahead);
    RUN_TEST(test_coalesced);
    RUN_TEST(test_lost);
    RUN_TEST(test_wrap);
    RUN_TEST(test_window);
    RUN_TEST(test_classify);
}

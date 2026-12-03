#include "test.h"
#include "engine/frame_rate.h"

// The frame-rate cap's arithmetic (F33, src/engine/frame_rate.h): which caps
// engine_set_fps_limit() accepts, the budget engine_frame_budget_ms() keeps,
// and the vblanks frametime.c judges a presented frame against.

static void test_rate(void) {
    CHECK(frame_rate_hz(59.826f, 60) == 60);                // NTSC, measured
    CHECK(frame_rate_hz(50.0f, 60) == 50);                  // PAL
    CHECK(frame_rate_hz(0.0f, 60) == 60);                   // before display_init()
    CHECK(frame_rate_hz(0.5f, 60) == 60);
}

static void test_caps(void) {
    static const int ntsc_ok[] = {0, 1, 2, 3, 4, 5, 6, 10, 12, 15, 20, 30, 60};
    for (unsigned i = 0; i < sizeof(ntsc_ok) / sizeof(ntsc_ok[0]); i++) CHECK(frame_rate_cap_valid(ntsc_ok[i], 60));
    static const int ntsc_bad[] = {-1, 7, 8, 9, 24, 25, 40, 45, 50, 59, 61, 120};
    for (unsigned i = 0; i < sizeof(ntsc_bad) / sizeof(ntsc_bad[0]); i++) CHECK(!frame_rate_cap_valid(ntsc_bad[i], 60));
    CHECK(frame_rate_cap_valid(25, 50) && frame_rate_cap_valid(10, 50) && frame_rate_cap_valid(50, 50));
    CHECK(!frame_rate_cap_valid(30, 50) && !frame_rate_cap_valid(20, 50) && !frame_rate_cap_valid(60, 50));
    CHECK(frame_rate_cap_valid(0, 0) && !frame_rate_cap_valid(30, 0));   // no rate known: only "none"
}

static void test_budget(void) {
    CHECK_NEAR(frame_rate_budget_ms(0, 60), 1000.0 / 60, 1e-4);
    CHECK_NEAR(frame_rate_budget_ms(30, 60), 1000.0 / 30, 1e-4);
    CHECK_NEAR(frame_rate_budget_ms(20, 60), 50.0, 1e-4);    // was 16.67 before F33
    CHECK_NEAR(frame_rate_budget_ms(0, 50), 20.0, 1e-4);     // PAL without a cap
    CHECK_NEAR(frame_rate_budget_ms(25, 50), 40.0, 1e-4);
    CHECK(frame_rate_budget_ms(0, 0) == 0.0f);
}

// Each accepted cap is a whole number of vblanks, and the budget gives it back
static void test_target_vblanks(void) {
    static const int hzs[] = {50, 60};
    for (int h = 0; h < 2; h++) {
        int hz = hzs[h];
        for (int fps = 0; fps <= hz; fps++) {
            if (!frame_rate_cap_valid(fps, hz)) continue;
            int want = fps ? hz / fps : 1;
            CHECK(frame_rate_target_vblanks(frame_rate_budget_ms(fps, hz), hz) == want);
        }
    }
    CHECK(frame_rate_target_vblanks(16.67f, 60) == 1 && frame_rate_target_vblanks(33.33f, 60) == 2);   // rounded
    CHECK(frame_rate_target_vblanks(0.0f, 60) == 1);                                                    // at least 1
}

void run_frame_rate_tests(void) {
    RUN_TEST(test_rate);
    RUN_TEST(test_caps);
    RUN_TEST(test_budget);
    RUN_TEST(test_target_vblanks);
}

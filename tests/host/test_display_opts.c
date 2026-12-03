#include <string.h>
#include "test.h"
#include "engine/display_opts.h"

// The display options (src/engine/display_opts.c, Phase 3 S11a): what each
// choice asks of libdragon, the VI_CTRL bits that gives at 16 bpp, and the
// tracker that follows a change until the VI shows it.

// libdragon's presets at 16 bpp (display.c, apply_display_vi_config)
static void test_presets(void) {
    CHECK(display_filter_preset(DISPLAY_FILTER_OFF) == DISPLAY_LD_FILTERS_DISABLED);
    CHECK(display_filter_preset(DISPLAY_FILTER_BILINEAR) == DISPLAY_LD_FILTERS_RESAMPLE);
    CHECK(display_filter_preset(DISPLAY_FILTER_AA) == DISPLAY_LD_FILTERS_RESAMPLE_ANTIALIAS);
    CHECK(display_filter_preset(DISPLAY_FILTER_AA_DEDITHER) == DISPLAY_LD_FILTERS_RESAMPLE_ANTIALIAS_DEDITHER);
    // FILTERS_DEDITHER asserts at 320 pixels: no choice asks for it
    for (int f = 0; f < DISPLAY_FILTER_COUNT; f++)
        CHECK(display_filter_preset((DisplayFilter)f) != DISPLAY_LD_FILTERS_DEDITHER);

    // The hardware's bits: gamma 0x8, its dither 0x4 (libultra's
    // VI_CTRL_GAMMA_ON / VI_CTRL_GAMMA_DITHER_ON). Not libdragon's GAMMA_CORRECT
    // (0x4 at this pin): On must turn the gamma correction on
    CHECK(display_gamma_bits(DISPLAY_GAMMA_OFF) == 0);
    CHECK(display_gamma_bits(DISPLAY_GAMMA_ON) == 0x8);
    CHECK(display_gamma_bits(DISPLAY_GAMMA_DITHER) == 0xC);
    for (int g = 0; g < DISPLAY_GAMMA_COUNT; g++)            // within vi_set_gamma()'s mask
        CHECK((display_gamma_bits((DisplayGamma)g) & ~DISPLAY_CTRL_GAMMA_BITS) == 0);

    // The boot default is what engine_init() passed to display_init() before S11a
    CHECK(display_filter_preset(DISPLAY_FILTER_DEFAULT) == DISPLAY_LD_FILTERS_RESAMPLE);
    CHECK(display_gamma_bits(DISPLAY_GAMMA_DEFAULT) == 0);

    // Out of range: the defaults'
    CHECK(display_filter_preset((DisplayFilter)DISPLAY_FILTER_COUNT) == DISPLAY_LD_FILTERS_RESAMPLE);
    CHECK(display_gamma_bits((DisplayGamma)DISPLAY_GAMMA_COUNT) == 0);
}

// The VI_CTRL bits of every combination: the AA mode, divot and dedither of
// the filter, the gamma bits, nothing outside the mask
static void test_ctrl_bits(void) {
    CHECK(display_ctrl_bits(DISPLAY_FILTER_OFF, DISPLAY_GAMMA_OFF) == DISPLAY_CTRL_AA_NONE);
    CHECK(display_ctrl_bits(DISPLAY_FILTER_BILINEAR, DISPLAY_GAMMA_OFF) == DISPLAY_CTRL_AA_RESAMPLE);
    CHECK(display_ctrl_bits(DISPLAY_FILTER_AA, DISPLAY_GAMMA_OFF) ==
          (DISPLAY_CTRL_AA_FETCH_ALWAYS | DISPLAY_CTRL_DIVOT));
    CHECK(display_ctrl_bits(DISPLAY_FILTER_AA_DEDITHER, DISPLAY_GAMMA_OFF) ==
          (DISPLAY_CTRL_AA_FETCH_ALWAYS | DISPLAY_CTRL_DIVOT | DISPLAY_CTRL_DEDITHER));
    CHECK(display_ctrl_bits(DISPLAY_FILTER_BILINEAR, DISPLAY_GAMMA_ON) ==
          (DISPLAY_CTRL_AA_RESAMPLE | DISPLAY_CTRL_GAMMA));
    CHECK(display_ctrl_bits(DISPLAY_FILTER_OFF, DISPLAY_GAMMA_DITHER) ==
          (DISPLAY_CTRL_AA_NONE | DISPLAY_CTRL_GAMMA | DISPLAY_CTRL_GAMMA_DITHER));
    // The VI_CTRL values in hex, as the DISPLAY rows print them
    CHECK(display_ctrl_bits(DISPLAY_FILTER_BILINEAR, DISPLAY_GAMMA_OFF) == 0x00200);
    CHECK(display_ctrl_bits(DISPLAY_FILTER_BILINEAR, DISPLAY_GAMMA_ON) == 0x00208);
    CHECK(display_ctrl_bits(DISPLAY_FILTER_OFF, DISPLAY_GAMMA_OFF) == 0x00300);
    CHECK(display_ctrl_bits(DISPLAY_FILTER_AA, DISPLAY_GAMMA_OFF) == 0x00010);
    CHECK(display_ctrl_bits(DISPLAY_FILTER_AA_DEDITHER, DISPLAY_GAMMA_DITHER) == 0x1001C);
    // The dither bit never without the gamma bit (it is what GAMMA_CORRECT sets)
    for (int f = 0; f < DISPLAY_FILTER_COUNT; f++)
        for (int g = 0; g < DISPLAY_GAMMA_COUNT; g++) {
            uint32_t c = display_ctrl_bits((DisplayFilter)f, (DisplayGamma)g);
            CHECK(!(c & DISPLAY_CTRL_GAMMA_DITHER) || (c & DISPLAY_CTRL_GAMMA));
        }

    // Every combination differs from every other (the tracker relies on it)
    // and stays inside the mask; dedither only where the AA mode allows it
    // (fetch-always or none: vi.c's validator)
    uint32_t seen[DISPLAY_FILTER_COUNT * DISPLAY_GAMMA_COUNT];
    int n = 0;
    for (int f = 0; f < DISPLAY_FILTER_COUNT; f++) {
        for (int g = 0; g < DISPLAY_GAMMA_COUNT; g++) {
            uint32_t c = display_ctrl_bits((DisplayFilter)f, (DisplayGamma)g);
            CHECK((c & ~DISPLAY_CTRL_MASK) == 0);
            for (int i = 0; i < n; i++) CHECK(seen[i] != c);
            seen[n++] = c;
            uint32_t aa = c & DISPLAY_CTRL_AA_MASK;
            if (c & DISPLAY_CTRL_DEDITHER)
                CHECK(aa == DISPLAY_CTRL_AA_FETCH_ALWAYS || aa == DISPLAY_CTRL_AA_NONE);
            if (c & DISPLAY_CTRL_DIVOT)                     // divot only with the AA pass
                CHECK(aa == DISPLAY_CTRL_AA_FETCH_ALWAYS || aa == DISPLAY_CTRL_AA_FETCH_NEEDED);
        }
    }
    CHECK(n == 12);
}

// 320 pixels on the 640-dot line; unfiltered, libdragon's 0x201 workaround
static void test_x_scale(void) {
    CHECK(display_x_scale(DISPLAY_FILTER_OFF) == 0x201);
    CHECK(display_x_scale(DISPLAY_FILTER_BILINEAR) == 0x200);
    CHECK(display_x_scale(DISPLAY_FILTER_AA) == 0x200);
    CHECK(display_x_scale(DISPLAY_FILTER_AA_DEDITHER) == 0x200);
}

static void test_names(void) {
    for (int f = 0; f < DISPLAY_FILTER_COUNT; f++) {
        CHECK(strcmp(display_filter_name((DisplayFilter)f), "?") != 0);
        CHECK(strchr(display_filter_name((DisplayFilter)f), ',') == NULL);    // a CSV field
        CHECK(strchr(display_filter_words((DisplayFilter)f), '%') == NULL);   // goes into a HUD format
    }
    for (int g = 0; g < DISPLAY_GAMMA_COUNT; g++) {
        CHECK(strcmp(display_gamma_name((DisplayGamma)g), "?") != 0);
        CHECK(strchr(display_gamma_name((DisplayGamma)g), ',') == NULL);
        CHECK(strchr(display_gamma_words((DisplayGamma)g), '%') == NULL);
    }
    CHECK(strcmp(display_filter_name(DISPLAY_FILTER_BILINEAR), "bilinear") == 0);
    CHECK(strcmp(display_gamma_name(DISPLAY_GAMMA_DITHER), "dither") == 0);
    CHECK(strcmp(display_filter_name((DisplayFilter)DISPLAY_FILTER_COUNT), "?") == 0);
    CHECK(strcmp(display_gamma_words((DisplayGamma)-1), "?") == 0);
}

// A change: requested once, then followed until VI_CTRL shows it
static void test_tracker_change(void) {
    DisplayTracker t;
    display_tracker_init(&t, DISPLAY_FILTER_DEFAULT, DISPLAY_GAMMA_DEFAULT);
    uint32_t vi = 0x3000 | 0x2 | display_ctrl_bits(DISPLAY_FILTER_DEFAULT, DISPLAY_GAMMA_DEFAULT);
    CHECK(!display_tracker_busy(&t));
    CHECK(display_tracker_step(&t, vi) == DISPLAY_EV_NONE);

    t.filter = DISPLAY_FILTER_AA;
    CHECK(display_tracker_busy(&t));
    CHECK(display_tracker_step(&t, vi) == DISPLAY_EV_REQUEST);
    CHECK(t.req_filter == DISPLAY_FILTER_AA && t.req_gamma == DISPLAY_GAMMA_OFF);
    CHECK(t.pending && t.applied_after == -1);
    CHECK(display_tracker_step(&t, vi) == DISPLAY_EV_WAITING);      // queued frames still show
    CHECK(display_tracker_step(&t, vi) == DISPLAY_EV_WAITING);
    // libdragon applied it: the other VI_CTRL bits (pixel advance, type) do not matter
    vi = 0x3000 | 0x2 | display_ctrl_bits(DISPLAY_FILTER_AA, DISPLAY_GAMMA_OFF);
    CHECK(display_tracker_step(&t, vi) == DISPLAY_EV_APPLIED);
    CHECK(t.applied_after == 3);
    CHECK(!display_tracker_busy(&t));
    CHECK(display_tracker_step(&t, vi) == DISPLAY_EV_NONE);

    // Setting the same options again is no change
    t.filter = DISPLAY_FILTER_AA;
    t.gamma = DISPLAY_GAMMA_OFF;
    CHECK(!display_tracker_busy(&t));
}

// A change before the last one showed replaces it; a change back to what the
// VI still shows matches at once
static void test_tracker_replace(void) {
    DisplayTracker t;
    display_tracker_init(&t, DISPLAY_FILTER_BILINEAR, DISPLAY_GAMMA_OFF);
    uint32_t vi = display_ctrl_bits(DISPLAY_FILTER_BILINEAR, DISPLAY_GAMMA_OFF);

    t.gamma = DISPLAY_GAMMA_ON;
    CHECK(display_tracker_step(&t, vi) == DISPLAY_EV_REQUEST);
    t.filter = DISPLAY_FILTER_OFF;                                   // the menu moved on
    CHECK(display_tracker_step(&t, vi) == DISPLAY_EV_REQUEST);
    CHECK(t.req_filter == DISPLAY_FILTER_OFF && t.req_gamma == DISPLAY_GAMMA_ON && t.wait == 0);
    // The first request never showed: libdragon dropped it for the second
    CHECK(display_tracker_step(&t, vi) == DISPLAY_EV_WAITING);
    vi = display_ctrl_bits(DISPLAY_FILTER_OFF, DISPLAY_GAMMA_ON);
    CHECK(display_tracker_step(&t, vi) == DISPLAY_EV_APPLIED && t.applied_after == 2);

    // Off then straight back before it showed: matches what the VI has
    t.filter = DISPLAY_FILTER_AA_DEDITHER;
    CHECK(display_tracker_step(&t, vi) == DISPLAY_EV_REQUEST);
    t.filter = DISPLAY_FILTER_OFF;
    CHECK(display_tracker_step(&t, vi) == DISPLAY_EV_REQUEST);
    CHECK(display_tracker_step(&t, vi) == DISPLAY_EV_APPLIED && t.applied_after == 1);
}

// A change that never shows is reported once and no longer followed
static void test_tracker_timeout(void) {
    DisplayTracker t;
    display_tracker_init(&t, DISPLAY_FILTER_BILINEAR, DISPLAY_GAMMA_OFF);
    uint32_t vi = display_ctrl_bits(DISPLAY_FILTER_BILINEAR, DISPLAY_GAMMA_OFF);
    t.gamma = DISPLAY_GAMMA_DITHER;
    CHECK(display_tracker_step(&t, vi) == DISPLAY_EV_REQUEST);
    for (int i = 1; i < DISPLAY_APPLY_TIMEOUT; i++)
        CHECK(display_tracker_step(&t, vi) == DISPLAY_EV_WAITING);
    CHECK(display_tracker_step(&t, vi) == DISPLAY_EV_TIMEOUT);
    CHECK(!display_tracker_busy(&t) && t.applied_after == -1);
    CHECK(display_tracker_step(&t, vi) == DISPLAY_EV_NONE);
    // The next change is requested as usual
    t.gamma = DISPLAY_GAMMA_OFF;
    CHECK(display_tracker_step(&t, vi) == DISPLAY_EV_REQUEST);
    CHECK(display_tracker_step(&t, vi) == DISPLAY_EV_APPLIED);
}

void run_display_opts_tests(void) {
    RUN_TEST(test_presets);
    RUN_TEST(test_ctrl_bits);
    RUN_TEST(test_x_scale);
    RUN_TEST(test_names);
    RUN_TEST(test_tracker_change);
    RUN_TEST(test_tracker_replace);
    RUN_TEST(test_tracker_timeout);
}

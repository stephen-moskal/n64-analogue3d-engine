#include "test.h"
#include "model/model_calc.h"
#include <stdint.h>
#include <string.h>

// The Tiny3D module's pure part (src/model/model_calc.h, Phase 4 T4): the
// pass options' defaults, boxes, the point-light bridge's calibration, the
// texture scroll's offsets against the CPU path's scroll, a model file's header.

static void test_pass_opts(void) {
    const ModelPassOpts d = MODEL_PASS_OPTS_DEFAULT;
    CHECK(d.fog && d.point_lights);                         // the scene's fog and point lights bridged
    CHECK(d.dither == MODEL_DITHER_NONE && d.antialias == MODEL_AA_NONE && d.cull == MODEL_CULL_BACK);
    const ModelPassOpts o = MODEL_PASS_OPTS(.fog = false, .dither = MODEL_DITHER_SQUARE);
    CHECK(!o.fog && o.dither == MODEL_DITHER_SQUARE);       // the fields named win ...
    CHECK(o.point_lights && o.antialias == MODEL_AA_NONE && o.cull == MODEL_CULL_BACK);    // ... the rest default
}

static void test_boxes(void) {
    const int16_t lo[3] = {-32, 0, -16}, hi[3] = {32, 123, 16};
    const ModelBox b = model_box_from_s16(lo, hi);
    CHECK(b.min[0] == -32.0f && b.min[1] == 0.0f && b.max[1] == 123.0f && b.max[2] == 16.0f);
    float c[3];
    model_box_center(&b, c);
    CHECK(c[0] == 0.0f && c[1] == 61.5f && c[2] == 0.0f);
    CHECK_NEAR(model_box_radius2(&b), 32.0 * 32.0 + 61.5 * 61.5 + 16.0 * 16.0, 1e-3);

    // Scale and translation: exact (a negative scale mirrors, the box stays ordered)
    const float st[4][4] = {{2, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, -1, 0}, {10, 20, 30, 1}};
    ModelBox w = model_box_transform(&b, st);
    CHECK(w.min[0] == -54.0f && w.max[0] == 74.0f);
    CHECK(w.min[1] == 20.0f && w.max[1] == 143.0f);
    CHECK(w.min[2] == 14.0f && w.max[2] == 46.0f);
    // A quarter turn about Y (x -> -z, z -> x): the box turned, the same extents swapped
    const float ry[4][4] = {{0, 0, -1, 0}, {0, 1, 0, 0}, {1, 0, 0, 0}, {0, 0, 0, 1}};
    w = model_box_transform(&b, ry);
    CHECK_NEAR(w.min[0], -16.0, 1e-5);
    CHECK_NEAR(w.max[0], 16.0, 1e-5);
    CHECK_NEAR(w.min[2], -32.0, 1e-5);
    CHECK_NEAR(w.max[2], 32.0, 1e-5);
    // An eighth of a turn: the smallest box around the turned one (corners at 45 degrees)
    const float k = 0.70710678f;
    const float r45[4][4] = {{k, 0, -k, 0}, {0, 1, 0, 0}, {k, 0, k, 0}, {0, 0, 0, 1}};
    w = model_box_transform(&b, r45);
    CHECK_NEAR(w.max[0], (32.0 + 16.0) * k, 1e-4);
    CHECK_NEAR(w.max[2], (32.0 + 16.0) * k, 1e-4);
}

// The CPU path's falloff (lighting.c) and Tiny3D's (rsp_tiny3d.rspl, as
// model_calc.h derives it; confirmed in ares by the example's T3D_CALIB step)
static double cpu_falloff(double x) { return x < 1.0 ? (1.0 - x * x) * (1.0 - x * x) : 0.0; }
static double t3d_falloff(double size_per_radius, double x) {
    const double k = size_per_radius / (2.0 * x);
    return k >= 1.0 ? 1.0 : k * k;
}
static double fit_error(double c) {
    double err = 0.0;
    for (int i = 1; i <= 300; i++) {
        const double x = i / 200.0, d = t3d_falloff(c, x) - cpu_falloff(x);
        err += d * d * x;                                   // weighted by the ring at that distance
    }
    return err;
}

static void test_point_light(void) {
    // The constant is the least-squares fit model_calc.h says it is
    double best = 0.0, best_err = 1e30;
    for (int i = 30; i <= 120; i++) {
        const double e = fit_error(i / 100.0);
        if (e < best_err) { best_err = e; best = i / 100.0; }
    }
    CHECK_NEAR(best, MODEL_POINT_SIZE_PER_RADIUS, 0.011);
    // ... and the comment's figures: full light to 0.33 r, the crossings, the tail
    CHECK_NEAR(MODEL_POINT_SIZE_PER_RADIUS / 2.0, 0.325, 0.003);
    CHECK_NEAR(t3d_falloff(MODEL_POINT_SIZE_PER_RADIUS, 0.54), 0.36, 0.01);
    CHECK_NEAR(cpu_falloff(0.54), 0.50, 0.01);
    CHECK_NEAR(t3d_falloff(MODEL_POINT_SIZE_PER_RADIUS, 1.0), 0.11, 0.01);
    CHECK_NEAR(t3d_falloff(MODEL_POINT_SIZE_PER_RADIUS, 1.5), 0.05, 0.01);
    int crossings = 0;
    for (int i = 1; i < 1000; i++) {
        const double a = t3d_falloff(MODEL_POINT_SIZE_PER_RADIUS, i / 1000.0) - cpu_falloff(i / 1000.0);
        const double b = t3d_falloff(MODEL_POINT_SIZE_PER_RADIUS, (i + 1) / 1000.0) - cpu_falloff((i + 1) / 1000.0);
        if ((a < 0) != (b < 0)) {
            crossings++;
            CHECK(fabs(i / 1000.0 - 0.38) < 0.01 || fabs(i / 1000.0 - 0.75) < 0.01);
        }
    }
    CHECK(crossings == 2);

    CHECK_NEAR(model_point_size(400.0f, 1.0f), 400.0 * MODEL_POINT_SIZE_PER_RADIUS, 1e-3);
    CHECK_NEAR(model_point_size(400.0f, 0.25f), 400.0 * MODEL_POINT_SIZE_PER_RADIUS, 1e-3);   // dimmed by colour
    // Above 1 the size grows with sqrt(I): the tail (s / 2d)^2 grows with I
    for (float i = 1.25f; i <= 4.0f; i += 0.25f)
        CHECK_NEAR(model_point_size(100.0f, i), 100.0 * MODEL_POINT_SIZE_PER_RADIUS * sqrt(i), 0.05);
    CHECK(model_point_size(0.0f, 1.0f) == 0.0f && model_point_size(-5.0f, 1.0f) == 0.0f);
    CHECK(model_point_size(NAN, 1.0f) == 0.0f);
    CHECK(model_point_color_scale(0.5f) == 0.5f && model_point_color_scale(2.0f) == 1.0f);
    CHECK(model_point_color_scale(-1.0f) == 0.0f && model_point_color_scale(NAN) == 0.0f);
}

static void test_scroll_period(void) {
    CHECK(model_scroll_period(32, 0) == 32u * 32u);         // 32 texels in 1/32 texels
    CHECK(model_scroll_period(32, 1) == 2048u);             // a tile shift of 1: the texture twice as large
    CHECK(model_scroll_period(32, -2) == 256u);
    CHECK(model_scroll_period(1, -5) == 1u);                // the smallest repeat there is
    CHECK(model_scroll_period(1, -6) == 0u);
    CHECK(model_scroll_period(1024, 0) == 32768u);          // 1,024 texels: the largest
    CHECK(model_scroll_period(1024, 1) == 0u && model_scroll_period(2048, 0) == 0u);
    CHECK(model_scroll_period(96, 0) == 0u && model_scroll_period(0, 0) == 0u);   // no repeat to scroll
    CHECK(model_scroll_period(32, 16) == 0u && model_scroll_period(32, -16) == 0u);
}

static void test_scroll_offset(void) {
    const uint32_t p = model_scroll_period(32, 0);
    const int16_t one = MATERIAL_FX_RATE(1.0f);             // a texel a second
    CHECK(model_scroll_offset(one, 0, p) == 0);
    CHECK(model_scroll_offset(one, MATERIAL_FX_TIME_ONE, p) == -32);           // one texel, negated
    CHECK(model_scroll_offset(one, MATERIAL_FX_TIME_ONE / 2, p) == -16);
    CHECK(model_scroll_offset(one, 32 * MATERIAL_FX_TIME_ONE, p) == 0);       // a whole repeat: back
    CHECK(model_scroll_offset(one, 33 * MATERIAL_FX_TIME_ONE, p) == -32);
    // Backwards: one texel back is the repeat less one forward
    CHECK(model_scroll_offset((int16_t)-one, MATERIAL_FX_TIME_ONE, p) == -(int32_t)(p - 32));
    CHECK(model_scroll_offset(0, MATERIAL_FX_TIME_ONE, p) == 0);
    CHECK(model_scroll_offset(one, MATERIAL_FX_TIME_ONE, 0) == 0);           // cannot scroll
    CHECK(model_scroll_offset(one, MATERIAL_FX_TIME_ONE, 96) == 0);
    // Always within one repeat, and the CPU path's position (material_fx_phase,
    // quarter texels): the same rate moves the texture the same way on both paths
    uint64_t seed = 0x1234567;
    for (int i = 0; i < 500; i++) {
        seed = seed * 6364136223846793005ull + 1442695040888963407ull;
        const int16_t rate = (int16_t)(seed >> 48);
        const uint64_t t = (seed >> 8) & ((1ull << 44) - 1);  // up to an hour
        const int size = 1 << (int)((seed >> 3) % 9);       // 1 .. 256 texels
        const uint32_t per = model_scroll_period(size, 0);
        const int32_t off = model_scroll_offset(rate, t, per);
        CHECK(off <= 0 && off > -(int32_t)per);
        CHECK((uint32_t)(-off) >> 3 == material_fx_phase(rate, t, size));
    }
    // Exact however long the clock runs: the 64-bit product's wrap keeps the
    // bits the offset needs (against 128-bit arithmetic at ~10 years)
    const uint64_t years = 315360000ull * MATERIAL_FX_TIME_ONE + 12345;
    const int16_t fast = MATERIAL_FX_RATE(-1999.5f);
    const unsigned __int128 wide = (unsigned __int128)(__int128)fast * years;
    const uint32_t want = (uint32_t)(wide >> MODEL_SCROLL_SHIFT) & (p - 1u);
    CHECK(model_scroll_offset(fast, years, p) == -(int32_t)want);
}

static void test_file_check(void) {
    const uint8_t ok[4] = {'T', '3', 'M', 0x04}, old[4] = {'T', '3', 'M', 0x03}, other[4] = {'D', 'C', 'A', '3'};
    CHECK(model_file_check(ok, 4, 0x04) == MODEL_FILE_OK);
    CHECK(model_file_check(old, 4, 0x04) == MODEL_FILE_VERSION);
    CHECK(model_file_check(other, 4, 0x04) == MODEL_FILE_NOT_T3DM);    // libdragon's compressed asset
    CHECK(model_file_check(ok, 3, 0x04) == MODEL_FILE_SHORT);
    CHECK(model_file_check(ok, 0, 0x04) == MODEL_FILE_SHORT);
}

void run_model_calc_tests(void) {
    RUN_TEST(test_pass_opts);
    RUN_TEST(test_boxes);
    RUN_TEST(test_point_light);
    RUN_TEST(test_scroll_period);
    RUN_TEST(test_scroll_offset);
    RUN_TEST(test_file_check);
}

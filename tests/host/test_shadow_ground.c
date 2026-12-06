#include "test.h"
#include "render/shadow_ground_calc.h"
#include "collision/heightfield.h"
#include <stdint.h>
#include <string.h>

// Shadows on ground other than the floor plane (src/render/shadow_ground_calc.h,
// Phase 4 T5b): the blob's size and cut-off as shadow.c's blob has them, its
// corners in the plane of a ground point and normal, checked against a height
// field's own surface (a planar ramp, where the plane is the surface).

static float nan_f(void) {
    const uint32_t u = 0x7FC00000u;
    float f;
    memcpy(&f, &u, sizeof(f));
    return f;
}

static void test_blob_size(void) {
    // shadow_draw_blob()'s rule: blob_radius x bound / reference, clamped 0.5..2
    CHECK_NEAR(shadow_blob_half(80.0f, 80.0f, 80.0f), 80.0, 1e-6);
    CHECK_NEAR(shadow_blob_half(80.0f, 60.0f, 80.0f), 60.0, 1e-6);
    CHECK_NEAR(shadow_blob_half(80.0f, 10.0f, 80.0f), 40.0, 1e-6);     // half at most
    CHECK_NEAR(shadow_blob_half(80.0f, 500.0f, 80.0f), 160.0, 1e-6);   // twice at most
    CHECK_NEAR(shadow_blob_half(50.0f, 0.0f, 80.0f), 50.0, 1e-6);      // no bound: the radius as it is
    CHECK_NEAR(shadow_blob_half(50.0f, nan_f(), 80.0f), 50.0, 1e-6);
}

static void test_height_scale(void) {
    // No shrink: the size up to the cut-off, as the floor's blob
    CHECK(shadow_blob_height_scale(0.0f, 400.0f, 0.0f) == 1.0f);
    CHECK(shadow_blob_height_scale(399.0f, 400.0f, 0.0f) == 1.0f);
    CHECK(shadow_blob_height_scale(400.0f, 400.0f, 0.0f) == 1.0f);
    CHECK(shadow_blob_height_scale(401.0f, 400.0f, 0.0f) == 0.0f);      // above: none
    CHECK(shadow_blob_height_scale(-20.0f, 400.0f, 0.5f) == 1.0f);      // standing in the ground
    CHECK(shadow_blob_height_scale(nan_f(), 400.0f, 0.5f) == 0.0f);     // no size from a NaN
    // Shrinking along a straight line to 1 - shrink at the cut-off
    CHECK_NEAR(shadow_blob_height_scale(200.0f, 400.0f, 0.5f), 0.75, 1e-6);
    CHECK_NEAR(shadow_blob_height_scale(400.0f, 400.0f, 0.5f), 0.5, 1e-6);
    CHECK_NEAR(shadow_blob_height_scale(400.0f, 400.0f, 3.0f), 0.0, 1e-6);   // shrink clamped to 1
}

static void test_flat_ground(void) {
    // Level ground at y = 10: the floor blob's square, lifted straight up
    const ShadowGround g = {.point = {5.0f, 10.0f, -3.0f}, .normal = {0.0f, 2.0f, 0.0f}};   // any length
    vec3_t q[4];
    CHECK(shadow_ground_quad(&g, 100.0f, 50.0f, 20.0f, 1.0f, q));
    const float ex[4][3] = {{80, 11, 30}, {120, 11, 30}, {120, 11, 70}, {80, 11, 70}};
    for (int k = 0; k < 4; k++) {
        CHECK_NEAR(q[k].x, ex[k][0], 1e-5);
        CHECK_NEAR(q[k].y, ex[k][1], 1e-5);
        CHECK_NEAR(q[k].z, ex[k][2], 1e-5);
    }
    float y = 0.0f;
    CHECK(shadow_ground_plane_y(&g, -400.0f, 900.0f, &y));
    CHECK_NEAR(y, 10.0, 1e-5);
}

// A planar ramp as a height field: rising 0.5 along -x (its normal leans to
// +x), the plane is its surface, so the blob's corners must lie on the field
// (lift 0) or `lift` along its normal above it
static void test_ramp_matches_field(void) {
    enum { COLS = 9, ROWS = 7 };
    static int16_t h[COLS * ROWS];
    for (int j = 0; j < ROWS; j++)
        for (int i = 0; i < COLS; i++) h[j * COLS + i] = (int16_t)((COLS - 1 - i) * 12);
    HeightField hf;
    CHECK(heightfield_init(&hf, &HEIGHTFIELD_DEF(.samples = h, .cols = COLS, .rows = ROWS, .origin_x = -330.0f,
                                                 .origin_z = -60.0f, .spacing = 24.0f, .height_base = -100.0f)));
    const float cx = -230.0f, cz = 10.0f;
    HeightFieldSample s;
    CHECK(heightfield_sample(&hf, cx, cz, &s));
    CHECK_NEAR(s.slope, 0.5, 1e-5);
    const ShadowGround g = {.point = {cx, s.height, cz}, .normal = s.normal};
    vec3_t q[4];
    CHECK(shadow_ground_quad(&g, cx, cz, 30.0f, 0.0f, q));
    for (int k = 0; k < 4; k++) {
        float y = 0.0f;
        CHECK(heightfield_height(&hf, q[k].x, q[k].z, &y));
        CHECK_NEAR(q[k].y, y, 1e-3);                                    // in the ramp's surface
    }
    // Seen from above it covers the floor blob's square: corners at cx +- 30, cz +- 30
    CHECK_NEAR(q[0].x, cx - 30.0, 1e-4);
    CHECK_NEAR(q[2].z, cz + 30.0, 1e-4);
    // Uphill (-x) corners higher than downhill ones by the slope over the side
    CHECK_NEAR(q[0].y - q[1].y, 0.5 * 60.0, 1e-3);
    // Lifted: every corner `lift` along the unit normal above the surface
    const float lift = 2.0f;
    vec3_t l[4];
    CHECK(shadow_ground_quad(&g, cx, cz, 30.0f, lift, l));
    const float len = sqrtf(s.normal.x * s.normal.x + s.normal.y * s.normal.y + s.normal.z * s.normal.z);
    for (int k = 0; k < 4; k++) {
        CHECK_NEAR(l[k].x - q[k].x, lift * s.normal.x / len, 1e-4);
        CHECK_NEAR(l[k].y - q[k].y, lift * s.normal.y / len, 1e-4);
    }
    // The plane's height under the caster is the field's
    float py = 0.0f;
    CHECK(shadow_ground_plane_y(&g, cx, cz, &py));
    CHECK_NEAR(py, s.height, 1e-4);
}

static void test_refused(void) {
    vec3_t q[4];
    const vec3_t keep = {123.0f, 456.0f, 789.0f};
    q[0] = keep;
    // Too steep: a wall-like normal (y below SHADOW_GROUND_MIN_NORMAL_Y)
    const ShadowGround wall = {.point = {0, 0, 0}, .normal = {1.0f, 0.1f, 0.0f}};
    CHECK(!shadow_ground_quad(&wall, 0, 0, 10.0f, 1.0f, q));
    CHECK(q[0].x == keep.x && q[0].y == keep.y);                       // unchanged
    // Pointing down, no length, not finite
    const ShadowGround down = {.point = {0, 0, 0}, .normal = {0.0f, -1.0f, 0.0f}};
    const ShadowGround zero = {.point = {0, 0, 0}, .normal = {0.0f, 0.0f, 0.0f}};
    const ShadowGround bad = {.point = {0, 0, 0}, .normal = {0.0f, nan_f(), 0.0f}};
    CHECK(!shadow_ground_quad(&down, 0, 0, 10.0f, 1.0f, q));
    CHECK(!shadow_ground_quad(&zero, 0, 0, 10.0f, 1.0f, q));
    CHECK(!shadow_ground_quad(&bad, 0, 0, 10.0f, 1.0f, q));
    float y = 5.0f;
    CHECK(!shadow_ground_plane_y(&bad, 0, 0, &y));
    // A NaN in the point: no corners (rdpq_triangle() would trap on them)
    const ShadowGround nan_point = {.point = {0, nan_f(), 0}, .normal = {0.0f, 1.0f, 0.0f}};
    CHECK(!shadow_ground_quad(&nan_point, 0, 0, 10.0f, 1.0f, q));
    // Just steep enough: accepted
    const float ny = SHADOW_GROUND_MIN_NORMAL_Y + 0.01f;
    const ShadowGround steep = {.point = {0, 0, 0}, .normal = {sqrtf(1.0f - ny * ny), ny, 0.0f}};
    CHECK(shadow_ground_quad(&steep, 0, 0, 10.0f, 0.0f, q));
}

void run_shadow_ground_tests(void) {
    RUN_TEST(test_blob_size);
    RUN_TEST(test_height_scale);
    RUN_TEST(test_flat_ground);
    RUN_TEST(test_ramp_matches_field);
    RUN_TEST(test_refused);
}

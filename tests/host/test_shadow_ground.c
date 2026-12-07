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

// The round blob (ShadowGroundConfig.sides): which count draws what, the
// polygon's corners on level ground and on a ramp, and what it refuses
static void test_round_blob(void) {
    // Below 5 the quad (0, a zeroed config, included); above the cap, the cap
    CHECK(shadow_ground_sides(0) == 4);
    CHECK(shadow_ground_sides(3) == 4);
    CHECK(shadow_ground_sides(4) == 4);
    CHECK(shadow_ground_sides(5) == 5);
    CHECK(shadow_ground_sides(8) == 8);
    CHECK(shadow_ground_sides(200) == SHADOW_GROUND_MAX_SIDES);

    // Level ground at y = 10, an octagon of radius 20 around (100, 50), lift 1
    const ShadowGround g = {.point = {5.0f, 10.0f, -3.0f}, .normal = {0.0f, 1.0f, 0.0f}};
    vec3_t q[SHADOW_GROUND_MAX_SIDES];
    CHECK(shadow_ground_polygon(&g, 100.0f, 50.0f, 20.0f, 8, 1.0f, q));
    float xmin = 1e9f, xmax = -1e9f, zmin = 1e9f, zmax = -1e9f;
    for (int k = 0; k < 8; k++) {
        const float dx = q[k].x - 100.0f, dz = q[k].z - 50.0f;
        CHECK_NEAR(sqrtf(dx * dx + dz * dz), 20.0, 1e-3);     // on the circle
        CHECK_NEAR(q[k].y, 11.0, 1e-5);                       // on the ground, lifted
        if (q[k].x < xmin) xmin = q[k].x;
        if (q[k].x > xmax) xmax = q[k].x;
        if (q[k].z < zmin) zmin = q[k].z;
        if (q[k].z > zmax) zmax = q[k].z;
    }
    // As wide as the quad of half side 20 (an octagon has corners on the axes)
    CHECK_NEAR(xmax - xmin, 40.0, 1e-3);
    CHECK_NEAR(zmax - zmin, 40.0, 1e-3);
    // The first corner toward -x-z as the quad's, the next toward -z
    CHECK(q[0].x < 100.0f && q[0].z < 50.0f);
    CHECK_NEAR(q[1].x, 100.0, 1e-3);
    CHECK(q[1].z < 50.0f);
    // Turning the same way as the quad: the signed area seen from above has
    // the quad's sign
    const ShadowGround flat = {.point = {0, 0, 0}, .normal = {0, 1, 0}};
    vec3_t sq[4];
    CHECK(shadow_ground_quad(&flat, 0, 0, 10.0f, 0.0f, sq));
    CHECK(shadow_ground_polygon(&flat, 0, 0, 10.0f, 8, 0.0f, q));
    float area_q = 0.0f, area_p = 0.0f;
    for (int k = 0; k < 4; k++) area_q += sq[k].x * sq[(k + 1) % 4].z - sq[(k + 1) % 4].x * sq[k].z;
    for (int k = 0; k < 8; k++) area_p += q[k].x * q[(k + 1) % 8].z - q[(k + 1) % 8].x * q[k].z;
    CHECK(area_q * area_p > 0.0f);
    // pi/4 of the quad's area at most: an octagon covers 0.707 of it
    CHECK_NEAR(fabsf(area_p) / fabsf(area_q), 0.70711, 1e-3);

    // On a ramp (rising 0.5 along -x) every corner lies in the plane, lifted
    // along its normal
    const float ny = 1.0f / sqrtf(1.25f), nx = 0.5f / sqrtf(1.25f);
    const ShadowGround ramp = {.point = {0.0f, 0.0f, 0.0f}, .normal = {nx, ny, 0.0f}};
    CHECK(shadow_ground_polygon(&ramp, 30.0f, -10.0f, 12.0f, 6, 2.0f, q));
    for (int k = 0; k < 6; k++) {
        // Back along the normal by the lift: on the plane y = -0.5 x
        const float px = q[k].x - 2.0f * nx, py = q[k].y - 2.0f * ny;
        CHECK_NEAR(py, -0.5f * px, 1e-3);
    }

    // Refused: the quad's counts, no radius, a radius that is not finite,
    // ground too steep; the output untouched
    const vec3_t keep = {123.0f, 456.0f, 789.0f};
    q[0] = keep;
    CHECK(!shadow_ground_polygon(&g, 0, 0, 10.0f, 4, 1.0f, q));
    CHECK(!shadow_ground_polygon(&g, 0, 0, 10.0f, SHADOW_GROUND_MAX_SIDES + 1, 1.0f, q));
    CHECK(!shadow_ground_polygon(&g, 0, 0, 0.0f, 8, 1.0f, q));
    CHECK(!shadow_ground_polygon(&g, 0, 0, nan_f(), 8, 1.0f, q));
    const ShadowGround wall = {.point = {0, 0, 0}, .normal = {1.0f, 0.1f, 0.0f}};
    CHECK(!shadow_ground_polygon(&wall, 0, 0, 10.0f, 8, 1.0f, q));
    CHECK(q[0].x == keep.x && q[0].y == keep.y && q[0].z == keep.z);
}

// Blended shadows (SH1): the strength for ShadowConfig.darkness, a soft
// blob's core and its triangle count, its centre on the ground
static void test_blend_strength(void) {
    // The engine's defaults: 0.25 at darkness 0, 0.85 at 1, a straight line
    // between; the demo's Shadow Dark choices 0.3, 0.6, 0.9 leave 57, 39 and
    // 21 % of the ground's brightness
    CHECK(shadow_blend_alpha(0.0f, 0.25f, 0.85f) == 64);      // 63.75 rounded
    CHECK(shadow_blend_alpha(1.0f, 0.25f, 0.85f) == 217);     // 216.75
    CHECK(shadow_blend_alpha(0.3f, 0.25f, 0.85f) == 110);     // 0.43
    CHECK(shadow_blend_alpha(0.6f, 0.25f, 0.85f) == 156);     // 0.61
    CHECK(shadow_blend_alpha(0.9f, 0.25f, 0.85f) == 201);     // 0.79
    // darkness outside 0..1 clamped, NaN read as 0 (the frame's copy reads it so)
    CHECK(shadow_blend_alpha(-3.0f, 0.25f, 0.85f) == 64);
    CHECK(shadow_blend_alpha(7.0f, 0.25f, 0.85f) == 217);
    CHECK(shadow_blend_alpha(nan_f(), 0.25f, 0.85f) == 64);
    // lo and hi clamped to 0..1; hi below lo makes darker settings lighter, as asked
    CHECK(shadow_blend_alpha(1.0f, 0.0f, 2.0f) == 255);
    CHECK(shadow_blend_alpha(0.0f, -1.0f, 1.0f) == 0);
    CHECK(shadow_blend_alpha(1.0f, 0.8f, 0.2f) == 51);
    CHECK(shadow_blend_alpha(0.5f, nan_f(), 1.0f) == 128);    // a NaN bound reads as 0
}

static void test_soft_blob(void) {
    // The core: 0 a cone, clamped to SHADOW_SOFT_CORE_MAX, nothing odd from bad input
    CHECK(shadow_soft_core(0.0f) == 0.0f);
    CHECK(shadow_soft_core(-0.5f) == 0.0f);
    CHECK(shadow_soft_core(nan_f()) == 0.0f);
    CHECK(shadow_soft_core(0.5f) == 0.5f);
    CHECK(shadow_soft_core(3.0f) == SHADOW_SOFT_CORE_MAX);
    // Triangles: a cone one a side, a core sides - 2 and a ring of two a side
    CHECK(shadow_soft_triangles(8, 0.0f) == 8);
    CHECK(shadow_soft_triangles(8, 0.5f) == 22);
    CHECK(shadow_soft_triangles(4, 0.0f) == 4);
    CHECK(shadow_soft_triangles(4, 0.5f) == 10);
    CHECK(shadow_soft_triangles(8, nan_f()) == 8);

    // The centre: on level ground lifted straight up
    const ShadowGround flat = {.point = {5.0f, 10.0f, -3.0f}, .normal = {0.0f, 3.0f, 0.0f}};
    vec3_t c = {0};
    CHECK(shadow_ground_point(&flat, 100.0f, 50.0f, 2.0f, &c));
    CHECK_NEAR(c.x, 100.0, 1e-5);
    CHECK_NEAR(c.y, 12.0, 1e-5);
    CHECK_NEAR(c.z, 50.0, 1e-5);
    // On a ramp (rising 0.5 along -x): back along the normal by the lift it
    // lies on the plane, under the point asked for
    const float ny = 1.0f / sqrtf(1.25f), nx = 0.5f / sqrtf(1.25f);
    const ShadowGround ramp = {.point = {0.0f, 0.0f, 0.0f}, .normal = {nx, ny, 0.0f}};
    CHECK(shadow_ground_point(&ramp, 30.0f, -10.0f, 2.0f, &c));
    CHECK_NEAR(c.x - 2.0f * nx, 30.0, 1e-4);
    CHECK_NEAR(c.y - 2.0f * ny, -15.0, 1e-4);
    CHECK_NEAR(c.z, -10.0, 1e-5);
    // ... and it is the centre of the polygon drawn around it
    vec3_t q[SHADOW_GROUND_MAX_SIDES];
    CHECK(shadow_ground_polygon(&ramp, 30.0f, -10.0f, 12.0f, 8, 2.0f, q));
    vec3_t mean = {0};
    for (int k = 0; k < 8; k++) {
        mean.x += q[k].x / 8.0f;
        mean.y += q[k].y / 8.0f;
        mean.z += q[k].z / 8.0f;
    }
    CHECK_NEAR(mean.x, c.x, 1e-3);
    CHECK_NEAR(mean.y, c.y, 1e-3);
    CHECK_NEAR(mean.z, c.z, 1e-3);
    // A core polygon at half the radius has the same corners' directions
    vec3_t in[SHADOW_GROUND_MAX_SIDES];
    CHECK(shadow_ground_polygon(&ramp, 30.0f, -10.0f, 6.0f, 8, 2.0f, in));
    for (int k = 0; k < 8; k++) {
        CHECK_NEAR(in[k].x - c.x, 0.5f * (q[k].x - c.x), 1e-3);
        CHECK_NEAR(in[k].z - c.z, 0.5f * (q[k].z - c.z), 1e-3);
    }
    // Refused: too steep, not finite; the output untouched
    const vec3_t keep = {1.0f, 2.0f, 3.0f};
    c = keep;
    const ShadowGround wall = {.point = {0, 0, 0}, .normal = {1.0f, 0.1f, 0.0f}};
    CHECK(!shadow_ground_point(&wall, 0, 0, 1.0f, &c));
    CHECK(!shadow_ground_point(&flat, nan_f(), 0, 1.0f, &c));
    CHECK(!shadow_ground_point(&flat, 0, 0, nan_f(), &c));
    CHECK(c.x == keep.x && c.y == keep.y && c.z == keep.z);
}

// The fade by distance (SH2): the band, the factor along it, the alpha it
// gives, and what it makes of bad input
static void test_fade(void) {
    // Off: an end of 0 (the default), below 0, not finite (the 0xFE pattern
    // reads as a large negative float)
    uint32_t pattern = 0xFEFEFEFEu;
    float fe;
    memcpy(&fe, &pattern, sizeof(fe));
    CHECK(!shadow_fade_on(0.0f, 0.0f));
    CHECK(!shadow_fade_on(10.0f, -5.0f));
    CHECK(!shadow_fade_on(fe, fe));
    CHECK(!shadow_fade_on(0.0f, nan_f()));
    CHECK(shadow_fade_on(0.0f, 1.0f));
    CHECK(shadow_fade_factor(1e8f, 0.0f, 0.0f) == 1.0f);           // off: every caster at full strength
    CHECK(shadow_fade_factor(1e8f, fe, fe) == 1.0f);
    // A band past SHADOW_FADE_MAX_DISTANCE: off (its square would overflow), tested
    // before any arithmetic; one at it: on
    CHECK(!shadow_fade_on(0.0f, 3.0e19f));
    CHECK(!shadow_fade_on(0.0f, SHADOW_FADE_MAX_DISTANCE * 2.0f));
    CHECK(shadow_fade_on(0.0f, SHADOW_FADE_MAX_DISTANCE));
    CHECK(shadow_fade_factor(1e30f, 0.0f, 3.0e19f) == 1.0f);
    CHECK(shadow_fade_factor(1e30f, 0.0f, SHADOW_FADE_MAX_DISTANCE) == 0.0f);
    CHECK(shadow_fade_factor(100.0f, 3.0e19f, 500.0f) == 1.0f);       // a start past the end: the end
    // The band 100..200: 1 up to its start, 0 from its end, a straight line
    // in the distance between
    CHECK(shadow_fade_factor(0.0f, 100.0f, 200.0f) == 1.0f);
    CHECK(shadow_fade_factor(100.0f * 100.0f, 100.0f, 200.0f) == 1.0f);
    CHECK_NEAR(shadow_fade_factor(150.0f * 150.0f, 100.0f, 200.0f), 0.5, 1e-5);
    CHECK_NEAR(shadow_fade_factor(175.0f * 175.0f, 100.0f, 200.0f), 0.25, 1e-5);
    CHECK(shadow_fade_factor(200.0f * 200.0f, 100.0f, 200.0f) == 0.0f);
    CHECK(shadow_fade_factor(1e9f, 100.0f, 200.0f) == 0.0f);
    // A start of 0 (or below, or not finite): the fade over the whole band
    CHECK_NEAR(shadow_fade_factor(50.0f * 50.0f, 0.0f, 200.0f), 0.75, 1e-5);
    CHECK_NEAR(shadow_fade_factor(50.0f * 50.0f, -30.0f, 200.0f), 0.75, 1e-5);
    CHECK_NEAR(shadow_fade_factor(50.0f * 50.0f, nan_f(), 200.0f), 0.75, 1e-5);
    // A start past the end: a hard cut at the end
    CHECK(shadow_fade_factor(199.0f * 199.0f, 300.0f, 200.0f) == 1.0f);
    CHECK(shadow_fade_factor(200.0f * 200.0f, 300.0f, 200.0f) == 0.0f);
    // A distance that is not finite: no shadow
    CHECK(shadow_fade_factor(nan_f(), 100.0f, 200.0f) == 0.0f);
    // Monotonic along the band
    float last = 1.0f;
    int rising = 0;
    for (int d = 0; d <= 250; d++) {
        const float f = shadow_fade_factor((float)(d * d), 100.0f, 200.0f);
        rising += f > last;
        CHECK(f >= 0.0f && f <= 1.0f);
        last = f;
    }
    CHECK(rising == 0);
    // The alpha: the pass's strength times the factor, rounded; clamped; a
    // factor that is not finite leaves the strength as it is
    CHECK(shadow_fade_alpha(156, 1.0f) == 156);
    CHECK(shadow_fade_alpha(156, 0.5f) == 78);
    CHECK(shadow_fade_alpha(155, 0.5f) == 78);                      // 77.5 rounded up
    CHECK(shadow_fade_alpha(156, 0.0f) == 0);
    CHECK(shadow_fade_alpha(156, 0.002f) == 0);                     // 0.31: nothing left to draw
    CHECK(shadow_fade_alpha(255, 1.0f) == 255);
    CHECK(shadow_fade_alpha(255, 7.0f) == 255);
    CHECK(shadow_fade_alpha(200, -1.0f) == 0);
    CHECK(shadow_fade_alpha(200, nan_f()) == 200);
}

void run_shadow_ground_tests(void) {
    RUN_TEST(test_fade);
    RUN_TEST(test_blob_size);
    RUN_TEST(test_height_scale);
    RUN_TEST(test_flat_ground);
    RUN_TEST(test_ramp_matches_field);
    RUN_TEST(test_refused);
    RUN_TEST(test_round_blob);
    RUN_TEST(test_blend_strength);
    RUN_TEST(test_soft_blob);
}

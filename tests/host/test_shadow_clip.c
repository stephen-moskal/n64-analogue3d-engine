#include "test.h"
#include "render/shadow_clip_calc.h"
#include <stdint.h>
#include <string.h>

// The clipped projection's arithmetic (src/render/shadow_clip_calc.h, Phase 4
// SH2): a triangle in clip space cut against the eye's plane and the guard
// band, what it refuses, where its corners land on screen, and the test that
// sends a shadow to shadow.c's pinned projection instead.

static float nan_f(void) {
    const uint32_t u = 0x7FC00000u;
    float f;
    memcpy(&f, &u, sizeof(f));
    return f;
}

static float inf_f(void) {
    const uint32_t u = 0x7F800000u;
    float f;
    memcpy(&f, &u, sizeof(f));
    return f;
}

#define GX SHADOW_CLIP_GX
#define GY SHADOW_CLIP_GY

// Every corner inside every plane (within rounding) and on screen inside the
// guard band
static int corners_ok(const ShadowClipVert *v, int n) {
    for (int i = 0; i < n; i++) {
        if (v[i].w < SHADOW_CLIP_W_MIN - 1e-4f) return 0;
        for (int k = 1; k < SHADOW_CLIP_PLANES; k++) {
            if (shadow_clip_dist(&v[i], k, GX, GY) < -1e-3f * (v[i].w > 1.0f ? v[i].w : 1.0f)) return 0;
        }
        float s[3];
        if (!shadow_clip_to_screen(&v[i], 0.5f, s)) return 0;
        if (s[0] < ENGINE_GUARD_X_MIN || s[0] > ENGINE_GUARD_X_MAX || s[1] < ENGINE_GUARD_Y_MIN ||
            s[1] > ENGINE_GUARD_Y_MAX || s[2] < 0.0f || s[2] > 1.0f)
            return 0;
    }
    return 1;
}

static void test_guard(void) {
    // A corner on the guard plane lands SHADOW_CLIP_GUARD_SAFETY pixels inside
    // the guard band, on both axes and both sides
    float s[3];
    const ShadowClipVert r = {GX * 10.0f, 0.0f, 0.0f, 10.0f}, l = {-GX * 10.0f, 0.0f, 0.0f, 10.0f};
    const ShadowClipVert t = {0.0f, GY * 3.0f, 0.0f, 3.0f}, b = {0.0f, -GY * 3.0f, 0.0f, 3.0f};
    CHECK(shadow_clip_to_screen(&r, 0.5f, s));
    CHECK_NEAR(s[0], ENGINE_GUARD_X_MAX - SHADOW_CLIP_GUARD_SAFETY, 1e-2);
    CHECK(shadow_clip_to_screen(&l, 0.5f, s));
    CHECK_NEAR(s[0], ENGINE_GUARD_X_MIN + SHADOW_CLIP_GUARD_SAFETY, 1e-2);
    CHECK(shadow_clip_to_screen(&t, 0.5f, s));
    CHECK_NEAR(s[1], ENGINE_GUARD_Y_MIN + SHADOW_CLIP_GUARD_SAFETY, 1e-2);     // +y is up: the top
    CHECK(shadow_clip_to_screen(&b, 0.5f, s));
    CHECK_NEAR(s[1], ENGINE_GUARD_Y_MAX - SHADOW_CLIP_GUARD_SAFETY, 1e-2);
    // The screen mapping is shadow.c's: the centre, the depth with its half
    const ShadowClipVert c = {0.0f, 0.0f, 2.0f, 4.0f};
    CHECK(shadow_clip_to_screen(&c, 0.5f + 0.01f, s));
    CHECK_NEAR(s[0], ENGINE_SCREEN_W / 2.0, 1e-4);
    CHECK_NEAR(s[1], ENGINE_SCREEN_H / 2.0, 1e-4);
    CHECK_NEAR(s[2], 0.25 + 0.51, 1e-5);
    // Depth clamped to 0..1, as the pinned code clamps it
    const ShadowClipVert nearer = {0.0f, 0.0f, -40.0f, 2.0f}, farther = {0.0f, 0.0f, 40.0f, 2.0f};
    CHECK(shadow_clip_to_screen(&nearer, 0.5f, s) && s[2] == 0.0f);
    CHECK(shadow_clip_to_screen(&farther, 0.5f, s) && s[2] == 1.0f);
    // Not drawable: behind the eye, outside the band, not finite
    const ShadowClipVert behind = {0.0f, 0.0f, 0.0f, -1.0f}, wide = {GX * 2.0f, 0.0f, 0.0f, 1.0f};
    const ShadowClipVert bad = {nan_f(), 0.0f, 0.0f, 1.0f};
    CHECK(!shadow_clip_to_screen(&behind, 0.5f, s));
    CHECK(!shadow_clip_to_screen(&wide, 0.5f, s));
    CHECK(!shadow_clip_to_screen(&bad, 0.5f, s));
}

static void test_inside(void) {
    // Wholly inside: unchanged, three corners
    const ShadowClipVert tri[3] = {{-1.0f, -1.0f, 0.5f, 5.0f}, {2.0f, -1.0f, 0.6f, 6.0f}, {0.0f, 3.0f, 0.7f, 7.0f}};
    ShadowClipVert out[SHADOW_CLIP_MAX_VERTS];
    CHECK(shadow_clip_triangle(tri, GX, GY, out) == 3);
    CHECK(memcmp(out, tri, sizeof(tri)) == 0);
}

static void test_outside(void) {
    ShadowClipVert out[SHADOW_CLIP_MAX_VERTS];
    // Wholly outside each plane: nothing
    const ShadowClipVert behind[3] = {{0, 0, 0, 0.5f}, {1, 0, 0, -3.0f}, {0, 1, 0, 0.9f}};
    CHECK(shadow_clip_triangle(behind, GX, GY, out) == 0);
    for (int side = -1; side <= 1; side += 2) {
        const float x = side * (GX * 10.0f + 5.0f), y = side * (GY * 10.0f + 5.0f);
        const ShadowClipVert xs[3] = {{x, 0, 0, 10.0f}, {x * 1.5f, 1, 0, 10.0f}, {x * 2.0f, -1, 0, 10.0f}};
        const ShadowClipVert ys[3] = {{0, y, 0, 10.0f}, {1, y * 1.5f, 0, 10.0f}, {-1, y * 2.0f, 0, 10.0f}};
        CHECK(shadow_clip_triangle(xs, GX, GY, out) == 0);
        CHECK(shadow_clip_triangle(ys, GX, GY, out) == 0);
    }
}

static void test_near(void) {
    ShadowClipVert out[SHADOW_CLIP_MAX_VERTS];
    // One corner behind the eye's plane: a quad, the two cut corners on it
    const ShadowClipVert one[3] = {{0.0f, -2.0f, -1.0f, -4.0f}, {1.0f, 1.0f, 3.0f, 6.0f}, {-1.0f, 1.0f, 3.0f, 6.0f}};
    int n = shadow_clip_triangle(one, GX, GY, out);
    CHECK(n == 4);
    CHECK(corners_ok(out, n));
    int on_plane = 0;
    for (int i = 0; i < n; i++) on_plane += fabsf(out[i].w - SHADOW_CLIP_W_MIN) < 1e-5f;
    CHECK(on_plane == 2);
    // Two corners behind: a smaller triangle
    const ShadowClipVert two[3] = {{0.0f, 0.0f, 3.0f, 8.0f}, {1.0f, 1.0f, -1.0f, -2.0f}, {-1.0f, 1.0f, -1.0f, 0.5f}};
    n = shadow_clip_triangle(two, GX, GY, out);
    CHECK(n == 3);
    CHECK(corners_ok(out, n));
    // The cut corners lie on the triangle's plane: these corners all satisfy
    // z = 0.5 w + 1 (a plane through clip space), so must every cut corner
    const ShadowClipVert plane[3] = {{0.0f, 0.0f, 0.5f * -6.0f + 1.0f, -6.0f}, {3.0f, 2.0f, 0.5f * 9.0f + 1.0f, 9.0f},
                                     {-3.0f, 2.0f, 0.5f * 12.0f + 1.0f, 12.0f}};
    n = shadow_clip_triangle(plane, GX, GY, out);
    CHECK(n == 4);
    for (int i = 0; i < n; i++) CHECK_NEAR(out[i].z, 0.5 * out[i].w + 1.0, 1e-4);
}

static void test_guard_corner(void) {
    ShadowClipVert out[SHADOW_CLIP_MAX_VERTS];
    // A triangle across the band's top right corner: cut by two planes
    const float w = 10.0f;
    const ShadowClipVert tri[3] = {{0.0f, 0.0f, 0.0f, w}, {GX * w * 3.0f, 0.0f, 0.0f, w}, {0.0f, GY * w * 3.0f, 0.0f, w}};
    int n = shadow_clip_triangle(tri, GX, GY, out);
    CHECK(n >= 4 && n <= SHADOW_CLIP_MAX_VERTS);
    CHECK(corners_ok(out, n));
    // A large one across every plane at once, its middle in view: a
    // polygon of up to eight corners, all drawable
    const ShadowClipVert big[3] = {{-500.0f, -400.0f, 1.0f, -20.0f}, {600.0f, -300.0f, 1.0f, 30.0f},
                                   {0.0f, 900.0f, 1.0f, 25.0f}};
    n = shadow_clip_triangle(big, GX, GY, out);
    CHECK(n >= 3 && n <= SHADOW_CLIP_MAX_VERTS);
    CHECK(corners_ok(out, n));
}

static void test_refused(void) {
    ShadowClipVert out[SHADOW_CLIP_MAX_VERTS];
    const ShadowClipVert ok = {0.0f, 0.0f, 0.0f, 5.0f};
    const ShadowClipVert bad[4] = {{nan_f(), 0, 0, 5}, {0, inf_f(), 0, 5}, {0, 0, -inf_f(), 5}, {0, 0, 0, nan_f()}};
    for (int i = 0; i < 4; i++) {
        const ShadowClipVert tri[3] = {ok, bad[i], {1.0f, 1.0f, 0.0f, 5.0f}};
        CHECK(shadow_clip_triangle(tri, GX, GY, out) == 0);
    }
    // Degenerate (all corners one point, or in a line): no trap, no corner
    // off screen; whatever comes out is drawable
    const ShadowClipVert point[3] = {{1, 1, 0, 3}, {1, 1, 0, 3}, {1, 1, 0, 3}};
    int n = shadow_clip_triangle(point, GX, GY, out);
    CHECK(n == 3 && corners_ok(out, n));
    const ShadowClipVert line[3] = {{0, 0, 0, -5}, {0, 0, 0, 5}, {0, 0, 0, 15}};
    n = shadow_clip_triangle(line, GX, GY, out);
    CHECK(n == 0 || corners_ok(out, n));
    // Huge but finite: the cut's arithmetic overflows or not, never a corner
    // that is not finite
    const ShadowClipVert huge[3] = {{3e37f, -3e37f, 0, -3e37f}, {-3e37f, 3e37f, 0, 3e37f}, {0, 0, 0, 2.0f}};
    n = shadow_clip_triangle(huge, GX, GY, out);
    CHECK(n == 0 || corners_ok(out, n));
}

// The cut band: around the screen, inside the guard band; a triangle cut
// against it keeps every corner within SHADOW_CLIP_CUT_MARGIN pixels of the
// screen
static void test_cut_band(void) {
    CHECK(SHADOW_CLIP_CUT_MARGIN >= 0.0f && SHADOW_CLIP_CUT_MARGIN <= ENGINE_GUARD_MARGIN - SHADOW_CLIP_GUARD_SAFETY);
    CHECK(SHADOW_CLIP_CUT_GX > 1.0f && SHADOW_CLIP_CUT_GX < GX);
    CHECK(SHADOW_CLIP_CUT_GY > 1.0f && SHADOW_CLIP_CUT_GY < GY);
    ShadowClipVert out[SHADOW_CLIP_MAX_VERTS];
    // The kind the clip stop of the Tiny3D example cuts: from on screen to a
    // corner behind the eye, down past the screen's bottom
    const ShadowClipVert tri[3] = {{0.0f, -0.5f, 70.0f, 77.0f}, {-120.0f, -260.0f, -30.0f, -20.0f},
                                   {40.0f, -150.0f, 5.0f, 12.0f}};
    const int n = shadow_clip_triangle(tri, SHADOW_CLIP_CUT_GX, SHADOW_CLIP_CUT_GY, out);
    CHECK(n >= 3);
    for (int i = 0; i < n; i++) {
        float s[3] = {0.0f, 0.0f, 0.0f};
        CHECK(shadow_clip_to_screen(&out[i], 0.5f, s));
        CHECK(s[0] >= -SHADOW_CLIP_CUT_MARGIN - 0.01f && s[0] <= ENGINE_SCREEN_W + SHADOW_CLIP_CUT_MARGIN + 0.01f);
        CHECK(s[1] >= -SHADOW_CLIP_CUT_MARGIN - 0.01f && s[1] <= ENGINE_SCREEN_H + SHADOW_CLIP_CUT_MARGIN + 0.01f);
        CHECK(out[i].w >= SHADOW_CLIP_W_MIN - 1e-4f);
    }
}

// Many random triangles in and around the view: every corner that comes out
// is drawable, inside the band and in front of the eye's plane, and a
// triangle inside every plane is kept whole
static void test_random(void) {
    uint32_t s = 12345u;
    int kept = 0, cut = 0, bad = 0, whole = 0;
    ShadowClipVert out[SHADOW_CLIP_MAX_VERTS];
    for (int t = 0; t < 20000; t++) {
        ShadowClipVert tri[3];
        for (int i = 0; i < 3; i++) {
            float c[4];
            for (int k = 0; k < 4; k++) {
                s = s * 1664525u + 1013904223u;
                c[k] = ((float)(s >> 8) / 16777216.0f) * 2.0f - 1.0f;
            }
            const float w = c[3] * 40.0f + 10.0f;                // -30..50: some behind the eye
            tri[i] = (ShadowClipVert){c[0] * 12.0f * fabsf(w), c[1] * 14.0f * fabsf(w), c[2] * w, w};
        }
        const unsigned codes = shadow_clip_outcode(&tri[0], GX, GY) | shadow_clip_outcode(&tri[1], GX, GY) |
                               shadow_clip_outcode(&tri[2], GX, GY);
        const int n = shadow_clip_triangle(tri, GX, GY, out);
        if (n == 0) continue;
        kept++;
        if (n > 3 || codes) cut++;
        if (!codes) whole += n == 3 && memcmp(out, tri, sizeof(tri)) == 0;
        if (n < 3 || n > SHADOW_CLIP_MAX_VERTS || !corners_ok(out, n)) bad++;
    }
    CHECK(bad == 0);
    CHECK(kept > 1000 && cut > 1000);
    CHECK(whole > 100);
}

// A view-projection as the camera builds it: perspective (60 degrees, 4:3,
// near 32, far 9000) times a view from (0, 100, 0) looking down -z
static void camera_vp(float m[4][4]) {
    memset(m, 0, 16 * sizeof(float));
    const float f = 1.0f / tanf(0.5f * 1.04719755f), nr = 32.0f, fr = 9000.0f, nf = 1.0f / (nr - fr);
    m[0][0] = f / (4.0f / 3.0f);
    m[1][1] = f;
    m[2][2] = (fr + nr) * nf;
    m[2][3] = -1.0f;
    m[3][2] = 2.0f * fr * nr * nf;
    // The view: a translation by -100 in y (column 3 of the product): row y
    // picks up m[1][1] * -100
    m[3][1] = f * -100.0f;
}

// A point of the world through the view-projection
static ShadowClipVert to_clip(const float m[4][4], const float p[3]) {
    return (ShadowClipVert){m[0][0] * p[0] + m[1][0] * p[1] + m[2][0] * p[2] + m[3][0],
                            m[0][1] * p[0] + m[1][1] * p[1] + m[2][1] * p[2] + m[3][1],
                            m[0][2] * p[0] + m[1][2] * p[1] + m[2][2] * p[2] + m[3][2],
                            m[0][3] * p[0] + m[1][3] * p[1] + m[2][3] * p[2] + m[3][3]};
}

static float rnd(uint32_t *s) {
    *s = *s * 1664525u + 1013904223u;
    return (float)(*s >> 8) / 16777216.0f;
}

// The _auto calls' test: prepared for a camera and a sun, asked per sphere
static void test_sphere(void) {
    float vp[4][4];
    camera_vp(vp);
    ShadowClipTest t;
    const float sun[3] = {0.5f, 0.6f, 0.3f};            // any length: the shear is x / y, z / y
    shadow_clip_test_prepare_m(&t, vp, sun);
    CHECK(t.sun);
    // In front, well inside: the pinned path's (the shadow plane at y 0)
    const float ahead[3] = {0.0f, 40.0f, -900.0f};
    CHECK(!shadow_clip_test_sphere(&t, ahead, 30.0f, 0.0f, 1.0f, 0.0f));
    // Its shadow reaching behind the eye: the clipped path
    const float under[3] = {0.0f, 40.0f, -60.0f};
    CHECK(shadow_clip_test_sphere(&t, under, 60.0f, 0.0f, 1.0f, 0.0f));
    // Far to the side, in front: outside the guard band
    const float wide[3] = {9000.0f, 40.0f, -500.0f};
    CHECK(shadow_clip_test_sphere(&t, wide, 10.0f, 0.0f, 1.0f, 0.0f));
    // Not finite: the clipped path, which refuses what it cannot draw (the
    // checked form; test_sphere_inputs has every refused input)
    const float bad[3] = {nan_f(), 40.0f, -500.0f};
    CHECK(shadow_clip_test_sphere_checked(&t, bad, 10.0f, 0.0f, 1.0f, 0.0f));
    CHECK(shadow_clip_test_sphere_checked(&t, ahead, nan_f(), 0.0f, 1.0f, 0.0f));
    // Its eye plane is the pinned path's (shadow.c's literal 1.0), whatever
    // SHADOW_CLIP_W_MIN cuts at
    CHECK(t.plane[0][3] == vp[3][3] - SHADOW_CLIP_PINNED_W);
    // A sun too low: nothing drawn, nothing to clip
    ShadowClipTest low;
    const float flat[3] = {1.0f, 0.01f, 0.0f};
    shadow_clip_test_prepare_m(&low, vp, flat);
    CHECK(!low.sun && !shadow_clip_test_sphere(&low, under, 60.0f, 0.0f, 1.0f, 0.0f));
    // On the eye's plane exactly: the margin sends it to the clipped path
    // (a sphere's shadow straight under it, at the eye's height)
    ShadowClipTest top;
    const float up[3] = {0.0f, 1.0f, 0.0f};             // the shadow straight under the sphere
    shadow_clip_test_prepare_m(&top, vp, up);
    const float edge[3] = {0.0f, 100.0f, -61.0f};       // at the eye's height, w 61 at its centre: radius 60
    CHECK(shadow_clip_test_sphere(&top, edge, 60.0f, 100.0f, 0.0f, 0.0f));   //   reaches w = 1 exactly
    CHECK(!shadow_clip_test_sphere(&top, edge, 59.0f, 100.0f, 0.0f, 0.0f));
    // The slack moves the drawn plane: a shadow just inside with none is out
    // with enough of it (the eye looks along -z: y does not move w, but it
    // moves the top and bottom planes)
    const float high[3] = {0.0f, -100.0f, -400.0f};
    CHECK(!shadow_clip_test_sphere(&top, high, 10.0f, -100.0f, 0.0f, 0.0f));
    CHECK(shadow_clip_test_sphere(&top, high, 10.0f, -100.0f, 0.0f, 5000.0f));
    // What the test lets through, the pinned projection keeps: the shadow of
    // a sphere (its points along the sun onto the plane) in front of the eye's
    // plane and inside the guard band, for many spheres, suns and slacks; and
    // the test is tighter than a sphere around the ellipse: some shadows pass
    // that the radius r / ly around their centre would not
    uint32_t s = 777u;
    int passed = 0, wrong = 0, tighter = 0;
    for (int n = 0; n < 4000; n++) {
        const float sd[3] = {rnd(&s) * 2.0f - 1.0f, 0.3f + rnd(&s), rnd(&s) * 2.0f - 1.0f};
        ShadowClipTest k;
        shadow_clip_test_prepare_m(&k, vp, sd);
        const float c[3] = {(rnd(&s) - 0.5f) * 3000.0f, rnd(&s) * 200.0f - 100.0f, -rnd(&s) * 2000.0f + 200.0f};
        const float r = rnd(&s) * 200.0f, py = -100.0f, lift = rnd(&s) * 5.0f, slack = rnd(&s) * 3.0f;
        if (shadow_clip_test_sphere(&k, c, r, py, lift, slack)) continue;
        passed++;
        const float kx = sd[0] / sd[1], kz = sd[2] / sd[1];
        for (int a = 0; a < 64; a++) {
            // Points of the sphere's surface, along the sun onto the plane,
            // drawn at a height within the slack
            const float th = 6.2831853f * rnd(&s), ph = 3.1415927f * rnd(&s);
            const float v[3] = {r * sinf(ph) * cosf(th), r * cosf(ph), r * sinf(ph) * sinf(th)};
            const float h = c[1] + v[1] - py;
            const float p[3] = {c[0] + v[0] - kx * h, py + lift + slack * (rnd(&s) * 2.0f - 1.0f), c[2] + v[2] - kz * h};
            const ShadowClipVert q = to_clip(vp, p);
            if (shadow_clip_outcode(&q, GX, GY)) wrong++;
        }
        // The old bound: the plane functions at the centre less r / ly times
        // the plane's whole normal; count shadows it would have sent to the
        // clipped path
        const float ly = sd[1] / sqrtf(sd[0] * sd[0] + sd[1] * sd[1] + sd[2] * sd[2]);
        const float h = c[1] - py;
        const float q[3] = {c[0] - kx * h, py + lift, c[2] - kz * h};
        for (int p = 0; p < SHADOW_CLIP_PLANES; p++) {
            const float *nn = k.plane[p];
            const float at = nn[0] * q[0] + nn[1] * q[1] + nn[2] * q[2] + nn[3];
            if (at - (r / ly) * sqrtf(nn[0] * nn[0] + nn[1] * nn[1] + nn[2] * nn[2]) <= 0.0f) {
                tighter++;
                break;
            }
        }
    }
    CHECK(passed > 200);
    CHECK(wrong == 0);
    CHECK(tighter > 0);
}

// The toolchain's fill of memory nobody wrote: 0xFEFEFEFE, about -1.7e38
static float fe_f(void) {
    const uint32_t u = 0xFEFEFEFEu;
    float f;
    memcpy(&f, &u, sizeof(f));
    return f;
}

// The checked form of the test (shadow_clip_test_needs()): every input it
// refuses answers the clipped path, before any arithmetic, for a sphere the
// test would otherwise send to the pinned path; sound input answers as the
// plain test; the slack's sign means nothing
static void test_sphere_inputs(void) {
    float vp[4][4];
    camera_vp(vp);
    ShadowClipTest t;
    const float sun[3] = {0.5f, 0.6f, 0.3f};
    shadow_clip_test_prepare_m(&t, vp, sun);
    const float ahead[3] = {0.0f, 40.0f, -900.0f};
    CHECK(!shadow_clip_test_sphere_checked(&t, ahead, 30.0f, 0.0f, 1.0f, 0.0f));
    const float big = SHADOW_CLIP_INPUT_MAX * 2.0f;
    const float bad[] = {nan_f(), inf_f(), -inf_f(), big, -big, fe_f()};
    const int nbad = (int)(sizeof(bad) / sizeof(bad[0]));
    int refused = 0;
    for (int i = 0; i < nbad; i++) {
        for (int axis = 0; axis < 3; axis++) {
            float c[3] = {ahead[0], ahead[1], ahead[2]};
            c[axis] = bad[i];
            refused += shadow_clip_test_sphere_checked(&t, c, 30.0f, 0.0f, 1.0f, 0.0f);
        }
        refused += shadow_clip_test_sphere_checked(&t, ahead, bad[i], 0.0f, 1.0f, 0.0f);
        refused += shadow_clip_test_sphere_checked(&t, ahead, 30.0f, bad[i], 1.0f, 0.0f);
        refused += shadow_clip_test_sphere_checked(&t, ahead, 30.0f, 0.0f, bad[i], 0.0f);
        refused += shadow_clip_test_sphere_checked(&t, ahead, 30.0f, 0.0f, 1.0f, bad[i]);
    }
    CHECK(refused == nbad * 7);
    // A radius below 0 (it would make the test more permissive): refused; -0
    // is 0
    CHECK(shadow_clip_test_sphere_checked(&t, ahead, -1.0f, 0.0f, 1.0f, 0.0f));
    CHECK(shadow_clip_test_sphere_checked(&t, ahead, -30.0f, 0.0f, 1.0f, 0.0f));
    CHECK(!shadow_clip_test_sphere_checked(&t, ahead, -0.0f, 0.0f, 1.0f, 0.0f));
    // Just under the bound: taken
    const float near_max = SHADOW_CLIP_INPUT_MAX * 0.5f;
    const float far_ahead[3] = {0.0f, 40.0f, -near_max};
    CHECK(shadow_clip_test_sphere_checked(&t, far_ahead, 30.0f, 0.0f, 1.0f, 0.0f) ==
          shadow_clip_test_sphere(&t, far_ahead, 30.0f, 0.0f, 1.0f, 0.0f));
    // The slack's sign: as its size (a negative one would have made the test
    // more permissive)
    ShadowClipTest top;
    const float up[3] = {0.0f, 1.0f, 0.0f};
    shadow_clip_test_prepare_m(&top, vp, up);
    const float high[3] = {0.0f, -100.0f, -400.0f};
    CHECK(!shadow_clip_test_sphere_checked(&top, high, 10.0f, -100.0f, 0.0f, 0.0f));
    CHECK(shadow_clip_test_sphere_checked(&top, high, 10.0f, -100.0f, 0.0f, 5000.0f));
    CHECK(shadow_clip_test_sphere_checked(&top, high, 10.0f, -100.0f, 0.0f, -5000.0f));
    // Sound input, random: the plain test's answer
    uint32_t s = 99u;
    int differ = 0;
    for (int n = 0; n < 2000; n++) {
        const float c[3] = {(rnd(&s) - 0.5f) * 3000.0f, rnd(&s) * 200.0f - 100.0f, -rnd(&s) * 2000.0f + 200.0f};
        const float r = rnd(&s) * 200.0f, lift = rnd(&s) * 5.0f, slack = rnd(&s) * 3.0f;
        differ += shadow_clip_test_sphere_checked(&t, c, r, -100.0f, lift, slack) !=
                  shadow_clip_test_sphere(&t, c, r, -100.0f, lift, slack);
    }
    CHECK(differ == 0);
}

// The camera of camera_vp() moved to (ex, ey, ez), still looking down -z
static void camera_vp_at(float m[4][4], float ex, float ey, float ez) {
    camera_vp(m);
    const float a = m[0][0], f = m[1][1], c = m[2][2], d = m[3][2];
    m[3][0] = -a * ex;
    m[3][1] = -f * ey;
    m[3][2] = -c * ez + d;
    m[3][3] = ez;                       // w = ez - z: the distance in front of the eye
}

// a * b of column-major 4x4 matrices (m[col][row]), as mat4_mul()
static void mul4(float out[4][4], const float a[4][4], const float b[4][4]) {
    for (int j = 0; j < 4; j++)
        for (int i = 0; i < 4; i++)
            out[j][i] = a[0][i] * b[j][0] + a[1][i] * b[j][1] + a[2][i] * b[j][2] + a[3][i] * b[j][3];
}

// The margin with the camera far from the origin: with the eye 6,000 units
// out, the plane function's terms are thousands while its value at a shadow
// by the eye is about 1, and float rounding is in proportion to the terms.
// Spheres whose shadow's nearest point lies just past w = 1 by a random
// amount, small radii on the view's axis (so the guard band lets them
// through), slanted suns: whatever the test sends to the pinned path keeps
// w >= 1 at the shadow's nearest point through the pinned path's own float
// chain, M = VP * S * model, as shadow.c builds it
static void test_far_camera(void) {
    const float eyes[2][3] = {{6000.0f, 100.0f, 6000.0f}, {-5500.0f, 100.0f, 6200.0f}};
    uint32_t s = 2024u;
    int passed = 0, wrong = 0, old_wrong = 0;
    for (int e = 0; e < 2; e++) {
        float vp[4][4];
        camera_vp_at(vp, eyes[e][0], eyes[e][1], eyes[e][2]);
        for (int n = 0; n < 20000; n++) {
            const float sd[3] = {(rnd(&s) * 2.0f - 1.0f) * 0.5f, 1.0f, (rnd(&s) * 2.0f - 1.0f) * 0.5f};
            ShadowClipTest t;
            shadow_clip_test_prepare_m(&t, vp, sd);
            const float kx = sd[0], kz = sd[2];
            const float r = 0.05f + rnd(&s) * 1.0f;
            const float py = 98.0f, lift = 1.0f;                // the drawn plane 1 unit under the eye
            const float delta = (n & 1) ? rnd(&s) * 0.5f : rnd(&s) * rnd(&s) * 0.01f;   // past w = 1: half tiny
            const float reach = sqrtf(1.0f + kz * kz);          // the eye plane's reach: n = (0, 0, -1)
            const float qz = eyes[e][2] - 1.0f - r * reach - delta;
            const float h = r + rnd(&s) * 20.0f;                // the sphere's height over the plane
            const float c[3] = {eyes[e][0] + (rnd(&s) - 0.5f) * 0.5f + kx * h, py + h, qz + kz * h};
            const bool clip = shadow_clip_test_sphere(&t, c, r, py, lift, 0.0f);
            // The pinned path's matrix: S (shadow.c, floor_y = py, sy = py + lift) times the model
            // (the unit sphere scaled by r at c)
            const float S[4][4] = {{1.0f, 0.0f, 0.0f, 0.0f}, {-kx, 0.0f, -kz, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f},
                                   {kx * py, py + lift, kz * py, 1.0f}};
            const float model[4][4] = {{r, 0.0f, 0.0f, 0.0f}, {0.0f, r, 0.0f, 0.0f}, {0.0f, 0.0f, r, 0.0f},
                                       {c[0], c[1], c[2], 1.0f}};
            float sm[4][4], m[4][4];
            mul4(sm, S, model);
            mul4(m, vp, sm);
            // w over the unit sphere is a . v + b: least at v = -a / |a|
            const float a[3] = {m[0][3], m[1][3], m[2][3]};
            const float len = sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
            const float v[3] = {-a[0] / len, -a[1] / len, -a[2] / len};
            const float w = m[0][3] * v[0] + m[1][3] * v[1] + m[2][3] * v[2] + m[3][3];
            if (!clip) {
                passed++;
                wrong += w < SHADOW_CLIP_PINNED_W;
            }
            // The first rounds' margin, relative to the value at the centre
            // alone: whether it let this one through as well, with w < 1
            const float hq = c[1] - py;
            const float q[3] = {c[0] - t.kx * hq, py + lift, c[2] - t.kz * hq};
            bool old_pinned = true;
            for (int k = 0; k < SHADOW_CLIP_PLANES; k++) {
                const float *nn = t.plane[k];
                const float at = nn[0] * q[0] + nn[1] * q[1] + nn[2] * q[2] + nn[3];
                if (!(at - r * t.reach[k] > SHADOW_CLIP_TEST_EPS * (1.0f + fabsf(at)))) old_pinned = false;
            }
            old_wrong += old_pinned && w < SHADOW_CLIP_PINNED_W;
        }
    }
    printf("  far camera: %d shadows to the pinned path, %d of them with a corner under w = 1 "
           "(with the margin at the centre's value alone: %d)\n", passed, wrong, old_wrong);
    CHECK(passed > 10000);
    CHECK(old_wrong > 0);               // the case exercises what the margin is for
    CHECK(wrong == 0);
}

// Two triangles that share an edge list it the opposite way round, and each
// cuts it as its own polygon runs. A triangle and the same triangle wound
// the other way list all three edges reversed: with every cut made from the
// edge's inside corner, the two give the same corners, to the last bit, for
// whatever planes they cross (with a cut made from the polygon's running
// order they differ in the last bits of the cut corners)
static void test_shared_edge(void) {
    uint32_t s = 4242u;
    int cuts = 0, missing = 0, compared = 0;
    for (int n = 0; n < 6000; n++) {
        ShadowClipVert v[3];
        for (int i = 0; i < 3; i++) {
            const float w = -40.0f + rnd(&s) * 240.0f;
            const float a = fabsf(w) + 1.0f;
            v[i] = (ShadowClipVert){(rnd(&s) - 0.5f) * 24.0f * a, (rnd(&s) - 0.5f) * 28.0f * a, rnd(&s) * w, w};
        }
        const ShadowClipVert fwd[3] = {v[0], v[1], v[2]}, rev[3] = {v[1], v[0], v[2]};
        ShadowClipVert of[SHADOW_CLIP_MAX_VERTS], orv[SHADOW_CLIP_MAX_VERTS];
        const int nf = shadow_clip_triangle(fwd, GX, GY, of), nr = shadow_clip_triangle(rev, GX, GY, orv);
        if (nf == 0 && nr == 0) continue;
        compared++;
        if (nf != nr) {
            missing++;
            continue;
        }
        if (nf > 3) cuts++;
        for (int i = 0; i < nf; i++) {
            bool twin = false;
            for (int k = 0; k < nr && !twin; k++) twin = !memcmp(&of[i], &orv[k], sizeof(of[i]));
            missing += !twin;
        }
    }
    CHECK(compared > 1000 && cuts > 500);
    CHECK(missing == 0);
}

// The corners a side or a top or bottom plane makes lie on that plane, as
// the eye's plane's do (test_near)
static void test_on_plane(void) {
    ShadowClipVert out[SHADOW_CLIP_MAX_VERTS];
    const float w = 10.0f;
    // Across the right plane only, then the top plane only
    const ShadowClipVert right[3] = {{0.0f, 0.0f, 0.0f, w}, {GX * w * 2.0f, 1.0f, 0.0f, w}, {0.0f, 2.0f, 0.0f, w}};
    const ShadowClipVert topp[3] = {{0.0f, 0.0f, 0.0f, w}, {1.0f, GY * w * 2.0f, 0.0f, w}, {2.0f, 0.0f, 0.0f, w}};
    const ShadowClipVert *tris[2] = {right, topp};
    const int planes[2] = {1, 3};
    for (int c = 0; c < 2; c++) {
        const int n = shadow_clip_triangle(tris[c], GX, GY, out);
        CHECK(n == 4);
        int on = 0;
        for (int i = 0; i < n; i++) on += fabsf(shadow_clip_dist(&out[i], planes[c], GX, GY)) < 1e-4f * w;
        CHECK(on == 2);
    }
    // The left and bottom planes, at once (a corner of the band)
    const ShadowClipVert corner[3] = {{0.0f, 0.0f, 0.0f, w}, {-GX * w * 3.0f, -GY * w * 3.0f, 0.0f, w},
                                      {-GX * w * 3.0f, 0.0f, 0.0f, w}};
    const int n = shadow_clip_triangle(corner, GX, GY, out);
    CHECK(n >= 3);
    int on2 = 0, on4 = 0;
    for (int i = 0; i < n; i++) {
        on2 += fabsf(shadow_clip_dist(&out[i], 2, GX, GY)) < 1e-4f * w;
        on4 += fabsf(shadow_clip_dist(&out[i], 4, GX, GY)) < 1e-4f * w;
    }
    CHECK(on2 >= 1 && on4 >= 1);
}

void run_shadow_clip_tests(void) {
    RUN_TEST(test_guard);
    RUN_TEST(test_inside);
    RUN_TEST(test_outside);
    RUN_TEST(test_near);
    RUN_TEST(test_guard_corner);
    RUN_TEST(test_refused);
    RUN_TEST(test_cut_band);
    RUN_TEST(test_random);
    RUN_TEST(test_sphere);
    RUN_TEST(test_sphere_inputs);
    RUN_TEST(test_far_camera);
    RUN_TEST(test_shared_edge);
    RUN_TEST(test_on_plane);
}

#ifndef SHADOW_CLIP_CALC_H
#define SHADOW_CLIP_CALC_H

// The arithmetic of a projected shadow clipped beside the camera (Phase 4
// SH2; shadow_ground.h "Clipped projection", docs/LIGHTING.md "Long shadows
// beside the camera"): pure, header-only, host-tested in
// tests/host/test_shadow_clip.c.
//
// shadow.c's pinned projection drops a triangle that has a corner behind the
// eye's plane (clip w under SHADOW_CLIP_W_MIN) or outside the guard band
// (ENGINE_GUARD_*): a long shadow whose triangles reach under the camera
// loses them one by one. Here such a triangle is cut, in homogeneous clip
// space, against the planes
//     w >= SHADOW_CLIP_W_MIN,   |x| <= gx w,   |y| <= gy w
// (gx, gy the guard band in clip space, a few pixels inside it), one plane
// after the other (Sutherland-Hodgman); what is left is a convex polygon of
// at most SHADOW_CLIP_MAX_VERTS corners, drawn as a fan. Depth is
// interpolated in clip space with the rest, so a cut corner lies on its
// triangle's plane.

#include <stdbool.h>
#include <stdint.h>
#include <math.h>
#include "shadow_ground_calc.h"         // shadow_ground_finite()
#include "../engine/engine_config.h"
#include "../engine/hot.h"              // ENGINE_NOINIT only

// The pinned projection's own eye plane: shadow.c's shadow_project() drops
// a corner whose clip w (the distance along the view) is under the literal
// 1.0 there. The _auto calls' test asks against this plane, whether the
// pinned path loses triangles, whatever the cut below uses. Not a tunable:
// it follows shadow.c
#define SHADOW_CLIP_PINNED_W 1.0f
// The eye's plane the clipped path cuts at: a corner nearer than this is cut
// away. Not the camera's near plane: what lies between the two is drawn at
// depth 0, as the pinned code draws it. Compile-time (-D in CFLAGS), above 0
// and at most SHADOW_CLIP_PINNED_W: above it the clipped path would drop what
// the pinned path draws (a shadow would change where it changes path); below
// it the clipped path also draws corners nearer than the pinned path ever does
#ifndef SHADOW_CLIP_W_MIN
#define SHADOW_CLIP_W_MIN 1.0f
#endif
_Static_assert(SHADOW_CLIP_W_MIN > 0.0f && SHADOW_CLIP_W_MIN <= SHADOW_CLIP_PINNED_W,
               "SHADOW_CLIP_W_MIN: above 0, at most the pinned projection's plane (SHADOW_CLIP_PINNED_W)");
// How far inside the guard band a corner the _auto test lets through lies
// (screen pixels): the test is made in clip space, and the divide and the
// rounding after it must not carry a corner past ENGINE_GUARD_* (the RDP's
// fixed-point limits). At least 1
#ifndef SHADOW_CLIP_GUARD_SAFETY
#define SHADOW_CLIP_GUARD_SAFETY 8.0f
#endif
_Static_assert(SHADOW_CLIP_GUARD_SAFETY >= 1.0f && SHADOW_CLIP_GUARD_SAFETY < ENGINE_GUARD_MARGIN,
               "SHADOW_CLIP_GUARD_SAFETY: 1 pixel or more, inside the guard band");
// How far outside a plane a cut corner may lie through rounding, relative to
// its w (a pixel is about 1 / 160 of w along x): the cut's own rounding is a
// few units in the seventh digit
#define SHADOW_CLIP_TOLERANCE 1e-4f
#define SHADOW_CLIP_PLANES    5
// A triangle cut by every plane: each cut adds at most one corner
#define SHADOW_CLIP_MAX_VERTS (3 + SHADOW_CLIP_PLANES)

// A corner in homogeneous clip space: what mat4_mul_vec3() gives through the
// projection's matrix
typedef struct {
    float x, y, z, w;
} ShadowClipVert;

// The guard band in clip space along one axis: a corner at |x| / w up to this
// lands within `margin - safety` pixels outside a screen of `screen` pixels
static inline float shadow_clip_guard(float margin, float screen, float safety) {
    return 1.0f + 2.0f * (margin - safety) / screen;
}
#define SHADOW_CLIP_GX shadow_clip_guard(ENGINE_GUARD_MARGIN, (float)ENGINE_SCREEN_W, SHADOW_CLIP_GUARD_SAFETY)
#define SHADOW_CLIP_GY shadow_clip_guard(ENGINE_GUARD_MARGIN, (float)ENGINE_SCREEN_H, SHADOW_CLIP_GUARD_SAFETY)
// The clipped path's band: this many pixels around the screen. A triangle of
// the clipped path with a corner outside it (or behind the eye's plane) is
// cut against it; one inside it is drawn as it is, as the pinned projection
// draws it. The same band decides and cuts, so two triangles that share an
// edge cut it at the same points (no T-junction where one is cut and the
// other not). Not the guard band: what lies outside the screen is not drawn
// either way, but the RDP walks every scanline of a triangle, on screen or
// not, and a corner cut at the guard band's edge leaves it a thousand lines
// below the screen to walk
#ifndef SHADOW_CLIP_CUT_MARGIN
#define SHADOW_CLIP_CUT_MARGIN 32.0f
#endif
_Static_assert(SHADOW_CLIP_CUT_MARGIN >= 0.0f && SHADOW_CLIP_CUT_MARGIN <= ENGINE_GUARD_MARGIN - SHADOW_CLIP_GUARD_SAFETY,
               "SHADOW_CLIP_CUT_MARGIN: from the screen's edge to the guard band's, less SHADOW_CLIP_GUARD_SAFETY");
#define SHADOW_CLIP_CUT_GX shadow_clip_guard(SHADOW_CLIP_CUT_MARGIN, (float)ENGINE_SCREEN_W, 0.0f)
#define SHADOW_CLIP_CUT_GY shadow_clip_guard(SHADOW_CLIP_CUT_MARGIN, (float)ENGINE_SCREEN_H, 0.0f)

// A corner's signed distance to plane k (0: the eye's plane, 1 and 2: right
// and left, 3 and 4: top and bottom); 0 or more is inside
static inline float shadow_clip_dist(const ShadowClipVert *v, int k, float gx, float gy) {
    switch (k) {
    case 0:  return v->w - SHADOW_CLIP_W_MIN;
    case 1:  return gx * v->w - v->x;
    case 2:  return gx * v->w + v->x;
    case 3:  return gy * v->w - v->y;
    default: return gy * v->w + v->y;
    }
}

static inline bool shadow_clip_vert_finite(const ShadowClipVert *v) {
    return shadow_ground_finite(v->x) && shadow_ground_finite(v->y) && shadow_ground_finite(v->z) &&
           shadow_ground_finite(v->w);
}

// The planes a corner lies outside of, one bit each (bit k: plane k)
static inline unsigned shadow_clip_outcode(const ShadowClipVert *v, float gx, float gy) {
    unsigned code = 0;
    for (int k = 0; k < SHADOW_CLIP_PLANES; k++) {
        if (shadow_clip_dist(v, k, gx, gy) < 0.0f) code |= 1u << k;
    }
    return code;
}

// The triangle cut by the planes: the corners of what is left, in order,
// into out[], and their count (3 to SHADOW_CLIP_MAX_VERTS); 0 when nothing
// is left (the triangle wholly outside a plane) or the input is refused (a
// coordinate that is not finite: rdpq_triangle() converts to fixed point,
// which traps on NaN and overflow). A triangle inside every plane comes out
// as it went in. A cut whose arithmetic leaves a corner that is not finite,
// or that would add more corners than a convex cut can (a triangle so thin
// that rounding bends it), is refused too. An edge is cut by interpolating
// from its corner inside the plane toward the one outside, whichever order
// the triangle lists them in: two triangles that share an edge cut it at the
// same point, to the last bit (no crack or overlap between them)
static inline int shadow_clip_triangle(const ShadowClipVert tri[3], float gx, float gy,
                                       ShadowClipVert out[SHADOW_CLIP_MAX_VERTS]) {
    unsigned any = 0, all = ~0u;
    for (int i = 0; i < 3; i++) {
        if (!shadow_clip_vert_finite(&tri[i])) return 0;
        const unsigned c = shadow_clip_outcode(&tri[i], gx, gy);
        any |= c;
        all &= c;
    }
    if (all) return 0;                          // every corner outside one plane
    for (int i = 0; i < 3; i++) out[i] = tri[i];
    if (!any) return 3;
    ShadowClipVert tmp[SHADOW_CLIP_MAX_VERTS] ENGINE_NOINIT;   // written before it is read
    ShadowClipVert *src = out, *dst = tmp;
    int n = 3;
    for (int k = 0; k < SHADOW_CLIP_PLANES; k++) {
        if (!(any & (1u << k))) continue;
        int m = 0;
        for (int i = 0; i < n; i++) {
            const ShadowClipVert *a = &src[i], *b = &src[i + 1 < n ? i + 1 : 0];
            const float da = shadow_clip_dist(a, k, gx, gy), db = shadow_clip_dist(b, k, gx, gy);
            if (da >= 0.0f) {
                if (m >= SHADOW_CLIP_MAX_VERTS) return 0;
                dst[m++] = *a;
            }
            if ((da >= 0.0f) != (db >= 0.0f)) {
                if (m >= SHADOW_CLIP_MAX_VERTS) return 0;
                // From the inside corner p (distance dp >= 0) toward the
                // outside one q (dq < 0): the signs differ, never 0 / 0
                const ShadowClipVert *p = da >= 0.0f ? a : b, *q = da >= 0.0f ? b : a;
                const float dp = da >= 0.0f ? da : db, dq = da >= 0.0f ? db : da;
                const float t = dp / (dp - dq);
                dst[m++] = (ShadowClipVert){p->x + t * (q->x - p->x), p->y + t * (q->y - p->y),
                                            p->z + t * (q->z - p->z), p->w + t * (q->w - p->w)};
            }
        }
        if (m < 3) return 0;
        ShadowClipVert *swap = src;
        src = dst;
        dst = swap;
        n = m;
    }
    // Each corner inside every plane but for rounding: a cut of coordinates
    // so large that the rounding of its sums is larger than the coordinates
    // it should leave (a corner of 1e37 against one of 2) is refused, not
    // drawn somewhere else
    for (int i = 0; i < n; i++) {
        const ShadowClipVert *v = &src[i];
        if (!shadow_clip_vert_finite(v)) return 0;
        const float tol = -SHADOW_CLIP_TOLERANCE * (fabsf(v->w) + 1.0f);
        for (int k = 0; k < SHADOW_CLIP_PLANES; k++) {
            if (!(shadow_clip_dist(v, k, gx, gy) >= tol)) return 0;
        }
        if (src != out) out[i] = *v;
    }
    return n;
}

// A corner on screen as shadow.c's shadow_project() maps it (x, y in pixels,
// the depth z / w * 0.5 + half_depth clamped to 0..1); false when it would
// not be drawable: not in front of the eye, a coordinate not finite, or
// outside ENGINE_GUARD_* (none that shadow_clip_triangle() gave)
static inline bool shadow_clip_to_screen(const ShadowClipVert *v, float half_depth, float out[3]) {
    if (!(v->w > 0.0f) || !shadow_clip_vert_finite(v)) return false;
    const float inv_w = 1.0f / v->w;
    const float x = (v->x * inv_w * 0.5f + 0.5f) * (float)ENGINE_SCREEN_W;
    const float y = (1.0f - (v->y * inv_w * 0.5f + 0.5f)) * (float)ENGINE_SCREEN_H;
    float depth = v->z * inv_w * 0.5f + half_depth;
    if (!shadow_ground_finite(x) || !shadow_ground_finite(y) || !shadow_ground_finite(depth)) return false;
    if (x < ENGINE_GUARD_X_MIN || x > ENGINE_GUARD_X_MAX || y < ENGINE_GUARD_Y_MIN || y > ENGINE_GUARD_Y_MAX)
        return false;
    if (depth < 0.0f) depth = 0.0f;
    if (depth > 1.0f) depth = 1.0f;
    out[0] = x;
    out[1] = y;
    out[2] = depth;
    return true;
}

// --- Which path a projected shadow takes (the _auto calls) ---
//
// The shadow of a caster's bounding sphere (centre c, radius r, world space)
// projected along the sun onto the plane y = plane_y and drawn at
// plane_y + lift is a flat ellipse: its points are Q + D v, |v| <= r, with Q
// the centre moved along the sun onto the plane and D the projection's shear
// (x - kx y, z - kz y; k the sun's horizontal direction over its height).
// The lowest value of a plane's function n . p + d over it is exactly
// n . Q + d - r |D^T n|, |D^T n| = sqrt(n0^2 + n2^2 + (n0 kx + n2 kz)^2):
// the shadow lies inside the plane when that is above zero. The five planes
// are the pinned path's eye plane (SHADOW_CLIP_PINNED_W) and the guard band
// (SHADOW_CLIP_GUARD_SAFETY inside ENGINE_GUARD_*) as linear functions of the
// world point through the camera's view-projection, so one test per camera
// and sun is prepared (five square roots) and asked per caster (a few
// multiplications). Exact for the ellipse, conservative for the shadow inside
// it: a shadow the test sends to the clipped path may need no cut, one it
// lets through loses nothing. The drawn plane may move up or down by `slack`
// (a proxy drawn in pieces at several lifts): the planes' y terms take that
// too. The sphere is the caller's: for a mesh, mesh_world_sphere()'s (the
// local radius times the matrix's longest column), which does not hold the
// mesh under a matrix with shear, a non-uniform scale after a rotation among
// them (the pinned cull has the same limit).

// What the test keeps for one camera and sun
typedef struct {
    float plane[SHADOW_CLIP_PLANES][4];     // n0, n1, n2, d: the plane's function of a world point
    float reach[SHADOW_CLIP_PLANES];        // |D^T n|: what an ellipse of radius 1 reaches along it
    float kx, kz;                           // the sun's shear
    bool  sun;                              // false: the sun too low for a shadow (the pinned code
                                            //   draws none; nothing to clip)
} ShadowClipTest;

// How far inside every plane the test wants a shadow, relative to the size of
// the terms of the plane's function at its centre (|n0 q0| + |n1 q1| + |n2 q2|
// + |d| and the reach): the test and the pinned path's VP * S * model chain
// both round in proportion to their terms, which a camera far from the origin
// makes large while their sum stays small
#define SHADOW_CLIP_TEST_EPS 1e-5f
// The largest magnitude of a coordinate, radius, height or slack the checked
// test takes (world units): past it, or not finite, the answer is the clipped
// path, before any arithmetic (debug builds trap on a float overflow, and the
// toolchain's 0xFE fill is a float of about -1.7e38)
#ifndef SHADOW_CLIP_INPUT_MAX
#define SHADOW_CLIP_INPUT_MAX 1.0e6f
#endif
_Static_assert(SHADOW_CLIP_INPUT_MAX > 0.0f && SHADOW_CLIP_INPUT_MAX <= 1.0e12f,
               "SHADOW_CLIP_INPUT_MAX: above 0, small enough that its products with the planes stay finite");
// The lowest sun a projected shadow is drawn for (light direction's y over
// its length, as shadow.c's literal 0.05 for a unit direction)
#define SHADOW_CLIP_SUN_Y_MIN 0.05f

// m: the camera's view-projection (column-major, m[col][row]: mat4_t.m);
// L: the light's direction toward the sun
static inline void shadow_clip_test_prepare_m(ShadowClipTest *t, const float m[4][4], const float L[3]) {
    t->sun = shadow_ground_finite(L[1]) && L[1] >= SHADOW_CLIP_SUN_Y_MIN;
    t->kx = t->sun ? L[0] / L[1] : 0.0f;
    t->kz = t->sun ? L[2] / L[1] : 0.0f;
    const float gx = SHADOW_CLIP_GX, gy = SHADOW_CLIP_GY;
    // Rows of the view-projection as linear functions: x, y, w
    float rx[4], ry[4], rw[4];
    for (int j = 0; j < 4; j++) {
        rx[j] = m[j][0];
        ry[j] = m[j][1];
        rw[j] = m[j][3];
    }
    for (int j = 0; j < 4; j++) {
        t->plane[0][j] = rw[j];
        t->plane[1][j] = gx * rw[j] - rx[j];
        t->plane[2][j] = gx * rw[j] + rx[j];
        t->plane[3][j] = gy * rw[j] - ry[j];
        t->plane[4][j] = gy * rw[j] + ry[j];
    }
    t->plane[0][3] -= SHADOW_CLIP_PINNED_W;
    for (int k = 0; k < SHADOW_CLIP_PLANES; k++) {
        const float *n = t->plane[k];
        const float s = n[0] * t->kx + n[2] * t->kz;
        t->reach[k] = sqrtf(n[0] * n[0] + n[2] * n[2] + s * s);
    }
}

// Whether the shadow of the sphere (c, r) onto plane_y, drawn plane_lift
// above it (ShadowConfig.offset + lift) or up to `slack` above or below that,
// may lose triangles in the pinned projection: true sends it to the clipped
// path; false for a sun too low (nothing is drawn). For sound input only:
// finite, of a size SHADOW_CLIP_INPUT_MAX bounds, r and slack 0 or more (the
// engine's own callers pass that; shadow_clip_test_sphere_checked() checks)
static inline bool shadow_clip_test_sphere(const ShadowClipTest *t, const float c[3], float r, float plane_y,
                                           float plane_lift, float slack) {
    if (!t->sun) return false;
    const float h = c[1] - plane_y;
    const float q[3] = {c[0] - t->kx * h, plane_y + plane_lift, c[2] - t->kz * h};
    for (int k = 0; k < SHADOW_CLIP_PLANES; k++) {
        const float *n = t->plane[k];
        const float p0 = n[0] * q[0], p1 = n[1] * q[1], p2 = n[2] * q[2];
        const float at = p0 + p1 + p2 + n[3];
        const float rr = r * t->reach[k], sl = slack * fabsf(n[1]);
        const float low = at - rr - sl;
        if (!shadow_ground_finite(low)) return true;
        const float size = fabsf(p0) + fabsf(p1) + fabsf(p2) + fabsf(n[3]) + rr + sl;
        if (!(low > SHADOW_CLIP_TEST_EPS * (1.0f + size))) return true;
    }
    return false;
}

// |v| under SHADOW_CLIP_INPUT_MAX, by its bits (NaN and infinity lie above
// every finite magnitude): nothing converted, nothing to trap
static inline bool shadow_clip_input_ok(float v) {
    const float most = SHADOW_CLIP_INPUT_MAX;
    uint32_t b, m;
    memcpy(&b, &v, sizeof(b));
    memcpy(&m, &most, sizeof(m));
    return (b & 0x7FFFFFFFu) < m;
}

// shadow_clip_test_sphere() for input from anywhere: true (the clipped path,
// which refuses what it cannot draw) when a coordinate, the radius, the
// plane's height, its lift or the slack is not finite or past
// SHADOW_CLIP_INPUT_MAX in size, or the radius is below 0. The slack's sign
// means nothing: the drawn plane may lie |slack| above or below the lifted one
static inline bool shadow_clip_test_sphere_checked(const ShadowClipTest *t, const float c[3], float r, float plane_y,
                                                   float plane_lift, float slack) {
    if (!shadow_clip_input_ok(c[0]) || !shadow_clip_input_ok(c[1]) || !shadow_clip_input_ok(c[2]) ||
        !shadow_clip_input_ok(r) || !(r >= 0.0f) || !shadow_clip_input_ok(plane_y) ||
        !shadow_clip_input_ok(plane_lift) || !shadow_clip_input_ok(slack))
        return true;
    return shadow_clip_test_sphere(t, c, r, plane_y, plane_lift, fabsf(slack));
}

#endif

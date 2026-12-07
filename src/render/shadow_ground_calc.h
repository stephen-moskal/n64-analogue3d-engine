#ifndef SHADOW_GROUND_CALC_H
#define SHADOW_GROUND_CALC_H

// The arithmetic of shadows on ground other than the floor plane (Phase 4
// T5b; shadow_ground.h, docs/LIGHTING.md "Shadows on other ground"): the
// blob's size and its fade with height, as shadow_draw_blob() has them, and
// its corners in the plane of a ground point and normal; since SH1 the
// strength of a blended shadow and the shape of a soft blob, since SH2 its
// fade by distance (the clipper is shadow_clip_calc.h's). No rendering
// calls: header-only (static inline), host-tested in
// tests/host/test_shadow_ground.c.

#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include "../math/vec3.h"

// A point of the ground under a caster and the ground's normal there,
// pointing up (y > 0; any length: it is normalised where it is used). What a
// height field's sample gives (heightfield_sample(): height and normal), or a
// box's top (normal straight up)
typedef struct {
    vec3_t point;
    vec3_t normal;
} ShadowGround;

// Ground steeper than this (the normal's y once normalised: about 78
// degrees) holds no blob: the square dropped onto it would reach five times
// its size up and down the slope. Compile-time: -D in CFLAGS
#ifndef SHADOW_GROUND_MIN_NORMAL_Y
#define SHADOW_GROUND_MIN_NORMAL_Y 0.2f
#endif

// Whether a float is finite, from its bits: -ffast-math may fold an
// isfinite() or a NaN compare away (CLAUDE.md, "unchecked floats")
static inline bool shadow_ground_finite(float f) {
    uint32_t u;
    memcpy(&u, &f, sizeof(u));
    return (u & 0x7F800000u) != 0x7F800000u;
}

// The blob's half side, shadow_draw_blob()'s rule: blob_radius times the
// caster's bound over `reference` (SHADOW_BLOB_REFERENCE_BOUND), that ratio
// clamped to 0.5..2; a bound of 0 or less (or not finite): blob_radius
static inline float shadow_blob_half(float blob_radius, float bound, float reference) {
    float r = blob_radius;
    if (bound > 0.0f && reference > 0.0f && shadow_ground_finite(bound)) {
        float s = bound / reference;
        if (s < 0.5f) s = 0.5f;
        if (s > 2.0f) s = 2.0f;
        r *= s;
    }
    return r;
}

// What a blob's size is multiplied by for a caster `height` above the
// ground: 1 on the ground (and below it: a caster that stands in the ground
// up to its base), falling in a straight line to 1 - shrink at max_height;
// 0 above max_height or for a height that is not finite: no blob, the
// cut-off shadow_draw_blob() has (SHADOW_BLOB_MAX_HEIGHT). shrink 0 keeps
// the size up to the cut-off, as the floor's blob does; it is clamped to 0..1
static inline float shadow_blob_height_scale(float height, float max_height, float shrink) {
    if (!shadow_ground_finite(height) || !(height <= max_height)) return 0.0f;
    if (height <= 0.0f || !(shrink > 0.0f) || !(max_height > 0.0f)) return 1.0f;
    if (shrink > 1.0f) shrink = 1.0f;
    return 1.0f - shrink * (height / max_height);
}

// The ground's unit normal; false when it is not finite, has no length or is
// steeper than SHADOW_GROUND_MIN_NORMAL_Y (or points down)
static inline bool shadow_ground_unit_normal(const ShadowGround *g, vec3_t *out) {
    const vec3_t n = g->normal;
    if (!shadow_ground_finite(n.x) || !shadow_ground_finite(n.y) || !shadow_ground_finite(n.z)) return false;
    const float len2 = n.x * n.x + n.y * n.y + n.z * n.z;
    if (!(len2 > 1e-12f) || !shadow_ground_finite(len2)) return false;
    const float inv = 1.0f / sqrtf(len2);
    *out = (vec3_t){n.x * inv, n.y * inv, n.z * inv};
    return out->y >= SHADOW_GROUND_MIN_NORMAL_Y;
}

// The height of the ground's plane above (x, z): the plane through g->point
// with g->normal. False where shadow_ground_unit_normal() is false
static inline bool shadow_ground_plane_y(const ShadowGround *g, float x, float z, float *out_y) {
    vec3_t n;
    if (!shadow_ground_unit_normal(g, &n)) return false;
    *out_y = g->point.y - (n.x * (x - g->point.x) + n.z * (z - g->point.z)) / n.y;
    return shadow_ground_finite(*out_y);
}

// The blob's four corners: the floor blob's square of half side `half`
// around (cx, cz), dropped straight down (or up) onto the ground's plane, so
// that seen from above it covers what the floor's blob covers, then moved
// `lift` along the unit normal (above the surface, against the depth test).
// Corner order as shadow_draw_blob()'s: -x-z, +x-z, +x+z, -x+z (two triangles
// 0-1-2, 0-2-3). False (out unchanged) where shadow_ground_unit_normal() is
// false or a corner is not finite
static inline bool shadow_ground_quad(const ShadowGround *g, float cx, float cz, float half, float lift,
                                      vec3_t out[4]) {
    vec3_t n;
    if (!shadow_ground_unit_normal(g, &n)) return false;
    const float gx = -n.x / n.y, gz = -n.z / n.y;     // the plane's rise along x and z
    vec3_t q[4];
    for (int k = 0; k < 4; k++) {
        const float x = cx + ((k == 1 || k == 2) ? half : -half);
        const float z = cz + ((k >= 2) ? half : -half);
        const float y = g->point.y + gx * (x - g->point.x) + gz * (z - g->point.z);
        q[k] = (vec3_t){x + lift * n.x, y + lift * n.y, z + lift * n.z};
        if (!shadow_ground_finite(q[k].x) || !shadow_ground_finite(q[k].y) || !shadow_ground_finite(q[k].z))
            return false;
    }
    memcpy(out, q, sizeof(q));
    return true;
}

// A round blob (ShadowGroundConfig.sides above 4): a regular polygon of
// `sides` corners inscribed in the circle of `radius` around (cx, cz), each
// corner dropped onto the ground's plane and lifted as the quad's are. The
// first corner lies toward -x-z as the quad's does, the others follow in the
// quad's order (seen from above: -z to +x to +z); drawn as a fan from the
// first corner, sides - 2 triangles. A blob of radius `half` is as wide as
// the quad of half side `half` and covers pi/4 of its area at most.
// SHADOW_GROUND_MAX_SIDES caps the count (the corners live on the stack)
#ifndef SHADOW_GROUND_MAX_SIDES
#define SHADOW_GROUND_MAX_SIDES 12
#endif
// What ShadowGroundConfig.sides means: below 5 (0 included) the quad, as
// shadow_draw_blob() draws it; 5 and up a polygon of that many corners, at
// most SHADOW_GROUND_MAX_SIDES
static inline int shadow_ground_sides(int sides) {
    if (sides < 5) return 4;
    return sides > SHADOW_GROUND_MAX_SIDES ? SHADOW_GROUND_MAX_SIDES : sides;
}

// The polygon's corners into out[0 .. sides - 1] (sides from
// shadow_ground_sides(), 5 or more). False (out unchanged) where
// shadow_ground_unit_normal() is false, the radius is not positive and finite
// or a corner is not finite
static inline bool shadow_ground_polygon(const ShadowGround *g, float cx, float cz, float radius, int sides,
                                         float lift, vec3_t out[]) {
    vec3_t n;
    if (sides < 5 || sides > SHADOW_GROUND_MAX_SIDES) return false;
    if (!shadow_ground_finite(radius) || !(radius > 0.0f)) return false;
    if (!shadow_ground_unit_normal(g, &n)) return false;
    const float gx = -n.x / n.y, gz = -n.z / n.y;
    // The first corner at 225 degrees (-x, -z), turning toward +x first:
    // angles grow from -x through -z to +x, as the quad's corners run; each
    // corner the one before turned by the step (one sine and one cosine a
    // blob, not one a corner). Two passes, the corners checked before any is
    // written: no array of its own (the caller's frame lies under the shadow
    // pass, shadow_ground.c)
    const float step = 6.28318531f / (float)sides;
    const float cs = cosf(step), sn = sinf(step);
    for (int pass = 0; pass < 2; pass++) {
        float c = -0.70710678f, s = -0.70710678f;
        for (int k = 0; k < sides; k++) {
            const float x = cx + radius * c;
            const float z = cz + radius * s;
            const float y = g->point.y + gx * (x - g->point.x) + gz * (z - g->point.z);
            const vec3_t p = {x + lift * n.x, y + lift * n.y, z + lift * n.z};
            if (pass == 1) out[k] = p;
            else if (!shadow_ground_finite(p.x) || !shadow_ground_finite(p.y) || !shadow_ground_finite(p.z))
                return false;
            const float t = c * cs - s * sn;
            s = s * cs + c * sn;
            c = t;
        }
    }
    return true;
}

// The point of the ground's plane over (x, z), moved `lift` along its unit
// normal: a soft blob's centre. False (out unchanged) where
// shadow_ground_unit_normal() is false or the point is not finite
static inline bool shadow_ground_point(const ShadowGround *g, float x, float z, float lift, vec3_t *out) {
    vec3_t n;
    float y;
    if (!shadow_ground_finite(x) || !shadow_ground_finite(z) || !shadow_ground_finite(lift)) return false;
    if (!shadow_ground_plane_y(g, x, z, &y) || !shadow_ground_unit_normal(g, &n)) return false;
    const vec3_t p = {x + lift * n.x, y + lift * n.y, z + lift * n.z};
    if (!shadow_ground_finite(p.x) || !shadow_ground_finite(p.y) || !shadow_ground_finite(p.z)) return false;
    *out = p;
    return true;
}

// --- Blended shadows (Phase 4 SH1; shadow_ground.h, "Blended shadows") ---

// How strongly a blended shadow darkens what lies under it, as the alpha
// (0..255) of the pass's colour: lo + (hi - lo) x darkness, ShadowConfig's
// darkness clamped to 0..1 (a value that is not finite reads as 0, as the
// frame's copy of the lighting reads it), lo and hi to 0..1. The blender
// draws colour x alpha + framebuffer x (1 - alpha): with a black colour the
// ground keeps 1 - alpha of its brightness
static inline uint8_t shadow_blend_alpha(float darkness, float lo, float hi) {
    float d = shadow_ground_finite(darkness) ? darkness : 0.0f;
    d = d < 0.0f ? 0.0f : d > 1.0f ? 1.0f : d;
    lo = shadow_ground_finite(lo) ? (lo < 0.0f ? 0.0f : lo > 1.0f ? 1.0f : lo) : 0.0f;
    hi = shadow_ground_finite(hi) ? (hi < 0.0f ? 0.0f : hi > 1.0f ? 1.0f : hi) : 0.0f;
    const float a = (lo + (hi - lo) * d) * 255.0f + 0.5f;
    return (uint8_t)(a < 0.0f ? 0.0f : a > 255.0f ? 255.0f : a);
}

// A soft blob's core (ShadowBlend.soft_core): the part of its radius drawn at
// full strength, fading to nothing at the rim. 0 is a cone (full strength at
// the centre only); at most SHADOW_SOFT_CORE_MAX, a value that is not finite
// or below 0 reads as 0
#ifndef SHADOW_SOFT_CORE_MAX
#define SHADOW_SOFT_CORE_MAX 0.9f
#endif
static inline float shadow_soft_core(float core) {
    if (!shadow_ground_finite(core) || !(core > 0.0f)) return 0.0f;
    return core > SHADOW_SOFT_CORE_MAX ? SHADOW_SOFT_CORE_MAX : core;
}

// The triangles a soft blob of `sides` corners (shadow_ground_sides()) draws:
// a cone is a fan from its centre, one a side; with a core, the core's polygon
// (sides - 2) and the ring from it to the rim (two a side)
static inline int shadow_soft_triangles(int sides, float core) {
    return shadow_soft_core(core) > 0.0f ? sides - 2 + 2 * sides : sides;
}

// --- The fade by distance (Phase 4 SH2; shadow_ground.h, "Fade by distance") ---

// The largest band end a fade takes (world units): a band past it reads as
// off, so that its square cannot overflow (debug builds trap on a float
// overflow: libdragon enables the FPU's traps)
#ifndef SHADOW_FADE_MAX_DISTANCE
#define SHADOW_FADE_MAX_DISTANCE 1.0e6f
#endif
_Static_assert(SHADOW_FADE_MAX_DISTANCE > 0.0f && SHADOW_FADE_MAX_DISTANCE <= 1.0e18f,
               "SHADOW_FADE_MAX_DISTANCE: above 0, at most 1e18 (its square must stay a finite float)");

// Whether a band fades at all: its end is above 0 and at most
// SHADOW_FADE_MAX_DISTANCE (0, the default, is off; so is the toolchain's
// 0xFE pattern, a negative float). Tested by its bits before any arithmetic:
// a positive float orders as its bits, NaN and infinity above every finite one
static inline bool shadow_fade_on(float start, float end) {
    (void)start;
    const float most = SHADOW_FADE_MAX_DISTANCE;
    uint32_t e, m;
    memcpy(&e, &end, sizeof(e));
    memcpy(&m, &most, sizeof(m));
    return e != 0u && !(e & 0x80000000u) && e <= m;
}

// A caster's strength factor for its squared distance from the eye: 1 up to
// `start`, 0 from `end`, a straight line in the distance between (one sqrtf,
// for a caster inside the band only). A band that is off: 1. A start below 0
// or not finite reads as 0, one past the end as the end (a hard cut there).
// A distance that is not finite: 0, no shadow
static inline float shadow_fade_factor(float dist2, float start, float end) {
    if (!shadow_fade_on(start, end)) return 1.0f;
    if (!shadow_ground_finite(dist2)) return 0.0f;
    uint32_t sb, eb;
    memcpy(&sb, &start, sizeof(sb));
    memcpy(&eb, &end, sizeof(eb));
    const float s = !shadow_ground_finite(start) || (sb & 0x80000000u) ? 0.0f : sb > eb ? end : start;
    if (dist2 >= end * end) return 0.0f;
    if (dist2 <= s * s) return 1.0f;
    return (end - sqrtf(dist2)) / (end - s);    // dist2 strictly between: end > s
}

// A pass's strength (an alpha, 0..255) times a fade factor, rounded; a
// factor outside 0..1 is clamped, one that is not finite reads as 1 (the
// caster as without a fade)
static inline uint8_t shadow_fade_alpha(uint8_t alpha, float factor) {
    float f = shadow_ground_finite(factor) ? factor : 1.0f;
    f = f < 0.0f ? 0.0f : f > 1.0f ? 1.0f : f;
    return (uint8_t)((float)alpha * f + 0.5f);
}

#endif

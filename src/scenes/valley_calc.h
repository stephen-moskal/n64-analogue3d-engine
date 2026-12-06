#ifndef VALLEY_CALC_H
#define VALLEY_CALC_H

/*
 * The shrine valley's arithmetic (valley_fx.c, valley_scene.c): pure, without
 * rendering dependencies, checked by tests/host/test_valley.c.
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include "../math/vec3.h"

// --- What stands in the valley (Blender units: x right, y up the valley, z up) ---
//
// Copied from assets/blender/valley_art.py, which builds the model and writes
// the walker's height field from the same tables: tests/host/test_valley.c
// checks these against the field's posts and heights in
// assets/terrain/valley.json, so a lantern moved in the script and not here
// (its flame and shadow left behind) fails the host tests

// The sixteen lanterns' feet: valley_art.py's LANTERNS
static const float valley_lantern_at[][3] = {
    {-2.9f, 12.0f, 0.0f}, {2.9f, 12.0f, 0.0f}, {-2.9f, 18.0f, 0.0f}, {2.9f, 18.0f, 0.0f},
    {-2.9f, 24.0f, 0.0f}, {2.9f, 24.0f, 0.0f}, {-2.9f, 38.0f, 3.0f}, {2.9f, 38.0f, 3.0f},
    {-2.9f, 44.0f, 3.0f}, {2.9f, 44.0f, 3.0f}, {-2.9f, 50.0f, 3.0f}, {2.9f, 50.0f, 3.0f},
    {-2.9f, 63.0f, 6.0f}, {2.9f, 63.0f, 6.0f}, {-2.9f, 67.0f, 6.0f}, {2.9f, 67.0f, 6.0f},
};
#define VALLEY_LANTERNS ((int)(sizeof(valley_lantern_at) / sizeof(valley_lantern_at[0])))
// The gate's two posts, on their stone feet (radius 0.5)
static const float valley_gate_post_at[][3] = {{-2.6f, 8.0f, 0.0f}, {2.6f, 8.0f, 0.0f}};
#define VALLEY_GATE_POSTS ((int)(sizeof(valley_gate_post_at) / sizeof(valley_gate_post_at[0])))
// The shrine's centre, its plinth's upper step and the relic's pedestal's top
static const float valley_shrine_at[2] = {0.0f, 73.0f};
#define VALLEY_PLINTH_TOP   6.5f
#define VALLEY_PEDESTAL_TOP 7.4f
// The fireflies' emitters: over the grass beside the path between the
// lanterns of the first two terraces, 1.2 units above the ground
#define VALLEY_FLY_EMITTERS 4
#define VALLEY_FLY_HEIGHT   1.2f
static const float valley_fly_at[VALLEY_FLY_EMITTERS][3] = {
    {0.0f, 15.0f, 0.0f + VALLEY_FLY_HEIGHT}, {0.0f, 21.0f, 0.0f + VALLEY_FLY_HEIGHT},
    {0.0f, 41.0f, 3.0f + VALLEY_FLY_HEIGHT}, {0.0f, 47.0f, 3.0f + VALLEY_FLY_HEIGHT},
};

// Blender (x, y, z) to the engine's (x, z, -y), times the units' scale
static inline vec3_t valley_to_engine(const float p[3], float unit) {
    return (vec3_t){p[0] * unit, p[2] * unit, -p[1] * unit};
}

// The engine's atmosphere presets are a courtyard's: their fog ranges reach
// about 1,000 units, a tenth of the valley's length. The valley takes each
// time of day's fog colour and stretches its range by this factor (Dusk
// 200-900 becomes 1,600-7,200: the far ridge, 8,400 units from the mouth,
// goes into the sky's colour), and the panorama's haze range by the same
// (sky_haze_set_range(): docs/SKY.md)
#define VALLEY_FOG_SCALE 8.0f

static inline float valley_fog_scaled(float distance) {
    return distance * VALLEY_FOG_SCALE;
}

// Where a lantern's flame is drawn: the fire box's centre moved `front`
// toward the eye, along the ground (the billboard stands upright), so that it
// lies in front of the paper on the eye's side whatever way the eye looks at
// the box (front: more than the box's half diagonal). An eye straight above
// or below the box (within a hair horizontally) keeps the centre
static inline vec3_t valley_flame_at(vec3_t box, vec3_t eye, float front) {
    const float dx = eye.x - box.x, dz = eye.z - box.z;
    const float d2 = dx * dx + dz * dz;
    if (!(d2 > 1e-6f)) return box;
    const float k = front / sqrtf(d2);
    return (vec3_t){box.x + dx * k, box.y, box.z + dz * k};
}

// Whether a and b lie within `range` of each other (squared: no root)
static inline bool valley_within(vec3_t a, vec3_t b, float range) {
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return dx * dx + dy * dy + dz * dz <= range * range;
}

// A lantern's flame plays at its own speed and from its own point of the
// loop, so that neighbours do not flicker in step: 0.85 to 1.15 times the
// sheet's rate, and a start 0 to 1 s into it, from a hash of its index
static inline uint32_t valley_hash(uint32_t i) {
    uint32_t s = 0x9E3779B9u * (i + 1u);
    s ^= s >> 15;
    s *= 0x85EBCA6Bu;
    s ^= s >> 13;
    return s;
}
static inline float valley_flame_speed(int i) {
    return 0.85f + 0.30f * (float)(valley_hash((uint32_t)i) & 1023u) / 1023.0f;
}
static inline float valley_flame_start(int i) {
    return (float)((valley_hash((uint32_t)i) >> 10) & 1023u) / 1023.0f;
}

// The features of a VALLEY_FX mask (valley_fx.h) as a list for the HUD and the
// log, "fog,pano,flames,flies,shadows,roof"; "none" for 0. Returns buf
static inline const char *valley_fx_names(unsigned mask, char *buf, int n) {
    static const char *const names[] = {"fog", "pano", "flames", "flies", "shadows", "roof"};
    int len = 0;
    if (n <= 0) return buf;
    buf[0] = '\0';
    for (unsigned b = 0; b < sizeof(names) / sizeof(names[0]); b++) {
        if (!(mask & (1u << b))) continue;
        const int w = snprintf(buf + len, (size_t)(n - len), "%s%s", len ? "," : "", names[b]);
        if (w < 0 || w >= n - len) {
            buf[len] = '\0';                            // the name that did not fit leaves no part behind
            break;
        }
        len += w;
    }
    if (!len) snprintf(buf, (size_t)n, "none");
    return buf;
}

// --- Valley Light = Sun ---
//
// The scenery's vertex colours are its bake: light times material. A lit pass
// multiplies them by the light it is given, so the time of day's own light
// (Dusk: ambient 0.08, a sun of 0.3) darkens a dusk bake a second time, to
// near black. The rule: an ambient of VALLEY_SUN_AMBIENT and a sun of
// VALLEY_SUN_DIRECT, each in the time of day's colour taken half-way to white
// (valley_light_tint()): a face turned from the sun keeps 0.55 of its bake, a
// level face under a sun at 35 degrees about 0.9, one facing it the whole bake
// (Tiny3D saturates the sum), so the scenery is about as bright as the bake
// and its shading turns with the sun
#define VALLEY_SUN_AMBIENT 0.55f
#define VALLEY_SUN_DIRECT  0.65f

// A time of day's light colour as a tint: scaled so its brightest channel is
// 1, then half-way to white; black or not finite: white
static inline void valley_light_tint(const float rgb[3], float out[3]) {
    float m = rgb[0] > rgb[1] ? rgb[0] : rgb[1];
    if (rgb[2] > m) m = rgb[2];
    for (int c = 0; c < 3; c++) out[c] = m > 1e-6f ? 0.5f + 0.5f * (rgb[c] > 0.0f ? rgb[c] / m : 0.0f) : 1.0f;
}

// --- Projected shadows of the lanterns and the gate's posts ---
//
// What their proxies stand in for (valley_art.py's lantern and gate, Blender
// units above the caster's foot): the lantern's shaft, its table with the
// lit box, its roof; the gate's post on its stone foot
#define VALLEY_LANTERN_SHAFT_HALF  0.15f
#define VALLEY_LANTERN_SHAFT_TOP   1.0f
#define VALLEY_LANTERN_LAMP_HALF   0.32f
#define VALLEY_LANTERN_LAMP_TOP    1.5f
#define VALLEY_LANTERN_ROOF_HALF   0.52f
#define VALLEY_LANTERN_TOP         1.86f
#define VALLEY_GATE_POST_HALF      0.31f
#define VALLEY_GATE_POST_TOP       5.35f

// The direction a projected shadow is cast along: the given direction toward
// the sun, unit length, its elevation raised to at least the one whose sine
// and cosine are given, its heading kept, so that a low sun does not throw a
// shadow across the ground into the air (a shadow is height / tan(elevation)
// long). A direction of no length, or with no heading and below the minimum
// (straight down), gives straight up: the shadow under the caster
static inline void valley_shadow_sun(const float toward[3], float sin_min, float cos_min, float out[3]) {
    const float len2 = toward[0] * toward[0] + toward[1] * toward[1] + toward[2] * toward[2];
    if (!(len2 > 1e-12f)) {
        out[0] = 0.0f, out[1] = 1.0f, out[2] = 0.0f;
        return;
    }
    const float inv = 1.0f / sqrtf(len2);
    const float x = toward[0] * inv, y = toward[1] * inv, z = toward[2] * inv;
    if (y >= sin_min) {
        out[0] = x, out[1] = y, out[2] = z;
        return;
    }
    const float h = sqrtf(x * x + z * z);
    if (!(h > 1e-6f)) {
        out[0] = 0.0f, out[1] = 1.0f, out[2] = 0.0f;
        return;
    }
    out[0] = x / h * cos_min;
    out[1] = sin_min;
    out[2] = z / h * cos_min;
}

// Where the shadow of a point `height` above its foot falls, as an offset from
// the foot along the ground (x, z), for a sun direction from
// valley_shadow_sun() (its y at least its sin_min, never 0): away from the sun
static inline void valley_shadow_reach(const float sun[3], float height, float *dx, float *dz) {
    *dx = -sun[0] / sun[1] * height;
    *dz = -sun[2] / sun[1] * height;
}

#endif

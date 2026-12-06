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

#endif

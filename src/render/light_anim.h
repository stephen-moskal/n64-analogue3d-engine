#ifndef LIGHT_ANIM_H
#define LIGHT_ANIM_H

/*
 * Animated point lights (ROADMAP_v2 Phase 3 S10, docs/LIGHT_ANIM.md).
 *
 * A LightAnim describes how one PointLight changes over time from its base
 * values: a torch's flicker, a smooth pulse, an orbit, a path walked back and
 * forth. light_anim_update() advances every animation by dt and writes the
 * fields it animates into its light (intensity and radius, or the position;
 * the colour and `active` are left as they are). The scene's update calls it
 * on scene->lighting.point_lights, and drawing sees the result through the
 * frame's pinned copy of the lighting (scene_view_light), like any other
 * change to the lights.
 *
 * Deterministic and frame-rate independent: each animation keeps its place
 * in its cycle as a 32-bit fraction (2^32 = one cycle), advanced by an exact
 * fixed-point step, and the light is a pure function of that place. Two
 * steps of dt/2 and one of dt land on the same place to within one unit, so
 * 60 and 30 FPS show the same light at the same moment. The flicker is value
 * noise from an integer hash (no rand(), no table), the waves a polynomial
 * sine (no sinf/cosf). It runs once per frame, so its cost is mostly cache
 * misses: an animation is one 48-byte record and writes one or two of its
 * light's cache lines, and the code is ~1.1 KB. Intensities stay inside
 * [intensity_min, intensity_max].
 *
 * Pure C (no rendering dependencies): host-tested in tests/host/test_light_anim.c.
 */

#include <stdint.h>
#include <stdbool.h>
#include "lighting.h"
#include "../math/vec3.h"

typedef enum {
    LIGHT_ANIM_NONE,        // writes the base values
    LIGHT_ANIM_FLICKER,     // intensity in [min, max] from two octaves of value noise; radius with it
    LIGHT_ANIM_PULSE,       // intensity from min to max and back, a smooth (cosine) wave
    LIGHT_ANIM_ORBIT,       // position on a circle in the XZ plane around `center`
    LIGHT_ANIM_PATH,        // position from the base position to `point_b` and back, easing at both ends
    LIGHT_ANIM_TYPE_COUNT
} LightAnimType;

typedef struct __attribute__((aligned(16))) {
    uint8_t  type;              // LightAnimType
    int8_t   light;             // the PointLight it writes (index into the array given to update)
    uint16_t reserved;
    uint32_t phase;             // state: the place in the cycle, 2^32 = one cycle
    float    rate;              // cycles per second (a flicker cycle is 256 noise points)
    vec3_t   base_position;     // the light's own values, for the fields the type animates
    float    base_intensity;
    float    base_radius;
    union {
        struct {                // flicker, pulse
            float    intensity_min;     // the intensity's declared range
            float    intensity_max;
            float    radius_jitter;     // flicker: the radius moves by up to +- this fraction, with the intensity
            uint32_t seed;              // flicker: decorrelates lights that flicker side by side
        };
        struct {                // orbit
            vec3_t center;              // the circle's centre (its y is the light's height)
            float  orbit_radius;
        };
        struct {                // path
            vec3_t point_b;             // the far end (the near end is base_position)
        };
    };
} LightAnim;

// Flicker of a torch: intensity in [min, max], the radius by +- jitter (a
// fraction, at most 0.5) with it; rate in noise points per second (8-12
// looks like fire)
LightAnim light_anim_flicker(int light, const PointLight *base, float min, float max,
                             float radius_jitter, float rate, uint32_t seed);
// Pulse between min and max, `period` seconds per cycle
LightAnim light_anim_pulse(int light, const PointLight *base, float min, float max, float period);
// Orbit around center at `radius`, `period` seconds per turn, starting at
// `start` (a fraction of a turn: 0 is +Z, 0.25 is +X)
LightAnim light_anim_orbit(int light, const PointLight *base, vec3_t center, float radius,
                           float period, float start);
// From base->position to point_b and back, `period` seconds per round trip
LightAnim light_anim_path(int light, const PointLight *base, vec3_t point_b, float period);

// Advances every animation by dt seconds (dt <= 0 or NaN: no time passes)
// and writes the fields it animates into lights[anim.light], skipping an
// index outside [0, light_count)
void light_anim_update(LightAnim *anims, int n, PointLight *lights, int light_count, float dt);

// Puts the base position, intensity and radius back into the lights
void light_anim_restore(const LightAnim *anims, int n, PointLight *lights, int light_count);

// --- Lights whose base values someone else owns ---
//
// A game's options often rewrite the point lights when they change (the
// demo's Pt Lights, Pt Color, Pt Radius ...). A LightAnimTrack animates
// lights 0..count-1 on top of that: it remembers what it last wrote into each
// light, so a light that holds something else was set by its owner since and
// its values become the animation's new base (the motion goes on from the
// same place); switched off, it puts the base values back into the lights
// that still hold what it wrote, and leaves the others as their owner set
// them.
typedef LightAnim (*LightAnimMakeFn)(int light, const PointLight *base, void *ctx);

typedef struct {
    LightAnim  anims[MAX_POINT_LIGHTS];
    PointLight written[MAX_POINT_LIGHTS];   // what the last update wrote into each light
    int        live;                        // lights 0..live-1 hold animated values
} LightAnimTrack;

// Forgets every animation (the lights are left as they are): a scene's init
// and cleanup
void light_anim_track_reset(LightAnimTrack *t);

// Once per frame after the owner applied its changes. lights: an array of
// MAX_POINT_LIGHTS; count: how many of them to animate (clamped to it); on:
// animate, or put the base values back; make builds the animation of light i
// from its current values.
void light_anim_track_update(LightAnimTrack *t, PointLight *lights, int count, bool on, float dt,
                             LightAnimMakeFn make, void *ctx);

// The fraction of a turn an XZ offset lies at (0 = +Z, 0.25 = +X), for an
// orbit that should start where its light already is. Not for the frame
// loop: atan2f.
float light_anim_turn_of(float dx, float dz);

// sin(2 pi t) and cos(2 pi t) of a place in a cycle (2^32 = one turn): a
// 9th-order polynomial, within 4e-6 of sinf
float light_anim_sin(uint32_t turn);
float light_anim_cos(uint32_t turn);

// Value noise in [0, 1]: a hash per lattice point, smoothstep between them.
// `place` is a fraction of a loop of 256 points (2^32 = the whole loop), so
// the noise wraps with the flicker's cycle without a seam.
float light_anim_noise(uint32_t place, uint32_t seed);

#endif

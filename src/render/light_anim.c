#include "light_anim.h"
#include <math.h>

// Animated point lights (light_anim.h, docs/LIGHT_ANIM.md). No rendering
// dependencies: compiled into the host unit tests.
//
// It runs once a frame between the render passes, so its code is fetched
// cold every time: kept small (the waves and the noise are shared, not
// inlined at each use, no libm in the frame path).

#define TURN            4294967296.0f       // 2^32: one cycle of `phase`
#define NOISE_POINTS    256.0f              // lattice points in one flicker cycle (light_anim_noise)
#define TWO_PI          6.28318530718f
#define NOINLINE        __attribute__((noinline))

// --- Waves and noise ---

NOINLINE float light_anim_sin(uint32_t turn) {
    // Fold into [-1/4, 1/4] turn (sin(pi - x) = sin x, modulo one turn),
    // where the odd Taylor series to x^9 is within 3.6e-6
    uint32_t t = turn;
    if (t >= 0x40000000u && t < 0xC0000000u) t = 0x80000000u - t;
    float x = (float)(int32_t)t * (TWO_PI / TURN);
    float x2 = x * x;
    return x * (1.0f + x2 * (-1.0f / 6.0f + x2 * (1.0f / 120.0f +
                x2 * (-1.0f / 5040.0f + x2 * (1.0f / 362880.0f)))));
}

float light_anim_cos(uint32_t turn) {
    return light_anim_sin(turn + 0x40000000u);
}

// One lattice point's value: an integer hash of its index (lowbias32)
static inline float lattice(uint32_t i, uint32_t seed) {
    uint32_t x = i * 0x9E3779B1u + seed;
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    x ^= x >> 16;
    return (float)(int32_t)(x >> 8) * (1.0f / 16777216.0f);     // [0, 1)
}

// place: 2^32 = the whole lattice of 256 points, so the noise loops with its
// cycle and the last point blends into the first
NOINLINE float light_anim_noise(uint32_t place, uint32_t seed) {
    uint32_t i = place >> 24;
    float t = (float)(int32_t)((place >> 8) & 0xFFFFu) * (1.0f / 65536.0f);
    float a = lattice(i, seed);
    float b = lattice((i + 1) & 0xFFu, seed);
    float w = t * t * (3.0f - 2.0f * t);                // smoothstep: no kink at the points
    return a + (b - a) * w;
}

float light_anim_turn_of(float dx, float dz) {
    float f = atan2f(dx, dz) * (1.0f / TWO_PI);
    if (f < 0.0f) f += 1.0f;
    return f - floorf(f);
}

static float clampf(float v, float lo, float hi) {
    return v < lo ? lo : v > hi ? hi : v;
}

// --- Construction ---

static LightAnim make(LightAnimType type, int light, const PointLight *base) {
    LightAnim a = {.type = (uint8_t)type, .light = (int8_t)light};
    if (base) {
        a.base_position = base->position;
        a.base_intensity = base->intensity;
        a.base_radius = base->radius;
    }
    return a;
}

static float rate_of(float period) {
    return period > 0.0f ? 1.0f / period : 0.0f;
}

static uint32_t turn_from(float fraction) {
    fraction -= floorf(fraction);                      // [0, 1)
    float x = fraction * TURN;
    return x < TURN ? (uint32_t)x : 0u;                // 1 - 2^-25 rounds up to 1
}

static void set_range(LightAnim *a, float min, float max) {
    a->intensity_min = min < max ? min : max;
    a->intensity_max = min < max ? max : min;
}

LightAnim light_anim_flicker(int light, const PointLight *base, float min, float max,
                             float radius_jitter, float rate, uint32_t seed) {
    LightAnim a = make(LIGHT_ANIM_FLICKER, light, base);
    set_range(&a, min, max);
    a.radius_jitter = clampf(radius_jitter, 0.0f, 0.5f);
    a.rate = rate * (1.0f / NOISE_POINTS);             // points per second -> cycles per second
    a.seed = seed;
    return a;
}

LightAnim light_anim_pulse(int light, const PointLight *base, float min, float max, float period) {
    LightAnim a = make(LIGHT_ANIM_PULSE, light, base);
    set_range(&a, min, max);
    a.rate = rate_of(period);
    return a;
}

LightAnim light_anim_orbit(int light, const PointLight *base, vec3_t center, float radius,
                           float period, float start) {
    LightAnim a = make(LIGHT_ANIM_ORBIT, light, base);
    a.center = center;
    a.orbit_radius = radius;
    a.rate = rate_of(period);
    a.phase = turn_from(start);
    return a;
}

LightAnim light_anim_path(int light, const PointLight *base, vec3_t point_b, float period) {
    LightAnim a = make(LIGHT_ANIM_PATH, light, base);
    a.point_b = point_b;
    a.rate = rate_of(period);
    return a;
}

// --- Evaluation ---

// The step in fixed point: the cycles dt covers, whole cycles dropped. A
// float product scaled by 2^32 is exact, so dt/2 gives exactly half of dt's
// step (to the rounding of one unit, 2^-32 of a cycle, either way), and the
// place after the same time is the same at any frame rate.
static inline uint32_t step_of(float rate, float dt) {
    float c = dt * rate;
    if (!(c > 0.0f)) return 0;                          // also NaN
    if (c >= 1.0f) {
        if (c >= 16777216.0f) return 0;                 // no fraction left at this size
        c -= (float)(int32_t)c;                         // exact: no libm floorf in the frame path
    }
    // Rounded to the nearest unit. From 2^23 on the float is a whole number
    // already, and adding 0.5 would make a tie that rounds to even: dt/2
    // would then gain a unit on every step
    // Through int64: one trunc.l.s on the VR4300 (o64), where a float to
    // uint32 conversion is a compare, two paths and a fix-up
    float x = c * TURN;                                 // < 2^32: c <= 1 - 2^-24
    return (uint32_t)(int64_t)(x < 8388608.0f ? x + 0.5f : x);
}

// One loop with every type in it rather than a function per type: the code
// is fetched cold each frame, and the types share their tails
void light_anim_update(LightAnim *anims, int n, PointLight *lights, int light_count, float dt) {
    for (int i = 0; i < n; i++) {
        LightAnim *a = &anims[i];
        uint32_t ph = a->phase + step_of(a->rate, dt);
        a->phase = ph;
        if (a->light < 0 || a->light >= light_count) continue;
        PointLight *l = &lights[a->light];
        int type = a->type;
        if (type == LIGHT_ANIM_ORBIT) {
            l->position.x = a->center.x + a->orbit_radius * light_anim_sin(ph);
            l->position.y = a->center.y;
            l->position.z = a->center.z + a->orbit_radius * light_anim_cos(ph);
            continue;
        }
        if (type == LIGHT_ANIM_FLICKER || type == LIGHT_ANIM_PULSE || type == LIGHT_ANIM_PATH) {
            float s;
            if (type == LIGHT_ANIM_FLICKER) {
                // Two octaves, the second twice as fast: a slow sway and a quick crackle
                s = 0.65f * light_anim_noise(ph, a->seed) + 0.35f * light_anim_noise(ph << 1, a->seed ^ 0x5BD1E995u);
                l->radius = a->base_radius * (1.0f + a->radius_jitter * (2.0f * s - 1.0f));
            } else {
                s = 0.5f - 0.5f * light_anim_cos(ph);   // a cosine wave: eases at both ends
            }
            if (type == LIGHT_ANIM_PATH) {
                l->position.x = a->base_position.x + (a->point_b.x - a->base_position.x) * s;
                l->position.y = a->base_position.y + (a->point_b.y - a->base_position.y) * s;
                l->position.z = a->base_position.z + (a->point_b.z - a->base_position.z) * s;
            } else {
                float lo = a->intensity_min, hi = a->intensity_max;
                l->intensity = clampf(lo + (hi - lo) * s, lo, hi);
            }
            continue;
        }
        l->position = a->base_position;                 // NONE
        l->intensity = a->base_intensity;
        l->radius = a->base_radius;
    }
}

void light_anim_restore(const LightAnim *anims, int n, PointLight *lights, int light_count) {
    for (int i = 0; i < n; i++) {
        const LightAnim *a = &anims[i];
        if (a->light < 0 || a->light >= light_count) continue;
        PointLight *l = &lights[a->light];
        l->position = a->base_position;
        l->intensity = a->base_intensity;
        l->radius = a->base_radius;
    }
}

// --- Lights whose base values someone else owns ---

// Field by field: PointLight has padding after `active`
static bool same_light(const PointLight *a, const PointLight *b) {
    return a->position.x == b->position.x && a->position.y == b->position.y &&
           a->position.z == b->position.z && a->color[0] == b->color[0] &&
           a->color[1] == b->color[1] && a->color[2] == b->color[2] &&
           a->intensity == b->intensity && a->radius == b->radius && a->active == b->active;
}

void light_anim_track_reset(LightAnimTrack *t) {
    t->live = 0;
}

void light_anim_track_update(LightAnimTrack *t, PointLight *lights, int count, bool on, float dt,
                             LightAnimMakeFn make, void *ctx) {
    int n = count < 0 ? 0 : count > MAX_POINT_LIGHTS ? MAX_POINT_LIGHTS : count;
    if (!on) n = 0;
    // A light that no longer holds what the last update wrote was set by its
    // owner since: its values are the new base, and it is not restored
    bool ours[MAX_POINT_LIGHTS] = {false};
    for (int i = 0; i < t->live; i++) ours[i] = same_light(&lights[i], &t->written[i]);
    for (int i = n; i < t->live; i++)
        if (ours[i]) light_anim_restore(&t->anims[i], 1, lights, MAX_POINT_LIGHTS);
    for (int i = 0; i < n; i++) {
        if (i < t->live && ours[i]) continue;
        uint32_t phase = i < t->live ? t->anims[i].phase : 0;
        t->anims[i] = make(i, &lights[i], ctx);
        t->anims[i].light = (int8_t)i;
        if (i < t->live) t->anims[i].phase = phase;       // a changed option does not restart the motion
    }
    t->live = n;
    light_anim_update(t->anims, n, lights, n, dt);
    for (int i = 0; i < n; i++) t->written[i] = lights[i];
}

#include "test.h"
#include "render/light_anim.h"
#include <math.h>
#include <string.h>

// Animated point lights (Phase 3 S10, docs/LIGHT_ANIM.md): the polynomial
// sine and the value noise, each animation's range and shape, determinism,
// and the same light at the same moment at 60 and 30 FPS.

static PointLight base_light(void) {
    return (PointLight){
        .position = {-250.0f, 50.0f, 30.0f}, .color = {1.0f, 0.7f, 0.3f},
        .intensity = 1.2f, .radius = 300.0f, .active = true,
    };
}

// Field by field: PointLight has padding after `active`
static bool same_light(const PointLight *a, const PointLight *b) {
    return memcmp(&a->position, &b->position, sizeof(a->position)) == 0 &&
           memcmp(a->color, b->color, sizeof(a->color)) == 0 && a->intensity == b->intensity &&
           a->radius == b->radius && a->active == b->active;
}

static float turn_to_rad(uint32_t t) {
    return (float)((double)t * (2.0 * M_PI / 4294967296.0));
}

static void test_sine(void) {
    float worst = 0.0f;
    for (uint32_t i = 0; i < 4096; i++) {
        uint32_t t = i * 1048573u;                         // spread over the whole turn
        float s = light_anim_sin(t), c = light_anim_cos(t);
        float es = fabsf(s - (float)sin(turn_to_rad(t)));
        float ec = fabsf(c - (float)cos(turn_to_rad(t)));
        if (es > worst) worst = es;
        if (ec > worst) worst = ec;
    }
    CHECK(worst < 4e-6f);
    // The quarter points exactly where they belong
    CHECK_NEAR(light_anim_sin(0), 0.0, 1e-7);
    CHECK_NEAR(light_anim_sin(0x40000000u), 1.0, 4e-6);
    CHECK_NEAR(light_anim_sin(0x80000000u), 0.0, 1e-6);
    CHECK_NEAR(light_anim_sin(0xC0000000u), -1.0, 4e-6);
    CHECK_NEAR(light_anim_cos(0), 1.0, 4e-6);
}

static void test_noise(void) {
    float lo = 1.0f, hi = 0.0f, jump = 0.0f;
    float prev = light_anim_noise(0, 7);
    for (uint32_t i = 1; i <= 65536; i++) {
        float v = light_anim_noise(i << 16, 7);            // 256 samples per lattice point
        if (v < lo) lo = v;
        if (v > hi) hi = v;
        float d = fabsf(v - prev);
        if (d > jump) jump = d;
        prev = v;
    }
    CHECK(lo >= 0.0f && hi <= 1.0f);
    CHECK(lo < 0.1f && hi > 0.9f);                         // it uses the range
    CHECK(jump < 0.01f);                                   // continuous, the wrap included
    // The lattice points are the hash values, the loop closes on itself
    CHECK_NEAR(light_anim_noise(0xFFFFFFFFu, 7), light_anim_noise(0, 7), 1e-3);
    // Seeds decorrelate
    int same = 0;
    for (uint32_t i = 0; i < 256; i++)
        same += fabsf(light_anim_noise(i << 24, 1) - light_anim_noise(i << 24, 2)) < 1e-6f;
    CHECK(same < 4);
}

// Flicker: the intensity never leaves its declared range, the radius moves
// with it by at most the jitter, and the colour and the position stay
static void test_flicker_range(void) {
    PointLight b = base_light();
    LightAnim a = light_anim_flicker(0, &b, 0.8f, 1.4f, 0.05f, 10.0f, 1234);
    PointLight lights[1] = {b};
    float lo = 1e9f, hi = -1e9f;
    int outside = 0, radius_off = 0, moved = 0;
    uint32_t lcg = 1;
    for (int f = 0; f < 20000; f++) {
        lcg = lcg * 1664525u + 1013904223u;
        float dt = 0.001f + (float)(lcg >> 8) * (0.1f / 16777216.0f);   // 1-101 ms frames
        light_anim_update(&a, 1, lights, 1, dt);
        float in = lights[0].intensity;
        if (in < lo) lo = in;
        if (in > hi) hi = in;
        outside += !(in >= 0.8f && in <= 1.4f);
        radius_off += !(lights[0].radius >= 300.0f * 0.95f - 1e-3f && lights[0].radius <= 300.0f * 1.05f + 1e-3f);
        moved += memcmp(&lights[0].position, &b.position, sizeof(b.position)) != 0 ||
                 lights[0].color[0] != b.color[0] || !lights[0].active;
    }
    CHECK(outside == 0);
    CHECK(radius_off == 0);
    CHECK(moved == 0);
    CHECK(lo < 0.95f && hi > 1.25f);                       // it does flicker
    // Reversed bounds are put in order
    LightAnim r = light_anim_flicker(0, &b, 2.0f, 1.0f, 0.0f, 10.0f, 1);
    CHECK(r.intensity_min == 1.0f && r.intensity_max == 2.0f);
}

static void test_pulse(void) {
    PointLight b = base_light();
    LightAnim a = light_anim_pulse(0, &b, 0.5f, 2.0f, 2.0f);   // 2 s per cycle
    PointLight l[1] = {b};
    light_anim_update(&a, 1, l, 1, 0.0f);
    CHECK_NEAR(l[0].intensity, 0.5, 1e-4);                 // starts at min
    light_anim_update(&a, 1, l, 1, 1.0f);
    CHECK_NEAR(l[0].intensity, 2.0, 1e-4);                 // max at half the period
    light_anim_update(&a, 1, l, 1, 0.5f);
    CHECK_NEAR(l[0].intensity, 1.25, 1e-4);                // the middle on the way down
    int outside = 0;
    for (int f = 0; f < 1000; f++) {
        light_anim_update(&a, 1, l, 1, 0.0173f);
        outside += !(l[0].intensity >= 0.5f && l[0].intensity <= 2.0f);
    }
    CHECK(outside == 0);
}

static void test_orbit(void) {
    PointLight b = base_light();
    vec3_t c = {0.0f, 60.0f, 0.0f};
    float start = light_anim_turn_of(b.position.x - c.x, b.position.z - c.z);
    LightAnim a = light_anim_orbit(1, &b, c, 180.0f, 6.0f, start);
    PointLight l[2] = {b, b};
    light_anim_update(&a, 1, l, 2, 0.0f);
    // Starts at the base's azimuth, on the circle
    float len = sqrtf(b.position.x * b.position.x + b.position.z * b.position.z);
    CHECK_NEAR(l[1].position.x, 180.0f * b.position.x / len, 1e-2);
    CHECK_NEAR(l[1].position.z, 180.0f * b.position.z / len, 1e-2);
    CHECK_NEAR(l[1].position.y, 60.0, 1e-6);
    float worst = 0.0f;
    for (int f = 0; f < 360; f++) {
        light_anim_update(&a, 1, l, 2, 1.0f / 60.0f);
        float dx = l[1].position.x - c.x, dz = l[1].position.z - c.z;
        float e = fabsf(sqrtf(dx * dx + dz * dz) - 180.0f);
        if (e > worst) worst = e;
    }
    CHECK(worst < 2e-3f);                                  // on the circle all the way
    // 360 frames at 60 FPS = one 6 s turn: back at the start
    CHECK_NEAR(l[1].position.x, 180.0f * b.position.x / len, 2e-2);
    CHECK_NEAR(l[1].position.z, 180.0f * b.position.z / len, 2e-2);
    CHECK(same_light(&l[0], &b));                          // light 0 untouched
    // A quarter turn from +Z is +X
    LightAnim q = light_anim_orbit(0, &b, (vec3_t){0, 0, 0}, 10.0f, 4.0f, 0.0f);
    light_anim_update(&q, 1, l, 2, 1.0f);
    CHECK_NEAR(l[0].position.x, 10.0, 1e-3);
    CHECK_NEAR(l[0].position.z, 0.0, 1e-3);
    CHECK_NEAR(light_anim_turn_of(1.0f, 0.0f), 0.25, 1e-6);
    CHECK_NEAR(light_anim_turn_of(0.0f, -1.0f), 0.5, 1e-6);
    CHECK_NEAR(light_anim_turn_of(-1.0f, 0.0f), 0.75, 1e-6);
}

static void test_path(void) {
    PointLight b = base_light();
    vec3_t far = {250.0f, 80.0f, -30.0f};
    LightAnim a = light_anim_path(0, &b, far, 4.0f);
    PointLight l[1] = {b};
    light_anim_update(&a, 1, l, 1, 0.0f);
    CHECK_NEAR(l[0].position.x, -250.0, 1e-3);
    light_anim_update(&a, 1, l, 1, 2.0f);                  // half the round trip: the far end
    CHECK_NEAR(l[0].position.x, 250.0, 1e-2);
    CHECK_NEAR(l[0].position.y, 80.0, 1e-2);
    CHECK_NEAR(l[0].position.z, -30.0, 1e-2);
    int off = 0;
    for (int f = 0; f < 500; f++) {
        light_anim_update(&a, 1, l, 1, 0.021f);
        // On the segment: y and z follow x
        float s = (l[0].position.x + 250.0f) / 500.0f;
        off += !(s >= -1e-4f && s <= 1.0001f) || fabsf(l[0].position.y - (50.0f + 30.0f * s)) > 1e-2f ||
               fabsf(l[0].position.z - (30.0f - 60.0f * s)) > 1e-2f || l[0].intensity != 1.2f;
    }
    CHECK(off == 0);
}

// The same wall-clock moments at 60 and 30 FPS give the same lights: the
// phase advances in exact fixed-point steps (the tolerance is a float's
// rounding of the light, not drift)
static void test_frame_rate(void) {
    PointLight b = base_light();
    LightAnim a60[4] = {
        light_anim_flicker(0, &b, 0.6f, 1.2f, 0.06f, 10.0f, 99),
        light_anim_pulse(1, &b, 0.4f, 2.0f, 1.7f),
        light_anim_orbit(2, &b, (vec3_t){0, 60, 0}, 180.0f, 6.0f, 0.3f),
        light_anim_path(3, &b, (vec3_t){250, 50, 30}, 5.0f),
    };
    LightAnim a30[4];
    memcpy(a30, a60, sizeof(a30));
    PointLight l60[4] = {b, b, b, b}, l30[4] = {b, b, b, b};
    float worst_i = 0.0f, worst_p = 0.0f;
    uint32_t worst_phase = 0;
    for (int f = 0; f < 30 * 120; f++) {                  // two minutes
        light_anim_update(a60, 4, l60, 4, 1.0f / 60.0f);
        light_anim_update(a60, 4, l60, 4, 1.0f / 60.0f);
        light_anim_update(a30, 4, l30, 4, 1.0f / 30.0f);
        for (int i = 0; i < 4; i++) {
            float di = fabsf(l60[i].intensity - l30[i].intensity);
            float dp = fabsf(l60[i].position.x - l30[i].position.x) + fabsf(l60[i].position.z - l30[i].position.z);
            uint32_t dph = a60[i].phase - a30[i].phase;
            if (dph > 0x80000000u) dph = -dph;
            if (di > worst_i) worst_i = di;
            if (dp > worst_p) worst_p = dp;
            if (dph > worst_phase) worst_phase = dph;
        }
    }
    CHECK(worst_phase <= 3600);                            // at most one unit (2^-32 turn) per 30 FPS frame
    CHECK(worst_i < 2e-4f);
    CHECK(worst_p < 1e-2f);                                // world units
    // The same with an uneven split of each 1/30 s
    LightAnim u = light_anim_flicker(0, &b, 0.6f, 1.2f, 0.06f, 10.0f, 99), v = u;
    PointLight lu[1] = {b}, lv[1] = {b};
    for (int f = 0; f < 600; f++) {
        light_anim_update(&u, 1, lu, 1, 0.01f);
        light_anim_update(&u, 1, lu, 1, 1.0f / 30.0f - 0.01f);
        light_anim_update(&v, 1, lv, 1, 1.0f / 30.0f);
    }
    CHECK_NEAR(lu[0].intensity, lv[0].intensity, 1e-3);
}

static void test_determinism(void) {
    PointLight b = base_light();
    LightAnim a = light_anim_flicker(0, &b, 0.6f, 1.2f, 0.06f, 10.0f, 5), c = a;
    LightAnim d = light_anim_flicker(0, &b, 0.6f, 1.2f, 0.06f, 10.0f, 6);
    PointLight la[1] = {b}, lc[1] = {b}, ld[1] = {b};
    int differ = 0, same_seed_differ = 0;
    for (int f = 0; f < 300; f++) {
        light_anim_update(&a, 1, la, 1, 1.0f / 60.0f);
        light_anim_update(&c, 1, lc, 1, 1.0f / 60.0f);
        light_anim_update(&d, 1, ld, 1, 1.0f / 60.0f);
        same_seed_differ += la[0].intensity != lc[0].intensity;
        differ += la[0].intensity != ld[0].intensity;
    }
    CHECK(same_seed_differ == 0);
    CHECK(differ > 250);
}

// Restore puts the base back; bad indices and bad steps are harmless
static void test_restore_and_edges(void) {
    PointLight b = base_light();
    LightAnim a[2] = {
        light_anim_pulse(0, &b, 0.1f, 3.0f, 1.0f),
        light_anim_orbit(5, &b, (vec3_t){0, 0, 0}, 50.0f, 1.0f, 0.0f),   // index past the array
    };
    PointLight l[2] = {b, b};
    light_anim_update(a, 2, l, 2, 0.3f);
    CHECK(l[0].intensity != b.intensity);
    CHECK(same_light(&l[1], &b));
    light_anim_restore(a, 2, l, 2);
    CHECK(same_light(&l[0], &b));
    uint32_t ph = a[0].phase;
    light_anim_update(a, 2, l, 2, -1.0f);
    light_anim_update(a, 2, l, 2, NAN);
    CHECK(a[0].phase == ph);
    // A step longer than a cycle keeps only the fraction
    LightAnim p = light_anim_pulse(0, &b, 0.0f, 1.0f, 1.0f), q = p;
    light_anim_update(&p, 1, l, 1, 2.25f);
    light_anim_update(&q, 1, l, 1, 0.25f);
    CHECK(p.phase == q.phase);
    // NONE leaves the light at its base
    LightAnim n = {.type = LIGHT_ANIM_NONE, .light = 0, .base_position = b.position,
                   .base_intensity = b.intensity, .base_radius = b.radius};
    l[0].intensity = 9.0f;
    light_anim_update(&n, 1, l, 1, 0.5f);
    CHECK(same_light(&l[0], &b));
}

// The tracker under an owner that rewrites the lights (the demo's options):
// the demo's own animations, a flicker on light 0 and an orbit on light 1
static int made;
static LightAnim track_make(int i, const PointLight *base, void *ctx) {
    (void)ctx;
    made++;
    if (i == 0) return light_anim_flicker(0, base, 0.6f * base->intensity, 1.15f * base->intensity, 0.06f, 10.0f, 7);
    return light_anim_orbit(i, base, (vec3_t){0, base->position.y + 10.0f, 0}, 180.0f, 6.0f,
                            light_anim_turn_of(base->position.x, base->position.z));
}

// What the demo's apply_point_lights writes: the options' lights
static void owner_apply(PointLight *l, float intensity, float radius) {
    for (int i = 0; i < 2; i++) {
        l[i] = base_light();
        l[i].position.x = i ? 250.0f : -250.0f;
        l[i].intensity = intensity;
        l[i].radius = radius;
    }
}

static void test_track(void) {
    LightAnimTrack t;
    light_anim_track_reset(&t);
    PointLight l[MAX_POINT_LIGHTS], opt[MAX_POINT_LIGHTS];
    memset(l, 0, sizeof(l));
    owner_apply(l, 1.2f, 300.0f);
    memcpy(opt, l, sizeof(l));
    made = 0;

    // Off from the start: nothing changes
    light_anim_track_update(&t, l, 2, false, 1.0f / 60.0f, track_make, NULL);
    CHECK(same_light(&l[0], &opt[0]) && same_light(&l[1], &opt[1]) && made == 0);

    // On: both animate, built once
    int moved = 0, flicker = 0;
    for (int f = 0; f < 120; f++) {
        light_anim_track_update(&t, l, 2, true, 1.0f / 60.0f, track_make, NULL);
        flicker += l[0].intensity != opt[0].intensity;
        moved += l[1].position.x != opt[1].position.x;
    }
    CHECK(made == 2);
    CHECK(flicker > 100 && moved > 100);
    CHECK(l[0].color[1] == opt[0].color[1] && l[1].active);              // colour and active untouched

    // Off: exactly the options' lights back
    light_anim_track_update(&t, l, 2, false, 1.0f / 60.0f, track_make, NULL);
    CHECK(same_light(&l[0], &opt[0]));
    CHECK(same_light(&l[1], &opt[1]));
    CHECK(t.live == 0);

    // On again, then an option rewrites the lights while they animate: the
    // new values are the base, and the motion goes on from where it was
    for (int f = 0; f < 60; f++) light_anim_track_update(&t, l, 2, true, 1.0f / 60.0f, track_make, NULL);
    uint32_t phase0 = t.anims[0].phase, phase1 = t.anims[1].phase;
    owner_apply(l, 2.0f, 500.0f);
    memcpy(opt, l, sizeof(l));
    made = 0;
    light_anim_track_update(&t, l, 2, true, 1.0f / 60.0f, track_make, NULL);
    CHECK(made == 2);
    CHECK(t.anims[0].base_intensity == 2.0f && t.anims[0].base_radius == 500.0f);
    CHECK(t.anims[0].phase - phase0 > 0 && t.anims[0].phase - phase0 < 0x01000000u);   // one frame on, not restarted
    CHECK(t.anims[1].phase - phase1 > 0 && t.anims[1].phase - phase1 < 0x01000000u);
    CHECK(l[0].intensity >= 1.2f && l[0].intensity <= 2.3f);            // the new range: 0.6-1.15 x 2.0
    // Only light 0 rewritten (whole, as the owner writes lights): light 1
    // keeps going on its old base
    for (int f = 0; f < 10; f++) light_anim_track_update(&t, l, 2, true, 1.0f / 60.0f, track_make, NULL);
    made = 0;
    l[0] = opt[0];
    l[0].radius = 450.0f;
    light_anim_track_update(&t, l, 2, true, 1.0f / 60.0f, track_make, NULL);
    CHECK(made == 1);
    CHECK(t.anims[0].base_radius == 450.0f && t.anims[0].base_intensity == 2.0f);

    // The owner rewrites a light and Light Anim goes off in the same frame:
    // the owner's value stays (it is not the animation's to restore)
    l[1].intensity = 0.7f;
    l[1].position = (vec3_t){1, 2, 3};
    PointLight l1 = l[1];
    light_anim_track_update(&t, l, 2, false, 1.0f / 60.0f, track_make, NULL);
    CHECK(same_light(&l[1], &l1));
    CHECK(l[0].radius == 450.0f && l[0].intensity == 2.0f);             // light 0 back at its base
    CHECK(l[0].position.x == opt[0].position.x);

    // The lights go (count 0, Pt Lights off): forgotten, the array left alone
    light_anim_track_update(&t, l, 2, true, 1.0f / 60.0f, track_make, NULL);
    PointLight before[MAX_POINT_LIGHTS];
    memcpy(before, l, sizeof(l));
    light_anim_track_update(&t, l, 0, true, 1.0f / 60.0f, track_make, NULL);
    CHECK(t.live == 0);
    // ... the animated values were restored to the bases, nothing else moved
    CHECK(l[0].intensity == t.anims[0].base_intensity && l[1].position.x == t.anims[1].base_position.x);
    CHECK(memcmp(&l[2], &before[2], 2 * sizeof(PointLight)) == 0);
    // A count past the array is clamped; reset forgets without touching the lights
    owner_apply(l, 1.0f, 200.0f);
    light_anim_track_update(&t, l, 99, true, 1.0f / 60.0f, track_make, NULL);
    CHECK(t.live == MAX_POINT_LIGHTS);
    memcpy(before, l, sizeof(l));
    light_anim_track_reset(&t);
    CHECK(t.live == 0 && memcmp(l, before, sizeof(l)) == 0);
}

void run_light_anim_tests(void) {
    RUN_TEST(test_sine);
    RUN_TEST(test_noise);
    RUN_TEST(test_flicker_range);
    RUN_TEST(test_pulse);
    RUN_TEST(test_orbit);
    RUN_TEST(test_path);
    RUN_TEST(test_frame_rate);
    RUN_TEST(test_determinism);
    RUN_TEST(test_restore_and_edges);
    RUN_TEST(test_track);
}

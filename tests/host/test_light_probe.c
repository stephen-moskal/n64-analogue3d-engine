#include "test.h"
#include "render/light_probe.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Light probes (Phase 4 L1, docs/LIGHTING.md "Light probes"): sets built by
// the real tool from data/test_probe_*.json (the Makefile, into build/probe/),
// the loader's refusals, trilinear sampling with every edge and corner case,
// loose points and their continuity, the L1 blend of opposite lights, the
// smoothing at two frame rates, and the helpers that apply a sample.

#define PROBE_DIR "build/probe"
#define EPS 1e-5

static bool load(LightProbeSet *set, const char *name) {
    char path[128];
    snprintf(path, sizeof(path), PROBE_DIR "/%s.lpb", name);
    return light_probe_load(set, path) == LIGHT_PROBE_OK;
}

static LightProbeSample at(const LightProbeSet *set, float x, float y, float z) {
    LightProbeSample s;
    light_probe_sample(set, &(vec3_t){x, y, z}, &s);
    return s;
}

static void check_same(const LightProbeSample *a, const LightProbeSample *b, double eps) {
    for (int k = 0; k < 3; k++) {
        CHECK_NEAR(a->ambient[k], b->ambient[k], eps);
        CHECK_NEAR(a->color[k], b->color[k], eps);
        CHECK_NEAR(a->direction[k], b->direction[k], eps);
    }
}

// The grid fixture's ambient at a grid position (fractions allowed): r = ix / 8,
// g = iy / 4, b = iz / 4; a white key of 0.5 from straight up everywhere
static void check_grid_point(const LightProbeSample *s, float ix, float iy, float iz) {
    CHECK_NEAR(s->ambient[0], ix / 8.0, EPS);
    CHECK_NEAR(s->ambient[1], iy / 4.0, EPS);
    CHECK_NEAR(s->ambient[2], iz / 4.0, EPS);
    for (int k = 0; k < 3; k++) CHECK_NEAR(s->color[k], 0.5, EPS);
    CHECK_NEAR(s->direction[0], 0.0, EPS);
    CHECK_NEAR(s->direction[1], 1.0, EPS);
    CHECK_NEAR(s->direction[2], 0.0, EPS);
}

static void test_load(void) {
    LightProbeSet set = LIGHT_PROBE_SET_EMPTY;
    CHECK(load(&set, "test_probe_grid"));
    CHECK(set.kind == LIGHT_PROBE_GRID && set.probes == 12 && set.data != NULL);
    CHECK(set.count[0] == 3 && set.count[1] == 2 && set.count[2] == 2);
    CHECK(set.bytes == LIGHT_PROBE_HEADER_BYTES + 12 * LIGHT_PROBE_RECORD_BYTES);     // 156: no padding
    CHECK_NEAR(set.cell[0], 100.0, EPS);
    CHECK_NEAR(set.cell[1], 50.0, EPS);
    vec3_t lo, hi;
    CHECK(light_probe_bounds(&set, &lo, &hi));
    CHECK_NEAR(lo.x, 0.0, EPS);
    CHECK_NEAR(hi.x, 200.0, EPS);
    CHECK_NEAR(hi.y, 50.0, EPS);
    CHECK_NEAR(hi.z, 100.0, EPS);
    // Every probe as stored, where it stands
    for (int i = 0; i < set.probes; i++) {
        LightProbeSample s;
        vec3_t p;
        CHECK(light_probe_get(&set, i, &s, &p));
        check_grid_point(&s, (float)(i % 3), (float)((i / 3) % 2), (float)(i / 6));
        CHECK_NEAR(p.x, 100.0 * (i % 3), EPS);
        CHECK_NEAR(p.y, 50.0 * ((i / 3) % 2), EPS);
        CHECK_NEAR(p.z, 100.0 * (i / 6), EPS);
    }
    CHECK(!light_probe_get(&set, 12, NULL, NULL) && !light_probe_get(&set, -1, NULL, NULL));
    light_probe_free(&set);
    CHECK(set.kind == LIGHT_PROBE_EMPTY && set.data == NULL && set.probes == 0);
}

// Refused files leave an empty set that samples to the fallback
static void test_refused(void) {
    LightProbeSet set = LIGHT_PROBE_SET_EMPTY;
    CHECK(light_probe_load(&set, PROBE_DIR "/missing.lpb") == LIGHT_PROBE_IO);
    CHECK(light_probe_load(&set, NULL) == LIGHT_PROBE_IO);
    CHECK(set.kind == LIGHT_PROBE_EMPTY && set.data == NULL);
    LightProbeSample s = at(&set, 10.0f, 20.0f, 30.0f);
    const LightProbeSample fb = {LIGHT_PROBE_FALLBACK_FIELDS};
    check_same(&s, &fb, 0.0);
    // A game's own fallback
    set.fallback.ambient[0] = 0.7f;
    CHECK_NEAR(at(&set, 0, 0, 0).ambient[0], 0.7, EPS);
    CHECK(!light_probe_bounds(&set, &(vec3_t){0}, &(vec3_t){0}));

    // A good file, read whole, then damaged in each way the loader checks
    FILE *f = fopen(PROBE_DIR "/test_probe_grid.lpb", "rb");
    CHECK(f != NULL);
    if (!f) return;
    uint8_t good[256];
    const size_t n = fread(good, 1, sizeof(good), f);
    fclose(f);
    CHECK(n == 156);
    uint8_t bad[256];
    CHECK(light_probe_parse(&set, good, n) == LIGHT_PROBE_OK);
    light_probe_free(&set);
    memcpy(bad, good, n);
    bad[60] ^= 0x10;                                        // a probe's byte: the checksum
    CHECK(light_probe_parse(&set, bad, n) == LIGHT_PROBE_CRC && set.kind == LIGHT_PROBE_EMPTY);
    CHECK(light_probe_parse(&set, good, n - 4) == LIGHT_PROBE_FORMAT);   // truncated
    CHECK(light_probe_parse(&set, good, 20) == LIGHT_PROBE_FORMAT);      // shorter than the header
    memcpy(bad, good, n);
    bad[5] = 7;                                             // version 7
    CHECK(light_probe_parse(&set, bad, n) == LIGHT_PROBE_VERSION);
    memcpy(bad, good, n);
    bad[0] = 'X';
    CHECK(light_probe_parse(&set, bad, n) == LIGHT_PROBE_FORMAT);
    memcpy(bad, good, n);
    bad[6] = 3;                                             // an unknown kind
    CHECK(light_probe_parse(&set, bad, n) == LIGHT_PROBE_FORMAT);
    memcpy(bad, good, n);
    bad[9] = 65;                                            // 65 probes along x (and the count no longer matches)
    CHECK(light_probe_parse(&set, bad, n) == LIGHT_PROBE_LIMIT);
    memcpy(bad, good, n);
    bad[28] = 0x7F; bad[29] = 0x80; bad[30] = 0; bad[31] = 0;          // cell x = infinity
    CHECK(light_probe_parse(&set, bad, n) == LIGHT_PROBE_FORMAT);
    memcpy(bad, good, n);
    bad[28] = 0x80;                                         // cell x negative
    CHECK(light_probe_parse(&set, bad, n) == LIGHT_PROBE_FORMAT);
    CHECK(set.kind == LIGHT_PROBE_EMPTY && set.data == NULL);
    CHECK(strcmp(light_probe_status_name(LIGHT_PROBE_CRC), "crc") == 0);
    CHECK(strcmp(light_probe_status_name((LightProbeStatus)99), "?") == 0);
}

// Trilinear inside, the edges' light outside, every corner, the faces
static void test_grid_sampling(void) {
    LightProbeSet set = LIGHT_PROBE_SET_EMPTY;
    CHECK(load(&set, "test_probe_grid"));
    // On each probe: that probe
    for (int i = 0; i < set.probes; i++) {
        vec3_t p;
        light_probe_get(&set, i, NULL, &p);
        LightProbeSample s = at(&set, p.x, p.y, p.z);
        check_grid_point(&s, (float)(i % 3), (float)((i / 3) % 2), (float)(i / 6));
    }
    // Between: linear along each axis, and in the middle of a cell
    LightProbeSample s = at(&set, 50.0f, 0.0f, 0.0f);
    check_grid_point(&s, 0.5f, 0.0f, 0.0f);
    s = at(&set, 175.0f, 12.5f, 60.0f);
    check_grid_point(&s, 1.75f, 0.25f, 0.6f);
    s = at(&set, 150.0f, 25.0f, 50.0f);
    check_grid_point(&s, 1.5f, 0.5f, 0.5f);
    // Outside the box: clamped to its faces, edges and corners
    s = at(&set, -500.0f, -10.0f, -1.0f);
    check_grid_point(&s, 0.0f, 0.0f, 0.0f);
    s = at(&set, 900.0f, 900.0f, 900.0f);
    check_grid_point(&s, 2.0f, 1.0f, 1.0f);
    s = at(&set, 250.0f, 25.0f, -40.0f);                    // beyond x and z, inside y
    check_grid_point(&s, 2.0f, 0.5f, 0.0f);
    s = at(&set, 100.0f, 70.0f, 30.0f);                     // above the top layer
    check_grid_point(&s, 1.0f, 1.0f, 0.3f);
    // A position that is not finite samples at the origin's probe
    s = at(&set, NAN, INFINITY, -INFINITY);
    check_grid_point(&s, 0.0f, 0.0f, 0.0f);
    s = at(&set, 50.0f, NAN, 50.0f);                        // one coordinate is enough
    check_grid_point(&s, 0.0f, 0.0f, 0.0f);
    // Huge but finite: clamped to the edges before any conversion to an integer
    s = at(&set, 1e30f, 3e38f, -1e30f);
    check_grid_point(&s, 2.0f, 1.0f, 0.0f);
    light_probe_free(&set);
}

// Two probes lit from opposite sides: the blend loses direction to ambient
// (L1), it never points somewhere neither light comes from; a grid of one
// probe along y and z
static void test_opposite_lights(void) {
    LightProbeSet set = LIGHT_PROBE_SET_EMPTY;
    CHECK(load(&set, "test_probe_dirs"));
    CHECK(set.count[1] == 1 && set.count[2] == 1);
    LightProbeSample s = at(&set, -50.0f, 999.0f, -999.0f);     // probe 0, y and z ignored
    CHECK_NEAR(s.direction[0], 1.0, EPS);
    CHECK_NEAR(s.color[0], 1.0, EPS);
    CHECK_NEAR(s.ambient[0], 0.25, EPS);
    s = at(&set, 0.0f, 10.0f, 0.0f);                        // half way: no direction left
    for (int k = 0; k < 3; k++) {
        CHECK_NEAR(s.color[k], 0.0, EPS);
        CHECK_NEAR(s.ambient[k], 0.5, EPS);                 // the mean: 0.25 + 1 / 4
    }
    CHECK_NEAR(s.direction[1], 1.0, EPS);                   // the default direction, unit
    s = at(&set, -25.0f, 10.0f, 0.0f);                      // a quarter: 0.75 - 0.25 of the key along +x
    CHECK_NEAR(s.direction[0], 1.0, EPS);
    CHECK_NEAR(s.color[0], 0.5, EPS);
    CHECK_NEAR(s.ambient[0], 0.375, EPS);                   // mean 0.5 less a quarter of 0.5
    s = at(&set, 25.0f, 10.0f, 0.0f);
    CHECK_NEAR(s.direction[0], -1.0, EPS);
    CHECK_NEAR(s.color[2], 0.5, EPS);
    light_probe_free(&set);
}

static void test_points(void) {
    LightProbeSet set = LIGHT_PROBE_SET_EMPTY;
    CHECK(load(&set, "test_probe_points"));
    CHECK(set.kind == LIGHT_PROBE_POINTS && set.probes == 6 && set.points != NULL);
    CHECK(set.bytes == 48 + 6 * 21 + 2);
    vec3_t lo, hi;
    CHECK(light_probe_bounds(&set, &lo, &hi));
    CHECK_NEAR(lo.x, 0.0, EPS);
    CHECK_NEAR(hi.x, 500.0, EPS);
    CHECK_NEAR(set.reach, 200.0, EPS);                     // the tool's default: twice the spacing of 100
    vec3_t p;
    CHECK(light_probe_get(&set, 3, NULL, &p));
    CHECK_NEAR(p.x, 300.0, EPS);
    // On a point: mostly that point (its weight 1 - 1/200^2 against 1/100^2 -
    // 1/200^2 for each neighbour): within 1e-4 here
    CHECK_NEAR(at(&set, 0.0f, 0.0f, 0.0f).ambient[0], 0.0, 1e-4);
    CHECK_NEAR(at(&set, 300.0f, 0.0f, 0.0f).ambient[0], 0.375, 1e-4);
    CHECK_NEAR(at(&set, 300.0f, 0.0f, 0.0f).ambient[1], 0.125, 1e-4);
    // Half way between two: their mean (the others symmetric about it)
    CHECK_NEAR(at(&set, 250.0f, 0.0f, 0.0f).ambient[0], 0.3125, 1e-4);
    // No step anywhere, off the line too
    for (float x = 20.0f; x < 490.0f; x += 7.0f) {
        const float a = at(&set, x, 30.0f, 0.0f).ambient[0], b = at(&set, x + 0.01f, 30.0f, 0.0f).ambient[0];
        CHECK(fabsf(a - b) < 2e-4f);
    }
    // Monotonic along the line: the values rise with x
    float last = -1.0f;
    for (float x = 0.0f; x <= 500.0f; x += 25.0f) {
        const float a = at(&set, x, 0.0f, 0.0f).ambient[0];
        CHECK(a >= last - 1e-5f);
        last = a;
    }
    // Out of every point's reach: the nearest point's light (x 200 and 300
    // are equally far up there: the first of them, 200's)
    CHECK_NEAR(at(&set, 250.0f, 1000.0f, 0.0f).ambient[0], 0.25, EPS);
    // Very far, still a point's light (float32 no longer tells the distances apart there)
    const float far = at(&set, 250.0f, 1e6f, 0.0f).ambient[0];
    CHECK(far >= 0.0f && far <= 0.625f);
    CHECK_NEAR(at(&set, -900.0f, 0.0f, 0.0f).ambient[0], 0.0, EPS);
    CHECK_NEAR(at(&set, 1200.0f, 0.0f, 0.0f).ambient[0], 0.625, EPS);
    // A position that is not finite: on the first point
    CHECK_NEAR(at(&set, NAN, 0.0f, INFINITY).ambient[0], 0.0, 1e-4);
    light_probe_free(&set);
}

// The step the old nearest-four blend made (review L1-1): a corridor of
// cross-sections of four points walked along its centreline, where the four
// nearest are equally far. The ambient must rise from one section's value to
// the next without a step: no change between two samples 1 unit apart larger
// than STEP_BOUND (the blend's steepest is 0.0053 a unit; the old blend jumped
// 0.25 at the midpoint)
#define STEP_BOUND 0.01
static void test_corridor(void) {
    LightProbeSet set = LIGHT_PROBE_SET_EMPTY;
    CHECK(load(&set, "test_probe_corridor"));
    CHECK(set.probes == 12);
    CHECK_NEAR(set.reach, 100.0, EPS);                     // twice the widest spacing, 50 within a section
    float last = at(&set, 0.0f, 0.0f, 0.0f).ambient[0], worst = 0.0f;
    bool rising = true;
    for (int x = 1; x <= 200; x++) {
        const float a = at(&set, (float)x, 0.0f, 0.0f).ambient[0];
        if (fabsf(a - last) > worst) worst = fabsf(a - last);
        if (a < last - 1e-6f) rising = false;
        last = a;
    }
    CHECK(worst < STEP_BOUND);
    CHECK(rising);
    // Each section's own value on it (the neighbours out of reach: 106 > 100)
    CHECK_NEAR(at(&set, 0.0f, 0.0f, 0.0f).ambient[0], 0.0, EPS);
    CHECK_NEAR(at(&set, 100.0f, 0.0f, 0.0f).ambient[0], 0.25, EPS);
    CHECK_NEAR(at(&set, 200.0f, 0.0f, 0.0f).ambient[0], 0.5, EPS);
    // Across the midpoint: the mean, and no jump on either side of it
    CHECK_NEAR(at(&set, 50.0f, 0.0f, 0.0f).ambient[0], 0.125, 1e-5);
    CHECK(fabsf(at(&set, 49.9f, 0.0f, 0.0f).ambient[0] - at(&set, 50.1f, 0.0f, 0.0f).ambient[0]) < 0.002f);
    light_probe_free(&set);
}

// The centre of a box of eight: every point equally far, the mean; a unit off
// it, near the mean
static void test_box_centre(void) {
    LightProbeSet set = LIGHT_PROBE_SET_EMPTY;
    CHECK(load(&set, "test_probe_box"));
    CHECK_NEAR(set.reach, 200.0, EPS);
    CHECK_NEAR(at(&set, 0.0f, 0.0f, 0.0f).ambient[0], 0.4375, 1e-5);
    CHECK_NEAR(at(&set, 1.0f, 0.0f, 0.0f).ambient[0], 0.4375, 0.006);
    CHECK_NEAR(at(&set, 0.0f, -1.0f, 0.0f).ambient[0], 0.4375, 0.006);
    // On a corner: mostly that corner (the others at 100 or more)
    CHECK_NEAR(at(&set, 50.0f, 50.0f, 50.0f).ambient[0], 0.875, 0.001);
    light_probe_free(&set);
}

// Fewer points than any blend count: two, each reaching 80
static void test_pair(void) {
    LightProbeSet set = LIGHT_PROBE_SET_EMPTY;
    CHECK(load(&set, "test_probe_pair"));
    CHECK_NEAR(set.reach, 80.0, EPS);
    CHECK_NEAR(at(&set, 50.0f, 0.0f, 0.0f).ambient[0], 0.25, 1e-5);         // half way: the mean
    CHECK_NEAR(at(&set, 10.0f, 0.0f, 0.0f).ambient[0], 0.0, EPS);           // the other out of reach (90)
    // Leaving the reach is no step: just inside, one point; outside, the nearest: the same
    CHECK_NEAR(at(&set, -79.9f, 0.0f, 0.0f).ambient[0], 0.0, EPS);
    CHECK_NEAR(at(&set, -80.1f, 0.0f, 0.0f).ambient[0], 0.0, EPS);
    CHECK_NEAR(at(&set, 500.0f, 0.0f, 0.0f).ambient[0], 0.5, EPS);
    light_probe_free(&set);
}

// Two points on one place: both count, as near as LIGHT_PROBE_POINT_NEAR
static void test_coincident(void) {
    LightProbeSet set = LIGHT_PROBE_SET_EMPTY;
    CHECK(load(&set, "test_probe_twins"));
    CHECK_NEAR(set.reach, 200.0, EPS);                     // the coincident pair's spacing is not 0
    CHECK_NEAR(at(&set, 0.0f, 0.0f, 0.0f).ambient[0], 0.5, 1e-4);
    CHECK_NEAR(at(&set, 0.5f, 0.0f, 0.0f).ambient[0], 0.5, 1e-4);
    const LightProbeSample s = at(&set, 50.0f, 0.0f, 0.0f);
    CHECK(isfinite(s.ambient[0]) && s.ambient[0] > 0.0f && s.ambient[0] < 0.5f);
    light_probe_free(&set);
}

// The fallback is the engine's default light (lighting_init()): the two
// copies of those numbers cannot drift apart
static void test_fallback_is_default_light(void) {
    LightConfig L;
    lighting_init(&L);
    const LightProbeSample fb = {LIGHT_PROBE_FALLBACK_FIELDS};
    LightProbeSample from;
    light_probe_from_light(&L, &from);
    check_same(&fb, &from, 1e-6);
}

static LightProbeSample sample_of(float amb, float key, float dx, float dy, float dz) {
    return (LightProbeSample){{amb, amb, amb}, {key, key * 0.5f, 0.0f}, {dx, dy, dz}};
}

static void test_mix(void) {
    const LightProbeSample a = sample_of(0.2f, 1.0f, 0.0f, 1.0f, 0.0f);
    const LightProbeSample b = sample_of(0.4f, 0.6f, 1.0f, 0.0f, 0.0f);
    LightProbeSample s;
    light_probe_mix(&a, &b, 0.0f, &s);
    check_same(&s, &a, EPS);
    light_probe_mix(&a, &b, 1.0f, &s);
    check_same(&s, &b, EPS);
    light_probe_mix(&a, &b, 7.0f, &s);                      // clamped
    check_same(&s, &b, EPS);
    light_probe_mix(&a, &b, 0.5f, &s);                      // between: a direction between the two
    CHECK(s.direction[0] > 0.0f && s.direction[1] > 0.0f && fabsf(s.direction[2]) < 1e-6f);
    CHECK_NEAR(s.direction[0] * s.direction[0] + s.direction[1] * s.direction[1], 1.0, 1e-5);
    // The mean is kept: ambient + key / 4 of the mix is the mix of the means
    CHECK_NEAR(s.ambient[0] + 0.25f * s.color[0], 0.5 * (0.2 + 0.25) + 0.5 * (0.4 + 0.15), 1e-5);
    // Opposite keys of one colour cancel into ambient
    const LightProbeSample up = sample_of(0.1f, 0.8f, 0.0f, 1.0f, 0.0f), down = sample_of(0.1f, 0.8f, 0.0f, -1.0f, 0.0f);
    light_probe_mix(&up, &down, 0.5f, &s);
    CHECK_NEAR(s.color[0], 0.0, EPS);
    CHECK_NEAR(s.ambient[0], 0.3, EPS);
}

// The smoothing: at once when fresh, the time constant's 63 %, and the same
// state after one second at 60 and at 30 FPS
static void test_smooth(void) {
    const LightProbeSample a = sample_of(0.2f, 1.0f, 0.0f, 1.0f, 0.0f);
    const LightProbeSample b = sample_of(0.6f, 0.2f, 0.0f, 1.0f, 0.0f);
    LightProbeSmooth st;
    light_probe_smooth_reset(&st);
    LightProbeSample out;
    light_probe_smooth(&st, &a, 1.0f / 60.0f, 0.15f, &out);
    check_same(&out, &a, EPS);                              // the first target at once
    // One time constant in one step: 1 - 1/e of the way (the approximation's error)
    light_probe_smooth(&st, &b, 0.15f, 0.15f, &out);
    const double k = 1.0 - exp(-1.0);
    CHECK_NEAR(out.ambient[0] + 0.25 * out.color[0], (0.2 + 0.25) + k * ((0.6 + 0.05) - (0.2 + 0.25)), 2e-3);
    // 60 steps of 1/60 against 30 of 1/30
    LightProbeSmooth s60, s30;
    light_probe_smooth_reset(&s60);
    light_probe_smooth_reset(&s30);
    LightProbeSample o60, o30;
    light_probe_smooth(&s60, &a, 0.0f, 0.2f, &o60);
    light_probe_smooth(&s30, &a, 0.0f, 0.2f, &o30);
    for (int i = 0; i < 60; i++) light_probe_smooth(&s60, &b, 1.0f / 60.0f, 0.2f, &o60);
    for (int i = 0; i < 30; i++) light_probe_smooth(&s30, &b, 1.0f / 30.0f, 0.2f, &o30);
    check_same(&o60, &o30, 1e-3);
    CHECK_NEAR(o60.ambient[0], 0.6 - 0.4 * exp(-5.0), 2e-3);     // five time constants
    // No smoothing asked: at once
    light_probe_smooth(&s60, &a, 1.0f / 60.0f, 0.0f, &out);
    check_same(&out, &a, EPS);
    // A bad dt does not poison the state
    light_probe_smooth(&s60, &b, NAN, 0.2f, &out);
    CHECK(isfinite(out.ambient[0]) && isfinite(out.color[0]));
}

// Samples the caller made, with numbers that are not finite: whatever comes
// out is finite (the scene's light and Tiny3D's conversions never see a NaN)
static bool finite_sample(const LightProbeSample *s) {
    for (int k = 0; k < 3; k++)
        if (!isfinite(s->ambient[k]) || !isfinite(s->color[k]) || !isfinite(s->direction[k])) return false;
    return true;
}

static void test_not_finite(void) {
    const LightProbeSample bad = {{NAN, 0.2f, INFINITY}, {0.5f, NAN, -INFINITY}, {NAN, NAN, NAN}};
    const LightProbeSample good = sample_of(0.2f, 0.6f, 0.0f, 1.0f, 0.0f);
    LightProbeSample out;
    light_probe_mix(&bad, &good, 0.5f, &out);
    CHECK(finite_sample(&out));
    LightProbeSmooth st;
    light_probe_smooth_reset(&st);
    light_probe_smooth(&st, &bad, 1.0f / 60.0f, 0.15f, &out);
    CHECK(finite_sample(&out));
    light_probe_smooth(&st, &good, 1.0f / 60.0f, NAN, &out);           // a bad time constant: at once
    check_same(&out, &good, 1e-5);
    LightConfig L;
    lighting_init(&L);
    light_probe_to_light(&bad, &L);
    CHECK(isfinite(L.ambient[0]) && isfinite(L.ambient[2]) && isfinite(L.sun_color[1]) && isfinite(L.sun_intensity));
    CHECK(L.direction[0] == 0.0f && L.direction[1] == 1.0f && L.direction[2] == 0.0f);   // no direction: up
}

static void test_apply(void) {
    LightConfig L;
    lighting_init(&L);
    L.point_light_count = 2;
    L.specular_intensity = 0.3f;
    const LightProbeSample s = {{0.1f, 0.2f, 0.3f}, {1.5f, 0.75f, 0.3f}, {0.0f, 0.6f, 0.8f}};
    light_probe_to_light(&s, &L);
    CHECK_NEAR(L.ambient[2], 0.3, EPS);
    CHECK_NEAR(L.sun_intensity, 1.5, EPS);                  // the excess into the multiplier
    CHECK_NEAR(L.sun_color[0], 1.0, EPS);
    CHECK_NEAR(L.sun_color[1], 0.5, EPS);
    CHECK_NEAR(L.direction[1], 0.6, EPS);
    CHECK(L.point_light_count == 2);                        // the rest as it was
    CHECK_NEAR(L.specular_intensity, 0.3, EPS);
    LightProbeSample back;
    light_probe_from_light(&L, &back);
    check_same(&back, &s, EPS);
    // A dim key keeps intensity 1
    const LightProbeSample dim = {{0.1f, 0.1f, 0.1f}, {0.5f, 0.4f, 0.3f}, {0.0f, 1.0f, 0.0f}};
    light_probe_to_light(&dim, &L);
    CHECK_NEAR(L.sun_intensity, 1.0, EPS);
    CHECK_NEAR(L.sun_color[0], 0.5, EPS);
    // The lit colour of an upward face equals ambient + key either way
    const float n[3] = {0.0f, 1.0f, 0.0f};
    CHECK_NEAR(L.ambient[0] + L.sun_color[0] * L.sun_intensity * n[1], 0.6, EPS);
}

static void test_describe(void) {
    const LightProbeSample s = {{0.36f, 0.35f, 0.52f}, {1.2f, 0.0f, 0.2f}, {-0.62f, 0.45f, 0.64f}};
    char buf[96];
    const int n = light_probe_describe(&s, buf, sizeof(buf));
    CHECK(strcmp(buf, "amb 92 89 133 key 306 0 51 dir -62 +45 +64") == 0);
    CHECK(n == (int)strlen(buf));
    char tiny[8];
    CHECK(light_probe_describe(&s, tiny, sizeof(tiny)) == 7 && strcmp(tiny, "amb 92 ") == 0);
    CHECK(light_probe_describe(&s, tiny, 0) == 0);
}

void run_light_probe_tests(void) {
    RUN_TEST(test_load);
    RUN_TEST(test_refused);
    RUN_TEST(test_grid_sampling);
    RUN_TEST(test_opposite_lights);
    RUN_TEST(test_points);
    RUN_TEST(test_corridor);
    RUN_TEST(test_box_centre);
    RUN_TEST(test_pair);
    RUN_TEST(test_coincident);
    RUN_TEST(test_fallback_is_default_light);
    RUN_TEST(test_mix);
    RUN_TEST(test_smooth);
    RUN_TEST(test_not_finite);
    RUN_TEST(test_apply);
    RUN_TEST(test_describe);
}

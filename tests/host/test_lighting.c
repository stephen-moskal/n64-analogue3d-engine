#include "test.h"
#include "render/lighting.h"
#include "render/mesh.h"
#include <string.h>

// Per-vertex lighting (Phase 3 S5): lighting_vertex() in the lighting space
// lighting_vertex_setup() picks must give lighting_calculate()'s colour for
// the same world normal and position, before its clamp and 8-bit rounding.

static const float VIEW[3] = {0.0f, -0.6f, -0.8f};       // camera -> target, unit

// A configuration with every term: ambient, sun, specular, two point lights
// near the origin, one far away (culled for any object near the origin) and
// one switched off
static void test_config(LightConfig *cfg) {
    lighting_init(cfg);
    cfg->specular_intensity = 0.5f;
    cfg->shininess = 8;
    cfg->point_light_count = 4;
    cfg->point_lights[0] = (PointLight){{60, 50, -40}, {1.0f, 0.5f, 0.2f}, 1.5f, 300, true};
    cfg->point_lights[1] = (PointLight){{-80, -30, 70}, {0.2f, 0.4f, 1.0f}, 2.0f, 250, true};
    cfg->point_lights[2] = (PointLight){{5000, 0, 0}, {1.0f, 1.0f, 1.0f}, 2.0f, 400, true};
    cfg->point_lights[3] = (PointLight){{10, 10, 10}, {1.0f, 1.0f, 1.0f}, 2.0f, 400, false};
}

static void setup_space(LightVertex *lv, const LightConfig *cfg, const mat4_t *model,
                        bool allow_object) {
    memset(lv, 0, sizeof(*lv));
    lv->cfg = cfg;
    lv->model = model;
    mesh_normal_matrix(model, lv->cof);
    memcpy(lv->view_dir, VIEW, sizeof(VIEW));
    vec3_t c = {0, 0, 0};
    mesh_world_sphere(&c, 1.0f, model, &lv->center, &lv->radius);   // the local unit sphere
    lv->space = LIGHT_SPACE_NONE;
    lighting_vertex_setup(lv, allow_object);
}

static void setup(LightVertex *lv, const LightConfig *cfg, const mat4_t *model) {
    setup_space(lv, cfg, model, true);
}

// Local normal and position -> world, as mesh_draw's flat path does it
static void to_world(const mat4_t *m, const float cof[3][3], const float n[3], const float p[3],
                     float wn[3], float wp[3]) {
    for (int r = 0; r < 3; r++) {
        wn[r] = cof[0][r] * n[0] + cof[1][r] * n[1] + cof[2][r] * n[2];
        wp[r] = m->m[0][r] * p[0] + m->m[1][r] * p[1] + m->m[2][r] * p[2] + m->m[3][r];
    }
    float len = sqrtf(wn[0] * wn[0] + wn[1] * wn[1] + wn[2] * wn[2]);
    for (int r = 0; r < 3; r++) wn[r] /= len;
}

// The light at one vertex given in local space: the lighting space's inputs
// (local for object space, transformed for world space, as mesh_draw does)
static void vertex_light(const LightVertex *lv, const float n[3], const float p[3], float rgb[3]) {
    if (lv->space == LIGHT_SPACE_OBJECT) {
        lighting_vertex(lv, n, p, rgb);
    } else {
        float wn[3], wp[3];
        to_world(lv->model, lv->cof, n, p, wn, wp);
        lighting_vertex(lv, wn, wp, rgb);
    }
}

static bool expect_mismatch;    // a check for differences: don't print them

// lighting_calculate() truncates the clamped sum to 8 bits: the vertex's
// clamped light is in [c/255, (c+1)/255)
static bool matches(const float rgb[3], color_t c) {
    const uint8_t want[3] = {c.r, c.g, c.b};
    bool ok = true;
    for (int k = 0; k < 3; k++) {
        float lit = rgb[k] < 1.0f ? rgb[k] : 1.0f;
        float lo = want[k] / 255.0f;
        ok &= lit >= lo - 1e-4f && lit < lo + 1.0f / 255.0f + 1e-4f;
    }
    if (!ok && !expect_mismatch) printf("    vertex %.5f %.5f %.5f vs %d %d %d\n", (double)rgb[0], (double)rgb[1],
                    (double)rgb[2], c.r, c.g, c.b);
    return ok;
}

// Unit normals all around, and points inside the local unit sphere
static void sample(int i, float n[3], float p[3]) {
    float a = 0.7f * i, b = 0.31f * i - 1.4f;
    n[0] = cosf(b) * cosf(a); n[1] = sinf(b); n[2] = cosf(b) * sinf(a);
    float r = 0.95f * (float)((i * 7) % 10) / 10.0f;
    p[0] = r * cosf(1.3f * i); p[1] = r * sinf(0.9f * i); p[2] = r * cosf(0.4f * i + 1.0f) * 0.5f;
}

// How many sampled vertices get any light (so a term compared alone is not 0)
static int count_lit(const LightVertex *lv) {
    int lit = 0;
    for (int i = 0; i < 200; i++) {
        float n[3], p[3], rgb[3];
        sample(i, n, p);
        if (lv->space == LIGHT_SPACE_OBJECT) lighting_vertex(lv, n, p, rgb);
        else continue;
        lit += rgb[0] + rgb[1] + rgb[2] > 0.01f;
    }
    return lit;
}

static int compare_all(const LightConfig *cfg, const mat4_t *model, const LightVertex *lv) {
    int bad = 0;
    for (int i = 0; i < 200; i++) {
        float n[3], p[3], wn[3], wp[3], rgb[3];
        sample(i, n, p);
        to_world(model, lv->cof, n, p, wn, wp);
        vertex_light(lv, n, p, rgb);
        color_t want = lighting_calculate(cfg, wn, (float *)VIEW, wp);
        bad += !matches(rgb, want);
    }
    return bad;
}

// Rotation and uniform scale (mat4_from_srt with equal scales): object space,
// and lighting_calculate()'s colour at every sampled vertex
static void test_object_space(void) {
    LightConfig cfg;
    test_config(&cfg);
    const vec3_t scales[] = {{1, 1, 1}, {40, 40, 40}, {0.25f, 0.25f, 0.25f}};
    for (int s = 0; s < 3; s++) {
        mat4_t model;
        vec3_t t = {20, -10, 15};
        mat4_from_srt(&model, &scales[s], 0.3f, 1.1f, -0.7f, &t);
        LightVertex lv;
        setup(&lv, &cfg, &model);
        CHECK(lv.space == LIGHT_SPACE_OBJECT);
        CHECK(lv.point_count == 2 && lv.point_index[0] == 0 && lv.point_index[1] == 1);
        CHECK(compare_all(&cfg, &model, &lv) == 0);

        // World space forced (mesh_debug_set_world_light): the same lights,
        // the same colours
        LightVertex wv;
        setup_space(&wv, &cfg, &model, false);
        CHECK(wv.space == LIGHT_SPACE_WORLD);
        CHECK(wv.point_count == lv.point_count);
        CHECK(compare_all(&cfg, &model, &wv) == 0);
    }
}

// Non-uniform scale and a mirror: world space, the same colours
static void test_world_space(void) {
    LightConfig cfg;
    test_config(&cfg);
    const vec3_t scales[] = {{40, 100, 40}, {-30, 30, 30}, {1, 1, 1.01f}};
    for (int s = 0; s < 3; s++) {
        mat4_t model;
        vec3_t t = {-5, 30, 0};
        mat4_from_srt(&model, &scales[s], 0.2f, -0.5f, 0.9f, &t);
        LightVertex lv;
        setup(&lv, &cfg, &model);
        CHECK(lv.space == LIGHT_SPACE_WORLD);
        CHECK(compare_all(&cfg, &model, &lv) == 0);
    }
}

// Each term alone equals lighting_calculate()'s: ambient + sun diffuse,
// specular at every power-of-two shininess, each point light's diffuse
static void test_terms(void) {
    mat4_t model;
    vec3_t s = {50, 50, 50}, t = {0, 0, 0};
    mat4_from_srt(&model, &s, 0.0f, 0.6f, 0.0f, &t);
    LightConfig cfg;

    lighting_init(&cfg);                    // ambient and sun only
    cfg.specular_intensity = 0.0f;
    LightVertex lv;
    setup(&lv, &cfg, &model);
    CHECK(lv.point_count == 0);
    CHECK(compare_all(&cfg, &model, &lv) == 0);

    for (int e = 1; e <= 64; e *= 2) {      // ambient 0, sun off: specular alone
        lighting_init(&cfg);
        memset(cfg.ambient, 0, sizeof(cfg.ambient));
        cfg.sun_intensity = 0.0f;
        cfg.specular_intensity = 0.8f;
        cfg.shininess = e;
        setup(&lv, &cfg, &model);
        CHECK(compare_all(&cfg, &model, &lv) == 0);
        CHECK(count_lit(&lv) > 0);          // a narrower highlight at each step: a few at 64
    }

    for (int i = 0; i < 2; i++) {           // one point light alone
        test_config(&cfg);
        memset(cfg.ambient, 0, sizeof(cfg.ambient));
        cfg.sun_intensity = 0.0f;
        cfg.specular_intensity = 0.0f;
        for (int k = 0; k < MAX_POINT_LIGHTS; k++) cfg.point_lights[k].active = k == i;
        setup(&lv, &cfg, &model);
        CHECK(lv.point_count == 1 && lv.point_index[0] == i);
        CHECK(compare_all(&cfg, &model, &lv) == 0);
        CHECK(count_lit(&lv) > 50);
    }
}

// A point light whose sphere misses the object's bounding sphere is left out
// at setup, and adds exactly 0: with it switched off, every vertex gets the
// same bits, and lighting_calculate() the same colour
static void test_culled_light(void) {
    LightConfig on, off;
    test_config(&on);
    on.point_lights[2].position = (vec3_t){0, 0, 0};    // light 2: just out of reach
    on.point_lights[2].radius = 100.0f;
    mat4_t model;
    vec3_t s = {30, 30, 30}, t = {131, 0, 0};           // bounding sphere 30 at x = 131
    mat4_from_srt(&model, &s, 0.0f, 0.0f, 0.0f, &t);
    off = on;
    off.point_lights[2].active = false;
    LightVertex lv_on, lv_off;
    setup(&lv_on, &on, &model);
    setup(&lv_off, &off, &model);
    bool listed = false;
    for (int k = 0; k < lv_on.point_count; k++) listed |= lv_on.point_index[k] == 2;
    CHECK(!listed && lv_on.point_count == lv_off.point_count);
    int same = 0, calc_same = 0;
    for (int i = 0; i < 200; i++) {
        float n[3], p[3], wn[3], wp[3], a[3], b[3];
        sample(i, n, p);
        vertex_light(&lv_on, n, p, a);
        vertex_light(&lv_off, n, p, b);
        same += memcmp(a, b, sizeof(a)) == 0;
        to_world(&model, lv_on.cof, n, p, wn, wp);
        color_t ca = lighting_calculate(&on, wn, (float *)VIEW, wp);
        color_t cb = lighting_calculate(&off, wn, (float *)VIEW, wp);
        calc_same += memcmp(&ca, &cb, sizeof(ca)) == 0;
    }
    CHECK(same == 200 && calc_same == 200);

    // Moved into reach (the spheres overlap by 1 unit): listed again
    on.point_lights[2].radius = 102.0f;
    setup(&lv_on, &on, &model);
    listed = false;
    for (int k = 0; k < lv_on.point_count; k++) listed |= lv_on.point_index[k] == 2;
    CHECK(listed);
    CHECK(compare_all(&on, &model, &lv_on) == 0);
}

// A shininess that is not a power of two (lighting_vertex_setup() asserts it
// in debug builds, and the host build has the asserts): rounded down, so 12
// takes 8's squarings and is lit as 8, which differs from
// lighting_calculate() at 12 (it multiplies 12 out exactly)
static void test_shininess_rounding(void) {
    CHECK(lighting_spec_squarings(1) == 0);
    CHECK(lighting_spec_squarings(2) == 1);
    CHECK(lighting_spec_squarings(8) == 3);
    CHECK(lighting_spec_squarings(64) == 6);
    CHECK(lighting_spec_squarings(12) == 3);        // 8
    CHECK(lighting_spec_squarings(63) == 5);        // 32
    CHECK(lighting_spec_squarings(0) == 0);         // n.h itself; lighting_calculate(): 1
    CHECK(lighting_spec_squarings(-4) == 0);

    mat4_t model;
    vec3_t s = {50, 50, 50}, t = {0, 0, 0};
    mat4_from_srt(&model, &s, 0.0f, 0.6f, 0.0f, &t);
    LightConfig cfg;                                // specular alone
    lighting_init(&cfg);
    memset(cfg.ambient, 0, sizeof(cfg.ambient));
    cfg.sun_intensity = 0.0f;
    cfg.specular_intensity = 0.8f;
    cfg.shininess = 8;
    LightVertex lv;
    setup(&lv, &cfg, &model);
    CHECK(lv.spec_squarings == lighting_spec_squarings(12));
    CHECK(compare_all(&cfg, &model, &lv) == 0);     // what 12 gets: lighting_calculate() at 8 ...
    cfg.shininess = 12;
    expect_mismatch = true;
    CHECK(compare_all(&cfg, &model, &lv) > 0);      // ... not at 12
    expect_mismatch = false;
}

// The camera looking straight at the sun (the direction to the sun equals
// the view direction): no half vector, no specular (lighting_calculate()
// skips it too)
static void test_no_half_vector(void) {
    LightConfig cfg;
    lighting_init(&cfg);
    memset(cfg.ambient, 0, sizeof(cfg.ambient));
    cfg.sun_intensity = 0.0f;
    cfg.specular_intensity = 1.0f;
    cfg.direction[0] = VIEW[0]; cfg.direction[1] = VIEW[1]; cfg.direction[2] = VIEW[2];
    mat4_t model;
    vec3_t s = {10, 10, 10}, t = {0, 0, 0};
    mat4_from_srt(&model, &s, 0.0f, 0.0f, 0.0f, &t);
    LightVertex lv;
    setup(&lv, &cfg, &model);
    CHECK(lv.half[0] == 0.0f && lv.half[1] == 0.0f && lv.half[2] == 0.0f);
    float n[3] = {0, 0, -1}, p[3] = {0, 0, 0}, rgb[3];
    lighting_vertex(&lv, n, p, rgb);
    CHECK(rgb[0] == 0.0f && rgb[1] == 0.0f && rgb[2] == 0.0f);
}

// D45: the highlight belongs on the face turned to the viewer. The camera
// looks along +Z with the sun behind it: a face whose normal points back at
// the camera gets the full highlight, a face turned away none (until
// 2026-12-03 it was the other way round)
static void test_specular_side(void) {
    LightConfig cfg;
    lighting_init(&cfg);
    memset(cfg.ambient, 0, sizeof(cfg.ambient));
    cfg.sun_intensity = 0.0f;
    cfg.specular_intensity = 1.0f;
    cfg.point_light_count = 0;
    cfg.direction[0] = 0.0f; cfg.direction[1] = 0.0f; cfg.direction[2] = -1.0f;
    float view[3] = {0.0f, 0.0f, 1.0f};
    float toward[3] = {0.0f, 0.0f, -1.0f}, away[3] = {0.0f, 0.0f, 1.0f};
    color_t lit = lighting_calculate(&cfg, toward, view, NULL);
    CHECK(lit.r == 255 && lit.g == 255 && lit.b == 255);
    color_t dark = lighting_calculate(&cfg, away, view, NULL);
    CHECK(dark.r == 0 && dark.g == 0 && dark.b == 0);

    // The per-vertex path agrees (world space: the model is the identity)
    mat4_t model;
    vec3_t sc = {1, 1, 1}, t = {0, 0, 0};
    mat4_from_srt(&model, &sc, 0.0f, 0.0f, 0.0f, &t);
    LightVertex lv;
    memset(&lv, 0, sizeof(lv));
    lv.cfg = &cfg;
    lv.model = &model;
    mesh_normal_matrix(&model, lv.cof);
    memcpy(lv.view_dir, view, sizeof(view));
    vec3_t c = {0, 0, 0};
    mesh_world_sphere(&c, 1.0f, &model, &lv.center, &lv.radius);
    lighting_vertex_setup(&lv, true);
    float p[3] = {0, 0, 0}, rgb[3];
    lighting_vertex(&lv, toward, p, rgb);
    CHECK_NEAR(rgb[0], 1.0, 1e-5);
    lighting_vertex(&lv, away, p, rgb);
    CHECK(rgb[0] == 0.0f);
}

// A default point light lights what faces it within its radius (F21); a
// zeroed one adds nothing
static void test_point_light_default(void) {
    LightConfig cfg;
    lighting_init(&cfg);
    cfg.specular_intensity = 0.0f;
    float up[3] = {0.0f, 1.0f, 0.0f};
    float view[3] = {VIEW[0], VIEW[1], VIEW[2]};
    const float p[3] = {0.0f, 0.0f, 0.0f};
    color_t base = lighting_calculate(&cfg, up, view, p);

    const PointLight d = POINT_LIGHT_DEFAULT;
    CHECK(d.active && d.intensity == 1.0f && d.radius == POINT_LIGHT_DEFAULT_RADIUS);
    CHECK(d.color[0] == 1.0f && d.color[1] == 1.0f && d.color[2] == 1.0f);
    cfg.point_lights[0] = POINT_LIGHT(.position = {0.0f, 100.0f, 0.0f}, .color = {1.0f, 0.5f, 0.0f});
    CHECK(cfg.point_lights[0].intensity == 1.0f && cfg.point_lights[0].color[1] == 0.5f);
    cfg.point_light_count = 1;
    color_t lit = lighting_calculate(&cfg, up, view, p);
    CHECK(lit.r > base.r && lit.g > base.g && lit.b == base.b);

    cfg.point_lights[0] = (PointLight){.position = {0.0f, 100.0f, 0.0f}};
    color_t zero = lighting_calculate(&cfg, up, view, p);
    CHECK(zero.r == base.r && zero.g == base.g && zero.b == base.b);
}

void run_lighting_tests(void) {
    RUN_TEST(test_point_light_default);
    RUN_TEST(test_object_space);
    RUN_TEST(test_world_space);
    RUN_TEST(test_terms);
    RUN_TEST(test_culled_light);
    RUN_TEST(test_shininess_rounding);
    RUN_TEST(test_no_half_vector);
    RUN_TEST(test_specular_side);
}

#include "test.h"
#include "scenes/valley_calc.h"
#include "scenes/valley_fx.h"
#include <string.h>

// The shrine valley's arithmetic (Phase 4 E2, scenes/valley_calc.h): the fog
// stretched to the valley, the flame in front of the paper, the flames' own
// speeds and starts, the feature list of a VALLEY_FX mask.

static void test_fog_scale(void) {
    // Dusk's 200-900 over a courtyard: 1,600-7,200 over the valley, which
    // puts the far ridge seen from the mouth (8,400 units) past the far end
    CHECK_NEAR(valley_fog_scaled(200.0f), 1600.0f, 1e-3);
    CHECK_NEAR(valley_fog_scaled(900.0f), 7200.0f, 1e-3);
    CHECK(valley_fog_scaled(900.0f) < 8400.0f);
    // ... and inside the camera's far plane (valley_scene.c: 9,000), so that
    // a fully fogged ridge is drawn before the plane cuts it
    CHECK(valley_fog_scaled(900.0f) < 9000.0f);
    CHECK_NEAR(valley_fog_scaled(0.0f), 0.0f, 1e-6);
}

static void test_flame_at(void) {
    const vec3_t box = {100.0f, 80.0f, -200.0f};
    // In front of the box toward the eye, along the ground, `front` away
    vec3_t p = valley_flame_at(box, (vec3_t){100.0f, 300.0f, 200.0f}, 23.0f);
    CHECK_NEAR(p.x, 100.0f, 1e-4);
    CHECK_NEAR(p.y, 80.0f, 1e-4);                       // the height stays the box's
    CHECK_NEAR(p.z, -177.0f, 1e-3);
    // Seen corner-on: still `front` from the centre, on the line to the eye
    p = valley_flame_at(box, (vec3_t){400.0f, 0.0f, 100.0f}, 23.0f);
    const float dx = p.x - box.x, dz = p.z - box.z;
    CHECK_NEAR(sqrtf(dx * dx + dz * dz), 23.0f, 1e-3);
    CHECK_NEAR(dx, dz, 1e-3);                           // the eye lies on the diagonal
    CHECK(dx > 0.0f);
    // An eye straight above keeps the centre (no direction to move along)
    p = valley_flame_at(box, (vec3_t){100.0f, 500.0f, -200.0f}, 23.0f);
    CHECK_NEAR(p.x, box.x, 1e-6);
    CHECK_NEAR(p.z, box.z, 1e-6);
    // The fire box's half diagonal is 0.23 * sqrt(2) = 0.325 Blender units:
    // the scene's front (valley_fx.c, 0.36) lies outside every corner
    CHECK(0.36f > 0.23f * sqrtf(2.0f));
}

static void test_within(void) {
    const vec3_t a = {0.0f, 0.0f, 0.0f};
    CHECK(valley_within(a, (vec3_t){3.0f, 4.0f, 0.0f}, 5.0f));
    CHECK(!valley_within(a, (vec3_t){3.0f, 4.0f, 0.1f}, 5.0f));
    CHECK(valley_within(a, a, 0.0f));
}

static void test_flame_variety(void) {
    // Sixteen lanterns: speeds within 0.85..1.15, starts within 0..1 s, and
    // no two neighbours alike (the point of it)
    for (int i = 0; i < 16; i++) {
        const float s = valley_flame_speed(i), t = valley_flame_start(i);
        CHECK(s >= 0.85f && s <= 1.15f);
        CHECK(t >= 0.0f && t <= 1.0f);
        if (i > 0) CHECK(fabsf(s - valley_flame_speed(i - 1)) > 1e-3f || fabsf(t - valley_flame_start(i - 1)) > 1e-3f);
    }
    // The same every run: a measuring build's flames do not depend on chance
    CHECK(valley_flame_speed(5) == valley_flame_speed(5));
}

static void test_fx_names(void) {
    char buf[64];
    CHECK(strcmp(valley_fx_names(VALLEY_FX_ALL, buf, sizeof(buf)), "fog,pano,flames,flies,shadows,roof") == 0);
    CHECK(strcmp(valley_fx_names(0, buf, sizeof(buf)), "none") == 0);
    CHECK(strcmp(valley_fx_names(VALLEY_FX_FOG | VALLEY_FX_SHADOWS, buf, sizeof(buf)), "fog,shadows") == 0);
    // A short buffer ends at a whole name, never mid-word, and stays terminated
    char small[12];
    valley_fx_names(VALLEY_FX_ALL, small, sizeof(small));
    CHECK(strcmp(small, "fog,pano") == 0);
    // The bits are the six features: the mask of every one is VALLEY_FX_ALL
    CHECK((VALLEY_FX_FOG | VALLEY_FX_PANORAMA | VALLEY_FX_FLAMES | VALLEY_FX_FIREFLIES | VALLEY_FX_SHADOWS |
           VALLEY_FX_ROOF) == VALLEY_FX_ALL);
}

void run_valley_tests(void) {
    RUN_TEST(test_fog_scale);
    RUN_TEST(test_flame_at);
    RUN_TEST(test_within);
    RUN_TEST(test_flame_variety);
    RUN_TEST(test_fx_names);
}

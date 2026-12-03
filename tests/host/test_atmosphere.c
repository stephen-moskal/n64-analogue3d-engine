#include "test.h"
#include "render/atmosphere.h"
#include "render/postfx_grade.h"
#include <string.h>

// Atmosphere presets (audit finding F18): the built-in table's invariants and
// what a preset does to a scene's light (atmosphere_preset.c). Applying fog,
// sky and grade (atmosphere.c) needs the renderer and is checked in ares.

static bool same_rgb(color_t a, color_t b) {
    return a.r == b.r && a.g == b.g && a.b == b.b;
}

// Every built-in preset turns fog and sky on, and its bottom sky band, its fog
// colour and its background are one colour, so distant geometry fades into
// the horizon without a seam (LIGHTING.md)
static void test_builtin_table(void) {
    for (int i = 0; i < ATMOSPHERE_PRESET_COUNT; i++) {
        const AtmospherePreset *p = &atmosphere_presets[i];
        CHECK(atmosphere_get_preset((AtmospherePresetID)i) == p);
        CHECK(p->name != NULL && p->name[0] != '\0');
        CHECK(p->fog.enabled && p->sky.enabled);
        CHECK(p->sky.band_count >= 1 && p->sky.band_count <= SKY_MAX_BANDS);
        CHECK(p->fog.far_distance > p->fog.near_distance);
        CHECK(same_rgb(p->sky.band_colors[p->sky.band_count - 1], p->fog.color));
        CHECK(same_rgb(p->bg_color, p->fog.color));
        CHECK(p->grade >= 0 && p->grade < GRADE_COUNT);      // each carries a grade: Auto's pick
        // No built-in moves the sun: a scene keeps its own direction
        CHECK(p->lighting.direction[0] == 0.0f && p->lighting.direction[1] == 0.0f &&
              p->lighting.direction[2] == 0.0f);
    }
    // Out of range: Clear Day, never a read past the table
    CHECK(atmosphere_get_preset((AtmospherePresetID)-1) == &atmosphere_presets[ATMOSPHERE_CLEAR_DAY]);
    CHECK(atmosphere_get_preset((AtmospherePresetID)ATMOSPHERE_PRESET_COUNT) ==
          &atmosphere_presets[ATMOSPHERE_CLEAR_DAY]);
}

// The preset's sun and ambient go into the light; the rest of the light, and
// its direction when the preset gives none, stay the scene's
static void test_preset_light_keeps_the_rest(void) {
    LightConfig L;
    lighting_init(&L);
    L.direction[0] = 0.0f; L.direction[1] = 1.0f; L.direction[2] = 0.0f;
    L.specular_intensity = 0.25f;
    L.point_light_count = 2;
    L.point_lights[1].intensity = 3.0f;
    L.shadow.mode = SHADOW_BLOB;
    L.shadow.darkness = 0.4f;

    const AtmospherePreset *p = atmosphere_get_preset(ATMOSPHERE_SUNSET);
    atmosphere_preset_light(p, &L);
    CHECK(L.sun_intensity == p->lighting.sun_intensity);
    for (int i = 0; i < 3; i++) {
        CHECK(L.sun_color[i] == p->lighting.sun_color[i]);
        CHECK(L.ambient[i] == p->lighting.ambient[i]);
    }
    CHECK(L.direction[0] == 0.0f && L.direction[1] == 1.0f && L.direction[2] == 0.0f);
    CHECK(L.specular_intensity == 0.25f);
    CHECK(L.point_light_count == 2 && L.point_lights[1].intensity == 3.0f);
    CHECK(L.shadow.mode == SHADOW_BLOB && L.shadow.darkness == 0.4f);
}

// A game's own preset: a direction of any length arrives as a unit vector
static const AtmospherePreset harbour_dawn = {
    .name = "Harbour Dawn",
    .fog = {.enabled = true, .color = {0xB8, 0x98, 0x90, 0xFF}, .near_distance = 600.0f, .far_distance = 4000.0f},
    .sky = {.enabled = true, .band_count = 3,
            .band_colors = {{0x40, 0x50, 0x90, 0xFF}, {0xC0, 0x90, 0x80, 0xFF}, {0xB8, 0x98, 0x90, 0xFF}}},
    .bg_color = {0xB8, 0x98, 0x90, 0xFF},
    .lighting = {.sun_intensity = 0.8f, .ambient = {0.2f, 0.18f, 0.2f}, .sun_color = {1.0f, 0.75f, 0.6f},
                 .direction = {3.0f, 1.0f, 0.0f}},
    .grade = ATMOSPHERE_GRADE_KEEP,
};

static void test_game_preset(void) {
    LightConfig L;
    lighting_init(&L);
    atmosphere_preset_light(&harbour_dawn, &L);
    const float n = sqrtf(10.0f);
    CHECK_NEAR(L.direction[0], 3.0f / n, 1e-6f);
    CHECK_NEAR(L.direction[1], 1.0f / n, 1e-6f);
    CHECK_NEAR(L.direction[2], 0.0f, 1e-6f);
    CHECK(L.sun_intensity == 0.8f && L.sun_color[1] == 0.75f && L.ambient[1] == 0.18f);
    CHECK(harbour_dawn.grade < 0);                          // atmosphere_apply() leaves the grade alone
}

// A preset with no light (a zeroed hint: a fog-and-sky-only preset) keeps the
// scene's sun and ambient instead of lighting it black
static void test_preset_without_light(void) {
    LightConfig L;
    lighting_init(&L);
    const LightConfig before = L;
    static const AtmospherePreset fog_only = {
        .name = "Fog only",
        .fog = {.enabled = true, .color = {0x80, 0x80, 0x80, 0xFF}, .near_distance = 100.0f, .far_distance = 500.0f},
    };
    atmosphere_preset_light(&fog_only, &L);
    CHECK(L.sun_intensity == before.sun_intensity);
    for (int i = 0; i < 3; i++)
        CHECK(L.sun_color[i] == before.sun_color[i] && L.ambient[i] == before.ambient[i] &&
              L.direction[i] == before.direction[i]);
    // Any one value given: the hint is applied whole (a dark ambient-only night)
    static const AtmospherePreset ambient_only = {.lighting = {.ambient = {0.05f, 0.05f, 0.1f}}};
    atmosphere_preset_light(&ambient_only, &L);
    CHECK(L.ambient[2] == 0.1f && L.sun_intensity == 0.0f && L.sun_color[0] == 0.0f);
}

// The band count the sky setters keep: sky_draw() reads band_colors[n - 1]
static void test_band_count_clamp(void) {
    CHECK(sky_band_count_clamped(-3) == 0);
    CHECK(sky_band_count_clamped(0) == 0);
    for (int n = 1; n <= SKY_MAX_BANDS; n++) CHECK(sky_band_count_clamped(n) == n);
    CHECK(sky_band_count_clamped(SKY_MAX_BANDS + 1) == SKY_MAX_BANDS);
    CHECK(sky_band_count_clamped(1000) == SKY_MAX_BANDS);
}

void run_atmosphere_tests(void) {
    RUN_TEST(test_builtin_table);
    RUN_TEST(test_preset_light_keeps_the_rest);
    RUN_TEST(test_game_preset);
    RUN_TEST(test_preset_without_light);
    RUN_TEST(test_band_count_clamp);
}

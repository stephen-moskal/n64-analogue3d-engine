#include "atmosphere.h"
#include "skybox.h"
#include "postfx_grade.h"
#include "../engine/hot.h"
#include "../engine/engine_config.h"
#include "../debug/stats.h"
#include "../debug/engine_debug.h"
#include <string.h>

// ============================================================
// Global State
// ============================================================

static FogConfig g_fog = {
    .enabled = false,
    .color = {0x80, 0x80, 0x90, 0xFF},
    .near_distance = 200.0f,
    .far_distance  = 1200.0f,
};

static SkyConfig g_sky = {
    .enabled = false,
    .band_count = 4,
    .band_colors = {
        {0x40, 0x60, 0xC0, 0xFF},
        {0x70, 0x90, 0xD0, 0xFF},
        {0xA0, 0xB8, 0xD8, 0xFF},
        {0xC0, 0xD0, 0xE0, 0xFF},
    },
};

// ============================================================
// Init
// ============================================================

void atmosphere_init(void) {
    g_fog.enabled = false;
    g_fog.color = RGBA32(0x80, 0x80, 0x90, 0xFF);
    g_fog.near_distance = 200.0f;
    g_fog.far_distance  = 1200.0f;

    g_sky.enabled = false;
    g_sky.band_count = 4;
    g_sky.band_colors[0] = RGBA32(0x40, 0x60, 0xC0, 0xFF);
    g_sky.band_colors[1] = RGBA32(0x70, 0x90, 0xD0, 0xFF);
    g_sky.band_colors[2] = RGBA32(0xA0, 0xB8, 0xD8, 0xFF);
    g_sky.band_colors[3] = RGBA32(0xC0, 0xD0, 0xE0, 0xFF);
}

// ============================================================
// Fog Getters/Setters
// ============================================================

void atmosphere_set_fog_enabled(bool enabled) { g_fog.enabled = enabled; }
ENGINE_HOT bool atmosphere_get_fog_enabled(void) { return g_fog.enabled; }

void atmosphere_set_fog_color(color_t color) { g_fog.color = color; }

void atmosphere_set_fog_near(float near_dist) { g_fog.near_distance = near_dist; }
float atmosphere_get_fog_near(void) { return g_fog.near_distance; }

void atmosphere_set_fog_far(float far_dist) { g_fog.far_distance = far_dist; }
float atmosphere_get_fog_far(void) { return g_fog.far_distance; }

ENGINE_HOT const FogConfig *atmosphere_get_fog(void) { return &g_fog; }

// ============================================================
// Sky Getters/Setters
// ============================================================

void atmosphere_set_sky_enabled(bool enabled) { g_sky.enabled = enabled; }
bool atmosphere_get_sky_enabled(void) { return g_sky.enabled; }

void atmosphere_set_sky_config(const SkyConfig *sky) {
    if (!sky) return;
    g_sky = *sky;
    // sky_draw() reads band_colors[band_count - 1]: past the array it would
    // read the next variable's bytes as colours
    const int n = sky_band_count_clamped(g_sky.band_count);
    if (n != g_sky.band_count) {
        static bool logged;
        if (!logged) {
            logged = true;
            ENGINE_LOG("atmosphere: SkyConfig.band_count %d outside 0..SKY_MAX_BANDS (%d): clamped "
                       "(logged once)\n", g_sky.band_count, SKY_MAX_BANDS);
        }
        g_sky.band_count = n;
    }
}

const SkyConfig *atmosphere_get_sky(void) { return &g_sky; }

// ============================================================
// Presets (the table and the light: atmosphere_preset.c)
// ============================================================

void atmosphere_apply(const AtmospherePreset *preset) {
    assertf(preset, "atmosphere_apply(NULL)");
    if (!preset) return;
    g_fog = preset->fog;
    atmosphere_set_sky_config(&preset->sky);
    if (preset->grade >= 0) grade_set((GradeId)preset->grade);
}

void atmosphere_apply_preset(AtmospherePresetID id) {
    const AtmospherePreset *p = atmosphere_get_preset(id);
    g_fog = p->fog;
    g_sky = p->sky;
    // bg_color must be applied by the caller (lives on Scene struct)
}

// ============================================================
// Fog Utility Functions
// ============================================================

ENGINE_HOT float fog_calculate_factor(float camera_depth) {
    if (!g_fog.enabled) return 0.0f;

    float range = g_fog.far_distance - g_fog.near_distance;
    if (range < 1.0f) range = 1.0f;

    float t = (camera_depth - g_fog.near_distance) / range;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;

    return t;
}

ENGINE_HOT_FLOOR color_t fog_blend_color(color_t original, float camera_depth) {
    if (!g_fog.enabled) return original;

    float fog_t = fog_calculate_factor(camera_depth);
    if (fog_t <= 0.0f) return original;

    float inv_t = 1.0f - fog_t;
    uint8_t r = (uint8_t)(original.r * inv_t + g_fog.color.r * fog_t);
    uint8_t g = (uint8_t)(original.g * inv_t + g_fog.color.g * fog_t);
    uint8_t b = (uint8_t)(original.b * inv_t + g_fog.color.b * fog_t);

    return RGBA32(r, g, b, original.a);
}

// ============================================================
// Sky Renderer
// ============================================================

bool sky_covers_screen(void) {
    return g_sky.enabled && g_sky.band_count >= 1;
}

void sky_draw(const Camera *cam, const LightConfig *light) {
    if (!sky_covers_screen()) return;
    sky_stats_begin();

    // The panorama's band for this view (none without a panorama): the
    // gradient ends at its bottom row and the horizon colour fills below it,
    // so the band's opaque bottom rows meet the ground haze, and the far
    // floor fades into the same colour
    const color_t horizon = g_sky.band_colors[g_sky.band_count - 1];
    SkyBandPlan band;
    const int ground_y = skybox_begin(cam, light, horizon, &band);

    // Single color: fill entire screen
    if (g_sky.band_count == 1) {
        rdpq_set_mode_fill(g_sky.band_colors[0]);
        rdpq_fill_rectangle(0, 0, ENGINE_SCREEN_W, ENGINE_SCREEN_H);
        STATS_INC(fill_rects);
        sky_stats_add_fills(1);
        skybox_draw(&band);
        return;
    }

    // Smooth gradient: 4-pixel strips interpolating the band colours,
    // neighbours of the same 16-bit colour merged into one rectangle (the
    // same pixels from fewer commands; sky_band.c)
    SkyRun runs[ENGINE_SCREEN_H / SKY_STRIP_H];
    const int n = sky_gradient_runs(g_sky.band_colors, g_sky.band_count, ENGINE_SCREEN_H, ground_y, runs);
    int fills = n;

    rdpq_set_mode_fill(g_sky.band_colors[0]);   // mode once; strips change only the colour
    for (int i = 0; i < n; i++) {
        rdpq_set_fill_color(runs[i].c);
        rdpq_fill_rectangle(0, runs[i].y0, ENGINE_SCREEN_W, runs[i].y1);
        STATS_INC(fill_rects);
    }
    if (ground_y < ENGINE_SCREEN_H) {
        rdpq_set_fill_color(horizon);
        rdpq_fill_rectangle(0, ground_y, ENGINE_SCREEN_W, ENGINE_SCREEN_H);
        STATS_INC(fill_rects);
        fills++;
    }
    sky_stats_add_fills(fills);
    skybox_draw(&band);
}

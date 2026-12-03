#include "atmosphere.h"
#include "skybox.h"
#include "postfx_grade.h"
#include "../engine/hot.h"
#include "../engine/engine_config.h"
#include "../debug/stats.h"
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
// Presets — bottom sky band = fog color = bg_color for seamless blending
// ============================================================

static const AtmospherePreset presets[ATMOSPHERE_PRESET_COUNT] = {
    [ATMOSPHERE_CLEAR_DAY] = {
        .name = "Clear Day",
        .fog = {
            .enabled = true,
            .color = {0xC0, 0xD8, 0xE8, 0xFF},
            .near_distance = 400.0f,
            .far_distance  = 1400.0f,
        },
        .sky = {
            .enabled = true,
            .band_count = 4,
            .band_colors = {
                {0x30, 0x50, 0xC0, 0xFF},
                {0x50, 0x80, 0xD0, 0xFF},
                {0x90, 0xB0, 0xE0, 0xFF},
                {0xC0, 0xD8, 0xE8, 0xFF},
            },
        },
        .bg_color = {0xC0, 0xD8, 0xE8, 0xFF},
        .lighting = {
            .sun_intensity = 1.0f,
            .ambient = {0.20f, 0.20f, 0.25f},
            .sun_color = {0.85f, 0.80f, 0.70f},
        },
        .grade = GRADE_OFF,
    },
    [ATMOSPHERE_OVERCAST] = {
        .name = "Overcast",
        .fog = {
            .enabled = true,
            .color = {0x88, 0x88, 0x90, 0xFF},
            .near_distance = 250.0f,
            .far_distance  = 1000.0f,
        },
        .sky = {
            .enabled = true,
            .band_count = 3,
            .band_colors = {
                {0x70, 0x70, 0x78, 0xFF},
                {0x80, 0x80, 0x88, 0xFF},
                {0x88, 0x88, 0x90, 0xFF},
            },
        },
        .bg_color = {0x88, 0x88, 0x90, 0xFF},
        .lighting = {
            .sun_intensity = 0.6f,
            .ambient = {0.25f, 0.25f, 0.28f},
            .sun_color = {0.70f, 0.70f, 0.75f},
        },
        .grade = GRADE_COOL,
    },
    [ATMOSPHERE_FOGGY] = {
        .name = "Foggy",
        .fog = {
            .enabled = true,
            .color = {0xA0, 0xA0, 0xA8, 0xFF},
            .near_distance = 100.0f,
            .far_distance  = 600.0f,
        },
        .sky = {
            .enabled = true,
            .band_count = 2,
            .band_colors = {
                {0x90, 0x90, 0x98, 0xFF},
                {0xA0, 0xA0, 0xA8, 0xFF},
            },
        },
        .bg_color = {0xA0, 0xA0, 0xA8, 0xFF},
        .lighting = {
            .sun_intensity = 0.4f,
            .ambient = {0.30f, 0.30f, 0.32f},
            .sun_color = {0.65f, 0.65f, 0.70f},
        },
        .grade = GRADE_OFF,
    },
    [ATMOSPHERE_DENSE_FOG] = {
        .name = "Dense Fog",
        .fog = {
            .enabled = true,
            .color = {0xB0, 0xB0, 0xB0, 0xFF},
            .near_distance = 50.0f,
            .far_distance  = 350.0f,
        },
        .sky = {
            .enabled = true,
            .band_count = 2,
            .band_colors = {
                {0xA8, 0xA8, 0xA8, 0xFF},
                {0xB0, 0xB0, 0xB0, 0xFF},
            },
        },
        .bg_color = {0xB0, 0xB0, 0xB0, 0xFF},
        .lighting = {
            .sun_intensity = 0.2f,
            .ambient = {0.35f, 0.35f, 0.35f},
            .sun_color = {0.60f, 0.60f, 0.65f},
        },
        .grade = GRADE_OFF,
    },
    [ATMOSPHERE_SUNSET] = {
        .name = "Sunset",
        .fog = {
            .enabled = true,
            .color = {0xD0, 0x80, 0x40, 0xFF},
            .near_distance = 300.0f,
            .far_distance  = 1200.0f,
        },
        .sky = {
            .enabled = true,
            .band_count = 5,
            .band_colors = {
                {0x20, 0x10, 0x40, 0xFF},
                {0x80, 0x30, 0x50, 0xFF},
                {0xD0, 0x60, 0x30, 0xFF},
                {0xE0, 0x90, 0x40, 0xFF},
                {0xD0, 0x80, 0x40, 0xFF},
            },
        },
        .bg_color = {0xD0, 0x80, 0x40, 0xFF},
        .lighting = {
            .sun_intensity = 0.7f,
            .ambient = {0.15f, 0.10f, 0.10f},
            .sun_color = {1.00f, 0.55f, 0.25f},
        },
        .grade = GRADE_WARM,
    },
    [ATMOSPHERE_DUSK] = {
        .name = "Dusk",
        .fog = {
            .enabled = true,
            .color = {0x40, 0x30, 0x60, 0xFF},
            .near_distance = 200.0f,
            .far_distance  = 900.0f,
        },
        .sky = {
            .enabled = true,
            .band_count = 4,
            .band_colors = {
                {0x10, 0x08, 0x20, 0xFF},
                {0x30, 0x20, 0x50, 0xFF},
                {0x50, 0x30, 0x60, 0xFF},
                {0x40, 0x30, 0x60, 0xFF},
            },
        },
        .bg_color = {0x40, 0x30, 0x60, 0xFF},
        .lighting = {
            .sun_intensity = 0.3f,
            .ambient = {0.08f, 0.06f, 0.12f},
            .sun_color = {0.50f, 0.30f, 0.50f},
        },
        .grade = GRADE_DUSK,
    },
    [ATMOSPHERE_NIGHT] = {
        .name = "Night",
        .fog = {
            .enabled = true,
            .color = {0x08, 0x08, 0x18, 0xFF},
            .near_distance = 300.0f,
            .far_distance  = 1000.0f,
        },
        .sky = {
            .enabled = true,
            .band_count = 3,
            .band_colors = {
                {0x02, 0x02, 0x08, 0xFF},
                {0x05, 0x05, 0x12, 0xFF},
                {0x08, 0x08, 0x18, 0xFF},
            },
        },
        .bg_color = {0x08, 0x08, 0x18, 0xFF},
        .lighting = {
            .sun_intensity = 0.05f,
            .ambient = {0.03f, 0.03f, 0.06f},
            .sun_color = {0.20f, 0.20f, 0.40f},
        },
        .grade = GRADE_NIGHT,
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
    if (sky) g_sky = *sky;
}

const SkyConfig *atmosphere_get_sky(void) { return &g_sky; }

// ============================================================
// Presets
// ============================================================

const AtmospherePreset *atmosphere_get_preset(AtmospherePresetID id) {
    if (id < 0 || id >= ATMOSPHERE_PRESET_COUNT) return &presets[0];
    return &presets[id];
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

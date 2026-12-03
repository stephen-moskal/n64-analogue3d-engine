#include "atmosphere.h"
#include "postfx_grade.h"
#include <math.h>

// The atmosphere presets and what a preset does to a scene's light. No
// rendering here, so the host tests cover it (tests/host/test_atmosphere.c);
// atmosphere.c applies the fog, sky and grade. Kept apart from atmosphere.c
// on purpose: that file's float constants are pinned beside the render path
// (engine/hot_data.ld, D37), and a constant added there would move the
// pinned constants of every file after it.

// ============================================================
// Presets — bottom sky band = fog color = bg_color for seamless blending
// ============================================================

const AtmospherePreset atmosphere_presets[ATMOSPHERE_PRESET_COUNT] = {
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

const AtmospherePreset *atmosphere_get_preset(AtmospherePresetID id) {
    if (id < 0 || id >= ATMOSPHERE_PRESET_COUNT) return &atmosphere_presets[0];
    return &atmosphere_presets[id];
}

void atmosphere_preset_light(const AtmospherePreset *preset, LightConfig *light) {
    assertf(preset && light, "atmosphere_preset_light(%p, %p)", (const void *)preset, (void *)light);
    if (!preset || !light) return;
    const LightingHint *h = &preset->lighting;
    // A preset that gives no light at all (sun intensity, sun colour and
    // ambient all 0: a zeroed hint) keeps the scene's: applied, it would
    // light the scene black
    bool any = h->sun_intensity != 0.0f;
    for (int i = 0; i < 3; i++) any = any || h->sun_color[i] != 0.0f || h->ambient[i] != 0.0f;
    if (any) {
        light->sun_intensity = h->sun_intensity;
        for (int i = 0; i < 3; i++) {
            light->sun_color[i] = h->sun_color[i];
            light->ambient[i] = h->ambient[i];
        }
    }
    // The lighting code takes a unit vector (lighting_calculate() does not
    // normalise it); a preset may give any length
    const float d2 = h->direction[0] * h->direction[0] + h->direction[1] * h->direction[1] +
                     h->direction[2] * h->direction[2];
    if (d2 > 0.0f) {
        const float inv = 1.0f / sqrtf(d2);
        for (int i = 0; i < 3; i++) light->direction[i] = h->direction[i] * inv;
    }
}

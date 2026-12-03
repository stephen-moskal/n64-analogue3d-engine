#ifndef ATMOSPHERE_H
#define ATMOSPHERE_H

#include <libdragon.h>
#include <stdbool.h>
#include "camera.h"
#include "lighting.h"
#include "postfx_grade.h"     // GradeId: a preset's grade

// ============================================================
// Fog Configuration
// ============================================================

typedef struct {
    bool    enabled;
    color_t color;           // Fog color (also set as RDP fog register)
    float   near_distance;   // Camera-space depth where fog starts (0% fog)
    float   far_distance;    // Camera-space depth where fog is 100%
} FogConfig;

// ============================================================
// Sky Configuration
// ============================================================

#define SKY_MAX_BANDS  5

typedef struct {
    bool    enabled;
    int     band_count;                   // gradient stops, 1..SKY_MAX_BANDS (1: one colour; 0: no sky drawn)
    color_t band_colors[SKY_MAX_BANDS];   // Top-to-bottom gradient colors
} SkyConfig;

// A band count as the setters keep it: within 0..SKY_MAX_BANDS (sky_draw()
// reads band_colors[band_count - 1])
static inline int sky_band_count_clamped(int n) {
    return n < 0 ? 0 : (n > SKY_MAX_BANDS ? SKY_MAX_BANDS : n);
}

// ============================================================
// Atmosphere Presets
// ============================================================
// A preset is a time of day or a weather: fog, sky, background colour, the
// sun and ambient light, and a colour grade, matched to each other. The
// engine has seven (by id, or the table atmosphere_presets[]); a game defines
// its own as an AtmospherePreset with static storage and applies it the same
// way (docs/LIGHTING.md, "Presets").

#define ATMOSPHERE_PRESET_COUNT  7

typedef enum {
    ATMOSPHERE_CLEAR_DAY,
    ATMOSPHERE_OVERCAST,
    ATMOSPHERE_FOGGY,
    ATMOSPHERE_DENSE_FOG,
    ATMOSPHERE_SUNSET,
    ATMOSPHERE_DUSK,
    ATMOSPHERE_NIGHT,
} AtmospherePresetID;

// What a preset does to the scene's light (atmosphere_preset_light). Optional
// in two parts: sun_intensity, ambient and sun_color all 0 (a zeroed hint)
// leave the scene's sun and ambient alone, and so does a zero direction
typedef struct {
    float sun_intensity;    // [0.0, 1.0] — directional light brightness
    float ambient[3];       // RGB ambient light levels
    float sun_color[3];     // RGB sun color
    float direction[3];     // toward the sun, any length (normalised when applied); all 0: the scene keeps its own
} LightingHint;

// AtmospherePreset.grade: atmosphere_apply() leaves the colour grade as it is
// (a game that sets the grade itself, from an option say). Any negative value
// means the same; GRADE_OFF turns the grade off.
#define ATMOSPHERE_GRADE_KEEP  (-2)

typedef struct {
    const char *name;
    FogConfig   fog;
    SkyConfig   sky;
    color_t     bg_color;       // Background clear color
    LightingHint lighting;      // Suggested lighting for this atmosphere
    int         grade;          // GradeId (postfx_grade.h) atmosphere_apply() sets and a menu's Auto picks;
                                // ATMOSPHERE_GRADE_KEEP: none
} AtmospherePreset;

// The engine's presets, indexed by AtmospherePresetID
extern const AtmospherePreset atmosphere_presets[ATMOSPHERE_PRESET_COUNT];

// ============================================================
// Global State API
// ============================================================

void atmosphere_init(void);

// --- Fog ---
void atmosphere_set_fog_enabled(bool enabled);
bool atmosphere_get_fog_enabled(void);
void atmosphere_set_fog_color(color_t color);
void atmosphere_set_fog_near(float near_dist);
float atmosphere_get_fog_near(void);
void atmosphere_set_fog_far(float far_dist);
float atmosphere_get_fog_far(void);
const FogConfig *atmosphere_get_fog(void);

// --- Sky ---
void atmosphere_set_sky_enabled(bool enabled);
bool atmosphere_get_sky_enabled(void);
// Replaces the whole sky, `enabled` included. A band_count above
// SKY_MAX_BANDS is clamped to it (debug builds log it once).
void atmosphere_set_sky_config(const SkyConfig *sky);
const SkyConfig *atmosphere_get_sky(void);

// --- Presets ---

// A built-in preset (Clear Day for an id out of range)
const AtmospherePreset *atmosphere_get_preset(AtmospherePresetID id);

// The preset's fog and sky become current, and its colour grade unless the
// preset keeps it (grade < 0). All three are engine-wide state: they outlive
// the scene (docs/LIGHTING.md, "Where the state lives"). Works for the
// built-in presets and for a game's own.
void atmosphere_apply(const AtmospherePreset *preset);

// The preset's sun and ambient into a scene's lighting: sun_intensity,
// sun_color and ambient unless the hint gives none of them (all 0: the
// scene's light stays), and the sun's direction when the preset gives one.
// Point lights, specular and shadows stay as they are. Pure (host-tested).
void atmosphere_preset_light(const AtmospherePreset *preset, LightConfig *light);

// A built-in preset's fog and sky only (not its grade): what the engine did
// before atmosphere_apply(); the demo's Environ tab uses it with a grade
// option of its own
void atmosphere_apply_preset(AtmospherePresetID id);

// ============================================================
// Utility Functions (used by renderers)
// ============================================================

// Calculate fog factor for a given camera-space depth (clip.w).
// Returns 0.0 = no fog (fully visible), 1.0 = full fog (fully obscured).
float fog_calculate_factor(float camera_depth);

// Blend a color toward fog color by the fog factor for the given depth.
// Returns: lerp(original, fog_color, fog_factor)
color_t fog_blend_color(color_t original, float camera_depth);

// ============================================================
// Rendering
// ============================================================

// Draw sky gradient bands, and over them the panorama when one is loaded
// (skybox.h): below the panorama's band the gradient gives way to its last
// colour, the horizon's. scene_draw() calls it as the frame background when
// sky_covers_screen() (instead of the colour clear), with the frame's camera
// and lighting; scenes do not call it.
void sky_draw(const Camera *cam, const LightConfig *light);
// True when sky_draw() paints every pixel (the frame needs no colour clear)
bool sky_covers_screen(void);

#endif

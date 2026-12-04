// The engine state every scene starts from (Wave 5 WC7, audit finding F23;
// scene.h, docs/SCENE_SYSTEM.md "What a scene starts from"). Fog, sky, the
// colour grade, the panorama, the shading override, the action names and the
// floor's colours (WC8) are engine-wide: until Wave 5 each scene that changed
// one had to put it back in its cleanup, or the next scene drew with it.
// scene_init() now puts the set back before every on_init. No rendering code
// here: host-tested (tests/host/test_scene_reset.c, with stand-ins for the
// renderer's setters).

#include "scene.h"
#include "../render/atmosphere.h"
#include "../render/floor.h"
#include "../render/postfx_grade.h"
#include "../render/sky_band.h"
#include "../render/skybox.h"
#include "../render/mesh.h"
#include "../input/action.h"
#include "../input/input.h"

#define GAME_NAMES (ACTION_MAX - ACTION_GAME_FIRST)

static SceneEngineState defaults;
static bool defaults_set;

void scene_engine_state_capture(SceneEngineState *out) {
    out->fog = *atmosphere_get_fog();
    out->sky = *atmosphere_get_sky();
    sky_haze_get_range(&out->haze_clear_far, &out->haze_hidden_far);
    out->grade = grade_color();
    out->grade_deferred = grade_deferred();
    out->shading = mesh_get_shading_override();
    action_get_names(ACTION_GAME_FIRST, out->action_names, GAME_NAMES);
    floor_get_colors(&out->floor_light, &out->floor_dark);
}

void scene_engine_state_apply(const SceneEngineState *s, unsigned inherit) {
    if (!(inherit & SCENE_INHERIT_ATMOSPHERE)) {
        atmosphere_set_fog_enabled(s->fog.enabled);
        atmosphere_set_fog_color(s->fog.color);
        atmosphere_set_fog_near(s->fog.near_distance);
        atmosphere_set_fog_far(s->fog.far_distance);
        atmosphere_set_sky_config(&s->sky);
        sky_haze_set_range(s->haze_clear_far, s->haze_hidden_far);
    }
    if (!(inherit & SCENE_INHERIT_GRADE)) grade_set_color(s->grade);
    // Who draws the grade describes the scene's own drawing code (a deferring
    // scene calls postfx_draw_grade() itself), so it always returns to the
    // default: a scene that inherits the colour and has no such call still
    // shows it
    grade_set_deferred(s->grade_deferred);
    // Normally a no-op: the scene manager unloaded the image before the
    // frame-queue release (scene_release_engine_state()); this covers a
    // scene_init() called without the manager
    if (!(inherit & SCENE_INHERIT_PANORAMA)) skybox_unload();
    if (!(inherit & SCENE_INHERIT_SHADING)) mesh_set_shading_override(s->shading);
    if (!(inherit & SCENE_INHERIT_ACTION_NAMES)) action_set_names(ACTION_GAME_FIRST, s->action_names, GAME_NAMES);
    if (!(inherit & SCENE_INHERIT_RUMBLE)) input_rumble_stop_all();
    if (!(inherit & SCENE_INHERIT_FLOOR)) floor_set_colors(s->floor_light, s->floor_dark);
}

// The image the scene before loaded goes back to the heap once the RDP is
// past the frames that draw it (skybox_unload(), D43). Called by the scene
// manager after the old scene's on_cleanup and before the frame-queue
// release, whose wait runs that free: the memory is back before the next
// on_init on a switch to another scene
void scene_release_engine_state(unsigned next_inherit) {
    if (!(next_inherit & SCENE_INHERIT_PANORAMA)) skybox_unload();
}

void scene_capture_engine_defaults(void) {
    scene_engine_state_capture(&defaults);
    defaults_set = true;
}

void scene_reset_engine_state(unsigned inherit) {
    if (!defaults_set) {
        // The run's first scene: the state now is the game's defaults
        scene_capture_engine_defaults();
        return;
    }
    scene_engine_state_apply(&defaults, inherit);
}

// The Tiny3D example game (docs/RENDER_PATHS.md, "Switching Tiny3D on"):
// the engine without audio, a Start menu with four options (frame rate, the
// camera's view, the shadows' mode and style), and one scene that draws with both
// render paths (example_scene.c). Its game.mk switches Tiny3D
// on: `make GAME=examples/t3d` builds t3d-debug.z64.

#include <libdragon.h>
#include "engine/engine.h"
#include "engine/util.h"
#include "debug/engine_debug.h"
#include "debug/debug_menu.h"
#include "debug/testbed.h"
#include "ui/menu_driver.h"
#include "ui/settings.h"
#include "example.h"

static const char *const fps_names[]  = {"60", "30"};
static const int         fps_values[] = {0, 30};          // 0: the display's rate
static const char *const view_names[] = {"Overview", "Shadows", "Gate"};
static const int         view_values[] = {VIEW_OVERVIEW, VIEW_SHADOWS, VIEW_GATE};
static const char *const shadow_names[] = {"Blob", "Projected", "Off"};
static const int         shadow_values[] = {SHADOW_BLOB, SHADOW_PROJECTED, SHADOW_OFF};
static const char *const style_names[] = {"Hard", "Blended", "Once", "Soft", "Faded"};
static const int         style_values[] = {SHADOW_STYLE_HARD, SHADOW_STYLE_BLEND, SHADOW_STYLE_ONCE, SHADOW_STYLE_SOFT,
                                           SHADOW_STYLE_FADED};

enum { TAB_OPTIONS };
static const char *const tabs[] = {"Options"};

static const SettingDef options[OPT_COUNT] = {
    [OPT_FRAME_RATE] = { .tab = TAB_OPTIONS, .label = "Frame Rate",
                         .choices = fps_names, .count = ARRAY_LEN(fps_names), .default_choice = 0,
                         .type = SETTING_TYPE_INT, .values = fps_values, .value_count = ARRAY_LEN(fps_values) },
    // Where the camera looks: the whole scene, the shadows, the gate and its ball
    [OPT_VIEW]       = { .tab = TAB_OPTIONS, .label = "View",
                         .choices = view_names, .count = ARRAY_LEN(view_names), .default_choice = 0,
                         .type = SETTING_TYPE_INT, .values = view_values, .value_count = ARRAY_LEN(view_values) },
    // The scene's ShadowConfig.mode: what its shadow pass draws for each caster
    [OPT_SHADOWS]    = { .tab = TAB_OPTIONS, .label = "Shadows",
                         .choices = shadow_names, .count = ARRAY_LEN(shadow_names), .default_choice = 0,
                         .type = SETTING_TYPE_INT, .values = shadow_values, .value_count = ARRAY_LEN(shadow_values) },
    // How the shadow pass draws (example_world.c): the opaque grey, or blended
    // (render/shadow_ground.h, "Blended shadows")
    [OPT_SHADOW_STYLE] = { .tab = TAB_OPTIONS, .label = "Shadow Style",
                         .choices = style_names, .count = ARRAY_LEN(style_names), .default_choice = 0,
                         .type = SETTING_TYPE_INT, .values = style_values, .value_count = ARRAY_LEN(style_values) },
};
_Static_assert(ARRAY_LEN(view_names) == VIEW_COUNT, "one View choice per view");
_Static_assert(ARRAY_LEN(style_names) == SHADOW_STYLE_COUNT, "one Shadow Style choice per style");
static const SettingsTable settings = {
    .options = options, .count = OPT_COUNT, .tabs = tabs, .tab_count = ARRAY_LEN(tabs), .controls = NULL,
};

const EngineOptionIds example_engine_options = { ENGINE_OPTION_IDS_NONE, .frame_rate = OPT_FRAME_RATE };

static Menu         menu;
static SceneManager scenes;

static void app_frame(float dt) {
    example_check_frame(dt);                                  // debug builds: the example's log rows
}

int main(void) {
    engine_init_ex(&ENGINE_CONFIG(.title = "Tiny3D example", .audio = false));

    menu_init(&menu, "Tiny3D");
    settings_init(&menu, &settings);
#if ENGINE_DEBUG
    debug_menu_init(&menu, menu_add_tab(&menu, "Debug"));     // the RDP validator, Reset Soak ...
    testbed_init(&scenes, &menu);
#endif
    menu_driver_setup(&menu, NULL);

    scene_manager_init(&scenes);
    scene_manager_switch(&scenes, example_scene_get(), TRANSITION_CUT, 0);
    engine_run(&(EngineApp){ .scenes = &scenes, .menu = &menu, .on_frame = app_frame });
    return 0;
}

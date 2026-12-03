// The minimal example game (docs/GETTING_STARTED.md): the engine without
// audio, a Start menu with two options, and one scene (minimal_scene.c).
// Built with `make GAME=examples/minimal` into minimal-debug.z64.

#include <libdragon.h>
#include "engine/engine.h"
#include "engine/util.h"
#include "debug/engine_debug.h"
#include "debug/debug_menu.h"
#include "debug/testbed.h"
#include "ui/menu_driver.h"
#include "ui/settings.h"
#include "minimal.h"

// The Start menu's options: one tab, a row each, with its label, its
// choices, the default choice, and the value each choice stands for
static const char *const fps_names[]     = {"60", "30"};
static const int         fps_values[]    = {0, 30};       // 0: the display's rate
static const char *const rumble_names[]  = {"On", "Off"};
static const bool        rumble_values[] = {true, false};

enum { TAB_OPTIONS };                                       // the table's one tab
static const char *const tabs[] = {"Options"};

static const SettingDef options[OPT_COUNT] = {
    [OPT_FRAME_RATE] = { .tab = TAB_OPTIONS, .label = "Frame Rate",
                         .choices = fps_names, .count = ARRAY_LEN(fps_names), .default_choice = 0,
                         .type = SETTING_TYPE_INT, .values = fps_values, .value_count = ARRAY_LEN(fps_values) },
    [OPT_RUMBLE]     = { .tab = TAB_OPTIONS, .label = "Rumble",
                         .choices = rumble_names, .count = ARRAY_LEN(rumble_names), .default_choice = 0,
                         .type = SETTING_TYPE_BOOL, .values = rumble_values, .value_count = ARRAY_LEN(rumble_values) },
};
static const SettingsTable settings = {
    .options = options, .count = OPT_COUNT, .tabs = tabs, .tab_count = ARRAY_LEN(tabs), .controls = NULL,
};

// Both options are the engine's own: engine_options_apply() hands them to
// engine_set_fps_limit() and input_rumble_enable() when they change
const EngineOptionIds minimal_engine_options = {
    ENGINE_OPTION_IDS_NONE, .frame_rate = OPT_FRAME_RATE, .rumble = OPT_RUMBLE,
};

static Menu         menu;
static SceneManager scenes;

int main(void) {
    // Everything but audio: no mixer, no audio buffers, no mix in the frame
    engine_init_ex(&ENGINE_CONFIG(.title = "Minimal example", .audio = false));

    menu_init(&menu, "Minimal");
    settings_init(&menu, &settings);                          // the Options tab
#if ENGINE_DEBUG
    debug_menu_init(&menu, menu_add_tab(&menu, "Debug"));     // the engine's tools
    testbed_init(&scenes, &menu);                             // their Reset Soak and Menu Sweep
#endif
    menu_driver_setup(&menu, NULL);                           // no menu sounds

    scene_manager_init(&scenes);
    scene_manager_switch(&scenes, minimal_scene_get(), TRANSITION_CUT, 0);
    engine_run(&(EngineApp){ .scenes = &scenes, .menu = &menu });
    return 0;
}

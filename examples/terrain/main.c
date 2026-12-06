// The terrain example game (docs/TERRAIN.md): a height field made in Blender
// (assets/blender/hills.py, tools/blender_heightfield.py), drawn by the CPU
// path, a ball that rolls down its slope into a bowl, a walker that climbs
// what it may and slides along what it may not, a camera that keeps out of
// the hills. Built with `make GAME=examples/terrain` into terrain-debug.z64;
// `make GAME=examples/terrain TOUR=1` checks itself unattended (terrain_check.c).

#include <libdragon.h>
#include "engine/engine.h"
#include "engine/util.h"
#include "debug/engine_debug.h"
#include "debug/debug_menu.h"
#include "debug/testbed.h"
#include "ui/menu_driver.h"
#include "ui/settings.h"
#include "terrain.h"

static const char *const fps_names[]  = {"60", "30"};
static const int         fps_values[] = {0, 30};          // 0: the display's rate
static const char *const grid_names[]  = {"Off", "On"};
static const bool        grid_values[] = {false, true};

enum { TAB_OPTIONS };
static const char *const tabs[] = {"Options"};

static const SettingDef options[OPT_COUNT] = {
    [OPT_FRAME_RATE] = { .tab = TAB_OPTIONS, .label = "Frame Rate",
                         .choices = fps_names, .count = ARRAY_LEN(fps_names), .default_choice = 0,
                         .type = SETTING_TYPE_INT, .values = fps_values, .value_count = ARRAY_LEN(fps_values) },
    [OPT_GRID]       = { .tab = TAB_OPTIONS, .label = "Field Grid",
                         .choices = grid_names, .count = ARRAY_LEN(grid_names), .default_choice = 0,
                         .type = SETTING_TYPE_BOOL, .values = grid_values, .value_count = ARRAY_LEN(grid_values) },
};
static const SettingsTable settings = {
    .options = options, .count = OPT_COUNT, .tabs = tabs, .tab_count = ARRAY_LEN(tabs), .controls = NULL,
};

const EngineOptionIds terrain_engine_options = { ENGINE_OPTION_IDS_NONE, .frame_rate = OPT_FRAME_RATE };

static Menu         menu;
static SceneManager scenes;

static void app_frame(float dt) {
    terrain_check_frame(dt);                                  // debug builds: the example's log rows
}

int main(void) {
    engine_init_ex(&ENGINE_CONFIG(.title = "Terrain example", .audio = false));

    menu_init(&menu, "Terrain");
    settings_init(&menu, &settings);
#if ENGINE_DEBUG
    debug_menu_init(&menu, menu_add_tab(&menu, "Debug"));     // the RDP validator, Reset Soak ...
    testbed_init(&scenes, &menu);
#endif
    menu_driver_setup(&menu, NULL);

    scene_manager_init(&scenes);
    scene_manager_switch(&scenes, terrain_scene_get(), TRANSITION_CUT, 0);
    engine_run(&(EngineApp){ .scenes = &scenes, .menu = &menu, .on_frame = app_frame });
    return 0;
}

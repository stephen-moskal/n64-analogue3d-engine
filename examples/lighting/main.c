// The lighting example game (docs/LIGHTING.md, "Baking light" and "Light
// probes"): a courtyard whose light is baked in Blender, and two things that
// walk through it lit by the light probes baked with it, one drawn by Tiny3D,
// one by the CPU path (court_scene.c). Its game.mk switches Tiny3D on:
// `make GAME=examples/lighting` builds lighting-debug.z64.

#include <libdragon.h>
#include "engine/engine.h"
#include "engine/util.h"
#include "debug/engine_debug.h"
#include "debug/debug_menu.h"
#include "debug/testbed.h"
#include "ui/menu_driver.h"
#include "ui/settings.h"
#include "court.h"

static const char *const fps_names[]    = {"60", "30"};
static const int         fps_values[]   = {0, 30};      // 0: the display's rate
static const char *const probe_names[]  = {"On", "Off"};
static const bool        probe_values[] = {true, false};

enum { TAB_OPTIONS };
static const char *const tabs[] = {"Options"};

static const SettingDef options[OPT_COUNT] = {
    [OPT_FRAME_RATE] = { .tab = TAB_OPTIONS, .label = "Frame Rate",
                         .choices = fps_names, .count = ARRAY_LEN(fps_names), .default_choice = 0,
                         .type = SETTING_TYPE_INT, .values = fps_values, .value_count = ARRAY_LEN(fps_values) },
    [OPT_PROBES]     = { .tab = TAB_OPTIONS, .label = "Light Probes",
                         .choices = probe_names, .count = ARRAY_LEN(probe_names), .default_choice = 0,
                         .type = SETTING_TYPE_BOOL, .values = probe_values, .value_count = ARRAY_LEN(probe_values) },
};
static const SettingsTable settings = {
    .options = options, .count = OPT_COUNT, .tabs = tabs, .tab_count = ARRAY_LEN(tabs), .controls = NULL,
};

const EngineOptionIds court_engine_options = { ENGINE_OPTION_IDS_NONE, .frame_rate = OPT_FRAME_RATE };

static Menu         menu;
static SceneManager scenes;

static void app_frame(float dt) {
    court_check_frame(dt);                                    // debug builds: the example's log rows
}

int main(void) {
    engine_init_ex(&ENGINE_CONFIG(.title = "Lighting example", .audio = false));

    menu_init(&menu, "Lighting");
    settings_init(&menu, &settings);
#if ENGINE_DEBUG
    debug_menu_init(&menu, menu_add_tab(&menu, "Debug"));     // the RDP validator, Reset Soak ...
    testbed_init(&scenes, &menu);
#endif
    menu_driver_setup(&menu, NULL);

    scene_manager_init(&scenes);
    scene_manager_switch(&scenes, court_scene_get(), TRANSITION_CUT, 0);
    engine_run(&(EngineApp){ .scenes = &scenes, .menu = &menu, .on_frame = app_frame });
    return 0;
}

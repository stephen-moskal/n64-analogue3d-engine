// The valley (docs/SHOWCASE2.md, stage E1): the second showcase's shrine
// valley as a Tiny3D model, to walk through and to measure. The engine without
// audio, a Start menu with the scene's options and the engine's Debug tab, and
// one scene (valley_scene.c). `make GAME=examples/valley` builds
// valley-debug.z64; its game.mk switches Tiny3D on.

#include <libdragon.h>
#include "engine/engine.h"
#include "engine/util.h"
#include "render/atmosphere.h"
#include "debug/engine_debug.h"
#include "debug/debug_menu.h"
#include "debug/testbed.h"
#include "ui/menu_driver.h"
#include "ui/settings.h"
#include "valley.h"

static const char *const time_names[]  = {"Dusk", "Day", "Sunset", "Night"};
static const int         time_values[] = {ATMOSPHERE_DUSK, ATMOSPHERE_CLEAR_DAY, ATMOSPHERE_SUNSET, ATMOSPHERE_NIGHT};
static const char *const light_names[] = {"Baked dusk", "Time of day"};
static const bool        light_values[] = {false, true};
static const char *const off_on[]      = {"Off", "On"};
static const bool        off_on_values[] = {false, true};
static const char *const fps_names[]   = {"60", "30"};
static const int         fps_values[]  = {0, 30};         // 0: the display's rate

enum { TAB_VALLEY };
static const char *const tabs[] = {"Valley"};

#define SWITCH(text, initial) { .tab = TAB_VALLEY, .label = text, .choices = off_on, .count = ARRAY_LEN(off_on), \
    .default_choice = (initial), .type = SETTING_TYPE_BOOL, .values = off_on_values, .value_count = ARRAY_LEN(off_on_values) }

static const SettingDef options[OPT_COUNT] = {
    [OPT_TIME]       = { .tab = TAB_VALLEY, .label = "Time of Day",
                         .choices = time_names, .count = ARRAY_LEN(time_names), .default_choice = 0,
                         .type = SETTING_TYPE_INT, .values = time_values, .value_count = ARRAY_LEN(time_values) },
    [OPT_LIGHT]      = { .tab = TAB_VALLEY, .label = "Scenery Light",
                         .choices = light_names, .count = ARRAY_LEN(light_names), .default_choice = VALLEY_LIT,
                         .type = SETTING_TYPE_BOOL, .values = light_values, .value_count = ARRAY_LEN(light_values) },
    [OPT_AA]         = SWITCH("Anti-Aliasing", VALLEY_AA),
    [OPT_DITHER]     = SWITCH("Dithering", VALLEY_DITHER),
    [OPT_CULL]       = SWITCH("Culling", VALLEY_CULL),
    [OPT_LOD]        = SWITCH("Detail Levels", VALLEY_LOD),
    [OPT_DEBUG_TEXT] = SWITCH("Debug Text", 1),
    [OPT_FRAME_RATE] = { .tab = TAB_VALLEY, .label = "Frame Rate",
                         .choices = fps_names, .count = ARRAY_LEN(fps_names), .default_choice = 0,
                         .type = SETTING_TYPE_INT, .values = fps_values, .value_count = ARRAY_LEN(fps_values) },
};
static const SettingsTable settings = {
    .options = options, .count = OPT_COUNT, .tabs = tabs, .tab_count = ARRAY_LEN(tabs), .controls = NULL,
};

const EngineOptionIds valley_engine_options = { ENGINE_OPTION_IDS_NONE, .frame_rate = OPT_FRAME_RATE };

static Menu         menu;
static SceneManager scenes;

int main(void) {
    engine_init_ex(&ENGINE_CONFIG(.title = "Valley", .audio = false));

    menu_init(&menu, "Valley");
    settings_init(&menu, &settings);
#if ENGINE_DEBUG
    debug_menu_init(&menu, menu_add_tab(&menu, "Debug"));     // overlay pages, the RDP validator, Reset Soak ...
    testbed_init(&scenes, &menu);
#endif
    menu_driver_setup(&menu, NULL);

    scene_manager_init(&scenes);
    scene_manager_switch(&scenes, valley_scene_get(), TRANSITION_CUT, 0);
    engine_run(&(EngineApp){ .scenes = &scenes, .menu = &menu });
    return 0;
}

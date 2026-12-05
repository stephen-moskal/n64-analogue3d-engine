#include "game_menu.h"
#include "game_settings.h"
#include "benchmark_scene.h"
#include "../ui/menu_driver.h"
#include "../engine/engine_options.h"
#include "../audio/audio.h"
#include "game_sounds.h"
#include "../engine/util.h"

// The demo's Start menu (game_menu.h): what the engine's menu parts are given
// to show this game's options, scenes, Debug items and sounds.

DebugGameItem game_menu_bench  = -1;
DebugGameItem game_menu_dialog = -1;

static const char *const scene_names[] = {                                               // GameScene
    "Showcase", "Benchmark", "Viewer", "Legacy",
#if ENGINE_T3D
    "Valley",
#endif
};
_Static_assert(ARRAY_LEN(scene_names) == GAME_SCENE_COUNT, "scene_names must match GameScene");

#define BENCH_LABEL(id, name, label, ops, desc) label,
static const char *const bench_options[] = { BENCH_KINDS_MENU(BENCH_LABEL) };   // benchmark_scene.h: the menu's kinds
#undef BENCH_LABEL
_Static_assert(ARRAY_LEN(bench_options) == BENCH_KIND_MENU_COUNT, "bench_options must match the menu's BenchKinds");
_Static_assert(BENCH_KIND_MENU_COUNT <= MENU_MAX_OPTIONS,
               "the Bench item cannot show more kinds (menu_add_item cuts extra options): make a kind boot-only, BENCH_KINDS_BOOT");

static const char *const talk_options[] = {"---", "Talk!"};

// The menu's sounds: one per event, none for a changed value
static void menu_sound(MenuEvent event) {
    switch (event) {
    case MENU_EVENT_OPEN:    snd_play(SFX_MENU_OPEN);   break;
    case MENU_EVENT_MOVE:    snd_play(SFX_MENU_NAV);    break;
    case MENU_EVENT_CLOSE:   snd_play(SFX_MENU_CLOSE);  break;
    case MENU_EVENT_CONFIRM:
    case MENU_EVENT_CANCEL:  snd_play(SFX_MENU_SELECT); break;
    case MENU_EVENT_CHANGE:  break;
    }
}

void game_menu_init(Menu *menu) {
    menu_init(menu, "Start Menu");
    settings_init(menu, &game_settings_table);                  // tabs 0-4

    // Tab 5: the engine's Debug tab (src/debug/debug_menu.h), with the demo's
    // scenes, then its two items right after the Scene item
    debug_menu_init(menu, menu_add_tab(menu, "Debug"));
    debug_menu_set_scenes(scene_names, GAME_SCENE_COUNT, GAME_SCENE_SHOWCASE);
    game_menu_bench = debug_menu_add_game_item("Bench", bench_options, ARRAY_LEN(bench_options), 0);
    game_menu_dialog = debug_menu_add_game_item("Dialog", talk_options, ARRAY_LEN(talk_options), 0);
    debug_menu_game_item_set_disabled(game_menu_dialog, true);

    menu_driver_setup(menu, menu_sound);
}

// The system options: the engine's through its helper, the UI style here
// (the menu restyles live, even while it is open)
static const EngineOptionIds system_options = {
    .frame_rate = SETTING_FRAME_RATE, .latency = SETTING_LATENCY, .rumble = SETTING_RUMBLE,
    .vi_filter = SETTING_VI_FILTER, .gamma = SETTING_GAMMA,
    .sound = SETTING_SOUND, .sfx_volume = SETTING_SFX_VOLUME, .music_volume = SETTING_MUSIC_VOLUME,
};

void game_menu_apply_system(void) {
    engine_options_apply(&system_options);
    if (settings_take(SETTING_UI_STYLE))
        menu_driver_set_style(ui_styles[settings_int(SETTING_UI_STYLE)]);
}

#ifndef GAME_MENU_H
#define GAME_MENU_H

/*
 * The demo's Start menu: main.c's `start_menu`, one for the whole game. At
 * boot game_menu_init() builds it from the engine's parts: the demo's options
 * (game_settings.c, through ui/settings.h), the engine's Debug tab with the
 * demo's scenes and its two Debug items (debug/debug_menu.h), and the menu
 * driver every scene shares, with the demo's sounds (ui/menu_driver.h).
 *
 * A scene that offers the menu makes the driver's four calls and applies the
 * system options (docs/EXTENDING.md, "Add a scene"):
 *
 *   on_init       menu_driver_begin(scope, count);
 *   on_update     open = menu_driver_update(MY_MENU_ACTION, may_open);
 *                 game_menu_apply_system();
 *   on_post_draw  menu_driver_draw();            last: the menu covers the HUD
 *   on_cleanup    menu_driver_end();
 *
 * Elsewhere a scene asks menu_driver_is_open(); no scene needs the Menu.
 *
 * A game of its own writes its own version of this file and of
 * game_settings.c; the engine needs neither (docs/MENU_SYSTEM.md).
 */

#include "../ui/menu.h"
#include "../debug/debug_menu.h"

// The scenes of Debug > Scene, in its order. Legacy is the original demo
// (demo_scene.c). The Valley is drawn with Tiny3D: the item offers it in
// builds that have Tiny3D (the demo's default; not make T3D=0), and only there
typedef enum {
    GAME_SCENE_SHOWCASE,
    GAME_SCENE_BENCHMARK,
    GAME_SCENE_VIEWER,
    GAME_SCENE_LEGACY,
#if ENGINE_T3D
    GAME_SCENE_VALLEY,
#endif
    GAME_SCENE_COUNT
} GameScene;

// The scene the game boots into, comes back to after a benchmark and the
// Scene item starts on: the valley with Tiny3D, else the Showcase. main.c's
// home_scene_get() returns its Scene: change the two together
#if ENGINE_T3D
#define GAME_SCENE_HOME GAME_SCENE_VALLEY
#else
#define GAME_SCENE_HOME GAME_SCENE_SHOWCASE
#endif

// The demo's own Debug items. Bench: which benchmark kind Scene = Benchmark
// runs (BenchKind; main.c reads it with the scene request). Dialog ("---" /
// "Talk!"): the Legacy scene's conversation, greyed out unless that scene
// runs (it enables it in its init: a request nobody consumes would wait for
// the next scene that does)
extern DebugGameItem game_menu_bench;
extern DebugGameItem game_menu_dialog;

// Builds `menu` (main.c's start_menu): tabs 0-4 the demo's options, tab 5
// Debug; hands it to the menu driver. Once, after engine_init().
void game_menu_init(Menu *menu);

// The options no scene owns (GAME_MENU_SYSTEM_OPTIONS, game_settings.h): the
// frame rate limit, the latency mode, rumble, the Sound tab and the display's
// VI filter and gamma (engine_options_apply(), engine/engine_options.h), and
// the UI style (menu_driver_set_style()). Applied when they change; every
// scene that offers the menu calls it in its update.
void game_menu_apply_system(void);

#endif

// The demo game: the Start menu, the scenes and the switches between them.
// The engine core (src/engine/engine.c) brings the hardware up and runs the
// frame loop. The game boots into the Showcase and comes back to it when a
// benchmark ends; the other scenes (the mesh viewer, the original demo as
// the Legacy scene) are chosen with Debug > Scene.

#include <libdragon.h>
#include <stdio.h>

#include "engine/engine.h"
#include "engine/frame_queue.h"
#include "input/action.h"
#include "ui/menu.h"
#include "ui/settings.h"
#include "scene/scene.h"
#include "scenes/demo_scene.h"
#include "scenes/demo_controls.h"
#include "scenes/demo_tour.h"
#include "scenes/benchmark_scene.h"
#include "scenes/viewer_scene.h"
#include "scenes/showcase_scene.h"
#include "scenes/game_sounds.h"
#include "debug/debug_menu.h"
#include "debug/testbed.h"
#include "engine/util.h"

// Global menu (accessible by scenes via extern): the game's options
// (ui/settings.c) and the Debug tab
Menu start_menu;

static SceneManager scene_mgr;

#if defined(ENGINE_BOOT_BENCHMARK) && ENGINE_BOOT_BENCHMARK
// Unattended benchmark run: make BENCH=1 [BENCH_KIND="<kind> ..."] ->
// engine-debug-bench.z64 (the debug build: release compiles debugf out and
// prints no CSV). The kinds run one after another after one reset, each with
// its own BENCH_META ... BENCH,END block; a BENCH_PLAYLIST,END row (kinds
// started, kinds planned, their names) ends the run, then the Showcase comes
// back. Fewer started than planned: the run was aborted (Start) or the Debug
// tab took over; an aborted kind's own BENCH,ABORTED row follows the fade.
#ifndef ENGINE_BOOT_BENCHMARK_KINDS
#define ENGINE_BOOT_BENCHMARK_KINDS BENCH_ALL
#endif
static const BenchKind boot_kinds[] = { ENGINE_BOOT_BENCHMARK_KINDS };
static int boot_kind = -1;                // index of the kind running; -1: no playlist

static void boot_playlist_end(void) {
    char names[160] = "";
    for (int i = 0, len = 0; i <= boot_kind && len < (int)sizeof(names); i++)
        len += snprintf(names + len, sizeof(names) - len, "%s%s", i ? " " : "",
                        benchmark_kind_name(boot_kinds[i]));
    debugf("BENCH_PLAYLIST,END,%d,%d,%s\n", boot_kind + 1, (int)ARRAY_LEN(boot_kinds), names);
    (void)names;                          // debugf is compiled out in release
    boot_kind = -1;
}

// The boot playlist after one of its kinds: the next kind, straight away
// (TRANSITION_CUT, as the first one started), unless that was the last or
// it was aborted. True when the next kind started.
static bool boot_playlist_next(void) {
    if (boot_kind < 0) return false;
    if (benchmark_scene_aborted() || boot_kind + 1 >= (int)ARRAY_LEN(boot_kinds)) {
        boot_playlist_end();
        return false;
    }
    benchmark_scene_configure(boot_kinds[++boot_kind]);
    // The last kind's frame-queue memory goes back between kinds: a switch
    // between different scenes releases the queues itself, this one is the
    // benchmark to itself. The textures its cleanup frees need no wait: they
    // go back to the heap a frame or two later, once the RDP is past the
    // frames that use them (texture.h, D43)
    engine_frame_queue_release();
    scene_manager_switch(&scene_mgr, benchmark_scene_get(), TRANSITION_CUT, 0);
    return true;
}
#endif

// The scene the game boots into and comes back to
static void go_home(void) {
    debug_menu_set_active_scene(DBG_SCENE_SHOWCASE);
    scene_manager_switch(&scene_mgr, showcase_scene_get(), TRANSITION_FADE_BLACK, 3.0f);
}

// Game logic that runs once per frame after the scene update: scene switches
// requested from the Debug tab (every scene with the Start menu is left that
// way), and back to the Showcase when a benchmark ends
static void app_frame(float dt) {
    (void)dt;
#if defined(ENGINE_TOUR) && ENGINE_TOUR
    demo_tour_frame();                    // make TOUR=1: the scripted screenshot tour
#endif
    DebugScene req_scene;
    int req_bench;
    if (debug_consume_scene_request(&req_scene, &req_bench)) {
#if defined(ENGINE_BOOT_BENCHMARK) && ENGINE_BOOT_BENCHMARK
        if (boot_kind >= 0) boot_playlist_end();     // the Debug tab took over
#endif
        Scene *next = showcase_scene_get();
        if (req_scene == DBG_SCENE_BENCHMARK) {
            benchmark_scene_configure((BenchKind)req_bench);
            next = benchmark_scene_get();
        } else if (req_scene == DBG_SCENE_VIEWER) {
            next = viewer_scene_get();
        } else if (req_scene == DBG_SCENE_LEGACY) {
            next = demo_scene_get();
        }
        scene_manager_switch(&scene_mgr, next, TRANSITION_FADE_BLACK, 3.0f);
    }
    if (scene_manager_current(&scene_mgr) == benchmark_scene_get() &&
        benchmark_scene_finished() && !scene_manager_is_transitioning(&scene_mgr)) {
#if defined(ENGINE_BOOT_BENCHMARK) && ENGINE_BOOT_BENCHMARK
        if (boot_playlist_next()) return;
#endif
        go_home();
    }
}

int main(void) {
    snd_set_bank(game_sounds, SOUND_COUNT);     // the game's sounds: engine_init() opens them
    engine_init();

    // The Legacy scene's action names (the Input overlay page shows them;
    // the other scenes register their own while they run)
    action_set_names(ACTION_GAME_FIRST, demo_action_names, DEMO_ACTION_COUNT);

    // The Start menu (a global overlay, kept across scenes): the game's
    // options, tabs 0-4 (ui/settings.c), then the Debug tab
    menu_init(&start_menu, "Start Menu");
    settings_init(&start_menu);

    // Tab 5: Debug (Phase 1 tooling toggles: see src/debug/debug_menu.h)
    int tab_d = menu_add_tab(&start_menu, "Debug");
    debug_menu_init(&start_menu, tab_d);

    // Scene manager and the first scene
    scene_manager_init(&scene_mgr);
    testbed_init(&scene_mgr, &start_menu);
#if defined(ENGINE_BOOT_BENCHMARK) && ENGINE_BOOT_BENCHMARK
    // The boot playlist's first kind (its D32 settle covers the whole run:
    // the next kinds start well after it)
    boot_kind = 0;
    benchmark_scene_configure(boot_kinds[0]);
#if defined(ENGINE_BOOT_VALIDATOR) && ENGINE_BOOT_VALIDATOR
    // make BENCH=1 BENCH_VALIDATOR=1: Debug > RDP Check on; the Debug tab starts
    // the validator at the first frame boundary, as when toggled by hand
    menu_set_value(&start_menu, tab_d, DBG_ITEM_RDP_CHECK, 1);
#endif
    debug_menu_set_active_scene(DBG_SCENE_BENCHMARK);
    scene_manager_switch(&scene_mgr, benchmark_scene_get(), TRANSITION_CUT, 0);
#elif defined(ENGINE_TOUR) && ENGINE_TOUR
    // make TOUR=1: the scripted tour starts in the Legacy scene, whose
    // options and menu its first stops show (scenes/demo_tour.c)
    debug_menu_set_active_scene(DBG_SCENE_LEGACY);
    scene_manager_switch(&scene_mgr, demo_scene_get(), TRANSITION_CUT, 0);
#else
#if defined(ENGINE_SHOWCASE) && ENGINE_SHOWCASE
    // make SHOWCASE=1: the Showcase's tour runs once after the boot settle,
    // measuring and picturing each view (docs/SHOWCASE.md)
    showcase_scene_boot_tour();
#endif
    // The game boots into the Showcase (the Scene item's first choice)
    scene_manager_switch(&scene_mgr, showcase_scene_get(), TRANSITION_CUT, 0);
#endif
#if defined(ENGINE_TOUR) && ENGINE_TOUR
    demo_tour_init(&scene_mgr, &start_menu, tab_d);
#endif

    engine_run(&(EngineApp){ .scenes = &scene_mgr, .menu = &start_menu, .on_frame = app_frame });
    return 0;
}

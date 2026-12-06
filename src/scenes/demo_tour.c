#include "demo_tour.h"
#include <libdragon.h>
#include "game_settings.h"
#include "game_menu.h"
#include "../debug/debug_menu.h"
#include "../debug/engine_debug.h"
#include "../debug/remote.h"
#include "../debug/testbed.h"
#include "benchmark_scene.h"
#include "viewer_scene.h"

#if defined(ENGINE_TOUR) && ENGINE_TOUR          // make TOUR=1 only

static SceneManager *mgr;
static Menu         *menu;
static int           step = -1;
static uint64_t      step_start;          // get_ticks(): 64 bits, no wrap

// The demo's camera (orbital): angle around the target, height, distance
static void camera_at(float azimuth, float elevation, float distance) {
    Scene *s = scene_manager_current(mgr);
    if (!s) return;
    s->camera.azimuth = azimuth;
    s->camera.elevation = elevation;
    s->camera.distance = distance;
    s->camera.dirty = true;
}

// Atmosphere choices: Custom, Clear Day, Overcast, Foggy, Dense Fog, Sunset, Dusk, Night
enum { ATM_CUSTOM, ATM_CLEAR_DAY, ATM_OVERCAST, ATM_FOGGY, ATM_DENSE_FOG, ATM_SUNSET, ATM_DUSK, ATM_NIGHT };

static void hero(void) {
    settings_set_choice(SETTING_ATMOSPHERE, ATM_CLEAR_DAY);
    settings_set_choice(SETTING_SHADOWS, 2);                  // Projected
    camera_at(0.0f, 0.32f, 850.0f);
}

static void menu_settings(void) {
    menu_open(menu);                                         // Settings tab
    for (int i = 0; i < SETTING_LATENCY - SETTING_BG_COLOR; i++)
        menu_move_cursor(menu, 1);                           // on Latency (scrolled)
    camera_at(0.35f, 0.30f, 700.0f);
}

static void menu_lighting_classic(void) {
    settings_set_choice(SETTING_UI_STYLE, 1);                 // Classic
    menu->active_tab = settings_menu_tab(SETTINGS_TAB_LIGHTING);
}

static void sunset(void) {
    menu_close(menu, true);
    settings_set_choice(SETTING_UI_STYLE, 0);                 // Debug
    settings_set_choice(SETTING_ATMOSPHERE, ATM_SUNSET);
    camera_at(0.75f, 0.22f, 800.0f);
}

static void night(void) {
    settings_set_choice(SETTING_ATMOSPHERE, ATM_NIGHT);
    settings_set_choice(SETTING_POINT_LIGHTS, 1);             // On: torches on the pillars
    settings_set_choice(SETTING_POINT_INTENSITY, 6);          // 8.0
    settings_set_choice(SETTING_POINT_RADIUS, 4);             // 600
    camera_at(0.12f, 0.26f, 640.0f);
}

static void profiler_page(void) {
    settings_set_choice(SETTING_ATMOSPHERE, ATM_CLEAR_DAY);
    settings_set_choice(SETTING_POINT_LIGHTS, 0);
    settings_set_choice(SETTING_DEBUG_TEXT, 1);               // HUD off: the page is tall
    camera_at(0.0f, 0.32f, 850.0f);
    debug_menu_set_item(DBG_ITEM_OVERLAY, OVERLAY_PROFILER);
}

static void frame_page(void) {
    settings_set_choice(SETTING_DEBUG_TEXT, 0);               // HUD on
    debug_menu_set_item(DBG_ITEM_OVERLAY, OVERLAY_FRAMETIME);
}

static void input_page(void) {
    debug_menu_set_item(DBG_ITEM_OVERLAY, OVERLAY_INPUT);
}

static void dialog(void) {
    debug_menu_set_item(DBG_ITEM_OVERLAY, OVERLAY_OFF);
    settings_set_choice(SETTING_ATMOSPHERE, ATM_OVERCAST);
    camera_at(0.2f, 0.25f, 600.0f);
    debug_menu_game_item_set_value(game_menu_dialog, 1);      // the demo opens "intro"
}

// Dialog Soak (D48): the dialog closed and opened again every
// DIALOG_SOAK_PERIOD frames, the text box reset in between, so every open is
// like a scene's first: its body layer is only cleared before its detach. In
// a build without the wait after that detach's SYNC_FULL (engine_rdp_settle;
// `make TOUR=1 RDP_SETTLE=0`) the RDP stops within the first opens; with it
// the stop ends with DIALOG_SOAK,END
#define DIALOG_SOAK_PERIOD 12
static int soak_frame, soak_opens;
static void dialog_soak(void) {
    soak_frame = 0;
    soak_opens = 0;
    demo_dialog_soak_close();                                 // the dialog stop's
}
static void dialog_soak_frame(void) {
    int phase = soak_frame++ % DIALOG_SOAK_PERIOD;
    if (phase == 0) {
        debug_menu_game_item_set_value(game_menu_dialog, 1);
        soak_opens++;
    } else if (phase == DIALOG_SOAK_PERIOD / 2) {
        demo_dialog_soak_close();
    }
}

static void benchmark(void) {
    debug_menu_game_item_set_value(game_menu_bench, BENCH_OBJECTS);   // 8 .. 64 pillars, 5 s each
    debug_menu_set_item(DBG_ITEM_SCENE, GAME_SCENE_BENCHMARK);
}

// The Showcase, where a build without Tiny3D boots (the tour starts in the
// Legacy scene): the Debug tab's request cuts the benchmark short
static void showcase(void) {
    debug_menu_set_item(DBG_ITEM_SCENE, GAME_SCENE_SHOWCASE);
}

// Its Start menu on the Debug tab: Scene and Bench, and Dialog greyed out
static void showcase_menu(void) {
    menu_open(menu);
    menu->active_tab = debug_menu_tab();
}

// Ten resets of the Showcase with the menu closed: SOAK rows (heap)
static void showcase_soak(void) {
    menu_close(menu, false);
    debug_menu_set_item(DBG_ITEM_RESET_SOAK, 1);
}

// Back to the Legacy scene, which offers every option, for the sweep
static void legacy_again(void) {
    debug_menu_set_item(DBG_ITEM_SCENE, GAME_SCENE_LEGACY);
}

// Menu Sweep: every option of every tab applied once (SWEEP rows). The step
// lasts until the sweep is through (demo_tour_frame waits for the test bed)
static void menu_sweep(void) {
    debug_menu_set_item(DBG_ITEM_MENU_SWEEP, 1);
}

// The mesh viewer on two meshes made in Blender: the arch (flat planes, the
// largest geometry block) and the relic (textured faces in a smooth frame)
static void viewer_arch(void) {
    debug_menu_set_item(DBG_ITEM_SCENE, GAME_SCENE_VIEWER);
    viewer_scene_request("arch");
}

static void viewer_relic(void) {
    viewer_scene_request("relic_cube");
}

// The Showcase again: where a build without Tiny3D boots, and its tour ends
static void showcase_end(void) {
    debug_menu_set_item(DBG_ITEM_SCENE, GAME_SCENE_SHOWCASE);
}

#if ENGINE_T3D
// A build with Tiny3D boots into the valley, and its tour ends there: the
// scene from its start (the walk's first view at the valley's mouth), then
// ten resets of it (SOAK rows: the model, its scenery, the height field and
// the module's ring loaded and freed each time)
static void valley(void) {
    debug_menu_set_item(DBG_ITEM_SCENE, GAME_SCENE_VALLEY);
}

static void valley_soak(void) {
    debug_menu_set_item(DBG_ITEM_RESET_SOAK, 1);
}
#endif

static void done(void) { }

static const struct {
    const char *name;
    float       seconds;
    void      (*enter)(void);
} steps[] = {
    {"hero",           6.0f, hero},
    {"menu_settings",  5.0f, menu_settings},
    {"menu_classic",   5.0f, menu_lighting_classic},
    {"sunset",         5.0f, sunset},
    {"night",          5.0f, night},
    {"profiler",       5.0f, profiler_page},
    {"frame",          5.0f, frame_page},
    {"input",          5.0f, input_page},
    {"dialog",         7.0f, dialog},
    {"dialog_soak",   12.0f, dialog_soak},   // 60 opens, each like a scene's first (D48)
    {"benchmark",     29.0f, benchmark},     // the 64-pillar step runs 26-31 s in: the stop's picture shows it
    {"showcase",       8.0f, showcase},      // the fade, then the courtyard
    {"showcase_menu",  5.0f, showcase_menu},
    {"showcase_soak", 20.0f, showcase_soak},
    {"legacy_again",   5.0f, legacy_again},
    {"menu_sweep",    10.0f, menu_sweep},    // about 50 s: it ends with the sweep
    {"viewer_arch",    6.0f, viewer_arch},
    {"viewer_relic",   5.0f, viewer_relic},
    {"showcase_end",   6.0f, showcase_end},
#if ENGINE_T3D
    {"valley",         8.0f, valley},        // the fade, then the valley's mouth
    {"valley_soak",   20.0f, valley_soak},   // about 20 s: it ends with the soak
#endif
    {"end",            1.0f, done},
};

void demo_tour_init(SceneManager *scenes, Menu *m) {
    mgr = scenes;
    menu = m;
    step = -1;
}

void demo_tour_frame(void) {
    if (!mgr || step >= (int)(sizeof(steps) / sizeof(steps[0]))) return;
    if (step >= 0 && steps[step].enter == dialog_soak) dialog_soak_frame();
    // In whole milliseconds, then 64-bit ticks: a 32-bit tick count (and the
    // float product) overflowed past 45.8 s
    uint64_t now = get_ticks();
    uint64_t step_ticks = (uint64_t)(steps[step < 0 ? 0 : step].seconds * 1000.0f) * (TICKS_PER_SECOND / 1000);
    if (step >= 0 && now - step_start < step_ticks)
        return;
    // A stop that started a test (Reset Soak, Menu Sweep) lasts at least its
    // seconds and until the test is through
    if (step >= 0 && testbed_busy())
        return;
    // On the console the stop that just ended goes to the PC as a picture
    // (in ares tools/ares_run.ps1 takes them by time)
    if (step >= 0 && steps[step].enter == dialog_soak)
        debugf("DIALOG_SOAK,END,opens=%d\n", soak_opens);
    if (step >= 0) remote_screenshot(steps[step].name);
    // ... and the heap in use as the stop ends, before the next one changes it
    // (the phase exits read the scenes' heap from these rows)
    if (step >= 0) {
        heap_stats_t hs;
        sys_get_heap_stats(&hs);
        debugf("TOUR_HEAP,%d,%s,%d\n", step, steps[step].name, hs.used);
    }
    if (++step >= (int)(sizeof(steps) / sizeof(steps[0]))) return;
    step_start = now;
    steps[step].enter();
    debugf("TOUR,%d,%s,%.1f\n", step, steps[step].name, (float)get_ticks() / TICKS_PER_SECOND);
}

#endif

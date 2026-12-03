#include "game_menu.h"
#include "../ui/menu.h"
#include "../ui/menu_view.h"
#include "../input/input.h"
#include "../engine/engine.h"
#include "../audio/audio.h"
#include "../audio/sound_bank.h"
#include "../debug/profiler.h"

extern Menu start_menu;                 // main.c

// The menu's view: its style and text slots are kept for the whole session,
// its text cache (a ~98 KB surface) only while the menu is open. The first
// draw after the menu opens creates the cache and renders the tab's text; the
// first draw after it closes, or the scene's cleanup, releases it
// (ROADMAP_v2 §6.3)
static MenuView view;
static bool     view_ready;             // menu_view_init done
static bool     view_drawn;             // drawn since its cache was last released
static int      driver = -1;            // who drives the open menu (the UI context is on their stack)
static const UiStyle *style = &ui_style_debug;

static void view_release(void) {
    if (!view_drawn) return;
    menu_view_free(&view);              // freed once the RDP is past this frame
    view_drawn = false;
}

void game_menu_begin(const SettingId *scope, int count) {
    driver = -1;
    settings_set_scope(scope, count);
    settings_invalidate();
}

bool game_menu_update(ActionId open_action, bool may_open) {
    int opener;
    if (start_menu.is_open) {
        UiInput ui = action_ui(driver);
        int old_tab = start_menu.active_tab;
        int old_cursor = start_menu.tabs[old_tab].cursor;
        if (ui.start) {
            menu_close(&start_menu, true);
            snd_play(SFX_MENU_CLOSE);
        } else {
            menu_update(&start_menu, &ui);
            if (!start_menu.is_open)
                snd_play(SFX_MENU_SELECT);
            else if (start_menu.active_tab != old_tab ||
                     start_menu.tabs[start_menu.active_tab].cursor != old_cursor)
                snd_play(SFX_MENU_NAV);
        }
        if (!start_menu.is_open) {
            action_pop_context(driver, &action_ctx_ui);
            driver = -1;
        }
    } else if (may_open && action_any_pressed(open_action, &opener)) {
        menu_open(&start_menu);
        driver = opener;
        action_push_context(opener, &action_ctx_ui);
        snd_play(SFX_MENU_OPEN);
    }
    return start_menu.is_open;
}

void game_menu_apply_system(void) {
    if (settings_take(SETTING_FRAME_RATE))
        engine_set_fps_limit(settings_int(SETTING_FRAME_RATE));
    // Latency: Classic uses the newest completed controller read and renders
    // ahead (the engine before S9); Low waits for the vblank's read while the
    // frame has room (INPUT_SYNC_AUTO); Lowest always waits and also starts
    // each frame only once the last one is on screen
    if (settings_take(SETTING_LATENCY)) {
        LatencyChoice l = (LatencyChoice)settings_int(SETTING_LATENCY);
        input_set_sync(l == LATENCY_CLASSIC ? INPUT_SYNC_LATEST :
                       l == LATENCY_LOW ? INPUT_SYNC_AUTO : INPUT_SYNC_FRESH);
        engine_set_pacing(l == LATENCY_LOWEST ? ENGINE_PACING_LOW_LATENCY : ENGINE_PACING_THROUGHPUT);
    }
    if (settings_take(SETTING_RUMBLE))
        input_rumble_enable(settings_bool(SETTING_RUMBLE));
    // The VI's filter and gamma: the engine hands a change to libdragon at
    // the next frame boundary, and the VI shows it a few frames later
    // (docs/DISPLAY.md). Live while the menu is open, like every option here
    if (settings_take_range(SETTING_VI_FILTER, SETTING_GAMMA)) {
        engine_set_vi_filter((DisplayFilter)settings_int(SETTING_VI_FILTER));
        engine_set_gamma((DisplayGamma)settings_int(SETTING_GAMMA));
    }
    // Sound tab -> sound module volumes. Master Off fades everything out, and
    // silent music stops decoding (docs/AUDIO.md)
    if (settings_take_range(SETTING_SOUND, SETTING_MUSIC_VOLUME)) {
        snd_set_volume(SND_VOL_MASTER, settings_bool(SETTING_SOUND) ? 1.0f : 0.0f, 0.25f);
        snd_set_volume(SND_VOL_SFX, settings_float(SETTING_SFX_VOLUME), 0.0f);
        snd_set_volume(SND_VOL_MUSIC, settings_float(SETTING_MUSIC_VOLUME), 0.0f);
    }
    // UI style: the menu restyles live, even while it is open
    if (settings_take(SETTING_UI_STYLE)) {
        style = ui_styles[settings_int(SETTING_UI_STYLE)];
        if (view_ready) menu_view_set_style(&view, style);
    }
}

const UiStyle *game_menu_style(void) { return style; }

void game_menu_draw(void) {
    // Checked here rather than where the menu closes, so every way of closing
    // it (the player, a scripted tour) releases the cache
    if (!start_menu.is_open) {
        view_release();
        return;
    }
    PROF_BEGIN(PROF_MENU);
    if (!view_ready) {
        menu_view_init(&view, style, true);
        view_ready = true;
    }
    menu_draw(&start_menu, &view);
    view_drawn = true;
    PROF_END(PROF_MENU);
}

void game_menu_end(void) {
    // A menu still open here (Start pressed during a Reset Soak or the
    // fade-out of a scene switch) would stay open with nobody to drive it.
    // Closed as Cancel: the next scene's game_menu_begin() makes every option
    // count as changed, so the reverted ones are applied again and the scene
    // and the menu agree. Silent: no close sound in a cleanup
    if (start_menu.is_open) menu_close(&start_menu, false);
    for (int p = 0; p < ACTION_PLAYERS; p++) action_pop_context(p, &action_ctx_ui);
    driver = -1;
    // The text cache when no draw with the menu closed came after the close
    view_release();
    settings_set_scope(NULL, 0);
}

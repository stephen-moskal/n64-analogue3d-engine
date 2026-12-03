#ifndef GAME_MENU_H
#define GAME_MENU_H

/*
 * The Start menu in a scene: the driver shared by every scene that offers
 * the menu (docs/EXTENDING.md, "Add a scene"). The menu itself is main.c's
 * `start_menu`, one for the whole game; its text cache (~98 KB of heap)
 * exists only while it is open (docs/MENU_SYSTEM.md).
 *
 *   on_init       game_menu_begin(scope, count)
 *   on_update     open = game_menu_update(MY_MENU_ACTION, may_open);
 *                 game_menu_apply_system();
 *   on_post_draw  game_menu_draw();            last: the menu covers the HUD
 *   on_cleanup    game_menu_end();
 *
 * Any player's press of the scene's menu action opens the menu, and that
 * player drives it: the engine's UI context (modal) is on their stack while
 * it is open, so the scene's own actions do not reach them. The scene skips
 * its controls for the other players while game_menu_update() says open.
 *
 * The scope is the list of options the scene applies (ui/settings.h): the
 * rest is greyed out while the scene runs. NULL: every option. Every option
 * counts as changed after game_menu_begin(), so the scene's first update
 * applies them all (D27): whatever the scene before left in the engine (the
 * benchmark's pacing and volumes) is put right.
 */

#include <stdbool.h>
#include "../input/action.h"
#include "../ui/settings.h"
#include "../ui/ui_style.h"

// The options no scene owns: the frame rate limit, the latency mode, rumble,
// the UI style, the display's VI filter and gamma, and the Sound tab.
// game_menu_apply_system() applies them when they change; a scene's scope
// lists them with the options of its own.
#define GAME_MENU_SYSTEM_OPTIONS \
    SETTING_FRAME_RATE, SETTING_UI_STYLE, SETTING_LATENCY, SETTING_RUMBLE, \
    SETTING_VI_FILTER, SETTING_GAMMA, \
    SETTING_SOUND, SETTING_SFX_VOLUME, SETTING_MUSIC_VOLUME

void game_menu_begin(const SettingId *scope, int count);

// Drives the menu for this frame: the opener's input while it is open, else
// `open_action` from any player when `may_open`. True while the menu is open.
bool game_menu_update(ActionId open_action, bool may_open);

void game_menu_apply_system(void);
const UiStyle *game_menu_style(void);       // the UI Style option, as last applied

// Draws the open menu; the first call after it closed frees its text cache.
void game_menu_draw(void);

// Closes an open menu as Cancel (Apply would fire the Debug tab's
// unconfirmed one-shots), takes the UI context off every stack, frees the
// text cache and clears the scope.
void game_menu_end(void);

#endif

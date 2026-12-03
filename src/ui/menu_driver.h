#ifndef MENU_DRIVER_H
#define MENU_DRIVER_H

/*
 * The Start menu in a scene: a player's button opens it, that player drives
 * it, it draws over the scene, and it closes. One menu for the whole game:
 * the game hands it over once at boot, then every scene that offers it makes
 * four calls (docs/EXTENDING.md, "Add a scene"):
 *
 *   boot          menu_driver_setup(&my_menu, my_menu_event);   once
 *   on_init       menu_driver_begin(scope, count);
 *   on_update     bool open = menu_driver_update(MY_MENU_ACTION, may_open);
 *   on_post_draw  menu_driver_draw();             last: the menu covers the HUD
 *   on_cleanup    menu_driver_end();
 *
 * Any player's press of the scene's menu action opens the menu, and that
 * player drives it: the engine's UI context (modal) is on their stack while
 * it is open, so the scene's own actions do not reach them. The scene skips
 * its controls for the other players while menu_driver_update() says open.
 *
 * The scope is the list of options the scene applies (ui/settings.h): the
 * rest is greyed out while the scene runs. NULL: every option. Every option
 * counts as changed after menu_driver_begin(), so the scene's first update
 * applies them all (D27): whatever the scene before left in the engine is
 * put right. A menu built without the settings module passes NULL, 0.
 *
 * The menu's text cache (a ~98 KB surface for a full-screen menu) exists only
 * while it is open: the first draw after it opens creates it, the first draw
 * after it closes (or menu_driver_end) frees it (Phase 3 S12b, ROADMAP_v2 §6.3).
 */

#include <stdbool.h>
#include "menu.h"
#include "settings.h"
#include "ui_style.h"
#include "../input/action.h"

// What happened to the menu this frame (MenuEvent, ui/menu.h: open, move,
// change, close with Start, confirm, cancel), for the game's sounds or
// anything else: one event per frame at most
typedef void (*MenuEventFn)(MenuEvent event);

// Once, at boot: the menu every scene shares (it must outlive them) and the
// game's event callback (NULL: silent). The style starts as ui_style_debug.
void menu_driver_setup(Menu *menu, MenuEventFn on_event);

void menu_driver_begin(const SettingId *scope, int count);

// Drives the menu for this frame: the opener's input while it is open, else
// `open_action` from any player when `may_open`. True while the menu is open.
// It and menu_driver_draw() need menu_driver_setup() first (asserted).
bool menu_driver_update(ActionId open_action, bool may_open);

// Draws the open menu; the first call after it closed frees its text cache.
void menu_driver_draw(void);

// Closes an open menu as Cancel (Apply would fire the Debug tab's
// unconfirmed one-shots), takes the UI context off every stack, frees the
// text cache and clears the scope. No event: a cleanup is silent.
void menu_driver_end(void);

// The style the menu is drawn in; it restyles live, even while open
void           menu_driver_set_style(const UiStyle *style);   // NULL: ui_style_debug
const UiStyle *menu_driver_style(void);

Menu *menu_driver_menu(void);           // the menu given to menu_driver_setup (NULL before)
bool  menu_driver_is_open(void);

#endif

#ifndef MENU_H
#define MENU_H

// Tabbed option menu: the model (tabs, items, values, cursor, cancel/revert)
// and what a frame of UI input does to it. Drawing lives in menu_view.h, so
// one model can be shown in any style, and the model is testable on the
// host. See docs/UI.md.

#include <stdbool.h>
#include "ui_input.h"

#define MENU_MAX_TABS        6
#define MENU_MAX_ITEMS      12
#define MENU_MAX_OPTIONS    24
#define MENU_VISIBLE_ITEMS   7
#define MENU_NO_CURSOR      -1   // MenuTab.cursor of a tab without an enabled item

typedef struct {
    const char *label;                       // Left column text
    const char *options[MENU_MAX_OPTIONS];    // Right column choices
    int option_count;
    int selected;                            // Current option index
    bool disabled;                           // Greyed out: the cursor stops on it, the value can't change
    bool no_sweep;                           // Menu Sweep leaves it alone (menu_item_set_no_sweep)
} MenuItem;

typedef struct {
    const char *label;                       // Tab header text (e.g., "Settings")
    MenuItem items[MENU_MAX_ITEMS];
    int item_count;
    int cursor;                              // Highlighted row within this tab; MENU_NO_CURSOR
                                             // while no item is enabled (or there are none)
    int scroll_offset;                       // First visible item index
    bool no_sweep;                           // Menu Sweep leaves the whole tab alone
} MenuTab;

typedef struct {
    const char *title;
    MenuTab tabs[MENU_MAX_TABS];
    int tab_count;
    int active_tab;                          // Currently visible tab
    bool is_open;
    int snapshot[MENU_MAX_TABS][MENU_MAX_ITEMS]; // Saved values for cancel/revert
} Menu;

// Building. menu_add_item appends a row and returns its index (-1 when the
// tab is full or does not exist); menu_insert_item puts it at row `index`
// (0 .. item_count) and moves the rows from there down by one, with their
// values, cursor and snapshot. A full menu or tab also logs which limit it
// reached (MENU_MAX_TABS, MENU_MAX_ITEMS).
void menu_init(Menu *menu, const char *title);
int  menu_add_tab(Menu *menu, const char *label);
int  menu_add_item(Menu *menu, int tab, const char *label,
                   const char *const *options, int count, int default_idx);
int  menu_insert_item(Menu *menu, int tab, int index, const char *label,
                      const char *const *options, int count, int default_idx);

// Menu Sweep (src/debug/testbed.h) steps every item through its choices to
// check that the game applies each one. A tab or item whose choices do
// something drastic (an action, a remapped button, the Debug tab's tools) is
// marked to be left alone; a new item is swept.
void menu_tab_set_no_sweep(Menu *menu, int tab, bool no_sweep);
void menu_item_set_no_sweep(Menu *menu, int tab, int item, bool no_sweep);
bool menu_item_sweepable(const Menu *menu, int tab, int item);

// Open (snapshot values) and close (apply, or revert to the snapshot)
void menu_open(Menu *menu);
void menu_close(Menu *menu, bool apply);

// One frame of UI input (action_ui() for the player driving the menu): up and
// down move the cursor, left and right change the value, the tabs switch
// tabs, confirm closes and applies, cancel closes and reverts. Start is left
// to the caller (the menu driver, ui/menu_driver.h, closes and applies).
void menu_update(Menu *menu, const UiInput *in);

// What a frame did to the menu, for a game's sounds (ui/menu_driver.h reports
// it): compare the menu's state before and after the frame's input
typedef enum {
    MENU_EVENT_OPEN,            // it opened
    MENU_EVENT_MOVE,            // the cursor or the tab moved
    MENU_EVENT_CHANGE,          // the value under the cursor changed
    MENU_EVENT_CLOSE,           // closed with Start: applied
    MENU_EVENT_CONFIRM,         // closed with confirm: applied
    MENU_EVENT_CANCEL,          // closed with cancel: reverted
} MenuEvent;

typedef struct {
    bool open;
    int  tab, cursor;
    int  value;                 // under the cursor, -1 without one
} MenuState;

MenuState menu_state(const Menu *menu);
// The frame's event (at most one: a move wins over a change), false for none.
// `in` is the frame's input, NULL for none (an open from a button)
bool menu_event(const MenuState *before, const MenuState *after, const UiInput *in, MenuEvent *event);

// Model operations (what menu_update does; also for scripted input and tests).
// On a tab without an enabled item there is no cursor: moving it and changing
// a value do nothing there (D40)
void menu_move_cursor(Menu *menu, int dir);   // wraps, scrolls; disabled items can be visited
void menu_change_value(Menu *menu, int dir);  // the cursor item, wraps
void menu_switch_tab(Menu *menu, int dir);    // wraps

// Values
int  menu_get_value(const Menu *menu, int tab, int item_index);
void menu_set_value(Menu *menu, int tab, int item_index, int value);
// Disabling a tab's last enabled item removes its cursor; enabling an item
// on a tab without one puts the cursor on that item
void menu_item_set_disabled(Menu *menu, int tab, int item, bool disabled);

#endif

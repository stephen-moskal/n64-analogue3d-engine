#ifndef SETTINGS_H
#define SETTINGS_H

/*
 * Game options in a menu. The game describes its options once, in a table
 * (SettingsTable): each option's tab, label, choices, default and the value
 * each choice stands for, side by side (D10: strings in one file and their
 * meanings in another, matched by raw index, drifted apart), plus the
 * actions a player may rebind. settings_init() builds the menu's tabs from
 * it; game code then reads each option by its id with the typed accessors
 * and applies it when it changes (settings_take). The menu holds which
 * choice is selected.
 *
 * The engine holds no options of its own: the demo's table is
 * src/scenes/game_settings.c. docs/MENU_SYSTEM.md, "Settings".
 */

#include <stdbool.h>
#include <stdint.h>
#include <libdragon.h>
#include "menu.h"
#include "../input/action.h"

// An option's id: its index in the game's table (the game names its ids in
// an enum). The Controls rows follow the table's options: ids count ..
// count + controls->count - 1.
typedef int SettingId;

// Most options a table can hold, Controls rows included: what a menu holds
#define SETTINGS_MAX (MENU_MAX_TABS * MENU_MAX_ITEMS)

typedef enum {
    SETTING_TYPE_ACTION,        // no values: choice 0 = idle, 1 = do it (settings_trigger)
    SETTING_TYPE_BOOL,
    SETTING_TYPE_INT,
    SETTING_TYPE_FLOAT,
    SETTING_TYPE_VEC3,          // three floats per choice
    SETTING_TYPE_COLOR,         // color_t
} SettingType;

// SettingDef.flags
#define SETTING_NO_SWEEP 0x01   // Menu Sweep leaves it alone (an action option always, a Controls row too)

// One option of the table. Keep the choices and the values in two arrays of
// the same length declared side by side, and check them with a static assert
// (the demo's CHOICE_TABLE macro); settings_init() asserts the rest.
typedef struct {
    int          tab;            // index into SettingsTable.tabs
    const char  *label;
    const char *const *choices;  // what the menu shows
    int          count;          // choices, 1 .. MENU_MAX_OPTIONS
    int          default_choice;
    SettingType  type;
    const void  *values;         // `value_count` values of `type` (NULL for an action)
    int          value_count;    // equals `count`
    uint8_t      flags;          // SETTING_NO_SWEEP
} SettingDef;

// The actions a player may rebind: one Controls row per action, labelled
// with its name, its choices the bindable buttons (pad_button_name()), its
// value the PadButton, its default the action's first button binding in
// `defaults`. The rows go to the end of `tab`. settings_apply_controls()
// writes them into the contexts the game names.
typedef struct {
    int                  tab;            // index into SettingsTable.tabs
    ActionId             first_action;   // the actions first_action .. first_action + count - 1
    int                  count;          // rows, 1 .. MENU_MAX_ITEMS
    const char *const   *names;          // row labels: names[i] for first_action + i
    const ActionBinding *defaults;       // the bindings the rows start from (the game's context table)
    int                  default_count;
    const int           *buttons;        // the PadButtons a row cycles through, in that order
    int                  button_count;   // 1 .. MENU_MAX_OPTIONS
} SettingsControls;

// A game's options. Give the options in id order; an option's row in its tab
// follows the id order, so keep the ids of a tab together and in menu order.
typedef struct {
    const SettingDef       *options;     // option id i is options[i]
    int                     count;
    const char *const      *tabs;        // tab labels, in menu order
    int                     tab_count;
    const SettingsControls *controls;    // NULL: no Controls rows
} SettingsTable;

// Adds the table's tabs after the menu's existing ones (the demo calls it on
// an empty menu, so its tab t is menu tab t) and an item per option, and
// keeps the table's address: the table must have static storage. Every
// option starts at its default and counts as changed. It serves one table at
// a time: called again (another table, or the same menu after menu_init()),
// it starts over; on a menu that still has its tabs it asserts. A table the
// menu cannot hold asserts too; release builds keep what fits and log the rest.
void settings_init(Menu *menu, const SettingsTable *table);

int  settings_count(void);              // the options and the Controls rows
int  settings_menu_tab(int tab);        // the menu tab of the table's tab `tab` (-1 for no such tab)
const SettingDef *settings_def(SettingId id);

// The selected choice (0 .. count-1), its name, and the value it stands for.
// Each accessor must match the option's type (asserted).
int          settings_choice(SettingId id);
const char  *settings_choice_name(SettingId id);
bool         settings_bool(SettingId id);
int          settings_int(SettingId id);
float        settings_float(SettingId id);
const float *settings_vec3(SettingId id);
color_t      settings_color(SettingId id);

// Change the selection from code: a choice, the next or previous one
// (wrapping), or the choice whose value is `on`. Or grey an option out: the
// cursor still visits it, but its value can't change.
void settings_set_choice(SettingId id, int choice);
void settings_step_choice(SettingId id, int dir);
void settings_set_bool(SettingId id, bool on);
bool settings_set_int(SettingId id, int value);   // the choice whose int value it is; false if none
void settings_set_disabled(SettingId id, bool disabled);

// The options the running scene offers: every other one is greyed out until
// the scope changes, whatever settings_set_disabled says (its state is kept
// and shows again afterwards). NULL: every option, the state after
// settings_init. A scene that applies only some options sets its scope in its
// init and clears it in its cleanup (ui/menu_driver.h does both).
void settings_set_scope(const SettingId *offered, int count);
bool settings_offered(SettingId id);

// An action option ("---" / "Reset!"): true once when it is set, which also
// puts it back
bool settings_trigger(SettingId id);

// Changes. An option has changed when its choice differs from the one last
// taken. settings_take() answers and takes it; settings_take_range() takes
// first..last and answers whether any of them changed (one apply for a
// group). settings_invalidate() marks every option changed: game code whose
// state was just reset calls it, so that the next update applies every
// option and the scene matches the menu (D27).
bool settings_take(SettingId id);
bool settings_take_range(SettingId first, SettingId last);
void settings_invalidate(void);

// The Controls rows. settings_take_controls() takes every row and answers
// whether any changed; settings_apply_controls() writes every row into a
// context: each action's first button binding (slot 0) becomes the row's
// button. A row whose action has no button binding in that context is left
// out, so a context that binds only some of the actions gets no new ones. A
// scene remaps the contexts it owns, for whichever players it chooses; all
// of them get the same mapping (one set of rows per table):
//   if (settings_take_controls()) settings_apply_controls(&my_ctx[0]);
bool      settings_take_controls(void);
void      settings_apply_controls(ActionContext *ctx);
SettingId settings_control_id(ActionId action);   // the action's row, -1 if it has none

#endif

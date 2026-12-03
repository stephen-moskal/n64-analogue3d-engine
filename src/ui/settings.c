#include "settings.h"
#include <string.h>
#include "../input/pad.h"

// Options in a menu (settings.h): the game's table, the Controls rows built
// from its controls description, and per option the menu row it sits in,
// the choice last taken and whether it is greyed out. The table itself is
// read where it is (static storage, never copied).
//
// A table the menu cannot hold asserts in debug builds; release builds keep
// what fits (a log says what was cut) and never write past these arrays.

#define NO_ITEM 0xFF                            // item_of[] of an option the menu could not take

static Menu                *menu;
static const SettingsTable *table;
static int                  tab_base;           // the menu tab of the table's tab 0
static int                  option_count;       // the table's options; the Controls rows follow
static int                  total;              // options and Controls rows

static SettingDef  control_defs[MENU_MAX_ITEMS];             // the Controls rows (settings_init)
static const char *button_names[MENU_MAX_OPTIONS];           // pad_button_name() of each bindable button

static uint8_t item_of[SETTINGS_MAX];           // the option's row in its tab, NO_ITEM: not in the menu
static int8_t  taken[SETTINGS_MAX];             // choice last taken, -1 = changed
static bool    greyed[SETTINGS_MAX];            // settings_set_disabled
static bool    unoffered[SETTINGS_MAX];         // outside the running scene's scope

static const char *const type_names[] = {"action", "bool", "int", "float", "vec3", "color"};   // SettingType

static inline const char *type_name(SettingType type) {   // asserts only
    return (type >= 0 && type < (int)(sizeof(type_names) / sizeof(type_names[0]))) ? type_names[type] : "?";
}

const SettingDef *settings_def(SettingId id) {
    assertf(id >= 0 && id < total, "no setting %d (the table has %d, settings_init() first)", id, total);
    return id < option_count ? &table->options[id] : &control_defs[id - option_count];
}

int settings_count(void) { return total; }

int settings_menu_tab(int tab) {
    bool ok = table && tab >= 0 && tab < table->tab_count;
    assertf(ok, "settings_menu_tab: tab %d, the table's tabs are 0..%d", tab, table ? table->tab_count - 1 : -1);
    return ok ? tab_base + tab : -1;
}

// The default of a Controls row: the action's first button binding
static PadButton default_button(const SettingsControls *c, ActionId action) {
    for (int i = 0; i < c->default_count; i++) {
        const ActionBinding *b = &c->defaults[i];
        if (b->action == action && b->source == SRC_BUTTON) return (PadButton)b->code;
    }
    return BTN_NONE;
}

// The row's choice for a button (0 if it is not a bindable one)
static int button_choice(const SettingsControls *c, int buttons, PadButton btn) {
    for (int i = 0; i < buttons; i++)
        if (c->buttons[i] == btn) return i;
    return 0;
}

// The Controls rows, at most `room`; returns how many it built
static int build_controls(const SettingsControls *c, int room) {
    assertf(c->names && c->buttons, "settings_init: Controls rows need names and buttons");
    if (!c->names || !c->buttons) return 0;
    int rows = c->count, buttons = c->button_count;
    assertf(rows >= 1 && rows <= MENU_MAX_ITEMS, "settings_init: %d Controls rows, a tab holds 1..%d (MENU_MAX_ITEMS)",
            rows, MENU_MAX_ITEMS);
    assertf(buttons >= 1 && buttons <= MENU_MAX_OPTIONS,
            "settings_init: %d bindable buttons, a menu item holds 1..%d (MENU_MAX_OPTIONS)", buttons, MENU_MAX_OPTIONS);
    if (rows > MENU_MAX_ITEMS) rows = MENU_MAX_ITEMS;
    if (rows > room) rows = room;
    if (buttons > MENU_MAX_OPTIONS) buttons = MENU_MAX_OPTIONS;
    if (rows < 0 || buttons < 1) rows = 0;
    if (rows != c->count || buttons != c->button_count)
        debugf("settings_init: kept %d of %d Controls rows, %d of %d buttons\n", rows, c->count, buttons, c->button_count);
    for (int b = 0; b < buttons; b++)
        button_names[b] = pad_button_name((PadButton)c->buttons[b]);
    for (int i = 0; i < rows; i++) {
        ActionId a = (ActionId)(c->first_action + i);
        control_defs[i] = (SettingDef){
            .tab = c->tab, .label = c->names[i],
            .choices = button_names, .count = buttons,
            .default_choice = button_choice(c, buttons, default_button(c, a)),
            .type = SETTING_TYPE_INT, .values = c->buttons, .value_count = buttons,
            .flags = SETTING_NO_SWEEP,        // a sweep would rebind the player's buttons
        };
    }
    return rows;
}

// What the menu could not show, or would show wrongly (cut choices, a
// default past the end, a value table of another length). False: the option
// stays out of the menu (release builds; debug builds assert)
static bool check_def(SettingId id, const SettingDef *d) {
    bool tab_ok = d->tab >= 0 && d->tab < table->tab_count;
    assertf(tab_ok, "setting %d (%s): tab %d, the table's tabs are 0..%d", id, d->label ? d->label : "?",
            d->tab, table->tab_count - 1);
    assertf(d->label && d->choices, "setting %d: no label or choices", id);
    assertf(d->count >= 1 && d->count <= MENU_MAX_OPTIONS, "setting %s: %d choices, a menu item holds 1..%d (MENU_MAX_OPTIONS)",
            d->label, d->count, MENU_MAX_OPTIONS);
    assertf(d->default_choice >= 0 && d->default_choice < d->count, "setting %s: default choice %d of 0..%d",
            d->label, d->default_choice, d->count - 1);
    if (d->type == SETTING_TYPE_ACTION)
        assertf(d->values == NULL, "setting %s: an action has no values", d->label);
    else
        assertf(d->values && d->value_count == d->count, "setting %s: %d values for %d choices",
                d->label, d->value_count, d->count);
    bool ok = tab_ok && d->label && d->choices && d->count >= 1;
    if (!ok) debugf("settings_init: setting %d left out of the menu\n", id);
    return ok;
}

void settings_init(Menu *m, const SettingsTable *t) {
    assertf(m && t, "settings_init: no menu or table");
    if (!m || !t) return;
    // Called again on the same menu, the tabs of the first call would be
    // there twice: menu_init() first
    assertf(!(m == menu && table && table->tab_count > 0 && m->tab_count >= tab_base + table->tab_count &&
              m->tabs[tab_base].label == table->tabs[0]),
            "settings_init: the menu still has the tabs of the last settings_init(): menu_init() it first");
    assertf(t->tab_count >= 1 && t->tabs, "settings_init: the table has no tabs");
    assertf(m->tab_count + t->tab_count <= MENU_MAX_TABS,
            "settings_init: %d tabs after the menu's %d, a menu holds %d (MENU_MAX_TABS)",
            t->tab_count, m->tab_count, MENU_MAX_TABS);
    menu = m;
    table = t;
    option_count = t->count < 0 ? 0 : t->count;
    int rows_asked = t->controls ? t->controls->count : 0;
    assertf(option_count + rows_asked <= SETTINGS_MAX,
            "settings_init: %d options and %d Controls rows, a table holds %d (SETTINGS_MAX)",
            option_count, rows_asked, SETTINGS_MAX);
    (void)rows_asked;
    if (option_count > SETTINGS_MAX) {
        debugf("settings_init: kept %d of %d options (SETTINGS_MAX)\n", SETTINGS_MAX, option_count);
        option_count = SETTINGS_MAX;
    }
    int rows = 0;
    if (t->controls) {
        bool tab_ok = t->controls->tab >= 0 && t->controls->tab < t->tab_count;
        assertf(tab_ok, "settings_init: Controls tab %d, the table's tabs are 0..%d", t->controls->tab, t->tab_count - 1);
        if (tab_ok) rows = build_controls(t->controls, SETTINGS_MAX - option_count);
    }
    total = option_count + rows;

    tab_base = m->tab_count;
    for (int i = 0; t->tabs && i < t->tab_count; i++) {
        int tab = menu_add_tab(m, t->tabs[i]);   // -1 past MENU_MAX_TABS: logged, its items left out
        (void)tab;
    }
    for (int id = 0; id < total; id++) {
        const SettingDef *d = settings_def(id);
        item_of[id] = NO_ITEM;
        if (id < option_count && !check_def(id, d)) continue;
        int item = menu_add_item(m, tab_base + d->tab, d->label, d->choices, d->count, d->default_choice);
        assertf(item >= 0, "settings_init: no room for %s in tab %d (%s): a tab holds %d items (MENU_MAX_ITEMS)",
                d->label, d->tab, t->tabs[d->tab], MENU_MAX_ITEMS);
        if (item < 0) continue;
        item_of[id] = (uint8_t)item;
        if (d->type == SETTING_TYPE_ACTION || (d->flags & SETTING_NO_SWEEP))
            menu_item_set_no_sweep(m, tab_base + d->tab, item, true);
    }
    memset(greyed, 0, sizeof(greyed));
    memset(unoffered, 0, sizeof(unoffered));
    settings_invalidate();
}

// --- Reading ---

int settings_choice(SettingId id) {
    const SettingDef *d = settings_def(id);
    int c = menu_get_value(menu, tab_base + d->tab, item_of[id]);
    if (c >= 0 && c < d->count) return c;
    return (d->default_choice >= 0 && d->default_choice < d->count) ? d->default_choice : 0;
}

const char *settings_choice_name(SettingId id) {
    return settings_def(id)->choices[settings_choice(id)];
}

// The selected choice's value; zeros for a value the table does not have
// (asserted in debug builds)
static const void *value_of(SettingId id, SettingType type, int size) {
    static const float zeros[4];
    const SettingDef *d = settings_def(id);
    assertf(d->type == type, "setting %s is a %s option, read as %s", d->label, type_name(d->type), type_name(type));
    int c = settings_choice(id);
    if (d->type != type || !d->values || c >= d->value_count) return zeros;
    return (const char *)d->values + c * size;
}

bool settings_bool(SettingId id) {
    return *(const bool *)value_of(id, SETTING_TYPE_BOOL, sizeof(bool));
}

int settings_int(SettingId id) {
    return *(const int *)value_of(id, SETTING_TYPE_INT, sizeof(int));
}

float settings_float(SettingId id) {
    return *(const float *)value_of(id, SETTING_TYPE_FLOAT, sizeof(float));
}

const float *settings_vec3(SettingId id) {
    return (const float *)value_of(id, SETTING_TYPE_VEC3, 3 * sizeof(float));
}

color_t settings_color(SettingId id) {
    return *(const color_t *)value_of(id, SETTING_TYPE_COLOR, sizeof(color_t));
}

// --- Changing ---

void settings_set_choice(SettingId id, int choice) {
    const SettingDef *d = settings_def(id);
    menu_set_value(menu, tab_base + d->tab, item_of[id], choice);   // ignores a choice out of range
}

void settings_step_choice(SettingId id, int dir) {
    int n = settings_def(id)->count;
    if (n < 1) return;
    settings_set_choice(id, ((settings_choice(id) + dir) % n + n) % n);
}

void settings_set_bool(SettingId id, bool on) {
    const SettingDef *d = settings_def(id);
    assertf(d->type == SETTING_TYPE_BOOL, "setting %s is a %s option, set as bool", d->label, type_name(d->type));
    if (d->type != SETTING_TYPE_BOOL || !d->values) return;
    for (int c = 0; c < d->count && c < d->value_count; c++) {
        if (((const bool *)d->values)[c] == on) {
            settings_set_choice(id, c);
            return;
        }
    }
}

bool settings_set_int(SettingId id, int value) {
    const SettingDef *d = settings_def(id);
    assertf(d->type == SETTING_TYPE_INT, "setting %s is a %s option, set as int", d->label, type_name(d->type));
    if (d->type != SETTING_TYPE_INT || !d->values) return false;
    for (int c = 0; c < d->count && c < d->value_count; c++) {
        if (((const int *)d->values)[c] == value) {
            settings_set_choice(id, c);
            return true;
        }
    }
    return false;
}

// An option is greyed out in the menu when the game greyed it or the running
// scene does not offer it
static void show_disabled(SettingId id) {
    const SettingDef *d = settings_def(id);
    menu_item_set_disabled(menu, tab_base + d->tab, item_of[id], greyed[id] || unoffered[id]);
}

void settings_set_disabled(SettingId id, bool disabled) {
    (void)settings_def(id);                         // asserts the id
    greyed[id] = disabled;
    show_disabled(id);
}

void settings_set_scope(const SettingId *offered, int count) {
    for (int id = 0; id < total; id++) unoffered[id] = (offered != NULL);
    for (int i = 0; offered && i < count; i++) {
        (void)settings_def(offered[i]);
        if (offered[i] >= 0 && offered[i] < total) unoffered[offered[i]] = false;
    }
    for (int id = 0; id < total; id++) show_disabled(id);
}

bool settings_offered(SettingId id) {
    (void)settings_def(id);
    return !unoffered[id];
}

bool settings_trigger(SettingId id) {
    const SettingDef *d = settings_def(id);
    assertf(d->type == SETTING_TYPE_ACTION, "setting %s is a %s option, not an action", d->label, type_name(d->type));
    (void)d;
    if (settings_choice(id) == 0) return false;
    settings_set_choice(id, 0);
    return true;
}

// --- Changes ---

bool settings_take(SettingId id) {
    int c = settings_choice(id);
    bool changed = (c != taken[id]);
    taken[id] = (int8_t)c;
    return changed;
}

bool settings_take_range(SettingId first, SettingId last) {
    bool changed = false;
    for (int id = first; id <= last; id++)
        changed |= settings_take(id);              // takes every one, no short cut
    return changed;
}

void settings_invalidate(void) {
    memset(taken, -1, sizeof(taken));
}

// --- Controls ---

bool settings_take_controls(void) {
    if (total == option_count) return false;       // no Controls rows
    return settings_take_range(option_count, total - 1);
}

void settings_apply_controls(ActionContext *ctx) {
    const SettingsControls *c = table ? table->controls : NULL;
    if (!c || !ctx) return;
    for (int i = 0; i < total - option_count; i++) {
        ActionId a = (ActionId)(c->first_action + i);
        // Only a binding the context has: set_button would add one, and a
        // consuming context would then take that button from the ones below
        if (action_context_button(ctx, a, 0) == BTN_NONE) continue;
        action_context_set_button(ctx, a, 0, (PadButton)settings_int(option_count + i));
    }
}

SettingId settings_control_id(ActionId action) {
    const SettingsControls *c = table ? table->controls : NULL;
    int rows = total - option_count;
    if (!c || action < c->first_action || action >= c->first_action + rows) return -1;
    return option_count + (action - c->first_action);
}

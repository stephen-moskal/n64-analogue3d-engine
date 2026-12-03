#include "menu.h"
#include <string.h>
#include <libdragon.h>

void menu_init(Menu *menu, const char *title) {
    memset(menu, 0, sizeof(Menu));
    menu->title = title;
}

// The next enabled item after `from` in a direction (1 = down, -1 = up),
// wrapping, `from` itself last; MENU_NO_CURSOR if the tab has none. (It used
// to return `from`, and menu_open passed -1: a tab with every item disabled
// kept the cursor at -1 and its readers indexed items[-1], D40.)
static int find_next_enabled(const MenuTab *tab, int from, int direction) {
    int n = tab->item_count;
    for (int i = 1; i <= n; i++) {
        int idx = ((from + direction * i) % n + n) % n;
        if (!tab->items[idx].disabled) return idx;
    }
    return MENU_NO_CURSOR;
}

static bool cursor_on_item(const MenuTab *tab) {
    return tab->cursor >= 0 && tab->cursor < tab->item_count;
}

// Keep the cursor inside the visible window of MENU_VISIBLE_ITEMS rows, and
// the window inside the list (without a cursor it stays where it was)
static void keep_visible(MenuTab *tab) {
    int max_scroll = tab->item_count - MENU_VISIBLE_ITEMS;
    if (max_scroll <= 0) {
        tab->scroll_offset = 0;
        return;
    }
    if (cursor_on_item(tab)) {
        if (tab->cursor < tab->scroll_offset)
            tab->scroll_offset = tab->cursor;
        if (tab->cursor >= tab->scroll_offset + MENU_VISIBLE_ITEMS)
            tab->scroll_offset = tab->cursor - MENU_VISIBLE_ITEMS + 1;
    }
    if (tab->scroll_offset < 0) tab->scroll_offset = 0;
    if (tab->scroll_offset > max_scroll) tab->scroll_offset = max_scroll;
}

// A tab's cursor is on one of its items while any item is enabled (it may
// rest on a disabled one: they can be visited), else MENU_NO_CURSOR. Called
// after anything that can break that: a cursor without an item moves to the
// first enabled one, a tab whose last enabled item went loses its cursor.
static void settle_cursor(MenuTab *tab) {
    int first = find_next_enabled(tab, -1, 1);
    if (first == MENU_NO_CURSOR || !cursor_on_item(tab))
        tab->cursor = first;
    keep_visible(tab);
}

int menu_add_tab(Menu *menu, const char *label) {
    if (menu->tab_count >= MENU_MAX_TABS) {
        debugf("menu_add_tab(%s): no room, a menu holds MENU_MAX_TABS (%d) tabs\n", label, MENU_MAX_TABS);
        return -1;
    }
    int idx = menu->tab_count++;
    MenuTab *tab = &menu->tabs[idx];
    memset(tab, 0, sizeof(MenuTab));
    tab->label = label;
    tab->cursor = MENU_NO_CURSOR;
    return idx;
}

int menu_add_item(Menu *menu, int tab, const char *label,
                  const char *const *options, int count, int default_idx) {
    if (tab < 0 || tab >= menu->tab_count) return -1;
    return menu_insert_item(menu, tab, menu->tabs[tab].item_count, label, options, count, default_idx);
}

int menu_insert_item(Menu *menu, int tab, int index, const char *label,
                     const char *const *options, int count, int default_idx) {
    if (tab < 0 || tab >= menu->tab_count) return -1;
    MenuTab *t = &menu->tabs[tab];
    if (t->item_count >= MENU_MAX_ITEMS) {
        debugf("menu_add_item(%s): no room in tab %s, a tab holds MENU_MAX_ITEMS (%d) items\n",
               label, t->label, MENU_MAX_ITEMS);
        return -1;
    }
    if (index < 0 || index > t->item_count) return -1;
    // The rows below move down with their values and their snapshot (an
    // open menu still reverts each to its own), and the cursor with its row
    int below = t->item_count - index;
    memmove(&t->items[index + 1], &t->items[index], below * sizeof(MenuItem));
    memmove(&menu->snapshot[tab][index + 1], &menu->snapshot[tab][index], below * sizeof(int));
    menu->snapshot[tab][index] = default_idx;
    if (t->cursor >= index) t->cursor++;     // MENU_NO_CURSOR is negative: stays
    t->item_count++;
    MenuItem *item = &t->items[index];
    memset(item, 0, sizeof(*item));          // enabled, swept
    item->label = label;
    item->option_count = (count > MENU_MAX_OPTIONS) ? MENU_MAX_OPTIONS : count;
    for (int i = 0; i < item->option_count; i++) {
        item->options[i] = options[i];
    }
    item->selected = default_idx;
    settle_cursor(t);
    return index;
}

void menu_open(Menu *menu) {
    // Snapshot current values for cancel/revert (all tabs)
    for (int t = 0; t < menu->tab_count; t++) {
        MenuTab *tab = &menu->tabs[t];
        for (int i = 0; i < tab->item_count; i++) {
            menu->snapshot[t][i] = tab->items[i].selected;
        }
        // Each tab starts at the top, on its first enabled item
        tab->cursor = find_next_enabled(tab, -1, 1);
        tab->scroll_offset = 0;
        keep_visible(tab);
    }
    menu->active_tab = 0;
    menu->is_open = true;
}

void menu_close(Menu *menu, bool apply) {
    // A closed menu's snapshot is from its last opening: reverting to it would
    // undo every value set since (scripted code, a Debug tab item)
    if (!menu->is_open) return;
    if (!apply) {
        // Revert ALL tabs to snapshot
        for (int t = 0; t < menu->tab_count; t++) {
            for (int i = 0; i < menu->tabs[t].item_count; i++) {
                menu->tabs[t].items[i].selected = menu->snapshot[t][i];
            }
        }
    }
    menu->is_open = false;
}

void menu_move_cursor(Menu *menu, int dir) {
    if (menu->tab_count == 0) return;
    MenuTab *tab = &menu->tabs[menu->active_tab];
    if (dir == 0) return;
    if (!cursor_on_item(tab)) {
        // No cursor: stays so while nothing is enabled; one that lost its
        // item (the struct written directly) comes back on the first enabled
        settle_cursor(tab);
        return;
    }
    // Disabled items can be visited (so a long list scrolls to them and shows
    // why they are grey) but not changed
    int step = dir > 0 ? 1 : -1;
    tab->cursor = (tab->cursor + step + tab->item_count) % tab->item_count;
    keep_visible(tab);
}

void menu_change_value(Menu *menu, int dir) {
    if (menu->tab_count == 0) return;
    MenuTab *tab = &menu->tabs[menu->active_tab];
    if (!cursor_on_item(tab) || dir == 0) return;
    MenuItem *cur = &tab->items[tab->cursor];
    if (cur->disabled || cur->option_count <= 0) return;
    int step = dir > 0 ? 1 : -1;
    cur->selected = (cur->selected + step + cur->option_count) % cur->option_count;
}

void menu_switch_tab(Menu *menu, int dir) {
    if (menu->tab_count <= 1 || dir == 0) return;
    int step = dir > 0 ? 1 : -1;
    menu->active_tab = (menu->active_tab + step + menu->tab_count) % menu->tab_count;
    // The cursor lands on an enabled item of the new tab, if it has one
    MenuTab *tab = &menu->tabs[menu->active_tab];
    if (cursor_on_item(tab) && tab->items[tab->cursor].disabled)
        tab->cursor = find_next_enabled(tab, tab->cursor, 1);
    settle_cursor(tab);
}

void menu_update(Menu *menu, const UiInput *in) {
    if (!menu->is_open || menu->tab_count == 0 || !in) return;

    if (in->prev_tab) menu_switch_tab(menu, -1);
    if (in->next_tab) menu_switch_tab(menu, 1);
    if (in->up)    menu_move_cursor(menu, -1);
    if (in->down)  menu_move_cursor(menu, 1);
    if (in->left)  menu_change_value(menu, -1);
    if (in->right) menu_change_value(menu, 1);

    if (in->confirm) menu_close(menu, true);
    else if (in->cancel) menu_close(menu, false);
}

int menu_get_value(const Menu *menu, int tab, int item_index) {
    if (tab < 0 || tab >= menu->tab_count) return 0;
    if (item_index < 0 || item_index >= menu->tabs[tab].item_count) return 0;
    return menu->tabs[tab].items[item_index].selected;
}

void menu_set_value(Menu *menu, int tab, int item_index, int value) {
    if (tab < 0 || tab >= menu->tab_count) return;
    if (item_index < 0 || item_index >= menu->tabs[tab].item_count) return;
    MenuItem *it = &menu->tabs[tab].items[item_index];
    if (value < 0 || value >= it->option_count) return;
    it->selected = value;
}

void menu_item_set_disabled(Menu *menu, int tab, int item, bool disabled) {
    if (tab < 0 || tab >= menu->tab_count) return;
    if (item < 0 || item >= menu->tabs[tab].item_count) return;
    menu->tabs[tab].items[item].disabled = disabled;
    settle_cursor(&menu->tabs[tab]);
}

void menu_tab_set_no_sweep(Menu *menu, int tab, bool no_sweep) {
    if (tab < 0 || tab >= menu->tab_count) return;
    menu->tabs[tab].no_sweep = no_sweep;
}

void menu_item_set_no_sweep(Menu *menu, int tab, int item, bool no_sweep) {
    if (tab < 0 || tab >= menu->tab_count) return;
    if (item < 0 || item >= menu->tabs[tab].item_count) return;
    menu->tabs[tab].items[item].no_sweep = no_sweep;
}

bool menu_item_sweepable(const Menu *menu, int tab, int item) {
    if (tab < 0 || tab >= menu->tab_count) return false;
    if (item < 0 || item >= menu->tabs[tab].item_count) return false;
    return !menu->tabs[tab].no_sweep && !menu->tabs[tab].items[item].no_sweep;
}

// --- Events ---

MenuState menu_state(const Menu *menu) {
    MenuState st = { .open = menu->is_open, .tab = menu->active_tab, .cursor = -1, .value = -1 };
    if (menu->tab_count > 0 && menu->active_tab >= 0 && menu->active_tab < menu->tab_count) {
        const MenuTab *tab = &menu->tabs[menu->active_tab];
        st.cursor = tab->cursor;
        if (cursor_on_item(tab)) st.value = tab->items[tab->cursor].selected;
    }
    return st;
}

bool menu_event(const MenuState *before, const MenuState *after, const UiInput *in, MenuEvent *event) {
    MenuEvent e;
    if (!before->open && after->open)                       e = MENU_EVENT_OPEN;
    else if (before->open && !after->open)
        e = (in && in->start) ? MENU_EVENT_CLOSE : (in && in->confirm) ? MENU_EVENT_CONFIRM : MENU_EVENT_CANCEL;
    else if (!after->open)                                  return false;
    else if (before->tab != after->tab || before->cursor != after->cursor) e = MENU_EVENT_MOVE;
    else if (before->value != after->value)                 e = MENU_EVENT_CHANGE;
    else                                                    return false;
    if (event) *event = e;
    return true;
}

#include "test.h"
#include "ui/menu.h"
#include <string.h>

// Menu model (menu.c): cursor, values, tabs, scrolling, cancel/revert.

static const char *opts3[] = {"A", "B", "C"};

static void build(Menu *m, int items) {
    menu_init(m, "Test");
    int t0 = menu_add_tab(m, "One");
    menu_add_tab(m, "Two");
    for (int i = 0; i < items; i++) menu_add_item(m, t0, "Item", opts3, 3, 0);
    menu_add_item(m, 1, "Other", opts3, 3, 2);
}

static void test_menu_cursor(void) {
    Menu m;
    build(&m, 4);
    menu_item_set_disabled(&m, 0, 0, true);
    menu_open(&m);
    CHECK(m.tabs[0].cursor == 1);                 // opens on the first enabled item
    menu_move_cursor(&m, 1);
    menu_move_cursor(&m, 1);
    CHECK(m.tabs[0].cursor == 3);
    menu_move_cursor(&m, 1);
    CHECK(m.tabs[0].cursor == 0);                 // wraps onto the disabled item 0 (visitable)
    menu_change_value(&m, 1);
    CHECK(menu_get_value(&m, 0, 0) == 0);          // ...but it cannot change
    menu_move_cursor(&m, -1);
    CHECK(m.tabs[0].cursor == 3);
}

static void test_menu_scroll(void) {
    Menu m;
    build(&m, 10);
    menu_open(&m);
    for (int i = 0; i < 8; i++) menu_move_cursor(&m, 1);
    CHECK(m.tabs[0].cursor == 8);
    CHECK(m.tabs[0].scroll_offset == 8 - MENU_VISIBLE_ITEMS + 1);
    menu_move_cursor(&m, 1);
    menu_move_cursor(&m, 1);                       // wraps to 0
    CHECK(m.tabs[0].cursor == 0);
    CHECK(m.tabs[0].scroll_offset == 0);
}

static void test_menu_values_and_tabs(void) {
    Menu m;
    build(&m, 3);
    menu_open(&m);
    menu_change_value(&m, -1);
    CHECK(menu_get_value(&m, 0, 0) == 2);          // wraps backwards
    menu_change_value(&m, 1);
    CHECK(menu_get_value(&m, 0, 0) == 0);
    menu_switch_tab(&m, -1);
    CHECK(m.active_tab == 1);                      // wraps
    menu_change_value(&m, 1);
    CHECK(menu_get_value(&m, 1, 0) == 0);          // 2 -> 0

    menu_item_set_disabled(&m, 1, 0, true);
    menu_change_value(&m, 1);
    CHECK(menu_get_value(&m, 1, 0) == 0);          // disabled items don't change

    menu_set_value(&m, 0, 1, 2);
    CHECK(menu_get_value(&m, 0, 1) == 2);
    menu_set_value(&m, 0, 1, 7);                   // out of range: ignored
    CHECK(menu_get_value(&m, 0, 1) == 2);
}

// One frame of UI input at a time (what action_ui() hands the menu)
static void test_menu_update(void) {
    Menu m;
    build(&m, 3);
    menu_open(&m);
    UiInput in = { .down = true };
    menu_update(&m, &in);
    CHECK(m.tabs[0].cursor == 1);
    in = (UiInput){ .right = true };
    menu_update(&m, &in);
    CHECK(menu_get_value(&m, 0, 1) == 1);
    in = (UiInput){ .next_tab = true };
    menu_update(&m, &in);
    CHECK(m.active_tab == 1);
    in = (UiInput){ .start = true };
    menu_update(&m, &in);
    CHECK(m.is_open);                              // Start is the caller's
    in = (UiInput){ .cancel = true };
    menu_update(&m, &in);
    CHECK(!m.is_open && menu_get_value(&m, 0, 1) == 0);   // reverted

    menu_open(&m);
    in = (UiInput){ .left = true };
    menu_update(&m, &in);                          // item 0 wraps 0 -> 2
    in = (UiInput){ .confirm = true };
    menu_update(&m, &in);
    CHECK(!m.is_open && menu_get_value(&m, 0, 0) == 2);   // applied
    in = (UiInput){ .down = true };
    menu_update(&m, &in);                          // closed: ignored
    CHECK(!m.is_open && m.tabs[0].cursor == 0);
    menu_update(&m, NULL);
}

static void test_menu_revert(void) {
    Menu m;
    build(&m, 3);
    menu_open(&m);
    menu_change_value(&m, 1);
    menu_close(&m, false);                         // cancel
    CHECK(menu_get_value(&m, 0, 0) == 0);
    CHECK(!m.is_open);
    menu_open(&m);
    menu_change_value(&m, 1);
    menu_close(&m, true);                          // apply
    CHECK(menu_get_value(&m, 0, 0) == 1);
}

static void test_menu_limits(void) {
    Menu m;
    menu_init(&m, "Full");
    for (int t = 0; t < MENU_MAX_TABS; t++) CHECK(menu_add_tab(&m, "T") == t);
    CHECK(menu_add_tab(&m, "T") == -1);
    for (int i = 0; i < MENU_MAX_ITEMS; i++) CHECK(menu_add_item(&m, 0, "I", opts3, 3, 0) == i);
    CHECK(menu_add_item(&m, 0, "I", opts3, 3, 0) == -1);
    CHECK(menu_add_item(&m, 9, "I", opts3, 3, 0) == -1);

    // Options: MENU_MAX_OPTIONS (24 since S12a, for the Debug tab's Bench
    // kinds) are kept, and the value wraps over all of them; extra ones are cut
    static const char *many[MENU_MAX_OPTIONS + 1];
    for (int i = 0; i <= MENU_MAX_OPTIONS; i++) many[i] = opts3[i % 3];
    CHECK(menu_add_item(&m, 1, "Full", many, MENU_MAX_OPTIONS, MENU_MAX_OPTIONS - 1) == 0);
    CHECK(menu_add_item(&m, 1, "Over", many, MENU_MAX_OPTIONS + 1, 0) == 1);
    CHECK(m.tabs[1].items[0].option_count == MENU_MAX_OPTIONS);
    CHECK(m.tabs[1].items[1].option_count == MENU_MAX_OPTIONS);
    menu_set_value(&m, 1, 1, MENU_MAX_OPTIONS);              // past the last option: ignored
    CHECK(menu_get_value(&m, 1, 1) == 0);
    menu_open(&m);
    menu_switch_tab(&m, 1);
    menu_change_value(&m, 1);                                // the last option wraps to the first
    CHECK(menu_get_value(&m, 1, 0) == 0);
    menu_change_value(&m, -1);
    CHECK(menu_get_value(&m, 1, 0) == MENU_MAX_OPTIONS - 1);
}

// --- D40: tabs without an enabled item ---

// The cursor rule: no cursor exactly while no item is enabled, else on one of
// the tab's items; the scroll window inside the list
static bool tab_consistent(const MenuTab *t) {
    bool any = false;
    for (int i = 0; i < t->item_count; i++) any |= !t->items[i].disabled;
    int max_scroll = t->item_count > MENU_VISIBLE_ITEMS ? t->item_count - MENU_VISIBLE_ITEMS : 0;
    bool cursor_ok = any ? (t->cursor >= 0 && t->cursor < t->item_count)
                         : t->cursor == MENU_NO_CURSOR;
    return cursor_ok && t->scroll_offset >= 0 && t->scroll_offset <= max_scroll;
}

// Navigation and value changes on the shown tab, which must change nothing
static void poke(Menu *m) {
    menu_move_cursor(m, 1);
    menu_move_cursor(m, -1);
    menu_change_value(m, 1);
    menu_change_value(m, -1);
    UiInput in = { .up = true, .down = true, .left = true, .right = true };
    menu_update(m, &in);
}

// Opened straight onto a long tab (it scrolls) whose items are all disabled
static void test_menu_all_disabled_open(void) {
    Menu m, before;
    build(&m, 10);
    for (int i = 0; i < 10; i++) menu_item_set_disabled(&m, 0, i, true);
    menu_open(&m);
    CHECK(m.active_tab == 0);
    CHECK(m.tabs[0].cursor == MENU_NO_CURSOR);
    CHECK(m.tabs[0].scroll_offset == 0);
    CHECK(tab_consistent(&m.tabs[0]));

    memcpy(&before, &m, sizeof(m));
    poke(&m);
    CHECK(memcmp(&before, &m, sizeof(m)) == 0);    // nothing moved, nothing changed

    // Re-enabled: the cursor comes back on that item, and it works again
    menu_item_set_disabled(&m, 0, 8, false);
    CHECK(m.tabs[0].cursor == 8);
    CHECK(m.tabs[0].scroll_offset == 8 - MENU_VISIBLE_ITEMS + 1);   // scrolled to show it
    menu_change_value(&m, 1);
    CHECK(menu_get_value(&m, 0, 8) == 1);
    menu_move_cursor(&m, 1);
    CHECK(m.tabs[0].cursor == 9);                  // disabled items are visited again

    // Confirm closes and applies: a menu action, it needs no cursor
    menu_item_set_disabled(&m, 0, 8, true);
    CHECK(m.tabs[0].cursor == MENU_NO_CURSOR);
    UiInput in = { .confirm = true };
    menu_update(&m, &in);
    CHECK(!m.is_open && menu_get_value(&m, 0, 8) == 1);
}

// Switched to with L/R; items enabled and disabled while it is shown
static void test_menu_all_disabled_switch(void) {
    Menu m, before;
    build(&m, 3);
    menu_add_item(&m, 1, "Second", opts3, 3, 1);
    menu_item_set_disabled(&m, 1, 0, true);
    menu_item_set_disabled(&m, 1, 1, true);
    menu_open(&m);
    CHECK(m.tabs[0].cursor == 0);
    menu_switch_tab(&m, 1);
    CHECK(m.active_tab == 1);
    CHECK(m.tabs[1].cursor == MENU_NO_CURSOR);
    CHECK(tab_consistent(&m.tabs[1]));

    memcpy(&before, &m, sizeof(m));
    poke(&m);
    CHECK(memcmp(&before, &m, sizeof(m)) == 0);

    menu_item_set_disabled(&m, 1, 1, false);       // the cursor comes back on it
    CHECK(m.tabs[1].cursor == 1);
    menu_change_value(&m, 1);
    CHECK(menu_get_value(&m, 1, 1) == 2);
    menu_move_cursor(&m, 1);
    CHECK(m.tabs[1].cursor == 0);                  // wraps onto disabled item 0 (visited)
    menu_switch_tab(&m, 1);
    menu_switch_tab(&m, -1);
    CHECK(m.tabs[1].cursor == 1);                  // back on the tab: on its enabled item

    menu_item_set_disabled(&m, 1, 1, true);        // the last enabled one goes: no cursor
    CHECK(m.tabs[1].cursor == MENU_NO_CURSOR);
    memcpy(&before, &m, sizeof(m));
    poke(&m);
    CHECK(memcmp(&before, &m, sizeof(m)) == 0);
    menu_switch_tab(&m, -1);                       // the other tab is unaffected
    CHECK(m.active_tab == 0 && m.tabs[0].cursor == 0);
    menu_switch_tab(&m, 1);
    CHECK(m.tabs[1].cursor == MENU_NO_CURSOR);

    menu_close(&m, false);                         // Cancel still reverts
    CHECK(menu_get_value(&m, 1, 1) == 1);

    // The same tab with an item re-enabled while the menu was closed
    menu_item_set_disabled(&m, 1, 0, false);
    menu_open(&m);
    menu_switch_tab(&m, 1);
    CHECK(m.tabs[1].cursor == 0);
}

// A scrolled tab whose items all go while the cursor is low in the list
static void test_menu_all_disabled_scrolled(void) {
    Menu m;
    build(&m, 10);
    menu_open(&m);
    for (int i = 0; i < 9; i++) menu_move_cursor(&m, 1);
    CHECK(m.tabs[0].cursor == 9 && m.tabs[0].scroll_offset == 3);
    for (int i = 0; i < 10; i++) menu_item_set_disabled(&m, 0, i, true);
    CHECK(m.tabs[0].cursor == MENU_NO_CURSOR);
    CHECK(m.tabs[0].scroll_offset == 3);           // the list stays where it was
    CHECK(tab_consistent(&m.tabs[0]));
    menu_item_set_disabled(&m, 0, 1, false);
    CHECK(m.tabs[0].cursor == 1 && m.tabs[0].scroll_offset == 1);

    // An item enabled by writing the struct directly: the next move finds it
    menu_item_set_disabled(&m, 0, 1, true);
    m.tabs[0].items[4].disabled = false;
    menu_move_cursor(&m, -1);
    CHECK(m.tabs[0].cursor == 4);
    CHECK(tab_consistent(&m.tabs[0]));
}

// A tab with no items at all
static void test_menu_empty_tab(void) {
    Menu m, before;
    menu_init(&m, "Test");
    menu_add_tab(&m, "Empty");
    int full = menu_add_tab(&m, "Full");
    menu_add_item(&m, full, "Item", opts3, 3, 0);
    menu_open(&m);
    CHECK(m.tabs[0].item_count == 0);
    CHECK(m.tabs[0].cursor == MENU_NO_CURSOR);
    CHECK(tab_consistent(&m.tabs[0]));

    memcpy(&before, &m, sizeof(m));
    poke(&m);
    CHECK(memcmp(&before, &m, sizeof(m)) == 0);

    menu_switch_tab(&m, 1);
    CHECK(m.tabs[1].cursor == 0);
    menu_switch_tab(&m, 1);
    CHECK(m.active_tab == 0 && m.tabs[0].cursor == MENU_NO_CURSOR);
    menu_add_item(&m, 0, "Late", opts3, 3, 0);     // an item added while shown gets the cursor
    CHECK(m.tabs[0].cursor == 0);
    CHECK(tab_consistent(&m.tabs[0]));
}

// The cursor's own item disabled while others stay enabled: the cursor stays
// on it (a visited disabled item) and the list does not move
static void test_menu_disable_cursor_item(void) {
    Menu m;
    build(&m, 3);
    menu_open(&m);
    menu_move_cursor(&m, 1);
    menu_item_set_disabled(&m, 0, 1, true);
    CHECK(m.tabs[0].cursor == 1 && m.tabs[0].scroll_offset == 0);
    menu_change_value(&m, 1);
    CHECK(menu_get_value(&m, 0, 1) == 0);          // ...and it cannot change

    build(&m, 10);                                 // the same low in a scrolled list
    menu_open(&m);
    for (int i = 0; i < 8; i++) menu_move_cursor(&m, 1);
    CHECK(m.tabs[0].cursor == 8 && m.tabs[0].scroll_offset == 2);
    menu_item_set_disabled(&m, 0, 8, true);
    CHECK(m.tabs[0].cursor == 8 && m.tabs[0].scroll_offset == 2);
}

// Items of a tab that is not shown, disabled while the menu is open (the demo
// greys out Lighting items from an Environ preset): the shown tab keeps its
// cursor and scroll, the other tab's cursor follows the rule
static void test_menu_disable_other_tab(void) {
    Menu m;
    build(&m, 10);
    menu_add_item(&m, 1, "Second", opts3, 3, 0);
    menu_open(&m);
    for (int i = 0; i < 8; i++) menu_move_cursor(&m, 1);
    menu_item_set_disabled(&m, 1, 0, true);
    menu_item_set_disabled(&m, 1, 1, true);
    CHECK(m.active_tab == 0 && m.tabs[0].cursor == 8 && m.tabs[0].scroll_offset == 2);
    CHECK(m.tabs[1].cursor == MENU_NO_CURSOR);
    menu_item_set_disabled(&m, 1, 1, false);
    CHECK(m.tabs[1].cursor == 1);
    CHECK(m.active_tab == 0 && m.tabs[0].cursor == 8 && m.tabs[0].scroll_offset == 2);
    menu_switch_tab(&m, 1);
    CHECK(m.tabs[1].cursor == 1);
}

// Cancel from outside menu_update (the demo's cleanup closes an open menu
// this way): every tab goes back to the snapshot, not just the shown one
static void test_menu_cancel_all_tabs(void) {
    Menu m;
    build(&m, 3);
    menu_open(&m);
    menu_change_value(&m, 1);                      // tab 0 item 0: 0 -> 1
    menu_switch_tab(&m, 1);
    menu_change_value(&m, 1);                      // tab 1 item 0: 2 -> 0
    menu_close(&m, false);
    CHECK(!m.is_open);
    CHECK(menu_get_value(&m, 0, 0) == 0 && menu_get_value(&m, 1, 0) == 2);
}

// Closing a menu that is already closed changes nothing: with apply = false
// it used to revert every item to the snapshot of the last opening, undoing
// values set since (a scripted tour's Scene item switched scenes that way)
static void test_menu_close_closed(void) {
    Menu m;
    build(&m, 3);
    menu_open(&m);
    menu_close(&m, true);                          // snapshot: tab 0 item 0 = 0, tab 1 item 0 = 2
    menu_set_value(&m, 0, 0, 2);                   // set from code while closed
    menu_set_value(&m, 1, 0, 1);
    menu_close(&m, false);
    CHECK(!m.is_open);
    CHECK(menu_get_value(&m, 0, 0) == 2 && menu_get_value(&m, 1, 0) == 1);
    menu_close(&m, true);
    CHECK(!m.is_open && menu_get_value(&m, 0, 0) == 2);
    // An open menu still reverts to its own opening
    menu_open(&m);
    menu_change_value(&m, 1);                      // 2 -> 0
    menu_close(&m, false);
    CHECK(menu_get_value(&m, 0, 0) == 2);
}

// A row inserted above others: they move down with their values, their
// snapshot (Cancel still reverts each to its own) and the cursor's row
static void test_menu_insert(void) {
    Menu m;
    build(&m, 3);                                  // tab 0: Item x3
    menu_set_value(&m, 0, 1, 2);
    menu_open(&m);
    menu_move_cursor(&m, 1);
    menu_move_cursor(&m, 1);                       // on row 2
    menu_change_value(&m, 1);                      // row 2: 0 -> 1 (snapshot 0)
    CHECK(menu_insert_item(&m, 0, 1, "New", opts3, 3, 2) == 1);
    CHECK(m.tabs[0].item_count == 4);
    CHECK(strcmp(m.tabs[0].items[1].label, "New") == 0 && menu_get_value(&m, 0, 1) == 2);
    CHECK(menu_get_value(&m, 0, 2) == 2);          // the old row 1
    CHECK(menu_get_value(&m, 0, 3) == 1);          // the old row 2
    CHECK(m.tabs[0].cursor == 3);                  // still on the old row 2
    CHECK(!m.tabs[0].items[1].disabled && !m.tabs[0].items[1].no_sweep);
    menu_close(&m, false);
    CHECK(menu_get_value(&m, 0, 3) == 0);          // reverted to its own snapshot
    CHECK(menu_get_value(&m, 0, 2) == 2 && menu_get_value(&m, 0, 1) == 2);

    CHECK(menu_insert_item(&m, 0, 0, "Top", opts3, 3, 0) == 0);
    CHECK(menu_insert_item(&m, 0, 5, "Bottom", opts3, 3, 0) == 5);   // = item_count: appends
    CHECK(menu_insert_item(&m, 0, 7, "Past", opts3, 3, 0) == -1);    // past the end
    CHECK(menu_insert_item(&m, 0, -1, "Neg", opts3, 3, 0) == -1);
    CHECK(menu_insert_item(&m, 5, 0, "Tab", opts3, 3, 0) == -1);
    CHECK(strcmp(m.tabs[0].items[5].label, "Bottom") == 0 && m.tabs[0].item_count == 6);
    for (int i = 6; i < MENU_MAX_ITEMS; i++) menu_add_item(&m, 0, "Fill", opts3, 3, 0);
    CHECK(menu_insert_item(&m, 0, 0, "Full", opts3, 3, 0) == -1);
    CHECK(tab_consistent(&m.tabs[0]));
}

// The Menu Sweep flags (src/debug/testbed.c reads them, never labels: F13)
static void test_menu_no_sweep(void) {
    Menu m;
    build(&m, 3);
    CHECK(menu_item_sweepable(&m, 0, 0) && menu_item_sweepable(&m, 1, 0));
    menu_item_set_no_sweep(&m, 0, 1, true);
    CHECK(menu_item_sweepable(&m, 0, 0) && !menu_item_sweepable(&m, 0, 1));
    m.tabs[1].label = "Debug";                     // a label means nothing
    CHECK(menu_item_sweepable(&m, 1, 0));
    menu_tab_set_no_sweep(&m, 1, true);
    m.tabs[1].label = "Renamed";
    CHECK(!menu_item_sweepable(&m, 1, 0));
    menu_tab_set_no_sweep(&m, 1, false);
    CHECK(menu_item_sweepable(&m, 1, 0));
    CHECK(!menu_item_sweepable(&m, 0, 3) && !menu_item_sweepable(&m, 2, 0));   // no such rows
    menu_item_set_no_sweep(&m, 0, 9, true);        // ignored
    menu_tab_set_no_sweep(&m, 4, true);
}

// The event the menu driver reports for a frame (src/ui/menu_driver.c): the
// state before and after the frame's input, as the driver takes them
static bool frame(Menu *m, const UiInput *in, MenuEvent *e) {
    MenuState before = menu_state(m);
    if (in && in->start) menu_close(m, true);         // the driver's own Start
    else if (in)         menu_update(m, in);
    MenuState after = menu_state(m);
    return menu_event(&before, &after, in, e);
}

static void test_menu_events(void) {
    Menu m;
    MenuEvent e = MENU_EVENT_CANCEL;
    build(&m, 3);
    MenuState before = menu_state(&m);
    menu_open(&m);
    MenuState after = menu_state(&m);
    CHECK(menu_event(&before, &after, NULL, &e) && e == MENU_EVENT_OPEN);
    CHECK(after.open && after.tab == 0 && after.cursor == 0 && after.value == 0);

    UiInput none = {0};
    CHECK(!frame(&m, &none, &e));                     // nothing happened
    UiInput down = { .down = true };
    CHECK(frame(&m, &down, &e) && e == MENU_EVENT_MOVE);
    UiInput right = { .right = true };
    CHECK(frame(&m, &right, &e) && e == MENU_EVENT_CHANGE);
    UiInput both = { .down = true, .right = true };   // a move and a change: the move
    CHECK(frame(&m, &both, &e) && e == MENU_EVENT_MOVE);
    UiInput tab = { .next_tab = true };
    CHECK(frame(&m, &tab, &e) && e == MENU_EVENT_MOVE);
    UiInput confirm = { .confirm = true };
    CHECK(frame(&m, &confirm, &e) && e == MENU_EVENT_CONFIRM && !m.is_open);
    CHECK(!frame(&m, &none, &e));                     // closed: nothing

    menu_open(&m);
    UiInput cancel = { .cancel = true };
    CHECK(frame(&m, &cancel, &e) && e == MENU_EVENT_CANCEL && !m.is_open);
    menu_open(&m);
    UiInput start = { .start = true };
    CHECK(frame(&m, &start, &e) && e == MENU_EVENT_CLOSE && !m.is_open);

    // A tab without a cursor: no value, and a disabled item does not change
    build(&m, 2);
    menu_item_set_disabled(&m, 0, 0, true);
    menu_item_set_disabled(&m, 0, 1, true);
    menu_open(&m);
    CHECK(menu_state(&m).cursor == MENU_NO_CURSOR && menu_state(&m).value == -1);
    CHECK(!frame(&m, &right, &e));
    CHECK(menu_event(&before, &before, NULL, NULL) == false);   // closed before and after
}

void run_menu_tests(void) {
    RUN_TEST(test_menu_cursor);
    RUN_TEST(test_menu_scroll);
    RUN_TEST(test_menu_values_and_tabs);
    RUN_TEST(test_menu_update);
    RUN_TEST(test_menu_revert);
    RUN_TEST(test_menu_limits);
    RUN_TEST(test_menu_all_disabled_open);
    RUN_TEST(test_menu_all_disabled_switch);
    RUN_TEST(test_menu_all_disabled_scrolled);
    RUN_TEST(test_menu_empty_tab);
    RUN_TEST(test_menu_disable_cursor_item);
    RUN_TEST(test_menu_disable_other_tab);
    RUN_TEST(test_menu_cancel_all_tabs);
    RUN_TEST(test_menu_close_closed);
    RUN_TEST(test_menu_insert);
    RUN_TEST(test_menu_no_sweep);
    RUN_TEST(test_menu_events);
}

#include "test.h"
#include "debug/debug_menu.h"
#include "ui/settings.h"
#include "input/action.h"
#include <string.h>

// The Debug tab's rows (src/debug/debug_menu_items.c): the engine's items,
// the Scene item and the items a game registers, where each lands, and how
// scene requests and one-shot items reach the game; the Menu Sweep flags
// (ROADMAP_v2 §7.8 F2, F13). The game here is the test's own, not the demo.

static Menu menu;

static const char *const scene_names[] = {"Title", "Field", "Battle"};
static const char *const level_options[] = {"1", "2", "3"};
static const char *const go_options[] = {"---", "Go!"};

// One option tab of the test's own before the Debug tab, as a game would have
static const char *const opt_names[] = {"Off", "On"};
static const bool opt_values[] = {false, true};
static const SettingDef opt_defs[] = {
    { 0, "Music", opt_names, 2, 0, SETTING_TYPE_BOOL, opt_values, 2, 0 },
};
static const char *const opt_tabs[] = {"Game"};
static const SettingsTable opt_table = { .options = opt_defs, .count = 1, .tabs = opt_tabs, .tab_count = 1 };

// The Debug tab under another label than "Debug": nothing finds it by name
static int build(void) {
    menu_init(&menu, "Test");
    settings_init(&menu, &opt_table);
    int tab = menu_add_tab(&menu, "Tools");
    debug_menu_init(&menu, tab);
    return tab;
}

static const char *row_label(int tab, int row) {
    return menu.tabs[tab].items[row].label;
}

static void done(void) {
    action_pop_context(0, &action_ctx_debug);      // debug_menu_init pushed it
}

// Without scenes or game items: the engine's nine, in order
static void test_debug_engine_rows(void) {
    int tab = build();
    CHECK(debug_menu_menu() == &menu && debug_menu_tab() == tab);
    CHECK(menu.tabs[tab].item_count == DBG_ITEM_COUNT - 1);
    CHECK(debug_menu_item_row(DBG_ITEM_SCENE) == -1);
    CHECK(debug_menu_item_row(DBG_ITEM_RESET_PEAKS) == 4);
    CHECK(debug_menu_item_row(DBG_ITEM_RDP_LOG) == 5);
    CHECK(strcmp(row_label(tab, 8), "Menu Sweep") == 0);
    CHECK(action_has_context(0, &action_ctx_debug));
    debug_menu_poll_items();
    CHECK(debug_consume_scene_request() == -1);
    debug_menu_set_item(DBG_ITEM_SCENE, 1);                  // absent: ignored
    CHECK(debug_menu_item_value(DBG_ITEM_SCENE) == 0);
    debug_menu_set_item(DBG_ITEM_OVERLAY, OVERLAY_INPUT);
    CHECK(debug_menu_item_value(DBG_ITEM_OVERLAY) == OVERLAY_INPUT);
    CHECK(strcmp(debug_overlay_page_name(OVERLAY_INPUT), "Input") == 0);
    CHECK(strcmp(debug_overlay_page_name(OVERLAY_PAGE_COUNT), "?") == 0);
    done();
}

// The demo's layout made by another game: the Scene item after Reset Peaks,
// the game's items in one block right after it, in registration order; values
// set before an insertion stay with their rows
static void test_debug_registered_rows(void) {
    int tab = build();
    debug_menu_set_item(DBG_ITEM_OVERLAY, OVERLAY_MEMORY);
    debug_menu_set_item(DBG_ITEM_RDP_LOG, 1);
    debug_menu_set_scenes(scene_names, 3, 2);
    DebugGameItem level = debug_menu_add_game_item("Level", level_options, 3, 1);
    DebugGameItem spawn = debug_menu_add_game_item("Spawn", go_options, 2, 0);
    CHECK(spawn >= 0 && level >= 0 && spawn != level);
    CHECK(menu.tabs[tab].item_count == MENU_MAX_ITEMS);      // full, as the demo's
    static const char *const expect[MENU_MAX_ITEMS] = {
        "Overlay", "Profiler", "RDP Check", "Dump CSV", "Reset Peaks", "Scene", "Level", "Spawn",
        "RDP Log", "Crash Test", "Reset Soak", "Menu Sweep",
    };
    for (int r = 0; r < MENU_MAX_ITEMS; r++) CHECK(strcmp(row_label(tab, r), expect[r]) == 0);
    CHECK(debug_menu_item_row(DBG_ITEM_SCENE) == 5);
    CHECK(debug_menu_item_row(DBG_ITEM_RDP_LOG) == 8);
    CHECK(debug_menu_item_row(DBG_ITEM_MENU_SWEEP) == 11);
    CHECK(debug_menu_item_value(DBG_ITEM_OVERLAY) == OVERLAY_MEMORY);
    CHECK(debug_menu_item_value(DBG_ITEM_RDP_LOG) == 1);     // moved down with its row
    CHECK(debug_menu_item_value(DBG_ITEM_SCENE) == 2);       // the active scene
    CHECK(debug_menu_game_item_value(level) == 1);
    CHECK(menu.tabs[tab].items[5].option_count == 3 && strcmp(menu.tabs[tab].items[5].options[1], "Field") == 0);

    debug_menu_game_item_set_value(level, 2);
    CHECK(debug_menu_game_item_value(level) == 2 && menu.tabs[tab].items[6].selected == 2);
    debug_menu_game_item_set_disabled(spawn, true);
    CHECK(menu.tabs[tab].items[7].disabled);
    debug_menu_game_item_set_disabled(spawn, false);
    CHECK(!menu.tabs[tab].items[7].disabled);
    CHECK(debug_menu_game_item_value(-1) == 0 && debug_menu_game_item_value(7) == 0);   // no such items

    // Full: one more returns -1 (logged) and changes nothing
    CHECK(debug_menu_add_game_item("More", go_options, 2, 0) == -1);
    CHECK(menu.tabs[tab].item_count == MENU_MAX_ITEMS);
    CHECK(strcmp(row_label(tab, 11), "Menu Sweep") == 0 && debug_menu_item_row(DBG_ITEM_MENU_SWEEP) == 11);
    done();
}

// Without scenes, the game's items go at the end, and three fit
static void test_debug_game_items_only(void) {
    int tab = build();
    DebugGameItem a = debug_menu_add_game_item("A", go_options, 2, 0);
    DebugGameItem b = debug_menu_add_game_item("B", go_options, 2, 0);
    DebugGameItem c = debug_menu_add_game_item("C", go_options, 2, 0);
    CHECK(a >= 0 && b >= 0 && c >= 0);
    CHECK(strcmp(row_label(tab, 8), "Menu Sweep") == 0);
    CHECK(strcmp(row_label(tab, 9), "A") == 0 && strcmp(row_label(tab, 10), "B") == 0 &&
          strcmp(row_label(tab, 11), "C") == 0);
    CHECK(debug_menu_item_row(DBG_ITEM_SCENE) == -1);
    CHECK(debug_menu_add_game_item("D", go_options, 2, 0) == -1);   // past the tab's limit
    CHECK(debug_menu_game_item_value(c) == 0);
    done();
}

// The Scene item: a change confirmed with the menu closed is one request; the
// game's own switch is none
static void test_debug_scene_requests(void) {
    build();
    debug_menu_set_scenes(scene_names, 3, 0);
    debug_menu_poll_items();
    CHECK(debug_consume_scene_request() == -1);

    debug_menu_set_item(DBG_ITEM_SCENE, 2);
    debug_menu_poll_items();
    CHECK(debug_consume_scene_request() == 2);
    CHECK(debug_consume_scene_request() == -1);              // once
    debug_menu_poll_items();
    CHECK(debug_consume_scene_request() == -1);

    debug_menu_set_active_scene(1);                          // the game switched by itself
    CHECK(debug_menu_item_value(DBG_ITEM_SCENE) == 1);
    debug_menu_poll_items();
    CHECK(debug_consume_scene_request() == -1);

    menu_open(&menu);                                        // chosen in the open menu...
    debug_menu_set_item(DBG_ITEM_SCENE, 0);
    debug_menu_poll_items();
    CHECK(debug_consume_scene_request() == -1);
    menu_close(&menu, true);                                 // ...a request once it closes
    debug_menu_poll_items();
    CHECK(debug_consume_scene_request() == 0);

    menu_open(&menu);                                        // Cancel: no request
    debug_menu_set_item(DBG_ITEM_SCENE, 2);
    menu_close(&menu, false);
    debug_menu_poll_items();
    CHECK(debug_consume_scene_request() == -1);
    done();
}

// A "--- / Go!" item fires once, the frame after the menu closed on it, and
// goes back to "---"; nothing fires while the menu is open or after the game
// put it back
static void test_debug_fired(void) {
    build();
    DebugGameItem go = debug_menu_add_game_item("Go", go_options, 2, 0);
    DebugGameItem level = debug_menu_add_game_item("Level", level_options, 3, 1);
    debug_menu_poll_items();
    CHECK(!debug_menu_game_item_fired(go));

    debug_menu_game_item_set_value(go, 1);
    CHECK(!debug_menu_game_item_fired(go));                  // not before the Debug tab saw it
    debug_menu_poll_items();
    CHECK(debug_menu_game_item_fired(go));
    CHECK(debug_menu_game_item_value(go) == 0);
    CHECK(!debug_menu_game_item_fired(go));

    menu_open(&menu);
    debug_menu_game_item_set_value(go, 1);
    debug_menu_poll_items();
    CHECK(!debug_menu_game_item_fired(go));                  // the menu is open
    menu_close(&menu, true);
    CHECK(!debug_menu_game_item_fired(go));
    debug_menu_poll_items();
    CHECK(debug_menu_game_item_fired(go));

    // Set in the menu as a player would, then Cancel: reverted, nothing fires
    menu_open(&menu);
    menu.active_tab = debug_menu_tab();
    menu.tabs[menu.active_tab].cursor = DBG_ITEM_COUNT - 1;  // without scenes: the first row after the engine's
    CHECK(strcmp(row_label(menu.active_tab, menu.tabs[menu.active_tab].cursor), "Go") == 0);
    menu_change_value(&menu, 1);
    CHECK(debug_menu_game_item_value(go) == 1);
    menu_close(&menu, false);
    CHECK(debug_menu_game_item_value(go) == 0);
    debug_menu_poll_items();
    CHECK(!debug_menu_game_item_fired(go));

    debug_menu_game_item_set_value(go, 1);
    debug_menu_poll_items();
    debug_menu_game_item_set_value(go, 0);                   // put back by the game (a scene's cleanup)
    CHECK(!debug_menu_game_item_fired(go));
    debug_menu_poll_items();
    CHECK(!debug_menu_game_item_fired(go));

    CHECK(debug_menu_game_item_value(level) == 1);           // a plain item is just a value
    debug_menu_poll_items();
    CHECK(debug_menu_game_item_value(level) == 1);
    done();
}

// F13: Menu Sweep skips the Debug tab by its flag, whatever its label; the
// game's option tab is swept
static void test_debug_no_sweep(void) {
    int tab = build();
    debug_menu_set_scenes(scene_names, 3, 0);
    debug_menu_add_game_item("Spawn", go_options, 2, 0);
    CHECK(strcmp(menu.tabs[tab].label, "Tools") == 0);
    CHECK(menu.tabs[tab].no_sweep);
    for (int r = 0; r < menu.tabs[tab].item_count; r++) CHECK(!menu_item_sweepable(&menu, tab, r));
    CHECK(menu_item_sweepable(&menu, 0, 0));                 // Music
    done();
}

void run_debug_menu_tests(void) {
    RUN_TEST(test_debug_engine_rows);
    RUN_TEST(test_debug_registered_rows);
    RUN_TEST(test_debug_game_items_only);
    RUN_TEST(test_debug_scene_requests);
    RUN_TEST(test_debug_fired);
    RUN_TEST(test_debug_no_sweep);
}

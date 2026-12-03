#include "debug_menu.h"
#include "engine_debug.h"
#include "../input/action.h"
#include "../engine/util.h"

// The Debug tab's rows (debug_menu.h): the engine's items, the Scene item and
// the game's items, where each sits and what the game registered. Pure menu
// work, host-tested (tests/host/test_debug_menu.c); debug_menu.c applies the
// engine's items every frame.

static const char *const overlay_options[] = {"Off", "Stats", "Profiler", "Memory", "Frame", "RSP", "Input"};
static const char *const on_off_options[]  = {"On", "Off"};
static const char *const off_on_options[]  = {"Off", "On"};
static const char *const dump_options[]    = {"---", "Dump!"};
static const char *const reset_options[]   = {"---", "Reset!"};
static const char *const run_options[]     = {"---", "Run!"};
static const char *const capture_options[] = {"---", "Capture!"};
static const char *const crash_options[]   = {"---", "Assert!"};

_Static_assert(ARRAY_LEN(overlay_options) == OVERLAY_PAGE_COUNT, "overlay_options must match OverlayPage");

// The engine's items in row order (the Scene item is added by
// debug_menu_set_scenes, after Reset Peaks)
static const struct {
    DebugMenuItem      item;
    const char        *label;
    const char *const *options;
    int                count;
    int                initial;
} engine_items[] = {
    { DBG_ITEM_OVERLAY,     "Overlay",     overlay_options, ARRAY_LEN(overlay_options), OVERLAY_OFF },
    { DBG_ITEM_PROFILER,    "Profiler",    on_off_options,  ARRAY_LEN(on_off_options),  0 },
    { DBG_ITEM_RDP_CHECK,   "RDP Check",   off_on_options,  ARRAY_LEN(off_on_options),  0 },
    { DBG_ITEM_DUMP_CSV,    "Dump CSV",    dump_options,    ARRAY_LEN(dump_options),    0 },
    { DBG_ITEM_RESET_PEAKS, "Reset Peaks", reset_options,   ARRAY_LEN(reset_options),   0 },
    { DBG_ITEM_RDP_LOG,     "RDP Log",     capture_options, ARRAY_LEN(capture_options), 0 },
    { DBG_ITEM_CRASH_TEST,  "Crash Test",  crash_options,   ARRAY_LEN(crash_options),   0 },
    { DBG_ITEM_RESET_SOAK,  "Reset Soak",  run_options,     ARRAY_LEN(run_options),     0 },
    { DBG_ITEM_MENU_SWEEP,  "Menu Sweep",  run_options,     ARRAY_LEN(run_options),     0 },
};
_Static_assert(ARRAY_LEN(engine_items) == DBG_ITEM_COUNT - 1, "every DebugMenuItem but the Scene item");
_Static_assert(DBG_ITEM_COUNT <= MENU_MAX_ITEMS, "the Debug tab holds every DebugMenuItem");

static Menu *dbg_menu = NULL;
static int   dbg_tab  = -1;

static int8_t engine_row[DBG_ITEM_COUNT] = { [0 ... DBG_ITEM_COUNT - 1] = -1 };   // -1: not in the tab
static int    block_end = -1;                    // with a Scene item: the row after it and the game's items

static const char *const *scene_names;
static int    scene_count;
static int    active_scene;                      // the scene the Scene item last stood on
static int    requested_scene = -1;

static int8_t game_row[MENU_MAX_ITEMS];          // by DebugGameItem
static bool   game_armed[MENU_MAX_ITEMS];        // on a choice other than the first at the last poll
static int    game_count;

// A row inserted at `row`: every row from there moves down. -1 when the tab
// is full (menu_insert_item logs MENU_MAX_ITEMS)
static int insert_row(int row, const char *label, const char *const *options, int count, int initial) {
    assertf(!dbg_menu->is_open, "debug menu: items are added while the menu is closed");
    int r = menu_insert_item(dbg_menu, dbg_tab, row, label, options, count, initial);
    if (r < 0) return -1;
    for (int i = 0; i < DBG_ITEM_COUNT; i++)
        if (engine_row[i] >= r) engine_row[i]++;
    for (int g = 0; g < game_count; g++)
        if (game_row[g] >= r) game_row[g]++;
    if (block_end >= r) block_end++;
    return r;
}

void debug_menu_init(Menu *menu, int tab) {
    bool ok = menu && tab >= 0 && tab < menu->tab_count;
    assertf(ok, "debug_menu_init: tab %d of a menu with %d tabs (menu_add_tab() returns -1 past MENU_MAX_TABS, %d)",
            tab, menu ? menu->tab_count : 0, MENU_MAX_TABS);
    if (!ok) return;
    dbg_menu = menu;
    dbg_tab  = tab;
    game_count = 0;
    block_end = -1;
    scene_names = NULL;
    scene_count = 0;
    active_scene = 0;
    requested_scene = -1;
    for (int i = 0; i < DBG_ITEM_COUNT; i++) engine_row[i] = -1;

    for (int i = 0; i < (int)ARRAY_LEN(engine_items); i++) {
        int r = menu_add_item(menu, tab, engine_items[i].label, engine_items[i].options,
                              engine_items[i].count, engine_items[i].initial);
        assertf(r >= 0, "debug_menu_init: no room for %s: give the Debug tab a tab of its own", engine_items[i].label);
        engine_row[engine_items[i].item] = (int8_t)r;
    }

    // Its tools would run (Crash Test asserts), and its Scene item switch scenes
    menu_tab_set_no_sweep(menu, tab, true);

    // D-Up / D-Down shortcuts for player 1, below every game context
    action_push_context(0, &action_ctx_debug);

#if !ENGINE_DEBUG
    // Validator and profiler are compiled out of release builds
    menu_item_set_disabled(menu, tab, engine_row[DBG_ITEM_RDP_CHECK], true);
    menu_item_set_disabled(menu, tab, engine_row[DBG_ITEM_PROFILER], true);
    menu_item_set_disabled(menu, tab, engine_row[DBG_ITEM_RDP_LOG], true);
    menu_item_set_disabled(menu, tab, engine_row[DBG_ITEM_CRASH_TEST], true);
#endif
}

Menu *debug_menu_menu(void) { return dbg_menu; }
int   debug_menu_tab(void)  { return dbg_tab; }

const char *debug_overlay_page_name(OverlayPage page) {
    if (page < 0 || page >= OVERLAY_PAGE_COUNT) return "?";
    return overlay_options[page];
}

int debug_menu_item_row(DebugMenuItem item) {
    return (item >= 0 && item < DBG_ITEM_COUNT && dbg_menu) ? engine_row[item] : -1;
}

int debug_menu_item_value(DebugMenuItem item) {
    int r = debug_menu_item_row(item);
    return r >= 0 ? menu_get_value(dbg_menu, dbg_tab, r) : 0;
}

void debug_menu_set_item(DebugMenuItem item, int value) {
    int r = debug_menu_item_row(item);
    if (r >= 0) menu_set_value(dbg_menu, dbg_tab, r, value);
}

// --- The game's scenes ---

void debug_menu_set_scenes(const char *const *names, int count, int active) {
    assertf(dbg_menu, "debug_menu_set_scenes: call debug_menu_init() first");
    if (!dbg_menu) return;
    assertf(engine_row[DBG_ITEM_SCENE] < 0, "debug_menu_set_scenes: the scenes are registered once");
    assertf(game_count == 0, "debug_menu_set_scenes: register the scenes before the game's items "
            "(they go right after the Scene item)");
    assertf(names && count >= 1 && count <= MENU_MAX_OPTIONS,
            "debug_menu_set_scenes: %d scenes, the Scene item holds 1..%d (MENU_MAX_OPTIONS)", count, MENU_MAX_OPTIONS);
    assertf(active >= 0 && active < count, "debug_menu_set_scenes: active scene %d of 0..%d", active, count - 1);
    if (engine_row[DBG_ITEM_SCENE] >= 0 || !names || count < 1) return;
    int r = insert_row(engine_row[DBG_ITEM_RESET_PEAKS] + 1, "Scene", names, count, active);
    if (r < 0) return;
    engine_row[DBG_ITEM_SCENE] = (int8_t)r;
    block_end = r + 1;
    scene_names = names;
    scene_count = count;
    active_scene = active;
    requested_scene = -1;
}

int debug_consume_scene_request(void) {
    int s = requested_scene;
    requested_scene = -1;
    return s;
}

void debug_menu_set_active_scene(int scene) {
    active_scene = scene;
    debug_menu_set_item(DBG_ITEM_SCENE, scene);
}

// --- The game's items ---

DebugGameItem debug_menu_add_game_item(const char *label, const char *const *options, int count, int initial) {
    assertf(dbg_menu, "debug_menu_add_game_item: call debug_menu_init() first");
    if (!dbg_menu) return -1;
    assertf(label && options && count >= 1 && count <= MENU_MAX_OPTIONS,
            "debug_menu_add_game_item(%s): %d choices, an item holds 1..%d (MENU_MAX_OPTIONS)",
            label ? label : "?", count, MENU_MAX_OPTIONS);
    if (!label || !options || count < 1) return -1;
    // One block of the game's items: after the Scene item, else at the end
    int row = block_end >= 0 ? block_end : dbg_menu->tabs[dbg_tab].item_count;
    int r = insert_row(row, label, options, count, initial);
    if (r < 0) return -1;                         // the tab is full: logged by menu_insert_item
    DebugGameItem h = game_count++;
    game_row[h] = (int8_t)r;
    game_armed[h] = false;
    return h;
}

static int game_row_of(DebugGameItem item) {
    return (dbg_menu && item >= 0 && item < game_count) ? game_row[item] : -1;
}

int debug_menu_game_item_value(DebugGameItem item) {
    int r = game_row_of(item);
    return r >= 0 ? menu_get_value(dbg_menu, dbg_tab, r) : 0;
}

void debug_menu_game_item_set_value(DebugGameItem item, int value) {
    int r = game_row_of(item);
    if (r >= 0) menu_set_value(dbg_menu, dbg_tab, r, value);
}

void debug_menu_game_item_set_disabled(DebugGameItem item, bool disabled) {
    int r = game_row_of(item);
    if (r >= 0) menu_item_set_disabled(dbg_menu, dbg_tab, r, disabled);
}

bool debug_menu_game_item_fired(DebugGameItem item) {
    int r = game_row_of(item);
    if (r < 0 || dbg_menu->is_open || !game_armed[item]) return false;
    game_armed[item] = false;
    if (menu_get_value(dbg_menu, dbg_tab, r) == 0) return false;   // put back from code meanwhile
    menu_set_value(dbg_menu, dbg_tab, r, 0);
    ENGINE_LOG("[debug] %s requested\n", dbg_menu->tabs[dbg_tab].items[r].label);
    return true;
}

void debug_menu_poll_items(void) {
    if (!dbg_menu || dbg_menu->is_open) return;    // only what the closed menu confirmed

    if (engine_row[DBG_ITEM_SCENE] >= 0) {
        int scene = debug_menu_item_value(DBG_ITEM_SCENE);
        if (scene != active_scene) {
            active_scene = scene;
            requested_scene = scene;
            ENGINE_LOG("[debug] scene switch requested: %s\n",
                       scene >= 0 && scene < scene_count ? scene_names[scene] : "?");
        }
    }
    for (int g = 0; g < game_count; g++)
        game_armed[g] = menu_get_value(dbg_menu, dbg_tab, game_row[g]) != 0;
}

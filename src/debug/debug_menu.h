#ifndef DEBUG_MENU_H
#define DEBUG_MENU_H

/*
 * The Debug tab: the engine's tooling toggles, a Scene item for the game's
 * scenes, and the game's own items.
 *
 * The game adds a tab to its Start menu and hands it over with
 * debug_menu_init(), which fills it with the engine's items. The game then
 * registers what only it knows: its scenes (debug_menu_set_scenes: the Scene
 * item, whose changes become requests the game turns into scene switches)
 * and items of its own (debug_menu_add_game_item), which it reads through the
 * handle it gets. Rows, top to bottom:
 *
 *   Overlay, Profiler, RDP Check, Dump CSV, Reset Peaks      the engine's
 *   Scene, then the game's items in registration order       once registered
 *   RDP Log, Crash Test, Reset Soak, Menu Sweep              the engine's
 *
 * Without scenes the game's items go at the end. The tab holds
 * MENU_MAX_ITEMS rows (12): the engine's nine, the Scene item and two game
 * items, or three without scenes. Menu Sweep leaves the tab alone.
 *
 * Values are read every frame while the menu is closed, so B (Cancel)
 * reverts changes like any other tab. Shortcuts: the engine's debug context
 * (action_ctx_debug, pushed for player 1 at the bottom of the stack): D-Up
 * cycles overlay pages, D-Down requests a CSV dump, unless a game context or
 * a menu or dialog above it uses the button (docs/INPUT.md).
 * docs/DEBUGGING.md, "The Debug tab".
 */

#include <stdbool.h>
#include "../ui/menu.h"

// The engine's items (their rows: debug_menu_item_row; append new ones at the end)
typedef enum {
    DBG_ITEM_OVERLAY,       // Off / Stats / Profiler / Memory / Frame / RSP / Input
    DBG_ITEM_PROFILER,      // On / Off
    DBG_ITEM_RDP_CHECK,     // Off / On  (debug builds only)
    DBG_ITEM_DUMP_CSV,      // --- / Dump!   (self-resetting)
    DBG_ITEM_RESET_PEAKS,   // --- / Reset!  (self-resetting)
    DBG_ITEM_SCENE,         // the game's scenes (debug_menu_set_scenes); absent until then
    DBG_ITEM_RDP_LOG,       // --- / Capture!  one-frame RDP command log (debug only)
    DBG_ITEM_CRASH_TEST,    // --- / Assert!   trigger assertf() (debug only)
    DBG_ITEM_RESET_SOAK,    // --- / Run!      10 scene resets, heap delta (testbed.h)
    DBG_ITEM_MENU_SWEEP,    // --- / Run!      step every menu option (testbed.h)
    DBG_ITEM_COUNT
} DebugMenuItem;

// Overlay pages (order matches the Overlay item options)
typedef enum {
    OVERLAY_OFF,
    OVERLAY_STATS,
    OVERLAY_PROFILER,
    OVERLAY_MEMORY,
    OVERLAY_FRAMETIME,
    OVERLAY_RSP,
    OVERLAY_INPUT,
    OVERLAY_PAGE_COUNT
} OverlayPage;

// Fills `tab` of `menu` with the engine's items and pushes the debug context
// for player 1. Once, at boot, before any registration below.
void debug_menu_init(Menu *menu, int tab);

// Call once per frame after the scene update (input has been polled): applies
// the engine's items and tracks the Scene item and the game's items.
void debug_menu_update(void);

Menu *debug_menu_menu(void);            // the menu and tab given to debug_menu_init
int   debug_menu_tab(void);             // (NULL / -1 before)

// The engine's items from code, as if chosen in the menu: a change applies at
// the next debug_menu_update() (the tour and the boot options use this)
int  debug_menu_item_value(DebugMenuItem item);
void debug_menu_set_item(DebugMenuItem item, int value);
int  debug_menu_item_row(DebugMenuItem item);    // its row in the tab, -1 when absent

OverlayPage debug_overlay_page(void);
const char *debug_overlay_page_name(OverlayPage page);
bool debug_profiler_enabled(void);
bool debug_rdp_check_enabled(void);

// One-shot requests (return true once, then clear)
bool debug_consume_dump_request(void);
bool debug_consume_reset_peaks_request(void);

// --- The game's scenes ---

// The Scene item: one choice per scene, in the game's order (index = the
// game's scene number), `active` selected. Once, after debug_menu_init() and
// before the game's items; `names` must have static storage. Without it the
// tab has no Scene item.
void debug_menu_set_scenes(const char *const *names, int count, int active);

// A scene chosen in the Debug tab (the menu closed with another scene
// selected): its index, once; -1 when none. The game decides what it means
// (main.c switches to that scene).
int  debug_consume_scene_request(void);

// Tell the Scene item which scene runs (the game switched by itself, e.g.
// after a benchmark ended) without generating a request.
void debug_menu_set_active_scene(int scene);

// --- The game's items ---

typedef int DebugGameItem;              // a handle; -1: not added (the tab is full: logged)

// An item of the game's: `count` choices (`options` with static storage),
// `initial` selected. The game's items form one block right after the Scene
// item, in registration order (at the end of the tab without scenes). Once,
// at boot, after debug_menu_init() and debug_menu_set_scenes(): rows cannot
// be removed, so a scene's own item is registered at boot and enabled by
// the scene.
DebugGameItem debug_menu_add_game_item(const char *label, const char *const *options, int count, int initial);

int  debug_menu_game_item_value(DebugGameItem item);
void debug_menu_game_item_set_value(DebugGameItem item, int value);
void debug_menu_game_item_set_disabled(DebugGameItem item, bool disabled);

// A "--- / Go!" item: true once after the menu closed with it on a choice
// other than the first, which also puts it back to the first and logs
// "[debug] <label> requested". It fires in the frame after the one the menu
// closed in (debug_menu_update tracks it after the scene's update, as for the
// engine's own one-shots); a value set from code fires the same way. Closed
// with Cancel, the menu reverts it: nothing fires.
bool debug_menu_game_item_fired(DebugGameItem item);

// What debug_menu_update() does for the Scene item and the game's items
// (pure; the host tests call it to stand in for a frame)
void debug_menu_poll_items(void);

#endif

# Menu System

A lightweight, reusable tabbed menu system for in-game settings, pause menus, and option screens. Designed to be data-driven: define tabs, items, and options. The system handles navigation, scrolling, disabled items, and cancel/revert.

The menu is split into a **model** (`menu.c`: tabs, items, values, cursor, and what a frame of `UiInput` does to them; host-tested in `tests/host/test_menu.c`) and a **view** (`menu_view.c`: drawing in a `UiStyle`, with cached text). This document covers the model and how to use both; the drawing side is in [UI.md](UI.md).

## Quick Start

```c
#include "ui/menu.h"
#include "ui/menu_view.h"

// Define options (the menu keeps the pointers: use static storage)
static const char *difficulty[] = {"Easy", "Normal", "Hard"};
static const char *sound[] = {"On", "Off"};

// Create menu with tabs
static Menu my_menu;
menu_init(&my_menu, "Options");

int tab_game = menu_add_tab(&my_menu, "Game");
menu_add_item(&my_menu, tab_game, "Difficulty", difficulty, 3, 1);  // default: Normal
menu_add_item(&my_menu, tab_game, "Sound", sound, 2, 0);            // default: On

// In the update (the engine polled the controllers before it):
if (!my_menu.is_open && action_pressed(0, ACT_PAUSE)) {
    menu_open(&my_menu);
    action_push_context(0, &action_ctx_ui);     // the menu takes the pad (modal)
}
if (my_menu.is_open) {
    UiInput ui = action_ui(0);                  // D-pad / stick (repeating), L/R, A/B, Start
    menu_update(&my_menu, &ui);
    if (!my_menu.is_open) action_pop_context(0, &action_ctx_ui);
}

// Once: a view (style + cached text; ~98 KB surface, allocated on first draw)
static MenuView my_view;
menu_view_init(&my_view, &ui_style_debug, true);

// In the draw, after the 3D scene (draws nothing while the menu is closed).
// Optional: release the text cache while the menu is closed (the demo does)
if (my_menu.is_open) menu_draw(&my_menu, &my_view);
else                 menu_view_free(&my_view);   // once per close (keep a flag)

// Read current values (tab index, item index):
int diff = menu_get_value(&my_menu, tab_game, 0);
int snd  = menu_get_value(&my_menu, tab_game, 1);
```

## API Reference

### `menu_init(Menu *menu, const char *title)`

Initialize a menu with a title. Zeroes all state.

### `menu_add_tab(Menu *menu, const char *label)`

Add a tab. Returns the tab index (0-based), or -1 when `MENU_MAX_TABS` (6) tabs exist.

### `menu_add_item(Menu *menu, int tab, const char *label, const char *const *options, int count, int default_idx)`

Add an item to a tab. Returns the item index (0-based within the tab), or -1 if the tab is invalid or already holds `MENU_MAX_ITEMS` (12) items. `count` is clamped to `MENU_MAX_OPTIONS` (24; 16 before Phase 3 S12a, raised for the Debug tab's Bench list, which grows by one option per benchmark kind); the option string pointers are copied, not the strings. Tabs with more than `MENU_VISIBLE_ITEMS` (7) items scroll.

The -1 returns are silent: check them when adding to a nearly full menu.

### `menu_item_set_disabled(Menu *menu, int tab, int item, bool disabled)`

Greys an item out. Its value cannot be changed, but the cursor can move onto it (the label lights up, the value stays grey without arrows), so a long list scrolls to disabled items and shows them. `menu_open()` starts each tab's cursor on its first enabled item.

A tab whose items are all disabled, or that has none, has **no cursor** (`cursor == MENU_NO_CURSOR`, -1; D40, Phase 3 S12b): moving the cursor and changing values do nothing there, the view lights no row and draws no cursor bar, and the list stays at its scroll position (a long tab shows its first rows and the scroll bar). The tab can still be switched away from, and Confirm, Cancel and Start still close the menu, since they act on the whole menu, not on an item. `menu_item_set_disabled()` keeps this live: disabling a tab's last enabled item removes its cursor, and enabling an item on a tab without one puts the cursor on that item (scrolled into view), even while the tab is shown. (Before S12b such a tab left the cursor at -1, and `menu_change_value()` / `menu_switch_tab()` read `items[-1]`.)

### `menu_open(Menu *menu)`

Opens the menu. Takes a snapshot of every item's value (all tabs) for cancel/revert, puts each tab's cursor on its first enabled item (or none) with the list scrolled to the top, and shows the first tab.

### `menu_close(Menu *menu, bool apply)`

Closes the menu. If `apply` is `false`, all item selections revert to the snapshot taken when the menu was opened.

### `menu_update(Menu *menu, const UiInput *in)`

Applies one frame of UI input to the model; call once per frame while the menu is open. `up`/`down` move the cursor, `left`/`right` change the value, `prev_tab`/`next_tab` switch tabs, `confirm` closes and applies, `cancel` closes and reverts. `start` is left to the caller (the demo closes and applies). The menu knows no buttons: `action_ui(player)` fills the `UiInput` from the engine's UI context, whose directions repeat while held ([INPUT.md](INPUT.md)), and scripted input or tests fill it by hand. Since S9 (D12) this replaces reading the joypad directly.

### Model operations

`menu_move_cursor(menu, dir)` (wraps, keeps the cursor in the visible window), `menu_change_value(menu, dir)` (the cursor item; wraps; ignored on disabled items), `menu_switch_tab(menu, dir)` (wraps; the cursor of the new tab moves off a disabled item onto the next enabled one). All three do nothing to a tab without a cursor; `menu_move_cursor()` puts a cursor that lost its item (the struct written directly) back on the first enabled item. `menu_update()` uses them; scripted input (the UI benchmark), the Menu Sweep and tests can call them directly.

### `menu_set_value(Menu *menu, int tab, int item, int value)`

Sets an item's option index (out-of-range values are ignored); it only checks the range and writes. The game's options go through the settings module instead (`settings_set_choice()`, [Settings](#settings)), which tracks changes. The view notices direct writes too.

### `menu_draw(const Menu *menu, MenuView *view)`

Renders the menu when it is open, in the view's style, re-rendering only the text that changed ([UI.md](UI.md)). Call after all 3D geometry and other UI, while the framebuffer is attached. `menu_view_init(view, style, cached)` once; `menu_view_set_style()` restyles; `menu_view_free()` releases the text cache's surface (safe while a frame records, and right before the menu opens again). The view stays usable after `menu_view_free()`: the next `menu_draw()` allocates a new surface and renders all of the tab's text, as on the first open.

### `menu_get_value(const Menu *menu, int tab, int item_index)`

Returns the selected option index of an item (0 for an invalid tab or item). Safe to call whether the menu is open or closed.

## Data Structures

```c
#define MENU_MAX_TABS        6
#define MENU_MAX_ITEMS      12
#define MENU_MAX_OPTIONS    24
#define MENU_VISIBLE_ITEMS   7
#define MENU_NO_CURSOR      -1               // cursor of a tab without an enabled item

typedef struct {
    const char *label;                       // Left column text
    const char *options[MENU_MAX_OPTIONS];   // Cycle-able choices
    int option_count;
    int selected;                            // Current option index
    bool disabled;                           // Greyed out: the cursor stops on it, the value can't change
} MenuItem;

typedef struct {
    const char *label;                       // Tab header text
    MenuItem items[MENU_MAX_ITEMS];
    int item_count;
    int cursor;                              // Highlighted row within tab; MENU_NO_CURSOR
                                             // while no item is enabled (or there are none)
    int scroll_offset;                       // First visible item index
} MenuTab;

typedef struct {
    const char *title;
    MenuTab tabs[MENU_MAX_TABS];
    int tab_count;
    int active_tab;                          // Currently visible tab
    bool is_open;
    int snapshot[MENU_MAX_TABS][MENU_MAX_ITEMS]; // For cancel/revert (all tabs)
} Menu;
```

## Controls

The engine's UI context (`action_ctx_ui`, [INPUT.md](INPUT.md)) maps them; a game can rebind it.

| Input | Action |
|-------|--------|
| Start | Toggle menu open/close (handled by the caller, not `menu_update`) |
| D-pad or stick Up/Down | Move the cursor (wraps; disabled items can be visited but not changed), auto-scrolls when >7 items |
| D-pad or stick Left/Right | Cycle selected option for current item (wraps) |
| (held) | Repeats after 0.3 s, then every 0.1 s |
| L/R Shoulder | Switch between tabs (wraps) |
| A Button | Confirm — close menu, keep all changes (all tabs) |
| B Button | Cancel — close menu, revert to values from when menu was opened (all tabs) |

The stick counts as a direction past half deflection, one direction at a time (4-way). Before S9 the D-pad did not repeat and the stick changed values only. On a tab whose items are all disabled, Up/Down and Left/Right do nothing; L/R, A, B and Start work as everywhere.

## Visual Layout

```
┌──────────────────────────────┐
│          Start Menu          │  Title (white, variable-width font)
│      < [Settings] 1/6 >      │  Active tab and position (yellow)
│──────────────────────────────│  Separator line
│  BG Color    < Light Blue > ▐│  Cursor row (yellow); ▐ scroll bar on tabs with >7 items
│  Debug Text     <  On  >    ▐│  Other rows (grey), disabled rows dark grey without arrows
│  Camera       < Orbital >   ││
│   L/R:Tab  A:OK  B:Cancel    │  Footer hint
└──────────────────────────────┘
```

- Background: semi-transparent black (translucent rectangles: standard mode with the blender, `ui_rect()`), x 30–290 (260 px wide, centred on 320)
- Title at y 50, tab header at y 64, items from y 86
- Row height: 18px, up to 7 rows visible
- Left column (label): x=44
- Right column (value with arrows): starts at x=170, centred in the remaining width
- With a single tab the header is `[Label]` and the footer `A:OK  B:Cancel`
- Scroll bar: a 3 px track beside the rows at the right edge, with a thumb whose height is the visible share (7 / item count) and whose position follows the scroll offset
- All of these values come from the style (`ui_style_debug`); another style can move, recolour or restyle every element ([UI.md](UI.md))

## Rendering Details

Every frame the view draws the panel as a translucent rectangle (standard mode, flat combiner, blender; `rdpq_fill_rectangle` is hardware-safe in any mode), the separator and the scroll bar as rectangles, and the text as one copy-mode blit of its cached layer. Text is re-rendered into the layer only for the slots that changed: a cursor move re-renders two rows, a tab switch the whole panel. The demo times `menu_draw()` in the `menu` profiler slot; Bench = UI measures it ([BENCHMARKS.md](BENCHMARKS.md)).

## Integration in This Engine

The engine has one global menu, `Menu start_menu` in `src/main.c`, with six tabs. `settings_init()` adds the first five, the game's options (Settings, Sound, Lighting, Environ, Controls; `src/ui/settings.c`, see [Settings](#settings) below), and `main.c` adds the Debug tab, whose items `debug_menu_init()` fills ([DEBUGGING.md](DEBUGGING.md)).

Driving it is the scene's job, through the driver the scenes share, `src/scenes/game_menu.c` (until 2026-12-03 this code lived in the demo scene, the only one with the menu). The Showcase, the scene the game boots into, the Legacy scene (the original demo) and, since Phase 3 S12c, the mesh viewer use it, with the same four calls and nothing scene-specific in the driver:

- `game_menu_begin(scope, count)` in the scene's `on_init` sets the scene's **scope**, the options it applies (`settings_set_scope()`; `NULL` for all of them, as the Legacy scene passes): every option outside it is greyed out while the scene runs, on top of what the game greys out itself, and a tab left without an enabled item has no cursor. It also marks every option changed (`settings_invalidate()`), so the scene's first update applies them all, whatever the scene before left behind.
- `game_menu_update(action, may_open)` in `on_update` opens the menu when any player presses the scene's menu action (Start in all three) and pushes the engine's UI context on that player's stack, so only that player drives it. While it is open it calls `menu_update(&start_menu, &ui)` with that player's `action_ui()`, closes it on Start, and pops the context when it closes. It returns whether the menu is open: the scene rests its own controls meanwhile.
- `game_menu_apply_system()` applies the options no scene owns when they change (`settings_take()`): the frame rate limit, the latency mode, rumble, the Sound tab, the UI style, and the display's VI filter and gamma (Phase 3 S11a, [DISPLAY.md](DISPLAY.md)). A scene applies its own options the same way, live while the menu is open: Cancel reverts the menu and so the scene. The Legacy scene applies every option; the Showcase and the mesh viewer offer the system options, Debug Text (their HUD) and Reset Scene, and set everything else with their own buttons (the Showcase its time of day, shading and level tint; the viewer its mesh, light, atmosphere and view).
- `game_menu_draw()`, last in `on_post_draw`, calls `menu_draw(&start_menu, &view)` after the HUD. The view (style and text slots) is created on first use and kept across scene resets; its text cache, a ~98 KB surface, exists only while the menu is open (Phase 3 S12b; ROADMAP_v2 §6.3). The first draw after the menu opens allocates it and renders the tab's text; the first draw after the menu closes, whoever closed it (the player or the tour; Menu Sweep waits while it is open), releases it with `menu_view_free()`, and so does `game_menu_end()` in the scene's cleanup, for the two cases no such draw follows: a reset or scene switch in the frame the menu closed, and a cleanup while the menu is still open (below). Before S12b the demo kept it for the rest of the session once the menu had been opened. See [UI.md](UI.md#menuview) for what the opening frame costs.
- `game_menu_end()`, in the scene's `on_cleanup`, closes a menu that is still open, as Cancel and without a sound (S12b), and clears the scope. Start pressed during a Reset Soak or during the fade-out of a scene switch used to leave the menu open after the reset with no player driving it, a soft lock. Cancel, not Apply, so that the Debug tab's unconfirmed one-shots (Crash Test, Scene, Reset Soak, ...) do not fire; the next `game_menu_begin()` then makes every option count as changed, so the reverted ones are applied again.
- `debug_menu_update()`, called from the engine loop (`engine.c`), applies the Debug tab while the menu is closed. The debug overlay page is hidden while the menu is open.

The benchmark scene has no menu (Start aborts the run). Every scene with the menu is left through Debug → Scene; until S12c the viewer had no menu and Start left it, so its Debug tab (RDP Check, Reset Soak, Overlay, Scene) was out of reach while a mesh was on screen. A new scene that wants the menu makes the same four calls with a scope of its own ([EXTENDING.md](EXTENDING.md#add-a-scene) has the recipe; the viewer's `viewer_options[]` is the shortest example). Debug → Dialog is greyed out unless the running scene enables it (`debug_menu_set_dialog_enabled()`; the Legacy scene does): a request nobody consumes would wait for the next scene that does.

Game code addresses options by `SettingId` (`settings.h`), never by tab and item number; the Debug tab by the `DebugMenuItem` enum (`debug_menu.h`), whose order `debug_menu_init()` follows. Values live in the global menu, so they survive scene switches and Reset Scene.

**Capacity:** all 6 tabs are used; Settings 12 (full since Phase 3 S11a), Sound 3, Lighting 12, Environ 8, Controls 11 (one per remappable demo action) and Debug 12 of 12 items. The settings module asserts the limits at compile time. A seventh tab needs `MENU_MAX_TABS` raised.

## Settings

`src/ui/settings.c/h` holds the game's options (D10: the strings used to live in `main.c` and their meanings in `demo_scene.c`, matched by raw index). Each option is one row of a table: its tab, label, choices, default, and the value each choice stands for, declared side by side:

```c
static const char *const shadow_dark_names[] = {"Light", "Medium", "Dark"};
static const float shadow_dark_values[] = {0.3f, 0.6f, 0.9f};
CHOICE_TABLE(shadow_dark_names, shadow_dark_values);   // same length, <= MENU_MAX_OPTIONS

[SETTING_SHADOW_DARKNESS] = { L, "Shadow Dark", CHOICES(shadow_dark_names), 1,
                              VALUES(SETTING_TYPE_FLOAT, shadow_dark_values) },   // Medium
```

`SettingId` lists the options tab by tab in menu order, so the table, the menu and the code can't drift apart. Static asserts check every choice/value pair, each tab's length and the tab count; `tests/host/test_settings.c` checks the rest (defaults in range, the menu built from the table, the values, change tracking).

- **Values:** `settings_bool()`, `settings_int()`, `settings_float()`, `settings_vec3()`, `settings_color()` return what the selected choice stands for (each asserts the option's type); `settings_choice()` and `settings_choice_name()` give the choice itself. Toggles read the same whatever their choice order ("On/Off" or "Off/On").
- **Changes:** `settings_take(id)` answers whether the choice differs from the one last taken, and takes it; `settings_take_range(first, last)` does that for a group, so one apply covers several options. `settings_invalidate()` marks everything changed: the demo calls it in `demo_init()`, so after boot and after every Reset Scene each option is applied again and the scene matches the menu (D27: the scene used to keep `lighting_init()`'s ambient 0.15 under a menu showing 20 %).
- **From code:** `settings_set_choice()`, `settings_step_choice()` (wraps; the L/R camera shortcuts), `settings_set_bool()`, `settings_set_disabled()`; `settings_trigger()` fires an action option ("---" / "Reset!") once and puts it back.
- **Generated rows:** the Controls tab is built from the demo's actions (`src/scenes/demo_controls.c`): one option per remappable action (`DEMO_REMAP_FIRST` on), labelled with its name, its choices the 13 N64 buttons other than Start (`pad_button_name()`), its value the `PadButton`, its default the action's default button. The demo remaps player 1's context when an option changes:

```c
for (int a = DEMO_REMAP_FIRST; a < DEMO_REMAP_FIRST + DEMO_REMAP_COUNT; a++) {
    if (settings_take(SETTING_BINDING(a)))
        action_context_set_button(&demo_ctx[0], (ActionId)a, 0, (PadButton)settings_int(SETTING_BINDING(a)));
}
```

- **Settings tab, S9:** Latency (Classic / Low / Lowest: input sync and frame pacing, [ENGINE.md](ENGINE.md#input-and-latency-s9)) and Rumble (On / Off).
## Extending the Menu

A new game option is a new `SettingId`, its choices and values, and a table row in `settings.c`, then code that applies it when it changes. The Debug tab has its own recipe. Both are in [EXTENDING.md](EXTENDING.md).

### Multiple menus

Create separate `Menu` structs for different screens:

```c
static Menu pause_menu;
static Menu options_menu;
static Menu inventory_menu;
```

Each menu is independent: open, close, update and draw one at a time. `settings_init()` fills the first menu it is given; another menu is built with `menu_add_tab()` / `menu_add_item()` and read with `menu_get_value()`, which returns the selected choice's index.

## Source Files

| File | Purpose |
|------|---------|
| [src/ui/menu.h](../src/ui/menu.h) | Data structures and API declarations |
| [src/ui/menu.c](../src/ui/menu.c) | Model: building, open/close, cursor, values, UI input |
| [src/ui/ui_input.h](../src/ui/ui_input.h) | `UiInput`: one frame of UI input |
| [src/ui/settings.h](../src/ui/settings.h), [src/ui/settings.c](../src/ui/settings.c) | The game's options: the table, typed values, change tracking |
| [src/ui/menu_view.h](../src/ui/menu_view.h), [src/ui/menu_view.c](../src/ui/menu_view.c) | View: drawing in a style with cached text ([UI.md](UI.md)) |
| [tests/host/test_menu.c](../tests/host/test_menu.c) | Host tests of the model |
| [src/main.c](../src/main.c) | Creates the global start menu: `settings_init()`, then the Debug tab |
| [src/scenes/demo_scene.c](../src/scenes/demo_scene.c) | Opens, updates, draws the menu and applies its values |
| [src/debug/debug_menu.c](../src/debug/debug_menu.c) | Debug tab items and how they apply |

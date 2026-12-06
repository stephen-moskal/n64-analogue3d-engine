# Menu System

A lightweight, reusable tabbed menu system for in-game settings, pause menus, and option screens. Designed to be data-driven: define tabs, items, and options. The system handles navigation, scrolling, disabled items, and cancel/revert.

The menu is split into a **model** (`menu.c`: tabs, items, values, cursor, and what a frame of `UiInput` does to them; host-tested in `tests/host/test_menu.c`) and a **view** (`menu_view.c`: drawing in a `UiStyle`, with cached text). On top of them the engine has three parts a game's Start menu is made of, each fed with the game's data: the **settings module** (`settings.c`: menu tabs built from the game's table of options, read by id; [Settings](#settings)), the **menu driver** (`menu_driver.c`: the Start menu in a scene; [Integration in This Engine](#integration-in-this-engine)) and the **Debug tab** (`src/debug/debug_menu.h`; [The Debug tab](#the-debug-tab)). This document covers the model, those three parts and what the demo supplies to them ([Engine and game](#engine-and-game-who-supplies-what)); the drawing side is in [UI.md](UI.md).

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

### `menu_insert_item(Menu *menu, int tab, int index, const char *label, const char *const *options, int count, int default_idx)`

Like `menu_add_item()`, at row `index` (0 to the tab's item count; the count appends). The rows from there move down one with their values, their snapshot (an open menu still reverts each to its own) and the cursor if it was on one of them. Returns `index`, or -1 for a full tab, an invalid tab or an index out of range. The Debug tab places the game's Scene item and items with it. A full tab or menu also logs the limit it reached (`MENU_MAX_ITEMS`, `MENU_MAX_TABS`).

### `menu_item_set_disabled(Menu *menu, int tab, int item, bool disabled)`

Greys an item out. Its value cannot be changed, but the cursor can move onto it (the label lights up, the value stays grey without arrows), so a long list scrolls to disabled items and shows them. `menu_open()` starts each tab's cursor on its first enabled item.

A tab whose items are all disabled, or that has none, has **no cursor** (`cursor == MENU_NO_CURSOR`, -1; D40, Phase 3 S12b): moving the cursor and changing values do nothing there, the view lights no row and draws no cursor bar, and the list stays at its scroll position (a long tab shows its first rows and the scroll bar). The tab can still be switched away from, and Confirm, Cancel and Start still close the menu, since they act on the whole menu, not on an item. `menu_item_set_disabled()` keeps this live: disabling a tab's last enabled item removes its cursor, and enabling an item on a tab without one puts the cursor on that item (scrolled into view), even while the tab is shown. (Before S12b such a tab left the cursor at -1, and `menu_change_value()` / `menu_switch_tab()` read `items[-1]`.)

### `menu_open(Menu *menu)`

Opens the menu. Takes a snapshot of every item's value (all tabs) for cancel/revert, puts each tab's cursor on its first enabled item (or none) with the list scrolled to the top, and shows the first tab.

### `menu_close(Menu *menu, bool apply)`

Closes the menu. If `apply` is `false`, all item selections revert to the snapshot taken when the menu was opened.

### `menu_update(Menu *menu, const UiInput *in)`

Applies one frame of UI input to the model; call once per frame while the menu is open. `up`/`down` move the cursor, `left`/`right` change the value, `prev_tab`/`next_tab` switch tabs, `confirm` closes and applies, `cancel` closes and reverts. `start` is left to the caller (the menu driver closes and applies). The menu knows no buttons: `action_ui(player)` fills the `UiInput` from the engine's UI context, whose directions repeat while held ([INPUT.md](INPUT.md)), and scripted input or tests fill it by hand. Since S9 (D12) this replaces reading the joypad directly.

### Model operations

`menu_move_cursor(menu, dir)` (wraps, keeps the cursor in the visible window), `menu_change_value(menu, dir)` (the cursor item; wraps; ignored on disabled items), `menu_switch_tab(menu, dir)` (wraps; the cursor of the new tab moves off a disabled item onto the next enabled one). All three do nothing to a tab without a cursor; `menu_move_cursor()` puts a cursor that lost its item (the struct written directly) back on the first enabled item. `menu_update()` uses them; scripted input (the UI benchmark), the Menu Sweep and tests can call them directly.

### `menu_set_value(Menu *menu, int tab, int item, int value)`

Sets an item's option index (out-of-range values are ignored); it only checks the range and writes. The game's options go through the settings module instead (`settings_set_choice()`, [Settings](#settings)), which tracks changes. The view notices direct writes too.

### `menu_draw(const Menu *menu, MenuView *view)`

Renders the menu when it is open, in the view's style, re-rendering only the text that changed ([UI.md](UI.md)). Call after all 3D geometry and other UI, while the framebuffer is attached. `menu_view_init(view, style, cached)` once; `menu_view_set_style()` restyles; `menu_view_free()` releases the text cache's surface (safe while a frame records, and right before the menu opens again). The view stays usable after `menu_view_free()`: the next `menu_draw()` allocates a new surface and renders all of the tab's text, as on the first open.

### `menu_get_value(const Menu *menu, int tab, int item_index)`

Returns the selected option index of an item (0 for an invalid tab or item). Safe to call whether the menu is open or closed.

### `menu_state()`, `menu_event()`

What a frame did to a menu, as an event: `MenuState menu_state(menu)` before and after the frame's input, then `menu_event(&before, &after, in, &event)` answers `MENU_EVENT_OPEN`, `MOVE` (cursor or tab), `CHANGE` (the value under the cursor), `CLOSE` (Start), `CONFIRM` or `CANCEL`, at most one (a move wins over a change), or false for none. Pure; the menu driver reports it to the game's callback, and `tests/host/test_menu.c` checks each case.

### `menu_tab_set_no_sweep()`, `menu_item_set_no_sweep()`, `menu_item_sweepable()`

`menu_tab_set_no_sweep(menu, tab, on)` and `menu_item_set_no_sweep(menu, tab, item, on)` mark a tab or an item that Menu Sweep must leave alone; `menu_item_sweepable(menu, tab, item)` is what the sweep asks (false for a marked tab or item, and for one that does not exist). A new item is swept. See [Menu Sweep flags](#menu-sweep-flags).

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
    bool no_sweep;                           // Menu Sweep leaves it alone
} MenuItem;

typedef struct {
    const char *label;                       // Tab header text
    MenuItem items[MENU_MAX_ITEMS];
    int item_count;
    int cursor;                              // Highlighted row within tab; MENU_NO_CURSOR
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

Every frame the view draws the panel as a translucent rectangle (standard mode, flat combiner, blender; `rdpq_fill_rectangle` is hardware-safe in any mode), the separator and the scroll bar as rectangles, and the text as one copy-mode blit of its cached layer. Text is re-rendered into the layer only for the slots that changed: a cursor move re-renders two rows, a tab switch the whole panel. The menu driver times `menu_draw()` in the `menu` profiler slot; Bench = UI measures it ([BENCHMARKS.md](BENCHMARKS.md)).


## Engine and game: who supplies what

The engine holds the mechanisms; a game supplies the data. Nothing under `src/ui/` or `src/debug/` knows the demo's options, scenes, items or sounds (Wave 5 WC5, ROADMAP_v2 §7.8 F1, F2, F13, F35, F36), and `tools/check_boundary.sh` fails CI when an engine directory includes `scenes/` or uses a symbol only the game defines.

| Part | The engine (mechanism) | The game supplies | The demo's file |
|---|---|---|---|
| Options | `src/ui/settings.c`: builds the tabs from a table, typed values by id, change tracking, scope, Controls rows and remapping | a `SettingsTable`: its options, tab labels and remappable actions | `src/scenes/game_settings.c/h` |
| Menu driver | `src/ui/menu_driver.c`: a player opens it, drives it, it draws over the scene, its text cache lives only while it is open, a scope per scene | the `Menu`, an event callback (its sounds), the style when it changes | `src/scenes/game_menu.c` (`game_menu_init()`) |
| System options | `src/engine/engine_options.c`: `engine_options_apply()` hands the frame rate, latency, rumble, VI filter, gamma and volume options to the engine's setters when they change | which rows of its table they are (`EngineOptionIds`), its UI style, and which options every scene offers | `src/scenes/game_menu.c` (`game_menu_apply_system()`), `game_settings.h` (`GAME_MENU_SYSTEM_OPTIONS`) |
| Debug tab | `src/debug/debug_menu*.c`: the tooling items, a Scene item, room for the game's items | the scene names, its own items, what a scene request means | `src/scenes/game_menu.c`, `src/main.c` (`app_frame()`) |
| Menu Sweep | `src/debug/testbed.c`: skips what the menu marks (`menu_item_sweepable()`) | the marks: `SETTING_NO_SWEEP`; actions, Controls rows and the Debug tab are marked by the engine | — |

**A new game copies** the demo's three small files and changes their data: `game_settings.c/h` (its options), `game_menu.c/h` (building the menu, its sounds, its system options, its Debug items) and the scene part of `main.c` (what a scene request does). The scenes then make the driver's four calls below. [EXTENDING.md](EXTENDING.md#give-your-game-its-own-options-and-debug-items) has the recipe.

## Integration in This Engine

The demo has one menu for the whole game, a `Menu` in `src/main.c` that no scene touches, with six tabs, built once at boot by `game_menu_init()` (`src/scenes/game_menu.c`): `settings_init()` adds the demo's five option tabs (Settings, Sound, Lighting, Environ, Controls; [Settings](#settings)), then the engine's Debug tab with the demo's scenes and two items of its own ([The Debug tab](#the-debug-tab)), then `menu_driver_setup()` hands the menu and the demo's sounds to the driver.

### The menu driver

Driving the menu is the scene's job, through the engine's driver, `src/ui/menu_driver.h` (until Wave 5 it was `src/scenes/game_menu.c` and read `main.c`'s global; until 2026-12-03 it lived in the demo scene). The Showcase, the Legacy scene and the mesh viewer use it with the same four calls and nothing scene-specific in the driver:

| Call | Where | What it does |
|---|---|---|
| `menu_driver_setup(menu, on_event)` | once, at boot | the menu every scene shares (it must outlive them) and the game's event callback (NULL: silent) |
| `menu_driver_begin(scope, count)` | `on_init` | sets the scene's **scope**, the options it applies (`settings_set_scope()`; `NULL, 0` for all of them, as the Legacy scene passes): every option outside it is greyed out while the scene runs, on top of what the game greys out itself, and a tab left without an enabled item has no cursor. It also marks every option changed (`settings_invalidate()`), so the scene's first update applies them all, whatever the scene before left behind |
| `menu_driver_update(action, may_open)` → open | `on_update`, first | opens the menu when any player presses `action` (`action_any_pressed`; Start in all three scenes) while `may_open`, and pushes the engine's UI context on that player's stack, so only that player drives it. While it is open it calls `menu_update()` with that player's `action_ui()`, closes it (applied) on Start, and pops the context when it closes. It returns whether the menu is open: the scene rests its own controls meanwhile |
| `menu_driver_draw()` | `on_post_draw`, last | draws the open menu over the HUD. The view (style and text slots) is created on first use and kept across scene resets; its text cache, a ~98 KB surface, exists only while the menu is open (Phase 3 S12b; ROADMAP_v2 §6.3): the first draw after the menu opens allocates it and renders the tab's text, the first draw after it closes, whoever closed it (the player or the tour; Menu Sweep waits while it is open), releases it, and so does `menu_driver_end()`. See [UI.md](UI.md#menuview) for what the opening frame costs |
| `menu_driver_end()` | `on_cleanup`, first | closes a menu that is still open, as Cancel and without an event (S12b), takes the UI context off every stack, frees the text cache and clears the scope. Start pressed during a Reset Soak or during the fade-out of a scene switch used to leave the menu open after the reset with no player driving it, a soft lock. Cancel, not Apply, so that the Debug tab's unconfirmed one-shots (Crash Test, Scene, Reset Soak, ...) do not fire; the next `menu_driver_begin()` makes every option count as changed, so the reverted ones are applied again |

Also: `menu_driver_set_style(style)` restyles the menu live, even while it is open (NULL: `ui_style_debug`, the start); `menu_driver_style()` returns the style last set (the Legacy scene draws its HUD and dialog in it); `menu_driver_is_open()`, which is all a scene needs elsewhere (its HUD rests while the menu is open), and `menu_driver_menu()`. `menu_driver_update()` and `menu_driver_draw()` assert in debug builds when `menu_driver_setup()` was not called.

**Events.** The driver reports what happened in a frame, at most one event (`menu_event()`, ui/menu.h), to the game's callback: `MENU_EVENT_OPEN`, `MENU_EVENT_MOVE` (cursor or tab), `MENU_EVENT_CHANGE` (the value under the cursor), `MENU_EVENT_CLOSE` (Start: applied), `MENU_EVENT_CONFIRM` (applied), `MENU_EVENT_CANCEL` (reverted). A callback rather than a table of sound ids, so the driver depends on nothing of the game's (its sound ids, even the sound module), a game without sound passes NULL, and a game can do more than play a sound (a rumble pulse, pausing its music). The demo's plays `SFX_MENU_OPEN`, `_NAV`, `_CLOSE` and `_SELECT` (confirm and cancel), and nothing for a changed value:

```c
static void menu_sound(MenuEvent event) {
    switch (event) {
    case MENU_EVENT_OPEN:    snd_play(SFX_MENU_OPEN);   break;
    case MENU_EVENT_MOVE:    snd_play(SFX_MENU_NAV);    break;
    case MENU_EVENT_CLOSE:   snd_play(SFX_MENU_CLOSE);  break;
    case MENU_EVENT_CONFIRM:
    case MENU_EVENT_CANCEL:  snd_play(SFX_MENU_SELECT); break;
    case MENU_EVENT_CHANGE:  break;
    }
}
...
menu_driver_setup(menu, menu_sound);                  // in game_menu_init(Menu *menu)
```

### System options

Most games offer options for the engine's own settings (`src/engine/engine_options.h`): the frame rate limit, the latency mode, rumble, the display's VI filter and gamma (Phase 3 S11a, [DISPLAY.md](DISPLAY.md)) and the sound volumes. `engine_options_apply(&ids)` hands each to its engine setter when it changed (`settings_take()`); the game names its table rows once in an `EngineOptionIds`, `ENGINE_OPTION_NONE` for an option it does not have:

| Field | The option's value type (asserted) | Applied with |
|---|---|---|
| `frame_rate` | int: FPS limit, 0 = the display's rate | `engine_set_fps_limit()`. A cap the display refuses (not 0 or a divisor of its rate: 30 on a 50 Hz display) puts the option back on the choice of the cap that runs, or on 0 (which then runs) when the table has no such choice, and logs it: the menu never shows a rate the game does not run. Better: offer only caps the display takes ([ENGINE.md](ENGINE.md#pacing-and-time-s62)) |
| `latency` | int: `LatencyChoice` (`LATENCY_CLASSIC`, `_LOW`, `_LOWEST`, this header) | `input_set_sync()`, `engine_set_pacing()` ([ENGINE.md](ENGINE.md#input-and-latency-s9)) |
| `rumble` | bool | `input_rumble_enable()` |
| `vi_filter`, `gamma` | int: `DisplayFilter`, `DisplayGamma` | `engine_set_vi_filter()`, `engine_set_gamma()`, both when either changed |
| `sound` | bool: master on/off | `snd_set_volume(SND_VOL_MASTER, ...)` with a 0.25 s fade |
| `sfx_volume`, `music_volume` | float 0..1 | `snd_set_volume(SND_VOL_SFX / SND_VOL_MUSIC, ...)`; the three sound options together when any changed |

The two-line way (the demo's `game_menu_apply_system()`, which every scene with the menu calls in its update):

```c
static const EngineOptionIds system_options = {
    .frame_rate = SETTING_FRAME_RATE, .latency = SETTING_LATENCY, .rumble = SETTING_RUMBLE,
    .vi_filter = SETTING_VI_FILTER, .gamma = SETTING_GAMMA,
    .sound = SETTING_SOUND, .sfx_volume = SETTING_SFX_VOLUME, .music_volume = SETTING_MUSIC_VOLUME,
};

void game_menu_apply_system(void) {
    engine_options_apply(&system_options);
    if (settings_take(SETTING_UI_STYLE))                  // the styles are the game's choice
        menu_driver_set_style(ui_styles[settings_int(SETTING_UI_STYLE)]);
}
```

A game that offers only some of them starts its `EngineOptionIds` from `ENGINE_OPTION_IDS_NONE` (every field `ENGINE_OPTION_NONE`) and names its rows; a zero-filled one would point every field at the table's option 0. The minimal example game's (a quote of `examples/minimal/main.c`, checked in CI; [GETTING_STARTED.md](GETTING_STARTED.md#the-start-menu)):

```c examples/minimal/main.c
const EngineOptionIds minimal_engine_options = {
    ENGINE_OPTION_IDS_NONE, .frame_rate = OPT_FRAME_RATE, .rumble = OPT_RUMBLE,
};
```

The helper is optional: a game can take each option and call the setter by hand (`if (settings_take(OPT_FPS)) engine_set_fps_limit(settings_int(OPT_FPS));`), which is what the helper does. Which options these are is the demo's `GAME_MENU_SYSTEM_OPTIONS` (`game_settings.h`), the list every scene's scope starts with. 
A scene applies its own options the same way, live while the menu is open: Cancel reverts the menu and so the scene. The Legacy scene applies every option; the Showcase and the mesh viewer offer the system options, Debug Text (their HUD) and Reset Scene, and set everything else with their own buttons (the Showcase its time of day, shading and level tint; the viewer its mesh, light, atmosphere and view).

`debug_menu_update()`, called from the engine loop (`engine.c`), applies the Debug tab while the menu is closed. The debug overlay page is hidden while the menu is open.

The benchmark scene has no menu (Start aborts the run). Every scene with the menu is left through Debug → Scene. A new scene that wants the menu makes the same four calls with a scope of its own ([EXTENDING.md](EXTENDING.md#add-a-scene) has the recipe; the viewer's `viewer_options[]` is the shortest example).

Game code addresses options by their id (`SettingId`: the demo's `SETTING_*`, `game_settings.h`), never by tab and item number, and the Debug tab's items by `DebugMenuItem` or the handle its registration returned. Values live in the game's menu, so they survive scene switches and Reset Scene.

**Capacity:** all 6 tabs are used; Settings 12 of 12 items (full since Phase 3 S11a), Sound 3, Lighting 12 (full), Environ 9 (Water FX since Phase 3 S11b; 12, full, in builds with Tiny3D, which add the valley scene's Valley Light, Anti-Alias and Dither), Controls 11 (one per remappable demo action) and Debug 12 of 12. The demo's table checks the limits at compile time (static asserts in `game_settings.c`), the engine again at boot (`settings_init()` asserts). A seventh tab needs `MENU_MAX_TABS` raised ([CONFIG.md](CONFIG.md)).

## Settings

`src/ui/settings.c/h` turns a table the game defines into menu tabs and reads them back by id (D10: the strings used to live in `main.c` and their meanings in `demo_scene.c`, matched by raw index). Each option is one row of the table: its tab, label, choices, default, and the value each choice stands for, declared side by side. The engine holds the mechanism only; the table is the game's, and `settings_init()` keeps a pointer to it (static storage; it is never copied).

| Type | Purpose |
|---|---|
| `SettingId` | an option's id: its index in the table (an `int`; the game names them in an enum). The Controls rows follow the options |
| `SettingDef` | one option: `tab` (index into the table's tabs), `label`, `choices`, `count`, `default_choice`, `type` (`SETTING_TYPE_ACTION`, `_BOOL`, `_INT`, `_FLOAT`, `_VEC3`, `_COLOR`), `values` (`count` of them; NULL for an action), `value_count`, `flags` (`SETTING_NO_SWEEP`) |
| `SettingsControls` | the remappable actions: the Controls rows' `tab`, `first_action` and `count`, their `names`, the `defaults` (the game's binding table: each row starts on its action's first button binding) and the `buttons` a row cycles through |
| `SettingsTable` | `options` and `count`, `tabs` (labels, in menu order) and `tab_count`, `controls` (NULL: none) |

- **Building:** `settings_init(menu, &table)` adds the table's tabs after the menu's existing ones (the demo's come first, so its tab t is menu tab t; `settings_menu_tab(t)` answers it either way) and one item per option, in id order within each tab, then the Controls rows at the end of their tab. Every option starts at its default and counts as changed. It asserts what the menu could not show: a tab or a choice list too long, a default out of range, values of another length than the choices, more than `SETTINGS_MAX` options; release builds keep what fits, log what they left out and never write past the module's arrays. Called again, on another menu or on the same one after `menu_init()`, it starts over (one table at a time); on a menu that still has the tabs of the last call it asserts. `settings_count()` and `settings_def(id)` read the table back; `settings_menu_tab(t)` is -1 for a tab the table does not have.
- **Values:** `settings_bool()`, `settings_int()`, `settings_float()`, `settings_vec3()`, `settings_color()` return what the selected choice stands for (each asserts the option's type); `settings_choice()` and `settings_choice_name()` give the choice itself. Toggles read the same whatever their choice order ("On/Off" or "Off/On").
- **Changes:** `settings_take(id)` answers whether the choice differs from the one last taken, and takes it; `settings_take_range(first, last)` does that for a group, so one apply covers several options. `settings_invalidate()` marks everything changed: `menu_driver_begin()` calls it, so after boot, after every Reset Scene and after every scene switch each option is applied again and the scene matches the menu (D27: the scene used to keep `lighting_init()`'s ambient 0.15 under a menu showing 20 %).
- **From code:** `settings_set_choice()`, `settings_step_choice()` (wraps; the L/R camera shortcuts), `settings_set_bool()` and `settings_set_int()` (the choice with that value; false if none), `settings_set_disabled()`; `settings_trigger()` fires an action option ("---" / "Reset!") once and puts it back.
- **Scope:** `settings_set_scope(ids, count)` greys out every option not listed until the scope changes (`NULL`: every option); `settings_offered(id)`. The menu driver sets it per scene. A row is greyed when it is outside the scope **or** `settings_set_disabled()` greyed it, and offering a row does not clear the second: a row one scene greys by its own state (the Legacy scene greys Fog while its preset is not Custom) stays greyed in the next scene that offers it, until that scene shows it again with `settings_set_disabled(id, false)` in its init. The shrine valley does it for the rows it shares with the Legacy scene, and keeps its own choices in them ([LARGE_SCENES.md](LARGE_SCENES.md#option-rows-shared-with-another-scene), `src/scenes/valley_rows.h`).
- **Controls rows and remapping (F36):** one row per remappable action, labelled with its name, its choices the bindable buttons (`pad_button_name()`), its value the `PadButton`, its default the action's first button binding in `defaults`. `settings_take_controls()` takes every row and answers whether any changed; `settings_apply_controls(ctx)` writes every row into an action context: each action's first button binding (slot 0) becomes the row's button. A row whose action has no button binding in that context is left out (setting it would add one, and a consuming context would then take that button from the contexts below), so a context that binds only some of the actions gets none of the others. The game decides which contexts follow the rows: the Legacy scene remaps player 1's (`if (settings_take_controls()) settings_apply_controls(&demo_ctx[0]);`), another scene can apply the same rows to its own contexts, for one player or all of them. All of them get the same mapping: a table has one set of Controls rows, so per-player mappings need a game's own menu. `settings_control_id(action)` is an action's row (-1 if it has none).
- **Menu Sweep:** action options and Controls rows are never swept; an option whose choices do something drastic (a language reload, a save slot) gets `.flags = SETTING_NO_SWEEP`.
- **Cost:** the table is the game's read-only data, read where it is. The module keeps 4 bytes of state per option for up to `SETTINGS_MAX` (72, a full menu) options, the generated Controls rows (`MENU_MAX_ITEMS` × 36 B) and the button names: about 0.8 KB of BSS in all (+0.2 KB over the module that held the demo's table). An accessor is a bounds check, a menu read and an indexed load: cold code, run per option change or per frame in a scene's update.

### Your own options

A two-tab table of a game's own, with two remappable actions, and a scene reading it. The engine needs nothing else; in a game of your own this would replace the demo's `game_settings.c/h`.

```c
// my_settings.h
#include "ui/settings.h"

enum { MY_TAB_GAME, MY_TAB_CONTROLS, MY_TAB_COUNT };
enum { OPT_DIFFICULTY, OPT_MUSIC, OPT_FPS, OPT_RESTART, OPT_COUNT }; // SettingIds; the Controls rows follow
enum { ACT_JUMP = ACTION_GAME_FIRST, ACT_FIRE, ACT_PAUSE };

extern const ActionBinding my_bindings[3];
extern const SettingsTable my_settings;
```

```c
// my_settings.c
#include "my_settings.h"
#include "engine/util.h"                                            // ARRAY_LEN

const ActionBinding my_bindings[3] = {
    BIND(ACT_JUMP, BTN_A), BIND(ACT_FIRE, BTN_B), BIND(ACT_PAUSE, BTN_START),
};

static const char *const difficulty_names[] = {"Easy", "Normal", "Hard"};
static const float       difficulty_values[] = {0.5f, 1.0f, 2.0f};
static const char *const off_on[] = {"Off", "On"};
static const bool        off_on_values[] = {false, true};
static const char *const fps_names[] = {"30", "60"};
static const int         fps_values[] = {30, 0};                   // 0: the display's rate
static const char *const restart_names[] = {"---", "Restart!"};
_Static_assert(ARRAY_LEN(difficulty_names) == ARRAY_LEN(difficulty_values), "one value per choice");

static const SettingDef options[OPT_COUNT] = {
    [OPT_DIFFICULTY] = { MY_TAB_GAME, "Difficulty", difficulty_names, 3, 1, SETTING_TYPE_FLOAT, difficulty_values, 3 },
    [OPT_MUSIC]      = { MY_TAB_GAME, "Music",      off_on,           2, 1, SETTING_TYPE_BOOL,  off_on_values,     2 },
    [OPT_FPS]        = { MY_TAB_GAME, "Frame Rate", fps_names,        2, 1, SETTING_TYPE_INT,   fps_values,        2 },
    [OPT_RESTART]    = { MY_TAB_GAME, "Restart",    restart_names,    2, 0, SETTING_TYPE_ACTION },
};

static const char *const action_names[] = {"Jump", "Fire"};          // ACT_PAUSE is not remappable
static const int bindable[] = {BTN_A, BTN_B, BTN_Z, BTN_C_UP, BTN_C_DOWN};
static const SettingsControls controls = {
    .tab = MY_TAB_CONTROLS, .first_action = ACT_JUMP, .count = 2, .names = action_names,
    .defaults = my_bindings, .default_count = ARRAY_LEN(my_bindings),
    .buttons = bindable, .button_count = ARRAY_LEN(bindable),
};

static const char *const tabs[MY_TAB_COUNT] = {"Game", "Controls"};
const SettingsTable my_settings = { options, OPT_COUNT, tabs, MY_TAB_COUNT, &controls };
```

```c
// at boot, after engine_init()
static Menu my_menu;
menu_init(&my_menu, "Pause");
settings_init(&my_menu, &my_settings);            // tab "Game": 4 rows; tab "Controls": Jump, Fire

// a scene's on_update
static float difficulty = 1.0f;
static bool  music_on;
static ActionContext my_ctx;                      // action_context_init(&my_ctx, ..., my_bindings, 3) in on_init

if (settings_take(OPT_DIFFICULTY)) difficulty = settings_float(OPT_DIFFICULTY);
if (settings_take(OPT_MUSIC))      music_on = settings_bool(OPT_MUSIC);
if (settings_trigger(OPT_RESTART)) scene->reset_requested = true;
if (settings_take_controls())      settings_apply_controls(&my_ctx);   // player 1's buttons
```

The demo's own table is `src/scenes/game_settings.c`: 35 options in four tabs and 11 Controls rows, its ids `SETTING_*` in `game_settings.h` listed tab by tab in menu order, so the table, the menu and the code cannot drift apart. It declares each option's choices and values side by side and checks every pair with `CHOICE_TABLE` (same length, at most `MENU_MAX_OPTIONS`), each tab's length and the tab count with static asserts:

```c
static const char *const shadow_dark_names[] = {"Light", "Medium", "Dark"};
static const float shadow_dark_values[] = {0.3f, 0.6f, 0.9f};
CHOICE_TABLE(shadow_dark_names, shadow_dark_values);   // same length, <= MENU_MAX_OPTIONS

[SETTING_SHADOW_DARKNESS] = { L, "Shadow Dark", CHOICES(shadow_dark_names), 1,
                              VALUES(SETTING_TYPE_FLOAT, shadow_dark_values) },   // Medium
```

`tests/host/test_settings.c` checks the mechanism with a table of its own and the demo's table through `game_settings.c` (defaults in range, the menu built from it, the values, change tracking, the remapping). Settings tab since S9: Latency (Classic / Low / Lowest: input sync and frame pacing, [ENGINE.md](ENGINE.md#input-and-latency-s9)) and Rumble (On / Off).

## The Debug tab

The engine's tooling tab (`src/debug/debug_menu.h`; the items: [DEBUGGING.md](DEBUGGING.md#the-debug-tab)). The game adds a tab and hands it over, then registers what only it knows:

| Call | What it does |
|---|---|
| `debug_menu_init(menu, tab)` | fills `tab` with the engine's nine items and pushes the debug shortcuts' context for player 1; once, at boot, before the calls below |
| `debug_menu_set_scenes(names, count, active)` | the **Scene** item, after Reset Peaks: one choice per scene in the game's order (`names` static). Without it the tab has no Scene item. Before the game's items (asserted) |
| `debug_consume_scene_request()` → index | a scene chosen in the tab (the menu closed on another choice): its index, once; -1 when none. The game decides what it means (the demo's `app_frame()` switches scenes) |
| `debug_menu_set_active_scene(index)` | the game switched by itself (a benchmark ended): the item follows without a request |
| `debug_menu_add_game_item(label, options, count, initial)` → handle | an item of the game's: the game's items form one block right after the Scene item, in registration order (at the end of the tab without scenes); -1 when the tab is full (logged) |
| `debug_menu_game_item_value(h)`, `_set_value(h, v)`, `_set_disabled(h, on)` | read, set, grey out |
| `debug_menu_game_item_fired(h)` | a "--- / Go!" item: true once after the menu closed with it on a choice other than the first, which also puts it back and logs `[debug] <label> requested`. It fires in the frame after the one the menu closed in (the Debug tab applies its items after the scene's update, as for the engine's own one-shots); a value set from code fires the same way; closed with Cancel, the menu reverts it and nothing fires |
| `debug_menu_item_value(item)`, `debug_menu_set_item(item, v)`, `debug_menu_item_row(item)` | the engine's items by `DebugMenuItem`, whatever their row (the tour and the boot options set them this way) |

The rows, top to bottom: Overlay, Profiler, RDP Check, Dump CSV, Reset Peaks (the engine's); Scene and the game's items in registration order; RDP Log, Crash Test, Reset Soak, Menu Sweep (the engine's). Without scenes the game's items go at the end. Registration does not move the engine's items (they are found through a row table, whatever their row), and a value set before a row is inserted above it stays with its row. The tab holds `MENU_MAX_ITEMS` (12) rows: the engine's nine, the Scene item and two game items (three without scenes). Menu Sweep leaves the whole tab alone. Registration is pure menu work (`src/debug/debug_menu_items.c`), host-tested in `tests/host/test_debug_menu.c` with a game's data that is not the demo's.

The demo's registration (`game_menu_init()`) and its use:

```c
static const char *const scene_names[] = {"Showcase", "Benchmark", "Viewer", "Legacy", "Valley"};   // GameScene; "Valley" only #if ENGINE_T3D
static const char *const talk_options[] = {"---", "Talk!"};

debug_menu_init(menu, menu_add_tab(menu, "Debug"));
debug_menu_set_scenes(scene_names, GAME_SCENE_COUNT, GAME_SCENE_HOME);   // starts on the home scene: the valley, the Showcase in a T3D=0 build
game_menu_bench  = debug_menu_add_game_item("Bench", bench_options, ARRAY_LEN(bench_options), 0);
game_menu_dialog = debug_menu_add_game_item("Dialog", talk_options, ARRAY_LEN(talk_options), 0);
debug_menu_game_item_set_disabled(game_menu_dialog, true);   // the Legacy scene enables it while it runs

// main.c, app_frame()
int req = debug_consume_scene_request();
if (req == GAME_SCENE_BENCHMARK)
    benchmark_scene_configure((BenchKind)debug_menu_game_item_value(game_menu_bench));

// the Legacy scene's update
if (!menu_driver_is_open() && debug_menu_game_item_fired(game_menu_dialog)) dialog_open(scene, "intro");
```

## Menu Sweep flags

Menu Sweep (Debug tab, [DEBUGGING.md](DEBUGGING.md#reset-soak-and-menu-sweep)) steps every item of every tab through its choices. Whoever builds a tab marks what must be left alone: `menu_tab_set_no_sweep(menu, tab, true)` for a whole tab (the Debug tab: its tools would run), `menu_item_set_no_sweep(menu, tab, item, true)` for one item (the settings module marks action options, Controls rows and options flagged `SETTING_NO_SWEEP`). The sweep asks `menu_item_sweepable()`; it never looks at labels, so a renamed tab is skipped all the same (F13).

## Extending the Menu

A new game option is a new id, its choices and values, and a table row in the game's table (the demo's `game_settings.c`), then code that applies it when it changes. A game's own Debug item is one registration call. Recipes: [Add a Start menu item](EXTENDING.md#add-a-start-menu-item), [Give your game its own options and Debug items](EXTENDING.md#give-your-game-its-own-options-and-debug-items), [Add a Debug tab item](EXTENDING.md#add-a-debug-tab-item).

### Multiple menus

Create separate `Menu` structs for different screens:

```c
static Menu pause_menu;
static Menu options_menu;
static Menu inventory_menu;
```

Each menu is independent: open, close, update and draw one at a time. The settings module serves one table and one menu at a time (`settings_init()` again, on another menu or after `menu_init()`, starts over; on a menu that still has its tabs it asserts); another menu is built with `menu_add_tab()` / `menu_add_item()` and read with `menu_get_value()`, which returns the selected choice's index. The menu driver drives one menu, the one given to `menu_driver_setup()`.

## Source Files

| File | Purpose |
|------|---------|
| [src/ui/menu.h](../src/ui/menu.h) | Data structures and API declarations |
| [src/ui/menu.c](../src/ui/menu.c) | Model: building, open/close, cursor, values, UI input, Menu Sweep flags |
| [src/ui/ui_input.h](../src/ui/ui_input.h) | `UiInput`: one frame of UI input |
| [src/ui/settings.h](../src/ui/settings.h), [src/ui/settings.c](../src/ui/settings.c) | Options from a game's table: tabs, typed values, change tracking, scope, Controls rows and remapping |
| [src/ui/menu_driver.h](../src/ui/menu_driver.h), [src/ui/menu_driver.c](../src/ui/menu_driver.c) | The Start menu in a scene: open, drive, draw, close; events; style |
| [src/ui/menu_view.h](../src/ui/menu_view.h), [src/ui/menu_view.c](../src/ui/menu_view.c) | View: drawing in a style with cached text ([UI.md](UI.md)) |
| [src/debug/debug_menu.h](../src/debug/debug_menu.h) | The Debug tab: the engine's items, the Scene item, the game's items; `debug_menu_items.c` builds it, `debug_menu.c` applies it |
| [src/scenes/game_settings.h](../src/scenes/game_settings.h), [src/scenes/game_settings.c](../src/scenes/game_settings.c) | The demo's options: ids, tabs, the table |
| [src/scenes/game_menu.h](../src/scenes/game_menu.h), [src/scenes/game_menu.c](../src/scenes/game_menu.c) | The demo's Start menu: building it, its sounds, its system options, its scenes and Debug items |
| [tests/host/test_menu.c](../tests/host/test_menu.c), [test_settings.c](../tests/host/test_settings.c), [test_debug_menu.c](../tests/host/test_debug_menu.c) | Host tests of the model, the settings module and the Debug tab |
| [src/engine/engine_options.h](../src/engine/engine_options.h), [.c](../src/engine/engine_options.c) | The engine's options from a game's table in one call: frame rate, latency, rumble, VI filter, gamma, volumes |
| [src/main.c](../src/main.c) | The demo's Start menu (a static `Menu`); what a Debug tab scene request does (`app_frame()`) |

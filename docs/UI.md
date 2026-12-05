# UI

The UI layer in `src/ui/` draws menus, HUDs and dialog text boxes, so that:
- text costs little per frame, because it is cached;
- the look is data, because it comes from a style;
- the model (what a menu holds) is separate from the view (how it is drawn).

The menu model and its API are in [MENU_SYSTEM.md](MENU_SYSTEM.md), the dialog format and runner in [DIALOG.md](DIALOG.md). This document covers what draws them.

| Module | Role |
|---|---|
| `text.c/h` | Font registry (the engine's four fonts and a game's own: `text_load_font()`), `text_draw()` / `text_draw_fmt()` (immediate text, one print per call) and `text_render_paragraph()` |
| `ui_style.c/h` | `UiStyle`: fonts, colours, layout metrics and decorations. Built in: `ui_style_debug`, `ui_style_classic`, `ui_style_minimal` |
| `ui_draw.c/h` | Immediate primitives: `ui_rect()`, `ui_vgradient()`, `ui_frame()`, `ui_gauge()` |
| `ui_layer.c/h` | `UiLayer`: retained text slots, cached in an offscreen surface |
| `ui_blit.c/h` | How a layer blit is split so that no strip is one row (pure; [Blits and the RDP validator](#blits-and-the-rdp-validator-d42-phase-3-s12c)) |
| `menu_view.c/h` | `MenuView`: draws a `Menu` in a style through a `UiLayer` |
| `ui_hud.c/h` | `HudPanel`: anchored blocks of HUD text, refreshed at a fixed rate |
| `textbox.c/h` | `TextBox`: shows a dialog conversation (name plate, pages, typewriter reveal, choices); [DIALOG.md](DIALOG.md) |
| `menu.c/h` | The menu model and what a frame of `UiInput` does to it ([MENU_SYSTEM.md](MENU_SYSTEM.md)) |
| `ui_input.h` | `UiInput`: one frame of UI input (up/down/left/right, confirm, cancel, tabs, start), filled by `action_ui()` ([INPUT.md](INPUT.md)) |
| `settings.c/h` | Options from a game's table (the demo's: `src/scenes/game_settings.c`, the Start menu's first five tabs): tabs, typed values, change tracking ([MENU_SYSTEM.md](MENU_SYSTEM.md), "Settings") |
| `menu_driver.c/h` | The Start menu in a scene: open, drive, draw, close; events for the game's sounds; the style ([MENU_SYSTEM.md](MENU_SYSTEM.md#the-menu-driver)) |

## Why text is cached

Measured on the Analogue 3D (P1.6), drawing text costs 15–20 µs per glyph. Almost none of that is layout: caching the laid-out paragraph saved only ~0.4 ms of 4.5. The cost is in issuing the glyphs. The old menu re-drew ~20 text elements every frame (2.6 ms average, 6–9 ms with the RDP validator), and that cost was the trigger of the D18 flicker.

A `UiLayer` renders text into an offscreen RGBA16 surface **only when a slot's text or colour changes**. Every frame, it draws the surface with one copy-mode blit (4 pixels per RDP clock; alpha compare skips transparent texels). So a menu that just sits open costs a few rectangles and one blit.

## UiLayer

```c
UiLayer L;
ui_layer_init(&L, 260, 200, true);                          // w, h, cached
int title = ui_layer_add(&L, 0, 38, 260, 17, 50,             // box x, y, w, h; baseline
                         FONT_UI_VAR, ALIGN_CENTER);
ui_layer_set(&L, title, RGBA32(255,255,255,255), "Start Menu");   // no-op if unchanged
ui_layer_setf(&L, title, color, "HP %d", hp);                    // formatted
...
ui_layer_draw(&L, 30, 12, used_h);   // render dirty slots, then blit rows [0, used_h)
```

- **Slots** are boxes, each with a font, an alignment, a colour and up to 39 bytes of text. Re-rendering a slot clears its box, so boxes must not overlap.
  - The box is widened to 4-pixel columns: fill mode on a 16-bit surface needs a 4-pixel-aligned scissor, and the RDP validator reports it otherwise.
  - The text keeps its exact position.
- **Rendering** attaches the surface (a nested `rdpq_attach`), clears and draws each dirty slot under a scissor, then detaches with `engine_detach()`: libdragon's `rdpq_detach()`, which restores the frame buffer but not the scissor (the layer resets it to the full display), and the wait after its `SYNC_FULL` that keeps the RDP from stopping (D48; [ENGINE.md](ENGINE.md#after-a-sync_full-inside-a-frame-d48)). Code of your own that draws into a surface during the frame ends it the same way.
- **Immediate mode** (`cached = false`) draws every slot straight to the screen every frame. It needs no surface memory; the UI benchmark uses it for the before/after comparison.
- **Memory:** `w × h × 2` bytes, allocated on the first draw. The Start menu's layer is 264 × 186 px, 98,216 B on the heap; the demo holds it only while the menu is open ([MenuView](#menuview)). `ui_layer_free()` hands the buffer to `engine_call_after_rdp()`, which frees it once the RDP is done with it, without waiting (safe while the engine's frame queue records; [ENGINE.md](ENGINE.md)). The slots stay, marked dirty: the next draw allocates a new surface and renders them all. Freed and re-created within a frame or two, both buffers exist until the RDP has passed the old one.
- **`ui_layer_invalidate()`** re-renders everything on the next draw, for example after a style change.
- **Drop shadow:** `ui_layer_set_shadow(L, color)` draws each slot's text again 1 px down and right in that colour, behind the text. It keeps plain-font text readable over the 3D scene (the plain fonts have no outline). It doubles the cost of a re-render, not of the per-frame blit.
- **Render budget:** `ui_layer_set_budget(L, n)` re-renders at most `n` dirty slots per frame; the rest keep their old text until a later frame. HUDs (2) and the overlay (6) use it, so a refresh that changes many lines spreads over a few frames instead of landing in one. Menus render everything at once (0) so the screen never shows a half-updated panel.
- **Counters:** `ui_renders` (slots rendered this frame) and `ui_blits` (layers drawn), on the Stats page and in the `STATS` CSV row. A static open menu shows 0 renders and 1 blit.

### Canvas and partial blits

A cached layer can also hold free-form content instead of slots. The text box renders each dialog page this way:

```c
if (ui_layer_canvas_begin(&L)) {             // allocate if needed, attach, clear to transparent
    text_render_paragraph(p, 0, 0);          // anything: a laid-out paragraph, text_draw, rectangles
    ui_layer_canvas_end(&L);                 // detach, reset the scissor
}
...
ui_layer_draw_part(&L, x, y, sx, sy, sw, sh);   // blit only the source rectangle, at (x + sx, y + sy)
```

`ui_layer_draw_part()` is what makes the typewriter reveal cheap: completed lines and the typed part of the current one are two copy-mode blits of the cached page. Use a canvas layer for canvas content only (no slots).

### Blits and the RDP validator (D42, Phase 3 S12c)

A blit loads the layer into TMEM in strips of `4096 / pitch` rows (libdragon's `rdpq_tex_blit()`; the pitch is the row's width × 2 bytes rounded up to 8) and draws each strip with one copy-mode rectangle. When a blit's rows are one more than a multiple of that, its last strip is a single row: the RDP draws it right, but libdragon's validator counts a copy-mode rectangle one row short and reports "draw primitive accesses texel … outside of the tile in COPY mode". The text box hit it on lines 14 rows tall revealed 145–156 pixels wide (strips of 13 + 1 rows): 9 errors in Bench = UI step 50, nothing visible.

`ui_layer_draw()` and `ui_layer_draw_part()` therefore split such a blit into two (all rows but the last two, then those two; `ui_blit_plan()` in `src/ui/ui_blit.c`, host-tested with a model of both the RDP and the validator in `tests/host/test_ui_blit.c`). The strips stay as many as before, so the RDP loads and draws the same; the CPU sends one more texture image and tile command, on the frames that need it. Bench = UI in ares, the base ROM against the fixed one: frame CPU not higher on any step (−1.6 to 0 %); the dialog's profiler slot (`dialog_us`) 357 → 372 µs at step 50 (the reveal) and 542 → 555 µs at step 51. Whether those +13–15 µs are the extra commands (one more texture image and tile setting, on the frames of a split) or noise between two differently laid-out ROMs, these numbers cannot tell: a same-ROM A/B would.

The rule for anyone drawing partial layers: draw them through `ui_layer_draw()` / `ui_layer_draw_part()`, which handle any rectangle and also tell the TMEM owner that TMEM was overwritten (`tmem_invalidate()`, [TEXTURES.md](TEXTURES.md)); do not call `rdpq_tex_blit()` on a layer's surface yourself. One case stays: a blit of a single row in all cannot be split and is still reported (no caller makes one; validator noise only, the RDP draws it right). The sky's panorama met the same validator rule in its own copy-mode pieces and draws a one-row piece in 1-cycle mode instead ([SKY.md](SKY.md)).

### Fonts for cached text

libdragon's built-in debug fonts are outlined. Outlined fonts can't use the RDP's alpha test (an RDP bug, per libdragon's source), so they fake transparency by blending with coverage. On screen that works; offscreen it leaves the alpha bit of text pixels at 0, and the blit then skips them.

So cached text uses plain monochrome builds of the same two fonts, which use the alpha test and write full coverage:

| Id | Source | Use |
|---|---|---|
| `FONT_DEBUG_MONO`, `FONT_DEBUG_VAR` | libdragon built-ins (outlined) | direct text: demo HUD, benchmark status line, overlay |
| `FONT_UI_MONO`, `FONT_UI_VAR` | `assets/fonts/monogram.ttf`, `at01.ttf` (CC0; licences beside them) | cached UI text |

The Makefile converts every `assets/fonts/*.ttf` to `filesystem/fonts/*.font64` with `mkfont --monochrome --range 20-7F` (`MKFONT_FLAGS`). A new font must be monochrome and not outlined to be usable in a layer. A game loads its own with `text_load_font()` ([Fonts](#fonts)).

## Fonts

Every font has an id (1–255; libdragon reserves 0) that `TextBoxConfig.font_id`, `ui_layer_add()`, `hud_panel_line()` and a `UiStyle`'s font fields name. The engine registers four in `text_init()` (from `engine_init()`) and never touches the ids above them:

| Id | What | Who loads it |
|---|---|---|
| `FONT_DEBUG_MONO` (1), `FONT_DEBUG_VAR` (2) | libdragon's built-in debug fonts, outlined: direct text only | the engine |
| `FONT_UI_MONO` (3), `FONT_UI_VAR` (4) | `rom:/fonts/monogram.font64`, `rom:/fonts/at01.font64`, plain: the built-in styles' fonts | the engine |
| `FONT_GAME(0)` .. `FONT_GAME(FONT_GAME_COUNT - 1)` (5–8) | the game's own | `text_load_font()` |

Which of the engine's four load is the game's choice (Wave 5 WC6): `engine_init_ex(&ENGINE_CONFIG(.fonts = ENGINE_FONTS_UI))` loads the UI pair only, `ENGINE_FONTS_DEBUG` the debug pair only, `ENGINE_FONTS_NONE` neither; `engine_init()` loads all four ([ENGINE.md](ENGINE.md#configuration-engineconfig)). Leaving out the debug pair saves 2.1 KB of heap (it has no ROM file), the UI pair 5.1 KB; the UI pair's two files, which the Makefile builds from `assets/fonts/` into every game's ROM, stay there (about 2 KB). A game's own `assets/fonts/monogram.ttf` or `at01.ttf` replaces the engine's file in its ROM, so `FONT_UI_MONO` / `FONT_UI_VAR` draw in it. What happens without them: text in a font that is not loaded is not drawn (`text_draw()`, menu rows and HUD lines; debug builds log it once per font, naming the `EngineConfig.fonts` bit or the `text_load_font()` call that would load it), the text box falls back to `FONT_UI_VAR` and draws nothing without it, and the debug overlay shows no page without `FONT_UI_MONO` (logged once). The built-in styles name the UI pair, so a game that drops it gives its menu a `UiStyle` with its own fonts. A UI font file missing from the ROM is logged at boot and left out, never an assert.

| Declaration | What it does |
|---|---|
| `bool text_load_font(int id, const char *rom_path)` | loads a `.font64` and registers it under a game id, after `engine_init()`, from init or update code (`on_init`, `on_update`, the app's `on_frame`), never from a draw callback: loading builds rspq blocks, which libdragon refuses while the engine records a frame. A font already in that id is freed first. False, with a debug log and nothing registered, when the id is not a game id, the file does not exist, or a frame is being drawn; a file of another libdragon version asserts in libdragon (rebuild it: `make clean`) |
| `void text_free_font(int id)` | unregisters the font at once and frees it once the RDP is past every frame that used it (`engine_call_after_rdp()`, [ENGINE.md](ENGINE.md)). Nothing for an empty id. Text that still names the id: `text_draw()`, UI layers (menu rows, HUD lines) draw nothing, and debug builds log it once; the text box draws in its built-in dialog font (`FONT_UI_VAR`) instead, logged once |
| `bool text_font_loaded(int id)` | whether any font, built-in or game, is registered under the id |
| `FONT_GAME_FIRST` (5), `FONT_GAME_COUNT` (4), `FONT_GAME(n)` | the game's ids; `FONT_GAME_COUNT` has an `#ifndef` guard: a game that needs more defines it larger for the whole build (each id costs a 4-byte pointer and a 5-byte colour cache entry) |

A minimal use, a title font loaded once and printed directly:

```c
#include "../ui/text.h"

#define FONT_TITLE FONT_GAME(0)

void my_fonts_init(void) {          // after engine_init(), from init code; title.ttf -> rom:/fonts/title.font64
    if (!text_load_font(FONT_TITLE, "rom:/fonts/title.font64")) {
        // missing file: the log says which; fall back to an engine font
    }
}

void my_title_draw(void) {          // in on_post_draw
    TextBoxConfig t = {.x = 40, .y = 60, .font_id = FONT_TITLE, .color = RGBA32(0xFF, 0xE0, 0x70, 0xFF)};
    text_draw(&t, "Harbour of Dawn");
}
```

**In the menu and the text box.** These take their fonts from a `UiStyle`, which names them by id (`font_title` and `font_body` for the menu, `font_dialog` for the text box). The built-in styles are `const`, so a game that wants its font there makes a style of its own: copy a built-in one into a static `UiStyle` once the font is loaded, change the font fields, and hand the copy to the widget (`menu_view_set_style()`, `textbox_draw(tb, style)`; a style needs static storage: widgets keep the pointer). **A HUD panel** names each line's font itself: `hud_panel_line(&hud, x, baseline, w, FONT_GAME(0), ALIGN_LEFT)`.

**When the font is not there** (not loaded yet, or freed): menu rows and HUD lines draw nothing in it, and debug builds log `text_draw: no font registered under id N` once. The text box, which lays its pages out through libdragon's paragraph builder (an assert on a missing font), draws in `FONT_UI_VAR` instead, logged once, and lays itself out again in the style's font once that is loaded.

```c
#include "../ui/text.h"
#include "../ui/ui_style.h"
#include "../ui/menu_view.h"

static UiStyle my_style;

void my_style_init(MenuView *view) {
    my_style = ui_style_classic;                     // colours, layout and decorations as they are
    my_style.name = "Harbour";
    if (text_font_loaded(FONT_GAME(0))) {
        my_style.font_title = FONT_GAME(0);
        my_style.font_body = FONT_GAME(0);
    }
    menu_view_set_style(view, &my_style);            // re-lays out and re-renders the menu
}
```

What such a font must be:
- **Plain monochrome.** Menus, HUD panels and the text box cache their text in UI layers, which need full-coverage glyphs ([Fonts for cached text](#fonts-for-cached-text)). The Makefile's default `MKFONT_FLAGS` builds every `assets/fonts/*.ttf` that way; `text_draw()` takes any font, outlined ones included.
- **About the size of the built-in ones.** The widgets lay out their text boxes for the 8–10 px UI fonts: a menu row's box reaches 9 px above its baseline and 5 below (`ASC`, `DESC` in `menu_view.c`), a HUD line's 8 above (10 for `FONT_UI_VAR`) and 4 below (`ui_hud.c`), the text box's choice rows 9 above (`textbox.c`), and the style's `row_h` (18) spaces the menu rows. A taller font is clipped at those boxes; give it a style with larger metrics and check it in ares. `MKFONT_FLAGS` applies to every font in `assets/fonts/` (no per-font flags yet): a font whose size must differ from the default is built at its own size by changing the flag for all, or outside the Makefile.
- **Printable ASCII (0x20–0x7E)**, the range the Makefile builds: the dialog tool refuses other characters ([DIALOG.md](DIALOG.md)).

### Text and the render mode

`text_draw()` calls `rdpq_set_mode_standard()` before each print.
- The font sets its own render mode inside a pre-recorded rspq block, which libdragon's CPU-side mode tracking doesn't see.
- Without that call, the CPU still believes the previous mode (fill from a panel line, copy from a layer blit) and emits the glyph rectangles for it. The text then comes out invisible, which showed up on the A3D as menu rows vanishing after the menu was reopened.
- rdpq_text's own "anti-alias fix" rectangle (a blended rectangle behind every print) used to set standard mode as a side effect. The display boots without VI anti-aliasing (the Bilinear filter; the AA modes are a player's option, [DISPLAY.md](DISPLAY.md#what-to-expect-in-this-engine)), and the plain UI fonts the engine caches have no partial coverage to blend, so that rectangle is disabled (`TEXT_AA_FIX 0` in `text.c`); in a layer it would also draw dark boxes.
- The same applies to a paragraph laid out with `rdpq_paragraph_build()`: render it with `text_render_paragraph()`, never `rdpq_paragraph_render()` directly. In S5.3 a page rendered straight after a canvas's fill-mode clear still showed, but every `text_draw()` into another layer later in the frame wrote nothing (the text box's speaker names vanished; found by reading the layer surface back after `rspq_wait()`).

## UiStyle

A style is a `const UiStyle` with static storage. Widgets keep a pointer to it; `menu_view_set_style()` switches it and re-renders.

| Group | Fields |
|---|---|
| Fonts | `font_title`, `font_body`, `font_dialog` |
| Text colours | `title`, `header`, `text`, `hilite` (cursor row), `disabled`, `footer` |
| Panel | `panel` (alpha < 255 blends), `border` + `border_w`, `separator`, `cursor_bar` (a bar behind the cursor row, alpha 0 = none) |
| Scroll bar | `scroll_track`, `scroll_thumb`, `scroll_w` (0 = none) |
| Menu layout (screen px, text y = baselines) | `menu_x0/x1`, `pad`, `title_y`, `tab_y`, `sep_y`, `items_y`, `row_h`, `label_x`, `value_x`, `footer_pad` |
| Decorations (printf formats) | `value_fmt` (`"< %s >"`), `tab_fmt`, `tab_fmt_single`, `footer_multi`, `footer_single`, `more` (text scroll markers, `""` = none) |

Styles also carry the HUD colours (`hud_title`, `hud_text`, `hud_accent`, `hud_shadow`, `hud_backdrop`), the gauge colours (`gauge_bg`, `gauge_fill`, `gauge_warn`), `panel2` for a vertical gradient, and the text box: `dialog_text` (the dialog palette's `text` colour; the others reuse `hud_accent`, `hilite`, `title`, `disabled`), the box `tb_x0/y0/x1/y1`, `tb_pad`, `tb_lines` and the typewriter speed `tb_cps` (`TEXTBOX_LAYOUT` holds the shared values).

| Built-in style | Look |
|---|---|
| `ui_style_debug` | the engine's original look: translucent black box, yellow cursor row, grey rows, thin scroll bar; HUD text with a black shadow |
| `ui_style_classic` | classic RPG window: blue vertical gradient, 2 px white frame, white text, gold highlights, a translucent white cursor bar; HUD panels on dark blue backdrops |
| `ui_style_minimal` | dark and quiet: near-black panel, 1 px gold frame and separator, cream text, gold cursor bar, values without arrows; HUD text with a shadow, no backdrop |

`ui_styles[UI_STYLE_COUNT]` lists them for a picker. The demo's **Settings → UI Style** item switches the menu and the HUD live, even while the menu is open (`menu_view_set_style()` re-lays out and re-renders the menu).

To add a style: copy one of the definitions in `ui_style.c` (`MENU_LAYOUT` holds the shared metrics), change what you need, add it to `ui_styles[]` and raise `UI_STYLE_COUNT`, and add its name and value to `ui_style_names[]` / `ui_style_values[]` in the demo's options table, `src/scenes/game_settings.c` (a static assert checks them against `UI_STYLE_COUNT`; the demo hands the choice to `menu_driver_set_style()`). Keep text slots apart when changing metrics: slot boxes must not overlap.

## Primitives (`ui_draw.h`)

Drawn every frame as RDP rectangles, never triangles:
- **Opaque** colours use fill mode.
- **Translucent** colours use standard mode with a flat combiner and the blender. `rdpq_fill_rectangle` works in either mode.

| Function | Draws |
|---|---|
| `ui_rect(color, x0, y0, x1, y1)` | a filled rectangle (skipped when alpha is 0) |
| `ui_vgradient(top, bottom, x0, y0, x1, y1)` | a vertical gradient as 8 horizontal bands (a flat rectangle if the colours match) |
| `ui_frame(color, t, x0, y0, x1, y1)` | a frame `t` px thick inside the rectangle |
| `ui_gauge(bg, fill, fraction, x0, y0, x1, y1)` | a horizontal bar filled to `fraction` |

## MenuView

```c
static MenuView view;
menu_view_init(&view, &ui_style_debug, true);   // once; cached
...
menu_draw(&menu, &view);                         // every frame (draws only when open)
```

Each frame, `menu_draw()` compares what the view last drew with the model: tab, scroll offset, cursor, item count, and each visible row's value and disabled state. Only if something differs does it refresh the slot text, and the layer then re-renders only the slots whose strings or colours changed. A cursor move re-renders 4 slots (two rows × label and value); a tab switch re-renders the whole panel.

Because the view compares against the model, values written by `menu_set_value()` or directly into the `Menu` show up the same way.

A tab without an enabled item has no cursor (`MENU_NO_CURSOR`, D40; [MENU_SYSTEM.md](MENU_SYSTEM.md)): every row is drawn in the `disabled` colour, no label is lit and there is no cursor bar. The view reads rows from the scroll offset clamped into the tab's items, so a bad offset written into the `Menu` cannot make it read outside them.

**Lifetime of the text cache.** `menu_view_free()` releases the layer's surface (through `engine_call_after_rdp()`); the view keeps its style and slots, and the next `menu_draw()` allocates a new surface and renders the whole panel. The demo does this for the Start menu (Phase 3 S12b): the cache exists only while the menu is open, so the ~98 KB are free during play.
- **Heap (ares, debug build, the demo):** 926,032 B with the menu never opened, 1,024,248 B while it is open (+98,216), 926,032 B after it closed, and back to 926,032 after each of 10 open → close cycles. Before S12b it stayed at 1,024,248 once the menu had been opened.
- **The opening frame** now renders the whole tab, like a tab switch, plus the allocation and a clear of the surface. In ares: `menu_draw()` 2.84–2.98 ms on every open (12 opens), against 2.30–2.41 ms for a tab switch and, before S12b, 0.40 ms for a reopen on the tab the menu was closed on (2.37 ms after closing on another tab; the first open of the session cost 2.9 ms already). The frame's CPU time in the demo: 7.9–8.2 ms, under the 16.7 ms budget. ares times text lower than the A3D does, so judge the console's numbers on the console: there, a full panel cost ~4 ms (the direct menu, Bench = UI S5.1) and a tab switch frame came to ~12 ms in the demo's view (ROADMAP_v2 §6.3, before the D41 reference); the opening frame should cost about the same.
- Closing and reopening the menu within a frame or two briefly holds both surfaces (+98 KB) until the RDP has passed the old one; so does a style change while the menu is open.

What is drawn every frame, as rectangles:
- the panel, frame and separator;
- the cursor bar, if the style has one;
- the scroll bar. On tabs longer than the 7 visible rows, a track runs beside the rows; the thumb's height is the visible share and its position is the scroll offset.

The panel height follows the tab's row count, and a change of row count re-lays out the slots.

## HudPanel

```c
static HudPanel hud;
hud_panel_init(&hud, 0, 186, 320, 38, true, 10, 2);   // x, y, w, h, cached, refresh frames, budget
int fps = hud_panel_line(&hud, 4, 220, 172, FONT_UI_MONO, ALIGN_LEFT);   // left, baseline, width
...
if (hud_panel_due(&hud))                               // true every 10th frame
    hud_panel_setf(&hud, fps, style->hud_accent, "FPS: %.0f", fps_value);
hud_panel_draw(&hud, style);                           // backdrop, shadow and the cached text
```

A panel is a `UiLayer` at a screen position with a refresh rate (`hud_panel_set()` takes a ready string, `hud_panel_setf()` a format). Content is gathered and formatted only when the panel is due, and a line re-renders only if its text changed. The demo HUD is two panels, both refreshing every 10 frames (~6 Hz) with a budget of 2 lines per frame:
- a title panel (20, 10, 280 × 14);
- a bottom band (0, 186, 320 × 38) with three readouts on the left and three right-aligned.

The camera raycast and the visible-object count behind the readouts run only on refresh frames. A CPU-budget gauge (`ui_gauge`, red above 90 %) sits under the FPS line.

A line's box runs from 8 px above its baseline (10 for `FONT_UI_VAR`) to 4 px below. The title panel is sized so the at01 glyphs (rows 13–20 for baseline 20) sit centred in a style's backdrop.

## Debug overlay

The overlay pages (`src/debug/overlay.c`) use a cached `UiLayer` with one slot per text row (20 rows, 10 px pitch, `FONT_UI_MONO`, budget 6 rows per frame). Rows are recomputed every 15 frames. Unchanged rows (labels, idle values) never re-render, and the page is drawn every frame as one blit plus its panel and bars. The layer (~120 KB) is freed when the overlay is Off.

## Measured cost

See [BENCHMARKS.md](BENCHMARKS.md), "Phase 2 · S5.1". Bench = UI draws a copy of the Start menu over the floor and 16 pillars:
- directly (mode 0) or cached (mode 1);
- with no input, a cursor move every 8 frames, a value change every 2 frames, a tab switch every 30 frames, or a close and reopen every 100 frames.

Steps 40/41 draw a demo-like HUD direct or cached; steps 50/51 play the demo conversation in the text box at reading pace or skipping (a new page every few frames). `BENCH_PROF` rows carry `menu_us`, `hud_us` and `dialog_us`.

## Limits

- Fonts: ids 1–4 are the engine's, `FONT_GAME_COUNT` (4) more for the game (`text.h`, raise it with a define); the widgets' text boxes fit fonts of the built-in fonts' size ([Fonts](#fonts)).
- Cached text needs plain monochrome fonts, and RGBA16 layers keep 1-bit alpha: anti-aliased fonts would lose their smooth edges.
- A change frame still pays the full text cost of what changed. With the RDP validator on, text costs ~4× more, so cursor moves can overrun the frame, and the screen tears while the validator is on (D18, DEBUGGING.md).
- 24 slots per layer, 39 bytes of text per slot.

## Source files

| File | Purpose |
|---|---|
| [src/ui/text.h](../src/ui/text.h), [src/ui/text.c](../src/ui/text.c) | fonts, `text_draw` |
| [src/ui/ui_style.h](../src/ui/ui_style.h), [src/ui/ui_style.c](../src/ui/ui_style.c) | `UiStyle`, the three built-in styles |
| [src/ui/ui_draw.h](../src/ui/ui_draw.h), [src/ui/ui_draw.c](../src/ui/ui_draw.c) | rectangles, frames, gauges |
| [src/ui/ui_layer.h](../src/ui/ui_layer.h), [src/ui/ui_layer.c](../src/ui/ui_layer.c) | cached text slots |
| [src/ui/ui_blit.h](../src/ui/ui_blit.h), [src/ui/ui_blit.c](../src/ui/ui_blit.c) | how a layer blit is split for the RDP validator (pure; [tests/host/test_ui_blit.c](../tests/host/test_ui_blit.c)) |
| [src/ui/menu_view.h](../src/ui/menu_view.h), [src/ui/menu_view.c](../src/ui/menu_view.c) | menu drawing |
| [src/ui/ui_hud.h](../src/ui/ui_hud.h), [src/ui/ui_hud.c](../src/ui/ui_hud.c) | HUD panels |
| [src/ui/textbox.h](../src/ui/textbox.h), [src/ui/textbox.c](../src/ui/textbox.c) | dialog text box |
| [assets/fonts/](../assets/fonts/) | TTF sources for the UI fonts, with their licences |

#ifndef TEXT_H
#define TEXT_H

#include <libdragon.h>

// Font registry IDs (1-255, 0 reserved by libdragon). Which of the engine's
// four load is EngineConfig.fonts (engine/engine_setup.h: ENGINE_FONTS_DEBUG,
// ENGINE_FONTS_UI; both by default)
#define FONT_DEBUG_MONO  1    // libdragon builtin, outlined
#define FONT_DEBUG_VAR   2    // libdragon builtin, outlined
#define FONT_UI_MONO     3    // assets/fonts/monogram.ttf, plain (cached UI text)
#define FONT_UI_VAR      4    // assets/fonts/at01.ttf, plain (cached UI text)

// Where the UI fonts are in the ROM: the Makefile builds assets/fonts/*.ttf
// into every game's rom:/fonts/
#define TEXT_FONT_UI_MONO_PATH  "rom:/fonts/monogram.font64"
#define TEXT_FONT_UI_VAR_PATH   "rom:/fonts/at01.font64"

// Ids a game loads its own fonts into (text_load_font): FONT_GAME(0) ..
// FONT_GAME(FONT_GAME_COUNT - 1). The engine never registers anything there.
// A game that needs more raises FONT_GAME_COUNT (one 4-byte pointer and a
// 5-byte colour cache entry per id; ids stop at 255).
#define FONT_GAME_FIRST  5
#ifndef FONT_GAME_COUNT
#define FONT_GAME_COUNT  4
#endif
#define FONT_GAME(n)     (FONT_GAME_FIRST + (n))
_Static_assert(FONT_GAME_FIRST + FONT_GAME_COUNT - 1 <= 255, "font ids are bytes");

typedef struct {
    float x, y;              // Screen position (text baseline)
    int16_t width;           // Bounding box width in px (0 = unbounded)
    int16_t height;          // Bounding box height in px (0 = unbounded)
    uint8_t font_id;         // Registered font ID (FONT_DEBUG_MONO, etc.)
    color_t color;           // Text color (RGBA32)
    rdpq_align_t align;      // ALIGN_LEFT / ALIGN_CENTER / ALIGN_RIGHT
    rdpq_valign_t valign;    // VALIGN_TOP / VALIGN_CENTER / VALIGN_BOTTOM
    rdpq_textwrap_t wrap;    // WRAP_NONE / WRAP_WORD / WRAP_CHAR / WRAP_ELLIPSES
} TextBoxConfig;

// Loads the engine's fonts named by `fonts` (ENGINE_FONTS_* bits,
// engine/engine_setup.h) and registers them; engine_init_ex() calls it with
// EngineConfig.fonts. A UI font file missing from the ROM is logged (debug
// builds) and left out, never an assert.
void text_init(unsigned fonts);
// Draws in a registered font. A font that is not loaded (left out by
// EngineConfig.fonts, or a game font freed) draws nothing: debug builds log
// it once
void text_draw(const TextBoxConfig *config, const char *str);

// Register a fixed color as a style of a font, for inline "^xx" style switches
// in a single multi-line text call (much cheaper than one call per line).
// Style 0 is white and style 1 is rewritten by every text_draw() call.
void text_set_style(uint8_t font_id, uint8_t style_id, color_t color);
void text_draw_fmt(const TextBoxConfig *config, const char *fmt, ...);

// Render a paragraph laid out with rdpq_paragraph_build. Use this instead of
// rdpq_paragraph_render: it sets the render mode first (see begin_text in
// text.c; rendering right after a fill-mode clear breaks later text).
void text_render_paragraph(const rdpq_paragraph_t *p, float x, float y);

// --- A game's own fonts (docs/UI.md, "Fonts") ---

// Loads a font64 file ("rom:/fonts/<name>.font64", built by the Makefile from
// assets/fonts/<name>.ttf) and registers it under a game font id
// (FONT_GAME(n)), after engine_init(), from init or update code (on_init,
// on_update, the app's on_frame), never from a draw callback. A font already
// in that id is freed first. Usable at once by text_draw(), UI layers and HUD
// lines (by id) and, through a UiStyle's font fields, by the menu and the
// text box. False, with a debug log and nothing registered, when the id is
// not a game id, the file does not exist, or a frame is being drawn; a file
// of another libdragon version asserts in libdragon.
bool text_load_font(int id, const char *rom_path);
// Unregisters a game font and frees it once the RDP is past every frame that
// used it (engine_call_after_rdp). Nothing for an empty or non-game id. What
// then happens to text that still names the id: text_draw() and UI layers
// (menu rows, HUD lines) draw nothing (debug builds log it once); the text
// box draws in its built-in dialog font (FONT_UI_VAR) instead.
void text_free_font(int id);
// Whether a font is registered under the id (built-in or game)
bool text_font_loaded(int id);

// Frees every font, the game's included
void text_cleanup(void);

#endif

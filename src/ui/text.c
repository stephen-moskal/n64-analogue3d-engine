#include "text.h"
#include "../render/tmem.h"
#include "../engine/engine.h"
#include "../debug/engine_debug.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

// The display boots with FILTERS_RESAMPLE (no VI anti-aliasing), so rdpq_text's
// default "AA fix" (a transparent rectangle drawn behind every print, with its
// own mode change) protects against nothing: off for every call. Since Phase 3
// S11a the player can select the VI's AA modes (Settings > VI Filter,
// docs/DISPLAY.md). The UI fonts (FONT_UI_*) are drawn without coverage and
// need no fix there; the outlined debug fonts carry edge coverage the VI may
// filter. If the console shows their edges smeared in the AA modes, make this
// follow the display's filter instead of turning it on everywhere.
#define TEXT_AA_FIX 0

static rdpq_font_t *font_mono = NULL;
static rdpq_font_t *font_var = NULL;
static rdpq_font_t *font_ui_mono = NULL;
static rdpq_font_t *font_ui_var = NULL;

// The game's fonts (text_load_font), by FONT_GAME(n)
static rdpq_font_t *font_game[FONT_GAME_COUNT];

// Style 1 is rewritten per call with the call's colour; remember the last
// colour per font so an unchanged colour skips the write. Every id the engine
// or a game registers has an entry.
#define TEXT_MAX_FONTS (FONT_GAME_FIRST + FONT_GAME_COUNT)
static uint32_t style1_color[TEXT_MAX_FONTS];
static bool     style1_valid[TEXT_MAX_FONTS];

// A file in the ROM's filesystem, looked up without opening it: no heap
// block, so the fonts' memory lands where it always did
static bool rom_file_exists(const char *path) {
    static const char prefix[] = "rom:/";
    if (strncmp(path, prefix, sizeof(prefix) - 1) != 0) return false;
    return dfs_rom_addr(path + sizeof(prefix) - 1) != 0;
}

// One UI font from the ROM, registered under `id`; NULL with a log line when
// the ROM does not hold the file (libdragon's loader would assert)
static rdpq_font_t *load_ui_font(uint8_t id, const char *path) {
    if (!rom_file_exists(path)) {
        ENGINE_LOG("text_init: %s is not in the ROM: font %d not loaded, text in it is not drawn "
                   "(the Makefile packs assets/fonts/ into every game's ROM)\n", path, id);
        return NULL;
    }
    rdpq_font_t *font = rdpq_font_load(path);
    rdpq_text_register_font(id, font);
    return font;
}

void text_init(unsigned fonts) {
    if (fonts & ENGINE_FONTS_DEBUG) {
        font_mono = rdpq_font_load_builtin(FONT_BUILTIN_DEBUG_MONO);
        font_var  = rdpq_font_load_builtin(FONT_BUILTIN_DEBUG_VAR);

        rdpq_text_register_font(FONT_DEBUG_MONO, font_mono);
        rdpq_text_register_font(FONT_DEBUG_VAR,  font_var);
    }

    // Plain versions of the same two fonts, for text cached in UI layers
    if (fonts & ENGINE_FONTS_UI) {
        font_ui_mono = load_ui_font(FONT_UI_MONO, TEXT_FONT_UI_MONO_PATH);
        font_ui_var  = load_ui_font(FONT_UI_VAR, TEXT_FONT_UI_VAR_PATH);
    }

    // Style 0: default white
    if (fonts & ENGINE_FONTS_DEBUG) {
        rdpq_font_style(font_mono, 0, &(rdpq_fontstyle_t){
            .color = RGBA32(0xFF, 0xFF, 0xFF, 0xFF),
        });
        rdpq_font_style(font_var, 0, &(rdpq_fontstyle_t){
            .color = RGBA32(0xFF, 0xFF, 0xFF, 0xFF),
        });
    }
    for (int i = 0; i < TEXT_MAX_FONTS; i++) style1_valid[i] = false;
}

static rdpq_font_t *font_of(uint8_t font_id) {
    if (font_id == FONT_DEBUG_MONO) return font_mono;
    if (font_id == FONT_DEBUG_VAR)  return font_var;
    return (rdpq_font_t *)rdpq_text_get_font(font_id);
}

void text_set_style(uint8_t font_id, uint8_t style_id, color_t color) {
    rdpq_font_t *font = font_of(font_id);
    if (!font) return;
    rdpq_font_style(font, style_id, &(rdpq_fontstyle_t){ .color = color });
    if (style_id == 1 && font_id < TEXT_MAX_FONTS) style1_valid[font_id] = false;
}

static bool game_font_id(int id);

// Text in a font that is not loaded: debug builds say so once per font id,
// with what would load it
static void log_missing_font(uint8_t font_id) {
#if ENGINE_DEBUG
    static uint32_t logged[256 / 32];
    if (logged[font_id / 32] & (1u << (font_id % 32))) return;
    logged[font_id / 32] |= 1u << (font_id % 32);
    if (font_id == FONT_DEBUG_MONO || font_id == FONT_DEBUG_VAR)
        ENGINE_LOG("text_draw: font %d (FONT_DEBUG_*) is not loaded: its text is not drawn (EngineConfig.fonts "
                   "without ENGINE_FONTS_DEBUG) (logged once per font)\n", font_id);
    else if (font_id == FONT_UI_MONO || font_id == FONT_UI_VAR)
        ENGINE_LOG("text_draw: font %d (FONT_UI_*) is not loaded: its text is not drawn (EngineConfig.fonts "
                   "without ENGINE_FONTS_UI, or its rom:/fonts/ file missing) (logged once per font)\n", font_id);
    else if (game_font_id(font_id))
        ENGINE_LOG("text_draw: font %d (FONT_GAME(%d)) is not loaded: its text is not drawn (text_load_font() not "
                   "called yet, or the font freed) (logged once per font)\n", font_id, font_id - FONT_GAME_FIRST);
    else
        ENGINE_LOG("text_draw: no font registered under id %d: its text is not drawn (the engine registers "
                   "FONT_DEBUG_*, FONT_UI_* and FONT_GAME(n) only) (logged once per font)\n", font_id);
#else
    (void)font_id;
#endif
}

// Point style 1 of the font at the colour; false if the font is not loaded
// (the text is then not drawn: debug builds say so once per font)
static bool use_color(uint8_t font_id, color_t color) {
    rdpq_font_t *font = font_of(font_id);
    if (!font) {
        log_missing_font(font_id);
        return false;
    }
    uint32_t packed = color_to_packed32(color);
    if (font_id < TEXT_MAX_FONTS && style1_valid[font_id] && style1_color[font_id] == packed)
        return true;
    rdpq_font_style(font, 1, &(rdpq_fontstyle_t){ .color = color });
    if (font_id < TEXT_MAX_FONTS) {
        style1_color[font_id] = packed;
        style1_valid[font_id] = true;
    }
    return true;
}

// The font sets its render mode inside a recorded rspq block, which the CPU
// side of rdpq does not track: it would still believe the previous mode (fill
// from a panel line, copy from a UI layer blit) and emit the glyph rectangles
// for that mode, and the text comes out invisible. rdpq_text's AA-fix
// rectangle happened to set standard mode first; without it, set it here.
static void begin_text(void) {
    if (!TEXT_AA_FIX) rdpq_set_mode_standard();
    tmem_invalidate();          // the glyph atlases load over TMEM from address 0 (render/tmem.h)
}

static rdpq_textparms_t parms_of(const TextBoxConfig *config) {
    return (rdpq_textparms_t){
        .style_id       = 1,
        .width          = config->width,
        .height         = config->height,
        .align          = config->align,
        .valign         = config->valign,
        .wrap           = config->wrap,
        .disable_aa_fix = !TEXT_AA_FIX,
    };
}

void text_draw(const TextBoxConfig *config, const char *str) {
    if (!use_color(config->font_id, config->color)) return;
    begin_text();
    rdpq_textparms_t parms = parms_of(config);
    rdpq_text_print(&parms, config->font_id, config->x, config->y, str);
}

void text_draw_fmt(const TextBoxConfig *config, const char *fmt, ...) {
    if (!use_color(config->font_id, config->color)) return;
    begin_text();
    rdpq_textparms_t parms = parms_of(config);
    va_list args;
    va_start(args, fmt);
    rdpq_text_vprintf(&parms, config->font_id, config->x, config->y, fmt, args);
    va_end(args);
}

void text_render_paragraph(const rdpq_paragraph_t *p, float x, float y) {
    begin_text();
    rdpq_paragraph_render(p, x, y);
}

// --- A game's own fonts ---

static bool game_font_id(int id) {
    return id >= FONT_GAME_FIRST && id < FONT_GAME_FIRST + FONT_GAME_COUNT;
}

// libdragon's loader asserts on a missing file; a game's font is content the
// game may get wrong, so the check is here and fails softly
static bool file_exists(const char *path) {
    FILE *f = path ? fopen(path, "rb") : NULL;
    if (!f) return false;
    fclose(f);
    return true;
}

// The glyph atlases may still be read by frames the RDP has not drawn yet
static void font_free_after_rdp(void *font) {
    rdpq_font_free(font);
}

bool text_load_font(int id, const char *rom_path) {
    if (!game_font_id(id)) {
        ENGINE_LOG("text_load_font(%d, %s): not a game font id (FONT_GAME(0)..FONT_GAME(%d), %d..%d; "
                   "FONT_GAME_COUNT = %d)\n", id, rom_path ? rom_path : "NULL", FONT_GAME_COUNT - 1,
                   FONT_GAME_FIRST, FONT_GAME_FIRST + FONT_GAME_COUNT - 1, FONT_GAME_COUNT);
        return false;
    }
    // Loading builds the font's rspq blocks, which libdragon refuses (an
    // assert) while the engine records a frame: draw callbacks run then
    if (engine_frame_recording()) {
        ENGINE_LOG("text_load_font(%d, %s): called while a frame is drawn: load fonts from init or update "
                   "code (on_init, on_update, on_frame), not from a draw callback\n", id,
                   rom_path ? rom_path : "NULL");
        return false;
    }
    if (!file_exists(rom_path)) {
        ENGINE_LOG("text_load_font(%d, %s): no such file (fonts are built from assets/fonts/*.ttf into "
                   "rom:/fonts/*.font64)\n", id, rom_path ? rom_path : "NULL");
        return false;
    }
    text_free_font(id);
    rdpq_font_t *font = rdpq_font_load(rom_path);
    font_game[id - FONT_GAME_FIRST] = font;
    rdpq_text_register_font((uint8_t)id, font);
    style1_valid[id] = false;
    return true;
}

void text_free_font(int id) {
    if (!game_font_id(id)) return;
    rdpq_font_t *font = font_game[id - FONT_GAME_FIRST];
    if (!font) return;
    rdpq_text_unregister_font((uint8_t)id);
    font_game[id - FONT_GAME_FIRST] = NULL;
    style1_valid[id] = false;
    engine_call_after_rdp(font_free_after_rdp, font);
}

bool text_font_loaded(int id) {
    return id > 0 && id <= 255 && font_of((uint8_t)id) != NULL;
}

void text_cleanup(void) {
    if (font_mono) {
        rdpq_text_unregister_font(FONT_DEBUG_MONO);
        rdpq_font_free(font_mono);
        font_mono = NULL;
    }
    if (font_var) {
        rdpq_text_unregister_font(FONT_DEBUG_VAR);
        rdpq_font_free(font_var);
        font_var = NULL;
    }
    if (font_ui_mono) {
        rdpq_text_unregister_font(FONT_UI_MONO);
        rdpq_font_free(font_ui_mono);
        font_ui_mono = NULL;
    }
    if (font_ui_var) {
        rdpq_text_unregister_font(FONT_UI_VAR);
        rdpq_font_free(font_ui_var);
        font_ui_var = NULL;
    }
    for (int i = 0; i < FONT_GAME_COUNT; i++) {
        if (!font_game[i]) continue;
        rdpq_text_unregister_font((uint8_t)FONT_GAME(i));
        rdpq_font_free(font_game[i]);
        font_game[i] = NULL;
    }
    for (int i = 0; i < TEXT_MAX_FONTS; i++) style1_valid[i] = false;
}

#ifndef ENGINE_SETUP_H
#define ENGINE_SETUP_H

/*
 * What engine_init_ex() sets up (engine.h; docs/ENGINE.md, "Configuration"):
 * the subsystems a game may leave out, the fonts it loads, and the display's
 * state at boot. engine_init() is engine_init_ex(&ENGINE_CONFIG_DEFAULT).
 *
 *   engine_init_ex(&ENGINE_CONFIG(.title = "My Game", .audio = false));
 *
 * Start from ENGINE_CONFIG(...) and name only what differs: a zero-filled
 * EngineConfig is not the default (no audio, no fonts, VI filter Off).
 * ENGINE_CONFIG_DEFAULT_FIELDS starts a braced initialiser of your own, for
 * a static config. Overriding a default warns under -Wextra
 * (-Woverride-init; not on in this build).
 *
 * Not here on purpose: the resolution, the colour depth and the framebuffer
 * count. The pinned render code folds engine_config.h's constants into its
 * per-vertex arithmetic, so they are build constants (docs/CONFIG.md, "The
 * screen resolution").
 *
 * Pure (no libdragon): the defaults and the range checks are host-tested
 * (tests/host/test_engine_setup.c).
 */

#include <stdbool.h>
#include <stdint.h>
#include "display_opts.h"
#include "../audio/audio.h"

// EngineConfig.fonts: the engine's fonts engine_init_ex() loads (ui/text.h)
#define ENGINE_FONTS_DEBUG  0x01    // FONT_DEBUG_MONO, FONT_DEBUG_VAR: libdragon's built-in outlined
                                    // fonts (code, no ROM file): drawn straight to the screen
#define ENGINE_FONTS_UI     0x02    // FONT_UI_MONO, FONT_UI_VAR: rom:/fonts/monogram.font64 and at01.font64,
                                    // plain: the menu, HUD panels, the text box, the debug overlay
#define ENGINE_FONTS_ALL    (ENGINE_FONTS_DEBUG | ENGINE_FONTS_UI)
#define ENGINE_FONTS_NONE   0

typedef struct {
    // The game's name: one log line when the engine starts (debug builds).
    // NULL: no line. The engine's own banner (engine_run) names the engine
    // and the build either way.
    const char     *title;
    // Bring up audio: libdragon's audio and mixer (about 15 KB of heap, docs/
    // ENGINE.md, "Configuration"), the mix each frame, the bank's effects
    // opened. false: none of it, and every snd_* call is a silent no-op.
    bool            audio;
    // A sound bank to register before the audio starts: what snd_set_bank()
    // before engine_init_ex() does (the table must have static storage).
    // NULL: the registration is left as it is (snd_set_bank() may have run).
    const SoundDef *sound_bank;
    int             sound_count;    // the bank's rows (SND_BANK's count)
    // ENGINE_FONTS_* bits: which engine fonts load. A font left out saves
    // its heap (the UI pair's files stay in the ROM, about 2 KB); text in it
    // is not drawn (debug builds log it once per font).
    uint8_t         fonts;
    // The display at boot (docs/DISPLAY.md); engine_set_vi_filter() and
    // engine_set_gamma() change it later
    DisplayFilter   vi_filter;
    DisplayGamma    gamma;
    // The frame-rate cap at boot: 0 (the display's rate) or a divisor of it,
    // as engine_set_fps_limit() takes; one it refuses is logged and 0 runs
    int             fps_limit;
    // vi_filter, gamma and fps_limit are the state until the game changes
    // it. A game whose options table offers these settings applies the
    // table's defaults at its first scene update (menu_driver_begin() marks
    // every option changed, engine_options_apply() applies them), so keep
    // each option's default equal to the boot value, or set the boot value
    // here only in a game without that option.
} EngineConfig;

#define ENGINE_CONFIG_DEFAULT_FIELDS \
    .audio = true, .fonts = ENGINE_FONTS_ALL, .vi_filter = DISPLAY_FILTER_DEFAULT, .gamma = DISPLAY_GAMMA_DEFAULT
#define ENGINE_CONFIG(...)     ((EngineConfig){ENGINE_CONFIG_DEFAULT_FIELDS, __VA_ARGS__})
#define ENGINE_CONFIG_DEFAULT  ENGINE_CONFIG()

// What engine_config_check() corrected (bits)
enum {
    ENGINE_CONFIG_FIXED_FILTER = 1 << 0,    // vi_filter out of range: DISPLAY_FILTER_DEFAULT
    ENGINE_CONFIG_FIXED_GAMMA  = 1 << 1,    // gamma out of range: DISPLAY_GAMMA_DEFAULT
    ENGINE_CONFIG_FIXED_FONTS  = 1 << 2,    // bits that name no font: dropped
    ENGINE_CONFIG_FIXED_BANK   = 1 << 3,    // a bank without rows, or rows without a bank: no bank
    ENGINE_CONFIG_FIXED_FPS    = 1 << 4,    // a negative cap: 0
};

// The config engine_init_ex() runs with: `in` with every field brought into
// range (NULL: ENGINE_CONFIG_DEFAULT). Returns what it corrected, 0 when
// nothing; engine_init_ex() logs each correction (debug builds). Whether a
// cap divides the display's rate is engine_set_fps_limit()'s check: the rate
// is not known before display_init().
unsigned engine_config_check(const EngineConfig *in, EngineConfig *out);

#endif

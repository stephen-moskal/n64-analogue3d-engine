#include "engine_setup.h"
#include <stddef.h>

unsigned engine_config_check(const EngineConfig *in, EngineConfig *out) {
    *out = in ? *in : ENGINE_CONFIG_DEFAULT;
    unsigned fixed = 0;
    if (out->vi_filter < 0 || out->vi_filter >= DISPLAY_FILTER_COUNT) {
        out->vi_filter = DISPLAY_FILTER_DEFAULT;
        fixed |= ENGINE_CONFIG_FIXED_FILTER;
    }
    if (out->gamma < 0 || out->gamma >= DISPLAY_GAMMA_COUNT) {
        out->gamma = DISPLAY_GAMMA_DEFAULT;
        fixed |= ENGINE_CONFIG_FIXED_GAMMA;
    }
    if (out->fonts & ~ENGINE_FONTS_ALL) {
        out->fonts &= ENGINE_FONTS_ALL;
        fixed |= ENGINE_CONFIG_FIXED_FONTS;
    }
    // A bank is a table and its rows together; half of one registers nothing
    // rather than reading a table of the wrong length
    if ((out->sound_bank != NULL) != (out->sound_count > 0)) {
        out->sound_bank = NULL;
        out->sound_count = 0;
        fixed |= ENGINE_CONFIG_FIXED_BANK;
    }
    if (out->fps_limit < 0) {
        out->fps_limit = 0;
        fixed |= ENGINE_CONFIG_FIXED_FPS;
    }
    return fixed;
}

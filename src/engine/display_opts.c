#include "display_opts.h"

// The display options' mapping and change tracker (display_opts.h). The
// table restates what libdragon's apply_display_vi_config() (display.c) does
// for each preset on a 16-bit framebuffer: the anti-alias presets fetch
// always there (fetch-on-need is for 32 bpp) and always add the divot filter.

typedef struct {
    int         preset;     // filter_options_t
    uint32_t    ctrl;       // VI_CTRL bits it sets
    const char *name;
    const char *words;
} FilterDef;

static const FilterDef filters[DISPLAY_FILTER_COUNT] = {
    [DISPLAY_FILTER_OFF]         = { DISPLAY_LD_FILTERS_DISABLED, DISPLAY_CTRL_AA_NONE,
                                     "off", "no filter (sharp)" },
    [DISPLAY_FILTER_BILINEAR]    = { DISPLAY_LD_FILTERS_RESAMPLE, DISPLAY_CTRL_AA_RESAMPLE,
                                     "bilinear", "bilinear" },
    [DISPLAY_FILTER_AA]          = { DISPLAY_LD_FILTERS_RESAMPLE_ANTIALIAS,
                                     DISPLAY_CTRL_AA_FETCH_ALWAYS | DISPLAY_CTRL_DIVOT,
                                     "aa", "AA+divot" },
    [DISPLAY_FILTER_AA_DEDITHER] = { DISPLAY_LD_FILTERS_RESAMPLE_ANTIALIAS_DEDITHER,
                                     DISPLAY_CTRL_AA_FETCH_ALWAYS | DISPLAY_CTRL_DIVOT | DISPLAY_CTRL_DEDITHER,
                                     "aa_dedither", "AA+divot+dedither" },
};

typedef struct {
    uint32_t    bits;       // gamma_t: VI_CTRL bits
    const char *name;
    const char *words;
} GammaDef;

static const GammaDef gammas[DISPLAY_GAMMA_COUNT] = {
    [DISPLAY_GAMMA_OFF]    = { 0,                       "off",    "off" },
    [DISPLAY_GAMMA_ON]     = { DISPLAY_CTRL_GAMMA,      "on",     "on" },
    [DISPLAY_GAMMA_DITHER] = { DISPLAY_CTRL_GAMMA_BITS, "dither", "on+dither" },
};

static const FilterDef *filter_def(DisplayFilter f) {
    return (f >= 0 && f < DISPLAY_FILTER_COUNT) ? &filters[f] : &filters[DISPLAY_FILTER_DEFAULT];
}

static const GammaDef *gamma_def(DisplayGamma g) {
    return (g >= 0 && g < DISPLAY_GAMMA_COUNT) ? &gammas[g] : &gammas[DISPLAY_GAMMA_DEFAULT];
}

int display_filter_preset(DisplayFilter f) { return filter_def(f)->preset; }

uint32_t display_gamma_bits(DisplayGamma g) { return gamma_def(g)->bits; }

uint32_t display_ctrl_bits(DisplayFilter f, DisplayGamma g) {
    return filter_def(f)->ctrl | gamma_def(g)->bits;
}

uint32_t display_x_scale(DisplayFilter f) {
    // 1024 * 320 / 640; display.c raises it by one where it turns the
    // workaround on, after vi_show() has set it for the framebuffer
    return filter_def(f)->preset == DISPLAY_LD_FILTERS_DISABLED ? 0x201 : 0x200;
}

const char *display_filter_name(DisplayFilter f) {
    return (f >= 0 && f < DISPLAY_FILTER_COUNT) ? filters[f].name : "?";
}

const char *display_gamma_name(DisplayGamma g) {
    return (g >= 0 && g < DISPLAY_GAMMA_COUNT) ? gammas[g].name : "?";
}

const char *display_filter_words(DisplayFilter f) {
    return (f >= 0 && f < DISPLAY_FILTER_COUNT) ? filters[f].words : "?";
}

const char *display_gamma_words(DisplayGamma g) {
    return (g >= 0 && g < DISPLAY_GAMMA_COUNT) ? gammas[g].words : "?";
}

void display_tracker_init(DisplayTracker *t, DisplayFilter f, DisplayGamma g) {
    *t = (DisplayTracker){
        .filter = f, .gamma = g, .req_filter = f, .req_gamma = g,
        .pending = false, .wait = 0, .applied_after = 0,
    };
}

DisplayEvent display_tracker_step(DisplayTracker *t, uint32_t vi_ctrl) {
    if (t->filter != t->req_filter || t->gamma != t->req_gamma) {
        t->req_filter = t->filter;
        t->req_gamma = t->gamma;
        t->pending = true;
        t->wait = 0;
        t->applied_after = -1;
        return DISPLAY_EV_REQUEST;
    }
    if (!t->pending) return DISPLAY_EV_NONE;
    t->wait++;
    // No two choices set the same bits, so a match is this request. A request
    // that puts back what the VI still shows (changed again before the first
    // change landed) matches at once; libdragon then rewrites the same bits.
    if ((vi_ctrl & DISPLAY_CTRL_MASK) == display_ctrl_bits(t->req_filter, t->req_gamma)) {
        t->pending = false;
        t->applied_after = t->wait;
        return DISPLAY_EV_APPLIED;
    }
    if (t->wait >= DISPLAY_APPLY_TIMEOUT) {
        t->pending = false;
        return DISPLAY_EV_TIMEOUT;
    }
    return DISPLAY_EV_WAITING;
}

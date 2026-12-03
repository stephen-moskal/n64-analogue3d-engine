#include <string.h>
#include "test.h"
#include "engine/engine_setup.h"

// EngineConfig (src/engine/engine_setup.c, Wave 5 WC6): the default is what
// engine_init() set up before the config existed, ENGINE_CONFIG(...) keeps
// the defaults it does not name, and engine_config_check() brings every
// field into range.

static const SoundDef t_bank[] = {
    { "rom:/audio/sfx/a.wav64", SND_BUS_SFX, 1.0f, 0, 0.0f, 0.0f },
    { "rom:/audio/sfx/b.wav64", SND_BUS_SFX, 1.0f, 0, 0.0f, 0.0f },
};

// Field by field: padding bytes are not part of a config
static int same_config(const EngineConfig *a, const EngineConfig *b) {
    return a->title == b->title && a->audio == b->audio && a->sound_bank == b->sound_bank &&
           a->sound_count == b->sound_count && a->fonts == b->fonts && a->vi_filter == b->vi_filter &&
           a->gamma == b->gamma && a->fps_limit == b->fps_limit;
}

// What engine_init() brought up before EngineConfig: audio, the four fonts,
// the display Bilinear without gamma, no cap, no title, no bank
static void test_default(void) {
    const EngineConfig d = ENGINE_CONFIG_DEFAULT;
    CHECK(d.title == NULL);
    CHECK(d.audio);
    CHECK(d.sound_bank == NULL && d.sound_count == 0);
    CHECK(d.fonts == ENGINE_FONTS_ALL);
    CHECK((d.fonts & ENGINE_FONTS_DEBUG) && (d.fonts & ENGINE_FONTS_UI));
    CHECK(d.vi_filter == DISPLAY_FILTER_BILINEAR && d.vi_filter == DISPLAY_FILTER_DEFAULT);
    CHECK(d.gamma == DISPLAY_GAMMA_OFF && d.gamma == DISPLAY_GAMMA_DEFAULT);
    CHECK(d.fps_limit == 0);

    // The default passes the check untouched; so does NULL, which is the default
    EngineConfig out;
    memset(&out, 0xFE, sizeof(out));
    CHECK(engine_config_check(&d, &out) == 0);
    CHECK(same_config(&out, &d));
    memset(&out, 0xFE, sizeof(out));
    CHECK(engine_config_check(NULL, &out) == 0);
    CHECK(same_config(&out, &d));
}

// Named fields replace their defaults and leave the others alone; the
// static-table form gives the same
static void test_override(void) {
    const EngineConfig c = ENGINE_CONFIG(.title = "Game", .audio = false, .fonts = ENGINE_FONTS_UI);
    CHECK(c.title && strcmp(c.title, "Game") == 0);
    CHECK(!c.audio);
    CHECK(c.fonts == ENGINE_FONTS_UI);
    CHECK(c.vi_filter == DISPLAY_FILTER_DEFAULT && c.gamma == DISPLAY_GAMMA_DEFAULT && c.fps_limit == 0);

    static const EngineConfig s = { ENGINE_CONFIG_DEFAULT_FIELDS, .fps_limit = 30, .vi_filter = DISPLAY_FILTER_OFF };
    CHECK(s.audio && s.fonts == ENGINE_FONTS_ALL);
    CHECK(s.fps_limit == 30 && s.vi_filter == DISPLAY_FILTER_OFF);

    // A full config in range passes unchanged
    const EngineConfig f = ENGINE_CONFIG(.title = "Full", .audio = true, .sound_bank = t_bank, .sound_count = 2,
                                         .fonts = ENGINE_FONTS_NONE, .vi_filter = DISPLAY_FILTER_AA_DEDITHER,
                                         .gamma = DISPLAY_GAMMA_DITHER, .fps_limit = 20);
    EngineConfig out;
    CHECK(engine_config_check(&f, &out) == 0);
    CHECK(same_config(&out, &f));
}

// Out of range: each field corrected on its own, the others kept
static void test_check(void) {
    EngineConfig out;
    CHECK(engine_config_check(&ENGINE_CONFIG(.vi_filter = (DisplayFilter)DISPLAY_FILTER_COUNT, .audio = false),
                              &out) == ENGINE_CONFIG_FIXED_FILTER);
    CHECK(out.vi_filter == DISPLAY_FILTER_DEFAULT && !out.audio);
    CHECK(engine_config_check(&ENGINE_CONFIG(.vi_filter = (DisplayFilter)-1), &out) == ENGINE_CONFIG_FIXED_FILTER);

    CHECK(engine_config_check(&ENGINE_CONFIG(.gamma = (DisplayGamma)7, .fps_limit = 30), &out) == ENGINE_CONFIG_FIXED_GAMMA);
    CHECK(out.gamma == DISPLAY_GAMMA_DEFAULT && out.fps_limit == 30);

    CHECK(engine_config_check(&ENGINE_CONFIG(.fonts = 0xF2), &out) == ENGINE_CONFIG_FIXED_FONTS);
    CHECK(out.fonts == ENGINE_FONTS_UI);

    // A bank and its rows go together: either alone registers nothing
    CHECK(engine_config_check(&ENGINE_CONFIG(.sound_bank = t_bank), &out) == ENGINE_CONFIG_FIXED_BANK);
    CHECK(out.sound_bank == NULL && out.sound_count == 0);
    CHECK(engine_config_check(&ENGINE_CONFIG(.sound_count = 3), &out) == ENGINE_CONFIG_FIXED_BANK);
    CHECK(out.sound_bank == NULL && out.sound_count == 0);
    CHECK(engine_config_check(&ENGINE_CONFIG(.sound_bank = t_bank, .sound_count = -2), &out) == ENGINE_CONFIG_FIXED_BANK);
    CHECK(out.sound_bank == NULL && out.sound_count == 0);

    CHECK(engine_config_check(&ENGINE_CONFIG(.fps_limit = -30), &out) == ENGINE_CONFIG_FIXED_FPS);
    CHECK(out.fps_limit == 0);

    // Several at once: every bit, the rest of the config kept
    unsigned all = ENGINE_CONFIG_FIXED_FILTER | ENGINE_CONFIG_FIXED_GAMMA | ENGINE_CONFIG_FIXED_FONTS |
                   ENGINE_CONFIG_FIXED_BANK | ENGINE_CONFIG_FIXED_FPS;
    CHECK(engine_config_check(&ENGINE_CONFIG(.title = "T", .vi_filter = (DisplayFilter)9, .gamma = (DisplayGamma)9,
                                             .fonts = 0x80, .sound_count = 1, .fps_limit = -1), &out) == all);
    CHECK(out.title && strcmp(out.title, "T") == 0 && out.audio);
    CHECK(out.fonts == ENGINE_FONTS_NONE);
}

void run_engine_setup_tests(void) {
    RUN_TEST(test_default);
    RUN_TEST(test_override);
    RUN_TEST(test_check);
}

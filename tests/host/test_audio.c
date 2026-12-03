#include "test.h"
#include "audio/snd_mix.h"
#include <math.h>

// Sound module helpers (snd_mix.c): the bank lookup, voice stealing and
// positional gains.

static void test_bank_size(void) {
    static const SoundDef bank[3] = {
        { "rom:/audio/sfx/a.wav64", SND_BUS_SFX, 1.0f, 10, 0, 0 },
    };
    // No bank, an empty bank: the module takes nothing and stays silent
    CHECK(snd_bank_size(NULL, 3, SND_MAX_SOUNDS) == 0);
    CHECK(snd_bank_size(bank, 0, SND_MAX_SOUNDS) == 0);
    CHECK(snd_bank_size(bank, -1, SND_MAX_SOUNDS) == 0);
    CHECK(snd_bank_size(bank, 3, SND_MAX_SOUNDS) == 3);
    // A bank larger than the limit is cut there
    CHECK(snd_bank_size(bank, 3, 2) == 2);
    CHECK(snd_bank_size(bank, 3, 0) == 0);
}

static void test_bank_entry(void) {
    static const SoundDef bank[4] = {
        { "rom:/audio/sfx/a.wav64",   SND_BUS_SFX,   1.0f, 10, 0, 0 },   // id 0: a sound like any other
        { NULL,                       SND_BUS_SFX,   0.0f, 0,  0, 0 },   // id 1: unused
        { "rom:/audio/music/m.wav64", SND_BUS_MUSIC, 0.5f, 0,  0, 0 },   // id 2: a track
        { "rom:/audio/sfx/b.wav64",   SND_BUS_SFX,   0.8f, 20, 150.0f, 1200.0f },
    };
    CHECK(snd_bank_entry(bank, 4, 0, SND_BUS_SFX) == &bank[0]);
    CHECK(snd_bank_entry(bank, 4, 3, SND_BUS_SFX) == &bank[3]);
    CHECK(snd_bank_entry(bank, 4, 2, SND_BUS_MUSIC) == &bank[2]);
    CHECK(snd_bank_entry(bank, 4, 0, SND_BUS_MUSIC) == NULL);      // an effect is no track
    CHECK(snd_bank_entry(bank, 4, 2, SND_BUS_SFX) == NULL);        // a track is no effect
    CHECK(snd_bank_entry(bank, 4, 1, SND_BUS_SFX) == NULL);        // no path: unused id
    CHECK(snd_bank_entry(bank, 4, SND_NONE, SND_BUS_SFX) == NULL);
    CHECK(snd_bank_entry(bank, 4, 4, SND_BUS_SFX) == NULL);        // past the bank
    CHECK(snd_bank_entry(bank, 2, 3, SND_BUS_SFX) == NULL);        // past the rows taken
    CHECK(snd_bank_entry(NULL, 0, 0, SND_BUS_SFX) == NULL);        // no bank
    CHECK(snd_bank_entry(bank, 0, 0, SND_BUS_SFX) == NULL);        // an empty bank

    // The open effects' block: effect rows with a path, within the rows taken
    CHECK(snd_bank_effect_count(bank, 4) == 2);
    CHECK(snd_bank_effect_count(bank, 3) == 1);
    CHECK(snd_bank_effect_count(bank, 0) == 0);
    CHECK(snd_bank_effect_count(NULL, 4) == 0);
}

// SND_BANK passes the table's declared size (snd_set_bank is not in the host
// build: a stand-in macro captures what the call would receive)
static const SoundDef *bank_passed;
static int             count_passed;
#define snd_set_bank(b, n) (bank_passed = (b), count_passed = (n))
static void test_bank_macro(void) {
    static const SoundDef table[3] = {
        { "rom:/audio/sfx/a.wav64", SND_BUS_SFX, 1.0f, 10, 0, 0 },
    };
    SND_BANK(table);
    CHECK(bank_passed == table);
    CHECK(count_passed == 3);
}
#undef snd_set_bank

static void test_voice_choose(void) {
    SndVoiceSlot v[4] = {0};
    CHECK(snd_voice_choose(v, 4, 10) == 0);                // all free: the first

    v[0] = (SndVoiceSlot){ true, 10, 1 };
    v[1] = (SndVoiceSlot){ true, 20, 2 };
    CHECK(snd_voice_choose(v, 4, 10) == 2);                // a free voice beats stealing

    v[2] = (SndVoiceSlot){ true, 10, 3 };
    v[3] = (SndVoiceSlot){ true, 5,  4 };
    CHECK(snd_voice_choose(v, 4, 10) == 3);                // all busy: lowest priority first
    v[3].priority = 10;
    CHECK(snd_voice_choose(v, 4, 10) == 0);                // equal priority: the oldest (serial 1)
    CHECK(snd_voice_choose(v, 4, 20) == 0);                // higher priority steals the oldest low one
    CHECK(snd_voice_choose(v, 4, 1) == -1);                // everything is more important: drop

    SndVoiceSlot ui[2] = { { true, 20, 1 }, { true, 20, 2 } };
    CHECK(snd_voice_choose(ui, 2, 10) == -1);              // world sounds never cut UI sounds
}

static void test_spatial_gains(void) {
    vec3_t listener = {0, 0, 0}, right = {1, 0, 0};
    float l, r;

    // Straight ahead, inside min_dist: full volume, centred (equal power)
    snd_spatial_gains(listener, right, (vec3_t){0, 0, 50}, 100, 1000, &l, &r);
    CHECK_NEAR(l, 0.7071f, 1e-3);
    CHECK_NEAR(r, 0.7071f, 1e-3);
    CHECK_NEAR(l * l + r * r, 1.0f, 1e-3);                 // constant power

    // Hard right and hard left
    snd_spatial_gains(listener, right, (vec3_t){80, 0, 0}, 100, 1000, &l, &r);
    CHECK_NEAR(l, 0.0f, 1e-3);
    CHECK_NEAR(r, 1.0f, 1e-3);
    snd_spatial_gains(listener, right, (vec3_t){-80, 0, 0}, 100, 1000, &l, &r);
    CHECK_NEAR(l, 1.0f, 1e-3);
    CHECK_NEAR(r, 0.0f, 1e-3);

    // Distance: half way between min and max is half volume; beyond max silent
    snd_spatial_gains(listener, right, (vec3_t){0, 0, 550}, 100, 1000, &l, &r);
    CHECK_NEAR(sqrtf(l * l + r * r), 0.5f, 1e-3);
    snd_spatial_gains(listener, right, (vec3_t){0, 0, 1500}, 100, 1000, &l, &r);
    CHECK(l == 0.0f && r == 0.0f);

    // On the listener: centred, full volume
    snd_spatial_gains(listener, right, listener, 100, 1000, &l, &r);
    CHECK_NEAR(l, r, 1e-6);
    CHECK_NEAR(l * l + r * r, 1.0f, 1e-3);
}

void run_audio_tests(void) {
    RUN_TEST(test_bank_size);
    RUN_TEST(test_bank_entry);
    RUN_TEST(test_bank_macro);
    RUN_TEST(test_voice_choose);
    RUN_TEST(test_spatial_gains);
}

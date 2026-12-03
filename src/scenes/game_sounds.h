#ifndef GAME_SOUNDS_H
#define GAME_SOUNDS_H

// ============================================================
// The demo game's sounds
//
// Every sound this game plays: an id here and a row in game_sounds.c. The
// engine's sound module knows no particular sound: main.c registers this
// table with snd_set_bank() before engine_init(), and a sound's id is its
// row. Game code only uses these ids, never file paths. To add a sound, add
// an id, a row, and the WAV under assets/audio/sfx/ or assets/audio/music/
// (docs/AUDIO.md, docs/EXTENDING.md "Add a sound").
// ============================================================

#include "../audio/audio.h"

typedef enum {
    SOUND_NONE = 0,     // this game's "no sound": an empty row, never played

    // Menu SFX
    SFX_MENU_OPEN,
    SFX_MENU_CLOSE,
    SFX_MENU_NAV,
    SFX_MENU_SELECT,

    // Object interaction SFX
    SFX_OBJ_SELECT,
    SFX_OBJ_DESELECT,
    SFX_MODE_CHANGE,

    // World SFX (positional)
    SFX_COLLISION,

    // Music
    BGM_DEMO,

    // Benchmark only: the demo track in other encodings (Bench = Audio)
    BGM_BENCH_RAW,
    BGM_BENCH_OPUS,

    SOUND_COUNT
} SoundId;

extern const SoundDef game_sounds[SOUND_COUNT];

#endif

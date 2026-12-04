#ifndef AUDIO_H
#define AUDIO_H

// Sound module (snd_*): music with crossfades, sound-effect voices with
// priority-based stealing, positional sound, and master/music/SFX volumes.
// Built on libdragon's stable mixer API. The module knows no particular
// sound: the game registers its sound bank (snd_set_bank), and a sound's id
// is its row in that table. See docs/AUDIO.md.

#include <stdbool.h>
#include "../math/vec3.h"
#include "../engine/util.h"

// --- Configuration ---
// Compile-time limits. Override one for the whole build with
// CFLAGS += -D<NAME>=<value> in the game's game.mk, then a clean build (every
// file that includes this header must see the same value: never #define one
// in a source file). Costs: docs/CONFIG.md, "Audio".

#ifndef SND_MAX_SOUNDS
#define SND_MAX_SOUNDS      64      // rows of a bank the module takes: 3 B of static RAM each (a
                                    // flag, an effect's slot); the open effects are one heap
                                    // block sized to the bank (64 B per effect)
#endif
#ifndef SND_VOICES
#define SND_VOICES          8       // sound-effect voices: one mixer channel each, mixed on the
                                    // RSP while they play
#endif
#ifndef SND_MUSIC_SLOTS
#define SND_MUSIC_SLOTS     2       // tracks at once (the current one, the one fading out): two
                                    // mixer channels each; with 1 a new track cuts the old one
                                    // (and still fades in over fade_s)
#endif
#ifndef SND_OUTPUT_HZ
#define SND_OUTPUT_HZ       22050   // output rate: a higher one costs RSP time per mixed buffer
#endif
#ifndef SND_OUTPUT_LATENCY
#define SND_OUTPUT_LATENCY  4       // audio_init()'s latency in units of 40 ms: 4 = seven buffers
                                    // of 512 samples (~160 ms, ~14 KB), the slack that hides the
                                    // RSP's delay before an asynchronous mix (D38)
#endif

#define SND_NONE            (-1)    // no sound: what snd_music_current() returns without a track

// --- The sound bank: the game's data ---

// Mix bus a sound plays on (its volume is the bus volume times the master)
typedef enum {
    SND_BUS_SFX,        // a one-shot effect on a voice; opened when the bank loads (mono)
    SND_BUS_MUSIC,      // a looped track in a music slot; opened when it starts
} SndBus;

// One row of a sound bank. A sound's id is its row index (0 is a sound like
// any other); a row without a path is an unused id and stays silent. The
// game names its ids in an enum of its own (docs/AUDIO.md, "The sound bank").
typedef struct {
    const char *path;   // DFS path, e.g. "rom:/audio/sfx/menu_open.wav64"
    SndBus bus;
    float volume;       // 0..1, multiplied with the bus and master volumes
    int priority;       // SFX: when every voice is busy, a sound replaces the
                        // oldest voice of equal or lower priority (else it is dropped)
    float min_dist;     // positional SFX (snd_play_at): full volume within
    float max_dist;     //   min_dist, silent beyond max_dist (world units)
} SoundDef;

// Register the game's sound bank: `count` rows, read in place (the table must
// have static storage). The bank loads when the module is up: at snd_init()
// (engine_init()) when registered before it, the usual order, else in this
// call. Loading opens every effect of the bank and keeps it open (headers
// and sample buffers are reused by every play, nothing is opened during
// play) and looks up every track and reads its rate; tracks are opened when
// they start. A file not in the ROM is logged once (debug builds) and its
// sound stays silent. NULL or 0 rows: no bank, every call is silent. Rows
// past SND_MAX_SOUNDS are ignored (debug builds assert when the bank loads).
// Registering again switches banks: every sound stops at once (music is cut,
// not faded: snd_music_stop(fade_s) first), the previous bank's effects close,
// and from then on ids name the new bank's rows. A switch does a file lookup
// per row and an open per effect: call it outside drawing, during a
// transition or a loading screen.
void snd_set_bank(const SoundDef *bank, int count);

// snd_set_bank() with the count taken from the table's declared size, so a
// count larger than the table cannot be passed (a pointer does not compile)
#define SND_BANK(table)     snd_set_bank((table), ARRAY_LEN(table))

// --- Mixing ---

// Volume controls, each 0..1 (the effective volume multiplies master and bus)
typedef enum {
    SND_VOL_MASTER,
    SND_VOL_MUSIC,
    SND_VOL_SFX,
    SND_VOL_COUNT
} SndVolume;

// Where in the frame the engine loop fills the mixer's audio buffers. The
// mixer runs as a high-priority RSP job; with SND_MIX_SYNC the CPU waits for
// it, so the point matters: right after rdpq_detach_show() the RSP has just
// received the whole frame's commands. Selected by snd_set_poll_point() (the
// audio benchmark measures each); engine.c checks it at all three points.
typedef enum {
    SND_POLL_AFTER_PRESENT,    // after rdpq_detach_show() (the pre-S4b placement)
    SND_POLL_BEFORE_DISPLAY,   // before display_get(); the scene update runs after it
    SND_POLL_AFTER_DISPLAY,    // after display_get(), before input and the update (the default)
    SND_POLL_COUNT
} SndPollPoint;

// How snd_update() has the mixer fill the audio buffers (Phase 3 S2, D38).
// The mix is a high-priority RSP job; the RSP takes it only between
// commands, so near the frame budget it can wait milliseconds behind an RSP
// that is itself waiting for the RDP.
typedef enum {
    SND_MIX_SYNC,     // mixer_poll(): fill every free buffer and wait for the RSP to mix it
    SND_MIX_ASYNC,    // mixer_try_play() (the default): queue the mix and carry on; the
                      // queued buffers (~140 ms) cover the RSP's delay
    SND_MIX_COUNT
} SndMixMode;

typedef struct {
    int  voices_active;        // SFX voices playing
    int  voices_max;
    int  played, stolen, dropped;   // SFX since init
    int  buffers_filled;       // audio buffers mixed in the last poll
    int  starved;              // polls since init that found the AI queue empty (a gap)
    bool music_paused;         // music silent, its decoding stopped
} SndStats;

// Bring up audio and the mixer and load the registered bank (if any).
// engine_init() calls it.
void snd_init(void);
void snd_cleanup(void);

// Advance fades and volume changes, then fill the free audio buffers (all but
// one with SND_MIX_ASYNC, every one with SND_MIX_SYNC). Called once per frame
// at the point snd_get_poll_point() names (engine.c's audio_poll()).
void snd_update(float dt);
void snd_set_poll_point(SndPollPoint point);
SndPollPoint snd_get_poll_point(void);
void snd_set_mix_mode(SndMixMode mode);
SndMixMode snd_get_mix_mode(void);

// True if the sound's file was found in this ROM when the bank loaded (for a
// file that only some ROMs pack); false for an unused or unknown id, and
// before the bank has loaded. A flag, no file lookup.
bool snd_available(int id);

// Sound effects (ids of SND_BUS_SFX rows). Return the voice used, or -1 if
// the sound was dropped (every voice busy with more important sounds) or is
// silent (unknown id, a music row, its file missing, no bank).
int  snd_play(int id);
// Positional: attenuated with distance (the row's min/max_dist) and panned
// relative to the listener set by snd_set_listener(); gain scales it (0..1).
int  snd_play_at(int id, vec3_t pos, float gain);
void snd_stop(int voice);
void snd_stop_all_sfx(void);
void snd_set_listener(vec3_t position, vec3_t right);

// Music (ids of SND_BUS_MUSIC rows): crossfades from the current track over
// fade_s seconds (0 = cut). Muted music (volume 0) stops decoding and
// restarts from the top when heard again. An unknown id or a missing file
// leaves the current track playing.
void snd_music_play(int id, float fade_s);
void snd_music_stop(float fade_s);
int  snd_music_current(void);           // SND_NONE without a track

// Volumes ramp to the new value over fade_s seconds (0 = immediately)
void  snd_set_volume(SndVolume which, float vol, float fade_s);
float snd_get_volume(SndVolume which);

const SndStats *snd_stats(void);

#endif

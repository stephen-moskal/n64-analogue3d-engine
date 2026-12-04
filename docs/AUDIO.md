# Audio

The sound module (`src/audio/`, `snd_*`) sits on libdragon's audio, mixer and wav64 modules and uses only their stable API. It provides:
- music that crossfades between tracks, and stops decoding while muted;
- eight sound-effect voices that steal by priority;
- positional sound effects, panned and attenuated from a listener;
- master, music and SFX volumes that ramp instead of clicking.

The module knows no particular sound. The game hands it a **sound bank**, a table of its own with one row per sound (file and mix settings), and names its sounds by row: a sound's id is its index in the table, usually an enum of the game's ([The sound bank](#the-sound-bank)). The demo's bank is `src/scenes/game_sounds.c/h`. Adding a sound is a recipe in [EXTENDING.md](EXTENDING.md#add-a-sound). The module was rewritten in Phase 2 S4b.2 (ROADMAP_v2 §6) and given its bank by the game in Phase 3 Wave 5 (WC2, F4); the measurements below are from S4b.2 unless a section names another (the mix mode is Phase 3 S2's).

```c
snd_set_bank(game_sounds, SOUND_COUNT);               // once, before engine_init()
snd_play(SFX_MENU_OPEN);                              // one-shot
snd_play_at(SFX_COLLISION, ball_pos, 0.5f);           // positional, half gain
snd_music_play(BGM_DEMO, 1.0f);                       // crossfade over 1 s
snd_set_volume(SND_VOL_MASTER, 0.0f, 0.25f);          // fade everything out
```

## Setup and channels

`engine_init()` (`src/engine/engine.c`) calls `snd_init()` once, after `dfs_init()`:

```c
audio_init(SND_OUTPUT_HZ, SND_OUTPUT_LATENCY);   // 22050, 4: a latency, 4 = ~160 ms (below)
mixer_init(12);                                  // 2 x SND_MUSIC_SLOTS + SND_VOICES
```

`snd_init()` then loads the bank the game registered with `snd_set_bank()`: it opens every effect of the bank with `wav64_open()` and looks every track up ([What loads when](#what-loads-when)). Opening parses the header, and libdragon streams the samples from ROM during playback. Music files are opened when a track starts and closed when it has faded out. Without a bank, or with files missing, the module comes up silent and the game runs.

**A game without audio** (Wave 5 WC6) starts the engine with `engine_init_ex(&ENGINE_CONFIG(.audio = false))` ([ENGINE.md](ENGINE.md#configuration-engineconfig)): `snd_init()` is not called, so there is no `audio_init()`, no mixer and no mix in the frame (14.5 KB of heap and the mix's RSP time saved; the audio code stays linked). The module stays down and every call is harmless: `snd_update()` returns at once, `snd_play()` and `snd_play_at()` return -1, `snd_music_play()` and the stops do nothing, `snd_set_volume()` only records the volume, `snd_available()` is false, `snd_set_bank()` registers without loading and `snd_stats()` reads zeros. The log says `Audio: off (EngineConfig.audio): no mixer, every snd_* call is silent`. The sound bank can also be given in the config (`.sound_bank`, `.sound_count`) instead of `snd_set_bank()` before the init.

With the default limits ([Limits and their defines](#limits-and-their-defines)):

| Mixer channels | Use |
|---|---|
| 0–1 | music slot 0 |
| 2–3 | music slot 1: the second slot holds the outgoing track during a crossfade |
| 4–11 | SFX voices 0–7 |

Each music slot takes two channels and each voice one, in that order: `2 × SND_MUSIC_SLOTS + SND_VOICES` channels in all, at most libdragon's 32 (a static assert in `audio.c`).

- A stereo waveform plays on two consecutive channels, `ch` and `ch + 1`, so each music slot owns a pair. The placeholder track is mono and uses only the first channel of its pair.
- **Sound effects must be mono.** A stereo effect would also take the next voice's channel. Debug builds assert when the bank loads if an effect has more than one channel; release builds leave that effect silent.
- libdragon keeps decoder state per channel, so one sound can play on several voices at once, **except an Opus effect**: libdragon reads an Opus file as one stream through the sound's open file, so a second voice playing the same Opus effect corrupts both and libdragon asserts (`opus decode error`). VADPCM (the default), raw PCM and ULC read by position and overlap freely. Keep effects VADPCM; Opus is for music, where each track opens its own file.
- Output is 22,050 Hz (`SND_OUTPUT_HZ`). At this libdragon version `audio_init()`'s second argument is a latency, not a buffer count, in units of 40 ms (`AUDIO_INIT_LATENCY_MS`): 4 asks for about 160 ms. `audio_init()` allocates that as eight 448-sample buffers, and `mixer_init()` cuts the same memory into buffers of 512 samples, the mixer's round size (`audio_set_buffer_granularity`): **seven buffers of 23 ms**, about 160 ms of slack before the output runs dry. The mixer fills about 43 buffers per second, 0.7 per frame at 60 FPS.
- **Channel rate limits.** A mixer channel plays waveforms up to its frequency limit, by default the output rate. libdragon asserts on a faster waveform, and release builds do not check (D30).
  - When the bank loads, the module reads the rate of every sound in it and raises the limit of the music channels and of the voices to their fastest sound. Limits only go up: a later bank with slower sounds keeps the larger rings.
  - Music files are opened briefly for this, so a broken track fails when the bank loads rather than when it first plays, and a missing one is reported then.
  - Opus is always 48 kHz, so with an Opus track in the bank every music channel's ring is sized for 48 kHz.

## API (`audio.h`)

| Function | Behaviour |
|---|---|
| `snd_set_bank(bank, count)` | Register the game's sound bank: `count` rows of `SoundDef`, kept by pointer (static storage). Call it before `engine_init()`, or at any time outside drawing to switch banks ([The sound bank](#the-sound-bank)). `NULL` or 0 rows: no bank, every call below is silent. |
| `snd_init()` / `snd_cleanup()` | Set up audio and the mixer and load the registered bank / stop and close everything (the registration is kept). `engine_init()` calls `snd_init()`; `snd_cleanup()` is not called today, because the main loop never exits. |
| `snd_update(dt)` | Advance the volume ramps and music fades, release voices that finished, then mix the free audio buffers (all but one with the default asynchronous mix, or the last one too when it is the only one free; every one with `SND_MIX_SYNC`). Called once per frame by the engine loop (`engine.c`) at the poll point below. |
| `snd_play(id)` | Play a sound effect. Returns the voice used, or −1 if it was dropped. |
| `snd_play_at(id, pos, gain)` | Positional sound effect (see below). `gain` (0–1) scales it, for example by impact speed. Returns −1 if dropped or out of range. |
| `snd_stop(voice)` / `snd_stop_all_sfx()` | Cut one or every sound effect. |
| `snd_set_listener(pos, right)` | The listener for positional sounds: a position and a unit "right" vector. The demo passes the camera. |
| `snd_music_play(id, fade_s)` | Crossfade from the current track to `id` over `fade_s` seconds (0 = cut). Does nothing if `id` is already playing. Music loops. |
| `snd_music_stop(fade_s)` / `snd_music_current()` | Fade the music out and close it / the current track's id (`SND_NONE`, −1, if none). |
| `snd_set_volume(which, v, fade_s)` / `snd_get_volume(which)` | Set `SND_VOL_MASTER`, `SND_VOL_MUSIC` or `SND_VOL_SFX` (0–1, clamped), ramping over `fade_s` / read the target. |
| `snd_available(id)` | True if the sound's file was found in this ROM when the bank loaded (a flag, no file lookup). False for an unused or unknown id and before the bank has loaded. |
| `snd_set_poll_point(p)` / `snd_get_poll_point()` | Where in the frame `snd_update` runs (`SndPollPoint`). |
| `snd_set_mix_mode(m)` / `snd_get_mix_mode()` | Whether `snd_update` waits for the RSP to mix (`SndMixMode`, below). |
| `snd_stats()` | `SndStats`: active and maximum voices, sounds played / stolen / dropped since boot, buffers mixed in the last update, polls that found the output queue empty (`starved`, audible gaps) since boot, whether the music is paused. |

Ids are plain `int`s: the game's enum converts by itself. Calls with an id outside the bank, an unused row, an id on the wrong bus (for example `snd_play(BGM_DEMO)`), a sound whose file was not found, no bank, or made before `snd_init()` do nothing (`snd_play` returns −1). Looking an id up is one array index; nothing is searched per call.

### Volumes

Every sound's volume is the product of four factors:
- its sound bank `volume`;
- for music, its fade (0–1); for positional effects, the distance and pan gains;
- its bus volume (`SND_VOL_MUSIC` or `SND_VOL_SFX`);
- `SND_VOL_MASTER`.

Changes ramp over `fade_s` seconds, and never faster than 50 ms, so no change clicks. A bus or master change also reaches effects that are already playing.

### Sound effects and voices

`snd_play` picks a voice in this order:
1. A free voice.
2. Otherwise, the busy voice with the lowest priority, as long as that priority is at most the new sound's. Among equal priorities, the oldest goes first. That voice is stolen: its sound is cut.
3. Otherwise, the new sound is dropped.

Priorities are the game's, set per row of its bank. The demo gives UI sounds priority 20 and world sounds 10 (`PRIO_UI`, `PRIO_WORLD` in `src/scenes/game_sounds.c`): a burst of bounces can never silence the menu, but a menu sound can cut a bounce. `snd_mix.c` holds this choice, the positional maths and the bank lookup as pure functions, tested on the host (`tests/host/test_audio.c`).

**Positional sounds.** An entry with `max_dist > 0` is positional; `snd_play_at` on any other entry plays it centred at `gain`.
- Distance: full volume within `min_dist`, falling linearly to silence at `max_dist` (world units).
- Pan: equal power, from where the source lies along the listener's right vector. Hard right sends everything to the right channel; straight ahead sends 0.707 to each side.
- The gains are fixed when the sound starts. Effects are short, so a moving source or listener is not tracked.
- A sound that would be silent is not started, so it doesn't take a voice.

### Music

`snd_music_play` marks the current track as closing and starts its fade-out. It then opens the new track in the other slot and fades it in. A track is released once its fade reaches silence. If a third track starts while a crossfade is still running, the track that was already fading out is cut. With `SND_MUSIC_SLOTS` set to 1 there is no crossfade: a new track cuts the current one, and still fades in over `fade_s`.

**Muted music does not decode.** Once a track's effective volume and its target are both 0 (Master Off, or BGM Vol 0), its channel stops. When the track becomes audible again, it restarts from the beginning.

It does not resume mid-track because compressed wav64 audio can only seek to precomputed skip points, and there are none unless `audioconv64 --wav-seek` adds them. A seek anywhere else asserts in libdragon's VADPCM decoder.

A track whose file was not in the ROM when the bank loaded is silent: `snd_music_play()` on it returns at once and leaves the current track playing (debug builds logged the path when the bank loaded).

**A fresh sample ring per track (D31).** The mixer keeps a sample ring per channel and reuses it for the next waveform. In libdragon `39d0d6096`, reusing a ring that last served Opus (or ULC) for a waveform with another sample unit, such as VADPCM, asserts `samplebuffer too small`: the ring is resized with the old codec's margin (the cause in libdragon's source: [LIBDRAGON_FINDINGS.md](LIBDRAGON_FINDINGS.md), finding 2; finding 3 is the Opus effect on two voices).
- A music slot therefore gets a new ring whenever a different track starts on it (`fresh_ring()` in `audio.c`). `mixer_ch_set_limits()` frees a channel's ring when its limits change, so the limit is bumped and restored.
- Tracks can use any mix of encodings, at the cost of one ring reallocation per track change.
- Sound effects keep their rings, so **all effects of a bank must share one encoding**. The Makefile converts the whole directory alike. Registering another bank gives every channel a fresh ring.
- Bench = Audio plays Opus first and later VADPCM on the same channel, as a regression test.

## Mix mode: waiting for the RSP or not (Phase 3 S2, D38)

`snd_set_mix_mode()` chooses how `snd_update()` fills the audio buffers:
- **`SND_MIX_ASYNC` (default since S2):** `mixer_try_play()` queues the mix as high-priority RSP work and returns. The RSP mixes when it next finishes a command; the queued buffers (~140 ms: all but one of the seven) cover the delay. `snd_stats()->starved` and the `snd_starved` stats counter count polls that found the AI queue empty, that is, audible gaps: 0 in every step of Bench = All, Audio, Latency, Overload, UI and RSP on the A3D.
- **`SND_MIX_SYNC`:** `mixer_poll()` fills every free buffer and waits for the RSP to mix it (the behaviour until S2).

The RSP takes a high-priority job only between two commands. Near the frame budget it was often stuck in a long wait on the RDP (the SYNC_FULL hold, [HARDWARE.md](HARDWARE.md)), so the synchronous mix waited 6–9.5 ms per frame at 48–64 pillars (D38). The asynchronous mix removes that wait from the audio slot (`audio` 6.2 → 0.5 ms with music at 48 pillars); the engine's frame queue removes the stall behind it ([ENGINE.md](ENGINE.md)). The profiler's `audio_wait` slot is the part of `rsp_wait` spent inside `snd_update()`.

## Poll point: where in the frame the mixer runs

The engine loop (`engine_run()` in `src/engine/engine.c`) has three poll points. `audio_poll()` runs `snd_update()` at the one `snd_set_poll_point()` selected, inside the `audio` profiler slot, and records the RSP wait inside it as `audio_wait`:

```c
pace_wait(last_fb);                        // low-latency pacing only
audio_poll(SND_POLL_BEFORE_DISPLAY, dt);
surface_t *fb = display_get();
audio_poll(SND_POLL_AFTER_DISPLAY, dt);    // default
input_poll(...);                           // then the scene update, debug tooling, on_frame
...draw (recorded into the frame queue, submitted at its end)...
rdpq_detach_show();
audio_poll(SND_POLL_AFTER_PRESENT, dt);    // where the pre-S4b.2 module ran
```

The scene update runs after `display_get()` (since S9), so `BEFORE_DISPLAY` follows the previous frame's `AFTER_PRESENT` with only the frame's bookkeeping between them.

The point mattered while the CPU waited for every mix (`SND_MIX_SYNC`, the only mode until Phase 3 S2): that wait, not the decoding, was most of the audio cost, and it depended on what the RSP was doing at that moment. The table below was measured that way, before S9 moved the update. With the asynchronous mix the three points cost about the same (Bench = Audio in the S2a session, `docs/benchmarks/2026-09-25-p3-s2-audio-debug-a3d.csv`), and `AFTER_DISPLAY` stays the default.

Measured with Bench = Audio on the A3D (2026-09-23, S4b.2, debug build, synchronous mix). Each step runs the floor and 16 pillars with the music at full volume. Figures are the `audio` slot's average per frame:

| Poll point | No music | VADPCM music | Raw PCM music | Opus music | VADPCM + a new effect every 4 frames | Frame time p99 / 1 % low (VADPCM) |
|---|---|---|---|---|---|---|
| after `rdpq_detach_show()` (old placement) | — | 2.07 ms | 1.81 ms | 4.23 ms | 1.99 ms | **21.5 ms / 46 FPS** |
| before `display_get()` | — | 3.34 ms | — | — | — | 17.0 ms / 59 FPS |
| after `display_get()` (**default**) | 0.09 ms | **0.48 ms** | 0.52 ms | 3.15 ms | 0.94 ms | 17.6 ms / 57 FPS |

The Opus figures come from a `SND_OPUS=1` build, in which VADPCM at the default point measured 0.46 ms.

- **After `display_get()` is 4–7× cheaper than the other two points.** At 60 FPS the loop is paced by `display_get()` (the limiter is off; D19). The update is short, so both other points run just after the previous frame was queued, while the RSP is most likely still working through it. After `display_get()` returns, that frame has usually drained. (Measured in S4b.2. Since S9 the update runs after `display_get()`, so the other two points run back to back after the present, which is still the RSP's busiest moment.)
- **The old placement drops frames.** Its wait lands inside the frame and pushes some frames past 16.7 ms, which explains the 2.7 ms average and 10.2 ms peak of the demo's `audio` slot after the libdragon upgrade (BENCHMARKS.md, S4b.1). The upgrade also raised libdragon's buffer rate from 25 to about 43 per second (buffers of 512 samples instead of 880), so the mixer runs ~1.7 times as often.
- **Before `display_get()` has the highest average but keeps frames on time.** Its wait apparently replaces time the loop would otherwise spend blocked in `display_get()`.
- **VADPCM costs the same as raw PCM**, so decoding VADPCM is not the bottleneck.
- **Opus costs ~2.7 ms more CPU per frame** than VADPCM, because most of libdragon's Opus decoder is CPU code. At this load (about 10 ms of CPU) it pushes frames over budget: p99 22 ms, 1 % low 44 FPS. It also adds ~33 KB of heap while it plays (decoder state and a 48 kHz ring). VADPCM stays the default; Opus suits projects short of ROM with CPU to spare.
- **Busy effect voices add about 0.45 ms** per frame at the default point.

The best point depends on the loop's structure and on the RSP's load. Rerun Bench = Audio when either changes. Phase 4 plans Tiny3D as an optional second render path that moves transform and lighting to the RSP ([ROADMAP_v2.md](ROADMAP_v2.md) §8): its measurement stage T2 runs Bench = Audio for gaps, and every stage that draws with Tiny3D is judged with 0 audio gaps (§8.4).

## Encodings and build options

`audioconv64` encodes every WAV at build time. The Makefile sets the encoding per directory:

```make
AUDIOCONV_SFX_FLAGS   ?= --wav-compress 1     # assets/audio/sfx/
AUDIOCONV_MUSIC_FLAGS ?= --wav-compress 1     # assets/audio/music/
SND_OPUS ?= 0                                 # 1: link the Opus decoder
```

| Encoding | `--wav-compress` | Demo track (4 s, mono) | Cost (after `display_get()`) | Notes |
|---|---|---|---|---|
| raw PCM | 0 | 176,432 B | 0.52 ms / frame | |
| **VADPCM** (default) | 1 | 46,099 B (3.8× smaller) | 0.48 ms / frame | libdragon's default |
| ULC | 2 | — | not measured | |
| Opus | 3 | 12,676 B (14× smaller) | 3.15 ms / frame | needs `SND_OPUS=1`; always 48 kHz; +33 KB heap while playing |

- **Opus is opt-in.** `wav64` always links the Opus and ULC codecs' small parts (~40 KB). Decoding Opus needs `wav64_init_compression(3)`, which pulls in the full decoder: about 94 KB more RAM in the release build. `snd_init()` calls it only when the build sets `SND_OPUS=1`, and libdragon asserts if an Opus file is opened without it. To ship Opus music, build with `SND_OPUS=1 AUDIOCONV_MUSIC_FLAGS="--wav-compress 3"`.
- **Changing `SND_OPUS` rebuilds the variant.** make doesn't track compiler flags, so the option values are kept in `build/<variant>/options.stamp`, which every object and the DFS depend on.
- **Changing an `AUDIOCONV_*` flag does not re-encode existing files.** Delete `filesystem/audio/` or run `libdragon make clean` afterwards.
- **Generated audio is tied to the libdragon version.** It is git-ignored; a file built by another version asserts `wav64 …: invalid version` at boot (D17). Run `libdragon make clean` after a submodule change.
- **Missing sound files.** A path in the sound bank must name the converted `.wav64`. A path that is not in the ROM (also one naming the `.wav`) is one log line when the bank loads (debug builds), and that sound stays silent; nothing asserts ([What loads when](#what-loads-when)).

**Debug-only data.** The audio benchmark's extra encodings of the demo track (`rom:/audio/bench/demo_raw.wav64`, plus `demo_opus.wav64` with `SND_OPUS=1`) are built under `build/<variant>/fs-debug/`, not `filesystem/`. A debug ROM packs a staging copy of `filesystem/` plus those files (`build/<variant>/fs-stage/`). A release ROM packs `filesystem/` alone, which saves 176 KB. The benchmark skips any track that `snd_available()` doesn't find.

**Placeholders.** All nine WAVs are 22,050 Hz, 16-bit mono and come from `tools/gen_placeholder_audio.py`:
- the effects are chirps, tones and a seeded noise burst;
- the music is a 4-second Am–F–C–G chord loop with a 200 ms crossfade.

`libdragon exec python3 tools/gen_placeholder_audio.py` rewrites them in `assets/audio/`, overwriting any replacements.

## The sound bank

A sound bank is the game's table of `SoundDef` rows (`audio.h`): one row per sound, its file and its mix settings. The engine reads the table in place and names a sound by its row: **a sound's id is its row index**. A game keeps its ids in an enum of its own, so its code says `snd_play(SFX_JUMP)` and never a path, and registers the table once with `snd_set_bank()`. The engine's audio module holds no list of sounds: a game without sounds registers nothing and runs silent.

### Define a bank

A complete bank of two sounds, one effect and one track. The ids and the table go into the game's own files (the demo's are `src/scenes/game_sounds.h` / `.c`):

```c
// my_sounds.h: the game's ids, one per row of its bank
#ifndef MY_SOUNDS_H
#define MY_SOUNDS_H

#include "audio/audio.h"

typedef enum {
    SFX_JUMP,
    BGM_TITLE,
    MY_SOUND_COUNT
} MySound;

extern const SoundDef my_sounds[MY_SOUND_COUNT];

#endif
```

```c
// my_sounds.c: the bank, data only
#include "my_sounds.h"

_Static_assert(MY_SOUND_COUNT <= SND_MAX_SOUNDS, "more sounds than SND_MAX_SOUNDS");

const SoundDef my_sounds[MY_SOUND_COUNT] = {
    [SFX_JUMP]  = { .path = "rom:/audio/sfx/jump.wav64",    .bus = SND_BUS_SFX,   .volume = 0.8f, .priority = 10 },
    [BGM_TITLE] = { .path = "rom:/audio/music/title.wav64", .bus = SND_BUS_MUSIC, .volume = 0.6f },
};
```

Register it before `engine_init()`, which starts audio and loads the bank, then play the ids from the game's update code. `SND_BANK(table)` is `snd_set_bank(table, ARRAY_LEN(table))`: the count comes from the table's declared size (the `extern` above declares it), so a wrong count cannot be passed by hand, and a pointer does not compile. A game that starts the engine with `engine_init_ex()` may pass the bank in its config instead: `engine_init_ex(&ENGINE_CONFIG(.sound_bank = my_sounds, .sound_count = ARRAY_LEN(my_sounds)))`.

```c
// main.c
SND_BANK(my_sounds);                        // snd_set_bank(my_sounds, MY_SOUND_COUNT)
engine_init();

// a scene's on_init or on_update
snd_music_play(BGM_TITLE, 1.0f);            // fades in over 1 s, loops
snd_play(SFX_JUMP);                         // a voice, or -1 if dropped
```

The WAVs go to `assets/audio/sfx/jump.wav` (mono) and `assets/audio/music/title.wav`; the Makefile converts them to the `.wav64` paths above. The recipe, with the gotchas, is [EXTENDING.md, "Add a sound"](EXTENDING.md#add-a-sound).

| Field | Meaning |
|---|---|
| `path` | DFS path of the `.wav64`. `NULL`: an unused id, silent |
| `bus` | `SND_BUS_SFX`: opened when the bank loads, played on a voice. `SND_BUS_MUSIC`: opened when it starts, looped in a music slot |
| `volume` | 0–1, before the bus and master volumes |
| `priority` | SFX only: the voice-stealing order ([Sound effects and voices](#sound-effects-and-voices)) |
| `min_dist`, `max_dist` | SFX only: `max_dist > 0` makes `snd_play_at` positional |

- **Ids are rows, 0 included.** There is no reserved "no sound" row; a row without a path is an unused id. The engine's "no sound" is `SND_NONE` (−1), what `snd_music_current()` returns without a track. The demo keeps row 0 empty as its own `SOUND_NONE`.
- **The table must have static storage.** The module keeps the pointer and reads rows on every play; a table on the stack, or one changed while it is registered, plays the wrong sounds.
- **Removing a sound** means removing its id and its row, and every use of the id; renumbering the enum is free, since nothing stores ids.

### What loads when

`snd_set_bank(bank, count)` registers the table; it is **loaded** when the module is up:
- registered before `engine_init()` (the usual order, and the demo's): `snd_init()` loads it, at boot;
- registered after: the call loads it at once (debug builds then also log the fastest rates).

Loading opens **every effect** of the bank with `wav64_open()` and keeps it open, so a play never touches the file system: effects are preloaded, never opened lazily on their first play, which would stall that frame on a DFS lookup and a ROM read. **Tracks** are only looked up and opened briefly to read their rate (the channel limits above); a track opens when it starts and closes when it has faded out. The open effects take one heap block sized to the bank (a 64 B `wav64_t` per effect: 512 B for the demo's eight), and each holds, also on the heap, an open file and libdragon's decoder state; the samples stream from ROM while it plays. Unloading closes them and frees the block.

`snd_set_bank(NULL, 0)` unloads the bank and leaves the module silent.

#### Switching banks between levels

Registering another bank stops every sound, closes the previous bank's effects, gives every mixer channel a fresh sample ring (so the new bank's effects may use another encoding or rate) and loads the new one. Three things follow for a game that switches banks:

- **Ids follow the bank that is registered.** `snd_play(5)` plays row 5 of whichever bank is current. Code that runs in every level, such as a menu's sounds, needs the same rows in every bank: give every level's enum the same first ids (a shared enum, and each level's own ids starting after it).
- **Music is cut, not faded.** Call `snd_music_stop(fade_s)` first, and switch once the fade is over (`snd_music_current()` already returns `SND_NONE` while the fade runs, so time it: a transition at least as long as the fade).
- **A switch costs a hitch:** a file lookup per row, an open per effect, a close per old effect, each close waiting for the mix in flight (5–8 ms for the demo's 12 rows in ares, indicative; not yet measured on the console). Switch during a transition or a loading screen, never during play, and outside drawing.

```c
// sounds every level has: the first rows of every bank
typedef enum { SFX_MENU_OPEN, SFX_MENU_CLOSE, SHARED_SOUND_COUNT } SharedSound;
// each level's own ids follow them
typedef enum { SFX_BIRD = SHARED_SOUND_COUNT, BGM_FOREST, FOREST_SOUND_COUNT } ForestSound;
typedef enum { SFX_DRIP = SHARED_SOUND_COUNT, BGM_CAVE, CAVE_SOUND_COUNT } CaveSound;

#define SHARED_ROWS \
    [SFX_MENU_OPEN]  = { .path = "rom:/audio/sfx/menu_open.wav64",  .bus = SND_BUS_SFX, .volume = 0.8f, .priority = 20 }, \
    [SFX_MENU_CLOSE] = { .path = "rom:/audio/sfx/menu_close.wav64", .bus = SND_BUS_SFX, .volume = 0.8f, .priority = 20 }

const SoundDef forest_sounds[FOREST_SOUND_COUNT] = { SHARED_ROWS,
    [SFX_BIRD]   = { .path = "rom:/audio/sfx/bird.wav64",     .bus = SND_BUS_SFX,   .volume = 0.7f, .priority = 10 },
    [BGM_FOREST] = { .path = "rom:/audio/music/forest.wav64", .bus = SND_BUS_MUSIC, .volume = 0.6f },
};
const SoundDef cave_sounds[CAVE_SOUND_COUNT] = { SHARED_ROWS,
    [SFX_DRIP]   = { .path = "rom:/audio/sfx/drip.wav64",     .bus = SND_BUS_SFX,   .volume = 0.7f, .priority = 10 },
    [BGM_CAVE]   = { .path = "rom:/audio/music/cave.wav64",   .bus = SND_BUS_MUSIC, .volume = 0.6f },
};

// the forest scene, leaving for the cave: fade the music out, start the transition
snd_music_stop(1.0f);
scene_manager_switch(&mgr, cave_scene, TRANSITION_FADE_BLACK, 1.0f);

// the cave scene's on_init, behind the black screen
SND_BANK(cave_sounds);
snd_music_play(BGM_CAVE, 1.0f);
```

**Nothing in a bank asserts at boot because a file is missing.** With no bank, an empty one, or a file missing, the module comes up and stays silent for what it lacks. Debug builds log what they found when the bank loads:

```
Sound bank: id 11: rom:/audio/bench/demo_opus.wav64 not in the ROM, silent
Sound bank: 12 ids, 8 effects open, 2 tracks, 1 missing
Audio initialized: 22050 Hz, 12 channels (8 SFX voices); fastest music 22050 Hz, SFX 22050 Hz
```

(the demo's debug ROM: the Opus copy of the benchmark track is built only with `SND_OPUS=1`), or, without a bank, `Sound bank: none registered (snd_set_bank): every sound is silent`. Errors in the data, rather than a missing file, still stop the build when the bank loads:
- an effect that is not mono ("sound effects must be mono": debug builds; release builds leave it silent);
- a bank with more rows than `SND_MAX_SOUNDS` (below; debug builds; release builds ignore the extra rows);
- a `.wav64` built by another libdragon version (`invalid version`, D17) or a corrupt one: libdragon's `wav64_open()` asserts, also for a track, since loading opens each track briefly ([Encodings and build options](#encodings-and-build-options)).

### Limits and their defines

All are compile-time defines at the top of `src/audio/audio.h`, each in an `#ifndef`: override one for the whole build with a `CFLAGS` line in the game's `game.mk` (the demo's: `src/scenes/game.mk`), then rebuild from clean (`make clean`, with `GAME=<dir>` for a game of its own: make does not track `CFLAGS`; [CONFIG.md](CONFIG.md#how-to-change-a-limit) has the rule, [CONFIG.md](CONFIG.md#audio-srcaudio) what each costs):

```make
CFLAGS += -DSND_MAX_SOUNDS=128
```

| Define | Default | What it limits |
|---|---|---|
| `SND_MAX_SOUNDS` | 64 | rows of a bank the module takes; 3 B of static RAM per row (a flag and an effect's slot) whether used or not; the open effects themselves are a heap block sized to the bank. A game can check its count at compile time (`_Static_assert`, as above); a larger bank asserts when it loads in debug builds |
| `SND_VOICES` | 8 | effects playing at once (one mixer channel each) |
| `SND_MUSIC_SLOTS` | 2 | tracks at once: the current one and the one fading out (two channels each). With 1 there is no crossfade: a new track cuts the old one, and still fades in over `fade_s` |
| `SND_OUTPUT_HZ` | 22,050 | the output rate |
| `SND_OUTPUT_LATENCY` | 4 | the output latency in units of 40 ms (~160 ms of buffers) |

Setting one in a single source file (`#define` before the `#include`) is a mistake: every file that includes `audio.h` must see the same value.

### The demo's bank

`src/scenes/game_sounds.h` holds the demo's `SoundId` enum and `src/scenes/game_sounds.c` its table `game_sounds[]`, registered by `src/main.c` with `snd_set_bank(game_sounds, SOUND_COUNT)` before `engine_init()`. The demo's menu event callback (`menu_sound()` in `src/scenes/game_menu.c`, given to the engine's menu driver with `menu_driver_setup()`) plays `SFX_MENU_OPEN`, `SFX_MENU_CLOSE`, `SFX_MENU_NAV` and `SFX_MENU_SELECT`; the driver itself knows no sound ([MENU_SYSTEM.md](MENU_SYSTEM.md#the-menu-driver)). Bench = Audio plays every effect from `SFX_MENU_OPEN` to `SFX_COLLISION` in turn, so the demo keeps its effects together in the enum.

```c
[SFX_MENU_NAV]  = { "rom:/audio/sfx/menu_nav.wav64",  SND_BUS_SFX,   0.60f, PRIO_UI,    0,      0 },
[SFX_COLLISION] = { "rom:/audio/sfx/collision.wav64", SND_BUS_SFX,   0.85f, PRIO_WORLD, 150.0f, 1200.0f },
[BGM_DEMO]      = { "rom:/audio/music/demo.wav64",    SND_BUS_MUSIC, 0.65f, 0,          0,      0 },
```

| Id | File (`assets/audio/…`) | Volume | Priority | Played when (default bindings) |
|---|---|---|---|---|
| `SFX_MENU_OPEN` | `sfx/menu_open.wav` | 0.80 | UI | Start opens the Start menu, in every scene that offers it (the demo's menu callback, `game_menu.c`) |
| `SFX_MENU_CLOSE` | `sfx/menu_close.wav` | 0.80 | UI | Start closes the menu (`game_menu.c`) |
| `SFX_MENU_NAV` | `sfx/menu_nav.wav` | 0.60 | UI | the menu cursor or tab moves (`game_menu.c`); in the Legacy scene, also cycling objects in select mode |
| `SFX_MENU_SELECT` | `sfx/menu_select.wav` | 0.80 | UI | the menu closes with A or B (`game_menu.c`) |
| `SFX_OBJ_SELECT` | `sfx/obj_select.wav` | 0.70 | UI | Legacy scene: Z enters object mode |
| `SFX_OBJ_DESELECT` | `sfx/obj_deselect.wav` | 0.60 | UI | Legacy scene: Z leaves object mode; B steps back from transform to select |
| `SFX_MODE_CHANGE` | `sfx/mode_change.wav` | 0.70 | UI | Legacy scene: B spawns or relaunches the ball; A enters or cycles transform mode |
| `SFX_COLLISION` | `sfx/collision.wav` | 0.85 | world, 150–1,200 units | Legacy scene: the physics ball bounces: when its falling speed (above 60) turns upward, at gain speed / 400 (max 1), from the ball's position |
| `BGM_DEMO` | `music/demo.wav` | 0.65 | — | Legacy scene: from `demo_init()` (1 s fade-in) to `demo_cleanup()` |
| `BGM_BENCH_RAW`, `BGM_BENCH_OPUS` | the demo track in other encodings | 0.65 | — | Bench = Audio (debug ROMs only) |

The Legacy scene's dialog box reuses the menu sounds: `SFX_MENU_OPEN` when it opens, `SFX_MENU_NAV` as the text's blip, and the dialog's `sound:` events. The Showcase plays no sound of its own: in it, only the Start menu's sounds are heard.

## The Sound tab

The game's Start menu has a Sound tab (the demo's option table, `src/scenes/game_settings.c`):

| Item | Options | Default | Effect |
|---|---|---|---|
| Master | On / Off | **Off** | `SND_VOL_MASTER` 1 or 0, with a 0.25 s fade |
| SFX Vol | 0–100 % in 10 % steps | 80 % | `SND_VOL_SFX` = index / 10 |
| BGM Vol | 0–100 % in 10 % steps | 60 % | `SND_VOL_MUSIC` = index / 10 |

`game_menu_apply_system()` (`src/scenes/game_menu.c`) applies the tab to the sound module through the engine's `engine_options_apply()` (`src/engine/engine_options.h`: Master, SFX and BGM are its `sound`, `sfx_volume` and `music_volume`), together with the other options no scene owns, in every scene that offers the Start menu (the Showcase, the mesh viewer and the Legacy scene call it in their update): when a value changes, and once after each scene's `menu_driver_begin()`, which marks every option as changed (D27), so the volumes are right again after a benchmark set them to 1. The Legacy scene also calls it in its init, before it starts its music, so a muted start never decodes. Master defaults to Off, so **the game boots silent**: the music is opened, but it doesn't decode until Master is switched On, and it then starts from the beginning. A game with other options names its own rows in an `EngineOptionIds`, or calls `snd_set_volume()` itself.

The benchmark scene plays no sound, except in two kinds:
- **Bench = Audio** sets every volume to 1 and plays its tracks and effects (below).
- **Bench = RSP** plays the demo track (VADPCM) at 32, 48 and 64 pillars, with the synchronous mix, the asynchronous mix, and the asynchronous mix with the frame queue. It leaves the volumes as they are: all 1 in a ROM that boots into the benchmark; entered from another scene, the Sound tab's (with Master Off the track does not decode).

The benchmark restores the poll point and the mix mode when it ends.

## Measuring and debugging

- **Profiler:** the `audio` slot times `snd_update()` at the active poll point, and `audio_wait` the part of it spent waiting for the RSP (PROFILING.md).
- **Stats page:** the line `Snd <voices> voices <buffers> buf <gaps> dry` shows the active effect voices, the buffers mixed this frame, and 1 when this frame's poll found the output queue empty (an audible gap). The same values are the `snd_voices`, `snd_buffers` and `snd_starved` columns of the Dump CSV `STATS` row. A frame that mixes 2 or more buffers followed a long frame.
- **Bench = Audio** (Debug tab, or `libdragon make BENCH=1 BENCH_KIND=AUDIO` for a ROM that boots straight into it):
  - the steps are numbered `codec × 100 + poll point × 10 + effects`;
  - codec: 0 none, 1 raw, 2 VADPCM, 3 Opus;
  - poll point: `SndPollPoint` 0 after present, 1 before `display_get`, 2 after;
  - effects: 1 = a new sound effect every 4 frames.
  
  `BENCH_PROF` rows carry `audio_us` and `audio_wait_us`, and every step's `BENCH_RSPSTATE` row its `starved` polls. Opus steps run only in `SND_OPUS=1` builds, first, so the VADPCM steps later reuse the channel Opus played on (D31).
- **`snd_stats()`** counts sounds played, stolen and dropped since boot, and the starved polls. A high `dropped` count means too few voices or too many high-priority sounds; any `starved` poll is a gap in the sound.

## Limits

- wav64 only. The Makefile converts `*.xm` to `.xm64`, but nothing plays XM or YM modules.
- Sound effects are mono one-shots, with no pitch control and no looping effects, and must all share one encoding (D31); an Opus effect cannot play on two voices at once ([Setup and channels](#setup-and-channels)).
- A positional sound's pan and distance are fixed when it starts.
- Muted music restarts from the top when it becomes audible again.
- Eight effect voices and two music slots by default, so a third track during a crossfade cuts the oldest. There is one listener.
- One bank at a time, of at most `SND_MAX_SOUNDS` rows (64 by default). Switching banks stops every sound at once, music included, and ids then name the new bank's rows ([Switching banks between levels](#switching-banks-between-levels)).
- The output rate, the latency, the voices, the music slots and the bank size are compile-time defines in `src/audio/audio.h` (`SND_OUTPUT_HZ` 22,050, `SND_OUTPUT_LATENCY` 4, `SND_VOICES` 8, `SND_MUSIC_SLOTS` 2, `SND_MAX_SOUNDS` 64), each overridable from the game's `game.mk` ([Limits and their defines](#limits-and-their-defines)); [CONFIG.md](CONFIG.md#audio-srcaudio) says what each costs.

## Source files

| File | Purpose |
|---|---|
| [src/audio/audio.h](../src/audio/audio.h), [src/audio/audio.c](../src/audio/audio.c) | `snd_*` API: the limits, `SndBus` and `SoundDef`, `snd_set_bank()` and the bank's loading, mixer setup, voices, music slots, volume ramps, per-frame update |
| [src/audio/snd_mix.h](../src/audio/snd_mix.h), [src/audio/snd_mix.c](../src/audio/snd_mix.c) | pure helpers: the bank lookup, voice choice and positional gains (host-tested) |
| [src/scenes/game_sounds.h](../src/scenes/game_sounds.h), [src/scenes/game_sounds.c](../src/scenes/game_sounds.c) | the demo game's bank: its `SoundId` enum and the `game_sounds[]` table |
| [src/main.c](../src/main.c) | the demo registers its bank (`snd_set_bank()` before `engine_init()`) |
| [src/engine/engine.c](../src/engine/engine.c) | `snd_init()`, and `audio_poll()` at the three poll points |
| [tests/host/test_audio.c](../tests/host/test_audio.c) | bank lookup, voice stealing and positional gain tests |
| [tools/gen_placeholder_audio.py](../tools/gen_placeholder_audio.py) | regenerates the placeholder WAVs |
| [Makefile](../Makefile), [src/scenes/game.mk](../src/scenes/game.mk) | WAV/XM conversion, `AUDIOCONV_*_FLAGS`, `SND_OPUS`; the demo's debug-only encodings (`GAME_DEBUG_ASSETS` in `game.mk`) |

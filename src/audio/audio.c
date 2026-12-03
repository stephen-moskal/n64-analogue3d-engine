#include "audio.h"
#include "snd_mix.h"
#include "../debug/stats.h"
#include <libdragon.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// mixer_try_play() is still marked preview at libdragon 39d0d6096; with
// LIBDRAGON_PREVIEW=1 its use warns (deprecated). Silenced for this file
// alone, so a new preview use elsewhere still shows in the build output.
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"

// --- Configuration (the limits are in audio.h) ---

#ifndef SND_ENABLE_OPUS
#define SND_ENABLE_OPUS   0       // Makefile: SND_OPUS=1 links the Opus decoder
#endif

// Channel map: each music slot owns a channel pair (a stereo track plays on
// ch and ch+1); the effect voices follow, one channel each (effects must be mono).
#define MUSIC_CH(slot)    ((slot) * 2)
#define VOICE_CH0         (SND_MUSIC_SLOTS * 2)
#define MIXER_CHANNELS    (VOICE_CH0 + SND_VOICES)

_Static_assert(SND_MAX_SOUNDS >= 1 && SND_MAX_SOUNDS <= UINT16_MAX, "SND_MAX_SOUNDS: 1..65535");
_Static_assert(SND_VOICES >= 1 && SND_MUSIC_SLOTS >= 1, "SND_VOICES, SND_MUSIC_SLOTS: at least 1 each");
_Static_assert(MIXER_CHANNELS <= MIXER_MAX_CHANNELS,
               "2 x SND_MUSIC_SLOTS + SND_VOICES exceeds MIXER_MAX_CHANNELS (libdragon mixer.h)");

#define VOL_EPS           1e-4f
#define MIN_RAMP_S        0.05f   // even "immediate" volume changes ramp over 50 ms: no clicks

// --- Volume ramps (stepped once per snd_update) ---

typedef struct {
    float cur, target, rate;      // rate in volume units per second
} Ramp;

static void ramp_set(Ramp *r, float target, float seconds) {
    if (seconds < MIN_RAMP_S) seconds = MIN_RAMP_S;
    r->target = target;
    r->rate = fabsf(target - r->cur) / seconds;
}

static bool ramp_step(Ramp *r, float dt) {
    if (r->cur == r->target) return false;
    float step = r->rate * dt;
    if (fabsf(r->target - r->cur) <= step) r->cur = r->target;
    else r->cur += (r->target > r->cur) ? step : -step;
    return true;
}

// --- State ---

typedef struct {
    wav64_t  wav;
    bool     open;         // file opened
    bool     playing;      // on its mixer channel(s)
    bool     closing;      // fading out, released at silence
    int      id;
    int      ring;         // track the channel's sample ring was last set up for (SND_NONE: a fresh ring)
    float    volume;       // the track's bank volume
    Ramp     fade;         // track fade 0..1
    float    applied;      // last volume sent to the mixer
} MusicSlot;

typedef struct {
    int   id;
    float l, r;            // gains before the bus and master volumes
} VoiceInfo;

// Per-sound flags, found when the bank loads
enum {
    SF_FOUND = 1 << 0,     // the file is in the ROM
    SF_OPEN  = 1 << 1,     // an effect, open in sfx_wave[sfx_slot[id]]
};

static bool            snd_ready;
static const SoundDef *bank;              // the game's table (snd_set_bank)
static int             bank_rows;         // rows registered
static int             bank_count;        // rows loaded: 0 until the bank loads, at most SND_MAX_SOUNDS
static Ramp            vol[SND_VOL_COUNT];
static MusicSlot       music[SND_MUSIC_SLOTS];
static int             music_active = -1;          // slot of the current track
static wav64_t        *sfx_wave;          // the bank's open effects: one heap block per bank load
static uint8_t         sound_flags[SND_MAX_SOUNDS];
static uint16_t        sfx_slot[SND_MAX_SOUNDS];     // an effect's entry in sfx_wave
static SndVoiceSlot    voice_slot[SND_VOICES];
static VoiceInfo       voice_info[SND_VOICES];
static uint32_t        voice_serial;
static vec3_t          listener_pos, listener_right = {1.0f, 0.0f, 0.0f};
static SndPollPoint    poll_point = SND_POLL_AFTER_DISPLAY;
static SndMixMode      mix_mode = SND_MIX_ASYNC;
static bool            polled;       // the first poll finds the queue empty by design
static SndStats        st;
static float           ch_limit_hz[MIXER_CHANNELS];  // frequency limit set per channel (0 = libdragon default)

// --- Helpers ---

static float sfx_bus(void)   { return vol[SND_VOL_MASTER].cur * vol[SND_VOL_SFX].cur; }
static float music_bus(void) { return vol[SND_VOL_MASTER].cur * vol[SND_VOL_MUSIC].cur; }

static void apply_voice_volume(int v) {
    float b = sfx_bus();
    mixer_ch_set_vol(VOICE_CH0 + v, voice_info[v].l * b, voice_info[v].r * b);
}

// The bank row of a sound the module can play on `bus`, or NULL: an array
// index, no search (game code plays sounds in its frame update)
static inline const SoundDef *playable(int id, SndBus bus) {
    if (!snd_ready) return NULL;
    return snd_bank_entry(bank, bank_count, id, bus);
}

// Give channels a new sample ring. libdragon 39d0d6096 asserts "samplebuffer
// too small" when a channel reuses its ring for a waveform of another
// encoding: after a block codec (Opus, ULC), mixer_ch_play resizes the ring
// for the new sample unit with the old codec's append margin. Changing a
// channel's limits frees its ring (mixer_ch_set_limits), so the limit is
// bumped and restored and the next waveform allocates a ring of its own.
// Music slots do this whenever a different track starts on them (the codec
// is not visible through libdragon's stable API); sound effects share one
// encoding (the Makefile converts the whole directory alike) and keep theirs,
// until another bank is registered.
static void fresh_ring(int ch, int nch) {
    for (int c = ch; c < ch + nch; c++) {
        if (mixer_ch_playing(c)) continue;
        mixer_ch_set_limits(c, 0, ch_limit_hz[c] + 1.0f, 0);   // frees the ring
        mixer_ch_set_limits(c, 0, ch_limit_hz[c], 0);
    }
}

static void music_close(int s) {
    MusicSlot *m = &music[s];
    if (m->playing) mixer_ch_stop(MUSIC_CH(s));
    if (m->open) wav64_close(&m->wav);
    m->open = m->playing = m->closing = false;
    if (music_active == s) music_active = -1;
}

// Fade the track. Once it settles at silence (muted) it stops, so nothing is
// decoded; heard again, it restarts from the top. Compressed audio can only
// seek to skip points (none unless audioconv64 --wav-seek adds them), so a
// resume in the middle is not possible in general.
static void music_update(int s, float dt) {
    MusicSlot *m = &music[s];
    if (!m->open) return;
    ramp_step(&m->fade, dt);

    if (m->closing && m->fade.cur <= VOL_EPS) {
        music_close(s);
        return;
    }

    float eff = music_bus() * m->volume * m->fade.cur;
    float eff_target = vol[SND_VOL_MASTER].target * vol[SND_VOL_MUSIC].target *
                       m->volume * m->fade.target;
    int ch = MUSIC_CH(s);

    if (m->playing && eff <= VOL_EPS && eff_target <= VOL_EPS) {
        mixer_ch_stop(ch);
        m->playing = false;
        return;
    }
    if (!m->playing && eff_target > VOL_EPS) {     // not while fading out
        if (m->ring != SND_NONE && m->ring != m->id) fresh_ring(ch, 2);
        m->ring = m->id;
        wav64_play(&m->wav, ch);                   // from the start
        m->playing = true;
        m->applied = -1.0f;                       // force the volume below
    }
    if (m->playing && eff != m->applied) {
        mixer_ch_set_vol(ch, eff, eff);
        m->applied = eff;
    }
}

static int play_voice(int id, const SoundDef *def, float l, float r) {
    int v = snd_voice_choose(voice_slot, SND_VOICES, def->priority);
    if (v < 0) { st.dropped++; return -1; }
    int ch = VOICE_CH0 + v;
    if (voice_slot[v].active) { st.stolen++; mixer_ch_stop(ch); }

    voice_slot[v] = (SndVoiceSlot){ .active = true, .priority = def->priority, .serial = ++voice_serial };
    voice_info[v] = (VoiceInfo){ .id = id, .l = l * def->volume, .r = r * def->volume };
    wav64_play(&sfx_wave[sfx_slot[id]], ch);
    apply_voice_volume(v);
    st.played++;
    return v;
}

static bool file_exists(const char *path) {
    FILE *f = fopen(path, "rb");
    if (f) fclose(f);
    return f != NULL;
}

// A mixer channel plays waveforms up to its frequency limit, by default the
// output rate; a faster one asserts in libdragon's mixer (release builds do
// not check). Opus is always 48 kHz, and a WAV converted without
// --wav-resample keeps its own rate. Loading a bank raises each channel
// group's limit to its fastest sound, so the sample buffers are sized once
// and nothing is reallocated during play. Limits never go down: a later
// bank with slower sounds keeps the larger rings.
static void raise_rate_limit(int ch0, int count, float max_hz) {
    if (max_hz <= audio_get_frequency() * 1.01f) return;         // the default covers it
    for (int ch = ch0; ch < ch0 + count; ch++) {
        if (ch_limit_hz[ch] >= max_hz) continue;
        mixer_ch_set_limits(ch, 0, max_hz, 0);
        ch_limit_hz[ch] = max_hz;
    }
}

// --- The bank ---

// Load the registered bank: open every effect into one heap block sized to
// the bank's effects (they stay open: their headers and sample buffers are
// reused by every play), look every track up and read its rate (which also
// checks it at load rather than when it first plays), then raise the channel
// limits. A missing file is one log line and a silent sound, never an
// assert: a game's first build may have no sounds at all. The fastest rates
// found go to *music_hz and *sfx_hz.
static void bank_load(float *music_hz, float *sfx_hz) {
    bank_count = snd_bank_size(bank, bank_rows, SND_MAX_SOUNDS);
    *music_hz = *sfx_hz = 0.0f;
    if (bank_count == 0) {
        debugf("Sound bank: none registered (snd_set_bank): every sound is silent\n");
        return;
    }
    assertf(bank_rows <= SND_MAX_SOUNDS,
            "sound bank of %d rows, SND_MAX_SOUNDS is %d: build with -DSND_MAX_SOUNDS=%d (audio.h)",
            bank_rows, SND_MAX_SOUNDS, bank_rows);

    // A missing effect leaves its entry unused: the block is exact for a
    // bank whose files are all in the ROM
    int slots = snd_bank_effect_count(bank, bank_count);
    sfx_wave = slots ? malloc(slots * sizeof(wav64_t)) : NULL;
    if (slots && !sfx_wave) debugf("Sound bank: no memory for %d effects: effects silent\n", slots);

    int effects = 0, tracks = 0, missing = 0;
    for (int i = 0; i < bank_count; i++) {
        const SoundDef *d = &bank[i];
        sound_flags[i] = 0;
        if (!d->path) continue;                               // an unused id
        if (d->bus != SND_BUS_SFX && d->bus != SND_BUS_MUSIC) {
            debugf("Sound bank: id %d (%s): unknown bus %d, silent\n", i, d->path, (int)d->bus);
            continue;
        }
        if (!file_exists(d->path)) {
            debugf("Sound bank: id %d: %s not in the ROM, silent\n", i, d->path);
            missing++;
            continue;
        }
        if (d->bus == SND_BUS_SFX) {
            if (!sfx_wave) continue;
            wav64_t *w = &sfx_wave[effects];
            wav64_open(w, d->path);
            bool mono = w->wave.channels == 1;
            assertf(mono, "%s: sound effects must be mono", d->path);
            if (!mono) {                   // release builds: silent, never on two voices' channels
                wav64_close(w);
                continue;
            }
            sound_flags[i] = SF_FOUND | SF_OPEN;
            sfx_slot[i] = (uint16_t)effects;
            if (w->wave.frequency > *sfx_hz) *sfx_hz = w->wave.frequency;
            effects++;
        } else {
            wav64_t probe;
            wav64_open(&probe, d->path);
            if (probe.wave.frequency > *music_hz) *music_hz = probe.wave.frequency;
            wav64_close(&probe);
            sound_flags[i] = SF_FOUND;
            tracks++;
        }
    }
    raise_rate_limit(0, VOICE_CH0, *music_hz);
    raise_rate_limit(VOICE_CH0, SND_VOICES, *sfx_hz);
    debugf("Sound bank: %d ids, %d effects open, %d tracks, %d missing\n",
           bank_count, effects, tracks, missing);
    (void)effects; (void)tracks; (void)missing;    // debugf is compiled out in release
}

// Stop every sound and close the bank's effects (the registration is kept).
// wav64_close() stops the channels playing an effect and waits for the
// pending mix, so the block is free of readers when it is freed.
static void bank_unload(void) {
    snd_stop_all_sfx();
    for (int s = 0; s < SND_MUSIC_SLOTS; s++) music_close(s);
    for (int i = 0; i < bank_count; i++) {
        if (sound_flags[i] & SF_OPEN) wav64_close(&sfx_wave[sfx_slot[i]]);
        sound_flags[i] = 0;
    }
    free(sfx_wave);
    sfx_wave = NULL;
    bank_count = 0;
}

void snd_set_bank(const SoundDef *new_bank, int count) {
    if (snd_ready) {
        bank_unload();
        // Another bank's sounds may use other encodings: every channel gets a
        // fresh ring (all are stopped now)
        fresh_ring(0, MIXER_CHANNELS);
        for (int s = 0; s < SND_MUSIC_SLOTS; s++) music[s].ring = SND_NONE;
    }
    bank = new_bank;
    bank_rows = count;
    if (snd_ready) {
        float music_hz, sfx_hz;
        bank_load(&music_hz, &sfx_hz);
        debugf("Sound bank: fastest music %.0f Hz, SFX %.0f Hz\n", music_hz, sfx_hz);
    }
}

// --- Lifecycle ---

void snd_init(void) {
    audio_init(SND_OUTPUT_HZ, SND_OUTPUT_LATENCY);
    mixer_init(MIXER_CHANNELS);
#if SND_ENABLE_OPUS
    wav64_init_compression(3);        // Opus files (level 3): ~94 KB more RAM (SND_OPUS=1)
#endif

    memset(music, 0, sizeof(music));
    for (int s = 0; s < SND_MUSIC_SLOTS; s++) music[s].ring = SND_NONE;
    memset(voice_slot, 0, sizeof(voice_slot));
    memset(&st, 0, sizeof(st));
    for (int ch = 0; ch < MIXER_CHANNELS; ch++) ch_limit_hz[ch] = 0.0f;
    st.voices_max = SND_VOICES;
    music_active = -1;
    for (int i = 0; i < SND_VOL_COUNT; i++) vol[i] = (Ramp){ 1.0f, 1.0f, 0.0f };

    // The bank registered before engine_init(); without one the module comes
    // up silent, and a later snd_set_bank() loads it
    float music_hz, sfx_hz;
    bank_load(&music_hz, &sfx_hz);

    snd_ready = true;
    debugf("Audio initialized: %d Hz, %d channels (%d SFX voices); fastest music %.0f Hz, SFX %.0f Hz\n",
           SND_OUTPUT_HZ, MIXER_CHANNELS, SND_VOICES, music_hz, sfx_hz);
}

void snd_cleanup(void) {
    if (!snd_ready) return;
    bank_unload();
    mixer_close();
    audio_close();
    snd_ready = false;
}

// --- Frame update ---

void snd_update(float dt) {
    if (!snd_ready) return;

    bool vol_changed = false;
    for (int i = 0; i < SND_VOL_COUNT; i++) vol_changed |= ramp_step(&vol[i], dt);

    for (int s = 0; s < SND_MUSIC_SLOTS; s++) music_update(s, dt);

    int active = 0;
    for (int v = 0; v < SND_VOICES; v++) {
        if (!voice_slot[v].active) continue;
        if (!mixer_ch_playing(VOICE_CH0 + v)) { voice_slot[v].active = false; continue; }
        active++;
        if (vol_changed) apply_voice_volume(v);
    }

    // Nothing queued means the AI has run out of samples: a gap
    int queued = audio_get_queued_buffers();
    if (polled && queued == 0) { st.starved++; STATS_INC(snd_starved); }
    polled = true;

    int filled = 0;
    if (mix_mode == SND_MIX_ASYNC) {
        // Queue the mix as high-priority RSP work and carry on: the RSP mixes
        // when it next finishes a command, long before the AI reaches those
        // buffers. Fills all free buffers but one (libdragon's pacing)
        mixer_try_play();
        filled = audio_get_queued_buffers() - queued;
        if (filled < 0) filled = 0;   // the AI finished a buffer meanwhile
    } else {
        // Fill every free buffer: after a long frame several are free, and
        // leaving them empty would be an audible gap
        while (audio_can_write()) {
            short *buf = audio_write_begin();
            mixer_poll(buf, audio_get_buffer_length());
            audio_write_end();
            filled++;
        }
    }

    st.voices_active = active;
    st.buffers_filled = filled;
    STATS_SET(snd_voices, active);
    STATS_SET(snd_buffers, filled);
    st.music_paused = music_active >= 0 && !music[music_active].playing;
}

void snd_set_poll_point(SndPollPoint point) {
    if (point >= 0 && point < SND_POLL_COUNT) poll_point = point;
}

SndPollPoint snd_get_poll_point(void) { return poll_point; }

void snd_set_mix_mode(SndMixMode mode) {
    if (mode >= 0 && mode < SND_MIX_COUNT) mix_mode = mode;
}

SndMixMode snd_get_mix_mode(void) { return mix_mode; }

// --- Sound effects ---

bool snd_available(int id) {
    return id >= 0 && id < bank_count && (sound_flags[id] & SF_FOUND);
}

int snd_play(int id) {
    const SoundDef *def = playable(id, SND_BUS_SFX);
    if (!def || !(sound_flags[id] & SF_OPEN)) return -1;
    return play_voice(id, def, 1.0f, 1.0f);
}

int snd_play_at(int id, vec3_t pos, float gain) {
    const SoundDef *def = playable(id, SND_BUS_SFX);
    if (!def || !(sound_flags[id] & SF_OPEN)) return -1;
    if (def->max_dist <= 0.0f) return play_voice(id, def, gain, gain);   // not positional

    float l, r;
    snd_spatial_gains(listener_pos, listener_right, pos, def->min_dist, def->max_dist, &l, &r);
    if (l * gain <= VOL_EPS && r * gain <= VOL_EPS) return -1;     // out of range: keep the voice
    return play_voice(id, def, l * gain, r * gain);
}

void snd_stop(int voice) {
    if (!snd_ready || voice < 0 || voice >= SND_VOICES) return;
    if (voice_slot[voice].active) mixer_ch_stop(VOICE_CH0 + voice);
    voice_slot[voice].active = false;
}

void snd_stop_all_sfx(void) {
    for (int v = 0; v < SND_VOICES; v++) snd_stop(v);
}

void snd_set_listener(vec3_t position, vec3_t right) {
    listener_pos = position;
    listener_right = right;
}

// --- Music ---

void snd_music_play(int id, float fade_s) {
    const SoundDef *def = playable(id, SND_BUS_MUSIC);
    if (!def) return;
    if (music_active >= 0 && music[music_active].id == id) return;   // already the current track
    if (!(sound_flags[id] & SF_FOUND)) return;     // not in the ROM: logged when the bank loaded

    if (music_active >= 0) {                  // fade the current track out
        music[music_active].closing = true;
        ramp_set(&music[music_active].fade, 0.0f, fade_s);
    }
    // A free slot; if every slot is busy (a crossfade still running), reuse
    // one that is not the track just told to fade out; with a single slot,
    // the new track cuts the old one
    int s = -1;
    for (int i = 0; i < SND_MUSIC_SLOTS && s < 0; i++) if (!music[i].open) s = i;
    for (int i = 0; i < SND_MUSIC_SLOTS && s < 0; i++) if (i != music_active) s = i;
    if (s < 0) s = music_active;
    if (music[s].open) music_close(s);

    MusicSlot *m = &music[s];
    wav64_open(&m->wav, def->path);
    wav64_set_loop(&m->wav, true);
    m->open = true;
    m->playing = m->closing = false;
    m->id = id;
    m->volume = def->volume;
    m->fade = (Ramp){ fade_s > 0.0f ? 0.0f : 1.0f, 1.0f, 0.0f };
    if (fade_s > 0.0f) ramp_set(&m->fade, 1.0f, fade_s);
    music_active = s;
    music_update(s, 0.0f);                    // starts it unless everything is muted
}

void snd_music_stop(float fade_s) {
    if (!snd_ready || music_active < 0) return;
    int s = music_active;
    music_active = -1;
    if (fade_s <= 0.0f) { music_close(s); return; }
    music[s].closing = true;
    ramp_set(&music[s].fade, 0.0f, fade_s);
}

int snd_music_current(void) {
    return music_active >= 0 ? music[music_active].id : SND_NONE;
}

// --- Volumes and stats ---

void snd_set_volume(SndVolume which, float v, float fade_s) {
    if (which < 0 || which >= SND_VOL_COUNT) return;
    if (v < 0.0f) v = 0.0f;
    if (v > 1.0f) v = 1.0f;
    ramp_set(&vol[which], v, fade_s);
}

float snd_get_volume(SndVolume which) {
    return (which >= 0 && which < SND_VOL_COUNT) ? vol[which].target : 0.0f;
}

const SndStats *snd_stats(void) { return &st; }

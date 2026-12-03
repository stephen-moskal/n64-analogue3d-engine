#include "engine_options.h"
#include "engine.h"
#include "../input/input.h"
#include "../audio/audio.h"

#define MASTER_FADE_S 0.25f      // Master On/Off fades rather than cuts

// One option taken: false for an option the game does not have
static bool take(SettingId id) {
    return id != ENGINE_OPTION_NONE && settings_take(id);
}

// A cap the engine refused (not 0 or a divisor of the display's rate, 30 on
// a 50 Hz display): the option goes back to the cap that runs, so the menu
// never shows one rate while the game runs at another. Without a choice for
// that cap, the display's rate (0) runs and is shown; without that either,
// the menu cannot match (logged: the table should offer 0)
static void frame_rate_refused(SettingId id, int asked) {
    int running = engine_fps_limit();
    if (!settings_set_int(id, running)) {
        running = 0;
        engine_set_fps_limit(0);
        if (!settings_set_int(id, 0))
            debugf("engine_options: frame rate %d refused and no choice of 0 to show instead\n", asked);
    }
    settings_take(id);                          // the choice shown is the one applied
    debugf("engine_options: frame rate %d refused by the display, the option shows %d again\n", asked, running);
    (void)asked;
}

void engine_options_apply(const EngineOptionIds *ids) {
    if (!ids) return;
    if (take(ids->frame_rate)) {
        int fps = settings_int(ids->frame_rate);
        if (!engine_set_fps_limit(fps)) frame_rate_refused(ids->frame_rate, fps);
    }
    // Latency: Classic uses the newest completed controller read and renders
    // ahead (the engine before S9); Low waits for the vblank's read while the
    // frame has room (INPUT_SYNC_AUTO); Lowest always waits and also starts
    // each frame only once the last one is on screen
    if (take(ids->latency)) {
        LatencyChoice l = (LatencyChoice)settings_int(ids->latency);
        input_set_sync(l == LATENCY_CLASSIC ? INPUT_SYNC_LATEST :
                       l == LATENCY_LOW ? INPUT_SYNC_AUTO : INPUT_SYNC_FRESH);
        engine_set_pacing(l == LATENCY_LOWEST ? ENGINE_PACING_LOW_LATENCY : ENGINE_PACING_THROUGHPUT);
    }
    if (take(ids->rumble))
        input_rumble_enable(settings_bool(ids->rumble));
    // The VI's filter and gamma: the engine hands a change to libdragon at
    // the next frame boundary, and the VI shows it a few frames later
    // (docs/DISPLAY.md). Both are taken (no short cut), then both applied
    bool display = take(ids->vi_filter);
    display |= take(ids->gamma);
    if (display) {
        if (ids->vi_filter != ENGINE_OPTION_NONE) engine_set_vi_filter((DisplayFilter)settings_int(ids->vi_filter));
        if (ids->gamma != ENGINE_OPTION_NONE)     engine_set_gamma((DisplayGamma)settings_int(ids->gamma));
    }
    // The sound module's volumes. Master Off fades everything out, and silent
    // music stops decoding (docs/AUDIO.md)
    bool sound = take(ids->sound);
    sound |= take(ids->sfx_volume);
    sound |= take(ids->music_volume);
    if (sound) {
        if (ids->sound != ENGINE_OPTION_NONE)
            snd_set_volume(SND_VOL_MASTER, settings_bool(ids->sound) ? 1.0f : 0.0f, MASTER_FADE_S);
        if (ids->sfx_volume != ENGINE_OPTION_NONE)
            snd_set_volume(SND_VOL_SFX, settings_float(ids->sfx_volume), 0.0f);
        if (ids->music_volume != ENGINE_OPTION_NONE)
            snd_set_volume(SND_VOL_MUSIC, settings_float(ids->music_volume), 0.0f);
    }
}

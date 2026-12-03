#ifndef ENGINE_FRAME_RATE_H
#define ENGINE_FRAME_RATE_H

// The frame-rate cap's arithmetic (docs/ENGINE.md, "Pacing and time"):
// which caps the engine accepts, the frame budget they give and how many
// vblanks a frame is meant to stay on screen. No libdragon here, so the host
// tests check it (tests/host/test_frame_rate.c); engine.c feeds it the
// display's rate and frametime.c judges presented frames with it.

#include <stdbool.h>

// The display's rate in whole frames per second from the rate libdragon
// measures (59.83 Hz on NTSC is 60, as libdragon rounds it for its own cap);
// `fallback` while it is not known yet (below 1 Hz: before display_init())
static inline int frame_rate_hz(float measured, int fallback) {
    return measured >= 1.0f ? (int)(measured + 0.5f) : fallback;
}

// A cap the engine accepts: 0 (the display's rate) or a divisor of the rate,
// so that every frame stays on screen for the same number of vblanks
static inline bool frame_rate_cap_valid(int fps, int hz) {
    return fps == 0 || (fps > 0 && hz > 0 && hz % fps == 0);
}

// The frame budget in ms: 1000 / cap, or 1000 / the display's rate without one
static inline float frame_rate_budget_ms(int fps, int hz) {
    const int rate = fps > 0 ? fps : hz;
    return rate > 0 ? 1000.0f / (float)rate : 0.0f;
}

// Vblanks a frame is meant to stay on screen at a budget (rounded, at least
// 1): 1 at 60 FPS, 2 at 30, 3 at 20 on a 60 Hz display; 2 at 25 on 50 Hz
static inline int frame_rate_target_vblanks(float budget_ms, int hz) {
    const int v = (int)(budget_ms * (float)hz / 1000.0f + 0.5f);
    return v < 1 ? 1 : v;
}

#endif

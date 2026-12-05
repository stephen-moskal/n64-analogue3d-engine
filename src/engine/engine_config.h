#ifndef ENGINE_CONFIG_H
#define ENGINE_CONFIG_H

// Engine-wide build constants (ROADMAP_v2 D9). One place for the screen
// format and the limits the renderer derives from it: render code uses these,
// never literals. Compile-time, so hot loops fold them. The screen format is
// nevertheless fixed at 320x240, 16-bit, three framebuffers today: the menu
// and text box layouts, the overlay, the panorama and the VI filters assume
// it (docs/CONFIG.md, "The screen resolution", lists what a change touches).

// Frame buffer: 320x240, 16-bit, triple-buffered (display_init in engine.c)
#define ENGINE_SCREEN_W     320
#define ENGINE_SCREEN_H     240
#define ENGINE_FB_COUNT     3

// EXPERIMENTAL, off by default. 1: engine_clear_z() ends libdragon's hold on
// the frame's RDP commands right after the Z clear, so the RDP gets each
// command as the RSP writes it and not 2-5 ms into the frame (engine.h,
// docs/ENGINE.md "The hold released"). It raised the benchmark's ceilings on
// the console. The RDP hang first seen with it was D48, a defect of the normal
// build, since fixed; the release itself has not been soaked: do not ship a
// game with it yet.
// 0: the frame is what it always was, and the build holds none of its code.
// `make HOLD_RELEASE=1` builds the experiment; docs/CONFIG.md
#ifndef ENGINE_HOLD_RELEASE
#define ENGINE_HOLD_RELEASE 0
#endif

// 1 (the default, and the only value for a game): after a SYNC_FULL inside a
// frame (the Z clear's fence, the end of a nested render target) the RSP waits
// until the CPU has acknowledged it before it goes on (engine_rdp_settle(),
// engine.h; D48: without the wait the RDP can stop for good on the Analogue
// 3D). 0 leaves the wait out: only for the control build of the tour's Dialog
// Soak (`make TOUR=1 RDP_SETTLE=0`), which must then hang. docs/CONFIG.md
#ifndef ENGINE_RDP_SETTLE
#define ENGINE_RDP_SETTLE 1
#endif

// Largest frame time handed to update code (s): a long stall (loading, a
// breakpoint) must not make physics take one huge step
#define ENGINE_MAX_DT       0.1f

// Guard band: vertices projected further than this outside the screen would
// overflow the RDP's fixed-point edge coefficients, so a triangle with such a
// vertex is dropped (or clipped where the renderer clips). Screen px.
#define ENGINE_GUARD_MARGIN 1024.0f
#define ENGINE_GUARD_X_MIN  (-ENGINE_GUARD_MARGIN)
#define ENGINE_GUARD_X_MAX  ((float)ENGINE_SCREEN_W + ENGINE_GUARD_MARGIN)
#define ENGINE_GUARD_Y_MIN  (-ENGINE_GUARD_MARGIN)
#define ENGINE_GUARD_Y_MAX  ((float)ENGINE_SCREEN_H + ENGINE_GUARD_MARGIN)

#endif

#ifndef ENGINE_H
#define ENGINE_H

// Engine core (ROADMAP_v2 S6): brings the hardware and the engine subsystems
// up, then runs the frame loop. The game (main.c) builds its menus and scenes
// in between and hands them over in an EngineApp. See docs/ENGINE.md.
//
//   engine_init();                       // display, rdpq, DFS, input, text, audio, Z-buffer
//   ... build the Start menu, scene manager, first scene ...
//   engine_run(&(EngineApp){ .scenes = &mgr, .menu = &menu, .on_frame = app_frame });
//
// A game that wants less, or another display state at boot, passes an
// EngineConfig (engine_setup.h):
//   engine_init_ex(&ENGINE_CONFIG(.title = "My Game", .audio = false));

#include <libdragon.h>
#include <rspq_constants.h>       // SP_STATUS_SIG_RDPSYNCFULL (engine_rdp_settle)
#include "engine_config.h"
#include "engine_setup.h"
#include "display_opts.h"
#include "frame_queue.h"
#include "../scene/scene.h"
#include "../ui/menu.h"

typedef struct {
    SceneManager *scenes;          // updated and drawn every frame
    const Menu   *menu;            // the Start menu: the debug overlay hides while it is open (may be NULL)
    // Called every frame after the scene update and the debug tooling, before
    // rendering: game-level logic such as scene switches (may be NULL)
    void (*on_frame)(float dt);
} EngineApp;

// Bring up debug output, the display, rdpq, DFS, input, text, audio, the
// atmosphere and the shared Z-buffer. Call once, first. The same as
// engine_init_ex(&ENGINE_CONFIG_DEFAULT): audio, every engine font, the
// display Bilinear without gamma, no frame-rate cap.
void engine_init(void);

// engine_init() with a configuration (engine_setup.h: EngineConfig,
// ENGINE_CONFIG(...)): leave audio or fonts out, register the sound bank,
// name the game in the log, choose the display's filter, gamma and frame-rate
// cap at boot. Fields out of range are corrected and logged (debug builds).
// NULL is the default. Call once, first, instead of engine_init().
void engine_init_ex(const EngineConfig *config);

// The configuration engine_init_ex() ran with, after its checks (the default
// before it ran)
const EngineConfig *engine_config(void);

// The frame loop. Does not return. Each frame: (pacing), (a display option
// change), a framebuffer (display_get), the audio mix, input as of that vblank (input_poll), the
// scene update, debug tooling, the app's on_frame, rumble out, render,
// present. Input is read after the framebuffer wait, not before it, so the
// frame acts on the newest controller read (docs/ENGINE.md, "Frame loop").
//
// dt is display_get_delta_time(): the filtered time between presented
// frames, a whole number of vblanks (1/60 s at a steady 60 FPS), not the
// loop's own wall time, which jitters under triple buffering (D19).
void engine_run(const EngineApp *app);

// Frame rate cap: 0 for the display's rate (60 NTSC, 50 PAL), or a divisor of
// it (NTSC: 30, 20, 15, 12, 10 ...), so that every frame is shown for the
// same number of vblanks. Anything else is refused: false, a debug log, and
// the cap stays. The display module enforces it (display_set_fps_limit):
// display_get() waits, no busy loop.
bool engine_set_fps_limit(int fps);
int  engine_fps_limit(void);

// Frame pacing. THROUGHPUT renders ahead into the free framebuffer (triple
// buffering): the steadiest frame rate, input shown about 2 vblanks after
// its read. LOW_LATENCY starts a frame only once the previous one is on
// screen: 1 vblank, as long as a frame (CPU and RDP) fits the budget; a
// frame that does not waits for the next vblank, like double buffering.
typedef enum {
    ENGINE_PACING_THROUGHPUT,
    ENGINE_PACING_LOW_LATENCY,
} EnginePacing;

void         engine_set_pacing(EnginePacing pacing);
EnginePacing engine_pacing(void);

// Frame budget in ms for the current cap: 1000 / cap, or 1000 / the display's
// rate without one (16.67 at 60 FPS, 33.33 at 30, 50 at 20; 20 on PAL).
// INPUT_SYNC_AUTO compares the CPU's work against it; the frame-time
// statistics count a frame late when it stays on screen longer than the
// budget's vblanks (1 at 60, 2 at 30, 3 at 20 on NTSC; frame_rate.h). Kept
// up to date by engine_set_fps_limit() and engine_init(): a load.
float engine_frame_budget_ms(void);

// Display options (docs/DISPLAY.md): the VI's output filter and gamma. The
// setters take effect at the next frame boundary (display_change(), with the
// first frame drawn after it); a DISPLAY row is logged when the change is
// handed over and when VI_CTRL shows it. The getters return what was last
// set. Boot: DISPLAY_FILTER_DEFAULT, DISPLAY_GAMMA_DEFAULT.
void          engine_set_vi_filter(DisplayFilter filter);
void          engine_set_gamma(DisplayGamma gamma);
DisplayFilter engine_vi_filter(void);
DisplayGamma  engine_gamma(void);

typedef struct {
    DisplayFilter filter;          // the options last handed to libdragon
    DisplayGamma  gamma;
    bool          settled;         // nothing to request or wait for. Not proof the VI shows the options: a
                                   // timed-out change is no longer followed either; compare vi_ctrl with
                                   // display_ctrl_bits() for that (Bench = Display's ctrl_ok)
    int           applied_after;   // frames the last change took to reach VI_CTRL; -1: pending or timed out
    uint32_t      vi_ctrl;         // libdragon's copy of VI_CTRL (vi_read), written to the VI every vblank it changes
    uint32_t      vi_ctrl_hw;      // the VI_CTRL register itself
    uint32_t      vi_x_scale;      // libdragon's copy of VI_X_SCALE (0x201 unfiltered: display_x_scale)
} EngineDisplayStatus;

void engine_display_status(EngineDisplayStatus *out);

// The Z-buffer shared by all scenes (ENGINE_SCREEN_W x ENGINE_SCREEN_H, RGBA16),
// from display_get_zbuf(): allocated at the top of RDRAM, away from the
// framebuffers
surface_t *engine_zbuf(void);

// After a SYNC_FULL inside a frame: makes the RSP wait until the CPU's
// interrupt handler has acknowledged it, before the RSP hands the RDP anything
// more (D48, docs/ENGINE.md "After a SYNC_FULL inside a frame").
//
// Why: libdragon's RSP code hands the RDP its next buffer as soon as the RDP
// reports the SYNC_FULL done; the CPU acknowledges the RDP's interrupt some
// microseconds later. When the RDP is already drawing again at that moment it
// can stop for good on the Analogue 3D (the crash screen's "RDP CRASHED",
// DP_STATUS busy with a buffer pending): found with a text box whose first
// offscreen layer was only cleared, at about one scene's first dialog in 6 to 10.
// libdragon waits for this acknowledgement itself before it sends the next
// SYNC_FULL, but not before the next buffer (docs/LIBDRAGON_FINDINGS.md,
// finding 13). The wait is not measurable in the benchmark (BENCHMARKS.md
// "Phase 4 - D48"): the RDP has nothing to draw while the RSP waits.
//
// engine_clear_z() and engine_detach() call it: game code needs it only after
// its own rdpq_sync_full() or rdpq_fence() in the middle of a frame. Safe
// while the frame records. The command is libdragon's internal
// RSPQ_CMD_TEST_WRITE_STATUS (wait for a signal, write nothing); CI checks its
// number against libdragon's command table (tools/ci_build.sh)
#define ENGINE_RSPQ_CMD_TEST_WRITE_STATUS 0x08
static inline void engine_rdp_settle(void) {
#if ENGINE_RDP_SETTLE
    rspq_write(0, ENGINE_RSPQ_CMD_TEST_WRITE_STATUS, 0, SP_STATUS_SIG_RDPSYNCFULL);
#endif
}

// Ends a nested render target: libdragon's rdpq_detach() (it restores the
// target attached before, and sends a SYNC_FULL), then engine_rdp_settle().
// Use it for every rdpq_attach() made while the frame's framebuffer is
// attached (an offscreen surface drawn into during the frame: the UI layers
// do), never a bare rdpq_detach(): CI refuses one in src/ and examples/.
// The frame's own target is ended by the engine (rdpq_detach_show())
static inline void engine_detach(void) {
    rdpq_detach();
    engine_rdp_settle();
}

// Clears the frame's Z-buffer to z: libdragon's rdpq_clear_z(), whose fence
// is a SYNC_FULL, then engine_rdp_settle(). The scene calls it (scene_draw);
// a game that draws a frame without a Scene calls it where it would call
// rdpq_clear_z().
//
// EXPERIMENTAL, only with ENGINE_HOLD_RELEASE 1 (engine_config.h; `make
// HOLD_RELEASE=1`): it then also ends libdragon's hold on the frame's RDP
// commands. After a SYNC_FULL (the end of every frame, and the fence inside
// the Z clear) libdragon's RSP code keeps writing RDP commands into the RDP's
// buffer but hands the RDP none of them until it next switches RDP buffers
// (the current dynamic buffer is full, or a block with RDP commands of its
// own runs) or reaches the next SYNC_FULL (docs/LIBDRAGON_FINDINGS.md, finding
// 11), so the RDP idles through the first 2.3-5.4 ms of the RSP's work on
// every frame. With the option this runs a block that holds three RDP sync
// commands, which makes the RSP switch buffers at once; from then on the RDP
// gets every command as the RSP writes it, until the frame's next SYNC_FULL.
// On the console that took 128 Tiny3D pillars from 53 to 60 FPS and 4.9 ms
// off the CPU path's RSP span (BENCHMARKS.md "Phase 4 - T2"). The RDP hang
// first seen with it was D48 (engine_rdp_settle above), fixed; the release
// has not been soaked yet, so the option is off and a build without it
// contains none of this code. Not inside rdpq_mode_begin() / rdpq_mode_end().
#if ENGINE_HOLD_RELEASE
void engine_clear_z(uint16_t z);
// The release on or off at run time (on by default in a build that has it).
// Benchmarks print it in BENCH_META (hold_release=)
void engine_set_hold_release(bool on);
bool engine_hold_release_enabled(void);
#else
static inline void engine_clear_z(uint16_t z) { rdpq_clear_z(z); engine_rdp_settle(); }
static inline void engine_set_hold_release(bool on) { (void)on; }
static inline bool engine_hold_release_enabled(void) { return false; }
#endif

// The framebuffer the current frame draws into, from display_get() until the
// next frame (diagnostics: the benchmark logs where the framebuffers are)
const surface_t *engine_framebuffer(void);
// The same, read inline, for optional modules (src/model/): see
// engine_frame_serial_inline() in frame_queue.h for why. engine.c writes it
extern const surface_t *engine_current_fb;
static inline const surface_t *engine_framebuffer_inline(void) { return engine_current_fb; }

// Bytes allocated first thing in engine_init() (make HEAP_PAD=N, a placement
// test; 0 normally)
uint32_t engine_heap_pad(void);

// Frame queue (Phase 3 S2, D38; on by default): each frame's drawing is
// recorded into an rspq queue and handed to the RSP in one go at the end of
// the frame, so the CPU builds frame N+1 while the RSP and RDP finish frame
// N. Off, drawing goes straight into libdragon's 2 KB command ring, and the
// CPU waits whenever the RSP is held up by the RDP: after every frame's
// SYNC_FULL the RSP sends nothing until the RDP has finished that frame.
// While the queue records, drawing code must not wait for the RSP
// (rspq_wait, rdpq_call_deferred assert): use engine_call_after_rdp().
// engine_frame_queue_release() (frame_queue.h) gives back its memory.
void engine_set_frame_queue(bool on);
bool engine_frame_queue(void);

// Runs fn(arg) once the RSP and RDP have finished everything submitted so
// far, without waiting (libdragon's rdpq_call_deferred, polled every frame).
// For freeing memory the RDP may still read (texture slots and UiLayer
// surfaces use it). Outside drawing there is no limit. While the frame
// queue records, the calls are kept until the frame is submitted, at most
// ENGINE_AFTER_RDP_PER_FRAME per frame: sized for a texture_cleanup() of all
// 16 slots plus 16 surfaces from one frame's draw code. A call past that is
// dropped, so its memory stays allocated (a leak, never a use after free),
// counted by engine_after_rdp_dropped(); debug builds assert. Free many
// things in update or cleanup code.
#define ENGINE_AFTER_RDP_PER_FRAME 32
void engine_call_after_rdp(void (*fn)(void *), void *arg);
uint32_t engine_after_rdp_dropped(void);

#endif

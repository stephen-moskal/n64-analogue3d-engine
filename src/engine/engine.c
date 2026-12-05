#include "engine.h"
#include "frame_rate.h"
#include "rsp_span.h"
#include "../input/input.h"
#include "../ui/text.h"
#include "../audio/audio.h"
#include "../render/atmosphere.h"
#include "../debug/engine_debug.h"
#include "../debug/debug_menu.h"
#include "../debug/stats.h"
#include "../debug/profiler.h"
#include "../debug/memstats.h"
#include "../debug/frametime.h"
#include "../debug/overlay.h"
#include "../debug/rdp_debug.h"
#include "../debug/testbed.h"
#include "../debug/remote.h"
#include <string.h>

// libdragon display APIs still marked preview at 39d0d6096, used here only:
// display_set_fps_limit, display_get_refresh_rate, display_get_delta_time, display_get_zbuf,
// display_change, vi_install_vblank_handler, vi_get_scanline and vi_read; rspq's queues
// (rspq_queue_*, the frame queue) and rdpq_call_deferred. With
// LIBDRAGON_PREVIEW=1 each use warns
// (deprecated); the warnings are silenced for this file alone, so a new
// preview use elsewhere still shows in the build output.
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"

#define PACE_TIMEOUT_MS 100      // low-latency pacing never waits longer for a frame to show
#define REFRESH_HZ_BEFORE_INIT 60   // the display's rate for the frame budget before display_init()

static int          fps_limit = 0;     // 0 = display rate
static float        frame_budget_ms = 1000.0f / REFRESH_HZ_BEFORE_INIT;   // for fps_limit (frame_budget_update)
static EnginePacing pacing = ENGINE_PACING_THROUGHPUT;
static surface_t   *zbuf;

// The display's format, fixed (engine_config.h): display_change() gets the
// same one and only another filter or gamma
static const resolution_t screen_res = {
    .width = ENGINE_SCREEN_W, .height = ENGINE_SCREEN_H, .interlaced = INTERLACE_OFF,
};

// display_opts.h mirrors these so that it builds without libdragon
_Static_assert(DISPLAY_LD_FILTERS_DISABLED == FILTERS_DISABLED &&
               DISPLAY_LD_FILTERS_RESAMPLE == FILTERS_RESAMPLE &&
               DISPLAY_LD_FILTERS_DEDITHER == FILTERS_DEDITHER &&
               DISPLAY_LD_FILTERS_RESAMPLE_ANTIALIAS == FILTERS_RESAMPLE_ANTIALIAS &&
               DISPLAY_LD_FILTERS_RESAMPLE_ANTIALIAS_DEDITHER == FILTERS_RESAMPLE_ANTIALIAS_DEDITHER,
               "display_opts.h: filter_options_t differs");
_Static_assert(GAMMA_NONE == 0 && DISPLAY_CTRL_GAMMA_BITS == (uint32_t)GAMMA_CORRECT_DITHER &&
               DISPLAY_CTRL_GAMMA_BITS == (uint32_t)VI_GAMMA_DITHER_ENABLE &&
               DISPLAY_CTRL_DIVOT == VI_DIVOT_ENABLE && DISPLAY_CTRL_AA_MASK == VI_AA_MODE_MASK &&
               DISPLAY_CTRL_AA_FETCH_ALWAYS == (uint32_t)VI_AA_MODE_RESAMPLE_FETCH_ALWAYS &&
               DISPLAY_CTRL_AA_FETCH_NEEDED == (uint32_t)VI_AA_MODE_RESAMPLE_FETCH_NEEDED &&
               DISPLAY_CTRL_AA_RESAMPLE == (uint32_t)VI_AA_MODE_RESAMPLE &&
               DISPLAY_CTRL_AA_NONE == (uint32_t)VI_AA_MODE_NONE &&
               DISPLAY_CTRL_DEDITHER == VI_DEDITHER_FILTER_ENABLE,
               "display_opts.h: VI_CTRL bits differ");
// libdragon's GAMMA_CORRECT is the gamma-dither bit alone at this pin (since
// its ce46e61e0; the hardware's gamma bit is bit 3), so Gamma = On passes bit
// 3 itself. Fails when libdragon changes it: check docs/DISPLAY.md, "Gamma".
_Static_assert((uint32_t)GAMMA_CORRECT == DISPLAY_CTRL_GAMMA_DITHER,
               "libdragon's GAMMA_CORRECT changed: revisit DISPLAY_GAMMA_ON");

// Display options (display_opts.h, docs/DISPLAY.md): the setters change what
// is wanted; the frame loop hands a change to libdragon before the next
// display_get() and follows it until VI_CTRL shows it
static DisplayTracker display_opts;

void engine_set_vi_filter(DisplayFilter f) {
    assertf(f >= 0 && f < DISPLAY_FILTER_COUNT, "engine_set_vi_filter(%d)", (int)f);
    if (f >= 0 && f < DISPLAY_FILTER_COUNT) display_opts.filter = f;
}

void engine_set_gamma(DisplayGamma g) {
    assertf(g >= 0 && g < DISPLAY_GAMMA_COUNT, "engine_set_gamma(%d)", (int)g);
    if (g >= 0 && g < DISPLAY_GAMMA_COUNT) display_opts.gamma = g;
}

DisplayFilter engine_vi_filter(void) { return display_opts.filter; }
DisplayGamma  engine_gamma(void) { return display_opts.gamma; }

void engine_display_status(EngineDisplayStatus *out) {
    *out = (EngineDisplayStatus){
        .filter = display_opts.req_filter, .gamma = display_opts.req_gamma,
        .settled = !display_tracker_busy(&display_opts),
        .applied_after = display_opts.applied_after,
        .vi_ctrl = vi_read(VI_CTRL), .vi_ctrl_hw = *VI_CTRL, .vi_x_scale = vi_read(VI_X_SCALE),
    };
}

// One DISPLAY row: the options last requested, the frames since, and the VI
// registers. vi_ctrl and vi_x_scale are libdragon's copies (vi_read), which
// its vblank interrupt writes to the VI after the handlers ran; vi_ctrl_hw is
// the register itself (at boot still the state before the first vblank)
static void display_log(const char *event) {
    uint32_t ctrl = vi_read(VI_CTRL);
    uint32_t hw = *VI_CTRL;
    uint32_t xs = vi_read(VI_X_SCALE);
    uint32_t want = display_ctrl_bits(display_opts.req_filter, display_opts.req_gamma);
    (void)event; (void)ctrl; (void)hw; (void)xs; (void)want;   // debugf is compiled out in release
    debugf("DISPLAY,%s,%s,%s,%d,0x%05lx,0x%05lx,0x%03lx,0x%05lx,%d\n", event,
           display_filter_name(display_opts.req_filter), display_gamma_name(display_opts.req_gamma),
           display_opts.wait, (unsigned long)ctrl, (unsigned long)hw, (unsigned long)(xs & 0xFFF),
           (unsigned long)want, (ctrl & DISPLAY_CTRL_MASK) == want);
}

// Not while the frame queue records: a frame boundary, before display_get().
// The first frame drawn after display_change() shows in the new mode.
static void display_update(void) {
    DisplayEvent ev = display_tracker_step(&display_opts, vi_read(VI_CTRL));
    if (ev == DISPLAY_EV_REQUEST) {
        display_change(screen_res, DEPTH_16_BPP, ENGINE_FB_COUNT,
                       (gamma_t)display_gamma_bits(display_opts.req_gamma),
                       (filter_options_t)display_filter_preset(display_opts.req_filter));
        display_log("request");
    } else if (ev == DISPLAY_EV_APPLIED) {
        display_log("applied");
    } else if (ev == DISPLAY_EV_TIMEOUT) {
        display_log("timeout");
    }
}

// The display's rate in whole frames per second: 60 for NTSC and MPAL, 50 for
// PAL (frame_rate.h). Before display_init() libdragon reports 0.
static int refresh_hz(void) {
    return frame_rate_hz(display_get_refresh_rate(), REFRESH_HZ_BEFORE_INIT);
}

// The budget is kept rather than computed where it is read: engine_run()
// reads it three times a frame, and a division and a call inlined there grew
// the loop's stack frame, which moves every render frame below it to other
// D-cache colours (engine/hot_data.ld). Set by engine_init() once the
// display's rate is known, and by every accepted cap.
static void frame_budget_update(void) {
    frame_budget_ms = frame_rate_budget_ms(fps_limit, refresh_hz());
}

bool engine_set_fps_limit(int fps) {
    // A cap that does not divide the display's rate would alternate frames
    // of one and two vblanks (libdragon allows it): uneven motion, and no
    // single budget to judge a frame against
    const int hz = refresh_hz();
    if (!frame_rate_cap_valid(fps, hz)) {
        ENGINE_LOG("engine_set_fps_limit(%d): not 0 or a divisor of the display's %d Hz: the cap stays %d\n",
                   fps, hz, fps_limit);
        return false;
    }
    if (fps == fps_limit) return true;
    fps_limit = fps;
    display_set_fps_limit((float)fps);
    frame_budget_update();
    return true;
}

int engine_fps_limit(void) { return fps_limit; }

float engine_frame_budget_ms(void) { return frame_budget_ms; }

void engine_set_pacing(EnginePacing p) { pacing = p; }
EnginePacing engine_pacing(void) { return pacing; }

surface_t *engine_zbuf(void) { return zbuf; }

#if ENGINE_HOLD_RELEASE
// EXPERIMENTAL: the hold released at the frame's start (engine.h). Running a
// block that holds RDP commands of its own makes the RSP switch RDP buffers,
// which is what ends libdragon's hold. The block holds the three sync
// commands: they change no RDP state, the idle RDP runs them at once, and a
// block that ends with all three leaves rdpq's CPU-side tracking as the fence
// left it (nothing pending)
static rspq_block_t *hold_release_block;
static bool          hold_release_on = true;
void engine_clear_z(uint16_t z) {
    rdpq_clear_z(z);
    engine_rdp_settle();        // the fence's SYNC_FULL acknowledged before the RDP gets more (D48)
    if (hold_release_on && hold_release_block) rspq_block_run(hold_release_block);
}
void engine_set_hold_release(bool on) { hold_release_on = on; }
bool engine_hold_release_enabled(void) { return hold_release_on; }
#endif

const surface_t *engine_current_fb;     // exported for engine_framebuffer_inline() (engine.h)
const surface_t *engine_framebuffer(void) { return engine_current_fb; }

// make HEAP_PAD=N (Phase 3 S1, D37): N bytes allocated before anything else
// move every later heap block in RDRAM (framebuffers, libdragon's command
// buffers) while code and static data stay where they are. N is data read at
// run time, forced into .data (a zero would go to .bss), so builds that differ
// only in N have the same code and layout
static volatile uint32_t heap_pad_bytes __attribute__((section(".data"))) = ENGINE_HEAP_PAD;
uint32_t engine_heap_pad(void) { return heap_pad_bytes; }

// Frame queue: each frame is recorded into an rspq queue from a small pool
// and run when the frame is complete. A queue is reused once the RSP has run
// it (the syncpoint queued behind its run); the lowest-numbered finished
// queue is taken, so only as many queues grow as there are frames in flight.
// Each keeps its largest frame (~100 bytes per triangle) until
// engine_frame_queue_release(). (Submitting a frame in segments, every 8
// mesh draws, was measured in S2b: 3 % more CPU and no less input lag.)
#define FRAME_QUEUES  4
#define PENDING_CALLS ENGINE_AFTER_RDP_PER_FRAME
static bool             frame_queue_on = true;
bool                    engine_frame_recording_flag;    // exported for frame_queue.h's inline readers
static int              fq_cur = -1;            // pool index being recorded
uint32_t                engine_frames_submitted;        // submission order (0: never run); exported too
static rspq_queue_t    *fq_queue[FRAME_QUEUES];
static rspq_syncpoint_t fq_done[FRAME_QUEUES];
static uint32_t         fq_ran[FRAME_QUEUES];   // serial of the queue's last run
static struct { void (*fn)(void *); void *arg; } pending_call[PENDING_CALLS];
static int              pending_calls;
static uint32_t         after_rdp_dropped;      // calls past PENDING_CALLS in one recorded frame

// libdragon internal (rspq_internal.h): runs the deferred calls whose
// syncpoints have passed. libdragon polls only inside its own waits and
// buffer switches, which the frame queue makes rare, so the engine polls
// once per frame
extern bool __rspq_deferred_poll(void);

void engine_set_frame_queue(bool on) { frame_queue_on = on; }
bool engine_frame_queue(void) { return frame_queue_on; }

void engine_call_after_rdp(void (*fn)(void *), void *arg) {
    if (!engine_frame_recording_flag) {
        rdpq_call_deferred(fn, arg);
        return;
    }
    // While a frame records, libdragon's deferred calls assert and calling fn
    // now could free what the queued frames still read: a call past the list
    // is dropped, so what it would have freed stays allocated (a leak, never
    // a write) and is counted
    if (pending_calls >= PENDING_CALLS) {
        after_rdp_dropped++;
        assertf(0, "engine_call_after_rdp: more than %d calls while one frame records "
                "(ENGINE_AFTER_RDP_PER_FRAME): free in update code", PENDING_CALLS);
        return;
    }
    pending_call[pending_calls].fn = fn;
    pending_call[pending_calls].arg = arg;
    pending_calls++;
}

uint32_t engine_after_rdp_dropped(void) { return after_rdp_dropped; }

// A queue the RSP is done with: the lowest-numbered finished one, else a new
// one, else wait for the oldest in flight (the RSP is frames behind).
// Queues are created in index order, so an empty slot comes after every
// existing queue. Not while recording.
static int fq_acquire(void) {
    int oldest = -1;
    for (int i = 0; i < FRAME_QUEUES; i++) {
        if (!fq_queue[i]) {
            fq_queue[i] = rspq_queue_create();
            return i;
        }
        if (!fq_ran[i] || rspq_syncpoint_check(fq_done[i])) {
            rspq_queue_clear(fq_queue[i]);
            return i;
        }
        if (oldest < 0 || fq_ran[i] < fq_ran[oldest]) oldest = i;
    }
    rspq_syncpoint_wait(fq_done[oldest]);
    rspq_queue_clear(fq_queue[oldest]);
    return oldest;
}

void engine_frame_queue_release(void) {
    if (engine_frame_recording_flag) return;
    rspq_wait();                // also runs every deferred call (engine_call_after_rdp)
    for (int i = 0; i < FRAME_QUEUES; i++) {
        if (fq_queue[i]) rspq_queue_destroy(fq_queue[i]);
        fq_queue[i] = NULL;
        fq_ran[i] = 0;
    }
}

uint32_t engine_frame_serial(void) { return engine_frames_submitted + (engine_frame_recording_flag ? 1 : 0); }
bool engine_frame_recording(void) { return engine_frame_recording_flag; }

// A queue reused for a later frame had finished the one before, so only the
// queues whose last run is at or before `serial` need their syncpoint
bool engine_frames_ran(uint32_t serial) {
    if (engine_frame_recording_flag && engine_frames_submitted + 1 <= serial) return false;
    for (int i = 0; i < FRAME_QUEUES; i++)
        if (fq_queue[i] && fq_ran[i] && fq_ran[i] <= serial && !rspq_syncpoint_check(fq_done[i]))
            return false;
    return true;
}

static void frame_record_begin(void) {
    if (!frame_queue_on) return;
    fq_cur = fq_acquire();
    rspq_queue_switch(fq_queue[fq_cur]);
    engine_frame_recording_flag = true;
}

static void frame_record_end(void) {
    if (engine_frame_recording_flag) {
        rspq_queue_switch(NULL);
        engine_frame_recording_flag = false;
        rsp_span_frame_start();         // the RSP span's marks around the frame (rsp_span.h)
        rspq_queue_run(fq_queue[fq_cur]);
        fq_done[fq_cur] = rspq_syncpoint_new();
        fq_ran[fq_cur] = ++engine_frames_submitted;
        rsp_span_frame_end(fq_done[fq_cur], engine_frames_submitted);
        fq_cur = -1;
        for (int c = 0; c < pending_calls; c++)
            rdpq_call_deferred(pending_call[c].fn, pending_call[c].arg);
        pending_calls = 0;
    }
    __rspq_deferred_poll();
}

// Presented frames: at every vblank, check whether the VI scans out another
// framebuffer from now on; if so, the previous one was on screen for
// vblanks_shown vblanks (frametime.h). Runs after the display module's own
// vblank handler, which picks the framebuffer with vi_show(); libdragon
// writes the VI registers only after every handler has run, so the origin is
// read with vi_read(), the value about to take effect (the hardware register
// still holds the old one: until S9 each flip was seen a vblank late). The
// current VI half-line is when the flip happens: past the start of the
// active picture, the flip tears the frame (D18: the RDP validator holds
// interrupts off while it validates, and the vblank interrupt runs late).
static volatile uint32_t vblank_count;
static volatile uint32_t shown_origin;   // framebuffer on screen (physical address)
static uint32_t vi_origin_last;
static int      vblanks_shown;

// Input lag: the vblank of the controller read each framebuffer's frame used
// (input_timing), matched when that framebuffer reaches the screen
static volatile uint32_t lag_fb[ENGINE_FB_COUNT];       // physical address, 0 = unused slot
static volatile uint32_t lag_vblank[ENGINE_FB_COUNT];
static volatile bool     lag_pending[ENGINE_FB_COUNT];

static void lag_frame_begin(const surface_t *fb, uint32_t sample_vblank) {
    uint32_t phys = PhysicalAddr(fb->buffer);
    disable_interrupts();
    int slot = -1;
    for (int i = 0; i < ENGINE_FB_COUNT && slot < 0; i++) if (lag_fb[i] == phys) slot = i;
    for (int i = 0; i < ENGINE_FB_COUNT && slot < 0; i++) if (lag_fb[i] == 0) slot = i;
    if (slot >= 0) {
        lag_fb[slot] = phys;
        lag_vblank[slot] = sample_vblank;
        lag_pending[slot] = true;
    }
    enable_interrupts();
}

static void on_vblank(void *arg) {
    (void)arg;
    uint32_t vb = ++vblank_count;
    uint32_t origin = vi_read(VI_ORIGIN);
    vblanks_shown++;
    if (origin != vi_origin_last) {
        int line = vi_get_scanline(NULL);
        int active_start = (int)((*VI_V_VIDEO >> 16) & 0x3FF);
        if (vi_origin_last) frametime_record_present(vblanks_shown, line > active_start ? line : 0);
        vi_origin_last = origin;
        vblanks_shown = 0;
        shown_origin = origin;
        for (int i = 0; i < ENGINE_FB_COUNT; i++) {
            if (lag_pending[i] && lag_fb[i] == origin) {
                frametime_record_lag((int)(vb - lag_vblank[i]));
                lag_pending[i] = false;
            }
        }
    }
    // Before libdragon's joypad handler queues this vblank's read: note
    // where it will sit, sample the previous one (taps between frames)
    input_on_vblank(vb);
}

// The configuration engine_init_ex() ran with (engine_setup.h)
static EngineConfig engine_cfg = { ENGINE_CONFIG_DEFAULT_FIELDS };

const EngineConfig *engine_config(void) { return &engine_cfg; }

void engine_init(void) {
    engine_init_ex(&ENGINE_CONFIG_DEFAULT);
}

// One line per field engine_config_check() corrected
static void config_log_fixed(unsigned fixed, const EngineConfig *asked) {
    if (fixed & ENGINE_CONFIG_FIXED_FILTER)
        ENGINE_LOG("engine_init_ex: vi_filter %d is not a DisplayFilter: Bilinear\n", (int)asked->vi_filter);
    if (fixed & ENGINE_CONFIG_FIXED_GAMMA)
        ENGINE_LOG("engine_init_ex: gamma %d is not a DisplayGamma: Off\n", (int)asked->gamma);
    if (fixed & ENGINE_CONFIG_FIXED_FONTS)
        ENGINE_LOG("engine_init_ex: fonts 0x%02x names no font beyond ENGINE_FONTS_ALL: 0x%02x\n",
                   (unsigned)asked->fonts, (unsigned)engine_cfg.fonts);
    if (fixed & ENGINE_CONFIG_FIXED_BANK)
        ENGINE_LOG("engine_init_ex: sound_bank %s with sound_count %d: no bank registered\n",
                   asked->sound_bank ? "set" : "NULL", asked->sound_count);
    if (fixed & ENGINE_CONFIG_FIXED_FPS)
        ENGINE_LOG("engine_init_ex: fps_limit %d: no cap\n", asked->fps_limit);
    (void)asked;   // only the logs read it, and they are compiled out of release builds
}

void engine_init_ex(const EngineConfig *config) {
    const unsigned fixed = engine_config_check(config, &engine_cfg);
    if (heap_pad_bytes) {
        void *pad = malloc(heap_pad_bytes);
        // GCC deletes a malloc() whose result is never used (it did, S1): the
        // empty asm uses it, without a variable that would move others
        __asm__ volatile("" :: "r"(pad));
    }
    // Debug output: ISViewer (emulators) and USB (SummerCart64)
    debug_init_isviewer();
    debug_init_usblog();
    remote_init();      // debug ROMs on an SC64: restart from the PC (debug/remote.h)
    if (engine_cfg.title) debugf("%s\n", engine_cfg.title);
    if (fixed) config_log_fixed(fixed, config);

    // By default Bilinear, no gamma (DISPLAY_*_DEFAULT): GAMMA_NONE, FILTERS_RESAMPLE
    display_tracker_init(&display_opts, engine_cfg.vi_filter, engine_cfg.gamma);
    display_init(screen_res, DEPTH_16_BPP, ENGINE_FB_COUNT,
                 (gamma_t)display_gamma_bits(engine_cfg.gamma),
                 (filter_options_t)display_filter_preset(engine_cfg.vi_filter));
    debugf("DISPLAY_HDR,event,filter,gamma,frames,vi_ctrl,vi_ctrl_hw,vi_x_scale,expected_ctrl,ctrl_ok\n");
    display_log("boot");
    // The display's rate is known from here: the frame budget and the
    // presented-frame statistics follow it (50 Hz on PAL)
    frame_budget_update();
    frametime_set_refresh_hz(refresh_hz());
    if (engine_cfg.fps_limit) engine_set_fps_limit(engine_cfg.fps_limit);   // logs a cap it refuses

    // Memory stats: RDRAM size, heap, stack high-water mark (paints the stack now)
    memstats_init(ENGINE_FB_COUNT, ENGINE_SCREEN_W, ENGINE_SCREEN_H);

    // RDP command queue. The RDP validator (rdpq_debug_start) is toggled from
    // the Debug tab in debug builds; it is off at boot because its CPU cost
    // can push frames past the budget (defect D18).
    rdpq_init();

    dfs_init(DFS_DEFAULT_LOCATION);   // before anything loads from rom:/

    // Vblank handlers run in install order: the display's (display_init),
    // the engine's, then the joypad's (joypad_init, in input_init)
    vi_install_vblank_handler(on_vblank, NULL);
    input_init();
    text_init(engine_cfg.fonts);
    // Without audio the sound module stays down: snd_update() returns at
    // once, and every play, music and volume call is a silent no-op
    if (engine_cfg.sound_bank) snd_set_bank(engine_cfg.sound_bank, engine_cfg.sound_count);
    if (engine_cfg.audio) snd_init();
    else debugf("Audio: off (EngineConfig.audio): no mixer, every snd_* call is silent\n");
    atmosphere_init();

    zbuf = display_get_zbuf();
#if ENGINE_HOLD_RELEASE
    // The hold-release block (engine_clear_z): recorded once, kept for the run
    if (!hold_release_block) {
        rspq_block_begin();
        rdpq_sync_pipe();
        rdpq_sync_tile();
        rdpq_sync_load();
        hold_release_block = rspq_block_end();
    }
#endif
    // Last: its SP handler's list entry is the boot's last allocation, so the
    // boot's heap blocks lie where they did without it (rsp_span.h)
    rsp_span_init();
}

#ifndef NDEBUG
// D32: the first seconds after boot ran slow on the A3D. For the first
// BOOT_LOG_SECONDS, print one BOOT row per second with that second's
// averages (debug builds; needs the profiler on, as it is at boot).
#define BOOT_LOG_SECONDS 20
static void boot_log(uint32_t now) {
    static uint32_t sec_start;
    static int      sec = -1, frames;
    static uint64_t acc[6];      // frame, wait_display, update, draw, audio, rdp busy (us)
    if (sec >= BOOT_LOG_SECONDS) return;
    if (sec < 0) {
        sec_start = now;
        sec = 0;
        debugf("BOOT_HDR,sec,frames,frame_ms,wait_ms,update_ms,draw_ms,audio_ms,rdp_ms\n");
    }
    const ProfilerFrame *pf = profiler_get();
    const RdpCounters *rdp = profiler_rdp_get();
    acc[0] += pf->last_us[PROF_FRAME];
    acc[1] += pf->last_us[PROF_WAIT_DISPLAY];
    acc[2] += pf->last_us[PROF_UPDATE];
    acc[3] += pf->last_us[PROF_DRAW];
    acc[4] += pf->last_us[PROF_AUDIO];
    acc[5] += rdp->available ? (uint64_t)(rdp->busy_ms * 1000.0f) : 0;
    frames++;
    if (TICKS_DISTANCE(sec_start, now) >= (int32_t)TICKS_PER_SECOND) {
        float n = (float)frames * 1000.0f;
        debugf("BOOT,%d,%d,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f\n", sec, frames,
               acc[0] / n, acc[1] / n, acc[2] / n, acc[3] / n, acc[4] / n, acc[5] / n);
        memset(acc, 0, sizeof(acc));
        frames = 0;
        sec++;
        sec_start = now;
    }
}
#endif

// Fill the audio buffers if this is the point of the frame the sound module
// is set to poll at (SndPollPoint; the audio benchmark compares them)
static inline void audio_poll(SndPollPoint point, float dt) {
    if (snd_get_poll_point() != point) return;
    PROF_BEGIN(PROF_AUDIO);
    profiler_rsp_probe();                 // debug: what the RSP and RDP are doing as the mix starts
    uint64_t wait0 = profiler_rspq_ticks();
    snd_update(dt);
    if (g_prof_on) profiler_record(PROF_AUDIO_WAIT, (uint32_t)(profiler_rspq_ticks() - wait0));
    PROF_END(PROF_AUDIO);
}

// Low-latency pacing: do not render ahead. Wait until the frame submitted
// last is on screen, so the next one starts right after a vblank and shows
// at the following one (while it fits the budget).
static void pace_wait(uint32_t last_fb) {
    if (pacing != ENGINE_PACING_LOW_LATENCY || !last_fb) return;
    uint32_t t0 = TICKS_READ();
    while (shown_origin != last_fb &&
           TICKS_DISTANCE(t0, TICKS_READ()) < (int32_t)TICKS_FROM_MS(PACE_TIMEOUT_MS)) { }
    profiler_record(PROF_PACE, TICKS_DISTANCE(t0, TICKS_READ()));
}

void engine_run(const EngineApp *app) {
    debugf("SMozN64 Dev Engine [%s build, %s %s]\n", ENGINE_BUILD_NAME, __DATE__, __TIME__);

    // Variable timestep: logic runs once per rendered frame. The loop's own
    // wall time (frame_ticks) feeds the profiler and the frame-time window;
    // the logic's dt comes from the display (engine.h).
    uint32_t last_ticks = TICKS_READ();
    uint32_t frame_index = 0;
    uint32_t last_fb = 0;            // physical address of the frame submitted last
    profiler_init();

    while (1) {
        remote_poll();
        uint32_t now = TICKS_READ();
        uint32_t frame_ticks = (uint32_t)TICKS_DISTANCE(last_ticks, now);
        float dt = display_get_delta_time();
        last_ticks = now;

        // Publish last frame's counters and timings, start this frame
        if (frame_index > 0) {
            profiler_frame_end(frame_ticks);
            const ProfilerFrame *pf = profiler_get();
            uint32_t f_us = pf->last_us[PROF_FRAME];
            uint32_t idle = pf->last_us[PROF_WAIT_DISPLAY] + pf->last_us[PROF_PACE] +
                            pf->last_us[PROF_WAIT_INPUT];
            frametime_record(f_us, f_us > idle ? f_us - idle : 0);
#ifndef NDEBUG
            boot_log(now);
#endif
        }
        memstats_update();
        profiler_frame_begin();
        profiler_set_enabled(debug_profiler_enabled());
        stats_frame_begin();
        frame_index++;

        if (dt > ENGINE_MAX_DT) dt = ENGINE_MAX_DT;
        if (dt <= 0.0f) dt = 1.0f / 60.0f;

        pace_wait(last_fb);

        audio_poll(SND_POLL_BEFORE_DISPLAY, dt);

        // A display option the last frame changed goes to libdragon here
        if (display_tracker_busy(&display_opts)) display_update();

        // Time blocked waiting for a free framebuffer is always measured
        uint32_t t_wait = TICKS_READ();
        surface_t *fb = display_get();
        profiler_record(PROF_WAIT_DISPLAY, TICKS_DISTANCE(t_wait, TICKS_READ()));
        engine_current_fb = fb;
        audio_poll(SND_POLL_AFTER_DISPLAY, dt);

        // Input as of the vblank display_get() woke on (input.h), then the
        // game: everything the frame shows reacts to it
        input_poll(dt, profiler_cpu_ms(), engine_frame_budget_ms());
        lag_frame_begin(fb, input_timing()->vblank);

        PROF_BEGIN(PROF_UPDATE);
        scene_manager_update(app->scenes, dt);
        PROF_END(PROF_UPDATE);

        // Debug tooling (Debug tab, testbed, CSV dumps), then the game's logic
        debug_menu_update();
        testbed_update();
        if (debug_consume_dump_request()) {
            stats_dump_csv(frame_index);
            profiler_dump_csv();
            profiler_rsp_dump_csv(frame_index);
            frametime_dump_csv(frame_index, engine_frame_budget_ms());
            memstats_dump_csv(frame_index);
        }
        if (app->on_frame) app->on_frame(dt);
        if (debug_consume_reset_peaks_request()) {
            profiler_reset_peaks();
            frametime_reset();
            memstats_reset_baseline();
            input_reset_timing();
        }
        input_end_frame(dt);             // rumble changes go out while the SI is idle

        // Render
        rdp_debug_frame_begin();   // one-frame RDP capture, if requested
        rdpq_attach(fb, zbuf);
        frame_record_begin();
        PROF_BEGIN(PROF_DRAW);
        scene_manager_draw(app->scenes);
        PROF_END(PROF_DRAW);

        // Debug overlay page (hidden while the menu is open)
        if (!app->menu || !app->menu->is_open) {
            overlay_draw(engine_frame_budget_ms());
        }
        const char *tb = testbed_status();
        if (tb) {
            TextBoxConfig tbc = { .x = 12, .y = 30, .font_id = FONT_DEBUG_MONO,
                                  .color = RGBA32(0xFF, 0x80, 0x40, 0xFF) };
            text_draw(&tbc, tb);
        }
        frame_record_end();
        rdpq_detach_show();
        last_fb = PhysicalAddr(fb->buffer);
        rdp_debug_frame_end();
        audio_poll(SND_POLL_AFTER_PRESENT, dt);
        // No frame limiter here: display_set_fps_limit makes display_get()
        // wait (counted in wait_display).
    }
}

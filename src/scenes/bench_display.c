// Bench = Display (ROADMAP_v2 Phase 3 S11a): every combination of the VI's
// output filter and gamma (engine.h, docs/DISPLAY.md) over one fixed load,
// each long enough to judge its stability (bench_kind.h).
// param = (filter*10 + gamma)*100 + part.
//
// A step has the benchmark scene's fixed length (BENCH_WARMUP_FRAMES +
// BENCH_MEASURE_FRAMES, 5 s at 60 FPS), so a mode runs as DISPLAY_PARTS
// consecutive steps ("parts"): set in its first part and kept, so the VI
// shows it for DISPLAY_MODE_SECONDS (at 60 FPS) without a break, and every
// part has the scene's rows. A run holds BENCH_MAX_STEPS (48) steps: at 60 s
// (12 parts) it takes four modes and the
// kind's next run the next four, so a ROM built with
// BENCH_KIND="DISPLAY DISPLAY DISPLAY" runs all twelve. A run that ends early
// (Start) is repeated by the next one. A validator build (BENCH_VALIDATOR=1)
// gives every mode one part and runs all twelve at once: it checks the RDP
// commands, and the validator's tearing (D18) makes it no stability test.
//
// The load: 16 pillars on the floor under Clear Day's sky gradient, the
// camera lowered so the horizon shows (Bench = Sky's view): edges, flat
// colours, a gradient and the HUD's text for the filters to act on.
//
// One BENCH_DISPLAY row per part: the mode, the VI registers read back,
// every flip of the part (warm-up included; a run's first 10 frames, its
// scene load, excepted) with the late and torn ones, the measured frames'
// FPS, CPU and RDP time and wait for a framebuffer, and the mode's totals.
// The kind leaves the display options (the defaults the scene forced), the
// sky and the camera as it found them.

#include <libdragon.h>
#include <stdio.h>
#include "bench_kind.h"
#include "../engine/engine.h"
#include "../engine/util.h"
#include "../render/atmosphere.h"
#include "../debug/frametime.h"
#include "../debug/profiler.h"

// How long each mode runs. Shorter for a quick look in ares: 5 (one part),
// or build with BENCH_VALIDATOR=1, which sets 5
#ifndef DISPLAY_MODE_SECONDS
#if defined(ENGINE_BOOT_VALIDATOR) && ENGINE_BOOT_VALIDATOR
#define DISPLAY_MODE_SECONDS  5
#else
#define DISPLAY_MODE_SECONDS  60
#endif
#endif

// Seconds of the benchmark's 60 FPS: a part is one step of the scene
#define DISPLAY_STEP_FRAMES  (BENCH_WARMUP_FRAMES + BENCH_MEASURE_FRAMES)
#define DISPLAY_PARTS        ((DISPLAY_MODE_SECONDS * 60 + DISPLAY_STEP_FRAMES - 1) / DISPLAY_STEP_FRAMES)
#define DISPLAY_MODES        (DISPLAY_FILTER_COUNT * DISPLAY_GAMMA_COUNT)
#define DISPLAY_RUN_MODES    (BENCH_MAX_STEPS / DISPLAY_PARTS < DISPLAY_MODES ? \
                              BENCH_MAX_STEPS / DISPLAY_PARTS : DISPLAY_MODES)
_Static_assert(DISPLAY_PARTS >= 1 && DISPLAY_PARTS < 100,
               "DISPLAY_MODE_SECONDS: at least one part, and the part is param's last two digits");
_Static_assert(DISPLAY_RUN_MODES >= 1 && DISPLAY_RUN_MODES * DISPLAY_PARTS <= BENCH_MAX_STEPS,
               "DISPLAY_MODE_SECONDS: a run holds at least one whole mode");

#define DISPLAY_PILLARS     16
#define DISPLAY_ELEVATION   0.14f     // Bench = Sky's: the horizon ~29 px above the centre

// A run's first frames are its scene load (textures, meshes: a flip shown
// late), not the VI's doing: its first mode is set and its flips counted from
// this frame of its first step on (or after the D32 settle)
#define DISPLAY_LEAD_FRAMES 10
_Static_assert(DISPLAY_LEAD_FRAMES < BENCH_WARMUP_FRAMES, "the lead-in is part of the warm-up");

// Run order: the four filters at each gamma, the boot default first, so the
// first run alone compares the filters
static const DisplayFilter filter_order[] = {
    DISPLAY_FILTER_BILINEAR, DISPLAY_FILTER_OFF, DISPLAY_FILTER_AA, DISPLAY_FILTER_AA_DEDITHER,
};
_Static_assert(ARRAY_LEN(filter_order) == DISPLAY_FILTER_COUNT, "every filter in the run order");

static int  next_mode;              // the kind's next run starts here (0..DISPLAY_MODES-1)
static int  run_first, run_count;   // this run's modes
static int  cur_mode = -1;          // mode of the step set up last
static int  step_param = -1;
static char step_desc[64];
static bool hdr_printed;
static bool counting;               // the run's lead-in is over: its mode is set, its flips counted
static DisplayFilter step_filter;   // the step's mode
static DisplayGamma  step_gamma;

// What the kind changes, saved at its first step and put back in its teardown
static bool          entered;
static Scene        *disp_scene;
static DisplayFilter saved_filter;
static DisplayGamma  saved_gamma;
static float         saved_elevation;
static bool          saved_sky_on;
static SkyConfig     saved_sky;

// The part: its warm-up's flips (read before the scene restarts the
// frame-time window for the measured frames) and the measured frames' wait
// for a framebuffer
static int      warm_presents, warm_late, warm_torn;
static uint64_t wait_us;
static int      wait_frames;
// The mode over its parts so far
static int      mode_presents, mode_late, mode_torn;
static uint64_t mode_t0;            // ticks at its first update, 0 before

static DisplayFilter mode_filter(int m) { return filter_order[m % DISPLAY_FILTER_COUNT]; }
static DisplayGamma  mode_gamma(int m) { return (DisplayGamma)(m / DISPLAY_FILTER_COUNT); }

static int mode_param(int m, int part) {
    return ((int)mode_filter(m) * 10 + (int)mode_gamma(m)) * 100 + part;
}

static void disp_build_steps(void) {
    run_first = next_mode;
    run_count = DISPLAY_MODES - run_first < DISPLAY_RUN_MODES ? DISPLAY_MODES - run_first : DISPLAY_RUN_MODES;
    for (int m = run_first; m < run_first + run_count; m++)
        for (int p = 0; p < DISPLAY_PARTS; p++) bench_add_step(BENCH_DISPLAY, mode_param(m, p));
    hdr_printed = false;
    counting = false;
}

static void disp_setup_step(Scene *scene, int param) {
    if (!hdr_printed) {
        debugf("BENCH_DISPLAY_RUN,first_mode=%d,modes=%d,of=%d,parts=%d,mode_s=%d\n",
               run_first, run_count, DISPLAY_MODES, DISPLAY_PARTS, DISPLAY_MODE_SECONDS);
        debugf("BENCH_DISPLAY_HDR,kind,step,param,mode,filter,gamma,part,parts,mode_s,vi_ctrl,vi_ctrl_hw,"
               "vi_x_scale,ctrl_ok,x_scale_ok,switch_frames,presents,late,torn,fps,cpu_avg_ms,cpu_max_ms,"
               "rdp_busy_ms,wait_display_ms,mode_presents,mode_late,mode_torn\n");
        hdr_printed = true;
    }
    if (!entered) {
        disp_scene = scene;
        saved_filter = engine_vi_filter();
        saved_gamma = engine_gamma();
        saved_elevation = scene->camera.elevation;
        saved_sky_on = atmosphere_get_sky_enabled();
        saved_sky = *atmosphere_get_sky();
        entered = true;
    }
    int mode = -1;
    for (int m = run_first; m < run_first + run_count; m++)
        if (mode_param(m, 0) == param - param % 100) mode = m;
    DisplayFilter f = (DisplayFilter)(param / 1000);
    DisplayGamma g = (DisplayGamma)((param / 100) % 10);
    int part = param % 100;

    bench_layout_grid(DISPLAY_PILLARS);
    bench_set_floor(true);
    scene->camera.elevation = DISPLAY_ELEVATION;
    scene->camera.dirty = true;
    atmosphere_set_sky_config(&atmosphere_get_preset(ATMOSPHERE_CLEAR_DAY)->sky);
    atmosphere_set_sky_enabled(true);

    // Set in every part (the same mode again is no change), past the run's lead-in
    step_filter = f;
    step_gamma = g;
    if (counting) {
        engine_set_vi_filter(f);
        engine_set_gamma(g);
    }
    if (part == 0 || mode != cur_mode) {
        mode_presents = mode_late = mode_torn = 0;
        mode_t0 = 0;
    }
    cur_mode = mode;
    step_param = param;
    snprintf(step_desc, sizeof(step_desc), "%s, gamma %s, part %%d/%d",
             display_filter_words(f), display_gamma_words(g), DISPLAY_PARTS);

    // This part's flips start here (the previous part's were read in its
    // finish_step, just before)
    warm_presents = warm_late = warm_torn = 0;
    wait_us = 0;
    wait_frames = 0;
    frametime_reset();
}

static void disp_update(Scene *scene, int step_frame) {
    (void)scene;
    if (!counting) {
        // The run's lead-in (its first step, after the D32 settle if any):
        // the scene load's flips go uncounted, then the first mode starts
        if (step_frame < DISPLAY_LEAD_FRAMES) return;
        frametime_reset();
        engine_set_vi_filter(step_filter);
        engine_set_gamma(step_gamma);
        counting = true;
    }
    if (step_param % 100 == 0 && !mode_t0) mode_t0 = get_ticks();
    // Just before the scene restarts the window: the warm-up's flips. The
    // read costs this frame ~0.1 ms, counted in the first measured frame
    if (step_frame == BENCH_WARMUP_FRAMES) {
        FrameTimeStats ft;
        frametime_get(&ft, engine_frame_budget_ms());
        warm_presents = ft.presents;
        warm_late = ft.late;
        warm_torn = ft.torn;
    }
    // The previous frame's wait for a framebuffer (always measured), over the
    // measured frames like the scene's own sums
    if (step_frame > BENCH_WARMUP_FRAMES) {
        wait_us += profiler_get()->last_us[PROF_WAIT_DISPLAY];
        wait_frames++;
    }
}

static void disp_finish_step(int step, int param) {
    FrameTimeStats ft;
    frametime_get(&ft, engine_frame_budget_ms());
    int presents = warm_presents + ft.presents;
    int late = warm_late + ft.late;
    int torn = warm_torn + ft.torn;
    mode_presents += presents;
    mode_late += late;
    mode_torn += torn;

    DisplayFilter f = (DisplayFilter)(param / 1000);
    DisplayGamma g = (DisplayGamma)((param / 100) % 10);
    int part = param % 100;
    EngineDisplayStatus ds;
    engine_display_status(&ds);
    bool ctrl_ok = ds.settled && ds.filter == f && ds.gamma == g &&
                   (ds.vi_ctrl & DISPLAY_CTRL_MASK) == display_ctrl_bits(f, g);
    bool xs_ok = (ds.vi_x_scale & 0xFFF) == display_x_scale(f);
    const RdpCounters *rdp = profiler_rdp_get();
    float mode_s = mode_t0 ? (float)(get_ticks() - mode_t0) / (float)TICKS_PER_SECOND : 0.0f;
    float wait_ms = wait_frames ? (float)wait_us / 1000.0f / (float)wait_frames : 0.0f;
    (void)step; (void)ctrl_ok; (void)xs_ok; (void)rdp; (void)mode_s; (void)wait_ms;   // debugf is compiled out in release
    debugf("BENCH_DISPLAY,%s,%d,%d,%d,%s,%s,%d,%d,%.1f,0x%05lx,0x%05lx,0x%03lx,%d,%d,%d,%d,%d,%d,"
           "%.1f,%.2f,%.2f,%.2f,%.2f,%d,%d,%d\n",
           benchmark_kind_name(BENCH_DISPLAY), step, param, cur_mode, display_filter_name(f),
           display_gamma_name(g), part, DISPLAY_PARTS, mode_s, (unsigned long)ds.vi_ctrl,
           (unsigned long)ds.vi_ctrl_hw, (unsigned long)(ds.vi_x_scale & 0xFFF), ctrl_ok, xs_ok,
           ds.applied_after, presents, late, torn, ft.fps, ft.cpu_avg_ms, ft.cpu_max_ms,
           rdp->available ? rdp->busy_ms : -1.0f, wait_ms, mode_presents, mode_late, mode_torn);

    // The run's last step done: the next run takes the next modes
    if (cur_mode == run_first + run_count - 1 && part == DISPLAY_PARTS - 1)
        next_mode = (run_first + run_count) % DISPLAY_MODES;
}

// The run leaves the kind: the display options the scene forced, the sky
// and the camera as they were
static void disp_teardown(void) {
    if (entered) {
        engine_set_vi_filter(saved_filter);
        engine_set_gamma(saved_gamma);
        atmosphere_set_sky_config(&saved_sky);
        atmosphere_set_sky_enabled(saved_sky_on);
        disp_scene->camera.elevation = saved_elevation;
        disp_scene->camera.dirty = true;
    }
    entered = false;
    hdr_printed = false;
    cur_mode = -1;
    step_param = -1;
}

// The HUD names the mode: the user judges it on the TV (docs/DISPLAY.md)
static const char *disp_describe(int param, int *value) {
    *value = param % 100 + 1;
    return param == step_param ? step_desc : "VI mode, part %d";
}

const BenchKindOps bench_display_ops = {
    .build_steps = disp_build_steps,
    .setup_step  = disp_setup_step,
    .update      = disp_update,
    .finish_step = disp_finish_step,
    .teardown    = disp_teardown,
    .describe    = disp_describe,
};

// The lighting example's rows in the debug log (debug builds; release builds
// compile this file to nothing). Every 10 s a COURT row: frame rate, CPU,
// the light mode, what sampling and drawing the figures cost, the heap.
// Built with make TOUR=1 (lighting-debug-tour.z64), the example then checks
// itself unattended:
//   - the movers stood at the three places (the lamp's pool, the roofed
//     corner, the open court), the camera close on each, the probes on and then off, held
//     HOLD_FRAMES with a picture of each (remote_screenshot on an SC64; ares
//     runs take theirs by time) and a LIGHTING_PLACE row with the figure's and
//     the orb's light; then the probes drawn over the whole courtyard (LIGHTING_SHOT,court_probes_shown)
//     and what the view holds of the heap (LIGHTING_VIEW: the frame queues grown by its commands);
//   - PROBE rows: 1, 8 and 32 walking figures, each lit three ways (the pass's
//     plain white, one constant light through model_light_set(), its own
//     probe sample), CPU and RSP time with the cost of the samples and of the
//     draw loop per figure;
//   - ten loads and frees of the probe set and three of the figure model, the
//     heap back where it was (LIGHTING_LOADS, heap_delta=0); a missing set
//     (LIGHTING_MISSING: empty, sampled to its fallback);
//   - two Reset Soaks (debug/testbed.h: SOAK rows, the second's delta 0),
//     300 frames with the RDP validator on (eight figures, probes on, then
//     drawn), 300 frames without it, and LIGHTING,END.

#include "court.h"
#include "debug/engine_debug.h"

#if ENGINE_DEBUG
#include <stdio.h>
#include <string.h>
#include "engine/engine.h"
#include "engine/rsp_span.h"
#include "debug/debug_menu.h"
#include "debug/frametime.h"
#include "debug/remote.h"
#include "debug/testbed.h"

#define ROW_PERIOD_S 10.0f          // between two COURT rows

static float elapsed, next_row = ROW_PERIOD_S;

static int heap_used(void) {
    heap_stats_t hs;
    sys_get_heap_stats(&hs);
    return hs.used;
}

static void row(const char *what) {
    FrameTimeStats ft;
    frametime_get(&ft, engine_frame_budget_ms());
    RspSpanStats rs;
    engine_rsp_span(&rs);
    debugf("COURT,%s,t=%.0f,fps=%.1f,late=%d,cpu_ms=%.2f,span_ms=%.2f,mode=%s,figures=%d,sample_us=%lu,draw_us=%lu,"
           "probes=%u,probe_bytes=%lu,heap=%d\n", what, (double)elapsed, (double)ft.fps, ft.late,
           (double)ft.cpu_avg_ms, rs.avg_us / 1000.0, court_mode_names[court.mode], court.figures,
           (unsigned long)court.sample_us, (unsigned long)court.draw_us, court_probes.probes,
           (unsigned long)court_probes.bytes, heap_used());
}

#if ENGINE_TOUR
#define HOLD_FRAMES    270          // a place held 4.5 s; its picture at two thirds, the light settled
#define SETTLE_FRAMES  60           // a measuring step before it measures
#define MEASURE_FRAMES 180          // ... and measured (within FRAMETIME_WINDOW)
#define STEP_FRAMES    300          // the validator's run and the settle after it
#define FREE_FRAMES    30           // for the deferred frees to run (engine_call_after_rdp)
#define LOADS          10
#define MODEL_LOADS    3
#define MISSING_PATH   "rom:/probes/missing.lpb"

static const int counts[] = {1, 8, 32};
static const LightMode modes[] = {LIGHT_MODE_PASS, LIGHT_MODE_PLAIN, LIGHT_MODE_PROBES};
#define COUNTS ((int)(sizeof(counts) / sizeof(counts[0])))
#define MODES  ((int)(sizeof(modes) / sizeof(modes[0])))

enum { STEP_WAIT, STEP_PLACES, STEP_PROBES_SHOWN, STEP_MEASURE, STEP_LOADS, STEP_FREED, STEP_SOAK, STEP_SOAK2,
       STEP_VALIDATOR, STEP_SETTLE, STEP_DONE };
#define VIEW_SETTLE    60           // the overview without the probe view, before it is shown
static int step, step_frames, sub, heap0, heap_view, loads_ok;
static double sample_sum, draw_sum;

static void shot(const char *label) {
    debugf("LIGHTING_SHOT,%s,t=%.1f\n", label, (double)elapsed);
    remote_screenshot(label);       // the picture, to the PC (an SC64 only)
}

static void place_row(const char *label) {
    char fig[72], orb[72];
    light_probe_describe(&court_figure_light, fig, sizeof(fig));
    light_probe_describe(&court_orb_light, orb, sizeof(orb));
    debugf("LIGHTING_PLACE,%s,figure=%s,orb=%s\n", label, fig, orb);
}

// The places: sub counts 2 per place (probes on, then off)
static bool places_frame(void) {
    const int place = sub / 2;
    const bool on = (sub % 2) == 0;
    if (step_frames == 1) {
        court_scene_place(place);
        court_scene_frame(place);
        court.mode = on ? LIGHT_MODE_PROBES : LIGHT_MODE_PLAIN;
    }
    if (step_frames == HOLD_FRAMES * 2 / 3) {
        char label[40];
        snprintf(label, sizeof(label), "court_%s_%s", court_place_names[place], on ? "probes" : "plain");
        shot(label);
        place_row(label);
    }
    if (step_frames < HOLD_FRAMES) return false;
    step_frames = 0;
    return ++sub >= 2 * PLACE_COUNT;
}

// The measurement: sub counts COUNTS * MODES steps
static bool measure_frame(void) {
    const int n = counts[sub / MODES];
    const LightMode mode = modes[sub % MODES];
    if (step_frames == 1) {
        court.walking = true;
        court.figures = n;
        court.mode = mode;
    }
    if (step_frames == SETTLE_FRAMES) {
        frametime_reset();
        sample_sum = draw_sum = 0.0;
    }
    if (step_frames > SETTLE_FRAMES) {
        sample_sum += court.sample_us;
        draw_sum += court.draw_us;
    }
    if (step_frames < SETTLE_FRAMES + MEASURE_FRAMES) return false;
    FrameTimeStats ft;
    frametime_get(&ft, engine_frame_budget_ms());
    RspSpanStats rs;
    engine_rsp_span(&rs);
    const double frames = MEASURE_FRAMES - 1;
    debugf("PROBE,%d,mode=%s,cpu_ms=%.2f,span_ms=%.2f,span_max_ms=%.2f,sample_us=%.1f,draw_us=%.1f,"
           "sample_per_figure_us=%.2f,draw_per_figure_us=%.2f,fps=%.1f,late=%d\n", n, court_mode_names[mode],
           (double)ft.cpu_avg_ms, rs.avg_us / 1000.0, rs.max_us / 1000.0, sample_sum / frames, draw_sum / frames,
           sample_sum / frames / n, draw_sum / frames / n, (double)ft.fps, ft.late);
    step_frames = 0;
    return ++sub >= COUNTS * MODES;
}

static void tour_frame(void) {
    step_frames++;
    switch (step) {
    case STEP_WAIT:                     // after the first row: the picture of the scene walking
        if (elapsed < ROW_PERIOD_S) return;
        shot("court_walk");
        debugf("LIGHTING,probes=%u,kind=%u,bytes=%lu,count=%ux%ux%u\n", court_probes.probes, court_probes.kind,
               (unsigned long)court_probes.bytes, court_probes.count[0], court_probes.count[1], court_probes.count[2]);
        sub = 0;
        break;
    case STEP_PLACES:
        if (!places_frame()) return;
        court.mode = LIGHT_MODE_PROBES;
        court_scene_frame(-1);           // the whole courtyard again, the movers at the open court
        break;
    case STEP_PROBES_SHOWN:             // the probes over the whole courtyard
        // The view's memory: each frame queue keeps its largest frame until a
        // scene switch (docs/ENGINE.md), so the heap after the view has run is
        // its commands' size in every queue it grew; measured against the same
        // view without it, a second earlier
        if (step_frames == VIEW_SETTLE) {
            heap_view = heap_used();
            court.show_probes = true;
        }
        if (step_frames == VIEW_SETTLE + HOLD_FRAMES * 2 / 3) shot("court_probes_shown");
        if (step_frames < VIEW_SETTLE + HOLD_FRAMES) return;
        court.show_probes = false;
        debugf("LIGHTING_VIEW,probes=%u,heap_before=%d,heap_after=%d,bytes=%d,per_probe=%.1f\n",
               court_probes.probes, heap_view, heap_used(), heap_used() - heap_view,
               court_probes.probes ? (double)(heap_used() - heap_view) / court_probes.probes : 0.0);
        sub = 0;
        break;
    case STEP_MEASURE:
        if (!measure_frame()) return;
        court.figures = 1;
        court.mode = LIGHT_MODE_PROBES;
        heap0 = heap_used();
        break;
    case STEP_LOADS: {                  // update code: outside the recording
        for (int i = 0; i < LOADS; i++) {
            LightProbeSet s;
            light_probe_set_empty(&s);
            loads_ok += light_probe_load(&s, COURT_PROBES_PATH) == LIGHT_PROBE_OK && s.probes == court_probes.probes;
            light_probe_free(&s);
        }
        for (int i = 0; i < MODEL_LOADS; i++) {
            Model m = MODEL_EMPTY;
            loads_ok += model_load(&m, COURT_FIGURE_PATH);
            model_free(&m);
        }
        LightProbeSet missing;
        light_probe_set_empty(&missing);
        const LightProbeStatus st = light_probe_load(&missing, MISSING_PATH);
        LightProbeSample s;
        light_probe_sample(&missing, &(vec3_t){0.0f, 50.0f, 0.0f}, &s);
        const LightProbeSample fb = {LIGHT_PROBE_FALLBACK_FIELDS};
        debugf("LIGHTING_MISSING,path=%s,status=%s,empty=%d,fallback=%d\n", MISSING_PATH, light_probe_status_name(st),
               missing.kind == LIGHT_PROBE_EMPTY && missing.data == NULL, memcmp(&s, &fb, sizeof(s)) == 0);
        break;
    }
    case STEP_FREED:                    // what the frees handed to the RDP-deferred calls is back
        if (step_frames < FREE_FRAMES) return;
        debugf("LIGHTING_LOADS,loads=%d,ok=%d,set_bytes=%lu,heap_before=%d,heap_after=%d,heap_delta=%d\n",
               LOADS + MODEL_LOADS, loads_ok, (unsigned long)court_probes.bytes, heap0, heap_used(), heap_used() - heap0);
        testbed_request_reset_soak();
        break;
    case STEP_SOAK:                     // testbed.c logs SOAK,...,delta=; the second soak's delta holds
        if (step_frames < 2 || testbed_busy()) return;
        testbed_request_reset_soak();
        break;
    case STEP_SOAK2:
        if (step_frames < 2 || testbed_busy()) return;
        court.figures = 8;
        court.walking = true;
        court.mode = LIGHT_MODE_PROBES;
        debug_menu_set_item(DBG_ITEM_RDP_CHECK, 1);      // started at the next frame boundary
        debugf("LIGHTING_VALIDATOR,figures=8\n");
        break;
    case STEP_VALIDATOR:                // half as the scene is, half with the probes drawn
        if (step_frames == STEP_FRAMES / 2) {
            court.show_probes = true;
            debugf("LIGHTING_VALIDATOR,probes_shown\n");
        }
        if (step_frames < STEP_FRAMES) return;
        court.show_probes = false;
        debug_menu_set_item(DBG_ITEM_RDP_CHECK, 0);
        row("validator");
        break;
    case STEP_SETTLE:                   // the frame statistics without the validator's tearing (D18)
        if (step_frames < STEP_FRAMES) return;
        row("end");
        debugf("LIGHTING,END\n");
        break;
    default:
        return;
    }
    step++;
    step_frames = 0;
}
#endif

void court_check_frame(float dt) {
    elapsed += dt;
    if (elapsed >= next_row) {
        next_row += ROW_PERIOD_S;
        row("row");
    }
#if ENGINE_TOUR
    tour_frame();
#endif
}

#else
void court_check_frame(float dt) { (void)dt; }
#endif

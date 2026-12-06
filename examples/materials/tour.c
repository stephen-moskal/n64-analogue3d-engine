// The materials example's unattended tour (debug builds with make TOUR=1:
// materials-debug-tour.z64; release builds and other debug builds compile
// this file to nothing). The developer's telemetry for materials
// (docs/MATERIALS.md, "Measuring"), in order:
//   - the check of materials that follow each other in one draw, with the
//     RDP validator on: a part list (a 2-cycle material before and after a
//     mipmapped one, a fogless one before the fog's return) and an instance
//     table's batch draw of every layer, each unfogged and fogged
//     (MATERIALS_PAIRS rows, a picture each); a mode the RSP refuses stops
//     the tour here with libdragon's crash screen (TINY3D_FINDINGS R9);
//   - a picture of each class (remote_screenshot(): an SC64 sends it to the PC;
//     a MATERIALS_SHOT row with the time, for an emulator's window pictures),
//     then four of them in the scene's fog;
//   - the RDP validator over every class, unfogged and fogged, in the gallery
//     and as full-screen layers (MATERIALS_VALIDATOR rows say which began; the
//     validator's findings are libdragon's lines in the log);
//   - for each class a measurement: MEASURE_LAYERS full-screen layers of it
//     (a picture of them, layer_<name>, in the warm-up of each unfogged step),
//     MEASURE_FRAMES frames after the warm-up, a MATERIAL row with the three
//     clocks (CPU, RSP span, RDP busy: average and 99th percentile; -1 where
//     a clock is not measured, the RDP in ares) and the RDP time per layer
//     against the empty frame ("none"); then five classes again in the fog;
//   - a Reset Soak (ten scene resets: the SOAK row's delta is the heap's
//     difference), then MATERIALS,END.

#include "materials.h"
#include "debug/engine_debug.h"

#if ENGINE_DEBUG && ENGINE_TOUR
#include "engine/engine.h"
#include "engine/util.h"
#include "engine/rsp_span.h"
#include "debug/debug_menu.h"
#include "debug/frametime.h"
#include "debug/profiler.h"
#include "debug/remote.h"
#include "debug/testbed.h"

#define SETTLE_MS        4000       // after boot: the first frames of a run are slower (D32)
#define PAIR_FRAMES      30         // each check of adjacent materials, its picture at PAIR_SHOT_AT
#define PAIR_SHOT_AT     20
#define PAIR_LAYERS      3
#define SHOT_FRAMES      90         // each picture's stop, the picture taken at SHOT_AT
#define SHOT_AT          60
#define VALIDATE_FRAMES  30         // the whole gallery in view, unfogged and fogged, with the validator on
#define VALIDATE_LAYER   8          // each measuring layer, unfogged and fogged
#define WARMUP_FRAMES    30         // a picture of the layers at LAYER_SHOT_AT stalls a frame or two
#define LAYER_SHOT_AT    5          // the layers on screen (the frame queue shows a frame two later)
#define MEASURE_FRAMES   240
#define MEASURE_LAYERS   4
#define P99_TOP          (MEASURE_FRAMES / 100 + 1)

// The classes pictured in the fog: the blend drawn without it, the blend that
// keeps it, and two that mix it with a second texture or blender cycle
static const int FOG_SHOTS[] = {CLS_BLEND_ALPHA, CLS_BLEND_COLOR, CLS_DETAIL, CLS_TRANSLUCENT};

// The measurements: a layer's name (layers.glb: L_<name>), how many, fogged
typedef struct { const char *name; int layers; bool fog; } Measure;
// The checks of adjacent materials (gallery_set_layers()'s "pairs", "batch")
static const Measure PAIRS[] = {
    {"pairs", PAIR_LAYERS, false}, {"pairs", PAIR_LAYERS, true}, {"batch", PAIR_LAYERS, false},
    {"batch", PAIR_LAYERS, true},
};
static const Measure MEASURES[] = {
    {"none", 0, false}, {"opaque", MEASURE_LAYERS, false}, {"vcol", MEASURE_LAYERS, false},
    {"cutout", MEASURE_LAYERS, false}, {"decal", MEASURE_LAYERS, false}, {"translucent", MEASURE_LAYERS, false},
    {"additive", MEASURE_LAYERS, false}, {"detail", MEASURE_LAYERS, false}, {"blend_alpha", MEASURE_LAYERS, false},
    {"blend_color", MEASURE_LAYERS, false}, {"mipmap", MEASURE_LAYERS, false}, {"mipmap_off", MEASURE_LAYERS, false},
    {"envmap", MEASURE_LAYERS, false}, {"cel", MEASURE_LAYERS, false}, {"scroll", MEASURE_LAYERS, false},
    {"tint", MEASURE_LAYERS, false}, {"outline_off", MEASURE_LAYERS, false}, {"outline", MEASURE_LAYERS, false},
    {"none", 0, true}, {"opaque", MEASURE_LAYERS, true}, {"detail", MEASURE_LAYERS, true},
    {"blend_alpha", MEASURE_LAYERS, true}, {"translucent", MEASURE_LAYERS, true}, {"mipmap", MEASURE_LAYERS, true},
};

enum { T_SETTLE, T_PAIRS, T_SHOTS, T_FOG_SHOTS, T_VALIDATE, T_MEASURE, T_SOAK, T_SOAK_WAIT, T_DONE };
static int   phase, phase_frames, item, shots, measured;
static float none_rdp_ms[2] = {-1.0f, -1.0f};       // the empty frame's RDP time, unfogged and fogged
static uint16_t cpu_us[MEASURE_FRAMES], rdp_us[MEASURE_FRAMES];
static int   frames;
static RspSpanWindow span_window;

static void shot_named(const char *prefix, const char *name) {
    char label[40];
    snprintf(label, sizeof(label), "%s%s", prefix, name);
    remote_screenshot(label);           // the picture on screen, to the PC (an SC64 only)
    debugf("MATERIALS_SHOT,%s,t=%.1f\n", label, get_ticks_ms() / 1000.0);
    shots++;
}

static void shot(const char *prefix, int cls) {
    shot_named(prefix, cls == GALLERY_OVERVIEW ? "gallery" : material_classes[cls].id);
}

// The average and the 99th percentile as frametime.c takes it (the value at
// index n / 100 in descending order), of n samples in µs
static void stats(const uint16_t *v, int n, float *avg_ms, float *p99_ms) {
    uint32_t top[P99_TOP] = {0};
    uint64_t sum = 0;
    const int k = n / 100;
    for (int i = 0; i < n; i++) {
        uint32_t x = v[i];
        sum += x;
        for (int j = 0; j <= k && j < P99_TOP; j++) {
            if (x > top[j]) {
                const uint32_t moved = top[j];
                top[j] = x;
                x = moved;
            }
        }
    }
    *avg_ms = n ? (float)sum / (float)n / 1000.0f : 0.0f;
    *p99_ms = n ? top[k < P99_TOP ? k : P99_TOP - 1] / 1000.0f : 0.0f;
}

// One frame of a measurement, in the frame callback: the profiler's figures
// are the frame before's (what the measured scene cost)
static void sample(void) {
    const ProfilerFrame *pf = profiler_get();
    const uint32_t idle = pf->last_us[PROF_WAIT_DISPLAY] + pf->last_us[PROF_PACE] + pf->last_us[PROF_WAIT_INPUT];
    const uint32_t f = pf->last_us[PROF_FRAME], cpu = f > idle ? f - idle : 0;
    const RdpCounters *rc = profiler_rdp_get();
    const float rdp = rc->available ? rc->last_busy_ms * 1000.0f : 0.0f;
    cpu_us[frames] = (uint16_t)(cpu > 0xFFFF ? 0xFFFF : cpu);
    rdp_us[frames] = (uint16_t)(rdp > 65535.0f ? 65535.0f : rdp);
    frames++;
}

static void report(const Measure *m) {
    float cpu_avg, cpu_p99, rdp_avg, rdp_p99;
    stats(cpu_us, frames, &cpu_avg, &cpu_p99);
    stats(rdp_us, frames, &rdp_avg, &rdp_p99);
    RspSpanSummary span;
    rsp_span_window_get(&span_window, &span);
    rsp_span_window_attach(NULL);
    FrameTimeStats ft;
    frametime_get(&ft, engine_frame_budget_ms());
    ModelStats ms;
    model_stats(&ms);
    // The RDP's busy counter stays 0 in an emulator: unmeasured, -1
    const bool rdp_known = rdp_p99 > 0.0f;
    if (m->layers == 0 && rdp_known) none_rdp_ms[m->fog] = rdp_avg;
    const float per_layer = rdp_known && m->layers > 0 && none_rdp_ms[m->fog] >= 0.0f
                          ? (rdp_avg - none_rdp_ms[m->fog]) / (float)m->layers : -1.0f;
    debugf("MATERIAL,%s,%d,%d,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.1f,%d,%lu,%lu\n", m->name, m->layers, m->fog,
           (double)cpu_avg, (double)cpu_p99, span.n ? span.avg_us / 1000.0 : -1.0,
           span.n ? span.p99_us / 1000.0 : -1.0, rdp_known ? (double)rdp_avg : -1.0,
           rdp_known ? (double)rdp_p99 : -1.0, (double)per_layer, (double)ft.fps, ft.late,
           (unsigned long)(m->layers ? ms.triangles_last : 0), (unsigned long)(m->layers ? ms.vertices_last : 0));
    measured++;
}

static int heap_used(void) {
    heap_stats_t hs;
    sys_get_heap_stats(&hs);
    return hs.used;
}

// Moves to the next phase (the caller has done the phase's last frame)
static void next_phase(void) {
    phase++;
    phase_frames = 0;
    item = 0;
}

void materials_tour_frame(float dt) {
    (void)dt;
    phase_frames++;
    switch (phase) {
    case T_SETTLE:
        if (get_ticks_ms() < SETTLE_MS) return;
        debugf("MATERIALS,start,classes=%d,measures=%d,heap=%d\n", CLS_COUNT, (int)ARRAY_LEN(MEASURES), heap_used());
        debug_menu_set_item(DBG_ITEM_RDP_CHECK, 1);         // on at the next frame boundary
        debugf("MATERIALS_VALIDATOR,on\n");
        next_phase();
        return;
    case T_PAIRS: {
        const Measure *m = &PAIRS[item];
        if (phase_frames == 1) {
            gallery_set_fog(m->fog);
            gallery_set_layers(m->name, m->layers);
        }
        if (phase_frames == PAIR_SHOT_AT) {
            ModelStats ms;
            model_stats(&ms);
            debugf("MATERIALS_PAIRS,%s,fog=%d,layers=%d,draws=%lu,tris=%lu\n", m->name, m->fog,
                   gallery_layers_drawn(), (unsigned long)ms.draws_last, (unsigned long)ms.triangles_last);
            shot_named(m->fog ? "fog_" : "", m->name);
        }
        if (phase_frames < PAIR_FRAMES) return;
        phase_frames = 0;
        if (++item < (int)ARRAY_LEN(PAIRS)) return;
        gallery_set_layers(NULL, 0);
        gallery_set_fog(false);
        debug_menu_set_item(DBG_ITEM_RDP_CHECK, 0);
        debugf("MATERIALS_VALIDATOR,off\n");
        gallery_set_stop(GALLERY_OVERVIEW);
        next_phase();
        return;
    }
    case T_SHOTS:                       // the overview, then each class
    case T_FOG_SHOTS: {
        const int count = phase == T_SHOTS ? CLS_COUNT + 1 : (int)ARRAY_LEN(FOG_SHOTS);
        const int cls = phase == T_SHOTS ? item - 1 : FOG_SHOTS[item];     // T_SHOTS: item 0 is the overview
        if (phase_frames == 1) {
            if (phase == T_FOG_SHOTS && item == 0) gallery_set_fog(true);
            gallery_set_stop(cls);
        }
        if (phase_frames == SHOT_AT) shot(phase == T_FOG_SHOTS ? "fog_" : "", cls);
        if (phase_frames < SHOT_FRAMES) return;
        phase_frames = 0;
        if (++item < count) return;
        gallery_set_fog(false);
        if (phase == T_FOG_SHOTS) {
            debug_menu_set_item(DBG_ITEM_RDP_CHECK, 1);     // on at the next frame boundary
            debugf("MATERIALS_VALIDATOR,on\n");
        }
        next_phase();
        return;
    }
    case T_VALIDATE: {
        // The whole gallery in view (every class's triangles reach the RDP),
        // unfogged then fogged; then every measuring layer, unfogged then fogged
        const int gallery_items = 2, layer_items = 2 * (int)ARRAY_LEN(MEASURES);
        if (phase_frames == 1) {
            const bool fog = item < gallery_items ? item == 1 : (item - gallery_items) >= layer_items / 2;
            gallery_set_fog(fog);
            if (item < gallery_items) {
                gallery_set_stop(GALLERY_OVERVIEW);
                debugf("MATERIALS_VALIDATOR,gallery,fog=%d\n", fog);
            } else {
                const Measure *m = &MEASURES[(item - gallery_items) % (int)ARRAY_LEN(MEASURES)];
                gallery_set_layers(m->name, m->layers ? m->layers : 1);
                if ((item - gallery_items) % (int)ARRAY_LEN(MEASURES) == 0) debugf("MATERIALS_VALIDATOR,layers,fog=%d\n", fog);
            }
        }
        if (phase_frames < (item < gallery_items ? VALIDATE_FRAMES : VALIDATE_LAYER)) return;
        phase_frames = 0;
        if (++item < gallery_items + layer_items) return;
        debug_menu_set_item(DBG_ITEM_RDP_CHECK, 0);
        gallery_set_fog(false);
        debugf("MATERIALS_VALIDATOR,off\n");
        debugf("MATERIAL_HDR,class,layers,fog,cpu_avg_ms,cpu_p99_ms,span_avg_ms,span_p99_ms,rdp_avg_ms,rdp_p99_ms,"
               "rdp_per_layer_ms,fps,late,tris,verts\n");
        next_phase();
        return;
    }
    case T_MEASURE: {
        const Measure *m = &MEASURES[item];
        if (phase_frames == 1) {
            gallery_set_fog(m->fog);
            gallery_set_layers(m->name, m->layers);
            frames = 0;
        }
        // What a screen of the class looks like (unfogged steps): before the measured frames
        if (phase_frames == LAYER_SHOT_AT && m->layers && !m->fog) shot_named("layer_", m->name);
        if (phase_frames == WARMUP_FRAMES) {
            frames = 0;
            frametime_reset();
            rsp_span_window_attach(&span_window);
        }
        if (phase_frames > WARMUP_FRAMES && frames < MEASURE_FRAMES) sample();
        if (frames < MEASURE_FRAMES) return;
        report(m);
        phase_frames = 0;
        if (++item < (int)ARRAY_LEN(MEASURES)) return;
        gallery_set_layers(NULL, 0);
        gallery_set_fog(false);
        next_phase();
        return;
    }
    case T_SOAK:
        testbed_request_reset_soak();   // testbed.c logs the SOAK row
        next_phase();
        return;
    case T_SOAK_WAIT:
        if (phase_frames < 2 || testbed_busy()) return;
        debugf("MATERIALS,END,shots=%d,measured=%d,heap=%d\n", shots, measured, heap_used());
        next_phase();
        return;
    default:
        return;
    }
}

#else
void materials_tour_frame(float dt) { (void)dt; }
#endif

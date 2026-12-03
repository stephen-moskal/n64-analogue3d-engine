// Bench = TMEM (ROADMAP_v2 Phase 3 S6): the TMEM owner (render/tmem.h) over
// 16 textured boxes, drawn by the benchmark scene's object loop
// (bench_kind.h). param = variant*1000 + distinct textures (1, 2, 4, 8),
// variant = format*2 + ordered: 0 RGBA16, 1 RGBA16 drawn grouped by texture,
// 2 CI4, 3 CI4 grouped.
//
// Box i is the scene's single-texture box of slot i % textures, at grid
// place i, in every variant: the formats differ only in the sprites slots
// 0-7 hold (the shipped CI4 ones, or their RGBA16 twins, debug-only ROM data:
// rom:/tex16/, TEX_TWINS in the Makefile), the orders only in the instance
// table's order (bench_order_by_texture). One BENCH_TMEM row per step: loads,
// their RDRAM bytes, the owner's hits and misses per frame, the object
// loop's and the frame's CPU time.
//
// The scene draws its status line every frame, text that loads its glyphs
// over TMEM, so every frame starts with nothing resident: what a step
// measures is the residency within a frame (docs/TEXTURES.md).

#include <libdragon.h>
#include <stdio.h>
#include <sys/stat.h>
#include "bench_kind.h"
#include "../render/texture.h"
#include "../debug/stats.h"
#include "../debug/profiler.h"
#include "../debug/frametime.h"
#include "../engine/engine.h"

enum { TMEMV_RGBA16, TMEMV_RGBA16_ORDERED, TMEMV_CI4, TMEMV_CI4_ORDERED, TMEMV_COUNT };
static const char *const tmem_desc[TMEMV_COUNT] = {
    "%d textures RGBA16", "%d textures RGBA16, grouped", "%d textures CI4", "%d textures CI4, grouped",
};

// Slots 0-7 in the order the scene loads them (texture.c's cube faces, then
// the marker and the tree)
static const char *const tex_names[BENCH_TEX_BOXES] = {
    "face_front", "face_back", "face_top", "face_bottom", "face_right", "face_left", "marker", "tree",
};

static int      slots_rgba16 = -1;      // what slots 0-7 hold: 0 shipped, 1 RGBA16 twins, -1 as the scene loaded them
static bool     hdr_printed;
static uint32_t acc_frames, acc_uploads, acc_bytes, acc_hits, acc_misses;

static bool twins_packed(void) {
    struct stat st;
    return stat("rom:/tex16/face_front.sprite", &st) == 0;
}

// Slots 0-7 from the shipped sprites or their twins. Frames still queued may
// load texels from the sprites being replaced: wait for the RDP first (setup
// and teardown run in the update, never while a frame records)
static void load_slots(bool rgba16) {
    if (slots_rgba16 == (int)rgba16 || (slots_rgba16 < 0 && !rgba16)) return;
    rspq_wait();
    for (int i = 0; i < BENCH_TEX_BOXES; i++) {
        char path[48];
        snprintf(path, sizeof(path), rgba16 ? "rom:/tex16/%s.sprite" : "rom:/%s.sprite", tex_names[i]);
        bool ok = texture_load_slot(i, path);
        assertf(ok, "Bench = TMEM: %s", path);
        (void)ok;
    }
    slots_rgba16 = rgba16;
}

static void tmem_build_steps(void) {
    hdr_printed = false;
    slots_rgba16 = -1;
    bool twins = twins_packed();
    if (!twins) debugf("BENCH_TMEM,note,no RGBA16 twins packed (release ROM): CI4 steps only\n");
    // Interleaved so drift hits every variant alike
    static const int n[] = {1, 2, 4, 8};
    for (unsigned i = 0; i < sizeof(n) / sizeof(n[0]); i++)
        for (int v = 0; v < TMEMV_COUNT; v++)
            if (twins || v >= TMEMV_CI4) bench_add_step(BENCH_TMEM, v * 1000 + n[i]);
}

static void tmem_setup_step(Scene *scene, int param) {
    (void)scene;
    if (!hdr_printed) {
        debugf("BENCH_TMEM_HDR,kind,step,param,textures,format,ordered,frames,uploads,upload_bytes,hits,"
               "misses,objects_us,cpu_avg_ms\n");
        hdr_printed = true;
    }
    int v = param / 1000, k = param % 1000;
    load_slots(v < TMEMV_CI4);
    int n = bench_layout_grid(16);
    for (int i = 0; i < n; i++) bench_set_instance(i, bench_tex_box(i % k), BENCH_BOX_SCALE);
    if (v == TMEMV_RGBA16_ORDERED || v == TMEMV_CI4_ORDERED) bench_order_by_texture();
    acc_frames = acc_uploads = acc_bytes = acc_hits = acc_misses = 0;
}

// The measured frames' counters (stats_get(): the frame before, a measured one)
static void tmem_update(Scene *scene, int step_frame) {
    (void)scene;
    if (step_frame <= BENCH_WARMUP_FRAMES) return;
    const EngineStats *s = stats_get();
    acc_frames++;
    acc_uploads += s->tex_uploads;
    acc_bytes += s->tex_upload_bytes;
    acc_hits += s->tex_hits;
    acc_misses += s->tex_misses;
}

static void tmem_finish_step(int step, int param) {
    int v = param / 1000;
    float n = acc_frames ? (float)acc_frames : 1.0f;
    FrameTimeStats ft;
    frametime_get(&ft, engine_frame_budget_ms());
    float objects_us = g_prof_on ? profiler_get()->avg_us[PROF_OBJECTS] : -1.0f;
    (void)step; (void)n; (void)ft; (void)objects_us; (void)v;   // debugf is compiled out in release
    debugf("BENCH_TMEM,%s,%d,%d,%d,%s,%d,%lu,%.2f,%.0f,%.2f,%.2f,%.0f,%.2f\n",
           benchmark_kind_name(BENCH_TMEM), step, param, param % 1000, v < TMEMV_CI4 ? "rgba16" : "ci4",
           v == TMEMV_RGBA16_ORDERED || v == TMEMV_CI4_ORDERED, (unsigned long)acc_frames,
           acc_uploads / n, acc_bytes / n, acc_hits / n, acc_misses / n, objects_us, ft.cpu_avg_ms);
}

// The run leaves the kind: the shipped sprites back in slots 0-7
static void tmem_teardown(void) {
    load_slots(false);
    slots_rgba16 = -1;
}

static const char *tmem_describe(int param, int *value) {
    *value = param % 1000;
    int v = param / 1000;
    return v < TMEMV_COUNT ? tmem_desc[v] : "%d textures";
}

const BenchKindOps bench_tmem_ops = {
    .build_steps = tmem_build_steps,
    .setup_step  = tmem_setup_step,
    .update      = tmem_update,
    .finish_step = tmem_finish_step,
    .teardown    = tmem_teardown,
    .describe    = tmem_describe,
};

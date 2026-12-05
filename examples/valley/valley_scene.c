// The shrine valley as blocks (docs/SHOWCASE2.md, stage E1): one Tiny3D model
// of the whole valley (assets/models/valley.glb, built into
// rom:/models/valley.t3dm), drawn uncut from each of the tour's ten views, and
// a VALLEY row per view with the frame's three clocks. It answers what a view
// costs before anything is textured. The model is loaded by hand, as
// examples/t3d does, until stage T4's model API exists.
//
// Options (compile-time, game.mk or the make line): VALLEY_AA 1 draws with
// RDP anti-aliasing, VALLEY_DITHER 1 with colour dithering, VALLEY_UNLIT 1
// without the pass's light (the vertex colours as authored).

#include <libdragon.h>
#include <t3d/t3d.h>
#include <t3d/t3dmodel.h>               // a game's files may include Tiny3D (docs/RENDER_PATHS.md)
#include "valley.h"
#include "engine/engine.h"
#include "engine/rsp_span.h"
#include "model/model.h"
#include "render/atmosphere.h"
#include "render/postfx_grade.h"
#include "ui/text.h"
#include "debug/engine_debug.h"
#include "debug/frametime.h"
#include "debug/profiler.h"
#include "debug/remote.h"

#ifndef VALLEY_AA
#define VALLEY_AA 0
#endif
#ifndef VALLEY_DITHER
#define VALLEY_DITHER 0
#endif
// The model: the art pass (valley_art, its light baked into vertex colours,
// drawn unlit) or, with VALLEY_BLOCKS 1, the blocks of the first measurement
// (valley, lit by the pass)
#ifndef VALLEY_BLOCKS
#define VALLEY_BLOCKS 0
#endif
#ifndef VALLEY_UNLIT
#define VALLEY_UNLIT (!VALLEY_BLOCKS)
#endif
#define MODEL_PATH   (VALLEY_BLOCKS ? "rom:/models/valley.t3dm" : "rom:/models/valley_art.t3dm")
#define UNIT         64.0f              // engine units per Blender unit (MODEL_SCALE)
#define SETTLE_S     15.0f              // the console runs slower for its first seconds (D32)
#define VIEW_SETTLE  60                 // frames a view is shown before it is measured
#define VIEW_MEASURE 240                // frames measured

// The tour's views in Blender's coordinates (x right, y up the valley, z up):
// where the camera stands and what it looks at
typedef struct { const char *name; float pos[3], at[3]; } View;
static const View views[] = {
    {"mouth",        { 0.0f, -7.0f,  2.4f}, { 0.0f, 34.0f,  5.0f}},
    {"gate",         { 0.0f,  5.5f,  1.8f}, { 0.0f, 30.0f,  3.5f}},
    {"lanterns",     { 1.2f, 14.5f,  1.3f}, {-2.9f, 18.0f,  1.2f}},
    {"stairs",       { 0.0f, 25.0f,  1.6f}, { 0.0f, 34.0f,  4.5f}},
    {"terrace_back", { 0.0f, 52.0f,  5.0f}, { 0.0f,  8.0f,  1.5f}},
    {"pines",        {-6.0f, 40.0f,  5.0f}, {-26.0f, 50.0f, 8.0f}},
    {"shrine_ahead", { 0.0f, 61.0f,  7.8f}, { 0.0f, 73.0f,  8.5f}},
    {"relic",        { 2.5f, 67.5f,  8.0f}, { 0.0f, 73.0f,  8.0f}},
    {"overlook",     { 9.0f, 92.0f, 15.0f}, {-1.0f, 34.0f,  1.0f}},
    {"ridges",       { 0.0f, 78.0f,  9.0f}, { 0.0f, 124.0f, 16.0f}},
};
#define VIEW_COUNT ((int)(sizeof(views) / sizeof(views[0])))

static T3DModel  *valley;
static T3DMat4FP *identity;             // the model's matrix never changes
static int        view, view_frames;
static float      elapsed;
static bool       measuring, done;

// Blender (x, y, z) to the engine's (x, z, -y), in engine units
static vec3_t to_engine(const float p[3]) {
    return (vec3_t){p[0] * UNIT, p[2] * UNIT, -p[1] * UNIT};
}

static void show_view(Scene *scene, int i) {
    camera_set_fixed(&scene->camera, to_engine(views[i].pos), to_engine(views[i].at));
    view = i;
    view_frames = 0;
    measuring = false;
}

static void valley_init(Scene *scene) {
    // Dusk: the engine's sky gradient and sun; no grade pass (1.6 ms of RDP)
    scene_apply_atmosphere(scene, &atmosphere_presets[ATMOSPHERE_DUSK]);
    grade_set(GRADE_OFF);
    scene->camera.near_plane = 32.0f;
    scene->camera.far_plane  = 9000.0f; // the far ridge is 8,000 units from the mouth
    scene->camera.dirty = true;

    if (model_start()) {
        identity = malloc_uncached(sizeof(T3DMat4FP));
        if (identity) {
            t3d_mat4fp_identity(identity);
            // The file, then its commands recorded once (its textures, if it
            // had any, load here and not in the first frame that draws it)
            valley = t3d_model_load(MODEL_PATH);
            rspq_block_begin();
            t3d_model_draw(valley);
            valley->userBlock = rspq_block_end();
        }
    }
    heap_stats_t hs;
    sys_get_heap_stats(&hs);
    debugf("VALLEY_META,model=%s,aa=%d,dither=%d,unlit=%d,hold_release=%d,heap=%d\n",
           VALLEY_BLOCKS ? "blocks" : "art", VALLEY_AA, VALLEY_DITHER, VALLEY_UNLIT,
           engine_hold_release_enabled(), hs.used);
    debugf("VALLEY_HDR,view,name,fps,late,cpu_ms,cpu_max_ms,span_ms,span_max_ms,rdp_ms\n");
    elapsed = 0.0f;
    done = false;
    show_view(scene, 0);
}

static void valley_update(Scene *scene, float dt) {
    elapsed += dt;
    if (done) {                         // afterwards: each view for four seconds, for the eye
        if (++view_frames >= 240) show_view(scene, (view + 1) % VIEW_COUNT);
        return;
    }
    if (elapsed < SETTLE_S) return;
    view_frames++;
    if (!measuring) {
        if (view_frames < VIEW_SETTLE) return;
        frametime_reset();
        measuring = true;
        view_frames = 0;
        return;
    }
    if (view_frames < VIEW_MEASURE) return;

    FrameTimeStats ft;
    frametime_get(&ft, engine_frame_budget_ms());
    RspSpanStats span;
    engine_rsp_span(&span);
    const RdpCounters *rdp = profiler_rdp_get();
    debugf("VALLEY,%d,%s,%.1f,%d,%.2f,%.2f,%.2f,%.2f,%.2f\n", view, views[view].name,
           (double)ft.fps, ft.late, (double)ft.cpu_avg_ms, (double)ft.cpu_max_ms,
           (double)span.avg_us / 1000.0, (double)span.max_us / 1000.0, (double)rdp->busy_ms);
    remote_screenshot(views[view].name);
    if (view + 1 < VIEW_COUNT) {
        show_view(scene, view + 1);
    } else {
        debugf("VALLEY,END,%d\n", VIEW_COUNT);
        done = true;
        show_view(scene, 0);
    }
}

static void valley_draw(Scene *scene) {
    (void)scene;
    if (!valley) return;
    if (model_pass_begin(scene_view_camera(), VALLEY_UNLIT ? NULL : scene_view_light())) {
#if VALLEY_AA
        rdpq_mode_antialias(AA_STANDARD);
#endif
#if VALLEY_DITHER
        rdpq_mode_dithering(DITHER_SQUARE_SQUARE);
#endif
        t3d_matrix_push(identity);
        rspq_block_run(valley->userBlock);
        t3d_matrix_pop(1);
        model_pass_end();
    }
}

static void valley_post_draw(Scene *scene) {
    (void)scene;
    TextBoxConfig line = { .x = 16, .y = 22, .font_id = FONT_UI_MONO, .color = RGBA32(0xFF, 0xFF, 0xFF, 0xFF) };
    text_draw(&line, views[view].name);
}

static void free_model(void *model)   { t3d_model_free(model); }
static void free_matrix(void *matrix) { free_uncached(matrix); }

static void valley_cleanup(Scene *scene) {
    (void)scene;
    if (valley) engine_call_after_rdp(free_model, valley);
    if (identity) engine_call_after_rdp(free_matrix, identity);
    valley = NULL;
    identity = NULL;
    model_release();
}

static Scene valley_scene = {
    .name         = "Valley grey-box",
    .bg_color     = {0x30, 0x28, 0x48, 0xFF},
    .on_init      = valley_init,
    .on_update    = valley_update,
    .on_draw      = valley_draw,
    .on_post_draw = valley_post_draw,
    .on_cleanup   = valley_cleanup,
};

Scene *valley_scene_get(void) { return &valley_scene; }

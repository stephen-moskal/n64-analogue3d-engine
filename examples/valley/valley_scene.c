// The shrine valley (docs/SHOWCASE2.md, stage E1): one Tiny3D model of the
// valley (assets/models/valley_art.glb, built into rom:/models/valley_art.t3dm),
// drawn from each of the tour's ten views, with a VALLEY row per view that
// holds the frame's three clocks. It answers what a view costs, before the
// engine has the API for any of this: the model is loaded by hand, as
// examples/t3d does, until stage T4, and the culling and the levels of detail
// below are a sketch of stage T5a.
//
// How it draws. The model's objects are the valley's regions ("terrain_1l",
// "pines_0r", ...; assets/blender/valley_art.py); pines and lanterns come a
// second time, plainer, as "<name>_lod1". At load each object's triangles are
// recorded into a block of their own and each material's setup into another.
// Per frame, on the CPU: an object outside the view is skipped, an object with
// a plainer twin is drawn as the one its distance asks for, and what is left
// is drawn material by material, so that a texture is loaded once.
//
// Options (compile-time, on the make line; game.mk): VALLEY_BLOCKS 1 draws
// the blocks of the first measurement (valley.glb, lit by the pass);
// VALLEY_CULL 0 and VALLEY_LOD 0 switch the culling and the levels off;
// VALLEY_AA 1 draws with RDP anti-aliasing, VALLEY_DITHER 1 with colour
// dithering; VALLEY_UNLIT 0/1 chooses the pass's light or the vertex colours
// as authored (the art's light is baked: unlit by default).

#include <math.h>
#include <string.h>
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
#ifndef VALLEY_BLOCKS
#define VALLEY_BLOCKS 0
#endif
#ifndef VALLEY_UNLIT
#define VALLEY_UNLIT (!VALLEY_BLOCKS)
#endif
#ifndef VALLEY_CULL
#define VALLEY_CULL 1
#endif
#ifndef VALLEY_LOD
#define VALLEY_LOD 1
#endif

#define MODEL_PATH   (VALLEY_BLOCKS ? "rom:/models/valley.t3dm" : "rom:/models/valley_art.t3dm")
#define UNIT         64.0f              // engine units per Blender unit (MODEL_SCALE)
#define SETTLE_S     15.0f              // the console runs slower for its first seconds (D32)
#define VIEW_SETTLE  60                 // frames a view is shown before it is measured
#define VIEW_MEASURE 240                // frames measured

// Where a plainer twin takes over, in Blender units from the camera
#define LOD_PINES    26.0f
#define LOD_LANTERNS 14.0f
#define LOD_SUFFIX   "_lod1"

#define MAX_OBJECTS   96
#define MAX_MATERIALS 16

// The tour's views in Blender's coordinates (x right, y up the valley, z up):
// where the camera stands and what it looks at
typedef struct { const char *name; float pos[3], at[3]; } View;
static const View views[] = {
    {"mouth",        { 0.0f, -7.0f,  2.4f}, { 0.0f, 34.0f,  5.0f}},
    {"gate",         { 0.0f,  5.5f,  1.8f}, { 0.0f, 30.0f,  3.5f}},
    {"lanterns",     { 1.2f, 14.5f,  1.3f}, {-2.9f, 18.0f,  1.2f}},
    {"stairs",       { 0.0f, 22.0f,  2.2f}, { 0.0f, 34.0f,  3.6f}},
    {"terrace_back", { 0.0f, 52.0f,  5.0f}, { 0.0f,  8.0f,  1.5f}},
    {"pines",        {-6.0f, 40.0f,  5.0f}, {-26.0f, 50.0f, 8.0f}},
    {"shrine_ahead", { 0.0f, 56.5f,  6.4f}, { 0.0f, 73.0f,  9.0f}},
    {"relic",        { 0.9f, 64.6f,  7.9f}, { 0.0f, 73.0f,  8.1f}},
    {"overlook",     { 9.0f, 92.0f, 15.0f}, {-1.0f, 34.0f,  1.0f}},
    {"ridges",       { 0.0f, 78.0f,  9.0f}, { 0.0f, 124.0f, 16.0f}},
};
#define VIEW_COUNT ((int)(sizeof(views) / sizeof(views[0])))

// An object of the model as the frame sees it
typedef struct {
    rspq_block_t *block;                // its triangles, without its material
    vec3_t        centre;               // of its bounds, and of its twin's (the one distance both go by)
    float         radius;
    float         lod_distance;         // 0: no twin, always this one
    uint16_t      triangles;
    uint8_t       material;
    uint8_t       lod;                  // 1: the plainer twin
} Object;

// Everything a frame may still read when the scene ends: freed in one call
// after the RDP (engine_call_after_rdp takes 32 calls a frame, not 80)
typedef struct {
    T3DModel     *model;
    T3DMat4FP    *identity;             // the model's matrix never changes
    rspq_block_t *whole;                // the whole model in one block (the blocks; VALLEY_CULL 0 without twins)
    rspq_block_t *material[MAX_MATERIALS];
    Object        object[MAX_OBJECTS];
    int           objects, materials;
} Valley;

static Valley *valley;
static int     view, view_frames;
static float   elapsed;
static bool    measuring, done;
static int     drawn_objects, drawn_triangles;      // the last frame's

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

static bool ends_with(const char *s, const char *suffix) {
    size_t n = strlen(s), m = strlen(suffix);
    return n >= m && strcmp(s + n - m, suffix) == 0;
}

// The objects and materials of the loaded model, each recorded into its block
static void valley_record(Valley *v) {
    T3DMaterial *mats[MAX_MATERIALS];
    T3DObject   *objs[MAX_OBJECTS];
    T3DModelIter it = t3d_model_iter_create(v->model, T3D_CHUNK_TYPE_OBJECT);
    while (t3d_model_iter_next(&it) && v->objects < MAX_OBJECTS) {
        T3DObject *o = it.object;
        Object *ob = &v->object[v->objects];
        int m = 0;
        while (m < v->materials && mats[m] != o->material) m++;
        if (m == v->materials) {
            if (m == MAX_MATERIALS) continue;
            mats[v->materials++] = o->material;
        }
        ob->material  = (uint8_t)m;
        ob->triangles = o->triCount;
        ob->lod       = ends_with(o->name, LOD_SUFFIX);
        ob->centre    = (vec3_t){(o->aabbMin[0] + o->aabbMax[0]) * 0.5f, (o->aabbMin[1] + o->aabbMax[1]) * 0.5f,
                                 (o->aabbMin[2] + o->aabbMax[2]) * 0.5f};
        const float dx = (o->aabbMax[0] - o->aabbMin[0]) * 0.5f, dy = (o->aabbMax[1] - o->aabbMin[1]) * 0.5f,
                    dz = (o->aabbMax[2] - o->aabbMin[2]) * 0.5f;
        ob->radius = sqrtf(dx * dx + dy * dy + dz * dz);
        rspq_block_begin();
        t3d_model_draw_object(o, NULL);
        ob->block = rspq_block_end();
        objs[v->objects++] = o;
    }
    // Twins: "<name>" and "<name>_lod1" go by one centre (the fuller one's) and one distance
    for (int i = 0; i < v->objects; i++) {
        const char *name = objs[i]->name;
        size_t base = strlen(name) - (v->object[i].lod ? strlen(LOD_SUFFIX) : 0);
        for (int j = 0; j < v->objects; j++) {
            const char *other = objs[j]->name;
            if (v->object[j].lod == v->object[i].lod) continue;
            size_t obase = strlen(other) - (v->object[j].lod ? strlen(LOD_SUFFIX) : 0);
            if (obase != base || strncmp(name, other, base) != 0) continue;
            v->object[i].lod_distance = (strncmp(name, "pines", 5) == 0 ? LOD_PINES : LOD_LANTERNS) * UNIT;
            if (v->object[i].lod) v->object[i].centre = v->object[j].centre;
            break;
        }
    }
    // A material's whole setup (its texture loads here, at load time)
    for (int m = 0; m < v->materials; m++) {
        T3DModelState state = t3d_model_state_create();
        rspq_block_begin();
        t3d_model_draw_material(mats[m], &state);
        v->material[m] = rspq_block_end();
    }
}

static void valley_init(Scene *scene) {
    // Dusk: the engine's sky gradient and sun; no grade pass (1.6 ms of RDP)
    scene_apply_atmosphere(scene, &atmosphere_presets[ATMOSPHERE_DUSK]);
    grade_set(GRADE_OFF);
    scene->camera.near_plane = 32.0f;
    scene->camera.far_plane  = 9000.0f; // the far ridge is 8,000 units from the mouth
    scene->camera.dirty = true;

    valley = NULL;
    if (model_start()) {
        Valley *v = calloc(1, sizeof(Valley));
        T3DMat4FP *identity = malloc_uncached(sizeof(T3DMat4FP));
        if (v && identity) {
            t3d_mat4fp_identity(identity);
            v->identity = identity;
            v->model = t3d_model_load(MODEL_PATH);
#if VALLEY_BLOCKS
            rspq_block_begin();
            t3d_model_draw(v->model);
            v->whole = rspq_block_end();
#else
            valley_record(v);
#endif
            valley = v;
        }
    }
    heap_stats_t hs;
    sys_get_heap_stats(&hs);
    debugf("VALLEY_META,model=%s,objects=%d,materials=%d,cull=%d,lod=%d,aa=%d,dither=%d,unlit=%d,hold_release=%d,heap=%d\n",
           VALLEY_BLOCKS ? "blocks" : "art", valley ? valley->objects : 0, valley ? valley->materials : 0,
           VALLEY_CULL, VALLEY_LOD, VALLEY_AA, VALLEY_DITHER, VALLEY_UNLIT, engine_hold_release_enabled(), hs.used);
    debugf("VALLEY_HDR,view,name,fps,late,cpu_ms,cpu_max_ms,span_ms,span_max_ms,rdp_ms,objects,triangles\n");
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
    debugf("VALLEY,%d,%s,%.1f,%d,%.2f,%.2f,%.2f,%.2f,%.2f,%d,%d\n", view, views[view].name,
           (double)ft.fps, ft.late, (double)ft.cpu_avg_ms, (double)ft.cpu_max_ms,
           (double)span.avg_us / 1000.0, (double)span.max_us / 1000.0, (double)rdp->busy_ms,
           drawn_objects, drawn_triangles);
    remote_screenshot(views[view].name);
    if (view + 1 < VIEW_COUNT) {
        show_view(scene, view + 1);
    } else {
        debugf("VALLEY,END,%d\n", VIEW_COUNT);
        done = true;
        show_view(scene, 0);
    }
}

// The objects this frame shows, material by material
static void valley_draw_objects(const Valley *v, const Camera *cam) {
    bool show[MAX_OBJECTS];
    int objects = 0, triangles = 0;
    for (int i = 0; i < v->objects; i++) {
        const Object *ob = &v->object[i];
        show[i] = false;
        bool far = false;
        if (ob->lod_distance > 0.0f && VALLEY_LOD) {
            const float dx = ob->centre.x - cam->position.x, dy = ob->centre.y - cam->position.y,
                        dz = ob->centre.z - cam->position.z;
            far = dx * dx + dy * dy + dz * dz > ob->lod_distance * ob->lod_distance;
        }
        if (far != (ob->lod != 0)) continue;                 // the other twin's turn
        if (VALLEY_CULL && !camera_sphere_visible(cam, &ob->centre, ob->radius)) continue;
        show[i] = true;
        objects++;
        triangles += ob->triangles;
    }
    for (int m = 0; m < v->materials; m++) {
        bool set = false;
        for (int i = 0; i < v->objects; i++) {
            if (!show[i] || v->object[i].material != m) continue;
            if (!set) { rspq_block_run(v->material[m]); set = true; }
            rspq_block_run(v->object[i].block);
        }
    }
    drawn_objects = objects;
    drawn_triangles = triangles;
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
        t3d_matrix_push(valley->identity);
        if (valley->whole) {
            rspq_block_run(valley->whole);
            drawn_objects = 1;
            drawn_triangles = 0;
        } else {
            valley_draw_objects(valley, scene_view_camera());
        }
        t3d_matrix_pop(1);
        model_pass_end();
    }
}

static void valley_post_draw(Scene *scene) {
    (void)scene;
    TextBoxConfig line = { .x = 16, .y = 22, .font_id = FONT_UI_MONO, .color = RGBA32(0xFF, 0xFF, 0xFF, 0xFF) };
    text_draw(&line, views[view].name);
}

// After the RDP: frames still queued replay the blocks and read the matrix
static void valley_free(void *ptr) {
    Valley *v = ptr;
    for (int i = 0; i < v->objects; i++) rspq_block_free(v->object[i].block);
    for (int m = 0; m < v->materials; m++) rspq_block_free(v->material[m]);
    if (v->whole) rspq_block_free(v->whole);
    t3d_model_free(v->model);
    free_uncached(v->identity);
    free(v);
}

static void valley_cleanup(Scene *scene) {
    (void)scene;
    if (valley) engine_call_after_rdp(valley_free, valley);
    valley = NULL;
    model_release();
}

static Scene valley_scene = {
    .name         = "Valley",
    .bg_color     = {0x30, 0x28, 0x48, 0xFF},
    .on_init      = valley_init,
    .on_update    = valley_update,
    .on_draw      = valley_draw,
    .on_post_draw = valley_post_draw,
    .on_cleanup   = valley_cleanup,
};

Scene *valley_scene_get(void) { return &valley_scene; }

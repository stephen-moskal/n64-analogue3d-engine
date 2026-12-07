// The example's rows in the debug log (debug builds; release builds compile
// this file to nothing). Every 10 s a T3D_EXAMPLE row: frame rate, frames
// shown late, the module's state, what the models submitted and the heap,
// which a console or ares run waits for. Built with make TOUR=1
// (t3d-debug-tour.z64), the example then checks itself unattended:
//   - a picture of the screen sent to the PC (an SC64 only: debug/remote.h);
//   - the model API (T4): ten loads and frees of the lantern, the heap back
//     to where it was (T3D_MODELS row, heap_delta=0); the pane's parts, boxes
//     and scrolls (T3D_PANE, T3D_PART, T3D_SCROLL rows); a missing file
//     (T3D_MISSING row: refused, logged by the module, drawn as nothing);
//     a scroll: a large copy of the pane, its stone scrolled, the effect
//     clock held at 0 s under a red background, then at 2 s under a green
//     one (two pictures, the T3D_SCROLL_CLOCK row);
//   - the bridges, each held for BRIDGE_FRAMES with a picture: the scene's
//     fog on (CPU pillar and Tiny3D lanterns at one depth fade alike), then a
//     point light between them (T3D_BRIDGE rows), then four white quads each
//     lit by a point light at its own distance (T3D_CALIB row: the greys
//     Tiny3D's falloff should give, to read off the picture);
//   - the instance tables, LOD chains and scenery (T5a): a chain loaded from
//     a file without coarser levels (one level, T3D_CHAIN row) and from a
//     missing one (none), a chain made by hand (the lantern, then the pane
//     from four times its size), a table of 48 instances of three kinds in a
//     grid, interleaved, half static and half turning, one more refused (full),
//     and a scenery of the pane (T3D_TABLE row); drawn ordered, then in table
//     order (T3D_TABLE_DRAW rows: drawn, culled, levels, batches), a picture;
//     then a table of more moving lanterns than the frame's ring holds
//     (MODEL_FRAME_MATRICES + 16): the ones past its free slots dropped, the
//     rest in one batch, the ring full, no refusal in the table's draw
//     (T3D_SHORT row, ok=1; the table's own log line once). The model draws
//     after it in those frames find the ring full and are refused (later=,
//     the module's refused count in the rows that follow);
//     all freed, the heap back to where it was (T3D_TABLE_FREE,heap_delta=0);
//   - shadows and colliders of models (T5b, example_world.c): the shadows'
//     view, blobs (a picture, a T3D_PROFILE row: where its CPU time goes),
//     the proxy in the model's units (T3D_PROXY,...,ok=1); what a shadow
//     costs (T3D_SHADOW_COST rows: per call of each kind, COST_N casters of
//     each a frame for COST_FRAMES frames, the caster's own arithmetic apart,
//     ok=1 when each drew its triangles); the shadow on the slope where it
//     must be (T3D_SHADOW_GROUND,...,ok=1: on the ramp's surface under the
//     caster, in its plane, and drawn); projected shadows (a picture); the
//     blended styles (SH1, the Shadow Style option): blended, once per pixel
//     and soft, each with blobs and with projections (a picture and a
//     T3D_PROFILE row each; their costs per call are T3D_SHADOW_COST rows
//     too, beside the hard ones, with what a switch of the pass costs); since
//     SH2 the faded style the same way, the cost rows of the clipped
//     projection and of faded shadows after the others, and the clip stop: a
//     lantern two and a half times the size whose shadow runs under a low
//     camera, drawn by the pinned call and then by the auto call (a picture
//     and a T3D_CLIP row each, ok=1; the auto_crossing cost row); the gate's view (a
//     picture) with the ball between its posts (T3D_GATE,...,ok=1: the hidden
//     parts not drawn, their colliders, the ball turned at the posts and never
//     past them, a query at a post that must meet it and one in the opening
//     that must not, T3D_QUERY rows with their costs); a moving model object's
//     collider (T3D_MOVER,...,ok=1: it follows the object);
//   - two Reset Soaks (debug/testbed.h: ten scene resets each, a SOAK row
//     with the heap's difference: what comes once, the allocator settling,
//     shows only in the first), 300 frames with the RDP validator on in the
//     shadows' view (its findings are libdragon's lines in the log): 100 as
//     the scene is (blobs on the floor and the slope, the lantern's projected
//     proxy), 100 with the fog, 100 with the point light and projected
//     shadows, then 300 more in the blended styles: blended blobs, projections
//     once per pixel, soft blobs, then 200 in the clip stop (the pinned call,
//     then the clipped one) (T3D_VALIDATOR rows say which began); 300
//     frames without it, and T3D_EXAMPLE,END.

#include "example.h"
#include "debug/engine_debug.h"

#if ENGINE_DEBUG
#include "model/model_instances.h"
#include "model/model_scenery.h"
#include "model/model_shadow.h"
#include "model/model_collider.h"
#include "engine/engine.h"
#include "engine/hot.h"                  // the mesh colour window's bounds (the T3D_BLOCKS row)
#include "debug/debug_menu.h"
#include "debug/frametime.h"
#include "debug/remote.h"
#include "debug/stats.h"
#include "debug/profiler.h"
#include "debug/testbed.h"
#include "render/atmosphere.h"
#include "render/floor.h"
#include "render/material_fx.h"
#include "ui/settings.h"
#include <stdio.h>
#include <string.h>

#define ROW_PERIOD_S 10.0f          // between two T3D_EXAMPLE rows

static float elapsed, next_row = ROW_PERIOD_S;

static int heap_used(void) {
    heap_stats_t hs;
    sys_get_heap_stats(&hs);
    return hs.used;
}

// Called from the frame callback, before the frame's draw: the module's
// counts are the frame before's (the _last fields)
static void row(const char *what) {
    FrameTimeStats ft;
    frametime_get(&ft, engine_frame_budget_ms());
    ModelStats ms;
    model_stats(&ms);
    debugf("T3D_EXAMPLE,%s,t=%.0f,fps=%.1f,late=%d,torn=%d,cpu_ms=%.2f,t3d=%d,matrices=%u,peak=%u,passes=%u,"
           "refused=%lu,model_heap=%lu,tris=%lu,verts=%lu,draws=%lu,heap=%d\n", what, (double)elapsed,
           (double)ft.fps, ft.late, ft.torn, (double)ft.cpu_avg_ms, ms.running, ms.matrices_last,
           ms.matrices_peak, ms.passes_last, (unsigned long)ms.refused, (unsigned long)ms.heap_bytes,
           (unsigned long)ms.triangles_last, (unsigned long)ms.vertices_last, (unsigned long)ms.draws_last,
           heap_used());
}

#if ENGINE_TOUR
// The steps of the unattended run, each after the one before has finished
#define STEP_FRAMES   300           // the validator's run and the settle after it (more than
                                    // the frame statistics' window, FRAMETIME_WINDOW)
#define LOADS         10            // loads and frees of the lantern
#define FREE_FRAMES   30            // frames for the deferred frees to run (engine_call_after_rdp)
#define BRIDGE_FRAMES 360           // each bridge held 6 s: the ares run's pictures fall inside
#define MISSING_PATH  "rom:/models/missing.t3dm"
// The scroll check: a large copy of the pane in front of the scene for
// SCROLL_FRAMES, its stone scrolled, the effect clock held at 0 s, then at
// SCROLL_LATER_S
#define SCROLL_FRAMES  600
#define SCROLL_LATER_S 2.0          // seconds of the effect clock between the two halves
#define SCROLL_RATE_S  4.0f         // texels per second on the frame's stone: 8 texels (half a brick)
#define SCROLL_RATE_T  0.0f
#define SCROLL_SCALE   1.3f
static const vec3_t  SCROLL_POS  = {-150.0f, FLOOR_Y - 40.0f, 100.0f};   // its lintel across the upper left
static const color_t SCROLL_BG_0 = {0x60, 0x18, 0x18, 0xFF};
static const color_t SCROLL_BG_1 = {0x18, 0x50, 0x18, 0xFF};
// The fog: the pillar and the lanterns stand about 300 units from the
// camera, half-way into it
#define FOG_NEAR      100.0f
#define FOG_FAR       500.0f
static const color_t FOG_COLOR = {0x90, 0xA0, 0xB8, 0xFF};
// The falloff check: white quads facing +Z, each lit only by a white point
// light of size CALIB_SIZE straight in front of it at its own distance, so
// that each shows Tiny3D's min(1, (size / 2d)^2) (model_calc.h) as a grey
#define CALIB_QUADS   4
#define CALIB_HALF    10            // the quad's half edge (world units)
#define CALIB_SIZE    100.0f        // t3d_light_set_point()'s size
#define CALIB_Z       100.0f        // the quads' plane, toward the camera
static const float calib_x[CALIB_QUADS] = {-90.0f, -30.0f, 30.0f, 90.0f};
static const float calib_d[CALIB_QUADS] = {40.0f, 60.0f, 80.0f, 120.0f};
// The instance table check: a grid of TABLE_SIDE x TABLE_SIDE places, one fewer
// instances than places (the last add is refused: the table is full)
#define TABLE_SIDE    7
#define TABLE_COUNT   (TABLE_SIDE * TABLE_SIDE - 1)
#define TABLE_STEP    110.0f        // between two places, x and z
#define TABLE_Z0      300.0f        // the nearest row's z: about where the camera stands, so some are culled
#define TABLE_FRAMES  240           // drawn ordered, then as many frames in table order
#define TABLE_LOD     4.0f          // the hand-made chain's level 1 from 4 times an instance's radius
#define TABLE_MISSING "rom:/models/missing"
// The shortfall check: more moving instances than the frame's ring holds, none
// culled, one kind at one level: those past the ring's free slots are left out,
// the rest drawn in one batch
#define SHORT_COUNT   (MODEL_FRAME_MATRICES + 16)
#define SHORT_SIDE    13            // a grid of SHORT_SIDE x SHORT_SIDE places
#define SHORT_STEP    26.0f
#define SHORT_SCALE   0.3f
#define SHORT_FRAMES  60
_Static_assert(SHORT_SIDE * SHORT_SIDE >= SHORT_COUNT, "the shortfall grid holds its instances");
// The shadows and colliders (T5b): each view held for VIEW_FRAMES (a picture
// half-way); the costs measured over COST_FRAMES with COST_N casters of each
// kind a frame (example_check_shadows()); the collider queries timed
// QUERIES at a time
#define VIEW_FRAMES   300
#define COST_FRAMES   120
#define COST_N        8
#define COST_SCALE    0.4f          // the measured casters: small lanterns
#define QUERIES       100
#define MOVER_SHIFT   30.0f         // how far the mover check moves its object (world x)
#define GROUND_EPS    0.05f         // world units: a corner on the ramp's surface (float rounding)
// The blended styles (SH1): each style other than hard in the shadows' view,
// blobs then projections, STYLE_FRAMES each (a picture two thirds in, a
// T3D_PROFILE row at the end; 7 s, so that an ares run's pictures, taken by
// the clock, fall inside the stop meant)
#define STYLE_FRAMES  420
#define STYLE_STOPS   (2 * (SHADOW_STYLE_COUNT - 1))
enum { STEP_WAIT, STEP_LOADS, STEP_FREED, STEP_MISSING, STEP_SCROLL, STEP_FOG, STEP_POINT, STEP_CALIB,
       STEP_TABLE, STEP_SHORT, STEP_TABLE_FREE, STEP_SHADOW_BLOB, STEP_SHADOW_COST, STEP_SHADOW_PROJECTED,
       STEP_STYLES, STEP_CLIP, STEP_GATE, STEP_MOVER, STEP_SOAK, STEP_SOAK2, STEP_VALIDATOR, STEP_VALIDATOR_STYLES,
       STEP_VALIDATOR_CLIP, STEP_SETTLE, STEP_DONE };
static void clip_stop_draw(void);
static int step, step_frames, loads, heap0, loaded_ok;
static Model probe;                 // the checks' model: the lantern, or empty after the missing file
static color_t bg_saved;
static T3DVertPacked *calib_quad;   // uncached: the RSP reads it at every draw
static ModelInstances table;        // the table check's (STEP_TABLE)
static ModelLodChain  chain_file, chain_missing, chain_hand;
static ModelScenery   scenery;
static float          table_spin;
static ModelInstances short_table;  // the shortfall check's (STEP_SHORT)
static uint32_t       short_refused, short_own;

static void calib_draw(void) {
    const uint8_t black[4] = {0, 0, 0, 0xFF}, white[4] = {0xFF, 0xFF, 0xFF, 0xFF};
    t3d_light_set_ambient(black);
    t3d_light_set_count(1);
    t3d_state_set_drawflags(T3D_FLAG_SHADED | T3D_FLAG_DEPTH);
    for (int i = 0; i < CALIB_QUADS; i++) {
        T3DMat4FP *m = model_frame_matrix();
        if (!m) return;
        model_matrix_st(m, &(vec3_t){1.0f, 1.0f, 1.0f}, &(vec3_t){calib_x[i], 0.0f, CALIB_Z});
        // The light before the vertex load, which lights the vertices
        t3d_light_set_point(0, white, &(T3DVec3){{calib_x[i], 0.0f, CALIB_Z + calib_d[i]}}, CALIB_SIZE, false);
        t3d_matrix_push(m);
        t3d_vert_load(calib_quad, 0, 4);
        t3d_quad_draw_unindexed(0, 1);
        t3d_tri_sync();
        t3d_matrix_pop(1);
    }
}

// The pane's frame, large: its lintel's bricks at the clock's two times
static void scroll_draw(void) {
    T3DMat4FP *m = model_frame_matrix();
    if (!m) return;
    model_matrix_st(m, &(vec3_t){SCROLL_SCALE, SCROLL_SCALE, SCROLL_SCALE}, &SCROLL_POS);
    model_draw(&probe, m);
}

void example_check_draw(void) {
    // During the missing-file step the probe is empty: drawn, it submits nothing
    if (step == STEP_MISSING) {
        T3DMat4FP *m = model_frame_matrix();
        if (m) model_draw(&probe, m);
    }
    if (step == STEP_SCROLL) scroll_draw();
    if (step == STEP_CALIB && calib_quad) calib_draw();
    if (step == STEP_CLIP || step == STEP_VALIDATOR_CLIP) clip_stop_draw();
    if (step == STEP_TABLE && table.table.slot) {
        // In the scene's pass, before the floor: the translucent parts too
        // (a check of the calls; a game draws those after the floor)
        const Camera *cam = scene_view_camera();
        model_instances_draw(&table, cam);
        model_instances_draw_translucent(&table, cam);
        model_scenery_draw(&scenery, cam);
        model_scenery_draw_translucent(&scenery, cam);
    }
    if (step == STEP_SHORT) {
        // The table's own refusals (none: it takes only the slots left) apart
        // from those of the frame's later model draws, which find the ring full
        ModelStats before, after;
        model_stats(&before);
        model_instances_draw(&short_table, scene_view_camera());
        model_stats(&after);
        short_own += after.refused - before.refused;
    }
}

// The table check: two chains from files (one without coarser levels, one
// missing), one by hand, a full table of three kinds interleaved, a scenery
static void table_build(void) {
    heap0 = heap_used();
    const int levels = model_lod_chain_load(&chain_file, "rom:/models/lantern");
    const int missing = model_lod_chain_load(&chain_missing, TABLE_MISSING);
    model_load(&probe, EXAMPLE_PANE_PATH);
    model_lod_chain_add(&chain_hand, chain_file.level[0]);
    model_lod_chain_add(&chain_hand, &probe);
    const bool ratio_ok = model_lod_chain_set_ratio(&chain_hand, 1, TABLE_LOD);
    debugf("T3D_CHAIN,file=%d,missing=%d,hand=%d,ratio_ok=%d\n", levels, missing, chain_hand.count, ratio_ok);
    model_instances_init(&table, &MODEL_INSTANCES_DEF(.capacity = TABLE_COUNT, .kinds = 3));
    const int kinds[3] = {model_instances_add_chain(&table, &chain_file), model_instances_add_chain(&table, &chain_hand),
                          model_instances_add_model(&table, &probe)};
    int added = 0, refused = 0;
    for (int p = 0; p < TABLE_SIDE * TABLE_SIDE; p++) {
        const int c = p % TABLE_SIDE, r = p / TABLE_SIDE;
        const int i = model_instances_add(&table, &MODEL_INSTANCE(
            .kind = (uint8_t)kinds[p % 3], .position = {(c - TABLE_SIDE / 2) * TABLE_STEP, FLOOR_Y, TABLE_Z0 - r * TABLE_STEP},
            .scale = {0.5f, 0.5f, 0.5f}, .flags = (p & 1) ? 0 : MODEL_INSTANCE_STATIC));
        added += i >= 0;
        refused += i < 0;
    }
    const bool built = model_scenery_build(&scenery, &probe, &MODEL_SCENERY_DEF(.position = {-150.0f, FLOOR_Y, 120.0f}));
    debugf("T3D_TABLE,kinds=%d/%d/%d,added=%d,full=%d,bytes=%lu,scenery=%d,scenery_bytes=%lu\n", kinds[0], kinds[1],
           kinds[2], added, refused, (unsigned long)model_instances_bytes(&MODEL_INSTANCES_DEF(
               .capacity = TABLE_COUNT, .kinds = 3)), built, (unsigned long)model_scenery_bytes(&probe));
    table_spin = 0.0f;
}

// The turning half of the table: new matrices this frame (update code)
static void table_turn(void) {
    table_spin += 0.05f;
    for (int i = 1; i < TABLE_COUNT; i += 2) {
        const int c = i % TABLE_SIDE, r = i / TABLE_SIDE;
        model_instances_set(&table, i, &(vec3_t){(c - TABLE_SIDE / 2) * TABLE_STEP, FLOOR_Y, TABLE_Z0 - r * TABLE_STEP},
                            &(vec3_t){0.0f, table_spin + (float)i, 0.0f}, &(vec3_t){0.5f, 0.5f, 0.5f});
    }
}

// The last frame's figures: the table's and the scenery's
static void table_row(const char *how) {
    const ModelInstanceStats *s = &table.stats;
    const ModelSceneryStats *g = &scenery.stats;
    debugf("T3D_TABLE_DRAW,%s,visible=%u,moving=%u,culled=%u,dropped=%u,batches=%u,lod0=%u,lod1=%u,translucent=%u,"
           "tris=%lu,scenery_opaque=%u,scenery_translucent=%u,scenery_tris=%lu\n", how, s->visible, s->moving,
           s->culled, s->dropped, s->batches, s->at_level[0], s->at_level[1], s->translucent,
           (unsigned long)s->triangles, g->opaque, g->translucent, (unsigned long)g->triangles);
}

// The shortfall table: the lantern, moving (no instance is static), every one
// drawn whether in view or not (no frustum test: the count is exact)
static void short_build(void) {
    ModelStats ms;
    model_stats(&ms);
    short_refused = ms.refused;
    short_own = 0;
    int added = 0;
    if (chain_file.count && model_instances_init(&short_table, &MODEL_INSTANCES_DEF(.capacity = SHORT_COUNT,
                                                                                     .kinds = 1))) {
        short_table.cull = false;
        const int k = model_instances_add_model(&short_table, chain_file.level[0]);
        for (int i = 0; k >= 0 && i < SHORT_COUNT; i++) {
            const int c = i % SHORT_SIDE, r = i / SHORT_SIDE;
            added += model_instances_add(&short_table, &MODEL_INSTANCE(
                .kind = (uint8_t)k, .position = {(c - SHORT_SIDE / 2) * SHORT_STEP, FLOOR_Y, -r * SHORT_STEP},
                .scale = {SHORT_SCALE, SHORT_SCALE, SHORT_SCALE})) >= 0;
        }
    }
    debugf("T3D_SHORT_TABLE,count=%d,added=%d,ring=%d\n", SHORT_COUNT, added, MODEL_FRAME_MATRICES);
}

// The frame before's figures: the ring full, the moving instances past it
// dropped, the rest in one batch (the group kept), no refusal in the table's
// draw. The model draws after it in the frame (the scene's water pane, a scene
// object) find the ring full: refused, one a frame (later=)
static void short_row(void) {
    const ModelInstanceStats *s = &short_table.stats;
    ModelStats ms;
    model_stats(&ms);
    const bool ok = s->dropped > 0 && s->visible + s->dropped == SHORT_COUNT && s->moving == s->visible &&
                    s->batches == 1 && ms.matrices_last == MODEL_FRAME_MATRICES && short_own == 0;
    debugf("T3D_SHORT,visible=%u,moving=%u,dropped=%u,batches=%u,ring_used=%u,refused_own=%lu,refused_later=%lu,"
           "ok=%d\n", s->visible, s->moving, s->dropped, s->batches, ms.matrices_last, (unsigned long)short_own,
           (unsigned long)(ms.refused - short_refused - short_own), ok);
}

static void table_free(void) {
    // The tables and the scenery before the models they draw
    model_instances_free(&short_table);
    model_instances_free(&table);
    model_scenery_free(&scenery);
    model_lod_chain_free(&chain_hand);      // the caller's levels: nothing of its own
    model_lod_chain_free(&chain_missing);
    model_lod_chain_free(&chain_file);
    model_free(&probe);
}

// Four white corners facing +Z, counter-clockwise from the front (example_scene.c's cube)
static void calib_build(void) {
    calib_quad = malloc_uncached(sizeof(T3DVertPacked) * 2);
    if (!calib_quad) return;
    const T3DVec3 normal = {{0.0f, 0.0f, 1.0f}};
    for (int c = 0; c < 4; c++) {
        int16_t *pos = t3d_vertbuffer_get_pos(calib_quad, c);
        pos[0] = (int16_t)((c & 1) ? CALIB_HALF : -CALIB_HALF);
        pos[1] = (int16_t)((c & 2) ? CALIB_HALF : -CALIB_HALF);
        pos[2] = 0;
        *t3d_vertbuffer_get_norm(calib_quad, c) = t3d_vert_pack_normal(&normal);
        *t3d_vertbuffer_get_color(calib_quad, c) = 0xFFFFFFFF;
        int16_t *uv = t3d_vertbuffer_get_uv(calib_quad, c);
        uv[0] = uv[1] = 0;
    }
}

static void free_quad(void *p) { free_uncached(p); }

static void bridges_off(void) {
    atmosphere_set_fog_enabled(false);
    example_scene_get()->bg_color = bg_saved;
    example_scene_get()->lighting.point_light_count = 0;
}

static void fog_on(void) {
    atmosphere_set_fog_color(FOG_COLOR);
    atmosphere_set_fog_near(FOG_NEAR);
    atmosphere_set_fog_far(FOG_FAR);
    atmosphere_set_fog_enabled(true);
    bg_saved = example_scene_get()->bg_color;
    example_scene_get()->bg_color = FOG_COLOR;
}

// Between the pillar and the lantern, in front of both
static void point_on(void) {
    LightConfig *L = &example_scene_get()->lighting;
    L->point_lights[0] = POINT_LIGHT(.position = {-35.0f, FLOOR_Y + 70.0f, 70.0f},
                                     .color = {1.0f, 0.55f, 0.25f}, .radius = 220.0f, .intensity = 1.5f);
    L->point_light_count = 1;
}

// --- Shadows and colliders (T5b) ---

// What each kind of shadow costs: COST_N small lanterns of each kind a frame,
// drawn after the scene's shadow pass, each call timed with its caster's
// arithmetic (a matrix and model_shadow_caster(), which COST_CASTER times
// alone). Blobs and projections on the floor plane (shadow.c, pinned); a blob
// in the ramp's plane given its ground (cold), the same with the ground found
// in the collision world (shadow_draw_grounded()), the proxy projected onto
// the plane at the ramp's height (shadow_draw_projected_at()); and a round
// blob in the ramp's plane (ShadowGroundConfig.sides = 8: an octagon, 6
// triangles against the square's 2). Then the blended pass (SH1): the square,
// the octagon and the projection onto the ramp's level blended, the
// projection once per pixel, the octagon soft as a cone (8 triangles) and
// with a core of half its radius (22); each kind's mode is set before its
// casters, outside the time. And what switching the pass costs: one
// shadow_pass_blend() and one shadow_pass_hard() a call. Then SH2's calls,
// after the others so that their rows keep their order: the projection onto
// the ramp's level through shadow_draw_projected_at_auto() (every caster in
// front of the camera: the pinned call plus the test, the same triangles) and
// through the clipped path itself (shadow_draw_projected_at_clip(): what it
// costs where nothing needs cutting, the same triangles), and in the blended
// pass a square blob and the projection each faded by its distance
// (shadow_fade_factor() over COST_FADE_START..END, then shadow_pass_fade():
// a colour command whenever the strength changes, each caster here). The
// clipped path on a shadow that crosses the eye's plane is the clip stop's
// (STEP_CLIP, T3D_CLIP rows and the auto_crossing row)
enum { COST_CASTER, COST_BLOB_FLOOR, COST_BLOB_GROUND, COST_GROUNDED, COST_PROJ_FLOOR, COST_PROJ_PLANE,
       COST_BLOB_ROUND, COST_BLEND_BLOB, COST_BLEND_ROUND, COST_BLEND_PROJ, COST_ONCE_PROJ, COST_SOFT_CONE,
       COST_SOFT_CORE, COST_SWITCH, COST_AUTO_PROJ, COST_CLIP_PROJ, COST_FADE_BLOB, COST_FADE_PROJ, COST_KINDS };
static const char *const cost_name[COST_KINDS] = {
    "caster_only", "blob_floor", "blob_ground", "grounded_blob", "projected_floor", "projected_plane", "blob_round",
    "blend_blob", "blend_round", "blend_projected", "once_projected", "soft_cone", "soft_core", "pass_switch",
    "auto_projected", "clip_projected", "fade_blob", "fade_projected",
};
#define COST_FADE_START 300.0f      // the faded kinds' band: the ramp's row lies 380 to 470 units away
#define COST_FADE_END   600.0f
static ShadowGroundConfig round_ground;     // the example's ground, its blobs octagons
static const ShadowBlend cost_blend = SHADOW_BLEND();
static const ShadowBlend cost_once = SHADOW_BLEND(.once = true);
static const ShadowBlend cost_cone = SHADOW_BLEND(.soft_core = 0.0f);
static const ShadowBlend cost_core = SHADOW_BLEND(.soft_core = 0.5f);
static bool     measuring;
static uint32_t cost_clipped[COST_KINDS];   // shadow_clip_stats()->clipped over each kind's calls
static uint32_t cost_faded[COST_KINDS];     // the faded kinds' calls drawn below full strength
static uint64_t cost_ticks[COST_KINDS];
static uint32_t cost_calls[COST_KINDS], cost_tris[COST_KINDS];
static uint32_t cost_refused;       // model_shadow_caster() refusals (none for the lantern)
static uint32_t grounded_off;       // shadow_draw_grounded() calls on the ramp that did not draw a blob in its plane
static mat4_t   cost_matrix;        // one caster's at a time: static, not a frame of them on the stack
static ShadowGround cost_ground[COST_N];
static float    cost_x[COST_N], cost_z[COST_N];

// Where the measured casters stand: a row on the floor in front of the
// ramp, a row up its slope; each on-ramp one's ground from the field
static void cost_places(bool on_ramp) {
    const ExampleWorld *w = example_world();
    for (int i = 0; i < COST_N; i++) {
        cost_x[i] = on_ramp ? -290.0f + 18.0f * (float)i : -130.0f + 26.0f * (float)i;
        cost_z[i] = on_ramp ? -35.0f + 12.0f * (float)(i & 3) : 110.0f;
        HeightFieldSample s = {.height = FLOOR_Y, .normal = {0.0f, 1.0f, 0.0f}};
        if (on_ramp) heightfield_sample(w->ramp, cost_x[i], cost_z[i], &s);
        cost_ground[i] = (ShadowGround){.point = {cost_x[i], s.height, cost_z[i]}, .normal = s.normal};
    }
}

// A kind's pass mode, set before its casters (not timed): the hard kinds in
// shadow_begin()'s, the blended ones blended or soft, their octagons' config
static void cost_mode(int kind, const Camera *cam, const LightConfig *light) {
    const ExampleWorld *w = example_world();
    round_ground = *w->ground;
    round_ground.sides = 8;
    switch (kind) {
    case COST_BLEND_BLOB:
    case COST_BLEND_ROUND:
    case COST_BLEND_PROJ: shadow_pass_blend(light, &cost_blend); break;
    case COST_ONCE_PROJ:  shadow_pass_blend(light, &cost_once); break;
    case COST_SOFT_CONE:  shadow_pass_soft(light, &cost_cone); break;     // the core is the soft pass's
    case COST_SOFT_CORE:  shadow_pass_soft(light, &cost_core); break;
    case COST_SWITCH:     shadow_pass_hard(cam, light); break;
    case COST_FADE_BLOB:  shadow_pass_blend(light, &cost_blend); break;   // after the hard SH2 kinds
    default: break;
    }
}

// A faded kind's caster at its strength for its distance to the camera: the
// factor, then the pass's colour (one command when the strength changes).
// False: nothing left to draw. Out of line: the cost loop's frame lies over
// the projection's stack (hot_game.py)
static __attribute__((noinline)) bool cost_fade(const Camera *cam, const LightConfig *light, const ShadowCaster *c,
                                               int kind) {
    const float dx = c->position.x - cam->position.x, dy = c->position.y - cam->position.y;
    const float dz = c->position.z - cam->position.z;
    const float f = shadow_fade_factor(dx * dx + dy * dy + dz * dz, COST_FADE_START, COST_FADE_END);
    cost_faded[kind] += f < 1.0f;
    return shadow_pass_fade(light, &cost_blend, f);
}

// shadow_clip_stats()->clipped when a kind's calls began (static: no frame)
static uint32_t cost_clip0;

// shadow_pass_fade() with no blend (SH2): the defaults' strength faded, as
// shadow_pass_blend() takes NULL; a half strength draws, a factor of 0 does
// not (counted over the cost step: each frame once, in a blended pass)
static uint32_t fade_null_half, fade_null_zero, fade_null_frames;

static int clip_half = -1;          // the clip stop's half (below): -1 not in the stop
static void clip_stop_shadow(void);

void example_check_shadows(void) {
    if (clip_half >= 0) {               // the clip stop's lantern (STEP_CLIP), by a jump
        clip_stop_shadow();
        return;
    }
    if (!measuring) return;
    const Camera *cam = scene_view_camera();
    const LightConfig *light = scene_view_light();
    const ExampleWorld *w = example_world();
    const vec3_t scale = {COST_SCALE, COST_SCALE, COST_SCALE};
    shadow_begin(cam, light);
    for (int kind = 0; kind < COST_KINDS; kind++) {
        const bool on_ramp = kind == COST_BLOB_GROUND || kind == COST_GROUNDED || kind == COST_PROJ_PLANE ||
                             kind >= COST_BLOB_ROUND;
        cost_places(on_ramp);
        cost_mode(kind, cam, light);
#if ENGINE_STATS
        const uint32_t tris0 = g_stats_cur.tris_shadow;
#endif
        cost_clip0 = shadow_clip_stats()->clipped;
        const uint32_t t0 = TICKS_READ();
        for (int i = 0; i < COST_N; i++) {
            const ShadowGround *g = &cost_ground[i];
            mat4_from_srt(&cost_matrix, &scale, 0.0f, 0.4f * (float)i, 0.0f, &g->point);
            ShadowCaster c;
            if (!model_shadow_caster(&c, example_lantern(), MODEL_SHADOW_WHOLE, example_lantern_proxy(), &cost_matrix)) {
                cost_refused++;         // no lantern: nothing to cast (and no proxy to project)
                continue;
            }
            switch (kind) {
            case COST_BLOB_FLOOR:  shadow_draw_blob(cam, light, &c); break;
            case COST_BLOB_GROUND: shadow_draw_blob_ground(cam, light, &c, g, w->ground); break;
            case COST_GROUNDED:    grounded_off += shadow_draw_grounded(cam, light, &c, w->ground) != SHADOW_CAST_BLOB; break;
            case COST_PROJ_FLOOR:  shadow_draw_projected(cam, light, &c); break;
            case COST_PROJ_PLANE:  shadow_draw_projected_at(cam, light, &c, g->point.y, w->ground->lift); break;
            case COST_BLOB_ROUND:
                round_ground = *w->ground;
                round_ground.sides = 8;
                shadow_draw_blob_ground(cam, light, &c, g, &round_ground);
                break;
            case COST_BLEND_BLOB:  shadow_draw_blob_ground(cam, light, &c, g, w->ground); break;
            case COST_BLEND_ROUND: shadow_draw_blob_ground(cam, light, &c, g, &round_ground); break;
            case COST_BLEND_PROJ:
            case COST_ONCE_PROJ:   shadow_draw_projected_at(cam, light, &c, g->point.y, w->ground->lift); break;
            case COST_SOFT_CONE:
            case COST_SOFT_CORE:   shadow_draw_blob_soft(cam, light, &c, g, &round_ground); break;
            case COST_SWITCH:
                shadow_pass_blend(light, &cost_blend);
                shadow_pass_hard(cam, light);
                break;
            case COST_AUTO_PROJ:   shadow_draw_projected_at_auto(cam, light, &c, g->point.y, w->ground->lift); break;
            case COST_CLIP_PROJ:   shadow_draw_projected_at_clip(cam, light, &c, g->point.y, w->ground->lift); break;
            case COST_FADE_BLOB:
                if (cost_fade(cam, light, &c, kind)) shadow_draw_blob_ground(cam, light, &c, g, w->ground);
                break;
            case COST_FADE_PROJ:
                if (cost_fade(cam, light, &c, kind))
                    shadow_draw_projected_at(cam, light, &c, g->point.y, w->ground->lift);
                break;
            default: break;
            }
        }
        cost_ticks[kind] += TICKS_DISTANCE(t0, TICKS_READ());
        cost_clipped[kind] += shadow_clip_stats()->clipped - cost_clip0;
        cost_calls[kind] += COST_N;
#if ENGINE_STATS
        cost_tris[kind] += g_stats_cur.tris_shadow - tris0;
#endif
    }
    shadow_pass_blend(light, NULL);     // the defaults' pass, then the fade without a blend
    fade_null_half += shadow_pass_fade(light, NULL, 0.5f);
    fade_null_zero += shadow_pass_fade(light, NULL, 0.0f);
    fade_null_frames++;
    shadow_pass_hard(cam, light);       // the pass as the kinds found it
    shadow_end();
}

// What a kind must have drawn: 2 triangles a call for a blob (all the
// measured casters are on screen), 6 for a round one, 8 for a soft cone and
// 22 for a soft blob with a core, some for a projection, none for the caster
// alone and the pass's switch
static bool cost_drew(int k) {
    if (cost_calls[k] == 0) return false;
    if (k == COST_CASTER || k == COST_SWITCH) return cost_tris[k] == 0;
    if (k == COST_PROJ_FLOOR || k == COST_PROJ_PLANE || k == COST_BLEND_PROJ || k == COST_ONCE_PROJ)
        return cost_tris[k] > 0;
    // SH2: every caster in front of the camera, so the auto call takes the
    // pinned path every time and the clipped path is sent every call, and
    // both draw what the pinned projection onto the same plane drew (the
    // clipped path's faces and cuts agree with it where nothing is cut); the
    // faded kinds draw what their unfaded twins do, every caster in the band
    if (k == COST_AUTO_PROJ) return cost_clipped[k] == 0 && cost_tris[k] == cost_tris[COST_PROJ_PLANE];
    if (k == COST_CLIP_PROJ) return cost_clipped[k] == cost_calls[k] && cost_tris[k] == cost_tris[COST_PROJ_PLANE];
    if (k == COST_FADE_PROJ) return cost_faded[k] == cost_calls[k] && cost_tris[k] == cost_tris[COST_PROJ_PLANE];
    if (k == COST_FADE_BLOB) return cost_faded[k] == cost_calls[k] && cost_tris[k] == 2 * cost_calls[k];
    if (k == COST_BLOB_ROUND || k == COST_BLEND_ROUND) return cost_tris[k] == 6 * cost_calls[k];
    if (k == COST_SOFT_CONE) return cost_tris[k] == (uint32_t)shadow_soft_triangles(8, 0.0f) * cost_calls[k];
    if (k == COST_SOFT_CORE) return cost_tris[k] == (uint32_t)shadow_soft_triangles(8, 0.5f) * cost_calls[k];
    return cost_tris[k] == 2 * cost_calls[k];
}

static void cost_rows(void) {
    const double base = cost_calls[COST_CASTER] ? (double)TICKS_TO_US(cost_ticks[COST_CASTER]) / cost_calls[COST_CASTER] : 0.0;
    for (int k = 0; k < COST_KINDS; k++) {
        const double us = cost_calls[k] ? (double)TICKS_TO_US(cost_ticks[k]) / cost_calls[k] : 0.0;
        const bool ok = cost_drew(k) && cost_refused == 0 && (k != COST_GROUNDED || grounded_off == 0);
        debugf("T3D_SHADOW_COST,%s,calls=%lu,us_per_call=%.1f,net_us=%.1f,tris_per_call=%.1f,ok=%d\n", cost_name[k],
               (unsigned long)cost_calls[k], us, k == COST_CASTER ? us : us - base,
               cost_calls[k] ? (double)cost_tris[k] / cost_calls[k] : 0.0, ok);
    }
    const Mesh *proxy = example_lantern_proxy();
    debugf("T3D_SHADOW_COST,proxy,tris=%d,verts=%d,model_tris=%lu,refused=%lu,grounded_off_field=%lu\n",
           proxy->draw ? proxy->index_count / 3 : 0, proxy->draw ? proxy->vertex_count : 0,
           (unsigned long)example_lantern()->triangles, (unsigned long)cost_refused, (unsigned long)grounded_off);
    debugf("T3D_FADE_NULL,frames=%lu,half_drawn=%lu,zero_drawn=%lu,ok=%d\n", (unsigned long)fade_null_frames,
           (unsigned long)fade_null_half, (unsigned long)fade_null_zero,
           fade_null_frames > 0 && fade_null_half == fade_null_frames && fade_null_zero == 0);
}

// --- The clip stop (SH2: long shadows beside the camera) ---
//
// A lantern CLIP_SCALE times the measured ones' (about 290 units tall) whose
// shadow, about 410 units long under the default sun, runs from its foot
// ahead of a low camera to its tip behind it: under the camera. The first half
// of the stop draws it with the pinned shadow_draw_projected(), which drops
// every triangle with a corner behind the eye's plane (most of this shadow),
// the second half with shadow_draw_projected_auto(), which sends it to the
// clipped path (the triangles cut, the shadow whole to the screen's edge); a
// picture and a T3D_CLIP row each, and the second half's call as the
// auto_crossing cost row. In the second half the scene's own casters are drawn
// a second time through shadow_ground_casters_clip() (the scene-level form:
// the same hard grey over the same pixels where nothing needs cutting)
#define CLIP_FRAMES 360             // each half (6 s: an ares run's pictures, taken by the clock, fall inside)
#define CLIP_SCALE  2.5f
static const vec3_t CLIP_FOOT = {300.0f, FLOOR_Y, 300.0f};
static const vec3_t CLIP_EYE  = {150.0f, FLOOR_Y + 60.0f, 150.0f};     // on the shadow's line, half-way along it
static const vec3_t CLIP_LOOK = {300.0f, FLOOR_Y, 300.0f};             // the foot: the shadow from it to the screen's bottom
// clip_half (above): 0 the pinned call, 1 the auto call
static mat4_t   clip_world;
static uint64_t clip_ticks[2];
static uint32_t clip_calls[2], clip_tris[2], clip_sent[2], clip_cut[2], clip_scene[2];

// In the scene's draw, after its shadow pass: the big lantern's shadow, timed.
// Reached by a jump from example_check_shadows(), whose frame is gone by then
static __attribute__((noinline)) void clip_stop_shadow(void) {
    const Camera *cam = scene_view_camera();
    const LightConfig *light = scene_view_light();
    const vec3_t scale = {CLIP_SCALE, CLIP_SCALE, CLIP_SCALE};
    mat4_from_srt(&clip_world, &scale, 0.0f, 0.0f, 0.0f, &CLIP_FOOT);
    ShadowCaster c;
    if (!model_shadow_caster(&c, example_lantern(), MODEL_SHADOW_WHOLE, example_lantern_proxy(), &clip_world)) return;
    const int h = clip_half;
    shadow_begin(cam, light);
    const ShadowClipStats before = *shadow_clip_stats();
#if ENGINE_STATS
    const uint32_t tris0 = g_stats_cur.tris_shadow;
#endif
    const uint32_t t0 = TICKS_READ();
    if (h) shadow_draw_projected_auto(cam, light, &c);
    else   shadow_draw_projected(cam, light, &c);
    clip_ticks[h] += TICKS_DISTANCE(t0, TICKS_READ());
    clip_calls[h]++;
#if ENGINE_STATS
    clip_tris[h] += g_stats_cur.tris_shadow - tris0;
#endif
    clip_sent[h] += shadow_clip_stats()->clipped - before.clipped;
    clip_cut[h] += shadow_clip_stats()->cut - before.cut;
    if (h) {                            // the scene's casters through the scene-level clipped form
        const ShadowClipStats mid = *shadow_clip_stats();
        shadow_ground_casters_clip(example_scene_get(), cam, light, example_world()->ground);
        clip_scene[h] += (shadow_clip_stats()->pinned - mid.pinned) + (shadow_clip_stats()->clipped - mid.clipped);
    }
    shadow_end();
}

// The big lantern itself, in the Tiny3D pass
static void clip_stop_draw(void) {
    T3DMat4FP *m = model_frame_matrix();
    if (!m) return;
    model_matrix_srt(m, &(vec3_t){CLIP_SCALE, CLIP_SCALE, CLIP_SCALE}, &(vec3_t){0.0f, 0.0f, 0.0f}, &CLIP_FOOT);
    model_draw(example_lantern(), m);
}

static void clip_stop_begin(void) {
    Scene *scene = example_scene_get();
    settings_set_choice(OPT_SHADOW_STYLE, SHADOW_STYLE_HARD);
    settings_set_choice(OPT_SHADOWS, 1);                // projected: the scene-level form projects too
    camera_set_fixed(&scene->camera, CLIP_EYE, CLIP_LOOK);
    clip_half = 0;
    debugf("T3D_CLIP,begin,foot=%.0f/%.0f,eye=%.0f/%.0f/%.0f,scale=%.1f,t=%.1f\n", (double)CLIP_FOOT.x,
           (double)CLIP_FOOT.z, (double)CLIP_EYE.x, (double)CLIP_EYE.y, (double)CLIP_EYE.z, (double)CLIP_SCALE,
           (double)elapsed);
}

// One half's row: what the call cost and drew, how often it went to the
// clipped path and how many triangles it cut. ok: the pinned half went
// nowhere near the clipped path, the auto half went there every call, cut
// triangles and drew more than the pinned call did (the shadow whole)
static void clip_rows(void) {
    for (int h = 0; h < 2; h++) {
        const double n = clip_calls[h] ? (double)clip_calls[h] : 1.0;
        const bool ok = h == 0 ? clip_sent[0] == 0
                               : clip_calls[1] > 0 && clip_sent[1] == clip_calls[1] && clip_cut[1] > 0 &&
                                 clip_tris[1] > clip_tris[0] * clip_calls[1] / (clip_calls[0] ? clip_calls[0] : 1);
        debugf("T3D_CLIP,%s,calls=%lu,us_per_call=%.1f,tris_per_call=%.1f,clipped=%lu,cut_per_call=%.1f,"
               "scene_casters=%lu,ok=%d\n", h ? "auto" : "pinned", (unsigned long)clip_calls[h],
               (double)TICKS_TO_US(clip_ticks[h]) / n, (double)clip_tris[h] / n, (unsigned long)clip_sent[h],
               (double)clip_cut[h] / n, (unsigned long)clip_scene[h], ok);
        (void)ok; (void)n;
    }
    const double n = clip_calls[1] ? (double)clip_calls[1] : 1.0;
    debugf("T3D_SHADOW_COST,auto_crossing,calls=%lu,us_per_call=%.1f,net_us=%.1f,tris_per_call=%.1f,ok=%d\n",
           (unsigned long)clip_calls[1], (double)TICKS_TO_US(clip_ticks[1]) / n, (double)TICKS_TO_US(clip_ticks[1]) / n,
           (double)clip_tris[1] / n, clip_calls[1] > 0 && clip_sent[1] == clip_calls[1] && clip_tris[1] > 0);
    (void)n;
}

// The shadow on the slope where it must be: the lantern on the ramp finds the
// ramp under it in the scene's world, and its blob's corners lie on the
// ramp's surface (lifted along its normal), centred under the lantern; the
// lantern on the floor finds no ground there (the floor plane, shadow.h's
// blob). And the draws happened (after the cost step): the blobs in the
// ramp's plane drew 2 triangles a call, given the ground or finding it, every
// found one a blob in the ramp's plane, and the projection onto the ramp's
// level drew some
static void ground_row(void) {
    const ExampleWorld *w = example_world();
    const SceneObject *o = scene_get_object(example_scene_get(), w->ramp_lantern);
    const ShadowGroundConfig *cfg = w->ground;
    ShadowGround g = {0};
    const bool found = o && shadow_ground_world(cfg->ctx, cfg->mask, o->position.x, o->position.z,
                                                o->position.y + cfg->reach, &g);
    float field_y = 0.0f;
    const bool on_field = o && heightfield_height(w->ramp, o->position.x, o->position.z, &field_y);
    vec3_t q[4] = {0};
    bool quad = false, on_surface = true;
    float cx = 0.0f, cz = 0.0f;
    if (found) {
        const float sx = fabsf(o->scale.x), sz = fabsf(o->scale.z);
        const float half = shadow_blob_half(scene_view_light()->shadow.blob_radius,
                                            o->mesh->bound_radius * (sx > sz ? sx : sz), SHADOW_BLOB_REFERENCE_BOUND);
        quad = shadow_ground_quad(&g, o->position.x, o->position.z, half, cfg->lift, q);
        vec3_t n = {0.0f, 1.0f, 0.0f};
        shadow_ground_unit_normal(&g, &n);
        for (int k = 0; k < 4 && quad; k++) {
            float y = 0.0f;
            on_surface &= heightfield_height(w->ramp, q[k].x - cfg->lift * n.x, q[k].z - cfg->lift * n.z, &y) &&
                          fabsf(q[k].y - cfg->lift * n.y - y) < GROUND_EPS;
            cx += 0.25f * q[k].x;
            cz += 0.25f * q[k].z;
        }
        cx -= cfg->lift * n.x;
        cz -= cfg->lift * n.z;
    }
    ShadowGround floor_g;
    const bool floor_found = shadow_ground_world(cfg->ctx, cfg->mask, 150.0f, -90.0f, FLOOR_Y + cfg->reach, &floor_g);
    // ... and the draws happened (the cost step ran before this row): the blobs
    // in the ramp's plane drew 2 triangles a call, given the ground or finding
    // it, every found ground the ramp's, and the projection onto the ramp's
    // level drew some
    const bool drew = cost_drew(COST_BLOB_GROUND) && cost_drew(COST_GROUNDED) && cost_drew(COST_PROJ_PLANE) &&
                      grounded_off == 0;
    const bool ok = found && on_field && fabsf(g.point.y - field_y) < GROUND_EPS && quad && on_surface && o &&
                    fabsf(cx - o->position.x) < GROUND_EPS && fabsf(cz - o->position.z) < GROUND_EPS && !floor_found &&
                    drew;
    debugf("T3D_SHADOW_GROUND,found=%d,ground_y=%.2f,field_y=%.2f,normal=%.3f/%.3f/%.3f,centre_dx=%.3f,centre_dz=%.3f,"
           "corners_on_surface=%d,floor_lantern_ground=%d,blob_ground_tris=%lu/%lu,grounded_tris=%lu/%lu,"
           "projected_plane_tris=%lu,grounded_off_field=%lu,ok=%d\n", found, (double)g.point.y, (double)field_y,
           (double)g.normal.x, (double)g.normal.y, (double)g.normal.z, (double)(o ? cx - o->position.x : 0.0f),
           (double)(o ? cz - o->position.z : 0.0f), on_surface && quad, floor_found,
           (unsigned long)cost_tris[COST_BLOB_GROUND], (unsigned long)cost_calls[COST_BLOB_GROUND],
           (unsigned long)cost_tris[COST_GROUNDED], (unsigned long)cost_calls[COST_GROUNDED],
           (unsigned long)cost_tris[COST_PROJ_PLANE], (unsigned long)grounded_off, ok);
}

// The units rule: the proxy (a runtime mesh exported with --scale 64) lies
// inside the lantern's box with the same footprint
static void proxy_row(void) {
    const Mesh *p = example_lantern_proxy();
    const Model *m = example_lantern();
    float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
    const MeshDraw *d = p->draw;
    for (int i = 0; d && i < d->vertex_count; i++) {
        for (int k = 0; k < 3; k++) {
            const float v = d->vertices[i].position[k];
            lo[k] = v < lo[k] ? v : lo[k];
            hi[k] = v > hi[k] ? v : hi[k];
        }
    }
    bool ok = d && d->vertex_count > 0;
    for (int k = 0; k < 3 && ok; k++) {
        ok = lo[k] >= m->bounds.min[k] - 0.5f && hi[k] <= m->bounds.max[k] + 0.5f;     // inside the model's box
        if (k != 1) ok = ok && fabsf(lo[k] - m->bounds.min[k]) < 0.5f && fabsf(hi[k] - m->bounds.max[k]) < 0.5f;
    }
    // ... and the lantern's projected shadow drew triangles in the last frame
    const int drawn = example_world()->lantern_shadow_tris;
    ok = ok && drawn > 0;
    debugf("T3D_PROXY,proxy=%.1f..%.1f/%.1f..%.1f/%.1f..%.1f,model=%.1f..%.1f/%.1f..%.1f/%.1f..%.1f,"
           "shadow_tris=%d,ok=%d\n", (double)lo[0], (double)hi[0], (double)lo[1], (double)hi[1], (double)lo[2],
           (double)hi[2], (double)m->bounds.min[0], (double)m->bounds.max[0], (double)m->bounds.min[1],
           (double)m->bounds.max[1], (double)m->bounds.min[2], (double)m->bounds.max[2], drawn, ok);
}

// The gate: its col_ parts hidden (one part drawn), two colliders from them;
// the ball met the posts and never got past their inner faces; a query at a
// post meets it, one in the opening does not, where the box of the whole gate
// would; the costs of the queries involved
static void gate_rows(void) {
    Scene *scene = example_scene_get();
    const ExampleWorld *w = example_world();
    const Model *gate = w->gate;
    ModelBox posts[2];
    int found = 0;
    for (int p = model_part_next(gate, "col_", 0); p >= 0 && found < 2; p = model_part_next(gate, "col_", p + 1))
        model_part_box(gate, p, &posts[found++]);
    const float gx = w->gate_world->m[3][0], gy = w->gate_world->m[3][1], gz = w->gate_world->m[3][2];
    const float inner_l = gx + (found == 2 ? (posts[0].max[0] < posts[1].max[0] ? posts[0].max[0] : posts[1].max[0]) : 0.0f);
    const float inner_r = gx + (found == 2 ? (posts[0].min[0] > posts[1].min[0] ? posts[0].min[0] : posts[1].min[0]) : 0.0f);
    const float r = 10.0f;          // the ball's radius (example_world.c)
    int hits[2];
    const vec3_t at_post = {inner_r - r + 0.5f, gy + r, gz}, in_opening = {gx, gy + r, gz};
    const int must = collision_overlap_sphere(&scene->collision, at_post, r, w->gate_layer, hits, 2);
    const int must_not = collision_overlap_sphere(&scene->collision, in_opening, r, w->gate_layer, hits, 2);
    const ModelBox *whole = &gate->bounds;
    const bool whole_holds = in_opening.x >= gx + whole->min[0] && in_opening.x <= gx + whole->max[0];
    const bool range = w->ball_x_min >= inner_l + r - 0.5f && w->ball_x_max <= inner_r - r + 0.5f;
    const bool ok = gate->parts == 1 && w->gate_hidden == 2 && w->gate_colliders == 2 && found == 2 &&
                    w->contacts > 0 && range && must == 1 && must_not == 0 && whole_holds;
    debugf("T3D_GATE,drawn_parts=%u,hidden=%d,colliders=%d,tris=%lu,contacts=%d,ball_x=%.1f..%.1f,posts_inner=%.1f..%.1f,"
           "at_post=%d,in_opening=%d,whole_box_holds_opening=%d,ok=%d\n", gate->parts, w->gate_hidden,
           w->gate_colliders, (unsigned long)gate->triangles, w->contacts, (double)w->ball_x_min,
           (double)w->ball_x_max, (double)inner_l, (double)inner_r, must, must_not, whole_holds, ok);
    // What a query costs: the ball's overlap test against the gate's layer, the
    // shadows' ground query on the ramp, the gate's colliders added to a world
    uint32_t t0 = TICKS_READ();
    int n = 0;
    for (int q = 0; q < QUERIES; q++)
        n += collision_overlap_sphere(&scene->collision, at_post, r, w->gate_layer, hits, 2);
    const double overlap_us = (double)TICKS_TO_US(TICKS_DISTANCE(t0, TICKS_READ())) / QUERIES;
    const SceneObject *o = scene_get_object(scene, w->ramp_lantern);
    ShadowGround g;
    t0 = TICKS_READ();
    for (int q = 0; q < QUERIES && o; q++)
        n += shadow_ground_world(&scene->collision, COLLISION_LAYER_ENV, o->position.x, o->position.z,
                                 o->position.y + w->ground->reach, &g);
    const double ground_us = (double)TICKS_TO_US(TICKS_DISTANCE(t0, TICKS_READ())) / QUERIES;
    static CollisionWorld scratch;  // 5 KB: static, not on the stack
    collision_world_init(&scratch);
    int handles[2];
    t0 = TICKS_READ();
    const int added = model_colliders_add(&scratch, gate, w->gate_world, &MODEL_COLLIDER_DEF(.prefix = "col_"), handles, 2);
    const double add_us = (double)TICKS_TO_US(TICKS_DISTANCE(t0, TICKS_READ()));
    debugf("T3D_QUERY,overlap_us=%.1f,ground_us=%.1f,colliders_add_us=%.1f,added=%d,colliders_in_world=%d,n=%d\n",
           overlap_us, ground_us, add_us, added, scene->collision.count, n);
}

// A scene object that draws a model and moves: its collider from its model
// (a sphere: it turns), attached, moved with it by the scene
static int mover_handle;
static vec3_t mover_from, mover_centre0;

static void mover_start(void) {
    Scene *scene = example_scene_get();
    const int idx = example_world()->ramp_lantern;
    SceneObject *o = scene_get_object(scene, idx);
    // The default def (static) on purpose: an attached collider is never static
    mover_handle = o ? model_object_collider(scene, idx, &MODEL_COLLIDER_DEF(.shape = MODEL_COLLIDER_SPHERE,
                                                                          .layer = 1 << 5)) : -1;
    if (mover_handle < 0) return;
    mover_from = o->position;
    mover_centre0 = scene->collision.colliders[mover_handle].shape.sphere.center;
    o->position.x += MOVER_SHIFT;   // the scene moves the collider at its next update
}

static void mover_end(void) {
    Scene *scene = example_scene_get();
    const int idx = example_world()->ramp_lantern;
    SceneObject *o = scene_get_object(scene, idx);
    const Collider *c = mover_handle >= 0 ? &scene->collision.colliders[mover_handle] : NULL;
    const bool followed = c && c->active && c->type == COLLIDER_SPHERE &&
                          fabsf(c->shape.sphere.center.x - (mover_centre0.x + MOVER_SHIFT)) < 0.01f &&
                          fabsf(c->shape.sphere.center.y - mover_centre0.y) < 0.01f;
    const bool attached = o && o->collider_handle == mover_handle;
    const bool moving = c && !c->is_static;
    debugf("T3D_MOVER,handle=%d,attached=%d,static=%d,centre_from=%.1f,centre_now=%.1f,radius=%.1f,followed=%d,ok=%d\n",
           mover_handle, attached, c ? c->is_static : -1, (double)mover_centre0.x,
           (double)(c ? c->shape.sphere.center.x : 0.0f), (double)(c ? c->shape.sphere.radius : 0.0f), followed,
           mover_handle >= 0 && attached && followed && moving);
    if (o) {
        scene_object_set_collider(scene, idx, -1);      // removed with it
        o->position = mover_from;
    }
}

// Where a view's CPU time goes: the profiler's slots (debug builds have it on
// by default), the frame before each, summed over a window and averaged:
// the shadow pass (shadows_us), mesh_draw()'s work (mesh_us: cull, light,
// triangles: the pillar, the ball, the ramp), the floor, the scene objects'
// draw (objects_us: the model objects' callbacks and the CPU-path meshes)
enum { PROF_WINDOW_SKIP = 30 };     // frames after a change of view left out (the camera, the levels)
static uint64_t prof_sum[5];
static uint32_t prof_frames;

static void prof_reset(void) {
    memset(prof_sum, 0, sizeof(prof_sum));
    prof_frames = 0;
}

static void prof_add(void) {
    if (step_frames <= PROF_WINDOW_SKIP) return;
    const ProfilerFrame *pf = profiler_get();
    const uint32_t mesh = pf->last_us[PROF_MESH_CULL] + pf->last_us[PROF_MESH_LIGHT] + pf->last_us[PROF_MESH_TRIS];
    const uint32_t v[5] = {pf->last_us[PROF_SHADOWS], mesh, pf->last_us[PROF_FLOOR], pf->last_us[PROF_OBJECTS],
                           pf->last_us[PROF_DRAW]};
    for (int i = 0; i < 5; i++) prof_sum[i] += v[i];
    prof_frames++;
}

static void prof_row(const char *view_name, const char *mode) {
    const double n = prof_frames ? (double)prof_frames : 1.0;
    debugf("T3D_PROFILE,%s,%s,frames=%lu,shadows_us=%.0f,mesh_us=%.0f,floor_us=%.0f,objects_us=%.0f,draw_us=%.0f,"
           "cpu_ms=%.2f\n", view_name, mode, (unsigned long)prof_frames, (double)prof_sum[0] / n,
           (double)prof_sum[1] / n, (double)prof_sum[2] / n, (double)prof_sum[3] / n, (double)prof_sum[4] / n,
           (double)profiler_cpu_ms());
    prof_reset();
}

// The ramp mesh's geometry block (mesh.h: a block over the 2,560-byte colour
// window runs onto the vertex cache's colours) and the shadow proxy's
// A finalized mesh's geometry block: from its draw header to the end of its
// indices, the last thing in it (mesh.h); 0 for an empty mesh
static size_t block_bytes(const Mesh *m) {
    return m->draw ? (size_t)((const char *)(m->draw->indices + m->index_count) - (const char *)m->draw) : 0;
}

static void blocks_row(void) {
    const ExampleWorld *w = example_world();
    debugf("T3D_BLOCKS,ramp=%lu,ramp_tris=%d,ramp_verts=%d,proxy=%lu,box=%lu,window=%d\n",
           (unsigned long)block_bytes(w->ramp_mesh), w->ramp_mesh->index_count / 3, w->ramp_mesh->vertex_count,
           (unsigned long)block_bytes(example_lantern_proxy()), (unsigned long)block_bytes(w->lantern_box),
           ENGINE_GEOMETRY_COLOUR_HI - ENGINE_GEOMETRY_COLOUR_LO);
}

static void view(int v, int shadow_choice) {
    settings_set_choice(OPT_VIEW, v);                   // applied by the scene's update
    settings_set_choice(OPT_SHADOWS, shadow_choice);    // 0 Blob, 1 Projected, 2 Off (main.c)
}

// The blended styles' stops (STEP_STYLES): stop k shows style 1 + k / 2,
// blobs for even k, projections for odd
static int style_stop;
static int style_of_stop(void) { return SHADOW_STYLE_BLEND + style_stop / 2; }
static const char *style_name(void) {
    static const char *const names[SHADOW_STYLE_COUNT] = {"hard", "blended", "once", "soft", "faded"};
    return names[style_of_stop()];
}
static void style_view(void) {
    settings_set_choice(OPT_SHADOW_STYLE, style_of_stop());
    view(VIEW_SHADOWS, style_stop & 1);
    prof_reset();
    debugf("T3D_STYLE,%s,%s,t=%.1f\n", style_name(), style_stop & 1 ? "projected" : "blob", (double)elapsed);
}

static void tour_frame(void) {
    step_frames++;
    switch (step) {
    case STEP_WAIT:                     // after the first row: the picture, then the loads
        prof_add();                     // the overview's profile
        if (elapsed < ROW_PERIOD_S) return;
        remote_screenshot("t3d_example");  // the picture on screen, to the PC (an SC64 only)
        prof_row("overview", "blob");
        blocks_row();
        heap0 = heap_used();
        break;
    case STEP_LOADS:                    // one load and free a frame (update code: outside the recording)
        loaded_ok += model_load(&probe, EXAMPLE_LANTERN_PATH);
        model_free(&probe);
        if (++loads < LOADS) return;
        break;
    case STEP_FREED:                    // what the frees handed to the RDP-deferred calls is back
        if (step_frames < FREE_FRAMES) return;
        debugf("T3D_MODELS,loads=%d,ok=%d,heap_before=%d,heap_after=%d,heap_delta=%d\n", loads, loaded_ok, heap0,
               heap_used(), heap_used() - heap0);
        {
            // The pane: its parts, their boxes and kinds, what may scroll
            const int h0 = heap_used();
            const uint32_t t0 = TICKS_READ();
            model_load(&probe, EXAMPLE_PANE_PATH);
            const uint32_t us = (uint32_t)TICKS_TO_US(TICKS_DISTANCE(t0, TICKS_READ()));
            debugf("T3D_PANE,parts=%u,translucent=%u,materials=%u,textures=%u,tris=%lu,verts=%lu,file=%lu,"
                   "load_us=%lu,heap=%d,box=%.0f..%.0f/%.0f..%.0f/%.0f..%.0f\n", probe.parts,
                   probe.translucent_parts, probe.materials, probe.textures, (unsigned long)probe.triangles,
                   (unsigned long)probe.vertices, (unsigned long)probe.file_bytes, (unsigned long)us,
                   heap_used() - h0, (double)probe.bounds.min[0], (double)probe.bounds.max[0],
                   (double)probe.bounds.min[1], (double)probe.bounds.max[1], (double)probe.bounds.min[2],
                   (double)probe.bounds.max[2]);
            for (int i = 0; i < probe.parts; i++) {
                ModelBox b;
                model_part_bounds(&probe, i, &b);
                debugf("T3D_PART,%d,%s,translucent=%d,box=%.0f..%.0f/%.0f..%.0f/%.0f..%.0f\n", i,
                       model_part_name(&probe, i), model_part_translucent(&probe, i), (double)b.min[0],
                       (double)b.max[0], (double)b.min[1], (double)b.max[1], (double)b.min[2], (double)b.max[2]);
            }
            const int water = model_material_find(&probe, "pane_water");
            debugf("T3D_SCROLL,water=%d,ok=%d,stone=%d,none=%d,bad_index=%d\n", water,
                   model_set_scroll(&probe, water, 6.0f, -3.0f),
                   model_set_scroll(&probe, model_material_find(&probe, "pane_stone"), 1.0f, 0.0f),
                   model_material_find(&probe, "no_such_material"), model_set_scroll(&probe, 99, 1.0f, 0.0f));
            model_free(&probe);
            const bool ok = model_load(&probe, MISSING_PATH);
            debugf("T3D_MISSING,path=%s,loaded=%d,empty=%d\n", MISSING_PATH, ok, probe.data == NULL);
        }
        break;
    case STEP_MISSING:                  // drawn as nothing for a second (example_check_draw)
        if (step_frames < 60) return;
        model_free(&probe);             // empty: nothing to free
        row("missing");
        // The pane again, its stone scrolled, for scroll_draw(); the effect
        // clock held at 0 under a red background, then at SCROLL_LATER_S under
        // a green one (which is which in a picture taken by time)
        model_load(&probe, EXAMPLE_PANE_PATH);
        model_set_scroll(&probe, model_material_find(&probe, "pane_stone"), SCROLL_RATE_S, SCROLL_RATE_T);
        bg_saved = example_scene_get()->bg_color;
        example_scene_get()->bg_color = SCROLL_BG_0;
        material_fx_time_pause(true);
        material_fx_time_set(0);
        debugf("T3D_SCROLL_CLOCK,red=0,green=%.1f,rate=%.1f/%.1f\n", SCROLL_LATER_S, (double)SCROLL_RATE_S,
               (double)SCROLL_RATE_T);
        break;
    case STEP_SCROLL:
        if (step_frames == SCROLL_FRAMES / 4) remote_screenshot("t3d_scroll_0");
        if (step_frames == SCROLL_FRAMES / 2) {
            example_scene_get()->bg_color = SCROLL_BG_1;
            material_fx_time_set((uint64_t)(SCROLL_LATER_S * (double)MATERIAL_FX_TIME_ONE));
        }
        if (step_frames == 3 * SCROLL_FRAMES / 4) remote_screenshot("t3d_scroll_1");
        if (step_frames < SCROLL_FRAMES) return;
        model_free(&probe);
        material_fx_time_pause(false);
        example_scene_get()->bg_color = bg_saved;
        fog_on();
        debugf("T3D_BRIDGE,fog,near=%.0f,far=%.0f\n", (double)FOG_NEAR, (double)FOG_FAR);
        break;
    case STEP_FOG:
        if (step_frames == BRIDGE_FRAMES / 2) remote_screenshot("t3d_fog");
        if (step_frames < BRIDGE_FRAMES) return;
        bridges_off();
        point_on();
        debugf("T3D_BRIDGE,point,radius=220,intensity=1.5\n");
        break;
    case STEP_POINT:
        if (step_frames == BRIDGE_FRAMES / 2) remote_screenshot("t3d_point");
        if (step_frames < BRIDGE_FRAMES) return;
        bridges_off();
        row("bridges");
        calib_build();
        debugf("T3D_CALIB,size=%.0f,d=%.0f/%.0f/%.0f/%.0f,expect=%.3f/%.3f/%.3f/%.3f\n", (double)CALIB_SIZE,
               (double)calib_d[0], (double)calib_d[1], (double)calib_d[2], (double)calib_d[3],
               (double)(CALIB_SIZE * CALIB_SIZE / (4.0f * calib_d[0] * calib_d[0])),
               (double)(CALIB_SIZE * CALIB_SIZE / (4.0f * calib_d[1] * calib_d[1])),
               (double)(CALIB_SIZE * CALIB_SIZE / (4.0f * calib_d[2] * calib_d[2])),
               (double)(CALIB_SIZE * CALIB_SIZE / (4.0f * calib_d[3] * calib_d[3])));
        break;
    case STEP_CALIB:
        if (step_frames == BRIDGE_FRAMES / 2) remote_screenshot("t3d_calib");
        if (step_frames < BRIDGE_FRAMES) return;
        if (calib_quad) engine_call_after_rdp(free_quad, calib_quad);
        calib_quad = NULL;
        break;
    case STEP_TABLE:                    // built once the quad's deferred free is done (the heap's
                                        // figure before it), drawn ordered, then in table order
        if (step_frames < FREE_FRAMES) return;
        if (step_frames == FREE_FRAMES) table_build();      // drawn from this frame on (example_check_draw)
        table_turn();
        if (step_frames == FREE_FRAMES + TABLE_FRAMES / 2) remote_screenshot("t3d_table");
        if (step_frames == FREE_FRAMES + TABLE_FRAMES) {
            table_row("ordered");
            table.order = false;
        }
        if (step_frames < FREE_FRAMES + 2 * TABLE_FRAMES) return;
        table_row("table_order");
        model_instances_free(&table);
        short_build();                  // drawn from the next frame on
        break;
    case STEP_SHORT:
        if (step_frames < SHORT_FRAMES) return;
        short_row();
        table_free();
        break;
    case STEP_TABLE_FREE:               // what went to the RDP-deferred calls is back
        if (step_frames < FREE_FRAMES) return;
        debugf("T3D_TABLE_FREE,heap_before=%d,heap_after=%d,heap_delta=%d\n", heap0, heap_used(), heap_used() - heap0);
        view(VIEW_SHADOWS, 0);          // blobs: on the floor, and in the ramp's slope
        prof_reset();
        debugf("T3D_SHADOW,view=shadows,mode=blob,t=%.1f\n", (double)elapsed);
        break;
    case STEP_SHADOW_BLOB:
        prof_add();
        if (step_frames == VIEW_FRAMES / 2) remote_screenshot("t3d_shadow_blob");
        if (step_frames < VIEW_FRAMES) return;
        prof_row("shadows", "blob");
        proxy_row();
        measuring = true;               // example_check_shadows() from the next frame's draw on
        debugf("T3D_SHADOW,cost,casters=%d,frames=%d,t=%.1f\n", COST_N, COST_FRAMES, (double)elapsed);
        break;
    case STEP_SHADOW_COST:
        if (step_frames < COST_FRAMES) return;
        measuring = false;
        cost_rows();
        ground_row();                   // its ok needs the cost step's draws
        view(VIEW_SHADOWS, 1);          // projected: the proxies, the slope lantern's box at the ground's level
        prof_reset();
        debugf("T3D_SHADOW,view=shadows,mode=projected,t=%.1f\n", (double)elapsed);
        break;
    case STEP_SHADOW_PROJECTED:
        prof_add();
        if (step_frames == VIEW_FRAMES / 2) remote_screenshot("t3d_shadow_projected");
        if (step_frames < VIEW_FRAMES) return;
        prof_row("shadows", "projected");
        style_stop = 0;
        style_view();
        break;
    case STEP_STYLES:                   // each blended style with blobs, then with projections
        prof_add();
        if (step_frames == 2 * STYLE_FRAMES / 3) {
            char name[40];
            snprintf(name, sizeof(name), "t3d_style_%s_%s", style_name(), style_stop & 1 ? "projected" : "blob");
            remote_screenshot(name);
        }
        if (step_frames < STYLE_FRAMES) return;
        prof_row(style_name(), style_stop & 1 ? "projected" : "blob");
        if (++style_stop < STYLE_STOPS) {
            style_view();
            step_frames = 0;
            return;
        }
        clip_stop_begin();              // SH2: a long shadow under the camera
        break;
    case STEP_CLIP:                     // the pinned call, then the auto call: a picture of each
        if (step_frames == 2 * CLIP_FRAMES / 3) remote_screenshot("t3d_clip_pinned");
        if (step_frames == CLIP_FRAMES) {
            clip_half = 1;
            debugf("T3D_CLIP,auto,t=%.1f\n", (double)elapsed);
        }
        if (step_frames == CLIP_FRAMES + 2 * CLIP_FRAMES / 3) remote_screenshot("t3d_clip_auto");
        if (step_frames < 2 * CLIP_FRAMES) return;
        clip_rows();
        clip_half = -1;
        settings_set_choice(OPT_SHADOW_STYLE, SHADOW_STYLE_HARD);
        view(VIEW_GATE, 0);
        debugf("T3D_SHADOW,view=gate,mode=blob,t=%.1f\n", (double)elapsed);
        break;
    case STEP_GATE:                     // the ball between the posts all along
        prof_add();
        if (step_frames == VIEW_FRAMES / 2) remote_screenshot("t3d_gate");
        if (step_frames < VIEW_FRAMES) return;
        prof_row("gate", "blob");
        gate_rows();
        mover_start();
        break;
    case STEP_MOVER:                    // the scene's update has moved the collider with its object
        if (step_frames < 2) return;
        mover_end();
        view(VIEW_OVERVIEW, 0);
        testbed_request_reset_soak();
        break;
    case STEP_SOAK:                     // testbed.c logs SOAK,...,delta=; then a second soak: what
                                        // comes once (the allocator settling) is not in its delta
        if (step_frames < 2 || testbed_busy()) return;
        testbed_request_reset_soak();
        break;
    case STEP_SOAK2:                    // then the validator, in the shadows' view
        if (step_frames < 2 || testbed_busy()) return;
        debug_menu_set_item(DBG_ITEM_RDP_CHECK, 1);      // started at the next frame boundary
        view(VIEW_SHADOWS, 0);
        debugf("T3D_VALIDATOR,plain\n");
        break;
    case STEP_VALIDATOR:                // a third as the scene is, a third fogged, a third with the
                                        // light and projected shadows
        if (step_frames == STEP_FRAMES / 3) {
            fog_on();
            debugf("T3D_VALIDATOR,fog\n");
        }
        if (step_frames == 2 * STEP_FRAMES / 3) {
            bridges_off();
            point_on();
            view(VIEW_SHADOWS, 1);
            debugf("T3D_VALIDATOR,point_projected\n");
        }
        if (step_frames < STEP_FRAMES) return;
        bridges_off();
        settings_set_choice(OPT_SHADOW_STYLE, SHADOW_STYLE_BLEND);
        view(VIEW_SHADOWS, 0);
        debugf("T3D_VALIDATOR,blended_blob\n");
        break;
    case STEP_VALIDATOR_STYLES:         // the blended styles: blobs, projections once per pixel, soft blobs
        if (step_frames == STEP_FRAMES / 3) {
            settings_set_choice(OPT_SHADOW_STYLE, SHADOW_STYLE_ONCE);
            view(VIEW_SHADOWS, 1);
            debugf("T3D_VALIDATOR,once_projected\n");
        }
        if (step_frames == 2 * STEP_FRAMES / 3) {
            settings_set_choice(OPT_SHADOW_STYLE, SHADOW_STYLE_SOFT);
            view(VIEW_SHADOWS, 0);
            debugf("T3D_VALIDATOR,soft_blob\n");
        }
        if (step_frames < STEP_FRAMES) return;
        clip_stop_begin();              // then SH2's clip stop: the pinned call, then the clipped one
        debugf("T3D_VALIDATOR,clip\n");
        break;
    case STEP_VALIDATOR_CLIP:
        if (step_frames == STEP_FRAMES / 3) clip_half = 1;
        if (step_frames < 2 * STEP_FRAMES / 3) return;
        clip_half = -1;
        settings_set_choice(OPT_SHADOW_STYLE, SHADOW_STYLE_HARD);
        view(VIEW_OVERVIEW, 0);
        debug_menu_set_item(DBG_ITEM_RDP_CHECK, 0);
        row("validator");
        break;
    case STEP_SETTLE:                   // the frame statistics without the validator's tearing (D18)
        if (step_frames < STEP_FRAMES) return;
        row("end");
        debugf("T3D_EXAMPLE,END\n");
        break;
    default:
        return;
    }
    step++;
    step_frames = 0;
}
#else
void example_check_draw(void) {}
void example_check_shadows(void) {}
#endif

void example_check_frame(float dt) {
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
void example_check_frame(float dt) { (void)dt; }
void example_check_draw(void) {}
void example_check_shadows(void) {}
#endif

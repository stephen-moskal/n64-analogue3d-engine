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
//   - two Reset Soaks (debug/testbed.h: ten scene resets each, a SOAK row
//     with the heap's difference: what comes once, the allocator settling,
//     shows only in the first), 300 frames with the RDP validator on (its findings
//     are libdragon's lines in the log): 100 as the scene is, 100 with the
//     fog, 100 with the point light (T3D_VALIDATOR rows say which began);
//     300 frames without it, and T3D_EXAMPLE,END.

#include "example.h"
#include "debug/engine_debug.h"

#if ENGINE_DEBUG
#include "engine/engine.h"
#include "debug/debug_menu.h"
#include "debug/frametime.h"
#include "debug/remote.h"
#include "debug/testbed.h"
#include "render/atmosphere.h"
#include "render/floor.h"
#include "render/material_fx.h"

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
enum { STEP_WAIT, STEP_LOADS, STEP_FREED, STEP_MISSING, STEP_SCROLL, STEP_FOG, STEP_POINT, STEP_CALIB,
       STEP_SOAK, STEP_SOAK2, STEP_VALIDATOR, STEP_SETTLE, STEP_DONE };
static int step, step_frames, loads, heap0, loaded_ok;
static Model probe;                 // the checks' model: the lantern, or empty after the missing file
static color_t bg_saved;
static T3DVertPacked *calib_quad;   // uncached: the RSP reads it at every draw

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

static void tour_frame(void) {
    step_frames++;
    switch (step) {
    case STEP_WAIT:                     // after the first row: the picture, then the loads
        if (elapsed < ROW_PERIOD_S) return;
        remote_screenshot("t3d_example");  // the picture on screen, to the PC (an SC64 only)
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
        testbed_request_reset_soak();
        break;
    case STEP_SOAK:                     // testbed.c logs SOAK,...,delta=; then a second soak: what
                                        // comes once (the allocator settling) is not in its delta
        if (step_frames < 2 || testbed_busy()) return;
        testbed_request_reset_soak();
        break;
    case STEP_SOAK2:                    // then the validator
        if (step_frames < 2 || testbed_busy()) return;
        debug_menu_set_item(DBG_ITEM_RDP_CHECK, 1);      // started at the next frame boundary
        debugf("T3D_VALIDATOR,plain\n");
        break;
    case STEP_VALIDATOR:                // a third as the scene is, a third fogged, a third with the light
        if (step_frames == STEP_FRAMES / 3) {
            fog_on();
            debugf("T3D_VALIDATOR,fog\n");
        }
        if (step_frames == 2 * STEP_FRAMES / 3) {
            bridges_off();
            point_on();
            debugf("T3D_VALIDATOR,point\n");
        }
        if (step_frames < STEP_FRAMES) return;
        bridges_off();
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
#endif

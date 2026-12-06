// The Tiny3D module (model.h, docs/MODELS.md, docs/RENDER_PATHS.md): Tiny3D's
// start, the pass with its camera, light and fog bridges, the per-frame
// matrix ring, the statistics. Models are model_file.c, scene objects
// model_object.c. Cold code: a pass costs a few hundred commands' worth of
// CPU, once or twice a frame; nothing here is pinned (ROADMAP_v2 §8.3:
// whether model code is ever pinned is T5a's decision).

// For size, not speed: the module is cold code (a few calls per pass and
// model), and -Os keeps it within its static-RAM budget (docs/MODELS.md,
// "Costs": about 9 KB of code against 12 KB at -O2). Its functions lose the
// 32-byte alignment libdragon's backtrace uses as a last hint for a leaf
// function without symbols (debug builds have the symbol table)
#include "model_internal.h"
#include "model_ring.h"
#include "../engine/engine.h"
#include "../engine/frame_queue.h"
#include "../render/atmosphere.h"
#include "../render/tmem.h"
#include "../debug/engine_debug.h"
#include <malloc.h>
#include <string.h>

// What a viewport keeps per camera attach: the projection and the view
#define VIEW_MATRICES 2
// The sun is left out below this squared length of its direction: Tiny3D
// normalises it, and a zero vector would make a NaN its float-to-integer
// conversion traps on
#define SUN_DIR_MIN_LEN2 1e-6f
// The CPU path's smallest fog range (atmosphere.c, fog_calculate_factor)
#define FOG_RANGE_MIN 1.0f

ModelPassState model_pass_state;

static bool         t3d_running;    // t3d_init() ran (once per run)
static T3DMat4FP   *ring_mem;       // MODEL_RING_DEPTH * MODEL_FRAME_MATRICES slots, uncached: the scene's
// The camera. The struct lives for the run: Tiny3D keeps a pointer to the
// viewport it last attached and reads it in t3d_light_*() and the like, so it
// must outlive every scene. Allocated once (16-byte aligned: it holds
// T3DMat4FP members) rather than static, so that a game that links the module
// keeps its .bss where it was (the heap's colour pad follows .bss). Its
// buffered matrices (_matFP) are the scene's, allocated with the ring and
// freed with it
static T3DViewport *vp;
static bool         vp_derived;     // vp's view-projection and frustum are those of its matCamera and matProj
static ModelRing    ring;
static uint16_t     matrices_peak;
static uint32_t     refused, unended;
// The frame the counters are of (model_frame_sync)
static bool         frame_seen;
static uint32_t     frame_serial;
static uintptr_t    frame_fb;
// A failed allocation is tried again at most once a frame: the frame it failed in
static bool         heap_failed;
static uint32_t     failed_serial;
static uintptr_t    failed_fb;

#define RING_BYTES (sizeof(T3DMat4FP) * MODEL_RING_DEPTH * MODEL_FRAME_MATRICES)

// Refusals are normal conditions (a scene with more objects than slots, a
// pass begun at the wrong time): the caller gets its failure value, and
// debug builds name the reason the first time
void model_refuse(int why) {
    static bool logged[MODEL_WHY_COUNT];
    if (why == MODEL_WHY_UNENDED) unended++;
    else if (why != MODEL_WHY_PASS_ALONE) refused++;    // a hint: the object is drawn
    if (why < 0 || why >= MODEL_WHY_COUNT || logged[why]) return;
    logged[why] = true;
    switch (why) {
    case MODEL_WHY_RECORDING:
        ENGINE_LOG("model: Tiny3D cannot start, and models cannot load, while a frame records: call "
                   "model_start() and model_load() in the scene's on_init (logged once)\n");
        break;
    case MODEL_WHY_HEAP:
        ENGINE_LOG("model: no heap for the matrix ring (%u bytes; MODEL_FRAME_MATRICES = %d): nothing drawn, "
                   "tried again next frame (logged once)\n", (unsigned)RING_BYTES, MODEL_FRAME_MATRICES);
        break;
    case MODEL_WHY_SLOTS:
        ENGINE_LOG("model_frame_matrix: this frame has taken all MODEL_FRAME_MATRICES (%d): NULL (logged once)\n",
                   MODEL_FRAME_MATRICES);
        break;
    case MODEL_WHY_PASSES:
        ENGINE_LOG("model_pass_begin: this frame has begun MODEL_PASSES_PER_FRAME (%d) passes: false "
                   "(logged once)\n", MODEL_PASSES_PER_FRAME);
        break;
    case MODEL_WHY_UNENDED:
        ENGINE_LOG("model: a pass was not ended (model_pass_end()): the TMEM owner is reset now, but the CPU "
                   "path drawn after that pass in its frame may have shown Tiny3D's texels (logged once)\n");
        break;
    case MODEL_WHY_NO_PASS:
        ENGINE_LOG("model: a draw or a light call outside a pass (model_pass_begin() ... model_pass_end()): "
                   "ignored (logged once)\n");
        break;
    case MODEL_WHY_PASS_ALONE:
        ENGINE_LOG("model_object_draw: a model object drawn in a pass of its own (after on_draw): call "
                   "model_draw_objects(scene) in the scene's pass to draw them all in one (logged once)\n");
        break;
    }
}

// The frame the caller is in: how many frames the engine had handed to the
// RSP when this one began (the serial counts the frame recording as well, so
// this value is the same in a frame's update and its draw) and its
// framebuffer (which changes every frame, frame queue or not). Read inline:
// engine_frame_serial() and the like would link functions into a game that
// does not otherwise call them (frame_queue.h)
static void frame_id(uint32_t *serial, uintptr_t *fb) {
    *serial = engine_frame_serial_inline() - (engine_frame_recording_inline() ? 1u : 0u);
    *fb = (uintptr_t)engine_framebuffer_inline();
}

// What model_pass_end() does, for a pass the game left open
static __attribute__((noinline)) void end_pass(void) {
    model_pass_state.open = false;
    t3d_tri_sync();         // Tiny3D's last triangles out before rdpq draws again
    tmem_invalidate();      // what it loaded is not what the TMEM owner believes
}

MODEL_HOT void model_frame_sync(void) {
    uint32_t serial;
    uintptr_t fb;
    frame_id(&serial, &fb);
    if (!frame_seen || serial != frame_serial || fb != frame_fb) {
        ModelPassState *p = &model_pass_state;
        p->triangles_last = p->triangles;
        p->vertices_last = p->vertices;
        p->draws_last = p->draws;
        p->triangles = p->vertices = p->draws = 0;
        // The ring still counts the frame that ends here: it turns below
        p->matrices_last = ring_mem ? ring.used : 0;
        p->passes_last = ring_mem ? ring.passes : 0;
        p->frame_pass = false;
        p->frame++;
        frame_seen = true;
        frame_serial = serial;
        frame_fb = fb;
    }
    if (ring_mem && model_ring_frame(&ring, serial, fb) && model_pass_state.open) {
        // The last frame's pass was never ended: its commands are queued as
        // they are; what can still be put right is the TMEM owner's belief
        model_refuse(MODEL_WHY_UNENDED);
        model_pass_state.open = false;
        tmem_invalidate();
    }
}

// Cold: the module's first call of a run or of a scene (kept out of the marked code that calls it)
static __attribute__((noinline)) bool start(void) {
    // Tiny3D registers its RSP overlay, which libdragon refuses while the
    // frame queue records: at the module's first call outside a frame
    if (!t3d_running && !engine_frame_recording_inline()) {
        t3d_init((T3DInitParams){ .matrixStackSize = MODEL_MATRIX_STACK });
        t3d_running = true;
    }
    if (ring_mem) return true;
    uint32_t serial;
    uintptr_t fb;
    frame_id(&serial, &fb);
    if (heap_failed && serial == failed_serial && fb == failed_fb) return false;
    if (!vp) {
        vp = memalign(16, sizeof(*vp));
        if (vp) memset(vp, 0, sizeof(*vp));
    }
    if (vp) ring_mem = malloc_uncached(RING_BYTES);
    if (ring_mem) *vp = t3d_viewport_create_buffered(MODEL_RING_DEPTH * MODEL_PASSES_PER_FRAME);
    vp_derived = false;
    if (!ring_mem || !vp->_matFP) {
        // Nothing of it has reached the RSP: back to the heap at once (the
        // viewport struct is the run's and stays)
        if (ring_mem) free_uncached(ring_mem);
        ring_mem = NULL;
        if (vp) t3d_viewport_destroy(vp);
        heap_failed = true;
        failed_serial = serial;
        failed_fb = fb;
        model_refuse(MODEL_WHY_HEAP);
        return false;
    }
    heap_failed = false;
    model_ring_init(&ring, MODEL_RING_DEPTH, MODEL_FRAME_MATRICES);
    matrices_peak = 0;
    return true;
}

bool model_start(void) {
    if (!start()) return false;
    if (!t3d_running) {
        model_refuse(MODEL_WHY_RECORDING);
        return false;
    }
    return true;
}

static void free_uncached_cb(void *p) { free_uncached(p); }

void model_release(void) {
    if (model_pass_state.open) {
        model_refuse(MODEL_WHY_UNENDED);
        end_pass();
    }
    // Frames still queued may read the ring and the camera's matrices: they
    // go back to the heap once the RDP is past them. The viewport struct
    // stays (Tiny3D points at it) and drops its matrices as
    // t3d_viewport_destroy() would, without freeing them now
    if (ring_mem) engine_call_after_rdp(free_uncached_cb, ring_mem);
    if (vp && vp->_matFP) engine_call_after_rdp(free_uncached_cb, vp->_matFP);
    ring_mem = NULL;
    if (vp) {
        vp->_matFP = NULL;
        vp->_bufferCount = 0;
        vp->_bufferIdx = 0;
    }
}

MODEL_HOT static T3DMat4FP *take(int n) {
    // start() only where it has work: with Tiny3D running and the ring there
    // it returns true at once, and it is cold code a loop should not call
    if ((!ring_mem || !t3d_running) && !start()) return NULL;
    model_frame_sync();
    const int slot = model_ring_take_n(&ring, n);
    if (slot < 0) {
        model_refuse(MODEL_WHY_SLOTS);
        return NULL;
    }
    if (ring.used > matrices_peak) matrices_peak = ring.used;
    return &ring_mem[slot];
}

MODEL_HOT T3DMat4FP *model_frame_matrix(void) { return take(1); }
MODEL_HOT T3DMat4FP *model_frame_matrices(int n) { return take(n); }

// An engine colour (0..1 per channel) times k as Tiny3D's RGBA8
static __attribute__((noinline)) void rgba8(uint8_t out[4], const float rgb[3], float k) {
    for (int c = 0; c < 3; c++) {
        const float v = rgb[c] * k * 255.0f;
        out[c] = (uint8_t)(v > 0.0f ? (v < 255.0f ? v + 0.5f : 255.0f) : 0.0f);
    }
    out[3] = 0xFF;
}

// What set_lights() sets is kept in model_pass_state for model_light_reset()
static __attribute__((noinline)) void set_lights(const LightConfig *light, bool points) {
    ModelPassState *p = &model_pass_state;
    uint8_t *ambient = p->light_ambient, color[4];
    p->light_sun = false;
    p->light_count = 0;
    if (!light) {
        // Tiny3D's microcode has no unlit switch (T3D_FLAG_NO_LIGHT is read
        // nowhere, TINY3D_FINDINGS R4): no light and a white ambient leave
        // the vertex colours as they are
        static const float white[3] = {1.0f, 1.0f, 1.0f};
        rgba8(ambient, white, 1.0f);
        t3d_light_set_ambient(ambient);
        t3d_light_set_count(0);
        return;
    }
    rgba8(ambient, light->ambient, 1.0f);
    t3d_light_set_ambient(ambient);
    int n = 0;
    const float *d = light->direction;
    if (d[0] * d[0] + d[1] * d[1] + d[2] * d[2] >= SUN_DIR_MIN_LEN2) {
        // Both point toward the light; Tiny3D takes the direction into view
        // space with the attached camera, so the viewport comes first. The
        // sun is light 0 (Bench = T3D adds its own lights after it)
        rgba8(p->light_sun_color, light->sun_color, light->sun_intensity);
        const T3DVec3 dir = {{d[0], d[1], d[2]}};
        t3d_light_set_directional(n++, p->light_sun_color, &dir);
        memcpy(p->light_sun_dir, d, sizeof(p->light_sun_dir));
        p->light_sun = true;
    }
    // The point lights, as the CPU path takes them: the first
    // point_light_count, active, with a reach. Each costs the RSP time per
    // vertex (RENDER_PATHS.md, section 3)
    const int count = points ? light->point_light_count : 0;
    for (int i = 0; i < count && i < MAX_POINT_LIGHTS && n < T3D_LIGHTS_MAX; i++) {
        const PointLight *pl = &light->point_lights[i];
        if (!pl->active || !(pl->radius > 0.0f)) continue;
        rgba8(color, pl->color, model_point_color_scale(pl->intensity));
        const T3DVec3 pos = {{pl->position.x, pl->position.y, pl->position.z}};
        t3d_light_set_point(n++, color, &pos, model_point_size(pl->radius, pl->intensity), false);
    }
    t3d_light_set_count(n);
    p->light_count = (uint8_t)n;
}

static const rdpq_dither_t DITHERS[] = {
    [MODEL_DITHER_NONE] = DITHER_NONE_NONE, [MODEL_DITHER_SQUARE] = DITHER_SQUARE_SQUARE,
    [MODEL_DITHER_BAYER] = DITHER_BAYER_BAYER, [MODEL_DITHER_NOISE] = DITHER_NOISE_NOISE,
};
static const rdpq_antialias_t AAS[] = {
    [MODEL_AA_NONE] = AA_NONE, [MODEL_AA_STANDARD] = AA_STANDARD, [MODEL_AA_REDUCED] = AA_REDUCED,
};

bool model_pass_begin(const Camera *cam, const LightConfig *light) {
    return model_pass_begin_ex(cam, light, NULL);
}

bool model_pass_begin_ex(const Camera *cam, const LightConfig *light, const ModelPassOpts *opts) {
    const ModelPassOpts o = opts ? *opts : MODEL_PASS_OPTS_DEFAULT;
    if (!model_start()) return false;
    model_frame_sync();
    if (model_pass_state.open) {
        // The game began a pass without ending the last one in this frame
        model_refuse(MODEL_WHY_UNENDED);
        end_pass();
    }
    if (model_ring_begin_pass(&ring, MODEL_PASSES_PER_FRAME) < 0) {
        model_refuse(MODEL_WHY_PASSES);
        return false;
    }
    const FogConfig *fog = atmosphere_get_fog();
    const bool fogged = o.fog && fog->enabled;

    // The whole RDP mode, then the combiner: Tiny3D sets neither (its
    // t3d_frame_start() leaves the combiner to the caller). The options left
    // at their defaults add no command: the default pass is T1's
    rdpq_mode_begin();
        rdpq_set_mode_standard();
        rdpq_mode_zbuf(true, true);
        rdpq_mode_persp(true);
        rdpq_mode_filter(FILTER_BILINEAR);
        rdpq_mode_combiner(RDPQ_COMBINER_SHADE);
        if (o.antialias != MODEL_AA_NONE && o.antialias < sizeof(AAS) / sizeof(AAS[0]))
            rdpq_mode_antialias(AAS[o.antialias]);
        if (o.dither != MODEL_DITHER_NONE && o.dither < sizeof(DITHERS) / sizeof(DITHERS[0]))
            rdpq_mode_dithering(DITHERS[o.dither]);
        // The CPU path's fog (mesh.c): the blender mixes the fog colour in by
        // the shade alpha, which Tiny3D writes per vertex while its fog is on
        if (fogged) rdpq_mode_fog(RDPQ_FOG_STANDARD);
    rdpq_mode_end();
    if (fogged) rdpq_set_fog_color(fog->color);
    model_pass_state.fog = fogged;

    // The camera bridge: the engine's projection and view as they are. The
    // projection goes in first and by hand: t3d_viewport_set_projection_matrix()
    // derives the frustum from it and the view the viewport holds, and on a
    // fresh viewport (a zero view) that divides 0 by 0, which the FPU traps
    // (TINY3D_FINDINGS R1). set_view_matrix() then derives both from the pair;
    // a second pass with the same camera (the frame's scene_view_camera())
    // keeps what the first derived
    if (!vp_derived || memcmp(&vp->matProj, &cam->proj, sizeof(T3DMat4)) != 0 ||
        memcmp(&vp->matCamera, &cam->view, sizeof(T3DMat4)) != 0) {
        T3DMat4 view;
        memcpy(&vp->matProj, &cam->proj, sizeof(T3DMat4));
        memcpy(&view, &cam->view, sizeof(view));
        t3d_viewport_set_w_normalize(vp, cam->near_plane, cam->far_plane);
        t3d_viewport_set_view_matrix(vp, &view);
        vp_derived = true;
    }
    t3d_viewport_attach(vp);

    set_lights(light, o.point_lights);
    // The fog bridge: Tiny3D's ramp is linear in the clip-space depth, which
    // is linear in the view depth the CPU path's ramp uses (clip.w), so the
    // same near and far give the same fog at the same depth (MODELS.md, "The
    // fog bridge", for where they differ). Set in every pass: a material's or
    // an earlier pass's fog never leaks into this one
    t3d_fog_set_enabled(fogged);
    if (fogged) {
        const float range = fog->far_distance - fog->near_distance;
        t3d_fog_set_range(fog->near_distance,
                          range < FOG_RANGE_MIN ? fog->near_distance + FOG_RANGE_MIN : fog->far_distance);
    }
    const uint32_t cull = o.cull == MODEL_CULL_NONE ? 0
                        : (o.cull == MODEL_CULL_FRONT ? T3D_FLAG_CULL_FRONT : T3D_FLAG_CULL_BACK);
    model_pass_state.drawflags = T3D_FLAG_SHADED | T3D_FLAG_DEPTH | cull;
    t3d_state_set_drawflags((enum T3DDrawFlags)model_pass_state.drawflags);
    model_pass_state.open = true;
    // What a model object's own pass later in the frame repeats (model_object.c)
    model_pass_state.frame_pass = true;
    model_pass_state.frame_unlit = light == NULL;
    model_pass_state.frame_opts = o;
    return true;
}

void model_pass_end(void) {
    if (model_pass_state.open) end_pass();
}

void model_stats(ModelStats *out) {
    model_frame_sync();
    const ModelPassState *p = &model_pass_state;
    *out = (ModelStats){
        .running        = t3d_running,
        .heap_bytes     = ring_mem ? (uint32_t)(sizeof(T3DMat4FP) * MODEL_RING_DEPTH *
                                                (MODEL_FRAME_MATRICES + VIEW_MATRICES * MODEL_PASSES_PER_FRAME)) : 0,
        .matrices       = ring_mem ? ring.used : 0,
        .matrices_last  = p->matrices_last,
        .matrices_peak  = matrices_peak,
        .passes         = ring_mem ? ring.passes : 0,
        .passes_last    = p->passes_last,
        .refused        = refused,
        .unended        = unended,
        .triangles      = p->triangles,
        .vertices       = p->vertices,
        .draws          = p->draws,
        .triangles_last = p->triangles_last,
        .vertices_last  = p->vertices_last,
        .draws_last     = p->draws_last,
    };
}

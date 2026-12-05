// The Tiny3D module (model.h, docs/RENDER_PATHS.md). Cold code: a pass costs
// a few hundred commands' worth of CPU, once or twice a frame; nothing here
// is pinned (ROADMAP_v2 §8.3: whether model code is ever pinned is T5a's
// decision).

#include "model.h"
#include "model_ring.h"
#include "../engine/engine.h"
#include "../engine/frame_queue.h"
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
static ModelRing    ring;
static bool         pass_open;
static uint16_t     matrices_peak;
static uint32_t     refused, unended;
// A failed allocation is tried again at most once a frame: the frame it failed in
static bool         heap_failed;
static uint32_t     failed_serial;
static uintptr_t    failed_fb;

#define RING_BYTES (sizeof(T3DMat4FP) * MODEL_RING_DEPTH * MODEL_FRAME_MATRICES)

// Refusals are normal conditions (a scene with more objects than slots, a
// pass begun at the wrong time): the caller gets its failure value, and
// debug builds name the reason the first time
enum { WHY_RECORDING, WHY_HEAP, WHY_SLOTS, WHY_PASSES, WHY_UNENDED, WHY_COUNT };

static void refuse(int why) {
    static bool logged[WHY_COUNT];
    if (why == WHY_UNENDED) unended++;
    else refused++;
    if (logged[why]) return;
    logged[why] = true;
    switch (why) {
    case WHY_RECORDING:
        ENGINE_LOG("model: Tiny3D cannot start while a frame records: call model_start() in the scene's "
                   "on_init (logged once)\n");
        break;
    case WHY_HEAP:
        ENGINE_LOG("model: no heap for the matrix ring (%u bytes; MODEL_FRAME_MATRICES = %d): nothing drawn, "
                   "tried again next frame (logged once)\n", (unsigned)RING_BYTES, MODEL_FRAME_MATRICES);
        break;
    case WHY_SLOTS:
        ENGINE_LOG("model_frame_matrix: this frame has taken all MODEL_FRAME_MATRICES (%d): NULL (logged once)\n",
                   MODEL_FRAME_MATRICES);
        break;
    case WHY_PASSES:
        ENGINE_LOG("model_pass_begin: this frame has begun MODEL_PASSES_PER_FRAME (%d) passes: false "
                   "(logged once)\n", MODEL_PASSES_PER_FRAME);
        break;
    case WHY_UNENDED:
        ENGINE_LOG("model: a pass was not ended (model_pass_end()): the TMEM owner is reset now, but the CPU "
                   "path drawn after that pass in its frame may have shown Tiny3D's texels (logged once)\n");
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
static void end_pass(void) {
    pass_open = false;
    t3d_tri_sync();         // Tiny3D's last triangles out before rdpq draws again
    tmem_invalidate();      // what it loaded is not what the TMEM owner believes
}

static void ring_sync(void) {
    uint32_t serial;
    uintptr_t fb;
    frame_id(&serial, &fb);
    if (model_ring_frame(&ring, serial, fb) && pass_open) {
        // The last frame's pass was never ended: its commands are queued as
        // they are; what can still be put right is the TMEM owner's belief
        refuse(WHY_UNENDED);
        pass_open = false;
        tmem_invalidate();
    }
}

static bool start(void) {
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
    if (!ring_mem || !vp->_matFP) {
        // Nothing of it has reached the RSP: back to the heap at once (the
        // viewport struct is the run's and stays)
        if (ring_mem) free_uncached(ring_mem);
        ring_mem = NULL;
        if (vp) t3d_viewport_destroy(vp);
        heap_failed = true;
        failed_serial = serial;
        failed_fb = fb;
        refuse(WHY_HEAP);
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
        refuse(WHY_RECORDING);
        return false;
    }
    return true;
}

static void free_uncached_cb(void *p) { free_uncached(p); }

void model_release(void) {
    if (pass_open) {
        refuse(WHY_UNENDED);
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

T3DMat4FP *model_frame_matrix(void) {
    if (!start()) return NULL;
    ring_sync();
    const int slot = model_ring_take(&ring);
    if (slot < 0) {
        refuse(WHY_SLOTS);
        return NULL;
    }
    if (ring.used > matrices_peak) matrices_peak = ring.used;
    return &ring_mem[slot];
}

// An engine colour (0..1 per channel) times k as Tiny3D's RGBA8
static void rgba8(uint8_t out[4], const float rgb[3], float k) {
    for (int c = 0; c < 3; c++) {
        const float v = rgb[c] * k * 255.0f;
        out[c] = (uint8_t)(v > 0.0f ? (v < 255.0f ? v + 0.5f : 255.0f) : 0.0f);
    }
    out[3] = 0xFF;
}

static void set_lights(const LightConfig *light) {
    uint8_t ambient[4], sun[4];
    if (!light) {
        // Tiny3D's microcode has no unlit switch: no light and a white
        // ambient leave the vertex colours as they are
        static const float white[3] = {1.0f, 1.0f, 1.0f};
        rgba8(ambient, white, 1.0f);
        t3d_light_set_ambient(ambient);
        t3d_light_set_count(0);
        return;
    }
    rgba8(ambient, light->ambient, 1.0f);
    t3d_light_set_ambient(ambient);
    const float *d = light->direction;
    if (d[0] * d[0] + d[1] * d[1] + d[2] * d[2] < SUN_DIR_MIN_LEN2) {
        t3d_light_set_count(0);
        return;
    }
    // Both point toward the light; Tiny3D takes the direction into view space
    // with the attached camera, so the viewport comes first
    rgba8(sun, light->sun_color, light->sun_intensity);
    const T3DVec3 dir = {{d[0], d[1], d[2]}};
    t3d_light_set_directional(0, sun, &dir);
    t3d_light_set_count(1);
}

bool model_pass_begin(const Camera *cam, const LightConfig *light) {
    if (!model_start()) return false;
    ring_sync();
    if (pass_open) {
        // The game began a pass without ending the last one in this frame
        refuse(WHY_UNENDED);
        end_pass();
    }
    if (model_ring_begin_pass(&ring, MODEL_PASSES_PER_FRAME) < 0) {
        refuse(WHY_PASSES);
        return false;
    }

    // The whole RDP mode, then the combiner: Tiny3D sets neither (its
    // t3d_frame_start() leaves the combiner to the caller)
    rdpq_mode_begin();
        rdpq_set_mode_standard();
        rdpq_mode_zbuf(true, true);
        rdpq_mode_persp(true);
        rdpq_mode_filter(FILTER_BILINEAR);
        rdpq_mode_combiner(RDPQ_COMBINER_SHADE);
    rdpq_mode_end();

    // The camera bridge: the engine's projection and view as they are. The
    // projection goes in first and by hand: t3d_viewport_set_projection_matrix()
    // derives the frustum from it and the view the viewport holds, and on a
    // fresh viewport (a zero view) that divides 0 by 0, which the FPU traps.
    // set_view_matrix() then derives both from the pair.
    T3DMat4 view;
    memcpy(&vp->matProj, &cam->proj, sizeof(T3DMat4));
    memcpy(&view, &cam->view, sizeof(view));
    t3d_viewport_set_w_normalize(vp, cam->near_plane, cam->far_plane);
    t3d_viewport_set_view_matrix(vp, &view);
    t3d_viewport_attach(vp);

    set_lights(light);
    t3d_state_set_drawflags(T3D_FLAG_SHADED | T3D_FLAG_DEPTH | T3D_FLAG_CULL_BACK);
    pass_open = true;
    return true;
}

void model_pass_end(void) {
    if (pass_open) end_pass();
}

void model_stats(ModelStats *out) {
    *out = (ModelStats){
        .running       = t3d_running,
        .heap_bytes    = ring_mem ? (uint32_t)(sizeof(T3DMat4FP) * MODEL_RING_DEPTH *
                                               (MODEL_FRAME_MATRICES + VIEW_MATRICES * MODEL_PASSES_PER_FRAME)) : 0,
        .matrices      = ring_mem ? ring.used : 0,
        .matrices_peak = matrices_peak,
        .passes        = ring_mem ? ring.passes : 0,
        .refused       = refused,
        .unended       = unended,
    };
}

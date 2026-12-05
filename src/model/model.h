#ifndef MODEL_H
#define MODEL_H

// The Tiny3D module (Phase 4 T1; docs/RENDER_PATHS.md): draws with Tiny3D,
// the engine's second, optional render path, in the same frame as the CPU
// path of render/. Compiled only when a build switches Tiny3D on (make T3D=1,
// or GAME_T3D := 1 in a game's game.mk; ENGINE_T3D is 1 then). PROVISIONAL
// until Phase 4 T4, which adds model files, a scene object that draws one and
// the light and fog bridges: this is what a game needs to draw Tiny3D
// geometry it builds in C, recorded in rspq blocks.
//
// A scene that draws with it (examples/t3d/example_scene.c is the whole of one):
//
//   on_init:    model_start();                  // Tiny3D up: before recording a Tiny3D block
//               block = ... rspq_block_begin(); t3d_*(...); rspq_block_end();
//   on_draw:    if (model_pass_begin(scene_view_camera(), scene_view_light())) {
//                   T3DMat4FP *m = model_frame_matrix();   // this frame's: never reuse one
//                   if (m) { t3d_mat4fp_from_srt_euler(m, scale, rot, pos);
//                            t3d_matrix_push(m); rspq_block_run(block); t3d_matrix_pop(1); }
//                   model_pass_end();
//               }
//               ... then the CPU path: floor_draw(), the scene's objects (scene_draw)
//   on_cleanup: model_release();                // after freeing the blocks (engine_call_after_rdp)
//
// The rules the frame queue sets (docs/ENGINE.md; the spike T0, ROADMAP_v2 §8.2):
//   - Tiny3D starts outside a recorded frame (t3d_init registers an RSP
//     overlay, which libdragon refuses while a frame records). The module
//     starts it at its first call made outside one, so a game or a scene that
//     never calls the module allocates nothing and runs no Tiny3D code. Call
//     model_start() in on_init, before recording a block of Tiny3D commands.
//     Tiny3D then stays up for the run: it is never destroyed (that would
//     unregister the overlay frames still queued call).
//   - Record blocks in update code (on_init) and only run them in draw code
//     (rspq_block_run); free them with engine_call_after_rdp().
//   - Tiny3D reads a matrix when the RSP runs the draw, frames after the CPU
//     wrote it: a matrix that changes per frame comes from model_frame_matrix()
//     (the ring below), never a static one rewritten each frame.
//   - Draw order in a frame: sky (scene_draw) -> Z clear (scene_draw) -> the
//     Tiny3D pass (the start of on_draw) -> the CPU path -> colour grade -> HUD.
//   - Between passes (update code, or draw code outside a pass) a game may
//     record blocks (in update code) and call Tiny3D's functions that touch
//     no state of the frame: vertex packing (t3d_vert_pack_normal(),
//     t3d_vertbuffer_*()), the matrix builders (t3d_mat4fp_from_srt_euler()
//     and the like). Anything that writes Tiny3D commands into the frame or
//     reads the attached camera (t3d_matrix_*, t3d_vert_load, t3d_tri_*,
//     t3d_light_*, t3d_fog_*, t3d_state_*, t3d_viewport_*) belongs inside a
//     pass: outside one, the commands land among the CPU path's and use the
//     last pass's camera and lights (before a scene's first pass, the last
//     scene's).
//   - Tiny3D draws 70 vertices per load (T3D_VERTEX_CACHE_SIZE: t3d_vert_load()
//     takes 1..70): geometry built in C with more vertices is drawn in several
//     loads, each followed by the triangles that use it.

#include <stdbool.h>
#include <stdint.h>
#include "model_t3d.h"                  // Tiny3D's headers
#include "../engine/engine_config.h"
#include "../render/camera.h"
#include "../render/lighting.h"

// --- Limits (-D in CFLAGS, a game's game.mk, and a clean build; docs/CONFIG.md) ---

// Matrices model_frame_matrix() hands out per frame: one per drawn object
// whose matrix changes (64 bytes each, MODEL_RING_DEPTH frames of them)
#ifndef MODEL_FRAME_MATRICES
#define MODEL_FRAME_MATRICES 128
#endif
// Frames of matrices that exist at once. A frame's matrices are read by the
// RSP up to ENGINE_FB_COUNT - 1 frames after the CPU wrote them (libdragon
// hands out a framebuffer for frame F + 2 only once F is on screen), plus the
// frames a game writes ahead: ENGINE_FB_COUNT allows matrices written one
// frame early (in the previous frame's draw). Two frames early needs one more.
#ifndef MODEL_RING_DEPTH
#define MODEL_RING_DEPTH ENGINE_FB_COUNT
#endif
// model_pass_begin() calls per frame: each attaches the camera, whose two
// matrices live MODEL_RING_DEPTH frames as well. Group a frame's Tiny3D
// drawing into few passes (each sets the RDP mode and ends by invalidating
// TMEM): one for the scenery, one for an instance table
#ifndef MODEL_PASSES_PER_FRAME
#define MODEL_PASSES_PER_FRAME 4
#endif
// Levels of Tiny3D's matrix stack (t3d_matrix_push), 64 bytes each, for the run
#ifndef MODEL_MATRIX_STACK
#define MODEL_MATRIX_STACK 8
#endif
_Static_assert(MODEL_RING_DEPTH >= ENGINE_FB_COUNT - 1, "MODEL_RING_DEPTH: at least ENGINE_FB_COUNT - 1 frames");
_Static_assert(MODEL_FRAME_MATRICES >= 1 && MODEL_FRAME_MATRICES <= 4096, "MODEL_FRAME_MATRICES: 1..4096");
_Static_assert(MODEL_PASSES_PER_FRAME >= 1 && MODEL_MATRIX_STACK >= 2, "a pass a frame, two stack levels");

// --- Starting and stopping ---

// Starts what the module needs: Tiny3D, once per run, and the current
// scene's matrix ring and camera matrices (MODEL_RING_DEPTH *
// MODEL_FRAME_MATRICES * 64 bytes of uncached heap, 24 KB by default, and
// 1.5 KB). Every call below does it as well; call it in on_init so that
// Tiny3D's commands can be recorded there. False while a frame records if
// Tiny3D has never started (it cannot start then; logged once), and when the
// heap is out (logged once; what was allocated goes back at once, and the next
// try is in the next frame).
bool model_start(void);

// Gives the scene's ring and camera matrices back once the RSP and RDP are
// past every frame that reads them (engine_call_after_rdp()); the next call
// allocates new ones. Call it in on_cleanup. Tiny3D itself stays up, and so
// does the module's viewport struct (Tiny3D keeps a pointer to it). A scene
// that never calls it leaves them to the next scene, which reuses them. A pass
// still open is ended first (logged once).
void model_release(void);

// --- The pass ---

// Starts drawing with Tiny3D in this frame (draw code, after the Z clear):
// sets the whole RDP mode (1-cycle, Z read and write, perspective-correct,
// bilinear, the SHADE combiner: vertex colour times light; no fog, no
// anti-aliasing), attaches the camera (cam's view and projection as they are,
// depth scaled to its near and far planes: Tiny3D's pixels agree with the
// CPU path's to the pixel and in depth), then the lights: light's ambient and
// sun (point lights: T4), or no light and a white ambient for light == NULL
// (unlit: the vertex colours as they are), then Tiny3D's draw flags (shaded,
// Z, back faces culled). Pass the frame's scene_view_camera() and
// scene_view_light(). False (draw nothing, and do not call model_pass_end)
// when Tiny3D cannot start (a frame records and it never ran: model_start()
// in on_init), the heap is out, or the frame has begun MODEL_PASSES_PER_FRAME
// passes; each logged once. A pass the game left open (no model_pass_end()) is
// ended here, or at the next frame's first call of the module, with a log line
// once: what the CPU path drew after it in its frame may have used stale TMEM.
bool model_pass_begin(const Camera *cam, const LightConfig *light);

// Ends the pass: Tiny3D's triangle sync, then tmem_invalidate() (render/tmem.h):
// what Tiny3D loaded into TMEM is not what the TMEM owner believes is there,
// and without it the next CPU-path texture that looks resident would show
// Tiny3D's texels. The CPU path sets its own RDP mode per draw.
void model_pass_end(void);

// --- Per-frame matrices ---

// A matrix slot of the current frame (64 bytes, uncached, 16-byte aligned)
// for an object's model matrix: write it (t3d_mat4fp_from_srt_euler(),
// t3d_mat4_to_fixed() ...), then hand it to Tiny3D (t3d_matrix_push(),
// t3d_matrix_set()) in this frame's pass. Valid until the frame has run on
// the RSP; the next frames get other slots, MODEL_RING_DEPTH frames later
// this one comes back. Update or draw code of the frame that draws it (or of
// the frame before). NULL when the frame has taken MODEL_FRAME_MATRICES
// slots (logged once): skip that object. A matrix that never changes needs no
// slot: keep it in memory of your own (malloc_uncached) for as long as frames
// may draw with it.
T3DMat4FP *model_frame_matrix(void);

// --- State, for overlays and logs ---

typedef struct {
    bool     running;          // Tiny3D has started (it stays up)
    uint32_t heap_bytes;       // the scene's ring and camera matrices (0 after model_release)
    uint16_t matrices;         // slots the current frame has taken
    uint16_t matrices_peak;    // the most one frame has taken since model_start() allocated the ring
    uint16_t passes;           // passes the current frame has begun
    uint32_t refused;          // model_frame_matrix() NULLs and model_pass_begin() falses since the start
    uint32_t unended;          // passes the game left open (ended by the module) since the start
} ModelStats;

void model_stats(ModelStats *out);

#endif

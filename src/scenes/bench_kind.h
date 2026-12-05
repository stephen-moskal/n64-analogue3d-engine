#ifndef BENCH_KIND_H
#define BENCH_KIND_H

/*
 * A benchmark kind in its own file (bench_<kind>.c), behind this interface
 * of the benchmark scene (benchmark_scene.c). The kind's line in BENCH_KINDS
 * (benchmark_scene.h) names its ops object, OPS(bench_<kind>_ops); nothing
 * else in the scene needs editing. Recipe: docs/EXTENDING.md, "Add a
 * benchmark kind"; bench_mesh.c is the example.
 *
 * The scene owns the run: the steps (60 warm-up + 240 measured frames each,
 * the frame-locked camera path), the CSV rows, the instance table that its
 * object loop draws, the floor, the HUD. Before every step it resets what it
 * owns (no instances, floor off, default lighting, no shadows, no point
 * lights, no emitters or fill layers, the default input sync, pacing, mix
 * mode and frame queue), then calls the kind's setup_step. Anything else a
 * kind changes (fog, a mesh_debug_* switch, the music) it must set in every
 * step and restore in its teardown.
 */

#include <stdbool.h>
#include "benchmark_scene.h"
#include "../math/vec3.h"
#include "../render/mesh.h"
#include "../engine/rsp_span_track.h"

typedef struct {
    bool in_all;                                  // Bench = All runs its steps too (after the built-in kinds)
    void (*build_steps)(void);                    // bench_add_step() for each step, in run order
    void (*setup_step)(Scene *scene, int param);  // after the scene's reset for the step
    void (*update)(Scene *scene, int step_frame); // optional: every frame of a step, in the scene's update after
                                                  // the camera path moved (step_frame counts from 0: frame-locked,
                                                  // so a kind that derives its state from it repeats exactly)
    void (*finish_step)(int step, int param);     // optional: after the step's rows (extra CSV rows)
    void (*teardown)(void);                       // optional: the run leaves the kind (next kind, end, abort)
    const char *(*describe)(int param, int *value); // optional: the HUD line, a format with one %d (*value,
                                                  // preset to param); default: the kind's BENCH_KINDS text
    void (*draw)(Scene *scene);                   // optional: every frame at the start of the scene's draw, with
                                                  // the frame's camera (scene_view_camera()): CPU work that needs it,
                                                  // e.g. a back-to-front order (Phase 3 S8), or drawing of the kind's
                                                  // own (Bench = Sprites' billboards, S7b). The frame is recording:
                                                  // no rspq_wait(), no deferred calls
} BenchKindOps;

// Every OPS(...) object of BENCH_KINDS, declared
#define NO_OPS
#define OPS(sym) extern const BenchKindOps sym;
#define BENCH_KIND_OPS_DECL(id, name, label, ops, desc) ops
BENCH_KINDS(BENCH_KIND_OPS_DECL)
#undef BENCH_KIND_OPS_DECL
#undef OPS
#undef NO_OPS

// Every step's warm-up frames before the measured ones: an update hook's
// step_frame from this one on is measured; then the measured frames. A step
// is 300 frames, 5 s at the 60 FPS the benchmark runs at.
#define BENCH_WARMUP_FRAMES  60
#ifndef BENCH_MEASURE_FRAMES
#define BENCH_MEASURE_FRAMES 240        // 1,800 in a BENCH_T3D_LONG build (the Makefile): one step of 30 s
#endif

// Steps per run, every kind of the run together
#define BENCH_MAX_STEPS      48

// A step of `kind` with `param`; params must be unique within the kind
// (bench_compare.py matches steps by kind and param). Asserts past
// BENCH_MAX_STEPS steps per run.
void bench_add_step(BenchKind kind, int param);

// The instance table: the engine's (render/instance.h), which its pinned
// loop instance_draw() draws every frame, one mesh_draw per instance; a kind
// may also use that API directly. bench_layout_grid() lays n instances (at most 64)
// out on a square grid around the origin, each the flat pillar at
// BENCH_PILLAR_SCALE, and returns how many; bench_set_instance() then changes
// one instance's mesh and scale. The meshes must stay valid until the next
// step (the scene's own meshes, or the kind's, freed in its teardown).
#define BENCH_PILLAR_SCALE ((vec3_t){40.0f, 100.0f, 40.0f})
#define BENCH_BOX_SCALE    ((vec3_t){40.0f, 40.0f, 40.0f})
int  bench_layout_grid(int n);
void bench_set_instance(int i, const Mesh *mesh, vec3_t scale);
// One instance moved off the grid (Bench = LOD's deep field)
void bench_set_instance_pos(int i, vec3_t pos);

// Unit boxes with all six faces textured from one slot, slot 0..BENCH_TEX_BOXES-1
// (the six cube faces, the marker and the tree)
#define BENCH_TEX_BOXES 8
const Mesh *bench_tex_box(int slot);
// Draw order by texture (Phase 3 S6): the instance table reordered so each
// texture's instances follow each other, those whose texture TMEM holds at
// the time of the call first (texture_order_table, render/texture.h); the
// draw order changes, the picture does not. Called once at setup (Textures,
// TMEM) it is a static grouping: one load per texture per frame while the
// status line empties TMEM every frame (render/tmem.h, tmem_order).
void bench_order_by_texture(void);

// Shadows (LightConfig.shadow, off at the start of every step): the engine's
// instance_draw_shadows() draws every instance's shadow, of its own mesh and
// scale. bench_layout_grid() gives the grid's pillars the blob size they had
// before the engine's pass (Wave 5 WC8); bench_set_instance() keeps it.

// The floor grid under the instances (off at the start of every step)
void bench_set_floor(bool on);

// The RSP clock over the step's measured frames (engine/rsp_span.h): what the
// scene's BENCH_RSPSPAN row prints, for a kind's finish_step; zeros in a
// build without the instrument
void bench_rsp_span(RspSpanSummary *out);

#endif

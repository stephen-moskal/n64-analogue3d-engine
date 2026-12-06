#ifndef MODEL_SHADOW_H
#define MODEL_SHADOW_H

// Shadows of models (Phase 4 T5b; docs/MODELS.md, "Shadows of models"). A
// Tiny3D model's triangles live in its blocks, which the CPU path cannot
// read, so the CPU path's shadow pass (render/shadow.h; on other ground,
// render/shadow_ground.h) draws a model's shadow from what stands in for it:
//
//   - a blob, sized from the model's box (or a part's) under the matrix it is
//     drawn with: model_shadow_caster() with no proxy;
//   - a projected shadow of a proxy, a low-polygon runtime mesh of the same
//     shape (rom:/meshes/<name>.mesh, mesh_load()) in the model's units, which
//     the pass flattens along the sun with the model's matrix:
//     model_shadow_caster() with the proxy; model_shadow_box() makes the
//     coarsest proxy, the model's box, without an asset.
//
// A model drawn by a matrix of the game's:
//   on_init:  mesh_load(&lamp_proxy, "rom:/meshes/lamp_proxy.mesh", NULL, NULL);
//             mat4_from_srt(&lamp_world, &scale, rot.x, rot.y, rot.z, &pos);  // the float matrix ...
//             model_matrix_srt(lamp_matrix, &scale, &rot, &pos);              // ... and the drawn one
//   on_draw:  (after the floor) shadow_begin(cam, light);
//             ShadowCaster c;
//             if (model_shadow_caster(&c, &lamp, MODEL_SHADOW_WHOLE, &lamp_proxy, &lamp_world))
//                 shadow_draw_projected(cam, light, &c);       // or shadow_draw_blob(), shadow_draw_grounded()
//             shadow_end();
//
// A scene object that draws a model (MODEL_OBJECT) needs none of this: its
// SceneObject.mesh is its proxy (never drawn: the object's on_draw draws the
// model), and with SCENE_OBJ_CASTS_SHADOW the scene's own pass casts it
// (scene_draw_shadows(), shadow_ground_draw_scene()), blob or projected by
// ShadowConfig.mode, as it casts a CPU-path object.
//
// The units rule: a model's file is in world coordinates times MODEL_SCALE
// (the export's default origin), drawn at scale 1; a runtime mesh is in its
// object's local coordinates times the exporter's --scale. A proxy coincides
// with its model when its Blender object has no transform of its own (built
// at the origin, or Object > Apply > All Transforms) and is exported with
// --scale equal to MODEL_SCALE (64 by default): docs/MODELS.md says how.

#include "model.h"
#include "model_parts.h"
#include "model_shapes.h"
#include "../render/shadow.h"

// The part argument: the model's box (the box around its drawn parts)
#define MODEL_SHADOW_WHOLE (-1)

// Fills *out for model m drawn with the float matrix `world` (mat4_from_srt()
// with the values its model_matrix_srt() got; it must outlive the shadow
// call): position, the centre of the bottom of the world box of m's box
// (MODEL_SHADOW_WHOLE) or of a part's, drawn or hidden (a model_part_next()
// index): where a blob is centred and the height its cut-off is judged by;
// bound_radius, half the horizontal diagonal of that world box (the blob's
// size: ShadowConfig.blob_radius x bound_radius / SHADOW_BLOB_REFERENCE_BOUND,
// clamped to 0.5..2 x); mesh, the proxy (NULL: blobs only; never hand a
// caster without a mesh to shadow_draw_projected(); a proxy that did not load,
// an empty mesh, projects nothing); model, `world`. False (out zeroed) for an
// empty model, a part out of range, a NULL world, a placement with a NaN or an
// infinity (tested by their bits: it never reaches shadow.c's pinned code or
// rdpq_triangle()), or a box with no footprint (radius 0, which shadow.c's
// blob would draw at the full blob_radius). Pure arithmetic over the box
// (model_shapes.h's model_box_footprint(), host-tested), any code
bool model_shadow_caster(ShadowCaster *out, const Model *m, int part, const Mesh *proxy, const mat4_t *world);

// Builds `out` as a closed box around m's box or a part's (drawn or hidden),
// in the model's units: a proxy without an asset, for SceneObject.mesh or
// ShadowCaster.mesh. `out` is overwritten: mesh_cleanup() a Mesh that holds a
// block first, or its block leaks (no mesh_init() needed; mesh_cleanup()
// frees the result). Its
// projected shadow is the box's (a slab for a gate, a block for a lantern);
// as a blob's source its bounding radius is the box's half diagonal. A side
// shorter than MODEL_SHADOW_BOX_MIN is made that long (a flat part). Never
// drawn; a geometry block of about 1 KB in the mesh colour window (mesh.h).
// Update code (on_init, after scene_init()); false for an empty model or a
// part out of range, with `out` an empty mesh (safe to clean up; bound 0, no
// triangles): projected it casts nothing, and shadow_ground.h's passes cast
// nothing for it, but as a scene object's proxy in SHADOW_BLOB the pinned
// scene_draw_shadows() draws a bound of 0 as a blob of the full
// ShadowConfig.blob_radius (shadow.c's "bound_radius > 0" test)
bool model_shadow_box(Mesh *out, const Model *m, int part);

// The thinnest side model_shadow_box() builds (engine units)
#ifndef MODEL_SHADOW_BOX_MIN
#define MODEL_SHADOW_BOX_MIN 1.0f
#endif

#endif

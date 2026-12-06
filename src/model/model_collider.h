#ifndef MODEL_COLLIDER_H
#define MODEL_COLLIDER_H

// Colliders from a model's parts (Phase 4 T5b; docs/MODELS.md, "Colliders
// from a model's parts"): the boxes of the parts a game names, placed by the
// matrix the model is drawn with, become boxes or spheres of a collision world
// (collision.h): what a ball meets, a walker is pushed out of, a ray hits.
//
//   on_init:   model_load(&gate, "rom:/models/gate.t3dm");
//              model_hide_parts(&gate, "col_");                // model_parts.h: shapes, not drawn
//              mat4_from_srt(&gate_world, &scale, rx, ry, rz, &pos);      // the float matrix ...
//              model_matrix_srt(gate_matrix, &scale, &rot, &pos);         // ... and the drawn one
//              n = model_colliders_add(&scene->collision, &gate, &gate_world,
//                                      &MODEL_COLLIDER_DEF(.prefix = "col_"), handles, 2);
//   on_cleanup: model_colliders_remove(&scene->collision, handles, n);    // or leave them to the
//                                                                         // next scene_init()
//
// A scene object that draws a model (MODEL_OBJECT) takes one collider that
// moves with it: model_object_collider(scene, index, &def).
//
// Which route for what (docs/COLLISION.md, docs/TERRAIN.md): a model's parts
// give a few colliders, each a slot of the world's COLLISION_MAX_COLLIDERS
// (64) that every collision_test_all(), raycast and walker step goes through;
// many static obstacles of a terrain (a forest's trunks, a town's walls) are
// a height field's posts and boxes instead (heightfield.h, from the same
// .blend), which take no slot and are tested against only near the query.
// Cold code: per collider at the add, none per frame.

#include "model.h"
#include "model_parts.h"
#include "model_shapes.h"

// ModelColliderDef.part: the model's box (the box around its drawn parts)
#define MODEL_COLLIDER_WHOLE (-1)

typedef struct {
    const char *prefix;     // every part, drawn or hidden, whose name starts with it ("col_", the object's
                            //   name for every part of one Blender object); NULL: `part` alone
    int         part;       // with no prefix: one part by index (0 .. m->parts - 1, a hidden part by its
                            //   model_part_next() index), or MODEL_COLLIDER_WHOLE: the model's box
    uint8_t     shape;      // ModelColliderShape (model_shapes.h): AUTO, BOX, SPHERE
    uint16_t    layer;      // the collider's layers (the walker and the physics ground ray look at
                            //   COLLISION_LAYER_ENV by default; shadow_ground_world() too)
    uint16_t    mask;       // the layers it is tested against in collision_test_all()
    bool        is_static;  // never moves: static pairs are not tested against each other (an object's
                            //   collider, model_object_collider(), is never static)
    bool        is_trigger; // reports overlaps only: no ground, no wall for the walker or physics
    void       *userdata;   // the game's, on every collider added (Collider.userdata)
} ModelColliderDef;

// The defaults (the whole model's box, AUTO, environment layer, tested against
// every layer, static), then the fields named (a later one wins):
//   &MODEL_COLLIDER_DEF(.prefix = "col_", .layer = LAYER_WALLS)
#define MODEL_COLLIDER_DEF_DEFAULT_FIELDS \
    .prefix = NULL, .part = MODEL_COLLIDER_WHOLE, .shape = MODEL_COLLIDER_AUTO, .layer = COLLISION_LAYER_ENV, \
    .mask = COLLISION_LAYER_ALL, .is_static = true, .is_trigger = false, .userdata = NULL
#define MODEL_COLLIDER_DEF(...) ((ModelColliderDef){MODEL_COLLIDER_DEF_DEFAULT_FIELDS, __VA_ARGS__})

// Adds to `world` a collider per part `def` selects (each part's box under
// `placement`, the float matrix the model is drawn with: mat4_from_srt()
// with the values its model_matrix_srt() got), at most max_handles of them,
// their handles into handles[0 .. n - 1] and -1 into the rest of the
// max_handles entries (NULL: not kept; they go with the world, at the next
// scene_init()), so that model_colliders_remove(world, handles, max_handles)
// is safe whatever was added. Returns how many it added, n: 0 for an empty
// model, a part out of range, no part matching the prefix (debug builds log
// those once), or when the world is full (collision_add_* logs that); fewer
// than the prefix matched when it stops at max_handles or at a full world
// (debug builds: "k of n colliders added", once per reason). Under a turn a part's
// box becomes the box around the turned box (model_box_transform(): the
// world's boxes are axis-aligned) or the sphere around it (def->shape).
// def NULL: the defaults
int  model_colliders_add(CollisionWorld *world, const Model *m, const mat4_t *placement,
                         const ModelColliderDef *def, int *handles, int max_handles);

// Removes the colliders model_colliders_add() handed back and sets their
// handles to -1 (a handle of -1 is skipped)
void model_colliders_remove(CollisionWorld *world, int *handles, int count);

// One collider for the scene object `index`, which draws a model
// (MODEL_OBJECT: its data is the Model), from its position, rotation and scale
// now: the first part def selects (or the model's box), added to the scene's
// world and attached with scene_object_set_collider(), so that the scene
// moves it with the object and scene_remove_object() removes it. The scene
// keeps the collider at its offset from the object's position: it follows the
// object's moves, not its turns (an object that turns takes a SPHERE around
// its axis). Returns the handle, -1 when the object is not a model object, its
// model is empty, nothing matches, or the world is full (the object keeps the
// collider it had then). def NULL: the defaults. The collider is never static,
// whatever def says: the scene moves it, and collision_test_all() does not test
// static colliders against each other. It replaces the collider the object
// had (scene_object_set_collider() removes that one)
int  model_object_collider(Scene *scene, int index, const ModelColliderDef *def);

#endif

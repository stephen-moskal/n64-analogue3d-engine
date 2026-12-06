#ifndef MODEL_PARTS_H
#define MODEL_PARTS_H

// Parts a model loads but never draws (Phase 4 T5b; docs/MODELS.md, "Parts
// that are not drawn"): an object of the .blend that is a collider's shape
// (a box on a post, a wall's thickness) or a shadow's footprint rather than
// something to see. Name them with a prefix in Blender ("col_post_l"), export
// them with the model, and hide them right after the load:
//
//   model_load(&gate, "rom:/models/gate.t3dm");
//   model_hide_parts(&gate, "col_");                   // drawn by nothing from now on
//   model_colliders_add(&scene->collision, &gate, &gate_world,
//                       &MODEL_COLLIDER_DEF(.prefix = "col_"), handles, 2);   // model_collider.h
//
// A hidden part is still in the loaded file, with its block (about 700 bytes of
// heap a part, as a drawn one), so keep collider parts simple (a box is 12
// triangles). Indices: the drawn parts keep their order and the indices
// 0 .. m->parts - 1 (model_part_*() of model.h see only them); the hidden ones
// follow, m->parts .. m->parts + model_hidden_parts(m) - 1, which the calls
// below reach.

#include "model.h"

// Leaves every drawn part of m whose name starts with `prefix` out of
// drawing: model_draw(), model_draw_translucent(), model_draw_part(),
// model_draw_part_list() (an index past m->parts draws nothing), the scene
// objects, the instance tables, the scenery and model_draw_outline() no
// longer reach it, and m's figures become those of the parts still drawn
// (parts, translucent_parts, triangles, vertices; bounds: the box around the
// drawn parts' boxes, all 0 when none is left). The parts' names and boxes
// stay readable (model_part_next(), model_part_box(), model_part_label()).
// Load-time code: right after model_load() (and model_set_material()),
// before a scenery or an instance table is built from m or a part index is
// kept: the drawn parts keep their order, but their indices close up over the
// hidden ones (a table built before logs once at its selection that it is
// stale: the call counts the model's generation up, as model_set_material()
// does). More calls hide more; model_load() again draws every part.
// Returns how many parts it hid (0: none matched, an empty m, a NULL prefix;
// "" hides every part). Cold: one pass over the parts
int model_hide_parts(Model *m, const char *prefix);

// The parts model_hide_parts() left out of m (0 for an empty m)
int model_hidden_parts(const Model *m);

// The first part at index `from` or after (0 .. m->parts +
// model_hidden_parts(m) - 1: the drawn parts, then the hidden ones) whose name
// starts with `prefix` ("" every part); -1 when there is none or prefix is
// NULL. Every such part:
//   for (int p = model_part_next(&m, "col_", 0); p >= 0; p = model_part_next(&m, "col_", p + 1)) ...
int model_part_next(const Model *m, const char *prefix, int from);

// A part's box by such an index, drawn or hidden (engine units around the
// model's origin): model_part_bounds() for every part. False (out zeroed) out
// of range
bool model_part_box(const Model *m, int part, ModelBox *out);

// Its name, drawn or hidden: model_part_name() for every part ("" out of
// range; a string in the loaded file, valid until model_free())
const char *model_part_label(const Model *m, int part);

#endif

#ifndef MODEL_SCENERY_H
#define MODEL_SCENERY_H

// Scenery: one large model drawn by part (Phase 4 T5a; docs/MODELS.md,
// section 12; the guide: docs/LARGE_SCENES.md). For a model of many parts
// that the camera moves through (a valley, a town): built once after the
// load, it gives every part a culling sphere, puts the parts in material
// order, and pairs the levels of detail an object carries as "<name>_lod1" ..
// "<name>_lod3" twins. Per frame it chooses each object's level by its
// distance (with hysteresis), skips the parts outside the view, and draws the
// rest with one model_draw_part_list(); translucent parts after the opaque
// ones, farthest first.
//
//   on_init:    model_start();
//               model_load(&valley, "rom:/models/valley.t3dm");
//               model_scenery_build(&scenery, &valley, &MODEL_SCENERY_DEF(
//                   .rules = rules, .rule_count = ARRAY_LEN(rules)));     // or NULL: the defaults
//   on_draw:    if (model_pass_begin(scene_view_camera(), NULL)) {
//                   model_scenery_draw(&scenery, scene_view_camera());
//                   model_pass_end();
//               }
//               (translucent parts: model_scenery_draw_translucent() in a pass after every opaque surface)
//   on_cleanup: model_scenery_free(&scenery); model_free(&valley); model_release();
//
// Parts are Tiny3D's objects: one per Blender object and material, each
// named after its Blender object. All the parts of one object, at every level
// and in every material, change level together, by one point (the centre of
// its level-0 parts' box) and one set of distances.

#include "model.h"
#include "model_select.h"               // ModelLodRule, ModelSceneryStats, the LOD constants

// How a scenery is built. Start from MODEL_SCENERY_DEF(...): the defaults,
// then the fields named
typedef struct {
    // The model's place in the world, in the engine's rotation order
    // (model_matrix_srt()): as authored by default (Blender's origin at the
    // world's, scale 1). The scenery draws it with a matrix of its own
    vec3_t              position, rotation, scale;
    // Switching distances by name: the first rule whose prefix starts an
    // object's name gives its distances, engine units from the camera
    const ModelLodRule *rules;
    int                 rule_count;
    // An object no rule names: level 1 from this many times the radius of its
    // level-0 parts' box, each further level at twice the distance before
    float               lod_ratio;
    float               hysteresis;     // 0 .. MODEL_LOD_HYSTERESIS_MAX (0.5): the fraction a switch moves by
    // The table in memory of the caller's (16-byte aligned, at least
    // model_scenery_bytes() bytes, kept until model_scenery_free()); NULL: the heap
    void               *memory;
    uint32_t            memory_bytes;
} ModelSceneryDef;

#define MODEL_SCENERY_DEF_DEFAULT_FIELDS \
    .scale = {1.0f, 1.0f, 1.0f}, .lod_ratio = MODEL_LOD_DEFAULT_RATIO, .hysteresis = MODEL_LOD_DEFAULT_HYSTERESIS
#define MODEL_SCENERY_DEF(...)    ((ModelSceneryDef){MODEL_SCENERY_DEF_DEFAULT_FIELDS, __VA_ARGS__})
#define MODEL_SCENERY_DEF_DEFAULT MODEL_SCENERY_DEF()

// A scenery. Hold it by value in static storage or start from
// MODEL_SCENERY_EMPTY; an empty one (never built, or its build failed) draws
// nothing. It points at its Model: free the scenery first, then the model.
typedef struct {
    // Options: any code may change them; the next selection reads them
    bool  lod;                          // false: every object at its full level (a game's LOD option); built true
    bool  cull;                         // false: no frustum test (to measure what culling saves); built true
    float bias;                         // distances times this: above 1 the coarser levels come nearer; built 1
    // The last selection's figures, for a HUD: parts listed (stats.opaque +
    // stats.translucent), triangles handed to Tiny3D, parts culled, objects
    // at each level. Read-only
    ModelSceneryStats stats;
    // The module's, read-only
    const Model       *model;
    T3DMat4FP         *matrix;          // the placement (model_matrix_alloc())
    ModelSceneryTable  table;
    void              *heap;            // the table's block when the module allocated it
    const Camera      *cam;             // the last selection's camera and frame
    uint32_t           frame;
    bool               selected;
    uint16_t           generation;      // which of the model's parts were translucent at the build
} ModelScenery;

#define MODEL_SCENERY_EMPTY ((ModelScenery){0})

// Builds s from the loaded model m (update code, after model_load(); m stays
// loaded while s exists): every part with its sphere in the world, in
// material order, the objects with levels paired by name, the placement's
// matrix. def NULL: the defaults. What s held is freed first (s in static
// storage or MODEL_SCENERY_EMPTY). False, leaving s empty, for an empty model
// (a failed load), a placement out of Tiny3D's range (a matrix element of
// 32,768 or more), or no memory (the heap, or def->memory too small or not
// 16-byte aligned); each reason logged once. Debug builds log the table
// (SCENERY row: parts, objects with levels, those by rule, coarser levels
// without a full one, levels after a gap). Heap: model_scenery_bytes() and
// a 64-byte matrix; a build allocates about 36 bytes per part more while it runs.
bool model_scenery_build(ModelScenery *s, const Model *m, const ModelSceneryDef *def);

// The bytes the table of m takes (for def->memory): 26 per part, 68 per part
// named as a level 1 (the bound on its objects with levels), 4 per
// translucent part, each array rounded up to 16
uint32_t model_scenery_bytes(const Model *m);

// Frees what s holds (the table at once; the matrix after the frames that
// draw with it, engine_call_after_rdp()). s is empty afterwards; an empty s
// is fine. Before model_free() of its model.
void model_scenery_free(ModelScenery *s);

// This frame's choice for cam (the frame's scene_view_camera()): each
// object's level, the parts in view; writes s->stats. Any code of the frame;
// model_scenery_draw() does it when the frame has not, so call it only to
// read the figures before drawing. A second call in the frame with the same
// camera does nothing.
void model_scenery_select(ModelScenery *s, const Camera *cam);

// In a pass: the opaque parts this frame shows, in one model_draw_part_list()
// (material by material). Selects first when this frame has not. Returns the
// parts drawn (0 for an empty s).
int  model_scenery_draw(ModelScenery *s, const Camera *cam);

// In a pass after every opaque surface of the frame (the CPU path's too): the
// translucent parts this frame shows, farthest first (by their spheres'
// centres), blended without Z writes. Returns the parts drawn.
int  model_scenery_draw_translucent(ModelScenery *s, const Camera *cam);

// Forgets each object's level, so the next choice has no hysteresis: call it
// after a camera cut (a jump to another view), or the new view keeps the
// levels the old one had wherever the distance lies within the hysteresis.
void model_scenery_reset_levels(ModelScenery *s);

#endif

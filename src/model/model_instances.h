#ifndef MODEL_INSTANCES_H
#define MODEL_INSTANCES_H

// Instances: many copies of small models (Phase 4 T5a; docs/MODELS.md,
// sections 13 and 14). An instance table holds up to its capacity of
// instances, each a model or a LOD chain (its "kind") with a position, a
// rotation and a scale. Drawn in one call inside a pass, every instance is
// culled by its bounding sphere, given its level by its distance (with
// hysteresis), and the survivors are ordered so that the copies of one model
// and level draw together: its materials are set once for all of them, and
// the matrices of the moving ones come from the frame's ring in one
// model_frame_matrices() call. An instance flagged MODEL_INSTANCE_STATIC never
// moves: its matrix is written once into memory of the table's own and takes
// no ring slot. Translucent parts are drawn apart, after everything opaque,
// farthest first.
//
//   on_init:    model_start();
//               model_lod_chain_load(&tree, "rom:/models/tree");        // tree.t3dm, tree_lod1.t3dm ...
//               model_instances_init(&forest, &MODEL_INSTANCES_DEF(.capacity = 200, .kinds = 1));
//               const int k = model_instances_add_chain(&forest, &tree);
//               for (...) model_instances_add(&forest, &MODEL_INSTANCE(.kind = k, .position = p,
//                                                                       .flags = MODEL_INSTANCE_STATIC));
//   on_update:  model_instances_set(&forest, i, &pos, &rot, &scale);     // the ones that move
//   on_draw:    if (model_pass_begin(scene_view_camera(), scene_view_light())) {
//                   model_instances_draw(&forest, scene_view_camera());
//                   model_pass_end();
//               }
//               (translucent parts: model_instances_draw_translucent() in a pass after every opaque surface)
//   on_cleanup: model_instances_free(&forest); model_lod_chain_free(&tree); model_release();

#include "model.h"
#include "model_select.h"               // MODEL_INSTANCE_STATIC / _HIDDEN, ModelInstanceStats, the LOD constants

// --- LOD chains: one object as up to four models ---------------------------------

// A chain of levels, level 0 the full model. Level k (k >= 1) is drawn from a
// distance of ratio[k] times the instance's radius (the radius of level 0's
// bounding sphere times the instance's largest scale): a tree scaled up
// switches farther away. Defaults: 8, 16, 32 (MODEL_LOD_DEFAULT_RATIO, then
// doubling), the CPU path's LOD chains' (docs/LOD.md). Hold a chain in static
// storage or start from MODEL_LOD_CHAIN_EMPTY; do not copy one that loaded
// models (it holds them by value).
typedef struct {
    const Model *level[MODEL_LOD_MAX_LEVELS];   // count entries: [0] the full model
    uint8_t      count;
    float        ratio[MODEL_LOD_MAX_LEVELS];   // [k], k >= 1: where level k takes over ([0] unused)
    Model        loaded[MODEL_LOD_MAX_LEVELS];  // the levels model_lod_chain_load() loaded: the chain's to free
} ModelLodChain;

#define MODEL_LOD_CHAIN_EMPTY ((ModelLodChain){0})

// Loads "<base>.t3dm" as level 0 and "<base>_lod1.t3dm" .. "_lod3.t3dm" while
// they exist (base: "rom:/models/tree"; update code, after model_start(), as
// model_load()). A missing coarser level ends the chain quietly; one that
// fails to load ends it with model_load()'s log line. What c held is freed
// first. Returns the levels loaded: 0 when level 0 is missing or fails (the
// chain is empty then and draws nothing).
int  model_lod_chain_load(ModelLodChain *c, const char *base);

// Adds a model of the caller's (loaded, kept while the chain is used) as the
// next level; its ratio is the default (8, then twice the level before).
// Returns its level, -1 when the chain is full or m is empty.
int  model_lod_chain_add(ModelLodChain *c, const Model *m);

// Level `level` (1 .. count - 1) from ratio times the instance's radius. A
// ratio not above the level before's is raised to twice it (false then; false
// also for a level out of range). A table copies the ratios when the chain is
// added: set them first.
bool model_lod_chain_set_ratio(ModelLodChain *c, int level, float ratio);

// Frees the levels the chain loaded (after the frames that draw them, as
// model_free()); the caller's levels are the caller's. c is empty afterwards.
// After every table that draws it has been freed.
void model_lod_chain_free(ModelLodChain *c);

// --- Instance tables ----------------------------------------------------------------

// The capacity and kinds of a table built from MODEL_INSTANCES_DEF() without
// naming them (-D in CFLAGS; docs/CONFIG.md)
#ifndef MODEL_INSTANCES_DEFAULT_CAPACITY
#define MODEL_INSTANCES_DEFAULT_CAPACITY 64
#endif
#ifndef MODEL_INSTANCES_DEFAULT_KINDS
#define MODEL_INSTANCES_DEFAULT_KINDS 4
#endif

// How a table is made. Start from MODEL_INSTANCES_DEF(...)
typedef struct {
    int      capacity;                  // instances, 1 .. 65,535: about 116 bytes of heap each, 64 more
                                        //   (uncached) once one of them is static
    int      kinds;                     // models and chains, 1 .. MODEL_INSTANCE_KINDS_MAX (32)
    float    hysteresis;                // of every chain's switches, 0 .. 0.5
    // The table in memory of the caller's (16-byte aligned, at least
    // model_instances_bytes() bytes, kept until model_instances_free()); NULL: the heap
    void    *memory;
    uint32_t memory_bytes;
} ModelInstancesDef;

#define MODEL_INSTANCES_DEF_DEFAULT_FIELDS \
    .capacity = MODEL_INSTANCES_DEFAULT_CAPACITY, .kinds = MODEL_INSTANCES_DEFAULT_KINDS, \
    .hysteresis = MODEL_LOD_DEFAULT_HYSTERESIS
#define MODEL_INSTANCES_DEF(...)    ((ModelInstancesDef){MODEL_INSTANCES_DEF_DEFAULT_FIELDS, __VA_ARGS__})
#define MODEL_INSTANCES_DEF_DEFAULT MODEL_INSTANCES_DEF()

// One instance. Start from MODEL_INSTANCE(...): scale 1, then the fields named
typedef struct {
    vec3_t  position, rotation, scale;  // the engine's rotation order (model_matrix_srt())
    uint8_t kind;                       // model_instances_add_model()'s or _add_chain()'s
    uint8_t flags;                      // MODEL_INSTANCE_STATIC (never moves), MODEL_INSTANCE_HIDDEN
} ModelInstanceDef;

#define MODEL_INSTANCE_DEFAULT_FIELDS .scale = {1.0f, 1.0f, 1.0f}
#define MODEL_INSTANCE(...) ((ModelInstanceDef){MODEL_INSTANCE_DEFAULT_FIELDS, __VA_ARGS__})

// A table. Hold it in static storage or start from MODEL_INSTANCES_EMPTY; an
// empty one (never made, or its init failed) draws nothing and refuses adds.
// It points at its models and chains: free the table first, then them.
typedef struct {
    // Options: any code may change them; the next selection reads them
    bool  lod;                          // false: every instance at level 0 (a game's LOD option); made true
    bool  cull;                         // false: no frustum test; made true
    bool  order;                        // false: every instance its own draw, in table order, its
                                        //   materials set for it alone (to measure what ordering
                                        //   saves); made true
    float bias;                         // distances times this: above 1 the coarser levels come nearer; made 1
    // The last frame's figures, for a HUD. Read-only
    ModelInstanceStats stats;
    // The module's, read-only: the table with its frame's lists and matrices
    // (model_select.h), the kinds and their models
    ModelInstanceTable  table;
    ModelInstanceKind  *kinds;
    const Model       *(*models)[MODEL_LOD_MAX_LEVELS];    // per kind: its levels
    void               *heap;           // the table's block when the module allocated it
    float               hysteresis;
    const Camera       *cam;            // the last choice's camera and frame (the choice is kept while
    uint32_t            frame;          //   table.chosen holds: every change of the table clears it)
    uint16_t            kinds_used;
    uint16_t            visible;        // this frame's instances placed
    bool                placed, sorted, seen;
} ModelInstances;

#define MODEL_INSTANCES_EMPTY ((ModelInstances){0})

// Makes an empty table (any code; def NULL: the defaults). What t held is
// freed first (t in static storage or MODEL_INSTANCES_EMPTY). False, leaving
// t empty, when the heap is out, def->memory is too small or not 16-byte
// aligned, or the capacity or kinds are out of range (each logged once).
bool model_instances_init(ModelInstances *t, const ModelInstancesDef *def);

// The bytes a table of def takes (for def->memory; NULL: the defaults):
// about 116 per instance and 96 per kind;
// 0 for a def out of range
uint32_t model_instances_bytes(const ModelInstancesDef *def);

// A model as a kind of the table's (any code): its index, -1 when the table
// has its kinds (logged once). m stays loaded while the table is used; an
// empty model is a kind whose instances draw nothing.
int  model_instances_add_model(ModelInstances *t, const Model *m);

// A LOD chain as a kind: its levels and ratios as they are now (the ratios
// copied, the levels pointed at). As model_instances_add_model()
int  model_instances_add_chain(ModelInstances *t, const ModelLodChain *c);

// Adds an instance (any code): its index, kept until it is removed; -1 when
// the table is full or the kind unknown (logged once). An instance whose
// matrix would put an element out of Tiny3D's range (+-32,767: a position
// that far from the origin) is added but not drawn until a set() puts it in
// range (logged once). Its matrix is built here (sines and cosines when it is
// turned); a static instance's is written into the table's uncached memory
// (64 bytes each, allocated for the whole capacity with the first static
// instance; when that fails the instance moves instead, logged once).
int  model_instances_add(ModelInstances *t, const ModelInstanceDef *def);

// Moves an instance (any code; update code usually, every frame for the ones
// that move): builds its matrix and bounding sphere now, so the draw only
// copies 64 bytes per moving instance into the frame's ring. A static instance
// may move too: for MODEL_RING_DEPTH frames it then draws from the ring, until
// no queued frame reads its old matrix, which is then written. False for an
// index not in use or a transform out of range (not drawn until a valid one).
bool model_instances_set(ModelInstances *t, int index, const vec3_t *pos, const vec3_t *rot, const vec3_t *scale);

// Shows or hides an instance (a hidden one costs nothing per frame)
void model_instances_show(ModelInstances *t, int index, bool shown);

// Frees an instance's slot; a later add may take it (and its index)
void model_instances_remove(ModelInstances *t, int index);

// This frame's choice for cam: culling and levels, t->stats. Any code;
// model_instances_draw() does it when this frame has not, so call it only to
// read the figures before drawing. A second call in the frame with the same
// camera does nothing.
void model_instances_select(ModelInstances *t, const Camera *cam);

// In a pass: the opaque parts of every instance this frame shows, grouped by
// kind and level (t->order), one draw per group with its materials set once;
// the moving instances' matrices taken from the ring in one call. When the
// frame has fewer slots left than moving instances in view, it takes what is
// left and the moving instances past it (in table order, not by distance) are
// not drawn this frame; the rest keep their groups, the static ones draw as
// always (stats.dropped, a log line once), and the ring is full for the model
// draws after it in the frame (refused). Selects first when the frame has
// not, or when the table changed since (any add, set, show, remove or
// reset). Outside a pass: nothing chosen or drawn, 0 (logged once). Returns
// the instances drawn.
int  model_instances_draw(ModelInstances *t, const Camera *cam);

// In a pass after every opaque surface of the frame (the CPU path's too): the
// translucent parts of the instances this frame shows, farthest first (by
// their spheres' centres), one draw each. Selects first as the draw above (and
// then takes the matrices itself). Outside a pass: 0. Returns the instances
// drawn.
int  model_instances_draw_translucent(ModelInstances *t, const Camera *cam);

// Forgets every instance's level (after a camera cut: the next choice has no
// hysteresis)
void model_instances_reset_levels(ModelInstances *t);

// Frees the table (its block at once, the static matrices after the frames
// that read them). t is empty afterwards; an empty t is fine. Before freeing
// its models and chains.
void model_instances_free(ModelInstances *t);

#endif

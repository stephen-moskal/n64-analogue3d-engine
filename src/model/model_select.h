#ifndef MODEL_SELECT_H
#define MODEL_SELECT_H

// The Tiny3D module's selection arithmetic (Phase 4 T5a; docs/MODELS.md,
// sections 12 to 14): levels of detail with hysteresis, the scenery's table
// of parts (objects paired by name, parts in material order) and its choice
// per frame, the instance table's choice per frame and its order. Pure: no
// Tiny3D header and no drawing call (camera_sphere_visible() is the engine
// camera's arithmetic), so the host tests run it (tests/host/test_model_select.c).
//
// Not included by model.h: the module's own (model_scenery.c,
// model_instances.c). A game uses model_scenery.h and model_instances.h;
// what it may read from here are the LOD constants and ModelLodRule, which
// those headers include.
//
// The loops that run once per part or per instance every frame are
// MODEL_HOT_SELECT_LOOP or MODEL_HOT_LOOP (model_hot.h): placed in the module's pinned block, so they
// keep their cache lines whatever else is linked.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "model_calc.h"                 // ModelBox
#include "model_hot.h"
#include "../render/camera.h"           // Camera, camera_sphere_visible()

// --- Levels of detail ---------------------------------------------------------
//
// An object has up to MODEL_LOD_MAX_LEVELS levels, 0 the full detail. Level k
// takes over from a switch point on: a distance in engine units (the
// scenery's rules), or a multiple of the object's size (the instances' chains
// and the scenery's default, as the CPU path's LOD chains: docs/LOD.md). With
// hysteresis h an object goes from level k-1 to k past the switch point times
// (1 + h) and back below it times (1 - h): a camera that stands at the switch
// point does not flip the level every frame. Everything is compared squared.

#define MODEL_LOD_MAX_LEVELS 4          // fixed: the names "_lod1" to "_lod3" and two bits per level
#define MODEL_LOD_SUFFIX     "_lod"     // "<name>_lod<k>": level k of <name>
// Level 1 from this many times an object's radius (the radius of the sphere
// that holds its full level), each further level at twice the distance before:
// the CPU path's MESH_LOD_DEFAULT_RATIO, about 26 pixels of radius on screen
#ifndef MODEL_LOD_DEFAULT_RATIO
#define MODEL_LOD_DEFAULT_RATIO 8.0f
#endif
// The switch moves by this fraction of its distance either way (0 .. 0.5)
#ifndef MODEL_LOD_DEFAULT_HYSTERESIS
#define MODEL_LOD_DEFAULT_HYSTERESIS 0.1f
#endif
#define MODEL_LOD_HYSTERESIS_MAX 0.5f
#define MODEL_LOD_NONE 0xFF             // no level chosen yet: the next choice has no hysteresis

// One object's switch points, squared, in the units its distance is given in
typedef struct {
    float   up[MODEL_LOD_MAX_LEVELS];   // [k], k >= 1: from level k-1 to k when the distance^2 is above it
    float   down[MODEL_LOD_MAX_LEVELS]; // [k]: from level k back to k-1 when it is at most this
    float   mid[MODEL_LOD_MAX_LEVELS];  // [k]: a first choice (no level before): the plain switch point
    uint8_t levels;                     // 1 .. MODEL_LOD_MAX_LEVELS
} ModelLodBands;

// levels (1 .. MODEL_LOD_MAX_LEVELS) with level k taking over at at[k - 1]
// (k >= 1, in the units the distances will be given in, unsquared). A switch
// point that is not above the one before (0, negative, NaN) is twice the one
// before; level 1's then has none to double and is MODEL_LOD_DEFAULT_RATIO.
// hysteresis is clamped to 0 .. MODEL_LOD_HYSTERESIS_MAX
void model_lod_bands_set(ModelLodBands *b, int levels, const float at[MODEL_LOD_MAX_LEVELS - 1], float hysteresis);

// The level for a squared distance d2, from the level `prev` the object had
// (MODEL_LOD_NONE or any value out of range: a first choice, no hysteresis).
// With hysteresis 0 it is the number of switch points d2 is above.
int model_lod_pick(const ModelLodBands *b, float d2, int prev);

// Where distances are measured from, and their scale: bias^2 for absolute
// distances, bias^2 / radius^2 for multiples of a size, 0 for level 0 always
typedef struct {
    vec3_t eye;
    float  scale;
    float  d2;                          // out: the last choice's squared distance, unscaled
} ModelLodEye;

// model_lod_pick() for an object at `at`: its squared distance from e->eye
// times e->scale (written unscaled to e->d2). MODEL_HOT_SELECT: the choice loops call
// it per object (four arguments: the o64 ABI passes no more in registers)
int model_lod_choose(const ModelLodBands *b, const vec3_t *at, ModelLodEye *e, int prev);

// A part's or a file's level from its name: "<base>_lod<k>" (k 1 .. 3, the
// last characters) is level k of <base>; any other name is level 0 of itself.
// *base_len (may be NULL): the length of <base>
int model_lod_name_level(const char *name, int *base_len);

// "<base>.t3dm" for level 0, "<base>_lod<k>.t3dm" for level k (base:
// "rom:/models/tree"). False, and an empty string, when it does not fit in n
bool model_lod_path(char *buf, size_t n, const char *base, int level);

// --- The scenery: one large model drawn by part --------------------------------

// A switching rule by name (model_scenery.h): an object whose name starts
// with `prefix` changes level at these distances, engine units from the
// camera: level 1 at distance[0], level 2 at distance[1], level 3 at
// distance[2]; an entry left 0 is twice the one before. The empty prefix ""
// matches every name (a catch-all: list it last); a NULL prefix, and a rule
// whose distance[0] is not above 0, are skipped
typedef struct {
    const char *prefix;
    float       distance[MODEL_LOD_MAX_LEVELS - 1];
} ModelLodRule;

// One part of the model as the planner reads it
typedef struct {
    const char *name;                   // the part's name: its Blender object's, shared by its materials
    ModelBox    box;                    // in the world (the scenery's placement applied)
    int16_t     material;               // -1: none
    uint16_t    triangles;
    bool        translucent;
    bool        decal;                  // opaque, drawn only where a surface drawn before it lies (Opaque Decal)
} ModelSceneryIn;

#define MODEL_SCENERY_ALWAYS 0xFFFF     // ModelSceneryPart.object of a part drawn at every distance

// A part as the frame sees it (24 bytes)
typedef struct {
    vec3_t   centre;                    // its sphere, from its box: what it is culled by
    float    radius;
    uint16_t part;                      // the model's part index
    uint16_t triangles;
    uint16_t object;                    // its object with levels, or MODEL_SCENERY_ALWAYS
    uint8_t  level;                     // its level in that object (MODEL_LOD_NONE: never drawn)
    uint8_t  translucent;
} ModelSceneryPart;

// An object with levels: every part of it, at every level and in every
// material, changes level by its one point and its one set of distances
typedef struct {
    vec3_t        at;                   // the centre of the box around its level-0 parts
    ModelLodBands bands;                // squared engine units
    uint8_t       level;                // this frame's (MODEL_LOD_NONE before the first choice)
} ModelSceneryObject;

// What the planner found, for the log
typedef struct {
    int objects;                        // objects with levels
    int opaque, translucent;            // parts of each kind
    int unpaired;                       // parts named as a coarser level of an object without a level 0: drawn always
    int skipped;                        // parts of a level after a missing one: never drawn
    int ruled;                          // objects with levels whose distances came from a rule
    int suspect;                        // parts named like a level that are not one ("_lod1.001", a
                                        //   Blender duplicate's; "_lod1x"; "_lod4"): objects of their own,
                                        //   drawn at every distance
} ModelSceneryPlan;

// The scenery's table and the frame's lists (model_scenery.c allocates them)
typedef struct {
    ModelSceneryPart   *part;           // parts entries: the opaque parts, then the translucent ones
    ModelSceneryObject *object;         // objects entries
    uint16_t           *list;           // parts entries: [0, opaque) this frame's opaque parts in table
                                        //   order, [opaque_parts, ...) its translucent ones, farthest first
    float              *key;            // translucent_parts entries: their squared distances
    uint16_t            parts, objects, opaque_parts, translucent_parts;
    // The next choice's options (model_scenery_pick()), the caller's to set
    float               scale;          // bias^2: distances times the bias; 0: every object at level 0
    bool                cull;           // the frustum test on
} ModelSceneryTable;

// One frame's figures, for a HUD
typedef struct {
    uint16_t opaque, translucent;       // parts listed for drawing
    uint16_t culled;                    // parts of the chosen levels the frustum test left out
    uint32_t triangles;                 // of the listed parts (before Tiny3D culls back faces)
    uint16_t objects_at[MODEL_LOD_MAX_LEVELS];  // objects with levels at each level
} ModelSceneryStats;

// Builds the table of n parts: t->part in draw order (the opaque parts by
// material, those without one first, then the opaque decals the same way,
// after every surface they may lie on, then the translucent ones; file order
// within a material), t->object the objects with levels. Parts are
// paired into an object by their name's base (model_lod_name_level()); an
// object has levels when it has a level 0 and a level 1; a level after a
// missing one is never drawn; a coarser level without a level 0 is drawn
// always. An object's distances: the first rule whose prefix starts its base
// name, else level 1 at `ratio` times the radius of its level-0 box (each
// further level at twice the distance before). t->part and t->list must hold
// n entries, t->object one per part named as a level 1 (an object with levels
// has one at least); t->parts, objects, opaque_parts and translucent_parts are
// set. The plan's counts in *plan (may be NULL).
void model_scenery_plan(ModelSceneryTable *t, const ModelSceneryIn *in, int n, const ModelLodRule *rules,
                        int rule_count, float ratio, float hysteresis, ModelSceneryPlan *plan);

// Forgets every object's level: the next choice has no hysteresis (after a
// camera cut, so that the new view does not inherit the old one's levels)
void model_scenery_forget_levels(ModelSceneryTable *t);

// One frame: each object's level by its squared distance from the camera
// times t->scale (bias^2; 0: level 0), then every part of its object's level
// that the camera's frustum holds (t->cull false: every one), listed in
// t->list: the opaque ones (the model's part indices) in table order, the
// translucent ones as table indices, for model_scenery_far_first(). A part
// drawn always has no level to match. Adds to *stats, which the caller zeroes.
void model_scenery_pick(ModelSceneryTable *t, const Camera *cam, ModelSceneryStats *stats);

// The n translucent parts model_scenery_pick() listed, farthest first from
// the camera (by their spheres' centres), as the model's part indices
void model_scenery_far_first(ModelSceneryTable *t, const Camera *cam, int n);

// Orders n entries by key, the largest first (back to front: the farthest
// translucent part or instance first); idx moves with its key. Insertion sort:
// cheap for the tens a frame shows, quadratic beyond. Not marked, like the
// rest of the translucent path: translucent objects are few (each one costs a
// blended fill and a draw of its own), and the placed block is small
void model_select_far_first(uint16_t *idx, float *key, int n);


// --- Instances: many copies of small models -------------------------------------

#define MODEL_INSTANCE_KINDS_MAX 32     // models or chains one table may hold (its counting sort's groups)

// Flags of an instance (model_instances.h): the first two are the game's
#define MODEL_INSTANCE_STATIC  0x01     // never moves: a matrix of the table's own, written once, no ring slot
#define MODEL_INSTANCE_HIDDEN  0x02     // not drawn
#define MODEL_SLOT_FREE        0x10     // the module's: an empty slot
#define MODEL_SLOT_BAD         0x20     // its transform is out of Tiny3D's range: not drawn
#define MODEL_SLOT_STALE       0x40     // its static matrix waits to be written (frames may still read the old)
#define MODEL_SLOT_USED        0x80     // its static matrix has been handed to a frame

// A model matrix in Tiny3D's fixed point: a T3DMat4FP's 64 bytes, which this
// file does not see (model_instances.c asserts the sizes match)
typedef struct {
    uint64_t w[8];
} __attribute__((aligned(16))) ModelMatrixFP;

// What the table keeps of a model or a LOD chain
typedef struct {
    vec3_t        centre;               // level 0's bounding sphere, model units
    float         radius;
    ModelLodBands bands;                // switch points in multiples of the instance's radius, squared
    uint8_t       opaque;               // bit k: level k has opaque parts
    uint8_t       translucent;          // bit k: level k has translucent parts
    uint16_t      generation;           // its levels' model generations summed when it was added (stale check)
} ModelInstanceKind;

// One instance (96 bytes, 16-aligned)
typedef struct {
    ModelMatrixFP fixed;                // its model matrix, as last set
    vec3_t        centre;               // its bounding sphere in the world
    float         radius;
    float         size2;                // 1 / radius^2: distances in multiples of its size (0: level 0)
    uint8_t       kind;
    uint8_t       flags;                // MODEL_INSTANCE_*, MODEL_SLOT_*
    uint8_t       level;                // its last choice's (MODEL_LOD_NONE before the first)
    uint8_t       hold;                 // frames a moved static instance still draws from the ring
} __attribute__((aligned(16))) ModelInstanceSlot;

// The table and the frame's lists (model_instances.c allocates them)
typedef struct {
    ModelInstanceSlot       *slot;      // capacity entries; count in use (free ones among them)
    const ModelInstanceKind *kind;      // kinds entries
    uint16_t                *visible;   // capacity: the choice's instances to draw, table order
    uint16_t                *far;       // capacity: those with translucent parts, farthest first
    float                   *key;       // capacity: their squared distances
    uint16_t                *group;     // kinds * MODEL_LOD_MAX_LEVELS + 1: instances per kind-and-level
                                        //   group, at [group + 1] (zeroed before each choice)
    const void             **mats;      // capacity: the placement's matrices in draw order (NULL: none)
    const void             **mat_of;    // capacity: the same by instance (NULL: not drawn this frame)
    uint16_t                *run_start; // capacity + 1: where each run of one kind and level starts in mats
    uint8_t                 *run_group; // capacity: each run's group, kind * MODEL_LOD_MAX_LEVELS + level
    ModelMatrixFP           *statics;   // capacity matrices of the static instances (uncached), or NULL
    uint16_t                 count, capacity;
    uint8_t                  kinds;
    // The next choice's options (model_instances_pick()), the caller's to set
    bool                     cull;      // the frustum test on
    bool                     new_frame; // the first choice of a frame: holds count down
    float                    scale;     // bias^2: distances times the bias; 0: every instance at level 0
    // What the choice found besides its lists
    bool                     chosen;    // a choice of the table as it is now exists: cleared by every change
    uint16_t                 moving;    // the visible instances that need a ring slot
    // The placement's (model_instances_plan(), model_instances_place())
    ModelMatrixFP           *ring;      // ring_n slots of the frame's ring for the moving instances
    uint16_t                 ring_n;
    bool                     ordered;   // by group (runs from the plan), else table order (a run each)
    uint16_t                 runs;
    uint16_t                 dropped;   // moving instances the ring had no slot for
} ModelInstanceTable;

typedef struct {
    uint16_t visible;                   // instances drawn (the opaque or the translucent parts of their level)
    uint16_t translucent;               // of them with translucent parts
    uint16_t moving;                    // of them with a matrix from the ring
    uint16_t culled;                    // left out by the frustum test
    uint16_t batches;                   // model draws for the opaque parts: one per run of a kind and level
    uint16_t dropped;                   // moving instances left out because the frame's ring had too few slots
    uint16_t at_level[MODEL_LOD_MAX_LEVELS];    // instances chosen at each level
    uint32_t triangles;                 // submitted (before Tiny3D culls back faces)
} ModelInstanceStats;

// Whatever changes the table (an instance added, removed, moved, shown or
// hidden, a kind added, the levels forgotten) calls this: the kept choice no
// longer describes the table, and the next draw chooses again. Choosing
// again in the same frame does not count a hold down twice (new_frame)
static inline void model_instances_changed(ModelInstanceTable *t) {
    t->chosen = false;
}

// A slot for a new instance: the first free one below t->count, else the next
// (t->count grows); -1 when the table is full. Its flags are cleared but for
// MODEL_SLOT_USED, which a removed instance's slot keeps: a frame may still
// read the static matrix there. The table changes (model_instances_changed())
int  model_instances_slot_take(ModelInstanceTable *t);

// Frees slot i (in use); t->count shrinks past the free slots at its end. The
// table changes
void model_instances_slot_release(ModelInstanceTable *t, int i);

// Whether slot i can be drawn as the last choice left it: in use, in range,
// not hidden, of a kind the table has, at a level its kind has. The placement
// and the draws index nothing with a slot that is not
static inline __attribute__((always_inline)) bool model_instances_drawable(const ModelInstanceTable *t, int i) {
    const ModelInstanceSlot *s = &t->slot[i];
    return !(s->flags & (MODEL_SLOT_FREE | MODEL_SLOT_BAD | MODEL_INSTANCE_HIDDEN)) && s->kind < t->kinds &&
           s->level < t->kind[s->kind].bands.levels;
}

// Whether slot i takes a ring slot when drawn: it moves, or it is a static
// one moved lately (its hold)
static inline __attribute__((always_inline)) bool model_instances_on_ring(const ModelInstanceSlot *s) {
    return !(s->flags & MODEL_INSTANCE_STATIC) || s->hold;
}

// One frame: every instance in use, not hidden and in range, culled by its
// sphere (t->cull false: none) and given its level by its squared distance
// times t->scale in multiples of its radius (scale 0, or one level: 0); in
// t->visible (table order), counted in t->group (which the caller zeroes
// first), those with translucent parts also in t->far with their squared
// distance as key (not yet ordered). t->new_frame: the first choice of a
// frame, which counts a moved static instance's hold down by one (at 0 its
// static matrix is marked stale, to be written when next drawn). Returns how
// many are visible; t->moving: how many of them need a ring slot. Writes
// stats->visible, translucent and culled (the levels are in t->group's counts)
int model_instances_pick(ModelInstanceTable *t, const Camera *cam, ModelInstanceStats *stats);

// The placement's plan, cold (a loop over the groups, and over the instances
// only when the ring is short): t->ring_n slots for the t->moving instances
// the choice wants on the ring. When it has fewer, the moving instances past
// the first ring_n (table order) are taken out of t->visible and the group
// counts (t->dropped); the static ones keep their order. Then, ordered: each
// group's start in t->group (a counting sort's prefix sums), the runs in
// t->run_start / run_group, and t->mats cleared (a place no instance fills is
// NULL, never a matrix of another frame); in table order: run k starts at
// place k. Once per choice (it turns t->group's counts into starts). Returns
// how many are left to place
int  model_instances_plan(ModelInstanceTable *t, int n, bool ordered);

// The frame's matrices, a placed loop: for each of the n instances the plan
// left, its static matrix (written first when it is stale) or the next of
// t->ring's slots with its matrix copied in, into t->mats at its group's next
// place (ordered) or at its own run's (table order: run_group and t->runs set here) and
// into t->mat_of. A slot that is not drawable (model_instances_drawable()), or
// a moving one past the ring's slots, gets no matrix (NULL) and no place.
// Returns how many got one; stats->moving: how many from the ring
int  model_instances_place(ModelInstanceTable *t, int n, ModelInstanceStats *stats);

// An instance's kind-and-level group (instances of one group draw as one run).
// Always inlined: marked loops call it per instance
static inline __attribute__((always_inline)) int model_instances_group(const ModelInstanceTable *t, int i) {
    return t->slot[i].kind * MODEL_LOD_MAX_LEVELS + t->slot[i].level;
}

#endif

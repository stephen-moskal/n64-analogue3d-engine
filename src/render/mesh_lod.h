#ifndef MESH_LOD_H
#define MESH_LOD_H

/*
 * Mesh levels of detail (ROADMAP_v2 Phase 3 S10, docs/LOD.md).
 *
 * A MeshLOD is a chain of up to four meshes of one object, level 0 the full
 * detail, each next level coarser. A level is chosen per object from how far
 * the object is in units of its own size: distance / world bounding radius,
 * so a boulder scaled up switches farther away than a small one. Level k is
 * used from ratio[k] on, and the switch has hysteresis: going coarser needs
 * ratio[k] * (1 + h), coming back needs ratio[k] * (1 - h), so an object that
 * sits on a boundary keeps its level instead of flipping frame to frame.
 * Everything is compared squared: no sqrtf per object.
 *
 * Selection runs in a scene's update and writes the one `const Mesh *` the
 * draw loops read (the demo's ObjectData, the benchmark's instance table);
 * mesh_draw() and the pinned draw loops know nothing about LOD.
 *
 * Chains load from rom:/meshes/ by name: <name>.mesh is level 0, then
 * <name>_lod1.mesh, <name>_lod2.mesh, ... while they exist (sources
 * assets/meshes/<name>_lod<k>.json, built by the Makefile's mesh rule). A
 * chain can also start from a mesh the caller built in C and load its
 * coarser levels from files.
 *
 * Pure C (no rendering dependencies): host-tested in tests/host/test_mesh_lod.c.
 */

#include <stdbool.h>
#include <stddef.h>
#include "mesh.h"
#include "mesh_load.h"
#include "../math/vec3.h"

#define MESH_LOD_MAX_LEVELS       4
#define MESH_LOD_DEFAULT_RATIO    8.0f    // level 1 from 8 radii away (~26 px radius at 60 deg, 240 lines)
#define MESH_LOD_DEFAULT_HYSTERESIS 0.1f  // +-10 % around each switch ratio

typedef struct {
    const Mesh *level[MESH_LOD_MAX_LEVELS];   // [0] full detail; count entries
    int    count;
    float  ratio[MESH_LOD_MAX_LEVELS];        // level k from distance/radius >= ratio[k] (k >= 1; [0] unused)
    float  hysteresis;
    // Derived (mesh_lod_set_ratio): squared switch points, times the squared world radius
    float  up_sq[MESH_LOD_MAX_LEVELS];        // k-1 -> k at (ratio[k] (1 + h))^2
    float  down_sq[MESH_LOD_MAX_LEVELS];      // k -> k-1 below (ratio[k] (1 - h))^2
    float  mid_sq[MESH_LOD_MAX_LEVELS];       // ratio[k]^2: a first pick (no previous level)
    // Level 0's local bounds: every level is measured against them, so the
    // metric does not change with the level drawn
    vec3_t center;
    float  radius;
} MeshLOD;

// The viewer, once per frame: where distances are measured from, and the
// global bias (> 1: coarser levels sooner, a performance setting; < 1: later)
typedef struct {
    vec3_t eye;
    float  bias_sq;
} MeshLodEye;

// An empty chain with the default hysteresis
void mesh_lod_init(MeshLOD *lod);

// Appends a level (the first one added is level 0, its bounds the chain's).
// Its switch ratio defaults to MESH_LOD_DEFAULT_RATIO for level 1 and twice
// the previous level's after that. Returns the level, or -1 when the chain is
// full or mesh is NULL.
int  mesh_lod_add(MeshLOD *lod, const Mesh *mesh);

// Level k (1 .. count-1) is used from distance / radius >= ratio. Ratios
// must grow with the level: one that does not is raised to the previous
// level's (returns false then; also for k out of range).
bool mesh_lod_set_ratio(MeshLOD *lod, int level, float ratio);

// Hysteresis h (0 .. 0.5): the fraction of each ratio the switch moves by
// (clamped to the range).
void mesh_lod_set_hysteresis(MeshLOD *lod, float h);

static inline MeshLodEye mesh_lod_eye(vec3_t eye, float bias) {
    return (MeshLodEye){.eye = eye, .bias_sq = bias * bias};
}

// The level for an object whose bounding centre is dist_sq away (squared,
// already times the bias squared) and whose world bounding radius squared is
// radius_sq. prev: the level it had, or -1 (out of range) for a first pick
// without hysteresis (the plain ratios).
int  mesh_lod_select(const MeshLOD *lod, float dist_sq, float radius_sq, int prev);

// The same from an object's transform: level 0's bounding sphere placed at
// pos and scaled by scale (its centre offset scaled per axis, the radius by
// the largest axis; rotation ignored: it moves an off-centre sphere by at
// most its offset, well inside the hysteresis for meshes built around
// their origin).
int  mesh_lod_pick(const MeshLOD *lod, const MeshLodEye *eye, const vec3_t *pos,
                   const vec3_t *scale, int prev);

// The level `mesh` is in this chain, or -1
int  mesh_lod_level_of(const MeshLOD *lod, const Mesh *mesh);

// --- Many objects of one size ---

// One chain's switch points for one scale and bias, as plain squared
// distances from the eye to the object's origin (the bounding centre's
// offset is folded into the eye). For a loop over many objects of one chain
// at one scale, such as Bench = LOD's field: per object a squared distance
// and two compares, no call. Picks the same levels as mesh_lod_pick() but
// for the rounding of a product exactly on a switch point.
typedef struct {
    float  up[MESH_LOD_MAX_LEVELS];       // level k-1 -> k from dist_sq >= up[k] (k >= 1)
    float  down[MESH_LOD_MAX_LEVELS];     // level k -> k-1 below down[k]
    float  mid[MESH_LOD_MAX_LEVELS];      // a first pick: level k from mid[k]
    vec3_t offset;                        // level 0's bounding centre, scaled
    int    count;
} MeshLodBands;

void mesh_lod_bands(MeshLodBands *b, const MeshLOD *lod, const vec3_t *scale, float bias);

// The eye for mesh_lod_band_select's distances: the camera position minus
// the bands' centre offset
static inline vec3_t mesh_lod_band_eye(const MeshLodBands *b, vec3_t eye) {
    return (vec3_t){eye.x - b->offset.x, eye.y - b->offset.y, eye.z - b->offset.z};
}

// dist_sq: from mesh_lod_band_eye() to the object's position, squared
static inline int mesh_lod_band_select(const MeshLodBands *b, float dist_sq, int prev) {
    int n = b->count, level = prev;
    if ((unsigned)prev >= (unsigned)n) {
        level = 0;
        while (level + 1 < n && dist_sq >= b->mid[level + 1]) level++;
        return level;
    }
    while (level + 1 < n && dist_sq >= b->up[level + 1]) level++;
    while (level > 0 && dist_sq < b->down[level]) level--;
    return level;
}

// Triangles in a finalized mesh
static inline int mesh_lod_triangles(const Mesh *mesh) {
    return mesh ? mesh->index_count / 3 : 0;
}

// --- Chains from files ---

typedef struct {
    MeshLOD        lod;
    Mesh           mesh[MESH_LOD_MAX_LEVELS];     // the levels loaded here
    bool           owned[MESH_LOD_MAX_LEVELS];    // mesh[k] holds a loaded level (freed by mesh_lod_chain_free)
    MeshLoadStatus status[MESH_LOD_MAX_LEVELS];   // the last load's status per level
    int            file_bytes[MESH_LOD_MAX_LEVELS];
    char           name[32];                      // the chain's base name
    bool           ended;                         // no further level (missing file or failed load)
} MeshLodChain;

// "<dir>/<name>.mesh" for level 0, "<dir>/<name>_lod<k>.mesh" for level k.
// Returns false (and an empty string) when it does not fit in n bytes.
bool mesh_lod_path(char *buf, size_t n, const char *dir, const char *name, int level);

// Whether a file name is a coarser level, "<name>_lod<digits>.mesh" (a list
// of meshes, such as Bench = Assets', shows each object once, by level 0)
bool mesh_lod_is_level_file(const char *file);

// Starts a chain named `name` (at most 31 characters). With base == NULL the
// next load reads level 0 from <name>.mesh; with a base mesh (built by the
// caller, not owned by the chain) level 0 is that mesh and the loads start at
// <name>_lod1.mesh. Holds no memory: mesh_lod_chain_free() is still safe.
void mesh_lod_chain_begin(MeshLodChain *c, const char *name, const Mesh *base);

// Loads the chain's next level through mesh_load() (call after scene_init(),
// like any mesh load: it allocates and takes the next geometry colours).
// Returns false when there is nothing more to load: no file for the next
// level, the chain full, or an earlier load failed (`ended`). Otherwise true
// with *status the load's status: a level that failed to load is freed and
// ends the chain, except level 0, which stays as an empty mesh that draws
// nothing (so the chain always has a level 0 once one was tried).
bool mesh_lod_chain_load_next(MeshLodChain *c, const char *dir, MeshTextureResolver resolve,
                              void *ctx, MeshLoadStatus *status);

// Every level there is: begin + load_next until it returns false. Returns
// the level count: 0 when level 0's file is missing (check it: level[0] is
// NULL then).
int  mesh_lod_chain_load(MeshLodChain *c, const char *dir, const char *name, const Mesh *base,
                         MeshTextureResolver resolve, void *ctx);

// Frees the levels loaded here and empties the chain (a base mesh is the
// caller's). Safe on a chain that holds nothing.
void mesh_lod_chain_free(MeshLodChain *c);

#endif

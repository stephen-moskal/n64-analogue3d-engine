#ifndef HEIGHTFIELD_H
#define HEIGHTFIELD_H

/*
 * Height fields: terrain as a regular grid of 16-bit heights over a rectangle
 * of the world (docs/TERRAIN.md). Pure arithmetic, host-tested
 * (tests/host/test_heightfield.c); no allocation except heightfield_load().
 *
 * The grid: `cols` x `rows` samples, `spacing` world units apart, sample
 * (0, 0) at (origin_x, origin_z); column i lies at x = origin_x + i * spacing,
 * row j at z = origin_z + j * spacing (rows run along +z). A sample s stands
 * for the height height_base + s * height_scale; HEIGHTFIELD_HOLE stands for
 * no ground: the (up to) four cells around such a sample are holes.
 *
 * The surface between four samples is bilinear, and every query agrees with
 * it: the height, the normal and the slope come from the same patch the rays
 * hit exactly (a quadratic per cell crossed). Seen from above it is the
 * ground; everything under it is solid, so a ray that starts below the
 * surface hits at its origin, and a sphere below it overlaps.
 *
 * Outside the rectangle (HeightField.edge): HEIGHTFIELD_EDGE_NONE (default)
 * there is no ground; HEIGHTFIELD_EDGE_CLAMP the edge's height continues
 * outward for the point queries and for vertical rays (what a physics body's
 * ground ray is), while slanted rays end at the rectangle.
 *
 * Solids: a field may carry the obstacles that stand on it, posts (vertical
 * cylinders: trunks, pillars) and boxes (walls), from its file or its
 * definition. Rays and sphere tests against the field include them, and the
 * walker (walker.h) slides along them; a field holds up to
 * HEIGHTFIELD_MAX_POSTS and HEIGHTFIELD_MAX_BOXES of them, past the collision
 * world's COLLISION_MAX_COLLIDERS (a forest).
 *
 * tools/heightfield_build.py reads the limits and the file's constants below.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "../math/vec3.h"
#include "collision.h"

// --- Limits (#ifndef: a game overrides one with -D in its CFLAGS and a clean build) ---

#ifndef HEIGHTFIELD_MAX_SIDE
#define HEIGHTFIELD_MAX_SIDE     1024       // samples along x or z (2 at least)
#endif
#ifndef HEIGHTFIELD_MAX_SAMPLES
#define HEIGHTFIELD_MAX_SAMPLES  65536      // samples per field: 128 KB of heights
#endif
#ifndef HEIGHTFIELD_MAX_POSTS
#define HEIGHTFIELD_MAX_POSTS    1024       // posts per field
#endif
#ifndef HEIGHTFIELD_MAX_BOXES
#define HEIGHTFIELD_MAX_BOXES    256        // boxes per field
#endif

// A sample with no ground (the cells around it are holes)
#define HEIGHTFIELD_HOLE         (-32768)

// The file (rom:/terrain/<name>.hf, written by tools/heightfield_build.py;
// the byte layout is in docs/TERRAIN.md, "The file")
#define HEIGHTFIELD_FILE_MAGIC   "HFD1"
#define HEIGHTFIELD_FILE_VERSION 1
#define HEIGHTFIELD_FILE_HEADER  40         // bytes before the samples
#define HEIGHTFIELD_FILE_POST    20         // bytes per post: x, z, radius, y0, y1 (floats)
#define HEIGHTFIELD_FILE_BOX     24         // bytes per box: min x, y, z, max x, y, z (floats)

// How far the bounds of a clamped field reach (world units): its collider's
// box, and the depth of the solid under any field
#define HEIGHTFIELD_FAR          1e9f

typedef enum {
    HEIGHTFIELD_EDGE_NONE,      // outside the rectangle there is no ground
    HEIGHTFIELD_EDGE_CLAMP,     // outside, the nearest edge point's height (point queries, vertical rays)
} HeightFieldEdge;

// A vertical cylinder standing on the field, world units
typedef struct {
    float x, z;                 // its axis
    float radius;
    float y0, y1;               // bottom and top
} HeightFieldPost;

typedef struct HeightField {
    const int16_t *samples;     // cols * rows, row-major, row 0 first; NULL: an empty field
    uint16_t cols, rows;        // 0, 0: empty (every query answers "no ground")
    uint16_t post_count, box_count;
    float origin_x, origin_z;   // world x, z of sample (0, 0)
    float spacing, inv_spacing; // world units between neighbouring samples, and 1 / it
    float height_scale;         // world units per sample step
    float height_base;          // world height of sample value 0
    float min_y, max_y;         // the lowest and highest sample (holes left out), world units
    const HeightFieldPost *posts;
    const ColliderAABB *boxes;
    HeightFieldEdge edge;       // set it before registering the field's collider, or call
                                // collision_update_heightfield() after changing it (its broadphase box)
    void *block;                // heightfield_load()'s one allocation (NULL over a caller's arrays)
    uint32_t block_bytes;
} HeightField;

#define HEIGHTFIELD_EMPTY ((HeightField){0})

// A field over arrays the caller keeps (a field made at run time, or a static
// table): heightfield_init() copies the numbers, not the arrays.
typedef struct {
    const int16_t *samples;     // cols * rows, row 0 first (rows run along +z)
    int cols, rows;             // 2..HEIGHTFIELD_MAX_SIDE each, at most HEIGHTFIELD_MAX_SAMPLES
    float origin_x, origin_z;
    float spacing;              // > 0
    float height_scale;         // > 0
    float height_base;
    HeightFieldEdge edge;
    const HeightFieldPost *posts;
    int post_count;
    const ColliderAABB *boxes;
    int box_count;
} HeightFieldDef;

// One Blender unit (MODEL_SCALE, 64 engine units) between samples, a height
// step of one engine unit, no ground outside. Name only what differs:
//   heightfield_init(&hf, &HEIGHTFIELD_DEF(.samples = h, .cols = 17, .rows = 17));
#define HEIGHTFIELD_DEF_DEFAULT_FIELDS \
    .spacing = 64.0f, .height_scale = 1.0f, .height_base = 0.0f, .edge = HEIGHTFIELD_EDGE_NONE
#define HEIGHTFIELD_DEF(...) ((HeightFieldDef){HEIGHTFIELD_DEF_DEFAULT_FIELDS, __VA_ARGS__})

// --- Making and freeing ---

// True and a field over def's arrays; false, a log line (debug builds) and an
// empty field when the definition breaks a limit (sizes, spacing, scale,
// counts, a NULL array with a count, a value that is infinite, NaN or
// denormal). Solids are checked as the loader checks them (a post's radius
// above 0 and its top not below its bottom, a box's max not below its min,
// finite numbers): when one is not, that kind of solid is left out (the
// field keeps its heights and the other kind) and debug builds log it once
bool heightfield_init(HeightField *hf, const HeightFieldDef *def);

typedef enum {
    HEIGHTFIELD_LOAD_OK,
    HEIGHTFIELD_LOAD_IO,        // no such file, or it could not be read
    HEIGHTFIELD_LOAD_FORMAT,    // not an HFD1 file, or its size or numbers do not add up
    HEIGHTFIELD_LOAD_VERSION,   // a version this engine does not read
    HEIGHTFIELD_LOAD_LIMIT,     // past a HEIGHTFIELD_MAX_* limit
    HEIGHTFIELD_LOAD_NOMEM,
} HeightFieldLoadStatus;

// Loads rom:/terrain/<name>.hf (any path fopen() opens) into one allocation.
// Anything but OK leaves an empty field, which every query answers safely,
// and a log line (debug builds); never an assert. Free with heightfield_free().
HeightFieldLoadStatus heightfield_load(HeightField *hf, const char *path);
// The same from a file's bytes in memory: the field takes `data` (a malloc()ed
// block of `size` bytes) and frees it in heightfield_free(), also when the
// parse fails (then at once)
HeightFieldLoadStatus heightfield_parse(HeightField *hf, void *data, size_t size);
const char *heightfield_load_status_name(HeightFieldLoadStatus status);
// Frees what heightfield_load() allocated (nothing for a field over a
// caller's arrays) and leaves the field empty. Remove its collider first.
void heightfield_free(HeightField *hf);

static inline bool heightfield_is_empty(const HeightField *hf) {
    return !hf || !hf->samples || hf->cols < 2 || hf->rows < 2;
}

// The heap a loaded field holds: the file (header, samples, solids)
static inline size_t heightfield_bytes(const HeightField *hf) { return hf ? hf->block_bytes : 0; }

// --- Point queries ---

typedef enum {
    HEIGHTFIELD_OVER,           // over the field's ground
    HEIGHTFIELD_HOLE_CELL,      // inside the rectangle, over a hole
    HEIGHTFIELD_OUTSIDE,        // outside the rectangle (an EDGE_CLAMP field answers OVER instead)
} HeightFieldWhere;

typedef struct {
    float height;               // world y of the ground
    vec3_t normal;              // unit, pointing up
    float slope;                // rise over run along the steepest direction (0 flat, 1 = 45 degrees)
    float grad_x, grad_z;       // dy/dx and dy/dz: the steepest way up is (grad_x, grad_z)
} HeightFieldSample;

HeightFieldWhere heightfield_where(const HeightField *hf, float x, float z);
// Moves (x, z) to the nearest point of the field's rectangle (unchanged
// inside it); false for an empty field (then unchanged). Keeps a flyer or a
// spawn point over the field, whatever its edge rule
bool heightfield_clamp_point(const HeightField *hf, float *x, float *z);
// The ground's height under (x, z); false where there is none (a hole, outside
// an EDGE_NONE field, an empty field), *out_y unchanged then
bool heightfield_height(const HeightField *hf, float x, float z, float *out_y);
// Height, normal and slope under (x, z); false where there is no ground
bool heightfield_sample(const HeightField *hf, float x, float z, HeightFieldSample *out);

// --- Rays and spheres ---

// The nearest hit of the ray on the surface or a solid within max_distance,
// as collision_ray_aabb() reports it (distance, point, normal; depth 0). A ray
// that starts on or under the surface hits at distance 0 with the normal of
// the ground above its origin (to look along the ground, start a hair above
// it). A max_distance that is infinite or past HEIGHTFIELD_FAR counts as
// HEIGHTFIELD_FAR; a ray whose origin or direction is not finite hits nothing.
// Cost: a quadratic per cell crossed (cells whose four heights lie below the
// ray are skipped), plus a 2D test per solid.
bool heightfield_raycast(const HeightField *hf, const Ray *ray, CollisionResult *out);
// The surface alone, without the solids
bool heightfield_raycast_surface(const HeightField *hf, const Ray *ray, CollisionResult *out);
// Whether a sphere reaches into the ground or a solid: against the ground,
// the plane that touches the surface under the sphere's centre (exact on a
// planar cell, close on a curved one); depth along that normal; `out` may be
// NULL. The normal points from the field toward the sphere.
bool heightfield_overlap_sphere(const HeightField *hf, const ColliderSphere *sphere, CollisionResult *out);

// --- The collider kind ---

// Registers the field with a collision world (COLLIDER_HEIGHTFIELD, static):
// collision_raycast() hits it, so physics bodies rest on it and the camera's
// collision keeps out of it; collision_test_all() and
// collision_overlap_sphere() test spheres against it. The field must outlive
// the collider (remove it with collision_remove() before heightfield_free();
// the next scene_init() empties the scene's world). -1 when the world is full
// or the field is empty.
int collision_add_heightfield(CollisionWorld *world, const HeightField *hf,
                              uint16_t layer, uint16_t mask, void *userdata);
// The field a collider holds; NULL for other kinds
const HeightField *collision_collider_heightfield(const Collider *c);
// Recomputes a field collider's broadphase box from its field, after the
// field's `edge` changed (an EDGE_CLAMP field's box reaches sideways to
// HEIGHTFIELD_FAR, an EDGE_NONE field's ends at its rectangle). Not a field
// collider: nothing
void collision_update_heightfield(CollisionWorld *world, int handle);

#endif

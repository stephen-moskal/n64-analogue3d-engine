#ifndef COLLISION_H
#define COLLISION_H

#include <stdbool.h>
#include <stdint.h>
#include "../math/vec3.h"

// --- Limits ---

#define COLLISION_MAX_COLLIDERS  64
#define COLLISION_MAX_RESULTS    32
#define COLLISION_LAYER_DEFAULT  0x0001
#define COLLISION_LAYER_ENV      0x0002  // Environment/geometry (walls, floors)
#define COLLISION_LAYER_ALL      0xFFFF

// --- Shape types ---

typedef enum {
    COLLIDER_SPHERE,
    COLLIDER_AABB,
    // Kinds whose shape lives outside the collider (Collider.shape.external):
    // the collider holds a pointer to it and the functions that test it, so a
    // game that registers none links none of their code
    COLLIDER_HEIGHTFIELD,   // terrain: heightfield.h, collision_add_heightfield()
} ColliderType;

typedef struct {
    vec3_t center;
    float radius;
} ColliderSphere;

typedef struct {
    vec3_t min;
    vec3_t max;
} ColliderAABB;

typedef struct {
    vec3_t origin;
    vec3_t direction;     // Must be normalized
    float max_distance;
} Ray;

struct CollisionResult;

// The tests of an external kind (COLLIDER_HEIGHTFIELD ...), given the shape's
// data. raycast fills `out` as collision_ray_aabb() does; overlap_sphere as
// collision_sphere_aabb() does, the normal from the shape toward the sphere,
// `out` may be NULL
typedef struct ColliderShapeOps {
    bool (*raycast)(const void *shape, const Ray *ray, struct CollisionResult *out);
    bool (*overlap_sphere)(const void *shape, const ColliderSphere *sphere, struct CollisionResult *out);
} ColliderShapeOps;

// --- Collision result ---

typedef struct CollisionResult {
    bool hit;
    vec3_t point;         // Contact point (world space)
    vec3_t normal;        // Contact normal (from B toward A)
    float depth;          // Penetration depth (overlap tests)
    float distance;       // Hit distance (raycasts)
    int id_a;             // Collider handle A
    int id_b;             // Collider handle B
} CollisionResult;

// --- Collider ---

typedef struct {
    ColliderType type;
    union {
        ColliderSphere sphere;
        ColliderAABB aabb;
        struct {                        // COLLIDER_HEIGHTFIELD and later external kinds
            const void *data;           // the shape (a HeightField ...), owned by the caller
            const ColliderShapeOps *ops;
        } external;
    } shape;
    ColliderAABB bounds;  // World-space AABB for broadphase
    uint16_t layer;       // What layer this collider is on (bitmask)
    uint16_t mask;        // What layers it tests against (bitmask)
    bool is_static;       // Static-static pairs are skipped
    bool is_trigger;      // Triggers report overlap but no physical response
    bool active;          // Slot in use
    void *userdata;       // Pointer back to game object (opaque)
} Collider;
// The external kinds fit the union as it was: Collider keeps its 64 bytes
_Static_assert(sizeof(((Collider *)0)->shape) == sizeof(ColliderAABB), "Collider.shape keeps its size");

static inline bool collider_is_external(const Collider *c) { return c->type >= COLLIDER_HEIGHTFIELD; }

// --- Collision world ---

typedef struct CollisionWorld {
    Collider colliders[COLLISION_MAX_COLLIDERS];
    int count;
    int high;           // one past the highest active slot: bound for every scan (D14)
    CollisionResult results[COLLISION_MAX_RESULTS];
    int result_count;
} CollisionWorld;

// --- World lifecycle ---
void collision_world_init(CollisionWorld *world);

// --- Collider management ---
// Returns handle (index) or -1 if full (COLLISION_MAX_COLLIDERS; debug builds
// log the first time). `mask` 0 tests against nothing: COLLISION_LAYER_ALL
// tests against every layer.
int  collision_add_sphere(CollisionWorld *world, vec3_t center, float radius,
                          uint16_t layer, uint16_t mask, void *userdata);
int  collision_add_aabb(CollisionWorld *world, vec3_t min, vec3_t max,
                        uint16_t layer, uint16_t mask, void *userdata);
// An external kind (type >= COLLIDER_HEIGHTFIELD): `data` stays the caller's
// and must outlive the collider; `bounds` is its world-space box. Static from
// the start (it does not move: collision_update_* leave it alone). Kinds call
// it from their own add function (collision_add_heightfield()); -1 when full
// or when the shape, `ops` or either of its tests is NULL (debug builds log it once)
int  collision_add_external(CollisionWorld *world, ColliderType type, const void *data,
                            const ColliderShapeOps *ops, ColliderAABB bounds,
                            uint16_t layer, uint16_t mask, void *userdata);
void collision_remove(CollisionWorld *world, int handle);
void collision_set_static(CollisionWorld *world, int handle, bool is_static);
void collision_set_trigger(CollisionWorld *world, int handle, bool is_trigger);

// --- Position updates ---
void collision_update_sphere(CollisionWorld *world, int handle, vec3_t center);
void collision_update_aabb(CollisionWorld *world, int handle, vec3_t min, vec3_t max);

// --- Queries ---
// Test all pairs, fill results buffer. Returns number of collisions, at most
// COLLISION_MAX_RESULTS: pairs past it are not reported that frame (debug
// builds log the first time the buffer fills).
int  collision_test_all(CollisionWorld *world);

// Test a single pair
bool collision_test_pair(const Collider *a, const Collider *b, CollisionResult *out);

// Overlap query: find all colliders overlapping a sphere
int  collision_overlap_sphere(const CollisionWorld *world, vec3_t center, float radius,
                              uint16_t mask, int *out_handles, int max_results);

// --- Raycasting ---
// Cast ray against all colliders matching mask. Returns closest hit.
bool collision_raycast(const CollisionWorld *world, const Ray *ray,
                       uint16_t mask, CollisionResult *out);

// Cast ray against a single collider
bool collision_raycast_single(const Collider *collider, const Ray *ray,
                              CollisionResult *out);

// --- Individual shape tests (usable standalone) ---
bool collision_sphere_sphere(const ColliderSphere *a, const ColliderSphere *b,
                             CollisionResult *out);
bool collision_aabb_aabb(const ColliderAABB *a, const ColliderAABB *b,
                         CollisionResult *out);
bool collision_sphere_aabb(const ColliderSphere *s, const ColliderAABB *b,
                           CollisionResult *out);
bool collision_ray_sphere(const Ray *ray, const ColliderSphere *sphere,
                          CollisionResult *out);
bool collision_ray_aabb(const Ray *ray, const ColliderAABB *aabb,
                        CollisionResult *out);
bool collision_ray_triangle(const Ray *ray, const vec3_t *v0, const vec3_t *v1,
                            const vec3_t *v2, CollisionResult *out);

// --- Utility ---
ColliderAABB collision_aabb_from_points(const vec3_t *points, int count);
ColliderSphere collision_sphere_from_aabb(const ColliderAABB *aabb);

#endif

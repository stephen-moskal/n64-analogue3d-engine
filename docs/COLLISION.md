# Collision Detection

A layer-based collision system supporting sphere, AABB and height-field colliders, overlap queries, and raycasting. Runs entirely on the CPU. Terrain (height fields, the walker) has a page of its own: [TERRAIN.md](TERRAIN.md).

## Quick start

Every scene owns a collision world (`scene->collision`). `scene_init()` empties it before `on_init`, where a scene adds its colliders; `scene_update()` moves the colliders attached to objects and runs the pair tests after `on_update`, so the results a scene reads in `on_update` are those of the previous frame. A wall, a trigger zone, and a collider that follows an object:

```c
#include "../scene/scene.h"
#include "../render/floor.h"

static int trigger = -1;

static void my_init(Scene *scene) {
    CollisionWorld *w = &scene->collision;
    int wall = collision_add_aabb(w, (vec3_t){-200.0f, FLOOR_Y, -10.0f}, (vec3_t){200.0f, 0.0f, 10.0f},
                                  COLLISION_LAYER_ENV, COLLISION_LAYER_ALL, NULL);   // -1 when full
    collision_set_static(w, wall, true);         // static-static pairs are skipped
    trigger = collision_add_sphere(w, (vec3_t){0.0f, FLOOR_Y + 40.0f, 300.0f}, 40.0f,
                                   COLLISION_LAYER_DEFAULT, COLLISION_LAYER_DEFAULT, NULL);
    collision_set_trigger(w, trigger, true);     // reports overlaps, no response

    SceneObject crate = {.position = {0.0f, FLOOR_Y + 20.0f, 0.0f}, .scale = {20.0f, 20.0f, 20.0f},
                         .active = true, .visible = true};
    int idx = scene_add_object(scene, &crate);
    scene_object_set_collider(scene, idx,        // follows the object; removed with it
        collision_add_sphere(w, crate.position, 20.0f, COLLISION_LAYER_DEFAULT, COLLISION_LAYER_DEFAULT, NULL));
}

static void my_update(Scene *scene, float dt) {
    (void)dt;
    const CollisionWorld *w = &scene->collision;
    for (int i = 0; i < w->result_count; i++) {  // last frame's overlapping pairs
        const CollisionResult *r = &w->results[i];
        if (r->id_a == trigger || r->id_b == trigger) {
            // something entered the zone
        }
    }
    Ray down = {.origin = {0.0f, 200.0f, 0.0f}, .direction = {0.0f, -1.0f, 0.0f}, .max_distance = 400.0f};
    CollisionResult hit;
    if (collision_raycast(w, &down, COLLISION_LAYER_ENV, &hit)) {
        // hit.point, hit.normal, hit.distance
    }
}
```

Nothing to free: the next `scene_init()` empties the world, and `scene_remove_object()` removes an attached collider with its object. Limits: `COLLISION_MAX_COLLIDERS` (64) colliders and `COLLISION_MAX_RESULTS` (32) pairs per frame per scene (`src/collision/collision.h:10-11`; [Limits](#limits)); layers are the 16 bits of a mask.

## Overview

The collision system manages a world of up to 64 colliders. Each frame, `collision_test_all()` performs broadphase AABB culling followed by narrowphase shape tests for all active pairs. Results are stored in a flat buffer for game logic to query.

```
collision_test_all()
├── For each pair (i, j) of slots below world->high:
│   ├── Skip inactive, skip static-static
│   ├── Layer mask test: (a.layer & b.mask) && (b.layer & a.mask)
│   ├── Broadphase: AABB overlap test
│   └── Narrowphase: shape-specific test
└── Results stored in world->results[] (up to 32)
```

A collider handle is its slot index. `collision_add_*()` takes the lowest free slot, and `CollisionWorld.high` is one past the highest active slot: `collision_test_all()`, `collision_raycast()`, `collision_overlap_sphere()` and the camera's push-out loop scan only the slots below it, so a world with a few colliders costs a few iterations, not 64. Removing the top collider lowers `high`; a hole below it is skipped as inactive.

## Collider Types

### Sphere

```c
typedef struct {
    vec3_t center;
    float radius;
} ColliderSphere;
```

Defined by center point and radius. Ideal for characters, projectiles, and objects with roughly uniform extent.

### AABB (Axis-Aligned Bounding Box)

```c
typedef struct {
    vec3_t min;
    vec3_t max;
} ColliderAABB;
```

Defined by min/max corners. Ideal for walls, floors, platforms, and rectangular regions.

### Height field (Phase 4 H1)

```c
int collision_add_heightfield(CollisionWorld *world, const HeightField *hf,
                              uint16_t layer, uint16_t mask, void *userdata);
```

Terrain: a grid of heights loaded from the ROM, with the posts and boxes that stand on it ([TERRAIN.md](TERRAIN.md)). The collider points at the caller's `HeightField`, which must outlive it; it is static and does not move (`collision_update_*()` leave it alone, `scene_object_set_collider()` refuses a field's handle and logs once, `scene_sync_colliders()` skips it). Raycasts hit its surface and solids, `collision_test_all()` and `collision_overlap_sphere()` test spheres against it (against boxes and other fields nothing is reported), physics bodies rest on it and the camera's collision keeps out of it. Its broadphase box reaches far below the surface: everything under the ground is solid. The box is computed when the field is registered: after changing the field's `edge`, call `collision_update_heightfield(world, handle)`.

It is an **external** kind: `Collider.shape.external` holds a pointer to the shape and a `ColliderShapeOps` (its ray and sphere tests), so `Collider` keeps its 64 bytes and a game that registers none links none of its code. A new kind adds a `COLLIDER_*` value after `COLLIDER_HEIGHTFIELD` and calls `collision_add_external(world, type, data, &ops, bounds, layer, mask, userdata)`; a call without the shape or without both tests is refused (-1, logged once).

### From a model's parts (Phase 4 T5b)

A Tiny3D model's parts carry boxes; `model_colliders_add(world, &model, &placement, &MODEL_COLLIDER_DEF(...), handles, n)` (`model/model_collider.h`, builds with Tiny3D on) turns the parts it selects (by index, the whole model, or every part whose name starts with a prefix such as `col_`) into spheres and boxes of this world, placed by the model's matrix; `model_object_collider()` gives a model scene object one collider that moves with it. Parts that exist only as colliders are hidden from drawing at load (`model_hide_parts()`). The boxes stay axis-aligned: a turned part becomes the box around it, or the sphere around it. How, with the Tiny3D example's gate: [MODELS.md](MODELS.md#16-colliders-from-a-models-parts).

**Which route when:** a few props a ball or a character meets (a gate, a wall, a crate): colliders from the model's parts, one slot of the 64 each. Ground with slopes: a height field. Many static obstacles on a terrain (trunks, walls of a town): the height field's posts and boxes ([TERRAIN.md](TERRAIN.md#solids-posts-and-boxes)), which take no slot. Shadows find their ground in this world too (`shadow_ground_world()`, [LIGHTING.md](LIGHTING.md#shadows-on-other-ground)): keep colliders that are not ground off its layers.

## Collision Layers

Layers use 16-bit bitmasks to control which colliders interact:

| Constant | Value | Purpose |
|----------|-------|---------|
| `COLLISION_LAYER_DEFAULT` | `0x0001` | General game objects |
| `COLLISION_LAYER_ENV` | `0x0002` | Environment geometry (walls, floors) |
| `COLLISION_LAYER_ALL` | `0xFFFF` | Match everything |

Each collider has two bitmasks:
- **`layer`** — What layer(s) this collider belongs to
- **`mask`** — What layer(s) this collider tests against

A pair is tested only if `(a.layer & b.mask) && (b.layer & a.mask)`.

### Example: Camera Collision

The camera collision system uses layers to avoid colliding with the object being orbited:

```c
// Cube: DEFAULT only (camera ignores it)
collision_add_sphere(&world, center, radius,
    COLLISION_LAYER_DEFAULT, COLLISION_LAYER_DEFAULT, NULL);

// Ground: DEFAULT + ENV (camera collides with it)
collision_add_aabb(&world, min, max,
    COLLISION_LAYER_DEFAULT | COLLISION_LAYER_ENV,
    COLLISION_LAYER_DEFAULT | COLLISION_LAYER_ENV, NULL);

// Camera tests only against ENV layer
camera_set_collision(&cam, &world, COLLISION_LAYER_ENV);
```

## Collision Results

```c
typedef struct {
    bool hit;
    vec3_t point;      // Contact point (world space)
    vec3_t normal;     // Contact normal (from B toward A)
    float depth;       // Penetration depth (overlap tests)
    float distance;    // Hit distance (raycasts)
    int id_a;          // Collider handle A
    int id_b;          // Collider handle B
} CollisionResult;
```

After `collision_test_all()`, results are in `world->results[]` with count in `world->result_count`.

## Raycasting

Cast a ray against all colliders matching a layer mask. Returns the closest hit.

```c
Ray ray;
ray.origin = camera.position;
ray.direction = camera.view_dir;  // Must be normalized
ray.max_distance = 1000.0f;

CollisionResult result;
if (collision_raycast(&world, &ray, COLLISION_LAYER_ALL, &result)) {
    debugf("Hit at distance %.1f\n", result.distance);
}
```

### Supported Ray Tests

| Function | Shape |
|----------|-------|
| `collision_ray_sphere()` | Ray vs sphere |
| `collision_ray_aabb()` | Ray vs AABB |
| `collision_ray_triangle()` | Ray vs triangle (Moller-Trumbore) |

## Overlap Queries

Find all colliders overlapping a sphere region:

```c
int handles[8];
int count = collision_overlap_sphere(&world, center, radius,
    COLLISION_LAYER_ALL, handles, 8);
```

## API Reference

### World Lifecycle

```c
void collision_world_init(CollisionWorld *world);
```

### Collider Management

```c
// Add colliders (returns handle, or -1 if full: debug builds log
// "collision_add_*: the world is full (COLLISION_MAX_COLLIDERS = 64)" once).
// mask 0 tests against nothing; COLLISION_LAYER_ALL against every layer
int collision_add_sphere(CollisionWorld *world, vec3_t center, float radius,
                         uint16_t layer, uint16_t mask, void *userdata);
int collision_add_aabb(CollisionWorld *world, vec3_t min, vec3_t max,
                       uint16_t layer, uint16_t mask, void *userdata);
// A height field (collision/heightfield.h) and the external kinds' common add
int collision_add_heightfield(CollisionWorld *world, const HeightField *hf,
                              uint16_t layer, uint16_t mask, void *userdata);
int collision_add_external(CollisionWorld *world, ColliderType type, const void *data,
                           const ColliderShapeOps *ops, ColliderAABB bounds,
                           uint16_t layer, uint16_t mask, void *userdata);

// Remove and configure
void collision_remove(CollisionWorld *world, int handle);
void collision_set_static(CollisionWorld *world, int handle, bool is_static);
void collision_set_trigger(CollisionWorld *world, int handle, bool is_trigger);
```

### Position Updates

```c
void collision_update_sphere(CollisionWorld *world, int handle, vec3_t center);
void collision_update_aabb(CollisionWorld *world, int handle, vec3_t min, vec3_t max);
```

### Queries

```c
int  collision_test_all(CollisionWorld *world);        // All-pairs test
bool collision_test_pair(const Collider *a, const Collider *b, CollisionResult *out);
int  collision_overlap_sphere(const CollisionWorld *world, vec3_t center, float radius,
                              uint16_t mask, int *out_handles, int max_results);
bool collision_raycast(const CollisionWorld *world, const Ray *ray,
                       uint16_t mask, CollisionResult *out);
```

### Single Colliders and Shapes

```c
// Ray against one collider
bool collision_raycast_single(const Collider *collider, const Ray *ray, CollisionResult *out);

// Shape tests, usable standalone
bool collision_sphere_sphere(const ColliderSphere *a, const ColliderSphere *b, CollisionResult *out);
bool collision_aabb_aabb(const ColliderAABB *a, const ColliderAABB *b, CollisionResult *out);
bool collision_sphere_aabb(const ColliderSphere *s, const ColliderAABB *b, CollisionResult *out);
```

### Utility

```c
ColliderAABB collision_aabb_from_points(const vec3_t *points, int count);
ColliderSphere collision_sphere_from_aabb(const ColliderAABB *aabb);
```

## Collider Properties

| Property | Description |
|----------|-------------|
| `is_static` | Static-static pairs are skipped (optimization) |
| `is_trigger` | Reports overlap but no physical response |
| `active` | Inactive colliders are ignored |
| `userdata` | Opaque pointer back to game object |

## Integration with Scene System

Each `Scene` owns a `CollisionWorld` (and a `PhysicsWorld` that raycasts it). The scene system calls `collision_test_all()` automatically after `on_update`:

```c
// In scene_update():
scene->on_update(scene, dt);               // Game logic, input
physics_world_update(&scene->physics, dt); // when the scene has bodies
scene_sync_bodies(scene);                  // objects move to their bodies
camera_update(&scene->camera);             // Camera matrices
scene_sync_colliders(scene);               // colliders move to their objects
collision_test_all(&scene->collision);     // Collision detection
```

A collider attached to a scene object (`scene_object_set_collider()`) follows it: its centre stays at the object's position plus the offset it had when attached, and it is removed with the object ([SCENE_SYSTEM.md](SCENE_SYSTEM.md)). Colliders that belong to no object stay where they are added.

`scene_init()` resets the world before `on_init`, where scenes add their colliders; a soft reset or scene switch therefore starts from an empty world. The collider count and overlapping pairs go to the per-frame stats (`colliders`, `collision_pairs`), and every `collision_raycast()` counts in `raycasts` ([PROFILING.md](PROFILING.md)).

## Limits

| Limit | Value | When it is reached |
|-------|-------|---|
| Max colliders per world | 64 (`COLLISION_MAX_COLLIDERS`) | `collision_add_sphere()` / `_aabb()` return -1; the colliders already there are untouched |
| Max results per frame | 32 (`COLLISION_MAX_RESULTS`) | `collision_test_all()` keeps the first 32 pairs; once it meets a 33rd it stops, and that pair and any after it are not reported that frame |

Both are states a game may reach (a crowded scene), so they return as before and nothing asserts; debug builds print one line the first time each is reached (for the results: the first time a pair is really dropped), naming the define and its value (Wave 5, F22). A game that relies on every pair being reported keeps fewer overlapping colliders than the result limit, or raises it ([CONFIG.md](CONFIG.md#collision-and-physics-srccollision-srcphysics)).

Host tests: `tests/host/test_collision.c` (shape tests, layers, raycasts, sparse slots, both limits).

## Source Files

| File | Purpose |
|------|---------|
| [src/collision/collision.h](../src/collision/collision.h) | Types, constants, full API |
| [src/collision/collision.c](../src/collision/collision.c) | All collision detection logic |
| [src/math/vec3.h](../src/math/vec3.h) | Vector math used by collision |

# Camera System

A multi-mode camera system with perspective projection, frustum culling, collision detection, and a self-contained 3D math library. Supports orbital, fixed, and follow modes.

## Set up a camera for your scene

Every `Scene` owns a `Camera` (`scene->camera`). `scene_init()` resets it to `CAMERA_DEFAULT` before `on_init` (Wave 5, F24: until then a scene that set no camera drew from wherever the previous scene left it): a scene sets its own view in `on_init` with `camera_init()` and a `CameraConfig`, moves it in `on_update` through the `camera_*` setters, and leaves the rest to the engine: `scene_update()` calls `camera_update()` after `on_update`, which rebuilds the matrices only when something changed. Draw code reads the frame's copy, `scene_view_camera()`, never `&scene->camera`.

```c
#include "../scene/scene.h"
#include "../input/action.h"

enum { MY_LOOK_X = ACTION_GAME_FIRST, MY_LOOK_Y };   // bound in the scene's context (INPUT.md)

static const CameraConfig my_camera = {
    .mode       = CAMERA_MODE_ORBITAL,
    .azimuth    = 0.6f,
    .elevation  = 0.25f,                 // radians above the horizon
    .distance   = 640.0f,
    .target     = {0.0f, 0.0f, 0.0f},
    .fov_y      = 1.0472f,               // 60 degrees: the sky panorama is drawn for it (SKY.md)
    .near_plane = 20.0f,                 // keep near/far near 1:100 for the 16-bit Z-buffer
    .far_plane  = 2000.0f,
    .follow_offset    = {0.0f, 200.0f, -300.0f},
    .follow_smoothing = 0.1f,
    .fixed_position   = {0.0f, 200.0f, 300.0f},
    .fixed_target     = {0.0f, 0.0f, 0.0f},
    .elevation_min    = 0.06f,           // the orbit stays above the floor ...
    .elevation_max    = 1.25f,           // ... and below the zenith
    .distance_min     = 200.0f,
    .distance_max     = 1200.0f,
};

#define LOOK_SPEED 2.0f                  // radians per second at full deflection

static void my_init(Scene *scene) {
    camera_init(&scene->camera, &my_camera);   // also builds the matrices once
}

static void my_update(Scene *scene, float dt) {
    float x = action_value(0, MY_LOOK_X), y = action_value(0, MY_LOOK_Y);
    if (x != 0.0f || y != 0.0f)          // the setters mark the camera dirty: only when it moves
        camera_orbit(&scene->camera, -x * LOOK_SPEED * dt, y * LOOK_SPEED * dt);   // within the limits above
}
```

A camera that follows something: `camera_set_follow_target(&scene->camera, &player_position, (vec3_t){0, 200, -350})` once (the pointer must stay valid); a fixed one: `camera_set_fixed(&scene->camera, position, target)`. Fields written directly need `cam->dirty = true` unless a setter already set it in the same frame ([Dirty Flag Optimization](#dirty-flag-optimization)). The orbit limits are per camera ([Orbital Parameters](#orbital-parameters)); `CAMERA_DEFAULT` is under [Camera Configuration](#camera-configuration), the defaults' defines in [CONFIG.md](CONFIG.md#camera-srcrendercamerac).

## Coordinate System

The engine uses a **right-handed** coordinate system:

```
        +Y (up)
         |
         |
         +------ +X (right)
        /
       /
     +Z (toward camera)
```

- Origin at world center (0, 0, 0)
- Camera looks toward -Z by default
- Matrices are **column-major**: `m[col][row]`

## Camera Modes

### Orbital (Default)

Orbits around a target point using spherical coordinates. Controlled by the analog stick and C-buttons.

```
          Camera
         /|
        / | sin(elevation) * distance
       /  |
      /   |
     / elevation
    /_____|_________ Target
       cos(elevation) * distance
```

```c
// Position from spherical coordinates:
x = target.x + distance * cos(elevation) * sin(azimuth);
y = target.y + distance * sin(elevation);
z = target.z + distance * cos(elevation) * cos(azimuth);
```

#### Orbital Parameters

| Parameter | Range | Default | Description |
|-----------|-------|---------|-------------|
| `azimuth` | unbounded | 0.0 | Horizontal angle (radians) |
| `elevation` | `elevation_min` to `elevation_max` (default -85 to +85 degrees) | 0.3 rad (~17 degrees) | Vertical angle |
| `distance` | `distance_min` to `distance_max` (default 100 to 1500) | 300 | Distance from target |
| `target` | any | (0, 0, 0) | World-space orbit pivot |

`camera_update()` clamps elevation and distance to the camera's own limits (Wave 5 WC8, F17; before, three `#define`s in `camera.c` held them for every camera). Each camera gets them from its `CameraConfig` (`elevation_min`, `elevation_max` in radians, `distance_min`, `distance_max` in world units) or later from `camera_set_orbit_limits(cam, el_min, el_max, d_min, d_max)`, which takes effect at the next update (`camera_orbit_limits_from_config(cam, &config)` re-applies a config's pair alone, as `camera_init()` does). A pair the config leaves at 0 and 0 gets the default range, `CAMERA_ELEVATION_LIMIT` (±1.4835 rad) and `CAMERA_DISTANCE_MIN` / `_MAX` (100, 1500), so a config written before these fields existed orbits as it did; `CAMERA_DEFAULT` sets them. A pair whose min is above its max keeps the camera's old one, and an elevation limit past ±`CAMERA_ELEVATION_BOUND` (1.5533 rad, 89°) is clamped to it: straight up or down the view has no defined up (the view's up is always world Y); debug builds log each case once. A horizontal-only orbit (elevation 0 to 0) cannot be asked for in a `CameraConfig`, where 0 and 0 mean the default range: call `camera_set_orbit_limits(cam, 0.0f, 0.0f, d_min, d_max)` after `camera_init()`. The Showcase sets 0.06–1.25 rad and 200–1200 units, which every view of its tour lies inside. The limits act in the orbital mode only; a fixed or following camera ignores them.

The limits live in the camera's own struct, in the bytes of the view's former `up` vector (always world Y) and of padding: `Camera` is 432 bytes, within the 436 its pinned frame copy may take (`scene_view_camera()`, at a fixed D-cache colour: the copy ends at 0x0518, 8 bytes before the mesh geometry window at 0x0520), and every field the drawing code reads kept its offset (static asserts in `camera.h`).

#### Orbital Controls

The controls in this and the following tables are the Legacy scene's (the original demo, `demo_update()` in `demo_scene.c`), read from player 1's actions by `camera_input()` (the stick is the analog `ACT_LOOK_X`/`ACT_LOOK_Y`, 0.16 rad per frame at full deflection; [INPUT.md](INPUT.md)); values are per frame.

| Input | Action | Scale |
|-------|--------|-------|
| Analog stick X | Orbit azimuth | -stick_x * 0.002 |
| Analog stick Y | Orbit elevation | stick_y * 0.002 |
| C-Up | Zoom in (closer) | -5.0 per frame |
| C-Down | Zoom out (farther) | +5.0 per frame |
| C-Left | Shift target down | -2.0 per frame |
| C-Right | Shift target up | +2.0 per frame |

### Fixed

Camera placed at a fixed position, looking at a fixed target. Both position and look-at target can be adjusted at runtime via controller input.

```c
camera_set_fixed(&cam,
    (vec3_t){250.0f, 200.0f, 250.0f},   // position
    (vec3_t){0.0f, 0.0f, 0.0f});        // look-at target
```

#### Fixed Controls

| Input | Action | Scale |
|-------|--------|-------|
| Analog stick X | Translate camera X | azimuth * 150.0 |
| Analog stick Y | Translate camera Z | elevation * 150.0 |
| C-Up | Move camera up | +25 per frame (zoom step 5 × `FIXED_Y_SPEED` 5) |
| C-Down | Move camera down | -25 per frame |
| C-Left | Shift look-at target down | -2.0 per frame |
| C-Right | Shift look-at target up | +2.0 per frame |

### Follow

Camera follows a target object (via pointer) with a configurable offset. Position is smoothly interpolated using lerp.

```c
camera_set_follow_target(&cam, &object_position,
    (vec3_t){0.0f, 200.0f, -350.0f});   // offset from target
```

The camera computes `desired_position = *follow_target + follow_offset`, then lerps toward it each frame. The look-at point is always the follow target.

#### Follow Parameters

| Parameter | Default | Description |
|-----------|---------|-------------|
| `follow_offset` | (0, 200, -300) | Offset from target in world space |
| `follow_smoothing` | 0.1 | Lerp factor (0.0 = instant, 0.9 = very smooth) |

#### Follow Controls

| Input | Action | Scale |
|-------|--------|-------|
| Analog stick X | Adjust offset X | azimuth * 150.0 |
| Analog stick Y | Adjust offset Z | elevation * 150.0 |
| C-Up | Adjust offset up | +25 per frame |
| C-Down | Adjust offset down | -25 per frame |

## Camera Collision

A three-layer collision system prevents the camera from clipping through scene geometry. Enabled at runtime via the menu ("Cam Collide" → On).

```c
camera_set_collision(&cam, &collision_world, COLLISION_LAYER_ENV);
cam.collision_radius = 10.0f;       // Sphere pushout radius
cam.min_y = FLOOR_Y + 10.0f;        // Hard Y floor clamp
```

### Three-Layer System

Camera collision runs after computing the camera position (any mode), in this order:

#### Layer 1: Raycast (Line-of-Sight)

Casts a ray from the look-at target toward the camera position. If the ray hits a collider in the `collision_mask` (ENV layer), the camera is snapped in front of the hit point. This prevents the camera from being "behind" floors or walls relative to the target.

- Tests against: `collision_mask` (typically `COLLISION_LAYER_ENV`)
- Snap offset: 5.0 units forward from hit point (avoids z-fighting)
- Minimum distance: `near_plane`

#### Layer 2: Sphere Overlap Pushout

Treats the camera as a small sphere (radius = `collision_radius`) and tests for overlap against ALL sphere colliders in the world, regardless of layer. If the camera sphere overlaps a collider sphere, it is pushed out along the collision normal by the penetration depth.

- Tests against: all active sphere colliders (skips AABBs), scanning the slots below `CollisionWorld.high`
- Camera radius: `collision_radius` (default 0 = disabled)
- Use case: prevents camera from entering the cube's bounding sphere

**Why skip AABBs?** AABB overlap resolution pushes toward the nearest face. For a wide ground AABB, the camera deep inside would be pushed toward the bottom face (wrong direction). Sphere pushout always has a correct radial direction.

#### Layer 3: Y Floor Clamp

Hard clamp: `position.y = max(position.y, min_y)`. Simpler and more robust than AABB overlap for a flat ground plane. Works at any camera distance.

- `min_y`: set to `FLOOR_Y + collision_radius` (e.g., -90.0f)
- Active only when collision is enabled

### Layer Strategy

```c
// Cube: DEFAULT layer (sphere pushout handles camera-vs-cube)
collision_add_sphere(&world, center, radius,
    COLLISION_LAYER_DEFAULT, COLLISION_LAYER_DEFAULT, NULL);

// Ground: DEFAULT + ENV layers (raycast tests against ENV)
// Extend ±1500 in X/Z to cover the camera at its default distance limit (CAMERA_DISTANCE_MAX, 1500)
collision_add_aabb(&world, (vec3_t){-1500,-180,-1500}, (vec3_t){1500,-100,1500},
    COLLISION_LAYER_DEFAULT | COLLISION_LAYER_ENV,
    COLLISION_LAYER_DEFAULT | COLLISION_LAYER_ENV, NULL);

// Camera: raycast uses ENV mask; sphere pushout tests all spheres
camera_set_collision(&cam, &world, COLLISION_LAYER_ENV);
cam.collision_radius = 10.0f;   // Overlap pushout vs sphere colliders
cam.min_y = FLOOR_Y + 10.0f;    // Hard Y clamp above floor
```

See [COLLISION.md](COLLISION.md) for full collision system documentation.

## Camera Configuration

Presets for different scenes/levels:

```c
typedef struct {
    CameraMode mode;
    float azimuth, elevation, distance;
    vec3_t target;
    float fov_y, near_plane, far_plane;
    vec3_t follow_offset;
    float follow_smoothing;
    vec3_t fixed_position;
    vec3_t fixed_target;
    float elevation_min, elevation_max;   // orbit limits; a pair left at 0, 0: the default range
    float distance_min, distance_max;
} CameraConfig;

const CameraConfig CAMERA_DEFAULT = {
    .mode       = CAMERA_MODE_ORBITAL,
    .azimuth    = 0.0f,
    .elevation  = 0.3f,
    .distance   = 300.0f,
    .target     = {0, 0, 0},
    .fov_y      = 1.0472f,     // 60 degrees
    .near_plane = 20.0f,       // near/far ratio 1:100 for the 16-bit Z-buffer (RENDERING.md)
    .far_plane  = 2000.0f,
    .follow_offset    = {0, 200, -300},
    .follow_smoothing = 0.1f,
    .fixed_position   = {0, 200, 300},
    .fixed_target     = {0, 0, 0},
    .elevation_min    = -CAMERA_ELEVATION_LIMIT,   // -1.4835 rad, ~-85 degrees
    .elevation_max    = CAMERA_ELEVATION_LIMIT,
    .distance_min     = CAMERA_DISTANCE_MIN,       // 100
    .distance_max     = CAMERA_DISTANCE_MAX,       // 1500
};
```

## API Reference

### Initialization

```c
void camera_init(Camera *cam, const CameraConfig *config);  // also builds the matrices once
```

`scene_init()` initialises the camera with `CAMERA_DEFAULT` before `on_init`; a scene that wants another view calls `camera_init()` in its `on_init`.

### Orbital Controls

```c
void camera_orbit(Camera *cam, float d_azimuth, float d_elevation);
void camera_zoom(Camera *cam, float d_distance);
void camera_shift_target_y(Camera *cam, float d_y);
void camera_set_orbit_limits(Camera *cam, float elevation_min, float elevation_max,
                             float distance_min, float distance_max);   // this camera's ranges (F17)
```

### Mode Switching

```c
void camera_set_mode(Camera *cam, CameraMode mode);
void camera_set_follow_target(Camera *cam, const vec3_t *target, vec3_t offset);
void camera_set_fixed(Camera *cam, vec3_t position, vec3_t target);
void camera_set_collision(Camera *cam, const struct CollisionWorld *world, uint16_t mask);
```

### Update & Query

```c
void camera_update(Camera *cam);  // Recompute matrices when dirty or following (scene_update calls it)
bool camera_sphere_visible(const Camera *cam, const vec3_t *center, float radius);
```

## Matrix Pipeline

```
camera_update() computes:

1. Position (from mode: spherical / fixed / follow+lerp)
2. Camera collision (raycast snap, sphere push-out, Y clamp)
3. View direction (normalized)
4. View matrix (mat4_lookat)
5. Projection matrix (mat4_perspective)
6. VP = Projection * View
7. Frustum planes from VP

Per object:
8.  MVP = VP * Model
9.  clip = MVP * vertex    (vec4, homogeneous)
10. ndc = clip.xyz / clip.w  (perspective divide)
11. screen = viewport_map(ndc)
```

## Frustum Culling

Six planes are extracted from the VP matrix using the Griess-Hartmann method:

```c
// Each plane: {A, B, C, D} where Ax + By + Cz + D >= 0 is inside
float frustum[6][4];  // Left, Right, Bottom, Top, Near, Far
```

Sphere test: for each plane, compute `dist = A*cx + B*cy + C*cz + D`. If `dist < -radius` for any plane, the sphere is fully outside.

## Math Library

The engine includes a self-contained 3D math library in `src/math/vec3.h`:

### Types

```c
typedef struct { float x, y, z; } vec3_t;    // in math/vec3.h
typedef struct { float x, y, z, w; } vec4_t;  // in camera.h
typedef struct { float m[4][4]; } mat4_t;      // Column-major: m[col][row]
```

### Vector Functions (vec3.h)

| Function | Purpose |
|----------|---------|
| `vec3_add/sub/scale/negate` | Basic arithmetic |
| `vec3_dot/cross` | Dot and cross product |
| `vec3_length/length_sq` | Magnitude |
| `vec3_distance/distance_sq` | Distance between points |
| `vec3_normalize` | Unit vector |
| `vec3_min/max` | Component-wise min/max |
| `vec3_lerp` | Linear interpolation |
| `vec3_clampf` | Scalar clamp utility |
| `vec3_mul`, `vec3_abs`, `vec3_sign` | Component-wise product, absolute value, sign |
| `vec3_reflect`, `vec3_project`, `vec3_reject` | Reflection about a normal, the part along a vector and the part across it |
| `vec3_clamp_length`, `vec3_move_toward` | Cap a length; step towards a target by at most a distance |

### Matrix Functions (camera.h)

| Function | Purpose |
|----------|---------|
| `mat4_perspective()` | Perspective projection matrix |
| `mat4_lookat()` | View matrix from eye/target/up |
| `mat4_mul()` | 4x4 matrix multiply |
| `mat4_mul_vec3()` | Transform vec3 by mat4 (w=1), returns vec4 |
| `mat4_from_srt()` | Scale-Rotate-Translate (Euler, R = Ry * Rx * Rz) |

All functions operate on column-major matrices matching OpenGL conventions.

## Dirty Flag Optimization

`scene_update()` calls `camera_update()` every frame, but it rebuilds position, matrices and frustum only when there is something to do:

```c
void camera_orbit(Camera *cam, float da, float de) {
    cam->azimuth += da;
    cam->elevation += de;
    cam->dirty = true;
}

void camera_update(Camera *cam) {
    bool following = (cam->mode == CAMERA_MODE_FOLLOW && cam->follow_target);
    if (!cam->dirty && !following) return;
    // ... recompute everything ...
    cam->dirty = false;
}
```

- `camera_orbit()`, `camera_zoom()`, `camera_shift_target_y()`, `camera_set_mode()`, `camera_set_fixed()`, `camera_set_follow_target()` and `camera_set_collision()` mark the camera dirty (`camera_init()` builds it immediately).
- Follow mode with a target rebuilds every frame, because the target moves and the position is smoothed toward it.
- Code that writes `Camera` fields directly must set `cam->dirty = true` itself: the demo does when the stick moves the fixed position or follow offset, and the benchmark scene sets it every frame because it spins `azimuth` directly.

`tests/host/test_camera.c` checks this behaviour.

## Source Files

| File | Purpose |
|------|---------|
| [src/render/camera.h](../src/render/camera.h) | Types, Camera struct, CameraConfig, API |
| [src/render/camera.c](../src/render/camera.c) | Math, camera logic, frustum, collision |
| [src/render/camera_limits.c](../src/render/camera_limits.c) | The orbit limits: `camera_set_orbit_limits()`, a config's limits (cold, kept out of `camera.c`, whose float constants are pinned; host-tested) |
| [src/math/vec3.h](../src/math/vec3.h) | Vector math library |

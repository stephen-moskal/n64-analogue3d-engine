#ifndef CAMERA_H
#define CAMERA_H

#include <libdragon.h>
#include <stdbool.h>
#include "../math/vec3.h"

// Additional math types (vec3_t comes from math/vec3.h)
typedef struct { float x, y, z, w; } vec4_t;
typedef struct { float m[4][4]; } mat4_t;  // Column-major: m[col][row]

#define FRUSTUM_LEFT    0
#define FRUSTUM_RIGHT   1
#define FRUSTUM_BOTTOM  2
#define FRUSTUM_TOP     3
#define FRUSTUM_NEAR    4
#define FRUSTUM_FAR     5

// Forward-declare CollisionWorld (avoid circular include)
struct CollisionWorld;

typedef enum {
    CAMERA_MODE_ORBITAL,    // Orbit around target point (default)
    CAMERA_MODE_FIXED,      // Fixed position + fixed look-at
    CAMERA_MODE_FOLLOW,     // Follow a target position with offset
} CameraMode;

// The orbit limits a camera gets when its CameraConfig leaves them at 0
// (CAMERA_DEFAULT has them): camera_update() keeps an ORBITAL camera's
// elevation within +-CAMERA_ELEVATION_LIMIT radians (~85 degrees) and its
// distance within CAMERA_DISTANCE_MIN..MAX world units. Per camera:
// CameraConfig's orbit fields or camera_set_orbit_limits() (F17)
#ifndef CAMERA_ELEVATION_LIMIT
#define CAMERA_ELEVATION_LIMIT 1.4835f
#endif
#ifndef CAMERA_DISTANCE_MIN
#define CAMERA_DISTANCE_MIN    100.0f
#endif
#ifndef CAMERA_DISTANCE_MAX
#define CAMERA_DISTANCE_MAX    1500.0f
#endif
// The largest elevation a limit may name, either way (89 degrees): straight up
// or down the view has no defined up (the view's up is world Y). A limit past
// it is clamped to it (debug builds log the first time)
#ifndef CAMERA_ELEVATION_BOUND
#define CAMERA_ELEVATION_BOUND 1.5533f
#endif

// The layout matters: scene_draw() copies the scene's camera every frame to a
// copy pinned at a fixed D-cache colour (scene_view_camera(),
// engine/hot_data.ld), which ends where the mesh geometry window starts, and
// the drawing code reads position, view_dir, the projection and the matrices
// at fixed offsets (asserted below). The orbit limits hold the bytes of a
// former `up` vector (always world Y, now a constant of camera_update()) and
// of the padding between the collision fields: 432 bytes, the copy ends 8
// bytes before the window (0x0518 against 0x0520).
typedef struct {
    CameraMode mode;

    // Orbital parameters (used in ORBITAL mode)
    float azimuth;
    float elevation;
    float distance;
    vec3_t target;

    // Follow mode state
    vec3_t follow_offset;           // Offset from target (world space)
    const vec3_t *follow_target;    // Pointer to tracked position
    float follow_smoothing;         // Lerp factor per frame (0=instant, 0.9=smooth)

    // Fixed mode state
    vec3_t fixed_position;
    vec3_t fixed_target;

    // Derived camera state (the view's up is world Y)
    vec3_t position;

    // Camera collision (camera_set_collision), with collision_mask and
    // collision_enabled at the end
    const struct CollisionWorld *collision_world;
    float collision_radius;     // Camera sphere radius for overlap pushout (0 = disabled)
    float min_y;                // Hard Y floor clamp (applied when collision enabled)

    vec3_t view_dir;            // derived: from the camera toward what it looks at

    // Projection parameters
    float fov_y;
    float aspect;
    float near_plane;
    float far_plane;

    // Cached matrices
    mat4_t view;
    mat4_t proj;
    mat4_t vp;

    // Frustum planes: {A, B, C, D} where Ax+By+Cz+D >= 0 is inside
    float frustum[6][4];

    // Orbit limits (ORBITAL mode): camera_update() keeps elevation (radians)
    // and distance inside them. From the CameraConfig, or
    // camera_set_orbit_limits(); a direct write needs `dirty` set
    float elevation_min, elevation_max;
    float distance_min, distance_max;

    uint16_t collision_mask;    // Which layers to test against (raycast)
    bool collision_enabled;

    bool dirty;
} Camera;
// N64 layout (host tests have 8-byte pointers): what the pinned drawing code
// reads stays where it was, and the pinned copy has no byte to grow into
#if defined(N64)
_Static_assert(__builtin_offsetof(Camera, position) == 72 && __builtin_offsetof(Camera, view_dir) == 96 &&
               __builtin_offsetof(Camera, fov_y) == 108 && __builtin_offsetof(Camera, near_plane) == 116 &&
               __builtin_offsetof(Camera, proj) == 188 && __builtin_offsetof(Camera, vp) == 252 &&
               __builtin_offsetof(Camera, frustum) == 316,
               "Camera: the drawing code reads these offsets");
_Static_assert(sizeof(Camera) <= 436, "Camera: its pinned copy (scene_view_camera(), engine/hot_data.ld) must end "
               "before the mesh geometry window (436 bytes at most; 432 now)");
#endif

// Scene/level camera preset
typedef struct {
    CameraMode mode;
    float azimuth;
    float elevation;
    float distance;
    vec3_t target;
    float fov_y;
    float near_plane;
    float far_plane;
    // Follow mode defaults
    vec3_t follow_offset;
    float follow_smoothing;
    // Fixed mode defaults
    vec3_t fixed_position;
    vec3_t fixed_target;
    // Orbit limits (ORBITAL mode): elevation in radians, distance in world
    // units. A pair left at 0 and 0 gets the default range
    // (CAMERA_ELEVATION_LIMIT, CAMERA_DISTANCE_MIN/MAX), so a config written
    // before these fields existed behaves as before. A pair of 0 and 0 cannot
    // be asked for here (a horizontal-only orbit): call
    // camera_set_orbit_limits(cam, 0, 0, d_min, d_max) after camera_init()
    float elevation_min, elevation_max;
    float distance_min, distance_max;
} CameraConfig;

extern const CameraConfig CAMERA_DEFAULT;

void camera_init(Camera *cam, const CameraConfig *config);
// The orbit limits of an ORBITAL camera (F17): camera_update() keeps the
// elevation in [elevation_min, elevation_max] radians and the distance in
// [distance_min, distance_max]; the current values are clamped at the next
// update. Elevations past +-CAMERA_ELEVATION_BOUND (89 degrees) are clamped to
// it. A pair whose min is above its max keeps the camera's old pair (debug
// builds log each case the first time). Min and max may be equal (0, 0: a
// horizontal-only orbit).
void camera_set_orbit_limits(Camera *cam, float elevation_min, float elevation_max,
                             float distance_min, float distance_max);
// The config's limits, as camera_init() applies them (a pair at 0, 0: the default)
void camera_orbit_limits_from_config(Camera *cam, const CameraConfig *config);
void camera_orbit(Camera *cam, float d_azimuth, float d_elevation);
void camera_zoom(Camera *cam, float d_distance);
void camera_shift_target_y(Camera *cam, float d_y);
void camera_update(Camera *cam);

// Mode switching
void camera_set_mode(Camera *cam, CameraMode mode);
void camera_set_follow_target(Camera *cam, const vec3_t *target, vec3_t offset);
void camera_set_fixed(Camera *cam, vec3_t position, vec3_t target);
void camera_set_collision(Camera *cam, const struct CollisionWorld *world, uint16_t mask);

// Matrix math utilities
void mat4_perspective(mat4_t *out, float fov_y, float aspect, float near, float far);
void mat4_lookat(mat4_t *out, const vec3_t *eye, const vec3_t *target, const vec3_t *up);
void mat4_mul(mat4_t *out, const mat4_t *a, const mat4_t *b);
void mat4_mul_vec3(vec4_t *out, const mat4_t *m, const vec3_t *v);
void mat4_from_srt(mat4_t *out, const vec3_t *scale, float rx, float ry, float rz,
                   const vec3_t *translate);

// Frustum culling
bool camera_sphere_visible(const Camera *cam, const vec3_t *center, float radius);

#endif

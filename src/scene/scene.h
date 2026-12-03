#ifndef SCENE_H
#define SCENE_H

#include <stdbool.h>
#include <stdint.h>
#include <libdragon.h>
#include "../math/vec3.h"
#include "../render/camera.h"
#include "../render/lighting.h"
#include "../render/atmosphere.h"
#include "../render/mesh.h"
#include "../collision/collision.h"
#include "../physics/physics.h"

// --- Limits ---

#define SCENE_MAX_OBJECTS   32      // at most 255: the draw list indexes objects in bytes (SceneDrawList)
#define SCENE_MAX_TEXTURES  16

// --- Scene Object ---

// SceneObject.flags: which passes and queries include the object
enum {
    SCENE_OBJ_CASTS_SHADOW = 1 << 0,  // drawn by the scene's shadow pass
    SCENE_OBJ_SELECTABLE   = 1 << 1,  // can be picked (the demo's object mode)
    SCENE_OBJ_TRANSLUCENT  = 1 << 2,  // draws blended (Phase 3 S8): drawn after every opaque object, back to
                                      // front by the view depth of its position. Implied by a translucent
                                      // SceneObject.mesh; set it for an object that blends otherwise
    SCENE_OBJ_FLAG_USER    = 1 << 8,  // first bit free for game-specific use
};

typedef struct SceneObject {
    // Transform
    vec3_t position;
    vec3_t rotation;      // Euler angles (radians)
    vec3_t scale;

    // State flags
    bool active;          // Participates in update
    bool visible;         // Participates in draw
    uint16_t flags;       // SCENE_OBJ_* bits

    // Collision and physics (scene_objects.c). The object owns what is
    // attached to it: scene_remove_object() removes both. Each scene update
    // moves the object to its body, then its collider to the object.
    int collider_handle;     // in the scene's CollisionWorld (-1 = none)
    int body_handle;         // in the scene's PhysicsWorld (-1 = none)
    vec3_t collider_offset;  // collider centre - position, set on attach

    // Object behavior (optional per-object callbacks)
    void *data;           // Type-specific data pointer
    void (*on_update)(struct SceneObject *obj, float dt);
    void (*on_draw)(struct SceneObject *obj, const Camera *cam, const LightConfig *light);

    // The mesh on_draw draws, if one (optional, Phase 3 S8). The scene draws
    // an object whose mesh is translucent (mesh_is_translucent) after every
    // opaque object, back to front by the view depth of its position; set
    // SCENE_OBJ_TRANSLUCENT instead for an object that blends otherwise.
    const Mesh *mesh;
    // Added to the view depth the translucent order sorts by (world units,
    // default 0): positive draws the object earlier, as if it were farther
    // (a pane that must stay in front of a larger glass object around it)
    float sort_offset;
} SceneObject;
// 80 bytes on the N64: the pinned loops index the object array, and 80 = 64 +
// 16 costs them the same two shifts as the 72 bytes before S8 (76 cost one
// more). Host tests have 8-byte pointers.
_Static_assert(sizeof(void *) != 4 || sizeof(SceneObject) == 80,
               "SceneObject: keep the size a sum of two powers of two");

// An object that is drawn and updated: visible, active, scale 1, at the
// origin, no collider or body, no callbacks (audit finding F21). A
// zero-initialised SceneObject is invisible, inactive and at scale 0, so it
// silently draws nothing: start from these instead.
//   SceneObject o = SCENE_OBJECT_DEFAULT;
//   scene_add_object(scene, &SCENE_OBJECT(.position = p, .on_draw = crate_draw, .mesh = &crate));
// SCENE_OBJECT(...) takes further designated fields after the defaults (a
// later one wins: .scale = {2, 2, 2}); SCENE_OBJECT_DEFAULT_FIELDS starts a
// braced initialiser of your own, for a static object table. Overriding a
// default warns under -Wextra (-Woverride-init; not on in this build).
#define SCENE_OBJECT_DEFAULT_FIELDS \
    .scale = {1.0f, 1.0f, 1.0f}, .active = true, .visible = true, .collider_handle = -1, .body_handle = -1
#define SCENE_OBJECT(...)     ((SceneObject){SCENE_OBJECT_DEFAULT_FIELDS, __VA_ARGS__})
#define SCENE_OBJECT_DEFAULT  SCENE_OBJECT()

// Whether the scene draws the object in its translucent pass (Phase 3 S8):
// flagged so, or its mesh is translucent
static inline bool scene_object_translucent(const SceneObject *obj) {
    return (obj->flags & SCENE_OBJ_TRANSLUCENT) || mesh_is_translucent(obj->mesh);
}

// --- Scene ---

typedef struct Scene {
    const char *name;

    // Objects
    SceneObject objects[SCENE_MAX_OBJECTS];
    int object_count;

    // Subsystems owned by this scene
    Camera camera;
    LightConfig lighting;
    CollisionWorld collision;
    PhysicsWorld physics;     // raycasts against `collision`

    // Per-scene texture management
    const char *texture_paths[SCENE_MAX_TEXTURES];
    int texture_slots[SCENE_MAX_TEXTURES];  // Which slot each texture maps to
    int texture_count;

    // World positioning (for shared-coordinate scenes)
    vec3_t world_offset;  // (0,0,0) for independent scenes

    // Background color
    color_t bg_color;

    // Scene lifecycle callbacks
    void (*on_init)(struct Scene *scene);
    void (*on_update)(struct Scene *scene, float dt);
    void (*on_draw)(struct Scene *scene);
    void (*on_post_draw)(struct Scene *scene);  // After per-object draws (HUD, overlays)
    void (*on_cleanup)(struct Scene *scene);

    // State
    bool loaded;
    bool reset_requested;  // Set true to trigger cleanup + reinit next frame
    bool drawing_objects;  // scene_draw() is running the objects' on_draw callbacks (Phase 3 S8):
                           // removing an object then is unsupported (debug builds assert)
} Scene;

// --- Transition types ---

typedef enum {
    TRANSITION_CUT,         // Instant switch
    TRANSITION_FADE_BLACK,  // Fade out to black -> switch -> fade in
    TRANSITION_FADE_WHITE,  // Fade out to white -> switch -> fade in
} TransitionType;

// --- Scene Manager ---

typedef struct {
    Scene *current;
    Scene *pending;            // Next scene (waiting for transition)

    // Transition state
    TransitionType transition_type;
    float transition_progress; // 0.0 -> 1.0
    float transition_speed;    // Progress per second
    int phase;                 // 0=fade-out, 1=switch, 2=fade-in
    bool transitioning;
} SceneManager;

// --- Scene lifecycle ---

// Starts a scene from defaults, then runs its on_init: no objects, empty
// collision and physics worlds, lighting_init() on scene->lighting,
// camera_init(&scene->camera, &CAMERA_DEFAULT) (a scene that sets no camera
// does not inherit the previous scene's), the declared textures loaded.
// Engine-wide state (fog, sky, grade, panorama) is not reset here.
void scene_init(Scene *scene);
void scene_update(Scene *scene, float dt);
void scene_draw(Scene *scene);
void scene_cleanup(Scene *scene);

// The camera and lighting the current frame is drawn with: copies of the
// scene's, which scene_draw() makes before on_draw, at a pinned D-cache colour
// (src/engine/hot_data.ld). Draw code passes these to the renderers, never
// &scene->camera / &scene->lighting: the renderers read them per vertex,
// object and face group, and inside the Scene their colours move whenever
// the struct or the data before it changes size (D35). Object on_draw
// callbacks receive them as their cam and light arguments.
const Camera      *scene_view_camera(void);
const LightConfig *scene_view_light(void);
// The copy is also where the lighting's ranges are enforced, because the
// pinned renderers do not check them: point_light_count above
// MAX_POINT_LIGHTS reads as MAX_POINT_LIGHTS and shadow.darkness is clamped
// to SHADOW_DARKNESS_MIN..MAX (debug builds log each the first time).
// scene->lighting itself keeps what was written.

// That clamp, on any LightConfig: returns what it changed
// (SCENE_LIGHT_CLAMPED_* bits, 0 when the light was in range). NaN darkness
// becomes the lightest shadow. Pure (host-tested).
enum { SCENE_LIGHT_CLAMPED_COUNT = 1 << 0, SCENE_LIGHT_CLAMPED_DARKNESS = 1 << 1 };
static inline unsigned scene_light_clamp(LightConfig *light) {
    unsigned changed = 0;
    if (light->point_light_count > MAX_POINT_LIGHTS) {
        light->point_light_count = MAX_POINT_LIGHTS;
        changed |= SCENE_LIGHT_CLAMPED_COUNT;
    }
    const float d = light->shadow.darkness;
    if (!(d >= SHADOW_DARKNESS_MIN && d <= SHADOW_DARKNESS_MAX)) {
        light->shadow.darkness = d > SHADOW_DARKNESS_MAX ? SHADOW_DARKNESS_MAX : SHADOW_DARKNESS_MIN;
        changed |= SCENE_LIGHT_CLAMPED_DARKNESS;
    }
    return changed;
}

// A time of day or weather for this scene in one call (docs/LIGHTING.md,
// "Presets"): atmosphere_apply() (fog, sky and the preset's grade, which are
// engine-wide and outlive the scene), atmosphere_preset_light() into
// scene->lighting, and the preset's background colour
static inline void scene_apply_atmosphere(Scene *scene, const AtmospherePreset *preset) {
    atmosphere_apply(preset);
    atmosphere_preset_light(preset, &scene->lighting);
    if (preset) scene->bg_color = preset->bg_color;
}

// --- Objects, colliders and bodies (scene_objects.c, host-tested) ---

// No objects; empty collision and physics worlds (first step of scene_init)
void scene_objects_init(Scene *scene);

// Copies the object and returns its index, or -1 if the scene is full
// (SCENE_MAX_OBJECTS; debug builds log the first time). The copy starts
// without a collider or body (handles -1): attach them with
// scene_object_set_collider() / scene_object_set_body().
int  scene_add_object(Scene *scene, const SceneObject *obj);
// Removes the object's collider and body, then shifts later objects down
void scene_remove_object(Scene *scene, int index);
SceneObject *scene_get_object(Scene *scene, int index);

// Next object after `from` (step 1) or before it (step -1) whose flags
// include all of `flags`, wrapping around; from = -1 starts at the first
// (last) object. -1 if none matches.
int  scene_find_object(const Scene *scene, int from, int step, uint16_t flags);

// Attach a collider (a collision_add_* handle) to an object: the scene moves
// it with the object at its current offset, and removes it with the object.
// A collider attached before is removed; -1 only removes it.
void scene_object_set_collider(Scene *scene, int index, int collider);
// Attach a physics body (a physics_body_add handle): the object follows the
// body. A body attached before is removed; -1 only removes it.
void scene_object_set_body(Scene *scene, int index, int body);

// Per-frame sync, run by scene_update() after the physics step
void scene_sync_bodies(Scene *scene);     // object position = its body's
void scene_sync_colliders(Scene *scene);  // collider centre = position + offset

// --- Draw order (Phase 3 S8, scene_objects.c, host-tested) ---

// The objects scene_draw() draws, in drawing order
typedef struct {
    uint8_t count;
    uint8_t first_translucent;          // index[first_translucent..count): the translucent ones
    uint8_t index[SCENE_MAX_OBJECTS];
} SceneDrawList;
_Static_assert(SCENE_MAX_OBJECTS <= 255, "SceneDrawList indexes objects in bytes");

// Rebuilds `list` for camera `cam` (scene_draw() does it every frame, with
// the frame's view camera, before the objects draw): the visible objects with
// an on_draw (`active` is about updates, not drawing), the opaque ones in
// array order, then those for which scene_object_translucent() holds from the
// farthest to the nearest by the view depth of `position` plus
// `sort_offset`; equal keys keep their order. The translucent part of the
// list it held is the sort's starting point, so a smoothly moving camera
// costs about one comparison per object; entries no longer translucent,
// visible or in range are dropped and new ones appended in array order.
void scene_order_objects(const Scene *scene, const Camera *cam, SceneDrawList *list);

// The last frame's scene_order_objects() call in scene_draw(), in TICKS
// (libdragon's TICKS_PER_SECOND): what the automatic order costs
uint32_t scene_order_ticks(void);

// --- Scene manager ---
void  scene_manager_init(SceneManager *mgr);
void  scene_manager_switch(SceneManager *mgr, Scene *next,
                           TransitionType type, float speed);
void  scene_manager_update(SceneManager *mgr, float dt);
void  scene_manager_draw(SceneManager *mgr);
bool  scene_manager_is_transitioning(const SceneManager *mgr);
Scene *scene_manager_current(const SceneManager *mgr);

#endif

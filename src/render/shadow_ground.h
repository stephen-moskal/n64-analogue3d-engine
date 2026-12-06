#ifndef SHADOW_GROUND_H
#define SHADOW_GROUND_H

/*
 * Shadows on ground other than the floor plane (Phase 4 T5b; docs/LIGHTING.md,
 * "Shadows on other ground"). The shadows of shadow.h lie on one horizontal
 * plane, ShadowConfig.floor_y. Here a shadow lies on the ground under its
 * caster, wherever the game's ground is: a height field, a box's top, a
 * platform at another height.
 *
 *   - A blob in the ground's plane: at the ground's height under the caster,
 *     tilted to its slope (the plane of a point and a normal, a height
 *     field's sample), sized and cut off with height as shadow_draw_blob()
 *     does (optionally shrinking with height: ShadowGroundConfig.shrink).
 *   - A projected shadow onto the horizontal plane at the ground's height
 *     under the caster (shadow_draw_projected(), pinned, with that plane): on
 *     sloped ground its uphill part sinks into the ground (the depth test
 *     hides it) and its downhill part hangs above it. Projecting onto the
 *     sloped plane itself needs a change of the pinned projection (its shear
 *     matrix), docs/LIGHTING.md says which.
 *   - The ground under a caster comes from a finder: the collision world's
 *     (shadow_ground_world(): height fields, box and post tops, walker_ground())
 *     or a function of the game's. Where it finds none the shadow falls on the
 *     floor plane, as shadow.h draws it (or none: floor_fallback false).
 *
 * The frame:
 *   on_draw:  ... floor_draw(), the ground's own drawing (a terrain mesh, the
 *             Tiny3D pass before it), then
 *             shadow_ground_draw_scene(scene, &ground);   // instead of scene_draw_shadows()
 *   or a pass of the game's own:
 *             shadow_begin(cam, light);
 *             shadow_draw_grounded(cam, light, &caster, &ground);   // per caster
 *             shadow_end();
 *
 * All of it is cold code (a few calls per caster: the depth mode, the
 * finder, a blob's four corners); the projected shadow's per-vertex work is
 * shadow.c's pinned code. Depth: the shadows are drawn in the scene's
 * ShadowConfig.depth_mode. Ground shadows need SHADOW_DEPTH_OFFSET (the
 * default): lifted ShadowGroundConfig.lift along the ground's normal, depth
 * tested as usual. In the decal mode (floor_shadow_decal()) they show only
 * where a surface lies in their own plane (the floor, a planar ramp drawn at
 * that height), and nowhere on a curved ground.
 */

#include <stdbool.h>
#include <stdint.h>
#include "shadow.h"
#include "shadow_ground_calc.h"
#include "../collision/collision.h"

struct Scene;

// --- Defaults (-D in CFLAGS and a clean build: docs/CONFIG.md) ---

// How far above a caster's ShadowCaster.position the ground may be found
// (world units): a caster that stands with its base a little in the ground
// (on a slope, its origin at its base) still finds the ground under it; a
// box top more than this above it (the caster's own collider, a roof over
// it) is not its ground
#ifndef SHADOW_GROUND_REACH_DEFAULT
#define SHADOW_GROUND_REACH_DEFAULT 16.0f
#endif
// How far along the ground's normal a shadow is lifted above the ground
// (world units): against the depth test with the ground's own triangles, and
// on a curved ground how far a blob's corners may sink before they are hidden
#ifndef SHADOW_GROUND_LIFT_DEFAULT
#define SHADOW_GROUND_LIFT_DEFAULT 1.0f
#endif
// A blob's corners (ShadowGroundConfig.sides): 4, the quad shadow_draw_blob()
// draws on the floor (two triangles); 5 to SHADOW_GROUND_MAX_SIDES a round
// blob, a polygon of that many corners drawn as a fan (sides - 2 triangles)
#ifndef SHADOW_GROUND_SIDES_DEFAULT
#define SHADOW_GROUND_SIDES_DEFAULT 4
#endif
_Static_assert(SHADOW_GROUND_MAX_SIDES >= 4, "SHADOW_GROUND_MAX_SIDES below 4 would clamp the square away");

// The ground under (x, z), at or below below_y: true and *out filled (a point
// of the ground and its normal, pointing up); false where there is none. ctx
// and mask are ShadowGroundConfig's
typedef bool (*ShadowGroundFn)(const void *ctx, uint16_t mask, float x, float z, float below_y,
                               ShadowGround *out);

typedef struct {
    ShadowGroundFn find;    // the ground under a caster; NULL: the floor plane only (shadow.h's)
    const void    *ctx;     // handed to find: shadow_ground_world() takes the CollisionWorld
    uint16_t       mask;    // handed to find: shadow_ground_world() takes the layers that are ground
    float          reach;   // the ground is looked for at or below position.y + reach
    float          lift;    // the shadow above the ground, along its normal
    float          shrink;  // 0..1: a blob at SHADOW_BLOB_MAX_HEIGHT is (1 - shrink) of its size
                            //   (0: the size up to the cut-off, as the floor's blob)
    bool           floor_fallback;   // where find finds nothing: the floor plane (true) or no shadow
    uint8_t        sides;   // a blob's corners: 4 (below 5) the quad; 5..SHADOW_GROUND_MAX_SIDES a round
                            //   blob of that many corners, as wide as the quad (8: an octagon, 6 triangles)
} ShadowGroundConfig;

// The defaults, then the fields named (a later one wins):
//   ShadowGroundConfig g = SHADOW_GROUND_CONFIG(.find = shadow_ground_world, .ctx = &scene->collision);
// Build it with the macro (or copy one so built): a config filled field by
// field on the stack keeps the toolchain's 0xFE pattern in the fields it
// skips (.sides would draw the largest round blob; debug builds log it once)
// The layers clash: shadow_ground_world() takes every box top on .mask's
// layers as ground, a caster's own collider box included, so a model with
// colliders from its parts (model_collider.h) puts them on a layer outside
// .mask, or its shadow lands on their tops (or .reach stays below them)
#define SHADOW_GROUND_CONFIG_DEFAULT_FIELDS \
    .find = NULL, .ctx = NULL, .mask = COLLISION_LAYER_ENV, .reach = SHADOW_GROUND_REACH_DEFAULT, \
    .lift = SHADOW_GROUND_LIFT_DEFAULT, .shrink = 0.0f, .floor_fallback = true, \
    .sides = SHADOW_GROUND_SIDES_DEFAULT
#define SHADOW_GROUND_CONFIG(...) ((ShadowGroundConfig){SHADOW_GROUND_CONFIG_DEFAULT_FIELDS, __VA_ARGS__})

// What shadow_draw_grounded() drew (bits)
enum {
    SHADOW_CAST_NONE      = 0,
    SHADOW_CAST_BLOB      = 1 << 0,
    SHADOW_CAST_PROJECTED = 1 << 1,
    SHADOW_CAST_ON_FLOOR  = 1 << 2,     // on the floor plane: the finder found no ground
};

// The collision world's ground, a ShadowGroundFn: the highest ground under
// (x, z) at or below below_y among the height fields and the tops of boxes
// and posts in `mask` (walker_ground(): a box top's normal is straight up).
// ctx is the CollisionWorld (the scene's: &scene->collision). Put colliders
// that are not ground (a model's own collider boxes) on layers outside mask
bool shadow_ground_world(const void *world, uint16_t mask, float x, float z, float below_y, ShadowGround *out);

// A blob under the caster in the plane of `ground`: centred over the caster's
// x and z, at the plane's height there, tilted to it, cfg->lift along its
// normal; its size as shadow_draw_blob()'s (ShadowConfig.blob_radius, the
// caster's bound_radius), times shadow_blob_height_scale() of the caster's
// height above that point (none above SHADOW_BLOB_MAX_HEIGHT; cfg->shrink).
// Nothing where the ground is steeper than SHADOW_GROUND_MIN_NORMAL_Y or a
// corner is behind the camera or outside the guard band, and nothing for a
// caster whose bound_radius is 0 (an empty proxy's) or not finite, where
// shadow_draw_blob() draws a bound of 0 at the full blob_radius. cfg NULL: the
// defaults. A round blob (cfg->sides 5 and up) is the polygon inscribed in
// the circle the quad's half side spans, as wide as the quad. Between
// shadow_begin() and shadow_end(); 2 triangles (the quad), sides - 2 (round)
void shadow_draw_blob_ground(const Camera *cam, const LightConfig *light, const ShadowCaster *caster,
                             const ShadowGround *ground, const ShadowGroundConfig *cfg);

// shadow_draw_projected() onto the horizontal plane y = plane_y, lifted
// ShadowConfig.offset + lift, instead of ShadowConfig.floor_y: the caster's
// mesh flattened along the sun onto a plane at another height (a platform,
// the ground's height under a caster on a slope). Between shadow_begin() and
// shadow_end()
void shadow_draw_projected_at(const Camera *cam, const LightConfig *light, const ShadowCaster *caster,
                              float plane_y, float lift);

// The caster's shadow on the ground under it, by light->shadow.mode: finds
// the ground (cfg->find at the caster's position, below position.y +
// cfg->reach), then a blob in its plane (SHADOW_BLOB, or SHADOW_PROJECTED
// for a caster without a mesh) or the mesh projected onto the horizontal
// plane at its height (SHADOW_PROJECTED); no ground: shadow.h's own blob or
// projection on the floor plane (cfg->floor_fallback), or nothing. Returns
// what it drew (SHADOW_CAST_* bits; a shadow off screen still counts).
// SHADOW_CAST_NONE, nothing drawn, for a caster whose bound_radius is 0 (a
// proxy that did not load: an empty mesh) or whose position or bound is not
// finite, whatever the mode and the ground.
// Between shadow_begin() and shadow_end(); cfg NULL: the defaults (no
// finder: the floor plane, as shadow.h)
int shadow_draw_grounded(const Camera *cam, const LightConfig *light, const ShadowCaster *caster,
                         const ShadowGroundConfig *cfg);

// The scene's casters on the ground: every visible object with
// SCENE_OBJ_CASTS_SHADOW and a mesh, as scene_shadow_casters() takes them
// (the blob sized by the mesh's bounding radius times the wider horizontal
// scale, the mesh projected with the object's matrix), each through
// shadow_draw_grounded(). A model object's SceneObject.mesh is its shadow
// proxy (docs/MODELS.md, "Shadows of models"); an object whose mesh is empty
// (a proxy that did not load: bound 0) casts nothing here, where
// scene_shadow_casters() gives it a blob of the full blob_radius. For a pass
// of the game's own, between shadow_begin() and shadow_end()
void shadow_ground_casters(const struct Scene *scene, const Camera *cam, const LightConfig *light,
                           const ShadowGroundConfig *cfg);

// scene_draw_shadows() on the ground: nothing while the frame's lighting has
// SHADOW_OFF, else shadow_begin(), shadow_ground_casters() with the frame's
// camera and lighting, shadow_end(). Profiled as "shadows". Call it where
// scene_draw_shadows() would be called (after the floor and the ground are
// drawn, before the objects), not both
void shadow_ground_draw_scene(const struct Scene *scene, const ShadowGroundConfig *cfg);

#endif

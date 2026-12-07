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
 *
 * Blended shadows (Phase 4 SH1, docs/LIGHTING.md "Blended shadows"):
 * shadow_begin() draws every shadow in one opaque grey, which replaces the
 * ground under it. After it, shadow_pass_blend() makes the pass's triangles
 * darken what is there instead (the RDP's blender: colour x a + framebuffer x
 * (1 - a), the strength a from ShadowConfig.darkness), so the ground's
 * texture and light show through; shadow_pass_hard() returns to the grey,
 * within the same pass:
 *             shadow_begin(cam, light);
 *             ... hard casters ...
 *             shadow_pass_blend(light, &blend);
 *             ... blended casters (any draw function of shadow.h or this file) ...
 *             shadow_pass_soft(light, &blend);
 *             ... soft blobs (shadow_draw_blob_soft()) ...
 *             shadow_end();
 */

#include <stdbool.h>
#include <stdint.h>
#include "shadow.h"
#include "shadow_ground_calc.h"
#include "shadow_clip_calc.h"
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

// --- Blended shadows (defaults: -D in CFLAGS, docs/CONFIG.md) ---

// The strength (the share of the ground's brightness a shadow takes away) at
// ShadowConfig.darkness 0 and 1; in between on a straight line, so Lighting's
// Shadow Dark keeps its meaning: the demo's Light, Medium and Dark (0.3, 0.6,
// 0.9) leave 57 %, 39 % and 21 % of the ground's brightness
#ifndef SHADOW_BLEND_STRENGTH_LO_DEFAULT
#define SHADOW_BLEND_STRENGTH_LO_DEFAULT 0.25f
#endif
#ifndef SHADOW_BLEND_STRENGTH_HI_DEFAULT
#define SHADOW_BLEND_STRENGTH_HI_DEFAULT 0.85f
#endif
// A soft blob's core: the part of its radius at full strength (0: a cone)
#ifndef SHADOW_BLEND_SOFT_CORE_DEFAULT
#define SHADOW_BLEND_SOFT_CORE_DEFAULT 0.5f
#endif

struct ShadowGroundConfig;
// The scene-level calls' loop for a blend (shadow_ground_casters_blend())
typedef void (*ShadowBlendCastersFn)(const struct Scene *scene, const Camera *cam, const LightConfig *light,
                                     const struct ShadowGroundConfig *cfg);

struct ShadowBlend;
// A blend's pass and fade calls, reached through the blend (below)
typedef void (*ShadowPassFn)(const LightConfig *light, const struct ShadowBlend *b);
typedef bool (*ShadowFadeFn)(const LightConfig *light, const struct ShadowBlend *b, float factor);

// What a blended pass draws: shadow_pass_blend() and shadow_pass_soft() read
// it once (nothing keeps the pointer); ShadowGroundConfig.blend keeps one for
// the scene-level calls
typedef struct ShadowBlend {
    float   strength_lo;    // the strength at darkness 0 (0..1)
    float   strength_hi;    // ... at darkness 1
    uint8_t tint[3];        // what the ground is drawn toward (RGB): black darkens it alone
    bool    once;           // each pixel darkened once per plane: the pass writes Z, and the RDP's
                            //   Z mode while blending passes a pixel only strictly in front, so a
                            //   second triangle in the same plane fails where the depth's rounding
                            //   allows (not at low views: docs/LIGHTING.md, "Overlaps").
                            //   SHADOW_DEPTH_OFFSET only (decal shadows: ignored, debug builds log
                            //   it once). What is drawn after the shadows is depth-tested against
                            //   the shadows' planes
    bool    soft;           // the scene-level calls draw their blobs soft (shadow_draw_blob_soft())
    float   soft_core;      // the soft blobs' core (0..SHADOW_SOFT_CORE_MAX of their radius; 0: a cone),
                            //   read by shadow_pass_soft(): every soft blob of that pass has it
    ShadowBlendCastersFn casters;   // filled by SHADOW_BLEND(), not by hand: the scene-level calls'
                            //   blended loop. Through the blend, so that a game that never builds
                            //   one links none of shadow_ground_blend.c (its size: below)
    float   fade_start;     // the fade by distance (SH2, "Fade by distance" below), set by
    float   fade_end;       //   SHADOW_BLEND_FADED(): the scene-level calls' casters at full strength
                            //   up to fade_start world units from the camera, fading to none at
                            //   fade_end (a straight line in the distance), none past it. In a blend
                            //   built with SHADOW_BLEND() the scene-level calls ignore them
    ShadowPassFn pass;      // filled by the macros: shadow_pass_blend(), for the clipped scene-level
                            //   calls (shadow_ground_casters_clip()), which link no blend code of
                            //   their own
    ShadowFadeFn fade;      // filled by SHADOW_BLEND_FADED(): shadow_pass_fade(), for the same; NULL
                            //   with SHADOW_BLEND()
} ShadowBlend;

#define SHADOW_BLEND_DEFAULT_FIELDS \
    .strength_lo = SHADOW_BLEND_STRENGTH_LO_DEFAULT, .strength_hi = SHADOW_BLEND_STRENGTH_HI_DEFAULT, \
    .tint = {0, 0, 0}, .once = false, .soft = false, .soft_core = SHADOW_BLEND_SOFT_CORE_DEFAULT, \
    .casters = shadow_ground_casters_blend, .fade_start = 0.0f, .fade_end = 0.0f, .pass = shadow_pass_blend, \
    .fade = NULL
// The defaults, then the fields named (a later one wins):
//   static const ShadowBlend blend = SHADOW_BLEND(.once = true);
// Build it with the macro (or copy one so built): .casters is filled there
#define SHADOW_BLEND(...) ((ShadowBlend){SHADOW_BLEND_DEFAULT_FIELDS, __VA_ARGS__})
// A blend whose scene-level casters fade in by distance (SH2): full strength
// up to `start` world units from the camera, none from `end`; the fields named
// after them as in SHADOW_BLEND():
//   static const ShadowBlend blend = SHADOW_BLEND_FADED(900.0f, 1500.0f, .once = true);
// It names the faded loop (shadow_ground_casters_fade(), shadow_ground_fade.c):
// a game that blends without it links none of the fade code
#define SHADOW_BLEND_FADED(start, end, ...) \
    ((ShadowBlend){SHADOW_BLEND_DEFAULT_FIELDS, .casters = shadow_ground_casters_fade, .fade = shadow_pass_fade, \
                   .fade_start = (start), .fade_end = (end), __VA_ARGS__})

// shadow_ground_casters() with cfg->blend set comes here (through
// ShadowBlend.casters; a game calls shadow_ground_casters()): the pass
// blended by cfg->blend (shadow_pass_blend(); with .soft in SHADOW_BLOB mode
// shadow_pass_soft() and every blob soft, on the floor plane too, then back to
// the flat blend), the scene's casters as shadow_ground_casters() takes them.
// The pass is left blended (flat). cfg or cfg->blend NULL: the casters hard,
// the pass untouched
void shadow_ground_casters_blend(const struct Scene *scene, const Camera *cam, const LightConfig *light,
                                 const struct ShadowGroundConfig *cfg);
// What SHADOW_BLEND_FADED() puts in .casters (SH2): with the blend's band off,
// shadow_ground_casters_blend() as it is (a jump to it); with it on, the same
// casters, each one's strength faded by its distance to the camera
// (shadow_pass_fade()), a caster past fade_end not drawn (skipped after the
// loop has built its caster, before its ground or shadow). The pass is left
// blended (flat) at its full strength (shadow_ground_fade.c)
void shadow_ground_casters_fade(const struct Scene *scene, const Camera *cam, const LightConfig *light,
                                const struct ShadowGroundConfig *cfg);
// (declared here for the macros; documented below)
void shadow_pass_blend(const LightConfig *light, const struct ShadowBlend *b);
bool shadow_pass_fade(const LightConfig *light, const struct ShadowBlend *b, float factor);

typedef struct ShadowGroundConfig {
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
    const ShadowBlend *blend;   // NULL (the default): hard, shadow_begin()'s grey. Else the casters of
                            //   shadow_ground_casters() and shadow_ground_draw_scene() are blended
                            //   by it. A pointer that cannot be a blend (not 4-aligned, outside
                            //   RDRAM) or a blend not built with SHADOW_BLEND(): drawn hard, logged once
} ShadowGroundConfig;

// The defaults, then the fields named (a later one wins):
//   ShadowGroundConfig g = SHADOW_GROUND_CONFIG(.find = shadow_ground_world, .ctx = &scene->collision);
// Build it with the macro (or copy one so built): a config filled field by
// field on the stack keeps the toolchain's 0xFE pattern in the fields it
// skips (.sides would draw the largest round blob, .blend point nowhere: the
// sides are clamped and the casters drawn hard; debug builds log each once)
// The layers clash: shadow_ground_world() takes every box top on .mask's
// layers as ground, a caster's own collider box included, so a model with
// colliders from its parts (model_collider.h) puts them on a layer outside
// .mask, or its shadow lands on their tops (or .reach stays below them)
#define SHADOW_GROUND_CONFIG_DEFAULT_FIELDS \
    .find = NULL, .ctx = NULL, .mask = COLLISION_LAYER_ENV, .reach = SHADOW_GROUND_REACH_DEFAULT, \
    .lift = SHADOW_GROUND_LIFT_DEFAULT, .shrink = 0.0f, .floor_fallback = true, \
    .sides = SHADOW_GROUND_SIDES_DEFAULT, .blend = NULL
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
// of the game's own, between shadow_begin() and shadow_end().
// cfg->blend set: the casters are blended by it (shadow_pass_blend() first;
// with .soft and SHADOW_BLOB, every blob soft in shadow_pass_soft()'s mode,
// on the floor plane too), and the pass is left blended (flat), so a draw
// after it is blended as well: shadow_pass_hard() to draw hard again
void shadow_ground_casters(const struct Scene *scene, const Camera *cam, const LightConfig *light,
                           const ShadowGroundConfig *cfg);

// scene_draw_shadows() on the ground: nothing while the frame's lighting has
// SHADOW_OFF, else shadow_begin(), shadow_ground_casters() with the frame's
// camera and lighting, shadow_end(). Profiled as "shadows". Call it where
// scene_draw_shadows() would be called (after the floor and the ground are
// drawn, before the objects), not both
void shadow_ground_draw_scene(const struct Scene *scene, const ShadowGroundConfig *cfg);

// --- Blended shadows (Phase 4 SH1; docs/LIGHTING.md "Blended shadows") ---
//
// Each call switches what the pass's later triangles do, until the next of
// them or shadow_end(); between shadow_begin() and shadow_end() only, in the
// frame's drawing. b NULL, or a pointer that cannot be a blend (not
// 4-aligned, outside RDRAM; debug builds log it once): SHADOW_BLEND()'s
// defaults. The strength is read
// from light->shadow.darkness when the call is made. Build b with
// SHADOW_BLEND() (debug builds log a blend filled field by field once; its
// flags count as set when their byte is not 0).
// Code: shadow_ground_blend.c, linked by a game that calls one of these or
// builds a ShadowBlend (named to sort after shadow_ground.c, so that the T5b
// functions keep their addresses in a game that links it). The Tiny3D example's release build links 5.6 KB of it (6.2 KB
// debug): the pass's modes 0.9 KB, the blended loop 0.25, the soft blob 4.5
// (with its own inlined copy of shadow_ground_calc.h's quad and polygon:
// sharing shadow_ground.c's would make them out-of-line calls of the T5b blob
// too); each call above a few more bytes.
//
// The pass's triangles blended: the flat combiner, the colour b->tint with
// the strength as its alpha, the blender colour x a + framebuffer x (1 - a)
// (RDPQ_BLENDER_MULTIPLY), Z read; Z written with b->once (SHADOW_DEPTH_OFFSET
// only). Every draw function of shadow.h and of this file but
// shadow_draw_blob_soft() draws in it. One RSP mode command batch (the RDP:
// a pipe sync, SET_COMBINE, SET_OTHER_MODES) and a SET_PRIM_COLOR
void shadow_pass_blend(const LightConfig *light, const ShadowBlend *b);

// The soft blobs' mode: as shadow_pass_blend(), but the alpha of each pixel is
// the strength times the triangle's own (shade) alpha, and no Z is written
// (a soft blob's faint rim would hide what is drawn after it there). The
// soft blobs drawn in it take b->soft_core as their core. Only
// shadow_draw_blob_soft() draws in it: the flat triangles of the other draw
// functions carry no shade, which the RDP validator reports. Go back with
// shadow_pass_blend() or shadow_pass_hard() before drawing them
void shadow_pass_soft(const LightConfig *light, const ShadowBlend *b);

// Back to shadow_begin()'s hard mode (it calls shadow_begin() again: the
// opaque grey, the scene's depth mode): a standard-mode reset and three mode
// changes on the RDP, as at the pass's start
void shadow_pass_hard(const Camera *cam, const LightConfig *light);

// A soft blob: shadow_draw_blob_ground()'s blob (its place, size, cut-off,
// ShadowGroundConfig.sides and .lift), drawn as a fan of shade triangles whose
// alpha is 1 inside the core (the soft pass's: shadow_pass_soft()'s
// .soft_core) and falls to 0 at the rim. In shadow_pass_soft()'s mode only. A
// cone draws one triangle a side, a core sides - 2 + 2 x sides
// (shadow_soft_triangles()): an octagon 8 or 22
void shadow_draw_blob_soft(const Camera *cam, const LightConfig *light, const ShadowCaster *caster,
                           const ShadowGround *ground, const ShadowGroundConfig *cfg);

// --- Fade by distance (Phase 4 SH2; docs/LIGHTING.md "Fade by distance") ---
//
// A shadow that appears at full strength where a caster comes into range
// pops. A blended pass can fade it in: its strength is the alpha of the
// pass's colour, so a caster's shadow is drawn lighter by one
// SET_PRIM_COLOR before it. A hard pass cannot: its grey replaces the
// ground, whatever its alpha (the remedies are a longer range or blending).
// The factor for a caster's distance: shadow_fade_factor() (shadow_ground_calc.h,
// pure); the band for the scene-level calls: a blend built with
// SHADOW_BLEND_FADED(start, end, ...) (two numbers). Code: shadow_ground_fade.c,
// linked by a game that builds a faded blend or calls shadow_pass_fade(); a
// game that blends without fading links none of it.

// In a blended or soft pass (after shadow_pass_blend() or _soft()): the
// strength b gives for light->shadow.darkness times `factor` (0..1, clamped)
// for the shadows drawn from now on. One SET_PRIM_COLOR, issued only when the
// rounded alpha differs from the one in force (every blended or soft pass
// starts at its full strength, whoever started it). A factor of 1 with the
// full strength in force costs a compare. False when nothing is left to draw
// (the alpha rounds to 0): skip the caster. b NULL: SHADOW_BLEND()'s defaults,
// as shadow_pass_blend() takes them. Pass the blend the pass was set with. Not
// in a hard pass: a blend's colour would replace the grey (its tint at the
// faded alpha, opaque: a hard pass's blender is off)
bool shadow_pass_fade(const LightConfig *light, const ShadowBlend *b, float factor);

// --- Long shadows beside the camera (Phase 4 SH2; docs/LIGHTING.md
// "Clipped projection") ---
//
// shadow_draw_projected() (pinned) drops a triangle with a corner behind the
// eye's plane or outside the guard band; a long shadow whose triangles reach
// under or beside the camera loses them one by one. These draw the same
// shadow with such triangles clipped (shadow_clip_calc.h): the same matrix,
// the same depth with the scene's depth bias, the same faces (a face turned
// from the sun casts nothing; decided per triangle from its own corners
// before it is clipped), TRIFMT_ZBUF triangles in whatever mode the pass is
// in (hard, blended, .once). Cold code (shadow_ground_clip.c), linked only by
// a game that calls one of these.

// shadow_draw_projected_at()'s shadow (onto the plane y = plane_y, lifted
// ShadowConfig.offset + lift), every triangle clipped where needed: 1.3 to 1.4
// times the pinned projection's work where nothing needs cutting. For a caster
// drawn in several calls (a proxy in pieces), decide once with the prepared
// test (shadow_clip_test_prepare() and _needs(), below) and call this or
// shadow_draw_projected_at() for each piece
void shadow_draw_projected_at_clip(const Camera *cam, const LightConfig *light, const ShadowCaster *caster,
                                   float plane_y, float lift);

// The call to use: the pinned projection when the shadow of the caster's
// bounding sphere (a flat ellipse on the plane) lies wholly in front of the
// eye's plane and inside the guard band (shadow_clip_test_*(),
// shadow_clip_calc.h: exact for that ellipse, so conservative for the
// shadow), else the clipped one. A shadow away from the camera costs the
// pinned call plus the test (five planes, five square roots); one that reaches
// beside or under the camera the clipped call. The first: on the floor plane
// (ShadowConfig.floor_y, as shadow_draw_projected()); the second: onto the
// plane y = plane_y lifted `lift` (as shadow_draw_projected_at()). The sphere
// is mesh_world_sphere()'s, which does not hold a mesh under a model matrix
// with shear (a non-uniform scale after a rotation): the pinned cull has the
// same limit
void shadow_draw_projected_auto(const Camera *cam, const LightConfig *light, const ShadowCaster *caster);
void shadow_draw_projected_at_auto(const Camera *cam, const LightConfig *light, const ShadowCaster *caster,
                                   float plane_y, float lift);

// shadow_draw_grounded() with its projections through the _auto calls (blobs
// as it draws them): the same ground, the same return value
int shadow_draw_grounded_clip(const Camera *cam, const LightConfig *light, const ShadowCaster *caster,
                              const ShadowGroundConfig *cfg);

// The scene-level calls with every projection through
// shadow_draw_grounded_clip(): shadow_ground_casters() and
// shadow_ground_draw_scene() otherwise (cfg->blend blends them, the band of a
// SHADOW_BLEND_FADED() blend fades them, the pass is left as those leave it;
// the blend's code is reached through the blend's own pointers, so a game
// whose shadows are all hard links no blend or fade code through these). In SHADOW_BLOB mode there
// is nothing to clip: they are the plain calls. A separate pair rather than
// a field of ShadowGroundConfig: the config has no room for a pointer (its
// size is fixed by the builds that do not ask for this), and a flag would
// link the clipper into every game that draws scene-level shadows
void shadow_ground_casters_clip(const struct Scene *scene, const Camera *cam, const LightConfig *light,
                                const ShadowGroundConfig *cfg);
void shadow_ground_draw_scene_clip(const struct Scene *scene, const ShadowGroundConfig *cfg);

// The _auto calls' test, prepared once for a camera and a sun and asked per
// caster (a few multiplications, no root): the five planes of
// shadow_clip_calc.h for the camera's view-projection, each with what a
// shadow's ellipse of unit radius reaches along it for this sun.
// shadow_clip_test_needs() takes the caster's world bounding sphere (a mesh's
// bound_center and bound_radius under its matrix), the plane as
// shadow_draw_projected_at() takes it (plane_y, and offset + lift: the drawn
// plane's height over it) and a slack: how far the drawn plane may move up or
// down between the calls the answer is for (0 for one call; its sign means
// nothing). True: the clipped path; true as well, before any arithmetic, for
// a value that is not finite or past SHADOW_CLIP_INPUT_MAX in size or a
// radius below 0 (shadow_clip_test_sphere_checked()). ShadowClipTest is a few
// dozen floats: keep it with the frame's other state (the valley: its heap
// block). A game that keeps answers over frames, as the valley does, keys them
// on everything the test reads: the view-projection, the sun, the plane's
// height and ShadowConfig.offset with the lift, and the slack
void shadow_clip_test_prepare(ShadowClipTest *t, const Camera *cam, const LightConfig *light);
bool shadow_clip_test_needs(const ShadowClipTest *t, const vec3_t *center, float radius, float plane_y,
                            float plane_lift, float slack);

// What the calls above did since boot (every build; read the difference
// over a window): the _auto calls sent to the pinned projection, the calls
// that entered the clipped path (an _auto call sent there, and each
// shadow_draw_projected_at_clip(), those that then draw nothing included: no
// draw header, a low sun, a shadow out of view), the triangles the clipped
// path had to cut and the triangles it drew (a cut triangle's fan counts each
// of its own)
typedef struct {
    uint32_t pinned;
    uint32_t clipped;
    uint32_t cut;
    uint32_t triangles;
} ShadowClipStats;
const ShadowClipStats *shadow_clip_stats(void);

#endif

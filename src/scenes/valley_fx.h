#ifndef VALLEY_FX_H
#define VALLEY_FX_H

/*
 * The shrine valley's effects (Phase 4 E2, docs/SHOWCASE2.md "The last art
 * pass"): what the CPU path adds to the Tiny3D scenery of valley_scene.c, each
 * through the engine's API, each measured and each with a switch.
 *
 *   - the sky panorama behind the ridges (render/skybox.h; the valley's own
 *     dusk ridges, assets/valley_sky.png)
 *   - a flame in each lantern near enough to see: an animated billboard of a
 *     flame sheet, drawn on the camera's side of the lit paper
 *     (render/billboard.h, render/anim_texture.h)
 *   - fireflies by the path: one set of textured, alpha-blended particle
 *     emitters (additive wraps over the lit ground; render/particle.h), soft
 *     dots, none drawn within a few units of the eye
 *   - shadows: with Shadows = Projected the lanterns and the gate's posts
 *     project low proxies along the sun where the ground under their shadow
 *     is level, round blobs on the height field elsewhere and with Blob; the
 *     relic projected onto the plinth or a blob on its pedestal
 *     (render/shadow_ground.h)
 *
 * The images (the panorama, the flame and firefly sheets) are made by
 * assets/blender/valley_fx_assets.py (plain Python), their clips are
 * assets/anim/valley_flame.json and valley_fly.json.
 *
 * Fog is the scene's own (valley_scene.c: the time of day's fog over the
 * valley's length), and the roof's underside is geometry of the model.
 *
 * VALLEY_FX (make VALLEY_FX=<mask>, any build of the demo; the options stamp
 * records it) switches each feature at compile time, for a measuring build
 * that attributes cost per feature: the bits below, default all of them. A
 * feature off here is off whatever the Start menu says. The VALLEY rows and
 * VALLEY_META print the mask.
 */

#include <stdbool.h>
#include "../scene/scene.h"

#define VALLEY_FX_FOG        0x01   // the time of day's fog in the Tiny3D pass and on the CPU path
#define VALLEY_FX_PANORAMA   0x02   // the sky panorama
#define VALLEY_FX_FLAMES     0x04   // the lanterns' flames
#define VALLEY_FX_FIREFLIES  0x08   // the fireflies
#define VALLEY_FX_SHADOWS    0x10   // blob and projected shadows
#define VALLEY_FX_ROOF       0x20   // the roof's underside (its near form: the model's "shrine_roof")
#define VALLEY_FX_ALL        0x3F
#ifndef VALLEY_FX
#define VALLEY_FX VALLEY_FX_ALL
#endif
#define VALLEY_FX_ON(bit) ((VALLEY_FX & (bit)) != 0)

/*
 * The shadows' style (Phase 4 SH1, docs/SHOWCASE2.md "Blended shadows"): how
 * the shadow pass draws (render/shadow_ground.h, "Blended shadows").
 *   0 hard: shadow_begin()'s opaque grey, as before SH1 (the default)
 *   1 blended: the ground darkened by the shadow's strength (Shadow Dark)
 *   2 blended once: the same, each pixel darkened once in a caster's plane
 *     (the pass writes Z)
 *   3 soft: 2, its round blobs soft (dark inside, clear at the rim)
 *   4 stacked: 3, a lantern projected piece by piece (roof, lamp, shaft), each
 *     piece's plane a little below the one drawn before it, so that with Z
 *     written a piece darkens only where no piece above it has (2 alone
 *     cannot: the depths of two triangles in one plane differ by more than
 *     the Z-buffer keeps; docs/LIGHTING.md, "Overlaps")
 *   5 by depth: 4 with every piece on the same plane, each drawn a little
 *     nearer in depth than the piece drawn after it (the light's depth bias)
 *     instead of higher: no parallax between the pieces
 * Only a build given make VALLEY_SHADOW=<n> has them (any build of the demo,
 * 0 included; the options stamp records it): it starts in style n, D-Right
 * steps through the styles at run time and the HUD's title names it (no Start
 * menu row: the Lighting and Environ tabs are full), VALLEY=1's light check
 * shows each style at the gate with the sun at Sunset, and a VALLEY_SHADOW_META
 * row says which. A build without it, debug or release, compiles the hard
 * style alone, the valley as before SH1, and links none of the blend code.
 */
enum { VALLEY_SHADOW_HARD, VALLEY_SHADOW_BLEND, VALLEY_SHADOW_ONCE, VALLEY_SHADOW_SOFT, VALLEY_SHADOW_STACK,
       VALLEY_SHADOW_DEPTH, VALLEY_SHADOW_STYLES };
/*
 * The two fixes of SH2 (docs/SHOWCASE2.md "Shadows near and far"), in the
 * same builds, each switched at run time (D-Left steps off, clip, fade, both;
 * a build starts with both):
 *   clip: a projection that reaches beside or under the camera is clipped
 *     instead of losing its triangles (render/shadow_ground.h, the prepared
 *     test once per caster, shadow_draw_projected_at_clip()), in every style
 *   fade: in the blended styles (1 to 5) every caster fades in over the last
 *     35 % of its range (shadow_pass_fade()), the range the same 24 units; the
 *     hard style cannot fade (its grey replaces the ground)
 */
enum { VALLEY_FIX_OFF, VALLEY_FIX_CLIP, VALLEY_FIX_FADE, VALLEY_FIX_BOTH, VALLEY_FIXES };
#ifdef VALLEY_SHADOW
#define VALLEY_SHADOW_CHOICE 1
#else
#define VALLEY_SHADOW_CHOICE 0
#define VALLEY_SHADOW VALLEY_SHADOW_HARD
#endif

#define VALLEY_UNIT 64.0f           // engine units per Blender unit (MODEL_SCALE)

#if ENGINE_T3D
#include "../collision/heightfield.h"
#include "../render/billboard.h"
#include "../render/lighting.h"
#include "../render/mesh.h"

// What the last frame drew, for the HUD and the VALLEY rows
typedef struct {
    int   flames;                   // flames drawn
    int   shadows;                  // shadows drawn (blobs, projections, the relic's)
    int   projected;                // ... of them projected from a proxy
    int   fitting;                  // casters whose ground lets them project, for the frame's sun
    int   fireflies;                // particles alive
    float flame_us, shadow_us;      // CPU, moving averages over about 32 frames
    float sun[3];                   // the projection's sun: the scene's, raised to 30 degrees at least
#if VALLEY_SHADOW_CHOICE
    int   clipped;                  // projections that went through the clipped path (SH2's clip)
    int   cut;                      // ... and the triangles it cut
    int   faded;                    // shadows drawn below their full strength (SH2's fade)
    float clip_us;                  // CPU of the clip's decision (clip_decide(): the test prepared, one question per
                                    //   projected caster), averaged; 0 with nothing to decide
    float fade_us;                  // CPU of the fade's changes of strength in the frame (valley_fade()), averaged
#endif
} ValleyFxStats;

// on_init, after the relic and the height field: loads the sheets, makes the
// emitters, finds the ground under each caster once (the field's surface,
// its posts left out). relic_object: the relic's scene object (-1: none)
void valley_fx_init(Scene *scene, const HeightField *ground, const Mesh *relic, int relic_object);

// The panorama on or off (load code: allocates; call from update code)
void valley_fx_set_panorama(bool on);

// The sun the shadows are cast by, toward the sun (the scene's light
// direction: Lighting > Sun Dir with Valley Light = Sun, the bake's sun with
// Baked). A projection raises it to 30 degrees at least, and decides per
// caster whether the ground along its shadow lets it project (cold: call it
// when the direction changes; valley_fx_init() takes the last one given)
void valley_fx_set_sun(const float toward[3]);

// The scene's shadow settings: `mode` a ShadowMode (Lighting > Shadows; off
// when VALLEY_FX has no VALLEY_FX_SHADOWS), `darkness` (Shadow Dark), the
// valley's blob size and depth mode
void valley_fx_set_shadows(LightConfig *L, int mode, float darkness);

#if VALLEY_SHADOW_CHOICE
// The shadows' style (VALLEY_SHADOW_*, above; builds given VALLEY_SHADOW):
// taken from the next frame's pass; the name of a style for the HUD and the
// log rows
void        valley_fx_set_shadow_style(int style);
int         valley_fx_shadow_style(void);
const char *valley_fx_shadow_style_name(int style);
// SH2's fixes (VALLEY_FIX_*, above): taken from the next frame's pass; the
// name of a state ("off", "clip", "fade", "both")
void        valley_fx_set_shadow_fix(int fix);
int         valley_fx_shadow_fix(void);
const char *valley_fx_shadow_fix_name(int fix);
#endif

// on_update: the flames' players, the fireflies near the camera, the particles
void valley_fx_update(Scene *scene, float dt);

// In the post-draw, after the Tiny3D pass and the scene's objects (the
// relic): the shadows, by the frame's light (its shadow mode and darkness)
void valley_fx_shadows(const Scene *scene);

// Then the lanterns' flames, one billboard_draw_at() each in the caller's own
// loop. The caller's frame lies on the stack over mesh_draw()'s, whose pinned
// data are a few hundred bytes below it (tools/hot_data.py), so the loop is
// the post-draw's, everything else is here, and the loop keeps nothing across
// the call: valley_fx_flame_next() gives the next flame this frame shows (near
// enough, in view; NULL when none is left or the effect is off), with what to
// draw it with (the flame's light: an ambient of 1, its own colours).
// _begin() and _end() around the loop count and time it:
//   valley_fx_flames_begin();
//   for (const ValleyFlame *f; (f = valley_fx_flame_next()) != NULL;)
//       billboard_draw_at(f->bb, &f->at, f->cam, f->light);
//   valley_fx_flames_end();
typedef struct {
    const BillboardData *bb;
    const Camera        *cam;
    const LightConfig   *light;
    vec3_t               at;
} ValleyFlame;
void               valley_fx_flames_begin(void);
const ValleyFlame *valley_fx_flame_next(void);
void               valley_fx_flames_end(void);

// Then the fireflies, timed in the profiler's particle slot:
//   particle_draw(valley_fx_fireflies_begin());
//   valley_fx_fireflies_end();
// _begin() gives the frame's camera with its near plane pushed out, so no
// firefly is drawn so near the eye that it fills the screen (the camera
// itself if the heap block is missing)
const Camera *valley_fx_fireflies_begin(void);
void          valley_fx_fireflies_end(void);

// Everything is freed here (on_cleanup)
void valley_fx_cleanup(void);

const ValleyFxStats *valley_fx_stats(void);
#endif

#endif

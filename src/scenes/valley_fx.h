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
 *     emitters (additive wraps over the lit ground; render/particle.h)
 *
 * The images (the panorama, the flame and firefly sheets) are made by
 * assets/blender/valley_fx_assets.py (plain Python), their clips are
 * assets/anim/valley_flame.json and valley_fly.json.
 *   - shadows: blobs on the height field under the lanterns and the gate's
 *     posts, the relic's on its pedestal (blob) or on the plinth (projected)
 *     (render/shadow_ground.h)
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

#define VALLEY_UNIT 64.0f           // engine units per Blender unit (MODEL_SCALE)

#if ENGINE_T3D
#include "../collision/heightfield.h"
#include "../render/lighting.h"
#include "../render/mesh.h"

// What the last frame drew, for the HUD and the VALLEY rows
typedef struct {
    int   flames;                   // flames drawn
    int   shadows;                  // shadows drawn (blobs and the relic's)
    int   fireflies;                // particles alive
    float flame_us, shadow_us;      // CPU, moving averages over about 32 frames
} ValleyFxStats;

// on_init, after the relic and the height field: loads the sheets, makes the
// emitters, finds the ground under each caster once (the field's surface,
// its posts left out). relic_object: the relic's scene object (-1: none)
void valley_fx_init(Scene *scene, const HeightField *ground, const Mesh *relic, int relic_object);

// The panorama on or off (load code: allocates; call from update code)
void valley_fx_set_panorama(bool on);

// The scene's shadow settings: `mode` a ShadowMode (Lighting > Shadows; off
// when VALLEY_FX has no VALLEY_FX_SHADOWS), `darkness` (Shadow Dark), the
// valley's blob size and depth mode
void valley_fx_set_shadows(LightConfig *L, int mode, float darkness);

// on_update: the flames' players, the fireflies near the camera, the particles
void valley_fx_update(Scene *scene, float dt);

// on_draw, after the Tiny3D pass, before the scene's objects: the shadows
// (by the frame's light: its shadow mode and darkness), then the flames
void valley_fx_shadows(const Scene *scene);
void valley_fx_flames(void);

// The fireflies are drawn by the scene's post-draw (particle_draw(), after
// the scene's objects); everything is freed here (on_cleanup)
void valley_fx_cleanup(void);

const ValleyFxStats *valley_fx_stats(void);
#endif

#endif

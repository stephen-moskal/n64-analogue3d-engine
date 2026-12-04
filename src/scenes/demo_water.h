#ifndef DEMO_WATER_H
#define DEMO_WATER_H

/*
 * The Legacy scene's material effects (ROADMAP_v2 Phase 3 S11b,
 * docs/RENDERING.md "Material effects"): a stone pond of two-layer water in
 * the front left of the floor (the water scrolls one way, a detail texture of
 * ripples another, translucent over the basin) and a ground path along the
 * left edge, its texture repeated and mipmapped, so that its far end does not
 * shimmer. Both are runtime meshes made by tools/gen_material_assets.py
 * (assets/meshes/fx_pond.json, fx_ground.json), drawn by the engine as scene
 * objects. Environ > Water FX switches them: On, No Mips (the path without
 * its mipmaps: the shimmer they remove), Still (the effects' clock paused),
 * Off.
 */

struct Scene;

// Environ > Water FX (game_settings.c)
typedef enum {
    DEMO_WATER_ON,
    DEMO_WATER_NO_MIPMAPS,
    DEMO_WATER_STILL,
    DEMO_WATER_OFF,
} DemoWaterMode;

// In the scene's init: loads the two meshes and their textures (the game's
// sheet slot range, game_textures.h) and adds their objects
void demo_water_init(struct Scene *scene);
// The option, now (the end of the scene's init) and when it changes (update)
void demo_water_apply(struct Scene *scene);
void demo_water_update(struct Scene *scene);
// In the scene's cleanup: the meshes, then their textures
void demo_water_cleanup(void);

#endif

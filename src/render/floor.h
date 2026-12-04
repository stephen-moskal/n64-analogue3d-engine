#ifndef FLOOR_H
#define FLOOR_H

#include "camera.h"
#include "lighting.h"

// The engine's floor (docs/LIGHTING.md, "The floor"): one checkered grid of
// FLOOR_TILES x FLOOR_TILES tiles in the plane y = FLOOR_Y, centred on the
// origin, FLOOR_HALF_SIZE to each side. Compile-time values (floor_draw() is
// pinned code, a runtime option would cost it per vertex): a game sets its
// own with -D in CFLAGS and a clean build, never with a #define in one of its
// files: floor.c, lighting.c and shadow.c must see the same values, or the
// floor and the shadow plane disagree (docs/CONFIG.md). The defaults are the
// demo's world scale.
#ifndef FLOOR_Y
#define FLOOR_Y -100.0f             // the plane's height; lighting_init()'s shadow plane too
#endif
#ifndef FLOOR_HALF_SIZE
#define FLOOR_HALF_SIZE 500.0f      // half the side, world units
#endif
// Tiles per side. It sizes the floor grid that hot_data.ld pins at D-cache
// colour 0x0700 ((FLOOR_TILES + 1)^2 vertices, 17 B each): any increase
// pushes the shadow group's pad to the next 8 KB (CONFIG.md)
#ifndef FLOOR_TILES
#define FLOOR_TILES 10
#endif
// The two tile colours before lighting, 0..255 per channel: the defaults of
// floor_set_colors() (below)
#ifndef FLOOR_LIGHT_R
#define FLOOR_LIGHT_R 0xB0
#endif
#ifndef FLOOR_LIGHT_G
#define FLOOR_LIGHT_G 0xB0
#endif
#ifndef FLOOR_LIGHT_B
#define FLOOR_LIGHT_B 0xB0
#endif
#ifndef FLOOR_DARK_R
#define FLOOR_DARK_R  0x50
#endif
#ifndef FLOOR_DARK_G
#define FLOOR_DARK_G  0x50
#endif
#ifndef FLOOR_DARK_B
#define FLOOR_DARK_B  0x50
#endif

// Added to the floor's depth (0..1): the floor sits a little behind what
// stands on it, so the 16-bit Z-buffer cannot let it show through an object's
// foot far from the camera. Decals on the floor (shadows in the decal mode,
// Phase 3 S8) add the same, so their depth matches the floor's for the RDP's
// decal Z mode.
#define FLOOR_Z_BIAS 0.005f

void floor_draw(const Camera *cam, const LightConfig *light);

// The tile colours at run time (Wave 5 WC8, F16): the light and the dark
// squares before lighting, fog and point lights (alpha is ignored). They are
// engine-wide state: scene_init() puts back the colours the game started with
// (FLOOR_LIGHT_* / FLOOR_DARK_*, or what it set before its first scene)
// before every on_init, unless the scene inherits them (SCENE_INHERIT_FLOOR,
// scene.h). Cold: two stores; floor_draw() reads them once per call
void floor_set_colors(color_t light, color_t dark);
// Either pointer may be NULL
void floor_get_colors(color_t *light, color_t *dark);

// Shadows as decals on this floor (Phase 3 S8): in its plane, with its depth
// bias, in the RDP's decal Z mode (ShadowConfig.depth_mode). For a scene that
// draws floor_draw() before its shadows: they then show on the floor only,
// not past its edges. Call it after lighting_init() (scene setup).
static inline void floor_shadow_decal(LightConfig *light) {
    light->shadow.depth_mode = SHADOW_DEPTH_DECAL;
    light->shadow.floor_y = FLOOR_Y;
    light->shadow.offset = 0.0f;
    light->shadow.depth_bias = FLOOR_Z_BIAS;
}

#endif

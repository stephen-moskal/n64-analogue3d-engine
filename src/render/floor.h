#ifndef FLOOR_H
#define FLOOR_H

#include "camera.h"
#include "lighting.h"

#define FLOOR_Y -100.0f

// Added to the floor's depth (0..1): the floor sits a little behind what
// stands on it, so the 16-bit Z-buffer cannot let it show through an object's
// foot far from the camera. Decals on the floor (shadows in the decal mode,
// Phase 3 S8) add the same, so their depth matches the floor's for the RDP's
// decal Z mode.
#define FLOOR_Z_BIAS 0.005f

void floor_draw(const Camera *cam, const LightConfig *light);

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

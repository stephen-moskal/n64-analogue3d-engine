#ifndef BILLBOARD_H
#define BILLBOARD_H

#include <libdragon.h>
#include <stdbool.h>
#include "../math/vec3.h"
#include "camera.h"
#include "lighting.h"
#include "anim_texture.h"
#include "../scene/scene.h"

typedef enum {
    BILLBOARD_SPHERICAL,    // Fully faces camera (particles, markers)
    BILLBOARD_CYLINDRICAL,  // Only rotates around Y axis (trees, NPCs)
} BillboardMode;

typedef struct {
    int texture_slot;       // Index into texture system: the quad spans its whole sprite, any size
                            // (since Wave 5; before, 32x32 texels whatever the sprite)
    BillboardMode mode;
    float width, height;    // World-space dimensions (an animated one: in the frame's aspect, the caller's choice)
    uint8_t color[3];       // Tint / base color (modulated by lighting)

    // Animation (Phase 3 S7b, docs/BILLBOARDS.md "Animated billboards"):
    // both NULL (the default) is the static billboard above, drawn as before.
    // Set, the quad shows the player's current frame of the sheet, and
    // texture_slot is not used. The game updates the player in on_update
    // (anim_sprite_update); a sheet not loaded draws nothing.
    const AnimSprite  *anim;    // the player, playing &sheet->sheet
    const AnimTexture *sheet;   // the sheet and the slot holding its image
} BillboardData;

// Defaults (the SCENE_OBJECT() style, CONFIG.md "Defaults for the structs you
// fill in"): spherical, 50 x 50 world units, a white tint, no animation, and
// no texture (TEX_SLOT_NONE: drawn once you name a slot or an animation).
// `anim` and `sheet` are NULL only in a struct built with an initialiser or
// with static storage: one filled field by field on the stack carries the
// toolchain's fill pattern in them. Name what differs after the defaults:
//   static BillboardData tree = BILLBOARD_DATA(.texture_slot = 7, .mode = BILLBOARD_CYLINDRICAL,
//                                              .width = 120.0f, .height = 160.0f);
#define BILLBOARD_DATA_DEFAULT_FIELDS \
    .texture_slot = -1, .mode = BILLBOARD_SPHERICAL, .width = 50.0f, .height = 50.0f, .color = {255, 255, 255}
#define BILLBOARD_DATA(...)     ((BillboardData){BILLBOARD_DATA_DEFAULT_FIELDS, __VA_ARGS__})
#define BILLBOARD_DATA_DEFAULT  BILLBOARD_DATA()

// Initialize shared billboard quad mesh (call once at scene init)
void billboard_init(void);

// Free shared billboard quad mesh
void billboard_cleanup(void);

// SceneObject.on_draw callback — reads BillboardData from obj->data
void billboard_draw(SceneObject *obj, const Camera *cam, const LightConfig *light);

// The same for a billboard that is not a scene object (Phase 3 S7b): many
// sprites from a scene's own list (pickups, a crowd), drawn from on_draw
// with scene_view_camera() / scene_view_light(), centred on `position`.
// Each call is one mesh_draw(); group the calls by sheet (and, for a sheet
// larger than TMEM, by frame) so that each frame shown is uploaded once.
void billboard_draw_at(const BillboardData *data, const vec3_t *position, const Camera *cam,
                       const LightConfig *light);

#endif

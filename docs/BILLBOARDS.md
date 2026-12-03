# Billboards

Camera-facing textured quads for trees, markers and other flat props. A billboard is an ordinary `SceneObject` whose draw callback is `billboard_draw()`; every billboard shares one quad mesh and is drawn through `mesh_draw()`, so it gets frustum culling, lighting, fog and the Z-buffer like any other mesh. Particles don't use this code: they have their own renderer ([PARTICLES.md](PARTICLES.md)).

## Quick start

A tree that turns to face the camera, its sprite declared by the scene so that `scene_init()` loads it into a texture slot and `scene_cleanup()` frees it:

```c
#include "../scene/scene.h"
#include "../render/billboard.h"
#include "../render/floor.h"

#define MY_TEX_TREE 7                                   // a free texture slot (TEXTURES.md, "Texture Slots")

static BillboardData tree = {                           // the object keeps the pointer: static storage
    .texture_slot = MY_TEX_TREE,
    .mode = BILLBOARD_CYLINDRICAL,                      // stays upright
    .width = 120.0f, .height = 160.0f,                  // world units
    .color = {255, 255, 255},
};

static void my_init(Scene *scene) {
    billboard_init();                                   // the shared quad (once; repeated calls do nothing)
    SceneObject obj = {
        .position = {350.0f, FLOOR_Y + 80.0f, -150.0f}, // the centre: half its height above the floor
        .scale = {1.0f, 1.0f, 1.0f},
        .active = true, .visible = true,
        .data = &tree,
        .on_draw = billboard_draw,
    };
    scene_add_object(scene, &obj);                      // -1 when the scene is full (SCENE_MAX_OBJECTS)
}

static void my_cleanup(Scene *scene) {
    (void)scene;
    billboard_cleanup();
}

static Scene my_scene = {
    .name = "Trees",
    .texture_paths = {"rom:/tree.sprite"},              // assets/tree.png (+ tree.mksprite: CI4)
    .texture_slots = {MY_TEX_TREE},
    .texture_count = 1,
    .bg_color = {0x80, 0xA0, 0xC0, 0xFF},
    .on_init = my_init,
    .on_cleanup = my_cleanup,
};
```

Limits: the quad shows its whole texture, of any size that fits TMEM (since Wave 5; before, 32×32 only); a billboard is one of the scene's `SCENE_MAX_OBJECTS` (32), and its texture takes one of the global `TEX_MAX_SLOTS` (16) slots. Details under [Limits](#limits).

## Modes

| Mode | Orientation | Typical use |
|---|---|---|
| `BILLBOARD_SPHERICAL` | faces the camera completely, turning in yaw and pitch | markers, pickups, anything seen from any angle |
| `BILLBOARD_CYLINDRICAL` | turns about the world Y axis only, so it stays upright | trees, NPC sprites |

## API (`billboard.h`)

```c
typedef enum {
    BILLBOARD_SPHERICAL,    // Fully faces camera (particles, markers)
    BILLBOARD_CYLINDRICAL,  // Only rotates around Y axis (trees, NPCs)
} BillboardMode;

typedef struct {
    int texture_slot;       // Index into texture system
    BillboardMode mode;
    float width, height;    // World-space dimensions
    uint8_t color[3];       // Tint / base color (modulated by lighting)
} BillboardData;

void billboard_init(void);      // builds the shared quad mesh (does nothing if already built)
void billboard_cleanup(void);   // frees it
void billboard_draw(SceneObject *obj, const Camera *cam, const LightConfig *light);  // SceneObject.on_draw
```

## Adding billboards to a scene

1. Load the texture into a slot, preferably declared in `Scene.texture_paths` ([EXTENDING.md](EXTENDING.md#add-a-texture)).
2. Call `billboard_init()` in `on_init`.
3. Add a `SceneObject` with `on_draw = billboard_draw` and `data` pointing at a `BillboardData`. The object keeps the pointer, so the `BillboardData` needs storage that lives as long as the object.
4. Call `billboard_cleanup()` in `on_cleanup`.

From `spawn_billboard()` in `demo_scene.c`, which takes the `BillboardData` from a static pool:

```c
BillboardData *data = alloc_billboard_data();
if (!data) return -1;

data->texture_slot = tex_slot;
data->mode = mode;
data->width = width;
data->height = height;
data->color[0] = r;
data->color[1] = g;
data->color[2] = b;

SceneObject obj = {
    .position = pos,
    .rotation = {0, 0, 0},
    .scale = {1, 1, 1},
    .active = true,
    .visible = true,
    .data = data,
    .on_update = NULL,
    .on_draw = billboard_draw,
};

return scene_add_object(scene, &obj);
```

`width` and `height` are in world units, and the quad is centred on `obj->position`: to stand a billboard on the ground, put its centre half its height above the floor (the demo's 160-unit tree at y = −20 stands on `FLOOR_Y` = −100). `SceneObject.rotation` and `.scale` are ignored.

## How they are drawn

1. **Shared quad.** `billboard_init()` builds one `Mesh`: a unit quad (−0.5 to 0.5) in the XY plane facing +Z, four vertices and two triangles, one `MATERIAL_TEXTURED` material with `alpha_cutout = true`, and `backface_cull = false`. Its UVs are texel coordinates, set for `TEX_SIZE_DEFAULT` (32) × 32 at first.
2. **Orientation.** `billboard_draw()` builds a model matrix whose columns are `[right × width, up × height, forward, position]`:
   - spherical: `forward` points at the camera, `right = normalize(world_up × forward)`, `up = forward × right`;
   - cylindrical: `forward` is the direction to the camera flattened onto the XZ plane, `up` is the world Y axis, `right = up × forward`;
   - fallbacks: `forward` = +Z when the camera sits exactly at the billboard (spherical) or straight above or below it (cylindrical), and `right` = +X when the camera is straight above or below a spherical billboard.
3. **Per-instance state.** It copies the shared mesh's material, writes the instance's `texture_slot` and `color` into the copy, sets it with `mesh_set_material()`, sets the quad's four texture coordinates to the size of the slot's sprite when that differs from the billboard drawn before (`texture_slot_size()`; Wave 5, finding F37), then calls `mesh_draw()`. `mesh_draw()` reads the material from the mesh's draw header, not from `bb_mesh.materials[]`, so a direct write to the array would not be drawn ([MESH_SYSTEM.md](MESH_SYSTEM.md#mesh), the `draw` field and the draw header):

   ```c
   // Override shared mesh material for this instance (mesh_set_material:
   // mesh_draw reads the finalized copy)
   Material mat = bb_mesh.materials[0];
   mat.texture_slot = data->texture_slot;
   mat.base_color[0] = data->color[0];
   mat.base_color[1] = data->color[1];
   mat.base_color[2] = data->color[2];
   mesh_set_material(&bb_mesh, 0, mat);

   // Texture coordinates for this texture's size (an empty slot keeps the
   // last ones: texture_bind() asserts on it in debug builds)
   int w, h;
   if (texture_slot_size(data->texture_slot, &w, &h) && (w != bb_uv_w || h != bb_uv_h)) set_uv_size(w, h);

   mesh_draw(&bb_mesh, &model, cam, light);
   ```

   Rewriting the finalized vertices between draws is safe: `mesh_draw()` reads them on the CPU while it records, and the RDP commands of earlier draws already hold their results. Billboards of one size cost nothing more; a change of size between two billboards costs the rewrite of four vertices' coordinates (cold code, a few dozen instructions).
4. **`mesh_draw()`.** The quad is frustum-culled with its bounding sphere, and it is a single planar face group, so it is lit once, with its normal pointing at the camera, and never back-face culled. The RDP mode is set (textured, alpha compare on), the texture is bound through the TMEM owner (loaded only when it is not already in TMEM, [TEXTURES.md](TEXTURES.md#tmem-residency)), the four vertices are transformed once (the vertex cache), and two triangles are sent: `TRIFMT_ZBUF_TEX`, or `TRIFMT_ZBUF_SHADE_TEX` when fog is on, with Z read and write.

**Alpha cutout.** RGBA16 sprites keep one bit of alpha, and the material's alpha compare discards the transparent texels. Nothing is blended, so billboards write Z like opaque geometry and need no sorting.

**Cost.** Each billboard is a separate `mesh_draw()` call: a render-mode set, a texture bind (a load of 2 KB for RGBA16 or 512 bytes and a palette for CI4 when the texture is not resident: billboards drawn one after another with the same texture share one load), one lighting calculation, four vertex transforms and two triangles. There is no billboard counter: billboards show up in `mesh_draws`, `groups_drawn`, `tris_mesh` and `tex_uploads`, and in the profiler under `objects` and its `mesh_*` slots ([PROFILING.md](PROFILING.md)).

## In the demo

| Billboard | Mode | Texture slot | Size (w × h) | Position |
|---|---|---|---|---|
| marker | spherical | 6, `marker.sprite` (`TEX_BILLBOARD_MARKER`) | 50 × 50 | (0, 120, 350), floating above the pyramid |
| tree | cylindrical | 7, `tree.sprite` (`TEX_BILLBOARD_TREE`) | 120 × 160 | (350, −20, −150) |
| tree | cylindrical | 7 | 100 × 130 | (−350, −30, 200) |

All three use a white tint. Both textures are declared in the demo's `Scene.texture_paths`, so `scene_init()` and `scene_cleanup()` load and free them. The billboards carry neither `SCENE_OBJ_SELECTABLE` nor `SCENE_OBJ_CASTS_SHADOW`, so they can't be selected and cast no shadows ([SCENE_SYSTEM.md](SCENE_SYSTEM.md), "Object Flags").

## Limits

- The quad spans its texture's whole sprite, whatever its size (since Wave 5; until then 32×32 for every billboard, finding F37); there's no per-instance UV rectangle or atlas, so a frame of a sprite sheet cannot be shown yet (Phase 3 S7b).
- One-bit cutout only: no translucent billboards.
- Lit like a flat face turned toward the camera, so the brightness changes as the camera moves relative to the sun; point lights affect it too ([LIGHTING.md](LIGHTING.md)).
- No shadows and no animation: the sheet logic for animated sprites exists ([SPRITE_ANIM.md](SPRITE_ANIM.md)), drawing it is Phase 3 S7b, planned.
- Every billboard costs a mode set and a texture bind per frame; nothing is batched. A billboard is a scene object, so a scene holds at most `SCENE_MAX_OBJECTS` (32) of them with its other objects, and each texture takes one of the `TEX_MAX_SLOTS` (16) global slots ([CONFIG.md](CONFIG.md)).
- The shared quad is finalized to its exact size: 252 B (the draw header, one face group and one material, 112 B with padding; four vertices, 128 B; six indices, 12 B), plus its share of the geometry page that puts it at its fixed D-cache colour ([MESH_SYSTEM.md](MESH_SYSTEM.md#geometry-placement-s91-d26)).

## Source files

| File | Purpose |
|---|---|
| [src/render/billboard.h](../src/render/billboard.h) | `BillboardMode`, `BillboardData`, API |
| [src/render/billboard.c](../src/render/billboard.c) | shared quad mesh, orientation matrix, draw callback |
| [src/scenes/demo_scene.c](../src/scenes/demo_scene.c) | `spawn_billboard()`, the three demo billboards (their slots: `src/scenes/game_textures.h`) |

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

Limits: the quad shows its whole texture, of any size that fits TMEM (since Wave 5; before, 32×32 only), or a frame of an animated sheet ([Animated billboards](#animated-billboards), Phase 3 S7b); a billboard drawn as a scene object is one of the scene's `SCENE_MAX_OBJECTS` (32) (`billboard_draw_at()` draws any number without them), and its texture takes one of the global `TEX_MAX_SLOTS` (16) slots. Details under [Limits](#limits).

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
    const AnimSprite  *anim;    // Phase 3 S7b: NULL (default) = the static billboard above;
    const AnimTexture *sheet;   //   set, the player's frame of the sheet (texture_slot unused)
} BillboardData;

void billboard_init(void);      // builds the shared quad mesh (does nothing if already built)
void billboard_cleanup(void);   // frees it
void billboard_draw(SceneObject *obj, const Camera *cam, const LightConfig *light);  // SceneObject.on_draw
// The same without a scene object (Phase 3 S7b): any number, from on_draw
void billboard_draw_at(const BillboardData *data, const vec3_t *position, const Camera *cam,
                       const LightConfig *light);
```

**Defaults.** `BILLBOARD_DATA(...)` (Phase 3 S7b) starts from spherical, 50 × 50 world units, a white tint, no animation and no texture (`TEX_SLOT_NONE`: a billboard with neither a loaded slot nor an animation draws nothing), and takes the fields that differ: `static BillboardData tree = BILLBOARD_DATA(.texture_slot = 7, .mode = BILLBOARD_CYLINDRICAL, .width = 120.0f, .height = 160.0f);`. `BILLBOARD_DATA_DEFAULT_FIELDS` is the same for a plain braced initialiser. **`anim` and `sheet` are NULL only when the struct is built with an initialiser or has static storage**: one filled field by field on the stack carries the toolchain's fill pattern (`-ftrivial-auto-var-init=pattern`) in the fields it does not set, and is then drawn as an animation of a garbage pointer (the rule `Material` has, [RENDERING.md](RENDERING.md)).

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
3. **Per-instance state.** It copies the shared mesh's material, writes the instance's slot (`texture_slot`, or an animated billboard's sheet's) and `color` into the copy, sets it with `mesh_set_material()`, sets the quad's four texture coordinates to the texels to show when they differ from the billboard drawn before (the whole sprite, `texture_slot_size()`, Wave 5, finding F37; or the frame, Phase 3 S7b), then calls `mesh_draw()`. `mesh_draw()` reads the material from the mesh's draw header, not from `bb_mesh.materials[]`, so a direct write to the array would not be drawn ([MESH_SYSTEM.md](MESH_SYSTEM.md#mesh), the `draw` field and the draw header):

   ```c
   // Override shared mesh material for this instance (mesh_set_material:
   // mesh_draw reads the finalized copy)
   Material mat = bb_mesh.materials[0];
   mat.texture_slot = slot;
   mat.base_color[0] = data->color[0];
   mat.base_color[1] = data->color[1];
   mat.base_color[2] = data->color[2];
   mesh_set_material(&bb_mesh, 0, mat);

   // Texture coordinates: the frame's texels in its sheet, or the whole of a
   // static billboard's texture (an empty slot keeps the last ones:
   // texture_bind() asserts on it in debug builds)
   int w, h;
   if (data->anim) use_uv_rect(frame.s0, frame.t0, frame.s1, frame.t1);
   else if (texture_slot_size(slot, &w, &h)) use_uv_rect(0, 0, w, h);

   mesh_draw(&bb_mesh, &model, cam, light);
   ```

   Rewriting the finalized vertices between draws is safe: `mesh_draw()` reads them on the CPU while it records, and the RDP commands of earlier draws already hold their results ([MESH_SYSTEM.md](MESH_SYSTEM.md), `mesh_finalize()`). Billboards of one size (or showing one frame) cost nothing more; a change between two billboards costs the rewrite of four vertices' coordinates (cold code, a few dozen instructions).
4. **`mesh_draw()`.** The quad is frustum-culled with its bounding sphere, and it is a single planar face group, so it is lit once, with its normal pointing at the camera, and never back-face culled. The RDP mode is set (textured, alpha compare on), the texture is bound through the TMEM owner (loaded only when it is not already in TMEM, [TEXTURES.md](TEXTURES.md#tmem-residency)), the four vertices are transformed once (the vertex cache), and two triangles are sent: `TRIFMT_ZBUF_TEX`, or `TRIFMT_ZBUF_SHADE_TEX` when fog is on, with Z read and write.

**Alpha cutout.** RGBA16 sprites keep one bit of alpha, and the material's alpha compare discards the transparent texels. Nothing is blended, so billboards write Z like opaque geometry and need no sorting.

**Cost.** Each billboard is a separate `mesh_draw()` call: a render-mode set, a texture bind (a load of 2 KB for RGBA16 or 512 bytes and a palette for CI4 when the texture is not resident: billboards drawn one after another with the same texture share one load), one lighting calculation, four vertex transforms and two triangles. There is no billboard counter: billboards show up in `mesh_draws`, `groups_drawn`, `tris_mesh` and `tex_uploads`, and in the profiler under `objects` and its `mesh_*` slots ([PROFILING.md](PROFILING.md)).

## Animated billboards

Phase 3 S7b: a billboard that shows the current frame of a sprite sheet. Set `BillboardData.anim` to a player (`AnimSprite`) and `.sheet` to the `AnimTexture` that holds the sheet and its image ([SPRITE_ANIM.md](SPRITE_ANIM.md#drawing-a-sheet-phase-3-s7b)); `texture_slot` is then not used. Both NULL, the default of every initialiser, is the static billboard, drawn as before (the same texture coordinates, material and `mesh_draw()` call; only cold code changed).

```c
#include "../render/anim_texture.h"
#include "../render/billboard.h"

static AnimTexture   gem_tex;                       // static: the billboard and the player point at it
static AnimSprite    gem;
static BillboardData gem_bb;

static void my_init(Scene *scene) {
    billboard_init();
    anim_texture_load(&gem_tex, "rom:/anim/gem_spin.anim", 8, 15);   // the sheet and its sprite, a slot of 8..15
    anim_sprite_init(&gem, &gem_tex.sheet);
    anim_sprite_play_name(&gem, "spin");
    gem_bb = (BillboardData){
        .mode = BILLBOARD_SPHERICAL, .width = 40.0f, .height = 40.0f,   // the frame's aspect: square
        .color = {255, 255, 255}, .anim = &gem, .sheet = &gem_tex,
    };
    scene_add_object(scene, &SCENE_OBJECT(.position = {280.0f, -50.0f, -90.0f}, .data = &gem_bb,
                                          .on_draw = billboard_draw));
}

static void my_update(Scene *scene, float dt) {
    (void)scene;
    anim_sprite_update(&gem, dt);                       // the player moves in the update, never in draw code
}

static void my_cleanup(Scene *scene) {
    (void)scene;
    billboard_cleanup();
    anim_texture_free(&gem_tex);
}
```

- **Size.** The quad keeps the caller's `width` × `height` in world units, whatever the frame: give it the frame's aspect (`height = width * sheet.frame_h / sheet.frame_w`).
- **The frame.** Each draw reads `anim_sprite_rect()` and sets the quad's texture coordinates to the frame's texels in the sheet, inset by half a texel (`anim_rect_uv()`; four vertices rewritten when they differ from the billboard drawn before). A sheet whose image fits TMEM whole is bound whole and the coordinates pick the frame; a larger one selects the frame (`texture_select_part()`) and the TMEM owner loads that frame alone, keyed by its rectangle ([TEXTURES.md](TEXTURES.md#sheets-and-frames)).
- **Not loaded.** A sheet that is not loaded (or was freed) draws nothing; an empty sheet's frame is zero-size and draws nothing. Debug builds assert that the player plays the `AnimTexture`'s own sheet.
- **Many billboards.** `billboard_draw_at(&data, &position, scene_view_camera(), scene_view_light())` draws one without a scene object, from the scene's `on_draw`: a list of pickups or a crowd of any size (Bench = Sprites draws 64 this way). Each is one `mesh_draw()`.
- **Draw order.** Billboards are opaque (cut-out, Z written): the order changes the uploads, not the picture. Draw the billboards of one sheet one after another (scene objects draw in array order: add them together); for a sheet larger than TMEM, also by the frame they show, re-ordered every frame in the update (a counting sort over `anim_sprite_frame()`, as Bench = Sprites' variant 1). Then each frame shown is uploaded once per frame of the game; in an order that cycles through more frames than TMEM holds (four 32×32 CI4 frames), up to one upload per billboard.
- **Cost** (ares, Bench = Sprites, indicative): 154–187 µs per billboard of a sheet bound whole, as a static billboard (157–161 µs); 209–225 µs per billboard of a larger sheet drawn grouped by frame (8 uploads for 32 or 64 billboards), 312–326 µs when every billboard uploads its frame. Console numbers: [BENCHMARKS.md](BENCHMARKS.md) when measured.

## In the demo

| Billboard | Mode | Texture slot | Size (w × h) | Position |
|---|---|---|---|---|
| marker | spherical | 6, `marker.sprite` (`TEX_BILLBOARD_MARKER`) | 50 × 50 | (0, 120, 350), floating above the pyramid |
| tree | cylindrical | 7, `tree.sprite` (`TEX_BILLBOARD_TREE`) | 120 × 160 | (350, −20, −150) |
| tree | cylindrical | 7 | 100 × 130 | (−350, −30, 200) |
| crystal (animated) | spherical | the `gem_spin` sheet, a slot of 8–15 (`GAME_SHEET_SLOT_LO`/`_HI`) | 60 × 60 | (290, −30, −100), beside the first tree |
| glint (animated) | spherical | the `sparkle` sheet, a slot of 8–15 | 40 × 40 | the crystal's top right, shown while its once-clip plays |

All use a white tint. The marker's and the trees' textures are declared in the demo's `Scene.texture_paths`, so `scene_init()` and `scene_cleanup()` load and free them; the two sheets are loaded and freed by `src/scenes/demo_gem.c`. The crystal plays `spin`; each time its `turn` event fires (once per loop: a quarter turn of the crystal), the glint plays `twinkle` and is shown until that once-clip ends. Both sheets are larger than TMEM: each frame shown is uploaded, two per frame of the game. The billboards carry neither `SCENE_OBJ_SELECTABLE` nor `SCENE_OBJ_CASTS_SHADOW`, so they can't be selected and cast no shadows ([SCENE_SYSTEM.md](SCENE_SYSTEM.md), "Object Flags").

## Limits

- A static billboard's quad spans its texture's whole sprite, whatever its size (since Wave 5; until then 32×32 for every billboard, finding F37); an animated one's spans its frame (Phase 3 S7b). There is no other per-instance UV rectangle.
- One-bit cutout only: no translucent billboards.
- Lit like a flat face turned toward the camera, so the brightness changes as the camera moves relative to the sun; point lights affect it too ([LIGHTING.md](LIGHTING.md)).
- No shadows.
- Every billboard costs a mode set and a texture bind per frame; nothing is batched. A billboard drawn as a scene object counts against `SCENE_MAX_OBJECTS` (32) with the scene's other objects (`billboard_draw_at()` does not), and each texture or sheet takes one of the `TEX_MAX_SLOTS` (16) global slots ([CONFIG.md](CONFIG.md)).
- An animated billboard's texture coordinates are inset by half a texel inside its frame (`anim_rect_uv()`), so bilinear filtering takes no texel of the neighbouring frame, whether the sheet is bound whole or a frame at a time. Inside the frame the filter still blends a texel with transparent neighbours: give transparent palette entries a colour close to the sprite's edge ([SPRITE_ANIM.md](SPRITE_ANIM.md#limits-of-the-drawing)).
- The shared quad is finalized to its exact size: 252 B (the draw header, one face group and one material, 112 B with padding; four vertices, 128 B; six indices, 12 B), plus its share of the geometry page that puts it at its fixed D-cache colour ([MESH_SYSTEM.md](MESH_SYSTEM.md#geometry-placement-s91-d26)).

## Source files

| File | Purpose |
|---|---|
| [src/render/billboard.h](../src/render/billboard.h) | `BillboardMode`, `BillboardData`, API |
| [src/render/billboard.c](../src/render/billboard.c) | shared quad mesh, orientation matrix, the frame's texture coordinates, draw callback and `billboard_draw_at()` |
| [src/render/anim_texture.h](../src/render/anim_texture.h) | `AnimTexture`: an animated billboard's sheet and image ([SPRITE_ANIM.md](SPRITE_ANIM.md)) |
| [src/scenes/demo_scene.c](../src/scenes/demo_scene.c) | `spawn_billboard()`, the three static demo billboards (their slots: `src/scenes/game_textures.h`) |
| [src/scenes/demo_gem.c](../src/scenes/demo_gem.c) | the Legacy scene's two animated billboards and the event between them |
| [src/scenes/bench_sprites.c](../src/scenes/bench_sprites.c) | Bench = Sprites: up to 64 animated billboards with `billboard_draw_at()` |

# Materials on Tiny3D: Every Class, Its Look and Its Cost

A model drawn by Tiny3D ([MODELS.md](MODELS.md)) carries its materials from Blender: Fast64 sets each one's combiner, render mode, textures and colours, and the build turns them into Tiny3D's ([ASSET_PIPELINE.md](ASSET_PIPELINE.md)). This page is the catalogue of every material class a Fast64 material can express, and of the few that only code can: what each looks like, how to author it field by field, what the build's checker enforces, what it cannot be combined with, and what a screen of it costs the RDP. Nothing here is forbidden for being expensive: a class is refused only where it draws wrongly or crashes, and the reason is written down. The costs are measured, so that a game chooses its own trade-offs: 60 FPS with lean materials, or 30 FPS for richer ones.

**The telemetry for this page is a ROM:** `examples/materials` draws every class in a gallery, and its tour (`make GAME=examples/materials TOUR=1`) takes a picture of each and measures a screen of each on the frame's three clocks, unattended ([section 3](#3-the-example-and-its-tour)). A developer who changes a material, or wants the figures for a console of their own, runs it.

**Status (M1, 2026-12-06):** every class below is enabled, checked by `tools/model_check.py` and drawn by the example; verified in ares with the RDP validator over every class, fogged and unfogged, and **on the Analogue 3D 2026-12-06**: the tour ran to `MATERIALS,END` with every class pictured and measured, the validator without an error, the Reset Soak `delta=0` ([section 8](#8-costs); [BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · X1, M1 and H1"). The pictures on this page are the console's, enlarged three times, from the tour's run (`MATERIALS_SHOT` rows).

**Contents:** [1. The classes at a glance](#1-the-classes-at-a-glance) · [2. The API](#2-the-api) · [3. The example and its tour](#3-the-example-and-its-tour) · [4. The classes one by one](#4-the-classes-one-by-one) · [5. Fog and the blender's two cycles](#5-fog-and-the-blenders-two-cycles) · [6. Vertex alpha](#6-vertex-alpha) · [7. What cannot be combined](#7-what-cannot-be-combined) · [8. Costs](#8-costs) · [9. Troubleshooting](#9-troubleshooting)

---

## 1. The classes at a glance

| Class | State | How it is authored | RDP mode | In a fogged pass | Cost row | What limits it |
|---|---|---|---|---|---|---|
| [Opaque](#opaque-and-vertex-colour) | enabled | Fast64: Opaque, 1 Cycle, Texture 0 × Shade | 1-cycle | fogged | `MATERIAL,opaque` | TMEM: 4 KB a material (2 KB with a CI texture) |
| [Vertex colour](#opaque-and-vertex-colour) | enabled | Fast64: Opaque, 1 Cycle, Shade | 1-cycle | fogged | `MATERIAL,vcol` | — |
| [Cut-out](#cut-out) | enabled | Fast64: Cutout, Blend Color's alpha the threshold | 1-cycle, alpha compare | fogged | `MATERIAL,cutout` | a hard edge (no partial coverage without RDP anti-aliasing) |
| [Decal](#decal) | enabled | Fast64: Opaque Decal | 1-cycle, decal Z | fogged | `MATERIAL,decal` (with its surface) | only on a surface drawn before it in the frame |
| [Translucent](#translucent) | enabled | Fast64: Transparent | blended, Z read only | fogged (2-cycle blender) | `MATERIAL,translucent` | drawn after every opaque surface, farthest first |
| [Additive](#additive) | enabled, from code | Transparent in Fast64, then `model_set_material(.blend = MODEL_BLEND_ADD)` | blended (add), Z read only | fogged | `MATERIAL,additive` | the sum wraps past full brightness |
| [Detail texture](#two-textures) | enabled | Fast64: 2 Cycle, Texture 0 × Texture 1 | 2-cycle | fogged | `MATERIAL,detail` | TMEM; textures not CI (or one CI file twice) |
| [Blend by vertex alpha](#two-textures) | enabled | Fast64: 2 Cycle, lerp(Texture 0, Texture 1, Shade Alpha); the `Alpha` attribute | 2-cycle | **drawn without fog** | `MATERIAL,blend_alpha` | the fog (one per-vertex alpha for both) |
| [Blend by vertex colour](#two-textures) | enabled | Fast64: 2 Cycle, lerp(Texture 0, Texture 1, Shade) | 2-cycle | fogged | `MATERIAL,blend_color` | an **unlit pass** (the light would move the blend) |
| [Mip levels](#mip-levels) | enabled | the sprite's sidecar `--mipmap BOX` | 2-cycle (level interpolation) | fogged | `MATERIAL,mipmap` | one texture, a 1-cycle combiner |
| [Environment map](#environment-map) | enabled | Fast64: Texture Gen | as its combiner | fogged | `MATERIAL,envmap` | Texture 0 only; smooth normals |
| [Cel shading](#cel-shading) | enabled, from code | a ramp in Texture 0, then `model_set_material(.vertex_fx = MODEL_VFX_CEL_COLOR)` | as its combiner | fogged | `MATERIAL,cel` | Texture 0 is the ramp; no scroll |
| [Outline](#outline) | enabled, from code | `model_draw_outline()` | 1-cycle, flat | fogged | `MATERIAL,outline` against `outline_off` | smooth normals; the part's vertices once more |
| [Scrolling texture](#scrolling-texture) | enabled, from code | `model_set_scroll()` ([MODELS.md](MODELS.md#9-scrolling-textures)) | as its combiner | fogged | `MATERIAL,scroll` | a repeating side, no other vertex effect |
| [Tint per draw](#tints) | enabled | Fast64: Set Env (or Prim) Color off; `rdpq_set_env_color()` before each draw | as its combiner | fogged | `MATERIAL,tint` | the colour is the frame's: set it before every draw |
| Fast64's Add render mode | refused | — | — | — | — | Tiny3D's importer draws it opaque: use Transparent and `MODEL_BLEND_ADD` |
| Texture 1 in 1 Cycle | refused | — | — | — | — | the RDP's TEXEL1 is then the next pixel's Texture 0: use 2 Cycle |
| Mip levels with a second texture or a 2-cycle combiner | refused | — | — | — | — | the levels take Texture 1's tiles; libdragon asserts on a 2-cycle combiner with them |
| Intersecting, Cloud, Terrain, No Op, Overlay, No ZBuf, Advanced render modes | refused | — | — | — | — | Tiny3D's importer reads only the surface presets ([ASSET_PIPELINE.md](ASSET_PIPELINE.md#7-the-checkers-rules)) |

Every enabled class combines with the pass's options ([MODELS.md](MODELS.md#5-the-pass-and-its-options): fog, lit or unlit, dithering, anti-aliasing) except where the table says otherwise; [section 7](#7-what-cannot-be-combined) lists every combination that cannot be made.

## 2. The API

What Fast64 can say comes with the model; what it cannot, a game sets per material after `model_load()` (`model/model.h`):

| Call | What it does |
|---|---|
| `bool model_set_material(Model *m, int material, const ModelMaterialOpts *opts)` | records the material's block again with a blend (`MODEL_BLEND_KEEP`, `_OPAQUE`, `_ALPHA`, `_ADD`), a vertex effect (`MODEL_VFX_KEEP`, `_NONE`, `_SPHERICAL`, `_CEL_COLOR`, `_CEL_ALPHA`) and its primitive and environment colours (`MODEL_COLOR_KEEP`, `_SET` with `.prim` / `.env`, `_DRAW`: left to the draw); `opts` `NULL` keeps every field and records the block again all the same. The parts follow their material between `model_draw()` and `model_draw_translucent()`, in their place in the model's order. **Load-time code, not per frame:** each call records a block (heap; libdragon's `rspq_block_begin()` asserts when the heap is out) and queues the old one's free for after the frames that may run it (one of `ENGINE_AFTER_RDP_PER_FRAME`). Set a model's materials **before** building a scenery or an instance table from it ([below](#materials-and-the-tables-built-from-a-model)). False (nothing changes; debug builds log why, once per reason) while a frame records, for an index out of range, a value outside its enum, a vertex effect on a scrolled material or a texture effect on a material without a texture |
| `MODEL_MATERIAL_OPTS(...)` | the options with every field "keep the file's", then the fields named (`MODEL_MATERIAL_OPTS_DEFAULT_FIELDS` for a static table) |
| `void model_draw_outline(const Model *m, int part, const T3DMat4FP *matrix, color_t color, int size)` | draws a part (`MODEL_ALL_PARTS`: every opaque part) again as an outline: its vertices pushed outwards along their normals, back faces only, one flat colour. In a pass. A size below 1 or a part out of range draws nothing, a size above 64 draws at 64 (debug builds log each once) |
| `bool model_set_scroll(Model *m, int material, float s, float t)` | scrolls Texture 0 on the engine's effect clock ([MODELS.md](MODELS.md#9-scrolling-textures)) |
| `rdpq_set_env_color(c)` / `rdpq_set_prim_color(c)` | libdragon's: the colour a material that does not set its own reads, in the pass before the draw |

The example sets what Fast64 cannot say once, after loading each of its models:

```c examples/materials/gallery.c
static void set_classes(Model *m) {
    model_set_material(m, model_material_find(m, "m_additive"), &MODEL_MATERIAL_OPTS(.blend = MODEL_BLEND_ADD));
    model_set_material(m, model_material_find(m, "m_cel"), &MODEL_MATERIAL_OPTS(.vertex_fx = MODEL_VFX_CEL_COLOR));
    model_set_scroll(m, model_material_find(m, "m_scroll"), SCROLL_S, SCROLL_T);
}
```

and draws one cube three times, each copy in the colour its draw sets (the material's Set Env Color is off):

```c examples/materials/gallery.c
static void draw_tints(void) {
    T3DMat4FP *m = tint_part >= 0 ? model_frame_matrices(TINT_COPIES) : NULL;
    for (int k = 0; m && k < TINT_COPIES; k++) {
        model_matrix_st(&m[k], &(vec3_t){1.0f, 1.0f, 1.0f}, &(vec3_t){(k - 1) * TINT_SPACING, 0.0f, 0.0f});
        rdpq_set_env_color(TINTS[k]);       // its material sets no environment colour
        model_draw_part(&gallery, tint_part, &m[k]);
    }
}
```

The frame: an unlit pass for the class that must not be lit, then one lit pass for the rest, translucent parts last:

```c examples/materials/gallery.c
    if (blend_color_part >= 0 && model_pass_begin_ex(cam, NULL, &opts)) {
        model_draw_part(&gallery, blend_color_part, gallery_matrix);
        model_pass_end();
    }
    if (model_pass_begin_ex(cam, scene_view_light(), &opts)) {
        model_draw_part_list(&gallery, opaque_list, opaque_count, gallery_matrix);
        draw_tints();
        if (outline_part >= 0) model_draw_outline(&gallery, outline_part, gallery_matrix, OUTLINE_COLOR, OUTLINE_SIZE);
        // Blended parts last, after every opaque surface: the glass and the glow
        model_draw_part_list(&gallery, translucent_list, translucent_count, gallery_matrix);
        model_pass_end();
    }
```

**What the module does by itself** at `model_load()`, for every model: a material whose picture depends on the shade alpha (its colour reads `SHADE_ALPHA`, or its alpha reads `SHADE` and the alpha is used: blended or alpha-compared) is drawn without fog in a fogged pass ([section 5](#5-fog-and-the-blenders-two-cycles)); a model's opaque decal parts are drawn after its other opaque parts ([Decal](#decal)); a material that needs mode changes of its own (a mipmapped texture, no texture in a model with mip levels, a translucent material's Z writes off, the fog off) has them evaluated once together with Tiny3D's, so that materials may follow each other in any order in one draw (a 2-cycle material before or after a mipmapped one would otherwise stop the RSP, TINY3D_FINDINGS R9), and in a model with mip levels a material without a texture turns them off; a material that needs none is recorded exactly as Tiny3D records it.

**Costs of the calls:** `model_set_material()` records one block (a few hundred bytes of heap, as the load did, the old block freed after the frames that may run it); none per frame. `model_draw_outline()` costs a draw's commands, the part's vertices transformed and its triangles set up once more on the RSP, and on the RDP the back faces over the part's whole silhouette (the Z test rejects them inside it, after their setup and depth reads) plus the rim's fill. In a draw, a material change is its block; a material that needs more (a scroll, the fog off and back on, an unshaded material in a fogged pass) goes through one cold function, the same for a part list and an instance table's batch. Code: see [section 8](#8-costs).

### Materials and the tables built from a model

A scenery and an instance table ([MODELS.md](MODELS.md#12-scenery-one-large-model-drawn-by-part)) note at their build which of a model's parts are opaque and which translucent: a scenery splits its lists so, an instance table notes per model which kinds of parts it has. So **set a model's materials before building tables from it**, and rebuild a table built earlier when `model_set_material()` moves a part between opaque and translucent (an additive glow from a translucent material does not: both are translucent). Debug builds log a table that is stale once (`built before model_set_material() changed which parts of its model are translucent: rebuild it`); it keeps drawing as built. A scene object whose model's parts become translucent needs `SCENE_OBJ_TRANSLUCENT` from the game, which the engine does not set ([MODELS.md](MODELS.md#8-translucent-parts)).

## 3. The example and its tour

```sh
libdragon make GAME=examples/materials          # -> materials-debug.z64: the gallery
libdragon make GAME=examples/materials TOUR=1   # -> materials-debug-tour.z64: pictures and measurements, unattended
```

The gallery: fifteen objects on a stone floor, one per class, built by `examples/materials/assets/blender/gallery.py` from the template's materials ([BLENDER_SETUP.md](BLENDER_SETUP.md#the-template)). **L / R** (or D-Left / D-Right) step from class to class, **A** shows them all, the **stick** orbits, **C-Up / C-Down** zoom, **B** turns the scene's fog on and off. The HUD names the class, says in one line how it is made, and shows the frame's three clocks (CPU, RSP span, RDP busy: debug builds; [RENDER_PATHS.md](RENDER_PATHS.md#3-budgeting-a-frame-on-three-clocks)).

The tour (`examples/materials/tour.c`), under three minutes (172 s on the console, 175 s in ares, boot included, to `MATERIALS,END`):

1. **the check of materials that follow each other in one draw**, with the RDP validator on: the layers model drawn as one part list (`pairs`: a 2-cycle material, then a mipmapped one, a 2-cycle one without a texture, the mipmapped one again; a material drawn without fog, then the fog's return before a textured and a mipmapped one) and as an instance table's batch (`batch`: every opaque layer, each material set once for three copies), each unfogged and fogged; a `MATERIALS_PAIRS,<name>,fog=<0|1>,layers=..,draws=..,tris=..` row and a picture each. A combination libdragon's RSP code refuses stops the tour here with its crash screen (TINY3D_FINDINGS R9);
2. a picture of the whole gallery and of each class (`remote_screenshot()`: an SC64 sends them to the PC; a `MATERIALS_SHOT,<name>,t=<s>` row each), then four in the fog (`fog_<name>`);
3. the RDP validator over the whole gallery in view (every class's triangles reach the RDP), unfogged and fogged, then over every measuring layer, unfogged and fogged (`MATERIALS_VALIDATOR` rows; the validator's findings are libdragon's lines in the log);
4. **the measurements**: for each class, four full-screen layers of it (the second model, `layers.glb`: a quad per class, stretched past the screen's edges at four depths and drawn far to near, so that each layer is filled), 30 frames of warm-up (in which an unfogged step's layers are pictured, `layer_<name>`: what a screen of the class looks like on the console) and 240 measured, then a row:

   ```
   MATERIAL_HDR,class,layers,fog,cpu_avg_ms,cpu_p99_ms,span_avg_ms,span_p99_ms,rdp_avg_ms,rdp_p99_ms,rdp_per_layer_ms,fps,late,tris,verts
   MATERIAL,opaque,4,0,...
   ```

   `none` is the empty frame (the clear and the frame's fixed part); `rdp_per_layer_ms` is the class's RDP time per screen: (its `rdp_avg_ms` − `none`'s) / 4. `decal` is four layers each drawn on its surface (`decal` − `opaque` is the decal's own fill), `outline_off` four screen-sized spheres and `outline` the same with their outlines. Five classes are measured again in the fog (`fog` = 1). A clock that is not measured prints −1: the RDP in ares, whose busy counter stays 0;
5. a Reset Soak (the `SOAK` row's `delta`: the heap after ten scene resets), then `MATERIALS,END`.

On the console: `tools\a3d_run.ps1 -Roms materials-debug-tour.z64`; the rows go into `build\usb-materials-debug-tour.log`, the pictures beside it.

## 4. The classes one by one

Each class: what it is for, how to author it (Fast64's fields; the template's `make_class_material()` builds every one), what the checker says, its limits and its cost. The checker's rules and messages: [ASSET_PIPELINE.md](ASSET_PIPELINE.md#7-the-checkers-rules).

### Opaque and vertex colour

The baseline: one texture times the lit vertex colour, or the lit vertex colour alone. Fast64: Cycle Type **1 Cycle**, Render Mode **Opaque** in both cycles, combiner `(TEXEL0 − 0) × SHADE + 0` (or `0 + SHADE`), alpha 1; Texture 0 a PNG at the top of the assets folder with its sidecar. The template's `t3d_opaque_textured` and `t3d_opaque_vcol`.

![Opaque and vertex colour](images/m1-opaque-a3d.png)

### Cut-out

Foliage, grilles, fences: texels whose alpha is below a threshold are not drawn, the rest is opaque and writes Z, so a cut-out needs no sorting. Fast64: Render Mode **Cutout** in both cycles, Set Blend Color with its alpha the threshold (0.5: 127; the export script sets 0.5 when none was chosen), the alpha from Texture 0 (`0 + TEXEL0`), Cull Back off for leaves seen from both sides. The edge is hard: RDP anti-aliasing (the pass's `.antialias`) softens it at its cost. The checker warns at a threshold of 255 (only fully opaque texels).

![Cut-out leaves](images/m1-cutout-a3d.png)

### Decal

A marking, a stain, a sign lying on a surface: drawn only where its depth equals what is already there, so it never fights the surface in Z. Fast64: Render Mode **Opaque Decal** (or Transparent Decal) in both cycles; the template's `make_class_material("decal", ...)`. **It needs its surface drawn first in the frame:** the module draws a model's opaque decal parts after its other opaque parts (Tiny3D's importer orders objects by name, TINY3D_FINDINGS I10), so a decal on a surface of the same model always works; on another model, draw that model first; on the CPU path's floor it cannot (the Tiny3D pass comes before the CPU path). A part list (`model_draw_part_list()`) draws in the list's order: list the decal after its surface. A scenery puts a model's opaque decals after its other opaque parts in its material order too; an instance table's batch draws a model's parts in the module's order, decals last. The order is the load's: a Transparent Decal made opaque later by `model_set_material()` keeps its place in the file's order (author it Opaque Decal if it is drawn opaque). In the example the marking is named `decal`, its slab `decal_base`: the importer puts the marking first, the module after.

![A decal on its slab](images/m1-decal-a3d.png)

### Translucent

Glass, water, ghosts: blended over what is behind (the combiner's alpha: Primitive Color's alpha, Texture 0's, or the vertex alpha), Z read without Z write. Fast64: Render Mode **Transparent** in both cycles; the template's `t3d_translucent`. Its parts are drawn by `model_draw_translucent()` or a scene object flagged `SCENE_OBJ_TRANSLUCENT`, after every opaque surface, farthest first ([MODELS.md](MODELS.md#8-translucent-parts)); the module turns Z writes off (Tiny3D's importer leaves them on, R3). In a fogged pass libdragon uses both of the blender's cycles, fog then blend ([section 5](#5-fog-and-the-blenders-two-cycles)). The checker warns at each (where to draw it, its fill cost).

![Glass in front of a post](images/m1-translucent-a3d.png)

### Additive

Glows, beams, sparks, magic: the colour times its alpha added to what is behind. Fast64 cannot say it (Tiny3D's importer draws Fast64's Add render mode as opaque, [I16](TINY3D_FINDINGS.md), and the checker refuses Add): author the material **Transparent**, then in the game after the load

```c
model_set_material(&m, model_material_find(&m, "glow"), &MODEL_MATERIAL_OPTS(.blend = MODEL_BLEND_ADD));
```

It is drawn as a translucent part (Z read, no Z write, after every opaque surface). **The RDP does not clamp the sum** (libdragon: `RDPQ_BLENDER_ADDITIVE`): a channel that passes full brightness wraps to dark. Keep colour × alpha + background under 1 per channel: dim glows over dark backgrounds, a texture whose alpha falls to 0 at its edge (the example's: an I8 radial gradient, its intensity its alpha, times an orange primitive colour). **In a fogged pass** the fog is mixed into the glow's colour first (the blender's first cycle) and the result times its alpha is added: a fogged glow adds the fog colour × fog amount × alpha to what is behind, so a far glow brightens towards the fog colour instead of fading out. That is the arithmetic; how it looks is to be judged on the console (the tour pictures no fogged glow yet).

| | |
|---|---|
| ![An additive glow over a dark wall](images/m1-additive-a3d.png) | ![Four additive glow layers stacked: rings of purple, green and cyan where the sum wraps](images/m1-additive-wrap-a3d.png) |
| **One glow** over a dark wall: the sum stays under full brightness | **Four glows stacked** (the tour's `additive` step): where the sum passes full brightness each channel wraps, the rings. The console draws them as ares does |

### Two textures

Fast64 materials with **Cycle Type 2 Cycle**: the RDP samples both textures in the first cycle and runs the combiner twice. Render Mode: cycle 1 **Pass**, cycle 2 the surface (Opaque, Transparent ...; the export script sets Pass). Sample both textures in cycle 1 and pass them on as Combined: in the second cycle the RDP reads Texture 1 for TEXEL0 and the next pixel's Texture 0 for TEXEL1 (Fast64's preview swaps them as the RDP does; the checker warns at TEXEL1 there). Texture 1 in a **1-cycle** material is refused: the RDP samples one texel per pixel there. The textures: both not CI (RGBA16 with I8, I4 with IA8 ...), or one CI file in both slots, within 4 KB of TMEM together ([section 7](#7-what-cannot-be-combined)). Texture 1's coordinates are Texture 0's, scaled by its Shift: **Shift −2** makes it four times as fine.

- **A detail texture** (`make_class_material("detail", ...)`): cycle 1 `(TEXEL0 − 0) × TEXEL1 + 0`, cycle 2 `(COMBINED − 0) × SHADE + 0`. The example: an RGBA16 brick texture times an I8 grain around 85 % brightness at Shift −2, so the multiply adds grain without darkening much. Add instead of multiply: `(TEXEL1 − 0) × ENVIRONMENT + TEXEL0` (the environment colour's strength).
- **Blend by vertex alpha** (`"blend_alpha"`): cycle 1 `(TEXEL1 − TEXEL0) × SHADE_ALPHA + TEXEL0`, cycle 2 `(COMBINED − 0) × SHADE + 0`: grass to dirt without a seam, lit, the blend painted in Fast64's `Alpha` attribute ([section 6](#6-vertex-alpha)). **In a fogged pass it is drawn without fog**: Tiny3D writes the fog amount into the same alpha ([section 5](#5-fog-and-the-blenders-two-cycles)).
- **Blend by vertex colour** (`"blend_color"`): cycle 1 `(TEXEL1 − TEXEL0) × SHADE + TEXEL0`, cycle 2 `(COMBINED − 0) × PRIMITIVE + 0`, the blend painted in `Col` in grey: it keeps the fog, but the shade colour is the blend, so **draw it in an unlit pass** (`model_pass_begin_ex()` with a `NULL` light; lit, the light moves the blend, and the checker warns `shade-blend`). Light baked into the textures or the primitive colour, not the vertices.

| | |
|---|---|
| ![Detail texture](images/m1-detail-a3d.png) | ![Grass to dirt by vertex alpha](images/m1-blend_alpha-a3d.png) |
| **Detail**: brick × a grain four times as fine | **Blend by vertex alpha**: grass, a winding dirt path (the patch beside it is the blend by vertex colour) |
| ![Grass to dirt by vertex colour, unlit](images/m1-blend_color-a3d.png) | |
| **Blend by vertex colour**: the same path from the vertex colour, in an unlit pass | |

Cost: a 2-cycle fill, 2.60 ms per screen against 1.86 in 1 cycle [console, [section 8](#8-costs)]; the checker warns at each 2-cycle material (`cost`) and a budget can refuse them (`cycle2_materials`).

### Mip levels

A texture that runs into the distance shimmers; its mip levels (smaller copies the RDP chooses and blends by the texel's size on screen) calm it. Author nothing in Fast64: the texture's sidecar adds **`--mipmap BOX`** (`gal_check.mksprite`: `--format RGBA16 --mipmap BOX`), libdragon's sprite upload loads the levels into the following tiles and turns the interpolation on, and the RDP draws the material in 2-cycle mode. One texture only (the levels take Texture 1's tiles), a 1-cycle combiner (libdragon asserts on a 2-cycle one), TMEM for all levels (a 32×32 RGBA16 with its levels: 2,720 bytes). The checker counts it as 2-cycle and warns (`cost`).

![Mip levels on the right, none on the left](images/m1-mipmap-a3d.png)

### Environment map

Chrome, water, polished stone: Texture 0 placed by the view-space normal (Tiny3D's spherical vertex effect), so it moves over the surface as the camera does. Fast64: **Texture Gen** on (Geometry Mode), Texture 0 an image of what is reflected (`make_class_material("envmap", ...)`: mirrored on both axes), any combiner (the example's: × the lit vertex colour). Smooth normals (Blender's Shade Smooth): the effect reads them. The checker refuses Texture Gen without Texture 0 in the combiner. It cannot scroll (both are vertex effects). Cost: as its combiner's fill; the RSP's per-vertex work grows by the effect (hidden behind the RDP in a fill-bound frame).

![An environment-mapped sphere](images/m1-envmap-a3d.png)

### Cel shading

Toon light in bands: Tiny3D's microcode writes the lit colour's brightest channel into Texture 0's S coordinate, so a ramp texture chooses the band's colour. It writes the channel (0..255) times 128 in 1/32 texels, 0..1,020 texels: **Shift S 7** brings that onto an 8-texel ramp (Tiny3D's own example does the same; without the shift every lit vertex lands past the ramp's end and the whole object shows its brightest band, as the first ares run of the gallery did). Fast64 has no field for the effect: author Texture 0 as an **8×1 ramp** (`gal_ramp.png`: three bands) with Shift S 7, Clamp S and Point filtering for hard bands (`make_class_material("cel", ...)` sets all three), a combiner that does not light again (the example's `(TEXEL0 − 0) × PRIMITIVE + 0`: the ramp times a base colour), then in the game

```c
model_set_material(&m, model_material_find(&m, "cel"), &MODEL_MATERIAL_OPTS(.vertex_fx = MODEL_VFX_CEL_COLOR));
```

`MODEL_VFX_CEL_ALPHA` reads the lit alpha instead; the module's light bridge gives the lights full alpha, so with it the vertex alpha chooses the band (a ramp by painted alpha, not by light). The light that chooses the band is the pass's (ambient, sun, point lights): a lit pass. A cel material cannot scroll.

![Cel shading in three bands](images/m1-cel-a3d.png)

### Outline

The ink line of a toon look: the part drawn again, its vertices pushed outwards on the screen along their normals, back faces only, in one flat colour, so a rim shows around it:

```c examples/materials/gallery.c
        if (outline_part >= 0) model_draw_outline(&gallery, outline_part, gallery_matrix, OUTLINE_COLOR, OUTLINE_SIZE);
```

`size` is Tiny3D's (1..64), a width on the screen whatever the distance: the example's 16 gives a rim of about 2 to 3 pixels at 320 × 240 [ares]. Normals split at hard edges open gaps in the rim: smooth an outlined mesh's normals. It costs the part's vertices and triangles once more on the RSP and, on the RDP, its back faces over the part's whole silhouette (rejected by the Z test inside it, after their setup) plus the rim's fill (`MATERIAL,outline` against `outline_off`). It is Tiny3D's outline vertex effect drawn by the module itself, not a material effect (TINY3D_FINDINGS R8).

![An outlined sphere](images/m1-outline-a3d.png)

### Scrolling texture

Water, lava, conveyor belts: [MODELS.md](MODELS.md#9-scrolling-textures). One call after the load; nothing on the RDP.

### Tints

One model, many colours: a material whose combiner reads the Environment (or Primitive) Color with Fast64's **Set Env Color off** does not set the colour, so it draws with the one the frame holds. Set it in the pass before each draw:

```c
rdpq_set_env_color(RGBA32(0xE0, 0x50, 0x40, 0xFF));
model_draw(&statue, red_matrix);
```

The checker warns (`color`) at every such material, since a switch left off by mistake looks the same; `model_set_material(.env_source = MODEL_COLOR_DRAW)` makes a material that sets its colour leave it to the draw, `MODEL_COLOR_SET` with `.env` gives it another fixed one (team colours at load). The colour is not restored after a model ([MODELS.md](MODELS.md#4-drawing)): every tinted draw sets its own.

**What the colour is when the game sets none:** whatever the RDP's primitive or environment register got last in command order: a material drawn earlier in the same draw that sets its own colour, an outline (`model_draw_outline()` sets the primitive colour), a CPU-path draw or the HUD, or the frame before. **Within one draw a material drawn before the tinted part can replace the game's colour**: in `model_draw()` of a model whose other materials set the environment colour, the tint is whatever the last of them set. So draw a tinted part on its own (`model_draw_part()`), or give the model's other materials no colour of their own in that register. Cost: one RDP command per draw. A textured tint is `(TEXEL0 − 0) × SHADE + 0` then `(COMBINED − 0) × ENVIRONMENT + 0` in 2 Cycle (a 2-cycle fill), or `(TEXEL0 − 0) × ENVIRONMENT + 0` unlit in 1 Cycle.

![One cube in three tints](images/m1-tint-a3d.png)

## 5. Fog and the blender's two cycles

The pass fogs every material by the scene's fog ([MODELS.md](MODELS.md#6-the-fog-bridge)): Tiny3D writes each vertex's fog amount into its shade alpha, and the RDP's blender mixes in the fog colour by it. The blender has two cycles; libdragon puts the fog in the first and a material's blend (translucent, additive) in the second, and switches the RDP to 2-cycle mode when both are needed. What that means for each class, verified with the RDP validator in ares over every class, fogged and unfogged (the tour's `MATERIALS_VALIDATOR` steps):

| Class | Fogged pass |
|---|---|
| opaque, vertex colour, cut-out, decal, environment map, cel shading, scrolling, tint, outline | fogged as usual: 1-cycle with the fog blender |
| translucent, additive | fogged: fog in the blender's first cycle, the blend in its second (2-cycle mode) |
| detail texture, blend by vertex colour, mip levels | fogged: their combiner's two cycles and the blender's two are separate units. With no blend, libdragon puts the fog in the blender's **second** cycle, where the RDP reads the shade alpha one pixel late (a hardware bug the validator warns about: "in 2cycle mode, the second pass of the blender will use a SHADE_ALPHA value shifted by one pixel"): the fog's amount lags by a pixel along each line, which a fog that changes smoothly hides |
| **blend by vertex alpha**, and any material whose picture depends on the shade alpha: its colour reads `SHADE_ALPHA`, or its alpha reads `SHADE` and is used (a translucency or a cut-out by vertex alpha; in two cycles also the first cycle's alpha when the second reads it) | **drawn without fog**: the fog amount and the vertex alpha are the same per-vertex value; the module turns the fog off for that material and back on after it, and logs it once at load; the checker warns (`fog`). An opaque surface whose alpha reads the shade but nobody uses it (Fast64's `MODULATERGBA` without a compare) is fogged as usual |

The validator's findings over the tour (ares and the console, M1): no error; the warning above for every 2-cycle material in a fogged frame, and in the first frame after the validator starts one warning per glyph of the HUD's text ("textured primitive drawn but the color combiner does not use the TEX0/TEX1 slots", the combiner last sent before the validator began: the engine's text, not a material).

| | |
|---|---|
| ![The blend by vertex alpha in the fog: the floor fades, the grass-and-dirt patch keeps its colours](images/m1-fog-blend_alpha-a3d.png) | ![The blend by vertex colour in the fog: the patch fades with the floor](images/m1-fog-blend_color-a3d.png) |
| **By vertex alpha, fogged**: the patch is drawn without fog, the floor around it fades | **By vertex colour, fogged**: the patch fades with the floor (its own unlit pass) |

A fogged scene that needs a seamless ground blend takes the blend from the vertex colour in an unlit pass (the light then baked into the textures), or from a texture's alpha; a game that wants the vertex-alpha blend fogged would draw the ground twice, the second time as a fog layer over it: not built.

## 6. Vertex alpha

Fast64 keeps the vertex alpha in a second colour attribute, **`Alpha`**, in grey (white: opaque): its export writes `Alpha`'s brightness over `Col`'s alpha ("Apply alpha to Col", on by default), so alpha painted into `Col` itself is lost (the export script warns when `Col` has alpha and `Alpha` is white). Paint it in Vertex Paint mode on the `Alpha` attribute; a script writes it as `gallery.py`'s `_paint()` does. Tiny3D's importer reads it as the vertex alpha unchanged (the colours go through a gamma step, the alpha does not), and a material reads it as Shade Alpha. In a lit pass the module's lights keep it (their alpha is full); in a fogged pass the fog takes its place ([above](#5-fog-and-the-blenders-two-cycles)).

## 7. What cannot be combined

| Combination | Why | What to do |
|---|---|---|
| a CI texture with a texture that is not CI, two different CI textures | each upload sets the palette mode and palette 0 for itself: the second wins (R2) | both not CI, or one CI file in both slots (refused: `texture-pair`) |
| mip levels with a second texture | the levels take the tiles after Texture 0, and the second upload turns them off (R10) | one texture (refused: `texture-pair`) |
| mip levels with a 2-cycle combiner | the level interpolation needs the combiner's first cycle; libdragon's RSP code asserts | 1-cycle combiner (refused: `tmem`) |
| Texture 1 in 1 Cycle | one texel per pixel: TEXEL1 is the next pixel's Texture 0 | 2 Cycle (refused: `texture-cycle`) |
| blend by vertex alpha with fog | one per-vertex alpha | drawn without fog (the module), or blend by vertex colour |
| blend by vertex colour with a lit pass | the light is in the shade colour | an unlit pass |
| scroll with an environment map or cel shading | all three are Tiny3D's one vertex effect | `model_set_scroll()` and `model_set_material()` refuse each other's material |
| additive with a bright background | the RDP's sum wraps | dim glows, dark backgrounds |
| a decal on the CPU path's floor | the Tiny3D pass is drawn before it | a Tiny3D surface under it |
| two textures over 4 KB of TMEM (2 KB with a CI texture or RGBA32) | libdragon asserts when the material loads | smaller or 4-bit textures (refused: `tmem`) |
| a 2-cycle material next to a mipmapped one in one draw | none left: libdragon refuses level interpolation with a 2-cycle combiner, and Tiny3D sets the mip mode before the combiner (R9); the module evaluates each material's mode at once | nothing: any order works (the tour's `pairs` and `batch` checks) |
| opaque materials changed by `model_set_material()` after a scenery or an instance table was built | the table split the parts at its build | set materials first, or rebuild the table (debug builds log the stale table once) |

## 8. Costs

**Measured in ares** [ares, M1, the review round's run] (the tour's `MATERIAL` rows: four layers of each class, 240 frames, averages; the RDP costs nothing in the emulator, so its column is −1 there and only the CPU and the RSP span are figures, both indicative):

| Step | CPU, ms | RSP span, ms | |
|---|---|---|---|
| none (the empty frame) | 0.69 | 0.34 | |
| opaque, vcol, cutout, translucent, additive, envmap, cel, mipmap_off | 0.97–0.98 | 1.15–1.22 | four draws of two triangles: about 0.07 ms of CPU per `model_draw_part()` with its matrix [ares] |
| detail, blend_alpha, blend_color, mipmap, tint, scroll | 0.97–1.00 | 1.21–1.30 | the 2-cycle modes, the colour per draw, the scroll's cold material change |
| decal (each layer on its surface: eight draws) | 1.03 | 2.05 | |
| outline_off (four spheres of 360 triangles) | 0.98 | 3.54 | |
| outline (the same with their outlines) | 1.04 | 7.25 | the outline doubles the sphere's RSP time: its vertices and triangles once more |
| fogged: none, opaque, detail, blend_alpha, translucent, mipmap | 0.69–1.03 | 0.34–1.31 | as unfogged, ±0.03 |

In ares the RSP span is the RSP's own work, since the emulated RDP takes no time; on the console it is the RSP's time before the RDP's first command plus the RDP's busy time, the figure a frame is budgeted on ([RENDER_PATHS.md](RENDER_PATHS.md#3-budgeting-a-frame-on-three-clocks)).

**What a material costs to switch to.** A draw runs a material's block when the material changes (once per material for a part list ordered by material, once per copy for an instance table in table order). The RSP's cost of a block is mostly its overlay changes: Tiny3D's and rdpq's commands belong to two RSP overlays, and each change between them loads the other's code (TINY3D_FINDINGS, "Tiny3D's commands and rdpq's are two RSP overlays"). Every block holds rdpq's commands in one run between Tiny3D's: two changes per material change in a draw. Debug builds log each material's block at the first load of a file in a run (sixteen files), `MODEL_BLOCK,<file>,<material>,words=<n>,frozen=<0|1>`: its size in RSP words, and whether its mode changes are frozen into one evaluation (the materials that need changes of their own). The examples' blocks [ares, M1 fix round, the debug load log]:

| Material | before M1 | M1 review round | now | now: mode evaluations, overlay changes per material change |
|---|---|---|---|---|
| textured, plain (the lantern's and the valley's eight, the gallery's opaque, cut-out, decal ...) | 55 words | 64 | 55 | the commands of before M1: three evaluations (the upload's mip and palette modes, the material's; two more for a second texture), two changes |
| untextured, plain (the lantern's lamp, the valley's ridge) | 33 | 42 | 33 | as before M1: one, two |
| translucent (the pane's water, textured) | 60 | 69 | 63 | one (its Z writes off frozen in; before M1 four), two (before M1 four) |
| untextured in a model with mip levels (the gallery's vertex colour, tint, outline) | 33 | 45 | 39 | one (its mip levels off frozen in), two |
| mipmapped (`m_mipmap`) | 79 | 88 | 82 | one (frozen against the assert of R9), two |
| fogless (`m_blend_alpha`, two textures) | 67 | 82 | 76 | one (the fog off frozen in), two; Tiny3D's fog off after it |

The review round froze every material and wrapped Tiny3D's material in rdpq's commands on both sides: nine more words and four more overlay changes per material change, 25 to 30 µs of RSP time each on the console; the valley's RSP span in ares, the same views and triangles: before M1 10.52 / 11.94 / 3.91 ms (mouth, overlook, hillside), the review round 11.05 / 12.49 / 4.25, now 10.52 / 11.93 / 3.91. On the console, with the blocks as they are now, the valley's span equals the tree before M1 in every view (the overlook 11.98 ms in both) and so does the span of 64 instances drawn in table order (18.85 ms in both).

**Code** [link, M1 review: the CI's builds]. The per-part draws are placed with the module's per-object code (`src/model/model_hot.h`), so their size counts against that block's room: `draw_parts` (every `model_draw*()`) is 624 bytes and the batch draw of the instance tables 616, against T5a's 696 and 628 before M1, because a material change that needs more than its block (a scroll, the fog off and back on, an unshaded material in a fogged pass) goes through one cold function shared by both (`batch_material_extra`, 240 bytes), and the scroll's offset left the block with it (76 bytes). The block's room after M1: 1,456 bytes in the demo's Tiny3D twin (debug; 1,884 release), 2,060 in `examples/t3d` (2,488). The material blocks' recording (`record_material`) and the load's checks are cold. `model_set_material()` (about 0.75 KB) and `model_draw_outline()` (about 0.5 KB) link only into a game that calls them.

**Measured on the console** [Analogue 3D, 3Dos 1.7.0, Unleashed+, 2026-12-06; `docs/benchmarks/2026-12-06-p4-x1-m1-h1-materials-tour-debug-a3d.txt`]. The rows are `MATERIAL,<class>,...` of `materials-debug-tour.z64`: four full-screen layers of a class (eight triangles), 240 frames. The RDP column is `rdp_per_layer_ms`, what one screen of the class costs the RDP. These frames are a few triangles with much fill, so the RDP outlasts the RSP's span: the frame is budgeted on the RDP column here.

| Class | RDP per screen, ms | CPU, ms (four layers) | RSP span, ms (four layers) |
|---|---|---|---|
| none (the frame's fixed part: 0.19 ms of RDP) | – | 0.41 | 0.43 |
| opaque | 1.86 | 0.63 | 4.34 |
| vcol | 1.85 | 0.63 | 4.29 |
| cutout | 1.47 | 0.63 | 3.56 |
| decal (with the opaque layer under it: 3.73) | 1.87 | 0.66 | 11.80 |
| translucent | 2.44 | 0.62 | 5.48 |
| additive | 2.45 | 0.63 | 5.50 |
| detail | 2.61 | 0.63 | 5.87 |
| blend_alpha | 2.60 | 0.63 | 5.79 |
| blend_color | 2.61 | 0.61 | 5.87 |
| mipmap / mipmap_off | 2.60 / 1.87 | 0.63 | 5.82 / 4.36 |
| envmap | 1.87 | 0.63 | 4.36 |
| cel | 1.86 | 0.63 | 4.37 |
| scroll | 1.86 | 0.64 | 4.35 |
| tint | 1.86 | 0.64 | 4.35 |
| four screen-sized spheres of 360 triangles (`outline_off`) | 2.29 | 0.63 | 7.75 |
| the same with their outlines (`outline`; − `outline_off`: 2.69 per sphere) | 4.98 | 0.66 | 20.48 (48.6 FPS) |
| fogged: opaque / detail / blend_alpha / mipmap | 1.86 / 2.61 / 2.60 / 2.60 | 0.64–0.65 | 4.35 / 5.87 / 5.80 / 5.82 |
| fogged: translucent | 3.19 | 0.64 | 6.97 |

What the rows say:

- **Three prices.** A 1-cycle surface is 1.86 ms per screen whatever it does in the combiner or on the RSP (opaque, vertex colour, environment map, cel, scroll, tint, a decal); a blended one 2.44 (translucent, additive); a 2-cycle one 2.60 (detail, both blends, mip levels). A cut-out is the cheapest, 1.47: the pixels its alpha test drops are not written.
- **Fog is free on opaque surfaces** (1.86 with and without, 2.60 for the 2-cycle ones) and **costs a translucent surface 0.75 ms per screen** (3.19 against 2.44: the fogged blend takes both of the blender's cycles).
- **Mip levels cost what a second texture costs** (2.60 against 1.87 for the same surface without them): they draw in two cycles. They pay where a texture shimmers in the distance, not everywhere.
- **An outline draws its object a second time**: per screen-sized sphere of 360 triangles +2.69 ms of RDP time and +3.2 ms of RSP span, and four of them miss 60 FPS (48.6). Outline what is small on the screen.
- **The CPU does not see the class**: 0.61 to 0.66 ms for four draws of any of them, 0.055 ms per `model_draw_part()` with its matrix.

They agree with Bench = T3D's fill classes [console, T2]: 1-cycle shaded or textured 1.80 ms per screen, textured with fog 1.81, alpha cut-out 1.44, blended 2.39, 2-cycle 2.52 ([RENDER_PATHS.md](RENDER_PATHS.md#the-cost-table)).

### Choosing: what a screen of each class costs at 60 and at 30 FPS

A frame's budget beside the CPU is the RSP's time before the first release plus the RDP's busy time, at most 80 % of the frame: **13.3 ms at 60 FPS, 26.7 ms at 30 FPS** ([RENDER_PATHS.md](RENDER_PATHS.md#3-budgeting-a-frame-on-three-clocks)). How many screens of one class fill that budget alone, with nothing else drawn:

| Class | ms per screen | Screens in 13.3 ms (60 FPS) | Screens in 26.7 ms (30 FPS) |
|---|---|---|---|
| cut-out | 1.47 | 9.0 | 18.1 |
| 1-cycle opaque (and decal, environment map, cel, scroll, tint), fogged or not | 1.86 | 7.1 | 14.3 |
| translucent, additive | 2.44 | 5.4 | 10.9 |
| 2-cycle: detail, blends, mip levels, fogged or not | 2.60 | 5.1 | 10.2 |
| translucent in the fog | 3.19 | 4.1 | 8.3 |

A scene is never one class, so read the table as prices. The shrine valley's fullest view (the overlook) takes 11.11 ms of RDP time and 12.27 ms of RSP span at 60 FPS with every effect of its last art pass on (10.87 and 11.98 ms before it) ([BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · E2"): 13.3 − 12.27 = 1.0 ms left under the rule, less than half a screen of water or of a 2-cycle ground blend. At 30 FPS the same view has 26.7 − 12.27 = 14.4 ms left: five screens of 2-cycle ground and glass. That is the trade the 30 FPS lock buys: about twice the overdraw and the expensive classes on large surfaces. Turning one screen of opaque ground into a detail-textured or blended one costs 0.74 ms, into a mipmapped one the same; a screen of water over it 2.44 ms (3.19 in the fog).

## 9. Troubleshooting

| Symptom | Cause and fix |
|---|---|
| a blend by vertex alpha shows one texture only | the alpha was painted into `Col`: Fast64 exports the `Alpha` attribute's brightness ([section 6](#6-vertex-alpha)) |
| a blended ground is unfogged in a fogged scene | it reads the shade alpha: drawn without fog by design ([section 5](#5-fog-and-the-blenders-two-cycles)); blend by vertex colour in an unlit pass instead |
| a blend by vertex colour changes with the sun | it is drawn in a lit pass: give it an unlit one |
| a decal does not show | its surface is drawn after it: on the CPU path, in a later pass or model, or listed after it in a part list |
| an additive glow turns dark in its brightest part | the sum wrapped: lower its colour or alpha |
| a tinted object shows another object's colour | its draw did not set the colour: `rdpq_set_env_color()` before every tinted draw |
| `model_set_material` returns false | the log says why: a frame records (call it in `on_init`), the index, a scroll on the material |
| the build stops at `[texture-cycle]` | Texture 1 in a 1-cycle material: 2 Cycle |
| the build stops at `[render-mode]` with Add | author Transparent, then `MODEL_BLEND_ADD` in code |
| an outline has gaps | the mesh's normals are split at hard edges: Shade Smooth (or Auto Smooth off) for outlined meshes |
| a large flat surface near the camera loses part of itself | seen in ares with a two-triangle floor of 960 × 640 units (unconfirmed on the console, cause unknown: TINY3D_FINDINGS, "Unconfirmed"): tessellate large surfaces that come near the camera (the example's floor is 150 quads) |
| debug log: `built before model_set_material() changed which parts of its model are translucent` | a scenery or an instance table was built before a material change moved parts between opaque and translucent: set materials first, or rebuild the table ([section 2](#materials-and-the-tables-built-from-a-model)) |
| libdragon's crash screen: `RDPQ_ASSERT_MIPMAP_COMB2` | a mipmapped material and a 2-cycle one met in a mode change that was not evaluated together: drawn by code of your own around Tiny3D's materials? The module's draws evaluate each material at once (TINY3D_FINDINGS R9) |

## Source files

| File | Purpose |
|---|---|
| [src/model/model.h](../src/model/model.h) | `model_set_material()`, `ModelMaterialOpts`, `model_draw_outline()` |
| [src/model/model_file.c](../src/model/model_file.c) | the material blocks (`record_material`), the fog switch per material in the draw, the decal order, the calls |
| [src/model/model_calc.h](../src/model/model_calc.h) | `model_combiner_reads_shade_alpha()` (host-tested) |
| [src/model/model_batch.c](../src/model/model_batch.c), [model_select.c](../src/model/model_select.c) | the instance tables' batch draw (the same material changes as a part list); the scenery's order with opaque decals after the other opaque parts (host-tested) |
| [src/model/model_scenery.c](../src/model/model_scenery.c), [model_instances.c](../src/model/model_instances.c) | the stale-table log after `model_set_material()` (debug builds) |
| [tools/model_check.py](../tools/model_check.py) | the classes' rules and warnings, their self-tests |
| [assets/blender/model_template.py](../assets/blender/model_template.py) | `make_class_material()`: every class's Fast64 material |
| [examples/materials/](../examples/materials/) | the gallery (`gallery.c`), the tour (`tour.c`), the models' script (`assets/blender/gallery.py`) |

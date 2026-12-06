# Asset Pipeline: Tiny3D Models from Blender

A model for the Tiny3D render path ([RENDER_PATHS.md](RENDER_PATHS.md)) is made in Blender with [Fast64](https://github.com/Fast-64/fast64) materials, exported as a glTF binary file (`.glb`) into the game's assets, and turned by the build into a Tiny3D model file, `rom:/models/<name>.t3dm`. Blender never runs in the build: the committed `.glb` is the build's source, the `.blend` (or a script that makes it) the `.glb`'s. Every mistake that would crash, assert or misdraw on the console is caught at build time by `tools/model_check.py`, with a message that names the object, the material and the Blender setting to change.

This page is the pipeline end to end: what to do in Blender, the export, where files go, what the build does, every rule of the checker with its message and its fix, the budget file, the unit scale, the limits. Setting Blender and Fast64 up, the template and the export script's traps: [BLENDER_SETUP.md](BLENDER_SETUP.md). How this pipeline compares with the CPU path's (JSON → `.mesh`): [RENDER_PATHS.md](RENDER_PATHS.md#7-asset-pipelines).

**Status (Phase 4 T3):** the build rule, the checker with a budget per game, the export script and the template, and one model through the whole chain: the lantern of `examples/t3d`, and since T4 a second model, a water pane with a translucent, scrolling part, both loaded and drawn through the model API (`model_load()`, `model_draw()`, scene objects: [MODELS.md](MODELS.md)). Since then every Fast64 material class (M1, `examples/materials`), the gate with its collider parts (T5b, `examples/t3d`), the lighting example's baked courtyard (L1) and the demo's shrine valley (7,326 triangles in 71 parts) came through the same chain, each verified on the console. Tested with Blender 5.2.2 and Fast64 2.6.1, against Tiny3D's importer at the pinned `2f509c4`.

**Contents:** [1. The chain](#1-the-chain) · [2. Quick start](#2-quick-start) · [3. Units and axes](#3-units-and-axes) · [4. In Blender](#4-in-blender) · [5. Exporting](#5-exporting) · [6. What the build does](#6-what-the-build-does) · [7. The checker's rules](#7-the-checkers-rules) · [8. The budget file](#8-the-budget-file) · [9. Drawing a model](#9-drawing-a-model) · [10. Limits and what is not supported yet](#10-limits-and-what-is-not-supported-yet) · [11. Troubleshooting](#11-troubleshooting)

---

## 1. The chain

```
Blender + Fast64 (your machine)                     the build (the container; no Blender)
──────────────────────────────                      ─────────────────────────────────────
<name>.blend, or a script that builds it
   │ tools/blender_model_export.py
   ▼
<assets>/models/<name>.glb  ──── committed ────►  tools/model_check.py      (the rules)
<assets>/<texture>.png      ──── committed           │ gltf_to_t3d          (Tiny3D's importer)
<assets>/<texture>.mksprite ──── committed           │ tools/model_check.py --t3dm (its output, the budget)
                                                     ▼
                                                  rom:/models/<name>.t3dm     (Tiny3D builds only)
                                                  rom:/<texture>.sprite       (the ordinary sprite rule)
```

`<assets>` is the game's assets folder: `<game>/assets/` (`examples/t3d/assets/`), or `assets/` for the demo. A model's texture is an ordinary sprite of the game, converted by the same rule as every other texture, in the format its `.mksprite` sidecar names ([TEXTURES.md](TEXTURES.md#formats)); CI4 is the format the template uses.

## 2. Quick start

The example's lantern, from nothing to the ROM (Fast64 installed, and for these background runs `BLENDER_USER_SCRIPTS` pointing at it and `BLENDER_USER_CONFIG` at a folder of its own: [BLENDER_SETUP.md](BLENDER_SETUP.md#batch-runs)):

```sh
# 1. The .blend, from the script that builds it (or open your own .blend)
blender --background --factory-startup --python examples/t3d/assets/blender/lantern.py -- --save build/lantern.blend
# 2. The .glb: the export script fixes what Fast64 leaves unset, exports, checks
blender --background --factory-startup build/lantern.blend --python tools/blender_model_export.py \
    -- --out examples/t3d/assets/models/lantern.glb --object lantern
# 3. The ROM (any game with Tiny3D on; the example has GAME_T3D := 1)
libdragon make GAME=examples/t3d
```

The build prints what it made of the model, one row per model and one per material:

```
    [MODEL] build/games/t3d/t3d-fs/models/lantern.t3dm
MODEL,lantern,tris=72,verts=152,objects=2,parts=3,max_load=68,materials=2,textures=1,tmem_max=2560,bytes=3290,cycle2=0,cutout=0,translucent=0,decal=0,fog=0,degenerate=0,bounds=-32..32/0..123/-32..32
MODEL_MAT,lantern,lantern_lamp,class=opaque,cycle=1,tris=12,tex=-,tmem=0,filter=bilinear,cull=back,fog=0
MODEL_MAT,lantern,lantern_stone,class=opaque,cycle=1,tris=60,tex=lantern_stone:CI4:32x32,tmem=2560,filter=bilinear,cull=back,fog=0
MODELS,total,count=1,tris=72,verts=152,objects=2,parts=3,materials=2,textures=1,tmem_max=2560,bytes=3290,cycle2=0,cutout=0,translucent=0,decal=0,fog=0
```

| Field | Meaning |
|---|---|
| `tris`, `objects` | triangles; objects as Tiny3D counts them (one per mesh and material) |
| `verts` | vertices in the file after the importer: a vertex is shared only by triangles that agree on its position, normal, colour and texture coordinate, so flat faces have their own |
| `parts`, `max_load` | Tiny3D's vertex loads (each at most 70 vertices, [RENDER_PATHS.md](RENDER_PATHS.md#the-modules-api-srcmodelmodelh)) and the largest; the importer splits an object into as many as it needs |
| `textures`, `tmem_max` | distinct texture files; the most TMEM one material takes (bytes, a CI palette's half of TMEM counted) |
| `bytes` | the `.t3dm` file (its textures are the sprites, counted apart) |
| `cycle2`, `cutout`, `translucent`, `decal`, `fog` | materials of each class ([4](#materials)): what the RDP's fill rate pays for |
| `bounds` | the model's box in engine units (x, y, z; Y up) |

## 3. Units and axes

**One Blender unit is 64 engine world units** (`MODEL_SCALE`, the importer's `--base-scale`), and a model is drawn with a scale of 1: positions in the `.t3dm` are world units around the model's origin. With Blender's default metric scene, one metre is 64 units. Why 64:

- Tiny3D's vertices are 16-bit integers, so the scale is the model's precision and its reach together: 1/64 of a Blender unit (1.6 cm) per step, ±512 Blender units (±32,767 engine units) at most from the model's origin. A large environment inside that reach is one model of many parts, culled part by part (the demo's valley: 12,800 by 9,700 engine units; [LARGE_SCENES.md](LARGE_SCENES.md)); a larger one is several models. A finer scale halves the reach.
- It fits the engine's world: the floor is 1,000 units across (15.6 m), the example's pillar 120 units (1.9 m), the default camera 300 units (4.7 m) from its target.
- It is Tiny3D's own default, so Tiny3D's examples and tools agree with it.

A game that needs more reach sets `MODEL_SCALE := 32` (an integer) in its `game.mk`: every one of its models is rebuilt, and the same Blender model is half as large in the world. The checker uses the same value for its range and degenerate-triangle rules.

**Both paths in one scene.** The CPU path's meshes from Blender (JSON → `.mesh`, [BLENDER_MCP.md](BLENDER_MCP.md#runtime-meshes)) keep Blender's units and are sized by their scene object's `scale`, and the two exporters treat the object's transform differently: `tools/blender_mesh_export.py` writes the mesh in the object's own space (around its origin, without its location, rotation and scale), while the `.glb` bakes the whole transform in, around Blender's world origin. So the same Blender object has the same size and shape on both paths when its rotation and scale are applied in Blender (Object → Apply → Rotation & Scale) and its CPU-path object has a scale of `MODEL_SCALE` (64), or it is exported with `--scale 64` and drawn at scale 1; and it sits in the same place when the CPU-path object is positioned at the Blender object's location × 64 (in the engine's axes, below), or when both are modelled at the origin (or the model exported with `--origin object`).

**Axes.** Blender is Z up, the engine Y up; the glTF export turns (x, y, z) into (x, z, −y), as the CPU path's exporter does, so Blender's front view looks at the engine's +Z side. Front faces are counter-clockwise from outside (Blender: normals outward); Tiny3D culls back faces when the material says so (Fast64: Cull Back).

**The origin.** The importer bakes each object's transform into the model (its location, rotation and scale, its parents'): the model's origin is Blender's world origin. Model a prop around the origin, standing on it (the example's lantern stands on the ground at Z = 0), or export with `--origin object` to make the first object's origin the model's.

## 4. In Blender

The template, `assets/blender/model_template.py`, sets up a scene with everything below ([BLENDER_SETUP.md](BLENDER_SETUP.md#the-template)): start from it, or copy its materials.

### Objects

- Mesh objects with Fast64 materials on every face, a UV map named `UVMap`, modifiers as you like (the export applies them).
- Several objects make one model with several objects; Tiny3D draws them in one call. Each object and material is a Tiny3D object of its own (`objects` in the row).
- No armature, shape keys or animation: skinned and animated models come with Phase 5. The export refuses them.

### Materials

A material must be Fast64's (an F3D material: Material properties → Create F3D Material, or a template material). The engine supports these surfaces, the template's four materials among them; every other class a Fast64 material can express (two textures, blends by vertex alpha or colour, mip levels, environment maps, decals, and from code additive blending, cel shading, outlines and tints) has its own page, [MATERIALS.md](MATERIALS.md), with a picture, how to author it field by field and what a screen of it costs:

| Class | Fast64 render mode (both cycles) | Template material | What the RDP does |
|---|---|---|---|
| opaque | Opaque, Opaque (No AA), Background | `t3d_opaque_textured` (a CI4 texture × the lit vertex colour), `t3d_opaque_vcol` (the lit vertex colour) | writes colour and Z |
| cutout | Cutout | `t3d_cutout` (texels whose alpha is below the blend colour's alpha are not drawn) | alpha compare against Blend Color's alpha (the template's 0.5, 127) |
| translucent | Transparent, Transparent (No AA) | `t3d_translucent` (the primitive colour's alpha, 0.5) | blends with what is behind it, Z read without Z write (the module turns Z writes off: the importer leaves them on), drawn by `model_draw_translucent()` or a scene object flagged `SCENE_OBJ_TRANSLUCENT`, after every opaque surface ([MODELS.md](MODELS.md#8-translucent-parts)); sorted back to front within one scenery or one instance table (T5a), not against other translucent objects. The checker warns for each such material (where to draw it, its cost). Additive: Transparent here, then `model_set_material()` in the game ([MATERIALS.md](MATERIALS.md#additive)) |
| decal | Opaque Decal, Transparent Decal (and No AA) | `make_class_material("decal", ...)` | drawn only where it lies on a surface drawn before it: the module draws a model's opaque decal parts after its other opaque parts ([MATERIALS.md](MATERIALS.md#decal)) |

and these settings:

- **Cycle Type 1 Cycle** for one texture (the template's four materials), **2 Cycle** for what needs it: a second texture (the RDP samples Texture 1 only in 2-cycle mode: a 1-cycle material that reads TEXEL1 is refused), a blend of two textures by the vertex alpha or colour. In 2 Cycle the first cycle's render mode is Pass (or Fog Shade, Fog Primitive; the export script sets Pass when it is a surface) and the second the surface; the RDP fills a screen in about 2.52 ms against 1.80 in 1 Cycle [console, T2], and the checker warns at each 2-cycle material ([MATERIALS.md](MATERIALS.md#two-textures)). Fast64's homebrew presets (Shaded Texture, Shaded Solid, Unlit Texture ...) are 2-cycle with fog, the template's materials are not. Copy and Fill are refused (they are for rectangles; fill mode crashes the console with triangles).
- **Set Render Mode on, Advanced off**, a preset in both cycles that names the same surface: Tiny3D's importer reads the Z mode and alpha compare of both cycles even in 1-cycle mode. With Set Render Mode off it takes the surface from Fast64's draw layer (a warning).
- **Fog off** in the material (a warning when on): since T4 the module's pass fogs every material by the scene's fog ([MODELS.md](MODELS.md#6-the-fog-bridge)) and does not read Fast64's fog switch. With fog, Tiny3D writes the fog amount into the shade alpha: a material whose combiner reads Shade Alpha (a blend or a translucency by vertex alpha) is drawn **without fog** in a fogged pass (the module does it per material and logs it once; the checker warns), since the hardware has one per-vertex alpha for both ([MATERIALS.md](MATERIALS.md#5-fog-and-the-blenders-two-cycles)).
- **Texture filter** Bilinear (the template's) or Point; **Cull Back** on (the default).
- **Lighting** is the engine's: the module's pass lights every vertex with the scene's ambient and sun ([RENDER_PATHS.md](RENDER_PATHS.md#the-modules-api-srcmodelmodelh); `NULL` as the light: unlit), whatever Fast64's Lighting setting says. Fast64's Lighting off only changes its preview (the vertex colours instead of the normals).

### Textures

- **A PNG at the top of the game's assets folder** (`examples/t3d/assets/lantern_stone.png`), loaded into Blender from there, **its Blender image named as the file** (`lantern_stone.png`), the extension in lower case: Tiny3D's importer finds the texture by the image's name, searching the whole assets folder (subfolders too) for a file of that name ending in `.png`. The build converts only the top level's PNGs: it turns this one into `rom:/lantern_stone.sprite`, and the model names that sprite. A second file of the same name anywhere under the assets folder (say in `assets/blender/`) would make the importer's choice depend on the order it finds them: the checker refuses that, and the build rechecks the models when any PNG under the folder changes.
- **A sidecar** `<texture>.mksprite` with the format (`--format CI4`): the console loads the sprite in that format. Fast64's Format setting must be the same (the export script sets it); without a sidecar the sprite is the Makefile's default, RGBA16. A sidecar may add `--mipmap BOX` (mip levels, drawn in 2-cycle mode: [MATERIALS.md](MATERIALS.md#mip-levels)); `--detail` is refused (a detail texture is the material's Texture 1 instead).
- **TMEM**, as libdragon counts a material's upload (rows padded to 8 bytes, mip levels included): its textures together fit the 4 KB of TMEM, or its lower half, 2 KB, when one of them is CI (the palettes take the upper half) or RGBA32 (its second half lies there): a 32×32 CI4 texture is 512 bytes + the palettes' 2,048, 64×64 CI4 2 + 2 KB, 32×32 RGBA16 2 KB, 32×32 RGBA32 2 + 2 KB (alone), 64×64 RGBA16 does not fit.
- **Repeating** (Clamp off) or **mirroring** along a side needs that side to be a power of two (libdragon asserts at load otherwise); a 96-texel side must clamp.
- **Every tile field set**: Low, High, Mask and Shift of S and T. Fast64's Autoprop fills them in its panel, but Blender saves a property only once it is set, and the importer reads them without defaults: the export script writes them.
- **Texture coordinates** within ±1,024 texels of the image's origin (32 repeats of a 32-texel texture): the importer stores them as 16-bit numbers of 1/32 texel.
- **Two textures in one material** (Texture 0 and Texture 1 in the combiner, Cycle Type 2 Cycle, both sampled in the first cycle: in the second the RDP reads Texture 1 for TEXEL0 and the next pixel's Texture 0 for TEXEL1): two textures that are not CI (I4 with IA8, RGBA16 with I8 ...), or the same CI file in both slots. A CI texture with a texture that is not CI is refused: Tiny3D uploads Texture 0, then Texture 1, each upload sets the RDP's palette (TLUT) mode for its own format and the second wins, so one of the two is drawn through the wrong mode (CI indices read as intensities, or I texels looked up in the palette). Two different CI textures are refused too (both palettes go to palette 0). A mipmapped texture may not have a second texture or a 2-cycle material.
- **Texture 0 first:** the importer scales every texture coordinate by Texture 0's size, so a combiner that samples Texture 1 alone is refused: put the image in Texture 0.

### Vertex colours

Fast64's colour attribute **`Col`** (a face-corner colour, Fast64's convention) is the model's vertex colour, multiplied by the light. Paint it in Vertex Paint mode, or bake light into it. A material whose combiner uses Shade gets it; a mesh without `Col` gets white. The stone of the example's lantern is white (the texture as it is), its lamp a warm gradient.

The **vertex alpha** is Fast64's second attribute, **`Alpha`**, painted in grey (white is opaque): Fast64's export writes its brightness over `Col`'s own alpha, so alpha painted into `Col` is lost (the export script warns when `Col` has alpha and `Alpha` is white). A material reads it as Shade Alpha: a translucency or a blend of two textures by vertex alpha ([MATERIALS.md](MATERIALS.md#6-vertex-alpha)).

## 5. Exporting

`tools/blender_model_export.py` runs inside Blender ([BLENDER_SETUP.md](BLENDER_SETUP.md#the-export-script) has the details and the traps):

| How | |
|---|---|
| GUI | Scripting workspace → Text → Open `tools/blender_model_export.py` → Run Script: exports the selected objects of the current scene to `<assets>/models/<blend name>.glb`, for a `.blend` saved as `<assets>/blender/<name>.blend` (a `.blend` anywhere else has no default output: name it with `EXPORT_ARGS`) |
| MCP / Text editor with arguments | a first line `EXPORT_ARGS = {"out": r"<assets>/models/<name>.glb", "objects": ["lantern"]}` above the file's text |
| Batch | `blender --background --factory-startup <file>.blend --python tools/blender_model_export.py -- --out <assets>/models/<name>.glb [--object NAME ...] [--collection NAME]` |

| Argument | Default | Meaning |
|---|---|---|
| `--out` / `out` | `<assets>/models/<blend name>.glb` for a `.blend` in `<assets>/blender/`; else required | the `.glb` to write |
| `--object NAME` (repeatable) / `objects` | the selection | the objects to export; they must be in the current scene |
| `--collection NAME` / `collection` | — | every object of a collection |
| `--assets` / `assets` | the folder above `models/` | the game's assets folder (its PNGs, sidecars and budget) |
| `--origin world\|object` / `origin` | `world` | the model's origin: Blender's world origin, or the first object's origin (the objects are moved for the export, in their parent's space when they have one, and put back exactly) |
| `--scale` / `scale` | the game's `game.mk`, else 64 | the game's `MODEL_SCALE`, for the checks; without it the script reads `MODEL_SCALE` from the game's `game.mk` (the folder above the assets folder, or `--game`) and prints which value it used |
| `--game` / `game` | the folder above the assets folder | the game's folder, whose `game.mk` may set `MODEL_SCALE` |
| `--budget` / `budget` | `<assets>/models/budget.json` if it exists | the budget the checks apply |
| `--no-fix` / `fix=False` | fix | report, change nothing in the scene |
| `--no-check` / `check=False` | check | skip `tools/model_check.py` |

What it does, in order:

1. **Checks and fixes, in Blender's terms.** It stores every field the importer reads (tile fields, the combiner, the RDP settings it reads, the colours), writes Autoprop's tile values for the image's size, renames an image to its file's name, sets Fast64's texture Format to the sprite's, and gives a cut-out whose threshold nobody chose (Set Blend Color off; Fast64's cut-out presets leave Blend Color's alpha at 1.0, which the importer reads all the same) a threshold of 0.5. It refuses what it cannot fix: a material that is not Fast64's, a texture that is not a PNG at the top of the assets folder, wrapping along a side that is not a power of two, Copy or Fill, an unsupported render mode, armatures, shape keys, animations, a missing `UVMap`. A fix changes the open scene: save the `.blend` to keep it.
2. **Exports** with the settings the pipeline needs: glTF binary, the chosen objects only (Fast64's material library adds a plane otherwise), custom properties on (Fast64's materials travel as them), +Y up, modifiers applied, vertex colours from `Col`, no animation, skins, shape keys, cameras or lights. Fast64's own checks run in its export hooks; an error there is printed and fails the export instead of opening a popup (which crashes Blender in background mode). If the script cannot find Fast64's hook dispatcher to guard it (a Fast64 unlike 2.6.1), it says so in a warning before exporting.
3. **Strips** what the build does not read: the scene's, objects' and meshes' custom properties (Fast64's scene settings hold absolute paths of the machine that exported), the second scene Fast64's library adds, the embedded images (the PNGs are the source), and of each material's custom properties all but Fast64's material.
4. **Checks** the file with `tools/model_check.py` and the game's budget, prints the `MODEL` rows, and only then writes `--out`: a failed export leaves the old `.glb` as it was.

The `.glb` is deterministic: the example's lantern exported twice from its script is the same file byte for byte.

## 6. What the build does

`make` (any game, the demo included) converts every `<assets>/models/*.glb` when the build has Tiny3D on (`make T3D=1`, or `GAME_T3D_DEFAULT := 1` (the demo's default build) or `GAME_T3D := 1` in the game's `game.mk`), in this order per model:

1. `tools/model_check.py` on the `.glb`: the rules of [section 7](#7-the-checkers-rules). An error stops the build.
2. Tiny3D's importer, `gltf_to_t3d` (built once by `tools/t3d_build.sh importer` in the submodule's tree), with `--base-scale=$(MODEL_SCALE) --asset-path=<assets>`, run from the repository, so a texture `lantern_stone.png` becomes `rom:/lantern_stone.sprite`.
3. `tools/model_check.py --t3dm` on the importer's output: the texture paths it wrote are the sprites the build makes, no vertex load is over 70, the budget; the `MODEL` rows.
4. Once all of a game's models are built, the `total` budget over all of them (`MODELS,total`).

The `.t3dm` files are built into `build/games/<name>/t3d-fs/models/` (the demo's: `build/t3d-fs/models/`), not into the game's filesystem folder, and packed into the ROMs of Tiny3D builds only: a build without Tiny3D packs none, even after a Tiny3D build of the same game, and prints a note:

```
[MODEL] note: 1 model(s) in examples/x/assets/models/ not built: Tiny3D is off (T3D=1, or GAME_T3D_DEFAULT := 1 or GAME_T3D := 1 in the game.mk); docs/ASSET_PIPELINE.md
```

In a `T3D=0` build of a game whose default is on (the demo's `engine-debug-plain.z64`) it ends `Tiny3D is off (T3D=0); docs/ASSET_PIPELINE.md`. A note, not an error: a game may draw its models only in its builds with Tiny3D (its model code inside `#if ENGINE_T3D`) and build without Tiny3D too, as the demo does.

A model is rebuilt when its `.glb`, the importer, the checker, the budget file, any PNG under the game's assets folder (subfolders too: the importer searches them all) or any sidecar, or `MODEL_SCALE` changes; `make clean` removes the outputs; generated `.t3dm` files are never committed (`build/` is ignored).

| Setting | Where | Default | Meaning |
|---|---|---|---|
| `MODEL_SCALE` | a game's `game.mk` (`MODEL_SCALE := 32`) or the command line | `64` | engine units per Blender unit, the importer's `--base-scale` (an integer) |
| `<assets>/models/budget.json` | the game's assets | none: the defaults | the budget ([8](#8-the-budget-file)) |
| `MKSPRITE_FLAGS` | the Makefile | `--format RGBA16` | the format of a texture without a sidecar, which the checker compares with Fast64's |

## 7. The checker's rules

Each rule exists because breaking it asserts, crashes or misdraws on the console, or because Tiny3D's importer does something silently. A message has the form `model_check: <file>: error [<rule>]: object "<object>", material "<material>": <what and why>. <the fix in Blender>`; the table quotes the core of each. `tools/model_check.py --selftest` builds a file that breaks each rule and checks that it is refused (CI runs it).

| Rule | Refused | Message (core) | Fix in Blender |
|---|---|---|---|
| `glb` | not a glTF binary, or unreadable | `not a glTF binary (.glb): export with Format glTF Binary` | export with the script |
| `material-missing` | faces without a material | `faces without a material: Tiny3D's importer drops them silently` | give every face a Fast64 material |
| `material-name` | a material without a name | `a material without a name: Tiny3D's importer then writes a default material that draws with whatever the frame set before` | name it |
| `fast64-missing` | no Fast64 data (custom properties off, or a Principled BSDF material) | `no Fast64 data in the material: export with Include > Custom Properties on` / `the material's custom properties hold no f3d_mat: it is not a Fast64 material` | a Fast64 material; the export script turns custom properties on |
| `field-missing` | a field the importer reads without a default is not in the file (RDP settings, combiner, a colour whose switch is stored) | `Tiny3D's importer reads this field without a default, and the file does not have rdp_settings.g_mdsft_text_filt: Blender stores a property only once it has been set` | export with the script, which stores them; the importer would throw (`type must be number, but is null`) |
| `tile-fields` | a used texture lacks Low, High, Mask or Shift of S or T | `Texture 0 S lacks mask: Tiny3D's importer reads Low, High, Mask and Shift of each axis without defaults` | the script stores them; the importer would abort on an assertion |
| `combiner` | a combiner input Fast64 does not write | `combiner1.A is 12, not a colour-combiner input Fast64 writes` | set the combiner again in Fast64 |
| `cycle-type` | Copy or Fill | `Cycle Type is Fill: copy and fill modes are for rectangles, never triangles (fill mode crashes the console)` | 1 Cycle |
| `render-mode` | Advanced on; a preset the engine does not support (Intersecting, Add, No Op, Cloud, Terrain, Overlay, No ZBuf); cycle 2 naming another surface than cycle 1 in 1-cycle mode; a 2-cycle material whose cycle 1 is not Fog Shade, Fog Primitive or Pass | `in 1-cycle mode Render Mode cycle 2 ('Cutout') must name the same surface as cycle 1 ('Opaque'): Tiny3D's importer takes the Z mode and alpha compare of both cycles` / `Render Mode 'Add': Tiny3D's importer has no additive blender and draws Fast64's Add as opaque` | the presets of [4](#materials); additive: Transparent and `model_set_material()` ([MATERIALS.md](MATERIALS.md#additive)) |
| `texture-cycle` | a 1-cycle material whose combiner reads Texture 1 | `the combiner reads Texture 1 in a 1-cycle material: the RDP samples one texel per pixel in 1-cycle mode, and its TEXEL1 input is the next pixel's Texture 0` | 2 Cycle, both textures sampled in cycle 1 |
| `texture-missing` | the combiner uses a texture with no image; Texture 1 used without Texture 0 (the importer scales coordinates by Texture 0's size); Texture Gen on without Texture 0 in the combiner; an image name that is not a PNG under the assets folder; a name two PNGs share anywhere under it; a PNG that is not at the top of the assets folder (the importer would name `rom:/models/x.sprite`, which is not built); a `.PNG` (or other case) extension, which neither the importer nor the build sees; a texture reference; after the importer, a texture path that is not the built sprite | `Texture 0 Stone Texture is not a PNG in examples/t3d/assets: Tiny3D's importer finds a texture by its image's name, which must be the file's name ("stone.png")` | save the PNG at the top of the assets folder, name the image as the file |
| `texture-unused` | an image in a texture slot the combiner does not use | `Texture 1 has an image (i4.png) the combiner does not use: Tiny3D's importer loads it anyway` | remove the image |
| `texture-format` | Fast64's Format is not the sprite's; a sidecar without `--format` (or AUTO); `--detail` | `Texture 0 Format is RGBA16 in Fast64, but stone.png becomes a CI4 sprite (stone.mksprite)` | set Format (the script does) or change the sidecar |
| `texture-wrap` | wrap or mirror along a side that is not a power of two | `Texture 0 wide.png is 96x32 and wraps its width along S: libdragon wraps and mirrors a texture only along a side that is a power of two, and asserts at load otherwise` | Clamp S, or a power-of-two width |
| `texture-pair` | two textures in one material where one is CI and the other is not; two different CI textures; a mipmapped texture with a second texture | `a CI texture and one that is not (stone.png (CI4), i4.png (I4)): each texture's upload sets the RDP's palette (TLUT) mode for its own format and the second one's wins, so one of them is drawn through the wrong mode` | both non-CI, or one CI file in both slots |
| `tmem` | a material's upload over TMEM as libdragon counts it: 4,096 bytes, or 2,048 of the lower half once a CI or an RGBA32 texture is in it; mip levels in a 2-cycle material | `its textures need 2560 bytes of TMEM (rgba32s.png RGBA32 16x16 + rgba16.png RGBA16 32x32) in its lower half, more than the 2048 of the lower half (a RGBA32 texture uses the upper half for its second half): libdragon asserts when the material loads` | a smaller image or a 4-bit format |
| `uv-range` | a texture coordinate beyond ±1,024 texels; a textured material on a mesh without UVs | `a texture coordinate (40.00, 0.00) is 1280 texels from the image's origin: Tiny3D stores coordinates as 16-bit numbers of 1/32 texel, so beyond +-1024 texels they wrap` | move the UV island nearer 0..1 |
| `position-range` | a vertex beyond ±32,767 engine units after the scale | `a vertex at (600.00, 0.00, 0.00) Blender units (glTF axes) is (38400, 0, 0) after the scale of 64: outside the 16-bit range of Tiny3D's vertices (+-32767; +-512 Blender units at this scale), where it would wrap to the other side` | nearer the origin, split the model, or a lower `MODEL_SCALE` |
| `degenerate` | triangles with no area once positions are rounded to whole units (more than the budget's `degenerate_triangles`, 0 by default) | `1 triangle(s) have no area once positions are rounded to whole engine units (1/64 of a Blender unit at MODEL_SCALE 64): they cost the RSP and draw nothing` | Mesh → Clean Up → Merge by Distance, or allow them in the budget |
| `geometry` | not triangles, no index list, indices not a multiple of 3, no normals, no mesh at all; a node whose transform is a matrix (the importer reads translation, rotation and scale only); after the importer, a vertex load over 70 | `the primitive has no index list: Tiny3D's importer draws nothing of it` / `node "box" carries its transform as a matrix: Tiny3D's importer reads a node's translation, rotation and scale only` | export with Blender's glTF exporter |
| `skin`, `animation` | an armature or skinned vertices; animations; shape keys | `the file holds 1 skin(s) (an armature): skinned models and skeletal animation come with Phase 5` | export the meshes without them |
| `budget` | a limit of the budget file; a budget file with an unknown key | `model lantern: triangles 120 is over the budget's 100 (the game's budget file)` | simplify, or raise the budget |

Warnings (the build goes on): `translucent` for every translucent material (where to draw its parts: [MODELS.md](MODELS.md#8-translucent-parts), and its fill cost), `cutout` for a cut-out whose threshold is 255 (only fully opaque texels drawn), `fog` for fog on, and for a combiner that reads Shade Alpha (drawn without fog in a fogged pass), `cost` for a 2-cycle material or mip levels (the RDP's slower fill), `color` for a combiner that reads the Primitive or Environment Color with its Set switch off (the material leaves the colour to the draw: a tint, or a mistake), `shade-blend` for two textures blended by the shade colour (an unlit pass only), `texture-cycle` for a second cycle that reads TEXEL1 (the next pixel's Texture 0), `render-mode` for a surface taken from Fast64's draw layer. A fogged scene, a budget and the classes' costs: [MATERIALS.md](MATERIALS.md).

The `MODEL_MAT` row adds `uvgen=1` (Texture Gen: an environment map), `fogless=1` (drawn without fog in a fogged pass) and `from_draw=primitive+environment` (colours the draw sets) where they apply.

What the importer does with each mistake, checked against `gltf_to_t3d` at the pin (T3): a missing tile field aborts it on an assertion of its JSON library; a missing RDP setting throws (`type must be number, but is null`); a material without Fast64 data throws ("Material has no fast64 data!"); an image name it cannot find prints `Error loading texture` and writes the model anyway, with a path such as `rom:/models/Stone Texture`, which asserts in `sprite_load()` on the console; wrapping along a 96-texel side, two CI textures or a CI with a non-CI texture, TMEM overflow and the render-mode mismatches build silently and fail or misdraw on the console.

## 8. The budget file

`<assets>/models/budget.json` (optional) limits a game's models, so that a scene's planned budget is enforced by the build. The example's:

```json examples/t3d/assets/models/budget.json
  "model": {
    "triangles": 200,
    "materials": 4,
    "textures": 2,
    "tmem_bytes": 4096,
    "file_bytes": 16384,
    "cycle2_materials": 0,
    "translucent_materials": 0,
    "fog_materials": 0
  },
  "models": {
    "lantern": { "triangles": 100, "parts": 4 },
    "pane": { "triangles": 60, "parts": 4, "translucent_materials": 1 },
    "gate": { "triangles": 60, "parts": 4 }
  },
  "total": {
    "triangles": 400,
    "file_bytes": 32768
  }
```

- **`model`**: the limits of every model. **`models`**: one model's, by name (its file's name), over `model`'s. **`total`**: all of the game's models together (textures: distinct files; `tmem_bytes`: the largest).
- A key left out, or `null`, has the default; keys starting with `_` are comments; an unknown key stops the build (a typo would otherwise be no limit).
- The defaults are what breaks: `tmem_bytes` 4,096, `file_bytes` 16,777,215 (the format's 24-bit offsets), `degenerate_triangles` 0; everything else unlimited.

| Key | Counts |
|---|---|
| `triangles` | triangles |
| `vertices` | vertices in the `.t3dm` (after the importer) |
| `objects` | Tiny3D objects (a mesh per material) |
| `parts` | vertex loads (70 vertices at most each) |
| `materials`, `textures` | materials; distinct texture files |
| `tmem_bytes` | TMEM of the largest material |
| `file_bytes` | the `.t3dm`'s size |
| `cycle2_materials`, `cutout_materials`, `translucent_materials`, `decal_materials`, `fog_materials` | materials of each class (a mipmapped texture counts as 2-cycle) |
| `degenerate_triangles` | triangles with no area after rounding |

The budget's triangle counts are the file's, not what a frame draws: a scene budget in RDP time per material class is T2's cost table ([RENDER_PATHS.md](RENDER_PATHS.md#3-budgeting-a-frame-on-three-clocks)); this file is where its counts are enforced. v1's triangle budgets per object, until T2 replaces them: environment prop 20–50, architectural 30–80, large prop 100–200.

## 9. Drawing a model

The engine's model API does it ([MODELS.md](MODELS.md), the whole guide); `examples/t3d/example_model.c` is everything the example writes for its models. In `on_init`, after `model_start()`: load, which also loads the textures and records the draw into blocks, and leaves an empty model that draws nothing when the file is missing (logged):

```c examples/t3d/example_model.c
    model_load(&lantern, EXAMPLE_LANTERN_PATH);
    model_load(&pane, EXAMPLE_PANE_PATH);
```

In the Tiny3D pass, with a matrix: one of its own for a model that never moves (`model_matrix_alloc()`, written once), or this frame's slot from `model_frame_matrix()` when it moves. Afterwards the pass's RDP mode and draw flags are back (not the colours a material set: [MODELS.md](MODELS.md#4-drawing)), so a model may be drawn anywhere in the pass:

```c examples/t3d/example_model.c
    // In the pass; its RDP mode and draw flags are the pass's again after it, so
    // more Tiny3D drawing may follow (it sets the colours it reads: MODELS.md, 4)
    model_draw(&lantern, lantern_matrix);
```

Free it after the frames that still draw it (`model_free()` defers through `engine_call_after_rdp()`):

```c examples/t3d/example_model.c
    model_free(&lantern);
    model_free(&pane);
    model_matrix_free(lantern_matrix);
```

A game's files include `model/model.h` only: no Tiny3D header is needed to hold or draw a `Model`. A scene object draws a model with `MODEL_OBJECT(&model)` in its `SCENE_OBJECT(...)`; translucent parts, scrolling textures, parts and bounds: [MODELS.md](MODELS.md).

**Measured (ares, T3 by hand; T4 through the API):** the lantern (72 triangles, 3,290-byte file, one 32×32 CI4 texture) took 4,448 bytes of heap with its texture, its block and its matrix by hand (T3); the pane (38 triangles, 1,937-byte file) takes 4,752 bytes through the API with its textures already loaded by another model, 6,280 with both of its textures; ten loads and frees return 0 bytes; the example runs at 60 FPS with 0 late frames and no RDP validator error. On the console: to be measured.

## 10. Limits and what is not supported yet

- **No skinned meshes, armatures, shape keys or animations** (Phase 5): the export and the checker refuse them.
- **Fog comes from the pass** (T4): the scene's fog fogs every material of a fogged pass, unshaded ones included (their triangles are sent shaded then); Fast64's fog switch is not read ([MODELS.md](MODELS.md#6-the-fog-bridge)). A material whose picture depends on the shade alpha (the vertex alpha: its colour reads it, or it is blended or a cut-out by it) is drawn without fog there ([MATERIALS.md](MATERIALS.md#5-fog-and-the-blenders-two-cycles)).
- **Translucent materials** draw without Z writes through `model_draw_translucent()` (T4), after every opaque surface; a scenery or an instance table orders its own back to front (T5a); against other models or the CPU path's translucent objects the order is the game's. The checker warns for each (where to draw it, its cost); a budget of `translucent_materials: 0` refuses them. Additive blending is set in code ([MATERIALS.md](MATERIALS.md#additive)).
- **Shadows and colliders come from stand-ins** (T5b, [MODELS.md](MODELS.md#15-shadows-of-models)): a model casts a blob from its box or the projected shape of a proxy, a runtime `.mesh` exported at `--scale` = `MODEL_SCALE`; its parts' boxes become colliders (`model_colliders_add()`). `model_load()` hides nothing: a game hides parts that exist only as colliders itself, right after the load, with `model_hide_parts(&m, "<prefix>")` and a prefix of its choice (`col_` in the examples). A collider of a model's triangles is not built.
- **A model and the pass's state:** since T4 `model_draw()` restores the pass's RDP mode with its combiner, Tiny3D's draw flags and its vertex effect after the model, but not the prim, env and blend colours its materials set (libdragon's mode stack does not hold them; [MODELS.md](MODELS.md#4-drawing)); a model drawn with Tiny3D's own `t3d_model_draw()` still leaves all of its last material's state set.
- **Texture references** (Fast64's "Use Texture Reference", a texture chosen at run time) are refused: the engine has no callback for them yet.
- **Two textures in a material**: 2 Cycle; both non-CI, or one CI file in both slots (a CI with a non-CI texture, or two different CI textures, is refused); Texture 0 always (Texture 1 alone is refused); no mksprite detail sprites (`--detail`: a detail texture is Texture 1); a mipmapped texture only alone and in 1-cycle mode ([MATERIALS.md](MATERIALS.md#7-what-cannot-be-combined)).
- **Tiny3D's lighting** is diffuse per vertex (ambient and sun from the engine, [RENDER_PATHS.md](RENDER_PATHS.md#1-the-two-paths-in-one-table)), no specular highlight: bake light into `Col` for a look that does not depend on the scene's sun, and draw such a model in a pass with `NULL` as its light (unlit) so the colours are shown as baked.
- **The importer's order of objects** within one material class follows their names (an unstable sort): give objects that overlap in screen space distinct names if their order matters. The module draws a model's opaque decal parts after its other opaque parts whatever their names (TINY3D_FINDINGS I10).
- **Tested on the console:** the material classes of [MATERIALS.md](MATERIALS.md) (two textures, blends by vertex alpha and colour, mip levels, environment maps, cel shading, outlines, decals, cut-outs, additive and translucent materials, tints), each pictured and measured by the tour of `examples/materials` on 2026-12-06 ([BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · X1, M1 and H1"); a large model: the demo's valley, 7,326 triangles in 71 parts since its last art pass, runs on the console at 60 FPS in every view ([LARGE_SCENES.md](LARGE_SCENES.md)). Fast64's UV scroll is not read by the importer: scroll textures from code with `model_set_scroll()`.

## 11. Troubleshooting

| Symptom | Cause and fix |
|---|---|
| `[MODEL] note: ... not built: Tiny3D is off` | the build has Tiny3D off: `make T3D=1`, or `GAME_T3D_DEFAULT := 1` or `GAME_T3D := 1` in the game's `game.mk` (a `T3D=0` build is off on purpose) |
| the build stops at `[MODEL]` with `model_check: ... error [...]` | the rule's message names what to change; export again with the script (it fixes most) |
| `gltf_to_t3d failed on ...` | the importer stopped on something the checker does not know: its output is printed above; report it with the `.glb` |
| the model draws in the wrong place | its origin is Blender's world origin ([3](#3-units-and-axes)); `--origin object` exports around the first object's origin |
| the model is 64 times too large or too small | it is drawn with a scale: the file is already in world units, draw it at scale 1 (or the CPU-path twin at 64) |
| a texture shows another texture's colours | Tiny3D drawing outside a `model_pass_begin()` / `model_pass_end()` pair ([RENDER_PATHS.md](RENDER_PATHS.md#8-limits-costs-troubleshooting)); in a `.t3dm` the checker did not see (built by hand), two textures of a material whose formats the checker refuses together (`texture-pair`) |
| objects behind a translucent part disappear | it was drawn as opaque or before them: draw its parts with `model_draw_translucent()`, after every opaque surface, or flag its scene object `SCENE_OBJ_TRANSLUCENT` ([MODELS.md](MODELS.md#8-translucent-parts)) |
| the console stops at `sprite_load` or `asset_load` | a model file or sprite the ROM does not hold: a model drawn by a build without Tiny3D, or a texture path the checker did not see (report it) |
| vertex colours come out white | the colour attribute is not named `Col`, or the `.glb` was exported by hand with images off (Blender then skips the vertex colours): export with the script |

## Source files

| File | Purpose |
|---|---|
| [tools/model_check.py](../tools/model_check.py) | the rules, the `.t3dm` reader, the budget, the rows; `--selftest` |
| [tools/blender_model_export.py](../tools/blender_model_export.py) | Blender → `.glb`, with the fixes and the checks (runs inside Blender) |
| [assets/blender/model_template.py](../assets/blender/model_template.py) | the template scene and its four materials (runs inside Blender) |
| [examples/t3d/assets/blender/lantern.py](../examples/t3d/assets/blender/lantern.py) | the example's model, built from the template's materials |
| [examples/t3d/example_model.c](../examples/t3d/example_model.c) | loading and drawing the example's models through the model API |
| [examples/t3d/assets/blender/pane.py](../examples/t3d/assets/blender/pane.py) | the example's second model, a water pane with a translucent, scrolling part |
| [Makefile](../Makefile) | "Tiny3D models": the rule, the staging, `MODEL_SCALE` |
| `external/tiny3d/tools/gltf_importer/` | Tiny3D's importer (MIT; built by `tools/t3d_build.sh importer`) |

# Blender Setup for Tiny3D Models

What a developer needs on their machine to make models for the Tiny3D render path: Blender, the Fast64 add-on, the template, and the export script, with the traps met on the way. The pipeline itself (what the build does, the checker's rules, the budget): [ASSET_PIPELINE.md](ASSET_PIPELINE.md). Blender and Fast64 are needed to author a model, never to build one: CI and `make` build from the committed `.glb`.

**Contents:** [Tested versions](#tested-versions) · [Installing Fast64](#installing-fast64) · [The template](#the-template) · [A material by hand](#a-material-by-hand) · [The export script](#the-export-script) · [Baking light](#baking-light) · [Batch runs](#batch-runs) · [Traps](#traps)

## Tested versions

| | Version | Notes |
|---|---|---|
| Blender | **5.2.2 LTS** (Windows 11) | its bundled glTF exporter (Khronos glTF Blender I/O v5.2.40) |
| Fast64 | **2.6.1**, commit `4851cd3` of [Fast-64/fast64](https://github.com/Fast-64/fast64) (2026-12-03) | the commit the T0 spike used; Game: Homebrew |
| Tiny3D's importer | `gltf_to_t3d` at Tiny3D `2f509c4` (v1.0.0) | the submodule `external/tiny3d`; it reads Fast64's material from the glTF's custom properties |

Other versions may work; the export script checks what it can and the build's checker checks the file whatever made it, so a difference shows as a refused model rather than a broken ROM. The checker's tables of Fast64's enums (render-mode presets, texture formats) are Fast64 2.6.1's: a Fast64 that reorders them needs `tools/model_check.py` updated (its constants `PRESETS_1`, `PRESETS_2`, `FAST64_TEX_FORMATS`).

## Installing Fast64

Fast64 is a Blender add-on (GPL v3, its `LICENSE.txt`; [THIRD_PARTY.md](THIRD_PARTY.md#tools-that-are-not-linked)). Its README's way, for working in Blender's window:

1. Download the repository as a zip file (a release, or the commit above: `https://github.com/Fast-64/fast64/archive/4851cd3.zip`).
2. Blender → Edit → Preferences → Add-ons → Install (Blender 4.2 and later: the drop-down menu → Install from Disk), choose the zip, and enable **Fast64** in the list. The add-on is installed under the zip's folder name, `fast64-<commit>`; the engine's scripts find it by its add-on name, Fast64, whatever its folder is called (tested with `fast64-4851cd309ec5428a9210fddb5d9178fe4def12ec`: Fast64's own updater then prints a `FileNotFoundError` about its status file when Blender starts, which changes nothing).
   Fast64's README adds: if the add-on does not show up, turn on Preferences → Save & Load → Auto Run Python Scripts. That is a security setting of Blender's: with it on, Blender runs the Python scripts a `.blend` file carries (drivers, registered text blocks) as soon as the file is opened, including files from others. Whether to turn it on is your choice; the engine's scripts do not need it (they are run by hand, or with `--python`).
3. In a scene: the Fast64 tab of the sidebar (N) → Game: **Homebrew** (the template sets it).

Or a clone, which is what the batch runs below use (and keeps the add-on out of your Blender configuration): `git clone https://github.com/Fast-64/fast64 <folder>/scripts/addons/fast64`, `git -C <folder>/scripts/addons/fast64 checkout 4851cd3`, and start Blender with the environment variable `BLENDER_USER_SCRIPTS=<folder>/scripts`.

## The template

`assets/blender/model_template.py` builds, in the running Blender, a scene to start a model from. It is a script rather than a `.blend` because Fast64 links its node groups from its own installation: a saved `.blend` points at the folder Fast64 was installed in on the machine that saved it.

- **GUI:** Scripting workspace → Text → Open `assets/blender/model_template.py` → Run Script. It builds in a new scene, "T3D template", and switches the window to it: nothing of the open file is changed or removed. Then save the `.blend` (by convention `<assets>/blender/<name>.blend`: the build ignores that folder, the export script's default output is beside it in `<assets>/models/`, and Blender's `*.blend1` backups are git-ignored).
- **Batch:** `blender --background --factory-startup --python assets/blender/model_template.py -- [--assets <game>/assets] [--save <path>.blend]`, with `BLENDER_USER_SCRIPTS` (and `BLENDER_USER_CONFIG`) as in [Batch runs](#batch-runs); a background run builds in the current scene, factory startup's.
- The example's `examples/t3d/assets/blender/lantern.py` behaves the same way: in Blender's window it builds in a new scene, "lantern"; in a background run it empties the current scene first (factory startup's cube, camera and light).

What it makes, in a collection "T3D template":

| | |
|---|---|
| Scene | metric units at scale 1 (one Blender unit = one metre = 64 engine units, [ASSET_PIPELINE.md](ASSET_PIPELINE.md#3-units-and-axes)), Fast64's game mode Homebrew |
| `t3d_opaque_textured` on `sample_opaque_textured` | opaque, Texture 0 a 32×32 CI4 texture repeating on both axes, × the lit vertex colour |
| `t3d_opaque_vcol` on `sample_opaque_vcol` | opaque, the lit vertex colour (`Col`, a warm gradient on the sample) |
| `t3d_cutout` on `sample_cutout` | a CI4 texture with transparent texels, alpha-compared at the blend colour's alpha 0.5 |
| `t3d_translucent` on `sample_translucent` | blended by the primitive colour's alpha, 0.5. Drawn without Z writes by `model_draw_translucent()` after every opaque surface ([MODELS.md](MODELS.md#8-translucent-parts)), sorted back to front only within one scenery or instance table (T5a): the material carries a custom property `t3d_note` that says so, and the checker warns |
| `note` | a text object with the conventions |

Every material is 1-cycle, fog off, back faces culled, bilinear, with every field Tiny3D's importer reads set explicitly (the tile fields with Autoprop off). With `--assets`, the two sample textures (`t3d_template_stone.png`, `t3d_template_grille.png`, 16 colours) and their sidecars (`--format CI4`) are written into a game's assets folder when they are not there, so the samples export and build as they are; without it they are images in Blender's memory, to replace with your game's PNGs before exporting. The functions are a module: `examples/t3d/assets/blender/lantern.py` builds the example's lantern with `make_material()`. The other material classes ([MATERIALS.md](MATERIALS.md)) have a second function, `make_class_material(kind, name, obj, image, image2, fmt, fmt2, color)`, with the kinds `decal`, `translucent_textured`, `glow` (made additive by the game), `detail` (2 cycles: Texture 0 × Texture 1, four times as fine), `blend_alpha` and `blend_color` (2 cycles: two textures blended by the vertex alpha or colour), `envmap` (Texture Gen), `cel` (a ramp the game turns into cel shading) and `tint` (the environment colour left to the draw); `examples/materials/assets/blender/gallery.py` builds every class with them.

## A material by hand

Without the template, a Fast64 material for the engine (Material properties, Fast64's panels):

1. **Create F3D Material**, any preset; the homebrew presets (Shaded Texture, Shaded Solid, Unlit Texture, Vertex Colored Texture ...) are all 2-cycle with fog, so then:
2. Other Mode (upper): **Cycle Type 1 Cycle** for one texture, **2 Cycle** for two textures or a blend by vertex alpha or colour ([MATERIALS.md](MATERIALS.md#two-textures)); Texture Filter Bilinear (or Point).
3. Other Mode (lower): **Set Render Mode** on, Advanced off; in 1 Cycle **cycle 1 and cycle 2 the same surface**: Opaque / Opaque, Cutout / Cutout, Transparent / Transparent, or a Decal pair; in 2 Cycle cycle 1 **Pass** and cycle 2 the surface (the export script sets Pass).
4. Geometry Mode: **Fog off**, Cull Back on.
5. Combiner (cycle 1): Texture 0 × Shade for a textured surface, Shade for vertex colour; the alpha from Texture 0 (cut-out) or Primitive (translucent), else 1.
6. Texture 0: the image, loaded from `<assets>/<name>.png` and named as the file; **Format** as the sidecar says (CI4); Clamp on any side that is not a power of two. Autoprop may stay on: the export script writes its values.
7. For a cut-out: Blend Color on, its alpha the threshold (0.5). For translucency: Primitive Color on, its alpha the opacity.

The export script then stores every field and checks the rest ([ASSET_PIPELINE.md](ASSET_PIPELINE.md#4-in-blender) has each rule's reason).

## The export script

`tools/blender_model_export.py` ([ASSET_PIPELINE.md](ASSET_PIPELINE.md#5-exporting) lists its arguments and what it does):

- **GUI:** select the objects (in the current scene), then in the Text editor open the script and Run Script. A `.blend` saved as `<assets>/blender/<name>.blend` exports to `<assets>/models/<name>.glb` (`examples/t3d/assets/blender/lantern.blend` → `examples/t3d/assets/models/lantern.glb`); a `.blend` anywhere else has no default output and the script says so. Its report is printed to Blender's system console (Window → Toggle System Console on Windows); to choose the output, add a first line `EXPORT_ARGS = {"out": r"C:\path\to\game\assets\models\lantern.glb", "objects": ["lantern"]}` above the script's text.
- **Blender MCP** ([BLENDER_MCP.md](BLENDER_MCP.md)): `execute_blender_code` with the `EXPORT_ARGS` line followed by the file's text; `result` holds `out`, `fixed`, `warnings`, `errors` and `check` (the `MODEL` rows). Pasted text cannot find `tools/model_check.py` beside it, so the check is left to the build (a warning says so).
- **Batch:** below.

It fixes what Fast64 leaves unset and changes the open scene to do it: save the `.blend` afterwards to keep the fixes. A failed export (any error) writes nothing and leaves the previous `.glb` as it was.

## Baking light

`tools/blender_bake_light.py` (Phase 4 L1) writes light into the `Col` attribute before the export: an ambient, a sky and a ground term, suns, point lights with a range, shadows and ambient occlusion by rays against the scene, from a rig in JSON or the scene's own Blender lights; with `--probes` it also bakes the light probes that light what moves through the scenery. It runs the same three ways as the export script (Run Script with the selection, `BAKE_ARGS = {...}` pasted over MCP, or a batch run with `--factory-startup` and folders of its own) and needs no Fast64. The rig, the options, the example's whole chain and what a bake costs: [LIGHTING.md](LIGHTING.md#baking-light).

## Batch runs

```sh
blender --background --factory-startup <file>.blend --python tools/blender_model_export.py \
    -- --out <assets>/models/<name>.glb --object <name>
```

- `--factory-startup` starts Blender without your preferences, so only add-ons it finds through `BLENDER_USER_SCRIPTS` are there; the script enables Fast64 itself. Without `--factory-startup` a background Blender loads your preferences and enables your add-ons (an MCP server add-on that starts with Blender among them): always pass it. Setting `BLENDER_USER_CONFIG` to a folder of its own as well keeps a batch Blender away from your configuration entirely (this is how T3's batch runs were made: Fast64 cloned into `build/t3-blender/scripts/addons/fast64`, never installed into the user's Blender).
- The exit code is 0 on success, 1 when the export or its check failed, 2 on an exception (the traceback is printed).
- Reproducible: the example's lantern, built by its script and exported, is the committed file byte for byte.

## Traps

Each of these was met in T0 or T3 and is handled by the template, the export script or the checker:

| Trap | What happens | Handled by |
|---|---|---|
| Fast64 reports an error in a glTF hook with a popup | Blender in background mode crashes (no window to show it in) | the export script catches the hooks' errors, prints them and fails the export |
| Blender stores a property only once it has been set; Autoprop sets the tile fields only in Fast64's panel | a fresh material exported in background mode had no tile fields at all (T3's test); Tiny3D's importer aborts on the missing `mask` | the export script stores every field the importer reads; the checker refuses a file without them |
| Fast64's presets are 2-cycle with fog | half the fill rate, and a fog switch the engine does not read (the module's pass fogs every material by the scene's fog, [MODELS.md](MODELS.md#6-the-fog-bridge)) | the template's materials; the budget's `cycle2_materials`, `fog_materials`; the checker warns at fog on |
| In 1-cycle mode the importer still reads cycle 2's render-mode preset | a cut-out or decal bit from cycle 2 changes an opaque material | the checker requires both cycles to name the same surface |
| Fast64 has 18 cycle-2 presets, the importer's table 17 | "Opaque (No AA, No ZBuf)" in cycle 2 reads past the importer's table | refused |
| Texture format left at Fast64's default (RGBA16) | Fast64's TMEM check uses the wrong format and its popup crashes a background export (T0); the preview differs from the console | the export script sets the sprite's format; the checker compares them |
| A texture repeating along a side that is not a power of two | libdragon asserts at load (seen on the console in T0: a 96-texel texture set to repeat) | the checker; the export script reports it |
| The image's name is not its file's | Tiny3D's importer looks the texture up by name, prints `Error loading texture` and writes a path the ROM does not have | the export script renames the image; the checker refuses |
| Export everything, not the selection | Fast64's material library adds a plane to the scene | the export script exports the chosen objects only |
| Images off in Blender's glTF exporter | the exporter then skips the material's vertex-colour detection: Fast64's `Col` is lost (COLOR_0 becomes white or missing) | the export script exports with images and removes them from the file afterwards |
| Blender 5 exports Fast64's material as `f3d_mat.001` in some files | — | the importer and the checker both read it |
| Fast64's cut-out presets leave Blend Color's alpha at 1.0, with Set Blend Color off | the importer reads Blend Color whenever its switch is stored, on or off, so the cut-out threshold is 255: only fully opaque texels are drawn | the export script sets 0.5 when Set Blend Color is off; the checker warns at 255 |
| A CI texture and a non-CI texture in one material | each upload sets the RDP's palette mode for its own format, the second wins: one texture is drawn through the wrong mode | the checker refuses it (`texture-pair`) |
| Translucent materials | Tiny3D's importer leaves them writing Z ([TINY3D_FINDINGS.md](TINY3D_FINDINGS.md), R3), and nothing sorts them | the module records them with Z writes off and draws them with `model_draw_translucent()` (T4); a scenery or an instance table sorts its own back to front (T5a); the checker warns where to draw them; the template's translucent material is marked |
| Fast64 installed from GitHub's zip | its folder is `fast64-<commit>`, not `fast64` | the scripts find Fast64 by its add-on name |
| Vertex alpha painted into `Col` | Fast64's export writes its `Alpha` attribute's brightness over `Col`'s alpha (its "Apply alpha to Col" setting, on by default): alpha painted into `Col` is replaced by white, and a blend by vertex alpha shows one texture (met in M1) | the export script warns; paint the alpha into `Alpha` (grey) ([MATERIALS.md](MATERIALS.md#6-vertex-alpha)) |
| Render Mode Add | Tiny3D's importer has no additive blender: Fast64's Add draws opaque | the checker and the export script refuse it; additive is `model_set_material()` in the game ([MATERIALS.md](MATERIALS.md#additive)) |
| Texture 1 in 1 Cycle | the RDP samples one texel per pixel in 1-cycle mode: TEXEL1 is the next pixel's Texture 0, and Fast64's preview does not show it | the checker refuses it (`texture-cycle`) |
| TEXEL0 and TEXEL1 in combiner cycle 2 | the RDP reads Texture 1 for TEXEL0 there and the next pixel's Texture 0 for TEXEL1; Fast64's preview swaps them as the RDP does, but not the pixel | sample textures in cycle 1; the checker warns at TEXEL1 in cycle 2 |
| Custom properties exported for the scene | Fast64's scene settings hold absolute paths of the machine that exported (`f3d_lib_dir`) | the export script strips them |

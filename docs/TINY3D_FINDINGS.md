# Tiny3D Findings

What this project found in [Tiny3D](https://github.com/HailToDodongo/tiny3d) and its model importer while integrating them: behaviour that differs from what a user would expect, each with the place in Tiny3D's source and how the engine or its asset checker lives with it. The companion page for libdragon is [LIBDRAGON_FINDINGS.md](LIBDRAGON_FINDINGS.md).

- **Version.** Everything here was read at the pin, Tiny3D `main` commit `2f509c4` (2026-11-25, v1.0.0), the `external/tiny3d/` submodule, with libdragon at the engine's pin and Fast64 2.6.1 (`4851cd3`). File and line references are to those commits.
- **Nothing here has been reported upstream.** Each entry is written so that it can be: what happens, where, and what would fix it. The suggested fixes are untested; the engine patches nothing in Tiny3D.
- **Who found what.** The runtime entries come from the spike and the build integration (stages T0 and T1, [ROADMAP_v2.md](ROADMAP_v2.md) §8.2); the importer entries from the asset pipeline (T3), each confirmed in the source by that stage's reviewer.
- After moving the submodule to a newer Tiny3D, go through the [checklist](#after-a-tiny3d-upgrade).

## The runtime library (`src/t3d/`)

| # | Finding | Where | What you see | How the engine lives with it |
|---|---|---|---|---|
| R1 | `t3d_viewport_set_projection_matrix()` on a viewport whose camera matrix was never set divides 0 by 0 | `t3d.c:735-741` → `t3dmath.c:66-78` (`t3d_mat4_to_frustum` normalises planes of a zero matrix) | An FPU exception on the console and in ares | The module writes the projection matrix into the viewport directly and then sets the view matrix (`src/model/model.c`) |
| R2 | Two textures of one material are uploaded one after the other, and each upload sets the TLUT mode from its own sprite | `t3dmodel.c:402-405` with libdragon's `rdpq_sprite.c:25` | A material that mixes a palettised (CI) texture with a non-CI one draws one of them wrong: the second texture's mode wins | `tools/model_check.py` refuses the mix (rule `texture-pair`) |
| R3 | A translucent material still writes Z | the importer's mode mask has no Z-update bit (`materialParser.cpp:279`), and a frame's mode sets Z read and write | Translucent surfaces hide what is drawn after them | Since T4 the module records a translucent material's block with Z writes off and draws such parts with `model_draw_translucent()`, after everything opaque ([MODELS.md](MODELS.md#8-translucent-parts)); a scenery or an instance table sorts its own back to front (T5a). The checker warns at every translucent material (where to draw it), and a game's budget can refuse them (`translucent_materials: 0`) |
| R4 | `T3D_FLAG_NO_LIGHT` is declared and read nowhere | `t3d.h:65` (no other use in `src/`) | Setting the flag does not switch lighting off | "Unlit" in the module is no lights and a white ambient colour |
| R5 | The library is built without `NDEBUG` | `Makefile:28-29` (the `-DNDEBUG` line is commented out) | Tiny3D's asserts stay in a game's release build (577 bytes of strings in the demo, plus the checks) | Accepted and documented ([RENDER_PATHS.md](RENDER_PATHS.md)) |
| R6 | `t3d_model_load()` asserts on a file that is missing or of another version | `t3dmodel.c:190-192` | A missing model stops the game at load | `model_load()` (T4) checks the file, its header and its textures before calling it and leaves an empty model instead (logged). A file Tiny3D cannot allocate still asserts |
| R7 | Tiny3D declares a libdragon-internal function itself | `t3d.c:16` (`extern void __rdpq_autosync_use(uint32_t)`, marked a temporary hack) | Nothing today; a libdragon that renames it breaks the link | The engine depends on the same symbol ([LIBDRAGON_FINDINGS.md](LIBDRAGON_FINDINGS.md), finding 9): one item on both upgrade checklists |

By design, but worth knowing:

- **A matrix is read when the RSP runs the draw command, not when the command is recorded** (`t3d_matrix_set` records the slot's address; the microcode copies the 64 bytes at execution). With frames queued ahead, a matrix that changes per frame needs a slot per frame: the module's ring ([RENDER_PATHS.md](RENDER_PATHS.md), "Per-frame matrices").
- **`t3d_init()` registers an RSP overlay and recording a block is a queue operation**: libdragon refuses both while the engine records a frame. Tiny3D starts in a scene's init and is never shut down while frames are queued.
- **`t3d_frame_start()` sets the render mode but no colour combiner**, and turns RDP anti-aliasing and dithering on; the module sets its own whole mode at the start of a pass.
- **A model's textures load at its first draw and `t3d_model_free()` frees at once.** Recording a model's draw into a block at load loads the textures there; the free is deferred until the frames in flight have run.
- **Tiny3D's Makefile links its objects into one relocatable object** (`ld -r`) named `libt3d.a`, whose single `.data` section holds all three RSP programs. `tools/t3d_build.sh` repacks the objects as a real archive, so a game links only what it calls.
- **A vertex load takes 1 to 70 vertices** (`T3D_VERTEX_CACHE_SIZE`); larger geometry is split into several loads.
- **Lighting is per vertex and diffuse only**: an ambient colour and up to seven directional or point lights, no specular highlight.
- **A light's colour is 8 bits per channel**, so a light brighter than white cannot be given (the engine's sun runs to intensity 2); `t3d_light_set_exposure()` scales the lit colour before its clamp ([MODELS.md](MODELS.md#7-the-light-bridge)).
- **A point light's position and size are clamped** (`t3d.c:288-301`): the position, taken into view space, is stored in 16 bits at a quarter of a unit, so ±8,191 units from the camera per axis; the size is clamped to 4,096 units (`size / 0x2000` to 0.5). A light beyond either lights as if it stood at the clamp.
- **Clipping happens at the near plane with clamped depth**, where the engine's CPU path rejects triangles behind it: the paths can differ where geometry crosses the near plane.

## The model importer (`tools/gltf_importer/`)

Each of these is turned into a build-time rule of `tools/model_check.py` or handled by `tools/blender_model_export.py`, so a developer meets a message, not the defect ([ASSET_PIPELINE.md](ASSET_PIPELINE.md)).

| # | Finding | Where | What you see |
|---|---|---|---|
| I1 | The render-mode table for cycle 2 has 17 entries; Fast64 has 18 presets | `fast64Types.h:34-52`, `:77-95`, indexed without a bounds check at `materialParser.cpp:283-287` (Fast64: `f3d_enums.py:314-334`) | Fast64's last preset, "Opaque (No AA, No ZBuf)", reads past the end of the table |
| I2 | Cycle 2's mode bits are ORed into the material in 1-cycle mode too | `materialParser.cpp:289` | A preset left in cycle 2 changes a 1-cycle surface |
| I3 | A missing field stops the importer without naming the material | tile fields: `materialParser.cpp:30-39` (a JSON-library assertion); RDP settings and colours: `:230-277` (an uncaught type error); `combiner2` is read in 1-cycle mode as well (`:222-223`) | An abort with no hint. Blender stores only the properties that were set, so a material made by script, or never opened in Fast64's panel, lacks fields |
| I4 | A texture that is not found still gives a model | `materialParser.cpp:110-112` prints "Error loading texture" and goes on; `:354-372` then writes a path such as `rom:/models/<image name>` | The build succeeds and the console asserts at load |
| I5 | Textures are found by name: relative to the `.glb`, then by a recursive scan of the asset folder that takes the first match, case-sensitive on `.png` | `materialParser.cpp:74-108` | Two files with one name, or `.PNG`, pick the wrong file or none |
| I6 | Both texture slots are loaded whenever the combiner uses either; `tex_set` is never read | `materialParser.cpp:139-150`, `:332-337` | An image left in an unused slot costs texture memory and an upload |
| I7 | UVs are scaled by Texture 0's size, or by 32 when Texture 0 has no image | `parser.cpp:330-338` | A material that samples only Texture 1 gets the wrong scale |
| I8 | The cut-out threshold is read from the blend colour whenever the key `set_blend` exists, whatever its value | `materialParser.cpp:227`, `:240-243` | A file that stores every field gets Fast64's default alpha of 1.0 (threshold 255) where the importer's own default is 128 |
| I9 | Faces without a material are dropped silently | `parser.cpp:373-376` | Missing geometry with no message |
| I10 | Objects are ordered by name with an unstable sort, and the branch that orders decals cannot be reached | `parser.cpp:389-403` | Draw order of same-named objects can change between runs |
| I11 | A node's `matrix` is ignored; only translation, rotation and scale are read | `nodeParser.cpp:8-40` | A `.glb` from an exporter that writes matrices loses its transforms (Blender writes TRS) |
| I12 | Header totals are 16-bit and wrap | `writer.cpp:177-178`, `:283`, `:456-458`; `structs.h:183` | Wrong counts in the file header for very large models (the runtime does not read the totals) |
| I13 | `--base-scale` is parsed as an unsigned integer | `main.cpp:35`, `args.h:46-50` | `--base-scale=0.5` silently becomes 0 |
| I14 | The texture filter is masked with two bits but indexes a three-entry table | `materialParser.cpp:259-265` | Not reachable from Fast64, which cannot produce the fourth value |
| I15 | Vertex colours are raised to the power 0.4545 (a pure 2.2 gamma, not the sRGB curve Blender stores a byte colour attribute in), then truncated to 8 bits | `parser.cpp:252-255`, `converter/meshConverter.cpp:104-108` | A colour painted in Blender arrives lighter in the darks (a byte that Blender shows as 0.02 arrives as 13/255, 0.05 as 20/255, 0.1 as 31/255, against 5, 13 and 26) and one or two steps darker above 0.4 (0.8 as 202/255 against 204); through a byte attribute, 1/255 to 4/255 cannot be reached. `tools/blender_bake_light.py` (Phase 4 L1) stores (c + 0.5/255)^2.2, so a baked value arrives as it was baked ([LIGHTING.md](LIGHTING.md#colours-and-their-steps)); the valley's script stores `srgb_to_linear(c)` and has its darks lifted |

Around the importer, not in it:

- **Blender's glTF exporter drops Fast64's vertex colours when images are not exported**, and with its default setting writes a white placeholder as `COLOR_0` and the real colours as `COLOR_1`, which the importer ignores. The export script exports with images on and the colour attribute named, then strips the images.
- **Fast64 reports an error in one of its glTF hooks with a popup menu**, which crashes Blender in background mode (no window). The export script replaces the report.
- **Fast64's "Texture is too large" figure is in 8-byte words of texture memory, not bytes**, and its homebrew presets are all 2-cycle with fog on.
- **In background mode a new Fast64 material's tile fields are never stored** (they are computed in its panel), which leads straight to I3.

## After a Tiny3D upgrade

| Check | How |
|---|---|
| The library still builds and links unpatched at the engine's libdragon pin | `tools/t3d_build.sh all` in the container; CI |
| R1 | read `t3d_viewport_set_projection_matrix()`; if it guards a zero matrix, the module may use it |
| R2, R3 | read `set_texture` / `t3d_model_draw_material` and the importer's mode mask; if fixed, relax the checker's rules and update [ASSET_PIPELINE.md](ASSET_PIPELINE.md) |
| R4, R5, R6 | grep `T3D_FLAG_NO_LIGHT`, the Makefile's `NDEBUG` line, the asserts in `t3d_model_load()` |
| R7 | the link fails if libdragon renames `__rdpq_autosync_use` |
| The point light's clamps and the light colour's 8 bits | read `t3d_light_set_point()` and `t3d_light_set_ambient()`; update [MODELS.md](MODELS.md#7-the-light-bridge)'s limits |
| I1–I14 | `tools/model_check.py --selftest` models the importer's behaviour: read each rule's importer lines again, and re-export the example's model |
| The layout | `tools/layout_twin.py` in CI (a build with Tiny3D linked against its twin); the console twin of [BENCHMARKS.md](BENCHMARKS.md) "Phase 4 · T1" |
| The frame-queue rules | the example's self-check ROM (`make GAME=examples/t3d TOUR=1`) on the console: resets, the validator, late frames |

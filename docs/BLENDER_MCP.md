# Blender MCP

Claude Code can drive a running Blender through the Blender Lab MCP server: inspect the scene, run `bpy` code, take screenshots and render. In this project it is how assets get from Blender into the engine's CPU render path:

- **Meshes** become runtime mesh sources, `assets/meshes/<name>.json`, which `make` builds into ROM files the engine loads with `mesh_load()` ([Runtime meshes](#runtime-meshes), Phase 3 S4), or C builder code compiled into the engine. Both come from `tools/blender_mesh_export.py`.
- **Textures, billboard sprites, sprite sheets and the sky panorama** become PNGs in `assets/`, of any size that fits TMEM for a texture ([Making a texture](#making-a-texture-or-billboard-sprite)), RGBA16 by default or CI4 with a sidecar file per asset ([TEXTURES.md](TEXTURES.md#formats)).

Phase 4 adds a second pipeline beside this one, not in its place (stage T3): Blender with Fast64 → a committed `.glb` → `gltf_to_t3d` → a `.t3dm` model for the optional Tiny3D render path, documented in [BLENDER_SETUP.md](BLENDER_SETUP.md) and [ASSET_PIPELINE.md](ASSET_PIPELINE.md); the two side by side: [RENDER_PATHS.md](RENDER_PATHS.md#7-asset-pipelines). The JSON → `.mesh` pipeline of this page stays for the CPU path.

The MCP tools appear only in Claude Code sessions started after the server is registered, with Blender running.

## Quick start

1. **Blender 5.1 or later with Blender Lab's MCP add-on.** In Preferences → Get Extensions → Repositories, add the remote repository `https://lab.blender.org/`, then install and enable **MCP**. Preferences → System → Network → **Allow Online Access** must be on, or the add-on refuses to start. With Auto Start (the default) it listens on `localhost:9876` whenever Blender runs; its preferences say "Server is running".
2. **uv**, which provides `uvx`: `winget install --id=astral-sh.uv -e` (Windows) or `brew install uv` (macOS). It installs to `~/.local/bin`: open a new terminal afterwards.
3. **Register the server with Claude Code**, once per machine. The VS Code extension does not put `claude` on PATH, so on Windows this one-liner finds its bundled `claude.exe` (paste it as one line):

   ```powershell
   $c = (Get-ChildItem "$env:USERPROFILE\.vscode\extensions\anthropic.claude-code-*\resources\native-binary\claude.exe" | Sort-Object LastWriteTime | Select-Object -Last 1).FullName; & $c mcp add blender -e "BLENDER_PATH=C:\Program Files\Blender Foundation\Blender 5.2\blender.exe" -- uvx --from "git+https://projects.blender.org/lab/blender_mcp.git#subdirectory=mcp" blender-mcp; & $c mcp get blender
   ```

   macOS, or wherever `claude` is on PATH:

   ```sh
   claude mcp add blender -e BLENDER_PATH=/Applications/Blender.app/Contents/MacOS/Blender -- uvx --from "git+https://projects.blender.org/lab/blender_mcp.git#subdirectory=mcp" blender-mcp
   ```

4. **Check it:** `claude mcp get blender` shows `✔ Connected`. The first start builds the server (about a minute); if that times out, run it again. The tools appear in Claude Code sessions started afterwards (`/mcp` lists them).

Notes:

- The default scope is `local`: private to you, for this project only, stored in `~/.claude.json`; nothing is committed. `-s user` makes it available in every project. To change the registration, `mcp remove blender -s local` first.
- `BLENDER_PATH` is only for the `*_for_cli` tools, which start a background Blender; everything else talks to the running one.
- **Not `uvx blender-mcp`.** PyPI's `blender-mcp` is a different project (ahujasid's, now `mcp-for-blender`) with its own add-on. It uses the same port with another protocol: against Blender Lab's add-on its handshake stalls for ~40 s and Claude Code gives up after 30 s. Blender Lab's server has the same command name but is not on PyPI, hence `--from git+…`.

## Tools

| Tool | Use |
|---|---|
| `get_objects_summary` | Collections and their objects (type, parent, data, selection, visibility). Start here. |
| `get_object_detail_summary(name)` | One object: transforms, modifiers, constraints, materials, parent and children |
| `get_blendfile_summary_datablocks`, `_path_info`, `_missing_files`, `_of_linked_libraries`, `_usage_guess` | The file: data-block counts, path and save state, missing images, linked libraries |
| `get_screenshot_of_window_as_image`, `get_screenshot_of_area_as_image(area_ui_type)` | See what is on screen (PNG) |
| `get_screenshot_of_window_as_json` | Window layout, active object and selection as JSON |
| `jump_to_view3d_object_by_name`, `jump_to_view3d_object_data_by_name`, `jump_to_tab_by_name`, `jump_to_tab_by_space_type` | Point the viewport or the workspace at something |
| `render_viewport_to_path(output_path)`, `render_thumbnail_to_path(output_path)` | Render with the scene's settings, or a quick thumbnail. Only the file name of `output_path` is used: the image lands in Blender's temp folder (`<tempdir>/blender_mcp/`) and the result gives the real path. |
| `execute_blender_code(code)` | Any `bpy` code in the running Blender. Assign a JSON-serialisable dict to `result` to get data back. The server calls it a last resort: prefer the tools above. |
| `*_for_cli(blend_file, …)` | The same tools on a saved `.blend` in a background Blender, without the UI (needs `BLENDER_PATH`; 120 s limit) |
| `search_api_docs`, `search_manual_docs`, `get_python_api_docs(identifier)` | The bundled Blender Python API reference and manual: check operator names and arguments here instead of guessing |

The server's own rules, which apply here too: inspect the scene before assuming anything; do not modify or delete the user's objects without asking; set the mode, active object and selection explicitly before calling operators. `execute_blender_code` runs with the user's full permissions (files, network), so treat it like a shell command. Environment variables: `BLENDER_MCP_HOST` / `BLENDER_MCP_PORT` (default `localhost:9876`; must match the add-on's preferences), `BLENDER_PATH`.

## Engine conventions for assets

| | In Blender | In the engine |
|---|---|---|
| Up axis | +Z | +Y (right-handed). The exporter maps (x, y, z) → (x, z, −y): Blender's front view (looking along +Y) shows the engine's +Z side. |
| Front faces | Normals point outward (Mesh ▸ Normals ▸ Recalculate Outside) | Counter-clockwise seen from outside ([MESH_SYSTEM.md](MESH_SYSTEM.md)) |
| Size | Model around the origin at about unit size (±1) | The object's `scale` sizes it: the demo's cube is ±80 units, the floor 1000 × 1000 in 100-unit tiles |
| Shading | Flat or smooth faces | Flat faces: one lit colour per face. Smooth faces: lit per vertex (Gouraud, since Phase 3 S5) when their material says `"shading": "smooth"`, which the JSON output writes for a material with smooth faces, with Blender's corner normals. The C output uses face normals only, so its meshes are flat unless the builder code sets `Material.shading` itself ([RENDERING.md](RENDERING.md#smooth-shading-gouraud)) |
| Colour | Principled BSDF Base Color | `Material.base_color` (sRGB bytes), multiplied by the lighting |
| Texture | Image Texture into Base Color; UVs inside 0..1 | `MATERIAL_TEXTURED`: a sprite of any size that fits TMEM (at most 4 KB with rows padded to 8 bytes: 32×32 RGBA16 is 2 KB; RGBA16 by default, CI4 with a sidecar `assets/<name>.mksprite`), UVs in texels, V flipped. Sprites clamp, they do not tile. The C output scales the UVs by one `tex_size` (default 32) for U and V, so its textures must be square; the JSON output scales by each image's own width and height. |
| Per mesh | | 512 vertices, 341 triangles, 8 materials, 16 face groups, 32 vertices per face group (`MESH_GROUP_MAX_VERTS`, the vertex cache's size). Flat faces duplicate their vertices, so about 250 flat triangles fit in 512 vertices. A bigger group is split for you, at no cost beyond a few copied seam vertices ([below](#groups-over-32-vertices)) |
| Geometry block | | everything drawing reads, about 32 bytes per vertex + 6 per triangle + 48 per group: up to 2,560 bytes it fits the D-cache colour window and shares memory with other meshes; over ~3 KB it can draw slower. The build's note says which ([MESH_SYSTEM.md](MESH_SYSTEM.md#what-happens-to-my-mesh-and-what-it-costs)) |

### Groups over 32 vertices

You do not need to keep a group under 32 vertices. Since Phase 3 S12c a larger group (a smooth rock, a sphere, a curved surface of one material) is split into parts grown over adjacent triangles, so only the vertices on the seams between parts are copied, once per part; a copy keeps its normal, so smooth shading shows no seam. A 42-vertex smooth rock becomes 2 groups and 53 vertices (2,336 bytes, inside the window); before S12c the same mesh, listed in another order, could become 3 groups and 85–92 vertices and leave the window. `tools/mesh_build.py` says what happened in a note when it builds the file:

```
note: assets/meshes/geosphere.json: groups[0] has 42 vertices, more than the 32 a face group may use: split into 2 groups of 32 + 21 vertices, 11 of them copies of vertices on the seams (grown over adjacent triangles; cut in triangle order it would be 3 groups and 92 vertices)
note: assets/meshes/geosphere.json: 2 groups, 53 vertices, 80 triangles: a geometry block of 2,336 bytes, inside the 2,560-byte colour window
```

When to care: when the note says the block is larger than the window (merge by distance to weld smooth vertices, use fewer flat faces, or split the object into two meshes; the note says how many vertices fewer would do), or when the build stops at 16 groups or 512 vertices after the split (the error says what to change). Each split part costs a group's setup on every draw, so a mesh of many small parts is slower than one of the same triangles in fewer groups; for the same reason keep LOD levels small rather than one group at any price.

**Triangle budget.** Measured on the Analogue 3D in its reference timing mode ([BENCHMARKS.md](BENCHMARKS.md)): the CPU path costs about 9 µs per drawn triangle of a flat mesh such as the pillar in `mesh_draw`'s triangle loop (`mesh_tris`; Phase 3 S3b, and the same in every build since D37 was fixed in Wave 2); the benchmark holds 64 pillars (about 1,000 drawn triangles) at 60 FPS with 14.7 ms of CPU and draws 32 in 7.9 ms (Phase 3 S7b, 2026-12-04). A curved group shaded flat, lit per triangle, costs about twice as much (the 6×6 sphere: ~19.5 µs); smooth-shaded meshes, lit per vertex since Phase 3 S5, cost 13.5–19 µs per drawn triangle (the boulder, the sphere); a flat-shaded curved shape pays for three vertices per triangle (S4's 80-face rock: ~27 µs). v1's targets per object, kept until Phase 4's measurement stage replaces them: environment prop 20–50, architecture 30–80, character 150–300, boss 300–500 (ROADMAP_v2 §8.6). A boss is over one mesh's limit (341 triangles, fewer when flat), so split it across meshes.

**Where files go.**

- `.blend` sources: `assets/blender/<name>.blend`. The Makefile converts only top-level `assets/*.png`, so nothing in that folder reaches the ROM; Blender's `*.blend1` backups are git-ignored.
- Textures and sprites: `assets/<name>.png` (top level), loaded as `rom:/<name>.sprite`.
- Generated mesh C: in the module that owns the mesh. Shared shapes go in `src/render/mesh_defs.c`, a scene's own in its `.c` or in a new `src/scenes/<scene>_meshes.c`. The Makefile compiles only `src/*.c` and `src/*/*.c`, so deeper folders are not built.

## Making a mesh

1. **Model** in Blender, or ask Claude to. Keep it low-poly with flat faces and one material per surface colour. The exporter reads the mesh in its own local space with modifiers applied: the object's location, rotation and scale are ignored, so apply them (Ctrl+A) if they are part of the shape.
2. **Export.** Claude runs [tools/blender_mesh_export.py](../tools/blender_mesh_export.py) with `execute_blender_code`: the code is one line of arguments followed by the file's text.

   ```python
   EXPORT_ARGS = {"object_name": "Crate", "c_name": "crate"}
   # ...then the contents of tools/blender_mesh_export.py
   ```

   | Argument | Default | Meaning |
   |---|---|---|
   | `object_name` | active object | Blender object to export |
   | `c_name` | object name | Prefix of the generated tables and of `<c_name>_build()` |
   | `scale` | 1.0 | Multiplies every position |
   | `tex_size` | 32 | Sprite size the UVs are scaled to |
   | `out_path` | none | Write the C to this file instead of returning it |

   The result holds `c` (the source), `stats` (vertex, triangle and group counts, materials, local bounds), `warnings` and `errors`. The same script works without the UI: `blender --background --factory-startup assets/blender/crate.blend --python tools/blender_mesh_export.py -- --object Crate --c-name crate --out build/crate_mesh.c`.
3. **Read the errors and warnings.** Errors are the engine's limits (vertices, indices, materials, groups); the mesh must be simplified before it can be used. Faces are grouped by material and plane, so each group is planar and is culled and lit once. A shape with more than 16 distinct planes (a 32-sided cone has 33) gets one curved group per material instead, like the sphere, and is culled and lit per triangle. Fewer sides keep the cheaper path.

   **The C output does not check the 32-vertices-per-group limit** (the JSON output reports it, [Runtime meshes](#runtime-meshes)), and it need not: `mesh_finalize()` splits a group over 32 vertices on the console exactly as the build tool splits a runtime mesh ([Groups over 32 vertices](#groups-over-32-vertices)): parts grown over adjacent triangles, the seam vertices copied once per part, while the builder runs (a 1.5 KB scratch block from the heap; up to ~50 ms at load time for one group of 341 triangles, the worst case, [MESH_SYSTEM.md](MESH_SYSTEM.md#groups-over-32-vertices-the-split-phase-3-s12c)). The third column of the generated `<c_name>_groups` table is each group's vertex count. The split works unless the mesh then needs more than 16 groups or 512 vertices: a debug build asserts (`mesh_finalize: more face groups than MESH_MAX_GROUPS (groups split to 32 vertices; at most 16 face groups, 512 vertices)`) and a release build draws nothing. A large flat surface made of many faces, or the curved fallback's one group per material, is where this happens; split the object or reduce its faces. To see what a C mesh costs before writing it, export the same object in JSON mode and build it with `tools/mesh_build.py -v`.
4. **Use it.** The output is `static const` vertex, index and group tables plus `void <c_name>_build(Mesh *mesh)`, which runs the builder sequence from [EXTENDING.md](EXTENDING.md#add-a-mesh) and ends with `mesh_finalize()`. Paste it after `#include "../render/mesh.h"`. Then build the mesh in `on_init` (after `scene_init()` has reset the geometry placement), add objects with it and a `scale` through `scene_add_object()` (the demo's `spawn_object()` is a helper private to `demo_scene.c`), and call `mesh_cleanup()` in `on_cleanup`. A textured material references `<C_NAME>_SLOT_<IMAGE>`, which does not compile until you `#define` it to the slot that loads `rom:/<image>.sprite` ([TEXTURES.md](TEXTURES.md)).
5. **Check it** as for any mesh: a shared shape gets its `count_bad_winding()` and planar-group checks in `tests/host/test_mesh.c`, and the demo HUD's `T:` shows the triangle cost. Then check it in ares and on the A3D.

## Runtime meshes

Phase 3 S4: a mesh authored in Blender becomes a ROM file the engine loads at run time. Blender never runs in the build; the committed source is the JSON, so CI and `libdragon make` build meshes without it. Format, rules and the loader: [MESH_SYSTEM.md](MESH_SYSTEM.md#runtime-meshes-phase-3-s4).

1. **Model** as in [Making a mesh](#making-a-mesh), saved as `assets/blender/<name>.blend`. Shade smooth where the surface is curved (Shade Smooth, or Shade Auto Smooth for sharp edges); turn on **Backface Culling** in each material's settings (Blender's default is off, and the engine would then draw both sides). A texture is an Image Texture into the Base Color, from a PNG saved as `assets/<texture>.png`, at most 4 KB of TMEM as RGBA16 with rows padded to 8 bytes (32×32 = 2 KB, 64×32 = 4 KB; 61×33 needs 4,224 bytes and does not fit). A cut-out (texels with alpha 0 not drawn) is an Image Texture's Alpha wired into the Principled BSDF's Alpha, on a textured material.
2. **Export JSON** with `execute_blender_code`: the arguments, then the file's text.

   ```python
   EXPORT_ARGS = {"object_name": "Crate", "mode": "json", "name": "crate",
                  "out_path": r"C:\path\to\n64-analogue3d-engine\assets\meshes\crate.json"}
   # ...then the contents of tools/blender_mesh_export.py
   ```

   Without the UI: `blender --background --factory-startup assets/blender/crate.blend --python tools/blender_mesh_export.py -- --object Crate --json --name crate --out assets/meshes/crate.json`.

   | Argument | Default | Meaning |
   |---|---|---|
   | `mode` | `"c"` | `"json"` for a runtime mesh |
   | `object_name` | active object | Blender object to export |
   | `name` | object name | The mesh's name, made an identifier (`crate`); save the file under the same name, `assets/meshes/crate.json` → `rom:/meshes/crate.mesh` |
   | `scale` | 1.0 | Multiplies every position |
   | `out_path` | none | Write the JSON there; nothing is written while there are errors |

   The result holds `json` (the text, or where it was written), `stats` (vertices, triangles, groups as exported and after the build tool's split, materials, bounds), `warnings` and `errors`. What it extracts:
   - smooth faces with Blender's corner normals (sharp edges and custom normals kept), flat faces with their face normal; a material with smooth faces gets `"shading": "smooth"`;
   - flat faces grouped per material and plane (planar groups, culled and lit once), smooth faces one group per material; more than 16 groups falls back to one group per material;
   - texture coordinates in texels of each image's own size, V flipped; the texture name is the image file's base name;
   - `alpha_cutout`, on textured materials only (a flat one always exports `false`): an image's Alpha wired into the BSDF's Alpha; before Blender 4.2 also the blend mode Alpha Clip or Alpha Hashed. Blender 4.2+ keeps `blend_method` only as a deprecated property that reads `HASHED` for every material with the default Dithered render method, so it is ignored when the material has `surface_render_method`. `backface_cull` from the material's Backface Culling. Custom properties `n64_alpha_cutout` and `n64_backface_cull` (0 or 1) on the material override both (`n64_alpha_cutout` on a material without a texture: a warning, exported `false`);
   - numbers as the shortest text that reads back as the same 32-bit float; a denormal as `0`;
   - `source`: the `.blend` (relative to the repo), the object and the exporter.

   Errors (no file written): over the limits that no split changes (8 materials, 1024 indices), an image over 4 KB of TMEM (8-byte rows) or with a side over 256, a texture name that cannot be a sprite name, materials that disagree on back-face culling. Warnings (the file is written, and `mesh_build.py` decides): a group over 32 vertices, with the groups and vertices `mesh_build.py` will split it into; more than 16 groups or 512 vertices once groups are split, which `mesh_build.py` will refuse with an error saying what to change. The exporter computes the split with `mesh_build.py`'s own code, loaded from beside it (and the limits from `src/render/mesh.h` the same way), so its numbers are the build's; when it runs without its file (its text pasted into Blender) it counts the old cut in triangle order instead and says "at most": an upper bound, the build's note gives the real numbers. Other warnings: Backface Culling off; alpha blending (render method Blended, or blend mode Alpha Blend before 4.2; drawn opaque); `n64_alpha_cutout` on a material without a texture; smooth and flat faces in one material; UVs outside 0..1 (sprites clamp); a textured material without a UV map.
3. **Build:** `libdragon make` runs `tools/mesh_build.py` on every `assets/meshes/*.json` into `rom:/meshes/<name>.mesh`. It is the rulebook (winding against the normals, unit normals, degenerate triangles, the texture's PNG and its size, the limits read from `mesh.h`), stops the build with the place of a mistake, and splits a group over 32 vertices as `mesh_finalize()` would. A note says what a split did and what the mesh's geometry block costs when there is something to say (`-v`: for every mesh).
4. **Load:** `mesh_load(&mesh, "rom:/meshes/<name>.mesh", resolver, ctx)` in the scene's `on_init`, `mesh_cleanup()` in `on_cleanup`; the resolver maps texture names to the scene's texture slots ([MESH_SYSTEM.md](MESH_SYSTEM.md#loading)). Check it in the viewer in ares beside Blender's own render, then on the A3D.

**What has been verified (S4a, 2026-12-02).** The build tool, the loader and the four built-in shapes as JSON (host tests and CI); the `.mesh` files packed into the ROM and loaded from `rom:/meshes/` in ares. In **Blender 5.2.2**, the JSON mode run through `execute_blender_code` on four objects of `assets/blender/props.blend`:

- a textured cube: the 32×32 image `crate.png` → texture `"crate"`, six planar groups, 24 vertices;
- a barrel with 8 smooth sides and flat caps: `mesh.corner_normals` gave one smooth group of exactly 32 vertices plus two planar cap groups, 48 vertices, and `"shading": "smooth"` on the side material;
- an 80-face flat rock: the fallback to one (curved) group, with the warning that the tool splits its 240 vertices into 8 groups, which it does;
- a 16-plane arch with two materials: 16 planar groups, 90 vertices.

`use_backface_culling` was read correctly, `source.blend` came out as `assets/blender/props.blend`, `out_path` was written, and all four JSON files build with `mesh_build.py` (954 / 1,987 / 8,297 / 3,461 bytes). That run also found every material exported with `"alpha_cutout": true` (Blender 4.2+'s deprecated `blend_method`, above); the fix was then run in Blender 5.2.2 on the same four objects (every material now `"alpha_cutout": false`), the custom properties `n64_backface_cull` / `n64_alpha_cutout` were read from a material, and the `--background` command line produced a `crate.json` identical byte for byte to the one exported through the MCP server. The four meshes are in the ROM and were compared in the mesh viewer with Blender renders from the same camera ([VIEWER.md](VIEWER.md)).

Not yet verified: non-square textures, a cut-out authored with image alpha, Blender older than 5.2.

## Making a texture or billboard sprite

Set up an orthographic camera looking at the subject, then let Claude render it straight into `assets/` with `execute_blender_code`:

```python
import bpy
scene = bpy.context.scene
r = scene.render
r.resolution_x, r.resolution_y, r.resolution_percentage = 32, 32, 100
r.film_transparent = True                       # transparent background: billboards cut it out
r.filter_size = 0.0                             # hard edges: RGBA16 keeps 1 bit of alpha
r.image_settings.file_format = "PNG"
r.image_settings.color_mode = "RGBA"
r.image_settings.color_depth = "8"
scene.view_settings.view_transform = "Standard" # colours as authored (AgX shifts them)
r.filepath = r"C:\path\to\n64-analogue3d-engine\assets\tree.png"
bpy.ops.render.render(write_still=True)
result = {"file": r.filepath}
```

- The next `libdragon make` converts it to `rom:/tree.sprite` (RGBA16, 5 bits per channel, by default; the demo's tree ships as CI4 through a one-line `assets/tree.mksprite` holding `--format CI4`, [TEXTURES.md](TEXTURES.md#formats)). Pick a slot and declare it on the scene: [EXTENDING.md](EXTENDING.md#add-a-texture).
- Any size that fits TMEM works for the engine's quads since Wave 5 (the billboards and the cube take their texture coordinates from the sprite). A 64×32 RGBA16 texture fills all 4 KB of TMEM, leaving no room for a second texture, a palette or mipmaps: keep 32×32 unless the detail is needed.
- A texture for a mesh is multiplied by the lit base colour, so render flat colour without baked lighting.
- `render_viewport_to_path` works too, but writes to Blender's temp folder (see Tools): copy the file into `assets/` afterwards.

## Troubleshooting

| Symptom | Cause and fix |
|---|---|
| `claude` or `uvx` not found in PowerShell | The VS Code extension bundles `claude.exe` (use the one-liner above); `uvx` is in `~\.local\bin`, which a terminal opened before installing uv does not see yet |
| `Failed to connect … timed out after 30000ms` | The first start is still building: run `mcp get blender` again. If it keeps failing, check that the registration uses `--from git+…`, not `uvx blender-mcp`. |
| Connected, but no Blender tools in the session | Tools load when a session starts: reload the VS Code window or start a new conversation |
| Tool calls fail with a connection error | Blender is not running, the add-on is disabled, Allow Online Access is off, or its server is stopped (add-on preferences → Start MCP Bridge Server) |
| `*_for_cli` asks for `BLENDER_PATH` | Register with `-e BLENDER_PATH=…` (Quick start) |
| A PowerShell snippet fails with `Unexpected token '&'` | The line breaks were lost when pasting: join the commands with `;` |

## Source files

| File | Purpose |
|---|---|
| [tools/blender_mesh_export.py](../tools/blender_mesh_export.py) | Blender mesh → C builder tables for `Mesh`, or the runtime mesh JSON (runs inside Blender) |
| [tools/mesh_build.py](../tools/mesh_build.py) | Runtime mesh JSON → `rom:/meshes/<name>.mesh` (run by `make`; the rules) |
| [src/render/mesh_load.h](../src/render/mesh_load.h) | `mesh_load()`: a `.mesh` file → `Mesh` |
| [src/render/mesh.h](../src/render/mesh.h) | `Mesh`, `Material`, `MeshVertex`, the builder API and the limits (`MESH_MAX_*`, `MESH_GROUP_MAX_VERTS`) |
| Blender Lab MCP | https://www.blender.org/lab/mcp-server/ · source: https://projects.blender.org/lab/blender_mcp |

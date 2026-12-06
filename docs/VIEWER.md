# Mesh Viewer

A developer's scene for meshes (ROADMAP_v2 Phase 3 S4): one mesh at a time on the floor grid, under an orbital camera, with what you want to know about it before it goes into a game scene: its counts, whether it loaded, what loading it cost, where its geometry block sits in the D-cache and how long it takes to draw. It shows the built-in shapes and every runtime mesh in the ROM (`rom:/meshes/*.mesh`, built from Blender exports; [MESH_SYSTEM.md](MESH_SYSTEM.md) "Runtime meshes", [BLENDER_MCP.md](BLENDER_MCP.md)).

Source: `src/scenes/viewer_scene.c` (the scene, and the file-system side of runtime meshes that Bench = Assets shares), `src/scenes/asset_view.c` (its pure logic: the file list, fitting a mesh to the floor, block colours, counts, texture slots, the HUD lines; host-tested in `tests/host/test_asset_view.c`).

## Entering and leaving

Start → Debug → **Scene = Viewer**, close the menu with A: the scene fades to the viewer. Leave it the same way, with any other choice of Debug → Scene (Valley, the scene the game boots into, or Showcase, for instance).

**The Start menu** (since Phase 3 S12c): **Start** opens the game's Start menu over the mesh, through the engine's menu driver (`src/ui/menu_driver.c`, [MENU_SYSTEM.md](MENU_SYSTEM.md#integration-in-this-engine)); whoever pressed Start drives it, and the viewer's own buttons rest while it is open (the turntable keeps turning). Its scope, `viewer_options[]` in `viewer_scene.c`, is the system options (frame rate, UI style, latency, rumble, VI filter, gamma, sound), **Debug Text** (Off hides the viewer's HUD) and **Reset Scene**; the scene's other options are greyed out. The whole Debug tab works: RDP Check, the overlay pages, CSV dump, **Reset Soak** (ten soft resets of the viewer with the mesh shown: `delta=0` in ares with the textured crate, Phase 3 S12c) and Scene. The bottom HUD panel hides while the menu is open (the menu's key line is there). Until S12c Start left the viewer (`viewer_scene_finished()`), which put the Debug tab out of reach while a mesh was on screen.

The mesh shown, the light preset, the atmosphere and the turntable survive a soft reset and leaving the viewer; the camera starts from its default view every time.

## The list

1. The built-in shapes: `pillar`, `platform`, `pyramid`, `sphere` (`mesh_defs`), `cube` (textured, the six face sprites, declared by the scene in slots 0–5). They are built when the viewer starts and freed when it ends.
2. Every regular file whose name ends in `.mesh` in `rom:/meshes/`, sorted by name (byte order), scanned each time the viewer starts. At most 32 (`ASSET_LIST_MAX`); a name of 48 bytes or more, or a file past the 32 first in name order, is left out and counted in the `VIEWER_LIST` row. With the meshes of Phase 3 S4 that is 13 entries: the five built-ins, then `arch`, `barrel`, `crate`, `pillar`, `platform`, `pyramid`, `rock`, `sphere`. Phase 3 S10 adds `boulder` and the LOD levels `barrel_lod1/2`, `boulder_lod1/2`, `sphere_lod1/2` ([LOD.md](LOD.md)), each its own entry, so a level can be looked at alone: 20 entries. Phase 3 S11b adds `fx_ground` and `fx_pond`, the material effects' meshes ([RENDERING.md](RENDERING.md#material-effects-phase-3-s11b)): the pond's water scrolls in the viewer too (the effects' clock runs in every scene), and its detail texture takes a second slot of 8–15.

3. **Builds with Tiny3D on** (the demo's default build, `make T3D=1`, a game with `GAME_T3D := 1` or `GAME_T3D_DEFAULT := 1`; Phase 4 T4): every regular file whose name ends in `.t3dm` in `rom:/models/`, after the meshes, sorted the same way and capped the same way (`VIEWER_MODEL_LIST` row). The viewer starts Tiny3D for them (`model_start()`) when there is one, and a selected model is loaded with `model_load()` ([MODELS.md](MODELS.md)), fitted to the view like a mesh (its box's bounding sphere), and drawn by a Tiny3D pass before the floor; its translucent parts in a second pass after the floor, so the floor shows through them. The light preset and the atmosphere reach it through the module's bridges (sun, point lights, fog); C-Right toggles the pass between lit and unlit (the vertex colours as authored) instead of the meshes' shading. A model has no shadow (T5b). The demo's default build ships two, `valley_art.t3dm` (the valley) and `lantern.t3dm`, and the viewer lists them; a game's `<assets>/models/*.glb` appear here in its builds with Tiny3D. A build without Tiny3D (the demo's `T3D=0`) lists no models and is the build it was.

D-Left / D-Right step through the list and wrap around. A file is loaded when it is selected and freed when another is: one loaded mesh at a time. Each load starts with `mesh_placement_reset()`, so a loaded mesh is placed exactly as the first mesh of a scene would be (its block starts at the window's first colour, `ENGINE_GEOMETRY_COLOUR_LO`), and then calls `mesh_load()`.

A file that does not load (missing, a bad file, over a limit: the loader's `MeshLoadStatus`) leaves the viewer running: the HUD shows `LOAD FAILED: <status>` in the warning colour (a file with one byte changed: `LOAD FAILED: crc`) and nothing is drawn but the floor.

**Textures.** The loader asks for each textured material's sprite through a `MeshTextureResolver`, with the texture's name and the size in texels the mesh's texture coordinates were made for. The viewer uses the engine's resolver, `mesh_textures_resolve()` (since Wave 5; before, it was the viewer's own and the Showcase borrowed it: [MESH_SYSTEM.md](MESH_SYSTEM.md#the-textures-of-a-runtime-mesh)), with its default configuration: it reads `rom:/<name>.sprite` once to check it, and when it is that size and fits TMEM, loads it into the lowest free texture slot of 8–15 (one slot per distinct name, the first time a name is asked for). Otherwise, and when the sprite is missing or the eight slots are taken, it answers −1 and the material is drawn flat in its base colour; the load still succeeds. Every request logs a `VIEWER_TEX` row (below), and the HUD's material line counts the materials left flat. The sprites are freed when the mesh is replaced or the viewer ends, with no wait: `mesh_textures_free()` frees each slot with `texture_free_slot()`, which keeps a sprite until the RDP is past the frames that may still load texels from it (D43, [TEXTURES.md](TEXTURES.md#freeing-while-frames-are-in-flight-d43-phase-3-s12c)).

## Controls

| Input | Action |
|---|---|
| Stick | orbit the camera |
| C-Up / C-Down | zoom in / out |
| D-Right / D-Left | next / previous mesh |
| R / L | next / previous light preset |
| Z | next atmosphere: Off, then the seven presets |
| A | turntable on / off (on at first) |
| B | reset the view (and the turntable's angle) |
| C-Right | shading: smooth materials as authored, or all flat (the shading override, Phase 3 S5); a model (Tiny3D builds): its pass lit or unlit |
| Start | the Start menu (above) |

Player 1 drives the viewer; any player's Start opens the Start menu, and that player drives the menu. The bindings are a context of the viewer's own ("Viewer", consuming, pushed for every player in `on_init` and popped in `on_cleanup`; [INPUT.md](INPUT.md)); D-Up and D-Down stay free for the engine's debug context below it. While the viewer runs, the Input overlay page names its actions; the demo's names come back when it is left.

**Light presets.** Default (the engine's sun from the upper right), Overhead, Side (one half lit: normals and silhouette), Back (from behind the default view), Flat (no shading: the materials' base colours, no shadow) and Points (a dim sun and two coloured point lights left and right: the point-light path). All but Flat cast the mesh's projected shadow on the floor. An atmosphere preset sets fog, sky and background as in the demo and tints the sun with its colour; Off is the viewer's plain background without fog. Fog, sky and background are put back when the viewer ends. The projected shadow is not fogged (as in the demo).

**Fit.** Every mesh is scaled uniformly so its bounding sphere has a radius of 100 units, turned about the vertical through its bounding centre, and lifted so its lowest vertex rests on the floor. Proportions are the file's; the size on screen says nothing about the size in a scene.

## The default view, to compare with Blender

After entering, or B, with the turntable off (A), Default light and atmosphere Off. In the mesh's own units, with `c` and `r` its bounding centre and radius (`mesh_finalize()`: the average of its vertex positions and the largest distance from it; the `VIEWER` row's `bound_*` columns):

| | Engine axes (Y up) | Blender object space (Z up; the exporter maps Blender (x, y, z) to engine (x, z, −y)) |
|---|---|---|
| Target | `c − (0, 0.3 r, 0)`: 30 units below the centre, so the mesh clears the HUD | `(c.x, −c.z, c.y − 0.3 r)` |
| Camera | target + 3.6 r × (0, sin 20.05°, cos 20.05°) = target + r × (0, 1.234, 3.382) | target + r × (0, −3.382, 1.234): in front (−Y), 20.05° up |
| Lens | vertical field of view 60° (1.0472 rad), 4:3 (320×240), near 0.2 r, far 20 r | sensor fit vertical, FOV 60°, 4:3 |
| Mesh | not rotated | not rotated |
| Light | toward the sun (1, 1, 1) normalised, intensity 1, ambient 0.15; each material shaded as authored (flat or smooth) unless C-Right made them all flat | sun from (1, −1, 1) |

(Orbital camera: azimuth 0, elevation 0.35 rad, distance 360 at the fitted radius of 100, target lowered 30; `reset_view()` in `viewer_scene.c`.) The S4 meshes' bounds, from the log: arch `c = (0, 0.111, 0)`, `r = 1.535`; barrel `c = 0`, `r = 1.221`; crate `c = 0`, `r = 1.732`; rock `c = (0, 0.005, 0)`, `r = 0.985`.

## The HUD

Top panel:

| Line | Meaning |
|---|---|
| `8/13  crate` | position in the list, count; `builtin:` and the shape for the built-ins, else the file's name without `.mesh` (a 31-character mesh name fits; a longer file name ends in `~`) |
| `LIGHT Side  ATM Clear Day  SPIN` | light preset, atmosphere preset, `SPIN` while the turntable turns |

Bottom panel (values of the S4 meshes in ares):

| Line | Meaning |
|---|---|
| `V:240 T:80 G:8 planar:0 curved:8` | vertices, triangles and face groups of the mesh as drawn. A loaded file's groups are the file's own: `mesh_build.py` splits a group over 32 vertices before writing the file (parts grown over adjacent triangles: `geosphere`, one 42-vertex smooth group in its source, shows `V:53 T:80 G:2 planar:0 curved:2`) and the loader refuses one, so `mesh_finalize()` keeps them (a built-in C shape's groups are split by `mesh_finalize()`, the same way; [MESH_SYSTEM.md](MESH_SYSTEM.md#groups-over-32-vertices-the-split-phase-3-s12c)). Planar groups are lit and culled once per group, curved ones per triangle ([MESH_SYSTEM.md](MESH_SYSTEM.md)) |
| `MAT:2 tex:0 SH:SF  loaded ok` | materials, how many are textured, each material's shading in order (`SH:`, `S` smooth, `F` flat, as authored; `SH:all flat` while C-Right draws them all flat); `builtin` or `loaded ok`. When materials were left untextured because of their sprite, in the warning colour: `… size:<n> miss:<n>`, the number of materials whose sprite was another size, and whose sprite was missing, too big for TMEM or found no slot. (Before Phase 3 S5 the line counted the untextured materials, `flat:<n>`; that is MAT − tex.) When the file did not load, in the warning colour: `LOAD FAILED: <status>` |
| `LOAD 8498us  HEAP 9928B  FILE 8297B` | the `mesh_load()` call's time (file read, validation, build, finalize, the sprite loads; not the resolver's size checks), the heap the load kept (the geometry block, the alignment in front of its colour, `memalign` padding, and its sprites; the file is the first block after a reset, so it has an allocation of its own and this figure is what the mesh alone costs, while in a scene that loads several meshes they share pages, [MESH_SYSTEM.md](MESH_SYSTEM.md#geometry-placement-s91-d26): the crate keeps 2,520 + 2,248 = `HEAP 4768B`; the log rows give the two apart), the file's size. For a built-in shape: `LOAD -  HEAP -  (built at init)` |
| `BLOCK 0520-1500 4064B >MAX+992` | the geometry block's D-cache colours, first to end (colour = address modulo 8 KB, `& 0x1FF0`; the end colour wraps past 0x1FF0, so it is below the first when the block runs over the end of the colours), and its size: draw header, face groups, materials, vertices and indices, from `mesh->draw` on (D26). A block of 8 KB or more covers every colour: `BLOCK 0520-ALL 8608B >MAX+5536` (the rock). A block that reaches past `ENGINE_GEOMETRY_COLOUR_MAX` (0x1120) shows `>MAX+<bytes beyond it>` in the warning colour: its tail shares cache lines with the mesh vertex cache and then the render stack, and draws slower than a block inside the window ([HARDWARE.md](HARDWARE.md), `src/engine/hot.h`). Inside it: `BLOCK 0520-09D0  1200 B` |
| `DRAW 657 us  FPS 60  CPU 5.0 ms` | the CPU time of the mesh's `mesh_draw()` call (recording it, not the RDP's time), an exponential average over ~16 frames that restarts when the mesh changes or the shading is toggled; the frame rate; the CPU time per frame, as the demo shows it |
| `D:mesh L/R:light Z:atm   A:spin B:view St:menu` | the controls (C-Right, the shading, has no room on the line) |

A model (Tiny3D builds) shows instead of the geometry, materials and block lines: `P:2 T:38 V:76 M:2 X:1` (parts, triangles, vertices transformed, materials, translucent parts), `Tiny3D  TEX:2  LIT` (textures; `UNLIT` after C-Right; `LOAD FAILED (see the log)` in the warning colour when the load was refused, the module logging why), `BOX 96x154x18 Y0..154` (the model's box: its size, its height range). The load line's `HEAP` is everything the load kept (the file, the blocks, the part table, the textures it loaded first); `DRAW` is the CPU time of the model's draws (both passes). The example's pane in ares: `P:2 T:38 V:76 M:2 X:1`, `LOAD 7781us HEAP 6280B FILE 1937B`, `DRAW 116 us` [ares, T4, its timings indicative].

Every line fits a cached UI slot (39 characters) at the largest values it can show: 5-digit load times, heap and file sizes, a mesh at the builder's limits (`tests/host/test_asset_view.c`). The panels are cached text ([UI.md](UI.md)), sized from `engine_config.h`, refreshed about six times a second and at once when the mesh or a preset changes. The built-in shapes are placed one after another when the viewer starts, so their block colours differ from where they sit in other scenes (the pyramid follows the platform at 0x09D0); a loaded file always starts at 0x0520.

The S4 meshes in ares (validator on; draw times only indicative, measure on the console):

| Mesh | V / T / G (planar, curved) | File | Load | Heap (+ sprite) | Block | Draw |
|---|---|---|---|---|---|---|
| arch | 90 / 56 / 16 (16, 0), 2 materials | 3,461 B | 4.3 ms | 5,384 B | 0520–1500, 4,064 B, >MAX+992 | 0.66 ms |
| barrel | 48 / 60 / 3 (2, 1), 2 materials | 1,987 B | 2.6 ms | 3,448 B | 0520–0D70, 2,128 B | 1.0 ms |
| crate | 24 / 12 / 6 (6, 0), textured | 954 B | 2.5 ms | 2,520 B (+2,248 B) | 0520–09D0, 1,200 B | 0.40 ms |
| pillar | 50 / 32 / 10 (10, 0) | 1,955 B | 2.6 ms | 3,656 B | 0520–0E40, 2,336 B (as the built-in) | 0.47 ms |
| rock | 240 / 80 / 8 (0, 8) | 8,297 B | 8.5 ms | 9,928 B | 0520–ALL, 8,608 B, >MAX+5536 | 2.3 ms |
| sphere | 72 / 60 / 6 (0, 6) | 2,779 B | 3.4 ms | 4,344 B | 0520–10F0, 3,024 B | 0.98 ms |

## Log rows (debug builds)

```
VIEWER_LIST,<files>,<dropped>,<dir or none>
VIEWER_HDR,index,name,status,verts,tris,groups,load_us,heap,file_bytes,tex_heap,planar,curved,materials,textured,block_bytes,colour_lo,colour_hi,past_max,tex_missing,tex_size,bound_x,bound_y,bound_z,bound_r,smooth,shading
VIEWER,<index>,<name>,<status>,...           one per selection; name builtin:<shape> for the built-ins
VIEWER_DRAW,<index>,<name>,<frames>,<draw_us>,<all_flat|material> when a mesh shown for at least 60 frames is left, or the shading toggled
VIEWER_TEX,<name>,<result>,<sprite_w>,<sprite_h>,<mesh_w>,<mesh_h>,<slot>   one per texture request
VIEWER_MODEL_LIST,<files>,<dropped>,<dir or none>                       Tiny3D builds
VIEWER_MODEL_HDR,index,name,status,parts,translucent,materials,tris,verts,textures,load_us,heap,file_bytes,min_x,max_x,min_y,max_y,min_z,max_z
VIEWER_MODEL,<index>,<name>,<ok|failed>,...   one per model selected (Tiny3D builds)
```

- `heap` and `file_bytes` are −1 for the built-ins, `file_bytes` −1 also for a file that is not in the ROM (status `io`); `heap` leaves the sprites out (`tex_heap`).
- `colour_hi` is the end colour wrapped into 0x0000–0x1FF0, or `0x2000` (`ENGINE_DCACHE_BYTES`) when the block covers every colour; `past_max` is 0 for a block inside the clean range.
- `tex_missing`, `tex_size`: materials drawn flat because their sprite was missing, too big for TMEM or found no slot, and because it was another size.
- `bound_*`: the mesh's bounding centre and radius in its own units.
- `smooth`: how many materials are smooth; `shading`: each material's, `S` or `F` in material order (`-` for none). The sphere, `boulder` and `boulder_lod1/2` are smooth, `barrel` and `barrel_lod1/2` are `SF` (smooth sides, flat caps); `sphere_lod1/2` are flat as authored.
- `VIEWER_DRAW`'s last column is the shading the draw time was measured with: C-Right gives an A/B of one mesh, flat against as authored.
- `VIEWER_TEX` results: `ok` (loaded, `slot` 8–15), `size` (the sprite is not the size the mesh wants), `missing`, `tmem` (too big for TMEM), `noslot`; −1 for what is not known. E.g. `VIEWER_TEX,crate,ok,32,32,32,32,8`.

## Bench = Assets

The same files, measured: Debug → Bench = **Assets**, then Scene = Benchmark, or `make BENCH=1 BENCH_KIND=ASSETS` (`src/scenes/bench_assets.c`, not part of All). Steps, `param = variant*1000 + objects`:

| Variant | Mesh | Objects |
|---|---|---|
| 0 | the C pillar (`mesh_defs_get_pillar()`) | 16, 32, 64 |
| 1 | `rom:/meshes/pillar.mesh`, at the C pillar's scale | 16, 32, 64, each right after the C pillar step with as many |
| 2–8 | the other files of Phase 3 S4, at fixed variants: `arch` 2, `barrel` 3, `crate` 4, `platform` 5, `pyramid` 6, `rock` 7, `sphere` 8; each scaled so its bounding sphere is 55 units in radius (half the grid spacing) | 16 |
| 9 | files added since, in name order, up to 8 files in all (Phase 3 S10: `boulder`); LOD levels (`<name>_lod<k>.mesh`, Bench = LOD's) are left out and counted as skipped | 16 |

So at most 14 steps (with the meshes of Phase 3 S10: 6 + 8). Meshes are drawn with their materials' shading as authored: since Phase 3 S5 `sphere` (variant 8) and `boulder` are smooth and `barrel` (3) has smooth sides, so those steps changed then; their flat twins are Bench = Shade's ([RENDERING.md](RENDERING.md), "Bench = Shade"). The S4 files keep their variants whatever is added (`bench_compare.py` matches steps by param); one that is missing leaves its variant out. Every step with a file loads it again after `mesh_placement_reset()`, so it sits at the window's first colour, where the scene's C pillar lands too. A file that does not load (no `pillar.mesh` in the ROM, or a corrupt file) gives a step with no objects, named `… (not loaded: nothing drawn)` on screen. Besides its `BENCH` row each step prints

```
BENCH_ASSET_HDR,kind,step,param,name,file_bytes,status,load_us,heap_bytes,verts,tris,groups,block_bytes,colour_lo,colour_hi,tex_heap,past_max,tex_missing,tex_size
BENCH_ASSET,assets,<step>,<param>,<name>,<file_bytes>,<status>,...
BENCH_ASSET_TEX,<name>,<result>,...           a texture request, as VIEWER_TEX
```

(the header once per run, `status` `builtin` for the C pillar, the columns as in the `VIEWER` row), and a `BENCH_ASSET_LIST,files=,others=,skipped=,pillar=yes|no` row when the steps are built. The pair to compare: variant 1 against variant 0 at the same object count; a loaded pillar should cost what the C pillar costs (ares: `cpu_avg_ms` 7.98 / 8.00, 14.47 / 14.50, 27.64 / 27.67 at 16 / 32 / 64, `mesh_tris` equal within 0.1 %, both blocks 0x0520–0x0E40).

The viewer and Bench = Assets share one file list and one loaded mesh (`viewer_load_mesh()`, `viewer_free_mesh()`): they are different scenes, never live together, and each frees the mesh in its cleanup; a load frees what the slot held first.

## Limits

- One loaded mesh at a time; 32 files listed, names under 48 bytes.
- Textures of a loaded mesh: 8 distinct sprites (slots 8–15), each the size the mesh was made for and fitting TMEM. Each is read twice when loaded (the check, then the slot).
- Mesh limits are the builder's (`MESH_MAX_VERTICES` 512, `MESH_MAX_INDICES` 1024, 8 materials, 16 groups); the loader reports `limit` past them. A mesh at those limits has a ~19.3 KB block (`BLOCK 0520-ALL 19344B >MAX+16272`) and keeps ~20.7 KB of heap.
- Heap while the viewer runs: the two HUD panels' cached text, 64 KB (320×30 and 320×72 pixels, 16-bit), plus the built-in shapes, the cube's sprites and the mesh loaded; all of it is freed when the viewer ends.
- The draw time is the CPU's; the RDP's share shows on the RSP overlay page and in Bench = Assets.

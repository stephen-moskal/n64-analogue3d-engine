# Large Scenes on Tiny3D: Building One That Holds 60 FPS

A large scene is scenery of many thousands of triangles that the camera moves through: a valley, a town, a cave. On the engine's CPU path the CPU runs out first (64 simple objects fill a 60 FPS frame); Tiny3D, the optional second render path, moves the vertex work to the RSP and leaves the CPU nearly idle, so a large scene is limited by the RDP's time and the RSP's instead. This guide shows how to build such a scene, from Blender to a measured frame on the console, with the demo's **shrine valley** as the worked example: one model of 6,846 triangles in 68 parts (7,326 in 71 since E2, the shrine's roof with a near form), drawn by `src/scenes/valley_scene.c`, every one of its measured views at 60 FPS on the Analogue 3D (eleven until E2, thirteen since, every effect on). Since E2 the CPU path adds fog, a sky panorama, the lanterns' flames, fireflies and shadows around the Tiny3D pass ([SHOWCASE2.md](SHOWCASE2.md), "The last art pass"; section 4, "The CPU-path layer in the same frame").

It is a how-to. The valley's history, from blocks to the finished scene, with every measurement in the order it was taken, is [SHOWCASE2.md](SHOWCASE2.md); the raw figures are [BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · E1" (the scene as it was built) and "Phase 4 · E2" (its last art pass, the figures of the scene as it is). Read first: [GETTING_STARTED.md](GETTING_STARTED.md) (a game of your own), [RENDER_PATHS.md](RENDER_PATHS.md) sections 3 to 5 (the two paths, the three clocks, switching Tiny3D on, mixing the paths) and [MODELS.md](MODELS.md) (the model API).

Every figure carries its source. All console figures are from the Analogue 3D on 3Dos 1.7.0 with the Unleashed+ overclock, debug builds ([BENCHMARKS.md](BENCHMARKS.md) explains why a result is compared only within its sitting):

| Tag | Where it comes from |
|---|---|
| [console, T2] | [BENCHMARKS.md](BENCHMARKS.md) "Phase 4 · T2": Bench = T3D, the cost table of [RENDER_PATHS.md](RENDER_PATHS.md#3-budgeting-a-frame-on-three-clocks) |
| [console, E1 blocks] | BENCHMARKS.md "Phase 4 · E1", the first table: the valley as 1,776 triangles of blocks, drawn whole (`docs/benchmarks/2026-12-05-p4-e1-valley-blocks-*`) |
| [console, E1 art] | the same section, "The first art pass": 5,528 textured triangles drawn whole (`...-valley-art-dither{,-aa}-...`) |
| [console, E1 art2] | the same section, "Culling by object and two levels of detail": 68 parts, culled and with levels of detail, in the measuring game before the model API (`...-valley-art2-*`) |
| [console, valley] | the same section, "The valley as a scene of the demo, on the model API": `make T3D=1 VALLEY=1`, the scene before its last art pass (`docs/benchmarks/2026-12-05-p4-e1-valley-demo-scene-a3d.txt`) |
| [console, E2] | BENCHMARKS.md "Phase 4 · E2": `make VALLEY=1`, the scene as it is in the tree, every effect on, the stage's final sitting (`docs/benchmarks/2026-12-06-p4-e2-valley-debug-a3d.txt`) |
| [console, E2 first sitting] | the same section and [SHOWCASE2.md](SHOWCASE2.md) "What it costs": the stage's commit `e98a713`, every effect on against ROMs with one effect left out (`...-e2-valley-{before,fx0,nofog,nopano,noroof,nocpu,handed-in}-debug-a3d.txt`) |
| [console, E2 `7ff29a6`] | SHOWCASE2.md "The owner's tour": the second fix round's ROM (projected shadows) against the ROM before it, `0113452` |
| [build] | the `MODEL` and `MODEL_MAT` rows `make T3D=1` prints for `valley_art.glb` (at commit `067c068`) |
| [code] | read from the code: `src/scenes/valley_scene.c`, `assets/blender/valley_art.py`, `src/model/` |
| [link, T1], [link, T4] | the linker output of those stages ([RENDER_PATHS.md](RENDER_PATHS.md) section 1, [MODELS.md](MODELS.md) section 19) |

**Contents:** [1. Why Tiny3D for large scenery](#1-why-tiny3d-for-large-scenery) · [2. The frame on three clocks](#2-the-frame-on-three-clocks) · [3. Authoring the scenery in Blender](#3-authoring-the-scenery-in-blender) · [4. The scene, step by step](#4-the-scene-step-by-step) · [5. What the engine does not do yet](#5-what-the-engine-does-not-do-yet) · [6. Measuring a scene unattended](#6-measuring-a-scene-unattended) · [7. What the valley costs](#7-what-the-valley-costs) · [8. Limits and pitfalls](#8-limits-and-pitfalls) · [9. Before you call a view done](#9-before-you-call-a-view-done)

---

## 1. Why Tiny3D for large scenery

| | CPU path (`src/render/`) | Tiny3D (`src/model/`) |
|---|---|---|
| CPU per object | 213 µs for the benchmark's pillar (flat shaded): about 9 µs per triangle that faces the camera [console, T2] | 4.4 µs with a matrix that never changes, 7.5 µs with a scale-and-position matrix built each frame, 15 µs with a rotation [console, T2]: the CPU writes a matrix and replays a recorded block, whatever the object's triangle count |
| RSP | each triangle's setup | every vertex's transform and lighting, every triangle's setup and clipping |
| RDP | 64 pillars 8.5 ms busy; 2.9 µs of setup per triangle that reaches it, whatever its size [console, T2] | the same |
| What runs out first in a large scene | the CPU | the RDP's busy time and the RSP's time before the RDP starts (section 2) |

The valley cost the CPU 1.3 to 2.3 ms a frame before its last art pass, its HUD, the Start menu's driver and the relic included, with 1,100 to 4,100 triangles handed to Tiny3D per view [console, valley]; with its effects on the CPU path (shadows, flames, fireflies, the panorama) it costs 1.71 to 4.87 ms, with 1,426 to 4,128 triangles per view [console, E2]. The same views on the CPU path would cost at least 9 µs of CPU per triangle facing the camera: 1,500 such triangles are 13.5 ms, the whole CPU budget of section 2 (arithmetic from the T2 figure; the valley was never drawn on the CPU path).

What Tiny3D does not do stays on the CPU path, in the same frame and the same Z-buffer: specular highlights and flat shading per face (Tiny3D lights per vertex, diffuse only: [MODELS.md](MODELS.md#7-the-light-bridge)), the shadow passes (for models too, from stand-ins: [MODELS.md](MODELS.md#15-shadows-of-models)), the floor, billboards, particles, the sky. The valley keeps there its relic, a smooth and specular mesh, and since E2 its shadows, the lanterns' flames, the fireflies and the sky's panorama.

## 2. The frame on three clocks

The rule from [RENDER_PATHS.md](RENDER_PATHS.md#3-budgeting-a-frame-on-three-clocks), measured on the console in T2:

- **the CPU's work at most 13.3 ms** (80 % of a 60 FPS frame), and
- **the RSP's time before the RDP gets its first command + the RDP's busy time at most 13.3 ms**,

both at the 99th percentile, with 0 frames shown late. The CPU runs a frame ahead of the RSP and the RDP (the frame queue), so its time does not add to theirs. The RSP's and the RDP's do, in part: libdragon holds a frame's RDP commands back until the RSP switches RDP buffers or runs a block with RDP commands of its own ([LIBDRAGON_FINDINGS.md](LIBDRAGON_FINDINGS.md), finding 11). Until then the RDP idles; afterwards the two work together. The **RSP span**, the time from the RSP starting a frame to finishing it, is on the console that sum to within 0.2 ms: the one number to watch beside the CPU's [console, T2].

**What that means for a scene drawn from a model.** A model's recorded blocks carry RDP commands of their own (a material block sets the RDP's mode and loads its texture), so the hold ends as soon as the first one runs. In the valley the span less the RDP's busy time, the RSP working alone, was 0.13 to 1.63 ms by view before its last art pass (section 7; computed from [console, valley]) and is 0.29 to 2.09 ms since, the CPU path's layers drawn after the pass adding RSP work the RDP does not overlap (the gate 10.65 − 8.56 = 2.09 ms; [RENDER_PATHS.md](RENDER_PATHS.md#the-worked-example-measured-the-shrine-valley) has every view) [console, E2]; the blocks measured 0.3 to 2.0 ms [console, E1 blocks], where T2's pillars drawn by Tiny3D took 2.3 to 2.7 ms. So in a large Tiny3D scene the span is mostly the RDP's busy time, and **the RDP is what you budget first**: screens of fill by class and 2.9 µs per triangle that reaches it. The engine's experimental hold release changes nothing here (the blocks' span the same to 0.01 ms with it on) [console, E1 blocks].

The RSP's own time shows when it transforms what nobody sees. Drawn whole, the art pass kept the RSP busy alone for 3.3 to 4.8 ms in every view, whatever the camera saw: all 8,112 vertices of the model were transformed in every frame [console, E1 art]. Skipping the parts outside the view (section 4) takes that off.

### Reading the clocks while you build

| Where | What it shows |
|---|---|
| Debug → Overlay (D-Up cycles the pages) | Profiler page: `CPU total` and its slots; Frame page: CPU average and maximum, frames shown late; RSP page: `RSP span ms` (the average and the longest of the last 32 frames), the RDP's `busy`, `pipe` and `tmem` ([RENDER_PATHS.md](RENDER_PATHS.md#reading-the-clocks)) |
| A line of your scene's own HUD | the valley's, below: FPS and the three clocks, with what was drawn |
| Log rows | `RSPSPAN`, `PROF_AVG`, `FT`, `RDP` ([PROFILING.md](PROFILING.md#csv-rows)); your scene's own rows (the valley's `VALLEY` and `VALLEY_FREE`, section 6) |
| In code | `engine_rsp_span()` (`engine/rsp_span.h`; debug builds, or `-DENGINE_RSP_SPAN=1` in a release build), `profiler_cpu_ms()` and `profiler_rdp_get()->busy_ms` (debug builds), `model_stats()` for what the module submitted (read the `_last` fields in update code: [MODELS.md](MODELS.md#11-parts-bounds-and-statistics)) |

The valley prints its clocks in the bottom line of its HUD (Settings → Debug Text):

```c src/scenes/valley_scene.c
        // The frame's three clocks (docs/RENDER_PATHS.md section 3); the RSP's
        // and the RDP's are measured in debug ROMs
        RspSpanStats span;
        engine_rsp_span(&span);
        snprintf(line, sizeof(line), "FPS %.0f  CPU %.1f  RSP %.1f  RDP %.1f ms", (double)hud_fps,
                 (double)profiler_cpu_ms(), (double)span.avg_us / 1000.0, (double)profiler_rdp_get()->busy_ms);
```

Three things to know before trusting a number:

- **Judge on the console.** ares's RDP costs nothing, so a scene the RDP limits looks fine there ([RENDER_PATHS.md](RENDER_PATHS.md#the-rule-of-thumb-for-60-fps)).
- **Wait out the first seconds after a reset.** For about 7.5 s the console runs 35 to 47 % slower (D32, [HARDWARE.md](HARDWARE.md#measured-on-the-analogue-3d)); the valley's measuring build waits 15 s.
- **Time with the RDP validator off.** It tears the Analogue 3D's picture while it runs (D18, [DEBUGGING.md](DEBUGGING.md#rdp-validator-rdp-check)); use it for a few frames to check the commands, then turn it off.

## 3. Authoring the scenery in Blender

The pipeline itself (Fast64 materials, the export script, the checker's rules, the unit scale) is [ASSET_PIPELINE.md](ASSET_PIPELINE.md) and [BLENDER_SETUP.md](BLENDER_SETUP.md). This section is what a large scene adds. The valley is made by a script, `assets/blender/valley_art.py`, which builds the whole scene in a batch run of Blender, writes its textures and its height field for walking, and is exported with the pipeline's script:

```sh
blender --background --factory-startup --python assets/blender/valley_art.py -- --save build/valley_art.blend
blender --background --factory-startup build/valley_art.blend --python tools/blender_model_export.py \
    -- --out assets/models/valley_art.glb --collection valley
```

(Fast64 installed and enabled, `BLENDER_USER_SCRIPTS` and `BLENDER_USER_CONFIG` set for a batch run: [BLENDER_SETUP.md](BLENDER_SETUP.md#batch-runs).) A script is not required: the same rules hold for a `.blend` made by hand.

### One model of many parts

A **part** is what the importer makes of one Blender object and one of its materials: an object with two materials is two parts, and both carry the object's name. `Model.parts` counts them, as do the `objects=` field of the build's `MODEL` row and [MODELS.md](MODELS.md#11-parts-bounds-and-statistics). (The row's `parts=` field is something else: the importer's 70-vertex loads. The valley has 68 parts in 178 loads [build].)

Make the scenery **one model of many parts**: one file, one `model_load()`, one table of parts, materials shared across all of them, and any subset of parts drawn with one matrix in one call (`model_draw_part_list()`). The valley's script names each part by kind and region:

```python assets/blender/valley_art.py
def build_parts():
    # A part per kind and region ("terrain_1l": the middle terrace's left third),
    # so that the game can skip what the camera does not see; pines and lanterns
    # also as a second, plainer level of detail ("pines_1l_lod1") for the distance
    class Parts(dict):
        def __missing__(self, name):
            self[name] = Part(name)
            return self[name]
    p = Parts()

    def band_of(y):
        return 0 if y < 33.7 else (1 if y < 59.7 else 2)

    def region(x, y):
        return "%d%s" % (band_of(y), "l" if x < -8 else ("r" if x > 8 else "c"))
```

So the terrain, the pines and the rocks are split into three bands up the valley (one per terrace) and three strips across it (left of −8 Blender units, the middle, right of +8); the walls of each terrace, each flight of stairs, the gate, the shrine and the ridges are an object each (a part per material); the lanterns an object per band [code].

### How large a part should be

A part is the grain of culling: a view skips whole parts, never a piece of one.

- **What a part costs:** a sphere test and a list entry on the CPU, a block replay on the RSP, and a block in the heap (one per part and one per material, about 680 bytes each in the example's small model [ares, T4]; the valley's own figure per block is not measured). The valley's 68 tests and the per-part draws cost the CPU 0.1 to 0.2 ms a frame, and drawing through 50 part blocks instead of one block of the whole model cost nothing measurable [console, E1 art2].
- **What a part saves:** everything in it when it is out of view. Culled by part, the ridges view (looking up the valley) went from 8.12 to 4.50 ms of span and the pines view from 8.51 to 6.15; the overlook, which sees the whole valley, gained nothing (14.33 → 14.30) [console, E1 art2].
- **So:** cut the scenery where views end. A part is culled by the sphere around its whole box, so a long part is drawn whenever any piece of it is in view: the valley's two ridges, 156 and 200 Blender units wide, are one part [code]. The valley's terrain regions measure from 16 to about 60 Blender units on a side. Whether a finer or a coarser grid would do better is not measured.

### Levels of detail as twins

A prop that is small far away gets a second, plainer version in the same file, named `<name>_lod1` (and up to `_lod3` for more levels): the valley's lanterns and pines. Give every part of the plainer version the object's name with the suffix, whatever its materials: the engine pairs the levels by that name (section 4).

```python assets/blender/valley_art.py
    for x, y, z in LANTERNS:
        L = p["lanterns_%d" % band_of(y)]
        L1 = p["lanterns_%d_lod1" % band_of(y)]
```

A pine is 64 triangles and its twin 16; a lantern 60 and 20 [code]. The scene draws one of the two by its distance (section 4). With culling on, the twins took the overlook from 14.30 to 11.08 ms of span and the mouth from 12.05 to 8.66; views that look at things close by gained little (the relic 9.26 → 9.25) [console, E1 art2]. Both levels are in the file and in the heap: the model's 6,846 triangles count both [build]. The engine's scenery switches the twins (section 4); separate models as the levels of a small prop are a LOD chain of an instance table ([MODELS.md](MODELS.md#14-lod-chains)).

### Light baked into vertex colours

Draw large scenery **unlit**, its light baked into the vertex colours (Fast64's `Col` attribute, [ASSET_PIPELINE.md](ASSET_PIPELINE.md#vertex-colours)):

- An unlit pass (`NULL` as the light) gives Tiny3D no light and a white ambient colour, so the vertex colours show as authored ([MODELS.md](MODELS.md#5-the-pass-and-its-options)): what Blender shows is what the console shows.
- Run-time light buys little and costs on the RSP: the sun against unlit +0.1 ms of span [console, E1 blocks]; four point lights took the RSP's time before the RDP's first command from 2.5 to 5.2 ms for 64 pillars [console, T2].
- Baked light has no count: the valley's dusk has an ambient, a low sun, a pool of light around each of its sixteen lanterns and soft shade under the pines and at the foot of the walls, all at no cost per frame.

The valley's script computes each corner's colour from its position and normal:

```python assets/blender/valley_art.py
AMBIENT = Vector((0.36, 0.35, 0.52))
SUN_DIR = Vector((-0.70, -0.32, 0.50)).normalized()         # low, from the front left of the mouth's view
SUN = Vector((1.00, 0.62, 0.40)) * 0.72
SKY = Vector((0.06, 0.07, 0.12))
LAMP = Vector((1.00, 0.56, 0.20))
```

```python assets/blender/valley_art.py
    light = AMBIENT + SKY * max(0.0, normal.z) + SUN * max(0.0, normal.dot(SUN_DIR))
    for lx, ly, lz in LANTERNS:
        d = Vector((lx, ly, lz + 1.3)) - pos
        dist = d.length
        if dist < 9.0:
            facing = max(0.25, normal.dot(d / max(dist, 1e-6)))
            light += LAMP * (1.35 * facing / (1.0 + (dist / 1.6) ** 2))
```

and writes it (the colour the corner is to show on screen before the texture, passed through `srgb_to_linear()`) into a face-corner colour attribute named `Col`, created after the mesh is welded:

```python assets/blender/valley_art.py
                c = baked_colour(pos, normals[li], tint, glow, part.name, pines)
                col.data[li].color = [srgb_to_linear(v) for v in c] + [1.0]
```

**Baked again with rays (E2).** The script's hand-made shade (under the pines, at the foot of the walls, where things meet the ground) is a stand-in for occlusion and shadows. Since E2 `assets/blender/valley_bake.py` bakes the valley a second time with the engine's tool, `tools/blender_bake_light.py` ([LIGHTING.md](LIGHTING.md#baking-light)): the same lights from the rig `assets/blender/valley_light.json`, with the sun's soft shadows, 24 occlusion rays per corner and the faces' tints (`Tint`, which the script writes beside `Col`). Two things a bake of a large scene must mind, both met in the valley: **levels of detail lie inside one another** (a pine and its plainer twin), so each level is baked with the other hidden (two passes); and **light changes only at vertices**, so a face that is one quad from under the ground to under a cap stone (the valley's walls, stairs, gate and shrine) is darkened whole by its buried corners: those keep the script's light, which grades them by height. The chain: `valley_art.py` → `valley_bake.py` → `blender_model_export.py` ([SHOWCASE2.md](SHOWCASE2.md), "The re-bake").

The price is one time of day. The valley's Environ → Valley Light = Sun lights the baked dusk again with a time of day's sun, which shows the hour but is not that hour's bake ([SHOWCASE2.md](SHOWCASE2.md)). Baked light for more than one hour is more sets of colours, which the valley does not have.

### Textures and TMEM

The valley has nine materials, eight of them with a 16-colour (CI4) texture the script draws; one (the ridges) is vertex colour alone [build]:

| Material | Texture | TMEM, as the checker counts it | Triangles (both levels) |
|---|---|---|---|
| `valley_grass`, `valley_stone` | 64×64 CI4 | 4,096 B | 1,484, 1,532 |
| `valley_wood` | 32×64 CI4 | 3,072 B | 258 |
| `valley_dirt`, `valley_paper`, `valley_pine`, `valley_roof` | 32×32 CI4 | 2,560 B | 132, 256, 2,304, 176 |
| `valley_bark` | 16×32 CI4 | 2,304 B | 576 |
| `valley_ridge` | none | 0 | 128 |

- **Textures cost uploads, not fill.** A textured, bilinear screen costs the RDP 1.80 ms, the same as a flat one [console, T2]. What costs is a texture loaded again: the scene draws its parts material by material, so each texture is uploaded once per frame (section 4). Blending (2.39 ms a screen), RDP anti-aliasing (2.48) and 2-cycle materials (2.52) are what make fill dear [console, T2]: the valley uses none of them by default.
- **CI4 keeps TMEM free.** A material's textures fit 4 KB of TMEM, 2 KB of texels once a palettised texture is in it ([ASSET_PIPELINE.md](ASSET_PIPELINE.md#textures)): a 64×64 CI4 texture fills those 2 KB exactly.
- **Keep texture coordinates near 0.** Tiny3D stores them as 16-bit numbers of 1/32 texel, so a coordinate must stay within ±1,024 texels of the image's origin (the checker's `uv-range` rule). A terrain that spans the scene repeats its texture many times: the valley's grass repeats every 8 Blender units and its path every 4, and the script subtracts 36 from the up-valley coordinate so that both run from −512 to +512 texels [code]:

```python assets/blender/valley_art.py
                pts = [(x0, y0, ground_z(x0, y0, 1)), (x1, y0, ground_z(x1, y0, 1)),
                       (x1, y1, ground_z(x1, y1, -1)), (x0, y1, ground_z(x0, y1, -1))]
                path = -2 <= x0 and x1 <= 2
                p["terrain_" + region((x0 + x1) / 2, (y0 + y1) / 2)].face(pts, "dirt" if path else "grass",
                                  uv=[(q[0] / (4.0 if path else 8.0), (q[1] - 36.0) / (4.0 if path else 8.0)) for q in pts], smooth=True)
```

### Shared edges between neighbouring pieces

Two faces that meet must agree on every vertex of their shared edge to the bit, after the importer rounds positions to whole engine units (Tiny3D's vertices are 16-bit integers: 1/64 of a Blender unit at the default scale). Where they do not, a gap about a pixel wide shows between them.

The valley had such gaps, seen on the console with RDP anti-aliasing off (commit `e7ac3dd`): each terrain quad computed the heights of its two edges 0.01 units inside itself, so that a point on a terrace's edge would take the terrace's level, and two rows of quads meeting on an edge could round to different heights. The fix computes a shared point from the same inputs on both sides: `side` says which terrace a point on an edge belongs to, and the unevenness goes by the exact point.

```python assets/blender/valley_art.py
def ground_z(x, y, side=0.0):
    """The terrain's height: the level of its terrace, the slopes, a little unevenness.
    `side` (-1 or +1) says which side of a terrace's edge the point belongs to when it
    lies on one; the unevenness always goes by the exact point, so two faces that
    share an edge get the same height along it (else hairline gaps show between them)."""
    ly = y + side * 0.01
    level = 0.0 if ly < 33.7 else (3.0 if ly < 59.7 else 6.0)
```

Each part is then welded, which merges the corners that now coincide (185 more in the valley after the fix, by the commit's count):

```python assets/blender/valley_art.py
        bm = bmesh.new()
        bm.from_mesh(me)
        bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=0.0005)
        bm.to_mesh(me)
        bm.free()
```

In a `.blend` made by hand the same holds: snap shared vertices, and Mesh → Clean Up → Merge by Distance before the export. Gaps between parts (two objects) are not welded by anything: their edges must meet exactly.

### Units, range and the camera's planes

**One Blender unit is 64 engine units** (`MODEL_SCALE`), and a vertex lies within ±32,767 engine units of the model's origin: ±512 Blender units ([ASSET_PIPELINE.md](ASSET_PIPELINE.md#3-units-and-axes)). The valley's box is x −6,400 to 6,400, y −128 to 2,562, z −7,936 to 1,792 engine units [build]. A larger world is several models, each around its own origin and drawn with its own matrix, or a smaller `MODEL_SCALE` (coarser steps).

**The camera's planes** follow the scene's size. The valley's, set in `on_init`:

```c src/scenes/valley_scene.c
    scene->camera.near_plane = 32.0f;
    scene->camera.far_plane  = 9000.0f; // the far ridge is 8,000 units from the mouth
    scene->camera.dirty = true;
```

The pass copies the camera's projection and scales Tiny3D's depth to the same planes, so the two paths share the Z-buffer ([RENDER_PATHS.md](RENDER_PATHS.md#5-mixing-the-paths-in-one-scene)). How much depth precision a far-to-near ratio of about 280 leaves is not measured.

### What the build checks

`tools/model_check.py` checks every model before and after the importer ([ASSET_PIPELINE.md](ASSET_PIPELINE.md#7-the-checkers-rules)), and a game's `<assets>/models/budget.json` holds it to a budget ([ASSET_PIPELINE.md](ASSET_PIPELINE.md#8-the-budget-file)). The demo's budget was written for the valley:

```json assets/models/budget.json
  "model": {
    "triangles": 8000,
    "materials": 12,
    "textures": 10,
    "tmem_bytes": 4096,
    "file_bytes": 524288,
    "cycle2_materials": 0,
    "translucent_materials": 0,
    "fog_materials": 0
  },
```

Writing the scene's limits there (no 2-cycle or translucent materials, the file under 512 KB) makes the build refuse an export that breaks the frame's budget before it reaches the console.

## 4. The scene, step by step

**What the engine does for you** (since T5a): the scenery, `model/model_scenery.h` ([MODELS.md](MODELS.md#12-scenery-one-large-model-drawn-by-part)), culls a large model part by part and switches its levels of detail, object by object, with hysteresis, and draws what is left in one call. The valley's code for its model is a load, a build with its switching distances, one draw a frame and a free: about a dozen lines of `src/scenes/valley_scene.c`. What the scenery does inside, the table and loop a game wrote by hand before T5a, is under "What happens inside" below.

### Switch Tiny3D on

A game that draws with Tiny3D sets `GAME_T3D := 1` in its `game.mk` and includes `model/model.h` ([EXTENDING.md](EXTENDING.md#draw-with-tiny3d-in-a-scene)). The demo builds without Tiny3D too, so its valley is compiled only with it: the whole file sits inside `#if ENGINE_T3D` (never `#ifdef`: the macro is always defined, [RENDER_PATHS.md](RENDER_PATHS.md#4-switching-tiny3d-on)).

### Load in `on_init`

```c src/scenes/valley_scene.c
    // The valley, by Tiny3D: a failed load leaves an empty model, and its
    // scenery empty, which draw nothing. The model is in world units: the
    // scenery's placement is the default, the identity
    valley = MODEL_EMPTY;
    scenery = MODEL_SCENERY_EMPTY;
    if (model_start()) {
        model_load(&valley, MODEL_PATH);
        model_scenery_build(&scenery, &valley, &MODEL_SCENERY_DEF(
            .rules = valley_lod_rules, .rule_count = ARRAY_LEN(valley_lod_rules),
            .hysteresis = VALLEY_LOD_HYSTERESIS));
    }
```

- `model_start()` starts Tiny3D (once per run) and the scene's matrix ring; it must run outside a recorded frame, and `on_init` is outside one.
- `model_load()` loads the file and every texture its materials name, and records one block per part and per material. A missing file leaves an empty model that draws nothing, with a log line ([MODELS.md](MODELS.md#3-loading-and-freeing)). Keep a heap margin of the file's size: Tiny3D's own loader asserts when it cannot allocate.
- `model_scenery_build()` makes the table the frame works from (next heading). The model is in world units with its origin at Blender's, so the scenery's placement is the default, the identity: a matrix of the scenery's own that never changes, and the part boxes are world boxes. A scenery placed elsewhere takes `.position`, `.rotation`, `.scale` in its `MODEL_SCENERY_DEF(...)`.

### The scenery: culling and levels of detail, built once

The switching distances are the game's: the valley's by object name, in Blender units from the camera (a pine region switches to its plainer twin at 26, a row of lanterns at 14, and since E2 the shrine's roof at 20: its near form has an underside, its far form is the plain roof of the first art pass, so the views from farther away, the overlook among them, draw no more triangles than before):

```c src/scenes/valley_scene.c
// Where a plainer twin takes over, in Blender units from the camera, by the
// object's name: a pine region's, a row of lanterns', the shrine's roof
static const ModelLodRule valley_lod_rules[] = {
    {.prefix = "pines",       .distance = {26.0f * UNIT}},
    {.prefix = "lanterns",    .distance = {14.0f * UNIT}},
    {.prefix = "shrine_roof", .distance = {ROOF_NEAR}},
};
```

A twin need not be plainer by count alone: it may leave out what cannot be seen from far away. The roof's near form adds 312 triangles (the undersides of both tiers, the eave boards and a collar between the tiers) that only a camera within 20 units can see.

An object no rule names switches at eight times its radius (`MODEL_SCENERY_DEF(.lod_ratio = ...)`, the CPU path's default: [LOD.md](LOD.md#the-metric)); the valley has no such object with a twin. What `model_scenery_build()` makes of the model, once:

- **A sphere per part**: the box's centre and half its diagonal, for `camera_sphere_visible()`. Each part is culled by its own sphere, at whichever level.
- **Ordered by material** (parts without one first, translucent parts after the opaque ones): a list built in this order changes material as seldom as possible, and `model_draw_part_list()` runs a material's block only when the material changes, so each texture is uploaded once per frame.
- **An object changes level as a whole.** The parts of a two-material object share its name (section 3): a pine region is a bark part and a foliage part, and its plainer twin two more, all named after the object. Every part of one object, at both levels, goes by one point, the centre of the box around its full level's parts, and one set of distances. Measured from each part's own centre, the two materials of one object would switch at different distances, and between the two a material would be drawn at both levels or at neither (the valley's defect before T4's sitting: [BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · T4").
- **Hysteresis**: an object goes to its plainer level past the switching distance plus 10 % and back below it less 10 % (`.hysteresis`, 0 to 0.5), so a walker standing at the switching distance does not see a pine region flip every frame:

```c src/scenes/valley_scene.c
// The switches' hysteresis: a walker at a switching distance does not see a
// pine region change level every frame. The views measured by the boot tour
// are camera cuts, which forget the levels (model_scenery_reset_levels()), so
// their rows are those of hysteresis 0
#ifndef VALLEY_LOD_HYSTERESIS
#define VALLEY_LOD_HYSTERESIS MODEL_LOD_DEFAULT_HYSTERESIS
#endif
```

- **The table is sized to the model** and lives on the heap (the valley's: 3,008 bytes for 68 parts and 9 objects with levels; or in memory of the game's, `MODEL_SCENERY_DEF(.memory = ...)`). A debug build logs what it found: `SCENERY,parts=68,opaque=68,translucent=0,objects=9,ruled=9,unpaired=0,skipped=0,suspect=0,bytes=3008` for the valley [ares, T5a]: `ruled` objects took a rule's distances; `unpaired` parts are named as a coarser level of an object without its full level (drawn always), `skipped` ones follow a missing level (never drawn); `suspect` parts have `_lod` and a digit in their name but are no level (a Blender duplicate's `pines_0l_lod1.001`, `foo_lod1x`, `tree_lod4`): each is an object of its own, drawn always beside its full level. Anything but 0 there is a naming mistake ([MODELS.md](MODELS.md#20-troubleshooting)).

### Per frame: choose, cull, draw in one call

```c src/scenes/valley_scene.c
// The Tiny3D pass: the parts this frame shows, chosen and drawn by the
// scenery, fogged by the scene's fog (on when Environ > Fog is)
static void valley_draw(Scene *scene) {
    (void)scene;
    const Camera *cam = scene_view_camera();
    const ModelPassOpts opts = MODEL_PASS_OPTS(
        .fog = true, .point_lights = false,
        .dither = opt_dither ? MODEL_DITHER_SQUARE : MODEL_DITHER_NONE,
        .antialias = opt_aa ? MODEL_AA_STANDARD : MODEL_AA_NONE);
    // Lit by the frame's sun (Valley Light = Sun), else the vertex colours as
    // baked; make VALLEY=1's light check reads back what the pass was given
    const LightConfig *light = opt_lit ? scene_view_light() : NULL;
    pass_light = light;
    if (!model_pass_begin_ex(cam, light, &opts)) return;
    scenery.lod = opt_lod;              // Settings > LOD
    scenery.cull = VALLEY_CULL;
    model_scenery_draw(&scenery, cam);
    model_pass_end();
    drawn_parts = scenery.stats.opaque + scenery.stats.translucent;
    drawn_triangles = (int)scenery.stats.triangles;
}
```

1. **One pass**, at the start of `on_draw`, with the frame's camera, `scene_view_camera()`. Each further pass in a frame costs 0.35 to 0.56 ms of CPU, most of it the CPU path's textures uploaded again after it [console, T2]. What the CPU path draws onto the scenery (shadows, flames, fireflies) comes later in the frame, in `on_post_draw`, after the scene's objects: the pass has written the depth they are tested against ("The CPU-path layer in the same frame", below).
2. **The options** are the scenery's fields, read by its next choice: `lod` (the game's Settings → LOD: off, every object at its full level), `cull` (`VALLEY_CULL` is a measuring switch, `-DVALLEY_CULL=0` draws every part: what the views cost uncut), and `bias` (distances times it: above 1 the plainer levels come nearer, a performance setting).
3. **`model_scenery_draw()`** chooses each object's level by its squared distance (no square root), from the level it had (the hysteresis), skips the parts `camera_sphere_visible()` leaves out, and draws the rest in the table's order with one `model_draw_part_list()` and the scenery's matrix. Against one draw per part it saves each part's matrix push and mode push and pop ([MODELS.md](MODELS.md#11-parts-bounds-and-statistics)). The model API cost nothing over the hand-written loop it replaced: the overlook 11.97 ms of span against 12.0 [console, valley]; nor did the scenery that replaced the scene's own table and loop: 1.28 to 2.30 ms of CPU per view against 1.27 to 2.30 ([BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · T5a and L1"; [MODELS.md](MODELS.md#19-costs)).
4. **The figures** for the HUD and the `VALLEY` rows: `scenery.stats` (parts listed, triangles handed to Tiny3D, parts culled, objects at each level).
5. **`model_pass_end()`**, which tells the CPU path's TMEM owner that Tiny3D changed TMEM.

**A camera cut** (a jump to another view, the valley's measured views) calls `model_scenery_reset_levels()`, so the new view's levels do not depend on the view before:

```c src/scenes/valley_scene.c
    model_scenery_reset_levels(&scenery);       // a cut: the view does not inherit the last one's levels
```

**Against the valley's hand-written loop.** The scenery measures an object from another point than the loop it replaced: the centre of the box around all its level-0 parts, where the loop took the centre of the object's first full part in material order. In the valley the two lie 19 to 40 units apart, straight up and down (the pines 25 to 40, of a switch at 1,664: at most 2.4 %; the lanterns 19, of 896: 2.1 %) [ares, T5a, a measuring build's `SCENERY_POINT` rows], so a camera within about 2.4 % of a switching distance can see the other level than the loop chose. The rule (the number of switch points the distance is above, with hysteresis 0) is the loop's, and in the eleven measured views the scenery hands Tiny3D the same parts and triangles as T4's console record above (section 7), 50/3,582 to 14/1,461, with the valley's hysteresis of 0.1 too, the views being cuts [ares, T5a]. Identical views, not an identical choice everywhere.

**Translucent parts** go into a list of their own, back to front by their spheres' centres: draw them with `model_scenery_draw_translucent()` in a pass after every opaque surface ([MODELS.md](MODELS.md#8-translucent-parts)). The valley has none.

### What happens inside

What the scenery does each frame, the loop a game wrote by hand before T5a (`src/model/model_scenery_pick.c`, a file of its own because it is a placed loop, `MODEL_HOT_LOOP`: a game without a scenery links none of it): the objects' levels first, then every part at its object's level that is in view.

```c src/model/model_scenery_pick.c
    for (int o = 0; o < t->objects; o++) {
        ModelSceneryObject *ob = &t->object[o];
        const int level = model_lod_choose(&ob->bands, &ob->at, &e, ob->level);
        ob->level = (uint8_t)level;
        stats->objects_at[level]++;
    }
```

```c src/model/model_scenery_pick.c
    for (int i = 0; i < t->parts; i++) {
        const ModelSceneryPart *p = &t->part[i];
        // A part of an object with levels is drawn at its object's level only;
        // a part drawn always has level 0 (NONE: never, a level after a gap)
        const int want = p->object == MODEL_SCENERY_ALWAYS ? 0 : t->object[p->object].level;
        if (p->level != want) continue;
        if (cull && !camera_sphere_visible(cam, &p->centre, p->radius)) {
            stats->culled++;
            continue;
        }
```

The table it reads (`src/model/model_select.h`), 24 bytes a part:

```c src/model/model_select.h
typedef struct {
    vec3_t   centre;                    // its sphere, from its box: what it is culled by
    float    radius;
    uint16_t part;                      // the model's part index
    uint16_t triangles;
    uint16_t object;                    // its object with levels, or MODEL_SCENERY_ALWAYS
    uint8_t  level;                     // its level in that object (MODEL_LOD_NONE: never drawn)
    uint8_t  translucent;
} ModelSceneryPart;
```

The objects with levels each hold their point (`at`), their switch points squared with the hysteresis (`ModelLodBands`) and this frame's level. Culling by hand without levels of detail, for a game with a rule of its own: [MODELS.md](MODELS.md#11-parts-bounds-and-statistics).

### The pass's options

| Option | The valley | Why, and what it costs |
|---|---|---|
| light | `NULL` (unlit) unless Environ → Valley Light = Sun | the light is baked (section 3); the sun would add 0.1 ms [console, E1 blocks], and Valley Light = Sun added 0.15 ms of span at the gate [console, E2]. A lit pass multiplies the baked colours by the light it is given: the scene gives it a light near white, not the hour's own dim one (`apply_time()` below; with the dusk's own light the scenery came out nearly black) |
| `.point_lights` | `false` | none at run time; each point light lengthens the RSP's time per vertex [console, T2] |
| `.fog` | `true` since E2: the scene's fog, on with Environ → Fog | the time of day's fog colour over a range stretched to the valley's length (below). Fog costs the RDP almost nothing: 1.81 ms a textured screen against 1.80 [console, T2], 1.86 against 1.86 by material class [console, M1]. Every valley material reads the vertex colour, not its alpha, so every one is fogged ([MATERIALS.md](MATERIALS.md#5-fog-and-the-blenders-two-cycles)) |
| `.dither` | `MODEL_DITHER_SQUARE` (Environ → Dither, on by default in the demo) | smooths the 16-bit picture's banding; +0.02 ms [console, E1 blocks]. The VI filter AA+Dedither removes this pattern ([DISPLAY.md](DISPLAY.md)) |
| `.antialias` | `MODEL_AA_NONE`, `MODEL_AA_STANDARD` from Environ → Anti-Alias | the culled valley's RDP time +43 to +51 % by view and its span +1.65 to +4.46 ms: every view still at 60 FPS without a late frame, but the overlook's span (15.54 ms) over the 13.3 ms rule and the relic's close view (13.13 ms) at its edge [console, E1 art2; the differences computed from its table]. Without it, edges are hard and the terrain's seams must be exact (section 3) |

The time of day sets the sky, the fog and the relic's light from the engine's presets, stretches the fog's range to the valley's size, and switches off what the valley does not use:

```c src/scenes/valley_scene.c
// The time of day: the engine's preset for the sky, the fog's colour, the sun
// and the relic's light. The presets' fog ranges are a courtyard's, a tenth of
// this valley's length: stretched (valley_calc.h), the far ridge goes into
// the sky's colour. No grade pass (1.6 ms of RDP)
static void apply_time(Scene *scene) {
    const AtmospherePreset *p = &atmosphere_presets[time_preset()];
    scene_apply_atmosphere(scene, p);
    grade_set(GRADE_OFF);
    atmosphere_set_fog_near(valley_fog_scaled(p->fog.near_distance));
    atmosphere_set_fog_far(valley_fog_scaled(p->fog.far_distance));
    atmosphere_set_fog_enabled(VALLEY_FX_ON(VALLEY_FX_FOG) && opt_fog);
    // The sun's direction. Valley Light = Sun: Lighting > Sun Dir lights the
    // scenery (the pass), the relic and casts the shadows. Baked: the
    // scenery's light is in its vertex colours and cannot turn, so the relic
    // and the shadows keep the bake's sun and Sun Dir is greyed (the presets
    // give no direction: the time of day sets the colours only)
    const float *sun = opt_lit ? settings_vec3(SETTING_SUN_DIR) : sun_toward;
    for (int i = 0; i < 3; i++) scene->lighting.direction[i] = sun[i];
    settings_set_disabled(SETTING_SUN_DIR, !opt_lit);
    valley_fx_set_sun(sun);
    valley_fx_set_shadows(&scene->lighting, opt_shadows, opt_shadow_dark);
    if (opt_lit) {
        // The pass multiplies the bake by this light (valley_calc.h, "Valley
        // Light = Sun"): the time of day's colours as tints, at a level that
        // keeps the bake's brightness. The relic, lit by the same light, matches
        float amb[3], col[3];
        valley_light_tint(p->lighting.ambient, amb);
        valley_light_tint(p->lighting.sun_color, col);
        for (int i = 0; i < 3; i++) {
            scene->lighting.ambient[i] = VALLEY_SUN_AMBIENT * amb[i];
            scene->lighting.sun_color[i] = col[i];
        }
        scene->lighting.sun_intensity = VALLEY_SUN_DIRECT;
    } else {
        // The scenery shows its baked dusk, which is brighter than the dusk
        // preset: lift what the CPU path draws (the relic) to match it
        scene->lighting.ambient[0] = 0.62f;
        scene->lighting.ambient[1] = 0.60f;
        scene->lighting.ambient[2] = 0.78f;
        scene->lighting.sun_intensity = 1.1f;
    }
    hud_changed = true;
}
```

**Fog over a large scene.** A preset's fog colour is matched to its sky (the bottom band, the fog and the background are one colour), its range to the courtyard it was made for. The valley keeps the colour and multiplies the range by `VALLEY_FOG_SCALE` (8, `src/scenes/valley_calc.h`): Dusk's 200 to 900 units become 1,600 to 7,200, so the gate and the lanterns stand clear, the shrine seen from the mouth (80 Blender units away) is two thirds fog, and the far ridge (131 units, 8,400 engine units) is the sky's colour. Keep the far end of the fog inside the camera's far plane (9,000 here): fog past it leaves geometry cut off unfogged at the plane. The sky panorama fades by the fog's far distance against a range of its own, set once in `on_init` with the same factor (`sky_haze_set_range()`, [SKY.md](SKY.md#fog-the-band-fades-into-the-horizon-colour)). The pass fogs the model by the scene's fog with the same fraction at the same depth as the CPU path ([MODELS.md](MODELS.md#6-the-fog-bridge)), so the relic, the flames and the fireflies fade as the scenery does; the shadows are not fogged, which is one reason they are drawn near the camera only. The CPU path's lighting of the relic is matched to the baked scenery by hand here: the unlit scenery does not follow the scene's light, the relic does; its sun comes from the direction the scenery was baked with (`sun_toward`), so the relic's shadow falls the way the baked light does. With Valley Light = Sun the pass lights the scenery with the scene's light, and the sun is Lighting → Sun Dir's for the scenery, the relic and the shadows alike; a baked light cannot turn, so Sun Dir is greyed while the light is the bake's. (Until the E2 review round the sun stayed the bake's in both modes, and Sun lit the scenery from where it was already lit: the switch looked like nothing.)

### Option rows shared with another scene

The game has one Start menu for all its scenes ([MENU_SYSTEM.md](MENU_SYSTEM.md#integration-in-this-engine)): a scene offers the rows it applies (its scope, `menu_driver_begin()`), and the rest are greyed while it runs. Two things go wrong with a row two scenes apply, and the valley met both with the Legacy scene's Fog and Shadows rows:

- **A default that is not this scene's.** Fog and Shadows start Off for the Legacy scene; the valley wants them On and Projected. Such a row is the valley's own while it runs: its own choice when it starts, the other scene's back when it ends.
- **A row the other scene greyed.** A row is greyed when the game greyed it (`settings_set_disabled()`) or the scope does not offer it, and offering does not clear the first: Legacy greys Fog whenever a preset other than Custom is chosen, and after a visit there the valley's Fog row was greyed and stuck (E2's first review). Every shared row is shown again when the valley starts and when it ends.

The scene lists the rows once, and two calls in `src/scenes/valley_rows.h` (pure, host-tested in `tests/host/test_valley.c`) do the rest:

```c src/scenes/valley_scene.c
static ValleyRow shared_rows[] = {
    {.id = SETTING_FOG,             .own = true,  .first = 1,                .mine = -1},   // On
    {.id = SETTING_SHADOWS,         .own = true,  .first = SHADOW_PROJECTED, .mine = -1},   // projected
    {.id = SETTING_PANORAMA,        .own = false, .mine = -1},
    {.id = SETTING_SHADOW_DARKNESS, .own = false, .mine = -1},
    {.id = SETTING_SUN_DIR,         .own = false, .mine = -1},
};
```

```c src/scenes/valley_scene.c
    menu_driver_begin(valley_options, ARRAY_LEN(valley_options));
    valley_rows_enter(shared_rows, SHARED_ROWS);
```

and `valley_rows_leave(shared_rows, SHARED_ROWS)` in `on_cleanup`, after `menu_driver_end()`. `valley_rows.h` lies in the demo's `src/scenes/` but uses only the engine's menu and settings modules (`ui/menu.h`, `ui/settings.h`): a game copies it for scenes of its own. `make VALLEY=1` checks the result at every start of the scene: a `VALLEY_MENU` row per row of the Lighting and Environ tabs as the player finds them, and `VALLEY_ROWS,offered=21,shown=20,sun_dir=grey,ok=1` (Sun Dir is greyed by the valley itself while its light is the bake's) [console, E2].

### The CPU-path layer in the same frame

The relic is an ordinary scene object with a mesh, loaded with `mesh_load()`:

```c src/scenes/valley_scene.c
    // The relic, by the CPU path
    mesh_textures_init(&relic_tex, NULL);
    const MeshLoadStatus st = mesh_load(&relic, RELIC_PATH, mesh_textures_resolve, &relic_tex);
    if (st != MESH_LOAD_OK) debugf("valley: the relic: %s\n", mesh_load_status_name(st));
    relic_object = scene_add_object(scene, &SCENE_OBJECT(
        .mesh = &relic, .position = to_engine(relic_at), .scale = {RELIC_SCALE, RELIC_SCALE, RELIC_SCALE}));
```

The engine draws it after `on_draw`, into the Z-buffer the Tiny3D pass wrote, so the shrine's posts hide it and it hides the wall behind it. The valley's frame:

| Step | Where | What |
|---|---|---|
| 1 | `scene_draw()` | the sky (the time of day's gradient and the valley's panorama) or the scene's background colour, then the Z clear |
| 2 | `on_draw` (`valley_draw`) | the Tiny3D pass: the parts in view, one call, fogged |
| 3 | after `on_draw` | the scene's objects: the relic, by the CPU path (its six textures uploaded after the pass, which reset the TMEM owner) |
| 4 | `scene_draw()` | the colour grade: off in the valley |
| 5 | `on_post_draw` (`valley_post_draw`) | the CPU path on the scenery (`src/scenes/valley_fx.c`): the shadows (Z read, no Z write, lifted off the ground; the relic, drawn before, hides its own), the lanterns' flames (animated billboards, `billboard_draw_at()`), the fireflies (`particle_draw()`, after every opaque surface); then the HUD's two panels and the Start menu |

The relic costs the CPU about 0.9 ms in the views that show it ([SHOWCASE2.md](SHOWCASE2.md), "The relic, and walking the valley"). What the effects of step 5 add, by view: section 7 and [SHOWCASE2.md](SHOWCASE2.md), "The last art pass". Step 5 comes after the colour grade: a scene with a grade on that draws 3-D work in its post-draw defers the grade and draws it itself after that work (`grade_set_deferred(true)`, [SKY.md](SKY.md#colour-grade)). The post-draw's own stack frame lies over the engine's drawing functions, whose pinned data are a few hundred bytes below it (`tools/hot_data.py`, the chains in `tools/hot_game.py`): it keeps nothing across a call (its frame is the ABI's least, 40 bytes), and what a drawing call needs comes from the effects' heap block (`valley_fx.h` says how).

**Shadows on Tiny3D scenery.** The scenery's triangles live in blocks the CPU cannot read, so what stands in it casts the shadow of a stand-in: the valley gives each lantern and the gate's two posts a `ShadowCaster` whose mesh is a **proxy** (a lantern's shaft, lamp and roof: 26 triangles, the two top faces that lie inside the piece above left out; a post's box: 12; built in `valley_fx.c` from the art script's measures, one mesh per kind shared by every caster, placed by one matrix moved per caster), sized for its blob by its `bound_radius`, and finds the ground under each once at init with the walker's height field (`heightfield_sample()`), as a `ShadowGround`. With Shadows = Projected, `shadow_draw_projected_at()` flattens the proxy along the sun onto the level plane at that height, which is right only where the ground there is level: so a caster may project only if its foot stands on ground within 8 degrees of level and the height field along its shadow (`heightfield_height()` at a third, two thirds and the whole of its length, when the sun changes) stays within 4 engine units of the foot, and its shadow lies those 4 units above the foot's level (ground that rises inside the tolerance cannot hide part of it; where the ground falls it hangs at most 8 units over it). The sun used for the projection is raised to 30 degrees at least, which caps a shadow at 1.7 times its caster's height. Of the casters that may, the eight nearest project, one that projected the frame before counted about 10 % nearer, so the choice holds while the camera moves; a projected caster is culled by its shadow's bounds (`shadow_draw_projected()` does), not by its foot, whose small sphere can be out of view while its shadow lies in front of the camera. Elsewhere, and with Shadows = Blob, `shadow_draw_blob_ground()` lays a round blob (`ShadowGroundConfig.sides = 8`) in the ground's plane. All between `shadow_begin()` and `shadow_end()` ([LIGHTING.md](LIGHTING.md#shadows-on-other-ground)); nothing moves. The relic, a CPU-path mesh, is projected onto the level plinth with its own matrix, or, in the blob mode, gets a blob on its pedestal's top. A limit of the projection: a shadow triangle with a corner behind the eye or past the screen's guard band is dropped whole (`shadow_draw_projected()`, which clips nothing), so with the eye standing in a long shadow (a gate post's, at a low sun) pieces of it near the eye are missing.

### Free in `on_cleanup`

```c src/scenes/valley_scene.c
    // The scenery (its table at once, its matrix later), then the model and
    // the module's ring: what frames still queued read goes back once the RDP
    // is past them (the module defers each)
    model_scenery_free(&scenery);
    model_free(&valley);
    model_release();
    mesh_cleanup(&relic);
    mesh_textures_free(&relic_tex);
```

Frames still queued draw the model after the scene has ended: `model_scenery_free()` (for its matrix), `model_free()` and `model_release()` hand their memory to `engine_call_after_rdp()`, which frees it once the RDP is past them. The scenery goes first: it points at its model. Section 6's scene-switch soak is the test that the heap comes back.

## 5. What the engine does not do yet

| A large scene needs | The engine today | How the valley does it |
|---|---|---|
| Culling and levels of detail for models | the scenery, `model_scenery.h` (T5a, [MODELS.md](MODELS.md#12-scenery-one-large-model-drawn-by-part)): culled by part, levels by object with hysteresis | the scenery (section 4) |
| Instance tables for models (many copies of one prop) | `model_instances.h` (T5a, [MODELS.md](MODELS.md#13-instance-tables-many-copies-of-small-models)): culled, levels by LOD chains, grouped by model, static instances with matrices of their own | every prop is geometry in the one model |
| Walking on the scenery, colliding with it | height fields and the walker (H1, [TERRAIN.md](TERRAIN.md)); colliders from a model's parts, boxes and spheres (T5b, [MODELS.md](MODELS.md#16-colliders-from-a-models-parts)); no collider of a model's triangles; a character with collision is Phase 5 | a height field generated with the model, the engine's walker (below) |
| Shadows from models | since T5b: blobs and projected proxies of models, shadows on other ground ([MODELS.md](MODELS.md#15-shadows-of-models), [LIGHTING.md](LIGHTING.md#shadows-on-other-ground)); a projection lies on the level of the ground under its caster | shade baked into the vertex colours; since E2 the lanterns and the gate's posts project proxies built in code where the ground under their shadow is level, round blobs on the height field elsewhere, and the relic's shadow on its plinth (section 4) |
| Sorting translucent models against each other | within one scenery or one instance table, back to front (T5a); between separate draws the game's | none in the valley |
| Skinned and animated models | Phase 5 | none |

Everything Phase 4 leaves for later, each with the rule a game follows until it is built: [RENDER_PATHS.md](RENDER_PATHS.md#what-is-not-built-and-the-rule-until-it-is).

**Walking on a height field** (the engine's since H1, [TERRAIN.md](TERRAIN.md)). The same script that makes the model writes `assets/terrain/valley.json`: the height a walker stands at on a grid of one Blender unit, from the function that shapes the terrain, with the stairs as ramps; the round things in the way (trunks, lanterns, posts, the pedestal, rocks) as the field's posts; and the walls too thin for the grid (the stairs' cheeks) as its boxes.

```python assets/blender/valley_art.py
def walk_z(x, y):
    """The height a walker stands at: the terrain, the stairs as ramps, their
    cheeks as walls, the shrine's plinth."""
    z = ground_z(x, y)
```

The build makes it `rom:/terrain/valley.hf`. The scene loads it into its collision world in `on_init`:

```c src/scenes/valley_scene.c
    const HeightFieldLoadStatus hs = heightfield_load(&ground, TERRAIN_PATH);
    ground_collider = collision_add_heightfield(&scene->collision, &ground, COLLISION_LAYER_ENV,
                                                COLLISION_LAYER_ALL, NULL);
```

and moves its camera's feet with the engine's walker, set as its own walking code was before H1 (only the slope along a step counts; a refused slope slides along x, then z; a slack, a step and a drop of 0.2 units; one push-out pass), so the walk is the same:

```c src/scenes/valley_scene.c
static const WalkerDef walker = WALKER_DEF(
    .radius = BODY_RADIUS, .height = BODY_HEIGHT, .step_height = STEP_SLACK, .max_slope = SLOPE_LIMIT,
    .slope_slack = STEP_SLACK, .max_drop = STEP_SLACK, .slide = WALKER_SLIDE_AXES,
    .steep = WALKER_STEEP_ALONG_STEP, .iterations = 1);
```

```c src/scenes/valley_scene.c
        WalkerResult r;
        walker_move(&walker, &scene->collision, feet, (sy * fwd + cy * side) * WALK_SPEED * speed,
                    (-cy * fwd + sy * side) * WALK_SPEED * speed, &r);
        feet = r.position;
```

The feet then stay one sample inside the field (`keep_in_walk_area()`, as the first walk's table did: the outermost ring of heights only shapes the cells beside it), and the eye eases toward `feet.y + EYE_HEIGHT`, so steps and stairs are taken smoothly. The field is 97 × 105 heights with 81 posts and 4 boxes: 22,128 bytes of heap while the scene runs (it was 20,888 bytes of static data as a table in the scene before H1). Regenerate the model and the field together and commit both: they describe one ground. This is a camera that walks, not a character: no body, no gravity, no physics. `make VALLEY=1` walks a fixed script after its views (`VALLEY_WALK` rows): two builds whose rows agree walk alike.

**The sky.** The valley shows the time of day's sky gradient and, since E2, a panorama of its own behind its ridges: distant dusk ranges made by a script (`assets/blender/valley_fx_assets.py`, plain Python, under the contract of [SKY.md](SKY.md#panorama-contract)), loaded with `skybox_load()` while Environ → Panorama is on, faded into the fog by a haze range stretched like the fog's. Up the valley its own ridges hide the band; down the valley (the overlook, the terrace looking back) it stands over the mouth's rim.

## 6. Measuring a scene unattended

Measure every view of a large scene on the console, the same way each time, without anyone holding the controller. The valley's measuring build, `make VALLEY=1` (`engine-debug-valley.z64`; `make T3D=1 VALLEY=1` before the demo built with Tiny3D by default), is the pattern.

**Boot into the scene in measuring mode.** `VALLEY=1` defines `ENGINE_VALLEY=1`; `src/main.c` then calls `valley_scene_boot_tour()` and switches to the valley at boot.

**A list of views**, each a camera position and a point to look at, in Blender's coordinates so they can be read off the `.blend`:

```c src/scenes/valley_scene.c
// The views in Blender's coordinates (x right, y up the valley, z up): where
// the camera stands and what it looks at
typedef struct { const char *name; float pos[3], at[3]; } View;
static const View views[] = {
    {"mouth",        { 0.0f, -7.0f,  2.4f}, { 0.0f, 34.0f,  5.0f}},
```

```c src/scenes/valley_scene.c
// Blender (x, y, z) to the engine's (x, z, -y), in engine units
static vec3_t to_engine(const float p[3]) {
    return (vec3_t){p[0] * UNIT, p[2] * UNIT, -p[1] * UNIT};
}
```

**Settle, then measure each view**: 15 s after the reset (D32), then per view 60 frames shown and 240 measured.

```c src/scenes/valley_scene.c
// The boot tour (make VALLEY=1)
#define SETTLE_S     15.0f              // the console runs slower for its first seconds (D32)
#define VIEW_SETTLE  60                 // frames a view is shown before it is measured
#define VIEW_MEASURE 240                // frames measured
```

```c src/scenes/valley_scene.c
// The boot tour: each view settled, measured, written as a VALLEY row and
// pictured; then the scripted walk
static void tour_update(Scene *scene) {
    if (elapsed < SETTLE_S) return;
    if (walk_part >= 0) {
        if (!walk_script_frame(scene)) return;
        debugf("VALLEY_WALK,END,%d,%.3f,%.3f,%.3f\n", walk_steps, (double)(eye.x / UNIT), (double)(-eye.z / UNIT),
               (double)(eye.y / UNIT));
        remote_screenshot("walk_end");
        debugf("VALLEY,END,%d\n", VIEW_COUNT);
        walk_part = -1;
        // Then the light check at the gate's view, and a Reset Scene
        light_step = 0;
        light_frames = 0;
        light_dir_was = settings_choice(SETTING_SUN_DIR);
        light_lit_was = settings_bool(SETTING_VALLEY_LIGHT);
        return;
    }
    if (light_step >= 0) {
        light_check(scene);
        return;
    }
    view_frames++;
    if (!measuring) {
        if (view_frames < VIEW_SETTLE) return;
        frametime_reset();
        measuring = true;
        view_frames = 0;
        return;
    }
    if (view_frames < VIEW_MEASURE) return;
    view_row("VALLEY", view, views[view].name);
    remote_screenshot(views[view].name);
    if (view + 1 < VIEW_COUNT) {
        show_view(scene, view + 1);
    } else {
        // The views are done: the scripted walk from the mouth
        debugf("VALLEY_WALK_HDR,step,x,y,eye_z\n");
        place_walker();
        walk_part = walk_part_step = walk_steps = 0;
        model_scenery_reset_levels(&scenery);
    }
}
```

The row, the same for the views and the light check (below):

```c src/scenes/valley_scene.c
static void view_row(const char *tag, int index, const char *name) {
    FrameTimeStats ft;
    frametime_get(&ft, engine_frame_budget_ms());
    RspSpanStats span;
    engine_rsp_span(&span);
    const ValleyFxStats *fs = valley_fx_stats();
    const ProfilerFrame *pf = profiler_get();
    debugf("%s,%d,%s,%.1f,%d,%.2f,%.2f,%.2f,%.2f,%.2f,%d,%d,%d,%d,%d,%u,%.0f,%.0f,%.0f,%.0f\n", tag, index, name,
           (double)ft.fps, ft.late, (double)ft.cpu_avg_ms, (double)ft.cpu_max_ms,
           (double)span.avg_us / 1000.0, (double)span.max_us / 1000.0, (double)profiler_rdp_get()->busy_ms,
           drawn_parts, drawn_triangles, fs->flames, fs->shadows, fs->fireflies, (unsigned)stats_get()->tex_uploads,
           (double)pf->avg_us[PROF_SKY], (double)fs->shadow_us, (double)fs->flame_us,
           (double)(pf->avg_us[PROF_PARTICLE_UPDATE] + pf->avg_us[PROF_PARTICLE_DRAW]));
    (void)tag; (void)index; (void)name; (void)ft; (void)fs; (void)pf;   // debugf is compiled out in release
}
```

- `frametime_reset()` starts the window; `frametime_get()` gives the FPS, the frames shown late and the CPU's average and maximum over it.
- `engine_rsp_span()`'s average and `profiler_rdp_get()`'s busy time are moving averages over about 32 frames; the span's maximum is the longest of the last 32 frames (`RSP_SPAN_RECENT`), not of the 240.
- `remote_screenshot()` sends the picture to the PC (debug builds on a SummerCart64; nothing elsewhere). It blocks for 0.1 to 0.2 s, so it comes after the window, never inside it ([DEBUGGING.md](DEBUGGING.md#remote-restart-and-pictures-from-the-console)).
- **After the walk, the menu's options are driven as a player would** (since the E2 review rounds; `light_check()`): Valley Light and Sun Dir set through the settings, each state at the gate's view, settled and measured as a view is, written as a `VALLEY_LIGHT` row with what the Tiny3D pass was given (a light or none, its direction, its ambient and sun as Tiny3D takes them, 0 to 255), the shadows' sun and whether the Sun Dir row is enabled, and a `VALLEY_LIGHT_VIEW` row in the `VALLEY` rows' columns; the picture after the window (the HUD names the state). `VALLEY_LIGHT,END,ok=1` when Baked gives the pass no light and greys Sun Dir and Sun gives it Sun Dir's direction with the row enabled. The last state puts back the values the check started from; then one Reset Scene. Every init writes the Lighting and Environ tabs as the player finds them (`VALLEY_MENU` rows) and a `VALLEY_ROWS` row that checks every offered row is enabled; the switch soak's end row carries the result (`rows=ok`). A self-check of options reads the menu model (`MenuItem.disabled`) and what the drawing code was handed, not the option's value: a row can be enabled and still do nothing.

**A header row at init** with what the run measures (`VALLEY_META`: parts, materials, triangles, the file's size, the options, the heap in use and the heap the scene took; `VALLEY_HDR`: the columns), and an end row (`VALLEY,END,13` since E2, which added two views after the eleven, so that the first eleven rows stay comparable; after the scripted walk the views are followed by: `VALLEY_WALK` rows, the walker's eye every 25 steps, which two builds compare), so that a log is complete or visibly not.

**A soak after the views**: once the tour is done, `src/main.c` switches through the demo's scenes with the valley between each two, three times round, and prints the heap at every stop:

```c src/main.c
static void valley_switch_soak(float dt) {
    static const GameScene order[] = {
        GAME_SCENE_LEGACY, GAME_SCENE_VALLEY, GAME_SCENE_SHOWCASE, GAME_SCENE_VALLEY,
        GAME_SCENE_VIEWER, GAME_SCENE_VALLEY,
    };
    static int step;
    static float held;
    const int total = VALLEY_SWITCH_ROUNDS * (int)ARRAY_LEN(order);
    if (step > total || !valley_scene_tour_done() || scene_manager_is_transitioning(&scene_mgr)) return;
    held += dt;
    if (held < VALLEY_SWITCH_HOLD_S) return;
    held = 0.0f;
    heap_stats_t hs;
    sys_get_heap_stats(&hs);
    debugf("VALLEY_SWITCH,%d,%s,heap=%d\n", step, scene_manager_current(&scene_mgr)->name, hs.used);
    if (step < total) debug_menu_set_item(DBG_ITEM_SCENE, order[step % ARRAY_LEN(order)]);
    else debugf("VALLEY_SWITCH,END,%d,rows=%s\n", total, valley_scene_rows_ok() ? "ok" : "greyed");
    step++;
}
```

When nothing leaks, a scene's heap figure repeats from one round to the next. The first round may differ by what comes once (the mixer's 4 KB ring, [LIBDRAGON_FINDINGS.md](LIBDRAGON_FINDINGS.md); a scene's first visit): compare the second round with the third. The run ends with `VALLEY_SWITCH,END,18`. On the console the valley's rounds 2 and 3 are equal to the byte at every stop, 1,143,640 bytes in use while the valley runs [console, T4: [BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · T4"].

While someone walks the valley, the scene logs where they are and what the frame costs there every two seconds (`VALLEY_FREE` rows): the way to find the worst place, which may not be one of the planned views.

**In a game of your own**, `make GAME=<dir> TOUR=1` gives a build in a folder of its own with `ENGINE_TOUR` defined as 1 (0 in every other build); read it with `#if ENGINE_TOUR`, as `examples/t3d/example_check.c` does. (`VALLEY` is the demo's own switch.) Run the ROM on the console in a chain with `tools/a3d_run.ps1` and compare a result only with runs of the same sitting, recording the console's firmware and overclock ([DEBUGGING.md](DEBUGGING.md#remote-restart-and-pictures-from-the-console), D41).

### The measuring build's switches

| Switch | What it does |
|---|---|
| `make VALLEY=1` | `engine-debug-valley.z64`: boots into the valley, measures its thirteen views (`VALLEY` rows and a picture each), walks the scripted walk (`VALLEY_WALK`), drives Valley Light and Sun Dir as a player would (`VALLEY_LIGHT`), then switches through the demo's scenes three times (`VALLEY_SWITCH`, ending `VALLEY_SWITCH,END,18,rows=ok`). Needs Tiny3D (the demo's default; `T3D=0` stops the build) |
| `make VALLEY=1 VALLEY_FX=<mask>` | the valley with only the effects in the mask compiled in: 1 fog, 2 the panorama, 4 the flames, 8 the fireflies, 16 the shadows, 32 the roof's underside; unset: all. Recorded in the options stamp (a change rebuilds) and printed by `VALLEY_META` (`fx=`, with the heap the effects took: `heap_fx`, `heap_pano`). An effect left out is off whatever the Start menu says, and its row is greyed |
| `-DVALLEY_CULL=0` (`CFLAGS` in `src/scenes/game.mk`, a clean build) | every part drawn uncut: what the views cost without culling |
| `-DVALLEY_LOD_HYSTERESIS=<h>` (the same way) | the levels' hysteresis (default `MODEL_LOD_DEFAULT_HYSTERESIS`, 0.1) |

The mask is a bit per effect in the scene's own header, and the code of an effect is compiled only when its bit is set:

```c src/scenes/valley_fx.h
#define VALLEY_FX_FOG        0x01   // the time of day's fog in the Tiny3D pass and on the CPU path
#define VALLEY_FX_PANORAMA   0x02   // the sky panorama
#define VALLEY_FX_FLAMES     0x04   // the lanterns' flames
#define VALLEY_FX_FIREFLIES  0x08   // the fireflies
#define VALLEY_FX_SHADOWS    0x10   // blob and projected shadows
#define VALLEY_FX_ROOF       0x20   // the roof's underside (its near form: the model's "shrine_roof")
#define VALLEY_FX_ALL        0x3F
#ifndef VALLEY_FX
#define VALLEY_FX VALLEY_FX_ALL
#endif
#define VALLEY_FX_ON(bit) ((VALLEY_FX & (bit)) != 0)
```

Each `VALLEY` row carries, beside the three clocks, what the effects drew and their own CPU clocks: `flames`, `shadows`, `fireflies` (alive), `uploads` (the CPU path's texture loads), `sky_us`, `shadow_us`, `flame_us`, `particle_us` (the `view_row()` above).

### How to budget an effect before building it

E2 put six effects into a scene whose heaviest view had 13.3 − 11.97 = 1.3 ms of RSP span to spare (it has 1.0 ms after them), and found each one's cost before it decided the next ([SHOWCASE2.md](SHOWCASE2.md), "What it costs"). The method, for any scene:

1. **A switch per effect, at compile time.** A bit of one mask, read by `#if` around the effect's code and data, so that a build without it draws the scene as it was before the effect. Check that the mask 0 measures what the scene before the stage did: in the valley `VALLEY_FX=0` measured what the tree before E2 did within 0.02 ms in every view [console, E2] (it is not equal in code: the roof became an object of its own in the model whatever the mask).
2. **A clock and a count per effect in the measuring rows**: its CPU time (a profiler slot, or a moving average of its own as `shadow_us` and `flame_us` are), and what it drew. A clock with nothing drawn shows the effect's floor: the valley's `flame_us` reads 13 to 16 µs and `shadow_us` 28 to 34 µs in views without a flame or a shadow, the culling of sixteen lanterns and eighteen casters [console, E2].
3. **One sitting, one chain**: the anchor (the tree before the stage), the ROM with everything, the mask 0, and one ROM per effect left out (or per group of effects that share the CPU path's layer: the valley's `VALLEY_FX=35` leaves out flames, fireflies and shadows together). Compare only within the sitting.
4. **Read each effect as the difference** of everything on against the ROM without it, per view and per clock, and set it against the budget's margin in the views where it shows: the panorama costs +0.22 to +0.28 ms of span in every view, the roof's underside +0.8 to +1.2 ms but only in the three views near the shrine, fog nothing measurable [console, E2] (section 7's table).
5. **Measure the form that ships.** The valley's shadows were measured as blobs, then changed to projected proxies after the owner's tour: the projection costs the gate +1.0 ms of CPU over eight blobs and +0.35 ms of span, measured in the sitting after the change [console, E2]. Each fix round was measured again in a sitting of its own.
6. **Look at the pictures** of every view on a TV: the sittings' pictures found what no number did (fireflies as stars 25 to 35 pixels across near the camera, Valley Light = Sun nearly black).

A game does the same with a define of its own passed from the make line in its `game.mk`, as the demo's passes `VALLEY_FX`:

```make src/scenes/game.mk
ifneq ($(VALLEY_FX),)
CFLAGS += -DVALLEY_FX=$(VALLEY_FX)
endif
```

and its measuring build `make GAME=<dir> TOUR=1` (`ENGINE_TOUR`). The Makefile's options stamp records the demo's `VALLEY_FX` but not a game's own define: after changing one, `make GAME=<dir> clean` before the build.

## 7. What the valley costs

**Per view, as the scene is** [console, E2] (`make VALLEY=1`, every effect on, anti-aliasing off, dithering on, baked light, Shadows = Projected, the HUD on; 240 frames each; every view 60.0 FPS with no frame shown late). The first eleven views are those of the table below, unchanged in name, camera and triangles; `eaves` and `fireflies` came with E2:

| View | CPU ms | RSP span ms (max) | RDP ms | Triangles |
|---|---|---|---|---|
| mouth | 3.70 | 10.47 (10.63) | 8.62 | 3,582 |
| gate | 4.87 | 10.65 (10.69) | 8.56 | 4,128 |
| lanterns | 2.98 | 7.03 (7.25) | 6.44 | 2,761 |
| stairs | 3.84 | 9.37 (10.15) | 7.79 | 4,112 |
| terrace_back | 3.76 | 8.04 (8.07) | 6.51 | 2,994 |
| pines | 2.10 | 6.71 (6.76) | 5.74 | 1,800 |
| shrine_ahead | 3.89 | 8.86 (9.15) | 8.30 | 2,306 |
| relic | 3.06 | 10.97 (11.89) | 10.68 | 2,370 |
| overlook | 2.67 | 12.27 (12.48) | 11.11 | 3,812 |
| ridges | 1.71 | 6.69 (6.75) | 6.40 | 1,426 |
| hillside | 2.06 | 5.67 (5.92) | 5.22 | 1,461 |
| eaves | 4.10 | 10.26 (10.30) | 9.39 | 2,327 |
| fireflies | 4.77 | 10.21 (10.38) | 8.36 | 4,087 |

Against the budget: the overlook's span, the tightest figure, is 12.27 / 13.3 = 92 % of a 60 FPS frame's 13.3 ms (1.0 ms left) and 12.27 / 26.7 = 46 % of a 30 FPS frame's 26.7 ms; the gate's CPU, the dearest, 4.87 / 13.3 = 37 %. What each effect added. The rows come from three sittings, each a difference against a ROM of its own sitting: they are not to be added to the table above, nor to each other across sittings.

| Addition | CPU | RSP span and RDP | Where | Sitting |
|---|---|---|---|---|
| Fog (the Tiny3D pass and the CPU path's layers) | +0.03 to +0.10 ms | nothing measurable | every view | [console, E2 first sitting]: everything on against a ROM without the one thing |
| The panorama | `sky_us` 183 → 232–297 µs | +0.22 to +0.28 ms | every view (the overlook 12.00 → 12.26 ms) | the same |
| The roof's underside (the near form, +312 triangles within 20 units) | none | +0.8 to +1.2 ms (relic 9.86 → 10.95, eaves 8.91 → 10.14, shrine_ahead 7.99 → 8.76) | the three views near the shrine | the same |
| Flames (one animated sheet, an upload a frame) | about 148 µs a flame (590 µs for four) | with fireflies and blobs +0.0 to +0.4 ms | lanterns within 16 units | the same |
| Fireflies (at most 32, one sheet; the stars of then) | 250–630 µs for 11–29 alive | the same | near the path | the same |
| Shadows as blobs (eight squares, the first form) | 39 µs a blob (310 µs for eight) | the same | lanterns and posts within 24 units | the same |
| Shadows projected (the form that ships) | at the gate CPU 3.89 → 5.02 ms (`shadow_us` 311 → 1,429) | +0.35 ms at the gate (10.38 → 10.73) | where the ground is level, the nearest eight | [console, E2 `7ff29a6`] |
| Valley Light = Sun instead of the bake (the gate) | 4.87 → 4.57 to 4.90 ms by Sun Dir | 10.66 → 10.59 to 10.81 ms | the lit pass | [console, E2]: the mode switched in one ROM |

In the final tree's rows the gate's eight projected shadows read `shadow_us` 1,307 µs and the relic's 524 µs, the fireflies (soft points now) `particle_us` 240 to 609 µs where some are alive (`docs/benchmarks/2026-12-06-p4-e2-valley-debug-a3d.txt`) [console, E2].

**Per view, before the last art pass** [console, valley] (`make T3D=1 VALLEY=1`; anti-aliasing off, dithering on, baked light, the HUD on; 240 frames each). "Parts" and "triangles" are what the scene handed Tiny3D after culling and the choice of level; Tiny3D then drops the triangles that face away or lie off screen, so fewer reach the RDP. The last column is computed from the two before it: the time the RSP works before the RDP has the frame (section 2).

| View | FPS | Late | CPU ms | CPU max ms | Span ms | RDP ms | Parts | Triangles | Span − RDP ms |
|---|---|---|---|---|---|---|---|---|---|
| mouth | 60.0 | 0 | 2.32 | 4.90 | 9.88 | 8.34 | 50 | 3,582 | 1.54 |
| gate | 60.0 | 0 | 2.29 | 5.22 | 9.69 | 8.06 | 49 | 4,128 | 1.63 |
| lanterns | 60.0 | 0 | 1.41 | 4.37 | 6.48 | 6.05 | 28 | 2,761 | 0.43 |
| stairs | 60.0 | 0 | 2.26 | 5.21 | 8.79 | 7.50 | 41 | 4,112 | 1.29 |
| terrace_back | 60.0 | 0 | 1.41 | 4.40 | 7.20 | 6.12 | 29 | 2,994 | 1.08 |
| pines | 60.0 | 0 | 1.37 | 4.34 | 6.40 | 5.50 | 16 | 1,800 | 0.90 |
| shrine_ahead | 60.0 | 0 | 2.17 | 5.13 | 7.46 | 7.23 | 20 | 1,994 | 0.23 |
| relic | 60.0 | 0 | 2.10 | 4.95 | 9.47 | 9.32 | 16 | 2,058 | 0.15 |
| overlook | 60.0 | 0 | 2.29 | 5.24 | 11.97 | 10.87 | 48 | 3,812 | 1.10 |
| ridges | 60.0 | 0 | 1.33 | 4.27 | 6.15 | 6.02 | 10 | 1,114 | 0.13 |
| hillside | 60.0 | 0 | 1.36 | 4.33 | 5.37 | 4.97 | 15 | 1,511 | 0.40 |

The table is the run before the level-of-detail choice went by one point per object (section 4). With it the hillside view draws 14 parts and 1,461 triangles at 5.34 ms of span; the other ten views are the same to 0.05 ms [console, T4].

**Memory and size:**

| Item | Amount | Source |
|---|---|---|
| Heap the scene takes at init | 271,096 bytes: the model's file, its 77 blocks (68 parts, 9 materials) and part table, its eight textures, the module's matrix ring and camera matrices, the relic and its six textures | `VALLEY_META,heap_scene=` [console, valley] |
| ... of it the model's file | 194,068 bytes | [build], `VALLEY_META,file=` |
| ... the matrix ring and camera matrices | 26,112 bytes (`MODEL_RING_DEPTH` × (`MODEL_FRAME_MATRICES` + 2 × `MODEL_PASSES_PER_FRAME`) × 64 at the defaults) | [code] (`model_stats()`'s `heap_bytes`); the same on the console in T1 |
| ... the rest: part table, blocks, textures, the relic | 50,916 bytes, not split further: not measured | the three rows above, subtracted |
| Since T5a: the scenery's table on the heap | 3,008 bytes (68 parts, 9 objects with levels), and its 64-byte matrix in place of the scene's own: the scene takes 274,112 bytes at init in ares, where the T4 build took 3,016 fewer; the static `Part` table the scene had (about 4 KB of static RAM) is gone | `SCENERY,bytes=`, `VALLEY_META,heap_scene=` [ares, T5a] |
| Heap in use while the valley runs | 1,060,104 bytes before E2, of the demo's budget of 1,572,864 bytes (1,536 KB); since E2 1,251,296 bytes at each of the switch soak's stops (1,168,896 just before it), and the demo's heap budget figure, the peak of the tour's `TOUR_HEAP` rows, is the valley's stop: 1,264,024 bytes of the 1,572,864 | `VALLEY_META,heap=` [console, valley]; `VALLEY_SWITCH` and `TOUR_HEAP` rows [console, E2] |
| The module's code and data | 8.9 KB of code (`-Os`) and 0.2 KB of data | [link, T4] |
| Tiny3D's RSP programs and data, the module and Tiny3D linked | +32 KB of static RAM, +16 KB of ROM in the demo's release build | [link, T1] |
| The demo's static RAM with Tiny3D, the module, the valley's code and its height table (a table in the code until H1, which moved it to the heap as a height field: 20.9 KB less static data) | 988 of the 1,024 KB budget in the demo's default release build since E2 (1,004 KB with the whole module linked, `T3D_KEEP=1`), with about 2.2 KB (2,232 bytes) of code room before the next 16 KB step (the code before the model block is padded to a fixed I-cache colour: [SHOWCASE2.md](SHOWCASE2.md#memory)), which would take the demo to 1,004 KB and the keep twin to 1,020 KB; 972 KB at V1 (980 KB with `T3D_KEEP=1`), against 868 KB for the demo without Tiny3D (`T3D=0`); at `ea624ff` and `067c068` the release build with `T3D=1 T3D_KEEP=1` held 964 KB, unchanged by T5a (the module's scenery, instance tables and chains, 11.6 KB of code, against the valley's static table and the sections' pads) | `tools/rom_budget.py` in CI; [BENCHMARKS.md](BENCHMARKS.md) "Phase 4 · V1", "Phase 4 · E2" |
| The demo's ROM with them, the valley's model and textures included | 976 KB since E2; 944 KB at V1, against 688 KB without Tiny3D (`T3D=0`); 896 KB (672 KB without) before T5a, 912 KB since T5a (the lantern model for Bench = T3D's instance steps, and the module's code) | the same |
| The height field for walking (H1) | 22,128 bytes of heap while the scene runs: 20,370 of heights, 1,620 of posts, 96 of boxes, the header; before H1 the same as a table in the scene, 20,888 bytes of read-only data | `VALLEY_META`'s `terrain_bytes` |
| Since E2: the roof's near form | the model's file 194,068 → 203,929 bytes (203,937 after the re-bake: [SHOWCASE2.md](SHOWCASE2.md#the-re-bake)) (7,326 triangles in 71 parts: the near roof's 480 triangles, the far roof's 168 moved out of the shrine), the scenery's table 3,216 bytes (71 parts, 10 objects with levels) | `VALLEY_META,file=`, `SCENERY,bytes=` [ares, E2] |
| Since E2: the effects | the panorama 41,328 bytes (its 1280 × 64 CI4 image and a palette ring) while Environ → Panorama is on; the effects' heap block 14,824 bytes as the scene ships (the shadows' two proxies with their geometry, the flame and firefly sheets, the shared billboard quad, the emitters, the per-visit arrays; 6,696 bytes at the stage's first commit, before the proxies); in one build tree (`e98a713`) the valley held 1,236,152 bytes while it ran with every effect on and 1,179,912 with `VALLEY_FX=0` [console, E2 first sitting]; the 1,251,296 of the row above is the final tree's, with the proxies the later rounds added | `VALLEY_META`'s `heap_pano`, `heap_fx` [ares, E2]; `VALLEY_SWITCH` rows ([SHOWCASE2.md](SHOWCASE2.md#memory)) |

**Rules of thumb, each from a measurement:**

1. **Budget the RDP first.** In a scene drawn from model blocks the span is the RDP's busy time plus 0.1 to 1.6 ms [console, valley], 0.29 to 2.09 ms with the CPU path's layers over the scenery [console, E2]; the CPU is at 1.3 to 2.3 ms for the scenery and the relic [console, valley], 1.7 to 4.9 ms with the CPU path's effects [console, E2].
2. **Price each effect with a ROM that leaves it out** (section 6, "How to budget an effect before building it"): in the valley the CPU path's layers moved the CPU and barely the span, geometry and full-width layers moved the span [console, E2].
3. **Cull by region.** A view that looks at part of the scene loses up to half its span (the ridges view 8.12 → 4.50 ms); one that sees everything loses nothing [console, E1 art2]. Culling 68 parts costs the CPU 0.1 to 0.2 ms [console, E1 art2].
4. **Give what is far a plainer twin.** The views that see far gain most (the overlook 14.30 → 11.08 ms, the mouth 12.05 → 8.66) [console, E1 art2].
5. **Skip what is not seen, even when it would not reach the RDP.** Tiny3D transforms every vertex it is given: drawn whole, the RSP alone took 3.3 to 4.8 ms of every frame for 8,112 vertices [console, E1 art].
6. **Bake light.** Unlit and sun-lit differ by 0.1 ms [console, E1 blocks]; four point lights double the RSP's time before the RDP starts [console, T2].
7. **Dither freely; anti-alias only with margin.** Dithering +0.02 ms [console, E1 blocks]; anti-aliasing adds about half to the RDP's time (+50 % on T2's pillars, +43 to +51 % in the culled valley) [console, T2; E1 art2].
8. **One pass.** Each further pass costs 0.35 to 0.56 ms of CPU [console, T2].
9. **Use the API.** `model_draw_part_list()` costs what a hand-written loop over recorded blocks did (the overlook 11.97 against 12.0 ms) [console, valley].
10. **The file is most of the heap**: 194,068 of the 271,096 bytes the valley takes [console, valley; build].

## 8. Limits and pitfalls

- **70 vertices per Tiny3D vertex load.** The importer cuts a model to fit; geometry you build in C is drawn in loads of at most 70 vertices (`T3D_VERTEX_CACHE_SIZE`, [RENDER_PATHS.md](RENDER_PATHS.md#the-modules-api-srcmodelmodelh)).
- **A matrix that changes per frame comes from `model_frame_matrix()`**, never a static matrix rewritten each frame: the RSP reads it frames after you wrote it ([RENDER_PATHS.md](RENDER_PATHS.md#per-frame-matrices-the-ring)). A matrix that never changes, like the valley's, comes from `model_matrix_alloc()`.
- **A loop of objects takes its matrices in one call**, `model_frame_matrices(n)`: taken one by one, each can cost 3 to 8 µs more, depending on where the linker put the module's code ([RENDER_PATHS.md](RENDER_PATHS.md#per-frame-matrices-the-ring)) [console, T4]. The valley draws with one matrix and is not touched by it.
- **Nothing is freed while the RDP may still read it.** `model_free()`, `model_matrix_free()` and `model_release()` defer through `engine_call_after_rdp()`; free your own blocks and vertices the same way. While a frame records at most `ENGINE_AFTER_RDP_PER_FRAME` (32) such calls are kept: free in cleanup code ([CONFIG.md](CONFIG.md#engine-core-srcengine)).
- **The TMEM owner is reset after the pass** (`model_pass_end()` calls `tmem_invalidate()`): every CPU-path texture after the pass is uploaded again, about 100 µs of CPU each with what it evicts (measured in Phase 3 S6: [TEXTURES.md](TEXTURES.md#tmem-residency)). Keep the CPU-path layer's textures few, as the valley does: its relic's six, one flame sheet and one firefly sheet, 0 to 5 uploads a frame by view [console, E2] ([SHOWCASE2.md](SHOWCASE2.md#what-it-costs)).
- **Fog is the scene's.** A fogged pass fogs every material by the scene's `FogConfig`; set its range for the scene's size, and draw a material that reads its vertex alpha in a pass with `.fog = false` ([MODELS.md](MODELS.md#6-the-fog-bridge)).
- **Translucent parts** blend without Z writes, after every opaque surface; a scenery orders its own back to front (`model_scenery_draw_translucent()`), separate draws are ordered by the game; in a part list they come last ([MODELS.md](MODELS.md#8-translucent-parts)). A screen of blended fill costs the RDP 2.39 ms against 1.80 [console, T2].
- **The RDP validator** checks the pass's commands (`make GAME=examples/t3d TOUR=1` runs it over a Tiny3D scene with fog and a point light); time a scene with it off (D18).
- **Static RAM headroom.** The budget is 1,024 KB; the demo with Tiny3D and the valley uses 988 since E2, with about 2.2 KB (2,232 bytes) of code room in the release build before static RAM takes its next step, 16 KB at once: 988 → 1,004 KB, and the keep twin (`T3D_KEEP=1`) 1,004 → 1,020 KB (section 7). A large table in a scene's code counts there (the valley's 20 KB height table did until H1 made it a file loaded to the heap).
- **Positions** are 16-bit: ±32,767 engine units from the model's origin (section 3). **Texture coordinates** within ±1,024 texels (section 3).
- **Point lights on Tiny3D** are clamped to ±8,191 units from the camera per view axis and a size of 4,096 units; the sun's colour × intensity to 1 per channel ([MODELS.md](MODELS.md#7-the-light-bridge)). In a large scene, bake distant lights.
- **The near plane:** Tiny3D clips there with clamped depth, the CPU path rejects a triangle behind it; keep where the two paths meet away from the near plane ([RENDER_PATHS.md](RENDER_PATHS.md#6-matching-the-look)).
- **From Tiny3D's importer** ([TINY3D_FINDINGS.md](TINY3D_FINDINGS.md)): it finds textures by name across the whole assets folder (I5: the checker refuses two files of one name); it orders objects by name with an unstable sort (I10: look parts up by name, never by a fixed index); its header totals are 16-bit and wrap for very large models, which the runtime does not read (I12). Tiny3D's loader asserts on a file it cannot allocate (R6), and Tiny3D's asserts stay in release builds (R5).
- **The parts of a multi-material object share a name** (section 3): `model_part_find()` returns the first; tell them apart by `model_part_material()`, and name every part of an object (at every level) after it: the scenery switches them together, by one point and one set of distances (section 4).
- **`model_part_name()` points into the file**: do not keep the string past `model_free()`.
- **Depth precision** at the valley's planes (32 and 9,000) is not measured.

## 9. Before you call a view done

- [ ] On the console, after the 15 s settle: 60.0 FPS and 0 frames shown late over 240 frames.
- [ ] CPU work and RSP span under 13.3 ms at the 99th percentile, the rule of RENDER_PATHS.md section 3, not only on average. The valley's rows give averages and maxima; a measurement window of the span (`rsp_span_window_attach()`, `rsp_span_window_get()`'s `p99_us`, `engine/rsp_span.h`, debug builds) gives its percentile.
- [ ] The worst place found by walking, not only the planned views (`VALLEY_FREE`-style rows).
- [ ] `model_stats()`: `refused` and `unended` 0; `passes_last` 1 (or the few you planned).
- [ ] The `SCENERY` row: every part in the table, the objects with levels you meant (`objects=`, `ruled=`), no `unpaired` or `skipped` part you did not mean; each part is culled by a sphere that holds it.
- [ ] No hairline gaps with anti-aliasing off; no part popping in at the level-of-detail distance more than you accept.
- [ ] The RDP validator on for a few frames: no error. Then timed with it off.
- [ ] Reset Soak 0 bytes, and a scene-switch soak whose heap repeats from its second round on.
- [ ] Heap in use while the scene runs under the game's budget, with a margin for the largest model file to load.
- [ ] A picture of every view looked at on a TV, not only the numbers.
- [ ] Each effect priced by a ROM that leaves it out, in the same sitting as the ROM with everything (section 6).
- [ ] Every Start menu row the scene applies enabled at each of its starts, after a visit to every other scene too (`VALLEY_ROWS`-style rows; section 4, "Option rows shared with another scene").
- [ ] Results compared only within one sitting, with the firmware and overclock written down.

## Source files

| File | Purpose |
|---|---|
| [src/scenes/valley_scene.c](../src/scenes/valley_scene.c) | the worked example: the scenery with its switching distances, the per-frame draw, the relic, the walking camera, the time of day and Valley Light, the measured tour |
| [src/scenes/valley_fx.c](../src/scenes/valley_fx.c), [valley_fx.h](../src/scenes/valley_fx.h) | its effects on the CPU path (the panorama, the flames, the fireflies, the shadows and their proxies) and the `VALLEY_FX` mask |
| [src/scenes/valley_calc.h](../src/scenes/valley_calc.h), [valley_rows.h](../src/scenes/valley_rows.h) | its pure parts: where the lanterns and posts stand (checked against the height field), the fog's stretch, the flames' place and pace, Valley Light = Sun's tint, the projected shadows' sun and reach; the Start menu rows it shares with the Legacy scene (host-tested, [tests/host/test_valley.c](../tests/host/test_valley.c)) |
| [assets/blender/valley_bake.py](../assets/blender/valley_bake.py), [valley_light.json](../assets/blender/valley_light.json) | the re-bake of the valley's vertex colours with the engine's tool, and its light rig ([LIGHTING.md](LIGHTING.md#baking-light)) |
| [assets/blender/valley_fx_assets.py](../assets/blender/valley_fx_assets.py) | the panorama and the flame and firefly sheets (plain Python) |
| [assets/terrain/valley.json](../assets/terrain/valley.json) | the valley's height field for walking, generated with the model ([TERRAIN.md](TERRAIN.md)) |
| [assets/blender/valley_art.py](../assets/blender/valley_art.py) | the valley in Blender: parts by kind and region, twins, baked light, textures, the height field |
| [assets/models/budget.json](../assets/models/budget.json) | the demo's model budget |
| [src/main.c](../src/main.c) | the boot into the valley (the demo's home scene in a build with Tiny3D, `GAME_SCENE_HOME`), and with `make VALLEY=1` the measured views first and the scene-switch soak |
| [src/model/model.h](../src/model/model.h) | the module's API ([MODELS.md](MODELS.md)); how it works inside: [TINY3D_INTEGRATION.md](TINY3D_INTEGRATION.md#how-the-module-works-inside) |

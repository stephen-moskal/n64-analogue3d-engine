# Large Scenes on Tiny3D: Building One That Holds 60 FPS

A large scene is scenery of many thousands of triangles that the camera moves through: a valley, a town, a cave. On the engine's CPU path the CPU runs out first (64 simple objects fill a 60 FPS frame); Tiny3D, the optional second render path, moves the vertex work to the RSP and leaves the CPU nearly idle, so a large scene is limited by the RDP's time and the RSP's instead. This guide shows how to build such a scene, from Blender to a measured frame on the console, with the demo's **shrine valley** as the worked example: one model of 6,846 triangles in 68 parts, drawn by `src/scenes/valley_scene.c`, every one of its eleven views at 60 FPS on the Analogue 3D.

It is a how-to. The valley's history, from blocks to the finished scene, with every measurement in the order it was taken, is [SHOWCASE2.md](SHOWCASE2.md); the raw figures are [BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · E1". Read first: [GETTING_STARTED.md](GETTING_STARTED.md) (a game of your own), [RENDER_PATHS.md](RENDER_PATHS.md) sections 3 to 5 (the two paths, the three clocks, switching Tiny3D on, mixing the paths) and [MODELS.md](MODELS.md) (the model API).

Every figure carries its source. All console figures are from the Analogue 3D on 3Dos 1.7.0 with the Unleashed+ overclock, debug builds ([BENCHMARKS.md](BENCHMARKS.md) explains why a result is compared only within its sitting):

| Tag | Where it comes from |
|---|---|
| [console, T2] | [BENCHMARKS.md](BENCHMARKS.md) "Phase 4 · T2": Bench = T3D, the cost table of [RENDER_PATHS.md](RENDER_PATHS.md#3-budgeting-a-frame-on-three-clocks) |
| [console, E1 blocks] | BENCHMARKS.md "Phase 4 · E1", the first table: the valley as 1,776 triangles of blocks, drawn whole (`docs/benchmarks/2026-12-05-p4-e1-valley-blocks-*`) |
| [console, E1 art] | the same section, "The first art pass": 5,528 textured triangles drawn whole (`...-valley-art-dither{,-aa}-...`) |
| [console, E1 art2] | the same section, "Culling by object and two levels of detail": 68 parts, culled and with levels of detail, in the measuring game before the model API (`...-valley-art2-*`) |
| [console, valley] | the same section, "The valley as a scene of the demo, on the model API": `make T3D=1 VALLEY=1`, the scene as it is in the tree (`docs/benchmarks/2026-12-05-p4-e1-valley-demo-scene-a3d.txt`) |
| [build] | the `MODEL` and `MODEL_MAT` rows `make T3D=1` prints for `valley_art.glb` (at commit `067c068`) |
| [code] | read from the code: `src/scenes/valley_scene.c`, `assets/blender/valley_art.py`, `src/model/` |
| [link, T1], [link, T4] | the linker output of those stages ([RENDER_PATHS.md](RENDER_PATHS.md) section 1, [MODELS.md](MODELS.md) section 13) |

**Contents:** [1. Why Tiny3D for large scenery](#1-why-tiny3d-for-large-scenery) · [2. The frame on three clocks](#2-the-frame-on-three-clocks) · [3. Authoring the scenery in Blender](#3-authoring-the-scenery-in-blender) · [4. The scene, step by step](#4-the-scene-step-by-step) · [5. What the engine does not do yet](#5-what-the-engine-does-not-do-yet) · [6. Measuring a scene unattended](#6-measuring-a-scene-unattended) · [7. What the valley costs](#7-what-the-valley-costs) · [8. Limits and pitfalls](#8-limits-and-pitfalls) · [9. Before you call a view done](#9-before-you-call-a-view-done)

---

## 1. Why Tiny3D for large scenery

| | CPU path (`src/render/`) | Tiny3D (`src/model/`) |
|---|---|---|
| CPU per object | 213 µs for the benchmark's pillar (flat shaded): about 9 µs per triangle that faces the camera [console, T2] | 4.4 µs with a matrix that never changes, 7.5 µs with a scale-and-position matrix built each frame, 15 µs with a rotation [console, T2]: the CPU writes a matrix and replays a recorded block, whatever the object's triangle count |
| RSP | each triangle's setup | every vertex's transform and lighting, every triangle's setup and clipping |
| RDP | 64 pillars 8.5 ms busy; 2.9 µs of setup per triangle that reaches it, whatever its size [console, T2] | the same |
| What runs out first in a large scene | the CPU | the RDP's busy time and the RSP's time before the RDP starts (section 2) |

The valley costs the CPU 1.3 to 2.3 ms a frame, its HUD, the Start menu's driver and the relic included, with 1,100 to 4,100 triangles handed to Tiny3D per view [console, valley]. The same views on the CPU path would cost at least 9 µs of CPU per triangle facing the camera: 1,500 such triangles are 13.5 ms, the whole CPU budget of section 2 (arithmetic from the T2 figure; the valley was never drawn on the CPU path).

What Tiny3D does not do stays on the CPU path, in the same frame and the same Z-buffer: specular highlights and flat shading per face (Tiny3D lights per vertex, diffuse only: [MODELS.md](MODELS.md#7-the-light-bridge)), projected shadows, the floor, billboards, particles, the sky. The valley keeps one object there, the relic, a smooth and specular mesh.

## 2. The frame on three clocks

The rule from [RENDER_PATHS.md](RENDER_PATHS.md#3-budgeting-a-frame-on-three-clocks), measured on the console in T2:

- **the CPU's work at most 13.3 ms** (80 % of a 60 FPS frame), and
- **the RSP's time before the RDP gets its first command + the RDP's busy time at most 13.3 ms**,

both at the 99th percentile, with 0 frames shown late. The CPU runs a frame ahead of the RSP and the RDP (the frame queue), so its time does not add to theirs. The RSP's and the RDP's do, in part: libdragon holds a frame's RDP commands back until the RSP switches RDP buffers or runs a block with RDP commands of its own ([LIBDRAGON_FINDINGS.md](LIBDRAGON_FINDINGS.md), finding 11). Until then the RDP idles; afterwards the two work together. The **RSP span**, the time from the RSP starting a frame to finishing it, is on the console that sum to within 0.2 ms: the one number to watch beside the CPU's [console, T2].

**What that means for a scene drawn from a model.** A model's recorded blocks carry RDP commands of their own (a material block sets the RDP's mode and loads its texture), so the hold ends as soon as the first one runs. In the valley the span less the RDP's busy time, the RSP working alone, is 0.13 to 1.63 ms by view (section 7; computed from [console, valley]); the blocks measured 0.3 to 2.0 ms [console, E1 blocks], where T2's pillars drawn by Tiny3D took 2.3 to 2.7 ms. So in a large Tiny3D scene the span is mostly the RDP's busy time, and **the RDP is what you budget first**: screens of fill by class and 2.9 µs per triangle that reaches it. The engine's experimental hold release changes nothing here (the blocks' span the same to 0.01 ms with it on) [console, E1 blocks].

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

The pipeline itself (Fast64 materials, the export script, the checker's rules, the unit scale) is [ASSET_PIPELINE.md](ASSET_PIPELINE.md) and [BLENDER_SETUP.md](BLENDER_SETUP.md). This section is what a large scene adds. The valley is made by a script, `assets/blender/valley_art.py`, which builds the whole scene in a batch run of Blender, writes its textures and the walking table, and is exported with the pipeline's script:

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

A prop that is small far away gets a second, plainer version in the same file, named `<name>_lod1`: the valley's lanterns and pines.

```python assets/blender/valley_art.py
    for x, y, z in LANTERNS:
        L = p["lanterns_%d" % band_of(y)]
        L1 = p["lanterns_%d_lod1" % band_of(y)]
```

A pine is 64 triangles and its twin 16; a lantern 60 and 20 [code]. The scene draws one of the two by its distance (section 4). With culling on, the twins took the overlook from 14.30 to 11.08 ms of span and the mouth from 12.05 to 8.66; views that look at things close by gained little (the relic 9.26 → 9.25) [console, E1 art2]. Both levels are in the file and in the heap: the model's 6,846 triangles count both [build]. The engine has no levels of detail for models yet (T5a); the CPU path's LOD chains ([LOD.md](LOD.md)) are for meshes.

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

The valley's code for its model is a table of parts and one loop: about sixty lines of `src/scenes/valley_scene.c`.

### Switch Tiny3D on

A game that draws with Tiny3D sets `GAME_T3D := 1` in its `game.mk` and includes `model/model.h` ([EXTENDING.md](EXTENDING.md#draw-with-tiny3d-in-a-scene)). The demo builds without Tiny3D too, so its valley is compiled only with it: the whole file sits inside `#if ENGINE_T3D` (never `#ifdef`: the macro is always defined, [RENDER_PATHS.md](RENDER_PATHS.md#4-switching-tiny3d-on)).

### Load in `on_init`

```c src/scenes/valley_scene.c
    // The valley, by Tiny3D: a failed load leaves an empty model, which draws nothing
    valley = MODEL_EMPTY;
    valley_matrix = NULL;
    part_count = 0;
    if (model_start()) {
        model_load(&valley, MODEL_PATH);
        valley_matrix = model_matrix_alloc();       // the identity
        parts_build();
    }
```

- `model_start()` starts Tiny3D (once per run) and the scene's matrix ring; it must run outside a recorded frame, and `on_init` is outside one.
- `model_load()` loads the file and every texture its materials name, and records one block per part and per material. A missing file leaves an empty model that draws nothing, with a log line ([MODELS.md](MODELS.md#3-loading-and-freeing)). Keep a heap margin of the file's size: Tiny3D's own loader asserts when it cannot allocate.
- The model is in world units with its origin at Blender's, so it is drawn with the identity, a matrix of its own that never changes (`model_matrix_alloc()` returns the identity). Its part boxes are then world boxes. A model drawn with another matrix takes its parts' world boxes from `model_box_transform()`.

### Build the part table once

The frame needs, per part: a sphere to cull with, its triangle count for the HUD, and whether it is a plainer twin and of what. The valley builds that table once, after the load:

```c src/scenes/valley_scene.c
// A part of the model as the frame sees it; the table is ordered by material
typedef struct {
    vec3_t   centre;                    // of its box: with the radius, the sphere it is culled by
    vec3_t   level_at;                  // where its object's distance is measured: one point for all its parts
    float    radius;
    float    lod_distance;              // 0: no twin, always this one
    uint16_t part;                      // the model's part index
    uint16_t triangles;
    uint8_t  lod;                       // 1: the plainer twin
} Part;
```

```c src/scenes/valley_scene.c
// The frame's table from the loaded model: every part with its sphere, in
// material order (model_draw_part_list() then sets each material once), and
// "<name>" paired with "<name>_lod1"
static void parts_build(void) {
    part_count = 0;
    for (int m = -1; m < valley.materials; m++) {
        for (int i = 0; i < valley.parts && part_count < MAX_PARTS; i++) {
            if (model_part_material(&valley, i) != m) continue;
            ModelBox box;
            model_part_bounds(&valley, i, &box);
            Part *p = &parts[part_count++];
            const float dx = (box.max[0] - box.min[0]) * 0.5f, dy = (box.max[1] - box.min[1]) * 0.5f,
                        dz = (box.max[2] - box.min[2]) * 0.5f;
            p->centre = (vec3_t){box.min[0] + dx, box.min[1] + dy, box.min[2] + dz};
            p->radius = sqrtf(dx * dx + dy * dy + dz * dz);
            p->level_at = p->centre;
            p->lod_distance = 0.0f;
            p->part = (uint16_t)i;
            p->triangles = (uint16_t)model_part_triangles(&valley, i);
            p->lod = ends_with(model_part_name(&valley, i), LOD_SUFFIX);
        }
    }
    if (part_count < valley.parts)
        debugf("valley: %d of the model's %d parts fit the table (MAX_PARTS)\n", part_count, valley.parts);
    // An object with twins changes level as a whole: each of its parts (one
    // per material, at both levels: the importer gives them all the object's
    // name) goes by one point, the centre of the object's first fuller part,
    // and one distance. Measured from each part's own centre, the materials
    // of one pine would change at different distances, and between the two
    // one of them would be drawn twice or not at all
    for (int i = 0; i < part_count; i++) {
        const char *name = model_part_name(&valley, parts[i].part);
        const size_t base = strlen(name) - (parts[i].lod ? strlen(LOD_SUFFIX) : 0);
        int first = -1;
        bool twin = false;
        for (int j = 0; j < part_count; j++) {
            const char *other = model_part_name(&valley, parts[j].part);
            const size_t obase = strlen(other) - (parts[j].lod ? strlen(LOD_SUFFIX) : 0);
            if (obase != base || strncmp(name, other, base) != 0) continue;
            if (!parts[j].lod && first < 0) first = j;
            if (parts[j].lod != parts[i].lod) twin = true;
        }
        if (!twin || first < 0) continue;
        parts[i].lod_distance = (strncmp(name, "pines", 5) == 0 ? LOD_PINES : LOD_LANTERNS) * UNIT;
        parts[i].level_at = parts[first].centre;
    }
}
```

- **Ordered by material** (the outer loop runs from −1, parts without a material, to the last material): a list built in this order changes material as seldom as possible, and `model_draw_part_list()` runs a material's block only when the material changes, so each texture is uploaded once per frame.
- **A sphere per part**: the box's centre and half its diagonal, for `camera_sphere_visible()`. Each part is culled by its own sphere, at either level.
- **An object changes level as a whole.** The parts of a two-material object share its name (section 3): a pine region is a bark part and a foliage part, and its plainer twin two more, all named after the object. The second loop gives every part of one object, at both levels, the same point to measure the distance from (`level_at`, the centre of the object's first fuller part) and the same distance. Measured from each part's own centre, the two materials of one object would switch at different distances, and between the two a material would be drawn at both levels or at neither. The switching distances are the game's: the valley's are defines in Blender units.

```c src/scenes/valley_scene.c
// Where a plainer twin takes over, in Blender units from the camera
#define LOD_PINES    26.0f
#define LOD_LANTERNS 14.0f
#define LOD_SUFFIX   "_lod1"
```

- **The table is the scene's** (`MAX_PARTS`, 96): a model with more parts is logged and the rest never drawn. Size it to your model.

### Per frame: choose, cull, draw in one call

```c src/scenes/valley_scene.c
// The Tiny3D pass: the parts this frame shows, in the table's (material) order
static void valley_draw(Scene *scene) {
    (void)scene;
    const Camera *cam = scene_view_camera();
    const ModelPassOpts opts = MODEL_PASS_OPTS(
        .fog = false, .point_lights = false,
        .dither = opt_dither ? MODEL_DITHER_SQUARE : MODEL_DITHER_NONE,
        .antialias = opt_aa ? MODEL_AA_STANDARD : MODEL_AA_NONE);
    if (!model_pass_begin_ex(cam, opt_lit ? scene_view_light() : NULL, &opts)) return;
    int n = 0, triangles = 0;
    for (int i = 0; i < part_count; i++) {
        const Part *p = &parts[i];
        bool far = false;
        if (p->lod_distance > 0.0f && opt_lod) {
            const float dx = p->level_at.x - cam->position.x, dy = p->level_at.y - cam->position.y,
                        dz = p->level_at.z - cam->position.z;
            far = dx * dx + dy * dy + dz * dz > p->lod_distance * p->lod_distance;
        }
        if (far != (p->lod != 0)) continue;                  // the other twin's turn
        if (VALLEY_CULL && !camera_sphere_visible(cam, &p->centre, p->radius)) continue;
        draw_list[n++] = p->part;
        triangles += p->triangles;
    }
    model_draw_part_list(&valley, draw_list, n, valley_matrix);
    model_pass_end();
    drawn_parts = n;
    drawn_triangles = triangles;
}
```

1. **One pass**, at the start of `on_draw`, with the frame's camera, `scene_view_camera()`. Each further pass in a frame costs 0.35 to 0.56 ms of CPU, most of it the CPU path's textures uploaded again after it [console, T2].
2. **The level of detail** by the squared distance from the camera to the object's point (`level_at`): no square root, and a part with no twin (`lod_distance` 0) is always the full one. The engine's LOD selection for meshes adds hysteresis, so that a camera at the switching distance does not flip levels every frame ([LOD.md](LOD.md#selection)); the valley's choice has none.
3. **Culling** with the engine camera's frustum test, `camera_sphere_visible()`. `VALLEY_CULL` is a measuring switch (`-DVALLEY_CULL=0` draws every part: what the views cost uncut).
4. **One `model_draw_part_list()`** with every part left, in the table's order, and one matrix. Against one draw per part it saves each part's matrix push and mode push and pop ([MODELS.md](MODELS.md#11-parts-bounds-and-statistics)). The engine's API costs nothing over the hand-written loop it replaced: the overlook 11.97 ms of span against 12.0 [console, valley].
5. **`model_pass_end()`**, which tells the CPU path's TMEM owner that Tiny3D changed TMEM.

A scene with translucent parts lists them last, or draws them with `model_draw_translucent()` after every opaque surface: a translucent material turns Z writes off until the list's call ends ([MODELS.md](MODELS.md#8-translucent-parts)). The valley has none.

### The pass's options

| Option | The valley | Why, and what it costs |
|---|---|---|
| light | `NULL` (unlit) unless Environ → Valley Light = Sun | the light is baked (section 3); the sun would add 0.1 ms [console, E1 blocks] |
| `.point_lights` | `false` | none at run time; each point light lengthens the RSP's time per vertex [console, T2] |
| `.fog` | `false` | the engine's atmosphere presets set fog for a courtyard, a tenth of the valley's length (below). Fog costs the RDP almost nothing: 1.81 ms a textured screen against 1.80 [console, T2] |
| `.dither` | `MODEL_DITHER_SQUARE` (Environ → Dither, on by default in the demo) | smooths the 16-bit picture's banding; +0.02 ms [console, E1 blocks]. The VI filter AA+Dedither removes this pattern ([DISPLAY.md](DISPLAY.md)) |
| `.antialias` | `MODEL_AA_NONE`, `MODEL_AA_STANDARD` from Environ → Anti-Alias | the culled valley's RDP time +43 to +51 % by view and its span +1.65 to +4.46 ms: every view still at 60 FPS without a late frame, but the overlook's span (15.54 ms) over the 13.3 ms rule and the relic's close view (13.13 ms) at its edge [console, E1 art2; the differences computed from its table]. Without it, edges are hard and the terrain's seams must be exact (section 3) |

The time of day sets the sky and the relic's light from the engine's presets, and switches off what the valley does not use:

```c src/scenes/valley_scene.c
// The time of day: the engine's preset for the sky, the sun and the relic's
// light. No grade pass (1.6 ms of RDP) and no fog: the presets' fog ranges
// are a courtyard's, a tenth of this valley's length
static void apply_time(Scene *scene) {
    scene_apply_atmosphere(scene, &atmosphere_presets[time_preset()]);
    grade_set(GRADE_OFF);
    atmosphere_set_fog_enabled(false);
    if (!opt_lit) {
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

A scene of your own that wants fog sets a `FogConfig` whose range fits its size ([LIGHTING.md](LIGHTING.md#atmosphere-fog-and-the-sky)); the pass fogs the model by the scene's fog with the same fraction at the same depth as the CPU path ([MODELS.md](MODELS.md#6-the-fog-bridge)). The CPU path's lighting of the relic is matched to the baked scenery by hand here: the unlit scenery does not follow the scene's light, the relic does.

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
| 1 | `scene_draw()` | the sky (the time of day's gradient) or the scene's background colour, then the Z clear |
| 2 | `on_draw` (`valley_draw`) | the Tiny3D pass: the parts in view, one call |
| 3 | after `on_draw` | the scene's objects: the relic, by the CPU path (its six textures uploaded after the pass, which reset the TMEM owner) |
| 4 | `scene_draw()` | the colour grade: off in the valley |
| 5 | `on_post_draw` | the HUD's two panels, then the Start menu |

The relic costs the CPU about 0.9 ms in the views that show it ([SHOWCASE2.md](SHOWCASE2.md), "The relic, and walking the valley").

### Free in `on_cleanup`

```c src/scenes/valley_scene.c
    // The model, its matrix and the module's ring go back once the RDP is
    // past the frames that draw them (the module defers each)
    model_free(&valley);
    model_matrix_free(valley_matrix);
    valley_matrix = NULL;
    model_release();
    part_count = 0;
    mesh_cleanup(&relic);
    mesh_textures_free(&relic_tex);
```

Frames still queued draw the model after the scene has ended: `model_free()`, `model_matrix_free()` and `model_release()` hand their memory to `engine_call_after_rdp()`, which frees it once the RDP is past them. Section 6's scene-switch soak is the test that the heap comes back.

## 5. What the engine does not do yet

| A large scene needs | The engine today | How the valley does it |
|---|---|---|
| Culling and levels of detail for models | not yet: T5a ([ROADMAP_v2.md](ROADMAP_v2.md) §8) | the scene's part table and loop (section 4) |
| Instance tables for models (many copies of one prop) | not yet: T5a; `model_draw_objects()` draws a scene's model objects, all or none, without culling ([MODELS.md](MODELS.md#10-scene-objects)) | every prop is geometry in the one model |
| Walking on the scenery, colliding with it | no terrain collision; colliders from models are T5b, a character with collision Phase 5 | a height table generated with the model (below) |
| Shadows from models | not yet: T5b | shade baked into the vertex colours |
| Sorting translucent models against each other | not yet: T5a | none in the valley |
| Skinned and animated models | Phase 5 | none |

**Walking on a height table.** The same script that makes the model writes `src/scenes/valley_ground.inc`: the height a walker stands at on a grid of one Blender unit, from the function that shapes the terrain, with the stairs as ramps; the round things in the way (trunks, lanterns, posts, the pedestal, rocks) as circles; and the walls too thin for the grid (the stairs' cheeks) as boxes.

```python assets/blender/valley_art.py
def walk_z(x, y):
    """The height a walker stands at: the terrain, the stairs as ramps, their
    cheeks as walls, the shrine's plinth."""
    z = ground_z(x, y)
```

The scene reads the table bilinearly:

```c src/scenes/valley_scene.c
// The ground's height under a point, engine units (between the table's samples: bilinear)
static float ground_at(float ex, float ez) {
    float gx = ex / UNIT - GROUND_X0, gy = -ez / UNIT - GROUND_Y0;
    if (gx < 0.0f) gx = 0.0f;
    if (gy < 0.0f) gy = 0.0f;
    if (gx > GROUND_W - 1.001f) gx = GROUND_W - 1.001f;
    if (gy > GROUND_H - 1.001f) gy = GROUND_H - 1.001f;
    const int ix = (int)gx, iy = (int)gy;
    const float fx = gx - ix, fy = gy - iy;
    const float a = ground_height[iy][ix] + (ground_height[iy][ix + 1] - ground_height[iy][ix]) * fx;
    const float b = ground_height[iy + 1][ix] + (ground_height[iy + 1][ix + 1] - ground_height[iy + 1][ix]) * fx;
    return a + (b - a) * fy;
}
```

`walk_step()` then refuses a step steeper than `SLOPE_LIMIT` (sliding along the slope where one axis is free), pushes the walker out of each circle and out of each box by its nearest face, and keeps it inside the table. The table is 97 × 105 heights, 20,370 bytes of read-only data, beside 81 circles and 4 boxes [code]. Regenerate the model and the table together and commit both: they describe one ground. This is a camera that walks, not a character: no body, no gravity, no physics, and none of it is engine code.

**The sky.** The valley shows the time of day's sky gradient behind its ridges; the engine's sky panorama ([SKY.md](SKY.md)) is not loaded there.

## 6. Measuring a scene unattended

Measure every view of a large scene on the console, the same way each time, without anyone holding the controller. The valley's measuring build, `make T3D=1 VALLEY=1` (`engine-debug-valley-t3d.z64`), is the pattern.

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
// The boot tour (make T3D=1 VALLEY=1)
#define SETTLE_S     15.0f              // the console runs slower for its first seconds (D32)
#define VIEW_SETTLE  60                 // frames a view is shown before it is measured
#define VIEW_MEASURE 240                // frames measured
```

```c src/scenes/valley_scene.c
// The boot tour: each view settled, measured, written as a VALLEY row and pictured
static void tour_update(Scene *scene) {
    if (elapsed < SETTLE_S) return;
    view_frames++;
    if (!measuring) {
        if (view_frames < VIEW_SETTLE) return;
        frametime_reset();
        measuring = true;
        view_frames = 0;
        return;
    }
    if (view_frames < VIEW_MEASURE) return;

    FrameTimeStats ft;
    frametime_get(&ft, engine_frame_budget_ms());
    RspSpanStats span;
    engine_rsp_span(&span);
    debugf("VALLEY,%d,%s,%.1f,%d,%.2f,%.2f,%.2f,%.2f,%.2f,%d,%d\n", view, views[view].name,
           (double)ft.fps, ft.late, (double)ft.cpu_avg_ms, (double)ft.cpu_max_ms,
           (double)span.avg_us / 1000.0, (double)span.max_us / 1000.0, (double)profiler_rdp_get()->busy_ms,
           drawn_parts, drawn_triangles);
    (void)ft;                           // debugf is compiled out in release
    remote_screenshot(views[view].name);
    if (view + 1 < VIEW_COUNT) {
        show_view(scene, view + 1);
    } else {
        debugf("VALLEY,END,%d\n", VIEW_COUNT);
        tour_done = true;
        mode = MODE_ROUND;
        show_view(scene, 0);
    }
}
```

- `frametime_reset()` starts the window; `frametime_get()` gives the FPS, the frames shown late and the CPU's average and maximum over it.
- `engine_rsp_span()`'s average and `profiler_rdp_get()`'s busy time are moving averages over about 32 frames; the span's maximum is the longest of the last 32 frames (`RSP_SPAN_RECENT`), not of the 240.
- `remote_screenshot()` sends the picture to the PC (debug builds on a SummerCart64; nothing elsewhere). It blocks for 0.1 to 0.2 s, so it comes after the window, never inside it ([DEBUGGING.md](DEBUGGING.md#remote-restart-and-pictures-from-the-console)).

**A header row at init** with what the run measures (`VALLEY_META`: parts, materials, triangles, the file's size, the options, the heap in use and the heap the scene took; `VALLEY_HDR`: the columns), and an end row (`VALLEY,END,11`), so that a log is complete or visibly not.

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
    else debugf("VALLEY_SWITCH,END,%d\n", total);
    step++;
}
```

When nothing leaks, a scene's heap figure repeats from one round to the next. The first round may differ by what comes once (the mixer's 4 KB ring, [LIBDRAGON_FINDINGS.md](LIBDRAGON_FINDINGS.md); a scene's first visit): compare the second round with the third. The run ends with `VALLEY_SWITCH,END,18`. On the console the valley's rounds 2 and 3 are equal to the byte at every stop, 1,143,640 bytes in use while the valley runs [console, T4: [BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · T4"].

While someone walks the valley, the scene logs where they are and what the frame costs there every two seconds (`VALLEY_FREE` rows): the way to find the worst place, which may not be one of the planned views.

**In a game of your own**, `make GAME=<dir> TOUR=1` gives a build in a folder of its own with `ENGINE_TOUR` defined as 1 (0 in every other build); read it with `#if ENGINE_TOUR`, as `examples/t3d/example_check.c` does. (`VALLEY` is the demo's own switch.) Run the ROM on the console in a chain with `tools/a3d_run.ps1` and compare a result only with runs of the same sitting, recording the console's firmware and overclock ([DEBUGGING.md](DEBUGGING.md#remote-restart-and-pictures-from-the-console), D41).

## 7. What the valley costs

**Per view** [console, valley] (`make T3D=1 VALLEY=1`; anti-aliasing off, dithering on, baked light, the HUD on; 240 frames each). "Parts" and "triangles" are what the scene handed Tiny3D after culling and the choice of level; Tiny3D then drops the triangles that face away or lie off screen, so fewer reach the RDP. The last column is computed from the two before it: the time the RSP works before the RDP has the frame (section 2).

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
| Heap in use while the valley runs | 1,060,104 bytes, of the demo's 1,536 KB budget | `VALLEY_META,heap=` [console, valley] |
| The module's code and data | 8.9 KB of code (`-Os`) and 0.2 KB of data | [link, T4] |
| Tiny3D's RSP programs and data, the module and Tiny3D linked | +32 KB of static RAM, +16 KB of ROM in the demo's release build | [link, T1] |
| The demo's static RAM with Tiny3D, the module, the valley's code and its height table | 964 of the 1,024 KB budget, against 868 KB for the demo without Tiny3D | `tools/rom_budget.py` in CI (the release build with `T3D=1 T3D_KEEP=1`), at `ea624ff` and again at `067c068` |
| The demo's ROM with them, the valley's model and textures included | 896 KB, against 672 KB without Tiny3D | the same |
| The walking table | 20,370 bytes of heights, 486 of circles, 32 of boxes (read-only data) | [code] |

**Rules of thumb, each from a measurement:**

1. **Budget the RDP first.** In a scene drawn from model blocks the span is the RDP's busy time plus 0.1 to 1.6 ms [console, valley]; the CPU is at 1.3 to 2.3 ms [console, valley].
2. **Cull by region.** A view that looks at part of the scene loses up to half its span (the ridges view 8.12 → 4.50 ms); one that sees everything loses nothing [console, E1 art2]. Culling 68 parts costs the CPU 0.1 to 0.2 ms [console, E1 art2].
3. **Give what is far a plainer twin.** The views that see far gain most (the overlook 14.30 → 11.08 ms, the mouth 12.05 → 8.66) [console, E1 art2].
4. **Skip what is not seen, even when it would not reach the RDP.** Tiny3D transforms every vertex it is given: drawn whole, the RSP alone took 3.3 to 4.8 ms of every frame for 8,112 vertices [console, E1 art].
5. **Bake light.** Unlit and sun-lit differ by 0.1 ms [console, E1 blocks]; four point lights double the RSP's time before the RDP starts [console, T2].
6. **Dither freely; anti-alias only with margin.** Dithering +0.02 ms [console, E1 blocks]; anti-aliasing adds about half to the RDP's time (+50 % on T2's pillars, +43 to +51 % in the culled valley) [console, T2; E1 art2].
7. **One pass.** Each further pass costs 0.35 to 0.56 ms of CPU [console, T2].
8. **Use the API.** `model_draw_part_list()` costs what a hand-written loop over recorded blocks did (the overlook 11.97 against 12.0 ms) [console, valley].
9. **The file is most of the heap**: 194,068 of the 271,096 bytes the valley takes [console, valley; build].

## 8. Limits and pitfalls

- **70 vertices per Tiny3D vertex load.** The importer cuts a model to fit; geometry you build in C is drawn in loads of at most 70 vertices (`T3D_VERTEX_CACHE_SIZE`, [RENDER_PATHS.md](RENDER_PATHS.md#the-modules-api-srcmodelmodelh)).
- **A matrix that changes per frame comes from `model_frame_matrix()`**, never a static matrix rewritten each frame: the RSP reads it frames after you wrote it ([RENDER_PATHS.md](RENDER_PATHS.md#per-frame-matrices-the-ring)). A matrix that never changes, like the valley's, comes from `model_matrix_alloc()`.
- **A loop of objects takes its matrices in one call**, `model_frame_matrices(n)`: taken one by one, each can cost 3 to 8 µs more, depending on where the linker put the module's code ([RENDER_PATHS.md](RENDER_PATHS.md#per-frame-matrices-the-ring)) [console, T4]. The valley draws with one matrix and is not touched by it.
- **Nothing is freed while the RDP may still read it.** `model_free()`, `model_matrix_free()` and `model_release()` defer through `engine_call_after_rdp()`; free your own blocks and vertices the same way. While a frame records at most `ENGINE_AFTER_RDP_PER_FRAME` (32) such calls are kept: free in cleanup code ([CONFIG.md](CONFIG.md#engine-core-srcengine)).
- **The TMEM owner is reset after the pass** (`model_pass_end()` calls `tmem_invalidate()`): every CPU-path texture after the pass is uploaded again, about 100 µs of CPU each with what it evicts (measured in Phase 3 S6: [TEXTURES.md](TEXTURES.md#tmem-residency)). Keep the CPU-path layer's textures few, as the valley's one relic does.
- **Fog is the scene's.** A fogged pass fogs every material by the scene's `FogConfig`; set its range for the scene's size, and draw a material that reads its vertex alpha in a pass with `.fog = false` ([MODELS.md](MODELS.md#6-the-fog-bridge)).
- **Translucent parts** blend without Z writes, after every opaque surface, unsorted against other translucent objects (T5a); in a part list they come last ([MODELS.md](MODELS.md#8-translucent-parts)). A screen of blended fill costs the RDP 2.39 ms against 1.80 [console, T2].
- **The RDP validator** checks the pass's commands (`make GAME=examples/t3d TOUR=1` runs it over a Tiny3D scene with fog and a point light); time a scene with it off (D18).
- **Static RAM headroom.** The budget is 1,024 KB; the demo with Tiny3D and the valley uses 964 (section 7). A large table in a scene's code, like the valley's 20 KB height table, counts there.
- **Positions** are 16-bit: ±32,767 engine units from the model's origin (section 3). **Texture coordinates** within ±1,024 texels (section 3).
- **Point lights on Tiny3D** are clamped to ±8,191 units from the camera per view axis and a size of 4,096 units; the sun's colour × intensity to 1 per channel ([MODELS.md](MODELS.md#7-the-light-bridge)). In a large scene, bake distant lights.
- **The near plane:** Tiny3D clips there with clamped depth, the CPU path rejects a triangle behind it; keep where the two paths meet away from the near plane ([RENDER_PATHS.md](RENDER_PATHS.md#6-matching-the-look)).
- **From Tiny3D's importer** ([TINY3D_FINDINGS.md](TINY3D_FINDINGS.md)): it finds textures by name across the whole assets folder (I5: the checker refuses two files of one name); it orders objects by name with an unstable sort (I10: look parts up by name, never by a fixed index); its header totals are 16-bit and wrap for very large models, which the runtime does not read (I12). Tiny3D's loader asserts on a file it cannot allocate (R6), and Tiny3D's asserts stay in release builds (R5).
- **The parts of a multi-material object share a name** (section 3): `model_part_find()` returns the first; tell them apart by `model_part_material()`, and let all the parts of an object change level by one point and one distance (section 4).
- **`model_part_name()` points into the file**: do not keep the string past `model_free()`.
- **Depth precision** at the valley's planes (32 and 9,000) is not measured.

## 9. Before you call a view done

- [ ] On the console, after the 15 s settle: 60.0 FPS and 0 frames shown late over 240 frames.
- [ ] CPU work and RSP span under 13.3 ms at the 99th percentile, the rule of RENDER_PATHS.md section 3, not only on average. The valley's rows give averages and maxima; a measurement window of the span (`rsp_span_window_attach()`, `rsp_span_window_get()`'s `p99_us`, `engine/rsp_span.h`, debug builds) gives its percentile.
- [ ] The worst place found by walking, not only the planned views (`VALLEY_FREE`-style rows).
- [ ] `model_stats()`: `refused` and `unended` 0; `passes_last` 1 (or the few you planned).
- [ ] No part left out of the scene's table (the valley logs `MAX_PARTS`); both levels of a twin switch at one distance, and each part is culled by a sphere that holds it.
- [ ] No hairline gaps with anti-aliasing off; no part popping in at the level-of-detail distance more than you accept.
- [ ] The RDP validator on for a few frames: no error. Then timed with it off.
- [ ] Reset Soak 0 bytes, and a scene-switch soak whose heap repeats from its second round on.
- [ ] Heap in use while the scene runs under the game's budget, with a margin for the largest model file to load.
- [ ] A picture of every view looked at on a TV, not only the numbers.
- [ ] Results compared only within one sitting, with the firmware and overclock written down.

## Source files

| File | Purpose |
|---|---|
| [src/scenes/valley_scene.c](../src/scenes/valley_scene.c) | the worked example: the part table, the per-frame loop, the relic, the walking camera, the measured tour |
| [src/scenes/valley_ground.inc](../src/scenes/valley_ground.inc) | the walking table, generated with the model |
| [assets/blender/valley_art.py](../assets/blender/valley_art.py) | the valley in Blender: parts by kind and region, twins, baked light, textures, the walking table |
| [assets/models/budget.json](../assets/models/budget.json) | the demo's model budget |
| [src/main.c](../src/main.c) | `make T3D=1 VALLEY=1`: the boot into the valley and the scene-switch soak |
| [src/model/model.h](../src/model/model.h) | the module's API ([MODELS.md](MODELS.md)); how it works inside: [TINY3D_INTEGRATION.md](TINY3D_INTEGRATION.md#how-the-module-works-inside) |

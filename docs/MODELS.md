# Models: Tiny3D Models in a Scene

A **model** is a file made in Blender and built into `rom:/models/<name>.t3dm` by the asset pipeline ([ASSET_PIPELINE.md](ASSET_PIPELINE.md)), drawn by Tiny3D, the engine's optional second render path ([RENDER_PATHS.md](RENDER_PATHS.md)). The engine's module `src/model/` (`model/model.h`) loads it safely, draws it inside a Tiny3D pass with the scene's camera, sun, point lights and fog, draws its translucent parts apart, scrolls its textures, and lets a scene object carry it. A game needs no Tiny3D header for any of it.

**Status (Phase 4 T4):** the model API, the pass options and the light and fog bridges, the scene-object helper, the statistics, models in the mesh viewer; verified in ares, reviewed, and on the Analogue 3D on 2026-12-05 (the example's checklist, the bridges' pictures, the valley as a scene of the demo: [BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · T4"). A game can cull a model's parts itself today (`model_draw_part_list()`, [section 11](#11-parts-bounds-and-statistics)); the engine's culling, levels of detail and instance tables for models come with T5a; shadows and colliders from models with T5b; skinned and animated models with Phase 5.

**A large scene** drawn from one model of many parts, culled and with levels of detail chosen per frame, the shrine valley as the worked example: [LARGE_SCENES.md](LARGE_SCENES.md). How the module works inside, for a maintainer: [TINY3D_INTEGRATION.md](TINY3D_INTEGRATION.md#how-the-module-works-inside).

**Contents:** [1. The API at a glance](#1-the-api-at-a-glance) · [2. A whole example](#2-a-whole-example) · [3. Loading and freeing](#3-loading-and-freeing) · [4. Drawing](#4-drawing) · [5. The pass and its options](#5-the-pass-and-its-options) · [6. The fog bridge](#6-the-fog-bridge) · [7. The light bridge](#7-the-light-bridge) · [8. Translucent parts](#8-translucent-parts) · [9. Scrolling textures](#9-scrolling-textures) · [10. Scene objects](#10-scene-objects) · [11. Parts, bounds and statistics](#11-parts-bounds-and-statistics) · [12. Limits](#12-limits) · [13. Costs](#13-costs) · [14. Troubleshooting](#14-troubleshooting)

Figures carry their source: **[ares, T4]** was measured in the emulator in this stage (its CPU timings are indicative only, its RDP costs nothing), **[console, T4]** on the Analogue 3D in this stage's sitting ([BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · T4"), **[console, T2]** on the Analogue 3D in stage T2 ([RENDER_PATHS.md](RENDER_PATHS.md#3-budgeting-a-frame-on-three-clocks)), **[link, T4]** read from this stage's linker output.

---

## 1. The API at a glance

Everything is in `model/model.h` (which includes `model/model_calc.h`, the module's pure arithmetic). Build a game with Tiny3D on: `GAME_T3D := 1` in its `game.mk`, or `make T3D=1` ([RENDER_PATHS.md](RENDER_PATHS.md#4-switching-tiny3d-on)).

| Call | Where | What it does |
|---|---|---|
| `bool model_start(void)` | `on_init` | Tiny3D up (once per run) and this scene's matrix ring; before loading or recording |
| `bool model_load(Model *m, const char *path)` | `on_init` | The file, its textures and its draw recorded into blocks; false: `m` empty (while a frame records: untouched), the reason logged once |
| `MODEL_EMPTY` | anywhere | An empty `Model`, for one not in static storage: `Model m = MODEL_EMPTY;` |
| `void model_free(Model *m)` | `on_cleanup` | Everything `m` holds, after the frames that still draw it; `m` empty |
| `bool model_pass_begin(cam, light)` / `model_pass_begin_ex(cam, light, &opts)` | `on_draw`, first | A Tiny3D pass with the frame's camera; light `NULL`: unlit; options: fog, point lights, dithering, anti-aliasing, cull |
| `void model_pass_end(void)` | after the pass's draws | Tiny3D's triangle sync, the TMEM owner reset |
| `void model_draw(m, matrix)` | in a pass | The opaque parts; the pass's RDP mode, draw flags and vertex effect back afterwards (not the colours: [section 4](#4-drawing)) |
| `void model_draw_translucent(m, matrix)` | in a pass, after everything opaque | The translucent parts, blended without Z writes |
| `const T3DMat4FP *model_draw_srt(m, &scale, &rot, &pos)` | in a pass | A ring slot built from scale, rotation and position, then `model_draw()`; returns the slot |
| `void model_draw_part(m, part, matrix)` | in a pass | One part with its material |
| `void model_draw_part_list(m, parts, count, matrix)` | in a pass | The listed parts in one call, a material set only when it changes: what a game's culling leaves of a large model |
| `T3DMat4FP *model_frame_matrix(void)` / `model_frame_matrices(n)` | update or draw code | One or `n` matrix slots of this frame |
| `model_matrix_srt(out, &scale, &rot, &pos)` / `model_matrix_st(out, &scale, &pos)` | anywhere | Matrix builders in the engine's rotation order; scale and position alone without sines and cosines |
| `T3DMat4FP *model_matrix_alloc(void)` / `model_matrix_free(m)` | anywhere (free: cleanup code while many go at once) | A matrix of its own for an object that never moves, the identity until written; freed after the RDP |
| `int model_part_find(m, name)`, `model_part_name()`, `model_part_bounds()`, `model_part_translucent()`, `model_part_material()`, `model_part_triangles()` | anywhere | A model's parts: names, boxes, kinds, their material's index, their triangles |
| `int model_material_find(m, name)` / `bool model_set_scroll(m, material, s, t)` | update code | Scroll a material's texture on the engine's effect clock |
| `void model_light_set(const LightProbeSample *s)` / `void model_light_reset(void)` | in a pass | A light per object (L1, [section 7](#7-the-light-bridge)): the sample's ambient and key replace the pass's ambient and sun for the draws that follow, the pass's point lights still reach them; `_reset()` puts the pass's light back. Outside a pass ignored, logged once |
| `MODEL_OBJECT(&model)` in `SCENE_OBJECT(...)`, `int model_draw_objects(scene)` | `on_init`; in the pass | A scene object that draws a model; the pass draws them all |
| `void model_stats(ModelStats *out)` | anywhere | The module's heap, matrices, passes, refusals, triangles and vertices submitted; this frame's and the frame before's |
| `void model_release(void)` | `on_cleanup`, last | The scene's ring back to the heap |

A `Model` is held by value: `data` (the module's, `NULL` when empty), `bounds` (`ModelBox`: the model's box in engine units around its origin), `parts`, `translucent_parts`, `materials`, `textures`, `triangles`, `vertices`, `file_bytes`. A zeroed `Model`, or one whose load failed, is empty: drawing and freeing it do nothing. **Start from `MODEL_EMPTY` or static storage:** `model_load()` frees what the `Model` holds first, so a local or `malloc`'d `Model` left uninitialised hands it a garbage pointer, freed later in a deferred call where the crash no longer points at the cause (`Model m = MODEL_EMPTY;`, `*p = MODEL_EMPTY;`). **Do not copy a loaded `Model`:** both copies point at one `ModelData`, and freeing both frees it twice; pass a pointer.

## 2. A whole example

`examples/t3d/example_model.c` is everything the Tiny3D example writes for its two models: a lantern drawn with a matrix of its own and again as a scene object, and a water pane whose water is translucent and scrolls. Build it with `libdragon make GAME=examples/t3d` → `t3d-debug.z64`.

Loading, in the scene's `on_init` after `model_start()`. A missing file leaves its model empty and logs why; the game goes on:

```c examples/t3d/example_model.c
    model_load(&lantern, EXAMPLE_LANTERN_PATH);
    model_load(&pane, EXAMPLE_PANE_PATH);
    model_set_scroll(&pane, model_material_find(&pane, "pane_water"), WATER_FLOW_S, WATER_FLOW_T);
```

A static prop gets a matrix of its own, written once (the cheapest object to draw), and scene objects carry the models: the translucent pane is flagged so that the engine draws its water after every opaque object:

```c examples/t3d/example_model.c
    lantern_matrix = model_matrix_alloc();
    if (lantern_matrix) {
        model_matrix_srt(lantern_matrix, &(vec3_t){1.0f, 1.0f, 1.0f}, &(vec3_t){0.0f, LANTERN_YAW, 0.0f},
                         &(vec3_t){0.0f, FLOOR_Y, 0.0f});
    }
    // Scene objects: the pass draws their opaque parts (model_draw_objects), the
    // engine the pane's water after every opaque object (SCENE_OBJ_TRANSLUCENT)
    scene_add_object(scene, &SCENE_OBJECT(
        .position = {150.0f, FLOOR_Y, -90.0f}, .rotation = {0.0f, -0.8f, 0.0f}, .scale = {0.8f, 0.8f, 0.8f},
        MODEL_OBJECT(&lantern)));
    scene_add_object(scene, &SCENE_OBJECT(
        .position = {70.0f, FLOOR_Y, 80.0f}, .flags = SCENE_OBJ_TRANSLUCENT, MODEL_OBJECT(&pane)));
```

Drawing, in the scene's pass at the start of `on_draw` (`examples/t3d/example_scene.c`):

```c examples/t3d/example_scene.c
        example_models_draw();          // the lantern
        model_draw_objects(scene);      // the opaque parts of the scene's model objects
```

where `example_models_draw()` is one call:

```c examples/t3d/example_model.c
    // In the pass; its RDP mode and draw flags are the pass's again after it, so
    // more Tiny3D drawing may follow (it sets the colours it reads: MODELS.md, 4)
    model_draw(&lantern, lantern_matrix);
```

And freeing, in `on_cleanup`, before `model_release()`:

```c examples/t3d/example_model.c
    // After the frames still queued, which draw the models with the matrix
    model_free(&lantern);
    model_free(&pane);
    model_matrix_free(lantern_matrix);
    lantern_matrix = NULL;
```

The example's debug build checks the API unattended with `make GAME=examples/t3d TOUR=1` (`example_check.c`): ten loads and frees of the lantern (`T3D_MODELS,...,heap_delta=0`), the pane's parts, boxes and scrolls (`T3D_PANE`, `T3D_PART`, `T3D_SCROLL`), a missing file (`T3D_MISSING`), a scroll at two clock times, the fog and point-light bridges, the point-light falloff (`T3D_CALIB`), two Reset Soaks, the RDP validator (as the scene is, with the fog, with the point light: `T3D_VALIDATOR` rows), `T3D_EXAMPLE,END`.

## 3. Loading and freeing

`model_load(&m, path)` in update code (a scene's `on_init`), after `model_start()`:

1. Refuses, leaving `m` empty, when: Tiny3D cannot start; the file is not in the ROM (`stat()`); its first four bytes are not `T3M` and Tiny3D's version (a stale file: rebuild; a compressed asset: models are not compressed); a material names a texture the ROM does not hold (`sprite_load()` would assert); the file has a skeleton or animations (Phase 5); it has more than `MODEL_MAX_MATERIALS` (64) materials; the heap has no room for its part table. While a frame records it refuses **before touching `m`**, so a model `m` holds stays loaded (libdragon cannot record a block then: load in `on_init`, never in draw code). Debug builds log each reason **once**, naming the first file refused for it (a missing texture by its path too), as the module's other refusals are logged: a game that tries a missing file again in every scene does not fill the log. Tiny3D's own loader asserts on a file it cannot allocate, and libdragon (`Out of memory`) on a block it cannot allocate while step 2 records: keep a heap margin of the file's size and its blocks.
2. Loads the file (`t3d_model_load()`), then records **one block per material**, holding that material's whole state (combiner, render mode, colours, textures, Tiny3D's draw flags; for a translucent material Z writes off), and **one block per part** (its vertex loads and triangles). Recording a material loads its textures: Tiny3D loads a texture at a material's first draw, which cannot happen while a frame records. Textures go into Tiny3D's texture cache, shared by every model that names the same file, reference-counted.
3. Fills the `Model`: counts, the box, the file's size.

Loading `m` again frees what it held first. A model loaded in one scene may be drawn by the next only if it was not freed; a scene frees what it loaded in its `on_cleanup`.

`model_free(&m)` hands all of it to `engine_call_after_rdp()` in **one call** (the blocks, the file, the texture references; Tiny3D frees a texture when its last model goes), so frames still queued may draw `m` safely. At most `ENGINE_AFTER_RDP_PER_FRAME` (32) such calls are taken per recorded frame: free models in update or cleanup code, where there is no limit. `m` is empty afterwards.

**Heap** [ares, T4]: the pane (1,937-byte file, 2 materials, 2 parts) takes 4,752 bytes with its textures already resident (another model holds them), 6,280 bytes when it loads both textures (two 32×32 CI4 sprites); the lantern (3,290-byte file) as T3 measured it by hand, about 4.4 KB with its texture. Beyond the file and the textures: the part table (16 bytes plus 12 per part and 20 per material: about 100 bytes for the pane with the allocator's header) and **the blocks, one per material and one per part: about 680 bytes each** in the pane (its 4,752 bytes less the file and the table leave about 2,700 bytes, the allocator's headers included, for its four blocks; libdragon's block chunks start at 256 bytes and a block holds a material's whole state or a part's vertex loads and triangles). The blocks cost per part and per material more than per triangle: a model of many small parts takes more heap for its blocks than for its file (sixty parts and ten materials at the pane's rate: about 48 KB of blocks), so count parts when budgeting heap. The figure is the pane's; a model of many parts (the second showcase's valley: 68 parts, 9 materials) will give a second one. The valley's scene takes 271,096 bytes at init, of which the file is 194,068 and the module's ring and camera matrices 26,112; its 77 blocks are not measured apart from its part table, textures and the CPU-path relic beside it (on the console: [BENCHMARKS.md](BENCHMARKS.md), "The valley as a scene of the demo"; [LARGE_SCENES.md](LARGE_SCENES.md#7-what-the-valley-costs)). Ten loads and frees return the heap to the byte (`T3D_MODELS,...,heap_delta=0`); ten scene resets of the example return it too (a second soak reads 0; the first can read 8 bytes once, the allocator settling) [ares, T4].

## 4. Drawing

Every draw call works inside a pass (section 5) and draws nothing outside one (debug builds log it once).

- **`model_draw(&m, matrix)`** draws the opaque parts in file order. A material's block runs only when the material changes from the part before, so parts that share a material upload its texture once.
- **What is the pass's again afterwards:** the RDP mode with its combiner (libdragon's mode stack: `rdpq_mode_push()` before, `rdpq_mode_pop()` after), Tiny3D's draw flags and its vertex effect. Further Tiny3D drawing in the pass, the module's or a block of the game's own, gets the pass's mode, flags and vertex effect whatever the model's materials did (the old rule "draw models last" is gone). **What is not:** the prim, env and blend colours, which a material sets and libdragon's mode stack does not hold (a cut-out material's alpha compare writes its threshold into the blend colour), the fog colour (only the pass sets it), and the tiles. A block of the game's own drawn after a model sets the colours its combiner reads, or it draws with the last material's.
- **The matrix** is a `T3DMat4FP` the RSP reads from RDRAM when it runs the draw, frames later ([RENDER_PATHS.md](RENDER_PATHS.md#per-frame-matrices-the-ring)): for a prop that never moves, one of its own, from `model_matrix_alloc()` written once (freed with `model_matrix_free()`, after the RDP); for one that moves, this frame's slot from `model_frame_matrix()`, written every frame. Both are uncached memory. A matrix in memory of the game's own must be uncached too (`malloc_uncached()`), or be written back from the CPU's data cache (`data_cache_hit_writeback(m, sizeof(*m))`) before the frame ends: the RSP does not see what the cache still holds. `model_frame_matrices(n)` hands out `n` consecutive slots in one call (an instance loop's). `NULL` draws nothing.
- **`model_draw_srt(&m, &scale, &rot, &pos)`** takes the slot and builds it: the per-frame variant in one call. It returns the slot, for `model_draw_translucent()` of the same object later in the frame.
- **The builders:** `model_matrix_srt()` turns by Euler angles in **the engine's order** (`mat4_from_srt()`: Y, then X, then Z), the order scene objects and the CPU path use; Tiny3D's own `t3d_mat4fp_from_srt_euler()` turns Z, then Y, then X, so the same angles give another orientation. `model_matrix_st()` takes scale and position only, without sines and cosines. On the console an object drawn with a scale-and-position matrix built each frame costs 7.5 µs of CPU, matrix and draw, against 15 µs with Tiny3D's rotation builder [console, T2: Bench = T3D builds its scale-and-position matrices as `model_matrix_st()` does, and its rotations with `t3d_mat4fp_from_srt_euler()`]; `model_matrix_srt()` itself (`mat4_from_srt()`, then Tiny3D's conversion to fixed point) is not measured on the console. Both write only `out`: call them anywhere.
- **Scale 1 is the file's size:** a model is in engine units already (`MODEL_SCALE` per Blender unit; [ASSET_PIPELINE.md](ASSET_PIPELINE.md#3-units-and-axes)), its origin Blender's world origin.

## 5. The pass and its options

`model_pass_begin(cam, light)` is `model_pass_begin_ex(cam, light, NULL)`: the default options. Pass the frame's `scene_view_camera()` and `scene_view_light()`. A pass sets the whole RDP mode, the camera, the lights, the fog and Tiny3D's draw flags, every time: nothing of an earlier pass or a material leaks into what it sets. It does not set the prim, env and blend colours (a model's materials set their own) or the Tiny3D state of [RENDER_PATHS.md section 8](RENDER_PATHS.md#8-limits-costs-troubleshooting) that the module never touches.

```c
// Unlit scenery with baked vertex colours, square dithering for the VI's de-dither filter
if (model_pass_begin_ex(scene_view_camera(), NULL, &MODEL_PASS_OPTS(.dither = MODEL_DITHER_SQUARE))) {
    model_draw(&valley, valley_matrix);
    model_pass_end();
}
```

| `ModelPassOpts` field | Default | Choices | Cost |
|---|---|---|---|
| `light` argument | the scene's | `NULL`: **unlit**, no light and a white ambient, so the vertex colours show as authored (baked light). A lit pass multiplies them by ambient + sun + point lights | the sun is nearly free on the RSP; see point lights |
| `.fog` | `true` | the scene's fog (`atmosphere_get_fog()`) when it is enabled; `false`: never fogged | fog adds a blender pass in the RDP mode (with a translucent material: 2-cycle, libdragon switches it) |
| `.point_lights` | `true` | the light's point lights (up to `MAX_POINT_LIGHTS`, 4) beside its sun; `false`: the sun and ambient only | each point light lengthens the RSP's time per vertex: four took the time before the RDP's first command from 2.5 to 5.2 ms for 64 pillars [console, T2] |
| `.dither` | `MODEL_DITHER_NONE` | `MODEL_DITHER_SQUARE` (Tiny3D's own `t3d_frame_start()` mode; the VI filter AA+Dedither removes this pattern, [DISPLAY.md](DISPLAY.md)), `MODEL_DITHER_BAYER`, `MODEL_DITHER_NOISE` | none |
| `.antialias` | `MODEL_AA_NONE` | `MODEL_AA_STANDARD` (Tiny3D's own), `MODEL_AA_REDUCED` | +50 % RDP time on the benchmark's pillars [console, T2] |
| `.cull` | `MODEL_CULL_BACK` | `MODEL_CULL_FRONT`, `MODEL_CULL_NONE`: for geometry a game draws with Tiny3D's own calls; a model's materials set their own (Fast64's Cull Back / Front) | none |

The defaults are the CPU path's look (no dithering, no anti-aliasing) with the scene's fog and lights: a Tiny3D object and a CPU-path object side by side match as far as the two lighting models allow (sections 6 and 7). A pass with every option at its default issues the same RDP mode commands as T1's pass, plus the fog switch.

- **`opts`** may be `NULL` (the defaults). A `.dither` or `.antialias` value outside its enum is taken as none, a `.cull` value other than `MODEL_CULL_FRONT` or `MODEL_CULL_NONE` as back faces. Build the struct with `MODEL_PASS_OPTS(...)` (the defaults, then the fields you name) or `MODEL_PASS_OPTS_DEFAULT_FIELDS` in a static table ([CONFIG.md](CONFIG.md#defaults-for-the-structs-you-fill-in)).
- **`cam`** is the frame's `scene_view_camera()`, never `NULL` (it is not checked).
- **The scissor:** Tiny3D's viewport attach sets it to the whole screen; a scissor of the game's own set before the pass is gone after it.
- **The pass's options are kept for the frame**: a model scene object that opens a pass of its own later in the frame takes them (section 10).

**A second pass in the frame** with the same camera keeps the first pass's view-projection and frustum (the module compares the matrices it holds with the camera's) and only attaches the viewport again. A pass still costs what [RENDER_PATHS.md](RENDER_PATHS.md#3-budgeting-a-frame-on-three-clocks) says (0.35 to 0.56 ms of CPU, most of it the textures the CPU path uploads again after it) [console, T2]: use one for the scene's opaque Tiny3D drawing and few others. `MODEL_PASSES_PER_FRAME` (4) is the ceiling.

## 6. The fog bridge

With fog on, the pass sets the RDP's fog blender (`RDPQ_FOG_STANDARD`, the CPU path's) and colour from the scene's `FogConfig`, and Tiny3D's fog range (`t3d_fog_set_range(near, far)`), which writes each vertex's fog amount into its shade alpha. Both paths fog **linearly in the view depth** between the same near and far distances, per vertex, interpolated by the RDP, so the same depth gets the same fog:

- the CPU path: `1 − (w − near) / (far − near)` from the vertex's clip-space w (`fog_calculate_factor()`), in floating point;
- Tiny3D: the same ramp computed from the clip-space z, which the projection makes linear in the view depth, in fixed point on the RSP: depth in whole clip-space units, the result in 8 bits.

**Measured** [ares, T4]: the example with fog from 100 to 500 units, the CPU pillar and the Tiny3D lantern side by side about 300 units from the camera: the fraction of fog colour read off the pictures is 0.50 on the pillar and 0.50 on the lantern's base (0.54 on its body, 0.44 on its roof, which stand nearer and farther), each to the 16-bit framebuffer's 5-bit steps (±0.05). The console's pictures read the same: 0.50 on the pillar and 0.48 to 0.55 on the lantern's base [console, T4]. Where they can differ: within a unit of depth and one 8-bit step of the factor; at the near plane, where Tiny3D clips with clamped depth while the CPU path rejects a triangle behind it; and on a material that reads its shade alpha (vertex alpha), which with fog on holds the fog amount instead (draw it in a pass with `.fog = false`).

Fog belongs to the pass: a model's own Fast64 fog switch is not used (the bridge decides for every material), and every pass sets Tiny3D's fog again, so neither a material nor an earlier pass leaks fog into a later pass. A material whose triangles carry no shade (a combiner without it) is sent shaded in a fogged pass, because the fog blender reads the shade alpha, as the CPU path switches to its shade formats when fog is on.

![The fog bridge on the console: the CPU-path pillar on the left, the Tiny3D lantern, cube and water pane beside it, all fading into the same blue-grey fog at the same depth](images/t4-fog-a3d.png)

*The fog bridge in ares (an emulator picture, to be replaced by a console picture after the stage's sitting): the example's `T3D_BRIDGE` fog step, fog from 100 to 500 units. The pillar (CPU path) and the lantern, the cube and the pane (Tiny3D) stand about 300 units from the camera and take the same fraction of fog colour.*

## 7. The light bridge

A lit pass gives Tiny3D the scene's ambient colour, its sun (`LightConfig.direction`, `sun_color` × `sun_intensity`, light 0) and, with `.point_lights`, its point lights (the first `point_light_count`, active, with a radius; lights 1 to 4). Tiny3D lights **per vertex, diffuse only**: no specular highlight (the CPU path's Blinn-Phong term), no flat shading per face (a flat-looking Tiny3D surface needs its own vertices per face, as the importer writes for hard edges). A CPU-path mesh with specular or flat groups and the same shape on Tiny3D do not look the same; bake what does not move into vertex colours and draw it unlit.

**The point lights' falloff.** The CPU path lights a vertex at distance *d* from a light of radius *r* and intensity *I* with *I* (1 − (d/r)²)², nothing beyond *r* (`lighting.c`). Tiny3D's microcode (`rsp_tiny3d.rspl`, `pointLight`) lights it with min(1, (s / 2d)²) for the size *s* that `t3d_light_set_point()` takes: full light within *s*/2, the inverse square beyond, never zero. The bridge passes *s* = `MODEL_POINT_SIZE_PER_RADIUS` × *r*, with **`MODEL_POINT_SIZE_PER_RADIUS` = 0.65**, the value that brings the curves nearest (least squares over 0 to 1.5 *r*, each distance weighted by the ring of floor at it; 0.64 to 0.66 fit alike; the host test recomputes it). An intensity up to 1 dims the light's colour; above 1 it widens the light (*s* grows with √*I*, so the tail grows with *I*), because Tiny3D's colour cannot exceed 255 per channel.

| *d* / *r* | 0 | 0.25 | 0.33 | 0.38 | 0.54 | 0.75 | 1.0 | 1.5 |
|---|---|---|---|---|---|---|---|---|
| CPU path | 1.00 | 0.88 | 0.80 | 0.73 | 0.50 | 0.19 | 0 | 0 |
| Tiny3D | 1.00 | 1.00 | 1.00 | 0.73 | 0.36 | 0.19 | 0.11 | 0.05 |

**Measured** [ares, T4]: four white quads, each lit only by a white point light of size 100 straight in front of it at 40, 60, 80 and 120 units (the example's `T3D_CALIB` step), read 224, 144, 88 and 40 in the pictures (the 16-bit framebuffer keeps 5 bits per channel: a step is 8, full white 248); the console's picture reads the same four values [console, T4]. Against the nearest quad (fully lit by the formula), the others are 0.64, 0.39 and 0.18 where the formula gives 0.69, 0.39 and 0.17: the factor of 2 in the formula holds to the framebuffer's steps. The nearest quad's 224 rather than 248 is what the test's geometry gives, not a measured difference between the paths: the light stands 40 units in front of the centre of a quad 20 units wide, so the corners, where the light is computed, see it at a cosine of 0.943; Tiny3D's packed normal rounds each component to a step of 1/15.5 (1/31.5 for y) and holds the quad's 1.0 as 15/15.5 = 0.968; 0.943 × 0.968 = 0.91 of full white falls on the framebuffer's step 28 of 31, 224. No CPU-path surface was measured beside it, so whether the two paths differ at full light is not established; the packed normal's rounding, up to 3 % of a component, is the one difference known.

![The point-light bridge on the console: an orange point light between the CPU-path pillar and the Tiny3D lantern lights the pillar's side, the lantern's lamp and base, and the floor beneath them](images/t4-point-light-a3d.png)

*The point-light bridge in ares (an emulator picture, to be replaced by a console picture after the stage's sitting): the example's `T3D_BRIDGE` point step, one orange light of radius 220 and intensity 1.5 between the pillar (CPU path) and the lantern (Tiny3D). The floor is the CPU path's, lit per vertex of its tiles.*

The tail beyond *r* lights what the CPU path leaves dark (11 % at *r*), and point lights cost the RSP time per vertex (section 5): for a few lights that matter, bridge them; for many small ones, bake them or set `.point_lights = false` for the pass of distant scenery.

**The sun's brightness: a known gap.** Tiny3D takes a light's colour as 8 bits per channel. The bridge passes the sun as `sun_color` × `sun_intensity` clamped to 255 per channel (`rgba8()` in `src/model/model.c`), while the CPU path multiplies by the intensity unclamped (`LightConfig.sun_intensity` runs from 0 to 2, `lighting.h`). Where the product passes 1 on a channel, the Tiny3D surface's sun term is darker than the CPU path's by up to the intensity: a white sun at intensity 1.5 lights a Tiny3D surface with two thirds of what a CPU-path surface gets (both paths still saturate the final colour at full white). The engine's atmosphere presets keep the intensity at 1 or below; a scene that draws on both paths keeps `sun_intensity` times the brightest channel of `sun_color` at most 1, or accepts the difference. Tiny3D's `t3d_light_set_exposure()` (a factor on the lit colour, applied before its clamp) is how a later stage could carry the excess: every light colour divided by it, the exposure multiplied by it. T4 does not do that.

**Point-light limits** (Tiny3D's `t3d_light_set_point()`, `t3d.c:278-310` at the pin):

- **Position:** the light's position is taken into view space and stored in 16 bits at a quarter of a unit, clamped to **±8,191 units** from the camera along each view axis: a light farther than that along an axis lights the scene as if it stood at the clamp. The CPU path has no such limit; a point light that matters is near the camera anyway, but a large level's distant torches can be wrong on Tiny3D (leave them out of the scene's lights, or bake them).
- **Size:** the size Tiny3D takes is clamped to **4,096 units**. With `MODEL_POINT_SIZE_PER_RADIUS` at 0.65 that is a radius of about **6,300 units**; an intensity above 1 widens the size by √*I* and lowers the largest radius that is carried whole (about 4,450 units at intensity 2). A larger light is drawn with size 4,096: full light to 2,048 units and the same inverse-square tail beyond.

**A light per object (L1).** A model can be lit as the place it stands in is lit: sample the scene's light probes at it (`light_probe_sample()`, [LIGHTING.md](LIGHTING.md), "Light probes"), then `model_light_set(&sample)` before its `model_draw()` and `model_light_reset()` after the last such object. The sample's ambient and its one directional key replace the pass's ambient and sun; the key goes into Tiny3D's light 0 when the pass has a sun, else into the slot after the point lights, which keep their places. A direction that is not finite or has no length means ambient only; a colour that is not finite counts as 0; a channel above 1 is drawn as 1. This takes the game's own draw loop: `model_draw_objects()` draws every model scene object with the pass's light and has no hook between objects, and the translucent parts the engine draws later get the scene's light. A lamp baked into the probes must not also be one of the pass's point lights, or it is counted twice. Both calls are marked `MODEL_HOT` and, with Tiny3D's three light setters, are in the pinned model block ([HARDWARE.md](HARDWARE.md#cpu-caches-and-code-placement)).

## 8. Translucent parts

A part is translucent when its material blends (Fast64's Transparent render modes; the build's `MODEL_MAT` row says `class=translucent`). The model's `translucent_parts` counts them.

- `model_draw()` draws only the opaque parts; **`model_draw_translucent(&m, matrix)`** draws the translucent ones, blended, with **Z read and no Z write**: what is drawn behind them later still shows. Draw them after every opaque surface of the frame, the CPU path's included: in a pass after the CPU path's opaque objects, or as a scene object flagged `SCENE_OBJ_TRANSLUCENT` (section 10), which the engine draws after every opaque object, back to front among the scene's translucent objects.
- **Order among translucent objects** is the game's until T5a sorts them: draw the farthest first.
- **The design:** each material is recorded into a block of its own at load, and a translucent material's block ends with Z writes off (`rdpq_mode_zbuf(true, false)`); Tiny3D's importer leaves Z update to the frame's mode ([TINY3D_FINDINGS.md](TINY3D_FINDINGS.md), R3). The draw's mode pop turns Z writes back on. Each part is a block of its own too, so any subset of parts can be drawn, in any pass.
- **Rejected:** one block per model with a filter at draw time (Tiny3D's `filterCb` works only for draws sent every frame, 25 µs per object without a block [console, T0]); patching each material's render mode in the loaded file (an opaque material after a translucent one would not turn Z writes back on, the importer's mode mask has no Z-update bit); sorting by part inside the module (T5a's).
- The example's pane: a stone frame (opaque) and a pane of water (translucent, two triangles, culling off) as a scene object; in ares the second lantern and the floor show through the water [ares, T4].

## 9. Scrolling textures

`model_set_scroll(&m, material, s, t)` scrolls a material's texture (Texture 0) at `s` and `t` texels per second on **the engine's effect clock**, the CPU path's (`material_fx_time()`: `scene_update()` advances it, `scene_init()` zeroes it, `material_fx_time_pause()` holds it, `material_fx_time_set()` sets it; [RENDERING.md](RENDERING.md#material-effects-phase-3-s11b)), with the same rates (16 units per texel per second, ±2,047.9 texels per second) and **the same direction**: a rate that moves a CPU-path texture to +s moves a Tiny3D one to +s. `0, 0` stops it. Find the material with `model_material_find(&m, "<Blender material name>")`.

- **The design:** Tiny3D adds a per-draw offset to every vertex's texture coordinates as it loads the vertices (its vertex effect `T3D_VERTEX_FX_UV_OFFSET`, a state command outside any block), so the recorded blocks stay as they are and no tile changes. Before a scrolled material's parts the module sets the offset, the CPU path's scroll position (`model_scroll_offset()`: rate × clock, kept within one repeat of the texture, in 1/32 texel); after the model it sets the vertex effect back.
- **Cost:** two small commands per drawn run of the scrolled material's parts and a 64-bit multiply on the CPU; nothing on the RDP; the vertex transform's cost is unchanged.
- **Limits:** the texture must repeat along a scrolled side (Clamp off, a power-of-two side; a mirrored side repeats every two images); a material with a vertex effect of its own (Fast64's texture generation) cannot scroll; the material's texture coordinates must stay within ±(1,024 − one repeat) texels, because the offset runs over one repeat of the texture and Tiny3D's sum saturates at ±1,024 texels. One repeat is the texture's size × 2^shift (Tiny3D's tile shift, libdragon's `scale_log`), twice that along a mirrored side (`model_scroll_period()` in `model_calc.h`): a 32-texel texture with shift 0 leaves coordinates ±992 texels; at most a repeat of 1,024 texels can scroll. `model_set_scroll()` returns false and logs why. Fast64's own scroll settings are not read by the importer.
- **Rejected:** a tile command per draw outside per-material blocks (the module would have to repeat Tiny3D's tile setup and the TMEM layout of its uploads, per material and frame); Tiny3D's `tileCb` (draws sent every frame only).
- **Verified** [ares, T4]: the example's tour draws the pane's frame with its stone scrolled at 4 texels per second, the clock held at 0 s and then at 2 s; the lintel's brick joints move by half a brick (8 of the texture's 16-texel bricks), as the CPU path's arithmetic gives.

## 10. Scene objects

A `SceneObject` draws a model when its `on_draw` is `model_object_draw` and its `data` the `Model` (static storage): `MODEL_OBJECT(&model)` inside `SCENE_OBJECT(...)` sets both. Its `position`, `rotation` and `scale` place it, in the engine's rotation order. `SceneObject` stays 80 bytes.

- **In the scene's pass**, `model_draw_objects(scene)` draws the opaque parts of every visible model object (`SceneObject.visible` set, a loaded model with opaque parts; there is no frustum test, culling is T5a's), with one ring slot each taken in one call (scale and position alone when the object is not turned). Outside a pass it draws nothing and returns 0 (logged once).
- **All or nothing:** when fewer slots are left of the frame's `MODEL_FRAME_MATRICES` (128) than there are visible model objects with opaque parts (the slots the frame's other draws took count), `model_draw_objects()` draws none of them and returns 0 (debug builds log the limit once). The engine's call of each object then tries a pass of its own per object, a pass and a slot each, so few if any are drawn. Keep `MODEL_FRAME_MATRICES` above the frame's moving objects plus its model objects (`model_stats()`: `matrices_peak`).
- **Then the engine calls each object's `on_draw`** (after `on_draw`, among the CPU path's objects): it draws what the batch did not, in a pass of its own: an object's translucent parts, or the whole model of an object the batch did not draw (a scene that never calls `model_draw_objects()`, or an object added after it; debug builds hint once). Flag an object with translucent parts `SCENE_OBJ_TRANSLUCENT`: the engine calls it after every opaque object, back to front with the scene's other translucent objects. Each such pass costs a pass and counts against `MODEL_PASSES_PER_FRAME`: keep these objects few, or draw them in one pass of your own after the CPU path (`on_post_draw`, before the HUD; a scene with a colour grade then draws the grade itself, `grade_set_deferred()`).
- **That pass looks like the scene's:** it takes the options of the frame's last pass begun before it (`model_pass_begin_ex()`'s `ModelPassOpts`: fog, point lights, dithering, anti-aliasing, cull) and is unlit when that pass was (its light `NULL`), so the translucent parts of objects in an unlit, unfogged or dithered scene come out unlit, unfogged or dithered like their opaque parts. In a frame that has begun no pass it uses the defaults and the scene's light (`scene_view_light()`, which the engine hands each object's `on_draw`). A scene with two passes of different options gets the options of the later one: begin the pass whose look the objects should share last, or draw the objects' translucent parts yourself (`model_draw_translucent()` in a pass of your own).
- **The ring** is not freed for the game at scene end: call `model_release()` in `on_cleanup`. A call from the engine's scene code would need an engine-to-module dependency the optional module must not have (it would link the module into every Tiny3D build; RENDER_PATHS.md section 8); a scene that forgets it leaves its 26 KB to the next scene, which reuses them.
- **Not yet:** shadows of model objects (T5b), culling (T5a), colliders from a model's box (T5b; `model_box_transform()` gives the world box today).

## 11. Parts, bounds and statistics

- **Parts** are Tiny3D's objects: one per Blender object and material, in the file's order (the importer orders them by name and puts translucent ones after opaque ones). `model_part_name()` is the Blender object's name, shared by its parts of each material (a string inside the loaded file: do not keep it past `model_free()`); `model_part_find()` returns the first part of a name. `model_part_material()` is a part's material index (0 to `materials` − 1, −1 without one), `model_part_triangles()` its triangle count, `model_part_translucent()` whether its material blends. Out of range they answer "", −1, 0 and false; `model_part_find()` and `model_material_find()` take a name that is not `NULL`. These read the loaded file and draw nothing: call them anywhere, and look names up once (in `on_init`), since each lookup compares the name with every part's or material's. `model_draw_part()` draws one (with its material, opaque or translucent), a draw of its own. The `MODEL` row of the build counts parts as `objects=`; its `parts=` is the importer's 70-vertex loads ([ASSET_PIPELINE.md](ASSET_PIPELINE.md#2-quick-start)).
- **A list of parts in one call:** `model_draw_part_list(&m, parts, count, matrix)` draws the parts listed (`uint16_t` indices, in the list's order) with one matrix: what a game's culling and levels of detail leave of a large model. A part's material block runs only when it differs from the part drawn before it, so **list the parts material by material**: a texture is then uploaded once however many parts show it. Against one `model_draw_part()` per part it saves each part's matrix push, mode push and pop, and every repeated material. Opaque and translucent parts alike: list translucent ones last, or leave them to `model_draw_translucent()` after every opaque surface: a translucent material turns Z writes off until the call ends, so an opaque part listed after one is drawn without Z writes. A part without a material draws with the material before it in the list (or the pass's mode). Indices out of range are skipped; `parts` `NULL` or `count` below 1 draws nothing. A whole scene built on it, with the costs measured on the console: [LARGE_SCENES.md](LARGE_SCENES.md).

```c
// A large static model at the origin, its matrix the identity (model_matrix_alloc()):
// the parts in view drawn in one call, material by material
#define VALLEY_PARTS_MAX 128
static Model      valley;
static T3DMat4FP *valley_matrix;
static uint16_t   by_material[VALLEY_PARTS_MAX];   // its opaque parts, ordered once after the load
static int        opaque_parts;

static void valley_order_parts(void) {             // on_init, after model_load()
    opaque_parts = 0;
    for (int mat = -1; mat < valley.materials; mat++)
        for (int p = 0; p < valley.parts && opaque_parts < VALLEY_PARTS_MAX; p++)
            if (model_part_material(&valley, p) == mat && !model_part_translucent(&valley, p))
                by_material[opaque_parts++] = (uint16_t)p;
}

static void valley_draw(void) {                    // in the pass
    uint16_t shown[VALLEY_PARTS_MAX];
    int n = 0;
    for (int i = 0; i < opaque_parts; i++) {
        ModelBox box;                              // the world box: the model's matrix is the identity
        model_part_bounds(&valley, by_material[i], &box);
        float c[3];
        model_box_center(&box, c);
        if (camera_sphere_visible(scene_view_camera(), &(vec3_t){c[0], c[1], c[2]},
                                  sqrtf(model_box_radius2(&box))))
            shown[n++] = by_material[i];
    }
    model_draw_part_list(&valley, shown, n, valley_matrix);
}
```

A model drawn with another matrix takes its parts' world boxes from `model_box_transform()`. The engine's own culling of models (a BVH over the parts) is T5a's.

- **Bounds:** `Model.bounds` and `model_part_bounds()` are `ModelBox`es in engine units around the model's origin, from the file. `model_calc.h` turns them into what culling needs: `model_box_center()`, `model_box_radius2()` (the bounding sphere's squared radius) and `model_box_transform(&box, matrix.m)` (the world box after an affine matrix: exact for scale and translation, the smallest box around the turned one otherwise). The pane: the model −48..48 / 0..154 / −9..9, its water part −32..32 / 6..141 / 0..0 [ares, T4].
- **`model_stats()`** adds to T1's state (heap, matrices, passes, refusals) what `model_draw*()` submitted: `triangles`, `vertices` (transformed) and `draws` in the current frame so far, and `triangles_last`, `vertices_last`, `draws_last` for the frame before; `matrices_last` and `passes_last` are the frame before's slots and passes. Read the `_last` fields in update code: there the frame's draw has not run yet, and the current frame's counts hold only what the update itself took (usually 0). Geometry a game draws with Tiny3D's own calls is not counted. `refused` counts every refusal since boot: `model_frame_matrix*()` returning `NULL`, `model_pass_begin*()` returning false, a draw outside a pass, a start or a load while a frame records, the ring's heap (not `model_load()`'s reasons about the file, which are logged only); `unended` the passes the game left open. `model_stats()` may be called anywhere, before `model_start()` too (`running` false, `heap_bytes` 0). The example: 182 triangles, 380 vertices, 4 draws a frame [ares, T4].

### The pure arithmetic: `model_calc.h`

`model.h` includes `model_calc.h`, so a game sees its helpers. They draw nothing and read no state: call them anywhere. Host-tested in `tests/host/test_model_calc.c`.

| Name | What it is for |
|---|---|
| `ModelPassOpts`, `ModelDither`, `ModelAntialias`, `ModelCull`; `MODEL_PASS_OPTS(...)`, `MODEL_PASS_OPTS_DEFAULT`, `MODEL_PASS_OPTS_DEFAULT_FIELDS` | the pass's options and their defaults (section 5) |
| `ModelBox`; `model_box_center()`, `model_box_radius2()`, `model_box_transform()` | a model's or a part's box, its centre, the square of the radius of the sphere around it (take `sqrtf()` when you need the radius), the world box under an affine matrix (column-major, `m[col][row]`, the engine's `mat4_t` and Tiny3D's `T3DMat4`) |
| `model_box_from_s16()` | a box from the file's 16-bit corners: what `model_part_bounds()` uses |
| `MODEL_POINT_SIZE_PER_RADIUS`, `model_point_size()`, `model_point_color_scale()` | the point-light bridge: the size Tiny3D is given for a scene light's radius and intensity, and the factor on its colour (section 7) |
| `model_scroll_period()`, `model_scroll_offset()`, `MODEL_SCROLL_PERIOD_MAX`, `MODEL_SCROLL_RATE_SHIFT`, `MODEL_SCROLL_SHIFT` | the scroll's arithmetic: a side's repeat in 1/32 texel (0 when it cannot scroll), the offset at a clock time, the largest repeat (1,024 texels) and the units' shifts (section 9) |
| `ModelFileCheck`, `model_file_check()` | a `.t3dm`'s first bytes against Tiny3D's magic and version: what `model_load()` checks before Tiny3D's loader, which asserts |

The ring's arithmetic, `model_ring.h`, is not included by `model.h`: it is the module's ([TINY3D_INTEGRATION.md](TINY3D_INTEGRATION.md#frames)).
- **The mesh viewer** lists `rom:/models/*.t3dm` after the meshes in builds with Tiny3D on and shows a model's counts, load time, heap and box ([VIEWER.md](VIEWER.md)).

## 12. Limits

| Limit | Value | Where |
|---|---|---|
| Materials per model | `MODEL_MAX_MATERIALS`, 64 (at most 254: `model_file.c` keeps 255 for "no material"; `model.h`'s assert allows 255, which then fails `model_file.c`'s) | `model.h` (`#ifndef`) |
| Point lights bridged | the scene's first `MAX_POINT_LIGHTS` (4), with the sun 5 of Tiny3D's 7 | `lighting.h` |
| A point light on Tiny3D | its view-space position within ±8,191 units of the camera per axis; its size at most 4,096 units (a radius of about 6,300 at intensity 1, 4,450 at 2) | Tiny3D's `t3d_light_set_point()` (section 7) |
| The sun's colour × intensity | at most 1 per channel on Tiny3D (clamped; the CPU path is not): a brighter sun lights Tiny3D surfaces less | `src/model/model.c` (section 7) |
| The falloff constant | `MODEL_POINT_SIZE_PER_RADIUS`, 0.65 | `model_calc.h` (`#ifndef`) |
| A scrolled texture's repeat | up to 1,024 texels; coordinates within ±(1,024 − one repeat), a repeat being size × 2^shift (× 2 mirrored) | `model_calc.h` |
| Passes, matrices | `MODEL_PASSES_PER_FRAME`, `MODEL_FRAME_MATRICES`, `MODEL_RING_DEPTH`; `model_draw_objects()` draws all of the scene's model objects or none: their count within the frame's free slots | `model.h` ([RENDER_PATHS.md](RENDER_PATHS.md#limits-and-options)) |
| Model file | Tiny3D's version 4 (`MODEL_T3DM_VERSION`), uncompressed, no skeleton or animation | `model_t3d.h` |

**Not in this stage:** instance tables, levels of detail and the engine's culling for models (T5a; a game culls parts itself with `model_draw_part_list()`, section 11); the sun's excess brightness carried through Tiny3D's exposure (section 7); shadows and colliders from models (T5b); skinned and animated models (Phase 5); **a texture cache shared by the two paths**: a sprite used by a CPU-path mesh and a Tiny3D model is loaded twice today (the engine's texture slots and Tiny3D's own cache, keyed by the path's hash). Sharing it would take a resolver hook in Tiny3D's `set_texture()` (Tiny3D has none at the pin: its `dynTextureCb` serves only Fast64's texture references) or loading the sprites into the module's own cache before recording and handing them to Tiny3D through the material's `texture` pointer, which `t3d_model_free()` would then free through Tiny3D's cache: a change to the ownership of both, for T5a or later.

## 13. Costs

| Item | Cost | Source |
|---|---|---|
| The module's code and data | 8.9 KB of code (−Os) and 0.2 KB of data in the release build of the demo with every module function linked; T1's module was 3.3 KB. At −O2 it would be 12 KB: the module is compiled for size (cold code: a few calls per pass and model) | [link, T4] |
| A build without Tiny3D | nothing: the module is not compiled; the viewer's model code is under `#if ENGINE_T3D` | [link, T4] |
| Loading a model | its file, its blocks, its part table and its textures (section 3); 3.3 ms for the pane with its textures resident, 7.8 ms with both loaded [ares, T4] | |
| `model_draw()` of one model | two matrix commands, the mode push and pop, one block run per part and per material change, the draw flags; about 116 µs for the viewer's pane with a rotation matrix [ares, T4, indicative]; not measured apart on the console: the valley's whole frame (10 to 50 parts in one `model_draw_part_list()`, with the culling, the HUD and the relic) takes 1.3 to 2.3 ms of CPU [console, T4] (a static Tiny3D object with T1's raw blocks: 4.4 µs [console, T2]) | |
| A per-frame matrix | **`model_frame_matrices(n)` once for a loop of `n` objects** costs nothing that shows beside the matrix's own arithmetic (64 pillars 1.97 ms of CPU against 1.99 ms at T2). `model_frame_matrix()` called once per object costs the same where the linker keeps the module's ring code off the I-cache lines of libdragon's `rspq_block_run()` and of Tiny3D's matrix builder, and 3 to 8 µs more per call where it does not (64 pillars 2.27 to 2.46 ms in the build this was found in): the module's code is not pinned, so that figure moves with every link. Take a loop's matrices in one call, as `model_draw_objects()` does; T5a decides whether the module's per-object code is pinned | [console, T4] |
| A scrolled material | two state commands per run of its parts | design |
| Fog in a pass | one blender pass in the RDP mode; the fill's cost class "textured with fog", 1.81 ms per screen against 1.80 [console, T2] | |
| Point lights | each lengthens the RSP's time per vertex (section 5) | [console, T2] |
| A light per object | `model_light_set()` and one `model_light_reset()`: 11 to 14 µs per object [ares, L1, indicative]; the probe sample beside it about 85 µs per mover [ares, L1]: both **to be measured on the console** (the example's `PROBE` rows) | |
| A translucent part | a blended fill: 2.39 ms per screen against 1.80 [console, T2]; through a scene object, a pass | |

## 14. Troubleshooting

| Symptom | Cause and fix |
|---|---|
| A model draws nothing | the load failed (the log names why: the file, its version, a texture, the heap); or `model_draw()` outside a pass (logged once); or the matrix is `NULL` |
| `model_load` refused while a frame records | load in `on_init`, never in draw code |
| The console stops in `asset_load` or `sprite_load` | the heap is out at load (Tiny3D's loader asserts): load fewer models at once |
| Objects behind a translucent part disappear | it was drawn with `model_draw()` before them: translucent parts are `model_draw_translucent()`, after every opaque surface; a scene object needs `SCENE_OBJ_TRANSLUCENT` |
| A translucent part vanishes over the floor | it was drawn before the CPU path's floor, which then covered it (no Z write): draw it after (a scene object flagged translucent, or a pass in `on_post_draw`) |
| A model's colours look washed by fog it should not have | the pass's fog is the scene's: `.fog = false` for that pass |
| A Tiny3D object is darker than its CPU-path twin | no specular term and per-vertex light (section 7); a sun whose `sun_color` × `sun_intensity` passes 1 is clamped there on Tiny3D: keep the product at most 1, or brighten the object's vertex colours or bake its light |
| A point light reaches too far on Tiny3D | its tail beyond the radius (section 7): a smaller radius, `MODEL_POINT_SIZE_PER_RADIUS` lower, or `.point_lights = false` |
| A distant point light lights the wrong side, or a huge one ends early, on Tiny3D only | Tiny3D clamps a point light's view-space position to ±8,191 units and its size to 4,096 (section 7): leave such lights out of the scene's lights, or bake them |
| Every model scene object vanishes in a busy frame | `model_draw_objects()` takes their slots together and draws none when the frame has too few left (section 10): raise `MODEL_FRAME_MATRICES` |
| A block of your own drawn after a model shows the model's colours | the prim, env and blend colours are not restored after a model (section 4): set the ones your combiner reads in the block |
| An object's translucent parts look lit or fogged in an unlit or unfogged scene | its own pass takes the options of the frame's last pass begun before it (section 10): with two passes of different options, begin the one the objects should match last |
| `model_set_scroll` returns false | the log says why: no texture, a vertex effect, a clamped or non-power-of-two side |
| An object turned by the same angles faces another way than on the CPU path | Tiny3D's `t3d_mat4fp_from_srt_euler()` turns in another order: use `model_matrix_srt()` |
| More than 4 passes refused (`refused` in `model_stats()`) | scene objects with translucent parts each take a pass: fewer of them, or one pass of your own for them |
| In a part list, an opaque part is drawn over by what lies behind it | a translucent part listed before it turned Z writes off for the rest of the call (section 11): list translucent parts last |

## Source files

| File | Purpose |
|---|---|
| [src/model/model.h](../src/model/model.h) | the API |
| [src/model/model.c](../src/model/model.c) | Tiny3D's start, the pass and its bridges, the ring, the statistics |
| [src/model/model_file.c](../src/model/model_file.c) | models: load, free, draw, parts, scroll; the matrix builders |
| [src/model/model_object.c](../src/model/model_object.c) | scene objects that draw a model |
| [src/model/model_calc.h](../src/model/model_calc.h) | the pure arithmetic: options, boxes, the falloff, the scroll, the file header (host-tested, `tests/host/test_model_calc.c`) |
| [src/model/model_ring.c](../src/model/model_ring.c) | the ring's arithmetic (host-tested) |
| [src/model/model_t3d.h](../src/model/model_t3d.h), [src/model/model_internal.h](../src/model/model_internal.h) | the one header that includes Tiny3D's; what the module's files share ([TINY3D_INTEGRATION.md](TINY3D_INTEGRATION.md#how-the-module-works-inside)) |
| [src/scenes/valley_scene.c](../src/scenes/valley_scene.c) | a large model culled part by part, levels of detail, one part list a frame ([LARGE_SCENES.md](LARGE_SCENES.md)) |
| [examples/t3d/example_model.c](../examples/t3d/example_model.c) | the example's models |
| [examples/t3d/example_check.c](../examples/t3d/example_check.c) | the example's unattended checks |
| [examples/t3d/assets/blender/pane.py](../examples/t3d/assets/blender/pane.py) | the pane model's Blender script (translucent, scrolling water) |

# Models: Tiny3D Models in a Scene

A **model** is a file made in Blender and built into `rom:/models/<name>.t3dm` by the asset pipeline ([ASSET_PIPELINE.md](ASSET_PIPELINE.md)), drawn by Tiny3D, the engine's optional second render path ([RENDER_PATHS.md](RENDER_PATHS.md)). The engine's module `src/model/` (`model/model.h`) loads it safely, draws it inside a Tiny3D pass with the scene's camera, sun, point lights and fog, draws its translucent parts apart, scrolls its textures, and lets a scene object carry it. A game needs no Tiny3D header for any of it.

**Status (Phase 4 T4):** the model API, the pass options and the light and fog bridges, the scene-object helper, the statistics, models in the mesh viewer; verified in ares, not yet on the console. Culling by part, levels of detail and instance tables come with T5a; shadows and colliders from models with T5b; skinned and animated models with Phase 5.

**Contents:** [1. The API at a glance](#1-the-api-at-a-glance) · [2. A whole example](#2-a-whole-example) · [3. Loading and freeing](#3-loading-and-freeing) · [4. Drawing](#4-drawing) · [5. The pass and its options](#5-the-pass-and-its-options) · [6. The fog bridge](#6-the-fog-bridge) · [7. The light bridge](#7-the-light-bridge) · [8. Translucent parts](#8-translucent-parts) · [9. Scrolling textures](#9-scrolling-textures) · [10. Scene objects](#10-scene-objects) · [11. Parts, bounds and statistics](#11-parts-bounds-and-statistics) · [12. Limits](#12-limits) · [13. Costs](#13-costs) · [14. Troubleshooting](#14-troubleshooting)

Figures carry their source: **[ares, T4]** was measured in the emulator in this stage (its CPU timings are indicative only, its RDP costs nothing), **[console, T2]** on the Analogue 3D in stage T2 ([RENDER_PATHS.md](RENDER_PATHS.md#3-budgeting-a-frame-on-three-clocks)), **[link, T4]** read from this stage's linker output.

---

## 1. The API at a glance

Everything is in `model/model.h` (which includes `model/model_calc.h`, the module's pure arithmetic). Build a game with Tiny3D on: `GAME_T3D := 1` in its `game.mk`, or `make T3D=1` ([RENDER_PATHS.md](RENDER_PATHS.md#4-switching-tiny3d-on)).

| Call | Where | What it does |
|---|---|---|
| `bool model_start(void)` | `on_init` | Tiny3D up (once per run) and this scene's matrix ring; before loading or recording |
| `bool model_load(Model *m, const char *path)` | `on_init` | The file, its textures and its draw recorded into blocks; false: `m` empty, logged |
| `void model_free(Model *m)` | `on_cleanup` | Everything `m` holds, after the frames that still draw it; `m` empty |
| `bool model_pass_begin(cam, light)` / `model_pass_begin_ex(cam, light, &opts)` | `on_draw`, first | A Tiny3D pass with the frame's camera; light `NULL`: unlit; options: fog, point lights, dithering, anti-aliasing, cull |
| `void model_pass_end(void)` | after the pass's draws | Tiny3D's triangle sync, the TMEM owner reset |
| `void model_draw(m, matrix)` | in a pass | The opaque parts; the pass's state back afterwards |
| `void model_draw_translucent(m, matrix)` | in a pass, after everything opaque | The translucent parts, blended without Z writes |
| `const T3DMat4FP *model_draw_srt(m, &scale, &rot, &pos)` | in a pass | A ring slot built from scale, rotation and position, then `model_draw()`; returns the slot |
| `void model_draw_part(m, part, matrix)` | in a pass | One part with its material |
| `T3DMat4FP *model_frame_matrix(void)` / `model_frame_matrices(n)` | update or draw code | One or `n` matrix slots of this frame |
| `model_matrix_srt(out, &scale, &rot, &pos)` / `model_matrix_st(out, &scale, &pos)` | anywhere | Matrix builders in the engine's rotation order; scale and position alone at half the cost |
| `T3DMat4FP *model_matrix_alloc(void)` / `model_matrix_free(m)` | update code | A matrix of its own for an object that never moves; freed after the RDP |
| `int model_part_find(m, name)`, `model_part_name()`, `model_part_bounds()`, `model_part_translucent()` | anywhere | A model's parts: names, boxes, kinds |
| `int model_material_find(m, name)` / `bool model_set_scroll(m, material, s, t)` | update code | Scroll a material's texture on the engine's effect clock |
| `MODEL_OBJECT(&model)` in `SCENE_OBJECT(...)`, `int model_draw_objects(scene)` | `on_init`; in the pass | A scene object that draws a model; the pass draws them all |
| `void model_stats(ModelStats *out)` | anywhere | The module's heap, matrices, passes, refusals, triangles and vertices submitted |
| `void model_release(void)` | `on_cleanup`, last | The scene's ring back to the heap |

A `Model` is held by value: `data` (the module's, `NULL` when empty), `bounds` (`ModelBox`: the model's box in engine units around its origin), `parts`, `translucent_parts`, `materials`, `textures`, `triangles`, `vertices`, `file_bytes`. A zeroed `Model`, or one whose load failed, is empty: drawing and freeing it do nothing.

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
    // In the pass; the pass's state is back after it, so more Tiny3D drawing may follow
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

The example's debug build checks the API unattended with `make GAME=examples/t3d TOUR=1` (`example_check.c`): ten loads and frees of the lantern (`T3D_MODELS,...,heap_delta=0`), the pane's parts, boxes and scrolls (`T3D_PANE`, `T3D_PART`, `T3D_SCROLL`), a missing file (`T3D_MISSING`), a scroll at two clock times, the fog and point-light bridges, the point-light falloff (`T3D_CALIB`), two Reset Soaks, the RDP validator, `T3D_EXAMPLE,END`.

## 3. Loading and freeing

`model_load(&m, path)` in update code (a scene's `on_init`), after `model_start()`:

1. Refuses, leaving `m` empty and logging the reason in debug builds, when: a frame records (libdragon cannot record a block then: load in `on_init`, never in draw code); Tiny3D cannot start; the file is not in the ROM (`stat()`); its first four bytes are not `T3M` and Tiny3D's version (a stale file: rebuild; a compressed asset: models are not compressed); a material names a texture the ROM does not hold (`sprite_load()` would assert); the file has a skeleton or animations (Phase 5); it has more than `MODEL_MAX_MATERIALS` (64) materials; the heap has no room for its part table. Tiny3D's own loader asserts on a file it cannot allocate: keep a heap margin of the file's size.
2. Loads the file (`t3d_model_load()`), then records **one block per material**, holding that material's whole state (combiner, render mode, colours, textures, Tiny3D's draw flags; for a translucent material Z writes off), and **one block per part** (its vertex loads and triangles). Recording a material loads its textures: Tiny3D loads a texture at a material's first draw, which cannot happen while a frame records. Textures go into Tiny3D's texture cache, shared by every model that names the same file, reference-counted.
3. Fills the `Model`: counts, the box, the file's size.

Loading `m` again frees what it held first. A model loaded in one scene may be drawn by the next only if it was not freed; a scene frees what it loaded in its `on_cleanup`.

`model_free(&m)` hands all of it to `engine_call_after_rdp()` in **one call** (the blocks, the file, the texture references; Tiny3D frees a texture when its last model goes), so frames still queued may draw `m` safely. At most `ENGINE_AFTER_RDP_PER_FRAME` (32) such calls are taken per recorded frame: free models in update or cleanup code, where there is no limit. `m` is empty afterwards.

**Heap** [ares, T4]: the pane (1,937-byte file, 2 materials, 2 parts) takes 4,752 bytes with its textures already resident (another model holds them), 6,280 bytes when it loads both textures (two 32×32 CI4 sprites); the lantern (3,290-byte file) as T3 measured it by hand, about 4.4 KB with its texture. Beyond the file: about 300 to 600 bytes per block (one per material and per part; libdragon's block chunks start at 256 bytes), the part table (12 bytes per part, 20 per material), the textures. Ten loads and frees return the heap to the byte (`T3D_MODELS,...,heap_delta=0`); ten scene resets of the example return it too (a second soak reads 0; the first can read 8 bytes once, the allocator settling) [ares, T4].

## 4. Drawing

Every draw call works inside a pass (section 5) and draws nothing outside one (debug builds log it once).

- **`model_draw(&m, matrix)`** draws the opaque parts in file order. A material's block runs only when the material changes from the part before, so parts that share a material upload its texture once. Afterwards the pass's state is back: the RDP mode and combiner (libdragon's mode stack: `rdpq_mode_push()` before, `rdpq_mode_pop()` after), Tiny3D's draw flags, and its vertex effect. Further Tiny3D drawing in the pass, the module's or the game's own blocks, sees the pass as it was set, whatever the model's materials did (the old rule "draw models last" is gone).
- **The matrix** is any `T3DMat4FP` the RSP may read when it runs the draw, frames later ([RENDER_PATHS.md](RENDER_PATHS.md#per-frame-matrices-the-ring)): for a prop that never moves, one of its own, from `model_matrix_alloc()` written once (freed with `model_matrix_free()`, after the RDP); for one that moves, this frame's slot from `model_frame_matrix()`, written every frame. `model_frame_matrices(n)` hands out `n` consecutive slots in one call (an instance loop's). `NULL` draws nothing.
- **`model_draw_srt(&m, &scale, &rot, &pos)`** takes the slot and builds it: the per-frame variant in one call. It returns the slot, for `model_draw_translucent()` of the same object later in the frame.
- **The builders:** `model_matrix_srt()` turns by Euler angles in **the engine's order** (`mat4_from_srt()`: Y, then X, then Z), the order scene objects and the CPU path use; Tiny3D's own `t3d_mat4fp_from_srt_euler()` turns Z, then Y, then X, so the same angles give another orientation. `model_matrix_st()` takes scale and position only, without sines and cosines: half the cost (7.5 against 15 µs per object [console, T2]).
- **Scale 1 is the file's size:** a model is in engine units already (`MODEL_SCALE` per Blender unit; [ASSET_PIPELINE.md](ASSET_PIPELINE.md#3-units-and-axes)), its origin Blender's world origin.

## 5. The pass and its options

`model_pass_begin(cam, light)` is `model_pass_begin_ex(cam, light, NULL)`: the default options. Pass the frame's `scene_view_camera()` and `scene_view_light()`. A pass sets the whole RDP mode, the camera, the lights, the fog and Tiny3D's draw flags, every time: nothing of an earlier pass or a material leaks into it.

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

**A second pass in the frame** with the same camera keeps the first pass's view-projection and frustum (the module compares the matrices it holds with the camera's) and only attaches the viewport again. A pass still costs what [RENDER_PATHS.md](RENDER_PATHS.md#3-budgeting-a-frame-on-three-clocks) says (0.35 to 0.56 ms of CPU, most of it the textures the CPU path uploads again after it) [console, T2]: use one for the scene's opaque Tiny3D drawing and few others. `MODEL_PASSES_PER_FRAME` (4) is the ceiling.

## 6. The fog bridge

With fog on, the pass sets the RDP's fog blender (`RDPQ_FOG_STANDARD`, the CPU path's) and colour from the scene's `FogConfig`, and Tiny3D's fog range (`t3d_fog_set_range(near, far)`), which writes each vertex's fog amount into its shade alpha. Both paths fog **linearly in the view depth** between the same near and far distances, per vertex, interpolated by the RDP, so the same depth gets the same fog:

- the CPU path: `1 − (w − near) / (far − near)` from the vertex's clip-space w (`fog_calculate_factor()`), in floating point;
- Tiny3D: the same ramp computed from the clip-space z, which the projection makes linear in the view depth, in fixed point on the RSP: depth in whole clip-space units, the result in 8 bits.

**Measured** [ares, T4]: the example with fog from 100 to 500 units, the CPU pillar and the Tiny3D lantern side by side about 300 units from the camera: the fraction of fog colour read off the pictures is 0.50 on the pillar and 0.50 on the lantern's base (0.54 on its body, 0.44 on its roof, which stand nearer and farther), each to the 16-bit framebuffer's 5-bit steps (±0.05). Where they can differ: within a unit of depth and one 8-bit step of the factor; at the near plane, where Tiny3D clips with clamped depth while the CPU path rejects a triangle behind it; and on a material that reads its shade alpha (vertex alpha), which with fog on holds the fog amount instead (draw it in a pass with `.fog = false`).

Fog belongs to the pass: a model's own Fast64 fog switch is not used (the bridge decides for every material), and every pass sets Tiny3D's fog again, so neither a material nor an earlier pass leaks fog into a later pass.

## 7. The light bridge

A lit pass gives Tiny3D the scene's ambient colour, its sun (`LightConfig.direction`, `sun_color` × `sun_intensity`, light 0) and, with `.point_lights`, its point lights (the first `point_light_count`, active, with a radius; lights 1 to 4). Tiny3D lights **per vertex, diffuse only**: no specular highlight (the CPU path's Blinn-Phong term), no flat shading per face (a flat-looking Tiny3D surface needs its own vertices per face, as the importer writes for hard edges). A CPU-path mesh with specular or flat groups and the same shape on Tiny3D do not look the same; bake what does not move into vertex colours and draw it unlit.

**The point lights' falloff.** The CPU path lights a vertex at distance *d* from a light of radius *r* and intensity *I* with *I* (1 − (d/r)²)², nothing beyond *r* (`lighting.c`). Tiny3D's microcode (`rsp_tiny3d.rspl`, `pointLight`) lights it with min(1, (s / 2d)²) for the size *s* that `t3d_light_set_point()` takes: full light within *s*/2, the inverse square beyond, never zero. The bridge passes *s* = `MODEL_POINT_SIZE_PER_RADIUS` × *r*, with **`MODEL_POINT_SIZE_PER_RADIUS` = 0.65**, the value that brings the curves nearest (least squares over 0 to 1.5 *r*, each distance weighted by the ring of floor at it; 0.64 to 0.66 fit alike; the host test recomputes it). An intensity up to 1 dims the light's colour; above 1 it widens the light (*s* grows with √*I*, so the tail grows with *I*), because Tiny3D's colour cannot exceed 255 per channel.

| *d* / *r* | 0 | 0.25 | 0.33 | 0.38 | 0.54 | 0.75 | 1.0 | 1.5 |
|---|---|---|---|---|---|---|---|---|
| CPU path | 1.00 | 0.88 | 0.80 | 0.73 | 0.50 | 0.19 | 0 | 0 |
| Tiny3D | 1.00 | 1.00 | 1.00 | 0.73 | 0.36 | 0.19 | 0.11 | 0.05 |

**Measured** [ares, T4]: four white quads, each lit only by a white point light of size 100 straight in front of it at 40, 60, 80 and 120 units (the example's `T3D_CALIB` step), read 224, 144, 88 and 40 out of 255. Against the nearest quad (fully lit by the formula), the others are 0.64, 0.39 and 0.18 where the formula gives 0.69, 0.39 and 0.17: the factor of 2 in the formula holds to the framebuffer's steps. The fully lit quad reads 0.88, not 1.0: Tiny3D's packed normals and fixed-point light arithmetic leave a fully lit surface about 10 % darker than the CPU path's (not measured for the sun, which shares that arithmetic).

The tail beyond *r* lights what the CPU path leaves dark (11 % at *r*), and point lights cost the RSP time per vertex (section 5): for a few lights that matter, bridge them; for many small ones, bake them or set `.point_lights = false` for the pass of distant scenery.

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
- **Limits:** the texture must repeat along a scrolled side (Clamp off, a power-of-two side; a mirrored side repeats every two images); a material with a vertex effect of its own (Fast64's texture generation) cannot scroll; the material's texture coordinates must stay within ±(1,024 − the texture's size) texels, because Tiny3D's sum saturates at ±1,024 texels. `model_set_scroll()` returns false and logs why. Fast64's own scroll settings are not read by the importer.
- **Rejected:** a tile command per draw outside per-material blocks (the module would have to repeat Tiny3D's tile setup and the TMEM layout of its uploads, per material and frame); Tiny3D's `tileCb` (draws sent every frame only).
- **Verified** [ares, T4]: the example's tour draws the pane's frame with its stone scrolled at 4 texels per second, the clock held at 0 s and then at 2 s; the lintel's brick joints move by half a brick (8 of the texture's 16-texel bricks), as the CPU path's arithmetic gives.

## 10. Scene objects

A `SceneObject` draws a model when its `on_draw` is `model_object_draw` and its `data` the `Model` (static storage): `MODEL_OBJECT(&model)` inside `SCENE_OBJECT(...)` sets both. Its `position`, `rotation` and `scale` place it, in the engine's rotation order. `SceneObject` stays 80 bytes.

- **In the scene's pass**, `model_draw_objects(scene)` draws the opaque parts of every visible model object, with one ring slot each taken in one call (scale and position alone when the object is not turned).
- **Then the engine calls each object's `on_draw`** (after `on_draw`, among the CPU path's objects): it draws what the batch did not, in a pass of its own: an object's translucent parts, or the whole model of an object the batch did not draw (a scene that never calls `model_draw_objects()`, or an object added after it; debug builds hint once). Flag an object with translucent parts `SCENE_OBJ_TRANSLUCENT`: the engine calls it after every opaque object, back to front with the scene's other translucent objects. Each such pass costs a pass and counts against `MODEL_PASSES_PER_FRAME`: keep these objects few, or draw them in one pass of your own after the CPU path (`on_post_draw`, before the HUD; a scene with a colour grade then draws the grade itself, `grade_set_deferred()`).
- **The ring** is not freed for the game at scene end: call `model_release()` in `on_cleanup`. A call from the engine's scene code would need an engine-to-module dependency the optional module must not have (it would link the module into every Tiny3D build; RENDER_PATHS.md section 8); a scene that forgets it leaves its 26 KB to the next scene, which reuses them.
- **Not yet:** shadows of model objects (T5b), culling (T5a), colliders from a model's box (T5b; `model_box_transform()` gives the world box today).

## 11. Parts, bounds and statistics

- **Parts** are Tiny3D's objects: one per Blender object and material, in the file's order (the importer orders them by name and puts translucent ones after opaque ones). `model_part_name()` is the Blender object's name, shared by its parts of each material; `model_part_find()` returns the first part of a name. `model_draw_part()` draws one (with its material, opaque or translucent): what T5a's chunk culling draws.
- **Bounds:** `Model.bounds` and `model_part_bounds()` are `ModelBox`es in engine units around the model's origin, from the file. `model_calc.h` turns them into what culling needs: `model_box_center()`, `model_box_radius2()` (the bounding sphere's squared radius) and `model_box_transform(&box, matrix.m)` (the world box after an affine matrix: exact for scale and translation, the smallest box around the turned one otherwise). The pane: the model −48..48 / 0..154 / −9..9, its water part −32..32 / 6..141 / 0..0 [ares, T4].
- **`model_stats()`** adds to T1's state (heap, matrices, passes, refusals) what `model_draw*()` submitted: `triangles`, `vertices` (transformed) and `draws` in the current frame so far, and `triangles_last`, `vertices_last`, `draws_last` for the frame before. Geometry a game draws with Tiny3D's own calls is not counted. The example: 182 triangles, 380 vertices, 4 draws a frame [ares, T4].
- **The mesh viewer** lists `rom:/models/*.t3dm` after the meshes in builds with Tiny3D on and shows a model's counts, load time, heap and box ([VIEWER.md](VIEWER.md)).

## 12. Limits

| Limit | Value | Where |
|---|---|---|
| Materials per model | `MODEL_MAX_MATERIALS`, 64 (at most 255) | `model.h` (`#ifndef`) |
| Point lights bridged | the scene's first `MAX_POINT_LIGHTS` (4), with the sun 5 of Tiny3D's 7 | `lighting.h` |
| The falloff constant | `MODEL_POINT_SIZE_PER_RADIUS`, 0.65 | `model_calc.h` (`#ifndef`) |
| A scrolled texture's repeat | up to 1,024 texels; coordinates within ±(1,024 − its size) | `model_calc.h` |
| Passes, matrices | `MODEL_PASSES_PER_FRAME`, `MODEL_FRAME_MATRICES`, `MODEL_RING_DEPTH` | `model.h` ([RENDER_PATHS.md](RENDER_PATHS.md#limits-and-options)) |
| Model file | Tiny3D's version 4 (`MODEL_T3DM_VERSION`), uncompressed, no skeleton or animation | `model_t3d.h` |

**Not in this stage:** instance tables, levels of detail and culling for models (T5a); shadows and colliders from models (T5b); skinned and animated models (Phase 5); **a texture cache shared by the two paths**: a sprite used by a CPU-path mesh and a Tiny3D model is loaded twice today (the engine's texture slots and Tiny3D's own cache, keyed by the path's hash). Sharing it would take a resolver hook in Tiny3D's `set_texture()` (Tiny3D has none at the pin: its `dynTextureCb` serves only Fast64's texture references) or loading the sprites into the module's own cache before recording and handing them to Tiny3D through the material's `texture` pointer, which `t3d_model_free()` would then free through Tiny3D's cache: a change to the ownership of both, for T5a or later.

## 13. Costs

| Item | Cost | Source |
|---|---|---|
| The module's code and data | 8.9 KB of code (−Os) and 0.2 KB of data in the release build of the demo with every module function linked; T1's module was 3.3 KB. At −O2 it would be 12 KB: the module is compiled for size (cold code: a few calls per pass and model) | [link, T4] |
| A build without Tiny3D | nothing: the module is not compiled; the viewer's model code is under `#if ENGINE_T3D` | [link, T4] |
| Loading a model | its file, its blocks, its part table and its textures (section 3); 3.3 ms for the pane with its textures resident, 7.8 ms with both loaded [ares, T4] | |
| `model_draw()` of one model | two matrix commands, the mode push and pop, one block run per part and per material change, the draw flags; about 116 µs for the viewer's pane with a rotation matrix [ares, T4, indicative]: **to be measured on the console** (a static Tiny3D object with T1's raw blocks: 4.4 µs [console, T2]) | |
| A scrolled material | two state commands per run of its parts | design |
| Fog in a pass | one blender pass in the RDP mode; the fill's cost class "textured with fog", 1.81 ms per screen against 1.80 [console, T2] | |
| Point lights | each lengthens the RSP's time per vertex (section 5) | [console, T2] |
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
| A Tiny3D object is darker than its CPU-path twin | no specular term, per-vertex light, about 10 % less at full light (section 7); brighten its vertex colours or bake its light |
| A point light reaches too far on Tiny3D | its tail beyond the radius (section 7): a smaller radius, `MODEL_POINT_SIZE_PER_RADIUS` lower, or `.point_lights = false` |
| `model_set_scroll` returns false | the log says why: no texture, a vertex effect, a clamped or non-power-of-two side |
| An object turned by the same angles faces another way than on the CPU path | Tiny3D's `t3d_mat4fp_from_srt_euler()` turns in another order: use `model_matrix_srt()` |
| More than 4 passes refused (`refused` in `model_stats()`) | scene objects with translucent parts each take a pass: fewer of them, or one pass of your own for them |

## Source files

| File | Purpose |
|---|---|
| [src/model/model.h](../src/model/model.h) | the API |
| [src/model/model.c](../src/model/model.c) | Tiny3D's start, the pass and its bridges, the ring, the statistics |
| [src/model/model_file.c](../src/model/model_file.c) | models: load, free, draw, parts, scroll; the matrix builders |
| [src/model/model_object.c](../src/model/model_object.c) | scene objects that draw a model |
| [src/model/model_calc.h](../src/model/model_calc.h) | the pure arithmetic: options, boxes, the falloff, the scroll, the file header (host-tested, `tests/host/test_model_calc.c`) |
| [src/model/model_ring.c](../src/model/model_ring.c) | the ring's arithmetic (host-tested) |
| [examples/t3d/example_model.c](../examples/t3d/example_model.c) | the example's models |
| [examples/t3d/example_check.c](../examples/t3d/example_check.c) | the example's unattended checks |
| [examples/t3d/assets/blender/pane.py](../examples/t3d/assets/blender/pane.py) | the pane model's Blender script (translucent, scrolling water) |

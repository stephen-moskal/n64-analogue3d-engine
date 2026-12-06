# Models: Tiny3D Models in a Scene

A **model** is a file made in Blender and built into `rom:/models/<name>.t3dm` by the asset pipeline ([ASSET_PIPELINE.md](ASSET_PIPELINE.md)), drawn by Tiny3D, the engine's optional second render path ([RENDER_PATHS.md](RENDER_PATHS.md)). The engine's module `src/model/` (`model/model.h`) loads it safely, draws it inside a Tiny3D pass with the scene's camera, sun, point lights and fog, draws its translucent parts apart, scrolls its textures, lets a scene object carry it, casts its shadow through the CPU path and gives the collision world its parts' shapes. A game needs no Tiny3D header for any of it.

**Status (Phase 4 T5b):** the model API, the pass options and the light and fog bridges, the scene-object helper, the statistics, models in the mesh viewer (T4: verified on the Analogue 3D on 2026-12-05, [BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · T4"); since T5a the engine's culling, levels of detail and instance tables for models: **scenery**, one large model drawn by part ([section 12](#12-scenery-one-large-model-drawn-by-part)), **instance tables**, many copies of small models ([section 13](#13-instance-tables-many-copies-of-small-models)), and **LOD chains** of models ([section 14](#14-lod-chains)); since T5b **shadows of models**, blobs from their boxes and projected shadows of proxy meshes, on the floor and on other ground ([section 15](#15-shadows-of-models)), **colliders from a model's parts** ([section 16](#16-colliders-from-a-models-parts)) and **parts that are never drawn** ([section 17](#17-parts-that-are-not-drawn)), verified on the Analogue 3D on 2026-12-06 ([BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · T5b"). Skinned and animated models come with Phase 5; what else the phase leaves for later, with the rule until then: [RENDER_PATHS.md](RENDER_PATHS.md#what-is-not-built-and-the-rule-until-it-is).

**A large scene** drawn from one model of many parts, culled and with levels of detail chosen per frame, the shrine valley as the worked example: [LARGE_SCENES.md](LARGE_SCENES.md). How the module works inside, for a maintainer: [TINY3D_INTEGRATION.md](TINY3D_INTEGRATION.md#how-the-module-works-inside).

**Contents:** [1. The API at a glance](#1-the-api-at-a-glance) · [2. A whole example](#2-a-whole-example) · [3. Loading and freeing](#3-loading-and-freeing) · [4. Drawing](#4-drawing) · [5. The pass and its options](#5-the-pass-and-its-options) · [6. The fog bridge](#6-the-fog-bridge) · [7. The light bridge](#7-the-light-bridge) · [8. Translucent parts](#8-translucent-parts) · [9. Scrolling textures](#9-scrolling-textures) · [10. Scene objects](#10-scene-objects) · [11. Parts, bounds and statistics](#11-parts-bounds-and-statistics) · [12. Scenery](#12-scenery-one-large-model-drawn-by-part) · [13. Instance tables](#13-instance-tables-many-copies-of-small-models) · [14. LOD chains](#14-lod-chains) · [15. Shadows of models](#15-shadows-of-models) · [16. Colliders from a model's parts](#16-colliders-from-a-models-parts) · [17. Parts that are not drawn](#17-parts-that-are-not-drawn) · [18. Limits](#18-limits) · [19. Costs](#19-costs) · [20. Troubleshooting](#20-troubleshooting)

Figures carry their source: **[ares, T4]** / **[ares, T5a]** were measured in the emulator in those stages (CPU timings indicative only, the RDP costs nothing), **[console, T4]** on the Analogue 3D in T4's sitting ([BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · T4"), **[console, T5a]**, **[console, L1]** and **[console, T5b]** in the sittings of 2026-12-06 ("Phase 4 · T5a and L1", "Phase 4 · T5b"), **[console, T2]** on the Analogue 3D in stage T2 ([RENDER_PATHS.md](RENDER_PATHS.md#3-budgeting-a-frame-on-three-clocks)), **[link, T4]** / **[link, T5a]** read from those stages' linker output.

---

## 1. The API at a glance

Everything is in `model/model.h` (which includes `model/model_calc.h`, the module's pure arithmetic). Build a game with Tiny3D on: `GAME_T3D := 1` in its `game.mk` (always on), `GAME_T3D_DEFAULT := 1` (on unless `make T3D=0`: the demo's choice), or `make T3D=1` ([RENDER_PATHS.md](RENDER_PATHS.md#4-switching-tiny3d-on)).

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
| `bool model_set_material(m, material, &opts)` / `void model_draw_outline(m, part, matrix, color, size)` | update code (not while a frame records); in a pass | What a Fast64 material cannot say: additive blending, cel shading, a colour set per draw; and an outline around a part or a model (M1, [MATERIALS.md](MATERIALS.md)) |
| `MODEL_OBJECT(&model)` in `SCENE_OBJECT(...)`, `int model_draw_objects(scene)` | `on_init`; in the pass | A scene object that draws a model; the pass draws them all |
| `void model_stats(ModelStats *out)` | anywhere | The module's heap, matrices, passes, refusals, triangles and vertices submitted; this frame's and the frame before's |
| `void model_release(void)` | `on_cleanup`, last | The scene's ring back to the heap |
| `model_scenery_build()`, `model_scenery_draw()`, `_draw_translucent()`, `_free()` (`model/model_scenery.h`) | `on_init`; in the pass; `on_cleanup` | One large model drawn by part: culled per part, levels of detail per object, one part list a frame ([section 12](#12-scenery-one-large-model-drawn-by-part)) |
| `model_instances_init()`, `_add_model()` / `_add_chain()`, `_add()`, `_set()`, `_draw()`, `_draw_translucent()`, `_free()` (`model/model_instances.h`) | `on_init`; update code; in the pass; `on_cleanup` | Many copies of small models: culled, levels chosen, grouped by model, matrices in one ring call ([section 13](#13-instance-tables-many-copies-of-small-models)) |
| `model_lod_chain_load()`, `_add()`, `_set_ratio()`, `_free()` (`model/model_instances.h`) | `on_init`; `on_cleanup` | Up to four models as the levels of one object, from `<name>.t3dm`, `<name>_lod1.t3dm` ... ([section 14](#14-lod-chains)) |
| `SceneObject.mesh` of a `MODEL_OBJECT` | `on_init` | Its shadow proxy: never drawn, cast by the scene's shadow pass with `SCENE_OBJ_CASTS_SHADOW` ([section 15](#15-shadows-of-models)) |
| `bool model_shadow_caster(&caster, m, part, proxy, &world)`, `bool model_shadow_box(&mesh, m, part)` (`model/model_shadow.h`) | anywhere; `on_init` | A CPU-path `ShadowCaster` from a model's box and its float matrix (a blob, or the proxy projected); a box mesh as the proxy without an asset ([section 15](#15-shadows-of-models)) |
| `int model_colliders_add(world, m, &placement, &def, handles, max)`, `model_colliders_remove()`, `int model_object_collider(scene, index, &def)` (`model/model_collider.h`) | `on_init`; `on_cleanup` | Boxes or spheres in a collision world from a model's parts (by index, the whole model, or every part of a name prefix), placed by its matrix; one that moves with a model scene object ([section 16](#16-colliders-from-a-models-parts)) |
| `int model_hide_parts(m, prefix)`, `model_hidden_parts()`, `model_part_next()`, `model_part_box()`, `model_part_label()` (`model/model_parts.h`) | `on_init`, right after the load | Parts that are never drawn (a collider's shape, `col_...`), still found by name ([section 17](#17-parts-that-are-not-drawn)) |

A `Model` is held by value: `data` (the module's, `NULL` when empty), `bounds` (`ModelBox`: the model's box in engine units around its origin), `parts`, `translucent_parts`, `materials`, `textures`, `triangles`, `vertices`, `file_bytes`. A zeroed `Model`, or one whose load failed, is empty: drawing and freeing it do nothing. **Start from `MODEL_EMPTY` or static storage:** `model_load()` frees what the `Model` holds first, so a local or `malloc`'d `Model` left uninitialised hands it a garbage pointer, freed later in a deferred call where the crash no longer points at the cause (`Model m = MODEL_EMPTY;`, `*p = MODEL_EMPTY;`). **Do not copy a loaded `Model`:** both copies point at one `ModelData`, and freeing both frees it twice; pass a pointer.

## 2. A whole example

`examples/t3d/example_model.c` is everything the Tiny3D example writes for its two models: a lantern drawn with a matrix of its own and again as a scene object, a water pane whose water is translucent and scrolls, and a row of lanterns and a pane behind them from one instance table ([section 13](#13-instance-tables-many-copies-of-small-models)). Build it with `libdragon make GAME=examples/t3d` → `t3d-debug.z64`.

Loading, in the scene's `on_init` after `model_start()`. A missing file leaves its model empty and logs why; the game goes on:

```c examples/t3d/example_model.c
    model_load(&lantern, EXAMPLE_LANTERN_PATH);
    model_load(&pane, EXAMPLE_PANE_PATH);
    model_set_scroll(&pane, model_material_find(&pane, "pane_water"), WATER_FLOW_S, WATER_FLOW_T);
```

A static prop gets a matrix of its own, written once (the cheapest object to draw), and the same placement as floats for its shadow ([section 15](#15-shadows-of-models)); scene objects carry the models: the translucent pane is flagged so that the engine draws its water after every opaque object, and the lantern casts a shadow from its proxy:

```c examples/t3d/example_model.c
    const vec3_t one = {1.0f, 1.0f, 1.0f}, turn = {0.0f, LANTERN_YAW, 0.0f}, at = {0.0f, FLOOR_Y, 0.0f};
    lantern_matrix = model_matrix_alloc();
    if (lantern_matrix) model_matrix_srt(lantern_matrix, &one, &turn, &at);
    mat4_from_srt(&lantern_world, &one, turn.x, turn.y, turn.z, &at);
    // Scene objects: the pass draws their opaque parts (model_draw_objects), the
    // engine the pane's water after every opaque object (SCENE_OBJ_TRANSLUCENT).
    // The lantern's mesh is its shadow proxy: never drawn, cast by the scene's
    // shadow pass (SCENE_OBJ_CASTS_SHADOW)
    scene_add_object(scene, &SCENE_OBJECT(
        .position = {150.0f, FLOOR_Y, -90.0f}, .rotation = {0.0f, -0.8f, 0.0f}, .scale = {0.8f, 0.8f, 0.8f},
        .flags = SCENE_OBJ_CASTS_SHADOW, .mesh = &lantern_proxy, MODEL_OBJECT(&lantern)));
    scene_add_object(scene, &SCENE_OBJECT(
        .position = {70.0f, FLOOR_Y, 80.0f}, .flags = SCENE_OBJ_TRANSLUCENT, MODEL_OBJECT(&pane)));
```

Drawing, in the scene's pass at the start of `on_draw` (`examples/t3d/example_scene.c`):

```c examples/t3d/example_scene.c
        example_models_draw();          // the lantern, the row's opaque parts
        example_world_draw();           // the gate (its collider parts hidden)
        model_draw_objects(scene);      // the opaque parts of the scene's model objects
```

where `example_models_draw()` draws the lantern with one call (and the row with another, section 13):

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

The example's debug build checks the API unattended with `make GAME=examples/t3d TOUR=1` (`example_check.c`): ten loads and frees of the lantern (`T3D_MODELS,...,heap_delta=0`), the pane's parts, boxes and scrolls (`T3D_PANE`, `T3D_PART`, `T3D_SCROLL`), a missing file (`T3D_MISSING`), a scroll at two clock times, the fog and point-light bridges, the point-light falloff (`T3D_CALIB`), LOD chains, a full instance table of three kinds drawn ordered and in table order, and a scenery, then a table of more moving lanterns than the frame's ring holds (`T3D_SHORT,...,ok=1`: the ones past its slots left out, the rest in one batch), all freed to the byte (`T3D_CHAIN`, `T3D_TABLE`, `T3D_TABLE_DRAW`, `T3D_TABLE_FREE,heap_delta=0`), since T5b the shadows and colliders of models (the slope's blob where it must be, `T3D_SHADOW_GROUND,...,ok=1`; the proxy in the model's units, `T3D_PROXY,...,ok=1`; what each kind of shadow costs, `T3D_SHADOW_COST` rows, each with `ok=1` when it drew what it must; where each view's CPU time goes, `T3D_PROFILE` rows (the profiler's shadows, mesh, floor and objects slots, averaged); the geometry blocks of the ramp and the proxies, `T3D_BLOCKS`; the gate's hidden parts, its colliders, the ball between its posts and a collision that must and one that must not happen, `T3D_GATE,...,ok=1`, `T3D_QUERY`; a moving model object's collider, `T3D_MOVER,...,ok=1`; pictures of the Shadows view in both modes and of the Gate view), two Reset Soaks, the RDP validator in the Shadows view (as the scene is, with the fog, with the point light and projected shadows: `T3D_VALIDATOR` rows), `T3D_EXAMPLE,END`.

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

*The fog bridge on the console (T4's sitting, 2026-12-05): the example's `T3D_BRIDGE` fog step, fog from 100 to 500 units. The pillar (CPU path) and the lantern, the cube and the pane (Tiny3D) stand about 300 units from the camera and take the same fraction of fog colour.*

## 7. The light bridge

A lit pass gives Tiny3D the scene's ambient colour, its sun (`LightConfig.direction`, `sun_color` × `sun_intensity`, light 0) and, with `.point_lights`, its point lights (the first `point_light_count`, active, with a radius; lights 1 to 4). Tiny3D lights **per vertex, diffuse only**: no specular highlight (the CPU path's Blinn-Phong term), no flat shading per face (a flat-looking Tiny3D surface needs its own vertices per face, as the importer writes for hard edges). A CPU-path mesh with specular or flat groups and the same shape on Tiny3D do not look the same; bake what does not move into vertex colours and draw it unlit.

**The point lights' falloff.** The CPU path lights a vertex at distance *d* from a light of radius *r* and intensity *I* with *I* (1 − (d/r)²)², nothing beyond *r* (`lighting.c`). Tiny3D's microcode (`rsp_tiny3d.rspl`, `pointLight`) lights it with min(1, (s / 2d)²) for the size *s* that `t3d_light_set_point()` takes: full light within *s*/2, the inverse square beyond, never zero. The bridge passes *s* = `MODEL_POINT_SIZE_PER_RADIUS` × *r*, with **`MODEL_POINT_SIZE_PER_RADIUS` = 0.65**, the value that brings the curves nearest (least squares over 0 to 1.5 *r*, each distance weighted by the ring of floor at it; 0.64 to 0.66 fit alike; the host test recomputes it). An intensity up to 1 dims the light's colour; above 1 it widens the light (*s* grows with √*I*, so the tail grows with *I*), because Tiny3D's colour cannot exceed 255 per channel.

| *d* / *r* | 0 | 0.25 | 0.33 | 0.38 | 0.54 | 0.75 | 1.0 | 1.5 |
|---|---|---|---|---|---|---|---|---|
| CPU path | 1.00 | 0.88 | 0.80 | 0.73 | 0.50 | 0.19 | 0 | 0 |
| Tiny3D | 1.00 | 1.00 | 1.00 | 0.73 | 0.36 | 0.19 | 0.11 | 0.05 |

**Measured** [ares, T4]: four white quads, each lit only by a white point light of size 100 straight in front of it at 40, 60, 80 and 120 units (the example's `T3D_CALIB` step), read 224, 144, 88 and 40 in the pictures (the 16-bit framebuffer keeps 5 bits per channel: a step is 8, full white 248); the console's picture reads the same four values [console, T4]. Against the nearest quad (fully lit by the formula), the others are 0.64, 0.39 and 0.18 where the formula gives 0.69, 0.39 and 0.17: the factor of 2 in the formula holds to the framebuffer's steps. The nearest quad's 224 rather than 248 is what the test's geometry gives, not a measured difference between the paths: the light stands 40 units in front of the centre of a quad 20 units wide, so the corners, where the light is computed, see it at a cosine of 0.943; Tiny3D's packed normal rounds each component to a step of 1/15.5 (1/31.5 for y) and holds the quad's 1.0 as 15/15.5 = 0.968; 0.943 × 0.968 = 0.91 of full white falls on the framebuffer's step 28 of 31, 224. No CPU-path surface was measured beside it, so whether the two paths differ at full light is not established; the packed normal's rounding, up to 3 % of a component, is the one difference known.

![The point-light bridge on the console: an orange point light between the CPU-path pillar and the Tiny3D lantern lights the pillar's side, the lantern's lamp and base, and the floor beneath them](images/t4-point-light-a3d.png)

*The point-light bridge on the console (T4's sitting, 2026-12-05): the example's `T3D_BRIDGE` point step, one orange light of radius 220 and intensity 1.5 between the pillar (CPU path) and the lantern (Tiny3D). The floor is the CPU path's, lit per vertex of its tiles.*

The tail beyond *r* lights what the CPU path leaves dark (11 % at *r*), and point lights cost the RSP time per vertex (section 5): for a few lights that matter, bridge them; for many small ones, bake them or set `.point_lights = false` for the pass of distant scenery.

**The sun's brightness: a known gap.** Tiny3D takes a light's colour as 8 bits per channel. The bridge passes the sun as `sun_color` × `sun_intensity` clamped to 255 per channel (`rgba8()` in `src/model/model.c`), while the CPU path multiplies by the intensity unclamped (`LightConfig.sun_intensity` runs from 0 to 2, `lighting.h`). Where the product passes 1 on a channel, the Tiny3D surface's sun term is darker than the CPU path's by up to the intensity: a white sun at intensity 1.5 lights a Tiny3D surface with two thirds of what a CPU-path surface gets (both paths still saturate the final colour at full white). The engine's atmosphere presets keep the intensity at 1 or below; a scene that draws on both paths keeps `sun_intensity` times the brightest channel of `sun_color` at most 1, or accepts the difference. Tiny3D's `t3d_light_set_exposure()` (a factor on the lit colour, applied before its clamp) is how a later stage could carry the excess: every light colour divided by it, the exposure multiplied by it. T4 does not do that.

**Point-light limits** (Tiny3D's `t3d_light_set_point()`, `t3d.c:278-310` at the pin):

- **Position:** the light's position is taken into view space and stored in 16 bits at a quarter of a unit, clamped to **±8,191 units** from the camera along each view axis: a light farther than that along an axis lights the scene as if it stood at the clamp. The CPU path has no such limit; a point light that matters is near the camera anyway, but a large level's distant torches can be wrong on Tiny3D (leave them out of the scene's lights, or bake them).
- **Size:** the size Tiny3D takes is clamped to **4,096 units**. With `MODEL_POINT_SIZE_PER_RADIUS` at 0.65 that is a radius of about **6,300 units**; an intensity above 1 widens the size by √*I* and lowers the largest radius that is carried whole (about 4,450 units at intensity 2). A larger light is drawn with size 4,096: full light to 2,048 units and the same inverse-square tail beyond.

**A light per object (L1).** A model can be lit as the place it stands in is lit: sample the scene's light probes at it (`light_probe_sample()`, [LIGHTING.md](LIGHTING.md), "Light probes"), then `model_light_set(&sample)` before its `model_draw()` and `model_light_reset()` after the last such object. The sample's ambient and its one directional key replace the pass's ambient and sun; the key goes into Tiny3D's light 0 when the pass has a sun, else into the slot after the point lights, which keep their places. A direction that is not finite or has no length means ambient only; a colour that is not finite counts as 0; a channel above 1 is drawn as 1. This takes the game's own draw loop: `model_draw_objects()` draws every model scene object with the pass's light and has no hook between objects, and the translucent parts the engine draws later get the scene's light. A lamp baked into the probes must not also be one of the pass's point lights, or it is counted twice. Both calls are marked `MODEL_HOT` and, with Tiny3D's three light setters, are in the pinned model block ([HARDWARE.md](HARDWARE.md#cpu-caches-and-code-placement)).

## 8. Translucent parts

A part is translucent when its material blends (Fast64's Transparent render modes; the build's `MODEL_MAT` row says `class=translucent`). The model's `translucent_parts` counts them.

- `model_draw()` draws only the opaque parts; **`model_draw_translucent(&m, matrix)`** draws the translucent ones, blended, with **Z read and no Z write**: what is drawn behind them later still shows. Draw them after every opaque surface of the frame, the CPU path's included: in a pass after the CPU path's opaque objects, or as a scene object flagged `SCENE_OBJ_TRANSLUCENT` (section 10), which the engine draws after every opaque object, back to front among the scene's translucent objects.
- **Order among translucent objects:** a scenery orders its translucent parts and an instance table its translucent instances back to front by their spheres' centres (sections 12 and 13); between separate draws (two models, a model and the CPU path's translucent objects) the order is the game's: draw the farthest first.
- **The design:** each material is recorded into a block of its own at load, and a translucent material's block ends with Z writes off (`rdpq_mode_zbuf(true, false)`); Tiny3D's importer leaves Z update to the frame's mode ([TINY3D_FINDINGS.md](TINY3D_FINDINGS.md), R3). The draw's mode pop turns Z writes back on. Each part is a block of its own too, so any subset of parts can be drawn, in any pass.
- **Rejected:** one block per model with a filter at draw time (Tiny3D's `filterCb` works only for draws sent every frame, 25 µs per object without a block [console, T0]); patching each material's render mode in the loaded file (an opaque material after a translucent one would not turn Z writes back on, the importer's mode mask has no Z-update bit); sorting by part inside `model_draw()` (the scenery and the instance tables sort their own lists, T5a).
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

- **In the scene's pass**, `model_draw_objects(scene)` draws the opaque parts of every visible model object (`SceneObject.visible` set, a loaded model with opaque parts; there is no frustum test: for many copies of a model, culled, with levels of detail, use an instance table, [section 13](#13-instance-tables-many-copies-of-small-models)), with one ring slot each taken in one call (scale and position alone when the object is not turned). Outside a pass it draws nothing and returns 0 (logged once).
- **All or nothing:** when fewer slots are left of the frame's `MODEL_FRAME_MATRICES` (128) than there are visible model objects with opaque parts (the slots the frame's other draws took count), `model_draw_objects()` draws none of them and returns 0 (debug builds log the limit once). The engine's call of each object then tries a pass of its own per object, a pass and a slot each, so few if any are drawn. Keep `MODEL_FRAME_MATRICES` above the frame's moving objects plus its model objects (`model_stats()`: `matrices_peak`).
- **Then the engine calls each object's `on_draw`** (after `on_draw`, among the CPU path's objects): it draws what the batch did not, in a pass of its own: an object's translucent parts, or the whole model of an object the batch did not draw (a scene that never calls `model_draw_objects()`, or an object added after it; debug builds hint once). Flag an object with translucent parts `SCENE_OBJ_TRANSLUCENT`: the engine calls it after every opaque object, back to front with the scene's other translucent objects. Each such pass costs a pass and counts against `MODEL_PASSES_PER_FRAME`: keep these objects few, or draw them in one pass of your own after the CPU path (`on_post_draw`, before the HUD; a scene with a colour grade then draws the grade itself, `grade_set_deferred()`).
- **That pass looks like the scene's:** it takes the options of the frame's last pass begun before it (`model_pass_begin_ex()`'s `ModelPassOpts`: fog, point lights, dithering, anti-aliasing, cull) and is unlit when that pass was (its light `NULL`), so the translucent parts of objects in an unlit, unfogged or dithered scene come out unlit, unfogged or dithered like their opaque parts. In a frame that has begun no pass it uses the defaults and the scene's light (`scene_view_light()`, which the engine hands each object's `on_draw`). A scene with two passes of different options gets the options of the later one: begin the pass whose look the objects should share last, or draw the objects' translucent parts yourself (`model_draw_translucent()` in a pass of your own).
- **The ring** is not freed for the game at scene end: call `model_release()` in `on_cleanup`. A call from the engine's scene code would need an engine-to-module dependency the optional module must not have (it would link the module into every Tiny3D build; RENDER_PATHS.md section 8); a scene that forgets it leaves its 26 KB to the next scene, which reuses them.
- **Shadows and colliders** (T5b): a model object's `SceneObject.mesh` is its shadow proxy, which the scene's shadow pass casts when the object carries `SCENE_OBJ_CASTS_SHADOW` ([section 15](#15-shadows-of-models)); `model_object_collider()` gives it a collider that moves with it ([section 16](#16-colliders-from-a-models-parts)). Scene objects are not culled: an instance table is ([section 13](#13-instance-tables-many-copies-of-small-models)).

## 11. Parts, bounds and statistics

- **Parts** are Tiny3D's objects: one per Blender object and material, in the file's order (the importer orders them by name and puts translucent ones after opaque ones), except that since M1 `model_load()` puts a model's opaque decal parts after all its other opaque parts, because a decal draws only on a surface drawn before it; part indices follow that order. `model_part_name()` is the Blender object's name, shared by its parts of each material (a string inside the loaded file: do not keep it past `model_free()`); `model_part_find()` returns the first part of a name. `model_part_material()` is a part's material index (0 to `materials` − 1, −1 without one), `model_part_triangles()` its triangle count, `model_part_translucent()` whether its material blends. Out of range they answer "", −1, 0 and false; `model_part_find()` and `model_material_find()` take a name that is not `NULL`. These read the loaded file and draw nothing: call them anywhere, and look names up once (in `on_init`), since each lookup compares the name with every part's or material's. `model_draw_part()` draws one (with its material, opaque or translucent), a draw of its own. The `MODEL` row of the build counts parts as `objects=`; its `parts=` is the importer's 70-vertex loads ([ASSET_PIPELINE.md](ASSET_PIPELINE.md#2-quick-start)).
- **A list of parts in one call:** `model_draw_part_list(&m, parts, count, matrix)` draws the parts listed (`uint16_t` indices, in the list's order) with one matrix: what a game's culling and levels of detail leave of a large model. A part's material block runs only when it differs from the part drawn before it, so **list the parts material by material**: a texture is then uploaded once however many parts show it. Against one `model_draw_part()` per part it saves each part's matrix push, mode push and pop, and every repeated material. Opaque and translucent parts alike: list translucent ones last, or leave them to `model_draw_translucent()` after every opaque surface: a translucent material turns Z writes off until the call ends, so an opaque part listed after one is drawn without Z writes. A part without a material draws with the material before it in the list (or the pass's mode). Indices out of range are skipped; `parts` `NULL` or `count` below 1 draws nothing. **The scenery ([section 12](#12-scenery-one-large-model-drawn-by-part)) builds such a list every frame for you**, with levels of detail; a whole scene built on it, with the costs measured on the console: [LARGE_SCENES.md](LARGE_SCENES.md).

Culling by hand, what the scenery does without its levels of detail (a game with a reason of its own to pick parts, a game that draws parts by a rule of its own):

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

A model drawn with another matrix takes its parts' world boxes from `model_box_transform()`.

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

The ring's arithmetic, `model_ring.h`, is not included by `model.h`: it is the module's ([TINY3D_INTEGRATION.md](TINY3D_INTEGRATION.md#frames)). So is the selection arithmetic of sections 12 to 14, `model_select.h` (host-tested in `tests/host/test_model_select.c`), which `model_scenery.h` and `model_instances.h` include for their constants and `ModelLodRule`.
- **The mesh viewer** lists `rom:/models/*.t3dm` after the meshes in builds with Tiny3D on and shows a model's counts, load time, heap and box ([VIEWER.md](VIEWER.md)).

## 12. Scenery: one large model drawn by part

`model/model_scenery.h`. For a model of many parts that the camera moves through: a valley, a town, a cave. Built once after the load, a **scenery** gives every part a culling sphere, puts the parts in material order and pairs the levels of detail; every frame it chooses each object's level, skips the parts outside the view and draws the rest with one `model_draw_part_list()`. It is what [LARGE_SCENES.md](LARGE_SCENES.md) section 4 used to have a game write by hand, and the demo's valley draws through it.

**Authoring.** A part is one Blender object in one material; every part of an object carries the object's name ([section 11](#11-parts-bounds-and-statistics)). An object's plainer versions are objects of their own named `<name>_lod1`, `<name>_lod2`, `<name>_lod3` in the same file. **An object changes level as a whole:** all its parts, at every level and in every material, go by one point, the centre of the box around its level-0 parts, and one set of distances, so its materials never show at two levels at once (the defect the valley had before T4's sitting: [BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · T4"). A level after a missing one (a `_lod2` without a `_lod1`) is never drawn; a `_lod1` without its full object is drawn always, as a name of its own; the build's `SCENERY` row counts both. A level's suffix ends the name: `_lod` and one digit from 1 to 3, nothing after it. A name with `_lod` and a digit that is not such a suffix (Blender's duplicate `pines_0l_lod1.001`, `foo_lod1x`, `tree_lod4`) is no level but an object of its own, drawn always beside its full level; the `SCENERY` row counts such names as `suspect=` (rename them in Blender: [section 20](#20-troubleshooting)).

**The valley's** (`src/scenes/valley_scene.c`): its switching distances by name, then the build in `on_init`:

```c src/scenes/valley_scene.c
static const ModelLodRule valley_lod_rules[] = {
    {.prefix = "pines",       .distance = {26.0f * UNIT}},
    {.prefix = "lanterns",    .distance = {14.0f * UNIT}},
    {.prefix = "shrine_roof", .distance = {ROOF_NEAR}},
};
```

```c src/scenes/valley_scene.c
        model_load(&valley, MODEL_PATH);
        model_scenery_build(&scenery, &valley, &MODEL_SCENERY_DEF(
            .rules = valley_lod_rules, .rule_count = ARRAY_LEN(valley_lod_rules),
            .hysteresis = VALLEY_LOD_HYSTERESIS));
```

and in the pass, its options from the game's menu, one call, the figures for the HUD:

```c src/scenes/valley_scene.c
    scenery.lod = opt_lod;              // Settings > LOD
    scenery.cull = VALLEY_CULL;
    model_scenery_draw(&scenery, cam);
    model_pass_end();
    drawn_parts = scenery.stats.opaque + scenery.stats.translucent;
    drawn_triangles = (int)scenery.stats.triangles;
```

`model_scenery_free(&scenery)` in `on_cleanup`, before `model_free()` of its model. The scenery reads its model's parts once: build it again after loading another file into that `Model`.

| Call | Where | What it does |
|---|---|---|
| `bool model_scenery_build(ModelScenery *s, const Model *m, const ModelSceneryDef *def)` | update code, after `model_load()` | The table: per part a sphere in the world (the box's centre and half its diagonal), the order (opaque parts by material, none first, then the translucent ones), the objects with levels and their distances; a matrix of its own for the placement. `def` `NULL`: the defaults. False, `s` empty: an empty model, a placement out of Tiny3D's range, no memory (each logged once) |
| `int model_scenery_draw(ModelScenery *s, const Camera *cam)` | in a pass | Selects for `cam` when this frame has not, then the opaque parts in one `model_draw_part_list()`; returns the parts drawn. Outside a pass it chooses and draws nothing and returns 0 (`model_draw()`'s refusal, logged once) |
| `int model_scenery_draw_translucent(ModelScenery *s, const Camera *cam)` | in a pass after every opaque surface | The translucent parts, farthest first (by their spheres' centres), blended without Z writes; outside a pass as above |
| `void model_scenery_select(ModelScenery *s, const Camera *cam)` | any code of the frame | The choice alone, to read `s->stats` before drawing; a second call in the frame with the same camera does nothing |
| `void model_scenery_reset_levels(ModelScenery *s)` | after a camera cut | The next choice has no hysteresis, so a jump to another view does not keep the old view's levels |
| `void model_scenery_free(ModelScenery *s)` | `on_cleanup` | The table at once, the matrix after the frames that read it |
| `uint32_t model_scenery_bytes(const Model *m)` | anywhere | The table's size, for `ModelSceneryDef.memory` |

| `ModelSceneryDef` field (`MODEL_SCENERY_DEF(...)`) | Default | What it sets |
|---|---|---|
| `.position`, `.rotation`, `.scale` | 0, 0, 1: as authored | the model's place in the world (the engine's rotation order); each part's sphere is taken from its box under it |
| `.rules`, `.rule_count` | none | `ModelLodRule {prefix, distance[3]}`: an object whose name starts with `prefix` switches to level 1, 2, 3 at those engine units from the camera (a 0: twice the level before); the first match wins; a rule with `distance[0]` 0 is skipped, so is one whose `prefix` is `NULL`; the prefix `""` matches every name (a catch-all: put it last) |
| `.lod_ratio` | `MODEL_LOD_DEFAULT_RATIO` (8) | an object no rule names: level 1 from this many times the radius of its level-0 box, each further level at twice the distance before |
| `.hysteresis` | `MODEL_LOD_DEFAULT_HYSTERESIS` (0.1) | a switch at distance d goes coarser past d (1 + h) and back below d (1 − h); 0 to 0.5 |
| `.memory`, `.memory_bytes` | `NULL`: the heap | the table in memory of the caller's, 16-byte aligned, at least `model_scenery_bytes()` |

**Options at run time** (fields of the `ModelScenery`, read by the next selection): `lod` (false: every object at its full level, a game's LOD option), `cull` (false: no frustum test, to measure what culling saves), `bias` (distances are multiplied by it: above 1 the coarser levels come nearer). **Figures** (`s->stats`, the last selection's): `opaque` and `translucent` parts listed, `triangles` handed to Tiny3D (before it drops back faces), `culled` parts, `objects_at[4]` objects at each level.

**The choice, per frame** (`model_scenery_pick()`, a placed loop, [section 19](#19-costs)): each object with levels by its squared distance times `bias`², from the level it had (the hysteresis); then every part at its object's level tested with `camera_sphere_visible()`; the survivors listed in the table's order, the translucent ones ordered back to front. A linear test of every part: the valley's 68 spheres; no hierarchy (whether one pays is not measured).

**Hysteresis and the valley's views.** With hysteresis 0 an object's level is the number of switch points its distance is above, the valley's own rule before T5a; its point is not the same: the scenery measures from the centre of the box around the object's level-0 parts, the valley's loop measured from its first full part's centre. In the valley the two points lie 19 to 40 units apart (at most 2.4 % of a switching distance) [ares, T5a]. The eleven measured views hand Tiny3D the parts and triangles of T4's console record, 50/3,582 to 14/1,461, and so do they with the valley's hysteresis of 0.1, because each view is a camera cut that resets the levels [ares, T5a]; a camera within those 2.4 % of a switch may see the other level than the old loop chose ([LARGE_SCENES.md](LARGE_SCENES.md#per-frame-choose-cull-draw-in-one-call)). Walking at a switching distance, an object keeps its level within ±10 % of it.

**Materials first, tables after (M1).** A scenery and an instance table note at their build which parts are opaque and which translucent. Call `model_set_material()` ([MATERIALS.md](MATERIALS.md)) before building one, and rebuild a table built earlier when a call moves parts between opaque and translucent. A debug build logs such a table once at its selection ("built before model_set_material() changed which parts of its model are translucent: rebuild it"). A scenery orders its parts by material with opaque decals after the other opaque parts.

## 13. Instance tables: many copies of small models

`model/model_instances.h`. A table of instances, each a model or a LOD chain (its **kind**) with a position, a rotation and a scale, drawn in one call inside a pass: every instance culled by its bounding sphere, given its level by its distance (with hysteresis), and the survivors **grouped by kind and level**, so that one draw per group runs each material's block once for all its copies (Tiny3D's `t3d_matrix_set()` per copy and part, no push and pop). The moving instances' matrices come from the frame's ring in **one** `model_frame_matrices(n)` call ([RENDER_PATHS.md](RENDER_PATHS.md#per-frame-matrices-the-ring)). An instance flagged `MODEL_INSTANCE_STATIC` never moves: its matrix is written once into uncached memory of the table's own and takes no ring slot.

The example's row of lanterns and a pane, in `on_init` after the models are loaded:

```c examples/t3d/example_model.c
    model_instances_init(&row, &MODEL_INSTANCES_DEF(.capacity = ROW_LANTERNS + 1, .kinds = 2));
    const int lamp = model_instances_add_model(&row, &lantern);
    const int glass = model_instances_add_model(&row, &pane);
    const vec3_t small = {ROW_SCALE, ROW_SCALE, ROW_SCALE};
    for (int i = 0; i < ROW_LANTERNS; i++) {
        row_lantern[i] = model_instances_add(&row, &MODEL_INSTANCE(
            .kind = lamp, .position = {ROW_X0 + ROW_STEP * i, FLOOR_Y, ROW_Z}, .scale = small,
            .flags = (i & 1) ? 0 : MODEL_INSTANCE_STATIC));
    }
```

The turning ones get new matrices in update code; the draw then only copies 64 bytes per moving instance into the ring:

```c examples/t3d/example_model.c
    for (int i = 1; i < ROW_LANTERNS; i += 2) {
        model_instances_set(&row, row_lantern[i], &(vec3_t){ROW_X0 + ROW_STEP * i, FLOOR_Y, ROW_Z},
                            &(vec3_t){0.0f, spin * ROW_TURN + (float)i, 0.0f},
                            &(vec3_t){ROW_SCALE, ROW_SCALE, ROW_SCALE});
    }
```

In the pass, the opaque parts; after every opaque surface (`on_post_draw`), the translucent ones in a pass of their own, only when some are in view:

```c examples/t3d/example_model.c
    model_instances_draw(&row, scene_view_camera());
```

```c examples/t3d/example_model.c
    if (row.stats.translucent && model_pass_begin(scene_view_camera(), scene_view_light())) {
        model_instances_draw_translucent(&row, scene_view_camera());
        model_pass_end();
    }
```

and `model_instances_free(&row)` in `on_cleanup`, before `model_free()` of its models.

| Call | Where | What it does |
|---|---|---|
| `bool model_instances_init(ModelInstances *t, const ModelInstancesDef *def)` | any code | An empty table of `def->capacity` instances and `def->kinds` kinds (`NULL`: 64 and 4); false, `t` empty, when the heap is out or a size is out of range (logged once) |
| `int model_instances_add_model(t, const Model *m)` / `model_instances_add_chain(t, const ModelLodChain *c)` | any code | A kind; its index, −1 when the table has its kinds. The chain's ratios are copied, its levels pointed at |
| `int model_instances_add(t, const ModelInstanceDef *def)` | any code | An instance (`MODEL_INSTANCE(.kind, .position, .rotation, .scale, .flags)`): its index, kept until removed; −1 when the table is full or the kind unknown (logged once). Its matrix and sphere are built here |
| `bool model_instances_set(t, index, &pos, &rot, &scale)` | any code (update code, every frame for the ones that move) | Moves an instance: its matrix (sines and cosines only when it is turned) and sphere built now. A static instance may move too: it then draws from the ring for `MODEL_RING_DEPTH` frames, until no queued frame reads its old matrix, which is then rewritten |
| `model_instances_show(t, index, shown)`, `model_instances_remove(t, index)` | any code | Hide or show one; free its slot (a later add may take it and its index) |
| `int model_instances_draw(ModelInstances *t, const Camera *cam)` | in a pass | Selects when the frame has not (or the table changed since), takes the ring's slots in one call (as many as the frame has left: below), draws the opaque parts group by group; returns the instances drawn. Outside a pass it chooses and draws nothing and returns 0 (logged once) |
| `int model_instances_draw_translucent(t, cam)` | in a pass after every opaque surface | The translucent parts of the instances in view, farthest first, one draw each; outside a pass as above |
| `model_instances_select(t, cam)`, `model_instances_reset_levels(t)`, `model_instances_free(t)`, `model_instances_bytes(def)` | as the scenery's | The choice alone (for figures before drawing); forget the levels after a camera cut; free (the block at once, the static matrices after the frames that read them); the table's size for `def->memory` |

**Options at run time** (fields of the `ModelInstances`): `lod`, `cull`, `bias` as the scenery's; `order` (false: every instance its own draw, in table order: what ordering saves, a measuring mode). **Figures** (`t->stats`, the last frame's): `visible` (drawn), `moving` (from the ring), `culled`, `batches` (opaque draws: one per group), `dropped` (moving instances left out because the frame's ring had too few slots), `translucent`, `at_level[4]`, `triangles`.

**A change between the choice and the draw.** A choice is kept for the frame and camera it was made for, until the table changes: an add, a set, a show or hide, a remove, a kind added or `model_instances_reset_levels()` clears it, and the next draw chooses again (in the same frame without counting a moved static instance's ring frames down a second time). The placement also reads only what a choice can have given: a slot freed, taken again, hidden or out of range since, or a level the kind does not have, is left out, never indexed (host-tested: `test_changed_between` in `tests/host/test_model_select.c`).

**What an instance costs where.** In update code, `model_instances_set()` builds its matrix: `mat4_from_srt()` (a scale and a translation without sines when it is not turned) and Tiny3D's conversion to fixed point. Per frame, in the draw: the sphere test, the level, a group count, a 64-byte copy into the ring (moving) or nothing (static), and one matrix set and block run per part. Heap: about 116 bytes per instance and 96 per kind in one block, and once an instance is static 64 bytes of uncached memory per instance of the capacity [code]. The CPU figures per instance are measured by Bench = T3D's group 128 ([section 19](#19-costs)).

**Limits.** At most `MODEL_INSTANCE_KINDS_MAX` (32) kinds per table and 65,535 instances. An instance's matrix elements, its position among them, must stay within ±32,767 (Tiny3D's fixed point): an add or set out of range leaves the instance undrawn until a set in range (logged once). Rotations turn the bounding sphere's centre with the model (exact); its radius takes the largest axis scale. All of a frame's moving instances take their ring slots in one `model_frame_matrices()` call. When fewer are left of `MODEL_FRAME_MATRICES` (the frame's other draws count), the table takes what is left: the moving instances past those slots, in table order, are left out in one pass before the placement, so the rest keep their groups and each group's materials are still set once; the static ones are drawn as always. `stats.dropped` counts the ones left out, and the table logs it once (`model_instances_draw: N moving instances in view and M slots left in the frame's ring ...`); the table's own draw is never refused. Having taken every slot left, it leaves none for the model draws after it in that frame: a scene object's matrix, `model_draw_srt()`, another table's moving instances find the ring full and are refused (the module's `refused` count, the ring's log line once). Which instances are left out depends on the table's order, not on distance, and what draws after it loses out too: keep `MODEL_FRAME_MATRICES` above a frame's moving objects. The example's tour checks it with 144 moving lanterns (`T3D_SHORT,...,refused_own=0,refused_later=60,ok=1`: its water pane, drawn after the table, refused in each of the check's 60 frames).

## 14. LOD chains

A **LOD chain** (`ModelLodChain`, `model/model_instances.h`) is up to four models as the levels of one object, level 0 the full one, for an instance table's kind. `model_lod_chain_load(&c, "rom:/models/tree")` loads `tree.t3dm` and then `tree_lod1.t3dm` to `tree_lod3.t3dm` while they exist: a missing coarser level ends the chain without a log line, as the CPU path's `mesh_lod_chain_load()` does ([LOD.md](LOD.md#chains-from-files)); a missing level 0 leaves the chain empty (`model_load()`'s log line) and returns 0. `model_lod_chain_add(&c, &model)` appends a model of the caller's instead. The example's check builds one by hand:

```c examples/t3d/example_check.c
    model_lod_chain_add(&chain_hand, chain_file.level[0]);
    model_lod_chain_add(&chain_hand, &probe);
    const bool ratio_ok = model_lod_chain_set_ratio(&chain_hand, 1, TABLE_LOD);
```

- **Switching** is by size, as for the CPU path's meshes ([LOD.md](LOD.md#the-metric)): level k is drawn from `ratio[k]` times the instance's radius (level 0's bounding sphere times the instance's largest axis scale), 8, 16, 32 by default; `model_lod_chain_set_ratio()` sets one (a ratio not above the level before's is raised to twice it). The table copies the ratios when the chain is added; its hysteresis is the table's (`ModelInstancesDef.hysteresis`).
- **Every level is measured from level 0's sphere**, so the measure does not change with the level drawn, and level 0's sphere culls every level.
- **Free** with `model_lod_chain_free()` after the tables that draw it: it frees the levels it loaded, never the caller's. Hold a chain in static storage or start from `MODEL_LOD_CHAIN_EMPTY`; do not copy one that loaded models.

## 15. Shadows of models

`model/model_shadow.h`, with the CPU path's shadow pass (`render/shadow.h`; on ground other than the floor, `render/shadow_ground.h`, [LIGHTING.md](LIGHTING.md#shadows-on-other-ground)). A Tiny3D model's triangles live in blocks the CPU cannot read, so its shadow is drawn by the CPU path from what stands in for it: a **blob** sized from the model's box, or a **projected shadow of a proxy**, a low-polygon runtime mesh of the same shape that the pass flattens along the sun with the model's own matrix. The shadow is drawn after the ground it lies on and depth-tested against everything drawn before it, the Tiny3D pass included, so a model hides the part of its shadow behind it ([RENDER_PATHS.md](RENDER_PATHS.md#5-mixing-the-paths-in-one-scene), step 3). Which kind a caster gets is the scene's `ShadowConfig.mode` (`SHADOW_BLOB`, `SHADOW_PROJECTED`; a caster without a proxy is a blob in both) unless the game calls a kind by name.

**A scene object that draws a model** needs no call of the module: its `SceneObject.mesh` is its proxy. The object's `on_draw` (`MODEL_OBJECT`) draws the model and never the mesh; the scene's shadow pass, `scene_draw_shadows(scene)` on the floor or `shadow_ground_draw_scene(scene, &ground)` on other ground, casts every visible object with `SCENE_OBJ_CASTS_SHADOW` and a mesh, model objects and CPU-path objects alike:

```c examples/t3d/example_model.c
    scene_add_object(scene, &SCENE_OBJECT(
        .position = {150.0f, FLOOR_Y, -90.0f}, .rotation = {0.0f, -0.8f, 0.0f}, .scale = {0.8f, 0.8f, 0.8f},
        .flags = SCENE_OBJ_CASTS_SHADOW, .mesh = &lantern_proxy, MODEL_OBJECT(&lantern)));
```

The pass takes the object's position, rotation and scale, as it does for a CPU-path object: the blob is centred under `position` (where the blob's cut-off is judged), sized by the proxy's bounding radius times the wider horizontal scale; the projection uses the object's matrix, the one `model_draw_objects()` draws the model with. A proxy without an asset is `model_shadow_box(&mesh, &model, MODEL_SHADOW_WHOLE)`, a closed box around the model's box (a part's with its index), which the example gives the lantern on its ramp:

```c examples/t3d/example_world.c
    const Model *lantern = example_lantern();
    model_shadow_box(&lantern_box, lantern, MODEL_SHADOW_WHOLE);
```

**A model drawn with a matrix of the game's** (`model_draw(&m, matrix)`): keep the float matrix the `T3DMat4FP` was built from (`mat4_from_srt()` with the values `model_matrix_srt()` got, [section 2](#2-a-whole-example)), and in a shadow pass after the floor hand `model_shadow_caster()`'s caster to the shadow call of your choice: `shadow_draw_projected()` (it needs a proxy), `shadow_draw_blob()`, or `shadow_draw_grounded()` for the ground under it. The example's lantern at the origin:

```c examples/t3d/example_model.c
    ShadowCaster c;
    if (model_shadow_caster(&c, &lantern, MODEL_SHADOW_WHOLE, &lantern_proxy, &lantern_world))
        shadow_draw_projected(cam, light, &c);
```

inside the example's shadow pass, which casts the scene's objects on the ground under each first:

```c examples/t3d/example_world.c
    shadow_begin(cam, light);
    // Every scene object with SCENE_OBJ_CASTS_SHADOW on the ground under it:
    // the ramp where it is (a height field in the scene's world), else the floor
    shadow_ground_casters(scene, cam, light, &ground);
```

`model_shadow_caster()` fills `position` with the centre of the bottom of the model's box under the matrix (or a part's, drawn or hidden: a `model_part_next()` index) and `bound_radius` with half the horizontal diagonal of that world box, so a blob covers the model's footprint; `mesh` is the proxy (`NULL`: blobs only; never hand such a caster to `shadow_draw_projected()`), `model` the matrix, which must outlive the call. Instance tables and the scenery have no shadow call: a game that wants shadows for some of their objects loops over its own placements with `model_shadow_caster()`.

### The proxy: authoring and the units rule

A proxy is an ordinary runtime mesh ([MESH_SYSTEM.md](MESH_SYSTEM.md), "Runtime meshes"), never drawn, only projected. What it needs to coincide with its model:

- **The same units and origin.** A model's file is in world coordinates (the export's default `--origin world`) times `MODEL_SCALE`, 64 engine units per Blender unit, drawn at scale 1; a runtime mesh is in its Blender object's *local* coordinates times the mesh exporter's `--scale`. So the proxy's object has **no transform of its own** (build it at the origin, or Object › Apply › All Transforms) and is exported with **`--scale` equal to `MODEL_SCALE`** (64 unless the game's `game.mk` sets another). Then the one matrix places both. Both exporters turn Blender's Z-up into the engine's Y-up the same way.
- **A closed shape with its faces culled from behind** (the material's Backface Culling on): the projection then draws only the faces turned to the sun, which cover the silhouette exactly. Overlapping closed pieces (a post standing in a plinth) are fine: a shadow is one opaque grey, overlaps do not darken it.
- **Shaded smooth:** its faces share their corners, so the projection transforms each corner once (the lantern's proxy: 29 vertices; flat faces would give it 88) and its geometry block stays inside the mesh colour window. A proxy is never lit; the projection tests a smooth group's triangles by their winding, not their normals.
- **Few triangles:** each costs the projection's per-triangle work (section 19). Leave out what a shadow does not show (a step, a finial), merge what touches. A shape of many small faces is decimated instead: a duplicate with Blender's Decimate modifier (Collapse), applied, as long as it stays closed.

The example's proxy is made by a script, in background mode with folders of its own ([BLENDER_SETUP.md](BLENDER_SETUP.md#batch-runs); no Fast64 needed):

```
blender --background --factory-startup --python examples/t3d/assets/blender/lantern_proxy.py \
    -- --save build/lantern_proxy.blend
blender --background --factory-startup build/lantern_proxy.blend --python tools/blender_mesh_export.py \
    -- --object lantern_proxy --json --name lantern_proxy --scale 64 \
       --out examples/t3d/assets/meshes/lantern_proxy.json
```

`make` builds `<assets>/meshes/lantern_proxy.json` into `rom:/meshes/lantern_proxy.mesh`; the game loads it after `model_start()` with `mesh_load(&lantern_proxy, "rom:/meshes/lantern_proxy.mesh", NULL, NULL)` and frees it with `mesh_cleanup()` (the CPU reads it while it records the frame: nothing waits for the RDP). A missing file leaves an empty mesh (no triangles, bound 0) and nothing breaks, but what it casts depends on the call: projected it casts nothing; `shadow_ground.h`'s calls (`shadow_draw_grounded()`, `shadow_ground_draw_scene()`) refuse a caster of bound 0 and draw nothing; the pinned `scene_draw_shadows()` in `SHADOW_BLOB` draws a scene object whose proxy is empty as a blob of the full `ShadowConfig.blob_radius` (`shadow.c` reads a bound of 0 as "no size given", its `bound_radius > 0` test). `model_shadow_caster()` takes its size from the model's box, so its blobs do not depend on the proxy. The example's tour checks the rule: `T3D_PROXY,proxy=-32.0..32.0/0.0..115.2/-32.0..32.0,model=-32.0..32.0/0.0..123.0/-32.0..32.0,shadow_tris=22,ok=1` (the proxy inside the model's box with the same footprint; exported at `--scale 1` it would be 1/64 of it) [ares, T5b].

### On sloped ground

On a height field or any ground the finder of `render/shadow_ground.h` returns ([LIGHTING.md](LIGHTING.md#shadows-on-other-ground)):

- **A blob lies in the slope**: at the ground's height under the caster, tilted to the ground's normal there (a height field's sample), lifted `ShadowGroundConfig.lift` along it. On a planar slope it is exact (the example's ramp: `T3D_SHADOW_GROUND,...,corners_on_surface=1,ok=1`); on a curved one its corners leave the tangent plane by the curve over the blob's half side, and sink into the ground where it curves up (raise `lift`, or keep blobs small).
- **A projected shadow lies on the horizontal plane at the ground's height under the caster**, because the pinned projection (`shadow_draw_projected()`) flattens onto a level plane. On a slope its uphill part sinks into the ground (the depth test hides it), its downhill part hangs above the ground, and past an edge of the ground it hangs in the air (the example's Shadows view in the projected mode, the ramp's lantern). It is right on level ground at any height (a platform, a box top) and close on gentle slopes (the error at a distance d from the caster's foot is d × the slope); **use blobs on slopes**. Projecting onto the sloped plane itself costs no more per vertex (the same one matrix, its shear built from the plane's normal instead of the vertical), but that matrix is built inside `shadow.c`'s pinned code, so it waits for a layout stage (the change: the plane's normal and height in place of `floor_y` in `shadow_draw_projected()`'s shear matrix; a few instructions per caster, none per vertex).

### Limits

- A proxy holds at most `MESH_MAX_VERTICES` (512) vertices; the projection's scratch is pinned for that many.
- Shadows fall on one plane per caster: the floor, or the plane of the ground under it; not on other objects, not on the caster itself.
- They are opaque grey (`ShadowConfig.darkness`), unfogged, like every CPU-path shadow ([LIGHTING.md](LIGHTING.md#how-they-look-and-their-limits)).
- Ground shadows want the scene's `SHADOW_DEPTH_OFFSET` (the default): in the decal mode they show only where a surface lies in their own plane.
- A scene object's blob is sized from its proxy's bounding radius (its sphere, height included), a `model_shadow_caster()` blob from the box's footprint: the same model can get two sizes; `ShadowConfig.blob_radius` (per scene) scales both, clamped to 0.5–2 × (`SHADOW_BLOB_REFERENCE_BOUND`, compile-time).

## 16. Colliders from a model's parts

`model/model_collider.h`. A model's parts carry boxes (the file's, in the model's units around its origin): `model_colliders_add()` puts the boxes of the parts it selects into a collision world, placed by the float matrix the model is drawn with, as boxes or spheres, on the layers the game names. Then everything that uses the world meets the model: `collision_overlap_sphere()` and `collision_raycast()`, `collision_test_all()` (the pairs in the results), the walker's push-out and its ground (box tops), a physics body's ground ray, the camera's collision, the shadows' ground finder.

The example's gate: its collider parts are two boxes on its posts, `col_post_l` and `col_post_r`, hidden at load ([section 17](#17-parts-that-are-not-drawn)) and made the world's boxes on a layer of the game's, so that a ball rolls through the opening under the lintel and bounces off the posts, where the box of the whole gate would hold it at the opening:

```c examples/t3d/example_world.c
    model_load(&gate, EXAMPLE_GATE_PATH);
    world.gate_hidden = model_hide_parts(&gate, "col_");
    const vec3_t one = {1.0f, 1.0f, 1.0f}, still = {0.0f, 0.0f, 0.0f}, at = {GATE_X, FLOOR_Y, GATE_Z};
    gate_matrix = model_matrix_alloc();
    if (gate_matrix) model_matrix_srt(gate_matrix, &one, &still, &at);
    mat4_from_srt(&gate_world, &one, still.x, still.y, still.z, &at);
    world.gate_colliders = model_colliders_add(&scene->collision, &gate, &gate_world,
                                               &MODEL_COLLIDER_DEF(.prefix = "col_", .layer = GATE_LAYER),
                                               gate_handles, GATE_COLLIDERS);
```

and the ball's update, one query against the gate's layer:

```c examples/t3d/example_world.c
    int hit[GATE_COLLIDERS];
    if (collision_overlap_sphere(&scene->collision, ball->position, BALL_RADIUS, GATE_LAYER, hit, GATE_COLLIDERS)) {
```

| `ModelColliderDef` field (`MODEL_COLLIDER_DEF(...)`) | Default | What it sets |
|---|---|---|
| `.prefix` | `NULL` | every part, drawn or hidden, whose name starts with it (`"col_"`; an object's name selects every part of that object); `NULL`: `.part` alone |
| `.part` | `MODEL_COLLIDER_WHOLE` | with no prefix: one part by index, or the model's box (the box around its drawn parts) |
| `.shape` | `MODEL_COLLIDER_AUTO` | `MODEL_COLLIDER_BOX`: the axis-aligned box around the placed part; `MODEL_COLLIDER_SPHERE`: the sphere around it (centre, half the box's diagonal times the largest axis scale); `AUTO`: the box while the placement does not turn the part (exact), else the smaller of the two by volume |
| `.layer`, `.mask` | `COLLISION_LAYER_ENV`, `COLLISION_LAYER_ALL` | the collider's layers, and the layers `collision_test_all()` tests it against. The walker, the physics ground ray and the shadows' ground finder look at `COLLISION_LAYER_ENV` by default: put colliders that must not be ground (a model's own boxes under its shadow) elsewhere |
| `.is_static`, `.is_trigger` | `true`, `false` | static colliders are not tested against each other; a trigger reports overlaps and is no wall or ground |
| `.userdata` | `NULL` | `Collider.userdata` of every collider added |

**A turned placement.** The collision world's boxes are axis-aligned ([COLLISION.md](COLLISION.md)): a part turned by its placement becomes the box around the turned box (`model_box_transform()`: a square part turned by 45° gives a box 1.41 × as wide), or the sphere around it. `AUTO` picks the tighter by volume; a long thin part turned 45° stays a loose box either way: split it into more parts in Blender (`col_wall_a`, `col_wall_b`) or use the height field's boxes, which are axis-aligned too.

**A scene object that moves:** `model_object_collider(scene, index, &def)` adds one collider (the first part `def` selects, or the model's box) from the object's position, rotation and scale now, and attaches it with `scene_object_set_collider()`, replacing (and removing) the collider the object had: the scene moves it with the object every update and removes it with the object. It is never static, whatever `def` says: `collision_test_all()` skips static pairs, so a static collider on a moving object would never report touching a static prop. It keeps its offset from the object's position: it follows the object's moves, not its turns, so an object that turns takes a `MODEL_COLLIDER_SPHERE` centred near its axis. The example's tour moves the ramp's lantern with one: `T3D_MOVER,...,followed=1,ok=1`.

**Removal.** `model_colliders_remove(world, handles, n)` with the `n` the add returned frees the slots and sets the handles to -1 (the add sets the handles it did not fill to -1, so removing all `max_handles` of them is safe too); a scene's colliders also go with its world at the next `scene_init()`. A model freed with its colliders still in the world leaves them there (they hold boxes, not the model).

**Which route when** ([COLLISION.md](COLLISION.md), [TERRAIN.md](TERRAIN.md#solids-posts-and-boxes)):

| Need | Route |
|---|---|
| A few props, a gate, a wall, a crate a ball or a character meets | colliders from the model's parts (this section): placed with the model, named in Blender, one world slot each |
| Ground to walk and stand on, with slopes | a height field ([TERRAIN.md](TERRAIN.md)), from the same `.blend` |
| Many static obstacles on a terrain (a forest's trunks, a town's walls) | the height field's posts and boxes: no world slot each (the world has `COLLISION_MAX_COLLIDERS`, 64, which every query and walker step goes through) |
| Something that moves with a model scene object | `model_object_collider()` |

**Limits.** The world's 64 slots, shared with everything else of the scene. Boxes and spheres only: no triangle-mesh collider, so a part's collider is its box however the part is shaped (model a collider part as the box you want). The boxes are the file's (16-bit corners, whole engine units). A scene object takes one collider.

## 17. Parts that are not drawn

`model/model_parts.h`. A part of a model can be a shape for the game rather than something to see: a collider (`col_...`), a footprint. Name such objects with a prefix in Blender, export them with the model (each object named, as the gate's `--object gate --object col_post_l --object col_post_r`), and hide them right after the load:

```c
model_load(&gate, "rom:/models/gate.t3dm");
model_hide_parts(&gate, "col_");          // 2: the posts' boxes, drawn by nothing from now on
```

- **What it changes:** the hidden parts move behind the model's part count, so `model_draw()`, `model_draw_translucent()`, `model_draw_part()` and `model_draw_part_list()` (an index past `m->parts` draws nothing), `model_draw_objects()`, the instance tables, the scenery and `model_draw_outline()` no longer reach them, and the model's figures become those of its drawn parts (`parts`, `translucent_parts`, `triangles`, `vertices`, and `bounds`, the box around the drawn parts). Nothing per frame changes: the drawing loops run as they did over fewer parts (no marked code changed).
- **What stays:** their names and boxes, through calls that see every part: `model_part_next(m, prefix, from)` (the next part from `from` on whose name starts with the prefix, drawn or hidden: indices `m->parts` .. `m->parts + model_hidden_parts(m) - 1` are the hidden ones), `model_part_box()`, `model_part_label()`. `model_colliders_add()` with a prefix and `model_shadow_caster()` with such an index use them.
- **When:** load-time code, right after `model_load()` (and `model_set_material()`), before building a scenery or an instance table from the model or keeping a part index: the drawn parts keep their order, but their indices close up over the hidden ones. More calls hide more; loading the model again draws every part again.
- **What a hidden part costs:** what a drawn one does at load: its share of the file and its block, about 700 bytes of heap ([section 3](#3-loading-and-freeing)). Keep collider parts simple: a box is 12 triangles. The example's gate: 60 triangles in the file, 36 drawn (`MODEL_HIDE,prefix=col_,hidden=2,drawn=1,tris=36`).

## 18. Limits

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
| Levels of detail | `MODEL_LOD_MAX_LEVELS`, 4 (names `_lod1` to `_lod3`; a chain of four models) | `model_select.h` (fixed) |
| Default switching ratio, hysteresis | `MODEL_LOD_DEFAULT_RATIO` 8 (radii), `MODEL_LOD_DEFAULT_HYSTERESIS` 0.1 (at most 0.5) | `model_select.h` (`#ifndef`) |
| Kinds per instance table | `MODEL_INSTANCE_KINDS_MAX`, 32 (the order's groups: kinds × 4 levels in a byte) | `model_select.h` (fixed) |
| Instances per table | 65,535; a table made from `MODEL_INSTANCES_DEF()` without them: `MODEL_INSTANCES_DEFAULT_CAPACITY` 64, `MODEL_INSTANCES_DEFAULT_KINDS` 4 | `model_instances.h` (`#ifndef`) |
| An instance's or a scenery's placement | every element of its matrix, the position among them, within ±32,767 (Tiny3D's 16.16 fixed point; past it the float-to-integer conversion would trap): refused and logged once | `model_instances.c`, `model_scenery.c` |
| Parts per scenery | the model's (no fixed table: sized to it, on the heap or in `ModelSceneryDef.memory`) | `model_scenery.c` |
| Shadow proxies | a runtime mesh: `MESH_MAX_VERTICES` (512); one shadow plane per caster (the floor's, or the level of the ground under it for a projection) | `mesh.h`; section 15 |
| Colliders from parts | boxes and spheres in the world's `COLLISION_MAX_COLLIDERS` (64); a scene object takes one; boxes axis-aligned | `collision.h`; section 16 |
| A shadow box's thinnest side | `MODEL_SHADOW_BOX_MIN`, 1 engine unit (a flat part's box is made that thick) | `model_shadow.h` (`#ifndef`) |

**Not in this stage:** a hierarchy over the parts (the scenery tests each part's sphere: 68 in the valley; whether a tree pays is not measured); the sun's excess brightness carried through Tiny3D's exposure (section 7); shadows of instance-table and scenery objects (a game loops over its own placements, section 15) and projected shadows onto a sloped plane (a layout stage: section 15, "On sloped ground"); skinned and animated models (Phase 5); **a texture cache shared by the two paths**: a sprite used by a CPU-path mesh and a Tiny3D model is loaded twice today (the engine's texture slots and Tiny3D's own cache, keyed by the path's hash). Sharing it would take a resolver hook in Tiny3D's `set_texture()` (Tiny3D has none at the pin: its `dynTextureCb` serves only Fast64's texture references) or loading the sprites into the module's own cache before recording and handing them to Tiny3D through the material's `texture` pointer, which `t3d_model_free()` would then free through Tiny3D's cache: a change to the ownership of both, for a later stage. Every item Phase 4 leaves for later, each with the rule a game follows until it is built: [RENDER_PATHS.md](RENDER_PATHS.md#what-is-not-built-and-the-rule-until-it-is).

## 19. Costs

| Item | Cost | Source |
|---|---|---|
| The module's code and data | 8.9 KB of code (−Os) and 0.2 KB of data in the release build of the demo with every module function linked; T1's module was 3.3 KB. At −O2 it would be 12 KB: the module is compiled for size (cold code: a few calls per pass and model) | [link, T4] |
| Scenery, instance tables, LOD chains | +11.6 KB of code and 80 bytes of data in that build; its static RAM stays 964.0 KB of the 1,024 KB budget (the valley's own part table, 4 KB of `.bss`, went to the heap, and the sections' alignment pads shrank); the Tiny3D example, which uses all three, 620.0 → 628.0 KB. A game links only what it calls (the module is an archive) | [link, T5a] (`tools/rom_budget.py` in CI) |
| A build without Tiny3D | nothing: the module is not compiled; the viewer's model code is under `#if ENGINE_T3D` | [link, T4] |
| Loading a model | its file, its blocks, its part table and its textures (section 3); 3.3 ms for the pane with its textures resident, 7.8 ms with both loaded [ares, T4] | |
| `model_draw()` of one model | two matrix commands, the mode push and pop, one block run per part and per material change, the draw flags; about 116 µs for the viewer's pane with a rotation matrix [ares, T4, indicative]; not measured apart on the console: the valley's whole frame (10 to 50 parts in one `model_draw_part_list()`, with the culling, the HUD and the relic) takes 1.3 to 2.3 ms of CPU [console, T4] (a static Tiny3D object with T1's raw blocks: 4.4 µs [console, T2]) | |
| A per-frame matrix | **`model_frame_matrices(n)` once for a loop of `n` objects** costs nothing that shows beside the matrix's own arithmetic (64 pillars 1.97 ms of CPU against 1.99 ms at T2). `model_frame_matrix()` called once per object costs the same where the linker keeps the module's ring code off the I-cache lines of libdragon's `rspq_block_run()` and of Tiny3D's matrix builder, and 3 to 8 µs more per call where it does not (64 pillars 2.27 to 2.46 ms in the build this was found in): the module's code is not pinned, so that figure moves with every link. Take a loop's matrices in one call, as `model_draw_objects()` and the instance tables do; since T5a the module's per-object code is marked for a placed block (`model_hot.h`, the row below) | [console, T4] |
| A scrolled material | two state commands per run of its parts | design |
| Fog in a pass | one blender pass in the RDP mode; the fill's cost class "textured with fog", 1.81 ms per screen against 1.80 [console, T2] | |
| Point lights | each lengthens the RSP's time per vertex (section 5) | [console, T2] |
| A light per object | `model_light_set()` and one `model_light_reset()`: 7 to 8 µs per object, and the probe sample beside it 44 µs per mover [console, L1] (the lighting example's `PROBE` rows; [BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · T5a and L1") | |
| A translucent part | a blended fill: 2.39 ms per screen against 1.80 [console, T2]; through a scene object, a pass | |
| The per-object code of sections 12 to 14 | placed in the module's block (`MODEL_HOT` / `MODEL_HOT_LOOP`, `model_hot.h`), 2,552 bytes at −Os in the debug build with all of it linked: `model_draw_batch` 616, `model_instances_pick` 576, `model_instances_place` 472, `model_scenery_pick` 472, `instances_draw_runs` 220, `model_lod_choose` 196. Each loop is in a file of its own, so a game links what it calls: the demo with Tiny3D (a scenery, no instance table) 668 bytes, the Tiny3D example (instance tables; its tour build adds a scenery) 2,080, Bench = T3D and the demo with every module function linked 2,552. `tools/hot_text.py` prints the room left behind the block (`model ... bytes spare`, debug builds): 4,076 bytes in the demo with Tiny3D, 1,688 in the example, 1,516 in Bench = T3D and 1,216 with every module function linked. The translucent path (its sort and its draw per instance) is not placed: few objects, each a blended fill | [link, T5a] |
| A scenery's choice per frame | per object with levels a squared distance and its switch; per part a level compare and `camera_sphere_visible()`; not measured apart: the valley's whole frame through the scenery takes 1.28 to 2.30 ms of CPU, what it took with the hand-written loop (1.27 to 2.30 ms) [console, T5a] | |
| An instance table per frame | per instance a sphere test, a level, a 64-byte copy into the ring when it moves; per group one draw (the materials once); **about 12 µs per static instance in view and 17 to 22 µs more for one that turns** (64 lanterns: 1.99 ms of CPU static, 3.06 ms turning; 207 in view: 3.73 and 8.27 ms) [console, T5a]; 256 lanterns are 14,900 triangles and run at 30 FPS, held by the RSP and the RDP (14.1 ms busy), not by the table; measured by Bench = T3D's group 128 (`make BENCH=1 BENCH_KIND=T3D BENCH_T3D_GROUPS=128`: 64 and 256 lanterns static, turning, with two levels, of four kinds ordered and in table order) | |
| Ordering by kind | four kinds of 64 lanterns interleaved: 4 draws a frame ordered against 64 in table order (`stats.batches`); each draw runs every material's block, so in table order a texture is uploaded once per instance: 64 lanterns of four kinds take 2.00 ms of CPU ordered and 3.2 to 3.4 ms in table order (60 against 52.9 FPS), 207 in view 3.76 against 6.9 to 7.6 ms (30 against 17 FPS). The table-order figures are ranges: a draw per instance reads its model's records from the heap each time, and its cost moves ±3 % with where the heap put them; the ordered draws do not move | [console, T5a; the ranges: BENCHMARKS.md, "Phase 4 · X1, M1 and H1"] |
| Heap | a scenery: 26 bytes per part, 68 per part named as a level 1 (the bound on its objects with levels), 4 per translucent part, and a 64-byte matrix (the valley: 3,008 + 64 bytes; while it builds, 36 bytes per part more). An instance table: about 116 bytes per instance and 96 per kind, and 64 bytes of uncached memory per instance of the capacity once one is static | [code], [ares, T5a] |
| Shadows and colliders, linked (T5b) | release builds: the demo with every module function linked (`T3D_KEEP=1`, the keep twin) 980.0 → 988.0 KB of the 1,024 KB static-RAM budget (+5.3 KB of code: `model_collider.o` 2.2 KB, `model_shadow.o` 1.7 KB, `model_parts.o` 1.4 KB); `render/shadow_ground.o` 3.0 KB of code and 0.3 KB of data in a game that calls it. The Tiny3D example 652 → 684 KB: of its +32 KB, 7.8 KB are the code above, 17.3 KB what its ramp and proxy call besides (the height field 12.5 KB, the mesh loader 3.2 KB, the walker's ground query 1.6 KB), the rest its own code and data (`example_world.c` 3.6 KB of code and 2.5 KB of data: the ramp's and the box proxy's `Mesh` structs). A build without Tiny3D (the demo's `make T3D=0`, `-plain`; any game without `GAME_T3D`) links none of it: its image is the one before T5b, byte for byte | [link, T5b] |
| A model's shadow | per caster on the console: the caster's arithmetic (a matrix with a turn and `model_shadow_caster()`) 16.5 µs; on top of it a blob on the floor (`shadow_draw_blob()`, pinned) 38 µs, on given ground (`shadow_draw_blob_ground()`, cold) 37 µs, with the ground found in the collision world (`shadow_draw_grounded()`) 60 µs; the lantern's proxy (42 triangles, 29 vertices, about 22 drawn) projected 249 µs on the floor and 254 µs onto a plane at another height: 11 µs per drawn shadow triangle. Sixteen blobs on found ground are 1.2 ms of CPU: 9 % of a 60 FPS frame's 13.3 ms (the 80 % rule), 5 % of a 30 FPS frame's 26.7 ms; sixteen such proxies 4.3 ms (32 % and 16 %). The RDP's time is the shadow's fill, a translucent surface ([MATERIALS.md](MATERIALS.md), section 8) | [console, T5b]: the `T3D_SHADOW_COST` rows of `make GAME=examples/t3d TOUR=1`; BENCHMARKS.md "Phase 4 · T5b" |
| Colliders from parts | at the add, 63 µs for the gate's two parts; per frame nothing of their own: each query of the world tests them (a sphere's overlap test against the example's five colliders 2.3 µs, the shadows' ground query 7.0 µs; `T3D_QUERY` row) | [console, T5b] |
| Hidden parts, proxies | a hidden part: nothing per frame, its block at load (about 700 bytes); a proxy: its geometry block (the lantern's, 29 vertices and 42 triangles: about 1.3 KB), `model_shadow_box()` about 1.1 KB; `ShadowGroundConfig` and the colliders take no heap (the world's slots) | [code] |

## 20. Troubleshooting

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
| A scenery object's materials change level at different distances, or one shows twice | its parts are not named as one object: every part of an object, at every level, carries the object's name, the plainer ones with `_lod1` .. `_lod3` (section 12); the `SCENERY` row counts objects with levels |
| A scenery's coarser level never shows | no `_lod1` (a `_lod2` after a gap is skipped: `SCENERY,...,skipped=`), or `lod` false, or the object's rule has no distance (`distance[0]` 0: the rule is skipped, the default ratio applies) |
| A level flips back and forth at one distance | hysteresis 0 (`ModelSceneryDef.hysteresis`, `ModelInstancesDef.hysteresis`): the default 0.1 holds a level within ±10 % of its switch |
| After a jump to another view the levels are the old view's | the choice keeps each level within the hysteresis: `model_scenery_reset_levels()` / `model_instances_reset_levels()` after a camera cut |
| Some moving instances vanish in a busy frame (`stats.dropped`) | the frame's ring had fewer free slots than the table's moving instances: the ones past them in table order are left out (logged once, section 13): raise `MODEL_FRAME_MATRICES`, or make the ones that never move static |
| A scenery object's plainer level is drawn beside its full one, always | its name is not `<name>_lod1` .. `_lod3` exactly: Blender added `.001` to a duplicate (`pines_0l_lod1.001`), or a character follows the digit (`foo_lod1x`), or the level is past 3 (`tree_lod4`). Such a part is an object of its own, drawn at every distance; `SCENERY,...,suspect=` counts them. Rename the object in Blender (`pines_0l_lod1`) and export again |
| A rule names no object | its prefix is not the start of the object's name (rules compare the start, case and all), its `distance[0]` is 0, or its `prefix` is `NULL` (skipped); an earlier rule matched first (the first match wins; `""` matches every name) |
| An instance does not draw | `model_instances_add()` returned −1 (full, or a kind not added: logged once); it is hidden; its matrix is out of range (logged once); its kind's model failed to load (`stats` count nothing for it) |
| A static instance moved with `model_instances_set()` uses a ring slot | for `MODEL_RING_DEPTH` frames, until no queued frame reads its old matrix: by design |
| `model_set_scroll` returns false | the log says why: no texture, a vertex effect, a clamped or non-power-of-two side |
| An object turned by the same angles faces another way than on the CPU path | Tiny3D's `t3d_mat4fp_from_srt_euler()` turns in another order: use `model_matrix_srt()` |
| More than 4 passes refused (`refused` in `model_stats()`) | scene objects with translucent parts each take a pass: fewer of them, or one pass of your own for them |
| In a part list, an opaque part is drawn over by what lies behind it | a translucent part listed before it turned Z writes off for the rest of the call (section 11): list translucent parts last |
| A model scene object casts no shadow | no `SCENE_OBJ_CASTS_SHADOW`, no `.mesh` (its proxy), the scene's `ShadowConfig.mode` is `SHADOW_OFF`, or the scene's `on_draw` calls no shadow pass (`scene_draw_shadows()`, `shadow_ground_draw_scene()`) |
| A model's projected shadow is offset from it, or far smaller | the proxy was exported at another scale or with a transform of its own: `--scale` equal to `MODEL_SCALE`, its transforms applied (section 15); the tour's `T3D_PROXY` row checks it |
| A shadow hangs in the air past the edge of a slope | a projected shadow lies on the level of the ground under its caster (section 15, "On sloped ground"): use blobs on slopes |
| A blob on a terrain is cut by the ground | the ground curves up under it: raise `ShadowGroundConfig.lift`, or keep blobs small |
| A model's shadow lies on its own collider's top | that collider is on a layer the ground finder reads (`COLLISION_LAYER_ENV`): another layer for it, or a smaller `ShadowGroundConfig.reach` |
| A collider from a part blocks an opening | a part's collider is its box: make the colliders parts of their own in Blender (`col_...`, hidden: sections 16, 17) |
| A turned model's collider is too large | the world's boxes are axis-aligned: `MODEL_COLLIDER_SPHERE`, or more, smaller parts |
| A scene object's collider stays put when the object turns | the scene follows its moves, not its turns: a sphere about its axis |
| A collider part is drawn | not hidden (`model_hide_parts()` right after the load), or its name does not start with the prefix (case counts) |

## Source files

| File | Purpose |
|---|---|
| [src/model/model.h](../src/model/model.h) | the API |
| [src/model/model.c](../src/model/model.c) | Tiny3D's start, the pass and its bridges, the ring, the statistics |
| [src/model/model_file.c](../src/model/model_file.c) | models: load, free, draw, parts, scroll; the matrix builders |
| [src/model/model_object.c](../src/model/model_object.c) | scene objects that draw a model |
| [src/model/model_calc.h](../src/model/model_calc.h) | the pure arithmetic: options, boxes, the falloff, the scroll, the file header (host-tested, `tests/host/test_model_calc.c`) |
| [src/model/model_scenery.h](../src/model/model_scenery.h), [model_scenery.c](../src/model/model_scenery.c) | scenery: one large model drawn by part (section 12) |
| [src/model/model_instances.h](../src/model/model_instances.h), [model_instances.c](../src/model/model_instances.c) | instance tables and LOD chains (sections 13 and 14) |
| [src/model/model_select.h](../src/model/model_select.h), [model_select.c](../src/model/model_select.c) | the selection arithmetic of both: names and levels, switches with hysteresis, the scenery's table, the instances' slots and the plan of their order (pure, host-tested, `tests/host/test_model_select.c`) |
| [src/model/model_scenery_pick.c](../src/model/model_scenery_pick.c), [model_instances_pick.c](../src/model/model_instances_pick.c), [model_batch.c](../src/model/model_batch.c) | the placed per-object loops, each file linked only by a game that uses it: the scenery's choice; the instances' choice and placement (pure, host-tested); the batch draw of many copies |
| [src/model/model_ring.c](../src/model/model_ring.c) | the ring's arithmetic (host-tested) |
| [src/model/model_shadow.h](../src/model/model_shadow.h), [model_shadow.c](../src/model/model_shadow.c) | shadows of models: the caster from a model's box, a box proxy (section 15) |
| [src/model/model_collider.h](../src/model/model_collider.h), [model_collider.c](../src/model/model_collider.c) | colliders from a model's parts (section 16) |
| [src/model/model_parts.h](../src/model/model_parts.h), [model_parts.c](../src/model/model_parts.c) | parts that are not drawn (section 17) |
| [src/model/model_shapes.h](../src/model/model_shapes.h) | the pure arithmetic of sections 15 and 16: names by prefix, footprints, the collider a box becomes (host-tested, `tests/host/test_model_shapes.c`) |
| [src/model/model_t3d.h](../src/model/model_t3d.h), [src/model/model_internal.h](../src/model/model_internal.h) | the one header that includes Tiny3D's; what the module's files share ([TINY3D_INTEGRATION.md](TINY3D_INTEGRATION.md#how-the-module-works-inside)) |
| [src/scenes/valley_scene.c](../src/scenes/valley_scene.c) | a large model culled part by part, levels of detail, one part list a frame ([LARGE_SCENES.md](LARGE_SCENES.md)) |
| [examples/t3d/example_model.c](../examples/t3d/example_model.c) | the example's models |
| [examples/t3d/example_check.c](../examples/t3d/example_check.c) | the example's unattended checks |
| [examples/t3d/assets/blender/pane.py](../examples/t3d/assets/blender/pane.py) | the pane model's Blender script (translucent, scrolling water) |
| [examples/t3d/example_world.c](../examples/t3d/example_world.c) | the example's shadows and colliders: a ramp with a lantern on its slope, the gate and its ball, the shadow pass, the views |
| [examples/t3d/assets/blender/gate.py](../examples/t3d/assets/blender/gate.py), [lantern_proxy.py](../examples/t3d/assets/blender/lantern_proxy.py) | the gate with its collider parts; the lantern's shadow proxy (a runtime mesh) |

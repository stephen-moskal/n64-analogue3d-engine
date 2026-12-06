# Configuration Reference

What a game can change in this engine, where, and what it costs: the compile-time limits, the build options, the options a game sets at run time through the API, the screen resolution, and what cannot be configured or switched off today. Each subsystem's own document explains its options in depth; this page is the index to them.

The values and line numbers are those of the tree on 2026-12-03 (Phase 3, after Wave 5); the rows Phase 4 added (the Tiny3D module and its models, light probes, terrain, shadows on other ground, texel formats and palettes, the build options of Tiny3D and of the valley) are those of the tree at Phase 4's end, 2026-12-06. Struct sizes are from the debug build for the N64 (32-bit pointers).

## How to change a limit

Every limit below is a `#define` (a few are `enum` constants) in an engine header or source file. There are two ways to change one:

- **A define marked `#ifndef`** in the **Where** column (the sound module's five limits, the floor and blob-shadow world constants, the camera's default orbit limits, the mesh texture resolver's defaults, `FONT_GAME_COUNT`, the mesh geometry placement switches) can be set for the whole build without editing an engine file: add `CFLAGS += -DNAME=value` to the game's `game.mk` (the demo's is `src/scenes/game.mk`; the Makefile includes it for every file it compiles), then `make clean` (with `GAME=<dir>` for a game of its own) and build, because make does not track `CFLAGS`. Never `#define` one in a game's source file: only that file would see the value, and the engine's files would disagree with it.
- **Every other define** is changed by editing its line. The build tracks header dependencies, so every file that uses the value is rebuilt.

Either way, the asset tools that read a header (`tools/mesh_build.py` reads `mesh.h`, `tools/anim_build.py` reads `anim_sprite.h`, `tools/dialog_build.py` reads `dialog.h` and `ui_layer.h`, keeping its deliberate margins below their values) rebuild the assets that depend on it when the header changes; a value set with `-D` is not seen by them, which is one reason the format limits below have no `#ifndef`. One tool keeps copies that do **not** follow the header and must be edited by hand: `tools/blender_mesh_export.py` repeats the mesh limits (it runs inside Blender and cannot read `mesh.h`); and a few static asserts compare against a limit exactly. The rows say where. `#ifndef` guards for the remaining safe limits are planned ([ROADMAP_v2 §7.8](ROADMAP_v2.md#78-the-engine-as-a-product-for-developers-audit-of-2026-12-03), F28).

The **Change** column of the tables says how much care a change needs:

| Change | Meaning | What to check afterwards |
|---|---|---|
| **safe** | Sizes ordinary static or heap memory, or is a plain tunable. Nothing else depends on its value. | Both build variants (`tools/ci_build.sh` builds both and fails on any warning), the host tests, the RAM budget (`tools/rom_budget.py` in CI: 1,024 KB of static RAM in the release build), and the benchmark steps that use the feature. |
| **layout** | Sizes an array, a struct or a stack frame that a drawing loop reads per element and that `src/engine/hot_data.ld` pins to a fixed D-cache colour ([HARDWARE.md](HARDWARE.md#cpu-caches-and-code-placement)). The row names the group. | The above, then `tools/hot_data.py` and `tools/hot_text.py` on both ELFs (CI runs them), and `tools/hot_map.py --diff` against the build before the change. A change to a pinned group makes the build **hot-changing** ([WORKFLOW.md](WORKFLOW.md#hot-neutral-or-hot-changing)): it needs a console run with and without `LAYOUT_PAD=448`. Each group is followed by a pad up to the next group's colour, so a group that grows past that colour keeps the layout correct but costs up to 8 KB more RAM in the pad. In this repository only the integrator edits `hot_data.ld`, `hot_text.ld` and the two checkers. |
| **format** | Also a limit of an asset format or of the tool that builds the assets. | The assets rebuild (the Makefile rule depends on the header); the row says the most the file format can hold. |
| **fixed** | Set by the hardware, or assumed in places a change would not reach. | Do not change it; the row says why. |

Some rows narrow their class (*safe to raise only*, *safe at 240 or more*), and **coupled** means the value must change together with the places the row names, which do not follow it by themselves.

Two pinned things grow without a `#define`: a new profiler slot (`ProfSlot` in `src/debug/profiler.h`, `PROF_SLOT_COUNT` is 25: 6 bytes of counters each) and a new stats counter (`EngineStats` in `src/debug/stats.h`, 120 bytes today). Both live in the common group at colour 0x0000 (`hot_data.ld:123-124`), which runs to 0x0193; the triangle formats start at colour 0x0200. The recipes are in EXTENDING.md: [Add a profiler slot](EXTENDING.md#add-a-profiler-slot), [Add a stats counter](EXTENDING.md#add-a-stats-counter).

## Limits and tunables

### Engine core (`src/engine/`)

| Limit | Value | Where | What it sizes (memory per unit) | Change |
|---|---|---|---|---|
| `ENGINE_SCREEN_W` | `320` | `src/engine/engine_config.h:9` | framebuffer width | **fixed**: see [The screen resolution](#the-screen-resolution) |
| `ENGINE_SCREEN_H` | `240` | `src/engine/engine_config.h:10` | framebuffer height | **fixed**: see [The screen resolution](#the-screen-resolution) |
| `ENGINE_FB_COUNT` | `3` | `src/engine/engine_config.h:11` | framebuffers (153,600 B each at 320×240×16 bit); the sky's palette ring is one more (`TLUT_RING`, `src/render/skybox.c:13`) | **safe**, untested at other values: the pacing, the frame queue's pool and the input-lag figures were all measured with three ([ENGINE.md](ENGINE.md#pacing-and-time-s62)) |
| `ENGINE_MAX_DT` | `0.1f` | `src/engine/engine_config.h:15` | the longest `dt` (s) handed to update code after a stall | **safe** |
| `ENGINE_GUARD_MARGIN` | `1024.0f` | `src/engine/engine_config.h:20` | the guard band (screen pixels): a triangle with a vertex further outside the screen is dropped | **fixed**: beyond it the RDP's fixed-point edge coefficients overflow |
| `FRAME_QUEUES` | `4` | `src/engine/engine.c:182` | recorded frames in the pool; each queue keeps its largest frame (~100 B per triangle) until `engine_frame_queue_release()` | **safe**: fewer, and the CPU waits when every queue is still in flight |
| `ENGINE_AFTER_RDP_PER_FRAME` | `32` | `src/engine/engine.h:148` | `engine_call_after_rdp()` calls kept per recorded frame (sized for a `texture_cleanup()` of all 16 slots plus 16 surfaces); outside drawing there is no limit. A call past it while a frame records is dropped: its memory stays allocated (a leak, never a use after free), `engine_after_rdp_dropped()` counts it, debug builds assert | **safe**: free many things in update or cleanup code, not in draw code |
| `PACE_TIMEOUT_MS` | `100` | `src/engine/engine.c:28` | the longest low-latency pacing waits for the last frame to show | **safe** |
| `REFRESH_HZ_BEFORE_INIT` | `60` | `src/engine/engine.c:29` | the display rate `engine_set_fps_limit()` and the kept frame budget assume before `display_init()` (libdragon reports 0 until then); `engine_init()` sets the budget again once the rate is known (`display_get_refresh_rate()`, rounded) | **safe** |
| `BOOT_LOG_SECONDS` | `20` | `src/engine/engine.c:435` | debug builds: `BOOT` rows after reset (D32) | **safe** |
| `DISPLAY_FILTER_DEFAULT` | `DISPLAY_FILTER_BILINEAR` | `src/engine/display_opts.h:46` | the VI filter at boot | **safe**; every benchmark before Phase 3 S11a ran bilinear ([DISPLAY.md](DISPLAY.md)) |
| `DISPLAY_GAMMA_DEFAULT` | `DISPLAY_GAMMA_OFF` | `src/engine/display_opts.h:47` | the VI gamma at boot | **safe** |
| `DISPLAY_APPLY_TIMEOUT` | `30` | `src/engine/display_opts.h:100` | frames a VI change may take to show before it is logged as timed out | **safe** |
| `ENGINE_INSTANCE_TABLE_BYTES` | `2048` | `src/engine/instance_table.h:24` | the running scene's per-object draw table | **layout**: the instance group at colour 0x0920 (`hot_data.ld:148-152`; `GROUPS` in `tools/hot_data.py:104`) ends exactly where the vertex cache's group starts (0x1120) |
| `ENGINE_INSTANCE_TABLE_HOT` | `1536` | `src/engine/instance_table.h:25` | the table's part clear of the projected shadows' scratch (colour 0x0F20); `HOT_PREFIX` in `tools/hot_data.py:166` counts 48 × 32 B | **layout** |
| `INSTANCE_MAX` | `64` | `src/render/instance.h` (from `ENGINE_INSTANCE_TABLE_BYTES` / 32) | position-and-scale entries of the engine's instance table (`instance_add()` returns -1 past it; [RENDERING.md](RENDERING.md#drawing-many-objects)) | **layout**: follows the table's size |
| `INSTANCE_SHADOW_HOT` | `48` | `src/render/instance.h` (from `ENGINE_INSTANCE_TABLE_HOT` / 32) | entries a shadow pass reads at colours clear of the shadow scratch; past it shadows are drawn, a little slower each (debug builds log once) | **layout** |
| `INSTANCE_MATRIX_MAX` | `22` | `src/render/instance.h` (from `ENGINE_INSTANCE_TABLE_HOT` / 68) | matrix-and-mesh entries (`instance_matrix_add()` returns -1 past it) | **layout**: the matrix loop's machine code indexes the mesh array at 22 × 64 bytes |
| `ENGINE_GEOMETRY_COLOUR_LO` | `0x0520` | `src/engine/hot.h:62` | start of the D-cache colour window mesh geometry blocks are placed in (D26) | **layout**: just above the pinned camera and lighting copies (0x0200–0x051B) |
| `ENGINE_GEOMETRY_COLOUR_HI` | `0x0F20` | `src/engine/hot.h:63` | end of the window: the projected shadows' scratch | **layout** |
| `ENGINE_GEOMETRY_COLOUR_MAX` | `0x1120` | `src/engine/hot.h:64` | how far a block too big for the window may reach clean in the mesh phase: the vertex cache | **layout** |
| `ENGINE_DCACHE_BYTES` | `8192` | `src/engine/hot.h:61` | the VR4300's data cache | **fixed**: hardware |

### Scenes (`src/scene/`)

| Limit | Value | Where | What it sizes (memory per unit) | Change |
|---|---|---|---|---|
| `SCENE_MAX_OBJECTS` | `32` | `src/scene/scene.h:18` | objects per scene: 80 B each in every `Scene` struct (each scene is a static; its collision and physics worlds are in it too) | **safe**: raising costs RAM only; lowering below what a scene needs fails loudly where a static assert guards it (`src/scenes/showcase_scene.c:51`: the showcase's 22 props), elsewhere `scene_add_object()` returns -1 and debug builds log the limit once |
| `SCENE_MAX_TEXTURES` | `16` | `src/scene/scene.h:19` | textures a scene declares in `texture_paths` / `texture_slots` (8 B each per `Scene`); they load into the global slots below | **safe** |

### Meshes, levels of detail (`src/render/mesh*.h`)

| Limit | Value | Where | What it sizes (memory per unit) | Change |
|---|---|---|---|---|
| `MESH_MAX_VERTICES` | `512` | `src/render/mesh.h:13` | vertices per mesh; the projected shadows' scratch (`shadow_scr`, `shadow_state`: 13 B per vertex, 6,656 B) | **layout** + **format**: the shadow group at colour 0x0F20 (`hot_data.ld:141-145`, `tools/hot_data.py:103`) ends exactly at colour 0x0920, where the instance table starts: any increase pushes the instance table's pad to the next 8 KB (about 8 KB of RAM), a decrease leaves a pad of the same size (no RAM saved). `mesh_build.py` reads it; MSH1 holds up to 65,535. `tools/blender_mesh_export.py:92` repeats it: change both. One more `mesh_add_vertex()` returns -1 and asserts in debug builds (the triangles that name it would come out wrong) |
| `MESH_MAX_INDICES` | `1024` | `src/render/mesh.h:14` | indices per mesh (341 triangles); the loader's largest file | **safe** + **format** (`mesh_build.py` reads it; MSH1 holds up to 65,535; `tools/blender_mesh_export.py:93` repeats it: change both). A triangle past it is dropped by `mesh_add_triangle()`, which asserts in debug builds |
| `MESH_MAX_MATERIALS` | `8` | `src/render/mesh.h:15` | materials per mesh: 12 B each in every `Mesh` (932 B today); the geometry block holds only the materials a mesh has | **safe** up to 32 + **format** (MSH1 holds up to 256; `tools/blender_mesh_export.py:94` repeats it: change both). `Mesh.fx_mask` holds a bit per material (Phase 3 S11b): 16 bits in padding up to 16 materials, 32 bits (4 B more per `Mesh`) up to 32, a compile error past 32 (`mesh.h`). One more `mesh_add_material()` returns -1 and asserts in debug builds (a group would get no material) |
| `MESH_MAX_GROUPS` | `16` | `src/render/mesh.h:16` | face groups per mesh: 48 B each in every `Mesh` | **safe** + **format** (`tools/blender_mesh_export.py:95` repeats it: change both). One more `mesh_begin_group()` returns -1 and asserts in debug builds (its triangles would land in the group before) |
| `MESH_GROUP_MAX_VERTS` | `32` | `src/render/mesh.h:17` | vertices per face group: the vertex cache (`mesh_vcache`, `mesh_vflag`: 49 B per vertex, 1,568 B) | **layout** + **format**: the vertex-cache group at colour 0x1120 (`hot_data.ld:155-160`, `tools/hot_data.py:105`) ends at 0x173F, 0xC0 bytes below the mesh phase's stack (0x1800 in the debug build after Wave 5 WC8, 0x1810 in release; `tools/hot_data.py` prints the ranges). At most 32: MSH1 version 1 checks group ranges in a 32-bit mask (`src/render/mesh_load.c:39`, `FORMAT_LIMITS` in `mesh_build.py`). It can only be lowered, which splits groups sooner (more per-group work); `tools/blender_mesh_export.py:309` repeats it: change both |
| `MESH_INITIAL_VERTICES` | `16` | `src/render/mesh_build.c:14` | the builder's first allocation, doubled as needed | **safe** |
| `MESH_INITIAL_INDICES` | `48` | `src/render/mesh_build.c:15` | the same for indices | **safe** |
| `MESH_LOD_MAX_LEVELS` | `4` | `src/render/mesh_lod.h:35` | levels per chain: 20 B each in a `MeshLOD` (104 B), ~960 B each in a `MeshLodChain` (3,888 B: one `Mesh` per level), 12 B each in `MeshLodBands` (64 B) | **safe** |
| `MESH_LOD_DEFAULT_RATIO` | `8.0f` | `src/render/mesh_lod.h:36` | level 1's switch, in radii; each further level twice the one before | **safe**; per chain at run time: `mesh_lod_set_ratio()` ([LOD.md](LOD.md#selection)) |
| `MESH_LOD_DEFAULT_HYSTERESIS` | `0.1f` | `src/render/mesh_lod.h:37` | ±10 % around each switch | **safe**; per chain: `mesh_lod_set_hysteresis()` |
| `MESH_GEOMETRY_PAGES` | `1` | `src/render/mesh.h:351` (`#ifndef`) | 1: the geometry blocks of one pass through the colour window share one 8 KB-aligned allocation (the bytes below the window are paid once per pass); 0: one allocation per block ([MESH_SYSTEM.md](MESH_SYSTEM.md#geometry-placement-s91-d26)) | **safe**: heap only, the blocks keep their colours |
| `MESH_GEOMETRY_FIRST_ALONE` | `1` | `src/render/mesh.h:354` (`#ifndef`) | 1: the first block after `mesh_placement_reset()` gets an allocation of its own size (a scene that loads one mesh at a time holds no reserved window); 0: it opens a page too | **safe**: heap only |
| `MESH_BLOCK_ALIGN` | `16` | `src/render/mesh.h:361` (`#ifndef`) | the alignment of each geometry block and of the vertices in it: a power of two, at least 16, dividing `ENGINE_GEOMETRY_COLOUR_LO` (`mesh_build.c` asserts it) | **layout**: it changes where blocks sit in the colour window, and `tools/mesh_build.py` reads the header's value for its size report (a `-D` value is not seen there) |
| `MESH_TRANSLUCENT_BLENDER`, `MESH_TRANSLUCENT_Z_WRITE` | `RDPQ_BLENDER_MULTIPLY`, `false` | `src/render/mesh.h:150-151` | how translucent groups blend, and whether they write depth ([RENDERING.md](RENDERING.md#what-you-can-configure)) | **safe** to try: a translucent group that writes depth hides what is drawn behind it later |
| `MESH_DECAL_ZMODE`, `MESH_DECAL_Z_WRITE` | `ZMODE_DECAL`, `false` | `src/render/mesh.h:152-153` | the Z mode of decal groups, and whether they write depth ([RENDERING.md](RENDERING.md#decals-phase-3-s8)) | **safe** to try |
| `MESH_ORDER_CHECK_SLACK` | `0.5f` | `src/render/mesh.h:157` | world units of misorder the debug builds' translucent-order check tolerates | **safe** (debug builds only) |
| `MATERIAL_FX_RATE_ONE` | `16` | `src/render/mesh.h:99` | material effects (Phase 3 S11b): scroll-rate units per texel per second in `MaterialFx` and MSH1; with `MATERIAL_FX_RATE_MAX` (32767) the rates reach ±2047.9 texels per second in 1/16 steps ([RENDERING.md](RENDERING.md#material-effects-phase-3-s11b)) | **format**: the record's and the file's unit, `tools/mesh_build.py` reads it; a change needs every mesh file rebuilt |
| `MATERIAL_FX_DETAIL_SCALE_MIN`, `_MAX` | `-10`, `5` | `src/render/mesh.h:114-115` | the detail texture's scale range (log₂ of detail texels per base texel) | **fixed**: the RDP tile's shift field (−10..5); `mesh_build.py` and the loader read it |
| effect records | one 16-byte `MaterialFx` per material with effects | `mesh.h` (`Mesh.fx_mask`, a `MeshFxMask`: one bit per material) | the geometry block grows 16 B per such material; every `Mesh` grows 4 B (the record pointer) | **safe**: the mask's width follows `MESH_MAX_MATERIALS` (16 bits up to 16, 32 bits up to 32, a static assert against its width) |

### Lighting, shadows, floor (`src/render/`)

What these features do and how a scene sets them up: [LIGHTING.md](LIGHTING.md).

| Limit | Value | Where | What it sizes (memory per unit) | Change |
|---|---|---|---|---|
| `MAX_POINT_LIGHTS` | `4` | `src/render/lighting.h:12` | point lights per scene: 36 B each in every `LightConfig` (216 B, a static assert: its pinned copy has no room), 17 B each in `mesh_draw()`'s stack frame (`LightVertex`), 84 B each in a `LightAnimTrack` (352 B) | **layout**: the frame's pinned lighting copy `view_light` sits in the group at colour 0x0200 (`hot_data.ld:81`, `tools/hot_data.py:99`), which ends at 0x051B, 4 B below the geometry window (`ENGINE_GEOMETRY_COLOUR_LO`). One more light pushes the camera copy onto the window and `hot_data.py` fails ("pinned view_camera shares ... D-cache lines with the mesh geometry window"): the window must move with it, and the mesh phase's stack range changes. A `point_light_count` above it is drawn as this many (the frame's copy is clamped, debug builds log it once) |
| `POINT_LIGHT_DEFAULT_RADIUS` | `400.0f` | `src/render/lighting.h:30` | the reach of `POINT_LIGHT_DEFAULT` / `POINT_LIGHT()` (world units; the demo's world scale) | **safe** |
| `SHADOW_DARKNESS_MIN`, `SHADOW_DARKNESS_MAX` | `0.0f`, `1.0f` | `src/render/lighting.h:67-68` | the range the frame's copy of `ShadowConfig.darkness` is clamped to (`scene_draw()`) | **fixed**: past 1.125 the shadow's grey goes negative before its 8-bit cast (`shadow.c`, pinned) |
| `FLOOR_Y` | `-100.0f` | `src/render/floor.h` (`#ifndef`) | the floor's height; also `lighting_init()`'s default `shadow.floor_y` and `floor_shadow_decal()`'s plane (one value since Wave 5, F16) | **safe**; `-D` in `CFLAGS` and a clean build ([LIGHTING.md](LIGHTING.md#the-floor)); the Legacy scene's ground and platform colliders and the Showcase's courtyard follow it, the Legacy scene's other props are placed for −100. A value that is not a round float can add a constant to `floor.o`'s pinned block (`hot_data.py` checks it) |
| `FLOOR_HALF_SIZE` | `500.0f` | `src/render/floor.h` (`#ifndef`) | the floor's half extent (the showcase repeats it, `SHOW_FLOOR_HALF`) | **safe**, as `FLOOR_Y` |
| `FLOOR_TILES` | `10` | `src/render/floor.h` (`#ifndef`; `TILE_COUNT` in `floor.c` before Wave 5) | tiles per side: the floor grid (`grid`, `grid_depth`, `grid_valid`: 17 B per grid vertex, (`FLOOR_TILES` + 1)² vertices, 2,068 B today); 2 triangles and a lit colour per tile every frame | **layout**: the floor group at colour 0x0700 (`hot_data.ld:135-139`, `tools/hot_data.py:102`) ends 12 B before the shadow group's colour 0x0F20. One more tile per side pushes the shadow group's pad to the next 8 KB (about 8 KB of RAM); from 16 tiles per side the grid reaches the floor phase's stack (0x19F0 in the debug build) and `hot_data.py` fails. Fewer tiles are safe |
| `FLOOR_Z_BIAS` | `0.005f` | `src/render/floor.h` | the floor's depth bias under objects; decal shadows add the same | **safe** |
| `FLOOR_LIGHT_R` (`_G`, `_B`) | `0xB0` | `src/render/floor.h` (`#ifndef`) | the light tiles' colour before lighting: the default of `floor_set_colors()` | **safe**; at run time `floor_set_colors(light, dark)` (Wave 5 WC8, F16: engine-wide state, back to the game's defaults at every `scene_init()` unless `SCENE_INHERIT_FLOOR`; [LIGHTING.md](LIGHTING.md#the-floor)) |
| `FLOOR_DARK_R` (`_G`, `_B`) | `0x50` | `src/render/floor.h` (`#ifndef`) | the dark tiles' colour: the other default of `floor_set_colors()` | **safe**, as above |
| `SHADOW_OFFSET_DEFAULT` | `0.01f` | `src/render/lighting.h` | how far shadows float above the floor plane in the offset mode (`ShadowConfig.offset` after `lighting_init()`) | **safe**; per scene in `ShadowConfig.offset` |
| `SHADOW_DEPTH_BIAS_DEFAULT` | `0.0f` | `src/render/lighting.h` | `ShadowConfig.depth_bias` after `lighting_init()`: the depth added to shadows (`floor_shadow_decal()` sets `FLOOR_Z_BIAS`) | **safe**; per scene in `ShadowConfig.depth_bias` ([RENDERING.md](RENDERING.md#shadows-offset-or-decal)) |
| `SHADOW_BLOB_RADIUS_DEFAULT` | `80.0f` | `src/render/lighting.h` (`#ifndef`) | `ShadowConfig.blob_radius` after `lighting_init()` (world units) | **safe**; per scene in `ShadowConfig.blob_radius` |
| `SHADOW_BLOB_REFERENCE_BOUND` | `80.0f` | `src/render/shadow.h` (`#ifndef`) | the caster `bound_radius` whose blob is `blob_radius` wide (others scale, 0.5–2×) | **safe**, compile-time only (pinned code, `shadow_draw_blob()`): a value that is not a round float can add a constant to `shadow.o`'s pinned block |
| `SHADOW_BLOB_MAX_HEIGHT` | `400.0f` | `src/render/shadow.h` (`#ifndef`) | a caster higher than this above the plane casts no blob | **safe**, as above |
| `SHADOW_GROUND_REACH_DEFAULT` | `16.0f` | `src/render/shadow_ground.h` (`#ifndef`) | `ShadowGroundConfig.reach` in `SHADOW_GROUND_CONFIG()`: how far above a caster's position the ground under it is looked for ([LIGHTING.md](LIGHTING.md#shadows-on-other-ground)) | **safe**; per call in the config |
| `SHADOW_GROUND_LIFT_DEFAULT` | `1.0f` | `src/render/shadow_ground.h` (`#ifndef`) | `ShadowGroundConfig.lift`: a ground shadow's lift along the ground's normal | **safe**; per call in the config |
| `SHADOW_GROUND_MIN_NORMAL_Y` | `0.2f` | `src/render/shadow_ground_calc.h` (`#ifndef`) | ground steeper than this (the unit normal's y, about 78°) holds no blob | **safe**: 0 < value ≤ 1 |
| `SHADOW_GROUND_SIDES_DEFAULT` | `4` | `src/render/shadow_ground.h` (`#ifndef`) | `ShadowGroundConfig.sides` in `SHADOW_GROUND_CONFIG()`: a blob's corners, 4 the square (2 triangles), 5 and up a round blob (n − 2 triangles); build the config with the macro (a field-by-field fill leaves .sides at the 0xFE pattern: clamped, logged once in debug builds) | **safe**; per call in the config |
| `SHADOW_GROUND_MAX_SIDES` | `12` | `src/render/shadow_ground_calc.h` (`#ifndef`) | the most corners a round blob takes (`.sides` above is clamped to it): the corners are an array on the stack of `shadow_draw_blob_ground()`, under the shadow pass | **safe** from 4 (a static assert: below it the square would be clamped away) up to about 16 (12 bytes of stack a corner, the pass's stack lies over pinned data: `tools/hot_data.py`) |

### Light probes (`src/render/light_probe.h`)

What probes are for, the bake and the API: [LIGHTING.md](LIGHTING.md#light-probes). `tools/probe_build.py` reads the limits marked **format** from the header (the `#define NAME number` lines), so the tool and the loader cannot drift.

| Limit | Value | Where | What it sizes (memory per unit) | Change |
|---|---|---|---|---|
| `LIGHT_PROBE_MAX_SIDE` | `64` | `src/render/light_probe.h` | probes along one axis of a grid | **safe** up to 65,535 (u16 in LPB1); `probe_build.py` follows |
| `LIGHT_PROBE_MAX_PROBES` | `8192` | `src/render/light_probe.h` | probes in one grid: 9 B each in the set's one allocation (72 KB at the limit) | **safe** up to 65,535; also bounds the largest file the loader opens |
| `LIGHT_PROBE_MAX_POINTS` | `256` | `src/render/light_probe.h` | loose points in one set: 21 B each; every sample reads every point | **safe**; a sample's cost grows with it |
| `LIGHT_PROBE_REACH_SPACINGS` | `2` | `src/render/light_probe.h` | a set of points without a `"reach"` in its source reaches this many times its widest spacing (the largest distance from a point to its nearest neighbour); a sample blends every point within the reach | **safe**: read by `tools/probe_build.py` (a rebuild of the sets); per set, `"reach"` in its JSON |
| `LIGHT_PROBE_COLOR_ONE`, `LIGHT_PROBE_DIR_ONE` | `128`, `127` | `src/render/light_probe.h` | a stored colour byte per 1.0 (colours 0..1.99), a stored direction component per 1.0 | **format**: every set rebuilt (`make` does it) |
| `LIGHT_PROBE_RECORD_BYTES`, `_POINT_BYTES`, `_HEADER_BYTES`, `_FILE_VERSION` | `9`, `12`, `48`, `2` | `src/render/light_probe.h` | LPB1's layout (version 2: a set of points carries its reach) | **fixed**: a new layout is a new version |
| `LIGHT_PROBE_SMOOTH_SECONDS` | `0.15f` | `src/render/light_probe.h` (`#ifndef`) | a default time constant for `light_probe_smooth()` (callers pass their own) | **safe** |
| `LIGHT_PROBE_LUMA_R`, `_G`, `_B` | `0.30f`, `0.59f`, `0.11f` | `src/render/light_probe.h` (`#ifndef`, all three together) | the weight of each channel in a sample's dominant direction; the bake tool uses the same (`LUMA` in `tools/blender_bake_light.py`) | **safe**; keep the tool's equal |
| `LIGHT_PROBE_POINT_NEAR` | `1.0f` | `src/render/light_probe.h` (`#ifndef`) | the smallest distance a loose point counts at (world units) | **safe** |
| `LIGHT_PROBE_VIEW_SIZE`, `_KEY_REACH`, `_POINT_REACH` | `4`, `0.35f`, `24.0f` | `src/debug/light_probe_view.h` (`#ifndef`) | the tuning view's squares (pixels) and how far toward its key a probe's dot is drawn; the view's commands stay in the frame queues until the next scene switch (114 bytes of heap per probe drawn, measured in ares) | **safe** |

### Camera (`src/render/camera.c`)

| Limit | Value | Where | What it sizes (memory per unit) | Change |
|---|---|---|---|---|
| `CAMERA_ELEVATION_LIMIT` | `1.4835f` | `src/render/camera.h` (`#ifndef`) | the default orbit's elevation limit (±85°) of a camera whose `CameraConfig` leaves `elevation_min`/`_max` at 0 (`CAMERA_DEFAULT` has it) | **safe**; per camera at run time: `CameraConfig.elevation_min`/`_max`, `camera_set_orbit_limits()` (Wave 5 WC8, F17; [CAMERA.md](CAMERA.md#orbital-parameters)) |
| `CAMERA_DISTANCE_MIN` | `100.0f` | `src/render/camera.h` (`#ifndef`) | the default orbit's nearest distance | **safe**; per camera: `CameraConfig.distance_min`, `camera_set_orbit_limits()` |
| `CAMERA_DISTANCE_MAX` | `1500.0f` | `src/render/camera.h` (`#ifndef`) | the default orbit's farthest distance | **safe**; per camera: `CameraConfig.distance_max`, `camera_set_orbit_limits()` |
| `CAMERA_ELEVATION_BOUND` | `1.5533f` | `src/render/camera.h` (`#ifndef`) | the largest elevation an orbit limit may name (89°): a limit past it is clamped (straight up or down the view has no defined up), debug builds log once | **safe**, below π/2 |
| `COLLISION_OFFSET` | `5.0f` | `src/render/camera.c:8` | camera collision: how far in front of a hit the camera is put | **safe** |

### Textures and TMEM (`src/render/texture.h`, `tmem.h`)

| Limit | Value | Where | What it sizes (memory per unit) | Change |
|---|---|---|---|---|
| `TEX_MAX_SLOTS` | `16` | `src/render/texture.h` | global texture slots (24 B each, plus the loaded sprite on the heap: 2 KB for 32×32 RGBA16, 512 B and a palette for CI4). The engine reserves none; the demo's plan is `src/scenes/game_textures.h` (0–5 the cube faces, 6–7 the billboards, 8–15 the mesh texture resolver's default range) ([TEXTURES.md](TEXTURES.md#texture-slots)) | **safe** up to 32 (a static assert: `texture_slot_pick()` keeps the slots in a 32-bit mask). The resolver's default range follows it (the upper half); a game's own slot numbers must stay below it. `texture_cleanup()` of every slot from draw code counts against `ENGINE_AFTER_RDP_PER_FRAME` (32) |
| `TEX_SLOT_NONE` | `(-1)` | `src/render/texture.h` | `texture_load()`'s failure value | **fixed** |
| `TMEM_MAX_ENTRIES` | `16` | `src/render/tmem.h:65` | textures the TMEM owner tracks (10 B each) | **fixed** in practice: TMEM holds at most 16 palettes, and more entries could only track tiny textures |
| `TMEM_BYTES` | `4096` | `src/render/tmem.h:61` | the RDP's texture memory | **fixed**: hardware |
| `TMEM_BLOCK` | `128` | `src/render/tmem.h:62` | the TMEM owner's planning block: one CI4 palette | **fixed**: the RDP's palette layout |
| `TMEM_ORDER_MAX_STRIDE` | `128` | `src/render/tmem.h:203` | the largest table entry `texture_order_table()` reorders (a stack buffer of this size) | **safe** |
| `MAX_ORDERED` | `255` | `src/render/texture.c:538` | draws `texture_order_table()` orders at once | **fixed**: the order is a byte permutation (`tmem_order()`) |
| `TMEM_MAX_LEVELS` | `8` | `src/render/tmem.h:137` | mip levels a `TmemChain` describes (Phase 3 S11b, [TEXTURES.md](TEXTURES.md#mip-chains-and-pairs-phase-3-s11b)) | **fixed**: the RDP's eight tiles |
| `FX_MAX_LEVELS` | `7` | `src/render/texture_fx.c:23` | mip levels a material draws (TILE0..TILE6); a sprite with more draws its first 7 | **fixed**: TILE7 is libdragon's for palette loads |
| `MATERIAL_FX_HANDLE_MIN` | `0x400` | `src/render/material_fx.h:97` | the smallest value an effect material's drawn `texture_slot` holds (its record's handle), above every slot number | **fixed**: `TEX_MAX_SLOTS` must stay below it (a static assert) |
| `DRAW_ORDER_MAX` | `255` | `src/render/draw_order.h:25` | entries `draw_order_table()` orders back to front in one call | **fixed**: the order is a byte permutation |
| `TEX_SIZE_DEFAULT` | `32` | `src/render/texture.h` | the texture size the cube and the billboards assume for a slot that is empty when they read it; otherwise both take the sprite's own size (since Wave 5; before, `BB_TEX_SIZE` and `TEX_SIZE` fixed 32×32 for every billboard and cube face, F37) | **safe** |
| `MESH_TEXTURES_MAX` | `8` | `src/render/mesh_textures.h` (`#ifndef`) | distinct sprites one `MeshTextures` (the mesh texture resolver) tracks: 37 B each in every `MeshTextures` | **safe**; past it a material is drawn flat (debug builds log the limit once) |
| `MESH_TEXTURES_SLOT_LO_DEFAULT`, `_HI_DEFAULT` | `TEX_MAX_SLOTS / 2`, `TEX_MAX_SLOTS - 1` (8, 15) | `src/render/mesh_textures.h` (`#ifndef`) | the resolver's slot range when a game gives none (per resolver: `MeshTexturesConfig.slot_lo` / `slot_hi`) | **safe** |
| `MESH_TEXTURES_PREFIX_DEFAULT`, `_SUFFIX_DEFAULT` | `"rom:/"`, `".sprite"` | `src/render/mesh_textures.h` (`#ifndef`) | where the resolver finds a sprite by name (per resolver: `.prefix`, `.suffix`) | **safe** |
| `MESH_TEXTURES_ROW_DEFAULT` | `"MESH_TEX"` | `src/render/mesh_textures.h` (`#ifndef`) | the resolver's debug log rows (per resolver: `.log_row`) | **safe** |
| `MESH_TEXTURES_NAME`, `MESH_TEXTURES_PATH` | `32`, `96` | `src/render/mesh_textures.h` | bytes of a sprite name and of its path, terminators included | **safe** (`MESH_TEXTURES_NAME` costs `MESH_TEXTURES_MAX` B per unit in every `MeshTextures`) |
| texel formats | RGBA16 (`MKSPRITE_FLAGS`) | each texture's `assets/<name>.mksprite` | any of RGBA16, RGBA32, CI4, CI8, I4, I8, IA4, IA8, IA16 per texture (Phase 4 X1, [TEXTURES.md](TEXTURES.md#formats)); `texture_format_info()` / `texture_format_tmem()` say what each takes | **safe**: per texture |
| `PALETTE_MAX_CYCLES` | `4` | `src/render/palette.h` (`#ifndef`) | cycles per animated palette (8 B each in every `PaletteAnim`); past it `palette_anim_cycle()` returns false ([TEXTURES.md](TEXTURES.md#palette-operations-phase-4-x1)) | **safe** |
| `TEXTURE_PALETTE_RING` | `ENGINE_FB_COUNT + 1` (4) | `src/render/texture_palette.h` | palette buffers per animated slot (each `entries` × 2 B): one per frame in flight and the one recording | **fixed**: fewer would let the CPU write a palette a queued frame still loads |
| `PALETTE_RATE_ONE`, `PALETTE_TINT_FULL` | `16`, `255` | `src/render/palette.h` | units of a cycle rate (1/16 entry a second) and of a tint amount | **fixed**: the formats of `PaletteCycle` and the tint |

### Particles (`src/render/particle.h`)

| Limit | Value | Where | What it sizes (memory per unit) | Change |
|---|---|---|---|---|
| `PARTICLE_MAX_POOL` | `128` | `src/render/particle.h:12` | particles, for the whole engine: 44 B each (5,632 B); past it `particle_emitter_create()` returns -1 and debug builds log the limit once | **layout**: the particle group at colour 0x0300 (`hot_data.ld:162-166`, `tools/hot_data.py:106`) ends at 0x18FF, 0x30 bytes below the particle phase's stack (0x1930 in the debug build since Phase 3 S7b, whose textured particles grew `particle_draw()`'s frame from 416 to 464 B; 0x1960 at Wave 5 WC8; the release build's stack starts at 0x1970): one more particle fits (44 B), a second reaches the stack and `hot_data.py` fails. The same room is what a larger post-draw frame takes: [PARTICLES.md](PARTICLES.md#the-particle-phases-stack-toolshot_datapy) says what to do when the check fails At most 255 in any case (`ParticleBatch` keeps pool indices in bytes) |
| `PARTICLE_MAX_EMITTERS` | `8` | `src/render/particle.h:13` | emitters, for the whole engine: 32 B each (past it `particle_emitter_create()` returns -1 and debug builds log the limit once); also the two `ParticleBatch` records (`src/render/particle_internal.h`, 2 B per emitter each, 20 B per record since S7b) on `particle_draw()`'s stack frame | **layout**: each extra emitter grows the pinned particle phase's frame by ~4 B, and the phase's stack starts only 0x30 B above the particle pool (0x1930 against 0x18FF in the debug build since S7b, room shared with `PARTICLE_MAX_POOL`): past that `tools/hot_data.py` fails. At most 8: a batch keeps its textured slices in one byte (a static assert) |

### Atmosphere, sky, colour grade (`src/render/`)

| Limit | Value | Where | What it sizes (memory per unit) | Change |
|---|---|---|---|---|
| `SKY_MAX_BANDS` | `5` | `src/render/atmosphere.h:25` | gradient bands of a `SkyConfig` (4 B each); a larger `band_count` is clamped by `atmosphere_set_sky_config()` / `atmosphere_apply()` (debug builds log it once) | **safe** |
| `ATMOSPHERE_PRESET_COUNT` | `7` | `src/render/atmosphere.h:48` | the built-in presets (`atmosphere_presets[]` in `atmosphere_preset.c`) | **fixed**: it must equal `AtmospherePresetID`, the table and the game's option list (a static assert in the game's settings: the demo's `src/scenes/game_settings.c`). A game's own presets need no entry: `atmosphere_apply(&preset)` takes any (F18, Wave 5) |
| `ATMOSPHERE_GRADE_KEEP` | `(-2)` | `src/render/atmosphere.h:73` | `AtmospherePreset.grade`: `atmosphere_apply()` leaves the colour grade alone (any negative value does) | **fixed** |
| `GRADE_COUNT` | 5 (enum) | `src/render/postfx_grade.h:21` | the grade presets (`GradeId`: Off, Warm, Cool, Dusk, Night) | **fixed** as a list, but any colour works at run time: `grade_set_color()` ([SKY.md](SKY.md#colour-grade)) |
| `SKY_PANO_WIDTH` | `1280` | `src/render/sky_band.h:17` | the panorama's width: 360 degrees at the 60° field of view on 240 lines (focal length 207.8 px) | **format** (the [panorama contract](SKY.md#panorama-contract)) |
| `SKY_PANO_HEIGHT` | `64` | `src/render/sky_band.h:18` | the panorama's height | **format** |
| `SKY_PANO_BELOW` | `8` | `src/render/sky_band.h:19` | rows under the horizon (the horizon is row 56) | **format** |
| `SKY_PANO_HAZE_INDEX` | `1` | `src/render/sky_band.h:20` | the palette entry replaced by the horizon colour | **format** |
| `SKY_MAX_SPANS` | `24` | `src/render/sky_band.h:22` | panorama pieces planned per frame (11 at most is planned) | **safe** |
| `SKY_STRIP_H` | `4` | `src/render/sky_band.h:121` | the gradient's strip height (pixels) | **safe** |
| `SKY_HAZE_CLEAR_FAR_DEFAULT` | `1400.0f` | `src/render/sky_band.h:143` | fog far distance at which the band shows its own colours, at boot (renamed from `SKY_HAZE_CLEAR_FAR` in Wave 5) | **safe**; the demo's world scale. At run time: `sky_haze_set_range(clear, hidden)` ([LIGHTING.md](LIGHTING.md#the-panoramas-haze-range)) |
| `SKY_HAZE_HIDDEN_FAR_DEFAULT` | `350.0f` | `src/render/sky_band.h:144` | fog far distance at which the band is hidden, at boot (renamed from `SKY_HAZE_HIDDEN_FAR`) | **safe**; as above |
| `SKY_TMEM_BYTES` | `4096` | `src/render/sky_band.h:23` | TMEM, for the band's pieces | **fixed**: hardware |
| `SKY_TMEM_LINE` | `8` | `src/render/sky_band.h:24` | bytes per TMEM line | **fixed**: hardware |
| `SKY_LOAD_MAX_WIDTH` | `1024` | `src/render/sky_band.h:30` | the widest texture image the RDP loads from | **fixed**: hardware |
| `SKY_TILE_MAX_TEXELS` | `1024` | `src/render/sky_band.h:33` | tile coordinates stop at 1023 | **fixed**: hardware |
| `SKY_TILE_MAX_LINES` | `511` | `src/render/sky_band.h:34` | `SET_TILE`'s 9-bit line pitch | **fixed**: hardware |

### Collision and physics (`src/collision/`, `src/physics/`)

| Limit | Value | Where | What it sizes (memory per unit) | Change |
|---|---|---|---|---|
| `COLLISION_MAX_COLLIDERS` | `64` | `src/collision/collision.h:10` | colliders per scene: 64 B each in every `Scene`; past it `collision_add_*()` returns -1 and debug builds log the limit once | **safe** |
| `COLLISION_MAX_RESULTS` | `32` | `src/collision/collision.h:11` | overlapping pairs kept per frame: 44 B each in every `Scene`; `collision_test_all()` stops when full (debug builds log it the first time) | **safe** |
| `PHYSICS_MAX_BODIES` | `32` | `src/physics/physics.h:8` | bodies per scene: 88 B each in every `Scene`; past it `physics_body_add()` returns -1 and debug builds log the limit once | **safe** |
| `PHYSICS_DT` | `(1.0f / 60.0f)` | `src/physics/physics.h:9` | the fixed physics step (s) | **safe**; the host tests' rest times and bounce counts are measured at this step (`tests/host/test_physics.c`) |
| `PHYSICS_MAX_STEPS` | `4` | `src/physics/physics.h:10` | steps per frame at most (below 15 FPS the simulation slows down) | **safe** |
| `PHYSICS_GRAVITY_DEFAULT` | `-981.0f` | `src/physics/physics.h:11` | a new world's gravity (units/s²) | **safe**; per scene at run time: `scene->physics.gravity` |

Collision layers are the bits of a 16-bit mask (`COLLISION_LAYER_DEFAULT`, `_ENV`, `_ALL` in `collision.h:12-14`): 16 layers, fixed by the type.

Height fields and the walker (Phase 4 H1, [TERRAIN.md](TERRAIN.md)): the limits are `#ifndef` (change them with `-D` in a game's `CFLAGS` and a clean build: `tools/heightfield_build.py` reads the same header and the Makefile hands it every `-DHEIGHTFIELD_*` of `CFLAGS` as `--define`, so the build's files follow), a field's spacing, height step, origin and edge rule are the file's or the `HeightFieldDef`'s, and the walker's limits are a `WalkerDef` per walker.

| Limit | Value | Where | What it sizes (memory per unit) | Change |
|---|---|---|---|---|
| `HEIGHTFIELD_MAX_SIDE` | `1024` | `src/collision/heightfield.h` | samples along a side (2 at least); the file stores 16 bits | **safe** up to 65,535 |
| `HEIGHTFIELD_MAX_SAMPLES` | `65536` | `src/collision/heightfield.h` | samples per field: 2 B each of heap while loaded; the loader refuses a bigger file before allocating | **safe** |
| `HEIGHTFIELD_MAX_POSTS` | `1024` | `src/collision/heightfield.h` | posts a field carries: 20 B each of heap; each costs the walker and every ray a test | **safe** |
| `HEIGHTFIELD_MAX_BOXES` | `256` | `src/collision/heightfield.h` | boxes a field carries: 24 B each | **safe** |
| `HEIGHTFIELD_FAR` | `1e9f` | `src/collision/heightfield.h` | how far below the surface a field's collider box reaches (and a clamped field's sideways) | leave it |
| `WALKER_MIN_STEP` | `0.001f` | `src/collision/walker.h` | a step shorter than this is no move | leave it |
| `WALKER_MAX_SUBSTEPS` | `8` | `src/collision/walker.h` | the most sub-steps one `walker_move()` is cut into (`WalkerDef.max_step`): a bound on a call's cost; past it the sub-steps grow longer than `max_step` and a thin obstacle can be passed | **safe**: each costs what a step does |
| `HEIGHTFIELD_DEBUG_MAX_CELLS` | `6` | `src/debug/heightfield_debug.h` | the debug drawing's window, cells each way: about 96 KB of every frame queue at 6 | **safe**; larger grows the queues (TERRAIN.md "Seeing the field") |

### Input (`src/input/`)

| Limit | Value | Where | What it sizes (memory per unit) | Change |
|---|---|---|---|---|
| `ACTION_PLAYERS` | `4` | `src/input/action.h:37` | players (~700 B of action state each) | **safe** |
| `ACTION_MAX` | `48` | `src/input/action.h:38` | action ids per player, the engine's 0–15 and the game's from 16: 12 B per id per player | **safe** up to 64 (the action state keeps one bit per action in 64-bit masks, `src/input/action.c:40`) |
| `ACTION_GAME_FIRST` | `16` | `src/input/action.h:54` | the first id a game may use | **fixed**: the engine's ids sit below it |
| `ACTION_MAX_CONTEXTS` | `6` | `src/input/action.h:39` | contexts on one player's stack (4 B each per player) | **safe** |
| `ACTION_MAX_BINDINGS` | `32` | `src/input/action.h:40` | bindings in one context: 6 B each in every `ActionContext` (200 B) | **safe** |
| `STICK_DIR_ON` | `0.50f` | `src/input/action.h:67` | the stick as a direction: on past this deflection | **safe** |
| `STICK_DIR_OFF` | `0.35f` | `src/input/action.h:68` | ... and off below this one | **safe** |
| `CSTICK_RANGE` | `76.0f` | `src/input/action.c:12` | the N64's C buttons read as a C-stick | **safe** |
| `TRIGGER_RANGE` | `200.0f` | `src/input/action.c:13` | full trigger travel (GameCube; L and R on the N64) | **safe** |
| `ACTION_REPEAT_DELAY_DEFAULT` | `0.30f` | `src/input/action.h:171` | `action_repeat()`: the first repeat after the press (s), set by `action_init()` | **safe**; at run time `action_set_repeat()` |
| `ACTION_REPEAT_INTERVAL_DEFAULT` | `0.10f` | `src/input/action.h:172` | ... then one repeat every interval (s) | **safe**; at run time `action_set_repeat()` |
| `STICK_DEADZONE_DEFAULT` | `0.10f` | `src/input/action.h:180` | the dead zone every player starts with (fraction of full deflection) | **safe**; per player at run time `action_set_stick()` |
| `PAD_PORTS` | `4` | `src/input/pad.h:13` | controller ports | **fixed**: hardware |
| `INPUT_FRESH_TIMEOUT_US` | `3000` | `src/input/input.h:36` | the longest wait for the latest vblank's controller read | **safe** |
| `INPUT_AUTO_CPU_SHARE` | `0.70f` | `src/input/input.h:37` | `INPUT_SYNC_AUTO` waits for that read only below this share of the frame budget | **safe**; measured choice (Bench = Latency, [INPUT.md](INPUT.md#latency)) |

### Audio (`src/audio/`)

| Limit | Value | Where | What it sizes (memory per unit) | Change |
|---|---|---|---|---|
The five limits in `audio.h` are guarded by `#ifndef`: a game sets one for the whole build with a line such as `CFLAGS += -DSND_MAX_SOUNDS=128` in its `game.mk`, then rebuilds from clean ([How to change a limit](#how-to-change-a-limit), [AUDIO.md](AUDIO.md#limits-and-their-defines)).

| Limit | Value | Where | What it sizes (memory per unit) | Change |
|---|---|---|---|---|
| `SND_MAX_SOUNDS` | `64` | `src/audio/audio.h:20` | rows of the game's sound bank the module takes: 3 B of static RAM per row (a flag and an effect's slot), 192 B at 64. The open effects are one heap block sized to the bank (64 B per effect: 512 B for the demo's eight), and each also holds an open file and libdragon's decoder state on the heap | **safe**; a larger bank asserts when it loads in debug builds and is cut there in release builds; the demo's bank (12 rows) checks it at compile time (`src/scenes/game_sounds.c:14`) |
| `SND_VOICES` | `8` | `src/audio/audio.h:25` | sound-effect voices: one mixer channel each (a sample ring on the heap once it has played), each playing voice mixed on the RSP | **safe**; `2 × SND_MUSIC_SLOTS + SND_VOICES` must stay within libdragon's 32 mixer channels (static assert in `audio.c`) |
| `SND_MUSIC_SLOTS` | `2` | `src/audio/audio.h:29` | music tracks playing at once (the current one and the one fading out): two mixer channels each | **safe**; 1 = a new track cuts the old one (no crossfade; it still fades in) |
| `SND_OUTPUT_HZ` | `22050` | `src/audio/audio.h:34` | the output rate (Hz); the placeholder sounds are recorded at it | **safe**; a higher rate costs RSP time per mixed buffer: rerun Bench = Audio ([AUDIO.md](AUDIO.md#setup-and-channels)) |
| `SND_OUTPUT_LATENCY` | `4` | `src/audio/audio.h:37` | output latency in units of 40 ms (~160 ms: seven 512-sample stereo buffers, ~14 KB) | **safe**; less slack hides less of the RSP's delay before the asynchronous mix (D38) |
| `MIN_RAMP_S` | `0.05f` | `src/audio/audio.c:34` | the shortest volume ramp (s): no clicks | **safe** (no `#ifndef`: edit the line) |

The sound list is the game's: a table of `SoundDef` rows registered with `snd_set_bank()` ([AUDIO.md](AUDIO.md#the-sound-bank)). The demo's ids are an enum in `src/scenes/game_sounds.h`, its rows and its priorities (`PRIO_UI` 20, `PRIO_WORLD` 10) in `src/scenes/game_sounds.c`.

### UI, text, dialog (`src/ui/`, `src/dialog/`)

| Limit | Value | Where | What it sizes (memory per unit) | Change |
|---|---|---|---|---|
| `MENU_MAX_TABS` | `6` | `src/ui/menu.h:12` | tabs per menu: ~1,410 B each in the `Menu` struct (8,488 B), and 48 B each in the settings module (`SETTINGS_MAX`, `src/ui/settings.h`); the Start menu uses all six | **safe**: raising costs RAM only; lowering below what the game's menu needs fails at compile time in the demo (static asserts in `src/scenes/game_settings.c:265-271`, `src/debug/debug_menu_items.c:41-42`) and at boot for any game's table (`settings_init()` asserts) |
| `MENU_MAX_ITEMS` | `12` | `src/ui/menu.h:13` | items per tab: 116 B per item per tab (696 B per item for six tabs), 24 B per item in the settings module (state for six tabs) and 36 B for its Controls rows. It also sizes the Debug tab: the engine's nine items, the Scene item and the game's items share it (the demo uses all 12) | **safe**: lowering below a tab's items fails at compile time (the same static asserts) or at boot (`settings_init()` asserts; a full Debug tab returns -1 to `debug_menu_add_game_item()` and logs `MENU_MAX_ITEMS`) |
| `MENU_MAX_OPTIONS` | `24` | `src/ui/menu.h:14` | choices per item: 4 B per choice per item (288 B per choice in the `Menu`) | **safe**: lowering below an item's choices fails at compile time in the demo (`CHOICE_TABLE` and the button list in `src/scenes/game_settings.c:21`, `:196`; the Bench list in `src/scenes/game_menu.c:23`) and at boot for any table (`settings_init()`, `debug_menu_set_scenes()` assert) |
| `SETTINGS_MAX` | `72` | `src/ui/settings.h:30` | options and Controls rows one settings table can hold: `MENU_MAX_TABS` × `MENU_MAX_ITEMS`, what a menu holds (4 B of state each) | **derived**: follows the two menu limits; `settings_init()` asserts a table against it (the demo uses 46) |
| `MENU_VISIBLE_ITEMS` | `7` | `src/ui/menu.h:15` | rows on screen; sizes the menu's text cache (~98 KB while it is open) | **fixed** with the 320×240 layout: the rows must fit the style's panel (`src/ui/ui_style.c:5-8`) |
| `UI_SLOT_TEXT` | `40` | `src/ui/ui_layer.h:20` | bytes of one text slot with its terminator: 24 B per character for a layer's 24 slots | **coupled**: two static asserts require exactly 40 (`src/scenes/showcase_scene.c:52` `SHOW_HUD_CHARS`, `src/scenes/viewer_scene.c:383` `ASSET_HUD_CHARS`: a change fails at compile time until they follow). `tools/dialog_build.py` reads it (since Wave 5) and allows choice texts and speaker names of `UI_SLOT_TEXT` − 4 bytes (36): the text box prints "> " and a choice text into one slot (`src/ui/textbox.c:386`), plus the terminator and one spare byte |
| `UI_LAYER_MAX_SLOTS` | `24` | `src/ui/ui_layer.h:21` | slots per `UiLayer`: 62 B each in every layer (HUD panels, the menu view, the text box's two, the overlay) | **safe to raise; not below 20**: the debug overlay adds `OV_ROWS` (20) slots to one layer and the menu view 19 (title, tab, two scroll marks, footer, and a label and a value per visible row: 5 + 2 × `MENU_VISIBLE_ITEMS`); `ui_layer_add()` returns -1 when the layer is full (`src/ui/ui_layer.c:39`) and the row is silently not drawn |
| `FONT_GAME_FIRST` | `5` | `src/ui/text.h:23` | the first font id a game loads into (`FONT_GAME(n)`, `text_load_font()`); ids 1–4 are the engine's | **fixed** |
| `FONT_GAME_COUNT` | `4` | `src/ui/text.h:24-26` | font ids for the game's own fonts: a 4-byte pointer and a 5-byte colour cache entry each | **safe**, `#ifndef`-guarded: define it for the whole build; ids stop at 255 (static assert) |
| `TEXT_MAX_FONTS` | `FONT_GAME_FIRST + FONT_GAME_COUNT` (9) | `src/ui/text.c:30` | font ids `text_draw()` keeps a colour for: every engine and game id | **fixed**: follows the two above |
| `TEXT_AA_FIX` | `0` | `src/ui/text.c:17` | rdpq's text anti-alias fix (a rectangle behind every print) | **safe** |
| `UI_STYLE_COUNT` | `3` | `src/ui/ui_style.h:85` | the built-in styles (Debug, Classic, Minimal) | **fixed** as a list (the game's UI Style option asserts it); a game can pass its own `UiStyle` to `menu_view_set_style()` |
| `GRADIENT_BANDS` | `8` | `src/ui/ui_draw.c:21` | bands of a UI gradient rectangle | **safe** |
| `TB_MAX_LINES` | `6` | `src/ui/textbox.h:21` | lines of one text box page (a `TextBox` is 4,980 B) | **safe** |
| `TB_MAX_PAUSES` | `16` | `src/ui/textbox.h:22` | `[p=ms]` pauses in one line | **safe** |
| `TB_MAX_BREAKS` | `8` | `src/ui/textbox.h:23` | forced page breaks in one line | **safe** |
| `TB_LINE_GLYPHS` | `96` | `src/ui/textbox.h:24` | glyph positions kept per line for the reveal | **safe** |
| `NAME_PLATE_H` | `14` | `src/ui/textbox.c:9` | the speaker's name plate (pixels) | **fixed** with the 320×240 layout |
| `CHOICE_ROW_H` | `12` | `src/ui/textbox.c:10` | a choice row (pixels) | **fixed** with the layout |
| `CHOICE_BOX_W` | `136` | `src/ui/textbox.c:11` | the choice box's width (pixels) | **fixed** with the layout |
| `DIALOG_TEXT_MAX` | `512` | `src/dialog/dialog.h:12` | bytes of one line after variables are filled in (in every `DialogRunner`, 800 B, and `TextBox`) | **safe** + **format**: `tools/dialog_build.py` reads it and caps a line's compiled text 32 bytes below it (`TEXT_MARGIN`: 480 today), leaving room for variable substitution |
| `DIALOG_CHOICE_MAX` | `4` | `src/dialog/dialog.h:13` | choices per line; also the text box's choice rows (`src/ui/textbox.c:11`, `UI_H`) | **format** + **fixed** with the 320×240 layout: `dialog_build.py` reads it, and the choice layer is laid out for four rows above the box |
| `DIALOG_CHOICE_TEXT` | `48` | `src/dialog/dialog.h:14` | bytes of a choice text in the runner | **safe**: what limits a choice in practice is the 40-byte UI slot it is shown in (`UI_SLOT_TEXT`); `dialog_build.py` takes the smaller of the two |
| `DIALOG_PAUSE_UNIT_MS` | `20` | `src/dialog/dialog.h:23` | the unit of a compiled `[p=ms]` pause | **format**: `dialog_build.py` reads it (the `.dlg` banks rebuild when the tool changes; after changing the header, `make clean` or touch the tool) |

### Animated sprites (`src/render/anim_sprite.h`)

`tools/anim_build.py` reads these from the header, so the tool and the loader cannot drift; the loader's static asserts and the tool's `FORMAT_LIMITS` refuse values ANM1 version 1 cannot hold ([SPRITE_ANIM.md](SPRITE_ANIM.md#limits)). A sheet is one allocation of its file's size; the limits bound the largest file (~74 KB).

| Limit | Value | Where | What it sizes (memory per unit) | Change |
|---|---|---|---|---|
| `ANIM_MAX_FRAMES` | `64` | `src/render/anim_sprite.h:39` | frames per sheet | **format**: at most 255 |
| `ANIM_MAX_CLIPS` | `16` | `src/render/anim_sprite.h:40` | clips per sheet | **format**: at most 255 |
| `ANIM_MAX_CLIP_FRAMES` | `64` | `src/render/anim_sprite.h:41` | entries per clip | **format**: at most 255 |
| `ANIM_MAX_EVENTS` | `8` | `src/render/anim_sprite.h:42` | events per clip | **format**: at most 255 |
| `ANIM_MAX_EVENT_IDS` | `16` | `src/render/anim_sprite.h:43` | event names per sheet | **format**: at most 16 (16-bit event masks) |
| `ANIM_NAME_MAX` | `32` | `src/render/anim_sprite.h:44` | bytes of a name with its NUL | **format**: 2–256 |
| `ANIM_MAX_SHEET_SIDE` | `1024` | `src/render/anim_sprite.h:45` | a sheet's width and height in texels | **fixed**: RDP tile coordinates |
| `ANIM_TICKS_PER_SECOND` | `65536` | `src/render/anim_sprite.h:48` | the unit of frame durations | **fixed**: the player's fixed-point time |
| `ANIM_MAX_DURATION_S` | `60` | `src/render/anim_sprite.h:49` | the longest a frame may be shown (s) | **format**: at most 65,535 |
| `ANIM_MAX_SPEED` | `1048576` | `src/render/anim_sprite.h:51` | speeds are clamped to ± this | **fixed**: asserted against a bit pattern (`anim_sprite.c:415`) |

Drawing them (Phase 3 S7b, [SPRITE_ANIM.md](SPRITE_ANIM.md#drawing-a-sheet-phase-3-s7b)): nothing to set at build time; what a game chooses is per call or per definition.

| What | Value | Where | What it decides | Change |
|---|---|---|---|---|
| the slots of a sheet's image | the caller's range | `anim_texture_load(t, path, lo, hi)` | one texture slot per loaded sheet (of `TEX_MAX_SLOTS`); the demo's ranges are `GAME_SHEET_SLOT_LO`/`_HI` (8–15) and `GAME_SHOWCASE_SHEET_SLOT_LO`/`_HI` (0–7), `src/scenes/game_textures.h` | **safe**: per call |
| a sheet whole in TMEM | 2 KB of CI4/CI8 texels, 4 KB of the other formats | the RDP (`tmem_fits()`) | bound whole (one upload for every frame), or a frame at a time; particles need the first | **fixed**: hardware. `tools/sheet_halve.py` makes a sheet of 16×16 frames from one of 32×32 |
| frames of a larger sheet resident at once | four 32×32 CI4 frames | `src/render/tmem.c` (`TMEM_BLOCK`, `TMEM_MAX_ENTRIES`) | uploads when draws cycle through more frames than that | **fixed**: TMEM's lower half; draw grouped by frame instead |
| `ParticleEmitterDef.sheet`, `.clip`, `.anim_time` | NULL, 0, `PARTICLE_ANIM_AGE` | `src/render/particle.h` | flat squares; or each particle's frame by its age or over its life | **safe**: per definition |
| `BillboardData.anim`, `.sheet` | NULL, NULL | `src/render/billboard.h` | the static billboard; or the player's frame | **safe**: per billboard |
| `PARTICLE_ANIM_TICKS_MAX` | `2147483520.0f` (about 9 hours) | `src/render/particle.c` | the longest particle age a frame is chosen for (the float is clamped before its conversion, which would trap past it) | **fixed** |
| `PARTICLE_SHEET_MAX_ORIGIN` | `255` | `src/render/particle_internal.h` | the largest texel origin a frame of a particle sheet may have, across and down (a particle keeps its frame's origin in two bytes that were padding): a sheet whose last column or row starts further is refused by `particle_emitter_create()` | **fixed**: the pool's particles are 44 B by assert |

### Debug tools (`src/debug/`, debug builds)

| Limit | Value | Where | What it sizes (memory per unit) | Change |
|---|---|---|---|---|
| `FRAMETIME_WINDOW` | `256` | `src/debug/frametime.h:34` | frames in the frame-time statistics | **safe at 240 or more**: the benchmark (`BENCH_MEASURE_FRAMES`, `src/scenes/bench_kind.h:57`) and the Showcase tour (`SHOW_MEASURE_FRAMES`, `src/scenes/showcase_view.h:143`) measure 240 frames inside it; a smaller window silently shortens their measurements |
| `FRAMETIME_BUCKETS` | `24` | `src/debug/frametime.h:35` | histogram buckets | **safe** |
| `FRAMETIME_BUCKET_US` | `1500` | `src/debug/frametime.h:36` | bucket width (µs) | **safe** |
| `FRAMETIME_REFRESH_HZ_DEFAULT` | `60` | `src/debug/frametime.h:78` | the display rate the frame-time statistics assume until `engine_init()` calls `frametime_set_refresh_hz()`: a presented frame is late when it stays longer than the budget's vblanks at this rate | **safe** |
| `RSP_WINDOW_FRAMES` | `30` | `src/debug/profiler.h:87` | frames the RSP page averages | **safe** |
| `RSP_MAX_SLOTS` | `24` | `src/debug/profiler.h:88` | RSP overlays tracked | **safe** |
| `DUMP_SETTLE_FRAMES` | `120` | `src/debug/debug_menu.c:11` | frames between Dump and its CSV rows | **safe** |
| `REFRESH_FRAMES` | `15` | `src/debug/overlay.c:32` | overlay page refresh (frames) | **safe** |
| `OV_ROWS` | `20` | `src/debug/overlay.c:49` | overlay text rows (one layer slot each) | **safe** within two bounds: at most `UI_LAYER_MAX_SLOTS` (24; rows past it vanish silently), and the screen's height (the page starts at y 34, about 10 px per row) |
| `SOAK_RESETS` | `10` | `src/debug/testbed.c:7` | resets in a Reset Soak | **safe** |
| `CAPTURE_FRAMES` | `2` | `src/debug/rdp_debug.c:13` | frames an RDP capture records | **safe** |
| `STACK_SIZE_EXPECTED` | `0x10000` | `src/debug/memstats.c:11` | libdragon's stack size at 39d0d6096. The Memory page's stack scan derives the real size at init from `sys_get_heap_stats()` (the heap's span ends at the stack's floor) and logs when it differs from this | **fixed**: a record of libdragon's private `STACK_SIZE`, no longer assumed |
| `STACK_SIZE_MAX` | `0x40000` | `src/debug/memstats.c:12` | a derived stack larger than this means the derivation broke: debug builds assert, release builds use `STACK_SIZE_EXPECTED` (so the stack paint never reaches the heap) | **safe** |
| `ENGINE_RSP_SPAN` | `ENGINE_DEBUG` (1 in debug builds, 0 in release) | `src/engine/rsp_span.h` (`#ifndef`) | the RSP span, the RSP's clock ([PROFILING.md](PROFILING.md#the-rsp-span-the-rsps-clock)): 528 B of `.bss`, 2.1 KB of code, one syncpoint and one SP interrupt a frame. 0: every call an empty inline, nothing linked | **safe** both ways: `-DENGINE_RSP_SPAN=1` in a game's `game.mk` CFLAGS keeps it in its release build (read with `engine_rsp_span()`; release builds have no logs) |
| `ENGINE_RSP_SAMPLER` | `0` (`1` in a `BENCH=1 BENCH_KIND=T3D` build) | `src/engine/rsp_span.h` (`#ifndef`) | the span's status sampler: a timer interrupt reading `SP_STATUS` and `DP_STATUS` while it runs (`rsp_span_sampler_start()`); links libdragon's timer code where a game's build would not | **safe**, for measurement builds: each sample costs the CPU an interrupt and some of the pinned loops' cache lines (at 4 kHz in ares +0.33 ms a frame for Tiny3D, +4.9 ms for the CPU path) |
| `RSP_SPAN_SAMPLER_HZ` | `4000` | `src/engine/rsp_span.h` (`#ifndef`) | the sampler's rate | **safe** |
| `RSP_SPAN_LOG` | `32` | `src/engine/rsp_span_track.h` | syncpoints the span remembers with their time (8 B each): a frame whose marks are overwritten before it is collected (more than 30 `engine_call_after_rdp()` in a frame) is counted lost, not mistimed | **safe**: a power of two (a static assert) |
| `RSP_SPAN_MARKS` | `8` | `src/engine/rsp_span_track.h` | frames between their submission and their collection (16 B each); the frame queue keeps at most 4 in flight | **safe** at 4 or more: a power of two |
| `RSP_SPAN_WINDOW` | `256` | `src/engine/rsp_span_track.h` | spans an `RspSpanWindow` keeps for its maximum and 99th percentile (2 B each, in the caller's struct) | **safe**: a power of two; at least `BENCH_MEASURE_FRAMES` (240) for the benchmark's rows |

### The Tiny3D module (`src/model/model.h`, builds with Tiny3D on)

Compiled only when a build switches Tiny3D on (`T3D`, `GAME_T3D_DEFAULT`, `GAME_T3D` below: the demo's default build does; [RENDER_PATHS.md](RENDER_PATHS.md#limits-and-options)), always with `-Os` (the Makefile's rule for `<build>/model/*.o`: cold code, built for size; [TINY3D_INTEGRATION.md](TINY3D_INTEGRATION.md#why-linked-last-and-why--os)). Each limit is an `#ifndef` define: `-D` in `CFLAGS` (a game's `game.mk`) and a clean build. The model API and its limits: [MODELS.md](MODELS.md) (Phase 4 T4); a large scene's budget: [LARGE_SCENES.md](LARGE_SCENES.md).

| Limit | Value | Where | What it sizes (memory per unit) | Change |
|---|---|---|---|---|
| `MODEL_FRAME_MATRICES` | `128` | `src/model/model.h` (`#ifndef`) | matrix slots `model_frame_matrix()` hands out per frame: 64 B each, `MODEL_RING_DEPTH` frames of them in the heap of a scene that draws with Tiny3D (24,576 B by default). One past it returns NULL (debug builds log it once); `model_draw_objects()` takes a slot per model scene object together and draws none when fewer are left ([MODELS.md](MODELS.md#10-scene-objects)) | **safe**: 1..4096 (a static assert); the ring is allocated by `model_start()` and freed by `model_release()` |
| `MODEL_RING_DEPTH` | `ENGINE_FB_COUNT` (3) | `src/model/model.h` (`#ifndef`) | frames of matrix slots, and of camera matrices, that exist at once: a frame's slots come back this many frames later | **safe** upwards (one more per frame a game writes its matrices ahead); at least `ENGINE_FB_COUNT` − 1 (a static assert). Lower than the frames in flight, the RSP reads another frame's matrices ([RENDER_PATHS.md](RENDER_PATHS.md#per-frame-matrices-the-ring)) |
| `MODEL_PASSES_PER_FRAME` | `4` | `src/model/model.h` (`#ifndef`) | `model_pass_begin()` calls per frame: the camera's two matrices (128 B) per pass and frame of the ring, 1,536 B by default. One more returns false (logged once) | **safe** |
| `MODEL_MATRIX_STACK` | `8` | `src/model/model.h` (`#ifndef`) | levels of Tiny3D's matrix stack (`t3d_matrix_push()`): 64 B each, allocated when Tiny3D starts and kept for the run | **safe**: at least 2 |
| `MODEL_MAX_MATERIALS` | `64` | `src/model/model.h` (`#ifndef`) | materials one model may have: a material's index is a byte in the module's part table (20 B per material, 12 per part, in the heap of a loaded model). A model with more is refused at load (logged) | **safe**: 1..254 (`model.h`'s static assert allows 255, but `model_file.c`'s, which keeps 255 for "no material", then fails the build) |
| `MODEL_POINT_SIZE_PER_RADIUS` | `0.65f` | `src/model/model_calc.h` (`#ifndef`) | the light bridge's falloff: a scene point light of radius r reaches Tiny3D with the size 0.65 r, the fit of Tiny3D's inverse-square falloff to the CPU path's ([MODELS.md](MODELS.md#7-the-light-bridge)) | **safe**: higher widens Tiny3D's point lights (and their tail beyond r), lower tightens them; the host test checks that the default is the fit |
| `MODEL_T3DM_VERSION` | `0x04` | `src/model/model_t3d.h` | the `.t3dm` version `model_load()` accepts: Tiny3D's `T3DM_VERSION` at the pin (private to its `t3dmodel.c`) | **fixed**: Tiny3D's; checked after moving the pin ([TINY3D_INTEGRATION.md](TINY3D_INTEGRATION.md#after-moving-the-tiny3d-pin)) |
| `MODEL_SCROLL_PERIOD_MAX` | `32768` (1,024 texels in 1/32 texel) | `src/model/model_calc.h` | the longest texture repeat `model_set_scroll()` can scroll | **fixed**: Tiny3D's UV offset is 16 bits of 1/32 texel |
| `MODEL_LOD_DEFAULT_RATIO` | `8.0f` | `src/model/model_select.h` (`#ifndef`) | a scenery object that no rule names, and a LOD chain's level 1, switch at this many radii (each further level at twice the distance): the CPU path's `MESH_LOD_DEFAULT_RATIO` ([MODELS.md](MODELS.md#12-scenery-one-large-model-drawn-by-part)) | **safe**: the default `ModelSceneryDef.lod_ratio` and chain ratio; a game sets either per scenery or chain without a rebuild |
| `MODEL_LOD_DEFAULT_HYSTERESIS` | `0.1f` | `src/model/model_select.h` (`#ifndef`) | the fraction a level switch moves by either way, in `MODEL_SCENERY_DEF()` and `MODEL_INSTANCES_DEF()` | **safe**: 0 to 0.5 (clamped); per scenery or table in its def |
| `MODEL_LOD_MAX_LEVELS` | `4` | `src/model/model_select.h` | levels of one object: the names `_lod1` to `_lod3`, a chain of four models | **fixed**: the order's groups keep a level in two bits |
| `MODEL_INSTANCE_KINDS_MAX` | `32` | `src/model/model_select.h` | models and chains one instance table may hold (kinds × 4 levels fit a byte; the counting sort's groups) | **fixed** |
| `MODEL_INSTANCES_DEFAULT_CAPACITY`, `MODEL_INSTANCES_DEFAULT_KINDS` | `64`, `4` | `src/model/model_instances.h` (`#ifndef`) | a table made from `MODEL_INSTANCES_DEF()` without `.capacity` / `.kinds`: about 116 bytes of heap per instance and 96 per kind, and 64 bytes of uncached heap per instance of the capacity once one is static | **safe**: set per table in its def (capacity 1 to 65,535, kinds 1 to 32) |
| `MODEL_SHADOW_BOX_MIN` | `1.0f` | `src/model/model_shadow.h` (`#ifndef`) | the thinnest side of a box proxy `model_shadow_box()` builds (a flat part's box is made this thick) ([MODELS.md](MODELS.md#15-shadows-of-models)) | **safe**: above 0 |
| Tiny3D's lights | 7 beside the ambient (the sun and up to `MAX_POINT_LIGHTS` point lights are bridged) | `src/model/model.c` (`T3D_LIGHTS_MAX`) | `t3d_light_set_count()`'s limit | **fixed**: Tiny3D's |
| An outline's size | 1..64 (`OUTLINE_SIZE_MAX`) | `src/model/model_file.c` | `model_draw_outline()`'s `size`, Tiny3D's units: above it the rim detaches from the part ([MATERIALS.md](MATERIALS.md#outline)) | **fixed** |
| A probe-lit object's light | the sample's ambient and one key; the pass's point lights still reach it | `src/model/model_light.c` (`model_light_set()`) | the key takes the sun's slot, or the one after the point lights in a pass without a sun (a static assert: `MAX_POINT_LIGHTS` < 7) | **fixed**: Tiny3D's slots ([LIGHTING.md](LIGHTING.md#tiny3d-a-light-per-object)) |

### Tiny3D models (`tools/model_check.py`, a game's `<assets>/models/budget.json`)

The model pipeline's limits ([ASSET_PIPELINE.md](ASSET_PIPELINE.md)). The budget file is optional; a key left out or `null` has the default, an unknown key stops the build. Section `model` limits every model, `models` one model by name, `total` all of a game's models together.

| Limit | Value | Where | What it counts | Change |
|---|---|---|---|---|
| `triangles`, `vertices`, `objects`, `parts` | none | `budget.json` | triangles; vertices after the importer; Tiny3D objects; 70-vertex loads | **safe** |
| `materials`, `textures` | none | `budget.json` | materials; distinct texture files | **safe** |
| `tmem_bytes` | `4096` | `budget.json` (`model_check.py`: `TMEM_BYTES`) | TMEM the largest material takes: its texels as libdragon counts them, plus the upper half a CI texture's palettes or an RGBA32 texture's second half take | **safe** downwards; libdragon asserts above 4,096 (above 2,048 of texels once CI or RGBA32 is in the material, which the checker refuses whatever the budget) |
| `file_bytes` | `16777215` | `budget.json` | the `.t3dm`'s size (the format's 24-bit offsets) | **safe** downwards |
| `cycle2_materials`, `cutout_materials`, `translucent_materials`, `decal_materials`, `fog_materials` | none | `budget.json` | materials of each class (fill cost) | **safe** |
| `degenerate_triangles` | `0` | `budget.json` | triangles with no area after the 16-bit rounding | **safe** |
| `T3D_VERTEX_LOAD` | `70` | `tools/model_check.py` | Tiny3D's vertex cache (`T3D_VERTEX_CACHE_SIZE`) the importer cuts to | **fixed**: Tiny3D's |

## Defaults for the structs you fill in

A struct a game fills in should do something visible when it is left at its defaults. Where a zero-initialised one silently does nothing, the engine gives a default to start from (Wave 5, F21): `X_DEFAULT` is the default value, `X(...)` the default with the fields you name after it (a later field wins), `X_DEFAULT_FIELDS` the same as a plain braced initialiser for static tables. `X(...)` used to initialise a `static const` relies on GCC's constant compound literal extension (the engine builds with `-std=gnu17`); the `_FIELDS` form is plain C. Naming a field the defaults set (`SCENE_OBJECT(.scale = ...)`, `POINT_LIGHT(.color = ...)`) is the point of these forms, but GCC warns about it under `-Wextra` (`-Woverride-init`); the engine's build does not use `-Wextra`, and a game that does adds `-Wno-override-init`.

| Struct | Start from | Default | A zeroed one |
|---|---|---|---|
| `CameraConfig` | `CAMERA_DEFAULT` (`camera.h:149`, a const object: copy it, then set fields) | orbital, 300 units from the origin, 60° | a camera with no field of view or planes |
| `SceneObject` | `SCENE_OBJECT_DEFAULT`, `SCENE_OBJECT(...)` (`scene.h:89-92`) | visible, active, scale 1, no collider or body | invisible, inactive, scale 0 |
| `PointLight` | `POINT_LIGHT_DEFAULT`, `POINT_LIGHT(...)` (`lighting.h:30-34`) | white, intensity 1, radius 400, active | off, black, no reach |
| `ParticleEmitterDef` | `PARTICLE_EMITTER_DEF_DEFAULT`, `PARTICLE_EMITTER_DEF(...)` (`particle.h`) | white additive puffs, 10 per burst and 10/s, ~1 s, size 6 → 2; flat (no `sheet`) | spawns nothing; its particles would die at once, invisible |
| `BillboardData` | `BILLBOARD_DATA_DEFAULT`, `BILLBOARD_DATA(...)`, `BILLBOARD_DATA_DEFAULT_FIELDS` (`billboard.h`, Phase 3 S7b) | spherical, 50 × 50, white tint, no texture (`TEX_SLOT_NONE`: drawn once a slot or an animation is named), no animation | slot 0, size 0: invisible |
| `PhysicsBodyDef` | `PHYSICS_BODY_DEF_DEFAULT`, `PHYSICS_BODY_DEF(...)` (`physics.h:33-36`); the presets `PHYSICS_DEF_BALL` / `_HEAVY` / `_FLOATY` | mass 1, restitution 0.3, friction 0.5, damping 0.02, gravity 1, radius 20 | floats (gravity scale 0), radius 0 |
| `HeightFieldDef` | `HEIGHTFIELD_DEF(...)` (`collision/heightfield.h`, Phase 4 H1) | 64 units between samples (a Blender unit), a height step of 1, base 0, no ground outside | refused by `heightfield_init()` (spacing 0): an empty field |
| `WalkerDef` | `WALKER_DEF_DEFAULT`, `WALKER_DEF(...)` (`collision/walker.h`) | radius 20, height 112, step 16 (onto tops), slope 0.8 with a slack of 0.25 on the terrain, drop 32 (off tops), stops at ledges, slides along contours, never onto terrain steeper than the slope, the environment layer, 2 push-out passes, sub-steps of the radius (`max_step` 0) | mask 0: sees no ground, so never moves (and radius 0, no step, no slope, no push-out) |
| `HeightFieldDebugOpts` | `HEIGHTFIELD_DEBUG_OPTS(...)` (`debug/heightfield_debug.h`) | 4 cells around the point (at most `HEIGHTFIELD_DEBUG_MAX_CELLS`), steep above 0.8, normals 24 long, solids drawn | one cell, nothing red, no normals or solids |
| `MeshTexturesConfig` | `MESH_TEXTURES_CONFIG_DEFAULT`, `MESH_TEXTURES_CONFIG(...)`, `MESH_TEXTURES_CONFIG_DEFAULT_FIELDS` (`mesh_textures.h`); `mesh_textures_init(&t, NULL)` takes the defaults | `rom:/<name>.sprite`, slots 8–15, rows `MESH_TEX` | NULL strings take their defaults, but slots 0..0: one slot |
| `AtmospherePreset` | a built-in: `atmosphere_get_preset(id)` | [LIGHTING.md](LIGHTING.md#presets) | fog and sky off, the grade off; its light hint all zero, which `atmosphere_preset_light()` / `scene_apply_atmosphere()` take as "keep the scene's sun and ambient" (not a black scene) |
| `ModelPassOpts` (Tiny3D builds) | `MODEL_PASS_OPTS_DEFAULT`, `MODEL_PASS_OPTS(...)`, `MODEL_PASS_OPTS_DEFAULT_FIELDS` (`src/model/model_calc.h`); `model_pass_begin_ex(cam, light, NULL)` takes the defaults | the scene's fog and point lights bridged, no dithering, no anti-aliasing, back faces culled ([MODELS.md](MODELS.md#5-the-pass-and-its-options)) | no fog and no point lights, the rest the defaults: a valid pass that ignores the scene's fog and point lights |
| `ModelMaterialOpts` (Tiny3D builds) | `MODEL_MATERIAL_OPTS(...)`, `MODEL_MATERIAL_OPTS_DEFAULT_FIELDS` (`src/model/model.h`); `model_set_material(m, i, NULL)` keeps every field and records the block again | every field the file's (`MODEL_BLEND_KEEP`, `MODEL_VFX_KEEP`, `MODEL_COLOR_KEEP`), the colours white ([MATERIALS.md](MATERIALS.md#2-the-api)) | the same: the `_KEEP` values are 0, the colours black (used only with `MODEL_COLOR_SET`) |
| `ModelSceneryDef` (Tiny3D builds) | `MODEL_SCENERY_DEF_DEFAULT`, `MODEL_SCENERY_DEF(...)`, `MODEL_SCENERY_DEF_DEFAULT_FIELDS` (`src/model/model_scenery.h`); `model_scenery_build(&s, &m, NULL)` takes the defaults | placed as authored (scale 1), no rules, level 1 at 8 radii, hysteresis 0.1, the table on the heap ([MODELS.md](MODELS.md#12-scenery-one-large-model-drawn-by-part)) | scale 0: the model drawn shrunk to a point, nothing visible; ratio 0 taken as 8; hysteresis 0 |
| `ModelInstancesDef`, `ModelInstanceDef` (Tiny3D builds) | `MODEL_INSTANCES_DEF(...)` / `MODEL_INSTANCES_DEF_DEFAULT`; `MODEL_INSTANCE(...)` (`src/model/model_instances.h`); `model_instances_init(&t, NULL)` takes the defaults | 64 instances, 4 kinds, hysteresis 0.1; an instance at scale 1, moving, shown ([MODELS.md](MODELS.md#13-instance-tables-many-copies-of-small-models)) | capacity and kinds 0: refused (logged); an instance at scale 0: drawn as nothing |
| `ModelLodRule` (Tiny3D builds) | a designated initialiser, `{.prefix = "pines", .distance = {26.0f * 64.0f}}` (`src/model/model_select.h`) | — | a rule with `distance[0]` 0 or a `NULL` prefix is skipped (the default ratio applies); the prefix `""` matches every name (a catch-all: last in the list, the first match wins) |
| `ModelLodChain`, `ModelScenery`, `ModelInstances` (Tiny3D builds) | `MODEL_LOD_CHAIN_EMPTY`, `MODEL_SCENERY_EMPTY`, `MODEL_INSTANCES_EMPTY`, or static storage | empty: draws nothing | the same: zeroed is empty |
| `ShadowGroundConfig` | `SHADOW_GROUND_CONFIG(...)`, `SHADOW_GROUND_CONFIG_DEFAULT_FIELDS` (`src/render/shadow_ground.h`); a `NULL` config takes the defaults | no finder (the floor plane, as `shadow.h`), the environment layer, reach 16, lift 1, no shrink, the floor where no ground is found, square blobs (`.sides` 4) ([LIGHTING.md](LIGHTING.md#shadows-on-other-ground)) | no finder, mask 0, reach 0, lift 0, and no shadow where no ground is found: on the floor nothing at all (`.sides` 0 is the square) |
| `ModelColliderDef` (Tiny3D builds) | `MODEL_COLLIDER_DEF(...)`, `MODEL_COLLIDER_DEF_DEFAULT_FIELDS` (`src/model/model_collider.h`); `model_colliders_add(..., NULL, ...)` takes the defaults (`model_object_collider(..., NULL)` the same, not static) | the model's box, `AUTO` shape, the environment layer, tested against every layer, static ([MODELS.md](MODELS.md#16-colliders-from-a-models-parts)) | part 0 (not the whole model), layer and mask 0: a collider nothing meets |

No default where zero is already the useful value or there is no struct to fill: `StickConfig` (a zero dead zone is valid, a zero curve is read as 1), `Material` (`MATERIAL_FLAT()` / `MATERIAL_TEX()`, `mesh.h`), colliders (made by `collision_add_*()` from arguments; a `mask` of 0 tests against nothing, `COLLISION_LAYER_ALL` against everything), `LightAnim` (built by its constructors, `light_anim_flicker()` and the rest).

## Build options

Make variables (`make VAR=value`, `libdragon make VAR=value` on the host). Options that change code are recorded in `build/<variant>/options.stamp`: changing one rebuilds that variant.

| Variable | Default | What it does |
|---|---|---|
| `BUILD` | `debug` | `debug`: `engine-debug.z64`, with `ENGINE_DEBUG=1`, `ENGINE_PROFILE=1` (asserts, the RDP validator, the profiler, the debug tab's tools, every log row). `release`: `engine.z64`, with `NDEBUG`, `LIBDRAGON_PROFILE=0`, `ENGINE_DEBUG=0`, `ENGINE_PROFILE=0`: `debugf` and `assertf` compile to nothing. `ENGINE_STATS` (the per-frame counters) stays on in both (`src/debug/engine_debug.h:21-23`). Both are `-O2`. The Debug tab's code, the overlay pages and the testbed are linked in both: a game that never calls `debug_menu_init()` never shows them |
| `GAME` | `demo` | the game the engine is linked with ([GETTING_STARTED.md](GETTING_STARTED.md#4-start-your-own-game)). `demo`: `src/main.c`, `src/scenes/`, `assets/`, built in `build/<variant>/` into `engine-debug.z64` / `engine.z64`, its settings in `src/scenes/game.mk`. A directory (`examples/minimal`): its `.c` files (one subdirectory level too), its `assets/` folder and its optional `game.mk`, built in `build/games/<name>/<variant>/` into `<name>-debug.z64` / `<name>.z64`, its converted assets in `build/games/<name>/filesystem/` (the ROM's `rom:/`); `<name>` is the directory's last part: letters, digits, `_` and `-`, one game directory per name (`build/games/<name>/game.path` remembers whose folder it is). The directory lies inside the repository and outside `src/`, `assets/`, `build/`, `tools/`, `tests/`, `docs/`, `filesystem/`, `libdragon/`; a name or path the build cannot use stops it with an error. `make GAME=<dir> clean` removes that game's folder and ROMs only |
| `GAME_TITLE` | the demo: `SMozN64 Engine`; a game: its directory's name | the ROM header's title: a 20-character field, n64tool cuts a longer title to 20 with a warning. Spaces and apostrophes work; `"`, `` ` `` and `\` stop the build with an error (the title is passed to n64tool in double quotes). A change rewrites the ROM, not the objects (`build/.../<variant>/rom.stamp`) |
| `GAME_ROM` | the demo: `engine`; a game: its directory's name | the ROMs' base name: `<GAME_ROM>-debug.z64`, `<GAME_ROM>.z64` (`-bench`, `-tour`, `-showcase`, `-valley`, then `-t3d`, `-t3dkeep` or `-plain` appended in that order: `engine-debug-bench-plain.z64`). A game's: letters, digits, `_`, `-`, and not `engine` or `engine-...` (the demo's; an error) |
| `GAME_SAVETYPE` | `none` | the cart's save type in the ROM header (libdragon's `n64.mk`: `eeprom4k`, `eeprom16k`, `sram256k`, `sram768k`, `sram1m`, `flashram`) |
| `GAME_SRCS` | a game's `<dir>/*.c <dir>/*/*.c` | the game's C files (the demo's are fixed: `src/main.c`, `src/scenes/*.c`), all inside `<dir>` (any depth when listed here) and none under a subdirectory named like one of `src/` (`render/`, `scene/`, ...: the cache-layout scripts select objects by such paths); either mistake is an error. Their objects go to `build/.../game/` |
| `GAME_ASSETS` | the demo: `assets`; a game: `<dir>/assets` | the folder the game's sprites, sounds, fonts, meshes, dialog and sheets are converted from. The engine's two UI fonts (`assets/fonts/`) go into every game's `rom:/fonts/`; a game's font of the same file name replaces the engine's in its ROM |
| `GAME_DEBUG_ASSETS` | none (the demo: its benchmark's extra track encodings and the RGBA16 texture twins) | files built under `build/<variant>/fs-debug/` by rules in the game's `game.mk` and packed into its debug ROMs only |
| `BENCH` | off | `1`: a debug ROM that boots straight into the benchmark, `engine-debug-bench.z64`, built in `build/debug-bench/` ([BENCHMARKS.md](BENCHMARKS.md)) |
| `BENCH_KIND` | `ALL` | with `BENCH=1`: the kinds to run, separated by spaces or commas, one after another after one reset (`"ALL MESH"`). Names are those of `BENCH_KINDS` in `src/scenes/benchmark_scene.h` (the menu's kinds and the boot-only ones, `BENCH_KINDS_BOOT`: `LAYOUT`, `RSP`, `DISPLAY`, `FORMATS`, `TERRAIN`, which only a boot ROM runs, and `T3D` in a build with Tiny3D: the demo's default, not `T3D=0`): `ALL`, `OBJECTS`, `PARTICLES`, `LIGHTS`, `TEXTURES`, `SHADOWS`, `FILLRATE`, `OVERLOAD`, `LAYOUT`, `AUDIO`, `UI`, `LATENCY`, `MESH`, `RSP`, `ASSETS`, `SKY`, `LOD`, `SHADE`, `DISPLAY`, `ANIM`, `TMEM`, `ALPHA`, `SPRITES`, `MATERIAL`, `FORMATS`, `TERRAIN`, `T3D`. `FORMATS`, `TERRAIN` and `T3D` exist only in a build that runs them (each sets a define of its own, `ENGINE_BENCH_FORMATS`, `_TERRAIN`, `_T3D`, so every other build links none of their code) |
| `BENCH_FORMATS_GROUPS` | `7` | with `BENCH=1 BENCH_KIND=FORMATS` (read by the demo's `src/scenes/game.mk`; recorded in the build options stamp, so a change rebuilds) runs part of Bench = Formats (Phase 4 X1; the kind exists only in a `BENCH_KIND=FORMATS` build, `ENGINE_BENCH_FORMATS` from that `game.mk`): 1 the formats, 2 the other drawers (billboards, particles, the flipbook), 4 the palette operations, 8 the frame-queue-off check of the palettes (step 36, not in the default) ([TEXTURES.md](TEXTURES.md#bench--formats-phase-4-x1)) |
| `BENCH_VALIDATOR` | `0` | with `BENCH=1`: `1` turns the RDP validator on for the run |
| `BENCH_RDPLOG` | `0` | with `BENCH=1`: `1` captures one frame of RDP commands per step (golden captures, [DEBUGGING.md](DEBUGGING.md)) |
| `BENCH_SHOTS` | `0` | with `BENCH=1`: `1` sends one picture of the screen per step to the PC (SummerCart64 only) |
| `BENCH_T3D_GROUPS` | `127` | with `BENCH=1 BENCH_KIND=T3D` (Bench = T3D, Phase 4 T2): the step groups to run, a bit mask: 1 the A/B and the instrument's cost, 2 the Tiny3D ceiling, 4 the RSP's costs, 8 vertex load and passes, 16 and 32 the fill classes, 64 the Z clear by the RDP ([BENCHMARKS.md](BENCHMARKS.md#running-it)); 128 the instance table (Phase 4 T5a: 10 steps of lanterns, `BENCH_T3D_INST` rows), not in the default 127, whose 48 steps fill a run: build it as `BENCH_T3D_GROUPS=128`. That build also sets `ENGINE_BENCH_T3D=1` (the kind exists only where it is set: a benchmark build of other kinds with Tiny3D stays its twin's), `MODEL_FRAME_MATRICES=256`, `MODEL_PASSES_PER_FRAME=16` and `ENGINE_RSP_SAMPLER=1`, and links with `--wrap=__rdpq_clear_z` (group 64's Z clear by the RDP, in `bench_t3d.c`: no engine file changes); `BENCH_KIND=T3D` with `T3D=0` stops with an error |
| `BENCH_T3D_LONG` | `0` | with `BENCH=1 BENCH_KIND=T3D`: a step's param (`1128`): that step alone, with 1,800 measured frames (`BENCH_MEASURE_FRAMES=1800`, 30 s), and a `BENCH_T3D_LONG` row of its presented frames: the confirmation of the ceiling's count |
| `BENCH_T3D_PERCALL` | `0` | with `BENCH=1 BENCH_KIND=T3D`: `1` takes the pillar steps' matrices one `model_frame_matrix()` call per pillar instead of one call for the loop: the test of the model block, which must cost under 1 µs per object more ([HARDWARE.md](HARDWARE.md#cpu-caches-and-code-placement); [BENCHMARKS.md](BENCHMARKS.md) "Phase 4 · T5a and L1"). Recorded in the options stamp |
| `TOUR` | off | `1`: `engine-debug-tour.z64` (`build/debug-tour/`), the Legacy scene's scripted screenshot tour (`ENGINE_TOUR`) |
| `SHOWCASE` | off | `1`: `engine-debug-showcase.z64` (`build/debug-showcase/`), boots into the Showcase and runs its measured tour once (`ENGINE_SHOWCASE`, [SHOWCASE.md](SHOWCASE.md#make-showcase1)) |
| `VALLEY` | off | the demo's, with Tiny3D (its default; `T3D=0` stops the build with an error): `1` builds `engine-debug-valley.z64` (`build/debug-valley/`), which boots into the shrine valley, measures its views (thirteen since E2; `VALLEY` rows, a picture of each) and then switches through the demo's scenes three times (`VALLEY_SWITCH` rows; `ENGINE_VALLEY`, read by `src/main.c`; [LARGE_SCENES.md](LARGE_SCENES.md#6-measuring-a-scene-unattended)). The valley's own measuring define `VALLEY_CULL` (`src/scenes/valley_scene.c`, `#ifndef`, 1) draws every part uncut at `-DVALLEY_CULL=0`. A game of its own measures with `TOUR=1` (`ENGINE_TOUR`) |
| `VALLEY_FX` | all (`0x3f`) | the demo's (since E2): a bit mask of the valley's effects compiled in, for a measuring build that attributes cost per effect: `1` fog, `2` the sky panorama, `4` the lanterns' flames, `8` the fireflies, `16` the shadows, `32` the roof's underside (`src/scenes/valley_fx.h`; recorded in the options stamp, printed by `VALLEY_META`). An effect left out is off whatever the Start menu says, and its row is greyed out ([SHOWCASE2.md](SHOWCASE2.md#the-last-art-pass-e2-2026-12-06)) |
| `SND_OPUS` | `0` | `1` links libdragon's full Opus decoder (~94 KB more RAM), so Opus-encoded music plays (`SND_ENABLE_OPUS`, [AUDIO.md](AUDIO.md#encodings-and-build-options)) |
| `T3D` | the game's default (`GAME_T3D_DEFAULT`: the demo on, another game off) | `1`: Tiny3D, the second render path, switched on for this build, `0` off ([RENDER_PATHS.md](RENDER_PATHS.md#4-switching-tiny3d-on)). On: `ENGINE_T3D=1`, the module `src/model/` compiled, Tiny3D's headers on the module's and the game's include path, `build/t3d/libt3d.a` built by `tools/t3d_build.sh` and linked; it needs the submodule `external/tiny3d` ([SETUP.md](SETUP.md#tiny3d-the-second-render-path)). A build with the game's default has no suffix; one switched away from it has its own build folder and ROM name, `-t3d` (on) or `-plain` (off): `make T3D=0` is the demo without Tiny3D (`build/debug-plain/`, `engine-debug-plain.z64`; `-bench-plain` and so on; it boots into the Showcase), `make GAME=examples/minimal T3D=1` a game with it (`build/games/minimal/debug-t3d/`), so the builds with and without it exist side by side. A game that calls none of it links none of it |
| `GAME_T3D` | `0` | `1` in a game's `game.mk`: the game draws with Tiny3D, which is always on for it (no `-t3d` suffix; `T3D=0` on the command line is an error). The example: `examples/t3d/game.mk` |
| `GAME_T3D_DEFAULT` | `0` | `1` in a game's `game.mk`, before any line that names `$(BUILD_DIR)` or `$(DEBUG_FS)`: Tiny3D on unless the command line says `T3D=0`, which builds the game without it (`-plain`). The demo's (`src/scenes/game.mk`): it boots into the valley, drawn with Tiny3D; its `T3D=0` build is the CPU path alone and boots into the Showcase ([RENDER_PATHS.md](RENDER_PATHS.md#4-switching-tiny3d-on)) |
| `MODEL_SCALE` | `64` | engine units per Blender unit of the game's Tiny3D models (an integer: the importer's `--base-scale`); a game sets it in its `game.mk`, and every model is rebuilt when it changes ([ASSET_PIPELINE.md](ASSET_PIPELINE.md#3-units-and-axes)) |
| `T3D_KEEP` | `0` | in a build with Tiny3D (the demo's default, or `T3D=1`; `T3D=0` stops with an error): `1` keeps the module's functions in the link though no code calls them (`-Wl,--undefined=` for each, `T3D_KEEP_SYMBOLS` in the Makefile), built as `-t3dkeep`: a measurement build, the twin of a game that draws with Tiny3D, compared with the build without it by `tools/layout_twin.py` (CI) and on the console |
| `SOURCE_DATE_EPOCH` | unset (from the environment) | fixes `__DATE__` and `__TIME__` (the log's first row): two builds compared symbol by symbol set the same value, or files compiled in different seconds leave 16 B more of read-only data in one of them. CI sets it for the whole run; the options stamp records it |
| `LAYOUT_PAD` | `0` | N bytes after the hot text and after each pinned data group: every unpinned function and static variable moves (a layout-stability test, D34, D35; [HARDWARE.md](HARDWARE.md#cpu-caches-and-code-placement)) |
| `LAYOUT_PAD_TEXT`, `LAYOUT_PAD_DATA` | `LAYOUT_PAD` | the code's pad, the static data's pads |
| `LAYOUT_PAD_RODATA`, `_SBSS`, `_BSS` | `LAYOUT_PAD_DATA` | one data pad each (`_RODATA` also moves `.data` and `.sdata`) |
| `HEAP_PAD` | `0` | N bytes allocated first in `engine_init()`: moves every heap block, nothing else (D37) |
| `REMOTE_POLL` | `0` | `1`: the remote-restart module polls the cart every frame even where its interrupt works (an A/B of the two modes) |
| `MKSPRITE_FLAGS` | `--format RGBA16` | the default `mksprite` flags for the game's `*.png` (`assets/*.png` for the demo) |
| `<assets>/<name>.mksprite` | none | a sidecar: one line of `mksprite` flags that replaces `MKSPRITE_FLAGS` for that sprite (the cube faces, the billboards, the sprite sheets and the panorama ship with `--format CI4`; `--mipmap BOX` stores mip levels a material can draw, Phase 3 S11b); the sprite is rebuilt when it changes ([TEXTURES.md](TEXTURES.md)) |
| `MKFONT_FLAGS` | `--monochrome --range 20-7F` | `mkfont` flags for `assets/fonts/*.ttf` and a game's `<assets>/fonts/*.ttf` (monochrome: cached UI text needs it, [UI.md](UI.md)) |
| `AUDIOCONV_SFX_FLAGS` | `--wav-compress 1` | `audioconv64` flags for `<assets>/audio/sfx/` (VADPCM) |
| `AUDIOCONV_MUSIC_FLAGS` | `--wav-compress 1` | ... for `<assets>/audio/music/` (`3`: Opus, with `SND_OPUS=1`) |

Changing `MKSPRITE_FLAGS`, `MKFONT_FLAGS` or an `AUDIOCONV_*` flag does not convert files that already exist: delete the outputs under `filesystem/` (a game's: `build/games/<name>/filesystem/`) or run `make clean`. `make clean` leaves Tiny3D's build output (`build/t3d/` and its own tree, shared by every game): `tools/t3d_build.sh clean` removes it. The ROM's title, file names and save type are the game's (`GAME_TITLE`, `GAME_ROM`, `GAME_SAVETYPE` above; the demo's in `src/scenes/game.mk`). The `BENCH`, `TOUR` and `SHOWCASE` boot modes set defines (`ENGINE_BOOT_BENCHMARK`, `ENGINE_TOUR`, `ENGINE_SHOWCASE`) that the demo's `src/main.c` reads, and a game may read too (the Tiny3D example's `TOUR=1` runs its self-check); a game that does not builds them into their own folders with nothing changed. `LIBDRAGON_PREVIEW = 1` allows libdragon's preview APIs with a warning per use.

## Runtime options

Options a game sets through the API, at any time unless the row says otherwise. Several of them are global engine state. Since Wave 5 (F23) `scene_init()` puts the fog, the sky, the panorama's haze range, the grade, the panorama, the shading override, the action names and the floor's colours back to the game's defaults (the state the first scene found) before every scene, unless the scene inherits them (`Scene.inherit`); the system options (frame rate, pacing, display, volumes, rumble) persist on purpose ([SCENE_SYSTEM.md](SCENE_SYSTEM.md#what-a-scene-starts-from)).

| Option | Call | Default | More |
|---|---|---|---|
| What the engine sets up | `engine_init_ex(&ENGINE_CONFIG(...))` once, instead of `engine_init()`: the fields below (`src/engine/engine_setup.h`) | `ENGINE_CONFIG_DEFAULT`: what `engine_init()` sets up | at init only; [ENGINE.md](ENGINE.md#configuration-engineconfig) has each field's cost |
| ↳ `EngineConfig.title` | `.title = "My Game"` | `NULL`: no line | the game's name in the log at init (debug builds) |
| ↳ `EngineConfig.audio` | `.audio = false` | `true` | off: no audio or mixer (14.5 KB of heap), no mix per frame; every `snd_*` call a silent no-op |
| ↳ `EngineConfig.sound_bank`, `.sound_count` | `.sound_bank = my_sounds, .sound_count = ARRAY_LEN(my_sounds)` | `NULL`, 0: the registration as `snd_set_bank()` left it | the same as `snd_set_bank()` before init |
| ↳ `EngineConfig.fonts` | `.fonts = ENGINE_FONTS_UI` (`_DEBUG`, `_ALL`, `_NONE`) | `ENGINE_FONTS_ALL` | the built-in debug pair 2.1 KB of heap, the UI pair 5.1 KB (its files stay in the ROM); text in a font left out is not drawn (logged once per font) |
| ↳ `EngineConfig.vi_filter`, `.gamma` | `.vi_filter = DISPLAY_FILTER_OFF` ... | `DISPLAY_FILTER_DEFAULT`, `DISPLAY_GAMMA_DEFAULT` | the display at boot; the setters below change it later. A game whose options table offers these applies the table's defaults at its first scene update: keep them equal ([ENGINE.md](ENGINE.md#configuration-engineconfig)) |
| ↳ `EngineConfig.fps_limit` | `.fps_limit = 30` | 0 | the cap at boot, as `engine_set_fps_limit()`; a Frame Rate option in the game's table overrides it at the first scene update (keep its default equal) |
| Frame-rate cap | `engine_set_fps_limit(30)`; `0` is the display's rate | 0: 60 FPS on NTSC, 50 on PAL (`engine.c:31`) | 0 or a divisor of the display's rate, anything else refused (false, a debug log); `engine_frame_budget_ms()` is 1000 / the cap (F33, Wave 5); [ENGINE.md](ENGINE.md#pacing-and-time-s62) |
| Frame pacing | `engine_set_pacing(ENGINE_PACING_LOW_LATENCY)` | `ENGINE_PACING_THROUGHPUT` (`engine.c:33`) | [ENGINE.md](ENGINE.md#input-and-latency-s9) |
| These from a game's options | `engine_options_apply(&ids)` (`src/engine/engine_options.h`): frame rate, latency (`LatencyChoice`), rumble, VI filter, gamma, volumes, each when its option changed | the game names its rows (`ENGINE_OPTION_NONE`: none) | [MENU_SYSTEM.md](MENU_SYSTEM.md#system-options) |
| Controller read | `input_set_sync(INPUT_SYNC_FRESH)` or `INPUT_SYNC_LATEST` | `INPUT_SYNC_AUTO` (`input.c:40`) | [INPUT.md](INPUT.md#latency) |
| Frame queue | `engine_set_frame_queue(false)` | on (`engine.c:184`) | a measurement switch (Bench = RSP); [ENGINE.md](ENGINE.md#frame-queue-phase-3-s2-d38) |
| VI filter | `engine_set_vi_filter(DISPLAY_FILTER_OFF)` ... | `DISPLAY_FILTER_DEFAULT` | applied at the next frame boundary; [DISPLAY.md](DISPLAY.md) |
| Gamma | `engine_set_gamma(DISPLAY_GAMMA_ON)` ... | `DISPLAY_GAMMA_DEFAULT` | [DISPLAY.md](DISPLAY.md) |
| Rumble master switch | `input_rumble_enable(false)` | on (`input.c:43`) | [INPUT.md](INPUT.md#rumble) |
| Stick processing | `action_set_stick(player, &cfg)` | deadzone `STICK_DEADZONE_DEFAULT` (0.10), full deflection by controller, curve 1, radial (`action.c:82`) | per player; [INPUT.md](INPUT.md#analog) |
| Repeat timing | `action_set_repeat(delay_s, interval_s)` | `ACTION_REPEAT_DELAY_DEFAULT` (0.30 s), then every `ACTION_REPEAT_INTERVAL_DEFAULT` (0.10 s) (`action.h:171-172`) | |
| Player to port | `action_set_port(player, port)` | player n reads port n | |
| Sound bank | `snd_set_bank(bank, count)` or `SND_BANK(table)`, before `engine_init()` or later to switch banks | none: every sound call is silent | the game's sounds; [AUDIO.md](AUDIO.md#the-sound-bank) |
| Volumes | `snd_set_volume(SND_VOL_MASTER, v, fade_s)`, `SND_VOL_MUSIC`, `SND_VOL_SFX` | 1.0 each after `snd_init()` | this game's Sound tab boots with Master Off; [AUDIO.md](AUDIO.md#volumes) |
| Audio mix | `snd_set_mix_mode(SND_MIX_SYNC)` | `SND_MIX_ASYNC` (`audio.c:96`) | [AUDIO.md](AUDIO.md#mix-mode-waiting-for-the-rsp-or-not-phase-3-s2-d38) |
| Audio poll point | `snd_set_poll_point(SND_POLL_BEFORE_DISPLAY)` ... | `SND_POLL_AFTER_DISPLAY` (`audio.c:95`) | |
| Material effects' clock | `material_fx_time_pause(true)`, `material_fx_time_set(t)`; read with `material_fx_time()` (`material_fx.h`) | running from 0 | global, set to 0 and running at every scene start; every scroll stands while paused; [RENDERING.md](RENDERING.md#the-effects-clock) |
| Material effects | `mesh_set_material_fx(mesh, i, mat, &fx)` on a material added with effects | as authored | per material: scroll rates, detail, mipmaps on or off; [RENDERING.md](RENDERING.md#material-effects-phase-3-s11b) |
| Smooth shading | `mesh_set_shading_override(MESH_SHADING_FLAT)` | `MESH_SHADING_MATERIAL` (each material as authored) | global, reset at every scene start; [RENDERING.md](RENDERING.md#smooth-shading-gouraud) |
| Engine state a scene starts from | `Scene.inherit` (`SCENE_INHERIT_ATMOSPHERE`, `_GRADE`, `_PANORAMA`, `_SHADING`, `_ACTION_NAMES`, `_RUMBLE`, `_FLOOR`); `scene_capture_engine_defaults()` | 0: every scene starts from the defaults, which are the state the run's first `scene_init()` found | per scene; [SCENE_SYSTEM.md](SCENE_SYSTEM.md#what-a-scene-starts-from) |
| Texture slots on demand | `texture_load(path, lo, hi)` | — | the lowest free slot of a range; [TEXTURES.md](TEXTURES.md#slots-on-demand-texture_load) |
| Mesh textures | `mesh_textures_init(&t, &MESH_TEXTURES_CONFIG(...))`, then `mesh_textures_resolve` as `mesh_load()`'s resolver | `rom:/<name>.sprite` into slots 8–15 | per resolver; [MESH_SYSTEM.md](MESH_SYSTEM.md#the-textures-of-a-runtime-mesh) |
| Levels of detail | `mesh_lod_set_ratio(&lod, level, ratio)`, `mesh_lod_set_hysteresis(&lod, h)`; the `bias` argument of `mesh_lod_eye()` and `mesh_lod_bands()` | level 1 from 8 radii, each next level twice as far, ±10 %; bias is the caller's (1: none) | [LOD.md](LOD.md) |
| Fog | `atmosphere_set_fog_enabled()`, `_color()`, `_near()`, `_far()` | off; grey (0x80, 0x80, 0x90); 200–1200 (`atmosphere.c:37-40`) | global, reset at every scene start; [LIGHTING.md](LIGHTING.md) |
| Sky gradient | `atmosphere_set_sky_enabled()`, `atmosphere_set_sky_config(&sky)` | off; four blue bands (`atmosphere.c:42-47`) | global, reset at every scene start; [SKY.md](SKY.md) |
| Atmosphere preset | `scene_apply_atmosphere(scene, &preset)`, or the parts: `atmosphere_apply(&preset)` (fog, sky, grade), `atmosphere_preset_light(&preset, &scene->lighting)` | none applied | a built-in (`atmosphere_get_preset(ATMOSPHERE_SUNSET)`) or a game's own `AtmospherePreset` (F18, Wave 5); `atmosphere_apply_preset(id)` still sets a built-in's fog and sky only; [LIGHTING.md](LIGHTING.md#presets) |
| Panorama haze range | `sky_haze_set_range(clear_far, hidden_far)` | 1400 to 350 (`SKY_HAZE_*_DEFAULT`) | global, reset at every scene start (set it in `main()` to make it the default); the fog far distances between which the panorama fades out; [LIGHTING.md](LIGHTING.md#the-panoramas-haze-range) |
| Fonts | `text_load_font(FONT_GAME(n), "rom:/fonts/x.font64")`, `text_free_font()` | the engine's four (`FONT_DEBUG_*`, `FONT_UI_*`) | F19, Wave 5; [UI.md](UI.md#fonts) |
| Panorama | `skybox_load("rom:/<name>.sprite")`, `skybox_unload()` | none | ~40 KB of heap while loaded; unloaded by the scene manager after the scene's cleanup unless the next scene inherits it; [SKY.md](SKY.md#use-it-in-your-scene) |
| Colour grade | `grade_set(GRADE_DUSK)`, `grade_set_color(c)`, `grade_set_deferred(true)` | off, drawn by `scene_draw()` | ~1.6 ms of RDP time per frame while on; reset at every scene start; [SKY.md](SKY.md#colour-grade) |
| Lighting | the fields of `scene->lighting` (`LightConfig`) | `lighting_init()` (`lighting.c:29-65`): ambient (0.15, 0.15, 0.20), sun (0.85, 0.80, 0.70) × 1.0 from (1, 1, 1)/√3, specular 0.5, shininess 8, no point lights, shadows off | per scene; `scene_init()` resets it; [LIGHTING.md](LIGHTING.md) |
| Floor colours | `floor_set_colors(light, dark)`, `floor_get_colors()` | `FLOOR_LIGHT_*` (0xB0 grey), `FLOOR_DARK_*` (0x50 grey) | global, reset at every scene start unless `SCENE_INHERIT_FLOOR` (F16, Wave 5 WC8); [LIGHTING.md](LIGHTING.md#the-floor) |
| Camera | `camera_init(&scene->camera, &config)`, the `camera_*` setters | `CAMERA_DEFAULT` (`camera.c:10-27`) | per scene; `scene_init()` resets it to `CAMERA_DEFAULT` before `on_init` (F24, Wave 5); [CAMERA.md](CAMERA.md#set-up-a-camera-for-your-scene) |
| Orbit limits | `CameraConfig.elevation_min` / `_max`, `.distance_min` / `_max`, or `camera_set_orbit_limits(cam, el_min, el_max, d_min, d_max)` | ±`CAMERA_ELEVATION_LIMIT` (1.4835 rad), `CAMERA_DISTANCE_MIN`..`_MAX` (100..1500); a config pair left at 0, 0 gets these | per camera (F17, Wave 5 WC8); [CAMERA.md](CAMERA.md#orbital-parameters) |
| Gravity | `scene->physics.gravity` | `PHYSICS_GRAVITY_DEFAULT` | per scene; [PHYSICS.md](PHYSICS.md) |
| Scene transitions | `scene_manager_switch(&mgr, scene, TRANSITION_FADE_BLACK, speed)` | — | [SCENE_SYSTEM.md](SCENE_SYSTEM.md#transitions) |
| Menu style | `menu_view_set_style(&view, &ui_style_classic)`, or a `UiStyle` of the game's; the Start menu's: `menu_driver_set_style()` | `ui_style_debug` | [UI.md](UI.md#uistyle), [MENU_SYSTEM.md](MENU_SYSTEM.md#integration-in-this-engine) |
| Particle blend | `ParticleEmitterDef.blend_mode` per effect | — | [PARTICLES.md](PARTICLES.md#effect-definitions) |
| Tiny3D pass (Tiny3D builds) | `model_pass_begin_ex(cam, light, &MODEL_PASS_OPTS(.fog = false, .point_lights = false, .dither = MODEL_DITHER_SQUARE, .antialias = MODEL_AA_STANDARD, .cull = MODEL_CULL_NONE))` per pass; `light` `NULL`: unlit (baked vertex colours) | the scene's light, fog and point lights; no dithering or anti-aliasing; back faces culled | per pass, nothing kept between passes ([MODELS.md](MODELS.md#5-the-pass-and-its-options)) |
| Scenery options (Tiny3D builds) | the fields of a `ModelScenery`: `s.lod = false`, `s.cull = false`, `s.bias = 2.0f`; `model_scenery_reset_levels(&s)` after a camera cut | levels on, culling on, bias 1 | read by the next selection; per scenery ([MODELS.md](MODELS.md#12-scenery-one-large-model-drawn-by-part)) |
| Instance table options (Tiny3D builds) | the fields of a `ModelInstances`: `t.lod`, `t.cull`, `t.order` (false: a draw per instance, table order, a measuring mode), `t.bias`; `model_instances_show()`, `model_instances_reset_levels()` | all on, bias 1 | read by the next selection; per table ([MODELS.md](MODELS.md#13-instance-tables-many-copies-of-small-models)) |
| LOD chain ratios (Tiny3D builds) | `model_lod_chain_set_ratio(&c, level, ratio)` | 8, 16, 32 radii | copied by a table when the chain is added: set them first ([MODELS.md](MODELS.md#14-lod-chains)) |
| Model texture scroll (Tiny3D builds) | `model_set_scroll(&model, material, s, t)` (texels per second, the effect clock) | still | per model and material, until set again or the model is freed ([MODELS.md](MODELS.md#9-scrolling-textures)) |
| A light per Tiny3D object (Tiny3D builds) | `model_light_set(&sample)` before an object's draw in a pass, `model_light_reset()` after the last (`src/model/model_light.h`) | the pass's light | per object, draw code; 7 to 8 µs per object on the console ([LIGHTING.md](LIGHTING.md#tiny3d-a-light-per-object)) |
| Parts never drawn (Tiny3D builds) | `model_hide_parts(&model, "col_")` right after `model_load()` (`src/model/model_parts.h`) | every part drawn | per model, load code, before a scenery or an instance table is built from it ([MODELS.md](MODELS.md#17-parts-that-are-not-drawn)) |
| Shadows on other ground | `ShadowGroundConfig` per call (`SHADOW_GROUND_CONFIG(.find = shadow_ground_world, .ctx = &scene->collision, .sides = 8 ...)`, `src/render/shadow_ground.h`) | the floor plane, square blobs | per call; any build ([LIGHTING.md](LIGHTING.md#shadows-on-other-ground)) |
| Palette operations | `texture_palette(slot)` then `palette_anim_swap()`, `_cycle()`, `_tint()`, `_set()` (`src/render/texture_palette.h`, `palette.h`); for a sprite another renderer draws, `sprite_palette_create(sprite)` | the texture's own colours | per CI4 or CI8 slot; the engine writes the frame's palettes after `on_update` ([TEXTURES.md](TEXTURES.md#palette-operations-phase-4-x1)) |
| A height field's edge | `HeightField.edge` (`HEIGHTFIELD_EDGE_NONE`: no ground outside, `HEIGHTFIELD_EDGE_CLAMP`: the edge's height continues), before the field's collider is registered, else `collision_update_heightfield()` | `HEIGHTFIELD_EDGE_NONE` | per field ([TERRAIN.md](TERRAIN.md)) |
| The walker's rules | a `WalkerDef` per walker (`WALKER_DEF(...)`: radius, height, step, slope, drop, slide, sub-steps; `src/collision/walker.h`) | the defaults in [Defaults for the structs you fill in](#defaults-for-the-structs-you-fill-in) | per call of `walker_move()` ([TERRAIN.md](TERRAIN.md#walking)) |
| Model material classes (Tiny3D builds) | `model_set_material(&model, material, &MODEL_MATERIAL_OPTS(.blend = MODEL_BLEND_ADD, .vertex_fx = MODEL_VFX_CEL_COLOR, .env_source = MODEL_COLOR_DRAW ...))` in update code; a colour left to the draw: `rdpq_set_env_color()` / `rdpq_set_prim_color()` before it; `model_draw_outline(&model, part, matrix, color, size)` in a pass | the file's (Fast64's) | per model and material, until set again or the model is loaded again ([MATERIALS.md](MATERIALS.md)) |
| Debug tools | the Start menu's Debug tab (validator, overlay pages, profiler, captures) | validator off | debug builds; [DEBUGGING.md](DEBUGGING.md), [PROFILING.md](PROFILING.md) |

## The screen resolution

`engine_config.h` says to change the screen format there, and the renderers do follow `ENGINE_SCREEN_W` and `ENGINE_SCREEN_H` (the viewport map in `mesh.c:81-82`, `floor.c:130-131`, `shadow.c:134-135` and `:174-175`, `particle_draw.c:25-26`, the camera's aspect in `camera.c:175`, the full-screen fills in `atmosphere.c` and `postfx.c:15`). **The resolution is nevertheless fixed at 320×240 today**: much of the engine assumes it in pixel coordinates. A change would have to touch at least:

| What | Where | Why |
|---|---|---|
| The display mode | `src/engine/engine.c:38-40` | the resolution passed to `display_init()` and `display_change()`; the Z-buffer is the display's and follows it |
| The menu layout | `src/ui/ui_style.c:5-8` (`MENU_LAYOUT`) | the menu's panel from x 30 to 290, its rows from y 86, in screen pixels for every built-in style; `MENU_VISIBLE_ITEMS` rows fit it |
| The text box layout | `src/ui/ui_style.c:11-14` (`TEXTBOX_LAYOUT`), `src/ui/textbox.c:8-10` and `:121` | the box from (16, 166) to (304, 224); the name plate's width is a bare 160 |
| The debug overlay | `src/debug/overlay.c:23-25` (`SAFE_X0`, `SAFE_X1`, `PANEL_Y0`) | the pages' safe area, 12 to 300 pixels |
| The game's HUDs | `src/scenes/demo_scene.c:243-250`, `src/scenes/benchmark_scene.c:189-190` | panels at fixed pixel positions (the showcase's and the viewer's use `ENGINE_SCREEN_W`) |
| The panorama | `src/render/sky_band.h:17` (`SKY_PANO_WIDTH`) | 1280 texels are 360° at the focal length of a 60° field of view on 240 lines (207.8 px). Another height changes the focal length: the band would turn at another rate than the scenery unless the image is redrawn to the new width, and it is blitted 1:1 in copy mode |
| The VI filters | `src/engine/display_opts.h:24`, `:83-85`, `src/engine/display_opts.c:57` | the unfiltered mode's X-scale workaround and libdragon's assertion on the de-dither preset apply to framebuffers 320 pixels wide or less |
| Level-of-detail ratios | `src/render/mesh_lod.h:36` | the default switch at 8 radii was chosen for ~26 pixels of radius on 240 lines |
| Memory and fill rate | `src/engine/engine_config.h:11` | three framebuffers and the Z-buffer are 614,400 B at 320×240×16 bit (640×480: 2.4 MB of the 4 MB); a full-screen pass such as the colour grade costs ~1.6 ms of RDP time at 76,800 pixels and four times that at 640×480 |

## What cannot be configured or switched off today

The audit of 2026-12-03 ([ROADMAP_v2 §7.8](ROADMAP_v2.md#78-the-engine-as-a-product-for-developers-audit-of-2026-12-03)) lists what stands between this engine and a game that is not the demo. Until its work packages land:

- **The display format is fixed** (F3, done in Wave 5 WC6 for the rest): `engine_init_ex()` takes an `EngineConfig` that leaves out audio or fonts and chooses the display's filter, gamma and frame-rate cap at boot, but the display is always 320×240, 16 bit, three framebuffers (above), and DFS, input and the atmosphere always come up.
- **The engine's tooling and audio code are in every ROM** (F34, done in Wave 5 WC6 for the scenes). `make GAME=<dir>` links the engine with another game and none of the demo's scenes (`examples/minimal`: 400 KB of ROM, 596 KB of static RAM in release, against the demo's 704 KB and 868 KB without Tiny3D and 976 KB and 988 KB with it; `tools/rom_budget.py` in CI, 2026-12-06). The frame loop still calls the debug tooling (the Debug tab's code, the overlay pages, the testbed) and the sound module, so their code is linked even into a release ROM of a game that never shows the Debug tab or turns audio off: it costs ROM and static RAM, not time.
- **A game's pinned code is layout work** (F5 done; F6 done in Wave 5 WC8). `tools/hot_text.py` and `tools/hot_data.py` take a game's roots and the engine phases it draws (`PHASES_USED`) from its `hot_game.py` and pass without the demo's scenes. Since WC8 the engine owns the per-object loops a game draws with (scene objects with a mesh, the instance tables, the shadow passes: [RENDERING.md](RENDERING.md#drawing-many-objects)), so a game rarely has pinned code; a scene loop of a game's own that wants a pinned place still needs lines in `src/engine/hot_text.ld` / `hot_data.ld`.
- **Tiny3D, once started, stays for the run** (its RSP overlay may still be called by frames in flight: [RENDER_PATHS.md](RENDER_PATHS.md#rules-the-frame-queue-sets), "Tiny3D is never destroyed"), and its asserts stay in release builds ([RENDER_PATHS.md](RENDER_PATHS.md#limits-and-what-linking-costs)). What else Phase 4 leaves unbuilt (palette-only reloads, RGBA32 with material effects, projected shadows in slopes, a triangle-mesh collider, a texture cache shared by the two paths, animation ...), each with the rule until then: [RENDER_PATHS.md](RENDER_PATHS.md#what-is-not-built-and-the-rule-until-it-is).
- **Other fixed parts:** the floor is one grid whose size and height are compile-time values (`floor.h`; its two colours are set at run time since WC8, F16); every `Scene` embeds its object, collision and physics arrays, ~11 KB of BSS per scene (F39). Done in Wave 5: the cube's textures and the texture slots are the game's (F14), runtime meshes' textures come through an engine resolver (F15), billboards and the cube take any texture size (F37), the engine state a scene changes is reset before the next one (F23; WC7), and each camera has its own orbit limits (F17, WC8).

## Experimental build options

| Option | Default | What it does |
|---|---|---|
| `make HOLD_RELEASE=1` (`ENGINE_HOLD_RELEASE`, `engine_config.h`) | 0 | **experimental**: the engine's Z clear also ends libdragon's hold on the frame's RDP commands, so the RDP starts with the frame ([ENGINE.md](ENGINE.md#the-hold-released-experimental-off-by-default)). Raises the ceilings of RSP- and RDP-heavy scenes. The RDP hang first seen with it was D48, a defect of the normal build, fixed; a soak of ten ROMs with it on ran clean (2026-12-05). Whether it becomes the default is the owner's decision. For measurements, not for a game. Off: the build holds none of its code |
| `make RDP_SETTLE=0` (`ENGINE_RDP_SETTLE`, `engine_config.h`) | 1 | **test only, never in a game**: 0 leaves out the RSP's wait after a `SYNC_FULL` inside a frame (`engine_rdp_settle()`, D48; [ENGINE.md](ENGINE.md#after-a-sync_full-inside-a-frame-d48)). Such a ROM can stop the RDP for good on the console. It exists for one build: `make TOUR=1 RDP_SETTLE=0`, the control of the tour's Dialog Soak, which must stop there. Recorded in `options.stamp` |

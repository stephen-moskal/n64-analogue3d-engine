# Render Paths: the CPU Path and Tiny3D

The engine draws 3-D geometry in two ways. The **CPU path** (`src/render/`, always built) transforms and lights vertices on the VR4300 and hands triangles to the RDP; every scene of the demo draws with it, the shrine valley its relic only. **Tiny3D** ([HailToDodongo/tiny3d](https://github.com/HailToDodongo/tiny3d), MIT: a ROM built with it carries its notice, [THIRD_PARTY.md](THIRD_PARTY.md)) moves transform, lighting and triangle setup to the RSP; it is an optional second path that a game switches on at build time (the demo has it on by default: it boots into the valley, drawn with Tiny3D), and a scene may draw with both in one frame. This guide says what each costs, when to use which and how. It is written stage by stage through Phase 4 ([ROADMAP_v2.md](ROADMAP_v2.md) §8): the sections marked *to come* name the stage that writes them.

**Status (Phase 4 T1–T4):** the build switch, the engine module `src/model/` (a pass of Tiny3D drawing inside the engine's frame, the camera and the sun bridged, per-frame matrices) and the example game `examples/t3d/` (T1); the three clocks of a frame and the cost table, [section 3](#3-budgeting-a-frame-on-three-clocks) (T2); models from Blender built into Tiny3D's model files (`.t3dm`) by the asset pipeline, [section 7](#7-asset-pipelines) (T3); the model API, [MODELS.md](MODELS.md): models loaded, drawn, lit and fogged through the module, with the scene's point lights and fog bridged, translucent parts, scrolling textures and scene objects (T4: verified on the console 2026-12-05). The example draws its lantern and water pane through that API.

**A large scene on Tiny3D**, from Blender to a measured frame, with the demo's shrine valley as the worked example: [LARGE_SCENES.md](LARGE_SCENES.md). How the module works inside and what to check after moving the Tiny3D pin: [TINY3D_INTEGRATION.md](TINY3D_INTEGRATION.md#how-the-module-works-inside).

**Contents:** [1. The two paths in one table](#1-the-two-paths-in-one-table) · [2. Which path for which object](#2-which-path-for-which-object) · [3. Budgeting a frame on three clocks](#3-budgeting-a-frame-on-three-clocks) · [4. Switching Tiny3D on](#4-switching-tiny3d-on) · [5. Mixing the paths in one scene](#5-mixing-the-paths-in-one-scene) · [6. Matching the look](#6-matching-the-look) · [7. Asset pipelines](#7-asset-pipelines) · [8. Limits, costs, troubleshooting](#8-limits-costs-troubleshooting)

---

## 1. The two paths in one table

Each figure says where it comes from:
- **[console, T0]**: the Tiny3D spike on the Analogue 3D (3Dos 1.7.0 with the Unleashed+ overclock, debug builds; [BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · T0"): 64 pillars of 32 triangles in a grid, 240 measured frames, both paths at 60 FPS.
- **[link, T1]**: read from this stage's linker output, the same on any machine.
- **[ares, T1]**: measured in ares in this stage; the console sitting of T1 has not run yet.
- Figures marked [console, T2] are from the sitting of 2026-12-05 ([section 3](#3-budgeting-a-frame-on-three-clocks)).

| | CPU path (`src/render/`) | Tiny3D (`src/model/` + Tiny3D) |
|---|---|---|
| **Built** | always | only when the build switches it on: `make T3D=1`, or the game's default (`GAME_T3D_DEFAULT := 1` in its `game.mk`, the demo's: off with `make T3D=0`), or `GAME_T3D := 1` ([4](#4-switching-tiny3d-on)) |
| **Transform, lighting, culling, triangle setup** | the CPU: a vertex cache per face group, lighting per face group or per vertex, back faces culled on the CPU, `rdpq_triangle()` | the RSP (Tiny3D's microcode): the CPU writes one command per object, a matrix and a block replay |
| **Rasterising** | the RDP | the RDP, the same fill cost |
| **Lighting** | Blinn-Phong: ambient, the sun, up to 4 point lights, a specular highlight; flat per face group or smooth per vertex, per material | diffuse only, per vertex: an ambient colour and up to 7 directional or point lights. The module bridges the scene's ambient, sun, point lights and fog ([MODELS.md](MODELS.md) sections 6 and 7) |
| **Geometry** | `Mesh`: built in C (`mesh_build.c`) or JSON → `.mesh` from Blender ([MESH_SYSTEM.md](MESH_SYSTEM.md)) | built in C as Tiny3D vertices (`T3DVertPacked`, 16-bit positions) and recorded in rspq blocks, or Fast64 → `.glb` → `.t3dm` from Blender ([7](#7-asset-pipelines)) |
| **CPU, 64 pillars** [console, T0] | **14.59 ms** a frame (the pass 13.65 ms): 213 µs per pillar, about 9 µs per drawn triangle | **1.96 ms** a frame (the pass 1.08 ms): 17 µs per object with Tiny3D's rotation-matrix builder, 9 µs with scale and translation only, 4 µs with a matrix that never changes, 25 µs without a recorded block |
| **RDP, 64 pillars** [console, T0] | 8.38 ms busy | 8.36 ms busy |
| **The limit of a scene** [console, T0] | the CPU: 64 pillars need 14.6 of the frame's 16.7 ms | the RDP: 128 pillars keep it busy 15.8 ms and drop to 53.5 FPS with 3 ms of CPU; RDP anti-aliasing costs +50 % RDP time |
| **RSP time before the RDP gets the frame** | about 5 ms for 64 pillars | 2.3–2.7 ms lit by the sun, 5.2 ms with four point lights ([section 3](#3-budgeting-a-frame-on-three-clocks)) [console, T2] |
| **Frame queue** [console, T0] | about 100 bytes per drawn triangle | about 16 bytes per object (a block replay) |
| **Static RAM** [link, T1] | in every build | 0 when Tiny3D is on and never called. With the module and Tiny3D's core linked, the demo's release build: +32 KB (868 → 900 of the 1,024 KB budget): code 6.6 KB, Tiny3D's two RSP programs and data 14.0 KB, and 11.6 KB of pads that keep the later sections on their cache colours; ROM +16 KB |
| **Heap** [ares, T1] | per mesh, per texture | the module: 26,128 bytes per scene that draws with it (the matrix ring 24,576, the camera's matrices 1,536, the allocator's headers), freed when the scene ends; 992 bytes for the run (Tiny3D's matrix stack, 512, and the module's viewport struct, 464, with the allocator's headers) |
| **Your game's CPU and RDP time with Tiny3D** | — | priced with [section 3](#3-budgeting-a-frame-on-three-clocks)'s cost table [console, T2]; the T1 sitting showed that linking Tiny3D leaves the CPU path's time alone |
| **Shadows** | blob and projected, from the mesh | none yet: *T5b* (from a model's bounds, or a proxy `.mesh`) |
| **Translucency, draw order** | per material, back to front by the engine | the Z-buffer; a model's translucent parts blended without Z writes, after everything opaque (`model_draw_translucent()`, T4); a scenery's translucent parts and an instance table's translucent instances back to front within it (T5a); separate draws in the game's order |
| **Culling, levels of detail, many copies** | per object (`camera_sphere_visible()`), LOD chains of meshes, the instance table of the engine's pinned loop | a scenery (one large model culled by part, levels by object) and instance tables (models and LOD chains of models, culled, grouped by model, static matrices): [MODELS.md](MODELS.md) sections 12 to 14 (T5a) |
| **Near plane** | triangles behind w < 1 are rejected | Tiny3D clips at the near plane, with clamped depth: the paths can differ where geometry crosses it ([section 6](#6-matching-the-look)) |

Both paths share the Z-buffer and agree on it [console, T0]: a pillar drawn by each covers the same pixels (1,730 shared, 0 and 2 single in T0's test), with depth within 40 of 2^18 units at a distance of 450. Coplanar surfaces from the two paths z-fight.

---

## 2. Which path for which object

*To come with T5* (a decision guide by kind of object: a small game; props that need flat shading, specular or projected shadows; many instances; large static scenery; translucent objects; sprites and particles).

Until then: the CPU path is the default and the only path for everything `src/render/` draws (meshes with specular, projected shadows, the floor, billboards, particles, the sky). Tiny3D pays off where the CPU is the limit: many objects or many triangles, lit per vertex without a highlight. Large static scenery is the clearest case: [LARGE_SCENES.md](LARGE_SCENES.md) builds one, the shrine valley, at 60 FPS with 1.3 to 2.3 ms of CPU a frame [console, E1], drawn through the engine's scenery since T5a; many copies of a prop are an instance table ([MODELS.md](MODELS.md#13-instance-tables-many-copies-of-small-models)).

---

## 3. Budgeting a frame on three clocks

A frame is made by three processors:

- **the CPU**: your game's logic and the engine's, and on the CPU path every vertex and triangle; on Tiny3D one matrix and one command per object;
- **the RSP**: on Tiny3D every vertex's transform and lighting and every triangle's setup; on the CPU path each triangle's setup; always the audio mixer;
- **the RDP**: every pixel, on either path, at a cost set by its fill class, and a setup cost per triangle.

Figures below carry their source: **[console, T2]** is the Analogue 3D on 2026-12-05 (3Dos 1.7.0, Unleashed+, debug build, Bench = T3D: [BENCHMARKS.md](BENCHMARKS.md) "Phase 4 · T2"); **[console, T0]** and **[console, Phase 3]** are earlier sittings; **[ares, T2]** is the emulator, indicative only.

### How they share a frame

The CPU runs ahead: it records a frame while the RSP and the RDP work on the one before (the frame queue, [ENGINE.md](ENGINE.md)). So the CPU's time and the others' do not add up. The RSP's and the RDP's do, in part, because of something libdragon does: after the end of a frame it **holds** the next frame's RDP commands back. The RSP goes on writing them into the RDP's buffer but hands the RDP none until its first **release**: the moment it switches RDP buffers (the 64 KB buffer is full, or a block with RDP commands of its own runs), or the frame's end ([LIBDRAGON_FINDINGS.md](LIBDRAGON_FINDINGS.md), finding 11). Until then the RDP idles; after it the RSP and the RDP work together, and the RSP waits on the RDP at each later buffer switch.

Measured on the console, every frame has this shape: the RSP works alone for a few milliseconds, then the RDP is busy until the frame is done.

| Frame | RSP alone, before the first release | Then: RDP busy | The frame beside the CPU (the RSP span) |
|---|---|---|---|
| 32 / 64 / 96 Tiny3D pillars, the sun | 2.4 / 2.6 / 2.5 ms | 4.25 / 8.48 / 12.48 ms | 6.49 / 11.02 / 15.02 ms |
| 64 Tiny3D pillars, unlit | 2.5 ms | 8.47 ms | 10.93 ms |
| 64 Tiny3D pillars, the sun and four point lights | 5.2 ms | 8.48 ms | 13.67 ms |
| 64 Tiny3D pillars, seven lights | 6.3 ms | 8.48 ms | 14.80 ms |
| 64 pillars on the CPU path | about 5 ms | 8.55 ms | 13.67 ms |
| four full-screen layers, two triangles each | 0.3 ms | 7.63 ms | 7.83 ms |

[console, T2]; the first column is the status sampler's count of samples with the RSP running and the RDP idle inside a frame, or the span less the RDP's time where the sampler was off.

**The rule to budget with** follows from that shape:

- **CPU work ≤ 13.3 ms** (80 % of a 60 FPS frame), and
- **the RSP's time before the first release + the RDP's busy time ≤ 13.3 ms.**

Both at the 99th percentile, with 0 frames late, 0 torn and 0 audio gaps ([ROADMAP_v2.md](ROADMAP_v2.md) §8.4). The 20 % is the margin for what a benchmark does not show: a busier view, a sound effect's mix job, a texture upload. A frame over 13.3 ms but under 16.7 ms still reaches the screen on time (96 pillars: 15.0 ms, 0 late in 240 frames), with no margin.

The wait at the frame's start, where the Z clear makes the RSP wait for the RDP to finish the frame before, is 0.23–0.31 ms in every step: the RDP is done long before the next frame comes. Clearing Z another way changes nothing (`18064`, `18128`, `27004`).

The hold can be ended at the frame's start, which removes the first term (128 pillars then hold 60 FPS). The engine has that as an experiment only, off by default, because it has not been soaked on the console ([ENGINE.md](ENGINE.md#the-hold-released-experimental-off-by-default)): budget without it. A frame that draws a model from a recorded block needs no such help: the block carries RDP commands of its own, so the hold ends when it runs, and the first term is 0.3 to 2.0 ms instead of 2.5 (measured with the second showcase's valley, [BENCHMARKS.md](BENCHMARKS.md) "Phase 4 · E1") [console, E1].

### Reading the clocks

| Clock | Overlay (Debug → Overlay) | Log rows | In code |
|---|---|---|---|
| CPU | Profiler page: `CPU total` and its slots; Frame page: `CPU x max y` | `PROF_AVG`, `FT`; `BENCH` (`cpu_avg_ms`, `cpu_max_ms`) | `profiler_cpu_ms()` (debug builds) |
| RSP span | RSP page: `RSP span ms`, average and the longest of the last 32 frames | `RSPSPAN`; `BENCH_RSPSPAN` in every benchmark step | `engine_rsp_span()` (`engine/rsp_span.h`) |
| RDP | RSP page: `busy`, `pipe`, `tmem` | `RDP`; `BENCH` (`rdp_busy_ms`) | `profiler_rdp_get()` (debug builds) |

The **RSP span** is the time from the RSP starting a frame's commands to finishing them ([PROFILING.md](PROFILING.md#the-rsp-span-the-rsps-clock)). On the console it is, to within 0.2 ms, the sum the rule is about: the RSP's time before the first release plus the RDP's busy time. It is therefore the one number to watch beside the CPU's, and it is not the RSP's work: that is not separable from it with this instrument. Debug builds only (`ENGINE_RSP_SPAN`, [CONFIG.md](CONFIG.md)).

Bench = T3D (`make BENCH=1 BENCH_KIND=T3D`, the demo with Tiny3D) prints a `BENCH_T3D` row per step with all three (header `BENCH_T3D_HDR`). Read `rsp_avg_ms` (the span) and `rdp_avg_ms`; their difference is the time before the first release. `rsp_start_wait_ms` is the wait at the frame's start; `rsp_rest_ms` is the span less that wait, so it still contains the RDP's time. `limit` names the highest clock, `rule` whether each is under 13.3 ms (-1 when one is not measured). The steps' CPU figures include the status sampler, which costs Tiny3D 0.16 ms a frame and the CPU path 2.7 ms: take CPU costs from the two steps without it, `19064` (CPU path) and `17064` (Tiny3D). The span's own marks cost 0.03 ms of CPU a frame (`16064` against `17064`) [console, T2].

### The cost table

The objects are the benchmark's pillar (8 sides, 32 triangles, 50 Tiny3D vertices) in its grid, 64 of them unless a row says otherwise.

**Per object, on the CPU**

| Item | CPU |
|---|---|
| CPU-path pillar (`mesh_draw()`, flat) | 213 µs, about 9 µs per drawn triangle (`19064`: 14.73 ms a frame) |
| Tiny3D pillar, rotation builder (`t3d_mat4fp_from_srt_euler()`) | 15 µs (`17064`: 1.98 ms a frame, 13 % of the CPU path's) |
| ... a scale-and-translate builder | 7.5 µs (`2064`) |
| ... a static matrix, written once | 4.4 µs (`3064`) |
| ... commands sent every frame, no recorded block | 26 µs (`4064`) |

[console, T2].

**Before the first release, on the RSP** (the first term of the rule)

| Frame | Time |
|---|---|
| Tiny3D geometry lit by the sun or unlit, enough of it to fill the first 64 KB of RDP commands (about 600 triangles drawn) | 2.3–2.7 ms, whatever follows it |
| the same with four point lights / seven lights | 5.2 / 6.3 ms: a point light costs far more per vertex than the sun |
| a frame with few triangles (a fill-heavy scene, a menu) | 0.3 ms |
| CPU-path geometry | about 5 ms for 64 pillars (`64`, `19064`) |

[console, T2]. What the RSP needs per triangle or per vertex after the release is not measured: it is hidden behind the RDP's time. In ares, where the RDP costs nothing, a sun-lit pillar triangle with its vertices takes 3.3 µs and a point light 0.72 µs per vertex against the sun's 0.08 [ares, T2].

**On the RDP**

| Item | RDP busy |
|---|---|
| a frame's fixed part (the benchmark's status line, the clears) | 0.4 ms |
| a triangle's setup, whatever its size | 2.9 µs (`10001`, `10032`: the same pixels as 2 or 2,048 triangles, 1.87 and 7.77 ms) |
| 64 pillars in the benchmark's view (2,048 triangles submitted) | 8.5 ms on either path |
| RDP anti-aliasing on those pillars | 12.7 ms (+50 %; `8064`) |

**Per screen of fill** (320 × 240 pixels written once; the slope over 1, 2 and 4 full-screen layers, `20001`–`26004`)

| Class | RDP ms per screen |
|---|---|
| 1-cycle, shaded, Z read and write | 1.80 |
| textured, 1-cycle, bilinear | 1.80 |
| textured with fog | 1.81 |
| alpha cut-out | 1.44 |
| blended, Z read only | 2.39 |
| RDP anti-aliasing | 2.48 |
| 2-cycle (a detail texture) | 2.52 |

[console, T2]. Overdraw, blending, anti-aliasing and 2-cycle effects multiply screens: count them per class. Every material class a Tiny3D model can have (two textures, vertex-alpha and vertex-colour blends, mip levels, environment maps, decals, additive, cel shading, outlines, tints), with the cost of a screen of each from the `examples/materials` tour: [MATERIALS.md](MATERIALS.md#8-costs).

**Per pass** (`model_pass_begin()` … `model_pass_end()`): the same 32 Tiny3D pillars and 32 textured CPU-path boxes in 1, 4 or 16 passes cost 8.22, 9.89 and 13.50 ms of CPU (`11032`–`13032`): 0.35 to 0.56 ms for each further pass, most of it the textures a pass makes the CPU path upload again [console, T2]. Group a frame's Tiny3D drawing into one pass, two at most; `MODEL_PASSES_PER_FRAME` (4) is a ceiling, not a target.

### The ceiling: how many pillars a path keeps at 60 FPS

| Path | At 60 FPS, 0 frames late | The next step | What runs out |
|---|---|---|---|
| CPU path | 64 (14.7 ms of CPU) | — (64 is also `INSTANCE_MAX`) | the CPU |
| Tiny3D, the sun | 96 (2.5 + 12.5 = 15.0 ms) | 128: 53 FPS (2.8 + 16.0 ms) | the sum; the RDP alone is at 12.5 ms |
| Tiny3D, four point lights, RDP anti-aliasing | under 64: 55 FPS there (5.4 + 12.6 ms) | | the sum |

[console, T2]. A step measures 240 frames; `BENCH_T3D_LONG=<param>` builds a ROM that runs one step for 30 s, the length the phase's acceptance asks for.

### The rule of thumb for 60 FPS

1. **Price the CPU**: objects by the table, about 1 ms for the engine's fixed part, your game's logic. At most 13.3 ms.
2. **Price the RDP**: screens of fill by class, 2.9 µs per triangle that reaches it (after culling), 0.4 ms fixed.
3. **Add the RSP's time before the first release**: 2.5 ms for a scene of lit Tiny3D geometry, 5 ms and more with point lights, 5 ms for a scene drawn by the CPU path. The sum of 2 and 3 at most 13.3 ms.
4. **Spend lights carefully.** The sun is nearly free; each point light lengthens the time the RDP waits. Bake what does not move into vertex colours.
5. **Check on the console**, at the 99th percentile, with the RSP page of the overlay or a benchmark step: the emulator's RDP costs nothing, so a scene the RDP limits looks fine there.

### A worked example: a small courtyard on Tiny3D

Sixty static props and twenty moving ones of 40 triangles each (3,200 triangles, about half of them facing the camera), lit by the sun, a textured ground over half the screen and fogged textured walls over about one screen with their overdraw; on the CPU path the HUD and 32 particles.

| Clock | Items | Total |
|---|---|---|
| CPU | 60 static matrices × 4.4 µs + 20 rotation builders × 15 µs = 0.6 ms; one pass; the engine's fixed part 1 ms; particles and HUD 0.6 ms [console, Phase 3 S14]; the game's logic, say 3 ms | about **5.3 ms** of 13.3 |
| RDP | 1.5 screens of textured and fogged fill × 1.8 ms = 2.7 ms; 1,600 triangles × 2.9 µs = 4.6 ms; fixed, HUD and particles about 0.9 ms | about **8.2 ms** |
| RSP before the first release | lit Tiny3D geometry | **2.5 ms** |

The sum beside the CPU is 10.7 ms of 13.3: the scene fits at 60 FPS with its margin. Its largest item is not fill but the RDP's setup of 1,600 triangles, so larger triangles are worth more than fewer pixels. A point light on the props would add up to 2.7 ms to the last row and take the margin away: bake it. On the CPU path the same props would cost 3,200 × 9 µs = 29 ms of CPU.

A scene drawn from a model's recorded blocks releases libdragon's hold early, so its third row is smaller: 0.13 to 1.63 ms in the shrine valley's eleven views (the span less the RDP's time, computed from [BENCHMARKS.md](BENCHMARKS.md) "The valley as a scene of the demo") [console, E1]. Its measured costs per view, and what culling, levels of detail and anti-aliasing changed: [LARGE_SCENES.md](LARGE_SCENES.md#7-what-the-valley-costs).

---

## 4. Switching Tiny3D on

### The build switch

```sh
libdragon make GAME=examples/t3d                 # the example: Tiny3D always on -> t3d-debug.z64
libdragon make                                   # the demo: Tiny3D on by default -> engine-debug.z64 (boots into the valley)
libdragon make T3D=0                             # the demo without it -> engine-debug-plain.z64 (boots into the Showcase)
libdragon make GAME=examples/minimal T3D=1       # a game whose default is off, with it -> minimal-debug-t3d.z64
```

The switch has three settings, and a game's `game.mk` chooses what a build without `T3D` on its command line gets:

| In the game's `game.mk` | `make` | `make T3D=1` | `make T3D=0` |
|---|---|---|---|
| nothing (`examples/minimal`, a new game) | off | on, `-t3d` | off (the same build as `make`) |
| `GAME_T3D_DEFAULT := 1` (the demo) | on | on (the same build as `make`) | off, `-plain` |
| `GAME_T3D := 1` (`examples/t3d`) | on | refused: always on | refused: no build without it |

**The rule for the names:** a build with the game's default has no suffix; one switched away from it builds beside it, `-t3d` when switched on, `-plain` when switched off (`T3D_KEEP=1`: `-t3dkeep`). `GAME_T3D_DEFAULT` is for a game that draws with Tiny3D but keeps a build without it, as the demo does: its scenes on Tiny3D are compiled only `#if ENGINE_T3D`, and its CPU-path scenes work in both. The demo's:

```make src/scenes/game.mk
GAME_T3D_DEFAULT := 1
```

It goes first in the `game.mk`, before any line that names `$(BUILD_DIR)` or `$(DEBUG_FS)`: the build folder's name depends on it, and the Makefile stops when a `GAME_DEBUG_ASSETS` file lies outside the variant's `$(DEBUG_FS)`.

A game whose code draws with Tiny3D in every build says so with `GAME_T3D`; the example's:

```make examples/t3d/game.mk
# The game draws with Tiny3D (example_scene.c): the module src/model/ and the
# library are built and linked, and Tiny3D's headers are on this game's
# include path (docs/RENDER_PATHS.md, "Switching Tiny3D on").
GAME_T3D := 1
```

What switching it on does (the Makefile, "Tiny3D"):

- `ENGINE_T3D` is 1 (0 otherwise), and the engine's module `src/model/` is compiled, into an archive (`<build>/model/libmodel.a`). Without Tiny3D it is not built, and no engine file outside it may name it except inside `#if ENGINE_T3D` (`tools/check_boundary.sh`, rule 6).
- Tiny3D's headers (`external/tiny3d/src`) are on the include path of `src/model/` and of the game's own files only. In the engine, only `src/model/model_t3d.h` includes them (rule 5); a game includes `model/model.h`.
- Tiny3D is built by `tools/t3d_build.sh` ([SETUP.md](SETUP.md#tiny3d-the-second-render-path)) and linked before libdragon. Tiny3D and the module are archives, so the linker takes what the game calls and nothing else: a game with Tiny3D on that never calls it gets the image it has without Tiny3D (CI checks it: `tools/layout_twin.py --identical` on the minimal example built both ways). Tiny3D's particle API (`tpx_*`) and its RSP program are linked only when a game calls them.
- Tiny3D's code and data are linked last in each section (`src/engine/tail.ld`), and the module reads the engine's frame state through inline readers (`engine_frame_serial_inline()` and two more), so it links no engine function a game without it does not. The engine's pinned render path and anchored data keep their places, every engine and game function its address, and every variable its D-cache colour, except a few cold libm functions that Tiny3D's references make the linker take in another order ([8](#8-limits-costs-troubleshooting), [HARDWARE.md](HARDWARE.md#cpu-caches-and-code-placement)).

**Where the builds go.** A build switched away from the game's default gets a directory and ROM of its own, so a game's builds with and without Tiny3D exist side by side: for the demo `build/debug/` and `engine-debug.z64` (Tiny3D) beside `build/debug-plain/` and `engine-debug-plain.z64` (`make T3D=0`; `-bench-plain`, `-tour-plain` and so on with the boot modes); for a game whose default is off `build/games/<name>/debug/` beside `build/games/<name>/debug-t3d/` (`make T3D=1`). A game with `GAME_T3D := 1` has no build without Tiny3D, so its directories and ROMs keep their usual names (`build/games/t3d/debug/`, `t3d-debug.z64`); `T3D=0` or `T3D=1` on its command line, or `T3D_KEEP=1`, stops with an error that says so. In any game, `T3D_KEEP=1`, `BENCH_KIND=T3D` and the demo's `VALLEY=1` need Tiny3D: with `T3D=0` they stop with an error. Switching `GAME_T3D` or `GAME_T3D_DEFAULT` in a `game.mk` rebuilds that game (the options stamp records whether Tiny3D is on, as `SND_OPUS`). Tiny3D itself builds once into `build/t3d/libt3d.a`, shared by every game and variant.

**What the demo's default costs** (2026-12-06, the tree of stage V1; the `T3D=0` build is the demo of before, its code byte for byte the same): the release ROM 944 KB with Tiny3D against 688 KB without (the valley's model and textures, Tiny3D, the module), static RAM 972 against 868 KB of the 1,024 KB budget (`tools/rom_budget.py` in CI; 980 KB with the whole module linked, `T3D_KEEP=1`), and the valley holds 296 KB of heap while it runs (the `VALLEY_META` row's `heap_scene`; 1,085 KB of heap in use after its first init at boot). In the tour's stops the valley ends at 1,181,648 B of heap in use against the Showcase's 1,155,552 B, and the tour's peak stays the Showcase's menu, 1,253,768 B (`TOUR_HEAP` rows, ares). Against the `T3D=0` build the default's pinned code and data are where they were, but the valley and the module it links moved most cold code and data (`tools/layout_twin.py` in CI: 3,028 of 3,365 symbols at another address); on the console on 2026-12-06 the demo built with Tiny3D ran Bench = All, Audio and UI (52 steps) within −0.5 to +1.2 % of the plain anchor of the same sitting ([BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · X1, M1 and H1").

**The submodule.** Tiny3D is the git submodule `external/tiny3d`, pinned by commit (`2f509c4`, v1.0.0, 2026-11-25): `git clone --recurse-submodules`, or `git submodule update --init external/tiny3d` in a checkout made without it ([SETUP.md](SETUP.md#tiny3d-the-second-render-path)). A build with Tiny3D on in a checkout without it stops with that command, and for a game whose default is on adds `make T3D=0`, the build without it. A new Tiny3D commit is taken between waves, never in a stage: the module, the example and `tools/layout_twin.py`'s report are checked against it then.

### The example: one scene, both paths

`examples/t3d/` is a game as small as the minimal example: a cube built in C and drawn by Tiny3D, spinning above the engine's floor beside a pillar the CPU path draws, models made in Blender and drawn by Tiny3D through the model API (a lantern, and a water pane with a translucent, scrolling part: [MODELS.md](MODELS.md); their files are [section 7](#7-asset-pipelines)), and a line of text.

The cube is Tiny3D vertices in uncached memory (the RSP reads them at every draw), and its commands are recorded once, in `on_init`, after `model_start()` has started Tiny3D:

```c examples/t3d/example_scene.c
    // Tiny3D starts here, outside a recorded frame; the cube's commands are
    // recorded once and replayed by every frame's draw
    if (model_start() && cube_build()) {
        rspq_block_begin();
        t3d_vert_load(cube_verts, 0, CUBE_VERTS);
        t3d_quad_draw_unindexed(0, CUBE_FACES);
        cube_block = rspq_block_end();
    }
```

Each frame draws the Tiny3D pass first, then the CPU path. In the pass: the cube with this frame's matrix, the lantern with its own, the opaque parts of a row of lanterns from an instance table, the gate (its collider parts hidden), and the opaque parts of the scene's model objects ([MODELS.md](MODELS.md)). Then the CPU path: the floor, a ramp the example builds from a height field, and the shadows of every caster on the ground under it, the models' among them ([MODELS.md](MODELS.md#15-shadows-of-models)); the row's translucent parts follow in `on_post_draw`, after every opaque surface:

```c examples/t3d/example_scene.c
static void example_draw(Scene *scene) {
    // Tiny3D first: the scene's camera and light (its sun, its point lights
    // and its fog bridged)
    if (model_pass_begin(scene_view_camera(), scene_view_light())) {
        // The cube's matrix changes every frame, so it comes from this frame's
        // slots: the RSP reads it when it runs the draw, frames later
        T3DMat4FP *m = cube_block ? model_frame_matrix() : NULL;
        if (m) {
            const float scale[3] = {CUBE_SIZE / CUBE_HALF, CUBE_SIZE / CUBE_HALF, CUBE_SIZE / CUBE_HALF};
            const float rot[3]   = {spin * 0.5f, spin, 0.0f};
            const float pos[3]   = {70.0f, FLOOR_Y + 120.0f, 0.0f};
            t3d_mat4fp_from_srt_euler(m, scale, rot, pos);
            t3d_matrix_push(m);
            rspq_block_run(cube_block);
            t3d_matrix_pop(1);
        }
        example_models_draw();          // the lantern, the row's opaque parts
        example_world_draw();           // the gate (its collider parts hidden)
        model_draw_objects(scene);      // the opaque parts of the scene's model objects
        example_check_draw();           // debug builds: the self-check's drawing
        model_pass_end();
    }
    // Then the CPU path: the floor and the ramp, the shadows on them (after
    // the ground they lie on, before the CPU path's objects), and after
    // on_draw the scene's objects (the pillar, the ball, then the pane's
    // water: translucent, after everything opaque)
    PROF_BEGIN(PROF_FLOOR);             // the Profile page's floor_us
    floor_draw(scene_view_camera(), scene_view_light());
    PROF_END(PROF_FLOOR);
    example_world_ground();             // the ramp
    example_world_shadows(scene);       // every caster on the ground under it
    example_check_shadows();            // debug builds: the shadows' costs
}
```

And everything the frames still queued may read goes back to the heap after them:

```c examples/t3d/example_scene.c
    // Frames still queued run the block and read the vertices: both go back
    // to the heap once the RDP is past them, then the models and the
    // module's frame matrices
    if (cube_block) engine_call_after_rdp(free_block, cube_block);
    if (cube_verts) engine_call_after_rdp(free_verts, cube_verts);
    cube_block = NULL;
    cube_verts = NULL;
    example_world_free(scene);
    example_models_free();
    model_release();
```

Build and run it: `libdragon make GAME=examples/t3d` → `t3d-debug.z64` (`BUILD=release` → `t3d.z64`). The debug build logs a `T3D_EXAMPLE,row,...` row every 10 seconds (frame rate, frames shown late, the module's matrices, passes, heap, and what the models submitted); `libdragon make GAME=examples/t3d TOUR=1` → `t3d-debug-tour.z64` checks itself unattended: a picture of the screen to the PC (SC64), the model API's checks ([MODELS.md](MODELS.md#2-a-whole-example)), the shadows and colliders of models (T5b: `T3D_SHADOW_GROUND`, `T3D_PROXY`, `T3D_SHADOW_COST`, `T3D_GATE`, `T3D_QUERY`, `T3D_MOVER` rows, three pictures), two Reset Soaks (`SOAK,...,delta=`), 300 frames with the RDP validator on in the shadows' view (a third of them with the fog, a third with a point light and projected shadows), and `T3D_EXAMPLE,END`. The Start menu's View option (Overview, Shadows, Gate) and Shadows option (Blob, Projected, Off) show the same by hand. On the console (T4, 2026-12-05): 60 FPS, ten loads and frees and both soaks `delta=0`, no validator error with the scene as it is, with the fog or with the point light ([BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · T4").

### The module's API (`src/model/model.h`)

| Call | Where | What it does |
|---|---|---|
| `bool model_start(void)` | `on_init` (update code) | Starts Tiny3D once for the run, and allocates this scene's matrix ring and camera matrices. False while a frame records if Tiny3D has never started (it cannot start then), or when the heap is out (what was allocated goes back at once; the next try is in the next frame); each logged once |
| `bool model_pass_begin(const Camera *cam, const LightConfig *light)` | `on_draw`, first | Sets the whole RDP mode (1-cycle, Z read and write, perspective-correct, bilinear) and the SHADE combiner; attaches the camera (`cam`'s view and projection copied, depth scaled to its near and far planes); sets the lights (`light`'s ambient, sun and point lights; `NULL`: unlit, the vertex colours as they are) and the scene's fog; sets Tiny3D's draw flags (shaded, Z, back faces culled) and, through Tiny3D's viewport, the scissor to the whole screen. `model_pass_begin_ex()` takes options ([MODELS.md](MODELS.md#5-the-pass-and-its-options)). False: draw nothing, and do not call `model_pass_end()`. A pass left open is ended here (or at the next frame's first module call), logged once |
| `void model_pass_end(void)` | after the pass's draws | Tiny3D's triangle sync, then `tmem_invalidate()` |
| `T3DMat4FP *model_frame_matrix(void)` | update or draw code of the frame that draws it (or of the frame before) | A 64-byte matrix slot of this frame (uncached, 16-byte aligned); NULL when the frame has used `MODEL_FRAME_MATRICES`, or when the ring cannot be allocated (each logged once). `model_frame_matrices(n)`: `n` consecutive slots, or NULL and none taken |
| `void model_release(void)` | `on_cleanup` | The ring and the camera's matrices back to the heap after the RDP (`engine_call_after_rdp()`); Tiny3D and the module's viewport struct stay (Tiny3D keeps a pointer to it) |
| `void model_stats(ModelStats *out)` | anywhere | Whether Tiny3D runs, the module's heap, the matrices and passes of this frame and the frame before (`_last`: read those in update code), the most matrices a frame has taken, the refusals, the passes left open, what the models submitted |

Models (`model_load()`, `model_draw()`, scene objects and the rest of the model API) are [MODELS.md](MODELS.md)'s.

Between `model_pass_begin()` and `model_pass_end()` a game calls Tiny3D directly: `t3d_matrix_push()` / `t3d_matrix_set()` with a matrix, `rspq_block_run()` of a recorded block or `t3d_vert_load()` and `t3d_tri_draw()` (Tiny3D's [documentation](https://github.com/HailToDodongo/tiny3d)), and `t3d_state_set_drawflags()` for another cull mode (the module sets shaded, Z and the pass's cull option, back faces by default, at every pass and after every model). **Tiny3D draws from 70 vertices at a time:** `t3d_vert_load()` takes 1 to 70 (`T3D_VERTEX_CACHE_SIZE`), so geometry built in C with more vertices is drawn in several loads, each followed by the triangles that use it (Tiny3D's model files, T3/T4, are cut that way by its importer).

Outside a pass (update code, or draw code before or after it), a game records blocks (update code only) and calls Tiny3D's functions that write nothing into the frame and read no camera: vertex packing (`t3d_vert_pack_normal()`, `t3d_vertbuffer_*()`) and the matrix builders (`t3d_mat4fp_from_srt_euler()` and the like). Commands (`t3d_matrix_*`, `t3d_vert_load()`, `t3d_tri_*`, `t3d_state_*`) and anything that reads the attached camera (`t3d_light_*`, `t3d_fog_*`, `t3d_viewport_*`) belong inside a pass: outside one they land among the CPU path's commands with the last pass's camera and lights.

### The frame, and why the pass ends with `tmem_invalidate()`

A frame draws in this order: the sky (or the background colour) and the Z clear, both in `scene_draw()`; **the Tiny3D pass**, at the start of `on_draw`; the CPU path (the floor and the table in `on_draw`, then the scene's objects); the colour grade; the HUD and text in `on_post_draw`. Tiny3D after the Z clear, so its depth counts; before the CPU path, so the CPU path's own RDP mode is set after it (every CPU-path draw sets its mode).

The CPU path loads textures through the TMEM owner (`render/tmem.h`), which remembers what TMEM holds so that a texture already there is not uploaded again. Tiny3D loads TMEM itself, behind the owner's back. Without `tmem_invalidate()` the owner would still believe its last texture is resident, and the next CPU-path draw of that texture would show Tiny3D's texels: the spike saw a crate drawn after the Tiny3D pass take the model's stone texture [console, T0]. `model_pass_end()` calls it; that is why a frame groups its Tiny3D drawing into one pass (or a few: one for the scenery, one for an instance table) rather than one pass per object.

### Per-frame matrices: the ring

Tiny3D's `t3d_matrix_set()` and `t3d_matrix_push()` record a matrix's **address**; the RSP reads the 64 bytes when it runs the command, frames after the CPU wrote them (the engine's frame queue hands the RSP a whole frame at its end, and up to two frames are in flight). A matrix rewritten each frame in one place is read by an earlier frame with the next frame's values: T0's test drew the last of 256 objects with another frame's matrix in every frame [console, T0]. So a matrix that changes comes from `model_frame_matrix()`, which hands out a fresh slot of a ring:

- The ring holds `MODEL_RING_DEPTH` frames of `MODEL_FRAME_MATRICES` slots (3 × 128 × 64 bytes = 24 KB by default). A frame takes its slots from one segment; the segment comes back `MODEL_RING_DEPTH` frames later.
- **The rule:** a frame's matrices are read up to `ENGINE_FB_COUNT` − 1 frames after it starts (libdragon hands out a framebuffer for frame F + 2 only once F is on the screen), plus the frames a game writes ahead. `MODEL_RING_DEPTH` is `ENGINE_FB_COUNT` (3): matrices written in the frame that draws them, or one frame early (in the previous frame's draw), are safe. A game that prepares matrices two frames ahead sets `MODEL_RING_DEPTH` one higher.
- The module tells frames apart by the frames the engine had submitted when the frame began and by its framebuffer, so update and draw code of one frame share a segment, with the frame queue on or off. A frame in which nothing asks for a matrix costs nothing.
- **A loop takes its matrices in one call**, `model_frame_matrices(n)`: `n` consecutive slots, or NULL and none when fewer are left. Called once per object, `model_frame_matrix()` runs the module's ring code between two of the loop's draws, and where the linker has put that code on the I-cache lines of libdragon's `rspq_block_run()` or of Tiny3D's matrix builder each object pays for both again: 3 to 8 µs per object, 64 pillars 1.99 → 2.46 ms of CPU [console, T4]. The module's code is not pinned, so whether a build is hit changes with every link; the one call is the same cost in every build.
- A matrix that never changes (a static prop) needs no slot: keep it in memory of your own (`malloc_uncached()`), written once, for as long as frames may draw with it, and free it with `engine_call_after_rdp()`. That is also the cheapest object (4 µs [console, T0]).
- The camera's two matrices are buffered the same way, `MODEL_RING_DEPTH` × `MODEL_PASSES_PER_FRAME` deep: at most four passes a frame by default.

### Rules the frame queue sets

The engine records each frame into an rspq queue and submits it at the end ([ENGINE.md](ENGINE.md)); while it records, libdragon refuses calls that register RSP code or build blocks.

- **Tiny3D starts outside a recorded frame.** `t3d_init()` registers Tiny3D's RSP overlay. The module starts it at its first call made outside one (`model_start()` in `on_init` is the place), so a game or scene that never calls the module allocates nothing and runs no Tiny3D code. A first call from draw code cannot start it: the pass returns false and the log says to call `model_start()` in `on_init`.
- **Record blocks in update code, replay them in draw code.** `rspq_block_begin()` asserts while a frame records; `rspq_block_run()` is allowed.
- **Free through `engine_call_after_rdp()`** what queued frames may still read: blocks, vertices, matrices of your own (the example's cleanup above). Never `rspq_wait()` while a frame records.
- **Tiny3D is never destroyed:** `t3d_destroy()` would unregister the overlay that frames still in the queue call. The module keeps it for the run (its matrix stack in the heap), and its viewport struct too: Tiny3D keeps a pointer to the viewport it last attached.

### Limits and options

| Name | Default | What it sets |
|---|---|---|
| `T3D` | the game's default | make's command line: `1` Tiny3D on, `0` off for this build; a build switched away from the game's default has its own build directory and ROM (`-t3d` on, `-plain` off) |
| `GAME_T3D` | `0` | `1` in a game's `game.mk`: the game draws with Tiny3D, always on |
| `GAME_T3D_DEFAULT` | `0` | `1` in a game's `game.mk` (first in it): Tiny3D on unless the command line says `T3D=0`, which builds the game without it (`-plain`). The demo's: it boots into the valley, drawn with Tiny3D, and its `T3D=0` build into the Showcase |
| `T3D_KEEP` | `0` | `1` in a build with Tiny3D on (the demo's default, or `T3D=1`): the module's functions linked though nothing calls them (`-t3dkeep`; `T3D_KEEP_SYMBOLS` in the Makefile, checked against the module's public headers in CI): a measurement build, the twin `tools/layout_twin.py` and the console compare. Not for a `GAME_T3D` game, which links what it calls |
| `MODEL_FRAME_MATRICES` | `128` | matrix slots per frame (64 bytes each, `MODEL_RING_DEPTH` frames of them) |
| `MODEL_RING_DEPTH` | `ENGINE_FB_COUNT` (3) | frames of matrix slots; at least `ENGINE_FB_COUNT` − 1 |
| `MODEL_PASSES_PER_FRAME` | `4` | `model_pass_begin()` calls per frame |
| `MODEL_MATRIX_STACK` | `8` | levels of Tiny3D's matrix stack (`t3d_matrix_push()`), 64 bytes each |
| `MODEL_MAX_MATERIALS` | `64` | materials of one model (at most 254); a model with more is refused at load ([MODELS.md](MODELS.md#18-limits)) |
| `MODEL_POINT_SIZE_PER_RADIUS` | `0.65f` | the point-light bridge's falloff, in `model_calc.h` ([MODELS.md](MODELS.md#7-the-light-bridge)) |
| `MODEL_LOD_DEFAULT_RATIO`, `MODEL_LOD_DEFAULT_HYSTERESIS` | `8.0f`, `0.1f` | a scenery's and an instance table's levels of detail: level 1 from this many radii, the switches' hysteresis, in `model_select.h` ([MODELS.md](MODELS.md#12-scenery-one-large-model-drawn-by-part)) |
| `MODEL_INSTANCES_DEFAULT_CAPACITY`, `MODEL_INSTANCES_DEFAULT_KINDS` | `64`, `4` | an instance table made from `MODEL_INSTANCES_DEF()` without them, in `model_instances.h` ([MODELS.md](MODELS.md#13-instance-tables-many-copies-of-small-models)) |

The `MODEL_*` limits are `#ifndef` defines in `src/model/model.h`: override them with `-D` in `CFLAGS` (a game's `game.mk`) and a clean build ([CONFIG.md](CONFIG.md#how-to-change-a-limit)). The module refuses past them and logs which limit it was, once.

---

## 5. Mixing the paths in one scene

A scene draws with both paths in one frame. What decides where each draw goes is the frame's order, the depth buffer both paths share, TMEM and the RDP mode, and what libdragon forbids while a frame records.

**The frame's order** (`scene_draw()`):

| Step | Where | What |
|---|---|---|
| 1 | `scene_draw()` | the sky (or the background colour), then the Z clear (`engine_clear_z()`) |
| 2 | `on_draw`, first | **the Tiny3D pass**: everything opaque Tiny3D draws (`model_draw()`, `model_draw_objects()`, blocks of your own) |
| 3 | `on_draw`, after the pass | the CPU path's opaque drawing: the floor and any other ground (a terrain mesh), then the shadows, the models' among them: a model's shadow is drawn by the CPU path from its box (a blob) or its proxy mesh (projected), after the ground it lies on, depth-tested against the Tiny3D models drawn before it ([MODELS.md](MODELS.md#15-shadows-of-models); on ground other than the floor, [LIGHTING.md](LIGHTING.md#shadows-on-other-ground)); then instance tables |
| 4 | after `on_draw` | the scene's objects: the opaque ones in array order, then those flagged `SCENE_OBJ_TRANSLUCENT` (or with a translucent mesh) back to front; a model object's `on_draw` draws its translucent parts here in a pass of its own ([MODELS.md](MODELS.md#10-scene-objects)) |
| 5 | `scene_draw()` | the colour grade |
| 6 | `on_post_draw` | anything translucent that must come after every object (a pass of your own with `model_draw_translucent()`, the grade drawn by the scene then: `grade_set_deferred()`), particles, then the HUD and menus |

**Group by path.** Each pass sets the whole RDP mode and ends by invalidating the TMEM owner, so the CPU path uploads its next texture again: one pass for the scene's opaque Tiny3D drawing, and as few more as translucent parts need ([3](#3-budgeting-a-frame-on-three-clocks): 0.35 to 0.56 ms of CPU per further pass [console, T2]).

**Depth.** Both paths write and test the one Z-buffer with the same depth scale (the pass copies the camera's projection and its near and far planes), so opaque objects of either path hide each other correctly in any order. Translucent parts write no Z on either path: draw them after every opaque surface of the frame, whichever path drew it, or what is drawn behind them later covers them (a Tiny3D translucent part drawn in the opaque pass vanishes over the CPU path's floor).

**TMEM and the RDP mode.** Tiny3D loads TMEM behind the CPU path's TMEM owner: `model_pass_end()` resets the owner ([4](#the-frame-and-why-the-pass-ends-with-tmem_invalidate)). Inside a pass, a model's draw restores after it the pass's RDP mode with its combiner (through rdpq's mode stack), Tiny3D's draw flags and its vertex effect ([MODELS.md](MODELS.md#4-drawing)), so models and your own Tiny3D blocks draw in any order. It does not restore the prim, env, blend and fog colours, which are not on the mode stack (a model's materials set the first three; a cut-out's alpha compare writes the blend colour), nor the tiles: a block of your own drawn after a model sets the colours its combiner reads. The CPU path sets its own mode at every draw.

**Lifetimes and the frame queue.** Start Tiny3D, load models and record blocks in update code (`on_init`): libdragon refuses all three while a frame records, and `model_load()` refuses then. Draw in draw code. Free with `model_free()`, `model_matrix_free()` and `engine_call_after_rdp()` for blocks of your own: frames still queued draw them. A matrix that changes every frame comes from the ring ([4](#per-frame-matrices-the-ring)); a static one from `model_matrix_alloc()`. `model_release()` last in `on_cleanup`.

**What not to do while a frame records:** `model_start()` for the first time, `model_load()`, `rspq_block_begin()`, `rspq_wait()`, freeing anything a queued frame may read, `rdpq_detach()` / `rdpq_fence()` / `rdpq_sync_full()` without the engine's wait (`engine_detach()`, D48).

---

## 6. Matching the look

A Tiny3D object and a CPU-path object side by side match when the bridges carry the scene's state to Tiny3D and the content is made for both lighting models. Details and measurements: [MODELS.md](MODELS.md) sections 5 to 7.

| | CPU path | Tiny3D through the module | To match |
|---|---|---|---|
| **Camera** | the scene's | the same matrices, depth scaled to the same near and far | nothing to do: the same pixels, the same depth [console, T0] |
| **Sun and ambient** | Blinn-Phong: diffuse per face group (flat) or per vertex (smooth) and a specular highlight; `sun_color` × `sun_intensity` unclamped (intensity 0 to 2) | diffuse per vertex, no highlight; normals packed to 5 and 6 bits per component (up to 3 % off); the sun's colour × intensity clamped to 1 per channel, so a sun brighter than that lights Tiny3D surfaces less, by up to the intensity | smooth CPU-path materials without specular look closest; keep `sun_color` × `sun_intensity` at most 1 per channel in a scene drawn on both paths |
| **Point lights** | (1 − (d/r)²)², nothing beyond r | min(1, (s/2d)²) with s = 0.65 r: brighter within 0.38 r, darker from there to 0.75 r, a tail beyond r (11 % at r) [ares, T4]; position clamped to ±8,191 units from the camera per view axis, size to 4,096 (a radius of about 6,300) | radii that cover what they should; bake static lights and distant ones |
| **Fog** | linear in view depth, per vertex | the same ramp from the same range, per vertex; the same fraction at the same depth to the framebuffer's 5-bit steps [ares, T4] | nothing to do; a material that uses vertex alpha gets the fog amount there (draw it with `.fog = false`) |
| **Baked light** | vertex colours lit by the scene | `NULL` as the light: the vertex colours as authored | draw baked scenery in its own unlit pass |
| **Dithering, anti-aliasing** | off | off by default; `MODEL_DITHER_SQUARE`, `MODEL_AA_STANDARD` on request | keep both paths alike, or dither Tiny3D's smooth gradients and turn the VI's de-dither on ([DISPLAY.md](DISPLAY.md)) |
| **Near plane** | triangles behind it rejected | clipped, depth clamped | keep geometry from crossing the near plane where the paths meet |

Pictures of the same scene with fog and with a point light on both paths, from the example's tour in ares (`make GAME=examples/t3d TOUR=1`: the `T3D_BRIDGE` steps): [MODELS.md](MODELS.md) sections 6 and 7. Console pictures replace them after T4's sitting.

---

## 7. Asset pipelines

Each path has its own pipeline from Blender, and an object's path decides which one it goes through: a CPU-path mesh cannot be drawn by Tiny3D, nor a Tiny3D model by the CPU path. Both start in Blender, both commit their exported source, both are checked and built by `make` without Blender, and in both a texture is an ordinary sprite of the game (`<assets>/<name>.png` and its `.mksprite` sidecar, [TEXTURES.md](TEXTURES.md#formats)).

| | CPU path: JSON → `.mesh` | Tiny3D: Fast64 → `.glb` → `.t3dm` |
|---|---|---|
| **Guide** | [BLENDER_MCP.md](BLENDER_MCP.md#runtime-meshes), [MESH_SYSTEM.md](MESH_SYSTEM.md#runtime-meshes-phase-3-s4) | [ASSET_PIPELINE.md](ASSET_PIPELINE.md), [BLENDER_SETUP.md](BLENDER_SETUP.md) |
| **Materials in Blender** | Principled BSDF: base colour, an image texture, backface culling; custom properties for cut-out and culling | Fast64's F3D materials (the RDP's combiner, render mode and tiles), set up by the template `assets/blender/model_template.py` |
| **Export** | `tools/blender_mesh_export.py` (JSON mode) → `<assets>/meshes/<name>.json` | `tools/blender_model_export.py` → `<assets>/models/<name>.glb` (glTF binary with Fast64's custom properties) |
| **Build** | `tools/mesh_build.py` (the rules, the group split) → `rom:/meshes/<name>.mesh` (MSH1), every build | `tools/model_check.py` (the rules, the budget), Tiny3D's `gltf_to_t3d`, the check again → `rom:/models/<name>.t3dm`, builds with Tiny3D on only |
| **Load and draw** | `mesh_load()`, then a scene object, an instance table or `mesh_draw()` | `model_load()`, then `model_draw()` in the module's pass or a scene object ([ASSET_PIPELINE.md](ASSET_PIPELINE.md#9-drawing-a-model), [MODELS.md](MODELS.md)) |
| **Units** | Blender's, in the object's own space (its location, rotation and scale left out), sized by the scene object's `scale` | 64 engine units per Blender unit (`MODEL_SCALE`), the object's whole transform baked in around Blender's world origin, drawn at scale 1. The same object matches across the paths with its rotation and scale applied in Blender, a CPU-path scale of 64, and the CPU-path object placed at its location × 64 ([ASSET_PIPELINE.md](ASSET_PIPELINE.md#3-units-and-axes)) |
| **Size of one file** | 512 vertices, 341 triangles, 8 materials, 16 groups (split to 32 vertices each); best under ~3 KB of geometry | any number of objects and materials; 16-bit positions (±512 Blender units at the default scale); the importer splits into 70-vertex loads; a budget per game |
| **Shading** | flat or smooth per material, Blinn-Phong with a highlight | per vertex, diffuse, the vertex colours (`Col`) multiplied by the light (or unlit, baked) |
| **Textures** | one per material, clamped, any size within TMEM; repeat, scroll, detail and mip levels from C or the file (S11b) | one or two per material from Fast64's tile settings (repeat, mirror, clamp, shift); two only both non-CI, or one CI file in both slots; mip levels from the sidecar, one texture alone; within TMEM |
| **Transparency** | translucent groups drawn back to front by the engine, decals, cut-out | cut-out, decal; translucent materials blended without Z writes by `model_draw_translucent()` after everything opaque (T4), back to front within a scenery or an instance table (T5a) |
| **Levels of detail, shadows, colliders** | LOD chains, blob and projected shadows | levels of detail as `<name>_lod1` .. `_lod3` objects in one model (a scenery) or as `<name>_lod1.t3dm` .. files (a LOD chain) (T5a); shadows and colliders none yet (T5b) |
| **Animation** | none (sprite sheets for billboards and particles) | none until Phase 5 (skinned meshes and animations are refused) |

**Which one:** the path decides ([2](#2-which-path-for-which-object)). Props that need the CPU path's highlight, projected shadows or LOD chains are `.mesh` files; scenery and many or large objects drawn by Tiny3D are `.t3dm` models. The same Blender scene may feed both (one `.blend`, two exports), at the matching scale.

---

## 8. Limits, costs, troubleshooting

*To come with T5, with a last pass at E3.* What T1 knows:

- **What linking Tiny3D moves** [link, T1] (`tools/layout_twin.py` against the twin without it; CI runs it on the demo's debug and release twins):
  - Nothing pinned, no anchor, the hot map equal; every engine, game and libdragon function at its address.
  - Every section after `.text` starts one or more whole 8 KB steps later (Tiny3D's code ends `.text`, its data ends each data section), so each of its variables keeps its D-cache colour.
  - **Library members in another order** (the one move of code): Tiny3D's references to libm (`roundf`, `acosf`, `tanf`) make the linker extract libm's members in another order, and members the game links anyway land in other places. In the demo two members are taken earlier: `libm_a-sf_nan.o` (`nanf`, 8 bytes) and `libm_a-ef_sqrt.o` (`__ieee754_sqrtf`, 400 bytes, and its two small-data constants `tiny` and `one`); the 21 libm functions between their old and their new places (`powf`, `roundf`, `sinf`, `atanf`, `logf` ... and their kernels) move 8 or 408 bytes. All are cold (called per frame at most, never per triangle: the pinned `floorf` and `floor` are in the hot block). `tools/layout_twin.py` lists them on a line of their own, "library members in another order", so that a move of another kind is not hidden among them. The console's twin decides whether they matter.
  - The sections' marks (`__CTOR_LIST__`, the TLS and `.eh_frame` marks, `__rom_end`) follow their sections.
  - The module reads the engine's frame state (`engine_frame_serial()`, `engine_frame_recording()`, `engine_framebuffer()`) through inline readers over exported state (`frame_queue.h`, `engine.h`): through the functions it would link them into a game that never calls them, and every function after them would move (32 bytes for the first, in the demo).
- **The module's heap per scene** is 26,128 bytes [ares, T1] (24 KB of it the ring): lower `MODEL_FRAME_MATRICES` for a scene with few moving objects. On a scene reset the old ring is freed a frame or two after the new one is allocated, so for that moment both exist (the example's ten resets leave 0 bytes behind).
- **Tiny3D's asserts stay on in release builds** [link, T1]: upstream compiles the library without `NDEBUG`, and `tools/t3d_build.sh` builds it as upstream does. In the demo's release build with Tiny3D linked their strings take 577 bytes of read-only data (507 of messages, 70 of function names); the checks' instructions were not measured. libdragon's assert handler is linked into every build already.
- **What a pass sets, and what it leaves** (known limit, T4): every pass sets the RDP mode and combiner, the camera, the scissor (to the whole screen, Tiny3D's viewport attach), the ambient, sun and point lights and the light count, Tiny3D's fog (on or off, its range; the RDP's fog colour when on), and the draw flags; every model draw sets the vertex effect back to none after a material or a scroll set one ([MODELS.md](MODELS.md#4-drawing)). Nothing sets back Tiny3D's lighting mode, cull inversion, alpha-to-tile, depth offset, exposure or segment table (the module never changes them), the vertex effect a block of the game's own sets, or the prim, env and blend colours: a block of the game's own that changes one of them leaves it for every later draw and pass.
- **One Tiny3D build for all** (known limit): `build/t3d/` and `external/tiny3d/build/` are shared by every game and variant of a checkout, with no lock: two builds of one checkout that start Tiny3D's build at once (two `make` runs side by side) may race. Build Tiny3D once first (`tools/t3d_build.sh lib`), or run one build at a time.
- **A pass left open** (no `model_pass_end()`): the module ends it at the next `model_pass_begin()` or at the next frame's first call, resets the TMEM owner and logs once (`model_stats()` counts them); what the CPU path drew after it in that frame may already have shown Tiny3D's texels.
- **A Tiny3D draw shows nothing:** was `model_start()` called in `on_init`, and did `model_pass_begin()` return true? `model_stats()` counts refusals; the log names the first of each kind.
- **Pillars at two heights, objects jumping between frames:** a matrix rewritten in place each frame (take it from `model_frame_matrix()`), or written two frames ahead (raise `MODEL_RING_DEPTH`).
- **A CPU-path texture shows Tiny3D's texels:** Tiny3D drawing outside a `model_pass_begin()` / `model_pass_end()` pair.
- **The FPU traps in `t3d_viewport_set_projection_matrix()`:** that call on a viewport with no view matrix divides 0 by 0; the module writes the projection first and then the view, never that call.

# Render Paths: the CPU Path and Tiny3D

The engine draws 3-D geometry in two ways. The **CPU path** (`src/render/`, always built) transforms and lights vertices on the VR4300 and hands triangles to the RDP; it is what every scene of the demo uses. **Tiny3D** ([HailToDodongo/tiny3d](https://github.com/HailToDodongo/tiny3d), MIT: a ROM built with it carries its notice, [THIRD_PARTY.md](THIRD_PARTY.md)) moves transform, lighting and triangle setup to the RSP; it is an optional second path that a game switches on at build time, and a scene may draw with both in one frame. This guide says what each costs, when to use which and how. It is written stage by stage through Phase 4 ([ROADMAP_v2.md](ROADMAP_v2.md) §8): the sections marked *to come* name the stage that writes them.

**Status (Phase 4 T1, T3):** the build switch, the engine module `src/model/` (a pass of Tiny3D drawing inside the engine's frame, the camera and the sun bridged, per-frame matrices) and the example game `examples/t3d/` (T1); models from Blender built into Tiny3D's model files (`.t3dm`) by the asset pipeline, [section 7](#7-asset-pipelines) (T3). Loading a model through the module comes with T4; until then a game loads it with Tiny3D's own calls (the example's lantern). The module's API is **provisional until T4**.

**Contents:** [1. The two paths in one table](#1-the-two-paths-in-one-table) · [2. Which path for which object](#2-which-path-for-which-object) · [3. Budgeting a frame on three clocks](#3-budgeting-a-frame-on-three-clocks) · [4. Switching Tiny3D on](#4-switching-tiny3d-on) · [5. Mixing the paths in one scene](#5-mixing-the-paths-in-one-scene) · [6. Matching the look](#6-matching-the-look) · [7. Asset pipelines](#7-asset-pipelines) · [8. Limits, costs, troubleshooting](#8-limits-costs-troubleshooting)

---

## 1. The two paths in one table

Each figure says where it comes from:
- **[console, T0]**: the Tiny3D spike on the Analogue 3D (3Dos 1.7.0 with the Unleashed+ overclock, debug builds; [BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · T0"): 64 pillars of 32 triangles in a grid, 240 measured frames, both paths at 60 FPS.
- **[link, T1]**: read from this stage's linker output, the same on any machine.
- **[ares, T1]**: measured in ares in this stage; the console sitting of T1 has not run yet.
- ***T2***: to be measured (T2's cost table).

| | CPU path (`src/render/`) | Tiny3D (`src/model/` + Tiny3D) |
|---|---|---|
| **Built** | always | only with `make T3D=1` or `GAME_T3D := 1` in a game's `game.mk` ([4](#4-switching-tiny3d-on)) |
| **Transform, lighting, culling, triangle setup** | the CPU: a vertex cache per face group, lighting per face group or per vertex, back faces culled on the CPU, `rdpq_triangle()` | the RSP (Tiny3D's microcode): the CPU writes one command per object, a matrix and a block replay |
| **Rasterising** | the RDP | the RDP, the same fill cost |
| **Lighting** | Blinn-Phong: ambient, the sun, up to 4 point lights, a specular highlight; flat per face group or smooth per vertex, per material | diffuse only, per vertex: an ambient colour and up to 7 directional or point lights. T1 bridges the ambient and the sun; point lights and fog: T4 |
| **Geometry** | `Mesh`: built in C (`mesh_build.c`) or JSON → `.mesh` from Blender ([MESH_SYSTEM.md](MESH_SYSTEM.md)) | built in C as Tiny3D vertices (`T3DVertPacked`, 16-bit positions) and recorded in rspq blocks, or Fast64 → `.glb` → `.t3dm` from Blender ([7](#7-asset-pipelines)) |
| **CPU, 64 pillars** [console, T0] | **14.59 ms** a frame (the pass 13.65 ms): 213 µs per pillar, about 9 µs per drawn triangle | **1.96 ms** a frame (the pass 1.08 ms): 17 µs per object with Tiny3D's rotation-matrix builder, 9 µs with scale and translation only, 4 µs with a matrix that never changes, 25 µs without a recorded block |
| **RDP, 64 pillars** [console, T0] | 8.38 ms busy | 8.36 ms busy |
| **The limit of a scene** [console, T0] | the CPU: 64 pillars need 14.6 of the frame's 16.7 ms | the RDP: 128 pillars keep it busy 15.8 ms and drop to 53.5 FPS with 3 ms of CPU; RDP anti-aliasing costs +50 % RDP time |
| **RSP time** | the triangles' commands | transform and lighting: *T2* |
| **Frame queue** [console, T0] | about 100 bytes per drawn triangle | about 16 bytes per object (a block replay) |
| **Static RAM** [link, T1] | in every build | 0 when Tiny3D is on and never called. With the module and Tiny3D's core linked, the demo's release build: +32 KB (868 → 900 of the 1,024 KB budget): code 6.6 KB, Tiny3D's two RSP programs and data 14.0 KB, and 11.6 KB of pads that keep the later sections on their cache colours; ROM +16 KB |
| **Heap** [ares, T1] | per mesh, per texture | the module: 26,128 bytes per scene that draws with it (the matrix ring 24,576, the camera's matrices 1,536, the allocator's headers), freed when the scene ends; 992 bytes for the run (Tiny3D's matrix stack, 512, and the module's viewport struct, 464, with the allocator's headers) |
| **Your game's CPU and RDP time with Tiny3D** | — | to be measured on the console: the T1 sitting measures only that linking Tiny3D leaves the CPU path's time alone; T2 the costs |
| **Shadows** | blob and projected, from the mesh | none yet: *T5b* (from a model's bounds, or a proxy `.mesh`) |
| **Translucency, draw order** | per material, back to front by the engine | the Z-buffer; translucent parts: *T5a* |
| **Near plane** | triangles behind w < 1 are rejected | Tiny3D clips at the near plane, with clamped depth: where the paths meet, *T4* shows the difference |

Both paths share the Z-buffer and agree on it [console, T0]: a pillar drawn by each covers the same pixels (1,730 shared, 0 and 2 single in T0's test), with depth within 40 of 2^18 units at a distance of 450. Coplanar surfaces from the two paths z-fight.

---

## 2. Which path for which object

*To come with T5* (a decision guide by kind of object: a small game; props that need flat shading, specular or projected shadows; many instances; large static scenery; translucent objects; sprites and particles).

Until then: the CPU path is the default and the only path for everything `src/render/` draws (meshes with specular, projected shadows, the floor, billboards, particles, the sky). Tiny3D pays off where the CPU is the limit: many objects or many triangles, lit per vertex without a highlight.

---

## 3. Budgeting a frame on three clocks

A frame is made by three processors, each with its own clock, and at 60 FPS each has 16.7 ms:

- **the CPU**: your game's logic and the engine's, and on the CPU path every vertex and triangle; on Tiny3D one matrix and one command per object;
- **the RSP**: on Tiny3D every vertex's transform and lighting and every triangle's setup; on the CPU path each triangle's setup (`rdpq_triangle()` hands its vertices to the RSP); always the audio mixer;
- **the RDP**: every pixel, on either path, at a cost set by its fill class (textured, fogged, blended ...).

**How they share a frame.** The CPU runs ahead: it records frame N + 2 while the RSP and the RDP work on earlier frames (the frame queue, [ENGINE.md](ENGINE.md)). The RSP and the RDP do not simply overlap, because of two things libdragon does:

- **Every scene frame starts with a fence.** `scene_draw()` clears the Z-buffer with `rdpq_clear_z()`, whose RSP path begins with `rdpq_fence()`: a SYNC_FULL, which waits until the RDP has finished the previous frame's SYNC_FULL, then a wait until the RDP goes idle (so the frame's background clear is drawn too). The RSP starts nothing of frame N + 1 while the RDP still draws frame N.
- **After a SYNC_FULL the RSP holds its RDP commands back** (the fence's included): it keeps writing them into the RDP's 64 KB buffer but hands none to the RDP until that buffer is full (or a block with RDP commands of its own runs), or the next SYNC_FULL, the frame's last command.

So within a frame the RSP works alone until its first release (the first 64 KB of RDP commands, a few hundred triangles), and only then do the RSP and the RDP work at the same time. A frame whose RDP commands fit one buffer reaches the RDP only when the RSP has finished it: **its frame time is about the RSP's time plus the RDP's, the sum.** A larger frame takes about the RSP's time to its first release plus the longer of the rest of its RSP work and its RDP work.

**The phase's rule** ([ROADMAP_v2.md](ROADMAP_v2.md) §8.4): each clock's 99th percentile at most **80 % of the frame (13.3 ms at 60 FPS)**, with 0 frames late, 0 torn and 0 audio gaps. **That is necessary, not sufficient**: the RSP's time to its first release plus the RDP's work must fit the frame too (rule 2 below). How long the RSP waits at the frame's start on the console is not measured yet: in ares the RDP finishes almost at once, so the wait reads near 0 there (*console: T2*). The 20 % is the margin for what a budget never sees: a scene switch, a burst of particles.

### Reading the three clocks

| Clock | Overlay (Debug → Overlay) | Log rows | In code |
|---|---|---|---|
| CPU | Profiler page: `CPU total` and its slots; Frame page: `CPU x max y` | `PROF_AVG`, `FT`; `BENCH` (`cpu_avg_ms`, `cpu_max_ms`) | `profiler_cpu_ms()` (debug builds) |
| RSP | RSP page: `RSP span ms`, average and the longest of the last 32 frames, then lag and load | `RSPSPAN`; `BENCH_RSPSPAN` (average, p99, max of a step) | `engine_rsp_span()` (`engine/rsp_span.h`) |
| RDP | RSP page: `busy`, `pipe`, `tmem` | `RDP`; `BENCH` (`rdp_busy_ms`) | `profiler_rdp_get()` (debug builds) |

Bench = T3D's `BENCH_T3D` row puts the three side by side for each step (header `BENCH_T3D_HDR`): average and 99th percentile, the RSP span split in two, the clock that is highest (`limit`) and whether the step keeps the rule (`rule`: 1 or 0; -1 when a clock is not measured, as the RDP in ares or the RSP with the span's marks off; an unmeasured clock prints -1). Its columns: `kind, step, param, variant, count, passes, t3d_tris, pass_us, cpu_avg_ms, cpu_p99_ms, rsp_avg_ms, rsp_p99_ms, rsp_start_wait_ms, rsp_rest_ms, rdp_avg_ms, rdp_p99_ms, budget_ms, frame_ms, fps, late, torn, starved, limit, rule`.

What each clock is, exactly: CPU work is the loop's time less its waits (for a framebuffer, the pacing, the controller read). The **RSP span** is the time from the RSP starting a frame's commands to it finishing them ([PROFILING.md](PROFILING.md#the-rsp-span-the-rsps-clock)): it includes the wait at the frame's start (the Z clear's fence: the rest of the RDP's work on the previous frame, and the clears), the waits at later buffer switches, and the audio mixer's jobs that land inside the frame, so it is an upper bound of the RSP's own work. Bench = T3D's status sampler splits it: **`rsp_start_wait_ms`** is the part spent waiting at the frame's start (its running samples taken while a SYNC_FULL was pending), **`rsp_rest_ms`** the rest: **the RSP's own work** (with any later wait on the RDP, an upper bound). The RDP's busy time is its hardware counter, sampled once per loop: Bench = T3D's 99th percentile takes each loop iteration's busy share of its time, times the frame's time (`frame_ms`: the budget, or the step's mean frame time when that is longer; under triple buffering the loop's own time alternates, ~12.5 / 21 ms, while every frame still shows on time). **In ares the RDP counters do not advance and the RSP's timing is not the console's**: budgets come from the console's figures.

### The cost table

Each figure says where it comes from: **[console, T0]** and **[console, Phase 3]** were measured on the Analogue 3D (3Dos 1.7.0, Unleashed+, debug builds); **[ares, T2]** in ares in this stage, indicative only (ares's CPU runs the CPU path about 2.3 times slower than the console, and its RSP and RDP timing are its own); *console: T2* marks a figure the T2 sitting on the console replaces. The objects are the benchmark's pillar (8 sides, 32 triangles; 50 Tiny3D vertices) and its grid and camera; Bench = T3D's step for each row is in brackets.

**Read the RSP's costs from `rsp_rest_ms` on the console, not from the whole span.** In ares the RDP finishes at once, so a span there is the RSP's own work and the slopes below are the RSP's. On the console a span also holds the previous frame's RDP work, waited out at the fence: the slope of the span over the pillar counts then includes the RDP's cost per object, and a fill step's span grows with its layers.

**Per object**

| Item | CPU | RSP span | RDP |
|---|---|---|---|
| CPU-path pillar (`mesh_draw()`, flat) | 213 µs, about 9 µs per drawn triangle [console, T0]; 485 µs [ares, T2] (`64`) | about 8.5 µs per drawn triangle [ares, T2] (8.59 ms for 64 pillars, 1,011 drawn); *console: T2* | 8.4 ms for 64 pillars [console, T0] |
| Tiny3D pillar, rotation builder (`t3d_mat4fp_from_srt_euler()`) | 17 µs [console, T0]; 24 µs [ares, T2] (`17064`) | 106 µs: 3.3 µs per triangle with its vertices, sun-lit [ares, T2] (`1032`–`1128`); *console: T2* | the same pixels as the CPU path: 8.4 ms for 64 [console, T0] |
| ... scale-and-translate builder | 9 µs [console, T0]; 11 µs [ares, T2] (`2064`) | as above | as above |
| ... static matrix (written once) | 4 µs [console, T0]; 5 µs [ares, T2] (`3064`) | as above | as above |
| ... commands sent every frame (no recorded block) | 25 µs [console, T0]; 45 µs [ares, T2] (`4064`) | as above, 2 % less [ares, T2] | as above |

**Per vertex and per triangle, Tiny3D** (the RSP; the CPU pays nothing per vertex)

| Item | RSP span | RDP |
|---|---|---|
| a triangle with its share of vertex loads (about one vertex per triangle, 70 vertices per load) | 3.6 µs [ares, T2] (wall `10032` against `10001`); *console: T2* | its pixels, plus a setup cost per triangle that the wall's steps measure: 2 and 2,048 triangles over the same pixels (`10001`, `10032`); *console: T2* |
| the frame's fixed part (the benchmark's status line, clears) | 0.57 ms [ares, T2] (`20001`), of which the RSP's Z clear (a DMA of the 150 KB Z-buffer) 0.3 ms: the steps with the Z clear filled by the RDP instead read 0.3 ms less (`18064`, `18128`, `27004` against `1064`, `1128`, `20004`) | the Z clear by the RDP costs it a fill-mode screen instead: *console: T2* |

**Per light, Tiny3D** (the RSP; per vertex lit)

| Item | RSP span |
|---|---|
| unlit (no light, a white ambient) | 7.12 ms for 64 pillars, 3,200 vertices [ares, T2] (`5064`) |
| the sun (one directional light) | +0.24 ms for 3,200 vertices: 0.08 µs per vertex [ares, T2] (`1064`) |
| a point light | +2.3 ms for 3,200 vertices: 0.72 µs per vertex [ares, T2] (`6064`: sun + 4 points, 16.5 ms; `7064`: 7 lights, 20.5 ms and 48.6 FPS) |
| RDP anti-aliasing (`AA_STANDARD`) | no RSP cost [ares, T2] (`8064`); on the RDP +50 % for 64 pillars [console, T0] |

**Per pass** (`model_pass_begin()` … `model_pass_end()`; 32 Tiny3D pillars and 32 CPU-path boxes over 4 textures in 1, 4 or 16 passes, `11032`–`13032`)

| Item | CPU | RSP span |
|---|---|---|
| a pass | about 0.2 ms [ares, T2]; *console: T2* | about 0.09 ms [ares, T2] |
| a CPU-path texture the pass made the TMEM owner forget, uploaded again | about 0.2 ms [ares, T2]; about 0.1 ms with what it evicts [console, Phase 3 S6] | |
| the three steps | 15.2 / 18.3 / 24.0 ms of CPU, 4 / 16 / 32 uploads a frame, 59.8 / 52.9 / 41.5 FPS [ares, T2] | 6.6 / 6.9 / 8.0 ms [ares, T2] |

So group a frame's Tiny3D drawing into one pass, two at most; `MODEL_PASSES_PER_FRAME` (4) is a ceiling, not a target.

**Per screen of fill** (the RDP; one screen is 320 × 240 pixels, every pixel written once; Bench = T3D draws each class as full-screen layers, two screen-space `rdpq_triangle()`s each: no transform and one setup per layer, so the RDP time is the class's fill. Steps `20001`–`26004`: 1, 2 and 4 layers, the cost of one screen is the slope)

| Class | RDP ms per screen | Notes |
|---|---|---|
| 1-cycle, shaded, Z read and write (`2000x`) | *console: T2* | the plain opaque surface |
| textured, 1-cycle, bilinear, perspective (`2100x`) | *console: T2*; a screen of the S11b ground field: 3.66 ms [console, Phase 3 S11b] | one 32 × 32 texture repeated |
| textured with fog (`2200x`) | *console: T2* | the fog in the blender of a 1-cycle mode |
| anti-aliased (`AA_STANDARD`, `2300x`) | *console: T2*; +50 % for 64 pillars [console, T0] | the blender reads the framebuffer at every pixel |
| 2-cycle: a detail texture (`2400x`) | *console: T2*; +0.72 ms (+20 %) for a screen of mipmapped ground [console, Phase 3 S11b] | the RDP's 2-cycle mode: two pipeline cycles per pixel |
| alpha cut-out (`2500x`) | *console: T2* | 1-cycle, alpha compare: discarded pixels still cost their cycle |
| blended, Z read only (`2600x`) | *console: T2*; flat blended rectangles without Z: 1.6 ms per screen [console, Phase 3 S14: 8 layers 13.46 ms] | the blender reads the framebuffer at every pixel |

The CPU's part of the fill is small: 26–40 µs a layer of two triangles, plus 150 µs for a texture upload [ares, T2]. The RSP's own part is the frame's fixed part: in ares a fill step's span stays at 0.6 ms; on the console it also holds the previous frame's fill, waited out at the fence (`rsp_start_wait_ms` grows with the layers, `rsp_rest_ms` stays).

**What the instrument and the sampler cost**: the RSP span's marks +0.03–0.04 ms of CPU a frame, within the step's noise [ares, T2] (`16064` against `17064`: the extra syncpoint, its interrupt and the bookkeeping per frame; the SP handler's run at the frame queue's own syncpoint and the empty collection call are in both steps, and only the build without the instrument, the anchor of the console's sitting, leaves them out). The sampler, 4,000 interrupts a second, costs the Tiny3D step +0.33 ms (`17064` against `1064`) but the CPU path +4.9 ms (`19064` 27.8 ms against `64` 32.6 ms) [ares, T2]: most likely each interrupt evicting the pinned triangle loop's cache lines (the CPU path's frame is also about twice as long in ares, so it takes twice the interrupts). **Take CPU figures from the steps without the sampler** (`19064`, `17064`, `16064`); every other step runs it, for the RSP split. *console: T2*.

### The ceiling: how many objects a path keeps at 60 FPS

| Path | Count at 60 FPS, 0 late | Which clock runs out | Source |
|---|---|---|---|
| CPU path, pillars | 64 (14.6 ms of CPU) | the CPU: 213 µs a pillar | [console, T0]; 64 is also the instance table's limit (`INSTANCE_MAX`) |
| Tiny3D, pillars, sun | 128 in ares (RSP span 14.1 ms, above the rule's 13.3); 192: 47.8 FPS, the RSP at 20.1 ms | the RSP [ares, T2] (`1032`–`1256`) | ares |
| Tiny3D, pillars, sun | 64 (RDP 8.4 ms); 128: 53.5 FPS with the RDP busy 15.8 ms | the RDP [console, T0], or the RSP and the RDP together (the sum, above) | console; with the RSP clock: *console: T2* |

The steps measure 240 frames (4 s). The phase's ceiling asks for 0 late frames over 30 s: a ROM built with `BENCH_T3D_LONG=<param>` (`make BENCH=1 BENCH_KIND=T3D T3D=1 BENCH_T3D_LONG=1128`) runs that one step alone with 1,800 measured frames and prints a `BENCH_T3D_LONG` row (frames, presents, late, torn, audio gaps over the whole 30 s; its `BENCH` rows describe the last 200 frames, and the RSP's p99 the last 256).

### Which steps decide the phase's figures (ROADMAP_v2 §8.4)

| Figure | Steps and columns |
|---|---|
| A/B: Tiny3D's CPU for 64 pillars against the CPU path's (at most 25 %) | `17064` `cpu_avg_ms` ÷ `19064` `cpu_avg_ms`: both without the sampler (ares: 3.12 ÷ 27.76 = 11 %) |
| Ceiling: the largest count with 0 frames late, and which clock limits it | `1032`, `1064`, `1096`, `1128`, `1192`, `1256`: `late`, `limit`; then a `BENCH_T3D_LONG` ROM of the chosen count for the 30 s |
| Three clocks: each p99 ≤ 13.3 ms, 0 late, 0 torn, 0 gaps | every step's `rule` (1), with its `cpu_p99_ms`, `rsp_p99_ms`, `rdp_p99_ms`; the CPU's from a step without the sampler where the two differ |
| The environment's triangle target | 13.3 ms less the fixed part, over the RSP's cost per triangle: the slope of `rsp_rest_ms` over `1032`–`1128` ÷ 32, checked against the wall (`10001`, `10032`); and the RDP's time per screen by class |
| Screens of fill per class (E0's budget sheet) | the slope of `rdp_avg_ms` over 1, 2 and 4 layers, `20001`–`26004` |
| Whether the Z clear's fence costs a frame | `18064`, `18128`, `27004` against `1064`, `1128`, `20004`: the span, `rdp_avg_ms`, the frame rate |
| Audio: 0 gaps | `starved` in `15064` and in Bench = Audio |

### The rule of thumb for 60 FPS

1. **Price every item on each clock** with the table and add them up per clock: CPU (objects, passes, your logic, the engine's fixed part: about 1 ms for the benchmark's empty scene [console, Phase 3 S14]), RSP (triangles and vertices, lights, passes, 0.6 ms fixed), RDP (screens of fill by class, plus the triangles' setup).
2. **Each clock at most 13.3 ms is necessary, not sufficient: the RSP's time to its first release plus the RDP's work must fit the frame too.** Check the 99th percentile in a benchmark or with the overlay, not the average. The RSP's time to its first release is its time for the frame's first 64 KB of RDP commands (a few hundred triangles; all of the frame when it has fewer); for a small frame the rule becomes RSP + RDP ≤ 13.3 ms.
3. **Why: the frame's start and the hold.** At the start of every frame the RSP waits for the RDP to finish the previous frame (the Z clear's `rdpq_fence()`); after it, it holds the frame's RDP commands back until its first 64 KB buffer is full or the frame ends (libdragon's SYNC_FULL hold, [PROFILING.md](PROFILING.md#the-rsp-span-the-rsps-clock)): it hands them over at its next RDP buffer switch, when the current buffer is full or a block with RDP commands of its own runs, or at the next SYNC_FULL. The status sampler shows the hold in ares [ares, T2]: in every Tiny3D step from 64 pillars up, the RSP runs alone (the RDP idle with nothing queued) for about the same 4.3 ms of each frame (`1064`–`1256`: 4,100–4,300 of the step's samples), its time to the first release; with 32 pillars (`1032`, under 64 KB) for the whole span. How long the wait at the frame's start is on the console, ares cannot say (*console: T2*: `rsp_start_wait_ms`). Bench = T3D's step `9064` (sun, four point lights, anti-aliasing: 19 of 240 frames late on the console in T0, with the RDP at 70 %) measures the case: in ares the four point lights alone keep the RSP span at 16.6 ms of 16.7 (`6064`), and on the console their longer time to the first release adds to the RDP's 12.4 ms. Whether a Z clear without the fence (the RDP's fill, steps `18064`, `18128`, `27004`; Bench = T3D's build diverts `rdpq_clear_z()` at link time, so no engine file changes) buys a frame its overlap back is the sitting's experiment: if it helps, those steps show a span shorter by the previous frame's remaining RDP work, the same RDP busy time plus one fill-mode screen for the clear, and a higher frame rate where the sum was the limit.
4. **Lights cost on the RSP per vertex.** A point light costs about nine times the sun [ares, T2]; bake what does not move into vertex colours.
5. **Fill costs on the RDP per pixel.** Count screens: overdraw, blending, anti-aliasing and 2-cycle effects multiply them.

### A worked example: a small courtyard on Tiny3D

A scene of 60 static props (stone and wood, 40 triangles each), 20 moving ones (40 triangles), the sun and one point light, a textured ground covering half the screen and textured walls with fog covering about one screen with their overdraw, and on the CPU path the HUD and 32 particles.

| Clock | Items | Total |
|---|---|---|
| CPU | 60 static matrices × 4 µs + 20 rotation builders × 17 µs [console, T0] = 0.58 ms; one pass ~0.1 ms; the engine's fixed part ~1 ms; 32 particles and the HUD ~0.6 ms [console, Phase 3 S14: particles 32: 1.60 ms a frame with the empty scene's 0.96]; the game's logic, say 3 ms | about **5.3 ms** of 13.3 |
| RSP | 80 × 40 = 3,200 triangles × 3.3 µs (sun-lit) = 10.6 ms; one point light on about 3,200 vertices × 0.72 µs = 2.3 ms; fixed 0.6 ms [ares, T2] | about **13.5 ms**: over in ares's figures. Drop the point light (bake it into the vertex colours): 11.2 ms. *Recompute with the console's figures* |
| RDP | 0.5 screen of textured ground + 1 screen of textured, fogged walls ≈ 1.5 screens × 3.7 ms [console, Phase 3 S11b's ground field]; the HUD and particles ~0.5 ms | about **6 ms** of 13.3 (*console: T2* for the classes) |

Then rule 2's second half: the RSP's time to its first release plus the RDP's work. 3,200 shaded, Z-buffered triangles make about 350 KB of RDP commands (rdpq's triangle commands, about 112 bytes each), so the first 64 KB is about a fifth of the RSP's work: 11.2 ms ÷ 5.5 ≈ 2 ms, plus the clears, plus the wait for the previous frame that the fence makes (its size: *console: T2*). 2 ms + 6 ms of RDP is well inside the frame. A smaller scene, under 64 KB of commands, would need its whole RSP time plus its RDP time to fit.

The RSP is the clock to watch here: the scene's triangle count and its point light decide it, not its pixels. Moving the props to the CPU path would cost about 3,200 × 9 µs = 29 ms of CPU: Tiny3D is the right path for them, with the light baked.

---

## 4. Switching Tiny3D on

### The build switch

```sh
libdragon make GAME=examples/t3d                 # the example: Tiny3D always on -> t3d-debug.z64
libdragon make T3D=1                             # any game with Tiny3D on -> engine-debug-t3d.z64
```

A game whose code draws with Tiny3D says so in its `game.mk`; the example's:

```make examples/t3d/game.mk
# The game draws with Tiny3D (example_scene.c): the module src/model/ and the
# library are built and linked, and Tiny3D's headers are on this game's
# include path (docs/RENDER_PATHS.md, "Switching Tiny3D on").
GAME_T3D := 1
```

What switching it on does (the Makefile, "Tiny3D"):

- `ENGINE_T3D` is 1 (0 otherwise), and the engine's module `src/model/` is compiled, into an archive (`<build>/model/libmodel.a`). Without Tiny3D it is not built, and no engine file outside it may name it except inside `#if ENGINE_T3D` (`tools/check_boundary.sh`, rule 6).
- Tiny3D's headers (`external/tiny3d/src`) are on the include path of `src/model/` and of the game's own files only. In the engine, only `src/model/model_t3d.h` includes them (rule 5); a game includes `model/model.h`.
- Tiny3D is built by `tools/t3d_build.sh` ([SETUP.md](SETUP.md#tiny3d-the-second-render-path)) and linked before libdragon. Tiny3D and the module are archives, so the linker takes what the game calls and nothing else: a game with Tiny3D on that never calls it gets the image it has without Tiny3D (CI checks it: `tools/layout_twin.py --identical` on the demo built both ways). Tiny3D's particle API (`tpx_*`) and its RSP program are linked only when a game calls them.
- Tiny3D's code and data are linked last in each section (`src/engine/tail.ld`), and the module reads the engine's frame state through inline readers (`engine_frame_serial_inline()` and two more), so it links no engine function a game without it does not. The engine's pinned render path and anchored data keep their places, every engine and game function its address, and every variable its D-cache colour, except a few cold libm functions that Tiny3D's references make the linker take in another order ([8](#8-limits-costs-troubleshooting), [HARDWARE.md](HARDWARE.md#cpu-caches-and-code-placement)).

**Where the builds go.** `T3D=1` from the command line gives the build a directory and ROM of its own, so a game's builds with and without Tiny3D exist side by side: `build/debug-t3d/` and `engine-debug-t3d.z64` for the demo (`-bench-t3d` with `BENCH=1`, and so on), `build/games/<name>/debug-t3d/` for another game. A game with `GAME_T3D := 1` has no build without Tiny3D, so its directories and ROMs keep their usual names (`build/games/t3d/debug/`, `t3d-debug.z64`); `T3D=0` or `T3D=1` on its command line, or `T3D_KEEP=1`, stops with an error that says so. Switching `GAME_T3D` in a `game.mk` rebuilds that game (the options stamp records it, as `SND_OPUS`). Tiny3D itself builds once into `build/t3d/libt3d.a`, shared by every game and variant.

**The submodule.** Tiny3D is the git submodule `external/tiny3d`, pinned by commit (`2f509c4`, v1.0.0, 2026-11-25): `git clone --recurse-submodules`, or `git submodule update --init external/tiny3d` in a checkout made without it ([SETUP.md](SETUP.md#tiny3d-the-second-render-path)). A build with Tiny3D on in a checkout without it stops with that command. A new Tiny3D commit is taken between waves, never in a stage: the module, the example and `tools/layout_twin.py`'s report are checked against it then.

### The example: one scene, both paths

`examples/t3d/` is a game as small as the minimal example: a cube built in C and drawn by Tiny3D, spinning above the engine's floor beside a pillar the CPU path draws, a lantern modelled in Blender and drawn by Tiny3D (since T3: its file and its loading code are [section 7](#7-asset-pipelines)), and a line of text. Four calls of the module do it.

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

Each frame draws the Tiny3D pass first, then the CPU path:

```c examples/t3d/example_scene.c
static void example_draw(Scene *scene) {
    (void)scene;
    // Tiny3D first. The cube's matrix changes every frame, so it comes from
    // this frame's slots: the RSP reads it when it runs the draw, frames later
    if (cube_block && model_pass_begin(scene_view_camera(), scene_view_light())) {
        T3DMat4FP *m = model_frame_matrix();
        if (m) {
            const float scale[3] = {CUBE_SIZE / CUBE_HALF, CUBE_SIZE / CUBE_HALF, CUBE_SIZE / CUBE_HALF};
            const float rot[3]   = {spin * 0.5f, spin, 0.0f};
            const float pos[3]   = {70.0f, FLOOR_Y + 120.0f, 0.0f};
            t3d_mat4fp_from_srt_euler(m, scale, rot, pos);
            t3d_matrix_push(m);
            rspq_block_run(cube_block);
            t3d_matrix_pop(1);
        }
        example_model_draw();           // the lantern, last in the pass
        model_pass_end();
    }
    // Then the CPU path: the floor, and after on_draw the scene's objects
    floor_draw(scene_view_camera(), scene_view_light());
}
```

And everything the frames still queued may read goes back to the heap after them:

```c examples/t3d/example_scene.c
    // Frames still queued run the block and read the vertices: both go back
    // to the heap once the RDP is past them, then the module's frame matrices
    if (cube_block) engine_call_after_rdp(free_block, cube_block);
    if (cube_verts) engine_call_after_rdp(free_verts, cube_verts);
    cube_block = NULL;
    cube_verts = NULL;
    example_model_free();
    model_release();
```

Build and run it: `libdragon make GAME=examples/t3d` → `t3d-debug.z64` (`BUILD=release` → `t3d.z64`). The debug build logs a `T3D_EXAMPLE,row,...` row every 10 seconds (frame rate, frames shown late, the module's matrices, passes and heap); `libdragon make GAME=examples/t3d TOUR=1` → `t3d-debug-tour.z64` checks itself unattended: a picture of the screen to the PC (SC64), a Reset Soak (`SOAK,...,delta=`), 300 frames with the RDP validator on, and `T3D_EXAMPLE,END`. In ares (T1): 60 FPS, 0 frames late, `delta=0`, 0 validator errors; on the console: to be run (the T1 sitting).

### The module's API (`src/model/model.h`)

| Call | Where | What it does |
|---|---|---|
| `bool model_start(void)` | `on_init` (update code) | Starts Tiny3D once for the run, and allocates this scene's matrix ring and camera matrices. False while a frame records if Tiny3D has never started (it cannot start then), or when the heap is out (what was allocated goes back at once; the next try is in the next frame); each logged once |
| `bool model_pass_begin(const Camera *cam, const LightConfig *light)` | `on_draw`, first | Sets the whole RDP mode (1-cycle, Z read and write, perspective-correct, bilinear) and the SHADE combiner; attaches the camera (`cam`'s view and projection copied, depth scaled to its near and far planes); sets the lights (`light`'s ambient and sun; `NULL`: unlit, the vertex colours as they are); sets Tiny3D's draw flags (shaded, Z, back faces culled). False: draw nothing, and do not call `model_pass_end()`. A pass left open is ended here (or at the next frame's first module call), logged once |
| `void model_pass_end(void)` | after the pass's draws | Tiny3D's triangle sync, then `tmem_invalidate()` |
| `T3DMat4FP *model_frame_matrix(void)` | update or draw code of the frame that draws it | A 64-byte matrix slot of this frame (uncached, 16-byte aligned); NULL when the frame has used `MODEL_FRAME_MATRICES` |
| `void model_release(void)` | `on_cleanup` | The ring and the camera's matrices back to the heap after the RDP (`engine_call_after_rdp()`); Tiny3D and the module's viewport struct stay (Tiny3D keeps a pointer to it) |
| `void model_stats(ModelStats *out)` | anywhere | Whether Tiny3D runs, the module's heap, the frame's matrices and passes, the most matrices a frame has taken, the refusals, the passes left open |

Between `model_pass_begin()` and `model_pass_end()` a game calls Tiny3D directly: `t3d_matrix_push()` / `t3d_matrix_set()` with a matrix, `rspq_block_run()` of a recorded block or `t3d_vert_load()` and `t3d_tri_draw()` (Tiny3D's [documentation](https://github.com/HailToDodongo/tiny3d)), and `t3d_state_set_drawflags()` for another cull mode (the module sets shaded, Z and back faces culled at every pass). **Tiny3D draws from 70 vertices at a time:** `t3d_vert_load()` takes 1 to 70 (`T3D_VERTEX_CACHE_SIZE`), so geometry built in C with more vertices is drawn in several loads, each followed by the triangles that use it (Tiny3D's model files, T3/T4, are cut that way by its importer).

Outside a pass (update code, or draw code before or after it), a game records blocks (update code only) and calls Tiny3D's functions that write nothing into the frame and read no camera: vertex packing (`t3d_vert_pack_normal()`, `t3d_vertbuffer_*()`) and the matrix builders (`t3d_mat4fp_from_srt_euler()` and the like). Commands (`t3d_matrix_*`, `t3d_vert_load()`, `t3d_tri_*`, `t3d_state_*`) and anything that reads the attached camera (`t3d_light_*`, `t3d_fog_*`, `t3d_viewport_*`) belong inside a pass: outside one they land among the CPU path's commands with the last pass's camera and lights.

### The frame, and why the pass ends with `tmem_invalidate()`

A frame draws in this order: the sky (or the background colour) and the Z clear, both in `scene_draw()`; **the Tiny3D pass**, at the start of `on_draw`; the CPU path (the floor and the table in `on_draw`, then the scene's objects); the colour grade; the HUD and text in `on_post_draw`. Tiny3D after the Z clear, so its depth counts; before the CPU path, so the CPU path's own RDP mode is set after it (every CPU-path draw sets its mode).

The CPU path loads textures through the TMEM owner (`render/tmem.h`), which remembers what TMEM holds so that a texture already there is not uploaded again. Tiny3D loads TMEM itself, behind the owner's back. Without `tmem_invalidate()` the owner would still believe its last texture is resident, and the next CPU-path draw of that texture would show Tiny3D's texels: the spike saw a crate drawn after the Tiny3D pass take the model's stone texture [console, T0]. `model_pass_end()` calls it; that is why a frame groups its Tiny3D drawing into one pass (or a few: one for the scenery, one for an instance table) rather than one pass per object.

### Per-frame matrices: the ring

Tiny3D's `t3d_matrix_set()` and `t3d_matrix_push()` record a matrix's **address**; the RSP reads the 64 bytes when it runs the command, frames after the CPU wrote them (the engine's frame queue hands the RSP a whole frame at its end, and up to two frames are in flight). A matrix rewritten each frame in one place is read by an earlier frame with the next frame's values: T0's test drew the last of 256 objects with another frame's matrix in every frame [console, T0]. So a matrix that changes comes from `model_frame_matrix()`, which hands out a fresh slot of a ring:

- The ring holds `MODEL_RING_DEPTH` frames of `MODEL_FRAME_MATRICES` slots (3 × 128 × 64 bytes = 24 KB by default). A frame takes its slots from one segment; the segment comes back `MODEL_RING_DEPTH` frames later.
- **The rule:** a frame's matrices are read up to `ENGINE_FB_COUNT` − 1 frames after it starts (libdragon hands out a framebuffer for frame F + 2 only once F is on the screen), plus the frames a game writes ahead. `MODEL_RING_DEPTH` is `ENGINE_FB_COUNT` (3): matrices written in the frame that draws them, or one frame early (in the previous frame's draw), are safe. A game that prepares matrices two frames ahead sets `MODEL_RING_DEPTH` one higher.
- The module tells frames apart by the frames the engine had submitted when the frame began and by its framebuffer, so update and draw code of one frame share a segment, with the frame queue on or off. A frame in which nothing asks for a matrix costs nothing.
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
| `T3D` | `0` | `1`: Tiny3D on for this build (make's command line), own build directory and ROM (`-t3d`) |
| `GAME_T3D` | `0` | `1` in a game's `game.mk`: the game draws with Tiny3D, always on |
| `T3D_KEEP` | `0` | `1` with `T3D=1`: the module's functions linked though nothing calls them (`-t3dkeep`; `T3D_KEEP_SYMBOLS` in the Makefile, checked against `model.h` in CI): a measurement build, the twin `tools/layout_twin.py` and the console compare. Not for a `GAME_T3D` game, which links what it calls |
| `MODEL_FRAME_MATRICES` | `128` | matrix slots per frame (64 bytes each, `MODEL_RING_DEPTH` frames of them) |
| `MODEL_RING_DEPTH` | `ENGINE_FB_COUNT` (3) | frames of matrix slots; at least `ENGINE_FB_COUNT` − 1 |
| `MODEL_PASSES_PER_FRAME` | `4` | `model_pass_begin()` calls per frame |
| `MODEL_MATRIX_STACK` | `8` | levels of Tiny3D's matrix stack (`t3d_matrix_push()`), 64 bytes each |

The `MODEL_*` limits are `#ifndef` defines in `src/model/model.h`: override them with `-D` in `CFLAGS` (a game's `game.mk`) and a clean build ([CONFIG.md](CONFIG.md#how-to-change-a-limit)). The module refuses past them and logs which limit it was, once.

---

## 5. Mixing the paths in one scene

*To come with T4* (frame order, grouping a frame's drawing by path, texture memory and RDP mode, lifetimes, what not to do while the frame records). Section [4](#the-frame-and-why-the-pass-ends-with-tmem_invalidate) has the rules T1 needs.

---

## 6. Matching the look

*To come with T4* (lights, fog, baked vertex colour, anti-aliasing on both paths, in pictures side by side). In T1 the pass copies the camera exactly and the sun approximately: Tiny3D lights per vertex without a highlight, so a flat-shaded CPU-path mesh and the same shape on Tiny3D do not look the same.

---

## 7. Asset pipelines

Each path has its own pipeline from Blender, and an object's path decides which one it goes through: a CPU-path mesh cannot be drawn by Tiny3D, nor a Tiny3D model by the CPU path. Both start in Blender, both commit their exported source, both are checked and built by `make` without Blender, and in both a texture is an ordinary sprite of the game (`<assets>/<name>.png` and its `.mksprite` sidecar, [TEXTURES.md](TEXTURES.md#formats)).

| | CPU path: JSON → `.mesh` | Tiny3D: Fast64 → `.glb` → `.t3dm` |
|---|---|---|
| **Guide** | [BLENDER_MCP.md](BLENDER_MCP.md#runtime-meshes), [MESH_SYSTEM.md](MESH_SYSTEM.md#runtime-meshes-phase-3-s4) | [ASSET_PIPELINE.md](ASSET_PIPELINE.md), [BLENDER_SETUP.md](BLENDER_SETUP.md) |
| **Materials in Blender** | Principled BSDF: base colour, an image texture, backface culling; custom properties for cut-out and culling | Fast64's F3D materials (the RDP's combiner, render mode and tiles), set up by the template `assets/blender/model_template.py` |
| **Export** | `tools/blender_mesh_export.py` (JSON mode) → `<assets>/meshes/<name>.json` | `tools/blender_model_export.py` → `<assets>/models/<name>.glb` (glTF binary with Fast64's custom properties) |
| **Build** | `tools/mesh_build.py` (the rules, the group split) → `rom:/meshes/<name>.mesh` (MSH1), every build | `tools/model_check.py` (the rules, the budget), Tiny3D's `gltf_to_t3d`, the check again → `rom:/models/<name>.t3dm`, builds with Tiny3D on only |
| **Load and draw** | `mesh_load()`, then a scene object, an instance table or `mesh_draw()` | Tiny3D's `t3d_model_load()` and a recorded block in the module's pass until T4 ([ASSET_PIPELINE.md](ASSET_PIPELINE.md#9-drawing-a-model-before-t4)); `model_load()` and a scene object with T4 |
| **Units** | Blender's, in the object's own space (its location, rotation and scale left out), sized by the scene object's `scale` | 64 engine units per Blender unit (`MODEL_SCALE`), the object's whole transform baked in around Blender's world origin, drawn at scale 1. The same object matches across the paths with its rotation and scale applied in Blender, a CPU-path scale of 64, and the CPU-path object placed at its location × 64 ([ASSET_PIPELINE.md](ASSET_PIPELINE.md#3-units-and-axes)) |
| **Size of one file** | 512 vertices, 341 triangles, 8 materials, 16 groups (split to 32 vertices each); best under ~3 KB of geometry | any number of objects and materials; 16-bit positions (±512 Blender units at the default scale); the importer splits into 70-vertex loads; a budget per game |
| **Shading** | flat or smooth per material, Blinn-Phong with a highlight | per vertex, diffuse, the vertex colours (`Col`) multiplied by the light (or unlit, baked) |
| **Textures** | one per material, clamped, any size within TMEM; repeat, scroll, detail and mip levels from C or the file (S11b) | one or two per material from Fast64's tile settings (repeat, mirror, clamp, shift); two only both non-CI, or one CI file in both slots; mip levels from the sidecar, one texture alone; within TMEM |
| **Transparency** | translucent groups drawn back to front by the engine, decals, cut-out | cut-out, decal; translucent materials not yet drawn correctly (they write Z and are not sorted against other objects: T4, T5a) |
| **Levels of detail, shadows, colliders** | LOD chains, blob and projected shadows | none yet (T5a, T5b) |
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
- **What a pass resets of Tiny3D's state** (known limit, T4): the RDP mode and combiner, the camera, the ambient and sun lights and the light count, the draw flags. Not Tiny3D's lighting mode, cull inversion, vertex effects, alpha-to-tile, depth offset, fog state, exposure or segment table: a block that changes one of them leaves it for every later pass.
- **One Tiny3D build for all** (known limit): `build/t3d/` and `external/tiny3d/build/` are shared by every game and variant of a checkout, with no lock: two builds of one checkout that start Tiny3D's build at once (two `make` runs side by side) may race. Build Tiny3D once first (`tools/t3d_build.sh lib`), or run one build at a time.
- **A pass left open** (no `model_pass_end()`): the module ends it at the next `model_pass_begin()` or at the next frame's first call, resets the TMEM owner and logs once (`model_stats()` counts them); what the CPU path drew after it in that frame may already have shown Tiny3D's texels.
- **A Tiny3D draw shows nothing:** was `model_start()` called in `on_init`, and did `model_pass_begin()` return true? `model_stats()` counts refusals; the log names the first of each kind.
- **Pillars at two heights, objects jumping between frames:** a matrix rewritten in place each frame (take it from `model_frame_matrix()`), or written two frames ahead (raise `MODEL_RING_DEPTH`).
- **A CPU-path texture shows Tiny3D's texels:** Tiny3D drawing outside a `model_pass_begin()` / `model_pass_end()` pair.
- **The FPU traps in `t3d_viewport_set_projection_matrix()`:** that call on a viewport with no view matrix divides 0 by 0; the module writes the projection first and then the view, never that call.

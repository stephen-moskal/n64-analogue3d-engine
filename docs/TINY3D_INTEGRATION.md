# Tiny3D Integration: Where It Stands and How It Works

[Tiny3D](https://github.com/HailToDodongo/tiny3d) (MIT) is an RSP microcode and C library for libdragon that moves vertex transform, lighting and triangle setup from the CPU to the RSP. This engine is adding it as a **second, optional render path** beside its own CPU renderer: a game switches it on at build time, a game that does not is unchanged, and one scene can draw with both. This page says how far that work is, what has been proven on the console, how the two paths fit into one frame, and what comes next. It is updated when a stage lands.

- The plan with every stage's acceptance: [ROADMAP_v2.md](ROADMAP_v2.md) §8.
- The measurements: [BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · T0".
- The developer's guide: [RENDER_PATHS.md](RENDER_PATHS.md) ("which path, and how"; sections 2 and 8 are completed with T5), and for models [MODELS.md](MODELS.md). What a ROM links from others: [THIRD_PARTY.md](THIRD_PARTY.md).

**Status on 2026-12-05:** the spike (T0), the build integration (T1), the asset pipeline (T3) and the measurement stage (T2) are done and verified on the Analogue 3D. A game can switch Tiny3D on, draw geometry it builds in C and models authored in Blender in the same frame as the CPU path, and read all three clocks of a frame ([RENDER_PATHS.md](RENDER_PATHS.md) is the guide, [ASSET_PIPELINE.md](ASSET_PIPELINE.md) the route from Blender; `examples/t3d` shows both). T2's sitting found that libdragon starts the RDP 2 to 5 ms late in every frame. The change that avoids it (T2b) raised the ceilings and then hung the RDP once on the console, so it is an opt-in experiment; scenes are budgeted without it. The model API (T4) is built, verified in ares and reviewed, and the review's fixes are applied: models load safely, draw with the scene's camera, sun, point lights and fog, draw their translucent parts apart, scroll their textures and ride on scene objects ([MODELS.md](MODELS.md)). Its console sitting is pending.

## The stages

| Stage | What it delivers | Status |
|---|---|---|
| T0 · Spike | A throwaway game that draws with Tiny3D inside the engine's frame queue, to answer eleven questions before anything is designed | ✔ passed on the console 2026-12-04: go, no libdragon upgrade needed |
| T1 · Build integration | Tiny3D as a pinned submodule, `make T3D=1` / `GAME_T3D := 1`, the module `src/model/` (start, a pass, per-frame matrices), the example game `examples/t3d`, CI, the guide's first sections | ✔ verified on the console 2026-12-05: a build with the module linked benchmarks within ±0.2 % of its twin (the empty scene +0.01 ms, as the twin's own repeat); the example at 60 FPS |
| T2 · Measurement | RSP time per frame (the RSP span: overlay, CSV rows, every benchmark step, `engine_rsp_span()`), Bench = T3D (48 steps: both paths, a ceiling series, lights, passes, seven fill classes) | ✔ verified on the console 2026-12-05: Tiny3D needs 13 % of the CPU path's CPU time for 64 pillars; 96 pillars hold 60 FPS; a screen of fill costs the RDP 1.4 to 2.5 ms by class |
| T2b · The hold released | libdragon holds a frame's RDP commands until the RSP's first buffer switch; one block after the Z clear ends that | an experiment, off by default (`make HOLD_RELEASE=1`): it took 128 pillars from 53 to 60 FPS. The RDP hang seen in its tour was D48, a defect of the normal build (a `SYNC_FULL` inside a frame, [ENGINE.md](ENGINE.md#after-a-sync_full-inside-a-frame-d48)), fixed 2026-12-05; the release itself still needs a soak before it can become the default |
| T3 · Asset pipeline | Blender + Fast64 → `.glb` → `.t3dm` in the build, `tools/model_check.py` (23 rules, a budget file per game), `tools/blender_model_export.py`, a template script | ✔ verified on the console 2026-12-05: a lantern from Blender drawn in the example at 60 FPS, nothing leaking into the objects beside it |
| T4 · Model API | `model_load` / `model_free`, a scene object that draws a model, light and fog bridges | built, verified in ares (Reset Soak 0 bytes, the RDP validator clean, the fog and point-light bridges side by side with the CPU path) and reviewed; the review's fixes applied 2026-12-05; **the console sitting is pending** |
| T5a, T5b | Many and large models (instances, LOD, culling by a BVH); shadows and colliders from models | planned |
| E0–E3 · Showcase 2 | A large environment at 60 FPS: concept and budget sheet (approved by the owner before modelling), grey-box, art, exit | E0 approved by the owner 2026-12-05 ([SHOWCASE2.md](SHOWCASE2.md)); a first grey-box measurement on the console 2026-12-05 ([BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · E1"); the rest planned |

## What the spike proved

All on the Analogue 3D (3Dos 1.7.0, Unleashed+), with Tiny3D `main` at `2f509c4` (v1.0.0) and libdragon at the engine's pin, both unpatched:

- **It builds and links as it is**, and its headers compile in the engine's `gnu17` build with warnings as errors.
- **It draws inside the frame queue.** Ten minutes with music: 36,240 frames, none late or torn, no audio gap, no RSP crash. Ten scene resets leak 0 bytes. The whole sequence runs with 4 MB of RAM.
- **Both paths draw into one frame and agree.** A pillar drawn by each covers the same pixels, with depth within about 1.5 world units at a distance of 450.
- **The CPU cost falls to about an eighth.** 64 pillars: 14.59 ms of CPU a frame on the CPU path, 1.96 ms on Tiny3D, both at 60 FPS.
- **The RDP becomes the limit.** It is busy 8.4 ms for those 64 pillars on either path; 128 pillars need 3 ms of CPU and still drop to 53.5 FPS. RDP anti-aliasing adds half again.
- **A model from Blender works**: a lantern with two Fast64 materials, exported as `.glb`, converted by Tiny3D's `gltf_to_t3d` unchanged.

Answered since by T2: the RSP needs about 2.3 ms for 32 sun-lit pillars (1,024 triangles), four point lights double that, and a frame's cost beside the CPU is the RSP's time before the RDP gets its first command plus the RDP's busy time. By T4, in ares: the same fog fraction at the same depth on both paths, and Tiny3D's point-light falloff fitted to the CPU path's ([MODELS.md](MODELS.md) sections 6 and 7); the console's pictures come with its sitting. Not measured yet: the two paths at full light side by side, and behaviour at the near plane.

## How the two paths share a frame

These are the rules the spike established. The module `src/model/` implements them (T1), and its model API (T4) applies them to models.

| Rule | Why |
|---|---|
| **Frame order:** sky → Z clear → the Tiny3D pass → the CPU path → colour grade → HUD | One Z-buffer for both; the sky, particles, sprites and text stay on the engine's own renderer |
| **Tiny3D starts outside a recorded frame** (`model_start()` in a scene's `on_init`) and is never shut down while the game runs | Starting it registers an RSP overlay, which libdragon refuses while the engine records a frame; stopping it would pull the overlay from under frames still queued |
| **Geometry is recorded into blocks when it loads and only replayed in draw code** | Recording a block is also refused while a frame records; replaying one is allowed and costs 16 bytes of queue per object |
| **A matrix that changes per frame comes from a ring** (`model_frame_matrix()`), `ENGINE_FB_COUNT` frames deep | Tiny3D reads a matrix when the RSP runs the draw, up to two frames after the CPU wrote it. With one slot per object the console drew 119 of 119 frames with another frame's matrix; a ring of the framebuffer count is clean |
| **A pass sets the whole RDP mode at its start and ends with `tmem_invalidate()`** (`model_pass_begin()` / `model_pass_end()`) | Tiny3D loads its own textures; without telling the engine's texture-memory owner, the next CPU-path texture that looks resident shows Tiny3D's texels (seen in the spike) |
| **The camera's matrices are copied, not rebuilt**, and depth is scaled to the camera's near and far planes | That is what makes the two paths agree to the pixel |
| **A model's textures load when the model loads, and its memory is freed after the frames in flight** (`engine_call_after_rdp()`) | Tiny3D would otherwise read a file at the first draw and free memory the RSP still reads |
| **Few passes per frame: group objects by path** | Each pass costs a mode set and empties the texture-memory owner's knowledge |

## How it is built

Since T1:

- **The dependency** is the git submodule `external/tiny3d`, pinned by commit. `tools/t3d_build.sh` builds it in the libdragon container with Tiny3D's own Makefiles and installs nothing, so the container stays as every other build expects it.
- **The switch** is `make T3D=1` for any game (its own build folder and ROM name, e.g. `engine-debug-t3d.z64`, so a twin without Tiny3D can sit beside it), or `GAME_T3D := 1` in a game's `game.mk` for a game that draws with it. Only then are `src/model/` and Tiny3D compiled and linked; `examples/minimal` builds without them.
- **Placement.** The engine pins its render code and data to fixed cache positions, and a library linked in the middle would move everything behind it. Tiny3D and the module are therefore linked last in every section. A build that switches Tiny3D on and never calls it is byte-identical to its twin. With the module linked, the pinned code and data and the hot map are unchanged and the only code that moves is a group of cold maths-library functions (`tools/layout_twin.py` checks it in CI); on the console that build benchmarks within ±0.2 % of its twin.
- **Cost of using it:** 32 KB of static RAM and 16 KB of ROM in the demo, 26.1 KB of heap for a scene that draws with it (its matrix ring and camera matrices, freed when the scene ends) and 1 KB for the run. Tiny3D's particle program is linked only if a game calls it.
- **The example** `examples/t3d` is one scene with the engine floor, a CPU-path pillar, a Tiny3D shape built in C and two models from Blender drawn through the model API (a lantern, and a water pane with a translucent, scrolling part); the guides quote it, and CI checks that the quotes are the file's code.

## Assets

A model for Tiny3D is authored in Blender with [Fast64](https://github.com/Fast-64/fast64) materials, exported as glTF binary with custom properties, and converted to `.t3dm` by Tiny3D's importer. Since T3 the conversion is part of the build ([ASSET_PIPELINE.md](ASSET_PIPELINE.md); Blender never runs in the build: the `.glb` is the committed source), and `tools/model_check.py` refuses at build time what would crash or misdraw on the console: 23 rules, each with a message that names the Blender setting to change, and a budget file per game. One Blender unit is 64 engine units. Tested with Blender 5.2.2 and Fast64 2.6.1 ([BLENDER_SETUP.md](BLENDER_SETUP.md)). The first three rules came out of the spike's hand-made model:

1. A texture may repeat or mirror only along a side that is a power of two; libdragon asserts at load otherwise (this stopped a console run once).
2. Every tile field of a Fast64 material must be set explicitly: Blender stores only properties that were set, and the importer reads some without defaults.
3. The material's texture format must be the sprite's; left at the default, Fast64's own texture-memory check fails the export.

What the route could not do at T3, and what the model API (T4) made of it: a texture scrolls from code (`model_set_scroll()`, a per-draw offset Tiny3D adds to the coordinates; the importer still does not read Fast64's UV scroll); translucent materials draw without depth writes after everything opaque (`model_draw_translucent()`), not yet sorted against each other (T5a); baked vertex colours show as authored in an unlit pass (`NULL` as the light); fog is bridged, the same fraction at the same depth as the CPU path. Still not possible: shadows and colliders from a model (T5b), skinned and animated models (Phase 5).

## Limits to plan around

- **Budgets are in RDP time, not triangles.** The second showcase will be budgeted in screens of fill per material class before anything is modelled.
- **Lighting differs.** Tiny3D lights per vertex, diffuse only (an ambient colour and up to seven lights); the CPU path has flat or smooth Blinn-Phong with a specular highlight. Environments will lean on baked vertex colour.
- **No shadows or collision from Tiny3D geometry yet** (T5b), and no skeletal animation in this phase.
- **The reference numbers are on the Unleashed+ overclock.** With the console's overclock off the same ROM needs 44–65 % more CPU time and about twice the RDP time ([BENCHMARKS.md](BENCHMARKS.md), "Phase 3 · S14"), so a 60 FPS target set here does not carry over to stock timing.
- **Coplanar surfaces from the two paths z-fight**; put a surface on one path.

## How the work is run

Each stage is developed by an agent in its own git worktree against a written brief, reviewed by a second agent that did not write it, integrated as one commit, and accepted only after an unattended chain of ROMs on the Analogue 3D that starts with an anchor of the tree before. A stage's commit carries its docs, its README change and its roadmap row. Through the whole phase the CPU path must stay what it is: the same pinned layout, bit-identical RDP output for plain materials (a golden capture of 24 benchmark steps), and benchmarks within ±1 % in a build that links Tiny3D.

**Next:** T4's console sitting (the model API against the build before it, the bridges' pictures on the console), then T5a and T5b (many and large models; shadows and colliders from models) beside the second showcase's grey-box.

## Where things are

| What | Where |
|---|---|
| The plan, the spike's eleven answers, risks | [ROADMAP_v2.md](ROADMAP_v2.md) §8 |
| The spike's measurements and CSVs | [BENCHMARKS.md](BENCHMARKS.md) "Phase 4 · T0"; `docs/benchmarks/2026-12-04-p4-t0-*` |
| The spike's code (`examples/t0spike`, with the Blender export script) | the local branch `stage/t0`; a throwaway, never merged |
| The guide, the example, the module | [RENDER_PATHS.md](RENDER_PATHS.md); `examples/t3d/`; `src/model/` |
| T1's measurements | [BENCHMARKS.md](BENCHMARKS.md) "Phase 4 · T1"; `docs/benchmarks/2026-12-05-p4-t1-*` |
| The asset route, the checker's rules, Blender and Fast64 setup | [ASSET_PIPELINE.md](ASSET_PIPELINE.md); [BLENDER_SETUP.md](BLENDER_SETUP.md); `tools/model_check.py`, `tools/blender_model_export.py`, `assets/blender/model_template.py` |
| What libdragon itself does that the integration works around | [LIBDRAGON_FINDINGS.md](LIBDRAGON_FINDINGS.md) |
| What Tiny3D and its importer do that the engine and the asset checker work around | [TINY3D_FINDINGS.md](TINY3D_FINDINGS.md) |

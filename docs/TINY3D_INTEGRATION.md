# Tiny3D Integration: Where It Stands and How It Works

[Tiny3D](https://github.com/HailToDodongo/tiny3d) (MIT) is an RSP microcode and C library for libdragon that moves vertex transform, lighting and triangle setup from the CPU to the RSP. This engine is adding it as a **second, optional render path** beside its own CPU renderer: a game switches it on at build time, a game that does not is unchanged, and one scene can draw with both. This page says how far that work is, what has been proven on the console, how the two paths fit into one frame, and what comes next. It is updated when a stage lands.

- The plan with every stage's acceptance: [ROADMAP_v2.md](ROADMAP_v2.md) §8.
- The measurements: [BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · T0".
- The developer's guide ("CPU rendering or Tiny3D: which and how", `docs/RENDER_PATHS.md`) arrives with stage T1 and grows stage by stage.

**Status on 2026-12-04, late evening:** the spike (T0) passed on the Analogue 3D. The build integration (T1) is written on its stage branch and passes CI there; it has not been reviewed, integrated or run on the console yet. Nothing of Tiny3D is on `main` except this plan and the spike's results.

## The stages

| Stage | What it delivers | Status |
|---|---|---|
| T0 · Spike | A throwaway game that draws with Tiny3D inside the engine's frame queue, to answer eleven questions before anything is designed | ✔ passed on the console 2026-12-04: go, no libdragon upgrade needed |
| T1 · Build integration | Tiny3D as a pinned submodule, `make T3D=1` / `GAME_T3D := 1`, the module `src/model/` (start, a pass, per-frame matrices), the example game `examples/t3d`, CI, the guide's first sections | built on its stage branch, CI green there; review, integration and the console comparison are next |
| T2 · Measurement | RSP time per frame, Bench = T3D, the cost table (geometry, lights, fill classes) | planned |
| T3 · Asset pipeline | Blender + Fast64 → `.glb` → `.t3dm` in the build, `tools/model_check.py` with a budget per game | planned (one model went through by hand in T0) |
| T4 · Model API | `model_load` / `model_free`, a scene object that draws a model, light and fog bridges | planned |
| T5a, T5b | Many and large models (instances, LOD, culling by a BVH); shadows and colliders from models | planned |
| E0–E3 · Showcase 2 | A large environment at 60 FPS: concept and budget sheet (approved by the owner before modelling), grey-box, art, exit | planned |

## What the spike proved

All on the Analogue 3D (3Dos 1.7.0, Unleashed+), with Tiny3D `main` at `2f509c4` (v1.0.0) and libdragon at the engine's pin, both unpatched:

- **It builds and links as it is**, and its headers compile in the engine's `gnu17` build with warnings as errors.
- **It draws inside the frame queue.** Ten minutes with music: 36,240 frames, none late or torn, no audio gap, no RSP crash. Ten scene resets leak 0 bytes. The whole sequence runs with 4 MB of RAM.
- **Both paths draw into one frame and agree.** A pillar drawn by each covers the same pixels, with depth within about 1.5 world units at a distance of 450.
- **The CPU cost falls to about an eighth.** 64 pillars: 14.59 ms of CPU a frame on the CPU path, 1.96 ms on Tiny3D, both at 60 FPS.
- **The RDP becomes the limit.** It is busy 8.4 ms for those 64 pillars on either path; 128 pillars need 3 ms of CPU and still drop to 53.5 FPS. RDP anti-aliasing adds half again.
- **A model from Blender works**: a lantern with two Fast64 materials, exported as `.glb`, converted by Tiny3D's `gltf_to_t3d` unchanged.

Not answered yet: how long the RSP takes (T2 builds the measurement), how the two paths' lighting looks side by side, and behaviour at the near plane (T4).

## How the two paths share a frame

These are the rules the spike established. T1 turns them into the module `src/model/`; the names below are that stage's and are provisional until T4.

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

As written on T1's stage branch (not yet on `main`):

- **The dependency** is the git submodule `external/tiny3d`, pinned by commit. `tools/t3d_build.sh` builds it in the libdragon container with Tiny3D's own Makefiles and installs nothing, so the container stays as every other build expects it.
- **The switch** is `make T3D=1` for any game (its own build folder and ROM name, e.g. `engine-debug-t3d.z64`, so a twin without Tiny3D can sit beside it), or `GAME_T3D := 1` in a game's `game.mk` for a game that draws with it. Only then are `src/model/` and Tiny3D compiled and linked; `examples/minimal` builds without them.
- **Placement.** The engine pins its render code and data to fixed cache positions, and a library linked in the middle would move everything behind it. Tiny3D and the module are therefore linked last in every section. In the stage's own check the demo with Tiny3D linked has all 3,583 symbols at the addresses of its twin without it; the console comparison (benchmarks within ±1 % of the twin) is still to run.
- **Cost of switching it on** (the stage's figures, to be confirmed at integration): about 32 KB of static RAM and 16 KB of ROM in the demo, and 26.6 KB of heap for a scene that draws with it.
- **The example** `examples/t3d` is one scene with the engine floor, a CPU-path pillar and a Tiny3D shape built in C; the guide quotes it, and CI checks that the quotes are the file's code.

## Assets

A model for Tiny3D is authored in Blender with [Fast64](https://github.com/Fast-64/fast64) materials, exported as glTF binary with custom properties, and converted to `.t3dm` by Tiny3D's importer. One model has gone this way, by hand, with Blender 5.2.2 and Fast64 2.6.1. Stage T3 puts the conversion into the build (Blender never runs in the build: the `.glb` is the committed source) and adds a checker. Three rules it will enforce came out of that first model:

1. A texture may repeat or mirror only along a side that is a power of two; libdragon asserts at load otherwise (this stopped a console run once).
2. Every tile field of a Fast64 material must be set explicitly: Blender stores only properties that were set, and the importer reads some without defaults.
3. The material's texture format must be the sprite's; left at the default, Fast64's own texture-memory check fails the export.

## Limits to plan around

- **Budgets are in RDP time, not triangles.** The second showcase will be budgeted in screens of fill per material class before anything is modelled.
- **Lighting differs.** Tiny3D lights per vertex, diffuse only (an ambient colour and up to seven lights); the CPU path has flat or smooth Blinn-Phong with a specular highlight. Environments will lean on baked vertex colour.
- **No shadows or collision from Tiny3D geometry yet** (T5b), and no skeletal animation in this phase.
- **The reference numbers are on the Unleashed+ overclock.** With the console's overclock off the same ROM needs 44–65 % more CPU time and about twice the RDP time ([BENCHMARKS.md](BENCHMARKS.md), "Phase 3 · S14"), so a 60 FPS target set here does not carry over to stock timing.
- **Coplanar surfaces from the two paths z-fight**; put a surface on one path.

## How the work is run

Each stage is developed by an agent in its own git worktree against a written brief, reviewed by a second agent that did not write it, integrated as one commit, and accepted only after an unattended chain of ROMs on the Analogue 3D that starts with an anchor of the tree before. A stage's commit carries its docs, its README change and its roadmap row. Through the whole phase the CPU path must stay what it is: the same pinned layout, bit-identical RDP output for plain materials (a golden capture of 24 benchmark steps), and benchmarks within ±1 % in a build that links Tiny3D.

**Next:** T1's review, integration and console comparison; then T2 (measurement) and T3 (assets) in parallel, with the second showcase's concept and budget sheet put to the owner for approval before any modelling.

## Where things are

| What | Where |
|---|---|
| The plan, the spike's eleven answers, risks | [ROADMAP_v2.md](ROADMAP_v2.md) §8 |
| The spike's measurements and CSVs | [BENCHMARKS.md](BENCHMARKS.md) "Phase 4 · T0"; `docs/benchmarks/2026-12-04-p4-t0-*` |
| The spike's code (`examples/t0spike`, with the Blender export script) | the local branch `stage/t0`; a throwaway, never merged |
| T1's work in progress | the local branch `stage/t1` |
| What libdragon itself does that the integration works around | [LIBDRAGON_FINDINGS.md](LIBDRAGON_FINDINGS.md) |

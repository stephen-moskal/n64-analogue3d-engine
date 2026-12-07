# Where the project stands, and how to pick it up again

Written 2026-12-07, at the start of a development break. It is the first page to read when work resumes, by the owner or by anyone else: what is finished, what the engine can do today and where its use is documented, what is open, and the steps from a cold machine back to a measured build. The plan for what comes next is [PHASE5_PLAN.md](PHASE5_PLAN.md); the full record is [ROADMAP_v2.md](ROADMAP_v2.md) and [BENCHMARKS.md](BENCHMARKS.md).

## In short

A Nintendo 64 homebrew engine on libdragon, verified stage by stage on an Analogue 3D. **Phases 0 to 4 of the roadmap are complete** (the last, Tiny3D as a second render path and the shrine valley, closed on 2026-12-06), and two stages after it, blended shadows (SH1) and shadows near and far (SH2), are done and measured on the console (2026-12-07). `main` holds all of it, CI is green, nothing is in progress. **Phase 5 (animation and characters) is planned and not started.**

## What is done

| Phase | What it delivered | Record |
|---|---|---|
| v1, Features 1 to 10 | meshes, scenes, camera, collision, physics, lighting and shadows, billboards, particles, fog and sky, audio, input, menu, text | [ROADMAP.md](ROADMAP.md) |
| 0 · Environment | the Windows 11 toolchain, ares and the console both logging | ROADMAP_v2 §4, [SETUP.md](SETUP.md) |
| 1 · Developer tooling | debug and release builds, profiler, statistics, memory and frame-time pages, RDP counters and capture, the benchmark scene, host tests, CI | ROADMAP_v2 §5 |
| 2 · Engine hardening | the libdragon upgrade, the sound module, the UI core and dialogs, the engine core and frame pacing, the render path pinned to fixed cache positions, input for four players | ROADMAP_v2 §6 |
| 3 · Graphics on the CPU path | the frame queue, the vertex cache, runtime meshes from Blender, the sky panorama and colour grades, levels of detail, animated lights, smooth shading, texture formats and the TMEM owner, sprite sheets, transparency and decals, material effects, the Showcase scene, the engine/game boundary and `make GAME=<dir>` | ROADMAP_v2 §7 |
| 4 · Tiny3D | a second, optional render path with transform and lighting on the RSP; models from Blender through Fast64 and glTF; the model API, scenery and instance tables; every Fast64 material class; nine texel formats and palettes; baked light and light probes; terrain and the walker; shadows and colliders of models; the shrine valley, a 7,300-triangle environment at 60 FPS, as the demo's default scene | ROADMAP_v2 §8, [TINY3D_INTEGRATION.md](TINY3D_INTEGRATION.md) |
| After the exit: SH1, SH2 | shadows that darken the ground instead of covering it, soft blobs, six valley styles; a clipped projection for long shadows beside the camera and a fade by distance. All opt-in; the default build is the Phase 4 exit's | BENCHMARKS.md, "SH1: blended shadows", "SH2: shadows near and far" |

Size at the pause: the engine (every directory of `src/` but `src/scenes/`) is 103 `.c` files and 99 headers, about 36,800 lines (`src/debug/` 3,050 of them, the Tiny3D module `src/model/` 5,240); the demo game (`src/main.c`, `src/scenes/`) 34 `.c` files and 22 headers, about 15,300 lines; five example games; 51 host test files with 13,669 checks; 41 tools; 51 documents in `docs/`.

## What the engine does today, and where its use is written down

Start with [GETTING_STARTED.md](GETTING_STARTED.md) (the minimal example game read line by line, then a game of your own), then [INDEX.md](INDEX.md) (the documentation by task: "I want to ..." with the page and the recipe). [EXTENDING.md](EXTENDING.md) holds the step-by-step recipes, [CONFIG.md](CONFIG.md) every limit and option and what is safe to change, [RENDER_PATHS.md](RENDER_PATHS.md) which render path to use for what and what each thing costs.

| Area | What a game can use | Read |
|---|---|---|
| A game on the engine | `make GAME=<dir>`: its own sources, assets, title and ROM; `EngineConfig`; scenes with a lifecycle, transitions and a soft reset | [GETTING_STARTED.md](GETTING_STARTED.md), [ENGINE.md](ENGINE.md), [SCENE_SYSTEM.md](SCENE_SYSTEM.md) |
| Drawing on the CPU path | meshes built in C or loaded from Blender, flat and smooth shading, specular, levels of detail, instance tables, transparency, decals, material effects (repeat, scroll, detail, mip levels, flipbooks) | [RENDERING.md](RENDERING.md), [MESH_SYSTEM.md](MESH_SYSTEM.md), [LOD.md](LOD.md) |
| Drawing with Tiny3D | models from Blender, scenery of many parts with culling and levels of detail, instance tables, every Fast64 material class, outlines and cel shading | [RENDER_PATHS.md](RENDER_PATHS.md), [MODELS.md](MODELS.md), [MATERIALS.md](MATERIALS.md), [ASSET_PIPELINE.md](ASSET_PIPELINE.md), [LARGE_SCENES.md](LARGE_SCENES.md) |
| Light | sun, four point lights (animated), baked vertex light and light probes, fog and sky, seven atmosphere presets, colour grades | [LIGHTING.md](LIGHTING.md), [LIGHT_ANIM.md](LIGHT_ANIM.md), [SKY.md](SKY.md) |
| Shadows | blobs (square, round, soft), projected shadows, on the floor, on terrain and box tops, of models through proxies; blended passes, the clipped projection, the fade by distance | [LIGHTING.md](LIGHTING.md), [MODELS.md](MODELS.md) |
| Textures | sixteen slots, nine texel formats, palettes (swap, cycle, tint), the TMEM owner, sprite sheets | [TEXTURES.md](TEXTURES.md), [SPRITE_ANIM.md](SPRITE_ANIM.md) |
| Sprites and particles | billboards (static and animated), a 128-particle pool with blend modes and textured particles | [BILLBOARDS.md](BILLBOARDS.md), [PARTICLES.md](PARTICLES.md) |
| The world | sphere and box colliders, rays, layer masks; height-field terrain with posts and boxes; the walker; physics bodies with resting contact; orbital, fixed and follow cameras with collision | [COLLISION.md](COLLISION.md), [TERRAIN.md](TERRAIN.md), [PHYSICS.md](PHYSICS.md), [CAMERA.md](CAMERA.md) |
| Input | actions per player from context stacks, four players, rumble, measured lag | [INPUT.md](INPUT.md) |
| Sound | a sound bank per game, two crossfading music slots, eight prioritised effect voices, positional sound | [AUDIO.md](AUDIO.md) |
| Interface | text in the engine's and the game's fonts, cached text layers, HUD panels, three styles, the Start menu driven by an option table, dialog boxes from JSON | [UI.md](UI.md), [MENU_SYSTEM.md](MENU_SYSTEM.md), [DIALOG.md](DIALOG.md) |
| Display | frame-rate caps, VI filter and gamma options, latency modes | [DISPLAY.md](DISPLAY.md), [ENGINE.md](ENGINE.md) |
| Measuring | profiler slots, overlay pages, the RSP's clock, RDP counters and capture, benchmark kinds with boot playlists, pictures from the console, unattended console chains | [PROFILING.md](PROFILING.md), [DEBUGGING.md](DEBUGGING.md), [BENCHMARKS.md](BENCHMARKS.md) |

**Not in the engine:** any animation beyond sprites, flipbooks, scrolls, palettes and lights (no skeletons, no animated models); a character controller; an entity pattern; saving; game logic. The one list of what is not built, with the rule each item leaves in force, is [RENDER_PATHS.md](RENDER_PATHS.md#what-is-not-built-and-the-rule-until-it-is).

**What runs:** `libdragon make` builds the demo (it boots into the shrine valley, drawn with Tiny3D; the Start menu's Debug tab switches to the Showcase, the Legacy scene, the mesh viewer and the benchmark); `libdragon make T3D=0` the demo on the CPU path alone. Five example games, each small enough to read whole: `examples/minimal` (the starting point), `examples/t3d` (both paths in one frame, a model, shadows), `examples/terrain`, `examples/materials`, `examples/lighting` (`libdragon make GAME=examples/<name>`). Every build command is in [CLAUDE.md](../CLAUDE.md), "Build & Deploy".

## The state of the repository

- **`main`** holds everything (head at the pause: the commit that adds this page; before it `deb989b`, SH2's results). The owner pushes; local `main` was level with `origin/main` on 2026-12-07.
- **Pins:** libdragon `39d0d6096` (the `preview` branch, submodule `libdragon/`), Tiny3D `2f509c4` (submodule `external/tiny3d`). What was found in both and not reported upstream, by the owner's decision: [LIBDRAGON_FINDINGS.md](LIBDRAGON_FINDINGS.md), [TINY3D_FINDINGS.md](TINY3D_FINDINGS.md).
- **Toolchain as last used:** the Docker image `ghcr.io/dragonminded/libdragon:preview` at digest `sha256:bbc663285582d0d64a6f53416cdc9735be7ca63d58228e2d75e673de7a35b21f` (created 2026-09-14): GCC 16.2.0, binutils 2.45, Python 3.10.12; the `libdragon` CLI 12.2.1; ares v148. `:preview` is a moving tag: see step 2 below.
- **The console as last measured:** Analogue 3D, 3Dos 1.7.0, the Unleashed+ overclock (the benchmark reference mode, D41), a SummerCart64 on COM3.
- **References:** the Phase 5 start reference is `docs/benchmarks/2026-12-06-p4-exit-default-<kind>-bootbench-debug-a3d.csv` (the default build) with `...-exit-plain-...` (`T3D=0`) beside it; the golden RDP capture is `docs/benchmarks/2026-12-03-p3-d45-mesh-rdplog-ares.csv`.
- **Budgets at the pause:** static RAM 988 of 1,024 KB in the default build with 2,232 bytes of code before a 16 KB step; heap 1,264,024 of 1,572,864 bytes at the valley's tour stop; the valley's tightest view 12.27 of 13.3 ms of RSP span.
- **On the development machine only** (not in the repository): the branch `stage/t0` (the Tiny3D spike's throwaway game, `examples/t0spike`), one integration worktree `.claude/worktrees/w11`, and the build folders with every sitting's ROMs and logs under `build/`. The records that matter are committed under `docs/benchmarks/`.

## What is open

Decisions waiting for the owner are listed with what is known in [PHASE5_PLAN.md](PHASE5_PLAN.md#7-decisions-for-the-owner-when-work-resumes). Beside them:

| Item | State | Where |
|---|---|---|
| The default build's cold code paths (billboards +9 to +16 % against the `T3D=0` build, terrain queries, the Start menu) | Phase 4's one exit finding, left open by decision: the layout stage's first task | BENCHMARKS.md, "Phase 4 · E3 exit" |
| The default build drops the gate posts' shadows beside the camera; shadows appear abruptly at 24 units | fixed by SH2 in builds given `make VALLEY_SHADOW=<n>` only; into the default build with the layout stage | BENCHMARKS.md, "SH2: shadows near and far" |
| SH2's fixes and the Depth style at the TV | on the console on 2026-12-07, not judged before the break | [SHOWCASE2.md](SHOWCASE2.md) |
| A caster's change between a blob and a projection pops | not built; two approaches written down | [SHOWCASE2.md](SHOWCASE2.md) |
| The hold released after the Z clear (`make HOLD_RELEASE=1`) | experimental, off, not soaked: do not enable it in a game | [ENGINE.md](ENGINE.md) |
| The Phase 4 exit's release ROM on the console | built, never run (a release ROM sends no log and needs the reset button); rebuild it with `libdragon make BUILD=release` | — |
| The heap items of the defect register | open, small | ROADMAP_v2 §6.3 |

## Picking it up again

1. **Read** this page, [PHASE5_PLAN.md](PHASE5_PLAN.md), then [CLAUDE.md](../CLAUDE.md) (the rules that cost a day when forgotten: "Repository Gotchas", "Critical Hardware Rules", "Parallel Work") and [WORKFLOW.md](WORKFLOW.md).
2. **The toolchain.** Start Docker, then from the repository's root `git submodule update --init` and `libdragon install` ([SETUP.md](SETUP.md); on Windows the LF settings of its step 6). If Docker pulled a newer `:preview` image than the digest above, the compiler may have changed, and with it code sizes and the pinned layout: `tools/hot_text.py` and `hot_data.py` in CI will say so. Either pull the old image by its digest or treat the new one as a toolchain upgrade stage with its own re-baseline.
3. **Build and check.** `libdragon make clean`, `libdragon make`, then `libdragon exec bash tools/ci_build.sh`: it must end `CI build OK` with no warning before anything is changed. Run the ROM in ares (`tools\ares_run.ps1`).
4. **The console.** Note its firmware and overclock setting first ([BENCHMARKS.md](BENCHMARKS.md): the reference is 3Dos 1.7.0 with Unleashed+). Then run the unchanged tree's benchmark ROMs as a chain (`tools\a3d_run.ps1`; the playlists are in CLAUDE.md, "Build & Deploy") and compare with the Phase 4 exit's CSVs (`tools/bench_compare.py`). If they agree, the references hold. If the firmware or the figures moved, this sitting is the new reference: a result is only ever compared with a run of the same sitting.
5. **Decide** the open decisions of the plan (D1 to D7), the shadow style and the RAM budget first: the layout stage needs both.
6. **Start stage L**, the layout stage ([PHASE5_PLAN.md](PHASE5_PLAN.md#3-stage-l-the-layout-stage-first-alone-in-its-wave)), in a fresh worktree (`git worktree add .claude/worktrees/<id> -b stage/<id> main`, `bash tools/wt.sh <id> seed`).

Working with Claude Code: the stage developer and reviewer agents are defined in `.claude/agents/`, the process in [WORKFLOW.md](WORKFLOW.md) and CLAUDE.md, "Parallel Work". Everything a new session needs is in the repository; nothing depends on notes outside it.

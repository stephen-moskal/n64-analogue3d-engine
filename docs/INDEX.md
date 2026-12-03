# Documentation Index

Where to read for a task, which parts of the source tree are the engine and which are the demo game, and what every document is for. As of 2026-12-03 (Phase 3, Wave 4).

**Start here.** [README.md](../README.md) says what the engine is and what the ROM shows; [SETUP.md](SETUP.md) gets the toolchain running; [WORKFLOW.md](WORKFLOW.md) is the daily build, run and test loop; [ARCHITECTURE.md](ARCHITECTURE.md) is the overview of the hardware, the frame and the modules; [EXTENDING.md](EXTENDING.md) holds the step-by-step recipes. Read [Engine or game](#engine-or-game-the-source-tree) below before planning your own game: the engine and the demo are not yet separable. A `GETTING_STARTED.md` walk-through comes with the minimal example game the roadmap plans (§7.8, work package WC6).

## By task

"Recipe" is the step-by-step in [EXTENDING.md](EXTENDING.md); "no recipe yet" names the page that comes closest (recipes for these are planned, ROADMAP_v2 §7.8 F32).

| I want to … | Read | Recipe |
|---|---|---|
| build the ROM and run it in ares or on the console | [SETUP.md](SETUP.md), [WORKFLOW.md](WORKFLOW.md#build-cycle) | — |
| add a scene | [SCENE_SYSTEM.md](SCENE_SYSTEM.md#defining-a-scene) (lifecycle, objects, transitions) | [Add a scene](EXTENDING.md#add-a-scene) |
| boot the game into my own scene | [ENGINE.md](ENGINE.md#using-it), `src/main.c` (the `scene_manager_switch()` before `engine_run()`) | no recipe yet: [ENGINE.md](ENGINE.md#using-it) |
| draw a mesh made in Blender | [BLENDER_MCP.md](BLENDER_MCP.md#runtime-meshes), [MESH_SYSTEM.md](MESH_SYSTEM.md#runtime-meshes-phase-3-s4) (`mesh_load()`, the rules, MSH1), [VIEWER.md](VIEWER.md) (look at it first) | [Add a Blender mesh](EXTENDING.md#add-a-blender-mesh) |
| build a mesh in C | [MESH_SYSTEM.md](MESH_SYSTEM.md#building) | [Add a mesh](EXTENDING.md#add-a-mesh) |
| give a mesh levels of detail | [LOD.md](LOD.md#chains-from-files) | no recipe yet: [LOD.md](LOD.md#selection) |
| draw many objects fast | [HARDWARE.md](HARDWARE.md#cpu-caches-and-code-placement), `src/engine/instance_table.h`, [SHOWCASE.md](SHOWCASE.md#placement-the-hot-loop) (a table-driven scene), [TEXTURES.md](TEXTURES.md#draw-order-by-texture) | no recipe yet (F31): [SHOWCASE.md](SHOWCASE.md#drawing-many-objects-a-decision-guide) (a decision guide), [SHOWCASE.md](SHOWCASE.md#how-a-scene-like-this-is-built) |
| texture it | [TEXTURES.md](TEXTURES.md) (slots, RGBA16 or CI4, the TMEM owner) | [Add a texture](EXTENDING.md#add-a-texture) |
| light it: sun, ambient, point lights | [LIGHTING.md](LIGHTING.md#lighting-lightconfig) | no recipe yet: [LIGHTING.md](LIGHTING.md#a-minimal-lit-scene) |
| shade it smooth (Gouraud) | [RENDERING.md](RENDERING.md#smooth-shading-gouraud), [MESH_SYSTEM.md](MESH_SYSTEM.md#material) | no recipe yet: [LIGHTING.md](LIGHTING.md#smooth-shading-what-changes) |
| make a light flicker or move | [LIGHT_ANIM.md](LIGHT_ANIM.md) | no recipe yet: [LIGHT_ANIM.md](LIGHT_ANIM.md#types) |
| add shadows and the floor | [LIGHTING.md](LIGHTING.md#shadows), [LIGHTING.md](LIGHTING.md#the-floor) | no recipe yet: [LIGHTING.md](LIGHTING.md#a-minimal-lit-scene) |
| add fog and a sky | [LIGHTING.md](LIGHTING.md#atmosphere-fog-and-the-sky), [SKY.md](SKY.md) (the panorama) | no recipe yet: [SKY.md](SKY.md#use-it-in-your-scene), [LIGHTING.md](LIGHTING.md#a-minimal-lit-scene) |
| colour-grade the picture or fade between scenes | [LIGHTING.md](LIGHTING.md#colour-grade-and-fade), [SKY.md](SKY.md#colour-grade), [SCENE_SYSTEM.md](SCENE_SYSTEM.md#transitions) | no recipe yet: [LIGHTING.md](LIGHTING.md#colour-grade-and-fade) |
| add particles (fire, smoke, sparks) | [PARTICLES.md](PARTICLES.md#effect-definitions) | no recipe yet: [PARTICLES.md](PARTICLES.md#quick-start) |
| add billboards (trees, markers) | [BILLBOARDS.md](BILLBOARDS.md#adding-billboards-to-a-scene) | no recipe yet: [BILLBOARDS.md](BILLBOARDS.md#quick-start) |
| animate a sprite sheet | [SPRITE_ANIM.md](SPRITE_ANIM.md). Sheets load and play, but nothing draws them until Phase 3 S7b | [Add an animated sprite sheet](EXTENDING.md#add-an-animated-sprite-sheet) |
| move the camera | [CAMERA.md](CAMERA.md#camera-modes) | no recipe yet: [CAMERA.md](CAMERA.md#set-up-a-camera-for-your-scene) |
| play a sound or music | [AUDIO.md](AUDIO.md#api-audioh), [AUDIO.md](AUDIO.md#the-sound-bank) | [Add a sound](EXTENDING.md#add-a-sound) |
| read the controller | [INPUT.md](INPUT.md#quick-start) (actions, contexts, players) | [Add controls](EXTENDING.md#add-controls) |
| add a Start menu option | [MENU_SYSTEM.md](MENU_SYSTEM.md#settings) (the settings table) | [Add a Start menu item](EXTENDING.md#add-a-start-menu-item) |
| give my game its own options, menu sounds and Debug items | [MENU_SYSTEM.md](MENU_SYSTEM.md#engine-and-game-who-supplies-what) (what the engine does, what the game supplies), [MENU_SYSTEM.md](MENU_SYSTEM.md#your-own-options) (a two-tab table) | [Give your game its own options and Debug items](EXTENDING.md#give-your-game-its-own-options-and-debug-items) |
| offer the Start menu in my scene | [MENU_SYSTEM.md](MENU_SYSTEM.md#integration-in-this-engine) (the menu driver, `src/ui/menu_driver.h`) | [Add a scene](EXTENDING.md#add-a-scene) (the Start menu) |
| show text, a HUD, dialog | [UI.md](UI.md) ([HudPanel](UI.md#hudpanel), [UiLayer](UI.md#uilayer)), [DIALOG.md](DIALOG.md#quick-start) | [Add dialog](EXTENDING.md#add-dialog) |
| change the VI filter or gamma | [DISPLAY.md](DISPLAY.md#the-options) | — |
| change a limit, a build option or a runtime option | [CONFIG.md](CONFIG.md) (every limit and option: its value, where it is set, whether it is safe to change) | — |
| move things with physics | [PHYSICS.md](PHYSICS.md#integration-pattern), [SCENE_SYSTEM.md](SCENE_SYSTEM.md#colliders-and-physics-bodies) | no recipe yet: [PHYSICS.md](PHYSICS.md#quick-start) |
| test collisions, cast rays | [COLLISION.md](COLLISION.md#raycasting), [COLLISION.md](COLLISION.md#integration-with-scene-system) | no recipe yet: [COLLISION.md](COLLISION.md#quick-start) |
| measure performance | [PROFILING.md](PROFILING.md#at-a-glance), [BENCHMARKS.md](BENCHMARKS.md#benchmark-scene-p18) | [Add a profiler slot](EXTENDING.md#add-a-profiler-slot), [Add a stats counter](EXTENDING.md#add-a-stats-counter), [Add a benchmark kind](EXTENDING.md#add-a-benchmark-kind) |
| debug on the console | [DEBUGGING.md](DEBUGGING.md) (logs, the RDP validator, crashes, [remote restart and pictures](DEBUGGING.md#remote-restart-and-pictures-from-the-console)), [HARDWARE.md](HARDWARE.md#rdp-rules-consolidated) | [Add a Debug tab item](EXTENDING.md#add-a-debug-tab-item) |
| test pure logic on the PC | [DEBUGGING.md](DEBUGGING.md#unit-tests) | [Add a host unit test](EXTENDING.md#add-a-host-unit-test) |
| understand the cache layout (why code and data are pinned) | [HARDWARE.md](HARDWARE.md#cpu-caches-and-code-placement), [ENGINE.md](ENGINE.md), [MESH_SYSTEM.md](MESH_SYSTEM.md#geometry-placement-s91-d26) | [Add per-triangle render code](EXTENDING.md#add-per-triangle-render-code) |
| contribute a stage | [WORKFLOW.md](WORKFLOW.md#parallel-work-in-worktrees), [ROADMAP_v2.md](ROADMAP_v2.md#77-parallel-development) (waves, the decision rule), [ROADMAP_v2.md](ROADMAP_v2.md#64-hardening-test-plan) (the stage gate) | [Contributing a change](EXTENDING.md#contributing-a-change) |

## Engine or game: the source tree

The engine is meant to be the part a developer builds a game on, and the demo one game made with it. **Today the two are not separable**, and the honest summary of the 2026-12-03 audit ([ROADMAP_v2.md §7.8](ROADMAP_v2.md#78-the-engine-as-a-product-for-developers-audit-of-2026-12-03)) is that the tree is still the demo with an engine inside it:

- The engine does not build without the demo: the Makefile compiles every `src/*.c` and `src/*/*.c` into one ROM (F34). Since Wave 5 (WC5) no engine file includes the demo's code or uses its symbols, and CI keeps it so (`tools/check_boundary.sh`); engine files still hold demo data and assumptions (table below).
- `engine_init()` takes no configuration: it always starts audio, loads the demo's fonts and opens every sound effect of the demo's sound bank, asserting when a file is missing (F3).
- The demo's cube textures live in an engine directory (F14). Its option table, scene list, Debug items and menu sounds (WC5) and its sound bank (WC2) moved to `src/scenes/` in Wave 5: the engine takes them from the game (F1, F2, F4, F35, F36).
- Nothing can be switched off: every ROM links the benchmark, the mesh viewer and the Showcase (F34).
- The layout checkers in CI require the demo's, the benchmark's and the Showcase's pinned functions (F5).
- The engine's own pinned loop, `scene_draw_objects()`, calls each object's unpinned `on_draw` and holds at most 32 objects; there is no engine-owned pinned mesh-object draw, shadow-caster pass or instance-table loop (F6).

What works today: write your scenes in `src/scenes/` beside the demo's, use the engine's subsystems from them, and boot into your scene by changing the `scene_manager_switch()` before `engine_run()` in `src/main.c`. The work packages that remove these limits are scheduled in §7.7: WC2–WC8 in Wave 5, with WC1 folded into WC5.

| Directory | What it is |
|---|---|
| `src/engine/` | **engine**: init and the frame loop, the frame queue, pacing, display options, build constants, cache placement (`hot.h`, `hot_text.ld`, `hot_data.ld`), the pinned per-object table (`instance_table.h`) |
| `src/render/` | **engine**: camera, meshes (builder, loader, LOD, draw), lighting, shadows, floor, atmosphere, sky panorama, post-effects, textures and the TMEM owner, billboards, particles, animated lights, sprite-sheet animation |
| `src/scene/` | **engine**: scenes, objects, the scene manager, transitions |
| `src/input/` | **engine**: pads, players, action contexts, bindings |
| `src/audio/` | **engine**: the sound module; the game registers its own sound bank with `snd_set_bank()` (the demo's is `src/scenes/game_sounds.c/h`) |
| `src/ui/` | **engine**: text, the menu model and view, the settings module (options from a game's table), the menu driver (the Start menu in a scene), UI layers, styles, HUD panels, the text box |
| `src/dialog/` | **engine**: the dialog runner |
| `src/physics/`, `src/collision/` | **engine**: bodies, colliders, raycasts |
| `src/math/` | **engine**: `vec3.h` |
| `src/debug/` | **engine tooling**: Debug tab, profiler, stats, memory, frame time, overlay pages, RDP capture, Reset Soak and Menu Sweep, remote restart; compiled out of release builds where marked. The Debug tab takes the game's scenes and items by registration |
| `src/main.c` | **game**: the demo's `main()`: the Start menu, the scene manager, the scene switches |
| `src/scenes/` | **game**: the Showcase (`showcase_scene.c`, `showcase_view.c`), the Legacy scene (`demo_scene.c`, `demo_controls.c`, `demo_lod.c`, `demo_light_anim.c`, `demo_sky.c`, `demo_tour.c`), the mesh viewer (`viewer_scene.c`, `asset_view.c`), the benchmark (`benchmark_scene.c`, `bench_*.c`, `bench_kind.h`); and the demo's Start menu: `game_settings.c/h` (its options table), `game_menu.c/h` (building the menu, its sounds, its system options, its scenes and Debug items) |
| `assets/` | **game**: the demo's textures, sounds, fonts, dialog, meshes, sprite sheets and `.blend` sources |
| `tools/`, `tests/host/` | **engine tooling**: asset builders (`mesh_build.py`, `anim_build.py`, `dialog_build.py`), the Blender exporter, CI, layout checkers, benchmark and console scripts; host unit tests |

Engine files that still hold game data or game assumptions (each with its finding in §7.8):

| Finding | File | What is the game's |
|---|---|---|
| F3 | `src/engine/engine.c`, `src/ui/text.c`, `src/audio/audio.c` | `engine_init()` always starts audio and loads two fixed TTF fonts and every sound in the bank; `engine_run()` prints a fixed banner |
| F5 | `tools/hot_text.py`, `tools/hot_data.py`, `src/engine/hot_data.ld` | the layout checkers' roots are demo, benchmark and Showcase functions |
| F6 | `src/scenes/demo_scene.c`, `showcase_scene.c`, `benchmark_scene.c` | no engine-owned pinned draw loop for mesh objects, shadow casters or the instance table |
| F14, F37 | `src/render/texture.c`, `cube.c`, `billboard.c` | `texture_init()` loads the demo's six cube faces; `TEX_CUBE_*` slots; billboards and the cube assume 32×32 textures |
| F15 | `src/scenes/viewer_scene.c`, `asset_view.c` | the reusable mesh texture resolver lives in the viewer, and the Showcase borrows it |
| F16 | `src/render/floor.c/h`, `lighting.c` | one fixed floor (y −100, ±500, 10×10, two greys); `lighting_init()` repeats −100 and 80 ([LIGHTING.md](LIGHTING.md#the-floor)) |
| F17 | `src/render/camera.c` | orbit limits are file statics shared by every camera |
| F18 | `src/render/atmosphere_preset.c`, `sky_band.h` | the seven built-in presets and the panorama's default haze range are tuned to the demo's world scale. Since Wave 5 a game defines its own `AtmospherePreset` and applies it in one call (`scene_apply_atmosphere()`, `atmosphere_apply()`), and sets its own haze range (`sky_haze_set_range()`): [LIGHTING.md](LIGHTING.md#presets) |
| F19 | `src/ui/text.c/h` | the four engine fonts loaded at boot include the demo's two UI fonts (`monogram`, `at01`; which ones `engine_init()` loads is F3). Since Wave 5 a game loads its own into `FONT_GAME(n)` with `text_load_font()` and uses them in text, HUD lines and its own `UiStyle`: [UI.md](UI.md#fonts) |
| F34 | `Makefile` | every ROM links the benchmark, viewer and Showcase; the game's title and ROM names are in the shared Makefile |

## Every document

| Document | What it is for |
|---|---|
| [ARCHITECTURE.md](ARCHITECTURE.md) | the overview: N64 hardware, the libdragon stack, the module graph, boot and the frame, a summary of each subsystem, the source files |
| [AUDIO.md](AUDIO.md) | the sound module: music slots, sound-effect voices, positional sound, volumes, the sound bank, encodings, the mix's poll point and cost |
| [BENCHMARKS.md](BENCHMARKS.md) | how to run the benchmark and compare runs, and every measured result on the Analogue 3D, stage by stage |
| [BILLBOARDS.md](BILLBOARDS.md) | camera-facing textured quads: modes, API, adding them to a scene |
| [BLENDER_MCP.md](BLENDER_MCP.md) | driving Blender from Claude Code; exporting meshes (runtime JSON or C) and sprites from Blender |
| [CAMERA.md](CAMERA.md) | orbital, fixed and follow cameras, camera collision, the matrix pipeline, frustum culling, the math library |
| [COLLISION.md](COLLISION.md) | sphere and AABB colliders, layers, raycasts, overlap queries |
| [CONFIG.md](CONFIG.md) | every limit, build option and runtime option in one place: its value, where it is set, and whether it is safe to change or bound to the pinned cache layout |
| [DEBUGGING.md](DEBUGGING.md) | build variants, the Debug tab, Reset Soak and Menu Sweep, the screenshot tour, remote restart and pictures from the console, logs, the RDP validator and captures, crashes, unit tests |
| [DIALOG.md](DIALOG.md) | conversations written in JSON, the runner, game hooks, the text box |
| [DISPLAY.md](DISPLAY.md) | the VI filter and gamma options, how a change reaches the VI, their measured cost and look |
| [ENGINE.md](ENGINE.md) | the engine core: `engine_init()`, `engine_run()`, build constants, the frame, the frame queue, pacing, input latency |
| [EXTENDING.md](EXTENDING.md) | step-by-step recipes (scene, mesh, Blender mesh, texture, sprite sheet, menu item, controls, Debug item, profiler slot, stats counter, benchmark kind, host test, per-triangle code, sound, dialog) and the stage gate for contributions |
| [HARDWARE.md](HARDWARE.md) | the Analogue 3D and SummerCart64 setup, measured hardware facts, the RDP rules, the CPU caches and why the render path is pinned |
| [INDEX.md](INDEX.md) | this page |
| [INPUT.md](INPUT.md) | pads, players, actions, contexts and bindings, analog processing, rumble, input latency |
| [LIGHTING.md](LIGHTING.md) | the sun, ambient and point lights, shadows, the floor, fog and the sky gradient, the colour grade and fade: reference, call order, example, limits, cost |
| [LIGHT_ANIM.md](LIGHT_ANIM.md) | animated point lights: flicker, pulse, orbit, path; lights an option owns |
| [LOD.md](LOD.md) | mesh levels of detail: the distance metric, selection with hysteresis, chains from files, Bench = LOD |
| [MENU_SYSTEM.md](MENU_SYSTEM.md) | the tabbed menu's API and data model, the settings table, the Start menu in this engine |
| [MESH_SYSTEM.md](MESH_SYSTEM.md) | meshes: materials, the builder, `mesh_draw()`, the shape library, runtime meshes (JSON, MSH1, `mesh_load()`), geometry placement |
| [PARTICLES.md](PARTICLES.md) | particle effects: definitions, pool and emitters, API, the batch renderer, blend modes, cost |
| [PHYSICS.md](PHYSICS.md) | bodies, the semi-fixed timestep, gravity, bounce, resting contact, impulses, presets |
| [PROFILING.md](PROFILING.md) | the CPU profiler, stats counters, memory, frame time, RDP load, CSV rows |
| [RENDERING.md](RENDERING.md) | the pipeline: Z-buffer, RDP modes, triangle formats, the vertex transform and cache, culling, flat and smooth shading, alpha blending, the frame |
| [ROADMAP.md](ROADMAP.md) | the v1 roadmap: the delivery record of Features 1–10 (superseded) |
| [ROADMAP_v2.md](ROADMAP_v2.md) | the current plan: phases, stages and waves, acceptance numbers, the defect register, the developer-usability audit (§7.8) |
| [SCENE_SYSTEM.md](SCENE_SYSTEM.md) | scenes: definition, lifecycle, objects with colliders and bodies, flags, the scene manager, transitions, soft reset |
| [SETUP.md](SETUP.md) | setting up Windows 11 or macOS: Docker, the libdragon CLI, ares, SummerCart64 and its driver, line endings |
| [SHOWCASE.md](SHOWCASE.md) | the scene the game boots into: the courtyard, times of day, controls, the measured tour, its cost |
| [SKY.md](SKY.md) | the sky panorama band, its image contract, the colour grade presets, the bloom verdict, Bench = Sky |
| [SPRITE_ANIM.md](SPRITE_ANIM.md) | sprite sheets and the animation player (no renderer until S7b): source format, ANM1, loading, timing |
| [TEXTURES.md](TEXTURES.md) | textures: formats (RGBA16, CI4), the asset pipeline, slots, the TMEM owner and residency, draw order by texture |
| [UI.md](UI.md) | UI styles, cached text layers, primitives, the menu view, HUD panels, cost |
| [VIEWER.md](VIEWER.md) | the mesh viewer scene: looking at a mesh before it goes into a game, its counts, load cost and draw time; Bench = Assets |
| [WORKFLOW.md](WORKFLOW.md) | the build cycle, debugging, performance and tests, the asset pipeline, parallel work in git worktrees, hardware testing |

Also in `docs/`: `benchmarks/` (the committed benchmark captures, CSV) and `images/` (the README's screenshots). `CLAUDE.md` at the root is the project context for AI assistants: build commands and the gotchas that have bitten before.

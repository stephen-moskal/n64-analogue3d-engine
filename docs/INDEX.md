# Documentation Index

Where to read for a task, which parts of the source tree are the engine and which are the demo game, and what every document is for. As of 2026-12-03 (Phase 3, after Wave 5: the engine/game boundary).

**Start here.** [README.md](../README.md) says what the engine is and what the ROM shows; [SETUP.md](SETUP.md) gets the toolchain running; [GETTING_STARTED.md](GETTING_STARTED.md) then builds the minimal example game (`examples/minimal/`), reads its source with you and starts your own game from a copy of it; [WORKFLOW.md](WORKFLOW.md) is the daily build, run and test loop; [ARCHITECTURE.md](ARCHITECTURE.md) is the overview of the hardware, the frame and the modules; [EXTENDING.md](EXTENDING.md) holds the step-by-step recipes. [Engine or game](#engine-or-game-the-source-tree) below says which files are which and what a game of its own still cannot do.

## By task

"Recipe" is the step-by-step in [EXTENDING.md](EXTENDING.md); "no recipe yet" names the page that comes closest (recipes for these are planned, ROADMAP_v2 §7.8 F32).

| I want to … | Read | Recipe |
|---|---|---|
| build the ROM and run it in ares or on the console | [SETUP.md](SETUP.md), [WORKFLOW.md](WORKFLOW.md#build-cycle) | — |
| start a game of my own | [GETTING_STARTED.md](GETTING_STARTED.md) (the minimal example game, read line by line; `make GAME=<dir>`) | [Start a new game](EXTENDING.md#start-a-new-game) |
| choose what the engine sets up (audio, fonts, the display at boot) | [ENGINE.md](ENGINE.md#configuration-engineconfig) (`engine_init_ex()`, `EngineConfig`) | — |
| add a scene | [SCENE_SYSTEM.md](SCENE_SYSTEM.md#defining-a-scene) (lifecycle, objects, transitions) | [Add a scene](EXTENDING.md#add-a-scene) |
| boot the game into my own scene | [GETTING_STARTED.md](GETTING_STARTED.md#starting-the-engine), [ENGINE.md](ENGINE.md#using-it) (the `scene_manager_switch()` before `engine_run()`) | [Start a new game](EXTENDING.md#start-a-new-game) |
| know what a scene must set up, what the engine resets between scenes and what persists | [SCENE_SYSTEM.md](SCENE_SYSTEM.md#what-a-scene-starts-from) (`scene_init()`, `Scene.inherit`), [SCENE_SYSTEM.md](SCENE_SYSTEM.md#scene-lifecycle) | [Add a scene](EXTENDING.md#add-a-scene) (its gotchas) |
| draw a mesh made in Blender | [BLENDER_MCP.md](BLENDER_MCP.md#runtime-meshes), [MESH_SYSTEM.md](MESH_SYSTEM.md#runtime-meshes-phase-3-s4) (`mesh_load()`, the rules, MSH1), [VIEWER.md](VIEWER.md) (look at it first) | [Add a Blender mesh](EXTENDING.md#add-a-blender-mesh) |
| build a mesh in C | [MESH_SYSTEM.md](MESH_SYSTEM.md#building) | [Add a mesh](EXTENDING.md#add-a-mesh) |
| give a mesh levels of detail | [LOD.md](LOD.md#chains-from-files) | no recipe yet: [LOD.md](LOD.md#selection) |
| draw many objects fast | [RENDERING.md](RENDERING.md#drawing-many-objects) (the engine's pinned paths: scene objects, the instance tables `render/instance.h`, the shadow passes), [SCENE_SYSTEM.md](SCENE_SYSTEM.md#how-objects-are-drawn), [TEXTURES.md](TEXTURES.md#draw-order-by-texture) | [Draw many objects](EXTENDING.md#draw-many-objects); [SHOWCASE.md](SHOWCASE.md#drawing-many-objects-a-decision-guide) (a decision guide) |
| draw with Tiny3D, the second render path (transform and lighting on the RSP), beside the CPU path | [RENDER_PATHS.md](RENDER_PATHS.md) (the two paths compared, switching Tiny3D on, the module `src/model/`, the matrix ring), `examples/t3d/` (a scene that draws with both) | [Draw with Tiny3D in a scene](EXTENDING.md#draw-with-tiny3d-in-a-scene) |
| draw a model made in Blender with Tiny3D | [ASSET_PIPELINE.md](ASSET_PIPELINE.md) (Fast64 → `.glb` → `.t3dm`: the build rule, `tools/model_check.py`'s rules, the budget file, the unit scale), [BLENDER_SETUP.md](BLENDER_SETUP.md) (Fast64, the template, the export script), [MODELS.md](MODELS.md) (loading and drawing it: the model API), [RENDER_PATHS.md](RENDER_PATHS.md#7-asset-pipelines) (this pipeline against the CPU path's) | [Add a Tiny3D model from Blender](EXTENDING.md#add-a-tiny3d-model-from-blender) |
| build a large environment (thousands of triangles of scenery) that holds 60 FPS | [LARGE_SCENES.md](LARGE_SCENES.md) (the shrine valley step by step: one model of many parts, culling and levels of detail per frame, baked light, the three clocks, measuring every view, the costs), `src/scenes/valley_scene.c` | [Build a large environment on Tiny3D](EXTENDING.md#build-a-large-environment-on-tiny3d) |
| change the Tiny3D module or move the Tiny3D pin | [TINY3D_INTEGRATION.md](TINY3D_INTEGRATION.md#how-the-module-works-inside) (how the module works inside, the checklist after moving the pin), [TINY3D_FINDINGS.md](TINY3D_FINDINGS.md#after-a-tiny3d-upgrade) | — |
| texture it, load textures into slots | [TEXTURES.md](TEXTURES.md) (slots, `texture_load()`, RGBA16 or CI4, the TMEM owner), [MESH_SYSTEM.md](MESH_SYSTEM.md#the-textures-of-a-runtime-mesh) (a runtime mesh's textures: `mesh_textures`) | [Add a texture](EXTENDING.md#add-a-texture) |
| make it translucent, or lay a decal on a surface | [RENDERING.md](RENDERING.md#transparency-phase-3-s8), [RENDERING.md](RENDERING.md#decals-phase-3-s8) | [Add a translucent object](EXTENDING.md#add-a-translucent-object), [Add a decal](EXTENDING.md#add-a-decal) |
| make a texture repeat or scroll (water, lava, a conveyor), lay a detail texture over it, or mipmap a ground texture | [RENDERING.md](RENDERING.md#material-effects-phase-3-s11b) (material effects: API, combinations, limits, cost), [TEXTURES.md](TEXTURES.md#mip-chains-and-pairs-phase-3-s11b) (mip chains, two textures resident) | [Add scrolling water](EXTENDING.md#add-scrolling-water), [Add a detail texture](EXTENDING.md#add-a-detail-texture), [Add mipmaps to a ground texture](EXTENDING.md#add-mipmaps-to-a-ground-texture) |
| light it: sun, ambient, point lights | [LIGHTING.md](LIGHTING.md#lighting-lightconfig) | no recipe yet: [LIGHTING.md](LIGHTING.md#a-minimal-lit-scene) |
| shade it smooth (Gouraud) | [RENDERING.md](RENDERING.md#smooth-shading-gouraud), [MESH_SYSTEM.md](MESH_SYSTEM.md#material) | no recipe yet: [LIGHTING.md](LIGHTING.md#smooth-shading-what-changes) |
| make a light flicker or move | [LIGHT_ANIM.md](LIGHT_ANIM.md) | no recipe yet: [LIGHT_ANIM.md](LIGHT_ANIM.md#types) |
| add shadows and the floor | [LIGHTING.md](LIGHTING.md#shadows), [LIGHTING.md](LIGHTING.md#the-floor) | [Change the floor](EXTENDING.md#change-the-floor); [LIGHTING.md](LIGHTING.md#a-minimal-lit-scene) |
| add fog and a sky, or a time of day | [LIGHTING.md](LIGHTING.md#atmosphere-fog-and-the-sky), [LIGHTING.md](LIGHTING.md#presets), [SKY.md](SKY.md) (the panorama) | [Add an atmosphere preset](EXTENDING.md#add-an-atmosphere-preset); [SKY.md](SKY.md#use-it-in-your-scene) |
| colour-grade the picture or fade between scenes | [LIGHTING.md](LIGHTING.md#colour-grade-and-fade), [SKY.md](SKY.md#colour-grade), [SCENE_SYSTEM.md](SCENE_SYSTEM.md#transitions) | no recipe yet: [LIGHTING.md](LIGHTING.md#colour-grade-and-fade) |
| add particles (fire, smoke, sparks), flat or showing a sprite sheet | [PARTICLES.md](PARTICLES.md#effect-definitions), [textured](PARTICLES.md#textured-particles) | [Add a particle effect](EXTENDING.md#add-a-particle-effect) |
| add billboards (trees, markers) | [BILLBOARDS.md](BILLBOARDS.md#adding-billboards-to-a-scene) | no recipe yet: [BILLBOARDS.md](BILLBOARDS.md#quick-start) |
| animate a sprite sheet | [SPRITE_ANIM.md](SPRITE_ANIM.md) | [Add an animated sprite sheet](EXTENDING.md#add-an-animated-sprite-sheet) |
| draw an animated sprite (a billboard showing a sheet's frames) | [SPRITE_ANIM.md](SPRITE_ANIM.md#drawing-a-sheet-phase-3-s7b), [BILLBOARDS.md](BILLBOARDS.md#animated-billboards) | [Add an animated sprite](EXTENDING.md#add-an-animated-sprite) |
| move the camera | [CAMERA.md](CAMERA.md#camera-modes) | no recipe yet: [CAMERA.md](CAMERA.md#set-up-a-camera-for-your-scene) |
| play a sound or music | [AUDIO.md](AUDIO.md#api-audioh), [AUDIO.md](AUDIO.md#the-sound-bank) | [Add a sound](EXTENDING.md#add-a-sound) |
| read the controller | [INPUT.md](INPUT.md#quick-start) (actions, contexts, players) | [Add controls](EXTENDING.md#add-controls) |
| add a Start menu option | [MENU_SYSTEM.md](MENU_SYSTEM.md#settings) (the settings table) | [Add a Start menu item](EXTENDING.md#add-a-start-menu-item) |
| give my game its own options, menu sounds and Debug items | [MENU_SYSTEM.md](MENU_SYSTEM.md#engine-and-game-who-supplies-what) (what the engine does, what the game supplies), [MENU_SYSTEM.md](MENU_SYSTEM.md#your-own-options) (a two-tab table) | [Give your game its own options and Debug items](EXTENDING.md#give-your-game-its-own-options-and-debug-items) |
| offer the Start menu in my scene | [MENU_SYSTEM.md](MENU_SYSTEM.md#integration-in-this-engine) (the menu driver, `src/ui/menu_driver.h`) | [Add a scene](EXTENDING.md#add-a-scene) (the Start menu) |
| show text, a HUD, dialog | [UI.md](UI.md) ([HudPanel](UI.md#hudpanel), [UiLayer](UI.md#uilayer)), [DIALOG.md](DIALOG.md#quick-start) | [Add dialog](EXTENDING.md#add-dialog) |
| use fonts of my own | [UI.md](UI.md#fonts) (`text_load_font()`, `FONT_GAME(n)`), [ENGINE.md](ENGINE.md#configuration-engineconfig) (`EngineConfig.fonts`) | [Add a font](EXTENDING.md#add-a-font) |
| change the VI filter or gamma | [DISPLAY.md](DISPLAY.md#the-options) | — |
| know what my ROM links from others and what I must ship with it | [THIRD_PARTY.md](THIRD_PARTY.md) | — |
| change a limit, a build option or a runtime option | [CONFIG.md](CONFIG.md) (every limit and option: its value, where it is set, whether it is safe to change) | — |
| move things with physics | [PHYSICS.md](PHYSICS.md#integration-pattern), [SCENE_SYSTEM.md](SCENE_SYSTEM.md#colliders-and-physics-bodies) | no recipe yet: [PHYSICS.md](PHYSICS.md#quick-start) |
| test collisions, cast rays | [COLLISION.md](COLLISION.md#raycasting), [COLLISION.md](COLLISION.md#integration-with-scene-system) | no recipe yet: [COLLISION.md](COLLISION.md#quick-start) |
| measure performance | [PROFILING.md](PROFILING.md#at-a-glance), [BENCHMARKS.md](BENCHMARKS.md#benchmark-scene-p18) | [Add a profiler slot](EXTENDING.md#add-a-profiler-slot), [Add a stats counter](EXTENDING.md#add-a-stats-counter), [Add a benchmark kind](EXTENDING.md#add-a-benchmark-kind) |
| debug on the console | [DEBUGGING.md](DEBUGGING.md) (logs, the RDP validator, crashes, [remote restart and pictures](DEBUGGING.md#remote-restart-and-pictures-from-the-console)), [HARDWARE.md](HARDWARE.md#rdp-rules-consolidated) | [Add a Debug tab item](EXTENDING.md#add-a-debug-tab-item) |
| draw into an offscreen surface during a frame (render to texture) | [ENGINE.md](ENGINE.md#after-a-sync_full-inside-a-frame-d48) (`engine_detach()`, and why a bare `rdpq_detach()` can stop the RDP), [UI.md](UI.md) for cached text | [Draw into an offscreen surface during a frame](EXTENDING.md#draw-into-an-offscreen-surface-during-a-frame) |
| tell libdragon's behaviour from a bug of your own, or check the workarounds after a libdragon upgrade | [LIBDRAGON_FINDINGS.md](LIBDRAGON_FINDINGS.md) | — |
| test pure logic on the PC | [DEBUGGING.md](DEBUGGING.md#unit-tests) | [Add a host unit test](EXTENDING.md#add-a-host-unit-test) |
| understand the cache layout (why code and data are pinned) | [HARDWARE.md](HARDWARE.md#cpu-caches-and-code-placement), [ENGINE.md](ENGINE.md), [MESH_SYSTEM.md](MESH_SYSTEM.md#geometry-placement-s91-d26) | [Add per-triangle render code](EXTENDING.md#add-per-triangle-render-code) |
| pass the layout checks with a game of my own (`hot_game.py`, `PHASES_USED`, `CHAINS`) | [GETTING_STARTED.md](GETTING_STARTED.md#4-start-your-own-game) (step 6), `tools/hot_game.py` (the format) | [Start a new game](EXTENDING.md#start-a-new-game) (steps 7 and 8) |
| contribute a stage | [WORKFLOW.md](WORKFLOW.md#parallel-work-in-worktrees), [ROADMAP_v2.md](ROADMAP_v2.md#77-parallel-development) (waves, the decision rule), [ROADMAP_v2.md](ROADMAP_v2.md#64-hardening-test-plan) (the stage gate) | [Contributing a change](EXTENDING.md#contributing-a-change) |

## Engine or game: the source tree

The engine is the part a developer builds a game on, and the demo one game made with it. The 2026-12-03 audit ([ROADMAP_v2.md §7.8](ROADMAP_v2.md#78-the-engine-as-a-product-for-developers-audit-of-2026-12-03)) found the tree to be the demo with an engine inside it; Wave 5 separates them:

- **The engine builds without the demo** (Wave 5 WC6, F34): `make GAME=<dir>` links the engine (every `src/*/` but `src/scenes/`) with a game in a directory of its own, and none of the demo's scenes, assets, menu or sounds. `examples/minimal/` is such a game, built in CI in both variants: its link is the proof that no engine function needs the demo's code ([GETTING_STARTED.md](GETTING_STARTED.md)). No engine file includes the demo's code or uses its symbols, and CI keeps it so (`tools/check_boundary.sh`, WC5); engine files still hold some demo data and assumptions (table below).
- **The game decides what the engine sets up** (WC6, F3): `engine_init_ex(&ENGINE_CONFIG(...))` leaves audio or fonts out, registers the sound bank, names the game in the log and sets the display's filter, gamma and frame-rate cap at boot ([ENGINE.md](ENGINE.md#configuration-engineconfig)); a missing sound or font file is a log line, never an assert. The game's ROM title, ROM names and save type are its own (`GAME_TITLE`, `GAME_ROM`, `GAME_SAVETYPE`, [CONFIG.md](CONFIG.md#build-options)).
- The demo's option table, scene list, Debug items and menu sounds (WC5), its sound bank (WC2) and its texture slots and cube faces (WC7: `src/scenes/game_textures.h`) live in `src/scenes/`: the engine takes them from the game (F1, F2, F4, F14, F35, F36), and `tools/check_boundary.sh` fails on a game asset's `rom:/` path in an engine file.
- The engine's debug tooling (the Debug tab's code, the overlay pages, the testbed) and the sound module's code are linked into every game's ROM, release included, because the frame loop calls them: they cost ROM and static RAM, not time.
- The layout checkers in CI take a game's pinned functions and the engine phases it draws (`PHASES_USED`) from its own `hot_game.py` (F5): a phase a game never draws is skipped, so the minimal example (meshes, the floor and shadows) passes on the engine's roots.
- Since Wave 5 WC8 the engine owns the pinned per-object draw paths (F6): scene objects with a mesh (`scene_draw_objects()`), the instance tables (`render/instance.h`: 64 position entries or 22 matrix entries) and the shadow passes; a game draws many objects without pinned code of its own. A scene still holds at most 32 objects.

The demo itself keeps its historical layout: `src/main.c`, `src/scenes/` and `assets/`, its build settings in `src/scenes/game.mk`. A new game goes in a directory of its own ([Start a new game](EXTENDING.md#start-a-new-game)).

| Directory | What it is |
|---|---|
| `src/engine/` | **engine**: init and the frame loop (`engine.h`; `EngineConfig` in `engine_setup.h`), the frame queue, pacing and frame-rate caps (`frame_rate.h`), display options, the system options from a game's table (`engine_options.h`), build constants, cache placement (`hot.h`, `hot_text.ld`, `hot_data.ld`), the pinned per-object table (`instance_table.h`; the API over it is `src/render/instance.h`) |
| `src/model/` | **engine**, only in builds with Tiny3D on (`make T3D=1`, `GAME_T3D := 1`): the module that draws with Tiny3D (`model.h`: the pass, the per-frame matrices, the model API: models loaded, drawn by part or whole, translucent parts, scrolling textures, scene objects; `model_file.c`: models; `model_object.c`: scene objects; `model_calc.h`: its pure arithmetic and `model_ring.c`: the ring's, both host-tested; `model_t3d.h`: the one file that includes Tiny3D's headers) ([RENDER_PATHS.md](RENDER_PATHS.md), [MODELS.md](MODELS.md)) |
| `src/render/` | **engine**: camera, meshes (builder, loader, LOD, draw, the texture resolver for runtime meshes `mesh_textures.h`), lighting, shadows, floor, atmosphere, sky panorama, post-effects, textures (slots on demand: `texture_load()`, sheets: `texture_load_sheet()`) and the TMEM owner, billboards (static and animated), particles (flat and textured), animated lights, sprite-sheet animation and `anim_texture.h` (a sheet with its image) |
| `src/scene/` | **engine**: scenes, objects, the scene manager, transitions, the engine state every scene starts from (`scene_reset.c`) |
| `src/input/` | **engine**: pads, players, action contexts, bindings |
| `src/audio/` | **engine**: the sound module; the game registers its own sound bank with `snd_set_bank()` (the demo's is `src/scenes/game_sounds.c/h`) |
| `src/ui/` | **engine**: text, the menu model and view, the settings module (options from a game's table), the menu driver (the Start menu in a scene), UI layers, styles, HUD panels, the text box |
| `src/dialog/` | **engine**: the dialog runner |
| `src/physics/`, `src/collision/` | **engine**: bodies, colliders, raycasts |
| `src/math/` | **engine**: `vec3.h` |
| `src/debug/` | **engine tooling**: Debug tab, profiler, stats, memory, frame time, overlay pages, RDP capture, Reset Soak and Menu Sweep, remote restart; compiled out of release builds where marked. The Debug tab takes the game's scenes and items by registration |
| `src/main.c` | **game**: the demo's `main()`: the Start menu, the scene manager, the scene switches |
| `examples/minimal/` | **game**: the minimal example game (`main.c`, `minimal_scene.c`, `minimal.h`, `game.mk`, `hot_game.py`), built with `make GAME=examples/minimal` and in CI; [GETTING_STARTED.md](GETTING_STARTED.md) reads it |
| `examples/t3d/` | **game**: the Tiny3D example game (`main.c`, `example_scene.c`, `example_model.c` (its models from Blender, a lantern and a water pane, loaded and drawn through the model API), `example_check.c` (the debug build's rows and the tour's unattended checks of the model API), `example.h`, `game.mk` with `GAME_T3D := 1`, `hot_game.py`; `assets/`: the models' `.glb` files, their textures, their budget and the scripts that build their `.blend` files), built with `make GAME=examples/t3d` and in CI; [RENDER_PATHS.md](RENDER_PATHS.md#4-switching-tiny3d-on), [ASSET_PIPELINE.md](ASSET_PIPELINE.md) and [MODELS.md](MODELS.md) read it |
| `external/tiny3d/` | **library**: Tiny3D (MIT), a git submodule pinned by commit, built by `tools/t3d_build.sh` into `build/t3d/libt3d.a` when a build switches it on; never edited here |
| `src/scenes/` | **game**: the Showcase (`showcase_scene.c`, `showcase_view.c`), the Legacy scene (`demo_scene.c`, `demo_controls.c`, `demo_lod.c`, `demo_light_anim.c`, `demo_sky.c`, `demo_gem.c`, `demo_water.c`, `demo_tour.c`), the mesh viewer (`viewer_scene.c`, `asset_view.c`), the benchmark (`benchmark_scene.c`, `bench_*.c`, `bench_kind.h`); and the demo's Start menu: `game_settings.c/h` (its options table), `game_menu.c/h` (building the menu, its sounds, its system options, its scenes and Debug items); `game_sounds.c/h` (its sound bank), `game_textures.c/h` (its texture slot plan and the cube's faces); `game.mk` (its title, ROM names and debug-only data for the Makefile) |
| `assets/` | **game**: the demo's textures, sounds, dialog, meshes, sprite sheets and `.blend` sources; **engine**: `assets/fonts/`, the two UI fonts every game's ROM gets, and `assets/blender/model_template.py`, the Blender template for Tiny3D models |
| `tools/`, `tests/host/` | **engine tooling**: asset builders (`mesh_build.py`, `anim_build.py`, `dialog_build.py`), the Tiny3D model checker (`model_check.py`) and generators run by hand (`gen_placeholder_sheet.py`, `sheet_halve.py`), the Blender exporters (`blender_mesh_export.py`, `blender_model_export.py`), CI, layout checkers (`layout_twin.py`: a build with Tiny3D against its twin without), Tiny3D's build (`t3d_build.sh`), benchmark and console scripts; host unit tests |

Engine files that still hold game data or game assumptions (each with its finding in §7.8):

| Finding | File | What is the game's |
|---|---|---|
| F5 | `src/engine/hot_data.ld` | the game's roots and drawn phases are in `tools/hot_game.py` (the demo's) or a game's own `hot_game.py` (`PHASES_USED`: a phase the game never draws is skipped); since Wave 5 WC8 `hot_data.ld` names no game file (the demo's two scene files' constants were pinned by name until then): a game's own pinned scene file, if it has one, needs a line there |
| F6 | `src/render/instance.c`, `src/scene/scene.c`, `scene_objects.c` | done in Wave 5 WC8: the engine owns the pinned draw loops for scene objects with a mesh, shadow casters and the instance tables ([RENDERING.md](RENDERING.md#drawing-many-objects)); the demo's scenes keep no pinned code |
| F16 | `src/render/floor.h`, `shadow.h`, `lighting.h` | the floor's and the blob shadows' defaults are the demo's world scale (y −100, ±500, 10×10, two greys; blobs 80 and 400). Since Wave 5 (WC7) they are named `#ifndef` defines in one place, set at compile time ([LIGHTING.md](LIGHTING.md#the-floor)); the floor's two colours are set at run time since WC8 (`floor_set_colors()`), its plane, size and tiles stay compile-time |
| F17 | `src/render/camera.h` | done in Wave 5 WC8: each camera has its own orbit limits (`CameraConfig`, `camera_set_orbit_limits()`), defaults `CAMERA_ELEVATION_LIMIT`, `CAMERA_DISTANCE_MIN` / `_MAX` ([CAMERA.md](CAMERA.md#orbital-parameters)) |
| F18 | `src/render/atmosphere_preset.c`, `sky_band.h` | the seven built-in presets and the panorama's default haze range are tuned to the demo's world scale. Since Wave 5 a game defines its own `AtmospherePreset` and applies it in one call (`scene_apply_atmosphere()`, `atmosphere_apply()`), and sets its own haze range (`sky_haze_set_range()`): [LIGHTING.md](LIGHTING.md#presets) |
| F19 | `src/ui/text.c/h` | the engine's two UI fonts (`monogram`, `at01`, from `assets/fonts/`) are the demo's choice; a game leaves them out with `EngineConfig.fonts` (Wave 5 WC6) and loads its own into `FONT_GAME(n)` with `text_load_font()`, for text, HUD lines and its own `UiStyle`: [UI.md](UI.md#fonts) |

## Every document

| Document | What it is for |
|---|---|
| [ARCHITECTURE.md](ARCHITECTURE.md) | the overview: N64 hardware, the libdragon stack, the module graph, boot and the frame, a summary of each subsystem, the source files |
| [AUDIO.md](AUDIO.md) | the sound module: music slots, sound-effect voices, positional sound, volumes, the sound bank, encodings, the mix's poll point and cost |
| [ASSET_PIPELINE.md](ASSET_PIPELINE.md) | Tiny3D models from Blender: the chain (Fast64 → `.glb` → `gltf_to_t3d` → `.t3dm`), units and axes, materials and textures the engine supports, the export, what the build does, every rule of `tools/model_check.py` with its message and fix, the budget file, drawing a model through the model API, the limits |
| [BENCHMARKS.md](BENCHMARKS.md) | how to run the benchmark and compare runs, and every measured result on the Analogue 3D, stage by stage |
| [BILLBOARDS.md](BILLBOARDS.md) | camera-facing textured quads: modes, API, adding them to a scene, animated billboards (a sheet's frames) |
| [BLENDER_MCP.md](BLENDER_MCP.md) | driving Blender from Claude Code; exporting meshes (runtime JSON or C) and sprites from Blender |
| [BLENDER_SETUP.md](BLENDER_SETUP.md) | Blender and Fast64 for Tiny3D models: the tested versions, installing Fast64, the template (`assets/blender/model_template.py`), a material by hand, the export script and its batch form, the traps |
| [CAMERA.md](CAMERA.md) | orbital, fixed and follow cameras, camera collision, the matrix pipeline, frustum culling, the math library |
| [COLLISION.md](COLLISION.md) | sphere and AABB colliders, layers, raycasts, overlap queries |
| [CONFIG.md](CONFIG.md) | every limit, build option and runtime option in one place: its value, where it is set, and whether it is safe to change or bound to the pinned cache layout |
| [DEBUGGING.md](DEBUGGING.md) | build variants, the Debug tab, Reset Soak and Menu Sweep, the screenshot tour, remote restart and pictures from the console, logs, the RDP validator and captures, crashes, unit tests |
| [DIALOG.md](DIALOG.md) | conversations written in JSON, the runner, game hooks, the text box |
| [DISPLAY.md](DISPLAY.md) | the VI filter and gamma options, how a change reaches the VI, their measured cost and look |
| [ENGINE.md](ENGINE.md) | the engine core: `engine_init()` and `engine_init_ex()` with its `EngineConfig`, `engine_run()`, build constants, the frame, the frame queue, pacing, input latency |
| [EXTENDING.md](EXTENDING.md) | step-by-step recipes (a new game, scene, mesh, Blender mesh, many objects, drawing with Tiny3D, a Tiny3D model from Blender, a large environment on Tiny3D, translucent object, decal, texture, scrolling water, detail texture, mipmaps, sprite sheet, animated sprite, particle effect, menu item, a game's own options and Debug items, controls, Debug item, profiler slot, stats counter, benchmark kind, host test, per-triangle code, sound, dialog, font, atmosphere preset, the floor) and the stage gate for contributions |
| [GETTING_STARTED.md](GETTING_STARTED.md) | from a working toolchain to a game of your own: build and run the minimal example game, read its source, start a game from a copy of it |
| [HARDWARE.md](HARDWARE.md) | the Analogue 3D and SummerCart64 setup, measured hardware facts, the RDP rules, the CPU caches and why the render path is pinned |
| [INDEX.md](INDEX.md) | this page |
| [INPUT.md](INPUT.md) | pads, players, actions, contexts and bindings, analog processing, rumble, input latency |
| [LARGE_SCENES.md](LARGE_SCENES.md) | large scenes on Tiny3D at 60 FPS, the shrine valley as the worked example: why Tiny3D, the frame on three clocks, authoring in Blender (parts, twins, baked light, textures, shared edges), the scene step by step (the part table, culling, levels of detail, one part list a frame), what the engine does not do yet, measuring unattended, the valley's costs, pitfalls, a checklist |
| [LIBDRAGON_FINDINGS.md](LIBDRAGON_FINDINGS.md) | what was found in libdragon itself at the pinned version (validator tearing, two mixer asserts, the gamma constant, the unfiltered mode's shift ...): evidence, cause, workaround, a suggested fix, and the checklist after an upgrade |
| [LIGHTING.md](LIGHTING.md) | the sun, ambient and point lights, shadows, the floor, fog and the sky gradient, the colour grade and fade: reference, call order, example, limits, cost |
| [LIGHT_ANIM.md](LIGHT_ANIM.md) | animated point lights: flicker, pulse, orbit, path; lights an option owns |
| [LOD.md](LOD.md) | mesh levels of detail: the distance metric, selection with hysteresis, chains from files, Bench = LOD |
| [MENU_SYSTEM.md](MENU_SYSTEM.md) | the tabbed menu's API and data model, the settings module (a game's options table), the menu driver (the Start menu in a scene), the system options, the Debug tab's registration |
| [MESH_SYSTEM.md](MESH_SYSTEM.md) | meshes: materials (and their effect records), the builder, `mesh_draw()`, the shape library, runtime meshes (JSON, MSH1, `mesh_load()`), geometry placement |
| [MODELS.md](MODELS.md) | Tiny3D models in a scene (Phase 4 T4): `model_load()` that fails safely, drawing whole, by part, opaque and translucent apart, the pass's options (unlit, fog, dithering, anti-aliasing, cull), the fog and point-light bridges with their measured differences, scrolling textures, bounds, scene objects that draw a model, statistics, costs |
| [PARTICLES.md](PARTICLES.md) | particle effects: definitions, pool and emitters, API, the batch renderer, blend modes, textured particles (a sheet's frames), cost |
| [PHYSICS.md](PHYSICS.md) | bodies, the semi-fixed timestep, gravity, bounce, resting contact, impulses, presets |
| [PROFILING.md](PROFILING.md) | the CPU profiler, stats counters, memory, frame time, RDP load, CSV rows |
| [RENDER_PATHS.md](RENDER_PATHS.md) | the two render paths, CPU and Tiny3D: what runs where and what it costs, switching Tiny3D on (the build switch, the module `src/model/`, the example `examples/t3d/`, the frame's order, the matrix ring), the two asset pipelines side by side; written stage by stage through Phase 4 |
| [RENDERING.md](RENDERING.md) | the pipeline: Z-buffer, RDP modes, triangle formats, the vertex transform and cache, culling, flat and smooth shading, alpha blending, material effects (repeat, scroll, detail textures, mipmaps; Bench = Material), the frame |
| [ROADMAP.md](ROADMAP.md) | the v1 roadmap: the delivery record of Features 1–10 (superseded) |
| [ROADMAP_v2.md](ROADMAP_v2.md) | the current plan: phases, stages and waves, acceptance numbers, the defect register, the developer-usability audit (§7.8) |
| [SCENE_SYSTEM.md](SCENE_SYSTEM.md) | scenes: definition, lifecycle, objects with colliders and bodies, flags, the scene manager, transitions, soft reset |
| [SETUP.md](SETUP.md) | setting up Windows 11 or macOS: Docker, the libdragon CLI, ares, SummerCart64 and its driver, line endings, the Tiny3D submodule |
| [SHOWCASE.md](SHOWCASE.md) | the scene the game boots into: the courtyard, times of day, controls, the measured tour, its cost |
| [SHOWCASE2.md](SHOWCASE2.md) | the second showcase, the shrine valley (Phase 4): the approved concept and its budget, every console measurement from blocks to the art pass, and the valley as the demo's Tiny3D scene (`src/scenes/valley_scene.c`: menu, controls, costs) |
| [SKY.md](SKY.md) | the sky panorama band, its image contract, the colour grade presets, the bloom verdict, Bench = Sky |
| [SPRITE_ANIM.md](SPRITE_ANIM.md) | sprite sheets and the animation player: source format, ANM1, loading, timing; drawing a sheet (`AnimTexture`, animated billboards, textured particles, Bench = Sprites) |
| [TEXTURES.md](TEXTURES.md) | textures: formats (RGBA16, CI4), the asset pipeline, slots, the TMEM owner and residency (mip chains, two-texture pairs), draw order by texture |
| [THIRD_PARTY.md](THIRD_PARTY.md) | what a ROM built with the engine links from others (libdragon and the parts of it with notices of their own, Tiny3D, the toolchain's libraries), on what terms, and what a distributed ROM must carry |
| [TINY3D_FINDINGS.md](TINY3D_FINDINGS.md) | what was found in Tiny3D and its model importer at the pinned version: where, what you see, how the engine or the asset checker lives with it, a checklist after an upgrade |
| [TINY3D_INTEGRATION.md](TINY3D_INTEGRATION.md) | Tiny3D as the second render path: which stages are done, what the console proved, how the two paths share a frame, how it is built, how the module works inside, the checklist after moving the Tiny3D pin, the asset route, the limits to plan around |
| [UI.md](UI.md) | UI styles, cached text layers, primitives, the menu view, HUD panels, cost |
| [VIEWER.md](VIEWER.md) | the mesh viewer scene: looking at a mesh before it goes into a game, its counts, load cost and draw time; Bench = Assets |
| [WORKFLOW.md](WORKFLOW.md) | the build cycle, debugging, performance and tests, the asset pipeline, parallel work in git worktrees, hardware testing |

Also in `docs/`: `benchmarks/` (the committed benchmark captures, CSV) and `images/` (the README's screenshots). `CLAUDE.md` at the root is the project context for AI assistants: build commands and the gotchas that have bitten before.

# N64 Dev Engine

A Nintendo 64 homebrew game engine built with [libdragon](https://github.com/DragonMinded/libdragon): rendering, scenes, input, audio, UI, physics and the tools to measure them, written to be built on. The long-term goal is an action-RPG engine (souls-like combat, tactics-style battles) that stays general enough for other genres. The engine and its demo game share one tree, but a game of your own builds without the demo: **[docs/GETTING_STARTED.md](docs/GETTING_STARTED.md)** builds the minimal example game (`examples/minimal/`, `make GAME=examples/minimal`), reads it with you and starts your own from a copy; [docs/INDEX.md](docs/INDEX.md#engine-or-game-the-source-tree) says which files are the engine and which the demo, and what a game of its own cannot do yet.

**Verified on real hardware** (Analogue 3D via SummerCart64) and the ares emulator. Developed on Windows 11 and macOS. Every stage of the [roadmap](docs/ROADMAP_v2.md) is measured on the Analogue 3D before it is committed ([BENCHMARKS.md](docs/BENCHMARKS.md)).

![The showcase courtyard by day, the scene the game boots into: the relic cube on a round pedestal between stone columns, an arch behind it, barrels, a crate and pines, snow-capped mountains on the horizon](docs/images/showcase-hero.png)

The game boots into the **Showcase** (above, the console's own framebuffer). The original demo scene, with every option of the Start menu in effect, is one menu choice away: Start → Debug → Scene = **Legacy**.

![The Legacy scene: textured cube, pillars, pyramid, sphere and billboard trees with projected shadows under the Clear Day sky, and the debug HUD](docs/images/demo-scene.png)

## In Pictures

All captured in ares from the scripted screenshot tour (`make TOUR=1`, [DEBUGGING.md](docs/DEBUGGING.md#screenshot-tour)), which runs in the Legacy scene. Timings on screen are ares's, not the console's: ares runs this engine's CPU work about 1.7–1.8 times slower than the Analogue 3D ([BENCHMARKS.md](docs/BENCHMARKS.md#phase-3--s15-the-showcase-scene-and-the-waves-final-tree-2026-12-02-debug-build-analogue-3d-3dos-170-unleashed), "Phase 3 · S15").

| | |
|---|---|
| ![The Start menu's Settings tab in the Debug style, cursor on the Latency option](docs/images/menu-settings.png) | ![The Lighting tab in the Classic style, with options an atmosphere preset owns greyed out](docs/images/menu-classic-lighting.png) |
| **Start menu**: six tabs of options built from one table, live apply with cancel/revert, D-pad or stick with auto-repeat | **UI styles**: Debug, Classic and Minimal restyle the menu, HUD and text box live |
| ![Sunset atmosphere preset: purple-to-orange sky gradient, fog and projected shadows](docs/images/atmosphere-sunset.png) | ![Night preset with point lights: torch flames on the pillars light the pillars and floor tiles](docs/images/atmosphere-night-point-lights.png) |
| **Atmosphere**: 7 presets with sky gradients, fog and linked lighting | **Point lights**: torch particles and per-tile floor lighting at night |
| ![Dialog text box with a speaker name plate and typewriter text](docs/images/dialog-box.png) | ![Benchmark scene drawing 48 flat-shaded pillars](docs/images/benchmark-objects.png) |
| **Dialog**: conversations written in JSON, typewriter reveal, pages and choices | **Benchmark scene**: 22 kinds of stress steps plus All, CSV rows over USB |
| ![Profiler overlay page: CPU time per engine stage with budget bars](docs/images/overlay-profiler.png) | ![Frame-time overlay page: FPS, 1 % low, presented frames, input lag and a loop-time histogram](docs/images/overlay-frame-time.png) |
| **Profiler page**: per-stage CPU time against the 16.7 ms budget | **Frame page**: what reached the screen, including input lag |
| ![Input overlay page: four controller ports with live button squares and sticks, each player's context stack](docs/images/overlay-input.png) | |
| **Input page**: all four ports live, controller-read timing, measured input lag, each player's context stack | |

### The showcase scene, from the console

The scene the game boots into: a courtyard of meshes made in Blender around the cube, now a relic in a bronze frame. Start opens the Start menu in it. These four pictures are the Analogue 3D's own framebuffer, sent over USB by the scene's measured tour (`make SHOWCASE=1`, [SHOWCASE.md](docs/SHOWCASE.md)); the numbers on screen are the console's.

| | |
|---|---|
| ![The showcase courtyard by day: the relic cube on a round pedestal between stone columns, an arch behind it, barrels, a crate and pines, snow-capped mountains on the horizon](docs/images/showcase-hero.png) | ![Close view of the relic cube: the classic red grid face set in a smooth-shaded bronze frame, on the pedestal](docs/images/showcase-relic.png) |
| **Day**: 22 props with levels of detail, Gouraud-shaded stone, the horizon panorama; 10.0 ms of CPU at 60 FPS | **The relic**: the demo's cube faces in a bevelled bronze frame, turning on its pedestal |
| ![The courtyard seen through the arch at sunset under a warm colour grade](docs/images/showcase-gate-sunset.png) | ![The relic at night: torch flames, a blue wisp of light, the mountains dark against the sky](docs/images/showcase-relic-night.png) |
| **Sunset** through the gate: the Sunset preset with its grade, torches lit | **Night**: four animated point lights (the relic's pulse, two torches, an orbiting wisp) |

## Engine Subsystems

| Subsystem | Description | Docs |
|-----------|-------------|------|
| **Engine core** | Hardware bring-up and the frame loop; each frame recorded into a queue and handed to the RSP whole; frame pacing (throughput or low latency), 30/60 FPS cap, presented-frame and input-lag tracking | [ENGINE.md](docs/ENGINE.md) |
| **Display options** | VI filter (Off, Bilinear, AA, AA+Dedither) and gamma (Off, On, On+Dither), changed at run time at a frame boundary; 320×240, 16-bit, triple-buffered | [DISPLAY.md](docs/DISPLAY.md) |
| **Rendering** | Software 3D transforms (a vertex cache: each visible face group's vertices transformed once) + hardware RDP rasterization, Z-buffer; flat or smooth (Gouraud) shading per material; render hot path pinned in the I- and D-caches | [RENDERING.md](docs/RENDERING.md), [HARDWARE.md](docs/HARDWARE.md) |
| **Mesh System** | Mesh builder, shape library (cube, pillar, platform, pyramid, sphere), runtime meshes loaded from the ROM (`mesh_load()`: exported from Blender as JSON, built into MSH1 files at build time), geometry placed at fixed D-cache colours | [MESH_SYSTEM.md](docs/MESH_SYSTEM.md), [BLENDER_MCP.md](docs/BLENDER_MCP.md) |
| **Levels of detail** | Chains of up to four meshes per object, chosen by distance over size with hysteresis, in the scene's update | [LOD.md](docs/LOD.md) |
| **Camera** | Orbital/fixed/follow camera, perspective projection, collision, frustum culling | [CAMERA.md](docs/CAMERA.md) |
| **Textures** | Sprite slots with per-scene loading; RGBA16 or CI4 (4-bit with a 16-colour palette) per asset; a TMEM owner that loads a texture only when it is not already in TMEM | [TEXTURES.md](docs/TEXTURES.md) |
| **Lighting** | Blinn-Phong with a configurable sun, ambient and up to 4 point lights, lit once per face group or per vertex for smooth materials | [LIGHTING.md](docs/LIGHTING.md) |
| **Animated lights** | Flicker, pulse, orbit and path animations for point lights, frame-rate independent | [LIGHT_ANIM.md](docs/LIGHT_ANIM.md) |
| **Shadows and floor** | Blob shadows and projected shadow silhouettes on the floor plane; a checkered floor grid lit and fogged per tile | [LIGHTING.md](docs/LIGHTING.md) |
| **Atmosphere** | Fog (hardware for meshes, CPU for the floor and particles), sky gradients, 7 presets with linked lighting | [LIGHTING.md](docs/LIGHTING.md), [SKY.md](docs/SKY.md) |
| **Sky panorama and post-effects** | A 360-degree 1280×64 CI4 horizon band over the gradient, turned with the camera and faded by fog and light; colour grades and the scene fade as one full-screen blended pass | [SKY.md](docs/SKY.md) |
| **Billboards** | Camera-facing textured quads (spherical and cylindrical modes), static or showing an animated sprite sheet's frames | [BILLBOARDS.md](docs/BILLBOARDS.md) |
| **Particles** | Emitter-based system with pool allocation, additive and alpha blending (fire, smoke), flat or each particle a frame of a sprite sheet by its age, direct RDP batch renderer | [PARTICLES.md](docs/PARTICLES.md) |
| **Sprite animation** | Sprite sheets from JSON, a deterministic player (loop, once, ping-pong, events), drawn on billboards and particles through the TMEM owner (a sheet whole, or a frame at a time when it is larger than TMEM) | [SPRITE_ANIM.md](docs/SPRITE_ANIM.md) |
| **Physics** | Semi-fixed timestep, gravity, bounce, impulse, ground detection, resting contact, kinematic bodies | [PHYSICS.md](docs/PHYSICS.md) |
| **Audio** | Crossfading music, 8 prioritised SFX voices, positional sound, master/music/SFX volumes | [AUDIO.md](docs/AUDIO.md) |
| **Collision** | Sphere and AABB colliders, raycasting, layers, camera pushout | [COLLISION.md](docs/COLLISION.md) |
| **Scene** | Objects that own their collider and physics body, flags, update/draw callbacks, transitions, soft reset | [SCENE_SYSTEM.md](docs/SCENE_SYSTEM.md) |
| **Input & Actions** | 4 players on any port; layered action contexts (consume, modal); buttons, chords, stick directions and analog axes with deadzones and curves; repeat, held time, rumble, hot-plug; input read at the lowest-latency point of the frame and measured | [INPUT.md](docs/INPUT.md) |
| **UI** | Three styles, cached text layers, HUD panels, tabbed menu (model + view), text box; the Start-menu driver every menu scene uses (`src/ui/menu_driver.c`: the game passes its menu and its sounds) | [UI.md](docs/UI.md), [MENU_SYSTEM.md](docs/MENU_SYSTEM.md) |
| **Settings** | Options from a game's own table: choices and values side by side, typed accessors, change tracking, remappable controls; the engine's own options (frame rate, latency, display, volumes) in one call (the demo's table is `src/scenes/game_settings.c`) | [MENU_SYSTEM.md](docs/MENU_SYSTEM.md) |
| **Dialog** | Conversations in JSON compiled at build time; events, conditions, variables, choices | [DIALOG.md](docs/DIALOG.md) |
| **Developer tools** | Debug menu tab; overlay pages (stats, profiler, memory, frame time, RSP/RDP, input); CSV export over USB; RDP validator and capture; crash test; Reset Soak and Menu Sweep; benchmark scene (22 kinds + All); mesh viewer; screenshot tour; remote restart and pictures from the console (SC64, debug ROMs); host unit tests; CI with ROM/RAM budgets and cache-layout checks | [DEBUGGING.md](docs/DEBUGGING.md), [PROFILING.md](docs/PROFILING.md), [BENCHMARKS.md](docs/BENCHMARKS.md), [VIEWER.md](docs/VIEWER.md) |

## The Scenes in the ROM

The ROM holds four scenes; Start → Debug → **Scene** switches between them (Showcase / Benchmark / Viewer / Legacy). The Showcase, the Legacy scene and the viewer offer the Start menu; the benchmark has none and comes back to the Showcase when it ends.

- **Showcase** ([SHOWCASE.md](docs/SHOWCASE.md)), the scene the game boots into: a shrine courtyard of 22 props made in Blender, with levels of detail, smooth-shaded stone and bronze, the relic cube turning over its pedestal, four times of day (Day, Sunset, Dusk, Night), each an atmosphere preset with its colour grade from Sunset on, four animated point lights, torch flames and sparkles, the sky panorama, ten named views and a measured auto tour. 60 FPS on the console in every view, 8.1–10.8 ms of CPU.
- **Legacy** (the original demo, `src/scenes/demo_scene.c`): the scene where every option of the Start menu applies.
  - Textured rotating cube, pillars, pyramid, platform, a sphere and four boulders with levels of detail, billboard trees, a spinning crystal (an animated billboard) whose glint plays on its events
  - Orbital, fixed and follow cameras; the analog stick orbits, the C-buttons zoom and shift the view
  - Blinn-Phong lighting with configurable sun direction, colour and intensity; flat or smooth shading; point lights with per-tile floor illumination, torch flames and an optional flicker and orbit
  - Blob and projected shadows
  - 7 atmosphere presets (Clear Day, Overcast, Foggy, Dense Fog, Sunset, Dusk, Night) with fog, sky gradients and linked lighting; the sky panorama and colour grades as options
  - Object selection and move/rotate/scale by hand; a physics ball (B) that bounces on the platform
  - Up to 4 players: every controller can open the Start menu (whoever opens it drives it) and launch the ball; the ball's bounces rumble on the launcher's Rumble Pak
  - Tabbed Start menu: Settings, Sound, Lighting, Environ, Controls (remappable buttons) and Debug; three UI styles
  - Input latency setting: Classic, Low (default) or Lowest, 3 / 2 / 1 vblanks from controller read to screen in a light scene
  - A dialog conversation with choices (Debug → Dialog)
  - Background music and sound effects (muted at boot: Start → Sound → Master)
  - Scene reset without a console restart
- **Benchmark** ([BENCHMARKS.md](docs/BENCHMARKS.md#benchmark-scene-p18)): 22 kinds of measured stress steps (objects, particles, lights, textures, shadows, fill rate, overload, layout, audio, UI, latency, mesh, RSP, assets, sky, LOD, shade, display, anim, TMEM, alpha, sprites) plus All, which runs the empty scene and the first six kinds as 28 steps; Debug → Bench picks the kind. CSV rows over USB.
- **Viewer** ([VIEWER.md](docs/VIEWER.md)): one mesh at a time, the built-in shapes and every runtime mesh in the ROM, with its counts, load time, heap, geometry colours and draw time. Start opens the Start menu; leave through Debug → Scene.

## Quick Start

Full instructions, including the Windows USB driver and line-ending steps, are in [docs/SETUP.md](docs/SETUP.md). [docs/INDEX.md](docs/INDEX.md) finds the page for a task.

### Prerequisites

| | Windows 11 | macOS |
|---|---|---|
| Docker Desktop (WSL2 backend on Windows) | `wsl --install --no-distribution`, reboot, `winget install -e --id Docker.DockerDesktop` | `brew install --cask docker` |
| Node.js ≥ 24 + libdragon CLI | `winget install -e --id OpenJS.NodeJS.LTS` then `npm install -g libdragon` | `brew install node` then `npm install -g libdragon` |
| ares emulator (enable Homebrew Mode) | `winget install -e --id ares-emulator.ares` | `brew install --cask ares` |
| sc64deployer (SummerCart64) | zip from the [releases](https://github.com/Polprzewodnikowy/SummerCart64/releases) → `C:\tools\sc64deployer` on PATH, plus the FTDI VCP driver | tgz from the releases → `/usr/local/bin` |

Python 3 on the host is optional: the scripts in `tools/` also run in the build container (`libdragon exec python3 tools/<tool>.py …`). Blender is not needed to build: the meshes made in it are committed as JSON.

### Build & Run

```powershell
git clone --recurse-submodules <repo-url>
cd n64-analogue3d-engine
# Windows only: set core.autocrlf=false / core.eol=lf in the repo and libdragon/,
# then re-checkout both working trees (SETUP.md step 6)

libdragon init                       # first time: create the container and build libdragon into it
libdragon make                       # -> engine-debug.z64 (debug build: logs, asserts, profiler)
libdragon make BUILD=release         # -> engine.z64 (debug code compiled out)
libdragon make BENCH=1               # -> engine-debug-bench.z64: boots straight into the benchmark
libdragon make SHOWCASE=1            # -> engine-debug-showcase.z64: the Showcase's measured tour at boot
libdragon make TOUR=1                # -> engine-debug-tour.z64: the scripted screenshot tour
libdragon make GAME=examples/minimal # -> minimal-debug.z64: the minimal example game (docs/GETTING_STARTED.md)

ares .\engine-debug.z64                # emulator      (macOS: open -a ares engine-debug.z64)
sc64deployer upload .\engine-debug.z64 # cart, then power on / reset the console
sc64deployer debug                   # optional: live debugf() log from the console
```

Day-to-day workflow, tests and CI: [docs/WORKFLOW.md](docs/WORKFLOW.md). Your own game, from the minimal example: [docs/GETTING_STARTED.md](docs/GETTING_STARTED.md). Adding scenes, meshes, textures, controls, menu items and the rest: [docs/EXTENDING.md](docs/EXTENDING.md).

## Controls

### Showcase

Player 1 drives the scene; any player's Start opens the Start menu.

| Input | Action |
|-------|--------|
| Analog stick | Orbit the camera around the relic |
| C-Up / C-Down | Zoom in / out |
| A | Next time of day: Day, Sunset, Dusk, Night |
| B | LOD tint on / off: every level past 0 in a flat colour |
| C-Right | Shading: smooth materials as authored, or every one flat |
| R / L | Next / previous view (the camera glides there) |
| Z | Auto tour on / off |
| Start | Start menu (any player; that player drives it) |
| D-Up / D-Down | Overlay page / CSV dump (developer shortcuts, player 1) |

### Legacy scene

Player 1's game controls are remappable in the Controls tab. Every player has the same defaults.

| Action | Default | Description |
|--------|---------|-------------|
| Orbit camera | Analog stick | Horizontal/vertical camera orbit (moves the object in transform mode) |
| Zoom in / out | C-Up / C-Down | Camera distance (held) |
| Shift view up / down | C-Right / C-Left | Camera target Y (held) |
| Confirm | A | Enter transform mode, cycle move/rotate/scale |
| Cancel / Ball | B | Back; in normal mode, launch the physics ball (any player) |
| Select mode | Z | Toggle object selection |
| Cycle next / prev | D-Right / D-Left | Cycle through objects |
| Camera mode | R / L | Cycle camera modes |
| Menu | Start | Opens the Start menu (any player; that player drives it). Not remappable |
| Overlay page / CSV dump | D-Up / D-Down | Developer shortcuts, player 1, while no game control uses the button |

### Menus, the viewer and the benchmark

In menus and the dialog box: D-pad or stick to move (repeats while held), L/R to switch tabs, A to confirm, B to cancel, Start to close the menu. The mesh viewer's controls are in [VIEWER.md](docs/VIEWER.md#controls); Start opens the Start menu there too, and Debug → Scene leaves it. Start aborts a running benchmark.

## Project Structure

```
n64-analogue3d-engine/
├── src/
│   ├── main.c                 # The demo game: Start menu, scene manager, scene switches; boots into the Showcase
│   ├── engine/                # engine.c/h (init, frame loop, frame queue, pacing, display options), display_opts,
│   │                          # engine_setup (EngineConfig), engine_options, engine_config.h, frame_queue.h,
│   │                          # frame_rate.h, instance_table (pinned per-object draw table),
│   │                          # util.h, hot.h + hot_text.ld / hot_data.ld + engine_ld.awk (cache placement), layout_pad.c
│   ├── math/vec3.h            # 3D vector math
│   ├── render/                # camera; mesh (mesh_build builder, mesh draw + vertex cache), mesh_load (runtime meshes),
│   │                          # mesh_textures (their textures), mesh_lod (levels of detail), mesh_defs, cube;
│   │                          # instance (the engine's per-object draw loops), draw_order; lighting, light_anim,
│   │                          # shadow, floor; atmosphere + atmosphere_preset (fog, sky gradient, presets),
│   │                          # skybox + sky_band (panorama), postfx + postfx_grade; texture + tmem (slots, the TMEM
│   │                          # owner); billboard; particle + particle_draw; anim_sprite (sprite-sheet player), anim_texture (a sheet with its image)
│   ├── input/                 # pad (controller state per port), action (players, contexts, bindings), input (the core)
│   ├── collision/             # Sphere/AABB colliders, raycasting, layers
│   ├── physics/               # Bodies: gravity, bounce, impulse, ground detection
│   ├── scene/                 # Scene lifecycle, manager, transitions, soft reset; scene_objects.c; scene_reset.c
│   │                          # (the engine state every scene starts from)
│   ├── scenes/                # The demo game's scenes:
│   │   ├── showcase_scene.c/h, showcase_view.c/h      # the Showcase and its pure logic
│   │   ├── demo_scene.c/h + demo_controls, demo_lod,  # the Legacy scene, its controls, LOD, animated lights,
│   │   │   demo_light_anim, demo_sky, demo_tour       #   sky options and the screenshot tour (make TOUR=1)
│   │   ├── viewer_scene.c/h, asset_view.c/h           # the mesh viewer and its pure logic
│   │   ├── benchmark_scene.c/h, bench_kind.h, bench_*.c   # the benchmark and its kinds
│   │   ├── game_menu.c/h, game_settings.c/h            # the demo's Start menu: building it, sounds, Debug items; its options
│   │   ├── game_sounds.c/h, game_textures.c/h          # the demo's sound bank; its texture slot plan and cube faces
│   │   └── game.mk                                     # the demo's build settings: ROM title and names, debug-only data
│   ├── audio/                 # Sound module (snd_*; the game registers its sound bank), voice mixing (host-tested)
│   ├── ui/                    # text, menu (model) + menu_view, menu_driver, settings (options from a table), ui_input,
│   │                          # ui_layer (cached text), ui_blit, ui_hud, ui_style, ui_draw, textbox
│   ├── dialog/                # Dialog runner (host-tested)
│   └── debug/                 # Debug tab, profiler, stats, memory, frame time, overlay pages, RDP capture,
│                              # Reset Soak / Menu Sweep, remote restart and pictures (SC64)
├── examples/minimal/          # The minimal example game: a game of its own on the engine (make GAME=examples/minimal)
├── tests/host/                # Host unit tests + libdragon shim (make -C tests/host run)
├── tools/                     # ci_build.sh, wt.sh (worktrees); mesh_build.py, anim_build.py, dialog_build.py,
│                              # blender_mesh_export.py; bench_compare.py, bench_slots.py, bench_split.py;
│                              # hot_text.py, hot_data.py, hot_game.py (the demo's part), hot_map.py, stack_map.py,
│                              # rom_budget.py, check_boundary.sh, doc_snippets.py, linkcheck.py;
│                              # ares_run.ps1, a3d_run.ps1, a3d_shots.ps1, usb_capture.ps1, ...
├── assets/                    # The demo's source PNGs (+ .mksprite flags), WAVs, dialog JSON, meshes/ (mesh JSON),
│                              # anim/ (sprite-sheet JSON), blender/ (.blend sources); fonts/: the engine's UI fonts,
│                              # in every game's ROM; converted at build time
├── filesystem/                # Generated outputs (git-ignored), bundled into the ROM
├── libdragon/                 # libdragon submodule (preview branch, pinned)
├── docs/                      # Engine documentation (list below)
│   ├── benchmarks/            # Committed benchmark captures (CSV)
│   └── images/                # Screenshots
├── .github/workflows/build.yml # CI: both ROMs, host tests, budgets, cache-layout checks
├── .libdragon/config.json     # libdragon CLI: Docker image + submodule vendoring
├── .vscode/tasks.json         # Build / run / upload / debug tasks (per-OS)
├── .gitattributes             # LF line endings (required by the Linux build container)
├── Makefile                   # Debug/release/bench/showcase/tour variants, GAME=<dir>, asset rules, link script
└── CLAUDE.md                  # AI assistant project context
```

Which of these directories are the engine and which are the demo game, file by file: [docs/INDEX.md](docs/INDEX.md#engine-or-game-the-source-tree).

## Technical Overview

### Rendering Pipeline

```
CPU: Input → Scene Update → Camera → Model Matrix → Frustum Cull
     → Backface Cull + Lighting (per face group; per vertex for smooth materials)
     → Vertex Cache: MVP Transform + Viewport Map, once per vertex of each visible group
     → Triangles recorded into the frame queue, handed to the RSP at the end of the frame
RDP: Triangle Rasterize → Texture Sample → Z-Buffer → Framebuffer
```

- **Display**: 320x240, 16-bit color, triple-buffered; VI filter and gamma selectable at run time
- **Depth**: 16-bit hardware Z-buffer
- **Triangles**: `rdpq_triangle()` with `TRIFMT_ZBUF_TEX` (textured) or `TRIFMT_ZBUF` (flat), `TRIFMT_ZBUF_SHADE(_TEX)` when fog is on or the material is smooth
- **Textures**: sprites that fit TMEM (the demo's are 32x32) in RGBA16 or CI4, chosen per asset; bilinear filtered, perspective-correct; the TMEM owner loads each distinct texture once per frame when draws are grouped by texture
- **Lighting**: CPU-side Blinn-Phong with a configurable sun, ambient and 4 point lights; flat (once per face group, per triangle on curved surfaces) or smooth (per vertex, interpolated by the RDP) per material; blob and projected shadows
- **Atmosphere**: Hybrid fog (hardware RDP + CPU), sky gradients with a 360-degree panorama band, 7 presets with linked lighting hints, colour grades
- **Input**: controllers read at every vblank; the frame acts on the read of the vblank it starts at, 2 vblanks from read to screen by default in a light scene (1 with low-latency pacing), measured for every frame ([ENGINE.md](docs/ENGINE.md#input-and-latency-s9))
- **Performance**: CPU-bound; 64 flat 32-triangle pillars (~1,000 triangles drawn) hold 60 FPS on the Analogue 3D with 14.6 ms of CPU per frame, 32 need 7.8 ms, and the triangle loop takes about 9 µs per drawn triangle; the Showcase runs at 60 FPS with 8.1–10.8 ms of CPU (3Dos 1.7.0 with the Unleashed+ overclock, the project's benchmark reference since 2026-12; [BENCHMARKS.md](docs/BENCHMARKS.md))
- **Footprint** (2026-12-04, Phase 3 S7b, with D47's anchored data): ROM 917,504 bytes (debug) / 655,360 bytes (release), 852 KB of static code and data in release; the minimal example game 393,216 bytes of release ROM and 588 KB of static RAM. CI fails a release ROM over 4 MB or over 1 MB of static code and data (`tools/rom_budget.py`)

### Critical Hardware Rule

**Fill mode is ONLY for rectangles.** Triangles must use standard (1-cycle) mode or they crash on real hardware. The ares emulator is lenient about this — always test on hardware.

## Documentation

[docs/INDEX.md](docs/INDEX.md) lists the documentation by task ("I want to …") and maps the source tree. Every document:

| Document | Contents |
|---|---|
| [Documentation Index](docs/INDEX.md) | The docs by task, the engine/game map of the source tree, every doc in one line |
| [Getting Started](docs/GETTING_STARTED.md) | The minimal example game: build and run it, read its source, start your own game from a copy |
| [Development Roadmap v2](docs/ROADMAP_v2.md) | Phased plan: tooling & benchmarking, engine hardening, graphics features, Tiny3D, animation, game framework; the defect register; the developer-usability audit (§7.8) |
| [Roadmap v1](docs/ROADMAP.md) | Delivery record for Features 1–10 |
| [Engine Core](docs/ENGINE.md) | Init and its configuration (`EngineConfig`), the frame loop, the frame queue, pacing, input latency |
| [Configuration](docs/CONFIG.md) | Every limit, build option and runtime option: its value, where it is set, whether it is safe to change |
| [Architecture](docs/ARCHITECTURE.md) | N64 hardware overview, libdragon stack, module graph, boot and the frame, a summary of every subsystem, source files |
| [Rendering Pipeline](docs/RENDERING.md) | RDP modes, Z-buffer, triangle formats, the vertex cache, culling, flat and smooth shading, frame structure |
| [Lighting](docs/LIGHTING.md) | Sun, ambient and point lights, shadows, the floor, fog and the sky gradient, the colour grade and fade: API, call order, example, limits, cost |
| [Animated Lights](docs/LIGHT_ANIM.md) | Flicker, pulse, orbit and path animations for point lights |
| [Sky and Post-Effects](docs/SKY.md) | The panorama band and its image contract, the colour grade, the bloom verdict |
| [Display Options](docs/DISPLAY.md) | VI filter and gamma: how a change reaches the VI, cost, how the modes look |
| [Mesh System](docs/MESH_SYSTEM.md) | Mesh builder API, shape library, runtime meshes (JSON, MSH1, `mesh_load()`), geometry placement |
| [Levels of Detail](docs/LOD.md) | LOD chains, distance selection with hysteresis, chains from files |
| [Mesh Viewer](docs/VIEWER.md) | Looking at a mesh before it goes into a scene: counts, load cost, draw time |
| [Showcase](docs/SHOWCASE.md) | The scene the game boots into: courtyard, times of day, measured tour, cost |
| [Particles](docs/PARTICLES.md) | Emitters, effect definitions, the batch renderer |
| [Billboards](docs/BILLBOARDS.md) | Camera-facing textured quads |
| [Animated Sprites](docs/SPRITE_ANIM.md) | Sprite sheets and their player (drawn from stage S7b on) |
| [Texture System](docs/TEXTURES.md) | Asset pipeline, formats (RGBA16, CI4), sprite slots, the TMEM owner, draw order by texture |
| [Audio](docs/AUDIO.md) | Sound module, sound bank, encodings, poll point and measured cost |
| [Camera System](docs/CAMERA.md) | Orbital camera, coordinate system, math library, frustum culling |
| [Collision System](docs/COLLISION.md) | Colliders, raycasting, layers, overlap queries |
| [Physics System](docs/PHYSICS.md) | Gravity, bounce, impulse, semi-fixed timestep, body presets |
| [Scene System](docs/SCENE_SYSTEM.md) | Lifecycle, scene manager, objects with colliders and bodies, transitions, soft reset |
| [Input System](docs/INPUT.md) | Pads, players, action contexts and bindings, analog processing, rumble, latency |
| [Menu System](docs/MENU_SYSTEM.md) | The menu's API and data model, the settings module (a game's options table), the menu driver, the Debug tab's registration |
| [UI](docs/UI.md) | Styles, cached text layers, HUD, menu view |
| [Dialog](docs/DIALOG.md) | JSON conversations, the runner, the text box |
| [Blender MCP](docs/BLENDER_MCP.md) | Driving Blender from Claude Code; meshes and sprites from Blender |
| [Debugging](docs/DEBUGGING.md) | Debug tab (incl. Reset Soak and Menu Sweep), screenshot tour, remote restart and pictures from the console, log channels, RDP validator and capture, golden RDP captures, crash inspector, unit tests |
| [Profiling](docs/PROFILING.md) | CPU profiler, stats, memory, frame time, RDP counters, CSV rows |
| [Benchmarks](docs/BENCHMARKS.md) | Measured performance on the Analogue 3D, stage by stage |
| [Hardware Notes](docs/HARDWARE.md) | Analogue 3D + SummerCart64 facts, RDP rules, CPU caches and code/data placement |
| [Environment Setup](docs/SETUP.md) | Windows 11 and macOS: Docker, libdragon CLI, ares, SummerCart64 + driver |
| [Development Workflow](docs/WORKFLOW.md) | Build cycle, debugging, asset pipeline, parallel work in worktrees, hardware testing |
| [Extending the Engine](docs/EXTENDING.md) | Recipes (a new game, scene, mesh, Blender mesh, many objects, translucent object, decal, texture, animated sprite sheet, Start menu item, a game's own options and Debug items, controls, Debug item, profiler slot, stats counter, benchmark kind, host test, per-triangle render code, sound, dialog, font, atmosphere preset, the floor) and the contribution stage gate |

## Roadmap at a Glance

See [ROADMAP_v2.md](docs/ROADMAP_v2.md) for the full plan with per-feature test plans and benchmark targets; §7.3 has the stages of Phase 3 and §7.7 the waves.

| Phase | Goal |
|-------|------|
| 0 — Environment & baseline | Windows 11 workflow reproducible, ROM verified on ares + Analogue 3D (done 2026-09-12) |
| 1 — Tooling & benchmarking | Per-phase profiler, unified stats, memory/frame-time overlays, RDP validator + capture, benchmark scene + CSV, CI (done 2026-09-23) |
| 2 — Engine hardening | Leaks, renderer correctness, hot paths, mesh memory, UI core and dialog, engine core and frame pacing, cache-pinned render path, scene-owned physics, settings table, input, particle blending, physics on hardware (done 2026-09-25: every benchmark step 7–55 % less CPU, no leaks, input lag 3 → 2 vblanks) |
| 3 — Graphics features (CPU path), in progress | **Done:** measurement, the frame queue, the vertex cache and the mesh draw header (S0–S3: 64 pillars 34 → 60 FPS since the phase began); benchmark kinds from one list and hygiene (S12a, S12b); runtime meshes from Blender and the mesh viewer (S4); Gouraud shading (S5), the sky panorama and colour grades (S9), LOD and animated lights (S10), the Showcase (S15), and the layout defect D37 fixed; the game booting into the Showcase; the TMEM owner and CI4 textures (S6), display options (S11a), sprite animation logic (S7a); transparency and decals (S8), hygiene (S12c: defects, the Start menu in the mesh viewer, mesh memory) and the developer documentation (Wave 4); the engine/game boundary from the 2026-12-03 audit (Wave 5, §7.8: a game-supplied option table, sound bank, textures, presets and fonts, `EngineConfig`, `make GAME=<dir>` and the minimal example game, engine state reset per scene, engine-owned draw loops). **Next:** the sprite renderer (S7b, animated billboards and particles), the documentation passes, material effects (S11b), a PGO spike (S13, optional), the phase exit (S14) |
| 4 — Milestone 1: Tiny3D | Tiny3D RSP rendering, Blender/Fast64 → GLTF → ROM pipeline, 64+ objects at 60 FPS |
| 5 — Milestone 2: Animation | Skeletal animation, character controller, state machine, entity pattern, FFT grid track |
| 6 — Milestone 3: Game framework | Souls-like arena, turn-based battle system, save/load, AI |

## License

MIT

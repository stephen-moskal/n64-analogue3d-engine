# CLAUDE.md - N64 Dev Engine

## Project Overview
Nintendo 64 homebrew game engine built on libdragon (`preview` branch, vendored as the `libdragon/` git submodule pinned at `39d0d6096`, 2026-09-15; upgraded from `10f3bd43e` in Phase 2 S4b). Verified on real hardware (Analogue 3D via SummerCart64) and in the ares emulator. Long-term goal: an action-RPG engine supporting souls-like combat and Final Fantasy Tactics-style battles, general enough for other genres.

Current state (2026-12-02): engine features from v1 (mesh system, multi-object scenes, camera, collision, physics, lighting + shadows, billboards, particles, fog/atmosphere, audio, action-mapped input, tabbed menu, text) plus the Phase 1 developer tooling in `src/debug/` (profiler, stats, memory, frame time, overlay pages, RDP counters, RDP capture, crash test, Reset Soak, Menu Sweep), a benchmark scene, host unit tests and CI. Planning lives in `docs/ROADMAP_v2.md`: Phases 0, 1 and 2 are done. Phase 2 (engine hardening, S0–S13, 2026-09-23..25; stage log in ROADMAP_v2 §6.5) added the libdragon upgrade and sound module, the UI core (cached text, three styles, dialog system), the engine core in src/engine/ (frame pacing, hot code and data pinned to fixed cache colours), scene-owned physics and colliders, the settings table, input for 4 players with measured lag, particle blend modes and resting-contact physics; every benchmark step needs 7–55 % less CPU than at its start. Phase 3 (ROADMAP_v2 §7) is in progress: S0 kickoff and S1 measurement 2026-09-25 (libdragon's triangle submission is 55 % of a pillar's triangle cost; D37 is not RDRAM placement; golden RDP captures for S3); S2 2026-09-25 (D38 fixed: the frame queue and the asynchronous audio mix; 48 pillars 40.6 → 60 FPS); S3a 2026-09-25 (the vertex cache: each visible face group's vertices transformed once, 25–31 % less CPU per drawn triangle); S3b 2026-12-02 (the mesh draw header: face groups and materials placed with the geometry, D26 fixed). Since 2026-12-02 the remaining stages run in parallel waves (ROADMAP_v2 §7.3, §7.7; "Parallel Work" below): S12a 2026-12-02 (benchmark kinds from one list, the object loop driven by a pinned table, boot playlists); Wave 1 2026-12-02 (S12b: D40 fixed, the Start menu's text cache freed while closed; S4: runtime mesh assets from Blender, `mesh_load()`, the mesh viewer scene, Bench = Assets); Wave 2 2026-12-02 (S9: the sky panorama and colour grades; S10: mesh LOD chains and animated point lights; S5: Gouraud shading per material; S15: the showcase scene, a courtyard of Blender meshes around the relic cube; all verified on the console in chains that ran unattended); next Wave 3 (S6 TMEM + CI4, S11a display options, S7a sprite animation logic), then the other graphics features; Tiny3D after that. Wave 2 tooling 2026-12-02: debug ROMs restart remotely into the next uploaded ROM and send pictures of the screen (`src/debug/remote.c`), so console sittings run as unattended chains (`tools/a3d_run.ps1`); D37 found with such chains and fixed (the render path's unnamed float constants are pinned). Open defects: D42, D43, and the heap items of ROADMAP_v2 §6.3. The engine is CPU-bound (see `docs/BENCHMARKS.md`). **Benchmark reference since 2026-12-02: the Analogue 3D on 3Dos 1.7.0 with the Unleashed+ overclock** (D41): the same ROM needs 6–12 % less CPU and far less RDP time than in September, so the `docs/benchmarks/2026-09-*.csv` files are records, not comparison points; the Phase 3 start reference is `docs/benchmarks/2026-12-02-p3-start-p2s13-all-bootbench-debug-a3d.csv`. In that mode 64 pillars run at 60 FPS (14.6 ms) and a drawn triangle costs 9.0 µs (flat pillar) to 13.5–19 µs (smooth boulder, smooth sphere); the showcase scene takes 8.3–11.1 ms of CPU at 60 FPS. The comparison point for Wave 3 is `docs/benchmarks/2026-12-02-p3-w2-final-all-bootbench-debug-a3d.csv`.

## Build & Deploy
Development happens on Windows 11 (PowerShell) and macOS. The `libdragon` npm CLI runs `make` inside the Docker container `ghcr.io/dragonminded/libdragon:preview` (config in `.libdragon/config.json`, vendor strategy = submodule). Full setup: `docs/SETUP.md`.

```powershell
libdragon make                    # debug build -> engine-debug.z64 (validator, asserts, profiler)
libdragon make BUILD=release      # release build -> engine.z64 (debug code compiled out)
libdragon make BENCH=1            # engine-debug-bench.z64: boots straight into the full benchmark (BENCH_KIND=AUDIO: one kind)
libdragon make BENCH=1 BENCH_KIND="ALL MESH"   # several kinds after one reset; a BENCH_PLAYLIST,END row ends the run
libdragon make BENCH=1 BENCH_KIND=MESH BENCH_RDPLOG=1   # + one RDP capture per step: golden captures (docs/DEBUGGING.md)
libdragon make BENCH=1 BENCH_KIND=SKY BENCH_SHOTS=1     # + one picture of the screen per step, sent to the PC (SC64; docs/DEBUGGING.md)
libdragon make TOUR=1             # engine-debug-tour.z64: scripted screenshot tour of the demo (README images)
libdragon make SHOWCASE=1         # engine-debug-showcase.z64: boots into the showcase scene and runs its measured tour (SHOW rows, pictures)
libdragon make clean              # also deletes generated filesystem/ assets; next make regenerates them
libdragon install                 # rebuild libdragon into the container after touching the submodule
libdragon exec bash tools/ci_build.sh   # what CI runs: the tools' self-tests, both ROMs (warnings fail), host tests, budgets, hot-text and hot-data layout

ares .\engine-debug.z64             # emulator (macOS: open -a ares engine-debug.z64); Homebrew Mode on
sc64deployer upload .\engine-debug.z64   # cart over USB, then power on / reset the console
sc64deployer debug                # second terminal: debugf()/usblog output from the ROM
tools\a3d_run.ps1 -Roms a.z64,b.z64   # a chain of ROMs on the console, each restarted remotely and captured to build\usb-<name>.log
```

VS Code tasks (`.vscode/tasks.json`) wrap the same commands with per-OS variants; `Ctrl+Shift+B` builds.

## Repository Gotchas
- **Line endings must be LF.** The container reads `Makefile`/`n64.mk`/`build.sh` from the bind mount. `.gitattributes` forces LF; on Windows the repo and the `libdragon/` submodule also need `core.autocrlf=false` + `core.eol=lf` and a re-checkout (SETUP.md step 6).
- Sprites: `assets/<name>.mksprite` (one line of mksprite flags) overrides `MKSPRITE_FLAGS` for that sprite (docs/TEXTURES.md).
- **Generated assets are not committed.** `filesystem/*.sprite`, `filesystem/audio/**`, `filesystem/fonts/**`, `filesystem/dialog/**` and `filesystem/meshes/**` are built from `assets/` by `mksprite`/`audioconv64` and the Python tools; their format depends on the libdragon version (a stale `.wav64` asserts `invalid version` at boot). Run `libdragon make clean` after changing the submodule.
- `libdragon make` does not rebuild libdragon; `libdragon install` does. To move an existing project to another toolchain image: `libdragon init -i <image>`.
- Toolchain (the `:preview` image): GCC 16.2, binutils 2.45; every file is built with `-mfix4300` (VR4300 multiply errata). The Makefile sets `LIBDRAGON_PREVIEW = 1`: libdragon APIs still marked preview are allowed but each use warns.
- At this libdragon version `mksprite` compresses sprites and `audioconv64` encodes `.wav64` as VADPCM by default; any `.wav64` use links the Opus and ULC codecs (~40 KB). Decoding Opus needs the full decoder (~94 KB more RAM): opt-in with `make SND_OPUS=1` (docs/AUDIO.md).
- Build options that change code (`SND_OPUS`) are recorded in `build/<variant>/options.stamp`; changing one rebuilds that variant. Debug-only ROM data (the audio benchmark's extra tracks) is built under `build/<variant>/fs-debug/` and staged into debug ROMs only; release ROMs pack `filesystem/` alone. Changing an `AUDIOCONV_*` flag does not re-encode existing files (`libdragon make clean`).
- **Audio mixing runs right after `display_get()`** (`audio_poll()` in `engine.c`). Each mixed buffer is a high-priority RSP job; since Phase 3 S2 the CPU queues it and carries on (`SND_MIX_ASYNC`, `mixer_try_play`), because waiting for it cost 6–9.5 ms per frame near the budget (D38). `snd_starved` counts audio gaps. Rerun Bench = Audio when the frame loop or the RSP load changes.
- **Frame queue (Phase 3 S2, docs/ENGINE.md):** the engine records each frame's drawing into an rspq queue (a pool of four, usually two in flight) and submits it at the end of the frame, so the CPU never stalls on libdragon's SYNC_FULL hold (48 pillars 40.6 → 60 FPS). While it records (scene draw and overlay), drawing code must not call `rspq_wait()` or libdragon's deferred calls (they assert); free surfaces with `engine_call_after_rdp()`. Each queue keeps its largest frame's size (~100 B per triangle) until a scene switch releases it (`engine_frame_queue_release()`). Where the CPU now keeps up with 60 FPS, frames queue ahead in the triple buffer (+~1 vblank of lag; Latency = Lowest avoids it). Sound effects must be mono (one mixer channel per voice) and share one encoding.
- libdragon audio quirks the sound module works around (docs/AUDIO.md):
  - Mixer channels are limited to the output rate unless raised, and Opus is always 48 kHz: `snd_init()` raises the limits to the fastest sound in the bank (D30).
  - A channel's sample ring reused across encodings after Opus/ULC asserts `samplebuffer too small`, so music slots get a fresh ring per track change (D31).
  - VADPCM can only seek to skip points, so muted music restarts from the top.
- The Makefile compiles every `src/*.c` and `src/*/*.c` automatically, per variant into `build/debug/`, `build/release/` (or `build/<variant>-bench/` with `BENCH=1`), and includes the generated `.d` files so header edits rebuild dependents. `-Wall -Werror` applies to the engine and to the host tests, except that libdragon's `n64.mk` keeps the `-Wunused-*` family non-fatal; `tools/ci_build.sh` fails on any compiler warning.
- `debugf`/`assertf` are compiled out of release builds (`NDEBUG`), so logs, CSV dumps and benchmark output need the debug ROM. Both variants are `-O2`.
- Python tools run in the container: `libdragon exec python3 tools/<tool>.py ...` (no host Python needed).
- The RDP validator is off at boot and toggled from the Debug tab; it must be toggled at a frame boundary (`rspq_wait()` first). While it is on, the A3D tears in the lower screen: libdragon validates inside interrupt handlers with interrupts off, so the vblank flip lands mid-picture (D18, root-caused S6.4; libdragon `VI WARNING` lines, the torn-frame counter). Not an engine bug; judge visuals and timing with it off.
- `sc64deployer debug` holds the COM port (stop it before `upload`) and exits when stdin closes.
- New `.c` files: add a profiler slot / stats counter where they do per-frame work; new Debug tab items go at the end of `DebugMenuItem`. Recipes for scenes, meshes, textures, menu items, profiler slots, stats counters, benchmark kinds and host tests: `docs/EXTENDING.md`.
- **Render-path code placement matters.** The VR4300 I-cache is 16 KB direct-mapped; a triangle loop that collides with `rdpq_triangle_rsp` costs ~1,100 cycles per triangle. Per-triangle code is `ENGINE_HOT` (`src/engine/hot.h`) and linked in the hot-text block (`src/engine/hot_text.ld`, inserted into libdragon's `n64.ld` as `build/<variant>/engine.ld`). `hot_text.ld` selects code by **object file name**, so renaming or splitting a render `.c` file means updating it; `tools/hot_text.py` runs in CI and must stay clean. Texture uploads (~7 KB of libdragon code) cannot fit in the mesh phase, so `mesh_draw` skips repeat uploads instead of pinning them. Per-triangle scratch arrays take `ENGINE_NOINIT` (libdragon's `-ftrivial-auto-var-init=pattern` memsets them otherwise). Static data the drawing loops touch is pinned to fixed D-cache colours away from the stack by `src/engine/hot_data.ld` (by input-section name, libdragon's included; D34); `tools/hot_data.py` runs in CI, and a new per-element array or counter must be added to both. A source file's float constants live in its unnamed `.sdata` block: the blocks of files with pinned code are pinned too (colours 0x1C00 / 0x1E40), a new render `.c` file must be added to `hot_data.ld`'s `sdata` part (the checker fails otherwise), and the per-triangle part holds 448 bytes (D37). Per-object loops around a drawing function are pinned too (`ENGINE_HOT_LOOP` / `ENGINE_HOT_HEAD`, roots in `hot_text.py`'s `PHASES`; `ENGINE_HOT_FLOOR` pins a floor-only helper beside the floor code; `ENGINE_HOT_LOOP_ALT` is for another scene's loop around `mesh_draw`: it shares the benchmark loop's I-cache lines, because only one scene runs at a time and the mesh phase has about 110 bytes left, and its scene gets its own mesh phase in the checkers; such a loop draws from the engine's pinned per-object table, `src/engine/instance_table.h`), as is libdragon's command-buffer switch (every ~20–30 triangles). Draw code passes the renderers `scene_view_camera()` / `scene_view_light()` (pinned per-frame copies), never `&scene->camera` / `&scene->lighting` (D35). See `docs/HARDWARE.md`.
- Scene objects (docs/SCENE_SYSTEM.md): `scene_add_object()` starts the copy with no collider or body; attach them with `scene_object_set_collider()` / `scene_object_set_body()`. `scene_update()` then steps `Scene.physics` after `on_update`, moves each object to its body and each collider to its object, and `scene_remove_object()` removes both. Set `PhysicsBody.kinematic` to move a body by hand. A resting body keeps `grounded` set on every physics step (an impact slower than two steps of gravity is resting contact, D39): gate jumps on it. Shadow casting and selection go by `SceneObject.flags`, never by index ranges (D20).
- Every mesh builder ends with `mesh_finalize()` (bounds, group analysis, exact-size geometry block); nothing can be added afterwards. It places the block at a fixed D-cache colour (window `ENGINE_GEOMETRY_COLOUR_LO`–`_HI` in `src/engine/hot.h`, checked by `hot_data.py`; D26), packing blocks from the window's start after each `scene_init()` (`mesh_placement_reset()`). The block starts with a draw header, the face groups and the materials (Phase 3 S3b): `mesh_draw()` and the projected shadows read only `mesh->draw` from the `Mesh`, so change a material after finalizing with `mesh_set_material()`, and a `Mesh` copied by value needs its own header (Bench = Layout's copies).
- **Runtime meshes (Phase 3 S4, docs/MESH_SYSTEM.md "Runtime meshes"):** `assets/meshes/<name>.json` (the committed source; Blender never runs in the build) → `tools/mesh_build.py` (the rules: winding against the normals, unit normals, textures within 4 KB of TMEM, no denormal values, limits read from `mesh.h`; it splits groups over 32 vertices like `mesh_finalize()`) → `rom:/meshes/<name>.mesh` (MSH1). Load with `mesh_load()` after `scene_init()`, free with `mesh_cleanup()`; a failed load leaves an empty finalized mesh that is safe to draw; textures come from the caller's resolver. `assets/meshes/{pillar,platform,pyramid,sphere}.json` are dumps of `mesh_defs.c` that the host tests check: after changing `mesh_defs.c`, copy `tests/host/build/mesh_dump/*.json` over them. Blender meshes come from `tools/blender_mesh_export.py` in JSON mode (docs/BLENDER_MCP.md; sources in `assets/blender/`). Look at a new mesh in the viewer first (Debug → Scene = Viewer, docs/VIEWER.md): keep its geometry block under ~3 KB, and note that a flat-shaded curved shape pays for three vertices per triangle.
- **Smooth shading (Phase 3 S5, docs/RENDERING.md):** `Material.shading` (FLAT default, SMOOTH; from the mesh file or the builder) makes a group's vertices lit one by one (ambient, sun, the point lights that reach the object, specular) and drawn with the shade formats; flat groups keep the old path bit for bit. Lighting runs in object space when the model matrix has a uniform scale, else in world space (+38 % on smooth spheres). `mesh_set_shading_override()` forces flat (the demo's Lighting → Shading option, the viewer's C-Right; Bench = Mesh always forces flat, so it stays the flat reference and its golden RDP hashes hold; Bench = Shade measures smooth). Specular shininess is used as a power of two (rounded down; debug builds assert). The per-draw light setup is cold code (~1.2 KB, `shade_records_cold`): many tiny smooth objects pay it per draw. The mesh phase is at 15.6 of 16 KB of I-cache in the debug build: a change to `mesh.c` or `lighting.c` must report its size.
- Mesh winding: front faces are counter-clockwise seen from outside (the curved-group cull and the projected-shadow cull depend on it; `tests/host/test_mesh.c` checks the `mesh_defs` shapes).
- The camera rebuilds its matrices only when `dirty` (set by the `camera_*` setters) or when following a target; code that edits `Camera` fields directly must set `dirty`.
- **Input (S9, docs/INPUT.md):** the engine polls the controllers once per frame, after `display_get()` and before the scene update (`input_poll`); scenes read actions (`action_pressed(player, id)` ...), never `joypad_poll()` / `joypad_get_*()` (the vblank interrupt polls the joypad module too; raw state is `input_pad(port)`). Actions come from per-player context stacks: a scene pushes its contexts in `on_init` and pops them in `on_cleanup`; the engine's `action_ctx_ui` (modal) is pushed for whoever drives a menu or dialog, `action_ctx_debug` (D-Up/D-Down) sits below every game context. Game action ids start at `ACTION_GAME_FIRST`; the demo's are in `src/scenes/demo_controls.c`. `menu_update()` and `textbox_update()` take a `UiInput` (`action_ui(player)`). The default sync, `INPUT_SYNC_AUTO`, waits for the vblank's read only while the average CPU work is under 70 % of the budget. The engine's vblank handler must stay installed before `joypad_init()` (it notes the SI state before libdragon queues the read), and VI registers are read with `vi_read()` in vblank handlers (libdragon writes them after all handlers ran).
- The Start menu is driven by the demo scene only (any player's Start opens it; the opener drives it). Its text cache (~98 KB of heap) exists only while the menu is open: every open renders the whole tab, and the demo's cleanup closes an open menu as Cancel (Phase 3 S12b). A tab with no enabled item has no cursor (`MENU_NO_CURSOR`). The menu is nearly full (6/6 tabs; Debug uses 12 of 12 items (its Scene item: Demo / Benchmark / Viewer / Showcase), Settings 10, Lighting 12 (full), Environ 8, Controls 11; an item holds up to 24 choices) and `menu_add_item` returns -1 past the limits.
- Game options (Start menu tabs 0–4) are one table in `src/ui/settings.c`: label, choices and values side by side with static asserts. Read them by `SettingId` with the typed accessors and apply them when they change (`settings_take` / `settings_take_range`); never index the Start menu by raw tab or item numbers (D10). `demo_init()` calls `settings_invalidate()` so every option is re-applied after a reset (D27).
- **Sky panorama and colour grade (Phase 3 S9, docs/SKY.md):** `sky_draw()` draws the gradient, then a 1280×64 CI4 horizon band in copy mode whose TMEM loads are done by hand (tile coordinates stop at 1023: `rdpq_tex_upload_sub()` asserts on images wider than 1024). It leaves TMEM holding its last piece and palette (TEXTURES.md, "Other TMEM clients"), and copy mode needs the scissor's left edge at 0. Fog and light tint the band through its palette. The grade and the scene fade are one blended full-screen rectangle each (`postfx.c`): about 1.6 ms of RDP time, which no single pass can undercut (76,800 blended pixels), so the grade is Off by default. A scene with 3D work in its post-draw draws the grade itself (`grade_set_deferred`). A panorama image must follow the contract in SKY.md (entry 0 transparent, entry 1 the haze, horizon at row 56, haze only growing downwards); the source of the demo's is `assets/blender/sky_panorama.blend`.
- **LOD and animated lights (Phase 3 S10, docs/LOD.md, docs/LIGHT_ANIM.md):** a `MeshLOD` chain holds up to four levels; a level is chosen in `on_update` by rewriting the object's mesh pointer (`mesh_lod_select`, or `mesh_lod_bands` for many objects of one size: distance over world radius, switches at ratios 8 / 16 / 32 with ±10 % hysteresis and a bias), never in draw code. Level files are `assets/meshes/<name>_lod<k>.json`, loaded with the chain (`mesh_lod_chain_load`); Bench = Assets and the level-0 list skip them. Keep every level one vertex group where possible: a smooth group over 32 vertices is split and its seam vertices duplicated (a 42-vertex boulder became 85 vertices and left the geometry colour window). `light_anim_update()` (flicker, pulse, orbit, path; fixed-point phase, no libm) writes `scene->lighting.point_lights[]` in `on_update`; `LightAnimTrack` restores the owner's values when the animation goes off.
- Particle emitters keep the `ParticleEmitterDef` pointer: definitions must have static storage. `particle_draw()` draws every alpha-blended emitter before every additive one and does not depth-sort (docs/PARTICLES.md).
- Frame pacing (docs/ENGINE.md): `dt` is `display_get_delta_time()` and the 30 FPS cap is `engine_set_fps_limit()` (libdragon's display limit, no busy-wait). Under triple buffering the loop time jitters (~12.5/21 ms) while every frame still reaches the screen on time, so judge smoothness by presented frames (Frame page "Shown late", `FTP` / `BENCH_PRESENT` rows), not loop p99.
- **Record the console's firmware and overclock setting with every measurement, and compare a result only with a run of the same sitting** (D41: the reference is 3Dos 1.7.0 with Unleashed+; a sitting starts with an anchor ROM of the last committed stage).
- Measuring on the A3D: the first ~7.5 s after every reset run ~35–47 % slower (D32; boot-to-benchmark ROMs settle 15 s). Before S6.3, builds that differed only in unrelated code differed ~10 % on mesh-heavy steps because static data slid through the D-cache (D34); since S7.1 the render path's code, static data and per-object loops are pinned and since S9.1 mesh geometry too, and since Phase 3 S3b drawing reads a mesh's face groups and materials from its geometry block (`mesh->draw`), so where a `Mesh` struct sits no longer matters (D26 fixed: a `LAYOUT_PAD=448` build stays within 1 % on mesh steps). Until Wave 2 per-primitive costs moved up to 12 % between builds (D37): the render path's unnamed float constants sat on the pinned triangle formats' cache lines in some builds; they are pinned now, and five differently padded builds measure the same 8.98 µs per drawn triangle. Still moving: cold per-frame code (the benchmark HUD's text, ~±50 µs) and per-object work (~±0.5 % on pillar steps). Near the 5 % gate, use a same-ROM A/B or `make LAYOUT_PAD=448` (it moves every unpinned function and static variable; `LAYOUT_PAD_TEXT` / `LAYOUT_PAD_DATA` / `_RODATA` / `_SBSS` / `_BSS` move one kind) to check that a result is not layout; `make HEAP_PAD=N` moves only the heap (framebuffers, command buffers) with identical code. Console runs cost no manual work (`tools/a3d_run.ps1`), so sweep instead of guessing.
- Text: render a laid-out paragraph with `text_render_paragraph()`, never `rdpq_paragraph_render()` directly. The font sets its mode in a recorded block that rdpq's CPU-side tracking misses; after a fill-mode clear this silently broke later `text_draw()` calls (docs/UI.md).
- UI text: `text_draw()` sets standard mode before each print (a font sets its mode in a recorded block the CPU-side tracking does not see; without it, text after fill/copy-mode drawing comes out invisible). Text cached in a `UiLayer` needs a plain monochrome font (`FONT_UI_*`, from `assets/fonts/`): libdragon's outlined builtins leave the alpha bit clear offscreen. Layer slot boxes are widened to 4-pixel columns (fill mode on 16-bit surfaces needs them). `menu_draw(menu, view)` takes a `MenuView`.

## Architecture

### Source Layout
```
src/main.c                 the demo game: Start menu (settings_init + the Debug tab), scene manager, scene switches (app_frame)
src/math/vec3.h            vec3 math (header-only)
src/render/                camera (orbital/fixed/follow, frustum, collision), mesh (builder mesh_build.c + mesh_draw()),
                           mesh_defs (pillar/platform/pyramid/sphere), cube, lighting (Blinn-Phong, sun,
                           4 point lights), shadow (blob + projected), billboard, particle (128 pool: simulation
                           particle.c, renderer particle_draw.c), atmosphere (fog, sky, 7 presets), floor (10x10 grid),
                           texture (16 slots), skybox + sky_band (the horizon panorama; sky_band is its pure arithmetic,
                           host-tested), postfx + postfx_grade (colour grade presets, the full-screen fade rectangle),
                           mesh_lod (LOD chains: selection with hysteresis, bands, the chain loader; host-tested),
                           light_anim (animated point lights, LightAnimTrack; host-tested)
src/input/                 pad (PadState per port), action (players, context stacks, bindings, action state; pure,
                           host-tested), input (the input core: joypad, fresh-read wait, vblank sampling, rumble, lag)
src/collision/             sphere/AABB colliders (64 max), raycasts, 16-bit layer masks
src/physics/               semi-fixed timestep bodies, gravity, bounce, ground raycast
src/scene/                 Scene/SceneObject lifecycle, SceneManager, transitions, soft reset, background (sky or clear);
                           scene_objects.c: objects own a collider and a physics body (Scene.physics), flags (host-tested)
src/scenes/demo_scene.c    the demo (objects, menu semantics, HUD), the largest file; demo_controls.c (its actions and
                           bindings), demo_tour.c (make TOUR=1: scripted screenshot tour)
src/scenes/viewer_scene.c  mesh viewer (Debug > Scene = Viewer, docs/VIEWER.md): the built-in shapes and every rom:/meshes/*.mesh,
                           one at a time, with counts, load time, heap, block colours and draw time; asset_view.c is its pure
                           logic (host-tested)
src/scenes/showcase_scene.c  the showcase (Debug > Scene = Showcase, docs/SHOWCASE.md): a courtyard of Blender meshes around the relic cube
                           (22 props from the pinned instance table, LOD chains, four animated lights, times of day with
                           grades, the panorama); a measured tour of ten views (make SHOWCASE=1: SHOW rows and one picture
                           per view); showcase_view.c is its pure logic (host-tested)
src/scenes/benchmark_scene.c   stress test (All = 28 steps, plus Layout, Overload, Audio, UI, Latency, Mesh, RSP, Assets, Sky, LOD, Shade). Kinds are one
                           BENCH_KINDS line each (benchmark_scene.h); a new kind lives in its own bench_<kind>.c behind
                           bench_kind.h (bench_mesh.c is the example) and fills the pinned instance table; BENCH / BENCH_PRESENT /
                           BENCH_PROF / BENCH_INPUT / BENCH_RSPSTATE / BENCH_LAYOUT rows
src/audio/                 sound module (snd_*): crossfading music slots, 8 prioritised SFX voices, positional sound,
                           master/music/SFX volume ramps; snd_mix (pure, host-tested); sound_bank table
src/ui/                    text (fonts, text_draw), menu (model + UiInput, host-tested), ui_input (UiInput), settings (the game's options: one table
                           of choices and values, typed accessors, change tracking; host-tested), menu_view (drawing in a UiStyle),
                           ui_layer (cached text slots), ui_hud (HUD panels), ui_style (Debug/Classic/Minimal),
                           ui_draw (rectangles, gradients, gauges), textbox (dialog box: pages, reveal, choices); docs/UI.md
src/dialog/                dialog runner (pure, host-tested): banks compiled from assets/dialog/*.json; docs/DIALOG.md
src/debug/                 engine_debug.h (build switches), debug_menu (Debug tab + D-Up/D-Down), stats,
                           profiler (+ RDP counters), memstats, frametime, overlay, rdp_debug, testbed (Reset Soak, Menu Sweep),
                           remote (SC64: restart into an uploaded ROM on the PC's request, pictures of the screen over USB)
src/engine/                engine.c/h (engine_init: display 320x240 16-bit triple-buffered, rdpq, DFS, input, text, audio,
                           Z-buffer; engine_run: the variable-timestep frame loop), engine_config.h (screen size, FB count,
                           max dt, guard band: use these, never literals), the frame queue (engine.c, frame_queue.h:
                           engine_frame_queue_release; engine_call_after_rdp), hot.h (ENGINE_HOT, _LOOP, _HEAD, _FLOOR,
                           ENGINE_NOINIT, the mesh geometry colour window), hot_text.ld / hot_data.ld (I- and D-cache
                           placement of the render path, inserted into n64.ld by engine_ld.awk), instance_table.h (the pinned per-object
                           draw table of the running scene, shared by the benchmark and the showcase), layout_pad.c
                           (make LAYOUT_PAD=N; make HEAP_PAD=N moves only the heap); docs/ENGINE.md
tests/host/                host unit tests with a libdragon shim (libdragon exec make -C tests/host run)
tools/                     bench_compare.py (--prof), bench_slots.py, hot_text.py, hot_data.py, hot_map.py (the pinned layout
                           without addresses: hot-neutral or hot-changing), stack_map.py, rdp_log_to_hex.py, rom_budget.py,
                           bench_split.py (a playlist log into one CSV per kind), linkcheck.py, ci_build.sh, wt.sh (build a worktree),
                           ares_run.ps1, usb_capture.ps1, a3d_run.ps1 (a chain of ROMs on the
                           console, unattended), a3d_shots.ps1 (names the pictures a run sent), rspq_profile.ps1,
                           gen_placeholder_audio.py, dialog_build.py (dialog JSON -> .dlg, run by the Makefile),
                           disasm.sh (one function's disassembly: check what the compiler made of a hot loop),
                           mesh_build.py (mesh JSON -> MSH1 .mesh, the mesh rules; run by the Makefile),
                           blender_mesh_export.py (runs inside Blender: mesh -> runtime mesh JSON or C builder tables; docs/BLENDER_MCP.md)
assets/                    source PNGs, WAVs, fonts, dialog JSON, mesh JSON (meshes/), .blend sources (blender/); filesystem/ holds the generated outputs (ignored)
```

### Rendering Pipeline
CPU software transform + hardware RDP rasterization, hardware 16-bit Z-buffer (no painter's sort):
1. CPU (`mesh_draw()`): bounding-sphere frustum cull, Blinn-Phong lighting and back-face cull once per flat face group (per triangle for curved groups such as sphere bands), then the vertex cache (Phase 3 S3): each visible group's vertices (at most 32, `mesh_finalize()` splits groups) transformed once into records in the triangle formats' layout (MVP, near-plane/guard-band flags, viewport map), triangles submitted straight from them.
2. RDP: `rdpq_triangle()` with `TRIFMT_ZBUF` (flat) / `TRIFMT_ZBUF_TEX` (textured), or `TRIFMT_ZBUF_SHADE(_TEX)` when fog is on (fog uses shade alpha); per-frame TMEM uploads (32x32 RGBA16 sprites); fill rectangles for the sky gradient and UI panels.

### Critical Hardware Rules
- **Fill mode is ONLY for rectangles.** Triangles MUST use 1-cycle (standard) mode or they crash on real hardware:
  ```c
  // CORRECT for triangles:
  rdpq_set_mode_standard();
  rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
  rdpq_set_prim_color(color);
  rdpq_triangle(&TRIFMT_FILL, v1, v2, v3);

  // CORRECT for rectangles:
  rdpq_set_mode_fill(color);
  rdpq_fill_rectangle(x0, y0, x1, y1);

  // WRONG — crashes on hardware, works in emulators:
  rdpq_set_mode_fill(color);
  rdpq_triangle(...);
  ```
- `TRIFMT_ZBUF_*` formats need a Z-buffer attached (`rdpq_attach(fb, &zbuf)`); particles and shadows use Z-read on / Z-write off.
- Ares emulator is lenient — always verify on hardware/FPGA. `rdpq_debug_start()` catches many of these mistakes at runtime.
- RSP timeout in `display_get` usually means RDP pipeline misconfiguration.
- 4 MB RDRAM, 4 KB TMEM (a 32x32 RGBA16 texture is 2 KB), DMA buffers uncached and 8-byte aligned.

## Conventions
- All source in `src/`, headers alongside their `.c` files; one subsystem per directory; each subsystem has a `docs/*.md`.
- Makefile uses libdragon's `n64.mk` include system; assets convert at build time into `filesystem/` (bundled into the `.dfs`).
- Work is incremental and measurable: every feature in ROADMAP_v2 has a test plan (ares + hardware) and a benchmark metric; a feature is done only when it runs on the Analogue 3D. The stage gate (CI script, ares, A3D checklist, `bench_compare.py`, a BENCHMARKS.md row) is in ROADMAP_v2 §6.4 and `docs/EXTENDING.md`.
- IDE will show clang errors for libdragon headers — expected (cross-compilation toolchain).

## Parallel Work (since 2026-12-02; ROADMAP_v2 §7.7, docs/WORKFLOW.md)
- Stages are developed in parallel by subagents (`.claude/agents/n64-stage-dev.md`, `n64-stage-review.md`), each in a worktree `.claude/worktrees/<id>` on branch `stage/<id>`, created by the orchestrator with `git worktree add` (not the Agent tool's own isolation). Agents keep their shell at the main root.
- **Never run the `libdragon` CLI with a worktree as the working directory** (it would create a second container). Build a worktree with `bash tools/wt.sh <id> seed|make|host|ci|hotmap [main]` from the main root. `libdragon install` and submodule changes happen on `main` between waves.
- A stage is **hot-neutral** when `tools/hot_map.py` shows the same pinned layout as its base, else **hot-changing** (any new `ENGINE_HOT*` function counts). At most one hot-changing stage per wave, integrated last; only the orchestrator edits `hot_text.ld`, `hot_data.ld`, `hot_text.py`, `hot_data.py`.
- Integration is on a local `wave/<n>` branch, one squashed commit per stage. `main` gets a stage's commit only after its Analogue 3D result (one sitting per wave, run as an unattended chain with `tools\a3d_run.ps1`: an anchor ROM of the last committed stage, then one ROM per stage, each compared with the one before; the decision rule is in ROADMAP_v2 §7.7). The user pushes.
- ares: only through `tools\ares_run.ps1` (pictures of the ares window only, one ares at a time); tell the user before a wave whose agents may open ares windows. Console captures: `tools\usb_capture.ps1`; never stop one while a test may be running (`a3d_run.ps1` refuses to start over a running capture). A debug ROM on the SC64 restarts into the next uploaded ROM by itself; a release ROM or a crash screen needs the reset button.

## Reference Documentation
- Engine core: `docs/ENGINE.md`
- Planning: `docs/ROADMAP_v2.md` (current), `docs/ROADMAP.md` (v1 record of Features 1–10)
- Environment/workflow: `docs/SETUP.md`, `docs/WORKFLOW.md`, `docs/EXTENDING.md` (how-to recipes, contributing)
- Tooling: `docs/DEBUGGING.md`, `docs/PROFILING.md`, `docs/BENCHMARKS.md`, `docs/HARDWARE.md`, `docs/BLENDER_MCP.md` (Blender MCP server, meshes and sprites from Blender)
- Systems: `docs/ARCHITECTURE.md`, `docs/RENDERING.md`, `docs/SKY.md`, `docs/LOD.md`, `docs/LIGHT_ANIM.md`, `docs/SHOWCASE.md`, `docs/MESH_SYSTEM.md`, `docs/VIEWER.md`, `docs/CAMERA.md`, `docs/TEXTURES.md`, `docs/BILLBOARDS.md`, `docs/PARTICLES.md`, `docs/AUDIO.md`, `docs/COLLISION.md`, `docs/PHYSICS.md`, `docs/SCENE_SYSTEM.md`, `docs/INPUT.md`, `docs/MENU_SYSTEM.md`, `docs/UI.md`
- External: libdragon sources in `libdragon/` (submodule); optional N64 reference collection `../awesome-n64-development/` if checked out beside this repo

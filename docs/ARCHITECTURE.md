# Architecture Overview

N64 hardware fundamentals, the libdragon software stack, and engine design.

## N64 Hardware

### CPU: VR4300

- **Architecture:** MIPS III 64-bit
- **Clock:** 93.75 MHz
- **Cache:** 16KB instruction, 8KB data
- **Memory:** 4MB RDRAM (8MB with Expansion Pak)

The CPU handles game logic, 3D math (transforms, projection, lighting, culling), and orchestrates the RCP.

### RCP (Reality Co-Processor)

#### RSP (Reality Signal Processor)
- **Purpose:** Geometry transformation, lighting, audio
- **Clock:** 62.5 MHz
- **Memory:** 4KB instruction, 4KB data (DMEM)
- **Architecture:** Vector processor (8x 16-bit SIMD)

The RSP runs microcode for vertex transformation and audio mixing. The engine's own render path does its vertex transforms on the CPU; since Phase 4, Tiny3D is a second, optional render path that transforms and lights on the RSP, switched on per game at build time and drawn in the same frame as the CPU path through the module `src/model/` ([RENDER_PATHS.md](RENDER_PATHS.md), [MODELS.md](MODELS.md), [ROADMAP_v2.md](ROADMAP_v2.md) §8).

#### RDP (Reality Display Processor)
- **Purpose:** Rasterization, texturing, blending
- **TMEM:** 4KB texture cache
- **Features:** Triangle rasterization, texture mapping, Z-buffering, anti-aliasing, alpha blending

### Memory Map

```
0x00000000 - 0x003FFFFF  RDRAM (4MB/8MB)
0x04000000 - 0x040FFFFF  RSP DMEM/IMEM
0x04400000 - 0x044FFFFF  Video Interface
0x04600000 - 0x046FFFFF  Peripheral Interface
0x10000000 - 0x1FBFFFFF  Cartridge ROM
```

### Display

| Parameter | Value |
|-----------|-------|
| Resolution | 320x240 (LO) or 640x480 (HI) |
| Color depth | 16-bit (RGBA5551) or 32-bit (RGBA8888) |
| Framebuffer | In RDRAM |
| Refresh | 60Hz (NTSC) / 50Hz (PAL) |

## libdragon Stack

### Key Subsystems

#### Display

```c
display_init(RESOLUTION_320x240, DEPTH_16_BPP, 3, GAMMA_NONE, FILTERS_RESAMPLE);
```

Manages framebuffers, V-blank synchronization, triple buffering.

#### RDPQ (RDP Queue)

```c
rdpq_init();
rdpq_attach(framebuffer, depth_buffer);
// ... draw commands ...
rdpq_detach_show();
```

High-level RDP command interface with automatic state management and command batching.

#### Joypad

Supports N64 and GameCube controllers (and the N64 mouse): buttons, sticks, triggers, accessories, rumble. libdragon reads all four ports at every vblank over the SI. The engine's input core owns the module: it calls `joypad_init()` and `joypad_poll()` itself, including from the vblank interrupt, so game code reads `input_pad(port)` and actions instead of `joypad_get_*()` ([INPUT.md](INPUT.md)).

#### ROM Filesystem (DFS)

```c
dfs_init(DFS_DEFAULT_LOCATION);
sprite_t *spr = sprite_load("rom:/texture.sprite");
```

Assets in `filesystem/` are packed into a DFS archive and appended to the ROM. Accessed at runtime via `rom:/` prefix.

### Memory Management

```c
void *ptr = malloc(size);              // Cached memory (general use)
void *ptr = malloc_uncached(size);     // Uncached (for DMA buffers)
surface_t zbuf = surface_alloc(FMT_RGBA16, 320, 240);  // Surface allocation
```

DMA buffers (used by RSP) must be uncached and 8-byte aligned.

## Engine Architecture

The tree holds the engine and the demo game together. Which directories are which, and which engine files still hold the demo's data: [INDEX.md](INDEX.md#engine-or-game-the-source-tree).

### Module Dependency Graph

```
main.c                       [the demo game: the Start menu, the scene manager, scene switches;
│                             boots into the valley; T3D=0: the Showcase]
├── engine/engine            [init, frame loop, frame queue, pacing, display options: ENGINE.md]
│   ├── engine/display_opts  [VI filter and gamma choices, the change tracker (pure): DISPLAY.md]
│   ├── input/input          [input core: joypad, fresh-read wait, vblank sampling, rumble, lag: INPUT.md]
│   │   ├── input/pad        [PadState per port (pure)]
│   │   └── input/action     [players, contexts, bindings, action state (pure)]
│   ├── ui/text              [fonts, text_draw, text_render_paragraph]
│   ├── audio/audio          [sound module snd_*: music slots, SFX voices, volumes: AUDIO.md]
│   │   ├── audio/snd_mix    [voice choice, positional gains (pure)]
│   │   └── (the game's sound bank: registered with snd_set_bank(); the demo's is scenes/game_sounds)
│   ├── render/atmosphere    [fog, sky gradient, presets: LIGHTING.md]
│   └── debug/*              [debug_menu, profiler, stats, memstats, frametime, overlay, rdp_debug,
│                             testbed, remote: DEBUGGING.md, PROFILING.md]
├── ui/menu                  [the Start menu's model (6 tabs), built by scenes/game_menu]
│   └── ui/settings          [options from the game's table (scenes/game_settings): tabs 0-4]
├── scene/scene              [scene manager, lifecycle, view copies, background, transitions: SCENE_SYSTEM.md]
│   ├── scene/scene_objects  [objects that own a collider and a physics body]
│   ├── render/atmosphere    [sky_draw() as the frame's background]
│   │   └── render/skybox    [the panorama band: SKY.md] ── render/sky_band (pure)
│   ├── render/postfx        [the grade and the fade rectangle] ── render/postfx_grade (pure)
│   ├── render/texture       [declared textures] ── render/tmem (the TMEM owner, pure: TEXTURES.md)
│   ├── render/lighting      [lighting_init() per scene: LIGHTING.md]
│   └── collision/collision, physics/physics
├── scenes/game_menu         [the demo's Start menu: builds it, its sounds, its system options (engine/engine_options)]
│   └── ui/menu_driver       [the Start menu in a scene: ui/menu_view, ui/ui_style, ui/ui_layer]
├── scenes/valley_scene      [the shrine valley, the boot scene in a build with Tiny3D: SHOWCASE2.md, LARGE_SCENES.md]
│   ├── model/model, model/model_scenery   [one Tiny3D pass, the scenery culled and drawn by part: MODELS.md]
│   ├── scenes/valley_fx     [its CPU-path effects: panorama, flames, fireflies, shadows]
│   │                         ── scenes/valley_calc, scenes/valley_rows (pure)
│   ├── collision/heightfield, collision/walker   [the ground it walks on: TERRAIN.md]
│   └── render/mesh_load, render/shadow_ground, render/billboard, render/particle, render/skybox
├── scenes/showcase_scene    [the Showcase, the boot scene of a T3D=0 build: SHOWCASE.md]
│   ├── scenes/showcase_view [its layout, times of day, views, tour, rows (pure)]
│   ├── render/mesh_load, render/mesh_lod, render/light_anim, render/floor, render/shadow,
│   │   render/particle, render/skybox, ui/ui_hud, render/instance
│   └── render/mesh_textures [the engine's texture resolver for runtime meshes: MESH_SYSTEM.md]
├── scenes/demo_scene        [the Legacy scene, the original demo]
│   ├── scenes/demo_controls, demo_lod, demo_light_anim, demo_sky, demo_water, demo_tour (make TOUR=1)
│   ├── render/cube, render/mesh_defs, render/billboard, render/floor, render/shadow, render/particle
│   ├── ui/ui_hud, ui/textbox ── dialog/dialog (pure: DIALOG.md)
│   └── physics/physics, audio/audio
├── scenes/viewer_scene      [the mesh viewer: VIEWER.md] ── scenes/asset_view (pure), render/mesh_load
└── scenes/benchmark_scene   [the benchmark: BENCHMARKS.md] ── scenes/bench_kind.h ── bench_mesh, bench_assets,
                              bench_sky, bench_lod, bench_shade, bench_display, bench_anim, bench_tmem, bench_alpha,
                              bench_material; in their own boot ROMs only bench_formats, bench_terrain, bench_t3d

Under every scene's drawing:
render/mesh       [mesh_draw(): culling, lighting, the vertex cache, submission: RENDERING.md]
  ├── render/camera, render/lighting, render/atmosphere (fog), render/texture ── render/tmem
render/mesh_build [the builder and mesh_finalize(): MESH_SYSTEM.md]; render/mesh_load builds through it
render/anim_sprite [sprite sheets and the player (no RDP use, host-tested): SPRITE_ANIM.md]
  └── render/anim_texture [a sheet with its image in a texture slot; drawn by render/billboard
                           and render/particle (Phase 3 S7b)]
render/texture_palette ── render/palette (pure)   [palette operations on CI textures: TEXTURES.md]
render/shadow_ground [shadows on ground other than the floor: LIGHTING.md]; render/light_probe [light
                  probes, pure: LIGHTING.md]
collision/heightfield, collision/walker   [terrain: queries, a collider kind, walking (pure): TERRAIN.md]
model/*           [builds with Tiny3D only: the pass, per-frame matrices, models, scenery, instance
                   tables, a light per object, shadows and colliders of models: RENDER_PATHS.md, MODELS.md]
  └── Tiny3D (external/tiny3d, linked last: src/engine/tail.ld)
engine/hot.h, hot_text.ld, hot_data.ld   [I-cache placement of the render hot path, D-cache
                                          placement of its static data (HARDWARE.md)]
```

### Boot

`main()` in `src/main.c` (the demo game), with `engine_init()` in `src/engine/engine.c`. `engine_init()` is `engine_init_ex()` with the default `EngineConfig`; a game's config can leave out audio or fonts and set the display state and the frame-rate cap at boot ([ENGINE.md](ENGINE.md#configuration-engineconfig)):

```
main() starts (the game)
  snd_set_bank(game_sounds, ...)    the demo's sound bank, registered before the engine opens it

engine_init() = engine_init_ex(&ENGINE_CONFIG_DEFAULT)
  engine_config_check()             the config into range (corrections logged)
  malloc(HEAP_PAD)                  make HEAP_PAD=N only: moves every later heap block
  debug output                      ISViewer (emulators), USB (SummerCart64)
  remote_init()                     debug ROMs on an SC64: restart into an uploaded ROM on request
  display_init(...)                 320x240, 16-bit, 3 framebuffers, the config's display options
                                    (default Bilinear, gamma off: DISPLAY.md); its frame-rate cap
  memstats_init()                   RDRAM size, stack painting
  rdpq_init()                       the RDP command queue (validator off; Debug tab)
  dfs_init()                        the ROM filesystem
  vi_install_vblank_handler()       before joypad_init: runs before libdragon's joypad handler
  input_init()                      joypad, SI hook, players, the engine's contexts
  text_init(fonts)                  the config's fonts (default: all four)
  snd_init()                        mixer, every sound effect of the bank opened (unless audio is off)
  atmosphere_init()                 fog off, sky off
  display_get_zbuf()                the Z-buffer shared by every scene

main() continues (the game)
  action_set_names(...)             the Legacy scene's action names (Input overlay page)
  game_menu_init(&start_menu)       menu_init(), settings_init(menu, &game_settings_table): tabs 0-4;
                                    debug_menu_init() on tab 5, the demo's scenes and Debug items;
                                    menu_driver_setup(menu, the demo's sounds)
  scene_manager_init(), testbed_init()                        Reset Soak, Menu Sweep
  scene_manager_switch(home)        the home scene: the shrine valley in a build with Tiny3D (the
                                    default), the Showcase in a T3D=0 build; the benchmark in a BENCH=1
                                    build, the Legacy scene in a TOUR=1 build, the valley's measured
                                    tour in a VALLEY=1 build
  engine_run(&app)                  profiler_init(), then the frame loop (never returns)

scene_manager: the old scene's scene_cleanup() (its on_cleanup, its declared textures freed), then
  scene_release_engine_state()      its panorama unloaded unless the next scene inherits it (F23);
                                    on a switch to another scene engine_frame_queue_release(), whose
                                    wait runs the deferred frees

scene_init(scene), on every switch and soft reset
  scene_reset_engine_state()        fog, sky, haze range, grade, shading override, action names, floor
                                    colours back to the game's defaults (recorded at the first
                                    scene_init), rumble stopped; Scene.inherit keeps parts (F23,
                                    SCENE_SYSTEM.md)
  scene_objects_init()              no objects; empty collision and physics worlds
  mesh_placement_reset()            the scene's meshes take their D-cache colours from the start (D26)
  instance_clear(), instance_matrix_clear()   the engine's instance tables empty
  lighting_init(&scene->lighting)   default light, no point lights, shadows off
  camera_init(&scene->camera, &CAMERA_DEFAULT)   the default camera (F24)
  texture_load_slot()               each declared texture
  scene->on_init()                  the scene's own setup: camera_init(), meshes, objects, colliders,
                                    bodies, controls (action contexts), the Start menu's scope
  mesh_placement_trim()             the last geometry page gives back what the scene's meshes left
```

### Frame Loop (Variable Timestep)

Game logic runs once per rendered frame (`engine_run()` in `src/engine/engine.c`; the game passes it an `EngineApp` with the scene manager, the Start menu and its `on_frame` callback). `dt` is the display's filtered time between presented frames (`display_get_delta_time()`, capped at `ENGINE_MAX_DT`, 0.1 s). The frame rate is the display's (60 FPS on NTSC) or a cap that divides it (30, 20 ...: `engine_set_fps_limit()`, libdragon's `display_set_fps_limit()`), so the loop waits in `display_get()` instead of spinning. Simplified, without the profiler, stats, memory and CSV-dump calls ([ENGINE.md](ENGINE.md#the-frame) has the full sequence):

```
engine_run(app), every frame:
  dt = display_get_delta_time()                time between presented frames
  pace_wait()                                  Latency = Lowest only: the last frame is on screen
  a display option change goes to libdragon    (display_change(), at this frame boundary)
  fb = display_get()                           waits for a free framebuffer
  audio: snd_update()                          queues the mix on the RSP without waiting (default poll point)
  input_poll()                                 this vblank's controller read -> pads -> actions
  scene_manager_update(dt)
    scene_update(current, dt)
      per-object on_update(dt)
      scene->on_update(dt)                     game logic on this frame's actions; the Start menu
                                               (menu_driver_update() in the scenes that offer it)
      physics_world_update(), objects follow their bodies
      camera_update(), colliders follow their objects, collision_test_all()
  debug_menu_update(), testbed_update()        Debug tab, D-Up/D-Down shortcuts, Reset Soak, Menu Sweep
  app->on_frame(dt)                            the game's logic: scene switches from the Debug tab,
                                               back to the home scene when a benchmark ends
  input_end_frame()                            rumble out to the pads
  rdpq_attach(fb, engine_zbuf())
  frame_record_begin()                         record into a queue from the pool
  scene_manager_draw()
    scene_draw(current)
      view copies of the camera and lighting
      sky_draw() or rdpq_clear(bg_color); rdpq_clear_z()
      scene->on_draw()                         a Tiny3D pass first (model_pass_begin() ... model_pass_end(),
                                               builds with Tiny3D), then floor, shadows, instance tables,
                                               the scene's own 3D
      the scene's objects                      each mesh drawn by the engine, or the object's on_draw (billboards)
      postfx_scene_grade()                     the colour grade, unless the scene defers it
      scene->on_post_draw()                    particles, (the grade), HUD, dialog box, Start menu
    transition fade                            if transitioning
  overlay_draw()                               debug overlay page (not while the menu is open)
  frame_record_end()                           hand the queue to the RSP, then a syncpoint
  rdpq_detach_show()
```

- **Input first.** The update runs after `display_get()`, so the frame acts on the controller read that started at the vblank `display_get()` woke on: one vblank less input lag than updating before the wait ([ENGINE.md](ENGINE.md#input-and-latency-s9)).
- **Frame queue.** The frame's drawing is recorded into an rspq queue (a pool of four, usually two in flight) and handed to the RSP at `frame_record_end()`, so the CPU records the next frame while the RSP and RDP finish this one instead of stalling behind libdragon's per-frame `SYNC_FULL` hold (D38: 48 pillars went from 40.6 to 60 FPS). While a frame records, drawing code must not call `rspq_wait()` or libdragon's deferred calls (they assert inside a queue); a surface the RDP may still use is freed with `engine_call_after_rdp()`. Where the CPU keeps up with 60 FPS, frames queue ahead in the triple buffer and add about a vblank of input lag, which Latency = Lowest avoids ([ENGINE.md](ENGINE.md#frame-queue-phase-3-s2-d38)).
- **The Start menu** is one menu for the whole game (a static `Menu` in `main.c`, built by `game_menu_init()` in `src/scenes/game_menu.c`). The scenes that offer it (the Showcase, the Legacy scene and, since Phase 3 S12c, the mesh viewer) drive it through the engine's menu driver (`src/ui/menu_driver.c`): `menu_driver_begin()` in `on_init` with the list of options the scene applies (the others are greyed out), `menu_driver_update()` and the demo's `game_menu_apply_system()` in `on_update`, `menu_driver_draw()` last in `on_post_draw`, `menu_driver_end()` in `on_cleanup`; elsewhere a scene asks `menu_driver_is_open()`. The benchmark has none; a scene with the menu is left through its Debug → Scene item ([MENU_SYSTEM.md](MENU_SYSTEM.md#integration-in-this-engine)).
- **Audio.** `snd_update()` queues the mix as high-priority RSP work and returns without waiting for it (see [Audio](#audio)).
- **Timing.** With triple buffering, `display_get()` waits for a free framebuffer rather than for vsync, so loop times alternate short and long (about 12.5 / 21 ms) at a steady 60 FPS. `dt` therefore comes from the display, not from the loop's own time, which carried that jitter into every animation until S6.2 (D19); a vblank handler measures how long each frame actually stays on screen ([ENGINE.md](ENGINE.md#pacing-and-time-s62)).

The profiler, stats and memory hooks around this loop are described in [PROFILING.md](PROFILING.md).

**Why variable timestep:** A previous fixed-timestep accumulator (30Hz logic) caused every other frame at 60 FPS to be an identical duplicate — the accumulator hadn't reached the 33ms threshold, so no logic update ran. Motion was effectively 30Hz regardless of display rate, making 30 and 60 FPS feel identical. Variable timestep ensures every rendered frame has a unique logic update.

## Rendering Pipeline

See [RENDERING.md](RENDERING.md) for the full pipeline documentation.

### Summary

```
CPU (mesh_draw, per object): Model Matrix -> frustum cull (bounding sphere) -> MVP = VP * Model
     -> per face group: planar groups culled once; flat ones lit once (curved groups per triangle, below)
     -> vertex cache: each vertex of a visible group transformed once
        (MVP, near-plane / guard-band flags, viewport map, depth, fog factor, UVs)
     -> smooth groups: each vertex lit once, into its record's shade colour
     -> per triangle: dropped if a corner is flagged; curved groups: winding cull (+ light when flat);
        rdpq_triangle() straight from the corners' records
     -> recorded into the frame's rspq queue
RSP: runs the queue at the end of the frame, feeds the RDP
RDP: Rasterize -> Texture Sample -> Z-Test -> (fog blend) -> Framebuffer
```

- Software transforms on CPU, hardware rasterization on RDP
- Hardware 16-bit Z-buffer (replaced painter's algorithm)
- Triangle format chosen per material, its shading and the fog state: `TRIFMT_ZBUF` `{X, Y, Z}` for flat colour, `TRIFMT_ZBUF_TEX` `{X, Y, Z, S, T, INV_W}` for textured, `TRIFMT_ZBUF_SHADE(_TEX)` (+ `R, G, B, A`) with fog or for smooth materials ([RENDERING.md](RENDERING.md#triangle-formats))
- Textures bind through the TMEM owner: a texture still in TMEM is not loaded again, within a draw, across draws and across frames ([TEXTURES.md](TEXTURES.md#tmem-residency))
- Mesh draws read only the mesh's draw header, at a fixed D-cache colour ([MESH_SYSTEM.md](MESH_SYSTEM.md)); the per-triangle code and data are pinned in the caches ([HARDWARE.md](HARDWARE.md))

**The second, optional path: Tiny3D** (Phase 4, in builds that switch it on; the demo's default). In one pass at the start of `on_draw` the CPU writes a matrix and replays a model's recorded blocks per object; the RSP runs Tiny3D's microcode, which transforms, lights and clips each vertex and sets up each triangle; the RDP draws into the same Z-buffer. The pass sets the whole RDP mode, bridges the scene's camera, sun, point lights and fog, and ends with `tmem_invalidate()`; the CPU path draws after it. 64 pillars cost the CPU 1.98 ms on Tiny3D against 14.73 ms on the CPU path, and the RDP becomes the limit: [RENDER_PATHS.md](RENDER_PATHS.md) (which path for which object, the three clocks, mixing the paths), [MODELS.md](MODELS.md).

## Lighting, Shadows and the Floor

Full reference (every type and function, the call order, a minimal scene, limits and cost): [LIGHTING.md](LIGHTING.md).

- **Lighting** is Blinn-Phong on the CPU with one directional sun, an ambient colour and up to 4 point lights (`MAX_POINT_LIGHTS`, diffuse only, smooth quadratic falloff to zero at their radius), configured per scene in `Scene.lighting` (`LightConfig`, reset by `lighting_init()` at every scene init). Each material is lit **flat** (once per planar face group; once per triangle on curved groups) or **smooth** (Gouraud since Phase 3 S5: once per vertex, interpolated by the RDP; `Material.shading`, [RENDERING.md](RENDERING.md#smooth-shading-gouraud)). The lit colour multiplies the material's base colour and texture. Point lights can be animated in the update ([LIGHT_ANIM.md](LIGHT_ANIM.md)).
- **Shadows** lie on one plane (`ShadowConfig.floor_y`): blob shadows (a dark square under the caster) or projected silhouettes (the caster's light-facing faces flattened along the sun's direction, each vertex projected once). They are drawn after the floor and before the objects, between `shadow_begin()` and `shadow_end()`, in an opaque grey with Z read and no Z write (since Phase 4 SH1 a pass may switch to blending instead, which darkens the ground under it and, with `ShadowBlend.once`, writes Z: [LIGHTING.md](LIGHTING.md#blended-shadows)): the engine's passes draw the casters, `scene_draw_shadows()` for the scene objects that carry `SCENE_OBJ_CASTS_SHADOW` and `instance_draw_shadows()` for an instance table, and a scene may draw shadows of its own between the two calls. Since Phase 4 a shadow can also lie on the ground under its caster (`render/shadow_ground.h`: a blob in a height field's slope, round or square; a projection on the level of the ground under it), and a Tiny3D model casts one from its box or a proxy mesh ([LIGHTING.md](LIGHTING.md#shadows-on-other-ground), [MODELS.md](MODELS.md#15-shadows-of-models)).
- **Baked light and light probes** (Phase 4): scenery drawn by Tiny3D carries light baked in Blender in its vertex colours (`tools/blender_bake_light.py`) and is drawn unlit; light probes baked with it light what moves, per object on Tiny3D and with one sample for the frame on the CPU path ([LIGHTING.md](LIGHTING.md#baking-light)).
- **The floor** is a checkered grid, by default 10 × 10 tiles at `FLOOR_Y` (−100), ±500 units: lit by the sun once per frame and by point lights per tile, fogged per tile on the CPU, 200 triangles. Its height, size and tile count are compile-time defines a game sets in its `game.mk`; its two colours are set at run time (`floor_set_colors()`).

Draw order: background → (a Tiny3D pass, in builds with it) → floor → shadows → objects → particles → (grade) → HUD → menu

## Particle System

Emitter-based particles with a fixed pool and a direct RDP batch renderer that bypasses `mesh_draw()`. Full documentation (definitions, API, renderer): [PARTICLES.md](PARTICLES.md).

```
ParticleEmitterDef (static const, data-driven; the emitter keeps the pointer)
    ↓ particle_emitter_create()
ParticleEmitter (runtime: position, pool slice, spawn state)
    ↓ particle_emitter_burst() or continuous spawn
Particle pool[128] (global, one contiguous slice per emitter)
    ↓ particle_update(dt)            particle.c: simulation (host-tested)
Gravity, drag, integration, colour/scale interpolation
    ↓ particle_draw(cam)             particle_draw.c: renderer (ENGINE_HOT)
Screen-aligned squares, one RDP mode set for all flat particles (a textured emitter: its own, once per slice)
```

- **Files:** `particle.c` (pool, emitters, `particle_update()`; no rendering, so `tests/host/test_particle.c` covers it), `particle_draw.c` (the renderer, in the hot-text block), `particle_sheet.c` (a textured emitter's mode and bind, cold, once per slice; Phase 3 S7b), `particle_internal.h` (the shared `Particle` / `ParticleEmitter` state; not a public API).
- **Update:** walks each emitter's own slice of the pool with that emitter's definition, so per-emitter constants are computed once and no particle searches for its owner.
- **Renderer:** sets the RDP mode once (standard mode, flat combiner, Z-read without Z-write), then draws the alpha-blended emitters' slices and the additive ones, changing only the blender (`particle_batches()` groups them once per frame). A camera-facing quad is parallel to the image plane, so each particle's centre is transformed once and drawn as a screen-aligned square (two `TRIFMT_ZBUF` triangles); particles behind the near plane, beyond the far plane, off screen or past the guard band are skipped, and the prim colour is only set when it changes. A textured emitter's particles (Phase 3 S7b) are each a frame of its sheet: two `TRIFMT_ZBUF_TEX` triangles with the frame's texture coordinates, after a cold call per slice that sets the textured mode and binds the sheet through the TMEM owner ([PARTICLES.md](PARTICLES.md#textured-particles)).
- **Limits:** 128 particles, 8 emitters, no heap allocation; destroying emitters returns the unused tail of the pool.
- **Blending:** per emitter definition, additive (fire, magic) or alpha (smoke); the alpha batch first, unsorted (S10, D13). Fog is applied on the CPU, since the RDP's fog would need the blender's second pass: an additive particle's RGBA is dimmed (`1 - fog_factor`), an alpha particle's alpha only.

## Billboards

Camera-facing textured quads (`src/render/billboard.c`), used by the demo's marker and trees. Full documentation: [BILLBOARDS.md](BILLBOARDS.md).

- A scene object with `on_draw = billboard_draw` and a `BillboardData` (texture slot, spherical or cylindrical mode, width/height, tint) in `data`.
- One shared unit-quad mesh (`billboard_init()` / `billboard_cleanup()`): textured, alpha cutout, no back-face culling. Each draw builds a model matrix that faces the camera (cylindrical mode rotates around Y only), sets the shared material's texture slot and tint with `mesh_set_material()` (drawing reads the material from the mesh's draw header), and calls `mesh_draw()`, so frustum culling, lighting, fog and stats apply as for any mesh.

## Fog, Sky and Post-Effects

Fog, the sky gradient, the presets and the grade's API: [LIGHTING.md](LIGHTING.md#atmosphere-fog-and-the-sky). The panorama band and the grade's cost: [SKY.md](SKY.md).

- **Fog** is engine-wide state (`FogConfig` in `atmosphere.c`): linear between a near and a far camera-space depth. Meshes use the RDP's fog blender through shade alpha (each vertex's `1 − fog factor`), which switches their materials to the shaded triangle formats; the floor (per tile) and particles (per particle) apply it on the CPU, because the floor's tiles share vertices and the particles' additive blend cannot take the RDP's fog pass. Shadows are not fogged.
- **The sky** is the frame's background: `scene_draw()` draws it instead of the colour clear while it is on. A gradient of 4-pixel strips between up to 5 colour stops, merged where neighbouring strips come out the same 16-bit colour (28 fill rectangles for Clear Day), and over it, when a scene loads one, a 1280 × 64 CI4 panorama band that turns with the camera and fades into the fog through its palette (Phase 3 S9).
- **Presets.** Seven built in (Clear Day, Overcast, Foggy, Dense Fog, Sunset, Dusk, Night), and any a game defines as an `AtmospherePreset`, set fog and sky together; each also carries a background colour, a light (`LightingHint`) and a colour grade, which `scene_apply_atmosphere()` applies in one call. In every preset the bottom sky band, the fog colour and the background colour are one colour, so distant geometry fades into the horizon without a seam.
- **Colour grade and fade.** One blended full-screen rectangle pulls the picture towards a colour (Warm, Cool, Dusk, Night); the scene manager's transition fade is the same rectangle in black or white. About 1.6 ms of RDP time per pass on the Analogue 3D, so the grade is off unless a scene sets one ([SKY.md](SKY.md#colour-grade)).
- **Cost** of fog, sky and grade: [LIGHTING.md](LIGHTING.md#cost).

## Input and Actions

Full documentation: [INPUT.md](INPUT.md). Since S9 (D12) every piece of input goes through one path: menus, dialogs, the Debug shortcuts and the benchmark's abort as well as the game.

```
vblank: libdragon reads 4 ports ─► input_poll() (engine loop, after display_get)
                                     PadState[4] ─► action_update(): per player, contexts top-down
                                                     ├─► action_pressed/held/released/repeat/value(p, id)
                                                     └─► action_ui(p) ─► UiInput ─► menu, text box
```

- **Input core** (`src/input/input.c`): owns the joypad module; one `PadState` per port per frame (buttons and edges, sticks, triggers, controller type, accessory, rumble); waits for the vblank's read while the frame has room (`INPUT_SYNC_AUTO`); samples skipped reads from the vblank handler (taps below 60 FPS); rumble; read timing and input lag.
- **Action layer** (`src/input/action.c`, pure, host-tested): 4 players, each on a port, each with a stack of `ActionContext`s ordered by priority. A context binds buttons, chords, stick directions and analog axes to action ids; `CTX_CONSUME` hides the inputs its active bindings use from the contexts below, `CTX_MODAL` hides everything. Actions carry pressed / held / released / repeat, a -1..1 value and the held time.
- **Engine contexts**: `action_ctx_ui` (priority 100, modal: menus and dialogs), `action_ctx_debug` (priority -100: D-Up / D-Down, so any game binding on those buttons wins).
- **The game's controls** are data: the demo's action ids, default table and names are in `src/scenes/demo_controls.c`; the Controls tab remaps player 1's context (`action_context_set_button`).
- **Cost**: state is bit masks per player, and only held or pressed actions touch per-action data; a player whose pad shows no activity skips its contexts.

## Collision Detection

See [COLLISION.md](COLLISION.md) for full documentation.

### Summary

- Layer-based collision with bitmask filtering
- Sphere and AABB collider types, and height fields (Phase 4 H1: ground from Blender as a collider kind, with posts and boxes standing on it, and the walker that moves on it: [TERRAIN.md](TERRAIN.md)); boxes and spheres from a Tiny3D model's parts ([MODELS.md](MODELS.md#16-colliders-from-a-models-parts))
- Broadphase AABB culling + narrowphase shape tests
- Raycasting (sphere, AABB, triangle)
- Overlap queries
- Up to 64 colliders, 32 results per frame; every scan stops at the highest active slot (`CollisionWorld.high`)

## Physics System

See [PHYSICS.md](PHYSICS.md) for full documentation.

### Summary

- Semi-fixed timestep (1/60s) with accumulator pattern — deterministic simulation independent of display frame rate
- Euler integration: gravity → external forces → damping → position
- Ground detection via downward raycasts through the collision system
- Bounce response: velocity decomposition into normal (reflected with restitution) and tangent (damped with friction) components
- Rest detection: bodies stop micro-bouncing when velocity falls below threshold
- Data-driven `PhysicsBodyDef` for material presets (mass, restitution, friction, damping, gravity scale, radius)
- 3 built-in presets: Ball (bouncy), Heavy (low bounce), Floaty (low gravity)
- Each `Scene` owns a `PhysicsWorld` (`Scene.physics`), stepped by `scene_update()` when it holds bodies; objects follow their bodies
- Up to 32 bodies, max 4 steps per frame (spiral-of-death protection)
- Impulse and force application APIs for knockback, jumping, and projectile launch

## Scene System

See [SCENE_SYSTEM.md](SCENE_SYSTEM.md) for full documentation.

### Summary

- Code-defined scenes with callback lifecycle (init/update/draw/post_draw/cleanup)
- Each scene owns Camera, LightConfig, CollisionWorld, PhysicsWorld
- Objects can own a collider and a physics body; the scene moves the object with its body and the collider with the object, and removes both with the object
- Object flags (`SCENE_OBJ_CASTS_SHADOW`, `SCENE_OBJ_SELECTABLE`, `SCENE_OBJ_TRANSLUCENT`) drive the shadow pass, selection and the translucent pass; an object with a mesh and no `on_draw` is drawn by the engine
- Scene manager with transitions (cut, fade-black, fade-white)
- **Soft reset**: set `scene->reset_requested = true` to trigger cleanup + reinit next frame (reusable for game logic: level restarts, death screens, debug reset)
- Up to 32 objects and 16 declared textures per scene; declared textures load before `on_init` and are released after `on_cleanup` (each sprite is freed once the RDP is past the frames that use it)
- Per-object update/draw callbacks via SceneObject
- Draw order: background (sky or colour clear, by `scene_draw`) → on_draw (a Tiny3D pass first in a scene that draws with it, then floor, shadows, instance tables) → the scene's objects (each mesh drawn by the engine, or the object's on_draw) → the colour grade (unless the scene defers it) → on_post_draw (particles → HUD → dialog box → menu)
- `scene_init()` restarts the mesh geometry placement, so a scene's meshes take the same D-cache colours after every boot and reset
- The engine polls input once per frame before the scene update; each scene reads actions from the contexts it pushed. The scenes that offer the Start menu (the shrine valley, the Showcase, the Legacy scene and the mesh viewer) drive it through the menu driver (`ui/menu_driver.c`)
- Engine-wide state a scene changes (fog, sky, grade, panorama, the shading override, the action names, rumble, the floor's colours) is put back to the game's defaults by the scene manager before the next scene's `on_init`, unless that scene inherits it (`Scene.inherit`, Wave 5 F23; [SCENE_SYSTEM.md](SCENE_SYSTEM.md#what-a-scene-starts-from))
- Support for both independent and shared-coordinate scenes
- The ROM's scenes: the shrine valley (builds with Tiny3D only, where it boots first), the Showcase (boots first in a `T3D=0` build), the Legacy scene, the benchmark and the mesh viewer, switched from Start → Debug → Scene

## Camera System

See [CAMERA.md](CAMERA.md) for full documentation.

### Summary

- Three modes: orbital, fixed, follow
- Camera collision via raycasting against environment layer
- Perspective projection with frustum culling
- Matrices rebuilt only when the camera is dirty (its API setters mark it) or in follow mode

## Text Rendering

Built on libdragon's `rdpq_text` system:

```c
typedef struct {
    float x, y;
    int16_t width, height;
    uint8_t font_id;
    color_t color;
    rdpq_align_t align;
    rdpq_valign_t valign;
    rdpq_textwrap_t wrap;
} TextBoxConfig;
```

### Available Fonts

| ID | Constant | Type |
|----|----------|------|
| 1 | `FONT_DEBUG_MONO` | libdragon builtin, outlined, monospace (debug text) |
| 2 | `FONT_DEBUG_VAR` | libdragon builtin, outlined, variable-width |
| 3 | `FONT_UI_MONO` | `assets/fonts/monogram.ttf`, plain, monospace: cached UI text (overlay, HUD readouts, menu body) |
| 4 | `FONT_UI_VAR` | `assets/fonts/at01.ttf`, plain, variable-width: cached UI text (titles, dialog box) |

Text cached in a `UiLayer` needs one of the plain `FONT_UI_*` fonts: the outlined builtins leave the alpha bit clear offscreen ([UI.md](UI.md)).

### API

```c
text_draw(&config, "static string");
text_draw_fmt(&config, "formatted %d", value);
text_set_style(font_id, style_id, color);   // colour for inline "^xx" style switches
text_render_paragraph(paragraph, x, y);     // a paragraph from rdpq_paragraph_build()
```

Render a laid-out paragraph with `text_render_paragraph()`, never `rdpq_paragraph_render()` directly: it sets the render mode first, which rdpq's CPU-side tracking would otherwise miss after a fill-mode clear (later text then comes out invisible).

Text is expensive on the CPU (about 15–20 µs per glyph on the Analogue 3D with the built-in debug font), so text that does not change every frame is cached: the debug overlay, the HUD panels and the Start menu render their lines into `UiLayer` slots only when they change and blit them every frame ([UI.md](UI.md), [BENCHMARKS.md](BENCHMARKS.md)).

## Audio

The `snd_*` sound module over libdragon's audio, mixer and wav64 (`src/audio/`, stable libdragon API only). Full documentation: [AUDIO.md](AUDIO.md).

- 22,050 Hz output into 7 buffers of 512 samples (about 160 ms: `audio_init()` with latency 4 sizes the pool, and `mixer_init()` cuts it into 512-sample buffers), 12 mixer channels: two music slots (a channel pair each, for crossfades) and eight sound-effect voices chosen by priority (`snd_mix.c`, pure and host-tested).
- The sounds are the game's: a table of `SoundDef` rows (path, music or SFX bus, volume 0–1, priority, optional positional range) registered with `snd_set_bank()` before `engine_init()` (or in `EngineConfig`); a sound's id is its row, so game code never uses paths. The demo's bank is `src/scenes/game_sounds.c/h`. Every effect of the bank is opened when it loads; a missing file is silence and a log line.
- Master, music and SFX volumes ramp; muted music stops decoding. `snd_play_at()` pans and attenuates an effect from the listener (the demo's camera).
- `snd_update(dt)` runs once per frame, by default right after `display_get()` (`audio_poll()` in `engine.c`, `audio` profiler slot; the poll point is selectable for Bench = Audio). It queues the mix as high-priority RSP work with `mixer_try_play()` and returns without waiting for it (`SND_MIX_ASYNC`, the default): near the frame budget the RSP takes that job only after a long wait on the RDP, and waiting for it cost 6–9.5 ms per frame at 48–64 pillars (D38). The queued buffers (~140 ms) cover the delay; `snd_starved` counts polls that found the output queue empty, i.e. audible gaps.
- The demo's Sound tab sets the three volumes; Master defaults to Off.

## Memory Budget (4MB)

Measured on the Analogue 3D and in ares, debug build ([BENCHMARKS.md](BENCHMARKS.md), [SHOWCASE.md](SHOWCASE.md#memory); the Memory overlay page shows the live values):

| Resource | Size | Notes |
|----------|------|-------|
| Framebuffer x3 | 460,800 B | 320x240 x 2 bytes x 3, heap-allocated by `display_init()` |
| Z-buffer | 153,600 B | 320x240 x 2 bytes, `display_get_zbuf()` (called by `engine_init()`) takes it from the top of the heap |
| Heap in use | 1,066 KB in the Showcase (console, `SHOW` rows' `heap_kb`); 915,984–948,584 B in the Legacy scene (ares); 1,251,296 B in the shrine valley, and the tour's peak (the heap budget's figure, of 1,572,864 bytes, 1,536 KB) 1,264,024 bytes at the valley's stop (console, [BENCHMARKS.md](BENCHMARKS.md) "Phase 4 · E2") | Includes the framebuffers and Z-buffer, the frame queues, meshes, sprites, the panorama, cached HUD text, audio |
| A scene that draws with Tiny3D | 26,112 B: its matrix ring and camera matrices (`MODEL_RING_DEPTH` × (`MODEL_FRAME_MATRICES` + 2 × `MODEL_PASSES_PER_FRAME`) × 64 B), freed with the scene; then each model's file, blocks and textures | the valley's model file 203,937 B ([SHOWCASE2.md](SHOWCASE2.md#the-re-bake)); [MODELS.md](MODELS.md#3-loading-and-freeing) |
| A height field | 2 B per height, 20 per post, 24 per box: the valley's 22,128 B | [TERRAIN.md](TERRAIN.md) |
| Frame queues | ~160 KB in the Showcase; ~61 KB in the demo when measured in Phase 3 S2b | Each keeps its largest recorded frame (~100 B per triangle); released on scene switches ([ENGINE.md](ENGINE.md#frame-queue-phase-3-s2-d38)) |
| Textures (sprites) | 32x32: 2,048 B of pixels as RGBA16, 512 B + a 16-colour palette as CI4 | The cube faces, marker and tree ship as CI4 since Phase 3 S6 ([TEXTURES.md](TEXTURES.md#formats)) |
| Sky panorama | ~41 KB while a scene shows it | 40,960 B of CI4 pixels, the sprite header and a palette ring ([SKY.md](SKY.md#memory-and-the-tmem)) |
| Start menu text cache | ~98 KB while the menu is open | freed when it closes ([MENU_SYSTEM.md](MENU_SYSTEM.md)) |
| TMEM | 4KB | RDP on-chip texture memory, planned by the TMEM owner |
| Stack | 64 KB reserved | Peak use ~3 KB (~4.5 KB with the RDP validator) |

Static code and data come on top (`tools/rom_budget.py` reports text + data + bss; CI fails above 1 MB): the demo's release build 988 KB with Tiny3D and the valley, 868 KB without (`T3D=0`) ([BENCHMARKS.md](BENCHMARKS.md) "Phase 4 · E2", "Phase 4 · V1"). The Analogue 3D reports an Expansion Pak (8 MB), but design for 4 MB. Shared resources (framebuffers, Z-buffer) persist across scene transitions. Per-scene textures load/unload with the scene.

## Optimization Notes

### CPU
- Camera matrices rebuilt only when the camera is dirty or following a target
- Frustum culling rejects entire objects before per-face work
- Backface culling skips ~50% of faces on convex objects: once per planar group, per triangle on curved groups
- Vertex cache: each vertex of a visible face group is transformed once, not once per triangle corner
- Smooth materials are lit per vertex in object space when the model's scale is uniform: a few dot products per vertex, no transform of the normal
- Frame queue: the CPU records the next frame while the RSP and RDP finish the last one; the audio mix is queued, not waited for
- Static-static collision pairs skipped; collision scans stop at the highest active slot
- Broadphase AABB culling before narrowphase shape tests
- Projected shadows: one composed matrix per caster, each vertex projected at most once, faces turned away from the light skipped
- Particles: one transform per particle, per-emitter constants hoisted out of the update loop
- Levels of detail chosen in the update, so distant objects cost fewer triangles without any change to the draw loops ([LOD.md](LOD.md))
- Render hot path linked contiguously so it does not thrash the direct-mapped I-cache, and its static data and mesh geometry placed at fixed D-cache colours away from the render stack ([HARDWARE.md](HARDWARE.md))

### RDP
- Batch triangles by render state to minimize mode changes
- Textures bind through the TMEM owner: a texture already in TMEM is not loaded again, within a draw and across draws; a table-driven scene groups its draws by texture (`texture_order_table()`) for one load per distinct texture per frame ([TEXTURES.md](TEXTURES.md#tmem-residency))
- Z-buffer eliminates need for CPU-side depth sorting
- The sky replaces the colour clear instead of painting over it; its gradient strips of one 16-bit colour are merged
- The colour grade and the transition fade are one rectangle each, not triangles

### Memory
- The Z-buffer comes from `display_get_zbuf()` (allocated once at the top of RDRAM, reused every frame)
- Sprite slots are loaded once at scene init and loaded into TMEM only when not resident
- Per-scene texture load/free prevents accumulation
- The Start menu's text cache exists only while the menu is open; the frame queues are released on scene switches
- Menu/text configs are stack-allocated or static

## Source Files

"Host-tested": compiled into the unit tests in `tests/host/` ([DEBUGGING.md](DEBUGGING.md#unit-tests)). Which files are the engine and which the demo game: [INDEX.md](INDEX.md#engine-or-game-the-source-tree).

| File | Purpose |
|------|---------|
| `src/main.c` | The demo game: the Start menu (built by `game_menu_init()`) and the scene manager, boots into its home scene (`GAME_SCENE_HOME`: the shrine valley in a build with Tiny3D, the default; the Showcase in a `T3D=0` build), switches scenes (`app_frame`, the engine's `on_frame`) |
| **Engine core** | ([ENGINE.md](ENGINE.md)) |
| `src/engine/engine.c/h` | Hardware and subsystem init, the variable-timestep frame loop, the frame queue (`engine_call_after_rdp()`), frame-rate cap and pacing, display options (`engine_set_vi_filter()`, `engine_set_gamma()`), presented-frame and input-lag tracking, `make HEAP_PAD=N` |
| `src/engine/engine_setup.c/h` | `EngineConfig`: what `engine_init_ex()` sets up, `ENGINE_CONFIG(...)`, the range checks (pure, host-tested; [ENGINE.md](ENGINE.md#configuration-engineconfig)) |
| `src/engine/frame_rate.h` | The frame-rate caps a display rate allows, the frame budget, the vblanks a frame should stay on screen (pure, host-tested) |
| `src/engine/engine_options.c/h` | The engine's own options from a game's table in one call (`engine_options_apply()`): frame rate, latency (`LatencyChoice`), rumble, VI filter, gamma, volumes ([MENU_SYSTEM.md](MENU_SYSTEM.md#system-options)) |
| `src/engine/display_opts.c/h` | The display options' choices, libdragon presets and VI_CTRL bits, the change tracker (pure, host-tested; [DISPLAY.md](DISPLAY.md)) |
| `src/engine/engine_config.h` | Build constants: screen size, framebuffer count, max dt, guard band |
| `src/engine/frame_queue.h` | `engine_frame_queue_release()`: gives back the frame queues' memory (the scene manager calls it on scene switches) |
| `src/engine/instance_table.c/h` | The running scene's per-object draw table at a fixed D-cache colour (2 KB): the block the engine's instance tables (`src/render/instance.h`) lay their entries over |
| `src/engine/hot.h` | `ENGINE_HOT`, `ENGINE_HOT_LOOP`, `ENGINE_HOT_LOOP_ALT`, `ENGINE_HOT_HEAD`, `ENGINE_HOT_FLOOR`, `ENGINE_NOINIT`; the mesh geometry colour window (`ENGINE_GEOMETRY_COLOUR_*`) |
| `src/engine/hot_text.ld`, `hot_data.ld` | I-cache placement of the render hot path (the hot-text link order) and D-cache placement of its static data ([HARDWARE.md](HARDWARE.md)) |
| `src/engine/engine_ld.awk` | Builds `build/<variant>/engine.ld` from libdragon's `n64.ld` with both fragments |
| `src/engine/layout_pad.c` | `make LAYOUT_PAD=N`: moves every unpinned function and static variable (layout-stability test) |
| `src/engine/tail.ld` | Tiny3D, the module and the RSP span's code and data linked last in every section, so a build with Tiny3D keeps the pinned layout of its twin without it ([TINY3D_INTEGRATION.md](TINY3D_INTEGRATION.md#why-linked-last-and-why--os)) |
| `src/engine/rsp_span.c/h`, `rsp_span_track.c/h` | The RSP span: each frame timed on the RSP from a syncpoint before the frame's commands to one after them, in an SP interrupt (debug builds; the bookkeeping pure, host-tested; [PROFILING.md](PROFILING.md#the-rsp-span-the-rsps-clock)) |
| `src/engine/util.h` | `ARRAY_LEN()` |
| **Rendering** | ([RENDERING.md](RENDERING.md)) |
| `src/render/camera.c/h`, `camera_limits.c` | Multi-mode camera, 3D math, frustum culling, collision; the per-camera orbit limits in a file of their own, so their float constants stay out of `camera.o`'s pinned block (host-tested; [CAMERA.md](CAMERA.md)) |
| `src/render/mesh.h` | Mesh types (`Mesh`, the `MeshDraw` draw header, `MeshFaceGroup`, `Material`), limits and API (`mesh_finalize`, `mesh_set_material`, `mesh_draw`, `mesh_set_shading_override` ...), inline helpers (`mesh_world_sphere`, `mesh_world_bounds`, `mesh_normal_matrix`, `mesh_screen_area2`) ([MESH_SYSTEM.md](MESH_SYSTEM.md)) |
| `src/render/mesh_build.c` | Mesh builder, `mesh_finalize()` (face-group vertex ranges, the draw header and geometry block at a fixed D-cache colour), `mesh_set_material()`, bounds and face-group analysis (host-tested) |
| `src/render/mesh.c` | `mesh_draw()`, the universal draw function: culling, flat and smooth lighting, the vertex cache, submission, the shading override |
| `src/render/mesh_load.c/h` | Runtime meshes: `mesh_load()` / `mesh_parse()` read an MSH1 file and build through the builder (host-tested; [MESH_SYSTEM.md](MESH_SYSTEM.md#runtime-meshes-phase-3-s4)) |
| `src/render/mesh_textures.c/h`, `mesh_textures_load.c` | The texture resolver for runtime meshes: each sprite a mesh names loaded into a free slot of a range, one call frees them (the table host-tested; [MESH_SYSTEM.md](MESH_SYSTEM.md#the-textures-of-a-runtime-mesh)) |
| `src/render/draw_order.c/h` | Back-to-front order of translucent objects and tables (`draw_order_table()`; host-tested; [RENDERING.md](RENDERING.md#the-draw-order)) |
| `src/render/mesh_lod.c/h` | Levels of detail: `MeshLOD`, selection with hysteresis, precomputed bands, chains loaded from files (host-tested; [LOD.md](LOD.md)) |
| `src/render/mesh_defs.c/h` | Shape library: pillar, platform, pyramid, sphere factory functions (host-tested) |
| `src/render/instance.c/h` | The engine's instance tables (Wave 5 WC8): position-and-scale or matrix entries over the pinned block, their fill helpers and orders, and the pinned loops `instance_draw()`, `instance_matrix_draw()`, `instance_shadow_casters()` ([RENDERING.md](RENDERING.md#drawing-many-objects); host-tested) |
| `src/render/cube.c/h` | Cube geometry (textured, built on Mesh) |
| `src/render/lighting.c/h` | Blinn-Phong lighting: `LightConfig`, point lights, shadow settings, the flat path (`lighting_calculate()`) and the per-vertex path of smooth materials (host-tested; [LIGHTING.md](LIGHTING.md)) |
| `src/render/light_anim.c/h` | Animated point lights: flicker, pulse, orbit, path, `LightAnimTrack` (host-tested; [LIGHT_ANIM.md](LIGHT_ANIM.md)) |
| `src/render/shadow.c/h` | Blob and projected shadows on the floor plane ([LIGHTING.md](LIGHTING.md#shadows)) |
| `src/render/floor.c/h` | Checkered floor grid: Z-biased, point lights and fog per tile ([LIGHTING.md](LIGHTING.md#the-floor)) |
| `src/render/atmosphere.c/h`, `atmosphere_preset.c` | Fog, the sky gradient (`sky_draw()`), presets applied from an `AtmospherePreset` (`atmosphere_apply()`); the engine's seven built-in presets in `atmosphere_preset.c` ([LIGHTING.md](LIGHTING.md#atmosphere-fog-and-the-sky)) |
| `src/render/skybox.c/h` | The sky panorama: loading, the palette tint, the blit ([SKY.md](SKY.md)) |
| `src/render/sky_band.c/h` | The panorama's arithmetic: placement, TMEM pieces, fog and light tint, gradient runs (pure, host-tested) |
| `src/render/postfx.c/h` | The full-screen blended rectangle the colour grade and the scene fade share |
| `src/render/postfx_grade.c/h` | Colour grade presets and the frame's grade (pure, host-tested) |
| `src/render/texture.c/h`, `texture_part.c`, `texture_fx.c` | Texture slots, per-scene loading, `texture_bind()` through the TMEM owner, `texture_order_table()`, sheets bound a frame at a time, the bind of materials with effects and of mip chains ([TEXTURES.md](TEXTURES.md), [RENDERING.md](RENDERING.md#material-effects-phase-3-s11b)) |
| `src/render/material_fx.c/h` | Material effects, the pure part: the effects' clock, scroll phases, tile arithmetic, record handles (host-tested; Phase 3 S11b) |
| `src/render/mesh_combiners.h` | The combiners and blender the cold mode helpers and the effects' bind share (translucent, detail, the fog pass) |
| `src/render/tmem.c/h` | The TMEM owner: what TMEM holds across draws, placement, eviction, draw order by texture (pure, host-tested) |
| `src/render/billboard.c/h` | Billboard system: camera-facing textured quads, static or animated ([BILLBOARDS.md](BILLBOARDS.md)) |
| `src/render/particle.c/h` | Particle pool, emitters and update (host-tested); public API ([PARTICLES.md](PARTICLES.md)) |
| `src/render/particle_draw.c` | Particle renderer (direct RDP batch, hot path) |
| `src/render/particle_sheet.c` | A textured emitter's render mode and sheet bind, once per slice (cold; Phase 3 S7b) |
| `src/render/particle_internal.h` | Particle state shared by the two particle files |
| `src/render/anim_sprite.c/h` | Sprite sheets (ANM1), the animation player and frames without a player (`AnimClipTime`) (host-tested; [SPRITE_ANIM.md](SPRITE_ANIM.md)) |
| `src/render/anim_texture.c/h` | A sheet and its image in a texture slot, loaded, checked and freed together (Phase 3 S7b; [SPRITE_ANIM.md](SPRITE_ANIM.md#drawing-a-sheet-phase-3-s7b)) |
| `src/render/texture_format.c/h`, `texture_slot.h`, `texture_info.c`, `texture_split.c`, `texture_hooks.c` | The nine texel formats (Phase 4 X1; [TEXTURES.md](TEXTURES.md#formats)): what a format and a size take in TMEM (pure, host-tested), the slot table's inline reads, `texture_slot_info()`, RGBA32 through the TMEM owner in both halves of TMEM, the palette-load counter and the palette module's hooks |
| `src/render/palette.c/h`, `texture_palette.c/h` | Palette operations (Phase 4 X1): swap, cycle on the effect clock, tint, one entry (`palette.c`, pure, host-tested), shown on a texture slot from a ring of buffers, or written in place in a sprite another renderer draws ([TEXTURES.md](TEXTURES.md#palette-operations-phase-4-x1)) |
| `src/render/shadow_ground.c/h`, `shadow_ground_calc.h` | Shadows on ground other than the floor (Phase 4 T5b): a blob in the ground's plane, square or round, the ground found in the collision world, a projection onto a level plane at another height; cold code (the calc header pure, host-tested; [LIGHTING.md](LIGHTING.md#shadows-on-other-ground)) |
| `src/render/shadow_ground_blend.c`, `shadow_ground_int.h`, `shadow_ground_proj.inc` | Blended shadows (Phase 4 SH1): the pass switched to the blender (`shadow_pass_blend()`, `_soft()`, `_hard()`), soft blobs of shade triangles, the scene-level casters blended through `ShadowGroundConfig.blend`; declared in `shadow_ground.h`, a file of its own so that a game that never blends links none of it (`shadow_ground_int.h`: what it shares with `shadow_ground.c`; `shadow_ground_proj.inc`: the projection both compile a copy of; [LIGHTING.md](LIGHTING.md#blended-shadows)) |
| `src/render/shadow_ground_fade.c` | Shadows faded in by distance (Phase 4 SH2): `shadow_pass_fade()` (one colour command per change of strength) and the scene-level calls' faded loop, which a blend built with `SHADOW_BLEND_FADED()` names; declared in `shadow_ground.h`, linked only by a game that fades, named to link after `shadow_ground_blend.c` ([LIGHTING.md](LIGHTING.md#fade-by-distance)) |
| `src/render/shadow_ground_clip.c`, `shadow_clip_calc.h` | Long projected shadows whole beside the camera (Phase 4 SH2): the clipped projection (each triangle with a corner behind the eye or past the band cut, drawn as a fan in batches), the `_auto` calls and their prepared test, the clipped scene-level calls; cold code declared in `shadow_ground.h`, linked only by a game that calls it, named to link after `shadow_ground_blend.c` (`shadow_clip_calc.h`: the clipper and the test, pure, host-tested; [LIGHTING.md](LIGHTING.md#long-shadows-beside-the-camera)) |
| `src/render/light_probe.c/h` | Light probes (Phase 4 L1): sets loaded from `rom:/probes/*.lpb`, sampled (a grid trilinear, loose points weighted), smoothed, applied to a `LightConfig` (pure, host-tested; [LIGHTING.md](LIGHTING.md#light-probes)) |
| **World** | |
| `src/math/vec3.h` | Vector math library (header-only) |
| `src/collision/collision.c/h` | Collision detection, raycasting, overlap queries (host-tested; [COLLISION.md](COLLISION.md)) |
| `src/collision/heightfield.c/h`, `heightfield_load.c` | Height fields (Phase 4 H1): HFD1 files from `rom:/terrain/`, height, sample and ray queries, posts and boxes, the collider kind (pure, host-tested; [TERRAIN.md](TERRAIN.md)) |
| `src/collision/walker.c/h` | The walker: moving on the ground with slope, step, drop and ledge rules, slides, push-out, sub-steps (pure, host-tested; [TERRAIN.md](TERRAIN.md#walking)) |
| **The Tiny3D module** | (builds with Tiny3D on only; [RENDER_PATHS.md](RENDER_PATHS.md), [MODELS.md](MODELS.md)) |
| `src/model/model.h`, `model.c`, `model_file.c`, `model_object.c` | The API: Tiny3D's start, the pass and its bridges, the per-frame matrix ring, models loaded, drawn and freed, scene objects that draw a model, the statistics |
| `src/model/model_scenery.c/h`, `model_instances.c/h`, `model_select.c/h`, `model_scenery_pick.c`, `model_instances_pick.c`, `model_batch.c` | Scenery (a large model culled by part, levels of detail by object), instance tables and LOD chains of models; their choice pure and host-tested; the per-object loops pinned in the model block (`model_hot.h`) |
| `src/model/model_shadow.c/h`, `model_collider.c/h`, `model_parts.c/h`, `model_shapes.h` | Shadows of models, colliders from a model's parts, parts never drawn (Phase 4 T5b; `model_shapes.h` pure, host-tested) |
| `src/model/model_light.c/h` | A light per object from a light probe's sample (Phase 4 L1) |
| `src/model/model_calc.h`, `model_ring.c/h`, `model_t3d.h`, `model_internal.h`, `model_hot.h` | The pure arithmetic (host-tested), the ring's arithmetic, the one header that includes Tiny3D's, what the module's files share, the marks of its pinned code ([TINY3D_INTEGRATION.md](TINY3D_INTEGRATION.md#how-the-module-works-inside)) |
| `src/physics/physics.c/h` | Physics simulation: gravity, impulse, bounce, ground detection (host-tested; [PHYSICS.md](PHYSICS.md)) |
| `src/scene/scene.c/h` | Scene lifecycle, background, view copies of camera and lighting, the engine's pinned object loop (each object's mesh, or its `on_draw`) and shadow pass (`scene_draw_shadows()`), manager, transitions, soft reset ([SCENE_SYSTEM.md](SCENE_SYSTEM.md)) |
| `src/scene/scene_objects.c` | Scene objects, their colliders and physics bodies, flags, the per-frame sync, the draw order, the shadow casters (`scene_shadow_casters()`, pinned) (host-tested) |
| `src/scene/scene_reset.c` | The engine state every scene starts from: the game's defaults, `Scene.inherit` (host-tested; [SCENE_SYSTEM.md](SCENE_SYSTEM.md#what-a-scene-starts-from)) |
| **Input** | ([INPUT.md](INPUT.md)) |
| `src/input/input.c/h` | The input core: owns libdragon's joypad module, fresh-read wait, vblank sampling, rumble, input lag |
| `src/input/pad.c/h` | `PadState`: one controller port as the engine sees it each frame (pure; host-tested) |
| `src/input/action.c/h` | Players, context stacks, remappable bindings, action state: pressed/held/released (pure; host-tested) |
| **UI and dialog** | ([UI.md](UI.md), [MENU_SYSTEM.md](MENU_SYSTEM.md), [DIALOG.md](DIALOG.md)) |
| `src/ui/text.c/h` | Fonts (the engine's, and a game's through `text_load_font()`), `text_draw()`, `text_render_paragraph()` |
| `src/ui/menu.c/h`, `ui_input.h` | Tabbed menu model and its input (`UiInput`): scrolling, disabled items, cancel/revert (host-tested) |
| `src/ui/settings.c/h` | Options from a game's table (the demo's: Start menu tabs 0–4, `src/scenes/game_settings.c`): the tabs built from it, typed accessors, change tracking, scope, Controls rows and remapping (host-tested) |
| `src/ui/menu_driver.c/h` | The Start menu in a scene: a player's button opens it, that player drives it, drawing, closing, events for the game's sounds, the style |
| `src/ui/menu_view.c/h`, `ui_layer.c/h`, `ui_blit.c/h`, `ui_style.c/h`, `ui_draw.c/h` | Menu drawing in a style; cached UI text and how its blits are split (`ui_blit`, pure, host-tested); the Debug/Classic/Minimal styles; rectangles, gradients and gauges |
| `src/ui/ui_hud.c/h` | HUD panels: cached text blocks refreshed at a fixed rate |
| `src/ui/textbox.c/h` | Dialog box: pages, typewriter reveal, choices |
| `src/dialog/dialog.c/h` | Dialog runner (pure; host-tested): banks compiled from `assets/dialog/*.json` |
| **Audio** | ([AUDIO.md](AUDIO.md)) |
| `src/audio/audio.c/h` | Sound module (`snd_*`): music slots with crossfades, SFX voices, positional sound, volume ramps, mix mode and poll point |
| `src/audio/snd_mix.c/h` | Voice choice, positional gains and the bank lookup (pure; host-tested) |
| **Developer tools** | ([DEBUGGING.md](DEBUGGING.md), [PROFILING.md](PROFILING.md)) |
| `src/debug/engine_debug.h` | Build switches (`ENGINE_DEBUG`, `ENGINE_PROFILE`, `ENGINE_STATS`), `ENGINE_LOG()` / `ENGINE_ASSERT()` (compiled out of release builds) |
| `src/debug/debug_menu.c/h`, `debug_menu_items.c` | The Debug tab and the D-Up/D-Down shortcuts: overlay, profiler, the RDP validator toggle, CSV dump; the Scene item and the game's items, registered by the game (`debug_menu_items.c` is host-tested) |
| `src/debug/profiler.c/h`, `stats.c/h`, `memstats.c/h`, `frametime.c/h` | CPU profiler slots and RDP counters, per-frame counters, memory, frame time and presented frames |
| `src/debug/overlay.c/h` | The overlay pages |
| `src/debug/rdp_debug.c/h` | One-frame RDP captures and the crash test |
| `src/debug/testbed.c/h` | Reset Soak and Menu Sweep |
| `src/debug/remote.c/h` | SummerCart64: restart into an uploaded ROM on the PC's request, pictures of the screen over USB (debug ROMs) |
| `src/debug/heightfield_debug.c/h`, `light_probe_view.c/h` | Tuning views: a height field's grid, normals and solids around a point; light probes on screen ([TERRAIN.md](TERRAIN.md), [LIGHTING.md](LIGHTING.md#light-probes)) |
| **The demo game's scenes** | |
| `src/scenes/game_menu.c/h`, `game_settings.c/h` | The demo's Start menu: building it, its sounds, its system options, its scenes and Debug items (Bench, Dialog); the demo's options table (`SETTING_*`) |
| `src/scenes/game_sounds.c/h` | The demo's sound bank (`SoundId`, `game_sounds[]`), registered with `snd_set_bank()` in `main()` |
| `src/scenes/game_textures.c/h` | The demo's texture slot plan and the cube's face sprites |
| `src/scenes/game.mk` | The demo's build settings: ROM title and names, debug-only data |
| `src/scenes/showcase_scene.c/h` | The Showcase, the scene a build without Tiny3D (`T3D=0`) boots into: the courtyard, lights, particles, LOD, controls, HUD, the measured tour ([SHOWCASE.md](SHOWCASE.md)) |
| `src/scenes/valley_scene.c/h` | The shrine valley, the scene the game boots into in a build with Tiny3D (the default; compiled to nothing with `T3D=0`): one Tiny3D model drawn by part through the engine's scenery, the relic on the CPU path, a camera walking on a height field, its measured views (`make VALLEY=1`) ([SHOWCASE2.md](SHOWCASE2.md), [LARGE_SCENES.md](LARGE_SCENES.md)) |
| `src/scenes/valley_fx.c/h`, `valley_calc.h`, `valley_rows.h` | The valley's effects on the CPU path (the panorama, the lanterns' flames, fireflies, shadows of stand-ins) and the `VALLEY_FX` mask; its pure parts (host-tested, `tests/host/test_valley.c`); the Start menu rows it shares with the Legacy scene ([LARGE_SCENES.md](LARGE_SCENES.md)) |
| `src/scenes/showcase_view.c/h` | The Showcase's pure logic: layout, times of day, views, the tour's sequencing, HUD lines and log rows (host-tested) |
| `src/scenes/demo_scene.c/h` | The Legacy scene (the original demo): mesh objects, billboards, selection, menu semantics, HUD, dialog |
| `src/scenes/demo_controls.c/h` | The Legacy scene's actions, default bindings and action names (host-tested) |
| `src/scenes/demo_lod.c/h`, `demo_light_anim.c/h`, `demo_sky.c/h`, `demo_water.c/h` | The Legacy scene's LOD chains, animated lights, panorama and grade options, and its pond and mipmapped path (material effects, Environ → Water FX) |
| `src/scenes/demo_tour.c/h` | `make TOUR=1`: scripted screenshot tour (Legacy scene, then the Showcase) |
| `src/scenes/viewer_scene.c/h` | The mesh viewer, with the Start menu since S12c; the `rom:/meshes/` scan and the measured load Bench = Assets shares ([VIEWER.md](VIEWER.md)) |
| `src/scenes/asset_view.c/h` | The viewer's pure logic: the file list, fit, block colours, counts, texture slots (host-tested) |
| `src/scenes/benchmark_scene.c/h` | Benchmark scene: the `BENCH_KINDS` list, stress steps and BENCH CSV rows ([BENCHMARKS.md](BENCHMARKS.md)) |
| `src/scenes/bench_kind.h`, `bench_*.c` | A benchmark kind in its own file: Mesh, Assets, Sky, LOD, Shade, Display, Anim, TMEM, Alpha, Sprites, Material; Formats, Terrain and T3D only in the boot ROMs built for them |
| `examples/minimal/` | The minimal example game: a game of its own on the engine, without the demo ([GETTING_STARTED.md](GETTING_STARTED.md)) |
| `examples/t3d/`, `examples/materials/`, `examples/lighting/`, `examples/terrain/` | The Phase 4 example games: both render paths and the model API, shadows and colliders of models ([RENDER_PATHS.md](RENDER_PATHS.md), [MODELS.md](MODELS.md)); every Tiny3D material class ([MATERIALS.md](MATERIALS.md)); baked light and probes ([LIGHTING.md](LIGHTING.md#light-probes)); a height field and the walker ([TERRAIN.md](TERRAIN.md)). Each one's `TOUR=1` build checks and measures it unattended |

## Documentation Index

The documentation by task, and the map of the source tree: [INDEX.md](INDEX.md).

| Document | Contents |
|----------|----------|
| [ARCHITECTURE.md](ARCHITECTURE.md) | This file — system overview |
| [INDEX.md](INDEX.md) | The docs by task, engine or game in the source tree, every doc in one line |
| [GETTING_STARTED.md](GETTING_STARTED.md) | The minimal example game, read line by line; a game of your own from a copy |
| [ENGINE.md](ENGINE.md) | Engine core: init, the frame loop, frame queue, pacing, input latency |
| [CONFIG.md](CONFIG.md) | Every limit, build option and runtime option: value, where it is set, whether it is safe to change |
| [DISPLAY.md](DISPLAY.md) | VI filter and gamma options |
| [RENDERING.md](RENDERING.md) | Rendering pipeline details, flat and smooth shading |
| [RENDER_PATHS.md](RENDER_PATHS.md) | The CPU path and Tiny3D: which for which object, the three clocks, switching Tiny3D on, mixing the paths, what Phase 4 leaves for later |
| [MODELS.md](MODELS.md) | Tiny3D models: the model API, scenery, instance tables, shadows and colliders of models |
| [MATERIALS.md](MATERIALS.md) | Every material class on Tiny3D, its authoring and cost |
| [ASSET_PIPELINE.md](ASSET_PIPELINE.md), [BLENDER_SETUP.md](BLENDER_SETUP.md) | Tiny3D models from Blender: Fast64 → `.glb` → `.t3dm`, the checker, Blender and Fast64 setup |
| [LARGE_SCENES.md](LARGE_SCENES.md) | A large scene on Tiny3D at 60 FPS, the shrine valley as the worked example |
| [TERRAIN.md](TERRAIN.md) | Height fields and the walker |
| [SHOWCASE2.md](SHOWCASE2.md) | The shrine valley: concept, measurements, the scene of the demo |
| [TINY3D_INTEGRATION.md](TINY3D_INTEGRATION.md), [TINY3D_FINDINGS.md](TINY3D_FINDINGS.md) | Phase 4's status page and how the module works inside; what Tiny3D and its importer do wrong at the pin |
| [LIBDRAGON_FINDINGS.md](LIBDRAGON_FINDINGS.md), [THIRD_PARTY.md](THIRD_PARTY.md) | libdragon's defects and quirks at the pin; what a ROM links from others |
| [LIGHTING.md](LIGHTING.md) | Lighting, shadows, the floor, fog and sky, the colour grade and fade |
| [LIGHT_ANIM.md](LIGHT_ANIM.md) | Animated point lights |
| [SKY.md](SKY.md) | Sky panorama, colour grade, bloom verdict |
| [MESH_SYSTEM.md](MESH_SYSTEM.md) | Mesh/model abstraction, runtime meshes |
| [LOD.md](LOD.md) | Mesh levels of detail |
| [VIEWER.md](VIEWER.md) | The mesh viewer scene |
| [SHOWCASE.md](SHOWCASE.md) | The Showcase scene |
| [TEXTURES.md](TEXTURES.md) | Texture pipeline, formats and the TMEM owner |
| [SPRITE_ANIM.md](SPRITE_ANIM.md) | Sprite sheets and the animation player |
| [PARTICLES.md](PARTICLES.md) | Particle system |
| [BILLBOARDS.md](BILLBOARDS.md) | Billboards |
| [AUDIO.md](AUDIO.md) | Audio mixer and sound bank |
| [CAMERA.md](CAMERA.md) | Camera modes, math, frustum, collision |
| [COLLISION.md](COLLISION.md) | Collision detection and raycasting |
| [PHYSICS.md](PHYSICS.md) | Physics engine: gravity, bounce, impulse, timestep |
| [SCENE_SYSTEM.md](SCENE_SYSTEM.md) | Scene/world management |
| [MENU_SYSTEM.md](MENU_SYSTEM.md) | Menu model, the settings module, the menu driver, the Debug tab's registration |
| [UI.md](UI.md) | UI styles, cached text layers, primitives, menu view |
| [DIALOG.md](DIALOG.md) | Dialog: JSON conversations, the runner, the text box |
| [INPUT.md](INPUT.md) | Controller input handling |
| [EXTENDING.md](EXTENDING.md) | How-to recipes and the contribution stage gate |
| [DEBUGGING.md](DEBUGGING.md) | Debug tab, logs, remote restart, RDP validator and capture, crashes, unit tests |
| [PROFILING.md](PROFILING.md) | Profiler, stats, memory, frame time, RDP load, CSV rows |
| [BENCHMARKS.md](BENCHMARKS.md) | Benchmark scene and measured results |
| [HARDWARE.md](HARDWARE.md) | Analogue 3D + SummerCart64 facts, RDP rules, CPU caches |
| [SETUP.md](SETUP.md) | Environment setup guide |
| [WORKFLOW.md](WORKFLOW.md) | Development workflow |
| [BLENDER_MCP.md](BLENDER_MCP.md) | Blender MCP server: meshes and sprites from Blender |
| [ROADMAP_v2.md](ROADMAP_v2.md) | Current roadmap, defect register |
| [ROADMAP.md](ROADMAP.md) | v1 roadmap (delivery record for Features 1–10) |

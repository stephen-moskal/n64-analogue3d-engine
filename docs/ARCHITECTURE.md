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

The RSP runs microcode for vertex transformation and audio mixing. The engine currently does vertex transforms on the CPU, but RSP-accelerated rendering (via tiny3d or custom microcode) is a future option.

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

### Module Dependency Graph

```
main.c                  [the demo game: Start menu, scenes, scene switches]
├── engine/engine       [init, frame loop, frame queue, pacing, build constants: ENGINE.md]
├── input/input         [input core: joypad, fresh-read wait, vblank sampling, rumble, lag: INPUT.md]
│   ├── input/pad       [PadState per port (pure)]
│   └── input/action    [players, contexts, bindings, action state (pure)]
├── ui/text             [fonts, text_draw, text_render_paragraph]
├── ui/menu             [Start menu model and UiInput (6 tabs), built here]
│   └── ui/settings     [the game's options, tabs 0-4: one table of choices and values]
├── debug/*             [debug_menu, profiler, stats, memstats, frametime, overlay,
│                        rdp_debug, testbed: DEBUGGING.md, PROFILING.md]
├── audio/audio         [sound module snd_*: music slots, SFX voices, volumes: AUDIO.md]
│   ├── audio/snd_mix   [voice choice, positional gains (pure)]
│   └── audio/sound_bank [sound event definitions]
├── render/atmosphere   [fog config, sky gradient, 7 presets]
├── scene/scene         [scene manager, lifecycle, background, transitions]
│   ├── render/camera   [multi-mode camera, 3D math, frustum, collision]
│   ├── render/lighting [Blinn-Phong calculation]
│   ├── render/texture  [texture slots, per-scene loading]
│   ├── render/atmosphere [sky background]
│   └── collision/collision [collision detection, raycasting]
├── scenes/demo_tour    [make TOUR=1: scripted screenshot tour]
├── scenes/demo_scene   [demo scene: objects, selection, menu semantics, HUD]
│   ├── scenes/demo_controls [the demo's actions, default bindings, names]
│   ├── ui/menu_view, ui/ui_hud, ui/ui_layer, ui/ui_style, ui/ui_draw [Start menu drawing,
│   │                    HUD panels, cached text, styles, rectangles: UI.md]
│   ├── ui/textbox      [dialog box: pages, reveal, choices]
│   │   └── dialog/dialog [dialog runner (pure): DIALOG.md]
│   ├── render/cube     [cube geometry definition (textured)]
│   │   └── render/mesh [mesh_build.c builder + mesh_finalize(), mesh.c mesh_draw() + vertex cache]
│   │       ├── render/camera
│   │       ├── render/lighting
│   │       ├── render/texture
│   │       └── render/atmosphere
│   ├── render/mesh_defs [shape library: pillar, platform, pyramid, sphere]
│   ├── render/floor     [checkered floor, point-lit and fogged per tile]
│   ├── render/billboard [camera-facing textured quads, drawn with render/mesh]
│   ├── render/shadow    [blob + projected shadow casting, uses render/mesh helpers]
│   ├── render/particle  [particle.c simulation, particle_draw.c renderer]
│   ├── physics/physics  [physics bodies, gravity, bounce response]
│   │   └── collision/collision
│   └── audio/audio
└── scenes/benchmark_scene [stress test: meshes, particles, shadows, floor, fill rate]

engine/hot.h, hot_text.ld, hot_data.ld   [I-cache placement of the render hot path, D-cache
                                          placement of its static data (HARDWARE.md)]
```

### Initialization Order

```c
// System init: engine_init() (src/engine/engine.c)
if (heap_pad_bytes) malloc(heap_pad_bytes);   // make HEAP_PAD=N: moves every later heap block
debug_init_isviewer();      // Debug output (ISViewer)
debug_init_usblog();        // Debug output (USB)
display_init(...);          // Framebuffers
memstats_init(...);         // RDRAM size, stack painting
rdpq_init();                // RDP command queue (validator off; Debug tab)
dfs_init(...);              // ROM filesystem
vi_install_vblank_handler(on_vblank, NULL);   // before joypad_init: runs before libdragon's joypad handler
input_init();               // Joypad, SI hook, players and the engine's contexts
text_init();                // Load fonts
snd_init();                 // Audio mixer, SFX preload
atmosphere_init();          // Fog/sky global state
display_get_zbuf();         // Z-buffer (shared across scenes)

// The game (main.c): menu, scene manager, first scene, then engine_run()
action_set_names(...);      // The demo's action names (Input overlay page)
menu_init(&start_menu, "Start Menu");
settings_init(&start_menu); // Tabs 0-4: the game's options (ui/settings.c)
debug_menu_init(&start_menu, menu_add_tab(&start_menu, "Debug"));   // Tab 5
scene_manager_init(&mgr);
testbed_init(&mgr, &start_menu);   // Reset Soak / Menu Sweep
scene_manager_switch(&mgr, demo_scene_get(), TRANSITION_CUT, 0);  // benchmark in a BENCH=1 build
engine_run(&app);          // profiler_init(), then the frame loop (never returns)

// Inside scene_init() (called by manager):
scene_objects_init(scene);  // No objects; empty collision and physics worlds
mesh_placement_reset();     // The scene's meshes take their D-cache colours from the start (D26)
lighting_init(&config);     // Light parameters
texture_load_slot();        // Declared per-scene textures
scene->on_init();           // Scene-specific setup
  camera_init(&cam, &preset); // Camera matrices
  cube_init();                // Model geometry (demo scene)
  collision_add_*();          // Add colliders, attach them to objects
  physics_body_add();         // Bodies, attached with scene_object_set_body()
```

### Frame Loop (Variable Timestep)

Game logic runs once per rendered frame (`engine_run()` in `src/engine/engine.c`; the game passes it an `EngineApp` with the scene manager, the Start menu and its `on_frame` callback). `dt` is the display's filtered time between presented frames (`display_get_delta_time()`, capped at `ENGINE_MAX_DT`, 0.1 s). Frame rate is selectable via menu (30 or 60 FPS); the 30 FPS cap is `engine_set_fps_limit()` (libdragon's `display_set_fps_limit()`), so the loop waits in `display_get()` instead of spinning. Simplified, without the profiler, stats, memory and CSV-dump calls ([ENGINE.md](ENGINE.md), "The frame", has the full sequence):

```c
while (1) {
    float dt = display_get_delta_time();      // time between presented frames

    pace_wait(last_fb);                       // low-latency pacing only: the last frame is on screen
    audio_poll(SND_POLL_BEFORE_DISPLAY, dt);  // the audio mix runs at one of three poll points
    surface_t *fb = display_get();            // Waits for a free framebuffer
    audio_poll(SND_POLL_AFTER_DISPLAY, dt);   //   (default: here; snd_update() queues the mix)
    input_poll(dt, ...);                      // this vblank's controller read -> pads -> actions

    // Update game logic once per frame, on this frame's input
    scene_manager_update(app->scenes, dt);
    //   -> scene_update(current, dt)
    //      -> per-object on_update(dt)
    //      -> scene->on_update(dt) [menu, game logic: reads actions]
    //      -> physics_world_update(), objects follow their bodies
    //      -> camera_update(), colliders follow their objects
    //      -> collision_test_all()
    debug_menu_update();                      // Debug tab, D-Up/D-Down shortcuts (actions)
    testbed_update();                         // Reset Soak / Menu Sweep
    app->on_frame(dt);                        // the game's own per-frame logic (the demo: scene switches)
    input_end_frame(dt);                      // rumble out to the pads

    // Render: recorded into a frame queue, run on the RSP when complete
    rdpq_attach(fb, zbuf);                    // zbuf = engine_zbuf()
    frame_record_begin();                     // record into a queue from the pool
    scene_manager_draw(app->scenes);
    //   -> scene_draw(current)
    //      -> sky_draw() or rdpq_clear(bg_color); rdpq_clear_z(ZBUF_MAX)
    //      -> scene->on_draw() [floor, shadows]
    //      -> per-object on_draw() [meshes, billboards]
    //      -> scene->on_post_draw() [particles, HUD, dialog box, menu]
    //   -> transition overlay (if transitioning)
    overlay_draw(budget_ms);                  // Debug overlay page (not while the menu is open)
    frame_record_end();                       // run the queue, then a syncpoint
    rdpq_detach_show();
    audio_poll(SND_POLL_AFTER_PRESENT, dt);
}
```

- **Input first.** The update runs after `display_get()`, so the frame acts on the controller read that started at the vblank `display_get()` woke on: one vblank less input lag than updating before the wait ([ENGINE.md](ENGINE.md), "Input and latency").
- **Frame queue.** The frame's drawing is recorded into an rspq queue (a pool of four, usually two in flight) and handed to the RSP at `frame_record_end()`, so the CPU records the next frame while the RSP and RDP finish this one instead of stalling behind libdragon's per-frame `SYNC_FULL` hold (D38: 48 pillars went from 40.6 to 60 FPS). While a frame records, drawing code must not call `rspq_wait()` or libdragon's deferred calls (they assert inside a queue); a surface the RDP may still use is freed with `engine_call_after_rdp()`. Where the CPU keeps up with 60 FPS, frames queue ahead in the triple buffer and add about a vblank of input lag, which Latency = Lowest avoids ([ENGINE.md](ENGINE.md), "Frame queue").
- **Audio.** `snd_update()` queues the mix as high-priority RSP work and returns without waiting for it (see [Audio](#audio)).
- **Timing.** With triple buffering, `display_get()` waits for a free framebuffer rather than for vsync, so loop times alternate short and long (about 12.5 / 21 ms) at a steady 60 FPS. `dt` therefore comes from the display, not from the loop's own time, which carried that jitter into every animation until S6.2 (D19); a vblank handler measures how long each frame actually stays on screen ([ENGINE.md](ENGINE.md), "Pacing and time").

The profiler, stats and memory hooks around this loop are described in [PROFILING.md](PROFILING.md).

**Why variable timestep:** A previous fixed-timestep accumulator (30Hz logic) caused every other frame at 60 FPS to be an identical duplicate — the accumulator hadn't reached the 33ms threshold, so no logic update ran. Motion was effectively 30Hz regardless of display rate, making 30 and 60 FPS feel identical. Variable timestep ensures every rendered frame has a unique logic update.

## Rendering Pipeline

See [RENDERING.md](RENDERING.md) for the full pipeline documentation.

### Summary

```
CPU (mesh_draw, per object): Model Matrix -> frustum cull (bounding sphere) -> MVP = VP * Model
     -> per face group: planar groups culled and lit once (curved groups per triangle, below)
     -> vertex cache: each vertex of a visible group transformed once
        (MVP, near-plane / guard-band flags, viewport map, depth, fog factor, UVs)
     -> per triangle: dropped if a corner is flagged; curved groups: winding cull + light;
        rdpq_triangle() straight from the corners' records
     -> recorded into the frame's rspq queue
RSP: runs the queue at the end of the frame, feeds the RDP
RDP: Rasterize -> Texture Sample -> Z-Test -> (fog blend) -> Framebuffer
```

- Software transforms on CPU, hardware rasterization on RDP
- Hardware 16-bit Z-buffer (replaced painter's algorithm)
- Triangle format chosen per material and fog state: `TRIFMT_ZBUF` `{X, Y, Z}` for flat, `TRIFMT_ZBUF_TEX` `{X, Y, Z, S, T, INV_W}` for textured, `TRIFMT_ZBUF_SHADE(_TEX)` (+ `R, G, B, A`) with fog
- Mesh draws read only the mesh's draw header, at a fixed D-cache colour ([MESH_SYSTEM.md](MESH_SYSTEM.md)); the per-triangle code and data are pinned in the caches ([HARDWARE.md](HARDWARE.md))

## Lighting Model

Flat-shaded Blinn-Phong lighting computed on the CPU (once per planar face group, once per triangle on curved groups) with configurable directional sun, up to 4 point lights, and shadow casting.

### Lighting Formula

```
color = ambient
      + sun_color * sun_intensity * max(0, dot(normal, light_dir))          // diffuse
      + specular_intensity * fast_pow_int(max(0, dot(normal, half_vec)), shininess)  // specular
      + Σ point_light_contribution                                          // point lights
```

Where `half_vec = normalize(light_dir + view_dir)` and `fast_pow_int` uses binary exponentiation (5 multiplies for shininess=32 vs costly `powf`).

### Point Lights

Up to 4 point lights per scene (`MAX_POINT_LIGHTS`). Each has position, color, intensity, radius, and active flag. Smooth quadratic attenuation reaching zero at the radius boundary:

```
attenuation = (1 - (dist/radius)²)² * intensity
```

Optimizations: early-out when `distance² >= radius²` (before `sqrtf`), diffuse only (no specular per point light to stay within CPU budget).

### Default Light Configuration

| Component | Value | Notes |
|-----------|-------|-------|
| Sun Color | (0.85, 0.80, 0.70) | Warm white |
| Sun Intensity | 1.0 | Brightness multiplier [0.0, 2.0] |
| Direction | normalized(1, 1, 1) | Upper-right-front |
| Ambient | (0.15, 0.15, 0.20) | Slightly blue tint |
| Specular | 0.5 intensity, shininess 8 | Blinn-Phong |
| Point Lights | 0 active | Up to 4 per scene |
| Shadows | OFF | Blob or projected modes available |

The lit color modulates the per-face base color and texture:
```c
final_pixel = texture_sample * (face_base_color * lighting) / 255
```

## Shadow System

Two shadow modes rendered after the floor and before objects. Configured via `ShadowConfig` in `LightConfig`.

### Shadow Modes

| Mode | Cost | Visual |
|------|------|--------|
| `SHADOW_OFF` | 0 tris | No shadows |
| `SHADOW_BLOB` | 2 tris/object | Dark quad under each object, scaled by bounding radius |
| `SHADOW_PROJECTED` | the caster's light-facing triangles | Mesh silhouette projected onto floor plane along light direction |

### RDP State

```c
rdpq_set_mode_standard();           // 1-cycle mode (CRITICAL for hardware)
rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
rdpq_mode_zbuf(true, false);        // Z-read ON, Z-write OFF
```

- **Z-read ON**: shadows respect floor depth, don't render through objects
- **Z-write OFF**: shadows don't occlude objects drawn afterward
- Shadow color derived from `ShadowConfig.darkness` (0.0 = invisible, 1.0 = fully black)

### Blob Shadows

`shadow_draw_blob()` draws two triangles under the caster: a square of `blob_radius` scaled by the caster's bounding radius (0.5–2×), skipped when the caster is below the floor or more than 400 units above it.

### Projected Shadow Math

Projecting a point along the light direction onto the floor plane is an affine map, so `shadow_draw_projected()` composes one matrix per caster that takes a local vertex straight to its shadow's clip position:

```c
// kx = lx / ly, kz = lz / ly (light direction l, toward the light)
// S: x' = x - kx * (y - floor_y),  y' = floor_y + 0.01,  z' = z - kz * (y - floor_y)
M = VP * S * model
```

Per caster:

- **Culling:** nothing is drawn when the light is nearly horizontal (`ly < 0.05`) or when the shadow is off screen. The shadow of the caster's bounding sphere (radius r) fits in a sphere of radius r / ly around the projected centre, which is tested against the frustum (`mesh_world_sphere()` on the bounds in the caster's draw header, `mesh->draw`, + `camera_sphere_visible()`). Like `mesh_draw()`, the shadow reads nothing else from the `Mesh`: groups, vertices and indices come from the header.
- **Light-facing faces only:** for a closed mesh (`backface_cull` on) the faces turned toward the light cover the shadow exactly, so the others are skipped: a planar face group is tested once with its normal against the light direction, a triangle of a curved group by its projected winding. Open or double-sided meshes project every face.
- **Each vertex once:** a vertex is projected the first time a drawn triangle needs it and kept in static scratch (`MESH_MAX_VERTICES` entries) for the rest of the caster; vertices behind the near plane or outside the guard band drop the triangles that use them.

Draw order: background → floor → shadows → objects → particles → HUD → menu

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
Screen-aligned squares, one RDP mode set for all particles
```

- **Files:** `particle.c` (pool, emitters, `particle_update()`; no rendering, so `tests/host/test_particle.c` covers it), `particle_draw.c` (the renderer, in the hot-text block), `particle_internal.h` (the shared `Particle` / `ParticleEmitter` state; not a public API).
- **Update:** walks each emitter's own slice of the pool with that emitter's definition, so per-emitter constants are computed once and no particle searches for its owner.
- **Renderer:** sets the RDP mode once (standard mode, flat combiner, Z-read without Z-write), then draws the alpha-blended emitters' slices and the additive ones, changing only the blender (`particle_batches()` groups them once per frame). A camera-facing quad is parallel to the image plane, so each particle's centre is transformed once and drawn as a screen-aligned square (two `TRIFMT_ZBUF` triangles); particles behind the near plane, beyond the far plane, off screen or past the guard band are skipped, and the prim colour is only set when it changes.
- **Limits:** 128 particles, 8 emitters, no heap allocation; destroying emitters returns the unused tail of the pool.
- **Blending:** per emitter definition, additive (fire, magic) or alpha (smoke); the alpha batch first, unsorted (S10, D13). Fog is applied on the CPU, since the RDP's fog would need the blender's second pass: an additive particle's RGBA is dimmed (`1 - fog_factor`), an alpha particle's alpha only.

## Billboards

Camera-facing textured quads (`src/render/billboard.c`), used by the demo's marker and trees. Full documentation: [BILLBOARDS.md](BILLBOARDS.md).

- A scene object with `on_draw = billboard_draw` and a `BillboardData` (texture slot, spherical or cylindrical mode, width/height, tint) in `data`.
- One shared unit-quad mesh (`billboard_init()` / `billboard_cleanup()`): textured, alpha cutout, no back-face culling. Each draw builds a model matrix that faces the camera (cylindrical mode rotates around Y only), sets the shared material's texture slot and tint with `mesh_set_material()` (drawing reads the material from the mesh's draw header), and calls `mesh_draw()`, so frustum culling, lighting, fog and stats apply as for any mesh.

## Fog & Atmosphere System

Distance-based fog and configurable sky gradients for atmospheric depth cues and mood setting. Uses a hybrid approach: hardware RDP fog for mesh geometry, CPU-side fog for floor tiles and particles.

### Architecture

```
AtmospherePreset (static const, data-driven)
    ↓ atmosphere_apply_preset()
FogConfig (global: enabled, color, near, far)
SkyConfig (global: enabled, band_count, band_colors[5])
    ↓
Renderers query atmosphere state per frame:
  mesh_draw()     → hardware fog (RDPQ_FOG_STANDARD via shade alpha)
  floor_draw()    → CPU fog (per-tile color blend toward fog color)
  particle_draw() → CPU fog (additive: RGBA dimmed; alpha: alpha thinned)
  sky_draw()      → gradient fill rectangles (interpolated strips), called by scene_draw()
```

### Hardware Fog (mesh_draw)

The RDP's built-in fog blender (`RDPQ_FOG_STANDARD`) uses the shade alpha channel as a per-vertex fog mix factor:

```
output = vertex_color * shade_alpha + fog_color * (1 - shade_alpha)
```

`mesh_draw()` reads the fog state once per draw. When fog is enabled it sets the fog colour (`rdpq_set_fog_color()`), adds `rdpq_mode_fog(RDPQ_FOG_STANDARD)` to each mode it sets, and switches vertex formats and combiners. The vertex cache's records are laid out in the format the group uses (the stride pads each record to a multiple of 16 bytes):

| Fog | Material | Format | Floats/vert | Record stride | Combiner |
|-----|----------|--------|-------------|---------------|----------|
| OFF | Flat | `TRIFMT_ZBUF` | 3 | 4 | `RDPQ_COMBINER_FLAT` |
| OFF | Textured | `TRIFMT_ZBUF_TEX` | 6 | 8 | `RDPQ_COMBINER_TEX_FLAT` |
| ON | Flat | `TRIFMT_ZBUF_SHADE` | 7 | 8 | `RDPQ_COMBINER_SHADE` |
| ON | Textured | `TRIFMT_ZBUF_SHADE_TEX` | 10 | 12 | `RDPQ_COMBINER_TEX_SHADE` |

Per-vertex shade data: `{R, G, B, A}` where RGB = lit color (0.0-1.0 range: the planar group's, or the curved triangle's, written into the triangle's three records just before it is submitted) and A = `1.0 - fog_factor` (1.0 = fully visible, 0.0 = fully fogged). The fog factor is computed once per vertex of a visible group, from `clip.w` (camera-space depth), using linear interpolation between fog near and far planes (`fog_calculate_factor()`).

### CPU Fog (floor + particles)

The floor grid shares vertices between adjacent tiles (prevents sub-pixel gaps). Shade-based formats require per-vertex color, but adjacent tiles need different checker colors — incompatible. Solution: per-tile average depth → `fog_blend_color()` → `rdpq_set_prim_color()`.

The floor also computes per-tile point light contributions (`floor_point_light_add()`). When point lights and/or fog are active, the floor uses a per-tile rendering path that computes lighting at each tile center and blends fog per-tile. When neither is active, a fast batched path renders all light/dark tiles in two passes with only 2 `rdpq_set_prim_color()` calls total.

Particles use `RDPQ_BLENDER_ADDITIVE`. Combining with `RDPQ_FOG_STANDARD` requires a 2-pass blender (assertion failure). Also, adding fog color via additive blend brightens distant particles (wrong). Solution: multiply RGBA by `1 - fog_factor` — distant particles fade to black (invisible in additive). Alpha-blended particles (`RDPQ_BLENDER_MULTIPLY`, S10) multiply only their alpha, so distant smoke thins into the fog and keeps its colour.

### Sky Gradient

`sky_draw()` renders a smooth vertical gradient from 60 horizontal strips of 4 pixels, drawn as fill rectangles; neighbouring strips that come out the same 16-bit colour are merged (28 rectangles for Clear Day), and a horizon panorama can follow ([SKY.md](SKY.md)). Band colors from `SkyConfig` are treated as evenly-spaced gradient stops; each strip's color is linearly interpolated between the two nearest stops. This produces smooth transitions instead of hard-edged flat bands. Fill mode is set once; each strip only changes the fill colour. A one-band sky is a single full-screen rectangle.

The sky is the frame's background: `scene_draw()` calls `sky_draw()` instead of the colour clear whenever `sky_covers_screen()` (sky enabled with at least one band), and clears to `bg_color` otherwise. Scenes do not draw the sky themselves.

Critical design rule: **bottom sky band = fog color = bg_color** in every preset. This creates seamless blending from sky → fog → background clear color.

### Presets

7 built-in presets, each configuring fog + sky + background color + linked lighting hints:

| Preset | Fog Near | Fog Far | Sky Bands | Lighting Hint | Mood |
|--------|----------|---------|-----------|---------------|------|
| Clear Day | 400 | 1400 | 4 (deep blue → pale blue) | Full sun, neutral | Bright, open |
| Overcast | 250 | 1000 | 3 (grey tones) | Dim sun, cool ambient | Muted |
| Foggy | 100 | 600 | 2 (grey) | Low sun, high ambient | Low visibility |
| Dense Fog | 50 | 350 | 2 (white-grey) | Minimal sun, fog ambient | Very close |
| Sunset | 300 | 1200 | 5 (purple → orange) | Golden sun, warm ambient | Warm dramatic |
| Dusk | 200 | 900 | 4 (dark purple) | Dim sun, cool-purple | Twilight |
| Night | 300 | 1000 | 3 (near-black) | Near-zero sun, dark blue | Dark |

Each preset includes a `LightingHint` with `sun_intensity`, `ambient` color, and `sun_color`. When applied, the demo scene reads these hints and adjusts the `LightConfig` accordingly, creating cohesive atmosphere-lighting combinations (e.g., Night mode dims the sun to 5% and shifts ambient to dark blue).

### Performance

- **Fog OFF**: Zero overhead — the unfogged formats and combiners, no fog factor computed
- **Fog ON (mesh)**: +4 floats per vertex (shade R G B A), one `fog_calculate_factor()` per transformed vertex and the shade colour written per triangle. The RDP stays in 1-cycle mode: fog takes one blender pass, and libdragon switches to 2-cycle only when a blending formula needs the second (opaque meshes set none)
- **Fog ON (floor)**: ~100 `rdpq_set_prim_color()` calls vs 2 unfogged (color dedup reduces actual calls)
- **Fog ON (particles)**: one `fog_calculate_factor()` per particle, from the `w` of the centre transform the renderer already does
- **Sky**: 60 fill rectangles per frame, drawn instead of the colour clear — negligible RDP cost

### Menu Integration

ENVIRON tab (tab 3) with 8 items: Preset (8 options), Fog On/Off, Fog Near, Fog Far, Fog Color, Sky On/Off, Panorama On/Off, Grade (Off, Auto and the grade presets; [SKY.md](SKY.md)). Named presets auto-enable fog+sky and sync menu toggles. Custom mode allows individual control; with a named preset the five sub-items are disabled (the demo updates the disabled states only when the preset changes).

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
- Sphere and AABB collider types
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
- Object flags (`SCENE_OBJ_CASTS_SHADOW`, `SCENE_OBJ_SELECTABLE`) drive the shadow pass and selection
- Scene manager with transitions (cut, fade-black, fade-white)
- **Soft reset**: set `scene->reset_requested = true` to trigger cleanup + reinit next frame (reusable for game logic: level restarts, death screens, debug reset)
- Up to 32 objects and 16 declared textures per scene; declared textures load before `on_init` and are freed after `on_cleanup`
- Per-object update/draw callbacks via SceneObject
- Draw order: background (sky or colour clear, by `scene_draw`) → on_draw (floor, shadows) → per-object on_draw → on_post_draw (particles → HUD → dialog box → menu)
- `scene_init()` restarts the mesh geometry placement, so a scene's meshes take the same D-cache colours after every boot and reset
- The engine polls input once per frame before the scene update; each scene reads actions from the contexts it pushed. Only the demo scene drives the Start menu
- Support for both independent and shared-coordinate scenes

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
- Sounds are `SoundId` entries in `sound_bank.h` / `sound_bank.c` (path, music or SFX bus, volume 0–1, priority, optional positional range); game code never uses paths. `snd_init()` opens every SFX once at boot.
- Master, music and SFX volumes ramp; muted music stops decoding. `snd_play_at()` pans and attenuates an effect from the listener (the demo's camera).
- `snd_update(dt)` runs once per frame, by default right after `display_get()` (`audio_poll()` in `engine.c`, `audio` profiler slot; the poll point is selectable for Bench = Audio). It queues the mix as high-priority RSP work with `mixer_try_play()` and returns without waiting for it (`SND_MIX_ASYNC`, the default): near the frame budget the RSP takes that job only after a long wait on the RDP, and waiting for it cost 6–9.5 ms per frame at 48–64 pillars (D38). The queued buffers (~140 ms) cover the delay; `snd_starved` counts polls that found the output queue empty, i.e. audible gaps.
- The demo's Sound tab sets the three volumes; Master defaults to Off.

## Memory Budget (4MB)

Measured on the Analogue 3D, debug build ([BENCHMARKS.md](BENCHMARKS.md); the Memory overlay page shows the live values):

| Resource | Size | Notes |
|----------|------|-------|
| Framebuffer x3 | 460,800 B | 320x240 x 2 bytes x 3, heap-allocated by `display_init()` |
| Z-buffer | 153,600 B | 320x240 x 2 bytes, `display_get_zbuf()` (called by `engine_init()`) takes it from the top of the heap |
| Heap in use after the demo loads | ~0.9 MB | Includes the framebuffers and Z-buffer, meshes, sprites, audio |
| Frame queues | ~61 KB in the demo | Each keeps its largest recorded frame (~100 B per triangle); released on scene switches ([ENGINE.md](ENGINE.md), "Frame queue") |
| Textures (sprites) | ~2 KB each | 8 x 32x32 RGBA16 in the demo |
| TMEM per frame | 4KB max | RDP on-chip texture cache |
| Stack | 64 KB reserved | Peak use ~3 KB (~4.5 KB with the RDP validator) |

Static code and data come on top (`tools/rom_budget.py` reports text + data + bss; CI fails above 1 MB). The Analogue 3D reports an Expansion Pak (8 MB), but design for 4 MB. Shared resources (framebuffers, Z-buffer) persist across scene transitions. Per-scene textures load/unload with the scene.

## Optimization Notes

### CPU
- Camera matrices rebuilt only when the camera is dirty or following a target
- Frustum culling rejects entire objects before per-face work
- Backface culling skips ~50% of faces on convex objects: once per planar group, per triangle on curved groups
- Vertex cache: each vertex of a visible face group is transformed once, not once per triangle corner
- Frame queue: the CPU records the next frame while the RSP and RDP finish the last one; the audio mix is queued, not waited for
- Static-static collision pairs skipped; collision scans stop at the highest active slot
- Broadphase AABB culling before narrowphase shape tests
- Projected shadows: one composed matrix per caster, each vertex projected at most once, faces turned away from the light skipped
- Particles: one transform per particle, per-emitter constants hoisted out of the update loop
- Render hot path linked contiguously so it does not thrash the direct-mapped I-cache, and its static data and mesh geometry placed at fixed D-cache colours away from the render stack ([HARDWARE.md](HARDWARE.md))

### RDP
- Batch triangles by render state to minimize mode changes
- One texture upload per visible textured face group; consecutive groups of one draw that share a texture reuse the upload (no residency across draws yet)
- Z-buffer eliminates need for CPU-side depth sorting
- The sky replaces the colour clear instead of painting over it
- Transition overlays use 1-cycle mode triangles (hardware-safe)

### Memory
- The Z-buffer comes from `display_get_zbuf()` (allocated once at the top of RDRAM, reused every frame)
- Sprite slots are loaded once at scene init, uploaded to TMEM per-frame as needed
- Per-scene texture load/free prevents accumulation
- Menu/text configs are stack-allocated or static

## Source Files

"Host-tested": compiled into the unit tests in `tests/host/` ([DEBUGGING.md](DEBUGGING.md), "Unit tests").

| File | Purpose |
|------|---------|
| `src/main.c` | The demo game: builds the Start menu (`settings_init()`, then the Debug tab) and the scene manager, switches scenes (`app_frame`, the engine's `on_frame`) |
| **Engine core** | ([ENGINE.md](ENGINE.md)) |
| `src/engine/engine.c/h` | Hardware and subsystem init, the variable-timestep frame loop, the frame queue (`engine_call_after_rdp()`), frame-rate cap and pacing, presented-frame and input-lag tracking, `make HEAP_PAD=N` |
| `src/engine/engine_config.h` | Build constants: screen size, framebuffer count, max dt, guard band |
| `src/engine/frame_queue.h` | `engine_frame_queue_release()`: gives back the frame queues' memory (the scene manager calls it on scene switches) |
| `src/engine/hot.h` | `ENGINE_HOT`, `ENGINE_HOT_LOOP`, `ENGINE_HOT_HEAD`, `ENGINE_HOT_FLOOR`, `ENGINE_NOINIT`; the mesh geometry colour window (`ENGINE_GEOMETRY_COLOUR_*`) |
| `src/engine/hot_text.ld`, `hot_data.ld` | I-cache placement of the render hot path (the hot-text link order) and D-cache placement of its static data ([HARDWARE.md](HARDWARE.md)) |
| `src/engine/engine_ld.awk` | Builds `build/<variant>/engine.ld` from libdragon's `n64.ld` with both fragments |
| `src/engine/layout_pad.c` | `make LAYOUT_PAD=N`: moves every unpinned function and static variable (layout-stability test) |
| `src/engine/util.h` | `ARRAY_LEN()` |
| **Rendering** | ([RENDERING.md](RENDERING.md)) |
| `src/render/camera.c/h` | Multi-mode camera, 3D math, frustum culling, collision (host-tested; [CAMERA.md](CAMERA.md)) |
| `src/render/mesh.h` | Mesh types (`Mesh`, the `MeshDraw` draw header, `MeshFaceGroup`, `Material`), limits and API (`mesh_finalize`, `mesh_set_material`, `mesh_draw` ...), inline helpers (`mesh_world_sphere`, `mesh_world_bounds`, `mesh_normal_matrix`, `mesh_screen_area2`) ([MESH_SYSTEM.md](MESH_SYSTEM.md)) |
| `src/render/mesh_build.c` | Mesh builder, `mesh_finalize()` (face-group vertex ranges, the draw header and geometry block at a fixed D-cache colour), `mesh_set_material()`, bounds and face-group analysis (host-tested) |
| `src/render/mesh.c` | `mesh_draw()`, the universal draw function, and its vertex cache |
| `src/render/mesh_defs.c/h` | Shape library: pillar, platform, pyramid, sphere factory functions (host-tested) |
| `src/render/cube.c/h` | Cube geometry (textured, built on Mesh) |
| `src/render/floor.c/h` | Checkered floor grid (dynamic, Z-biased, point light illumination) |
| `src/render/lighting.c/h` | Blinn-Phong lighting, point lights, configurable sun |
| `src/render/texture.c/h` | Texture slots, per-scene loading, `texture_bind()` through the TMEM owner ([TEXTURES.md](TEXTURES.md)) |
| `src/render/tmem.c/h` | The TMEM owner: what TMEM holds across draws, placement, eviction, draw order by texture (pure, host-tested) |
| `src/render/billboard.c/h` | Billboard system: camera-facing textured quads ([BILLBOARDS.md](BILLBOARDS.md)) |
| `src/render/shadow.c/h` | Shadow casting (blob + projected planar shadows) |
| `src/render/particle.c/h` | Particle pool, emitters and update (host-tested); public API ([PARTICLES.md](PARTICLES.md)) |
| `src/render/particle_draw.c` | Particle renderer (direct RDP batch, hot path) |
| `src/render/particle_internal.h` | Particle state shared by the two particle files |
| `src/render/atmosphere.c/h` | Fog config, sky gradient renderer, 7 atmosphere presets |
| **World** | |
| `src/math/vec3.h` | Vector math library (header-only) |
| `src/collision/collision.c/h` | Collision detection, raycasting, overlap queries (host-tested; [COLLISION.md](COLLISION.md)) |
| `src/physics/physics.c/h` | Physics simulation: gravity, impulse, bounce, ground detection (host-tested; [PHYSICS.md](PHYSICS.md)) |
| `src/scene/scene.c/h` | Scene lifecycle, background, view copies of camera and lighting, manager, transitions, soft reset ([SCENE_SYSTEM.md](SCENE_SYSTEM.md)) |
| `src/scene/scene_objects.c` | Scene objects, their colliders and physics bodies, flags, the per-frame sync (host-tested) |
| **Input** | ([INPUT.md](INPUT.md)) |
| `src/input/input.c/h` | The input core: owns libdragon's joypad module, fresh-read wait, vblank sampling, rumble, input lag |
| `src/input/pad.c/h` | `PadState`: one controller port as the engine sees it each frame (pure; host-tested) |
| `src/input/action.c/h` | Players, context stacks, remappable bindings, action state: pressed/held/released (pure; host-tested) |
| **UI and dialog** | ([UI.md](UI.md), [MENU_SYSTEM.md](MENU_SYSTEM.md), [DIALOG.md](DIALOG.md)) |
| `src/ui/text.c/h` | Fonts, `text_draw()`, `text_render_paragraph()` |
| `src/ui/menu.c/h`, `ui_input.h` | Tabbed menu model and its input (`UiInput`): scrolling, disabled items, cancel/revert (host-tested) |
| `src/ui/settings.c/h` | The game's options (Start menu tabs 0–4): one table of labels, choices and values, typed accessors, change tracking (host-tested) |
| `src/ui/menu_view.c/h`, `ui_layer.c/h`, `ui_style.c/h`, `ui_draw.c/h` | Menu drawing in a style; cached UI text; the Debug/Classic/Minimal styles; rectangles, gradients and gauges |
| `src/ui/ui_hud.c/h` | HUD panels: cached text blocks refreshed at a fixed rate |
| `src/ui/textbox.c/h` | Dialog box: pages, typewriter reveal, choices |
| `src/dialog/dialog.c/h` | Dialog runner (pure; host-tested): banks compiled from `assets/dialog/*.json` |
| **Audio** | ([AUDIO.md](AUDIO.md)) |
| `src/audio/audio.c/h` | Sound module (`snd_*`): music slots with crossfades, SFX voices, positional sound, volume ramps, mix mode and poll point |
| `src/audio/snd_mix.c/h` | Voice choice and positional gains (pure; host-tested) |
| `src/audio/sound_bank.c/h` | Sound event definitions and path mapping |
| **Scenes and tools** | |
| `src/scenes/demo_scene.c/h` | Demo scene: mesh objects, billboards, selection, menu semantics, HUD, dialog |
| `src/scenes/demo_controls.c/h` | The demo's actions, default bindings and action names (host-tested) |
| `src/scenes/demo_tour.c/h` | `make TOUR=1`: scripted screenshot tour of the demo |
| `src/scenes/benchmark_scene.c/h` | Benchmark scene: stress steps and BENCH CSV rows ([BENCHMARKS.md](BENCHMARKS.md)) |
| `src/debug/*.c/h` | Build switches, Debug tab, profiler, stats, memory, frame time, overlay pages, RDP capture, Reset Soak / Menu Sweep ([DEBUGGING.md](DEBUGGING.md), [PROFILING.md](PROFILING.md)) |

## Documentation Index

| Document | Contents |
|----------|----------|
| [ARCHITECTURE.md](ARCHITECTURE.md) | This file — system overview |
| [ENGINE.md](ENGINE.md) | Engine core: init, the frame loop, frame queue, pacing, input latency |
| [RENDERING.md](RENDERING.md) | Rendering pipeline details |
| [MESH_SYSTEM.md](MESH_SYSTEM.md) | Mesh/model abstraction |
| [TEXTURES.md](TEXTURES.md) | Texture pipeline and TMEM |
| [PARTICLES.md](PARTICLES.md) | Particle system |
| [BILLBOARDS.md](BILLBOARDS.md) | Billboards |
| [AUDIO.md](AUDIO.md) | Audio mixer and sound bank |
| [CAMERA.md](CAMERA.md) | Camera modes, math, frustum, collision |
| [COLLISION.md](COLLISION.md) | Collision detection and raycasting |
| [PHYSICS.md](PHYSICS.md) | Physics engine: gravity, bounce, impulse, timestep |
| [SCENE_SYSTEM.md](SCENE_SYSTEM.md) | Scene/world management |
| [MENU_SYSTEM.md](MENU_SYSTEM.md) | Menu overlay system |
| [UI.md](UI.md) | UI styles, cached text layers, primitives, menu view |
| [DIALOG.md](DIALOG.md) | Dialog: JSON conversations, the runner, the text box |
| [INPUT.md](INPUT.md) | Controller input handling |
| [EXTENDING.md](EXTENDING.md) | How-to recipes and the contribution stage gate |
| [DEBUGGING.md](DEBUGGING.md) | Debug tab, logs, RDP validator and capture, crashes, unit tests |
| [PROFILING.md](PROFILING.md) | Profiler, stats, memory, frame time, RDP load, CSV rows |
| [BENCHMARKS.md](BENCHMARKS.md) | Benchmark scene and measured results |
| [HARDWARE.md](HARDWARE.md) | Analogue 3D + SummerCart64 facts, RDP rules, CPU caches |
| [SETUP.md](SETUP.md) | Environment setup guide |
| [WORKFLOW.md](WORKFLOW.md) | Development workflow |
| [BLENDER_MCP.md](BLENDER_MCP.md) | Blender MCP server: meshes and sprites from Blender |
| [ROADMAP_v2.md](ROADMAP_v2.md) | Current roadmap, defect register |
| [ROADMAP.md](ROADMAP.md) | v1 roadmap (delivery record for Features 1–10) |

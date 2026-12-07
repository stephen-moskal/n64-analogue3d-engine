# N64 Dev Engine

A Nintendo 64 homebrew game engine built with [libdragon](https://github.com/DragonMinded/libdragon): rendering, scenes, input, audio, UI, physics and the tools to measure them. It is written to be built on: a game lives in its own directory, supplies its own data (options, sounds, textures, meshes, fonts) and draws through the engine without having to know the console's caches. The long-term goal is an action-RPG engine (souls-like combat, tactics-style battles) that stays general enough for other genres.

**Verified on real hardware.** Every stage of the [roadmap](docs/ROADMAP_v2.md) is measured on an Analogue 3D (through a SummerCart64) before it is committed ([BENCHMARKS.md](docs/BENCHMARKS.md)); the ares emulator is the development loop. Developed on Windows 11 and macOS.

![The shrine valley from its gate at dusk, the scene the game boots into: lit stone lanterns either side of a dirt path that leads to stairs in a stone wall and the shrine's red posts and roof beyond, pines and hills under a purple sky, the lanterns' shadows long on the grass, the HUD showing 60 FPS](docs/images/e2-gate-a3d.png)

The **shrine valley**, the scene the game boots into: a valley of 7,300 triangles made in Blender, drawn by Tiny3D on the RSP, with fog, a sky panorama, flames in the lanterns, fireflies, shadows and the relic turning under the shrine's roof on the CPU path, at 60 FPS on the console (from the gate: 4,128 triangles, 4.87 ms of CPU, 10.65 ms of RSP span). The demo builds with Tiny3D by default; `libdragon make T3D=0` builds it without, booting into the Showcase courtyard below.

**New here?** [docs/GETTING_STARTED.md](docs/GETTING_STARTED.md) builds a small game of your own on the engine and reads its source with you ([Start your own game](#start-your-own-game) below). [docs/INDEX.md](docs/INDEX.md) finds the page for a task.

**About the pictures.** Every picture on this page is the console's own 320×240 framebuffer, sent over USB by a debug ROM while it runs unattended (`tools/a3d_run.ps1`, `tools/a3d_shots.ps1`), and enlarged three times with sharp pixels (`tools/png_scale.py`). The numbers on screen are the Analogue 3D's.

## What It Does

### A scene made in Blender

Meshes are modelled in Blender, exported as JSON, checked and packed at build time and loaded from the ROM at run time (`mesh_load()`). A mesh can carry a chain of levels of detail, and each material chooses flat or smooth (Gouraud) shading, a texture, transparency. Around the scene: a 360-degree horizon panorama over the sky gradient, colour grades, fog, up to four animated point lights, and particles that play a sprite sheet.

![The showcase courtyard by day: the relic cube on a round pedestal between stone columns, an arch behind it, barrels, a crate and pines, snow-capped mountains on the horizon](docs/images/showcase-hero.png)

The **Showcase** (Start → Debug → Scene = Showcase; the scene a build without Tiny3D boots into): 22 props made in Blender around the relic cube, drawn by the CPU path at 60 FPS on the console.

| | |
|---|---|
| ![Close view of the relic cube: the red grid face set in a smooth-shaded bronze frame on the stone pedestal, columns and pines behind](docs/images/showcase-relic.png) | ![The courtyard seen through the stone arch at sunset: an orange sky with the mountain panorama, a warm colour grade over the scene](docs/images/showcase-gate-sunset.png) |
| **Smooth shading and textures**: the relic's bronze frame is lit per vertex, its faces are textured, the pedestal is flat-shaded stone | **Sky panorama and colour grade**: the Sunset preset through the gate, with its grade and the horizon band turning with the camera |
| ![The courtyard at dusk under a purple sky: two torches burn with flame sprites either side of the relic](docs/images/showcase-torches-dusk.png) | ![The relic at night: torch flames in the foreground, the relic lit from within, dark mountains against the sky](docs/images/showcase-relic-night.png) |
| **Animated sprites on particles**: the torches burn with a flame sprite sheet, each particle showing the frame of its age | **Animated point lights**: the relic's pulse, two flickering torches and an orbiting wisp light the stone at night |
| ![The courtyard from above with levels of detail tinted: distant pines and columns drawn in flat green and blue where a lower level is in use](docs/images/showcase-lod-tint.png) | ![The Start menu open over the Showcase on its Debug tab: Overlay, Profiler, RDP Check, Scene and Bench items](docs/images/showcase-menu.png) |
| **Levels of detail**: every level past the first tinted, chosen by distance over size with hysteresis | **The Start menu** over the running scene: options a scene does not apply are greyed out |

### The shrine valley: a large environment on the second render path

The game boots into its fifth scene, the **Valley** ([SHOWCASE2.md](docs/SHOWCASE2.md); Start → Debug → Scene = Valley comes back to it), in every build with Tiny3D, the demo's default: a valley of 7,300 triangles made in Blender, drawn by Tiny3D on the RSP, with the relic of the Showcase turning under the shrine's roof on the CPU path, in one frame. Each frame the scene skips the parts outside the view, picks plainer pines and lanterns far away, and draws the rest through the engine's model API ([MODELS.md](docs/MODELS.md)). Since its last art pass (E2) the time of day's fog takes the far ridge into the sky, a panorama of distant dusk ranges stands over the valley's ends, a flame flickers in every lantern near enough to see, fireflies drift by the path, the lanterns, the gate's posts and the relic cast shadows on the ground, and the shrine's roof has an underside seen from close by: each through the engine's API, each with its cost measured and a switch to leave it out ([SHOWCASE2.md](docs/SHOWCASE2.md), "The last art pass"). It can be walked and flown through on the engine's height field, it has the same Start menu and Debug tab as every scene, and every one of its thirteen measured views runs at 60 FPS on the console with 1,400 to 4,100 triangles handed to Tiny3D after culling, 1.7 to 4.9 ms of CPU and at most 12.27 ms of RSP span against the 13.3 ms the engine budgets a 60 FPS frame with ([RENDER_PATHS.md](docs/RENDER_PATHS.md#the-worked-example-measured-the-shrine-valley)). How to build a scene like it, from Blender to a measured frame, with the valley's code quoted step by step: [LARGE_SCENES.md](docs/LARGE_SCENES.md).

![The shrine's blue tiled roof from above, the valley running down to the gate between pine-covered slopes, the HUD showing 60 FPS](docs/images/valley-scene-overlook.png)

**The overlook**, the heaviest view, in a picture from before the last art pass: 3,812 triangles after culling, 12.0 ms beside the CPU then, 12.27 ms with every effect of the pass on. From the gate (the picture at the top of this page) 4,128 triangles at 60 FPS: the CPU needs 4.87 ms, the RSP and the RDP 10.65 ms.

### Baked light, and light probes for what moves through it

Scenery can carry its light in its vertex colours: `tools/blender_bake_light.py` bakes an ambient, a sky, suns and lamps with their shadows and the darkening of corners in Blender, for nothing per frame on the console, and bakes **light probes** with the same light. Whatever moves through the scenery then takes the light of the place it stands in: per object on Tiny3D (`model_light_set()`), for the whole frame on the CPU path (`light_probe_to_light()`) ([LIGHTING.md](docs/LIGHTING.md#baking-light)). [examples/lighting/](examples/lighting/) walks a figure (Tiny3D) and an orb (the CPU path) through a courtyard baked at dusk; A switches the probes off, B draws them.

| | |
|---|---|
| ![The lighting example on the console: a pale figure and a red orb beside a lamp post at dusk, lit warm pink and red by the probes in the lamp's pool](docs/images/l1-court-lamp-probes-a3d.png) | ![The same place with the probes off: the figure blue-grey and the orb dull red, lit by one plain dusk light](docs/images/l1-court-lamp-plain-a3d.png) |
| **Light probes on**: in the lamp's pool the figure (Tiny3D, its own sample) and the orb (CPU path, the frame's light from its sample) take the lamp's warm light | **Probes off**: the same two lit by one plain dusk light, as they would be anywhere in the courtyard |

*Pictures from the console (`make GAME=examples/lighting TOUR=1`): a sample costs 44 µs per mover, a light per Tiny3D object 7 to 8 µs.*

### Lighting, shadows and atmosphere

The **Legacy** scene (Start → Debug → Scene = Legacy) is the original demo, where every option of the Start menu applies: sun direction and colour, ambient, point lights, blob or projected shadows, seven atmosphere presets with fog and sky, three cameras, physics, object editing.

| | |
|---|---|
| ![The Legacy scene: textured cube, pillars, pyramid, sphere and billboard trees with projected shadows under the Clear Day sky, a pond of scrolling water and a stone path at the front left, and the debug HUD](docs/images/legacy-scene.png) | ![The Legacy scene under the Sunset preset: purple-to-orange sky, warm light on the pyramid and pillars, long shadows](docs/images/atmosphere-sunset.png) |
| **Blinn-Phong lighting and projected shadows**: the meshes' silhouettes cast by the sun onto the floor | **Atmosphere presets**: sky, fog, sun and grade change together; a game defines its own presets |
| ![The Legacy scene at night: torch flames on the pillars light the pillars and the floor tiles around them](docs/images/atmosphere-night-point-lights.png) | ![A dialog text box over the scene with a speaker name plate and typewriter text](docs/images/dialog-box.png) |
| **Point lights** with torch particles and a floor lit tile by tile | **Dialog**: conversations written in JSON, typewriter reveal, pages, choices, events |

Shadows can be **blended**: a shadow pass that darkens the ground it falls on instead of replacing it, with soft-rimmed blobs, an opt-in per scene ([LIGHTING.md](docs/LIGHTING.md), "Blended shadows"). The valley shows it with `make VALLEY_SHADOW=5` (D-Right steps through six styles):

![A stone lantern's shadow on the valley's path, on the console, three times: a blue-black slab, then see-through with its overlapping pieces darker, then one even see-through shadow](docs/images/sh1-lantern-shadows-a3d.png)

*Hard (the default), blended, and blended with the lantern's pieces projected one by one.*

A long projected shadow now stays whole **beside and under the camera** (`shadow_draw_projected_auto()`: the fast projection drops a triangle with a corner behind the eye, the new call clips it), and a blended shadow can **fade in by distance** instead of appearing at its range (`SHADOW_BLEND_FADED()`, `shadow_pass_fade()`); both are opt-in ([LIGHTING.md](docs/LIGHTING.md), "Long shadows beside the camera", "Fade by distance"). In a `make VALLEY_SHADOW=<n>` build D-Left steps the two fixes:

![The ground beside the valley's gate post at sunset, on the console, three times: the post's long shadow missing, then drawn whole and black, then whole and see-through](docs/images/sh2-post-shadow-a3d.png)

*The gate post's shadow beside the camera: dropped, clipped (hard), clipped and blended.*

### Materials: smooth shading, glass, decals, moving and mipmapped textures

| | |
|---|---|
| ![Benchmark step: 64 red spheres with flat shading, each facet one colour](docs/images/shade-flat.png) | ![The same 64 spheres with smooth shading: round, with highlights](docs/images/shade-smooth.png) |
| **Flat**: one colour per face group or triangle, the cheapest path | **Smooth**: lit per vertex and interpolated by the RDP, chosen per material |
| ![Benchmark step: glass boxes in four colours among crates, pines and spheres seen through them](docs/images/alpha-glass.png) | ![Benchmark step: stone pillars with coloured glass panes from a Blender mesh between them](docs/images/alpha-glass-panes.png) |
| **Transparency**: translucent materials, drawn back to front after the opaque objects | **A translucent mesh from Blender** (glass panes) between opaque pillars; a decal material lies on a surface drawn before it, as projected shadows can on the floor |
| ![Benchmark step: a field of woven ground texture seen at a low angle; the far part breaks into a moiré pattern](docs/images/material-ground-no-mipmaps.png) | ![The same field with mipmaps: the far part is even](docs/images/material-ground-mipmaps.png) |
| **Without mipmaps** a texture that runs into the distance shimmers | **With mipmaps** (one option of the material) the far ground is calm: half the pixel-to-pixel contrast, for 0.7 ms more RDP time over a full screen |

**Material effects** ([RENDERING.md](docs/RENDERING.md#material-effects-phase-3-s11b)): a texture can repeat and scroll with no reload (the Legacy scene's pond: two layers of water sliding over each other, a detail texture multiplied over the base) and draw its mip levels where it runs into the distance (the stone path beside it), each per material, from C or a mesh file.

**Texel formats and palettes** ([TEXTURES.md](docs/TEXTURES.md#formats)): a texture takes any of nine of the RDP's ten formats, chosen per asset (RGBA16, RGBA32, CI4, CI8, and the greyscale I4, I8, IA4, IA8, IA16 that a material's colour tints), and costs its upload once a frame whatever its format; a CI4 or CI8 texture's palette can be swapped, cycled, tinted or written entry by entry while the game runs (team colours, flowing water, a damage flash), 9 to 20 µs per written CI4 palette on the console; a mesh material can play a sheet's frames as a flipbook ([RENDERING.md](docs/RENDERING.md#flipbooks-phase-4-x1)).

### Animated sprites

Sprite sheets are described in JSON (clips, frame times, events) and played by a small deterministic player. A billboard shows a player's frame; an emitter's particles each show the frame of their age.

| | |
|---|---|
| ![Benchmark step: rows of animated billboards from four sprite sheets: blue crystals, flames, sparkles and numbered tiles](docs/images/sprites-billboards.png) | ![Benchmark step: four emitters of large textured particles, each a flame frame](docs/images/sprites-particles.png) |
| **64 animated billboards of four sheets**: four texture uploads a frame, and each billboard costs what a static one costs (85–108 µs) | **Textured particles**: 23 µs each against 14 µs for a flat one, tinted and faded like flat particles |

### Terrain: ground with a shape

A height field made from a Blender scene's ground (a ray cast down at every grid point) and loaded from the ROM: physics bodies rest on it, the camera's collision keeps out of it, and the engine's walker climbs what it may, refuses what is too steep and slides along posts and walls standing on it ([TERRAIN.md](docs/TERRAIN.md)). The shrine valley walks on one; the terrain example (`make GAME=examples/terrain`) shows a ball rolling into a bowl and a walker at a ridge, and checks itself unattended with `TOUR=1`.

| |
|---|
| ![The terrain example on the console: the field's grid drawn around the walker, green where it may walk and red up a ridge too steep for it, white normals, two posts marked in yellow](docs/images/terrain-example-grid-a3d.png) |
| **The field's debug drawing** (the console): green edges walkable, red too steep, normals in white, the posts in yellow; the walker has slid along the ridge's foot |

### Menus and text

| | |
|---|---|
| ![The Start menu's Settings tab in the Debug style over the Legacy scene, cursor on the Latency option](docs/images/menu-settings.png) | ![The Lighting tab in the Classic style: a blue panel with Sun Dir, Sun Color, Brightness, Ambient, Shadows and Shading options](docs/images/menu-classic-lighting.png) |
| **A Start menu from a table**: a game lists its options once (label, choices, values); live apply, cancel and revert, remappable controls | **UI styles**: Debug, Classic and Minimal restyle the menu, HUD and text box live |

### Tools for the developer

| | |
|---|---|
| ![Profiler overlay page: CPU time per engine stage in milliseconds with budget bars](docs/images/overlay-profiler.png) | ![Frame-time overlay page: FPS, 1 % low, presented frames, input lag and a loop-time histogram](docs/images/overlay-frame-time.png) |
| **Profiler page**: per-stage CPU time against the 16.7 ms budget | **Frame page**: what reached the screen, late frames, measured input lag |
| ![Input overlay page: four controller ports with live buttons and sticks, read timing, each player's context stack](docs/images/overlay-input.png) | ![Benchmark step: 64 flat-shaded pillars in a grid, the step label at the bottom](docs/images/benchmark-objects.png) |
| **Input page**: four ports live, controller-read timing, each player's action contexts | **Benchmark scene**: 26 kinds of measured stress steps and All, CSV rows over USB, compared between builds by a script |
| ![Mesh viewer showing the stone arch from Blender with its vertex, triangle and group counts, load time, heap, geometry block and draw time](docs/images/viewer-arch.png) | ![Mesh viewer showing the relic cube: a textured face in a smooth bronze frame, with its counts and costs](docs/images/viewer-relic.png) |
| **Mesh viewer**: look at a mesh before it goes into a scene: counts, load time, heap, cache placement, draw time | **Every runtime mesh in the ROM**, with its textures resolved by the engine |

Also: **the three clocks of a frame**: CPU work from the profiler, the RDP's busy time from its counters, and the RSP's time per frame from the engine's own RSP span (a syncpoint before and after each frame's commands, timed in an SP interrupt; debug builds, `engine_rsp_span()` for a game), with Bench = T3D putting the CPU path and Tiny3D side by side on all three ([RENDER_PATHS.md](docs/RENDER_PATHS.md#3-budgeting-a-frame-on-three-clocks)); a Debug tab a game adds its own scenes and items to; unattended console runs that restart the console into each uploaded ROM and send its log and pictures back; an RDP validator, single-frame RDP captures and golden hashes that prove a change left the triangles alone; Reset Soak (heap after ten scene resets) and Menu Sweep (every option applied once); 13,228 host unit checks; CI that builds both ROMs, the five example games (minimal, terrain, t3d, lighting, materials) and the demo with and without Tiny3D, fails on a warning, enforces ROM and RAM budgets, checks the cache layout of the render path and that no engine directory depends on game code.

## Start Your Own Game

A game is a directory: its own `main.c`, scenes and `assets/`, built against the engine with `make GAME=<dir>` into its own ROM. The demo's scenes, assets, menu and sounds are not in it. [examples/minimal/](examples/minimal/) is such a game in about 170 lines of C, built by CI on every change:

![The minimal example game on the console: a pyramid and four pillars casting shadows on the checkered floor, with the line "A: stop  Start: menu"](docs/images/minimal-game.png)

```c examples/minimal/minimal_scene.c
static void minimal_init(Scene *scene) {
    mesh_defs_init();                   // the built-in shapes: pillar, platform, pyramid, sphere
    pyramid = scene_add_object(scene, &SCENE_OBJECT(
        .position = {0.0f, FLOOR_Y + 80.0f, 0.0f}, .scale = {60.0f, 80.0f, 60.0f},
        .mesh = mesh_defs_get_pyramid(), .flags = SCENE_OBJ_CASTS_SHADOW));
    for (int i = 0; i < PILLARS; i++) {
        float x = (i - (PILLARS - 1) * 0.5f) * PILLAR_GAP;
        scene_add_object(scene, &SCENE_OBJECT(
            .position = {x, FLOOR_Y + 100.0f, -200.0f}, .scale = {25.0f, 100.0f, 25.0f},
            .mesh = mesh_defs_get_pillar(), .flags = SCENE_OBJ_CASTS_SHADOW));
    }
    scene->lighting.shadow.mode = SHADOW_PROJECTED;   // the meshes' silhouettes, cast by the sun
    floor_shadow_decal(&scene->lighting);             // lying on the floor
    spinning = true;

    action_context_init(&controls, "Minimal", 0, CTX_CONSUME, bindings, ARRAY_LEN(bindings));
    action_push_context(0, &controls);  // player 1's buttons while the scene runs
    menu_driver_begin(NULL, 0);         // the Start menu: every option applies here
}
```

```c examples/minimal/minimal_scene.c
static void minimal_draw(Scene *scene) {
    floor_draw(scene_view_camera(), scene_view_light());   // the scene's objects draw after this
    scene_draw_shadows(scene);                             // on the floor, under the objects
}
```

That is the whole of its setup and its drawing: the engine draws scene objects that have a mesh, casts the shadows of those that carry the flag, and owns the cache-pinned loops, so the game writes none. On the console it runs at 60 FPS with 2.8 ms of CPU a frame, in a 400 KB release ROM.

```powershell
libdragon make GAME=examples/minimal     # -> minimal-debug.z64
```

What a game supplies, and what it gets for it:

| The game supplies | The engine does |
|---|---|
| `engine_init_ex(&ENGINE_CONFIG(...))` | Brings the hardware up with or without audio, with the fonts you choose, your title, your boot display mode |
| Scenes with `on_init` / `on_update` / `on_draw` | Runs the frame loop, steps physics, draws objects and shadows, resets engine state between scenes |
| A table of options, a sound bank, textures, meshes, sprite sheets, dialog, fonts, atmosphere presets | Builds the Start menu from the table, plays the bank, loads and binds textures, draws the rest |
| Action bindings per player | Reads four controllers at the lowest-latency point of the frame and measures the lag |
| Nothing for speed | Pins the render path in the CPU caches and checks the layout in CI, for the game's ROM too |

[docs/GETTING_STARTED.md](docs/GETTING_STARTED.md) walks through the example and starts your game from a copy; [docs/EXTENDING.md](docs/EXTENDING.md) has a recipe for each thing you will add; [docs/CONFIG.md](docs/CONFIG.md) lists every limit and option and whether it is safe to change.

## Two Render Paths

The engine draws 3-D geometry in two ways. The **CPU path** (`src/render/`) transforms and lights each vertex on the console's CPU and hands the triangles to the RDP; it draws everything above, in every build. **[Tiny3D](https://github.com/HailToDodongo/tiny3d)**, a second and optional path, does transform, lighting and triangle setup on the RSP, so the CPU only names an object's matrix and replays its recorded commands. On the console, 64 pillars cost 14.6 ms of CPU on the CPU path and 2.0 ms on Tiny3D, both at 60 FPS with the RDP equally busy: with Tiny3D the RDP's fill rate becomes the limit, not the CPU ([BENCHMARKS.md](docs/BENCHMARKS.md), "Phase 4 · T0").

A game switches Tiny3D on at build time, and one scene may draw with both paths in one frame. A game that leaves it off is built exactly as before, and one that switches it on but never calls it links none of it. The demo has it on by default (its `game.mk` says `GAME_T3D_DEFAULT := 1`) and boots into the valley; `T3D=0` builds it with the CPU path alone, as it was before, booting into the Showcase. [docs/RENDER_PATHS.md](docs/RENDER_PATHS.md) compares the two paths and shows how to draw with Tiny3D; [examples/t3d/](examples/t3d/) is a game that does, a cube drawn by Tiny3D beside a pillar drawn by the CPU path, and a lantern modelled in Blender and drawn by Tiny3D:

```powershell
git submodule update --init external/tiny3d   # Tiny3D, if the clone was made without --recurse-submodules
libdragon make GAME=examples/t3d              # -> t3d-debug.z64: the example (GAME_T3D := 1 in its game.mk)
libdragon make                                # -> engine-debug.z64: the demo, with Tiny3D: boots into the valley
libdragon make T3D=0                          # -> engine-debug-plain.z64: the demo without Tiny3D (no valley), boots into the Showcase
libdragon make VALLEY=1                       # -> engine-debug-valley.z64: boots into the valley, measures its views, then switches through the scenes
libdragon make GAME=examples/minimal T3D=1    # -> minimal-debug-t3d.z64: a game whose default is off, with Tiny3D switched on
```

![The Tiny3D example on the console: a stone lantern modelled in Blender and a shaded cube, both drawn by Tiny3D, beside a pillar drawn by the CPU path, over the engine's checkered floor](docs/images/t3d-example.png)

*`examples/t3d` on the Analogue 3D: the lantern (Blender + Fast64 → glTF → the build) and the cube are drawn by Tiny3D on the RSP, the pillar and the floor by the CPU path, in one frame and one Z-buffer.*

**Models from Blender** (T3): a model made with [Fast64](https://github.com/Fast-64/fast64) materials is exported as a `.glb` into the game's assets (`tools/blender_model_export.py`, from the template `assets/blender/model_template.py`), and the build checks it (`tools/model_check.py`: every mistake that would crash or misdraw on the console, with the Blender setting to change, and a budget per game) and turns it into a Tiny3D model, `rom:/models/<name>.t3dm`, without Blender ([docs/ASSET_PIPELINE.md](docs/ASSET_PIPELINE.md), [docs/BLENDER_SETUP.md](docs/BLENDER_SETUP.md)).

**Models in a scene** (T4): `model_load()` loads a model with its textures and fails safely (a missing or stale file, or a texture the ROM lacks: an empty model and a log line, not an assert), `model_draw()` draws it in a Tiny3D pass with the scene's camera, sun, point lights and fog bridged, its translucent parts apart, by part for a game's own culling, with scrolling textures, or as a scene object ([docs/MODELS.md](docs/MODELS.md); verified on the console 2026-12-05). **Many and large models** (T5a): a large model drawn through a scenery is culled part by part and switches its `_lod1` .. `_lod3` twins object by object, with hysteresis, in one draw a frame (the Valley is drawn this way); an instance table draws many copies of models or LOD chains of models, culled, with levels of detail, grouped by model so each material is set once, static ones with matrices of their own and moving ones from the ring in one call ([docs/MODELS.md](docs/MODELS.md) sections 12 to 14). **Shadows and colliders** (T5b): a model casts a blob from its box or the projected shape of a proxy, a low-polygon runtime mesh in its units, through the CPU path's shadow pass, on the floor or in the slope of a height field; its parts become boxes or spheres of the collision world, by name prefix, and parts that exist only as colliders are never drawn ([docs/MODELS.md](docs/MODELS.md) sections 15 to 17; on the console a grounded blob costs 76 µs per model, a projected proxy 11 µs per drawn shadow triangle).

![A lantern's blob shadow lying in a slope, and lanterns casting on the floor, on the console](docs/images/t5b-shadow-blob-a3d.png)

**Every material class** (M1): beyond one texture, a Tiny3D model's materials can take two textures (a detail texture, grass blended into dirt by the vertex alpha or colour), mip levels, an environment map, decals, cut-outs, translucent and additive blends, cel shading, outlines and a tint per draw: authored in Fast64 where it can say them, set in code where it cannot (`model_set_material()`, `model_draw_outline()`), checked by the build, and each one's look and cost measured by the example `examples/materials`, whose tour pictures every class and measures a screen of each on the frame's three clocks ([docs/MATERIALS.md](docs/MATERIALS.md)). On the console a screen of a class costs the RDP 1.47 ms (cut-out), 1.86 (one cycle), 2.44 (blended), 2.60 (two cycles) or 3.19 ms (translucent in the fog): seven screens of plain surfaces fill a 60 FPS frame, fourteen a 30 FPS one.

Phase 4 built this out stage by stage ([ROADMAP_v2.md §8](docs/ROADMAP_v2.md)), each stage verified on the console: the build switch and the engine module `src/model/` (T1), a cost table measured on three clocks (T2), models from Blender through Fast64 and glTF (T3), the model API (T4), many and large models (T5a: scenery, instance tables, LOD chains), baked light and light probes (L1), every material class (M1), texture formats and palettes (X1), terrain (H1), shadows and colliders from models (T5b), the valley as the demo's default (V1) and its last art pass (E2). [docs/RENDER_PATHS.md](docs/RENDER_PATHS.md) chooses a path by kind of object, budgets a frame with the valley as the example, and lists what the phase leaves for later with the rule until then. Tiny3D is by Max Bebök, under the MIT licence, and comes in as the git submodule `external/tiny3d`, pinned by commit and built from it in the build container (`tools/t3d_build.sh`).

## Measured on the Console

Analogue 3D, 3Dos 1.7.0 with the Unleashed+ overclock (the project's benchmark reference), debug builds: the CPU path's rows 2026-12-04, Tiny3D's pillars 2026-12-05 (Phase 4 T2), the valley's and the material classes' 2026-12-06. Sources and method: [BENCHMARKS.md](docs/BENCHMARKS.md).

| | |
|---|---|
| 64 flat-shaded pillars (about 1,000 triangles drawn) | 14.7 ms of CPU on the CPU path, 60 FPS |
| The same 64 pillars on Tiny3D | 2.0 ms of CPU, 60 FPS ("Phase 4 · T2") |
| 32 pillars | 7.9 ms |
| A drawn triangle | about 9 µs flat, 13.5–19 µs smooth |
| The Showcase, ten views | 8.0–11.1 ms, 60 FPS in every view |
| The shrine valley, thirteen views, every effect on | 1.7–4.9 ms of CPU, 5.7–12.3 ms of RSP span, 60 FPS in every view ("Phase 4 · E2") |
| An animated billboard / a static one | 85–108 µs / 89–92 µs |
| A particle, flat / textured | 14 µs / 23 µs |
| A screen of a Tiny3D material class (RDP) | 1.47 ms (cut-out) to 3.19 ms (translucent in the fog) ("Phase 4 · X1, M1 and H1") |
| Controller read to screen | 2 vblanks by default in a light scene, 1 with low-latency pacing |
| The minimal example game (five objects with projected shadows) | 2.8 ms |
| ROM, release | the demo 976 KB with Tiny3D, 704 KB without (`T3D=0`) (budget 4 MB); static RAM 988 KB / 868 KB (budget 1 MB) (`tools/rom_budget.py` in CI, the tree after E2) |

## Engine Subsystems

| Subsystem | Description | Docs |
|-----------|-------------|------|
| **Engine core** | Hardware bring-up configured by the game (`EngineConfig`: audio, fonts, title, boot display) and the frame loop; each frame recorded into a queue and handed to the RSP whole; frame pacing (throughput or low latency), 30/60 FPS cap, presented-frame and input-lag tracking | [ENGINE.md](docs/ENGINE.md) |
| **Display options** | VI filter (Off, Bilinear, AA, AA+Dedither) and gamma (Off, On, On+Dither), changed at run time at a frame boundary; 320×240, 16-bit, triple-buffered | [DISPLAY.md](docs/DISPLAY.md) |
| **Rendering** | Software 3D transforms (a vertex cache: each visible face group's vertices transformed once) + hardware RDP rasterization, Z-buffer; flat or smooth (Gouraud) shading, transparency and decals per material; material effects (repeating and scrolling textures, a detail texture multiplied over the base, mipmaps, flipbooks); the per-object draw loops owned by the engine (scene objects, instance tables); render hot path pinned in the I- and D-caches | [RENDERING.md](docs/RENDERING.md), [HARDWARE.md](docs/HARDWARE.md) |
| **Tiny3D (optional)** | A second render path, switched on per game at build time (`make T3D=1` / `T3D=0`, `GAME_T3D_DEFAULT := 1` (the demo's default), `GAME_T3D := 1`): Tiny3D's transform and lighting on the RSP, drawn in the same frame as the CPU path; the engine module `src/model/` runs its pass (camera, sun, point lights, fog, RDP mode, TMEM) and hands out per-frame matrices; linked last, so the CPU path's pinned layout stays put; models from Blender (Fast64 → `.glb` → `.t3dm`) checked and built by `make`, with a budget per game, and loaded, drawn and freed through the model API (by part, translucent parts apart, scrolling textures, scene objects), large models culled by part with levels of detail (scenery) and many copies drawn from instance tables; shadows from a model's box or a proxy mesh and colliders from its parts; every material class (two textures, vertex-alpha and vertex-colour blends, mip levels, environment maps, decals, additive, cel shading, outlines, tints) | [RENDER_PATHS.md](docs/RENDER_PATHS.md), [ASSET_PIPELINE.md](docs/ASSET_PIPELINE.md), [MODELS.md](docs/MODELS.md), [MATERIALS.md](docs/MATERIALS.md) |
| **Mesh System** | Mesh builder, shape library (cube, pillar, platform, pyramid, sphere), runtime meshes loaded from the ROM (`mesh_load()`: exported from Blender as JSON, built into MSH1 files at build time), geometry placed at fixed D-cache colours | [MESH_SYSTEM.md](docs/MESH_SYSTEM.md), [BLENDER_MCP.md](docs/BLENDER_MCP.md) |
| **Levels of detail** | Chains of up to four meshes per object, chosen by distance over size with hysteresis, in the scene's update | [LOD.md](docs/LOD.md) |
| **Camera** | Orbital/fixed/follow camera, perspective projection, collision, frustum culling | [CAMERA.md](docs/CAMERA.md) |
| **Textures** | Sprite slots with per-scene loading; nine of the RDP's ten texel formats per asset, all but YUV16 (RGBA16, RGBA32, CI4, CI8, and the greyscale I4, I8, IA4, IA8, IA16 that the material's or sprite's colour tints), mip levels on request; a TMEM owner that loads a texture only when it is not already in TMEM, with mip chains, RGBA32 and a base and detail texture resident together; palette operations on CI4 and CI8 textures (swap, cycle on the effect clock, tint, one entry), on the CPU path and on Tiny3D's sprites; flipbooks on mesh materials | [TEXTURES.md](docs/TEXTURES.md) |
| **Lighting** | Blinn-Phong with a configurable sun, ambient and up to 4 point lights, lit once per face group or per vertex for smooth materials | [LIGHTING.md](docs/LIGHTING.md) |
| **Baked light and light probes** | Light baked into Tiny3D scenery in Blender (`tools/blender_bake_light.py`: suns, lamps, shadows, occlusion), and light probes baked with it that light what moves: per object on Tiny3D, the frame's light on the CPU path | [LIGHTING.md](docs/LIGHTING.md#baking-light) |
| **Animated lights** | Flicker, pulse, orbit and path animations for point lights, frame-rate independent | [LIGHT_ANIM.md](docs/LIGHT_ANIM.md) |
| **Shadows and floor** | Blob shadows and projected shadow silhouettes on the floor plane, and on other ground (a blob in a height field's slope, the ground found in the collision world); shadows of Tiny3D models from their boxes or proxy meshes; a checkered floor grid lit and fogged per tile | [LIGHTING.md](docs/LIGHTING.md), [MODELS.md](docs/MODELS.md#15-shadows-of-models) |
| **Atmosphere** | Fog (hardware for meshes, CPU for the floor and particles), sky gradients, 7 presets with linked lighting | [LIGHTING.md](docs/LIGHTING.md), [SKY.md](docs/SKY.md) |
| **Sky panorama and post-effects** | A 360-degree 1280×64 CI4 horizon band over the gradient, turned with the camera and faded by fog and light; colour grades and the scene fade as one full-screen blended pass | [SKY.md](docs/SKY.md) |
| **Billboards** | Camera-facing textured quads (spherical and cylindrical modes), static or showing an animated sprite sheet's frames | [BILLBOARDS.md](docs/BILLBOARDS.md) |
| **Particles** | Emitter-based system with pool allocation, additive and alpha blending (fire, smoke), flat or each particle a frame of a sprite sheet by its age, direct RDP batch renderer | [PARTICLES.md](docs/PARTICLES.md) |
| **Sprite animation** | Sprite sheets from JSON, a deterministic player (loop, once, ping-pong, events), drawn on billboards and particles through the TMEM owner (a sheet whole, or a frame at a time when it is larger than TMEM) | [SPRITE_ANIM.md](docs/SPRITE_ANIM.md) |
| **Physics** | Semi-fixed timestep, gravity, bounce, impulse, ground detection, resting contact, kinematic bodies | [PHYSICS.md](docs/PHYSICS.md) |
| **Audio** | Crossfading music, 8 prioritised SFX voices, positional sound, master/music/SFX volumes | [AUDIO.md](docs/AUDIO.md) |
| **Collision** | Sphere and AABB colliders, raycasting, layers, camera pushout; colliders from a Tiny3D model's parts (by name prefix, parts that are never drawn) | [COLLISION.md](docs/COLLISION.md), [MODELS.md](docs/MODELS.md#16-colliders-from-a-models-parts) |
| **Terrain** | Height fields made from a Blender scene's ground (a ray cast down per grid point) and loaded from the ROM: height, normal and slope under a point, exact rays on the bilinear surface, holes, posts and walls standing on it (past the 64 colliders), a collider kind physics bodies rest on and the camera keeps out of; a walker that climbs what it may and slides along what it may not; Bench = Terrain | [TERRAIN.md](docs/TERRAIN.md) |
| **Scene** | Objects that own their collider and physics body, flags, update/draw callbacks (or a mesh the engine draws), transitions, soft reset; engine state (fog, sky, grade, panorama, floor colours ...) reset for each scene unless it inherits it | [SCENE_SYSTEM.md](docs/SCENE_SYSTEM.md) |
| **Input & Actions** | 4 players on any port; layered action contexts (consume, modal); buttons, chords, stick directions and analog axes with deadzones and curves; repeat, held time, rumble, hot-plug; input read at the lowest-latency point of the frame and measured | [INPUT.md](docs/INPUT.md) |
| **UI** | Three styles, cached text layers, HUD panels, tabbed menu (model + view), text box; the Start-menu driver every menu scene uses (`src/ui/menu_driver.c`: the game passes its menu and its sounds) | [UI.md](docs/UI.md), [MENU_SYSTEM.md](docs/MENU_SYSTEM.md) |
| **Settings** | Options from a game's own table: choices and values side by side, typed accessors, change tracking, remappable controls; the engine's own options (frame rate, latency, display, volumes) in one call (the demo's table is `src/scenes/game_settings.c`) | [MENU_SYSTEM.md](docs/MENU_SYSTEM.md) |
| **Dialog** | Conversations in JSON compiled at build time; events, conditions, variables, choices | [DIALOG.md](docs/DIALOG.md) |
| **Developer tools** | Debug menu tab; overlay pages (stats, profiler, memory, frame time, RSP/RDP, input); CSV export over USB; RDP validator and capture; crash test; Reset Soak and Menu Sweep; benchmark scene (24 kinds + All); mesh viewer; screenshot tour; remote restart and pictures from the console (SC64, debug ROMs); host unit tests; CI with ROM/RAM budgets and cache-layout checks | [DEBUGGING.md](docs/DEBUGGING.md), [PROFILING.md](docs/PROFILING.md), [BENCHMARKS.md](docs/BENCHMARKS.md), [VIEWER.md](docs/VIEWER.md) |

## The Scenes in the ROM

The ROM holds five scenes, four in a build without Tiny3D (`make T3D=0`: no Valley); Start → Debug → **Scene** switches between them (Showcase / Benchmark / Viewer / Legacy / Valley). The game boots into the valley, or into the Showcase in a build without Tiny3D. The Showcase, the Legacy scene, the viewer and the valley offer the Start menu; the benchmark has none and comes back to the scene the game boots into when it ends.

- **Showcase** ([SHOWCASE.md](docs/SHOWCASE.md)), the scene a build without Tiny3D boots into: a shrine courtyard of 22 props made in Blender, with levels of detail, smooth-shaded stone and bronze, the relic cube turning over its pedestal, four times of day (Day, Sunset, Dusk, Night), each an atmosphere preset with its colour grade from Sunset on, four animated point lights, torch flames from an animated sprite sheet and sparkles, the sky panorama, ten named views and a measured auto tour. 60 FPS on the console in every view, 8.0–11.1 ms of CPU.
- **Valley** ([SHOWCASE2.md](docs/SHOWCASE2.md), builds with Tiny3D: the default), the scene the game boots into: the shrine valley, a large environment drawn by Tiny3D with the relic on the CPU path. The stick walks and turns, C-Left / C-Right sidestep, C-Up / C-Down look, Z runs, A changes between walking and flying (L / R: down and up), B shows its thirteen views in turn. Environ → Preset is its time of day (with its fog); Environ → Fog and Panorama, Lighting → Shadows and Shadow Dark apply here too; Environ → Valley Light, Anti-Alias and Dither are its own options.
- **Legacy** (the original demo, `src/scenes/demo_scene.c`): the scene where every option of the Start menu applies.
  - Textured rotating cube, pillars, pyramid, platform, a sphere and four boulders with levels of detail, billboard trees, a spinning crystal (an animated billboard) whose glint plays on its events, a pond whose two layers of water scroll over each other and a mipmapped stone path running into the distance (Environ → Water FX)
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
- **Benchmark** ([BENCHMARKS.md](docs/BENCHMARKS.md#benchmark-scene-p18)): 23 kinds of measured stress steps (objects, particles, lights, textures, shadows, fill rate, overload, layout, audio, UI, latency, mesh, RSP, assets, sky, LOD, shade, display, anim, TMEM, alpha, sprites, material) plus All, which runs the empty scene and the first six kinds as 28 steps; Debug → Bench picks the kind (three measurement-only kinds, layout, RSP and display, run from a boot-benchmark ROM). Three more exist only in a boot ROM built for them: T3D (the CPU path against Tiny3D on three clocks, `make BENCH=1 BENCH_KIND=T3D`), Formats (texel formats and palettes) and Terrain (height-field queries and the walker). CSV rows over USB.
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
# Windows only: set core.autocrlf=false / core.eol=lf in the repo, libdragon/ and
# external/tiny3d/, then re-checkout the working trees (SETUP.md step 6)

libdragon init                       # first time: create the container and build libdragon into it
libdragon make                       # -> engine-debug.z64 (debug build: logs, asserts, profiler), with Tiny3D: boots into the valley
libdragon make T3D=0                 # -> engine-debug-plain.z64: the demo without Tiny3D (no submodule needed), boots into the Showcase
libdragon make BUILD=release         # -> engine.z64 (debug code compiled out)
libdragon make BENCH=1               # -> engine-debug-bench.z64: boots straight into the benchmark
libdragon make BENCH=1 BENCH_KIND=T3D         # -> engine-debug-bench.z64: the CPU path against Tiny3D on three clocks
libdragon make BENCH=1 BENCH_KIND=FORMATS      # every texel format, flipbooks and palette operations (docs/TEXTURES.md)
libdragon make SHOWCASE=1            # -> engine-debug-showcase.z64: the Showcase's measured tour at boot
libdragon make TOUR=1                # -> engine-debug-tour.z64: the scripted screenshot tour (ends in the valley; T3D=0: -tour-plain)
libdragon make VALLEY=1              # -> engine-debug-valley.z64: the valley's measured views at boot, then the scene-switch soak
libdragon make VALLEY=1 VALLEY_FX=0  # ... with none of its effects (fog, panorama, flames, fireflies, shadows, roof underside: a bit mask)
libdragon make GAME=examples/minimal # -> minimal-debug.z64: the minimal example game (docs/GETTING_STARTED.md)
libdragon make GAME=examples/t3d     # -> t3d-debug.z64: the Tiny3D example (docs/RENDER_PATHS.md)
libdragon make GAME=examples/lighting   # -> lighting-debug.z64: baked light and light probes (docs/LIGHTING.md)
libdragon make GAME=examples/materials TOUR=1   # -> materials-debug-tour.z64: every Tiny3D material class pictured and measured (docs/MATERIALS.md)
libdragon make GAME=examples/terrain # -> terrain-debug.z64: the terrain example (docs/TERRAIN.md); TOUR=1 checks itself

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
│   ├── main.c                 # The demo game: Start menu, scene manager, scene switches; boots into the valley (T3D=0: the Showcase)
│   ├── engine/                # engine.c/h (init, frame loop, frame queue, pacing, display options), display_opts,
│   │                          # engine_setup (EngineConfig), engine_options, engine_config.h, frame_queue.h,
│   │                          # frame_rate.h, instance_table (pinned per-object draw table),
│   │                          # util.h, hot.h + hot_text.ld / hot_data.ld + engine_ld.awk (cache placement), layout_pad.c
│   ├── math/vec3.h            # 3D vector math
│   ├── model/                 # The Tiny3D module (builds with Tiny3D on only): the pass, per-frame matrices, models, the wrapper header
│   ├── render/                # camera; mesh (mesh_build builder, mesh draw + vertex cache), mesh_load (runtime meshes),
│   │                          # mesh_textures (their textures), mesh_lod (levels of detail), mesh_defs, cube;
│   │                          # instance (the engine's per-object draw loops), draw_order; lighting, light_anim,
│   │                          # shadow, floor; atmosphere + atmosphere_preset (fog, sky gradient, presets),
│   │                          # skybox + sky_band (panorama), postfx + postfx_grade; texture + tmem (slots, the TMEM
│   │                          # owner) + texture_fx / material_fx (material effects: scroll, detail, mip levels)
│   │                          # billboard; particle + particle_draw; anim_sprite (sprite-sheet player), anim_texture (a sheet with its image)
│   ├── input/                 # pad (controller state per port), action (players, contexts, bindings), input (the core)
│   ├── collision/             # Sphere/AABB colliders, raycasting, layers; height fields and the walker (terrain)
│   ├── physics/               # Bodies: gravity, bounce, impulse, ground detection
│   ├── scene/                 # Scene lifecycle, manager, transitions, soft reset; scene_objects.c; scene_reset.c
│   │                          # (the engine state every scene starts from)
│   ├── scenes/                # The demo game's scenes:
│   │   ├── showcase_scene.c/h, showcase_view.c/h      # the Showcase and its pure logic
│   │   ├── valley_scene.c/h                           # the Valley (Tiny3D builds): a large model culled by part, a camera walking on a height field
│   │   ├── valley_fx.c/h, valley_calc.h               #   its effects on the CPU path (panorama, flames, fireflies, shadows) and their arithmetic
│   │   ├── demo_scene.c/h + demo_controls, demo_lod,  # the Legacy scene, its controls, LOD, animated lights,
│   │   │   demo_light_anim, demo_sky, demo_water,     #   sky options, the pond and path (material effects),
│   │   │   demo_tour                                  #   and the screenshot tour (make TOUR=1)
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
├── examples/t3d/              # The Tiny3D example game: both render paths in one scene (make GAME=examples/t3d)
├── examples/lighting/         # The lighting example game: a baked courtyard, movers lit by light probes (make GAME=examples/lighting)
├── examples/materials/        # Every Tiny3D material class in a gallery, measured by its tour (make GAME=examples/materials)
├── examples/terrain/          # The terrain example game: a field from Blender, a rolling ball, a walker (make GAME=examples/terrain)
├── external/tiny3d/           # Tiny3D submodule (MIT, pinned by commit), built by tools/t3d_build.sh
├── tests/host/                # Host unit tests + libdragon shim (make -C tests/host run)
├── tools/                     # ci_build.sh, wt.sh (worktrees); mesh_build.py, anim_build.py, dialog_build.py,
│                              # blender_mesh_export.py; bench_compare.py, bench_slots.py, bench_split.py;
│                              # hot_text.py, hot_data.py, hot_game.py (the demo's part), hot_map.py, stack_map.py,
│                              # rom_budget.py, check_boundary.sh, check_rdp_sync.sh, doc_snippets.py, linkcheck.py;
│                              # ares_run.ps1, a3d_run.ps1, a3d_shots.ps1, png_scale.py, usb_capture.ps1, ...
├── assets/                    # The demo's source PNGs (+ .mksprite flags), WAVs, dialog JSON, meshes/ (mesh JSON),
│                              # anim/ (sprite-sheet JSON), blender/ (.blend sources); fonts/: the engine's UI fonts,
│                              # in every game's ROM; converted at build time
├── filesystem/                # Generated outputs (git-ignored), bundled into the ROM
├── libdragon/                 # libdragon submodule (preview branch, pinned)
├── docs/                      # Engine documentation (list below)
│   ├── benchmarks/            # Committed benchmark captures (CSV)
│   └── images/                # Screenshots: console framebuffer pictures, enlarged 3x (tools/png_scale.py)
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
- **Textures**: sprites that fit TMEM (the demo's are 32x32) in any of nine formats, chosen per asset (the demo's RGBA16 or CI4); bilinear filtered, perspective-correct; the TMEM owner loads each distinct texture once per frame when draws are grouped by texture
- **Lighting**: CPU-side Blinn-Phong with a configurable sun, ambient and 4 point lights; flat (once per face group, per triangle on curved surfaces) or smooth (per vertex, interpolated by the RDP) per material; blob and projected shadows
- **Atmosphere**: Hybrid fog (hardware RDP + CPU), sky gradients with a 360-degree panorama band, 7 presets with linked lighting hints, colour grades
- **Input**: controllers read at every vblank; the frame acts on the read of the vblank it starts at, 2 vblanks from read to screen by default in a light scene (1 with low-latency pacing), measured for every frame ([ENGINE.md](docs/ENGINE.md#input-and-latency-s9))
- **Performance**: CPU-bound; 64 flat 32-triangle pillars (~1,000 triangles drawn) hold 60 FPS on the Analogue 3D with 14.7 ms of CPU per frame, 32 need 7.9 ms, and the triangle loop takes about 9 µs per drawn triangle; the Showcase runs at 60 FPS with 8.0–11.1 ms of CPU (3Dos 1.7.0 with the Unleashed+ overclock, the project's benchmark reference since 2026-12; [BENCHMARKS.md](docs/BENCHMARKS.md))
- **Footprint** (release builds): the demo with Tiny3D and the valley 976 KB of ROM and 988 KB of static code and data, about 2.2 KB (2,232 bytes) of code room before static RAM takes its next step, 16 KB at once (to 1,004 KB; the keep twin, `T3D_KEEP=1`, from 1,004 to 1,020 KB) (2026-12-06, Phase 4 E2, [SHOWCASE2.md](docs/SHOWCASE2.md#memory)); without Tiny3D (`T3D=0`) 704 KB and 868 KB; the minimal example game 400 KB and 596 KB (`tools/rom_budget.py` in CI, the tree after E2). CI fails a release ROM over 4 MB or over 1 MB of static code and data (`tools/rom_budget.py`)

### Critical Hardware Rule

**Fill mode is ONLY for rectangles.** Triangles must use standard (1-cycle) mode or they crash on real hardware. The ares emulator is lenient about this — always test on hardware.

## Documentation

[docs/INDEX.md](docs/INDEX.md) lists the documentation by task ("I want to …") and maps the source tree. Every document:

| Document | Contents |
|---|---|
| [Documentation Index](docs/INDEX.md) | The docs by task, the engine/game map of the source tree, every doc in one line |
| [Getting Started](docs/GETTING_STARTED.md) | The minimal example game: build and run it, read its source, start your own game from a copy |
| [Third-Party Code](docs/THIRD_PARTY.md) | What a ROM links from others and on what terms, what a distributed ROM must carry |
| [Render Paths](docs/RENDER_PATHS.md) | The CPU path and Tiny3D: what each costs, which path for which kind of object, a frame budgeted on three clocks with the valley as the example, switching Tiny3D on, the module `src/model/` and its example, the frame's order, per-frame matrices, the two asset pipelines, troubleshooting, what Phase 4 leaves for later |
| [Asset Pipeline](docs/ASSET_PIPELINE.md) | Tiny3D models from Blender: Fast64 → `.glb` → `.t3dm`, the checker's rules and messages, the budget file, the unit scale, drawing a model through the model API |
| [Materials](docs/MATERIALS.md) | Every material class on Tiny3D: two textures, blends by vertex alpha or colour, mip levels, environment maps, decals, cut-outs, translucent and additive blends, cel shading, outlines, tints; authoring each, fog with each, what cannot be combined, the cost of a screen of each |
| [Models](docs/MODELS.md) | Tiny3D models in a scene: loading that fails safely, drawing whole or by part, translucent parts, the pass's options, the fog and light bridges, scrolling textures, scene objects, scenery (culling by part, levels of detail), instance tables and LOD chains, shadows of models, colliders from their parts, parts never drawn, costs |
| [Blender Setup](docs/BLENDER_SETUP.md) | Blender and Fast64 for Tiny3D models: tested versions, installing Fast64, the template, the export script, the traps |
| [Large Scenes on Tiny3D](docs/LARGE_SCENES.md) | Building a large environment that holds 60 FPS, the shrine valley as the worked example: the frame on three clocks, authoring in Blender (parts, levels of detail, baked light, shared edges), the engine's scenery (culling by part, levels of detail, one part list a frame), the CPU path's effects over it (shadows, flames, fireflies, the panorama), menu rows shared between scenes, measuring every view and pricing each effect, the costs, a checklist |
| [Status](docs/STATUS.md) | Where the project stands at the break of 2026-12-07: what is done, what the engine does today and where its use is documented, what is open, how to pick it up again |
| [Phase 5 Plan](docs/PHASE5_PLAN.md) | What comes next: the layout stage, the animation spike, the animation frameworks compared, the stages and the open decisions |
| [Development Roadmap v2](docs/ROADMAP_v2.md) | Phased plan: tooling & benchmarking, engine hardening, graphics features, Tiny3D, animation, game framework; the defect register; the developer-usability audit (§7.8) |
| [Roadmap v1](docs/ROADMAP.md) | Delivery record for Features 1–10 |
| [Engine Core](docs/ENGINE.md) | Init and its configuration (`EngineConfig`), the frame loop, the frame queue, pacing, input latency |
| [Configuration](docs/CONFIG.md) | Every limit, build option and runtime option: its value, where it is set, whether it is safe to change |
| [Architecture](docs/ARCHITECTURE.md) | N64 hardware overview, libdragon stack, module graph, boot and the frame, a summary of every subsystem, source files |
| [Rendering Pipeline](docs/RENDERING.md) | RDP modes, Z-buffer, triangle formats, the vertex cache, culling, flat and smooth shading, transparency and decals, material effects (scroll, detail textures, mipmaps), frame structure |
| [Lighting](docs/LIGHTING.md) | Sun, ambient and point lights, light baked in Blender and light probes, shadows, the floor, fog and the sky gradient, the colour grade and fade: API, call order, example, limits, cost |
| [Animated Lights](docs/LIGHT_ANIM.md) | Flicker, pulse, orbit and path animations for point lights |
| [Sky and Post-Effects](docs/SKY.md) | The panorama band and its image contract, the colour grade, the bloom verdict |
| [Display Options](docs/DISPLAY.md) | VI filter and gamma: how a change reaches the VI, cost, how the modes look |
| [Mesh System](docs/MESH_SYSTEM.md) | Mesh builder API, shape library, runtime meshes (JSON, MSH1, `mesh_load()`), geometry placement |
| [Levels of Detail](docs/LOD.md) | LOD chains, distance selection with hysteresis, chains from files |
| [Mesh Viewer](docs/VIEWER.md) | Looking at a mesh before it goes into a scene: counts, load cost, draw time |
| [Showcase](docs/SHOWCASE.md) | The courtyard on the CPU path, the scene a build without Tiny3D boots into: times of day, measured tour, cost |
| [Showcase 2: the shrine valley](docs/SHOWCASE2.md) | Phase 4's large environment on Tiny3D, the scene the game boots into: the concept and its budget, the measurements on the console from blocks to the last art pass (fog, panorama, flames, fireflies, shadows, the roof's underside, Valley Light = Sun, the re-bake), culling and levels of detail, and the valley as a scene of the demo (its menu, controls and costs) |
| [Particles](docs/PARTICLES.md) | Emitters, effect definitions, the batch renderer |
| [Billboards](docs/BILLBOARDS.md) | Camera-facing textured quads |
| [Animated Sprites](docs/SPRITE_ANIM.md) | Sprite sheets, their player, and drawing them on billboards and particles |
| [Texture System](docs/TEXTURES.md) | Asset pipeline, the nine texel formats and what each takes in TMEM, mip levels, sprite slots, the TMEM owner (mip chains, two textures resident, RGBA32), draw order by texture, palette operations (swap, cycle, tint), Bench = Formats |
| [Audio](docs/AUDIO.md) | Sound module, sound bank, encodings, poll point and measured cost |
| [Camera System](docs/CAMERA.md) | Orbital camera, coordinate system, math library, frustum culling |
| [Collision System](docs/COLLISION.md) | Colliders, raycasting, layers, overlap queries |
| [Terrain](docs/TERRAIN.md) | Height fields from Blender, their queries, the collider and physics on them, the walker, the example game |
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
| [libdragon Findings](docs/LIBDRAGON_FINDINGS.md) | What was found in libdragon at the pinned version: evidence, cause, the engine's workaround, a checklist after an upgrade |
| [Tiny3D Integration](docs/TINY3D_INTEGRATION.md) | Phase 4's status page: every stage of the second render path and its console result, what the console proved, how both paths share a frame, how the module works inside, the checklist after moving the Tiny3D pin, what comes next |
| [Tiny3D Findings](docs/TINY3D_FINDINGS.md) | What was found in Tiny3D and its model importer at the pinned version, and how the engine and its asset checker live with it |
| [Environment Setup](docs/SETUP.md) | Windows 11 and macOS: Docker, libdragon CLI, ares, SummerCart64 + driver |
| [Development Workflow](docs/WORKFLOW.md) | Build cycle, debugging, asset pipeline, parallel work in worktrees, hardware testing |
| [Extending the Engine](docs/EXTENDING.md) | Recipes (a new game, scene, mesh, Blender mesh, many objects, drawing with Tiny3D, switching Tiny3D on or off, a Tiny3D model from Blender, a model's shadow and collider, a material class on a model, a large environment on Tiny3D, many copies of a Tiny3D model, baked light and light from probes, terrain and something that walks on it, translucent object, decal, texture, scrolling water, detail texture, mipmaps, a greyscale texture, an animated palette, a flipbook material, animated sprite sheet, Start menu item, a game's own options and Debug items, controls, Debug item, profiler slot, stats counter, benchmark kind, host test, per-triangle render code, sound, dialog, font, atmosphere preset, the floor) and the contribution stage gate |

## Roadmap at a Glance

See [ROADMAP_v2.md](docs/ROADMAP_v2.md) for the full plan with per-feature test plans and benchmark targets; §7.3 has the stages of Phase 3, §7.7 the waves, §8 the stages of Phase 4 and §9 Phase 5.

| Phase | Goal |
|-------|------|
| 0 — Environment & baseline | Windows 11 workflow reproducible, ROM verified on ares + Analogue 3D (done 2026-09-12) |
| 1 — Tooling & benchmarking | Per-phase profiler, unified stats, memory/frame-time overlays, RDP validator + capture, benchmark scene + CSV, CI (done 2026-09-23) |
| 2 — Engine hardening | Leaks, renderer correctness, hot paths, mesh memory, UI core and dialog, engine core and frame pacing, cache-pinned render path, scene-owned physics, settings table, input, particle blending, physics on hardware (done 2026-09-25: every benchmark step 7–55 % less CPU, no leaks, input lag 3 → 2 vblanks) |
| 3 — Graphics features (CPU path), complete 2026-12-04 | **Done:** measurement, the frame queue, the vertex cache and the mesh draw header (S0–S3: 64 pillars 34 → 60 FPS since the phase began); benchmark kinds from one list and hygiene (S12a, S12b); runtime meshes from Blender and the mesh viewer (S4); Gouraud shading (S5), the sky panorama and colour grades (S9), LOD and animated lights (S10), the Showcase (S15), and the layout defect D37 fixed; the game booting into the Showcase; the TMEM owner and CI4 textures (S6), display options (S11a), sprite animation logic (S7a); transparency and decals (S8), hygiene (S12c: defects, the Start menu in the mesh viewer, mesh memory) and the developer documentation (Wave 4); the engine/game boundary from the 2026-12-03 audit (Wave 5, §7.8: a game-supplied option table, sound bank, textures, presets and fonts, `EngineConfig`, `make GAME=<dir>` and the minimal example game, engine state reset per scene, engine-owned draw loops). Then the documentation audit, anchored data (D47: the libraries' static data and the heap at fixed cache positions) and the sprite renderer (S7b: animated billboards and textured particles). **Wave 6 closed it:** material effects on the CPU path (S11b: repeating and scrolling textures, a detail texture, mipmaps) and the phase exit (S14): measured in one sitting against the build the phase started from, no benchmark step is slower and most are 11–50 % faster (64 pillars 34 → 60 FPS) |
| 4 — Milestone 1: Tiny3D ✔ complete 2026-12-06 | Tiny3D as a second, optional render path beside the CPU renderer (vertex transform and lighting on the RSP), a Blender/Fast64 → glTF → ROM pipeline, a guide to choosing between the two paths, and a second showcase: a large environment at 60 FPS. Plan and acceptance metrics: [ROADMAP_v2.md §8](docs/ROADMAP_v2.md). **Done and verified on the console (2026-12-04..06):** the spike, the build switch and the module `src/model/` (T1), the RSP's clock and the cost table (T2), the asset pipeline (T3), the model API and the shrine valley as a scene (T4), the per-object code pinned, scenery and instance tables (T5a), baked light and light probes (L1), every material class (M1), nine texel formats and palette operations (X1), height fields and the walker (H1), shadows and colliders from models (T5b), the valley as the demo's default (V1) and its last art pass (E2: thirteen views at 60 FPS, the tightest 12.27 ms of RSP span against 13.3). 64 pillars cost 2.0 ms of CPU against 14.6 ms on the CPU path. **Exit (2026-12-06, [BENCHMARKS.md](docs/BENCHMARKS.md), "Phase 4 · E3 exit"): against the phase's start build the CPU-path-only build has no regression in 243 benchmark steps; the valley runs its thirteen views at 60 FPS with the RSP span at most 12.27 ms of 13.3; the tours, the golden RDP capture and a boot with 4 MB pass. One thing is left open: in the default build, which links Tiny3D and the valley, billboards cost 9 to 16 % more than in the build without them, by where the linker puts their code.** What the phase leaves for later: [RENDER_PATHS.md](docs/RENDER_PATHS.md#what-is-not-built-and-the-rule-until-it-is) |
| 5 — Milestone 2: Animation, next (not started: development paused 2026-12-07, [STATUS.md](docs/STATUS.md); the plan: [PHASE5_PLAN.md](docs/PHASE5_PLAN.md)) | Opens with the layout stage (the cache placement of what Phase 4 left to the linker, the billboard path first), then a spike: one skinned, animated model through the frame queue on the console, and every other kind of animation the engine might carry, designed together ([ROADMAP_v2.md §9](docs/ROADMAP_v2.md)); then skeletal animation, character controller (on the walker of Phase 4), state machine, entity pattern, FFT grid track |
| 6 — Milestone 3: Game framework | Souls-like arena, turn-based battle system, save/load, AI |

## License

MIT. [Tiny3D](https://github.com/HailToDodongo/tiny3d) (`external/tiny3d`, a submodule) is © Max Bebök under the [MIT licence](https://github.com/HailToDodongo/tiny3d/blob/2f509c4/LICENSE): a ROM built with it carries that notice. What a ROM links from others (libdragon, the parts of libdragon with notices of their own, Tiny3D, the toolchain's libraries) and on what terms: [docs/THIRD_PARTY.md](docs/THIRD_PARTY.md).

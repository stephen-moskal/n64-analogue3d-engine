# Getting Started

From a working toolchain to a game of your own. This page assumes you have done [SETUP.md](SETUP.md) (Docker, the libdragon CLI, ares; a SummerCart64 if you have a console) and nothing else. It builds the **minimal example game** in `examples/minimal/`, a game of about 160 lines that uses the engine without any of the demo's scenes, assets, menu or sounds, reads its source with you, and then shows how to start your own game from a copy of it.

Every code block below that names a file is a slice of that file: CI checks them against the example (`tools/doc_snippets.py`), so what you read here is what builds.

## 1. Build and run it

From the repository's root, as for the demo:

```sh
libdragon make GAME=examples/minimal                  # debug build -> minimal-debug.z64
libdragon make GAME=examples/minimal BUILD=release    # release build -> minimal.z64
```

`GAME` names the directory of the game to build (the demo is the default, `GAME=demo`). The example builds into `build/games/minimal/` and its ROMs are `minimal-debug.z64` and `minimal.z64` in the root, so it never touches the demo's `build/debug/` or `engine-debug.z64`. `libdragon make GAME=examples/minimal clean` removes its build folder and ROMs only.

Run it in ares (Homebrew Mode on, as for the demo):

```sh
ares minimal-debug.z64                                # macOS: open -a ares minimal-debug.z64
```

On the console, with the SummerCart64:

```sh
sc64deployer upload minimal-debug.z64                 # then power on or reset the console
sc64deployer debug                                    # second terminal: the ROM's log
```

**What you see:** a pyramid turning on the engine's checkered floor in front of a row of four pillars, lit by the sun, their shadows on the floor, under a dark blue sky, and a line of text at the top left. **A** stops and starts the pyramid. **Start** opens the Start menu: an Options tab (Frame Rate, Rumble) and, in the debug build, the engine's Debug tab (overlay pages, profiler, RDP validator, Reset Soak, ...; [DEBUGGING.md](DEBUGGING.md#the-debug-tab)).

**What the log says** (debug build), in order: `Minimal example` (the title the game gave the engine), the display's boot rows (`DISPLAY_HDR`, `DISPLAY,boot,...`), `Audio: off (EngineConfig.audio): ...` (the game asked for no audio), `Scene loaded: Minimal (5 objects)` and its `SCENE,switch` row, then the engine's banner and its per-second `BOOT` rows.

**What is in the ROM:** the engine and the example's two `.c` files; its filesystem holds the engine's two UI fonts and nothing else. The release ROM is 400 KB and needs 596 KB of static RAM (code, data and the cache-layout pads), against 976 KB and 988 KB for the demo with Tiny3D (its default) and 704 KB and 868 KB for the demo without it (`T3D=0`) (CI prints them under "Budgets": `tools/rom_budget.py`, the tree of 2026-12-06).

## 2. Read the source

Three files and two small settings files:

| File | What it is |
|---|---|
| `examples/minimal/main.c` | `main()`: starts the engine, builds the Start menu, starts the scene, runs the frame loop |
| `examples/minimal/minimal_scene.c` | the one scene: the floor, the pyramid and the pillars, their shadows, the text, the menu calls |
| `examples/minimal/minimal.h` | what the two share: action ids, option ids, the scene |
| `examples/minimal/game.mk` | the game's build settings: its ROM title |
| `examples/minimal/hot_game.py` | its part of the cache-layout checks: the phases it draws, no pinned code (section 4) |

### Starting the engine

```c examples/minimal/main.c
int main(void) {
    // Everything but audio: no mixer, no audio buffers, no mix in the frame
    engine_init_ex(&ENGINE_CONFIG(.title = "Minimal example", .audio = false));
```

`engine_init_ex()` brings up the hardware and the engine's subsystems: debug output, the display (320×240, 16-bit, three framebuffers), the RDP command queue, the ROM filesystem, the controllers, the fonts, audio and the Z-buffer. The `EngineConfig` says what to leave out and how to start: `ENGINE_CONFIG(...)` is the default with the fields you name changed. This game has no sounds, so it turns audio off; every `snd_*` call is then a silent no-op. The other fields choose the fonts, the sound bank, the VI filter, gamma and the frame-rate cap at boot ([ENGINE.md](ENGINE.md#configuration-engineconfig) lists them with their cost). `engine_init()`, which the demo calls, is the same with everything on.

Then `main()` builds the Start menu ([below](#the-start-menu)) and hands the engine a scene manager with the first scene:

```c examples/minimal/main.c
    scene_manager_init(&scenes);
    scene_manager_switch(&scenes, minimal_scene_get(), TRANSITION_CUT, 0);
    engine_run(&(EngineApp){ .scenes = &scenes, .menu = &menu });
    return 0;
}
```

`engine_run()` never returns. Every frame it waits for a framebuffer, reads the controllers, runs the scene's update, then records the scene's drawing and hands it to the RSP ([ENGINE.md](ENGINE.md#the-frame)). `.menu` tells it which menu hides the debug overlay while it is open.

### The scene

A scene is a static `Scene` with callbacks the scene manager calls ([SCENE_SYSTEM.md](SCENE_SYSTEM.md)):

```c examples/minimal/minimal_scene.c
static Scene minimal_scene = {
    .name         = "Minimal",
    .bg_color     = {0x30, 0x40, 0x60, 0xFF},
    .on_init      = minimal_init,
    .on_update    = minimal_update,
    .on_draw      = minimal_draw,
    .on_post_draw = minimal_post_draw,
    .on_cleanup   = minimal_cleanup,
};

Scene *minimal_scene_get(void) { return &minimal_scene; }
```

`on_init` builds what the scene uses (it runs again on every soft reset and every time the scene is entered), `on_update` runs once per frame with `dt` in seconds, `on_draw` draws the 3D world after the engine cleared the screen to `bg_color`, `on_post_draw` draws 2D on top, and `on_cleanup` frees what `on_init` built. Before `on_init` the engine has reset the scene's camera (an orbit around the origin, `CAMERA_DEFAULT`) and its lighting (a warm sun from the upper right, a little blue ambient light: `lighting_init()`).

### Drawing meshes

The pyramid and the pillars are two of the engine's built-in shapes (`mesh_defs.h`: pillar, platform, pyramid, sphere), added to the scene as objects:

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
```

`SCENE_OBJECT(...)` is a visible, active object at scale 1 with the fields you name changed. The pyramid spans −1 to 1 in each axis, so a scale of 80 in Y and a centre 80 above the floor (`FLOOR_Y`, −100) stand it on the floor; the pillars are as tall, 200 units, and stand behind it. An object with a `.mesh` and no `on_draw` callback is drawn by the engine, after the scene's `on_draw`, with its position, rotation and scale and the frame's camera and lighting: the loop that does it is pinned beside the mesh code in the CPU's caches, so each object costs the same in every build ([SCENE_SYSTEM.md](SCENE_SYSTEM.md#how-objects-are-drawn)). An `on_draw` callback is for an object that needs more than its mesh (a highlight, a billboard).

`SCENE_OBJ_CASTS_SHADOW` puts an object in the shadow pass, and the two lines after the loop turn shadows on: projected (the mesh's silhouette along the sun's direction; `SHADOW_BLOB` draws a dark square instead) and lying on the floor's plane. The scene draws the floor and calls the pass in `on_draw`, the shadows after the floor and before the objects; drawing code always passes the renderers `scene_view_camera()` and `scene_view_light()`, the frame's copies at a fixed place in the data cache, never `&scene->camera`:

```c examples/minimal/minimal_scene.c
static void minimal_draw(Scene *scene) {
    floor_draw(scene_view_camera(), scene_view_light());   // the scene's objects draw after this
    scene_draw_shadows(scene);                             // on the floor, under the objects
}
```

`mesh_draw()`, which the engine calls for each object, culls the mesh against the view, lights it and draws it ([MESH_SYSTEM.md](MESH_SYSTEM.md)). A scene holds at most 32 objects (`SCENE_MAX_OBJECTS`); for dozens of meshes that need no collider or per-object behaviour (scenery, a crowd of props), the engine's instance tables draw up to 64 from one call ([RENDERING.md](RENDERING.md#drawing-many-objects)). Your own meshes come from Blender: [Add a Blender mesh](EXTENDING.md#add-a-blender-mesh).

### Input: actions

The game never reads buttons directly. It names **actions**, binds them to buttons in a **context**, and pushes the context for a player while the scene runs ([INPUT.md](INPUT.md#quick-start)). The ids start at `ACTION_GAME_FIRST`, after the engine's own (the menu's and the debug shortcuts'):

```c examples/minimal/minimal.h
// The game's actions: ids from ACTION_GAME_FIRST (the engine's own are below)
enum { ACT_SPIN = ACTION_GAME_FIRST, ACT_MENU };
```

```c examples/minimal/minimal_scene.c
static const ActionBinding bindings[] = {
    BIND(ACT_SPIN, BTN_A),
    BIND(ACT_MENU, BTN_START),
};
```

`minimal_init()` pushes them for player 1 (`action_context_init()`, then `action_push_context(0, &controls)`), and `minimal_cleanup()` pops them. The update reads the action and turns the pyramid:

```c examples/minimal/minimal_scene.c
    if (action_pressed(0, ACT_SPIN)) spinning = !spinning;
    if (spinning) scene->objects[pyramid].rotation.y += SPIN_SPEED * dt;
}
```

Remapping, more players, sticks and rumble: [INPUT.md](INPUT.md).

### Text

```c examples/minimal/minimal_scene.c
static void minimal_post_draw(Scene *scene) {
    (void)scene;
    TextBoxConfig line = { .x = 16, .y = 24, .font_id = FONT_UI_MONO, .color = RGBA32(0xFF, 0xFF, 0xFF, 0xFF) };
    text_draw(&line, spinning ? "A: stop   Start: menu" : "A: spin   Start: menu");
    menu_driver_draw();                 // last: the open menu covers the rest
}
```

`FONT_UI_MONO` is one of the engine's fonts (`ui/text.h`); `text_load_font()` adds a game's own ([UI.md](UI.md#fonts)). HUD panels with cached text: [UI.md](UI.md#hudpanel).

### The Start menu

The scene above runs without it; the menu is the example's second step. The menu is the game's data: a table of options, each a row with its tab, its label, its choices, the default choice and the value each choice stands for ([MENU_SYSTEM.md](MENU_SYSTEM.md#settings)). The option ids are in the shared header:

```c examples/minimal/minimal.h
// The Start menu's options: each id is a row of the table in main.c
enum { OPT_FRAME_RATE, OPT_RUMBLE, OPT_COUNT };
```

and the table in `main.c`:

```c examples/minimal/main.c
static const char *const fps_names[]     = {"60", "30"};
static const int         fps_values[]    = {0, 30};       // 0: the display's rate
static const char *const rumble_names[]  = {"On", "Off"};
static const bool        rumble_values[] = {true, false};

enum { TAB_OPTIONS };                                       // the table's one tab
static const char *const tabs[] = {"Options"};

static const SettingDef options[OPT_COUNT] = {
    [OPT_FRAME_RATE] = { .tab = TAB_OPTIONS, .label = "Frame Rate",
                         .choices = fps_names, .count = ARRAY_LEN(fps_names), .default_choice = 0,
                         .type = SETTING_TYPE_INT, .values = fps_values, .value_count = ARRAY_LEN(fps_values) },
    [OPT_RUMBLE]     = { .tab = TAB_OPTIONS, .label = "Rumble",
                         .choices = rumble_names, .count = ARRAY_LEN(rumble_names), .default_choice = 0,
                         .type = SETTING_TYPE_BOOL, .values = rumble_values, .value_count = ARRAY_LEN(rumble_values) },
};
static const SettingsTable settings = {
    .options = options, .count = OPT_COUNT, .tabs = tabs, .tab_count = ARRAY_LEN(tabs), .controls = NULL,
};

// Both options are the engine's own: engine_options_apply() hands them to
// engine_set_fps_limit() and input_rumble_enable() when they change
const EngineOptionIds minimal_engine_options = {
    ENGINE_OPTION_IDS_NONE, .frame_rate = OPT_FRAME_RATE, .rumble = OPT_RUMBLE,
};
```

`.default_choice = 0` starts each option on its first choice: 60 FPS (no cap) and rumble on. `.count` and `.value_count` must be equal (`settings_init()` asserts it). Both options set the engine's own state, so `engine_options_apply()` applies them; `ENGINE_OPTION_IDS_NONE` marks the engine options this game does not offer (latency, VI filter, gamma, volumes). An option of the game's own is read with `settings_take()` and the typed accessors in the scene's update ([MENU_SYSTEM.md](MENU_SYSTEM.md#your-own-options)). A frame rate the display refuses (30 on a 50 Hz PAL console) puts the option back on the rate that runs. The table's defaults win over the boot values of `EngineConfig` (`fps_limit`, `vi_filter`, `gamma`): the scene's first update applies every option, so keep the two equal.

`main()` builds the menu from the table, adds the engine's Debug tab in debug builds, and hands the menu to the **menu driver**, which opens it on a button, lets that player drive it and draws it:

```c examples/minimal/main.c
    menu_init(&menu, "Minimal");
    settings_init(&menu, &settings);                          // the Options tab
#if ENGINE_DEBUG
    debug_menu_init(&menu, menu_add_tab(&menu, "Debug"));     // the engine's tools
    testbed_init(&scenes, &menu);                             // their Reset Soak and Menu Sweep
#endif
    menu_driver_setup(&menu, NULL);                           // no menu sounds
```

A scene that offers the menu makes four calls: `menu_driver_begin()` at the end of `on_init` (`NULL, 0`: every option applies in this scene), `menu_driver_draw()` last in `on_post_draw` (above), `menu_driver_end()` first in `on_cleanup`, and at the top of the update:

```c examples/minimal/minimal_scene.c
static void minimal_update(Scene *scene, float dt) {
    bool menu_open = menu_driver_update(ACT_MENU, true);
    engine_options_apply(&minimal_engine_options);   // frame rate and rumble, when they change
    if (menu_open) return;              // the menu has the buttons
```

The options apply live while the menu is open; B (Cancel) puts them back. Menu sounds are a callback instead of `NULL` ([MENU_SYSTEM.md](MENU_SYSTEM.md#the-menu-driver)).

## 3. Where next

| To … | Read | Recipe |
|---|---|---|
| find the page for any task, and see which files are the engine and which the demo | [INDEX.md](INDEX.md) | — |
| add a scene, switch between scenes | [SCENE_SYSTEM.md](SCENE_SYSTEM.md) | [Add a scene](EXTENDING.md#add-a-scene) |
| draw a mesh made in Blender | [MESH_SYSTEM.md](MESH_SYSTEM.md#runtime-meshes-phase-3-s4), [VIEWER.md](VIEWER.md) | [Add a Blender mesh](EXTENDING.md#add-a-blender-mesh) |
| texture it | [TEXTURES.md](TEXTURES.md) | [Add a texture](EXTENDING.md#add-a-texture) |
| light it, add shadows, fog and a sky | [LIGHTING.md](LIGHTING.md), [SKY.md](SKY.md) | [LIGHTING.md](LIGHTING.md#a-minimal-lit-scene) |
| play sounds and music | [AUDIO.md](AUDIO.md) | [Add a sound](EXTENDING.md#add-a-sound) |
| add controls, menu options, Debug items | [INPUT.md](INPUT.md), [MENU_SYSTEM.md](MENU_SYSTEM.md) | [Add controls](EXTENDING.md#add-controls), [Give your game its own options and Debug items](EXTENDING.md#give-your-game-its-own-options-and-debug-items) |
| show a HUD, dialog | [UI.md](UI.md), [DIALOG.md](DIALOG.md) | [Add dialog](EXTENDING.md#add-dialog) |
| move things with physics and collisions | [PHYSICS.md](PHYSICS.md), [COLLISION.md](COLLISION.md) | — |
| change a limit, a build option or what the engine sets up | [CONFIG.md](CONFIG.md), [ENGINE.md](ENGINE.md#configuration-engineconfig) | — |
| measure and debug on the console | [DEBUGGING.md](DEBUGGING.md), [PROFILING.md](PROFILING.md) | — |
| draw many objects or a large scene with Tiny3D, the second render path, and choose which path draws what | [RENDER_PATHS.md](RENDER_PATHS.md) (the two paths, a decision guide by kind of object, a frame budgeted on three clocks), [MODELS.md](MODELS.md), [LARGE_SCENES.md](LARGE_SCENES.md) | [Switch Tiny3D on or off](EXTENDING.md#switch-tiny3d-on-or-off), [Draw with Tiny3D in a scene](EXTENDING.md#draw-with-tiny3d-in-a-scene), [Add a Tiny3D model from Blender](EXTENDING.md#add-a-tiny3d-model-from-blender) |
| give the scene ground to walk on, bake its light | [TERRAIN.md](TERRAIN.md), [LIGHTING.md](LIGHTING.md#baking-light) | [Add terrain to a scene](EXTENDING.md#add-terrain-to-a-scene), [Bake light into a model](EXTENDING.md#bake-light-into-a-model) |
| see everything the engine can do in one scene | [SHOWCASE2.md](SHOWCASE2.md) (the shrine valley, the scene the demo boots into: Tiny3D scenery with the CPU path's relic, shadows, flames and fireflies; how it is built: [LARGE_SCENES.md](LARGE_SCENES.md)), [SHOWCASE.md](SHOWCASE.md) (the courtyard on the CPU path alone: how a scene like it is built) | — |

## 4. Start your own game

1. **Copy the example** to a directory of your own inside the repository (the build runs in the libdragon container, which sees the repository only), for example `games/mygame/`. Its last part is the game's name: letters, digits, `_` and `-` (the path may add `/` and `.`), and no other game directory may end in the same name. It may not lie in `src/`, `assets/`, `build/`, `tools/`, `tests/`, `docs/`, `filesystem/` or `libdragon/`. Rename the files as you like: every `.c` file in the directory and one level of subdirectories is compiled. A subdirectory may not be named like one of `src/` (`render/`, `scene/`, `ui/`, ...): the cache-layout scripts select objects by such paths, and the build stops with an error.
2. **Build it** with `libdragon make GAME=games/mygame`: `mygame-debug.z64` in the root, built in `build/games/mygame/`. The ROMs are named after the directory. The build stops with an error for a name it cannot use, and for a second directory with the same last part (`build/games/<name>/game.path` remembers whose folder it is).
3. **Name it** in its `game.mk`. The example's sets only the ROM header's title:

   ```make examples/minimal/game.mk
   GAME_TITLE ?= Minimal Example
   ```

   The title is the ROM header's 20-character field: n64tool cuts a longer one to 20 characters, with a warning. It may hold spaces and apostrophes, not `"`, `` ` `` or `\` (the build stops: the title is passed to n64tool in double quotes). A `game.mk` may also set `GAME_ROM` (the ROMs' base name: letters, digits, `_`, `-`; not `engine` or `engine-...`, the demo's), `GAME_SAVETYPE` (the cart's save type, `none` by default: `eeprom4k`, `sram256k`, ... as libdragon's `n64.mk` lists them), `GAME_SRCS` (the C files, all inside the game's directory; deeper than one subdirectory level is fine when listed here), `GAME_ASSETS` (another asset folder), `GAME_DEBUG_ASSETS` (files only its debug ROMs carry, built by rules of its own: the demo's `src/scenes/game.mk` is the example), `MODEL_SCALE` and the Tiny3D switch: `GAME_T3D := 1` (the game draws with Tiny3D in every build) or `GAME_T3D_DEFAULT := 1` (on unless `make T3D=0`, which builds it without; set first in the file) ([RENDER_PATHS.md](RENDER_PATHS.md#4-switching-tiny3d-on)). Use `?=`, so that `make GAME_TITLE="..."` still wins.
4. **Add assets** in `games/mygame/assets/`. The build converts them into `build/games/mygame/filesystem/`, which is the ROM's `rom:/`: `assets/<name>.png` becomes `rom:/<name>.sprite` (formats: [TEXTURES.md](TEXTURES.md)), `assets/meshes/<name>.json` `rom:/meshes/<name>.mesh`, `assets/audio/sfx/<name>.wav` and `assets/audio/music/` `rom:/audio/...wav64`, `assets/fonts/<name>.ttf` `rom:/fonts/<name>.font64`, `assets/dialog/*.json` and `assets/anim/*.json` likewise. The engine's two UI fonts (`assets/fonts/` at the repository's root) go into every game's `rom:/fonts/`; a font of the game's own with the same file name (`monogram.ttf`, `at01.ttf`) replaces the engine's in that game's ROM, and `FONT_UI_MONO` / `FONT_UI_VAR` then draw in it.
5. **Add sounds.** Remove `.audio = false`, write a sound bank (a table of `SoundDef` rows, one per sound; a sound's id is its row) and hand it to the engine with `.sound_bank = my_sounds, .sound_count = ARRAY_LEN(my_sounds)` in the `ENGINE_CONFIG(...)`, or with `SND_BANK(my_sounds)` before `engine_init_ex()`. The demo's bank starts like this:

   ```c src/scenes/game_sounds.c
   const SoundDef game_sounds[SOUND_COUNT] = {
       [SOUND_NONE]       = { NULL, SND_BUS_SFX, 0.0f, 0, 0, 0 },

       // Menu sounds
       [SFX_MENU_OPEN]    = { "rom:/audio/sfx/menu_open.wav64",    SND_BUS_SFX, 0.80f, PRIO_UI, 0, 0 },
   ```

   Then `snd_play(SFX_MENU_OPEN)` plays a row and `snd_music_play()` a track ([AUDIO.md](AUDIO.md#the-sound-bank)). Sound effects must be mono WAV files.
6. **The cache-layout checks.** The engine's drawing code is pinned to fixed places in the CPU's caches, and CI checks that with `tools/hot_text.py` and `tools/hot_data.py` ([HARDWARE.md](HARDWARE.md#cpu-caches-and-code-placement)). A game tells them, in its `hot_game.py`, which engine phases it draws, which of its scene callbacks call the engine's drawing, and what pinned code of its own its scenes add. The example draws meshes, the floor and shadows, never particles, and has no pinned code: the loops that draw its objects and their shadows are the engine's.

   ```python examples/minimal/hot_game.py
   PHASES_USED = ["mesh", "floor", "shadow"]

   ROOTS = {}
   VARIANTS = {}
   # The scene callback that draws the floor and calls the shadow pass: its stack
   # frame lies above those phases' code
   CHAINS = {"floor": [["minimal_draw"]], "shadow": [["minimal_draw"]]}
   ```

   For a phase in `PHASES_USED` (`"mesh"`, `"floor"`, `"shadow"`, `"particle"`) a missing engine drawing function fails the check, so a renamed one is caught; the functions of a phase the game never calls are dropped by the linker, which the check notes and skips. Add `"particle"` once your scenes draw particles. `CHAINS` names, per phase, the scene callbacks between the engine's frame loop and the phase's code (each a list of the frames in order, one list per scene): the data check models the stack from them. Run the checks on your ELFs the way CI runs them for the example (from PowerShell or a POSIX shell alike; `env` sets the variable inside the container):

   ```sh
   libdragon exec env HOT_GAME_FILE=games/mygame/hot_game.py python3 tools/hot_text.py build/games/mygame/debug/mygame-debug.elf
   libdragon exec env HOT_GAME_FILE=games/mygame/hot_game.py python3 tools/hot_data.py build/games/mygame/debug/mygame-debug.elf
   ```

   A game whose scenes draw through the engine has no pinned code and lists no roots: scene objects with a mesh, as here, the instance tables for dozens of objects (`instance_draw()`, `instance_matrix_draw()`; [RENDERING.md](RENDERING.md#drawing-many-objects)) and the shadow passes are the engine's pinned loops, at the cost per object the benchmark measures. A game needs pinned code of its own only for a per-object loop that draws something none of these can (read [RENDERING.md](RENDERING.md#when-to-write-a-pinned-loop-of-your-own) first, then [Add per-triangle render code](EXTENDING.md#add-per-triangle-render-code)): that is a change to the engine's layout files (`src/engine/hot_text.ld`, `hot_data.ld`), and its loop goes into `ROOTS` (the format: `tools/hot_game.py`, the demo's).
7. **Check the boundary** as CI does for the example: `libdragon exec bash tools/check_boundary.sh build/games/mygame/debug --game-objects game` fails when an engine file uses one of your game's symbols. Your game's link is the other half: it links the engine without the demo, so an engine function that needed the demo's code would fail it.

**What a game of its own cannot do yet** (each is a finding of ROADMAP_v2 §7.8, [INDEX.md](INDEX.md#engine-or-game-the-source-tree)): the engine's debug tooling (the Debug tab's code, the overlay pages, the testbed) and the audio code are linked into every ROM, release included, even when the game never shows them or turns audio off: they cost ROM and static RAM, not time. The engine's floor is one grid whose height, size and tile count are compile-time values (F16: `-D` in your `game.mk`, [Change the floor](EXTENDING.md#change-the-floor); its two colours are set at run time with `floor_set_colors()`, [LIGHTING.md](LIGHTING.md#the-floor)). The display is always 320×240, 16-bit, three framebuffers ([CONFIG.md](CONFIG.md#the-screen-resolution)), and every `Scene` embeds its object, collision and physics arrays, about 11 KB of static RAM per scene (F39).

# Extending the Engine

Recipes for the changes contributors make most often. Each one lists the files to touch, the steps, and the gotchas that have already bitten someone. The system docs linked from each recipe explain the background; build, deploy and log commands are in [WORKFLOW.md](WORKFLOW.md).

**Rules for every recipe**

- The Makefile compiles every `src/*.c` and `src/*/*.c` by itself (`src/model/`, the Tiny3D module, only in builds with Tiny3D on), so a new file needs no Makefile edit. A file two directories deep (`src/a/b/x.c`) is not built. A game in a directory of its own (`make GAME=<dir>`) is compiled the same way: every `<dir>/*.c` and `<dir>/*/*.c`.
- The ROM (libdragon's `n64.mk`) and the host tests both build with `-Wall -Werror`. `debugf`, `assertf` and `ENGINE_LOG` compile out of release builds, so a variable used only in a log line needs `(void)var;` or the release build fails.
- New code that does per-frame work gets a profiler slot or a stats counter (recipes below).
- Before committing, run `libdragon exec bash tools/ci_build.sh` (both ROMs, failing on any compiler warning; host tests; budgets; the hot-text and hot-data layout checks). Python tools run in the container: `libdragon exec python3 tools/<tool>.py`. In a git worktree, use the main checkout's `tools/wt.sh` instead ([WORKFLOW.md](WORKFLOW.md#parallel-work-in-worktrees)).

**Recipes:** [a new game](#start-a-new-game) · [scene](#add-a-scene) · [mesh](#add-a-mesh) · [Blender mesh](#add-a-blender-mesh) · [many objects](#draw-many-objects) · [Tiny3D in a scene](#draw-with-tiny3d-in-a-scene) · [Tiny3D on or off](#switch-tiny3d-on-or-off) · [Tiny3D model from Blender](#add-a-tiny3d-model-from-blender) · [shadow of a model](#give-a-model-a-shadow) · [blended shadows](#blend-a-scenes-shadows) · [shadows faded in by distance](#fade-shadows-in-by-distance) · [a long shadow whole beside the camera](#keep-a-long-shadow-whole-beside-the-camera) · [collider from a model](#give-a-model-a-collider) · [material class on a model](#add-a-material-class-to-a-model) · [large environment on Tiny3D](#build-a-large-environment-on-tiny3d) · [bake light into a model](#bake-light-into-a-model) · [light a moving object from probes](#light-a-moving-object-from-probes) · [many copies of a Tiny3D model](#draw-many-copies-of-a-tiny3d-model) · [translucent object](#add-a-translucent-object) · [decal](#add-a-decal) · [texture](#add-a-texture) · [scrolling water](#add-scrolling-water) · [detail texture](#add-a-detail-texture) · [mipmaps on a ground texture](#add-mipmaps-to-a-ground-texture) · [greyscale texture](#use-a-greyscale-texture) · [animated palette](#animate-a-palette) · [flipbook material](#add-a-flipbook-material) · [animated sprite sheet](#add-an-animated-sprite-sheet) · [animated sprite](#add-an-animated-sprite) · [particle effect](#add-a-particle-effect) · [Start menu item](#add-a-start-menu-item) · [your game's own options and Debug items](#give-your-game-its-own-options-and-debug-items) · [controls](#add-controls) · [Debug tab item](#add-a-debug-tab-item) · [profiler slot](#add-a-profiler-slot) · [stats counter](#add-a-stats-counter) · [benchmark kind](#add-a-benchmark-kind) · [host unit test](#add-a-host-unit-test) · [per-triangle render code](#add-per-triangle-render-code) · [sound](#add-a-sound) · [an offscreen surface](#draw-into-an-offscreen-surface-during-a-frame) · [dialog](#add-dialog) · [font](#add-a-font) · [atmosphere preset](#add-an-atmosphere-preset) · [floor](#change-the-floor) · [terrain](#add-terrain-to-a-scene) · [something that walks on it](#make-something-walk-on-it) · [contributing a change](#contributing-a-change)

---

## Start a new game

**Files:** a directory of your own inside the repository (new), copied from `examples/minimal/`. No engine file. Background and a line-by-line read of the example: [GETTING_STARTED.md](GETTING_STARTED.md).

1. Copy `examples/minimal/` to your directory, say `games/mygame/`. Every `.c` file in it (and one subdirectory level deeper) is compiled; the engine is every `src/*/` but the demo's `src/scenes/` (and `src/model/` only when the game switches Tiny3D on: [Draw with Tiny3D in a scene](#draw-with-tiny3d-in-a-scene)). The directory's last part is the game's name: letters, digits, `_` and `-`, not shared with another game directory.
2. Build it: `libdragon make GAME=games/mygame` (`BUILD=release` for the release ROM). The ROMs are `mygame-debug.z64` and `mygame.z64` in the root, the build folder `build/games/mygame/`; the demo's builds are not touched.
3. In `games/mygame/game.mk`, set `GAME_TITLE ?= ...` (the ROM header's 20-character title; no `"`, `` ` `` or `\`) and, when you need them, `GAME_ROM`, `GAME_SAVETYPE`, `GAME_SRCS`, `GAME_ASSETS` ([CONFIG.md](CONFIG.md#build-options)).
4. In `main()`, choose what the engine sets up: `engine_init_ex(&ENGINE_CONFIG(.title = ..., .audio = ..., .fonts = ...))` ([ENGINE.md](ENGINE.md#configuration-engineconfig)). With sounds, register the bank there (`.sound_bank`, `.sound_count`) or with `SND_BANK()` before it ([Add a sound](#add-a-sound)).
5. Put assets in `games/mygame/assets/`: they are converted into `build/games/mygame/filesystem/`, the ROM's `rom:/` (sprites, meshes, sounds, fonts, dialog, sprite sheets: the same rules as the demo's `assets/`). The engine's two UI fonts are added to every game; a game font with the same file name replaces the engine's.
6. Replace the scene with yours ([Add a scene](#add-a-scene) below; the parts about `src/scenes/game_menu.c` and the Debug tab's scene list are the demo's way, your `main.c` registers its own) and the options table with yours ([Give your game its own options and Debug items](#give-your-game-its-own-options-and-debug-items)).
7. In `games/mygame/hot_game.py`, list the engine phases your scenes draw in `PHASES_USED` (`"mesh"`, `"floor"`, `"shadow"`, `"particle"`; the example lists the first three): for those a renamed or missing engine drawing function fails the layout check, the others' unlinked functions are a note. `CHAINS` names the scene callbacks that call the engine's drawing (the example's `minimal_draw`). A game that draws through the engine's paths (scene objects, the instance tables, the shadow passes) has no pinned code; one with pinned per-object loops of its own lists them there too (the format: `tools/hot_game.py`, the demo's).
8. Check it as CI checks the example: both variants build without warnings, then, from PowerShell or a POSIX shell (`env` sets the variable inside the container):

   ```sh
   libdragon exec env HOT_GAME_FILE=games/mygame/hot_game.py python3 tools/hot_text.py build/games/mygame/debug/mygame-debug.elf
   libdragon exec env HOT_GAME_FILE=games/mygame/hot_game.py python3 tools/hot_data.py build/games/mygame/debug/mygame-debug.elf
   libdragon exec bash tools/check_boundary.sh build/games/mygame/debug --game-objects game
   ```

Gotchas:

- **The directory must be inside the repository**: the build runs in the libdragon container, which mounts the repository only. Not in `src/`, `assets/`, `build/`, `tools/`, `tests/`, `docs/`, `filesystem/` or `libdragon/`: the build stops with an error.
- **Two game directories with the same last part** (`a/racer`, `b/racer`) would share `build/games/racer/`: the build stops with an error naming the other one (`build/games/<name>/game.path`). Rename one.
- **`make clean` with `GAME=`** removes that game's build folder and ROMs (each variant's ROM name exactly, never another game's); without it, the demo's.
- **`BENCH=1`, `TOUR=1`, `SHOWCASE=1`** are the demo's boot modes: they set defines (`ENGINE_BOOT_BENCHMARK`, `ENGINE_TOUR`, `ENGINE_SHOWCASE`) its `src/main.c` reads, each in a build folder of its own; your game may read them too (the Tiny3D example's `TOUR=1` build checks itself unattended).
- **Sources stay inside the directory, in subdirectories not named like the engine's.** `GAME_SRCS` may list files deeper than one level (their objects and header dependencies follow), but not files outside the game's directory, and not under a subdirectory named like one of `src/` (`render/`, `scene/`, `scenes/`, `engine/`, `debug/`, `ui/`, ...): the cache-layout scripts select objects by the end of their path (`*render/floor.o`, `*scene/scene.o`), so such a file would be placed as the engine's. The build stops with an error for both. Your objects are built under `build/games/<name>/<variant>/game/`.
- **What every game's ROM still carries** (the engine's debug tooling and audio code, linked whatever the config): [GETTING_STARTED.md](GETTING_STARTED.md#4-start-your-own-game), at its end.

---

## Add a scene

**Files:** `src/scenes/<name>_scene.c/.h` (new), `src/main.c`, and `src/scenes/game_menu.c/h` to reach the scene from the Debug tab (the demo's scene list; no engine file). Background: [SCENE_SYSTEM.md](SCENE_SYSTEM.md). In a game of your own the files are yours: `examples/minimal/minimal_scene.c` is a whole scene with the Start menu.

A scene is a static `Scene` (`src/scene/scene.h`) whose callbacks the scene manager calls:

| Member | Used by | When |
|---|---|---|
| `on_init` | `scene_init()` | after the engine-wide state is put back to the game's defaults (fog, sky, grade, panorama, shading override, action names, rumble, floor colours: [SCENE_SYSTEM.md](SCENE_SYSTEM.md#what-a-scene-starts-from)), `scene_objects_init()` (no objects, empty collision and physics worlds), `mesh_placement_reset()` (the scene's meshes are placed from the geometry window's start), the engine's instance tables emptied, `lighting_init()`, `camera_init(&scene->camera, &CAMERA_DEFAULT)` and the declared textures are loaded ([SCENE_SYSTEM.md](SCENE_SYSTEM.md#initialization)) |
| `on_update` | `scene_update()` | every frame, after each active object's `on_update`, before the physics step, the body and collider sync, `camera_update()` and `collision_test_all()` |
| `on_draw` | `scene_draw()` | after the background (the sky, or a clear to `bg_color`) and the Z clear, before the engine draws the scene's objects (each visible object's mesh, or its `on_draw`) |
| `on_post_draw` | `scene_draw()` | after all object draws: particles, HUD, menu |
| `on_cleanup` | `scene_cleanup()` | before the declared textures are freed and `object_count` is zeroed |
| `texture_paths`, `texture_slots`, `texture_count` | `scene_init()`, `scene_cleanup()` | loaded before `on_init`, freed after `on_cleanup` (up to 16) |
| `inherit` | `scene_init()` | `SCENE_INHERIT_*` bits: engine-wide state this scene keeps from the scene before (0, the default: none) |
| `reset_requested` | `scene_manager_update()` | set it to request a soft reset |

A minimal scene (compare `src/scenes/benchmark_scene.c`):

```c
#include "my_scene.h"                  // Scene *my_scene_get(void); with ../scene/scene.h
#include "../render/mesh_defs.h"
#include "../render/floor.h"
#include "../input/action.h"
#include "../engine/util.h"             // ARRAY_LEN

enum { ACT_RESET = ACTION_GAME_FIRST };
static const ActionBinding my_bindings[] = { BIND(ACT_RESET, BTN_B) };
static ActionContext my_controls;

static void my_init(Scene *scene) {
    camera_init(&scene->camera, &CAMERA_DEFAULT);   // scene_init() did this already; set your own CameraConfig here
    mesh_defs_init();
    // A mesh and no on_draw: the engine draws the object, and its shadow in my_draw
    scene_add_object(scene, &SCENE_OBJECT(.position = {0.0f, 0.0f, 0.0f}, .scale = {40.0f, 100.0f, 40.0f},
                                          .mesh = mesh_defs_get_pillar(), .flags = SCENE_OBJ_CASTS_SHADOW));
    scene->lighting.shadow.mode = SHADOW_BLOB;
    action_context_init(&my_controls, "My Scene", 0, CTX_CONSUME, my_bindings, ARRAY_LEN(my_bindings));
    action_push_context(0, &my_controls);           // player 1's controls while the scene runs
}

static void my_update(Scene *scene, float dt) {
    (void)dt;
    // the engine polled the controllers before this update (input_poll)
    if (action_pressed(0, ACT_RESET)) scene->reset_requested = true;
}

static void my_draw(Scene *scene) {
    // the frame's camera and lighting: pinned copies of scene->camera and
    // scene->lighting that scene_draw() made (D35)
    floor_draw(scene_view_camera(), scene_view_light());
    scene_draw_shadows(scene);                      // the objects draw after on_draw
}

static void my_cleanup(Scene *scene) {
    (void)scene;
    mesh_defs_cleanup();
    action_pop_context(0, &my_controls);
}

static Scene my_scene = {
    .name       = "My Scene",
    .bg_color   = {0x20, 0x20, 0x30, 0xFF},
    .on_init    = my_init,
    .on_update  = my_update,
    .on_draw    = my_draw,
    .on_cleanup = my_cleanup,
};

Scene *my_scene_get(void) { return &my_scene; }
```

Steps:

1. In `on_init`, build everything the scene uses and reset every static it keeps: `on_init` runs again after each soft reset and each time the scene is entered.
2. Push the scene's controls in `on_init` and pop them in `on_cleanup` ([Add controls](#add-controls)). The engine polls the controllers before every update; the Debug shortcuts (D-Up, D-Down) work in every scene.
3. Draw 3D geometry in `on_draw` (the floor, the shadow pass, an instance table: [RENDERING.md](RENDERING.md#drawing-many-objects)), but don't clear the screen or draw the sky: `scene_draw()` already did. Objects with a mesh need no drawing code: the engine draws them after `on_draw`. Particles, text and the menu go in `on_post_draw`. Pass the renderers `scene_view_camera()` and `scene_view_light()`, not `&scene->camera` / `&scene->lighting`: `scene_draw()` copies the scene's camera and lighting there each frame, at a pinned D-cache colour (D35).
4. Free in `on_cleanup` everything `on_init` created: meshes, emitters, hand-loaded textures, the BGM. Free them at once: frames still queued for the RDP may read a texture or a `UiLayer` surface, and the engine keeps that memory until the RDP is past them (`texture_free_slot()`, `ui_layer_free()`, D43). Memory of your own that the RDP reads (a `sprite_t` you loaded yourself, a surface) goes through `engine_call_after_rdp()` ([ENGINE.md](ENGINE.md#frame-queue-phase-3-s2-d38)).
5. In `main.c` (at boot, or in `app_frame()`), include the header and switch with `scene_manager_switch(&scene_mgr, my_scene_get(), TRANSITION_FADE_BLACK, 3.0f)` (the speed is fade progress per second; `TRANSITION_CUT` switches at once).
6. To pick the scene from Debug → Scene: add a value to `GameScene` in `src/scenes/game_menu.h` (before `GAME_SCENE_COUNT`) and its name to `scene_names[]` in `game_menu.c` (a static assert keeps them the same length; `game_menu_init()` registers them with `debug_menu_set_scenes()`), and handle the value where `main.c`'s `app_frame()` calls `debug_consume_scene_request()` (it returns the chosen index once, -1 otherwise; anything unhandled goes to the Showcase). The scene the game boots into and comes back to is `GAME_SCENE_HOME` in `game_menu.h` (the valley with Tiny3D, the Showcase without; the item starts on it, and `main.c`'s `home_scene_get()` returns its `Scene`): to boot into your scene, point both at it. When `main.c` changes scene by itself, call `debug_menu_set_active_scene()` so the item follows, as `go_home()` does when a benchmark ends.
7. Check for leaks with Debug → Reset Soak: one warm-up reset and 10 measured soft resets of the current scene, then a `SOAK,...,delta=` log line that should read 0.

Gotchas:

- **The Start menu.** A scene offers it with the engine's menu driver, `src/ui/menu_driver.h`: four call sites and a scope, nothing scene-specific in the driver. The game set the driver up once at boot with its menu and its sounds (the demo in `game_menu_init()`, `src/scenes/game_menu.c`). The Showcase, the Legacy scene and the mesh viewer offer the menu; the viewer's is the shortest copy (`src/scenes/viewer_scene.c`). The scope is the list of options (`SettingId`; the demo's `SETTING_*` are in `src/scenes/game_settings.h`) the scene applies: every other option is greyed out while it runs. The demo's `GAME_MENU_SYSTEM_OPTIONS` are the ones no scene owns (frame rate, UI style, latency, rumble, VI filter, gamma, the Sound tab), applied by its `game_menu_apply_system()`; add the ones your scene reads itself (here Debug Text and Reset Scene), or pass `NULL, 0` to offer every option, as the Legacy scene does.

  ```c
  #include "game_menu.h"                                // the demo's: game_menu_apply_system()
  #include "game_settings.h"                            // the demo's options: SETTING_*
  #include "../engine/util.h"                            // ARRAY_LEN
  #include "../ui/menu.h"
  #include "../ui/menu_driver.h"

  // The scene's actions, prefixed: game_settings.h brings in the Legacy scene's ACT_*
  enum { MY_MENU = ACTION_GAME_FIRST, /* ... */ };
  static const ActionBinding my_bindings[] = { BIND(MY_MENU, BTN_START), /* ... */ };

  static const SettingId my_options[] = {                // what this scene applies
      GAME_MENU_SYSTEM_OPTIONS, SETTING_DEBUG_TEXT, SETTING_RESET_SCENE,
  };

  // on_init, after pushing the scene's controls
  menu_driver_begin(my_options, ARRAY_LEN(my_options)); // every option counts as changed: the first update applies them

  // on_update, first
  bool menu_open = menu_driver_update(MY_MENU, true);   // any player's Start opens it; that player drives it
  if (!menu_open && settings_trigger(SETTING_RESET_SCENE)) {
      scene->reset_requested = true;                     // Settings > Reset Scene
      return;
  }
  game_menu_apply_system();                              // the demo's system options (frame rate, sound, ...)
  if (menu_open) return;                                 // the scene's own buttons rest (animate on before this line if you like)

  // on_post_draw, last
  if (settings_bool(SETTING_DEBUG_TEXT) && !menu_driver_is_open()) { /* the scene's HUD (it rests under the menu) */ }
  menu_driver_draw();                                    // the menu over the HUD; frees its text cache once it closed

  // on_cleanup, first
  menu_driver_end();                                     // an open menu closes as Cancel
  ```

  A scene with the menu needs no exit of its own: the player leaves it through Debug → Scene, which `app_frame()` in `main.c` handles for every scene (the viewer had a Start-to-leave exit until S12c, `viewer_scene_finished()`; it is gone). A scene that keeps Start for itself has no menu, so the Debug tab (Scene, Reset Soak, RDP Check) is out of reach there, and it needs an exit the way `benchmark_scene_finished()` gives one (`main.c` polls it and returns to the home scene: the valley, the Showcase in a `T3D=0` build). Read the menu's options by `SettingId` with the typed accessors and apply them when they change (`settings_take()`), live while the menu is open: Cancel reverts the menu and so the scene ([MENU_SYSTEM.md](MENU_SYSTEM.md#integration-in-this-engine)). A game of your own replaces the two demo headers with its own (its options table and its system options): [Give your game its own options and Debug items](#give-your-game-its-own-options-and-debug-items).
- **Soft reset:** `scene->reset_requested = true` makes the next `scene_manager_update()` run `scene_cleanup()` and `scene_init()` and skip that frame's update. The menu keeps its values across the reset (the demo's Settings → Reset Scene uses this).
- **Camera dirty flag:** `camera_update()` rebuilds the matrices only when `camera.dirty` is set (every `camera_*` setter sets it) or in follow mode with a target. Code that writes `Camera` fields directly (`azimuth`, `fixed_position`, `follow_offset`) must set `scene->camera.dirty = true`, as `demo_update()` and `bench_update()` do.
- **Drawing is recorded, not sent.** The draw callbacks run as usual, but the engine records their RDP commands into a frame queue and hands it to the RSP whole at the end of the frame ([ENGINE.md](ENGINE.md), "Frame queue"). While `on_draw`, the objects' draws and `on_post_draw` run, don't call `rspq_wait()` or libdragon's deferred calls (they assert inside a queue); free a surface the RDP may still read with `engine_call_after_rdp(fn, arg)`. Freeing or replacing a texture slot needs no wait anywhere (it defers itself); a wait, if a scene still needs one, belongs in `on_update`.
- **What the engine resets for you** (Wave 5, F23): before every `on_init`, a switch or a soft reset, `scene_init()` puts the fog, the sky gradient, the panorama's haze range, the colour grade and its deferral, the shading override, the game's action names and the floor's colours back to the game's defaults (the state the run's first scene found), stops running rumble and empties the instance tables; the panorama is unloaded right after your `on_cleanup` (on a switch, its memory is back before the next `on_init`). Change them freely and leave them; to continue from the scene before (two sectors of one landscape), set `.inherit = SCENE_INHERIT_ATMOSPHERE` (or `_GRADE`, `_PANORAMA`, `_SHADING`, `_ACTION_NAMES`, `_RUMBLE`, `_FLOOR`) in the `Scene` ([SCENE_SYSTEM.md](SCENE_SYSTEM.md#what-a-scene-starts-from)). Set what every scene should share in `main()` before the first scene (it becomes the default).
- **What outlives the scene:** the player's system options (frame rate, pacing, the input sync, display, volumes), the music and sound effects, the particle system, the texture slots you loaded by hand, the players' context stacks and ports. Free and pop what you made, stop your music if the next scene should not hear it: the Legacy scene does all of it in `demo_cleanup()`. `texture_cleanup()` frees every slot, not only yours.
- `scene_add_object()` copies the `SceneObject` and returns -1 once the scene holds 32; the copy starts without a collider or body. Attach them with `scene_object_set_collider()` / `scene_object_set_body()`: the scene then moves the object with its body and the collider with the object, and removes both with the object ([SCENE_SYSTEM.md](SCENE_SYSTEM.md)). `SceneObject.data` must outlive the object: the demo keeps static pools (`object_data[]`, `billboard_data[]`). `world_offset` is stored but not read by the engine.
- **Flags, not index ranges.** Mark shadow casters and selectable objects with `SCENE_OBJ_CASTS_SHADOW` / `SCENE_OBJ_SELECTABLE`: `scene_draw_shadows()` draws the casters, `scene_find_object()` cycles a selection, and objects added later take part too (D20).
- **`on_draw` on an object is the exception** (a highlight, a billboard): it replaces the engine's draw of the mesh, a callback set on dozens of objects lands wherever the linker puts it, between every two draws, and its stack frame is not in the layout model unless your `hot_game.py` lists it: keep it small ([SCENE_SYSTEM.md](SCENE_SYSTEM.md#how-objects-are-drawn)).

---

## Add a mesh

**Files:** the scene or module that owns the mesh; for a shared built-in shape, `src/render/mesh_defs.c/.h` and `tests/host/test_mesh.c`. Background: [MESH_SYSTEM.md](MESH_SYSTEM.md). To generate the builder from a Blender model: [BLENDER_MCP.md](BLENDER_MCP.md).

The builder API is declared in `src/render/mesh.h` and implemented in `mesh_build.c`: `mesh_init` → `mesh_add_material` → for each face group `mesh_begin_group`, `mesh_add_vertex`, `mesh_add_triangle`, `mesh_end_group` → `mesh_finalize`. From `build_platform()` in `mesh_defs.c`:

```c
mesh_init(&platform_mesh);                          // zeroed, backface_cull = true
int mat = mesh_add_material(&platform_mesh, (Material){
    .type = MATERIAL_FLAT_COLOR,
    .texture_slot = -1,
    .base_color = {140, 100, 60}
});
for (int f = 0; f < 6; f++) {
    mesh_begin_group(&platform_mesh, mat);          // one group per flat face
    int base = platform_mesh.vertex_count;          // triangle indices are absolute
    for (int v = 0; v < 4; v++) {
        int vi = faces[f][v];
        mesh_add_vertex(&platform_mesh, (MeshVertex){
            .position = {verts[vi][0], verts[vi][1], verts[vi][2]},
            .normal = {normals[f][0], normals[f][1], normals[f][2]},
            .uv = {0, 0}
        });
    }
    mesh_add_triangle(&platform_mesh, base, base + 1, base + 2);   // counter-clockwise
    mesh_add_triangle(&platform_mesh, base, base + 2, base + 3);   // seen from outside
    mesh_end_group(&platform_mesh);
}
mesh_finalize(&platform_mesh);                      // bounds, group analysis, exact-size geometry
```

Steps:

1. Model around the origin at unit size. The object's transform places it: give a scene object the mesh (`SCENE_OBJECT(.mesh = &my_mesh, .position = ..., .scale = ..., .rotation = ...)`), and the engine draws it with `mat4_from_srt(scale, rotation, position)` (rotation Ry·Rx·Rz) in its pinned loop ([SCENE_SYSTEM.md](SCENE_SYSTEM.md#how-objects-are-drawn)); many copies go into an instance table (`instance_add(&my_mesh, pos, scale)`, [RENDERING.md](RENDERING.md#drawing-many-objects)). Drawing it yourself is `mesh_draw(mesh, &model, scene_view_camera(), scene_view_light())` in `on_draw`.
2. Wind every triangle counter-clockwise seen from outside, that is, from the side its normals point to.
3. Give each flat face its own group with one shared normal (the pillar has 10 groups: 8 sides and 2 caps).
4. Call `mesh_finalize()` after the last group, and `mesh_cleanup()` in `on_cleanup`. It gives each group a contiguous range of at most 32 vertices (`MESH_GROUP_MAX_VERTS`, the vertex cache's size), computes the bounds and analyses the groups, and moves everything drawing reads into one exact-size geometry block that starts with a draw header (`mesh->draw`). No material, vertex or triangle can be added afterwards.
5. For a built-in shape: a static `Mesh` and a `build_<shape>()` in `mesh_defs.c`, called from `mesh_defs_init()` and freed in `mesh_defs_cleanup()`, a getter in `mesh_defs.h`, and host checks in `tests/host/test_mesh.c`: `CHECK(count_bad_winding(mesh_defs_get_<shape>()) == 0);` in `test_mesh_winding()`, the expected planar-group count in `test_mesh_planar_groups()`, and the shape in the `shapes[]` lists (and their loop counts) of `test_mesh_finalize()`, `test_mesh_placement()`, `test_mesh_draw_header()` and `test_mesh_group_ranges()`.

`mesh_finalize()` (through `mesh_compute_bounds()`) runs `mesh_analyze_group()` on every group, and `mesh_draw()` treats the two kinds differently:

| | Planar group | Curved group |
|---|---|---|
| Condition | every vertex has the same normal and lies on one plane | anything else, e.g. the sphere's latitude bands |
| Back-face cull | once per group: is the camera in front of the group's plane? | per triangle: sign of the screen-space area (`mesh_screen_area2()`; negative = front) |
| Lighting (flat materials) | once per group, one prim colour | per triangle, from the average of its three vertex normals |

That is a flat material, the default: its vertex normals only decide the face or triangle normal. A material with `.shading = MATERIAL_SHADE_SMOOTH` (Gouraud) is lit once per vertex from its own normal, in either kind of group, and the RDP interpolates the colours; its planar groups are still culled once. Smooth shading needs shared vertices with averaged normals ([RENDERING.md](RENDERING.md#smooth-shading-gouraud)).

`backface_cull` is `true` after `mesh_init()`. Set it to `false` for double-sided surfaces (the billboard quad does): both sides are drawn, both are lit with the front normal, and projected shadows use every face. Set it before `mesh_finalize()`, which copies it into the draw header; a later change has no effect.

Gotchas:

- **Winding errors hide on planar groups**, which `mesh_draw()` and projected shadows both test with the group normal. On curved groups both use the screen winding, so a wrong winding shows up there as missing triangles and holes in the shadow. `count_bad_winding()` in `test_mesh.c` catches it on the host either way.
- **Limits.** 512 vertices, 1024 indices, 8 materials and 16 groups fail quietly while building: `mesh_add_vertex`, `mesh_add_material` and `mesh_begin_group` return -1, `mesh_add_triangle` drops the triangle, and after a failed `mesh_begin_group` triangles land in the previous group. The 32 vertices per group are enforced by `mesh_finalize()`: a group whose triangles use more is split, at a triangle boundary, into groups with the same material, and the vertices that several groups share are duplicated. A split that would need more than 16 groups or 512 vertices asserts in debug builds; in release the mesh draws nothing. When every group already uses a contiguous range of at most 32 vertices of its own (a builder that adds each group's vertices after its `mesh_begin_group()`, as `build_platform()` does), nothing is moved.
- **Forgetting `mesh_finalize()`** leaves `mesh->draw` NULL: `mesh_draw()` asserts in debug builds (`mesh_draw() before mesh_finalize()`) and draws nothing in release.
- **After `mesh_finalize()`**, `mesh_add_material`, `mesh_add_vertex` and `mesh_add_triangle` fail (assert in debug builds). Drawing reads only `mesh->draw`, so writing `mesh->materials[i]` has no visible effect: change a material with `mesh_set_material(mesh, i, mat)`, which updates the header's copy too (the billboards do it per draw). A `Mesh` copied by value draws through the original's header; a copy with geometry of its own needs its own header (Bench = Layout's copies, `build_layout_copies()`).
- Build arrays start at 16 vertices / 48 indices and double while building; `mesh_finalize()` replaces them with the one exact-size block.
- **Placement:** mesh data that shares D-cache sets with the render stack draws up to ~8 % slower (D26). `mesh_finalize()` places each block (draw header, face groups, materials, vertices, indices) at a fixed colour, packed from the start of a window clear of the stack and the pinned data ([MESH_SYSTEM.md](MESH_SYSTEM.md), "Geometry placement"). Since drawing reads nothing else from the `Mesh`, where the struct itself lives does not matter. Build a scene's meshes in `on_init`, after `scene_init()` has reset the placement, so they take the same colours after every boot and reset. Bench = Layout measures it.
- UVs are in texels of the texture they were made for (0–32 across a 32×32 sprite, 0–64 across a 64×32 one), and the slot of a `MATERIAL_TEXTURED` material must be loaded before the first draw (`texture_bind()` asserts in debug builds).

---

## Add a Blender mesh

**Files:** `assets/blender/<name>.blend`, `assets/meshes/<name>.json` (exported), the PNGs of its textures in `assets/`, and the scene that loads it. Background: [BLENDER_MCP.md](BLENDER_MCP.md#runtime-meshes) (export), [MESH_SYSTEM.md](MESH_SYSTEM.md#runtime-meshes-phase-3-s4) (format, rules, loader).

A runtime mesh is a ROM file, `rom:/meshes/<name>.mesh`, built from committed JSON; Blender is needed to author it, never to build.

1. Model it in Blender (Z up, around the origin at about unit size, front faces outward, Backface Culling on in every material) and save `assets/blender/<name>.blend`. Textures are Image Textures into the Base Color, saved as `assets/<texture>.png` (at most 4 KB of TMEM as RGBA16, each row padded to 8 bytes).
2. Export it with `tools/blender_mesh_export.py` in JSON mode (`"mode": "json"`, `out_path` = `assets/meshes/<name>.json`) and read its warnings: culling off, smooth and flat faces mixed. A group over 32 vertices is not a problem: the build splits it (next step).
3. `libdragon make`. `tools/mesh_build.py` checks the file and builds `filesystem/meshes/<name>.mesh`; there is nothing to register. A mistake stops the build with its place, e.g. `groups[2].triangles[5] [3 7 4]: wound clockwise ...`. Read its notes: a split group (how many groups and vertices it became) and a geometry block larger than the 2,560-byte colour window (how many vertices fewer would fit). Silence means the mesh fits; `libdragon exec python3 tools/mesh_build.py -v assets/meshes/<name>.json -o build/<name>.mesh` (the tools run in the container) prints its cost anyway ([MESH_SYSTEM.md](MESH_SYSTEM.md#what-happens-to-my-mesh-and-what-it-costs)).
4. Load it in the scene's `on_init` (after `scene_init()`, which resets the geometry placement) and free it in `on_cleanup`:

   ```c
   #include "../render/mesh_load.h"
   #include "../render/mesh_textures.h"
   #include "../debug/engine_debug.h"

   static Mesh         crate;
   static MeshTextures crate_tex;      // the sprites its materials name

   // on_init
   mesh_textures_init(&crate_tex, NULL);   // rom:/<name>.sprite into the free slots of 8-15
   MeshLoadStatus st = mesh_load(&crate, "rom:/meshes/crate.mesh", mesh_textures_resolve, &crate_tex);
   if (st != MESH_LOAD_OK) ENGINE_LOG("crate: %s\n", mesh_load_status_name(st));
   scene_add_object(scene, &SCENE_OBJECT(.mesh = &crate, .scale = {40, 40, 40}));   // the engine draws it
   // on_cleanup
   mesh_cleanup(&crate);
   mesh_textures_free(&crate_tex);
   ```
5. Check it in ares and on the A3D as for any mesh; Reset Soak must still show a zero heap delta.

Gotchas:

- **A failed load is quiet on screen:** the mesh is left empty and draws nothing. Check the status (the debug log also names the reason: `mesh_parse: checksum mismatch`). A file from an older or newer tool fails with `MESH_LOAD_VERSION`; rebuild it.
- **Textures come through a resolver.** The file names its textures; `mesh_textures_resolve()` loads each one on demand into a free slot of its range (8–15 by default) and `mesh_textures_free()` gives them back ([MESH_SYSTEM.md](MESH_SYSTEM.md#the-textures-of-a-runtime-mesh)); a game with a fixed slot plan passes a resolver of its own that returns the slots it loaded. An unresolved texture draws flat in the material's base colour, with a warning in the log (the engine's resolver also logs a `MESH_TEX` row per request), and the load succeeds.
- **The JSON is generated:** fix the model and export again rather than editing it, except for the four built-in shapes, which the host tests write from `mesh_defs.c` (MESH_SYSTEM.md).
- `make` rebuilds a `.mesh` when its JSON, the tool or `mesh.h` changes, not when a texture's PNG does: after resizing a texture, `touch` the JSON so the size is checked again.
- One back-face flag per mesh: materials that disagree fail the build. Split a double-sided part into its own object.
- **Size:** a mesh's geometry block (about 32 bytes per vertex, 6 per triangle, 48 per group) up to 2,560 bytes shares memory with the scene's other meshes and draws at full speed; up to ~3 KB it gets memory of its own; beyond that it can draw slower (the note says so). LOD levels and props of a scene are cheapest small: meshes loaded one after another share pages, so the scene pays the 1.3 KB in front of the colour window once per 2.5 KB of geometry, not once per mesh.
- **Groups over 32 vertices** are split into parts grown over adjacent triangles, seam vertices copied once per part (no visible seam with smooth shading). The build fails only at 16 groups or 512 vertices after the split, and its error says what to reduce.
- `shading: "smooth"` is lit per vertex (Gouraud, Phase 3 S5): it needs shared vertices with averaged normals (Blender's Shade Smooth), or it looks flat. Look at it in the viewer with C-Right (all flat) as the A/B; a mesh drawn at a non-uniform scale lights its smooth groups in world space, which costs more per vertex ([RENDERING.md](RENDERING.md), "Smooth shading").

---

## Draw many objects

**Files:** your scene. Background: [RENDERING.md](RENDERING.md#drawing-many-objects) (the layouts, their limits and cost), [SCENE_SYSTEM.md](SCENE_SYSTEM.md#how-objects-are-drawn) (scene objects).

The engine draws objects through its own pinned loops, so a scene with dozens of meshes writes no pinned code and adds nothing to its `hot_game.py`. Choose by what the objects need:

| The objects | Use | At most |
|---|---|---|
| move, collide, have behaviour | scene objects: `SCENE_OBJECT(.mesh = ..., ...)` with no `on_draw`; shadows with `scene_draw_shadows(scene)` | 32 per scene, with every other object |
| scenery without rotation (grids, rows, forests) | the position table: `instance_add(mesh, position, scale)`, `instance_draw()`, `instance_draw_shadows()` | 64 (a shadow pass reads 48 at fixed colours) |
| rotated or animated props | the matrix table: `instance_matrix_add(mesh, &model)`, `instance_matrix_draw()`; shadows from a list of your own | 22 |

Steps, for a table:

1. **Fill it in `on_init`** (`scene_init()` has emptied it): `instance_add()` or `instance_matrix_add()` per object; both return the entry's index, or -1 when the table is full or the mesh is NULL (debug builds log it once). A scene uses one of the two layouts: filling one empties the other.
2. **Change it in `on_update`:** a moving entry's `instance_get(i)->position`, a matrix written in place (`mat4_from_srt(instance_matrix_model(i), ...)`), a level of detail with `instance_set_mesh()` / `instance_matrix_set_mesh()` (the mesh field is const elsewhere: a NULL mesh would crash the drawing loop). Group by texture with `instance_order_by_texture()` here, once at setup or every update ([TEXTURES.md](TEXTURES.md#draw-order-by-texture)).
3. **Draw it in `on_draw`**, with the frame's camera and lighting: first, if any mesh is translucent, `instance_order_back_to_front(scene_view_camera())` (the camera is final only now; never call `camera_update()` yourself for it); then the floor, the shadows (`instance_draw_shadows()`, nothing while `shadow.mode` is off), the table. Scene objects draw after `on_draw`.
4. **Free meshes after the table lets go of them:** an entry keeps its mesh pointer. In `on_cleanup` nothing more draws, so free them there; during the scene, `instance_truncate()` or `instance_clear()` before `mesh_cleanup()` of a mesh an entry names.
5. **In your `hot_game.py`:** nothing for the loops (they are the engine's roots); `"shadow"` in `PHASES_USED` once you draw shadows, and your `on_draw` callback in `CHAINS` for the phases it calls ([Start a new game](#start-a-new-game), step 7).

A ring of pillars that stand still, matrices built once, and a pyramid turning in the middle:

```c
#include <math.h>
#include "../scene/scene.h"
#include "../render/instance.h"
#include "../render/mesh_defs.h"
#include "../render/floor.h"

static int   spinner;                       // the pyramid's entry in the matrix table
static float spin;

static void ring_init(Scene *scene) {
    (void)scene;
    mesh_defs_init();                       // mesh_defs_cleanup() in on_cleanup
    for (int i = 0; i < 8; i++) {
        int e = instance_matrix_add(mesh_defs_get_pillar(), NULL);
        if (e < 0) break;
        float a = i * 0.7853982f;           // 45 degrees apart
        mat4_from_srt(instance_matrix_model(e), &(vec3_t){20.0f, 80.0f, 20.0f}, 0.0f, a, 0.0f,
                      &(vec3_t){300.0f * cosf(a), FLOOR_Y + 80.0f, 300.0f * sinf(a)});
    }
    spinner = instance_matrix_add(mesh_defs_get_pyramid(), NULL);
    spin = 0.0f;
}

static void ring_update(Scene *scene, float dt) {
    (void)scene;
    spin += dt;
    mat4_t *m = instance_matrix_model(spinner);       // NULL if the add failed
    if (m) mat4_from_srt(m, &(vec3_t){60.0f, 80.0f, 60.0f}, 0.0f, spin, 0.0f,
                         &(vec3_t){0.0f, FLOOR_Y + 80.0f, 0.0f});
}

static void ring_draw(Scene *scene) {
    (void)scene;
    const Camera *cam = scene_view_camera();
    const LightConfig *light = scene_view_light();
    floor_draw(cam, light);
    instance_matrix_draw(cam, light);
}
```

Gotchas:

- **Indices move when you order:** `instance_order_*()` moves entries, so an index kept from `instance_add()` (the `spinner` above) names another entry afterwards. A table you order keeps a mesh-to-entry lookup of its own, or finds its entries again after each order.
- **A table and scene objects in one scene:** the table draws in `on_draw`, before the objects, which matters only for translucency ([RENDERING.md](RENDERING.md#the-draw-order)).
- **A per-object `on_draw` callback** on dozens of scene objects is the slow case the engine's paths avoid: it lands wherever the linker puts it. Keep callbacks for the few objects that need more than their mesh, and keep their stack frames small: a callback's frame is not in the layout model unless your `hot_game.py` lists it (`"mesh": [["scene_draw_objects", "my_callback"]]`; [SCENE_SYSTEM.md](SCENE_SYSTEM.md#how-objects-are-drawn)).

---

## Draw with Tiny3D in a scene

**Files:** your game's `game.mk` (one line) and the scene that draws; no engine file. Background: [RENDER_PATHS.md](RENDER_PATHS.md) (what Tiny3D costs against the CPU path, mixing the paths in one frame, the matrix ring), [MODELS.md](MODELS.md) (the model API, the pass's options, the fog and light bridges); the whole of a scene that does it: `examples/t3d/example_scene.c`.

1. **Switch Tiny3D on** for the game: `GAME_T3D := 1` in its `game.mk` when every build draws with it; `GAME_T3D_DEFAULT := 1` (first in the `game.mk`) when the game keeps a build without it, as the demo does: its Tiny3D scenes inside `#if ENGINE_T3D`, its other scenes working in both, `make T3D=0` the build without (`-plain`); or `make T3D=1` to try it on a game that does not need it (`-t3d`); the next recipe has the details. A checkout without the submodule needs `git submodule update --init external/tiny3d` first ([SETUP.md](SETUP.md#tiny3d-the-second-render-path)). The first build also builds Tiny3D.
2. **Include `model/model.h`** in the scene's file. It brings the module's API and Tiny3D's headers, which only the module and your game's files can see; never include them from an engine directory.
3. **In `on_init`: `model_start()`**, then load your models (`model_load()`, the next recipe) or build your own geometry and record its commands. Tiny3D vertices (`T3DVertPacked`, two per entry; `t3d_vertbuffer_get_pos()` and the other accessors) go into memory the RSP can read: `malloc_uncached()`, checked for NULL. Record a block with `rspq_block_begin()`, `t3d_vert_load()`, `t3d_tri_draw()` / `t3d_quad_draw_unindexed()`, `rspq_block_end()`: only here, never in draw code (libdragon refuses to build a block while a frame records). One `t3d_vert_load()` takes 1 to 70 vertices (`T3D_VERTEX_CACHE_SIZE`).
4. **In `on_draw`, first:** `if (model_pass_begin(scene_view_camera(), scene_view_light())) { ...; model_pass_end(); }`, or `model_pass_begin_ex(cam, light, &MODEL_PASS_OPTS(...))` for options: `NULL` as the light for an unlit pass (baked vertex colours), `.fog = false`, `.point_lights = false`, `.dither = MODEL_DITHER_SQUARE`, `.antialias = MODEL_AA_STANDARD`, `.cull` ([MODELS.md](MODELS.md#5-the-pass-and-its-options)). Inside: models (`model_draw()`, `model_draw_objects(scene)`), and blocks of your own with a matrix from `model_frame_matrix()` (NULL: skip the object), written with `model_matrix_srt()` / `model_matrix_st()` (the engine's rotation order) or a Tiny3D builder, then `t3d_matrix_push(m)`, `rspq_block_run(block)`, `t3d_matrix_pop(1)`. Then the CPU path: the floor, your tables; scene objects draw after `on_draw`.
5. **Translucent Tiny3D drawing** comes after every opaque surface: scene objects flagged `SCENE_OBJ_TRANSLUCENT`, or a pass of your own in `on_post_draw` before the HUD ([RENDER_PATHS.md](RENDER_PATHS.md#5-mixing-the-paths-in-one-scene)).
6. **In `on_cleanup`:** `model_free()` your models, free what you allocated through `engine_call_after_rdp()` (frames still queued run the block and read the vertices), then `model_release()`.
7. **In your `hot_game.py`:** nothing for Tiny3D (the module is cold code, run a few times a frame); `CHAINS` names the callback that draws the CPU path's floor or table after the pass, as before.

Gotchas:

- **One pass, or a few, per frame.** Each pass sets the RDP mode and ends by invalidating TMEM, so the CPU path's next texture is uploaded again; `MODEL_PASSES_PER_FRAME` (4) is the most a frame may begin, and each model scene object with translucent parts takes one.
- **A matrix that changes is never rewritten in place.** The RSP reads it frames after you wrote it: take a new slot from `model_frame_matrix()` every frame. A matrix that never changes: `model_matrix_alloc()`, written once, freed with `model_matrix_free()`.
- **More than 128 moving objects a frame:** raise `MODEL_FRAME_MATRICES` (`-DMODEL_FRAME_MATRICES=256` in `CFLAGS`, a clean build; 64 B × 3 frames per slot).
- **Tiny3D's draw flags** are the pass's after every `model_pass_begin()` and after every `model_draw()`; a block of your own that sets others sets them back before it ends, or the next block draws with them. **The prim, env and blend colours are not:** a model's materials set them and nothing restores them (libdragon's mode stack does not hold colours), so a block of your own drawn after a model sets the colours its combiner reads ([MODELS.md](MODELS.md#4-drawing)).
- **A matrix of your own** (not from `model_frame_matrix()` or `model_matrix_alloc()`) lies in uncached memory (`malloc_uncached()`) or is written back with `data_cache_hit_writeback()` before the frame ends: the RSP reads RDRAM, not the CPU's cache.
- **The scene's fog and point lights reach Tiny3D by default.** A pass of distant scenery may leave the point lights out (`.point_lights = false`): each costs the RSP time per vertex.
- **Coplanar surfaces of the two paths z-fight**; their depths agree to about 1.5 world units at 450.

---

## Switch Tiny3D on or off

**Files:** the game's `game.mk` (one line), the files of the scenes that draw with Tiny3D, and the code that picks the game's first scene. No engine file. Background: [RENDER_PATHS.md](RENDER_PATHS.md#4-switching-tiny3d-on) (the three settings, the build folders and ROM names); the demo does all of it (`src/scenes/game.mk`, `src/scenes/valley_scene.c`, `src/scenes/game_menu.h`, `src/main.c`).

1. **Choose the setting** in the game's `game.mk`:
   - nothing: Tiny3D off; `make T3D=1` builds the game with it beside its plain build (`-t3d`), for a try;
   - `GAME_T3D := 1`: on in every build, for a game whose code draws with Tiny3D everywhere (`examples/t3d`; `T3D=0` and `T3D=1` on its command line stop with an error);
   - `GAME_T3D_DEFAULT := 1`, **the first setting in the file**: on unless the command line says `T3D=0`, which builds the game without it beside the default (`-plain`). For a game that draws with Tiny3D but keeps a build of the CPU path alone, as the demo does.
2. **Compile the Tiny3D scenes only with it** (`GAME_T3D_DEFAULT`): `#if ENGINE_T3D` around the whole file of a scene that draws with Tiny3D, and around its entries in the game's lists. Never `#ifdef ENGINE_T3D`: the Makefile defines it in every build, 0 or 1. The demo's scene list:

   ```c src/scenes/game_menu.h
   typedef enum {
       GAME_SCENE_SHOWCASE,
       GAME_SCENE_BENCHMARK,
       GAME_SCENE_VIEWER,
       GAME_SCENE_LEGACY,
   #if ENGINE_T3D
       GAME_SCENE_VALLEY,
   #endif
       GAME_SCENE_COUNT
   } GameScene;
   ```

   Scenes that draw with the CPU path alone compile in both builds, unchanged.
3. **Pick the first scene by the switch**, the demo's way: a home scene in the menu's list and the `Scene` it names, changed together.

   ```c src/scenes/game_menu.h
   #if ENGINE_T3D
   #define GAME_SCENE_HOME GAME_SCENE_VALLEY
   #else
   #define GAME_SCENE_HOME GAME_SCENE_SHOWCASE
   #endif
   ```

   ```c src/main.c
   static Scene *home_scene_get(void) {
   #if ENGINE_T3D
       return valley_scene_get();
   #else
       return showcase_scene_get();
   #endif
   }
   ```
4. **Models and their code go with it:** a build with Tiny3D off packs none of the game's `<assets>/models/*.glb` (the build prints a note), so a call of `model_load()` lies inside `#if ENGINE_T3D` too. Menu rows a Tiny3D scene alone applies are compiled only with it (the demo's three Environ rows).
5. **Build both settings**: `libdragon make GAME=<dir>` and `libdragon make GAME=<dir> T3D=0` for a game with `GAME_T3D_DEFAULT := 1` (`T3D=1` instead for a game whose default is off), as CI builds the demo both ways (`libdragon make`, `libdragon make T3D=0`). A build with Tiny3D needs the submodule (`git submodule update --init external/tiny3d`); the plain build does not.

Gotchas:

- **`GAME_T3D_DEFAULT` comes first in the `game.mk`**, before any line that names `$(BUILD_DIR)` or `$(DEBUG_FS)`: the build folder's name depends on it.
- **Compare like with like.** The two builds share the pinned layout, but a build with Tiny3D moves most cold code and data: compare a ROM only with an anchor built with the same setting (the demo's default measured 0 to +3.1 % over its `T3D=0` build in Bench = All, +1.1 to +3.9 % in Bench = UI, [BENCHMARKS.md](BENCHMARKS.md) "Phase 4 · V1").
- **Switched on and never called, Tiny3D costs nothing**: the module and Tiny3D are archives, so such a build is its plain twin byte for byte (CI checks it on the minimal game). Called, the demo pays +32 KB of static RAM and +16 KB of ROM, and 26.1 KB of heap per scene that draws with it ([RENDER_PATHS.md](RENDER_PATHS.md#1-the-two-paths-in-one-table)).
- `T3D_KEEP=1`, `BENCH_KIND=T3D` and the demo's `VALLEY=1` need Tiny3D: with `T3D=0` they stop with an error.

---

## Add a Tiny3D model from Blender

**Files:** `<assets>/models/<name>.glb` (exported, committed), its textures `<assets>/<texture>.png` with `.mksprite` sidecars, optionally `<assets>/models/budget.json`, the `.blend` or a script that builds it (`<assets>/blender/`), and the scene that draws it. No engine file. Background: [ASSET_PIPELINE.md](ASSET_PIPELINE.md) (the pipeline, the checker's rules, the budget, units), [BLENDER_SETUP.md](BLENDER_SETUP.md) (Fast64, the template, the export script), [MODELS.md](MODELS.md) (loading and drawing); the whole of it for two models: `examples/t3d/` (`assets/blender/lantern.py` and `pane.py`, `assets/models/*.glb`, `example_model.c`).

1. **Blender with Fast64** ([BLENDER_SETUP.md](BLENDER_SETUP.md#installing-fast64)). Start from the template (`assets/blender/model_template.py`, run in Blender): its four materials are set up for the engine (1-cycle, fog off, every tile field set). One Blender unit is 64 engine units; model around the origin, Z up.
2. **Textures:** PNGs at the top of the game's assets folder, each with a sidecar `<name>.mksprite` (`--format CI4`), loaded into Blender from there; a side that repeats or scrolls is a power of two; a material's textures fit 4 KB of TMEM ([ASSET_PIPELINE.md](ASSET_PIPELINE.md#textures)).
3. **Export** with `tools/blender_model_export.py` (GUI: select and Run Script; batch: `-- --out <assets>/models/<name>.glb --object <name>`). It fixes what Fast64 leaves unset, refuses what would fail, and checks the file; save the `.blend` afterwards to keep its fixes.
4. **Build** with Tiny3D on (`GAME_T3D := 1` or `GAME_T3D_DEFAULT := 1` in the game's `game.mk`, or `make T3D=1`). The build prints a `MODEL` row per model; an error names the object, the material and the setting. Optionally add `<assets>/models/budget.json` to hold the game to a budget ([ASSET_PIPELINE.md](ASSET_PIPELINE.md#8-the-budget-file)); a translucent material needs `translucent_materials` above 0 there.
5. **Load** in `on_init` after `model_start()`: `model_load(&model, "rom:/models/<name>.t3dm")` into a `Model` in static storage, or one set to `MODEL_EMPTY` first (false: an empty model that draws nothing, the reason logged once). Never copy a loaded `Model`: pass a pointer. Scroll a material if you like: `model_set_scroll(&model, model_material_find(&model, "<material>"), s, t)`.
6. **Draw** in the pass: `model_draw(&model, matrix)` with a matrix of its own (`model_matrix_alloc()` + `model_matrix_srt()`, for a prop that never moves) or this frame's (`model_draw_srt()`); its translucent parts with `model_draw_translucent()` after every opaque surface. Or make it a scene object: `scene_add_object(scene, &SCENE_OBJECT(.position = p, MODEL_OBJECT(&model)))` and `model_draw_objects(scene)` in the pass; flag it `SCENE_OBJ_TRANSLUCENT` when it has translucent parts. Many copies of it: an instance table (the recipe "Draw many copies of a Tiny3D model" below). A large model the camera moves through: a scenery (the recipe "Build a large environment on Tiny3D" below), or `model_draw_part_list()` with parts you choose yourself ([MODELS.md](MODELS.md#11-parts-bounds-and-statistics)).
7. **Free** in `on_cleanup`: `model_free(&model)` (and `model_matrix_free()`), before `model_release()`.
8. **Look at it** in the mesh viewer of a Tiny3D build (Debug → Scene = Viewer: counts, load time, heap, box; C-Right lit or unlit; [VIEWER.md](VIEWER.md)), in ares (the debug ROM, Reset Soak 0 bytes) and on the console.

Gotchas:

- **The model is in world units already:** draw it with a scale of 1. Its origin is Blender's world origin (`--origin object`: the first object's).
- **The pass decides fog and lighting:** a fogged scene fogs every model material; Fast64's fog and lighting switches are not read. Bake light into vertex colours (`Col`) and draw such scenery in an unlit pass. A sun whose `sun_color` × `sun_intensity` passes 1 is clamped on Tiny3D (the CPU path is not), and a point light farther than 8,191 units from the camera or with a radius above about 6,300 is clamped too ([MODELS.md](MODELS.md#7-the-light-bridge)).
- **Not yet:** skinned or animated models (Phase 5). Shadows and colliders: the two recipes below. Translucent parts are sorted back to front within one scenery or one instance table, not between separate draws.
- **Two textures in a material:** 2 Cycle; both non-CI, or one CI file in both slots; a CI texture with a non-CI one is refused (the RDP's palette mode would be the second one's). Every other material class: [Add a material class to a model](#add-a-material-class-to-a-model).
- **A build without Tiny3D** skips the game's models with a note and packs none of them.

---

## Give a model a shadow

**Files:** a proxy mesh (`<assets>/meshes/<name>_proxy.json`, exported from Blender, committed) or none (a box proxy made in code), and the scene that draws. No engine file. Background: [MODELS.md](MODELS.md#15-shadows-of-models) (blobs, proxies, the units rule, sloped ground), [LIGHTING.md](LIGHTING.md#shadows) (the shadow pass, its settings and costs; on other ground: [LIGHTING.md](LIGHTING.md#shadows-on-other-ground)); the whole of it: `examples/t3d/` (`example_model.c`, `example_world.c`, `assets/blender/lantern_proxy.py`).

1. **Decide blob or projected.** A blob (a dark square sized from the model's box) costs two triangles and needs no asset; a projected shadow draws the shape of a proxy along the sun, costs per proxy triangle, and needs the proxy. The scene's `ShadowConfig.mode` (`SHADOW_BLOB`, `SHADOW_PROJECTED`, set in `on_init` on `scene->lighting.shadow`) picks for the scene's pass; a caster without a proxy is a blob in both.
2. **A proxy, for a projected shadow:** in Blender a closed, low-polygon copy of the model (the Decimate modifier on a duplicate, or a few boxes), its material's Backface Culling on, shaded smooth, **no transform of its own** (Object › Apply › All Transforms), exported with `tools/blender_mesh_export.py` in JSON mode **at `--scale` = `MODEL_SCALE`** (64): `-- --object <proxy> --json --name <name>_proxy --scale 64 --out <assets>/meshes/<name>_proxy.json`. `make` builds it into `rom:/meshes/<name>_proxy.mesh`. Load it in `on_init` with `mesh_load(&proxy, "rom:/meshes/<name>_proxy.mesh", NULL, NULL)`; free it with `mesh_cleanup()` in `on_cleanup`. No asset: `model_shadow_box(&proxy, &model, MODEL_SHADOW_WHOLE)`, a box around the model.
3. **A model scene object:** `.flags = SCENE_OBJ_CASTS_SHADOW, .mesh = &proxy` in its `SCENE_OBJECT(..., MODEL_OBJECT(&model))`; the mesh is never drawn. Then the scene's shadow pass in `on_draw`, after the floor: `scene_draw_shadows(scene)` (on the floor) or `shadow_ground_draw_scene(scene, &ground)` (on other ground, step 5).
4. **A model drawn with a matrix of yours:** keep the float matrix beside the fixed-point one (`mat4_from_srt(&world, &scale, rot.x, rot.y, rot.z, &pos)` with the values `model_matrix_srt()` got); in a shadow pass (`shadow_begin(cam, light)` ... `shadow_end()`, after the floor): `ShadowCaster c; if (model_shadow_caster(&c, &model, MODEL_SHADOW_WHOLE, &proxy, &world)) shadow_draw_projected(cam, light, &c);` (or `shadow_draw_blob()`, `shadow_draw_grounded()`).
5. **On ground other than the floor** (a height field, a box top): register the ground in the scene's collision world (`collision_add_heightfield()`, on `COLLISION_LAYER_ENV`), make a `ShadowGroundConfig` with `SHADOW_GROUND_CONFIG(.find = shadow_ground_world, .ctx = &scene->collision)`, and draw the ground before the shadows. Blobs lie in its slopes; projected shadows lie on the level of the ground under the caster (use blobs on slopes).
6. **Check it:** the shadow under the model, the right size and place (a proxy at the wrong scale is 1/64 of it, or offset), in ares and with the RDP validator on (Debug tab); the shadow's cost: `shadows_us` on the Profile page, the example's `T3D_SHADOW_COST` rows for figures per caster.

Gotchas:

- **The blob's size** follows `ShadowConfig.blob_radius` (80 by default, the demo's world) times the caster's bound over 80, clamped to 0.5–2 ×: for small models lower `blob_radius` (the example: 36).
- **Shadows are drawn after the ground and before the CPU path's objects**, depth-tested: a model drawn in the Tiny3D pass before them hides the part of its shadow behind it. Drawn before the ground, the ground covers them.
- **The decal depth mode** (`floor_shadow_decal()`) suits the floor only: ground shadows want the default offset mode.
- **Instance tables and sceneries** have no shadow call: loop over your own placements with `model_shadow_caster()`.

---

## Blend a scene's shadows

**Files:** the scene that draws its shadows; no engine file, no asset. Background: [LIGHTING.md](LIGHTING.md#blended-shadows) (the calls, `ShadowBlend`, overlapping pieces, soft blobs, the costs, what needs pinned code); the whole of it: `examples/t3d/example_world.c` (its Start menu's Shadow Style) and the valley's styles (`make VALLEY=1 VALLEY_SHADOW=<n>`, `src/scenes/valley_fx.c`, [SHOWCASE2.md](SHOWCASE2.md#blended-shadows-sh1-2026-12-06)).

1. **Build the blend** in static storage with `SHADOW_BLEND(...)`, the defaults and the fields you change; the example keeps one per style:

    ```c examples/t3d/example_world.c
    static const ShadowBlend style_blend[SHADOW_STYLE_COUNT] = {
        [SHADOW_STYLE_BLEND] = SHADOW_BLEND(),
        [SHADOW_STYLE_ONCE]  = SHADOW_BLEND(.once = true),
        [SHADOW_STYLE_SOFT]  = SHADOW_BLEND(.once = true, .soft = true),
        [SHADOW_STYLE_FADED] = SHADOW_BLEND_FADED(FADE_START, FADE_END, .once = true, .soft = true),
    };
    ```

    `.once` for projected proxies of several pieces seen from above (each pixel darkened once per plane; it does nothing in low views: [Overlaps](LIGHTING.md#overlaps)), `.soft` for soft blobs in `SHADOW_BLOB` mode, `.strength_lo` / `_hi` for how dark Shadow Dark's range is.
2. **Scene objects on the ground** (`shadow_ground_casters()`, `shadow_ground_draw_scene()`): put the blend into the ground config; `NULL` is the hard grey again:

    ```c examples/t3d/example_world.c
    void example_shadow_style(int style) {
        ground.blend = example_shadow_blend(style);
    }
    ```

    The call leaves the pass blended, so the shadows drawn after it in the same pass (the example's lantern) are blended too; `shadow_pass_hard(cam, light)` goes back to the grey.
3. **Casters of your own** (a proxy with a matrix of yours, a list of blobs): in your pass, `shadow_begin(cam, light)`, then `shadow_pass_blend(light, &blend)` before the ones to blend, `shadow_pass_soft(light, &blend)` before `shadow_draw_blob_soft()` calls, `shadow_pass_hard(cam, light)` before hard ones, `shadow_end()`: LIGHTING.md's `my_shadows()`. Group the casters by style: each switch is a mode change.
4. **The engine's pinned caster loops** (`scene_shadow_casters()`, `instance_shadow_casters()`) take no blend: call them yourself, `shadow_begin(cam, light); shadow_pass_blend(light, &blend); scene_shadow_casters(scene, cam, light); shadow_end();`, in place of `scene_draw_shadows()`. **Not tried in SH1.** In your `hot_game.py`, list every function of yours between `on_draw` and the loop in the `"shadow"` chain (`CHAINS = {"shadow": [["my_draw", "my_shadows"]]}`): `tools/hot_data.py` adds the engine wrapper's frame (`scene_draw_shadows`, 56 bytes in the debug build) on top, so its model of the loop's stack is then that much deeper than the real one, never shallower.
5. **Check it:** the ground's texture through the shadows, in ares and with the RDP validator on (Debug tab; a blended or soft pass must be clean past the validator's first frame); `shadows_us` on the Profile page against the hard pass.

Gotchas:

- **Build every `ShadowBlend` with `SHADOW_BLEND()`.** It names the blended loop the scene-level calls run (`.casters`); a blend filled field by field has none, and its casters are drawn hard (debug builds log it once). A game that never builds a blend links none of the blend code.
- **Crossing shadows of two casters still darken twice**, and so do the overlapping pieces of one proxy where `.once` fails (low views): [Overlaps](LIGHTING.md#overlaps) has the remedies and what they cost.
- **Shadows are not fogged**: a blended shadow deep in fog darkens the fog's colour; keep shadows within the fog's near distance.
- **Only `shadow_draw_blob_soft()` draws in `shadow_pass_soft()`'s mode**: the other draw functions' triangles carry no shade, which the RDP validator reports.

---

## Fade shadows in by distance

**Files:** the scene that draws its shadows; no engine file, no asset. Background: [LIGHTING.md](LIGHTING.md#fade-by-distance) (the factor, `shadow_pass_fade()`, the band, the costs); the whole of it: the Tiny3D example's Faded style (`examples/t3d/example_world.c`) and the valley's fade (`src/scenes/valley_fx.c`, `valley_fade()`; [SHOWCASE2.md](SHOWCASE2.md#shadows-near-and-far-sh2-2026-12-07)).

1. **Blend the shadows first** ([the recipe above](#blend-a-scenes-shadows)): a hard shadow cannot fade (its grey replaces the ground whatever its alpha). If the scene must stay hard, lengthen its range instead, or accept the pop.
2. **Choose the band**: `fade_end` is the range (no shadow past it), `fade_start` where the fade begins. The valley fades over the last 35 % of its 24 units (`SHADOW_FADE_FROM` 0.65): a lantern's shadow grows in over about one and a half lantern spacings.
3. **Scene objects on the ground:** build the blend with `SHADOW_BLEND_FADED(900.0f, 1500.0f, .once = true)` (the band, then the fields as in `SHADOW_BLEND()`) and put it in the ground config's `.blend`; `shadow_ground_casters()` and `shadow_ground_draw_scene()` fade every caster and skip those past the end. A band written into a `SHADOW_BLEND()` blend is ignored: that macro names the plain blended loop, so a game that never fades links none of the fade code.
4. **Casters of your own:** in the blended (or soft) pass, before each caster's draw, `f = shadow_fade_factor(dist2, start, end)` from its squared distance to the camera, then `if (!shadow_pass_fade(light, &blend, f)) continue;` (LIGHTING.md's `my_faded_shadows()`). Pass the blend the pass was set with (`NULL` means `SHADOW_BLEND()`'s defaults). A caster you know to be inside the band's start can skip both calls once the full strength is back in force: the valley tests its squared distance against `start²` first and pays one compare for the near casters.
5. **Check it:** walk toward a row of casters: each shadow should grow in, not appear. In a build with the RDP validator on, the faded pass is as clean as the blended one (a colour command is all it adds).

Gotchas:

- **The pass's strength stays faded after the last caster** in a pass of your own: `shadow_pass_fade(light, &blend, 1.0f)` (or `shadow_pass_blend()`) before drawing anything else in it. The scene-level calls put the full strength back.
- **Sort or group casters by distance if you can**: a colour command is issued only when the strength changes.
- **A game that switches casters between a blob and a projection by distance** (the valley projects its eight nearest) still shows that switch as a change of shape; the fade does not hide it.

---

## Keep a long shadow whole beside the camera

**Files:** the scene that draws its projected shadows; no engine file. Background: [LIGHTING.md](LIGHTING.md#long-shadows-beside-the-camera) (why the pinned projection drops triangles, the rule, the costs); the whole of it: the Tiny3D example's clip stop (`examples/t3d/example_check.c`, `clip_stop_shadow()`) and the valley's clip (`src/scenes/valley_fx.c`, `valley_fx_shadows()`).

1. **Your own casters:** replace `shadow_draw_projected(cam, light, &c)` by `shadow_draw_projected_auto(cam, light, &c)`, and `shadow_draw_projected_at(..., plane_y, lift)` by `shadow_draw_projected_at_auto(...)`. Nothing else changes: same arguments, same pass, same modes. A shadow wholly in front of the camera still goes through the pinned call (plus a test of its bounding sphere's shadow).
2. **A caster drawn in several calls** (a proxy in pieces, each at its own lift or depth bias): decide once per caster, not per piece. `shadow_clip_test_prepare(&t, cam, light)` once a frame (keep the `ShadowClipTest` with the frame's state), then per caster `clip = shadow_clip_test_needs(&t, &centre, radius, plane_y, plane_lift, slack)` with the whole proxy's world sphere, the pieces' middle plane and `slack` half their spread, and every piece through `shadow_draw_projected_at_clip()` when `clip`, the pinned `shadow_draw_projected_at()` when not (the valley's `valley_clip()`).
3. **Scene objects on the ground:** call `shadow_ground_draw_scene_clip(scene, &ground)` instead of `shadow_ground_draw_scene()`, or `shadow_ground_casters_clip()` instead of `shadow_ground_casters()` in a pass of your own. The config's blend and band work as before, through the blend's own pointers: these calls link no blend or fade code of their own.
4. **Check it:** stand beside a tall caster with the sun low, looking along its shadow: the shadow must reach the bottom of the screen, whole. `shadow_clip_stats()` says how many calls took the clipped path and how many triangles were cut; the valley's light check (`make VALLEY=1 VALLEY_SHADOW=0`) pictures `post_clip_off` against `post_clip_on`.

Gotchas:

- **The `_auto` calls end in a jump to the pinned call**, so the stack under the projection is the caller's: a game with a `hot_game.py` chain through `shadow_draw_projected_at` keeps it as it is. The clipped path's own calls are not in the layout model (cold code, a few casters a frame).
- **Blobs are not clipped**: a blob with a corner behind the eye is still dropped whole (small, at the camera's side).
- **The clipped path costs about 1.4 times the pinned call per caster** where nothing needs cutting (the Tiny3D example, ares and the console): let the test choose, rather than `shadow_draw_projected_at_clip()` for every caster.
- **In a release build near a static-RAM step**: the clipper's 1.3 KB of cache and batch can take the next 8 KB of an anchored `.bss` (D47; `SHADOW_CLIP_CACHE` and `SHADOW_CLIP_BATCH` shrink it, [CONFIG.md](CONFIG.md)), and its 6.4 KB of code the next 16 KB of a Tiny3D build's code pad (the valley's release option build has 160 bytes left; [LIGHTING.md](LIGHTING.md#long-shadows-beside-the-camera), "Code and static RAM").

---

## Give a model a collider

**Files:** the model's `.blend` or script (collider parts, if any), the exported `.glb`, and the scene's `on_init`. No engine file. Background: [MODELS.md](MODELS.md#16-colliders-from-a-models-parts) (selection, shapes, turned placements, which route when), [MODELS.md](MODELS.md#17-parts-that-are-not-drawn) (collider-only parts), [COLLISION.md](COLLISION.md); the whole of it: `examples/t3d/example_world.c` and `assets/blender/gate.py`.

1. **Decide which boxes.** The whole model's box (`MODEL_COLLIDER_DEF()`), one part (`.part = index`, `model_part_find()`), or every part whose name starts with a prefix (`.prefix = "col_"`). A part's collider is its box: where the model's shape is not a box (a gate with an opening, an L-shaped wall), model the colliders as parts of their own in Blender, boxes named `col_...`, exported with the model (each object named to the export script: `--object gate --object col_post_l --object col_post_r`).
2. **Hide the collider parts** right after the load: `model_hide_parts(&model, "col_")`. Do it before building a scenery or an instance table from the model.
3. **Add the colliders** in `on_init` with the float matrix the model is drawn with: `n = model_colliders_add(&scene->collision, &model, &world, &MODEL_COLLIDER_DEF(.prefix = "col_", .layer = MY_LAYER), handles, MAX)`. Give them a layer of the game's when they must not be ground for the walker, the physics ground ray or the shadows (those read `COLLISION_LAYER_ENV`).
4. **A model scene object that moves:** `model_object_collider(scene, index, &MODEL_COLLIDER_DEF(.shape = MODEL_COLLIDER_SPHERE))`: attached (in place of the collider it had), never static, moved with the object, removed with it. A sphere, because the scene follows the object's moves, not its turns.
5. **Use them** as any collider: `collision_overlap_sphere()`, `collision_raycast()`, `collision_test_all()`'s results, the walker.
6. **Remove them** in `on_cleanup` with `model_colliders_remove(&scene->collision, handles, n)` (or leave them to the next `scene_init()`, which empties the world).

Gotchas:

- **64 colliders per world**, shared with everything else; many static obstacles on a terrain belong in the height field's posts and boxes ([TERRAIN.md](TERRAIN.md#solids-posts-and-boxes)).
- **Turned placements:** the world's boxes are axis-aligned; a turned part becomes the box around it (looser) or a sphere (`.shape`).
- **The model is freed, the colliders stay:** they hold boxes, not the model; remove them yourself when the model goes before the scene ends.

---

## Add a material class to a model

**Files:** the model's `.blend` or the script that builds it, its textures (`<assets>/<name>.png` with sidecars), the exported `.glb`, and the scene's `on_init` for what Fast64 cannot say. No engine file. The catalogue of classes, each with its picture, authoring, limits and cost: [MATERIALS.md](MATERIALS.md); every class in one game: `examples/materials/` (`assets/blender/gallery.py`, `gallery.c`).

1. **Find the class** in [MATERIALS.md](MATERIALS.md#1-the-classes-at-a-glance): how it is authored (Fast64, code, or both), what it costs, what it cannot be combined with.
2. **Make the material in Blender.** By script: `make_class_material(kind, name, obj, image, image2, fmt, fmt2, color)` from `assets/blender/model_template.py` (`decal`, `translucent_textured`, `glow`, `detail`, `blend_alpha`, `blend_color`, `envmap`, `cel`, `tint`). By hand: the fields of the class's section (two textures: Cycle Type 2 Cycle, cycle 1 Pass, both textures sampled in combiner cycle 1; mip levels: `--mipmap BOX` in the texture's sidecar; an environment map: Texture Gen; vertex alpha: paint Fast64's `Alpha` attribute, not `Col`'s alpha).
3. **Export and build.** The checker refuses what would draw wrongly and warns where a class costs (`cost` for 2-cycle, `fog` for a material drawn without fog in a fogged pass, `color` for a colour left to the draw, `shade-blend` for a blend that needs an unlit pass). Raise `cycle2_materials` or `translucent_materials` in the game's budget file if it sets them to 0.
4. **Set in code what Fast64 cannot say,** in `on_init` after `model_load()`: an additive blend or cel shading with `model_set_material(&m, model_material_find(&m, "<material>"), &MODEL_MATERIAL_OPTS(.blend = MODEL_BLEND_ADD))` (or `.vertex_fx = MODEL_VFX_CEL_COLOR`), a scroll with `model_set_scroll()`.
5. **Draw it where its class needs:** translucent and additive parts with `model_draw_translucent()` after every opaque surface; a blend by vertex colour in an unlit pass (`model_pass_begin_ex()` with a `NULL` light); a decal after its surface; a tint with `rdpq_set_env_color()` before each draw; an outline with `model_draw_outline()` beside the part's own draw.
6. **Measure it:** add its layer to `examples/materials` (a quad named `L_<class>` in `gallery.py`'s `LAYERS`, a row in `tour.c`'s `MEASURES`) and run `make GAME=examples/materials TOUR=1` in ares (pictures, validator) and on the console (`MATERIAL,<class>` rows: the RDP's time per screen).

Gotchas:

- **The fog takes the vertex alpha:** a material whose picture depends on it (its colour reads Shade Alpha, or it is blended or a cut-out by it) is drawn without fog in a fogged pass.
- **Materials first, tables after:** call `model_set_material()` before building a scenery or an instance table from the model; a table built earlier must be rebuilt when a call moves parts between opaque and translucent (debug builds log it once). Not per frame: each call records a block.
- **Tints:** a colour left to the draw is whatever the register got last, an earlier material of the same draw included: set it before each tinted draw, and draw a tinted part on its own when the model's other materials set that colour.
- **The RDP's additive sum wraps** past full brightness: keep glows dim.
- **Two textures:** 2 Cycle, both not CI (or one CI file twice), 4 KB of TMEM together, sampled in cycle 1; no mip levels with them.

---

## Build a large environment on Tiny3D

**Files:** the scenery's `.blend` or the script that builds it (`<assets>/blender/`), `<assets>/models/<name>.glb` and its textures, `<assets>/models/budget.json`, and the scene that draws it. No engine file. The guide, with every step's code and its measured cost: [LARGE_SCENES.md](LARGE_SCENES.md); the worked example: the demo's shrine valley, `src/scenes/valley_scene.c` and `assets/blender/valley_art.py` (`libdragon make`: the demo boots into it).

1. **Do the two recipes above first:** Tiny3D switched on for the game, the pipeline from Blender working for one model.
2. **Author one model of many parts** ([LARGE_SCENES.md](LARGE_SCENES.md#3-authoring-the-scenery-in-blender)): one Blender object per kind and region, so that a view leaves whole parts out; a plainer twin named `<name>_lod1` for props that are small far away; light baked into the `Col` vertex colours; CI4 textures with coordinates within ±1,024 texels; neighbouring faces that share their edges exactly; every vertex within ±512 Blender units of the origin.
3. **Hold it to a budget**: `<assets>/models/budget.json` with the scene's limits (no 2-cycle or translucent materials if the frame has no room for them, a file size).
4. **Load it in `on_init`** after `model_start()`, and set the camera's near and far planes for the scene's size.
5. **Build a scenery** after the load, once: `model_scenery_build(&scenery, &model, &MODEL_SCENERY_DEF(.rules = rules, .rule_count = n))` (`model/model_scenery.h`), with your switching distances as `ModelLodRule {prefix, distance}` rows by object name (an object no rule names switches at eight times its radius; `.position`, `.rotation`, `.scale` place a model that is not in world units). It gives every part a sphere, orders the parts by material and pairs each `_lod1` .. `_lod3` twin with its object; the `SCENERY` row of a debug build says what it found ([MODELS.md](MODELS.md#12-scenery-one-large-model-drawn-by-part), [LARGE_SCENES.md](LARGE_SCENES.md#4-the-scene-step-by-step)).
6. **Per frame, in one pass at the start of `on_draw`**: `model_scenery_draw(&scenery, scene_view_camera())` chooses each object's level (with hysteresis), skips the parts out of view and draws the rest in one call; then `model_pass_end()`. Its options are fields: `scenery.lod` (a game's LOD setting), `scenery.cull`, `scenery.bias`; its figures `scenery.stats`. After a camera cut, `model_scenery_reset_levels()`. An unlit pass (`NULL` as the light), point lights off; dithering is nearly free, anti-aliasing adds about half to the RDP's time.
7. **Draw what Tiny3D cannot on the CPU path** in the same frame (a scene object with a mesh: the valley's relic); translucent parts after every opaque surface (`model_scenery_draw_translucent()` in a pass of its own).
8. **Free in `on_cleanup`**: `model_scenery_free()`, then `model_free()`, `model_release()`.
9. **Measure every view on the console** with a measuring build that boots into the scene (`make GAME=<dir> TOUR=1`, read as `ENGINE_TOUR`): settle 15 s, then per view 60 frames shown and 240 measured, a row with the three clocks and a picture ([LARGE_SCENES.md](LARGE_SCENES.md#6-measuring-a-scene-unattended)); go through the checklist of [LARGE_SCENES.md](LARGE_SCENES.md#9-before-you-call-a-view-done).

Gotchas:

- **Budget the RDP first.** A scene drawn from model blocks has the CPU nearly idle; the RSP span is about the RDP's busy time plus 0.1 to 1.6 ms, 0.29 to 2.09 ms with the CPU path's layers drawn over the scenery as in the valley ([LARGE_SCENES.md](LARGE_SCENES.md#2-the-frame-on-three-clocks)).
- **The parts of a two-material object share a name**: name every part of an object's plainer version `<name>_lod1` whatever its material, and the scenery switches them together.
- **Walking on the scenery is a height field made from the same `.blend`** ([Add terrain to a scene](#add-terrain-to-a-scene), [TERRAIN.md](TERRAIN.md)). The engine has no collider of a model's triangles: obstacles are the field's posts and boxes, or boxes from a model's parts ([Give a model a collider](#give-a-model-a-collider)). The scenery casts no shadow of its own: what stands in it casts one through a stand-in, a proxy mesh or a blob ([Give a model a shadow](#give-a-model-a-shadow); the valley's lanterns: [LARGE_SCENES.md](LARGE_SCENES.md#the-cpu-path-layer-in-the-same-frame)).
- **Price each effect you add over the scenery** with a ROM that leaves it out ([LARGE_SCENES.md](LARGE_SCENES.md#how-to-budget-an-effect-before-building-it)); a scene that shares Start menu rows with another shows them again at its start ([LARGE_SCENES.md](LARGE_SCENES.md#option-rows-shared-with-another-scene)).
- **Judge on the console**, after the 15 s settle and with the RDP validator off: ares's RDP costs nothing.

---

## Draw many copies of a Tiny3D model

**Files:** the scene that draws them, and the models (`<assets>/models/<name>.glb`, the recipe "Add a Tiny3D model from Blender" above; for levels of detail also `<name>_lod1.glb` ... as models of their own). No engine file. The API: [MODELS.md](MODELS.md#13-instance-tables-many-copies-of-small-models) (instance tables) and [section 14](MODELS.md#14-lod-chains) (LOD chains); the whole of it for a row of lanterns: `examples/t3d/example_model.c`.

1. **Load the models in `on_init`** after `model_start()`: `model_load()` for a model, or `model_lod_chain_load(&chain, "rom:/models/<name>")` for a model with plainer levels (`<name>.t3dm`, `<name>_lod1.t3dm` ... while they exist), both in static storage. A chain's level k is drawn from `ratio[k]` times an instance's radius (8, 16, 32 by default; `model_lod_chain_set_ratio()` before the chain is added to a table).
2. **Make a table** (`model/model_instances.h`): `model_instances_init(&table, &MODEL_INSTANCES_DEF(.capacity = n, .kinds = k))`, then each model or chain as a kind: `model_instances_add_model()` / `model_instances_add_chain()` (each returns the kind's index).
3. **Add the instances**: `model_instances_add(&table, &MODEL_INSTANCE(.kind = k, .position = p, .rotation = r, .scale = s, .flags = MODEL_INSTANCE_STATIC))` for one that never moves (a matrix of the table's own, written once, no ring slot), without the flag for one that does. Keep the returned index.
4. **Move the moving ones in update code**: `model_instances_set(&table, i, &pos, &rot, &scale)` once per frame each (the matrix is built there; the draw only copies it into the frame's ring).
5. **Draw in the pass**: `model_instances_draw(&table, scene_view_camera())`: culled, levels chosen, grouped by model, the moving ones' matrices taken in one ring call. Translucent parts: `model_instances_draw_translucent()` in a pass after every opaque surface (`on_post_draw`), only when `table.stats.translucent` says some are in view.
6. **Free in `on_cleanup`**: `model_instances_free(&table)`, then the models (`model_free()`) and chains (`model_lod_chain_free()`), then `model_release()`.

Gotchas:

- **All of a frame's moving instances take their ring slots in one call**: with fewer left of `MODEL_FRAME_MATRICES` (128) the table takes what is left and leaves out the moving instances past it, in table order, not by distance (`table.stats.dropped`, logged once); the rest and the static ones draw in their groups, and the model draws after it in that frame find the ring full (refused, logged once). Make what never moves static, or raise the limit (`-DMODEL_FRAME_MATRICES=256`, a clean build).
- **Positions within ±32,767 units** (Tiny3D's fixed-point matrices): an instance out of range is not drawn (logged once).
- **Free the table before its models**: it points at them.
- **The order option** (`table.order = false`) draws every instance on its own, in table order: a measuring mode, to see what the grouping saves.

---

## Bake light into a model

**Files:** the model's `.blend` or the script that builds it (`<assets>/blender/`), a rig `<assets>/blender/<name>_light.json`, the exported `<assets>/models/<name>.glb`; no engine file. Background: [LIGHTING.md](LIGHTING.md#baking-light) (the light a bake computes, the rig's keys, every option, the costs); the whole chain for a courtyard: `examples/lighting/assets/blender/room.py` and its docstring.

1. **Model the scenery for its light**: the light changes only at vertices, so cut the faces where shadows and pools of light fall (the example's courtyard: half-unit cells). Give surfaces without a texture their colour in a corner colour attribute of their own (the example's `Tint`); textured surfaces take theirs from the texture.
2. **Write the rig**: an ambient, a sky (and ground) colour, the sun's direction and colour, the lamps with their ranges, `"ao": {"rays": 24}` for occlusion, the lamp's glass in `emissive`. Or use the scene's Blender lights (no `--rig`; custom properties `bake_range`, `bake_intensity` ... on a light).
3. **Bake** in Blender: `blender --background --factory-startup <file>.blend --python tools/blender_bake_light.py -- --rig <rig>.json --collection <scenery> --tint Tint --save <baked>.blend` (or select the objects and Run Script). Look at the result in the viewport's Attribute colour mode; bake again until it is right (`--compare Col` against the last bake, into `--attribute ColNew`).
4. **Export** the baked `.blend` with `tools/blender_model_export.py` as usual ([the recipe above](#add-a-tiny3d-model-from-blender)): `Col` becomes the model's vertex colours.
5. **Draw it unlit**: `model_pass_begin_ex(scene_view_camera(), NULL, &MODEL_PASS_OPTS(.fog = false, .point_lights = false))`, then `model_draw()` or a part list. Fog can stay on if the scene has it (`.fog = true`).
6. **Commit** the rig, the `.glb` and the script or `.blend`; the build reads only the `.glb`.

Gotchas:

- **A CPU-path mesh carries no baked light**: MSH1 has no colour per vertex and the CPU path lights while it draws. Light it from probes ([next recipe](#light-a-moving-object-from-probes)).
- **What moves is not baked**: keep movers out of the scenery's bake (`--collection` for the scenery, `--occluders baked` so a mover's model in the same file casts no shadow into it) and light them from probes.
- **Darkest values**: 1/255 to 4/255 arrive as 0 (a byte attribute's sRGB steps), below one step of the 16-bit framebuffer; Blender's viewport shows the darks a step or two lighter than the console.
- **One time of day per bake**: [LIGHTING.md](LIGHTING.md#several-times-of-day) lists the ways to have several.

---

## Light a moving object from probes

**Files:** a probe spec `<assets>/blender/<name>_probes.json`, the baked set `<assets>/probes/<name>.json` (committed), the scene that draws the mover; no engine file. Background: [LIGHTING.md](LIGHTING.md#light-probes); the whole of it: `examples/lighting/court_scene.c` (a Tiny3D figure and a CPU-path orb walking through a baked courtyard).

1. **Place the probes**: a spec with a name and a grid over the space movers walk (`"grid": {"min": [...], "max": [...], "count": [nx, ny, nz]}`, Blender's axes; about one probe per Blender unit across, a few heights) or loose points.
2. **Bake them with the scenery's light**: add `--probes <spec>.json --probes-out <assets>/probes/<name>.json` to the bake of the previous recipe. The build turns the JSON into `rom:/probes/<name>.lpb` (every build; `tools/probe_build.py` checks it).
3. **Load in `on_init`**: `light_probe_load(&set, "rom:/probes/<name>.lpb")` into a `LightProbeSet` in static storage (a failed load leaves an empty set, which samples to its fallback, and logs why).
4. **Sample in `on_update`**: `light_probe_sample(&set, &position, &s)` at the mover (half way up it), smoothed with `light_probe_smooth(&state, &s, dt, LIGHT_PROBE_SMOOTH_SECONDS, &light)` (a `LightProbeSmooth` per mover).
5. **A Tiny3D mover**: in the pass, `model_light_set(&light)` before its `model_draw()`; after the last such mover, `model_light_reset()`. A loop over many may be marked `MODEL_HOT_LOOP` (`model/model_hot.h`).
6. **CPU-path movers**: one sample for the frame: `light_probe_to_light(&light, &scene->lighting)` in `on_update`, at the player or the camera's target. Every CPU-path object of the frame is lit with it.
7. **Free in `on_cleanup`**: `light_probe_free(&set)` (at once: frames still queued do not read it).
8. **Tune** with `light_probe_view_draw(&set, scene_view_camera(), 1)` in `on_post_draw` (the probes on screen) and `light_probe_describe()` on the HUD.

Gotchas:

- **The CPU path cannot light two objects from two samples** in one frame (the frame's light is one pinned copy): choose the sample that matters. The projected shadows follow the sample's direction.
- **A probe inside a wall** is filled from its neighbours by the bake (`buried=` in its row); keep loose points out of geometry yourself.
- **Tiny3D clamps a key brighter than 1** per channel; the CPU path does not.
- **Forget `model_light_reset()`** and the rest of the pass is drawn with the last mover's light.
- **A lamp baked into the probes is counted twice** if it is also one of the scene's point lights given to the pass: keep baked lamps out of `LightConfig.point_lights` (or begin the pass with `.point_lights = false`); point lights are for light that moves.
- **Probe light needs your own draw loop**: `model_draw_objects()` draws all model scene objects with the pass's light, and a model object's translucent parts drawn by the engine later get the scene's light; draw probe-lit models (and their translucent parts) with your own `model_light_set()` / `model_draw()` calls.
- **A place without a key** (lit evenly) gives the CPU path a black sun overhead, and its projected shadows fall straight down at their usual grey: switch `shadow.mode` by the key's strength where that shows ([LIGHTING.md](LIGHTING.md#the-cpu-path-the-scenes-light-from-one-sample)).
- **Loose points have a reach** (`"reach"`, or twice the widest spacing): a mover farther than that from every point takes the nearest point's light.

---

## Add a translucent object

**Files:** the mesh's builder or its JSON, and the scene that draws it. Background: [RENDERING.md](RENDERING.md#transparency-phase-3-s8) (how it is drawn, the order, the limits), [SCENE_SYSTEM.md](SCENE_SYSTEM.md#draw-order-phase-3-s8).

1. Give the material an opacity below 255. In C, `.transparency = MATERIAL_TRANSPARENCY(opacity)` in a designated initialiser or `MATERIAL_FLAT()` / `MATERIAL_TEX()` (`mesh.h`), never a `Material` filled field by field on the stack (libdragon's pattern fill leaves 0xFE in the fields not set; `mesh_add_material()` asserts on the unknown flags that produces); in a runtime mesh, `"alpha": <opacity>` in the material of `assets/meshes/<name>.json`; from Blender, a material set to Blended (its Alpha value is exported) or the custom property `n64_alpha`. To change it at run time (a fade), `mesh_set_material(mesh, i, mat)` with the new transparency.

   ```c
   int mat = mesh_add_material(&glass, MATERIAL_FLAT(70, 120, 245,
                                                     .transparency = MATERIAL_TRANSPARENCY(140)));  // opacity 140 of 255
   ```
2. Let the scene order it, by the kind of scene:
   - **Objects in `Scene.objects`:** set `.mesh = &glass` in the `SceneObject` (the mesh the engine draws). That is all: the scene draws it after every opaque object, back to front. An object that blends without a mesh (a custom draw) sets `SCENE_OBJ_TRANSLUCENT` instead.
   - **The engine's instance tables:** call `instance_order_back_to_front(scene_view_camera())` (or `instance_matrix_order_back_to_front()`) once per frame at the top of the scene's `on_draw`, before `instance_draw()` ([RENDERING.md](RENDERING.md#drawing-many-objects)).
   - **A table of your own** (a pinned loop of your own over it): call `draw_order_table()` (`draw_order.h`) once per frame at the top of the scene's `on_draw`, before the loop, with the table, its count and stride, the offsets of each entry's position and mesh pointer, and the frame's camera:

     ```c
     static void my_draw(Scene *scene) {
         draw_order_table(props, prop_count, (int)sizeof(Prop), (int)offsetof(Prop, pos),
                          (int)offsetof(Prop, mesh), scene_view_camera());
         // ... then the loop over props
     }
     ```

     Not in `on_update`: the camera is final only after `scene_update()` has run `camera_update()`, and a second `camera_update()` of your own would run a follow camera's smoothing twice.
3. Look at it from every side in ares (the debug log names a misordered frame: `mesh_draw: translucent meshes drawn front to back ...`), then on the A3D.

Gotchas:

- **The order is per object, by its position.** Put the mesh's origin at its centre. Two translucent objects that overlap in depth can still blend in the wrong order; split one, or nudge it with `SceneObject.sort_offset` (positive: drawn earlier).
- **A table and scene objects together:** the table draws in `on_draw`, before every scene object, so an opaque scene object behind the table's glass paints over it. Make the translucent things scene objects, or draw the table's translucent tail from `on_post_draw` ([RENDERING.md](RENDERING.md#the-draw-order)).
- **Mixed meshes** (opaque and translucent groups in one mesh) are one translucent object, drawn in their group order: put the opaque groups first (`tools/mesh_build.py` notes the other way round).
- **Several panes in one mesh** draw in their group order whatever the camera: for parallel panes seen from both sides, make each pane two culled groups (front and back) and list the fronts far to near, then the backs near to far (`assets/meshes/glass_panes.json`).
- **Cut-outs are ignored** on a translucent material (a texel of alpha 0 blends to nothing anyway). The blend is standard alpha blending; there is no additive mode for meshes.
- **Fog** with a translucent material puts its triangles in the RDP's 2-cycle mode (half the pixel rate); flat, smooth and textured ones without fog stay 1-cycle.
- **Each change between translucent materials within one draw** costs a mode change through a cold call: group a mesh's faces by material where the order allows.
- **Removing a scene object from an `on_draw`** is unsupported (debug builds assert): remove it in an update.
- Translucent meshes cast shadows as dark as opaque ones.

---

## Add a decal

**Files:** the mesh's builder or its JSON. Background: [RENDERING.md](RENDERING.md#decals-phase-3-s8).

A decal is a surface drawn on another one in the same plane (a poster on a wall, a scorch mark on the floor): drawn in the RDP's decal Z mode, it shows exactly where the surface under it was drawn, with no offset and no Z-fighting.

1. Put the decal in the plane of the surface, as its own group with its own material, and set the material's `MATERIAL_DECAL` flag (JSON: `"decal": true`; Blender: the custom property `n64_decal`):

   ```c
   Material poster = MATERIAL_TEX(slot, .flags = MATERIAL_DECAL);   // drawn where its depth matches the wall's
   ```
2. Draw it after the surface: a later group of the same mesh (the wall's groups first), or a later object.
3. Check it at grazing angles, near and far: a decal pixel shows only where its depth matches the surface's within the depth slopes.

Gotchas:

- **Exactly coplanar, same depth formula.** A decal a little above its surface (the pre-S8 shadow trick) fails the test where the gap exceeds the slope tolerance; one on a surface whose depth carries a bias needs the same bias (decal shadows add `FLOOR_Z_BIAS`).
- **Nothing under it, nothing drawn:** past the surface's edge, or over the background, a decal is invisible.
- **In a table-driven scene, keep the decal after its surface:** the grouping by texture (`texture_order_table()`) reorders the table by texture and can move a decal object ahead of its surface. Put the decal in the same mesh as its surface (groups draw in their order), or keep decal entries in a tail of the table that the grouping does not touch.
- A decal writes no depth (`MESH_DECAL_Z_WRITE`) and can be translucent too (a stain).
- **Shadows as decals** are a scene's choice: a scene that draws floor.c's floor before its shadows calls `floor_shadow_decal(&scene->lighting)` after `lighting_init()` (its shadows then show on the floor only). Without it they are lifted 0.01 above `floor_y` as before S8 and show over anything ([RENDERING.md](RENDERING.md#shadows-offset-or-decal)). A scene whose ground is its own mesh keeps the default, or draws that mesh at `floor_y` with the bias it sets in `depth_bias`.

---

## Add a texture

**Files:** `assets/<name>.png`, plus the scene's `texture_paths` or its `on_init`/`on_cleanup`. Background: [TEXTURES.md](TEXTURES.md).

1. Put `<name>.png` in `assets/` (top level only). The Makefile rule `filesystem/%.sprite: assets/%.png` runs `mksprite --format RGBA16` (`MKSPRITE_FLAGS`), and the sprite is packed into the ROM as `rom:/<name>.sprite`.
2. Choose its format. With 16 colours or fewer, make it CI4: a sidecar `assets/<name>.mksprite` holding `--format CI4`. A 32×32 CI4 texture takes 512 bytes of TMEM and a 128-byte palette, so four stay resident where two RGBA16 ones fit ([TEXTURES.md](TEXTURES.md#formats)). Check that nothing changes: count the PNG's colours after rounding to RGBA5551 (16 or fewer is necessary, not sufficient: mksprite picks its 16 colours from the 8-bit image, and the crate's 25 colours, 16 after rounding, came out one 5-bit step off in 786 of 1024 texels), then compare the CI4 sprite's texels with the RGBA16 one's (build both with `--compress 0` and decode them; Phase 3 S6 did it for the shipped textures). Transparency survives: palette entries keep RGBA16's one alpha bit. If the texture should also be measured as RGBA16 in Bench = TMEM, add its name to `TEX_TWINS` in the demo's `src/scenes/game.mk` (debug ROMs then pack `rom:/tex16/<name>.sprite`).
3. Keep it inside TMEM (4 KB). A 32×32 RGBA16 texture takes 2 KB, 64×32 takes exactly 4 KB, 64×64 (8 KB) doesn't fit; colour-indexed texels must fit the lower half (2 KB: 64×64 CI4). `texture_load_slot()` asserts `sprite_fits_tmem()` in debug builds.
4. Pick a slot (0–15). The engine reserves none: the slot plan is the game's, best in one header. The demo's is `src/scenes/game_textures.h`: 0–5 for the cube faces (`TEX_CUBE_*`), 6–7 for the billboards (`TEX_BILLBOARD_MARKER`, `TEX_BILLBOARD_TREE`), 8–15 for the textures of runtime meshes, which the engine's resolver loads on demand (its default range). For textures that come and go, set aside a range instead and let `texture_load(path, lo, hi)` take its lowest free slot ([TEXTURES.md](TEXTURES.md#slots-on-demand-texture_load)).
5. Declare it on the scene. `scene_init()` loads it before `on_init` and `scene_cleanup()` frees it after `on_cleanup`. From `demo_scene.c` (the six cube faces come from `game_textures.h` as one list each, for the three scenes that show the cube):

   ```c
   .texture_paths = {
       GAME_CUBE_FACE_PATHS,
       "rom:/marker.sprite", "rom:/tree.sprite",
   },
   .texture_slots = {
       GAME_CUBE_FACE_SLOTS,
       TEX_BILLBOARD_MARKER, TEX_BILLBOARD_TREE,
   },
   .texture_count = 8,
   ```

   Or load it by hand with `texture_load_slot(slot, "rom:/<name>.sprite")` (or `texture_load()` into a range) in `on_init` and free it with `texture_free_slot(slot)` in `on_cleanup`.
6. Reference the slot from a `MATERIAL_TEXTURED` material or a `BillboardData`. `mesh_draw()` binds it (`texture_bind()`) for the face groups that survive culling; the TMEM owner loads it only when it is not resident ([TEXTURES.md](TEXTURES.md#tmem-residency); `tex_uploads`, `tex_hits` and `tex_misses` in the stats). A scene that draws many objects from a table can draw them grouped by texture with `texture_order_table()` in its update ([TEXTURES.md](TEXTURES.md#draw-order-by-texture)).

Gotchas:

- **`scene_cleanup()` frees only declared textures.** A hand-loaded slot that `on_cleanup` doesn't free leaks on every Reset Scene. That was D1: the demo re-loaded its cube faces by hand in `demo_init` and never freed them, 13.5 KB per reset (measured with Reset Soak), fixed in S1 by declaring them.
- A wrong path stops the debug ROM with libdragon's file-not-found assertion when the slot loads.
- Every PNG in `assets/` goes into the ROM whether it's used or not (the Makefile converts `assets/*.png`), so delete unused ones; an unused 128×128 `grass_tex.png` was removed in S12 (D22). A texture larger than TMEM fails the upload assert when it is used.
- RGBA16 unless a sidecar says otherwise (`MKSPRITE_FLAGS`); RGBA16 and CI4 keep one bit of alpha, which is all `Material.alpha_cutout` needs. Every other format works the same way (Phase 4 X1: I4, I8, IA4, IA8, IA16, CI8, RGBA32; [TEXTURES.md](TEXTURES.md#formats), and [Use a greyscale texture](#use-a-greyscale-texture)). A sprite with a detail texture built into it or its own sampling parameters (`--texparms`) is not kept resident: it is loaded whole at every bind and evicts everything else ([TEXTURES.md](TEXTURES.md#tmem-residency)). A sprite with mip levels (`--mipmap BOX`) is kept resident as one chain since Phase 3 S11b ([below](#add-mipmaps-to-a-ground-texture)), an RGBA32 one in both halves of TMEM since Phase 4 X1.
- **A new TMEM client** (code that loads a texture outside `texture_bind()`: a blit, a font, a hand-made load like the sky band's) must call `tmem_invalidate()` (`render/tmem.h`), or the next bind trusts TMEM contents it overwrote and the wrong texture shows.
- The engine's quads take any size: the billboards set their coordinates from the sprite at each draw, the cube from each face's sprite when `cube_init()` runs (load the faces first). A mesh of your own is made for one size: its coordinates are in texels.
- Generated `.sprite` files are git-ignored and tied to the libdragon version: run `libdragon make clean` after a submodule change.

---

## Add scrolling water

**Files:** the water texture (`assets/<name>.png` + `.mksprite`), the mesh (its JSON or its builder), the scene that loads both. Background: [RENDERING.md](RENDERING.md#material-effects-phase-3-s11b). The demo's pond is the worked example: `assets/meshes/fx_pond.json`, written by `tools/gen_material_assets.py`, loaded by `src/scenes/demo_water.c`.

1. Make a texture that tiles (its right edge continues into its left, its bottom into its top) with sides that are powers of two; 32×32 CI4 (`--format CI4` in `assets/<name>.mksprite`; an effect texture's sidecar must name its format) keeps it at 512 bytes of TMEM.
2. Give the water's material a scroll. In a runtime mesh:

   ```json
   {"name": "water", "type": "textured", "texture": "fx_water", "texture_size": [32, 32],
    "base_color": [215, 235, 255], "shading": "smooth", "alpha": 200, "scroll": [5.0, 1.5]}
   ```

   In C, `mesh_add_material_fx()` with `MATERIAL_FX_DEF(.scroll_s = MATERIAL_FX_RATE(5), .scroll_t = MATERIAL_FX_RATE(1.5f))` (the example in RENDERING.md). Texture coordinates are in texels and may run past the texture: 0..128 across a quad repeats a 32-texel texture four times.
3. Load the mesh after `scene_init()` with a resolver (`mesh_textures_init()` + `mesh_textures_resolve`, or the game's own) and draw it as any mesh: a scene object with `.mesh`, or an instance. Free it in `on_cleanup` (`mesh_cleanup()`, then `mesh_textures_free()`).
4. Look at it in the mesh viewer (Debug → Scene = Viewer: the scroll runs there too), then in your scene in ares, then on the console.

Gotchas:

- **Translucent water** (`"alpha"` below 255) is ordered back to front like any translucent object ([Add a translucent object](#add-a-translucent-object)); put its basin's opaque groups first.
- **One clock for every scroll,** reset to 0 by every `scene_init()`; pause it with `material_fx_time_pause(true)` while your game's world is paused, or the water keeps flowing behind a pause screen.
- **Slow scrolls step:** the RDP places a texture in quarter texels, so under about 15 texels per second the steps show on a texture magnified to several pixels per texel. Use a larger texture at a lower texel density, or accept the stepping.
- **Changing a rate at run time** (`mesh_set_material_fx()`) jumps the texture to where the new rate puts it at the clock's time.
- A scroll costs nothing per frame beyond the effect path's ~18 µs per draw (Bench = Material, on the console): the texture stays resident, only its tile origin moves.

---

## Add a detail texture

**Files:** a second texture (`assets/<detail>.png` + `.mksprite`) and the material that carries it. Background: [RENDERING.md](RENDERING.md#material-effects-phase-3-s11b).

1. Make the detail texture bright: it is multiplied over the base (white leaves the base as it is), so draw its grain as light greys or darker lines on white (`assets/fx_ripple.png`). It tiles, its sides are powers of two, and it is colour-indexed exactly when the base is (one TLUT mode for both tiles).
2. Add it to the material with a scale, detail texels per base texel, and optionally a scroll of its own (the pond's water):

   ```json
   "detail": {"texture": "fx_ripple", "texture_size": [32, 32], "scale": 4, "scroll": [-9.0, 6.0]}
   ```

   In C the scale is its log₂: `.detail_slot = <its slot>, .detail_scale = 2, .detail_scroll_s = MATERIAL_FX_RATE(-9), ...` in the `MATERIAL_FX_DEF(...)`. A runtime mesh's detail texture goes through the same resolver as its base, so it needs a slot of the resolver's range; in C, load it into a slot of your plan.
3. Check in ares that both textures show and that the validator stays clean (Debug → RDP Check), then on the console.

Gotchas:

- **2-cycle mode:** the detail's triangles fill at half the RDP's pixel rate. Use it on surfaces you see close, not on a full-screen floor, unless Bench = Material's field steps show the RDP has room for it on the console.
- **Not with mipmaps** (libdragon's mode API has no combiner for both: the detail is dropped and logged), **not with an alpha cut-out** (dropped).
- **Both textures must be ones the TMEM owner places** (not built with `--texparms`, not RGBA32, not a sheet larger than TMEM): such a detail is left out, such a base is drawn plain without any effect, as `texture_bind()` draws it; each logged once.
- **TMEM:** the base and the detail stay resident as a pair. Two 32×32 RGBA16 textures fill TMEM, so every other texture drawn between two such draws costs a reload; two CI4 ones take 1 KB and two palette blocks.
- Each draw of a detail material costs ~31 µs more than a plain one (its combiner is set at each draw), so prefer one larger mesh to many small ones.

---

## Add mipmaps to a ground texture

**Files:** the texture's sidecar `assets/<name>.mksprite` and the materials that use it. Background: [TEXTURES.md](TEXTURES.md#mip-chains-and-pairs-phase-3-s11b), [RENDERING.md](RENDERING.md#material-effects-phase-3-s11b).

1. Add `--mipmap BOX` to the sidecar, with the format: `--format CI4 --mipmap BOX`. mksprite then stores the levels (32×32 CI4: 32, 16, 8 and 4 texels, 736 bytes of TMEM); a texture whose first level fills TMEM (64×32 RGBA16) gets none and `tools/mesh_build.py` says so.
2. Ask for them in the material: `"mipmap": true` in its JSON (it implies `repeat`), or `.flags = MATERIAL_FX_MIPMAP` in `MATERIAL_FX_DEF(...)`. Materials without it keep drawing the first level, so one sprite serves both.
3. Look at the surface at a grazing angle in ares, with and without (the demo's Environ → Water FX = No Mips switches the path's mipmaps off): the far part should stop shimmering when the camera moves, the near part should not change. Judge the result at the TV too: pictures are taken before the VI.

Gotchas:

- **Ground that runs into the distance gains; a wall seen face-on does not.** Mipmaps only act where a texture is minified (more than one texel per pixel).
- **2-cycle mode:** a mipmapped surface fills at half the pixel rate, like a detail texture.
- **Not with a detail texture or an alpha cut-out** (dropped, logged once).
- A mipmapped sprite costs a third more RDRAM and TMEM than its first level; the TMEM owner keeps it resident as one entry.

---

## Use a greyscale texture

**Files:** `assets/<name>.png` and its sidecar `assets/<name>.mksprite`, the material or sprite that draws it. Background: [TEXTURES.md](TEXTURES.md#formats) (what each format holds, how each drawer uses it, the TMEM table).

A greyscale texture is drawn in the colour of what draws it: a material's lit colour, a billboard's `color`, a particle's colour. One texture then serves many tints, in a half (8-bit) or a quarter (4-bit) of RGBA16's TMEM: smoke, glows, light shafts, foliage and fences, lettering.

1. Choose the format by what the texture needs:
   - **I4 / I8**: intensity only, which is the alpha too. Bright is opaque, black is clear when blended: glows, smoke, light maps. I4 has 16 levels, I8 256 (smooth gradients).
   - **IA4 / IA8 / IA16**: intensity and an alpha of its own (1, 4 or 8 bits): a shape with a cut-out (IA4) or soft edges (IA8, IA16) whose inside is not black.
2. Draw the PNG in grey: a greyscale PNG for I (mksprite turns a colour one into its brightness, stretched to the full range), a greyscale PNG **with alpha** for IA (colour type 4). `tools/gen_texfmt_assets.py` writes each kind.
3. Write the sidecar, one line: `--format I8` (or `I4`, `IA4`, `IA8`, `IA16`).
4. Draw it as any texture, and give the drawer the tint:

   ```c
   // A mesh: a translucent smoke plane, blended by the texture's intensity x the opacity
   int smoke = mesh_add_material(&plane, MATERIAL_TEX(SMOKE_SLOT, .base_color = {200, 200, 210},
                                                      .transparency = MATERIAL_TRANSPARENCY(180)));
   // A billboard: cut out where the alpha (or an I texture's intensity) is 0, tinted orange
   static BillboardData flame = BILLBOARD_DATA(.texture_slot = GLOW_SLOT, .color = {255, 170, 80});
   ```

   Particles take an I or IA sheet like any sheet (`ParticleEmitterDef.sheet`): alpha-blended I8 smoke, additive I4 sparks.
5. Look at it in ares (Bench = Formats' steps 3–11 and 20–23 show every format on boxes, billboards and particles), then on the console.

Gotchas:

- **An opaque material ignores alpha:** an IA texture on an opaque material shows its grey, black where its alpha is 0. Use a cut-out (`.alpha_cutout = true`) or a translucent material for the shape.
- **I is its own alpha:** on a cut-out, only intensity 0 is dropped; on a translucent material or a particle, dark texels are see-through. That is what a glow wants, not what a dark-grey stone wants (use IA, or RGBA16).
- The tint multiplies: white texels show the tint itself, grey ones a darker tint. A texture authored in a mid grey looks dim: stretch it to white.

---

## Animate a palette

**Files:** a CI4 or CI8 texture (`assets/<name>.png` + `.mksprite`), the scene that animates it. Background: [TEXTURES.md](TEXTURES.md#palette-operations-phase-4-x1).

1. Author the texture as an indexed PNG whose index order you choose (mksprite keeps it): the entries you will cycle side by side (water's blues in 1–8), the ones a swap replaces at the front (a team's colours in 1–3, so a swap of entries 0–3 changes them), and make every cycled entry appear in at least one texel (the palette's animated entries are those the texels use). Sidecar `--format CI4` (16 colours) or `--format CI8` (256).
2. Load it into a slot (declared, or `texture_load_slot()` in `on_init`), then take its animation in `on_init`, set it up and keep the pointer for later operations:

   ```c
   static PaletteAnim *water;                                // the slot owns it
   water = texture_palette(TEX_WATER);                       // NULL: not a colour-indexed slot (logged once)
   if (water) palette_anim_cycle(water, 1, 8, PALETTE_RATE(6));
   ```

   Other operations: `palette_anim_swap(pal, colors, count)` (a table of RGBA5551 entries from 0: `PALETTE_RGBA16(r, g, b, a)`), `palette_anim_set(pal, index, colour)`, `palette_anim_tint(pal, toward, amount)` (0..255), `palette_anim_reset(pal)`.
3. Nothing to call per frame: the engine writes each changed palette once per frame after `on_update` (`scene_update()`), where the next frame's loads read it; operations made in `on_update` show in that frame. Only a game with a frame loop of its own, outside `scene_update()`, calls `texture_palette_update()` once per frame in its update.
4. Nothing to free: the animation goes with its slot (`texture_free_slot()`, a reload, a declared texture at `scene_cleanup()`); `texture_palette_release(slot)` gives the slot its own colours back earlier.
5. For a sprite another renderer draws (a Tiny3D model's texture): `sprite_palette_create(sprite)`, `sprite_palette_update(pal)` every frame, `sprite_palette_free(pal)` before the sprite goes (verified in ares on the Tiny3D example's water pane; [TEXTURES.md](TEXTURES.md#palette-operations-phase-4-x1) shows how to reach a Tiny3D material's sprite). That needs a model loaded with Tiny3D's own `t3d_model_load()`: a model loaded with `model_load()` does not hand out its materials' sprites yet ([RENDER_PATHS.md](RENDER_PATHS.md#what-is-not-built-and-the-rule-until-it-is)).

Gotchas:

- **Changes show in the next frame,** never in one already queued (the slot's ring); a sprite written in place may show a change up to two frames early and, rarely, mixed for a frame ([TEXTURES.md](TEXTURES.md#when-a-change-shows-and-why-that-is-safe)).
- **Cycles run on the effect clock:** the same colours at 60 and 30 FPS; paused by `material_fx_time_pause()`; back at offset 0 after every `scene_init()`.
- A changed palette reloads its texture once at the next bind (texels and palette): free in today's scenes, whose HUD empties TMEM every frame anyway.
- At most `PALETTE_MAX_CYCLES` (4) non-overlapping cycles and one tint per palette; a CI8 palette's animation holds 2.6 KB of heap.

---

## Add a flipbook material

**Files:** the sheet (`assets/<name>.png` + `.mksprite`), the mesh's builder. Background: [RENDERING.md](RENDERING.md#flipbooks-phase-4-x1).

1. Draw the frames in a grid of equal frames, row by row; the whole sheet must fit TMEM (64×32 CI4 of 4×2 frames of 16×16: 1 KB). With several columns a frame's width must be a whole number of TMEM words (a multiple of 16 texels in a 4-bit format, 8 in 8-bit, 4 in 16-bit); with several rows its height must be even.
2. Give the material the grid and the rate, and its texture coordinates one frame:

   ```c
   int screen = mesh_add_material_fx(&monitor, MATERIAL_TEX(SCREEN_SLOT),
                                     &MATERIAL_FX_DEF(.flip_grid = MATERIAL_FX_GRID(4, 2), .flip_fps = 8));
   // the screen's vertices: u 0..16, v 0..16 (one 16x16 frame)
   ```

3. Look at it in ares (Bench = Formats' step 24), then on the console.

Gotchas:

- **C only for now:** a mesh file cannot ask for a flipbook (`tools/mesh_build.py` has no key for it yet). A loaded mesh's material can take one after `mesh_load()` with `mesh_set_material_fx()` only if the file gave it an effect, so that its record exists: `"repeat": true` is enough. On a plain material `mesh_set_material_fx()` asserts (debug builds) and returns false.
- All the material's draws show the same frame: two materials on one sheet with different rates give two phases.
- Not with mipmaps (dropped, logged once); a grid the sheet breaks is drawn whole (logged once).

---

## Add an animated sprite sheet

**Files:** `assets/<image>.png` and `assets/<image>.mksprite` (the sheet image and its format), `assets/anim/<name>.json` (frames, clips, events), and the code that plays it. Background: [SPRITE_ANIM.md](SPRITE_ANIM.md) (format, rules, player, timing).

A sheet is a grid of equal frames in one sprite, numbered row by row from the top left, plus named clips. The build compiles the JSON into `rom:/anim/<name>.anim` (ANM1); the image is packed as an ordinary sprite, `rom:/<image>.sprite`. Blender or a generator makes the PNG; neither runs in the build.

1. Put the PNG in `assets/` with a sidecar holding its format, usually `--format CI4` (an indexed PNG of at most 16 colours, entry 0 transparent: mksprite keeps its palette and indices). Each frame must fit TMEM on its own in that format with room for the palette: up to 64×64 in CI4 (2 KB), 64×32 in CI8, 32×64 in RGBA16 (4 KB); a 4-bit sheet needs an even frame width.
2. Write `assets/anim/<name>.json`:

   ```json
   {
     "format": "n64anim", "version": 1, "name": "torch",
     "image": "torch", "frame_size": [32, 32],
     "events": ["crackle"],
     "clips": [
       {"name": "burn", "mode": "loop", "range": [0, 7], "fps": 12,
        "events": [{"at": 0, "event": "crackle"}]},
       {"name": "flare", "mode": "once", "frames": [8, 9, 10, 9], "durations_ms": [50, 50, 100, 200]}
     ]
   }
   ```

   `range` is inclusive and may run backwards; `frames` is any list (repeats allowed). Timing is one of `fps`, `ms` (every frame) or `durations_ms` (one per frame). An event's `at` is the entry of the clip (0 = its first frame), not a sheet frame; events are declared once in `events` (their place is their id, at most 16).
3. `libdragon make`. `tools/anim_build.py` checks the grid against the PNG, the format against TMEM, every frame, duration and event, with the limits from `anim_sprite.h`, and stops at the first mistake with its place (`clips[1] ('flare'): frame 10 (entry 2) does not exist: the sheet has frames 0..7`). Nothing to register.
4. Load and play it; the struct and its players belong to the scene. To draw it too, load it with its image as an `AnimTexture` instead (next recipe); for logic alone (a timeline of events, no picture) the sheet is enough:

   ```c
   #include "../render/anim_sprite.h"

   static AnimSheet torch_sheet;                   // outlives its players
   static AnimSprite torch;
   static int EV_CRACKLE;

   // on_init
   AnimLoadStatus st = anim_sheet_load(&torch_sheet, "rom:/anim/torch.anim");
   if (st != ANIM_LOAD_OK) ENGINE_LOG("torch: %s\n", anim_load_status_name(st));   // empty: frame 0, no events
   EV_CRACKLE = anim_sheet_event_id(&torch_sheet, "crackle");
   anim_sprite_init(&torch, &torch_sheet);
   anim_sprite_play_name(&torch, "burn");
   // on_update
   if (anim_sprite_update(&torch, dt) && anim_sprite_fired(&torch, EV_CRACKLE)) snd_play(...);
   AnimRect r = anim_sprite_rect(&torch);          // the frame's texels in the sheet
   // on_cleanup
   anim_sheet_free(&torch_sheet);
   ```
5. Test the logic on the host if it matters (a fixture JSON in `tests/host/data/test_anim_*.json` is built by the host Makefile; `test_anim.c` shows how), and run Bench = Anim: every `rom:/anim/*.anim` gets a `BENCH_ANIM_SHEET` row checking its sprite's format, size and palette.
6. Draw it: on a billboard ([Add an animated sprite](#add-an-animated-sprite)) or on particles ([Add a particle effect](#add-a-particle-effect)). For particles the sheet's image must fit TMEM whole (2 KB of CI4: e.g. 64×32 of 16×16 frames); `libdragon exec python3 tools/sheet_halve.py assets/torch.png assets/torch16.png` makes one from a 32×32-frame sheet (then a `torch16.mksprite` with `--format CI4` and a `torch16.json` with `"frame_size": [16, 16]`).

Gotchas:

- **Look clips and events up once** (in `on_init`): `anim_sheet_clip_index()` and `anim_sheet_event_id()` compare strings.
- **Events fire on entering a frame**, in either direction: an inner frame of a ping-pong fires on the way there and back. `play()` enters the first frame; the next update reports its events, also while paused.
- **A failed load is quiet**: the sheet is empty and its players show frame 0 (a zero-size rectangle). Check the status.
- Freeing a sheet leaves it empty under its players (they show frame 0); play its players again after loading another file into the same struct. A player started before its sheet was loaded keeps the pointer: `play()` after the load works.
- **A heap array of players comes from `memalign(16, ...)`**: an update touches one 16-byte D-cache line per player only when the player is 16-byte aligned, and newlib's `malloc` aligns to 8.
- Durations are stored in 1/65536 s: 1/8, 1/16 or 1/4 s are exact, 100 ms becomes 100.006 ms. Speeds keep frame-rate independence exact from dt × |speed| = 2 ms up.
- `make` rebuilds a sheet when any `assets/*.png` or `.mksprite` changes (the grid is checked against its image).

---

## Add an animated sprite

**Files:** your scene's `.c` file (and the sheet of [the recipe above](#add-an-animated-sprite-sheet)). No engine file changes. Background: [SPRITE_ANIM.md](SPRITE_ANIM.md#drawing-a-sheet-phase-3-s7b), [BILLBOARDS.md](BILLBOARDS.md#animated-billboards); the demo's: `src/scenes/demo_gem.c`.

An animated sprite is a billboard (a camera-facing quad, lit, one-bit cut-out) whose texture is the current frame of a player.

1. Load the sheet with its image into a texture slot of a range your game keeps for sheets (the demo's: `GAME_SHEET_SLOT_LO`..`_HI` in `src/scenes/game_textures.h`), and start a player on it, in `on_init`:

   ```c
   #include "../render/anim_texture.h"
   #include "../render/billboard.h"

   static AnimTexture   torch_tex;                 // static: the billboard and the player point at it
   static AnimSprite    torch;
   static BillboardData torch_bb;

   static void my_init(Scene *scene) {
       billboard_init();
       anim_texture_load(&torch_tex, "rom:/anim/torch.anim", 8, 15);    // logs and loads nothing on failure
       anim_sprite_init(&torch, &torch_tex.sheet);
       anim_sprite_play_name(&torch, "burn");
       torch_bb = (BillboardData){
           .mode = BILLBOARD_CYLINDRICAL, .width = 30.0f, .height = 30.0f,   // the frame's aspect
           .color = {255, 255, 255}, .anim = &torch, .sheet = &torch_tex,
       };
       scene_add_object(scene, &SCENE_OBJECT(.position = {0.0f, -55.0f, 0.0f}, .data = &torch_bb,
                                             .on_draw = billboard_draw));
   }
   ```
2. Update the player in `on_update`, never in draw code: `anim_sprite_update(&torch, dt);`. Act on its events right after (`anim_sprite_fired()`).
3. Free in `on_cleanup`: `billboard_cleanup(); anim_texture_free(&torch_tex);` (the slot's sprite waits for the RDP by itself, D43).
4. Look at it in ares, and check the uploads: the HUD's `U:` (or the Stats page) counts one per frame for a sheet that fits TMEM whole, one per frame shown for a larger one.

Gotchas:

- **Size is yours:** `width` / `height` are world units, not the frame's: keep the frame's aspect.
- **Many sprites:** `billboard_draw_at(&data, &position, scene_view_camera(), scene_view_light())` from `on_draw` draws one without a scene object (32 per scene). Draw those of one sheet together; for a sheet larger than TMEM (32×32 frames in a 128×64 CI4 image) also grouped by the frame they show, re-ordered every frame in the update, or each draw may upload its frame (Bench = Sprites shows both).
- **Frame edges are the engine's:** it insets every frame's texture coordinates by half a texel, so no texel of the next frame shows. Inside a frame, bilinear filtering still blends a texel with its transparent neighbours: give transparent palette entries a colour close to the sprite's edge.
- A refused or freed sheet draws nothing; debug builds assert when the player plays another sheet than the `AnimTexture`'s.

---

## Add a particle effect

**Files:** your scene's `.c` file; for textured particles, a sheet that fits TMEM whole ([Add an animated sprite sheet](#add-an-animated-sprite-sheet), step 6). No engine file changes. Background: [PARTICLES.md](PARTICLES.md) (flat), [PARTICLES.md](PARTICLES.md#textured-particles) (textured).

1. Define the effect with static storage (the emitter keeps the pointer), from the defaults, naming only what differs. For flames that show a sheet's frames, add the sheet and its clip:

   ```c
   #include "../render/anim_texture.h"
   #include "../render/particle.h"

   static AnimTexture flame_tex;                   // 64x32 CI4 of 16x16 frames: fits TMEM whole
   static const ParticleEmitterDef flames = PARTICLE_EMITTER_DEF(
       .spawn_rate = 14.0f, .burst_count = 0, .lifetime_min = 0.3f, .lifetime_max = 0.6f,
       .velocity_min = {-8.0f, 30.0f, -8.0f}, .velocity_max = {8.0f, 70.0f, 8.0f},
       .color_start = {255, 235, 200, 235}, .color_end = {250, 120, 50, 0},
       .scale_start = 9.0f, .scale_end = 4.0f, .blend_mode = PARTICLE_BLEND_ALPHA,
       .sheet = &flame_tex, .clip = 0, .anim_time = PARTICLE_ANIM_AGE);   // omit these three: flat squares
   static int flame = -1;
   ```
2. In `on_init`: the sheet first (the emitter is refused without it), then the system and the emitter, sized for its peak (`spawn_rate × lifetime_max`, or `burst_count`):

   ```c
   anim_texture_load(&flame_tex, "rom:/anim/flame16.anim", 0, 7);
   particle_init();
   flame = particle_emitter_create(&flames, (vec3_t){0.0f, 40.0f, 0.0f}, 10);   // -1: a debug build logs why
   particle_emitter_set_active(flame, true);
   ```
3. `particle_update(dt)` in `on_update`; `particle_draw(scene_view_camera())` at the start of `on_post_draw`, after the opaque geometry.
4. In `on_cleanup`: `particle_cleanup();` then `anim_texture_free(&flame_tex);`.

Gotchas:

- **The pool and the emitters are global** (128 particles, 8 emitters for the whole engine), and a slice is reclaimed only from the pool's tail: create in order, destroy in reverse.
- **A textured emitter needs a sheet that fits TMEM whole** (one bind per emitter serves every frame its particles show): a 128×64 sheet of 32×32 frames is refused (`-1`, logged). `PARTICLE_ANIM_LIFE` plays one pass of the clip over each particle's life instead of at the clip's speed.
- **Additive particles wrap** over bright pixels instead of saturating: prefer the alpha blend where they overlap bright backgrounds.
- A textured particle costs more CPU than a flat one (libdragon's textured triangle; [PARTICLES.md](PARTICLES.md#textured-particles)): measure with Bench = Sprites.

---

## Add a Start menu item

**Files:** `src/scenes/game_settings.h` and `src/scenes/game_settings.c` (the demo's options: the id and the table row), and the code that applies it (a scene, or `game_menu_apply_system()` in `src/scenes/game_menu.c` for an option every scene honours). No engine file changes: the engine's settings module (`src/ui/settings.h`) builds the menu from the table. Background: [MENU_SYSTEM.md](MENU_SYSTEM.md#settings). A game of your own: [Give your game its own options and Debug items](#give-your-game-its-own-options-and-debug-items).

| Limit (`menu.h`) | Value | In use in the demo |
|---|---|---|
| `MENU_MAX_TABS` | 6 | 6: Settings, Sound, Lighting, Environ, Controls, Debug |
| `MENU_MAX_ITEMS` (per tab) | 12 | Settings 12 (full), Sound 3, Lighting 12 (full), Environ 9, Controls 11, Debug 12 (full) |
| `MENU_MAX_OPTIONS` (per item) | 24 | a longer choice list doesn't compile (`CHOICE_TABLE`) |
| `MENU_VISIBLE_ITEMS` | 7 | longer tabs scroll |

1. In `game_settings.h`, add `SETTING_<NAME>` to the ids in its tab's block, where it should appear: the menu shows a tab's options in id order. Note its value type in the comment. Settings and Lighting are full: put it in Sound or Environ, or move another option out.
2. In `game_settings.c`, declare its choices and their values side by side, and check them:

   ```c
   static const char *const wind_names[] = {"Calm", "Breeze", "Storm"};
   static const float wind_values[] = {0.0f, 0.4f, 1.0f};
   CHOICE_TABLE(wind_names, wind_values);
   ```

   then add its row to `defs[]`: tab, label, choices, default choice, value type and values:

   ```c
   [SETTING_WIND] = { E, "Wind", CHOICES(wind_names), 1, VALUES(SETTING_TYPE_FLOAT, wind_values) },
   ```

   Toggles reuse `off_on` / `on_off` with their bool tables; an action ("---" / "Go!") is `.type = SETTING_TYPE_ACTION` with no values. A full tab, a choice list longer than 24 or two tables of different lengths stop the build (static asserts in `game_settings.c`; `settings_init()` asserts the same at boot for any table); `tests/host/test_settings.c` checks the rest of the table.
3. Apply it where the game uses it, when it changes:

   ```c
   if (settings_take(SETTING_WIND))
       wind = settings_float(SETTING_WIND);
   ```

   Options that feed one piece of state are applied together: `settings_take_range(first, last)` takes a group and answers whether any of it changed (the demo's lighting, point lights and sound). Don't take an option in two places: the first take consumes the change. `menu_driver_begin()` in each scene's init marks every option changed, so every option is applied again after Reset Scene and after a scene switch, and the scene always matches the menu (D27).
4. Grey an option out with `settings_set_disabled()` (the cursor visits it; its value can't change), and change it from code with `settings_set_choice()`, `settings_step_choice()` or `settings_set_bool()`. An action option fires through `settings_trigger()`, which also resets it.
5. Add it to the scope of each scene that applies it (`menu_driver_begin()`'s list; the Legacy scene offers every option). An option every scene should honour goes into `GAME_MENU_SYSTEM_OPTIONS` (`game_settings.h`) and `game_menu_apply_system()` (`game_menu.c`).
6. Test: `libdragon exec make -C tests/host run`, then Debug → Menu Sweep on the A3D, which steps every option of every item, holding each for 15 frames (it leaves alone the Debug tab, the Controls rows and action options). Run it with RDP Check on.

Gotchas:

- Options apply while the menu is still open. B reverts every tab to the snapshot taken by `menu_open()`; the reverted options count as changed and are applied again. Reset Scene is acted on only after the menu closes.
- An option whose choices do something drastic (reload a language, erase a save) gets `.flags = SETTING_NO_SWEEP`, or Menu Sweep will step through them.
- The Controls tab is generated from the demo's actions (`src/scenes/demo_controls.c`, described to the engine by `controls` in `game_settings.c`): a new remappable action (inserted before `ACT_MENU`) gets its row automatically, and the tab has one slot left. Non-remappable actions go after `ACT_MENU`.

---

## Give your game its own options and Debug items

**Files:** your game's own copies of the demo's `src/scenes/game_settings.c/h` (the options table) and `src/scenes/game_menu.c/h` (building the menu, its sounds, its system options, its Debug items), your `main.c`, your scenes. No engine file changes; `tools/check_boundary.sh` (CI) fails if an engine directory includes your `scenes/` code or uses its symbols. Background: [MENU_SYSTEM.md](MENU_SYSTEM.md#engine-and-game-who-supplies-what).

1. **The options table** (about 40 lines for two tabs): ids in an enum, choices and values side by side, one `SettingDef` row per option, the tab labels, and optionally the remappable actions (`SettingsControls`: the first action and how many, their names, your binding table, the bindable buttons). The complete two-tab example is in [MENU_SYSTEM.md](MENU_SYSTEM.md#your-own-options); the demo's 35-option table is `game_settings.c`.
2. **Build the menu at boot** (about 15 lines), after `engine_init()`:

   ```c
   static Menu my_menu;                                   // one for the whole game
   static const char *const scene_names[] = {"Title", "Field", "Battle"};
   static const char *const spawn_options[] = {"---", "Spawn!"};
   DebugGameItem spawn_item;                              // the scenes read it

   static void my_menu_event(MenuEvent event) {           // your sounds; NULL for none
       if (event == MENU_EVENT_OPEN) snd_play(MY_SFX_OPEN);
       else if (event == MENU_EVENT_MOVE) snd_play(MY_SFX_TICK);
   }

   void my_menu_init(void) {
       menu_init(&my_menu, "Pause");
       settings_init(&my_menu, &my_settings);             // your option tabs
       debug_menu_init(&my_menu, menu_add_tab(&my_menu, "Debug"));   // the engine's tools
       debug_menu_set_scenes(scene_names, 3, 0);          // Debug > Scene, scene 0 running
       spawn_item = debug_menu_add_game_item("Spawn", spawn_options, 2, 0);
       menu_driver_setup(&my_menu, my_menu_event);
   }
   ```

   Hand the menu to the engine's other users too: `testbed_init(&mgr, &my_menu)` (Reset Soak and Menu Sweep) and `engine_run(&(EngineApp){ .scenes = &mgr, .menu = &my_menu, .on_frame = my_frame })` (the debug overlay hides while the menu is open). A game without a Debug tab skips `debug_menu_init()` and the registrations.
3. **Scene requests** in your `on_frame` (the engine calls it after the scene update):

   ```c
   static void my_frame(float dt) {
       (void)dt;
       int req = debug_consume_scene_request();          // -1: none
       if (req == 1) scene_manager_switch(&mgr, field_scene_get(), TRANSITION_FADE_BLACK, 3.0f);
   }
   ```

   Call `debug_menu_set_active_scene(i)` when you switch by yourself, so the item follows.
4. **In each scene that offers the menu**, the four driver calls with the scene's scope ([Add a scene](#add-a-scene)), your options applied when they change (`settings_take()`), and your Debug items read through their handles: `debug_menu_game_item_value(h)`, or for a "--- / Go!" item `if (debug_menu_game_item_fired(spawn_item)) spawn_enemy();`. A scene that owns an item greys it out while it does not run (`debug_menu_game_item_set_disabled()`), as the demo's Legacy scene does with Dialog. Rebind players by taking the Controls rows once and writing them into every context that should follow them: `if (settings_take_controls()) { settings_apply_controls(&ctx[0]); settings_apply_controls(&ctx[1]); }`.
5. **System options** (frame rate, latency, rumble, VI filter, gamma, sound): name their rows once and let the engine apply them, in one function every scene calls in its update (the demo's `game_menu_apply_system()`); a UI style option is yours to apply:

   ```c
   static const EngineOptionIds my_engine_options = {    // ENGINE_OPTION_NONE: an option you do not have
       .frame_rate = OPT_FPS, .latency = ENGINE_OPTION_NONE, .rumble = ENGINE_OPTION_NONE,
       .vi_filter = ENGINE_OPTION_NONE, .gamma = ENGINE_OPTION_NONE,
       .sound = OPT_MUSIC, .sfx_volume = ENGINE_OPTION_NONE, .music_volume = ENGINE_OPTION_NONE,
   };

   void my_apply_system(void) {
       engine_options_apply(&my_engine_options);          // each option when it changed
   }
   ```

   Each option must have the value type the helper reads (`src/engine/engine_options.h`: the frame rate an int, FPS or 0; latency an int `LatencyChoice`; the toggles bools; the volumes floats 0..1), which the typed accessors assert. Or apply any of them by hand: `if (settings_take(OPT_FPS)) engine_set_fps_limit(settings_int(OPT_FPS));`.

Gotchas:

- The Debug tab holds 12 rows: the engine's nine, the Scene item and two items of yours (three without scenes). Your items form one block right after the Scene item, in the order you register them (at the end of the tab without scenes): register the scenes first (asserted). A full tab returns -1 and logs `MENU_MAX_ITEMS`.
- Register Debug items once, at boot, never in a scene's init: rows cannot be removed. A scene's own item is registered at boot and enabled by the scene.
- The table and the option and scene name arrays must have static storage: the engine keeps the pointers.
- One table at a time: `settings_init()` again, on the same menu after `menu_init()` or on another menu, starts over (the host tests do); on a menu that still has its tabs it asserts.

---

## Add controls

**Files:** the game's controls (like `src/scenes/demo_controls.c/h`), the scene that uses them. Background: [INPUT.md](INPUT.md).

1. Number the actions from `ACTION_GAME_FIRST` (the engine owns the ids below it; at most `ACTION_MAX` = 48 in all), and give them names for the Input overlay page and menus with `action_set_names()` (the demo does it in `main.c`).
2. Write a default binding table: `BIND(act, btn)`, `BIND_NEG` (a digital -1), `BIND_CHORD(act, mod, btn)`, `BIND_STICK(act, dir)`, `BIND_AXIS(act, axis, sign)`. Several bindings may drive one action.
3. In the scene's `on_init`, build a context from it (`action_context_init(&ctx, name, priority, CTX_CONSUME, table, n)`) and push it for each player (one context per player if they remap separately); pop them in `on_cleanup`.
4. Read actions in `on_update`: `action_pressed / held / released / repeat(p, a)`, `action_value(p, a)` (-1..1) and `action_held_time(p, a)`; `action_any_pressed(a, &p)` for "whoever pressed".
5. A menu or dialog: push `action_ctx_ui` for the player driving it and read `action_ui(p)`; pop it when it closes.
6. Remapping from a menu: `action_context_set_button(ctx, a, n, btn)`. Or let the settings module build a Controls tab from the actions (`SettingsControls` in the game's options table: the demo's in `src/scenes/game_settings.c`) and write it into the contexts you choose: `if (settings_take_controls()) settings_apply_controls(&ctx);` ([MENU_SYSTEM.md](MENU_SYSTEM.md#settings)).
7. Test: host tests for the logic (feed `PadState` snapshots to `action_update()` as `tests/host/test_action.c` does); on the A3D the Input overlay page shows the pads, each player's port and context stack, and player 1's held actions.

Gotchas:

- Never call `joypad_poll()` or `joypad_get_*()`: the input core polls from the vblank interrupt too. Raw state is `input_pad(port)`.
- A context's priority is read when it is pushed; changes take effect at the next frame's update. `CTX_CONSUME` hides only the inputs of bindings that are active this frame; `CTX_MODAL` hides everything.
- A chord's modifier has to be held when the trigger goes down; its own plain binding (if any) fires first.
- Rumble that is still running when the scene changes or resets is stopped by the next `scene_init()` (unless that scene sets `SCENE_INHERIT_RUMBLE`, [SCENE_SYSTEM.md](SCENE_SYSTEM.md#what-a-scene-starts-from)); within a scene, `input_rumble_stop_all()` stops it. The contexts a scene pushed are not popped for it: pop them in `on_cleanup`.

---

## Add a Debug tab item

Two kinds: an item of the **game's** (it means something only to your game: a scene's conversation, a benchmark kind, a cheat) is registered by the game and needs no engine file; an item of the **engine's** (tooling every game gets) goes into `src/debug/`. Background: [DEBUGGING.md](DEBUGGING.md#the-debug-tab), [MENU_SYSTEM.md](MENU_SYSTEM.md#the-debug-tab).

**A game's item.** **Files:** the game's menu setup (the demo's `src/scenes/game_menu.c/h`) and the code that reads it.

1. Register it once at boot, after `debug_menu_init()`, and keep the handle where the code that reads it can reach it (the demo exports `game_menu_bench` and `game_menu_dialog` from `game_menu.h`):

   ```c
   static const char *const spawn_options[] = {"---", "Spawn!"};
   spawn_item = debug_menu_add_game_item("Spawn", spawn_options, 2, 0);   // after the Scene item and your items before it
   ```

   Your items form one block right after the Scene item, in registration order (at the end of the tab without scenes; register the scenes first). It returns -1 and logs `MENU_MAX_ITEMS` when the tab is full.
2. Read it where the game uses it: `debug_menu_game_item_value(h)` for a choice, `debug_menu_game_item_fired(h)` for a "--- / Go!" item (true once, the frame after the menu closed on it; it puts itself back and logs `[debug] <label> requested`; Cancel reverts it and nothing fires). `debug_menu_game_item_set_value()` sets it from code (a scripted tour), `debug_menu_game_item_set_disabled()` greys it out.
3. An item only one scene acts on is greyed out everywhere else: the scene enables it in `on_init`, and in `on_cleanup` puts it back to its first choice and greys it out (the Legacy scene's Dialog), so a request nobody consumes does not wait for the next visit.

**An engine item.** **Files:** `src/debug/debug_menu.h`, `src/debug/debug_menu_items.c`, `src/debug/debug_menu.c`, and `src/engine/engine.c` if the loop acts on it.

1. Add `DBG_ITEM_<NAME>` to `DebugMenuItem` in `debug_menu.h`, at the end, before `DBG_ITEM_COUNT`.
2. Add its row to `engine_items[]` in `debug_menu_items.c`, where it should appear (label, options, initial choice): the engine's items are found by `DebugMenuItem` through the row table, not by position, and a static assert keeps the two lists the same length. The tab holds 12 rows and the demo uses all of them: a new engine item takes a row from a game, so check the game's registrations still fit (they assert at boot).
3. Handle it in `debug_menu_update()` (`debug_menu.c`). The engine loop calls it every frame after the scene update, and it returns early while the menu is open, so values take effect when the menu closes with A (B reverts). Actions use the self-resetting `--- / Run!` pattern:

   ```c
   if (one_shot(DBG_ITEM_RESET_SOAK)) {
       testbed_request_reset_soak();
       ENGINE_LOG("[debug] reset soak requested\n");
   }
   ```

   When the main loop must do the work (a CSV dump), set a flag and add a `debug_consume_<name>_request()` for `engine_run()` to call, like `debug_consume_dump_request()`.
4. For release builds, put debug-only code under `#if ENGINE_DEBUG`, and grey the item out in the `#if !ENGINE_DEBUG` block of `debug_menu_init()`, as RDP Check, Profiler, RDP Log and Crash Test are. The item stays in the tab; `ENGINE_LOG` compiles to nothing.

Gotchas:

- Menu Sweep skips the Debug tab (it is marked `menu_tab_set_no_sweep()`): test a new item by hand, in both variants.
- Shortcuts are actions of the engine's debug context (`action_ctx_debug`, priority -100): a new one is an `ACTION_DEBUG_*` id below `ACTION_GAME_FIRST` plus a binding in `debug_defaults` (`action.c`). Game contexts above it and a modal menu or dialog take the button first.
- Option lists that mirror an enum must stay in step with it. Overlay mirrors `OverlayPage`: its count is checked by a `_Static_assert` in `debug_menu_items.c`, the order is not. The demo's Bench is generated from the `BENCH_KINDS` list together with `BenchKind` (`game_menu.c`), so it cannot drift.

---

## Add a profiler slot

**Files:** `src/debug/profiler.h`, `src/debug/profiler.c`, the code you time, and `src/debug/overlay.c` to show it. Background: [PROFILING.md](PROFILING.md).

1. Add `PROF_<NAME>` to `ProfSlot` in `profiler.h`, before `PROF_SLOT_COUNT`, next to its parent.
2. Add its name and depth to `slot_info[]` in `profiler.c`. Depth 1 sits directly under `frame` (like `update`, `draw`), 2 inside `update`, `draw` or `rsp_wait`, 3 inside `objects`. A missing entry leaves the name NULL.
3. Wrap the code (from `demo_post_draw()`):

   ```c
   PROF_BEGIN(PROF_PARTICLE_DRAW);
   particle_draw(scene_view_camera());
   PROF_END(PROF_PARTICLE_DRAW);
   ```

   `PROF_BEGIN` declares a local variable, so a slot can be opened once per C scope; add braces to time the same slot twice in one function. Time and calls add up when a slot runs several times per frame, and a parent includes its children.
4. To see it on the overlay's Profiler page, add it to the `all_rows[]` list in `page_profiler()` in `overlay.c`. The list holds 15 slots; the idle waits `pace` and `wait_input` get a row only while they average 5 µs or more. With every row shown the panel ends at y = 212, over the demo HUD's bottom band (y = 186), and every row adds 10 px, so the other slots (`sky`, `physics`, `particle_upd`, `mesh_cull`, `mesh_light`, `menu`, `dialog`, `rsp_wait`, `audio_wait`) are in the CSV rows only.
5. CSV: `PROF_HDR`, `PROF_AVG` and `PROF_PEAK` list every slot in enum order without further work, so a slot inserted mid-enum shifts the columns after it; read captures by header name. `BENCH_PROF` reports a fixed list of slots (`finish_step()` in `benchmark_scene.c`); if the benchmark should report the new one, append it to the `BENCH_PROF` `debugf()` (one more `%.0f`) and to `BENCH_PROF_HDR` in `bench_init()` together (S5.3 appended `dialog_us`, Phase 3 S2 `audio_wait_us`). `bench_compare.py --prof` and `bench_slots.py` read the columns by header name.
6. Add the slot to the tree in PROFILING.md.

Gotchas:

- Scopes compile out of release builds (`ENGINE_PROFILE=0`) and are skipped while Debug → Profiler is Off. `frame` and the waits (`wait_display`, `pace`, `wait_input`) are measured either way.
- A scope costs two tick-counter reads, and the whole profiler costs about 0.1 ms per frame on the A3D (BENCHMARKS.md). Keep new scopes out of per-triangle loops.

---

## Add a stats counter

**Files:** `src/debug/stats.h`, `src/debug/stats.c`, the code that produces the count, and `src/debug/overlay.c` to show it. Background: [PROFILING.md](PROFILING.md).

1. Add a `uint32_t` field to `EngineStats` in `stats.h`.
2. Count where the work happens: `STATS_INC(field)` or `STATS_ADD(field, n)` for per-frame totals, `STATS_SET(field, v)` for levels such as `colliders` or `particles_alive`. `stats_frame_begin()` zeroes the counters at the top of every loop iteration, and `stats_get()` returns the last complete frame.
3. CSV: append the column name at the **end** of the `STATS_HDR` string and the value at the end of the `STATS` `debugf()` in `stats_dump_csv()`, so older captures keep their column positions (`snd_starved` was appended last, in Phase 3 S2). `-Wall -Werror` checks the `STATS` format against its arguments; nothing checks the header.
4. Overlay: `page_stats()` prints eleven lines (`rows = 11`) of at most 26 characters (`TEXT_COLS`). Fit the value into a line, or add a line and raise `rows`.
5. Add the counter to the glossary in PROFILING.md.

Gotchas:

- `stats.h` has no libdragon dependency and `stats.c` is linked into the host tests, so pure-C modules can count and tests can check the result (`test_collision.c` checks `raycasts`).
- Counters stay on in release builds (`ENGINE_STATS` defaults to 1).

---

## Add a benchmark kind

**Files:** `src/scenes/benchmark_scene.h` (one line), a new `src/scenes/bench_<kind>.c`. Background: [BENCHMARKS.md](BENCHMARKS.md). The interface is `src/scenes/bench_kind.h`; `src/scenes/bench_mesh.c` (Bench = Mesh) is a complete example.

The benchmark scene runs the steps (60 warm-up and 240 measured frames each, on a frame-locked camera path) and prints the CSV rows. It owns the floor, the HUD and the engine's position table (`render/instance.h`), which it draws every frame with `instance_draw()`, one `mesh_draw()` per entry. That loop is the engine's, pinned in the hot text, and the table sits at a fixed D-cache colour ([RENDERING.md](RENDERING.md#drawing-many-objects)); neither changes for a new kind. A kind supplies its steps and sets each one up.

1. In `benchmark_scene.h`, add one line to `BENCH_KINDS_MENU` (a kind a person picks in the Debug tab's Bench item: above its end marker) or to `BENCH_KINDS_BOOT` (a kind measured only by a boot-benchmark ROM, `make BENCH=1 BENCH_KIND=<NAME>`: above that list's end marker), ending in `\`. The Bench item holds at most `MENU_MAX_OPTIONS` (24) kinds and a static assert says so when the menu's list is full: a kind that only makes sense as an unattended measurement (Layout, RSP and Display are the first three) belongs in the boot-only list:

   ```c
       X(PYRAMIDS,  "pyramids",  "Pyramids",  OPS(bench_pyramids_ops), "%d pyramids")   \
   ```

   The columns: the enum suffix (`BENCH_PYRAMIDS`); the CSV `kind` name, lower case (with the param it is the key `bench_compare.py` matches steps by); the Debug tab's Bench label (the list order is the menu order; at most `MENU_MAX_OPTIONS` = 24 kinds, checked by a static assert); `OPS(<your ops object>)`; the HUD description, with one `%d` for the step parameter. The enum, the names, the labels and the declaration of the ops object are generated from this line: nothing else in the scene or the Debug tab needs editing.
2. Write `src/scenes/bench_pyramids.c` (the Makefile compiles it automatically):

   ```c
   // Bench = Pyramids: n pyramids on the grid (param = objects)
   #include "bench_kind.h"
   #include "../render/mesh_defs.h"

   static void pyramids_build_steps(void) {
       static const int n[] = {16, 32, 64};
       for (unsigned i = 0; i < sizeof(n) / sizeof(n[0]); i++) bench_add_step(BENCH_PYRAMIDS, n[i]);
   }

   static void pyramids_setup_step(Scene *scene, int param) {
       (void)scene;
       int n = bench_layout_grid(param);            // n pillars on the grid...
       for (int i = 0; i < n; i++)                  // ...made pyramids
           bench_set_instance(i, mesh_defs_get_pyramid(), BENCH_BOX_SCALE);
   }

   const BenchKindOps bench_pyramids_ops = {
       .build_steps = pyramids_build_steps,
       .setup_step  = pyramids_setup_step,
   };
   ```

   - `build_steps` adds the steps in run order. Params must be unique within the kind; encode variants as `variant * 1000 + objects`, as Mesh does. A run holds at most 48 steps (`MAX_STEPS`), and `bench_add_step()` asserts past that.
   - `setup_step` runs before each step, after the scene's own reset (below).
   - `bench_layout_grid(n)` lays out n instances (at most 64) on the grid, each the flat pillar at `BENCH_PILLAR_SCALE`, and returns n. `bench_set_instance(i, mesh, scale)` changes one instance.
   - `bench_tex_box(slot)` gives the eight single-texture boxes, `mesh_defs_get_*()` the built-in shapes, `bench_set_floor(true)` the floor grid; `bench_order_by_texture()` reorders the instances so each texture's are drawn together (Textures, TMEM).
   - Meshes the kind builds or loads itself must stay valid until its teardown.
3. Optional hooks in `BenchKindOps`:
   - `teardown()`: runs when the run leaves the kind (the next kind of All or of a playlist, the end, an abort). Restore everything you changed outside the scene's reset: fog, `mesh_debug_*` switches, music; free meshes you built.
   - `describe(param, &value)`: returns a HUD format with one `%d` and sets `*value` (Mesh names its variant). Without it the HUD shows the list's description with the param.
   - `draw(scene)`: every frame at the start of the scene's draw, with the frame's camera (`scene_view_camera()`): CPU work that needs the final camera, such as the back-to-front order of the instance table (Bench = Alpha), or drawing of the kind's own (Bench = Sprites' billboards). The frame is recording: no `rspq_wait()`, no deferred calls.
   - `finish_step(step, param)`: prints extra CSV rows after the step's own rows. Use a new row type, never extra `BENCH` columns. `bench_rsp_span(&summary)` gives the step's RSP clock (the measured frames' spans: average, maximum, 99th percentile; [PROFILING.md](PROFILING.md#the-rsp-span-the-rsps-clock)), as the scene's `BENCH_RSPSPAN` row prints it; Bench = T3D (`bench_t3d.c`) puts it beside the CPU's and the RDP's.
   - `in_all = true`: Bench = All also runs the kind's steps, after the built-in kinds (All uses 28 of the 48 steps).
4. What the scene resets before every step, so a kind needn't: no instances, floor off, default lighting with no point lights and no shadows, no emitters or fill layers, no CPU burn, and the engine's input sync, pacing, audio mix mode and frame queue. Anything else a kind touches, it sets in every step and undoes in `teardown`.
5. Run it: Start → Debug → Bench = Pyramids, Scene = Benchmark, A. Every step runs 60 warm-up and 240 measured frames, and the scene fades back to the game's home scene at the end (the valley; the Showcase in a `T3D=0` build) (Start aborts). Or build a ROM that boots into it, `libdragon make BENCH=1 BENCH_KIND=PYRAMIDS`, or into several kinds one after another, `BENCH_KIND="ALL PYRAMIDS"`. In ares: `tools\ares_run.ps1 -Rom engine-debug-bench.z64 -Seconds 600 -Until "^BENCH_PLAYLIST,END" -OutDir build\ares`.

Limits of the interface: it covers kinds whose load is meshes in the instance table, plus what the scene's reset list above already drives. Per-frame CPU work goes in the `update` and `draw` hooks; a kind that draws something of its own (beyond the instance table) draws it from its `draw` hook (Bench = Sprites' billboards, with `billboard_draw_at()`), never inside the engine's pinned loops. The shadow pass (`instance_draw_shadows()`) casts every instance's own mesh; the grid's pillars keep the blob size they had before WC8 (`bench_layout_grid()`). The kinds that predate the list (Objects … RSP, `NO_OPS`) are still built into `benchmark_scene.c`; new kinds go in their own file.

A kind file has no `ENGINE_HOT*` code, so it leaves the hot map as it is (`tools/hot_map.py`), which keeps a stage that only adds a kind *hot-neutral* ([WORKFLOW.md](WORKFLOW.md#parallel-work-in-worktrees)).

The rows a run prints (`bench_init()`, `finish_step()`, `log_layout()`):

| Row | Printed | Contents |
|---|---|---|
| `BENCH_SETTLE,start` / `BENCH_SETTLE,done` | before the first step, when the run starts less than 15 s after reset (boot-to-benchmark ROMs) | the first step's scene is held, unmeasured, until 15 s after reset (D32) |
| `BENCH_META` | at the start | build, date, RDRAM size, kind, step count, warm-up and measured frames, `heap_pad` and `layout_pad` |
| `BENCH_HDR`, `BENCH_PRESENT_HDR`, `BENCH_PROF_HDR`, `BENCH_RSPSTATE_HDR`, `BENCH_RSPSPAN_HDR`, `BENCH_INPUT_HDR` | at the start | column names of the per-step rows |
| `BENCH_ASSET_LIST`, `BENCH_ASSET_HDR`, `BENCH_ASSET`, `BENCH_ASSET_TEX` | Bench = Assets only: the list once, one `BENCH_ASSET` row per step, one `BENCH_ASSET_TEX` row per texture request | the step's mesh: file size, load status and time, heap, counts, geometry block size and colours ([VIEWER.md](VIEWER.md#bench--assets)); an example of a kind printing its own rows from `finish_step` |
| `BENCH_RDPLOG,<kind>,<index>,<param>` | every step, 30 frames into its warm-up, in `make BENCH_RDPLOG=1` builds only | followed by that frame's RDP capture (`RDPLOG_BEGIN` … `RDPLOG_END`; golden captures, [DEBUGGING.md](DEBUGGING.md)) |
| `BENCH_LAYOUT` | once per run, before the first step's `BENCH` row | row 1: `bench_draw()`'s stack frame, the pillar's vertex and index data (addresses and sizes), its `Mesh` struct and its draw header (D26); row 2: the RDRAM buffers: libdragon's command-queue write pointer, the RDP's two command buffers, the Z-buffer and the framebuffers (D37); Bench = Layout adds one row per copy (`variant`, vertices, indices, `Mesh`, `reversed`) |
| `BENCH_PLAYLIST,END` | once, after the last kind of a `make BENCH=1` ROM (also when it has one kind) | kinds started, kinds planned, their CSV names. Fewer started than planned: Start aborted the run or the Debug tab took over |
| `BENCH` | every step | kind, step, param, frames, fps, avg and p99 ms, 1 % low, CPU avg and max, RDP busy ms and %, tris, uploads, heap KB |
| `BENCH_PRESENT` | every step | presented frames: how many, vblanks each was shown (1, 2, 3, 4+), late, average vblanks, torn, the worst torn half-line; input lag in vblanks (avg, min, max) |
| `BENCH_PROF` | every step, profiler on | average µs of `update`, `draw`, `objects`, `mesh_cull`, `mesh_light`, `mesh_tris`, `audio`, `menu`, `hud`, `dialog`, `input`, `wait_input`, `particle_draw`, `rsp_wait` (the CPU waiting for the RSP) and `audio_wait` (the part of it inside the audio update) |
| `BENCH_RSPSTATE` | every step | over the measured frames, the RSP and RDP state at each sound poll: polls, RSP running, RDP busy, RDP commands pending (`profiler_rsp_probe()`, D38); and the step's audio gaps (`snd_stats()->starved`) |
| `BENCH_RSPSPAN` | every step, debug builds (`ENGINE_RSP_SPAN`) | the RSP clock over the measured frames (Phase 4 T2): frames timed, frames lost, the span's average, 99th percentile and maximum (µs), the average lag from a frame's submission to the RSP starting it, the spans' share of the wall time (‰); then the status sampler's counts when it runs (Bench = T3D; zeros otherwise): samples, inside spans idle / audio / RSP alone / RSP with the RDP, the same outside spans, the running samples in spans with a second RDP buffer pending (`rdp_full`) and with a SYNC_FULL pending (`syncfull_pending`: the wait at the frame's start, [PROFILING.md](PROFILING.md#the-rsp-span-the-rsps-clock)), and the samples with the RDP busy |
| `BENCH_INPUT` | every step | input sync and pacing; % of frames on the latest vblank's read, its mean arrival after the vblank, the mean and worst wait, timeouts, frames `INPUT_SYNC_AUTO` did not wait (`auto_skips`) |
| `BENCH,END` / `BENCH,ABORTED` | at the end / on Start | step count and seconds / step index |

Gotchas:

- **`bench_compare.py` matches steps by (kind, param)**, so params must be unique within a kind. Kinds with variants encode them in the param: Layout, Mesh and RSP use variant × 1000 + objects (Mesh: 16, 1016 … 7016 at 16 objects).
- **The `BENCH` row is fixed.** `bench_compare.py` reads only `BENCH` rows with exactly 15 fields and skips any others (plus `BENCH_META` as a label and, with `--prof`, `BENCH_PROF` by column name). Put new data in a new row type, as `BENCH_PROF`, `BENCH_RSPSTATE` and `BENCH_LAYOUT` did.
- **The object loops are the engine's.** The scene draws the instance table with `instance_draw()` and its shadows with `instance_draw_shadows()` (`render/instance.h`, pinned in the hot-text block since Wave 5 WC8; until then the scene's own `bench_draw_objects()` and `bench_draw_shadows()`): a kind fills the table through `bench_layout_grid()` / `bench_set_instance()` or the engine's `instance_*` calls and adds no pinned code. Keep a new kind's setup out of the drawing.
- `debugf` is compiled out of release builds: `(void)` the values you only log (see `finish_step()`) and capture with the debug ROM.
- A per-step `ParticleEmitterDef` needs static storage. The benchmark copies `bench_particles` into the static `step_particles`; a stack copy produced no particles at all.

---

## Add a host unit test

**Files:** `tests/host/test_<name>.c` (new), and `tests/host/Makefile` when the test needs an engine source the harness does not build yet. Background: [DEBUGGING.md](DEBUGGING.md).

1. Write the test file, including engine headers by their path under `src/`. It ends with its suite's entry point, `void run_<name>_tests(void)`, named after the file. From `test_particle.c`:

   ```c
   #include "test.h"
   #include "render/particle_internal.h"

   static void test_particle_continuous(void) {
       particle_init();
       int e = particle_emitter_create(&def_stream, (vec3_t){0, 0, 0}, 2);
       particle_emitter_set_active(e, true);
       particle_update(0.35f);                        // 3.5 due, the slice holds 2
       CHECK(particle_alive_count() == 2);
       CHECK(particle_emitters[e].spawn_accum == 0.0f);   // backlog dropped when full
       particle_cleanup();
   }

   void run_particle_tests(void) {
       RUN_TEST(test_particle_continuous);
   }
   ```

   `CHECK(cond)` and `CHECK_NEAR(a, b, eps)` print `FAIL <test> (<file>:<line>): <expression>` and let the run continue.
2. There is nothing to register. The Makefile compiles every `tests/host/test_*.c` and writes the suite list `build/suites.inc`, one `SUITE(<name>)` line per file; `test_main.c` declares and calls every `run_<name>_tests()` from it, in file-name order. `test_main.c` and `test.h` need no edit.
3. If the code under test is not built for the host yet, add its source to `ENGINE_SRCS` in `tests/host/Makefile`: one line, `$(SRC)/<dir>/<file>.c \`, in alphabetical order (so two branches that add modules rarely touch the same line).
4. Run `libdragon exec make -C tests/host run`. It prints `<n> checks, <m> failures` (13,228 checks at Phase 4's end, 2026-12-06) and exits 1 on any failure; CI runs it through `tools/ci_build.sh`.

The shim (`tests/host/shim/libdragon.h` and `shim.c`) stands in for `<libdragon.h>`: `color_t` and `RGBA32`, `debugf` (a no-op), `assertf` (plain `assert`) and `TICKS_READ()` (always 0). There is no joypad: the action layer takes `PadState` snapshots, which a test fills in directly (`test_action.c`). Rendering, display, RSP/RDP, audio and filesystem calls are deliberately missing: code that needs them isn't host-testable. Move the pure logic into its own file instead, as `mesh_build.c` was split from `mesh.c` and `particle.c` from `particle_draw.c`, and as the sound module keeps its voice and gain logic in `snd_mix.c`. The `ENGINE_HOT*` macros and `ENGINE_NOINIT` expand to nothing on the host.

Gotchas:

- Compiled with `-std=gnu17 -Wall -Werror`: a warning fails the run.
- Every `test_<name>.c` must define `run_<name>_tests()`, or the link fails. A helper shared by several tests goes in a header (like `test.h`); a shared `.c` file must not be named `test_*.c` (the Makefile would take it for a suite) and must be added to `TEST_SRCS`, or it is not compiled.
- Objects go into one flat `tests/host/build/` directory named after the source file, so a new file can't share a basename with any other test file or any file in `ENGINE_SRCS`.
- `TICKS_READ()` returns 0, so `particle_init()` seeds `rand()` the same way on every run. Still prefer inputs that don't depend on random values (equal min and max).
- Module state is global: initialise it at the start of each test (`particle_init()`, `collision_world_init()`, `action_init()`).

---

## Add per-triangle render code

**A game rarely needs this** (Wave 5 WC8): the per-object loops a game draws with are the engine's and pinned already (objects with a mesh, the instance tables, the shadow passes; [RENDERING.md](RENDERING.md#drawing-many-objects)). This recipe is for engine code: a new renderer, a new pinned path; and for the rare game loop the engine's paths cannot express ([RENDERING.md](RENDERING.md#when-to-write-a-pinned-loop-of-your-own)). Either changes the engine's layout files.

**Why this needs care.** The VR4300's instruction cache is 16 KB, direct-mapped, with 32-byte lines: two functions whose addresses are equal modulo 16 KB share cache lines and evict each other. When the first S2 triangle loop landed on all 46 lines of libdragon's `rdpq_triangle_rsp`, every triangle paid about 1,100 extra cycles (+38 % CPU, D25), and unrelated edits moved benchmark results by about 6 % as code shifted. So the per-triangle path is linked as one contiguous "hot text" block at the start of `.text`. Details: [HARDWARE.md](HARDWARE.md), section "CPU caches and code placement".

**Files:** your render `.c` file, `src/engine/hot_text.ld`, `tools/hot_text.py`, and for its static data `src/engine/hot_data.ld`, `tools/hot_data.py`.

1. Include `../engine/hot.h` and mark the loop, and every function it calls per triangle or per group, `ENGINE_HOT`.
   - **A new source file** also needs its float constants pinned: add `*render/<file>.o(.sdata)` to the `sdata` part of `src/engine/hot_data.ld`, in one of its two parts. The per-triangle part (colour 0x1E40, 448 bytes, 392 used in the debug build) is for files with per-triangle or per-vertex code; `hot_data.py` prints its use (`constants 36/64 + 392/448 B`) and fails past 448. The per-object part (colour 0x1E00, 64 bytes; `camera.o` uses 36, so 28 are left) is for a file whose pinned code runs once per object, such as a game's own pinned scene loop; past 64 bytes the link fails with `cannot move location counter backwards` at the `. = 0x40` line of `engine.ld`, and the fix is to move the file to the per-triangle part if that has room. The compiler loads constants such as `0.5f` from the file's unnamed `.sdata` block; left unpinned they cost up to 12 % per triangle depending on the build (D37, HARDWARE.md). `hot_data.py` fails with "reads N unnamed constant(s) outside the pinned constants" until the file is listed. A file's cold code adds its constants to the same block (they cannot be told apart): keep cold code with float constants out of a file with pinned code where you can (`camera_limits.c` beside `camera.c`).
2. Mark local scratch arrays that are fully written before they're read `ENGINE_NOINIT`. libdragon compiles with `-ftrivial-auto-var-init=pattern`, which otherwise fills them on every iteration. From the curved-group triangle loop in `mesh_draw()`:

   ```c
   float n_obj[3] ENGINE_NOINIT, c_obj[3] ENGINE_NOINIT;
   float nrm[3] ENGINE_NOINIT, world_pos[3] ENGINE_NOINIT;
   ```
3. Add the object file to `src/engine/hot_text.ld`, which selects code **by object file name** (`*render/<file>.o(.text.engine_hot)`) or, for libdragon, by function section; `ENGINE_HOT` code of an unlisted file lands in the catch-all at the end. **Order matters: the block (24.9 KB after Phase 3 S7b, debug build) is larger than the 16 KB cache, so its last ~8.9 KB wrap onto its first.** It has three parts:
   - **Head:** the particle code, the per-object loops around the shadow code (`ENGINE_HOT_HEAD`), the shadow code, the floor code, the matrix table's loop (`instance_matrix_draw`, `ENGINE_HOT_LOOP_ALT`, step 5), then the floor's helpers from other files (`ENGINE_HOT_FLOOR`, such as `fog_blend_color` in `atmosphere.c`). None of it runs while `mesh_draw` does, so the tail may wrap onto it.
   - **Middle:** what every phase shares: libdragon's triangle path, its per-group mode helpers and its command-buffer switch, then fog (`atmosphere.o`), the camera math (`camera.o`) and lighting (`lighting.o`).
   - **Tail:** `mesh.o`, then the engine's per-object loops around `mesh_draw` (`scene.o`'s `scene_draw_objects`, then `instance.o`'s `instance_draw`, both `ENGINE_HOT_LOOP`, listed by object file), then the catch-all: a game's own `ENGINE_HOT_LOOP` code and any other `ENGINE_HOT` code.

   Each phase's code, from its first function to its last, must fit in 16 KB. The mesh phase runs from the middle to the end of the block (~900 bytes spare at S12a, about 110 from Phase 3 S5, **about 600 at Wave 5 WC8** in the debug build, after the per-object loops moved into the engine), so new tail code is paid from that margin: before adding per-triangle code, free bytes first, and measure with `tools/hot_map.py --icache`. Each head phase runs from its own code to the last shared function it calls, which sets the head's order: particles (fog and `mat4_mul_vec3`, the first camera function; 176 bytes spare since Phase 3 S7b's textured particles (debug build), ~300 before), then shadows (the camera math), then the floor (lighting). Code only one head phase uses goes with that phase, which is what `ENGINE_HOT_FLOOR` is for. Renaming or splitting a render file means editing this list; the particle renderer's move to `particle_draw.c` did. How this order was found: [HARDWARE.md](HARDWARE.md), "Layout rules".
4. A new drawing loop in the engine is a new phase: add its drawing function(s) to `ENGINE_DRAW` in `tools/hot_text.py`, for example `"decal": ["decal_draw"]`. (A game's own scene loops go into `tools/hot_game.py`, step 5.) Each phase is the roots plus the triangle path (`rdpq_triangle`, `rdpq_triangle_rsp`, `floorf`, `floor`), the per-group rdpq helpers and libdragon's command-buffer switch (`rspq_next_buffer` and what it calls: it runs whenever a command buffer fills, every ~20–30 triangles in libdragon's 2 KB ring, less often in the frame queue's chunks, which grow to 32 KB), extended transitively by every callee that lies inside the block (calls through function pointers are declared in `INDIRECT`). The tool fails if one of those functions lies outside the block or two of them need different lines at the same cache index. Callees outside the block are printed as notes, except those in `COLD_OK`: rare paths (block recording, a busy-RSP wait, asserts, logging) and the texture bind (`texture_bind`, which loads through libdragon's ~7 KB upload path: too large for the mesh phase; Phase 3 S6 keeps it to the binds that miss TMEM).
5. **The loop that calls your drawing function once per object** runs between every two calls, so it belongs to the phase too (D35: the benchmark's object loop once shared 36 of the mesh phase's lines, +22 µs per object). Put it in a small function of its own marked `ENGINE_HOT_LOOP` (pinned in the tail, with `mesh_draw`) or `ENGINE_HOT_HEAD` (in the head, for loops around shadow or floor code): both keep it out of line and unrenamed. Add it to the phase's roots: an engine loop in `ENGINE_LOOPS` (`tools/hot_text.py`; a `?` marks one a game links only when it calls it, as the instance tables' loops), a game scene's loop in `ROOTS` of `tools/hot_game.py` with its scene callback's stack chain in `CHAINS` there (that file is the game's part of the checks: a name it lists that is not in the ELF is noted, not failed, so a ROM without that scene still passes). An engine loop reached through a cold wrapper of the engine's (`instance_draw_shadows` around `instance_shadow_casters`) is declared in `ENGINE_ENTRY` (`tools/hot_data.py`), so the wrapper's frame counts in the stack model. And pin what it calls per object (`mat4_from_srt` is `ENGINE_HOT`). **A loop that never runs in a scene with another loop of the tail can share that loop's lines** (`ENGINE_HOT_LOOP_ALT`, in the head, out of the tail's room: the engine's matrix-table loop `instance_matrix_draw`; the tail wraps onto it, and its own mesh phase in the checker guarantees it shares no line with the mesh code): give it a mesh phase of its own as a variant (`ENGINE_VARIANTS` in `tools/hot_text.py`, `"mesh_matrix": ("mesh", ["instance_matrix_draw"])`; a game's own in `VARIANTS` of its `hot_game.py`), with its chain under that name, keep it under about 200 bytes, and draw from the engine's pinned table (`src/engine/instance_table.h`) so the per-object reads have a fixed place too.
6. Verify with `libdragon exec bash tools/ci_build.sh`, which checks both ELFs, or directly:

   ```powershell
   libdragon exec python3 tools/hot_text.py build/debug/engine-debug.elf --verbose
   ```

   The first output line gives the block size and a status per phase. A function of yours in the block that no root reaches fails as "in the hot block but reached from no phase's roots": give its loop a root (step 5), or, if it is there for a path the scan cannot follow, an `ORPHAN_OK` entry with the reason. `tools/hot_map.py <elf>` prints the block's functions and the pinned data with offsets instead of addresses, and `--diff <base.elf>` only what differs from another build: a change whose map differs from its base's is "hot-changing" and needs the extra checks of [WORKFLOW.md](WORKFLOW.md#hot-neutral-or-hot-changing).
7. Static data the loop touches (arrays, counters, lookup tables): run `libdragon exec python3 tools/hot_data.py build/debug/engine-debug.elf --verbose`. A note "unpinned data on the stack's lines" means a variable shares D-cache lines with the loop's own stack frames (D34). Pin it: add its input section (`.bss.<name>`, `.sbss.<name>`, `.rodata.<name>`, qualified by object file) to the matching group of `src/engine/hot_data.ld` and its name to that group in `GROUPS` in `tools/hot_data.py`; a large per-loop array gets its own group at a colour clear of the stack range the tool prints (`tools/stack_map.py <elf> <call path>` lists the phase's stack frames and their colours). A new phase also needs its call chain in `CHAINS` (the scene callbacks are function pointers). Data the loop reaches **through a pointer** (a struct passed in, a scene field) is invisible to the disassembly scan: declare it in `REACHED`, and prefer a pinned copy made once per frame, as `scene_draw()` does for the camera and lighting (D35), or a copy at a fixed colour, as `mesh_finalize()` makes of a mesh's face groups and materials. To check that placement no longer depends on layout, build with `make LAYOUT_PAD=448`, which moves every unpinned function and static variable by 448 bytes: the tools' output must not change, and on the A3D the plain and padded builds should agree within ±2 % on the mesh steps (WORKFLOW.md).
8. Benchmark the change; near the 5 % limit, use a same-ROM A/B (see [Contributing a change](#contributing-a-change)), and check the golden RDP captures if the triangles must stay the same ([DEBUGGING.md](DEBUGGING.md)).

**Cold code that runs once per draw** (a setup function called from the drawing loop at an object's first group, a mode helper, a bind): it is too big for the hot block, but where the linker puts it decides whether each call evicts the loop that called it (2–5 % of a scene, [HARDWARE.md](HARDWARE.md), "Warm code"). Keep it `noinline` and out of `ENGINE_HOT`, add its name to `COLD_OK` and to `WARM` in `tools/hot_text.py`, and add its section to the warm block in `src/engine/hot_text.ld` (`*render/<file>.o(.text.<function>)`), after the existing ones. Run `hot_text.py --verbose`: the `warm` rows name the mesh-phase functions it shares lines with. Per-triangle or per-vertex code among them means the position is wrong; then measure positions on the console before choosing one (the five measured layouts are in [BENCHMARKS.md](BENCHMARKS.md)). The two slot offsets at the top of the block are sizes: a function in a slot that grows past it makes `hot_text.py` fail with the instruction to raise them.

Gotchas:

- `ENGINE_NOINIT` on an array that is read before it's written reads garbage.
- Drawing code runs while the frame queue records: no `rspq_wait()` and no libdragon deferred calls in it ([Add a scene](#add-a-scene), gotchas).
- To see what the compiler made of a loop: `libdragon exec bash tools/disasm.sh build/debug/engine-debug.elf <function>`. A loop that writes one float array while reading another may reload its inputs after every store; `restrict` or local copies fix that, and the disassembly shows whether it happened (HARDWARE.md, "Pointer aliasing").
- Keep setup, logging and rare paths out of `ENGINE_HOT`: every byte moves the wrap point. Texture uploads stay outside the block on purpose: their ~7 KB of libdragon code would push the mesh phase to about 17 KB and onto `rdpq_triangle_rsp`'s lines, so `mesh_draw()` avoids repeat uploads instead.
- The Makefile inserts `hot_text.ld` into libdragon's `n64.ld` after the boot code (as `build/<variant>/engine.ld`) and stops if that anchor is missing, which a libdragon upgrade could cause.

---

## Add a sound

**Files:** `assets/audio/sfx/` or `assets/audio/music/`, the game's sound bank (the demo's: `src/scenes/game_sounds.h` for the ids, `src/scenes/game_sounds.c` for the rows), and the code that plays the sound. Nothing in the engine's `src/audio/` changes. Background: [AUDIO.md](AUDIO.md#the-sound-bank).

1. Put the WAV in `assets/audio/sfx/` (effects, **mono**) or `assets/audio/music/` (music). The Makefile converts it with `audioconv64` (VADPCM by default: `AUDIOCONV_SFX_FLAGS` / `AUDIOCONV_MUSIC_FLAGS`) to `filesystem/audio/<sfx|music>/<name>.wav64`.
2. Add an id to the game's enum (the demo's `SoundId` in `game_sounds.h`): in the demo, an effect next to the other effects (between `SFX_MENU_OPEN` and `SFX_COLLISION` it joins the Bench = Audio effect load), music next to `BGM_DEMO`. The id is the row's index, so the enum and the table must list the same rows.
3. Add its row to the bank (the demo's `game_sounds[]` in `game_sounds.c`): path, bus, volume (0–1), priority, and for a positional effect the distance at which it starts to fade and the distance at which it is silent (0, 0 otherwise):

   ```c
   [SFX_DOOR_OPEN] = { "rom:/audio/sfx/door_open.wav64", SND_BUS_SFX, 0.80f, PRIO_WORLD, 150.0f, 1200.0f },
   [BGM_TOWN]      = { "rom:/audio/music/town.wav64",    SND_BUS_MUSIC, 0.65f, 0, 0, 0 },
   ```
4. Play it: `snd_play(id)` (UI sounds, centred), `snd_play_at(id, position, gain)` (world sounds, panned and attenuated from the listener), or `snd_music_play(id, fade_s)` (music: loops and crossfades from the current track).
5. Build, then listen with Sound → Master = On: the demo boots muted. The debug log's `Sound bank: … effects open, … tracks, … missing` line, right before `Audio initialized`, counts what was found.

A game of your own starts its bank the same way, in its own files: an enum of ids, a `const SoundDef` table, and `SND_BANK(table)` in `main()` before `engine_init()` (the two-sound example in [AUDIO.md](AUDIO.md#define-a-bank)). A game that switches banks between levels keeps the sounds every level plays in the same rows of every bank ([AUDIO.md](AUDIO.md#switching-banks-between-levels)).

Gotchas:

- A missing file, or a path naming the `.wav` instead of the `.wav64`, is one debug log line when the bank loads (`Sound bank: id <n>: <path> not in the ROM, silent`), and the sound stays silent; nothing asserts. Read the log when a new sound is not heard.
- Effects must be mono (debug builds assert when the bank loads otherwise; a stereo effect would take the next voice's channel) and share one encoding: a voice's sample ring is reused from effect to effect, and libdragon asserts when a ring moves between encodings after Opus or ULC (D31). Music can mix encodings. Keep effects VADPCM (the default): an Opus effect playing on two voices at once asserts (`opus decode error`, [AUDIO.md](AUDIO.md#setup-and-channels)).
- A bank holds at most `SND_MAX_SOUNDS` rows (64; the demo's `game_sounds.c` checks its count at compile time). For more, add `CFLAGS += -DSND_MAX_SOUNDS=128` to the game's `game.mk` (the demo's: `src/scenes/game.mk`) and rebuild from clean ([AUDIO.md](AUDIO.md#limits-and-their-defines)).
- Any sample rate plays: loading the bank raises the channel limits to the fastest sound (D30). Rates above the 22,050 Hz output only cost memory and mixer time, so resample them (`--wav-resample 22050` in the `AUDIOCONV_*` flags) unless the source needs them.
- An effect only takes a voice from a sound of equal or lower priority; when all eight voices hold more important sounds it is dropped (`snd_stats()`). The demo's UI sounds use `PRIO_UI`, its world sounds `PRIO_WORLD` (`game_sounds.c`).
- Positional gains are set when the sound starts; keep the listener current with `snd_set_listener()` every frame (the demo passes its camera).
- Music must be wav64: the Makefile also converts `*.xm` to `.xm64`, but nothing plays it. Opus music needs `SND_OPUS=1` (AUDIO.md).
- Generated audio is git-ignored and tied to the libdragon version: after a submodule change run `libdragon make clean` (a stale file asserts `invalid version`). Changing an `AUDIOCONV_*` flag does not re-encode files that already exist; clean then too.

---

## Draw into an offscreen surface during a frame

**Files:** your scene or module. Background: [ENGINE.md](ENGINE.md#after-a-sync_full-inside-a-frame-d48); for cached text use a `UiLayer` ([UI.md](UI.md)), which does all of this.

1. Allocate the surface once (`surface_alloc(FMT_RGBA16, w, h)`, `w` a multiple of 8 if you will blit it in copy mode) and free it through `engine_call_after_rdp()`: the RDP may still read it when your code is done with it.
2. In draw code, when its content changed: `rdpq_attach(&surf, NULL)`, draw, then **`engine_detach()`**, never `rdpq_detach()`. Then set the scissor again (`rdpq_set_scissor(0, 0, display_get_width(), display_get_height())`): the detach restores the frame's target, not its scissor.
3. Call `tmem_invalidate()` if you uploaded a texture by hand while drawing into it ([TEXTURES.md](TEXTURES.md), "Other TMEM clients").
4. Run `tools/check_rdp_sync.sh` (CI does): it refuses a bare `rdpq_detach()`.

Gotchas:

- Without the wait in `engine_detach()` the RDP can stop for good on the console, and not in the emulator (D48). It showed only when the surface was cleared and nothing else was drawn into it, once in several tries: test on the console with the surface in every state it can have.
- A nested target costs a `SYNC_FULL`: the RSP waits until the RDP has drawn everything sent so far. Do it when the content changes, not every frame.
- No Z-buffer is attached with `NULL`: draw without Z, or pass a Z surface of the same size.

## Add dialog

**Files:** `assets/dialog/<name>.json`, the scene that plays it. Background: [DIALOG.md](DIALOG.md).

1. Write the conversations in `assets/dialog/<name>.json` (format: DIALOG.md "Source format"; `assets/dialog/demo.json` shows every feature). The Makefile compiles each JSON file to `rom:/dialog/<name>.dlg`; there is nothing to register.
2. In the scene: load the bank in `on_init` (`dialog_bank_load()`), `textbox_init()` a `TextBox`, and free both in `on_cleanup` (`textbox_close()`, `dialog_bank_free()`): Reset Soak must still show a zero heap delta.
3. Write the hooks for the events, conditions and variables the JSON names. Log unknown names (`ENGINE_LOG`), so a typo in the JSON shows in the USB log.
4. Start a conversation with `dialog_start()` + `textbox_open()`, and push the engine's UI context (`action_ctx_ui`) for the player who reads it: it is modal, so the scene's own controls, Start and the Debug shortcuts see nothing while it is open. While `textbox_active()`: `UiInput ui = action_ui(p); textbox_update(&box, &ui, dt);`; pop the context when it closes. Draw it in `on_post_draw` with `textbox_draw(&box, style)` inside a `PROF_DIALOG` scope.
5. Build: a JSON mistake stops `make` with its location. Test in ares, then on the A3D in every UI style.

Gotchas:

- Hooks run inside `dialog_start()`, `dialog_advance()` and `dialog_choose()` (when a line starts), so an event handler must not start another conversation on the same runner.
- The dialog font (`FONT_UI_VAR`) covers ASCII 0x20–0x7E only; the compiler rejects anything else.
- A text box covers the bottom of the screen: hide or move HUD elements under it (the demo hides its bottom band).
- Render any other laid-out paragraph with `text_render_paragraph()`, not `rdpq_paragraph_render()` (UI.md, "Text and the render mode").

---

## Add a font

**Files:** `assets/fonts/<name>.ttf` (and its licence beside it), the game code that loads it. Background: [UI.md](UI.md#fonts).

1. Put the TTF in `assets/fonts/` with its licence (`<name>.txt`, as `monogram.txt` and `at01.txt` are). The Makefile converts every `assets/fonts/*.ttf` to `rom:/fonts/<name>.font64` with `MKFONT_FLAGS` (`--monochrome --range 20-7F`): plain, no outline, printable ASCII. Nothing to register in the build.
2. Load it once after `engine_init()`, into a game font id, from init or update code (`main()` after `engine_init()`, `on_init`, `on_update`, the app's `on_frame`), never from a draw callback (it returns false there: loading builds rspq blocks): `text_load_font(FONT_GAME(0), "rom:/fonts/<name>.font64")`. Ids `FONT_GAME(0)` to `FONT_GAME(FONT_GAME_COUNT - 1)` (5–8) are the game's; the engine's four stay as they are. Check the result: a missing file returns false with a log line, and nothing is registered.
3. Use it: `TextBoxConfig.font_id = FONT_GAME(0)` for direct text, `hud_panel_line(..., FONT_GAME(0), ...)` for a HUD line, and for the menu and the text box a `UiStyle` of your own whose `font_title` / `font_body` / `font_dialog` name it (copy a built-in style into a static `UiStyle`, change the fonts, `menu_view_set_style()`; UI.md shows it).
4. Free it with `text_free_font(id)` when it is no longer needed (it is freed once the RDP is past the frames that used it); fonts a game keeps for its whole run need nothing. After a free, text that still names the id draws nothing (the text box falls back to `FONT_UI_VAR`): switch styles and HUD lines to another font first.
5. Build and look at it in ares in every place it is used: menu rows, HUD lines and choice rows have fixed text boxes.

Gotchas:

- The widgets' text boxes are laid out for the 8–10 px built-in fonts (menu rows 9 px above the baseline and 5 below, HUD lines 8 and 4): a taller font is clipped. Larger text needs a style with larger metrics, or direct `text_draw()`.
- A font in a menu, HUD panel or text box must be monochrome (the Makefile's default): those cache their text in UI layers, where an outlined or anti-aliased font loses its pixels (UI.md, "Fonts for cached text").
- `MKFONT_FLAGS` applies to every font in `assets/fonts/`; there are no per-font flags yet.
- More than four game fonts: set `FONT_GAME_COUNT` larger for the whole build, `CFLAGS += -DFONT_GAME_COUNT=8` in the game's `game.mk` and a clean build (`text.h` guards it with `#ifndef`; [CONFIG.md](CONFIG.md#how-to-change-a-limit)).
- Generated fonts are git-ignored and tied to the libdragon version: after a submodule change run `libdragon make clean` (a stale file asserts in libdragon's loader).

---

## Add an atmosphere preset

**Files:** the scene (or a game file) that defines and applies it. Background: [LIGHTING.md](LIGHTING.md#presets).

1. Define an `AtmospherePreset` with static storage: `name`, `fog` (enabled, colour, near and far distances in world units), `sky` (enabled, 1–5 bands top to bottom), `bg_color`, `lighting` (sun intensity, sun colour, ambient, and optionally `direction`, towards the sun; left all zero, the scene keeps its own light) and `grade` (a `GradeId`, or `ATMOSPHERE_GRADE_KEEP` to leave the grade alone). LIGHTING.md has a complete one.
2. Make the bottom sky band, the fog colour and `bg_color` one colour: distant geometry then fades into the horizon without a seam.
3. Apply it where the time of day changes, in `on_init` or `on_update`: `scene_apply_atmosphere(scene, &my_preset)` sets fog, sky, grade, the scene's sun and ambient, and its background. For only the engine-wide part (fog, sky, grade) call `atmosphere_apply(&my_preset)`; for only the light, `atmosphere_preset_light(&my_preset, &scene->lighting)`.
4. Leave fog, sky and grade as they are when the scene ends: the next `scene_init()` puts them back to the game's defaults (Wave 5, F23), unless the next scene inherits them (`SCENE_INHERIT_ATMOSPHERE`, `SCENE_INHERIT_GRADE`: [SCENE_SYSTEM.md](SCENE_SYSTEM.md#what-a-scene-starts-from)). For a preset every scene should start with, call `atmosphere_apply(&preset)` in `main()` before the first scene: its fog, sky and grade then are the defaults (each scene still takes its light from it with `atmosphere_preset_light()`).
5. Look at it in ares from far and near: the fog distances are world units, and the panorama's haze follows the fog's far distance.

Gotchas:

- The colour grade costs about 1.6 ms of RDP time per frame while it is on (LIGHTING.md, "Colour grade and fade"): `GRADE_OFF` when the preset does not need it.
- A world much larger or smaller than the demo's (a floor 1,000 units across) also needs the panorama's haze range scaled: `sky_haze_set_range()` once after `engine_init()` (LIGHTING.md, "The panorama's haze range").
- A `direction` of all zeros keeps the scene's sun direction; any other is normalised. The sun's height also aims the projected shadows: below `direction[1]` 0.05 there are none.
- The built-in seven are `atmosphere_presets[]` (by id: `atmosphere_get_preset()`); a game's presets need no table or count, and `ATMOSPHERE_PRESET_COUNT` stays 7.

---

## Change the floor

**Files:** your game's `game.mk` (the demo's: `src/scenes/game.mk`). Background: [LIGHTING.md](LIGHTING.md#the-floor).

1. Choose the values: `FLOOR_Y` (its height, and the shadows' default plane), `FLOOR_HALF_SIZE`, `FLOOR_TILES` (tiles per side), `FLOOR_LIGHT_R/G/B` and `FLOOR_DARK_R/G/B` (the two tile colours before lighting, which `floor_set_colors()` changes at run time), all in `src/render/floor.h`; the blob shadows' `SHADOW_BLOB_RADIUS_DEFAULT` (`lighting.h`) and `SHADOW_BLOB_REFERENCE_BOUND` / `SHADOW_BLOB_MAX_HEIGHT` (`shadow.h`) go with a new world scale.
2. Set them with `-D` in `CFLAGS` in the game's `game.mk`, for example `CFLAGS += -DFLOOR_Y=0.0f -DFLOOR_HALF_SIZE=1000.0f` (the Makefile includes `game.mk` for every file of the build), then `make clean` (with `GAME=<dir>` for a game in a directory of its own) and build: the build does not track `CFLAGS`, and `floor.c`, `lighting.c` and `shadow.c` must all see the same values. Never `#define` them in a game file: only that file would see them, and the floor and the shadow plane would disagree.
3. Put your ground colliders' tops at `FLOOR_Y` and stand your props on it (the Legacy scene's ground and platform and the Showcase's courtyard follow it; the Legacy scene's other props are placed for −100).
4. Run CI: `tools/hot_data.py` reports `floor.o`'s pinned constant block (a value that is not a round float, such as 333.3, adds a constant there) and the floor grid (more than 10 tiles per side costs about 8 KB of pad).

Gotchas:

- **Colours at run time** (a floor per level): `floor_set_colors(light, dark)` in the scene's `on_init`, no rebuild (Wave 5 WC8); the next scene starts from the game's colours again unless it sets `SCENE_INHERIT_FLOOR` ([LIGHTING.md](LIGHTING.md#the-floor)). The plane, the size and the tiles stay compile-time. Draw your own ground mesh instead of `floor_draw()` for anything else, and set `shadow.floor_y` to its height.
- The defaults are the demo's world scale (a 1,000-unit floor at y = −100); the presets' fog distances and the panorama's haze range are scaled to it too ([LIGHTING.md](LIGHTING.md#the-panoramas-haze-range)).

---

## Add terrain to a scene

**Files:** the ground's `.blend` (or the script that builds it, `<assets>/blender/`), `<assets>/terrain/<name>.json` (committed), the scene. No engine file. Background and the API: [TERRAIN.md](TERRAIN.md); the worked example: `examples/terrain/` (`make GAME=examples/terrain`).

1. **Make the ground in Blender** (the model's own `.blend` when the scenery is a Tiny3D model, so the field fits it) and name its objects so a pattern finds them (`terrain*`). Name the things that stand in the way too: trunks and pillars (`pine_*_trunk`), walls (`wall_*`). A post is its object's bounding box, so name the trunk objects, not whole trees (a crown widens the post), or give every post one radius with `--post-radius`.
2. **Cast the field:** `blender --background --factory-startup <file>.blend --python tools/blender_heightfield.py -- --ground "terrain*" --posts "pine_*" --boxes "wall_*" --spacing 1 --out <assets>/terrain/<name>.json` (add `--origin` and `--size` to choose the grid; one Blender unit between samples is the usual detail). Its `HEIGHTFIELD` row says the size, the holes and the solids. Commit the JSON.
3. **Build:** nothing to add, the Makefile builds every `<assets>/terrain/*.json` into `rom:/terrain/<name>.hf`; a mistake in the source stops the build with its reason. A field larger than the limits needs `CFLAGS += -DHEIGHTFIELD_MAX_SAMPLES=...` (or `_SIDE`, `_POSTS`, `_BOXES`) in the game's `game.mk` and a clean build: the Makefile hands the same defines to the tool.
4. **Load and register in `on_init`:** `heightfield_load(&field, "rom:/terrain/<name>.hf")` into a static `HeightField`, then `collision_add_heightfield(&scene->collision, &field, COLLISION_LAYER_ENV, COLLISION_LAYER_ALL, NULL)` and keep the handle. Physics bodies now rest on it, and `camera_set_collision(&scene->camera, &scene->collision, COLLISION_LAYER_ENV)` keeps the camera out of it.
5. **Free in `on_cleanup`:** `collision_remove()` with the handle, then `heightfield_free()`.
6. **Look at it:** `heightfield_debug_draw()` in `on_post_draw` (debug builds) draws its grid, its steep edges and its solids around a point; `heightfield_debug_describe()` makes a HUD line.

Gotchas:

- **The field is not drawn.** Draw the ground as a model or meshes from the same source; a mesh of the field's own triangles (the example's `terrain_mesh.c`) differs from the queries' bilinear surface by at most a quarter of a cell's twist.
- **One height per point.** A bridge, an arch or a platform is a box collider (or a box in the field's solids) over it; a stair narrower than a cell is a ramp.
- **More than 64 obstacles:** put them in the field (`--posts`, `--boxes`), not in the collision world, which holds 64 colliders.
- **Bodies creep down slopes**: the physics has no static friction; a ball rests in a hollow or on the level ([TERRAIN.md](TERRAIN.md#the-collider-and-physics)).
- **A field never follows an object:** `scene_object_set_collider()` refuses its handle. Changing its `edge` after registering it needs `collision_update_heightfield()`.
- **Check `heightfield_load()`'s status** in a game: in a release build a refused file is an empty field with no log line.
- **A static in your game named like one of the engine's pinned statics** (`grid`, `g_fog`, `view_camera` ...) is fine: the linker places each by its object file, and since 2026-12-06 `tools/hot_data.py` checks the one that lies in its pinned group and notes the other. A static FUNCTION in code you mark `MODEL_HOT` still needs a name no other function has (`tools/hot_text.py` goes by name and refuses the duplicate).

---

## Make something walk on it

**Files:** the scene. Background: [TERRAIN.md](TERRAIN.md#walking).

1. **Define the walker once**, from the defaults: `static const WalkerDef npc = WALKER_DEF(.radius = 24.0f, .height = 120.0f, .max_slope = 0.7f);` (engine units; one Blender unit is 64). Add `COLLISION_LAYER_DEFAULT` to `.mask` to keep it off objects whose colliders are on that layer, `.ledges = WALKER_LEDGE_STEP_OFF` to let it walk off edges, `.slide = WALKER_SLIDE_AXES` for grid-like movement, `.steep = WALKER_STEEP_ALONG_STEP` to let it cross and zig-zag up hills steeper than its slope.
2. **Put it on the ground:** `walker_ground(&npc, &scene->collision, x, z, HEIGHTFIELD_FAR, &g)` gives the height to start at; keep the feet as a `vec3_t`.
3. **Each frame in `on_update`**, the step it wants (its speed times `dt`, in the direction the stick or the AI chose): `walker_move(&npc, &scene->collision, feet, dx, dz, &r); feet = r.position;`. `r.hits` says what stopped or pushed it, `r.wall_normal` which way the wall faces, `r.grounded` whether it still stands.
4. **Draw it at its feet** (an object's position, `feet.y` plus half its height for a mesh centred on its middle), and ease a camera's height toward the feet if steps should not jolt it.
5. **Falling and jumping are yours:** with `WALKER_LEDGE_STEP_OFF`, when `r.grounded` is false move the feet down under gravity yourself until `walker_ground()` finds ground under them, then walk again.

Gotchas:

- **Keep `feet.y` at the last result's `ground_y`**: it is the height the next step's limits are measured from.
- **`step_height` is for tops, `slope_slack` for the terrain**: a hill is climbed by its slope alone, a box or a stair by the step height. Keep the slack small (it counts per step: a slow walker's short steps would otherwise climb steeper than `max_slope`); a kerb in a height field is a steep ramp one cell wide, so make kerbs boxes.
- **Long steps are cut into sub-steps** of at most `max_step` (default: the radius), up to `WALKER_MAX_SUBSTEPS` (8) per call, so a step up to 8 radii cannot pass through a thin wall; past that the walker can (it does not sweep): split a faster move into several calls. A step that leaves the ground does so at the first sub-step where it can.
- **`WALKER_UNRESOLVED`**: the body could not be pushed out of everything (a gap narrower than it): the feet stayed where that step began. A game that wedges walkers between moving things can nudge them or ignore it.
- **Trigger colliders** are not ground and not in the way: test them with `collision_test_all()` as before.
- **Cost** grows with every collider and solid in the mask; Bench = Terrain's `walker` row measures a walker on the valley's 85 solids.

---

## Contributing a change

Every change passes the stage gate of [ROADMAP_v2.md §6.4](ROADMAP_v2.md#64-hardening-test-plan) before it is committed, one stage per commit:

1. **CI script.** `libdragon exec bash tools/ci_build.sh` builds both ROMs (failing on any compiler warning), runs the host tests, checks the budgets (`rom_budget.py`: release ROM ≤ 4096 KB, text + data + bss ≤ 1024 KB) and checks the hot-text and hot-data layout (`hot_text.py`, `hot_data.py`, on both ELFs). GitHub Actions runs the same script on every push.
2. **ares smoke test.** The ROM boots, the menu works, and the change is visible where it should be.
3. **A3D checklist.** The items of ROADMAP_v2 §11.2 for the areas touched, run on the console (`sc64deployer upload`, reset, the USB log). ares is lenient; the Analogue 3D decides.
4. **Benchmark.** Run the affected kinds (or All) with the debug ROM on the A3D and compare the capture with the previous stage's CSV:

   ```powershell
   tools\usb_capture.ps1 start build\capture.log    # then reset the console and run the benchmark
   tools\usb_capture.ps1 stop                       # once BENCH,END is in the log
   libdragon exec python3 tools/bench_compare.py docs/benchmarks/2026-12-03-w5-wc8-all-bootbench-debug-a3d.csv build/capture.log
   ```

   `usb_capture.ps1` runs `sc64deployer debug` detached, so the capture survives the terminal that started it; stop it before the next `sc64deployer upload`, which needs the COM port. `bench_compare.py` reads UTF-8 or UTF-16 files (Windows PowerShell 5.1's `Tee-Object` and `>` write UTF-16) and takes the `BENCH` rows (and `BENCH_META` as a label) from a raw log. A step regresses when its CPU average grows by more than 5 % **and** more than 0.15 ms (`--threshold`, `--noise-ms`), or when it held 60 FPS (≥ 59.5) and no longer does. Exit status 0 = clean, 1 = regression, 2 = bad input. `--prof mesh_tris,particle` adds those `BENCH_PROF` slots per step, with µs per drawn triangle (not gated), and `tools/bench_slots.py <base> <new>` lists every slot's difference. No regression above 5 % unless the stage intends it; paste the output into the commit message.
5. **Record it.** Add a BENCHMARKS.md section with the stage's proof and commit the `BENCH` lines as `docs/benchmarks/<date>-<stage>-<kind>-debug-a3d.csv` (`<stage>` as `p3-s8` or `w5-wc8`; `-bootbench` after the kind for a `BENCH=1` ROM), for example `Select-String '^BENCH' build\capture.log | % Line | Set-Content -Encoding utf8 <file>` (PowerShell; `grep '^BENCH' build/capture.log > <file>` in a POSIX shell). Each stage's CSV is the next stage's comparison point (a moving baseline; the current one is `docs/benchmarks/2026-12-03-w5-wc8-all-bootbench-debug-a3d.csv`), and only runs of the same console sitting compare (the firmware and overclock setting move every number, D41); the Phase 3 exit compares against the Phase 3 start on the current console setup, `docs/benchmarks/2026-12-02-p3-start-p2s13-all-bootbench-debug-a3d.csv`.

Several stages can be developed at once, each in its own git worktree, and integrated and run on the console one after another: [WORKFLOW.md, "Parallel Work in Worktrees"](WORKFLOW.md#parallel-work-in-worktrees).

**Unattended runs.** `libdragon make BENCH=1` builds `engine-debug-bench.z64` in `build/debug-bench` (its own directory and ROM, so the normal build is untouched); it boots straight into All, or into one kind with `BENCH_KIND=<kind>` (the `BenchKind` name without `BENCH_`, e.g. `AUDIO`), and returns to the game's home scene afterwards (the valley; the Showcase in a `T3D=0` build, `engine-debug-bench-plain.z64`, the CPU path alone, which is what records made before 2026-12-06 compare with). Its first step's scene is held, unmeasured, until 15 s after reset, because the A3D runs slower for several seconds after every reset (D32, `BENCH_SETTLE` rows). `BENCH_VALIDATOR=1` starts it with RDP Check on, `BENCH_RDPLOG=1` captures one frame per step (golden captures, [DEBUGGING.md](DEBUGGING.md)). `libdragon make BUILD=release BENCH=1` gives `engine-bench.z64` in `build/release-bench`, but release builds print no CSV, so capture with the debug variant.

**When to use a same-ROM A/B.** Timings depend on code and data layout, not only on the code you changed. Separate builds moved by about 6 % from unrelated edits (I-cache placement, D25), and identical code running on two copies of the same mesh data differed by up to 9 % (D-cache aliasing, D26). When a render change lands near the 5 % limit, build the old and the new code into **one** ROM, run them interleaved as extra benchmark steps with distinct params, decide, then remove the scaffolding. The S2 Mesh A/B did this: commit 44203e6 is the measured build, 95e2d40 removed it, and the method and results are in BENCHMARKS.md (Phase 2 · S2) and HARDWARE.md. Bench = Mesh keeps such pairs for good, behind debug switches: each shape with and without submission (`mesh_debug_set_skip_submit`) and with and without vertex reuse (`mesh_debug_set_no_reuse`).

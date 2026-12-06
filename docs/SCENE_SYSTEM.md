# Scene & World Management

The scene system organizes the engine into self-contained units of content. Each scene owns its own camera, lighting, collision world, physics world, objects, and textures. A scene manager handles loading, unloading, soft resets and transitions between scenes.

## Architecture

```
SceneManager
├── current: Scene*
│   ├── Camera          (orbital / fixed / follow)
│   ├── LightConfig     (Blinn-Phong parameters)
│   ├── CollisionWorld  (up to 64 colliders)
│   ├── PhysicsWorld    (up to 32 bodies; raycasts the collision world)
│   ├── SceneObject[]   (up to 32 objects; each can own a collider and a body)
│   ├── Textures        (declared paths/slots, loaded on init)
│   ├── Callbacks       (on_init, on_update, on_draw, on_post_draw, on_cleanup)
│   └── reset_requested (soft reset on the next update)
├── pending: Scene*     (next scene during transitions)
└── transition state    (type, progress, phase)
```

### Ownership Model

| Component | Owner | Lifetime |
|-----------|-------|----------|
| Display, Z-buffer | `engine_init()` (`src/engine/engine.c`) | Application |
| Input, fonts, audio | `engine_init()` or `engine_init_ex()` (initialized once; fonts and audio as the game's `EngineConfig` says) | Application |
| Start menu (global) | the game's (the demo's: built by `game_menu_init()`, `scenes/game_menu.c`), driven by the engine's menu driver (`ui/menu_driver.c`) in the scenes that offer it (Showcase, Legacy, viewer) | Application |
| Camera, lighting, collision, physics | Scene | Scene load/unload |
| Objects, textures | Scene | Scene load/unload |
| Fog, sky, colour grade, panorama, shading override, action names, rumble, floor colours, the material effects' clock | the engine, set by the scene that runs | back to the game's defaults at every `scene_init()` unless the scene inherits them ([What a scene starts from](#what-a-scene-starts-from)) |

## Defining a Scene

Scenes are code-defined C files with callback functions. Each scene is a static `Scene` struct returned via a getter function.

### Scene Header

```c
// src/scenes/my_scene.h
#ifndef MY_SCENE_H
#define MY_SCENE_H
#include "../scene/scene.h"
Scene *my_scene_get(void);
#endif
```

### Scene Implementation

```c
// src/scenes/my_scene.c
#include "my_scene.h"
#include "../input/action.h"
#include "../render/floor.h"
#include "../render/mesh_defs.h"

enum { ACT_JUMP = ACTION_GAME_FIRST };   // your actions (INPUT.md); bound in a context you push

static void my_init(Scene *scene) {
    // Declared textures are already loaded, and scene_init() has reset the
    // camera to CAMERA_DEFAULT: set your own view here
    CameraConfig view = CAMERA_DEFAULT;
    view.distance = 500.0f;
    camera_init(&scene->camera, &view);

    // Ground collider, top at FLOOR_Y
    collision_add_aabb(&scene->collision,
        (vec3_t){-500, -180, -500}, (vec3_t){500, -100, 500},
        COLLISION_LAYER_DEFAULT | COLLISION_LAYER_ENV,
        COLLISION_LAYER_DEFAULT | COLLISION_LAYER_ENV, NULL);

    // An object: start from SCENE_OBJECT() (visible, active, scale 1), never
    // from a zeroed SceneObject, which is invisible, inactive and at scale 0.
    // A mesh and no on_draw: the engine draws it (and its shadow, below)
    mesh_defs_init();
    scene_add_object(scene, &SCENE_OBJECT(
        .position = {0.0f, FLOOR_Y + 100.0f, 0.0f}, .scale = {40.0f, 100.0f, 40.0f},
        .mesh = mesh_defs_get_pillar(), .flags = SCENE_OBJ_CASTS_SHADOW));
    scene->lighting.shadow.mode = SHADOW_BLOB;
}

static void my_update(Scene *scene, float dt) {
    // The engine polled the controllers just before (input_poll): read actions
    if (action_pressed(0, ACT_JUMP)) scene->objects[0].position.y += 10.0f;
}

static void my_draw(Scene *scene) {
    floor_draw(scene_view_camera(), scene_view_light());   // 3D geometry
    scene_draw_shadows(scene);                             // after the floor, before the objects
}

static void my_post_draw(Scene *scene) {
    // After all objects: particles, HUD text, menus
}

static void my_cleanup(Scene *scene) {
    // Free what on_init allocated by hand (declared textures are freed for you)
    mesh_defs_cleanup();
}

static Scene my_scene = {
    .name = "My Scene",
    .texture_paths = {"rom:/tree.sprite"},
    .texture_slots = {8},
    .texture_count = 1,
    .world_offset = {0, 0, 0},
    .bg_color = {0x10, 0x10, 0x30, 0xFF},
    .on_init = my_init,
    .on_update = my_update,
    .on_draw = my_draw,
    .on_post_draw = my_post_draw,
    .on_cleanup = my_cleanup,
};

Scene *my_scene_get(void) {
    return &my_scene;
}
```

Two things a new scene must do itself:

- **Push its controls.** Input is polled by the engine before every scene update (since S9), but a scene's actions only fire once it has pushed its contexts (`action_push_context`, usually in `on_init`, popped in `on_cleanup`; [INPUT.md](INPUT.md)). The Debug tab's D-Up/D-Down shortcuts work in every scene.
- **Drive the Start menu, if it wants one.** The game's menu is opened, updated and drawn through the engine's menu driver `src/ui/menu_driver.h` (four call sites and a scope list; elsewhere `menu_driver_is_open()`; [MENU_SYSTEM.md](MENU_SYSTEM.md), [EXTENDING.md](EXTENDING.md#add-a-scene)). The Showcase, the Legacy scene and the mesh viewer offer it; the benchmark scene keeps Start to abort a run.

A scene becomes active through `scene_manager_switch()`: `main.c` starts its home scene (`GAME_SCENE_HOME`: the shrine valley in a build with Tiny3D, the default, the Showcase in a `T3D=0` build) and switches to the others from the Debug tab's Scene item (Showcase / Benchmark / Viewer / Legacy / Valley). Every scene with the Start menu is left the same way, through Debug → Scene. The benchmark, which has no menu, reports that it is done (`benchmark_scene_finished()`), and `app_frame()` in `main.c` then fades back to the home scene and sets the Debug tab's Scene item with it. (Until Phase 3 S12c the viewer had no menu and reported Start the same way, `viewer_scene_finished()`.) The full recipe for adding and registering a scene is in [EXTENDING.md](EXTENDING.md).

## Scene Lifecycle

### Initialization

`scene_init()` is called when a scene becomes active:

```
scene_init(scene)
├── scene_reset_engine_state() — Engine-wide state back to the game's defaults, except
│                                what scene->inherit keeps (Wave 5, F23; below)
├── scene_objects_init()     — No objects; empty collision and physics worlds
├── mesh_placement_reset()   — Mesh geometry placement restarts at the colour window's start
├── instance_clear(), instance_matrix_clear() — The engine's instance tables empty (Wave 5 WC8)
├── lighting_init()          — Default lighting
├── camera_init(CAMERA_DEFAULT) — Default camera (Wave 5, F24)
├── texture_load_slot()      — For each declared texture (texture_paths / texture_slots)
├── scene->on_init()         — Scene-specific setup
├── mesh_placement_trim()    — The last geometry page gives back what it reserved past the scene's meshes
└── scene->loaded = true
```

Because the placement restarts at every init, the meshes `on_init` builds take the same D-cache colours after every boot and every reset ([MESH_SYSTEM.md](MESH_SYSTEM.md#geometry-placement-s91-d26), D26).

### What a scene starts from

Everything in the `Scene` is reset to a default before `on_init`: no objects, colliders or bodies, `lighting_init()`'s light, and the camera from `CAMERA_DEFAULT` (orbital, 300 units from the origin, 60° field of view). Until Wave 5 the camera was not reset, so a scene that set none drew from wherever the previous scene had left it (finding F24); every shipped scene calls `camera_init()` itself, so nothing they show changed.

Since Wave 5 (finding F23) the engine-wide state a scene can change outside its `Scene` is reset too, by `scene_reset_engine_state()`, the first thing `scene_init()` does. Before, every scene that changed the fog, the grade or the shading override had to save it in `on_init` and put it back in `on_cleanup`, or the next scene drew with it (the viewer and the Showcase each saved and restored four kinds of state, and the Legacy scene left its fog to the next scene). A scene now changes these freely and leaves them as they are.

**The defaults** are not a fixed list of values: they are the engine state as the run's **first** `scene_init()` finds it, that is, what `engine_init()` set up plus whatever the game set in `main()` before its first scene (action names for a game with one set of controls, a fog every level shares). The first call records them and changes nothing; every later `scene_init()`, a switch or a soft reset, applies them before `on_init`. `scene_capture_engine_defaults()` records the state as it is at that moment instead, for a game whose global setup changes after boot (an options file loaded later).

| State | Module | At each `scene_init()` | `Scene.inherit` bit that keeps it |
|---|---|---|---|
| Fog (`FogConfig`), the sky gradient (`SkyConfig`), the panorama's haze range | `atmosphere.c`, `sky_band.c` | the defaults (the engine's: fog off, sky off, haze 1400 to 350) | `SCENE_INHERIT_ATMOSPHERE` |
| The colour grade | `postfx_grade.c` | the default (off) | `SCENE_INHERIT_GRADE` (the colour only) |
| Who draws the grade (`grade_set_deferred()`) | `postfx_grade.c` | the default (`scene_draw()`), always: it describes the scene's own drawing code (a deferring scene calls `postfx_draw_grade()` itself), so a scene that inherits the grade's colour without such a call still shows it | — |
| The panorama image (`skybox_load()`) | `skybox.c` | unloaded by the scene manager right after the old scene's `on_cleanup` (`scene_release_engine_state()`), before the frame-queue release: on a switch to another scene the release's wait frees it, so the memory is back before the next `on_init`; on a soft reset or a switch of a scene to itself nothing waits, and it returns once the RDP is past the frames recorded before, a frame or two after the next `on_init` (as freed texture slots do, D43) | `SCENE_INHERIT_PANORAMA` |
| The shading override (`mesh_set_shading_override()`) | `mesh.c` | the default (`MESH_SHADING_MATERIAL`) | `SCENE_INHERIT_SHADING` |
| The game's action names (`action_set_names()`, the Input overlay page) | `action.c` | the defaults (the names registered before the first scene; the demo's `main()` registers the Legacy scene's) | `SCENE_INHERIT_ACTION_NAMES` |
| Rumble motors left running (`input_rumble()`) | `input.c` | stopped | `SCENE_INHERIT_RUMBLE` |
| The floor's two tile colours (`floor_set_colors()`, Wave 5 WC8) | `floor.c` | the defaults (`FLOOR_LIGHT_*` / `FLOOR_DARK_*`, greys, or what the game set before its first scene) | `SCENE_INHERIT_FLOOR` |
| The engine's instance tables (`render/instance.h`, Wave 5 WC8) | `instance.c` | empty, always (`scene_init()` clears them after the reset above; a table the scene before left is never drawn) | — |
| The material effects' clock (`material_fx_time_pause()`, `_set()`, Phase 3 S11b) | `material_fx.c` | 0 and running, always (`scene_init()` resets it after the tables): every scroll starts from its authored position, and a soft reset shows the same picture. `scene_update()` advances it by the frame's `dt` before `on_update` ([RENDERING.md](RENDERING.md#the-effects-clock)) | — |

What persists, and why:

| State | Why it is not reset | Who looks after it |
|---|---|---|
| Frame-rate cap, pacing (latency), controller read, VI filter, gamma, rumble master switch, volumes, the menu's style | the player's system options: they apply in every scene | the game's Start menu (`engine_options_apply()`, the demo's `game_menu_apply_system()`) |
| Music and sound effects | a game may keep its music through a switch, or cross-fade into the next scene's | the scene: stop them in `on_cleanup` (the Legacy scene does) |
| Texture slots loaded by hand | a game may keep textures for its whole run (HUD icons); the slots a scene declares are freed by `scene_cleanup()` | the scene that loaded them: `texture_free_slot()`, `mesh_textures_free()` |
| The particle system, the billboard quad, the cube, the shape library | resources a scene builds: `particle_init()` / `_cleanup()`, `billboard_init()` / `_cleanup()`, `cube_init()` / `_cleanup()`, `mesh_defs_init()` / `_cleanup()` | the scene, in pairs |
| Action context stacks and player ports | contexts are pushed and popped in pairs; ports are the players' setup | the scene (`action_push_context()` in `on_init`, `action_pop_context()` in `on_cleanup`) |
| The Start menu and its values, fonts loaded with `text_load_font()`, the sound bank | the game's, for its whole run | the game |
| The menu's scope and greyed-out options (`settings_set_scope()`, `settings_set_disabled()`) | the menu's state, not the engine's | the scene that drives the menu: `menu_driver_begin(scope)` in its `on_init` sets the scope and invalidates every option, `menu_driver_end()` in its `on_cleanup` clears the scope; disabled flags are set by the code that owns the option |
| Stick processing and repeat timing (`action_set_stick()`, `action_set_repeat()`) | the player's setup, like the ports | the game (an options screen) |
| A font's colour styles (`text_set_style()`) | registered per font; the code that prints with a style sets it before it draws (the text box at each layout) | that code |
| The audio poll point and mix mode (`snd_set_poll_point()`, `snd_set_mix_mode()`) | engine tuning, set once by a game; the benchmark changes them for a measurement and restores them | the game; the benchmark kind |
| The profiler, the stats counters, the overlay page | debug tools that measure across scenes (the Debug tab chooses the page) | the Debug tab |
| The measurement switches (`mesh_debug_set_*()`, `engine_set_frame_queue()`) | debug tools of the benchmark | the benchmark kind that sets them |

Animated point lights hold no engine-wide state: a scene's `LightAnim` records write `scene->lighting`, which `lighting_init()` resets, and the TMEM owner's record of what TMEM holds stays true across scenes (it is the hardware's state).

A scene that wants to continue from the one before sets the bits of what it keeps. Two sectors of one landscape, say, share the fog and sky the first applied:

```c
static Scene sector_b = {
    .name = "Sector B",
    .inherit = SCENE_INHERIT_ATMOSPHERE,    // the fog, sky and haze range sector A left
    .bg_color = {0x60, 0x70, 0x80, 0xFF},
    .on_init = sector_b_init,
    .on_cleanup = sector_b_cleanup,
};
```

**One rule for the panorama:** leave it loaded; the engine frees it after your `on_cleanup`, before the next scene loads, unless the next scene inherits it (`SCENE_INHERIT_PANORAMA`: the image stays loaded and drawn). A scene may still call `skybox_unload()` in its own cleanup (the Showcase does, so that its `SHOW_HEAP` row counts the image); the next scene cannot inherit it then. `SCENE_INHERIT_GRADE` keeps only the grade's colour: who draws it always goes back to `scene_draw()`, so a scene that defers the grade (draws it after its own particles, `grade_set_deferred(true)`) says so in its own `on_init`.

The parts the engine can read back are a `SceneEngineState` (`scene.h`); `scene_engine_state_capture()` and `scene_engine_state_apply(state, inherit)` are public, for a game that wants a snapshot of its own (a pause screen that changes the fog and puts it back). The reset is cold code run once per scene start: about 40 stores and seven calls, 0.6 KB of code; 44–66 µs in ares (mostly instruction-cache misses: the code runs once), inside the `init_us` of the `SCENE` row. A scene's init took the same time before and after it in ares (the Showcase 122–123 ms, the Legacy scene 38 ms). It is pure C (`src/scene/scene_reset.c`, host-tested in `tests/host/test_scene_reset.c`).

Soft resets take the same path. One frame is drawn between a reset (or a switch) and the scene's first update: it shows whatever `on_init` set up, so a scene that applies its state in `on_update` (from its options, say) shows the defaults for that frame. Apply it in `on_init` as well: the Legacy scene applies its option groups at the end of `demo_init()` (`apply_options_now()`) and leaves their change flags for the first update.

### Per-Frame Update

`scene_update()` runs every frame for the active scene:

```
scene_update(scene, dt)
├── Per-object on_update()   — Active objects with a callback
├── scene->on_update()       — Scene-level logic (input, game state)
├── physics_world_update()   — Fixed steps, only when the scene has bodies
├── scene_sync_bodies()      — Objects move to their bodies
├── camera_update()          — Rebuilds matrices only when dirty (or in follow mode)
├── scene_sync_colliders()   — Colliders move to their objects
└── collision_test_all()     — Collision detection; colliders and pairs go to the stats
```

Physics and the body sync are timed in the `physics` profiler slot, the camera, collider sync and collision work in `scene_sys`. Physics runs after `on_update`, so game code sees the bodies as the previous frame left them: an impulse applied in `on_update` takes effect in the same frame's steps, and code that reacts to physics (the demo's bounce sound) reads the bodies in `on_update`, one frame after the step that moved them.

### Per-Frame Draw

`scene_draw()` runs after the update, while the engine records the frame into its frame queue (see [Game Loop Integration](#game-loop-integration)):

```
scene_draw(scene)
├── View copies              — scene->camera and scene->lighting copied to the
│                              pinned view (scene_view_camera/light)
├── Background               — sky_draw() when the sky covers the screen,
│                              otherwise rdpq_clear(bg_color)
├── engine_clear_z(ZBUF_MAX)   — Clear Z-buffer
├── scene->on_draw()         — Scene-level rendering (floor, shadows, instance tables, 3D)
├── The objects              — Visible objects with a mesh or an on_draw ("objects"
│                              profiler slot): the engine draws each mesh (or calls the
│                              callback), the opaque ones in their order, then the
│                              translucent ones back to front (How objects are drawn, below)
├── postfx_scene_grade()     — The colour grade over the 3D picture, unless the scene
│                              draws it itself after its own 3D post-draw work
│                              (grade_set_deferred; SKY.md)
└── scene->on_post_draw()    — After all 3D: particles, HUD, dialog box, menu
```

The sky replaces the colour clear rather than drawing over it, so scenes never call `sky_draw()` themselves. Since Phase 3 S9 it also draws the horizon panorama when one is loaded ([SKY.md](SKY.md)). `scene_manager_draw()` draws the transition fade on top.

**Draw with the view copies.** `scene_draw()` copies the scene's camera and lighting once per frame to a pinned D-cache colour, and object `on_draw` callbacks receive the copies as `cam` and `light`. In `on_draw` and `on_post_draw`, pass the renderers `scene_view_camera()` and `scene_view_light()` rather than `&scene->camera` / `&scene->lighting`. The renderers read them per vertex, per object and per face group, and inside the `Scene` struct their colours move whenever the struct or the static data before it changes size: S7 grew `SceneObject` by 16 bytes, which moved them onto the render stack's cache lines and cost every mesh step 6–9 % (D35). Changes made to `scene->camera` during a draw reach the renderers the next frame; update code keeps using `scene->camera` as before.

### Cleanup

`scene_cleanup()` is called when switching away from a scene:

```
scene_cleanup(scene)
├── scene->on_cleanup()      — Free scene-specific resources
├── texture_free_slot()      — For each declared texture (its sprite goes back to the heap once the RDP is past it)
├── object_count = 0
└── scene->loaded = false
```

After `scene_cleanup()` the scene manager unloads the panorama the scene leaves, unless the next scene inherits it (`scene_release_engine_state()`, [What a scene starts from](#what-a-scene-starts-from)). When it then switches to a different scene, it also calls `engine_frame_queue_release()`: the engine's frame queues keep the size of the largest frame they recorded, so a heavy scene's command memory is given back ([ENGINE.md](ENGINE.md), frame queue). A soft reset keeps them.

**Frames in flight (D43, Phase 3 S12c).** When the update runs, one or two frames the scene recorded are usually still queued for the RDP, and they read textures and surfaces from RDRAM. So the memory the RDP reads is never freed at once: texture slots and `UiLayer` surfaces (and anything a scene frees with `engine_call_after_rdp()`) go back to the heap once the RDP is past every frame recorded before the free. On a switch to another scene the queue release above waits for the RDP and runs those frees before the next scene's `scene_init()`, so its loads reuse the memory; a soft reset and a switch of a scene to itself (the benchmark between kinds) do not wait, and the frees follow within a frame or two (the heap holds the old and the new textures for that moment). Neither path adds a wait to what it did before. Debug builds print one `SCENE` row per switch and reset ([DEBUGGING.md](DEBUGGING.md)): the time in the old scene's cleanup, the queue release and the new scene's init, and the texture-free counts (`tex_early` must be 0).

### Soft Reset

Setting `scene->reset_requested = true` makes the next `scene_manager_update()` run `scene_cleanup()` and `scene_init()` on the current scene and skip that frame's update. Settings → Reset Scene (in the scenes whose scope offers it: the Showcase, the Legacy scene, the mesh viewer) and the Debug tab's Reset Soak use it. Level restarts or a death screen can use the same mechanism.

A scene that frees everything it allocates keeps the heap flat across resets; Reset Soak measures exactly that ([DEBUGGING.md](DEBUGGING.md)).

## Scene Objects

Objects within a scene have transform, state flags, an optional collider and physics body, and optional callbacks:

```c
typedef struct SceneObject {
    vec3_t position;
    vec3_t rotation;         // Euler angles (radians)
    vec3_t scale;

    bool active;             // Participates in update
    bool visible;            // Participates in draw
    uint16_t flags;          // SCENE_OBJ_* bits

    int collider_handle;     // in the scene's CollisionWorld (-1 = none)
    int body_handle;         // in the scene's PhysicsWorld (-1 = none)
    vec3_t collider_offset;  // collider centre - position, set on attach

    void *data;              // Type-specific data pointer
    void (*on_update)(struct SceneObject *obj, float dt);
    void (*on_draw)(struct SceneObject *obj, const Camera *cam,
                    const LightConfig *light);   // NULL: the engine draws `mesh`

    const Mesh *mesh;        // what the engine draws (no on_draw) and casts a shadow from; orders the
                             //   object (S8); a model object's shadow proxy, never drawn (T5b)
    float sort_offset;       // added to its sort key in the translucent pass (world units)
} SceneObject;               // 80 bytes on the N64 (static assert: the pinned loops index the array)
```

### How objects are drawn

An object with a `mesh` and no `on_draw` is drawn by the engine (Wave 5 WC8): after the scene's `on_draw`, `scene_draw()` builds the model matrix from the object's scale, rotation (Euler angles, applied Y·X·Z) and position (`mat4_from_srt()`, which makes no `sinf`/`cosf` calls for an axis at 0) and calls `mesh_draw()` with the frame's camera and lighting. The loop that does it, `scene_draw_objects()`, is pinned beside the mesh code in the instruction cache, so each object costs the same in every build and the game writes no pinned code ([RENDERING.md](RENDERING.md#drawing-many-objects); for more objects than a scene holds, the engine's instance tables). Before WC8 every scene drew its objects through an `on_draw` callback of its own, which the Legacy scene had to pin and every other scene left wherever the linker put it.

`on_draw` is the exception, for an object that needs more than its mesh: the Legacy scene's selected object (its mesh with a brighter copy of the lighting; the scene sets the callback on the selected object only), a billboard (`billboard_draw`, [BILLBOARDS.md](BILLBOARDS.md)). The engine calls it instead of drawing the mesh, with the frame's camera and lighting. A callback runs between two `mesh_draw()` calls for every object that has it: a few objects cost nothing to speak of, but a callback set on dozens of objects lands wherever the linker puts it and can evict the mesh code twice per object (D35). Such a callback either keeps to a few objects, or is pinned as the Legacy scene's was until WC8 (`ENGINE_HOT` and a root in the game's `hot_game.py`; [EXTENDING.md](EXTENDING.md#add-per-triangle-render-code)). **Its stack frame is not in the layout model:** the data check (`tools/hot_data.py`) models the mesh phase's stack from the engine's loop down, and a callback's frame lies between `scene_draw_objects()` and `mesh_draw()`, so it pushes every frame below it deeper than the model knows. Keep it small (the Legacy scene's `selected_draw()` is 344 bytes, most of it its copy of the lighting; `billboard_draw()` 144), or list the path in your `hot_game.py`, `"mesh": [["scene_draw_objects", "my_callback"]]`, so the check models it.

**Shadows.** `scene_draw_shadows(scene)`, called from the scene's `on_draw` after the floor and before the objects, draws nothing when the frame's lighting has `shadow.mode` `SHADOW_OFF`, else the shadow of every visible object with `SCENE_OBJ_CASTS_SHADOW` and a mesh, in array order: projected (the mesh's silhouette along the sun's direction, with the object's matrix) or a blob, sized by the mesh's bounding radius times the wider of `scale.x` and `scale.z` (the footprint: a tall pillar's blob is as wide as the pillar). Objects added at run time take part as soon as they carry the flag (the demo's ball, D20). The pass is pinned beside the shadow code and profiled as "shadows". `scene_shadow_casters(scene, cam, light)` is the loop alone, to draw the scene's casters and an instance table's (`instance_shadow_casters()`) between one `shadow_begin()` and `shadow_end()`.

**An object with an `on_draw` and a `mesh` (a model object's shadow proxy, Phase 4 T5b).** With `on_draw` set, the engine never draws `mesh`: it calls the callback. The mesh still counts where only the mesh is read: the shadow pass casts it, and the draw order reads it. A Tiny3D model object (`MODEL_OBJECT(&model)`, [MODELS.md](MODELS.md#10-scene-objects)) uses this: its `mesh` is its **shadow proxy**, a low-polygon runtime mesh of the model's shape (or `model_shadow_box()`), never drawn, which `scene_draw_shadows()` casts when the object carries `SCENE_OBJ_CASTS_SHADOW` ([MODELS.md](MODELS.md#15-shadows-of-models)). Two consequences: a proxy whose material is translucent makes `scene_object_translucent()` true and moves the object into the translucent order (back to front, after every opaque object), so give proxies opaque materials; and an `on_draw` of the game's own that draws `obj->mesh` (a selection highlight that redraws the selected object's mesh) would draw the proxy, not the model, so such a callback checks for a model object (`obj->on_draw == model_object_draw`) first. On ground other than the floor, `shadow_ground_draw_scene(scene, &cfg)` takes the place of `scene_draw_shadows()` ([LIGHTING.md](LIGHTING.md#shadows-on-other-ground)); an object whose mesh is empty (a proxy that did not load: bound 0) casts nothing there, while the pinned pass gives it a blob of the full `ShadowConfig.blob_radius` in `SHADOW_BLOB`.


```c
static void my_draw(Scene *scene) {
    floor_draw(scene_view_camera(), scene_view_light());
    scene_draw_shadows(scene);          // the objects draw after on_draw
}
```

**Cost.** Per object, a `mat4_from_srt()` (plus a `sinf`/`cosf` pair per rotated axis) and the object's own lines of the `Scene` struct, wherever the game put it; per shadow the same matrix and the shadow call. The Legacy scene's objects took the engine's path in WC8 with nothing slower (its old callback also built the matrix, and read three globals and a pointer more).

### Defaults: start from `SCENE_OBJECT()`

A zero-initialised `SceneObject` is invisible, inactive and at scale 0: it is added without complaint and never drawn or updated (finding F21). Start every object from the defaults in `scene.h` instead: visible, active, scale (1, 1, 1), at the origin, no collider or body, no callbacks, no flags.

| Form | Use |
|---|---|
| `SCENE_OBJECT_DEFAULT` | the defaults as a value: `SceneObject o = SCENE_OBJECT_DEFAULT;` then set fields |
| `SCENE_OBJECT(.position = p, .mesh = m, ...)` | the defaults with the fields you name; a later field wins, so `.scale = {2, 2, 2}` replaces the default scale and `.scale.y = 4` only its y |
| `{ SCENE_OBJECT_DEFAULT_FIELDS, .position = p }` | the same as a plain braced initialiser, for a static table of objects |

```c
// Before (Wave 4): every field the scene forgets is 0, scale and visibility included,
// and the scene drew the object through a callback of its own
SceneObject crate = {.position = p, .scale = {1, 1, 1}, .active = true, .visible = true,
                     .on_draw = crate_draw, .mesh = &crate_mesh};
scene_add_object(scene, &crate);

// After (Wave 5): the engine draws the mesh
scene_add_object(scene, &SCENE_OBJECT(.position = p, .mesh = &crate_mesh));
```

Both forms are compound literals: `scene_add_object()` copies the object, so a temporary is fine.

### Object Management

```c
// Add an object (copied into the scene; returns index or -1 if full: debug
// builds log "scene_add_object: scene '<name>' is full (SCENE_MAX_OBJECTS = 32)"
// the first time). The copy starts without a collider or body, whatever the
// handles held.
int idx = scene_add_object(scene, &obj);

// Access by index (NULL if out of range)
SceneObject *obj = scene_get_object(scene, idx);

// Next / previous object whose flags include all of SCENE_OBJ_SELECTABLE,
// wrapping; from = -1 starts at the first (or last); -1 if none matches
int next = scene_find_object(scene, current, +1, SCENE_OBJ_SELECTABLE);

// Remove: removes the object's collider and body, shifts later objects down
scene_remove_object(scene, idx);
```

Object management, attachments, the per-frame sync, the draw order and the shadow casters live in `src/scene/scene_objects.c`, whose only drawing calls are the shadow calls; `tests/host/test_scene.c` covers it on the host (with stand-ins for those calls).

### Colliders and Physics Bodies

An object can own one collider and one physics body. Create them in the scene's worlds, then attach them:

```c
int idx = scene_add_object(scene, &obj);
scene_object_set_collider(scene, idx, collision_add_sphere(&scene->collision,
    obj.position, 20.0f, COLLISION_LAYER_DEFAULT, COLLISION_LAYER_DEFAULT, NULL));
scene_object_set_body(scene, idx, physics_body_add(&scene->physics, &PHYSICS_DEF_BALL, obj.position));
```

- **The object follows its body.** After the physics step, `scene_sync_bodies()` copies each body's position to its object ([PHYSICS.md](PHYSICS.md)). To move a body by hand, set `body->kinematic` and write its position: the simulation leaves it alone and the object still follows it. The demo holds the ball this way while it is being moved.
- **The collider follows its object.** `scene_sync_colliders()` puts the collider's centre at `position + collider_offset`, the offset measured when it was attached. A box keeps its size and is only rewritten when the object moved. Rotation and scale are not applied: resize a collider yourself with `collision_update_*()`.
- **Ownership.** Removing the object removes both. Attaching another collider or body removes the previous one; attaching -1 removes it. A collider or body belongs to one object at most: attach each only once. Colliders that belong to no object (the demo's ground) stay where they were added.
- **Handles start empty.** `scene_add_object()` sets both handles to -1: a zero-initialised object would otherwise own collider 0 and body 0 and remove them when it goes.
- **Layers.** A body raycasts the layers in its `collision_layer_mask` (`COLLISION_LAYER_ENV` by default) to find the ground. Put an object's own collider on another layer, or the body's ray hits its own collider: the demo's ball has a sphere on `COLLISION_LAYER_DEFAULT` only.

### Object Flags

`flags` says which passes and queries include the object. The engine defines:

| Flag | Meaning |
|------|---------|
| `SCENE_OBJ_CASTS_SHADOW` | drawn by the shadow pass (`scene_draw_shadows()`, or `shadow_ground_draw_scene()` on other ground), with its mesh (a model object's: its shadow proxy) |
| `SCENE_OBJ_SELECTABLE` | can be picked (the demo's object mode) |
| `SCENE_OBJ_TRANSLUCENT` | drawn in the translucent pass (Phase 3 S8): for an object that blends without a translucent `mesh` (one with a translucent `mesh` is there anyway) |
| `SCENE_OBJ_FLAG_USER` and up | free for game-specific use |

The scene calls the shadow pass in `on_draw` (`scene_draw_shadows()`, [above](#how-objects-are-drawn)), and the demo cycles a selection with `scene_find_object()`. Objects added at run time take part as soon as they carry the flag: before S7 the demo drew shadows and cycled selection over the first N objects, so its physics ball, added later, had neither (D20).

### Draw order (Phase 3 S8)

Translucent meshes blend with what is already drawn and write no depth, so they must come after every opaque object and from the farthest to the nearest ([RENDERING.md](RENDERING.md#transparency-phase-3-s8)). The scene does this by itself: give an object its mesh, and nothing else.

```c
scene_add_object(scene, &SCENE_OBJECT(
    .scale = {50, 50, 50},
    .mesh = &glass));           // translucent: drawn after the opaque objects, back to front
```

- **Every frame,** right before the objects are drawn, `scene_draw()` builds the draw list with `scene_order_objects(scene, cam, list)` (`scene_objects.c`, pure, host-tested in `tests/host/test_scene.c`): the visible objects with a mesh or an `on_draw` (`active` is about updates and does not matter here), the opaque ones in their array order, then those for which `scene_object_translucent()` holds (`flags & SCENE_OBJ_TRANSLUCENT`, or `mesh_is_translucent(obj->mesh)`) from the farthest to the nearest. The pinned loop (`scene_draw_objects()`) walks that list. A scene without translucent objects draws in the same order as before S8.
- **The sort key** is the view depth of `position` (its distance in front of the frame's camera, along the view direction) plus `sort_offset`. Put a mesh's origin at its centre; use `sort_offset` to keep one object in front of another that it overlaps in depth (positive: drawn earlier, as if farther).
- **The sort** is the insertion sort of `render/draw_order.h`, started from last frame's order of the translucent objects: one comparison per object while the camera moves smoothly. Equal keys keep their order. Entries of last frame's list that are no longer translucent, visible or in range are dropped (an object removed between frames shifts the indices: the list is rebuilt right), new ones are appended in array order before the sort. `scene_order_ticks()` returns the last frame's ordering time (Bench = Alpha's Scene.objects step reports it).
- **The list** (`SceneDrawList`, `scene_draw_list` in `scene.c`: 34 bytes of static data, the pinned loop reads one byte per object) is rebuilt each frame from the objects as they are then; visibility changed during `on_draw` callbacks takes effect the next frame. Its indices are bytes, so `SCENE_MAX_OBJECTS` can grow up to 255 (static assert in `scene.h`).
- **Removing an object from an `on_draw` callback is unsupported:** the list holds indices, and a removal shifts the objects under it. `Scene.drawing_objects` is set while the callbacks run, and `scene_remove_object()` asserts on it in debug builds; remove objects in an update. Adding one from a callback is harmless (it is drawn from the next frame).
- **Debug builds** log, once each, an opaque mesh drawn between two translucent ones within a frame (`mesh_draw: ...`): what an object that blends without `mesh` or the flag produces when a translucent object follows it. While the scene's own list draws, the check's back-to-front comparison is off (`mesh_debug_set_ordered()`): it compares model translations and cannot see `sort_offset`.
- Scenes that draw from a table instead of `Scene.objects` (the engine's instance tables, or one of their own) order it once per frame at the top of their `on_draw` (`instance_order_back_to_front()`, `draw_order_table()`); a table's translucent entries then draw before the scene's opaque objects ([RENDERING.md](RENDERING.md#the-draw-order) has the rule and the ways out).

## Scene Manager

The scene manager controls which scene is active and handles transitions.

### Setup

```c
SceneManager scene_mgr;
scene_manager_init(&scene_mgr);
scene_manager_switch(&scene_mgr, demo_scene_get(), TRANSITION_CUT, 0);
```

### Game Loop Integration

`engine_run()` (`src/engine/engine.c`) runs a variable-timestep loop: `dt` is the display's time between presented frames (`display_get_delta_time()`), capped at 0.1 s. The game hands it the scene manager in an `EngineApp` (`main.c`). Simplified (the full sequence is in [ENGINE.md](ENGINE.md), "The frame"):

```c
while (1) {
    float dt = display_get_delta_time();       // capped at ENGINE_MAX_DT (0.1 s)
    surface_t *fb = display_get();             // a free framebuffer (triple buffering)
    audio_poll(SND_POLL_AFTER_DISPLAY, dt);    // queue the audio mix (poll point: AUDIO.md)
    input_poll(...);                           // this vblank's controller read (INPUT.md)
    scene_manager_update(app->scenes, dt);     // on_update, physics, camera, colliders
    app->on_frame(dt);                         // the game's logic outside scenes (scene switches)

    rdpq_attach(fb, zbuf);                     // zbuf = engine_zbuf()
    frame_record_begin();                      // the frame's drawing is recorded into a queue
    scene_manager_draw(app->scenes);           // scene_draw(), then the transition fade
    frame_record_end();                        // and run on the RSP once it is complete
    rdpq_detach_show();
}
```

Everything a scene draws (`on_draw`, the objects' `on_draw`, `on_post_draw`) is recorded into the engine's frame queue and runs on the RSP only when the frame is complete. Drawing code therefore must not call `rspq_wait()` or libdragon's deferred calls (they assert inside a queue); free a surface the RDP may still use with `engine_call_after_rdp()`, and keep waits in the update ([ENGINE.md](ENGINE.md), "Frame queue").

### Switching Scenes

```c
// Instant switch
scene_manager_switch(&mgr, next_scene, TRANSITION_CUT, 0);

// Fade to black (speed = progress per second, e.g., 2.0 = 0.5s fade)
scene_manager_switch(&mgr, next_scene, TRANSITION_FADE_BLACK, 2.0f);

// Fade to white
scene_manager_switch(&mgr, next_scene, TRANSITION_FADE_WHITE, 1.5f);
```

## Transitions

### Transition Types

| Type | Effect |
|------|--------|
| `TRANSITION_CUT` | Instant switch (cleanup old, init new) |
| `TRANSITION_FADE_BLACK` | Fade out to black, switch, fade in |
| `TRANSITION_FADE_WHITE` | Fade out to white, switch, fade in |

### Fade Transition Phases

```
Phase 0: Fade Out
├── Current scene still updates
├── Alpha overlay: 0 → 255
└── When progress >= 1.0: cleanup current, init next

Phase 2: Fade In
├── New scene updates
├── Alpha overlay: 255 → 0
└── When progress >= 1.0: transition complete
```

The fade overlay is one full-screen blended rectangle in 1-cycle mode (`postfx_draw_fade()`, the pass the colour grade uses: [SKY.md](SKY.md)); until Phase 3 S9 it was two triangles. Fill mode cannot blend, so it is not used here.

### Querying Transition State

```c
if (scene_manager_is_transitioning(&mgr)) {
    // Transition in progress — avoid triggering another
}

Scene *current = scene_manager_current(&mgr);
```

## Per-Scene Textures

Scenes declare the textures they need; `scene_init()` loads them before `on_init` and `scene_cleanup()` frees them after `on_cleanup`:

```c
static Scene my_scene = {
    .texture_paths = {"rom:/wall.sprite", "rom:/floor.sprite"},
    .texture_slots = {8, 9},
    .texture_count = 2,
    // ...
};
```

Texture slots are global ([TEXTURES.md](TEXTURES.md#texture-slots)); which slot holds what is the game's plan (the demo's: 0–5 the cube faces, 6–7 the billboards, 8–15 runtime meshes' textures, `src/scenes/game_textures.h`). A texture loaded by hand in `on_init` with `texture_load_slot()` or `texture_load()` (the lowest free slot of a range) is **not** freed automatically; free it in `on_cleanup` with `texture_free_slot()` (or `texture_cleanup()`), otherwise every Reset Scene leaks it. The textures a runtime mesh names come through the engine's resolver, which records what it loaded: free them with `mesh_textures_free()` ([MESH_SYSTEM.md](MESH_SYSTEM.md#the-textures-of-a-runtime-mesh)).

## World Coordinates

Each scene has a `world_offset` field for shared-coordinate systems:

```c
// Independent scene (menu, battle screen)
.world_offset = {0, 0, 0},

// Part of a larger world (overworld sector)
.world_offset = {1000, 0, 2000},
```

This supports both independent scenes (each with their own origin) and scenes that share a global coordinate space (e.g., overworld sectors connected by doors or level transitions). No engine code reads `world_offset` yet.

## Camera Modes

Each scene owns a `Camera` with three available modes ([CAMERA.md](CAMERA.md)). The controls below are the Legacy scene's:

| Mode | Description | Demo controls |
|------|-------------|----------|
| `CAMERA_MODE_ORBITAL` | Orbit around a target point | Stick: orbit, C-up/down: zoom |
| `CAMERA_MODE_FIXED` | Fixed position + look-at | Stick: translate XZ, C: move Y |
| `CAMERA_MODE_FOLLOW` | Follow a target with offset | Stick: adjust offset, C: offset Y |

Camera mode can be set in `on_init` or changed dynamically:

```c
// Set to orbital (default)
camera_set_mode(&scene->camera, CAMERA_MODE_ORBITAL);

// Set to fixed position
camera_set_fixed(&scene->camera,
    (vec3_t){250, 200, 250},   // position
    (vec3_t){0, 0, 0});        // look-at

// Set to follow an object
camera_set_follow_target(&scene->camera, &object_position,
    (vec3_t){0, 200, -350});   // offset from target

// Keep the orbit above the floor and within 200..1200 units (this camera only)
camera_set_orbit_limits(&scene->camera, 0.06f, 1.25f, 200.0f, 1200.0f);
```

### Camera Collision

Camera collision prevents the camera from clipping through geometry:

```c
camera_set_collision(&scene->camera, &scene->collision,
                     COLLISION_LAYER_ENV);
```

A ray from the look-at point toward the camera snaps the camera in front of the first hit, a small sphere is pushed out of sphere colliders, and the camera is clamped above `min_y`. Use `COLLISION_LAYER_ENV` to only raycast against environment geometry. See [CAMERA.md](CAMERA.md) for details.

## Limits

| Limit | Value | When it is reached |
|-------|-------|---|
| Max objects per scene | 32 (`SCENE_MAX_OBJECTS`; at most 255: the draw list indexes objects in bytes) | `scene_add_object()` returns -1 |
| Instance table entries | 64 position entries (`INSTANCE_MAX`; a shadow pass reads the first 48 at fixed colours, `INSTANCE_SHADOW_HOT`) or 22 matrix entries (`INSTANCE_MATRIX_MAX`), one layout per scene ([RENDERING.md](RENDERING.md#drawing-many-objects)) | `instance_add()` / `instance_matrix_add()` return -1 |
| Max declared textures per scene | 16 (`SCENE_MAX_TEXTURES`) | the `Scene` initialiser does not compile |
| Max colliders per scene | 64 (`COLLISION_MAX_COLLIDERS`) | `collision_add_*()` returns -1 ([COLLISION.md](COLLISION.md#limits)) |
| Max physics bodies per scene | 32 (`PHYSICS_MAX_BODIES`) | `physics_body_add()` returns -1 ([PHYSICS.md](PHYSICS.md#limits)) |
| Max collision results | 32 (`COLLISION_MAX_RESULTS`) | `collision_test_all()` stops; later pairs are not reported that frame |
| Point lights drawn | 4 (`MAX_POINT_LIGHTS`) | a larger `point_light_count` is drawn as 4 ([LIGHTING.md](LIGHTING.md#fields-and-defaults)) |

**Limits speak (Wave 5, F22).** Each limit above that a running game can reach returns its failure code as before, and debug builds print one line the first time, naming the limit's define and its value, for example `scene_add_object: scene 'Arena' is full (SCENE_MAX_OBJECTS = 32): not added, -1 (logged once)`. Running out of objects, colliders or bodies is a state a game may reach on purpose (spawning until full), so nothing asserts; check the -1. The rule across the engine: a log where the caller gets a failure it can handle, a debug assert only where the call cannot fail cleanly and the result would come out wrong (a mesh built past its group limit, [MESH_SYSTEM.md](MESH_SYSTEM.md); an emitter definition on the stack, [PARTICLES.md](PARTICLES.md)). The logs say "logged once": each limit is reported once per boot, whichever scene hits it.

## Memory

Shared resources (framebuffers, Z-buffer, fonts, audio) persist across scene transitions; everything a scene loads should be freed by its cleanup. Measured numbers (heap in use after the demo loads, framebuffer and Z-buffer sizes, stack peak) are in [BENCHMARKS.md](BENCHMARKS.md), and the Memory overlay page shows them live, including the heap delta since boot ([PROFILING.md](PROFILING.md)). Design for 4 MB of RDRAM even though the Analogue 3D reports 8 MB.

## Legacy Scene (the original demo)

The Legacy scene (`src/scenes/demo_scene.c`; its code keeps the `demo_` names) was the engine's only game scene until the Showcase ([SHOWCASE.md](SHOWCASE.md)) became the one the game boots into (2026-12-03). It is entered with Debug → Scene = Legacy and exercises most of the engine:

- Six mesh objects: textured rotating cube, two pillars, platform, rotating pyramid and a static sphere (the curved-surface test object), plus three billboards (a marker and two trees)
- B spawns (then re-launches) a physics ball, a scene object with a body and a sphere collider that casts a shadow and can be selected, and fires particle bursts on the pillar tops; torch flames burn while point lights are on
- Object selection (Z, D-Left/Right) and move/rotate/scale (A cycles the mode, stick and C-buttons manipulate). Colliders move with their objects: the platform's collider is its box, so the ball lands on the platform wherever it is moved. A ball being transformed is held in place (kinematic) and drops when the mode ends
- The Start menu with every option in effect (the scene's scope is all of them): background, lighting, shadows, point lights, atmosphere presets, camera mode and collision, frame rate, sound, control remapping, Reset Scene, and the Debug tab, whose Dialog item only this scene enables
- Its options (the demo's table, `src/scenes/game_settings.c`) are applied when they change, and all of them after every (re)init, so the scene always matches the menu (D27)
- HUD: title, object counts, triangles/uploads/collisions/raycast distance, FPS and CPU time, camera mode and position

The benchmark scene (`src/scenes/benchmark_scene.c`) is a second, menu-less scene; see [BENCHMARKS.md](BENCHMARKS.md).

## Mesh Viewer

The mesh viewer (`src/scenes/viewer_scene.c`, Phase 3 S4) is a developer's tool: Start > Debug > Scene = Viewer enters it, and since Phase 3 S12c it offers the Start menu like the Showcase (the system options, Debug Text, Reset Scene, and the Debug tab: RDP Check, Reset Soak, Overlay) and is left through Debug > Scene. It shows one mesh at a time, the built-in shapes first and then every `.mesh` file in `rom:/meshes/`, on the floor grid with a projected shadow and an orbital camera, with the mesh's counts, load time, heap, geometry block colours and draw time in a HUD. It pushes its own action context (the demo's names come back on the Input overlay page when it is left) and loads and frees one mesh and its sprites at a time, so a soft reset or a switch away and back leaks nothing. Controls, HUD figures and limits: [VIEWER.md](VIEWER.md).

## Source Files

| File | Purpose |
|------|---------|
| [src/scene/scene.h](../src/scene/scene.h) | Scene, SceneObject, SceneManager types |
| [src/scene/scene.c](../src/scene/scene.c) | Scene lifecycle, background, the engine's object loop (`scene_draw_objects()`, pinned) and shadow pass (`scene_draw_shadows()`), manager, transitions, soft reset |
| [src/scene/scene_objects.c](../src/scene/scene_objects.c) | Objects, their colliders and bodies, flags, the per-frame sync, the draw order, the shadow casters (`scene_shadow_casters()`, pinned; host-tested) |
| [src/scene/scene_reset.c](../src/scene/scene_reset.c) | The engine state every scene starts from: the defaults, `Scene.inherit` ([What a scene starts from](#what-a-scene-starts-from); host-tested) |
| [src/scenes/demo_scene.c](../src/scenes/demo_scene.c) | The Legacy scene (the original demo) |
| [src/scenes/benchmark_scene.c](../src/scenes/benchmark_scene.c) | Benchmark scene |
| [src/scenes/viewer_scene.c](../src/scenes/viewer_scene.c) | Mesh viewer scene; also the `rom:/meshes/` scan and the measured load Bench = Assets shares ([VIEWER.md](VIEWER.md)) |
| [src/scenes/asset_view.c](../src/scenes/asset_view.c) | The viewer's pure logic: sorted file list, fit to the floor, geometry block colours, counts (host-tested) |
| [src/main.c](../src/main.c) | Creates the scene manager and the Start menu, switches scenes; `engine_run()` ([src/engine/engine.c](../src/engine/engine.c)) runs the frame loop |

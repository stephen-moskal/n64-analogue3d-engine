# Lighting, Shadows, the Floor and Atmosphere

How a scene is lit and what surrounds it: the sun, the ambient light and up to four point lights (`lighting.h`), light baked into scenery in Blender and light probes for what moves through it (`tools/blender_bake_light.py`, `light_probe.h`), shadows on the ground (`shadow.h`), the engine's floor grid (`floor.h`), fog and the sky gradient (`atmosphere.h`), and the full-screen colour grade and scene fade (`postfx.h`, `postfx_grade.h`). This page is the reference for those headers: what each part is for, every public type and function, the order a scene's draw must call them in, a minimal scene that uses them, their limits and what they cost on the Analogue 3D.

Related pages, not repeated here:

- [SKY.md](SKY.md): the sky panorama over the gradient, the colour grade's presets and why the grade costs what it does.
- [LIGHT_ANIM.md](LIGHT_ANIM.md): point lights that flicker, pulse, orbit or follow a path.
- [RENDERING.md](RENDERING.md#smooth-shading-gouraud): smooth (Gouraud) shading inside `mesh_draw()`; [RENDERING.md](RENDERING.md#triangle-formats) for the triangle formats fog and shading select.
- [PARTICLES.md](PARTICLES.md): particles, which take the fog but not the lights.
- [SCENE_SYSTEM.md](SCENE_SYSTEM.md#per-frame-draw): the scene draw the calls below sit in.

## Files

| File | Contents |
|---|---|
| `src/render/lighting.h`, `lighting.c` | `LightConfig` (sun, ambient, specular, point lights, shadow settings), `PointLight`, `ShadowConfig`; `lighting_init()`, `lighting_calculate()` (the flat path); the per-vertex lighting of smooth materials (`LightVertex`, `lighting_vertex_setup()`, `lighting_vertex()`, `lighting_spec_squarings()`). Host-tested: `tests/host/test_lighting.c` |
| `src/render/light_probe.h`, `light_probe.c` | light probes (Phase 4 L1): `LightProbeSet`, `LightProbeSample`; `light_probe_load()`, `light_probe_sample()`, `light_probe_smooth()`, `light_probe_mix()`, `light_probe_to_light()` and the rest ([below](#light-probes)). Pure; host-tested: `tests/host/test_light_probe.c` |
| `src/model/model_light.h`, `model_light.c` | `model_light_set()`, `model_light_reset()`: a Tiny3D object lit by a probe's sample (builds with Tiny3D on; `model.h` includes it) |
| `src/debug/light_probe_view.h`, `light_probe_view.c` | `light_probe_view_draw()`: the probes on screen, for tuning |
| `tools/blender_bake_light.py`, `tools/probe_build.py` | the bake in Blender (vertex colours and probes); the probe set's build (JSON → `rom:/probes/<name>.lpb`) |
| `src/render/shadow.h`, `shadow.c` | `ShadowCaster`; `shadow_begin()`, `shadow_draw_blob()`, `shadow_draw_projected()`, `shadow_end()` |
| `src/render/shadow_ground.h`, `shadow_ground.c`, `shadow_ground_calc.h` | shadows on ground other than the floor plane (Phase 4 T5b, [below](#shadows-on-other-ground)): `ShadowGround`, `ShadowGroundConfig`; `shadow_draw_blob_ground()`, `shadow_draw_projected_at()`, `shadow_draw_grounded()`, `shadow_ground_world()`, `shadow_ground_casters()`, `shadow_ground_draw_scene()`; blended shadows (Phase 4 SH1, [below](#blended-shadows)): `ShadowBlend`, `shadow_pass_blend()`, `shadow_pass_soft()`, `shadow_pass_hard()`, `shadow_draw_blob_soft()`, `shadow_ground_casters_blend()`, implemented in `shadow_ground_blend.c` (a file of its own, so that a game that never blends links none of it; `shadow_ground_int.h` is what the files share). The arithmetic (`shadow_ground_calc.h`) is pure; host-tested: `tests/host/test_shadow_ground.c` |
| `src/render/shadow_ground_clip.c`, `shadow_clip_calc.h` | long shadows beside the camera (Phase 4 SH2, [below](#long-shadows-beside-the-camera)): `shadow_draw_projected_auto()`, `shadow_draw_projected_at_auto()`, `shadow_draw_projected_at_clip()`, `shadow_draw_grounded_clip()`, `shadow_ground_casters_clip()`, `shadow_ground_draw_scene_clip()`, `shadow_clip_stats()`. The clipper (`shadow_clip_calc.h`) is pure; host-tested: `tests/host/test_shadow_clip.c` |
| `src/render/shadow_ground_fade.c` | blended shadows faded in by distance (Phase 4 SH2, [below](#fade-by-distance)): `shadow_pass_fade()`, `shadow_ground_casters_fade()` (what `SHADOW_BLEND()` names), `ShadowBlend.fade_start` / `.fade_end`; the factor, `shadow_fade_factor()`, is `shadow_ground_calc.h`'s |
| `src/model/model_shadow.h`, `model_shadow.c` | shadows of Tiny3D models: `model_shadow_caster()`, `model_shadow_box()` ([MODELS.md](MODELS.md#15-shadows-of-models); builds with Tiny3D on) |
| `src/render/floor.h`, `floor.c` | `floor_draw()` and `FLOOR_Y`: the checkered ground grid |
| `src/render/atmosphere.h`, `atmosphere.c`, `atmosphere_preset.c` | `FogConfig`, `SkyConfig`, `AtmospherePreset`; fog and sky setters and getters; `atmosphere_apply()`; `fog_calculate_factor()`, `fog_blend_color()`; `sky_draw()`, `sky_covers_screen()`. `atmosphere_preset.c` holds the seven built-in presets (`atmosphere_presets[]`) and `atmosphere_preset_light()`, without rendering code. Host-tested: `tests/host/test_atmosphere.c` |
| `src/render/postfx.h`, `postfx.c` | the full-screen blended rectangle: `postfx_fill()`, `postfx_draw_grade()`, `postfx_draw_fade()`, `postfx_scene_grade()`, `postfx_stats_take()` |
| `src/render/postfx_grade.h`, `postfx_grade.c` | the grade presets (`GradeId`, `GradeDef`) and the frame's grade (`grade_set()` and the rest). Host-tested: `tests/host/test_sky.c` |

## Where the state lives

| State | Owner | Lifetime | Set it |
|---|---|---|---|
| Sun, ambient, specular, point lights, shadow settings (`LightConfig`) | each scene: `Scene.lighting` | reset to the defaults by `scene_init()` (`lighting_init()`) before the scene's `on_init`; kept across frames | in `on_init` and `on_update`, on `scene->lighting` |
| Fog (`FogConfig`) and sky (`SkyConfig`) | the engine: one global copy each in `atmosphere.c` | from `atmosphere_init()` (in `engine_init()`: fog off, sky off) until changed; **back to the game's defaults at every `scene_init()`** | `atmosphere_set_*()`, `atmosphere_apply()`, `atmosphere_apply_preset()` |
| The colour grade and who draws it | the engine: `postfx_grade.c` | off at boot; **back to the defaults at every `scene_init()`** | `grade_set()`, `grade_set_color()`, `grade_set_deferred()`, `atmosphere_apply()` (a preset's grade) |
| The panorama's haze range | the engine: `sky_band.c` | `SKY_HAZE_CLEAR_FAR_DEFAULT` to `SKY_HAZE_HIDDEN_FAR_DEFAULT` at boot; **back to the defaults at every `scene_init()`** | `sky_haze_set_range()` ([below](#the-panoramas-haze-range)) |
| The background colour when the sky is off | each scene: `Scene.bg_color` | the scene's | in the `Scene` initialiser or `on_init` |
| The panorama, the shading override | the engine (`skybox.c`, `mesh.c`) | **unloaded after the scene's cleanup, and back to the default at every `scene_init()`** | [SKY.md](SKY.md#api), [RENDERING.md](RENDERING.md#smooth-shading-gouraud) |
| The camera and lighting a frame is drawn with | the engine: pinned copies made by `scene_draw()` before `on_draw` | one frame | read them with `scene_view_camera()` / `scene_view_light()` |

A scene changes the fog, the sky, the grade, the panorama and the shading override freely and leaves them as they are: since Wave 5 (finding F23) `scene_init()` puts them back to the game's defaults before the next scene's `on_init`, a soft reset included. The defaults are the state the run's first scene found (what `engine_init()` set and what the game set in `main()` before it). A scene that should continue from the one before names what it keeps in `Scene.inherit` (`SCENE_INHERIT_ATMOSPHERE`, `_GRADE` for the grade's colour, `_PANORAMA`, `_SHADING`): [SCENE_SYSTEM.md](SCENE_SYSTEM.md#what-a-scene-starts-from) has the whole set, what persists and why. The panorama: leave it loaded: the scene manager unloads it after the scene's `on_cleanup` and, on a switch to another scene, the memory is back before the next scene's `on_init` (on a soft reset or a switch of a scene to itself, a frame or two later); a next scene that sets `SCENE_INHERIT_PANORAMA` keeps it instead. Who draws the grade (`grade_set_deferred()`) always goes back to `scene_draw()`.

Draw code passes the renderers the frame's copies, `scene_view_camera()` and `scene_view_light()`, never `&scene->camera` or `&scene->lighting`: the renderers read them per vertex, per face group and per object, and the copies sit at a fixed D-cache colour where those reads evict nothing the render path needs (D35, [HARDWARE.md](HARDWARE.md#cpu-caches-and-code-placement)). Object `on_draw` callbacks receive the same copies as their `cam` and `light` arguments. A change to `scene->lighting` in `on_update` therefore shows in the same frame; one made during the draw shows in the next.

## The frame: call order

```
scene_draw()                                   engine (scene.c)
  view copies of scene->camera and scene->lighting
  sky_draw(cam, L)  if sky_covers_screen()     the background; else rdpq_clear(scene->bg_color)
  rdpq_clear_z()
  scene->on_draw(scene)                        yours, in this order:
    (a Tiny3D pass: models, first)               with Tiny3D on (RENDER_PATHS.md, section 5)
    floor_draw(cam, L)                           the floor (Z read and write)
    (other ground: a terrain mesh)               before the shadows that lie on it
    scene_draw_shadows(scene)                    shadows (Z read, no Z write) of the scene's objects,
                                                   model objects through their proxies (MODELS.md, 15),
                                                   or shadow_ground_draw_scene(scene, &ground) on other
                                                   ground, and/or instance_draw_shadows(cam, L), or your own:
    shadow_begin(cam, L)                           shadow_begin(), one draw per caster, shadow_end()
      shadow_draw_blob() / shadow_draw_projected() / shadow_draw_grounded()
    shadow_end()
    instance_draw(cam, L), mesh_draw(...)        an instance table, objects you draw yourself
  the scene's objects                          Scene.objects: the engine draws each mesh (or its on_draw)
  postfx_scene_grade()                         the grade, unless deferred
  scene->on_post_draw(scene)                   yours: particle_draw(cam), then
                                                 postfx_draw_grade() if you deferred the grade,
                                                 then HUD, dialog box, Start menu
scene_manager_draw()
  postfx_draw_fade(...)                        the transition fade, over everything
```

The order rules:

- **The sky is the engine's.** `scene_draw()` draws it instead of the colour clear whenever `sky_covers_screen()` is true; a scene never calls `sky_draw()` itself.
- **Floor, then shadows, then objects.** `shadow.h` requires it. A shadow is depth-tested against what is already drawn (the floor) but writes no depth, so every object drawn after it paints over it where they overlap. `shadow_begin()` sets the RDP mode and colour once for all casters and the draw functions do not set it again: draw nothing else between `shadow_begin()` and `shadow_end()`.
- **The grade after the 3-D picture, before the HUD.** By default `scene_draw()` draws it right after the objects. A scene that draws 3-D content in its post-draw (particles) calls `grade_set_deferred(true)` and draws the grade itself after that content ([below](#colour-grade-and-fade)).
- **The fade is the scene manager's.** Transitions draw it over the whole frame, HUD included.

## Lighting (`LightConfig`)

Every lit surface takes its colour from one formula, Blinn-Phong with a directional sun, a constant ambient and diffuse-only point lights, evaluated on the CPU. The result (clamped to 0..1 per channel) multiplies the material's `base_color`, and for a textured material the texture too.

```
light = ambient
      + sun_color * sun_intensity * max(0, n·direction)
      + specular_intensity * max(0, n·h)^shininess                      (white: not tinted by the sun)
      + Σ active point lights within radius:
          color * intensity * (1 - (d/radius)²)² * max(0, n·l)          (diffuse only)

h = normalize(direction - Camera.view_dir)     the same vector for every surface of a frame
```

`n` is the surface's unit normal in world space, `d` and `l` the distance and unit direction from the surface point to the light.

`Camera.view_dir` is the camera's forward direction (from the camera to its target, `camera.c`), so `-view_dir` points towards the viewer and `h` is the textbook Blinn-Phong half vector: the highlight sits on faces turned between the sun and the camera. Until 2026-12-03 the engine added `+view_dir`, which put the highlights on faces turned away from the camera (D45, fixed in the flat and the smooth path alike; `tests/host/test_lighting.c` pins the side).

**Where it is evaluated** (inside `mesh_draw()`, [RENDERING.md](RENDERING.md#lighting)):

| Surface | Evaluated | Point lights measured from |
|---|---|---|
| Flat material, planar face group (a pillar side, a cube face) | once per group, with the group's normal | the group's centre |
| Flat material, curved group (sphere bands) | once per drawn triangle, with the average of its vertex normals | the triangle's centre |
| Smooth material (Phase 3 S5) | once per vertex of each visible group; the RDP interpolates | each vertex |
| The floor | the sun, ambient and specular once per frame for the whole floor; point lights once per tile | each tile's centre |

### Fields and defaults

`lighting_init()` sets these (`scene_init()` calls it for `Scene.lighting`):

| Field | Default | Meaning |
|---|---|---|
| `direction[3]` | normalize(1, 1, 1) | unit vector **towards** the sun; `lighting_calculate()` does not normalise it, so set a unit vector. It also aims the projected shadows, and a `y` below 0.05 turns them off (below) |
| `sun_color[3]` | 0.85, 0.80, 0.70 | RGB 0..1 |
| `sun_intensity` | 1.0 | multiplier (the header suggests 0..2; nothing clamps it) |
| `ambient[3]` | 0.15, 0.15, 0.20 | RGB added everywhere, also on faces turned away from every light |
| `specular_intensity` | 0.5 | strength of the white highlight, 0..1 |
| `shininess` | 8 | specular exponent. Use a power of two: smooth materials raise to the largest power of two not above it (12 is lit as 8), and debug builds assert on any other value when a smooth material is drawn; the flat path takes any integer |
| `point_lights[MAX_POINT_LIGHTS]` | all zero | the point lights (below) |
| `point_light_count` | 0 | how many entries from the start of `point_lights[]` are considered, at most `MAX_POINT_LIGHTS`. The renderers do not check it (pinned code), so the frame's copy is clamped (`scene_light_clamp()`, `scene.h`, the same clamp for any `LightConfig`): a larger count is drawn as `MAX_POINT_LIGHTS`, and debug builds log `point_light_count N above MAX_POINT_LIGHTS (4)` once (Wave 5; before, the flat path and the floor read past the array) |
| `shadow` | mode `SHADOW_OFF`, darkness 0.6, `floor_y` −100, `blob_radius` 80 | the shadow settings (below) |

`PointLight`:

| Field | Meaning |
|---|---|
| `position` | world position |
| `color[3]` | RGB 0..1 |
| `intensity` | multiplier (the header suggests 0..2; nothing clamps it: Bench = Lights uses 4) |
| `radius` | world units; the light adds nothing at or beyond it, and falls off smoothly towards it |
| `active` | an inactive light is skipped; it still counts in `point_light_count` |

A light lights a surface point within its radius whose normal faces it; there is no shadowing between objects (light passes through them) and no specular from point lights. The floor switches to its per-tile path whenever `point_light_count` is above 0, active or not.

**Start a light from `POINT_LIGHT()`** (`lighting.h`, Wave 5, F21). A zero-initialised `PointLight` is inactive, black and has no reach, so it adds nothing and says nothing. `POINT_LIGHT_DEFAULT` is a white light of intensity 1, active, with radius `POINT_LIGHT_DEFAULT_RADIUS` (400 world units, sized for a world like the engine's floor, 1,000 units across: scale it with yours); `POINT_LIGHT(...)` takes the fields to change after the defaults, and `{ POINT_LIGHT_DEFAULT_FIELDS, ... }` is the same as a plain initialiser. A light past `point_light_count` is not considered: raise the count with it.

```c
#include "../scene/scene.h"

void my_torch(Scene *scene, vec3_t at) {
    LightConfig *L = &scene->lighting;
    L->point_lights[0] = POINT_LIGHT(.position = at, .color = {1.0f, 0.6f, 0.3f}, .intensity = 1.5f);
    L->point_light_count = 1;
}
```

### API

| Declaration | What it does |
|---|---|
| `#define MAX_POINT_LIGHTS 4` | point lights per `LightConfig` |
| `void lighting_init(LightConfig *config)` | zeroes the config and sets the defaults above |
| `color_t lighting_calculate(const LightConfig *config, float normal[3], float view_dir[3], const float *world_pos)` | the formula for one unit world-space normal, clamped and scaled to 0..255 (alpha 255). `world_pos` NULL leaves the point lights out. The flat path and the floor call it; a game can call it for its own geometry |
| `typedef struct LightVertex` | one draw's per-vertex lighting setup for smooth materials: inputs (`cfg`, `model`, `cof`, `view_dir`, the bounding sphere) filled by the caller, the rest by the setup. `mesh_draw()` keeps it on its stack |
| `enum { LIGHT_SPACE_NONE, LIGHT_SPACE_OBJECT, LIGHT_SPACE_WORLD }` | the space a `LightVertex` lights in |
| `void lighting_vertex_setup(LightVertex *lv, bool allow_object)` | picks object space (when the model's 3×3 part is a rotation times a uniform scale) or world space, takes the sun, the half vector and the point lights that reach the object's bounding sphere into it |
| `static inline int lighting_spec_squarings(int shininess)` | how often `lighting_vertex()` squares n·h: log2 of the largest power of two not above `shininess` |
| `static inline void lighting_vertex(const LightVertex *lv, const float n[3], const float p[3], float rgb[3])` | the formula at one vertex, unclamped, in the setup's space; equal to `lighting_calculate()` before its clamp and 8-bit rounding (host-tested) |

The per-vertex functions are what `mesh_draw()` uses for smooth materials; a game normally only fills `LightConfig` and sets `Material.shading`.

### Smooth shading: what changes

A material with `shading = MATERIAL_SHADE_SMOOTH` (from the mesh file or the builder) is lit per vertex and drawn with the shade triangle formats; flat materials keep their path bit for bit. For lighting this means ([RENDERING.md](RENDERING.md#smooth-shading-gouraud) has the details):

- the highlight is evaluated at every vertex, so `shininess` must be a power of two (above);
- point lights are culled once per draw: a light whose sphere misses the object's bounding sphere is left out;
- lighting runs in object space when the model matrix has a uniform scale and in world space otherwise, which costs 38 % more on smooth spheres: keep scales uniform on smooth meshes;
- `mesh_set_shading_override(MESH_SHADING_FLAT)` draws every smooth material flat (a global switch; the next `scene_init()` puts it back to the game's default unless the next scene sets `SCENE_INHERIT_SHADING`);
- the floor and the shadows are not affected.

### Animated point lights

`light_anim_update()` (`light_anim.h`) rewrites the position, intensity and radius of `scene->lighting.point_lights[]` once per frame in `on_update`; the renderers see the result through `scene_view_light()` and know nothing about animation. Flicker, pulse, orbit and path, frame-rate independent, about 25 µs a frame for four lights on the console: [LIGHT_ANIM.md](LIGHT_ANIM.md).

## Baking light

Scenery that does not move can carry its light in its vertex colours: any number of lights, their shadows and the darkening of corners (ambient occlusion), computed once in Blender and drawn for nothing per frame. Tiny3D draws such scenery in an unlit pass (`NULL` as the light, [MODELS.md](MODELS.md#5-the-pass-and-its-options)), so what Blender shows is what the console shows, but for the darkest steps: with the tool's encoding the model holds each baked value to one step of 1/255 from 5/255 up and 1/255 to 4/255 arrive as 0, while Blender's viewport shows the attribute's sRGB byte, a step or two lighter than the model in the darks; a colour stored the valley's way (`srgb_to_linear()`) arrives lighter than Blender shows it below about 0.35 (0.05 as 0.08) and a step darker above ([below](#colours-and-their-steps)). `tools/blender_bake_light.py` (Phase 4 L1) computes the colours from a **light rig**, writes them into the mesh's colour attribute (Fast64's `Col`), and bakes [light probes](#light-probes) with the same light for what moves through the scenery.

**What a bake reaches:**

| Asset route | Carries baked light | How |
|---|---|---|
| A Tiny3D model (`<assets>/models/<name>.glb`, [ASSET_PIPELINE.md](ASSET_PIPELINE.md)) | yes | the bake writes `Col`; `tools/blender_model_export.py` exports it as the model's vertex colours; draw the model in an unlit pass |
| A CPU-path mesh (`<assets>/meshes/<name>.json`, MSH1, [MESH_SYSTEM.md](MESH_SYSTEM.md#runtime-meshes-phase-3-s4)) | **no** | MSH1 holds no colour per vertex or face, only a base colour per material, and the CPU path lights every surface when it draws it (`mesh_draw()`). A bake of such a mesh shows in Blender only. Light CPU-path objects from the probes instead ([below](#the-cpu-path-the-scenes-light-from-one-sample)). Carrying a bake would take a colour per vertex in MSH1 and an unlit shade format in the pinned triangle code: a change of the CPU path's cache layout, not made here |

### The light a bake computes

For every face corner, with its world position and its unit normal *n* (Blender's axes, Z up), the colour a white surface shows there:

```
  ambient · ao  +  sky · max(0, n.z) · ao  +  ground · max(0, -n.z) · ao
+ Σ suns:    color · intensity · max(0, n·d) · shadow
+ Σ points:  color · intensity · falloff(distance) · max(wrap, n·l) · shadow
  then × exposure, × the tint attribute (if any), clamped to 0..1
```

- **ao** (ambient occlusion): the share of rays over the hemisphere around the normal (cosine-weighted, a fixed set: the same bake every time) that leave without hitting the scene within `ao.distance`, as `1 − strength × (1 − open)`; 1 without occlusion. It darkens corners, the foot of walls, what stands under a roof.
- **shadow**: 1, or 0 when a ray from the corner toward the light hits something (soft shadows: `soft` > 0 and `samples` rays over a disc). Faces of an `emissive` material cast none (a lamp's glass, its light inside).
- **falloff**: `"smooth"`, (1 − (d/range)²)², the CPU path's point lights (`lighting.c`); or `"inverse_square"`, 1 / (1 + (d/knee)²) up to the range, the valley's lanterns. `wrap` lets a light reach faces turned slightly away (0.25: a quarter of it on every side).
- The colour is what the console shows, the engine's lighting space: stored so that Tiny3D's importer, which raises `COLOR_0` to the power 0.4545, writes this value into the model (the tool stores (c + 0.5/255)^2.2 in the byte attribute's linear accessor; [below](#colours-and-their-steps)).

### The rig

A JSON file (`--rig`), Blender's axes and units; every key is optional. The example's:

```json examples/lighting/assets/blender/room_light.json
  "ambient": [0.20, 0.22, 0.32],
  "sky":     [0.10, 0.12, 0.20],
  "ground":  [0.06, 0.05, 0.04],
  "sun": {"direction": [-0.6, 0.45, 0.6], "color": [1.0, 0.66, 0.46], "intensity": 0.6, "shadows": true},
  "points": [
    {"position": [3.2, 4.6, 2.05], "color": [1.0, 0.55, 0.20], "intensity": 2.2, "range": 5.0,
     "falloff": "inverse_square", "knee": 1.3, "wrap": 0.15, "shadows": true}
  ],
  "ao": {"rays": 24, "distance": 1.5, "strength": 0.85},
  "emissive": {"lighting_glass": [1.0, 0.86, 0.55]}
```

| Key | Default | Meaning |
|---|---|---|
| `ambient` | `[0.2, 0.2, 0.2]` | added on every side (times `ao`) |
| `sky`, `ground` | black | added times max(0, n.z) (light from above) and max(0, −n.z) (a bounce from below), times `ao` |
| `sun` / `suns` | none | one sun, or a list: `direction` (toward the sun), `color` `[1, 1, 1]`, `intensity` 1, `shadows` true, `soft` 0 (a disc radius, 0..0.5), `samples` 8 |
| `points` | none | `position`, `color` `[1, 1, 1]`, `intensity` 1, `range` 10, `falloff` `"smooth"`, `knee` range/4, `wrap` 0, `shadows` true, `soft` 0 (world units), `samples` 8 |
| `ao` | off | `rays` 0 (off; 16 to 32 are enough), `distance` 2.0, `strength` 1.0 |
| `exposure` | 1.0 | multiplies the light before the clamp |
| `emissive` | none | material name → colour: its faces show that colour as it is and cast no shadow |
| `skip_materials` | none | material names whose faces keep their colours (hand-painted, as the valley's ridges) |
| `shadow_bias` | 0.01 | how far above a surface its rays start (Blender units) |

Unknown keys are refused; keys starting with `_` are comments. Without `--rig` the scene's own Blender lights are taken (`--lights scene`; `--lights both` adds them to the rig's): a Sun light gives its direction, colour and strength; a Point light (Spot and Area count as points) its position and colour, intensity 1, range 10 (`Custom Distance` when set) and the inverse-square falloff, each overridable with custom properties on the light (`bake_intensity`, `bake_range`, `bake_falloff`, `bake_knee`, `bake_wrap`, `bake_shadows`, `bake_soft`); the World's background colour times its strength is the ambient.

### Running it

Inside Blender, never in the build (the committed `.glb` and probe JSON are what `make` reads). Three ways, as the export script ([BLENDER_SETUP.md](BLENDER_SETUP.md#the-export-script)): select the objects and Run Script in the Text editor (a first line `BAKE_ARGS = {"rig": r"...", "probes": r"...", "probes_out": r"..."}` chooses the arguments); `execute_blender_code` with that line and the file's text ([BLENDER_MCP.md](BLENDER_MCP.md)); or a batch run:

```sh
blender --background --factory-startup <file>.blend --python tools/blender_bake_light.py -- \
    --rig <rig>.json --collection <scenery> [--tint Tint] [--occluders baked] \
    [--probes <spec>.json --probes-out <assets>/probes/<name>.json] [--save <out>.blend]
```

| Option | Default | Meaning |
|---|---|---|
| `--object NAME` (repeat), `--collection NAME`, `--all` | the selection | what is baked (meshes) |
| `--rig FILE`, `--lights rig\|scene\|both` | scene lights without a rig | the light ([above](#the-rig)) |
| `--attribute NAME` | `Col` | the face-corner byte colour attribute written (made or replaced); Fast64 exports `Col` |
| `--tint NAME` | none | a colour attribute the light is multiplied by: the colour of surfaces without a texture, painted by hand (the example's script writes `Tint`) |
| `--compare NAME` | none | prints how far the bake is from that attribute, in steps of 1/255 of what the console gets (`mean_steps`, `max_steps`, `within2`): a new bake against the old one |
| `--ao RAYS`, `--ao-distance D` | the rig's | occlusion without editing the rig |
| `--no-shadows` | shadows as the rig says | no shadow rays at all |
| `--occluders scene\|baked` | `scene` | what casts shadows and occludes: every visible mesh, or only the baked objects (keep a mover's model in the file out of its scenery's bake) |
| `--probes FILE`, `--probes-out FILE` | none | bake light probes too ([Light probes](#authoring-the-probes)) |
| `--probe-rays N` | the AO rays, at least 32 | rays per probe (they also find probes buried in geometry) |
| `--scale N` | 64 | engine units per Blender unit (`MODEL_SCALE`) for the probes' positions |
| `--save FILE` | none | save the `.blend` afterwards (the bake changes only the attributes) |

It prints a `BAKE` row per object (`tris`, `corners`, `lit`: the corners computed once, those sharing a vertex and a normal computed together, `ms`) and a `BAKE_PROBES` row. Exit code 0, 1 on an error in the arguments or the rig, 2 on an exception. `python3 tools/blender_bake_light.py --selftest` checks its arithmetic without Blender (CI runs it).

### A walk-through: the lighting example

`examples/lighting/` (a game of its own, `make GAME=examples/lighting`) is a courtyard at dusk: a wall along the back and the left, a roofed alcove in the back-left corner, a pillar, and a lamp post in the back wall's shadow. Its chain, from the repository's root, with `BLENDER_USER_SCRIPTS` and `BLENDER_USER_CONFIG` set as [BLENDER_SETUP.md](BLENDER_SETUP.md#batch-runs) says (Fast64 is needed for the materials and the export, not for the bake):

```sh
blender --background --factory-startup --python examples/lighting/assets/blender/room.py \
    -- --save build/lighting/room.blend
blender --background --factory-startup build/lighting/room.blend --python tools/blender_bake_light.py \
    -- --rig examples/lighting/assets/blender/room_light.json --collection room --tint Tint \
       --occluders baked --probes examples/lighting/assets/blender/room_probes.json \
       --probes-out examples/lighting/assets/probes/room.json --save build/lighting/room_baked.blend
blender --background --factory-startup build/lighting/room_baked.blend --python tools/blender_model_export.py \
    -- --out examples/lighting/assets/models/room.glb --collection room
blender --background --factory-startup build/lighting/room_baked.blend --python tools/blender_model_export.py \
    -- --out examples/lighting/assets/models/figure.glb --collection figure
```

1. `room.py` builds the courtyard (collection `room`) and the figure that walks through it (collection `figure`), with the template's Fast64 materials, and writes `Tint`: white where a texture gives the colour, dark grey on the lamp's metal. It cuts every surface into half-unit cells: **the light changes only at vertices**, so a shadow's edge or a lamp's pool needs vertices to fall on.
2. The bake writes `Col` on the room's objects (the figure is left out: `--collection room`, and `--occluders baked` keeps it from casting a shadow into the courtyard) and the probes over the courtyard.
3. The export writes `Col` as the models' vertex colours; the build turns them into `rom:/models/*.t3dm` and the probes into `rom:/probes/room.lpb`.

![The lighting example's courtyard baked in Blender: a pale sunlit court, a blue shaded strip along the back and left walls, a dark roofed corner and a warm pool of light around the lamp post](images/l1-bake-room-blender.png)

*The courtyard's bake in Blender (Workbench, vertex colours; the textures are not shown): the low sun from behind the back-left corner, the walls' shadow along them, the pillar's shadow on the court, the dark alcove, the lamp's pool on the floor and the back wall. 2,338 triangles; 1,519 of their 4,676 corners computed (the others share a vertex and a normal with one of them), 24 occlusion rays and a shadow ray per light each: 0.11 s [Blender, L1].*

### What a bake costs

Measured with Blender 5.2.2 in a background run on the development PC [Blender, L1]:

| Scene | Triangles | Rig | Time |
|---|---|---|---|
| The example's courtyard | 2,338 (1,519 corners lit) | ambient, sky, ground, a sun with shadows, a lamp with shadows, 24 occlusion rays; 432 probes with 32 rays | 0.10–0.13 s (52,153 rays) |
| The shrine valley, every object | 6,846 (43 objects; 9,277 of 20,538 corners computed) | its rig (16 lanterns), no rays | 0.16–0.25 s |
| The same | 6,846 | 24 occlusion rays | 0.49–0.62 s (222,648 rays) |

A ray costs about 1.5 µs (Blender's BVH, called from Python), a corner's light terms about 17 µs with the valley's rig (sixteen lanterns, a few in reach). Corners that share a vertex and a normal (a smooth surface) are computed once. Occlusion is the term that costs: rays per corner times corners; shadows cost one ray per light that reaches a corner (`samples` rays when soft). Probes cost their rays (32 by default) each.

### Colours and their steps

Tiny3D's importer reads `COLOR_0` and raises it to the power 0.4545 before it stores 8 bits, and Blender keeps a byte colour attribute as an sRGB byte. The tool stores (c + 0.5/255)^2.2, so the model holds c to one step of 1/255 from 5/255 up; below that the sRGB bytes are coarser than the importer's curve, and 1/255 to 4/255 arrive as 0, less than one step of the 16-bit framebuffer (8/255). A script that stores `srgb_to_linear(c)` instead, as the valley's does, gets its dark values lifted on the console: 0.05 arrives as 0.08 (`tools/blender_bake_light.py --selftest` checks both).

### The valley's bake, reproduced

`assets/blender/valley_light.json` is the shrine valley's dusk as a rig: the constants and the sixteen lantern pools of `assets/blender/valley_art.py`'s `baked_colour()`. The measurement below is the rig as L1 made it, lights alone; since E2 it also carries the sun's soft shadows, occlusion rays and an exposure of 1.06, and `assets/blender/valley_bake.py` bakes the valley's terrain, pines, lanterns, rocks and roof with it, the masonry keeping the script's light ([SHOWCASE2.md](SHOWCASE2.md), "The re-bake"). Baked onto a copy of the valley's `terrain_0c` (imported from the committed `valley_art.glb`), the tool gives the same value as the valley's bake for 95.3 % of the colour values of its 768 corners, and within 2/255 for 95.7 %; what differs is the darkening the script adds by hand at the foot of the terrace wall (up to 33/255) [Blender, L1]. As the console gets them (`--compare`) 94.9 % are within 2 steps: the two scripts store a colour differently ([above](#colours-and-their-steps)), a step or two apart in the darks. With occlusion on (`--ao 24`) the tool darkens such places by rays instead: the ground at the lanterns' feet and at the foot of the wall.

![The valley's terrain_0c three times: its own bake, the tool's with the valley's rig, nearly identical, and the tool's with occlusion, the ground darkened at the lanterns' feet and at the wall](images/l1-bake-valley-blender.png)

*Left: the valley's own bake of `terrain_0c`; middle: the tool with `valley_light.json`; right: the same with 24 occlusion rays [Blender, L1].*

### Limits

- **Vertex resolution**: the light is interpolated between corners. A shadow's edge runs along the faces' edges in steps of their size (the courtyard's half-unit cells show it); cut a surface where the light changes, as `room.py` does.
- **No bounces** beyond the `ground` term and the ambient; no colour bleeding.
- **One time of day per bake**: several are several sets of colours ([below](#several-times-of-day)).
- **CPU-path meshes** carry no baked light ([above](#baking-light)).
- **Skinned or animated meshes** are not baked (Phase 5); a moving object takes its light from the probes.
- **The bake writes the mesh's own corners**: apply modifiers first (the tool warns about objects with modifiers).

## Light probes

A mover in a baked scene must be lit as the place it stands in is lit: brighter in the lamp's pool, dark in the corner the bake made dark. The scenery's light is in its vertex colours, which a moving model cannot read. **Light probes** are samples of the same baked light at points in space; a mover takes the sample at its position. `src/render/light_probe.h` (Phase 4 L1; pure, host-tested in `tests/host/test_light_probe.c`).

A probe is **an ambient colour and one directional term** (a colour and the direction it comes from): exactly what both render paths light with (ambient + colour × max(0, n·direction)). The bake gathers the light arriving at the probe's point as a surface there would get it: each sun and lamp from its direction, shadowed by the same rays as the scenery's corners; the occluded part of the ambient from the directions the probe's occlusion rays leave open, so that it lands in the key and not evenly on every side (a probe on open ground gets the ambient from above as the floor beside it does, and none from below); the sky from straight up and the ground from straight down, times the open share of the upper and the lower hemisphere. It fits that light to the two terms keeping its mean over every direction and the light on the side the key comes from, the key's direction being that of the light's first moment: one light comes back as it is, two lights from opposite sides become ambient. Between probes, and over time, samples are blended by their mean and first moment (L1 spherical harmonics). On the example's open court a surface facing up on the figure gets 3 % more light than the floor beside it from the probes (6 % at the lowest layer of probes, 0.3 units up); before this rule, which spread the occlusion evenly on every side, it got 8 % less [Blender, L1].

### Authoring the probes

A **probe spec** (JSON, Blender's axes and units) says where the probes stand: a regular grid over a box, the simple and cheap lookup, or loose points.

```json
{ "name": "room", "grid": { "min": [-5.5, -5.5, 0.3], "max": [5.5, 5.5, 2.3], "count": [12, 12, 3] } }
{ "name": "cave", "points": [ [0, 0, 1.2], [4.5, 0.5, 1.2], [9, 2, 1.5] ] }
```

`count` gives the probes along Blender's x, y and z (or `"spacing": 1.0` instead); `points` lists positions. `tools/blender_bake_light.py --probes <spec> --probes-out <assets>/probes/<name>.json` bakes them with the scenery's rig, turned into the engine's axes and units (x, z, −y, times `--scale`). Guidance:

- **Spacing**: about the size over which the light changes; the example uses one Blender unit (64 engine units) across and three heights from the knee to above a head. Light between probes is linear, so a shadow's edge is as soft as the spacing.
- **Heights**: where movers sample: the example samples a figure half way up it.
- **Inside geometry**: a probe in a pillar sees only back faces and would be black: the tool finds such probes by their rays and gives each the mean of its open neighbours, blended as the engine blends probes (`BAKE_PROBES,...,buried=6` in the example; a warning says how many); where the neighbours' keys cancel (lit from opposite sides), their light goes into the ambient and the key is black, pointing straight up (the engine's up). Keep loose points out of walls yourself.
- **Loose points** suit a few places a grid would waste probes on (a corridor, a cave). A set of points has a **reach** (`"reach"` in the spec or the probe file, world units; without it twice the set's widest spacing, `LIGHT_PROBE_REACH_SPACINGS`): a sample blends every point within it, each weighted 1/d² − 1/reach², which reaches 0 at the reach, so a mover's light changes without a step anywhere, also where points are equally far (the centreline of a corridor of cross-sections, the centre of a box: `tests/host/test_light_probe.c` walks both). Outside every point's reach a mover gets the nearest point's light. Give the reach as at least the largest distance a mover can be from its nearest point, or it falls back to the nearest point there. A sample reads every point (one division per point in reach), so keep them few (`LIGHT_PROBE_MAX_POINTS`, 256).

### The build

`<assets>/probes/<name>.json` (committed) → `tools/probe_build.py` (run by the Makefile, rule beside the meshes') → `rom:/probes/<name>.lpb` (LPB1, version `LIGHT_PROBE_FILE_VERSION`), in every build. The tool reads its limits from `light_probe.h`, checks the file (format and version, kind, counts against the limits, the probes' number against the grid, finite numbers, a direction for every probe with a colour) and fails the build naming the JSON location; colours above 1.99 are clamped with a warning. Its source format, which a hand-written set uses too:

```json
{ "format": "n64probes", "version": 1, "name": "room", "kind": "grid",
  "grid": { "origin": [-352, 19.2, -352], "cell": [64, 64, 64], "count": [12, 3, 12] },
  "probes": [ [0.07, 0.08, 0.11, 0.03, 0.05, 0.09, 0.0, 1.0, 0.0], ... ] }
```

A probe is nine numbers (ambient r, g, b, key colour r, g, b, direction x, y, z) or `{"ambient": [...], "color": [...], "direction": [...]}`; a grid's probes run x fastest, then y, then z, from its origin (its minimum corner) in steps of its cell, in world units; a set of points has `"kind": "points"`, `"points": [[x, y, z], ...]` beside its probes and optionally `"reach"`. Every number must fit a float32 (a value beyond it is refused where it stands). `python3 tools/probe_build.py --selftest` (CI) checks the format and every refusal.

### API

| Declaration | What it does |
|---|---|
| `LightProbeSample` | `ambient[3]`, `color[3]`, `direction[3]` (unit, toward the light): what a surface there is lit with. Colours are what a white surface shows (0..1, stored up to 1.99) |
| `LightProbeSet`, `LIGHT_PROBE_SET_EMPTY` | a loaded set: its kind (`LIGHT_PROBE_EMPTY`, `_GRID`, `_POINTS`), counts, origin and cell, its allocation (`data`, `bytes`), and `fallback`, what an empty set samples to (the engine's default light, `LIGHT_PROBE_FALLBACK_FIELDS`). Hold it by value; read its fields; change only `fallback` (after a load: a load or a free sets the default) |
| `LightProbeStatus light_probe_load(LightProbeSet *set, const char *path)` | `rom:/probes/<name>.lpb` into one allocation of the file's size, every field checked first. Update code. Anything but `LIGHT_PROBE_OK` (`_IO`, `_FORMAT`, `_VERSION`, `_CRC`, `_LIMIT`, `_NOMEM`) leaves an empty set and logs the path and the reason (debug builds); never an assert |
| `light_probe_parse(set, data, size)` | the same from memory (copied) |
| `void light_probe_free(LightProbeSet *set)` | gives the memory back at once (a sample is a copy: frames still queued do not read the set); the set is empty afterwards |
| `void light_probe_sample(const LightProbeSet *set, const vec3_t *position, LightProbeSample *out)` | the light at a world position: trilinear between a grid's eight nearest probes, clamped to the grid's box outside it; for points, every point within the set's `reach` weighted 1/d² − 1/reach², normalised (no step anywhere; outside every point's reach the nearest point's light; near a point mostly that point's, not exactly). A fixed cost for a grid, one division per point in reach for points, no allocation; an empty set gives its fallback; a position that is not finite (judged by its bits) samples at the grid's origin or on the first point; the result is always finite |
| `light_probe_smooth(&state, &target, dt, seconds, &out)`, `light_probe_smooth_reset(&state)`, `LightProbeSmooth` | smoothing over time for a mover (52 bytes of state per mover, the caller's): the state moves toward the target by 1 − e^(−dt/seconds), the same at 30 and 60 FPS to 0.1 %; a fresh state takes its first target at once. `LIGHT_PROBE_SMOOTH_SECONDS` (0.15) is a default |
| `light_probe_mix(&a, &b, t, &out)` | a blend of two samples in the linear form (two bakes of one place, by the hour) |
| `light_probe_get(set, i, &sample, &position)`, `light_probe_bounds(set, &min, &max)` | a probe as stored and where it stands; the probes' box |
| `void light_probe_to_light(const LightProbeSample *s, LightConfig *light)` | a sample as the CPU path's light: `ambient`, `sun_color`, `sun_intensity` (a key brighter than 1 goes into the intensity), `direction`; point lights, specular and shadows untouched |
| `void light_probe_from_light(const LightConfig *light, LightProbeSample *out)` | the other way: a LightConfig's ambient and sun as a sample |
| `int light_probe_describe(const LightProbeSample *s, char *buf, int size)` | one line for a HUD or the log: `amb 92 89 133 key 306 0 51 dir -62 +45 +64` (colours as the 0..255 a white surface shows, the direction in hundredths); no libc formatting |
| `void model_light_set(const LightProbeSample *s)`, `void model_light_reset(void)` | `src/model/model_light.h` (included by `model.h`, builds with Tiny3D): in a pass, the light of the draws that follow, until the reset; [below](#tiny3d-a-light-per-object) |
| `int light_probe_view_draw(const LightProbeSet *set, const Camera *cam, int stride)` | `src/debug/light_probe_view.h`: the probes over the picture, for tuning ([below](#telemetry)) |

### A minimal example

The lighting example's scene, `examples/lighting/court_scene.c`, quoted: load the set in `on_init` beside the models (a missing file leaves it empty, which samples to the fallback):

```c examples/lighting/court_scene.c
    model_start();
    model_load(&room, COURT_ROOM_PATH);
    model_load(&figure, COURT_FIGURE_PATH);
    room_matrix = model_matrix_alloc();
    light_probe_load(&court_probes, COURT_PROBES_PATH);
```

In `on_update`, each mover takes the sample at its position, smoothed as it walks:

```c examples/lighting/court_scene.c
    const vec3_t at = {m->pos.x, m->pos.y + above, m->pos.z};
    LightProbeSample s;
    light_probe_sample(&court_probes, &at, &s);
    light_probe_smooth(&m->smooth, &s, dt, LIGHT_PROBE_SMOOTH_SECONDS, &m->light);
```

The CPU path lights the whole frame with one LightConfig, so the orb's sample becomes the scene's light:

```c examples/lighting/court_scene.c
    take_light(&orb, 0.0f, dt);
    light_probe_to_light(&orb.light, &scene->lighting);
```

In the pass, each figure is drawn with its own light, and the pass's light comes back after the last:

```c examples/lighting/court_scene.c
    T3DMat4FP *m = model_frame_matrices(count);
    if (!m) return;
    const vec3_t one = {1.0f, 1.0f, 1.0f};
    for (int i = 0; i < count; i++) {
        model_matrix_st(&m[i], &one, &figures[i].pos);
        if (mode != LIGHT_MODE_PASS) model_light_set(&figures[i].light);
        model_draw(&figure, &m[i]);
    }
    if (mode != LIGHT_MODE_PASS) model_light_reset();
```

And in `on_cleanup`, `light_probe_free(&court_probes)` beside the models' frees.

What it gives, at the example's three places (its tour stops the movers at each, the probes on and then off; the figure is Tiny3D's, the red orb the CPU path's):

| Place | Probes on | Probes off (one plain dusk light) |
|---|---|---|
| The lamp's pool | ![The figure and the orb lit warm by the lamp behind them](images/l1-court-lamp-probes-a3d.png) | ![The same two lit blue-grey and dull red](images/l1-court-lamp-plain-a3d.png) |
| The roofed corner | ![The figure and the orb dim and blue in the dark alcove](images/l1-court-corner-probes-a3d.png) | ![The same two as bright as anywhere else, standing out of the dark alcove](images/l1-court-corner-plain-a3d.png) |
| The open court in the low sun | ![The figure and the orb lit from the sun's side, warm, with a blue ambient](images/l1-court-open-probes-a3d.png) | ![The same two lit by the plain light](images/l1-court-open-plain-a3d.png) |

*The example's tour on the console (`make GAME=examples/lighting TOUR=1`; `LIGHTING_PLACE` rows give each sample; the same values as in ares) [console, L1]. The figure's light, as `light_probe_describe()` writes it: at the lamp `amb 82 67 71 key 216 141 101` from above and behind, in the corner `amb 36 39 56 key 30 36 56` (what little light there is comes from the alcove's open side and from above), in the open `amb 44 47 67 key 174 130 124` from the sun's side; off, everywhere `amb 77 84 122 key 153 102 71`.*

### Tiny3D: a light per object

`model_light_set(&sample)` in a pass replaces, for the draws that follow, the pass's ambient with the sample's and the pass's sun with the sample's key (Tiny3D's light 0); the pass's point lights still reach the object. In an unlit pass (baked scenery) the object is lit by the sample alone. `model_light_reset()` gives the pass its own light back: call it once after a run of such objects, not after each. A call writes two or three of Tiny3D's light commands; Tiny3D takes the key's direction into view space with the attached camera (a matrix-vector product and a normalisation on the CPU). Tiny3D lights per vertex, diffuse only, and its colours stop at 255 per channel: a key above 1 is drawn as 1, where the CPU path's is not ([MODELS.md](MODELS.md#7-the-light-bridge)). Outside a pass `model_light_set()` does nothing (logged once).

Both functions are per-object code (`MODEL_HOT`, `src/model/model_hot.h`); a game's own loop over probe-lit models may be marked `MODEL_HOT_LOOP` as the example's `draw_figures()` is.

**It takes a draw loop of the game's own.** The light is set between draws, so each probe-lit model is drawn by the game's own `model_draw()` call after its `model_light_set()`, as the example's `draw_figures()` does. `model_draw_objects(scene)` draws every model scene object in one loop with no hook between them: such objects get the pass's light. A model object's translucent parts, which the engine draws later in a pass of their own (`SCENE_OBJ_TRANSLUCENT`, [MODELS.md](MODELS.md#10-scene-objects)), get that pass's light too, the scene's: draw a probe-lit model's translucent parts yourself (`model_light_set()`, `model_draw_translucent()`, `model_light_reset()` in a pass after the opaque geometry).

**A lamp in the probes is not also a point light.** The probes already hold the light of every lamp the bake had; a lamp that is also given to the pass as one of the scene's point lights (with `.point_lights` on) lights a probe-lit object twice. Keep baked lamps out of `LightConfig.point_lights`, or give the pass `.point_lights = false`, and use point lights only for light that moves (a torch carried).

### The CPU path: the scene's light from one sample

The CPU path lights everything of a frame with the frame's copy of `scene->lighting` (pinned per-frame data, [above](#where-the-state-lives)). So it can take a probe **for the scene as a whole**: in `on_update`, `light_probe_to_light(&sample, &scene->lighting)` with the sample at the player, the camera's target or the one object that matters (the example's orb). Every CPU-path object of that frame is then lit as that place is lit. What it cannot do is a sample per object: two CPU-path objects in different light need the light set between their draws, and the object loops, `mesh_draw()`'s light setup and the floor read the one pinned copy. That would take a per-object light (an ambient and a key: 24 bytes per object) beside the instance table and the scene objects, read by the pinned loops and handed to `mesh_draw()` in place of the frame's sun and ambient: a change of the pinned loops and of the hot data layout, for a later stage. Two side effects of the scene-wide light: the projected shadows follow its `direction` (and turn off when the key is near the horizon or below it, `direction[1] < 0.05`), and the floor takes it too. **A sample without a key** (a place lit evenly, or from opposite sides: its colour 0 and its direction straight up) gives the scene a black sun overhead, and the projected shadows then fall straight down, as dark as anywhere else: `light_probe_to_light()` leaves the shadow settings alone, and the engine's shadows are an opaque grey (`darkness` only chooses which grey, [Shadows](#how-they-look-and-their-limits)), so they cannot fade with the light. Where that shows, switch them in the same update by the key's strength: `L->shadow.mode = key_luminance > threshold ? SHADOW_PROJECTED : SHADOW_OFF` (or `SHADOW_BLOB`, which does not follow the direction).

### Telemetry

- **A line for the HUD**: `light_probe_describe()` (the example shows the figure's and the orb's light).
- **The probes on screen**: `light_probe_view_draw(&set, scene_view_camera(), stride)` in `on_post_draw`, before the HUD: each probe a small square, its left half the ambient, its right half the ambient plus the key, and a dot of the key's colour toward where the key comes from; every `stride`-th probe per axis. Three fill rectangles per probe: a tuning view (the example's B button), not one to measure with. **It holds memory until the next scene switch**: each frame queue keeps its largest frame ([ENGINE.md](ENGINE.md)), so the view's commands stay in every queue it grew (114 bytes of heap per probe drawn in ares, all queues together: 49,184 bytes for the example's 432) until `engine_frame_queue_release()` at the next scene switch. `LIGHT_PROBE_VIEW_SIZE` (4 pixels) and the dot's reach are `#ifndef` defines in its header.
- **What it costs**: the example's tour (`make GAME=examples/lighting TOUR=1`) writes `PROBE` rows for 1, 8 and 32 walking figures, each lit three ways: `mode=pass` (no light of their own), `plain` (one constant light through `model_light_set()`) and `probes` (each its own sample): `cpu_ms`, `span_ms`, `sample_us` and `draw_us` per frame and per figure.

![The lighting example on the console: the courtyard at dusk with the probes drawn as small squares over it, warm near the lamp, dark blue in the roofed corner](images/l1-probes-a3d.png)

*The example's probes drawn over the courtyard (its B button) [console, L1].*

### Memory and cost

| What | Size |
|---|---|
| A probe in a grid | 9 bytes (ambient, key colour, direction) |
| A loose point | 21 bytes (its position as three floats, and the probe) |
| A set | its file, one allocation: a 48-byte header plus the probes, rounded up to 4 bytes; the example's 12 × 3 × 12 grid: 3,936 bytes of heap |
| `LightProbeSet`, `LightProbeSample`, `LightProbeSmooth` | 100, 36 and 52 bytes (the caller's storage) |

| What | Cost |
|---|---|
| A sample, grid, with its smoothing | eight probes read and blended, two square roots and two divisions, no allocation: **44 µs per mover on the console** (`PROBE` rows: `sample_per_figure_us` 50 to 52 µs with 8 and 32 figures, against 6 to 7 µs for the same loop without sampling; 78 µs for a single figure, its code cold) [console, L1]. In ares 77–86 µs per figure with 8 and 32 figures over three runs (114–137 µs for a single one, its code cold) [ares, L1, indicative: ares's CPU timing is not the console's] |
| A sample, points | every point's distance, then every point within the reach blended (one division each): grows with the count and with the reach |
| `model_light_set()` and the reset | two or three Tiny3D commands and a matrix-vector product: **7 to 8 µs per object on the console** (`draw_per_figure_us` 18.3 to 19.5 µs with a light of its own against 11.3 to 11.4 µs without, 8 and 32 figures) [console, L1]. In ares 11–14 µs per figure (a figure drawn with its own light 22.6–28.1 µs, without 11.9–14.4) [ares, L1, indicative] |
| The CPU path's light from a sample | one sample a frame; the frame's lighting is as before |
| The probe view (`light_probe_view_draw()`, 432 probes) | about 10 ms of CPU a frame in ares, and 49,184 bytes of heap held in the frame queues until the next scene switch (114 bytes per probe; the same on the console) [ares and console, L1]: a tuning view |

Against the frame (13.3 ms of CPU at 60 FPS by the engine's 80 % rule, 26.7 ms at 30 FPS), on the console: 8 figures each sampled and lit cost 0.50 ms of CPU more than the same figures drawn with the pass's light (2.68 against 2.18 ms), 32 figures 1.79 ms more (4.65 against 2.86 ms): 4 % and 13 % of the 60 FPS budget, half that of the 30 FPS one. The 32 figures themselves (6,784 triangles beside the courtyard's 2,338) hold the frame at 54 FPS by their RSP span of 18.4 ms, whatever their light [console, L1]. In ares the example's 32 figures each sampled and lit took 6.65–6.98 ms of CPU against 3.96–4.08 ms drawn without a light of their own, 2.48–2.73 ms of it the samples; the same 32 figures (6,784 triangles beside the courtyard's 2,338) kept the RSP busy for 26.5 ms a frame whatever their light (37 FPS in ares) [ares, L1]: a crowd that size is a matter of the triangles, not of the probes. Where 44 µs a mover is too much, sample every other frame (the smoothing hides it) or keep a far mover's last sample.

### Limits

| What | Value | Where |
|---|---|---|
| Probes along one side of a grid | 64 | `LIGHT_PROBE_MAX_SIDE`, `light_probe.h` |
| Probes in a grid | 8,192 (72 KB) | `LIGHT_PROBE_MAX_PROBES` |
| Loose points | 256 (a sample reads every one) | `LIGHT_PROBE_MAX_POINTS` |
| A set of points' reach | its `"reach"`, else twice its widest spacing | `LIGHT_PROBE_REACH_SPACINGS` |
| A stored colour | 0 to 1.99 in steps of 1/128 | `LIGHT_PROBE_COLOR_ONE` |
| A stored direction | steps of 1/127 per axis | `LIGHT_PROBE_DIR_ONE` |
| Lights per probe | an ambient and one key: the dominant light, the rest folded into the ambient | the format |
| The CPU path | one sample for the whole frame | [above](#the-cpu-path-the-scenes-light-from-one-sample) |

### Several times of day

The valley has one bake; a scene whose light changes over the day has options, each with its cost:

| Option | What it takes | Memory | Per frame |
|---|---|---|---|
| **Baked sets, switched** | a bake per hour (2 to 4), each exported as its own model with the same geometry; load the hour's model on a change, between frames of a fade | the geometry once per hour on the cartridge; one in RAM at a time (the valley's model: 194 KB a copy) | nothing; a change costs a load (a hitch, hidden by a fade) |
| **Colours swapped in place** | the model's vertex colours as separate streams (one per hour), written into the loaded model's vertex buffers on a change | the colour streams: 4 bytes per vertex per hour (the valley's 10,104 vertices: about 40 KB an hour) | nothing; a change rewrites the colours (CPU time once), and Tiny3D's packed vertices interleave colour with position, so the module would need a writer for them: not built |
| **Two bakes blended** | the colour of hour A and of hour B per vertex, mixed on the CPU each frame (or on a change of a few percent) | two streams | per vertex per update: far too much for 10,000 vertices each frame; fine for a slow sunset updated in slices |
| **Baked shape, lit sun** | bake only what does not change (ambient occlusion, lamps), and draw the scenery lit with the hour's sun through the pass (the valley's Valley Light = Sun). The pass multiplies the baked colours by its light: give it a light near white, not the hour's own dim one (the valley: an ambient of 0.55 and a sun of 0.65 in the hour's colour taken half-way to white; with the dusk's own light its scenery was nearly black, [SHOWCASE2.md](SHOWCASE2.md#the-owners-tour-the-sun-the-menu-projected-shadows-2026-12-06)) | one bake | the RSP lights every vertex (+0.1 ms of span for the valley's sun [console, E1]; +0.15 ms at the valley's gate with its finished scene, [BENCHMARKS.md](BENCHMARKS.md) "Phase 4 · E2"); no sun shadows on the scenery |
| **Probes for the hour** | a probe set per hour (4 KB each in the example), mixed with `light_probe_mix()` by the hour | small | one mix per sample |

A game usually combines the last two: the scenery's static light baked, its sun lit, its movers lit from probes blended by the hour.

## Shadows

Dark shapes on the ground plane under the objects that cast them. Two kinds, chosen per call, so a scene can mix them (the Showcase gives its relic a projected shadow and could give small props blobs):

- **Blob** (`shadow_draw_blob()`): a dark square of two triangles centred under the caster's position, sized by `ShadowConfig.blob_radius` times the caster's `bound_radius / 80` (clamped to 0.5–2×). Drawn only while the caster is between the floor and 400 units above it. Cheap, and it does not depend on the light.
- **Projected** (`shadow_draw_projected()`): the caster's mesh flattened onto the plane `y = floor_y` along the sun's `direction`. One matrix per caster takes each vertex straight to its shadow's screen position; each vertex is projected at most once; for a closed mesh (`backface_cull` on) only the faces turned towards the sun are drawn, which cover the silhouette exactly. Nothing is drawn when the sun is within about 3 degrees of the horizon (`direction[1] < 0.05`) or when the shadow is off screen.

### Types and functions

`ShadowConfig` (in `LightConfig.shadow`):

| Field | Default | Read by |
|---|---|---|
| `mode` | `SHADOW_OFF` | the engine's shadow passes, `scene_draw_shadows()` and `instance_draw_shadows()`: nothing for `SHADOW_OFF`, a blob per caster for `SHADOW_BLOB`, the silhouette for `SHADOW_PROJECTED`. A scene that draws its own casters reads it to decide what to call (the Showcase) |
| `darkness` | 0.6 | `shadow_begin()`: the shadow's grey, RGB 45, 45, 49 at 0 down to 5, 5, 9 at 1 (21, 21, 25 at the default). The range is `SHADOW_DARKNESS_MIN`..`SHADOW_DARKNESS_MAX` (0..1): the frame's copy is clamped to it (above 1.125 the grey went negative before its 8-bit cast and wrapped to a light colour; NaN reads as 0), and debug builds log a value outside it once |
| `floor_y` | −100 | both draw functions: the plane the shadows lie on. Set it to the height of the ground you draw (`FLOOR_Y` for the engine's floor) |
| `blob_radius` | 80 | `shadow_draw_blob()`: half the blob's side before the caster's scale |
| `depth_mode` | `SHADOW_DEPTH_OFFSET` | `shadow_begin()`: lifted shadows with the standard Z test, or `SHADOW_DEPTH_DECAL`, the RDP's decal Z mode in the floor's plane ([RENDERING.md](RENDERING.md#shadows-offset-or-decal)) |
| `offset` | 0.01 (`SHADOW_OFFSET_DEFAULT`) | both draw functions: how far above `floor_y` the shadows lie (0 as decals) |
| `depth_bias` | 0 (`SHADOW_DEPTH_BIAS_DEFAULT`) | both draw functions: added to the shadows' depth (`FLOOR_Z_BIAS` as decals on the engine's floor). `floor_shadow_decal(&scene->lighting)` sets the decal mode, `floor_y = FLOOR_Y`, `offset` and `depth_bias` together |

`ShadowCaster`, built by the scene per caster and per frame:

| Field | Meaning |
|---|---|
| `mesh` | the mesh to project (its draw header; any finalized `Mesh`, loaded or built) |
| `model` | its model matrix, the one it is drawn with |
| `position` | where the blob is centred, and the height the blob's visibility is judged by |
| `bound_radius` | the caster's world-space radius, for the blob's size |

| Function | What it does |
|---|---|
| `void shadow_begin(const Camera *cam, const LightConfig *light)` | sets standard (1-cycle) mode, the flat combiner, Z read without Z write, and the shadow colour from `darkness`. Call after `floor_draw()`, before any object |
| `void shadow_draw_blob(const Camera *cam, const LightConfig *light, const ShadowCaster *caster)` | one blob (2 triangles) |
| `void shadow_draw_projected(const Camera *cam, const LightConfig *light, const ShadowCaster *caster)` | one projected shadow (the caster's light-facing triangles) |
| `void shadow_end(void)` | ends the pass; it does nothing today (the next drawing sets its own mode), but keep the call |

Which objects cast is the scene's choice. The engine's convention is the `SCENE_OBJ_CASTS_SHADOW` flag on scene objects ([SCENE_SYSTEM.md](SCENE_SYSTEM.md#object-flags)), and since Wave 5 (WC8) the engine walks them for you: `scene_draw_shadows(scene)` in the scene's `on_draw`, after the floor, draws the shadow of every visible object with the flag and a mesh, blob or projected by `shadow.mode`, through a loop pinned beside the shadow code ([SCENE_SYSTEM.md](SCENE_SYSTEM.md#how-objects-are-drawn)); `instance_draw_shadows(cam, light)` does the same for the engine's instance table ([RENDERING.md](RENDERING.md#drawing-many-objects)). Both size a blob by the mesh's bounding radius times the wider horizontal scale, and both do nothing while `shadow.mode` is `SHADOW_OFF`. A scene with casters of its own (the Showcase's props choose blob or projected one by one) calls `shadow_begin()`, the draw functions per caster and `shadow_end()` itself, in a plain loop in `on_draw`.

### How they look, and their limits

- A shadow is an **opaque** dark grey, not a darkening of what is under it: each of R and G is 5 + 40 × (1 − darkness), B is 4 more, whatever the floor's colour, the light or the fog. Shadows are not fogged, so in thick fog they stand out against the fogged floor. A pass switched to the blender darkens what is there instead ([Blended shadows](#blended-shadows), Phase 4 SH1, cold code); the grey stays the default.
- The functions of `shadow.h` lay shadows on the plane `y = floor_y` only: not on other objects, not on the caster itself, not on uneven ground. A projected shadow passes through anything between the caster and the plane (the Showcase's relic casts its shadow beside its pedestal, not on it). On ground other than the floor (a height field, a platform, a box top) use `shadow_ground.h` ([below](#shadows-on-other-ground)).
- The projected shadow's scratch holds `MESH_MAX_VERTICES` (512) vertices, the most a mesh has.
- **How a shadow meets the floor** is the scene's choice (`ShadowConfig.depth_mode`, Phase 3 S8). By default a shadow lies `offset` (0.01) units above `floor_y` and the floor pushes its own depth back by `FLOOR_Z_BIAS` (0.005 of the depth range), so the shadow wins the depth test without Z-fighting at most distances, over the floor or anything else below it. `floor_shadow_decal(&scene->lighting)` (`floor.h`) draws the shadows in the floor's own plane in the RDP's decal Z mode instead: no Z-fighting at any distance, but a shadow then shows only where the floor was drawn before it ([RENDERING.md](RENDERING.md#shadows-offset-or-decal)). The Showcase, the Legacy scene, the viewer and the minimal example use decals.

### Shadows of models

A Tiny3D model's shadow is drawn by this same pass (Phase 4 T5b; [MODELS.md](MODELS.md#15-shadows-of-models)): a model scene object's `SceneObject.mesh` is its **proxy**, a low-polygon runtime mesh of its shape that the pass projects with the object's matrix and never draws, so `scene_draw_shadows()` casts model objects with `SCENE_OBJ_CASTS_SHADOW` as it casts CPU-path objects; a model drawn with a matrix of the game's gets its `ShadowCaster` from `model_shadow_caster()` (its box: a blob; its proxy: projected). `model_shadow_box()` makes a box proxy without an asset. The shadow is depth-tested against the models the Tiny3D pass drew before it, so a model hides the part of its shadow behind it.

### Shadows on other ground

`render/shadow_ground.h` (Phase 4 T5b). The functions above lay every shadow on the plane `floor_y`; a scene with other ground (a height field, a platform, a box top) lays each shadow on the ground under its caster instead. A **finder** says where that is: `shadow_ground_world()` reads the collision world (the highest ground under the caster among its height fields and the tops of its boxes and posts on the config's layers, `walker_ground()`), or a function of the game's (`ShadowGroundFn`: a point of the ground and its normal under `x, z`, at or below a height). Where it finds nothing the shadow falls on the floor plane as `shadow.h` draws it.

- **A blob** (`shadow_draw_blob_ground()`) lies in the ground's plane: at the ground's height under the caster, tilted to the ground's normal (a height field's sample), its square the floor blob's dropped onto the slope (seen from above it covers what the floor's blob covers), lifted `lift` along the normal. Its size and its cut-off with height are `shadow_draw_blob()`'s (`ShadowConfig.blob_radius`, the caster's `bound_radius`, none more than `SHADOW_BLOB_MAX_HEIGHT` above the ground); `shrink` also lets it shrink with height. Ground steeper than about 78° (`SHADOW_GROUND_MIN_NORMAL_Y`) holds none.
- **A round blob** (`.sides` 5 to `SHADOW_GROUND_MAX_SIDES`, 12): a shadow is one opaque grey, so the square reads as a box under whatever casts it. With `.sides = 8` the blob is an octagon inscribed in the circle the square's half side spans: as wide as the square, about 0.71 of its area, laid on the slope as the square is, drawn as a fan of 6 triangles from its first corner (a polygon of n corners: n − 2; its corners take one sine and one cosine a blob). Flat colour, no texture, no TMEM; its corners are projected in place in one array of 12 in a function of their own, so the square keeps its frame and a round blob deepens the stack of the shadow pass no further than the projection does. Default 4: the square, its own code as before, the same triangles. The pinned floor blob of `shadow.h` (`shadow_draw_blob()`) stays a square: a round floor blob would be a layout stage's change of pinned code. The valley ([SHOWCASE2.md](SHOWCASE2.md#the-last-art-pass-e2-2026-12-06)) draws its blobs with 8; it keeps each blob centred under its caster, as a contact shadow, rather than shifting it along the sun.
- **A projected shadow** (`shadow_draw_projected_at()`) is `shadow_draw_projected()` onto the horizontal plane at the ground's height under the caster: exact on level ground at any height; on a slope its uphill part sinks into the ground and its downhill part hangs above it, past an edge in the air ([MODELS.md](MODELS.md#on-sloped-ground) says why and what would change that). Use blobs on slopes. Like the pinned call it drops a triangle with a corner behind the eye's plane: `shadow_draw_projected_at_auto()` clips it instead ([below](#long-shadows-beside-the-camera)).
- **`shadow_draw_grounded(cam, light, &caster, &cfg)`** does both by `ShadowConfig.mode` (a caster without a mesh is a blob in either mode), and **`shadow_ground_draw_scene(scene, &cfg)`** is `scene_draw_shadows()` on the ground (call one of the two passes, not both); `shadow_ground_casters()` is its loop, for a pass of the game's own.

A round blob is the config's `.sides`: build the config with `SHADOW_GROUND_CONFIG()` in `on_init`, where the collision world exists (`.ctx` is what the finder reads: without it every caster falls back to the floor's square), for example `ground = SHADOW_GROUND_CONFIG(.find = shadow_ground_world, .ctx = &scene->collision, .sides = 8);`, or copy one and set the field, as the Tiny3D example's cost meter does for its octagons:

```c examples/t3d/example_check.c
                round_ground = *w->ground;
                round_ground.sides = 8;
                shadow_draw_blob_ground(cam, light, &c, g, &round_ground);
```

A config filled field by field keeps the toolchain's pattern (0xFE) in the fields it skips: `.sides` above the maximum is clamped, and `.blend` (0xFEFEFEFE, no readable blend) draws the casters hard; debug builds log each once.

The Tiny3D example's ramp is a height field in the scene's world; its shadows find it there:

```c examples/t3d/example_world.c
    ramp_collider = collision_add_heightfield(&scene->collision, &ramp, COLLISION_LAYER_ENV, COLLISION_LAYER_ALL, NULL);
    ground = SHADOW_GROUND_CONFIG(.find = shadow_ground_world, .ctx = &scene->collision);
```

and its shadow pass, after the floor and the ramp's own triangles:

```c examples/t3d/example_world.c
    shadow_begin(cam, light);
    // Every scene object with SCENE_OBJ_CASTS_SHADOW on the ground under it:
    // the ramp where it is (a height field in the scene's world), else the floor
    shadow_ground_casters(scene, cam, light, &ground);
```

| `ShadowGroundConfig` field (`SHADOW_GROUND_CONFIG(...)`) | Default | What it sets |
|---|---|---|
| `.find`, `.ctx` | `NULL`: no finder, the floor plane only | the ground under a caster; `shadow_ground_world` with `ctx` = the `CollisionWorld` (`&scene->collision`) |
| `.mask` | `COLLISION_LAYER_ENV` | handed to the finder: `shadow_ground_world()`'s layers of ground. Keep colliders that are not ground (a model's own boxes) on other layers |
| `.reach` | `SHADOW_GROUND_REACH_DEFAULT`, 16 | the ground is looked for at or below the caster's `position.y` + this: a caster standing a little in the ground (its base on a slope) still finds it, a box top higher above it (its own collider, a roof) does not |
| `.lift` | `SHADOW_GROUND_LIFT_DEFAULT`, 1 | world units along the ground's normal: against the depth test with the ground's triangles, and on a curved ground how far a blob's corners may sink |
| `.shrink` | 0 | 0..1: a blob at `SHADOW_BLOB_MAX_HEIGHT` is (1 − shrink) of its size (0: the floor blob's rule, the size up to the cut-off) |
| `.floor_fallback` | `true` | where the finder finds nothing: the floor plane (`shadow.h`), or no shadow |
| `.sides` | `SHADOW_GROUND_SIDES_DEFAULT`, 4 | a blob's corners: 4 (anything below 5) the square, 2 triangles; 5 to `SHADOW_GROUND_MAX_SIDES` (12) a round blob of that many corners, n − 2 triangles (8: an octagon, 6) |

**Depth.** Ground shadows want `SHADOW_DEPTH_OFFSET` (the default): lifted along the normal, tested as usual. In the decal mode (`floor_shadow_decal()`) they show only where a surface lies in their own plane (the floor, a planar ramp drawn at their height), never on a curved ground. A terrain drawn without a depth bias of its own (the floor has `FLOOR_Z_BIAS`) relies on `lift` alone: 1 world unit is several depth steps at the engine's camera at a few hundred units (about 0.15 to 0.4 units a step from 300 to 1,000 units away with its near plane of 20); the example's ramp shows no fighting in ares from about 350 units [ares, T5b]. Raise `lift` for ground seen from farther away.

**Cost** per caster, measured on the console (Analogue 3D, the Tiny3D example's tour, `T3D_SHADOW_COST` rows; BENCHMARKS.md "Phase 4 · T5b"): the floor blob 38 µs (`shadow_draw_blob()`, pinned), a blob on given ground 37 µs (`shadow_draw_blob_ground()`, cold code), a blob with the ground found in the collision world 60 µs (`shadow_draw_grounded()`; the ground query alone 7 µs in the example's world of five colliders), a projected proxy of 42 triangles 249 µs on the floor and 254 µs onto another plane (the copy of the lighting with the plane moved): 11 µs per drawn shadow triangle. A model's caster adds 16.5 µs of arithmetic (`model_shadow_caster()` with a turned matrix). Against a 60 FPS frame's 13.3 ms (the 80 % rule) sixteen grounded blobs are 1.2 ms (9 %), against a 30 FPS frame's 26.7 ms 5 %. The ground query grows with the world: `walker_ground()` looks at every collider on the mask's layers. A round blob draws 6 triangles where the square draws 2: on the console (the sitting of the E2 review round, `T3D_SHADOW_COST` net µs) an octagon on the ramp costs 89.0 µs against the square's 43.5 (`blob_round`, `blob_ground`), 45 µs more, the four triangles at 11 µs; its corners take one sine and one cosine a blob. In that sitting the square cost 2.5 µs more than the pinned floor blob (41.0), where T5b's had it 0.9 µs under: the square then shared the round blob's code path; since the E2 review's third round it has its own again (its four corners, two triangles, its own small frame). E2's final sitting read the square 46 µs on given ground against the pinned floor blob's 41 µs, and a round blob 95 µs (BENCHMARKS.md "Phase 4 · E2").

**Why cold, and what a layout stage would change.** `shadow.c` is pinned by object file name, so this code lives in `shadow_ground.c`, unpinned: a blob on the ground costs its two triangles plus a cold call, and on the console it costs about what the pinned floor blob does: 37 against 38 µs in T5b's sitting, 46 against 41 µs in E2's final one. The difference moves with where the linker puts the cold code, from one link to the next (placement, not work: compare within one sitting). A layout stage could (a) give `shadow_draw_projected()` a plane of any normal (its shear matrix built from the plane's normal and height instead of `floor_y`: a few instructions per caster, none per vertex), which would lay projected shadows into slopes; (b) take a per-caster ground into the pinned blob and pin `shadow_ground_casters()` beside `scene_shadow_casters()` (`ENGINE_HOT_HEAD`), which would save the cold call per caster; (c) neither needs `LightConfig`, `ShadowCaster` or `SceneObject` to change size if the plane travels as an argument. (a) is one of the items Phase 4 leaves for its layout stage, and a soft (textured) blob one it leaves for later: [RENDER_PATHS.md](RENDER_PATHS.md#what-is-not-built-and-the-rule-until-it-is). A soft blob without a texture exists since SH1 ([below](#soft-blobs)).

### Blended shadows

`render/shadow_ground.h` (Phase 4 SH1, an exploration the owner asked for after touring the valley at a low sun: "the shadow casts a HARD black shadow which doesn't always look right"). `shadow_begin()` draws every shadow in one opaque grey that replaces the ground under it; a **blended** pass darkens what is there instead, so the ground's texture, its baked light and its colour show through the shadow. The RDP's blender draws

    colour x a + framebuffer x (1 - a)        (RDPQ_BLENDER_MULTIPLY)

with the pass's colour black (or a tint) and `a` the shadow's **strength**: the ground keeps 1 − a of its brightness. Nothing of `shadow.c` changes: its draw functions set no mode of their own, so cold calls between them switch what their triangles do. The hard grey stays the default everywhere; a game opts in per pass or per group of casters.

| Call (`shadow_ground.h`) | What it does | RDP commands |
|---|---|---|
| `shadow_pass_blend(light, &blend)` | after `shadow_begin()`: the pass's triangles blended, the colour `blend.tint` with the strength as its alpha; Z read; Z written with `blend.once`. Every draw function of `shadow.h` and `shadow_ground.h` draws in it, `shadow_draw_blob_soft()` aside | one batch of mode changes (`rdpq_mode_begin()` … `_end()`: a pipe sync, `SET_COMBINE`, `SET_OTHER_MODES`) and a `SET_PRIM_COLOR` |
| `shadow_pass_soft(light, &blend)` | the soft blobs' mode: as above, the alpha of each pixel the strength times the triangle's own (shade) alpha, no Z written. Only `shadow_draw_blob_soft()` draws in it | the same |
| `shadow_pass_hard(cam, light)` | back to the grey: `shadow_begin()` again | a standard-mode reset and three mode changes, as at the pass's start |
| `shadow_draw_blob_soft(cam, light, &caster, &ground, &cfg)` | a soft blob ([below](#soft-blobs)) | its shade triangles |
| `ShadowGroundConfig.blend` | `NULL` (the default): hard, bit for bit as before SH1. Set: `shadow_ground_casters()` and `shadow_ground_draw_scene()` blend their casters by it (with `.soft` in `SHADOW_BLOB` mode, every blob soft, the floor's too), and leave the pass blended. A pointer that cannot be a blend (not 4-aligned, outside RDRAM) is never read: the casters drawn hard, logged once in debug builds | one batch, two with `.soft` |

`ShadowBlend` (build it with `SHADOW_BLEND(...)`, the defaults then the fields named; debug builds log once a blend whose flags hold a byte other than 0 or 1, the sign of one filled field by field, and every build reads such a byte as set):

| Field | Default | What it sets |
|---|---|---|
| `.strength_lo`, `.strength_hi` | `SHADOW_BLEND_STRENGTH_LO_DEFAULT` 0.25, `_HI_DEFAULT` 0.85 | the strength at `ShadowConfig.darkness` 0 and 1, a straight line between: **Shadow Dark keeps its meaning**. The demo's Light, Medium and Dark (0.3, 0.6, 0.9) leave 57 %, 39 % and 21 % of the ground's brightness, where the hard grey is RGB 33, 21 and 9 whatever lies under it. `shadow_blend_alpha()` (`shadow_ground_calc.h`, host-tested) is the arithmetic |
| `.tint` | black | the colour the ground is drawn toward: black darkens it alone; a dusk blue (`{8, 8, 24}`) would tint it (the blend adds tint × a, which lifts very dark ground slightly) |
| `.once` | `false` | Z written by the pass, so a second triangle of the same plane over a pixel fails the depth test ([Overlaps](#overlaps), with what it does and does not do). `SHADOW_DEPTH_OFFSET` only: with decal shadows it is ignored (debug builds log it once) |
| `.soft` | `false` | the scene-level calls draw their blobs soft |
| `.soft_core` | `SHADOW_BLEND_SOFT_CORE_DEFAULT` 0.5 | a soft blob's core, at full strength, as a part of its radius (0: a cone; at most `SHADOW_SOFT_CORE_MAX`, 0.9). Read by `shadow_pass_soft()` (the one place it is set): every soft blob drawn in that pass has it |
| `.casters` | `shadow_ground_casters_blend` (`SHADOW_BLEND()`); `shadow_ground_casters_fade` (`SHADOW_BLEND_FADED()`, SH2) | not set by hand: the scene-level calls' blended loop, named here so that a game that never builds a blend links none of the blend code ([its size](#what-it-costs)), and one that never builds a faded blend none of the fade code. `shadow_ground_casters()` calls it only when it lies in the program's code (between libdragon's `__text_start` and `__text_end`): a blend filled field by field instead of with the macros (a zeroed one, or one holding the toolchain's 0xFE pattern) has its casters drawn hard, as if the config had none, and debug builds log it once; never no shadows |
| `.fade_start`, `.fade_end` | 0, 0: off | the fade by distance (SH2, [below](#fade-by-distance)), **set with `SHADOW_BLEND_FADED(start, end, ...)`**: the scene-level calls' casters at full strength up to `fade_start` world units from the camera, fading in a straight line to none at `fade_end`, none past it. A band put into a blend built with `SHADOW_BLEND()` is ignored by the scene-level calls (its `.casters` is the plain blended loop): the clipped calls log it once in debug builds, the plain ones say nothing (their code is SH1's, left as it was). A band filled with the 0xFE pattern reads as off (a negative end) |
| `.pass`, `.fade` | `shadow_pass_blend`; `NULL` (`shadow_pass_fade` with `SHADOW_BLEND_FADED()`) | not set by hand: the pass and fade calls of the blend, reached through it by the clipped scene-level calls ([below](#long-shadows-beside-the-camera)), which therefore link no blend or fade code of their own |

A pass with a group of hard casters and a group of blended ones (the owner's "by choice, per object": per group, since a switch is a mode change, not free per caster):

```c
#include "../render/shadow_ground.h"

static const ShadowBlend soft_dark = SHADOW_BLEND(.once = true, .soft_core = 0.5f);

void my_shadows(const Camera *cam, const LightConfig *light, const ShadowCaster *hard, int n_hard,
                const ShadowCaster *blended, int n_blended, const ShadowCaster *blobs, const ShadowGround *ground,
                int n_blobs, const ShadowGroundConfig *cfg) {
    shadow_begin(cam, light);                        // hard: the grey, as always
    for (int i = 0; i < n_hard; i++) shadow_draw_projected(cam, light, &hard[i]);
    shadow_pass_blend(light, &soft_dark);            // the ground darkened, each pixel once per plane
    for (int i = 0; i < n_blended; i++) shadow_draw_projected(cam, light, &blended[i]);
    shadow_pass_soft(light, &soft_dark);             // soft blobs, their core soft_dark's: shade triangles, no Z written
    for (int i = 0; i < n_blobs; i++) shadow_draw_blob_soft(cam, light, &blobs[i], &ground[i], cfg);
    shadow_end();                                    // the next drawing sets its own mode
}
```

The Tiny3D example chooses its style from its Start menu (Options → Shadow Style) and hands the blend to the scene-level call through its ground config:

```c examples/t3d/example_world.c
static const ShadowBlend style_blend[SHADOW_STYLE_COUNT] = {
    [SHADOW_STYLE_BLEND] = SHADOW_BLEND(),
    [SHADOW_STYLE_ONCE]  = SHADOW_BLEND(.once = true),
    [SHADOW_STYLE_SOFT]  = SHADOW_BLEND(.once = true, .soft = true),
    [SHADOW_STYLE_FADED] = SHADOW_BLEND_FADED(FADE_START, FADE_END, .once = true, .soft = true),
};
```

**The engine's own caster loops.** `scene_draw_shadows()` and `instance_draw_shadows()` call `shadow_begin()` themselves, so nothing can come between it and their casters; their loops are public: `shadow_begin(cam, light); shadow_pass_blend(light, &b); scene_shadow_casters(scene, cam, light); shadow_end();` blends a scene's casters (`instance_shadow_casters()` the instance table's) without a change to pinned code. **SH1 did not try it** (neither the valley nor the example draws through these loops). The layout check then needs the game's part of the stack: in the game's `hot_game.py`, the `"shadow"` chain lists every function of the game between its `on_draw` and the loop (`CHAINS = {"shadow": [["my_draw", "my_shadows"]]}`, `my_shadows` the function that calls `scene_shadow_casters()`); `tools/hot_data.py` adds the engine wrapper's frame (`scene_draw_shadows`, 56 bytes in the debug build; `instance_draw_shadows` 48) on top, so its model of the loop's stack is that much deeper than the real one, never shallower. `shadow_ground_draw_scene()` takes the blend in its config.

**Depth.** libdragon switches the RDP's standard Z mode to its "transparent" one whenever the blender is on (`rsp_rdpq.inc`, "ZMODE OPAQUE/TRANSPARENT SWITCHING"): its test passes a pixel only strictly in front of the depth stored, without the opaque mode's tolerance of a surface's slope. A blended shadow therefore needs its lift (`ShadowConfig.offset`, `ShadowGroundConfig.lift`) at least as much as a hard one; the valley's 3 and 4 units and the floor's `FLOOR_Z_BIAS` hold in every view [ares, SH1].

**Fog.** Shadows are drawn unfogged, after the fogged ground. A blended shadow darkens the fogged colour, the fog's share included, so a shadow deep in fog is a darker patch where it should fade: lighter than the hard grey, which replaces the fog entirely, but not right. Keep shadows within the fog's near distance (the valley's reach 24 units, inside Dusk's 1,600-unit fog start), or lower the strength with distance: since SH2 that is a blend built with `SHADOW_BLEND_FADED(start, end)`, or `shadow_pass_fade()` per caster, one `SET_PRIM_COLOR` before its draw ([Fade by distance](#fade-by-distance)).

#### Overlaps

Where two blended triangles cover a pixel, it is darkened twice (0.61 → 0.85 of its brightness gone at Medium). A blob is one polygon and never overlaps itself; a **convex** projected proxy does not either: its sunlit faces cover its shadow exactly once (the valley's gate posts, one box each: their long Sunset shadows are exact with the plain blend). A proxy of **several pieces** does: the shadows of the valley's lantern (shaft, lamp, roof) overlap where one piece's shadow ends inside the next one's, two darker patches along each shadow; the Tiny3D example's lantern proxy (42 triangles from Blender) shows several. Two casters' shadows crossing overlap too.

- **Plain** (`.once = false`): accept it. The patches are the size of the junctions; at Light they barely show, at Dark they read as bands.
- **Once per pixel through the Z-buffer** (`.once = true`): all of a caster's projected triangles lie in one plane; the pass writes Z, and the blender's strict depth test (above) should fail a second triangle of that plane. **It does only where the rounding between two triangles is smaller than what the depth buffer drops.** The RDP stores depth compressed (14 bits for an 18-bit value, a 3-bit exponent: up to 6 low bits dropped near the camera, 2 at depths of 0.94 to 0.97, where both scenes below draw their shadows), and two triangles of one plane compute a pixel's depth with different rounding (the RSP's setup of each triangle, its vertices snapped to a quarter pixel): an error that grows with how fast depth changes from one pixel to the next, which for ground is the faster the lower the eye. In the Tiny3D example (an eye about 200 units over the floor, looking down at 40°) the lantern's overlaps disappear but for streaks of speckle [ares, SH1, `t3d_style_once_projected`]; in the valley's gate view (an eye 115 units over the ground, lines of sight a few degrees down) nothing changes against the plain blend: the later triangle is in front every time [ares, SH1, `sunset_once`]. Crossing shadows of two casters darken once only where they lie in one plane (level ground at one height). The written depth also stays for what is drawn after the shadows in the frame: something within the lift above a shadowed ground (a firefly near the grass) is hidden there. What was drawn before the shadows (the lanterns themselves) is not affected: the shadow is depth-tested against it and writes nothing where it fails.
- **Stacked pieces** (the valley's style 4; game code, `src/scenes/valley_fx.c`): each convex piece of the proxy a mesh of its own, projected by its own call, the highest piece first and each piece's plane `SHADOW_PIECE_STEP` (1.5 units) below the one drawn before it, with `.once`: a lower piece's triangle is behind a higher one's plane by more than the rounding, so it fails wherever a higher piece drew. In ares every junction then darkens once, in the gate's view at Sunset and in the lanterns' view: one even shadow per lantern, the path's texture through it [ares, SH1, `sunset_stack`, the stacked ROM's `lanterns` view]. Its price: the pieces' planes are 1.5 and 3 units higher, so near the eye the roof's part of the shadow sits a pixel or two off the lamp's (parallax); two more projection calls per lantern (the pass at the gate at Sunset 3,763 µs against 2,806 for the soft style's one call per lantern, ten more calls: about 95 µs a call in ares, the projection's matrices, its culling and the copy of the lighting). The technique needs no engine change: a game splits a proxy into convex pieces and projects them highest first, `lift` growing by the step. Crossing shadows of two casters still overlap (their planes coincide).
- **Stacked by depth** (the valley's style 5; game code, `src/scenes/valley_fx.c`): the pieces as in the stacked form, highest first and with `.once`, but all on the lantern's own plane; each is drawn `SHADOW_PIECE_DEPTH` (2·10⁻⁴ of the 0..1 depth range, about 52 of the RDP's 18-bit depth steps) nearer than the piece after it, by lowering `ShadowConfig.depth_bias` in the light copy the pass projects with (the scene's bias − 4·10⁻⁴ for the roof, − 2·10⁻⁴ for the lamp, the bias itself for the shaft) and putting it back before the next caster. `shadow.c` reads the bias when it projects, so nothing pinned changes. A later piece then fails wherever an earlier one drew, as in the stacked form, and without its parallax: in ares the gate's lanterns at Sunset show one even shadow each with the plain blend's outline [ares, SH1, `sunset_depth`; the stage's pictures `gate_path_styles.png`, `junction_blend_stack_depth.png`]; the RDP validator is clean with it past its first frame. It costs what the stacked form costs (3,775 µs against 3,763 at the gate at Sunset). The margin is a measured guess, not a rule: a view whose depth noise between two triangles exceeds it lets the overlaps through again (only the valley's views were tried), and the bias works as more lift does: a surface lying that close above the ground in depth is drawn over by the shadow. Near the eye it is not quite clean: in the valley's lanterns view, the lantern a few units from the camera, two or three single pixels inside its shadow darken twice, where the depth noise beat the margin; the stacked form has none there and its parallax instead [ares, SH1, the `VALLEY_SHADOW=4` and `=5` ROMs' `lanterns` pictures]. Of the forms here it keeps the shadow's true outline and removes the overlaps but for such pixels, for two calls more per caster.
- **One polygon per piece** (the brief's third form: each piece's shadow as its convex outline, a fan, computed on the CPU): fewer triangles, no overlap inside a piece, but a convex piece's sunlit faces do not overlap anyway; it does not remove the overlap between pieces, which is the one seen. Not built.

#### Soft blobs

`shadow_draw_blob_soft()`: the blob `shadow_draw_blob_ground()` would lay (its place, size, cut-off with height, `.sides` and `.lift`), drawn as shade triangles (`TRIFMT_ZBUF_SHADE`) whose alpha is 1 inside a core and falls to 0 at the rim, in `shadow_pass_soft()`'s mode, whose combiner multiplies that alpha by the strength (`(SHADE − 0) × PRIM + 0`, colour `PRIM`). No texture, no TMEM, one cycle. A cone (`.soft_core = 0`) is a fan from the centre, one triangle a side (an octagon 8; it averages a third of the strength over its area); with a core it is the core's polygon and a ring to the rim (an octagon 6 + 16 = 22 triangles: `shadow_soft_triangles()`). On a 16-bit framebuffer the ramp shows steps of the 5-bit colour, softened by the ground's own texture. No Z is written (a faint rim would otherwise hide a later shadow there). The scene-level calls draw every blob soft in `SHADOW_BLOB` mode with `.soft` set, the floor's fallback blob included (as a soft blob on the floor plane: the pinned square stays flat).

#### What it costs

**CPU per call** in ares (the Tiny3D example's tour, `T3D_SHADOW_COST` rows, net of the caster's own arithmetic; the final tree's run; in brackets the run before the file's rename, the same code linked with `shadow_ground_blend.o` before `shadow_ground.o`, so the difference between them is placement ([below](#what-it-costs)); ares is about 1.6 to 2 times slower than the console here, so compare within the table) [ares, SH1]:

| Kind | Hard | Blended | |
|---|---|---|---|
| square blob on given ground (2 triangles) | 66.3 µs (80.1) | 64.5 µs (80.7) | the same code: the mode is set once per pass |
| octagon blob (6) | 159.7 µs (174.6) | 155.6 µs (170.2) | |
| projected proxy onto a plane (21.8 drawn of 42) | 483.2 µs (485.7) | 484.4 (488.0); once 479.8 µs (483.6) | |
| soft octagon, a cone (8 shade triangles) | – | 225.1 µs (223.2) | |
| soft octagon with a core of 0.5 (22) | – | 455.1 µs (455.3) | |
| a switch there and back (`shadow_pass_blend()` + `shadow_pass_hard()`) | 21.4 µs (17.5) | | one batch and a colour, then a standard-mode reset and three changes |

So blending costs nothing per caster (the two links differ by up to 20 % on the blobs, in both columns alike: placement of cold code, with the T5b code byte for byte the same); a switch costs 7 to 12 µs of CPU each way in ares; a soft blob costs what its triangles do: a cone 1.3 to 1.4 times a flat octagon, a core 2.6 to 2.9 times (the fix round's soft blob, with one call to the quad or polygon builder and the core from the pass, is 5 % cheaper than the first round's: 223 and 455 against 238 and 479 µs). In the valley's gate view at Sunset (8 shadows, 7 projected) the shadow pass took 2,455 µs hard, 2,487 blended, 2,487 once, 2,806 soft (its one blob with a core), 3,763 stacked by height and 3,775 by depth [ares, SH1, the light check's `VALLEY_LIGHT` rows of the final tree's `VALLEY_SHADOW=4` run]; runs of other builds differ by up to 5 %, the styles within a run by what their work adds.

**On the console** (Analogue 3D, 2026-12-06; [BENCHMARKS.md](BENCHMARKS.md), "SH1: blended shadows") [console, SH1]: per call in the example's tour, a square blob on given ground 43.4 µs hard and 40.2 blended, an octagon 93.0 and 86.0, a projected proxy of 21.8 drawn triangles 261.3 and 264.0 (254.7 with `.once`), a soft cone 136.9 (1.5 times the flat octagon), a soft blob with a core 251.6 (2.7 times), a switch to blended and back 15.1 µs. In the valley's gate view at Sunset, one ROM: the shadow pass 1,226 µs hard, 1,248 blended, 1,246 once, 1,427 with soft blobs, 1,833 stacked by height, 1,845 by depth; every style at 60 FPS in all thirteen views, the worst view's span unchanged. Against the frame (13.3 ms of CPU at 60 FPS by the 80 % rule, 26.7 at 30): blending a pass is 0.02 ms; projecting the gate view's lanterns piece by piece costs 0.4 ms.

**Code.** `shadow_ground_blend.c` is linked only by a game that calls its functions or builds a `ShadowBlend`; the Tiny3D example links 5,632 bytes of it in its release build (6,240 debug): the pass's modes 896, the blended casters' loop 256, the soft blob 4,480 (`blob_soft()` 3,360 with its own inlined copy of `shadow_ground_calc.h`'s quad and polygon, `soft_blob()` 736, `grounded_soft()` 384), and 112 bytes of data; each of `shadow_pass_blend()`, `_soft()`, `_hard()` 32 bytes more, `shadow_draw_blob_soft()` 96. Sharing the quad and polygon with `shadow_ground.c` would make them out-of-line calls of the T5b blob too, changing its code, which SH1 leaves as it was. A build that blends nothing links none of it: the demo without `VALLEY_SHADOW` is its base byte for byte in code and data [SH1, the link maps].

**Static RAM: up to a 16 KB step.** In a build with Tiny3D the code in front of the model block is padded to a fixed I-cache colour ([RENDER_PATHS.md](RENDER_PATHS.md), "Static RAM comes in steps"), so code that outgrows the pad takes 16 KB of static RAM at once. The blend code's 5.6 KB did both times it was linked: the Tiny3D example 684 → 700 KB, the demo's release build with `VALLEY_SHADOW` 988 → 1,004 of 1,024 KB [CI budgets, SH1]. A Tiny3D game should count on the full 16 KB unless its own pad has the room; a build without Tiny3D pays about the code's size.

**Placement: what linking it moves.** Unpinned code costs what its I-cache lines let it cost, and linking the blend code moves the unpinned code linked after it. The file is named `shadow_ground_blend.c` so that it links after `shadow_ground.c`: the T5b functions (`shadow_draw_grounded()`, `shadow_draw_projected_at()`, `shadow_draw_blob_ground()`, `shadow_ground_world()`, the projection helper) keep their addresses in a game that blends (the Tiny3D example's tour ELF against the base's) [SH1]. Under its first name, `shadow_blend.c`, it linked before them and moved them 6 KB, `shadow_draw_projected_at()` onto the pinned projection's own lines, and the example's hard cost rows rose 3 to 24 % on the console with their code byte for byte the same [console, SH1 sitting 1, the orchestrator's]; in ares the rename took the same hard rows from 80.1 to 66.3 µs (a blob on given ground), 115.9 to 95.2 (a grounded blob) and 174.6 to 159.7 (an octagon), with no code changed [ares, SH1]. What still moves is everything linked after it: the rest of `render/` and the engine's later directories (`text_draw()` 6.8 KB in the example) and the game's own code (the example's cost meter, `example_check_shadows()`, 7.7 KB, onto the lines of `sinf()`, `cosf()` and the pinned projection, which its rows call). So a per-call cost of unpinned code measured in a build that blends is compared with builds that blend, not with the base: the example's hard rows of the tree with the blend code are not T5b's.

**RDP** (not measured in ares; estimated from the console's per-screen figures in [MATERIALS.md](MATERIALS.md#8-costs)): a blended pixel reads the framebuffer, as a translucent surface does: a screen of it costs 2.44 ms against 1.86 for an opaque one, +0.58 ms. The hard shadow is a flat fill with Z read and no Z write, at most the opaque figure. In the valley's gate view at Sunset, the long posts' shadows and seven lanterns' cover about 6 % of the screen (the pixels that differ between the hard and the blended picture, about 4,500 of 76,800) [ares picture, SH1]: blending them costs about 0.06 × 0.58 = 0.035 ms of RDP time; writing Z (`.once`) adds a depth write per pixel on the same 6 % (no class of MATERIALS.md measures it; at most another 0.03 ms on that share); a soft blob's shade interpolation is free in one cycle. **Measured on the console the blend costs more than that estimate: +0.18 ms of RDP time at the gate (8.53 → 8.71 ms), +0.17 at the fireflies view, +0.04 to +0.07 where a few lantern shadows are in view, and nothing measurable for writing Z or for the soft blobs** [console, SH1]. Budget a blended pass at 0.2 ms of RDP time for shadows that cover a sixteenth of the screen.

#### What needs pinned code (a layout stage's list)

- **A projected shadow that fades toward its far end** (the long Sunset shadows lighter where they end): per-vertex alpha in `shadow_draw_projected()`. The scratch `shadow_scr` from 3 to 7 floats a vertex (X Y Z R G B A for `TRIFMT_ZBUF_SHADE`; its pinned hot part from 1.5 KB to 3.5 KB of D-cache, `tools/hot_data.py`'s `HOT_PREFIX`), each vertex's alpha one multiply-add of its height over the plane (the shear already has it), the soft combiner for the pass. Per triangle the shade format adds the RSP's shade setup and four floats a vertex to the command: about the difference between a soft cone's triangle and a flat one's above, a third more CPU per triangle by the ares figures, plus 2 KB of pinned data.
- **The engine's caster loops blended by a setting** (`ShadowConfig` cannot carry it: `LightConfig` is 216 bytes by assert): a blend argument to `scene_draw_shadows()` / `instance_draw_shadows()`, or a hook after their `shadow_begin()`. Not needed: their loops are public (above).
- **A round or soft floor blob in `shadow_draw_blob()`**: the floor fallback draws the pinned square; the scene-level calls draw a soft one in cold code instead.
- **Overlaps removed for any proxy**: a per-caster silhouette (the union of the pieces' outlines, on the CPU) or a stencil the RDP does not have; neither needs pinned code, both are more than this exploration built.
- **The pinned projection clipping its own triangles** (SH2 built the clipped projection as cold code, [below](#long-shadows-beside-the-camera)): every projected shadow would then be whole without the `_auto` call's test. The pinned loop has no room for the clipper's code (the shadow phase's I-cache span) or its corners.

### Long shadows beside the camera

`render/shadow_ground.h` (Phase 4 SH2; cold code in `shadow_ground_clip.c`, the clipper in `shadow_clip_calc.h`). `shadow_draw_projected()` (pinned) projects each vertex of the proxy and **drops every triangle that has a corner behind the eye's plane** (clip w under 1) **or outside the guard band** (`ENGINE_GUARD_*`, 1,024 pixels around the screen). It does not clip. A shadow lying wholly in front of the camera loses nothing, but a long one that runs from in front of the camera to beside or under it loses each triangle that reaches back past the eye, and a convex proxy such as a post has few, long triangles: in the valley a gate post's Sunset shadow, seen standing beside the post, is missing entirely, and walking through the gate it disappears part by part. The owner saw it in every style (2026-12-07).

The clipped calls draw the same shadow with those triangles **cut** in clip space against the eye's plane (`w ≥ SHADOW_CLIP_W_MIN`, 1, the pinned code's plane) and against a band `SHADOW_CLIP_CUT_MARGIN` (32) pixels around the screen (Sutherland-Hodgman: a convex polygon of at most 8 corners, drawn as a fan). The same matrix `VP · S · model`, the same depth formula with the scene's `depth_bias`, the same faces: a triangle whose three corners are on screen is drawn exactly as the pinned code draws it (its corners projected once per vertex, a curved group's faces tested by their winding on screen), and a triangle that must be cut, which has no winding on screen, is tested by its own corners against the sun (their cross product under the model's normal matrix, what the winding tells of a triangle in front). Triangles go to the RDP as `TRIFMT_ZBUF` in whatever mode the pass is in: hard, blended, `.once`. Cut corners lie inside the band: the RDP walks every scanline of a triangle, on screen or not, and a corner cut at the guard band's edge would leave it a thousand lines to walk below the screen. **The same band decides and cuts** (a triangle with every corner inside it is drawn as it is, one with a corner outside it is cut against it), and an edge is always cut from its corner inside a plane toward the one outside, whichever order a triangle lists them in: two triangles that share an edge cut it at the same points to the last bit, so the cut leaves no crack and no pixel drawn twice along it, which a blended pass would show as a dark line (`tests/host/test_shadow_clip.c`, `test_shared_edge`: 6,000 random triangles, each cut in both windings, give the same corners bit for bit; the cut of an edge depends on its two corners alone).

| Call | What it does |
|---|---|
| `shadow_draw_projected_auto(cam, light, &caster)` | **the one to use**: `shadow_draw_projected()`'s shadow (the floor plane, `ShadowConfig.floor_y`), through the pinned call when the shadow of the caster's bounding sphere (the mesh's bounding sphere under its matrix, the sphere the pinned code culls with, cast along the sun onto the plane: a flat ellipse) lies wholly in front of the eye's plane and inside the guard band, else through the clipped path. A jump to the pinned call: the stack under the projection is the caller's own |
| `shadow_draw_projected_at_auto(cam, light, &caster, plane_y, lift)` | the same for `shadow_draw_projected_at()`'s plane (`plane_y`, lifted `ShadowConfig.offset + lift`) |
| `shadow_draw_projected_at_clip(cam, light, &caster, plane_y, lift)` | always the clipped path: after a decision of your own (below), or as a test |
| `shadow_clip_test_prepare(&t, cam, light)`, `shadow_clip_test_needs(&t, &center, radius, plane_y, plane_lift, slack)` | the `_auto` calls' test, prepared once for a camera and a sun (five planes, five square roots) and asked per caster (a few multiplications): `center` and `radius` the caster's world bounding sphere, `plane_y` and `plane_lift` the plane as `shadow_draw_projected_at()` takes it (`plane_lift` = `ShadowConfig.offset + lift`), `slack` how far the drawn plane moves up or down between the calls the answer is for (0 for one call). True: the clipped path; true as well, before any arithmetic, for a value that is not finite or larger than `SHADOW_CLIP_INPUT_MAX` (10⁶) or a radius below 0, and the slack's sign means nothing. `ShadowClipTest` is 112 bytes: keep it with the frame's other state. The `_auto` calls prepare it on every call: a loop over many casters prepares it once and asks per caster, and a camera at rest need not ask again: key the answers on everything the test reads, the view-projection, the sun, each caster's plane height, `ShadowConfig.offset` with the lift, and the slack (the valley keys the view-projection, the sun and its style, whose slack it is; its planes and offset are constants) |
| `shadow_draw_grounded_clip(cam, light, &caster, &cfg)` | `shadow_draw_grounded()` with its projections through the `_auto` calls (its blobs as it draws them), the same return value |
| `shadow_ground_casters_clip(scene, cam, light, &cfg)`, `shadow_ground_draw_scene_clip(scene, &cfg)` | the scene-level calls with every projection through `shadow_draw_grounded_clip()`; `cfg->blend` blends them and the band of a `SHADOW_BLEND_FADED()` blend fades them, as in the plain calls. They reach the blend's pass and fade through the blend's own pointers (`.pass`, `.fade`), so a game whose shadows are all hard links no blend or fade code through them. In `SHADOW_BLOB` mode they are the plain calls |
| `shadow_clip_stats()` | counters since boot: `_auto` calls sent to the pinned path, calls that entered the clipped path (an `_auto` call sent there, and every `shadow_draw_projected_at_clip()`, those that then draw nothing included: no draw header, a low sun, a shadow out of view), triangles the clipped path cut and drew (every build; read the difference over a window) |

**The rule** of the `_auto` calls: the shadow of a sphere of radius r along the sun is a flat ellipse on the plane, and the lowest value of a plane's function over it is exactly its value at the ellipse's centre less r times the plane's normal under the projection's shear (`shadow_clip_calc.h` has the formula). The test is exact for the ellipse and so conservative for the shadow inside it: a shadow it sends to the clipped path may need no cut, and the clipped path then draws what the pinned call would; one it sends to the pinned path loses nothing. It asks against the pinned projection's own eye plane, w = 1 (`SHADOW_CLIP_PINNED_W`, `shadow.c`'s literal), whatever `SHADOW_CLIP_W_MIN` the cut uses, and it wants every plane's lowest value above 10⁻⁵ × (1 + the sum of the sizes of the function's terms at the centre) (`SHADOW_CLIP_TEST_EPS`): the test and the pinned path's `VP · S · model` both round in proportion to those terms, which a camera far from the origin makes large while their sum by the eye stays near 1 (in the host test with the eye 6,000 units out, 0 of 15,136 shadows the test lets through lose a corner through the pinned path's float chain; a margin on the value at the centre alone let 297 through). The sphere is `mesh_world_sphere()`'s, the local radius times the matrix's longest column: under a model matrix with shear (a non-uniform scale after a rotation) it does not hold the mesh, and neither does the pinned path's own cull. In the Tiny3D example every caster in front of the camera goes to the pinned path and draws the same triangles as `shadow_draw_projected_at()` (the cost rows' check). (SH2's first round tested the caster's sphere moved onto the plane against each row of the view-projection: also conservative, but it sent the valley's gate posts to the clipped path in views where nothing reached the camera.)

**A caster drawn in several calls** (a proxy in pieces at several lifts, as the valley's stacked style draws its lanterns) decides once: prepare the test once a frame, ask it once per caster with the whole proxy's sphere and a `slack` of half the spread of the pieces' planes (their plane in the middle of it), then call `shadow_draw_projected_at_clip()` or the pinned `shadow_draw_projected_at()` for every piece. The pieces' shadows lie inside the whole proxy's, so the answer holds for each; an `_auto` call per piece would prepare the test per piece and might send one piece to each path (the valley's first round of SH2 did, and with its fade's per-caster arithmetic it cost the shadow pass 0.1 to 0.5 ms more on the console in every view).

**Why the scene-level form is a pair of calls, not a field of `ShadowGroundConfig`:** the config's size is fixed by the builds that never ask for this (the valley's default build is byte for byte its base), so it has no room for a pointer, and a flag the plain calls honoured would link the clipper into every game that draws scene-level shadows. A game that never calls one of these links none of the file.

A pass of your own, the minimal form (it compiles against the engine's headers):

```c
#include "../render/shadow_ground.h"

// The scene's casters with mesh proxies: whole beside the camera
void my_long_shadows(const Camera *cam, const LightConfig *light, const ShadowCaster *casters, int n) {
    shadow_begin(cam, light);
    for (int i = 0; i < n; i++) shadow_draw_projected_auto(cam, light, &casters[i]);
    shadow_end();
}
```

and the scene-level form, in place of `shadow_ground_draw_scene(scene, &ground)` in `on_draw`: `shadow_ground_draw_scene_clip(scene, &ground);`.

**Limits.** The eye's plane is the pinned code's (w = 1), not the camera's near plane: a corner between the two is drawn at depth 0, as the pinned code draws it (on the ground under an eye at standing height such corners are off screen). The cut's plane, `SHADOW_CLIP_W_MIN`, may be lowered (above 0; the clipped path then also draws corners nearer than the pinned path does) but not raised past 1, where the clipped path would drop what the pinned path draws (a static assert). Blobs are not clipped: `shadow_draw_blob()` and `shadow_draw_blob_ground()` still drop a whole blob with a corner behind the eye or outside the guard band (a blob is small; it vanishes only when its caster is at the camera's side). A proxy of more than `SHADOW_CLIP_CACHE` (32) vertices has each triangle's three corners projected instead of each vertex once (about a third more work a triangle). The clipped path is cold code: its loop is wherever the linker puts it, so it sends its triangles to the RDP in batches of `SHADOW_CLIP_BATCH` (8): interleaved with the pinned `rdpq_triangle()` it shared I-cache lines with it and cost 26 % more in ares (859.5 against 680.2 µs a call). **Its stack** is outside the layout model (`tools/hot_data.py` models the pinned path's): the clipped call's frame is 640 bytes and the cut's, below it while a triangle is cut, 320 more (the debug build), about 1 KB under the caller's frame; `rdpq_triangle()` runs under the 640 alone, from the batch, the cut having returned. A custom `on_draw` that calls it from deep frames of its own should allow for that.

**Cost.** Per call in the Tiny3D example's tour (`T3D_SHADOW_COST` rows, net µs; 42-triangle lantern proxies on the ramp's level, 21.8 drawn), in ares and on the console, both with the code of this page [ares, SH2 fix round 2; console 2026-12-07, Analogue 3D, 3Dos 1.7.0 Unleashed+, [BENCHMARKS.md](BENCHMARKS.md), "SH2: shadows near and far"]:

| Kind | ares | console | |
|---|---|---|---|
| `shadow_draw_projected_at()`, pinned (`projected_plane`) | 462.4 | 254.1 | |
| `shadow_draw_projected_at_auto()`, every caster in front (`auto_projected`) | 503.0 | 272.5 | the pinned call plus the test prepared and asked, each call: 18 µs on the console. A game with many casters prepares the test once a frame and asks per caster (below) |
| `shadow_draw_projected_at_clip()`, nothing to cut (`clip_projected`) | 645.9 | 350.2 | the clipped path's own work: 1.40 times the pinned call's in ares, 1.38 on the console |
| the clip stop's lantern (2.5 times the size), its shadow under the camera: pinned | 312.7 | 170.6 | 7 triangles drawn, the rest dropped |
| the same through `shadow_draw_projected_auto()` (`auto_crossing`) | 855.9 | 488.6 | 15 drawn, 7 of them cut: the whole shadow, to the screen's bottom edge |

In the valley's state beside the gate post at Sunset (hard, `VALLEY_SHADOW=4`'s light check), the shadow pass took 817 µs with the clip off and 1,126 µs with it on: two casters went to the clipped path and six triangles were cut, the post's shadow drawn whole where it had been missing, and the RDP took 0.4 ms for it [console, 2026-12-07, `post_clip_off`, `post_clip_on`; in ares 1,541 and 2,008 µs]. Budget about 0.15 ms of CPU on the console for each caster whose shadow reaches under the camera. For the others the cost is the test: with the answers of casters that stand still kept while the view holds, as the valley keeps them, 12 to 13 µs a frame for eight projected casters, and 22 to 26 µs where a caster that turns is asked every frame [console, the valley's `clip_us`]; a camera that moves prepares the test and asks every caster every frame (45 to 97 µs in ares; not measured on the console). In the valley's views where the test sends casters outside the view to the clipped path (7 to 24 calls, nothing cut), the pass costs what it does with the pinned call or up to 0.11 ms less [console], which the example does not show: a property of that link, not of the path ([SHOWCASE2.md](SHOWCASE2.md#shadows-near-and-far-sh2-2026-12-07)).

**Code and static RAM.** `shadow_ground_clip.c` in the release demo built with `VALLEY_SHADOW` (which calls `shadow_draw_projected_at_clip()` and the test): 6.4 KB of code (the clipped projection 2.7 KB, the cut 1.6 KB with the clipper inlined, a corner 0.5 KB, its place on screen 0.4 KB, the test's preparation 0.5 KB and its checked question 0.5 KB, the rest 0.2 KB) and 1.3 KB of static RAM (`SHADOW_CLIP_CACHE` × 33 bytes, `SHADOW_CLIP_BATCH` × 36). The triangle being cut lives on the stack (above, "Its stack"). **Two steps of static RAM lie close in that build.** Its `.bss` ends 184 bytes before the heap's anchor (D47, [HARDWARE.md](HARDWARE.md)): raising `SHADOW_CLIP_CACHE` or `SHADOW_CLIP_BATCH` there takes the next 8 KB step (the first round's 1.7 KB did). And its code before the model block's padding ([RENDER_PATHS.md](RENDER_PATHS.md), "Static RAM comes in steps") has 160 bytes left before the next 16 KB step: SH2 takes 10,560 of the 10,720 bytes SH1 left (this file, the fade and the valley's own part; the checked question of the second fix round took 192), and the round's first build, with the valley's timers in release code, took the step (1,004 → 1,020 KB). A game near either step measures before it links this.

**What a game links.** Each part is reached only through the calls that need it: the `_auto` and `_clip` calls link `shadow_ground_clip.c` and nothing of the blend or fade files; the clipped scene-level calls reach a blend's pass and fade through the blend's pointers (`.pass`, `.fade`), so a game whose shadows are all hard links neither (the object's undefined symbols name no function of `shadow_ground_blend.c` or `shadow_ground_fade.c` [SH2, `nm -u`]); `SHADOW_BLEND()` links the blend file as SH1 did, and `shadow_pass_blend()` (8 bytes, named by `.pass`, linked after the file's other functions); `SHADOW_BLEND_FADED()` or a call of `shadow_pass_fade()` the fade file.

**Placement.** The file is named to sort after `shadow_ground_blend.c` (object files link in name order): in the Tiny3D example, which calls it, the functions of `shadow_ground.c` and `shadow_ground_blend.c` keep their addresses (`pass_mode()`, which now also marks the pass's full strength, grows by 8 bytes inside its 32-byte slot) [SH2, `nm` of the example's ELF against its base]. Everything linked after them moves: in the example's ELF, the fade file and the two pass calls (1.9 KB) move the 842 functions after them; in its tour, the clip, fade and cost-meter code move 1,016 functions by up to 14.2 KB. Compare a per-call cost of unpinned code in such a game with builds that link the same files.

### Fade by distance

`render/shadow_ground.h` (Phase 4 SH2; cold code in `shadow_ground_fade.c`). A caster that comes within a scene's shadow range casts at full strength from the first frame: walking up the valley, a lantern's shadow **appears** about two lanterns away. A hard shadow cannot fade: its grey replaces the ground whatever its alpha, so the only remedies are a longer range (more casters, more cost) or blending. **A blended shadow can**: its strength is the alpha of the pass's colour, so one `SET_PRIM_COLOR` before a caster's draw draws it lighter. In a soft pass the combiner multiplies each pixel's shade alpha by that same alpha, so a soft blob's rim fades with its core.

| Call or field | What it does |
|---|---|
| `shadow_fade_factor(dist2, start, end)` (`shadow_ground_calc.h`, pure) | the factor for a caster's squared distance from the eye: 1 up to `start`, 0 from `end`, a straight line in the distance between (one `sqrtf`, for a caster inside the band only). `end` 0 or below (or not finite): off, 1. A start past the end: a hard cut at the end |
| `shadow_pass_fade(light, &blend, factor)` | in a blended or soft pass: the pass's strength (the blend's, for `light->shadow.darkness`) times `factor` for what is drawn next. One `SET_PRIM_COLOR`, issued only when the rounded alpha differs from the one in force: every blended or soft pass starts at its full strength, whoever starts it (`shadow_pass_blend()`, `_soft()`, or the scene-level calls' blended loop), and a factor of 1 with the full strength in force costs one compare. False when nothing is left to draw: skip the caster. A `NULL` blend means `SHADOW_BLEND()`'s defaults, as `shadow_pass_blend(light, NULL)` takes it. Pass the blend the pass was set with. **Not in a hard pass**: there the blender is off, and the colour it issues (the tint at the faded alpha) would replace the grey |
| `SHADOW_BLEND_FADED(start, end, ...)` | a blend (the fields after the band as in `SHADOW_BLEND()`) whose band the scene-level calls (`shadow_ground_casters()`, `shadow_ground_draw_scene()` and their `_clip` forms) fade by: each caster's strength from its distance to the camera; a caster past `end` is skipped after the loop has built it (its position and matrix), before its ground is looked up or its shadow drawn; the pass left blended at its full strength. A band of 0, 0: off, the blended loop as `SHADOW_BLEND()` has it; so is one whose end lies past `SHADOW_FADE_MAX_DISTANCE` (10⁶ units: the squares stay far inside a float, and debug builds trap on a float overflow) |

The scene-level form is two numbers in the blend's macro, as the Tiny3D example's Faded style has them (full up to 250 units, none past 500):

```c examples/t3d/example_world.c
    [SHADOW_STYLE_FADED] = SHADOW_BLEND_FADED(FADE_START, FADE_END, .once = true, .soft = true),
```

A pass of your own fades each caster before its draw (it compiles against the engine's headers):

```c
#include "../render/shadow_ground.h"

#define MY_FADE_START 900.0f    // world units: full strength up to here
#define MY_FADE_END   1500.0f   // none from here: the range

static const ShadowBlend my_blend = SHADOW_BLEND(.once = true);

void my_faded_shadows(const Camera *cam, const LightConfig *light, const ShadowCaster *casters, int n) {
    shadow_begin(cam, light);
    shadow_pass_blend(light, &my_blend);
    for (int i = 0; i < n; i++) {
        const vec3_t d = vec3_sub(&casters[i].position, &cam->position);
        const float f = shadow_fade_factor(vec3_dot(&d, &d), MY_FADE_START, MY_FADE_END);
        if (!shadow_pass_fade(light, &my_blend, f)) continue;     // past the band: nothing to draw
        shadow_draw_projected_auto(cam, light, &casters[i]);
    }
    shadow_end();
}
```

**Limits.** The ramp is linear in the distance (a straight line, not a curve). A caster changes strength in steps of the alpha's 8 bits, each change a colour command; casters of one strength in a row share one. Where two faded shadows cross, the blended pass darkens twice as before, and with `.once` the first one drawn wins the overlap at its own strength. The switch a game makes between a blob and a projection (the valley projects its eight nearest casters) is a change of shape the fade does not hide: see the valley's account in [SHOWCASE2.md](SHOWCASE2.md#shadows-near-and-far-sh2-2026-12-07).

**Cost** per call in the Tiny3D example's `T3D_SHADOW_COST` rows (net µs, each caster a different strength, so a colour command every call): a faded square blob 77.7 against 62.6 blended, a faded projection 485.3 against 461.3, 15 to 24 µs for the distance, the root, the strength and its command [ares, SH2 fix round 1]; on the console 49.3 against 41.5 and 265.0 against 252.0, 8 to 13 µs [console, 2026-12-07]. The example's Faded style (soft blobs of its three scene casters, the band on) took the shadow pass 1,525 µs a frame against 1,456 for Soft without the band [ares, `T3D_PROFILE,faded,blob`]. A caster inside the band's start with the full strength in force costs the call's first compare. **The change is a call into cold code**, and where that code lies on the I-cache lines the projection uses next, the projection fetches them again: in the valley's link `shadow_pass_fade()` lies on the colours of `mat4_mul()` and `mat4_mul_vec3()`, and a faded caster costs 20 to 30 µs in ares and about 10 on the console, 21 to 39 µs a frame for 2 to 4 of them ([SHOWCASE2.md](SHOWCASE2.md#shadows-near-and-far-sh2-2026-12-07)). Draw the casters inside the band's start first and those in the band after them, so that the changes come in a row and none changes back (the valley does). **Code:** `shadow_ground_fade.c` is linked by a game that builds a blend with `SHADOW_BLEND_FADED()` or calls `shadow_pass_fade()`: about 1.9 KB in the release Tiny3D example (`shadow_pass_fade()` 0.9 KB of it, the colour arithmetic inlined), 18 bytes of static RAM; a game that never fades links none of it.

## The floor

`floor_draw(cam, light)` draws the engine's ground: by default a 10 × 10 checkerboard of light and dark grey tiles (0xB0 and 0x50 before lighting), 1,000 × 1,000 world units centred on the origin, at height `FLOOR_Y` (−100), untextured, 200 triangles when all of it is on screen. It is what the Showcase, the Legacy scene, the viewer and some benchmark kinds stand on.

- **Lighting.** The sun, the ambient and the specular are computed once per frame for the whole floor (normal straight up). Point lights are added per tile, at the tile's centre, so a light shows as a pool of lit squares.
- **Fog** is applied per tile on the CPU (`fog_blend_color()` at the tile's average depth): the grid shares its vertices between tiles, and per-vertex shade colours cannot give neighbouring tiles different checker colours.
- **Two paths.** With no point lights (`point_light_count` 0) and no fog, all light tiles are drawn with one colour and then all dark ones with another (2 colour changes a frame). Otherwise each tile gets its own colour, set only when it differs from the last.
- **Depth.** Z read and write. Its depth is pushed back by `FLOOR_Z_BIAS` (0.005, `floor.h`) so objects standing on it win against it; shadows in the decal mode (`floor_shadow_decal()`) add the same bias.
- **Collision.** The floor draws; it collides with nothing. Give a scene a ground collider whose top is at `FLOOR_Y` (the example in [SCENE_SYSTEM.md](SCENE_SYSTEM.md#scene-implementation)).

**Its colours at run time.** `floor_set_colors(light, dark)` sets the two tile colours before lighting (alpha ignored), `floor_get_colors(&light, &dark)` reads them (Wave 5 WC8, F16): a game recolours the floor per level or per scene. They are engine-wide state like the fog: `scene_init()` puts back the colours the game started with (the defines below, or what it set before its first scene) before every `on_init`, unless the scene sets `SCENE_INHERIT_FLOOR` ([SCENE_SYSTEM.md](SCENE_SYSTEM.md#what-a-scene-starts-from)). `floor_draw()` reads them once per call; they are 8 bytes of static data pinned with the floor's constants above the render stack (`hot_data.ld`, colour 0x1E40 part). The floor code grew by 48 bytes for them, and its per-tile path with point lights takes the colours from its stack frame where it had immediates (three loads per tile; in ares the Showcase's floor, point lights and fog on, measured 0.1–1.6 % slower).

```c
#include "../render/floor.h"

static void meadow_init(Scene *scene) {
    (void)scene;
    floor_set_colors(RGBA32(0x60, 0x90, 0x40, 0xFF), RGBA32(0x48, 0x70, 0x30, 0xFF));   // grass
}
```

**Configuring it.** The floor's plane, size and tiles, and the colours it starts with, are compile-time settings in one place, `src/render/floor.h` (Wave 5, finding F16), each guarded by `#ifndef`, so a game sets its own with `-D` in its `CFLAGS` and rebuilds everything (`make clean` first: the build does not track `CFLAGS`; a `#define` in one of the game's files would reach only that file, and the floor and the shadow plane would disagree): `floor_draw()` is pinned code, and a value read at run time would cost it per vertex. `lighting_init()` takes `FLOOR_Y` as the default `shadow.floor_y` and `SHADOW_BLOB_RADIUS_DEFAULT` (`lighting.h`) as the blob radius, so the shadows follow a moved floor.

| Define | Default | What it sets | Change |
|---|---|---|---|
| `FLOOR_Y` | `-100.0f` | the plane's height, and the default shadow plane (`lighting_init()`, `floor_shadow_decal()`) | any value; set your ground colliders' tops to it |
| `FLOOR_HALF_SIZE` | `500.0f` | half the side, world units | any value |
| `FLOOR_TILES` | `10` | tiles per side (2 triangles each) | it sizes the floor grid that `hot_data.ld` pins at D-cache colour 0x0700 (17 bytes per grid vertex, 11 × 11 today): one more tile per side pushes the shadow group's pad to the next 8 KB (about 8 KB of RAM); from 16 the grid reaches the floor phase's stack and `tools/hot_data.py` fails. Fewer tiles cost nothing |
| `FLOOR_LIGHT_R`, `_G`, `_B` | `0xB0` each | the light tiles' colour before lighting, 0–255: the default of `floor_set_colors()` | any value |
| `FLOOR_DARK_R`, `_G`, `_B` | `0x50` each | the dark tiles' colour: the other default | any value |

```makefile
# In the game's game.mk: a 2,000 x 2,000 floor of 10 x 10 tiles at y = 0, green and brown
CFLAGS += -DFLOOR_Y=0.0f -DFLOOR_HALF_SIZE=1000.0f
CFLAGS += -DFLOOR_LIGHT_R=0x60 -DFLOOR_LIGHT_G=0x90 -DFLOOR_LIGHT_B=0x40
CFLAGS += -DFLOOR_DARK_R=0x70 -DFLOOR_DARK_G=0x50 -DFLOOR_DARK_B=0x30
```

Two cautions, both from the pinned code: the floor's float constants live in `floor.o`'s pinned constant block, so a value that is not a round float (one whose low 16 bits are not zero, such as 333.3) adds a 4-byte constant there (`tools/hot_data.py` prints the block's use: 392 of 448 bytes in the debug build since WC8); and the build is then a different cache layout, to be measured like any other. A game that wants other ground draws its own mesh instead of calling `floor_draw()` and sets `shadow.floor_y` to that ground's height.

## Atmosphere: fog and the sky

The atmosphere is two pieces of engine-wide state: **fog**, which fades distant geometry towards a colour, and the **sky**, a vertical gradient that replaces the frame's colour clear. Seven presets set both at once, matched to each other.

### Fog

```c
typedef struct {
    bool    enabled;
    color_t color;           // the colour distant things fade to (also the RDP fog colour)
    float   near_distance;   // camera-space depth where fog starts (0 %)
    float   far_distance;    // camera-space depth where fog is 100 %
} FogConfig;
```

The fog factor is linear in the camera-space depth (`clip.w`) between `near_distance` and `far_distance` (`fog_calculate_factor()`; a range under 1 unit counts as 1). Each renderer applies it its own way:

| Renderer | How |
|---|---|
| `mesh_draw()` | the RDP's fog blender: the shade triangle formats carry `1 − factor` per vertex in shade alpha, and the fog colour is set once per draw. It switches every material to the shaded formats and combiners ([RENDERING.md](RENDERING.md#triangle-formats)) |
| `floor_draw()` | per tile on the CPU (`fog_blend_color()`) |
| `particle_draw()` | on the CPU: additive particles are dimmed, alpha particles thinned ([PARTICLES.md](PARTICLES.md)) |
| the sky panorama | its palette fades towards the horizon colour as `far_distance` shrinks ([SKY.md](SKY.md#fog-the-band-fades-into-the-horizon-colour)) |
| shadows, UI | not fogged |

Keep the fog colour equal to the sky's bottom band and to `Scene.bg_color` (every preset does): distant geometry then fades into the horizon without a seam.

### Sky

```c
#define SKY_MAX_BANDS  5

typedef struct {
    bool    enabled;
    int     band_count;                   // gradient stops, top to bottom (1..SKY_MAX_BANDS)
    color_t band_colors[SKY_MAX_BANDS];
} SkyConfig;
```

While the sky is enabled with at least one band (`sky_covers_screen()`), `scene_draw()` calls `sky_draw()` instead of clearing to `Scene.bg_color`. The gradient is 4-pixel strips interpolated between evenly spaced stops; strips that come out the same 16-bit colour are merged (Clear Day: 28 fill rectangles). One band fills the screen with one colour. A loaded panorama ([SKY.md](SKY.md)) is drawn over the gradient, and the gradient stops at the panorama's bottom row, below which the last band fills the screen.

### Presets

A preset (`AtmospherePreset`) is a time of day or a weather in one struct: fog, sky, the background colour, the sun and ambient light (`LightingHint`), and a colour grade, all matched to each other. The engine has seven; a game defines its own the same way (Wave 5, F18).

| Call | What it sets |
|---|---|
| `scene_apply_atmosphere(scene, preset)` (`scene.h`) | everything, in one call: the next two rows and `scene->bg_color` |
| `atmosphere_apply(preset)` | fog and sky, and the preset's grade unless its `grade` is `ATMOSPHERE_GRADE_KEEP` (any negative value): engine-wide state, which outlives the scene |
| `atmosphere_preset_light(preset, &scene->lighting)` | `sun_intensity`, `sun_color` and `ambient`, unless the preset gives none of them (all three zero, a zeroed `LightingHint`: the scene's sun and ambient stay, so a fog-and-sky-only preset does not light the scene black), and the sun's `direction` when the preset gives one (normalised; all zero keeps the scene's). Point lights, specular and shadows are left alone. Pure code, host-tested |
| `atmosphere_apply_preset(id)` | a built-in preset's fog and sky only, not its grade: the call before Wave 5, kept for the Legacy scene's Environ tab, whose Grade option sets the grade itself |

Before Wave 5 a scene repeated the parts by hand (the Legacy scene and the Showcase still do, Wave 5 migrated no scene):

```c
// Before
const AtmospherePreset *p = atmosphere_get_preset(ATMOSPHERE_SUNSET);
atmosphere_apply_preset(ATMOSPHERE_SUNSET);              // fog and sky
scene->bg_color = p->bg_color;
grade_set((GradeId)p->grade);
scene->lighting.sun_intensity = p->lighting.sun_intensity;
for (int i = 0; i < 3; i++) {
    scene->lighting.sun_color[i] = p->lighting.sun_color[i];
    scene->lighting.ambient[i] = p->lighting.ambient[i];
}

// After
scene_apply_atmosphere(scene, atmosphere_get_preset(ATMOSPHERE_SUNSET));
```

**A game's own preset** is an `AtmospherePreset` with static storage. Keep the bottom sky band, the fog colour and `bg_color` one colour, as every built-in does, so distant geometry fades into the horizon without a seam. Give a `direction` to move the sun with the time of day, and `ATMOSPHERE_GRADE_KEEP` when the game sets the grade itself (an option, say); `GRADE_OFF` turns the grade off. The recipe is in [EXTENDING.md](EXTENDING.md#add-an-atmosphere-preset).

```c
#include "../scene/scene.h"

static const AtmospherePreset harbour_dawn = {
    .name = "Harbour Dawn",
    .fog = {.enabled = true, .color = {0xB8, 0x98, 0x90, 0xFF}, .near_distance = 300.0f, .far_distance = 1300.0f},
    .sky = {.enabled = true, .band_count = 3,
            .band_colors = {{0x40, 0x50, 0x90, 0xFF}, {0xC0, 0x90, 0x80, 0xFF}, {0xB8, 0x98, 0x90, 0xFF}}},
    .bg_color = {0xB8, 0x98, 0x90, 0xFF},                   // = the bottom band = the fog colour
    .lighting = {.sun_intensity = 0.8f, .ambient = {0.20f, 0.18f, 0.20f}, .sun_color = {1.0f, 0.75f, 0.6f},
                 .direction = {-0.8f, 0.3f, 0.2f}},         // low, from the -X side
    .grade = GRADE_WARM,
};

void harbour_morning(Scene *scene) {                       // from on_init or on_update
    scene_apply_atmosphere(scene, &harbour_dawn);
}
```

The built-in presets (`AtmospherePresetID`, by id through `atmosphere_get_preset()`, or as the table `atmosphere_presets[ATMOSPHERE_PRESET_COUNT]`):

| `AtmospherePresetID` | Name | Fog near–far | Sky bands | Sun intensity (hint) | Grade |
|---|---|---|---|---|---|
| `ATMOSPHERE_CLEAR_DAY` | Clear Day | 400–1400 | 4, deep to pale blue | 1.0 | Off |
| `ATMOSPHERE_OVERCAST` | Overcast | 250–1000 | 3, greys | 0.6 | Cool |
| `ATMOSPHERE_FOGGY` | Foggy | 100–600 | 2, grey | 0.4 | Off |
| `ATMOSPHERE_DENSE_FOG` | Dense Fog | 50–350 | 2, white-grey | 0.2 | Off |
| `ATMOSPHERE_SUNSET` | Sunset | 300–1200 | 5, purple to orange | 0.7 | Warm |
| `ATMOSPHERE_DUSK` | Dusk | 200–900 | 4, dark purple | 0.3 | Dusk |
| `ATMOSPHERE_NIGHT` | Night | 300–1000 | 3, near black | 0.05 | Night |

Every built-in preset turns fog and sky on, and its bottom band, fog colour and `bg_color` are the same colour (`tests/host/test_atmosphere.c` checks it). None gives a sun direction, so applying one keeps the scene's. Their grades are what the Legacy scene's Grade = Auto picks; `atmosphere_apply()` sets them, `atmosphere_apply_preset()` does not.

### The panorama's haze range

The sky panorama ([SKY.md](SKY.md)) fades into the horizon colour as the fog thickens: it shows its own colours while the fog's far distance is at least the *clear* distance, is hidden at the *hidden* distance, and fades linearly between. The defaults, `SKY_HAZE_CLEAR_FAR_DEFAULT` (1400, Clear Day's fog) and `SKY_HAZE_HIDDEN_FAR_DEFAULT` (350, Dense Fog's), fit the demo's world, whose floor is 1,000 units across. A game whose world is ten times larger sets ten times the range once, after `engine_init()`:

```c
#include "../render/sky_band.h"

void my_world_scale(void) {
    sky_haze_set_range(14000.0f, 3500.0f);   // false, and the range kept, unless clear > hidden >= 0
}
```

The range is engine-wide state like the fog (`sky_haze_get_range()` reads it): every `scene_init()` puts it back to the game's default, the range set before the run's first scene, unless the scene sets `SCENE_INHERIT_ATMOSPHERE` ([SCENE_SYSTEM.md](SCENE_SYSTEM.md#what-a-scene-starts-from)). So call it in `main()` before the first scene for a range every scene shares, or in a scene's `on_init` for that scene alone.

### API

| Declaration | What it does |
|---|---|
| `void atmosphere_init(void)` | fog off (grey, 200–1200), sky off (a 4-band blue gradient). `engine_init()` calls it |
| `void atmosphere_set_fog_enabled(bool)`, `bool atmosphere_get_fog_enabled(void)` | fog on or off |
| `void atmosphere_set_fog_color(color_t)` | the fog colour (no getter of its own: `atmosphere_get_fog()->color`) |
| `void atmosphere_set_fog_near(float)`, `float atmosphere_get_fog_near(void)` | where fog starts |
| `void atmosphere_set_fog_far(float)`, `float atmosphere_get_fog_far(void)` | where fog is complete |
| `const FogConfig *atmosphere_get_fog(void)` | the current fog (the renderers read it once per draw) |
| `void atmosphere_set_sky_enabled(bool)`, `bool atmosphere_get_sky_enabled(void)` | sky on or off |
| `void atmosphere_set_sky_config(const SkyConfig *)` | replaces the whole sky, `enabled` included; a `band_count` above `SKY_MAX_BANDS` is clamped to it (debug builds log it once; before Wave 5 `sky_draw()` read past the array) |
| `const SkyConfig *atmosphere_get_sky(void)` | the current sky |
| `const AtmospherePreset *atmosphere_get_preset(AtmospherePresetID)` | a built-in preset's table entry (Clear Day for an id out of range) |
| `extern const AtmospherePreset atmosphere_presets[ATMOSPHERE_PRESET_COUNT]` | the built-in presets as a table (a picker, a loop) |
| `void atmosphere_apply(const AtmospherePreset *)` | any preset, a game's included: its fog and sky become current, and its grade unless `grade` < 0 (`ATMOSPHERE_GRADE_KEEP`) |
| `void atmosphere_preset_light(const AtmospherePreset *, LightConfig *)` | the preset's sun and ambient into a light (above) |
| `void scene_apply_atmosphere(Scene *, const AtmospherePreset *)` | `scene.h`, inline: `atmosphere_apply()`, `atmosphere_preset_light()` into `scene->lighting`, and `scene->bg_color` |
| `void atmosphere_apply_preset(AtmospherePresetID)` | a built-in preset's fog and sky become current (not its grade) |
| `bool sky_haze_set_range(float clear_far, float hidden_far)`, `void sky_haze_get_range(float *, float *)` | `sky_band.h`: the panorama's haze range ([above](#the-panoramas-haze-range)) |
| `float fog_calculate_factor(float camera_depth)` | 0 (no fog) to 1 (all fog) at a camera-space depth; 0 while fog is off |
| `color_t fog_blend_color(color_t original, float camera_depth)` | a colour moved towards the fog colour by that factor (alpha kept) |
| `void sky_draw(const Camera *cam, const LightConfig *light)` | the gradient and the panorama. `scene_draw()` calls it; scenes do not |
| `bool sky_covers_screen(void)` | true when `sky_draw()` paints every pixel (sky on, at least one band) |

`AtmospherePreset` holds `name`, `fog`, `sky`, `bg_color`, `lighting` (a `LightingHint`: `sun_intensity`, `ambient[3]`, `sun_color[3]`, and since Wave 5 `direction[3]`, towards the sun, all zero for none) and `grade` (a `GradeId`, or `ATMOSPHERE_GRADE_KEEP`).

## Colour grade and fade

The **colour grade** pulls the whole 3-D picture a little towards one colour (a warm sunset, a cold night) with one blended full-screen rectangle: every pixel moves `a`/255 of the way to the tint's RGB. The **scene fade** of transitions is the same rectangle in black or white. Both cost a full read-modify-write of the framebuffer on the RDP, about 1.6 ms, which is why the grade is off unless a scene turns it on. The presets, their strengths and the cost analysis are in [SKY.md](SKY.md#colour-grade).

| `GradeId` | Tint RGB | Strength (alpha) |
|---|---|---|
| `GRADE_OFF` | — | 0: no pass at all |
| `GRADE_WARM` | FF 90 30 | 0x28 |
| `GRADE_COOL` | 30 70 FF | 0x28 |
| `GRADE_DUSK` | A0 40 90 | 0x38 |
| `GRADE_NIGHT` | 20 30 70 | 0x30 |

| Declaration | What it does |
|---|---|
| `GRADE_COUNT`, `#define GRADE_AUTO (-1)` | the number of presets; a menu choice meaning "the atmosphere preset's grade" |
| `typedef struct { const char *name; color_t tint; } GradeDef` | a preset |
| `const GradeDef *grade_def(int id)` | a preset's entry (Off for an id out of range) |
| `GradeId grade_resolve(int choice, int preset_grade)` | a menu choice to a grade: `GRADE_AUTO` gives `preset_grade`, anything else itself |
| `void grade_set(GradeId id)` | the frame's grade from a preset |
| `void grade_set_color(color_t tint)` | the frame's grade as any colour; alpha 0 draws nothing |
| `color_t grade_color(void)`, `bool grade_active(void)` | the current grade; whether it draws |
| `void grade_set_deferred(bool deferred)`, `bool grade_deferred(void)` | true: the scene draws the grade itself (`postfx_draw_grade()` in its post-draw), `scene_draw()` does not |
| `void postfx_draw_grade(void)` | draws the grade if one is active |
| `void postfx_scene_grade(void)` | `scene_draw()`'s hook after the objects: the grade unless deferred |
| `void postfx_draw_fade(color_t c)` | the transition fade (the scene manager calls it); nothing when `c.a` is 0 |
| `void postfx_fill(color_t c)` | the rectangle itself: standard mode, flat combiner, the multiply blender; leaves the RDP in standard mode |
| `typedef struct { int passes; uint32_t us; } PostfxStats`, `PostfxStats postfx_stats_take(void)` | full-screen passes and their CPU time since the last take |

Defer the grade when the scene draws 3-D content after the objects, so the grade covers it too; draw the HUD after the grade so it stays ungraded:

```c
#include "../scene/scene.h"
#include "../render/particle.h"
#include "../render/postfx.h"

static void my_post_draw(Scene *scene) {
    (void)scene;
    particle_draw(scene_view_camera());
    postfx_draw_grade();                             // over the particles, under the HUD
    // HUD and menu after this
}
// in on_init: grade_set_deferred(true);  grade_set(GRADE_DUSK);
// nothing in on_cleanup: the next scene_init() turns both back (F23)
```

## A minimal lit scene

A pillar from the shape library on the engine's floor at sunset: the Sunset preset's fog, sky, light and grade, a projected shadow and a warm point light. Fog, sky and grade are engine-wide, but the next scene starts from the game's defaults again (`scene_init()`, [above](#where-the-state-lives)): the scene sets them and leaves them. Register it like any scene ([EXTENDING.md](EXTENDING.md#add-a-scene)).

```c
// src/scenes/lit_scene.c: a pillar on the engine's floor at sunset, with a
// projected shadow, a warm point light, fog, the sky and the Warm grade
#include <libdragon.h>
#include "../scene/scene.h"
#include "../render/floor.h"
#include "../render/shadow.h"
#include "../render/atmosphere.h"
#include "../render/postfx.h"
#include "../render/mesh_defs.h"

#define PILLAR_HALF_HEIGHT 100.0f   // the pillar mesh spans y -1..1

static const vec3_t pillar_pos = {0.0f, FLOOR_Y + PILLAR_HALF_HEIGHT, 0.0f};
static mat4_t       pillar_model;

static void lit_init(Scene *scene) {
    camera_init(&scene->camera, &CAMERA_DEFAULT);
    mesh_defs_init();
    const vec3_t scale = {40.0f, PILLAR_HALF_HEIGHT, 40.0f};
    mat4_from_srt(&pillar_model, &scale, 0.0f, 0.0f, 0.0f, &pillar_pos);

    // The Sunset preset: fog, sky and grade (engine-wide: the next scene_init()
    // resets them), its sun and ambient into scene->lighting (which
    // scene_init() has just reset with lighting_init()), and the background
    scene_apply_atmosphere(scene, atmosphere_get_preset(ATMOSPHERE_SUNSET));

    LightConfig *L = &scene->lighting;
    L->shadow.mode = SHADOW_PROJECTED;
    L->shadow.floor_y = FLOOR_Y;                     // the plane floor_draw() draws
    L->point_lights[0] = POINT_LIGHT(.position = {120.0f, FLOOR_Y + 60.0f, 80.0f},
                                     .color = {1.0f, 0.6f, 0.3f}, .intensity = 1.5f);
    L->point_light_count = 1;
}

static void lit_draw(Scene *scene) {
    (void)scene;
    const Camera *cam = scene_view_camera();         // the frame's pinned copies,
    const LightConfig *L = scene_view_light();       // never &scene->camera (D35)
    const Mesh *pillar = mesh_defs_get_pillar();

    floor_draw(cam, L);                              // writes Z
    if (L->shadow.mode != SHADOW_OFF) {              // reads Z, writes none
        ShadowCaster c = {
            .mesh = pillar, .model = &pillar_model, .position = pillar_pos,
            .bound_radius = pillar->bound_radius * PILLAR_HALF_HEIGHT,
        };
        shadow_begin(cam, L);
        if (L->shadow.mode == SHADOW_BLOB) shadow_draw_blob(cam, L, &c);
        else                               shadow_draw_projected(cam, L, &c);
        shadow_end();
    }
    mesh_draw(pillar, &pillar_model, cam, L);        // covers its shadow's foot
}
// scene_draw() then draws the grade: after on_draw and the objects, before on_post_draw

static void lit_cleanup(Scene *scene) {
    (void)scene;
    mesh_defs_cleanup();                             // fog, sky and grade: the next scene_init()
}

static Scene lit_scene = {
    .name = "Lit",
    .on_init = lit_init,
    .on_draw = lit_draw,
    .on_cleanup = lit_cleanup,
};

Scene *lit_scene_get(void) {
    return &lit_scene;
}
```

This scene has no `on_update` and pushes no controls, so its camera stays where `CAMERA_DEFAULT` puts it (orbital, 300 units from the origin); add an update and an action context to move it ([INPUT.md](INPUT.md#quick-start)). It also makes no menu driver calls, so a game booted into it has no Start menu and cannot reach Debug → Scene: a scene that offers the menu makes the menu driver's four calls (`menu_driver_begin` / `_update` / `_draw` / `_end`, [EXTENDING.md](EXTENDING.md#add-a-scene)), and [SHOWCASE.md](SHOWCASE.md#how-a-scene-like-this-is-built) walks through a whole scene built that way. One `mesh_draw()` from `on_draw` is fine, as here, with the shadow calls spelled out. For more objects the engine's own pinned paths do both parts: the pillar as a scene object with `.mesh` and `SCENE_OBJ_CASTS_SHADOW`, drawn by the engine, its shadow by `scene_draw_shadows(scene)`, or many pillars in an instance table ([RENDERING.md](RENDERING.md#drawing-many-objects)).

Fog and sky without a preset, in `on_init` (the bottom band, the fog colour and the background are one colour):

```c
#include "../scene/scene.h"
#include "../render/atmosphere.h"

void my_custom_atmosphere(Scene *scene) {
    const color_t haze = RGBA32(0xA0, 0xA0, 0xA8, 0xFF);
    atmosphere_set_fog_enabled(true);
    atmosphere_set_fog_color(haze);
    atmosphere_set_fog_near(150.0f);                 // camera-space depth: no fog before
    atmosphere_set_fog_far(900.0f);                  // all fog from here
    atmosphere_set_sky_config(&(SkyConfig){
        .enabled = true,
        .band_count = 3,                             // top to bottom
        .band_colors = {RGBA32(0x50, 0x60, 0x90, 0xFF), RGBA32(0x80, 0x88, 0xA0, 0xFF), haze},
    });
    scene->bg_color = haze;                          // bottom band = fog colour = background
}
```

## Limits and compile-time constants

| What | Value | Where | Notes |
|---|---|---|---|
| Point lights per scene | 4 | `MAX_POINT_LIGHTS`, `lighting.h` | the size of `LightConfig`, which the engine copies to a pinned D-cache colour every frame, and of `LightVertex` on `mesh_draw()`'s stack: a cache-layout change, not a tunable. A larger `point_light_count` is drawn as 4 (debug builds log it once) |
| Point light defaults | white, intensity 1, radius 400, active | `POINT_LIGHT_DEFAULT_RADIUS`, `POINT_LIGHT()`, `lighting.h` | the radius suits the demo's world scale |
| Shadow darkness | 0..1 | `SHADOW_DARKNESS_MIN`, `SHADOW_DARKNESS_MAX`, `lighting.h` | the frame's copy is clamped to it |
| Directional lights | 1 (the sun) | `LightConfig` | a probe's sample becomes it through `light_probe_to_light()` ([Light probes](#light-probes)) |
| Light probes | a grid of up to 64 per side and 8,192 in all, or 256 loose points; 9 bytes a probe | `LIGHT_PROBE_MAX_*`, `light_probe.h` | [Light probes, Limits](#limits-1); the CPU path takes one sample per frame |
| Specular | white, from the sun only | `lighting.c` | point lights are diffuse only |
| Shininess | a power of two for smooth materials | `lighting_spec_squarings()` | debug builds assert |
| Shadow planes | `shadow.h`: 1, `y = shadow.floor_y`; `shadow_ground.h`: the ground under each caster (a blob in its plane, a projection on its level) | `ShadowConfig`, `ShadowGroundConfig` | shadows fall on nothing else ([Shadows on other ground](#shadows-on-other-ground)) |
| Shadow lift above the plane | 0.01 in the offset mode, 0 as decals | `SHADOW_OFFSET_DEFAULT`, `lighting.h`; `floor_shadow_decal()` | per scene in `ShadowConfig.offset` |
| Blob size | 80 by default | `SHADOW_BLOB_RADIUS_DEFAULT`, `lighting.h` (`#ifndef`) | per scene in `ShadowConfig.blob_radius` |
| Blob sizing and range | radius × `bound_radius / 80`, clamped 0.5–2×; caster at most 400 above the plane | `SHADOW_BLOB_REFERENCE_BOUND`, `SHADOW_BLOB_MAX_HEIGHT`, `shadow.h` (`#ifndef`; pinned code: compile-time, the cautions of the floor's defines apply) | the clamp is a literal |
| Projected-shadow cut-off | sun `direction[1] < 0.05`: no shadow | literal in `shadow_draw_projected()` | |
| Projected-shadow vertices | 512 | `MESH_MAX_VERTICES`, `mesh.h` | the scratch is pinned in the D-cache |
| Ground shadows | ground steeper than a normal's y of 0.2 (about 78°) holds no blob; the ground is looked for up to 16 above a caster's position, the shadow lifted 1 along the normal | `SHADOW_GROUND_MIN_NORMAL_Y` (`shadow_ground_calc.h`), `SHADOW_GROUND_REACH_DEFAULT`, `SHADOW_GROUND_LIFT_DEFAULT` (`shadow_ground.h`), all `#ifndef` | per call in `ShadowGroundConfig.reach`, `.lift` |
| A projection onto another plane | `shadow_draw_projected_at()` hands the pinned projection a copy of the frame's lighting with the plane moved, 216 bytes of unpinned static data (`plane_light` in `shadow_ground.c`), which the projection reads per face group: its D-cache colour moves with the link, unlike the frame's own pinned copy | `shadow_ground.c` | the plane as an argument of the pinned code would remove it (a layout stage, [above](#shadows-on-other-ground)) |
| Floor | 10 × 10 tiles, ±500, y = −100, two greys, depth bias 0.005 | `FLOOR_Y`, `FLOOR_HALF_SIZE`, `FLOOR_TILES`, `FLOOR_LIGHT_*`, `FLOOR_DARK_*`, `FLOOR_Z_BIAS` (`floor.h`, `#ifndef`) | one floor, engine-wide; size and plane compile-time, the two colours at run time (`floor_set_colors()`, WC8) ([The floor](#the-floor)); the grid is pinned data |
| Sky bands | 5 | `SKY_MAX_BANDS`, `atmosphere.h` | a larger `band_count` is clamped (debug builds log it once) |
| Sky strip height | 4 pixels | `SKY_STRIP_H`, `sky_band.h` | |
| Built-in atmosphere presets | 7 | `ATMOSPHERE_PRESET_COUNT`, `atmosphere.h` (the table `atmosphere_presets[]` in `atmosphere_preset.c`) | a game applies its own with `atmosphere_apply()` (F18, Wave 5) |
| Panorama haze range | fog far 1400 (clear) to 350 (hidden) by default | `SKY_HAZE_CLEAR_FAR_DEFAULT`, `SKY_HAZE_HIDDEN_FAR_DEFAULT`, `sky_band.h` | the demo's world scale; at run time `sky_haze_set_range()` (F18, Wave 5) |
| Grade presets | 5 including Off | `GRADE_COUNT`, `postfx_grade.h` (the table in `postfx_grade.c`) | any colour through `grade_set_color()` |
| Fog | one, linear, camera-space depth | `atmosphere.c` | no height fog, no exponential fog |

All the state on this page is set at run time through the structs and functions above, a game's own atmosphere presets and the floor's two colours included; the floor's plane, size and tiles (and the colours it starts with), the shadow constants and the built-in preset table are compile-time.

## Cost

Measured on the Analogue 3D (3Dos 1.7.0, Unleashed+ overclock), debug ROMs, CPU time per frame at 60 FPS unless noted.

| What | Cost | Source |
|---|---|---|
| Point lights on flat meshes | 16 pillars with 0 / 1 / 2 / 4 point lights in reach: 4.46 / 4.58 / 4.71 / 5.00 ms (about 8 µs per pillar per light) | Bench = All, Lights steps: [BENCHMARKS.md](BENCHMARKS.md#phase-3--s6-the-tmem-owner-and-ci4-textures-and-the-waves-final-tree-2026-12-03-debug-build-analogue-3d-3dos-170-unleashed), file `2026-12-03-p3-s6-all-bootbench-debug-a3d.csv` |
| Smooth against flat shading | spheres 0.93×, with fog 0.85×, with four point lights 1.08×; world-space lighting (non-uniform scale) +38 % | [BENCHMARKS.md](BENCHMARKS.md#phase-3--s5-gouraud-shading-2026-12-02-debug-build-analogue-3d-3dos-170-unleashed), "Phase 3 · S5" |
| Fog on meshes | flat spheres 20.6 → 24.1 µs per drawn triangle (+17 %), smooth 19.3 → 20.5 µs | "Phase 3 · S5" (Bench = Shade) |
| Blob shadows | 16 casters: +0.36 ms CPU (32 triangles), RDP busy 2.46 → 3.47 ms | Bench = All, Shadows steps (as for the lights) |
| Projected shadows | 16 pillars: +2.78 ms CPU (256 shadow triangles, about 11 µs each), RDP busy 2.46 → 4.02 ms; the Showcase's relic: 0.31 ms (22 triangles) | Bench = All, Shadows steps; the Showcase tour, `2026-12-03-p3-s6-showcase-debug-a3d.csv` (`shadows_us`) |
| Shadows on other ground, of models | per caster on the console (the pinned floor blob: 38 µs): a blob on given ground 37 µs, with the ground found in the collision world 60 µs, a model's proxy of 42 triangles projected 249 µs (the floor) and 254 µs (another plane), a model's caster arithmetic 16.5 µs more | [Shadows on other ground](#shadows-on-other-ground); the Tiny3D example's tour, `T3D_SHADOW_COST` rows; BENCHMARKS.md "Phase 4 · T5b" |
| Floor, per-tile path (fog and point lights) | 1.79–2.11 ms with all 200 triangles on screen, 1.26–1.78 ms with 132–166; fog and 1–4 point lights | the Showcase tour, same file (`floor_us`) |
| Floor, batched path (no fog, no point lights) | no current console figure; 2.79 ms at the Phase 1 baseline (2026-09-23, before Phase 2 and in the console's earlier timing mode: an upper bound) | [BENCHMARKS.md](BENCHMARKS.md#baseline--cpu-profile-demo-scene-2026-09-23-commit-after-p13-debug-build-analogue-3d) |
| Sky gradient | about 200 µs CPU (28 rectangles); with the panorama 230–255 µs and +0.27 ms of RDP | [BENCHMARKS.md](BENCHMARKS.md#phase-3--s9-sky-panorama-and-colour-grade-2026-12-02-debug-build-analogue-3d-3dos-170-unleashed), "Phase 3 · S9" |
| Colour grade, scene fade | 1.62 and 1.68 ms of RDP per frame they are drawn; a few µs of CPU | "Phase 3 · S9" |
| Four animated point lights | 25.4 µs a frame | [BENCHMARKS.md](BENCHMARKS.md#phase-3--s10-mesh-lod-and-animated-point-lights-2026-12-02-debug-build-analogue-3d-3dos-170-unleashed), "Phase 3 · S10" |
| Baked light | nothing per frame (the colours are the model's) | [Baking light](#baking-light) |
| A light-probe sample, a Tiny3D object lit by it | 44 µs per sampled mover, 7 to 8 µs per object lit [console, L1] | [Light probes, Memory and cost](#memory-and-cost) |

The engine is CPU-bound in most scenes, so the RDP time of the grade and the shadows usually fits beside the CPU work; the floor (about 2 ms) and projected shadows of many-sided casters are the parts of this page that show in a frame's CPU budget.

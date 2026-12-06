# Terrain: Height Fields and Walking

Ground with a shape (hills, a valley, terraces) for collision, physics and anything that walks (Phase 4 H1). A **height field** is a regular grid of 16-bit heights over a rectangle of the world, made from the ground of a Blender scene and loaded from the ROM. It answers the height, the normal and the slope under any point and where a ray meets the ground; it registers with a scene's collision world beside spheres and boxes, so physics bodies rest on it and the camera's collision keeps out of it; and the **walker** moves anything over it without a physics body: it climbs what it may, refuses what is too steep, too high, too deep or not there, and slides along it and along posts, walls and spheres.

The field is for the ground, not for drawing: draw the ground as a model (Tiny3D, [LARGE_SCENES.md](LARGE_SCENES.md)) or as meshes (the CPU path, as the terrain example does) and make its field from the same `.blend`. One height per point: no overhangs, caves or bridges in a field (a bridge is a box collider over it). A field is not a triangle-mesh collider: it cannot hold a model's walls, rooms or arches, only the ground's heights and the posts and boxes that stand on it.

**Contents:** [Files](#files) · [Quick start](#quick-start) · [Authoring in Blender](#authoring-in-blender) · [The source](#the-source) · [The build](#the-build) · [The file](#the-file) · [Making and freeing a field](#making-and-freeing-a-field) · [Queries](#queries) · [The surface](#the-surface) · [The collider and physics](#the-collider-and-physics) · [Walking](#walking) · [Solids: posts and boxes](#solids-posts-and-boxes) · [Seeing the field](#seeing-the-field) · [Several fields](#several-fields) · [Limits](#limits) · [Memory and costs](#memory-and-costs) · [The valley](#the-valley)

## Files

| File | Contents |
|---|---|
| [src/collision/heightfield.h](../src/collision/heightfield.h) / [.c](../src/collision/heightfield.c) | `HeightField`, `heightfield_init()`, the queries, rays and sphere tests, the collider kind (`collision_add_heightfield()`). Pure: host-tested in [tests/host/test_heightfield.c](../tests/host/test_heightfield.c) |
| [src/collision/heightfield_load.c](../src/collision/heightfield_load.c) | `heightfield_load()`, `heightfield_parse()`, `heightfield_free()`: the HFD1 file |
| [src/collision/walker.h](../src/collision/walker.h) / [.c](../src/collision/walker.c) | the walker: `WalkerDef`, `walker_move()`, `walker_ground()`. Pure: [tests/host/test_walker.c](../tests/host/test_walker.c) |
| [src/collision/collision.h](../src/collision/collision.h) | `COLLIDER_HEIGHTFIELD`, the external collider kinds (`ColliderShapeOps`, `collision_add_external()`) |
| [src/debug/heightfield_debug.h](../src/debug/heightfield_debug.h) / [.c](../src/debug/heightfield_debug.c) | the field's grid and normals drawn over the frame, a HUD line about the ground under a point |
| [tools/blender_heightfield.py](../tools/blender_heightfield.py) | runs inside Blender: casts a ray down at every grid point onto the ground objects, writes `<assets>/terrain/<name>.json` |
| [tools/heightfield_build.py](../tools/heightfield_build.py) | JSON → `rom:/terrain/<name>.hf` (HFD1); its rules, limits read from `heightfield.h`; `--selftest` |
| [examples/terrain/](../examples/terrain/) | the terrain example game: a field from Blender drawn by the CPU path, a rolling ball, a walker, a camera kept out of the hills; its `TOUR=1` build checks itself |
| [src/scenes/bench_terrain.c](../src/scenes/bench_terrain.c) | Bench = Terrain: the cost of every query on the console (boot-only) |

## Quick start

A scene that loads a field, registers it, and walks something on it ([examples/terrain/terrain_scene.c](../examples/terrain/terrain_scene.c), `make GAME=examples/terrain`). The walker's definition, by default person-sized in engine units, named fields after the defaults:

```c examples/terrain/terrain_scene.c
static const WalkerDef walker_def = WALKER_DEF(.radius = 20.0f, .height = 100.0f,
                                               .mask = COLLISION_LAYER_ENV | COLLISION_LAYER_DEFAULT);
```

In `on_init`, the field into the scene's collision world (a failed load is an empty field: a log line, and the queries answer "no ground"):

```c examples/terrain/terrain_scene.c
    heightfield_load(&field, TERRAIN_PATH);
    field_collider = collision_add_heightfield(&scene->collision, &field, COLLISION_LAYER_ENV,
                                               COLLISION_LAYER_ALL, NULL);
```

From then on `collision_raycast()` meets it: a physics body falls onto it and rests (its ground ray), and a camera with `camera_set_collision()` stays out of it. The walker, put on the ground once and moved by a step a frame:

```c examples/terrain/terrain_scene.c
    WalkerGround g = {.y = 0.0f};
    walker_ground(&walker_def, &scene->collision, walker_start.x, walker_start.z, HEIGHTFIELD_FAR, &g);
    feet = (vec3_t){walker_start.x, g.y, walker_start.z};
```

```c examples/terrain/terrain_scene.c
    walker_move(&walker_def, &scene->collision, feet, dx, dz, &last_move);
    feet = last_move.position;
```

In `on_cleanup`, the collider before the field it points at:

```c examples/terrain/terrain_scene.c
    collision_remove(&scene->collision, field_collider);
    field_collider = -1;
    heightfield_free(&field);
```

The headers: `collision/heightfield.h`, `collision/walker.h`. A game that calls none of it links none of it (the collision module grows by the few instructions that dispatch to an external kind).

## Authoring in Blender

Make the ground in Blender as you would for the model (or as the model itself), then cast the field from it:

```sh
blender --background --factory-startup <scene>.blend --python tools/blender_heightfield.py -- \
    --ground "terrain*" --posts "pine_*" --boxes "wall_*" \
    --origin -48 -16 --spacing 1 --size 97 105 --out <game>/assets/terrain/<name>.json
```

- `--ground`: the objects whose surface is the ground, by name or shell pattern, or the names of collections. At every grid point a ray goes straight down onto them and the highest hit is the sample; a point where no ray meets them is a **hole**. Modifiers are applied; hidden objects count.
- `--posts`, `--boxes`: the objects that stand on the ground and are in the way: each post is the vertical cylinder of its bounding box (its axis the box's middle, its radius half the larger side, its bottom and top the box's), each box its bounding box. They are the field's [solids](#solids-posts-and-boxes). Name the trunk objects, not whole trees: a crown in the same object widens the bounding box and the post with it. Split the trunk off in Blender, or give every post one radius with `--post-radius R` (Blender units; the axis, bottom and top still come from the box).
- `--origin X Y`, `--spacing S`, `--size COLS ROWS`: the grid, in Blender units (default: one unit apart, covering the ground's bounding box). The spacing is the field's detail: a stair narrower than a cell becomes a ramp.
- `--scale` (default 64, `MODEL_SCALE`): heights are rounded to one engine unit.
- Blender batch runs take `--background --factory-startup` and, to keep away from your configuration, `BLENDER_USER_SCRIPTS` and `BLENDER_USER_CONFIG` set to folders of their own ([BLENDER_SETUP.md](BLENDER_SETUP.md#batch-runs)); this tool needs no add-on. It changes nothing in the `.blend`; it prints one `HEIGHTFIELD` row and exits 1 on a usage error, 2 on an exception.

A ray that lands exactly on a mesh's border can slip past it: a miss is tried again a hair to each side before it counts as a hole. The terrain example's ground is made by a script ([examples/terrain/assets/blender/hills.py](../examples/terrain/assets/blender/hills.py)), whose first lines are the two commands that remake `hills.json`. A game whose ground comes from a function can write the JSON itself, as the valley's script does ([The valley](#the-valley)). Commit the JSON: Blender never runs in the build.

## The source

`<assets>/terrain/<name>.json`, one field per file:

```json
{ "format": "n64heightfield", "version": 1, "name": "hills",
  "units": "blender", "origin": [-8, -8], "spacing": 1, "cols": 17, "rows": 17,
  "height_step": 0.015625,
  "posts": [[2.0, 0.0, 0.3, 0.65, 3.15]],
  "boxes": [[-6.0, 1.5, -0.6, -1.0, 1.8, 1.2]],
  "heights": [[0.0, 0.0, null, ...], ...] }
```

| Key | Meaning | Rule |
|---|---|---|
| `units` | `"blender"` (default): Blender's axes and units, Z up, rows along +Y; the build multiplies by `MODEL_SCALE` and turns Blender's Y into the engine's −Z, as the model importer does. `"engine"`: the engine's already (rows along +Z, `origin` is [x, z], heights are Y) | one of the two |
| `origin`, `spacing` | sample (0, 0) and the distance between samples | finite; spacing above 0 (and every number the file stores, after scaling: see below) |
| `cols`, `rows` | samples along X and along Y (Z) | 2 … `HEIGHTFIELD_MAX_SIDE` each, at most `HEIGHTFIELD_MAX_SAMPLES` in all |
| `heights` | `rows` rows of `cols` numbers; `null` is a hole | at least one number |
| `height_step` | the quantum heights are stored in (default: one engine unit) | above 0; the range must fit 65,535 steps (the tool says to raise it otherwise) |
| `posts` | `[x, y, radius, bottom, top]` each | radius above 0, top ≥ bottom; at most `HEIGHTFIELD_MAX_POSTS` |
| `boxes` | `[min x, y, z, max x, y, z]` each | each max ≥ its min; at most `HEIGHTFIELD_MAX_BOXES` |
| `name`, `source` | the field's name (1–31 letters, digits, `_`, `-`); free notes on where it came from | |

Unknown keys are refused. Every number the file stores (origin, spacing, height step and base, the solids' coordinates) is checked after scaling to engine units: it must fit a 32-bit float and must not be a denormal (a number below 1.2e-38 other than 0, which the VR4300 traps on and the loader refuses); the tool names the key and the index that breaks a rule.

## The build

The Makefile builds every `<assets>/terrain/*.json` into `<fs>/terrain/<name>.hf` (the demo and `GAME=<dir>` games alike), with `MODEL_SCALE` engine units per Blender unit; a changed `MODEL_SCALE` rebuilds every field. `python3 tools/heightfield_build.py <json> -o <hf> --scale 64 -v` does the same by hand and prints a `TERRAIN` row (size, bytes, holes, solids, range, the largest rounding).

The tool reads every limit from `src/collision/heightfield.h`. A game that raises one does it as for every `#ifndef` limit ([CONFIG.md](CONFIG.md), "How to change a limit"): `CFLAGS += -DHEIGHTFIELD_MAX_SAMPLES=131072` in its `game.mk` and a clean build. The Makefile hands every `-DHEIGHTFIELD_*` it finds in `CFLAGS` to the tool as `--define NAME=VALUE` (names the tool does not read are ignored, and a changed define rebuilds every field), so the tool accepts what the game's loader will. A file built without the define, or by hand with other limits, can be one the loader refuses (`HEIGHTFIELD_LOAD_LIMIT`): in a debug build that is a log line; in a release build, where `ENGINE_LOG` is compiled out, it is only an empty field, so a game checks `heightfield_load()`'s status.

## The file

HFD1, big-endian, as the console reads it (the samples and solids are used in place on the N64). `heightfield_load.c` checks every number before the field points into the block.

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | magic `HFD1` |
| 4 | 2 | version (1) |
| 6 | 2 | flags: bit 0 some sample is a hole |
| 8 | 2 | cols |
| 10 | 2 | rows |
| 12 | 4 | origin x (float, engine units) |
| 16 | 4 | origin z (float) |
| 20 | 4 | spacing (float) |
| 24 | 4 | height scale: engine units per sample step (float) |
| 28 | 4 | height base: the height of sample 0 (float) |
| 32 | 2 | lowest sample (holes left out) |
| 34 | 2 | highest sample |
| 36 | 2 | posts |
| 38 | 2 | boxes |
| 40 | 2 · cols · rows | samples, int16, row 0 (the lowest z) first; −32768 is a hole |
| (padded to 4) | 20 · posts | x, z, radius, bottom, top (floats) |
| | 24 · boxes | min x, y, z, max x, y, z (floats) |

The size must be exactly what the counts say. A sample `s` is the height `base + s · scale`; the tool keeps the base at 0 when the range fits and centres it otherwise. The loader refuses a float that is infinite, NaN or a denormal.

## Making and freeing a field

| Call | What it does |
|---|---|
| `heightfield_load(&hf, "rom:/terrain/x.hf")` | one allocation, the file's size; returns a `HeightFieldLoadStatus` (`heightfield_load_status_name()`); anything but OK leaves an empty field and a log line (debug builds only: check the status) |
| `heightfield_free(&hf)` | frees it, leaves the field empty; remove its collider first |
| `heightfield_init(&hf, &HEIGHTFIELD_DEF(.samples = h, .cols = 17, .rows = 17, ...))` | a field over arrays you keep (generated at run time, a static table): no allocation; false and an empty field when the definition breaks a limit or holds a number that is not finite or is a denormal. A post with no radius or its top below its bottom, a box with a max below its min, or a solid with such a number leaves out that kind of solid (all the posts, or all the boxes) and logs once; the field and its other kind are kept |
| `heightfield_parse(&hf, data, size)` | a file already in memory (a malloc()ed block the field takes) |
| `heightfield_bytes(&hf)` | the heap it holds |

`HEIGHTFIELD_DEF` starts from one Blender unit between samples (64), a height step of 1, no ground outside; name what differs. `HeightField.edge` is `HEIGHTFIELD_EDGE_NONE` (default: no ground outside the rectangle) or `HEIGHTFIELD_EDGE_CLAMP` (the edge's height continues outward, for the point queries and vertical rays; slanted rays still end at the rectangle). The field's own queries follow a change at once; its collider's broadphase box (an EDGE_CLAMP field's reaches sideways to `HEIGHTFIELD_FAR`) is computed when it is registered, so set `edge` before `collision_add_heightfield()`, or call `collision_update_heightfield(world, handle)` after changing it: until then `collision_raycast()` and the walker still see the old rectangle.

## Queries

| Call | Answer |
|---|---|
| `heightfield_height(&hf, x, z, &y)` | the ground's height under (x, z); false over a hole, outside (EDGE_NONE) or for an empty field |
| `heightfield_sample(&hf, x, z, &s)` | height, unit normal, slope (rise over run), gradient |
| `heightfield_where(&hf, x, z)` | `HEIGHTFIELD_OVER`, `_HOLE_CELL`, `_OUTSIDE` |
| `heightfield_clamp_point(&hf, &x, &z)` | moves a point onto the rectangle (a flyer's floor, a spawn point) |
| `heightfield_raycast(&hf, &ray, &hit)` | the nearest hit on the surface or a solid within `max_distance`, as `collision_ray_aabb()` reports it; an infinite `max_distance`, or one past `HEIGHTFIELD_FAR`, counts as `HEIGHTFIELD_FAR`; a NaN or negative one, or a ray whose origin or direction is not finite, hits nothing |
| `heightfield_raycast_surface(&hf, &ray, &hit)` | the surface alone |
| `heightfield_overlap_sphere(&hf, &sphere, &hit)` | whether a sphere reaches into the ground or a solid; depth and normal |

No query allocates; the point queries cost a cell lookup and a bilinear blend (and a square root for the normal); a NaN or infinite coordinate is "outside", never converted (the VR4300 traps on that).

## The surface

Between four samples the ground is the **bilinear** patch through them, and every query answers for that same surface: a ray's hit is exact on the patch (a quadratic solved per cell the ray crosses, cells whose four heights lie below the ray skipped), so the hit's height is the one `heightfield_height()` gives there (the host tests check it on a field of bumps against stepping along each ray by hundredths). The normal is the patch's, smooth within a cell.

A mesh drawn from the samples is the patch's two triangles: it differs from the patch inside a cell by at most a quarter of the cell's twist (h00 − h10 − h01 + h11) at its centre, nothing on a planar cell. Everything under the surface is solid: a ray that starts on or under it hits at its origin (distance 0, with the normal of the ground above), a sphere below it overlaps, and a ray that enters the rectangle from its side below the surface meets that side. A ray meant to look along the ground (a line of sight from a walker's eye is fine; one from its feet is not) starts a hair above it. Over a hole there is nothing, and a hole has walls.

## The collider and physics

`collision_add_heightfield(world, &hf, layer, mask, userdata)` registers a field (`COLLIDER_HEIGHTFIELD`, static; the field must outlive it); `collision_collider_heightfield(c)` gives it back. What it changes:

- `collision_raycast()` and `collision_raycast_single()` hit it (its surface and solids);
- `collision_test_all()` reports a sphere overlapping it (against its boxes and other fields it reports nothing), `collision_overlap_sphere()` finds it;
- a **physics body** rests on it: the body's ground ray is an ordinary raycast ([PHYSICS.md](PHYSICS.md)), so `grounded`, `ground_normal` and D39's resting contact behave as on a box. The physics has no static friction: on a slope a body slides down at a speed its friction sets (the default ball about 36 · sin(slope angle) units a second) and rests where the ground is level or in a hollow;
- the **camera's collision** (`camera_set_collision()`) keeps the camera out of hills and posts with no change to the camera.

Moving a field is not supported: `collision_update_sphere()` / `_aabb()` leave it alone, `scene_object_set_collider()` refuses a field's handle (the object keeps what it had; logged once) and `scene_sync_colliders()` never moves one. Remove the collider before freeing the field; `scene_init()` empties the world anyway.

The field's solids are part of its collider: they share its layer and mask, and a ray or sphere that meets one reports the field's handle (the `CollisionResult`'s collider id, `WalkerResult.obstacle`) with no index of the solid. A game that must tell one tree from another, or put one on another layer, registers it as a collider of its own.

The kind is the first of the **external** collider kinds: the collider holds a pointer to its shape and a `ColliderShapeOps` with its ray and sphere tests (`collision_add_external()`), so `Collider` keeps its 64 bytes and a game that registers none links none of their code. A later kind would add a `COLLIDER_*` value and its ops; colliders from a model's parts (Phase 4 T5b) are ordinary boxes and spheres instead ([MODELS.md](MODELS.md#16-colliders-from-a-models-parts)).

**Shadows on the field** (Phase 4 T5b): `shadow_ground_world()` finds the field under a caster in the world it is registered with, so blobs lie in its slopes ([LIGHTING.md](LIGHTING.md#shadows-on-other-ground)); a model's projected shadow lies on the level of the field under it, right on flat ground and approximate on slopes.

## Walking

`walker_move(&def, world, feet, dx, dz, &result)` moves feet by a horizontal step and says what happened. The ground is the highest surface within reach under the feet: the world's height fields and the tops of its boxes and of the fields' solids, in `def.mask`'s layers. A step is refused when it climbs or drops more than the walker may, or ends where there is no ground (a hole, outside a field). How much it may depends on what it steps from and to: **on the terrain** (from a field's surface to a field's surface) `max_slope · length + slope_slack` up or down, the slope alone (a small slack for the surface's curve between samples); **onto or off a top** (a box's or a post's: a kerb, a stair, a platform's edge) `max_slope · length + step_height` up and `max_slope · length + max_drop` down. The step height is not granted on the terrain: given on every step, it would let short steps climb any hill. A refused step **slides** (`def.slide`): along the slope's contour (the step less its part up or down the slope), then along X, then along Z (`WALKER_SLIDE_CONTOUR`, default); along X, then Z (`WALKER_SLIDE_AXES`: a grid game, the valley's first walk); or not at all (`WALKER_SLIDE_NONE`). After the step the body, a vertical cylinder of `radius` from `feet + step_height` to `feet + height`, is pushed out of what stands in the way: the fields' posts and boxes and the world's spheres (their circle at the body's nearest height) and boxes (out through the nearest side), `iterations` passes. A box or post whose top is within `step_height` of the feet is ground, one wholly above the head is walked under (a bridge). Where a push leaves the feet on terrain a little higher than a step allows, they climb (a push is at most the overlap) unless that terrain is too steep to stand on (`WALKER_STEEP_REFUSE`); a push onto a top above the reach, off a ledge or into a hole is refused. When the passes run out with the body still overlapping something (a gap narrower than the body, two obstacles pushing it into each other), the feet stay where the step began, which is outside everything, and the result says so (`WALKER_UNRESOLVED`). Trigger colliders (`is_trigger`) are neither ground nor in the way.

The walker tests where a step ends; it does not sweep the body along it. A step longer than `max_step` (default: the radius) is therefore taken as equal **sub-steps** no longer than that, at most `WALKER_MAX_SUBSTEPS` (8) of them, so a step cannot pass through a wall or a post thinner than itself: at the default, a body of radius r moving up to 8r per call never skips an obstacle. Past `WALKER_MAX_SUBSTEPS · max_step` per call the sub-steps grow longer than `max_step` and a thin obstacle can be passed: cut such a move into several calls (a fast character at a low frame rate) or raise `max_step` only where nothing thin stands. The sub-steps stop at the first that is refused or leaves the ground: a walker reaches a hole, a ledge or a wall to within one sub-step, and one that steps off a ledge leaves the ground there (the rest of that call's step is the caller's, in the air). Each sub-step costs what a step does.

| `WalkerDef` field | Default | Meaning |
|---|---|---|
| `radius` | 20 | the body's radius (engine units) |
| `height` | 112 | the body's height above the feet |
| `step_height` | 16 | climbed onto a top without a slope (a stair, a kerb, a platform); what lies wholly below the feet plus this is stepped over |
| `max_slope` | 0.8 | the steepest slope walked, rise over run (about 39°), up and down |
| `slope_slack` | 0.25 | on the terrain, what a step may climb or drop beyond the slope: a tolerance, counted per step, so keep it small against a frame's step (the valley's first walk used 0.2) |
| `max_drop` | 32 | walked down off a top without a slope; deeper is a ledge |
| `ledges` | `WALKER_LEDGE_STOP` | `WALKER_LEDGE_STEP_OFF`: a step off a ledge or into a hole is taken, `grounded` false, `WALKER_LEFT_GROUND`: the caller falls (gravity is the caller's) |
| `slide` | `WALKER_SLIDE_CONTOUR` | see above |
| `steep` | `WALKER_STEEP_REFUSE` | terrain whose own steepest slope is above `max_slope` is never stepped onto (not across its contour, not at a slant, not down into it); a walker put or pushed onto it may only go down, and every step down is taken. `WALKER_STEEP_ALONG_STEP`: only the slope along each step counts, so a steep hill is walked across and climbed at a slant (the valley's first walk) |
| `mask` | `COLLISION_LAYER_ENV` | the layers that are ground or in the way |
| `iterations` | 2 | push-out passes (stops early when nothing moved) |
| `max_step` | 0 (the radius) | the longest sub-step; see above |

Build it with `WALKER_DEF(...)` (designated fields after the defaults). `WalkerResult` holds the end position (on the ground, or at the start's height when it left the ground), `grounded`, the ground's height, normal and slope, `hits` (`WALKER_HIT_SLOPE`, `_LEDGE`, `_EDGE`, `_OBSTACLE`, `WALKER_SLID`, `WALKER_BLOCKED` (the feet did not move at all), `WALKER_LEFT_GROUND`, `WALKER_UNRESOLVED`; over sub-steps, what any of them met), the obstacle's collider (the last one pushed out of; a field's handle for its solids) and a horizontal `wall_normal` toward the walker. `walker_ground(&def, world, x, z, below_y, &g)` gives the highest ground at or below a height: where to put a walker (`HEIGHTFIELD_FAR`), a landing.

The walker is not a character controller: no velocity, no gravity, no jumping, no turning, no animation. Phase 5's controller builds those on it. Keep `feet.y` as the last result's `ground_y` (the reference for the next step), and smooth a camera's height yourself if it should not follow steps at once (the valley eases its eye toward `feet.y + EYE_HEIGHT`).

## Solids: posts and boxes

A collision world holds `COLLISION_MAX_COLLIDERS` (64) colliders, and a forest has more trees than that. A field carries the obstacles that stand on it as **solids**: posts (vertical cylinders: trunks, pillars, lantern shafts) and boxes (walls, a stair's cheeks), up to `HEIGHTFIELD_MAX_POSTS` and `HEIGHTFIELD_MAX_BOXES`, from its file (`--posts`, `--boxes` in Blender) or its definition (`.posts`, `.boxes`). They are part of the field's collider: rays and the camera meet them, spheres overlap them, the walker slides along them and stands on their tops. They share the field's layer and mask, and a hit on one reports the field's handle with no index of the solid ([The collider and physics](#the-collider-and-physics)). They never move: change the arrays of a field made with `heightfield_init()` only while nothing queries it. Every query scans them one by one: each costs the walker a few comparisons per probe and per push-out pass, and a 2D test per ray (no spatial index: hundreds are fine, thousands are not; Bench = Terrain measures the valley's 85). For a few obstacles that are props of their own (a gate, a crate, something that moves) a model's parts give the world colliders instead, one slot each ([MODELS.md](MODELS.md#16-colliders-from-a-models-parts)); for many static ones on a terrain, solids.

## Seeing the field

`heightfield_debug_draw(&hf, scene_view_camera(), x, z, &HEIGHTFIELD_DEBUG_OPTS(...))` in `on_post_draw` (debug builds; it draws nothing in release builds) draws the grid's edges around a point in green, those steeper than `max_slope` in red, each sample's normal in white and the solids near it in yellow, as one-pixel lines over the frame (two thin triangles each, no Z test). `.cells` (default 4, at most `HEIGHTFIELD_DEBUG_MAX_CELLS` 6: a larger value is drawn as 6 and logged once) sets the window: n cells each way draw (2n + 1)² normals and 2 · (2n + 1) · 2n edges, (2n + 1)(6n + 1) lines plus the solids near the point. Each line is two triangles of about 100 bytes of frame queue each, and every queue of the engine's pool keeps its largest frame until a scene switch ([ENGINE.md](ENGINE.md)): the default window (225 lines) grows each queue to about 45 KB, the largest (481 lines) to about 96 KB. Use it while looking, not in a measured build. `heightfield_debug_describe(&hf, x, z, buf, size)` writes a HUD line: "ground 12.5 slope 0.35 cell 4,7", "over a hole" or "off the field". The terrain example has both (Start → Field Grid; [a picture in ares](images/terrain-example-grid-a3d.png)); the valley logs the sample under the camera in its `VALLEY_FREE` rows.

## Several fields

Register as many as the world holds, each with its own origin: tiles of a larger world side by side (the walker crosses from one to the next: the ground is wherever any field answers), or one field above another (a terrace whose underside is not walked): the walker stands on the highest one within reach of its feet. Loading and freeing tiles while a scene runs is the game's (remove a tile's collider before freeing it); streaming them from the ROM during play is not part of the engine yet.

## Limits

| Limit | Value | Where |
|---|---|---|
| Samples along a side | `HEIGHTFIELD_MAX_SIDE` 1024 (at least 2) | `heightfield.h` (`#ifndef`) |
| Samples per field | `HEIGHTFIELD_MAX_SAMPLES` 65,536 (128 KB) | |
| Posts, boxes per field | `HEIGHTFIELD_MAX_POSTS` 1024, `HEIGHTFIELD_MAX_BOXES` 256 | |
| Height range | 65,535 steps of `height_step` | the source |
| Fields per world | `COLLISION_MAX_COLLIDERS` (64, with everything else) | `collision.h` |
| A ray's reach | `HEIGHTFIELD_FAR` (1e9) | `heightfield.h` |
| Sub-steps per walker call | `WALKER_MAX_SUBSTEPS` 8 (no sweep beyond `max_step` each) | `walker.h` (`#ifndef`) |
| Debug drawing's window | `HEIGHTFIELD_DEBUG_MAX_CELLS` 6 cells each way | `debug/heightfield_debug.h` (`#ifndef`) |

By default (`WALKER_STEEP_REFUSE`) terrain steeper than `max_slope` is ground the walker does not stand on: it is refused whatever the step's direction, so a slide along a steep hill's contour stops at its foot instead of carrying the walker onto it, and from such ground (where a spawn or a push put it) every step down is taken. `WALKER_STEEP_ALONG_STEP` is the valley's first walk's rule: only the slope along the step counts, so a hillside steeper than the limit is crossed along its contour and climbed at a slant (a zig-zag path up it is walkable); there a walker can end on ground from which every way down is too steep, and only a level step moves it.

Over the limits a load is refused (`HEIGHTFIELD_LOAD_LIMIT`) and the tool refuses the source. What the format cannot say: overhangs, caves, bridges (a box collider over the field), a step narrower than a cell (it becomes a ramp: make the cell smaller or put a box there), moving ground (box colliders), holes smaller than the cells around one sample. A field is not a triangle-mesh collider: a model's walls and rooms need colliders of their own.

The walker does not sweep: a call moves at most `WALKER_MAX_SUBSTEPS · max_step` without the risk of passing a thin obstacle ([Walking](#walking)).

The sphere test against the ground (`heightfield_overlap_sphere()`, and through it `collision_test_all()` and `collision_overlap_sphere()`) uses the plane touching the surface under the sphere's centre. It is exact on a planar cell and close on a gently curved one; it is wrong where the ground bends sharply within the sphere's radius:

- on a ridge's crest it over-reports: the plane under the centre leans to one side, so a sphere just above the crest overlaps, with a sideways normal;
- in a V (a ditch, the foot of a slope) it misses: the sides rising within the radius are not tested, only the bottom under the centre;
- beside a cliff or a steep wall whose foot is over lower ground it misses the wall;
- at a hole's walls it misses: over the hole there is no plane, and beside it the plane does not see the edge.

The walker and the rays have none of these errors (they test the surface itself); a physics body's ground contact is its ray, so it rests correctly. Use the sphere test for coarse questions (is this projectile in the ground?), and a ray or the walker where the answer must be exact.

## Memory and costs

**Heap per field:** the file, `40 + 2 · cols · rows (padded to 4) + 20 · posts + 24 · boxes` bytes: the valley's 97 × 105 field with 81 posts and 4 boxes is 22,128 bytes; the example's 17 × 17 with 3 and 2, 728. A field over your own arrays costs nothing on the heap. **Static RAM:** none per field (a `HeightField` is 64 bytes where you keep it); the code, in a release build that uses all of it: the queries, rays and collider about 11.5 KB, the walker 6 KB, the loader 1.9 KB, the HUD line 0.5 KB (debug builds add the drawing). A game that calls none of it links none of it; the collision module's dispatch to external kinds is about 230 bytes in every game. In the demo with Tiny3D (980 KB of 1,024) the valley's table left 20.9 KB of static data and the terrain code it now calls took about 20 KB: the field's 22 KB live on the heap only while the valley runs.

**Time:** Bench = Terrain (`make BENCH=1 BENCH_KIND=TERRAIN`, boot-only, compiled only into a ROM that runs it) runs each operation in batches on the valley's field in the scene's update and prints a `BENCH_TERRAIN` row per step: `param,op,count,frames,us_per_op,us_per_op_max_frame,ms_per_frame,found_pct` (and `BENCH_TERRAIN_META`: the load's time and the field's size). Its operations: `height`, `sample`, `ray_down`, `ray_256`, `ray_1024`, `ray_4096` (slanted rays of those lengths), `world_ray` (`collision_raycast()` through the scene's world), `sphere`, `walker`. On the Analogue 3D (3Dos 1.7.0, Unleashed+; 2026-12-06, the record `docs/benchmarks/2026-12-06-p4-x1-m1-h1-terrain-bootbench-debug-a3d.csv`), the valley's field (97 × 105 points, 81 posts and 4 boxes; loaded in 9.7 ms):

| `BENCH_TERRAIN` op (count a frame) | µs each | Share of a 60 FPS frame's 13.3 ms (80 %) per 100 operations | of a 30 FPS frame's 26.7 ms |
|---|---|---|---|
| `height` (800) | 2.9 | 2.2 % | 1.1 % |
| `sample` (800): height, normal, slope | 4.0 | 3.0 % | 1.5 % |
| `ray_down` (500): straight down, the field and its 85 solids | 27–29 | 21 % | 11 % |
| `world_ray` (500): the same through `collision_raycast()` | 34–37 | 27 % | 13 % |
| `ray_256` (200): slanted, about 4 cells | 41 | 31 % | 15 % |
| `ray_1024` (100): about 16 cells | 65 | 49 % | 24 % |
| `ray_4096` (50): about 64 cells | 94 | 71 % | 35 % |
| `sphere` (500): radius 20 near the ground | 19 | 14 % | 7 % |
| `walker` (100): one step each of 100 walkers among the 85 solids | 78–81 | 60 % | 30 % |

The ranges are two builds of one day (the stage's own sitting and the wave's last): the ray and walker steps move by 2 to 3 µs with where the code lands, like all cold code. ares had said about 1.8 times these figures in the same proportions. What they say: a point query is 3 to 4 µs; a ray or a walker step on the valley costs mostly its solids (85 tested one by one: the field keeps no index of them) plus a quadratic per cell crossed, about 1 µs a cell; **a game with one walker and a dozen physics bodies' ground rays spends under half a millisecond a frame** (80 µs + 12 × 29 µs), and one that casts hundreds of rays a frame has to budget them: 100 long rays are a third of a 30 FPS frame's budget.

Rules of thumb that hold whatever the figures: a ray costs one quadratic per cell it crosses, so a long ray across a fine grid is the expensive query; a walker call with no step makes 1 ground query; otherwise each sub-step makes 1 for its start, 1 for the step, up to 3 for the slides and 1 after a push-out (at most 6), and up to `iterations` push-out passes plus one check pass, each over every collider and solid in its mask.

## The valley

The demo's Tiny3D scene ([SHOWCASE2.md](SHOWCASE2.md)) walks on a field: [assets/blender/valley_art.py](../assets/blender/valley_art.py) writes `assets/terrain/valley.json` from the function that shapes its terrain (the stairs as ramps, the shrine's plinth), with the round things in the way as posts and the stairs' cheeks as boxes (`blender --background --factory-startup --python assets/blender/valley_art.py -- --ground-only` writes it alone, without Fast64). The scene registers it and moves its camera's feet with a walker set as its first walk was (`WALKER_SLIDE_AXES`, a step, slack and drop of 0.2, one push-out pass), and keeps the feet one sample inside the field as that walk did (the outermost ring of heights only shapes the cells beside it): host tests replay that first walk's code against the walker step for step, and `make VALLEY=1` walks a fixed script after its views (`VALLEY_WALK` rows) that two builds can compare ([LARGE_SCENES.md](LARGE_SCENES.md#5-what-the-engine-does-not-do-yet)). Since its last art pass (E2) the valley also lays its shadows on the field: the ground under each lantern and gate post found once at init (`heightfield_sample()`), and whether a projected shadow fits the ground along its length checked when the sun changes (`heightfield_height()`) ([LARGE_SCENES.md](LARGE_SCENES.md#the-cpu-path-layer-in-the-same-frame)); the host tests check the lanterns' places in `src/scenes/valley_calc.h` against the field's posts (`tests/host/test_valley.c`).

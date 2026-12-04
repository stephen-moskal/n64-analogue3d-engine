# Mesh Levels of Detail

A level of detail (LOD) chain is up to four meshes of one object: level 0 the full detail, each next level coarser (ROADMAP_v2 Phase 3 S10). Each frame the scene picks a level per object from how far away it is, in units of its own size, and points the object at that level's mesh. Distant objects then cost fewer triangles, and the engine is CPU-bound on triangles (about 9 µs each on the Analogue 3D, [BENCHMARKS.md](BENCHMARKS.md)).

The selection happens in the scene's update and writes the one `const Mesh *` the draw loops read: a scene object's `SceneObject.mesh`, or an instance-table entry's through `instance_set_mesh()` / `instance_matrix_set_mesh()` ([RENDERING.md](RENDERING.md#drawing-many-objects)). `mesh_draw()` and the pinned per-object loops know nothing about LOD, so the render path's cache layout ([HARDWARE.md](HARDWARE.md)) is unchanged: the stage is hot-neutral.

## Files

| File | Contents |
|---|---|
| [src/render/mesh_lod.h](../src/render/mesh_lod.h) | `MeshLOD`, the selection (`mesh_lod_pick`, `mesh_lod_select`, the precomputed `MeshLodBands`), chains from files (`MeshLodChain`) |
| [src/render/mesh_lod.c](../src/render/mesh_lod.c) | the implementation. No rendering dependencies: compiled into the host tests ([tests/host/test_mesh_lod.c](../tests/host/test_mesh_lod.c)) |
| [src/scenes/demo_lod.c](../src/scenes/demo_lod.c) | the demo's chains, its four boulders and the LOD option |
| [src/scenes/bench_lod.c](../src/scenes/bench_lod.c) | Bench = LOD |
| `assets/meshes/boulder.json`, `boulder_lod1.json`, `boulder_lod2.json` | a rock from Blender: 60, 30, 14 triangles on 32, 17, 9 smooth vertices, one face group each, material `boulder_stone` |
| `assets/meshes/barrel_lod1.json`, `barrel_lod2.json` | levels 1 and 2 of `barrel.json` (60 triangles): 32 (6 segments × 3 rings) and 16 (5 × 2) |
| `assets/meshes/sphere_lod1.json`, `sphere_lod2.json` | levels 1 and 2 of the C sphere (`mesh_defs.c`, 60 triangles): 36 and 16 triangles, UV spheres of 6 × 4 and 4 × 3 longitude × latitude bands, the same radius and material |

## The metric

An object's level comes from **distance / world bounding radius**: the distance from the eye to the centre of level 0's bounding sphere, placed by the object's position and scale, over that sphere's radius times the object's largest axis scale. A boulder scaled up switches farther away than a small one, and every object of the same apparent size switches at the same distance. Rotation is ignored: it moves an off-centre bounding sphere by at most its offset, well inside the hysteresis for meshes built around their origin. Every level is measured against level 0's bounds, so the metric does not change with the level drawn.

Everything is compared squared (no `sqrtf` per object): level k is used from `dist² ≥ ratio[k]² × radius²`.

**Default switch ratios: 8, 16, 32** (`MESH_LOD_DEFAULT_RATIO` for level 1, doubling after it; `mesh_lod_set_ratio()` changes one). With the engine's 60° vertical field of view on 240 lines, an object's bounding radius covers 240 / (2 tan 30°) / ratio pixels on screen: about 26 pixels at 8 radii, 13 at 16, 6.5 at 32. The levels are built by halving the triangles, so each one starts where the halved detail is about as fine as the previous level's was at its own start: the boulder's switch from 60 to 30 triangles happens where its radius is ~26 pixels, small enough that a decimated silhouette reads the same, and level 2 (14 triangles) is only seen below ~13 pixels. From the demo's start view the two boulders in front (scale 55 and 70, 600–900 units away) are at level 1 (Tint shows them green); orbiting close to one brings it to level 0, zooming out (the camera goes to 1,500) takes the far ones to level 2.

**Hysteresis ±10 %** (`MESH_LOD_DEFAULT_HYSTERESIS`, `mesh_lod_set_hysteresis()`, 0 to 0.5): an object at level k−1 goes to k only from `ratio[k] × 1.1`, and comes back only below `ratio[k] × 0.9`. Between the two it keeps the level it has, so an object sitting on a boundary, or a camera bobbing at a switch distance, does not flip levels every frame (the visible "pop" happens once). Ten percent of the distance is a band of 1.6 radii at level 1's switch: the bench camera (an orbit of radius 1100, a full turn in ~31 s) needs at least 0.7 s to cross the band of a boulder of radius 100, and the host test's object wobbling ±8 % around a switch point for 1,000 frames never switches, while one moving out and back past the band switches exactly twice. The first pick of an object (no previous level, `prev = -1`) uses the plain ratios.

**Global bias.** The eye carries a bias that multiplies every distance: 2 makes every switch happen at half the distance (coarser levels sooner, a performance setting), 0.5 at twice the distance. `mesh_lod_eye(eye, bias)` once per frame; 1 is neutral.

## Selection

| Call | For |
|---|---|
| `mesh_lod_pick(lod, &eye, &pos, &scale, prev)` | one object from its transform: any scale per object. The demo uses it for its ~12 mesh objects |
| `mesh_lod_bands(&bands, lod, &scale, bias)` + `mesh_lod_band_select(&bands, dist², prev)` | many objects of one chain at one scale: the switch points precomputed as squared distances to the object's origin (the centre offset folded into the eye by `mesh_lod_band_eye()`), so per object it is one squared distance and two compares, inline, no call. Picks the same levels as `mesh_lod_pick()` (the host test compares 120,000 picks: no difference) |
| `mesh_lod_select(lod, dist², radius², prev)` | the bare rule, for callers with their own distances |
| `mesh_lod_level_of(lod, mesh)` | the level a mesh pointer is in a chain, or −1 (how the demo finds an object's current level) |

Each takes the object's previous level for the hysteresis, so the caller keeps one small integer per object (or, as the demo, finds it from the mesh pointer).

```c
// once per frame, in on_update (after the camera moved)
MeshLodEye eye = mesh_lod_eye(scene->camera.position, 1.0f);
for (int i = 0; i < n; i++) {
    SceneObject *o = &scene->objects[first + i];      // this scene's objects of the chain
    int l = mesh_lod_pick(&chain.lod, &eye, &o->position, &o->scale, level[i]);
    if (l != level[i]) { level[i] = l; o->mesh = chain.lod.level[l]; }   // the engine draws o->mesh
}
```

## Chains from files

Naming contract: `rom:/meshes/<name>.mesh` is level 0, `<name>_lod1.mesh` level 1, `<name>_lod2.mesh` level 2, `<name>_lod3.mesh` level 3, from the sources `assets/meshes/<name>.json`, `<name>_lod<k>.json` (the Makefile's mesh rule builds every JSON; [MESH_SYSTEM.md](MESH_SYSTEM.md) "Runtime meshes"). From Blender: export each decimated copy in JSON mode under the level's name ([BLENDER_MCP.md](BLENDER_MCP.md)). Give every level the same origin and about the same bounding radius: the metric uses level 0's bounds for all of them. A level may have a group of more than 32 vertices: the build splits it, copying only the vertices on the seams, and its note says what it became (a 42-vertex smooth rock: 2 groups, 53 vertices; [MESH_SYSTEM.md](MESH_SYSTEM.md#what-happens-to-my-mesh-and-what-it-costs)). What matters for a level is its block: keep each under the 2,560-byte colour window (the note says when one is not), and the coarse levels small, since every split part also costs a group's setup per draw.

```c
static MeshLodChain rock;                                  // ~3.8 KB of BSS: four Mesh structs
mesh_lod_chain_load(&rock, "rom:/meshes", "boulder", NULL, resolve, ctx);   // after scene_init()
if (rock.lod.count == 0) { /* not in the ROM */ }
... rock.lod.level[k] ...
mesh_lod_chain_free(&rock);                                // on_cleanup
```

- `mesh_lod_chain_load()` loads level 0, then each next level while its file exists (a `stat()` first: a missing level is the end of the chain, not an error, and is not logged), through `mesh_load()` with the caller's texture resolver. It returns the level count.
- A level that fails to load (bad file, over a limit) is freed and ends the chain: a coarser level after a hole would skip one. A failed level 0 stays as the loader's empty mesh, which draws nothing, so a chain whose level 0 was tried always has a level 0.
- With a `base` mesh, level 0 is that mesh (built in C, not owned by the chain) and the loads start at `<name>_lod1.mesh`: the demo's sphere chain is `mesh_defs_get_sphere()` plus `sphere_lod1/2.mesh`.
- `mesh_lod_chain_begin()` + `mesh_lod_chain_load_next()` load one level at a time (the demo and the bench use them to log each level's heap and load time).
- The viewer lists every level file as its own entry, so a level can be looked at alone ([VIEWER.md](VIEWER.md)); Bench = Assets leaves them out (`mesh_lod_is_level_file()`: `<name>_lod<digits>.mesh`) and keeps its Phase 3 S4 files at their S4 params.
- `mesh_lod_chain_free()` frees the levels it loaded (`mesh_cleanup()`) and empties the chain; safe on an empty chain. A scene frees its chains in `on_cleanup`, after which the object pointers into them must not be drawn (the scene's objects go with it).

Each level is a separate geometry block placed by `mesh_finalize()` in the D-cache colour window (`ENGINE_GEOMETRY_COLOUR_LO`–`_HI`, D26): blocks pack from the window's start and wrap, so a chain's levels share colours with each other. Two levels drawn in the same frame can then evict each other's lines; with three levels of ~1–3 KB this costs less than drawing everything at level 0, but keep coarse levels small. Since Phase 3 S12c the levels that fall in one pass through the window also share one allocation ([MESH_SYSTEM.md](MESH_SYSTEM.md#geometry-placement-s91-d26)), so a small level costs its own bytes, not the 1.3–3.8 KB of padding in front of its colour.

What the levels cost (Bench = LOD's `BENCH_LOD_CHAIN` rows, debug ROM in ares, the two chains loaded one after the other after `mesh_placement_reset()`; heap is `sys_get_heap_stats()` before and after the load, so it includes the padding that puts the block at its colour; *heap S12c*: since geometry pages, ares 2026-12-03, where a level that joins its pass's page shows 0 and the one that opens a page shows the page less what shrinking the previous one gave back):

| Mesh | File | Load (ares) | Heap | Heap S12c | Vertices / triangles / groups | Block | Colours |
|---|---|---|---|---|---|---|---|
| boulder | 1,440 B | 3.4 ms | 2,824 B | 2,824 B | 32 / 60 / 1 | 1,504 B | 0x0520–0x0B00 |
| boulder_lod1 | 785 B | 2.8 ms | 3,672 B | 3,880 B | 17 / 30 / 1 | 848 B | 0x0B00–0x0E50 |
| boulder_lod2 | 433 B | 2.6 ms | 1,816 B | 3,672 B | 9 / 14 / 1 | 496 B | 0x0520–0x0710 |
| barrel | 1,987 B | 3.7 ms | 3,448 B | 1,816 B | 48 / 60 / 3 | 2,128 B | 0x0520–0x0D70 |
| barrel_lod1 | 1,248 B | 3.1 ms | 2,696 B | 3,448 B | 30 / 32 / 3 | 1,376 B | 0x0520–0x0A80 |
| barrel_lod2 | 832 B | 2.7 ms | 3,656 B | 0 B | 20 / 16 / 3 | 960 B | 0x0A80–0x0E40 |

Before S12c a three-level chain cost 8–10 KB of heap here, of which the coarse levels' geometry is under 2 KB: most of a small level's heap was the padding to its colour. With pages the two chains take 15,640 B instead of 18,112 B, at the same colours. Levels share a page only when they fall in one pass through the window: here only barrel_lod2 does (it joins barrel_lod1's page, which keeps its reserved end, 224 B, until the next reset: the chains load in a step, after the scene system's `mesh_placement_trim()`); boulder is the first block after the reset and gets an allocation of its own, and boulder_lod1, boulder_lod2, barrel and barrel_lod1 each open a page that the next level does not fit in, so each costs what it did. Small levels loaded one after another are where pages save most (the Showcase: 12.5 KB, [MESH_SYSTEM.md](MESH_SYSTEM.md#geometry-placement-s91-d26)). No level runs past the window's end (`past_max` 0). The boulder's levels show the wrap: level 2 starts again at the window's first colour, on level 0's lines. (An earlier boulder, 80 / 40 / 20 triangles on 85 vertices in three groups, had a 3,408 B level 0 that ran 336 B past the window; the chain was re-exported lighter. Since Phase 3 S12c the same level 0, 42 smooth vertices in one group, splits into 2 groups of 53 vertices and a 2,336 B block inside the window: it is `tests/host/data/test_mesh_boulder42.json`.)

## Tint

The demo's LOD option has a third choice, **Tint**: every loaded level past 0 is drawn in a flat colour (level 1 green, 2 blue, 3 magenta; level 0 keeps its own colours) with `mesh_set_material()`, and Off / On put the loaded colours back. It shows at a glance which objects are at which level and where the switches happen while orbiting.

## The demo

Start → Settings → **LOD = Off / On / Tint** (default On). Four boulders sit at the floor's corners (scales 55–80, partly sunk, turned), each with a sphere collider like the demo's other mesh objects (level 0's bounding sphere grown by its centre's offset; the ball bounces off it, the camera stops at it, transform mode moves it), and the sphere and the physics ball use the sphere chain. Every frame `demo_lod_update()` (in the demo's update, after the options) picks a level for each shadow-casting mesh object whose mesh is a level of one of the two chains, from the camera of the last frame, and rewrites the object's mesh pointer. The shadows follow, since they read the same pointer. Off puts every object back at level 0.

At boot the demo logs one `DEMO_LOD,<chain>,<level>,<status>,tris=,heap=` row per level loaded: boulder 60 / 30 / 14 triangles taking 2,824 / 3,672 / 1,816 B of heap, sphere levels 1 and 2 (36 / 16 triangles) 2,792 / 3,320 B: 14.4 KB of heap for five extra geometry blocks (Phase 3 S10; since S12c the blocks share pages and the rows read 3,384 / 0 / 3,672 and 0 / 0: 7.1 KB, the level that opens a page carrying it, ares 2026-12-03), plus 7.8 KB of heap for the two `MeshLodChain` structs (allocated in `demo_lod_init()`, freed in `demo_lod_cleanup()`) and 768 B of BSS for the saved materials. The demo's object table grew from 8 to 12 entries for the boulders.

From the start view (debug ROM in ares, the camera at rest, seconds 8–19 of the boot log): LOD off draws 236 triangles in 6.50 ms of draw time; LOD on draws the two boulders in front at level 1 and needs 5.58 ms (−14 %), for 30 µs more update time (the selection of 13 objects). The boulders' four colliders (the HUD's COL count goes from 4 to 8) cost ~70 µs of update time in ares (0.49 against 0.42 ms with LOD off, measured against the build before they were added).

## Bench = LOD

`make BENCH=1 BENCH_KIND=LOD`, or Start → Debug → Bench = LOD, then Scene = Benchmark (not in All). param = variant × 1000 + objects:

| Step | Variant | Objects | What |
|---|---|---|---|
| 0–8 | 0 off / 1 on / 2 bias 2 | 16, 32, 64 | the boulder field, interleaved at each count |
| 9, 10 | 5 off / 6 on | 64 | the barrel chain |
| 11 | 7 | 64 | boulders, on, selected with `mesh_lod_pick()` per object instead of the bands |
| 12–15 | 3 animated / 4 static | 16, 32 pillars | 4 point lights, [LIGHT_ANIM.md](LIGHT_ANIM.md) |
| 16 | 8 | 16 pillars | the animated lights, the update timed a second time with the caches warm (`anim_warm_us`) |

The field: boulders (scale 100, radius ~100) spread evenly over a disc of radius 1000 around the orbit's target (a sunflower pattern: the golden angle between neighbours), so the frame-locked camera (orbit distance 1100) sees them from ~650 to ~2000 units at any count, and 16, 32 and 64 boulders have the same spread of levels. The chains (their structs on the heap, ~7.8 KB) are loaded once per run, at the first step, from the window's first colour (`mesh_placement_reset()`), and freed when the run leaves the kind (`teardown`). Selection runs in the kind's `update` hook after the camera path moved (`camera_update()` first, so the eye is this frame's) and rewrites the instance table with `bench_set_instance()` when a level changes; its time is measured with `TICKS_READ()` around the loop.

Rows (debug ROMs, `debugf`):

```
BENCH_LOD_CHAIN_HDR,chain,level,status,file_bytes,load_us,heap_bytes,verts,tris,groups,block_bytes,colour_lo,colour_hi,past_max,ratio,radius
BENCH_LOD_HDR,kind,step,param,variant,chain,objects,levels,bias,tris,l0,l1,l2,l3,switches,select_us,select_max_us,anim_us,anim_max_us,lights,anim_warm_us
```

`tris` is the drawn triangles per frame (the scene's BENCH row counts the same), `l0`–`l3` the objects per level averaged over the measured frames, `switches` the level changes over the 240 measured frames (all objects), `select_us` / `select_max_us` the selection loop's mean and worst time per frame, `anim_*` the light animation's ([LIGHT_ANIM.md](LIGHT_ANIM.md)). One `BENCH_LOD_CHAIN` row per level loaded: file size, load time, heap taken (`sys_get_heap_stats()` before and after), counts, the geometry block's size and colours.

First results, debug ROM in ares (2026-12-02; ares is ~1.8× slower than the Analogue 3D on the mesh steps, so compare within the run, not with console rows):

| Step | Triangles | CPU ms | FPS | Levels 0 / 1 / 2 (mean) | Switches | Selection µs (max) |
|---|---|---|---|---|---|---|
| 16 boulders, off / on / bias 2 | 394 / 204 / 111 | 14.04 / 8.15 / 5.50 | 59.9 / 59.8 / 59.8 | on: 1.7 / 11.2 / 3.1 | 6 / 3 | 39.4 (57) / 38.2 |
| 32 boulders, off / on / bias 2 | 778 / 417 / 225 | 26.50 / 15.01 / 9.44 | 37.7 / 59.8 / 59.8 | on: 5.1 / 20.9 / 6.0 | 8 / 6 | 62.0 (70) / 61.1 |
| 64 boulders, off / on / bias 2 | 1519 / 792 / 433 | 50.09 / 27.42 / 16.96 | 20.0 / 36.4 / 58.5 | on: 9.9 / 40.9 / 13.2 | 21 / 13 | 91.6 (224) / 89.6 |
| 64 barrels, off / on | 1537 / 769 | 47.78 / 26.80 | 20.9 / 37.3 | on: 9.0 / 41.2 / 13.8 | 18 | 92.4 (204) |
| 64 boulders, on, `mesh_lod_pick` | 792 | 27.56 | 36.3 | 9.9 / 40.9 / 13.2 | 21 | 191.2 (336) |

At 64 objects LOD on draws 48 % fewer triangles and needs 45 % less CPU than off with the boulder chain (60 / 30 / 14 triangles), 50 % fewer and 44 % less with the barrel chain (60 / 32 / 16); bias 2 another 45 % fewer boulder triangles. The selection costs ~1.4 µs per boulder in ares; cold per-frame code runs ~1.7 times faster on the Analogue 3D, so 64 boulders should take ~55 µs there. The same levels come out of the bands and of `mesh_lod_pick` (identical histograms and switch counts), the bands in half the time. 21 switches over 240 frames of 64 boulders is one switch per ~730 object-frames: boulders crossing a switch distance as the camera orbits, not flicker. (With the earlier, heavier boulder chain, 80 / 40 / 20 triangles: −55 % triangles and −56 % CPU at 64.)

**Acceptance** (on the console, same ROM): LOD on at 64 boulders ≥ 40 % fewer triangles and ≥ 25 % less CPU than off; selection ≤ 0.1 ms per frame for 64 objects; few switches (no flicker: the host test, and `switches` small against 64 objects × 240 frames); 4 animated lights ≤ 20 µs per frame and within ±5 % of the static lights' CPU.

## Limits

- Up to 4 levels (`MESH_LOD_MAX_LEVELS`); level 0's bounds stand for every level.
- No cross-fade between levels: a switch pops. The ratios put it where the object is small and the hysteresis makes it happen once.
- Selection is the scene's job, once per frame per object; nothing in the engine does it automatically, and the draw loops draw whatever mesh they are given.
- A chain is ~3.8 KB of static or heap memory for its four `Mesh` structs on top of the geometry blocks.

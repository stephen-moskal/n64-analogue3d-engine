# Showcase

A scene that looks like a place rather than a test (ROADMAP_v2 Phase 3 S15): a small shrine courtyard built from the Blender meshes, the relic cube (the demo's classic cube, now set in a bronze frame) turning over its pedestal in the middle, under four times of day. It uses what Phase 3 added: runtime meshes from Blender, levels of detail, animated point lights, smooth (Gouraud) shading, the sky panorama and the colour grade. It is also its own benchmark: its auto tour holds ten named views, measures each one and prints a `SHOW` row per view.

To build a scene like it for your own game, read [How a scene like this is built](#how-a-scene-like-this-is-built) and the [decision guide for drawing many objects](#drawing-many-objects-a-decision-guide) near the end of this page.

Sources:

| File | What |
|---|---|
| `src/scenes/showcase_scene.c/.h` | the scene: loading, lights, particles, LOD selection, controls, HUD, the tour's rows and pictures (no pinned code: the props are the engine's matrix table) |
| `src/scenes/showcase_view.c/.h` | its pure logic: the layout (`show_props`), the times of day, the views, the tour's sequencing and camera, the HUD lines and the `SHOW` / `SHOW_DETAIL` rows (host-tested in `tests/host/test_showcase.c`) |
| `assets/meshes/relic_cube.json`, `pedestal*.json`, `column*.json`, `torch*.json`, `pine*.json` | the scene's own meshes (the orchestrator exports them from `assets/blender/showcase.blend` and commits that source); it also uses `arch`, `barrel*`, `crate`, `boulder*` |

## Entering and leaving

The Showcase is reached with Start → Debug → Scene = Showcase. In a build without Tiny3D (`make T3D=0`) it is the scene the game boots into, and the one it comes back to when a benchmark ends (`main.c`, `GAME_SCENE_HOME`); it was so in every build from 2026-12-03 (before that the game booted into the original demo, which is now the Legacy scene) until 2026-12-06, when the shrine valley ([SHOWCASE2.md](SHOWCASE2.md)) became the default build's home scene. **Start** opens the Start menu ([MENU_SYSTEM.md](MENU_SYSTEM.md); the engine's driver, `src/ui/menu_driver.c`): its Debug tab switches to the other scenes (Scene = Benchmark / Viewer / Legacy) and back (Scene = Showcase). Of the game's options the scene applies the system ones (frame rate, UI style of the menu, latency, rumble, VI filter and gamma, the Sound tab), **Debug Text** (its HUD) and **Reset Scene**; the others belong to the Legacy scene and are greyed out here, because the scene's own buttons set its time of day, shading and level tint. While the menu is open the courtyard keeps moving and the scene's buttons rest; a running tour ends when the menu opens (`SHOW,ABORTED`). The Debug tab's D-Up (overlay pages) and D-Down (CSV dump) work as everywhere, and Reset Soak resets this scene (0 B over ten resets). `make SHOWCASE=1` adds the measured tour at boot (below).

The scene starts at the first view, by day, every time it is entered, with the materials' own shading: every `scene_init()` puts the shading override back to the game's default (Wave 5, F23; [SCENE_SYSTEM.md](SCENE_SYSTEM.md#what-a-scene-starts-from)), so C-Right here or in the viewer does not reach the next scene.

## Controls

| Input | Action |
|---|---|
| Stick | orbit the camera around the relic (the camera stays between 0.06 and 1.25 rad of elevation, 200 and 1200 units away) |
| C-Up / C-Down | zoom in / out |
| A | next time of day: Day, Sunset, Dusk, Night |
| B | LOD tint on / off: every level past 0 in a flat colour (level 1 green, 2 blue), as the demo's LOD = Tint |
| C-Right | shading: smooth materials as authored, or every one flat (`mesh_set_shading_override`, as in the mesh viewer) |
| R / L | next / previous view (the camera glides there; the time of day stays) |
| Z | auto tour on / off (looping; it owns the camera, the time, the tint, the shading and the particles' blend while it runs) |
| Start | the Start menu (any player; the opener drives it) |

Player 1 drives the scene; any player's Start opens the menu. The bindings are a context of the scene's own ("Showcase", consuming, pushed for every player in `on_init`, popped in `on_cleanup`); D-Up and D-Down stay free for the engine's debug context. The Input overlay page names the scene's actions while it runs. The HUD's second line names the view (`TOUR 3/10 relic`, `VIEW …` after L/R, `FREE CAMERA` after the stick) and what is in effect: `TINT`, `FLAT`, `ADD` (additive particles).

## The courtyard

Every mesh fits a ±1 box and gets its size from the object transform. **Every scale is uniform**: Phase 3 S5 lights smooth materials in object space only for a rotation times a uniform scale (a stretched prop lights in world space, ~38 % more time on smooth meshes; [RENDERING.md](RENDERING.md)), so the props keep their Blender proportions. The floor is the engine's floor grid (±500, at y = −100).

| Prop | Mesh (levels: triangles) | Count | Scale | Shadow |
|---|---|---|---|---|
| relic | `relic_cube` (44): six textured faces (`face_*` sprites), one smooth bronze frame | 1 | 34 | projected |
| pedestal | `pedestal` (66 / 32), its top at its origin | 1 | 80 | none |
| columns | `column` (36 / 32 / 13) | 4, on the corners of a square, radius 300 | 110 | none |
| gate | `arch` (56) | 1, at z = −430 | 120 | none |
| torches | `torch` (26 / 16) | 2, either side of the relic | 50 | none |
| barrels | `barrel` (60 / 32 / 16) | 3 | 28 | none |
| crates | `crate` (12, textured) | 2, one on the other | 24 | none |
| boulders | `boulder` (60 / 30 / 14) | 3, sunk like the demo's | 36–56 | none |
| pines | `pine` (26 / 14) | 5, at the floor's edge | 100–115 | none |

22 props, as many as the draw table holds (below), 22 `mesh_draw` calls a frame at most; 18 of them have levels. The relic turns (0.45 rad/s), bobs (±5 units over 3.2 s) and rocks a little (±0.1 rad); the update rebuilds its matrix every frame. The others' matrices are built once.

**Lights** (the engine's four point lights): 0 the relic's own, a warm pulse at its centre (`light_anim_pulse`, 2.6 s; it lights the pedestal, the floor and the torches around it, not the relic's faces); 1–2 the torches' flicker (`light_anim_flicker`, 10 noise points a second, ±6 % radius); 3 the **wisp**, a cold light circling the courtyard at radius 190 every 11 s (`light_anim_orbit`) with a trail of motes. A time of day lights the first one, three or four of them (`show_time_lights()`).

**Particles** (4 of 8 emitters, 52 of 128 particles): sparkles around the relic (always), a flame on each torch (with its light), the wisp's trail (with its light). The flames are textured since Phase 3 S7b: each particle a frame of the `flame16` sheet (the Blender flame halved to 16×16 frames, 1 KB of CI4: one upload per frame for both torches) by its age, warm white fading to orange, scale 9 → 4 (the flat flames were 5.5 → 1.5: the flame fills about half its frame). The same rate and lifetimes as the flat flames: the views' particle counts and triangles stay as they were; the SHOW rows' `particle_us` grows where the torches burn: in ares 0.35–0.40 ms more CPU in the views with lit torches (`particle_us` +300–360 µs: about 12 textured flame particles, one upload of the sheet and one switch to the textured mode per frame; the flame emitters are created after the flat ones so the mode does not switch back), and the day views unchanged (ares, 2026-12-03; the console's figures are the next sitting's). They are **alpha-blended**: the RDP's additive blend does not saturate ([PARTICLES.md](PARTICLES.md), Known limits), and in ares every flame over the torch-lit floor and every sparkle against the day sky came out as green or pink squares. Each effect is defined in both blends; the tour's last view, `relic_additive`, draws them additive (the emitters are made again in the other blend when it starts and when the tour ends), so one run gives both blends' pictures and rows for a console comparison.

**Levels of detail.** One `MeshLodBands` per prop, built at load for its scale with a bias of **1.6** (the default switch ratios 8 / 16 / 32 radii keep everything in a courtyard this size at level 0 in all but the widest views; with the bias a column goes to level 1 about 650 units away). The pedestal, the centrepiece, has its level-1 ratio raised to 14 (with the bias, ~700 units), so the close views and the hero view keep its three tiers. The update picks a level per prop each frame (one squared distance and two compares) and writes the mesh pointer into the draw table ([LOD.md](LOD.md)).

**Shadows.** The relic casts a projected shadow: 0.31–0.33 ms of CPU on the console (`shadows_us` 312–325 in `docs/benchmarks/2026-12-03-p3-s6-showcase-debug-a3d.csv`; ~0.64 ms in ares). The pedestal's projected shadow cost another ~1 ms in ares and was dropped; the first layout's blob shadows under the columns and torches drew as hard black squares and were dropped too.

## Times of day

One table (`show_time()`): each is an atmosphere preset (fog colour, sky bands, the panorama's haze), its colour grade, and a light set for the courtyard rather than the preset's hint (the hints' night is too dark to see the props by). The fog starts later than the presets' (`fog_near`, `fog_far`) so the gate and the pines stay in sight. Changing the time applies all of it at once and rebuilds the point lights, keeping each animation's place in its cycle.

| Time | Atmosphere | Grade | Sun (toward, colour, intensity) | Ambient | Fog | Lights lit |
|---|---|---|---|---|---|---|
| Day | Clear Day | Off | (0.55, 0.80, 0.45), warm white, 1.0 | 0.30 | 650–1800 | relic (0.25–0.6) |
| Sunset | Sunset | Warm | (−0.75, 0.38, 0.55), orange, 0.9 | 0.22 / 0.15 / 0.16 | 600–1700 | relic (0.8–1.6), torches |
| Dusk | Dusk | Dusk | (0.65, 0.30, −0.70), violet, 0.5 | 0.13 / 0.11 / 0.20 | 500–1500 | relic (0.8–1.5), torches, wisp |
| Night | Night | Night | (0.30, 0.85, 0.45), moonlight blue, 0.35 | 0.08 / 0.08 / 0.15 | 500–1600 | relic (0.9–1.7), torches, wisp |

The grade is drawn by the scene after its particles (`grade_set_deferred(true)`, [SKY.md](SKY.md)); the next `scene_init()` turns it off and gives it back to `scene_draw()` ([SCENE_SYSTEM.md](SCENE_SYSTEM.md#what-a-scene-starts-from)), so the cleanup leaves it alone.

## Views and the auto tour

| # | Name | Azimuth, elevation, distance | Orbit | Time | |
|---|---|---|---|---|---|
| 0 | `hero` | 0, 0.24, 640: the gate behind the relic, a torch either side, columns framing | — | Day | |
| 1 | `hero_flat` | the same | — | Day | every material flat |
| 2 | `relic` | 0.6, 0.18, 230: the relic up close | 0.10 rad/s | Day | |
| 3 | `courtyard` | 0.9, 0.55, 1000: the whole place from above | 0.06 | Day | |
| 4 | `lod_tint` | −2.3, 0.32, 1150: from behind the gate | 0.06 | Day | LOD tint |
| 5 | `gate_sunset` | π, 0.16, 720: through the gate at the relic | — | Sunset | |
| 6 | `torches_dusk` | −0.3, 0.22, 400 | — | Dusk | |
| 7 | `relic_night` | 0.25, 0.16, 320 | 0.12 | Night | |
| 8 | `night_wide` | 1.3, 0.60, 950 | 0.05 | Night | |
| 9 | `relic_additive` | as `relic_night` | 0.12 | Night | additive particles |

`hero` and `hero_flat` are the same frames twice, smooth and flat: their rows are what smooth shading costs or saves in this scene; `relic_night` and `relic_additive` the same for the particles' blend. L/R step through the same cameras by hand.

The tour (`show_tour_frame()`, `showcase_view.c`) gives each view **60 frames** on screen unmeasured, then **240 measured frames**, then its row and its picture, then the next view. The camera (`show_tour_pose()`) glides from wherever it was to the view's path over the first 40 frames (`SHOW_GLIDE_FRAMES`), then follows the path; at boot it holds the first view still until the measurement starts. While the tour runs, the camera, the relic, the lights and the particle simulation advance by 1/60 s per frame whatever the frame rate, so every run sees the same camera path, relic and lights; the particles' spawns are random (the particle system seeds from the clock), so their counts vary a little between runs. Z starts the tour by hand (looping, rows and pictures each pass) and stops it; the camera then stays where it is.

## make SHOWCASE=1

`libdragon make SHOWCASE=1` builds `engine-debug-showcase.z64` (directory `build/debug-showcase`, the define `ENGINE_SHOWCASE=1`; with Tiny3D like the demo's default build, `T3D=0` gives `engine-debug-showcase-plain.z64`, the CPU path alone, whose code is the old default's byte for byte; `SHOW` rows are compared like with like: a record or anchor from before 2026-12-06 is the plain demo, so compare it with `make SHOWCASE=1 T3D=0`, and build an anchor and the ROM compared with it with the same switch): it boots into the Showcase, holds the first view until **15 s after reset** (the console runs slower for the first seconds, D32), runs the tour once, prints `SHOW,END,<views>` and stays interactive. A run takes about a minute after the settle. On the console:

```
tools\a3d_run.ps1 -Roms engine-debug-showcase.z64 -Until "^SHOW,END"
tools\a3d_shots.ps1 -Log build\usb-engine-debug-showcase.log
```

gives the rows and one picture per view, named after the view (`remote_screenshot()`; ares and release ROMs send none). Only this boot tour sends pictures: a tour started with Z in any ROM logs its rows and sends none, because each transfer stalls the game for about 0.2 s.

## Log rows (debug builds)

```
SHOW_TEX,<sprite>,<result>,...                     one per texture request (as VIEWER_TEX)
SHOW_LOAD,<mesh>,<level>,<status>,tris=,heap=,tex_heap=,block=,colours=<lo>-<hi>,past_max=
SHOW_HEAP,init,enter=,meshes=,sprites=,panorama=,total=      heap at init and what the init took
SHOW_META,build=,date=,views=,settle=,measure=,boot=
SHOW_HDR,index,name,frames,fps,cpu_avg_ms,cpu_max_ms,tris,mesh_draws,point_lights,particles,heap_kb
SHOW_DETAIL_HDR,index,name,time,tint,flat,additive,mesh_tris,floor_tris,shadow_tris,particle_tris,culled_draws,l0,l1,l2,update_us,draw_us,objects_us,floor_us,shadows_us,sky_us,particle_us,hud_us,late,rdp_busy_ms
SHOW_SETTLE,start,<s> s after reset,measuring from 15 s     (make SHOWCASE=1)
SHOW_SETTLE,done
SHOW,<index>,<name>,...                            one per view
SHOW_DETAIL,<index>,<name>,...                     one per view
SHOT,<name>,<w>,<h>                                the picture (SC64)
SHOW,END,<views>                                   the pass is over
SHOW,ABORTED,<view>                                the scene was left during a tour
SHOW_HEAP,cleanup,before=,after=,enter=
```

- `SHOW`: `frames`, `fps`, `cpu_avg_ms`, `cpu_max_ms` from `frametime` over the 240 measured frames (the window is reset when the measurement starts), `tris` the average of all triangles per frame (`stats_tris_total`: mesh, floor, shadows, particles, UI; the benchmark's `tris`), `mesh_draws` `mesh_draw()` calls per frame (culled ones included), `point_lights` lit, `particles` alive (average), `heap_kb` in use.
- `SHOW_HEAP,cleanup`: the heap in use when the cleanup starts (`before`), when it is done (`after`) and when the scene's init began (`enter`): `after` equals `enter` when the scene frees everything. The sprites, the panorama and the HUD's surfaces go back to the heap only once the RDP is past the frames that use them, so debug builds wait for the RDP (`rspq_wait()`) at the end of the cleanup, after every free is queued, before the row (since Wave 5 WC7; until then the wait stood before the sprites' frees, in release builds too, so `after`, and the next `enter` of a soft reset, still counted the sprites: 6,872 B more in the tour's rows); release builds do not wait.
- `SHOW_DETAIL`: the flags in effect, the triangles by source and the culled draws (averages), the props with levels at each level (averages over the 18 such props), the profiler's slots in µs (its ~32-frame averages at the end of the view), the late presents and the RDP's busy time. Both rows are formatted in `showcase_view.c`; the host test checks that each has its header's columns.

## Performance

The engine is CPU-bound. The budget per view: about 900 drawn triangles, 13 ms of CPU on the console; ares runs this engine's CPU work about 1.7× slower, so ≤ 22 ms in ares.

Measured in ares (debug ROM, `make SHOWCASE=1`, on `wave/2` with S5 and the instance block, 2026-12-02; `build/wt/show-ares/final2.log` of the stage's run). Triangles are per frame: the mesh triangles drawn and all of them (floor 132–200, the relic's shadow 8–22, particles 2 per particle); LOD is the props with levels at level 0 / 1 / 2; the µs columns are the profiler's slots; the last column divides the ares CPU by 1.7:

| # | View | Mesh / all triangles | Draws (culled) | LOD 0/1/2 | Lights | Particles | FPS | CPU avg / max ms | objects / floor / shadow / sky / particles µs | Console (est.) |
|---|---|---|---|---|---|---|---|---|---|---|
| 0 | hero | 275 / 527 | 22 (0) | 5 / 7 / 6 | 1 | 15 | 53.5 | 18.34 / 22.24 | 11914 / 3246 / 645 / 397 / 526 | ~10.8 ms |
| 1 | hero_flat | 275 / 526 | 22 (0) | 5 / 7 / 6 | 1 | 15 | 52.7 | 18.63 / 22.22 | 12221 / 3250 / 653 / 395 / 531 | ~11.0 ms |
| 2 | relic | 207 / 392 | 22 (6.6) | 10 / 4.2 / 3.8 | 1 | 15 | 59.8 | 14.59 / 18.99 | 9359 / 2330 / 592 / 416 / 484 | ~8.6 ms |
| 3 | courtyard | 264 / 517 | 22 (0) | 1 / 11 / 6 | 1 | 16 | 56.1 | 17.53 / 21.25 | 11114 / 3298 / 641 / 284 / 533 | ~10.3 ms |
| 4 | lod_tint | 248 / 500 | 22 (0) | 0 / 11 / 7 | 1 | 15 | 58.2 | 17.06 / 20.79 | 10393 / 3326 / 633 / 394 / 548 | ~10.0 ms |
| 5 | gate_sunset | 267 / 545 | 22 (0) | 3 / 10 / 5 | 3 | 28 | 50.9 | 19.37 / 23.20 | 12133 / 3565 / 645 / 450 / 850 | ~11.4 ms |
| 6 | torches_dusk | 228 / 478 | 22 (5.0) | 5 / 10 / 3 | 4 | 38 | 55.2 | 17.80 / 21.43 | 10803 / 3177 / 461 / 415 / 1163 | ~10.5 ms |
| 7 | relic_night | 212 / 459 | 22 (6.3) | 9 / 4 / 5 | 4 | 37 | 56.7 | 17.43 / 21.88 | 11049 / 2946 / 641 / 410 / 1143 | ~10.3 ms |
| 8 | night_wide | 262 / 557 | 22 (0) | 1 / 11 / 6 | 4 | 37 | 50.4 | 19.57 / 23.49 | 12153 / 3739 / 651 / 128 / 1107 | ~11.5 ms |
| 9 | relic_additive | 210 / 455 | 22 (6.3) | 8 / 5 / 5 | 4 | 36 | 56.8 | 17.41 / 21.58 | 11118 / 2942 / 628 / 411 / 1120 | ~10.2 ms |

Every view is within the 22 ms (ares) budget on average and far under 900 mesh triangles: the frame is the props' fixed costs and per-triangle lighting, not triangle count. **Smooth against flat** (views 0 and 1, the same frames): smooth shading saves 0.31 ms of `objects` time (−2.5 %) and 0.29 ms of CPU (−1.6 %) in ares; the console's number comes from the same pair of rows (S5 notes a fixed cold-code cost per smooth draw that ares does not show: 19 of the 22 props have a smooth material). **Alpha against additive** (views 7 and 9): the same CPU (17.43 / 17.41 ms); the difference is in the pictures.

History: the first layout (27 props: six columns, three torches, three barrels, boulders and crates, six pines, blob shadows, the pedestal's projected shadow; the first, heavier column and torch; before S5) needed 21.3–28.2 ms in ares. Its per-prop draw times (ares, flat-lit smooth groups) showed where it went: a column 0.7–1.15 ms, a torch ~0.95 ms (52 triangles, no levels), the pedestal 1.3–1.5 ms, the relic 1.3 ms (a texture upload per visible face), a pine 0.35–0.6 ms, a level-2 barrel or boulder ~0.3 ms (14–16 triangles: each `mesh_draw` costs ~0.2 ms in ares before its triangles), the floor ~3.3 ms (200 triangles, per-tile lights and fog), the sky ~0.4 ms, the HUD ~0.3 ms. Cut to 19 props it measured 15.3–20.4 ms after S5; with the lighter column (36 triangles), torch (26, with a 16-triangle level) and pedestal level it holds 22 props in 14.6–19.6 ms.

## Memory

Heap the scene takes (ares, the `SHOW_HEAP` rows and a 10-round-trip test): meshes 46.6 KB (18 geometry blocks at their D-cache colours; since Phase 3 S12c the blocks of one pass through the colour window share a page, 59.0 KB before), sprites 6.6 KB (the six faces, 32×32 CI4 since Phase 3 S6, 4,464 B, and the crate's 32×32 RGBA16, 2,248 B, in texture slots 8–14; 15.4 KB while the faces were RGBA16), the panorama 40.4 KB, the HUD's two cached panels 33.8 KB (320×30 and 320×24), the assets struct 30.0 KB (six `MeshLodChain` of four `Mesh` each for the meshes with levels, three plain `Mesh` for the relic, the arch and the crate, the materials Tint puts back, per-prop state): **168 KB**. The init's share, without the HUD panels (created by the first post-draw), is 137,776 B (`SHOW_HEAP,init` in ares, debug ROM, 2026-12-03; 177 KB in all before S6). While it runs, the engine's frame queues also hold ~160 KB sized to its frames, which the scene switch releases.

Nothing is left after it (measured at Wave 2, before S6): in a test build that switched demo → showcase → demo every 3 s, ten times, the heap was 820,512 B at every showcase init and 1,165,416 B in every showcase (the demo's own steady state alternates between 915,984 and 948,584 B: its frame queues).

BSS: the scene's statics; the draw table lives in the engine's instance block (below).

## Placement (the hot loop)

The scene has no pinned code of its own (since Wave 5 WC8). Its props are the engine's matrix table (`render/instance.h`: `instance_matrix_add()` in the init, `instance_matrix_model()` for the relic's matrix every frame, `instance_matrix_set_mesh()` when a level changes), drawn by the engine's pinned loop `instance_matrix_draw()`, the same machine code as the scene's former `showcase_draw_instances()` (148 bytes, debug build). That loop runs between every two `mesh_draw` calls, so it must not share I-cache lines with the mesh phase (D35): it sits in the head of the hot block (`ENGINE_HOT_LOOP_ALT`). The checkers treat it as an engine mesh phase of its own, which guarantees it shares no line with the mesh code, `"mesh_matrix"` (`ENGINE_VARIANTS` in `tools/hot_text.py`), with the scene's stack chain in `CHAINS` of `tools/hot_game.py` ([RENDERING.md](RENDERING.md#drawing-many-objects)).

The table is the engine's pinned per-object block, `engine_instance_table` ([engine/instance_table.h](../src/engine/instance_table.h), colour 0x0920), which only the running scene uses: the 22 matrices (64 bytes each), then the 22 mesh pointers, 1,496 bytes in the block's first 1,536 (the part clear of the projected shadows' state). The init fills it (`scene_init()` has emptied it). The shadow pass (one projected caster and the blobs, each chosen per prop) and everything else are cold.

## Adding things

- **A prop**: a line in `show_props[]` (`showcase_view.c`): mesh, shadow, position of its origin, a uniform scale (the test checks it), yaw; `SHOW_PROP_COUNT` in the header. The draw table holds 22 (the engine's `INSTANCE_MATRIX_MAX`, asserted in `showcase_scene.c`). A new mesh: a `ShowMeshId`, its file name in `mesh_files[]` and its storage in `mesh_store[]` (a chain if it has `_lod<k>` files, else a plain mesh). Mind the CPU: every prop is a `mesh_draw`.
- **A view**: a line in `views[]` and `SHOW_VIEW_COUNT` (a name of at most 14 characters without spaces or commas; the test checks it, and walks every glide of the tour).
- **A time of day**: a line in `times[]` and `ShowTimeId`; `torches` and `wisp` say which lights burn.

## How a scene like this is built

The showcase is an ordinary scene: a `Scene` struct with five callbacks and engine calls in each of them, with no pinned code (the engine's loops draw its props). This section walks through what it does, in the order a scene does it, as a smaller scene of the same kind: "Court", four columns and a crate from mesh files with levels of detail, two animated point lights, a time of day with the panorama and a colour grade, sparkles, a HUD line and the Start menu. The code blocks below, in this order, are one source file, `src/scenes/court_scene.c`, that compiles against today's headers (checked again in Wave 5 WC8, when it moved to the engine's matrix table); each step names the showcase function that does the same at full size and the document with the details.

### 1. Where things go

| Callback | When it runs | What the showcase does there |
|---|---|---|
| `on_init` | when the scene starts and after every Reset Scene; `scene_init()` has just put the engine-wide state back to the game's defaults, emptied the objects and the collision and physics worlds, reset the lighting (`lighting_init()`) and restarted the mesh placement | pushes its controls, opens the Start menu's scope, loads meshes and sprites, places the props, loads the panorama, creates the emitters, sets the lights, the camera and the first time of day (`showcase_init()`) |
| `on_update` | every frame, after the engine polled the controllers | the Start menu, the controls, the camera, the relic's motion, the light animations, the levels of detail, the particle simulation (`showcase_update()`) |
| `on_draw` | after the background (the sky, or a clear in `bg_color`) and the Z clear | the floor, the shadows, the props (`showcase_draw()`) |
| `on_post_draw` | after `scene_draw()` drew the scene's objects and, unless deferred, the colour grade | the particles, the grade, the HUD, the Start menu (`showcase_post_draw()`) |
| `on_cleanup` | when the scene ends or resets | everything the init made, in reverse (`showcase_cleanup()`); the engine-wide state it changed (fog, sky, grade, shading override, action names) is put back by the next `scene_init()` |

Two rules hold in every callback that draws: read the frame's camera and lighting from `scene_view_camera()` and `scene_view_light()`, never `&scene->camera` or `&scene->lighting` (they are pinned copies, D35), and never wait for the RSP (`rspq_wait()`), because the frame is being recorded into the frame queue ([ENGINE.md](ENGINE.md#frame-queue-phase-3-s2-d38)). Loading and freeing belong in `on_init` and `on_cleanup`, never in the frame loop. The lifecycle itself is in [SCENE_SYSTEM.md](SCENE_SYSTEM.md#scene-lifecycle).

### 2. Includes and controls

A scene binds its own actions in a context of its own ([INPUT.md](INPUT.md)). Priority 0 with `CTX_CONSUME` keeps the engine's debug context (D-Up, D-Down) below it; the Start menu pushes the engine's modal UI context above it while open.

```c
#include <libdragon.h>
#include <sys/stat.h>
#include "../scene/scene.h"
#include "../render/mesh_lod.h"
#include "../render/floor.h"
#include "../render/shadow.h"
#include "../render/texture.h"
#include "../render/atmosphere.h"
#include "../render/skybox.h"
#include "../render/postfx.h"
#include "../render/particle.h"
#include "../render/light_anim.h"
#include "../input/action.h"
#include "../ui/text.h"
#include "../ui/ui_hud.h"
#include "../ui/menu_driver.h"
#include "../engine/engine_config.h"
#include "../engine/util.h"
#include "../render/mesh_textures.h"   // the engine's texture resolver for runtime meshes
#include "game_menu.h"          // the demo's Start menu: game_menu_apply_system()
#include "game_settings.h"      // the demo's options: SETTING_*, GAME_MENU_SYSTEM_OPTIONS

enum { COURT_ORBIT_X = ACTION_GAME_FIRST, COURT_ORBIT_Y, COURT_ZOOM_IN, COURT_ZOOM_OUT, COURT_TIME, COURT_MENU };

static const ActionBinding court_bindings[] = {
    BIND_AXIS(COURT_ORBIT_X, AXIS_STICK_X, 1),
    BIND_AXIS(COURT_ORBIT_Y, AXIS_STICK_Y, 1),
    BIND(COURT_ZOOM_IN, BTN_C_UP),
    BIND(COURT_ZOOM_OUT, BTN_C_DOWN),
    BIND(COURT_TIME, BTN_A),
    BIND(COURT_MENU, BTN_START),
};
static ActionContext court_ctx;     // pushed for every player in on_init, popped in on_cleanup
```

Give the actions a prefix of the scene's own (the showcase's are `SACT_*`): the demo's `game_settings.h` includes the Legacy scene's action names (`ACT_ZOOM_IN`, `ACT_MENU`, `ACT_LOOK_X` ... in `src/scenes/demo_controls.h`, from which its Controls tab is built), so an `ACT_MENU` of your own does not compile next to them. A game of its own with its own options table has no such clash. The showcase also names its actions for the Input overlay page (`action_set_names()`); the next `scene_init()` puts the game's own names back.

### 3. Meshes and their levels of detail

Meshes come from `rom:/meshes/` ([MESH_SYSTEM.md](MESH_SYSTEM.md#runtime-meshes-phase-3-s4)). A chain loads `<name>.mesh` as level 0 and then `<name>_lod1.mesh`, `<name>_lod2.mesh`, ... as long as the files exist ([LOD.md](LOD.md#chains-from-files)). A mesh without levels is loaded alone and wrapped in a chain of one level, so every prop is drawn the same way. Load after `scene_init()` has restarted the geometry placement, that is, in `on_init`: each geometry block takes the next D-cache colour of its window (D26), and the showcase's 18 blocks take 57.6 KB of heap with the alignment. The materials' sprites come through the engine's texture resolver, `mesh_textures_resolve()`: it loads each sprite a material names into the lowest free texture slot of 8–15 and records it in a `MeshTextures`, which `mesh_textures_free()` gives back ([MESH_SYSTEM.md](MESH_SYSTEM.md#the-textures-of-a-runtime-mesh); until Wave 5 it lived in the viewer).

```c
#define COURT_MESH_DIR  "rom:/meshes"
#define COURT_LOD_BIAS  1.6f        // > 1: coarser levels sooner (the showcase's value)

static MeshLodChain  column;        // four Mesh structs, ~3.9 KB: the showcase keeps its chains on the heap
static Mesh          crate;         // a mesh without levels ...
static MeshLOD       crate_lod;     // ... as a chain of one
static MeshTextures  court_tex;     // the sprites the materials name, in texture slots 8-15

static void court_load_meshes(void) {
    mesh_textures_init(&court_tex, NULL);   // the defaults: rom:/<name>.sprite, slots 8-15
    mesh_lod_chain_load(&column, COURT_MESH_DIR, "column", NULL, mesh_textures_resolve, &court_tex);
    mesh_init(&crate);              // empty: safe to draw and to free whatever happens below
    mesh_lod_init(&crate_lod);
    struct stat st;                 // a missing file must not reach mesh_load(): libdragon asserts
    if (stat(COURT_MESH_DIR "/crate.mesh", &st) == 0)
        mesh_load(&crate, COURT_MESH_DIR "/crate.mesh", mesh_textures_resolve, &court_tex);
    mesh_lod_add(&crate_lod, &crate);
}

static void court_free_meshes(void) {
    mesh_lod_chain_free(&column);
    mesh_cleanup(&crate);
    mesh_textures_free(&court_tex);
}
```

No wait for the RDP is needed before freeing the slots: `mesh_textures_free()` frees each slot with `texture_free_slot()`, which hands the sprite to `engine_call_after_rdp()`, which frees it once the RDP has finished the frames that still read it (the showcase's cleanup waits for the RDP only in debug builds, after every free, so that its `SHOW_HEAP` row counts them). A failed load leaves an empty mesh that draws nothing, so a missing asset shows as a missing prop, not a crash. The showcase does this in `load_chain()` and `load_single()`, logs one `SHOW_LOAD` row per level, and raises the pedestal's level-1 switch with `mesh_lod_set_ratio()`.

### 4. Props, their levels, the draw loop

What drawing needs per prop, its model matrix and the mesh of the level it shows, goes into the engine's matrix table (`render/instance.h`): the engine's pinned loop draws it, at the same cost per prop in every build, with no pinned code in the scene ([RENDERING.md](RENDERING.md#drawing-many-objects)). What the level choice needs, the switch points at the prop's scale from `mesh_lod_bands()`, stays in the scene. Keep scales uniform: smooth materials are lit in object space only under a rotation times a uniform scale ([RENDERING.md](RENDERING.md#smooth-shading-gouraud)). The level is chosen in `on_update`, never in draw code: the draw loop only reads a mesh pointer ([LOD.md](LOD.md#selection)).

```c
#include "../render/instance.h"

#define COURT_PROPS 8

typedef struct {
    const MeshLOD *lod;
    MeshLodBands   bands;       // the switch points at this prop's scale, computed once
    vec3_t         pos, scale;
    int            entry;       // its entry in the engine's matrix table
    int            level;       // -1 until the first pick
} CourtProp;

static CourtProp props[COURT_PROPS];
static int       prop_count;

// on_init (scene_init() has emptied the table)
static void court_add_prop(const MeshLOD *lod, vec3_t pos, float scale, float yaw) {
    if (prop_count == COURT_PROPS || lod->count == 0 || !lod->level[0]->draw) return;   // not loaded
    int entry = instance_matrix_add(lod->level[0], NULL);
    if (entry < 0) return;                                  // the table is full (INSTANCE_MATRIX_MAX)
    CourtProp *p = &props[prop_count++];
    p->lod = lod;
    p->pos = pos;
    p->scale = (vec3_t){scale, scale, scale};
    mat4_from_srt(instance_matrix_model(entry), &p->scale, 0.0f, yaw, 0.0f, &pos);   // once: it does not move
    mesh_lod_bands(&p->bands, lod, &p->scale, COURT_LOD_BIAS);
    p->entry = entry;
    p->level = -1;
}

// on_update: per prop one squared distance and two compares
static void court_pick_levels(vec3_t eye) {
    for (int i = 0; i < prop_count; i++) {
        CourtProp *p = &props[i];
        vec3_t e = mesh_lod_band_eye(&p->bands, eye);
        float dx = p->pos.x - e.x, dy = p->pos.y - e.y, dz = p->pos.z - e.z;
        int l = mesh_lod_band_select(&p->bands, dx * dx + dy * dy + dz * dz, p->level);
        if (l != p->level) {
            p->level = l;
            instance_matrix_set_mesh(p->entry, p->lod->level[l]);
        }
    }
}

// on_draw: instance_matrix_draw(cam, light) draws every entry (section 8)
```

A prop that moves rewrites its matrix in `on_update`, `mat4_from_srt(instance_matrix_model(p->entry), ...)`, as the showcase does for the turning relic. Props without rotation fit the other table layout, `instance_add(mesh, pos, scale)` (64 of them, with a shadow pass of the engine's); props that collide or behave are scene objects. The [decision guide](#drawing-many-objects-a-decision-guide) compares the ways.

### 5. Point lights and their animation

A scene has `MAX_POINT_LIGHTS` (4) point lights in `scene->lighting` ([LIGHTING.md](LIGHTING.md)). An animation is a small record that knows its light's base values; `light_anim_update()` in `on_update` writes the animated fields into the lights, and drawing sees them through the frame's lighting copy ([LIGHT_ANIM.md](LIGHT_ANIM.md)).

```c
static LightAnim court_anims[2];

static void court_lights(Scene *scene) {
    LightConfig *L = &scene->lighting;
    PointLight *pl = L->point_lights;
    pl[0] = (PointLight){.position = {0.0f, 40.0f, 0.0f}, .color = {1.00f, 0.78f, 0.40f},
                         .intensity = 1.0f, .radius = 260.0f, .active = true};
    pl[1] = (PointLight){.position = {0.0f, 40.0f, 190.0f}, .color = {0.55f, 0.75f, 1.00f},
                         .intensity = 1.6f, .radius = 240.0f, .active = true};
    L->point_light_count = 2;
    court_anims[0] = light_anim_pulse(0, &pl[0], 0.6f, 1.4f, 2.6f);      // 2.6 s per cycle
    court_anims[1] = light_anim_orbit(1, &pl[1], (vec3_t){0.0f, 40.0f, 0.0f}, 190.0f, 11.0f, 0.0f);
}
// on_update, before anything reads the lights:
//   light_anim_update(court_anims, 2, scene->lighting.point_lights, scene->lighting.point_light_count, dt);
```

The showcase's `build_lights()` rebuilds all four lights when the time of day changes and copies each old record's `phase` into the new one, so the motion goes on from where it was.

### 6. A time of day: atmosphere, panorama, grade

Fog, the sky and the colour grade are global engine state, not the scene's; since Wave 5 every `scene_init()` puts them back to the game's defaults before the next scene starts ([SCENE_SYSTEM.md](SCENE_SYSTEM.md#what-a-scene-starts-from)), so a scene sets them and leaves them. A preset sets the fog and the sky's gradient in one call; its background colour, light hint and grade are there for the scene to take or not ([SKY.md](SKY.md#use-it-in-your-scene), [LIGHTING.md](LIGHTING.md)). The panorama draws whenever the sky is on (every preset turns it on). A scene that draws 3-D content in its post-draw, such as particles, draws the grade itself after it.

```c
#define COURT_PANORAMA "rom:/sky_panorama.sprite"

static bool court_sunset;

static void court_time_of_day(Scene *scene, AtmospherePresetID id) {
    const AtmospherePreset *ap = atmosphere_get_preset(id);
    atmosphere_apply_preset(id);           // fog and the sky's gradient
    atmosphere_set_fog_far(1800.0f);       // a preset is a start: keep the far props in sight
    scene->bg_color = ap->bg_color;        // the clear colour, should the sky be off
    grade_set((GradeId)ap->grade);         // the preset's grade (Off for Clear Day)
    LightConfig *L = &scene->lighting;     // the preset's light hint; the showcase sets its own
    L->sun_intensity = ap->lighting.sun_intensity;
    for (int i = 0; i < 3; i++) {
        L->sun_color[i] = ap->lighting.sun_color[i];
        L->ambient[i] = ap->lighting.ambient[i];
    }
}

static void court_sky_begin(void) {        // on_init
    grade_set_deferred(true);              // drawn by this scene, after its particles
    if (!skybox_load(COURT_PANORAMA)) debugf("court: the panorama is not CI4 or too large\n");
}

static void court_sky_end(void) {          // on_cleanup
    // nothing needed: the scene manager unloads the panorama after this
    // cleanup; fog, sky and grade: the next scene_init()
}
```

The panorama takes ~40 KB of heap while loaded; a grade costs ~1.6 ms of RDP time per frame while it is on ([SKY.md](SKY.md#colour-grade)). The showcase's times of day are one table (`show_time()`) applied by `apply_time()`.

### 7. Particles

The particle system is one pool for the whole engine, so a scene that uses it starts it afresh in `on_init` and clears it in `on_cleanup`. Effect definitions need static storage: the emitter keeps the pointer ([PARTICLES.md](PARTICLES.md)).

```c
static const ParticleEmitterDef court_sparkle = {
    .spawn_rate = 9.0f, .lifetime_min = 1.2f, .lifetime_max = 2.2f,
    .velocity_min = {-10.0f, 12.0f, -10.0f}, .velocity_max = {10.0f, 30.0f, 10.0f},
    .gravity = {0.0f, 6.0f, 0.0f}, .drag = 0.3f,
    .color_start = {255, 225, 140, 220}, .color_end = {255, 250, 230, 0},
    .scale_start = 2.5f, .scale_end = 1.0f,
    .spawn_shape = PARTICLE_SPAWN_SPHERE, .spawn_radius = 48.0f,
    .blend_mode = PARTICLE_BLEND_ALPHA,     // the RDP's additive blend does not saturate
};

static void court_particles_begin(void) {  // on_init
    particle_init();
    int e = particle_emitter_create(&court_sparkle, (vec3_t){0.0f, 40.0f, 0.0f}, 20);   // ~15 alive
    particle_emitter_set_active(e, true);  // a handle of -1 (pool full) is ignored
}
```

`particle_update(dt)` runs in `on_update`, `particle_draw(scene_view_camera())` in `on_post_draw` after the opaque geometry, `particle_cleanup()` in `on_cleanup`. The showcase's `make_emitters()` creates its four emitters in either blend.

The torches' flames are textured (Phase 3 S7b): their definition names the `flame16` sheet (`.sheet = &flame_tex, .clip = 0`), loaded before the emitters with `anim_texture_load(&flame_tex, "rom:/anim/flame16.anim", GAME_SHOWCASE_SHEET_SLOT_LO, GAME_SHOWCASE_SHEET_SLOT_HI)` (slots 0–7: the meshes' textures take 8–15) and freed after `particle_cleanup()`. Each flame particle shows a frame of `burn` by its age ([PARTICLES.md](PARTICLES.md#textured-particles)).

### 8. Drawing: the floor, the shadows, the props

In `on_draw`: the floor first, then the shadows on it (they read Z and do not write it), then the props. A projected shadow falls on the plane `light->shadow.floor_y` and reads only the caster's mesh and matrix; the showcase's one projected caster, the relic, costs 0.31–0.33 ms of CPU on the console (`shadows_us` in `docs/benchmarks/2026-12-03-p3-s6-showcase-debug-a3d.csv`). Lighting and shadow settings are described in [LIGHTING.md](LIGHTING.md).

```c
static void court_draw(Scene *scene) {
    (void)scene;
    const Camera *cam = scene_view_camera();
    const LightConfig *L = scene_view_light();
    floor_draw(cam, L);
    if (prop_count > 0) {                       // the first prop casts: its entry's mesh and matrix
        ShadowCaster c = {.mesh = instance_matrix_mesh(props[0].entry),
                          .model = instance_matrix_model(props[0].entry), .position = props[0].pos};
        shadow_begin(cam, L);
        shadow_draw_projected(cam, L, &c);
        shadow_end();
    }
    instance_matrix_draw(cam, L);               // every prop, in table order
}
```

### 9. The HUD

A `HudPanel` caches its text in a surface and re-renders a line only when it is due and its text changed, so a HUD costs a blit per frame rather than ~15–20 µs per glyph ([UI.md](UI.md#hudpanel)). Text cached this way needs the plain UI fonts (`FONT_UI_MONO`, `FONT_UI_VAR`).

```c
static HudPanel court_hud;
static int      court_hud_line;
static bool     court_hud_ready;

static void court_hud_draw(void) {             // on_post_draw, after the 3-D content
    if (!court_hud_ready) {                    // 320 x 30 x 2 bytes: ~19 KB of surface
        hud_panel_init(&court_hud, 0, 2, ENGINE_SCREEN_W, 30, true, 10, 3);   // due every 10 frames
        court_hud_line = hud_panel_line(&court_hud, 8, 14, ENGINE_SCREEN_W - 16, FONT_UI_VAR, ALIGN_CENTER);
        court_hud_ready = true;
    }
    if (hud_panel_due(&court_hud))
        hud_panel_setf(&court_hud, court_hud_line, ui_style_debug.hud_title, "COURT  %.0f FPS",
                       display_get_fps());
    hud_panel_draw(&court_hud, &ui_style_debug);
}

static void court_hud_free(void) {             // on_cleanup: the surface goes once the RDP is done with it
    if (court_hud_ready) hud_panel_free(&court_hud);
    court_hud_ready = false;
}
```

### 10. The Start menu

The game's Start menu is driven by the engine's menu driver (`ui/menu_driver.h`) in every scene that offers it ([MENU_SYSTEM.md](MENU_SYSTEM.md#the-menu-driver)). A scene names the options it applies (its scope); the others are greyed out while it runs. The demo's `GAME_MENU_SYSTEM_OPTIONS` are the ones no scene owns (frame rate, UI style, latency, rumble, VI filter and gamma, the Sound tab), which its `game_menu_apply_system()` applies. After `menu_driver_begin()` every option counts as changed, so the scene's first update applies them all, whatever the scene before left in the engine (D27).

```c
static const SettingId court_options[] = {
    GAME_MENU_SYSTEM_OPTIONS,
    SETTING_DEBUG_TEXT, SETTING_RESET_SCENE,   // and what this scene applies itself
};
```

### 11. The callbacks

```c
static const struct { float x, z, yaw; } court_columns[] = {      // the showcase's four columns
    { 212.1f,  212.1f, 0.79f}, { 212.1f, -212.1f, 2.36f},
    {-212.1f, -212.1f, 3.93f}, {-212.1f,  212.1f, 5.50f},
};

static void court_init(Scene *scene) {
    action_context_init(&court_ctx, "Court", 0, CTX_CONSUME, court_bindings, ARRAY_LEN(court_bindings));
    for (int p = 0; p < ACTION_PLAYERS; p++) action_push_context(p, &court_ctx);
    menu_driver_begin(court_options, ARRAY_LEN(court_options));

    court_sky_begin();
    court_load_meshes();
    prop_count = 0;
    for (int i = 0; i < ARRAY_LEN(court_columns); i++)         // a column fits a +-1 box around its origin
        court_add_prop(&column.lod, (vec3_t){court_columns[i].x, FLOOR_Y + 110.0f, court_columns[i].z},
                       110.0f, court_columns[i].yaw);
    court_add_prop(&crate_lod, (vec3_t){-330.0f, FLOOR_Y + 24.0f, -120.0f}, 24.0f, 0.3f);

    court_particles_begin();
    court_lights(scene);
    scene->lighting.shadow.floor_y = FLOOR_Y;

    camera_init(&scene->camera, &CAMERA_DEFAULT);              // as scene_init() left it; the zoom below is the view
    camera_zoom(&scene->camera, 340.0f);                       // 640 units out
    court_sunset = false;
    court_time_of_day(scene, ATMOSPHERE_CLEAR_DAY);
}

static void court_update(Scene *scene, float dt) {
    bool menu_open = menu_driver_update(COURT_MENU, true);       // any player's Start opens it
    if (!menu_open && settings_trigger(SETTING_RESET_SCENE)) {
        scene->reset_requested = true;                         // cleanup and init before the next frame
        return;
    }
    game_menu_apply_system();
    if (!menu_open) {                                          // while it is open the menu has the buttons
        float ox = action_value(0, COURT_ORBIT_X), oy = action_value(0, COURT_ORBIT_Y);
        int zoom = action_held(0, COURT_ZOOM_OUT) - action_held(0, COURT_ZOOM_IN);
        if (ox != 0.0f || oy != 0.0f || zoom) {               // the setters mark the camera dirty
            camera_orbit(&scene->camera, -ox * 2.0f * dt, oy * 2.0f * dt);
            camera_zoom(&scene->camera, (float)zoom * 300.0f * dt);
        }
        if (action_pressed(0, COURT_TIME)) {
            court_sunset = !court_sunset;
            court_time_of_day(scene, court_sunset ? ATMOSPHERE_SUNSET : ATMOSPHERE_CLEAR_DAY);
        }
    }
    camera_update(&scene->camera);                             // this frame's eye for the levels
    court_pick_levels(scene->camera.position);
    light_anim_update(court_anims, 2, scene->lighting.point_lights, scene->lighting.point_light_count, dt);
    particle_update(dt);
}

static void court_post_draw(Scene *scene) {
    (void)scene;
    particle_draw(scene_view_camera());                        // after the opaque geometry
    postfx_draw_grade();                                       // deferred: over the particles
    if (settings_bool(SETTING_DEBUG_TEXT)) court_hud_draw();
    menu_driver_draw();                                        // last: the menu covers the HUD
}

static void court_cleanup(Scene *scene) {
    menu_driver_end();                                         // an open menu closes as Cancel
    court_hud_free();
    particle_cleanup();
    court_free_meshes();
    prop_count = 0;
    court_sky_end();
    scene->lighting.point_light_count = 0;
    for (int p = 0; p < ACTION_PLAYERS; p++) action_pop_context(p, &court_ctx);
}

static Scene court_scene = {
    .name = "Court",
    .bg_color = {0xC0, 0xD8, 0xE8, 0xFF},
    .on_init = court_init,
    .on_update = court_update,
    .on_draw = court_draw,
    .on_post_draw = court_post_draw,
    .on_cleanup = court_cleanup,
};

Scene *court_scene_get(void) { return &court_scene; }
```

Declare `court_scene_get()` in `court_scene.h`, then start the scene from `src/main.c`:

- **To boot into it**, replace `showcase_scene_get()` in the switch that comes before `engine_run()`: `scene_manager_switch(&scene_mgr, court_scene_get(), TRANSITION_CUT, 0);`.
- **To switch to it later**, call `scene_manager_switch(&scene_mgr, court_scene_get(), TRANSITION_FADE_BLACK, 3.0f)` **once**, when a condition becomes true, from `app_frame()`, as `main.c` does for the Debug tab's scene request (`debug_consume_scene_request()`). `app_frame()` runs every frame, and every call restarts the transition: a call made unconditionally there never lets the fade finish, and the game hangs in it.

The Debug tab's Scene item lists this game's scenes only (F2). Look at each mesh in the [mesh viewer](VIEWER.md) first. To see where the frame goes, wrap each pass in its profiler slot as the showcase does (`PROF_BEGIN(PROF_FLOOR)` ... `PROF_END(PROF_FLOOR)`, likewise `PROF_SHADOWS`, `PROF_OBJECTS`, `PROF_PARTICLE_UPDATE`, `PROF_PARTICLE_DRAW`, `PROF_HUD`; [PROFILING.md](PROFILING.md)); the sky is timed by `scene_draw()` itself. A Reset Soak (Debug tab) shows whether the cleanup gives back every byte the init took.

### What the showcase does beyond this

Since Wave 5 WC8 the walk-through draws as the showcase does: both keep their props in the engine's matrix table and draw it with `instance_matrix_draw()` (before WC8 the showcase laid a table of its own over the engine's block and drew it with a pinned loop of its own, `showcase_draw_instances()`, the same machine code as the engine's loop now). Beyond the walk-through, the showcase's casters choose blob or projected shadows one by one and size their blobs by the prop's footprint, in a cold loop over its own caster list in `showcase_draw()`; the relic's matrix is rewritten every frame; and its camera's orbit limits come from `camera_set_orbit_limits()` (0.06–1.25 rad, 200–1200 units: every view of the tour lies inside them).

## Drawing many objects: a decision guide

Since Wave 5 (WC8) the engine draws objects through its own pinned loops, so the choice is about what the objects need, not about cache placement:

| | Scene objects | The engine's instance tables | A loop of your own in `on_draw` | A pinned loop of your own |
|---|---|---|---|---|
| What you write | `scene_add_object()` with `.mesh` and no `on_draw` ([SCENE_SYSTEM.md](SCENE_SYSTEM.md#how-objects-are-drawn)) | `instance_add()` or `instance_matrix_add()`, then `instance_draw()` / `instance_matrix_draw()` in `on_draw` ([RENDERING.md](RENDERING.md#drawing-many-objects)) | an array and a `for` loop around `mesh_draw()` | a loop marked `ENGINE_HOT_LOOP` and entries in the layout files |
| Limit | `SCENE_MAX_OBJECTS` (32) per scene, every kind of object together | 64 position entries, or 22 matrix entries | your array | yours |
| Also gives you | colliders and bodies that follow the object, `on_update` per object, flags, selection, the shadow pass `scene_draw_shadows()`, the automatic back-to-front order | a shadow pass for the position table (`instance_draw_shadows()`), the orders by texture and back to front | whatever your loop does | whatever your loop does |
| Per-object cost | stable: the engine's loop is pinned (the matrix is built per object per frame) | stable: pinned, and the entries are at a fixed D-cache colour | moves with the build: the loop and its array are unpinned | stable, once placed and verified |
| Who can do it | any game | any game | any game | a layout change: edits to `src/engine/hot_text.ld`, `hot_data.ld` and the layout checkers, verified on the console |

**What "pinned" costs and requires.** The I-cache is 16 KB and direct-mapped, and the mesh phase's code (from libdragon's triangle routine to the end of the engine's object loops) fills all but about 600 bytes of it ([HARDWARE.md](HARDWARE.md#cpu-caches-and-code-placement)). An object loop that lands on the same cache lines as that code evicts it twice per object: the benchmark's unpinned object loop once did, at +22 µs per object (D35), and which build it happens in depends on unrelated code. The engine's loops are pinned for every game; a loop of your own that wants the same needs marking, a root in the layout checkers, its per-object data pinned, and a console run with and without `LAYOUT_PAD=448`: the recipe is [EXTENDING.md, "Add per-triangle render code"](EXTENDING.md#add-per-triangle-render-code), step 5, and in this repository a change to the layout files makes a stage hot-changing ([WORKFLOW.md](WORKFLOW.md#hot-neutral-or-hot-changing)).

**What to choose.** Scene objects when the objects need colliders, bodies or per-object behaviour; the instance tables for scenery and crowds of props, and for more objects than a scene holds; a loop of your own only for what neither does (it pays its placement per build; measure it in the profiler's `objects` slot by wrapping it in `PROF_BEGIN(PROF_OBJECTS)` / `PROF_END(PROF_OBJECTS)`, [PROFILING.md](PROFILING.md)). On the Analogue 3D a drawn triangle costs about 9 µs and a flat 32-triangle pillar draws about 16 of its triangles, roughly 0.15 ms ([BENCHMARKS.md](BENCHMARKS.md), the 2026-12-02 reference); the engine's loops add a matrix and a few loads per object to that, at a cost that does not move between builds.

## Limits

- 22 props, 4 point lights, 52 particle slots, 7 texture slots (8–14). Each of the relic's faces has its own sprite (CI4 since Phase 3 S6: 512 bytes of texels and a palette), the crates share an RGBA16 one. The TMEM owner loads a texture once while it stays resident, but the panorama and the HUD panels empty TMEM every frame, so each visible face (three at most) and the crates' texture are one load per frame ([TEXTURES.md](TEXTURES.md#what-survives-from-one-frame-to-the-next)).
- The floor is the engine's 10×10 grid: point lights light it per tile, so the relic's glow and the torches show as lit squares.
- The projected shadow falls on the floor plane, through the pedestal: the relic's shadow shows beside the pedestal, not on it.
- The arch's geometry block is 4,064 bytes, 992 past the clean colour window (`ENGINE_GEOMETRY_COLOUR_MAX`); every other block is inside it.

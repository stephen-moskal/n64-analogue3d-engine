# Showcase

A scene that looks like a place rather than a test (ROADMAP_v2 Phase 3 S15): a small shrine courtyard built from the Blender meshes, the relic cube (the demo's classic cube, now set in a bronze frame) turning over its pedestal in the middle, under four times of day. It uses what Phase 3 added: runtime meshes from Blender, levels of detail, animated point lights, smooth (Gouraud) shading, the sky panorama and the colour grade. It is also its own benchmark: its auto tour holds ten named views, measures each one and prints a `SHOW` row per view.

Sources:

| File | What |
|---|---|
| `src/scenes/showcase_scene.c/.h` | the scene: loading, lights, particles, LOD selection, controls, HUD, the tour's rows and pictures, and the one pinned draw loop |
| `src/scenes/showcase_view.c/.h` | its pure logic: the layout (`show_props`), the times of day, the views, the tour's sequencing and camera, the HUD lines and the `SHOW` / `SHOW_DETAIL` rows (host-tested in `tests/host/test_showcase.c`) |
| `assets/meshes/relic_cube.json`, `pedestal*.json`, `column*.json`, `torch*.json`, `pine*.json` | the scene's own meshes (the orchestrator exports them from `assets/blender/showcase.blend` and commits that source); it also uses `arch`, `barrel*`, `crate`, `boulder*` |

## Entering and leaving

The Showcase is the scene the game boots into, and the one it comes back to when a benchmark ends or the mesh viewer is left (`main.c`; since 2026-12-03, before that the demo was, now the Legacy scene). **Start** opens the Start menu ([MENU_SYSTEM.md](MENU_SYSTEM.md); the driver is `src/scenes/game_menu.c`): its Debug tab switches to the other scenes (Scene = Benchmark / Viewer / Legacy) and back (Scene = Showcase). Of the game's options the scene applies the system ones (frame rate, UI style of the menu, latency, rumble, VI filter and gamma, the Sound tab), **Debug Text** (its HUD) and **Reset Scene**; the others belong to the Legacy scene and are greyed out here, because the scene's own buttons set its time of day, shading and level tint. While the menu is open the courtyard keeps moving and the scene's buttons rest; a running tour ends when the menu opens (`SHOW,ABORTED`). The Debug tab's D-Up (overlay pages) and D-Down (CSV dump) work as everywhere, and Reset Soak resets this scene (0 B over ten resets). `make SHOWCASE=1` adds the measured tour at boot (below).

The scene starts at the first view, by day, every time it is entered, with the materials' own shading: the Legacy scene's cleanup resets the shading override, and so does every boot. The scene saves the override it finds and puts it back when it ends.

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

**Particles** (4 of 8 emitters, 52 of 128 particles): sparkles around the relic (always), a flame on each torch (with its light), the wisp's trail (with its light). They are **alpha-blended**: the RDP's additive blend does not saturate ([PARTICLES.md](PARTICLES.md), Known limits), and in ares every flame over the torch-lit floor and every sparkle against the day sky came out as green or pink squares. Each effect is defined in both blends; the tour's last view, `relic_additive`, draws them additive (the emitters are made again in the other blend when it starts and when the tour ends), so one run gives both blends' pictures and rows for a console comparison.

**Levels of detail.** One `MeshLodBands` per prop, built at load for its scale with a bias of **1.6** (the default switch ratios 8 / 16 / 32 radii keep everything in a courtyard this size at level 0 in all but the widest views; with the bias a column goes to level 1 about 650 units away). The pedestal, the centrepiece, has its level-1 ratio raised to 14 (with the bias, ~700 units), so the close views and the hero view keep its three tiers. The update picks a level per prop each frame (one squared distance and two compares) and writes the mesh pointer into the draw table ([LOD.md](LOD.md)).

**Shadows.** The relic casts a projected shadow (~0.64 ms of CPU in ares, ~0.35 ms expected on the console). The pedestal's projected shadow cost another ~1 ms in ares and was dropped; the first layout's blob shadows under the columns and torches drew as hard black squares and were dropped too.

## Times of day

One table (`show_time()`): each is an atmosphere preset (fog colour, sky bands, the panorama's haze), its colour grade, and a light set for the courtyard rather than the preset's hint (the hints' night is too dark to see the props by). The fog starts later than the presets' (`fog_near`, `fog_far`) so the gate and the pines stay in sight. Changing the time applies all of it at once and rebuilds the point lights, keeping each animation's place in its cycle.

| Time | Atmosphere | Grade | Sun (toward, colour, intensity) | Ambient | Fog | Lights lit |
|---|---|---|---|---|---|---|
| Day | Clear Day | Off | (0.55, 0.80, 0.45), warm white, 1.0 | 0.30 | 650–1800 | relic (0.25–0.6) |
| Sunset | Sunset | Warm | (−0.75, 0.38, 0.55), orange, 0.9 | 0.22 / 0.15 / 0.16 | 600–1700 | relic (0.8–1.6), torches |
| Dusk | Dusk | Dusk | (0.65, 0.30, −0.70), violet, 0.5 | 0.13 / 0.11 / 0.20 | 500–1500 | relic (0.8–1.5), torches, wisp |
| Night | Night | Night | (0.30, 0.85, 0.45), moonlight blue, 0.35 | 0.08 / 0.08 / 0.15 | 500–1600 | relic (0.9–1.7), torches, wisp |

The grade is drawn by the scene after its particles (`grade_set_deferred(true)`, [SKY.md](SKY.md)); its cleanup sets it Off and gives the grade back to `scene_draw()`.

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

`libdragon make SHOWCASE=1` builds `engine-debug-showcase.z64` (directory `build/debug-showcase`, the define `ENGINE_SHOWCASE=1`): it boots into the Showcase, holds the first view until **15 s after reset** (the console runs slower for the first seconds, D32), runs the tour once, prints `SHOW,END,<views>` and stays interactive. A run takes about a minute after the settle. On the console:

```
tools\a3d_run.ps1 -Roms engine-debug-showcase.z64 -Until "^SHOW,END"
tools\a3d_shots.ps1 -Log build\usb-engine-debug-showcase.log
```

gives the rows and one picture per view, named after the view (`remote_screenshot()`; ares and release ROMs send none).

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

Heap the scene takes (ares, the `SHOW_HEAP` rows and a 10-round-trip test): meshes 57.6 KB (18 geometry blocks with the padding that puts each at its D-cache colour), sprites 15.4 KB (seven 32×32 RGBA16 in texture slots 8–14), the panorama 40.4 KB, the HUD's two cached panels 33.8 KB (320×30 and 320×24), the assets struct 30.0 KB (six `MeshLodChain` of four `Mesh` each for the meshes with levels, three plain `Mesh` for the relic, the arch and the crate, the materials Tint puts back, per-prop state): **177 KB**. While it runs, the engine's frame queues also hold ~160 KB sized to its frames, which the scene switch releases.

Nothing is left after it: in a test build that switched demo → showcase → demo every 3 s, ten times, the heap was 820,512 B at every showcase init and 1,165,416 B in every showcase (the demo's own steady state alternates between 915,984 and 948,584 B: its frame queues).

BSS: the scene's statics; the draw table lives in the engine's instance block (below).

## Placement (the hot loop)

`showcase_draw_instances()` is the only `ENGINE_HOT*` code: an `ENGINE_HOT_LOOP` of 148 bytes that reads the prop count once and calls `mesh_draw()` for each entry of the draw table with the frame's view camera and lighting. It runs between every two `mesh_draw` calls, so it sits with them at the end of the hot block (D35), and belongs among the mesh phase's roots in `tools/hot_text.py` (with `bench_draw_objects`).

The draw table is laid over the engine's pinned per-object block, `engine_instance_table` ([engine/instance_table.h](../src/engine/instance_table.h), colour 0x0920), which only the running scene uses: the 22 matrices (64 bytes each), then the 22 mesh pointers, 1,496 bytes in the block's first 1,536 (the part clear of the projected shadows' state). An entry holding both, 16-byte aligned, would take 80 bytes and fit 19. The init rebuilds it. The shadow pass (one projected caster) and everything else are cold.

## Adding things

- **A prop**: a line in `show_props[]` (`showcase_view.c`): mesh, shadow, position of its origin, a uniform scale (the test checks it), yaw; `SHOW_PROP_COUNT` in the header. The draw table holds 22 (`SHOW_TABLE_MAX`, `showcase_scene.c`, asserted against the block). A new mesh: a `ShowMeshId`, its file name in `mesh_files[]` and its storage in `mesh_store[]` (a chain if it has `_lod<k>` files, else a plain mesh). Mind the CPU: every prop is a `mesh_draw`.
- **A view**: a line in `views[]` and `SHOW_VIEW_COUNT` (a name of at most 14 characters without spaces or commas; the test checks it, and walks every glide of the tour).
- **A time of day**: a line in `times[]` and `ShowTimeId`; `torches` and `wisp` say which lights burn.

## Limits

- 22 props, 4 point lights, 52 particle slots, 7 texture slots (8–14). Each of the relic's faces has its own sprite: every visible face is a 2 KB texture upload per frame (three at most), the crates one each.
- The floor is the engine's 10×10 grid: point lights light it per tile, so the relic's glow and the torches show as lit squares.
- The projected shadow falls on the floor plane, through the pedestal: the relic's shadow shows beside the pedestal, not on it.
- The arch's geometry block is 4,064 bytes, 992 past the clean colour window (`ENGINE_GEOMETRY_COLOUR_MAX`); every other block is inside it.

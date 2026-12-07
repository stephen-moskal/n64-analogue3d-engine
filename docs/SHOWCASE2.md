# Showcase 2: the shrine valley

**Today (2026-12-06):** the valley is built, it is the scene the demo boots into (in every build with Tiny3D, the default), and every one of its thirteen measured views runs at 60 FPS on the Analogue 3D with all its effects on, the tightest at 12.27 ms of RSP span against the 13.3 ms rule ([The last art pass](#the-last-art-pass-e2-2026-12-06); [BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · E2"). How to build a scene like it: [LARGE_SCENES.md](LARGE_SCENES.md). This page is its record, in the order it was made: the concept and its budget as the owner approved them, then each measurement on the console from blocks to the last art pass.

**Status at the concept: stage E0 of [ROADMAP_v2.md](ROADMAP_v2.md) §8, approved by the owner on 2026-12-05, with the direction to push the fidelity of the scene and the engine: the limits below are the starting point that the grey-box in the engine (E1) measures, and whatever the measurements free is spent on the picture. Nothing was modelled or built then.** The theme, the shrine valley, was the owner's choice (2026-12-05). This page fixes what the valley contains, where the camera goes, what a frame may cost, and which render path draws what.

The second showcase is Phase 4's proof: a large environment drawn by Tiny3D at 60 FPS on the Analogue 3D, several times the triangle count of the first showcase's courtyard ([SHOWCASE.md](SHOWCASE.md), about 900 drawn triangles), with the CPU path beside it for what Tiny3D does not do. It is a place to look at, on a camera tour, and since 2026-12-05 to walk through with a camera that follows the ground ("The relic, and walking the valley" below). It is not a level: no character, no physics (those belong to Phase 5).

## The place

A narrow valley at dusk. A wooden gate stands at its mouth. A path runs up the middle between two rows of stone lanterns, climbs two flights of stairs over two terraces held by stone walls, and ends on a platform where the relic of the first showcase rests under a roofed shrine. Pines stand on the terraces' edges and on the slopes to both sides; behind the shrine two ridges close the view, the far one fading into the sky.

![The approach: through the gate, up the stairs to the shrine](images/showcase2-greybox-approach.png)

*The approach, as blocks. Rendered in Blender, not on the console: shape and layout only, no textures, no fog.*

![The overlook: from behind the shrine down the valley](images/showcase2-greybox-overlook.png)

*The overlook, from behind the shrine down to the gate: the view with the most in it.*

![The valley from above](images/showcase2-greybox-map.png)

*From above, the mouth at the bottom: the gate (red), the path with its eight pairs of lanterns, the two walls with their stairs, the shrine at the top.*

| Landmark | What it is | Why it is there |
|---|---|---|
| The gate | two posts, a lintel and a tie beam, 5.8 units high | the tour's first frame, and a silhouette against the sky |
| The lantern rows | 16 stone lanterns in pairs along the path, each lit | warm light in a cool scene: baked glow on the ground, a flame sprite in each |
| The stairs and walls | two flights of twelve steps through two retaining walls | height: the valley rises 6 units, so the views up and down differ |
| The shrine | a plinth, four posts, a roof in two tiers, the relic on a pedestal | the destination, and the one object that keeps the CPU path's specular shading |
| The pines | 36 trees, a trunk and two tiers of foliage | the bulk of the triangles, and the test for levels of detail |
| The ridges | one near ridge as geometry, the far one in the sky panorama | they close the valley so that no view shows an edge of the world |

Sizes, in Blender units (one unit is 64 engine units, `MODEL_SCALE`): the valley floor is 48 wide and 84 long, with slopes of another 24 on each side; the levels are at heights 0, 3 and 6. In engine units that is about 6,100 by 5,400: three times as far as the first showcase's camera sees, so fog ends every view before the world does.

## The tour

Ten views, each held for a second and then measured over 240 frames, as the first showcase's tour does ([SHOWCASE.md](SHOWCASE.md)); afterwards the scene stays interactive with a free camera.

| # | View | What it tests |
|---|---|---|
| 1 | The valley mouth, the gate ahead | the silhouette against the sky panorama |
| 2 | Under the gate, the path and the first lanterns | large near triangles: fill |
| 3 | A lantern pair close up | the flame sprites and the baked glow |
| 4 | The foot of the first stairs, looking up | the wall and the stairs: many small triangles |
| 5 | The first terrace, looking back down to the gate | fog over distance |
| 6 | The pines of the west slope | cut-out foliage, levels of detail |
| 7 | The top of the second stairs, the shrine ahead | the roof's large triangles |
| 8 | The relic under the roof | the CPU path's smooth, specular relic inside Tiny3D scenery |
| 9 | The overlook, from behind the shrine down the valley | **the worst case: everything is in the frustum** |
| 10 | The ridges at dusk | the sky panorama and the near ridge |

*The concept's tour. The measured tour of the scene as built has eleven views from 2026-12-05 and thirteen since the last art pass (`make VALLEY=1`, [LARGE_SCENES.md](LARGE_SCENES.md#6-measuring-a-scene-unattended)), and the free camera walks on the ground ("The relic, and walking the valley" below).*

## The budget of a frame

From the costs measured on the console in stage T2 ([RENDER_PATHS.md](RENDER_PATHS.md#3-budgeting-a-frame-on-three-clocks)). The rule: the CPU's work at most 13.3 ms, and the RSP's time before the RDP gets the frame plus the RDP's busy time at most 13.3 ms (80 % of a 60 FPS frame). The experimental hold release is not assumed.

**Beside the CPU, per view:**

| Item | Amount | Unit cost | ms |
|---|---|---|---|
| The RSP alone before the RDP starts | Tiny3D geometry lit by the sun | measured | 2.5 |
| The RDP's fixed part | | measured | 0.4 |
| Triangles that reach the RDP | **2,000** | 2.9 µs | 5.8 |
| Textured, fogged fill | **1.5 screens** | 1.81 ms a screen | 2.7 |
| Cut-out fill (pine foliage) | 0.2 screens | 1.44 ms a screen | 0.3 |
| The sky: gradient and panorama band | | estimate (the band alone: 0.27 measured) | 0.6 |
| Flame sprites, particles, HUD text | | estimate from the first showcase | 0.5 |
| **Sum** | | | **12.8 of 13.3** |

So a view may draw about **2,000 triangles and fill the screen about 1.7 times**. That is a little over twice the first showcase's triangles, not the four to six times the plan hoped for: the measurement showed that the RDP needs 2.9 µs to set up each triangle whatever its size, and that is now the largest item of the frame (5.8 of 12.8 ms). Two consequences for the art: large triangles are worth more than few pixels, and nothing may be spent on blending (2.39 ms a screen), anti-aliasing (2.48), 2-cycle materials (2.52) or a colour-grade pass (1.6 ms).

**On the CPU, per view** (not the limit): about 70 visible chunks at 4.4 µs each 0.3 ms; finding them 0.2 ms (estimate); the engine's fixed part 1.0 ms; the sky 0.26 ms; the relic, flames, particles and HUD 0.9 ms (estimate); the tour and the levels of detail 0.3 ms (estimate): about **3 ms of 13.3**.

**The whole scene:**

| | Budget | The grey-box today |
|---|---|---|
| Triangles in the scene, at full detail | 5,500 | 1,956 (blocks, hidden faces included) |
| ... of which pines (36, two levels of detail: 60 and 16 triangles) | 2,160 | 864 |
| ... lanterns (16, two levels: 60 and 20) | 960 | 448 |
| ... terrain, path, walls, stairs | 1,400 | 464 |
| ... gate, shrine, near ridge | 900 | 168 |
| Triangles drawn in any view (after culling, levels of detail and the fog's far cut) | 2,000 | not measured: E1 |
| Chunks (a grid cell of 8 units, split by material) | 40 to 150 triangles each | 131 cells, at most 76 triangles |
| Textures | 8, palettised, 32×32 or 32×64, each within 2 KB of TMEM | none |
| Heap over the engine's own | about 210 KB (estimate): Tiny3D 26 KB, the model about 110 KB, the panorama 41 KB, textures and sprites about 30 KB | |

The heap estimate puts the scene near 1,000 KB in all, under the 1,536 KB budget; E1 measures it.

**Light.** The sun and the ambient light, through Tiny3D, and nothing else at run time: a point light costs the RSP far more per vertex than the sun (four of them raise the time before the RDP starts from 2.5 to 5.2 ms). The lanterns' glow on the ground and the shrine's on its posts are baked into vertex colours. Fog is on in every view; it costs the RDP the same as plain texturing.

## The first measurement on the console (2026-12-05)

The valley as blocks is a real Tiny3D model now (`examples/valley`: 1,776 triangles in ten parts and one vertex-coloured material, built by `examples/valley/assets/blender/valley.py` through the asset pipeline of [ASSET_PIPELINE.md](ASSET_PIPELINE.md)). A small measuring game draws **all of it, uncut**, from each of the tour's ten views and logs the frame's three clocks ([BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · E1"). No culling by chunk, no levels of detail, no textures, no fog yet (those come with stages T4 and T5a).

![The valley as blocks on the console: the mouth](images/showcase2-blocks-console-mouth.png)

*The console's own picture (enlarged three times), the vertex colours as authored: 60 FPS.*

![The valley as blocks on the console: the overlook](images/showcase2-blocks-console-overlook.png)

| View | CPU ms | RSP span ms | RDP busy ms | With RDP anti-aliasing: span / RDP |
|---|---|---|---|---|
| mouth | 0.79 | 5.39 | 4.61 | 7.39 / 7.00 |
| gate | 0.74 | 5.45 | 5.11 | 7.79 / 7.46 |
| lanterns | 0.76 | 4.47 | 4.14 | 6.17 / 5.91 |
| stairs | 0.75 | **6.91** | 5.44 | **9.26** / 8.11 |
| terrace_back | 0.77 | 3.71 | 3.17 | 4.98 / 4.59 |
| pines | 0.75 | 4.37 | 3.66 | 5.71 / 5.24 |
| shrine_ahead | 0.77 | 5.26 | 4.14 | 6.53 / 5.91 |
| relic | 0.75 | 5.71 | 4.44 | 7.11 / 6.43 |
| overlook | 0.76 | 5.95 | 5.59 | 8.60 / 8.27 |
| ridges | 0.75 | 4.82 | 2.85 | 5.83 / 3.92 |

Every view ran at 60.0 FPS with no frame late, in all six builds. What the numbers say:

- **The frame is half empty.** The worst view (the stairs, whose side walls fill the screen) takes 6.9 ms beside the CPU, of the 13.3 ms the rule allows; the overlook, feared as the worst case, 6.0 ms. The budget sheet above was too careful by about a factor of two: Tiny3D drops the triangles that face away or lie outside the picture before the RDP sees them, and the time the RSP works alone before the RDP starts is 0.3 to 2.0 ms here, not 2.5.
- **The CPU has almost nothing to do**: 0.75 ms a frame for the whole valley. More than 12 ms remain for the CPU path's layers and for a game's logic.
- **The hold release changes nothing here** (the same figures to 0.01 ms with it on): a model's recorded block carries RDP commands of its own, which ends libdragon's hold as soon as it runs. The experiment matters for scenes the CPU path draws, not for this one.
- **Dithering is free** (+0.02 ms): the art uses it.
- **RDP anti-aliasing costs 1.0 to 2.7 ms** (the overlook +48 % of RDP time) and still fits at this amount of geometry: the worst view 9.3 ms.
- **Lighting by the sun costs 0.1 ms** against unlit: baked or lit is a question of looks, not of time.
- **The RSP sets the limit of drawing uncut.** In the ridges view almost nothing reaches the RDP (2.9 ms), yet the RSP needs 4.8 ms: it transforms all 4,068 vertices of the model whatever the camera sees (about 1.2 µs a vertex, lit). Three times the geometry drawn uncut would take the RSP about 14 ms: culling by chunk (stage T5a) is what lets the valley grow, and vertices shared between smooth faces cost less than the blocks' 2.3 vertices per triangle.

**What this frees.** At 60 FPS with the 20 % margin the valley can carry about twice the blocks' geometry drawn uncut, and three times or more once chunks outside the view are skipped: 5,000 to 6,000 triangles in the scene instead of the 2,000 drawn that the sheet allowed, with dithering on, and anti-aliasing as a choice to make on the finished scene (it costs about half as much again in RDP time). The limits in the tables above stay as the floor; the art is built against these measurements.

## The first art pass (2026-12-05)

`valley_art.py` (now `assets/blender/valley_art.py`) replaces the blocks with shaped, textured models: 5,528 triangles in nine materials, eight of them textured with 16-colour textures the script generates (grass and stone 64×64, the others 16×32 to 32×64), and the dusk's light baked into vertex colours: a cool ambient, a low warm sun, a pool of light around each of the sixteen lanterns, soft shade under the pines, the walls and the shrine's roof. The model is drawn unlit and dithered, still whole and uncut, by the same measuring game.

![The art pass on the console: the mouth](images/showcase2-art1-console-mouth.png)

*The console's own pictures, enlarged three times.*

![The art pass on the console: a lantern pair](images/showcase2-art1-console-lanterns.png)

![The art pass on the console: the overlook](images/showcase2-art1-console-overlook.png)

| View | CPU ms | RSP span ms | RDP busy ms | With RDP anti-aliasing: FPS, span |
|---|---|---|---|---|
| mouth | 0.77 | 12.29 | 8.44 | 60.0, 15.00 |
| gate | 0.74 | 11.41 | 7.80 | 60.0, 13.61 |
| lanterns | 0.75 | 9.01 | 5.83 | 60.0, 10.68 |
| stairs | 0.74 | 11.52 | 7.33 | 60.0, 14.04 |
| terrace_back | 0.76 | 9.58 | 5.83 | 60.0, 11.29 |
| pines | 0.74 | 8.35 | 5.29 | 60.0, 10.56 |
| shrine_ahead | 0.76 | 10.76 | 6.57 | 60.0, 13.61 |
| relic | 0.74 | 11.25 | 6.64 | 60.0, 14.16 |
| overlook | 0.75 | **14.50** | 11.24 | **52.4** (35 frames late), 19.08 |
| ridges | 0.74 | 8.40 | 3.59 | 60.0, 9.86 |

- **Three times the blocks' triangles, and every view still runs at 60 FPS with no frame late** (without anti-aliasing). Nine views are inside the 13.3 ms rule; the overlook, at 14.5 ms, has no margin.
- **Drawn uncut, the RSP alone needs 3.3 to 4.8 ms** in every view (the span less the RDP's time), whatever the camera sees: the model's 8,112 vertices are transformed in every frame. Skipping the chunks outside the view takes that off nine of the ten views.
- **The overlook is the RDP's**: 11.2 ms, with nearly every triangle of the valley on screen. Its cure is levels of detail: the 36 pines are 2,304 of the triangles and most are far away there.
- **Anti-aliasing does not fit this much geometry drawn uncut** (the overlook drops to 52 FPS); it comes back into reach only with culling and levels of detail.
- Heap with the scene loaded: 995 KB (the model file is 154 KB).

What the pictures show still missing: the roof has no underside (from below one sees the sky), the relic is not on its pedestal (it is the CPU path's), there is no fog and no sky panorama yet.

## Skipping what is not seen, and plainer pines far away (2026-12-05)

The measuring game now draws the art pass the way the finished scene will: the model is exported as 68 objects, one per kind and region of the valley, with the pines and lanterns a second time in a plainer version (a pine 16 triangles instead of 64, a lantern 20 instead of 60). Per frame the CPU skips the objects outside the view, picks the plainer version beyond 26 units (pines) or 14 (lanterns), and draws what is left material by material. This is a sketch of stage T5a, written by hand in `examples/valley/valley_scene.c`.

![The stairs on the console](images/showcase2-art2-console-stairs.png)

| View | Drawn uncut: span ms | Culled: span | Culled, with levels of detail: span / RDP / triangles sent | ... and anti-aliased: span |
|---|---|---|---|---|
| mouth | 12.05 | 12.05 | 8.66 / 7.04 / 3,154 | 11.73 |
| gate | 11.11 | 11.07 | 8.59 / 6.76 / 3,700 | 11.19 |
| lanterns | 8.69 | 6.77 | 6.02 / 5.22 / 2,425 | 8.14 |
| stairs | 10.83 | 10.45 | 8.38 / 6.01 / 3,684 | 10.81 |
| terrace_back | 9.47 | 8.09 | 6.75 / 5.12 / 2,754 | 8.40 |
| pines | 8.51 | 6.15 | 5.88 / 4.91 / 1,514 | 8.14 |
| shrine_ahead | 8.64 | 6.70 | 6.46 / 5.56 / 1,806 | 8.87 |
| relic | 10.94 | 9.26 | 9.25 / 8.03 / 1,875 | 13.13 |
| overlook | **14.33** | 14.30 | **11.08** / 9.70 / 3,384 | 15.54 |
| ridges | 8.12 | 4.50 | 4.51 / 4.02 / 926 | 6.21 |

60.0 FPS and no frame late in every view of all four builds; the full-detail scene is 5,522 triangles. (Three views stand elsewhere than in the tables above, and the shrine has gained its ceiling.)

- **Every view is inside the 13.3 ms rule now**, the overlook with 2.2 ms to spare and most views with 4 to 7 ms. The CPU's share rose from 0.95 to about 1.1 ms for the 68 visibility tests and the per-object draws.
- **Culling helps the views that look at a part of the valley** (the ridges 8.1 to 4.5 ms); **levels of detail help the views that see far** (the overlook 14.3 to 11.1 ms, the mouth 12.1 to 8.7).
- **With anti-aliasing every view still runs at 60 FPS without a late frame**, nine of ten inside the rule's 13.3 ms; the overlook (15.5 ms) is over it, and the relic's close view (13.1 ms) is at its edge.

**What is left to spend.** At the overlook about 2 ms, elsewhere 4 to 7 ms: on more detail close to the camera, on a third level of detail to buy room at the overlook, on anti-aliasing where a view affords it, and on the CPU path's layers (the relic, the flames, particles, the sky panorama), which have 12 ms of CPU time to themselves.

## The relic, and walking the valley (2026-12-05)

**The relic** of the first showcase now turns above the pedestal under the shrine's roof. It is the same mesh and the same six face textures, drawn by the CPU path after the Tiny3D pass into the same Z-buffer, so the roof's posts hide it and it hides the far wall as they should. It costs the CPU about 0.9 ms in the views that show it (six textures, a smooth bronze frame) and the frame beside the CPU nothing that shows in the table.

![The relic under the shrine's roof, on the console](images/showcase2-art2-console-relic.png)

**The valley can be walked.** After the measured tour the views go round by themselves until the controller is touched; then:

| Control | Does |
|---|---|
| Stick | forward, back, turn |
| C-Left / C-Right | sidestep |
| C-Up / C-Down | look up and down |
| Z | run |
| A | walk or fly (flying: L and R go down and up) |
| B | back to the views going round |
| Start | the menu: the scene's options and the engine's Debug tab |
| D-Left | a picture of the screen, sent to the PC |

Walking follows the ground: `valley_art.py` writes the valley's heights on a one-unit grid, with the stairs as ramps, and the round things in the way (the 36 trunks, the lanterns, the gate's and the shrine's posts, the pedestal, the rocks) into `valley_ground.inc` (since H1 the height field `assets/terrain/valley.json`, walked with the engine's walker: [TERRAIN.md](TERRAIN.md)). The walker is stopped by anything steeper than about 38 degrees (the walls, the stairs' cheeks, the upper slopes), slides along it, and is pushed around the obstacles; the stairs carry it up. While someone walks, the game logs where they are and what the frame costs there every two seconds (`VALLEY_FREE` rows).

**The Start menu** (added after the owner's first walk): Time of Day (Dusk, Day, Sunset, Night: the sky and the relic's light), Scenery Light ("Baked dusk", the vertex colours as authored, or "Time of day", the pass lighting the scenery with that time's sun), Anti-Aliasing, Dithering, Culling, Detail Levels, Debug Text (a line with the frame's three clocks and what was drawn), Frame Rate; and the engine's Debug tab with its overlay pages, the RDP validator and Reset Soak. The scenery's baked light is one time of day, dusk: with "Time of day" the sun of another hour is multiplied onto it, which shows the hour but is not that hour's bake. Baked light for more than one hour is art still to make.

**Found on that walk and fixed:** the hillsides did not step up with the terraces (beside each stone wall the slope ended in a gap one could see through: there is a grassy bank now), the valley ended at open edges (the ground now rises behind the shrine and in front of the mouth, and reaches further up the sides), and the stairs' cheeks stopped nobody (walls thinner than the height table's one-unit grid are boxes in the walker's way now).

![The hillside's bank, on the console](images/showcase2-art3-console-hillside.png)

*With the debug text on. The measuring ROM (`VALLEY_MEASURE=1`) with all of this in: eleven views at 60 FPS, the overlook 12.0 ms beside the CPU.*

This is a camera that walks, not a character: there is nobody to see, no jumping, no physics. A character with its own collision against the ground belongs to Phase 5; what this adds to the engine's list is a height-field ground for it to stand on, of which the table above is the sketch.

## A scene of the demo (2026-12-05)

The valley is no longer a game of its own. It is the demo's fifth scene, `src/scenes/valley_scene.c`, reached like the others: **Start → Debug → Scene = Valley**, with the usual fade, and back the same way to the Showcase, the Benchmark, the Viewer or the Legacy scene. It exists in builds with Tiny3D only. **Since 2026-12-06 (stage V1) it is the scene the game boots into** and comes back to when a benchmark ends: the demo builds with Tiny3D by default (`libdragon make` → `engine-debug.z64`, `GAME_T3D_DEFAULT := 1` in `src/scenes/game.mk`). `libdragon make T3D=0` (→ `engine-debug-plain.z64`, `build/debug-plain/`) is the demo as it was before, without the scene, its option rows or its code, booting into the Showcase; it needs no Tiny3D submodule ([RENDER_PATHS.md](RENDER_PATHS.md#4-switching-tiny3d-on)). The measuring game of the sections above (`examples/valley`) is retired; its model, textures, Blender script and ground table moved into the demo (`assets/models/valley_art.glb`, `assets/valley_*.png`, `assets/blender/valley_art.py`, `src/scenes/valley_ground.inc`, which H1 replaced with `assets/terrain/valley.json`).

**It is written on the engine's API**, not by hand: the model is loaded with `model_load()`, and each frame the scene culls its 68 parts by their bounds, picks each pine grove's and lantern row's level of detail, and hands the list to `model_draw_part_list()`, which sets a material only when it changes ([MODELS.md](MODELS.md)). The scene's own code for the model is the part table and that loop, about sixty lines.

**The same menu as every scene.** Start opens the game's Start menu with its six tabs; the options the valley does not apply are greyed out, as in the Showcase:

| Tab → option | In the valley |
|---|---|
| Settings → Debug Text | the HUD: the time of day, the mode, the parts and triangles drawn, and the frame's three clocks (FPS, CPU, RSP, RDP) |
| Settings → LOD | the plainer pines and lanterns far away, on or off |
| Settings → Frame Rate, UI Style, Latency, Rumble, VI Filter, Gamma; the Sound tab | the system options, as everywhere |
| Settings → Reset Scene | the scene again from its start |
| Environ → Preset | the time of day: the sky, the fog's colour, the sun and the relic's light. "Custom" is the valley's own dusk |
| Environ → Fog, Panorama | since E2 ("The last art pass", below): the time of day's fog over the valley's length, and the valley's dusk panorama |
| Environ → Valley Light | "Baked": the scenery as authored in Blender, its light in its vertex colours. "Sun": the Tiny3D pass lights it with the sun of Lighting → Sun Dir, at about the bake's brightness, in the time of day's colours (the rule: "The owner's tour" below; the HUD's title says which: "baked light" or "sun Front" ...). A visible switch again since the E2 review rounds: E2 had pinned the sun to the bake's own direction, and the time of day's own light, multiplied onto the bake, left it nearly black |
| Lighting → Sun Dir | with Valley Light = Sun: the sun's direction for the scenery, the relic and the shadows (Front, Side, Top, Sunset, Dawn: the game's table). Greyed with Baked: a baked scene cannot turn its light, so the relic and the shadows keep the bake's sun. The time of day sets the sun's colour, brightness and the ambient (Sun Color, Brightness, Ambient stay greyed: the presets own them, as in the Legacy scene) |
| Environ → Anti-Alias, Dither | the Tiny3D pass's RDP mode (anti-aliasing costs 1 to 2.7 ms of RDP time, dithering nothing) |
| Lighting → Shadows, Shadow Dark | since E2: Off; Blob (round blobs under the lanterns, the gate's posts and the relic); Projected (the lanterns and the gate's posts project their shapes along the sun where the ground allows, round blobs elsewhere; the relic projected onto the plinth); their grey |
| Debug | the engine's tab, all of it: the overlay pages (D-Up cycles them: Stats, Profiler, Memory, Frame, RSP, Input), the profiler switch, the RDP validator, the CSV dump, Reset Soak, Menu Sweep, and Scene |

The three Environ rows are new and exist in builds with Tiny3D only; the Legacy scene greys them out. The valley greys the rows it does not apply (most of the Lighting tab, Fog Near, Far and Color, Sky, Grade, Water FX): `make VALLEY=1` prints the Lighting and Environ tabs as the player finds them at every start (`VALLEY_MENU` rows: each row's label, `on` or `grey` as the menu has it, its choice), and checks that every row the valley offers is enabled but Sun Dir with the baked light (`VALLEY_ROWS,offered=21,shown=20,sun_dir=grey,ok=1`).

**Controls** are actions of the scene's own context, so the Input overlay page names them: the stick moves and turns, C-Left / C-Right sidestep, C-Up / C-Down look, Z runs, A changes between walking and flying (flying, L and R go down and up), B shows the views one after another (thirteen since E2) until the controller is touched, D-Left sends a picture to the PC (debug ROMs on a SummerCart64). The scene starts walking at the valley's mouth.

**Measured on the console** (Analogue 3D, 3Dos 1.7.0, Unleashed+; `make T3D=1 VALLEY=1`, since V1 `make VALLEY=1` → `engine-debug-valley.z64`, which boots into the valley and measures the views; anti-aliasing off, dithering on, baked light, debug text on):

| View | FPS | Late | CPU ms | RSP span ms | RDP ms | Parts | Triangles |
|---|---|---|---|---|---|---|---|
| mouth | 60.0 | 0 | 2.32 | 9.88 | 8.34 | 50 | 3,582 |
| gate | 60.0 | 0 | 2.29 | 9.69 | 8.06 | 49 | 4,128 |
| lanterns | 60.0 | 0 | 1.41 | 6.48 | 6.05 | 28 | 2,761 |
| stairs | 60.0 | 0 | 2.26 | 8.79 | 7.50 | 41 | 4,112 |
| terrace_back | 60.0 | 0 | 1.41 | 7.20 | 6.12 | 29 | 2,994 |
| pines | 60.0 | 0 | 1.37 | 6.40 | 5.50 | 16 | 1,800 |
| shrine_ahead | 60.0 | 0 | 2.17 | 7.46 | 7.23 | 20 | 1,994 |
| relic | 60.0 | 0 | 2.10 | 9.47 | 9.32 | 16 | 2,058 |
| overlook | 60.0 | 0 | 2.29 | 11.97 | 10.87 | 48 | 3,812 |
| ridges | 60.0 | 0 | 1.33 | 6.15 | 6.02 | 10 | 1,114 |
| hillside | 60.0 | 0 | 1.36 | 5.37 | 4.97 | 15 | 1,511 |

Every view is at 60 FPS with no frame shown late; the heaviest, the overlook, takes 11.97 ms beside the CPU, what the hand-written loop took (12.0 ms): the engine's API costs nothing over it. The scene holds 271 KB of heap (the model file is 194 KB of it; the rest is its blocks, the module's matrix ring and the relic), 1,060 KB in use while it runs. Record: `docs/benchmarks/2026-12-05-p4-e1-valley-demo-scene-a3d.txt`.

**The switch soak.** After its views the measuring build switches through the game's scenes with the valley between each two (Legacy, Valley, Showcase, Valley, Viewer, Valley), three times round, and prints a `VALLEY_SWITCH` row with the heap at every stop: the unattended test that a Tiny3D scene comes and goes among CPU-path scenes without a leak or a hang. On the console (2026-12-05) it ran its 18 switches without a hang, a texture freed early or a leak: from the second round on the heap at each stop repeats to the byte (in use while the valley runs 1,143,640 bytes, the Legacy scene 943,664, the Showcase 1,147,864, the viewer 998,000), and a switch into the valley takes 107 ms ([BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · T4").

**Levels of detail, corrected the same day.** The documentation audit found that the scene paired a plainer twin with the first part of its object's name, whatever its material: a pine region is a bark part and a foliage part of one name, so one material's two levels measured their distance from different points, and in a narrow band of distance that material was drawn twice or not at all. Every part of an object now changes level by one point ([LARGE_SCENES.md](LARGE_SCENES.md#the-scenery-culling-and-levels-of-detail-built-once)). In the measured views only the hillside changes, from 15 parts and 1,511 triangles to 14 and 1,461; every view is at 60 FPS as before.

## The last art pass (E2, 2026-12-06)

![The valley from its gate on the console after the last art pass: flames in the lanterns, their shadows along the ground, the far ridges in fog](images/e2-gate-a3d.png)

![A lantern pair on the console: the flame behind the paper, the lantern's projected shadow, fireflies as points of light](images/e2-lanterns-a3d.png)

![The relic under the roof's underside on the console, its shadow on the plinth](images/e2-relic-a3d.png)

![The overlook on the console: the valley's own panorama over the rim, the gate in fog](images/e2-overlook-a3d.png)

![Valley Light = Sun with Sun Dir = Sunset on the console: the scenery lit by the pass, the shadows turned with the sun](images/e2-sun-sunset-a3d.png)

Since its art pass the engine gained fog and light bridges, scenery tables, baked light with rays, every material class, terrain, and shadows of models; the valley used almost none of it. Stage E2 puts them into the picture, each through the engine's API, each measured and each with a switch, within the owner's limits: 60 FPS, no animation of models or characters (Phase 5), no water. The code is the scene's (`src/scenes/valley_scene.c`) and its effects module (`src/scenes/valley_fx.c/h`, with its arithmetic in `valley_calc.h`, host-tested by `tests/host/test_valley.c`); the engine is unchanged.

### What was added, and with what

| Feature | Engine calls | What it does | Switch: `VALLEY_FX` bit / Start menu |
|---|---|---|---|
| Fog | `model_pass_begin_ex()` with `.fog = true`; `atmosphere_set_fog_near()` / `_far()` / `_enabled()` | the time of day's fog colour (its preset's), its range stretched to the valley's length by `VALLEY_FOG_SCALE` (8): Dusk 1,600 to 7,200 units. From the mouth the gate is clear, the shrine two thirds fog, the far ridge the sky's colour; the relic, the flames and the fireflies fade with the scenery (the CPU path's fog); the shadows, near the camera only, are not fogged | 0x01 / Environ → Fog (the valley starts On) |
| Sky panorama | `skybox_load("rom:/valley_sky.sprite")`, `sky_haze_set_range()` | distant dusk ranges round the horizon, the nearest with a fringe of pines, their crests lit on the sun's side, long clouds lit from below near it: `assets/valley_sky.png`, made by `assets/blender/valley_fx_assets.py` (plain Python, seamless by construction) under the contract of [SKY.md](SKY.md#panorama-contract); faded into the fog by a haze range stretched like the fog's (48 % at Dusk). Up the valley its own ridges hide it; down the valley (the overlook, the terrace looking back) it stands over the mouth's rim | 0x02 / Environ → Panorama |
| Lantern flames | `anim_texture_load()` (`rom:/anim/valley_flame.anim`, 64 × 32 CI4: whole in TMEM, one upload a frame for every flame), an `AnimSprite` per lantern (`anim_sprite_update()` in `on_update`), `billboard_draw_at()` | a flickering flame in each lantern within 16 units and in view, cylindrical, 0.30 units, lit by an ambient of 1 (it shows its sheet's colours, as the lit paper shows its baked glow). The paper box is closed, so the flame is drawn on the camera's side of it, 0.36 units from its centre (outside its corners), over the lit paper: a flame seen through paper. Each lantern plays at its own speed and from its own point of the loop. The sheet is `flame16` with its transparent entry coloured like the flame's edge: with the black of the original, a bilinear dark outline showed on the paper | 0x04 / none: no row fits; always on |
| Fireflies | `particle_emitter_create()` four times from one static definition (eight each, 32 at most), `particle_emitter_set_active()`, `particle_update()`, `particle_draw()` in the post-draw | yellow-green points of light by the path between the lanterns of the first two terraces: each plays the sheet's `blink` (a soft dot that brightens and fades: `assets/valley_fly.png`, 64 × 32 I4, whose texels are their own alpha, so the dot's edge fades out) once over its life (`PARTICLE_ANIM_LIFE`), drifting; an emitter spawns while the camera is within 30 units. **None is drawn within 3 units of the eye:** a particle's quad grows as one over its depth, and the console's first pictures showed a firefly near the camera as a four-point star 25 to 35 pixels across, larger than a lantern; `particle_draw()` is given a copy of the frame's camera with its near plane at 3 units (`valley_fx_fireflies_begin()`; the particle loop culls against it, unchanged), so a firefly's quad is at most 9 pixels and its dot about 5 (half-size 4 engine units). **Alpha-blended, not additive:** the RDP's additive sum wraps instead of saturating, and over the lantern-lit grass the additive fireflies' cores came out blue and magenta in ares | 0x08 / none: always on |
| Shadows | `shadow_begin()`, `shadow_draw_blob_ground()` with `.sides = 8`, `shadow_draw_projected_at()`, `shadow_end()`; `heightfield_sample()` once at init, `heightfield_height()` when the sun changes | within 24 units and in view: with **Projected** each of the sixteen lanterns and the gate's two posts projects a proxy along the sun onto the level plane at the ground's height under it (the scenery has no proxies of its own: a Tiny3D model's triangles live in blocks the CPU cannot read, so the valley builds them, "Projected shadows" below); where that plane is not the ground it lays a round blob in the ground's plane instead; the 8 nearest projected at once, the choice held while the camera moves. With **Blob** round blobs (octagons) for all of them. The relic projected onto the level plinth (Projected) or a round blob on its pedestal's top (Blob) within 16 units. The sun: Sun Dir's with Valley Light = Sun, the bake's with Baked. The blobs stay centred under their casters, as contact shadows (dusk); the bake paints no shade at the lanterns' or the posts' feet, so nothing is doubled | 0x10 / Lighting → Shadows (the valley starts Projected), Shadow Dark |
| The roof's underside | the scenery's levels (`ModelLodRule` `"shrine_roof"`, 20 units) | the shrine's roof is an object of its own in two forms (`assets/blender/valley_art.py`): within 20 units `shrine_roof`, the tiers with their undersides, eave boards and a collar between the tiers, so that from below or the side no sky shows through the roof; farther, `shrine_roof_lod1`, the roof of the first art pass. The overlook (21 units from the roof) and the gate draw exactly the triangles they drew | 0x20 (off: the far form everywhere) / none |

**Rows shared with the Legacy scene.** Fog and Shadows are Legacy rows too, off by default there. While the valley runs they are its own: On and Projected on its first visit, then the player's last choice in the valley (kept across Reset Scene), and when it ends each goes back to what the Legacy scene had (`src/scenes/valley_rows.h`, host-tested). Panorama, Shadow Dark, Sun Dir and Environ → Preset have one choice for both scenes: a change in either shows in the other. The Legacy scene greys Fog unless its Preset is Custom and Panorama while its sky is off, the valley greys Sun Dir while its light is baked; the valley shows every row it applies again when it starts, and every shared row again when it ends (a `VALLEY_ROWS` row at each init says what is shown; the switch soak's end row is `VALLEY_SWITCH,END,18,rows=ok`). A row whose effect a measuring build leaves out is greyed out.

### The measuring build

`make VALLEY=1 VALLEY_FX=<mask>` builds the valley with only the effects in the mask (0x01 fog, 0x02 panorama, 0x04 flames, 0x08 fireflies, 0x10 shadows, 0x20 the roof's underside; unset: all, 0x3f); the options stamp records it, `VALLEY_META` prints it (`fx=0x3f,fx_names=...`) with the heap the effects took (`heap_fx`, `heap_pano`). Each `VALLEY` row gains what the effects drew and cost: `flames`, `shadows`, `fireflies` (alive), `uploads` (the CPU path's texture loads), `sky_us`, `shadow_us`, `flame_us`, `particle_us` (CPU, averages over about 32 frames). Two views follow the eleven, whose rows stay comparable: `eaves` (under the roof's corner, the underside and the relic's shadow) and `fireflies` (low on the path among the first lanterns); the run ends `VALLEY,END,13`.

**`VALLEY_FX=0` is close to the scene before E2, not equal to it.** The roof is an object of its own in the model whatever the mask (its far form, the old roof, is drawn everywhere): one more part in seven of the eleven old views, the same triangles. The model's file is 9.9 KB larger (203,937 against 194,068 bytes), and the scene holds 11.0 KB more heap (on the console 1,179,912 against the anchor's 1,168,896: the file, and the effects' heap block, which since this round is allocated only when flames, fireflies or shadows are compiled in). The time of day's sun is set to the direction the scenery was baked with under every mask (it lights the relic and casts its shadow). In every view `VALLEY_FX=0` measures what the anchor does within 0.02 ms (next section).

### What it costs

**Measured on the console** (2026-12-06, Analogue 3D, 3Dos 1.7.0, Unleashed+; the sitting of the stage's commit `e98a713`: seven `make VALLEY=1` debug ROMs in one chain, every effect on, `VALLEY_FX=0`, one without fog, one without the panorama, one without the roof's underside, one without the CPU path's three (flames, fireflies, shadows: `VALLEY_FX=35`, 0x23), and the anchor, the tree before E2; anti-aliasing off, dithering on, baked light, debug text on). Every view of every ROM at 60.0 FPS with no frame shown late; the scripted walk (`VALLEY_WALK,END,4195,46.367,12.889,16.033`) and the switch soak (`VALLEY_SWITCH,END,18`) the same in all seven. `VALLEY_FX=0` measures what the anchor does within 0.02 ms in every view:

| View | CPU ms, 0 → all | RSP span ms, 0 → all (worst frame) | RDP ms, 0 → all | Parts | Triangles, 0 → all | Flames, shadows, fireflies |
|---|---|---|---|---|---|---|
| mouth | 2.29 → 3.18 | 9.90 → 10.38 (10.55) | 8.35 → 8.61 | 51 | 3,582 | 0, 4, 14 |
| gate | 2.25 → 3.79 | 9.70 → 10.37 (10.53) | 8.07 → 8.38 | 50 | 4,128 | 4, 8, 11 |
| lanterns | 1.38 → 2.54 | 6.50 → 6.98 (7.03) | 6.06 → 6.53 | 28 | 2,761 | 2, 2, 20 |
| stairs | 2.21 → 3.20 | 8.77 → 9.21 (9.25) | 7.50 → 7.78 | 42 | 4,112 | 0, 4, 28 |
| terrace_back | 1.38 → 2.90 | 7.22 → 7.87 (8.05) | 6.12 → 6.52 | 29 | 2,994 | 4, 4, 16 |
| pines | 1.30 → 1.89 | 6.38 → 6.72 (6.90) | 5.50 → 5.74 | 16 | 1,800 | 0, 0, 29 |
| shrine_ahead | 2.11 → 3.28 | 7.42 → 8.76 (9.13) | 7.22 → 8.28 | 21 | 1,994 → 2,306 | 4, 4, 12 |
| relic | 2.04 → 2.86 | 9.40 → 10.95 (11.89) | 9.29 → 10.68 | 17 | 2,058 → 2,370 | 0, 1, 12 |
| **overlook** | 2.25 → 2.54 | **11.97 → 12.26 (12.47)** | 10.87 → 11.10 | 49 | 3,812 | 0, 0, 0 |
| ridges | 1.29 → 1.59 | 6.19 → 6.70 (6.96) | 6.02 → 6.40 | 11 | 1,114 → 1,426 | 0, 1, 0 |
| hillside | 1.29 → 1.84 | 5.32 → 5.67 (5.71) | 4.97 → 5.22 | 14 | 1,461 | 0, 0, 20 |
| eaves (new) | 2.11 → 3.46 | 8.34 → 10.14 (10.17) | 7.85 → 9.38 | 20 | 2,015 → 2,327 | 3, 3, 13 |
| fireflies (new) | 2.23 → 3.70 | 9.29 → 9.96 (10.12) | 7.74 → 8.11 | 47 | 4,087 | 4, 4, 14 |

The parts column is all on: one more than the anchor in seven of the eleven old views (the roof is its own object, "The measuring build" above). What the effects' own clocks read in the same run, all on (CPU, averages over about 32 frames; `flame_us` and `shadow_us` have a floor of 13 to 16 and 28 to 34 µs with nothing drawn: the culling of sixteen lanterns and eighteen casters):

| View | Uploads | `sky_us` | `shadow_us` | `flame_us` | `particle_us` |
|---|---|---|---|---|---|
| mouth | 4 | 264 | 185 | 13 | 543 |
| gate | 5 | 264 | 310 | 590 | 507 |
| lanterns | 2 | 262 | 131 | 403 | 486 |
| stairs | 4 | 268 | 192 | 15 | 633 |
| terrace_back | 2 | 244 | 193 | 584 | 608 |
| pines | 1 | 278 | 34 | 16 | 364 |
| shrine_ahead | 5 | 274 | 191 | 585 | 254 |
| relic | 4 | 265 | 383 | 16 | 256 |
| overlook | 3 | 232 | 28 | 13 | 51 |
| ridges | 0 | 270 | 75 | 14 | 50 |
| hillside | 1 | 280 | 33 | 15 | 329 |
| eaves | 5 | 297 | 464 | 493 | 251 |
| fireflies | 5 | 257 | 193 | 593 | 566 |

Each effect, from the ROMs that leave one out [console]:

| Effect | CPU | RSP span and RDP | Heap |
|---|---|---|---|
| Fog | nothing measurable (+0.03 to 0.10 ms) | nothing measurable: an opaque screen costs the RDP 1.86 ms fogged or not [console, M1], and every valley material reads the vertex colour, none its alpha | 0 |
| Panorama | `sky_us` 183 → 232 to 297 µs | +0.22 to 0.28 ms in every view, the band drawn behind the scenery or not (the overlook 12.00 → 12.26) | 41,328 B |
| The roof's underside | nothing per frame | only where its near form is drawn (within 20 units): the relic +1.09 ms of span (9.86 → 10.95; 2,058 → 2,370 triangles), the eaves +1.23 (8.91 → 10.14), shrine_ahead +0.77 (7.99 → 8.76), the ridges +0.23; nothing elsewhere | the model's file +9.9 KB |
| Flames, fireflies, shadows (all on against `VALLEY_FX=35`) | +0.18 ms (the overlook) to +1.41 ms (the gate): a flame about 148 µs (590 µs for four, the sheet's upload with the first), a blob about 39 µs (310 for eight), the relic's projection 383 µs, the fireflies 250 to 630 µs for 11 to 29 alive over a floor of 50 µs | +0.0 to 0.4 ms of span (the gate 9.98 → 10.37) | the effects' heap block, the two sheets, the emitters: 6,696 B at `e98a713` [ares], 8,656 B since this round |

**The rule holds with a millisecond to spare:** the overlook, the heaviest view, 11.97 → 12.26 ms of span (its worst frame 12.47) against 13.3; the relic's close view 9.40 → 10.95 (worst 11.89), the roof's underside the larger part of it. The CPU, all on, needs 1.6 to 3.8 ms. At 30 FPS (Settings → Frame Rate) a frame has 26.7 ms: the costs above are per frame, the same at either rate, and take half the share.

**After the sitting.** The console's pictures of the `lanterns` view showed two fireflies near the camera as four-point stars 25 to 35 pixels across, larger than the lantern beside them. This round draws none within 3 units of the eye, makes them a little smaller (half-size 4 engine units, was 5) and draws a soft dot instead of the star ("What was added", the fireflies' row). The figures above are the star's, with the near ones in; the pool (32), the sheet's size (1 KB, the star's was CI4 with a palette) and the upload (one a frame) are what they were, and a firefly nearer than 3 units costs nothing now. In ares the particle clock reads what it read before the change, view for view (`particle_us` within −15 to +5 % of `e98a713`'s, as the number alive varies) [ares, this round]: it is to be measured on the console. The round's other changes (the effects drawn in the post-draw, after the relic; their work between calls moved out of the post-draw's frame; the HUD out of line) leave the RSP span as it was in every view [ares], and the CPU reads 0.01 to 0.22 ms more per view than at `e98a713` [ares], about 40 µs of it the culling floors of `shadow_us` and `flame_us`; neither the old frame order nor a `LAYOUT_PAD=448` or `HEAP_PAD=512` twin moves the rest by more than 0.07 ms. Also to be measured on the console: the CPU, all on, has 9.5 ms to spare.

### The owner's tour: the sun, the menu, projected shadows (2026-12-06)

The owner toured the console ROM of `e98a713`, booted straight into the valley, and reported three things; the review and the console sitting of the round that answered them (`7ff29a6`) found more, answered in a third round.

**"All of the environmental settings are greyed out, and there is no way to turn the baked lighting on and off as before."** A dump of the menu as the player finds it (`VALLEY_MENU` rows, read from the menu model's own flag; at every start since then) shows, at boot and after a Reset Scene, every row the valley applies enabled: Environ → Preset, Fog, Panorama, Valley Light, Anti-Alias, Dither; Lighting → Shadows, Shadow Dark (and Sun Dir with Sun, below). The other six Environ rows and ten Lighting rows are greyed because the valley does not apply them; before E2 (`232f33f`) the valley offered four Environ rows and no Lighting row, so E2 had enabled more rows, not fewer. The fault was Valley Light's **effect**, twice over:

- E2's `apply_time()` set the scene's sun to the bake's own direction in both modes, so Sun lit the scenery from where its bake already lit it. Sun now takes Lighting → Sun Dir.
- With that fixed, the console showed Sun turning the scenery nearly black at every direction, Top included. The scenery's vertex colours are its bake, light times material, and a lit pass multiplies them by the light it is given: the time of day's own light, at Dusk an ambient of 0.08 and a sun of 0.3 (as Tiny3D takes them, 0 to 255: ambient 20/15/31, sun 38/23/38), so a face got at most 0.23 of its bake: a dusk bake darkened by a dusk light. Before E2 the pass was given the same light (only its direction differed), so this mode was as dark at Dusk then. **The rule now** (`valley_calc.h`, "Valley Light = Sun"): an ambient of 0.55 and a sun of 0.65 from Sun Dir, each in the time of day's colour taken half-way to white; at Dusk ambient 117/105/140 and sun 166/133/166 [ares, `VALLEY_LIGHT` rows]. A face turned from the sun keeps 0.55 of its bake, a level face under a 35-degree sun about 0.9, a face toward it the whole bake (Tiny3D saturates the sum): about the baked look's brightness, shaded by the sun, the shading turning with Sun Dir. The relic is lit by the same light. Since the bake's light is multiplied, what the bake lit by itself dims where the sun does not reach it: the lanterns' paper glows less in Sun than in Baked.

**"There is no way to change the sun angle."** The valley applies Lighting → Sun Dir (Front, Side, Top, Sunset, Dawn: the game's table, shared with the Legacy scene). With Valley Light = Sun it is the direction of the light the pass lights the scenery with, of the relic's light and of the shadows. With Baked it is greyed: the scenery's light is in its vertex colours and cannot turn, so the relic and the shadows keep the bake's sun (the HUD's title says which: "Dusk, baked light", "Dusk, sun Top"). The presets give no direction; Sun Color, Brightness and Ambient stay greyed (the rule above takes the time of day's colours). `make VALLEY=1` checks it after the walk at the gate's view, driving the rows as a player would and measuring each state as a view is measured (a `VALLEY_LIGHT` row with what the pass was given, a `VALLEY_LIGHT_VIEW` row in the `VALLEY` rows' columns, then a picture; the HUD names the state):

| State [ares] | Pass light | Ambient, sun as given to Tiny3D | CPU ms | RSP span ms (worst) | `shadow_us` |
|---|---|---|---|---|---|
| baked | none | 255/255/255, 0/0/0 (the vertex colours as they are) | 8.42 | 12.25 (12.47) | 2,623 |
| sun (Front) | 0.577/0.577/0.577 | 117/105/140, 166/133/166 | 8.45 | 12.68 (12.78) | 2,643 |
| sun_top | 0/1/0 | the same | 7.96 | 12.34 (12.58) | 2,048 |
| sun_sunset | 0.866/0.200/0.458 (the shadows' sun raised to 0.766/0.500/0.405) | the same | 8.43 | 12.65 (12.90) | 2,591 |
| restored (Baked) | none | 255/255/255, 0/0/0 | 8.39 | 12.26 (12.35) | 2,626 |

Every state at 59.8 FPS with no frame late in ares; the lit pass costs the RSP about 0.4 ms more at the gate (one directional light per vertex) [ares]. The 51 to 59 FPS the HUD showed in the console's Sun pictures of `7ff29a6` came from the check itself, which took each picture 30 frames after the last (the picture blocks 0.1 to 0.2 s, and the HUD's FPS averages half a second), not from the mode: the measured rows of the next sitting say what the mode costs on the console. `VALLEY_LIGHT,END,ok=1`; the check puts back the values it started from.

**"The projected shadows are straight up, so the lanterns' shadows are just boxes around them."** At `e98a713` only the relic projected; the lanterns and the gate's posts had square blobs centred under them in both modes. Now:

- **Projected** (Lighting → Shadows): lanterns and gate posts project a **proxy** along the sun, onto the level plane at the ground's height under each (`shadow_draw_projected_at()`). The proxies are built in `valley_fx.c` from the art script's measures (`valley_calc.h`): a lantern's shaft, lamp and roof, three convex pieces, 21 corners and 26 triangles in one smooth group (the shaft's and the lamp's top faces lie inside the piece above and are left out: they face the sun whenever it is up and would be projected for nothing), about 13 drawn; a gate post's box, 8 and 12. One mesh per kind, one matrix moved from caster to caster; blocks of 940 and 440 bytes (`VALLEY_SHADOW_PROXY`).
- **Which may project:** a projection is right only where that level plane is the ground, so a caster may project when its foot stands on ground within 8 degrees of level (`SHADOW_LEVEL_NY`) and the height field along its shadow, at a third, two thirds and the whole of its length, stays within 4 engine units of the foot (`SHADOW_FIT`; checked when the sun changes, `valley_fx_set_sun()`); its shadow then lies those 4 units above the foot's level (`SHADOW_PROJ_LIFT`), so ground that rises inside the tolerance cannot hide part of it, and where the ground falls it hangs at most 8 units over it. With 0.2 units of tolerance and a lift of 3 units, as in `7ff29a6`, rising ground could hide parts of a fitting shadow. For the bake's sun 16 of the 18 casters fit, for Front 15, for Top 18, for Sunset 15 [ares]. The sun used for the projection is raised to 30 degrees at least (`SHADOW_MIN_ELEVATION`), which caps a shadow at 1.7 times its caster's height: Sunset's 11.5-degree sun would throw a gate post's shadow 26 units across the valley.
- **Which project:** the 8 nearest of those within 24 units (`SHADOW_PROJECTED_MAX`), a caster that projected the frame before counted about 10 % nearer (`SHADOW_KEEP`), so the choice holds as the camera moves and a caster coming into range does not take a projection back and forth; the rest keep blobs. A projected caster is culled by its shadow's bounds (`shadow_draw_projected()` does), not by a sphere at its foot sized for a blob: from the gate a post's foot can be out of view while its shadow lies in front of the camera (in `7ff29a6` that shadow was not drawn and popped in as the camera turned).
- **A limit of the projection:** a shadow triangle with a corner behind the eye or past the screen's guard band is dropped whole (the pinned projection clips nothing), so with the eye standing in a long shadow (a gate post's at a low sun) pieces of it near the eye are missing.
- **Blob** and the fall-back: **round blobs**, octagons, through the engine's new `ShadowGroundConfig.sides` ([LIGHTING.md](LIGHTING.md#shadows-on-other-ground)): 6 triangles against the square's 2, flat grey, no texture; 89.0 against 43.5 µs a blob in the Tiny3D example's meter [console]. They stay centred under their casters: a contact shadow, right for dusk, where a blob shifted along the sun would read as a second, detached shadow.

**What it costs** [console, the sitting of `7ff29a6` against `0113452`; every view 60.0 FPS, no frame late; CPU ms, RSP span ms, `shadow_us`]:

| View | CPU ms | RSP span ms | `shadow_us` |
|---|---|---|---|
| gate | 3.89 → 5.02 | 10.38 → 10.73 | 311 → 1,429 |
| mouth | 3.28 → 3.74 | 10.38 → 10.54 | 183 → 670 |
| lanterns | 2.48 → 2.83 | 6.96 → 7.03 | 142 → 503 |
| stairs | 3.30 → 3.96 | 9.23 → 9.50 | 187 → 859 |
| terrace_back | 2.90 → 3.59 | 7.84 → 8.06 | 204 → 876 |
| shrine_ahead | 3.36 → 3.98 | 8.73 → 8.93 | 188 → 783 |
| eaves | 3.58 → 3.80 | 10.15 → 10.20 | 466 → 706 |
| fireflies | 3.76 → 4.44 | 9.95 → 10.16 | 186 → 868 |

The relic, the overlook (12.27 ms, its worst frame 12.47), the pines, the ridges and the hillside are unchanged. Eight projected casters cost the gate +1.13 ms of CPU and +0.35 ms of span. The third round's proxy leaves four triangles out per lantern (about 44 µs each on the console, 0.26 ms at the gate; in ares the gate's `shadow_us` 2,857 → 2,629) and projects a little fewer for the tighter fit; its console figures come with the next sitting.

**Heap** [console, `7ff29a6`]: the valley holds 1,251,320 bytes at each stop of the switch soak; the tour's `TOUR_HEAP` peak is the valley's stops, 1,264,056 bytes, its Reset Soak's delta 0. The effects take 14,824 bytes [ares] (8,656 before): the two proxies' meshes and geometry, placed in the mesh colour window, and their records; the rest of the growth is one more frame-queue chunk at every stop, the frames now carrying the shadows' triangles.

### The final tree on the console

Three things above were left for a later sitting: the fireflies' clock once they were soft points, the CPU's room with everything on, and the third round's 26-triangle proxy. The sitting after the last fix round (2026-12-06, [BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · E2"; the record `docs/benchmarks/2026-12-06-p4-e2-valley-debug-a3d.txt`) measured them in its `VALLEY` rows: `particle_us` 240 to 609 µs in the views where fireflies are alive (51 to 55 µs where none are), the CPU's dearest view the gate at 4.87 ms (8.4 ms to spare, where ares had said 9.5), and the gate's eight shadows with the 26-triangle proxy at `shadow_us` 1,307 µs (ares had read 2,629). In the same sitting every one of the thirteen views ran at 60 FPS with no frame late, everything on, baked light, Shadows = Projected; the CPU 1.71 to 4.87 ms, the RSP span 5.67 to 12.27 ms (the overlook the tightest, its worst frame 12.48: 1.0 ms to spare); the light check `VALLEY_LIGHT,END,ok=1`, the rows `VALLEY_ROWS,offered=21,shown=20,sun_dir=grey,ok=1`, `VALLEY_SWITCH,END,18,rows=ok` with the valley at 1,251,296 bytes at each stop. **Not measured again in it:** what each effect costs. Those figures come from the first sitting's ROMs, each with one effect left out (`docs/benchmarks/2026-12-06-p4-e2-valley-{before,fx0,nofog,nopano,noroof,nocpu,handed-in}-debug-a3d.txt`), and from the `7ff29a6` sitting (the projection); no ROM of the final tree leaves an effect out. The per-view table is in [RENDER_PATHS.md](RENDER_PATHS.md#the-worked-example-measured-the-shrine-valley) and [LARGE_SCENES.md](LARGE_SCENES.md#7-what-the-valley-costs).

### Memory

**Memory.** In use while the valley runs, on the console at `e98a713`: 1,236,152 bytes all on (the same to the byte from the second round of the switch soak on), 1,179,912 with `VALLEY_FX=0`, 1,168,896 in the anchor; after the first review round 1,238,328 all on [ares; 1,236,352 at `e98a713`]: the effects' per-visit arrays moved from static RAM into their heap block (1.5 KB) and the camera copy for the fireflies' cut (0.5 KB); the firefly sheet is 32 bytes smaller (no palette); after the owner's tour round 1,251,320 on the console at every soak stop (the shadows' proxies and one more frame-queue chunk: "The owner's tour" above). **The heap budget's figure** (the peak of the tour's `TOUR_HEAP` rows, CLAUDE.md) became the valley's at `e98a713`: `TOUR_HEAP,20,valley_soak,1257048` on the console, over the Showcase's menu (1,253,808), so 1,257,048 bytes of 1,536 KB; after the owner's tour round (the review rounds' heap blocks, the shadows' proxies, the chunk of the next sentence held at both stops) 1,264,056 bytes on the console (1,234 KB), still the peak. The 8,200 bytes between the valley's two stops at `e98a713` (1,248,848 → 1,257,048) are one more chunk of one of the frame queue's four queues: rspq grows a queue's command list in chunks that double up to 8 KB (2,048 words, and the heap's 8-byte header) and keeps them until the queues are released, at a switch to another scene; the soak's first Reset Scene recorded a frame larger than that queue had held. It is not a leak and not the scene's to free. The switch soak shows the same chunk at one valley stop of ten [ares: `VALLEY_SWITCH,16` 1,246,528 against 1,238,328]; the first review round's tour [ares] read 1,250,840 at both valley stops and 1,242,640 at the start of the soak, whose first reset released the queues (next paragraph); after the owner's tour round 1,264,088 at both stops and at the soak's start alike, the frames' shadows keeping the chunk in use, over the Showcase's menu at 1,253,840 [ares].

**A Reset Scene** (Settings → Reset Scene, the Reset Soak): the scene manager cleans a scene up and inits it again in one frame without waiting for the RDP (it waits only on a switch to another scene), so the old visit's model, panorama and sprites, freed through `engine_call_after_rdp()`, were still held while the new init loaded its own: 1,569,192 bytes on the console in the tour's soak at `e98a713`, 3.7 KB under the 1,572,864 the heap may reach. The valley's init now waits as a switch does when its own cleanup ran in the same frame (`engine_frame_queue_release()`: the RSP and the RDP finish, the deferred frees run, the queues go back), so the two visits never meet: each reset's init ends at the heap the visit before ended its init with (1,192,064 against 1,192,024 after the first review round, 1,198,232 against 1,198,192 after the owner's tour round), against 1,562,016 before [ares, the tour's soak]; the soak's peak is the scene's running figure, and `SOAK,resets=10,heap_before=1264088,heap_after=1264088,delta=0`. The wait is at most two frames inside a reset that is a cut and a 120 ms load anyway (`SCENE,reset` rows: `init_us` 120 → 125 ms [ares]); everything shows in the first frame, the panorama too.

**Static RAM** in the demo's release build: 972 KB before E2, 988 KB with it (of the 1,024 KB budget), 1,004 KB with every module function linked (the keep twin). It grows in steps, not by the valley's size (about 9 KB of code and data): the code before the model block is padded to a fixed I-cache colour, so it takes 16 KB at once when it outgrows its pad (E2's code did; 2,232 bytes of that pad are left in the release build, 2,200 in the keep twin, after the review rounds' 7 KB of code: the next 2 KB of code before the model block costs 16 KB of static RAM), and the .bss before the heap's anchor likewise takes 8 KB at once (D47): E2's first build took that step too, and this round moved the effects' per-visit arrays into a heap block, so the .bss is 408 bytes over the tree before E2 and inside its pad (1,568 bytes left in the release build). ROM: 944 → 976 KB.

### The re-bake

**Its own commit, for the owner to keep or revert** (reverting it gives back the script's bake and nothing else). The valley's vertex colours were baked by `valley_art.py` itself: a cool ambient, a low warm sun, the sixteen lanterns' pools, and shade painted by hand under the pines, at the foot of the walls, under the roof and where things meet the ground. The re-bake lights the same scene with the engine's tool, `tools/blender_bake_light.py` ([LIGHTING.md](LIGHTING.md#baking-light)), from the rig `assets/blender/valley_light.json`: the same lights, the hand-made shade replaced by the sun's soft shadows (8 rays a corner over a disc) and ambient occlusion (24 rays, reach 2 units, strength 0.5), times each face's tint (`Tint`, which `valley_art.py` now writes beside `Col`); the lanterns' paper stays emissive, the ridges keep their painted colours. The chain, in background Blender runs with folders of their own ([BLENDER_SETUP.md](BLENDER_SETUP.md#batch-runs)):

```sh
blender --background --factory-startup --python assets/blender/valley_art.py -- --save build/valley_art.blend
blender --background --factory-startup build/valley_art.blend --python assets/blender/valley_bake.py \
    -- --rig assets/blender/valley_light.json --save build/valley_baked.blend
blender --background --factory-startup build/valley_baked.blend --python tools/blender_model_export.py \
    -- --out assets/models/valley_art.glb --collection valley
```

What `valley_bake.py` decides, and why:

- **Two passes.** The levels of detail lie inside one another (a pine region and its plainer twin, the roof's two forms): baked together each would shadow the other, so the full levels are baked with the twins hidden, then the twins with their full objects hidden.
- **What is baked again:** the terrain, the pines, the lanterns, the rocks and the roof (`REBAKE`). The masonry (the walls, the stairs, the gate, the shrine) keeps the script's light. Its faces are single quads from under the ground to under a cap stone, and light changes only at vertices: the first re-bake darkened whole wall faces nearly to black through their buried and capped corners, where the script grades them by height. Everything casts shadows and occludes, the masonry too.
- **No shadows of the lanterns' own light.** A lantern's table would shade the ground under it within about a unit; the terrain's vertices are two to four units apart there and showed it only as a broad dimming of the pools (the scene's blob shadow draws the contact shadow at the foot; the bake paints none there, so nothing is doubled).
- **Exposure 1.06.** The occlusion and the tool's exact storage of dark values (the script's lifts them, [LIGHTING.md](LIGHTING.md#colours-and-their-steps)) took about 5 % of the brightness of the approved look; the exposure gives it back. Measured on ares pictures of the 3-D area (luma, re-bake against the script's bake): the gate +0.6 %, the stairs −0.6 %, the shrine ahead −0.7 %, the relic +1.4 %, the overlook −2.3 %, the pines −4.2 % (darker under their tiers: the occlusion).

What it changes ([ares, E2]): the roof's upper tier shades the lower one, the pines are darker inside and under their tiers and lighter at their tips, the hillsides darker where the pines stand, the ground at the foot of the walls and around the lanterns slightly darker. The dusk's colours and the lanterns' pools are as they were. Per object the tool's `--compare` puts the new colours 9 to 51 steps of 255 from the script's on average, as the console gets them (the terrain 15 to 33, the lanterns 20 and their twins 9, the pines 33 to 37, the roof 16 and 22, the rocks 25 to 51; the exposure lifts every value a little, the occlusion and the shadows lower some much). The model's file is 203,937 bytes, 8 more than with the script's colours (the importer merges vertices of equal colour); nothing per frame changes. Before-and-after pictures of the gate, the stairs, the relic, the overlook and the pines: the stage's hand-off (ares); the console's at the orchestrator's sitting.

## Blended shadows (SH1, 2026-12-06)

The owner, after touring the valley at a low sun: "the shadow casts a HARD black shadow which doesn't always look right ... what is the feasibility of a blended texture/shadow where the shadowed color is blended with the shadow". Stage SH1 explores it as engine code ([LIGHTING.md](LIGHTING.md#blended-shadows): a blended shadow pass in `render/shadow_ground.h`, cold; `shadow.c` unchanged) and shows it here in six **styles**, in builds made for it only (below): the valley of every other build is the tree before SH1, so the Phase 4 exit's figures hold; which style, if any, becomes the default is the owner's and the orchestrator's choice after the console sitting.

| Style | What the pass draws | What goes wrong [ares, SH1] |
|---|---|---|
| 0 Hard | `shadow_begin()`'s opaque grey (RGB 21, 21, 25 at Medium), as before | the ground replaced: black bands at Sunset |
| 1 Blend | the ground darkened by Shadow Dark's strength (Medium: 39 % of its brightness left), its texture and baked light through it | a lantern's three proxy pieces overlap at two junctions: two darker patches along each lantern's shadow. The gate's posts (one box each) are exact |
| 2 Once | 1 with Z written, so a second triangle of a caster's plane should fail the depth test | in the valley's low views it changes nothing: two triangles of one plane differ in depth by more than the Z-buffer keeps (the Tiny3D example's steeper view loses most of its overlaps, with streaks of speckle) |
| 3 Soft | 2, the round blobs soft (an octagon with a core of half its radius, fading to its rim; 22 shade triangles) | the junctions as in 2; a soft blob costs 2.6 to 2.8 times a flat one |
| 4 Stack | 3, a projected lantern drawn piece by piece (roof, lamp, shaft), each piece's plane 1.5 units below the one before it, with Z written | none seen: one even shadow per lantern. The roof's part of the shadow lies 3 units higher (a pixel or two of parallax near the eye); two more projection calls per lantern |
| 5 Depth | 4 with every piece on the lantern's plane, each drawn 2·10⁻⁴ of the depth range nearer than the next (the light copy's depth bias) instead of higher | one even shadow per lantern with the plain blend's outline, no parallax, the cost of 4; near the eye (the lanterns view) two or three single pixels darken twice where the depth noise beats the margin, which 4 does not show. The margin is measured in the views tried, not proven for every view |

**Choosing.** Only a build given `make VALLEY_SHADOW=<n>` has the styles (`make VALLEY=1 VALLEY_SHADOW=<n>` for the measuring build; any boot mode, debug or release; 0 to 5, another value stops the build; recorded in the options stamp, printed by a `VALLEY_SHADOW_META,build=<n>,style=<name>` row after `VALLEY_META` at every load of the valley). **Name such ROMs by hand:** a build without `VALLEY=1` writes the variant's usual ROM, `engine-debug.z64` (`engine.z64` in release, `engine-debug-tour.z64` ...), the default build's name: copy it to a name that says the style before building anything else; the `VALLEY_SHADOW_META` row in its log is the proof of what it was. It starts the valley in style n; **D-Right** steps through the styles at run time and the HUD's title names the style in place of the scene's name ("Blend shadows - Dusk, sun Sunset"); no Start menu row has room (Lighting and Environ are full), and Shadow Dark keeps its meaning in every style. A build without `VALLEY_SHADOW`, debug or release, compiles none of it and links none of the blend code: its code and data are the tree's before SH1 byte for byte (the debug, release and `VALLEY=1` ELFs compared section by section with the base's, built with one `SOURCE_DATE_EPOCH`).

**What `make VALLEY=1 VALLEY_SHADOW=<n>` adds.** The light check (after the walk, at the gate's view) shows, after its four light states, the gate with Valley Light = Sun and Sun Dir = Sunset in each style, `sunset_hard`, `_blended`, `_once`, `_soft`, `_stack`, `_depth` (a `VALLEY_LIGHT` row each with `shadow_style=` and `shadow_us=`, a `VALLEY_LIGHT_VIEW` row, a picture on the console), then in a debug build `validator_blended` and `validator_depth` with the RDP validator on (their rows' timing is the validator's; no picture: it tears the screen on the console, D18), then puts back what it started from. The thirteen `VALLEY` rows are measured in the ROM's own style. A plain `make VALLEY=1` runs the light check of before SH1: its four states and `restored`.

**Findings** [ares, SH1; the console's figures follow the list]:

- The gate at Sunset: the posts' long shadows and seven lanterns' cover about 6 % of the screen. Blended, the path and the grass show through them; with the hard grey they are black bands.
- CPU of the shadow pass at the gate at Sunset (8 shadows, 7 projected), in one run of the final tree (`VALLEY_SHADOW=4`): hard 2,455 µs, blend 2,487, once 2,487, soft 2,806, stack 3,763, depth 3,775 [ares]. Blending costs one mode batch a frame (23 to 40 µs per view against the hard ROM in every one of the thirteen views); the soft blob its triangles; the stacked lanterns ten more projection calls. The hard ROM draws what the tree before SH1 draws: the same parts, triangles, shadows and walk in all thirteen views.
- Heap: a build with `VALLEY_SHADOW` holds the stacked styles' three piece meshes, 6,616 bytes more in the effects' block (`heap_fx` 14,824 → 21,440); the valley's stops of the switch soak 1,251,520 → 1,257,064 bytes [ares, the final tree's ROMs]. A build without it builds none of it: `heap_fx` 14,824 as before SH1.
- Static RAM: a release build with `VALLEY_SHADOW` takes the next 16 KB step, 988 → 1,004 of 1,024 KB (the blend code, 5.8 KB, and the valley's choice outgrow the 2.2 KB of code room in front of the model block: [RENDER_PATHS.md](RENDER_PATHS.md)); without it the release build is the base's, section for section, with its room. The Tiny3D example, which links the blend code for its Shadow Style option, took the same step: 684 → 700 KB [CI budgets, SH1].
- RDP: about 0.035 ms more for the blend on that 6 % (a blended screen costs 2.44 ms against 1.86 opaque, [MATERIALS.md](MATERIALS.md#8-costs)), a little more with Z written; nothing in ares to measure.
- The RDP validator, blended and by depth at the gate at Sunset: findings only in the first frame after it starts (commands it met before that frame's `SET_COLOR_IMAGE`, modes it had not seen yet: the start-up the Tiny3D example's tour shows too), none in the 239 frames after [ares, the final tree].
- Every style's ROM (`VALLEY_SHADOW=0` to `4`, the first round) runs its views, its walk, its light check (`VALLEY_LIGHT,END,ok=1`) and its switch soak (`VALLEY_SWITCH,END,18,rows=ok`), and so do the final tree's `VALLEY_SHADOW=4` ROM (with style 5 in its light check) and its ROM without the option, whose rows equal the base's run in everything but timing [ares].

**On the console** (three sittings, 2026-12-06; [BENCHMARKS.md](BENCHMARKS.md), "SH1: blended shadows") [console, SH1]:

- A ROM without `VALLEY_SHADOW` measures as the Phase 4 exit's ROM in all thirteen views (CPU within 0.01 ms, span within 0.02, the shadow pass within 1 µs).
- Every style runs every view at 60 FPS with no late frame. At the gate at Sunset, in one ROM: CPU 4.89 ms hard, 4.89 blend, 4.91 once, 5.10 soft, 5.53 stack, 5.51 depth; RDP 8.53 ms hard, 8.70 to 8.73 blended. The stairs and the shrine pay most for the soft blobs (+0.7 to +0.8 ms of CPU); the worst view, the overlook, stays at 12.28 of 13.3 ms of span.
- The pictures agree with ares: Blend and Once show a lantern's pieces darkened twice where they overlap; Stack and Depth give one even shadow, Depth with the true outline and a single pixel darkened twice here and there near the eye. Where two casters' shadows cross, every blended style darkens twice.
- The valley's default stays Hard (the owner, 2026-12-07, after walking through every style at the TV: Stack looks best, Blend and Once flicker in motion and show the lantern's overlaps, Depth is still being judged; shadows appearing abruptly at 24 units and long shadows dropping out part by part beside the camera are defects of every style, BENCHMARKS.md "SH1: blended shadows"). A blended default links the blend code into the demo's default build: the 16 KB step of static RAM (1,004 of 1,024 KB) and a sitting of every benchmark kind, so it belongs with the layout stage.

![A stone lantern's shadow on the path, on the console, three times: a blue-black slab, then see-through with its overlapping pieces darker, then one even see-through shadow](images/sh1-lantern-shadows-a3d.png)

*Hard, Blend and Depth at the lanterns view [console, SH1].*

## Shadows near and far (SH2, 2026-12-07)

The owner's walk through every style (SH1's last sitting) found two defects of every style, the default hard one included. **Shadows appeared abruptly**, about two lanterns away: a caster farther than `SHADOW_RANGE` (24 units) cast nothing and one inside it cast at full strength. **A long projected shadow beside the camera disappeared part by part** (the gate's posts): the pinned projection drops every triangle with a corner behind the eye's plane, and a post's proxy is one box 5.35 units tall whose shadow triangles each span the shadow's length. SH2 built the engine's two answers ([LIGHTING.md](LIGHTING.md#long-shadows-beside-the-camera), [LIGHTING.md](LIGHTING.md#fade-by-distance)) and puts them into the valley's option builds; the default build is its base's, byte for byte.

- **Clip, every style:** once a frame, before the pass, `clip_decide()` asks the engine's prepared test (`shadow_clip_test_prepare()` once, `shadow_clip_test_needs()` per projected caster; nothing when nothing projects) whether each projected caster's shadow reaches beside or under the camera; those go through `shadow_draw_projected_at_clip()`, the others through the pinned `shadow_draw_projected_at()` as before. The casters standing still keep their answers while the view-projection, the sun and the style do not change; the relic, which turns, is asked every frame. A lantern of the stacked styles is decided once with its whole proxy's sphere and a slack of half its pieces' spread (Stack: 1.5 units), and all its pieces go the same way, each with its own lift (Stack) or depth bias (Depth): the clipped path uses the pinned code's depth formula, so a cut piece lies where its uncut part would.
- **Fade, the blended styles (1 to 5):** every caster's strength falls from full at `SHADOW_FADE_FROM` (0.65) of its range to none at the range, blobs and projections alike; the relic over its own 16 units. At the draw, `valley_fade()` compares the caster's squared distance (found once a frame by `choose_projected()`) with the band's start: a caster inside it with the full strength in force costs that compare; a caster in the band gets its factor (a root) and one `shadow_pass_fade()`, and the first full-strength caster after it one more. The hard style cannot fade and keeps today's behaviour. A longer range for the faded styles (32 units) was tried and does not pay (below): the range stays 24 (`SHADOW_RANGE_FADED`, one define).
- **D-Left** steps the fixes: off, clip, fade, both; a build starts with both, D-Right still steps the styles. The picture to the PC (D-Left in other builds) moves to Z + D-Left. Z is the one button whose action (Run) has no press of its own and does nothing standing still; every other button is taken (the stick, the C buttons, L and R move or look, A, B, Start, D-Right act on their press, D-Up and D-Down are the engine's debug pages), so there is no free combination that leaves movement alone: hold Z without moving. The HUD's second line ends with the state (`fix:both`), the bottom line names the two keys; a `VALLEY_SHADOW_FIX,clip=1,fade=1` row per change; `VALLEY_SHADOW_META` gains `clip=` and `fade=`.
- **The light check** (`make VALLEY=1 VALLEY_SHADOW=<n>`) adds, after its states of SH1 and before `restored`: `post_clip_off` and `post_clip_on` (hard, Sunset, standing just past the gate beside the right post and looking along its shadow to its tip), `post_stack`, `post_depth` (both fixes), `validator_post` (debug builds: Stack with the RDP validator on), then `row_fade_off` and `row_fade_on` (Stack, Sunset, at the mouth down the left lantern row: the first pair 13 units away, the second 19, inside the band, the third 25, past the range). Its `VALLEY_LIGHT` rows gain `shadow_fix=`, `clipped=` (projections through the clipped path), `cut=` (triangles cut), `faded=` (shadows drawn below full strength) and `clip_us=` (the clip's decision, averaged). The states of SH1 run with both fixes, so their rows of the blended styles now measure the fade too. Each view's `VALLEY` row is followed by a `VALLEY_FIX` row (option builds only): the fix state, the shadows drawn and projected, and of the view's last frame the calls through the clipped path, the triangles cut and the shadows faded, then `clip_us`, the clip's decision averaged (the light rows carry it too).

**Findings** [ares, SH2 fix round 1; the `VALLEY_SHADOW=4` ROM, and for the fixes' own cost a twin that differs from it in one byte of data, the fixes' start state (off), so its code and its placement are the same; the pair was built one change before the round's head (the clipped path's screen mapping shared), whose own run differs from it by at most 3 % in every row]:

- Beside the gate post at Sunset the post's shadow, which runs from its foot behind the camera to 8 units ahead, is **missing entirely** with the clip off and **whole** with it on (two projections through the clipped path, six triangles cut); Stack draws it whole and even, the path's texture through it, with no line or pixel darkened twice along the cuts (enlarged, `post_stack_zoom.png`). The shadow pass: 1,539 µs off, 1,992 µs on (off draws less: the post's shadow is not there); Stack 2,959 µs, Depth 2,958.
- Down the lantern row: 6 shadows either way, with the fade on the second pair's two at about 60 % of the strength; the pass 2,749 µs off, 2,865 µs on. In a still picture the difference is those two shadows, lighter.
- The thirteen views in the stacked style, all at 60 FPS, the shadow pass with both fixes against the twin with both off (µs): mouth 1,545 → 1,664, gate 3,379 → 3,523, lanterns 1,767 → 1,658, stairs 2,936 → 2,800, terrace 2,825 → 2,573, pines 1,035 → 612, shrine ahead 2,685 → 2,434, relic 1,477 → 1,287, overlook 186 → 200, ridges 526 → 406, hillside 1,029 → 598, eaves 2,859 → 2,802, fireflies 2,798 → 2,939. At the gate at Sunset: hard 2,492 → 2,505, blended 2,520 → 2,658, stacked 3,652 → 3,780. Against SH1's own ROM (another link, so a few per cent of placement either way) the gate view is 3,493 → 3,523, the fireflies view 2,938 → 2,939, the mouth 1,564 → 1,664, hard at Sunset 2,453 → 2,505, stacked 3,762 → 3,780; SH2's first round had 4,315, 3,721, 1,895, 2,769 and 4,517 there (it asked the test per piece and computed every caster's fade between the projections).
- **Where the rest goes** (the rows' `clip_us` and `fade_us`): deciding the clip costs 0 with nothing projected and 4 to 42 µs a frame with the camera at rest (the relic's question; the casters standing still keep their answers); a camera that moves prepares the test and asks every projected caster every frame, 45 to 97 µs in these views (measured in the build before the answers were kept). The fade costs 34 to 88 µs a frame in the views with 2 to 4 faded casters, about 20 to 30 µs each (`shadow_pass_fade()` is cold code: in this link it lies on the I-cache colours of `mat4_mul()` and `mat4_mul_vec3()`, which the next projection then fetches again; drawing the casters of the band after the others took the mouth's 66 µs to 34). A view whose shadows all lie in front of the camera thus pays its faded casters and, while the camera moves, the questions.
- **The clipped path is cheaper here than the pinned one**: in the eight views where the test sends lanterns to it (7 to 24 calls, nothing cut) the pass is 0.06 to 0.43 ms shorter with the clip on (pines 1,035 → 612 µs). In the Tiny3D example the same path costs 1.4 times the pinned call ([LIGHTING.md](LIGHTING.md#long-shadows-beside-the-camera)), so this is the valley's link, not the path: not explained (the pinned call's unpinned light copy, `plane_light`, lies at D-cache colour 0x1D48–0x1E20 in this build, over the per-object constants' line at 0x1E00; a question for the layout stage).
- **Range 32 against 24** for the faded styles (two ROMs, thirteen views): the mouth 4 → 8 shadows and 1,864 → 4,127 µs of shadow pass (CPU 6.89 → 9.09 ms), the stairs +0.9 ms, the terrace +1.0 ms, the fireflies view +0.9 ms, the overlook 0 → 3 shadows, +1.6 ms of CPU and +0.37 ms of span (the valley's tightest view, 12.27 of 13.3 ms on the console at the exit), for the lanterns between 24 and 32 units, drawn at under 70 % of their strength and fading to nothing. Kept at 24.
- The RDP validator on at the gate with Blend and Depth and at the gate post with both fixes (`validator_blended`, `validator_depth`, `validator_post`): findings only in its first frame, the start-up SH1 recorded (it starts in the middle of a frame), none after.
- **The change between a blob and a projection** (the eight nearest fitting casters project, `choose_projected()`) is a change of shape the fade does not hide: a caster becomes the eighth-nearest and its octagon turns into a long shadow at the same strength. Not judged in motion (the ares runs here have no controller and the tour's views are cuts). A cross-fade would need both shadows of a caster drawn near the switch with complementary strengths, which in a blended pass darkens their overlap (the foot) twice; choosing the projected casters by a distance instead of a count would let the switch happen at a fixed radius where a short band of its own could fade the projection in over the blob. Neither is built: a question for the owner at the TV.

**On the console** (2026-12-07, Analogue 3D, 3Dos 1.7.0 Unleashed+; `make VALLEY=1 VALLEY_SHADOW=4` and `=0`, each against the ROM of SH1's tree built the same hour; [BENCHMARKS.md](BENCHMARKS.md), "SH2: shadows near and far"):

- Every view at 60 FPS with no frame shown late, in the stacked and in the hard style; the RSP span and the RDP's time within 0.07 ms of SH1's ROM in every view (the overlook 12.27 of 13.3 ms).
- **The shadow pass with both fixes against SH1's ROM:** stacked −112 to +59 µs a view (gate 1,675 → 1,686, fireflies 1,412 → 1,456, mouth 781 → 840, pines 422 → 334), hard −16 to +96 µs (gate 1,229 → 1,272, fireflies 1,149 → 1,245). The first round's code had cost up to +590 µs a view (gate 2,265): it asked the test for each of a lantern's three pieces.
- **Beside the gate post at Sunset** the post's shadow is missing with the clip off and whole with it on, in the hard, the stacked and the depth style, with no line or pixel darkened twice along the cuts (the picture below; enlarged four times, nothing): the pass 817 → 1,126 µs for two projections through the clipped path and six cut triangles, the RDP +0.4 ms for the shadow that is now drawn.
- **Down the lantern row** the second pair's shadows are lighter with the fade on: the pass 1,402 → 1,458 µs. In a still picture the difference is small; whether shadows now grow in instead of appearing is judged walking.
- **Where it goes:** the clip's decision 12 to 13 µs a frame with eight projected casters (22 to 26 where the relic is asked every frame), the fade 21 to 39 µs for 2 to 4 faded casters. At the gate at Sunset the styles cost, SH1 → SH2: hard 1,231 → 1,277 µs, blended 1,252 → 1,353, soft 1,429 → 1,532, stacked 1,835 → 1,845, depth 1,848 → 1,845.
- The scene's heap is 704 bytes larger in an option build (369,024 → 369,728 at the switch soak, which ends `VALLEY_SWITCH,END,18,rows=ok`).

![The ground beside the valley's gate post at sunset, on the console, three times: the post's long shadow missing, then drawn whole and black, then whole and see-through](images/sh2-post-shadow-a3d.png)

*The gate post's shadow beside the camera: dropped by the pinned projection (clip off), whole through the clipped one (hard), and in the stacked style.*

**Still open, for the owner at the TV:** the change between a blob and a projection as a caster becomes one of the eight nearest (above), and which style becomes the default with the layout stage.

## Which path draws what

| Drawn by | What | Why |
|---|---|---|
| Tiny3D | terrain, path, walls, stairs, the gate, the shrine's plinth, posts and roof (since E2 the roof in two forms: with its underside within 20 units, plain beyond), lanterns, pines, both ridges, fogged by the time of day | the bulk: 13 % of the CPU path's CPU time per object |
| The CPU path | the relic | Tiny3D has no specular highlight; the relic is the same mesh as in the first showcase |
| The CPU path | the sky gradient and, since E2, the valley's dusk panorama (distant ranges over the valley's ends; both ridges are geometry) | the engine's sky ([SKY.md](SKY.md)) |
| The CPU path | since E2: a flame in each lantern within 16 units (animated billboards), up to 32 fireflies (one set of textured particle emitters), none within 3 units of the eye | animated billboards and particles ([SPRITE_ANIM.md](SPRITE_ANIM.md), [PARTICLES.md](PARTICLES.md)) |
| The CPU path | since E2: the shadows of the lanterns and the gate's posts within 24 units, with Shadows = Projected the nearest eight projected from proxies built in code where the ground under their shadow is level and round blobs on the height field elsewhere (with Shadows = Blob, round blobs for all); the relic's shadow on its plinth (projected) or pedestal (blob) within 16 | shadows on other ground ([LIGHTING.md](LIGHTING.md#shadows-on-other-ground)); the scenery's triangles live in blocks the CPU cannot read, so its casters are stand-ins ([LARGE_SCENES.md](LARGE_SCENES.md#the-cpu-path-layer-in-the-same-frame)) |
| The CPU path | the tour's text, the HUD, the fade | the engine's UI |

Frame order, as [RENDER_PATHS.md](RENDER_PATHS.md) prescribes: the sky (the gradient, the panorama), the Z clear, one Tiny3D pass (`on_draw`), the CPU path's objects (the relic), then in the post-draw the shadows, the flames, the fireflies, the HUD and the Start menu ([LARGE_SCENES.md](LARGE_SCENES.md#the-cpu-path-layer-in-the-same-frame)).

## What is not in it

- No character (Phase 5). The camera walks on the engine's height field and walker ([TERRAIN.md](TERRAIN.md), since H1; from 2026-12-05 until then on a height table of the scene's own); colliders from the model's parts exist since T5b, but the valley walks on its height field alone.
- No water (decided with the theme).
- No point lights at run time, no translucent surfaces, no anti-aliasing by default, no colour-grade pass: the budget above has no room for them (anti-aliasing is an option, Environ → Anti-Alias, measured in "Culling and levels of detail" above).
- No second time of day: dusk only in the vertex colours. The other times of day change the sky, the fog and the relic's light, not the scenery's bake ([LIGHTING.md](LIGHTING.md#several-times-of-day) lists the options and their memory).
- No seamless path-to-grass blend (E2 looked at it): the engine's way, two textures blended by vertex colour in 2 cycles, needs the blend in the vertex colour, where the valley keeps its baked light (the lanterns' pools lie on exactly those strips), and the blend by vertex alpha is drawn without fog ([MATERIALS.md](MATERIALS.md#two-textures)); the grass and dirt are also two CI4 textures, which one material cannot pair. It waits for a light baked into textures or a third way.

## What it needs first, and what is uncertain

*The concept's list of 2026-12-05, kept as the record. How each item turned out, as of 2026-12-06:* (1) the model API and the scenery were built (T4, T5a) and the valley is drawn through both; (2) the overlook held: 12.27 ms of RSP span with every effect on, 3,812 triangles, without a third level for the pines (E2); (3) the RSP's work per vertex after the RDP has started is still not measured apart, and in a scene drawn from a model's blocks the span is the RDP's time plus 0.13 to 1.63 ms (the views of 2026-12-05), 0.29 to 2.09 ms with the last art pass's CPU-path layers over the scenery; (4) the depth precision is still not measured ([LARGE_SCENES.md](LARGE_SCENES.md#8-limits-and-pitfalls)); (5) both estimates were measured in E2: the panorama +0.22 to +0.28 ms of span, a flame about 148 µs of CPU, the fireflies 250 to 630 µs ("The last art pass" above). E1 passed (every view at 60 FPS under the rule, "The first measurement on the console" above).

1. **The model API (stage T4) and models with levels of detail and culling by chunk (T5a).** Until they exist a game loads a model by hand as `examples/t3d` does.
2. **The overlook.** With the whole valley in the frustum, 2,000 drawn triangles hold only if levels of detail and the fog's far cut work as planned. The grey-box in the engine (stage E1) measures this view first; if it does not hold, the pines get a third, flatter level or the valley gets shorter.
3. **The RSP's work per vertex after the RDP has started** is not measured (it is hidden behind the RDP's time). 2,000 drawn triangles of small props mean more vertices than the benchmark's pillars had; E1 shows whether the RSP becomes the limit.
4. **Depth precision** with a far plane three times further than the first showcase's: to be checked on the stairs' steps in E1.
5. **The two estimates in the table** (the sky, and the flames, particles and HUD) are measured in E1.

E1 passes when every view of the tour runs at 60.0 FPS with the three clocks under 13.3 ms; only then is anything textured.

## How the pictures were made

`assets/blender/showcase2_greybox.py` builds the valley from blocks in a batch run of Blender, renders the three views and prints the triangle counts quoted above:

```
blender --background --factory-startup --python assets/blender/showcase2_greybox.py -- --out docs/images
```

(with `BLENDER_USER_SCRIPTS` and `BLENDER_USER_CONFIG` set to folders of the run's own, [BLENDER_SETUP.md](BLENDER_SETUP.md)). It is a sketch for this decision, not an asset: nothing of it goes into a ROM.

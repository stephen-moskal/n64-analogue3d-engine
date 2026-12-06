# Showcase 2: the shrine valley (concept, approved)

**Status: stage E0 of [ROADMAP_v2.md](ROADMAP_v2.md) §8, approved by the owner on 2026-12-05, with the direction to push the fidelity of the scene and the engine: the limits below are the starting point that the grey-box in the engine (E1) measures, and whatever the measurements free is spent on the picture. Nothing is modelled or built yet.** The theme, the shrine valley, was the owner's choice (2026-12-05). This page fixes what the valley contains, where the camera goes, what a frame may cost, and which render path draws what.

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
| Environ → Valley Light | "Baked": the scenery as authored in Blender. "Sun": the pass lights it with the time of day's sun |
| Environ → Anti-Alias, Dither | the Tiny3D pass's RDP mode (anti-aliasing costs 1 to 2.7 ms of RDP time, dithering nothing) |
| Lighting → Shadows, Shadow Dark | since E2: Off; Blob (the lanterns', the gate's posts' and the relic's); Projected (the relic projected onto the plinth, the scenery's blobs as before); their grey |
| Debug | the engine's tab, all of it: the overlay pages (D-Up cycles them: Stats, Profiler, Memory, Frame, RSP, Input), the profiler switch, the RDP validator, the CSV dump, Reset Soak, Menu Sweep, and Scene |

The three Environ rows are new and exist in builds with Tiny3D only; the Legacy scene greys them out.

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

**Levels of detail, corrected the same day.** The documentation audit found that the scene paired a plainer twin with the first part of its object's name, whatever its material: a pine region is a bark part and a foliage part of one name, so one material's two levels measured their distance from different points, and in a narrow band of distance that material was drawn twice or not at all. Every part of an object now changes level by one point ([LARGE_SCENES.md](LARGE_SCENES.md#build-the-part-table-once)). In the measured views only the hillside changes, from 15 parts and 1,511 triangles to 14 and 1,461; every view is at 60 FPS as before.

## The last art pass (E2, 2026-12-06)

Since its art pass the engine gained fog and light bridges, scenery tables, baked light with rays, every material class, terrain, and shadows of models; the valley used almost none of it. Stage E2 puts them into the picture, each through the engine's API, each measured and each with a switch, within the owner's limits: 60 FPS, no animation of models or characters (Phase 5), no water. The code is the scene's (`src/scenes/valley_scene.c`) and its effects module (`src/scenes/valley_fx.c/h`, with its arithmetic in `valley_calc.h`, host-tested by `tests/host/test_valley.c`); the engine is unchanged.

### What was added, and with what

| Feature | Engine calls | What it does | Switch: `VALLEY_FX` bit / Start menu |
|---|---|---|---|
| Fog | `model_pass_begin_ex()` with `.fog = true`; `atmosphere_set_fog_near()` / `_far()` / `_enabled()` | the time of day's fog colour (its preset's), its range stretched to the valley's length by `VALLEY_FOG_SCALE` (8): Dusk 1,600 to 7,200 units. From the mouth the gate is clear, the shrine two thirds fog, the far ridge the sky's colour; the relic, the flames and the fireflies fade with the scenery (the CPU path's fog); the shadows, near the camera only, are not fogged | 0x01 / Environ → Fog (the valley starts On) |
| Sky panorama | `skybox_load("rom:/valley_sky.sprite")`, `sky_haze_set_range()` | distant dusk ranges round the horizon, the nearest with a fringe of pines, their crests lit on the sun's side, long clouds lit from below near it: `assets/valley_sky.png`, made by `assets/blender/valley_fx_assets.py` (plain Python, seamless by construction) under the contract of [SKY.md](SKY.md#panorama-contract); faded into the fog by a haze range stretched like the fog's (48 % at Dusk). Up the valley its own ridges hide it; down the valley (the overlook, the terrace looking back) it stands over the mouth's rim | 0x02 / Environ → Panorama |
| Lantern flames | `anim_texture_load()` (`rom:/anim/valley_flame.anim`, 64 × 32 CI4: whole in TMEM, one upload a frame for every flame), an `AnimSprite` per lantern (`anim_sprite_update()` in `on_update`), `billboard_draw_at()` | a flickering flame in each lantern within 16 units and in view, cylindrical, 0.30 units, lit by an ambient of 1 (it shows its sheet's colours, as the lit paper shows its baked glow). The paper box is closed, so the flame is drawn on the camera's side of it, 0.36 units from its centre (outside its corners), over the lit paper: a flame seen through paper. Each lantern plays at its own speed and from its own point of the loop. The sheet is `flame16` with its transparent entry coloured like the flame's edge: with the black of the original, a bilinear dark outline showed on the paper | 0x04 / none: no row fits; always on |
| Fireflies | `particle_emitter_create()` four times from one static definition (eight each, 32 at most), `particle_emitter_set_active()`, `particle_update()`, `particle_draw()` in the post-draw | yellow-green sparks by the path between the lanterns of the first two terraces: each plays the sheet's `blink` (a dot that grows to a star and shrinks) once over its life (`PARTICLE_ANIM_LIFE`), drifting; an emitter spawns while the camera is within 30 units. **Alpha-blended, not additive:** the RDP's additive sum wraps instead of saturating, and over the lantern-lit grass the additive fireflies' cores came out blue and magenta in ares | 0x08 / none: always on |
| Shadows | `shadow_begin()`, `shadow_draw_blob_ground()`, `shadow_draw_projected_at()`, `shadow_end()`; `heightfield_sample()` once at init | blobs on the height field under the sixteen lanterns and the gate's two posts within 24 units and in view (the scenery has no proxies: a Tiny3D model's triangles live in blocks the CPU cannot read), the ground under each found once (nothing moves); the relic projected onto the level plinth (Projected) or a blob on its pedestal's top (Blob) within 16 units, its sun the direction the scenery was baked with. Blobs where the ground slopes, the projection only on level ground ([LIGHTING.md](LIGHTING.md#shadows-on-other-ground)). The bake paints no shade at the lanterns' or the posts' feet, so nothing is doubled | 0x10 / Lighting → Shadows (the valley starts Projected), Shadow Dark |
| The roof's underside | the scenery's levels (`ModelLodRule` `"shrine_roof"`, 20 units) | the shrine's roof is an object of its own in two forms (`assets/blender/valley_art.py`): within 20 units `shrine_roof`, the tiers with their undersides, eave boards and a collar between the tiers, so that from below or the side no sky shows through the roof; farther, `shrine_roof_lod1`, the roof of the first art pass. The overlook (21 units from the roof) and the gate draw exactly the triangles they drew | 0x20 (off: the far form everywhere) / none |

Fog and Shadows are rows the Legacy scene shares, off by default there: the valley starts from its own choice and keeps it while it runs, then gives each row back as it found it (`own_rows` in `valley_scene.c`), so neither scene changes the other's look. A row whose effect a measuring build leaves out is greyed out.

### The measuring build

`make VALLEY=1 VALLEY_FX=<mask>` builds the valley with only the effects in the mask (0x01 fog, 0x02 panorama, 0x04 flames, 0x08 fireflies, 0x10 shadows, 0x20 the roof's underside; unset: all, 0x3f); the options stamp records it, `VALLEY_META` prints it (`fx=0x3f,fx_names=...`) with the heap the effects took (`heap_fx`, `heap_pano`). Each `VALLEY` row gains what the effects drew and cost: `flames`, `shadows`, `fireflies` (alive), `uploads` (the CPU path's texture loads), `sky_us`, `shadow_us`, `flame_us`, `particle_us` (CPU, averages over about 32 frames). Two views follow the eleven, whose rows stay comparable: `eaves` (under the roof's corner, the underside and the relic's shadow) and `fireflies` (low on the path among the first lanterns); the run ends `VALLEY,END,13`.

### What it costs

**Measured in ares** (2026-12-06, the debug ROM, `VALLEY_FX` all against 0; ares does not time the RDP, so its span is the RSP's own work; its CPU runs this code 1.5 to 3 times slower than the console's, the scene's code nearer 1.5, the shadows' and particles' nearer 3):

| View | CPU ms, none → all | RSP span ms, none → all | Triangles handed to Tiny3D | Flames, shadows, fireflies | Estimated on the console: span ms |
|---|---|---|---|---|---|
| mouth | 3.51 → 5.10 | 10.53 → 11.02 | 3,582 | 0, 4, 13 | 9.88 → ~10.3 |
| gate | 3.51 → 6.28 | 11.05 → 11.86 | 4,128 | 4, 8, 13 | 9.69 → ~10.2 |
| lanterns | 2.07 → 4.01 | 6.62 → 7.01 | 2,761 | 2, 2, 20 | 6.48 → ~6.9 |
| stairs | 3.48 → 5.24 | 10.12 → 10.57 | 4,112 | 0, 4, 28 | 8.79 → ~9.3 |
| terrace_back | 2.08 → 4.73 | 8.15 → 8.83 | 2,994 | 4, 4, 12 | 7.20 → ~7.6 |
| pines | 2.00 → 3.03 | 4.64 → 4.80 | 1,800 | 0, 0, 28 | 6.40 → ~6.9 |
| shrine_ahead | 3.33 → 5.33 | 6.54 → 7.84 | 1,994 → 2,306 | 4, 4, 13 | 7.46 → ~8.2 |
| relic | 3.23 → 4.67 | 5.76 → 6.75 | 2,058 → 2,370 | 0, 1, 15 | 9.47 → ~10.3 |
| **overlook** | 3.52 → 4.08 | 11.95 → 12.08 | 3,812 | 0, 0, 0 | **11.97 → ~12.3** |
| ridges | 1.98 → 2.50 | 2.92 → 3.40 | 1,114 → 1,426 | 0, 1, 0 | 6.15 → ~6.9 |
| hillside | 2.00 → 2.92 | 3.91 → 4.05 | 1,461 | 0, 0, 21 | 5.37 → ~5.8 |
| eaves (new) | 3.33 → 5.67 | 5.77 → 7.14 | 2,015 → 2,327 | 3, 3, 14 | |
| fireflies (new) | 3.50 → 6.08 | 10.64 → 11.38 | 4,087 | 4, 4, 14 | |

Every view at 59.8 FPS in ares (its own pacing) with no frame late, all off and all on. The last column adds to the console's measured span of each view (the table of "A scene of the demo" above) what the effects should cost the RDP:

| Effect | CPU [ares] | The RDP on the console (estimated: the arithmetic) | Heap |
|---|---|---|---|
| Fog | not apart (in the CPU path's draws) | 0: an opaque screen costs 1.86 ms fogged or not [console, M1]; every valley material reads the vertex colour, none its alpha, so every one is fogged | 0 |
| Panorama | `sky_us` 421–476 against 270–290 without: +130–190 µs (the console: +32 to +57 µs [console, S9]) | **+0.27 ms** [console, S9]: six pieces of 64 rows in copy mode wherever the band is on screen, behind scenery or not | 41,328 B |
| Flames | `flame_us` 672–994 µs for two to four (the sheet's upload with the first) | two triangles each (2 × 2.9 µs) and a few hundred texels, one 1 KB upload a frame: ≤ 0.04 ms for four | 6,696 B with the fireflies' sheet, the billboard quad and the emitters |
| Fireflies | `particle_us` 420–1,070 µs for 12 to 28 alive | two triangles each and a small blended fill: 28 × 5.8 µs = 0.16 ms at most, one upload | (above) |
| Shadows | `shadow_us` 220–560 µs for two to eight blobs; the relic's projection (44 triangles) about 640 µs | two triangles a blob, about 22 for the relic: 8 × 5.8 + 22 × 2.9 µs ≈ 0.11 ms at most | 0 (the casters are static data) |
| The roof's underside | nothing per frame (three more parts in the scenery's table) | within 20 units only: +312 triangles handed to Tiny3D, of which about 100 to 150 face the camera: +0.3 to 0.45 ms where the roof is seen from below | the model's file 194,068 → 203,929 B |

**The overlook stays under the rule:** it sees no flame, firefly or shadow (none within their ranges), draws the plain roof, and pays the panorama (+0.27 ms) and the fog (0): about 12.3 ms of span against 13.3, 1.0 ms of room left. The heaviest new costs land in the views that had the most room: the relic's close view about 10.3 ms, the gate's about 10.2 ms. The CPU, all on, is 6.3 ms in ares at the gate, about 2.5 to 4 ms on the console, against 13.3.

**Memory.** The valley in use while it runs: 1,236,872 bytes all on, 1,180,648 all off (ares; both repeat to the byte from the second round of the switch soak on, `VALLEY_SWITCH,END,18`). The tour's valley stop holds 1,249,352 bytes, under the tour's peak (the Showcase's menu, 1,253,840), so the heap budget's figure is unchanged. A Reset Scene in the valley holds the old scene's model and panorama until the RDP is past them while the new init loads: 1,562,016 bytes at that moment in the tour's soak, 10.8 KB under 1,536 KB. Static RAM in the demo's release build: 972 → 996 KB of the 1,024 KB budget (the valley's new code and data are 9.1 KB; the rest is the alignment of the sections before Tiny3D's block, which is linked at fixed colours); 988 → 1,012 KB with every module function linked. ROM: 944 → 960 KB.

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

## Which path draws what

| Drawn by | What | Why |
|---|---|---|
| Tiny3D | terrain, path, walls, stairs, the gate, the shrine's plinth, posts and roof (since E2 the roof in two forms: with its underside within 20 units, plain beyond), lanterns, pines, both ridges, fogged by the time of day | the bulk: 13 % of the CPU path's CPU time per object |
| The CPU path | the relic | Tiny3D has no specular highlight; the relic is the same mesh as in the first showcase |
| The CPU path | the sky gradient and, since E2, the valley's dusk panorama (distant ranges over the valley's ends; both ridges are geometry) | the engine's sky ([SKY.md](SKY.md)) |
| The CPU path | since E2: a flame in each lantern within 16 units (animated billboards), up to 32 fireflies (one set of textured particle emitters) | animated billboards and particles ([SPRITE_ANIM.md](SPRITE_ANIM.md), [PARTICLES.md](PARTICLES.md)) |
| The CPU path | since E2: blob shadows on the height field under the lanterns and the gate's posts within 24 units, the relic's shadow on its plinth (projected) or pedestal (blob) within 16 | shadows on other ground ([LIGHTING.md](LIGHTING.md#shadows-on-other-ground)) |
| The CPU path | the tour's text, the HUD, the fade | the engine's UI |

Frame order, as [RENDER_PATHS.md](RENDER_PATHS.md) prescribes: sky, Z clear, one Tiny3D pass, the shadows and the flames on the scenery, the CPU path's objects (the relic), the fireflies, HUD.

## What is not in it

- No character (Phase 5). The camera walks on the engine's height field and walker ([TERRAIN.md](TERRAIN.md), since H1; from 2026-12-05 until then on a height table of the scene's own); colliders from the model's parts exist since T5b, but the valley walks on its height field alone.
- No water (decided with the theme).
- No point lights at run time, no translucent surfaces, no anti-aliasing by default, no colour-grade pass: the budget above has no room for them (anti-aliasing is an option, Environ → Anti-Alias, measured in "Culling and levels of detail" above).
- No second time of day: dusk only in the vertex colours. The other times of day change the sky, the fog and the relic's light, not the scenery's bake ([LIGHTING.md](LIGHTING.md#several-times-of-day) lists the options and their memory).
- No seamless path-to-grass blend (E2 looked at it): the engine's way, two textures blended by vertex colour in 2 cycles, needs the blend in the vertex colour, where the valley keeps its baked light (the lanterns' pools lie on exactly those strips), and the blend by vertex alpha is drawn without fog ([MATERIALS.md](MATERIALS.md#two-textures)); the grass and dirt are also two CI4 textures, which one material cannot pair. It waits for a light baked into textures or a third way.

## What it needs first, and what is uncertain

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

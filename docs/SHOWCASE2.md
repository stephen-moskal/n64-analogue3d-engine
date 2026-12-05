# Showcase 2: the shrine valley (concept, approved)

**Status: stage E0 of [ROADMAP_v2.md](ROADMAP_v2.md) §8, approved by the owner on 2026-12-05, with the direction to push the fidelity of the scene and the engine: the limits below are the starting point that the grey-box in the engine (E1) measures, and whatever the measurements free is spent on the picture. Nothing is modelled or built yet.** The theme, the shrine valley, was the owner's choice (2026-12-05). This page fixes what the valley contains, where the camera goes, what a frame may cost, and which render path draws what.

The second showcase is Phase 4's proof: a large environment drawn by Tiny3D at 60 FPS on the Analogue 3D, several times the triangle count of the first showcase's courtyard ([SHOWCASE.md](SHOWCASE.md), about 900 drawn triangles), with the CPU path beside it for what Tiny3D does not do. It is a place to look at, on a camera tour and with a free camera. It is not a level: no character, no walking, no collision with the ground (those belong to Phase 5).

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

## Which path draws what

| Drawn by | What | Why |
|---|---|---|
| Tiny3D | terrain, path, walls, stairs, the gate, the shrine's plinth, posts and roof, lanterns, pines, the near ridge | the bulk: 13 % of the CPU path's CPU time per object |
| The CPU path | the relic | Tiny3D has no specular highlight; the relic is the same mesh as in the first showcase |
| The CPU path | the sky gradient and the dusk panorama with the far ridge | the engine's sky ([SKY.md](SKY.md)), unchanged |
| The CPU path | a flame sprite in each lantern, up to 32 firefly particles | animated billboards and particles ([SPRITE_ANIM.md](SPRITE_ANIM.md), [PARTICLES.md](PARTICLES.md)) |
| The CPU path | the tour's text, the HUD, the fade | the engine's UI |

Frame order, as [RENDER_PATHS.md](RENDER_PATHS.md) prescribes: sky, Z clear, one Tiny3D pass, the CPU path's objects, particles, HUD.

## What is not in it

- No character, no walking, no collision with the ground (Phase 5).
- No water (decided with the theme).
- No point lights at run time, no translucent surfaces, no anti-aliasing, no colour-grade pass: the budget above has no room for them.
- No second time of day at first: dusk only. A second one is a second set of baked vertex colours and can be added in E2 if the heap allows.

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

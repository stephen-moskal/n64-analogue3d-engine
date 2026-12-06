# Tiny3D Integration: Where It Stands and How It Works

[Tiny3D](https://github.com/HailToDodongo/tiny3d) (MIT) is an RSP microcode and C library for libdragon that moves vertex transform, lighting and triangle setup from the CPU to the RSP. This engine has it as a **second, optional render path** beside its own CPU renderer: a game switches it on at build time, a game that does not is unchanged, and one scene can draw with both. This page says what the work of Phase 4 built, what has been proven on the console, how the two paths fit into one frame, how the module works inside, and what comes next. It is updated when a stage lands.

- The plan with every stage's acceptance: [ROADMAP_v2.md](ROADMAP_v2.md) §8.
- The measurements: [BENCHMARKS.md](BENCHMARKS.md), the sections "Phase 4 · T0" to "Phase 4 · E2".
- The developer's guide: [RENDER_PATHS.md](RENDER_PATHS.md) ("which path, and how": the decision guide by kind of object, the frame budgeted on three clocks with the valley as the example, troubleshooting, and [what the phase leaves for later](RENDER_PATHS.md#what-is-not-built-and-the-rule-until-it-is)), for models [MODELS.md](MODELS.md), and for a large scene at 60 FPS, with the shrine valley as the worked example, [LARGE_SCENES.md](LARGE_SCENES.md). What a ROM links from others: [THIRD_PARTY.md](THIRD_PARTY.md).
- For the maintainer: [how the module works inside](#how-the-module-works-inside) and [what to do after moving the Tiny3D pin](#after-moving-the-tiny3d-pin), below.

**Status on 2026-12-06: Phase 4 is complete but for its exit sitting.** Every stage below is built, reviewed and verified on the Analogue 3D. A game can switch Tiny3D on (the demo has it on by default and boots into the shrine valley; `make T3D=0` builds it without), draw geometry it builds in C and models authored in Blender in the same frame as the CPU path, read all three clocks of a frame, load, draw, light and fog models through the module's API, draw a large model culled by part with levels of detail and many copies from instance tables, give its materials every class a Fast64 material can express, bake light into scenery and light movers from probes, walk on height fields, and give models shadows and colliders ([RENDER_PATHS.md](RENDER_PATHS.md) is the guide, [ASSET_PIPELINE.md](ASSET_PIPELINE.md) the route from Blender; `examples/t3d` shows the API, `examples/materials`, `examples/lighting` and `examples/terrain` the rest). T2's sitting found that libdragon starts the RDP 2 to 5 ms late in every frame; the change that avoids it (T2b) is an opt-in experiment, and scenes are budgeted without it. The second showcase, the shrine valley, runs every one of its thirteen views at 60 FPS on the console with everything on, the tightest at 12.27 ms of RSP span against the 13.3 ms rule ([BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · E2"). **In progress:** the exit (E3): the documentation's last pass and the exit measurement on the console. What the phase leaves for later, each with the rule a game follows until it is built, is in one place: [RENDER_PATHS.md](RENDER_PATHS.md#what-is-not-built-and-the-rule-until-it-is).

## The stages

| Stage | What it delivers | Status |
|---|---|---|
| T0 · Spike | A throwaway game that draws with Tiny3D inside the engine's frame queue, to answer eleven questions before anything is designed | ✔ passed on the console 2026-12-04: go, no libdragon upgrade needed |
| T1 · Build integration | Tiny3D as a pinned submodule, `make T3D=1` / `GAME_T3D := 1`, the module `src/model/` (start, a pass, per-frame matrices), the example game `examples/t3d`, CI, the guide's first sections | ✔ verified on the console 2026-12-05: a build with the module linked benchmarks within ±0.2 % of its twin (the empty scene +0.01 ms, as the twin's own repeat); the example at 60 FPS |
| T2 · Measurement | RSP time per frame (the RSP span: overlay, CSV rows, every benchmark step, `engine_rsp_span()`), Bench = T3D (48 steps: both paths, a ceiling series, lights, passes, seven fill classes) | ✔ verified on the console 2026-12-05: Tiny3D needs 13 % of the CPU path's CPU time for 64 pillars; 96 pillars hold 60 FPS; a screen of fill costs the RDP 1.4 to 2.5 ms by class |
| T2b · The hold released | libdragon holds a frame's RDP commands until the RSP's first buffer switch; one block after the Z clear ends that | an experiment, off by default (`make HOLD_RELEASE=1`): it took 128 pillars from 53 to 60 FPS. The RDP hang seen in its tour was D48, a defect of the normal build (a `SYNC_FULL` inside a frame, [ENGINE.md](ENGINE.md#after-a-sync_full-inside-a-frame-d48)), fixed 2026-12-05; the release itself still needs a soak before it can become the default |
| T3 · Asset pipeline | Blender + Fast64 → `.glb` → `.t3dm` in the build, `tools/model_check.py` (23 rules, a budget file per game), `tools/blender_model_export.py`, a template script | ✔ verified on the console 2026-12-05: a lantern from Blender drawn in the example at 60 FPS, nothing leaking into the objects beside it |
| T4 · Model API | `model_load` / `model_free`, a scene object that draws a model, light and fog bridges | ✔ verified on the console 2026-12-05: ten loads and frees and two Reset Soaks 0 bytes, a missing file refused, the fog and point-light bridges reading as in ares and as on the CPU path beside them, the validator clean with fog and with a point light; the valley through the API at 60 FPS in every view and 18 scene switches without a leak; no step of Bench = T3D more than 1.6 % slower than in T2's build, once its loop takes its matrices in one call ([BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · T4") |
| L1 · Baked light and light probes | `tools/blender_bake_light.py` (a light rig baked into vertex colours, with shadows and ambient occlusion), light probes (`src/render/light_probe.c`, `rom:/probes/*.lpb`), `model_light_set()` / `model_light_reset()` for a light per object, `examples/lighting` | ✔ verified on the console 2026-12-06 (reviewed first: one must-fix, the loose-point blend, fixed): the example's tour clean, a sample 44 µs per mover, a light per object 7 to 8 µs ([BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · T5a and L1") |
| M1 · Materials on Tiny3D | every material class a Fast64 material can express, enabled, checked and measured: two-texture materials (detail, blends by vertex colour or alpha), mipmaps, decals, cut-out, environment mapping, cel shading, outlines, additive and blended translucency, scrolls, tints; `model_set_material()`, `model_draw_outline()`; the checker's rules per class; the gallery `examples/materials` and its measuring tour; [MATERIALS.md](MATERIALS.md) | built 2026-12-06, reviewed (two must-fix: an RSP assert when a mipmapped and a 2-cycle material follow each other, reproduced in ares and fixed; the fog handling in T5a's batch draw), verified in ares; **✔ verified on the console 2026-12-06**: a screen of a class costs the RDP 1.47 ms (cut-out), 1.86 (1-cycle), 2.44 (blended), 2.60 (2-cycle) or 3.19 ms (translucent in the fog); the first sitting found the material blocks 25 to 30 µs dearer per material change (changes between the two RSP overlays), fixed: a plain material's block is word for word what it was ([BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · X1, M1 and H1") |
| X1 · Texture formats and palettes | nine of the RDP's ten texel formats (all but YUV16) through the texture slots, the TMEM owner and every CPU-path drawer; palette operations on CI4 and CI8 textures (swap, cycle on the effect clock, tint, one entry), written in place for a sprite Tiny3D draws; flipbooks on mesh materials; Bench = Formats ([TEXTURES.md](TEXTURES.md#formats)) | ✔ verified on the console 2026-12-06 (reviewed first: no must-fix, the pinned code byte for byte its base's; the first sitting found a static billboard 8 µs dearer, two cold queries moved onto the mesh phase's cache lines, made inline): a format costs its upload once a frame, a written CI4 palette 9 to 20 µs, a CI8 one of 256 entries 64 to 73 µs ([BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · X1, M1 and H1") |
| H1 · Terrain height and collision | height fields made in Blender (`tools/blender_heightfield.py` → `rom:/terrain/*.hf`): height, normal and ray queries, a collider kind physics bodies rest on and the camera keeps out of, posts and boxes standing on it; the walker; the valley walks on one; `examples/terrain`, Bench = Terrain ([TERRAIN.md](TERRAIN.md)) | ✔ verified on the console 2026-12-06 (reviewed first: two must-fix, fixed): a height 2.9 µs, a sample 4.0, a walker's step 78 to 81 µs, the valley's scripted walk on the field ending where it does in ares, to the last digit ([BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · X1, M1 and H1") |
| T5a · Many and large models | scenery (one model culled by part, level-of-detail twins by object with hysteresis: `model_scenery.h`), instance tables (models and LOD chains of models, culled, grouped by model, static matrices, one ring call: `model_instances.h`), the Tiny3D path's per-object code pinned (the model block, [HARDWARE.md](HARDWARE.md#cpu-caches-and-code-placement)) | the model block ✔ verified on the console 2026-12-05; scenery and instance tables ✔ verified on the console 2026-12-06 (reviewed first: one must-fix, fixed): the valley through the scenery with its eleven views and costs unchanged, the example's table checks at 0 bytes, a static instance about 12 µs ([BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · T5a and L1") |
| T5b · Shadows and colliders from models | blobs from a model's box and projected shadows of a proxy mesh through the CPU path's shadow pass (`model_shadow.h`; a model object's `SceneObject.mesh` is its proxy), shadows on other ground (`render/shadow_ground.h`: a blob in a height field's slope, a projection on the level of the ground under its caster), colliders from a model's parts (`model_collider.h`: by index, whole or name prefix), parts never drawn (`model_parts.h`: `col_...`); the example's gate, ramp and ball ([MODELS.md](MODELS.md#15-shadows-of-models) sections 15 to 17) | built and reviewed 2026-12-06 (no must-fix; the review's fix round: object colliders never static, handles always set, a table built before `model_hide_parts()` logged as stale, zero-size and non-finite casters refused, checks that require the draws); hot-neutral, the `T3D=0` demo's image unchanged; **✔ verified on the console 2026-12-06**: the example's tour with every self-check `ok=1`, a grounded blob 76 µs with its caster, a projected proxy 11 µs per drawn shadow triangle, the default demo's benchmark and the valley unchanged ([BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · T5b") |
| V1 · The valley is the default | The demo builds with Tiny3D unless `make T3D=0` (`GAME_T3D_DEFAULT := 1` in its `game.mk`; the build without it is `-plain`), boots into the valley and comes back to it after a benchmark; the tour visits it (a picture, a Reset Soak); CI builds both demos in both variants | built 2026-12-06 (the `T3D=0` ROMs the old default's code byte for byte, the default the old `T3D=1` build but for four instructions in three functions: the home scene); **✔ verified on the console 2026-12-06**: the `T3D=0` build repeats its anchor within ±0.2 % in 52 steps, the default's CPU path 0 to +3.1 % (Bench = All) and +1.1 to +3.9 % (UI) over it with 0 regressions, the valley's views and switch soak as before, `TOUR,21,end` ([BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · V1") |
| E0–E3 · Showcase 2 | A large environment at 60 FPS: concept and budget sheet (approved by the owner before modelling), grey-box, art, the last art pass, exit | E0 approved by the owner 2026-12-05 ([SHOWCASE2.md](SHOWCASE2.md)); E1, the grey-box, the art and the valley as a scene of the demo on the model API, measured on the console 2026-12-05 ([BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · E1", "Phase 4 · T4"); E2, the last art pass (fog, the panorama, flames, fireflies, shadows, the roof's underside, Valley Light = Sun, a re-bake), **✔ verified on the console 2026-12-06**: thirteen views at 60 FPS, the overlook 12.27 ms of RSP span against 13.3, the tour's heap peak 1,264,024 bytes of 1,572,864 (1,536 KB) ([BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · E2"); E3, the exit, in progress |

## What the spike proved

All on the Analogue 3D (3Dos 1.7.0, Unleashed+), with Tiny3D `main` at `2f509c4` (v1.0.0) and libdragon at the engine's pin, both unpatched:

- **It builds and links as it is**, and its headers compile in the engine's `gnu17` build with warnings as errors.
- **It draws inside the frame queue.** Ten minutes with music: 36,240 frames, none late or torn, no audio gap, no RSP crash. Ten scene resets leak 0 bytes. The whole sequence runs with 4 MB of RAM.
- **Both paths draw into one frame and agree.** A pillar drawn by each covers the same pixels, with depth within about 1.5 world units at a distance of 450.
- **The CPU cost falls to about an eighth.** 64 pillars: 14.59 ms of CPU a frame on the CPU path, 1.96 ms on Tiny3D, both at 60 FPS.
- **The RDP becomes the limit.** It is busy 8.4 ms for those 64 pillars on either path; 128 pillars need 3 ms of CPU and still drop to 53.5 FPS. RDP anti-aliasing adds half again.
- **A model from Blender works**: a lantern with two Fast64 materials, exported as `.glb`, converted by Tiny3D's `gltf_to_t3d` unchanged.

Answered since by T2: the RSP needs about 2.3 ms for 32 sun-lit pillars (1,024 triangles), four point lights double that, and a frame's cost beside the CPU is the RSP's time before the RDP gets its first command plus the RDP's busy time. By T4, in ares: the same fog fraction at the same depth on both paths, and Tiny3D's point-light falloff fitted to the CPU path's ([MODELS.md](MODELS.md) sections 6 and 7); the console's pictures read the same (2026-12-05). Not measured yet: the two paths at full light side by side, and behaviour at the near plane.

## How the two paths share a frame

These are the rules the spike established. The module `src/model/` implements them (T1), and its model API (T4) applies them to models.

| Rule | Why |
|---|---|
| **Frame order:** sky → Z clear → the Tiny3D pass → the CPU path → colour grade → HUD | One Z-buffer for both; the sky, particles, sprites and text stay on the engine's own renderer |
| **Tiny3D starts outside a recorded frame** (`model_start()` in a scene's `on_init`) and is never shut down while the game runs | Starting it registers an RSP overlay, which libdragon refuses while the engine records a frame; stopping it would pull the overlay from under frames still queued |
| **Geometry is recorded into blocks when it loads and only replayed in draw code** | Recording a block is also refused while a frame records; replaying one is allowed and costs 16 bytes of queue per object |
| **A matrix that changes per frame comes from a ring** (`model_frame_matrix()`), `ENGINE_FB_COUNT` frames deep | Tiny3D reads a matrix when the RSP runs the draw, up to two frames after the CPU wrote it. With one slot per object the console drew 119 of 119 frames with another frame's matrix; a ring of the framebuffer count is clean |
| **A pass sets the whole RDP mode at its start and ends with `tmem_invalidate()`** (`model_pass_begin()` / `model_pass_end()`) | Tiny3D loads its own textures; without telling the engine's texture-memory owner, the next CPU-path texture that looks resident shows Tiny3D's texels (seen in the spike) |
| **The camera's matrices are copied, not rebuilt**, and depth is scaled to the camera's near and far planes | That is what makes the two paths agree to the pixel |
| **A model's textures load when the model loads, and its memory is freed after the frames in flight** (`engine_call_after_rdp()`) | Tiny3D would otherwise read a file at the first draw and free memory the RSP still reads |
| **Few passes per frame: group objects by path** | Each pass costs a mode set and empties the texture-memory owner's knowledge |

## How it is built

Since T1:

- **The dependency** is the git submodule `external/tiny3d`, pinned by commit. `tools/t3d_build.sh` builds it in the libdragon container with Tiny3D's own Makefiles and installs nothing, so the container stays as every other build expects it.
- **The switch** is `T3D=1` / `T3D=0` on make's command line for any game, or in a game's `game.mk` `GAME_T3D := 1` (a game that draws with it in every build) or `GAME_T3D_DEFAULT := 1` (on unless `T3D=0`: the demo since V1, 2026-12-06). A build switched away from the game's default gets its own build folder and ROM name (`-t3d` on, `-plain` off: `engine-debug-plain.z64` is the demo without Tiny3D), so a twin can sit beside it. Only with Tiny3D on are `src/model/` and Tiny3D compiled and linked; `examples/minimal` builds without them.
- **Placement.** The engine pins its render code and data to fixed cache positions, and a library linked in the middle would move everything behind it. Tiny3D and the module are therefore linked last in every section. A build that switches Tiny3D on and never calls it is byte-identical to its twin. With the module linked, the pinned code and data and the hot map are unchanged and the only code that moves is a group of cold maths-library functions (`tools/layout_twin.py` checks it in CI); on the console that build benchmarks within ±0.2 % of its twin.
- **Cost of using it:** 32 KB of static RAM and 16 KB of ROM in the demo, 26.1 KB of heap for a scene that draws with it (its matrix ring and camera matrices, freed when the scene ends) and 1 KB for the run. Tiny3D's particle program is linked only if a game calls it.
- **The example** `examples/t3d` is one scene with the engine floor, a CPU-path pillar, a Tiny3D shape built in C and two models from Blender drawn through the model API (a lantern, and a water pane with a translucent, scrolling part); the guides quote it, and CI checks that the quotes are the file's code.

## How the module works inside

For the maintainer who changes `src/model/` or moves the Tiny3D pin. Every fact here is read from the code (the T4 tree, and the files T5a, L1 and T5b added); the API as a game sees it is [MODELS.md](MODELS.md) and [RENDER_PATHS.md](RENDER_PATHS.md#the-modules-api-srcmodelmodelh).

### The files

| File | What it holds |
|---|---|
| `model.h` | the API, the `#ifndef` limits and their static asserts, `Model`, `ModelStats`, `MODEL_OBJECT` |
| `model_t3d.h` | the one engine file that includes Tiny3D's headers; static asserts that `T3DMat4` has `mat4_t`'s layout and `T3DMat4FP` is 64 bytes and 16-aligned; `MODEL_T3DM_VERSION` (0x04, Tiny3D's private `T3DM_VERSION`) |
| `model_calc.h` | the pure arithmetic, header-only: the pass options, boxes, the point-light falloff, the scroll's offsets, the file header check (host test `tests/host/test_model_calc.c`) |
| `model_ring.c` / `.h` | the matrix ring's arithmetic, pure (host test `tests/host/test_model_ring.c`); not included by `model.h`, so a game does not see it |
| `model_internal.h` | what the module's `.c` files share: the open pass's state (`ModelPassState`), `model_frame_sync()`, `model_refuse()` and its reasons, `model_draw_batch()` |
| `model.c` | Tiny3D's start, the ring and the camera's matrices, frames, the pass with its camera, light and fog bridges, the statistics, the refusal log |
| `model_file.c` | models: load, free, draw, parts and materials, the scroll; the matrix builders; `batch_material_extra()`, a batch's cold material step (beside `draw_parts()`, whose copy of `model_scroll_offset()` it shares) |
| `model_batch.c` | `model_draw_batch()`, many copies of one model in one draw (T5a; placed: a file of its own, linked only with the instance tables) |
| `model_object.c` | scene objects that draw a model, and their batch |
| `model_light.c` / `.h` | a light per object (L1): `model_light_set()` puts a light probe sample's ambient and directional key in place of the pass's ambient and sun before an object's draw (three of Tiny3D's light commands), `model_light_reset()` gives the pass its own light back after the last (marked `MODEL_HOT`: a game's draw loop calls it per object) |
| `model_hot.h` | `MODEL_HOT` / `MODEL_HOT_LOOP`: the marks of the per-object code placed as one block; `MODEL_HOT_SELECT` / `_LOOP`: the same for loops that only choose what is drawn (T5a) |
| `model_select.c` / `.h` | the selection arithmetic, pure (host test `tests/host/test_model_select.c`): level names and switches with hysteresis, the scenery's table, the instance table's slots and the plan of a frame's order and shortfall (T5a); not included by `model.h` |
| `model_scenery_pick.c`, `model_instances_pick.c` | the placed per-frame loops of that arithmetic, pure and host-tested too: the scenery's choice; the instances' choice and placement. Files of their own: the marked code of one file is one section, linked whole or not at all, so a game links only the loops it uses (T5a) |
| `model_scenery.c` / `.h` | the scenery: a large model's table built from its parts, its placement matrix, the draws (T5a) |
| `model_instances.c` / `.h` | LOD chains of models and instance tables: the table's block, matrices built at a set, the placement into the ring or the static matrices, the draws (T5a) |
| `model_shadow.c` / `.h` | shadows of models (T5b): `model_shadow_caster()` (a model's box under its float matrix to a CPU-path `ShadowCaster`), `model_shadow_box()` (a box mesh as a proxy); nothing here draws: the shadow pass is `render/shadow.c`'s (pinned) and `render/shadow_ground.c`'s (cold) |
| `model_collider.c` / `.h` | colliders from a model's parts (T5b): boxes or spheres in a `CollisionWorld`, an object's collider (never static) |
| `model_parts.c` / `.h` | parts never drawn (T5b): `model_hide_parts()` moves them behind `ModelData.part_count` with `model_shapes.h`'s partition and counts the generation up. **It relies on every draw walking `part_count`** (`draw_parts()`, `model_draw_batch()`, `model_set_material()`, `model_draw_outline()`, the tables through `Model.parts`): a module function that walks Tiny3D's object list itself would draw hidden parts |
| `model_shapes.h` | the pure arithmetic of T5b, header-only: name prefixes, the parts' partition, footprints (finite by their bits), the collider a box becomes (host test `tests/host/test_model_shapes.c`) |

### What lives for the run, and what for a scene

| Allocation | Size | Made | Freed |
|---|---|---|---|
| Tiny3D itself (`t3d_init()`), its matrix stack | `MODEL_MATRIX_STACK` × 64 B | at the module's first call outside a recorded frame (`start()` in `model.c`) | never: `t3d_destroy()` would unregister the RSP overlay that queued frames call |
| The viewport struct | `sizeof(T3DViewport)` (464 B, measured in ares in T1: [RENDER_PATHS.md](RENDER_PATHS.md#1-the-two-paths-in-one-table), "Heap") | with the first ring, `memalign(16)`, zeroed; on the heap rather than static, so that a game that links the module keeps its `.bss` where it was (the heap's colour pad follows `.bss`) | never: Tiny3D keeps a pointer to the viewport it last attached and reads it in `t3d_light_*()` |
| The scene's matrix ring | `MODEL_RING_DEPTH` × `MODEL_FRAME_MATRICES` × 64 B, uncached (24,576 B) | `start()`, from `model_start()`, `model_load()`, `model_pass_begin*()` or `model_frame_matrix*()` | `model_release()`, through `engine_call_after_rdp()` |
| The camera's buffered matrices | 2 × `MODEL_RING_DEPTH` × `MODEL_PASSES_PER_FRAME` × 64 B, uncached (1,536 B): `t3d_viewport_create_buffered()` | with the ring | with the ring; `model_release()` clears the viewport's `_matFP`, `_bufferCount` and `_bufferIdx` by hand, because `t3d_viewport_destroy()` would free at once |

If either allocation fails, both go back at once (nothing has reached the RSP), the refusal is logged once, and the next try is no sooner than the next frame (`heap_failed` with the frame's identity).

### Frames

The module tells frames apart by two values it reads through the engine's inline readers (`frame_queue.h`, `engine.h`): the frames the engine had handed to the RSP when this one began (`engine_frame_serial_inline()`, less one while the frame records, so that a frame's update and its draw agree) and its framebuffer (`engine_framebuffer_inline()`). A function call would link engine functions into a game that never calls them and move every function after them ([RENDER_PATHS.md](RENDER_PATHS.md#8-limits-costs-troubleshooting)).

Every drawing call starts with `model_frame_sync()`. At the first call of a new frame it moves the counts of the frame that ended to the `_last` fields, forgets the frame's last pass options, and turns the ring to its next segment (`model_ring_frame()`). A pass still open from the frame before is closed there: counted in `unended`, logged once, and the TMEM owner reset.

The ring (`model_ring.c`) gives each frame a segment of `MODEL_FRAME_MATRICES` slots, the segments in turn, so a slot comes back `MODEL_RING_DEPTH` frames later; `model_ring_take_n()` hands out consecutive slots, `model_ring_begin_pass()` counts the frame's passes against `MODEL_PASSES_PER_FRAME`. Why the depth is `ENGINE_FB_COUNT`: [RENDER_PATHS.md](RENDER_PATHS.md#per-frame-matrices-the-ring).

### What a pass sets

`model_pass_begin_ex()`, in this order:

1. `model_start()` and `model_frame_sync()`; an open pass of this frame is ended (logged once); the pass is counted on the ring, and refused past `MODEL_PASSES_PER_FRAME`.
2. The RDP mode, whole, in one `rdpq_mode_begin()` … `rdpq_mode_end()`: standard (1-cycle), Z read and write, perspective correction, bilinear filtering, the SHADE combiner; anti-aliasing and dithering only when the options ask (the defaults add no command); the fog blender `RDPQ_FOG_STANDARD` when the pass is fogged. Then the fog colour.
3. The camera: when the camera's projection or view differs from what the viewport last derived, the projection is copied into `vp->matProj`, depth is scaled to the camera's near and far planes (`t3d_viewport_set_w_normalize()`), and `t3d_viewport_set_view_matrix()` derives the view-projection and the frustum from the pair. Never `t3d_viewport_set_projection_matrix()`: on a fresh viewport it divides 0 by 0 ([TINY3D_FINDINGS.md](TINY3D_FINDINGS.md), R1). Then `t3d_viewport_attach()`, which sets the scissor to the viewport (the whole screen), sends the screen's size, and writes the camera's two matrices into the viewport's next buffered pair.
4. The lights (`set_lights()`): unlit (`NULL`) is a white ambient and no light (Tiny3D reads `T3D_FLAG_NO_LIGHT` nowhere: R4); lit is the ambient, the sun as light 0 (left out when its direction is shorter than 10⁻³), then the scene's active point lights with a radius, through `model_point_size()` and `model_point_color_scale()`, at most 7 lights in all. Colours are 8 bits per channel, clamped (`rgba8()`).
5. Tiny3D's fog on or off, and its range (at least one unit, the CPU path's smallest).
6. Tiny3D's draw flags: shaded, depth, the cull option. The options and whether the light was `NULL` are kept for the frame's model objects.

`model_pass_end()` sends Tiny3D's triangle sync and calls `tmem_invalidate()`. Nothing else is restored: the CPU path sets its own mode at every draw.

### What `model_load()` does

1. Refuses while a frame records, before touching the `Model`. Frees what the `Model` held. `model_start()`.
2. Checks the file: `stat()` for its existence and size, then its first four bytes (`T3M` and `MODEL_T3DM_VERSION`) with `fopen()`, because Tiny3D's loader asserts on a missing file or another version (R6).
3. `t3d_model_load()`: the file in the heap (Tiny3D asserts when it cannot allocate it).
4. Walks the chunks: counts the parts (object chunks) and materials; refuses a material whose texture (A or B; not a texture reference) the ROM does not hold, a skeleton or animation chunk, more than `MODEL_MAX_MATERIALS` materials. Then one allocation for the part table: a 16-byte header, 20 bytes per material, 12 per part. On any refusal the file is freed at once and the reason logged once (`log_load()`, the first file of each reason).
5. **A block per material** (`record_material()`): a `T3DModelState` made to differ from the material in every value `t3d_model_draw_material()` compares (vertex effect, render flags, combiner, other modes, blend mode, prim, env and blend colours), so the block holds the material's whole state and draws right after any other material. Its fog mode is set equal to the material's, so the material's fog switch is never applied: the pass decides. A translucent material (blend mode not 0) gets `rdpq_mode_zbuf(true, false)` at the end of its block (R3). Recording a material loads its textures into Tiny3D's texture cache (reference-counted, keyed by the path's hash): Tiny3D loads a texture at a material's first draw, which cannot happen while a frame records ([MODELS.md](MODELS.md#3-loading-and-freeing)). The module notes per material whether it is translucent, whether its triangles carry no shade, and whether it sets a vertex effect.
6. **A block per part**: `t3d_model_draw_object()` recorded, and kept also as the object's `userBlock`, which `t3d_model_free()` frees.
7. Fills the `Model`: counts, the model's box, the distinct textures (by hash), triangles and the vertices of the parts' loads.

`model_free()` hands the `ModelData` to `engine_call_after_rdp()` in one call; `free_data()` then frees the material blocks, calls `t3d_model_free()` (the part blocks, the texture references, the file) and frees the table.

### How a draw runs a list of parts

`draw_parts()` serves `model_draw()`, `model_draw_translucent()`, `model_draw_part()` and `model_draw_part_list()`:

1. `model_frame_sync()`; nothing for an empty model or a `NULL` matrix; outside a pass a refusal (logged once).
2. `t3d_matrix_push(matrix)`, `rdpq_mode_push()`.
3. For each part (every part of the kind asked for, or the list's entries in order, indices out of range skipped): when its material differs from the last one run in this call, the material's block; for a material that needs more (`ModelMat.extra`: a scroll, or in a fogged pass a material without shade or one drawn without fog, M1) the cold `batch_material_extra()` instead, shared with the batch draw: the pass's fog back after a material drawn without fog (the mode popped and pushed, Tiny3D's fog on), the block, the draw flags with shading added for a material without shade (the fog blender reads the shade alpha), `T3D_VERTEX_FX_UV_OFFSET` with `model_scroll_offset()` of `material_fx_time()` per axis for a scrolled material. Then the part's block, and its triangles and vertices counted. A part without a material keeps the material state before it.
4. `rdpq_mode_pop()`, the pass's draw flags again, the vertex effect back to none when a scroll or a material set one, `t3d_matrix_pop(1)`, one draw counted.

The mode pop restores the RDP mode and combiner the pass set; the prim, env, blend and fog colours and the tiles are not on libdragon's mode stack and stay as the last material left them. A translucent material's Z-write switch also lasts until the pop: in one list, an opaque part after a translucent one draws without Z writes.

### Scenery and instance tables (T5a)

Both keep a table of the module's in one block (the heap, or memory of the game's), choose per frame through `model_select.c`, and draw through the model's blocks. The pure choice never calls Tiny3D; the drawing never decides.

- **A scenery** (`model_scenery_build()`) reads each part's name, box, material, triangles and kind from the loaded model into a temporary array, and `model_scenery_plan()` orders them (opaque by material, then translucent), groups them into objects by their name's base (`<base>_lod<k>`), and gives each object with a level 0 and a level 1 its point (the centre of the box around its level-0 parts) and its squared switch points with the hysteresis (`ModelLodBands`, from a `ModelLodRule` or the default ratio). Per frame `model_scenery_pick()` chooses every object's level (`model_lod_choose()`), then lists every part at its object's level that `camera_sphere_visible()` keeps; the translucent ones are ordered back to front in cold code (`model_scenery_far_first()`); `model_scenery_draw()` hands the list to `model_draw_part_list()` with the scenery's own matrix (`model_matrix_alloc()`, written once from the placement).
- **An instance table** keeps per instance a 96-byte slot: its matrix in Tiny3D's fixed point (built by `model_instances_set()`: `mat4_from_srt()` or a scale-and-translation without sines, then `t3d_mat4_to_fixed_3x4()`), its world sphere, 1 / radius² for the size-relative levels, its kind, flags, level and hold. Per frame `model_instances_pick()` culls, chooses levels and counts each kind-and-level group and the instances that need a ring slot; **one** `model_frame_matrices(n)` takes those slots (as many as the frame has left); the cold `model_instances_plan()` leaves out the moving instances the ring cannot hold and turns the counts into group starts (a counting sort's prefix sums) and runs; `model_instances_place()` puts each instance at its group's next place with its matrix (a static one's own, or a ring slot with 64 bytes copied in); `instances_draw_runs()` calls `model_draw_batch()` once per group: each material's block once, then per part every copy's `t3d_matrix_set(m, true)` and the part's block, inside one `t3d_matrix_push_pos(1)` ... `t3d_matrix_pop(1)` and one mode push and pop.
- **Static matrices** live in one uncached block of `capacity` × 64 bytes, allocated at the first static instance and freed through `engine_call_after_rdp()`. A static matrix a frame has read (`MODEL_SLOT_USED`) is never rewritten in place: a moved static instance draws from the ring for `MODEL_RING_DEPTH` frames (`hold`, counted down by the first choice of each frame), then its matrix is marked stale and rewritten at its next draw, when no queued frame can still read the old one: the ring's own argument. A slot freed and taken again keeps `MODEL_SLOT_USED`.
- **A frame without enough ring slots** for the table's moving instances takes the slots it has left (`model_stats().matrices` against `MODEL_FRAME_MATRICES`, so the ring's all-or-nothing call never fails); the plan leaves out the moving instances past them in table order and takes them out of their groups' counts before the starts are summed, so the rest keep their groups, no place is empty, and a group's materials are still set once (`stats.dropped`; the table's log line once; host test `test_shortfall`, the example tour's `T3D_SHORT` row). The ring is then full for the rest of the frame: model draws after the table are refused (the ring's own refusal).
- **A change between the choice and the draw** (an add, set, show, remove, kind or `reset_levels`) clears `ModelInstanceTable.chosen`, so the draw chooses again; a second choice in one frame does not count the holds down again (`new_frame`). The placement and both draws index only slots that `model_instances_drawable()` accepts (in use, shown, in range, a kind and a level the table has): a stale choice leaves a place empty (`NULL`, which the batch skips), never another frame's matrix or an index out of range (host test `test_changed_between`).
- **The placed code** (`MODEL_HOT`, `MODEL_HOT_LOOP`; the choosing loops `model_lod_choose()`, `model_scenery_pick()` and `model_instances_pick()` take `MODEL_HOT_SELECT` / `_LOOP` and lie on the colours of the block's fixed part, [HARDWARE.md](HARDWARE.md#cpu-caches-and-code-placement)): `model_lod_choose()` (in `model_select.c`), `model_scenery_pick()`, `model_instances_pick()`, `model_instances_place()`, `instances_draw_runs()`, `model_draw_batch()`, 2,552 bytes at −Os in the debug build with all of them linked (the demo with `T3D_KEEP=1`, Bench = T3D); a game links only the files it calls: the demo with Tiny3D (the valley's scenery) 668 bytes, the Tiny3D example's debug build (instance tables) 2,080 (`hot_map.py`'s `N` rows). What they call per object or part: each other, `camera_sphere_visible()` (the engine's hot block), `t3d_matrix_set()`, `rspq_block_run()`; per group or batch also `t3d_matrix_push_pos()` / `_pop()`, `rdpq_mode_push()` / `_pop()`, `t3d_state_set_drawflags()` and `t3d_state_set_vertex_fx()`; for a scrolling or unshaded material, once per batch, the cold `batch_material_extra()`. Loops in the marked code are written so that GCC makes no `memset()` or `memcpy()` of them (a matrix copy is eight 64-bit stores; the group counts are zeroed by the cold caller); arguments are at most four (the o64 ABI passes no more in registers). The translucent path (`model_select_far_first()`, the per-instance translucent draw) is not placed. The block itself and its checker are the orchestrator's (`src/engine/tail.ld`, `tools/hot_text.py`).

### Scene objects

`model_draw_objects()` counts the scene's visible model objects with opaque parts, takes that many consecutive ring slots in one call (none drawn when too few are left), writes each object's matrix (`model_matrix_st()` when it is not turned, else `model_matrix_srt()`), draws its opaque parts, and remembers the batch (the object array, its count, the frame). `model_object_draw()`, the engine's call per object, does nothing for an object the batch drew that has no translucent parts; otherwise it draws in the pass a caller left open or in a pass of its own with the frame's last options and unlit setting, a slot of its own, the whole model when the batch did not draw it, and its translucent parts.

### Refusals

`model_refuse(why)` (`model.c`) counts each refusal in `ModelStats.refused` (passes left open in `unended`; the hint that an object was drawn in a pass of its own in neither) and logs each reason once. `model_load()`'s reasons about the file are logged once each by `log_load()` and not counted. `model_set_scroll()` logs every refusal.

### Why linked last, and why `-Os`

- **Linked last.** The engine pins its render path's code and data to fixed cache positions. Tiny3D's 14 KB of RSP programs and data placed among the engine's objects would move every symbol behind them. `src/engine/tail.ld` (inserted by `engine_ld.awk`) takes Tiny3D's archive, the module's archive and the RSP span's objects out of `n64.ld`'s generic patterns and places them last in each output section; read-only data goes to an output section of its own (`.engine_tail_rodata`), because the linker would merge Tiny3D's strings into the first input section of `.rodata`. What still moves are libm members taken in another order, all cold; `tools/layout_twin.py` lists them (CI, debug and release). The file's own comment has the detail.
- **Archives.** The module's objects are packed into `<build>/model/libmodel.a` and Tiny3D's into `build/t3d/libt3d.a` (repacked by `tools/t3d_build.sh`: Tiny3D's own Makefile makes one relocatable object). An archive member is linked only when something calls into it, so a game with Tiny3D on that never calls the module is its twin's image byte for byte (CI: `layout_twin.py --identical` on the minimal game).
- **`-Os`.** The Makefile's rule `$(BUILD_DIR)/model/%.o: CFLAGS += $(T3D_CFLAGS) -Os` (it comes after `n64.mk`'s `-O2` and wins; every other flag stays): the module is cold code, a few calls per pass and model, and size keeps it inside the static-RAM budget, about 9 KB of code against 12 KB at `-O2` (T4's linker output, [MODELS.md](MODELS.md#19-costs)). Its functions lose the 32-byte alignment libdragon's backtrace uses as a last hint for a leaf function without symbols; debug builds have the symbol table.

### The boundary

- **Rule 5** of `tools/check_boundary.sh`: Tiny3D's headers (`<t3d/...>`) are included in the engine only by `src/model/model_t3d.h`. The Makefile puts `external/tiny3d/src` on the include path of `src/model/` and of the game's own files only.
- **Rule 6:** outside `src/model/`, an engine file names the module (its headers, `model_*`, `MODEL_*`, `Model*`) only where `ENGINE_T3D` is tested true: `#if ENGINE_T3D` (or `== 1`, `!= 0`, `&&` with other terms), or the `#else` of `#if !ENGINE_T3D`. Never `#ifdef ENGINE_T3D`: the Makefile defines it in every build, 0 or 1.
- **No engine function only the module calls.** Every engine function the module calls must be one a game without the module links anyway, or the twins differ (`tools/layout_twin.py` shows it); the engine's frame state is read through inline readers over exported state.
- **`T3D_KEEP_SYMBOLS`** in the Makefile names every public function of the module's seven public headers, `model.h`, `model_light.h`, `model_scenery.h`, `model_instances.h`, `model_shadow.h`, `model_collider.h` and `model_parts.h` (`MODEL_API_HEADERS` in `tools/ci_build.sh`; one line: CI reads it with `sed`): `make T3D_KEEP=1` (the demo; `T3D=1 T3D_KEEP=1` for a game whose default is off) keeps them as roots of the link, the twin that `tools/layout_twin.py` and the console compare with the build without Tiny3D (`T3D=0`). CI fails when the list and the functions those headers declare differ: a new public function goes into both.

### Changing the module

- A new public function: declare it in `model.h` (or another of the public headers `MODEL_API_HEADERS` lists; a new public header is added to that list) with what a caller must know (when it may be called, inside or outside a pass, what it returns when it fails, its cost), add it to `T3D_KEEP_SYMBOLS`, document it in [MODELS.md](MODELS.md), and check the layout twins in CI.
- New pure arithmetic goes into `model_calc.h` (or `model_ring.c`) with a host test, so that it is tested without the console.
- A new limit: an `#ifndef` define in `model.h` with a static assert of its range, a row in [CONFIG.md](CONFIG.md#the-tiny3d-module-srcmodelmodelh-builds-with-tiny3d-on) and in [RENDER_PATHS.md](RENDER_PATHS.md#limits-and-options).
- A new refusal: a `MODEL_WHY_*` reason in `model_internal.h` and its line in `model_refuse()`; it is then counted and logged once.
- Tiny3D state the pass does not set today (lighting mode, cull inversion, alpha-to-tile, depth offset, exposure, the segment table) stays as a game's own block leaves it ([RENDER_PATHS.md](RENDER_PATHS.md#8-limits-costs-troubleshooting)): a module change that sets one sets it in every pass.

## After moving the Tiny3D pin

A new Tiny3D commit is taken between waves, never inside a stage ([RENDER_PATHS.md](RENDER_PATHS.md#4-switching-tiny3d-on)). After `git -C external/tiny3d checkout <commit>` on `main`, go through this list, then through [TINY3D_FINDINGS.md](TINY3D_FINDINGS.md#after-a-tiny3d-upgrade) (each finding against the new source).

**Rebuild**

| Check | How |
|---|---|
| Tiny3D's library and importer from clean | `tools/t3d_build.sh clean`, then `tools/t3d_build.sh all` in the container; the Makefile then rebuilds `build/t3d/libt3d.a` when Tiny3D's sources are newer, and every `.t3dm` when the importer changes |
| Every build with Tiny3D, warnings failing | `tools/ci_build.sh`: the demo's default (debug and release), `VALLEY=1`, `T3D_KEEP=1` (debug and release), the Tiny3D example (both), Bench = T3D. Tiny3D's headers use C23 `[[deprecated]]` on some viewport fields: if the module touches a field newly deprecated, the build warns and fails |
| The layout | the layout twins in CI (`tools/layout_twin.py`, each against the demo built with `T3D=0`: no pinned code or data moved, no anchor; the libm members' report as before); the minimal game's `T3D=1` build still identical to its plain build; the static-RAM budget of the demo with Tiny3D linked (`tools/rom_budget.py`, 1,024 KB); `src/engine/tail.ld`'s patterns (`*libt3d.a:*`) still match the archive's members |
| Tiny3D's tree stays clean after a build | CI's last check (`git -C external/tiny3d status --porcelain`) |

**Re-read in Tiny3D's source** (what the module depends on)

| Module code | Tiny3D's part to compare |
|---|---|
| `MODEL_T3DM_VERSION` (`model_t3d.h`) | `T3DM_VERSION` in `t3dmodel.c`; when it changes, every model is rebuilt by the new importer and the constant follows |
| `record_material()` (`model_file.c`) | `T3DModelState`'s fields and the comparisons in `t3d_model_draw_material()`: a field added there must be made to differ too, or a material block drawn after another material leaves that state as the other one set it |
| `model_load()`, `draw_parts()`, the part queries | `T3DModel` (`chunkCount`, `chunkOffsets`, the chunk types, `aabbMin` / `aabbMax`), `T3DObject` (`name`, `aabbMin` / `aabbMax`, `triCount`, `numParts`, `parts[].vertLoadCount`, `material`, `userBlock`), `T3DMaterial` (`textureA` / `textureB` with `texPath`, `texReference`, `textureHash`, `texWidth`, `texHeight` and the axes' `clamp`, `mirror`, `shift`; `blendMode`, `renderFlags`, `vertexFxFunc`, `colorCombiner`, `otherModeValue`, the colours, `fogMode`, `name`); that `t3d_model_free()` still frees each object's `userBlock` and the textures it loaded |
| The camera bridge (`model.c`) | `T3DViewport`'s `matProj`, `matCamera`, `_matFP`, `_bufferCount`, `_bufferIdx`; `t3d_viewport_create_buffered()`, `t3d_viewport_set_w_normalize()`, `t3d_viewport_set_view_matrix()`, `t3d_viewport_attach()`; R1 |
| The light and fog bridges | `t3d_light_set_ambient()`, `_directional()`, `_point()` and `_count()` (the 7-light limit, the point light's clamps, the 8-bit colours), the microcode's point-light falloff (`pointLight` in `rsp_tiny3d.rspl`: if it changed, refit `MODEL_POINT_SIZE_PER_RADIUS`, the host test recomputes it), `t3d_fog_set_enabled()` / `_range()`, `T3D_FLAG_NO_LIGHT` (R4) |
| The scroll | `T3D_VERTEX_FX_UV_OFFSET`, its units (1/32 texel, saturating at 16 bits) and `t3d_state_set_vertex_fx()`; `model_scroll_offset()` and its host test |
| The draw flags and the matrix stack | `T3D_FLAG_SHADED`, `T3D_FLAG_DEPTH`, `T3D_FLAG_CULL_BACK` / `_FRONT`; `t3d_init()`'s `matrixStackSize`; `t3d_matrix_push()` / `_pop()` |
| `T3D_VERTEX_CACHE_SIZE` (70) | `tools/model_check.py`'s `T3D_VERTEX_LOAD` and the docs that quote 70 |
| The static asserts of `model_t3d.h` | `T3DMat4` against `mat4_t`, `T3DMat4FP`'s size and alignment: the build fails when they change |
| `__rdpq_autosync_use` | R7: Tiny3D and the engine both depend on it ([LIBDRAGON_FINDINGS.md](LIBDRAGON_FINDINGS.md), finding 9) |

**Re-measure**

| What | Where |
|---|---|
| The example's unattended checks: loads and frees, the bridges, the RDP validator with fog and a point light, two Reset Soaks | `make GAME=examples/t3d TOUR=1`, in ares, then on the console (`T3D_EXAMPLE,END`) |
| The valley: its views (thirteen since E2) and the scene-switch soak | `make VALLEY=1` on the console (`VALLEY,END,13`, `VALLEY_SWITCH,END,18,rows=ok`), against the last pin's run in the same sitting ([LARGE_SCENES.md](LARGE_SCENES.md#6-measuring-a-scene-unattended)) |
| The cost table | `make BENCH=1 BENCH_KIND=T3D`, against the last pin's ROM in one sitting ([RENDER_PATHS.md](RENDER_PATHS.md#3-budgeting-a-frame-on-three-clocks)) |
| That linking Tiny3D still leaves the CPU path alone | `BENCH_KIND="ALL AUDIO UI"` built with `T3D=0` and with `T3D_KEEP=1`, the two in one sitting ([BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · T1") |

**Update the docs** that name the pin or quote Tiny3D's source: `CLAUDE.md`, `README.md` (the licence link), [RENDER_PATHS.md](RENDER_PATHS.md#4-switching-tiny3d-on) ("The submodule"), [TINY3D_FINDINGS.md](TINY3D_FINDINGS.md) (the version and every line reference), [ASSET_PIPELINE.md](ASSET_PIPELINE.md), [BLENDER_SETUP.md](BLENDER_SETUP.md), `src/model/model_t3d.h` and `tools/model_check.py` (`git grep 2f509c4` lists them), and [THIRD_PARTY.md](THIRD_PARTY.md) if Tiny3D's licence changed.

## Assets

A model for Tiny3D is authored in Blender with [Fast64](https://github.com/Fast-64/fast64) materials, exported as glTF binary with custom properties, and converted to `.t3dm` by Tiny3D's importer. Since T3 the conversion is part of the build ([ASSET_PIPELINE.md](ASSET_PIPELINE.md); Blender never runs in the build: the `.glb` is the committed source), and `tools/model_check.py` refuses at build time what would crash or misdraw on the console: 23 rules, each with a message that names the Blender setting to change, and a budget file per game. One Blender unit is 64 engine units. Tested with Blender 5.2.2 and Fast64 2.6.1 ([BLENDER_SETUP.md](BLENDER_SETUP.md)). The first three rules came out of the spike's hand-made model:

1. A texture may repeat or mirror only along a side that is a power of two; libdragon asserts at load otherwise (this stopped a console run once).
2. Every tile field of a Fast64 material must be set explicitly: Blender stores only properties that were set, and the importer reads some without defaults.
3. The material's texture format must be the sprite's; left at the default, Fast64's own texture-memory check fails the export.

What the route could not do at T3, and what the model API (T4) made of it: a texture scrolls from code (`model_set_scroll()`, a per-draw offset Tiny3D adds to the coordinates; the importer still does not read Fast64's UV scroll); translucent materials draw without depth writes after everything opaque (`model_draw_translucent()`), sorted back to front within a scenery or an instance table since T5a; baked vertex colours show as authored in an unlit pass (`NULL` as the light); fog is bridged, the same fraction at the same depth as the CPU path. Since then: every Fast64 material class (M1, [MATERIALS.md](MATERIALS.md)), light baked by the engine's tool (L1), shadows from a model's box or a proxy mesh and colliders from its parts (T5b, [MODELS.md](MODELS.md#15-shadows-of-models)). Still not possible: skinned and animated models (Phase 5).

## Limits to plan around

- **Budgets are in RDP time, not triangles.** The second showcase was budgeted in screens of fill per material class before anything was modelled, and in its finished form the RSP span (mostly the RDP's time) is its limit: 12.27 of 13.3 ms in its heaviest view, with 1.71 to 4.87 ms of CPU ([RENDER_PATHS.md](RENDER_PATHS.md#the-worked-example-measured-the-shrine-valley)).
- **Lighting differs.** Tiny3D lights per vertex, diffuse only (an ambient colour and up to seven lights); the CPU path has flat or smooth Blinn-Phong with a specular highlight. Environments lean on baked vertex colour (L1's tool), and a lit pass multiplies a bake by its light.
- **Shadows and collision come from stand-ins, not from Tiny3D geometry**: a model's box or a proxy mesh casts the shadow, its parts' boxes are the colliders, a height field is the ground (T5b, H1). No triangle-mesh collider, and no skeletal animation in this phase.
- **What the phase leaves for later**, each with the rule a game follows until it is built (the layout stage behind the exit, the hold release, animation, a triangle-mesh collider, a texture cache shared by the two paths, a soft blob shadow and more): [RENDER_PATHS.md](RENDER_PATHS.md#what-is-not-built-and-the-rule-until-it-is).
- **The reference numbers are on the Unleashed+ overclock.** With the console's overclock off the same ROM needs 44–65 % more CPU time and about twice the RDP time ([BENCHMARKS.md](BENCHMARKS.md), "Phase 3 · S14"), so a 60 FPS target set here does not carry over to stock timing.
- **Coplanar surfaces from the two paths z-fight**; put a surface on one path.

## How the work is run

Each stage is developed by an agent in its own git worktree against a written brief, reviewed by a second agent that did not write it, integrated as one commit, and accepted only after an unattended chain of ROMs on the Analogue 3D that starts with an anchor of the tree before. A stage's commit carries its docs, its README change and its roadmap row. Through the whole phase the CPU path must stay what it is: the same pinned layout, bit-identical RDP output for plain materials (a golden capture of 24 benchmark steps), and benchmarks within ±1 % in a build that links Tiny3D.

**Next:** the phase's exit (E3: this pass over the documentation, the exit measurement on the console), then Phase 5, which opens with a spike for animation of every kind ([ROADMAP_v2.md](ROADMAP_v2.md) §9). The layout stage for what Phase 4's stages reported (the list in [RENDER_PATHS.md](RENDER_PATHS.md#what-is-not-built-and-the-rule-until-it-is)) is done with the spike's own layout work, so that the pinned blocks are cut once.

## Where things are

| What | Where |
|---|---|
| The plan, the spike's eleven answers, risks | [ROADMAP_v2.md](ROADMAP_v2.md) §8 |
| The spike's measurements and CSVs | [BENCHMARKS.md](BENCHMARKS.md) "Phase 4 · T0"; `docs/benchmarks/2026-12-04-p4-t0-*` |
| The spike's code (`examples/t0spike`, with the Blender export script) | the local branch `stage/t0`; a throwaway, never merged |
| The guide, the example, the module | [RENDER_PATHS.md](RENDER_PATHS.md); `examples/t3d/`; `src/model/` |
| A large scene at 60 FPS: the guide and its worked example | [LARGE_SCENES.md](LARGE_SCENES.md); `src/scenes/valley_scene.c`, `valley_fx.c`, `assets/blender/valley_art.py` |
| The second showcase's record, from the concept to the last art pass | [SHOWCASE2.md](SHOWCASE2.md); [BENCHMARKS.md](BENCHMARKS.md) "Phase 4 · E1", "Phase 4 · E2" |
| What Phase 4 leaves for later, and the rule until then | [RENDER_PATHS.md](RENDER_PATHS.md#what-is-not-built-and-the-rule-until-it-is) |
| How the module works inside; the checklist after moving the Tiny3D pin | [How the module works inside](#how-the-module-works-inside), [After moving the Tiny3D pin](#after-moving-the-tiny3d-pin) |
| T1's measurements | [BENCHMARKS.md](BENCHMARKS.md) "Phase 4 · T1"; `docs/benchmarks/2026-12-05-p4-t1-*` |
| The asset route, the checker's rules, Blender and Fast64 setup | [ASSET_PIPELINE.md](ASSET_PIPELINE.md); [BLENDER_SETUP.md](BLENDER_SETUP.md); `tools/model_check.py`, `tools/blender_model_export.py`, `assets/blender/model_template.py` |
| What libdragon itself does that the integration works around | [LIBDRAGON_FINDINGS.md](LIBDRAGON_FINDINGS.md) |
| What Tiny3D and its importer do that the engine and the asset checker work around | [TINY3D_FINDINGS.md](TINY3D_FINDINGS.md) |

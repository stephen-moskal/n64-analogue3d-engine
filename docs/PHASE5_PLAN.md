# Phase 5 plan: the layout stage, the animation spike, animation and characters

**Status: a proposal, written 2026-12-07 at the start of a development break. Nothing of it is built.** Two things in it are the owner's decisions already ([ROADMAP_v2.md](ROADMAP_v2.md) §9): Phase 5 opens with the layout stage, and all animation is designed together after one spike. The rest is the orchestrator's plan, to be confirmed or changed by the owner when work resumes; the decisions it needs are listed in [section 7](#7-decisions-for-the-owner-when-work-resumes). Where the project stands and how to pick it up: [STATUS.md](STATUS.md).

What Tiny3D can do is stated here from its sources at the engine's pin (`external/tiny3d` at `2f509c4`: `src/t3d/t3dskeleton.h`, `t3danim.h`, `t3danim.c`, `README.md`, `docs/modelOpt.md`), read on 2026-12-07. Nothing of it was built or run for this plan: the spike ([section 5](#5-stage-a0-the-animation-spike)) confirms it on the console, as T0 did for Tiny3D itself.

## 1. What the phase is for

Milestone 2 of the roadmap: **an animated character the player moves through a scene**, and under it an animation system a game developer can use for more than characters. The phase is done when:

- a stick-controlled, skinned and animated character walks the shrine valley's ground at 60 FPS, with a second animated character, particles and shadows in the frame (v1 F17 to F21);
- every kind of animation the engine carries is documented with its cost on the three clocks (CPU, RSP span, RDP) against a 60 FPS and a 30 FPS frame, and has a benchmark or a measuring ROM;
- the tile-grid track for tactics games exists (grid, snapping, path search, tile-to-tile movement);
- the default build passes the layout stage's gate (section 3) at the exit as at its start.

## 2. Where it starts

The facts of the tree at the pause that shape the plan ([BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · E3 exit", "SH2: shadows near and far"; [HARDWARE.md](HARDWARE.md)):

| Fact | Figure | Why it matters to Phase 5 |
|---|---|---|
| Static RAM of the demo's default build | 988 of 1,024 KB, 2,232 bytes of code before the next 16 KB step | animation code and data do not fit without the layout stage reclaiming room or the owner restating the budget |
| The same with `VALLEY_SHADOW` | 1,004 KB, 160 bytes of code and 184 bytes of `.bss` before the next steps | the valley's shadow fixes cannot enter the default build as they are |
| Heap at the valley's tour stop | 1,264,024 of 1,572,864 bytes (the budget, 1,536 KB) | about 300 KB for skeletons, clips and a character's model and textures |
| The frame at the valley's tightest view | 12.27 of 13.3 ms of RSP span (the 80 % rule at 60 FPS) | a skinned character adds matrix and vertex loads on the RSP: 1 ms of room in that view |
| I-cache room in the pinned blocks | mesh phase 608 bytes, model block 1.3 KB, particle phase 176 bytes | per-bone code that must be pinned has to fit, or the blocks are cut again |
| Frames in flight | up to `ENGINE_FB_COUNT` recorded frames; the model module's matrix ring is that deep per object | bone matrices have the same lifetime problem as model matrices |
| The default build's cold paths | billboards +9 to +16 % against the `T3D=0` build, terrain queries, the Start menu up to +4.6 % | the exit finding of Phase 4: the reason the layout stage comes first |
| The asset checker | refuses skins, armatures, animations and shape keys | the rule to lift, with new rules in its place |

What exists already and is reused, not rebuilt: sprite sheets and the `AnimSprite` player (fixed-point time, events on entering a frame: [SPRITE_ANIM.md](SPRITE_ANIM.md)); flipbook materials, texture scroll and palette cycling ([TEXTURES.md](TEXTURES.md), [RENDERING.md](RENDERING.md)); animated point lights (`light_anim`, [LIGHT_ANIM.md](LIGHT_ANIM.md)); the height field and the walker, the ground a character controller stands on ([TERRAIN.md](TERRAIN.md)); actions and players ([INPUT.md](INPUT.md)); models, scenery, instance tables, per-object light from probes, shadows and colliders of models ([MODELS.md](MODELS.md)).

## 3. Stage L: the layout stage (first, alone in its wave)

**Why first.** Phase 4 linked a second render path and its features beside the pinned one. Everything pinned measured the same afterwards; what the linker placed did not. A phase that adds per-bone code to that state would measure placement, not animation.

**Scope**, in order (the list of [RENDER_PATHS.md](RENDER_PATHS.md#what-is-not-built-and-the-rule-until-it-is) with what SH1 and SH2 added):

1. **The billboard path.** `billboard_draw_at` lands on the I-cache lines of `mat4_mul`, `camera_sphere_visible`, `lighting_calculate` and `texture_bind`, which `mesh_draw` calls per billboard (12 to 18 µs a billboard in the default build). Pin its per-object code.
2. **The text and menu path, terrain queries**: the cold per-frame code whose cost moves with the link (+1.1 to +4.6 %).
3. **The Tiny3D path's per-pass code** (a frame of many passes moves ±5 % with the link).
4. **Shadows.** Decide with measurements which of these enter pinned code: the plane as an argument of the pinned projection (projected shadows on slopes); clipping at the eye's plane inside the pinned projection, or SH2's cold clipped path kept as it is (it costs 1.38 times the pinned call only for the casters beside the camera); a projection that fades along its length; `shadow_pass_fade()` off the lines of `mat4_mul()`. Then **the valley's default build gets the clip, the fade and the owner's shadow style** (decision D1).
5. **Textures**: a palette-only reload of a resident texture, RGBA32 with material effects, the palette counter in the pinned stats.
6. **The static RAM budget**: reclaim the pads (the 16 KB step before the model block, the 8 KB steps of the anchored data) or restate the 1,024 KB ceiling (decision D2), leaving named room for Phase 5's code.

**Method** (all of it exists): `tools/hot_map.py` and `hot_text.py` / `hot_data.py`, `build/wt/calls.py <elf> <function>` (a call tree with I-cache colours; compare the two builds' ELFs), `tools/layout_twin.py`, `make LAYOUT_PAD=448` and the per-section pads, `HEAP_PAD`, the golden RDP capture, and a console sitting of **every benchmark kind in both builds** (default and `T3D=0`). It is hot-changing: only the orchestrator edits the layout files, and nothing else is integrated in its wave.

**Acceptance.** Every benchmark kind of the default build within the 5 % gate of the `T3D=0` build of the same tree, shown stable with padded twins; the golden RDP capture 24 of 24; the valley's thirteen views at 60 FPS; static RAM inside the restated budget with the room for Phase 5 named. Its exit build is **the Phase 5 start reference** (until then: `docs/benchmarks/2026-12-06-p4-exit-default-<kind>-bootbench-debug-a3d.csv`).

## 4. Animation: the kinds, and the frameworks that could carry them

The owner's instruction (2026-12-05): every kind of animation the engine might carry is looked at in one spike, so that they are designed together.

### The kinds

| Kind | Example | Today |
|---|---|---|
| Skeletal | a character: a skinned mesh on a skeleton, clips, blending | nothing; the checker refuses it |
| Rigid (transform tracks) | a door, a lift, a turret, a character of unskinned parts, a camera path | objects are moved by game code |
| Vertex | a flag, water, a morph between shapes | nothing (Tiny3D has no shape keys) |
| Material | scroll, flipbook, palette cycle; a colour pulse, a texture swap | scroll, flipbooks and palettes exist; no tracks for colours or swaps |
| Sprite | billboards and particles from sheets | built (Phase 3 S7) |
| Procedural | flicker and orbit of lights; later look-at, foot placement | `light_anim` only |

### The frameworks

**A. Tiny3D's skeletons and animation player, behind the engine's model module** (recommended; what the roadmap assumed since Phase 4).

What it is at the pin:

- **Skinning on the RSP, one bone per vertex** ("up to 3 bones per triangle"): each bone's matrix is loaded and the vertices bound to it transformed by it. A skinned part is split into more vertex loads, one run per bone, so bones cost RSP time in matrix loads and smaller vertex loads. There are no blended weights: a joint needs overlapping geometry or a rigid segment.
- **A skeleton instance** (`T3DSkeleton`): per bone a 96-byte record (position, rotation as a quaternion, scale, a float matrix, a changed flag) and one 64-byte fixed-point matrix per buffer. `t3d_skeleton_create_buffered(model, n)` keeps `n` sets of fixed-point matrices ("should match the frame-buffer count") in uncached memory; `t3d_skeleton_update()` rebuilds the changed bones' matrices on the CPU and moves to the next set; a draw recorded in a block reads the matrices through a segment (`t3d_skeleton_use()`), so one recorded block serves every frame. A 24-bone character with three sets: about 6.9 KB.
- **A clip player** (`T3DAnim`): keyframes of a few bytes each (a time, a channel, then one 16-bit scalar or a quaternion packed into 32 bits), sampled by the importer (60 per second by default), **streamed from the ROM** in two half-buffers (512 bytes by default) with `dma_read_raw_async()`; `t3d_anim_update(dt)` interpolates (nlerp for rotations) into its targets; speed, loop, pause, `t3d_anim_set_time()` (going backwards rewinds the stream and waits for the DMA).
- **Targets need not be bones**: `t3d_anim_attach_pos/_rot/_scale()` bind a channel to any vector or quaternion. The same clips and the same pipeline can therefore drive rigid animation of any object, on either render path.
- **Blending**: a second skeleton cloned without matrices plays the other clip, `t3d_skeleton_blend(result, a, b, factor)` mixes the two poses.
- **The pipeline is the one that exists**: Blender armature and actions → `.glb` → `gltf_to_t3d` → `.t3dm` with skeleton and animation chunks. Tiny3D ships examples (`07_skeleton`, `08_animation`, `09_anim_viewer`).

What it leaves to the engine: events and markers, a state machine, root motion, time that is the same at any frame rate, the lifetime of matrices with frames in flight under the engine's frame queue, budgets and telemetry, and everything the spike's questions name.

**B. Skeletal animation on the CPU path** (the engine's own). The CPU path transforms each face group's vertices once with one matrix, so a matrix per face group gives rigid skinning nearly for free in design, and flat shading, specular and projected shadows come with it. But a drawn triangle costs 9 to 19 µs there: a 400-triangle character is 4 to 8 ms of CPU, one hero at most, and `mesh.c` has 608 bytes of I-cache room. Not a framework for characters. What is worth taking from it: **a transform hierarchy over scene objects** (an object's matrix from its parent's), which needs no pinned code and gives the CPU path doors, turrets and characters of whole-mesh parts.

**C. libdragon's own `model64` animation** (`model64_anim_play()` and friends at the pin). It belongs to libdragon's own model format and drawing path, which the Phase 4 plan set aside (no Fast64 material route, a second geometry pipeline beside Tiny3D's); not read further for this plan. A fallback only if no Tiny3D and libdragon pair works.

**D. Vertex animation.** Tiny3D's importer drops shape keys. What is possible: vertex buffers the CPU rewrites each frame (Tiny3D's `04_dynamic` example), which need a buffer per frame in flight like every other per-frame buffer; or one model per key pose swapped by frame. Both cost memory per pose (16 bytes a vertex) and CPU per vertex. Small things only (a flag, a water surface); the spike measures one case and the phase builds it only if the figure is worth a feature.

**E. Material tracks** (the engine's own, cold code): a small player in the style of `light_anim` (fixed-point phase, no libm) that writes what the material API already takes per draw: prim and env colours, a scroll offset, a flipbook frame, a texture swap. Cheap, independent of the framework.

### Recommendation

- Skeletal: **A**, wrapped by `src/model/` so that no other engine directory sees Tiny3D (the boundary rules hold).
- Rigid: **A's clips through free targets**, on both paths, plus the transform hierarchy of **B** for scene objects.
- State machine, events, time: **the engine's own, pure and host-tested**, modelled on `AnimSprite` (fixed-point time, events fire on entering a keyframe, once per pass); it drives the players' time and the blend factors.
- Material: **E**. Vertex: **D only if the spike's figure justifies it**; otherwise documented as not built, with the rule to use a skeleton or a flipbook.
- Fallbacks if the spike fails A, in order: clips held whole in RAM in place of streaming; skinned draws issued each frame in place of recorded blocks; a move of the Tiny3D pin (checklist in [TINY3D_INTEGRATION.md](TINY3D_INTEGRATION.md)); characters of rigid parts through the hierarchy; **C** last.

## 5. Stage A0: the animation spike

A throwaway worktree and example game (as `examples/t0spike` was), nothing merged; desk study of the sources first, then a build, ares, and a console chain. One test character made in Blender by script (the Blender MCP or a batch run: `docs/BLENDER_MCP.md`, `docs/BLENDER_SETUP.md`): about 20 bones, 300 to 500 triangles, two clips (idle, walk), a third for blending.

| # | Question | Evidence |
|---|---|---|
| 1 | Does a skinned, animated model draw **through the frame queue** on the console? | ten minutes with music: 0 audio gaps, 0 frames late or torn, no RSP or RDP crash (D48 showed only on the console) |
| 2 | How many sets of bone matrices does a skeleton need with up to `ENGINE_FB_COUNT` frames in flight? | a set count of 1 must fail visibly, the needed count must not (T0's ring test) |
| 3 | Can a skinned draw be **recorded at load** and replayed (the module's rule), the matrices reached through the segment? | picture and cost, recorded against issued per frame |
| 4 | **Streaming**: does `dma_read_raw_async()` share the cartridge bus cleanly with the sound module's streamed music and with file reads? What does a wait cost when a clip rewinds or restarts? | `snd_starved`, the worst frame's CPU time; the same clips held whole in RAM, in heap bytes |
| 5 | **Cost on the three clocks** per character and per bone: clip update, skeleton update, blend (CPU); matrix and vertex loads (RSP) | 1, 4, 8, 16 characters; against 13.3 ms and 26.7 ms; the v1 target is at most 1 ms of CPU per character |
| 6 | **Placement**: do the clip and skeleton updates move with the link? How many bytes would have to be pinned? | padded twins; the functions' sizes against the model block's room |
| 7 | **Memory**: static RAM, heap per skeleton and per playing clip, ROM bytes per second of animation per bone; does the default demo still boot with 4 MB with one character? | the map file, heap rows, a 4 MB boot in ares |
| 8 | **The asset chain**: Blender armature and actions through `gltf_to_t3d`; what happens to vertices with several weights, scale tracks, bone names, the sample rate | the importer's output; the rules `tools/model_check.py` must gain |
| 9 | **The look of one bone per vertex** at elbows and knees, and the authoring pattern that hides it | console pictures |
| 10 | **Rigid targets**: a clip driving a door and a moving platform (a CPU-path mesh, its collider following) | picture and cost |
| 11 | **Around the character**: bounds for culling, a blob shadow at the feet from a bone's position, per-object light from a probe, an object carried by a bone | the cheap options only, each with a cost |
| 12 | **Vertex animation**: a 64-vertex flag rewritten each frame through the queue | cost per vertex, buffers with frames in flight |
| 13 | **Material tracks**: a colour pulse and a texture swap per draw on a Tiny3D material | cost per change |
| 14 | **Time**: is a pose the same at 60 FPS, 30 FPS and uneven vblanks when the engine feeds fixed-point time? What does seeking cost? | poses compared; `t3d_anim_set_time()` forwards and backwards |

**Go:** 1 to 4 clean on the console, a 20-bone character at or under 1 ms of CPU, and question 7 inside the budget of decision D2. The spike's report rewrites section 6, as T0's rewrote the Phase 4 plan.

## 6. The stages after the spike (provisional)

| Stage | What a game developer gets | Depends on |
|---|---|---|
| **A1** skeletal core | a model loaded with its skeleton, instances, the pose buffers with frames in flight, the skinned draw in a pass, statistics; the checker's skin rules (bone count, one weight per vertex, names) in place of the refusal; `docs/ANIMATION.md` begun | A0 |
| **A2** clips and the controller | clips (streamed or in RAM, as A0 decides), speed, loop, crossfade; the state machine and events, pure and host-tested (v1 F18, F20) | A1 |
| **A3** rigid and material tracks | clips on free targets for scene objects on both paths, the transform hierarchy, material tracks | A1 (hot-neutral, parallel to A2) |
| **A4** character controller | stick movement on the walker and the height field, facing, grounding, the follow camera; input to animation state within one frame (v1 F19) | A2 |
| **A5** around the character | bone-attached objects and colliders (hit boxes), shadows and probe light of animated models, culling bounds | A2 (parallel to A4) |
| **A6** actors | the entity pattern (v1 F21): capability pointers, one player and one enemy in an attack and dodge loop | A4, A5 |
| **G1** the grid track | tile grid, snapping, path search, tile-to-tile movement; pure and host-tested, independent of the render path | nothing: runs beside any wave |
| **S3** showcase and exit | the character in the valley; every benchmark kind against the Phase 5 start reference; the documentation's pass | all |

Waves: L alone; A0 beside G1; A1; A2 beside A3; A4 beside A5; A6; S3. The standing rules of [WORKFLOW.md](WORKFLOW.md) hold for every stage: a worktree and a developer agent per stage, a fresh reviewer, a console sitting against an anchor of the same sitting, the stage's docs, README and roadmap rows in its integration commit, and a Bench kind or a measuring ROM with costs stated against 60 and 30 FPS.

**Acceptance metrics of the phase** (v1's, restated): skeleton update at most 1 ms of CPU per character, with RSP time per bone recorded; blend cost per character recorded; no tearing or audio gap from animation's DMA on the console; input to animation state within one frame; host tests for transitions and events; 60 FPS with two animated characters, particles and shadows; path search on a 32 × 32 grid measured on the console as well as tested on the host.

## 7. Decisions for the owner when work resumes

| # | Decision | What is known |
|---|---|---|
| D1 | The valley's default shadow style, and whether SH2's fixes are judged good | Stack looked best at the TV on 2026-12-07; Depth and SH2's clip and fade were on the console but not judged; the change from a blob to a projection still pops ([SHOWCASE2.md](SHOWCASE2.md)) |
| D2 | The static RAM ceiling for Phase 5 | 988 of 1,024 KB today; either the layout stage reclaims its pads or the ceiling moves (the 4 MB boot is checked in ares at every exit) |
| D3 | Is a game with characters allowed to need the Expansion Pak? | the engine boots and tours with 4 MB today; the answer sets the budgets of A1 and S3 |
| D4 | The test character: its look and who authors it | the plan assumes a simple figure made by script in Blender, like the valley's art |
| D5 | The showcase's target | the plan assumes the valley with one player and one other character at 60 FPS |
| D6 | The pins | stay at libdragon `39d0d6096` and Tiny3D `2f509c4` unless the spike needs a move; read both projects' changes since the pins first (their animation and DMA code in particular) |
| D7 | The order after the layout stage | the plan assumes the spike next; SH's open item (the blob-to-projection pop) can ride in stage L or wait |

## 8. Risks, and the stage that retires each

| # | Risk | Retired by |
|---|---|---|
| 1 | Bone matrices read by the RSP after the CPU rewrote them (frames in flight) | A0 question 2; A1 enforces |
| 2 | Animation's DMA against streamed music: audio gaps, or a stall on rewind | A0 question 4 |
| 3 | No static RAM for the code (2,232 bytes of room today) | stage L, decision D2 |
| 4 | Per-bone cold code whose cost moves with the link | stage L first; A0 question 6 |
| 5 | The RSP's time per bone in a view that has 1 ms of room | A0 question 5; S3's budget sheet before art |
| 6 | One bone per vertex looks wrong at joints | A0 question 9; authoring rules in the asset guide |
| 7 | The importer's handling of weights, scale and sample rate | A0 question 8; checker rules in A1 |
| 8 | Float time gives different poses at different frame rates | A0 question 14; A2's fixed-point clock |
| 9 | Upstream drift of Tiny3D or libdragon during the break | decision D6: read before moving |
| 10 | Scope: a combat game before the animation system is measured | sections 5 and 6: the spike and A1 to A3 come before actors |

# Particle System

Emitter-based particles for fire, sparks, magic and smoke: a fixed pool of 128 particles shared by up to 8 emitters, simulated on the CPU (gravity, drag, colour and size over the lifetime) and drawn as camera-facing quads sent straight to the RDP, flat-coloured or showing a frame of an animated sprite sheet ([Textured particles](#textured-particles), Phase 3 S7b), additive (light) or alpha-blended (smoke, dust). Effects are data (`ParticleEmitterDef`), so one definition can drive any number of emitters.

## Quick start

The particle system is one pool for the whole engine, not a scene's: a scene that uses it starts it in `on_init` and clears it in `on_cleanup`. A continuous emitter of rising sparks:

```c
#include "../scene/scene.h"
#include "../render/particle.h"

static const ParticleEmitterDef sparks = {           // static storage: the emitter keeps the pointer
    .spawn_rate   = 20.0f,                           // per second while active
    .lifetime_min = 0.4f, .lifetime_max = 0.8f,
    .velocity_min = {-20.0f, 40.0f, -20.0f}, .velocity_max = {20.0f, 90.0f, 20.0f},
    .gravity      = {0.0f, -60.0f, 0.0f},
    .drag         = 0.2f,
    .color_start  = {255, 200, 80, 255}, .color_end = {200, 60, 10, 0},
    .scale_start  = 4.0f, .scale_end = 1.0f,
    .spawn_shape  = PARTICLE_SPAWN_SPHERE, .spawn_radius = 8.0f,
    .blend_mode   = PARTICLE_BLEND_ALPHA,
};
static int spark_emitter = -1;

static void my_init(Scene *scene) {
    (void)scene;
    particle_init();
    spark_emitter = particle_emitter_create(&sparks, (vec3_t){0.0f, 20.0f, 0.0f}, 16);   // 20/s x 0.8 s
    particle_emitter_set_active(spark_emitter, true);   // -1 (pool or emitters full) is ignored
}

static void my_update(Scene *scene, float dt) {
    (void)scene;
    particle_update(dt);
}

static void my_post_draw(Scene *scene) {             // after the opaque geometry, before the HUD
    (void)scene;
    particle_draw(scene_view_camera());
}

static void my_cleanup(Scene *scene) {
    (void)scene;
    particle_cleanup();                              // every handle becomes invalid
}
```

A burst instead (an explosion, an impact): `.burst_count = 30` and `particle_emitter_burst(handle)` when it happens; `particle_emitter_set_position()` moves the spawn point. Limits: `PARTICLE_MAX_POOL` (128) particles and `PARTICLE_MAX_EMITTERS` (8) emitters for the whole engine (`src/render/particle.h:12-13`); the pool is pinned in the D-cache, so it cannot grow without a cache-layout change ([CONFIG.md](CONFIG.md#particles-srcrenderparticleh)). Additive particles over bright pixels wrap instead of saturating ([Known limits](#known-limits)): prefer the alpha blend where they overlap bright backgrounds, as the showcase does.

## Files

| File | Contents |
|---|---|
| [src/render/particle.h](../src/render/particle.h) | public API, `ParticleEmitterDef`, limits |
| [src/render/particle.c](../src/render/particle.c) | simulation: pool, emitters, spawning, `particle_update()`, and `particle_batches()`, which groups the emitters by blend mode for the renderer. No rendering calls, so it is compiled into the host tests ([tests/host/test_particle.c](../tests/host/test_particle.c)) |
| [src/render/particle_draw.c](../src/render/particle_draw.c) | renderer, `particle_draw()`. `ENGINE_HOT`: linked into the hot-text block (`*render/particle_draw.o` in `src/engine/hot_text.ld`, phase `particle` in `tools/hot_text.py`) |
| [src/render/particle_sheet.c](../src/render/particle_sheet.c) | `particle_slice_mode()`: a textured emitter's render mode and sheet bind, once per emitter slice (cold code, `COLD_OK` in `tools/hot_text.py`; Phase 3 S7b) |
| [src/render/particle_internal.h](../src/render/particle_internal.h) | `Particle`, `ParticleEmitter` and the pool state shared by the two `.c` files. Not a public API: include `particle.h` |

The split (Phase 2 S3) keeps the simulation testable on the host and lets the hot-text linker script pick the renderer by its object file name (see [EXTENDING.md](EXTENDING.md#add-per-triangle-render-code)).

## Effect definitions

| `ParticleEmitterDef` field | Meaning |
|---|---|
| `burst_count` | particles per `particle_emitter_burst()` (0 = continuous only) |
| `spawn_rate` | particles per second while the emitter is active (0 = bursts only) |
| `lifetime_min`, `lifetime_max` | lifetime range in seconds |
| `velocity_min`, `velocity_max` | initial velocity range, per axis |
| `gravity` | acceleration per second² (any direction: the demo's magic effect uses +20 on Y to float up) |
| `drag` | each update multiplies the velocity by `1 − drag × dt` (0 = no drag) |
| `color_start`, `color_end` | RGBA at birth and at death; alpha scales an additive particle's brightness and is an alpha-blended particle's opacity |
| `scale_start`, `scale_end` | quad half-size in world units at birth and at death |
| `spawn_shape`, `spawn_radius` | `PARTICLE_SPAWN_POINT`, or `PARTICLE_SPAWN_SPHERE` with this radius |
| `blend_mode` | `PARTICLE_BLEND_ADDITIVE` adds light (fire, sparks, magic); `PARTICLE_BLEND_ALPHA` covers what is behind it by its alpha (smoke, dust). See [Rendering](#rendering) |
| `sheet` | NULL (default): flat squares. NULL only in a definition built with an initialiser (`PARTICLE_EMITTER_DEF(...)`, a braced one) or with static storage, which definitions need anyway: a struct filled field by field on the stack carries the toolchain's fill pattern there. An `AnimTexture` (a loaded sprite sheet that fits TMEM whole): each particle shows a frame of it. See [Textured particles](#textured-particles) |
| `clip` | the sheet's clip the particles play, by index (default 0) |
| `anim_time` | `PARTICLE_ANIM_AGE` (default): the clip at its own durations from each particle's birth; `PARTICLE_ANIM_LIFE`: one pass of the clip stretched over each particle's life |

From `demo_scene.c`:

```c
static const ParticleEmitterDef fire_effect = {
    .burst_count   = 30,
    .spawn_rate    = 0.0f,
    .lifetime_min  = 0.6f,
    .lifetime_max  = 1.5f,
    .velocity_min  = {-40.0f,  60.0f, -40.0f},
    .velocity_max  = { 40.0f, 180.0f,  40.0f},
    .gravity       = { 0.0f, -50.0f, 0.0f},
    .drag          = 0.3f,
    .color_start   = {255, 200, 60, 255},    // Bright yellow-orange
    .color_end     = {180, 40, 10, 0},        // Dark red, fade out
    .scale_start   = 8.0f,
    .scale_end     = 3.0f,
    .spawn_shape   = PARTICLE_SPAWN_SPHERE,
    .spawn_radius  = 15.0f,
    .blend_mode    = PARTICLE_BLEND_ADDITIVE,
};
```

**The emitter keeps the `def` pointer; it does not copy the definition.** Definitions therefore need static storage: `static const` for fixed effects, or a static variable you edit, like the benchmark's `step_particles`, which is copied from `bench_particles` and given a new `spawn_rate` for each step. A definition on the stack leaves the emitter reading a dead stack frame: the first benchmark run drew no particles at all for that reason. Since Wave 5 (F38) debug builds assert when the definition lies on the stack, at the `particle_emitter_create()` call, with a message that says it needs static storage: the check is the definition's address against the live stack (from the call's frame to the top of RDRAM, where libdragon's stack starts).

### Start from the defaults

A zero-initialised definition shows nothing and says nothing: no burst and no rate, so nothing spawns, and what would spawn dies at once, at size 0 and transparent (finding F21). `PARTICLE_EMITTER_DEF(...)` (`particle.h`) starts from a definition that shows: soft white additive puffs that rise a little and fade, 10 per burst and 10 a second while active, 0.8–1.2 s each, size 6 shrinking to 2. Name the fields that make your effect after it:

```c
#include "../render/particle.h"

static const ParticleEmitterDef dust = PARTICLE_EMITTER_DEF(
    .spawn_rate = 6.0f, .burst_count = 0,
    .color_start = {150, 140, 120, 160}, .color_end = {170, 160, 140, 0},
    .scale_start = 4.0f, .scale_end = 14.0f, .blend_mode = PARTICLE_BLEND_ALPHA);
static const ParticleEmitterDef glint = {PARTICLE_EMITTER_DEF_DEFAULT_FIELDS, .burst_count = 4, .spawn_rate = 0.0f};
```

`PARTICLE_EMITTER_DEF_DEFAULT` is the defaults alone. The first form initialises a `static const` from a compound literal, a GCC extension the engine's build accepts; the second, `{ PARTICLE_EMITTER_DEF_DEFAULT_FIELDS, ... }`, is the same in plain C. A later field wins: set `.spawn_rate = 0.0f` for a burst-only effect and `.burst_count = 0` for a stream only.

## Pool and emitters

`PARTICLE_MAX_POOL` (128) particles and `PARTICLE_MAX_EMITTERS` (8) emitters form one global system for the whole engine, with no heap allocation. Each emitter owns a contiguous slice of the pool, reserved at creation at the end of the used range (`particle_pool_allocated`). The demo with point lights on fills the pool:

```
particle_pool[128]
| fire 0-39 | magic 40-79 | smoke 80-95 | torch L 96-111 | torch R 112-127 |
                                                                           ^ particle_pool_allocated = 128
```

- `particle_emitter_create()` returns -1 when `particle_init()` hasn't run, `def` is NULL, `pool_size` is negative, fewer than `pool_size` particles are free at the end of the pool, or all 8 emitters exist. Running out is a normal condition (an effect started while others play): nothing asserts, and debug builds log each cause once per boot, naming its limit: `particle_emitter_create: the pool is full (PARTICLE_MAX_POOL = 128, 124 reserved): -1 (logged once)`, `... every emitter in use (PARTICLE_MAX_EMITTERS = 8) ...`. Check the -1 (the calls taking a handle ignore it).
- `particle_emitter_destroy()` kills the emitter's particles, frees its slot, and lowers `particle_pool_allocated` to the end of the highest remaining emitter. **Space is reclaimed only from the tail:** destroying `fire` above would leave 0–39 unused until every emitter after it is gone too. The demo's torches come and go with the Pt Lights item and sit at the tail, so their space comes back.
- Size a slice for its peak: at least `burst_count` for a burst (a burst fills only the dead slots of its own slice), about `spawn_rate × lifetime` for a continuous emitter (the benchmark sizes it exactly).

## API

| Function | Notes |
|---|---|
| `particle_init()` | clears the pool and the emitters and seeds `rand()`; call it in `on_init`, before creating emitters |
| `particle_cleanup()` | clears everything; call it in `on_cleanup` (every handle becomes invalid) |
| `particle_emitter_create(def, position, pool_size)` | handle 0–7, or -1 (debug builds log why: a limit once per cause, a refused sheet every time); the new emitter is **inactive**. `def` needs static storage (debug builds assert on a stack address); a textured `def`'s sheet must be loaded and fit TMEM whole ([Textured particles](#textured-particles)) |
| `particle_emitter_destroy(handle)` | kills its particles and frees its slot |
| `particle_emitter_set_position(handle, pos)` | moves the spawn point; live particles stay where they are |
| `particle_emitter_burst(handle)` | spawns up to `burst_count` particles at once, active or not |
| `particle_emitter_set_active(handle, on)` | turns continuous spawning at `spawn_rate` on or off |
| `particle_update(dt)` | spawning and simulation; call once per frame from `on_update` |
| `particle_draw(cam)` | draws every live particle; call from `on_post_draw`, after the opaque geometry |
| `particle_alive_count()` | live particles in the used part of the pool |

Invalid handles are ignored. The demo's use of the API:

```c
// on_init
particle_init();
emitter_fire = particle_emitter_create(&fire_effect,
    (vec3_t){-250.0f, 100.0f, 0.0f}, 40);

// on_update: a burst on B, then the simulation
particle_emitter_burst(emitter_fire);
...
PROF_BEGIN(PROF_PARTICLE_UPDATE);
particle_update(dt);
PROF_END(PROF_PARTICLE_UPDATE);

// on_post_draw: after the opaque geometry, before the HUD
PROF_BEGIN(PROF_PARTICLE_DRAW);
particle_draw(scene_view_camera());   // the frame's pinned camera copy
PROF_END(PROF_PARTICLE_DRAW);

// on_cleanup
particle_cleanup();
```

## Spawning

- **Where.** At the emitter position. `PARTICLE_SPAWN_SPHERE` adds an offset in a random direction at a uniformly random distance up to `spawn_radius`, so spawns cluster toward the centre. `PARTICLE_SPAWN_POINT` (or a zero radius) spawns at the position itself.
- **Initial state.** Velocity uniform per axis between `velocity_min` and `velocity_max`, lifetime uniform between `lifetime_min` and `lifetime_max` (a zero lifetime dies on the next update), colour and scale at their `_start` values.
- **Bursts.** `particle_emitter_burst()` spawns up to `burst_count` particles into dead slots of the emitter's slice, whether or not the emitter is active.
- **Continuous.** While the emitter is active, each update adds `spawn_rate × dt` to an accumulator and spawns one particle per whole unit into the first dead slot of the slice. When the slice is full, the backlog is dropped rather than saved up.
- **Randomness.** C `rand()`, seeded by `particle_init()` from `TICKS_READ()`, so spawn patterns differ between runs. The host shim's `TICKS_READ()` returns 0, so the tests repeat.

## Update

`particle_update(dt)` walks the emitters rather than the particles: each slice is updated with its own emitter's definition, whose constants are loaded once, and no particle searches for its owner (the O(particles × emitters) lookup of D14, removed in S3). For each emitter, continuous spawning runs first (above), then every live particle of the slice is advanced. Excerpt from `particle.c` (x and z are handled like y):

```c
p->lifetime -= dt;
if (p->lifetime <= 0.0f) {
    p->alive = false;
    continue;
}

// Gravity, then drag   (gy = gravity.y * dt, damp = max(0, 1 - drag * dt))
p->velocity.y = (p->velocity.y + gy) * damp;

// Integrate position with the new velocity
p->position.y += p->velocity.y * dt;

// Interpolation factor: 0 at birth, 1 at death
float t = 1.0f - p->lifetime * p->inv_max_lifetime;
```

Colour (each RGBA channel, clamped to 0–255) and scale are then interpolated linearly from their `_start` to their `_end` values by `t`. `test_particle.c` pins the numbers down: with gravity −100, one 0.25 s update gives velocity −25 and position −6.25, and a 1 s particle that grows from scale 10 to 20 measures 12.5 after that quarter of its life.

## Rendering

`particle_draw(cam)` follows the direct-RDP pattern of `floor_draw()` rather than going through `mesh_draw()`: one render mode for every particle, a blender per blend mode, then two triangles each.

1. `particle_batches()` (in `particle.c`, once per frame, outside the hot-text block) groups the emitters' pool slices by blend mode and counts each mode's live particles (`particles_alive`). With none, return before touching the RDP.
2. Set the mode once:

   ```c
   rdpq_set_mode_standard();
   rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
   rdpq_mode_zbuf(true, false);                  // Z read on, Z write off
   ```
3. Draw the alpha batch, then the additive batch, each only if it has live particles:

   ```c
   rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);     // alpha:    colour x a + framebuffer x (1 - a)
   ...                                           //           the alpha emitters' slices
   rdpq_mode_blender(RDPQ_BLENDER_ADDITIVE);     // additive: colour x a + framebuffer
   ...                                           //           the additive emitters' slices
   ```
4. For every live particle with a non-zero alpha, transform only its centre:

   ```c
   const float px = cam->proj.m[0][0] * (0.5f * ENGINE_SCREEN_W);   // once per call
   const float py = cam->proj.m[1][1] * (0.5f * ENGINE_SCREEN_H);
   const mat4_t vp = cam->vp;     // on the stack: the camera copy shares the pool's D-cache colours
   const float near_plane = cam->near_plane;
   ...
   mat4_mul_vec3(&clip, &vp, &p->position);
   if (clip.w < near_plane) continue;             // centre in front of the near plane
   ...
   float hx = p->scale * px * inv_w;              // half-size in pixels
   float hy = p->scale * py * inv_w;
   ```

   The quad spans the camera's right and up axes, so it lies parallel to the image plane (the camera has no roll) and projects to a screen-aligned square at a single depth. One transform gives all four corners exactly; S3 replaced four corner transforms and a frustum-sphere test with it. Particles beyond the far plane, entirely off screen or crossing the guard band are skipped.
5. **Fog.** When fog is on, `f = 1 − fog_calculate_factor(clip.w)`. An additive particle's RGBA is multiplied by `f`: fading to black is fading out, whereas blending toward the fog colour would make distant particles brighter. An alpha particle's alpha alone is multiplied, so distant smoke thins into the fog and keeps its colour.
6. `rdpq_set_prim_color()` is issued only when the colour differs from the previous particle's.
7. Two `TRIFMT_ZBUF` triangles per particle: X, Y and Z only, no texture, no TMEM. A textured emitter's particles: two `TRIFMT_ZBUF_TEX` triangles with the frame's texture coordinates, after its slice's mode and bind ([Textured particles](#textured-particles)).

**Z read without Z write.** Opaque geometry drawn earlier hides the particles behind it, but particles don't hide each other or anything drawn after them. Additive blending doesn't depend on order. Alpha blending does, and **alpha particles are not sorted by depth**: where puffs overlap, a nearer one may be covered by a farther one drawn later, which shows little at the low alphas smoke uses. The alpha batch is drawn first, so smoke covers what is behind it and fire seen through smoke stays bright. Draw particles after all opaque geometry: the demo and the benchmark call `particle_draw()` at the start of `on_post_draw`, before the HUD.

## Textured particles

Phase 3 S7b: an emitter whose definition names a sprite sheet (`ParticleEmitterDef.sheet`, an `AnimTexture` from `anim_texture_load()`, [SPRITE_ANIM.md](SPRITE_ANIM.md#drawing-a-sheet-phase-3-s7b)) draws each particle as a frame of the sheet's clip, chosen from the particle's age, instead of a flat square. Everything else is the flat particle's: the same pool, simulation, colour and size over the lifetime, blend modes, fog and order.

```c
#include "../render/anim_texture.h"
#include "../render/particle.h"

static AnimTexture flame_tex;                       // a sheet that fits TMEM whole (64x32 of 16x16 frames)
static const ParticleEmitterDef flames = PARTICLE_EMITTER_DEF(
    .spawn_rate = 14.0f, .burst_count = 0, .lifetime_min = 0.3f, .lifetime_max = 0.6f,
    .velocity_min = {-8.0f, 30.0f, -8.0f}, .velocity_max = {8.0f, 70.0f, 8.0f},
    .color_start = {255, 235, 200, 235}, .color_end = {250, 120, 50, 0},
    .scale_start = 9.0f, .scale_end = 4.0f, .blend_mode = PARTICLE_BLEND_ALPHA,
    .sheet = &flame_tex, .clip = 0, .anim_time = PARTICLE_ANIM_AGE);
static int flame_emitter = -1;

static void my_init(Scene *scene) {
    (void)scene;
    anim_texture_load(&flame_tex, "rom:/anim/flame16.anim", 0, 7);   // first: the emitter checks it
    particle_init();
    flame_emitter = particle_emitter_create(&flames, (vec3_t){0.0f, 40.0f, 0.0f}, 10);
    particle_emitter_set_active(flame_emitter, true);
}

static void my_cleanup(Scene *scene) {
    (void)scene;
    particle_cleanup();                                 // the emitters, then the sheet they draw from
    anim_texture_free(&flame_tex);
}
```

- **The sheet must fit TMEM whole** (2 KB of CI4 texels: a 64×32 sheet of 16×16 frames, or 64×64 of 32×32). Every particle of an emitter draws from one bind of the sheet, once per emitter per frame, whatever frames its particles show. `particle_emitter_create()` returns -1 and logs why when the sheet is not loaded, does not fit whole, has a frame that starts past texel 255 across or down (the particle keeps the origin in a byte, `PARTICLE_SHEET_MAX_ORIGIN`: a 512×8 CI4 strip fits TMEM but is refused), or has no such clip. The 128×64 sheets of 32×32 frames do not fit: halve one with `tools/sheet_halve.py` (`flame16` is `flame` halved; [SPRITE_ANIM.md](SPRITE_ANIM.md#the-sheet-image)).
- **Greyscale sheets** (Phase 4 X1, [TEXTURES.md](TEXTURES.md#how-the-drawers-use-them)): a sheet in I4 or I8 is its own alpha, so the particle's colour tints it and its brightness fades it: soft smoke (I8, alpha-blended) or sparks and glows (I4, additive) from one sheet in any colour: a 64×32 I4 sheet takes the 1 KB of a CI4 one without its palette block, an I8 one 2 KB for 256 levels (anywhere in TMEM: neither needs the lower half). An IA sheet keeps an alpha of its own. Bench = Formats' variants 22 and 23 draw both.
- **The frame.** A particle is born on the clip's first frame. `PARTICLE_ANIM_AGE` (default) plays the clip at its own durations from the particle's birth (a loop wraps, a once-clip holds its last frame); `PARTICLE_ANIM_LIFE` stretches one pass of the clip over the particle's life, however long it lives (an explosion puff that ends on the clip's last frame). `particle_update()` sets each textured particle's frame (`anim_clip_time_frame()`: a modulo and a short walk per particle; a division for its age in `PARTICLE_ANIM_AGE`) and keeps the frame's texel origin in the sheet in two bytes that were padding: the pool keeps its 44-byte particles, its size and its D-cache colours. The clip is read from the sheet at every update (one walk of it per emitter and frame), so nothing of the sheet is kept past a frame: a sheet freed under a live emitter draws nothing (its slice is skipped), one loaded again is followed.
- **Drawing.** The renderer draws a textured emitter's slice with the combiner TEX0 × PRIM and `TRIFMT_ZBUF_TEX`: the particle's colour tints the frame, its alpha fades it, a transparent texel draws nothing, in either blend mode; fog dims it as it dims a flat one (the prim colour, on the CPU). The quad's four corners carry the frame's texels in the sheet, inset by half a texel (`s0 + 0.5 .. s1 - 0.5`: the origin from the update plus 0.5, plus the span computed once per slice; two additions per axis and no multiplication per particle; no texel of the next frame is filtered in) and a constant 1/W, written once per slice (the quad lies at one depth; perspective correction is off). The mode and the bind are set once per slice by cold code (`particle_slice_mode()`); a flat slice after a textured one gets the flat mode back. **The flat path is unchanged:** a frame without textured emitters sends the same commands as before (the per-particle loop gained one branch on the slice's kind).
- **Order.** Alpha-blended emitters, flat or textured, are drawn before additive ones, as before; nothing is depth-sorted. Within a blend, emitters are drawn in handle order (the order of creation after `particle_init()`): create the textured ones after the flat ones, and those of one sheet one after another, so the renderer switches to the textured mode once per frame and never back (a textured slice after another of the same sheet keeps its mode and bind; one with no live particle is skipped).
- **Cost** (ares, Bench = Sprites, indicative): 40.0–48.9 µs per textured particle against 26.0–27.2 µs per flat one, the same 128-particle definition; one upload per frame for the sheet (1,052 bytes). The difference is libdragon's textured triangle (texture coordinates and a division for 1/W per vertex) and the frame's coordinates. Console numbers: [BENCHMARKS.md](BENCHMARKS.md) when measured. A rectangle per particle (`TEXTURE_RECTANGLE` with the depth from `rdpq_mode_zoverride()`) would skip the triangle setup entirely; it would mean pinning libdragon's rectangle code in the particle phase, which has 176 bytes of its 16 KB span left (debug build).

## Stats, profiler and cost

| Counter | Meaning |
|---|---|
| `particles_alive` | live particles, set by `particle_draw()` |
| `particles_drawn` | quads submitted after culling |
| `tris_particle` | two per drawn particle |

The overlay's Stats page shows them (`Particles … drawn …`, and `prt` in the triangle line). The particle code has no profiler scopes of its own: callers wrap `particle_update()` in `PROF_PARTICLE_UPDATE` (`particle_upd`, under `update`) and `particle_draw()` in `PROF_PARTICLE_DRAW` (`particle_draw`, under `draw`). Only `particle_draw` is on the overlay's Profiler page; both are in the `PROF` CSV rows ([PROFILING.md](PROFILING.md)).

Measured in the Phase 1 baseline (2026-09-23, debug build, Analogue 3D, before the S3 rewrite; [BENCHMARKS.md](BENCHMARKS.md)):

| Particles step (alive) | CPU avg ms | RDP busy ms |
|---|---|---|
| empty scene | 1.20 | 1.1 |
| 32 (27) | 2.59 | 1.3 |
| 64 (58) | 4.07 | 1.4 |
| 96 (89) | 5.60 | 1.5 |
| 128 (121) | 7.21 | 1.6 |

That was about 50 µs of CPU per particle; a burst in the demo (60–76 particles alive) cost about 2.3 ms. After S3 and S10 (2026-09-25, same build and console, `BENCH_PROF` `particle_us` and `rsp_wait_us`):

| Particles step (alive) | CPU avg ms | `particle_draw` µs | RDP busy ms | CPU waiting for the RSP µs |
|---|---|---|---|---|
| 32 additive (27) | 2.27 | 1155 | 1.17 | 308 |
| 64 additive (58) | 3.05 | 1854 | 1.26 | 300 |
| 96 additive (89) | 3.85 | 2545 | 1.36 | 307 |
| 128 additive (121) | 4.68 | 3260 | 1.47 | 286 |
| 128 alpha (param 1128) | 4.69 | 3279 | 1.47 | 307 |
| 64 alpha + 64 additive (2128) | 4.70 | 3277 | 1.48 | 309 |

About 22 µs of CPU per particle, the same for both blend modes (the 128 step needs 35 % less CPU than the baseline), and a second batch costs nothing measurable. The RSP wait does not grow with the particle count: the renderer is CPU-bound.

## Usage in the demo and the benchmark

| Emitter | Definition | Slice | Where and when |
|---|---|---|---|
| fire | burst of 30, rising, yellow-orange to dark red | 40 | top of the left pillar (−250, 100, 0); bursts when B (Cancel) spawns or relaunches the physics ball |
| magic | burst of 25, floats up and grows, light blue to purple | 40 | top of the right pillar (250, 100, 0); same trigger |
| smoke | burst of 12, **alpha-blended**, rises slowly and spreads (scale 7 → 24), dark grey thinning out over 1.6–2.8 s | 16 | above the left pillar (−250, 115, 0); bursts with the fire |
| torch L, torch R | continuous, 20 per second, 0.3–0.8 s | 16 each | on both pillars while Lighting → Pt Lights is On; created and destroyed with that item |
| benchmark (×4) | continuous, 0.9 s lifetime, rate = slice ÷ 0.9 s; additive, all alpha (param 1128) or two of each (2128) | particles ÷ 4 each | the four corners (±150, 0, ±150) |
| Bench = Sprites (×4) | the benchmark's definition, flat or textured with `flame16` (a frame by age), variants 5–10 ([SPRITE_ANIM.md](SPRITE_ANIM.md#cost-bench--sprites)) | particles ÷ 4 each | the four corners |
| Showcase flames (×2) | textured: `flame16`'s `burn` by age, 14 per second, 0.3–0.6 s, scale 9 → 4, warm white fading to orange; alpha-blended (the tour's last view: additive) | 10 each | above the two torches, lit with their lights ([SHOWCASE.md](SHOWCASE.md)) |

## The particle phase's stack (`tools/hot_data.py`)

`particle_draw()` runs on the stack under your scene's post-draw callback, and its frame (464 bytes in the debug build since Phase 3 S7b; 416 before) must stay off the D-cache colours of the particle pool, which is pinned at 0x0300–0x18FF (`src/engine/hot_data.ld`): a stack line on the pool's colours would evict a particle's line at every particle. The stack grows down, so a larger frame above `particle_draw()` pushes it toward the pool. `tools/hot_data.py` (CI) checks it: in the demo's debug build the particle phase's stack starts at 0x1930, three 16-byte lines above the pool's last one, so about 48 more bytes of frames in the chain (your post-draw callback, or anything between it and `scene_manager_draw`) fail it with `particle: pinned particle_pool shares N D-cache lines with the stack`. What to do then:

1. **Keep the post-draw callback's own frame small:** move its locals (text buffers, `TextBoxConfig`s, menus) into a `noinline` helper it calls after `particle_draw()`, as `benchmark_scene.c`'s `draw_step_desc()` does; the helper's frame is not under `particle_draw()`.
2. **List your post-draw chain** in your game's `hot_game.py`, `CHAINS = {"particle": [["my_post_draw"]], ...}`. Without it the check models the stack from `scene_manager_draw`'s frame alone, does not count your callback's frame, and may pass a layout that fails. **A game that draws particles lists its post-draw chain** (the demo lists `bench_post_draw`, `demo_post_draw`, `showcase_post_draw`).
3. Or **lower `PARTICLE_MAX_POOL`**: the pool ends 44 bytes lower per particle ([CONFIG.md](CONFIG.md#particles-srcrenderparticleh)).

## Known limits

- **Alpha particles are not depth-sorted** (see Rendering), and all alpha particles are drawn before all additive ones, whatever their depth.
- **Slices are reclaimed only from the tail** (see Pool and emitters), and a slice's size is fixed when the emitter is created.
- 128 particles (`PARTICLE_MAX_POOL`) and 8 emitters (`PARTICLE_MAX_EMITTERS`) in total, for the whole engine (`src/render/particle.h`). The pool is pinned to a fixed D-cache colour (`src/engine/hot_data.ld`), so a larger one is a cache-layout change ([CONFIG.md](CONFIG.md#particles-srcrenderparticleh)). Past either, `particle_emitter_create()` returns -1 and debug builds log the limit once.
- Flat-coloured squares or frames of a sheet that fits TMEM whole (Phase 3 S7b; a larger sheet is refused): no rotation, and scene lights don't affect them. A textured particle costs more CPU than a flat one ([Textured particles](#textured-particles)).
- No clipping: a particle whose centre is nearer than the near plane is dropped whole, and so is a quad crossing the guard band. All four corners share the centre's depth.
- libdragon's `rdpq_mode.h` notes that the RDP's additive blend doesn't saturate: a sum above 1.0 wraps around to 0. Many bright particles over a bright background may show dark pixels. ares shows it as coloured noise in the benchmark's dense clusters of bright orange particles; it hasn't been characterised on the A3D yet.
- Spawn randomness is seeded from the tick counter, so runs don't repeat exactly.

# Rendering Pipeline

The engine uses a hybrid CPU/RDP rendering approach: the CPU handles 3D math (transforms, projection, lighting, culling) and the N64's RDP hardware rasterizes triangles and fills the framebuffer.

## Pipeline Overview

```
Scene update: input → game logic → physics → camera → collision
                                  ↓
Per object (mesh_draw):  Model matrix (the caller's; mat4_from_srt for scene objects)
                                  ↓
                         Frustum cull (bounding sphere from the draw header)
                                  ↓
                         MVP = VP * Model, normal matrix
                                  ↓
Per face group:          planar → back-face test + lighting once (skip the group if it faces away)
                         curved → per triangle, below
                                  ↓
Per vertex of a visible  vertex cache: MVP transform → near-plane flag → perspective divide
group, once:             → viewport map → guard-band flag → depth, fog, texture coordinates
                                  ↓
Per triangle:            dropped if a corner is flagged
                         curved: winding back-face test + lighting
                         rdpq_triangle() straight from the corners' records
                                  ↓
Frame queue:             the frame's commands recorded, run on the RSP when the frame is complete
                                  ↓
                       RDP: Triangle Rasterize
                                  ↓
                       RDP: Z-buffer Test/Write
                                  ↓
                        Framebuffer → Display
```

## Display Configuration

From `engine_init()` (`src/engine/engine.c`); the constants are in `src/engine/engine_config.h`:

```c
display_init((resolution_t){ .width = ENGINE_SCREEN_W, .height = ENGINE_SCREEN_H, .interlaced = INTERLACE_OFF },
             DEPTH_16_BPP, ENGINE_FB_COUNT, GAMMA_NONE, FILTERS_RESAMPLE);
```

| Parameter | Value | Notes |
|-----------|-------|-------|
| Resolution | 320x240 (`ENGINE_SCREEN_W/H`) | Low-res mode (standard for N64) |
| Color depth | 16-bit (RGBA5551) | 2 bytes per pixel |
| Framebuffers | 3 (`ENGINE_FB_COUNT`, triple buffered) | Smooth animation, ~450KB RDRAM |
| Gamma | None | Linear color space |

## Z-Buffer

The engine uses a hardware 16-bit depth buffer for correct occlusion, replacing the earlier painter's algorithm (back-to-front sorting).

```c
// Allocate once before game loop
surface_t *zbuf = display_get_zbuf();   // top of RDRAM, away from the framebuffers

// Each frame: attach both color and depth (engine.c)
rdpq_attach(fb, zbuf);

// scene_draw(): the sky replaces the colour clear when it covers the screen
// (gradient, then the horizon panorama when one is loaded: SKY.md)
if (sky_covers_screen()) sky_draw(&view_camera, &view_light); else rdpq_clear(bg_color);
rdpq_clear_z(ZBUF_MAX);

// Enable Z-buffer read + write in render mode
rdpq_mode_zbuf(true, true);
```

**Key details:**
- Format: `FMT_RGBA16` (16-bit depth, same format token as color)
- `ZBUF_MAX` clears to maximum depth (farthest)
- Z values mapped to `[0, 1]` range after perspective divide: `z = ndc_z * 0.5 + 0.5`
- Current projection: near=20, far=2000 (ratio 1:100)

### Z-Buffer Precision & Common Issues

The N64's 16-bit Z-buffer stores depth as a hyperbolic `1/z` distribution. This gives excellent precision near the camera but very coarse resolution at far distances. With 65,536 discrete Z values:

| Distance range | Approximate Z-buffer values | Notes |
|---------------|---------------------------|-------|
| near–2×near (20–40) | ~32,768 values | Half of all precision |
| 2×near–4×near (40–80) | ~16,384 values | Quarter |
| 100–500 | ~3,000–5,000 values | Typical gameplay range |
| 500–2000 | ~500–1,000 values | Far objects, Z-fighting likely |

**Near/far ratio is critical.** Doubling the near plane doubles Z precision across the entire depth range. The engine uses near=20, far=2000 (100:1 ratio). Avoid near < 10 — it wastes most Z-buffer precision on the first few units.

### Per-Vertex Clipping in `mesh_draw()`

`mesh_draw()` transforms each vertex of a visible face group once (`fill_records()`, the vertex cache: [Vertex Transform Pipeline](#vertex-transform-pipeline)) and checks it there, so corrupt Z values never reach the RDP:

1. **Near-plane rejection** (`clip.w < 1.0`): a vertex behind or very close to the camera would get garbage from the perspective divide. It is flagged `VF_NEAR` and its record is left incomplete.

2. **Guard band** (`ENGINE_GUARD_X_MIN/MAX`, `ENGINE_GUARD_Y_MIN/MAX` in `engine_config.h`: 1024 px beyond each screen edge): a vertex projected further off-screen would overflow the RDP's fixed-point edge coefficients, causing rendering artifacts or hangs. It is flagged `VF_GUARD`.

3. **Depth clamping** (`depth ∈ [0, 1]`): out-of-range Z values are clamped before submission. Without this, objects past the far plane all map to depth=1.0 and Z-fight with each other.

The triangle loop then drops every triangle with a flagged corner, whole: there is no clipping. It is counted in `tris_rejected_near` or `tris_rejected_guard` by its first flagged corner. From `mesh.c`:

```c
// fill_records(): once per vertex of a visible group
if (clip.w < 1.0f) { mesh_vflag[k] = VF_NEAR; continue; }
...
rec[0] = (ndc_x * 0.5f + 0.5f) * (float)ENGINE_SCREEN_W;
rec[1] = (1.0f - (ndc_y * 0.5f + 0.5f)) * (float)ENGINE_SCREEN_H;
if (rec[0] < ENGINE_GUARD_X_MIN || rec[0] > ENGINE_GUARD_X_MAX ||
    rec[1] < ENGINE_GUARD_Y_MIN || rec[1] > ENGINE_GUARD_Y_MAX) {
    mesh_vflag[k] = VF_GUARD;
    continue;
}
float depth = ndc_z * 0.5f + 0.5f;
if (depth < 0.0f) depth = 0.0f;
if (depth > 1.0f) depth = 1.0f;

// mesh_draw(), per triangle: a, b, c index the group's records
int fa = mesh_vflag[a], fb = mesh_vflag[b], fc = mesh_vflag[c];
if (fa | fb | fc) {
    int f = fa ? fa : (fb ? fb : fc);
    if (f == VF_NEAR) STATS_INC(tris_rejected_near);
    else              STATS_INC(tris_rejected_guard);
    continue;
}
```

The floor (`floor.c`) and the projected shadows (`shadow_project()` in `shadow.c`) make the same near-plane and guard-band checks per vertex; particles test their centre and their screen square (`particle_draw.c`).

### Floor Z-Bias

The floor uses an additive Z-bias (`+0.005`) to push its depth slightly farther, preventing Z-fighting with objects resting on it. At far orbital distances, the floor and objects can map to nearly identical Z-buffer values due to the coarse 16-bit quantization.

### Known Limitations

- **Interpenetrating geometry** will always Z-fight at far distances — 16-bit Z cannot resolve sub-unit depth differences past ~500 units from camera
- **No proper triangle clipping**: Triangles that straddle the near plane are rejected entirely rather than clipped. This can cause popping at close range.
- **Floor-through-object artifacts**: At extreme orbital distances (>1000 units), the floor and object depths can collide. The Z_BIAS helps but doesn't eliminate this entirely.
- **Future mitigation**: For the FFT-style isometric camera, the fixed viewing angle and distance will keep most geometry in the high-precision Z range

## RDP Render Modes

The N64 RDP has several rendering modes. The engine's geometry uses the two below. Besides them, copy mode blits the cached UI text layers (`rdpq_tex_blit`, `ui_layer.c`), and translucent UI rectangles use standard mode with the blender (`ui_rect()`, see [Alpha Blending](#alpha-blending)):

### Standard Mode (1-Cycle) — for triangles

```c
rdpq_set_mode_standard();
rdpq_mode_combiner(RDPQ_COMBINER_TEX_FLAT);  // Texture * prim color
rdpq_mode_persp(true);                        // Perspective-correct texturing
rdpq_mode_filter(FILTER_BILINEAR);            // Bilinear texture filtering
rdpq_mode_zbuf(true, true);                   // Z-buffer read + write
rdpq_set_prim_color(color);                   // Lit color of the group or triangle
```

### Fill Mode — for rectangles ONLY

```c
rdpq_set_mode_fill(color);
rdpq_fill_rectangle(x0, y0, x1, y1);
```

**CRITICAL HARDWARE RULE:** Fill mode **only** works with `rdpq_fill_rectangle()`. Drawing triangles in fill mode will crash on real hardware (RSP timeout in `display_get`). The Ares emulator is lenient about this — always verify on hardware.

## Triangle Formats

The `rdpq_triangle()` function accepts different vertex formats:

| Format | Floats/Vertex | Layout | Use Case |
|--------|--------------|--------|----------|
| `TRIFMT_FILL` | 2 | `{X, Y}` | Flat-colored 2D triangles |
| `TRIFMT_TEX` | 5 | `{X, Y, S, T, INV_W}` | Textured, no depth |
| `TRIFMT_ZBUF` | 3 | `{X, Y, Z}` | Z-buffered, no texture |
| `TRIFMT_ZBUF_TEX` | 6 | `{X, Y, Z, S, T, INV_W}` | Textured + Z-buffer |
| `TRIFMT_ZBUF_SHADE` | 7 | `{X, Y, Z, R, G, B, A}` | Shaded + Z-buffer (fog) |
| `TRIFMT_ZBUF_SHADE_TEX` | 10 | `{X, Y, Z, R, G, B, A, S, T, INV_W}` | Shaded + textured + Z (fog) |

The engine uses:
- `TRIFMT_ZBUF_TEX` for textured mesh materials (cube, billboards, benchmark boxes) when fog is OFF
- `TRIFMT_ZBUF` for flat-colored Z-buffered geometry: flat mesh materials when fog is OFF, the floor, shadows and particles (no texture coords)
- `TRIFMT_ZBUF_SHADE` for flat mesh materials with hardware fog (shade RGB = lit color, shade A = fog factor)
- `TRIFMT_ZBUF_SHADE_TEX` for textured mesh materials with hardware fog
- `TRIFMT_FILL` for the scene transition fade (2D triangles in standard mode with the blender); UI panels are rectangles (`ui_rect()`)

A textured format with a flat combiner is an RDP error the validator reports (defect D2): `mesh_draw()` picks the format from the material type and the fog state.

**Performance note:** Use the simplest format that fits your needs. `TRIFMT_ZBUF` skips texture gradient computation in `rdpq_triangle()`, which is meaningful at high triangle counts (floor: 200 triangles/frame).

## Vertex Transform Pipeline

`mesh_draw()` transforms each vertex once per visible face group, not once per triangle corner (the vertex cache, `fill_records()` in `mesh.c`). For each vertex of the group, the CPU performs:

```c
// 1. Multiply by the MVP matrix (model-view-projection)
vec4_t clip;
mat4_mul_vec3(&clip, mvp, &pos);   // clip space (homogeneous)

// 2. Perspective divide
float inv_w = 1.0f / clip.w;
float ndc_x = clip.x * inv_w;   // [-1, 1]
float ndc_y = clip.y * inv_w;   // [-1, 1]
float ndc_z = clip.z * inv_w;   // [-1, 1]

// 3. Viewport mapping (NDC → screen pixels), into the vertex's record
rec[0] = (ndc_x * 0.5f + 0.5f) * (float)ENGINE_SCREEN_W;
rec[1] = (1.0f - (ndc_y * 0.5f + 0.5f)) * (float)ENGINE_SCREEN_H;   // Y flipped
rec[2] = depth;   // ndc_z * 0.5f + 0.5f, clamped to [0, 1] for the Z-buffer
```

The near-plane and guard-band checks sit between these steps ([above](#per-vertex-clipping-in-mesh_draw)). Each record is laid out the way libdragon's triangle format for the group reads it, so the group's triangles are submitted straight from the records (`rdpq_triangle(trifmt, ra, rb, rc)`) and a vertex shared by several triangles is transformed once:

| Format | Record (floats) | Stride |
|---|---|---|
| `TRIFMT_ZBUF` | X Y Z | 4 |
| `TRIFMT_ZBUF_TEX` | X Y Z S T 1/W | 8 |
| `TRIFMT_ZBUF_SHADE` | X Y Z R G B A | 8 |
| `TRIFMT_ZBUF_SHADE_TEX` | X Y Z R G B A S T 1/W | 12 |

- With fog, A is the vertex's `1 - fog_calculate_factor(clip.w)`, and R G B (the lit colour of the group or of the curved triangle) are written into the triangle's three records just before it is submitted.
- `mesh_finalize()` gives every face group one contiguous range of at most `MESH_GROUP_MAX_VERTS` (32) vertices ([MESH_SYSTEM.md](MESH_SYSTEM.md)). The 32 records (`mesh_vcache`, 1.5 KB) and their flags (`mesh_vflag`) are static data pinned at D-cache colour 0x1120 by `src/engine/hot_data.ld` ([HARDWARE.md](HARDWARE.md)).
- The expressions and their order are those of the per-corner transform the cache replaced, so the RDP receives the same triangles bit for bit (the golden RDP captures, [DEBUGGING.md](DEBUGGING.md)). It saved 25 % of `mesh_tris` per drawn triangle on pillars and 31 % on spheres (Bench = Mesh, [BENCHMARKS.md](BENCHMARKS.md), "Phase 3 · S3a").

## Culling

### Frustum Culling (per-object)

Before rendering a mesh, `mesh_draw()` tests its world-space bounding sphere against the 6 frustum planes. If it is fully outside any plane, the entire object is skipped (`mesh_culled_frustum` in the stats). The local sphere comes from the mesh's draw header (`d = mesh->draw`, [MESH_SYSTEM.md](MESH_SYSTEM.md)):

```c
vec3_t world_center; float world_radius;
// mesh.h: centre transformed, radius × largest axis scale
mesh_world_sphere(&d->bound_center, d->bound_radius, model, &world_center, &world_radius);
bool visible = camera_sphere_visible(cam, &world_center, world_radius);
```

The other passes cull their own way: a projected shadow is skipped when a sphere around its projected centre is off screen (`shadow.c`), and each particle is dropped when its screen square lies outside the screen or the guard band (`particle_draw.c`).

### Backface Culling

Flat (planar) face groups: the group normal is taken to world space through the model's normal matrix (`mesh_normal_matrix()`, the cofactor matrix) and dotted with the direction from the group's centre to the camera; a group facing away is skipped with all its triangles, before any of its vertices is transformed (`groups_culled_backface`). Curved groups (sphere bands) are culled per triangle after projection, by the sign of the screen-space area of the triangle's records (`tris_culled_backface`): front faces are counter-clockwise, which is negative area once Y points down. Meshes with `backface_cull = false` (the billboard quad) skip both tests.

```c
// planar group
float facing = dot(world_normal, cam_pos - group_center_world);
if (facing <= 0.0f) continue;                  // whole group faces away
// curved group, per triangle (ra, rb, rc: the corners' records)
if (backface_cull && mesh_screen_area2(ra, rb, rc) >= 0.0f) continue;
```

The previous test (one normal per group from its first vertex, against the object-centre direction) made spheres vanish from some sides (D24).

## Lighting

Flat-shaded Blinn-Phong lighting computed on the CPU before rasterization: once per planar face group, and once per triangle (with the average of its vertex normals) for curved groups. See [ARCHITECTURE.md](ARCHITECTURE.md) for the full lighting model.

The lit color modulates the material's base color:
```c
color_t lit = lighting_calculate(light, world_normal, view_dir, world_pos);  // world_pos for point lights
uint8_t r = (mat->base_color[0] * lit.r) / 255;  // Multiply base × light
```

Without fog the result is set as prim color, combined with the texture via `RDPQ_COMBINER_TEX_FLAT` (or used alone via `RDPQ_COMBINER_FLAT`). With fog it goes into the shade RGB of the triangle's three vertex records, and shade alpha carries each vertex's fog factor.

## Alpha Blending

`RDPQ_BLENDER_MULTIPLY` in standard mode, colour and alpha from the prim colour. Used by translucent UI rectangles (the menu panel, HUD backdrops), the debug overlay's panel, the scene transition fade, and alpha-blended particles (additive ones use `RDPQ_BLENDER_ADDITIVE`, [PARTICLES.md](PARTICLES.md)). From `ui_rect()` in `ui_draw.c`:

```c
rdpq_set_mode_standard();
rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);        // src*alpha + dst*(1-alpha)
rdpq_set_prim_color(color);                      // e.g. RGBA32(0, 0, 0, 160)
rdpq_fill_rectangle(x0, y0, x1, y1);             // rectangles are safe in any mode
```

This blends with the existing framebuffer contents. Opaque rectangles use fill mode instead (faster), and the fade draws two `TRIFMT_FILL` triangles in the blended mode (`scene.c`).

## Frame Structure

The loop in `engine_run()` (`src/engine/engine.c`), simplified: profiler, stats and debug-tool calls are left out, and so are the audio's two other poll points. The full sequence is in [ENGINE.md](ENGINE.md), "The frame".

```c
while (1) {
    float dt = display_get_delta_time();      // time between presented frames, capped at ENGINE_MAX_DT (0.1 s)
    pace_wait(last_fb);                       // Latency = Lowest only: until the last frame is on screen
    surface_t *fb = display_get();            // a free framebuffer (triple buffering); the 30 FPS cap waits here
    audio_poll(SND_POLL_AFTER_DISPLAY, dt);   // queue the audio mix, without waiting for it (AUDIO.md)
    input_poll(...);                          // this vblank's controller read (INPUT.md)
    scene_manager_update(app->scenes, dt);    // scene on_update (menu, logic), physics, camera, collision
    app->on_frame(dt);                        // the game's per-frame logic (the demo: scene switches)

    rdpq_attach(fb, zbuf);                    // color + depth (zbuf = engine_zbuf())
    frame_record_begin();                     // record the frame's commands into a queue from the pool
    scene_manager_draw(app->scenes);          // scene_draw(), then the transition fade
    overlay_draw(budget_ms);                  // debug overlay page (not while the menu is open)
    frame_record_end();                       // hand the whole frame to the RSP, then a syncpoint
    rdpq_detach_show();                       // present the frame
}
```

**Frame queue.** Everything drawn between `frame_record_begin()` and `frame_record_end()` is recorded into an rspq queue (a pool of four, usually two in flight) and run on the RSP when the frame is complete, so the CPU records the next frame while the RSP and RDP finish this one instead of stalling behind libdragon's per-frame `SYNC_FULL` hold. While a frame records, drawing code must not call `rspq_wait()` or libdragon's deferred calls (they assert inside a queue): free a surface the RDP may still use with `engine_call_after_rdp()`. Each queue keeps the size of its largest frame (~100 bytes per triangle) until a scene switch releases it. Details and measurements: [ENGINE.md](ENGINE.md), "Frame queue".

Draw order inside `scene_draw()` for the demo: background (sky gradient or colour clear) → Z clear → floor → shadows (Z-read, no Z-write) → objects (meshes, billboards) → particles (alpha-blended, then additive; Z-read, no Z-write) → HUD text → dialog box → menu.

## Performance Notes

- At 60 FPS, each frame has ~16.67ms total budget
- CPU and RDP can overlap: CPU prepares next frame while RDP rasterizes current
- The engine is CPU-bound: the demo's quiet view submits a few hundred triangles (200 of them floor) and the RDP is busy about a third of the frame. Measurements are in [BENCHMARKS.md](BENCHMARKS.md)
- Per-triangle code is linked in a hot-text block so it does not collide in the direct-mapped I-cache ([HARDWARE.md](HARDWARE.md))

### RDP State Change Cost

**`rdpq_set_mode_standard()` is expensive** — it resets the entire RDP pipeline and generates many RDP commands. Minimize calls by:
- Batching geometry by material type (only reset mode when type changes)
- Batching same-colored geometry (set `rdpq_set_prim_color()` once per color, not per primitive)

### Floor Optimization Case Study

The floor was originally 20×20 tiles (800 triangles) with per-tile color changes (400 `rdpq_set_prim_color` calls) using `TRIFMT_ZBUF_TEX` (6 floats, with unused texture coords). This caused FPS drops to ~30 when zoomed out.

Optimizations applied:
1. **Reduced grid 20×20 → 10×10**: 800 → 200 triangles, 441 → 121 vertex transforms
2. **Batched by color**: Draw all light tiles, then all dark tiles. 2 color changes instead of 400.
3. **Switched to `TRIFMT_ZBUF`**: 3 floats instead of 6. `rdpq_triangle()` skips texture gradient computation.
4. **Increased Z_BIAS 0.003 → 0.005**: Compensates for coarser Z interpolation at 10×10 grid density.

Result: ~4x fewer triangles, 200x fewer state changes, less CPU per-triangle. FPS recovered to 60.

## Source Files

| File | Purpose |
|------|---------|
| [src/engine/engine.c](../src/engine/engine.c) | Frame loop, frame queue, display init, Z-buffer setup |
| [src/engine/engine_config.h](../src/engine/engine_config.h) | Screen size, framebuffer count, guard band |
| [src/scene/scene.c](../src/scene/scene.c) | Per-frame background (sky or clear), view copies of camera and lighting, draw order, transition fade |
| [src/render/mesh.c](../src/render/mesh.c) | `mesh_draw()`: culling, lighting, the vertex cache (`fill_records()`), triangle submission |
| [src/render/mesh.h](../src/render/mesh.h) | Mesh types and the `MeshDraw` draw header, `mesh_world_sphere()` (and its `Mesh` wrapper `mesh_world_bounds()`), `mesh_normal_matrix()`, `mesh_screen_area2()`, `mesh_set_material()` |
| [src/render/mesh_build.c](../src/render/mesh_build.c) | `mesh_finalize()`: face-group vertex ranges, the draw header and the geometry block at a fixed D-cache colour |
| [src/render/floor.c](../src/render/floor.c) | Checkered floor (Z-bias, per-tile fog and point lights) |
| [src/render/shadow.c](../src/render/shadow.c) | Blob and projected shadows |
| [src/render/particle_draw.c](../src/render/particle_draw.c) | Particle renderer ([PARTICLES.md](PARTICLES.md)) |
| [src/render/atmosphere.c](../src/render/atmosphere.c) | Fog factor, sky gradient |
| [src/render/camera.c](../src/render/camera.c) | View/projection matrices, frustum |
| [src/render/lighting.c](../src/render/lighting.c) | Blinn-Phong calculation |
| [src/engine/hot_text.ld](../src/engine/hot_text.ld) | Placement of the render path in the I-cache |
| [src/engine/hot_data.ld](../src/engine/hot_data.ld) | Placement of the render path's static data in the D-cache (vertex cache, triangle formats, view copies) |

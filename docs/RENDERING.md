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
                         smooth material → no group lighting: per vertex, below
                                  ↓
Per vertex of a visible  vertex cache: MVP transform → near-plane flag → perspective divide
group, once:             → viewport map → guard-band flag → depth, fog, texture coordinates
                         smooth material: lit colour × base colour into the shade R G B
                                  ↓
Per triangle:            dropped if a corner is flagged
                         curved: winding back-face test + lighting (flat materials)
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

From `engine_init_ex()` (`src/engine/engine.c`); the constants are in `src/engine/engine_config.h`, the gamma and VI filter at boot come from the game's `EngineConfig` ([ENGINE.md](ENGINE.md#configuration-engineconfig)):

```c
display_init(screen_res, DEPTH_16_BPP, ENGINE_FB_COUNT,       // screen_res: ENGINE_SCREEN_W x ENGINE_SCREEN_H, not interlaced
             (gamma_t)display_gamma_bits(engine_cfg.gamma),
             (filter_options_t)display_filter_preset(engine_cfg.vi_filter));
```

| Parameter | Value | Notes |
|-----------|-------|-------|
| Resolution | 320x240 (`ENGINE_SCREEN_W/H`) | Low-res mode (standard for N64); fixed ([CONFIG.md](CONFIG.md#the-screen-resolution)) |
| Color depth | 16-bit (RGBA5551) | 2 bytes per pixel |
| Framebuffers | 3 (`ENGINE_FB_COUNT`, triple buffered) | Smooth animation, ~450KB RDRAM |
| Gamma, VI filter | Off, Bilinear by default | `EngineConfig.gamma` / `.vi_filter` at boot, `engine_set_gamma()` / `engine_set_vi_filter()` at run time ([DISPLAY.md](DISPLAY.md)) |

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

The floor adds `FLOOR_Z_BIAS` (`floor.h`, 0.005) to its depth, preventing Z-fighting with objects resting on it. At far orbital distances, the floor and objects can map to nearly identical Z-buffer values due to the coarse 16-bit quantization. The RDP's decal Z mode cannot replace it: an object's foot meets the floor along a line, it is not coplanar with it ([Decals](#decals-phase-3-s8)). Shadows in the decal mode (`floor_shadow_decal()`), which are coplanar with the floor, add the same bias ([Shadows: offset or decal](#shadows-offset-or-decal)).

Past about 1,340 units from the camera the biased depth reaches 1.0 and is clamped, per vertex: there the floor's depth is no longer exact, which is one of the decal limits below.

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
| `TRIFMT_ZBUF_SHADE` | 7 | `{X, Y, Z, R, G, B, A}` | Shaded + Z-buffer (fog, smooth) |
| `TRIFMT_ZBUF_SHADE_TEX` | 10 | `{X, Y, Z, R, G, B, A, S, T, INV_W}` | Shaded + textured + Z (fog, smooth) |

The engine uses:
- `TRIFMT_ZBUF_TEX` for flat-shaded textured mesh materials (cube, billboards, benchmark boxes) when fog is OFF
- `TRIFMT_ZBUF` for flat-colored Z-buffered geometry: flat-shaded mesh materials when fog is OFF, the floor, shadows and particles (no texture coords)
- `TRIFMT_ZBUF_SHADE` for untextured mesh materials with hardware fog (shade RGB = lit color, shade A = fog factor), and for smooth ones with or without fog (shade RGB = each vertex's lit color, A = 1 without fog)
- `TRIFMT_ZBUF_SHADE_TEX` for textured mesh materials with hardware fog, and smooth textured ones
- none for the scene transition fade and the colour grade: each is one blended full-screen rectangle (`postfx.c`, since Phase 3 S9; before, the fade was two `TRIFMT_FILL` triangles); UI panels are rectangles (`ui_rect()`)

A textured format with a flat combiner is an RDP error the validator reports (defect D2): `mesh_draw()` picks the format from the material type, its shading and the fog state, and the combiner with it (`RDPQ_COMBINER_SHADE` / `TEX_SHADE` for the shade formats).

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

- With fog, A is the vertex's `1 - fog_calculate_factor(clip.w)`, and R G B (the lit colour of the group or of the curved triangle) are written into the triangle's three records just before it is submitted. A smooth group's records have the shaded layout with fog off too: `fill_records()` writes the same A, which is 1 while fog is off (`fog_calculate_factor()` returns 0), and `shade_records()` each vertex's lit colour into R G B once per group ([Lighting](#lighting)).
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

Smooth materials keep both tests: a planar smooth group is still culled once by its group normal, and a curved one per triangle by its winding.

## Lighting

Blinn-Phong lighting computed on the CPU before rasterization. Each material says how (`Material.shading`, [MESH_SYSTEM.md](MESH_SYSTEM.md)): flat, once per planar face group and once per triangle (with the average of its vertex normals) for curved groups, or smooth (Gouraud, Phase 3 S5), once per vertex with the RDP interpolating the colours across each triangle. See [LIGHTING.md](LIGHTING.md) for the full lighting model and its API.

### Flat shading

The lit color modulates the material's base color:
```c
color_t lit = lighting_calculate(light, world_normal, view_dir, world_pos);  // world_pos for point lights
uint8_t r = (mat->base_color[0] * lit.r) / 255;  // Multiply base × light
```

Without fog the result is set as prim color, combined with the texture via `RDPQ_COMBINER_TEX_FLAT` (or used alone via `RDPQ_COMBINER_FLAT`). With fog it goes into the shade RGB of the triangle's three vertex records, and shade alpha carries each vertex's fog factor. Since Phase 3 S5 `model_point()`, `model_normal()` and `light_material()` are called rather than inlined (each had two copies in `mesh_draw()`), and the results, and the RDP commands, are the same bit for bit (the golden captures of Bench = Mesh's 16-object steps match S3a's; Bench = Mesh draws everything flat). That holds although libdragon's `n64.mk` builds with `-ffast-math -ftrapping-math -fno-associative-math`, which leaves reciprocal math on, because nothing is reassociated, the VR4300 has no fused multiply-add for GCC to contract into, and each division in them is either the only one by its divisor (`1 / len` in `model_normal()`) or by a constant (rewritten to a multiply the same way wherever the code sits). A helper with several divisions by one variable would be a risk: inlined, GCC may share one reciprocal among them, and the rounding would depend on the call site.

### Smooth shading (Gouraud)

A smooth group's vertices are lit after the vertex cache has transformed them (`shade_records()` in `mesh.c`): `lighting_vertex()` (`lighting.h`) gives each vertex the terms `lighting_calculate()` adds up, ambient + sun diffuse + Blinn-Phong specular + the point lights' diffuse, and the light clamped to 0..1, as `lighting_calculate()` clamps it, times the base colour goes into the record's shade R G B (rdpq packs the four shade bytes into one word, so a component below 0 or above 1, from a negative or very bright light, would spill into its neighbour). The RDP interpolates it (`RDPQ_COMBINER_SHADE`, or `TEX_SHADE` times the texture); with fog, A carries the fog factor as for flat materials. The mode key includes the shading, so a flat and a smooth material in one mesh each get their own combiner.

- **Lighting space, chosen once per draw** (`lighting_vertex_setup()`, at the draw's first smooth group). When the model's 3×3 part is a rotation times a uniform scale (`mat4_from_srt()` with equal scales: equal column lengths and det = s³), the lights are taken into object space once: the sun and half vectors by Rᵀ, the point lights by M⁻¹. A vertex then uses its own unit normal and position as they are: no transform, no normalisation, and without point lights no square root or division. Any other matrix (non-uniform scale, shear, a mirror) lights in world space: each normal goes through the normal matrix and is normalised, each position through the model matrix, as the flat path does. In ares the forced world space (`mesh_debug_set_world_light()`, Bench = Shade variants 10 and 11) cost 38 % more `objects` time on 64 smooth spheres, 25 % more with four point lights.
- **Point lights** are culled once per draw: one whose sphere misses the object's world bounding sphere adds exactly 0 to every vertex and is left out. Each one that reaches costs a square root and a division per vertex in range.
- **Specular per vertex** (accepted in review: the S5 brief's per-group specular would look wrong on curved groups, whose averaged normal is meaningless). The highlight is evaluated at each vertex, with the half vector `lighting_calculate()` uses (sun direction plus the camera's view direction, normalised once per draw). `lighting_vertex()` raises n·h to the shininess by squaring it `lighting_spec_squarings(shininess)` times, a count taken once per draw into `LightVertex`: exactly `fast_pow_int()`'s product for a power of two, and for any other value the power of two below it (12 is lit as 8; below 2 the term is n·h itself, where `lighting_calculate()` gives 1). `LightConfig.shininess` should therefore be a power of two (the engine uses 8); `lighting_vertex_setup()` asserts it in debug builds, and `tests/host/test_lighting.c` documents the rounding.
- **Where the code sits.** `shade_records()` with the per-vertex loop is `ENGINE_HOT` in the mesh phase; the per-draw setup and the world-space loop are cold (`shade_records_cold()`, `lighting_vertex_setup()`): the mesh phase's share of the hot block had no room for them. The first smooth group of every draw therefore runs ~1.2 KB of cold code once (the setup), a fixed cost per smooth draw that ares does not show (Bench = Shade's 64 boulders, smooth against flat, measure it on the console). With the mesh phase covering 15.4 of the I-cache's 16 KB, where that code sits decides what it evicts: since Wave 5 WC8 the per-draw cold helpers are linked in the warm block at measured places, `lighting_vertex_setup` on the lines of libdragon's rarely-run buffer switch, which share no line with the rest of the mesh code ([HARDWARE.md](HARDWARE.md#cpu-caches-and-code-placement), "Warm code"). `LightVertex` (the per-draw lighting inputs and the lights in lighting space, 168 bytes) lives on `mesh_draw()`'s stack: nothing per-vertex is static.
- **Alpha without fog.** A smooth group's records take the shaded layout, and `fill_records()` writes A = 1 − `fog_calculate_factor(w)` for them as for fogged ones: with fog off that is a call per vertex that returns 0. Skipping it measured +32 bytes in the debug build's mesh phase (−4 in release), so it was not taken while the mesh phase is this full.
- **Override.** `mesh_set_shading_override(MESH_SHADING_FLAT)` draws every smooth material flat (read once per draw, release builds too; `mesh_get_shading_override()` reads it; every `scene_init()` puts it back to the game's default unless `SCENE_INHERIT_SHADING`): the demo's Lighting > Shading, the viewer's C-Right, Bench = Shade's flat variants, and every step of Bench = Mesh, which stays the flat reference (its spheres and its golden RDP captures, `docs/benchmarks/2026-12-03-p3-d45-mesh-rdplog-ares.csv`, keep their meaning).
- **Cost.** In ares, 16–64 smooth spheres took 13 % less `objects` time than the same spheres flat (a curved group lights each of its 72 vertices with a few dot products instead of each of its ~29 drawn triangles through `lighting_calculate()`), 19 % less with fog, 3 % more with four point lights. Console numbers: [BENCHMARKS.md](BENCHMARKS.md).

### Bench = Shade

Debug → Bench = **Shade**, or `make BENCH=1 BENCH_KIND=SHADE` (`src/scenes/bench_shade.c`, not part of All). 26 steps, `param = variant*1000 + objects`; a flat variant and its smooth twin draw the same mesh, the flat one through the shading override (smooth shading is measured here; Bench = Mesh draws everything flat):

| Variant | Drawn | Objects |
|---|---|---|
| 0 / 1 | spheres flat / smooth | 16, 32, 64 |
| 2 / 3 | the same with fog (Bench = Mesh's: near 600, far 2000) | 16, 32, 64 |
| 4 / 5 | the same with four point lights (radius 1000) reaching every vertex of every sphere | 16, 32, 64 |
| 10 / 11 | smooth spheres lit in world space (`mesh_debug_set_world_light()`), without and with the point lights: against 1 and 5 | 64 |
| 6 / 7 | `barrel.mesh` flat / as authored (smooth sides, flat caps) | 16 |
| 8 / 9 | `rock.mesh` (flat) / `boulder.mesh` (smooth): two different rocks, not an A/B | 16 |
| 9 / 12 | `boulder.mesh` as authored (one smooth group of 32 vertices) / drawn flat: a small smooth object's fixed cost per draw (the cold setup) against its flat twin | 64 |

The steps run interleaved (each object count's six sphere variants in turn, the world-space pair after the 64s, the boulder pair last). Loaded meshes are scaled to a bounding radius of 55 and loaded again every step after `mesh_placement_reset()`, as in Bench = Assets. Each step also prints

```
BENCH_SHADE_HDR,kind,step,param,mesh,status,override,world,fog,points,verts,tris,groups,curved,materials,smooth,shading
BENCH_SHADE,shade,<step>,<param>,<mesh>,<status>,<all_flat|material>,<world>,<fog>,<points>,...
```

(`shading` as in the viewer's `VIEWER` row). The kind sets the override, the world-space switch and the fog every step and puts them back (material, off, off) when the run leaves it.

## Alpha Blending

`RDPQ_BLENDER_MULTIPLY` in standard mode, colour and alpha from the prim colour. Used by translucent UI rectangles (the menu panel, HUD backdrops), the debug overlay's panel, the scene transition fade, and alpha-blended particles (additive ones use `RDPQ_BLENDER_ADDITIVE`, [PARTICLES.md](PARTICLES.md)). From `ui_rect()` in `ui_draw.c`:

```c
rdpq_set_mode_standard();
rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);        // src*alpha + dst*(1-alpha)
rdpq_set_prim_color(color);                      // e.g. RGBA32(0, 0, 0, 160)
rdpq_fill_rectangle(x0, y0, x1, y1);             // rectangles are safe in any mode
```

This blends with the existing framebuffer contents. Opaque rectangles use fill mode instead (faster); the scene fade and the colour grade are one such blended rectangle each over the whole screen (`postfx_draw_fade()`, `postfx_draw_grade()` in `postfx.c`). Meshes blend through their materials: [Transparency](#transparency-phase-3-s8).

## Transparency (Phase 3 S8)

**What it is for:** glass, water surfaces, ghosts, fading props: a mesh whose material lets what is behind it show through. A material has an opacity; `mesh_draw()` draws a translucent group blended with the framebuffer, tested against the Z-buffer without writing it, and the scene draws translucent objects after every opaque one, from the farthest to the nearest. A scene that uses none of it draws exactly as before: opaque groups make the same rdpq calls in the same order (Bench = Mesh's golden RDP captures check it), and shadows keep their pre-S8 depth treatment unless the scene opts in to decals ([Shadows: offset or decal](#shadows-offset-or-decal)).

### The API

One field makes a material translucent, `Material.transparency`: 255 − opacity, so that a zero-initialised material stays opaque. Write it with `MATERIAL_TRANSPARENCY(opacity)` (`mesh.h`), opacity 0 (invisible) to 255 (opaque), clamped to that range (300 is opaque, not a wrap); read the opacity back with `material_opacity()`.

| Where the material comes from | How to make it translucent |
|---|---|
| The builder (`mesh_add_material`) | `MATERIAL_FLAT(r, g, b, .transparency = MATERIAL_TRANSPARENCY(140))`, or the field in any designated initialiser |
| After `mesh_finalize()` | `mesh_set_material(mesh, i, mat)` with the new transparency (also keeps `Mesh.translucent` in step) |
| A runtime mesh | `"alpha": 140` in the material of `assets/meshes/<name>.json` ([MESH_SYSTEM.md](MESH_SYSTEM.md#the-source-format-assetsmeshesnamejson)); from Blender: a Blended material's Alpha, or the custom property `n64_alpha` |

`mesh_is_translucent(mesh)` says whether a finalized mesh has a translucent group with triangles; the draw order reads it.

**Build a `Material` with a designated initialiser** (or `MATERIAL_FLAT()` / `MATERIAL_TEX()`), never field by field on the stack: libdragon compiles with `-ftrivial-auto-var-init=pattern`, which fills every field not set with 0xFE, so such a material would draw at opacity 1 with unknown flags. `mesh_add_material()` and `mesh_set_material()` assert on unknown `flags` bits and name the cause.

```c
#include "../render/mesh.h"

static Mesh glass;

mesh_init(&glass);
int mat = mesh_add_material(&glass, MATERIAL_FLAT(70, 120, 245,
                                                  .transparency = MATERIAL_TRANSPARENCY(140)));  // opacity 140 of 255
// ... groups, vertices, triangles as for any mesh ...
mesh_finalize(&glass);

// Later: fade it
Material m = glass.materials[0];
m.transparency = MATERIAL_TRANSPARENCY(80);
mesh_set_material(&glass, 0, m);
```

### The draw order

A translucent group blends with what is already in the framebuffer and writes no depth, so whatever lies behind it must be drawn first. The engine orders per object, by the view depth of the object's position (its distance in front of the camera along the view direction):

| Scene kind | What to do | Where |
|---|---|---|
| Objects in `Scene.objects` (`scene_add_object`) | nothing: set `SceneObject.mesh` (the mesh the engine draws, or the one the object's `on_draw` draws). Every frame `scene_draw()` draws the visible opaque objects in their order, then the translucent ones from the farthest to the nearest (`SCENE_OBJ_TRANSLUCENT` marks an object that blends without a mesh; `SceneObject.sort_offset` nudges one's key) | [SCENE_SYSTEM.md](SCENE_SYSTEM.md#draw-order-phase-3-s8) |
| The engine's instance tables ([Drawing many objects](#drawing-many-objects)) | one call per frame, at the top of the scene's `on_draw`: `instance_order_back_to_front(scene_view_camera())` (or `instance_matrix_order_back_to_front()`), the call below on the engine's table | `src/render/instance.h` |
| A table of your own drawn by a pinned loop of your own | one call per frame, at the top of the scene's `on_draw`, with the frame's camera, `scene_view_camera()`: `draw_order_table(table, n, sizeof(entry), offsetof(entry, pos), offsetof(entry, mesh), scene_view_camera())` (`draw_order.h`). It moves the translucent entries behind the opaque ones, which keep their order (a grouping by texture survives), and sorts them back to front. It is CPU work only, legal while the frame records, and it is what `scene_draw()` does for scene objects. The pinned loop then draws the table as it stands | `src/render/draw_order.h` |

```c
#include "../render/draw_order.h"

typedef struct { vec3_t pos; vec3_t scale; const Mesh *mesh; } Prop;
static Prop props[32];
static int  prop_count;

// The scene's on_draw, before the loop that draws the props
static void my_draw(Scene *scene) {
    draw_order_table(props, prop_count, (int)sizeof(Prop), (int)offsetof(Prop, pos),
                     (int)offsetof(Prop, mesh), scene_view_camera());
    // ... floor, shadows, then the props in table order ...
}
```

Sort in the draw, not in `on_update`: the view camera is only final once `scene_update()` has run `camera_update()` after `on_update`, and calling `camera_update()` yourself in `on_update` runs a follow camera's smoothing and collision twice in the frame.

**A table and scene objects in one scene.** The table draws in the scene's `on_draw`, which runs before the scene's objects: the table's translucent entries are then drawn before every opaque scene object, and an opaque scene object behind them paints over them (it passes the Z test, since glass writes no depth). Two ways out: make the translucent things scene objects (the scene draws them after all its opaque objects; costs a scene object and an `on_draw` call each, and the objects' loop is pinned, their callbacks are not unless you pin them), or draw the table's translucent tail from `on_post_draw`, which runs after the objects (costs a second, unpinned loop over those entries; the colour grade then needs `grade_set_deferred()`, [SKY.md](SKY.md)).

The sort is an insertion sort, stable (equal depths keep their order), started from last frame's order. `draw_order_table()` first makes one pass over the table, reading each entry's mesh pointer and, for a translucent entry, its position, and stops there when the table is already in order; otherwise it builds and applies the new order. Each entry costs its own cache lines (two for a 32-byte entry whose position and mesh pointer sit in different lines) plus its `Mesh`'s first line, which `Mesh.translucent` shares with `draw` so the scan does not follow `draw` into the geometry block. How often a frame ends after the scan depends on the camera: in Bench = Alpha's slow pan 1 to 2 entries change place on an average frame, in its orbit about 5. `draw_order_back_to_front()` and `draw_order_sort()` are the pure parts, host-tested in `tests/host/test_draw_order.c`; the scene's own order, `scene_order_objects()`, in `tests/host/test_scene.c`. Particles are drawn after every object (post-draw), alpha-blended ones first, and are not sorted against meshes ([PARTICLES.md](PARTICLES.md)).

**A mesh that mixes opaque and translucent groups** (a lantern: a frame and its glass) is one translucent object: it is drawn in the translucent pass, back to front with the others, and its groups in their own order. Put its opaque groups first (`tools/mesh_build.py` notes an opaque group after a translucent one): they write depth, so its glass is then blended over them correctly. Its opaque parts do not hide translucent objects drawn before it that lie behind them, which is right, but they also paint over translucent objects drawn before it that lie *in front of* them where the objects' ordering keys disagree with their geometry (overlapping objects, below).

**Debug check.** Debug builds log, once each, an opaque draw between two translucent ones within a frame (`mesh_draw: an opaque mesh was drawn between two translucent ones`) and a translucent draw nearer than the one before it by more than `MESH_ORDER_CHECK_SLACK` (`mesh_draw: translucent meshes drawn front to back`): a table never given to `draw_order_table()`, an object drawn outside the scene's list, or an order computed once while the camera moves. Its key is the view depth of each draw's model translation. It cannot see an object whose key is not that (`SceneObject.sort_offset`, an `on_draw` that draws away from `obj->position`), so `scene_draw()` turns the depth comparison off while its own ordered list draws (`mesh_debug_set_ordered()`); nor the order of groups within one mesh; nor a translucent object followed only by opaque draws. Bench = Alpha's unsorted orbit step triggers the second message on purpose.

### How it is drawn

`mesh_draw()` keeps its inline mode block for opaque groups; a translucent (or decal) group's mode is set by a cold helper, `set_mode_special()` in `mesh.c`, once per change of material within a draw. Colour comes from the same sources as the opaque combiners; alpha is the material's opacity, carried in the env colour, times the texel's alpha for textures:

| Material | Combiner (colour, alpha) | Blender | Cycle mode |
|---|---|---|---|
| flat colour | prim (the lit colour), env | `RDPQ_BLENDER_MULTIPLY` | 1-cycle |
| smooth (Gouraud) | shade (the per-vertex lit colour), env | multiply | 1-cycle |
| textured, RGBA16 or CI4 | texel × prim (or shade), texel alpha × env | multiply | 1-cycle |
| any of these with fog | as above; fog reads shade alpha, never the combiner's | fog, then multiply | **2-cycle**: half the RDP's pixel rate for those triangles |

Bench = Alpha draws every row of this table, the fog one with flat, CI4-textured and smooth meshes, with the RDP validator clean in ares.

- Z is tested, not written (`MESH_TRANSLUCENT_Z_WRITE`): what lies behind a pane can still be drawn, and the sort keeps it from being drawn after it.
- **Alpha cut-out is ignored on a translucent material:** a texel of alpha 0 blends to nothing anyway (the tree's background, Bench = Alpha's textured steps), no depth is written, and in 2-cycle mode the RDP's alpha compare is unreliable (libdragon's validator flags it). Set the opacity back to 255 and the cut-out applies again; `tools/mesh_build.py` notes the combination.
- The blend is the standard one (colour × a + framebuffer × (1 − a)). The RDP's additive blend overflows (wraps to black) and is not offered for meshes ([PARTICLES.md](PARTICLES.md), "Known limits").
- Front faces only, as for opaque meshes: a closed translucent box shows its near faces. A two-sided pane is two culled groups, one per side, ordered so that each side's faces come in back-to-front order for the camera on that side (`assets/meshes/glass_panes.json`: three parallel panes, their fronts far to near, then their backs near to far).

### Limits

- **Sorting is per object, by its position:** two translucent objects that overlap in depth (intersecting, or a small one inside a large one) can be drawn in the wrong order for part of the picture. Put an object's origin at its centre, split large translucent objects, or set `SceneObject.sort_offset`.
- **Within a mesh the groups draw in their order** (above); a closed translucent mesh is fine because its back faces are culled.
- **A table and scene objects in one scene:** the table's translucent entries come before the scene's opaque objects (above).
- **No translucent shadows:** a projected shadow of a translucent mesh is as dark as an opaque one's.
- **Fog with translucency costs the 2-cycle mode** on the RDP (measured in Bench = Alpha's fog step); smooth and textured translucent materials stay 1-cycle.
- **Each change of translucent material within a draw is a mode change** through a cold call (the mesh phase of the I-cache has no room for a second inline block, so the call's code is fetched from RDRAM each time): a mesh whose groups alternate between several translucent materials pays it per change (the glass panes: six special mode sets per draw, the decal plate's included).

### What you can configure

| Name | Where | Default | Effect |
|---|---|---|---|
| `Material.transparency` (`MATERIAL_TRANSPARENCY(opacity)`) | `mesh.h`; JSON `alpha` | 0 (opaque) | the material's opacity |
| `SceneObject.mesh` | `scene.h` | NULL | the mesh the object draws: a translucent one puts the object in the sorted pass |
| `SCENE_OBJ_TRANSLUCENT` | `scene.h` | off | the same for an object that blends without a mesh |
| `SceneObject.sort_offset` | `scene.h` | 0 | world units added to the object's sort key (positive: drawn earlier) |
| `draw_order_table(..., pos_offset, mesh_offset, cam)` | `draw_order.h` | — | which field of a table entry is the sort position, and the camera |
| `MESH_TRANSLUCENT_BLENDER` | `mesh.h` | `RDPQ_BLENDER_MULTIPLY` | the blend formula |
| `MESH_TRANSLUCENT_Z_WRITE` | `mesh.h` | `false` | whether translucent groups write depth |
| `MESH_ORDER_CHECK_SLACK` | `mesh.h` | 0.5 | world units of misorder the debug check tolerates |

### Bench = Alpha

Debug → Bench = **Alpha**, or `make BENCH=1 BENCH_KIND=ALPHA` (`src/scenes/bench_alpha.c`, not part of All). 16 steps, `param = variant*1000 + objects`, in this order: the decal views (9016), the orbit pair (7032, 8032), then 8, 16 and 32 boxes as opaque / unsorted / sorted, then variants 3 to 6 at 32.

| Variant | Drawn |
|---|---|
| 0 | tinted boxes, opaque (the baseline; the order helper runs and finds nothing to sort) |
| 1 / 2 | the same boxes translucent (opacity 140), in the grid's order / sorted every frame |
| 3 | sorted, with fog (2-cycle): flat boxes, CI4-textured tree boxes and smooth icosahedra in turn |
| 4 | sorted, no fog: tree boxes (CI4, cut-out texels), crate boxes (RGBA16), smooth icosahedra in turn |
| 5 | the sorted boxes as `Scene.objects` with `SceneObject.mesh` set: the scene's automatic order (`scene_order_objects()`, timed through `scene_order_ticks()`), drawn by the engine's pinned object loop (until Wave 5 WC8 by an unpinned `on_draw` of the kind's: the step's numbers before and after differ by that) |
| 6 | sorted: opaque pillars and `glass_panes.mesh` (a loaded mesh with an opaque base, a decal brass plate on it and translucent panes), alternating |
| 7 / 8 | 32 boxes with the camera circling once per step (the order changes all the time), sorted / unsorted |
| 9 | decals: 16 pillars on the floor and their projected shadows in the decal mode (`floor_shadow_decal()`), three held views (far grazing, near grazing, steep and near) |

The kind follows the table recipe above: it keeps its own table and orders it at the start of every frame's draw (the benchmark's `BenchKindOps.draw` hook) with `scene_view_camera()`, timed, then hands the new order to the scene. Each step also prints

```
BENCH_ALPHA_HDR,kind,step,param,objects,translucent,sorted,fog,orbit,frames,sort_us,sort_max_us,sort_first_us,reordered,reordered_max,objects_us,cpu_avg_ms,rdp_busy_ms
```

`sort_us` / `sort_max_us`: the order's time per measured frame (average, worst); `sort_first_us`: the first order of the step, from the grid's; `reordered`: entries that changed place per frame (−1 for the scene's order, which does not count them). In ares (indicative only; the console decides), at 32 entries: the scan of an all-opaque table takes 43 µs; with 32 translucent entries the order averages 91 µs on the slow pan (worst 200 µs, on frames that reorder) and 115 µs on the orbit; the scene's own order over 32 `Scene.objects` 130 µs (an object's flags, mesh and position sit on three different lines of its 80-byte `SceneObject`). Almost all of it is D-cache misses: ares charges about 1 µs per entry for each cache line the scan touches. Lay a table entry out so its mesh pointer and position share one 16-byte line (Bench = Alpha's `AlphaEntry`: that took the 32-entry order from 105 to 91 µs and the orbit from 124 to 115 µs); moving the translucency flag from the draw header into `Mesh` beside `draw` changed nothing measurable in ares (the bench's few meshes stay cached). 32 translucent boxes take 0.5–0.65 ms more CPU than opaque ones, in the object loop (the drawing), not in the order. The fog step (flat, CI4 and smooth glass with fog) took 11.8 ms of CPU against 11.7 ms for the textured step without fog and 9.4 ms for flat glass without fog: different content, so it does not isolate fog; the first S8 run, fog on the same flat boxes, measured 1.0 ms. Console figures: [BENCHMARKS.md](BENCHMARKS.md).

## Decals (Phase 3 S8)

**What it is for:** a surface drawn on another one in the same plane: shadows on the floor, a poster on a wall, a scorch mark. Drawn at the same depth, two coplanar surfaces Z-fight: the 16-bit Z-buffer cannot tell which is in front, and the result flickers with the camera. The RDP's **decal Z mode** (`ZMODE_DECAL`) passes a pixel only where its depth matches what the Z-buffer holds, within the two surfaces' depth slopes (about eight times the larger per-pixel depth change), and writes no depth: the decal shows exactly where the surface under it was drawn and nowhere else, without an offset.

### The API

| What | How |
|---|---|
| A decal group in a mesh | `.flags = MATERIAL_DECAL` in its `Material` (JSON: `"decal": true`; Blender: the custom property `n64_decal`); draw it after the surface it lies on (later in the same mesh, or a later object) |
| Shadows | a scene's choice, `LightConfig.shadow.depth_mode` (below): lifted (the default) or decals (`floor_shadow_decal(&scene->lighting)`) |

```c
Material poster = MATERIAL_TEX(slot, .flags = MATERIAL_DECAL);   // drawn where its depth matches the wall's
```

A decal can be translucent too (a stain): both apply, the decal Z mode and the blend. Bench = Alpha draws one: the brass plate on `glass_panes.mesh`'s stone base.

### Shadows: offset or decal

Each scene chooses how its blob and projected shadows meet the surface under them, in `ShadowConfig` (`lighting.h`, part of `LightConfig`):

| `depth_mode` | The shadow | Shows | Requires | Set by |
|---|---|---|---|---|
| `SHADOW_DEPTH_OFFSET` (default) | lifted `offset` (0.01) above `floor_y`, the standard Z test | over whatever lies below it: the floor, another surface, or nothing (past the floor's edge, a scene without a floor) | nothing; it is the pre-S8 behaviour, bit for bit | `lighting_init()` (`offset` `SHADOW_OFFSET_DEFAULT`, `depth_bias` 0) |
| `SHADOW_DEPTH_DECAL` | in the plane `floor_y`, its depth plus `depth_bias`, the decal Z mode | only where a surface in that plane, whose depth carries the same bias, was drawn before it: not past the floor's edge, not in the hole the near-plane rejection leaves in the floor | a surface at `floor_y` drawn before the shadows with depth bias `depth_bias`: floor.c's floor (`FLOOR_Y`, `FLOOR_Z_BIAS`) | `floor_shadow_decal(LightConfig *)` (`floor.h`): mode, `floor_y = FLOOR_Y`, `offset` 0, `depth_bias = FLOOR_Z_BIAS` |

The shadow code applies `offset` and `depth_bias` as they are set and takes only the Z mode from `depth_mode` (no branch in the drawing code), so set them together with the setters above. In the decal mode, debug builds log once when the values cannot meet floor.c's floor (another plane, a lift, another bias): a scene whose ground is its own mesh then has to draw it at `floor_y` with that bias, or no shadow shows.

The Showcase, the Legacy scene and the viewer draw floor.c's floor and opt in to decals (one line each); Bench = Alpha's decal step does too. Every other scene, Bench = Shadows included, draws its shadows as before S8.

What the decal mode changes on screen (Bench = Alpha's decal step, the same frames with lifted and with decal shadows, compared pixel by pixel in ares):

| View | Pixels that differ | What they are |
|---|---|---|
| steep and near (the depth slope near zero, the decal test's least room) | 0 | — |
| near and grazing | 1,986 (window pixels, 2× scaled) | shadows that were drawn past the floor's far edge and in the hole the near-plane rejection leaves in the floor near the camera, over the background: gone |
| far and grazing | 88 | mostly shadow past the floor's far edge (gone); about two RDP pixels at one shadow's edge on the far floor, most likely where the floor's depth is clamped (below) |

No Z-fighting in any view, in either mode.

### Limits

- **Coplanar only.** A decal must lie in the plane of what it is drawn on, with a depth computed the same way: decal shadows add the floor's bias. An object standing on the floor is not coplanar with it (it meets it along a line), so the floor keeps `FLOOR_Z_BIAS` for them.
- **It needs a surface under it, drawn first.** Where nothing was drawn a decal draws nothing. In a table-driven scene, the grouping by texture (`texture_order_table()`, [TEXTURES.md](TEXTURES.md)) can move a decal object ahead of its surface: keep a decal in the same mesh as its surface (groups draw in their order), or keep decal objects out of the grouping (a tail of the table that is not reordered).
- **Far away the floor's depth is clamped:** past about 1,340 units its biased depth exceeds 1.0 and each vertex is clamped, so a floor triangle and a shadow triangle across that distance interpolate slightly different depths and a pixel at a shadow's edge can fail the test there.

### What you can configure

| Name | Where | Default | Effect |
|---|---|---|---|
| `Material.flags` `MATERIAL_DECAL` | `mesh.h`; JSON `decal` | off | a decal group |
| `MESH_DECAL_ZMODE`, `MESH_DECAL_Z_WRITE` | `mesh.h` | `ZMODE_DECAL`, `false` | the Z mode of decal groups, and whether they write depth |
| `ShadowConfig.depth_mode`, `.offset`, `.depth_bias` | `lighting.h` | OFFSET, `SHADOW_OFFSET_DEFAULT` (0.01), `SHADOW_DEPTH_BIAS_DEFAULT` (0) | how shadows meet the surface under them; `floor_shadow_decal()` sets the decal values |
| `FLOOR_Z_BIAS` | `floor.h` | 0.005 | the floor's depth bias, which decal shadows share |

`rdpq_mode_zmode()` is marked preview at this libdragon pin (each use warns, and CI fails on warnings): its two uses silence the warning locally; the decal Z mode itself is plain RDP hardware.

## Material effects (Phase 3 S11b)

**What they are for:** surfaces that move or hold detail without more geometry. A textured material can have *effects*:

| Effect | For | How the RDP does it |
|---|---|---|
| **repeat** | a texture tiled across a large surface (a floor, a wall, a field) | the tile wraps at the texture's size (its mask); every effect material repeats |
| **scroll** | water, lava, clouds, a conveyor belt, a waterfall | the tile's origin moves with the engine's effect clock: the same texels, no vertex rewritten, no reload |
| **detail texture** | close-up grain on a magnified texture; with both scrolling, two layers of water sliding over each other | a second texture on TILE1 at its own scale (and scroll), multiplied over the first in the RDP's 2-cycle mode |
| **mipmaps** | ground and walls that run into the distance without shimmering | the sprite's mip levels on TILE0.., the RDP picks and blends two levels per pixel (trilinear), 2-cycle mode |
| **flipbook** (Phase 4 X1) | an animated surface: a screen, a sign, fire in a grate, a waterfall's frames, caustics | the texture is a sheet of equal frames, resident whole; TILE0 is pointed at the frame the effect clock shows: no load per frame, no vertex rewritten ([Flipbooks](#flipbooks-phase-4-x1)) |

A material without effects draws exactly as before: its groups take the same path, with the same RDP commands (Bench = Mesh's golden captures), and none of this code runs. An effect material's groups go through the cold mode helper (as translucent and decal groups do) and through a cold bind at each draw; the per-triangle code is unchanged.

### The API

`MaterialFx` (`mesh.h`, 16 bytes) holds a material's effects; build it with `MATERIAL_FX_DEF(...)` (every field not named at its default: no scroll, no detail, no mipmaps, no flipbook) and add the material with `mesh_add_material_fx()` instead of `mesh_add_material()`. The record is copied; `mesh_finalize()` puts it in the mesh's geometry block after the materials. Build it with `MATERIAL_FX_DEF(...)`, as a `Material` with its initialisers: a record filled field by field on the stack holds the toolchain's 0xFE pattern in every field not set (a scroll of −258 units in each rate), and debug builds assert on its unknown flags with that advice.

| Field / call | Meaning |
|---|---|
| `.scroll_s`, `.scroll_t` | the base texture's scroll, in `MATERIAL_FX_RATE(texels_per_second)`: 1/16 texel per second, rounded to the nearest (halves away from zero, as `tools/mesh_build.py` rounds a file's rates, host-tested) and clamped to ±2047.9 (the tool refuses such a rate) |
| `.detail_slot` | the detail texture's slot; −1 (the default): none |
| `.detail_scale` | detail texels per base texel as a power of two, −10..5: 2 means four detail texels per base texel (a 32×32 detail repeats every 8 base texels) |
| `.detail_scroll_s`, `.detail_scroll_t` | the detail's scroll, in its own texels per second |
| `.flags` `MATERIAL_FX_MIPMAP` | draw the base texture's mip levels (its sprite built with `--mipmap BOX`) |
| `.flip_grid`, `.flip_fps` | a flipbook (Phase 4 X1): the base texture is a sheet of `MATERIAL_FX_GRID(cols, rows)` frames (1..16 each: constants outside that range stop the build, run-time values are clamped and logged once) shown at `flip_fps` frames a second (1..255; 0: none), row by row, looping ([Flipbooks](#flipbooks-phase-4-x1)) |
| `mesh_add_material_fx(mesh, mat, &fx)` | adds a textured material with effects; returns its index |
| `mesh_set_material_fx(mesh, i, mat, &fx)` | replaces a material and its effects, before or after `mesh_finalize()`, on a material added with effects (its record's room is reserved at finalize); false otherwise |
| `mesh_material_fx(mesh, i)` | the record a material draws with, or NULL |
| `mesh_material_slot(mesh, i)` | the slot a material draws its texture from (an effect material's drawn copy carries its record's handle in `texture_slot`) |
| `material_fx_time_pause(bool)`, `material_fx_time_set(t)`, `material_fx_time()` | the effects' clock (below; `material_fx.h`) |

A runtime mesh sets them in its JSON material: `"scroll": [s, t]`, `"detail": {"texture", "texture_size", "scale", "scroll"}`, `"mipmap": true`, `"repeat": true` (a repeating texture with no other effect); `tools/mesh_build.py` checks them ([MESH_SYSTEM.md](MESH_SYSTEM.md#the-source-format-assetsmeshesnamejson)).

**Scrolling water:**

```c
#include "../render/mesh.h"

#define WATER_SLOT 9                                  // the game's slot plan: rom:/fx_water.sprite loaded there

static Mesh pond;

static void pond_build(void) {
    mesh_init(&pond);
    int water = mesh_add_material_fx(&pond, MATERIAL_TEX(WATER_SLOT, .transparency = MATERIAL_TRANSPARENCY(200)),
                                     &MATERIAL_FX_DEF(.scroll_s = MATERIAL_FX_RATE(5), .scroll_t = MATERIAL_FX_RATE(1.5f)));
    mesh_begin_group(&pond, water);
    // ... a quad (or a grid) facing up, texture coordinates in texels:
    //     0..128 across repeats a 32-texel texture four times ...
    mesh_end_group(&pond);
    mesh_finalize(&pond);
}
```

**A detail texture over it, scrolling the other way** (two-layer water; both textures CI4 or both not):

```c
#define RIPPLE_SLOT 10

static const MaterialFx two_layer = MATERIAL_FX_DEF(
    .scroll_s = MATERIAL_FX_RATE(5), .scroll_t = MATERIAL_FX_RATE(1.5f),
    .detail_slot = RIPPLE_SLOT, .detail_scale = 2,                    // four ripple texels per water texel
    .detail_scroll_s = MATERIAL_FX_RATE(-9), .detail_scroll_t = MATERIAL_FX_RATE(6));
// mesh_add_material_fx(&pond, MATERIAL_TEX(WATER_SLOT), &two_layer);
```

**Mipmaps on a ground texture:** build the sprite with its levels (`assets/ground.mksprite`: `--format CI4 --mipmap BOX`), then

```c
int ground = mesh_add_material_fx(&field, MATERIAL_TEX(GROUND_SLOT),
                                  &MATERIAL_FX_DEF(.flags = MATERIAL_FX_MIPMAP));
```

Changing an effect at run time (the demo's Environ → Water FX turns the path's mipmaps off and on):

```c
MaterialFx fx = *mesh_material_fx(&field, 0);
fx.flags = mipmaps_on ? MATERIAL_FX_MIPMAP : 0;
Material mat = field.materials[0];
mat.flags &= (uint8_t)~MATERIAL_FX;            // the builder sets that flag itself
mesh_set_material_fx(&field, 0, mat, &fx);
```

A record that changes makes the bind set every effect material's tiles again in that frame (the tile cache below keys on a generation that any record change bumps); the same record written again, as when a material is read back and tinted (`mesh_set_material()` on a copy of `mesh->materials[i]`, the demo's LOD tints), changes nothing and costs nothing.

### Flipbooks (Phase 4 X1)

**What they are for:** a mesh surface that plays frames, as billboards and particles already do with sheets ([SPRITE_ANIM.md](SPRITE_ANIM.md)): a monitor, a sign, flames in a grate, a waterfall or caustics drawn as frames. The material's texture is a sheet of equal frames in a grid; the mesh's texture coordinates span **one frame** (0..frame width × 0..frame height); the effect clock picks the frame.

```c
#include "../render/mesh.h"

#define SCREEN_SLOT 11      // a 64x32 CI4 sheet of 4x2 frames of 16x16 (rom:/screen.sprite, loaded there)

static Mesh monitor;

static void monitor_build(void) {
    mesh_init(&monitor);
    int screen = mesh_add_material_fx(&monitor, MATERIAL_TEX(SCREEN_SLOT),
                                      &MATERIAL_FX_DEF(.flip_grid = MATERIAL_FX_GRID(4, 2), .flip_fps = 8));
    mesh_begin_group(&monitor, screen);
    // ... the screen's quad, texture coordinates 0..16 x 0..16: one frame ...
    mesh_end_group(&monitor);
    mesh_finalize(&monitor);
}
```

- **How it is drawn.** The sheet is bound whole through the TMEM owner like any effect material's texture (one load a frame at most, whatever frame shows), and TILE0 is set at the frame: its TMEM address moved to the frame's first texel (rows down by the frame's height times the sheet's TMEM row pitch, across by its width), the sheet's row pitch kept, the tile's size the frame's. A frame of power-of-two size repeats within itself (a scroll on the same material scrolls within the frame); any other size is clamped at the frame's edges, so no texel of a neighbouring frame shows, bilinear filtering included. The tiles are set once per material and frame (the effect's tile cache keys on the clock's time), in the cold tile code (`fx_set_flip_tile()`, `texture_fx.c`); the frame is `material_fx_flip_frame()` and its place `material_fx_flip_at()` (pure, `material_fx.c`, host-tested: 60 and 30 FPS show the same frame at the same moment).
- **What the grid must be.** It divides the sheet exactly; with more than one column a frame must start on a TMEM word (8 bytes: its width a multiple of 16 texels in a 4-bit format, 8 in an 8-bit one, 4 in a 16-bit one); with more than one row a frame's height must be even (TMEM interleaves odd rows, so a tile starts on an even one); the sheet must fit TMEM whole (texture.h's sheets larger than TMEM are bound a part at a time, which this does not do). A grid that breaks a rule draws the whole sheet, and the log says which rule and what it asks for, once per rule (`texture_fx: slot 11 (64x32, 4-bit) as a flipbook of 8 x 1 frames: a frame 8 texels wide does not start on 8 bytes of TMEM ...`; `material_fx_flip_at()` returns the reason, host-tested).
- **Combinations.** With scroll (within the frame) and a detail texture: yes. With mipmaps: the mipmaps are dropped at `mesh_add_material_fx()` (logged once; each level's frame would have to start on a TMEM word too). RGBA32 materials draw without effects ([TEXTURES.md](TEXTURES.md#how-the-drawers-use-them)).
- **Mesh files.** The record's two former reserved bytes hold the grid and the rate; MSH1 files still require them zero (`mesh_load.c`), so a runtime mesh cannot ask for a flipbook yet: `tools/mesh_build.py` and the loader need a key for it (a later stage). Build such a material in C. A loaded mesh's material takes one after `mesh_load()` through `mesh_set_material_fx()` only when the file gave that material an effect, so that its record exists (`"repeat": true` is enough; the material's other effects go into the same record): on a plain material the call asserts (debug builds) and returns false, as for any effect (host-tested in `test_material_fx.c`, `test_fx_flipbook`).
- **Cost:** what a scrolled material costs (the tiles once per material and frame, the mode bits per draw): Bench = Formats' variant 24, in ares +25 µs per draw against the same boxes with a plain CI4 material (S11b's scroll: +25 µs in ares, +18 µs on the console), one upload a frame for the sheet; **to be measured on the console**.

### The effects' clock

Every scroll runs on one engine-wide clock (`material_fx.h`), kept in fixed point (2⁻³² s units, built from each frame's `dt` by its bits, without a float-to-integer conversion: the S7a rule), so a scroll is at the same position at 60 FPS, at 30 FPS and over uneven frames (host-tested: 600 frames of 1/60 s, 300 of 1/30 s and a mix with hitches reach the same clock and the same tile origin), and its position, rate × time modulo the texture's size, is exact however long the game runs and wraps at the texture's period with no jump.

| When | The clock |
|---|---|
| every frame | `scene_update()` advances it by the frame's `dt`, before `on_update`: the same `dt` every other motion gets (the engine caps it after a hitch, `ENGINE_MAX_DT`) |
| a scene starts or is reset | `scene_init()` sets it to 0 and running: a scene's water starts from its authored position, and a reset shows the same picture |
| the Start menu is open | it runs if the scene keeps updating (the demo's scenes do: water flows while the menu is open, as particles and physics move) |
| the game pauses its world | `material_fx_time_pause(true)`, and `false` on resume: every scroll stands (the demo's Water FX = Still) |
| a game saves a scene's state | `material_fx_time()` / `material_fx_time_set()` |

The RDP takes a tile's origin in quarter texels (SET_TILE_SIZE's 10.2 fixed point), so a slow scroll moves in quarter-texel steps: under about 15 texels per second the step shows on a texture magnified to several pixels per texel. Changing a rate moves the texture to where the new rate puts it at the clock's time (a jump unless the clock is at 0): change rates while the surface is out of view, or keep two materials.

### How it is drawn

- **Routing.** `mesh_add_material_fx()` marks the material `MATERIAL_FX` and `mesh_finalize()` writes, in its drawn copy's `texture_slot`, a handle to its record (on the console the record's physical address, ≥ 0x400, never a slot). The mode key's flags send its groups to the cold mode helper (`set_mode_special()`, unchanged: it sets the textured mode as for any special material) and `texture_bind()` sends the handle to the effects' bind (`texture_fx.c`); the hot loop and the triangle formats are untouched.
- **The bind** binds the base texture through the TMEM owner (and the detail beside it, `tmem_bind_pair()`; mip chains as one entry: [TEXTURES.md](TEXTURES.md#mip-chains-and-pairs-phase-3-s11b)), sets TILE0 (TILE0.. for mip levels: shift k, the origin divided by 2ᵏ) with the wrap masks and the scroll origin, TILE1 for the detail (shift −scale), then the mode bits: the detail combiner, `rdpq_mode_mipmap(MIPMAP_INTERPOLATE, levels − 1)`, the TLUT mode. The tiles are set once per material and frame: while nothing else touches TMEM or TILE0 (the owner's `tile` reads `TMEM_KEY_EFFECT`), the same record at the same clock time finds them in place, so each later draw of it sends only the mode bits that `mesh_draw()`'s mode reset cleared. A scrolled texture is the same resident texture with another tile origin: **no upload per frame beyond the plain material's** (Bench = Material: 1 upload of 544 bytes per frame for 16 or 32 boxes, plain or scrolled).
- **Combiners** (`mesh_combiners.h`): a detail material's first cycle is base × detail (TEX0 × TEX1), the second lights it as a textured material is lit (× the prim colour flat, × shade smooth or fogged; alpha × the opacity when translucent). A detail texture is multiplied: white leaves the base as it is, darker darkens it, so author detail textures bright (`assets/fx_ripple.png` is mostly white with darker lines). Mipmaps keep the textured combiner, and libdragon adds the level blend as the first cycle.
- **LOD.** The RDP computes each pixel's level from the texture coordinates' screen derivatives after the perspective divide; the CPU path's records carry S, T and 1/W as for any textured triangle, so nothing changes in them. Checked in ares by Bench = Material's field steps: the far quarter of the picture loses 55 % of its pixel-to-pixel contrast with mipmaps (the speckle of a minified texture is gone) while the near part, magnified, is unchanged (level 0 in both).
- **Tiles past TILE0.** libdragon's automatic sync tracks only TILE0 for triangles; the bind marks the other tiles it uses in libdragon's tracking (`__rdpq_autosync_use()`), so the next change of TILE1.. gets its `SYNC_TILE` ([TEXTURES.md](TEXTURES.md#mip-chains-and-pairs-phase-3-s11b)).
- **Fog in 2-cycle mode.** libdragon puts a lone fog formula in the blender's second pass in 2-cycle mode, where the RDP reads the fog factor (shade alpha) from the next pixel (a hardware bug its validator warns of). For an opaque detail or mipmapped material with fog the bind adds a pass-through second pass (`BLENDER_PASS_THROUGH`: the colour × 0 + the colour × 1, no framebuffer read), which keeps fog in the first. A translucent material's blend is that second pass anyway. A side effect: with a blender formula set, libdragon's mode code switches the material's Z mode from opaque to transparent (`rsp_rdpq.inc`, the Z-mode switch after the combiner: standard Z mode follows `SOM_BLENDING`). Without RDP anti-aliasing, which the render path does not enable, the two Z modes draw the same; a game that enables RDP anti-aliasing should look at opaque fogged detail and mipmapped materials again.
- **A base the owner cannot place** (a sheet bound in parts, RGBA32, a sprite with sampling parameters of its own): the material is drawn without its effects through `texture_bind()`'s whole-sprite path (`rdpq_sprite_upload()`), after the bind has put back the textured combiner and cleared the fog pass an earlier detail group of the same mode left (else libdragon's RSP asserts "Interpolated mipmap cannot work with a custom 2-pass combiner" when that sprite has mip levels, which `rdpq_sprite_upload()` turns on). The tiles such a sprite's levels take are marked in libdragon's autosync too. Bench = Material's variant 14 (debug ROMs) draws exactly this: boxes with two-layer detail sides and a top whose texture has mip levels and texparms of its own.

### Which combinations work

**Drawn** means drawn by Bench = Material with the RDP validator on (its variant in brackets) or by the demo (the Legacy scene's pond and path, the validator off); **expected** means the code path is the same as a drawn cell's and nothing in it depends on the column, but nothing ships that draws it yet; **dropped** is checked by the host tests.

| | Flat lit | Smooth | Fog | Translucent | Decal | Alpha cut-out |
|---|---|---|---|---|---|---|
| **Repeat / scroll** (1-cycle) | drawn (1, 2, 6, 11) | expected | drawn (9) | expected | expected | expected |
| **Detail** (2-cycle) | drawn (3, 13) | drawn, translucent (5; the pond) | expected (fog kept in the first blender pass) | drawn (5; the pond: blend in the second pass) | expected | dropped |
| **Mipmaps** (2-cycle) | drawn (7, 12; the path) | expected | drawn (10) | expected | expected | dropped |
| **Detail + scroll on both** | drawn (4) | drawn, translucent (5; the pond) | expected | drawn (5; the pond) | expected | dropped |
| **Mipmaps + scroll** | expected | expected | expected | expected | expected | dropped |
| **Mipmaps + detail** | the detail is dropped: libdragon's mode API has no combiner for both (the level blend takes the first cycle the detail needs) |||||| 
| **Flipbook** (1-cycle; Phase 4 X1) | drawn (Bench = Formats 24) | expected | expected | expected | expected | expected |
| **Flipbook + mipmaps** | the mipmaps are dropped (each level's frame would have to start on a TMEM word too) ||||||

"Dropped" means: `mesh_add_material_fx()` drops that part and keeps the rest, and debug builds log it once (`mesh_add_material_fx: ...`); `tools/mesh_build.py` refuses the combination in a mesh file. Other cases that draw without what cannot be drawn, each logged once by the bind (`texture_fx: ... (logged once)`), never garbage: a detail slot that is empty, a detail and a base not both colour-indexed (one TLUT mode for both tiles), a pair that never fits TMEM, a base sprite the owner cannot place (a sheet bound in parts, RGBA32, texparms of its own: drawn plain), a sprite without mip levels under `MATERIAL_FX_MIPMAP`, a side that is not a power of two (clamped there, not repeated or scrolled). Effects on an untextured material, or a mesh file's textured material whose texture does not resolve, are dropped whole.

Every step of Bench = Material was drawn with the RDP validator on in ares, in two runs (the water steps, then the ground, field and fallback steps): no validator warning or error (only the `VI WARNING` lines the validator's own timing causes, D18).

### Limits

- Every texture an effect uses repeats, so its sides must be powers of two (up to 256).
- A mip chain is at most what mksprite makes of a texture that fits TMEM with its levels: 32×32 CI4 has 4 levels in 736 bytes; 64×32 RGBA16 has none (its first level fills TMEM). At most 7 levels are drawn (TILE7 is libdragon's).
- The detail and the base must fit TMEM together (two 32×32 RGBA16 fill it; two CI4 take 1 KB and two palette blocks) and be both colour-indexed or neither.
- Scroll positions are quarter texels on the RDP; rates ±2047.9 texels per second in 1/16 steps.
- Texture coordinates stay within the RDP's ±1024 texels, so a repeated texture spans at most 2048 texels of one triangle's range (the ground strip: 128 × 512).
- **2-cycle mode halves the RDP's pixel rate** for the triangles that use a detail or mipmaps (the RDP's specification). Measured on the console with Bench = Material's field steps: a full screen of ground takes the RDP 3.66 ms in 1-cycle mode and 4.38 ms mipmapped or with a detail texture, +0.72 ms (+20 %; less than double because the RDP's time per pixel is not all in the cycle).
- One clock for every scroll: a game that wants one surface to stop while others move gives it a rate of 0 (`mesh_set_material_fx()`).

### What you can configure

| Name | Where | Default | Effect |
|---|---|---|---|
| `MaterialFx` fields | `mesh.h`; JSON `scroll`, `detail`, `mipmap`, `repeat` (a flipbook only in C) | none | the effects |
| `MATERIAL_FX_GRID(cols, rows)`, `.flip_fps` | `mesh.h` | none | a flipbook's grid (1..16 each) and frames per second (Phase 4 X1) |
| `MATERIAL_FX_RATE_ONE` | `mesh.h` | 16 | rate units per texel per second (the record's and MSH1's format: not a tunable) |
| `MATERIAL_FX_DETAIL_SCALE_MIN`, `_MAX` | `mesh.h` | −10, 5 | the detail scale's range (the RDP's tile shift) |
| `material_fx_time_pause()`, `_set()` | `material_fx.h` | running, 0 at each `scene_init()` | the effects' clock |
| a sprite's `--mipmap BOX` | `assets/<name>.mksprite` | none | the mip levels a material can draw |

### Cost (Bench = Material)

Debug → Bench = **Material**, or `make BENCH=1 BENCH_KIND=MATERIAL` (`src/scenes/bench_material.c`, not part of All). 17 steps (18 in debug ROMs), `param = variant*1000 + objects`: variants 0–5 at 16 boxes, 0, 2 and 4 again at 32, 6–10 at 16, the field 11–13 at 36 tiles, then in debug ROMs the fallback 14 at 16 boxes.

| Variant | Drawn |
|---|---|
| 0 | boxes of the water texture (CI4 32×32), plain: the reference |
| 1 | the same through the effects' path, nothing moving (`repeat`) |
| 2 | scrolled (8, 3 texels/s) |
| 3 | a detail texture (`fx_ripple`, scale 2), still |
| 4 | detail, both scrolling (two-layer water) |
| 5 | the same, translucent (opacity 190) and smooth, sorted back to front |
| 6 / 7 | boxes of the ground texture (CI4 with 4 levels) through the effects' path without / with mipmaps |
| 8 | the ground texture as a plain material (the chain resident, its first level drawn) |
| 9 / 10 | 6 and 7 with fog |
| 11 / 12 / 13 | the fill-rate case: 36 ground tiles filling the screen (a camera looking down at 49°), without mipmaps (1-cycle), mipmapped, with the ripple detail (both 2-cycle) |
| 14 | a correctness step, debug ROMs only: boxes whose sides carry the two-layer detail and whose top a texture the TMEM owner cannot place (`rom:/fxtest/fx_ground.sprite`: mip levels and texparms of its own, built by `src/scenes/game.mk`), drawn plain after the detail sides in the same mode run. Not a cost step: every box reloads TMEM |

Each step prints after its `BENCH` rows:

```
BENCH_MATERIAL_HDR,kind,step,param,variant,objects,frames,cpu_avg_ms,rdp_busy_ms,tris,rejected_near,uploads,upload_bytes,hits,misses,mode_changes,fx_binds,fx_tiles_kept,combiner_changes,objects_us,far_contrast,near_contrast
```

per measured frame: triangles drawn and rejected at the near plane (the field's 0 shows it has no holes), uploads and their bytes, the owner's hits and misses, mode changes, effect binds, binds that found their tiles set, detail combiner switches, the object loop's µs; on the field steps the shimmer measure: the mean luminance difference of neighbouring pixels in the picture's top band (the far ground) and in a band near the bottom, read from the framebuffer the VI shows (debug ROMs).

Measured on the Analogue 3D (2026-12-04, 3Dos 1.7.0 Unleashed+, debug ROM; [BENCHMARKS.md](BENCHMARKS.md), "Phase 3 · S11b"). Objects µs is the object loop per frame:

| Step | Objects µs | Against its reference | Uploads / frame (bytes) | RDP busy ms | Far / near contrast |
|---|---|---|---|---|---|
| 16 boxes plain | 2,370 | — | 1 (544) | 1.06 | |
| 16 boxes repeat | 2,670 | +19 µs per draw | 1 (544) | 1.09 | |
| 16 boxes scrolled | 2,663 | +18 µs per draw: the scroll itself costs nothing more | 1 (544) | 1.05 | |
| 16 boxes detail | 2,876 | +32 µs per draw | 2 (1,086) | 1.10 | |
| 16 boxes detail, both scrolling | 2,861 | +31 µs per draw | 2 (1,086) | 1.11 | |
| 16 boxes two-layer translucent smooth | 3,391 | (smooth lighting and the sort) | 2 (1,086) | 1.38 | |
| 32 boxes plain / scrolled / two-layer | 4,502 / 5,065 / 5,396 | +18 / +28 µs per draw | 1 / 1 / 2 | 1.67 / 1.67 / 1.75 | |
| 16 ground boxes, no mipmaps / mipmapped | 2,752 / 2,815 | +4 µs per draw | 1 (710) | 1.09 / 1.12 | |
| 16 ground boxes plain (first level) | 2,559 | | 1 (710) | 1.11 | |
| 16 ground boxes with fog, no mipmaps / mipmapped | 3,111 / 3,169 | | 1 (710) | 1.09 / 1.12 | |
| field, no mipmaps / mipmapped / detail | 3,198 / 3,276 / 3,402 | | 1 / 1 / 2 | 3.66 / **4.38** / 4.38 | 8.47 / 6.92, **3.81** / 6.92, 6.42 / 4.94 |

The emulator gave the same uploads, tile reuse and contrast figures and about 1.4 times the times (ares: +25 µs per draw for a scroll, +42 µs with a detail texture).

The first draw of an effect material in a frame sets its tiles (the cold tile setup); every later draw of it (the other 15 boxes) finds them set (`fx_tiles_kept` 15 of 16) and pays the bind's check and the mode bits that `mesh_draw()` resets per draw: +18–19 µs per draw for repeat or scroll, +31 µs with a detail texture (its combiner is set again at each draw), +4 µs for mipmaps over the same texture without them. On the RDP a small object costs the same in 2-cycle mode (+0.03 ms for 16 boxes), and a full screen of mipmapped or detailed ground +0.72 ms (3.66 → 4.38 ms, +20 %). The steps move +0.5 to +3.2 % in a `LAYOUT_PAD=448` build (at most 0.14 ms), like the translucent steps: the mode calls they make are libdragon's unpinned code.

**What a game pays without effects.** Code: `texture_bind()` reaches the effects' bind, so every game links it: about 9 KB more text than before S11b (the minimal example game: text +8,960 B, ROM 384 → 400 KB, static RAM 588 → 596 KB). Time: one clock advance per frame in `scene_update()` and one compare per `texture_bind()` (a slot number against `TEX_MAX_SLOTS`); Bench = Mesh's golden RDP captures are unchanged, all 24 steps.

## Drawing many objects

The loop that calls `mesh_draw()` for each object runs between every two draws, so where its code sits in the CPU's instruction cache matters as much as the mesh code's: the benchmark's object loop, once left to the linker, shared 36 of the mesh code's cache lines and cost 22 µs per object (D35, [HARDWARE.md](HARDWARE.md#cpu-caches-and-code-placement)). Since Wave 5 (WC8) the engine owns these loops, pinned beside `mesh_draw()` and the shadow code, so a game draws its objects at the same cost in every build without writing pinned code, editing a linker script or listing anything in its `hot_game.py`.

| | Scene objects | Instance table: position, scale, mesh | Instance table: matrix, mesh |
|---|---|---|---|
| What you write | `scene_add_object()` with `.mesh` set and no `on_draw` | `instance_add(mesh, position, scale)` in `on_init` | `instance_matrix_add(mesh, &model)` in `on_init`, matrices rewritten in `on_update` |
| Drawn by | the engine, after `on_draw` (`scene_draw_objects()`) | `instance_draw(cam, light)` in `on_draw` | `instance_matrix_draw(cam, light)` in `on_draw` |
| Shadows | `scene_draw_shadows(scene)` (objects with `SCENE_OBJ_CASTS_SHADOW`) | `instance_draw_shadows(cam, light)` (every entry) | none of the engine's: your own list of `ShadowCaster`s |
| Transform | position, rotation, scale; matrix built per object per frame | position and scale, no rotation; matrix built per object per frame | any matrix, built when it changes |
| Limit | `SCENE_MAX_OBJECTS` (32) per scene, every kind of object together | `INSTANCE_MAX` (64); a shadow pass reads its first `INSTANCE_SHADOW_HOT` (48) at fixed colours | `INSTANCE_MATRIX_MAX` (22) |
| Also gives you | colliders and bodies that follow the object, `on_update` per object, flags, selection (`scene_find_object()`), an automatic back-to-front order | nothing else | nothing else |
| Per-object data at a fixed D-cache colour | no: the object array is in your `Scene` | yes: the engine's 2 KB block at colour 0x0920 (`engine/instance_table.h`) | yes |

Scene objects are for things that move, collide or behave; the tables for scenery and crowds of props, and for more objects than a scene holds. The two tables share the block, so a scene uses one of them; a scene may combine either with scene objects (the table draws in `on_draw`, the objects after it). `scene_init()` empties both tables before every `on_init`. Everything here is declared in `src/render/instance.h` and `src/scene/scene.h`.

### The tables

```c
#include "../scene/scene.h"
#include "../render/instance.h"
#include "../render/mesh_defs.h"
#include "../render/floor.h"

#define GROVE 6                         // a GROVE x GROVE grid of pillars

static void grove_init(Scene *scene) {
    mesh_defs_init();                   // the built-in shapes (mesh_defs_cleanup() in on_cleanup)
    for (int i = 0; i < GROVE * GROVE; i++) {
        vec3_t pos = {(i % GROVE - (GROVE - 1) * 0.5f) * 120.0f, FLOOR_Y + 100.0f,
                      (i / GROVE - (GROVE - 1) * 0.5f) * 120.0f};
        instance_add(mesh_defs_get_pillar(), pos, (vec3_t){25.0f, 100.0f, 25.0f});
    }
    scene->lighting.shadow.mode = SHADOW_BLOB;
}

static void grove_draw(Scene *scene) {
    (void)scene;
    const Camera *cam = scene_view_camera();
    const LightConfig *light = scene_view_light();
    floor_draw(cam, light);
    instance_draw_shadows(cam, light);  // after the floor, before the objects
    instance_draw(cam, light);
}
```

- **Entries.** `Instance` is `{position, scale, mesh, shadow_bound}`, 32 bytes, unrotated. `instance_add()` returns the entry's index, or -1 when the table is full or the mesh is NULL (debug builds log the first time); `instance_set()` rewrites one and `instance_set_mesh()` its mesh alone (a level of detail); `instance_get(i)` gives the entry for direct writes in update code (a moving prop's `position`, `scale`, `shadow_bound`), its `mesh` const there, because the drawing loop reads it and a NULL would crash it; `instance_truncate()` and `instance_clear()` shorten it. The loops draw entries `[0, instance_count())` in table order. An entry keeps its mesh pointer: the mesh must stay valid while an entry names it (truncate or clear the table before `mesh_cleanup()` of a mesh it draws; after `on_cleanup` nothing draws until the next `scene_init()` empties the table).
- **Matrix entries.** `instance_matrix_add(mesh, &model)` copies the matrix (NULL: identity); `instance_matrix_model(i)` returns entry i's matrix to write into, for example `mat4_from_srt(instance_matrix_model(relic), &scale, tilt, yaw, 0, &pos)` every frame for a turning relic and once for props that stand still; `instance_matrix_set_mesh()` changes a level of detail, `instance_matrix_mesh(i)` reads an entry's mesh, and `instance_matrix_count()`, `instance_matrix_truncate()` and `instance_matrix_clear()` work as their position-table twins. The matrices and the mesh pointers are two arrays side by side, 68 bytes an entry, so 22 fit the part of the block that a shadow loop may read (the Showcase draws its 22 props this way).
- **Shadows of a table.** `instance_draw_shadows()` draws nothing when `light->shadow.mode` is `SHADOW_OFF`, else every entry's shadow: projected (the entry's own mesh and matrix) or a blob sized by `shadow_bound`. `instance_add()` and `instance_set()` set it to the mesh's bounding radius times the wider horizontal scale, the object's footprint; write your own value to size a blob differently (the benchmark keeps the size its blobs had before WC8). The pass is profiled as "shadows". `instance_shadow_casters()` is the loop alone, for one `shadow_begin()` / `shadow_end()` around the table's and the scene objects' casters (`scene_shadow_casters()`). The matrix table has no engine shadow pass: a game that wants one draws it from its own list with `shadow_draw_blob()` / `shadow_draw_projected()`, as the Showcase does (its casters choose blob or projected one by one).
- **Order.** `instance_order_by_texture()` groups the entries by texture, those TMEM holds first ([TEXTURES.md](TEXTURES.md); call it at setup for a static grouping, or in `on_update` every frame). `instance_order_back_to_front(scene_view_camera())` moves the translucent entries behind the opaque ones, farthest first: call it at the top of `on_draw` every frame the camera or the entries move, as for any table ([The draw order](#the-draw-order)); a texture grouping of the opaque entries survives it. `instance_matrix_order_by_texture()` and `instance_matrix_order_back_to_front()` do the same for the matrix layout, both arrays together. Ordering moves entries: an index kept from `instance_add()` names another entry afterwards.
- **Scene objects:** an object with a mesh and no `on_draw` is drawn by the engine with `mat4_from_srt(scale, rotation, position)`, in the scene's order ([SCENE_SYSTEM.md](SCENE_SYSTEM.md#how-objects-are-drawn)); `scene_draw_shadows(scene)` in `on_draw` draws the shadows of the visible ones with `SCENE_OBJ_CASTS_SHADOW` and a mesh (blob size: the same footprint rule).

### Cost

The engine's loops are the code the benchmark and the Showcase measured before WC8: `instance_draw()` is the benchmark's old `bench_draw_objects()` without its pattern fill of the matrix (`ENGINE_NOINIT`: eight stores less per object), `instance_matrix_draw()` the Showcase's `showcase_draw_instances()` instruction for instruction, so Bench = Objects and the Showcase tour measure them. On the Analogue 3D the first WC8 build (with the pattern fill still in) drew 64 pillars in 14.64 ms where the build before took 14.78 ms, and its object, shadow, light, particle and fill steps took 0.9–3.0 % less CPU ([BENCHMARKS.md](BENCHMARKS.md)). Per object the position layout costs one `mat4_from_srt()` (no `sinf`/`cosf` for an unrotated axis) and two reads of the entry's two D-cache lines, the matrix layout a read of the mesh pointer; both read their count from pinned data. A scene object costs the same `mat4_from_srt()` (with sine and cosine for each rotated axis), a byte of the draw list and the object's own lines in the `Scene` struct, wherever the game put it; its order costs `scene_order_ticks()`. The shadow passes cost the matrix and one shadow call per caster. Code size, debug build: `instance_draw()` 152 bytes, `scene_draw_objects()` 244, `instance_matrix_draw()` 148, `instance_shadow_casters()` 240, `scene_shadow_casters()` 344; the counts are 8 bytes of pinned data. Measured in ares: [What a game gets](#what-a-game-gets).

### What a game gets

A game that draws through these paths gets the benchmark's per-object cost without any layout work: the loops are in the engine's hot block whatever the game links, and `tools/hot_text.py` checks them for every game (the engine's roots: `scene_draw_objects`, `instance_draw`, `instance_shadow_casters`, `scene_shadow_casters`, and `instance_matrix_draw` as a phase of its own, `mesh_matrix`). A loop the game never calls is not linked and is noted, not checked.

Measured in ares during WC8 (debug builds; ares's timings are an indication, the console's come with the stage's hardware run): a copy of the minimal example game that drew the benchmark's grid of flat pillars, with its camera, spent 25,943 µs a frame on 64 pillars from the position table (1,006 triangles drawn) where Bench = Objects spends 26,137 µs on 64 (1,011 triangles): 405 against 408 µs per pillar, almost all of it `mesh_draw()`. 32 pillars cost 12,963 µs from the table and 13,055 µs as scene objects (503 triangles each): the scene-object path, its order included, costs about 3 µs per object more than the table. In the Legacy scene, whose objects took the engine's path in WC8, the frame's draw time fell from 12.32 to 12.19 ms.

### When to write a pinned loop of your own

Rarely. The engine's paths cover a mesh per object with its transform, the frame's camera and lighting, and the shadows. A per-object loop of a game's own is worth pinning only when it draws dozens of objects every frame and needs something per object the paths cannot do, and a `LAYOUT_PAD=448` build of it measures differently from the plain one. An `on_draw` callback that runs for one or a few objects (the Legacy scene's selection highlight: a brighter copy of the lighting for the selected object only) needs no pinning: it runs a few times a frame, not between every two draws. The recipe for a pinned loop is [EXTENDING.md, "Add per-triangle render code"](EXTENDING.md#add-per-triangle-render-code), step 5; it changes the engine's layout files.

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

Draw order inside `scene_draw()` for the demo: background (sky gradient or colour clear) → Z clear → floor → shadows (decals on the floor: Z read in the decal mode, no Z write) → objects (opaque meshes and billboards in their order, then translucent ones back to front: [Transparency](#transparency-phase-3-s8)) → particles (alpha-blended, then additive; Z-read, no Z-write) → HUD text → dialog box → menu.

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
| [src/render/mesh.c](../src/render/mesh.c) | `mesh_draw()`: culling, lighting, the vertex cache (`fill_records()`), smooth groups' per-vertex light (`shade_records()`), triangle submission, the shading override |
| [src/render/mesh.h](../src/render/mesh.h) | Mesh types and the `MeshDraw` draw header, `mesh_world_sphere()` (and its `Mesh` wrapper `mesh_world_bounds()`), `mesh_normal_matrix()`, `mesh_screen_area2()`, `mesh_set_material()` |
| [src/render/mesh_build.c](../src/render/mesh_build.c) | `mesh_finalize()`: face-group vertex ranges, the draw header and the geometry block at a fixed D-cache colour |
| [src/render/floor.c](../src/render/floor.c) | Checkered floor (Z-bias, per-tile fog and point lights) |
| [src/render/shadow.c](../src/render/shadow.c) | Blob and projected shadows (decals on the floor) |
| [src/render/draw_order.c](../src/render/draw_order.c) | Back-to-front order of translucent draws: the sort, `draw_order_table()` (host-tested) |
| [src/render/instance.c](../src/render/instance.c) | The engine's instance tables: entries, capacity, the pinned loops `instance_draw()`, `instance_matrix_draw()`, `instance_shadow_casters()`, their orders (host-tested) |
| [src/render/particle_draw.c](../src/render/particle_draw.c) | Particle renderer ([PARTICLES.md](PARTICLES.md)) |
| [src/render/atmosphere.c](../src/render/atmosphere.c) | Fog factor, sky gradient |
| [src/render/camera.c](../src/render/camera.c) | View/projection matrices, frustum |
| [src/render/lighting.c](../src/render/lighting.c) | Blinn-Phong calculation (`lighting_calculate()`), the per-vertex lighting space (`lighting_vertex_setup()`; `lighting_vertex()` in `lighting.h`) |
| [src/engine/hot_text.ld](../src/engine/hot_text.ld) | Placement of the render path in the I-cache |
| [src/engine/hot_data.ld](../src/engine/hot_data.ld) | Placement of the render path's static data in the D-cache (vertex cache, triangle formats, view copies) |

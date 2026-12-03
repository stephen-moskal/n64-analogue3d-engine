# Mesh System

A general-purpose 3D mesh type that separates geometry definition from rendering. Any 3D object — cube, pillar, crate, character model — uses the same `Mesh` struct and `mesh_draw()` rendering path.

## Why

Before this system, adding a new 3D object meant writing ~180 lines of C with hardcoded vertex positions, face normals, UV coordinates, RDP mode setup, transform math, backface culling, and lighting calculation. The cube was the only renderable object, and its geometry was inseparable from its rendering code.

The Mesh abstraction separates **what** to draw (geometry + materials) from **how** to draw it (transforms + RDP rendering). This makes adding new objects trivial and is the foundation for every subsequent engine feature: multi-object scenes, model loading ([runtime meshes](#runtime-meshes-phase-3-s4), Phase 3 S4), and T3D RSP-accelerated rendering.

## Architecture

```
Mesh (geometry + materials)                     built with mesh_build.c
├── MeshVertex[]     — positions, normals, UVs in local space   ┐ build arrays; after
├── uint16_t[]       — triangle index buffer                    ┘ mesh_finalize() in the block
├── Material[]       — RDP rendering state (texture/color per group)
├── MeshFaceGroup[]  — groups of triangles sharing a material, each with one
│                      vertex range (≤ 32), a precomputed centre, normal and planar flag
├── Bounding sphere  — for frustum culling
└── draw ──────────► geometry block (one allocation at a fixed D-cache colour,
                     written by mesh_finalize()):
                     ├── MeshDraw         — draw header: pointers, counts, bounds, backface_cull
                     ├── MeshFaceGroup[]  — copy of the groups
                     ├── Material[]       — copy of the materials (mesh_set_material() keeps it in step)
                     ├── MeshVertex[]     — the vertices
                     └── uint16_t[]       — the indices

mesh_draw(mesh, model_matrix, camera, light)    mesh.c (hot path; reads only mesh->draw)
├── Frustum cull: mesh_world_sphere() on the header's bounds + camera_sphere_visible()
├── Build MVP = VP * Model and the normal matrix
├── For each face group:
│   ├── Reset the RDP mode when material type or alpha cutout changes
│   ├── Planar group: back-face test + lighting once (skip the group if it faces away)
│   ├── Upload the texture (textured material, unless this draw already uploaded that slot)
│   ├── Vertex cache: transform the group's vertices once into records → screen space,
│   │   flagged when behind the near plane or outside the guard band
│   └── For each triangle:
│       ├── Drop it if a corner is flagged
│       ├── Curved group: winding back-face test + lighting per triangle
│       └── rdpq_triangle() straight from the corners' records
└── Stats: draws, culled, groups, triangles
```

## Data Types

### Material

Captures the RDP rendering state for a group of faces.

```c
typedef enum __attribute__((packed)) {   // one byte
    MATERIAL_TEXTURED,      // Texture * colour (RDPQ_COMBINER_TEX_FLAT, TEX_SHADE when shaded)
    MATERIAL_FLAT_COLOR,    // Colour only (RDPQ_COMBINER_FLAT, SHADE when shaded)
} MaterialType;

enum { MATERIAL_SHADE_FLAT, MATERIAL_SHADE_SMOOTH };   // Material.shading (Phase 3 S5)

typedef struct {
    MaterialType type;
    uint8_t shading;        // MATERIAL_SHADE_FLAT / _SMOOTH
    int texture_slot;       // Index into texture system (-1 = no texture)
    uint8_t base_color[3];  // RGB base color (modulated by lighting)
    bool alpha_cutout;      // Discard pixels with alpha=0 (for sprites)
} Material;                 // 12 bytes (_Static_assert): the draw header copies them
```

| Field | Description |
|-------|-------------|
| `type` | Determines RDP combiner mode. `TEXTURED` samples a texture and multiplies by the colour. `FLAT_COLOR` uses only the colour. |
| `shading` | `MATERIAL_SHADE_FLAT` (0, what a zero-initialised material gets): one colour per planar group or curved triangle. `MATERIAL_SHADE_SMOOTH`: lit per vertex and interpolated by the RDP (Gouraud), in the shade triangle formats ([RENDERING.md](RENDERING.md), "Smooth shading"). It needs per-vertex normals that describe the surface (shared or averaged across faces). `mesh_set_shading_override()` can draw every smooth material flat. |
| `texture_slot` | Which slot in the texture system to upload. -1 for untextured materials. |
| `base_color` | RGB color modulated by lighting. For textured materials, this tints the texture. For flat materials, this is the surface color. |
| `alpha_cutout` | Enables alpha compare so transparent texels are discarded (the billboard quad). |

### MeshVertex

Per-vertex data in local (model) space.

```c
typedef struct {
    float position[3];      // Local-space XYZ
    float normal[3];        // Local-space normal
    float uv[2];            // Texture coordinates (S, T)
} MeshVertex;
```

Normals are per-vertex (not per-face). For flat shading, all vertices of a face share the same normal — functionally equivalent to per-face normals. A smooth material lights each vertex with its own normal, so a curved surface wants shared vertices with averaged normals (the sphere's, boulder.mesh's); a smooth material on per-face vertices looks flat apart from its specular and point-light gradients.

### MeshFaceGroup

A contiguous range of triangles that share the same material.

```c
typedef struct {
    int material_index;     // Index into Mesh.materials[]
    int index_start;        // First index in Mesh.indices[]
    int index_count;        // Number of indices (must be multiple of 3)
    int vertex_start;       // The vertices its triangles use: [vertex_start,
    int vertex_count;       //   vertex_start + vertex_count), at most 32 (mesh_finalize)

    // Filled by mesh_compute_bounds() (mesh_analyze_group)
    float center[3];        // Average vertex position (local space)
    float normal[3];        // Shared normal if planar, else normalised average
    bool  planar;           // One normal, one plane: cull/light the group once
} MeshFaceGroup;
```

Groups minimize RDP state changes. Within a group, the texture is uploaded at most once and all triangles are drawn with it. A **planar** group (every vertex shares one normal and lies on one plane: cube faces, pillar sides) is culled and lit once, so the primitive color is set once. A **curved** group (the sphere's latitude bands) is culled and lit per triangle. `mesh_compute_bounds()` decides which, so build each flat face as its own group if it should get the cheap path.

**Vertex ranges (Phase 3 S3).** `mesh_draw()` transforms a visible group's vertices once, so each group must use one contiguous range of at most `MESH_GROUP_MAX_VERTS` (32) vertices, all of them referenced by its triangles. `mesh_finalize()` arranges it: a builder that adds each group's vertices after `mesh_begin_group()` already has such ranges (every built-in shape), and nothing changes. Otherwise it rebuilds the groups: each group's vertices are copied in the order its triangles first use them (a vertex shared by two groups is duplicated), the indices are rewritten, and a group that would use more than 32 vertices continues in a new group with the same material, at a triangle boundary. `mesh_analyze_group()` then runs on the new groups. A mesh that cannot be arranged within `MESH_MAX_GROUPS` / `MESH_MAX_VERTICES` asserts in debug builds and is not drawn in release builds.

### Mesh

The core type.

```c
#define MESH_MAX_VERTICES    512
#define MESH_MAX_INDICES     1024
#define MESH_MAX_MATERIALS   8
#define MESH_MAX_GROUPS      16
#define MESH_GROUP_MAX_VERTS 32     // vertices per face group: the vertex cache's size

typedef struct {
    MeshDraw *draw;             // After mesh_finalize(): the draw header in the block (below)
    MeshVertex *vertices;       // Vertex array (heap)
    uint16_t *indices;          // Index array, 3 per triangle (heap)
    int vertex_count;
    int index_count;
    int vertex_capacity;        // Allocated entries while building
    int index_capacity;
    void *block;                // After mesh_finalize(): the one allocation holding everything drawn
    bool finalized;             // No more vertices or triangles can be added

    Material materials[MESH_MAX_MATERIALS];
    int material_count;
    MeshFaceGroup groups[MESH_MAX_GROUPS];
    int group_count;

    vec3_t bound_center;        // Local-space bounding sphere center
    float bound_radius;         // Bounding sphere radius

    bool backface_cull;         // Enable CPU backface culling (default: true)
} Mesh;
```

| Field | Description |
|-------|-------------|
| `draw` | The draw header `mesh_finalize()` writes at the start of the block: what `mesh_draw()` and the projected shadows read (below). NULL while building and for an empty mesh, which is not drawn. |
| `vertices`, `indices` | While building: separate arrays that start at 16 vertices / 48 indices and double as needed. After `mesh_finalize()`: one exact-size block (the draw header, face groups and materials, then vertices and indices) at a fixed D-cache colour (see [Geometry placement](#geometry-placement-s91-d26)), inside the allocation owned by `block` (roadmap D8; every mesh used to reserve 512 vertices + 1024 indices, about 18 KB). |
| `finalized` | Set by `mesh_finalize()`; `mesh_add_material()` / `mesh_add_vertex()` / `mesh_add_triangle()` then fail (assert in debug builds). |
| `materials[]` | Fixed-size array (max 8). Inline to avoid extra allocation. Drawing reads the copy in the block: change a material after finalizing with `mesh_set_material()`. |
| `groups[]` | Fixed-size array (max 16). Each group references a material, a range of indices and a range of at most 32 vertices. Drawing reads the copy in the block. |
| `bound_center/radius` | Computed by `mesh_finalize()` (through `mesh_compute_bounds()`) and copied into the draw header, which frustum culling reads. |
| `backface_cull` | Default true. Disable for double-sided surfaces (e.g., foliage, thin walls), before `mesh_finalize()`: the draw header keeps a copy. |

## API

### Lifecycle

```c
void mesh_init(Mesh *mesh);
void mesh_cleanup(Mesh *mesh);
```

`mesh_init` zeroes the struct and sets defaults (`backface_cull = true`). `mesh_cleanup` frees the geometry (the finalized block, or the build arrays) and resets the mesh so it can be built again.

**The draw header (Phase 3 S3b, D26).** `mesh_draw()` reads a face group and its material for every group it draws. In the `Mesh` struct they sat wherever the mesh's owner put it: a static moves with the data layout, and a build that put the pillar's groups on the render stack's D-cache lines cost ~14 µs per pillar. `mesh_finalize()` therefore copies everything drawing reads into the placed block:

```c
typedef struct __attribute__((aligned(16))) {
    const MeshVertex *vertices;
    const uint16_t *indices;
    const MeshFaceGroup *groups;    // group_count entries, after this header
    Material *materials;            // the mesh's materials, after the groups
    int vertex_count;
    int group_count;
    bool backface_cull;
    vec3_t bound_center;
    float bound_radius;
} MeshDraw;
```

The block is laid out as the header (48 bytes), the face groups (48 bytes each), the materials, then the vertices (16-byte aligned) and the indices. `mesh_draw()` and `shadow_draw_projected()` read only `mesh->draw` from the `Mesh`. A material changed after finalizing goes through `mesh_set_material()`, which updates both copies (billboards change their texture and colour per draw); set `backface_cull` before `mesh_finalize()`.

### Building

Build a mesh by adding materials, then adding face groups with vertices and triangles. The builder lives in `mesh_build.c`, which has no rendering dependencies and is compiled into the host unit tests.

```c
int  mesh_add_material(Mesh *mesh, Material mat);
int  mesh_add_vertex(Mesh *mesh, MeshVertex vert);
void mesh_add_triangle(Mesh *mesh, uint16_t i0, uint16_t i1, uint16_t i2);
int  mesh_begin_group(Mesh *mesh, int material_index);
void mesh_end_group(Mesh *mesh);
void mesh_finalize(Mesh *mesh);         // last step: vertex ranges, bounds, group analysis, geometry block
void mesh_set_material(Mesh *mesh, int index, Material mat);   // before or after finalizing
void mesh_placement_reset(void);        // restart the geometry placement (scene_init() calls it)
void mesh_compute_bounds(Mesh *mesh);   // bounding sphere + mesh_analyze_group() for every group
void mesh_analyze_group(const Mesh *mesh, MeshFaceGroup *group);
```

Helpers in `mesh.h` (static inline), also used by the projected shadows:

```c
void  mesh_world_sphere(const vec3_t *local_center, float local_radius, const mat4_t *model,
                        vec3_t *center, float *radius);   // world bounding sphere (drawing: the header's bounds)
void  mesh_world_bounds(const Mesh *mesh, const mat4_t *model,
                        vec3_t *center, float *radius);   // the same from a Mesh's own bounds
void  mesh_normal_matrix(const mat4_t *model, float cof[3][3]);   // cofactor matrix for normals
float mesh_screen_area2(const float a[2], const float b[2], const float c[2]);  // < 0: front face
```

**Builder pattern:**

```
mesh_init(&mesh)
    ↓
mesh_add_material(...)           // Add all materials first
    ↓
mesh_begin_group(material_idx)   // Start a face group
mesh_add_vertex(...)             // Add vertices (returns index)
mesh_add_triangle(i0, i1, i2)   // Add triangles (auto-tracked by group)
mesh_end_group()                 // Close the group
    ↓ (repeat for each group)
mesh_finalize(&mesh)             // Bounds, group analysis, exact-size geometry block
```

| Function | Returns | Notes |
|----------|---------|-------|
| `mesh_add_material` | Material index (0-7) or -1 | Must be added before groups reference it; -1 after `mesh_finalize()` |
| `mesh_set_material` | void | Replaces a material, before or after `mesh_finalize()` (both copies); an out-of-range index is ignored |
| `mesh_add_vertex` | Vertex index (0-511) or -1 | Grows the build array as needed; -1 after `mesh_finalize()` |
| `mesh_add_triangle` | void | Adds 3 indices; auto-updates current group's count |
| `mesh_begin_group` | Group index (0-15) or -1 | Sets index_start to current index count |
| `mesh_end_group` | void | No-op (group count tracked automatically) |
| `mesh_finalize` | void | Gives every face group its vertex range (rebuilding and splitting groups if needed), calls `mesh_compute_bounds()`, then packs the draw header, face groups, materials, vertices and indices into one exact-size block at a fixed D-cache colour. Every builder ends with it |
| `mesh_placement_reset` | void | Restarts the geometry placement at the window's first colour; `scene_init()` calls it |
| `mesh_compute_bounds` | void | Computes centroid + max-distance bounding sphere and analyses every group |

### Rendering

```c
void mesh_draw(const Mesh *mesh, const mat4_t *model,
               const Camera *cam, const LightConfig *light);
```

Draws the entire mesh with the given model matrix. Everything it reads comes from the draw header `mesh->draw`; with no header nothing is drawn (an empty mesh), and a mesh that was never finalized also asserts in debug builds. Handles:

1. **Frustum culling** — `mesh_world_sphere()` transforms the header's bounding sphere (`bound_center`, `bound_radius`) to world space, the radius scaled by the model's largest axis scale; `camera_sphere_visible()` tests it against the camera frustum. The entire mesh is skipped if it is off-screen (`mesh_culled_frustum`).
2. **MVP computation** — `MVP = VP * Model`, plus the normal matrix (`mesh_normal_matrix()`)
3. **RDP mode setup** — Only resets RDP mode (`rdpq_set_mode_standard()`) when the material **type**, its **alpha cutout** or its **shading** (as drawn: the override can make it flat) changes between groups, so a material without cutout never inherits alpha compare (D5). Texture uploads happen per group, after the cull, and are skipped when the previous upload of this draw (since the last mode reset) was the same slot.
4. **Per-group processing**. `mesh_compute_bounds()` also analyses every group (`mesh_analyze_group()` in `mesh_build.c`): its centre, its normal, and whether it is **planar** (every vertex shares one normal and lies on one plane).
   - **Planar groups** (cube faces, pillar sides): one exact back-face test, whether the camera is in front of the group's own plane, then (flat shading) lighting once and `rdpq_set_prim_color()` once (with fog, the lit colour goes into the shade channels instead). A group facing away is skipped before any of its vertices is transformed.
   - **Curved groups** (sphere bands wrap around the mesh, so no single normal describes them): culled per triangle by the sign of the projected screen area (`mesh_screen_area2()`), and (flat shading) lit per triangle with the average of its vertex normals.
   - **Smooth materials** (Phase 3 S5) keep the group's cull, planar or curved, but are not lit per group or triangle: after the vertex cache, `shade_records()` lights each of the group's vertices (specular per vertex) and writes the colour, clamped to 0..1 and times the base colour, into its record's shade channels ([RENDERING.md](RENDERING.md), "Smooth shading"). The per-draw lighting setup runs at the first smooth group, so a draw without one pays nothing for it.
   - Normals reach world space through the cofactor matrix of the model matrix, so non-uniform scale keeps them perpendicular to their faces.
   - Before S2 every group was culled and lit with its first vertex's normal against the object-centre direction; spheres vanished when seen from their −Z side (D3, D24).
5. **Vertex cache (Phase 3 S3):** the group's vertices are transformed once (MVP → perspective divide → NDC → screen coordinates, depth, fog, texture coordinates) into records laid out as libdragon's triangle formats read them: X Y Z (`TRIFMT_ZBUF`, 16 bytes), + S T 1/W (textured, 32), + R G B A (fogged, 32), or both (48). A vertex behind the near plane or outside the guard band is flagged. The 32 records (1.5 KB) are static data pinned at D-cache colour 0x1120, above the colours a geometry block may reach (HARDWARE.md). The transform keeps the expressions and their order of the per-corner transform it replaced, so the RDP receives the same triangles bit for bit (the golden captures of S1, DEBUGGING.md).
6. **Per-triangle processing:**
   - A triangle with a flagged corner is dropped, counted in `tris_rejected_near` or `tris_rejected_guard` by its first flagged corner
   - Curved groups: the back-face test and (flat shading) lighting of step 4
   - With fog, a flat-shaded triangle's lit colour (the group's, or the curved triangle's) is written into the R G B of its three records; A already holds each vertex's fog factor
   - `rdpq_triangle()` straight from the three records, with Z-buffer, in the format that matches the combiner: `TRIFMT_ZBUF_TEX` (textured) or `TRIFMT_ZBUF` (flat), and `TRIFMT_ZBUF_SHADE_TEX` / `TRIFMT_ZBUF_SHADE` when fog is on or the material is smooth

`mesh_set_shading_override(MESH_SHADING_FLAT)` draws every smooth material flat until it is set back to `MESH_SHADING_MATERIAL` (the default); `mesh_draw()` reads it once per draw, in release builds too. The demo applies its Lighting > Shading option with it and sets it back in its cleanup; the viewer toggles it with C-Right and restores it; Bench = Shade sets it every step; Bench = Mesh sets it to flat every step, so it stays the flat reference of the golden RDP captures. Each puts it back. Anything else that changes it must put it back.

`mesh_debug_set_no_reuse(true)` (debug builds) refills the records for every triangle, transforming its three corners as the renderer did before S3: the difference in `mesh_tris` is what vertex reuse saves (Bench = Mesh variants 6 and 7). A smooth group's corners are then lit by the cold copy of the per-vertex loop. `mesh_debug_set_world_light(true)` (debug builds) lights smooth groups in world space whatever the model matrix (Bench = Shade variants 10 and 11).

`mesh_debug_set_skip_submit(true)` (debug builds; a no-op in release) makes `mesh_draw()` do all of the above except the `rdpq_triangle()` call. The corners go to a function the compiler cannot see through, so their transform is not optimised away. Bench = Mesh uses it to measure what submitting costs (Phase 3 S1).

## Usage Example: Cube

The cube uses 6 materials (one per face, each with a different texture and base color) and 6 face groups. `cube_init()` builds the mesh; `cube_get_mesh()` returns a pointer for use by SceneObject callbacks. Rendering is handled by the generic `object_draw` callback in demo_scene.c, which calls `mesh_draw()` with the object's model matrix.

```c
static Mesh cube_mesh;

void cube_init(void) {
    mesh_init(&cube_mesh);
    cube_mesh.backface_cull = true;

    for (int f = 0; f < 6; f++) {
        mesh_add_material(&cube_mesh, (Material){
            .type = MATERIAL_TEXTURED,
            .texture_slot = face_tex_slot[f],
            .base_color = {face_colors[f][0], face_colors[f][1], face_colors[f][2]}
        });
    }

    for (int f = 0; f < 6; f++) {
        mesh_begin_group(&cube_mesh, f);
        int base = cube_mesh.vertex_count;
        for (int v = 0; v < 4; v++) {
            mesh_add_vertex(&cube_mesh, (MeshVertex){...});
        }
        mesh_add_triangle(&cube_mesh, base+0, base+1, base+2);
        mesh_add_triangle(&cube_mesh, base+0, base+2, base+3);
        mesh_end_group(&cube_mesh);
    }
    mesh_finalize(&cube_mesh);
}

const Mesh *cube_get_mesh(void) { return &cube_mesh; }
void cube_cleanup(void) { mesh_cleanup(&cube_mesh); }
```

## Shape Library (mesh_defs)

Factory functions for reusable mesh primitives. Each shape is a static `Mesh` in local space, centered at origin, unit scale; `mesh_defs_init()` builds all four (a second call does nothing until `mesh_defs_cleanup()` frees them). The SceneObject's transform handles position/rotation/scale.

```c
void mesh_defs_init(void);              // Build all shapes
void mesh_defs_cleanup(void);           // Free all mesh geometry
const Mesh *mesh_defs_get_pillar(void);
const Mesh *mesh_defs_get_platform(void);
const Mesh *mesh_defs_get_pyramid(void);
const Mesh *mesh_defs_get_sphere(void);
```

| Shape | Geometry | Triangles | Material | Color |
|-------|----------|-----------|----------|-------|
| Pillar | 8-sided cylinder, height [-1,1], radius 1.0 | 32 | `MATERIAL_FLAT_COLOR` | Stone gray (180, 160, 140) |
| Platform | Box 4.0 x 0.5 x 2.0 | 12 | `MATERIAL_FLAT_COLOR` | Dark wood (140, 100, 60) |
| Pyramid | 4-sided pyramid, base [-1,1] XZ, apex Y=1 | 6 | `MATERIAL_FLAT_COLOR` | Sand gold (200, 180, 100) |
| Sphere | UV sphere, 6 latitude × 6 longitude segments, radius 1 | 60 | `MATERIAL_FLAT_COLOR`, smooth | Red (200, 60, 60) |

The flat shapes use one planar face group per face for proper per-face lighting normals (e.g., pillar has 10 groups: 8 sides + top cap + bottom cap). The sphere has one curved group per latitude band (6 groups), culled per triangle; since Phase 3 S5 its material is smooth, lit per vertex with its radial normals (with the shading override at flat it takes the per-triangle path as before). It is the demo's static sphere and the physics ball, Bench = Shade's sphere, and Bench = Mesh's, drawn flat there through the override.

Adding a shape or any other mesh: [EXTENDING.md](EXTENDING.md). The four shapes also exist as runtime mesh assets, `assets/meshes/<shape>.json` (next section).

## Runtime meshes (Phase 3 S4)

A mesh can also be a ROM file that the engine loads at run time, instead of C builder code compiled in. Blender authors it, but never runs in the build: the committed source is JSON.

```
Blender ── tools/blender_mesh_export.py (JSON mode, inside Blender) ──► assets/meshes/<name>.json   committed
                                                                          │ make: tools/mesh_build.py
                                                                          │ (every rule below; limits read from mesh.h;
                                                                          │  groups split as mesh_finalize() splits them)
                                                                          ▼
                                                     filesystem/meshes/<name>.mesh (MSH1)   generated, packed in the ROM
                                                                          │ mesh_load("rom:/meshes/<name>.mesh", resolver, ctx)
                                                                          │ (validates every byte, then the builder API)
                                                                          ▼
                                                     Mesh: mesh_finalize() gives it vertex ranges, the draw header
                                                     and its geometry colour like any C mesh; mesh_draw() as usual
```

`tools/mesh_build.py` is the one place that enforces the engine's rules; the exporter only extracts (and pre-checks the limits). The tool and the loader share nothing but this document: the loader (`src/render/mesh_load.c`) is written from the byte layout below.

### Loading

```c
#include "../render/mesh_load.h"

// Texture names in the file are sprite base names: map them to slots the scene has loaded
static int crate_textures(const char *name, int w, int h, void *ctx) {
    (void)w; (void)h; (void)ctx;
    return strcmp(name, "face_top") == 0 ? TEX_CUBE_TOP : -1;     // -1: drawn flat in its base colour
}

static Mesh crate;
// on_init, after scene_init() has reset the geometry placement:
MeshLoadStatus st = mesh_load(&crate, "rom:/meshes/crate.mesh", crate_textures, NULL);
if (st != MESH_LOAD_OK) debugf("crate: %s\n", mesh_load_status_name(st));    // crate is empty: draws nothing
// on_cleanup:
mesh_cleanup(&crate);
```

| | Behaviour |
|---|---|
| `mesh_parse(out, data, size, resolve, ctx)` | Validates the whole file first (table below), then builds `out` through `mesh_init`, `mesh_add_material`, `mesh_begin_group`, `mesh_add_vertex`, `mesh_add_triangle`, `mesh_end_group`, `mesh_finalize`. The builder functions fail silently past their limits, so nothing reaches them unchecked. `out` needs no `mesh_init()`; what it held before is not freed. |
| `mesh_load(out, path, resolve, ctx)` | Reads the file whole with stdio (`rom:/` through the DFS) into a temporary buffer, calls `mesh_parse()`, frees the buffer. A file larger than any mesh within the limits (~84 KB) is refused before allocating (`MESH_LOAD_LIMIT`). |
| On failure | `out` is left empty: no memory held, finalized with no geometry, so `mesh_draw()` draws nothing (no assert) and `mesh_cleanup()` frees nothing. The reason goes to the log in debug builds (`mesh_parse: ...`, `mesh_load: <path>: <status>`). |
| Resolver | Called once per textured material, in material order, only for a file that passed validation, with the texture's name (valid during the call) and size. A slot ≥ 0 makes the material `MATERIAL_TEXTURED` with that slot. A result < 0, or a NULL resolver, makes it `MATERIAL_FLAT_COLOR` in its base colour without cut-out (a cut-out needs a texture), with a warning in the log; the load still succeeds. |
| Shading | The material record's shading byte becomes `Material.shading` (Phase 3 S5): `"smooth"` materials are lit per vertex, `"flat"` ones as before. |
| Memory | The file buffer while loading (the file's size), the build arrays while building, then the geometry block as for a C mesh (including the alignment in front of its colour). A loaded mesh has the same `vertex_count`, groups and block size as the same mesh built in C. |
| Statuses | `MESH_LOAD_IO` (cannot open or read), `_FORMAT`, `_VERSION`, `_CRC`, `_LIMIT`, `_NOMEM` (build arrays or the geometry block; `mesh_finalize()` itself asserts on that in debug builds). `MESH_LOAD_TEXTURE` is reserved: an unresolved texture is not an error. |

Code size: the loader is 2.7 KB of code and 180 bytes of constants in a release build (3.5 KB + 1.2 KB of log strings in debug), linked only once something calls it.

### The source format: `assets/meshes/<name>.json`

```json
{
  "format": "n64mesh",
  "version": 1,
  "name": "crate",
  "source": {"blend": "assets/blender/crate.blend", "object": "Crate", "exporter": "tools/blender_mesh_export.py"},
  "materials": [
    {"name": "lid", "type": "textured", "texture": "face_top", "texture_size": [32, 32], "base_color": [255, 255, 255], "shading": "flat", "alpha_cutout": false, "backface_cull": true},
    {"name": "wood", "type": "flat", "base_color": [140, 100, 60], "shading": "smooth", "alpha_cutout": false, "backface_cull": true}
  ],
  "groups": [
    {"material": 0,
     "vertices": [
      [0, 1, 0, 0, 1, 0, 0, 0],
      [0, 1, 1, 0, 1, 0, 0, 32],
      [1, 1, 1, 0, 1, 0, 32, 32],
      [1, 1, 0, 0, 1, 0, 32, 0]
     ],
     "triangles": [[0, 1, 2], [0, 2, 3]]}
  ]
}
```

Top level (unknown keys are errors, so a typo fails the build; so are duplicate keys and `NaN`/`Infinity`):

| Key | Required | Value |
|---|---|---|
| `format` | yes | `"n64mesh"` |
| `version` | yes | `1` (the source format's version, not MSH1's) |
| `name` | yes | 1–31 characters: letters, digits, `_` and `-`, not starting with `-`. Stored in the file (string offset 0) |
| `source` | no | an object of strings saying where the mesh came from (the exporter writes `blend`, `object`, `exporter`); not stored in the `.mesh` |
| `materials` | yes | 1 to `MESH_MAX_MATERIALS` (8) materials |
| `groups` | yes | at least one face group |

Material:

| Key | Default | Value |
|---|---|---|
| `name` | `""` | any string, for messages (not stored) |
| `type` | required | `"flat"` (colour only) or `"textured"` (texture × colour) |
| `texture` | textured: required, flat: not allowed | the sprite's base name, as `name` above: `assets/<texture>.png`, in the ROM as `rom:/<texture>.sprite`. The resolver gets it |
| `texture_size` | textured: required, flat: not allowed | `[width, height]` in texels: the PNG's size, each side 1–256 |
| `base_color` | required | `[r, g, b]`, sRGB bytes 0–255, multiplied by the lighting (and the texture) |
| `shading` | `"flat"` | `"flat"` or `"smooth"` (Gouraud: lit per vertex, Phase 3 S5). Smooth wants shared vertices with averaged normals |
| `alpha_cutout` | `false` | `true`: texels with alpha 0 are discarded. Textured materials only: on a flat material it is a warning and is not written (in `mesh_draw()` it would still switch on alpha compare, which with fog on discards fully fogged pixels) |
| `backface_cull` | `true` | the engine has one flag per mesh (`Mesh.backface_cull`): every material must say the same |

Group:

| Key | Value |
|---|---|
| `material` | index into `materials` |
| `vertices` | at least one `[px, py, pz, nx, ny, nz, s, t]`: position and normal in the engine's space (Y up, right-handed, local to the mesh; the object's transform places and sizes it), texture coordinates in texels (0..w and 0..h cover the texture once, `t` downwards) |
| `triangles` | at least one `[i, j, k]`, indices into the group's own `vertices`, counter-clockwise seen from the side the normals point to (front faces seen from outside) |

Numbers are stored as 32-bit floats: each is rounded to the nearest one, and one that rounds to a denormal (magnitude under 2⁻¹²⁶ ≈ 1.18 × 10⁻³⁸) to a zero of the same sign. To write a float so that it reads back exactly, print it with 9 significant digits (`%.9g`) and a negative zero as `-0.0` (`-0` is the integer 0).

### Rules (`tools/mesh_build.py`)

`python3 tools/mesh_build.py <in.json> -o <out.mesh>` (the Makefile rule `filesystem/meshes/%.mesh`; `--assets DIR` looks textures up in another folder, `--mesh-h FILE` reads the limits from another header) checks the following, and stops at the first error with its place in the file:

1. **Structure:** the keys and values of the tables above.
2. **Numbers:** every number finite and within the range of a 32-bit float, and **not denormal**: the tool flushes a value that rounds to a denormal to ±0 before any other check (so the normal and area checks see what the file holds), and the loader refuses one, because the VR4300 traps on a denormal operand (libdragon flushes denormal *results* only), in release builds too. **Positions** within ±1,000,000 and **texture coordinates** within ±32,768 (any material): sanity bounds, also checked by the loader, that keep `mesh_finalize()`'s sums of squares finite (an overflow traps in debug builds).
3. **Textures** (textured materials): `assets/<texture>.png` exists and is a PNG of exactly `texture_size`; it fits TMEM at RGBA16 (the sprites' default format; a CI4 rule comes with Phase 3 S6) with TMEM's 8-byte rows, as rdpq loads it (`rdpq_tex.c` pads each row and asserts height × pitch ≤ 4096): ⌈w × 2 / 8⌉ × 8 × h ≤ 4096 bytes, so 64 × 32 fits but 61 × 33 (128-byte rows, 4,224 bytes) does not; each side ≤ 256 (the record stores side − 1 in a byte).
4. **Normals:** unit length within 0.001.
5. **Texture coordinates** (textured materials): within ±1024 texels, the RDP's s10.5 range. Outside 0..w × 0..h is a warning: the sprite is clamped there, not tiled.
6. **Triangles:** indices inside the group; three different vertices; an area: |e1 × e2| > 10⁻⁶ × (longest edge)²; **winding:** (e1 × e2) · (n0 + n1 + n2) > 0, that is, the geometric normal points to the side of the average vertex normal.
7. **Every vertex** of a group is used by one of its triangles, and **every material** by a group.
8. **Back-face culling:** the same in every material.
9. **Limits,** read from `src/render/mesh.h` (`MESH_MAX_VERTICES`, `MESH_MAX_INDICES`, `MESH_MAX_MATERIALS`, `MESH_MAX_GROUPS`, `MESH_GROUP_MAX_VERTS`) so they cannot drift: materials, then indices, then groups and vertices after the split (step 10). The tool also refuses a header whose limits MSH1 version 1 cannot hold (counts over 65535, more than 256 materials, more than 32 vertices per group).
10. **Group split.** A group of more than `MESH_GROUP_MAX_VERTS` (32) vertices is split exactly as `mesh_finalize()` splits one (`rebuild_groups()` in `mesh_build.c`): if any group is over, every group's vertices are copied in the order its triangles first use them, and a group continues in a new one with the same material at the triangle that would take it past 32. Otherwise nothing moves. The file holds the result, so the group count is known at build time and the loaded mesh is the mesh `mesh_finalize()` would make of the same data. A split prints a note (`groups[3] (41 vertices) is split into 2 groups of at most 32 vertices`).

Warnings (printed, the build goes on): texture coordinates outside the texture, `alpha_cutout` on a flat material (not written). The output is a pure function of the input (the same bytes every time) and is written whole or not at all. `--selftest` runs the tool's own tests (CI, "Tools").

What a user sees:

```
error: assets/meshes/crate.json: groups[0].triangles[1] [0 3 2]: wound clockwise seen from the side its vertex normals point to (front faces are counter-clockwise seen from outside): swap two indices, or flip the normals
error: assets/meshes/plank.json: groups[0].vertices[2]: normal (0, 0.8, 0) has length 0.8, not 1 (within 0.001)
error: assets/meshes/lid.json: materials[0] ('lid'): texture 'lid_hd' is 64x64: 8192 bytes of TMEM as RGBA16 (rows padded to 8 bytes), over the 4096 bytes of TMEM
error: assets/meshes/disc.json: 18 face groups (max 16, MESH_MAX_GROUPS) after splitting groups to 32 vertices (groups over it: 0, 1, 2, 3, 4, 5, 6, 7, ...)
error: assets/meshes/typo.json:2:17: JSON error: Expecting ',' delimiter
```

`groups[0].triangles[1]` is the second triangle of the first group; the indices follow in brackets.

### MSH1 (`.mesh`), version 1

Big-endian (as the N64 reads it); every section starts 4-byte aligned. The loader reads every field byte by byte, so a little-endian host reads the same values.

| Section | Offset | Size |
|---|---|---|
| Header | 0 | 24 |
| Materials | 24 | 12 × M |
| Groups | 24 + 12M | 12 × G |
| Vertices | 24 + 12M + 12G | 32 × V |
| Indices | 24 + 12M + 12G + 32V | 2 × I, then 2 zero bytes when I is odd |
| Strings | after the indices | S |

The file is exactly 24 + 12M + 12G + 32V + 4⌈I / 2⌉ + S bytes: no trailing data.

**Header** (24 bytes):

| Offset | Type | Field |
|---|---|---|
| 0 | char[4] | magic `"MSH1"` |
| 4 | u16 | version: 1 |
| 6 | u16 | flags: bit 0 back-face culling (the mesh's `backface_cull`); bits 1–15 zero |
| 8 | u16 | M, materials: 1 .. `MESH_MAX_MATERIALS` |
| 10 | u16 | G, groups: 1 .. `MESH_MAX_GROUPS` |
| 12 | u16 | V, vertices: 1 .. `MESH_MAX_VERTICES` |
| 14 | u16 | I, indices: 3 .. `MESH_MAX_INDICES`, a multiple of 3 |
| 16 | u32 | S, string table bytes: 1 .. 65535 |
| 20 | u32 | CRC-32 of every byte after the header (offset 24 to the end): zlib's CRC-32 (IEEE 802.3, reflected, polynomial 0xEDB88320, initial value and final XOR 0xFFFFFFFF) |

**Material** (12 bytes):

| Offset | Type | Field |
|---|---|---|
| 0 | u8 | type: 0 flat colour, 1 textured |
| 1 | u8 | shading: 0 flat, 1 smooth |
| 2 | u8 | flags: bit 0 alpha cut-out (the tool sets it only on a textured material; the loader ignores it on a flat one), bit 1 back-face culling (the material's own value; the loader uses the header's); bits 2–7 zero |
| 3 | u8 | red (sRGB) |
| 4 | u8 | green |
| 5 | u8 | blue |
| 6 | u16 | texture name: offset into the string table; 0xFFFF for a flat material |
| 8 | u8 | texture width − 1 (1..256 texels); 0 for a flat material |
| 9 | u8 | texture height − 1; 0 for a flat material |
| 10 | u16 | reserved: zero |

**Group** (12 bytes), in index order:

| Offset | Type | Field |
|---|---|---|
| 0 | u8 | material index (< M) |
| 1 | u8 | vertex count, 1 .. `MESH_GROUP_MAX_VERTS` |
| 2 | u16 | first vertex |
| 4 | u16 | first index |
| 6 | u16 | index count, a multiple of 3, at least 3 |
| 8 | u32 | reserved: zero |

The groups tile the vertices and the indices: group 0 starts at vertex 0 and index 0, each next group where the previous one ended, the last one ends at V and I. A group's triangles use exactly its vertex range: every index lies in [first vertex, first vertex + vertex count) and every vertex of that range is used. `mesh_finalize()` then finds every range tight and keeps the file's groups as they are.

**Vertex** (32 bytes): eight IEEE-754 binary32 values, big-endian, the layout of `MeshVertex`: position x, y, z; normal x, y, z; texture s, t (texels). All finite and none denormal (±0 is fine); positions within ±1,000,000, normal components within ±2 (the tool writes unit normals), texture coordinates within ±32,768.

**Indices:** u16 each, global (as `Mesh.indices` holds them: a vertex number, not one local to the group), three per triangle; 2 zero bytes follow when I is odd.

**Strings:** NUL-terminated ASCII. Offset 0 holds the mesh's name; the texture names follow, each stored once. The table's last byte is NUL.

Reserved fields and flag bits must be zero, and the loader refuses a file where they are not. Later stages add material properties in them (S5 shading is already there; S8 and S11b) without a new format version; a file that uses them is refused by an older loader instead of being drawn wrong.

**What the loader checks,** before the builder runs:

| Check | Status |
|---|---|
| at least 24 bytes; magic `MSH1` | `MESH_LOAD_FORMAT` |
| version 1 | `MESH_LOAD_VERSION` |
| unknown header flags | `MESH_LOAD_FORMAT` |
| M, G, V, I over the `mesh.h` limits | `MESH_LOAD_LIMIT` |
| a count of zero, I not a multiple of 3, S of 0 or over 65535 | `MESH_LOAD_FORMAT` |
| the file size against the header (truncated, or trailing bytes) | `MESH_LOAD_FORMAT` |
| CRC-32 | `MESH_LOAD_CRC` |
| string table not ending in NUL | `MESH_LOAD_FORMAT` |
| material: type, shading, unknown flags, reserved bytes; a textured material's name inside the table and not empty; a flat material's texture fields 0xFFFF, 0, 0 | `MESH_LOAD_FORMAT` |
| group: reserved bytes | `MESH_LOAD_FORMAT` |
| group: vertex count over `MESH_GROUP_MAX_VERTS` | `MESH_LOAD_LIMIT` |
| group: material index, empty or partial triangles, not tiling the vertices and indices, an index outside its range, a vertex of its range no triangle uses | `MESH_LOAD_FORMAT` |
| the padding after the indices | `MESH_LOAD_FORMAT` |
| a vertex value that is NaN, infinite or denormal (judged by its bits, before any float operation: the VR4300 traps on a denormal operand) | `MESH_LOAD_FORMAT` |
| a position beyond ±1,000,000, a normal component beyond ±2, a texture coordinate beyond ±32,768 (`mesh_finalize()`'s sums of squares stay finite) | `MESH_LOAD_FORMAT` |

The loader builds a cut-out only for a textured material whose texture resolved: a cut-out bit on a flat material is ignored, not refused.

### The built-in shapes as assets

`assets/meshes/pillar.json`, `platform.json`, `pyramid.json` and `sphere.json` are `mesh_defs.c`'s shapes, written by the host tests (`test_mesh_dump_shapes()` in `tests/host/test_mesh_load.c`) with every float printed exactly. They are real ROM assets (the viewer lists them, and `pillar.mesh` is measured against the C pillar) and the tests' fixtures:

- The host tests build them with the real tool and check that each loads **bitwise equal** to the C shape built on the host: every vertex, index, group (ranges, material, planarity, centre, normal) and material, the bounds and the draw header.
- They are generated, never edited by hand: the tests also check that each committed file is exactly the dump. After a change to `mesh_defs.c`, run the host tests and copy the dump: `cp tests/host/build/mesh_dump/*.json assets/meshes/`.
- On the N64 the C shapes come out slightly different: newlib's `sinf`/`cosf` and libdragon's `-ffast-math` round some floats differently from the host's glibc. In ares, 18 of the pillar's 50 vertices, 6 of the pyramid's 16 and 34 of the sphere's 72 differ from the loaded ones in the last bits of a float (the platform not at all); indices, groups and planarity are identical. Bench = Assets compares `pillar.mesh` with the C pillar as two meshes of the same shape, not as bit-identical data.

| File | Vertices | Triangles | Groups | Bytes |
|---|---|---|---|---|
| `pillar.mesh` | 50 | 32 | 10 | 1,955 |
| `platform.mesh` | 24 | 12 | 6 | 957 |
| `pyramid.mesh` | 16 | 6 | 5 | 652 |
| `sphere.mesh` | 72 | 60 | 6 | 2,779 |

The host tests also build two fixtures from `tests/host/data/` (with their own small PNGs): `test_mesh_textured.json` (two textures of different sizes and a flat material: the resolver's calls, the flat fallback) and `test_mesh_fan.json` (one group of 41 vertices, which the tool splits into groups of 32 and 12 vertices, then a quad whose vertices are listed out of first-use order, which the split reorders too; all bit-identical to what `mesh_finalize()` makes of the same mesh built in C). Every corruption of the table above is tested on the textured fixture, each leaving the mesh empty, and so are the values just inside the bounds and a flat material's cut-out bit, which load.

## SceneObject Integration

Objects are managed through the scene system via generic callbacks. An `ObjectData` struct stored in `SceneObject.data` holds the mesh reference and behavior flags:

```c
typedef struct {
    const Mesh *mesh;           // Shared mesh reference (NOT owned)
    const char *name;           // Display name for HUD
    bool auto_rotate;
    float rotate_speed_x, rotate_speed_y;
} ObjectData;

// Generic draw callback (used by all mesh objects). It runs between every two
// mesh_draw calls, so it is ENGINE_HOT, pinned with the mesh phase (D35):
static ENGINE_HOT void object_draw(SceneObject *obj, const Camera *cam, const LightConfig *light) {
    ObjectData *data = (ObjectData *)obj->data;
    mat4_t model;
    mat4_from_srt(&model, &obj->scale,
                  obj->rotation.x, obj->rotation.y, obj->rotation.z,
                  &obj->position);
    // (the selected object is drawn with a brighter copy of `light`)
    mesh_draw(data->mesh, &model, cam, light);
}
```

`cam` and `light` are the scene's per-frame view copies (`scene_view_camera()` / `scene_view_light()`, [SCENE_SYSTEM.md](SCENE_SYSTEM.md)).

## N64 Constraints

| Constraint | Value | Impact |
|-----------|-------|--------|
| Max vertices per mesh | 512 | ~170 triangles. N64 games typically use 50-500 triangles per object. |
| Max indices per mesh | 1024 | Up to 341 triangles per mesh. |
| Max materials per mesh | 8 | One material = one RDP mode + one texture. |
| Max groups per mesh | 16 | Grouping triangles by material minimizes RDP state changes. |
| Max vertices per group | 32 | The vertex cache's size (Phase 3 S3); `mesh_finalize()` splits bigger groups. |
| TMEM | 4 KB | Only one texture tile loaded at a time. Groups upload their texture once. |
| Vertex memory | 32 B per vertex, 2 B per index | Exact size after `mesh_finalize()` (the pillar: 50 vertices + 96 indices = 1.8 KB), plus the draw header, face groups and materials (the pillar: 544 bytes) and up to ~3.8 KB of alignment in front of it (below). Drawing reads only the `draw` pointer from the `Mesh` struct, so where the struct sits does not matter (D26). |

### Geometry placement (S9.1, D26)

The VR4300's data cache is 8 KB and direct-mapped, so a mesh's vertex data evicts whatever else sits at the same address modulo 8 KB (its *colour*). Heap placement used to decide that: in S9, 4 KB of new static data moved the heap and put the pillar's vertices on the render stack's lines, and every mesh step lost 8–11 %. `mesh_finalize()` therefore allocates each geometry block 8 KB-aligned and places the data at an offset inside a colour window, `ENGINE_GEOMETRY_COLOUR_LO`–`_HI` (0x0520–0x0F1F, [src/engine/hot.h](../src/engine/hot.h)). The window is clear of the render stack (≈0x17F0–0x1DA0 in the debug build, as `tools/hot_data.py` computes it) and of the pinned data the mesh phase reads (0x0000–0x051B).

- Blocks are packed one after another through the window and wrap to its start. A block larger than the window starts at `LO`: up to 3 KB it ends below `ENGINE_GEOMETRY_COLOUR_MAX` (0x1120, where the mesh vertex cache starts; the 6×6 sphere's block is 2.9 KB), so the mesh phase reads nothing else at its colours; a bigger mesh reaches the vertex cache, and past ≈0x17F0 the render stack. The draw header, face groups and materials come first in the block, so they stay at the window's start whatever the mesh's size.
- `mesh_placement_reset()` restarts the packing. `scene_init()` calls it, so a scene's meshes take the same colours after every boot and reset.
- `tools/hot_data.py` (CI) fails if the colours a block may use share a line with the phase's stack or with pinned data it reads: up to `MAX` for the mesh phase, up to `HI` for the projected shadows (their scratch starts at 0x0F20).
- Cost: the bytes in front of each block's colour are unused, 1.3–3.8 KB per mesh (`LO` to `HI` − 16; +22 KB of heap in the benchmark scene when placement was introduced, [BENCHMARKS.md](BENCHMARKS.md), "Phase 2 · S9.1").
- Not placed: the `Mesh` struct itself, which lives wherever its owner puts it. Drawing reads only its `draw` pointer, once per object, which is why the face groups and materials are copied into the block: while drawing read them from the `Mesh` once per group, a `LAYOUT_PAD=448` build moved mesh steps by 4–7 % ([BENCHMARKS.md](BENCHMARKS.md), "Phase 3 · S3a").

## Performance Notes & Optimization Lessons

- **Frustum culling**: Entire mesh rejected with one bounding sphere test (6 plane dot products).
- **Backface culling**: once per planar group (skips ~50 % of groups on convex objects); per triangle for curved groups.
- **Vertex cache**: each vertex of a visible group is transformed once, not once per triangle corner (a pillar's drawn triangles use 25 vertices for 48 corners, a sphere's 72 for 180). Against transforming every corner it saves 25 % of `mesh_tris` per drawn triangle on pillars and 31 % on spheres (Bench = Mesh, [BENCHMARKS.md](BENCHMARKS.md), "Phase 3 · S3a").
- **Winding**: front faces are counter-clockwise seen from outside the mesh. The per-triangle cull and the projected shadows depend on it; `tests/host/test_mesh.c` checks the `mesh_defs` shapes (winding, planar groups, the sphere visible from every side).
- **Code placement**: `mesh_draw` and its per-triangle callees are `ENGINE_HOT` (linked in the hot-text block). A triangle loop that collides with `rdpq_triangle_rsp` in the direct-mapped I-cache costs ~1,100 cycles per triangle (HARDWARE.md, D25).
- **RDP mode batching**: `rdpq_set_mode_standard()` is expensive — it resets the entire RDP pipeline. Only called when the material **type** or **alpha cutout** changes between groups, not per-group. For a mesh where all groups share the same type (e.g., all textured), mode is set exactly once.
- **Per-group lighting**: Normal transform + `lighting_calculate()` computed once per planar group. An early version computed these per-triangle, which doubled the lighting work for no visual difference in flat shading; only curved groups still light per triangle.
- **Bounding sphere scale**: Uses squared column lengths with a single `sqrtf` at the end, rather than 3 separate `sqrtf` calls. `sqrtf` is expensive on the N64's MIPS FPU.

### Optimization History

The initial mesh_draw implementation caused a significant frame rate regression (sub-30 FPS) on hardware despite rendering the same 12-triangle cube. Root causes:

| Issue | Cost | Fix |
|-------|------|-----|
| `rdpq_set_mode_standard()` called 6x (per group) instead of 1x | Each call resets entire RDP pipeline | Only reset when material type changes |
| Normal transform + lighting per-triangle (12x) instead of per-face (6x) | Doubled `lighting_calculate()` + `sqrtf` calls | Compute once per group |
| 3x `sqrtf` for bounding sphere scale extraction | Expensive FPU ops | Compare squared lengths, one `sqrtf` at end |

**Lesson**: On the N64, minimizing RDP state changes is as important as minimizing triangle count. A single `rdpq_set_mode_standard()` call can cost more than several `rdpq_triangle()` calls.

## Future: T3D Migration

Tiny3D (transform and lighting on the RSP) is Milestone 1, planned for Phase 4 as a parallel render path ([ROADMAP_v2.md](ROADMAP_v2.md) §8): Tiny3D objects get their own object data and draw callback through `SceneObject.on_draw`, while `mesh_draw()` and the other CPU layers (floor, particles, billboards, shadows, HUD) stay as they are. Should a `Mesh` ever dispatch to Tiny3D from inside `mesh_draw()` instead, the model pointer belongs in the draw header (`MeshDraw`): `mesh_draw()` reads nothing else from the `Mesh`.

## Source Files

| File | Purpose |
|------|---------|
| [src/render/mesh.h](../src/render/mesh.h) | Mesh, MeshDraw, Material, MeshVertex, MeshFaceGroup structs, limits, API, inline helpers |
| [src/render/mesh_build.c](../src/render/mesh_build.c) | Builder functions, `mesh_finalize()` (vertex ranges, geometry placement, the draw header), `mesh_set_material()`, bounds and group analysis (host-testable) |
| [src/render/mesh.c](../src/render/mesh.c) | `mesh_draw()` and the vertex cache (hot path) |
| [src/engine/hot.h](../src/engine/hot.h) | `ENGINE_GEOMETRY_COLOUR_LO/HI/MAX`: the geometry colour window |
| [src/render/mesh_defs.h](../src/render/mesh_defs.h) | Shape library API (pillar, platform, pyramid, sphere) |
| [src/render/mesh_defs.c](../src/render/mesh_defs.c) | Geometry generators for each shape |
| [src/render/mesh_load.h](../src/render/mesh_load.h), [mesh_load.c](../src/render/mesh_load.c) | Runtime meshes: `mesh_load()` / `mesh_parse()` (MSH1 validation, then the builder) |
| [tools/mesh_build.py](../tools/mesh_build.py) | JSON source → MSH1, the rules and the group split (`--selftest`) |
| [tools/blender_mesh_export.py](../tools/blender_mesh_export.py) | Blender → C builder code or the JSON source ([BLENDER_MCP.md](BLENDER_MCP.md)) |
| `assets/meshes/*.json` | Runtime mesh sources; the four built-in shapes, generated by the host tests |
| [src/render/cube.c](../src/render/cube.c) | Cube geometry (textured, built on Mesh) |
| [tests/host/test_mesh.c](../tests/host/test_mesh.c) | Host tests: `mesh_finalize()` (exact-size block), face-group vertex ranges, geometry placement, the draw header and `mesh_set_material()`, and the shape library's winding, planar groups and sphere visibility |
| [tests/host/test_mesh_load.c](../tests/host/test_mesh_load.c) | Host tests: the shapes' JSON dump, their bitwise round trip through the tool and the loader, textures and the resolver, the group split, every corrupt file refused |

# Mesh System

A general-purpose 3D mesh type that separates geometry definition from rendering. Any 3D object — cube, pillar, crate, character model — uses the same `Mesh` struct and `mesh_draw()` rendering path.

## Why

Before this system, adding a new 3D object meant writing ~180 lines of C with hardcoded vertex positions, face normals, UV coordinates, RDP mode setup, transform math, backface culling, and lighting calculation. The cube was the only renderable object, and its geometry was inseparable from its rendering code.

The Mesh abstraction separates **what** to draw (geometry + materials) from **how** to draw it (transforms + RDP rendering). This makes adding new objects trivial and is the foundation of the CPU render path: multi-object scenes and model loading ([runtime meshes](#runtime-meshes-phase-3-s4), Phase 3 S4). RSP-accelerated rendering with Tiny3D is planned as a second path beside it, not inside it ([Tiny3D](#tiny3d-a-second-path-not-a-mesh-backend)).

## Architecture

```
Mesh (geometry + materials)                     built with mesh_build.c
├── MeshVertex[]     — positions, normals, UVs in local space   ┐ build arrays; after
├── uint16_t[]       — triangle index buffer                    ┘ mesh_finalize() in the block
├── Material[]       — RDP rendering state (texture/color per group)
├── MeshFaceGroup[]  — groups of triangles sharing a material, each with one
│                      vertex range (≤ 32), a precomputed centre, normal and planar flag
├── Bounding sphere  — for frustum culling
└── draw ──────────► geometry block (exact size, at a fixed D-cache colour, written
                     by mesh_finalize(); it starts at `draw`, inside a page it may share
                     with other meshes' blocks, which `block` points to):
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
enum { MATERIAL_DECAL = 1 << 0 };                       // Material.flags (Phase 3 S8)

typedef struct {
    MaterialType type;
    uint8_t shading;        // MATERIAL_SHADE_FLAT / _SMOOTH
    uint8_t transparency;   // 255 - opacity (Phase 3 S8): 0 opaque
    uint8_t flags;          // MATERIAL_DECAL
    int texture_slot;       // Index into texture system (-1 = no texture)
    uint8_t base_color[3];  // RGB base color (modulated by lighting)
    bool alpha_cutout;      // Discard pixels with alpha=0 (for sprites); a translucent material ignores it
} Material;                 // 12 bytes (_Static_assert): the draw header copies them

#define MATERIAL_TRANSPARENCY(opacity) /* 255 - opacity, the opacity clamped to 0..255 */
static inline uint8_t material_opacity(const Material *m);
```

| Field | Description |
|-------|-------------|
| `type` | Determines RDP combiner mode. `TEXTURED` samples a texture and multiplies by the colour. `FLAT_COLOR` uses only the colour. |
| `shading` | `MATERIAL_SHADE_FLAT` (0, what a zero-initialised material gets): one colour per planar group or curved triangle. `MATERIAL_SHADE_SMOOTH`: lit per vertex and interpolated by the RDP (Gouraud), in the shade triangle formats ([RENDERING.md](RENDERING.md), "Smooth shading"). It needs per-vertex normals that describe the surface (shared or averaged across faces). `mesh_set_shading_override()` can draw every smooth material flat. |
| `transparency` | Phase 3 S8: 255 minus the opacity, so 0 (a zero-initialised material) is opaque. Write it as `MATERIAL_TRANSPARENCY(opacity)`, opacity 0..255; read the opacity with `material_opacity()`. Above 0 the material's groups are drawn blended without Z write, and a mesh with such a group is ordered as a translucent object ([RENDERING.md](RENDERING.md#transparency-phase-3-s8)). It took two bytes that were padding before `texture_slot`, with `flags`: `Material` is still 12 bytes. |
| `flags` | `MATERIAL_DECAL`: the group is drawn in the RDP's decal Z mode, without Z write, on what was drawn before it in the same plane ([RENDERING.md](RENDERING.md#decals-phase-3-s8)). |
| `texture_slot` | Which slot in the texture system to upload. -1 for untextured materials. |
| `base_color` | RGB color modulated by lighting. For textured materials, this tints the texture. For flat materials, this is the surface color. |
| `alpha_cutout` | Enables alpha compare so transparent texels are discarded (the billboard quad). Ignored while the material is translucent: a texel of alpha 0 blends to nothing anyway. |

**Translucent materials** in short (the whole story, with the draw order and the limits, is [RENDERING.md](RENDERING.md#transparency-phase-3-s8)):

```c
int mat = mesh_add_material(&glass, MATERIAL_FLAT(70, 120, 245,
                                                  .transparency = MATERIAL_TRANSPARENCY(140)));  // opacity 140 of 255
```

After `mesh_finalize()` change it with `mesh_set_material()`, which also updates `Mesh.translucent`; `mesh_is_translucent(mesh)` reads that flag. A mesh with at least one translucent group with triangles is one translucent object, opaque groups included: they draw in their group order, so put them first. `MATERIAL_TRANSPARENCY(opacity)` clamps to 0..255 (300 is opaque, not a wrap) and is a constant expression, usable in static initialisers.

**Build every `Material` with a designated initialiser** (every field not named is zero: flat shading, opaque, no flags, no cut-out), or with the initialisers `MATERIAL_FLAT(r, g, b, ...)` and `MATERIAL_TEX(slot, ...)` (audit finding F20: `MATERIAL_TEXTURED` is 0, so a zeroed material is textured on slot 0; the enum keeps its order for MSH1 and the mode key), which take further fields after the fixed ones (`MATERIAL_TEX(slot, .alpha_cutout = true)`). Never fill a `Material` field by field on the stack: libdragon compiles with `-ftrivial-auto-var-init=pattern`, which leaves 0xFE in every field not set, so such a material would draw at opacity 1 through the translucent path. `mesh_add_material()` and `mesh_set_material()` assert on `flags` bits outside `MATERIAL_FLAGS_KNOWN` and name that cause.

**Material effects** (Phase 3 S11b; the whole story, with costs and limits, is [RENDERING.md](RENDERING.md#material-effects-phase-3-s11b)). A textured material may scroll, carry a detail texture or draw its mipmaps. The effects do not fit in the 12-byte `Material`, which the draw header copies for every material, so they live in a 16-byte `MaterialFx` record placed after the materials in the geometry block, and only a material added with `mesh_add_material_fx()` has one:

```c
int water = mesh_add_material_fx(&pond, MATERIAL_TEX(slot_water, .shading = MATERIAL_SHADE_SMOOTH),
                                 &MATERIAL_FX_DEF(.scroll_s = MATERIAL_FX_RATE(5), .scroll_t = MATERIAL_FX_RATE(1.5)));
```

The builder sets `MATERIAL_FX` in the material's `flags` (never set it by hand) and keeps your `texture_slot` in the record: in the drawn copy, `texture_slot` holds a handle to the record, which `texture_bind()` recognises and sends to the effects' bind. So read a material's slot with `mesh_material_slot()`, not from `Mesh.materials[i].texture_slot`, and its effects with `mesh_material_fx()`. `mesh_set_material()` on such a material draws it without effects from then on; `mesh_set_material_fx()` changes or restores them.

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

**Vertex ranges (Phase 3 S3).** `mesh_draw()` transforms a visible group's vertices once, so each group must use one contiguous range of at most `MESH_GROUP_MAX_VERTS` (32) vertices, all of them referenced by its triangles. `mesh_finalize()` arranges it: a builder that adds each group's vertices after `mesh_begin_group()` already has such ranges (every built-in shape), and nothing changes. Otherwise it rebuilds the groups: each group's vertices are copied in the order its triangles first use them (a vertex shared by two groups is duplicated) and the indices are rewritten; a group that uses more than 32 vertices is split into several groups with its material, grown over adjacent triangles so that few vertices end up on the seams ([Groups over 32 vertices](#groups-over-32-vertices-the-split-phase-3-s12c)). `mesh_analyze_group()` then runs on the new groups. A mesh that cannot be arranged within `MESH_MAX_GROUPS` / `MESH_MAX_VERTICES` asserts in debug builds and is not drawn in release builds.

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
    bool translucent;           // A group with triangles has a translucent material (Phase 3 S8):
                                //   beside draw, so the draw-order scans read one line per mesh
    bool finalized;             // No more vertices or triangles can be added
    MeshVertex *vertices;       // Vertex array (heap)
    uint16_t *indices;          // Index array, 3 per triangle (heap)
    int vertex_count;
    int index_count;
    int vertex_capacity;        // Allocated entries while building
    int index_capacity;
    void *block;                // After mesh_finalize(): the page holding the block (one reference)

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
| `vertices`, `indices` | While building: separate arrays that start at 16 vertices / 48 indices and double as needed. After `mesh_finalize()`: one exact-size block (the draw header, face groups and materials, then vertices and indices) at a fixed D-cache colour (see [Geometry placement](#geometry-placement-s91-d26)), starting at `draw` (roadmap D8; every mesh used to reserve 512 vertices + 1024 indices, about 18 KB). |
| `block` | After `mesh_finalize()`: the page that holds the block, an allocation the mesh may share with other meshes' blocks (Phase 3 S12c). The mesh holds one reference to it; only `mesh_cleanup()` releases it (never `free()` it), and the page is freed with its last reference. NULL while building and for an empty mesh. |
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

The block is laid out as the header (48 bytes), the face groups (48 bytes each), the materials, the materials' effect records (16 bytes each, Phase 3 S11b; none for most meshes), then the vertices (16-byte aligned) and the indices. `mesh_draw()` and `shadow_draw_projected()` read only `mesh->draw` from the `Mesh`. A material changed after finalizing goes through `mesh_set_material()`, which updates both copies and `Mesh.translucent` (billboards change their texture and colour per draw); set `backface_cull` before `mesh_finalize()`. `mesh_is_translucent(mesh)` reads `Mesh.translucent` (false for an unfinalized or empty mesh): the draw-order scans read it for every entry, so it sits in the `Mesh` beside `draw`, not in the header, which would cost one more dependent cache line per entry.

### Building

Build a mesh by adding materials, then adding face groups with vertices and triangles. The builder lives in `mesh_build.c`, which has no rendering dependencies and is compiled into the host unit tests.

```c
int  mesh_add_material(Mesh *mesh, Material mat);
int  mesh_add_material_fx(Mesh *mesh, Material mat, const MaterialFx *fx);   // Phase 3 S11b: with effects
int  mesh_add_vertex(Mesh *mesh, MeshVertex vert);
void mesh_add_triangle(Mesh *mesh, uint16_t i0, uint16_t i1, uint16_t i2);
int  mesh_begin_group(Mesh *mesh, int material_index);
void mesh_end_group(Mesh *mesh);
void mesh_finalize(Mesh *mesh);         // last step: vertex ranges, bounds, group analysis, geometry block
void mesh_set_material(Mesh *mesh, int index, Material mat);   // before or after finalizing
bool mesh_set_material_fx(Mesh *mesh, int index, Material mat, const MaterialFx *fx);  // the same with effects
const MaterialFx *mesh_material_fx(const Mesh *mesh, int index);   // NULL: no effects
int  mesh_material_slot(const Mesh *mesh, int index);   // the slot its texture comes from (-1: none)
void mesh_placement_reset(void);        // restart the geometry placement (scene_init() calls it)
void mesh_placement_trim(void);         // end the open page when a batch of loading is done
void mesh_placement_stats(MeshPlacementStats *out);   // what the placement holds (MESH_HEAP's numbers)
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
| `mesh_add_material_fx` | Material index or -1 | `mesh_add_material()` with effects (Phase 3 S11b): the record is checked and placed in the block by `mesh_finalize()`. On an untextured material the effects are dropped (logged once); see [RENDERING.md](RENDERING.md#material-effects-phase-3-s11b) for what is clamped or dropped |
| `mesh_set_material` | void | Replaces a material, before or after `mesh_finalize()` (both copies); an out-of-range index is ignored. A material that had effects is drawn without them from then on |
| `mesh_set_material_fx` | true, or false when the material was not added with effects | Replaces a material and its effects, before or after `mesh_finalize()` (the record's room is reserved when it is added): switch mipmaps or a scroll at run time |
| `mesh_add_vertex` | Vertex index (0-511) or -1 | Grows the build array as needed; -1 after `mesh_finalize()` |
| `mesh_add_triangle` | void | Adds 3 indices; auto-updates current group's count |
| `mesh_begin_group` | Group index (0-15) or -1 | Sets index_start to current index count |
| `mesh_end_group` | void | No-op (group count tracked automatically) |
| `mesh_finalize` | void | Gives every face group its vertex range (rebuilding and splitting groups if needed), calls `mesh_compute_bounds()`, then packs the draw header, face groups, materials, vertices and indices into one exact-size block at a fixed D-cache colour. Every builder ends with it |
| `mesh_placement_reset` | void | Restarts the geometry placement at the window's first colour; `scene_init()` calls it |
| `mesh_placement_trim` | void | Shrinks the open page to its blocks, giving the rest of the window back; the packing goes on at the same colour in a new page. Call it after a batch of loading: the scene system calls it after `on_init`, a scene that loads meshes later calls it after that load ([Geometry placement](#geometry-placement-s91-d26)) |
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

`mesh_set_shading_override(MESH_SHADING_FLAT)` draws every smooth material flat until it is set back to `MESH_SHADING_MATERIAL` (the default); `mesh_draw()` reads it once per draw, in release builds too. The Legacy scene applies its Lighting > Shading option with it, the viewer toggles it with C-Right, Bench = Shade sets it every step, and Bench = Mesh sets it to flat every step, so it stays the flat reference of the golden RDP captures. It is engine-wide state: every `scene_init()` puts it back to the game's default unless the scene sets `SCENE_INHERIT_SHADING` ([SCENE_SYSTEM.md](SCENE_SYSTEM.md#what-a-scene-starts-from)), so a scene sets it and leaves it; a benchmark kind puts it back in its teardown, between the steps of one scene.

`mesh_debug_set_no_reuse(true)` (debug builds) refills the records for every triangle, transforming its three corners as the renderer did before S3: the difference in `mesh_tris` is what vertex reuse saves (Bench = Mesh variants 6 and 7). A smooth group's corners are then lit by the cold copy of the per-vertex loop. `mesh_debug_set_world_light(true)` (debug builds) lights smooth groups in world space whatever the model matrix (Bench = Shade variants 10 and 11).

`mesh_debug_set_skip_submit(true)` (debug builds; a no-op in release) makes `mesh_draw()` do all of the above except the `rdpq_triangle()` call. The corners go to a function the compiler cannot see through, so their transform is not optimised away. Bench = Mesh uses it to measure what submitting costs (Phase 3 S1).

## Usage Example: Cube

The cube (`src/render/cube.h`) is a unit cube (−1..1) with 6 materials, one per face, each tinting its texture with its own base colour, and 6 face groups. `cube_init(face_slots)` builds it from six texture slots in `CubeFace` order (front +Z, back −Z, top +Y, bottom −Y, right +X, left −X); `cube_get_mesh()` returns it for a scene object (`SceneObject.mesh`: the engine draws it); `cube_cleanup()` frees it. Which slots, and which sprites are in them, is the game's (until Wave 5 the engine fixed both, finding F14): the demo's six faces are `game_cube_slots` in `src/scenes/game_textures.h`, declared in its scenes' `texture_paths`.

```c
#include "../render/cube.h"
#include "../render/texture.h"

// The scene's Scene initialiser declares the six sprites in slots 0-5, so
// scene_init() has loaded them when on_init runs
static const int my_faces[CUBE_FACES] = {0, 1, 2, 3, 4, 5};

static void my_init(Scene *scene) {
    cube_init(my_faces);                // or cube_init(NULL): six flat faces in their colours
    scene_add_object(scene, &SCENE_OBJECT(.mesh = cube_get_mesh(), .scale = {40, 40, 40}));   // drawn by the engine
}
static void my_cleanup(Scene *scene) {
    cube_cleanup();
}
```

- A face whose slot is negative is drawn flat in its colour (`MATERIAL_FLAT`), so `cube_init(NULL)` builds an untextured cube.
- Each face's texture coordinates span the sprite its slot holds **when `cube_init()` runs** (`texture_slot_size()`; since Wave 5, finding F37: before, 32×32 for every face). A face whose slot is empty then gets coordinates for `TEX_SIZE_DEFAULT` (32) and a log line in debug builds; load the textures first.
- One cube at a time: the mesh is a static of `cube.c`. A second, differently textured cube is a mesh of your own built the same way (`cube.c` is 110 lines), or the same cube with `mesh_set_material()` per draw as the billboards do.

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
#include "../render/mesh_textures.h"

static Mesh         crate;
static MeshTextures crate_tex;          // the sprites its materials name, loaded on demand

// on_init, after scene_init() has reset the geometry placement:
mesh_textures_init(&crate_tex, NULL);   // rom:/<name>.sprite into the free slots of 8-15
MeshLoadStatus st = mesh_load(&crate, "rom:/meshes/crate.mesh", mesh_textures_resolve, &crate_tex);
if (st != MESH_LOAD_OK) debugf("crate: %s\n", mesh_load_status_name(st));    // crate is empty: draws nothing
// on_cleanup:
mesh_cleanup(&crate);
mesh_textures_free(&crate_tex);         // its sprites, once the RDP is past them (D43)
```

The resolver decides each textured material's slot; the engine's, `mesh_textures_resolve()`, is described [below](#the-textures-of-a-runtime-mesh). A game with a fixed slot plan writes its own instead (a `MeshTextureResolver`: a name and a size in, a slot or −1 out):

```c
// Texture names in the file are sprite base names: map them to slots the scene has loaded
static int crate_textures(const char *name, int w, int h, void *ctx) {
    (void)w; (void)h; (void)ctx;
    return strcmp(name, "crate") == 0 ? 6 : -1;     // slot 6 holds rom:/crate.sprite; -1: flat in its base colour
}
```

| | Behaviour |
|---|---|
| `mesh_parse(out, data, size, resolve, ctx)` | Validates the whole file first (table below), then builds `out` through `mesh_init`, `mesh_add_material`, `mesh_begin_group`, `mesh_add_vertex`, `mesh_add_triangle`, `mesh_end_group`, `mesh_finalize`. The builder functions fail silently past their limits, so nothing reaches them unchecked. `out` needs no `mesh_init()`; what it held before is not freed. |
| `mesh_load(out, path, resolve, ctx)` | Reads the file whole with stdio (`rom:/` through the DFS) into a temporary buffer, calls `mesh_parse()`, frees the buffer. A file larger than any mesh within the limits (~84 KB) is refused before allocating (`MESH_LOAD_LIMIT`). |
| On failure | `out` is left empty: no memory held, finalized with no geometry, so `mesh_draw()` draws nothing (no assert) and `mesh_cleanup()` frees nothing. The reason goes to the log in debug builds (`mesh_parse: ...`, `mesh_load: <path>: <status>`). |
| Resolver | Called once per textured material, in material order, only for a file that passed validation, with the texture's name (valid during the call) and size. A slot ≥ 0 makes the material `MATERIAL_TEXTURED` with that slot. A result < 0, or a NULL resolver, makes it `MATERIAL_FLAT_COLOR` in its base colour without cut-out (a cut-out needs a texture), with a warning in the log; the load still succeeds. A material with effects (Phase 3 S11b) calls it a second time, right after, for its detail texture: a result < 0 drops only the detail (logged). |
| Effects | A material's effect record becomes its `MaterialFx` (`mesh_add_material_fx()`, Phase 3 S11b, [RENDERING.md](RENDERING.md#material-effects-phase-3-s11b)): scroll rates, detail texture, scale and scroll, mipmaps. A material whose texture does not resolve drops its effects with it. |
| Shading | The material record's shading byte becomes `Material.shading` (Phase 3 S5): `"smooth"` materials are lit per vertex, `"flat"` ones as before. |
| Opacity, decal | The record's transparency byte becomes `Material.transparency` and its decal bit `MATERIAL_DECAL` (Phase 3 S8). A translucent material stays translucent when its texture does not resolve (drawn flat in its base colour, blended). |
| Memory | The file buffer while loading (the file's size), the build arrays while building, then the geometry block as for a C mesh (including the alignment in front of its colour). A loaded mesh has the same `vertex_count`, groups and block size as the same mesh built in C. |
| Statuses | `MESH_LOAD_IO` (cannot open or read), `_FORMAT`, `_VERSION`, `_CRC`, `_LIMIT`, `_NOMEM` (build arrays or the geometry block; `mesh_finalize()` itself asserts on that in debug builds). `MESH_LOAD_TEXTURE` is reserved: an unresolved texture is not an error. |

Code size: the loader is 2.7 KB of code and 180 bytes of constants in a release build (3.5 KB + 1.2 KB of log strings in debug), linked only once something calls it.

### The textures of a runtime mesh

A mesh file names each textured material's sprite and the size in texels its texture coordinates were made for; it holds no slot numbers. The engine's resolver, `mesh_textures_resolve()` (`src/render/mesh_textures.h`, Wave 5, finding F15: until then it lived in the mesh viewer and the Showcase borrowed it), turns names into slots on demand:

1. A name it has seen before (another material, another mesh resolved through the same `MeshTextures`) gets the same slot, if the size matches.
2. A new name: it builds the path `prefix + name + suffix` (`rom:/<name>.sprite` by default), looks for the file (`stat()`, so a missing sprite is no assert), loads it once to check its size against the mesh's and that it fits TMEM, then loads it into the **lowest free slot of its range** (`texture_load()`, [TEXTURES.md](TEXTURES.md#slots-on-demand-texture_load)).
3. Anything else — the sprite missing, another size, too big for TMEM, no free slot in the range, `MESH_TEXTURES_MAX` names already tracked — answers −1: the material is drawn flat in its base colour, and the load still succeeds. Debug builds log one row per request, `<log_row>,<name>,<result>,<sprite w>,<sprite h>,<mesh w>,<mesh h>,<slot>` with result `ok`, `size`, `missing`, `tmem` or `noslot`, and the table or range limit once per boot.

`MeshTextures` records what it loaded, so one `mesh_textures_free()` gives every slot back (each sprite once the RDP is past the frames that use it, D43; no wait, so it is safe in cleanup and update code). Several meshes can share one `MeshTextures`: the Showcase resolves all its 18 files through one, and the crate's texture is loaded once.

| Configuration (`MeshTexturesConfig`) | Default | What it sets |
|---|---|---|
| `prefix`, `suffix` | `"rom:/"`, `".sprite"` (`MESH_TEXTURES_PREFIX_DEFAULT`, `_SUFFIX_DEFAULT`) | where the sprites are: `rom:/textures/` for a game that keeps them in a folder; `rom:/tex16/` for Bench = TMEM's RGBA16 twins |
| `slot_lo`, `slot_hi` | the upper half of the slots, 8–15 (`MESH_TEXTURES_SLOT_LO_DEFAULT`, `_HI_DEFAULT`) | the slots it may load into; keep them apart from the slots the game numbers itself |
| `log_row` | `"MESH_TEX"` (`MESH_TEXTURES_ROW_DEFAULT`) | the debug rows' name (the viewer's `VIEWER_TEX`, the Showcase's `SHOW_TEX`) |

```c
#include "../render/mesh_load.h"
#include "../render/mesh_lod.h"
#include "../render/mesh_textures.h"

static MeshTextures props_tex;
static MeshLodChain column;
static Mesh         crate;

static void props_init(Scene *scene) {
    (void)scene;
    // The defaults with a folder of the game's own (a later field wins)
    mesh_textures_init(&props_tex, &MESH_TEXTURES_CONFIG(.prefix = "rom:/props/", .log_row = "PROPS_TEX"));
    mesh_lod_chain_load(&column, "rom:/meshes", "column", NULL, mesh_textures_resolve, &props_tex);
    mesh_load(&crate, "rom:/meshes/crate.mesh", mesh_textures_resolve, &props_tex);
    // props_tex.loaded, .failed, .mismatched, .bytes: what happened (the viewer's HUD shows them)
}

static void props_cleanup(Scene *scene) {
    (void)scene;
    mesh_lod_chain_free(&column);
    mesh_cleanup(&crate);
    mesh_textures_free(&props_tex);
}
```

- **Limits.** `MESH_TEXTURES_MAX` (8, `#ifndef`) distinct sprites per `MeshTextures` (37 bytes each; a `MeshTextures` is 336 bytes); names of up to 31 characters (`MESH_TEXTURES_NAME`); paths of up to 95 (`MESH_TEXTURES_PATH`). The range shares the 16 global slots with everything else: a slot taken by other code is skipped.
- **Initialise first.** `mesh_textures_init()` sets the configuration; a `MeshTextures` left zeroed resolves into slot 0 alone.
- **Free after the meshes.** Call `mesh_textures_free()` once the meshes it resolved are cleaned up or no longer drawn: their materials keep the slot numbers, so a mesh drawn afterwards asserts in `texture_bind()` in debug builds (the slot is not loaded) and, in release builds, draws with whatever texture TILE0 holds, or with the texture a later load put in that slot.
- **No twin rule.** Choosing between a sprite and an RGBA16 twin (Bench = TMEM's `rom:/tex16/`) is the game's: give the resolver the other prefix.
- **Cost.** Load code only. Per new name: a `stat()` (one walk of the ROM's directory), the sprite loaded twice (the check, then the slot), and a scan of the table and the 16 slots; `check_ticks` holds the checks' time, which the viewer leaves out of its load times. 2.2 KB of code in a release build (3.0 KB in debug), linked once something calls it.
- **Pure part.** The table (`mesh_textures_assign()`, `_set_loaded()`, `_size_matches()`, `_release()`, `_path()`, `mesh_textures.c`) has no libdragon calls and is host-tested in `tests/host/test_mesh_textures.c`; the loading is `mesh_textures_load.c`.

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
| `alpha` | `255` | the opacity, an integer 0–255 (Phase 3 S8): below 255 the material is translucent, drawn blended and ordered back to front ([RENDERING.md](RENDERING.md#transparency-phase-3-s8)). One opacity per material: a texture's own alpha only multiplies it |
| `shading` | `"flat"` | `"flat"` or `"smooth"` (Gouraud: lit per vertex, Phase 3 S5). Smooth wants shared vertices with averaged normals |
| `alpha_cutout` | `false` | `true`: texels with alpha 0 are discarded. Textured materials only: on a flat material it is a warning and is not written (in `mesh_draw()` it would still switch on alpha compare, which with fog on discards fully fogged pixels). Ignored while the material is translucent |
| `decal` | `false` | `true`: the material's groups are decals, drawn in the RDP's decal Z mode on what was drawn before them in the same plane (Phase 3 S8, [RENDERING.md](RENDERING.md#decals-phase-3-s8)). From Blender: the custom property `n64_decal` |
| `backface_cull` | `true` | the engine has one flag per mesh (`Mesh.backface_cull`): every material must say the same |
| `repeat` | `true` with any effect below, else `false` | textured materials (Phase 3 S11b, [RENDERING.md](RENDERING.md#material-effects-phase-3-s11b)): the texture repeats across the surface (texture coordinates beyond its size tile it). Every effect repeats; `"repeat": true` alone makes a tiling texture with no other effect; `false` with an effect is an error |
| `scroll` | `[0, 0]` | `[s, t]` texels per second the texture scrolls, numbers within ±2047.9 (stored in 1/16 texel per second, `MATERIAL_FX_RATE_ONE`, rounded to the nearest with halves away from zero, as `MATERIAL_FX_RATE()` rounds the same number in C: a rate written in C and in a file is the same record) |
| `detail` | none | a detail texture multiplied over this one: an object of `texture` and `texture_size` (as the material's), `scale` (detail texels per base texel, a power of two from 1/1024 to 32; default 1) and `scroll` (`[s, t]` in its own texels per second; default `[0, 0]`) |
| `mipmap` | `false` | `true`: draw the texture's mip levels (its `assets/<texture>.mksprite` must hold `--mipmap BOX`) |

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
9. **Effects** (Phase 3 S11b): only on a textured material; every texture an effect uses has sides that are powers of two; the sprite's format comes from its `.mksprite` sidecar (`--format`, which an effect texture's sidecar must name; no sidecar: the Makefile's RGBA16) and must not be RGBA32; the texture, with its mip levels when its sidecar has `--mipmap`, fits TMEM (a colour-indexed one the lower half); `mipmap` needs `--mipmap BOX` and levels mksprite will make (`'mipmap': mksprite makes no mip levels` for a 64×32 RGBA16 texture, whose first level fills TMEM); a `detail` texture exists with its size, is colour-indexed exactly when the base is, and fits TMEM beside the base as the TMEM owner places them (`tmem_fits_pair()`: a texture of 4 blocks or more starts on a 4-block boundary; no CI8 in a pair); `scale` is a power of two within `MATERIAL_FX_DETAIL_SCALE_MIN`..`MAX`; rates are within `MATERIAL_FX_RATE_MAX`; `mipmap` and `detail` not together, nor either with `alpha_cutout` (2-cycle mode). The limits are read from `mesh.h`. Texture coordinates beyond the texture are no warning on an effect material: it repeats.
10. **Limits,** read from `src/render/mesh.h` (`MESH_MAX_VERTICES`, `MESH_MAX_INDICES`, `MESH_MAX_MATERIALS`, `MESH_MAX_GROUPS`, `MESH_GROUP_MAX_VERTS`) so they cannot drift: materials, then indices, then groups and vertices after the split (step 11). The tool also refuses a header whose limits MSH1 version 1 cannot hold (counts over 65535, more than 256 materials, more than 32 vertices per group).
11. **Group split.** A group of more than `MESH_GROUP_MAX_VERTS` (32) vertices is split exactly as `mesh_finalize()` splits one (`rebuild_groups()` in `mesh_build.c`; the steps: [Groups over 32 vertices](#groups-over-32-vertices-the-split-phase-3-s12c)): if any group is over, every group's vertices are copied in the order its triangles first use them, and each group over the limit becomes several groups with its material. Otherwise nothing moves. The file holds the result, so the group count is known at build time and the loaded mesh is the mesh `mesh_finalize()` would make of the same data. A split prints a note saying what happened and what it cost (below).

Warnings (printed, the build goes on): texture coordinates outside the texture, `alpha_cutout` on a flat material (not written). Notes (printed, the build goes on): a group was split; the mesh's geometry block is larger than the colour window ([What happens to my mesh](#what-happens-to-my-mesh-and-what-it-costs)). Also notes (Phase 3 S8): `alpha_cutout` on a translucent material (written, ignored while it is translucent), and an opaque group after a translucent one in the same mesh (it paints over that glass: put opaque groups first). `-v` prints the block note for every mesh. The output is a pure function of the input (the same bytes every time) and is written whole or not at all. The tool reads the limits and the geometry block's sizes from `src/render/mesh.h` and the colour window from `src/engine/hot.h` (`--mesh-h`, `--hot-h`), so its numbers follow the engine. `--selftest` runs the tool's own tests (CI, "Tools").

What a user sees:

```
error: assets/meshes/crate.json: groups[0].triangles[1] [0 3 2]: wound clockwise seen from the side its vertex normals point to (front faces are counter-clockwise seen from outside): swap two indices, or flip the normals
error: assets/meshes/plank.json: groups[0].vertices[2]: normal (0, 0.8, 0) has length 0.8, not 1 (within 0.001)
error: assets/meshes/lid.json: materials[0] ('lid'): texture 'lid_hd' is 64x64: 8192 bytes of TMEM as RGBA16 (rows padded to 8 bytes), over the 4096 bytes of TMEM
error: assets/meshes/disc.json: 18 face groups (max 16, MESH_MAX_GROUPS) after splitting groups to 32 vertices (groups over it: 0, 1, 2, 3, 4, 5, 6, 7, ...): a group is one material, or one plane of a flat material; use fewer materials or planes; each part of a split group holds at most 32 vertices, so give the large groups fewer vertices (merge smooth vertices, use fewer flat faces) or split the object into two meshes
error: assets/meshes/typo.json:2:17: JSON error: Expecting ',' delimiter
note: assets/meshes/geosphere.json: groups[0] has 42 vertices, more than the 32 a face group may use: split into 2 groups of 32 + 21 vertices, 11 of them copies of vertices on the seams (grown over adjacent triangles; cut in triangle order it would be 3 groups and 92 vertices)
note: assets/meshes/geosphere.json: 2 groups, 53 vertices, 80 triangles: a geometry block of 2,336 bytes, inside the 2,560-byte colour window
note: assets/meshes/arch.json: 16 groups, 90 vertices, 56 triangles: a geometry block of 4,064 bytes, larger than the 2,560-byte colour window: placed at colour 0x0520, it runs 992 bytes past 0x1120 onto the mesh vertex cache's colours, which can slow its drawing; about 31 fewer vertices would keep it clear (merge smooth vertices, use fewer flat faces, or split the object into two meshes)
```

`groups[0].triangles[1]` is the second triangle of the first group; the indices follow in brackets.

### MSH1 (`.mesh`), version 1

Big-endian (as the N64 reads it); every section starts 4-byte aligned. The loader reads every field byte by byte, so a little-endian host reads the same values.

| Section | Offset | Size |
|---|---|---|
| Header | 0 | 24 |
| Materials | 24 | 12 × M |
| Effects (Phase 3 S11b; only with header flag bit 1) | 24 + 12M | 16 × E |
| Groups | 24 + 12M + 16E | 12 × G |
| Vertices | 24 + 12M + 16E + 12G | 32 × V |
| Indices | 24 + 12M + 16E + 12G + 32V | 2 × I, then 2 zero bytes when I is odd |
| Strings | after the indices | S |

The file is exactly 24 + 12M + 16E + 12G + 32V + 4⌈I / 2⌉ + S bytes: no trailing data. E, the number of effect records, is the number of materials whose byte 11 is not 0 (0 in every file without effects, which is byte for byte as before S11b).

**Header** (24 bytes):

| Offset | Type | Field |
|---|---|---|
| 0 | char[4] | magic `"MSH1"` |
| 4 | u16 | version: 1 |
| 6 | u16 | flags: bit 0 back-face culling (the mesh's `backface_cull`); bit 1 an effects section follows the materials (Phase 3 S11b; set exactly when E > 0); bits 2–15 zero |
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
| 2 | u8 | flags: bit 0 alpha cut-out (the tool sets it only on a textured material; the loader ignores it on a flat one), bit 1 back-face culling (the material's own value; the loader uses the header's), bit 2 decal (Phase 3 S8, `Material.flags` `MATERIAL_DECAL`); bits 3–7 zero |
| 3 | u8 | red (sRGB) |
| 4 | u8 | green |
| 5 | u8 | blue |
| 6 | u16 | texture name: offset into the string table; 0xFFFF for a flat material |
| 8 | u8 | texture width − 1 (1..256 texels); 0 for a flat material |
| 9 | u8 | texture height − 1; 0 for a flat material |
| 10 | u8 | transparency: 255 − the JSON's `alpha` (Phase 3 S8; `Material.transparency`). 0 is opaque, so every file written before S8, which holds zero in this reserved byte, loads opaque |
| 11 | u8 | effect number (Phase 3 S11b): 0 none; else k, the material's record is the k-th of the effects section. The materials with effects are numbered 1, 2 … in material order; only a textured material has one |

**Effect** (16 bytes, Phase 3 S11b; `MaterialFx`, [RENDERING.md](RENDERING.md#material-effects-phase-3-s11b)):

| Offset | Type | Field |
|---|---|---|
| 0 | i16 | scroll S: base texels per second × 16 (`MATERIAL_FX_RATE_ONE`) |
| 2 | i16 | scroll T |
| 4 | i16 | detail scroll S: detail texels per second × 16; 0 without a detail |
| 6 | i16 | detail scroll T |
| 8 | u16 | detail texture name: offset into the string table; 0xFFFF: no detail |
| 10 | u8 | detail width − 1; 0 without a detail |
| 11 | u8 | detail height − 1; 0 without a detail |
| 12 | i8 | detail scale: log₂ of detail texels per base texel, `MATERIAL_FX_DETAIL_SCALE_MIN`..`MAX` (−10..5); 0 without a detail |
| 13 | u8 | flags: bit 0 mipmaps (never with a detail); bits 1–7 zero |
| 14 | u16 | reserved: zero |

Every effect repeats its textures: a record of zeros is a repeating texture with no other effect (`"repeat": true`).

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

**Strings:** NUL-terminated ASCII. Offset 0 holds the mesh's name; the texture names follow (detail textures' too), each stored once. The table's last byte is NUL.

Reserved fields and flag bits must be zero, and the loader refuses a file where they are not. Later stages add material properties in them without a new format version (S5 the shading byte; S8 the transparency in byte 10 and the decal flag bit 2; S11b the effect number in byte 11, the header flag bit 1 and the effects section); a file that uses them is refused by an older loader instead of being drawn wrong (an older loader refuses the header flag). The material record has no free byte left: a further material property goes into the effect record's reserved bytes or a new section behind another header flag. The in-memory `MaterialFx` uses its two reserved bytes for a flipbook since Phase 4 X1 ([RENDERING.md](RENDERING.md#flipbooks-phase-4-x1)); a file's stay zero until this tool and the loader learn the flipbook.

**What the loader checks,** before the builder runs:

| Check | Status |
|---|---|
| at least 24 bytes; magic `MSH1` | `MESH_LOAD_FORMAT` |
| version 1 | `MESH_LOAD_VERSION` |
| unknown header flags | `MESH_LOAD_FORMAT` |
| effect numbers not 1, 2 … in material order, or the header's effects flag not matching them | `MESH_LOAD_FORMAT` |
| M, G, V, I over the `mesh.h` limits | `MESH_LOAD_LIMIT` |
| a count of zero, I not a multiple of 3, S of 0 or over 65535 | `MESH_LOAD_FORMAT` |
| the file size against the header (truncated, or trailing bytes) | `MESH_LOAD_FORMAT` |
| CRC-32 | `MESH_LOAD_CRC` |
| string table not ending in NUL | `MESH_LOAD_FORMAT` |
| material: type, shading, unknown flags (bits 3–7); a textured material's name inside the table and not empty; a flat material's texture fields 0xFFFF, 0, 0 and no effect | `MESH_LOAD_FORMAT` |
| effect: unknown flags, reserved bytes; without a detail (0xFFFF) every detail field 0; with one, its name inside the table and not empty, its scale in range, no mipmaps | `MESH_LOAD_FORMAT` |
| group: reserved bytes | `MESH_LOAD_FORMAT` |
| group: vertex count over `MESH_GROUP_MAX_VERTS` | `MESH_LOAD_LIMIT` |
| group: material index, empty or partial triangles, not tiling the vertices and indices, an index outside its range, a vertex of its range no triangle uses | `MESH_LOAD_FORMAT` |
| the padding after the indices | `MESH_LOAD_FORMAT` |
| a vertex value that is NaN, infinite or denormal (judged by its bits, before any float operation: the VR4300 traps on a denormal operand) | `MESH_LOAD_FORMAT` |
| a position beyond ±1,000,000, a normal component beyond ±2, a texture coordinate beyond ±32,768 (`mesh_finalize()`'s sums of squares stay finite) | `MESH_LOAD_FORMAT` |

The loader builds a cut-out only for a textured material whose texture resolved: a cut-out bit on a flat material is ignored, not refused. A material's effects are built only when its texture resolved (`mesh_add_material_fx()`), and its detail texture goes through the same resolver, right after its material's texture: a detail that does not resolve is left out with a log line and the material keeps its other effects.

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

The host tests also build fixtures from `tests/host/data/` (with their own small PNGs): `test_mesh_textured.json` (two textures of different sizes and a flat material: the resolver's calls, the flat fallback) and `test_mesh_fan.json` (one group of 41 vertices, which the tool splits into groups of 32 and 12 vertices, then a quad whose vertices are listed out of first-use order, which the split reorders too; all bit-identical to what `mesh_finalize()` makes of the same mesh built in C). Every corruption of the table above is tested on the textured fixture, each leaving the mesh empty, and so are the values just inside the bounds and a flat material's cut-out bit, which load. The split's fixtures are `test_mesh_boulder42.json` (Phase 3 S10's first Blender boulder, from git `60dde16`: the mesh that became 85 vertices in three groups) and `test_mesh_geo42.json`, `test_mesh_geo162.json`, `test_mesh_torus.json` and `test_mesh_multi.json` (three groups, two materials: one grown, one cut, one within the limit), written by `tests/host/data/make_split_meshes.py` from the tool's own test shapes (it also writes `assets/meshes/geosphere.json`); `test_mesh_split.c` reads each with `strtof`, builds it in C and compares the result with the tool's file bit for bit ([Groups over 32 vertices](#groups-over-32-vertices-the-split-phase-3-s12c)). Phase 3 S8 added `test_mesh_alpha.json` (an opaque quad, a decal quad on it, a smooth translucent triangle of alpha 96 whose texture does not resolve): its materials load with their transparency and decal flag, the mesh is translucent, and `mesh_set_material()` turns the flag off and on again. The textured fixture, which has no `alpha`, checks that a file without opacities loads opaque, and the corruption test writes transparencies 0, 85, 170 and 255 and the decal bit into it, which load. And `test_mesh_glass.json` closes the round trip for both fields: the host test builds the mesh in C (`build_glass()`: an opaque quad, a decal quad, a smooth translucent quad), dumps it as JSON, checks the committed fixture is that dump, and loads the tool's build of it bitwise equal to the C mesh, transparency, flags and `Mesh.translucent` included. The dumper writes `alpha` and `decal` only when set, so the four shape dumps did not change.

## What happens to my mesh, and what it costs

Two things happen to every mesh between the builder (or the JSON) and the screen, and neither needs anything from you:

1. **A face group that uses more than 32 vertices is split** into several groups with the same material, because `mesh_draw()` transforms a group's vertices into a 32-entry cache. A vertex on the seam between two parts is copied into each part that uses it: copies cost 32 bytes each, every extra group 48 bytes and a group's setup on every draw, and a seam vertex is transformed once per part. Smooth shading is unaffected: a copy keeps its normal, so there is no visible seam.
2. **The mesh's geometry block** (draw header, face groups, materials, vertices, indices: everything drawing reads) **is placed at a fixed D-cache colour** in the window `ENGINE_GEOMETRY_COLOUR_LO`–`_HI` (2,560 bytes), packed after the blocks placed before it since the last scene init; the blocks of one pass through the window share one allocation. A block up to 2,560 bytes fits the window and shares memory with its neighbours; up to 3,072 bytes it gets an allocation of its own, still clear of what drawing reads; a bigger one runs onto the mesh vertex cache's colours and can draw slower ([Geometry placement](#geometry-placement-s91-d26)).

For a runtime mesh, `tools/mesh_build.py` does the split at build time and says what happened in a note; a mesh with nothing to report builds silently (`-v` reports every mesh). A minimal example, `assets/meshes/geosphere.json`: one smooth group, 42 vertices, 80 triangles (the viewer shows it):

```
$ libdragon exec python3 tools/mesh_build.py assets/meshes/geosphere.json -o filesystem/meshes/geosphere.mesh
note: assets/meshes/geosphere.json: groups[0] has 42 vertices, more than the 32 a face group may use: split into 2 groups of 32 + 21 vertices, 11 of them copies of vertices on the seams (grown over adjacent triangles; cut in triangle order it would be 3 groups and 92 vertices)
note: assets/meshes/geosphere.json: 2 groups, 53 vertices, 80 triangles: a geometry block of 2,336 bytes, inside the 2,560-byte colour window
```

So it costs 2,336 bytes of geometry, 11 vertices more than its source; two parts cannot do with fewer than 10 seam vertices on this shape (52 vertices), and before Phase 3 S12c it took 3 groups, 92 vertices and 3,632 bytes, past the window. A mesh built in C gets the same split from `mesh_finalize()` on the console, bit for bit (the host tests compare the two); the block note's figures are the console's.

What to do with the notes: nothing, if the mesh looks right and the block is inside the window. A block larger than the window still works; the note says how many vertices fewer would bring it back, and the usual ways are merging smooth vertices (Blender's Merge by Distance), fewer flat faces, or splitting the object into two meshes. The errors (more than 16 groups or 512 vertices after the split) say what to change.

### Groups over 32 vertices: the split (Phase 3 S12c)

A group whose triangles use more than `MESH_GROUP_MAX_VERTS` vertices is cut into parts of at most that many. Before S12c the cut followed the index list: a part took triangles in order until the next one would take it past 32, so a part's vertices were wherever the list happened to go, and a smooth 42-vertex boulder became 85 vertices in three groups. Now each part is grown over adjacent triangles, and the cut in triangle order is only kept when growth does no better. The steps, which `mesh_finalize()` (`split_sequential()`, `split_grow()`, `rebuild_groups()` in `mesh_build.c`) and `tools/mesh_build.py` (`split_sequential()`, `split_grow()`, `split_group()`) implement identically; integers only, every tie decided by triangle order:

1. **The cut in triangle order.** Go through the group's triangles in order; a part takes them while it uses at most 32 distinct vertices; the triangle that would take it past 32 starts the next part.
2. **Growth.** *live(v)* is the number of the group's triangle corners at vertex *v* that are in no part yet (a vertex counted once per corner). Until every triangle is in a part:
   1. open a part with the free triangle whose *live(a) + live(b) + live(c)* is smallest (the edge of what is left), the first such in order;
   2. add a triangle: its corners join the part, and each corner's *live* drops by 1;
   3. the next triangle is, among the free triangles whose new corners (distinct corners not in the part yet) keep the part within 32 vertices, the one with the fewest new corners; then the smallest sum of *live* over its corners already in the part (it finishes vertices, so they do not end up on a seam), counted per corner; then the first in order. Repeat 2–3 until no triangle fits.
3. **The choice.** Growth is used when it needs at most `MESH_MAX_GROUPS` parts and fewer parts than the cut, or as many and fewer vertices (counted per part); otherwise the cut. So no split is worse than before S12c, and a tie keeps the bytes of before (every shipped `.mesh` is byte-identical). Growth that saves a part can cost a vertex (a 37-triangle group in the tool's self-test: 3 parts and 63 vertices cut, 2 and 64 grown), so the choice is also made for the whole mesh: if the groups' choices add up to more than `MESH_MAX_VERTICES`, every group where growth uses more vertices than the cut takes the cut. With the default limits this never happens (16 groups of at most 32 vertices cannot pass 512); it matters for a game that changes them.
4. **The output.** The parts in the order they were made, each a group with the source group's material and its triangles in their original order, each triangle's corners in their order (the winding); a part's vertices are copied in the order its triangles first use them, so a vertex is copied once into each part that uses it. A group within the limit is one part, as before.

Measured (the tool's notes and the host tests; block bytes as on the console):

| Mesh | Source | Before S12c | After | Block after |
|---|---|---|---|---|
| `test_mesh_boulder42.json`: Phase 3 S10's first Blender boulder (git `60dde16`), smooth | 42 vertices, 80 triangles | 3 groups, 85 vertices, 3,408 B (past the window: the chain was re-exported at 32 vertices) | 2 groups (32 + 21), 53 vertices | 2,336 B, inside the window |
| `geosphere.json`, `test_mesh_geo42.json`: smooth icosphere, triangles listed by lowest vertex | 42 vertices, 80 triangles | 3 groups, 92 vertices, 3,632 B | 2 groups (32 + 21), 53 vertices (fewest possible for two parts: 52) | 2,336 B, inside the window |
| the same, listed face by face | 42, 80 | 2 groups, 62 vertices, 2,624 B | 2 groups, 53 vertices | 2,336 B |
| `test_mesh_geo162.json`: smooth icosphere | 162, 320 | 10 groups, 312 vertices, 12,448 B | 8 groups (7 × 32 + 23), 247 vertices | 10,272 B, past the whole D-cache |
| `test_mesh_torus.json`: 12 × 8 torus, ring by ring | 96, 192 | 4 groups of 32 | the same: growth would take 5 groups and 146 vertices, so the cut stays | 5,504 B |
| `test_mesh_fan.json`: a 40-triangle fan | 41, 40 | 2 groups, 44 vertices | the same (a tie: 3 copies are the least for a fan) | |
| `pedestal.json`, its smooth sides: three separate rings | 48, 48 | 2 groups, 48 vertices | the same, byte-identical | 3,024 B (the whole mesh) |
| `rock.json`: 80 flat triangles, 3 vertices each | 240, 80 | 8 groups of 30 | the same, byte-identical | 8,608 B |

Memory: on the console growth takes one 1.5 KB heap block while the groups are rebuilt (a 16-bit count and a byte per vertex, `SplitScratch`), beside the 16 KB vertex array the rebuild already took, both freed before `mesh_finalize()` returns, and 0.7 KB of stack (a byte per triangle for its part, the per-group choices); nothing static. If the 1.5 KB cannot be had, every group over the limit takes the cut, which needs nothing more (a debug build logs `mesh_finalize: no memory for the split's 1536-byte scratch: ...`); only a mesh that still does not fit fails, and the debug assert says why: `mesh_finalize: more face groups than MESH_MAX_GROUPS (groups split to 32 vertices; at most 16 face groups, 512 vertices)`, likewise for vertices, a triangle that uses a vertex never added, or no memory for the rebuild.

Time: growth looks at every free triangle at each step, so it grows with the square of the group's triangles. The worst case, one group of 341 triangles (1,023 indices; a 10 × 17 grid and one more triangle, 198 vertices, built in C): growth 42.7 ms and the whole `mesh_finalize()` 51.6 ms (ares, debug ROM, `MESH_SPLIT` rows; ares's CPU timing is indicative). A debug build logs `MESH_SPLIT,group=0,tris=341,cut=12/382,grown=9/266,us=42764` for every group it splits. Only meshes built in C pay this, at load time and only for a group over the limit (none of the engine's own); a runtime mesh is split by `tools/mesh_build.py` at build time and loads at no extra cost.

## SceneObject Integration

A mesh is drawn by the engine when a scene object names it (Wave 5 WC8): `SceneObject.mesh` set and no `on_draw` callback. After the scene's `on_draw`, `scene_draw()` builds each such object's model matrix from its scale, rotation and position and calls `mesh_draw()` with the frame's camera and lighting, in its pinned object loop; `scene_draw_shadows(scene)` casts the shadows of those with `SCENE_OBJ_CASTS_SHADOW`.

```c
#include "../scene/scene.h"
#include "../render/mesh_defs.h"

static void my_init(Scene *scene) {
    mesh_defs_init();
    scene_add_object(scene, &SCENE_OBJECT(
        .position = {0.0f, 0.0f, 0.0f}, .scale = {60.0f, 80.0f, 60.0f}, .rotation = {0.0f, 0.5f, 0.0f},
        .mesh = mesh_defs_get_pyramid(), .flags = SCENE_OBJ_CASTS_SHADOW));
}
```

The object keeps the `Mesh` pointer: the mesh must outlive it (the shape library's until `mesh_defs_cleanup()`, a loaded mesh until `mesh_cleanup()`). A level of detail rewrites `obj->mesh` in update code (`lod->level[mesh_lod_pick(...)]`, [LOD.md](LOD.md); the Legacy scene's boulders). An `on_draw` callback replaces the engine's draw for an object that needs more than its mesh (the Legacy scene's selected object, drawn with a brighter copy of the lighting); it receives the frame's view copies as `cam` and `light` (`scene_view_camera()` / `scene_view_light()`). Dozens of meshes that need no collider or behaviour go into the engine's instance tables instead ([RENDERING.md](RENDERING.md#drawing-many-objects)); [SCENE_SYSTEM.md](SCENE_SYSTEM.md#how-objects-are-drawn) has the costs and the rule for callbacks.

## N64 Constraints

| Constraint | Value | Impact |
|-----------|-------|--------|
| Max vertices per mesh | 512 | ~170 triangles. N64 games typically use 50-500 triangles per object. |
| Max indices per mesh | 1024 | Up to 341 triangles per mesh. |
| Max materials per mesh | 8 | One material = one RDP mode + one texture. |
| Max groups per mesh | 16 | Grouping triangles by material minimizes RDP state changes. |
| Max vertices per group | 32 | The vertex cache's size (Phase 3 S3); `mesh_finalize()` splits bigger groups. |
| TMEM | 4 KB | Only one texture tile loaded at a time. Groups upload their texture once. |
| Vertex memory | 32 B per vertex, 2 B per index | Exact size after `mesh_finalize()` (the pillar: 50 vertices + 96 indices = 1.8 KB), plus the draw header, face groups and materials (the pillar: 544 bytes), in a page shared with the blocks placed before it (below). Drawing reads only the `draw` pointer from the `Mesh` struct, so where the struct sits does not matter (D26). |

### Geometry placement (S9.1, D26)

The VR4300's data cache is 8 KB and direct-mapped, so a mesh's vertex data evicts whatever else sits at the same address modulo 8 KB (its *colour*). Heap placement used to decide that: in S9, 4 KB of new static data moved the heap and put the pillar's vertices on the render stack's lines, and every mesh step lost 8–11 %. `mesh_finalize()` therefore places each geometry block at a chosen colour inside a window, `ENGINE_GEOMETRY_COLOUR_LO`–`_HI` (0x0520–0x0F1F, [src/engine/hot.h](../src/engine/hot.h)). The window is clear of the render stack (≈0x17F0–0x1DA0 in the debug build, as `tools/hot_data.py` computes it) and of the pinned data the mesh phase reads (0x0000–0x051B).

- **Colours.** Blocks are packed one after another through the window (a *pass*) and wrap to its start when the next does not fit. A block larger than the window starts at `LO` and does not move the packing: up to 3 KB it ends below `ENGINE_GEOMETRY_COLOUR_MAX` (0x1120, where the mesh vertex cache starts; the 6×6 sphere's block is 2.9 KB), so the mesh phase reads nothing else at its colours; a bigger mesh reaches the vertex cache, and past ≈0x17F0 the render stack. The draw header, face groups and materials come first in the block, then the vertices, then the indices, so the per-group data and the first vertices stay inside the window whatever the mesh's size and what runs past `MAX` is the end of the indices and the last vertices. Starting a big block lower instead would put its spill on the rdpq state, the triangle formats and the camera copies (0x0000–0x051B), which every triangle reads; the vertex cache above `MAX` is the lesser cost. Of the shipped meshes only `arch.mesh` (4,064 B: 992 B past `MAX`) and `rock.mesh` (8,608 B: every colour) are that big.
- **Pages (Phase 3 S12c).** An 8 KB-aligned allocation puts a block at its colour by leaving the bytes below it unused: up to 3.8 KB per mesh when each block had its own (S9.1–S12c; +22 KB of heap in the benchmark scene when placement was introduced, [BENCHMARKS.md](BENCHMARKS.md), "Phase 2 · S9.1"). Now the blocks of one pass share one allocation, a *page*: the first block of a pass reserves the whole window (an allocation of `HI` bytes), the next ones take the next colours in it, and when the pass ends (a wrap, `mesh_placement_trim()` or `mesh_placement_reset()`) the page is shrunk in place to its last block's end. A page carries a reference count in its first bytes, below `LO`; `mesh_cleanup()` releases one, and the last release frees the page, so meshes can still be freed one at a time and in any order. A block larger than the window gets an allocation of its own size, as before. The colours are exactly those of S9.1, so drawing reads the same cache lines as before.
- **Trim when a batch of loading is done.** Until its pass ends, the open page keeps the rest of the window reserved (up to 2.5 KB). The scene system calls `mesh_placement_trim()` after a scene's `on_init`, so a scene's meshes cost at most what one allocation per block did (a trimmed page holds its blocks from the colour of its first; two 256-byte meshes: 1,568 + 1,824 B, as before, instead of 1,568 + 3,872 B untrimmed). A scene that loads meshes later (a level streamed in, Bench = LOD's chains in a step) calls it after that load; otherwise the reserve stays until the next scene init. The packing goes on at the same colour after a trim, in a new page.
- **Freeing.** A page's memory returns to the heap only when every block in it has been freed: `mesh_cleanup()` of one mesh among several of a pass returns nothing yet. Scenes free their meshes together at cleanup, so this does not show there; a scene that streams meshes in and out, one at a time, holds a page as long as one of its meshes lives. `MESH_GEOMETRY_PAGES 0` restores one allocation per block (S9.1), whose memory each `mesh_cleanup()` returns at once.
- **Porting to another allocator.** Shrinking a page relies on `realloc()` shrinking a block where it is. libdragon's newlib malloc (dlmalloc) and glibc do; newlib's nano-malloc, among others, moves a block that shrinks by more than half, which would leave every mesh in a moved page pointing at freed memory. So before the first shrink the placement probes the allocator once (it allocates a page-sized block, shrinks it to a third and sees whether it moved). If it moved, pages are never shrunk: they keep their reserved ends, a debug build logs `mesh: realloc moves a shrunk block here: geometry pages keep their reserved ends` once, and `mesh_placement_stats()` reports `shrink = 0`. On such an allocator `MESH_GEOMETRY_PAGES 0` is usually the better choice. A debug build also asserts if a page ever moves after a probe that said it would not.
- **The first block after a reset** gets an allocation of its own size, not a page: a scene that loads one mesh at a time (the viewer, Bench = Assets, Bench = Shade) holds no reserved window, and its heap per mesh is what it was. From the second block on, a pass's blocks share.
- `mesh_placement_reset()` ends the open page and restarts the packing. `scene_init()` calls it, so a scene's meshes take the same colours after every boot and reset.
- `tools/hot_data.py` (CI) fails if the colours a block may use share a line with the phase's stack or with pinned data it reads: up to `MAX` for the mesh phase, up to `HI` for the projected shadows (their scratch starts at 0x0F20). Pages change nothing there: the colours are the same.
- Not placed: the `Mesh` struct itself, which lives wherever its owner puts it. Drawing reads only its `draw` pointer, once per object, which is why the face groups and materials are copied into the block: while drawing read them from the `Mesh` once per group, a `LAYOUT_PAD=448` build moved mesh steps by 4–7 % ([BENCHMARKS.md](BENCHMARKS.md), "Phase 3 · S3a").

**Configuration** (`src/render/mesh.h`: change the default there, or pass `-D` in `CFLAGS` and rebuild everything; `mesh_build.c` is what reads them):

| Define | Default | Meaning |
|---|---|---|
| `MESH_GEOMETRY_PAGES` | 1 | 1: the blocks of a pass share a page; 0: one allocation per block, the S9.1 rule (same colours) |
| `MESH_GEOMETRY_FIRST_ALONE` | 1 | 1: the first block after a reset gets an allocation of its own size; 0: it opens a page too (saves ~2.5 KB more where a scene's first two blocks share a pass, costs up to 2.5 KB of reserved window in a scene that loads one mesh) |
| `MESH_BLOCK_ALIGN` | 16 | a block and its vertices start on a D-cache line; read by the tool. A power of two, at least 16 (`MeshDraw`'s alignment), dividing `LO` and `HI` (`mesh_build.c` asserts it) |
| `MESH_GROUP_MAX_VERTS`, `MESH_MAX_GROUPS`, `MESH_MAX_VERTICES`, `MESH_MAX_INDICES` | 32, 16, 512, 1024 | the split's limits ([Mesh](#mesh), read by the tool); `MESH_GROUP_MAX_VERTS` 3–32 (vertex ranges are checked as 32-bit masks, and the vertex cache's size follows it) and `MESH_MAX_GROUPS` under 255 (part numbers are bytes): asserted at compile time |
| `ENGINE_GEOMETRY_COLOUR_LO` / `_HI` / `_MAX` | 0x0520 / 0x0F20 / 0x1120 | the window and the clean limit (`src/engine/hot.h`, checked by `tools/hot_data.py`; the orchestrator's); a page is `HI` bytes |

A game that builds and loads no meshes pays nothing: the placement's state is a few words, the split's scratch exists only while a group is being split.

**What it costs** (ares, debug ROMs, 2026-12-03; heap from `sys_get_heap_stats()`, so newlib's 8 bytes per allocation are in; the per-scene model of `tests/host/test_mesh_pool.c` gives the same pass structure). *Untrimmed* is what was measured before the scene system trims after `on_init` (the open page's reserve counted); *trimmed* is that less the reserve, as the scene holds it once trimmed:

| Scene | Blocks | Geometry | Heap before (S9.1–S12c) | Untrimmed | Trimmed | Saved (trimmed) |
|---|---|---|---|---|---|---|
| Showcase (the boot scene) | 18 | 29,376 B | 59,008 B | 46,552 B | 46,536 B | 12,472 B |
| Legacy | 11 | 13,296 B | 34,488 B | 21,520 B | 21,216 B | 13,272 B |
| Benchmark scene (8 texture boxes, the four shapes) | 12 | 17,024 B | 38,864 B | 29,280 B | 28,784 B | 10,080 B |
| Viewer (the five built-in shapes) | 5 | 8,688 B | 16,488 B | 15,264 B | 13,968 B | 2,520 B |
| Bench = LOD (its two chains, loaded in a step: not trimmed) | 6 | 7,312 B | 18,112 B | 15,640 B | | 2,472 B |
| Viewer, Bench = Assets, Bench = Shade: a file after a reset | 1 | | the same | the same | the same | 0 |

The rest of each scene's mesh heap is still the bytes below `LO` (1,312 B per page): the Showcase's 18 blocks take 13 allocations, three of them blocks larger than the window. The Showcase's untrimmed row is measured (`SHOW_HEAP` `meshes=`, printed inside `on_init`: 59,008 → 46,552 B, the same in the boot and the tour ROMs), the others are the `MESH_HEAP` rows below plus newlib's 8 bytes per allocation; Reset Soak in the Showcase (10 resets) stays at 0 B, and every pass's pages are freed with its scene (`live_pages=0` at the next reset).

**Drawing time.** The colours are S9.1's, so drawing reads the same cache lines. In ares (indicative only), the same ROM with pages on against `MESH_GEOMETRY_PAGES 0`: 50 of the 52 steps of Bench = Mesh (21 steps), Assets (14) and LOD (17) took 0.07–0.61 % more CPU, `mesh_tris` per drawn triangle −2.9 … +1.4 %, no step regressed; the Analogue 3D decides whether that is layout noise.

Debug builds log one row for the blocks placed since the last reset when the next reset ends them (so a scene's row appears when the next scene starts; here the Showcase's, after its cleanup):

```
MESH_HEAP,blocks=18,bytes=29376,heap=46448,unpooled=58864,pages=13,big=3,past_hi=2032,past_max=992,live_pages=0,live=0
```

`bytes` is the blocks' sizes, `heap` what their pages took (requested bytes, without newlib's 8 per allocation; a page shrunk when its pass ended counts its shrunk size, one freed before its pass ended, or never shrunk, its full reserve: so `heap` depends on how each pass ended), `unpooled` what one allocation per block would have taken, `big` / `past_hi` / `past_max` the blocks larger than the window and how far past `HI` and `MAX` they reach in all, `live_pages` / `live` everything the placement holds at that moment (all passes). `mesh_placement_stats()` returns the same numbers, and the open page's reserved end.

**Per-mesh heap rows** (`SHOW_LOAD`, `DEMO_LOD`, `BENCH_LOD_CHAIN` measure the heap around each load): a block that joins its pass's page shows 0, the block that opens a page shows the page (3,880 B) less what shrinking the previous page gave back. Add a scene's rows, or read `SHOW_HEAP` / `MESH_HEAP`, for its cost. The viewer's and Bench = Assets' rows are unchanged: their file is the first block after a reset.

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

## Tiny3D: a second path, not a mesh backend

Decided for Phase 4 on 2026-12-04 ([ROADMAP_v2.md §8](ROADMAP_v2.md#8-phase-4--milestone-1-tiny3d-as-a-second-render-path-and-the-environment-showcase)) and built through the phase (2026-12-05..06): Tiny3D (transform and lighting on the RSP) is a second, optional render path that a game switches on at build time (`GAME_T3D := 1` or `GAME_T3D_DEFAULT := 1` in its `game.mk`, `make T3D=1`; the demo has it on by default). Its models live in a separate module, `src/model/` (API prefix `model_`), and are drawn in a Tiny3D pass, by scene objects through `SceneObject.on_draw`, a scenery or instance tables ([MODELS.md](MODELS.md)); a scene may mix both paths. `mesh_draw()` does not dispatch to Tiny3D: `Mesh`, `mesh_draw()`, the pinned instance tables, `MeshLOD`, the draw order and the projected shadows stay CPU-path code and keep reading `Mesh`, and the floor, particles, billboards, shadows and HUD stay CPU-rendered. A model's shadow is drawn by the CPU path from its box or a proxy `Mesh` ([MODELS.md](MODELS.md#15-shadows-of-models)). Which path suits which object: [RENDER_PATHS.md](RENDER_PATHS.md#2-which-path-for-which-object).

## Source Files

| File | Purpose |
|------|---------|
| [src/render/mesh.h](../src/render/mesh.h) | Mesh, MeshDraw, Material, MeshVertex, MeshFaceGroup structs, limits, API, inline helpers |
| [src/render/mesh_build.c](../src/render/mesh_build.c) | Builder functions, `mesh_finalize()` (vertex ranges and the group split, geometry placement in shared pages, the draw header), `mesh_set_material()`, `mesh_placement_stats()`, bounds and group analysis (host-testable) |
| [src/render/mesh.c](../src/render/mesh.c) | `mesh_draw()` and the vertex cache (hot path) |
| [src/engine/hot.h](../src/engine/hot.h) | `ENGINE_GEOMETRY_COLOUR_LO/HI/MAX`: the geometry colour window |
| [src/render/mesh_defs.h](../src/render/mesh_defs.h) | Shape library API (pillar, platform, pyramid, sphere) |
| [src/render/mesh_defs.c](../src/render/mesh_defs.c) | Geometry generators for each shape |
| [src/render/mesh_load.h](../src/render/mesh_load.h), [mesh_load.c](../src/render/mesh_load.c) | Runtime meshes: `mesh_load()` / `mesh_parse()` (MSH1 validation, then the builder) |
| [src/render/material_fx.h](../src/render/material_fx.h), [material_fx.c](../src/render/material_fx.c) | Material effects' pure part (Phase 3 S11b): the effect clock, scroll phases, tile arithmetic, the effect handle a material's draw copy carries (host-tested in `tests/host/test_material_fx.c`, with the effects' builder and loader paths) |
| [src/render/mesh_textures.h](../src/render/mesh_textures.h), [mesh_textures.c](../src/render/mesh_textures.c), [mesh_textures_load.c](../src/render/mesh_textures_load.c) | The engine's texture resolver for runtime meshes: the name table (pure) and the loading ([The textures of a runtime mesh](#the-textures-of-a-runtime-mesh)) |
| [tools/mesh_build.py](../tools/mesh_build.py) | JSON source → MSH1, the rules, the group split and the notes on what a mesh costs (`--selftest`) |
| [tools/blender_mesh_export.py](../tools/blender_mesh_export.py) | Blender → C builder code or the JSON source ([BLENDER_MCP.md](BLENDER_MCP.md)) |
| `assets/meshes/*.json` | Runtime mesh sources; the four built-in shapes, generated by the host tests |
| [src/render/cube.h](../src/render/cube.h), [cube.c](../src/render/cube.c) | The cube: six faces from the game's texture slots, coordinates from each sprite's size |
| [tests/host/test_mesh_textures.c](../tests/host/test_mesh_textures.c) | Host tests: the slot `texture_load()` picks (a full range, a slot freed this frame), the resolver's configuration, paths and table |
| [tests/host/test_mesh.c](../tests/host/test_mesh.c) | Host tests: `mesh_finalize()` (exact-size block), face-group vertex ranges, geometry placement, the draw header and `mesh_set_material()`, and the shape library's winding, planar groups and sphere visibility |
| [tests/host/test_mesh_load.c](../tests/host/test_mesh_load.c) | Host tests: the shapes' JSON dump, their bitwise round trip through the tool and the loader, textures and the resolver, the group split, every corrupt file refused |
| [tests/host/test_mesh_split.c](../tests/host/test_mesh_split.c) | Host tests: the group split, `mesh_finalize()` against the tool bit for bit on the split fixtures (one of several groups and materials), every part within the limit, triangles and winding kept, one copy per part, small groups untouched, triangles with a repeated corner, the group limit |
| [tests/host/test_mesh_pool.c](../tests/host/test_mesh_pool.c) | Host tests: geometry pages (colours, sharing, reference counts, shrinking, trimming, reset, nothing left behind) and the scenes' placement model, trimmed after each scene's loading (`build/mesh_heap.csv`) |
| [tests/host/data/make_split_meshes.py](../tests/host/data/make_split_meshes.py) | Writes the split fixtures and `assets/meshes/geosphere.json` from the tool's test shapes |

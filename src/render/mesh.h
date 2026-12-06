#ifndef MESH_H
#define MESH_H

#include <libdragon.h>
#include <stdbool.h>
#include <math.h>
#include "../math/vec3.h"
#include "camera.h"
#include "lighting.h"

// --- Limits ---

#define MESH_MAX_VERTICES    512    // ~170 triangles max per mesh
#define MESH_MAX_INDICES     1024   // Up to 341 triangles
#define MESH_MAX_MATERIALS   8      // Unique material slots per mesh
#define MESH_MAX_GROUPS      16     // Face groups per mesh
#define MESH_GROUP_MAX_VERTS 32     // vertices per face group: the vertex cache's size (mesh_finalize splits)

// --- Material ---

// One byte (packed), so Material keeps its 12 bytes with the shading byte
typedef enum __attribute__((packed)) {
    MATERIAL_TEXTURED,          // Texture * colour (RDPQ_COMBINER_TEX_FLAT, TEX_SHADE when shaded)
    MATERIAL_FLAT_COLOR,        // Colour only (RDPQ_COMBINER_FLAT, SHADE when shaded)
} MaterialType;

// How a material is lit (Phase 3 S5). Zero-initialised materials are flat.
enum {
    MATERIAL_SHADE_FLAT,        // once per planar group or curved triangle: one colour per triangle
    MATERIAL_SHADE_SMOOTH,      // per vertex, interpolated by the RDP (Gouraud): the shade formats
};

// Material.flags (Phase 3 S8)
enum {
    MATERIAL_DECAL = 1 << 0,    // coplanar with what was drawn before it (a poster on a wall, later in the
                                // same mesh): the RDP's decal Z mode, no Z write (RENDERING.md, "Decals")
    MATERIAL_FX    = 1 << 1,    // the material has effects (Phase 3 S11b, MaterialFx below). Set by
                                // mesh_add_material_fx(), never by hand: the drawn copy's texture_slot
                                // then names the effect record, which names the slots
};

// The two bytes after `shading` were padding: transparency and flags take
// them, so Material keeps its 12 bytes. Transparency counts down from opaque
// so that a zero-initialised material stays opaque. Build a Material with a
// designated initialiser (or MATERIAL_FLAT / MATERIAL_TEX below), never
// field by field on the stack: libdragon builds with
// -ftrivial-auto-var-init=pattern, which leaves 0xFE in every field not set
// (opacity 1, unknown flags: mesh_add_material() asserts on the flags).
typedef struct {
    MaterialType type;
    uint8_t shading;            // MATERIAL_SHADE_FLAT / _SMOOTH
    uint8_t transparency;       // 255 - opacity (Phase 3 S8): 0 opaque; above 0 drawn blended, without Z write
    uint8_t flags;              // MATERIAL_DECAL
    int texture_slot;           // Index into texture system (-1 = no texture)
    uint8_t base_color[3];      // RGB base color (modulated by lighting)
    bool alpha_cutout;          // Discard pixels with alpha=0 (for sprites); a translucent material ignores it
} Material;
_Static_assert(sizeof(Material) == 12, "Material is 12 bytes (draw header copies, MESH_SYSTEM.md)");

// Every Material.flags bit a material given to mesh_add_material(),
// mesh_set_material() and mesh_add_material_fx() may hold; they assert that no
// other is set (MATERIAL_FX is the builder's own)
#define MATERIAL_FLAGS_KNOWN MATERIAL_DECAL

// Opacity as artists give it (0 invisible .. 255 opaque), for
// Material.transparency; clamped to 0..255, so 300 is opaque rather than
// wrapping. A constant expression: usable in static initialisers.
#define MATERIAL_TRANSPARENCY(opacity) \
    ((uint8_t)(255 - ((opacity) < 0 ? 0 : (opacity) > 255 ? 255 : (opacity))))
static inline uint8_t material_opacity(const Material *m) { return (uint8_t)(255 - m->transparency); }

// Initialisers (audit finding F20: MATERIAL_TEXTURED is 0, so a zeroed
// Material is textured on slot 0). Every field not named is zero: flat
// shading, opaque, no flags, no cut-out. More fields after the fixed ones:
//   MATERIAL_FLAT(70, 120, 245, .transparency = MATERIAL_TRANSPARENCY(140))
//   MATERIAL_TEX(slot, .alpha_cutout = true)
#define MATERIAL_FLAT(r, g, b, ...) \
    ((Material){.type = MATERIAL_FLAT_COLOR, .texture_slot = -1, .base_color = {(r), (g), (b)}, __VA_ARGS__})
#define MATERIAL_TEX(slot, ...) \
    ((Material){.type = MATERIAL_TEXTURED, .texture_slot = (slot), .base_color = {255, 255, 255}, __VA_ARGS__})

// --- Material effects (Phase 3 S11b, docs/RENDERING.md "Material effects") ---
// A textured material's effects: its texture repeats (wraps) across the
// surface, and may scroll, carry a detail texture multiplied over it at its
// own scale (and scroll), or be drawn with its mipmaps. Added with
// mesh_add_material_fx(); mesh_finalize() puts the record in the mesh's
// geometry block after the materials. Material stays 12 bytes: the drawn
// copy of such a material carries MATERIAL_FX, which sends its groups to the
// cold mode helper as a translucent or decal material's flags do, and in
// texture_slot the record's handle, which texture_bind() sends to the
// effects' cold bind (texture_fx.c); materials without effects draw exactly
// as before. Every texture an effect uses repeats, so its sides must be
// powers of two.
//
// Scroll rates are texels per second times MATERIAL_FX_RATE_ONE (16): +-2047
// texels per second in steps of 1/16. The position is the rate times the
// engine's effect clock (material_fx.h: advanced by scene_update(), reset by
// scene_init()), shown in the RDP's quarter-texel steps.
#define MATERIAL_FX_RATE_ONE   16
#define MATERIAL_FX_RATE_MAX   32767           // the largest |rate| a record holds (2047.94 texels/s)
// Texels per second in rate units: rounded to the nearest, halves away from
// zero (as tools/mesh_build.py rounds a mesh file's rates), and clamped to
// +-MATERIAL_FX_RATE_MAX (the tool refuses such a rate instead). A constant
// expression for a constant argument; the argument is evaluated more than
// once, so pass a number or a plain variable.
#define MATERIAL_FX_RATE(texels_per_second) ((int16_t)( \
    (texels_per_second) * MATERIAL_FX_RATE_ONE >= MATERIAL_FX_RATE_MAX ? MATERIAL_FX_RATE_MAX : \
    (texels_per_second) * MATERIAL_FX_RATE_ONE <= -MATERIAL_FX_RATE_MAX ? -MATERIAL_FX_RATE_MAX : \
    (texels_per_second) >= 0 ? (int)((texels_per_second) * MATERIAL_FX_RATE_ONE + 0.5) \
                             : -(int)(0.5 - (texels_per_second) * MATERIAL_FX_RATE_ONE)))
// Detail scale: detail texels per base texel as a power of two (the RDP's
// tile shift): 0 the base's own scale, 2 four detail texels per base texel,
// -1 one per two
#define MATERIAL_FX_DETAIL_SCALE_MIN (-10)
#define MATERIAL_FX_DETAIL_SCALE_MAX 5

// MaterialFx.flags
enum {
    MATERIAL_FX_MIPMAP = 1 << 0,   // draw the base texture's mipmaps (its sprite built with mksprite --mipmap BOX),
                                   // trilinear; a material cannot have both mipmaps and a detail texture
};
#define MATERIAL_FX_FLAGS_KNOWN MATERIAL_FX_MIPMAP

typedef struct {
    int16_t scroll_s, scroll_t;             // the base texture's scroll, MATERIAL_FX_RATE() units
    int16_t detail_scroll_s, detail_scroll_t;   // the detail texture's, in its own texels
    int8_t  detail_slot;                    // the detail texture's slot; -1: none
    int8_t  detail_scale;                   // MATERIAL_FX_DETAIL_SCALE_MIN..MAX
    uint8_t flags;                          // MATERIAL_FX_MIPMAP
    // Written by the builder from the material (mesh_add_material_fx(),
    // mesh_set_material_fx()): what the effects' bind needs of it
    int8_t  base_slot;                      // its texture_slot
    uint8_t shading;                        // its shading
    uint8_t transparency;                   // its transparency
    // A flipbook (Phase 4 X1; were reserved bytes): the base texture is a
    // sheet of equal frames, MATERIAL_FX_GRID(cols, rows), shown one at a
    // time at flip_fps frames a second of the effect clock, row by row,
    // looping; the mesh's texture coordinates span one frame. 0 fps: none.
    uint8_t flip_grid;
    uint8_t flip_fps;
} MaterialFx;
_Static_assert(sizeof(MaterialFx) == 16, "MaterialFx is 16 bytes (geometry block size: tools/mesh_build.py)");

// A flipbook's grid: cols x rows frames, 1..16 each (MaterialFx.flip_grid).
// The sheet must divide into it exactly; with cols > 1 a frame's width must
// be whole TMEM words (a multiple of 16 texels for 4-bit formats, 8 for
// 8-bit, 4 for 16-bit), with rows > 1 its height even; the sheet must fit
// TMEM whole (texture.h). Otherwise it is drawn whole (the reason logged once).
// Constant arguments outside 1..16 stop the build (a negative array size in
// the check below); others are clamped by material_fx_grid(), logged once.
#define MATERIAL_FX_GRID_MAX 16
#define MATERIAL_FX_GRID(cols, rows) __builtin_choose_expr(                                   \
    MATERIAL_FX_IS_CONSTANT(cols) && MATERIAL_FX_IS_CONSTANT(rows),                           \
    (uint8_t)(MATERIAL_FX_GRID_RAW(cols, rows) +                                              \
              0 * sizeof(char[MATERIAL_FX_GRID_OK(cols, rows) ? 1 : -1])),                    \
    material_fx_grid((cols), (rows)))
#define MATERIAL_FX_GRID_COLS(grid)  (((grid) & 15) + 1)
#define MATERIAL_FX_GRID_ROWS(grid)  (((grid) >> 4) + 1)
// The grid's parts (MATERIAL_FX_GRID's): whether a value is an integer
// constant expression (the idiom of Linux's __is_constexpr), the range, the
// byte
#define MATERIAL_FX_IS_CONSTANT(x)   (sizeof(int) == sizeof(*(8 ? ((void *)((long)(x) * 0l)) : (int *)8)))
#define MATERIAL_FX_GRID_OK(c, r)    ((c) >= 1 && (c) <= MATERIAL_FX_GRID_MAX && (r) >= 1 && (r) <= MATERIAL_FX_GRID_MAX)
#define MATERIAL_FX_GRID_RAW(c, r)   ((uint8_t)((((r) - 1) & 15) << 4 | (((c) - 1) & 15)))
// The grid of run-time values: each clamped to 1..MATERIAL_FX_GRID_MAX
// (logged once, debug builds)
uint8_t material_fx_grid(int cols, int rows);

// An effect record with every field not named at its default: no scroll, no
// detail, no mipmaps, no flipbook (a repeating texture). For example
//   MATERIAL_FX_DEF(.scroll_s = MATERIAL_FX_RATE(6), .detail_slot = 9, .detail_scale = 2)
//   MATERIAL_FX_DEF(.flip_grid = MATERIAL_FX_GRID(4, 2), .flip_fps = 12)
// Build every MaterialFx with it (or copy one a mesh returns): one filled
// field by field on the stack holds the toolchain's 0xFE pattern in every
// field not set, and mesh_add_material_fx() / mesh_set_material_fx() assert
// on its flags (debug builds; release builds drop them).
#define MATERIAL_FX_DEF(...) ((MaterialFx){.detail_slot = -1, __VA_ARGS__})

// How mesh_draw() draws translucent and decal groups (Phase 3 S8, docs/RENDERING.md, "Transparency" and
// "Decals"). Opaque groups are not affected.
#define MESH_TRANSLUCENT_BLENDER RDPQ_BLENDER_MULTIPLY  // colour * a + framebuffer * (1 - a), a = opacity (x texel alpha)
#define MESH_TRANSLUCENT_Z_WRITE false      // tested against the Z-buffer, not written: what lies behind stays drawable
#define MESH_DECAL_ZMODE         ZMODE_DECAL // passes where the depth matches the Z-buffer within the depth slopes
#define MESH_DECAL_Z_WRITE       false      // a decal adds nothing to the Z-buffer: it lies on what is there
// Debug builds log a translucent draw that comes after an opaque one, or more
// than this many world units nearer than the translucent draw before it
// (view depth of the model's translation, the sorts' key), once each
#define MESH_ORDER_CHECK_SLACK   0.5f

// --- Vertex ---

typedef struct {
    float position[3];          // Local-space XYZ
    float normal[3];            // Local-space normal (lighting + backface cull)
    float uv[2];                // Texture coordinates (S, T)
} MeshVertex;
_Static_assert(sizeof(MeshVertex) == 32, "MeshVertex is 32 bytes (geometry block size: tools/mesh_build.py)");

// --- Face Group ---

typedef struct {
    int material_index;         // Index into Mesh.materials[]
    int index_start;            // First index in Mesh.indices[]
    int index_count;            // Number of indices (must be multiple of 3)
    int vertex_start;           // the vertices the group's triangles use: [vertex_start,
    int vertex_count;           //   vertex_start + vertex_count), at most MESH_GROUP_MAX_VERTS
                                //   (mesh_finalize arranges it; mesh_draw transforms them once)

    // Filled by mesh_compute_bounds() (mesh_analyze_group)
    float center[3];            // Average vertex position (local space)
    float normal[3];            // Shared normal if planar, else normalised average
    bool  planar;               // One normal, one plane: cull/light the group once
} MeshFaceGroup;
_Static_assert(sizeof(MeshFaceGroup) == 48, "MeshFaceGroup is 48 bytes (geometry block size: tools/mesh_build.py)");

// --- Draw header (Phase 3 S3b, D26) ---
// What drawing reads, written by mesh_finalize() at the start of the
// geometry block and followed there by the face groups and materials it
// points to. The block sits at a fixed D-cache colour (engine/hot.h), and a
// Mesh wherever its owner put it (a static moves with the data layout), so
// mesh_draw() and the projected shadows read only `draw` from the Mesh and
// everything else from here. Materials changed after finalizing go through
// mesh_set_material().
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
#if defined(N64)                // the host tests' pointers are 8 bytes
_Static_assert(sizeof(MeshDraw) == 48, "MeshDraw is 48 bytes (geometry block size: tools/mesh_build.py)");
#endif

// --- Mesh ---

// Mesh.fx_mask, one bit per material (Phase 3 S11b): as narrow as
// MESH_MAX_MATERIALS allows, in what is padding after Mesh.backface_cull up
// to 16 materials
#if MESH_MAX_MATERIALS <= 16
typedef uint16_t MeshFxMask;
#elif MESH_MAX_MATERIALS <= 32
typedef uint32_t MeshFxMask;
#else
#error "MESH_MAX_MATERIALS over 32: Mesh.fx_mask has one bit per material (mesh.h)"
#endif

typedef struct {
    MeshDraw *draw;             // set by mesh_finalize(); NULL while building or when empty
    // A group with triangles has a translucent material (Phase 3 S8, set by
    // mesh_finalize() and mesh_set_material(); mesh_is_translucent()). Beside
    // `draw`, on the struct's first D-cache line: the draw-order sorts read it
    // for every entry, and the draw header would be one dependent line more.
    bool translucent;
    bool finalized;             // no vertices or triangles can be added any more

    // Geometry (heap-allocated). While a mesh is built the two arrays grow
    // as needed; mesh_finalize() moves them into the mesh's exact-size block
    // (the draw header, groups and materials, then vertices and indices),
    // which starts at `draw` (roadmap D8) inside a page it may share with
    // other meshes' blocks (Phase 3 S12c).
    MeshVertex *vertices;
    uint16_t *indices;
    int vertex_count;
    int index_count;
    int vertex_capacity;        // allocated entries while building
    int index_capacity;
    void *block;                // the page holding the block; the mesh holds one reference to it,
                                // which only mesh_cleanup() releases (NULL while building)

    // Materials & face groups (as built; drawing reads the copies in `draw`)
    Material materials[MESH_MAX_MATERIALS];
    int material_count;
    MeshFaceGroup groups[MESH_MAX_GROUPS];
    int group_count;

    // Bounding volume (local-space, for frustum culling)
    vec3_t bound_center;
    float bound_radius;

    // Flags
    bool backface_cull;         // Enable CPU backface culling (default: true)

    // Material effects (Phase 3 S11b): bit i of fx_mask for a material i
    // added with mesh_add_material_fx(). `fx` holds their records: while
    // building a heap array indexed by material (NULL until the first one),
    // after mesh_finalize() the records in the geometry block, one per bit,
    // in material order (NULL: none)
    MeshFxMask fx_mask;
    MaterialFx *fx;
} Mesh;
_Static_assert(MESH_MAX_MATERIALS <= (int)sizeof(MeshFxMask) * 8, "Mesh.fx_mask holds one bit per material");

// --- Lifecycle ---

void mesh_init(Mesh *mesh);
void mesh_cleanup(Mesh *mesh);

// --- Building ---
// Usage: mesh_init → add materials → begin_group → add vertices/triangles →
//        end_group → (repeat) → mesh_finalize

int  mesh_add_material(Mesh *mesh, Material mat);
int  mesh_add_vertex(Mesh *mesh, MeshVertex vert);
void mesh_add_triangle(Mesh *mesh, uint16_t i0, uint16_t i1, uint16_t i2);
int  mesh_begin_group(Mesh *mesh, int material_index);
void mesh_end_group(Mesh *mesh);
void mesh_compute_bounds(Mesh *mesh);   // also analyses every face group
void mesh_analyze_group(const Mesh *mesh, MeshFaceGroup *group);

// Last build step. Gives every face group a contiguous vertex range of at
// most MESH_GROUP_MAX_VERTS (the vertex cache, Phase 3 S3): builders that add
// a group's vertices after mesh_begin_group() already have one; otherwise the
// groups are rebuilt, each group's vertices copied in the order its
// triangles first use them and its indices rewritten, a group over the limit
// split into parts grown over adjacent triangles (or cut in triangle order
// when that is no worse; docs/MESH_SYSTEM.md). Then computes bounds and face-group data
// (mesh_compute_bounds) and moves everything drawing reads into one
// exact-size allocation placed at a fixed D-cache colour (engine/hot.h, D26):
// the draw header, the face groups and materials, the vertices, the indices.
// Adding materials, vertices or triangles afterwards fails. The finalized
// vertices stay at mesh->vertices (== mesh->draw->vertices) in that block,
// and their texture coordinates (MeshVertex.uv) may be rewritten in place by
// the mesh's owner between draws: mesh_draw() reads them on the CPU while it
// records, so frames already queued keep what they computed (the billboards
// set their quad's coordinates to each texture's size this way). Positions,
// normals and indices may not be rewritten: the bounds, the face groups'
// planes and the group ranges were computed from them.
void mesh_finalize(Mesh *mesh);

// Replaces a material, before or after mesh_finalize() (billboards change
// their texture and colour per draw). Out-of-range indices are ignored.
// After finalizing it also keeps Mesh.translucent in step. Like
// mesh_add_material(), asserts on unknown Material.flags bits. A material
// that had effects is drawn without them from then on (its record stays:
// mesh_set_material_fx() gives them back).
void mesh_set_material(Mesh *mesh, int index, Material mat);

// --- Material effects (Phase 3 S11b, MaterialFx above) ---
// Adds a textured material with effects; returns its index as
// mesh_add_material() does. The record is copied (it may live on the stack).
// What cannot be drawn is dropped with a log line in debug builds, and the
// material keeps the rest: effects on an untextured material (none kept),
// mipmaps together with a detail texture (the detail goes: the RDP's mode
// API has no combiner for both), an alpha cut-out with mipmaps or a detail
// texture (the cut-out goes: 2-cycle mode), a detail scale out of range or a
// rate of -32768 (clamped to the range). Unknown effect flags or non-zero
// reserved bytes assert in debug builds (a record not built with
// MATERIAL_FX_DEF()) and are dropped in release builds.
int  mesh_add_material_fx(Mesh *mesh, Material mat, const MaterialFx *fx);
// Replaces a material and its effects, before or after mesh_finalize(), on a
// material added with mesh_add_material_fx() (its record's room is reserved
// in the geometry block at finalize). False, and nothing changed, for another
// material. A scroll rate changed this way moves the texture to where the
// new rate puts it at the clock's time: a jump unless the clock is at 0. A
// record that changes makes the effects' bind set every effect material's
// tiles again in that frame (material_fx_records_changed()); the same record
// written again (a material read back and tinted) costs nothing.
bool mesh_set_material_fx(Mesh *mesh, int index, Material mat, const MaterialFx *fx);
// The effects a material is drawn with; NULL when it has none (a material
// added without, or replaced by mesh_set_material() since)
const MaterialFx *mesh_material_fx(const Mesh *mesh, int index);
// The texture slot a material draws its texture from: its texture_slot, or
// for a material with effects its record's base slot (-1: untextured)
int  mesh_material_slot(const Mesh *mesh, int index);

// --- Geometry placement (docs/MESH_SYSTEM.md "Geometry placement") ---
// Each finalized mesh's block sits at a fixed D-cache colour in the window of
// engine/hot.h. A game changes these here or with -D in CFLAGS (then
// rebuilds everything: mesh_build.c is what reads them):
//  MESH_GEOMETRY_PAGES 1 (default): the blocks of one pass through the window
//    share one 8 KB-aligned allocation, so the bytes below the window are paid
//    once per pass; 0: one allocation per block (the S9.1 rule).
//  MESH_GEOMETRY_FIRST_ALONE 1 (default): the first block after
//    mesh_placement_reset() gets an allocation of its own size, so a scene that
//    loads one mesh at a time holds no reserved window; 0: it opens a page too.
#ifndef MESH_GEOMETRY_PAGES
#define MESH_GEOMETRY_PAGES       1
#endif
#ifndef MESH_GEOMETRY_FIRST_ALONE
#define MESH_GEOMETRY_FIRST_ALONE 1
#endif
// Blocks and the vertices in them start on a D-cache line: a power of two,
// at least 16 (MeshDraw's alignment), dividing ENGINE_GEOMETRY_COLOUR_LO
// (mesh_build.c asserts it). tools/mesh_build.py reads this, the struct sizes
// asserted above and the window of engine/hot.h to report each mesh's block.
#ifndef MESH_BLOCK_ALIGN
#define MESH_BLOCK_ALIGN          16
#endif

// Whether a finalized mesh draws blended (Phase 3 S8): one of its groups with
// triangles has a translucent material. Such a mesh is ordered as one
// translucent object, after every opaque one, back to front (draw_order.h);
// its groups, opaque ones included, draw in their own order. Not finalized,
// empty or NULL: false.
static inline bool mesh_is_translucent(const Mesh *mesh) {
    return mesh && mesh->translucent;
}

// Start packing geometry blocks from the window's first colour again. The
// scene system calls it at every scene init, so a scene's meshes take the
// same colours after every boot and reset. It also ends the pass's shared
// page (mesh_build.c; docs/MESH_SYSTEM.md "Geometry placement") and, in
// debug builds, logs what the blocks placed since the last reset cost
// (a MESH_HEAP row).
void mesh_placement_reset(void);

// Ends the open page: shrinks it to its blocks, so the rest of the window it
// reserved goes back to the heap. The packing goes on at the same colour, a
// later block starting a new page. Call it when a batch of loading is done:
// the scene system calls it after a scene's on_init; a scene that loads
// meshes later (a level streamed in) calls it after that load.
void mesh_placement_trim(void);

// What the geometry placement holds (Phase 3 S12c). The first group counts
// the blocks placed since the last mesh_placement_reset(), as placed (frees
// are not subtracted); the live_* pair counts what is allocated now.
typedef struct {
    int blocks;                 // blocks placed
    int block_bytes;            // their sizes (each rounded up to 16 bytes)
    int heap_bytes;             // the pages they took (requested bytes, after shrinking)
    int unpooled_bytes;         // what one allocation per block would take (the S9.1 rule)
    int pages;                  // allocations made: shared pages and blocks with their own
    int big;                    // blocks larger than the window (placed at LO, alone)
    int past_hi, past_max;      // bytes of those blocks past ENGINE_GEOMETRY_COLOUR_HI / _MAX
    int tail_bytes;             // the open page's reserved, unused end
    int live_pages, live_bytes; // pages allocated now, and their bytes
    int shrink;                 // 1: realloc shrinks pages in place; 0: it moves them, so pages
                                //   keep their reserved ends; -1: not probed yet (no page ended)
} MeshPlacementStats;
void mesh_placement_stats(MeshPlacementStats *out);

// World-space bounding sphere under a model matrix, from a local one: the
// centre is transformed, the radius scaled by the largest axis scale (squared
// column lengths compared, one sqrtf). For frustum culling.
static inline void mesh_world_sphere(const vec3_t *local_center, float local_radius,
                                     const mat4_t *model, vec3_t *center, float *radius) {
    vec4_t c;
    mat4_mul_vec3(&c, model, local_center);
    *center = (vec3_t){c.x, c.y, c.z};
    float sx = model->m[0][0] * model->m[0][0] + model->m[0][1] * model->m[0][1] +
               model->m[0][2] * model->m[0][2];
    float sy = model->m[1][0] * model->m[1][0] + model->m[1][1] * model->m[1][1] +
               model->m[1][2] * model->m[1][2];
    float sz = model->m[2][0] * model->m[2][0] + model->m[2][1] * model->m[2][1] +
               model->m[2][2] * model->m[2][2];
    float m = sx > sy ? (sx > sz ? sx : sz) : (sy > sz ? sy : sz);
    *radius = local_radius * sqrtf(m);
}

// World-space bounding sphere of a mesh under a model matrix
static inline void mesh_world_bounds(const Mesh *mesh, const mat4_t *model,
                                     vec3_t *center, float *radius) {
    mesh_world_sphere(&mesh->bound_center, mesh->bound_radius, model, center, radius);
}

// Normal matrix of a model matrix: its cofactor matrix (inverse transpose
// times the determinant), so non-uniform scale keeps normals perpendicular to
// their faces. cof[k] = column_{k+1} x column_{k+2}; a local normal n maps to
// out[r] = cof[0][r]*n[0] + cof[1][r]*n[1] + cof[2][r]*n[2] (not unit length).
static inline void mesh_normal_matrix(const mat4_t *m, float cof[3][3]) {
    for (int k = 0; k < 3; k++) {
        const float *a = m->m[(k + 1) % 3];
        const float *b = m->m[(k + 2) % 3];
        cof[k][0] = a[1] * b[2] - a[2] * b[1];
        cof[k][1] = a[2] * b[0] - a[0] * b[2];
        cof[k][2] = a[0] * b[1] - a[1] * b[0];
    }
}

// Twice the signed area of a screen-space triangle (x right, y down).
// Front faces are wound counter-clockwise seen from outside the mesh, which
// after the viewport's Y flip gives a NEGATIVE area; >= 0 is a back face or
// degenerate. Used by mesh_draw's per-triangle cull.
static inline float mesh_screen_area2(const float a[2], const float b[2],
                                      const float c[2]) {
    return (b[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (b[1] - a[1]);
}

// --- Rendering ---

void mesh_draw(const Mesh *mesh, const mat4_t *model,
               const Camera *cam, const LightConfig *light);

// Shading override (Phase 3 S5): MESH_SHADING_FLAT draws every smooth
// material flat, as before S5 (the visual A/B: the demo's Lighting > Shading,
// the viewer's C-Right). Read once per mesh_draw(); release builds too.
typedef enum {
    MESH_SHADING_MATERIAL,      // each material as it says (default)
    MESH_SHADING_FLAT,          // all flat
} MeshShadingOverride;
void mesh_set_shading_override(MeshShadingOverride mode);
MeshShadingOverride mesh_get_shading_override(void);

// Measurement (Bench = Mesh, ROADMAP_v2 Phase 3 S1): mesh_draw transforms,
// culls and lights as usual but does not submit the triangles, so the
// difference in mesh_tris is the submission's share. Debug builds only (a
// no-op in release).
void mesh_debug_set_skip_submit(bool skip);
// Measurement (Phase 3 S3): the vertex cache refilled for every triangle, its
// three corners transformed as the per-corner renderer before it did, so the
// difference in mesh_tris is what vertex reuse saves. Debug builds only.
void mesh_debug_set_no_reuse(bool no_reuse);
// Debug check of the draw order (Phase 3 S8, mesh.c): while `on`, the draws
// come from an order the engine made itself (the scene's object list,
// scene_draw()), whose keys (position + sort_offset) the check cannot see, so
// it skips its back-to-front comparison and keeps the opaque-between-
// translucent one. Debug builds only (a no-op in release).
void mesh_debug_set_ordered(bool on);

// Measurement (Phase 3 S5, Bench = Shade): smooth groups lit in world space
// whatever the model matrix (each vertex's normal and position transformed),
// against the object space a uniform scale gets. Debug builds only.
void mesh_debug_set_world_light(bool on);

#endif

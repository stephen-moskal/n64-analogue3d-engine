#include "mesh.h"
#include "material_fx.h"
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <math.h>
#include "../engine/hot.h"

// Mesh building and bounds. No rendering dependencies, so this file is also
// compiled into the host unit tests (tests/host).

// Build arrays start at these sizes and double as needed (roadmap D8: every
// mesh used to allocate MESH_MAX_* entries, 18 KB, whatever its size).
#define MESH_INITIAL_VERTICES  16
#define MESH_INITIAL_INDICES   48

// --- Lifecycle ---

void mesh_init(Mesh *mesh) {
    memset(mesh, 0, sizeof(Mesh));
    mesh->draw = NULL;
    mesh->vertices = NULL;
    mesh->indices = NULL;
    mesh->block = NULL;
    mesh->backface_cull = true;
}

static void geometry_release(void *page);

void mesh_cleanup(Mesh *mesh) {
    if (mesh->block) {
        geometry_release(mesh->block);  // finalized: the block lives in a shared page
    } else {
        free(mesh->vertices);
        free(mesh->indices);
        if (!mesh->finalized) free(mesh->fx);   // the effects' build array (after finalize: in the block)
    }
    mesh->draw = NULL;
    mesh->block = NULL;
    mesh->vertices = NULL;
    mesh->indices = NULL;
    mesh->fx = NULL;
    mesh->fx_mask = 0;
    mesh->vertex_count = mesh->vertex_capacity = 0;
    mesh->index_count = mesh->index_capacity = 0;
    mesh->material_count = 0;
    mesh->group_count = 0;
    mesh->finalized = false;
    mesh->translucent = false;
}

// Grow a build array to hold at least `needed` entries (doubling, capped at
// `max`). Returns false when `needed` exceeds `max` or memory runs out.
static bool grow_array(void **array, int *capacity, int needed, int initial,
                       int max, size_t elem_size) {
    if (needed <= *capacity) return true;
    if (needed > max) return false;
    int cap = *capacity > 0 ? *capacity : initial;
    while (cap < needed) cap *= 2;
    if (cap > max) cap = max;
    void *p = realloc(*array, (size_t)cap * elem_size);
    if (!p) return false;
    *array = p;
    *capacity = cap;
    return true;
}

// --- Building ---

// Unknown Material.flags bits are almost always a Material filled field by
// field on the stack: libdragon's -ftrivial-auto-var-init=pattern leaves 0xFE
// in the fields not set (transparency too: opacity 1, drawn nearly invisible)
#define ASSERT_MATERIAL_FLAGS(mat) \
    assertf(((mat).flags & ~MATERIAL_FLAGS_KNOWN) == 0, \
            "Material.flags 0x%02x has unknown bits: build a Material with a designated initialiser or " \
            "MATERIAL_FLAT()/MATERIAL_TEX() (mesh.h); a field-by-field stack Material holds 0xFE in every " \
            "field not set", (mat).flags)

// A mesh past a build limit cannot come out as written (a group without its
// material, triangles in the group before or missing, a vertex its triangles
// cannot name), so debug builds stop there; the assert's message also reaches
// the USB log of an unattended run. Release builds fail the call as before.
#define MESH_LIMIT_HIT(what, define, value) \
    assertf(0, "%s: the mesh has " define " (%d) already: split it, or raise the limit (mesh.h, " \
            "docs/CONFIG.md)", what, value)

int mesh_add_material(Mesh *mesh, Material mat) {
    assertf(!mesh->finalized, "mesh_add_material() after mesh_finalize()");
    ASSERT_MATERIAL_FLAGS(mat);
    if (mesh->finalized) return -1;
    if (mesh->material_count >= MESH_MAX_MATERIALS) {
        MESH_LIMIT_HIT("mesh_add_material", "MESH_MAX_MATERIALS", MESH_MAX_MATERIALS);
        return -1;
    }
    int idx = mesh->material_count++;
    mesh->materials[idx] = mat;
    return idx;
}

// A group with triangles has a translucent material: Mesh.translucent, which
// the draw-order code reads (Phase 3 S8)
static bool any_translucent(const Mesh *mesh) {
    for (int g = 0; g < mesh->group_count; g++) {
        const MeshFaceGroup *grp = &mesh->groups[g];
        if (grp->index_count > 0 && grp->material_index >= 0 && grp->material_index < mesh->material_count &&
            mesh->materials[grp->material_index].transparency) return true;
    }
    return false;
}

static MaterialFx *fx_slot(const Mesh *mesh, int index);

void mesh_set_material(Mesh *mesh, int index, Material mat) {
    // A material read back from mesh->materials (the LOD tints) keeps its effects
    if (index >= 0 && index < mesh->material_count && (mat.flags & MATERIAL_FX)) {
        const MaterialFx *fx = fx_slot(mesh, index);
        if (fx) {
            MaterialFx keep = *fx;
            mat.flags &= (uint8_t)~MATERIAL_FX;
            mesh_set_material_fx(mesh, index, mat, &keep);
            return;
        }
    }
    ASSERT_MATERIAL_FLAGS(mat);
    if (index < 0 || index >= mesh->material_count) return;
    mesh->materials[index] = mat;
    if (mesh->draw) mesh->draw->materials[index] = mat;   // the copy drawing reads
    if (mesh->finalized) mesh->translucent = any_translucent(mesh);
}

// --- Material effects (Phase 3 S11b) ---

// What cannot be drawn is dropped, each reason logged once (debug builds)
#define FX_DROP(flag, ...) do { \
    static bool flag; \
    if (!flag) { flag = true; debugf("mesh_add_material_fx: " __VA_ARGS__); } \
} while (0)

// Unknown MaterialFx.flags bits are almost always a record filled field by
// field on the stack, as for Material: the 0xFE pattern would also scroll it
// backwards at -258 units in every rate not set
#define ASSERT_FX_FIELDS(fx) \
    assertf(((fx)->flags & ~MATERIAL_FX_FLAGS_KNOWN) == 0, \
            "MaterialFx flags 0x%02x: build a MaterialFx with MATERIAL_FX_DEF(...) " \
            "(mesh.h); a field-by-field stack MaterialFx holds 0xFE in every field not set", (fx)->flags)

uint8_t material_fx_grid(int cols, int rows) {
    if (!MATERIAL_FX_GRID_OK(cols, rows)) {
        static bool told;
        if (!told) {
            told = true;
            debugf("MATERIAL_FX_GRID(%d, %d): a flipbook grid has 1..%d columns and rows: clamped (logged once)\n",
                   cols, rows, MATERIAL_FX_GRID_MAX);
        }
        cols = cols < 1 ? 1 : cols > MATERIAL_FX_GRID_MAX ? MATERIAL_FX_GRID_MAX : cols;
        rows = rows < 1 ? 1 : rows > MATERIAL_FX_GRID_MAX ? MATERIAL_FX_GRID_MAX : rows;
    }
    return MATERIAL_FX_GRID_RAW(cols, rows);
}

// MATERIAL_FX_RATE() keeps rates within +-MATERIAL_FX_RATE_MAX; a record
// written otherwise can hold the one value past it
static int16_t fx_clamp_rate(int16_t r) {
    return r < -MATERIAL_FX_RATE_MAX ? -MATERIAL_FX_RATE_MAX : r;
}

// The record as it will draw, from the caller's and the material's; false
// when the material cannot have effects (untextured). The material loses a
// cut-out 2-cycle mode cannot keep.
static bool fx_sanitize(Material *mat, MaterialFx *out, const MaterialFx *in) {
    ASSERT_FX_FIELDS(in);
    if (mat->type != MATERIAL_TEXTURED || mat->texture_slot < 0) {
        FX_DROP(told_flat, "effects on an untextured material: drawn without them (logged once)\n");
        return false;
    }
    *out = *in;
    if (out->flags & ~MATERIAL_FX_FLAGS_KNOWN) {
        FX_DROP(told_flags, "unknown MaterialFx.flags 0x%02x dropped (logged once)\n", out->flags);
        out->flags &= MATERIAL_FX_FLAGS_KNOWN;
    }
    out->scroll_s = fx_clamp_rate(out->scroll_s);
    out->scroll_t = fx_clamp_rate(out->scroll_t);
    out->detail_scroll_s = fx_clamp_rate(out->detail_scroll_s);
    out->detail_scroll_t = fx_clamp_rate(out->detail_scroll_t);
    if (out->detail_slot < -1) out->detail_slot = -1;
    if ((out->flags & MATERIAL_FX_MIPMAP) && out->detail_slot >= 0) {
        FX_DROP(told_both, "mipmaps and a detail texture on one material: the detail is dropped (the RDP mode "
                "API has no combiner for both; logged once)\n");
        out->detail_slot = -1;
    }
    if (out->detail_slot < 0) {
        out->detail_scale = 0;
        out->detail_scroll_s = out->detail_scroll_t = 0;
    } else if (out->detail_scale < MATERIAL_FX_DETAIL_SCALE_MIN || out->detail_scale > MATERIAL_FX_DETAIL_SCALE_MAX) {
        FX_DROP(told_scale, "detail scale %d clamped to %d..%d (logged once)\n", out->detail_scale,
                MATERIAL_FX_DETAIL_SCALE_MIN, MATERIAL_FX_DETAIL_SCALE_MAX);
        out->detail_scale = out->detail_scale < MATERIAL_FX_DETAIL_SCALE_MIN ? MATERIAL_FX_DETAIL_SCALE_MIN
                                                                            : MATERIAL_FX_DETAIL_SCALE_MAX;
    }
    // A flipbook (Phase 4 X1) moves TILE0's address a frame at a time; mip
    // levels would need every level's frame on a TMEM word as well
    if (out->flip_fps && (out->flags & MATERIAL_FX_MIPMAP)) {
        FX_DROP(told_flip_mip, "a flipbook with mipmaps: the mipmaps are dropped (logged once)\n");
        out->flags &= (uint8_t)~MATERIAL_FX_MIPMAP;
    }
    if (!out->flip_fps) out->flip_grid = 0;
    if (mat->alpha_cutout && ((out->flags & MATERIAL_FX_MIPMAP) || out->detail_slot >= 0)) {
        FX_DROP(told_cutout, "an alpha cut-out with mipmaps or a detail texture: the cut-out is dropped "
                "(2-cycle mode; logged once)\n");
        mat->alpha_cutout = false;
    }
    out->base_slot = (int8_t)mat->texture_slot;
    out->shading = mat->shading;
    out->transparency = mat->transparency;
    return true;
}

// The record of material `index` (its bit set in fx_mask), wherever it is now
static MaterialFx *fx_slot(const Mesh *mesh, int index) {
    if (!mesh->fx || !(mesh->fx_mask & (1u << index))) return NULL;
    if (!mesh->finalized) return &mesh->fx[index];
    // In the block: one record per bit, in material order
    int k = 0;
    for (int i = 0; i < index; i++) k += (mesh->fx_mask >> i) & 1;
    return &mesh->fx[k];
}

int mesh_add_material_fx(Mesh *mesh, Material mat, const MaterialFx *fx) {
    ASSERT_MATERIAL_FLAGS(mat);
    MaterialFx rec;
    if (!fx || !fx_sanitize(&mat, &rec, fx)) return mesh_add_material(mesh, mat);
    if (!mesh->finalized && !mesh->fx) {
        mesh->fx = calloc(MESH_MAX_MATERIALS, sizeof(MaterialFx));
        assertf(mesh->fx, "mesh_add_material_fx: out of memory");
        if (!mesh->fx) return mesh_add_material(mesh, mat);     // drawn without its effects
    }
    int idx = mesh_add_material(mesh, mat);
    if (idx < 0) return idx;
    mesh->fx[idx] = rec;
    mesh->fx_mask |= (MeshFxMask)(1u << idx);
    mesh->materials[idx].flags |= MATERIAL_FX;
    return idx;
}

bool mesh_set_material_fx(Mesh *mesh, int index, Material mat, const MaterialFx *fx) {
    ASSERT_MATERIAL_FLAGS(mat);
    MaterialFx *slot = index >= 0 && index < mesh->material_count ? fx_slot(mesh, index) : NULL;
    assertf(slot, "mesh_set_material_fx: material %d was not added with mesh_add_material_fx(): no room for "
            "effects (docs/RENDERING.md, \"Material effects\")", index);
    if (!slot) return false;
    MaterialFx rec;
    if (!fx || !fx_sanitize(&mat, &rec, fx)) {          // drawn plain from now on; the record stays
        mesh_set_material(mesh, index, mat);
        return true;
    }
    // A changed record: the effects' bind keeps no tiles set from the old one.
    // The same record again (a material read back and tinted, every frame
    // perhaps) leaves every effect material's kept tiles alone
    if (memcmp(slot, &rec, sizeof(rec)) != 0) {
        *slot = rec;
        material_fx_records_changed();
    }
    mat.flags |= MATERIAL_FX;
    mesh->materials[index] = mat;
    if (mesh->draw) {
        Material drawn = mat;
        drawn.texture_slot = material_fx_handle(slot);
        mesh->draw->materials[index] = drawn;
    }
    if (mesh->finalized) mesh->translucent = any_translucent(mesh);
    return true;
}

const MaterialFx *mesh_material_fx(const Mesh *mesh, int index) {
    if (index < 0 || index >= mesh->material_count || !(mesh->materials[index].flags & MATERIAL_FX)) return NULL;
    return fx_slot(mesh, index);
}

int mesh_material_slot(const Mesh *mesh, int index) {
    if (index < 0 || index >= mesh->material_count) return -1;
    const Material *m = &mesh->materials[index];
    return m->type == MATERIAL_TEXTURED ? m->texture_slot : -1;
}

int mesh_add_vertex(Mesh *mesh, MeshVertex vert) {
    assertf(!mesh->finalized, "mesh_add_vertex() after mesh_finalize()");
    if (mesh->finalized) return -1;
    if (mesh->vertex_count >= MESH_MAX_VERTICES) {
        MESH_LIMIT_HIT("mesh_add_vertex", "MESH_MAX_VERTICES", MESH_MAX_VERTICES);
        return -1;
    }
    // Within the limit only a failed allocation fails (the heap is full)
    if (!grow_array((void **)&mesh->vertices, &mesh->vertex_capacity,
                    mesh->vertex_count + 1, MESH_INITIAL_VERTICES,
                    MESH_MAX_VERTICES, sizeof(MeshVertex))) return -1;

    int idx = mesh->vertex_count++;
    mesh->vertices[idx] = vert;
    return idx;
}

void mesh_add_triangle(Mesh *mesh, uint16_t i0, uint16_t i1, uint16_t i2) {
    assertf(!mesh->finalized, "mesh_add_triangle() after mesh_finalize()");
    if (mesh->finalized) return;
    if (mesh->index_count + 3 > MESH_MAX_INDICES) {
        MESH_LIMIT_HIT("mesh_add_triangle", "MESH_MAX_INDICES", MESH_MAX_INDICES);
        return;
    }
    if (!grow_array((void **)&mesh->indices, &mesh->index_capacity,
                    mesh->index_count + 3, MESH_INITIAL_INDICES,
                    MESH_MAX_INDICES, sizeof(uint16_t))) return;

    mesh->indices[mesh->index_count++] = i0;
    mesh->indices[mesh->index_count++] = i1;
    mesh->indices[mesh->index_count++] = i2;

    // Auto-update current group's index count
    if (mesh->group_count > 0) {
        mesh->groups[mesh->group_count - 1].index_count += 3;
    }
}

int mesh_begin_group(Mesh *mesh, int material_index) {
    // Past the limit the triangles that follow would land in the group
    // before, drawn with its material
    if (mesh->group_count >= MESH_MAX_GROUPS) {
        MESH_LIMIT_HIT("mesh_begin_group", "MESH_MAX_GROUPS", MESH_MAX_GROUPS);
        return -1;
    }

    int idx = mesh->group_count++;
    mesh->groups[idx].material_index = material_index;
    mesh->groups[idx].index_start = mesh->index_count;
    mesh->groups[idx].index_count = 0;
    return idx;
}

void mesh_end_group(Mesh *mesh) {
    // No-op — group's index_count is tracked by mesh_add_triangle.
    // Exists for symmetry with mesh_begin_group and future use.
}

void mesh_compute_bounds(Mesh *mesh) {
    if (mesh->vertex_count == 0) {
        mesh->bound_center = (vec3_t){0, 0, 0};
        mesh->bound_radius = 0;
        return;
    }

    // Compute centroid
    float cx = 0, cy = 0, cz = 0;
    for (int i = 0; i < mesh->vertex_count; i++) {
        cx += mesh->vertices[i].position[0];
        cy += mesh->vertices[i].position[1];
        cz += mesh->vertices[i].position[2];
    }
    float inv_n = 1.0f / mesh->vertex_count;
    cx *= inv_n;
    cy *= inv_n;
    cz *= inv_n;
    mesh->bound_center = (vec3_t){cx, cy, cz};

    // Compute radius (max distance from centroid)
    float max_dist_sq = 0;
    for (int i = 0; i < mesh->vertex_count; i++) {
        float dx = mesh->vertices[i].position[0] - cx;
        float dy = mesh->vertices[i].position[1] - cy;
        float dz = mesh->vertices[i].position[2] - cz;
        float dist_sq = dx * dx + dy * dy + dz * dz;
        if (dist_sq > max_dist_sq) max_dist_sq = dist_sq;
    }
    mesh->bound_radius = sqrtf(max_dist_sq);

    for (int g = 0; g < mesh->group_count; g++) {
        mesh_analyze_group(mesh, &mesh->groups[g]);
    }
}

// Precompute a group's centre, normal and planarity (roadmap D3/D24).
// A group is planar when every vertex shares one normal and lies on the plane
// through the centre: one plane test then decides facing for the whole group.
// Curved groups (sphere bands) wrap around the mesh, so neither the first
// vertex's normal nor the average normal describes them; mesh_draw culls and
// lights those per triangle instead.
void mesh_analyze_group(const Mesh *mesh, MeshFaceGroup *group) {
    group->planar = false;
    group->center[0] = group->center[1] = group->center[2] = 0.0f;
    group->normal[0] = 0.0f; group->normal[1] = 1.0f; group->normal[2] = 0.0f;
    if (group->index_count == 0) return;

    const uint16_t *idx = &mesh->indices[group->index_start];
    float nx = 0, ny = 0, nz = 0;
    for (int i = 0; i < group->index_count; i++) {
        const MeshVertex *v = &mesh->vertices[idx[i]];
        group->center[0] += v->position[0];
        group->center[1] += v->position[1];
        group->center[2] += v->position[2];
        nx += v->normal[0]; ny += v->normal[1]; nz += v->normal[2];
    }
    float inv = 1.0f / group->index_count;
    for (int k = 0; k < 3; k++) group->center[k] *= inv;

    float len = sqrtf(nx * nx + ny * ny + nz * nz);
    if (len > 1e-4f) {
        group->normal[0] = nx / len;
        group->normal[1] = ny / len;
        group->normal[2] = nz / len;
    }

    const float *n0 = mesh->vertices[idx[0]].normal;
    const float EPS = 1e-3f;
    bool planar = true;
    for (int i = 0; i < group->index_count && planar; i++) {
        const MeshVertex *v = &mesh->vertices[idx[i]];
        float dn = fabsf(v->normal[0] - n0[0]) + fabsf(v->normal[1] - n0[1]) +
                   fabsf(v->normal[2] - n0[2]);
        float dp = (v->position[0] - group->center[0]) * n0[0] +
                   (v->position[1] - group->center[1]) * n0[1] +
                   (v->position[2] - group->center[2]) * n0[2];
        if (dn > EPS || fabsf(dp) > EPS * (1.0f + mesh->bound_radius)) planar = false;
    }
    group->planar = planar;
    if (planar) {
        group->normal[0] = n0[0]; group->normal[1] = n0[1]; group->normal[2] = n0[2];
    }
}

// --- Geometry placement (S9.1, D26; pooled since Phase 3 S12c; the colours
// are in engine/hot.h) ---
//
// Each block gets the colour S9.1 gave it: packed after the previous block
// in [LO, HI), back to LO when it does not fit (a wrap), a block larger than
// the window at LO without moving the cursor. What changed is the memory
// around it. An 8 KB-aligned allocation puts a block at its colour by
// leaving the bytes below it unused, up to HI - 16 per block; the blocks of
// one pass through the window now share one such allocation, a page, so
// those bytes are paid once per pass.
//
// A page is opened with the whole window reserved (memalign of HI bytes),
// later blocks of the pass take the next colours in it, and when the pass
// ends (a wrap, mesh_placement_trim() or mesh_placement_reset()) the page is
// shrunk in place to its last block's end. Exceptions: a block larger than
// the window, and the first block after a reset, get an allocation of their
// own size, so a scene that loads one mesh at a time (the viewer, Bench =
// Assets) holds no reserved window. Pages carry a reference count in their
// first bytes (colours below LO, which no block uses); mesh_cleanup()
// releases one and the last release frees the page.

typedef struct {
    uint32_t refs;              // blocks placed in the page and not freed yet
    uint32_t bytes;             // the allocation's size (shrunk when its pass ends)
} GeometryPage;
_Static_assert(sizeof(GeometryPage) <= ENGINE_GEOMETRY_COLOUR_LO, "the page header sits below the window");
_Static_assert(MESH_BLOCK_ALIGN >= 16 && (MESH_BLOCK_ALIGN & (MESH_BLOCK_ALIGN - 1)) == 0,
               "MESH_BLOCK_ALIGN: a power of two, at least MeshDraw's alignment (16)");
_Static_assert(ENGINE_GEOMETRY_COLOUR_LO % MESH_BLOCK_ALIGN == 0 && ENGINE_GEOMETRY_COLOUR_HI % MESH_BLOCK_ALIGN == 0,
               "the colour window must start and end on MESH_BLOCK_ALIGN");

#define GEOMETRY_WINDOW ((uint32_t)(ENGINE_GEOMETRY_COLOUR_HI - ENGINE_GEOMETRY_COLOUR_LO))

// Next free colour in the window. Reset at every scene init, so a scene's
// meshes get the same colours after every boot and every reset.
static uint32_t geometry_cursor = ENGINE_GEOMETRY_COLOUR_LO;
static GeometryPage *geometry_open;     // the page the pass's next block joins (NULL: none)
static bool geometry_fresh = true;      // no block placed since the last reset
static int geometry_shrink = -1;        // realloc shrinks in place: 1 yes, 0 no, -1 not probed
static MeshPlacementStats geometry_stats;

// Whether realloc shrinks a page where it is. newlib's malloc (libdragon's)
// and glibc do; newlib's nano-malloc and others move a block that shrinks by
// more than half, which would leave every block in a page dangling. Probed
// once, on a scratch allocation the size of a page, before the first shrink.
static bool geometry_can_shrink(void) {
    if (geometry_shrink < 0) {
        void *probe = memalign(ENGINE_DCACHE_BYTES, ENGINE_GEOMETRY_COLOUR_HI);
        if (!probe) return false;       // no memory: ask again next time
        uintptr_t was = (uintptr_t)probe;
        void *small = realloc(probe, ENGINE_GEOMETRY_COLOUR_LO);
        if (!small) {                   // failed: the probe is still ours
            free((void *)was);
            return false;
        }
        geometry_shrink = (uintptr_t)small == was;
        free(small);
        if (!geometry_shrink)
            debugf("mesh: realloc moves a shrunk block here: geometry pages keep their reserved ends\n");
    }
    return geometry_shrink == 1;
}

// Ends the pass's page: shrunk to its used part, when the allocator does that in place
static void geometry_close(void) {
    GeometryPage *page = geometry_open;
    if (!page) return;
    geometry_open = NULL;
    uint32_t unused = page->bytes - geometry_cursor;
    if (unused == 0 || !geometry_can_shrink()) return;
    uintptr_t was = (uintptr_t)page;
    GeometryPage *same = realloc(page, geometry_cursor);
    if (!same) return;                  // not shrunk: the page stays as it was
    assertf((uintptr_t)same == was, "mesh: a geometry page moved when shrunk");
    (void)was;                          // assertf is compiled out in release
    same->bytes = geometry_cursor;
    geometry_stats.heap_bytes -= (int)unused;
    geometry_stats.live_bytes -= (int)unused;
}

void mesh_placement_trim(void) {
    geometry_close();
}

static GeometryPage *geometry_page(uint32_t bytes) {
    GeometryPage *page = memalign(ENGINE_DCACHE_BYTES, bytes);
    if (!page) return NULL;
    page->refs = 0;
    page->bytes = bytes;
    geometry_stats.pages++;
    geometry_stats.heap_bytes += (int)bytes;
    geometry_stats.live_pages++;
    geometry_stats.live_bytes += (int)bytes;
    return page;
}

static void geometry_release(void *raw) {
    GeometryPage *page = raw;
    if (--page->refs > 0) return;
    if (page == geometry_open) geometry_open = NULL;
    geometry_stats.live_pages--;
    geometry_stats.live_bytes -= (int)page->bytes;
    free(page);
}

void mesh_placement_reset(void) {
    geometry_close();
    const MeshPlacementStats *s = &geometry_stats;
    if (s->blocks > 0) {
        debugf("MESH_HEAP,blocks=%d,bytes=%d,heap=%d,unpooled=%d,pages=%d,big=%d,past_hi=%d,past_max=%d,"
               "live_pages=%d,live=%d\n", s->blocks, s->block_bytes, s->heap_bytes, s->unpooled_bytes,
               s->pages, s->big, s->past_hi, s->past_max, s->live_pages, s->live_bytes);
    }
    (void)s;                            // debugf is compiled out in release
    int live_pages = geometry_stats.live_pages, live_bytes = geometry_stats.live_bytes;
    memset(&geometry_stats, 0, sizeof(geometry_stats));
    geometry_stats.live_pages = live_pages;
    geometry_stats.live_bytes = live_bytes;
    geometry_cursor = ENGINE_GEOMETRY_COLOUR_LO;
    geometry_fresh = true;
}

void mesh_placement_stats(MeshPlacementStats *out) {
    *out = geometry_stats;
    out->tail_bytes = geometry_open ? (int)(geometry_open->bytes - geometry_cursor) : 0;
    out->shrink = geometry_shrink;
}

// A block of `bytes` at its colour (above). *raw gets the page, which
// geometry_release() takes back.
static char *geometry_alloc(size_t bytes, void **raw) {
    uint32_t size = (uint32_t)((bytes + MESH_BLOCK_ALIGN - 1) & ~(size_t)(MESH_BLOCK_ALIGN - 1));
    uint32_t colour = ENGINE_GEOMETRY_COLOUR_LO;
    GeometryPage *page;
    if (size > GEOMETRY_WINDOW) {
        page = geometry_page(colour + size);
        uint32_t end = colour + size;
        geometry_stats.big++;
        if (end > ENGINE_GEOMETRY_COLOUR_HI) geometry_stats.past_hi += (int)(end - ENGINE_GEOMETRY_COLOUR_HI);
        if (end > ENGINE_GEOMETRY_COLOUR_MAX) geometry_stats.past_max += (int)(end - ENGINE_GEOMETRY_COLOUR_MAX);
    } else {
        if (geometry_cursor + size > ENGINE_GEOMETRY_COLOUR_HI) {
            geometry_close();
            geometry_cursor = ENGINE_GEOMETRY_COLOUR_LO;
        }
        colour = geometry_cursor;
        page = geometry_open;
        if (!page) {
            bool share = MESH_GEOMETRY_PAGES && !(MESH_GEOMETRY_FIRST_ALONE && geometry_fresh);
            page = share ? geometry_page(ENGINE_GEOMETRY_COLOUR_HI) : NULL;
            if (page) geometry_open = page;
            else page = geometry_page(colour + size);           // its own size
        }
        if (page) geometry_cursor += size;
    }
    geometry_fresh = false;
    *raw = page;
    if (!page) return NULL;
    page->refs++;
    geometry_stats.blocks++;
    geometry_stats.block_bytes += (int)size;
    geometry_stats.unpooled_bytes += (int)(colour + size);
    return (char *)page + colour;
}

// --- Vertex ranges (Phase 3 S3: the vertex cache) ---

// True when a group's triangles use exactly the vertices [lo, lo + n) with
// n <= MESH_GROUP_MAX_VERTS; *lo and *n get the range either way
static bool group_range_tight(const Mesh *mesh, const MeshFaceGroup *g, int *lo, int *n) {
    *lo = 0; *n = 0;
    if (g->index_count == 0) return true;
    const uint16_t *idx = &mesh->indices[g->index_start];
    int min = idx[0], max = idx[0];
    for (int i = 1; i < g->index_count; i++) {
        if (idx[i] < min) min = idx[i];
        if (idx[i] > max) max = idx[i];
    }
    *lo = min;
    *n = max - min + 1;
    if (*n > MESH_GROUP_MAX_VERTS) return false;
    uint32_t used = 0;                  // one bit per vertex of the range
    for (int i = 0; i < g->index_count; i++) used |= 1u << (idx[i] - min);
    return used == (*n == 32 ? 0xFFFFFFFFu : (1u << *n) - 1);
}

// --- Group split (Phase 3 S12c; docs/MESH_SYSTEM.md "Groups over 32 vertices") ---
//
// A group whose triangles use more than MESH_GROUP_MAX_VERTS vertices is cut
// into parts of at most that many, two ways, and the better cut is kept:
//  - the sequential cut (S3a's, the only one before S12c): the triangles in
//    order, a new part at the triangle that would take the part past the limit;
//  - growth: a part starts at the triangle whose corners have the fewest
//    triangles left (the edge of what remains) and takes, one at a time, the
//    triangle that adds the fewest new vertices, then whose corners already in
//    the part have the fewest triangles left (it finishes them, so they do not
//    end up on a seam), then the first in order; until no triangle fits.
// Growth wins only with fewer parts, or as many and fewer vertices, so no
// split is worse than before and a tie keeps the bytes of before; and if the
// winners take the mesh past MESH_MAX_VERTICES, every group where growth
// uses more vertices than the cut takes the cut. Integers only, ties by
// triangle order: tools/mesh_build.py does the same, step for step, and the
// host tests compare the two.

#define SPLIT_NONE 0xFF
_Static_assert(MESH_MAX_GROUPS < SPLIT_NONE, "part numbers are bytes, SPLIT_NONE excluded");
_Static_assert(MESH_GROUP_MAX_VERTS >= 3 && MESH_GROUP_MAX_VERTS <= 32,
               "a part holds a triangle; vertex ranges are checked as 32-bit masks");

// Scratch of growth, from the heap while the groups are rebuilt (1.5 KB)
typedef struct {
    uint16_t live[MESH_MAX_VERTICES];       // corners of the group's unplaced triangles at each vertex
    uint8_t  mark[MESH_MAX_VERTICES];       // the part the vertex was last added to
} SplitScratch;

// The sequential cut of a group's `tris` triangles: their parts into part[]
// (when given; parts past SPLIT_NONE - 1 share the last number, and such a
// mesh is over MESH_MAX_GROUPS anyway), the part count returned, the
// vertices of all parts in *verts
static int split_sequential(const uint16_t *idx, int tris, uint8_t *part, int *verts) {
    uint16_t held[MESH_GROUP_MAX_VERTS];
    int n = 0, parts = 0;
    *verts = 0;
    for (int t = 0; t < tris; t++) {
        const uint16_t *c = &idx[3 * t];
        int need = 0;
        for (int k = 0; k < 3; k++) {
            bool seen = false;
            for (int j = 0; j < n && !seen; j++) seen = held[j] == c[k];
            for (int j = 0; j < k && !seen; j++) seen = c[j] == c[k];
            need += !seen;
        }
        if (parts == 0 || n + need > MESH_GROUP_MAX_VERTS) {
            *verts += n;
            n = 0;
            parts++;
        }
        for (int k = 0; k < 3; k++) {
            bool seen = false;
            for (int j = 0; j < n && !seen; j++) seen = held[j] == c[k];
            if (!seen) held[n++] = c[k];
        }
        if (part) part[t] = (uint8_t)(parts - 1 < SPLIT_NONE - 1 ? parts - 1 : SPLIT_NONE - 1);
    }
    *verts += n;
    return parts;
}

// Growth (above): each triangle's part into part[]; returns the part count,
// or MESH_MAX_GROUPS + 1 when it needs more parts than a mesh may have (then
// it is not used)
static int split_grow(const uint16_t *idx, int tris, SplitScratch *s, uint8_t *part, int *verts) {
    *verts = 0;
    if (tris <= 0 || tris > MESH_MAX_INDICES / 3) return 0;     // (the builder never makes more)
    for (int i = 0; i < 3 * tris; i++) { s->live[idx[i]] = 0; s->mark[idx[i]] = SPLIT_NONE; }
    for (int i = 0; i < 3 * tris; i++) s->live[idx[i]]++;
    memset(part, SPLIT_NONE, (size_t)tris);
    int parts = 0, left = tris;
    while (left > 0) {
        if (parts == MESH_MAX_GROUPS) return MESH_MAX_GROUPS + 1;
        uint8_t p = (uint8_t)parts++;
        int t = -1;
        unsigned best = ~0u;
        for (int u = 0; u < tris; u++) {
            if (part[u] != SPLIT_NONE) continue;
            const uint16_t *c = &idx[3 * u];
            unsigned sum = (unsigned)s->live[c[0]] + s->live[c[1]] + s->live[c[2]];
            if (sum < best) { best = sum; t = u; }
        }
        int held = 0;
        while (t >= 0) {
            const uint16_t *c = &idx[3 * t];
            for (int k = 0; k < 3; k++) {
                if (s->mark[c[k]] != p) { s->mark[c[k]] = p; held++; }
                s->live[c[k]]--;
            }
            part[t] = p;
            left--;
            // The next triangle: fewest new vertices, then least live in the part, then first
            int bnew = 4;
            unsigned bscore = ~0u;
            t = -1;
            for (int u = 0; u < tris; u++) {
                if (part[u] != SPLIT_NONE) continue;
                const uint16_t *v = &idx[3 * u];
                int fresh = 0;
                unsigned score = 0;
                for (int k = 0; k < 3; k++) {
                    if (s->mark[v[k]] == p) score += s->live[v[k]];
                    else if ((k < 1 || v[k] != v[0]) && (k < 2 || v[k] != v[1])) fresh++;
                }
                if (held + fresh > MESH_GROUP_MAX_VERTS) continue;
                if (fresh < bnew || (fresh == bnew && score < bscore)) { bnew = fresh; bscore = score; t = u; }
            }
        }
        *verts += held;
    }
    return parts;
}

// One source group's two cuts (counts) and the one it takes
typedef struct {
    int cut_parts, cut_verts;       // the sequential cut (one part when the group fits)
    int grow_parts, grow_verts;     // growth (0 parts: not run)
    bool grow;                      // growth is used
} SplitPlan;

// Rebuilds the groups so each uses a tight range: each part's vertices are
// copied in the order its triangles first use them (a vertex several groups
// or parts share is duplicated, once per part), the indices rewritten. A
// group within the limit is one part; a larger one is split (above) into
// groups with its material, each part keeping its triangles in order.
// Returns false, leaving the mesh unchanged and *why saying why, when the
// result would exceed the mesh limits or memory ran out.
static bool rebuild_groups(Mesh *mesh, const char **why) {
    MeshVertex *nv = malloc(sizeof(MeshVertex) * MESH_MAX_VERTICES);
    uint16_t *ni = malloc(sizeof(uint16_t) * (size_t)(mesh->index_count ? mesh->index_count : 1));
    SplitScratch *scratch = NULL;               // allocated for the first group over the limit
    uint8_t part[MESH_MAX_INDICES / 3];         // each triangle's part (groups never share triangles)
    SplitPlan plan[MESH_MAX_GROUPS];
    MeshFaceGroup ng[MESH_MAX_GROUPS];
    int nvc = 0, nic = 0, ngc = 0;
    bool in_range = true;                       // growth's scratch is indexed by vertex
    for (int i = 0; i < mesh->index_count; i++) in_range &= mesh->indices[i] < mesh->vertex_count;
    bool ok = nv && ni && in_range;
    *why = !in_range ? "a triangle uses a vertex that was never added" :
           !ok ? "no memory to rebuild the groups" : NULL;

    // Pass 1: both cuts of every group over the limit, and the choice
    int total_verts = 0, scratch_failed = 0;
    for (int g = 0; ok && g < mesh->group_count; g++) {
        const MeshFaceGroup *src = &mesh->groups[g];
        const uint16_t *idx = &mesh->indices[src->index_start];
        int tris = src->index_count / 3;
        SplitPlan *pl = &plan[g];
        memset(pl, 0, sizeof(*pl));
        pl->cut_parts = split_sequential(idx, tris, NULL, &pl->cut_verts);
        if (pl->cut_parts > 1) {
            if (!scratch && !scratch_failed) scratch = malloc(sizeof(*scratch));
            if (scratch) {
                uint32_t t0 = TICKS_READ();
                pl->grow_parts = split_grow(idx, tris, scratch, &part[src->index_start / 3], &pl->grow_verts);
                uint32_t ticks = TICKS_READ() - t0;
#if defined(N64)
                debugf("MESH_SPLIT,group=%d,tris=%d,cut=%d/%d,grown=%d/%d,us=%lu\n", g, tris, pl->cut_parts,
                       pl->cut_verts, pl->grow_parts, pl->grow_verts, (unsigned long)TICKS_TO_US((uint64_t)ticks));
#endif
                (void)ticks;
                pl->grow = pl->grow_parts <= MESH_MAX_GROUPS &&
                           (pl->grow_parts < pl->cut_parts ||
                            (pl->grow_parts == pl->cut_parts && pl->grow_verts < pl->cut_verts));
            } else {
                scratch_failed = 1;
            }
        }
        total_verts += pl->grow ? pl->grow_verts : pl->cut_verts;
    }
    if (scratch_failed)
        debugf("mesh_finalize: no memory for the split's %u-byte scratch: groups over %d vertices are "
               "cut in triangle order\n", (unsigned)sizeof(SplitScratch), MESH_GROUP_MAX_VERTS);
    // Growth that saves parts may add vertices: past the mesh's limit, the cut
    if (total_verts > MESH_MAX_VERTICES)
        for (int g = 0; g < mesh->group_count; g++)
            if (plan[g].grow && plan[g].grow_verts > plan[g].cut_verts) plan[g].grow = false;

    // Pass 2: each group's parts (growth's are in part[] from pass 1)
    for (int g = 0; ok && g < mesh->group_count; g++) {
        const MeshFaceGroup *src = &mesh->groups[g];
        const uint16_t *idx = &mesh->indices[src->index_start];
        int tris = src->index_count / 3;
        const SplitPlan *pl = &plan[g];
        int parts = pl->grow ? pl->grow_parts : pl->cut_parts, verts;
        uint8_t *part_of = parts > 1 ? &part[src->index_start / 3] : NULL;    // NULL: one part, every triangle
        if (part_of && !pl->grow) split_sequential(idx, tris, part_of, &verts);
        for (int p = 0; ok && p < (parts > 0 ? parts : 1); p++) {
            if (ngc >= MESH_MAX_GROUPS) { ok = false; *why = "more face groups than MESH_MAX_GROUPS"; break; }
            MeshFaceGroup *out = &ng[ngc++];
            memset(out, 0, sizeof(*out));
            out->material_index = src->material_index;
            out->index_start = nic;
            out->vertex_start = nvc;
            int local_src[MESH_GROUP_MAX_VERTS];    // source vertex of each local vertex
            int mapped = 0;
            for (int t = 0; ok && t < tris; t++) {
                if (part_of && part_of[t] != p) continue;
                for (int k = 0; k < 3; k++) {
                    int v = idx[3 * t + k], local = -1;
                    for (int j = 0; j < mapped && local < 0; j++) if (local_src[j] == v) local = j;
                    if (local < 0) {
                        if (nvc >= MESH_MAX_VERTICES || mapped >= MESH_GROUP_MAX_VERTS) {
                            ok = false;
                            *why = "more vertices than MESH_MAX_VERTICES";
                            break;
                        }
                        local = mapped;
                        local_src[mapped++] = v;
                        nv[nvc++] = mesh->vertices[v];
                    }
                    ni[nic++] = (uint16_t)(out->vertex_start + local);
                }
                out->index_count += 3;
            }
            out->vertex_count = mapped;
        }
    }
    free(scratch);

    if (ok) {
        MeshVertex *verts = realloc(nv, sizeof(MeshVertex) * (size_t)(nvc ? nvc : 1));
        if (verts) nv = verts;
        free(mesh->vertices);
        free(mesh->indices);
        mesh->vertices = nv;
        mesh->indices = ni;
        mesh->vertex_count = mesh->vertex_capacity = nvc;
        mesh->index_capacity = mesh->index_count;
        memcpy(mesh->groups, ng, sizeof(MeshFaceGroup) * (size_t)ngc);
        mesh->group_count = ngc;
    } else {
        free(nv);
        free(ni);
    }
    return ok;
}

// Every group gets its vertex range; groups that are not tight are rebuilt.
// A mesh that cannot be arranged within the limits is not drawn.
static void arrange_groups(Mesh *mesh) {
    bool tight = true;
    for (int g = 0; g < mesh->group_count; g++) {
        MeshFaceGroup *grp = &mesh->groups[g];
        tight &= group_range_tight(mesh, grp, &grp->vertex_start, &grp->vertex_count);
    }
    if (tight) return;
    const char *why = NULL;
    bool ok = rebuild_groups(mesh, &why);
    assertf(ok, "mesh_finalize: %s (groups split to %d vertices; at most %d face groups, %d vertices)",
            why ? why : "?", MESH_GROUP_MAX_VERTS, MESH_MAX_GROUPS, MESH_MAX_VERTICES);
    (void)why;                          // assertf is compiled out in release
    if (!ok) mesh->group_count = 0;
}

// --- Finalize ---

void mesh_finalize(Mesh *mesh) {
    if (mesh->finalized) return;
    arrange_groups(mesh);
    mesh_compute_bounds(mesh);

    // One allocation at a chosen D-cache colour (above), so everything
    // drawing reads has a fixed colour (D26): the draw header, the face groups
    // and materials (read per group), the materials' effect records (Phase 3
    // S11b: read at a bind, none in most meshes), then the vertices (16-byte
    // aligned: a 32-byte vertex spans exactly two lines) and the indices. The
    // per-group data comes first, so a block too big for the window keeps it
    // at the window's start. The build arrays (grown by doubling) are freed.
    size_t vbytes = sizeof(MeshVertex) * (size_t)mesh->vertex_count;
    size_t ibytes = sizeof(uint16_t) * (size_t)mesh->index_count;
    MaterialFx *fx_build = mesh->fx;
    mesh->fx = NULL;
    if (vbytes + ibytes > 0) {
        size_t gbytes = sizeof(MeshFaceGroup) * (size_t)mesh->group_count;
        size_t mbytes = sizeof(Material) * (size_t)mesh->material_count;
        int fx_count = 0;
        for (int i = 0; i < mesh->material_count; i++) fx_count += (mesh->fx_mask >> i) & 1;
        size_t fbytes = fx_build ? sizeof(MaterialFx) * (size_t)fx_count : 0;
        size_t voff = (sizeof(MeshDraw) + gbytes + mbytes + fbytes + MESH_BLOCK_ALIGN - 1) &
                      ~(size_t)(MESH_BLOCK_ALIGN - 1);
        size_t ioff = voff + vbytes;
        void *raw;
        char *data = geometry_alloc(ioff + ibytes, &raw);
        assertf(data, "mesh_finalize: out of memory (%u bytes)", (unsigned)(ioff + ibytes));
        if (data) {     // out of memory: keep the (valid) build arrays; not drawn
            MeshDraw *d = (MeshDraw *)data;
            MeshFaceGroup *groups = (MeshFaceGroup *)(d + 1);
            Material *materials = (Material *)((char *)groups + gbytes);
            if (gbytes) memcpy(groups, mesh->groups, gbytes);
            if (mbytes) memcpy(materials, mesh->materials, mbytes);
            if (fbytes) {
                material_fx_records_changed();  // a new record may sit where a freed one was
                // Each effect's record after the materials; its material's
                // drawn copy names it (Material.texture_slot, material_fx.h)
                MaterialFx *rec = (MaterialFx *)((char *)materials + mbytes);
                mesh->fx = rec;
                for (int i = 0; i < mesh->material_count; i++) {
                    if (!((mesh->fx_mask >> i) & 1)) continue;
                    *rec = fx_build[i];
                    if (materials[i].flags & MATERIAL_FX) materials[i].texture_slot = material_fx_handle(rec);
                    rec++;
                }
            }
            if (vbytes) memcpy(data + voff, mesh->vertices, vbytes);
            if (ibytes) memcpy(data + ioff, mesh->indices, ibytes);
            free(mesh->vertices);
            free(mesh->indices);
            mesh->block = raw;
            mesh->vertices = vbytes ? (MeshVertex *)(data + voff) : NULL;
            mesh->indices = ibytes ? (uint16_t *)(data + ioff) : NULL;
            mesh->vertex_capacity = mesh->vertex_count;
            mesh->index_capacity = mesh->index_count;
            *d = (MeshDraw){
                .vertices = mesh->vertices, .indices = mesh->indices,
                .groups = groups, .materials = materials,
                .vertex_count = mesh->vertex_count, .group_count = mesh->group_count,
                .backface_cull = mesh->backface_cull,
                .bound_center = mesh->bound_center, .bound_radius = mesh->bound_radius,
            };
            mesh->draw = d;
        }
    }
    free(fx_build);
    if (!mesh->fx) {
        // Nothing drawn (no geometry, or no memory for the block): the
        // materials keep no effects
        mesh->fx_mask = 0;
        for (int i = 0; i < mesh->material_count; i++) mesh->materials[i].flags &= (uint8_t)~MATERIAL_FX;
    }
    mesh->finalized = true;
    mesh->translucent = any_translucent(mesh);
}

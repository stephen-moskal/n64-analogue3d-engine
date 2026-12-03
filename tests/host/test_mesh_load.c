#include "test.h"
#include "render/mesh_load.h"
#include "render/mesh_defs.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Runtime meshes (Phase 3 S4): MSH1 files built by tools/mesh_build.py from
// JSON (the Makefile builds them into build/mesh/ before the tests run) and
// loaded with mesh_load() / mesh_parse(). The four built-in shapes are built
// from the committed assets/meshes/*.json, which test_mesh_dump_shapes()
// regenerates from mesh_defs.c into build/mesh_dump/ (docs/MESH_SYSTEM.md).
// File offsets below follow the MSH1 table in docs/MESH_SYSTEM.md.

#define MESH_DIR    "build/mesh/"
#define DUMP_DIR    "build/mesh_dump/"
#define ASSET_DIR   "../../assets/meshes/"

static const char *const shape_names[4] = {"pillar", "platform", "pyramid", "sphere"};
static const char *const shape_materials[4] = {"stone", "wood", "sand", "red"};

static const Mesh *shape(int i) {
    switch (i) {
    case 0: return mesh_defs_get_pillar();
    case 1: return mesh_defs_get_platform();
    case 2: return mesh_defs_get_pyramid();
    default: return mesh_defs_get_sphere();
    }
}

// The whole file in a fresh buffer with one spare byte (for a trailing-byte test)
static uint8_t *read_file(const char *path, size_t *size) {
    *size = 0;
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    static uint8_t buf[32768];
    size_t n = fread(buf, 1, sizeof(buf), f);
    fclose(f);
    uint8_t *copy = malloc(n + 1);
    if (copy) { memcpy(copy, buf, n); copy[n] = 0; *size = n; }
    return copy;
}

// --- Bitwise comparison with a C-built mesh ---

static bool same_groups(const MeshFaceGroup *a, const MeshFaceGroup *b, int n) {
    bool same = true;
    for (int g = 0; g < n; g++) {
        same &= a[g].material_index == b[g].material_index && a[g].index_start == b[g].index_start &&
                a[g].index_count == b[g].index_count && a[g].vertex_start == b[g].vertex_start &&
                a[g].vertex_count == b[g].vertex_count && a[g].planar == b[g].planar &&
                memcmp(a[g].center, b[g].center, sizeof(a[g].center)) == 0 &&
                memcmp(a[g].normal, b[g].normal, sizeof(a[g].normal)) == 0;
    }
    return same;
}

static bool same_materials(const Material *a, const Material *b, int n) {
    bool same = true;
    for (int m = 0; m < n; m++) {
        same &= a[m].type == b[m].type && a[m].texture_slot == b[m].texture_slot &&
                memcmp(a[m].base_color, b[m].base_color, 3) == 0 && a[m].alpha_cutout == b[m].alpha_cutout &&
                a[m].shading == b[m].shading && a[m].transparency == b[m].transparency &&
                a[m].flags == b[m].flags;
    }
    return same;
}

static void check_same_mesh(const Mesh *a, const Mesh *b) {
    CHECK(a->finalized && b->finalized && a->draw != NULL && b->draw != NULL);
    CHECK(a->vertex_count == b->vertex_count && a->index_count == b->index_count);
    CHECK(a->group_count == b->group_count && a->material_count == b->material_count);
    if (!a->draw || !b->draw || a->vertex_count != b->vertex_count || a->index_count != b->index_count ||
        a->group_count != b->group_count || a->material_count != b->material_count) return;
    CHECK(memcmp(a->vertices, b->vertices, sizeof(MeshVertex) * a->vertex_count) == 0);
    CHECK(memcmp(a->indices, b->indices, sizeof(uint16_t) * a->index_count) == 0);
    CHECK(same_groups(a->groups, b->groups, a->group_count));
    CHECK(same_materials(a->materials, b->materials, a->material_count));
    CHECK(memcmp(&a->bound_center, &b->bound_center, sizeof(vec3_t)) == 0 &&
          memcmp(&a->bound_radius, &b->bound_radius, sizeof(float)) == 0);
    CHECK(a->backface_cull == b->backface_cull && a->translucent == b->translucent);
    // ... and what drawing reads: the draw header and its copies
    const MeshDraw *da = a->draw, *db = b->draw;
    CHECK(da->vertex_count == db->vertex_count && da->group_count == db->group_count &&
          da->backface_cull == db->backface_cull &&
          memcmp(&da->bound_center, &db->bound_center, sizeof(vec3_t)) == 0 &&
          memcmp(&da->bound_radius, &db->bound_radius, sizeof(float)) == 0);
    CHECK(same_groups(da->groups, db->groups, da->group_count) &&
          same_materials(da->materials, db->materials, a->material_count));
}

// What a failed load leaves: nothing held, finalized, no draw header (so
// mesh_draw() returns at once and mesh_cleanup() frees nothing)
static bool mesh_is_empty(const Mesh *m) {
    return m->draw == NULL && m->block == NULL && m->vertices == NULL && m->indices == NULL &&
           m->vertex_count == 0 && m->index_count == 0 && m->group_count == 0 &&
           m->material_count == 0 && m->finalized;
}

// --- The built-in shapes: JSON dump, and the round trip through the tool ---

static void put_float(FILE *f, float x) {
    if (x == 0.0f && signbit(x)) fputs("-0.0", f);       // "-0" would read back as the integer 0
    else fprintf(f, "%.9g", (double)x);                   // 9 digits: every float reads back exactly
}

// The source format of docs/MESH_SYSTEM.md, one vertex per line
static bool dump_json(const Mesh *m, const char *name, const char *material, const char *builder,
                      const char *path) {
    FILE *f = fopen(path, "w");
    if (!f) return false;
    fprintf(f, "{\n  \"format\": \"n64mesh\",\n  \"version\": 1,\n  \"name\": \"%s\",\n", name);
    fprintf(f, "  \"source\": {\"builder\": \"%s\", "
               "\"exporter\": \"tests/host/test_mesh_load.c\"},\n", builder);
    fprintf(f, "  \"materials\": [\n");
    for (int i = 0; i < m->material_count; i++) {
        const Material *mat = &m->materials[i];
        // "alpha" and "decal" (Phase 3 S8) only when set, as the exporter writes them
        char extra[48] = "";
        if (mat->transparency) snprintf(extra, sizeof(extra), "\"alpha\": %d, ", material_opacity(mat));
        if (mat->flags & MATERIAL_DECAL) strcat(extra, "\"decal\": true, ");
        fprintf(f, "    {\"name\": \"%s\", \"type\": \"flat\", \"base_color\": [%d, %d, %d], %s"
                   "\"shading\": \"%s\", \"alpha_cutout\": %s, \"backface_cull\": %s}%s\n",
                material, mat->base_color[0], mat->base_color[1], mat->base_color[2], extra,
                mat->shading == MATERIAL_SHADE_SMOOTH ? "smooth" : "flat",
                mat->alpha_cutout ? "true" : "false", m->backface_cull ? "true" : "false",
                i + 1 < m->material_count ? "," : "");
    }
    fprintf(f, "  ],\n  \"groups\": [\n");
    for (int g = 0; g < m->group_count; g++) {
        const MeshFaceGroup *grp = &m->groups[g];
        fprintf(f, "    {\"material\": %d,\n     \"vertices\": [\n", grp->material_index);
        for (int v = 0; v < grp->vertex_count; v++) {
            const MeshVertex *mv = &m->vertices[grp->vertex_start + v];
            const float val[8] = {mv->position[0], mv->position[1], mv->position[2],
                                  mv->normal[0], mv->normal[1], mv->normal[2], mv->uv[0], mv->uv[1]};
            fputs("      [", f);
            for (int k = 0; k < 8; k++) {
                if (k) fputs(", ", f);
                put_float(f, val[k]);
            }
            fprintf(f, "]%s\n", v + 1 < grp->vertex_count ? "," : "");
        }
        fprintf(f, "     ],\n     \"triangles\": [");
        for (int i = 0; i < grp->index_count; i += 3) {
            const uint16_t *t = &m->indices[grp->index_start + i];
            fprintf(f, "%s[%d, %d, %d]", i ? ", " : "", t[0] - grp->vertex_start,
                    t[1] - grp->vertex_start, t[2] - grp->vertex_start);
        }
        fprintf(f, "]}%s\n", g + 1 < m->group_count ? "," : "");
    }
    fprintf(f, "  ]\n}\n");
    return fclose(f) == 0;
}

// Writes build/mesh_dump/<shape>.json from mesh_defs.c and checks that the
// committed assets/meshes/<shape>.json is that text: those files are
// generated, so a changed shape is copied over, never edited by hand
static void test_mesh_dump_shapes(void) {
    mesh_defs_init();
    for (int i = 0; i < 4; i++) {
        const Mesh *m = shape(i);
        bool flat = true;
        for (int k = 0; k < m->material_count; k++) flat &= m->materials[k].type == MATERIAL_FLAT_COLOR;
        CHECK(flat);                                    // the dump writes flat materials only
        char dump[64], asset[64];
        snprintf(dump, sizeof(dump), DUMP_DIR "%s.json", shape_names[i]);
        snprintf(asset, sizeof(asset), ASSET_DIR "%s.json", shape_names[i]);
        CHECK(dump_json(m, shape_names[i], shape_materials[i], "src/render/mesh_defs.c", dump));
        size_t na, nb;
        uint8_t *a = read_file(dump, &na), *b = read_file(asset, &nb);
        bool same = a && b && na == nb && memcmp(a, b, na) == 0;
        if (!same) {
            printf("  %s is not what mesh_defs.c builds: cp tests/host/%s assets/meshes/\n",
                   asset + strlen("../../"), dump);
        }
        CHECK(same);
        free(a);
        free(b);
    }
    mesh_defs_cleanup();
}

// Opacity and the decal flag through the whole round trip (Phase 3 S8): a
// mesh built in C (an opaque quad, a decal quad on it, a smooth translucent
// quad above) is dumped as JSON; the committed data/test_mesh_glass.json must
// be that text, and the tool's build of it must load bitwise equal to the C
// mesh, transparency, flags and translucency included
static void build_glass(Mesh *m) {
    mesh_init(m);
    const Material mats[3] = {
        MATERIAL_FLAT(80, 60, 40),
        MATERIAL_FLAT(200, 30, 30, .flags = MATERIAL_DECAL),
        MATERIAL_FLAT(100, 180, 255, .shading = MATERIAL_SHADE_SMOOTH, .transparency = MATERIAL_TRANSPARENCY(96)),
    };
    static const float y[3] = {0.0f, 0.0f, 1.0f}, inset[3] = {0.0f, 0.25f, 0.0f};
    for (int g = 0; g < 3; g++) {
        int mat = mesh_add_material(m, mats[g]);
        mesh_begin_group(m, mat);
        int base = m->vertex_count;
        const float lo = inset[g], hi = 1.0f - inset[g];
        const float quad[4][2] = {{lo, lo}, {lo, hi}, {hi, hi}, {hi, lo}};
        for (int v = 0; v < 4; v++) {
            mesh_add_vertex(m, (MeshVertex){.position = {quad[v][0], y[g], quad[v][1]}, .normal = {0, 1, 0}});
        }
        mesh_add_triangle(m, (uint16_t)base, (uint16_t)(base + 1), (uint16_t)(base + 2));
        mesh_add_triangle(m, (uint16_t)base, (uint16_t)(base + 2), (uint16_t)(base + 3));
        mesh_end_group(m);
    }
    mesh_finalize(m);
}

static void test_mesh_dump_glass(void) {
    Mesh ref;
    build_glass(&ref);
    CHECK(mesh_is_translucent(&ref) && ref.materials[1].flags == MATERIAL_DECAL);
    CHECK(dump_json(&ref, "test_mesh_glass", "glass", "tests/host/test_mesh_load.c build_glass()",
                    DUMP_DIR "test_mesh_glass.json"));
    size_t na, nb;
    uint8_t *a = read_file(DUMP_DIR "test_mesh_glass.json", &na), *b = read_file("data/test_mesh_glass.json", &nb);
    bool same = a && b && na == nb && memcmp(a, b, na) == 0;
    if (!same) printf("  data/test_mesh_glass.json is not the dump: cp tests/host/%stest_mesh_glass.json "
                      "tests/host/data/\n", DUMP_DIR);
    CHECK(same);
    free(a);
    free(b);
    Mesh m;
    MeshLoadStatus st = mesh_load(&m, MESH_DIR "test_mesh_glass.mesh", NULL, NULL);
    CHECK(st == MESH_LOAD_OK);
    if (st == MESH_LOAD_OK) check_same_mesh(&m, &ref);
    mesh_cleanup(&m);
    mesh_cleanup(&ref);
}

// <shape>.mesh, built by the tool from <shape>.json, loads bitwise equal to
// the C shape: vertices, indices, groups, materials, bounds, draw header
static void test_mesh_load_shapes(void) {
    mesh_defs_init();
    for (int i = 0; i < 4; i++) {
        char path[64];
        snprintf(path, sizeof(path), MESH_DIR "%s.mesh", shape_names[i]);
        Mesh m;
        MeshLoadStatus st = mesh_load(&m, path, NULL, NULL);
        CHECK(st == MESH_LOAD_OK);
        if (st != MESH_LOAD_OK) printf("  %s: %s\n", path, mesh_load_status_name(st));
        else check_same_mesh(&m, shape(i));
        mesh_cleanup(&m);
        CHECK(m.block == NULL && m.draw == NULL);
    }
    mesh_defs_cleanup();
}

// --- Textures ---

typedef struct {
    int calls;
    char name[4][32];
    int w[4], h[4];
} ResolveLog;

// Resolves only "test_tex_wide", to slot 9
static int resolve_wide(const char *name, int w, int h, void *ctx) {
    ResolveLog *log = ctx;
    if (log->calls < 4) {
        snprintf(log->name[log->calls], sizeof(log->name[0]), "%s", name);
        log->w[log->calls] = w;
        log->h[log->calls] = h;
    }
    log->calls++;
    return strcmp(name, "test_tex_wide") == 0 ? 9 : -1;
}

// data/test_mesh_textured.json: a quad with a 16x8 texture (cut-out), a flat
// quad, a triangle with an 8x8 texture (cut-out)
static void test_mesh_load_textures(void) {
    Mesh m;
    ResolveLog log = {0};
    CHECK(mesh_load(&m, MESH_DIR "test_mesh_textured.mesh", resolve_wide, &log) == MESH_LOAD_OK);
    CHECK(log.calls == 2);                              // once per textured material, in order
    CHECK(strcmp(log.name[0], "test_tex_wide") == 0 && log.w[0] == 16 && log.h[0] == 8);
    CHECK(strcmp(log.name[1], "test_tex_small") == 0 && log.w[1] == 8 && log.h[1] == 8);
    CHECK(m.material_count == 3 && m.group_count == 3 && m.vertex_count == 11 && m.index_count == 15);
    const Material *mt = m.materials;
    CHECK(mt[0].type == MATERIAL_TEXTURED && mt[0].texture_slot == 9 && mt[0].alpha_cutout &&
          mt[0].base_color[0] == 255 && mt[0].base_color[1] == 200 && mt[0].base_color[2] == 100);
    // Shading as the file says (Phase 3 S5): the first material is smooth
    CHECK(mt[0].shading == MATERIAL_SHADE_SMOOTH && mt[1].shading == MATERIAL_SHADE_FLAT &&
          mt[2].shading == MATERIAL_SHADE_FLAT);
    CHECK(mt[1].type == MATERIAL_FLAT_COLOR && mt[1].texture_slot == -1 && !mt[1].alpha_cutout &&
          mt[1].base_color[0] == 10 && mt[1].base_color[1] == 20 && mt[1].base_color[2] == 30);
    // Unresolved: flat in its base colour, and no cut-out without a texture
    CHECK(mt[2].type == MATERIAL_FLAT_COLOR && mt[2].texture_slot == -1 && !mt[2].alpha_cutout &&
          mt[2].base_color[0] == 40 && mt[2].base_color[1] == 50 && mt[2].base_color[2] == 60);
    CHECK(m.draw && same_materials(m.draw->materials, m.materials, 3));
    CHECK(m.vertices[2].uv[0] == 16.0f && m.vertices[2].uv[1] == 8.0f);   // texels, as written
    CHECK(m.groups[2].material_index == 2 && m.groups[2].index_count == 3 && m.groups[2].planar);
    CHECK(m.backface_cull);
    // A file without opacities (as every file written before Phase 3 S8): opaque
    CHECK(mt[0].transparency == 0 && mt[1].transparency == 0 && mt[2].transparency == 0);
    CHECK(mt[0].flags == 0 && mt[1].flags == 0 && !mesh_is_translucent(&m));
    mesh_cleanup(&m);

    // No resolver: every material flat
    CHECK(mesh_load(&m, MESH_DIR "test_mesh_textured.mesh", NULL, NULL) == MESH_LOAD_OK);
    bool flat = m.material_count == 3;
    for (int i = 0; i < m.material_count; i++) {
        flat &= m.materials[i].type == MATERIAL_FLAT_COLOR && m.materials[i].texture_slot == -1;
    }
    CHECK(flat);
    mesh_cleanup(&m);
}

// --- Opacity and decals (Phase 3 S8) ---

// data/test_mesh_alpha.json: an opaque quad, a decal quad on it, a smooth
// textured triangle of alpha 96 with a cut-out
static void test_mesh_load_alpha(void) {
    Mesh m;
    ResolveLog log = {0};
    CHECK(mesh_load(&m, MESH_DIR "test_mesh_alpha.mesh", resolve_wide, &log) == MESH_LOAD_OK);
    CHECK(m.material_count == 3 && m.group_count == 3);
    const Material *mt = m.materials;
    CHECK(mt[0].transparency == 0 && mt[0].flags == 0 && material_opacity(&mt[0]) == 255);
    CHECK(mt[1].transparency == 0 && mt[1].flags == MATERIAL_DECAL);
    // Unresolved texture: flat and without its cut-out, but still translucent
    CHECK(mt[2].transparency == 255 - 96 && material_opacity(&mt[2]) == 96 && mt[2].flags == 0);
    CHECK(mt[2].type == MATERIAL_FLAT_COLOR && mt[2].shading == MATERIAL_SHADE_SMOOTH && !mt[2].alpha_cutout);
    CHECK(m.draw && same_materials(m.draw->materials, m.materials, 3));
    // One translucent group makes the whole mesh a translucent object
    CHECK(mesh_is_translucent(&m));
    // mesh_set_material() keeps the draw header's flag in step, both ways
    Material glass = mt[2];
    glass.transparency = 0;
    mesh_set_material(&m, 2, glass);
    CHECK(!mesh_is_translucent(&m) && m.draw->materials[2].transparency == 0);
    glass.transparency = MATERIAL_TRANSPARENCY(1);
    mesh_set_material(&m, 2, glass);
    CHECK(mesh_is_translucent(&m) && m.draw->materials[2].transparency == 254);
    mesh_cleanup(&m);
    CHECK(!mesh_is_translucent(&m) && !mesh_is_translucent(NULL));

    // A translucent material that no group with triangles uses does not count
    Mesh c;
    mesh_init(&c);
    mesh_add_material(&c, (Material){.type = MATERIAL_FLAT_COLOR, .texture_slot = -1});
    mesh_add_material(&c, (Material){.type = MATERIAL_FLAT_COLOR, .texture_slot = -1,
                                     .transparency = MATERIAL_TRANSPARENCY(128)});
    mesh_begin_group(&c, 0);
    for (int k = 0; k < 3; k++) {
        mesh_add_vertex(&c, (MeshVertex){.position = {(float)(k == 1), 0, (float)(k == 2)}, .normal = {0, 1, 0}});
    }
    mesh_add_triangle(&c, 0, 2, 1);
    mesh_end_group(&c);
    mesh_begin_group(&c, 1);                            // empty
    mesh_end_group(&c);
    mesh_finalize(&c);
    CHECK(c.draw && !c.translucent && !mesh_is_translucent(&c));
    mesh_cleanup(&c);
}

// --- Group split ---

// data/test_mesh_fan.json: one group of 41 vertices (a centre and 40 points
// on a square's edge), then a quad whose 4 vertices are listed in the reverse
// of the order its triangles first use them. The tool splits the fan as
// mesh_finalize() splits the same mesh built in C, and like it rebuilds the
// quad too (its vertices in first-use order), so both are the same bit for bit.
static void test_mesh_load_split(void) {
    Mesh ref;
    mesh_init(&ref);
    int mat = mesh_add_material(&ref, (Material){.type = MATERIAL_FLAT_COLOR, .texture_slot = -1,
                                                 .base_color = {90, 180, 90}});
    mesh_begin_group(&ref, mat);
    mesh_add_vertex(&ref, (MeshVertex){.position = {0, 0, 0}, .normal = {0, 1, 0}});
    for (int side = 0; side < 4; side++) {
        for (int k = 0; k < 10; k++) {
            float x = 0, z = 0;
            switch (side) {
            case 0: x = 5; z = -5 + k; break;
            case 1: x = 5 - k; z = 5; break;
            case 2: x = -5; z = 5 - k; break;
            default: x = -5 + k; z = -5; break;
            }
            mesh_add_vertex(&ref, (MeshVertex){.position = {x, 0, z}, .normal = {0, 1, 0}});
        }
    }
    for (int i = 0; i < 40; i++) mesh_add_triangle(&ref, 0, (uint16_t)(1 + (i + 1) % 40), (uint16_t)(1 + i));
    mesh_end_group(&ref);
    static const float quad[4][3] = {{1, 1, 0}, {1, 1, 1}, {0, 1, 1}, {0, 1, 0}};
    mesh_begin_group(&ref, mat);
    for (int k = 0; k < 4; k++) {
        mesh_add_vertex(&ref, (MeshVertex){.position = {quad[k][0], quad[k][1], quad[k][2]}, .normal = {0, 1, 0}});
    }
    mesh_add_triangle(&ref, 41 + 3, 41 + 2, 41 + 1);
    mesh_add_triangle(&ref, 41 + 3, 41 + 1, 41 + 0);
    mesh_end_group(&ref);
    mesh_finalize(&ref);
    CHECK(ref.group_count == 3);

    Mesh m;
    CHECK(mesh_load(&m, MESH_DIR "test_mesh_fan.mesh", NULL, NULL) == MESH_LOAD_OK);
    CHECK(m.group_count == 3 && m.groups[0].vertex_count == MESH_GROUP_MAX_VERTS);
    CHECK(m.groups[0].index_count == 90 && m.groups[1].index_count == 30 && m.groups[2].index_count == 6 &&
          m.vertex_count == 48);
    // The quad was reordered (its last listed vertex is used first), in C as in the file
    CHECK(m.groups[2].vertex_start == 44 && m.vertices[44].position[0] == 0.0f &&
          m.vertices[44].position[2] == 0.0f && m.indices[120] == 44);
    check_same_mesh(&m, &ref);
    mesh_cleanup(&m);
    mesh_cleanup(&ref);
}

// --- Corrupt files ---

static uint16_t rd16(const uint8_t *p) { return (uint16_t)((p[0] << 8) | p[1]); }
static uint32_t rd32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}
static void wr16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void wr32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}

// CRC-32 as zlib computes it, a bit at a time (independent of the loader's)
static uint32_t crc32_bits(const uint8_t *p, size_t n) {
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) {
        c ^= p[i];
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

// A corruption that the CRC would catch first gets a fresh checksum, so the
// check behind it is the one tested
static void fix_crc(uint8_t *d, size_t n) { wr32(d + 20, crc32_bits(d + 24, n - 24)); }

// Section offsets of an MSH1 file, from its header
typedef struct {
    int materials, groups, vertices, indices;
    size_t mat_off, group_off, vert_off, index_off, pad_off, string_off, end;
    uint32_t string_bytes;
} Layout;

static Layout layout_of(const uint8_t *d) {
    Layout l;
    l.materials = rd16(d + 8);
    l.groups = rd16(d + 10);
    l.vertices = rd16(d + 12);
    l.indices = rd16(d + 14);
    l.string_bytes = rd32(d + 16);
    l.mat_off = 24;
    l.group_off = l.mat_off + 12 * (size_t)l.materials;
    l.vert_off = l.group_off + 12 * (size_t)l.groups;
    l.index_off = l.vert_off + 32 * (size_t)l.vertices;
    l.pad_off = l.index_off + 2 * (size_t)l.indices;
    l.string_off = (l.pad_off + 3) & ~(size_t)3;
    l.end = l.string_off + l.string_bytes;
    return l;
}

static int resolver_calls;
static int resolve_count(const char *name, int w, int h, void *ctx) {
    (void)name; (void)w; (void)h; (void)ctx;
    resolver_calls++;
    return 1;
}

// mesh_parse() must refuse the file with `want` and leave the mesh empty,
// whatever the Mesh held before (it needs no mesh_init())
static void expect_rejected(const uint8_t *d, size_t n, MeshLoadStatus want, const char *what) {
    Mesh m;
    memset(&m, 0xA5, sizeof(m));
    MeshLoadStatus st = mesh_parse(&m, d, n, resolve_count, NULL);
    if (st != want) {
        printf("  %s: %s, expected %s\n", what, mesh_load_status_name(st), mesh_load_status_name(want));
    }
    CHECK(st == want);
    CHECK(mesh_is_empty(&m));
    mesh_cleanup(&m);                                    // again: nothing to free
    CHECK(m.block == NULL && m.vertices == NULL);
}

// Applies one corruption to a fresh copy of the file, then expects `want`
typedef void (*Corrupt)(uint8_t *d, const Layout *l);

static void c_magic(uint8_t *d, const Layout *l) { (void)l; d[0] = 'X'; }
static void c_version(uint8_t *d, const Layout *l) { (void)l; wr16(d + 4, 2); }
static void c_header_flags(uint8_t *d, const Layout *l) { (void)l; d[7] |= 0x80; }
static void c_crc_field(uint8_t *d, const Layout *l) { (void)l; d[23] ^= 0x01; }
static void c_body_bit(uint8_t *d, const Layout *l) { d[l->vert_off + 5] ^= 0x10; }
static void c_too_many_materials(uint8_t *d, const Layout *l) { (void)l; wr16(d + 8, MESH_MAX_MATERIALS + 1); }
static void c_too_many_groups(uint8_t *d, const Layout *l) { (void)l; wr16(d + 10, MESH_MAX_GROUPS + 1); }
static void c_too_many_vertices(uint8_t *d, const Layout *l) { (void)l; wr16(d + 12, MESH_MAX_VERTICES + 1); }
static void c_too_many_indices(uint8_t *d, const Layout *l) { (void)l; wr16(d + 14, MESH_MAX_INDICES + 3); }
static void c_no_triangles(uint8_t *d, const Layout *l) { (void)l; wr16(d + 14, 0); }
static void c_partial_triangle(uint8_t *d, const Layout *l) { (void)l; wr16(d + 14, rd16(d + 14) - 1); }
static void c_group_too_big(uint8_t *d, const Layout *l) {
    d[l->group_off + 1] = MESH_GROUP_MAX_VERTS + 1; fix_crc(d, l->end);
}
static void c_index_in_other_group(uint8_t *d, const Layout *l) {
    wr16(d + l->index_off, 4); fix_crc(d, l->end);       // group 0 holds vertices 0..3
}
static void c_index_past_end(uint8_t *d, const Layout *l) {
    wr16(d + l->index_off + 2 * (l->indices - 1), 0xFFFF); fix_crc(d, l->end);
}
static void c_unused_vertex(uint8_t *d, const Layout *l) {
    wr16(d + l->index_off + 2, 0); wr16(d + l->index_off + 4, 2);   // [0 1 2] -> [0 0 2]
    wr16(d + l->index_off + 6, 0); wr16(d + l->index_off + 8, 2); wr16(d + l->index_off + 10, 0);
    fix_crc(d, l->end);
}
static void c_group_material(uint8_t *d, const Layout *l) {
    d[l->group_off] = (uint8_t)l->materials; fix_crc(d, l->end);
}
static void c_group_gap(uint8_t *d, const Layout *l) {
    wr16(d + l->group_off + 12 + 2, rd16(d + l->group_off + 12 + 2) + 1); fix_crc(d, l->end);
}
static void c_group_reserved(uint8_t *d, const Layout *l) { d[l->group_off + 11] = 1; fix_crc(d, l->end); }
// Byte 10 is the transparency since Phase 3 S8; byte 11 stays reserved
static void c_material_reserved(uint8_t *d, const Layout *l) { d[l->mat_off + 11] = 1; fix_crc(d, l->end); }
static void c_material_flags(uint8_t *d, const Layout *l) { d[l->mat_off + 2] |= 0x80; fix_crc(d, l->end); }
static void c_material_flag_bit3(uint8_t *d, const Layout *l) { d[l->mat_off + 2] |= 0x08; fix_crc(d, l->end); }
static void c_material_type(uint8_t *d, const Layout *l) { d[l->mat_off] = 7; fix_crc(d, l->end); }
static void c_material_shading(uint8_t *d, const Layout *l) { d[l->mat_off + 1] = 2; fix_crc(d, l->end); }
static void c_flat_with_texture(uint8_t *d, const Layout *l) {
    d[l->mat_off + 12 + 8] = 7; fix_crc(d, l->end);      // material 1 is flat: no texture size
}
static void c_string_outside(uint8_t *d, const Layout *l) {
    wr16(d + l->mat_off + 6, (uint16_t)l->string_bytes); fix_crc(d, l->end);
}
static void c_string_empty(uint8_t *d, const Layout *l) {
    wr16(d + l->mat_off + 6, (uint16_t)(l->string_bytes - 1)); fix_crc(d, l->end);   // the final NUL
}
static void c_string_unterminated(uint8_t *d, const Layout *l) { d[l->end - 1] = 'x'; fix_crc(d, l->end); }
static void c_index_padding(uint8_t *d, const Layout *l) { d[l->pad_off + 1] = 1; fix_crc(d, l->end); }
static void c_vertex_nan(uint8_t *d, const Layout *l) { wr32(d + l->vert_off + 4, 0x7FC00000u); fix_crc(d, l->end); }
static void c_vertex_inf(uint8_t *d, const Layout *l) { wr32(d + l->vert_off + 28, 0xFF800000u); fix_crc(d, l->end); }
// The VR4300 traps on a denormal operand: refused, as positive or negative
static void c_vertex_denormal(uint8_t *d, const Layout *l) { wr32(d + l->vert_off, 0x00000001u); fix_crc(d, l->end); }
static void c_normal_denormal(uint8_t *d, const Layout *l) { wr32(d + l->vert_off + 12, 0x80400000u); fix_crc(d, l->end); }

// Writes one vertex value (field 0..7: x y z, nx ny nz, s t) with a fresh checksum
static void put_value(uint8_t *d, const Layout *l, int vertex, int field, float x) {
    uint32_t u;
    memcpy(&u, &x, sizeof(u));
    wr32(d + l->vert_off + 32 * (size_t)vertex + 4 * (size_t)field, u);
    fix_crc(d, l->end);
}
// The first float past each bound (1e6 positions, 2 normals, 32768 texels)
static void c_position_far(uint8_t *d, const Layout *l) { put_value(d, l, 1, 2, nextafterf(1e6f, INFINITY)); }
static void c_position_far_neg(uint8_t *d, const Layout *l) { put_value(d, l, 2, 0, -nextafterf(1e6f, INFINITY)); }
static void c_normal_far(uint8_t *d, const Layout *l) { put_value(d, l, 0, 4, nextafterf(2.0f, INFINITY)); }
static void c_texcoord_far(uint8_t *d, const Layout *l) { put_value(d, l, 3, 7, -nextafterf(32768.0f, INFINITY)); }

static void test_mesh_load_corrupt(void) {
    size_t n;
    uint8_t *orig = read_file(MESH_DIR "test_mesh_textured.mesh", &n);
    CHECK(orig != NULL && n > 24);
    if (!orig || n <= 24) { free(orig); return; }
    const Layout l = layout_of(orig);
    CHECK(l.end == n && (l.indices & 1));               // the fixture has an odd index count (padding)
    uint8_t *d = malloc(n + 1);
    resolver_calls = 0;

    // The untouched file loads (the baseline for every case below)
    Mesh m;
    CHECK(mesh_parse(&m, orig, n, resolve_count, NULL) == MESH_LOAD_OK && resolver_calls == 2);
    mesh_cleanup(&m);
    resolver_calls = 0;

    // Truncated at every section boundary, inside the header and the
    // strings, one byte too long, nothing at all
    const size_t cuts[] = {0, 4, 23, 24, l.group_off, l.vert_off, l.index_off, l.pad_off,
                           l.string_off, n - 1};
    for (size_t i = 0; i < sizeof(cuts) / sizeof(cuts[0]); i++) {
        memcpy(d, orig, n);
        expect_rejected(d, cuts[i], MESH_LOAD_FORMAT, "truncated");
    }
    memcpy(d, orig, n);
    d[n] = 0;
    expect_rejected(d, n + 1, MESH_LOAD_FORMAT, "trailing byte");
    expect_rejected(NULL, 0, MESH_LOAD_FORMAT, "no data");

    static const struct { Corrupt fn; MeshLoadStatus want; const char *what; } cases[] = {
        {c_magic, MESH_LOAD_FORMAT, "bad magic"},
        {c_version, MESH_LOAD_VERSION, "version 2"},
        {c_header_flags, MESH_LOAD_FORMAT, "unknown header flag"},
        {c_crc_field, MESH_LOAD_CRC, "checksum field flipped"},
        {c_body_bit, MESH_LOAD_CRC, "vertex bit flipped"},
        {c_too_many_materials, MESH_LOAD_LIMIT, "materials over MESH_MAX_MATERIALS"},
        {c_too_many_groups, MESH_LOAD_LIMIT, "groups over MESH_MAX_GROUPS"},
        {c_too_many_vertices, MESH_LOAD_LIMIT, "vertices over MESH_MAX_VERTICES"},
        {c_too_many_indices, MESH_LOAD_LIMIT, "indices over MESH_MAX_INDICES"},
        {c_no_triangles, MESH_LOAD_FORMAT, "no indices"},
        {c_partial_triangle, MESH_LOAD_FORMAT, "index count not whole triangles"},
        {c_group_too_big, MESH_LOAD_LIMIT, "group over MESH_GROUP_MAX_VERTS"},
        {c_index_in_other_group, MESH_LOAD_FORMAT, "index outside its group"},
        {c_index_past_end, MESH_LOAD_FORMAT, "index past the vertices"},
        {c_unused_vertex, MESH_LOAD_FORMAT, "group vertex no triangle uses"},
        {c_group_material, MESH_LOAD_FORMAT, "group material out of range"},
        {c_group_gap, MESH_LOAD_FORMAT, "groups not contiguous"},
        {c_group_reserved, MESH_LOAD_FORMAT, "group reserved byte"},
        {c_material_reserved, MESH_LOAD_FORMAT, "material reserved byte"},
        {c_material_flags, MESH_LOAD_FORMAT, "unknown material flag"},
        {c_material_flag_bit3, MESH_LOAD_FORMAT, "material flag bit 3 (after the decal bit)"},
        {c_material_type, MESH_LOAD_FORMAT, "unknown material type"},
        {c_material_shading, MESH_LOAD_FORMAT, "unknown shading"},
        {c_flat_with_texture, MESH_LOAD_FORMAT, "flat material with a texture size"},
        {c_string_outside, MESH_LOAD_FORMAT, "texture name outside the string table"},
        {c_string_empty, MESH_LOAD_FORMAT, "empty texture name"},
        {c_string_unterminated, MESH_LOAD_FORMAT, "string table not terminated"},
        {c_index_padding, MESH_LOAD_FORMAT, "index padding not zero"},
        {c_vertex_nan, MESH_LOAD_FORMAT, "NaN position"},
        {c_vertex_inf, MESH_LOAD_FORMAT, "infinite texture coordinate"},
        {c_vertex_denormal, MESH_LOAD_FORMAT, "denormal position"},
        {c_normal_denormal, MESH_LOAD_FORMAT, "negative denormal normal"},
        {c_position_far, MESH_LOAD_FORMAT, "position over 1e6"},
        {c_position_far_neg, MESH_LOAD_FORMAT, "position under -1e6"},
        {c_normal_far, MESH_LOAD_FORMAT, "normal component over 2"},
        {c_texcoord_far, MESH_LOAD_FORMAT, "texture coordinate under -32768"},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        memcpy(d, orig, n);
        cases[i].fn(d, &l);
        expect_rejected(d, n, cases[i].want, cases[i].what);
    }
    CHECK(resolver_calls == 0);                         // never called for a refused file

    // Accepted: zeros of either sign and values at the bounds ...
    memcpy(d, orig, n);
    put_value(d, &l, 0, 0, -0.0f);
    put_value(d, &l, 1, 0, 1e6f);
    put_value(d, &l, 2, 1, -1e6f);
    put_value(d, &l, 3, 5, 2.0f);
    put_value(d, &l, 3, 6, 32768.0f);
    CHECK(mesh_parse(&m, d, n, resolve_count, NULL) == MESH_LOAD_OK);
    CHECK(m.vertex_count == l.vertices && m.vertices[0].position[0] == 0.0f && signbit(m.vertices[0].position[0]) &&
          m.vertices[1].position[0] == 1e6f && m.vertices[3].uv[0] == 32768.0f);
    mesh_cleanup(&m);
    // ... and a cut-out bit on a flat material, which the loader ignores (the
    // tool does not write one): only a textured material gets a cut-out
    memcpy(d, orig, n);
    d[l.mat_off + 12 + 2] |= 0x01;                      // material 1 is flat
    fix_crc(d, l.end);
    CHECK(mesh_parse(&m, d, n, resolve_count, NULL) == MESH_LOAD_OK);
    CHECK(m.material_count == 3 && m.materials[0].alpha_cutout && m.materials[0].type == MATERIAL_TEXTURED);
    CHECK(m.materials[1].type == MATERIAL_FLAT_COLOR && !m.materials[1].alpha_cutout &&
          m.draw && !m.draw->materials[1].alpha_cutout);
    mesh_cleanup(&m);
    // ... and the fields S8 gave the material record: any transparency in
    // byte 10 (0, the old files' reserved byte, is opaque), the decal bit
    for (int t = 0; t < 256; t += 85) {
        memcpy(d, orig, n);
        d[l.mat_off + 12 + 10] = (uint8_t)t;            // material 1
        d[l.mat_off + 12 + 2] |= 0x04;
        fix_crc(d, l.end);
        CHECK(mesh_parse(&m, d, n, resolve_count, NULL) == MESH_LOAD_OK);
        CHECK(m.materials[1].transparency == t && m.materials[1].flags == MATERIAL_DECAL &&
              m.materials[0].transparency == 0 && m.materials[0].flags == 0);
        CHECK(m.draw && m.draw->materials[1].transparency == t && m.translucent == (t != 0));
        mesh_cleanup(&m);
    }
    free(d);
    free(orig);

    // Files that are not there, and a NULL path
    memset(&m, 0xA5, sizeof(m));
    CHECK(mesh_load(&m, MESH_DIR "missing.mesh", NULL, NULL) == MESH_LOAD_IO && mesh_is_empty(&m));
    CHECK(mesh_load(&m, NULL, NULL, NULL) == MESH_LOAD_IO && mesh_is_empty(&m));
    mesh_cleanup(&m);
    CHECK(strcmp(mesh_load_status_name(MESH_LOAD_CRC), "crc") == 0);
    CHECK(strcmp(mesh_load_status_name((MeshLoadStatus)99), "?") == 0);
}

void run_mesh_load_tests(void) {
    RUN_TEST(test_mesh_dump_shapes);
    RUN_TEST(test_mesh_load_shapes);
    RUN_TEST(test_mesh_dump_glass);
    RUN_TEST(test_mesh_load_textures);
    RUN_TEST(test_mesh_load_alpha);
    RUN_TEST(test_mesh_load_split);
    RUN_TEST(test_mesh_load_corrupt);
}

#include "test.h"
#include "render/mesh_load.h"
#include "engine/hot.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The group split (Phase 3 S12c, docs/MESH_SYSTEM.md "Vertex ranges"):
// mesh_finalize() and tools/mesh_build.py make the same mesh of the same
// source, every part holds at most MESH_GROUP_MAX_VERTS vertices, every
// triangle is kept with its corners in order, a vertex is copied once per
// part that uses it, and a group within the limit is left as it was. The
// fixtures are written by data/make_split_meshes.py; the Makefile builds them
// with the tool into build/mesh/.

#define MESH_DIR "build/mesh/"
#define DATA_DIR "data/"

// A fixture as it lists its materials and groups; vertices and triangles of
// all groups in one array each, the triangles' indices made global
typedef struct {
    Material materials[MESH_MAX_MATERIALS];
    int material_count;
    struct { int material, vertex_start, vertex_count, tri_start, tri_count; } groups[MESH_MAX_GROUPS];
    int group_count;
    int vertex_count, tri_count;
    MeshVertex v[MESH_MAX_VERTICES];
    uint16_t idx[MESH_MAX_INDICES];
} Source;

static bool is_number_start(char c) { return c == '-' || (c >= '0' && c <= '9'); }

// The fixture's materials (colour, shading), then each group's "material",
// "vertices" (8 numbers each, read with strtof: the float the tool stores)
// and "triangles", in the layout data/make_split_meshes.py writes
static bool read_source(const char *path, Source *s) {
    static char text[65536];
    memset(s, 0, sizeof(*s));
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    size_t n = fread(text, 1, sizeof(text) - 1, f);
    fclose(f);
    text[n] = 0;
    char *groups = strstr(text, "\"groups\"");
    if (!groups) return false;
    for (char *c = strstr(text, "\"base_color\""); c && c < groups; c = strstr(c, "\"base_color\"")) {
        if (s->material_count >= MESH_MAX_MATERIALS) return false;
        Material *m = &s->materials[s->material_count++];
        *m = (Material){.type = MATERIAL_FLAT_COLOR, .texture_slot = -1};
        c += strlen("\"base_color\"");
        for (int k = 0; k < 3; k++) {
            while (*c && !is_number_start(*c)) c++;
            m->base_color[k] = (uint8_t)strtol(c, &c, 10);
        }
        char *sh = strstr(c, "\"shading\": \"");
        m->shading = sh && sh < groups && strncmp(sh + strlen("\"shading\": \""), "smooth", 6) == 0 ? MATERIAL_SHADE_SMOOTH : MATERIAL_SHADE_FLAT;
    }
    for (char *p = strstr(groups, "\"material\":"); p; p = strstr(p, "\"material\":")) {
        if (s->group_count >= MESH_MAX_GROUPS) return false;
        int g = s->group_count++;
        s->groups[g].material = (int)strtol(p + strlen("\"material\":"), &p, 10);
        s->groups[g].vertex_start = s->vertex_count;
        s->groups[g].tri_start = s->tri_count;
        char *q = strstr(p, "\"triangles\"");
        p = strstr(p, "\"vertices\"");
        if (!p || !q || q < p) return false;
        float val[8];
        int k = 0;
        for (p += strlen("\"vertices\""); p < q;) {
            if (!is_number_start(*p)) { p++; continue; }
            val[k++] = strtof(p, &p);
            if (k < 8) continue;
            if (s->vertex_count >= MESH_MAX_VERTICES) return false;
            MeshVertex *v = &s->v[s->vertex_count++];
            memcpy(v->position, val, sizeof(v->position));
            memcpy(v->normal, val + 3, sizeof(v->normal));
            memcpy(v->uv, val + 6, sizeof(v->uv));
            k = 0;
        }
        if (k) return false;
        int i = 3 * s->tri_count;
        for (p = q + strlen("\"triangles\""); *p && *p != '}';) {
            if (!is_number_start(*p)) { p++; continue; }
            if (i >= MESH_MAX_INDICES) return false;
            s->idx[i++] = (uint16_t)(s->groups[g].vertex_start + strtol(p, &p, 10));
        }
        if (i % 3) return false;
        s->groups[g].vertex_count = s->vertex_count - s->groups[g].vertex_start;
        s->groups[g].tri_count = i / 3 - s->tri_count;
        s->tri_count = i / 3;
    }
    return s->group_count > 0 && s->material_count > 0 && s->tri_count > 0;
}

// The source built in C, through the builder, finalized (split) by mesh_finalize()
static void build_source(Mesh *m, const Source *s) {
    mesh_init(m);
    for (int i = 0; i < s->material_count; i++) mesh_add_material(m, s->materials[i]);
    for (int g = 0; g < s->group_count; g++) {
        mesh_begin_group(m, s->groups[g].material);
        for (int i = 0; i < s->groups[g].vertex_count; i++) mesh_add_vertex(m, s->v[s->groups[g].vertex_start + i]);
        for (int t = s->groups[g].tri_start; t < s->groups[g].tri_start + s->groups[g].tri_count; t++)
            mesh_add_triangle(m, s->idx[3 * t], s->idx[3 * t + 1], s->idx[3 * t + 2]);
        mesh_end_group(m);
    }
    mesh_finalize(m);
}

// Bit for bit: vertices, indices, groups (ranges, material, analysis), the
// materials, the bounds
static bool same_mesh(const Mesh *a, const Mesh *b) {
    if (a->vertex_count != b->vertex_count || a->index_count != b->index_count ||
        a->group_count != b->group_count || a->material_count != b->material_count || !a->draw || !b->draw)
        return false;
    bool same = memcmp(a->vertices, b->vertices, sizeof(MeshVertex) * (size_t)a->vertex_count) == 0 &&
                memcmp(a->indices, b->indices, sizeof(uint16_t) * (size_t)a->index_count) == 0 &&
                memcmp(&a->bound_center, &b->bound_center, sizeof(vec3_t)) == 0 &&
                memcmp(&a->bound_radius, &b->bound_radius, sizeof(float)) == 0;
    for (int g = 0; g < a->group_count; g++) {
        const MeshFaceGroup *x = &a->groups[g], *y = &b->groups[g];
        same &= x->material_index == y->material_index && x->index_start == y->index_start &&
                x->index_count == y->index_count && x->vertex_start == y->vertex_start &&
                x->vertex_count == y->vertex_count && x->planar == y->planar &&
                memcmp(x->center, y->center, sizeof(x->center)) == 0 &&
                memcmp(x->normal, y->normal, sizeof(x->normal)) == 0;
    }
    for (int i = 0; i < a->material_count; i++) {
        const Material *x = &a->materials[i], *y = &b->materials[i];
        same &= x->type == y->type && x->shading == y->shading && x->texture_slot == y->texture_slot &&
                memcmp(x->base_color, y->base_color, 3) == 0 && x->alpha_cutout == y->alpha_cutout;
    }
    return same;
}

// Every group within the limit, using exactly its vertex range
static bool parts_tight(const Mesh *m) {
    for (int g = 0; g < m->group_count; g++) {
        const MeshFaceGroup *grp = &m->groups[g];
        if (grp->vertex_count > MESH_GROUP_MAX_VERTS) return false;
        uint32_t used = 0;
        for (int i = grp->index_start; i < grp->index_start + grp->index_count; i++) {
            int v = m->indices[i] - grp->vertex_start;
            if (v < 0 || v >= grp->vertex_count) return false;
            used |= 1u << v;
        }
        if (used != (grp->vertex_count == 32 ? 0xFFFFFFFFu : (1u << grp->vertex_count) - 1)) return false;
    }
    return true;
}

// A triangle as its three corners' bytes, in order (the winding)
typedef struct { MeshVertex c[3]; } Corners;
static int cmp_corners(const void *a, const void *b) { return memcmp(a, b, sizeof(Corners)); }

// The same triangles, each with its corners in the same order, as the source
static bool same_triangles(const Mesh *m, const Source *s) {
    if (m->index_count != 3 * s->tri_count) return false;
    static Corners a[MESH_MAX_INDICES / 3], b[MESH_MAX_INDICES / 3];
    memset(a, 0, sizeof(a));
    memset(b, 0, sizeof(b));
    for (int t = 0; t < s->tri_count; t++) {
        for (int k = 0; k < 3; k++) {
            a[t].c[k] = m->vertices[m->indices[3 * t + k]];
            b[t].c[k] = s->v[s->idx[3 * t + k]];
        }
    }
    qsort(a, (size_t)s->tri_count, sizeof(Corners), cmp_corners);
    qsort(b, (size_t)s->tri_count, sizeof(Corners), cmp_corners);
    return memcmp(a, b, sizeof(Corners) * (size_t)s->tri_count) == 0;
}

// No vertex twice in one part: a seam vertex has one copy in each part that
// uses it (the fixtures' vertices are all different)
static bool one_copy_per_part(const Mesh *m) {
    for (int g = 0; g < m->group_count; g++) {
        const MeshFaceGroup *grp = &m->groups[g];
        for (int i = 0; i < grp->vertex_count; i++)
            for (int j = i + 1; j < grp->vertex_count; j++)
                if (memcmp(&m->vertices[grp->vertex_start + i], &m->vertices[grp->vertex_start + j],
                           sizeof(MeshVertex)) == 0) return false;
    }
    return true;
}

static uint32_t block_end_colour(const Mesh *m) {
    const char *end = (const char *)(m->indices + m->index_count);
    return (uint32_t)((uintptr_t)m->draw & (ENGINE_DCACHE_BYTES - 1)) + (uint32_t)(end - (const char *)m->draw);
}

// The fixtures: C against the tool, then each split's properties. groups and
// verts are what docs/MESH_SYSTEM.md reports (before: the sequential cut)
static void test_split_fixtures(void) {
    static const struct { const char *name; int groups, verts; } cases[] = {
        {"test_mesh_geo42", 2, 53},         // the sequential cut: 3 groups, 92 vertices
        {"test_mesh_boulder42", 2, 53},     // S10's Blender boulder (git 60dde16): 3 groups, 85
        {"test_mesh_geo162", 8, 247},       // 10 groups, 312
        {"test_mesh_torus", 4, 128},        // growth: 5 groups, 146; the sequential cut stays
        {"test_mesh_multi", 7, 185},        // two materials: the icosphere grown (2), the torus cut (4), a quad
    };
    static Source src;
    for (unsigned c = 0; c < sizeof(cases) / sizeof(cases[0]); c++) {
        char path[96];
        snprintf(path, sizeof(path), DATA_DIR "%s.json", cases[c].name);
        CHECK(read_source(path, &src));
        Mesh ref, again, file;
        mesh_placement_reset();
        build_source(&ref, &src);
        build_source(&again, &src);
        snprintf(path, sizeof(path), MESH_DIR "%s.mesh", cases[c].name);
        CHECK(mesh_load(&file, path, NULL, NULL) == MESH_LOAD_OK);
        CHECK(same_mesh(&ref, &file));                          // C and the tool agree, bit for bit
        CHECK(same_mesh(&ref, &again));                         // and the split is deterministic
        CHECK(ref.group_count == cases[c].groups && ref.vertex_count == cases[c].verts);
        CHECK(parts_tight(&ref) && same_triangles(&ref, &src) && one_copy_per_part(&ref));
        // Each part keeps its source group's material (parts keep their group's index range)
        for (int g = 0; g < ref.group_count; g++) {
            int t = ref.groups[g].index_start / 3, from = -1;
            for (int k = 0; k < src.group_count; k++)
                if (t >= src.groups[k].tri_start && t < src.groups[k].tri_start + src.groups[k].tri_count) from = k;
            CHECK(from >= 0 && ref.groups[g].material_index == src.groups[from].material);
        }
        if (c <= 1) {
            // The 42-vertex meshes: a block inside the colour window
            CHECK(block_end_colour(&file) <= ENGINE_GEOMETRY_COLOUR_HI);
            CHECK(!ref.groups[0].planar && ref.materials[0].shading == MATERIAL_SHADE_SMOOTH);
        }
        if (ref.group_count != cases[c].groups || ref.vertex_count != cases[c].verts)
            printf("  %s: %d groups, %d vertices\n", cases[c].name, ref.group_count, ref.vertex_count);
        mesh_cleanup(&ref);
        mesh_cleanup(&again);
        mesh_cleanup(&file);
    }
    // The viewer's geosphere is the 42-vertex fixture under another name
    Mesh geo;
    CHECK(mesh_load(&geo, MESH_DIR "geosphere.mesh", NULL, NULL) == MESH_LOAD_OK);
    CHECK(geo.group_count == 2 && geo.vertex_count == 53 && parts_tight(&geo));
    mesh_cleanup(&geo);
}

// A group within the limit is left as it was when another one is split: the
// quad (its vertices listed in first-use order) comes out unchanged, the
// icosphere after it split as on its own
static void test_split_leaves_small_groups(void) {
    static Source src;
    CHECK(read_source(DATA_DIR "test_mesh_geo42.json", &src));
    Mesh alone, both;
    build_source(&alone, &src);
    mesh_init(&both);
    int mat = mesh_add_material(&both, src.materials[0]);
    static const float quad[4][3] = {{0, 2, 0}, {0, 2, 1}, {1, 2, 1}, {1, 2, 0}};
    mesh_begin_group(&both, mat);
    for (int k = 0; k < 4; k++)
        mesh_add_vertex(&both, (MeshVertex){.position = {quad[k][0], quad[k][1], quad[k][2]}, .normal = {0, 1, 0}});
    mesh_add_triangle(&both, 0, 1, 2);
    mesh_add_triangle(&both, 0, 2, 3);
    MeshVertex quad_before[4];
    memcpy(quad_before, both.vertices, sizeof(quad_before));
    mesh_begin_group(&both, mat);
    for (int i = 0; i < src.vertex_count; i++) mesh_add_vertex(&both, src.v[i]);
    for (int t = 0; t < src.tri_count; t++)
        mesh_add_triangle(&both, (uint16_t)(4 + src.idx[3 * t]), (uint16_t)(4 + src.idx[3 * t + 1]),
                          (uint16_t)(4 + src.idx[3 * t + 2]));
    mesh_finalize(&both);
    CHECK(both.group_count == 3 && both.vertex_count == 4 + alone.vertex_count);
    CHECK(both.groups[0].vertex_count == 4 && both.groups[0].index_count == 6);
    CHECK(memcmp(both.vertices, quad_before, sizeof(quad_before)) == 0);
    CHECK(both.indices[0] == 0 && both.indices[1] == 1 && both.indices[2] == 2 && both.indices[5] == 3);
    CHECK(memcmp(both.vertices + 4, alone.vertices, sizeof(MeshVertex) * (size_t)alone.vertex_count) == 0);
    bool shifted = true;
    for (int i = 0; i < alone.index_count; i++) shifted &= both.indices[6 + i] == alone.indices[i] + 4;
    CHECK(shifted);
    mesh_cleanup(&alone);
    mesh_cleanup(&both);

    // A group of exactly MESH_GROUP_MAX_VERTS vertices is not split
    Mesh fan;
    mesh_init(&fan);
    mat = mesh_add_material(&fan, src.materials[0]);
    mesh_begin_group(&fan, mat);
    mesh_add_vertex(&fan, (MeshVertex){.normal = {0, 1, 0}});
    for (int i = 0; i < MESH_GROUP_MAX_VERTS - 1; i++)
        mesh_add_vertex(&fan, (MeshVertex){.position = {(float)i, 0, 1}, .normal = {0, 1, 0}});
    for (int i = 1; i + 1 < MESH_GROUP_MAX_VERTS; i++) mesh_add_triangle(&fan, 0, (uint16_t)(i + 1), (uint16_t)i);
    mesh_finalize(&fan);
    CHECK(fan.group_count == 1 && fan.groups[0].vertex_count == MESH_GROUP_MAX_VERTS);
    mesh_cleanup(&fan);
}

// Triangles with a repeated corner, which the C builder accepts: the list of
// tools/mesh_build.py's self-test (a 40-triangle fan listed with stride 7 and
// three such triangles), where the cut makes 3 groups of 84 vertices and
// growth 2 of 44. Every triangle is kept, corners in order
static void test_split_repeated_corners(void) {
    static Source src;
    memset(&src, 0, sizeof(src));
    src.materials[0] = (Material){.type = MATERIAL_FLAT_COLOR, .texture_slot = -1};
    src.material_count = 1;
    src.vertex_count = 41;
    for (int i = 0; i < 41; i++)
        src.v[i] = (MeshVertex){.position = {(float)i, (float)(i * i % 7), 1}, .normal = {0, 1, 0}, .uv = {(float)i, 0}};
    int n = 0;
    for (int k = 0; k < 40; k++) {
        static const uint16_t extra[3][3] = {{0, 0, 9}, {12, 12, 12}, {3, 4, 3}};
        if (n / 3 == 5 || n / 3 == 17 || n / 3 == 30) {
            const uint16_t *e = extra[n / 3 == 5 ? 0 : n / 3 == 17 ? 1 : 2];
            for (int j = 0; j < 3; j++) src.idx[n++] = e[j];
        }
        int i = (7 * k) % 40;
        src.idx[n++] = 0;
        src.idx[n++] = (uint16_t)(1 + (i + 1) % 40);
        src.idx[n++] = (uint16_t)(1 + i);
    }
    src.tri_count = n / 3;
    src.group_count = 1;
    src.groups[0].vertex_count = 41;
    src.groups[0].tri_count = src.tri_count;
    CHECK(src.tri_count == 43 && src.idx[15] == 0 && src.idx[16] == 0 && src.idx[17] == 9 && src.idx[51] == 12);
    Mesh m, again;
    build_source(&m, &src);
    build_source(&again, &src);
    CHECK(m.group_count == 2 && m.vertex_count == 44 && m.index_count == 3 * 43);
    CHECK(parts_tight(&m) && same_triangles(&m, &src) && same_mesh(&m, &again));
    mesh_cleanup(&m);
    mesh_cleanup(&again);
}

// MESH_MAX_GROUPS holds after the split: eight fans of 34 vertices are 16
// groups, the most a mesh may have (one more fan: the tool's error, tested in
// its self-test; mesh_finalize() asserts)
static void test_split_group_limit(void) {
    Mesh m;
    mesh_init(&m);
    int mat = mesh_add_material(&m, (Material){.type = MATERIAL_FLAT_COLOR, .texture_slot = -1});
    for (int f = 0; f < MESH_MAX_GROUPS / 2; f++) {
        mesh_begin_group(&m, mat);
        int base = m.vertex_count, rim = MESH_GROUP_MAX_VERTS + 1;
        mesh_add_vertex(&m, (MeshVertex){.position = {0, (float)f, 0}, .normal = {0, 1, 0}});
        for (int i = 0; i < rim; i++)
            mesh_add_vertex(&m, (MeshVertex){.position = {(float)i, (float)f, 1}, .normal = {0, 1, 0}});
        for (int i = 0; i < rim; i++)
            mesh_add_triangle(&m, (uint16_t)base, (uint16_t)(base + 1 + (i + 1) % rim), (uint16_t)(base + 1 + i));
    }
    mesh_finalize(&m);
    CHECK(m.group_count == MESH_MAX_GROUPS && m.draw != NULL && parts_tight(&m));
    mesh_cleanup(&m);
}

void run_mesh_split_tests(void) {
    RUN_TEST(test_split_fixtures);
    RUN_TEST(test_split_leaves_small_groups);
    RUN_TEST(test_split_repeated_corners);
    RUN_TEST(test_split_group_limit);
}

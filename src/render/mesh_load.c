#include "mesh_load.h"

// STUB (Phase 3 Wave 1 base). The contract of mesh_load.h with no file
// format behind it yet, so the viewer scene (S4b) can be built while the
// asset pipeline and the real loader (S4a) are: every call succeeds and
// builds a unit cube with one flat material. S4a replaces this file.

static void stub_cube(Mesh *m) {
    static const float n6[6][3] = {{0,0,1},{0,0,-1},{0,1,0},{0,-1,0},{1,0,0},{-1,0,0}};
    static const float v6[6][4][3] = {
        {{-1,-1, 1},{ 1,-1, 1},{ 1, 1, 1},{-1, 1, 1}},
        {{ 1,-1,-1},{-1,-1,-1},{-1, 1,-1},{ 1, 1,-1}},
        {{-1, 1, 1},{ 1, 1, 1},{ 1, 1,-1},{-1, 1,-1}},
        {{-1,-1,-1},{ 1,-1,-1},{ 1,-1, 1},{-1,-1, 1}},
        {{ 1,-1, 1},{ 1,-1,-1},{ 1, 1,-1},{ 1, 1, 1}},
        {{-1,-1,-1},{-1,-1, 1},{-1, 1, 1},{-1, 1,-1}},
    };
    mesh_init(m);
    int mat = mesh_add_material(m, (Material){
        .type = MATERIAL_FLAT_COLOR, .texture_slot = -1, .base_color = {200, 160, 80},
    });
    for (int f = 0; f < 6; f++) {
        mesh_begin_group(m, mat);
        int base = m->vertex_count;
        for (int v = 0; v < 4; v++) {
            mesh_add_vertex(m, (MeshVertex){
                .position = {v6[f][v][0], v6[f][v][1], v6[f][v][2]},
                .normal   = {n6[f][0], n6[f][1], n6[f][2]},
            });
        }
        mesh_add_triangle(m, base, base + 1, base + 2);
        mesh_add_triangle(m, base, base + 2, base + 3);
        mesh_end_group(m);
    }
    mesh_finalize(m);
}

MeshLoadStatus mesh_parse(Mesh *out, const void *data, size_t size,
                          MeshTextureResolver resolve, void *ctx) {
    (void)data; (void)size; (void)resolve; (void)ctx;
    stub_cube(out);
    return MESH_LOAD_OK;
}

MeshLoadStatus mesh_load(Mesh *out, const char *rom_path,
                         MeshTextureResolver resolve, void *ctx) {
    (void)rom_path; (void)resolve; (void)ctx;
    stub_cube(out);
    return MESH_LOAD_OK;
}

const char *mesh_load_status_name(MeshLoadStatus status) {
    static const char *const names[] = {
        "ok", "io", "format", "version", "crc", "limit", "texture", "nomem",
    };
    return (unsigned)status < sizeof(names) / sizeof(names[0]) ? names[status] : "?";
}

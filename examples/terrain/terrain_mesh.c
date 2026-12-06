// The terrain example's field drawn by the CPU path (terrain.h): meshes made
// at load from the same samples the collision reads. A game drawing a large
// terrain would rather export the ground from Blender as a model (Tiny3D,
// docs/LARGE_SCENES.md) and its field from the same .blend; this is the small
// case, the field's own triangles, which also shows exactly what the queries
// answer for (within the twist of a cell: the queries' surface is bilinear,
// these are its two triangles).

#include "terrain.h"

// One sample as a vertex: its world position and the field's normal there
static MeshVertex vertex(const HeightField *hf, int i, int j) {
    const float x = hf->origin_x + (float)i * hf->spacing, z = hf->origin_z + (float)j * hf->spacing;
    HeightFieldSample s = {.normal = {0.0f, 1.0f, 0.0f}};
    heightfield_sample(hf, x, z, &s);
    const int16_t h = hf->samples[j * hf->cols + i];
    const float y = h == HEIGHTFIELD_HOLE ? hf->min_y : hf->height_base + hf->height_scale * (float)h;   // unused then
    return (MeshVertex){.position = {x, y, z}, .normal = {s.normal.x, s.normal.y, s.normal.z}};
}

static bool cell_hole(const HeightField *hf, int i, int j) {
    const int16_t *s = hf->samples + j * hf->cols + i;
    return s[0] == HEIGHTFIELD_HOLE || s[1] == HEIGHTFIELD_HOLE || s[hf->cols] == HEIGHTFIELD_HOLE ||
           s[hf->cols + 1] == HEIGHTFIELD_HOLE;
}

// The steepest edge of a cell, rise over run
static float cell_slope(const HeightField *hf, int i, int j) {
    const int16_t *s = hf->samples + j * hf->cols + i;
    const int d[4] = {s[1] - s[0], s[hf->cols] - s[0], s[hf->cols + 1] - s[1], s[hf->cols + 1] - s[hf->cols]};
    int m = 0;
    for (int k = 0; k < 4; k++) m = (d[k] < 0 ? -d[k] : d[k]) > m ? (d[k] < 0 ? -d[k] : d[k]) : m;
    return (float)m * hf->height_scale * hf->inv_spacing;
}

int terrain_mesh_build(const HeightField *hf, Mesh *tiles, int max_tiles, float steep) {
    if (heightfield_is_empty(hf)) return 0;
    const int cells_x = hf->cols - 1, cells_z = hf->rows - 1, T = TERRAIN_TILE_CELLS;
    int n = 0;
    for (int tj = 0; tj < cells_z; tj += T) {
        for (int ti = 0; ti < cells_x && n < max_tiles; ti += T) {
            const int i1 = ti + T < cells_x ? ti + T : cells_x, j1 = tj + T < cells_z ? tj + T : cells_z;
            Mesh *m = &tiles[n];
            mesh_init(m);
            const int grass = mesh_add_material(m, MATERIAL_FLAT(96, 150, 72));
            const int rock = mesh_add_material(m, MATERIAL_FLAT(150, 128, 112));
            // The tile's samples, row by row
            const int w = i1 - ti + 1;
            for (int j = tj; j <= j1; j++)
                for (int i = ti; i <= i1; i++) mesh_add_vertex(m, vertex(hf, i, j));
            // Two triangles a cell, counter-clockwise seen from above (+Y); a
            // group per material that has cells
            for (int pass = 0; pass < 2; pass++) {
                int cells = 0;
                for (int j = tj; j < j1; j++)
                    for (int i = ti; i < i1; i++)
                        cells += !cell_hole(hf, i, j) && (cell_slope(hf, i, j) > steep) == (pass == 1);
                if (!cells) continue;
                mesh_begin_group(m, pass ? rock : grass);
                for (int j = tj; j < j1; j++) {
                    for (int i = ti; i < i1; i++) {
                        if (cell_hole(hf, i, j) || (cell_slope(hf, i, j) > steep) != (pass == 1)) continue;
                        const uint16_t a = (uint16_t)((j - tj) * w + (i - ti)), b = (uint16_t)(a + w);
                        mesh_add_triangle(m, a, b, (uint16_t)(b + 1));
                        mesh_add_triangle(m, a, (uint16_t)(b + 1), (uint16_t)(a + 1));
                    }
                }
                mesh_end_group(m);
            }
            mesh_finalize(m);
            n++;
        }
    }
    return n;
}

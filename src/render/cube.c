#include "cube.h"
#include "texture.h"

// The cube mesh
static Mesh cube_mesh;

// Face normals (local space, unit cube)
static const float face_normals[6][3] = {
    { 0.0f,  0.0f,  1.0f},  // Front  +Z
    { 0.0f,  0.0f, -1.0f},  // Back   -Z
    { 0.0f,  1.0f,  0.0f},  // Top    +Y
    { 0.0f, -1.0f,  0.0f},  // Bottom -Y
    { 1.0f,  0.0f,  0.0f},  // Right  +X
    {-1.0f,  0.0f,  0.0f},  // Left   -X
};

// Base face colors (modulated by lighting)
static const uint8_t face_base_colors[6][3] = {
    {255, 100, 100},  // Front  - Red
    {100, 255, 100},  // Back   - Green
    {100, 100, 255},  // Top    - Blue
    {255, 255, 100},  // Bottom - Yellow
    {255, 100, 255},  // Right  - Magenta
    {100, 255, 255},  // Left   - Cyan
};

// Vertex positions for each face (BL, BR, TR, TL) — unit cube [-1,1]
static const float face_verts[6][4][3] = {
    {{-1, -1,  1}, { 1, -1,  1}, { 1,  1,  1}, {-1,  1,  1}},   // Front
    {{ 1, -1, -1}, {-1, -1, -1}, {-1,  1, -1}, { 1,  1, -1}},   // Back
    {{-1,  1,  1}, { 1,  1,  1}, { 1,  1, -1}, {-1,  1, -1}},   // Top
    {{-1, -1, -1}, { 1, -1, -1}, { 1, -1,  1}, {-1, -1,  1}},   // Bottom
    {{ 1, -1,  1}, { 1, -1, -1}, { 1,  1, -1}, { 1,  1,  1}},   // Right
    {{-1, -1, -1}, {-1, -1,  1}, {-1,  1,  1}, {-1,  1, -1}},   // Left
};

// Each quad corner's texture coordinate as a fraction of the texture's size
// (BL, BR, TR, TL: the whole texture, upright)
static const uint8_t face_uv_corner[4][2] = {
    {0, 1},   // BL
    {1, 1},   // BR
    {1, 0},   // TR
    {0, 0},   // TL
};

_Static_assert(CUBE_FACES == 6, "one entry per face in the tables above");

void cube_init(const int face_slots[CUBE_FACES]) {
    mesh_init(&cube_mesh);
    cube_mesh.backface_cull = true;

    // 6 materials, one per face: its texture times its colour, or its colour
    int tex_w[CUBE_FACES], tex_h[CUBE_FACES];
    for (int f = 0; f < CUBE_FACES; f++) {
        // A slot outside the table is a flat face, like a negative one (debug
        // builds say so): bound, it would assert in texture_bind() or, in
        // release, draw with whatever TILE0 holds
        const int asked = face_slots ? face_slots[f] : -1;
        const int slot = texture_slot_valid(asked) ? asked : -1;
        if (asked >= 0 && slot < 0)
            debugf("cube_init: face %d's texture slot %d is outside 0..%d: drawn flat\n", f, asked, TEX_MAX_SLOTS - 1);
        const uint8_t *c = face_base_colors[f];
        // Texture coordinates are in texels of the face's own texture (F37:
        // they were 32 x 32 for every face before Wave 5)
        if (slot < 0 || !texture_slot_size(slot, &tex_w[f], &tex_h[f])) {
            tex_w[f] = tex_h[f] = TEX_SIZE_DEFAULT;
            if (slot >= 0)
                debugf("cube_init: face %d's texture slot %d is empty: texture coordinates for %dx%d texels\n",
                       f, slot, TEX_SIZE_DEFAULT, TEX_SIZE_DEFAULT);
        }
        mesh_add_material(&cube_mesh, slot >= 0
            ? (Material){.type = MATERIAL_TEXTURED, .texture_slot = slot, .base_color = {c[0], c[1], c[2]}}
            : MATERIAL_FLAT(c[0], c[1], c[2]));
    }

    // Add 6 face groups (one quad = 4 verts + 2 triangles each)
    for (int f = 0; f < CUBE_FACES; f++) {
        mesh_begin_group(&cube_mesh, f);
        int base = cube_mesh.vertex_count;
        for (int v = 0; v < 4; v++) {
            mesh_add_vertex(&cube_mesh, (MeshVertex){
                .position = {face_verts[f][v][0],
                             face_verts[f][v][1],
                             face_verts[f][v][2]},
                .normal   = {face_normals[f][0],
                             face_normals[f][1],
                             face_normals[f][2]},
                .uv       = {(float)(face_uv_corner[v][0] * tex_w[f]),
                             (float)(face_uv_corner[v][1] * tex_h[f])}
            });
        }
        mesh_add_triangle(&cube_mesh, base + 0, base + 1, base + 2);
        mesh_add_triangle(&cube_mesh, base + 0, base + 2, base + 3);
        mesh_end_group(&cube_mesh);
    }

    mesh_finalize(&cube_mesh);
}

void cube_cleanup(void) {
    mesh_cleanup(&cube_mesh);
}

const Mesh *cube_get_mesh(void) {
    return &cube_mesh;
}

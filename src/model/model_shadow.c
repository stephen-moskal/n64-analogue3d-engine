// Shadows of models (model_shadow.h; docs/MODELS.md, "Shadows of models"): the
// step from a model's box to the CPU path's ShadowCaster, and a box mesh as
// the coarsest proxy. Nothing here draws: the shadow pass is render/shadow.h's
// (pinned) and render/shadow_ground.h's (cold).

// For size, not speed, as the module's other files (the Makefile's -Os)
#include "model_shadow.h"

static bool box_of(const Model *m, int part, ModelBox *out) {
    if (!m || !m->data) return false;
    if (part == MODEL_SHADOW_WHOLE) {
        *out = m->bounds;
        return true;
    }
    return model_part_box(m, part, out);
}

bool model_shadow_caster(ShadowCaster *out, const Model *m, int part, const Mesh *proxy, const mat4_t *world) {
    ModelBox box;
    if (!world || !box_of(m, part, &box)) {
        *out = (ShadowCaster){0};
        return false;
    }
    vec3_t base;
    float radius;
    // A placement that is not finite never reaches the pinned shadow code (and
    // rdpq_triangle()'s conversion to fixed point); a box with no footprint
    // has no blob: shadow.c would draw a bound of 0 at the full blob_radius
    if (!model_box_footprint(&box, world->m, &base, &radius)) {
        *out = (ShadowCaster){0};
        return false;
    }
    *out = (ShadowCaster){.mesh = proxy, .model = world, .position = base, .bound_radius = radius};
    return true;
}

// The six faces of a box: the outward normal and two axes in the face's plane
// with right x up = normal, so corners -r-u, +r-u, +r+u, -r+u run
// counter-clockwise seen from outside (the engine's front faces)
static const int8_t box_faces[6][3][3] = {
    {{ 1, 0, 0}, { 0, 0, -1}, {0, 1,  0}},
    {{-1, 0, 0}, { 0, 0,  1}, {0, 1,  0}},
    {{ 0, 0, 1}, { 1, 0,  0}, {0, 1,  0}},
    {{ 0, 0,-1}, {-1, 0,  0}, {0, 1,  0}},
    {{ 0, 1, 0}, { 1, 0,  0}, {0, 0, -1}},
    {{ 0,-1, 0}, { 1, 0,  0}, {0, 0,  1}},
};

bool model_shadow_box(Mesh *out, const Model *m, int part) {
    mesh_init(out);
    ModelBox box;
    if (!box_of(m, part, &box)) {
        mesh_finalize(out);             // empty: no triangles, bound 0 (model_shadow.h says what casts it), nothing to free
        return false;
    }
    float c[3], h[3];
    for (int k = 0; k < 3; k++) {
        c[k] = 0.5f * (box.min[k] + box.max[k]);
        h[k] = 0.5f * (box.max[k] - box.min[k]);
        if (h[k] < 0.5f * MODEL_SHADOW_BOX_MIN) h[k] = 0.5f * MODEL_SHADOW_BOX_MIN;
    }
    const int mat = mesh_add_material(out, MATERIAL_FLAT(40, 40, 40));
    // One flat group per face: a projected shadow tests each face's normal
    // against the sun once, not its triangles one by one
    for (int f = 0; f < 6; f++) {
        const int8_t *n = box_faces[f][0], *r = box_faces[f][1], *u = box_faces[f][2];
        mesh_begin_group(out, mat);
        int first = -1;
        for (int k = 0; k < 4; k++) {
            const float sr = (k == 1 || k == 2) ? 1.0f : -1.0f, su = (k >= 2) ? 1.0f : -1.0f;
            MeshVertex v = {.normal = {n[0], n[1], n[2]}};
            for (int a = 0; a < 3; a++) v.position[a] = c[a] + h[a] * (n[a] + sr * r[a] + su * u[a]);
            const int i = mesh_add_vertex(out, v);
            if (first < 0) first = i;
        }
        mesh_add_triangle(out, (uint16_t)first, (uint16_t)(first + 1), (uint16_t)(first + 2));
        mesh_add_triangle(out, (uint16_t)first, (uint16_t)(first + 2), (uint16_t)(first + 3));
        mesh_end_group(out);
    }
    mesh_finalize(out);
    return true;
}

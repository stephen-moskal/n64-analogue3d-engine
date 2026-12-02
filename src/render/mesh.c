#include "mesh.h"
#include "texture.h"
#include "../debug/stats.h"
#include "../debug/profiler.h"
#include "../debug/engine_debug.h"
#include "atmosphere.h"
#include "../engine/hot.h"
#include "../engine/engine_config.h"
#include <math.h>

// Mesh rendering. Building and bounds live in mesh_build.c.

#if ENGINE_DEBUG
static bool skip_submit;
static bool no_reuse;
void mesh_debug_set_skip_submit(bool skip) { skip_submit = skip; }
void mesh_debug_set_no_reuse(bool on) { no_reuse = on; }

// Stands in for rdpq_triangle() when submission is skipped: noipa makes the
// compiler assume it reads all three corners, so their transform stays
static ENGINE_HOT __attribute__((noipa)) void submit_sink(const float *a, const float *b,
                                                           const float *c) {
    (void)a; (void)b; (void)c;
}
#else
void mesh_debug_set_skip_submit(bool skip) { (void)skip; }
void mesh_debug_set_no_reuse(bool on) { (void)on; }
#endif

// --- Vertex cache (Phase 3 S3, P3.1) ---
// A visible group's vertices are transformed once into records laid out the
// way libdragon's triangle formats read them, and the triangles are
// submitted straight from the records: a vertex several triangles of the
// group share is transformed once (a pillar's drawn triangles use 25
// vertices for 48 corners, a sphere's 72 for 180). Record layouts, in floats:
//   TRIFMT_ZBUF             X Y Z                     stride 4
//   TRIFMT_ZBUF_TEX         X Y Z S T 1/W             stride 8
//   TRIFMT_ZBUF_SHADE       X Y Z R G B A             stride 8
//   TRIFMT_ZBUF_SHADE_TEX   X Y Z R G B A S T 1/W     stride 12
// mesh_finalize() limits a group to MESH_GROUP_MAX_VERTS vertices. The
// records, then their flags, are pinned at D-cache colours 0x1120-0x173F:
// above the geometry window and the margin a block too big for it may use
// (engine/hot.h), in the projected-shadow scratch's colours (another phase;
// engine/hot_data.ld).
#define VF_NEAR  1      // behind the near plane (w < 1)
#define VF_GUARD 2      // outside the guard band
static float   mesh_vcache[MESH_GROUP_MAX_VERTS * 12] __attribute__((aligned(16)));
static uint8_t mesh_vflag[MESH_GROUP_MAX_VERTS];

// Fills the records of n vertices: verts[0..n), or verts[idx[0..n)] when idx
// is given (the no-reuse measurement). The expressions and their order are
// those of the per-corner transform this replaced, so the RDP receives the
// same triangles bit for bit. Fogged records get R G B from the triangle
// loop. A rejected vertex is flagged and its record left incomplete.
static ENGINE_HOT void fill_records(float *rec, const MeshVertex *verts, const uint16_t *idx,
                                    int n, const mat4_t *mvp, int stride,
                                    bool use_fog, bool textured) {
    for (int k = 0; k < n; k++, rec += stride) {
        const MeshVertex *mv = idx ? &verts[idx[k]] : &verts[k];
        vec3_t pos = {mv->position[0], mv->position[1], mv->position[2]};
        vec4_t clip;
        mat4_mul_vec3(&clip, mvp, &pos);

        if (clip.w < 1.0f) { mesh_vflag[k] = VF_NEAR; continue; }

        float inv_w = 1.0f / clip.w;
        float ndc_x = clip.x * inv_w;
        float ndc_y = clip.y * inv_w;
        float ndc_z = clip.z * inv_w;

        rec[0] = (ndc_x * 0.5f + 0.5f) * (float)ENGINE_SCREEN_W;
        rec[1] = (1.0f - (ndc_y * 0.5f + 0.5f)) * (float)ENGINE_SCREEN_H;
        if (rec[0] < ENGINE_GUARD_X_MIN || rec[0] > ENGINE_GUARD_X_MAX ||
            rec[1] < ENGINE_GUARD_Y_MIN || rec[1] > ENGINE_GUARD_Y_MAX) {
            mesh_vflag[k] = VF_GUARD;
            continue;
        }

        float depth = ndc_z * 0.5f + 0.5f;
        if (depth < 0.0f) depth = 0.0f;
        if (depth > 1.0f) depth = 1.0f;
        rec[2] = depth;
        if (use_fog) {
            rec[6] = 1.0f - fog_calculate_factor(clip.w);   // 1.0 = visible, 0.0 = full fog
            if (textured) { rec[7] = mv->uv[0]; rec[8] = mv->uv[1]; rec[9] = inv_w; }
        } else if (textured) {
            rec[3] = mv->uv[0]; rec[4] = mv->uv[1]; rec[5] = inv_w;
        }
        mesh_vflag[k] = 0;
    }
}

// Local point -> world (model is column-major: m[col][row])
static inline ENGINE_HOT void model_point(const mat4_t *m, const float p[3], float out[3]) {
    for (int r = 0; r < 3; r++) {
        out[r] = m->m[0][r] * p[0] + m->m[1][r] * p[1] + m->m[2][r] * p[2] + m->m[3][r];
    }
}

// Local normal -> world unit normal through the normal (cofactor) matrix
// from mesh_normal_matrix(), so non-uniform scale keeps normals
// perpendicular to their faces.
static inline ENGINE_HOT void model_normal(const float cof[3][3], const float n[3], float out[3]) {
    for (int r = 0; r < 3; r++) {
        out[r] = cof[0][r] * n[0] + cof[1][r] * n[1] + cof[2][r] * n[2];
    }
    float len = sqrtf(out[0] * out[0] + out[1] * out[1] + out[2] * out[2]);
    if (len > 1e-6f) {
        float inv = 1.0f / len;
        out[0] *= inv; out[1] *= inv; out[2] *= inv;
    }
}


// Light a material and set the colour: prim colour when unfogged, or return
// it in shade[] (0..1) for the shade-RGB channels when fog is on.
static inline ENGINE_HOT void light_material(const Material *mat, const LightConfig *light,
                                  float nrm[3], float view_dir[3],
                                  const float world_pos[3], bool use_fog,
                                  float shade[3]) {
    color_t lit = lighting_calculate(light, nrm, view_dir, world_pos);
    uint8_t r = (uint8_t)((mat->base_color[0] * lit.r) / 255);
    uint8_t g = (uint8_t)((mat->base_color[1] * lit.g) / 255);
    uint8_t b = (uint8_t)((mat->base_color[2] * lit.b) / 255);
    if (use_fog) {
        shade[0] = r / 255.0f;
        shade[1] = g / 255.0f;
        shade[2] = b / 255.0f;
    } else {
        rdpq_set_prim_color(RGBA32(r, g, b, 255));
    }
}

ENGINE_HOT void mesh_draw(const Mesh *mesh, const mat4_t *model,
                          const Camera *cam, const LightConfig *light) {
    // Everything below is read from the draw header, at the geometry block's
    // fixed D-cache colour: the Mesh sits wherever its owner put it (a static
    // moves with the data layout), and its face groups on the render stack's
    // lines cost ~14 us per pillar (D26, Phase 3 S3b)
    const MeshDraw *d = mesh->draw;
    if (!d) {
        assertf(mesh->finalized, "mesh_draw() before mesh_finalize()");
        return;                 // empty
    }
    STATS_INC(mesh_draws);

    // 1. Frustum cull with the world-space bounding sphere
    PROF_BEGIN(PROF_MESH_CULL);
    vec3_t world_center;
    float world_radius;
    mesh_world_sphere(&d->bound_center, d->bound_radius, model, &world_center, &world_radius);

    bool visible = camera_sphere_visible(cam, &world_center, world_radius);
    PROF_END(PROF_MESH_CULL);
    if (!visible) {
        STATS_INC(mesh_culled_frustum);
        return;
    }

    // 2. Build MVP = VP * Model, and the normal matrix
    mat4_t mvp;
    mat4_mul(&mvp, &cam->vp, model);
    float cof[3][3];
    mesh_normal_matrix(model, cof);

    // 3. View direction (for lighting) and camera position (for culling)
    float view_dir[3] = {cam->view_dir.x, cam->view_dir.y, cam->view_dir.z};
    float cam_pos[3] = {cam->position.x, cam->position.y, cam->position.z};

    // What the loops need from the header, in locals: every rdpq_triangle()
    // call could write memory, so the compiler would reload fields behind a
    // pointer each triangle (D35)
    const MeshVertex *verts = d->vertices;
    const uint16_t *indices = d->indices;
    const MeshFaceGroup *groups = d->groups;
    const Material *materials = d->materials;
    const int group_count = d->group_count;
    const bool backface_cull = d->backface_cull;
#if ENGINE_DEBUG
    const bool skip = skip_submit;
    const bool refill = no_reuse;
#endif

    int total_tris = 0;

    // 4. Query fog state once per draw call
    const FogConfig *fog = atmosphere_get_fog();
    bool use_fog = fog->enabled;
    if (use_fog) {
        rdpq_set_fog_color(fog->color);
    }

    // 5. Set the RDP mode only when the material type or alpha cutout changes.
    //    rdpq_set_mode_standard() clears alpha compare, so a material without
    //    cutout never inherits it from the previous one (roadmap defect D5).
    int last_mode_key = -1;
    int resident_slot = -1;   // texture slot uploaded since the last mode reset

    for (int g = 0; g < group_count; g++) {
        const MeshFaceGroup *group = &groups[g];
        if (group->index_count == 0) continue;
        const int first = group->index_start;
        const int end = first + group->index_count;

        // A copy on the stack: curved groups read it every triangle
        const Material mat_copy = materials[group->material_index];
        const Material *mat = &mat_copy;
        const bool textured = (mat->type == MATERIAL_TEXTURED);

        int mode_key = (int)mat->type * 2 + (mat->alpha_cutout ? 1 : 0);
        if (mode_key != last_mode_key) {
            rdpq_set_mode_standard();
            STATS_INC(mode_changes);
            rdpq_mode_zbuf(true, true);

            if (use_fog) {
                switch (mat->type) {
                case MATERIAL_TEXTURED:
                    rdpq_mode_combiner(RDPQ_COMBINER_TEX_SHADE);
                    rdpq_mode_persp(true);
                    rdpq_mode_filter(FILTER_BILINEAR);
                    break;
                case MATERIAL_FLAT_COLOR:
                    rdpq_mode_combiner(RDPQ_COMBINER_SHADE);
                    break;
                }
                rdpq_mode_fog(RDPQ_FOG_STANDARD);
            } else {
                switch (mat->type) {
                case MATERIAL_TEXTURED:
                    rdpq_mode_combiner(RDPQ_COMBINER_TEX_FLAT);
                    rdpq_mode_persp(true);
                    rdpq_mode_filter(FILTER_BILINEAR);
                    break;
                case MATERIAL_FLAT_COLOR:
                    rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
                    break;
                }
            }

            if (mat->alpha_cutout) {
                rdpq_mode_alphacompare(1);
            }

            last_mode_key = mode_key;
            resident_slot = -1;   // the mode reset also cleared the sprite's mode bits
        }

        // Planar groups (cube faces, pillar sides) are culled and lit once,
        // exactly: the camera is either in front of the group's plane or not.
        // Curved groups (sphere bands) face every way at once, so they are
        // culled by screen winding and lit per triangle below (D3, D24).
        bool planar = group->planar;
        float shade[3] = {0, 0, 0};   // lit colour 0..1 (shade RGB when fogged)
        if (planar) {
            PROF_BEGIN(PROF_MESH_LIGHT);
            float world_pos[3], nrm[3];
            model_point(model, group->center, world_pos);
            model_normal(cof, group->normal, nrm);
            bool culled = backface_cull &&
                (nrm[0] * (cam_pos[0] - world_pos[0]) +
                 nrm[1] * (cam_pos[1] - world_pos[1]) +
                 nrm[2] * (cam_pos[2] - world_pos[2])) <= 0.0f;
            if (!culled) {
                light_material(mat, light, nrm, view_dir, world_pos, use_fog, shade);
            }
            PROF_END(PROF_MESH_LIGHT);
            if (culled) { STATS_INC(groups_culled_backface); continue; }
        }

        // Upload the texture only for groups that survive the cull (D4), and
        // only when it is not already in TMEM: consecutive faces of one draw
        // that share a texture reuse the upload (every upload also runs ~7 KB
        // of libdragon code between triangle batches, D25).
        if (textured && mat->texture_slot >= 0 &&
            mat->texture_slot != resident_slot) {
            texture_upload(mat->texture_slot, TILE0);
            resident_slot = mat->texture_slot;
        }
        STATS_INC(groups_drawn);

        // Select triangle format for this group
        const rdpq_trifmt_t *trifmt;
        if (use_fog) {
            trifmt = textured ? &TRIFMT_ZBUF_SHADE_TEX : &TRIFMT_ZBUF_SHADE;
        } else {
            // Flat materials must not use a textured format: the combiner
            // ignores TEX0, and the RDP validator flags it (roadmap defect D2).
            trifmt = textured ? &TRIFMT_ZBUF_TEX : &TRIFMT_ZBUF;
        }

        // Transform the group's vertices once (the vertex cache), then draw
        // its triangles from the records
        const int vstart = group->vertex_start;
        const int stride = use_fog ? (textured ? 12 : 8) : (textured ? 8 : 4);
        PROF_BEGIN(PROF_MESH_TRIS);
#if ENGINE_DEBUG
        if (!refill)
#endif
        fill_records(mesh_vcache, verts + vstart, NULL, group->vertex_count, &mvp, stride,
                     use_fog, textured);
        for (int i = first; i < end; i += 3) {
            int a, b, c;
#if ENGINE_DEBUG
            if (refill) {
                // No reuse (measurement): this triangle's corners only, as before S3
                fill_records(mesh_vcache, verts, &indices[i], 3, &mvp, stride, use_fog, textured);
                a = 0; b = 1; c = 2;
            } else
#endif
            {
                a = indices[i] - vstart;
                b = indices[i + 1] - vstart;
                c = indices[i + 2] - vstart;
            }

            // Rejected when a corner is behind the near plane or off the guard
            // band; counted by the first such corner, as the per-corner
            // transform did
            int fa = mesh_vflag[a], fb = mesh_vflag[b], fc = mesh_vflag[c];
            if (fa | fb | fc) {
                int f = fa ? fa : (fb ? fb : fc);
                if (f == VF_NEAR) STATS_INC(tris_rejected_near);
                else              STATS_INC(tris_rejected_guard);
                continue;
            }
            float *ra = &mesh_vcache[a * stride];
            float *rb = &mesh_vcache[b * stride];
            float *rc = &mesh_vcache[c * stride];

            if (!planar) {
                // Exact per-triangle back-face test on the projected winding
                if (backface_cull && mesh_screen_area2(ra, rb, rc) >= 0.0f) {
                    STATS_INC(tris_culled_backface);
                    continue;
                }
                // Flat-shade this triangle with the average of its vertex normals
                PROF_BEGIN(PROF_MESH_LIGHT);
                const MeshVertex *tri_verts[3] = {
                    &verts[indices[i]], &verts[indices[i + 1]], &verts[indices[i + 2]],
                };
                float n_obj[3] ENGINE_NOINIT, c_obj[3] ENGINE_NOINIT;
                float nrm[3] ENGINE_NOINIT, world_pos[3] ENGINE_NOINIT;
                for (int k = 0; k < 3; k++) {
                    n_obj[k] = tri_verts[0]->normal[k] + tri_verts[1]->normal[k] +
                               tri_verts[2]->normal[k];
                    c_obj[k] = (tri_verts[0]->position[k] + tri_verts[1]->position[k] +
                                tri_verts[2]->position[k]) * (1.0f / 3.0f);
                }
                model_normal(cof, n_obj, nrm);
                model_point(model, c_obj, world_pos);
                light_material(mat, light, nrm, view_dir, world_pos, use_fog, shade);
                PROF_END(PROF_MESH_LIGHT);
            }

            if (use_fog) {
                // The lit colour into the shade channels (per group, or this
                // triangle's for curved groups); A is the corner's fog
                ra[3] = rb[3] = rc[3] = shade[0];
                ra[4] = rb[4] = rc[4] = shade[1];
                ra[5] = rb[5] = rc[5] = shade[2];
            }

#if ENGINE_DEBUG
            if (skip) {
                submit_sink(ra, rb, rc);
                total_tris++;
                continue;
            }
#endif
            rdpq_triangle(trifmt, ra, rb, rc);
            total_tris++;
        }
        PROF_END(PROF_MESH_TRIS);
    }

    STATS_ADD(tris_mesh, total_tris);
}

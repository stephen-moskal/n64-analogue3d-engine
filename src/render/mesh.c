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
#include "../engine/engine.h"       // engine_framebuffer(): the order check's frame
static bool skip_submit;
static bool no_reuse;
static bool world_light;
void mesh_debug_set_skip_submit(bool skip) { skip_submit = skip; }
void mesh_debug_set_no_reuse(bool on) { no_reuse = on; }
void mesh_debug_set_world_light(bool on) { world_light = on; }
static bool ordered_list;                // mesh_debug_set_ordered(): the order check trusts the draws
void mesh_debug_set_ordered(bool on) { ordered_list = on; }
#define MESH_WORLD_LIGHT world_light

// Stands in for rdpq_triangle() when submission is skipped: noipa makes the
// compiler assume it reads all three corners, so their transform stays
static ENGINE_HOT __attribute__((noipa)) void submit_sink(const float *a, const float *b,
                                                           const float *c) {
    (void)a; (void)b; (void)c;
}
#else
void mesh_debug_set_skip_submit(bool skip) { (void)skip; }
void mesh_debug_set_no_reuse(bool on) { (void)on; }
void mesh_debug_set_world_light(bool on) { (void)on; }
void mesh_debug_set_ordered(bool on) { (void)on; }
#define MESH_WORLD_LIGHT false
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
// same triangles bit for bit. Shaded records (use_fog: fog, or a smooth
// group) get A here and R G B from the triangle loop or shade_records(). A
// rejected vertex is flagged and its record left incomplete.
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

// The shading override (mesh.h), read once per draw
static uint8_t shading_override;
void mesh_set_shading_override(MeshShadingOverride mode) { shading_override = (uint8_t)mode; }
MeshShadingOverride mesh_get_shading_override(void) { return (MeshShadingOverride)shading_override; }

// model_point(), model_normal() and light_material() are called, not inlined,
// since Phase 3 S5: each had two copies in mesh_draw (planar groups, curved
// triangles), and the bytes went to the smooth path (the mesh phase's I-cache
// budget, engine/hot_text.ld). The results are the same bit for bit, though
// libdragon's n64.mk builds with -ffast-math -ftrapping-math
// -fno-associative-math, which leaves reciprocal math on: no reassociation
// (each sum and product keeps its order), the VR4300 has no fused
// multiply-add to contract into, and every division here is either the only
// one by its divisor (model_normal's 1 / len) or by a constant (the / 255.0f,
// rewritten to a multiply the same way inlined or not). Several divisions by
// one variable are the risk: inlined beside other code, GCC may share one
// reciprocal among them, and the rounding then depends on where the code sits.

// Local point -> world (model is column-major: m[col][row])
static ENGINE_HOT __attribute__((noinline)) void model_point(const mat4_t *m, const float p[3],
                                                             float out[3]) {
    for (int r = 0; r < 3; r++) {
        out[r] = m->m[0][r] * p[0] + m->m[1][r] * p[1] + m->m[2][r] * p[2] + m->m[3][r];
    }
}

// Local normal -> world unit normal through the normal (cofactor) matrix
// from mesh_normal_matrix(), so non-uniform scale keeps normals
// perpendicular to their faces.
static ENGINE_HOT __attribute__((noinline)) void model_normal(const float cof[3][3], const float n[3],
                                                              float out[3]) {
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
static ENGINE_HOT __attribute__((noinline)) void light_material(const Material *mat,
                                  const LightConfig *light, float nrm[3], float view_dir[3],
                                  const float world_pos[3], bool use_fog, float shade[3]) {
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

// Smooth groups (Gouraud, Phase 3 S5): each vertex's light (lighting_vertex()
// in the draw's lighting space) clamped to 0..1, as lighting_calculate()
// clamps it (a negative value, from a negative light or ambient colour, would
// spill into the neighbouring channel when rdpq packs the shade colour),
// times the material's base colour into its record's shade R G B, after
// fill_records() (verts[0..n), or verts[idx[0..n)] in the no-reuse
// measurement). In world space each normal and position is transformed
// first, as the flat path does. Both variants come from this one body.
static inline __attribute__((always_inline)) float shade_unit(float x) {
    return x > 0.0f ? (x < 1.0f ? x : 1.0f) : 0.0f;
}

static inline __attribute__((always_inline)) void shade_loop(
        const LightVertex *lv, const Material *mat, const MeshVertex *verts,
        const uint16_t *idx, int n, bool world) {
    float *restrict rec = mesh_vcache + 3;              // R G B of the first record
    const int stride = mat->type == MATERIAL_TEXTURED ? 12 : 8;
    const float t0 = mat->base_color[0] * (1.0f / 255.0f);
    const float t1 = mat->base_color[1] * (1.0f / 255.0f);
    const float t2 = mat->base_color[2] * (1.0f / 255.0f);
    for (int k = 0; k < n; k++, rec += stride) {
        const MeshVertex *mv = idx ? &verts[idx[k]] : &verts[k];
        const float *nrm = mv->normal, *pos = mv->position;
        float wn[3] ENGINE_NOINIT, wp[3] ENGINE_NOINIT, lit[3] ENGINE_NOINIT;
        if (world) {
            model_normal(lv->cof, nrm, wn);
            model_point(lv->model, pos, wp);
            nrm = wn;
            pos = wp;
        }
        lighting_vertex(lv, nrm, pos, lit);
        rec[0] = shade_unit(lit[0]) * t0;
        rec[1] = shade_unit(lit[1]) * t1;
        rec[2] = shade_unit(lit[2]) * t2;
    }
}

// Not ENGINE_HOT: it runs at a draw's first smooth group, to set the lighting
// space up, for every smooth group in world space (a non-uniform scale, shear
// or mirror: rare) and for the no-reuse measurement's corners (idx). Returns
// whether it shaded the records.
static __attribute__((noinline)) bool shade_records_cold(
        LightVertex *lv, const Material *mat, const MeshVertex *verts,
        const uint16_t *idx, int n) {
    if (lv->space == LIGHT_SPACE_NONE) lighting_vertex_setup(lv, !MESH_WORLD_LIGHT);
    if (lv->space == LIGHT_SPACE_WORLD) shade_loop(lv, mat, verts, idx, n, true);
    else if (idx)                       shade_loop(lv, mat, verts, idx, n, false);
    else                                return false;
    return true;
}

// Translucent materials (Phase 3 S8): the opaque combiners' colour, and as
// alpha the material's opacity from the env colour, times the texel's alpha
// for textures (a cut-out texel blends to nothing). The shaded ones read
// shade RGB only: with fog, shade alpha is the fog factor.
#define COMBINER_FLAT_ALPHA      RDPQ_COMBINER1((0,0,0,PRIM),     (0,0,0,ENV))
#define COMBINER_SHADE_ALPHA     RDPQ_COMBINER1((0,0,0,SHADE),    (0,0,0,ENV))
#define COMBINER_TEX_FLAT_ALPHA  RDPQ_COMBINER1((TEX0,0,PRIM,0),  (TEX0,0,ENV,0))
#define COMBINER_TEX_SHADE_ALPHA RDPQ_COMBINER1((TEX0,0,SHADE,0), (TEX0,0,ENV,0))

#if ENGINE_DEBUG
// Debug check of the draw order (Phase 3 S8), at every translucent group:
// within a frame (one framebuffer, one camera) translucent draws must follow
// every opaque one and come back to front. A translucent object drawn by a
// path that does not order it (a table never given to draw_order_table(), a
// draw outside the scene's object list) or an order computed once while the
// camera moves draws wrong without any error, so each is logged, once. The
// key is the view depth of the model's translation, as the sorts' is of the
// object's position (the camera's own term left out: one frame, one camera).
// What it cannot see: an object whose key is not its model's translation
// (SceneObject.sort_offset, an on_draw that draws away from obj->position),
// so the depth comparison is off while the scene's own ordered list draws
// (mesh_debug_set_ordered()); the order of groups within one mesh; a
// translucent object followed only by opaque draws (no later translucent
// draw to compare with).
static void check_translucent_order(const LightVertex *lv) {
    static const void *frame;
    static float last_key, last_dir[3];
    static uint32_t last_visible;
    static bool told_opaque, told_order;
    const void *fb = engine_framebuffer();
    const uint32_t visible = g_stats_cur.mesh_draws - g_stats_cur.mesh_culled_frustum;
    const float *t = lv->model->m[3];
    const float key = t[0] * lv->view_dir[0] + t[1] * lv->view_dir[1] + t[2] * lv->view_dir[2];
    const bool same = fb && fb == frame && lv->view_dir[0] == last_dir[0] &&
                      lv->view_dir[1] == last_dir[1] && lv->view_dir[2] == last_dir[2];
    if (same && visible != last_visible) {      // the next draw (groups of one draw share the count)
        if (visible > last_visible + 1 && !told_opaque) {
            debugf("mesh_draw: an opaque mesh was drawn between two translucent ones: order the draws with "
                   "draw_order_table() or SceneObject.mesh (docs/RENDERING.md, \"Transparency\")\n");
            told_opaque = true;
        }
        if (!ordered_list && key > last_key + MESH_ORDER_CHECK_SLACK && !told_order) {
            debugf("mesh_draw: translucent meshes drawn front to back (view depth %.1f after %.1f): sort them "
                   "every frame the camera or they move (docs/RENDERING.md, \"Transparency\")\n",
                   (double)key, (double)last_key);
            told_order = true;
        }
    }
    frame = fb;
    last_key = key;
    for (int k = 0; k < 3; k++) last_dir[k] = lv->view_dir[k];
    last_visible = visible;
}
#endif

// Not ENGINE_HOT: the mode of a translucent or decal group (Phase 3 S8), set
// where mesh_draw()'s inline block sets an opaque group's. The mesh phase has
// no room for a second block; a draw pays this call only at such a group.
// Translucent: blended (MESH_TRANSLUCENT_BLENDER), Z read without Z write;
// with fog the blender's two passes need the 2-cycle mode (fog, then the
// blend). Alpha compare is left off: a texel of alpha 0 already blends to
// nothing, no Z is written, and in 2-cycle mode the RDP's alpha compare is
// unreliable. Decal: MESH_DECAL_ZMODE, otherwise as opaque. The MESH_* modes
// are in mesh.h.
static __attribute__((noinline)) void set_mode_special(const Material *mat, bool smooth, bool use_fog,
                                                       const LightVertex *lv) {
    const bool textured = mat->type == MATERIAL_TEXTURED;
    const bool shaded = use_fog || smooth;
    const bool blend = mat->transparency != 0;
    const bool decal = (mat->flags & MATERIAL_DECAL) != 0;
#if ENGINE_DEBUG
    if (blend) check_translucent_order(lv);
#else
    (void)lv;
#endif
    rdpq_set_mode_standard();
    STATS_INC(mode_changes);
    rdpq_mode_zbuf(true, (!blend || MESH_TRANSLUCENT_Z_WRITE) && (!decal || MESH_DECAL_Z_WRITE));
    if (blend) {
        if (textured) rdpq_mode_combiner(shaded ? COMBINER_TEX_SHADE_ALPHA : COMBINER_TEX_FLAT_ALPHA);
        else          rdpq_mode_combiner(shaded ? COMBINER_SHADE_ALPHA : COMBINER_FLAT_ALPHA);
        rdpq_mode_blender(MESH_TRANSLUCENT_BLENDER);
        rdpq_set_env_color(RGBA32(0, 0, 0, material_opacity(mat)));
    } else {
        if (textured) rdpq_mode_combiner(shaded ? RDPQ_COMBINER_TEX_SHADE : RDPQ_COMBINER_TEX_FLAT);
        else          rdpq_mode_combiner(shaded ? RDPQ_COMBINER_SHADE : RDPQ_COMBINER_FLAT);
        if (mat->alpha_cutout) rdpq_mode_alphacompare(1);
    }
    if (textured) {
        rdpq_mode_persp(true);
        rdpq_mode_filter(FILTER_BILINEAR);
    }
    if (use_fog) rdpq_mode_fog(RDPQ_FOG_STANDARD);
    if (decal) {
        // libdragon marks rdpq_mode_zmode() preview (each use warns): the decal
        // Z mode is stable RDP hardware, so the warning is silenced here alone
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
        rdpq_mode_zmode(MESH_DECAL_ZMODE);
#pragma GCC diagnostic pop
    }
}

static ENGINE_HOT __attribute__((noinline)) void shade_records(
        LightVertex *lv, const Material *mat, const MeshVertex *verts,
        const uint16_t *idx, int n) {
    PROF_BEGIN(PROF_MESH_LIGHT);
    if ((lv->space == LIGHT_SPACE_OBJECT && !idx) || !shade_records_cold(lv, mat, verts, idx, n))
        shade_loop(lv, mat, verts, NULL, n, false);
    PROF_END(PROF_MESH_LIGHT);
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

    // The world bounding sphere, the normal matrix and the view direction are
    // kept in the inputs of the smooth materials' per-vertex lighting
    // (Phase 3 S5), which is set up at the draw's first smooth group
    LightVertex lv ENGINE_NOINIT;

    // 1. Frustum cull with the world-space bounding sphere
    PROF_BEGIN(PROF_MESH_CULL);
    mesh_world_sphere(&d->bound_center, d->bound_radius, model, &lv.center, &lv.radius);

    bool visible = camera_sphere_visible(cam, &lv.center, lv.radius);
    PROF_END(PROF_MESH_CULL);
    if (!visible) {
        STATS_INC(mesh_culled_frustum);
        return;
    }

    // 2. Build MVP = VP * Model, and the normal matrix (both written whole)
    mat4_t mvp ENGINE_NOINIT;
    mat4_mul(&mvp, &cam->vp, model);
    float (*const cof)[3] = lv.cof;
    mesh_normal_matrix(model, cof);

    // 3. View direction (for lighting) and camera position (for culling)
    float *const view_dir = lv.view_dir;
    view_dir[0] = cam->view_dir.x; view_dir[1] = cam->view_dir.y; view_dir[2] = cam->view_dir.z;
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

    // Smooth materials (Phase 3 S5) unless the override says flat
    const bool all_flat = shading_override == MESH_SHADING_FLAT;
    lv.cfg = light;
    lv.model = model;
    lv.space = LIGHT_SPACE_NONE;

    // 5. Set the RDP mode only when the material type, alpha cutout,
    //    shading, transparency or decal flag changes. rdpq_set_mode_standard()
    //    clears alpha compare, so a material without cutout never inherits it
    //    from the previous one (roadmap defect D5). Translucent and decal
    //    groups (key 8 and up, Phase 3 S8) set theirs in set_mode_special().
    int last_mode_key = -1;
    int resident_slot = -1;   // texture slot bound since the last mode reset

    for (int g = 0; g < group_count; g++) {
        const MeshFaceGroup *group = &groups[g];
        if (group->index_count == 0) continue;
        const int first = group->index_start;
        const int end = first + group->index_count;

        // A copy on the stack: curved groups read it every triangle
        const Material mat_copy = materials[group->material_index];
        const Material *mat = &mat_copy;
        const bool textured = (mat->type == MATERIAL_TEXTURED);
        // Smooth: lit per vertex into the shade channels, so the shaded
        // combiners and triangle formats, fogged or not
        const bool smooth = mat->shading == MATERIAL_SHADE_SMOOTH && !all_flat;
        const bool shaded = use_fog || smooth;

        int mode_key = (int)mat->type * 2 + (mat->alpha_cutout ? 1 : 0) + (smooth ? 4 : 0) +
                       ((mat->transparency | mat->flags << 8) << 3);
        if (mode_key >= 8 && mode_key != last_mode_key) {
            set_mode_special(mat, smooth, use_fog, &lv);
            last_mode_key = mode_key;
            resident_slot = -1;
        } else if (mode_key != last_mode_key) {
            rdpq_set_mode_standard();
            STATS_INC(mode_changes);
            rdpq_mode_zbuf(true, true);

            if (shaded) {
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
                if (use_fog) rdpq_mode_fog(RDPQ_FOG_STANDARD);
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
            resident_slot = -1;   // the mode reset also cleared a palette's TLUT mode
        }

        // Planar groups (cube faces, pillar sides) are culled and lit once,
        // exactly: the camera is either in front of the group's plane or not.
        // Curved groups (sphere bands) face every way at once, so they are
        // culled by screen winding and lit per triangle below (D3, D24).
        bool planar = group->planar;
        float shade[3] = {0, 0, 0};   // lit colour 0..1 (shade RGB when fogged)
        if (planar) {
            PROF_BEGIN(PROF_MESH_LIGHT);
            float world_pos[3] ENGINE_NOINIT, nrm[3] ENGINE_NOINIT;
            model_point(model, group->center, world_pos);
            model_normal(cof, group->normal, nrm);
            bool culled = backface_cull &&
                (nrm[0] * (cam_pos[0] - world_pos[0]) +
                 nrm[1] * (cam_pos[1] - world_pos[1]) +
                 nrm[2] * (cam_pos[2] - world_pos[2])) <= 0.0f;
            if (!culled && !smooth) {
                light_material(mat, light, nrm, view_dir, world_pos, use_fog, shade);
            }
            PROF_END(PROF_MESH_LIGHT);
            if (culled) { STATS_INC(groups_culled_backface); continue; }
        }

        // Bind the texture only for groups that survive the cull (D4), and
        // only when the group before bound another: the TMEM owner
        // (texture.c, tmem.h) loads it only when it is not resident, which
        // keeps libdragon's ~7 KB of upload code out from between triangle
        // batches (D25, Phase 3 S6).
        if (textured && mat->texture_slot >= 0 &&
            mat->texture_slot != resident_slot) {
            texture_bind(mat->texture_slot, resident_slot);
            resident_slot = mat->texture_slot;
        }
        STATS_INC(groups_drawn);

        // Select triangle format for this group
        const rdpq_trifmt_t *trifmt;
        if (shaded) {
            trifmt = textured ? &TRIFMT_ZBUF_SHADE_TEX : &TRIFMT_ZBUF_SHADE;
        } else {
            // Flat materials must not use a textured format: the combiner
            // ignores TEX0, and the RDP validator flags it (roadmap defect D2).
            trifmt = textured ? &TRIFMT_ZBUF_TEX : &TRIFMT_ZBUF;
        }

        // Transform the group's vertices once (the vertex cache), then draw
        // its triangles from the records. A smooth group's records have the
        // shaded layout with fog off too: fill_records() writes A = 1 -
        // fog_calculate_factor(w), which is 1 while fog is off, and
        // shade_records() the lit R G B. (Skipping that call per vertex
        // without fog cost 32 bytes of the debug build's mesh phase: not
        // taken.)
        const int vstart = group->vertex_start;
        const int stride = shaded ? (textured ? 12 : 8) : (textured ? 8 : 4);
        PROF_BEGIN(PROF_MESH_TRIS);
#if ENGINE_DEBUG
        if (!refill)
#endif
        {
            fill_records(mesh_vcache, verts + vstart, NULL, group->vertex_count, &mvp, stride,
                         shaded, textured);
            if (smooth) shade_records(&lv, mat, verts + vstart, NULL, group->vertex_count);
        }
        for (int i = first; i < end; i += 3) {
            int a, b, c;
#if ENGINE_DEBUG
            if (refill) {
                // No reuse (measurement): this triangle's corners only, as before S3
                fill_records(mesh_vcache, verts, &indices[i], 3, &mvp, stride, shaded, textured);
                if (smooth) shade_records(&lv, mat, verts, &indices[i], 3);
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
            }
            if (!planar && !smooth) {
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

            if (use_fog && !smooth) {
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

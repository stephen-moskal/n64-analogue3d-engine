#include "billboard.h"
#include "mesh.h"
#include "texture.h"
#include <math.h>
#include <string.h>

// Shared unit quad mesh: 4 vertices, 2 triangles, 1 textured material.
// billboard_draw() swaps texture_slot and base_color per instance
// (mesh_set_material) before calling mesh_draw(), so the mesh is declared
// non-const.
static Mesh bb_mesh;
static bool bb_ready = false;

// The texture coordinates the quad spans now: a static billboard's whole
// texture, 0..w x 0..h (F37), or an animated one's frame in its sheet, inset
// by half a texel (anim_rect_uv(), Phase 3 S7b). Each draw rewrites them when
// its own differ from the draw before.
static float bb_uv_s0, bb_uv_t0, bb_uv_s1, bb_uv_t1;

// The quad's corners at u = s0 or s1, v = t0 or t1 (texels: libdragon's
// texture coordinates), from each vertex's position, so the order
// mesh_finalize() keeps does not matter. The finalized vertices are only read
// by the CPU, in mesh_draw(), so rewriting them between draws is safe while
// frames before are still queued (mesh.h).
static void set_uv_rect(float s0, float t0, float s1, float t1) {
    for (int i = 0; i < bb_mesh.vertex_count; i++) {
        MeshVertex *v = &bb_mesh.vertices[i];
        v->uv[0] = v->position[0] > 0.0f ? s1 : s0;
        v->uv[1] = v->position[1] < 0.0f ? t1 : t0;
    }
    bb_uv_s0 = s0;
    bb_uv_t0 = t0;
    bb_uv_s1 = s1;
    bb_uv_t1 = t1;
}

static void use_uv_rect(float s0, float t0, float s1, float t1) {
    if (s0 != bb_uv_s0 || t0 != bb_uv_t0 || s1 != bb_uv_s1 || t1 != bb_uv_t1) set_uv_rect(s0, t0, s1, t1);
}

void billboard_init(void) {
    if (bb_ready) return;

    mesh_init(&bb_mesh);
    bb_mesh.backface_cull = false;  // Both sides visible (camera always faces front)

    // Single textured material (slot overridden per-draw)
    int mat = mesh_add_material(&bb_mesh, (Material){
        .type = MATERIAL_TEXTURED,
        .texture_slot = 0,
        .base_color = {255, 255, 255},
        .alpha_cutout = true,
    });

    mesh_begin_group(&bb_mesh, mat);

    // Unit quad centered on origin, in XY plane, facing +Z. Its texture
    // coordinates are set below, in texels (libdragon's, not 0-1)

    // Vertices: bottom-left, bottom-right, top-right, top-left
    static const float corner[4][2] = {{-0.5f, -0.5f}, {0.5f, -0.5f}, {0.5f, 0.5f}, {-0.5f, 0.5f}};
    for (int i = 0; i < 4; i++) {
        mesh_add_vertex(&bb_mesh, (MeshVertex){
            .position = {corner[i][0], corner[i][1], 0.0f},
            .normal   = {0.0f, 0.0f, 1.0f},
        });
    }

    mesh_add_triangle(&bb_mesh, 0, 1, 2);
    mesh_add_triangle(&bb_mesh, 0, 2, 3);

    mesh_end_group(&bb_mesh);
    mesh_finalize(&bb_mesh);
    set_uv_rect(0, 0, TEX_SIZE_DEFAULT, TEX_SIZE_DEFAULT);

    bb_ready = true;
}

void billboard_cleanup(void) {
    if (!bb_ready) return;
    mesh_cleanup(&bb_mesh);
    bb_ready = false;
}

void billboard_draw(SceneObject *obj, const Camera *cam, const LightConfig *light) {
    const BillboardData *data = (const BillboardData *)obj->data;
    if (!data) return;
    billboard_draw_at(data, &obj->position, cam, light);
}

void billboard_draw_at(const BillboardData *data, const vec3_t *position, const Camera *cam,
                       const LightConfig *light) {
    if (!bb_ready) return;

    // An animated billboard (Phase 3 S7b): the player's frame of its sheet.
    // A sheet that fits TMEM whole is bound whole and the texture coordinates
    // pick the frame; a larger one is bound a part at a time, this frame
    // (texture_select_part: the TMEM owner loads it unless a draw before
    // left it resident)
    int slot = data->texture_slot;
    AnimRect frame = {0, 0, 0, 0};
    if (data->anim) {
        const AnimTexture *at = data->sheet;
        if (!anim_texture_ready(at)) return;                // not loaded: nothing to show
        assertf(data->anim->sheet == &at->sheet, "billboard: its player plays another sheet than its AnimTexture's");
        frame = anim_sprite_rect(data->anim);
        if (frame.s1 <= frame.s0 || frame.t1 <= frame.t0) return;   // an empty sheet: no frame
        slot = at->slot;
        if (!at->whole) texture_select_part(slot, frame.s0, frame.t0, frame.s1, frame.t1);
    } else if (!texture_slot_loaded(slot)) {
        return;                                             // no texture (TEX_SLOT_NONE, or empty): nothing to show
    }

    // Build billboard model matrix:
    // Columns = [right * width, up * height, forward, position]

    vec3_t pos = *position;

    // Direction from billboard to camera (used to orient the quad)
    vec3_t to_cam = vec3_sub(&cam->position, &pos);

    vec3_t right, up, forward;
    vec3_t world_up = {0.0f, 1.0f, 0.0f};

    if (data->mode == BILLBOARD_CYLINDRICAL) {
        // Cylindrical: only rotate around Y axis
        // Project to_cam onto XZ plane
        vec3_t to_cam_xz = {to_cam.x, 0.0f, to_cam.z};
        float len_xz = vec3_length(&to_cam_xz);
        if (len_xz < 0.001f) {
            // Camera directly above — fallback forward
            forward = (vec3_t){0.0f, 0.0f, 1.0f};
        } else {
            forward = vec3_scale(&to_cam_xz, 1.0f / len_xz);
        }
        up = world_up;
        right = vec3_cross(&up, &forward);
        // right should already be normalized (up and forward are unit, perpendicular in XZ)
    } else {
        // Spherical: fully face camera
        float len = vec3_length(&to_cam);
        if (len < 0.001f) {
            forward = (vec3_t){0.0f, 0.0f, 1.0f};
        } else {
            forward = vec3_scale(&to_cam, 1.0f / len);
        }

        // Compute right = cross(world_up, forward)
        right = vec3_cross(&world_up, &forward);
        float right_len = vec3_length(&right);
        if (right_len < 0.001f) {
            // Camera directly above/below — fallback right
            right = (vec3_t){1.0f, 0.0f, 0.0f};
        } else {
            right = vec3_scale(&right, 1.0f / right_len);
        }

        // Recompute up = cross(forward, right) for orthogonal basis
        up = vec3_cross(&forward, &right);
    }

    // Scale right/up by billboard dimensions
    vec3_t scaled_right = vec3_scale(&right, data->width);
    vec3_t scaled_up    = vec3_scale(&up, data->height);

    // Build column-major 4x4 model matrix
    mat4_t model;
    memset(&model, 0, sizeof(mat4_t));

    // Column 0: right * width
    model.m[0][0] = scaled_right.x;
    model.m[0][1] = scaled_right.y;
    model.m[0][2] = scaled_right.z;

    // Column 1: up * height
    model.m[1][0] = scaled_up.x;
    model.m[1][1] = scaled_up.y;
    model.m[1][2] = scaled_up.z;

    // Column 2: forward (normal direction, unit scale)
    model.m[2][0] = forward.x;
    model.m[2][1] = forward.y;
    model.m[2][2] = forward.z;

    // Column 3: position
    model.m[3][0] = pos.x;
    model.m[3][1] = pos.y;
    model.m[3][2] = pos.z;
    model.m[3][3] = 1.0f;

    // Override shared mesh material for this instance (mesh_set_material:
    // mesh_draw reads the finalized copy)
    Material mat = bb_mesh.materials[0];
    mat.texture_slot = slot;
    mat.base_color[0] = data->color[0];
    mat.base_color[1] = data->color[1];
    mat.base_color[2] = data->color[2];
    mesh_set_material(&bb_mesh, 0, mat);

    // Texture coordinates: the frame's texels in its sheet, or the whole of a
    // static billboard's texture (its slot holds one: checked above)
    int w, h;
    if (data->anim) {
        AnimUV uv = anim_rect_uv(frame);                    // inset half a texel: no texel of the next frame
        use_uv_rect(uv.s0, uv.t0, uv.s1, uv.t1);
    } else if (texture_slot_size(slot, &w, &h)) {
        use_uv_rect(0.0f, 0.0f, (float)w, (float)h);
    }

    mesh_draw(&bb_mesh, &model, cam, light);
}

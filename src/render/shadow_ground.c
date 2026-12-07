// Shadows on ground other than the floor plane (shadow_ground.h; docs/LIGHTING.md,
// "Shadows on other ground"). Cold code, in a file of its own: shadow.c's code
// is pinned by object file name (src/engine/hot_text.ld), so nothing here may
// join it, and a game that never calls these links none of it. The blob's
// arithmetic is shadow_ground_calc.h's (pure, host-tested); the projection of a
// mesh stays shadow.c's pinned shadow_draw_projected(), given a plane at
// another height. The blended pass (Phase 4 SH1) is shadow_ground_blend.c's; the
// scene-level loop here reaches its form only through ShadowBlend.casters.

#include "shadow_ground.h"
#include "shadow_ground_int.h"
#include "../scene/scene.h"
#include "../collision/walker.h"
#include "../debug/stats.h"
#include "../debug/profiler.h"
#include "../engine/engine_config.h"
#include "../engine/hot.h"            // ENGINE_NOINIT only: nothing here is pinned
#include <math.h>

static const ShadowGroundConfig ground_defaults = {SHADOW_GROUND_CONFIG_DEFAULT_FIELDS};

bool shadow_ground_world(const void *world, uint16_t mask, float x, float z, float below_y, ShadowGround *out) {
    if (!world) return false;
    const WalkerDef def = WALKER_DEF(.mask = mask);
    WalkerGround g;
    if (!walker_ground(&def, world, x, z, below_y, &g)) return false;
    out->point = (vec3_t){x, g.y, z};
    out->normal = g.normal;
    return true;
}

#include "shadow_ground_proj.inc"

// A round blob's corners, projected in place (project() reads a corner before
// it writes its screen position over it), then a fan from the first. Out of
// line and with one array, so that the square's path keeps its own small frame
// and the stack under the shadow pass grows no deeper than the projection's
static __attribute__((noinline)) void blob_round(const Camera *cam, const ShadowGround *ground, const float *at,
                                                 int sides, float half_depth) {
    vec3_t q[SHADOW_GROUND_MAX_SIDES] ENGINE_NOINIT;
    // at: centre x, centre z, radius, lift
    if (!shadow_ground_polygon(ground, at[0], at[1], at[2], sides, at[3], q)) return;
    float (*s)[3] = (float (*)[3])q;
    for (int k = 0; k < sides; k++) {
        if (!project(cam, &q[k], half_depth, s[k])) return;     // the whole blob, as the square
    }
    for (int k = 1; k + 1 < sides; k++) rdpq_triangle(&TRIFMT_ZBUF, s[0], s[k], s[k + 1]);
    STATS_ADD(tris_shadow, sides - 2);
}

void shadow_draw_blob_ground(const Camera *cam, const LightConfig *light, const ShadowCaster *caster,
                             const ShadowGround *ground, const ShadowGroundConfig *cfg) {
    const ShadowGroundConfig *c = cfg ? cfg : &ground_defaults;
    // No size (an empty proxy's bound): no blob. shadow_draw_blob() draws a
    // bound of 0 at the full blob_radius instead (its "bound_radius > 0" test)
    if (!shadow_ground_finite(caster->bound_radius) || !(caster->bound_radius > 0.0f)) return;
    const float cx = caster->position.x, cz = caster->position.z;
    float plane_y;
    if (!shadow_ground_plane_y(ground, cx, cz, &plane_y)) return;
    const float scale = shadow_blob_height_scale(caster->position.y - plane_y, SHADOW_BLOB_MAX_HEIGHT, c->shrink);
    if (scale <= 0.0f) return;
    const float half = shadow_blob_half(light->shadow.blob_radius, caster->bound_radius, SHADOW_BLOB_REFERENCE_BOUND) *
                       scale;
    // The depth formula of shadow.c: x * 0.5 + 0.5 + the scene's depth bias
    const float half_depth = 0.5f + light->shadow.depth_bias;
    const int sides = blob_sides(c);
    if (sides > 4) {
        // the centre, the radius (the square's half side: as wide) and the lift
        // through one pointer: blob_round() takes no arguments on the stack
        float at[4] = {cx, cz, half, c->lift};
        blob_round(cam, ground, at, sides, half_depth);
        return;
    }
    // The square, as before the round blob: four corners, two triangles
    vec3_t q[4];
    if (!shadow_ground_quad(ground, cx, cz, half, c->lift, q)) return;
    float s[4][3];
    for (int k = 0; k < 4; k++) {
        if (!project(cam, &q[k], half_depth, s[k])) return;     // the whole blob, as shadow_draw_blob()
    }
    rdpq_triangle(&TRIFMT_ZBUF, s[0], s[1], s[2]);
    rdpq_triangle(&TRIFMT_ZBUF, s[0], s[2], s[3]);
    STATS_ADD(tris_shadow, 2);
}

// The lighting the pinned projection reads, its plane moved. Static rather
// than a local: 216 bytes more of this function's frame would put
// shadow_draw_projected()'s own frame, which its per-vertex loop reads, that
// much lower on the stack's D-cache lines than tools/hot_data.py's model of
// the shadow phase has it (the example's hot_game.py lists this chain)
static LightConfig plane_light;

void shadow_draw_projected_at(const Camera *cam, const LightConfig *light, const ShadowCaster *caster,
                              float plane_y, float lift) {
    if (!shadow_ground_finite(plane_y) || !shadow_ground_finite(lift)) return;
    plane_light = *light;
    plane_light.shadow.floor_y = plane_y;
    plane_light.shadow.offset = light->shadow.offset + lift;
    shadow_draw_projected(cam, &plane_light, caster);
}

int shadow_draw_grounded(const Camera *cam, const LightConfig *light, const ShadowCaster *caster,
                         const ShadowGroundConfig *cfg) {
    const ShadowGroundConfig *c = cfg ? cfg : &ground_defaults;
    const int mode = light->shadow.mode;
    if (mode != SHADOW_BLOB && mode != SHADOW_PROJECTED) return SHADOW_CAST_NONE;
    // A caster of no size (a proxy that did not load: an empty mesh, bound 0)
    // casts nothing here, in either mode, on the floor too
    const vec3_t *at = &caster->position;
    if (!shadow_ground_finite(caster->bound_radius) || !(caster->bound_radius > 0.0f) || !shadow_ground_finite(at->x) ||
        !shadow_ground_finite(at->y) || !shadow_ground_finite(at->z))
        return SHADOW_CAST_NONE;
    // A caster without a mesh has nothing to project: a blob in either mode
    const bool projected = mode == SHADOW_PROJECTED && caster->mesh && caster->model;
    const vec3_t *p = &caster->position;
    ShadowGround g;
    if (c->find && shadow_ground_finite(p->y + c->reach) && c->find(c->ctx, c->mask, p->x, p->z, p->y + c->reach, &g)) {
        if (projected) {
            shadow_draw_projected_at(cam, light, caster, g.point.y, c->lift);
            return SHADOW_CAST_PROJECTED;
        }
        shadow_draw_blob_ground(cam, light, caster, &g, c);
        return SHADOW_CAST_BLOB;
    }
    if (!c->floor_fallback) return SHADOW_CAST_NONE;
    // No ground found: the floor plane, as the scene's own pass draws it
    if (projected) {
        shadow_draw_projected(cam, light, caster);
        return SHADOW_CAST_PROJECTED | SHADOW_CAST_ON_FLOOR;
    }
    shadow_draw_blob(cam, light, caster);
    return SHADOW_CAST_BLOB | SHADOW_CAST_ON_FLOOR;
}

// --- The scene-level casters' loop (shadow_ground_int.h) ---

ShadowGroundedFn shadow_ground_loop_blob;

// scene_shadow_casters()'s choice of casters and their sizes, cold: one
// ground query per caster comes on top of the shadow itself. Drawn by
// shadow_draw_grounded(), or by shadow_ground_loop_blob (the blended form's
// soft blobs, shadow_ground_blend.c). The one loop of both scene-level forms, so
// that only one loop's frame (its matrix) lies over the projection's stack
// whichever runs (examples/t3d/hot_game.py names it: noclone keeps the name)
__attribute__((noinline, noclone)) void shadow_ground_casters_loop(const Scene *scene, const Camera *cam,
                                                                   const LightConfig *light,
                                                                   const ShadowGroundConfig *cfg) {
    const ShadowGroundedFn blob = shadow_ground_loop_blob;
    for (int i = 0; i < scene->object_count; i++) {
        const SceneObject *obj = &scene->objects[i];
        if (!obj->visible || !(obj->flags & SCENE_OBJ_CASTS_SHADOW) || !obj->mesh) continue;
        mat4_t model ENGINE_NOINIT;     // mat4_from_srt() writes all of it: no pattern fill per caster
        mat4_from_srt(&model, &obj->scale, obj->rotation.x, obj->rotation.y, obj->rotation.z, &obj->position);
        const float sx = fabsf(obj->scale.x), sz = fabsf(obj->scale.z);
        const ShadowCaster caster = {
            .mesh = obj->mesh,
            .model = &model,
            .position = obj->position,
            .bound_radius = obj->mesh->bound_radius * (sx > sz ? sx : sz),
        };
        if (blob) blob(cam, light, &caster, cfg);
        else      shadow_draw_grounded(cam, light, &caster, cfg);
    }
}

// A blend that cannot be used: .blend points nowhere (a config filled field
// by field holds the toolchain's 0xFEFEFEFE there), or the blend's .casters is
// no function of the program (between libdragon's __text_start and
// __text_end, libdragon/n64.ld): SHADOW_BLEND() fills it, a blend filled field
// by field holds NULL, the 0xFE pattern or whatever the stack had there. Its
// casters are drawn by the hard loop, as if the config had no blend (never no
// shadows), and debug builds say so once
extern char __text_start[], __text_end[];
static __attribute__((noinline)) void casters_without_blend(const Scene *scene, const Camera *cam,
                                                            const LightConfig *light, const ShadowGroundConfig *cfg) {
#ifndef NDEBUG
    static bool told;
    if (!told) {
        told = true;
        const bool readable = shadow_blend_readable(cfg->blend);
        debugf("shadow_ground: ShadowGroundConfig.blend %p %s: build the config with SHADOW_GROUND_CONFIG() and the "
               "blend with SHADOW_BLEND(); its casters drawn hard (logged once)\n", (const void *)cfg->blend,
               readable ? "has no loop of the program in .casters" : "is no readable ShadowBlend");
    }
#endif
    shadow_ground_casters_loop(scene, cam, light, cfg);
}

void shadow_ground_casters(const Scene *scene, const Camera *cam, const LightConfig *light,
                           const ShadowGroundConfig *cfg) {
    // Blended by the config: the blend's loop, named by SHADOW_BLEND(), so a
    // game that never builds a blend links none of it. Every call here is the
    // function's last: no frame of its own over the loop's (hot_game.py)
    if (cfg && cfg->blend) {
        const ShadowBlend *b = cfg->blend;
        if (shadow_blend_readable(b)) {
            const uintptr_t f = (uintptr_t)b->casters;
            if (f >= (uintptr_t)__text_start && f < (uintptr_t)__text_end && !(f & 3)) {
                b->casters(scene, cam, light, cfg);
                return;
            }
        }
        casters_without_blend(scene, cam, light, cfg);
        return;
    }
    shadow_ground_casters_loop(scene, cam, light, cfg);
}

void shadow_ground_draw_scene(const Scene *scene, const ShadowGroundConfig *cfg) {
    const LightConfig *light = scene_view_light();
    if (light->shadow.mode == SHADOW_OFF) return;
    const Camera *cam = scene_view_camera();
    PROF_BEGIN(PROF_SHADOWS);
    shadow_begin(cam, light);
    shadow_ground_casters(scene, cam, light, cfg);
    shadow_end();
    PROF_END(PROF_SHADOWS);
}

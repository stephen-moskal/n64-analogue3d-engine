// Projected shadows clipped beside the camera (shadow_ground.h, "Long shadows
// beside the camera"; docs/LIGHTING.md "Clipped projection"; Phase 4 SH2).
// shadow.c's pinned projection drops a triangle with a corner behind the
// eye's plane or outside the guard band; this file draws the same shadow
// with such triangles cut (shadow_clip_calc.h), and decides per shadow which
// of the two to use. Cold code in a file of its own, named to sort after
// shadow_ground_blend.c, so that the functions linked before it keep their
// addresses in a game that clips (docs/LIGHTING.md, "Placement"); linked only
// by a game that calls it.

#include "shadow_ground.h"
#include "shadow_ground_int.h"
#include "shadow_clip_calc.h"
#include "../scene/scene.h"
#include "../debug/stats.h"
#include "../debug/profiler.h"
#include "../engine/engine_config.h"
#include "../engine/hot.h"            // ENGINE_NOINIT only: nothing here is pinned
#include <math.h>

static ShadowClipStats clip_stats;

const ShadowClipStats *shadow_clip_stats(void) { return &clip_stats; }

// Static RAM: the cache and the batch below (1.3 KB), nothing else. The
// triangle being cut lives on the clipped call's stack: the release demo built
// with VALLEY_SHADOW had 1.5 KB of .bss before its heap's anchor (D47), past
// which its static RAM takes a whole 8 KB step

// A corner of the shadow: in clip space, the planes it lies outside of, and
// for one inside them all its place on screen (as shadow.c projects it)
typedef struct {
    ShadowClipVert c;
    float          s[3];
    uint8_t        code;            // outcode bits; CORNER_BAD: not finite, or not drawable
} ClipCorner;
#define CORNER_BAD 0x80

// A mesh of at most SHADOW_CLIP_CACHE vertices (shadow proxies are a few
// dozen) has each vertex projected once per call, as the pinned projection
// does: a triangle wholly on screen is then drawn from the cache as the
// pinned code draws it. A larger mesh projects each triangle's three corners
// (about a third more work a triangle). 33 bytes of static RAM a vertex
#ifndef SHADOW_CLIP_CACHE
#define SHADOW_CLIP_CACHE 32
#endif
_Static_assert(SHADOW_CLIP_CACHE >= 1 && SHADOW_CLIP_CACHE <= MESH_MAX_VERTICES,
               "SHADOW_CLIP_CACHE: 1 to MESH_MAX_VERTICES vertices");
static ClipCorner clip_cache[SHADOW_CLIP_CACHE];
static uint8_t    clip_cached[SHADOW_CLIP_CACHE];

// The triangles go to the RDP in batches: the loop that computes them is
// cold code wherever the linker puts it, and interleaved with
// rdpq_triangle() (pinned, src/engine/hot_text.ld) it can share I-cache lines
// with it and refetch both every triangle; the batch's own loop is a few
// instructions. Each a triangle's three screen corners (X Y Z), 36 bytes.
// At least one cut triangle's fan (SHADOW_CLIP_MAX_VERTS - 2: 6)
#ifndef SHADOW_CLIP_BATCH
#define SHADOW_CLIP_BATCH 8
#endif
_Static_assert(SHADOW_CLIP_BATCH >= SHADOW_CLIP_MAX_VERTS - 2 && SHADOW_CLIP_BATCH <= 64,
               "SHADOW_CLIP_BATCH: a cut triangle's fan (SHADOW_CLIP_MAX_VERTS - 2) to 64 triangles");
static float clip_batch[SHADOW_CLIP_BATCH][3][3];
static int   clip_batched;

static __attribute__((noinline)) void batch_flush(void) {
    for (int i = 0; i < clip_batched; i++) rdpq_triangle(&TRIFMT_ZBUF, clip_batch[i][0], clip_batch[i][1], clip_batch[i][2]);
    clip_batched = 0;
}

// A triangle into the batch, which has room for it
static void batch_put(const float *a, const float *b, const float *c) {
    float (*t)[3] = clip_batch[clip_batched++];
    memcpy(t[0], a, sizeof(t[0]));
    memcpy(t[1], b, sizeof(t[1]));
    memcpy(t[2], c, sizeof(t[2]));
}

static void batch_add(const float *a, const float *b, const float *c) {
    if (clip_batched == SHADOW_CLIP_BATCH) batch_flush();
    batch_put(a, b, c);
}

// shadow_clip_to_screen() once in the code for both its callers (a call per
// corner costs less than its copy does in I-cache lines and static RAM)
static __attribute__((noinline)) bool to_screen(const ShadowClipVert *v, float half, float out[3]) {
    return shadow_clip_to_screen(v, half, out);
}

// A triangle cut against the band (gx, gy) into the batch as a fan; how many
// triangles it added (0: nothing left, or a corner not drawable). The caller
// makes room first (a fan is at most SHADOW_CLIP_MAX_VERTS - 2 triangles), so
// nothing here calls the RDP's code. Out of line: the polygon and its corners
// live in this frame (320 bytes in the debug build), gone before the batch goes to
// rdpq_triangle() from the caller's
static __attribute__((noinline)) int cut_into_batch(const ShadowClipVert tri[3], float gx, float gy, float half) {
    ShadowClipVert poly[SHADOW_CLIP_MAX_VERTS] ENGINE_NOINIT;
    float scr[SHADOW_CLIP_MAX_VERTS][3] ENGINE_NOINIT;
    const int n = shadow_clip_triangle(tri, gx, gy, poly);
    if (n < 3) return 0;
    for (int j = 0; j < n; j++) {
        if (!to_screen(&poly[j], half, scr[j])) return 0;
    }
    for (int j = 1; j + 1 < n; j++) batch_put(scr[0], scr[j], scr[j + 1]);
    return n - 2;
}

// A corner, its outcode against the clipped path's band (the cut band: the
// band a triangle is then cut against, shadow_clip_calc.h)
static void corner_make(ClipCorner *k, const mat4_t *m, const float *p, float half, float gx, float gy) {
    const vec3_t local = {p[0], p[1], p[2]};
    vec4_t t;
    mat4_mul_vec3(&t, m, &local);
    k->c = (ShadowClipVert){t.x, t.y, t.z, t.w};
    if (!shadow_clip_vert_finite(&k->c)) {
        k->code = CORNER_BAD;
        return;
    }
    k->code = (uint8_t)shadow_clip_outcode(&k->c, gx, gy);
    if (!k->code && !to_screen(&k->c, half, k->s)) k->code = CORNER_BAD;
}

// The plane a shadow lies on: the height it is projected to (floor_y) and
// that height lifted (the plane drawn: floor_y + offset + lift)
typedef struct {
    float floor_y, sy;
} ClipPlane;

// The shadow's bounding sphere on the plane: the caster's bounding sphere
// moved along the sun, its radius grown by the shear (exact for any length
// of the light's direction: shadow.c's r / ly assumes a unit one). False
// where shadow.c draws nothing (no draw header, a sun too low)
static bool shadow_sphere(const MeshDraw *d, const mat4_t *model, const LightConfig *light, const ClipPlane *p,
                          float c[3], float *r) {
    const float ly = light->direction[1];
    if (!(ly >= SHADOW_CLIP_SUN_Y_MIN)) return false;
    const float kx = light->direction[0] / ly, kz = light->direction[2] / ly;
    vec3_t wc;
    float wr;
    mesh_world_sphere(&d->bound_center, d->bound_radius, model, &wc, &wr);
    c[0] = wc.x - kx * (wc.y - p->floor_y);
    c[1] = p->sy;
    c[2] = wc.z - kz * (wc.y - p->floor_y);
    *r = wr * sqrtf(1.0f + kx * kx + kz * kz);
    return true;
}

// The clipped projection: shadow.c's shadow_draw_projected() with the plane
// p, its triangles cut where they leave the drawable space. The matrix
// M = VP * S * model as there. A triangle whose corners are all on screen is
// drawn as there, its face tested as there (a planar group by its normal, a
// curved group's triangle by its winding on screen); one that needs cutting
// has no winding on screen (a corner behind the eye has none), so a curved
// group's triangle is tested by its own corners before it is cut: their
// cross product under the model's normal matrix against the sun, which is
// what the winding on screen tells of a triangle in front
static __attribute__((noinline)) void projected_clipped(const Camera *cam, const LightConfig *light,
                                                        const ShadowCaster *caster, const ClipPlane *p) {
    clip_stats.clipped++;
    const MeshDraw *d = caster->mesh ? caster->mesh->draw : NULL;
    const mat4_t *model = caster->model;
    if (!d || !model) return;
    float sc[3], sr;
    if (!shadow_sphere(d, model, light, p, sc, &sr)) return;
    const vec3_t centre = {sc[0], sc[1], sc[2]};
    if (!camera_sphere_visible(cam, &centre, sr)) return;
    const float *L = light->direction;
    const float kx = L[0] / L[1], kz = L[2] / L[1];
    const float half = 0.5f + light->shadow.depth_bias;
    const mat4_t S = {{
        {1.0f, 0.0f, 0.0f, 0.0f},
        {-kx,  0.0f, -kz,  0.0f},
        {0.0f, 0.0f, 1.0f, 0.0f},
        {kx * p->floor_y, p->sy, kz * p->floor_y, 1.0f},
    }};
    mat4_t sm ENGINE_NOINIT, m ENGINE_NOINIT;
    mat4_mul(&sm, &S, model);
    mat4_mul(&m, &cam->vp, &sm);
    // The sun in the mesh's own axes through the normal matrix: a local face
    // normal n faces it when n . (cof^T L) > 0, the pinned code's test of a
    // planar group's normal (cof n) . L, three products a triangle
    float cof[3][3] ENGINE_NOINIT;
    mesh_normal_matrix(model, cof);
    float lc[3];
    for (int k = 0; k < 3; k++) lc[k] = cof[k][0] * L[0] + cof[k][1] * L[1] + cof[k][2] * L[2];
    const float gx = SHADOW_CLIP_CUT_GX, gy = SHADOW_CLIP_CUT_GY;
    const bool facing_only = d->backface_cull;
    const float orient = (cam->position.y >= p->sy) ? 1.0f : -1.0f;   // shadow.c's: a camera below the plane flips it
    const MeshVertex *verts = d->vertices;
    const uint16_t *indices = d->indices;
    const bool cache = d->vertex_count <= SHADOW_CLIP_CACHE;
    if (cache) memset(clip_cached, 0, (size_t)d->vertex_count);
    ClipCorner clip_corner[3] ENGINE_NOINIT;    // a larger mesh's triangle
    int drawn = 0, cut = 0;
    for (int g = 0; g < d->group_count; g++) {
        const MeshFaceGroup *group = &d->groups[g];
        if (group->index_count == 0) continue;
        bool per_triangle = facing_only;
        if (facing_only && group->planar) {
            const float *n = group->normal;
            if (!(n[0] * lc[0] + n[1] * lc[1] + n[2] * lc[2] > 0.0f)) continue;   // away from the sun: no shadow
            per_triangle = false;
        }
        for (int i = group->index_start; i < group->index_start + group->index_count; i += 3) {
            const int idx[3] = {indices[i], indices[i + 1], indices[i + 2]};
            const ClipCorner *k[3];
            for (int j = 0; j < 3; j++) {
                const int v = idx[j];
                if (!cache) {
                    corner_make(&clip_corner[j], &m, verts[v].position, half, gx, gy);
                    k[j] = &clip_corner[j];
                    continue;
                }
                if (!clip_cached[v]) {
                    corner_make(&clip_cache[v], &m, verts[v].position, half, gx, gy);
                    clip_cached[v] = 1;
                }
                k[j] = &clip_cache[v];
            }
            const unsigned codes = k[0]->code | k[1]->code | k[2]->code;
            if (codes & CORNER_BAD) continue;
            if (!codes) {
                // Wholly on screen: as the pinned code draws it
                if (per_triangle && orient * mesh_screen_area2(k[0]->s, k[1]->s, k[2]->s) >= 0.0f) continue;
                batch_add(k[0]->s, k[1]->s, k[2]->s);
                drawn++;
                continue;
            }
            if (k[0]->code & k[1]->code & k[2]->code) continue;     // wholly outside one plane
            if (per_triangle) {
                const float *a = verts[idx[0]].position, *b = verts[idx[1]].position, *c = verts[idx[2]].position;
                const float e1[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
                const float e2[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
                const float facing = (e1[1] * e2[2] - e1[2] * e2[1]) * lc[0] + (e1[2] * e2[0] - e1[0] * e2[2]) * lc[1] +
                                     (e1[0] * e2[1] - e1[1] * e2[0]) * lc[2];
                if (!(facing > 0.0f)) continue;
            }
            const ShadowClipVert tri[3] = {k[0]->c, k[1]->c, k[2]->c};
            if (clip_batched > SHADOW_CLIP_BATCH - (SHADOW_CLIP_MAX_VERTS - 2)) batch_flush();   // room for a fan
            const int fan = cut_into_batch(tri, gx, gy, half);
            drawn += fan;
            cut += fan > 0;
        }
    }
    batch_flush();
    clip_stats.cut += (uint32_t)cut;
    clip_stats.triangles += (uint32_t)drawn;
    STATS_ADD(tris_shadow, drawn);
}

void shadow_clip_test_prepare(ShadowClipTest *t, const Camera *cam, const LightConfig *light) {
    shadow_clip_test_prepare_m(t, cam->vp.m, light->direction);
}

// The public question takes its input from anywhere, so it checks it first
// (one call per caster, never per piece); clip_needed() below asks with what
// the _auto calls have checked or computed
bool shadow_clip_test_needs(const ShadowClipTest *t, const vec3_t *center, float radius, float plane_y,
                            float plane_lift, float slack) {
    const float c[3] = {center->x, center->y, center->z};
    return shadow_clip_test_sphere_checked(t, c, radius, plane_y, plane_lift, slack);
}

// Whether a shadow may lose triangles in the pinned projection: the test of
// shadow_clip_calc.h, prepared for this call. False where the pinned call
// draws nothing anyway (no draw header, a low sun)
static __attribute__((noinline)) bool clip_needed(const Camera *cam, const LightConfig *light,
                                                  const ShadowCaster *caster, const ClipPlane *p) {
    const MeshDraw *d = caster->mesh ? caster->mesh->draw : NULL;
    if (!d || !caster->model) return false;
    vec3_t wc;
    float wr;
    mesh_world_sphere(&d->bound_center, d->bound_radius, caster->model, &wc, &wr);
    ShadowClipTest t ENGINE_NOINIT;
    shadow_clip_test_prepare_m(&t, cam->vp.m, light->direction);
    const float c[3] = {wc.x, wc.y, wc.z};
    const bool clip = shadow_clip_test_sphere(&t, c, wr, p->floor_y, p->sy - p->floor_y, 0.0f);
    if (!clip) clip_stats.pinned++;
    return clip;
}

void shadow_draw_projected_at_clip(const Camera *cam, const LightConfig *light, const ShadowCaster *caster,
                                   float plane_y, float lift) {
    if (!shadow_ground_finite(plane_y) || !shadow_ground_finite(lift)) return;
    const ClipPlane p = {plane_y, plane_y + light->shadow.offset + lift};
    projected_clipped(cam, light, caster, &p);
}

// The two _auto calls end in a jump to the pinned path's function (their
// arguments are its own): the stack under the pinned projection is what it is
// when the caller calls that function itself (tools/hot_data.py's chains)
void shadow_draw_projected_at_auto(const Camera *cam, const LightConfig *light, const ShadowCaster *caster,
                                   float plane_y, float lift) {
    if (!shadow_ground_finite(plane_y) || !shadow_ground_finite(lift)) return;
    const ClipPlane p = {plane_y, plane_y + light->shadow.offset + lift};
    if (clip_needed(cam, light, caster, &p)) {
        projected_clipped(cam, light, caster, &p);
        return;
    }
    shadow_draw_projected_at(cam, light, caster, plane_y, lift);
}

void shadow_draw_projected_auto(const Camera *cam, const LightConfig *light, const ShadowCaster *caster) {
    const ClipPlane p = {light->shadow.floor_y, light->shadow.floor_y + light->shadow.offset};
    if (clip_needed(cam, light, caster, &p)) {
        projected_clipped(cam, light, caster, &p);
        return;
    }
    shadow_draw_projected(cam, light, caster);
}

int shadow_draw_grounded_clip(const Camera *cam, const LightConfig *light, const ShadowCaster *caster,
                              const ShadowGroundConfig *cfg) {
    // Blobs (and a caster without a mesh, a blob in either mode): as
    // shadow_draw_grounded() draws them
    if (light->shadow.mode != SHADOW_PROJECTED || !caster->mesh || !caster->model)
        return shadow_draw_grounded(cam, light, caster, cfg);
    // Its refusals, its ground and its fallback, the projections through the _auto calls
    const vec3_t *at = &caster->position;
    if (!shadow_ground_finite(caster->bound_radius) || !(caster->bound_radius > 0.0f) || !shadow_ground_finite(at->x) ||
        !shadow_ground_finite(at->y) || !shadow_ground_finite(at->z))
        return SHADOW_CAST_NONE;
    ShadowGround g;
    if (cfg && cfg->find && shadow_ground_finite(at->y + cfg->reach) &&
        cfg->find(cfg->ctx, cfg->mask, at->x, at->z, at->y + cfg->reach, &g)) {
        shadow_draw_projected_at_auto(cam, light, caster, g.point.y, cfg->lift);
        return SHADOW_CAST_PROJECTED;
    }
    if (cfg && !cfg->floor_fallback) return SHADOW_CAST_NONE;
    shadow_draw_projected_auto(cam, light, caster);
    return SHADOW_CAST_PROJECTED | SHADOW_CAST_ON_FLOOR;
}

#ifndef NDEBUG
static __attribute__((noinline)) void clip_unusable(const ShadowGroundConfig *cfg) {
    static bool told;
    if (told) return;
    told = true;
    debugf("shadow_ground: ShadowGroundConfig.blend %p cannot be used (build the config with SHADOW_GROUND_CONFIG() and "
           "the blend with SHADOW_BLEND()): its clipped casters drawn hard (logged once)\n", (const void *)cfg->blend);
}

// A band in a blend built with SHADOW_BLEND(), which names no fade: ignored
// (the plain scene-level calls ignore it too, without a word: their code is
// SH1's)
static __attribute__((noinline)) void clip_band_unused(const ShadowBlend *b) {
    static bool told;
    if (told) return;
    told = true;
    debugf("shadow_ground: ShadowBlend %p has a fade band (%g, %g) but was built with SHADOW_BLEND(): the band is "
           "ignored, build it with SHADOW_BLEND_FADED() (logged once)\n",
           (const void *)b, (double)b->fade_start, (double)b->fade_end);
}
#endif

// A function pointer of a blend that the program holds (between libdragon's
// __text_start and __text_end): a blend filled field by field holds NULL or
// the toolchain's pattern there
static bool in_text(const void *f) {
    extern char __text_start[], __text_end[];
    const uintptr_t a = (uintptr_t)f;
    return a >= (uintptr_t)__text_start && a < (uintptr_t)__text_end && !(a & 3);
}

// The faded blend of the clipped scene-level call, for its casters' hook
static const ShadowBlend *clip_fade_blend;

// A caster of a SHADOW_BLEND_FADED() blend: its strength through the blend's
// own fade call (no fade code linked from here), then its clipped draw, by a
// jump
static int clip_fade_caster(const Camera *cam, const LightConfig *light, const ShadowCaster *caster,
                            const ShadowGroundConfig *cfg) {
    const ShadowBlend *b = clip_fade_blend;
    const float dx = caster->position.x - cam->position.x, dy = caster->position.y - cam->position.y;
    const float dz = caster->position.z - cam->position.z;
    const float f = shadow_fade_factor(dx * dx + dy * dy + dz * dz, b->fade_start, b->fade_end);
    if (!(f > 0.0f) || !b->fade(light, b, f)) return SHADOW_CAST_NONE;
    return shadow_draw_grounded_clip(cam, light, caster, cfg);
}

void shadow_ground_casters_clip(const Scene *scene, const Camera *cam, const LightConfig *light,
                                const ShadowGroundConfig *cfg) {
    // Blobs: nothing to clip, the plain call (blended, soft and faded by the
    // config's blend as it draws them)
    if (light->shadow.mode != SHADOW_PROJECTED) {
        shadow_ground_casters(scene, cam, light, cfg);
        return;
    }
    // Projections: the blended loop's flat pass (soft blobs are SHADOW_BLOB's
    // only), a faded blend's band, the casters through
    // shadow_draw_grounded_clip(). The blend's pass and fade are reached through
    // the blend's own pointers: a game whose shadows are all hard links no
    // blend or fade code through this call
    const ShadowBlend *b = cfg && cfg->blend && shadow_blend_usable(cfg->blend) && in_text((const void *)cfg->blend->pass)
                               ? cfg->blend : NULL;
#ifndef NDEBUG
    if (cfg && cfg->blend && !b) clip_unusable(cfg);
#endif
    if (b) b->pass(light, b);
    const bool fade = b && b->fade && in_text((const void *)b->fade) && shadow_fade_on(b->fade_start, b->fade_end);
#ifndef NDEBUG
    if (b && !b->fade && shadow_fade_on(b->fade_start, b->fade_end)) clip_band_unused(b);
#endif
    clip_fade_blend = b;
    shadow_ground_loop_blob = fade ? clip_fade_caster : shadow_draw_grounded_clip;
    shadow_ground_casters_loop(scene, cam, light, cfg);
    shadow_ground_loop_blob = NULL;
    if (fade) b->fade(light, b, 1.0f);      // the pass's full strength again
}

void shadow_ground_draw_scene_clip(const Scene *scene, const ShadowGroundConfig *cfg) {
    const LightConfig *light = scene_view_light();
    if (light->shadow.mode == SHADOW_OFF) return;
    const Camera *cam = scene_view_camera();
    PROF_BEGIN(PROF_SHADOWS);
    shadow_begin(cam, light);
    shadow_ground_casters_clip(scene, cam, light, cfg);
    shadow_end();
    PROF_END(PROF_SHADOWS);
}

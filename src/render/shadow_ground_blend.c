// Blended shadows (shadow_ground.h, "Blended shadows"; docs/LIGHTING.md,
// "Blended shadows"; Phase 4 SH1): the shadow pass switched between
// shadow_begin()'s opaque grey and the RDP's blender by cold calls between the
// pinned draws, which set no mode of their own; the soft blob; the blended
// form of the scene-level casters. A file of its own: the scene-level calls
// reach this code only through ShadowBlend.casters (SHADOW_BLEND() names it),
// and a compiler that could see both would call it directly, so a game that
// never blends would link it all.

#include "shadow_ground.h"
#include "shadow_ground_int.h"
#include "../scene/scene.h"
#include "../debug/stats.h"
#include "../engine/engine_config.h"
#include "../engine/hot.h"            // ENGINE_NOINIT only: nothing here is pinned
#include <string.h>

#include "shadow_ground_proj.inc"

// The defaults without the pass pointer (SH2's .pass, read only by the
// clipped scene-level calls through a blend of the game's): naming a function
// of this file here would change the compiler's order of its functions
static const ShadowBlend blend_defaults = {SHADOW_BLEND_DEFAULT_FIELDS, .pass = NULL};
static const ShadowGroundConfig soft_ground_defaults = {SHADOW_GROUND_CONFIG_DEFAULT_FIELDS};

// The soft blobs' core: the soft pass's (shadow_pass_soft()), read by every
// soft blob drawn in that pass
static float soft_core_now = SHADOW_BLEND_SOFT_CORE_DEFAULT;

// The pass's full strength in force (shadow_ground_int.h, SH2): set at every
// blended or soft pass's start, whoever starts it, cleared by a fade
bool shadow_pass_full;

// A soft blob's colour combiner: the pass's colour (the tint), its alpha the
// triangle's shade alpha (the blob's fall-off, per vertex) times the colour's
// (the strength). One cycle: the blender's one pass is the blend itself
#define SHADOW_SOFT_COMBINER RDPQ_COMBINER1((0,0,0,PRIM), (SHADE,0,PRIM,0))

// A bool of a blend read as its byte: a ShadowBlend filled field by field
// carries the toolchain's 0xFE there, which as a _Bool the compiler may hand
// on as it is (into rdpq_mode_zbuf()'s bit arithmetic)
static bool blend_flag(const bool *field) {
    uint8_t raw;
    memcpy(&raw, field, 1);
    return raw != 0;
}

#ifndef NDEBUG
// Debug builds: a blend not built with SHADOW_BLEND() (its .casters is no
// function of the program, a flag is neither 0 nor 1) is logged once
extern char __text_start[], __text_end[];
static void blend_check(const ShadowBlend *b) {
    static bool told;
    if (told) return;
    uint8_t once, soft;
    memcpy(&once, &b->once, 1);
    memcpy(&soft, &b->soft, 1);
    const uintptr_t f = (uintptr_t)b->casters;
    if (once <= 1 && soft <= 1 && f >= (uintptr_t)__text_start && f < (uintptr_t)__text_end) return;
    told = true;
    debugf("shadow_ground: a ShadowBlend not built with SHADOW_BLEND() (.once %u, .soft %u, .casters %p): its "
           "flags read as set when not 0 (logged once)\n", once, soft, (void *)f);
}

static void blend_unreadable(const ShadowBlend *b) {
    static bool told;
    if (told) return;
    told = true;
    debugf("shadow_ground: a ShadowBlend pointer %p that cannot be read (not 4-aligned or outside RDRAM): the "
           "defaults used (logged once)\n", (const void *)b);
}
#endif

// The blended modes, batched: libdragon recomputes the RDP's mode once, at
// rdpq_mode_end(). It also switches the RDP's standard Z mode to the
// "transparent" one whenever the blender is on (rsp_rdpq.inc, "ZMODE
// OPAQUE/TRANSPARENT SWITCHING"): its test passes a pixel only strictly in
// front of the depth stored, without the opaque mode's tolerance of the
// surface's slope. That is what `once` rests on: the first shadow triangle
// over a pixel writes its depth, and a second in the same plane fails unless
// its own rounding of the depth puts it in front of what the Z-buffer kept,
// which at low views it does (docs/LIGHTING.md, "Overlaps"). The decal Z mode
// is left as shadow_begin() set it
static void pass_mode(const LightConfig *light, const ShadowBlend *b, bool soft) {
    // NULL, or a pointer that cannot be a blend: the defaults (debug builds
    // log the second once, through blend_check())
    const ShadowBlend *k = b && shadow_blend_readable(b) ? b : &blend_defaults;
#ifndef NDEBUG
    if (b && k != b) blend_unreadable(b);
    blend_check(k);
#endif
    bool once = blend_flag(&k->once) && !soft;
    if (once && light->shadow.depth_mode != SHADOW_DEPTH_OFFSET) {
#ifndef NDEBUG
        static bool told;
        if (!told) {
            told = true;
            debugf("shadow_ground: ShadowBlend.once with decal shadows: a decal passes the depth test wherever it "
                   "matches the surface, so a written depth stops nothing; drawn without it (logged once)\n");
        }
#endif
        once = false;
    }
    if (soft) soft_core_now = shadow_soft_core(k->soft_core);
    rdpq_mode_begin();
    // Two calls with constants: rdpq_mode_combiner() is inline, and its mask
    // arithmetic folds away only for a constant combiner
    if (soft) rdpq_mode_combiner(SHADOW_SOFT_COMBINER);
    else      rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
    rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
    rdpq_mode_zbuf(true, once);
    rdpq_mode_end();
    shadow_pass_full = true;            // a fade starts from the colour below
    rdpq_set_prim_color(RGBA32(k->tint[0], k->tint[1], k->tint[2],
                               shadow_blend_alpha(light->shadow.darkness, k->strength_lo, k->strength_hi)));
}

void shadow_pass_blend(const LightConfig *light, const ShadowBlend *b) {
    pass_mode(light, b, false);
}

void shadow_pass_soft(const LightConfig *light, const ShadowBlend *b) {
    pass_mode(light, b, true);
}

void shadow_pass_hard(const Camera *cam, const LightConfig *light) {
    shadow_begin(cam, light);
}

// A soft blob's corners on screen and their triangles: the rim's corners
// (the round blob's polygon, or the quad's four), the centre, and for a core
// its polygon, each corner the rim's moved toward the centre (the plane's
// points are affine in it: the core lies on the same plane at `core` of the
// radius); projected in place as the round blob's are (project() reads a
// corner before it writes its screen position over it). The shade triangles
// take X Y Z R G B A: the colour comes from the pass (the soft combiner), so
// R G B are 0 and A is the fall-off, 1 at the core, 0 at the rim. Out of
// line: its arrays are gone from the stack before the next caster
static __attribute__((noinline)) void blob_soft(const Camera *cam, const ShadowGround *ground, const float *at,
                                                int sides, float half_depth) {
    // at: centre x, centre z, radius, lift, core
    vec3_t q[2 * SHADOW_GROUND_MAX_SIDES + 1] ENGINE_NOINIT;
    const float cx = at[0], cz = at[1], r = at[2], lift = at[3], core = at[4];
    const int inner = core > 0.0f ? sides : 0;
    vec3_t *mid = q + sides, *centre = q + sides + inner;
    if (!(sides > 4 ? shadow_ground_polygon(ground, cx, cz, r, sides, lift, q)
                    : shadow_ground_quad(ground, cx, cz, r, lift, q)))
        return;
    if (!shadow_ground_point(ground, cx, cz, lift, centre)) return;
    for (int k = 0; k < inner; k++) {
        mid[k] = (vec3_t){centre->x + core * (q[k].x - centre->x), centre->y + core * (q[k].y - centre->y),
                          centre->z + core * (q[k].z - centre->z)};
    }
    float (*s)[3] = (float (*)[3])q;
    for (int k = 0; k <= sides + inner; k++) {
        if (!project(cam, &q[k], half_depth, s[k])) return;     // the whole blob, as the flat ones
    }
    const float (*rim)[3] = s, (*in)[3] = s + sides, *c = s[sides + inner];
    float v[3][7] ENGINE_NOINIT;
    for (int i = 0; i < 3; i++) v[i][3] = v[i][4] = v[i][5] = 0.0f;
#define SOFT_TRI(p0, a0, p1, a1, p2, a2) do { \
        const float *p_[3] = {(p0), (p1), (p2)}; const float a_[3] = {(a0), (a1), (a2)}; \
        for (int i = 0; i < 3; i++) { v[i][0] = p_[i][0]; v[i][1] = p_[i][1]; v[i][2] = p_[i][2]; v[i][6] = a_[i]; } \
        rdpq_triangle(&TRIFMT_ZBUF_SHADE, v[0], v[1], v[2]); \
    } while (0)
    int n = 0;
    if (inner == 0) {
        for (int k = 0; k < sides; k++, n++) SOFT_TRI(c, 1.0f, rim[k], 0.0f, rim[(k + 1) % sides], 0.0f);
    } else {
        for (int k = 1; k + 1 < sides; k++, n++) SOFT_TRI(in[0], 1.0f, in[k], 1.0f, in[k + 1], 1.0f);
        for (int k = 0; k < sides; k++, n += 2) {
            const int k1 = (k + 1) % sides;
            SOFT_TRI(in[k], 1.0f, rim[k], 0.0f, rim[k1], 0.0f);
            SOFT_TRI(in[k], 1.0f, rim[k1], 0.0f, in[k1], 1.0f);
        }
    }
#undef SOFT_TRI
    STATS_ADD(tris_shadow, n);
    (void)n;
}

// A soft blob of a caster on `ground` lifted `lift` along its normal: where
// and how large shadow_draw_blob_ground() lays its blob, drawn by blob_soft()
// with the soft pass's core
static void soft_blob(const Camera *cam, const LightConfig *light, const ShadowCaster *caster,
                      const ShadowGround *ground, const ShadowGroundConfig *c, float lift) {
    if (!shadow_ground_finite(caster->bound_radius) || !(caster->bound_radius > 0.0f)) return;
    const float cx = caster->position.x, cz = caster->position.z;
    float plane_y;
    if (!shadow_ground_plane_y(ground, cx, cz, &plane_y)) return;
    const float scale = shadow_blob_height_scale(caster->position.y - plane_y, SHADOW_BLOB_MAX_HEIGHT, c->shrink);
    if (scale <= 0.0f) return;
    const float half = shadow_blob_half(light->shadow.blob_radius, caster->bound_radius, SHADOW_BLOB_REFERENCE_BOUND) *
                       scale;
    // through one pointer, as the round blob's: no arguments on the stack
    float at[5] = {cx, cz, half, lift, soft_core_now};
    blob_soft(cam, ground, at, blob_sides(c), 0.5f + light->shadow.depth_bias);
}

void shadow_draw_blob_soft(const Camera *cam, const LightConfig *light, const ShadowCaster *caster,
                           const ShadowGround *ground, const ShadowGroundConfig *cfg) {
    const ShadowGroundConfig *c = cfg ? cfg : &soft_ground_defaults;
    soft_blob(cam, light, caster, ground, c, c->lift);
}

// shadow_draw_grounded()'s blob, soft: on the ground the finder gives, else
// on the floor plane (lifted ShadowConfig.offset, as shadow.h's blob). Out of
// line: its ground stays off the frame of the loop, whose stack lies over the
// projection's (tools/hot_data.py)
static __attribute__((noinline)) int grounded_soft(const Camera *cam, const LightConfig *light,
                                                   const ShadowCaster *caster, const ShadowGroundConfig *c) {
    const vec3_t *p = &caster->position;
    if (!shadow_ground_finite(p->x) || !shadow_ground_finite(p->y) || !shadow_ground_finite(p->z)) return SHADOW_CAST_NONE;
    ShadowGround g;
    if (c->find && shadow_ground_finite(p->y + c->reach) && c->find(c->ctx, c->mask, p->x, p->z, p->y + c->reach, &g)) {
        soft_blob(cam, light, caster, &g, c, c->lift);
        return SHADOW_CAST_BLOB;
    }
    if (!c->floor_fallback) return SHADOW_CAST_NONE;
    g = (ShadowGround){.point = {p->x, light->shadow.floor_y, p->z}, .normal = {0.0f, 1.0f, 0.0f}};
    soft_blob(cam, light, caster, &g, c, light->shadow.offset);
    return SHADOW_CAST_BLOB | SHADOW_CAST_ON_FLOOR;
}

// The soft blob of the blended loop for the faded one (shadow_ground_int.h):
// grounded_soft() stays static, so that its callers' code is what it was
const ShadowGroundedFn shadow_ground_soft_drawer = grounded_soft;

void shadow_ground_casters_blend(const Scene *scene, const Camera *cam, const LightConfig *light,
                                 const ShadowGroundConfig *cfg) {
    // Called with no blend, or one that cannot be read (by hand: the
    // scene-level calls check first): the casters hard, as
    // shadow_ground_casters() draws them
    if (!cfg || !cfg->blend || !shadow_blend_readable(cfg->blend)) {
        shadow_ground_casters_loop(scene, cam, light, cfg);
        return;
    }
    // One mode batch (soft for SHADOW_BLOB's blobs), then the casters as
    // shadow_ground_casters() takes them; a soft pass goes back to the flat
    // blend at the end (the next draw may be flat)
    const ShadowBlend *b = cfg->blend;
    const bool soft = blend_flag(&b->soft) && light->shadow.mode == SHADOW_BLOB;
    pass_mode(light, b, soft);
    shadow_ground_loop_blob = soft ? grounded_soft : NULL;
    shadow_ground_casters_loop(scene, cam, light, cfg);
    shadow_ground_loop_blob = NULL;
    if (soft) pass_mode(light, b, false);
}

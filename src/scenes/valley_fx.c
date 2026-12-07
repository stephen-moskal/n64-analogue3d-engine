// The shrine valley's effects (valley_fx.h; docs/SHOWCASE2.md "The last art
// pass"): the panorama, the lanterns' flames, the fireflies and the shadows,
// drawn by the CPU path around the scene's Tiny3D pass. Game code: the
// positions below are the valley's (assets/blender/valley_art.py), the calls
// are the engine's.
//
// Costs, and what each is measured by: docs/SHOWCASE2.md. The CPU time of the
// flames and the shadows is kept here (ValleyFxStats), the fireflies' and the
// sky's in the profiler's slots (PROF_PARTICLE_*, PROF_SKY).

#include <libdragon.h>
#include "valley_fx.h"

#if ENGINE_T3D

#include <malloc.h>
#include <math.h>
#include <string.h>
#include "valley_calc.h"
#include "game_textures.h"
#include "../render/anim_texture.h"
#include "../render/billboard.h"
#include "../render/lighting.h"
#include "../render/particle.h"
#include "../render/shadow.h"
#include "../render/shadow_ground.h"
#include "../render/skybox.h"
#include "../debug/profiler.h"
#include "../engine/util.h"

#define UNIT VALLEY_UNIT

// What stands in the valley, and where: valley_calc.h (valley_lantern_at,
// valley_gate_post_at ...), checked against the walker's height field by the
// host tests

static vec3_t to_engine(const float p[3]) {
    return valley_to_engine(p, UNIT);
}

// Static RAM: the loaded sheets and the emitters' handles are here, what a
// visit needs (the players, the shadows' casters and grounds, the frame's
// draw state) is in one heap block (FxRun): the .bss before the heap's anchor
// had a pad of 2 KB before E2 (1.5 KB left now), and arrays past it cost a
// whole 8 KB D-cache period (D47; docs/HARDWARE.md)

// --- Flames ---

#define FLAME_SHEET  "rom:/anim/valley_flame.anim"   // flame16 with a warm transparent entry (valley_fx_assets.py)
#define FLAME_RISE   (1.30f * UNIT)     // the fire box's centre above the lantern's foot (its paper: 1.1-1.5)
#define FLAME_SIZE   (0.30f * UNIT)     // the quad's side: the flame fills the paper's middle
#define FLAME_FRONT  (0.36f * UNIT)     // toward the eye from the box's centre: in front of the paper (its corners: 0.325)
#define FLAME_RANGE  (16.0f * UNIT)     // flames farther than this are not drawn (a few pixels)
// The flame shows its sheet's colours, lit by nothing: an ambient of 1 (the
// paper is lit the same way, baked), no sun, no specular, no point lights
static const LightConfig flame_light = {
    .direction = {0.0f, 1.0f, 0.0f}, .sun_color = {0.0f, 0.0f, 0.0f}, .sun_intensity = 0.0f,
    .ambient = {1.0f, 1.0f, 1.0f}, .specular_intensity = 0.0f, .shininess = 8, .point_light_count = 0,
};

static AnimTexture   flame_tex;                 // static: the players and the billboard point at it
// One billboard for every flame: its player (.anim) is set before each draw.
// The sheet's colours barely tinted
static BillboardData flame_bb;

// --- Fireflies ---

#define FLY_SHEET    "rom:/anim/valley_fly.anim"     // a soft dot, I4 (valley_fx_assets.py)
#define FLY_POOL     8                          // per emitter: 32 in all
#define FLY_RANGE    (30.0f * UNIT)             // an emitter spawns while the eye is this near
// A particle's quad is FLY_SIZE x 208 / depth pixels each side of its centre
// (the valley's 60-degree view), so it grows without bound toward the eye: at
// one unit a firefly was a 30-pixel star on the console. None is drawn nearer
// than FLY_NEAR (depth along the view), which caps the quad at 9 pixels and
// the visible dot at about 5; the near ones pop out mid-blink
#define FLY_SIZE     4.0f                       // engine units, the quad's half-size
#define FLY_NEAR     (3.0f * UNIT)
static AnimTexture fly_tex;
// The sheet's "blink" (a soft dot that brightens and fades), one pass over
// each firefly's life. Yellow-green, drifting. Alpha-blended, not additive:
// the RDP's additive sum wraps instead of saturating, and over the lanterns'
// lit grass the fireflies' cores came out blue and magenta (ares, E2)
static const ParticleEmitterDef firefly_fx = PARTICLE_EMITTER_DEF(
    .burst_count = 0, .spawn_rate = 3.6f, .lifetime_min = 1.4f, .lifetime_max = 3.0f,
    .velocity_min = {-0.30f * UNIT, -0.12f * UNIT, -0.30f * UNIT},
    .velocity_max = {0.30f * UNIT, 0.18f * UNIT, 0.30f * UNIT},
    .gravity = {0.0f, 0.0f, 0.0f}, .drag = 0.0f,
    .color_start = {215, 255, 120, 240}, .color_end = {170, 240, 80, 240},
    .scale_start = FLY_SIZE, .scale_end = FLY_SIZE,
    .spawn_shape = PARTICLE_SPAWN_SPHERE, .spawn_radius = 3.0f * UNIT,
    .blend_mode = PARTICLE_BLEND_ALPHA,
    .sheet = &fly_tex, .clip = 0, .anim_time = PARTICLE_ANIM_LIFE);
static int8_t fly_emitter[VALLEY_FLY_EMITTERS];

// --- Shadows ---

#define SHADOW_RANGE   (24.0f * UNIT)   // casters farther than this cast none (shadows are not fogged: keep them near)
#define RELIC_SHADOW_RANGE (16.0f * UNIT)  // the relic's: its projection is dear (its whole mesh), and small from farther
#define SHADOW_LIFT    3.0f             // engine units along the ground's normal: over the terrain's depth
#define SHADOW_BLOB_R  64.0f            // ShadowConfig.blob_radius: a caster of bound 40 gets a blob of half 32
#define SHADOW_BLOB_SIDES 8             // round blobs: an octagon (6 triangles; the quad's 2 read as a box)
// Each caster's bound, which sizes its blob (shadow.h: blob_radius x bound / 80)
#define LANTERN_BOUND  (0.62f * UNIT)   // half 0.5 units: the foot's square (0.36) and a rim
#define GATE_BOUND     (0.82f * UNIT)   // half 0.65: the stone foot (0.5) and a rim
#define RELIC_BOUND    (0.85f * UNIT)   // half 0.68: inside the pedestal's top (0.7)
// Projected shadows (Lighting > Shadows = Projected) of the lanterns and the
// gate's posts, from their proxies. A projection lies on the level plane at
// the ground's height under its caster, so a caster projects only where that
// plane is the ground: its foot on ground this level (the normal's y), and the
// ground along its shadow within SHADOW_FIT of that height for the frame's
// sun; elsewhere it keeps its blob. The sun's elevation is raised to
// SHADOW_MIN_ELEVATION for the projection, which caps a shadow at
// height / tan(30 degrees), 1.7 x the caster's height (a dusk sun would throw
// the gate's posts' shadows across the valley). A projection lies
// SHADOW_PROJ_LIFT above the foot's level, the most the ground along it may
// rise: no part of a fitting shadow sinks under the ground (the depth test
// would hide it), and where the ground falls it hangs at most twice that over
// it. The nearest SHADOW_PROJECTED_MAX fitting casters project, a caster that
// projected the frame before counted as SHADOW_KEEP times its squared distance,
// so the choice holds while the camera moves
#define SHADOW_MIN_ELEVATION 30.0f          // degrees
#define SHADOW_LEVEL_NY      0.99f          // the ground under a caster: within 8 degrees of level
#define SHADOW_FIT           4.0f           // engine units: the ground along the shadow within this of the foot's height
#define SHADOW_PROJ_LIFT     SHADOW_FIT     // a projection's lift: as high as the ground may rise
#define SHADOW_PROJECTED_MAX 8              // casters projected at once (each about 0.14 ms of CPU); the rest keep blobs
#define SHADOW_KEEP          0.8f           // the incumbents' advantage: about 10 % nearer
// A constant: out of the drawing function's frame (its stack lies under the
// shadow phase's pinned data: tools/hot_data.py)
static const ShadowGroundConfig shadow_cfg = SHADOW_GROUND_CONFIG(.lift = SHADOW_LIFT, .sides = SHADOW_BLOB_SIDES);

#if VALLEY_SHADOW_CHOICE
// The shadows' styles (valley_fx.h; render/shadow_ground.h, "Blended
// shadows"), only in a build given make VALLEY_SHADOW=<n>: the engine's
// strengths for Shadow Dark, black; the soft blobs' core half their radius
// (the soft pass's blend, shadow_pass_soft())
_Static_assert(VALLEY_SHADOW >= VALLEY_SHADOW_HARD && VALLEY_SHADOW < VALLEY_SHADOW_STYLES,
               "make VALLEY_SHADOW=<n>: n is a style of valley_fx.h, 0 to VALLEY_SHADOW_STYLES - 1");
static const ShadowBlend shadow_blend[VALLEY_SHADOW_STYLES] = {
    [VALLEY_SHADOW_BLEND] = SHADOW_BLEND(),
    [VALLEY_SHADOW_ONCE]  = SHADOW_BLEND(.once = true),
    [VALLEY_SHADOW_SOFT]  = SHADOW_BLEND(.once = true, .soft = true),
    [VALLEY_SHADOW_STACK] = SHADOW_BLEND(.once = true, .soft = true),
    [VALLEY_SHADOW_DEPTH] = SHADOW_BLEND(.once = true, .soft = true),
};
static uint8_t shadow_style = VALLEY_SHADOW;
static const char *const style_names[] = {"Hard", "Blend", "Once", "Soft", "Stack", "Depth"};
_Static_assert(sizeof(style_names) / sizeof(style_names[0]) == VALLEY_SHADOW_STYLES,
               "a name for every style of valley_fx.h");
// The stacked style: how far each of a lantern's pieces lies above the plane
// of the piece drawn after it (engine units). In the valley's low views the
// depths two triangles of one plane compute for a pixel differ by more than
// the Z-buffer keeps (the once style changes nothing there, ares, SH1); with
// 1.5 units between the planes every junction darkened once in the gate's and
// the lanterns' views (ares). Raising the roof 3 units moves its part of the
// shadow by that parallax: a pixel or two near the eye
#define SHADOW_PIECE_STEP    1.5f
// The style by depth: the pieces on one plane, each drawn this much nearer
// in depth (the 0..1 range; the light copy's ShadowConfig.depth_bias) than
// the piece drawn after it: about 52 of the RDP's 18-bit depth steps
#define SHADOW_PIECE_DEPTH   2.0e-4f
#define LANTERN_PIECES       3              // the shaft, the lamp, the roof (build_proxies())
// SH2's fixes (valley_fx.h): with the fade on, a blended style's casters
// reach SHADOW_RANGE_FADED and fade in from SHADOW_FADE_FROM of their range
// (the relic over its own); with it off, or in the hard style, the range is
// SHADOW_RANGE and a caster in it casts at full strength. 32 units was tried
// and does not pay: in the stacked style it cost the mouth view 2.3 ms more
// shadow pass in ares (4 casters to 8), the overlook 1.6 ms (0 to 3) and 0.4
// ms of its span, the valley's tightest, for the lanterns between 24 and 32
// units, drawn at under 70 % of their strength (docs/SHOWCASE2.md, "Shadows
// near and far")
#define SHADOW_RANGE_FADED   (24.0f * UNIT)
#define SHADOW_FADE_FROM     0.65f
static uint8_t shadow_fix = VALLEY_FIX_BOTH;
static const char *const fix_names[] = {"off", "clip", "fade", "both"};
_Static_assert(sizeof(fix_names) / sizeof(fix_names[0]) == VALLEY_FIXES, "a name for every fix state of valley_fx.h");
// The casters' range this frame (FxRun.range: SHADOW_RANGE_FADED with the
// fade on, SHADOW_RANGE without; both 24 units); the other builds' is the constant
#define CAST_RANGE           (run->range)
#else
#define CAST_RANGE           SHADOW_RANGE
#endif
// SH2's telemetry of its fixes (ValleyFxStats.clipped, .cut, .clip_us,
// .fade_us): debug builds, whose rows print it (the release option build's
// code stays under its next 16 KB step of static RAM)
#ifdef NDEBUG
#define FIX_STATS 0
#else
#define FIX_STATS 1
#endif

typedef struct {
    ShadowCaster caster;                        // its mesh the proxy, its model FxRun.proj_world
    ShadowGround ground;                        // found once at init: nothing moves
#if VALLEY_SHADOW_CHOICE
    float        proj_y, proj_lift;             // the plane it projects onto and the lift over it
    vec3_t       sphere_c;                      // its proxy's bounding sphere in the world (found once)
    float        sphere_r;
    float        d2;                            // its squared distance from the eye this frame
    bool         clip;                          // SH2's clip this frame, for a projection (clip_decide())
#endif
    float        height;                        // the proxy's top above its foot
    bool         level;                         // the ground under it is level enough to project onto
    bool         fits;                          // ... and along its shadow, for the frame's sun
    bool         project;                       // chosen to project this frame (choose_projected())
} StaticShadow;

typedef enum { RELIC_NONE, RELIC_BLOB, RELIC_PROJECTED } RelicShadow;

#if VALLEY_SHADOW_CHOICE
typedef void (*BlobFn)(const Camera *cam, const LightConfig *light, const ShadowCaster *caster,
                       const ShadowGround *ground, const ShadowGroundConfig *cfg);
#endif

// What a visit needs, in one heap block (valley_fx_init / _cleanup): the
// CPU reads all of it while it records a frame, the RDP none of it, so it is
// freed at once. The frame's part (the flame being drawn, the shadows' camera
// and light, the timers) is here too: the drawing calls take it from here, so
// the frames on the stack over the engine's drawing functions hold nothing
// across a call (tools/hot_data.py: the pinned data lie a few hundred bytes
// below them)
typedef struct {
    AnimSprite   flame_anim[VALLEY_LANTERNS];   // 16-byte aligned: the block is memalign()ed
    StaticShadow statics[VALLEY_LANTERNS + VALLEY_GATE_POSTS];
    Mesh         proxy_lantern, proxy_post;     // what the lanterns and the gate's posts project
    mat4_t       proj_world;                    // a proxy at its caster's foot: moved per caster
                                                //   (the projection reads it during its call only)
#if VALLEY_SHADOW_CHOICE
    StaticShadow relic;                         // the relic's, after the statics: its caster filled per
                                                //   frame (the projection reads it), its ground the pedestal
#else
    ShadowGround pedestal;
    ShadowCaster relic;                         // filled per frame: the projection reads it
#endif
    mat4_t       relic_world;                   // ... and the matrix it points at
#if VALLEY_SHADOW_CHOICE
    BlobFn       blob;                          // the frame's blob: shadow_draw_blob_ground(), or soft
    const ShadowGroundConfig *blob_cfg;         // ... and its config
    int          sweep;                         // 0 every shadow; the soft styles: 1 the projections, 2 the blobs
    Mesh         proxy_piece[LANTERN_PIECES];   // the stacked styles: the lantern's proxy piece by piece
    StaticShadow piece;                         // ... the lantern being drawn, its mesh the piece's
    int          pieces_left;                   // ... and the pieces still to draw (roof first)
    float        depth_bias;                    // the frame's ShadowConfig.depth_bias (the depth style moves it)
    float        range;                         // the casters' range this frame (CAST_RANGE)
    bool         clip, fade;                    // SH2's fixes this frame (the fade: blended styles only)
    bool         clip_this;                     // the shadow next_static() gave: through the clipped path (its .clip)
    bool         faded;                         // a strength below full in force (valley_fade())
    bool         band;                          // with the fade on, next_static()'s second round: the casters
    float        band_from2;                    //   farther than this (squared: the band's start), after the others
    uint32_t     clipped0, cut0;                // shadow_clip_stats()->clipped and ->cut at the frame's start
    ShadowClipTest clip_test;                   // the clip's test, prepared once a frame (clip_decide() asks it)
    mat4_t       clip_vp;                       // ... for this view-projection, this sun and this style (its
                                                //   slack); the test also reads each caster's plane and
                                                //   ShadowConfig.offset, constants here: a game copying this
                                                //   keys everything the test reads
    float        clip_sun[3];
    int          clip_style;
    uint32_t     clip_known;                    // ... and the casters it has decided (bit i: statics[i])
    bool         clip_ready;                    // clip_test and clip_known are valid
    uint32_t     fade_ticks;                    // the frame's time in the fade's colour changes (valley_fade())
#endif
    Camera       fly_view;                      // the frame's camera, its near plane at FLY_NEAR
    LightConfig  shadow_light;                  // the frame's light, the sun raised to SHADOW_MIN_ELEVATION
    float        shadow_sun[3];                 // that sun, for the frame's sun (valley_fx_set_sun)
    ValleyFlame  flame;                         // the flame valley_fx_flame_next() gave
    const Camera *cam;                          // the shadows' camera this frame
    int          static_count;
    int          next_static, next_flame;       // the loops' places
    int          projected;                     // casters projected this frame
    bool         project_this;                  // what next_static() gave: projected, else a blob
    RelicShadow  relic_shadow;
    uint32_t     shadows_t0, flames_t0, flies_t0;
} FxRun;
static FxRun       *run;
static const Mesh  *relic_mesh;
static int16_t      relic_index = -1;
static const HeightField *fx_ground;            // the walker's field: the ground under the shadows
static float        sun_toward_now[3] = {0.0f, 1.0f, 0.0f};   // valley_fx_set_sun()'s

static ValleyFxStats fx_stats;

// The ground under (x, z): the height field's surface (its posts and boxes
// are solids, not ground), else the given level
static ShadowGround ground_at(const HeightField *hf, float x, float z, float level) {
    HeightFieldSample s;
    if (hf && heightfield_sample(hf, x, z, &s))
        return (ShadowGround){.point = {x, s.height, z}, .normal = s.normal};
    return (ShadowGround){.point = {x, level, z}, .normal = {0.0f, 1.0f, 0.0f}};
}

// --- The proxies: closed low shapes the projection flattens along the sun ---
//
// Built here rather than exported (docs/MODELS.md, "Shadows of models"): a
// lantern is three convex pieces and a gate post one, measured off
// valley_art.py (valley_calc.h). One smooth group per mesh, the corners
// shared, so each corner is projected once and the projection tests each
// triangle's winding; the faces turned from the sun are skipped, and a
// shadow is one opaque grey, so where the pieces overlap nothing darkens.
// The lantern: 21 corners, 26 triangles (about 13 drawn); a post: 8 and 12

// A triangle of a convex piece, turned to face out of it: the engine's front
// faces wind counter-clockwise seen from outside ((b - a) x (c - a) outward)
static void proxy_tri(Mesh *m, int base, const float (*p)[3], int a, int b, int c, const float centre[3]) {
    float e1[3], e2[3], out[3];
    for (int k = 0; k < 3; k++) {
        e1[k] = p[b][k] - p[a][k];
        e2[k] = p[c][k] - p[a][k];
        out[k] = (p[a][k] + p[b][k] + p[c][k]) * (1.0f / 3.0f) - centre[k];
    }
    const float n[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
    if (n[0] * out[0] + n[1] * out[1] + n[2] * out[2] < 0.0f) { const int t = b; b = c; c = t; }
    mesh_add_triangle(m, (uint16_t)(base + a), (uint16_t)(base + b), (uint16_t)(base + c));
}

// A convex piece: its corners (engine units around the caster's foot), each
// with the direction from the piece's centre as its normal, and its triangles
static void proxy_piece(Mesh *m, const float (*p)[3], int count, const uint8_t (*tris)[3], int tri_count) {
    float c[3] = {0.0f, 0.0f, 0.0f};
    for (int i = 0; i < count; i++)
        for (int k = 0; k < 3; k++) c[k] += p[i][k] / (float)count;
    int base = -1;
    for (int i = 0; i < count; i++) {
        float d[3] = {p[i][0] - c[0], p[i][1] - c[1], p[i][2] - c[2]};
        const float len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        MeshVertex v = {.position = {p[i][0], p[i][1], p[i][2]}};
        for (int k = 0; k < 3; k++) v.normal[k] = len > 0.0f ? d[k] / len : 0.0f;
        const int at = mesh_add_vertex(m, v);
        if (base < 0) base = at;
    }
    for (int t = 0; t < tri_count; t++) proxy_tri(m, base, p, tris[t][0], tris[t][1], tris[t][2], c);
}

// A box of half width `half` from y0 to y1 (Blender units above the foot).
// `top` false leaves its top face out: one that lies inside the piece above it
// faces the sun whenever the sun is up and would be projected for nothing
static void proxy_box(Mesh *m, float half, float y0, float y1, bool top) {
    static const uint8_t faces[12][3] = {
        {0, 2, 6}, {0, 6, 4}, {1, 3, 7}, {1, 7, 5}, {0, 1, 5}, {0, 5, 4},
        {0, 1, 3}, {0, 3, 2}, {4, 5, 7}, {4, 7, 6}, {2, 3, 7}, {2, 7, 6},   // the last two: the top
    };
    float p[8][3];
    for (int i = 0; i < 8; i++) {
        p[i][0] = (i & 1 ? half : -half) * UNIT;
        p[i][1] = (i & 2 ? y1 : y0) * UNIT;
        p[i][2] = (i & 4 ? half : -half) * UNIT;
    }
    proxy_piece(m, (const float (*)[3])p, 8, faces, top ? 12 : 10);
}

// A four-sided roof: its eaves of half width `half` at y0, its apex at y1
static void proxy_roof(Mesh *m, float half, float y0, float y1) {
    static const uint8_t faces[6][3] = {{0, 1, 4}, {1, 2, 4}, {2, 3, 4}, {3, 0, 4}, {0, 1, 2}, {0, 2, 3}};
    const float h = half * UNIT;
    const float p[5][3] = {{-h, y0 * UNIT, -h}, {h, y0 * UNIT, -h}, {h, y0 * UNIT, h}, {-h, y0 * UNIT, h},
                           {0.0f, y1 * UNIT, 0.0f}};
    proxy_piece(m, p, 5, faces, 6);
}

static void proxy_begin(Mesh *m) {
    mesh_init(m);
    m->backface_cull = true;            // the faces turned from the sun cast nothing: their shadow is covered
    mesh_add_material(m, MATERIAL_FLAT(40, 40, 40));
    mesh_begin_group(m, 0);
}

static void proxy_end(Mesh *m) {
    mesh_end_group(m);
    mesh_finalize(m);
}

// A proxy's geometry block in bytes: its draw header to its last index (the
// VALLEY_SHADOW_PROXY row; debug builds only print it)
static __attribute__((unused)) int proxy_block(const Mesh *m) {
    return m->draw ? (int)((const uint8_t *)(m->indices + m->index_count) - (const uint8_t *)m->draw) : 0;
}

static void build_proxies(void) {
    proxy_begin(&run->proxy_lantern);
    // the shaft's top inside the lamp, the lamp's inside the roof's eaves
    proxy_box(&run->proxy_lantern, VALLEY_LANTERN_SHAFT_HALF, 0.0f, VALLEY_LANTERN_SHAFT_TOP, false);
    proxy_box(&run->proxy_lantern, VALLEY_LANTERN_LAMP_HALF, VALLEY_LANTERN_SHAFT_TOP, VALLEY_LANTERN_LAMP_TOP, false);
    proxy_roof(&run->proxy_lantern, VALLEY_LANTERN_ROOF_HALF, VALLEY_LANTERN_LAMP_TOP, VALLEY_LANTERN_TOP);
    proxy_end(&run->proxy_lantern);
    proxy_begin(&run->proxy_post);
    proxy_box(&run->proxy_post, VALLEY_GATE_POST_HALF, 0.0f, VALLEY_GATE_POST_TOP, true);
    proxy_end(&run->proxy_post);
#if VALLEY_SHADOW_CHOICE
    // The stacked style's: the same three pieces as meshes of their own, each
    // convex (its sunlit faces cover its shadow once), so each projects alone
    Mesh *p = run->proxy_piece;
    proxy_begin(&p[0]);
    proxy_box(&p[0], VALLEY_LANTERN_SHAFT_HALF, 0.0f, VALLEY_LANTERN_SHAFT_TOP, false);
    proxy_end(&p[0]);
    proxy_begin(&p[1]);
    proxy_box(&p[1], VALLEY_LANTERN_LAMP_HALF, VALLEY_LANTERN_SHAFT_TOP, VALLEY_LANTERN_LAMP_TOP, false);
    proxy_end(&p[1]);
    proxy_begin(&p[2]);
    proxy_roof(&p[2], VALLEY_LANTERN_ROOF_HALF, VALLEY_LANTERN_LAMP_TOP, VALLEY_LANTERN_TOP);
    proxy_end(&p[2]);
#endif
}

static void add_static(const float at[3], float bound, const Mesh *proxy, float height, const HeightField *hf) {
    const vec3_t p = to_engine(at);
    StaticShadow *s = &run->statics[run->static_count++];
    s->caster = (ShadowCaster){.mesh = proxy, .model = &run->proj_world, .position = p, .bound_radius = bound};
    s->ground = ground_at(hf, p.x, p.z, p.y);
#if VALLEY_SHADOW_CHOICE
    s->proj_y = s->ground.point.y;              // the level plane at its foot, lifted as high as the
    s->proj_lift = SHADOW_PROJ_LIFT;            //   ground along its shadow may rise
    // The proxy stands at its foot unturned and unscaled (proj_world): its
    // world sphere is its own moved there
    s->sphere_c = (vec3_t){p.x + proxy->bound_center.x, p.y + proxy->bound_center.y, p.z + proxy->bound_center.z};
    s->sphere_r = proxy->bound_radius;
    s->d2 = 0.0f;
    s->clip = false;
#endif
    s->height = height * UNIT;
    const vec3_t n = s->ground.normal;
    const float len = sqrtf(n.x * n.x + n.y * n.y + n.z * n.z);
    s->level = len > 0.0f && n.y / len >= SHADOW_LEVEL_NY;
    s->fits = false;
}

// For the sun in sun_toward_now: the projection's direction (raised to the
// minimum elevation) and, per caster, whether the ground along its shadow is
// the plane it is projected onto (the height field at a third, two thirds and
// the whole of the shadow's length, within SHADOW_FIT of the foot)
static void shadow_fits(void) {
    const float e = SHADOW_MIN_ELEVATION * (3.14159265f / 180.0f);
    valley_shadow_sun(sun_toward_now, sinf(e), cosf(e), fx_stats.sun);
    fx_stats.fitting = 0;
    if (!run) return;
    for (int k = 0; k < 3; k++) run->shadow_sun[k] = fx_stats.sun[k];
    for (int i = 0; i < run->static_count; i++) {
        StaticShadow *s = &run->statics[i];
        s->fits = s->level && fx_ground;
        for (int k = 1; k <= 3 && s->fits; k++) {
            float dx, dz, h;
            valley_shadow_reach(run->shadow_sun, s->height * (float)k / 3.0f, &dx, &dz);
            s->fits = heightfield_height(fx_ground, s->caster.position.x + dx, s->caster.position.z + dz, &h) &&
                      fabsf(h - s->ground.point.y) <= SHADOW_FIT;
        }
        fx_stats.fitting += s->fits;
    }
}

void valley_fx_set_sun(const float toward[3]) {
    for (int k = 0; k < 3; k++) sun_toward_now[k] = toward[k];
    shadow_fits();
}

void valley_fx_init(Scene *scene, const HeightField *ground, const Mesh *relic, int relic_object) {
    (void)scene;
    fx_stats = (ValleyFxStats){0};
    relic_mesh = relic;
    relic_index = (int16_t)relic_object;
    for (int i = 0; i < VALLEY_FLY_EMITTERS; i++) fly_emitter[i] = -1;
    // The heap block, only for a build with an effect that reads it
    run = NULL;
    if (VALLEY_FX & (VALLEY_FX_FLAMES | VALLEY_FX_FIREFLIES | VALLEY_FX_SHADOWS)) {
        run = memalign(16, sizeof(FxRun));
        if (run) memset(run, 0, sizeof(*run));
        else debugf("valley: no heap for the flames, the shadows and the fireflies' cut (%u bytes)\n", (unsigned)sizeof(FxRun));
    }

    // Flames: the sheet fits TMEM whole (64x32 CI4 of 16x16 frames), so every
    // flame of a frame shares one upload
    if (VALLEY_FX_ON(VALLEY_FX_FLAMES) && run) {
        billboard_init();
        anim_texture_load(&flame_tex, FLAME_SHEET, GAME_SHOWCASE_SHEET_SLOT_LO, GAME_SHOWCASE_SHEET_SLOT_HI);
        for (int i = 0; i < VALLEY_LANTERNS; i++) {
            AnimSprite *a = &run->flame_anim[i];
            anim_sprite_init(a, &flame_tex.sheet);
            anim_sprite_play_name(a, "burn");
            anim_sprite_set_speed(a, valley_flame_speed(i));
            anim_sprite_advance(a, valley_flame_start(i));
        }
        flame_bb = BILLBOARD_DATA(.mode = BILLBOARD_CYLINDRICAL, .width = FLAME_SIZE, .height = FLAME_SIZE,
                                  .color = {255, 238, 210}, .anim = &run->flame_anim[0], .sheet = &flame_tex);
    }

    // Fireflies: one definition, four emitters of eight. The sheet first: an
    // emitter is made only with its sheet loaded
    if (VALLEY_FX_ON(VALLEY_FX_FIREFLIES)) {
        particle_init();
        anim_texture_load(&fly_tex, FLY_SHEET, GAME_SHOWCASE_SHEET_SLOT_LO, GAME_SHOWCASE_SHEET_SLOT_HI);
        for (int i = 0; i < VALLEY_FLY_EMITTERS; i++)
            fly_emitter[i] = (int8_t)particle_emitter_create(&firefly_fx, to_engine(valley_fly_at[i]), FLY_POOL);
    }

    // Shadows: the casters stand still, so the ground under each is found
    // once (the walker's field, its surface); where each projects follows the
    // sun (valley_fx_set_sun())
    fx_ground = ground;
    if (VALLEY_FX_ON(VALLEY_FX_SHADOWS) && run) {
        build_proxies();
        const vec3_t one = {1.0f, 1.0f, 1.0f}, origin = {0.0f, 0.0f, 0.0f};
        mat4_from_srt(&run->proj_world, &one, 0.0f, 0.0f, 0.0f, &origin);
        for (int i = 0; i < VALLEY_LANTERNS; i++)
            add_static(valley_lantern_at[i], LANTERN_BOUND, &run->proxy_lantern, VALLEY_LANTERN_TOP, ground);
        for (int i = 0; i < VALLEY_GATE_POSTS; i++)
            add_static(valley_gate_post_at[i], GATE_BOUND, &run->proxy_post, VALLEY_GATE_POST_TOP, ground);
#if VALLEY_SHADOW_CHOICE
        // The relic: a blob on its pedestal's top, or projected onto the
        // plinth (level ground: exact)
        run->relic.ground = (ShadowGround){
            .point = {valley_shrine_at[0] * UNIT, VALLEY_PEDESTAL_TOP * UNIT, -valley_shrine_at[1] * UNIT},
            .normal = {0.0f, 1.0f, 0.0f}};
        run->relic.proj_y = VALLEY_PLINTH_TOP * UNIT;
        run->relic.proj_lift = SHADOW_LIFT;
        run->relic.clip = false;
#else
        run->pedestal = (ShadowGround){
            .point = {valley_shrine_at[0] * UNIT, VALLEY_PEDESTAL_TOP * UNIT, -valley_shrine_at[1] * UNIT},
            .normal = {0.0f, 1.0f, 0.0f}};
#endif
        shadow_fits();
        debugf("VALLEY_SHADOW_PROXY,lantern_tris=%d,lantern_verts=%d,lantern_block=%d,post_tris=%d,post_verts=%d,"
               "post_block=%d,fitting=%d/%d\n",
               run->proxy_lantern.index_count / 3, run->proxy_lantern.vertex_count, proxy_block(&run->proxy_lantern),
               run->proxy_post.index_count / 3, run->proxy_post.vertex_count, proxy_block(&run->proxy_post),
               fx_stats.fitting, run->static_count);
    }
}

void valley_fx_set_shadows(LightConfig *L, int mode, float darkness) {
    L->shadow.mode = (uint8_t)(VALLEY_FX_ON(VALLEY_FX_SHADOWS) ? mode : SHADOW_OFF);
    L->shadow.darkness = darkness;
    L->shadow.blob_radius = SHADOW_BLOB_R;
    // Lifted over the ground they lie on, the standard depth test (lighting_init()'s
    // offset and bias): the decal mode needs a surface in the shadow's own plane
    L->shadow.depth_mode = SHADOW_DEPTH_OFFSET;
    L->shadow.offset = SHADOW_OFFSET_DEFAULT;
    L->shadow.depth_bias = SHADOW_DEPTH_BIAS_DEFAULT;
}

#if VALLEY_SHADOW_CHOICE
void valley_fx_set_shadow_style(int style) {
    if (style >= 0 && style < VALLEY_SHADOW_STYLES) shadow_style = (uint8_t)style;
}

int valley_fx_shadow_style(void) {
    return shadow_style;
}

const char *valley_fx_shadow_style_name(int style) {
    return style >= 0 && style < VALLEY_SHADOW_STYLES ? style_names[style] : "?";
}

void valley_fx_set_shadow_fix(int fix) {
    if (fix >= 0 && fix < VALLEY_FIXES) shadow_fix = (uint8_t)fix;
}

int valley_fx_shadow_fix(void) {
    return shadow_fix;
}

const char *valley_fx_shadow_fix_name(int fix) {
    return fix >= 0 && fix < VALLEY_FIXES ? fix_names[fix] : "?";
}
#endif

void valley_fx_set_panorama(bool on) {
    on = on && VALLEY_FX_ON(VALLEY_FX_PANORAMA);
    if (on && !skybox_active()) {
        if (!skybox_load("rom:/valley_sky.sprite")) debugf("valley: the panorama did not load\n");
    } else if (!on && skybox_active()) {
        skybox_unload();                // freed once the RDP is past the frames that draw it
    }
}

void valley_fx_update(Scene *scene, float dt) {
    const vec3_t eye = scene->camera.position;
    if (VALLEY_FX_ON(VALLEY_FX_FLAMES) && run) {
        for (int i = 0; i < VALLEY_LANTERNS; i++) anim_sprite_update(&run->flame_anim[i], dt);
    }
    if (VALLEY_FX_ON(VALLEY_FX_FIREFLIES)) {
        // An emitter far from the eye stops spawning; its fireflies live out
        // their blink (a few seconds), so walking up to it the swarm grows
        for (int i = 0; i < VALLEY_FLY_EMITTERS; i++)
            particle_emitter_set_active(fly_emitter[i], valley_within(to_engine(valley_fly_at[i]), eye, FLY_RANGE));
        PROF_BEGIN(PROF_PARTICLE_UPDATE);
        particle_update(dt);
        PROF_END(PROF_PARTICLE_UPDATE);
        fx_stats.fireflies = particle_alive_count();
    }
}

// A moving average over about 32 frames, as the profiler's
static void average(float *avg, uint32_t ticks) {
    const float us = (float)TICKS_TO_US(ticks);
    *avg = *avg > 0.0f ? *avg + (us - *avg) * (1.0f / 32.0f) : us;
}

// The post-draw (valley_scene.c) and valley_fx_shadows() run on the stack
// over the engine's drawing functions, whose pinned data lie a few hundred
// bytes below (tools/hot_data.py checks the margin), so both keep their frames
// at the ABI's least: whatever a drawing call needs comes from the heap block
// (`run`, reloaded after each call), and the work between the calls is done by
// the out-of-line helpers below, whose frames are gone before the call

// The relic's shadow this frame: its caster filled in the heap block, or
// none (out of its range, not shown)
static __attribute__((noinline)) RelicShadow relic_shadow(const Scene *scene, const Camera *cam, const LightConfig *L) {
    if (relic_index < 0 || relic_index >= scene->object_count || !relic_mesh) return RELIC_NONE;
    const SceneObject *o = &scene->objects[relic_index];
    if (!o->visible || !valley_within(o->position, cam->position, RELIC_SHADOW_RANGE)) return RELIC_NONE;
    mat4_from_srt(&run->relic_world, &o->scale, o->rotation.x, o->rotation.y, o->rotation.z, &o->position);
#if VALLEY_SHADOW_CHOICE
    run->relic.caster = (ShadowCaster){.mesh = relic_mesh, .model = &run->relic_world, .position = o->position,
                                       .bound_radius = RELIC_BOUND};
    // Its world sphere (it turns: the mesh's sphere under its matrix) and its
    // distance, for the clip's test and the fade
    mesh_world_sphere(&relic_mesh->bound_center, relic_mesh->bound_radius, &run->relic_world, &run->relic.sphere_c,
                      &run->relic.sphere_r);
    const float dx = o->position.x - cam->position.x, dy = o->position.y - cam->position.y;
    const float dz = o->position.z - cam->position.z;
    run->relic.d2 = dx * dx + dy * dy + dz * dz;
#else
    run->relic = (ShadowCaster){.mesh = relic_mesh, .model = &run->relic_world, .position = o->position,
                                .bound_radius = RELIC_BOUND};
#endif
    return L->shadow.mode == SHADOW_PROJECTED ? RELIC_PROJECTED : RELIC_BLOB;
}

// Which casters project this frame (Shadows = Projected): of those within
// SHADOW_RANGE whose ground fits the sun, the SHADOW_PROJECTED_MAX nearest, a
// caster that projected the frame before counted at SHADOW_KEEP times its
// squared distance (about 10 % nearer), so that one coming into range does
// not take a projection back and forth from another at the same distance.
// The rest keep blobs. Returns how many project
static __attribute__((noinline)) int choose_projected(void) {
    const vec3_t eye = run->cam->position;
    float key[VALLEY_LANTERNS + VALLEY_GATE_POSTS];
    const bool on = run->shadow_light.shadow.mode == SHADOW_PROJECTED;
    for (int i = 0; i < run->static_count; i++) {
        StaticShadow *s = &run->statics[i];
        const float dx = s->caster.position.x - eye.x, dy = s->caster.position.y - eye.y;
        const float dz = s->caster.position.z - eye.z;
        const float d2 = dx * dx + dy * dy + dz * dz;
#if VALLEY_SHADOW_CHOICE
        s->d2 = d2;                             // the fade's and the blobs' range read it
#endif
        key[i] = on && s->fits && d2 <= CAST_RANGE * CAST_RANGE ? d2 * (s->project ? SHADOW_KEEP : 1.0f) : -1.0f;
        s->project = false;
    }
    int n = 0;
    for (; n < SHADOW_PROJECTED_MAX; n++) {
        int best = -1;
        for (int i = 0; i < run->static_count; i++)
            if (key[i] >= 0.0f && (best < 0 || key[i] < key[best])) best = i;
        if (best < 0) break;
        run->statics[best].project = true;
        key[best] = -1.0f;
    }
    return n;
}

#if VALLEY_SHADOW_CHOICE
static void clip_decide(void);
#endif

// The frame's shadows set up in the heap block: false when none are drawn
// (the effect off, Lighting > Shadows = Off, no heap block). Every shadow
// takes the frame's light with the sun raised for the projection: the blobs
// read only its shadow settings
static __attribute__((noinline)) bool shadows_setup(const Scene *scene) {
    fx_stats.shadows = 0;
    fx_stats.projected = 0;
    const LightConfig *L = scene_view_light();
    if (!run || !VALLEY_FX_ON(VALLEY_FX_SHADOWS) || L->shadow.mode == SHADOW_OFF) return false;
    run->shadows_t0 = TICKS_READ();
    run->cam = scene_view_camera();
    run->shadow_light = *L;
    for (int k = 0; k < 3; k++) run->shadow_light.direction[k] = run->shadow_sun[k];
    run->next_static = 0;
#if VALLEY_SHADOW_CHOICE
    // SH2's fixes this frame (valley_fx.h): the range first, which the
    // choice of the projected casters reads
    run->clip = (shadow_fix & VALLEY_FIX_CLIP) != 0;
    run->fade = (shadow_fix & VALLEY_FIX_FADE) != 0 && shadow_style != VALLEY_SHADOW_HARD;
    run->range = run->fade ? SHADOW_RANGE_FADED : SHADOW_RANGE;
#if FIX_STATS
    run->clipped0 = shadow_clip_stats()->clipped;
    run->cut0 = shadow_clip_stats()->cut;
#endif
    run->faded = false;
    run->band = false;
    run->band_from2 = (SHADOW_FADE_FROM * run->range) * (SHADOW_FADE_FROM * run->range);
    fx_stats.faded = 0;
#endif
    run->projected = choose_projected();
    run->relic_shadow = relic_shadow(scene, run->cam, L);
#if VALLEY_SHADOW_CHOICE
    clip_decide();
    // The style (valley_fx.h): which blob, and the soft styles' two sweeps
    // (their blobs need a mode of their own, which projections cannot draw in)
    run->sweep = 0;
    run->blob = shadow_draw_blob_ground;
    run->blob_cfg = &shadow_cfg;
    run->pieces_left = 0;
    run->depth_bias = L->shadow.depth_bias;
    if (shadow_style >= VALLEY_SHADOW_SOFT) {
        run->sweep = 1;
        run->blob = shadow_draw_blob_soft;
    }
#endif
    return true;
}

#if VALLEY_SHADOW_CHOICE
// The stacked styles' next piece of the lantern in run->piece: the roof, the
// lamp, then the shaft. Stacked (4): each SHADOW_PIECE_STEP lower than the one
// before. By depth (5): all on the lantern's plane, each SHADOW_PIECE_DEPTH
// nearer in depth than the next (the light copy's depth bias, put back by
// next_static() before any other shadow). With Z written and the blender's
// strict depth test, a later piece is behind an earlier one wherever both
// fall, so the overlaps of their shadows darken once (if the step beats the
// depth noise: docs/LIGHTING.md, "Overlaps")
static const StaticShadow *next_piece(void) {
    const int k = --run->pieces_left;
    run->piece.caster.mesh = &run->proxy_piece[k];
    if (shadow_style == VALLEY_SHADOW_DEPTH)
        run->shadow_light.shadow.depth_bias = run->depth_bias - (float)k * SHADOW_PIECE_DEPTH;
    else
        run->piece.proj_lift = SHADOW_PROJ_LIFT + (float)k * SHADOW_PIECE_STEP;
    return &run->piece;
}

// After shadow_begin(): a blended style's pass (one mode batch and a colour)
static __attribute__((noinline)) void shadows_style(void) {
    if (shadow_style != VALLEY_SHADOW_HARD) shadow_pass_blend(&run->shadow_light, &shadow_blend[shadow_style]);
    run->faded = false;                         // a pass starts at its full strength
}

// Whether the frame's sweep draws a shadow of this kind (a projection or not)
static bool sweep_takes(bool projected) {
    return run->sweep == 0 || (run->sweep == 1) == projected;
}

// SH2's clip for a caster (a lantern drawn in pieces too: its pieces'
// shadows lie in its whole proxy's, their planes within slack of the middle
// one): the frame's prepared test on the caster's world sphere
static bool valley_clip(const StaticShadow *s, bool pieces) {
    const float slack = pieces && shadow_style == VALLEY_SHADOW_STACK ? SHADOW_PIECE_STEP * (LANTERN_PIECES - 1) * 0.5f
                                                                       : 0.0f;
    return shadow_clip_test_needs(&run->clip_test, &s->sphere_c, s->sphere_r, s->proj_y,
                                  run->shadow_light.shadow.offset + s->proj_lift + slack, slack);
}

_Static_assert(VALLEY_LANTERNS + VALLEY_GATE_POSTS <= 32, "FxRun.clip_known holds a bit per caster standing still");

// SH2's clip decided for every projected caster at once, after the casters
// and the relic are chosen and before the pass starts (next_static() reads
// .clip of a projected caster with the clip on): the test's preparation and
// its questions run here, once, not between the projections. Nothing at all
// with the clip off or no projection in the frame. The casters standing still
// keep their answers while the camera, the sun and the style do (a camera at
// rest asks only the relic, which turns); a moving camera prepares and asks
// every frame. Its time is ValleyFxStats.clip_us (the VALLEY_FIX rows; debug
// builds: FIX_STATS)
static __attribute__((noinline)) void clip_decide(void) {
    const bool relic = run->relic_shadow == RELIC_PROJECTED;
    if (!run->clip || (run->projected == 0 && !relic)) {
        run->clip_ready = run->clip_ready && run->clip;
        fx_stats.clip_us = 0.0f;
        return;
    }
#if FIX_STATS
    const uint32_t t0 = TICKS_READ();
#endif
    const float *sun = run->shadow_light.direction;
    if (!run->clip_ready || run->clip_style != shadow_style || memcmp(&run->clip_vp, &run->cam->vp, sizeof(mat4_t)) ||
        memcmp(run->clip_sun, sun, sizeof(run->clip_sun))) {
        shadow_clip_test_prepare(&run->clip_test, run->cam, &run->shadow_light);
        memcpy(&run->clip_vp, &run->cam->vp, sizeof(mat4_t));
        memcpy(run->clip_sun, sun, sizeof(run->clip_sun));
        run->clip_style = shadow_style;
        run->clip_known = 0;
        run->clip_ready = true;
    }
    // The casters standing still, then the relic (one question in the code)
    const bool stack = shadow_style >= VALLEY_SHADOW_STACK;
    for (int i = 0; i <= run->static_count; i++) {
        const bool is_relic = i == run->static_count;
        StaticShadow *s = is_relic ? &run->relic : &run->statics[i];
        if (is_relic ? !relic : (!s->project || (run->clip_known & (1u << i)))) continue;
        s->clip = valley_clip(s, !is_relic && stack && s->caster.mesh == &run->proxy_lantern);
        if (!is_relic) run->clip_known |= 1u << i;
    }
#if FIX_STATS
    average(&fx_stats.clip_us, (uint32_t)TICKS_DISTANCE(t0, TICKS_READ()));
#endif
}

// SH2's fade: a caster d2 (squared) from the eye, whose range is `range`, at
// the strength its distance gives (one colour command when it changes:
// shadow_pass_fade()); false when nothing of it is left (past the band). The
// blended styles with the fade on only; the hard style and the fade off:
// true. A caster inside the band's start with the full strength in force
// (every caster near the eye) costs a compare
static bool valley_fade(float d2, float range) {
    if (!run->fade) return true;
    const float start = SHADOW_FADE_FROM * range;
    const bool near = d2 <= start * start;
    if (near && !run->faded) return true;
#if FIX_STATS
    const uint32_t t0 = TICKS_READ();
#endif
    const float f = near ? 1.0f : shadow_fade_factor(d2, start, range);
    const bool draw = shadow_pass_fade(&run->shadow_light, &shadow_blend[shadow_style], f);
#if FIX_STATS
    run->fade_ticks += (uint32_t)TICKS_DISTANCE(t0, TICKS_READ());
#endif
    if (!draw) return false;
    run->faded = f < 1.0f;
    fx_stats.faded += run->faded;
    return true;
}

// The next shadow drawn this frame, or NULL: the casters standing still, then
// the relic. run->project_this says how: projected (chosen by
// choose_projected(): in range, its ground fitting; not culled by its foot, as
// a shadow that reaches into view from a foot outside it would pop, and
// shadow_draw_projected() culls the shadow by its own bounds), else a round
// blob, near enough and in view; the relic as relic_shadow() chose. The soft
// styles sweep twice: the projections in the blended pass, then the blobs in
// the soft one (shadow_pass_soft() between the two). With SH2's fade, each
// sweep takes the casters inside the band's start first and those in the band
// after them, so that the changes of strength come in a row with no change
// back between them (each is a call into cold code, shadow_pass_fade(), whose
// I-cache lines the projections then fetch again)
static __attribute__((noinline)) const StaticShadow *next_static(void) {
    run->shadow_light.shadow.depth_bias = run->depth_bias;     // after a piece of the depth style
    if (run->pieces_left > 0) return next_piece();
    for (;;) {
        while (run->next_static < run->static_count) {
            const StaticShadow *s = &run->statics[run->next_static++];
            run->project_this = s->project;
            if (!sweep_takes(s->project)) continue;
            if (run->fade && (s->d2 > run->band_from2) != run->band) continue;
            if ((s->project || (s->d2 <= CAST_RANGE * CAST_RANGE &&
                                camera_sphere_visible(run->cam, &s->caster.position, s->caster.bound_radius))) &&
                valley_fade(s->d2, run->range)) {
                run->proj_world.m[3][0] = s->caster.position.x;    // the proxy to its foot (column 3: the translation)
                run->proj_world.m[3][1] = s->caster.position.y;
                run->proj_world.m[3][2] = s->caster.position.z;
                fx_stats.shadows++;
                run->clip_this = run->clip && s->project && s->clip;
                if (shadow_style >= VALLEY_SHADOW_STACK && s->project && s->caster.mesh == &run->proxy_lantern) {
                    run->piece = *s;
                    run->pieces_left = LANTERN_PIECES;
                    return next_piece();
                }
                return s;
            }
        }
        if (run->fade && !run->band) {          // the casters in the fade's band after the near ones: their
            run->band = true;                   //   changes of strength in a row, no change back between them
            run->next_static = 0;
            continue;
        }
        if (run->next_static == run->static_count) {            // the relic, last
            run->next_static++;
            run->project_this = run->relic_shadow == RELIC_PROJECTED;
            if (run->relic_shadow != RELIC_NONE && sweep_takes(run->project_this) &&
                valley_fade(run->relic.d2, RELIC_SHADOW_RANGE)) {
                fx_stats.shadows++;
                run->clip_this = run->clip && run->project_this && run->relic.clip;
                return &run->relic;
            }
        }
        if (run->sweep == 1) {                  // the soft styles: their blobs now
            shadow_pass_soft(&run->shadow_light, &shadow_blend[shadow_style]);
            run->faded = false;                 // a pass starts at its full strength
            run->sweep = 2;
            run->next_static = 0;
            run->band = false;
            continue;
        }
        break;
    }
    fx_stats.projected = run->projected;
    return NULL;
}
#else
// The next caster standing still whose shadow is drawn this frame, or NULL;
// run->project_this says how: projected (chosen by choose_projected(): in
// range, its ground fitting; not culled by its foot, as a shadow that reaches
// into view from a foot outside it would pop, and shadow_draw_projected()
// culls the shadow by its own bounds), else a round blob, near enough and in
// view
static __attribute__((noinline)) const StaticShadow *next_static(void) {
    while (run->next_static < run->static_count) {
        const StaticShadow *s = &run->statics[run->next_static++];
        run->project_this = s->project;
        if (s->project || (valley_within(s->caster.position, run->cam->position, SHADOW_RANGE) &&
                           camera_sphere_visible(run->cam, &s->caster.position, s->caster.bound_radius))) {
            run->proj_world.m[3][0] = s->caster.position.x;    // the proxy to its foot (column 3: the translation)
            run->proj_world.m[3][1] = s->caster.position.y;
            run->proj_world.m[3][2] = s->caster.position.z;
            fx_stats.shadows++;
            return s;
        }
    }
    fx_stats.projected = run->projected;
    return NULL;
}
#endif

// The profiler's shadows slot and the VALLEY rows' shadow_us
static __attribute__((noinline)) void shadows_done(void) {
    const uint32_t ticks = (uint32_t)TICKS_DISTANCE(run->shadows_t0, TICKS_READ());
    if (g_prof_on) profiler_record(PROF_SHADOWS, ticks);
    average(&fx_stats.shadow_us, ticks);
#if VALLEY_SHADOW_CHOICE && FIX_STATS
    average(&fx_stats.fade_us, run->fade_ticks);
    run->fade_ticks = 0;
#endif
}

#if VALLEY_SHADOW_CHOICE
void valley_fx_shadows(const Scene *scene) {
    if (!shadows_setup(scene)) return;
    shadow_begin(run->cam, &run->shadow_light);
    shadows_style();
    // What stands near: the scenery has no proxies of its own (a Tiny3D
    // model's triangles live in blocks the CPU cannot read), so the lanterns
    // and the gate's posts project the valley's proxies where the ground
    // allows, and lay a round blob in the ground's plane elsewhere. Then the
    // relic: projected onto the plinth, or a blob on its pedestal's top. Its
    // projection passes through the pedestal, as the first showcase's relic
    // does: what the pedestal hides of it, its depth hides
    // With SH2's clip, a projection whose shadow reaches beside or under the
    // camera (decided once per caster by clip_decide()) through the clipped
    // path, every other one through the pinned call as before
    for (const StaticShadow *s; (s = next_static()) != NULL;) {
        if (!run->project_this)
            run->blob(run->cam, &run->shadow_light, &s->caster, &s->ground, run->blob_cfg);
        else if (run->clip_this)
            shadow_draw_projected_at_clip(run->cam, &run->shadow_light, &s->caster, s->proj_y, s->proj_lift);
        else
            shadow_draw_projected_at(run->cam, &run->shadow_light, &s->caster, s->proj_y, s->proj_lift);
    }
    shadow_end();
#if FIX_STATS
    fx_stats.clipped = (int)(shadow_clip_stats()->clipped - run->clipped0);
    fx_stats.cut = (int)(shadow_clip_stats()->cut - run->cut0);
#endif
    shadows_done();
}
#else
void valley_fx_shadows(const Scene *scene) {
    if (!shadows_setup(scene)) return;
    shadow_begin(run->cam, &run->shadow_light);
    // What stands near: the scenery has no proxies of its own (a Tiny3D
    // model's triangles live in blocks the CPU cannot read), so the lanterns
    // and the gate's posts project the valley's proxies where the ground
    // allows, and lay a round blob in the ground's plane elsewhere
    for (const StaticShadow *s; (s = next_static()) != NULL;) {
        if (run->project_this)
            shadow_draw_projected_at(run->cam, &run->shadow_light, &s->caster, s->ground.point.y, SHADOW_PROJ_LIFT);
        else
            shadow_draw_blob_ground(run->cam, &run->shadow_light, &s->caster, &s->ground, &shadow_cfg);
    }
    // The relic: projected onto the plinth (level ground: exact), or a blob
    // on its pedestal's top. The projection passes through the pedestal, as
    // the first showcase's relic does: what the pedestal hides of it, its
    // depth hides
    if (run->relic_shadow == RELIC_PROJECTED)
        shadow_draw_projected_at(run->cam, &run->shadow_light, &run->relic, VALLEY_PLINTH_TOP * UNIT, SHADOW_LIFT);
    else if (run->relic_shadow == RELIC_BLOB)
        shadow_draw_blob_ground(run->cam, &run->shadow_light, &run->relic, &run->pedestal, &shadow_cfg);
    if (run->relic_shadow != RELIC_NONE) fx_stats.shadows++;
    shadow_end();
    shadows_done();
}
#endif

void valley_fx_flames_begin(void) {
    fx_stats.flames = 0;
    if (!run) return;
    run->next_flame = 0;
    run->flame = (ValleyFlame){.bb = &flame_bb, .cam = scene_view_camera(), .light = &flame_light};
    run->flames_t0 = TICKS_READ();
}

const ValleyFlame *valley_fx_flame_next(void) {
    if (!run || !VALLEY_FX_ON(VALLEY_FX_FLAMES) || !anim_texture_ready(&flame_tex)) return NULL;
    const Camera *cam = run->flame.cam;
    while (run->next_flame < VALLEY_LANTERNS) {
        const int i = run->next_flame++;
        vec3_t box = to_engine(valley_lantern_at[i]);           // the fire box's centre
        box.y += FLAME_RISE;
        if (!valley_within(box, cam->position, FLAME_RANGE) || !camera_sphere_visible(cam, &box, FLAME_SIZE))
            continue;
        run->flame.at = valley_flame_at(box, cam->position, FLAME_FRONT);
        flame_bb.anim = &run->flame_anim[i];
        fx_stats.flames++;
        return &run->flame;
    }
    return NULL;
}

void valley_fx_flames_end(void) {
    if (run) average(&fx_stats.flame_us, TICKS_DISTANCE(run->flames_t0, TICKS_READ()));
}

// particle_draw() culls a particle whose depth is under the camera's near
// plane and reads nothing else of it but the matrices: a copy with the plane
// at FLY_NEAR cuts the near fireflies without a change to the pinned loop.
// In the heap block (432 bytes): out of the post-draw's frame and .bss
const Camera *valley_fx_fireflies_begin(void) {
    const Camera *cam = scene_view_camera();
    if (!run) return cam;
    run->fly_view = *cam;
    if (run->fly_view.near_plane < FLY_NEAR) run->fly_view.near_plane = FLY_NEAR;
    run->flies_t0 = TICKS_READ();
    return &run->fly_view;
}

void valley_fx_fireflies_end(void) {
    if (run && g_prof_on) profiler_record(PROF_PARTICLE_DRAW, (uint32_t)TICKS_DISTANCE(run->flies_t0, TICKS_READ()));
}

void valley_fx_cleanup(void) {
    if (VALLEY_FX_ON(VALLEY_FX_FIREFLIES)) {
        particle_cleanup();                     // the emitters, then the sheet they draw from
        anim_texture_free(&fly_tex);
    }
    if (VALLEY_FX_ON(VALLEY_FX_FLAMES) && run) {
        billboard_cleanup();
        anim_texture_free(&flame_tex);
    }
    if (VALLEY_FX_ON(VALLEY_FX_SHADOWS) && run) {
        mesh_cleanup(&run->proxy_lantern);      // read by the CPU only, as the rest of the block
        mesh_cleanup(&run->proxy_post);
#if VALLEY_SHADOW_CHOICE
        for (int i = 0; i < LANTERN_PIECES; i++) mesh_cleanup(&run->proxy_piece[i]);
#endif
    }
    fx_ground = NULL;
    for (int i = 0; i < VALLEY_FLY_EMITTERS; i++) fly_emitter[i] = -1;
    relic_index = -1;
    relic_mesh = NULL;
    flame_bb.anim = NULL;
    free(run);                                  // read by the CPU only: no wait for the RDP
    run = NULL;
    // The panorama: the scene manager unloads it after the scene's cleanup
}

const ValleyFxStats *valley_fx_stats(void) { return &fx_stats; }

#endif // ENGINE_T3D

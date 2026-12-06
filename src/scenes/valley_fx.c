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

#include <math.h>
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

// --- What stands in the valley (Blender units, valley_art.py) ---

// The sixteen lanterns' feet: valley_art.py's LANTERNS
static const float lantern_at[][3] = {
    {-2.9f, 12.0f, 0.0f}, {2.9f, 12.0f, 0.0f}, {-2.9f, 18.0f, 0.0f}, {2.9f, 18.0f, 0.0f},
    {-2.9f, 24.0f, 0.0f}, {2.9f, 24.0f, 0.0f}, {-2.9f, 38.0f, 3.0f}, {2.9f, 38.0f, 3.0f},
    {-2.9f, 44.0f, 3.0f}, {2.9f, 44.0f, 3.0f}, {-2.9f, 50.0f, 3.0f}, {2.9f, 50.0f, 3.0f},
    {-2.9f, 63.0f, 6.0f}, {2.9f, 63.0f, 6.0f}, {-2.9f, 67.0f, 6.0f}, {2.9f, 67.0f, 6.0f},
};
#define LANTERNS ((int)ARRAY_LEN(lantern_at))
// The gate's two posts, on their stone feet (radius 0.5)
static const float gate_post_at[][3] = {{-2.6f, 8.0f, 0.0f}, {2.6f, 8.0f, 0.0f}};
#define GATE_POSTS ((int)ARRAY_LEN(gate_post_at))
// The relic's pedestal (its top, 1.4 across) and the shrine's plinth (its upper step)
#define PEDESTAL_TOP   7.4f
#define PLINTH_TOP     6.5f
static const float shrine_at[2] = {0.0f, 73.0f};

static vec3_t to_engine(const float p[3]) {
    return (vec3_t){p[0] * UNIT, p[2] * UNIT, -p[1] * UNIT};
}

// --- Flames ---

#define FLAME_SHEET  "rom:/anim/valley_flame.anim"   // flame16 with a warm transparent entry (valley_fx_assets.py)
#define FLAME_RISE   (1.30f * UNIT)     // the fire box's centre above the lantern's foot (its paper: 1.1-1.5)
#define FLAME_SIZE   (0.30f * UNIT)     // the quad's side: the flame fills the paper's middle
#define FLAME_FRONT  (0.36f * UNIT)     // toward the eye from the box's centre: in front of the paper (its corners: 0.325)
#define FLAME_RANGE  (16.0f * UNIT)     // flames farther than this are not drawn (a few pixels)
// The flame shows its sheet's colours, lit by nothing: an ambient of 1 (the
// paper is lit the same way, baked), the sheet's own colours barely tinted
static const uint8_t flame_tint[3] = {255, 238, 210};

static AnimTexture   flame_tex;                 // static: the players and the billboards point at it
static AnimSprite    flame_anim[LANTERNS];      // AnimSprite is 16-byte aligned by its type
static BillboardData flame_bb[LANTERNS];
static vec3_t        flame_box[LANTERNS];       // each fire box's centre, engine units
static LightConfig   flame_light;

// --- Fireflies ---

#define FLY_SHEET    "rom:/anim/valley_fly.anim"     // sparkle16, likewise
#define FLY_EMITTERS 4
#define FLY_POOL     8                          // each: 32 in all
#define FLY_RANGE    (30.0f * UNIT)             // an emitter spawns while the eye is this near
// Over the grass beside the path, between the lanterns of the first two
// terraces, 1.2 units above the ground
static const float fly_at[FLY_EMITTERS][3] = {
    {0.0f, 15.0f, 1.2f}, {0.0f, 21.0f, 1.2f}, {0.0f, 41.0f, 4.2f}, {0.0f, 47.0f, 4.2f},
};
static AnimTexture fly_tex;
// The sheet's "blink" (a dot that grows to a star and shrinks), one pass over
// each firefly's life. Yellow-green, drifting. Alpha-blended, not additive:
// the RDP's additive sum wraps instead of saturating, and over the lanterns'
// lit grass the fireflies' cores came out blue and magenta (ares, E2)
static const ParticleEmitterDef firefly_fx = PARTICLE_EMITTER_DEF(
    .burst_count = 0, .spawn_rate = 3.6f, .lifetime_min = 1.4f, .lifetime_max = 3.0f,
    .velocity_min = {-0.30f * UNIT, -0.12f * UNIT, -0.30f * UNIT},
    .velocity_max = {0.30f * UNIT, 0.18f * UNIT, 0.30f * UNIT},
    .gravity = {0.0f, 0.0f, 0.0f}, .drag = 0.0f,
    .color_start = {215, 255, 120, 240}, .color_end = {170, 240, 80, 240},
    .scale_start = 5.0f, .scale_end = 5.0f,
    .spawn_shape = PARTICLE_SPAWN_SPHERE, .spawn_radius = 3.0f * UNIT,
    .blend_mode = PARTICLE_BLEND_ALPHA,
    .sheet = &fly_tex, .clip = 0, .anim_time = PARTICLE_ANIM_LIFE);
static int    fly_emitter[FLY_EMITTERS];
static vec3_t fly_pos[FLY_EMITTERS];

// --- Shadows ---

#define SHADOW_RANGE   (24.0f * UNIT)   // casters farther than this cast none (shadows are not fogged: keep them near)
#define RELIC_SHADOW_RANGE (16.0f * UNIT)  // the relic's: its projection is dear (its whole mesh), and small from farther
#define SHADOW_LIFT    3.0f             // engine units along the ground's normal: over the terrain's depth
#define SHADOW_BLOB_R  64.0f            // ShadowConfig.blob_radius: a caster of bound 40 gets a blob of half 32
// Each caster's bound, which sizes its blob (shadow.h: blob_radius x bound / 80)
#define LANTERN_BOUND  (0.62f * UNIT)   // half 0.5 units: the foot's square (0.36) and a rim
#define GATE_BOUND     (0.82f * UNIT)   // half 0.65: the stone foot (0.5) and a rim
#define RELIC_BOUND    (0.85f * UNIT)   // half 0.68: inside the pedestal's top (0.7)

typedef struct {
    ShadowCaster caster;
    ShadowGround ground;                        // found once at init: nothing moves
} StaticShadow;
static StaticShadow statics[LANTERNS + GATE_POSTS];
static int          static_count;
static ShadowGround pedestal_ground;
static const Mesh  *relic_mesh;
static int          relic_index = -1;
static mat4_t       relic_world;                // the projection reads it: static, out of the frame

static ValleyFxStats fx_stats;
static bool          fx_ready;

// The ground under (x, z): the height field's surface (its posts and boxes
// are solids, not ground), else the given level
static ShadowGround ground_at(const HeightField *hf, float x, float z, float level) {
    HeightFieldSample s;
    if (hf && heightfield_sample(hf, x, z, &s))
        return (ShadowGround){.point = {x, s.height, z}, .normal = s.normal};
    return (ShadowGround){.point = {x, level, z}, .normal = {0.0f, 1.0f, 0.0f}};
}

static void add_static(const float at[3], float bound, const HeightField *hf) {
    const vec3_t p = to_engine(at);
    statics[static_count++] = (StaticShadow){
        .caster = {.mesh = NULL, .model = NULL, .position = p, .bound_radius = bound},
        .ground = ground_at(hf, p.x, p.z, p.y),
    };
}

void valley_fx_init(Scene *scene, const HeightField *ground, const Mesh *relic, int relic_object) {
    (void)scene;
    fx_stats = (ValleyFxStats){0};
    relic_mesh = relic;
    relic_index = relic_object;
    static_count = 0;
    for (int i = 0; i < FLY_EMITTERS; i++) fly_emitter[i] = -1;

    // Flames: the sheet fits TMEM whole (64x32 CI4 of 16x16 frames), so every
    // flame of a frame shares one upload
    if (VALLEY_FX_ON(VALLEY_FX_FLAMES)) {
        billboard_init();
        anim_texture_load(&flame_tex, FLAME_SHEET, GAME_SHOWCASE_SHEET_SLOT_LO, GAME_SHOWCASE_SHEET_SLOT_HI);
        for (int i = 0; i < LANTERNS; i++) {
            vec3_t c = to_engine(lantern_at[i]);
            c.y += FLAME_RISE;
            flame_box[i] = c;
            anim_sprite_init(&flame_anim[i], &flame_tex.sheet);
            anim_sprite_play_name(&flame_anim[i], "burn");
            anim_sprite_set_speed(&flame_anim[i], valley_flame_speed(i));
            anim_sprite_advance(&flame_anim[i], valley_flame_start(i));
            flame_bb[i] = BILLBOARD_DATA(.mode = BILLBOARD_CYLINDRICAL, .width = FLAME_SIZE, .height = FLAME_SIZE,
                                         .color = {flame_tint[0], flame_tint[1], flame_tint[2]},
                                         .anim = &flame_anim[i], .sheet = &flame_tex);
        }
        lighting_init(&flame_light);
        flame_light.ambient[0] = flame_light.ambient[1] = flame_light.ambient[2] = 1.0f;
        flame_light.sun_intensity = 0.0f;
        flame_light.specular_intensity = 0.0f;
        flame_light.point_light_count = 0;
    }

    // Fireflies: one definition, four emitters of eight. The sheet first: an
    // emitter is made only with its sheet loaded
    if (VALLEY_FX_ON(VALLEY_FX_FIREFLIES)) {
        particle_init();
        anim_texture_load(&fly_tex, FLY_SHEET, GAME_SHOWCASE_SHEET_SLOT_LO, GAME_SHOWCASE_SHEET_SLOT_HI);
        for (int i = 0; i < FLY_EMITTERS; i++) {
            fly_pos[i] = to_engine(fly_at[i]);
            fly_emitter[i] = particle_emitter_create(&firefly_fx, fly_pos[i], FLY_POOL);
        }
    }

    // Shadows: the casters stand still, so the ground under each is found
    // once (the walker's field, its surface)
    if (VALLEY_FX_ON(VALLEY_FX_SHADOWS)) {
        for (int i = 0; i < LANTERNS; i++) add_static(lantern_at[i], LANTERN_BOUND, ground);
        for (int i = 0; i < GATE_POSTS; i++) add_static(gate_post_at[i], GATE_BOUND, ground);
        pedestal_ground = (ShadowGround){
            .point = {shrine_at[0] * UNIT, PEDESTAL_TOP * UNIT, -shrine_at[1] * UNIT}, .normal = {0.0f, 1.0f, 0.0f}};
    }
    fx_ready = true;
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

void valley_fx_set_panorama(bool on) {
    on = on && VALLEY_FX_ON(VALLEY_FX_PANORAMA);
    if (on && !skybox_active()) {
        if (!skybox_load("rom:/valley_sky.sprite")) debugf("valley: the panorama did not load\n");
    } else if (!on && skybox_active()) {
        skybox_unload();                // freed once the RDP is past the frames that draw it
    }
}

void valley_fx_update(Scene *scene, float dt) {
    if (!fx_ready) return;
    const vec3_t eye = scene->camera.position;
    if (VALLEY_FX_ON(VALLEY_FX_FLAMES)) {
        for (int i = 0; i < LANTERNS; i++) anim_sprite_update(&flame_anim[i], dt);
    }
    if (VALLEY_FX_ON(VALLEY_FX_FIREFLIES)) {
        // An emitter far from the eye stops spawning; its fireflies live out
        // their blink (a few seconds), so walking up to it the swarm grows
        for (int i = 0; i < FLY_EMITTERS; i++)
            particle_emitter_set_active(fly_emitter[i], valley_within(fly_pos[i], eye, FLY_RANGE));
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

void valley_fx_shadows(const Scene *scene) {
    fx_stats.shadows = 0;
    const LightConfig *L = scene_view_light();
    if (!fx_ready || !VALLEY_FX_ON(VALLEY_FX_SHADOWS) || L->shadow.mode == SHADOW_OFF) return;
    const uint32_t t0 = TICKS_READ();
    const Camera *cam = scene_view_camera();
    const ShadowGroundConfig cfg = SHADOW_GROUND_CONFIG(.lift = SHADOW_LIFT);
    PROF_BEGIN(PROF_SHADOWS);
    shadow_begin(cam, L);
    // Blobs under what stands near: the scenery has no proxies (a Tiny3D
    // model's triangles live in blocks the CPU cannot read), so a blob in
    // either mode, in the ground's plane
    for (int i = 0; i < static_count; i++) {
        const StaticShadow *s = &statics[i];
        if (!valley_within(s->caster.position, cam->position, SHADOW_RANGE) ||
            !camera_sphere_visible(cam, &s->caster.position, s->caster.bound_radius))
            continue;
        shadow_draw_blob_ground(cam, L, &s->caster, &s->ground, &cfg);
        fx_stats.shadows++;
    }
    // The relic: projected onto the plinth (level ground: exact), or a blob
    // on its pedestal's top. The projection passes through the pedestal, as
    // the first showcase's relic does: what the pedestal hides of it, its
    // depth hides
    if (relic_index >= 0 && relic_index < scene->object_count && relic_mesh) {
        const SceneObject *o = &scene->objects[relic_index];
        if (o->visible && valley_within(o->position, cam->position, RELIC_SHADOW_RANGE)) {
            mat4_from_srt(&relic_world, &o->scale, o->rotation.x, o->rotation.y, o->rotation.z, &o->position);
            const ShadowCaster c = {.mesh = relic_mesh, .model = &relic_world, .position = o->position,
                                    .bound_radius = RELIC_BOUND};
            if (L->shadow.mode == SHADOW_PROJECTED) shadow_draw_projected_at(cam, L, &c, PLINTH_TOP * UNIT, SHADOW_LIFT);
            else shadow_draw_blob_ground(cam, L, &c, &pedestal_ground, &cfg);
            fx_stats.shadows++;
        }
    }
    shadow_end();
    PROF_END(PROF_SHADOWS);
    average(&fx_stats.shadow_us, TICKS_DISTANCE(t0, TICKS_READ()));
}

void valley_fx_flames(void) {
    fx_stats.flames = 0;
    if (!fx_ready || !VALLEY_FX_ON(VALLEY_FX_FLAMES) || !anim_texture_ready(&flame_tex)) return;
    const uint32_t t0 = TICKS_READ();
    const Camera *cam = scene_view_camera();
    for (int i = 0; i < LANTERNS; i++) {
        if (!valley_within(flame_box[i], cam->position, FLAME_RANGE) ||
            !camera_sphere_visible(cam, &flame_box[i], FLAME_SIZE))
            continue;
        const vec3_t at = valley_flame_at(flame_box[i], cam->position, FLAME_FRONT);
        billboard_draw_at(&flame_bb[i], &at, cam, &flame_light);
        fx_stats.flames++;
    }
    average(&fx_stats.flame_us, TICKS_DISTANCE(t0, TICKS_READ()));
}

void valley_fx_cleanup(void) {
    if (!fx_ready) return;
    if (VALLEY_FX_ON(VALLEY_FX_FIREFLIES)) {
        particle_cleanup();                     // the emitters, then the sheet they draw from
        anim_texture_free(&fly_tex);
    }
    if (VALLEY_FX_ON(VALLEY_FX_FLAMES)) {
        billboard_cleanup();
        anim_texture_free(&flame_tex);
    }
    for (int i = 0; i < FLY_EMITTERS; i++) fly_emitter[i] = -1;
    relic_index = -1;
    relic_mesh = NULL;
    static_count = 0;
    fx_ready = false;
    // The panorama: the scene manager unloads it after the scene's cleanup
}

const ValleyFxStats *valley_fx_stats(void) { return &fx_stats; }

#endif // ENGINE_T3D

#include <string.h>
#include "test.h"
#include "render/particle_internal.h"

// Particle simulation (particle.c): each emitter's slice of the pool is
// updated with that emitter's definition (D14), lifetimes expire, bursts and
// continuous spawning respect the slice, destroy compacts the pool.

static const ParticleEmitterDef def_fall = {
    .burst_count = 4, .lifetime_min = 1.0f, .lifetime_max = 1.0f,
    .gravity = {0, -100, 0},
    .color_start = {255, 0, 0, 255}, .color_end = {0, 0, 255, 0},
    .scale_start = 10.0f, .scale_end = 20.0f,
    .spawn_shape = PARTICLE_SPAWN_POINT,
};

static const ParticleEmitterDef def_rise = {
    .burst_count = 2, .lifetime_min = 0.5f, .lifetime_max = 0.5f,
    .gravity = {0, 100, 0},
    .color_start = {255, 255, 255, 255}, .color_end = {255, 255, 255, 255},
    .scale_start = 10.0f, .scale_end = 20.0f,
    .spawn_shape = PARTICLE_SPAWN_POINT,
};

static const ParticleEmitterDef def_stream = {
    .spawn_rate = 10.0f, .lifetime_min = 5.0f, .lifetime_max = 5.0f,
    .scale_start = 1.0f, .scale_end = 1.0f,
    .spawn_shape = PARTICLE_SPAWN_POINT,
};

static void test_particle_emitters(void) {
    particle_init();
    int a = particle_emitter_create(&def_fall, (vec3_t){0, 0, 0}, 8);
    int b = particle_emitter_create(&def_rise, (vec3_t){100, 0, 0}, 4);
    CHECK(a == 0 && b == 1);
    CHECK(particle_pool_allocated == 12);
    particle_emitter_burst(a);
    particle_emitter_burst(b);
    CHECK(particle_alive_count() == 6);

    particle_update(0.25f);
    const Particle *pa = &particle_pool[0];        // emitter a's slice: 0..7
    const Particle *pb = &particle_pool[8];        // emitter b's slice: 8..11
    CHECK_NEAR(pa->velocity.y, -25.0f, 1e-4);      // own gravity, not the other emitter's
    CHECK_NEAR(pb->velocity.y, 25.0f, 1e-4);
    CHECK_NEAR(pa->position.y, -6.25f, 1e-4);      // velocity first, then position
    CHECK_NEAR(pa->scale, 12.5f, 1e-3);            // a quarter through its life
    CHECK(pa->color[0] == 191 && pa->color[2] == 63);
    CHECK_NEAR(pb->scale, 15.0f, 1e-3);            // half through (0.5 s lifetime)

    particle_update(0.3f);                         // b's particles expire, a's live on
    CHECK(particle_alive_count() == 4);

    particle_emitter_destroy(b);                   // top of the pool: allocation shrinks
    CHECK(particle_pool_allocated == 8);
    particle_emitter_destroy(a);
    CHECK(particle_pool_allocated == 0 && particle_alive_count() == 0);
    particle_cleanup();
}

static void test_particle_continuous(void) {
    particle_init();
    int e = particle_emitter_create(&def_stream, (vec3_t){0, 0, 0}, 2);
    particle_emitter_set_active(e, true);
    particle_update(0.35f);                        // 3.5 due, the slice holds 2
    CHECK(particle_alive_count() == 2);
    CHECK(particle_emitters[e].spawn_accum == 0.0f);   // backlog dropped when full
    particle_cleanup();
}

// particle_draw() draws the alpha batch, then the additive one (D13):
// particle_batches() groups every emitter's slice under its blend mode
static void test_particle_batches(void) {
    static const ParticleEmitterDef def_smoke = {
        .burst_count = 3, .lifetime_min = 1.0f, .lifetime_max = 1.0f,
        .scale_start = 1.0f, .scale_end = 1.0f,
        .spawn_shape = PARTICLE_SPAWN_POINT, .blend_mode = PARTICLE_BLEND_ALPHA,
    };
    ParticleBatch batch[PARTICLE_BLEND_COUNT];
    particle_init();
    CHECK(particle_batches(batch) == 0);
    int a = particle_emitter_create(&def_fall, (vec3_t){0, 0, 0}, 8);    // additive: [0, 8)
    int s = particle_emitter_create(&def_smoke, (vec3_t){0, 0, 0}, 5);   // alpha:    [8, 13)
    int r = particle_emitter_create(&def_rise, (vec3_t){0, 0, 0}, 4);    // additive: [13, 17)
    particle_emitter_burst(a);
    particle_emitter_burst(s);
    particle_emitter_burst(r);
    CHECK(particle_batches(batch) == 9);
    const ParticleBatch *add = &batch[PARTICLE_BLEND_ADDITIVE], *alp = &batch[PARTICLE_BLEND_ALPHA];
    CHECK(add->count == 6 && add->slices == 2);
    CHECK(add->from[0] == 0 && add->to[0] == 8 && add->from[1] == 13 && add->to[1] == 17);
    CHECK(alp->count == 3 && alp->slices == 1);
    CHECK(alp->from[0] == 8 && alp->to[0] == 13);

    particle_emitter_destroy(s);                   // its slice leaves the batches
    CHECK(particle_batches(batch) == 6);
    CHECK(batch[PARTICLE_BLEND_ALPHA].slices == 0 && batch[PARTICLE_BLEND_ADDITIVE].slices == 2);
    particle_cleanup();
    CHECK(particle_batches(batch) == 0);
}

// Running out is a normal condition (F22): -1 from every call past a limit
// (debug builds log each limit once), and nothing already reserved changes
static void test_particle_limits(void) {
    particle_cleanup();
    CHECK(particle_emitter_create(&def_fall, VEC3_ZERO, 4) == -1);        // before particle_init()
    particle_init();
    CHECK(particle_emitter_create(NULL, VEC3_ZERO, 4) == -1);
    CHECK(particle_emitter_create(&def_fall, VEC3_ZERO, -1) == -1);
    CHECK(particle_pool_allocated == 0);

    // Every emitter in use
    for (int i = 0; i < PARTICLE_MAX_EMITTERS; i++)
        CHECK(particle_emitter_create(&def_fall, VEC3_ZERO, 1) == i);
    CHECK(particle_emitter_create(&def_fall, VEC3_ZERO, 1) == -1);
    CHECK(particle_emitter_create(&def_rise, VEC3_ZERO, 1) == -1);
    CHECK(particle_pool_allocated == PARTICLE_MAX_EMITTERS);
    particle_cleanup();

    // The pool full
    particle_init();
    int a = particle_emitter_create(&def_fall, VEC3_ZERO, PARTICLE_MAX_POOL - 4);
    CHECK(a == 0);
    CHECK(particle_emitter_create(&def_rise, VEC3_ZERO, 5) == -1);
    CHECK(particle_emitter_create(&def_rise, VEC3_ZERO, 5) == -1);
    CHECK(particle_emitter_create(&def_rise, VEC3_ZERO, 4) == 1);          // exactly what is left
    CHECK(particle_pool_allocated == PARTICLE_MAX_POOL);
    CHECK(particle_emitter_create(&def_rise, VEC3_ZERO, 1) == -1);
    particle_cleanup();
}

// The default definition shows something (F21): a burst of visible
// particles, and a stream while active; a zeroed one shows nothing
static const ParticleEmitterDef def_default = PARTICLE_EMITTER_DEF_DEFAULT;
static const ParticleEmitterDef def_sparks = PARTICLE_EMITTER_DEF(.burst_count = 3, .spawn_rate = 0.0f,
                                                                  .color_start = {255, 200, 80, 255});
static const ParticleEmitterDef def_plain_c = {PARTICLE_EMITTER_DEF_DEFAULT_FIELDS, .scale_start = 9.0f};
static const ParticleEmitterDef def_zero;

static void test_particle_default(void) {
    CHECK(def_default.burst_count > 0 && def_default.spawn_rate > 0.0f);
    CHECK(def_default.lifetime_min > 0.0f && def_default.lifetime_max >= def_default.lifetime_min);
    CHECK(def_default.color_start[3] > 0 && def_default.scale_start > 0.0f);
    CHECK(def_sparks.burst_count == 3 && def_sparks.spawn_rate == 0.0f && def_sparks.color_start[1] == 200);
    CHECK(def_sparks.lifetime_max == def_default.lifetime_max && def_sparks.scale_end == def_default.scale_end);
    CHECK(def_plain_c.scale_start == 9.0f && def_plain_c.burst_count == def_default.burst_count);

    particle_init();
    int e = particle_emitter_create(&def_default, VEC3_ZERO, 32);
    int z = particle_emitter_create(&def_zero, VEC3_ZERO, 32);
    particle_emitter_burst(e);
    particle_emitter_burst(z);
    CHECK(particle_alive_count() == def_default.burst_count);
    particle_update(0.1f);
    int visible = 0;
    for (int i = 0; i < 32; i++) {
        const Particle *p = &particle_pool[i];
        visible += p->alive && p->scale > 0.0f && p->color[3] > 0 && p->position.y > 0.0f;   // rising
    }
    CHECK(visible == def_default.burst_count);
    particle_emitter_set_active(e, true);
    particle_emitter_set_active(z, true);
    particle_update(0.5f);
    CHECK(particle_alive_count() > def_default.burst_count);   // the stream adds to it
    for (int i = 32; i < 64; i++) CHECK(!particle_pool[i].alive);   // the zeroed one: nothing ever
    particle_cleanup();
}

// Textured particles (Phase 3 S7b): the sheet is checked at create, each
// particle's frame follows its age (or one pass over its life), and the
// batches mark the textured slices. The AnimTexture is filled by hand: the
// simulation reads only its fields (the slot and the TMEM test are
// anim_texture.c's, on the N64). The placeholder sheet's "count": 8 frames
// in a 4 x 2 grid at 8 fps, a loop of one second (8192 ticks a frame).
static AnimTexture sheet_tex;
static const ParticleEmitterDef def_tex_age = PARTICLE_EMITTER_DEF(
    .burst_count = 2, .spawn_rate = 0.0f, .lifetime_min = 2.0f, .lifetime_max = 2.0f,
    .velocity_min = {0, 0, 0}, .velocity_max = {0, 0, 0}, .sheet = &sheet_tex, .clip = 0);
static const ParticleEmitterDef def_tex_life = PARTICLE_EMITTER_DEF(
    .burst_count = 1, .spawn_rate = 0.0f, .lifetime_min = 2.0f, .lifetime_max = 2.0f,
    .sheet = &sheet_tex, .clip = 0, .anim_time = PARTICLE_ANIM_LIFE, .blend_mode = PARTICLE_BLEND_ALPHA);
static const ParticleEmitterDef def_tex_noclip = PARTICLE_EMITTER_DEF(.sheet = &sheet_tex, .clip = 9);

static void test_particle_textured(void) {
    memset(&sheet_tex, 0, sizeof(sheet_tex));
    particle_init();
    CHECK(particle_emitter_create(&def_tex_age, VEC3_ZERO, 4) == -1);      // not loaded
    CHECK(anim_sheet_load(&sheet_tex.sheet, "build/anim/flipbook.anim") == ANIM_LOAD_OK);
    sheet_tex.loaded = true;
    sheet_tex.slot = 8;
    CHECK(particle_emitter_create(&def_tex_age, VEC3_ZERO, 4) == -1);      // its image does not fit TMEM whole
    sheet_tex.whole = true;
    CHECK(particle_emitter_create(&def_tex_noclip, VEC3_ZERO, 4) == -1);   // no clip 9
    // A frame origin past a byte: 4 columns of 86 texels start the last at 258
    sheet_tex.sheet.frame_w = 86;
    CHECK(particle_emitter_create(&def_tex_age, VEC3_ZERO, 4) == -1);
    sheet_tex.sheet.frame_w = 85;                                          // 255: the largest that fits
    CHECK(particle_sheet_origins_fit(&sheet_tex.sheet));
    sheet_tex.sheet.frame_w = 32;
    CHECK(particle_pool_allocated == 0);

    int f = particle_emitter_create(&def_fall, VEC3_ZERO, 4);              // a flat one beside them
    int a = particle_emitter_create(&def_tex_age, VEC3_ZERO, 4);
    int l = particle_emitter_create(&def_tex_life, VEC3_ZERO, 2);
    CHECK(f == 0 && a == 1 && l == 2);
    particle_emitter_burst(f);
    particle_emitter_burst(a);
    particle_emitter_burst(l);
    const Particle *pa = &particle_pool[4], *pl = &particle_pool[8];
    CHECK(pa->alive && pa->frame_s == 0 && pa->frame_t == 0);          // born on the clip's first frame

    // By age: 3/16 s is 12288 ticks, frame 1; 7/16 s, 28672 ticks, frame 3
    particle_update(0.1875f);
    CHECK(pa->frame_s == 32 && pa->frame_t == 0);
    particle_update(0.25f);
    CHECK(pa->frame_s == 96 && pa->frame_t == 0);
    particle_update(0.0625f);                                              // 1/2 s: frame 4, the second row
    CHECK(pa->frame_s == 0 && pa->frame_t == 32);
    particle_update(0.75f);                                                // 5/4 s: the loop again, frame 2
    CHECK(pa->frame_s == 64 && pa->frame_t == 0);
    // Over the life: 5/4 of its 2 s is 5/8 of a pass, frame 5
    CHECK(pl->frame_s == 32 && pl->frame_t == 32);

    ParticleBatch batch[PARTICLE_BLEND_COUNT];
    CHECK(particle_batches(batch) == 2 + 1);                              // the flat ones lived 1 s
    const ParticleBatch *add = &batch[PARTICLE_BLEND_ADDITIVE], *alp = &batch[PARTICLE_BLEND_ALPHA];
    CHECK(add->slices == 2 && add->textured == 0x2);   // the flat emitter, then the textured one
    CHECK(alp->slices == 1 && alp->textured == 0x1);
    CHECK(add->from[1] == particle_emitters[a].pool_start && alp->from[0] == particle_emitters[l].pool_start);
    // Their particles gone, the textured slices leave the batches (no mode
    // and bind for nothing); the flat one stays, as it always did
    particle_update(1.0f);
    CHECK(particle_batches(batch) == 0);
    CHECK(add->slices == 1 && add->textured == 0 && alp->slices == 0);
    particle_cleanup();
    anim_sheet_free(&sheet_tex.sheet);
}

void run_particle_tests(void) {
    RUN_TEST(test_particle_limits);
    RUN_TEST(test_particle_default);
    RUN_TEST(test_particle_emitters);
    RUN_TEST(test_particle_continuous);
    RUN_TEST(test_particle_batches);
    RUN_TEST(test_particle_textured);
}

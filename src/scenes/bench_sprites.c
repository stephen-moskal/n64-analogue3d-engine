// Bench = Sprites (ROADMAP_v2 Phase 3 S7b, docs/SPRITE_ANIM.md): animated
// billboards and textured particles, behind the benchmark scene's kind
// interface (bench_kind.h). param = variant * 1000 + count (billboards, or
// particles for the particle variants).
//
// Billboards are drawn by this kind's draw hook with billboard_draw_at() (no
// scene objects: up to 64), on a grid around the origin, each with its own
// player (one memalign(16) array) started at its own frame, so a step shows
// every frame of its sheets at once:
//   0 one sheet larger than TMEM (gem_spin, 32x32 frames: a frame uploaded
//     at a time), drawn in list order (frames mixed)
//   1 the same, drawn grouped by frame (the order made in the update): one
//     upload per frame shown
//   2 one sheet that fits TMEM whole (gem_spin16): one upload for all frames
//   3 four such sheets (gem_spin16, flame16, sparkle16, flipbook16), drawn
//     grouped by sheet: one upload per sheet
//   4 static billboards (the tree's texture), the reference without animation
// Particles: four continuous emitters at the corners, as Bench = All's
// Particles steps (the same definition, slice = count / 4, rate = slice /
// lifetime), so flat and textured compare in one ROM:
//   5 flat additive, 6 flat alpha, 7 textured additive (flame16, a frame by
//   age), 8 textured alpha, 9 textured, two alpha and two additive
//  10 mixed: 32 billboards of two whole sheets and 128 textured particles
//     sharing one of them
//  11 16 textured particles drawn large (alpha, scale 40 -> 24, slow): no
//     cost comparison, the picture: at Bench = All's size (5-10, cost steps)
//     a particle is a few pixels, too small to recognise its frame. Its
//     emitters are run for a lifetime at setup, so the step starts full,
//     with particles of every age (four frames of the clip per emitter) when
//     BENCH_SHOTS=1 takes the picture halfway through the warm-up; at its
//     own rate the first particle would only spawn then
//
// A BENCH_SPRITES row per step: the uploads per frame next to the distinct
// sheets drawn (`uploads_ok`: no more uploads than sheets, for the steps
// whose sheets fit TMEM whole), their bytes, the TMEM owner's hits and
// misses, triangles, the billboards' time (the draw hook, timed) and the
// particles' (the profiler's particle_draw), each per sprite. A
// BENCH_SPRITES_SHEET row per sheet once per run (status, slot, whole, heap).

#include <libdragon.h>
#include <malloc.h>
#include <string.h>
#include "bench_kind.h"
#include "game_textures.h"
#include "../render/anim_texture.h"
#include "../render/billboard.h"
#include "../render/particle.h"
#include "../render/texture.h"
#include "../debug/stats.h"
#include "../debug/profiler.h"
#include "../debug/frametime.h"
#include "../engine/engine.h"

enum {
    SPRV_BIG, SPRV_BIG_GROUPED, SPRV_WHOLE, SPRV_WHOLE4, SPRV_STATIC,
    SPRV_FLAT_ADD, SPRV_FLAT_ALPHA, SPRV_TEX_ADD, SPRV_TEX_ALPHA, SPRV_TEX_MIXED,
    SPRV_MIXED, SPRV_TEX_LARGE,
    SPRV_COUNT
};
static const char *const spr_desc[SPRV_COUNT] = {
    "%d billboards, sheet > TMEM", "%d billboards, > TMEM, by frame", "%d billboards, 1 sheet whole",
    "%d billboards, 4 sheets whole", "%d static billboards",
    "%d flat particles, additive (cost)", "%d flat particles, alpha (cost)", "%d tex particles, additive (cost)",
    "%d tex particles, alpha (cost)", "%d tex particles, mixed (cost)", "32 billboards + %d tex particles",
    "%d tex particles, large: the frames",
};

// The sheets, all loaded once per run into slots 8-15 (the scene's own
// textures take 0-7)
enum { SHEET_BIG, SHEET_GEM16, SHEET_FLAME16, SHEET_SPARKLE16, SHEET_FLIP16, SHEET_COUNT };
static const char *const sheet_path[SHEET_COUNT] = {
    "rom:/anim/gem_spin.anim", "rom:/anim/gem_spin16.anim", "rom:/anim/flame16.anim",
    "rom:/anim/sparkle16.anim", "rom:/anim/flipbook16.anim",
};
#define SPR_SLOT_LO       GAME_SHEET_SLOT_LO
#define SPR_SLOT_HI       GAME_SHEET_SLOT_HI
#define SPR_MAX_BB        64
#define SPR_BB_SIZE       80.0f        // world units: about 16 pixels from the camera path's 1100
#define SPR_BB_SPACING    100.0f
#define SPR_BB_Y          60.0f
#define SPR_DT            (1.0f / 60.0f)  // frame-locked, as the camera path
#define SPR_MIXED_BB      32
#define SPR_LARGE_LIFE    2.0f          // variant 11: seconds a particle lives
// Variant 11's prewarm: one lifetime and a quarter second, so the picture
// halfway through the warm-up falls between two spawns of each emitter, never
// in the frame or two between its oldest particle's death and the next spawn
#define SPR_LARGE_PREWARM (SPR_LARGE_LIFE + 0.25f)

static AnimTexture  sheets[SHEET_COUNT];
static int          sheet_heap[SHEET_COUNT];
static bool         sheets_loaded, hdr_printed;
static AnimSprite  *players;            // [SPR_MAX_BB], 16-byte aligned, while the run is in the kind
static BillboardData bb[SPR_MAX_BB];
static vec3_t       bb_pos[SPR_MAX_BB];
static uint8_t      bb_order[SPR_MAX_BB];

// The step
static int  step_variant, step_bb, step_particles, step_sheets;
static bool step_whole;                 // every sheet drawn fits TMEM whole
static bool step_grouped_by_frame;
static int  emitters[4] = {-1, -1, -1, -1};

// Over the measured frames
static uint32_t acc_frames, acc_uploads, acc_bytes, acc_hits, acc_misses, acc_tris, acc_pdrawn, acc_bb_ticks, acc_bb_draws;

// Bench = All's Particles definition (benchmark_scene.c), and its textured
// twins: the same motion, sizes and colours, a frame of flame16's "burn" by
// age. Static: the emitters keep the pointers
#define SPR_PARTICLE_FIELDS                                                         \
    .burst_count = 0, .spawn_rate = 8.0f, .lifetime_min = 0.9f, .lifetime_max = 0.9f, \
    .velocity_min = {-30.0f, 40.0f, -30.0f}, .velocity_max = {30.0f, 90.0f, 30.0f},    \
    .gravity = {0.0f, -20.0f, 0.0f}, .drag = 0.2f,                                    \
    .color_start = {255, 200, 80, 255}, .color_end = {200, 60, 20, 0},                \
    .scale_start = 7.0f, .scale_end = 3.0f,                                           \
    .spawn_shape = PARTICLE_SPAWN_SPHERE, .spawn_radius = 20.0f
static ParticleEmitterDef def_flat[2], def_tex[2];      // [0] additive, [1] alpha; rate set per step
static ParticleEmitterDef def_large;                    // variant 11: the frames large enough to see

static void destroy_emitters(void) {
    for (int i = 0; i < 4; i++) {
        if (emitters[i] >= 0) particle_emitter_destroy(emitters[i]);
        emitters[i] = -1;
    }
}

static int heap_used(void) {
    heap_stats_t hs;
    sys_get_heap_stats(&hs);
    return hs.used;
}

static void load_sheets(void) {
    if (sheets_loaded) return;
    debugf("BENCH_SPRITES_SHEET_HDR,file,status,slot,whole,frame_w,frame_h,frames,heap_bytes\n");
    for (int s = 0; s < SHEET_COUNT; s++) {
        int h0 = heap_used();
        AnimTextureStatus st = anim_texture_load(&sheets[s], sheet_path[s], SPR_SLOT_LO, SPR_SLOT_HI);
        sheet_heap[s] = heap_used() - h0;
        (void)st;                                       // debugf is compiled out in release
        debugf("BENCH_SPRITES_SHEET,%s,%s,%d,%d,%d,%d,%d,%d\n", sheet_path[s], anim_texture_status_name(st),
               sheets[s].slot, sheets[s].whole, sheets[s].sheet.frame_w, sheets[s].sheet.frame_h,
               sheets[s].sheet.frame_count, sheet_heap[s]);
    }
    // The particles' definitions: Bench = All's, plain and on flame16
    const ParticleEmitterDef base = {SPR_PARTICLE_FIELDS};
    for (int b = 0; b < 2; b++) {
        def_flat[b] = base;
        def_flat[b].blend_mode = b ? PARTICLE_BLEND_ALPHA : PARTICLE_BLEND_ADDITIVE;
        def_tex[b] = def_flat[b];
        def_tex[b].sheet = &sheets[SHEET_FLAME16];
        def_tex[b].clip = 0;
        def_tex[b].anim_time = PARTICLE_ANIM_AGE;
    }
    // Large, slow and alpha-blended (no additive wrap): each particle's frame
    // is tens of pixels wide in the step's picture
    def_large = def_tex[1];
    def_large.scale_start = 40.0f;
    def_large.scale_end = 24.0f;
    def_large.lifetime_min = def_large.lifetime_max = SPR_LARGE_LIFE;
    def_large.velocity_min = (vec3_t){-8.0f, 10.0f, -8.0f};
    def_large.velocity_max = (vec3_t){8.0f, 25.0f, 8.0f};
    def_large.gravity = (vec3_t){0.0f, 0.0f, 0.0f};
    def_large.color_start[3] = 255;
    def_large.color_end[3] = 96;
    billboard_init();
    mesh_placement_trim();                              // the quad's block placed: the open page gives back its rest
    if (!players) players = memalign(16, sizeof(AnimSprite) * SPR_MAX_BB);
    sheets_loaded = true;
}

static void spr_build_steps(void) {
    static const int big[] = {8, 32, 64}, grouped[] = {32, 64}, whole[] = {8, 32, 64}, whole4[] = {32, 64},
                     still[] = {32, 64}, flat_add[] = {64, 128}, tex_add[] = {32, 64, 96, 128};
#define ADD(v, list) for (unsigned i = 0; i < sizeof(list) / sizeof(list[0]); i++) bench_add_step(BENCH_SPRITES, (v) * 1000 + list[i])
    ADD(SPRV_BIG, big);
    ADD(SPRV_BIG_GROUPED, grouped);
    ADD(SPRV_WHOLE, whole);
    ADD(SPRV_WHOLE4, whole4);
    ADD(SPRV_STATIC, still);
    ADD(SPRV_FLAT_ADD, flat_add);
    bench_add_step(BENCH_SPRITES, SPRV_FLAT_ALPHA * 1000 + 128);
    ADD(SPRV_TEX_ADD, tex_add);
    bench_add_step(BENCH_SPRITES, SPRV_TEX_ALPHA * 1000 + 128);
    bench_add_step(BENCH_SPRITES, SPRV_TEX_MIXED * 1000 + 128);
    bench_add_step(BENCH_SPRITES, SPRV_MIXED * 1000 + 128);
    bench_add_step(BENCH_SPRITES, SPRV_TEX_LARGE * 1000 + 16);
#undef ADD
    hdr_printed = false;
}

// n billboards on a square grid around the origin; billboard i of sheet
// sheet_first + i % sheet_count, playing the sheet's last clip (sparkle16's
// ping-pong "idle"; the others have one), started i % 8 frames in, so
// neighbours show different frames. Static ones show the tree's texture.
// Returns whether every sheet drawn is loaded and fits TMEM whole
static bool lay_billboards(int n, int sheet_first, int sheet_count, bool animated) {
    int side = 1;
    while (side * side < n) side++;
    float half = (side - 1) * SPR_BB_SPACING * 0.5f;
    bool whole = true;
    for (int i = 0; i < n; i++) {
        bb_pos[i] = (vec3_t){(i % side) * SPR_BB_SPACING - half, SPR_BB_Y, (i / side) * SPR_BB_SPACING - half};
        const AnimTexture *at = &sheets[sheet_first + i % sheet_count];
        bb[i] = (BillboardData){
            .texture_slot = TEX_BILLBOARD_TREE, .mode = BILLBOARD_SPHERICAL,
            .width = SPR_BB_SIZE, .height = SPR_BB_SIZE, .color = {255, 255, 255},
        };
        if (animated) {
            anim_sprite_init(&players[i], &at->sheet);
            anim_sprite_play(&players[i], at->sheet.clip_count - 1);
            anim_sprite_update(&players[i], (float)(i % 8) * (1.0f / 12.0f) + 0.01f);   // 12 fps clips
            bb[i].anim = &players[i];
            bb[i].sheet = at;
            whole &= anim_texture_ready(at) && at->whole;
        }
        bb_order[i] = (uint8_t)i;
    }
    // Several sheets: drawn grouped by sheet (an order made once: which sheet
    // a billboard shows does not change)
    if (sheet_count > 1) {
        int k = 0;
        for (int s = 0; s < sheet_count; s++)
            for (int i = s; i < n; i += sheet_count) bb_order[k++] = (uint8_t)i;
    }
    return whole;
}

static void make_emitters(int particles, const ParticleEmitterDef *defs, bool mixed) {
    int per = particles / 4;
    for (int b = 0; b < 2; b++) {
        def_flat[b].spawn_rate = per / def_flat[b].lifetime_max;
        def_tex[b].spawn_rate = per / def_tex[b].lifetime_max;
    }
    static const vec3_t corners[4] = {{-150, 0, -150}, {150, 0, -150}, {-150, 0, 150}, {150, 0, 150}};
    for (int i = 0; i < 4; i++) {
        const ParticleEmitterDef *d = mixed ? &defs[i < 2 ? 1 : 0] : defs;
        emitters[i] = particle_emitter_create(d, corners[i], per);
        if (emitters[i] >= 0) particle_emitter_set_active(emitters[i], true);
    }
}

// Run the step's emitters for `seconds` before its first frame (variant 11):
// particle_update() at the frame-locked step, as the scene's update calls it
static void prewarm_particles(float seconds) {
    const int frames = (int)(seconds * 60.0f + 0.5f);
    for (int f = 0; f < frames; f++) particle_update(SPR_DT);
}

static void spr_setup_step(Scene *scene, int param) {
    (void)scene;
    if (!hdr_printed) {
        debugf("BENCH_SPRITES_HDR,kind,step,param,variant,billboards,particles,sheets,whole,frames,uploads,"
               "upload_bytes,hits,misses,uploads_ok,tris,particles_drawn,bb_us,us_per_billboard,particle_us,"
               "us_per_particle,cpu_avg_ms\n");
        hdr_printed = true;
    }
    load_sheets();
    destroy_emitters();
    step_variant = param / 1000;
    int n = param % 1000;
    step_bb = step_particles = 0;
    step_sheets = 0;
    step_whole = true;
    step_grouped_by_frame = step_variant == SPRV_BIG_GROUPED;
    if (!players) return;                               // no memory: an empty step

    // step_whole: every sheet the step draws is loaded and fits TMEM whole,
    // so its uploads must not exceed its sheets (the row's uploads_ok)
    const AnimTexture *flame = &sheets[SHEET_FLAME16];
    switch (step_variant) {
    case SPRV_BIG:
    case SPRV_BIG_GROUPED:
        step_bb = n;
        step_sheets = 1;
        step_whole = lay_billboards(n, SHEET_BIG, 1, true);      // false: gem_spin is 4 KB of CI4
        break;
    case SPRV_WHOLE:
        step_bb = n;
        step_sheets = 1;
        step_whole = lay_billboards(n, SHEET_GEM16, 1, true);
        break;
    case SPRV_WHOLE4:
        step_bb = n;
        step_sheets = 4;
        step_whole = lay_billboards(n, SHEET_GEM16, 4, true);
        break;
    case SPRV_STATIC:
        step_bb = n;
        step_sheets = 1;                                // the tree's texture
        lay_billboards(n, SHEET_GEM16, 1, false);
        break;
    case SPRV_FLAT_ADD:
    case SPRV_FLAT_ALPHA:
        step_particles = n;
        make_emitters(n, &def_flat[step_variant == SPRV_FLAT_ALPHA], false);
        break;
    case SPRV_TEX_ADD:
    case SPRV_TEX_ALPHA:
        step_particles = n;
        step_sheets = 1;
        step_whole = anim_texture_ready(flame) && flame->whole;
        make_emitters(n, &def_tex[step_variant == SPRV_TEX_ALPHA], false);
        break;
    case SPRV_TEX_MIXED:
        step_particles = n;
        step_sheets = 1;
        step_whole = anim_texture_ready(flame) && flame->whole;
        make_emitters(n, def_tex, true);
        break;
    case SPRV_MIXED:
        // Two whole sheets on the billboards, flame16 among them, which the
        // particles share: two uploads per frame
        step_bb = SPR_MIXED_BB;
        step_particles = n;
        step_sheets = 2;
        step_whole = lay_billboards(SPR_MIXED_BB, SHEET_GEM16, 2, true);
        make_emitters(n, def_tex, false);
        break;
    case SPRV_TEX_LARGE:
        step_particles = n;
        step_sheets = 1;
        step_whole = anim_texture_ready(flame) && flame->whole;
        // A spawn every lifetime / slice plus one frame: the oldest particle
        // is gone before the next one needs its place in the slice
        def_large.spawn_rate = (n / 4) / (def_large.lifetime_max + SPR_DT);
        make_emitters(n, &def_large, false);
        prewarm_particles(SPR_LARGE_PREWARM);
        break;
    }
    acc_frames = acc_uploads = acc_bytes = acc_hits = acc_misses = acc_tris = acc_pdrawn = acc_bb_ticks = acc_bb_draws = 0;
}

// The players move on frame-locked time; the grouped variant orders the draws
// by the frame each shows now (a counting sort: frames below 64), here in
// the update, never in the drawing
static void spr_update(Scene *scene, int step_frame) {
    (void)scene;
    bool animated = step_bb && step_variant != SPRV_STATIC;
    if (animated)
        for (int i = 0; i < step_bb; i++) anim_sprite_update(&players[i], SPR_DT);
    if (step_grouped_by_frame) {
        uint8_t count[ANIM_MAX_FRAMES + 1];
        memset(count, 0, sizeof(count));
        for (int i = 0; i < step_bb; i++) count[anim_sprite_frame(&players[i]) + 1]++;
        for (int f = 1; f <= ANIM_MAX_FRAMES; f++) count[f] += count[f - 1];
        for (int i = 0; i < step_bb; i++) bb_order[count[anim_sprite_frame(&players[i])]++] = (uint8_t)i;
    }
#if defined(ENGINE_BENCH_SHOTS) && ENGINE_BENCH_SHOTS
    // make BENCH_SHOTS=1: what the step's picture holds (benchmark_scene.c
    // takes it at this frame): the particles alive now and the quads drawn
    // in the frame on screen
    if (step_frame == BENCH_WARMUP_FRAMES / 2)
        debugf("BENCH_SPRITES_SHOT,variant=%d,particles=%d,billboards=%d,alive=%d,drawn=%d\n", step_variant,
               step_particles, step_bb, particle_alive_count(), (int)stats_get()->particles_drawn);
#endif
    if (step_frame <= BENCH_WARMUP_FRAMES) return;
    const EngineStats *s = stats_get();                 // the frame before: a measured one
    acc_frames++;
    acc_uploads += s->tex_uploads;
    acc_bytes += s->tex_upload_bytes;
    acc_hits += s->tex_hits;
    acc_misses += s->tex_misses;
    acc_tris += stats_tris_total(s);
    acc_pdrawn += s->particles_drawn;
}

// The billboards, in the order of bb_order, timed (from the measured frames
// on: the update counts them)
static void spr_draw(Scene *scene) {
    (void)scene;
    if (!step_bb) return;
    const Camera *cam = scene_view_camera();
    const LightConfig *L = scene_view_light();
    uint32_t t0 = TICKS_READ();
    for (int k = 0; k < step_bb; k++) {
        int i = bb_order[k];
        billboard_draw_at(&bb[i], &bb_pos[i], cam, L);
    }
    if (acc_frames) {
        acc_bb_ticks += (uint32_t)TICKS_DISTANCE(t0, TICKS_READ());
        acc_bb_draws++;
    }
}

static void spr_finish_step(int step, int param) {
    float n = acc_frames ? (float)acc_frames : 1.0f;
    FrameTimeStats ft;
    frametime_get(&ft, engine_frame_budget_ms());
    float bb_us = acc_bb_draws ? (float)acc_bb_ticks * 1000000.0f / TICKS_PER_SECOND / acc_bb_draws : 0.0f;
    float particle_us = g_prof_on ? profiler_get()->avg_us[PROF_PARTICLE_DRAW] : -1.0f;
    float drawn = acc_pdrawn / n;
    float uploads = acc_uploads / n;
    bool ok = !step_whole || step_sheets == 0 || uploads <= (float)step_sheets + 0.001f;
    (void)step; (void)bb_us; (void)particle_us; (void)drawn; (void)ok; (void)ft; (void)uploads;   // release
    debugf("BENCH_SPRITES,%s,%d,%d,%d,%d,%d,%d,%d,%lu,%.2f,%.0f,%.2f,%.2f,%s,%.0f,%.1f,%.0f,%.2f,%.0f,%.2f,%.2f\n",
           benchmark_kind_name(BENCH_SPRITES), step, param, step_variant, step_bb, step_particles, step_sheets,
           step_whole, (unsigned long)acc_frames, uploads, acc_bytes / n, acc_hits / n, acc_misses / n,
           !step_whole ? "-" : ok ? "yes" : "NO", acc_tris / n, drawn, bb_us, step_bb ? bb_us / step_bb : 0.0f,
           particle_us, drawn > 0.0f && particle_us >= 0.0f ? particle_us / drawn : 0.0f, ft.cpu_avg_ms);
}

// The run leaves the kind: emitters, players, the quad and the sheets go
static void spr_teardown(void) {
    destroy_emitters();
    step_bb = step_particles = 0;
    if (sheets_loaded) {
        billboard_cleanup();
        for (int s = 0; s < SHEET_COUNT; s++) anim_texture_free(&sheets[s]);
    }
    free(players);
    players = NULL;
    sheets_loaded = false;
}

static const char *spr_describe(int param, int *value) {
    *value = param % 1000;
    int v = param / 1000;
    return v >= 0 && v < SPRV_COUNT ? spr_desc[v] : "%d";
}

const BenchKindOps bench_sprites_ops = {
    .build_steps = spr_build_steps,
    .setup_step  = spr_setup_step,
    .update      = spr_update,
    .draw        = spr_draw,
    .finish_step = spr_finish_step,
    .teardown    = spr_teardown,
    .describe    = spr_describe,
};

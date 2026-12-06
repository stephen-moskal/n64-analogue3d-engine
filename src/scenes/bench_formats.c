// Bench = Formats (Phase 4 X1, docs/TEXTURES.md "Formats" and "Palette
// operations"): every texel format the texture slots draw, the other drawers
// with the new formats, a flipbook on a mesh material and the palette
// operations, behind the benchmark scene's kind interface (bench_kind.h).
// Boot-only (make BENCH=1 BENCH_KIND=FORMATS): the Debug tab's list of kinds
// is nearly full. param = variant * 1000 + count.
//
//  0-9  16 boxes of one texture, opaque: RGBA16, CI4, CI8, I4, I8, IA4, IA8,
//       IA16, RGBA32 (32x32 each) and RGBA32 16x16; the I and IA boxes are
//       tinted orange by their material (a grey texel times the lit colour)
// 10-11 the same, translucent (opacity 200): I8 (the intensity is the alpha)
//       and IA8 (its alpha)
//   12  16 boxes of four textures in four formats (I4, IA8, CI4, RGBA32
//       16x16), grouped by texture: what the TMEM owner keeps together
// 20-21 32 billboards (a cut-out): IA4 (a star, its alpha bit), I4 (rings,
//       cut where the intensity is 0, tinted)
// 22-23 64 textured particles: I8 smoke (alpha-blended, its frame by life),
//       I4 glow (additive)
//   24  16 boxes with a flipbook material: a CI4 sheet of 4x2 frames at 8 fps
//       of the effect clock (the boxes' texture coordinates span one frame)
// 30-35 palette operations on 16 CI4 boxes of k textures (1, 4, 16 slots,
//       each with its own palette): 30 a cycle that moves every frame (60
//       entries a second), 31 a swap of two team colours every frame, 32 a
//       tint that changes every frame, 33 a cycle of a 256-entry CI8 palette,
//       34 palettes attached but still (the due checks alone), 35 no palette
//       operation (the reference)
//   36  a correctness step, not in the default run (BENCH_FORMATS_GROUPS bit
//       3): 4 cycling CI4 textures, a new palette every third frame (20
//       entries a second), with the frame queue off, where the frames handed to
//       the RSP stand still and the framebuffers come back every
//       ENGINE_FB_COUNT frames (texture_palette.c's ring must still count the
//       frames: no TEXPAL,early line, no BENCH_FORMATS,warning row)
//
// One BENCH_FORMATS row per step: the format and how its slot is bound, the
// TMEM it takes and how many such textures the owner holds at once
// (texture_format.h), then per measured frame the loads, their bytes, the
// owner's hits and misses, the palette loads and their bytes
// (texture_palette_loads()), the palettes written, the time of the palette
// operations with texture_palette_update(), of the object loop, of the
// kind's billboards and of the particles, and the frame's CPU time.
//
// Its textures are debug-only ROM data (src/scenes/game.mk, from
// tools/gen_texfmt_assets.py): a ROM without them has no steps. Every step
// loads what it uses into slots 0-15 (the scene's own textures in 0-7 come
// back in the teardown). The status line empties TMEM every frame, so every
// frame starts with nothing resident (docs/TEXTURES.md).
//
// Compiled only into a boot benchmark that runs it (ENGINE_BENCH_FORMATS,
// benchmark_scene.h): elsewhere the file is empty.

#include "benchmark_scene.h"
#if defined(ENGINE_BENCH_FORMATS) && ENGINE_BENCH_FORMATS
#include <libdragon.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "bench_kind.h"
#include "game_textures.h"
#include "../render/anim_texture.h"
#include "../render/billboard.h"
#include "../render/instance.h"
#include "../render/material_fx.h"
#include "../render/particle.h"
#include "../render/texture.h"
#include "../render/texture_format.h"
#include "../render/texture_palette.h"
#include "../debug/stats.h"
#include "../debug/profiler.h"
#include "../debug/frametime.h"
#include "../engine/engine.h"

// Which groups a boot ROM runs (bit 0: the formats 0-12, bit 1: the other
// drawers 20-24, bit 2: the palettes 30-35, bit 3: the queue-off check 36,
// not in the default): make BENCH=1 BENCH_KIND=FORMATS
// BENCH_FORMATS_GROUPS=<bits> (src/scenes/game.mk passes it on)
#ifndef BENCH_FORMATS_GROUPS
#define BENCH_FORMATS_GROUPS 7
#endif

enum {
    FMTV_RGBA16, FMTV_CI4, FMTV_CI8, FMTV_I4, FMTV_I8, FMTV_IA4, FMTV_IA8, FMTV_IA16, FMTV_RGBA32, FMTV_RGBA32S,
    FMTV_I8_ALPHA, FMTV_IA8_ALPHA, FMTV_MIXED,
    FMTV_BB_IA4 = 20, FMTV_BB_I4, FMTV_SMOKE, FMTV_GLOW, FMTV_FLIPBOOK,
    FMTV_PAL_CYCLE = 30, FMTV_PAL_SWAP, FMTV_PAL_TINT, FMTV_PAL_CYCLE8, FMTV_PAL_STILL, FMTV_PAL_NONE,
    FMTV_PAL_QUEUE_OFF,
    FMTV_COUNT
};

#define FMT_DIR         "rom:/texfmt/"
#define FMT_BOXES       16
#define FMT_BOX_SCALE   ((vec3_t){50.0f, 50.0f, 50.0f})   // the grid's boxes nearly touch: more texels on screen
#define FMT_OPACITY     200                                 // the translucent steps
#define FMT_BB_COUNT    32
#define FMT_BB_SIZE     90.0f
#define FMT_BB_SPACING  95.0f
#define FMT_BB_Y        60.0f
#define FMT_FLIP_FPS    8
#define FMT_CYCLE_RATE  PALETTE_RATE(60)                    // an entry a frame at 60 FPS
#define FMT_SLOW_RATE   PALETTE_RATE(20)                    // the queue-off step: every ENGINE_FB_COUNT frames
#define FMT_CYCLE8_RATE PALETTE_RATE(120)
static const uint8_t fmt_tint[3] = {255, 170, 80};          // the I and IA boxes' material colour

// The boxes' images (0-11): file, label, translucent
static const struct {
    const char *image;
    const char *desc;
    bool translucent;
} box_variant[FMTV_MIXED] = {
    [FMTV_RGBA16]    = {"fmt_rgba16", "%d boxes RGBA16 (reference)", false},
    [FMTV_CI4]       = {"fmt_ci4", "%d boxes CI4", false},
    [FMTV_CI8]       = {"fmt_ci8", "%d boxes CI8 (256 colours)", false},
    [FMTV_I4]        = {"fmt_i4", "%d boxes I4, tinted", false},
    [FMTV_I8]        = {"fmt_i8", "%d boxes I8, tinted", false},
    [FMTV_IA4]       = {"fmt_ia4", "%d boxes IA4, tinted", false},
    [FMTV_IA8]       = {"fmt_ia8", "%d boxes IA8, tinted", false},
    [FMTV_IA16]      = {"fmt_ia16", "%d boxes IA16, tinted", false},
    [FMTV_RGBA32]    = {"fmt_rgba32", "%d boxes RGBA32 32x32", false},
    [FMTV_RGBA32S]   = {"fmt_rgba32s", "%d boxes RGBA32 16x16", false},
    [FMTV_I8_ALPHA]  = {"fmt_i8", "%d boxes I8, translucent", true},
    [FMTV_IA8_ALPHA] = {"fmt_ia8", "%d boxes IA8, translucent", true},
};
static const char *const mixed_images[4] = {"fmt_i4", "fmt_ia8", "fmt_ci4", "fmt_rgba32s"};

// The team colours a swap alternates between: entries 0-3 of pal_team
// (0 the stone, 1-3 the shield's dark, mid and light)
#define C(r, g, b) PALETTE_RGBA16(r, g, b, 255)
static const uint16_t team_red[4]  = {C(110, 110, 120), C(120, 20, 20), C(200, 40, 40), C(255, 140, 120)};
static const uint16_t team_blue[4] = {C(110, 110, 120), C(20, 40, 130), C(40, 90, 220), C(140, 190, 255)};
#undef C

// The kind's state while the run is in it
static Mesh          boxes[TEX_MAX_SLOTS];          // box s textured from slot s
static bool          box_built[TEX_MAX_SLOTS];
static AnimTexture   sheet;                          // the particle steps' (empty: slot TEX_SLOT_NONE)
static ParticleEmitterDef def_smoke, def_glow;       // static: emitters keep the pointer
static int           emitters[4] = {-1, -1, -1, -1};
static BillboardData bb[FMT_BB_COUNT];
static vec3_t        bb_pos[FMT_BB_COUNT];
static bool          billboards_ready, hdr_printed;
static PaletteAnim  *pal[TEX_MAX_SLOTS];

// The step
static int  step_v, step_n, step_k, step_bb, step_particles;
static bool step_translucent;
static const char *step_drawer = "mesh";

// Over the measured frames
static uint32_t acc_frames, acc_uploads, acc_bytes, acc_hits, acc_misses, acc_pal_ticks, acc_bb_ticks, acc_bb_draws;
static TexturePaletteLoads pl_first;
static TexturePaletteStats ps_first;
static bool measuring;
static uint32_t early_at_setup, written_at_setup, serial_at_setup;

static bool assets_packed(void) {
    struct stat st;
    return stat(FMT_DIR "fmt_rgba16.sprite", &st) == 0;
}

static void load(int slot, const char *image) {
    char path[48];
    snprintf(path, sizeof(path), FMT_DIR "%s.sprite", image);
    bool ok = texture_load_slot(slot, path);
    assertf(ok, "Bench = Formats: %s", path);
    (void)ok;
}

// A unit box textured from `slot` on all six faces, texture coordinates
// 0..u x 0..v (benchmark_scene.c's box, with the texture's own size)
static void build_box(Mesh *m, Material mat, const MaterialFx *fx, float u, float v) {
    static const float n6[6][3] = {{0,0,1},{0,0,-1},{0,1,0},{0,-1,0},{1,0,0},{-1,0,0}};
    static const float v6[6][4][3] = {
        {{-1,-1, 1},{ 1,-1, 1},{ 1, 1, 1},{-1, 1, 1}},
        {{ 1,-1,-1},{-1,-1,-1},{-1, 1,-1},{ 1, 1,-1}},
        {{-1, 1, 1},{ 1, 1, 1},{ 1, 1,-1},{-1, 1,-1}},
        {{-1,-1,-1},{ 1,-1,-1},{ 1,-1, 1},{-1,-1, 1}},
        {{ 1,-1, 1},{ 1,-1,-1},{ 1, 1,-1},{ 1, 1, 1}},
        {{-1,-1,-1},{-1,-1, 1},{-1, 1, 1},{-1, 1,-1}},
    };
    const float uv4[4][2] = {{0, v}, {u, v}, {u, 0}, {0, 0}};
    mesh_init(m);
    int mi = fx ? mesh_add_material_fx(m, mat, fx) : mesh_add_material(m, mat);
    for (int f = 0; f < 6; f++) {
        mesh_begin_group(m, mi);
        int base = m->vertex_count;
        for (int k = 0; k < 4; k++)
            mesh_add_vertex(m, (MeshVertex){
                .position = {v6[f][k][0], v6[f][k][1], v6[f][k][2]},
                .normal   = {n6[f][0], n6[f][1], n6[f][2]},
                .uv       = {uv4[k][0], uv4[k][1]},
            });
        mesh_add_triangle(m, base, base + 1, base + 2);
        mesh_add_triangle(m, base, base + 2, base + 3);
        mesh_end_group(m);
    }
    mesh_finalize(m);
}

// Box s for the texture slot s holds: tinted when the format is greyscale
// (I, IA), translucent when asked; its coordinates span the whole texture
static void box_for_slot(int s, bool translucent) {
    int w = TEX_SIZE_DEFAULT, h = TEX_SIZE_DEFAULT;
    texture_slot_size(s, &w, &h);
    const TextureFormatInfo *f = texture_format_info(texture_slot_format(s));
    bool grey = f && (f->kind == TEX_KIND_I || f->kind == TEX_KIND_IA);
    Material mat = MATERIAL_TEX(s, .transparency = translucent ? MATERIAL_TRANSPARENCY(FMT_OPACITY) : 0);
    if (grey) memcpy(mat.base_color, fmt_tint, 3);
    build_box(&boxes[s], mat, NULL, (float)w, (float)h);
    box_built[s] = true;
}

static void destroy_emitters(void) {
    for (int i = 0; i < 4; i++) {
        if (emitters[i] >= 0) particle_emitter_destroy(emitters[i]);
        emitters[i] = -1;
    }
}

// Everything the step before left: emitters, palettes, meshes, the sheet,
// every slot (each sprite goes back once the RDP is past it, texture.h)
static void reset_step(void) {
    destroy_emitters();
    step_bb = step_particles = 0;
    for (int s = 0; s < TEX_MAX_SLOTS; s++) {
        if (pal[s]) texture_palette_release(s);
        pal[s] = NULL;
        if (box_built[s]) mesh_cleanup(&boxes[s]);
        box_built[s] = false;
    }
    if (anim_texture_ready(&sheet)) anim_texture_free(&sheet);
    for (int s = 0; s < TEX_MAX_SLOTS; s++) texture_free_slot(s);
}

// The boxes on the scene's grid, box i of slot i % k
static void lay_boxes(int k) {
    int n = bench_layout_grid(FMT_BOXES);
    for (int i = 0; i < n; i++) bench_set_instance(i, &boxes[i % k], FMT_BOX_SCALE);
}

static void lay_billboards(int slot) {
    if (!billboards_ready) {
        billboard_init();
        billboards_ready = true;
    }
    int side = 1;
    while (side * side < FMT_BB_COUNT) side++;
    float half = (side - 1) * FMT_BB_SPACING * 0.5f;
    bool grey = texture_slot_format(slot) == FMT_I4;
    for (int i = 0; i < FMT_BB_COUNT; i++) {
        bb_pos[i] = (vec3_t){(i % side) * FMT_BB_SPACING - half, FMT_BB_Y, (i / side) * FMT_BB_SPACING - half};
        bb[i] = BILLBOARD_DATA(.texture_slot = slot, .width = FMT_BB_SIZE, .height = FMT_BB_SIZE);
        if (grey) memcpy(bb[i].color, fmt_tint, 3);
    }
    step_bb = FMT_BB_COUNT;
}

// Four emitters at the corners, `per` particles each: smoke rises slowly and
// fades (its frame by life), the glow drifts and burns out (additive)
static void make_emitters(const ParticleEmitterDef *def, int per) {
    static const vec3_t corners[4] = {{-150, 0, -150}, {150, 0, -150}, {-150, 0, 150}, {150, 0, 150}};
    for (int i = 0; i < 4; i++) {
        emitters[i] = particle_emitter_create(def, corners[i], per);
        if (emitters[i] >= 0) particle_emitter_set_active(emitters[i], true);
    }
    step_particles = 4 * per;
}

static void make_particle_defs(void) {
    def_smoke = PARTICLE_EMITTER_DEF(
        .spawn_rate = 16 / 2.2f, .lifetime_min = 2.0f, .lifetime_max = 2.2f,
        .velocity_min = {-10.0f, 25.0f, -10.0f}, .velocity_max = {10.0f, 45.0f, 10.0f},
        .gravity = {0.0f, 0.0f, 0.0f}, .drag = 0.1f,
        .color_start = {220, 220, 230, 230}, .color_end = {160, 160, 170, 40},
        .scale_start = 24.0f, .scale_end = 44.0f, .spawn_shape = PARTICLE_SPAWN_SPHERE, .spawn_radius = 15.0f,
        .blend_mode = PARTICLE_BLEND_ALPHA, .sheet = &sheet, .clip = 0, .anim_time = PARTICLE_ANIM_LIFE);
    def_glow = PARTICLE_EMITTER_DEF(
        .spawn_rate = 16 / 1.1f, .lifetime_min = 1.0f, .lifetime_max = 1.1f,
        .velocity_min = {-30.0f, 20.0f, -30.0f}, .velocity_max = {30.0f, 60.0f, 30.0f},
        .gravity = {0.0f, -10.0f, 0.0f}, .drag = 0.3f,
        .color_start = {255, 220, 120, 255}, .color_end = {255, 90, 30, 64},
        .scale_start = 44.0f, .scale_end = 24.0f, .spawn_shape = PARTICLE_SPAWN_SPHERE, .spawn_radius = 20.0f,
        .blend_mode = PARTICLE_BLEND_ADDITIVE, .sheet = &sheet, .clip = 0, .anim_time = PARTICLE_ANIM_AGE);
}

static void fmt_build_steps(void) {
    hdr_printed = false;
    sheet.slot = TEX_SLOT_NONE;
    if (!assets_packed()) {
        debugf("BENCH_FORMATS,note,no rom:/texfmt/ textures packed (a release ROM): no steps\n");
        return;
    }
    if (BENCH_FORMATS_GROUPS & 1) {
        for (int v = 0; v <= FMTV_MIXED; v++) bench_add_step(BENCH_FORMATS, v * 1000 + FMT_BOXES);
    }
    if (BENCH_FORMATS_GROUPS & 2) {
        bench_add_step(BENCH_FORMATS, FMTV_BB_IA4 * 1000 + FMT_BB_COUNT);
        bench_add_step(BENCH_FORMATS, FMTV_BB_I4 * 1000 + FMT_BB_COUNT);
        bench_add_step(BENCH_FORMATS, FMTV_SMOKE * 1000 + 64);
        bench_add_step(BENCH_FORMATS, FMTV_GLOW * 1000 + 64);
        bench_add_step(BENCH_FORMATS, FMTV_FLIPBOOK * 1000 + FMT_BOXES);
    }
    if (BENCH_FORMATS_GROUPS & 4) {
        static const int k3[] = {1, 4, 16};
        for (int i = 0; i < 3; i++) bench_add_step(BENCH_FORMATS, FMTV_PAL_CYCLE * 1000 + k3[i]);
        for (int i = 0; i < 3; i++) bench_add_step(BENCH_FORMATS, FMTV_PAL_SWAP * 1000 + k3[i]);
        bench_add_step(BENCH_FORMATS, FMTV_PAL_TINT * 1000 + 16);
        bench_add_step(BENCH_FORMATS, FMTV_PAL_CYCLE8 * 1000 + 1);
        bench_add_step(BENCH_FORMATS, FMTV_PAL_CYCLE8 * 1000 + 4);
        bench_add_step(BENCH_FORMATS, FMTV_PAL_STILL * 1000 + 16);
        bench_add_step(BENCH_FORMATS, FMTV_PAL_NONE * 1000 + 16);
    }
    if (BENCH_FORMATS_GROUPS & 8) bench_add_step(BENCH_FORMATS, FMTV_PAL_QUEUE_OFF * 1000 + 4);
}

// k slots of one palette texture, each with its own animation
static void setup_palettes(int v, int k) {
    const char *image = v == FMTV_PAL_SWAP ? "pal_team" : v == FMTV_PAL_CYCLE8 ? "pal_fire" : "pal_water";
    for (int s = 0; s < k; s++) {
        load(s, image);
        box_for_slot(s, false);
        if (v == FMTV_PAL_NONE) continue;
        pal[s] = texture_palette(s);
        if (!pal[s]) continue;
        switch (v) {
        case FMTV_PAL_CYCLE:  palette_anim_cycle(pal[s], 1, 8, FMT_CYCLE_RATE); break;      // the water's blues
        case FMTV_PAL_CYCLE8: palette_anim_cycle(pal[s], 0, pal[s]->colors, FMT_CYCLE8_RATE); break;
        case FMTV_PAL_STILL:  palette_anim_cycle(pal[s], 1, 8, 0); break;
        case FMTV_PAL_QUEUE_OFF: palette_anim_cycle(pal[s], 1, 8, FMT_SLOW_RATE); break;
        default: break;
        }
    }
    lay_boxes(k);
    step_k = k;
    // The scene puts the queue back on before every step (bench_kind.h)
    if (v == FMTV_PAL_QUEUE_OFF) engine_set_frame_queue(false);
}

static void fmt_setup_step(Scene *scene, int param) {
    (void)scene;
    if (!hdr_printed) {
        debugf("BENCH_FORMATS_HDR,kind,step,param,variant,format,bind,drawer,textures,tmem_bytes,together,frames,"
               "uploads,upload_bytes,hits,misses,pal_loads,pal_bytes,pal_writes,pal_us,objects_us,draw_us,"
               "particle_us,cpu_avg_ms\n");
        hdr_printed = true;
    }
    reset_step();
    step_v = param / 1000;
    step_n = param % 1000;
    step_k = 1;
    step_translucent = false;
    step_drawer = "mesh";
    if (step_v < FMTV_MIXED) {
        load(0, box_variant[step_v].image);
        step_translucent = box_variant[step_v].translucent;
        box_for_slot(0, step_translucent);
        lay_boxes(1);
    } else if (step_v == FMTV_MIXED) {
        for (int s = 0; s < 4; s++) {
            load(s, mixed_images[s]);
            box_for_slot(s, false);
        }
        lay_boxes(4);
        bench_order_by_texture();
        step_k = 4;
    } else if (step_v == FMTV_BB_IA4 || step_v == FMTV_BB_I4) {
        load(0, step_v == FMTV_BB_IA4 ? "fmt_ia4" : "fmt_i4");
        lay_billboards(0);
        step_drawer = "billboard";
    } else if (step_v == FMTV_SMOKE || step_v == FMTV_GLOW) {
        const char *path = step_v == FMTV_SMOKE ? "rom:/anim/fmt_smoke.anim" : "rom:/anim/fmt_glow.anim";
        AnimTextureStatus st = anim_texture_load(&sheet, path, 0, TEX_MAX_SLOTS - 1);
        assertf(st == ANIM_TEXTURE_OK, "Bench = Formats: %s: %s", path, anim_texture_status_name(st));
        (void)st;
        make_particle_defs();
        make_emitters(step_v == FMTV_SMOKE ? &def_smoke : &def_glow, step_n / 4);
        step_drawer = "particle";
    } else if (step_v == FMTV_FLIPBOOK) {
        load(0, "fmt_flip");
        // The coordinates span one 16x16 frame of the 64x32 sheet
        build_box(&boxes[0], MATERIAL_TEX(0),
                  &MATERIAL_FX_DEF(.flip_grid = MATERIAL_FX_GRID(4, 2), .flip_fps = FMT_FLIP_FPS), 16.0f, 16.0f);
        box_built[0] = true;
        lay_boxes(1);
        step_drawer = "flipbook";
    } else {
        setup_palettes(step_v, step_n);
        step_drawer = "palette";
    }
    mesh_placement_trim();          // the step's meshes placed: the open page gives back its rest
    acc_frames = acc_uploads = acc_bytes = acc_hits = acc_misses = acc_pal_ticks = acc_bb_ticks = acc_bb_draws = 0;
    measuring = false;
    TexturePaletteStats ps;
    texture_palette_stats(&ps);
    early_at_setup = ps.early;          // the warning row covers the whole step, warm-up included
    written_at_setup = ps.written;
    serial_at_setup = engine_frame_serial();
}

// The palette operations of the frame, then the update that shows them:
// called here so that its time is measured with the operations (the engine
// calls it again after on_update: nothing is due by then, a due check per
// slot, unmeasured). A scene of a game does not call it
static void palette_frame(int step_frame) {
    for (int s = 0; s < step_k; s++) {
        if (!pal[s]) continue;
        if (step_v == FMTV_PAL_SWAP) {
            palette_anim_swap(pal[s], ((step_frame + s) & 1) ? team_blue : team_red, 4);
        } else if (step_v == FMTV_PAL_TINT) {
            // A damage flash's ramp: toward red and back, 64 frames, each slot its own phase
            int t = (step_frame * 8 + s * 32) & 511;
            palette_anim_tint(pal[s], palette_rgba16(255, 40, 40, 255), t < 256 ? t : 511 - t);
        }
    }
    texture_palette_update();
}

static void fmt_update(Scene *scene, int step_frame) {
    (void)scene;
    uint32_t t0 = TICKS_READ();
    if (step_v >= FMTV_PAL_CYCLE) palette_frame(step_frame);
    uint32_t pal_ticks = (uint32_t)TICKS_DISTANCE(t0, TICKS_READ());
    if (step_frame <= BENCH_WARMUP_FRAMES) return;
    if (!measuring) {
        // The counters since boot as the first measured frame starts
        texture_palette_loads(&pl_first);
        texture_palette_stats(&ps_first);
        measuring = true;
        return;
    }
    const EngineStats *s = stats_get();     // the frame before: a measured one
    acc_frames++;
    acc_uploads += s->tex_uploads;
    acc_bytes += s->tex_upload_bytes;
    acc_hits += s->tex_hits;
    acc_misses += s->tex_misses;
    acc_pal_ticks += pal_ticks;
}

// The billboards (timed), and the translucent boxes back to front with the
// frame's camera (RENDERING.md, "The draw order")
static void fmt_draw(Scene *scene) {
    (void)scene;
    const Camera *cam = scene_view_camera();
    if (step_translucent) instance_order_back_to_front(cam);
    if (!step_bb) return;
    const LightConfig *L = scene_view_light();
    uint32_t t0 = TICKS_READ();
    for (int i = 0; i < step_bb; i++) billboard_draw_at(&bb[i], &bb_pos[i], cam, L);
    if (measuring) {
        acc_bb_ticks += (uint32_t)TICKS_DISTANCE(t0, TICKS_READ());
        acc_bb_draws++;
    }
}

static void fmt_finish_step(int step, int param) {
    float n = acc_frames ? (float)acc_frames : 1.0f;
    TexturePaletteLoads pl;
    TexturePaletteStats ps;
    texture_palette_loads(&pl);
    texture_palette_stats(&ps);
    // The format of the step's first slot (the mixed step's: I4), what it
    // takes in TMEM and how many the owner holds at once
    TextureSlotInfo info;
    int slot = anim_texture_ready(&sheet) ? sheet.slot : 0;
    texture_slot_info(slot, &info);
    const TextureFormatInfo *f = texture_format_info(info.fmt);
    TextureTmem tm;
    texture_format_tmem(info.fmt, info.width, info.height, info.pal_colors, &tm);
    static const char *const binds[] = {"none", "owner", "chain", "split", "parts", "whole"};
    FrameTimeStats ft;
    frametime_get(&ft, engine_frame_budget_ms());
    float objects_us = g_prof_on ? profiler_get()->avg_us[PROF_OBJECTS] : -1.0f;
    float particle_us = g_prof_on ? profiler_get()->avg_us[PROF_PARTICLE_DRAW] : -1.0f;
    float pal_us = (float)acc_pal_ticks * 1000000.0f / TICKS_PER_SECOND / n;
    float bb_us = acc_bb_draws ? (float)acc_bb_ticks * 1000000.0f / TICKS_PER_SECOND / acc_bb_draws : 0.0f;
    (void)step; (void)param; (void)binds; (void)f; (void)objects_us; (void)particle_us; (void)pal_us; (void)bb_us;
    (void)ft; (void)pl; (void)ps; (void)tm;          // debugf is compiled out in release
    debugf("BENCH_FORMATS,%s,%d,%d,%d,%s,%s,%s,%d,%u,%u,%lu,%.2f,%.0f,%.2f,%.2f,%.2f,%.0f,%.2f,%.1f,%.0f,%.0f,%.0f,%.2f\n",
           benchmark_kind_name(BENCH_FORMATS), step, param, step_v, f ? f->name : "-",
           info.bind < sizeof(binds) / sizeof(binds[0]) ? binds[info.bind] : "?", step_drawer, step_k,
           (unsigned)info.tmem_bytes, (unsigned)tm.together, (unsigned long)acc_frames, acc_uploads / n, acc_bytes / n,
           acc_hits / n, acc_misses / n, (pl.loads - pl_first.loads) / n, (pl.bytes - pl_first.bytes) / n,
           (ps.written - ps_first.written) / n, pal_us, objects_us, bb_us, particle_us, ft.cpu_avg_ms);
#ifndef NDEBUG
    if (ps.early != early_at_setup) debugf("BENCH_FORMATS,warning,palette buffers reused early: %lu\n",
                                           (unsigned long)(ps.early - early_at_setup));
    // The queue-off step's evidence: the frames handed to the RSP stood still
    // over the step (the queue was off), the palettes written, none early
    if (step_v == FMTV_PAL_QUEUE_OFF)
        debugf("BENCH_FORMATS,queue_off,frame_queue=%d,serial_setup=%lu,serial_end=%lu,written=%lu,rewrites=%lu,"
               "early=%lu\n", engine_frame_queue(), (unsigned long)serial_at_setup,
               (unsigned long)engine_frame_serial(), (unsigned long)(ps.written - written_at_setup),
               (unsigned long)ps.rewrites, (unsigned long)(ps.early - early_at_setup));
#endif
}

// The run leaves the kind: its slots, meshes, emitters and the quad go, and
// the scene's own textures come back into slots 0-7
static void fmt_teardown(void) {
    reset_step();
    if (billboards_ready) billboard_cleanup();
    billboards_ready = false;
    game_textures_load_cube();
    texture_load_slot(TEX_BILLBOARD_MARKER, "rom:/marker.sprite");
    texture_load_slot(TEX_BILLBOARD_TREE, "rom:/tree.sprite");
}

static const char *fmt_describe(int param, int *value) {
    *value = param % 1000;
    int v = param / 1000;
    if (v >= 0 && v < FMTV_MIXED) return box_variant[v].desc;
    switch (v) {
    case FMTV_MIXED:      return "%d boxes: I4, IA8, CI4, RGBA32 16x16";
    case FMTV_BB_IA4:     return "%d billboards IA4 (cut-out)";
    case FMTV_BB_I4:      return "%d billboards I4, tinted (cut-out)";
    case FMTV_SMOKE:      return "%d particles, I8 smoke (alpha)";
    case FMTV_GLOW:       return "%d particles, I4 glow (additive)";
    case FMTV_FLIPBOOK:   return "%d boxes, CI4 flipbook 4x2 at 8 fps";
    case FMTV_PAL_CYCLE:  return "CI4 palette cycle, %d textures";
    case FMTV_PAL_SWAP:   return "CI4 palette swap, %d textures";
    case FMTV_PAL_TINT:   return "CI4 palette tint, %d textures";
    case FMTV_PAL_CYCLE8: return "CI8 256-colour cycle, %d textures";
    case FMTV_PAL_STILL:  return "CI4 palettes still, %d textures";
    case FMTV_PAL_NONE:   return "CI4, no palette work, %d textures";
    case FMTV_PAL_QUEUE_OFF: return "CI4 cycles, frame queue off, %d textures";
    default:              return "%d";
    }
}

const BenchKindOps bench_formats_ops = {
    .build_steps = fmt_build_steps,
    .setup_step  = fmt_setup_step,
    .update      = fmt_update,
    .finish_step = fmt_finish_step,
    .teardown    = fmt_teardown,
    .describe    = fmt_describe,
    .draw        = fmt_draw,
};

#endif  // ENGINE_BENCH_FORMATS

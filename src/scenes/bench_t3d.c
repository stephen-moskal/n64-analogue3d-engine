// Bench = T3D (Phase 4 T2; docs/RENDER_PATHS.md, section 3): the CPU path
// against Tiny3D and what each costs on the frame's three clocks: the CPU's
// work, the RSP span (engine/rsp_span.h, with its status sampler running) and
// the RDP's busy time. Boot-only, and only in a boot benchmark built with
// Tiny3D on: make BENCH=1 BENCH_KIND=T3D T3D=1 (the Makefile raises the Tiny3D
// module's MODEL_FRAME_MATRICES to 256 and MODEL_PASSES_PER_FRAME to 16 for
// it, turns the sampler on, and sets ENGINE_BENCH_T3D, which this file and
// the kind's line test: no other build has any of it). param = variant*1000 +
// count. Geometry is built in C (no model files: T3 and T4).
//
// Steps, in groups (BENCH_T3D_GROUPS, a bit mask, picks some for a short run;
// 127, all of them, is 48 steps, about four minutes on the console):
//   1 A/B: 64 pillars on the CPU path (the instance table, as Bench = All) and
//     on Tiny3D (sun, recorded blocks, Tiny3D's rotation builder), each with
//     the sampler off as well (the clean pair of the A/B figure); the Tiny3D
//     step with the span's marks off too (the instrument's cost); Tiny3D with
//     the music
//   2 the ceiling: 32, 96, 128, 192 and 256 Tiny3D pillars
//   4 the RSP's costs at 64 pillars: matrix builders, immediate commands,
//     lights (unlit, sun + 4 points, 7 lights), RDP anti-aliasing
//   8 vertex load and passes: a wall of 2 or 2,048 triangles over the same
//     pixels (32 70-vertex loads), and 32 Tiny3D pillars with 32 CPU-path
//     textured boxes in 1, 4 or 16 passes
//   16, 32 fill classes: 1, 2 and 4 full-screen layers of each class, drawn
//     as two screen-space rdpq triangles per layer (the cleanest RDP load: no
//     transform, one setup per layer, every pixel the class's); 16: flat
//     shaded, textured, textured with fog; 32: anti-aliased, 2-cycle detail,
//     alpha cut-out, blended
//   64 the Z clear by the RDP (the experiment below): 64 and 128 Tiny3D
//     pillars and 4 flat layers with the frame's Z clear filled by the RDP
//     instead of rdpq_clear_z(), whose RSP path waits for the RDP at the
//     frame's start (rdpq_fence())
//   128 the instance table (Phase 4 T5a, model/model_instances.h): 64 and 256
//     lanterns (rom:/models/lantern.t3dm, the Tiny3D example's) static, moving
//     (each turned every frame, its matrix built in update code), with levels
//     of detail (a chain of two loads of the lantern: what the table's choice
//     costs, not what a plainer model saves), and of four kinds (the lantern
//     loaded four times) interleaved in the table, drawn ordered by kind and
//     in table order (a draw per instance). BENCH_T3D_INST rows. Not in the
//     default 127, whose 48 steps fill a run (BENCH_MAX_STEPS): build it alone,
//     BENCH_T3D_GROUPS=128 (10 steps), its params apart from the others'
// BENCH_T3D_LONG=<param> builds a ROM that runs that one step alone with
// 1,800 measured frames (30 s): the ceiling's confirmation.
// The frame order is the module's: the kind's draw hook runs first in the
// benchmark's draw (after the Z clear), the CPU path's instance table after it.

#include "benchmark_scene.h"

#if defined(ENGINE_BENCH_T3D) && ENGINE_BENCH_T3D

#include <libdragon.h>
#include <malloc.h>
#include <math.h>
#include <string.h>
#include "bench_kind.h"
#include "game_sounds.h"
#include "../model/model.h"
#include "../model/model_instances.h"
#include "../engine/engine.h"
#include "../engine/rsp_span.h"
#include "../render/tmem.h"
#include "../debug/profiler.h"
#include "../debug/frametime.h"
#include "../debug/remote.h"
#include "../audio/audio.h"

#ifndef BENCH_T3D_GROUPS
#define BENCH_T3D_GROUPS 0x7F           // every group
#endif
#ifndef BENCH_T3D_PERCALL
#define BENCH_T3D_PERCALL 0             // 1: a pillar's matrix taken with model_frame_matrix(), one call per pillar
#endif
#ifndef BENCH_T3D_LONG
#define BENCH_T3D_LONG 0                // a param: that step alone, BENCH_MEASURE_FRAMES (1,800) measured frames
#endif
#define LONG_SEGMENT    200             // a long step reads the presented frames this often (frametime keeps 256)

// The experiment (group 64): the frame's Z clear filled by the RDP. The
// Makefile links this build with --wrap=__rdpq_clear_z, so the engine's
// rdpq_clear_z() (scene_draw()) lands here and no engine file changes: with
// the flag set, the clear is a fill of the Z-buffer as a colour image, which
// the RDP orders after the previous frame by itself; otherwise libdragon's,
// whose RSP path starts with rdpq_fence(), a SYNC_FULL and a wait for the RDP
// to go idle. No rdpq_detach() here: it would send a SYNC_FULL of its own
// (libdragon's own RDP fallback, __rdpq_clear_z(NULL), ends with one)
static bool zclear_by_rdp;
void __real___rdpq_clear_z(const uint16_t *z);
void __wrap___rdpq_clear_z(const uint16_t *z);
void __wrap___rdpq_clear_z(const uint16_t *z) {
    if (!zclear_by_rdp || !z) {
        __real___rdpq_clear_z(z);
        return;
    }
    const surface_t *fb = engine_framebuffer();         // the frame's attached colour and Z buffers (engine.c)
    const surface_t *zb = engine_zbuf();
    rdpq_mode_push();
        rdpq_set_color_image(zb);
        rdpq_set_mode_fill(color_from_packed16(*z));
        rdpq_fill_rectangle(0, 0, zb->width, zb->height);
        rdpq_set_color_image(fb);
    rdpq_mode_pop();
}

#define T3D_UNIT        64              // the pillar's radius and half height in Tiny3D's 16-bit units (T0's)
#define PILLAR_SIDES    8               // mesh_defs' pillar: 8 sides, flat, 32 triangles
#define PILLAR_VERTS    (PILLAR_SIDES * 4 + 2 * (PILLAR_SIDES + 1))
#define PILLAR_TRIS     (4 * PILLAR_SIDES)
#define MAX_OBJECTS     256
#define GRID_SPACING    110.0f          // the benchmark's grid (benchmark_scene.c)
#define MIX_PER_PATH    32              // the mixed steps: Tiny3D pillars, and CPU-path boxes as many
#define MIX_TEXTURES    4               // the boxes' textures (bench_tex_box), so passes cost re-uploads
#define WALL_SIZES      2
#define WALL_UNIT       1024            // the wall's half size in vertex units
#define WALL_DEPTH      400.0f          // world units in front of the camera
#define WALL_COVER      0.9f            // of the view's height and width
#define POINT_RADIUS    POINT_LIGHT_DEFAULT_RADIUS
#define FILL_TEX_PATH   "rom:/crate.sprite"     // 32x32 RGBA16, opaque
#define FILL_CUT_PATH   "rom:/tree.sprite"      // 32x32 CI4 with transparent texels
#define FILL_Z_FAR      0.9f            // the first layer's depth; each later one nearer
#define FILL_Z_STEP     0.1f
// The demo's assets/models/lantern.glb, lantern_stone.png and .mksprite are
// byte copies of the Tiny3D example's (examples/t3d/assets/, made by its
// assets/blender/lantern.py): regenerating one means copying it to the other
#define INST_MODEL_PATH "rom:/models/lantern.t3dm"
#define INST_KINDS      4               // the mixed steps' kinds: the lantern loaded four times
#define INST_LOD_RATIO  16.0f           // the chain's level 1 from 16 radii: both levels on the grid
#define INST_TURN       0.02f           // the moving steps: radians per frame

_Static_assert(MODEL_FRAME_MATRICES >= MAX_OBJECTS, "Bench = T3D: MODEL_FRAME_MATRICES (the Makefile sets 256)");
_Static_assert(MODEL_PASSES_PER_FRAME >= 16, "Bench = T3D: MODEL_PASSES_PER_FRAME (the Makefile sets 16)");
#define P99_TOP (BENCH_MEASURE_FRAMES / 100 + 1)   // the p99 keeps this many of the largest values

enum {
    V_CPU,              // the CPU path's pillars: the scene's instance table
    V_T3D,              // Tiny3D pillars: sun, blocks, Tiny3D's rotation builder (the reference)
    V_T3D_ST,           // ... a scale-and-translate builder
    V_T3D_STATIC,       // ... matrices written once at setup
    V_T3D_IMM,          // ... commands sent every frame instead of a recorded block
    V_T3D_UNLIT,        // ... no light
    V_T3D_PT4,          // ... sun + 4 point lights
    V_T3D_PT6,          // ... 7 lights: sun + 6 point lights
    V_T3D_AA,           // ... sun, RDP anti-aliasing
    V_T3D_PT4_AA,       // ... sun + 4 point lights, anti-aliasing (T0: 19 of 240 frames late)
    V_WALL,             // a wall over most of the screen: count = its grid (2 * count^2 triangles)
    V_MIX_1,            // count Tiny3D pillars and count CPU-path boxes, one pass
    V_MIX_4,            // ... interleaved in 4 passes
    V_MIX_16,           // ... in 16 passes
    V_CPU_MUSIC,        // V_CPU with the demo's music (not run since the fix round: Bench = Audio and RSP cover it)
    V_T3D_MUSIC,        // V_T3D with the music
    V_T3D_NOSPAN,       // V_T3D with the span's marks and the sampler off: what the marks cost
    V_T3D_NOSAMPLER,    // V_T3D with the sampler off: the A/B's Tiny3D side, and with V_T3D the sampler's cost
    V_T3D_ZRDP,         // V_T3D with the frame's Z clear filled by the RDP (no fence at the frame's start)
    V_CPU_NOSAMPLER,    // V_CPU with the sampler off: the A/B's CPU-path side
    V_FILL_FIRST = 20,  // fill classes: count = full-screen layers
    V_FILL_ZRDP = 27,   // the flat class with the Z clear filled by the RDP
    V_INST_STATIC = 30, // the instance table: count lanterns, static
    V_INST_MOVING,      // ... each turned every frame
    V_INST_LOD,         // ... static, a chain of two levels
    V_INST_ORDERED,     // ... static, four kinds interleaved, drawn by kind
    V_INST_UNORDERED,   // ... the same in table order: a draw per instance
};
enum { F_FLAT, F_TEX, F_TEX_FOG, F_AA, F_TWO_CYCLE, F_CUTOUT, F_BLEND, F_CLASSES };

static const char *const fill_names[F_CLASSES] = {
    "flat shaded", "textured", "textured + fog", "anti-aliased", "2-cycle detail", "alpha cut-out", "blended",
};

// Point lights over the grid (warm and cool, as T0's): the first 4, then 2 more
static const float point_pos[6][3] = {
    {-300, 120, -300}, {300, 120, -300}, {-300, 120, 300}, {300, 120, 300}, {0, 120, -450}, {0, 120, 450},
};
static const uint8_t point_rgb[6][3] = {
    {255, 153, 77}, {77, 153, 255}, {102, 255, 102}, {255, 77, 153}, {230, 230, 128}, {128, 230, 230},
};
static const int wall_grid[WALL_SIZES] = {1, 32};

// Everything the kind keeps, on the heap while the run is in it
typedef struct {
    // Tiny3D geometry, recorded once (uncached: the RSP reads it at every draw)
    T3DVertPacked *pillar_verts;
    rspq_block_t  *pillar_block;
    T3DVertPacked *wall_verts[WALL_SIZES];
    rspq_block_t  *wall_block[WALL_SIZES];
    T3DMat4FP     *static_mats;         // MAX_OBJECTS, written at a step's setup
    uint8_t        cap_tris[2 * PILLAR_SIDES][3];
    sprite_t      *fill_tex, *fill_cut;
    // The step
    int            variant, count;
    float          pos[MAX_OBJECTS][3]; // the Tiny3D objects' places
    mat4_t         box_mat[MIX_PER_PATH];   // the mixed steps' CPU-path boxes
    bool           measuring;           // the frame drawn now is measured
    // The measured frames
    uint16_t       cpu_us[BENCH_MEASURE_FRAMES];
    uint16_t       rdp_permille[BENCH_MEASURE_FRAMES];   // the RDP's busy share of each loop iteration
    int            frames;
    uint64_t       pass_ticks;          // the kind's draw: the Tiny3D pass, the mixed boxes, the fill layers
    uint32_t       pass_frames;
    uint32_t       t3d_tris;            // Tiny3D triangles submitted per frame
    int            passes;              // Tiny3D passes per frame
    int            starved_base;
    const surface_t *drawn_fb;          // the framebuffer the kind drew into last
    // A long step (BENCH_T3D_LONG): the presented frames, read every LONG_SEGMENT frames
    int            long_presents, long_late, long_torn;
    // The instance table's group (128): loaded at its first step, kept to the teardown
    Model          inst_model[INST_KINDS];
    ModelLodChain  inst_chain;          // inst_model[0], inst_model[1]: the same geometry at two levels
    ModelInstances inst;
    bool           inst_loaded;
    float          inst_angle;
} T3dBench;

static T3dBench *tb;
static bool      header_printed;

static bool group_on(int bit) { return (BENCH_T3D_GROUPS & bit) != 0; }

// ---- Geometry -----------------------------------------------------------------

static void set_vert(T3DVertPacked *buf, int idx, float x, float y, float z, const T3DVec3 *n, uint32_t rgba) {
    int16_t *p = t3d_vertbuffer_get_pos(buf, idx);
    p[0] = (int16_t)lroundf(x);
    p[1] = (int16_t)lroundf(y);
    p[2] = (int16_t)lroundf(z);
    *t3d_vertbuffer_get_norm(buf, idx) = t3d_vert_pack_normal(n);
    *t3d_vertbuffer_get_color(buf, idx) = rgba;
    int16_t *uv = t3d_vertbuffer_get_uv(buf, idx);
    uv[0] = uv[1] = 0;
}

// mesh_defs' pillar (8 flat sides, radius and half height 1) at T3D_UNIT:
// sides as quads in Tiny3D's quad order (a b c d draws a-b-c and d-c-b), then
// the caps' triangles, counter-clockwise from outside
static bool build_pillar(void) {
    const uint32_t rgba = 0xB4A08CFFu;                  // mesh_defs' stone grey
    const float R = T3D_UNIT, H = T3D_UNIT, step = 2.0f * (float)M_PI / PILLAR_SIDES;
    T3DVertPacked *v = malloc_uncached(sizeof(T3DVertPacked) * (PILLAR_VERTS / 2));
    if (!v) return false;
    for (int i = 0; i < PILLAR_SIDES; i++) {
        const float a0 = i * step, a1 = (i + 1) * step, mid = (a0 + a1) * 0.5f;
        const T3DVec3 n = {{cosf(mid), 0.0f, sinf(mid)}};
        set_vert(v, i * 4 + 0, cosf(a1) * R, -H, sinf(a1) * R, &n, rgba);
        set_vert(v, i * 4 + 1, cosf(a0) * R, -H, sinf(a0) * R, &n, rgba);
        set_vert(v, i * 4 + 2, cosf(a1) * R,  H, sinf(a1) * R, &n, rgba);
        set_vert(v, i * 4 + 3, cosf(a0) * R,  H, sinf(a0) * R, &n, rgba);
    }
    const int top = PILLAR_SIDES * 4, bot = top + PILLAR_SIDES + 1;
    const T3DVec3 up = {{0, 1, 0}}, down = {{0, -1, 0}};
    set_vert(v, top, 0, H, 0, &up, rgba);
    set_vert(v, bot, 0, -H, 0, &down, rgba);
    for (int i = 0; i < PILLAR_SIDES; i++) {
        const float a = i * step;
        const int next = (i + 1) % PILLAR_SIDES;
        set_vert(v, top + 1 + i, cosf(a) * R, H, sinf(a) * R, &up, rgba);
        set_vert(v, bot + 1 + i, cosf(a) * R, -H, sinf(a) * R, &down, rgba);
        uint8_t *t = tb->cap_tris[i], *b = tb->cap_tris[PILLAR_SIDES + i];
        t[0] = (uint8_t)top; t[1] = (uint8_t)(top + 1 + next); t[2] = (uint8_t)(top + 1 + i);
        b[0] = (uint8_t)bot; b[1] = (uint8_t)(bot + 1 + i);    b[2] = (uint8_t)(bot + 1 + next);
    }
    tb->pillar_verts = v;
    return true;
}

// One pillar's commands: the vertex load (transform and lighting on the RSP),
// the caps, the sides as one quad sequence
static void pillar_emit(void) {
    t3d_vert_load(tb->pillar_verts, 0, PILLAR_VERTS);
    for (int t = 0; t < 2 * PILLAR_SIDES; t++) t3d_tri_draw(tb->cap_tris[t][0], tb->cap_tris[t][1], tb->cap_tris[t][2]);
    t3d_quad_draw_unindexed(0, PILLAR_SIDES);
}

// A square of g x g cells facing +Z. Rows are stored at an even stride so that
// each strip's load starts on a whole T3DVertPacked; a strip loads its two
// rows (at most 70 vertices: g <= 34), so the shared row is loaded twice, as
// in a real strip mesh. The block draws g strips
static bool build_wall(int k) {
    const int g = wall_grid[k], stride = (g + 2) & ~1;
    T3DVertPacked *v = malloc_uncached(sizeof(T3DVertPacked) * (size_t)(stride * (g + 1) / 2));
    if (!v) return false;
    const T3DVec3 n = {{0, 0, 1}};
    for (int r = 0; r <= g; r++) {
        for (int c = 0; c < stride; c++) {
            const int cc = c > g ? g : c;           // the padding vertex repeats the row's last
            const uint32_t rgba = ((r + cc) & 1) ? 0x5078C8FFu : 0xC89650FFu;
            set_vert(v, r * stride + c, -WALL_UNIT + 2.0f * WALL_UNIT * cc / g,
                     -WALL_UNIT + 2.0f * WALL_UNIT * r / g, 0.0f, &n, rgba);
        }
    }
    rspq_block_begin();
    for (int r = 0; r < g; r++) {
        t3d_vert_load(&v[r * stride / 2], 0, (uint32_t)(2 * stride));
        for (int c = 0; c < g; c++) {
            t3d_tri_draw(c, c + 1, stride + c);
            t3d_tri_draw(c + 1, stride + c + 1, stride + c);
        }
    }
    tb->wall_block[k] = rspq_block_end();
    tb->wall_verts[k] = v;
    return true;
}

static bool kind_start(void) {
    if (!header_printed) {
        header_printed = true;
        debugf("BENCH_T3D_HDR,kind,step,param,variant,count,passes,t3d_tris,pass_us,cpu_avg_ms,cpu_p99_ms,"
               "rsp_avg_ms,rsp_p99_ms,rsp_start_wait_ms,rsp_rest_ms,rdp_avg_ms,rdp_p99_ms,budget_ms,frame_ms,"
               "fps,late,torn,starved,limit,rule\n");
#if BENCH_T3D_LONG
        debugf("BENCH_T3D_LONG_HDR,param,frames,presents,late,torn,starved\n");
#endif
        if (group_on(128))
            debugf("BENCH_T3D_INST_HDR,param,visible,moving,culled,batches,dropped,lod0,lod1,triangles\n");
    }
    tb = malloc(sizeof(*tb));
    if (!tb) return false;
    memset(tb, 0, sizeof(*tb));
    if (!model_start() || !build_pillar()) return false;
    rspq_block_begin();
    pillar_emit();
    tb->pillar_block = rspq_block_end();
    for (int k = 0; k < WALL_SIZES; k++) if (!build_wall(k)) return false;
    tb->static_mats = malloc_uncached(sizeof(T3DMat4FP) * MAX_OBJECTS);
    tb->fill_tex = sprite_load(FILL_TEX_PATH);
    tb->fill_cut = sprite_load(FILL_CUT_PATH);
    return tb->static_mats != NULL;
}

static void free_uncached_cb(void *p) { free_uncached(p); }
static void free_block_cb(void *b) { rspq_block_free(b); }
static void free_sprite_cb(void *s) { sprite_free(s); }

// Frames still queued run the blocks and read the vertices, matrices and
// textures: they go back to the heap once the RDP is past them
static void t3d_teardown(void) {
    rsp_span_sampler_stop();
    rsp_span_set_enabled(true);
    zclear_by_rdp = false;
    snd_music_stop(0.0f);
    if (!tb) return;
    if (tb->pillar_block) engine_call_after_rdp(free_block_cb, tb->pillar_block);
    if (tb->pillar_verts) engine_call_after_rdp(free_uncached_cb, tb->pillar_verts);
    for (int k = 0; k < WALL_SIZES; k++) {
        if (tb->wall_block[k]) engine_call_after_rdp(free_block_cb, tb->wall_block[k]);
        if (tb->wall_verts[k]) engine_call_after_rdp(free_uncached_cb, tb->wall_verts[k]);
    }
    if (tb->static_mats) engine_call_after_rdp(free_uncached_cb, tb->static_mats);
    if (tb->fill_tex) engine_call_after_rdp(free_sprite_cb, tb->fill_tex);
    if (tb->fill_cut) engine_call_after_rdp(free_sprite_cb, tb->fill_cut);
    // The table before the models it draws (the chain holds none of its own)
    model_instances_free(&tb->inst);
    model_lod_chain_free(&tb->inst_chain);
    for (int k = 0; k < INST_KINDS; k++) model_free(&tb->inst_model[k]);
    model_release();
    free(tb);
    tb = NULL;
}

// ---- Steps --------------------------------------------------------------------

static void t3d_build_steps(void) {
    if (BENCH_T3D_LONG) {
        bench_add_step(BENCH_T3D, BENCH_T3D_LONG);      // that step alone, for 30 s
        return;
    }
    if (group_on(1)) {
        // The A/B pair without the sampler first, then the reference with it
        // and with the span's marks off: the instrument's cost beside it
        static const int v[] = {V_CPU_NOSAMPLER, V_T3D_NOSAMPLER, V_CPU, V_T3D, V_T3D_NOSPAN, V_T3D_MUSIC};
        for (unsigned i = 0; i < sizeof(v) / sizeof(v[0]); i++) bench_add_step(BENCH_T3D, v[i] * 1000 + 64);
    }
    if (group_on(2)) {
        static const int n[] = {32, 96, 128, 192, 256};
        for (unsigned i = 0; i < sizeof(n) / sizeof(n[0]); i++) bench_add_step(BENCH_T3D, V_T3D * 1000 + n[i]);
    }
    if (group_on(4)) {
        static const int v[] = {V_T3D_ST, V_T3D_STATIC, V_T3D_IMM, V_T3D_UNLIT, V_T3D_PT4, V_T3D_PT6,
                                V_T3D_AA, V_T3D_PT4_AA};
        for (unsigned i = 0; i < sizeof(v) / sizeof(v[0]); i++) bench_add_step(BENCH_T3D, v[i] * 1000 + 64);
    }
    if (group_on(8)) {
        for (int k = 0; k < WALL_SIZES; k++) bench_add_step(BENCH_T3D, V_WALL * 1000 + wall_grid[k]);
        for (int v = V_MIX_1; v <= V_MIX_16; v++) bench_add_step(BENCH_T3D, v * 1000 + MIX_PER_PATH);
    }
    static const int layers[] = {1, 2, 4};
    for (int f = 0; f < F_CLASSES; f++) {
        if (!group_on(f < F_AA ? 16 : 32)) continue;
        for (unsigned i = 0; i < sizeof(layers) / sizeof(layers[0]); i++)
            bench_add_step(BENCH_T3D, (V_FILL_FIRST + f) * 1000 + layers[i]);
    }
    if (group_on(64)) {
        bench_add_step(BENCH_T3D, V_T3D_ZRDP * 1000 + 64);
        bench_add_step(BENCH_T3D, V_T3D_ZRDP * 1000 + 128);
        bench_add_step(BENCH_T3D, V_FILL_ZRDP * 1000 + 4);
    }
    if (group_on(128)) {
        static const int counts[] = {64, 256};
        for (int v = V_INST_STATIC; v <= V_INST_UNORDERED; v++) {
            for (unsigned i = 0; i < sizeof(counts) / sizeof(counts[0]); i++) bench_add_step(BENCH_T3D, v * 1000 + counts[i]);
        }
    }
}

static bool is_t3d_pillars(int v) {
    return (v >= V_T3D && v <= V_T3D_PT4_AA) || v == V_T3D_MUSIC || v == V_T3D_NOSPAN || v == V_T3D_NOSAMPLER ||
           v == V_T3D_ZRDP;
}

static bool is_cpu_path(int v) { return v == V_CPU || v == V_CPU_MUSIC || v == V_CPU_NOSAMPLER; }
static bool is_fill(int v) { return v >= V_FILL_FIRST && v <= V_FILL_ZRDP; }
// The class a fill step draws: the Z-clear experiment's is the flat one
static int fill_class(int v) { return v == V_FILL_ZRDP ? F_FLAT : v - V_FILL_FIRST; }

// The benchmark's grid (bench_layout_grid's spacing) for n Tiny3D objects
static void layout(int n) {
    int side = 1;
    while (side * side < n) side++;
    const float half = (side - 1) * GRID_SPACING * 0.5f;
    for (int i = 0; i < n; i++) {
        tb->pos[i][0] = (i % side) * GRID_SPACING - half;
        tb->pos[i][1] = 0.0f;
        tb->pos[i][2] = (i / side) * GRID_SPACING - half;
    }
}

// Pillar i's rotation about Y: fixed per object, so the builder does its
// sines and the picture repeats
static float pillar_rot(int i) { return (float)(i & 7) * 0.4f; }

static void write_static(int n) {
    const float s[3] = {40.0f / T3D_UNIT, 100.0f / T3D_UNIT, 40.0f / T3D_UNIT};   // BENCH_PILLAR_SCALE
    for (int i = 0; i < n; i++) {
        const float r[3] = {0.0f, pillar_rot(i), 0.0f};
        t3d_mat4fp_from_srt_euler(&tb->static_mats[i], s, r, tb->pos[i]);
    }
}

static bool is_instances(int v) { return v >= V_INST_STATIC && v <= V_INST_UNORDERED; }

// The instance steps' models, at their first step: the lantern four times
// (four kinds of one shape), the chain of its first two loads
static bool inst_load(void) {
    if (!tb->inst_loaded) {
        tb->inst_loaded = true;
        for (int k = 0; k < INST_KINDS; k++) model_load(&tb->inst_model[k], INST_MODEL_PATH);
        model_lod_chain_add(&tb->inst_chain, &tb->inst_model[0]);
        model_lod_chain_add(&tb->inst_chain, &tb->inst_model[1]);
        model_lod_chain_set_ratio(&tb->inst_chain, 1, INST_LOD_RATIO);
    }
    return tb->inst_model[INST_KINDS - 1].data != NULL;
}

// A table of n lanterns on the benchmark's grid: one kind, or INST_KINDS
// interleaved (instance i of kind i % INST_KINDS), static but in the moving steps
static void inst_setup(int v, int n) {
    if (!inst_load()) {
        debugf("BENCH_T3D_FAIL,%s did not load: the instance steps draw nothing\n", INST_MODEL_PATH);
        model_instances_free(&tb->inst);
        return;
    }
    const bool mixed = v == V_INST_ORDERED || v == V_INST_UNORDERED;
    model_instances_init(&tb->inst, &MODEL_INSTANCES_DEF(.capacity = n, .kinds = INST_KINDS));
    int kind[INST_KINDS];
    for (int k = 0; k < (mixed ? INST_KINDS : 1); k++) {
        kind[k] = v == V_INST_LOD ? model_instances_add_chain(&tb->inst, &tb->inst_chain)
                                  : model_instances_add_model(&tb->inst, &tb->inst_model[k]);
    }
    for (int i = 0; i < n; i++) {
        model_instances_add(&tb->inst, &MODEL_INSTANCE(
            .kind = (uint8_t)kind[mixed ? i % INST_KINDS : 0],
            .position = {tb->pos[i][0], tb->pos[i][1], tb->pos[i][2]},
            .flags = v == V_INST_MOVING ? 0 : MODEL_INSTANCE_STATIC));
    }
    tb->inst.order = v != V_INST_UNORDERED;
    tb->inst_angle = 0.0f;
}

// The moving steps: every lantern turned, its matrix built here (update code)
static void inst_turn(void) {
    tb->inst_angle += INST_TURN;
    const vec3_t one = {1.0f, 1.0f, 1.0f};
    for (int i = 0; i < tb->count; i++) {
        const vec3_t pos = {tb->pos[i][0], tb->pos[i][1], tb->pos[i][2]};
        model_instances_set(&tb->inst, i, &pos, &(vec3_t){0.0f, tb->inst_angle + pillar_rot(i), 0.0f}, &one);
    }
}

static void t3d_setup_step(Scene *scene, int param) {
    (void)scene;
    if (!tb && !kind_start()) {
        debugf("BENCH_T3D_FAIL,setup failed (heap or Tiny3D): the kind's steps draw nothing\n");
        t3d_teardown();
        return;
    }
    if (!tb) return;
    const int v = param / 1000, n = param % 1000;
    tb->variant = v;
    tb->count = n;
    tb->frames = 0;
    tb->pass_ticks = 0;
    tb->pass_frames = 0;
    tb->measuring = false;
    tb->t3d_tris = 0;
    tb->passes = 0;
    tb->long_presents = tb->long_late = tb->long_torn = 0;
    if (is_cpu_path(v)) {
        bench_layout_grid(n);
    } else if (is_t3d_pillars(v)) {
        layout(n);
        if (v == V_T3D_STATIC) write_static(n);
        tb->t3d_tris = (uint32_t)n * PILLAR_TRIS;
        tb->passes = 1;
    } else if (v >= V_MIX_1 && v <= V_MIX_16) {
        // A grid of 2n places: the even ones Tiny3D pillars, the odd ones CPU-path boxes
        layout(2 * n);
        for (int i = 0; i < n; i++) {
            memcpy(tb->pos[i], tb->pos[2 * i], sizeof(tb->pos[i]));
            const float *p = tb->pos[2 * i + 1];
            const vec3_t s = BENCH_BOX_SCALE, t = {p[0], 40.0f, p[2]};
            mat4_from_srt(&tb->box_mat[i], &s, 0.0f, pillar_rot(i), 0.0f, &t);
        }
        tb->t3d_tris = (uint32_t)n * PILLAR_TRIS;
        tb->passes = v == V_MIX_1 ? 1 : v == V_MIX_4 ? 4 : 16;
    } else if (v == V_WALL) {
        tb->t3d_tris = 2u * (uint32_t)n * (uint32_t)n;
        tb->passes = 1;
    } else if (is_instances(v)) {
        layout(n);
        inst_setup(v, n);
        tb->t3d_tris = (uint32_t)n * tb->inst_model[0].triangles;
        tb->passes = 1;
    }
    // The music (two steps: 0 audio gaps is part of the phase's rule), audible so that it decodes
    if (v == V_CPU_MUSIC || v == V_T3D_MUSIC) {
        snd_set_volume(SND_VOL_MASTER, 1.0f, 0.0f);
        snd_set_volume(SND_VOL_MUSIC, 1.0f, 0.0f);
        snd_music_play(BGM_DEMO, 0.0f);
    } else {
        snd_music_stop(0.0f);
    }
    // The instrument: the span's marks, and the sampler (a timer interrupt)
    // in every step but the three without it
    rsp_span_set_enabled(v != V_T3D_NOSPAN);
    if (v == V_T3D_NOSPAN || v == V_T3D_NOSAMPLER || v == V_CPU_NOSAMPLER) rsp_span_sampler_stop();
    else rsp_span_sampler_start(0);
    // The experiment: the frame's Z clear by the RDP (the wrapper above),
    // from this frame's draw on
    zclear_by_rdp = v == V_T3D_ZRDP || v == V_FILL_ZRDP;
}

// ---- Drawing ------------------------------------------------------------------

static void set_points(int count) {
    for (int i = 0; i < count; i++) {
        const uint8_t c[4] = {point_rgb[i][0], point_rgb[i][1], point_rgb[i][2], 0xFF};
        const T3DVec3 p = {{point_pos[i][0], point_pos[i][1], point_pos[i][2]}};
        t3d_light_set_point(1 + i, c, &p, POINT_RADIUS, false);
    }
    t3d_light_set_count(1 + count);         // the module set the sun as light 0
}

// RDP anti-aliasing as Tiny3D's own frame start sets it (t3d_frame_start():
// coverage, the blender's read of the framebuffer, dithering)
static void set_aa(void) {
    rdpq_mode_begin();
        rdpq_mode_antialias(AA_STANDARD);
        rdpq_mode_dithering(DITHER_SQUARE_SQUARE);
    rdpq_mode_end();
}

MODEL_HOT static void write_matrix(T3DMat4FP *m, int i, bool rotate) {
    // The module's builders, the ones a game calls and the model block holds
    // (Tiny3D's own Euler builder and the fmath sines it calls are not in
    // the block: docs/HARDWARE.md, "The model block"). Until Phase 4 T5a
    // these steps used Tiny3D's builder: their figures before and after are
    // not one series (docs/BENCHMARKS.md, "Phase 4 · T5a")
    const float *p = tb->pos[i];
    const float sx = 40.0f / T3D_UNIT, sy = 100.0f / T3D_UNIT;       // BENCH_PILLAR_SCALE
    const vec3_t scale = {sx, sy, sx}, pos = {p[0], p[1], p[2]};
    if (rotate) {
        const vec3_t rot = {0.0f, pillar_rot(i), 0.0f};
        model_matrix_srt(m, &scale, &rot, &pos);
    } else {
        // Scale and translation only: no sine or cosine
        model_matrix_st(m, &scale, &pos);
    }
}

// Objects first..last-1 of the Tiny3D pillars, in a pass begun by the caller.
// A per-object loop of the Tiny3D path, so it is marked (model/model_hot.h):
// with the code it runs per pillar it is linked in the model block, where no
// two functions share an I-cache line. The loop's matrices are taken in one
// call. make BENCH_T3D_PERCALL=1 takes them one by one instead: the form
// that cost 4 to 8 us more per pillar before the block existed, wherever the
// linker had put the module's ring code on libdragon's block call
// (docs/BENCHMARKS.md, "Phase 4 · T4"), and the test that it no longer does
MODEL_HOT_LOOP static void pillars(int first, int last, int v) {
    T3DMat4FP *slots = NULL;
    if (!BENCH_T3D_PERCALL && v != V_T3D_STATIC && last > first) {
        slots = model_frame_matrices(last - first);
        if (!slots) return;
    }
    t3d_matrix_push_pos(1);
    for (int i = first; i < last; i++) {
        T3DMat4FP *m;
        if (v == V_T3D_STATIC) {
            m = &tb->static_mats[i];
        } else {
            m = BENCH_T3D_PERCALL ? model_frame_matrix() : &slots[i - first];
            if (!m) break;
            write_matrix(m, i, v != V_T3D_ST);
        }
        t3d_matrix_set(m, true);
        if (v == V_T3D_IMM) pillar_emit();
        else rspq_block_run(tb->pillar_block);
    }
    t3d_matrix_pop(1);
}

static void draw_pillars(const Camera *cam, const LightConfig *L, int v) {
    if (!model_pass_begin(cam, v == V_T3D_UNLIT ? NULL : L)) return;
    if (v == V_T3D_PT4 || v == V_T3D_PT4_AA) set_points(4);
    if (v == V_T3D_PT6) set_points(6);
    if (v == V_T3D_AA || v == V_T3D_PT4_AA) set_aa();
    pillars(0, tb->count, v);
    model_pass_end();
}

// The wall faces the camera at WALL_DEPTH and covers WALL_COVER of the view,
// whatever the benchmark's camera path does: the same pixels in every frame
// and every wall size
static void draw_wall(const Camera *cam, const LightConfig *L) {
    int k = 0;
    while (k < WALL_SIZES - 1 && wall_grid[k] != tb->count) k++;
    if (!model_pass_begin(cam, L)) return;
    t3d_state_set_drawflags(T3D_FLAG_SHADED | T3D_FLAG_DEPTH);      // both faces
    T3DMat4FP *m = model_frame_matrix();
    if (m) {
        const vec3_t world_up = {0.0f, 1.0f, 0.0f};
        const vec3_t d = vec3_sub(&cam->target, &cam->position), f = vec3_normalize(&d);
        const vec3_t rc = vec3_cross(&f, &world_up), r = vec3_normalize(&rc);
        const vec3_t u = vec3_cross(&r, &f);
        const float hy = WALL_DEPTH * tanf(cam->fov_y * 0.5f) * WALL_COVER, hx = hy * cam->aspect;
        const float sx = hx / WALL_UNIT, sy = hy / WALL_UNIT, sz = 1.0f / WALL_UNIT;
        const vec3_t ahead = vec3_scale(&f, WALL_DEPTH), c = vec3_add(&cam->position, &ahead);
        const T3DMat4 w = {{{r.x * sx, r.y * sx, r.z * sx, 0}, {u.x * sy, u.y * sy, u.z * sy, 0},
                            {-f.x * sz, -f.y * sz, -f.z * sz, 0}, {c.x, c.y, c.z, 1.0f}}};
        t3d_mat4_to_fixed_3x4(m, &w);
        t3d_matrix_push(m);
        rspq_block_run(tb->wall_block[k]);
        t3d_matrix_pop(1);
    }
    model_pass_end();
}

// Tiny3D pillars and CPU-path boxes in `passes` alternating groups: each pass
// sets the RDP mode and ends with tmem_invalidate(), so the next box re-uploads
static void draw_mixed(const Camera *cam, const LightConfig *L) {
    const int n = tb->count, per = n / tb->passes;
    for (int p = 0; p < tb->passes; p++) {
        const int first = p * per, last = p == tb->passes - 1 ? n : first + per;
        if (model_pass_begin(cam, L)) {
            pillars(first, last, V_T3D);
            model_pass_end();
        }
        for (int i = first; i < last; i++) mesh_draw(bench_tex_box(i % MIX_TEXTURES), &tb->box_mat[i], cam, L);
    }
}

// One full-screen layer as two rdpq triangles at depth z: X, Y, Z, R, G, B,
// A, S, T, INV_W (the formats without a component skip it)
static void fill_layer(const rdpq_trifmt_t *fmt, float z, int layer) {
    const float W = ENGINE_SCREEN_W, H = ENGINE_SCREEN_H;
    const float k = 0.25f * (float)(layer & 3);
    // Shade alpha 0.5 (the blended class's opacity) to 1, the fog's amount across the screen
    float v[4][10] = {
        {0, 0, z, 1.0f - k, 0.6f, 0.3f + k, 0.5f, 0, 0, 1},
        {W, 0, z, 0.3f + k, 1.0f - k, 0.6f, 0.5f, W, 0, 1},
        {W, H, z, 0.6f, 0.3f + k, 1.0f - k, 1.0f, W, H, 1},
        {0, H, z, 0.9f, 0.9f - k, 0.4f, 1.0f, 0, H, 1},
    };
    rdpq_triangle(fmt, v[0], v[1], v[2]);
    rdpq_triangle(fmt, v[0], v[2], v[3]);
}

static void draw_fill(void) {
    const int f = fill_class(tb->variant);
    const bool tex = f == F_TEX || f == F_TEX_FOG || f == F_TWO_CYCLE || f == F_CUTOUT;
    const rdpq_texparms_t rep = {.s.repeats = REPEAT_INFINITE, .t.repeats = REPEAT_INFINITE};
    rdpq_set_mode_standard();
    if (tex) {
        sprite_t *s = f == F_CUTOUT ? tb->fill_cut : tb->fill_tex;
        if (!s) return;
        if (f == F_TWO_CYCLE) {
            // The detail: the same texels on TILE1 at twice the frequency
            const rdpq_texparms_t detail = {.s.repeats = REPEAT_INFINITE, .t.repeats = REPEAT_INFINITE,
                                            .s.scale_log = -1, .t.scale_log = -1};
            rdpq_tex_multi_begin();
            rdpq_sprite_upload(TILE0, s, &rep);
            rdpq_tex_reuse(TILE1, &detail);
            rdpq_tex_multi_end();
        } else {
            rdpq_sprite_upload(TILE0, s, &rep);
        }
        tmem_invalidate();                  // TMEM is not what the engine's owner believes
    }
    rdpq_mode_begin();
        rdpq_mode_zbuf(true, f != F_BLEND);
        rdpq_mode_persp(true);
        rdpq_mode_filter(FILTER_BILINEAR);
        switch (f) {
        case F_FLAT:      rdpq_mode_combiner(RDPQ_COMBINER_SHADE); break;
        case F_TEX:       rdpq_mode_combiner(RDPQ_COMBINER_TEX_SHADE); break;
        case F_TEX_FOG:   rdpq_mode_combiner(RDPQ_COMBINER_TEX_SHADE); rdpq_mode_fog(RDPQ_FOG_STANDARD); break;
        case F_AA:        rdpq_mode_combiner(RDPQ_COMBINER_SHADE); rdpq_mode_antialias(AA_STANDARD); break;
        case F_TWO_CYCLE:
            rdpq_mode_combiner(RDPQ_COMBINER2((TEX0, 0, TEX1, 0), (0, 0, 0, TEX0), (COMBINED, 0, SHADE, 0),
                                              (0, 0, 0, COMBINED)));
            break;
        case F_CUTOUT:    rdpq_mode_combiner(RDPQ_COMBINER_TEX_SHADE); rdpq_mode_alphacompare(128); break;
        case F_BLEND:     rdpq_mode_combiner(RDPQ_COMBINER_SHADE); rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY); break;
        }
    rdpq_mode_end();
    if (f == F_TEX_FOG) rdpq_set_fog_color(RGBA32(0x60, 0x70, 0x80, 0xFF));
    const rdpq_trifmt_t *fmt = tex ? &TRIFMT_ZBUF_SHADE_TEX : &TRIFMT_ZBUF_SHADE;
    for (int l = 0; l < tb->count; l++) fill_layer(fmt, FILL_Z_FAR - FILL_Z_STEP * l, l);
}

// The instance table in one pass: culled, levels chosen, ordered (or not), drawn
static void draw_instances(const Camera *cam, const LightConfig *L) {
    if (!model_pass_begin(cam, L)) return;
    model_instances_draw(&tb->inst, cam);
    model_pass_end();
}

static void t3d_draw(Scene *scene) {
    (void)scene;
    if (!tb) return;
    const Camera *cam = scene_view_camera();
    const LightConfig *L = scene_view_light();
    const int v = tb->variant;
    tb->drawn_fb = engine_framebuffer();
    const uint32_t t0 = TICKS_READ();
    if (is_t3d_pillars(v)) draw_pillars(cam, L, v);
    else if (v == V_WALL) draw_wall(cam, L);
    else if (v >= V_MIX_1 && v <= V_MIX_16) draw_mixed(cam, L);
    else if (is_fill(v)) draw_fill();
    else if (is_instances(v)) draw_instances(cam, L);
    if (tb->measuring) {
        tb->pass_ticks += (uint32_t)TICKS_DISTANCE(t0, TICKS_READ());
        tb->pass_frames++;
    }
}

// ---- Measuring ----------------------------------------------------------------

// Without an SC64 (ares, whose window pictures come out black on some
// machines) a frame halfway through each step's warm-up goes into the log at
// half resolution, a T3D_FB row per line of RGBA5551 hex; on the console make
// BENCH_SHOTS=1 sends real pictures at that frame instead. Update code: the
// wait is allowed here, and the long frame it makes is shown and replaced
// before the measured frames begin
#define FB_DUMP_STEP 2
static void fb_dump(int step_frame) {
    if (remote_available() || !tb->drawn_fb || step_frame != BENCH_WARMUP_FRAMES / 2) return;
    rspq_wait();
    const surface_t *fb = tb->drawn_fb;
    const uint16_t *px = (const uint16_t *)UncachedAddr(fb->buffer);
    char line[ENGINE_SCREEN_W / FB_DUMP_STEP * 4 + 1];
    for (int y = 0; y < ENGINE_SCREEN_H; y += FB_DUMP_STEP) {
        int n = 0;
        for (int x = 0; x < ENGINE_SCREEN_W; x += FB_DUMP_STEP)
            n += snprintf(&line[n], sizeof(line) - n, "%04x", px[y * (fb->stride / 2) + x]);
        debugf("T3D_FB,%d,%d,%d,%s\n", tb->variant * 1000 + tb->count, y / FB_DUMP_STEP, ENGINE_SCREEN_W / FB_DUMP_STEP, line);
    }
}

static void t3d_update(Scene *scene, int step_frame) {
    (void)scene;
    if (!tb) return;
    fb_dump(step_frame);
    if (tb->variant == V_INST_MOVING) inst_turn();
    tb->measuring = step_frame >= BENCH_WARMUP_FRAMES;
    if (step_frame == BENCH_WARMUP_FRAMES) tb->starved_base = snd_stats()->starved;
    // The last loop iteration's CPU work and RDP busy share (the frames the
    // scene measures: those after the warm-up)
    if (step_frame > BENCH_WARMUP_FRAMES && tb->frames < BENCH_MEASURE_FRAMES) {
        const ProfilerFrame *pf = profiler_get();
        const uint32_t idle = pf->last_us[PROF_WAIT_DISPLAY] + pf->last_us[PROF_PACE] + pf->last_us[PROF_WAIT_INPUT];
        const uint32_t f = pf->last_us[PROF_FRAME], cpu = f > idle ? f - idle : 0;
        const RdpCounters *rc = profiler_rdp_get();
        tb->cpu_us[tb->frames] = (uint16_t)(cpu > 0xFFFF ? 0xFFFF : cpu);
        tb->rdp_permille[tb->frames] = rc->available && rc->last_clock_ms > 0.0f
            ? (uint16_t)(1000.0f * rc->last_busy_ms / rc->last_clock_ms + 0.5f) : 0xFFFF;
        tb->frames++;
    }
#if BENCH_T3D_LONG
    // A long step outlasts frametime's window of 256 presented frames: count
    // them in segments (the scene's BENCH rows then show the last segment)
    if (step_frame > BENCH_WARMUP_FRAMES && (step_frame - BENCH_WARMUP_FRAMES) % LONG_SEGMENT == 0) {
        FrameTimeStats ft;
        frametime_get(&ft, engine_frame_budget_ms());
        tb->long_presents += ft.presents;
        tb->long_late += ft.late;
        tb->long_torn += ft.torn;
        frametime_reset();
    }
#endif
}

// The 99th percentile as frametime.c takes it: in descending order, the value
// at index n / 100 (one of the P99_TOP largest)
static uint32_t p99(const uint16_t *v, int n, uint32_t *avg) {
    uint32_t top[P99_TOP] = {0};
    uint64_t sum = 0;
    const int k = n / 100;
    for (int i = 0; i < n; i++) {
        uint32_t x = v[i];
        sum += x;
        for (int j = 0; j <= k; j++) {
            if (x > top[j]) {
                const uint32_t moved = top[j];
                top[j] = x;
                x = moved;
            }
        }
    }
    *avg = n ? (uint32_t)(sum / (uint64_t)n) : 0;
    return n ? top[k] : 0;
}

static void t3d_finish_step(int step, int param) {
    if (!tb) return;
    const float budget = engine_frame_budget_ms();
    FrameTimeStats ft;
    frametime_get(&ft, budget);
    int late = ft.late, torn = ft.torn;
#if BENCH_T3D_LONG
    tb->long_presents += ft.presents;
    tb->long_late += ft.late;
    tb->long_torn += ft.torn;
    late = tb->long_late;
    torn = tb->long_torn;
#endif
    const int starved = snd_stats()->starved - tb->starved_base;
    RspSpanSummary rsp;
    bench_rsp_span(&rsp);
    RspSamplerCounts sc;
    rsp_span_sampler_get(&sc);
    uint32_t cpu_avg, rdp_avg = 0, rdp_p = 0;
    const uint32_t cpu_p = p99(tb->cpu_us, tb->frames, &cpu_avg);
    if (tb->frames > 0 && tb->rdp_permille[0] != 0xFFFF) rdp_p = p99(tb->rdp_permille, tb->frames, &rdp_avg);

    // A clock is unmeasured where its figure would read 0: the RSP with the
    // span's marks off, the RDP in ares (its busy counter stays 0). Unmeasured
    // clocks print -1, and so does the rule
    const bool rsp_known = rsp.n > 0, rdp_known = rdp_p > 0;
    // In ms of a frame: the RDP's busy share of the loop's iterations times
    // the frame's time, the budget or the step's mean frame time when that is
    // longer (below 60 FPS a frame lasts longer than the budget)
    const float frame_ms = ft.avg_ms > budget ? ft.avg_ms : budget;
    const float cpu_ms = cpu_p / 1000.0f;
    const float rsp_ms = rsp_known ? rsp.p99_us / 1000.0f : -1.0f;
    const float rdp_ms = rdp_known ? frame_ms * rdp_p / 1000.0f : -1.0f;
    const float limit = 0.8f * budget;
    const char *clock = "cpu";
    float highest = cpu_ms;
    if (rsp_known && rsp_ms > highest) { clock = "rsp"; highest = rsp_ms; }
    if (rdp_known && rdp_ms > highest) { clock = "rdp"; highest = rdp_ms; }
    const int rule = !rsp_known || !rdp_known ? -1
                   : cpu_ms <= limit && rsp_ms <= limit && rdp_ms <= limit && late == 0 && torn == 0 && starved == 0;

    // The span split by the status sampler: the share of its in-span running
    // samples taken while a SYNC_FULL was pending (SIG_RDPSYNCFULL). With the
    // engine's Z clear (rdpq_clear_z(): rdpq_fence()) that is the RSP waiting
    // at the frame's start, for the RDP to finish the frame before and the
    // clears; the rest of the span is the RSP's own work and its later waits.
    // Not separable without the sampler, or with the Z clear by the RDP (the
    // signal then also covers the RSP working on while the RDP finishes)
    const uint32_t in_span = sc.in_span[RSP_SAMPLE_IDLE] + sc.in_span[RSP_SAMPLE_AUDIO] +
                             sc.in_span[RSP_SAMPLE_ALONE] + sc.in_span[RSP_SAMPLE_WITH_RDP];
    const bool split = rsp_known && in_span > 0 && !zclear_by_rdp;
    const float wait_ms = split ? (rsp.avg_us / 1000.0f) * (float)sc.syncfull_pending / (float)in_span : -1.0f;
    const float rest_ms = split ? rsp.avg_us / 1000.0f - wait_ms : -1.0f;

    // The kind's own draw; on the CPU path, the scene's object loop (the
    // profiler's moving average over the step's last ~32 frames)
    const float pass_us = is_cpu_path(tb->variant) ? profiler_get()->avg_us[PROF_OBJECTS]
                        : tb->pass_frames ? (float)TICKS_TO_US(tb->pass_ticks) / tb->pass_frames : 0.0f;
    (void)step; (void)param; (void)rsp_ms; (void)rdp_ms; (void)clock; (void)rule; (void)pass_us;
    (void)wait_ms; (void)rest_ms; (void)late; (void)torn; (void)starved;
    debugf("BENCH_T3D,t3d,%d,%d,%d,%d,%d,%lu,%.0f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.1f,%d,%d,%d,%s,%d\n",
           step, param, tb->variant, tb->count, tb->passes, (unsigned long)tb->t3d_tris, pass_us,
           cpu_avg / 1000.0f, cpu_ms, rsp_known ? rsp.avg_us / 1000.0f : -1.0f, rsp_ms, wait_ms, rest_ms,
           rdp_known ? frame_ms * rdp_avg / 1000.0f : -1.0f, rdp_ms, budget, ft.avg_ms, ft.fps,
           late, torn, starved, clock, rule);
#if BENCH_T3D_LONG
    debugf("BENCH_T3D_LONG,%d,%d,%d,%d,%d,%d\n", param, tb->frames, tb->long_presents, tb->long_late,
           tb->long_torn, starved);
#endif
    if (is_instances(tb->variant)) {
        // The table's figures of the step's last frame
        const ModelInstanceStats *s = &tb->inst.stats;
        debugf("BENCH_T3D_INST,%d,%u,%u,%u,%u,%u,%u,%u,%lu\n", param, s->visible, s->moving, s->culled, s->batches,
               s->dropped, s->at_level[0], s->at_level[1], (unsigned long)s->triangles);
        (void)s;
    }
}

static const char *t3d_describe(int param, int *value) {
    static const char *const desc[] = {
        [V_CPU] = "%d pillars, the CPU path", [V_T3D] = "%d Tiny3D pillars, sun",
        [V_T3D_ST] = "%d Tiny3D, scale+translate", [V_T3D_STATIC] = "%d Tiny3D, static matrices",
        [V_T3D_IMM] = "%d Tiny3D, no blocks", [V_T3D_UNLIT] = "%d Tiny3D, unlit",
        [V_T3D_PT4] = "%d Tiny3D, sun + 4 points", [V_T3D_PT6] = "%d Tiny3D, 7 lights",
        [V_T3D_AA] = "%d Tiny3D, sun, RDP AA", [V_T3D_PT4_AA] = "%d Tiny3D, 4 points, AA",
        [V_WALL] = "wall, %d cells a side", [V_MIX_1] = "%d per path, one pass",
        [V_MIX_4] = "%d per path, 4 passes", [V_MIX_16] = "%d per path, 16 passes",
        [V_CPU_MUSIC] = "%d CPU pillars, music", [V_T3D_MUSIC] = "%d Tiny3D, music",
        [V_T3D_NOSPAN] = "%d Tiny3D, no span marks", [V_T3D_NOSAMPLER] = "%d Tiny3D, no sampler",
        [V_T3D_ZRDP] = "%d Tiny3D, Z clear by the RDP", [V_CPU_NOSAMPLER] = "%d CPU pillars, no sampler",
        [V_INST_STATIC] = "%d instances, static", [V_INST_MOVING] = "%d instances, turning",
        [V_INST_LOD] = "%d instances, 2 levels", [V_INST_ORDERED] = "%d of 4 kinds, ordered",
        [V_INST_UNORDERED] = "%d of 4 kinds, table order",
    };
    const int v = param / 1000;
    *value = param % 1000;
    if (v == V_FILL_ZRDP) return "%d layers flat, Z clear by the RDP";
    if (is_fill(v)) {
        static char line[48];
        snprintf(line, sizeof(line), "%%d layers %s", fill_names[fill_class(v)]);
        return line;
    }
    return v >= 0 && v < (int)(sizeof(desc) / sizeof(desc[0])) && desc[v] ? desc[v] : "%d";
}

const BenchKindOps bench_t3d_ops = {
    .build_steps = t3d_build_steps,
    .setup_step  = t3d_setup_step,
    .update      = t3d_update,
    .finish_step = t3d_finish_step,
    .teardown    = t3d_teardown,
    .describe    = t3d_describe,
    .draw        = t3d_draw,
};

#endif

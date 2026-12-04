// Bench = Material (ROADMAP_v2 Phase 3 S11b): material effects on the CPU
// path, drawn by the benchmark scene's object loop (bench_kind.h).
// param = variant*1000 + objects.
//
// Boxes of a fixed screen coverage (the scene's grid at BENCH_BOX_SCALE,
// textured once per face) in each effect against the same texture plain:
// the water texture plain, through the effects' path with nothing moving,
// scrolled, with a detail texture still and with both layers scrolling, and
// as translucent smooth two-layer water; the mipmapped ground texture without
// its mipmaps (the effect path, level 0), with them, as a plain material
// (the chain resident, its first level drawn), and the first two with fog. Then the fill-rate case: a ground of 36 tiles filling the screen,
// without mipmaps (1-cycle), mipmapped and with a detail texture (both
// 2-cycle). Last, in debug ROMs, a correctness step: boxes whose sides carry
// the two-layer detail and whose top a texture the TMEM owner cannot place
// (rom:/fxtest/, mip levels with sampling parameters of its own), drawn
// plain after the detail sides in the same mode run (with the RDP validator
// on, it checks the fallback's mode). One BENCH_MATERIAL row per step: the frame's CPU, the RDP's busy
// time, triangles, loads and their bytes, the TMEM owner's hits and misses,
// mode changes, effect binds and combiner switches per frame, and on the
// ground steps the shimmer measure: the mean luminance difference of
// neighbouring pixels in the top band of the picture (the far ground) and in
// a band near the bottom, read from the framebuffer the VI shows in the
// warm-up (debug ROMs).

#include <libdragon.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include "bench_kind.h"
#include "../render/texture.h"
#include "../render/atmosphere.h"
#include "../render/instance.h"
#include "../debug/stats.h"
#include "../debug/profiler.h"
#include "../debug/frametime.h"
#include "../engine/engine.h"
#include "../engine/engine_config.h"

enum {
    MATV_PLAIN,             // the water texture, no effects: the reference
    MATV_REPEAT,            // the effects' path, nothing moving: its fixed cost
    MATV_SCROLL,            // scrolled
    MATV_DETAIL,            // a detail texture, still (2-cycle)
    MATV_DETAIL_SCROLL,     // two-layer water: both scrolling
    MATV_WATER,             // the same, translucent and smooth
    MATV_MIP_OFF,           // the ground texture through the effects' path, level 0 only
    MATV_MIP,               // mipmapped (2-cycle, trilinear)
    MATV_MIP_PLAIN,         // a plain material on the mipmapped sprite: its chain resident, level 0 drawn
    MATV_MIP_OFF_FOG,       // MIP_OFF with fog
    MATV_MIP_FOG,           // MIP with fog (the blender's first cycle)
    MATV_FIELD_OFF,         // the ground filling the screen, no mipmaps
    MATV_FIELD_MIP,         // mipmapped
    MATV_FIELD_DETAIL,      // a detail texture over it
    MATV_FALLBACK,          // detail sides, then a top the owner cannot place: drawn plain (debug ROMs)
    MATV_COUNT
};

static const char *const material_desc[MATV_COUNT] = {
    [MATV_PLAIN]         = "%d boxes, plain texture",
    [MATV_REPEAT]        = "%d boxes, effect path (repeat)",
    [MATV_SCROLL]        = "%d boxes, scrolled",
    [MATV_DETAIL]        = "%d boxes, detail texture",
    [MATV_DETAIL_SCROLL] = "%d boxes, detail, both scroll",
    [MATV_WATER]         = "%d boxes, translucent water",
    [MATV_MIP_OFF]       = "%d boxes, ground, no mipmaps",
    [MATV_MIP]           = "%d boxes, ground, mipmapped",
    [MATV_MIP_PLAIN]     = "%d boxes, ground, plain (level 0)",
    [MATV_MIP_OFF_FOG]   = "%d boxes, no mipmaps, fog",
    [MATV_MIP_FOG]       = "%d boxes, mipmapped, fog",
    [MATV_FIELD_OFF]     = "%d tiles of ground, no mipmaps",
    [MATV_FIELD_MIP]     = "%d tiles of ground, mipmapped",
    [MATV_FIELD_DETAIL]  = "%d tiles of ground, detail",
    [MATV_FALLBACK]      = "%d boxes, detail, plain fallback",
};

// The kind's textures, in slots the benchmark scene leaves free (it loads
// 0-7), and their sprites (assets/, tools/gen_material_assets.py)
#define MAT_SLOT_WATER   8
#define MAT_SLOT_RIPPLE  9
#define MAT_SLOT_GROUND  10
static const struct { int slot; const char *path; } mat_textures[] = {
    {MAT_SLOT_WATER, "rom:/fx_water.sprite"}, {MAT_SLOT_RIPPLE, "rom:/fx_ripple.sprite"},
    {MAT_SLOT_GROUND, "rom:/fx_ground.sprite"},
};
#define MAT_TEXTURES ((int)(sizeof(mat_textures) / sizeof(mat_textures[0])))
// The fallback step's texture, packed into debug ROMs only (src/scenes/game.mk)
#define MAT_SLOT_UNPLACED 11
#define MAT_PATH_UNPLACED "rom:/fxtest/fx_ground.sprite"

// The effects: two-layer water, the ground's mipmaps; the field's tiles carry
// the water's detail on the ground
#define MAT_DETAIL_SCALE 2                  // four detail texels per base texel
#define MAT_OPACITY      190

// The fill-rate field: 6 x 6 tiles of 2 x 2 quads, 400 units each, two
// repeats of the texture per tile, under a camera looking down far enough
// that the ground fills the picture and every vertex lies in front of the
// near plane (BENCH_MATERIAL's rejected_near column says so)
#define FIELD_SIDE       6
#define FIELD_TILE       400.0f
#define FIELD_REPEATS    2
#define FIELD_ELEVATION  0.85f
#define FIELD_DISTANCE   600.0f

// The shimmer measure: rows of the picture compared (the status line is at 214)
#define SHIMMER_FRAME    45                 // in the warm-up
#define SHIMMER_FAR_Y0   8
#define SHIMMER_FAR_Y1   56
#define SHIMMER_NEAR_Y0  150
#define SHIMMER_NEAR_Y1  200

typedef struct {
    Mesh box[MATV_FIELD_OFF];               // one per box variant
    Mesh tile[3];                           // the field's: no mipmaps, mipmapped, detail
    Mesh fallback;                          // MATV_FALLBACK's (empty without its texture)
} MaterialMeshes;
static MaterialMeshes *mm;
static bool textures_loaded, unplaced_loaded;

static int      step_param = -1;
static bool     hdr_printed;
static Scene   *bench_scene;
static float    cam_elevation, cam_distance;
static vec3_t   cam_target;
static uint32_t acc_frames, acc_uploads, acc_bytes, acc_hits, acc_misses, acc_modes, acc_tris, acc_near;
static TextureFxStats fx_start;
static float    far_contrast = -1.0f, near_contrast = -1.0f;

// A unit cube (+-1), a planar group per face, wound counter-clockwise from
// outside; texture coordinates cover a 32x32 texture once per face. The top
// (+Y, the third face: drawn after a side in every view from above) takes
// 'top' when given, a second material of the same mode
static void build_box_top(Mesh *m, Material mat, const MaterialFx *fx, const Material *top, const MaterialFx *top_fx) {
    static const float n6[6][3] = {{0,0,1},{0,0,-1},{0,1,0},{0,-1,0},{1,0,0},{-1,0,0}};
    static const float v6[6][4][3] = {
        {{-1,-1, 1},{ 1,-1, 1},{ 1, 1, 1},{-1, 1, 1}},
        {{ 1,-1,-1},{-1,-1,-1},{-1, 1,-1},{ 1, 1,-1}},
        {{-1, 1, 1},{ 1, 1, 1},{ 1, 1,-1},{-1, 1,-1}},
        {{-1,-1,-1},{ 1,-1,-1},{ 1,-1, 1},{-1,-1, 1}},
        {{ 1,-1, 1},{ 1,-1,-1},{ 1, 1,-1},{ 1, 1, 1}},
        {{-1,-1,-1},{-1,-1, 1},{-1, 1, 1},{-1, 1,-1}},
    };
    static const float uv4[4][2] = {{0,32},{32,32},{32,0},{0,0}};
    mesh_init(m);
    int mi = fx ? mesh_add_material_fx(m, mat, fx) : mesh_add_material(m, mat);
    int mt = !top ? mi : top_fx ? mesh_add_material_fx(m, *top, top_fx) : mesh_add_material(m, *top);
    for (int f = 0; f < 6; f++) {
        mesh_begin_group(m, f == 2 ? mt : mi);
        int base = m->vertex_count;
        for (int v = 0; v < 4; v++) {
            mesh_add_vertex(m, (MeshVertex){
                .position = {v6[f][v][0], v6[f][v][1], v6[f][v][2]},
                .normal   = {n6[f][0], n6[f][1], n6[f][2]},
                .uv       = {uv4[v][0], uv4[v][1]},
            });
        }
        mesh_add_triangle(m, base, base + 1, base + 2);
        mesh_add_triangle(m, base, base + 2, base + 3);
        mesh_end_group(m);
    }
    mesh_finalize(m);
}

static void build_box(Mesh *m, Material mat, const MaterialFx *fx) {
    build_box_top(m, mat, fx, NULL, NULL);
}

// The fallback step's texture is in debug ROMs only
static bool unplaced_packed(void) {
    struct stat st;
    return stat(MAT_PATH_UNPLACED, &st) == 0;
}

// A unit tile (+-1 in X and Z, facing up) of 2 x 2 quads, FIELD_REPEATS
// repeats of a 32x32 texture across it
static void build_tile(Mesh *m, const MaterialFx *fx) {
    mesh_init(m);
    int mi = mesh_add_material_fx(m, MATERIAL_TEX(MAT_SLOT_GROUND), fx);
    mesh_begin_group(m, mi);
    const float texels = 32.0f * FIELD_REPEATS;
    for (int j = 0; j <= 2; j++) {
        for (int i = 0; i <= 2; i++) {
            mesh_add_vertex(m, (MeshVertex){
                .position = {i - 1.0f, 0.0f, j - 1.0f}, .normal = {0, 1, 0},
                .uv = {texels * i * 0.5f, texels * j * 0.5f},
            });
        }
    }
    for (int j = 0; j < 2; j++) {
        for (int i = 0; i < 2; i++) {
            int a = j * 3 + i;          // (x, z), (x, z+1), (x+1, z+1), (x+1, z): counter-clockwise from above
            mesh_add_triangle(m, a, a + 3, a + 4);
            mesh_add_triangle(m, a, a + 4, a + 1);
        }
    }
    mesh_end_group(m);
    mesh_finalize(m);
}

static void build_meshes(void) {
    if (mm) return;
    if (!textures_loaded) {
        bool ok = true;
        for (int i = 0; i < MAT_TEXTURES; i++) ok &= texture_load_slot(mat_textures[i].slot, mat_textures[i].path);
        assertf(ok, "Bench = Material: its textures (assets/fx_*.png)");
        (void)ok;                           // assertf is compiled out in release
        textures_loaded = true;
        unplaced_loaded = unplaced_packed() && texture_load_slot(MAT_SLOT_UNPLACED, MAT_PATH_UNPLACED);
    }
    mm = malloc(sizeof(*mm));
    assertf(mm, "Bench = Material: no memory for its meshes");
    if (!mm) return;
    const Material water = MATERIAL_TEX(MAT_SLOT_WATER);
    const Material glass = MATERIAL_TEX(MAT_SLOT_WATER, .shading = MATERIAL_SHADE_SMOOTH,
                                        .transparency = MATERIAL_TRANSPARENCY(MAT_OPACITY));
    const Material ground = MATERIAL_TEX(MAT_SLOT_GROUND);
    const MaterialFx two_layer = MATERIAL_FX_DEF(.scroll_s = MATERIAL_FX_RATE(8), .scroll_t = MATERIAL_FX_RATE(3),
                                                 .detail_slot = MAT_SLOT_RIPPLE, .detail_scale = MAT_DETAIL_SCALE,
                                                 .detail_scroll_s = MATERIAL_FX_RATE(-12),
                                                 .detail_scroll_t = MATERIAL_FX_RATE(5));
    build_box(&mm->box[MATV_PLAIN], water, NULL);
    build_box(&mm->box[MATV_REPEAT], water, &MATERIAL_FX_DEF());
    build_box(&mm->box[MATV_SCROLL], water, &MATERIAL_FX_DEF(.scroll_s = MATERIAL_FX_RATE(8),
                                                              .scroll_t = MATERIAL_FX_RATE(3)));
    build_box(&mm->box[MATV_DETAIL], water, &MATERIAL_FX_DEF(.detail_slot = MAT_SLOT_RIPPLE,
                                                              .detail_scale = MAT_DETAIL_SCALE));
    build_box(&mm->box[MATV_DETAIL_SCROLL], water, &two_layer);
    build_box(&mm->box[MATV_WATER], glass, &two_layer);
    build_box(&mm->box[MATV_MIP_OFF], ground, &MATERIAL_FX_DEF());
    build_box(&mm->box[MATV_MIP], ground, &MATERIAL_FX_DEF(.flags = MATERIAL_FX_MIPMAP));
    build_box(&mm->box[MATV_MIP_PLAIN], ground, NULL);
    build_box(&mm->box[MATV_MIP_OFF_FOG], ground, &MATERIAL_FX_DEF());
    build_box(&mm->box[MATV_MIP_FOG], ground, &MATERIAL_FX_DEF(.flags = MATERIAL_FX_MIPMAP));
    build_tile(&mm->tile[0], &MATERIAL_FX_DEF());
    build_tile(&mm->tile[1], &MATERIAL_FX_DEF(.flags = MATERIAL_FX_MIPMAP));
    build_tile(&mm->tile[2], &MATERIAL_FX_DEF(.detail_slot = MAT_SLOT_RIPPLE, .detail_scale = MAT_DETAIL_SCALE));
    // Sides with the two-layer detail, a top whose texture the owner cannot
    // place: an effect material of the same mode, drawn plain
    mesh_init(&mm->fallback);
    if (unplaced_loaded) {
        const Material top = MATERIAL_TEX(MAT_SLOT_UNPLACED);
        build_box_top(&mm->fallback, water, &two_layer, &top, &MATERIAL_FX_DEF());
    }
    // Built after scene_init(): the open geometry page gives back its rest
    mesh_placement_trim();
}

static void material_build_steps(void) {
    hdr_printed = false;
    // Interleaved so drift hits every variant alike: the water at 16 boxes,
    // three of them again at 32, the ground's at 16, then the fill-rate field
    for (int v = MATV_PLAIN; v <= MATV_WATER; v++) bench_add_step(BENCH_MATERIAL, v * 1000 + 16);
    static const int at32[] = {MATV_PLAIN, MATV_SCROLL, MATV_DETAIL_SCROLL};
    for (unsigned i = 0; i < sizeof(at32) / sizeof(at32[0]); i++) bench_add_step(BENCH_MATERIAL, at32[i] * 1000 + 32);
    for (int v = MATV_MIP_OFF; v <= MATV_MIP_FOG; v++) bench_add_step(BENCH_MATERIAL, v * 1000 + 16);
    for (int v = MATV_FIELD_OFF; v <= MATV_FIELD_DETAIL; v++)
        bench_add_step(BENCH_MATERIAL, v * 1000 + FIELD_SIDE * FIELD_SIDE);
    if (unplaced_packed()) bench_add_step(BENCH_MATERIAL, MATV_FALLBACK * 1000 + 16);
}

static bool is_field(int v) { return v >= MATV_FIELD_OFF && v <= MATV_FIELD_DETAIL; }
static bool has_fog(int v) { return v == MATV_MIP_OFF_FOG || v == MATV_MIP_FOG; }

static void material_setup_step(Scene *scene, int param) {
    if (!hdr_printed) {
        debugf("BENCH_MATERIAL_HDR,kind,step,param,variant,objects,frames,cpu_avg_ms,rdp_busy_ms,tris,rejected_near,"
               "uploads,upload_bytes,hits,misses,mode_changes,fx_binds,fx_tiles_kept,combiner_changes,objects_us,far_contrast,"
               "near_contrast\n");
        hdr_printed = true;
    }
    int v = param / 1000, n = param % 1000;
    if (v >= MATV_COUNT) v = MATV_PLAIN;
    step_param = param;
    build_meshes();
    if (!bench_scene) {
        bench_scene = scene;
        cam_elevation = scene->camera.elevation;
        cam_distance = scene->camera.distance;
        cam_target = scene->camera.target;
    }
    scene->camera.elevation = is_field(v) ? FIELD_ELEVATION : cam_elevation;
    scene->camera.distance = is_field(v) ? FIELD_DISTANCE : cam_distance;
    scene->camera.target = is_field(v) ? (vec3_t){0.0f, 0.0f, 0.0f} : cam_target;
    scene->camera.dirty = true;

    // Fog in every step (bench_kind.h): Bench = Alpha's, every object partly fogged
    if (has_fog(v)) {
        atmosphere_set_fog_color(RGBA32(0x60, 0x70, 0x80, 0xFF));
        atmosphere_set_fog_near(600.0f);
        atmosphere_set_fog_far(2000.0f);
        atmosphere_set_fog_enabled(true);
    } else {
        atmosphere_set_fog_enabled(false);
    }

    if (mm && is_field(v)) {
        int count = bench_layout_grid(FIELD_SIDE * FIELD_SIDE);
        const float half = (FIELD_SIDE - 1) * FIELD_TILE * 0.5f;
        const float s = FIELD_TILE * 0.5f;
        for (int i = 0; i < count; i++) {
            bench_set_instance(i, &mm->tile[v - MATV_FIELD_OFF], (vec3_t){s, 1.0f, s});
            bench_set_instance_pos(i, (vec3_t){(i % FIELD_SIDE) * FIELD_TILE - half, 0.0f,
                                               (i / FIELD_SIDE) * FIELD_TILE - half});
        }
    } else if (mm) {
        int count = bench_layout_grid(n);
        Mesh *mesh = v == MATV_FALLBACK ? &mm->fallback : &mm->box[v];
        for (int i = 0; i < count; i++) bench_set_instance(i, mesh, BENCH_BOX_SCALE);
    }
    acc_frames = acc_uploads = acc_bytes = acc_hits = acc_misses = acc_modes = acc_tris = acc_near = 0;
    far_contrast = near_contrast = -1.0f;
}

#if ENGINE_DEBUG
// Mean luminance difference of horizontally and vertically neighbouring
// pixels over rows [y0, y1) of the picture the VI shows (RGBA16), 0..93: a
// texture minified without mipmaps aliases into speckle, so the far ground
// measures high without mipmaps and low with them
static float picture_contrast(int y0, int y1) {
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
    surface_t fb = display_get_current_framebuffer();       // a libdragon preview API
#pragma GCC diagnostic pop
    if (surface_get_format(&fb) != FMT_RGBA16 || y1 > fb.height) return -1.0f;
    const uint16_t *px = (const uint16_t *)UncachedAddr(fb.buffer);
    const int pitch = fb.stride / 2;
    uint32_t sum = 0, count = 0;
    for (int y = y0; y < y1 - 1; y++) {
        for (int x = 0; x < fb.width - 1; x++) {
            uint16_t p = px[y * pitch + x], r = px[y * pitch + x + 1], d = px[(y + 1) * pitch + x];
            int l = (p >> 11) + ((p >> 6) & 31) + ((p >> 1) & 31);
            int lr = (r >> 11) + ((r >> 6) & 31) + ((r >> 1) & 31);
            int ld = (d >> 11) + ((d >> 6) & 31) + ((d >> 1) & 31);
            sum += (uint32_t)(abs(l - lr) + abs(l - ld));
            count += 2;
        }
    }
    return count ? (float)sum / (float)count : -1.0f;
}
#endif

// The measured frames' counters (stats_get(): the frame before, a measured one)
static void material_update(Scene *scene, int step_frame) {
    (void)scene;
#if ENGINE_DEBUG
    if (step_frame == SHIMMER_FRAME && is_field(step_param / 1000)) {
        far_contrast = picture_contrast(SHIMMER_FAR_Y0, SHIMMER_FAR_Y1);
        near_contrast = picture_contrast(SHIMMER_NEAR_Y0, SHIMMER_NEAR_Y1);
    }
#endif
    if (step_frame == BENCH_WARMUP_FRAMES) texture_fx_stats(&fx_start);
    if (step_frame <= BENCH_WARMUP_FRAMES) return;
    const EngineStats *s = stats_get();
    acc_frames++;
    acc_uploads += s->tex_uploads;
    acc_bytes += s->tex_upload_bytes;
    acc_hits += s->tex_hits;
    acc_misses += s->tex_misses;
    acc_modes += s->mode_changes;
    acc_tris += s->tris_mesh;
    acc_near += s->tris_rejected_near;
}

static void material_finish_step(int step, int param) {
    int v = param / 1000;
    float n = acc_frames ? (float)acc_frames : 1.0f;
    TextureFxStats fx;
    texture_fx_stats(&fx);
    FrameTimeStats ft;
    frametime_get(&ft, engine_frame_budget_ms());
    const RdpCounters *rdp = profiler_rdp_get();
    float objects_us = g_prof_on ? profiler_get()->avg_us[PROF_OBJECTS] : -1.0f;
    float binds = (fx.binds - fx_start.binds) / n, kept = (fx.tiles_kept - fx_start.tiles_kept) / n;
    float combiners = (fx.combiner_changes - fx_start.combiner_changes) / n;
    (void)step; (void)v; (void)ft; (void)rdp; (void)objects_us; (void)binds; (void)kept; (void)combiners;   // debugf: debug only
    debugf("BENCH_MATERIAL,%s,%d,%d,%d,%d,%lu,%.2f,%.2f,%.0f,%.1f,%.2f,%.0f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.0f,%.2f,%.2f\n",
           benchmark_kind_name(BENCH_MATERIAL), step, param, v, param % 1000, (unsigned long)acc_frames,
           ft.cpu_avg_ms, rdp->available ? rdp->busy_ms : -1.0f, acc_tris / n, acc_near / n, acc_uploads / n,
           acc_bytes / n, acc_hits / n, acc_misses / n, acc_modes / n, binds, kept, combiners, objects_us,
           (double)far_contrast, (double)near_contrast);
}

// The run leaves the kind: fog off, the camera back, the meshes and the
// texture slots freed (each sprite once the RDP is past it, D43)
static void material_teardown(void) {
    atmosphere_set_fog_enabled(false);
    if (bench_scene) {
        bench_scene->camera.elevation = cam_elevation;
        bench_scene->camera.distance = cam_distance;
        bench_scene->camera.target = cam_target;
        bench_scene->camera.dirty = true;
        bench_scene = NULL;
    }
    if (mm) {
        for (int i = 0; i < MATV_FIELD_OFF; i++) mesh_cleanup(&mm->box[i]);
        for (int i = 0; i < 3; i++) mesh_cleanup(&mm->tile[i]);
        mesh_cleanup(&mm->fallback);
        free(mm);
        mm = NULL;
    }
    if (textures_loaded) {
        for (int i = 0; i < MAT_TEXTURES; i++) texture_free_slot(mat_textures[i].slot);
        if (unplaced_loaded) texture_free_slot(MAT_SLOT_UNPLACED);
        textures_loaded = unplaced_loaded = false;
    }
    step_param = -1;
}

// Every frame at the start of the scene's draw: the translucent water's boxes
// back to front, with the frame's camera (docs/RENDERING.md, "The draw order")
static void material_draw(Scene *scene) {
    (void)scene;
    if (step_param / 1000 == MATV_WATER) instance_order_back_to_front(scene_view_camera());
}

static const char *material_describe(int param, int *value) {
    *value = param % 1000;
    int v = param / 1000;
    return v < MATV_COUNT ? material_desc[v] : "%d objects";
}

const BenchKindOps bench_material_ops = {
    .build_steps = material_build_steps,
    .setup_step  = material_setup_step,
    .update      = material_update,
    .finish_step = material_finish_step,
    .teardown    = material_teardown,
    .describe    = material_describe,
    .draw        = material_draw,
};

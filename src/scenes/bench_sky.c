// Bench = Sky (ROADMAP_v2 Phase 3 S9): the sky's costs, one variant per
// step, on an empty scene and over 16 pillars (bench_kind.h).
// param = variant*1000 + objects. docs/SKY.md has the results.
//
// The camera is lowered so the horizon is on screen (the benchmark's own
// view looks down past it). The sky has Clear Day's gradient and no fog
// (the scene's default), so the panorama keeps its own colours. RDP time is
// the BENCH row's rdp_busy_ms against the gradient-only step; the BENCH_SKY
// row has the sky's CPU time and what it loaded into TMEM.

#include <libdragon.h>
#include <malloc.h>
#include <string.h>
#include "bench_kind.h"
#include "../render/atmosphere.h"
#include "../render/skybox.h"
#include "../render/postfx.h"
#include "../engine/engine.h"
#include "../debug/profiler.h"

enum {
    SKYV_GRADIENT,   // the gradient alone (fill strips)
    SKYV_PANORAMA,   // + the panorama: CI4 at 1:1 in copy mode (the demo's)
    SKYV_GRADE,      // + the panorama and a colour grade (Dusk)
    SKYV_FADE,       // the gradient and the scene fade's rectangle at 50 %
    SKYV_CI8,        // the panorama as CI8 (converted at the step's start)
    SKYV_RGBA16,     // ... as RGBA16 (no palette: no tint either)
    SKYV_ROWS32,     // its bottom 32 rows only (the band half as tall)
    SKYV_SCALE2,     // a 640x32 copy drawn at 2x in standard mode
    SKYV_COUNT
};
static const char *const sky_desc[SKYV_COUNT] = {
    "%d pillars, gradient", "%d pillars, panorama CI4 1:1", "%d pillars, panorama + grade",
    "%d pillars, gradient + fade 50%%", "%d pillars, panorama CI8 1:1", "%d pillars, panorama RGBA16 1:1",
    "%d pillars, panorama 32 rows", "%d pillars, panorama CI4 at 2x",
};
static const char *const sky_name[SKYV_COUNT] = {
    "gradient", "ci4", "ci4+grade", "fade50", "ci8", "rgba16", "ci4_rows32", "ci4_x2",
};

#define SKY_ELEVATION   0.14f      // horizon ~29 px above the centre: the band from y ~34 to ~98

static Scene     *sky_scene;
static bool       entered;         // state saved at the kind's first step
static float      saved_elevation;
static bool       saved_sky_on;
static SkyConfig  saved_sky;
static bool       hdr_printed;
static sprite_t  *pano;            // the demo's panorama, CI4
static surface_t  variant;         // the step's converted copy (CI8, RGBA16, half size), or none
static int        image_bytes;     // pixels of the image the step draws (0: none)

// Measured per frame by the update hook (the last frame's work)
static uint32_t   acc_frames, acc_fills, acc_uploads, acc_blits, acc_tluts, acc_passes;
static uint64_t   acc_texels, acc_bytes, acc_postfx_us;

static void free_variant(void) {
    if (variant.buffer) engine_call_after_rdp(free_uncached, variant.buffer);
    variant = (surface_t){0};
}

static void free_sprite(void *p) { sprite_free((sprite_t *)p); }

// Texel (x, y) of a CI4 surface: the high nibble is the left texel
static inline int ci4_at(const surface_t *s, int x, int y) {
    uint8_t b = ((const uint8_t *)s->buffer)[y * s->stride + x / 2];
    return (x & 1) ? (b & 15) : (b >> 4);
}

// CI8 and RGBA16 copies are 1280 texels wide, more than one RDP texture image
// can be (1024): they are stored as two 640-texel columns, the right half
// under the left (skybox_set_surface's `columns`)
#define FOLD_COLUMNS    2

// The step's copy of the panorama in another format or size
static void build_variant(int v, const surface_t *src, const uint16_t *pal) {
    free_variant();
    int w = src->width, h = src->height;
    int fw = w / FOLD_COLUMNS;
    if (v == SKYV_CI8) {
        variant = surface_alloc(FMT_CI8, fw, h * FOLD_COLUMNS);
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
                ((uint8_t *)variant.buffer)[(y + x / fw * h) * variant.stride + x % fw] = ci4_at(src, x, y);
    } else if (v == SKYV_RGBA16) {
        variant = surface_alloc(FMT_RGBA16, fw, h * FOLD_COLUMNS);
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
                ((uint16_t *)variant.buffer)[(y + x / fw * h) * variant.stride / 2 + x % fw] = pal[ci4_at(src, x, y)];
    } else if (v == SKYV_SCALE2) {
        variant = surface_alloc(FMT_CI4, w / 2, h / 2);
        uint8_t *dst = variant.buffer;
        for (int y = 0; y < h / 2; y++)
            for (int x = 0; x < w / 2; x += 2)
                dst[y * variant.stride + x / 2] = (ci4_at(src, 2 * x, 2 * y) << 4) | ci4_at(src, 2 * x + 2, 2 * y);
    }
}

static void sky_build_steps(void) {
    // Interleaved: every variant alone, then every variant over 16 pillars
    static const int n[] = {0, 16};
    for (unsigned i = 0; i < sizeof(n) / sizeof(n[0]); i++)
        for (int v = 0; v < SKYV_COUNT; v++) bench_add_step(BENCH_SKY, v * 1000 + n[i]);
}

static void sky_setup_step(Scene *scene, int param) {
    if (!hdr_printed) {
        debugf("BENCH_SKY_HDR,kind,step,param,variant,sky_us,sky_peak_us,fills,uploads,blits,tluts,texels,"
               "tmem_bytes,haze,postfx_passes,postfx_us,image_bytes\n");
        hdr_printed = true;
    }
    if (!entered) {
        sky_scene = scene;
        saved_elevation = scene->camera.elevation;
        saved_sky_on = atmosphere_get_sky_enabled();
        saved_sky = *atmosphere_get_sky();
        pano = sprite_load("rom:/sky_panorama.sprite");
        entered = true;
    }
    int v = param / 1000;
    bench_layout_grid(param % 1000);
    scene->camera.elevation = SKY_ELEVATION;
    scene->camera.dirty = true;
    atmosphere_set_sky_config(&atmosphere_get_preset(ATMOSPHERE_CLEAR_DAY)->sky);
    atmosphere_set_sky_enabled(true);

    skybox_unload();
    surface_t src = sprite_get_pixels(pano);
    const uint16_t *pal = sprite_get_palette(pano);
    build_variant(v, &src, pal);
    surface_t shown = {0};
    switch (v) {
    case SKYV_PANORAMA:
    case SKYV_GRADE:
        shown = src;
        skybox_set_surface(&shown, pal, 16, 1, SKY_PANO_BELOW, 1);
        break;
    case SKYV_CI8:
        shown = variant;
        skybox_set_surface(&shown, pal, 16, 1, SKY_PANO_BELOW, FOLD_COLUMNS);
        break;
    case SKYV_RGBA16:
        shown = variant;
        skybox_set_surface(&shown, NULL, 0, 1, SKY_PANO_BELOW, FOLD_COLUMNS);
        break;
    case SKYV_ROWS32:
        shown = surface_make_sub(&src, 0, src.height - 32, src.width, 32);
        skybox_set_surface(&shown, pal, 16, 1, SKY_PANO_BELOW, 1);
        break;
    case SKYV_SCALE2:
        shown = variant;
        skybox_set_surface(&shown, pal, 16, 2, SKY_PANO_BELOW / 2, 1);
        break;
    default:
        break;
    }
    image_bytes = shown.buffer ? shown.stride * shown.height : 0;
    if (v == SKYV_GRADE)      grade_set(GRADE_DUSK);
    else if (v == SKYV_FADE)  grade_set_color(RGBA32(0, 0, 0, 128));   // the scene fade at 50 %
    else                      grade_set(GRADE_OFF);
    grade_set_deferred(false);

    acc_frames = acc_fills = acc_uploads = acc_blits = acc_tluts = acc_passes = 0;
    acc_texels = acc_bytes = acc_postfx_us = 0;
}

static void sky_update(Scene *scene, int step_frame) {
    (void)scene;
    // The previous frame's work; frame 0's belongs to the step before
    PostfxStats fx = postfx_stats_take();
    if (step_frame == 0) return;
    const SkyStats *s = sky_stats();
    acc_frames++;
    acc_fills += s->fills;
    acc_uploads += s->uploads;
    acc_blits += s->blits;
    acc_tluts += s->tluts;
    acc_texels += s->texels;
    acc_bytes += s->bytes;
    acc_passes += fx.passes;
    acc_postfx_us += fx.us;
}

static void sky_finish_step(int step, int param) {
    float n = acc_frames ? (float)acc_frames : 1.0f;
    const ProfilerFrame *pf = profiler_get();
    float sky_us = g_prof_on ? pf->avg_us[PROF_SKY] : -1.0f;
    int sky_peak = g_prof_on ? (int)pf->peak_us[PROF_SKY] : -1;
    (void)n; (void)pf; (void)sky_us; (void)sky_peak; (void)step; (void)param; (void)sky_name;   // debugf is compiled out in release
    debugf("BENCH_SKY,%s,%d,%d,%s,%.0f,%d,%.1f,%.1f,%.1f,%.1f,%.0f,%.0f,%d,%.2f,%.1f,%d\n",
           benchmark_kind_name(BENCH_SKY), step, param, sky_name[param / 1000], sky_us, sky_peak,
           acc_fills / n, acc_uploads / n, acc_blits / n, acc_tluts / n, (float)acc_texels / n,
           (float)acc_bytes / n, sky_stats()->haze, acc_passes / n, (float)acc_postfx_us / n, image_bytes);
}

// The run leaves the kind: the panorama and grade off, the sky and the
// camera as the scene had them
static void sky_teardown(void) {
    skybox_unload();
    free_variant();
    if (pano) engine_call_after_rdp(free_sprite, pano);
    pano = NULL;
    grade_set(GRADE_OFF);
    if (entered) {
        atmosphere_set_sky_config(&saved_sky);
        atmosphere_set_sky_enabled(saved_sky_on);
        sky_scene->camera.elevation = saved_elevation;
        sky_scene->camera.dirty = true;
    }
    entered = false;
    hdr_printed = false;
}

static const char *sky_describe(int param, int *value) {
    *value = param % 1000;
    return sky_desc[param / 1000];
}

const BenchKindOps bench_sky_ops = {
    .build_steps = sky_build_steps,
    .setup_step  = sky_setup_step,
    .update      = sky_update,
    .finish_step = sky_finish_step,
    .teardown    = sky_teardown,
    .describe    = sky_describe,
};

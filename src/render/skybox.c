#include "skybox.h"
#include "atmosphere.h"
#include "tmem.h"
#include "../engine/engine.h"
#include "../engine/engine_config.h"
#include <malloc.h>
#include <string.h>

// Tinted palettes are written in turn: a frame still queued for the RDP keeps
// reading the one it was recorded with. Each frame in flight holds a
// framebuffer, so while one records at most ENGINE_FB_COUNT - 1 are pending;
// one slot spare
#define TLUT_RING   (ENGINE_FB_COUNT + 1)
_Static_assert(TLUT_RING > ENGINE_FB_COUNT, "a palette slot per frame in flight, and the one recording");

// The tile the pieces are loaded through (TILE0 draws them); libdragon's
// uploads use the tile after the drawing tile the same way
#define SKY_LOAD_TILE   TILE1

// What the palette's tint was computed from
typedef struct {
    int      fog_on, fog_far;
    uint16_t horizon;
    int      mul[3];
} TintKey;

// Field by field: the struct has padding memcmp would compare
static bool tint_key_equal(const TintKey *a, const TintKey *b) {
    return a->fog_on == b->fog_on && a->fog_far == b->fog_far && a->horizon == b->horizon &&
           a->mul[0] == b->mul[0] && a->mul[1] == b->mul[1] && a->mul[2] == b->mul[2];
}

static struct {
    bool            active;
    sprite_t       *sprite;     // skybox_load()'s, freed by skybox_unload()
    surface_t       surf;
    const uint16_t *palette;    // the image's own colours (CI formats)
    int             colors;
    SkyImageInfo    info;
    uint16_t       *tlut;       // TLUT_RING tinted palettes of `colors` entries
    int             tlut_slot;
    TintKey         key;
    bool            key_valid;
    int             heap;
} sky;

static SkyStats stats;

static void free_sprite(void *p) { sprite_free((sprite_t *)p); }

void skybox_unload(void) {
    if (sky.sprite) engine_call_after_rdp(free_sprite, sky.sprite);
    if (sky.tlut) engine_call_after_rdp(free, sky.tlut);
    memset(&sky, 0, sizeof(sky));
}

bool skybox_active(void) { return sky.active; }
int  skybox_heap_bytes(void) { return sky.heap; }

static bool set_surface(const surface_t *surf, const uint16_t *palette, int colors, int scale, int below,
                        int columns) {
    skybox_unload();
    tex_format_t fmt = surface_get_format(surf);
    bool ci = fmt == FMT_CI4 || fmt == FMT_CI8;
    int bpp = TEX_FORMAT_BITDEPTH(fmt);
    if (columns < 1) columns = 1;
    sky.info = (SkyImageInfo){
        .width = surf->width * columns, .height = surf->height / columns, .bpp = bpp,
        .palette = ci, .scale = scale, .below = below, .fold = surf->width,
    };
    // Loads start on TMEM lines and a column's last line ends at its width;
    // the stride and the stacked height are what the RDP's texture image can
    // address (a 4-bit image loads as 8-bit; skybox_draw's LOAD_TILE ends are
    // then at most 1023 inclusive)
    int line = SKY_TMEM_LINE * 8 / bpp;
    int load_width = bpp == 4 ? surf->stride : surf->stride * 8 / bpp;
    bool ok = (ci || fmt == FMT_RGBA16) && (!ci || (palette && colors > 0 && colors <= 256)) &&
              surf->width % line == 0 && surf->height % columns == 0 &&
              load_width <= SKY_LOAD_MAX_WIDTH && surf->height <= SKY_LOAD_MAX_WIDTH &&
              scale >= 1 && sky_piece_width(&sky.info, sky.info.height) > 0;
    assertf(ok, "skybox: %dx%d %s in %d columns does not fit the panorama contract (docs/SKY.md)",
            surf->width, surf->height, tex_format_name(fmt), columns);
    if (!ok) return false;
    if (ci) {
        sky.tlut = malloc(TLUT_RING * colors * sizeof(uint16_t));
        if (!sky.tlut) return false;
        sky.heap += TLUT_RING * colors * (int)sizeof(uint16_t);
    }
    if (sky.info.width * scale != SKY_PANO_WIDTH)
        debugf("skybox: %d texels at scale %d for 360 degrees (contract %d): the band scrolls %+.0f%% "
               "against the scenery\n", sky.info.width, scale, SKY_PANO_WIDTH,
               100.0f * ((float)(sky.info.width * scale) / SKY_PANO_WIDTH - 1.0f));
    sky.surf = *surf;
    sky.palette = palette;
    sky.colors = colors;
    sky.active = true;
    return true;
}

void skybox_set_surface(const surface_t *surf, const uint16_t *palette, int colors, int scale, int below,
                        int columns) {
    set_surface(surf, palette, colors, scale, below, columns);
}

bool skybox_load(const char *path) {
    skybox_unload();
    int before = mallinfo().uordblks;
    // A missing file stops at libdragon's assertion (debug builds); false
    // means a file that is not the contract's format or size
    sprite_t *spr = sprite_load(path);
    if (!spr) return false;
    surface_t s = sprite_get_pixels(spr);
    tex_format_t fmt = sprite_get_format(spr);
    // Files are CI4 with a 16-entry palette (the contract). A CI8 file's
    // palette length is only known through a preview API, and a 1280-texel
    // CI8 or RGBA16 image is too wide for one RDP texture image; other
    // formats go through skybox_set_surface(), folded into columns.
    if (fmt != FMT_CI4) {
        debugf("skybox: %s is %s; the panorama contract is CI4\n", path, tex_format_name(fmt));
        sprite_free(spr);
        return false;
    }
    if (!set_surface(&s, sprite_get_palette(spr), 16, 1, SKY_PANO_BELOW, 1)) {
        sprite_free(spr);
        return false;
    }
    sky.sprite = spr;
    sky.heap = mallinfo().uordblks - before;     // the sprite and the tinted palettes
    if (!(sky.palette[SKY_PANO_HAZE_INDEX] & 1))
        debugf("skybox: %s: palette entry %d (the horizon haze) is transparent\n", path, SKY_PANO_HAZE_INDEX);
    debugf("skybox: %s %dx%d %s, %d bytes of heap\n", path, s.width, s.height, tex_format_name(fmt), sky.heap);
    return true;
}

// The palette for this frame's fog and light, rewritten only when they change
static void update_tint(const LightConfig *light, color_t horizon, int haze) {
    const FogConfig *fog = atmosphere_get_fog();
    float mul[3];
    sky_light_mul(light->sun_color, light->sun_intensity, light->ambient, mul);
    TintKey k = {
        .fog_on = fog->enabled, .fog_far = (int)fog->far_distance,
        .horizon = sky_pack_rgba16(horizon),
        .mul = {(int)(mul[0] * 255.0f), (int)(mul[1] * 255.0f), (int)(mul[2] * 255.0f)},
    };
    if (sky.key_valid && tint_key_equal(&k, &sky.key)) return;
    sky.key = k;
    sky.key_valid = true;
    sky.tlut_slot = (sky.tlut_slot + 1) % TLUT_RING;
    uint16_t *dst = sky.tlut + sky.tlut_slot * sky.colors;
    sky_tint_palette(sky.palette, dst, sky.colors, mul, horizon, haze, SKY_PANO_HAZE_INDEX);
    data_cache_hit_writeback(dst, sky.colors * sizeof(uint16_t));
}

int skybox_begin(const Camera *cam, const LightConfig *light, color_t horizon, SkyBandPlan *plan) {
    plan->count = 0;
    if (!sky.active) return ENGINE_SCREEN_H;
    SkyView v;
    sky_view_from_dir(cam->view_dir.x, cam->view_dir.y, cam->view_dir.z, cam->fov_y,
                      ENGINE_SCREEN_W, ENGINE_SCREEN_H, &v);
    sky_band_plan(&sky.info, &v, plan);
    const FogConfig *fog = atmosphere_get_fog();
    int haze = sky_haze(fog->enabled, fog->far_distance);
    stats.haze = haze;
    if (haze >= 255) plan->count = 0;            // gone in the fog: the ground colour stays
    else if (sky.info.palette && plan->count) update_tint(light, horizon, haze);
    return plan->ground_y;
}

void skybox_draw(const SkyBandPlan *p) {
    if (p->count == 0) return;
    // Its pieces load up to the whole lower half (all of TMEM for an RGBA16
    // image), its palette is palette 0 and it sets TILE0 and TILE1: nothing
    // the TMEM owner placed is safe from it (tmem.h)
    tmem_invalidate();
    if (p->copy) {
        rdpq_set_mode_copy(true);                // 1:1, transparent texels skipped
    } else {
        // Scaled, or one row (sky_band.h): point-sampled texture rectangles,
        // undithered so the colours are copy mode's
        rdpq_set_mode_standard();
        rdpq_mode_combiner(RDPQ_COMBINER_TEX);
        rdpq_mode_alphacompare(1);
        rdpq_mode_dithering(DITHER_NONE_NONE);
    }
    if (sky.info.palette) {
        rdpq_mode_tlut(TLUT_RGBA16);
        rdpq_tex_upload_tlut(sky.tlut + sky.tlut_slot * sky.colors, 0, sky.colors);
        stats.tluts++;
        stats.bytes += sky.colors * sizeof(uint16_t);
    }
    // The loads by hand rather than rdpq_tex_upload_sub() per piece: the
    // image and both tiles are set once, each piece is then one LOAD_TILE and
    // one SET_TILE_SIZE (a third of the CPU per piece), and the drawing
    // tile's coordinates stay at 0..piece (rdpq_tex_upload_sub keeps them in
    // the whole image's, which stop at 1023). A 4-bit image loads as 8-bit
    // (LOAD_TILE has no 4-bit mode), as libdragon does. The coordinates and
    // limits are sky_band.c's (host-tested).
    const int rows = p->t1 - p->t0;
    const int bpp = sky.info.bpp;
    const tex_format_t fmt = surface_get_format(&sky.surf);
    const tex_format_t load_fmt = bpp == 4 ? FMT_I8 : fmt;
    const int pitch = sky_plan_pitch(&sky.info, p);          // TMEM bytes per row: whole lines
    rdpq_set_texture_image_raw(0, PhysicalAddr(sky.surf.buffer), load_fmt,
                               bpp == 4 ? sky.surf.stride : sky.surf.stride * 8 / bpp, sky.surf.height);
    rdpq_set_tile(SKY_LOAD_TILE, load_fmt, 0, pitch, NULL);
    rdpq_set_tile(TILE0, fmt, 0, pitch, NULL);               // palette 0, no wrap: rectangles stay inside
    for (int i = 0; i < p->count; i++) {
        const SkySpan *sp = &p->span[i];
        SkyLoad ld;
        sky_piece_load(&sky.info, p, sp, &ld);
        // The fixed-point form: rdpq_load_tile() asserts exclusive ends
        // below 1024, the hardware takes inclusive ones (up to 1023)
        rdpq_load_tile_fx(SKY_LOAD_TILE, ld.s0 * 4, ld.t0 * 4, ld.s1 * 4, ld.t1 * 4);
        SkyRect rc;
        sky_piece_rect(&sky.info, p, sp, &rc);
        rdpq_set_tile_size(TILE0, 0, 0, rc.tile_s1, rc.tile_t1);
        if (p->copy)
            rdpq_texture_rectangle(TILE0, rc.x0, rc.y0, rc.x1, rc.y1, rc.s0, rc.t0);
        else
            rdpq_texture_rectangle_scaled(TILE0, rc.x0, rc.y0, rc.x1, rc.y1, rc.s0, rc.t0, rc.s1, rc.t1);
        int texels = (sp->ls1 - sp->ls0) * rows;
        stats.uploads++;
        stats.blits++;
        stats.texels += texels;
        stats.bytes += texels * sky.info.bpp / 8;
    }
}

const SkyStats *sky_stats(void) { return &stats; }

void sky_stats_begin(void) {
    stats = (SkyStats){0};
}

void sky_stats_add_fills(int n) {
    stats.fills += n;
}

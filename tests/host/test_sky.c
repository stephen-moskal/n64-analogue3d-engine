#include <stdlib.h>
#include "test.h"
#include "render/sky_band.h"
#include "render/postfx_grade.h"

// The sky panorama's arithmetic (src/render/sky_band.c) and the colour grade
// table (src/render/postfx_grade.c), Phase 3 S9.

#define PI_F 3.14159265f

static const SkyImageInfo ci4 = {
    .width = SKY_PANO_WIDTH, .height = SKY_PANO_HEIGHT, .bpp = 4, .palette = true,
    .scale = 1, .below = SKY_PANO_BELOW,
};

static SkyView view_at(float yaw, float pitch_tan) {
    SkyView v;
    sky_view_from_dir(0.0f, 0.0f, -1.0f, 1.0472f, 320, 240, &v);
    v.yaw = yaw;
    v.pitch_tan = pitch_tan;
    return v;
}

// Yaw and pitch from a direction: -Z is 0, turning right (+X) is positive
static void test_view_from_dir(void) {
    SkyView v;
    sky_view_from_dir(0.0f, 0.0f, -1.0f, 1.0472f, 320, 240, &v);
    CHECK_NEAR(v.yaw, 0.0f, 1e-5f);
    CHECK_NEAR(v.pitch_tan, 0.0f, 1e-5f);
    CHECK_NEAR(v.focal, 207.85f, 0.05f);           // 120 / tan(30 degrees)
    sky_view_from_dir(1.0f, 0.0f, 0.0f, 1.0472f, 320, 240, &v);
    CHECK_NEAR(v.yaw, PI_F / 2.0f, 1e-5f);
    sky_view_from_dir(0.0f, -0.7071f, -0.7071f, 1.0472f, 320, 240, &v);
    CHECK_NEAR(v.pitch_tan, -1.0f, 1e-4f);          // 45 degrees down
    sky_view_from_dir(0.0f, -1.0f, 0.0f, 1.0472f, 320, 240, &v);
    CHECK(v.pitch_tan < -1.0f && v.pitch_tan >= -8.0f);   // straight down: clamped, finite
}

// The widest piece that fits TMEM, in whole TMEM lines
static void test_piece_width(void) {
    CHECK(sky_piece_width(&ci4, 64) == 64);         // 2 KB / 64 rows = 32 bytes = 64 texels
    CHECK(sky_piece_width(&ci4, 48) == 80);         // 42 bytes -> 40
    CHECK(sky_piece_width(&ci4, 32) == 128);
    SkyImageInfo ci8 = ci4;   ci8.bpp = 8;
    SkyImageInfo rgba = ci4;  rgba.bpp = 16; rgba.palette = false;
    CHECK(sky_piece_width(&ci8, 64) == 32);
    CHECK(sky_piece_width(&rgba, 64) == 32);        // 4 KB without a palette
    CHECK(sky_piece_width(&ci4, 0) == 0);
    CHECK(sky_piece_width(&rgba, 600) == 0);        // not one TMEM line per row
    // A few rows: capped by the tile's 1024 texels (and so its 9-bit pitch)
    CHECK(sky_piece_width(&ci4, 1) == SKY_TILE_MAX_TEXELS);
    CHECK(sky_piece_width(&ci8, 1) == SKY_TILE_MAX_TEXELS);
    CHECK(sky_piece_width(&rgba, 1) == SKY_TILE_MAX_TEXELS);   // TMEM alone: 2048 texels, a 4096-byte pitch
    CHECK(sky_piece_width(&rgba, 2) == SKY_TILE_MAX_TEXELS);
    CHECK(sky_piece_width(&rgba, 3) == 680);
    int bad = 0;
    const SkyImageInfo *imgs[] = {&ci4, &ci8, &rgba};
    for (int k = 0; k < 3; k++)
        for (int rows = 1; rows <= 64; rows++) {
            int w = sky_piece_width(imgs[k], rows);
            int pitch = w * imgs[k]->bpp / 8;
            if (w <= 0 || w > SKY_TILE_MAX_TEXELS || pitch % 8 || pitch / 8 > SKY_TILE_MAX_LINES) bad++;
            if (pitch * rows > (imgs[k]->palette ? SKY_TMEM_BYTES / 2 : SKY_TMEM_BYTES)) bad++;
        }
    CHECK(bad == 0);
}

// Every texture rectangle of a plan as skybox_draw() sends it (sky_piece_rect,
// sky_piece_load): rdpq's clipping of a negative start, copy mode's inclusive
// bounds (libdragon takes a pixel off the right and bottom edges), the RDP's
// texel steps, the screen's last row. Counts the rectangles that address a
// texel outside the tile SET_TILE_SIZE gave the piece (itself within what
// LOAD_TILE loaded), first and last texel in s and t: (*hw) as the RDP reads
// them, (*val) as libdragon's validator computes them (rdpq_debug.c,
// TEX_RECT: it widens a copy-mode rectangle for the inclusive right edge but
// not for the bottom one, so it takes a one-row rectangle to end at t = -1,
// an error in copy mode; in 1-cycle mode the tiles clamp and it says nothing)
#define SCREEN_H 240
static void rect_texels(const SkyImageInfo *img, const SkyBandPlan *p, int *hw, int *val) {
    const int div = img->bpp == 4 ? 2 : 1;
    for (int i = 0; i < p->count; i++) {
        const SkySpan *sp = &p->span[i];
        SkyRect rc;
        SkyLoad ld;
        sky_piece_rect(img, p, sp, &rc);
        sky_piece_load(img, p, sp, &ld);
        // The tile covers what LOAD_TILE put in TMEM, no more
        *hw += rc.tile_s1 < 1 || rc.tile_t1 < 1 ||
               rc.tile_s1 > (ld.s1 - ld.s0) * div || rc.tile_t1 > ld.t1 - ld.t0;
        // Copy mode steps one texel per pixel; rdpq_texture_rectangle_scaled
        // steps the texel span over the pixel span
        if (p->copy) *hw += rc.x1 - rc.x0 != rc.s1 - rc.s0 || rc.y1 - rc.y0 != rc.t1 - rc.t0;
        double dsdx = p->copy ? 1.0 : (double)(rc.s1 - rc.s0) / (rc.x1 - rc.x0);
        double dtdy = p->copy ? 1.0 : (double)(rc.t1 - rc.t0) / (rc.y1 - rc.y0);
        double x0 = rc.x0, y0 = rc.y0, x1 = rc.x1, y1 = rc.y1, s0 = rc.s0, t0 = rc.t0;
        if (x0 < 0) { s0 -= x0 * dsdx; x0 = 0; }                 // rdpq clips a negative start
        if (y0 < 0) { t0 -= y0 * dtdy; y0 = 0; }
        if (p->copy) { x1 -= 1; y1 -= 1; }                       // what reaches the RDP
        double last_x = p->copy ? x1 : x1 - 1;                   // the last pixel drawn
        double last_y = p->copy ? y1 : y1 - 1;
        if (last_y > SCREEN_H - 1) last_y = SCREEN_H - 1;        // the scissor
        double s_lo = floor(s0), s_hi = floor(s0 + (last_x - x0) * dsdx);
        double t_lo = floor(t0), t_hi = floor(t0 + (last_y - y0) * dtdy);
        *hw += s_lo < 0 || s_hi > rc.tile_s1 - 1 || t_lo < 0 || t_hi > rc.tile_t1 - 1;
        if (p->copy) {
            double vs = s0 + (x1 - x0), vt = t0 + (y1 - y0 - 1);
            *val += s0 < 0 || vs > rc.tile_s1 - 1 || t0 < 0 || vt < 0 || vt > rc.tile_t1 - 1;
        }
    }
}

// Every plan covers the screen left to right with contiguous texels,
// wrapping at the seam; every load fits TMEM on whole lines, inside one
// stored column, within what LOAD_TILE, SET_TILE and the tile can address, and
// every texel a rectangle addresses lies in its tile (rect_texels)
static int check_plan(const SkyImageInfo *img, const SkyBandPlan *p, int screen_w) {
    int bad = 0;
    int hw = 0, val = 0;
    rect_texels(img, p, &hw, &val);
    bad += hw + val;
    int line = SKY_TMEM_LINE * 8 / img->bpp;
    int div = img->bpp == 4 ? 2 : 1;
    int tmem = img->palette ? SKY_TMEM_BYTES / 2 : SKY_TMEM_BYTES;
    int fold = img->fold ? img->fold : img->width;
    int stacked = img->height * ((img->width + fold - 1) / fold);
    int rows = p->t1 - p->t0;
    int pitch = sky_plan_pitch(img, p);
    if (p->count < 1) return 1;
    if (p->t0 < 0 || p->t1 > img->height || rows < 1) bad++;
    if (pitch % 8 || pitch / 8 > SKY_TILE_MAX_LINES || pitch * rows > tmem) bad++;      // SET_TILE, TMEM
    if (fold / div > SKY_LOAD_MAX_WIDTH || stacked > SKY_LOAD_MAX_WIDTH) bad++;        // the texture image
    if (p->span[0].x > 0 || p->span[0].x <= -img->scale) bad++;
    for (int i = 0; i < p->count; i++) {
        const SkySpan *s = &p->span[i];
        if (s->ds0 >= s->ds1 || s->ls0 > s->ds0 || s->ls1 < s->ds1) bad++;
        if (s->ls0 % line || (s->ls1 % line && s->ls1 != img->width) || s->ls1 > img->width) bad++;
        if ((s->ls1 - s->ls0) * img->bpp / 8 * rows > tmem) bad++;
        if (s->ls1 - s->ls0 > p->piece || s->ls1 - s->ls0 > SKY_TILE_MAX_TEXELS) bad++;   // SET_TILE_SIZE
        if (img->fold && s->ls0 / img->fold != (s->ls1 - 1) / img->fold) bad++;   // inside one stored column
        // LOAD_TILE: inclusive ends (exclusive - 1) below 1024 load texels,
        // the rectangle as wide as the piece, rows inside the stored column
        SkyLoad ld;
        sky_piece_load(img, p, s, &ld);
        if (ld.s0 < 0 || ld.s0 >= ld.s1 || ld.s1 - 1 >= SKY_LOAD_MAX_WIDTH || ld.s1 * div > fold) bad++;
        if (ld.t0 < 0 || ld.t0 >= ld.t1 || ld.t1 - 1 >= SKY_LOAD_MAX_WIDTH || ld.t1 > stacked) bad++;
        if ((ld.s1 - ld.s0) * div != s->ls1 - s->ls0 || ld.t1 - ld.t0 != rows) bad++;
        if (ld.t0 % img->height != p->t0) bad++;
        // The texture rectangle's s coordinates stay inside the tile
        if (s->ds1 - s->ls0 > SKY_TILE_MAX_TEXELS) bad++;
        if (i > 0) {
            const SkySpan *q = &p->span[i - 1];
            if (s->x != q->x + (q->ds1 - q->ds0) * img->scale) bad++;
            int next = q->ds1 == img->width ? 0 : q->ds1;
            if (s->ds0 != next) bad++;
        }
    }
    const SkySpan *last = &p->span[p->count - 1];
    int end = last->x + (last->ds1 - last->ds0) * img->scale;
    if (end < screen_w || end >= screen_w + img->scale) bad++;
    return bad;
}

static void test_plan_covers_screen(void) {
    SkyImageInfo ci8 = ci4;    ci8.bpp = 8;
    SkyImageInfo rgba = ci4;   rgba.bpp = 16; rgba.palette = false;
    SkyImageInfo half = ci4;   half.width /= 2; half.height /= 2; half.scale = 2; half.below /= 2;
    SkyImageInfo ci8f = ci8;   ci8f.fold = 640;     // Bench = Sky's CI8 and RGBA16 copies
    SkyImageInfo rgbaf = rgba; rgbaf.fold = 640;
    SkyImageInfo odd = ci4;    odd.fold = 400;      // not a multiple of the piece width
    SkyImageInfo ci8s = ci8;   ci8s.width = 1024;   // the widest CI8 and RGBA16 images in one column
    SkyImageInfo rgbas = rgba; rgbas.width = 1024;
    // (1280-texel CI8 and RGBA16 images need two columns: check_plan fails them)
    const SkyImageInfo *imgs[] = {&ci4, &half, &ci8f, &rgbaf, &odd, &ci8s, &rgbas};
    int bad = 0, seams = 0, max_count = 0;
    for (int k = 0; k < 7; k++) {
        for (int step = 0; step < 720; step++) {
            float yaw = -PI_F + step * (2.0f * PI_F / 720.0f) + 0.0013f;
            SkyView v = view_at(yaw, -0.2f);
            SkyBandPlan p;
            int n = sky_band_plan(imgs[k], &v, &p);
            bad += n != p.count;
            bad += check_plan(imgs[k], &p, 320);
            for (int i = 0; i < p.count; i++) seams += p.span[i].ds1 == imgs[k]->width;
            if (p.count > max_count) max_count = p.count;
        }
    }
    CHECK(bad == 0);
    CHECK(seams > 0);                                // the seam was crossed and handled
    CHECK(max_count <= 13);                          // RGBA16: 320 / 32 + edge + seam + fold
}

// One, two and three rows on screen, at the screen's top (the band's last
// rows) and at its bottom (its first rows), 1:1 and at 2x: the rectangles
// stay inside their tiles as the RDP reads them and as the validator
// computes them, and a one-row band is not drawn in copy mode
static void test_plan_edges(void) {
    SkyImageInfo half = ci4;  half.width /= 2; half.height /= 2; half.scale = 2; half.below /= 2;
    const SkyImageInfo *imgs[] = {&ci4, &half};
    const float focal = 207.846f;
    int bad = 0, cases = 0;
    for (int k = 0; k < 2; k++) {
        const SkyImageInfo *img = imgs[k];
        const int sc = img->scale;
        for (int r = 1; r <= 3; r++) {
            for (int edge = 0; edge < 2; edge++) {
                // the band's bottom edge (y_bottom) for r texel rows on screen
                int y_bottom = edge == 0 ? r * sc : SCREEN_H - r * sc + img->height * sc;
                float horizon = (float)(y_bottom - img->below * sc) + 0.1f;
                for (int step = 0; step < 36; step++) {
                    SkyView v = view_at(-PI_F + step * (2.0f * PI_F / 36.0f) + 0.003f, (horizon - 120.0f) / focal);
                    SkyBandPlan p;
                    cases++;
                    if (sky_band_plan(img, &v, &p) == 0) { bad++; continue; }
                    int hw = 0, val = 0;
                    rect_texels(img, &p, &hw, &val);
                    bad += hw + val + check_plan(img, &p, 320);
                    bad += p.t1 - p.t0 != r;
                    bad += edge == 0 ? (p.t1 != img->height || p.y != 0) : (p.t0 != 0 || p.y != SCREEN_H - r * sc);
                    bad += p.copy != (sc == 1 && r >= 2);
                }
            }
        }
    }
    CHECK(cases == 2 * 3 * 2 * 36);
    CHECK(bad == 0);
}

// The same for every number of visible rows: the horizon swept from above
// the screen (the band's top rows off it, down to one row) to below it (the
// band's bottom rows off it), at several yaws
static void test_plan_every_row_count(void) {
    SkyImageInfo ci8 = ci4;    ci8.bpp = 8;
    SkyImageInfo rgba = ci4;   rgba.bpp = 16; rgba.palette = false;
    SkyImageInfo half = ci4;   half.width /= 2; half.height /= 2; half.scale = 2; half.below /= 2;
    SkyImageInfo ci8f = ci8;   ci8f.fold = 640;
    SkyImageInfo rgbaf = rgba; rgbaf.fold = 640;
    const SkyImageInfo *imgs[] = {&ci4, &ci8f, &rgbaf, &half};
    const float focal = 207.846f;
    int bad = 0, plans = 0;
    for (int k = 0; k < 4; k++) {
        bool seen_top[SKY_PANO_HEIGHT + 1] = {0}, seen_bottom[SKY_PANO_HEIGHT + 1] = {0};
        for (int horizon = -80; horizon <= 320; horizon++) {
            for (int step = 0; step < 24; step++) {
                // the pitch whose horizon lands on this row
                SkyView v = view_at(-PI_F + step * (2.0f * PI_F / 24.0f) + 0.01f, ((float)horizon - 120.0f) / focal);
                SkyBandPlan p;
                if (sky_band_plan(imgs[k], &v, &p) == 0) {
                    bad += p.ground_y != 0 && p.ground_y != 240;          // off screen: all ground or all gradient
                    continue;
                }
                plans++;
                bad += check_plan(imgs[k], &p, 320);
                int rows = p.t1 - p.t0;
                if (p.t0 > 0) seen_top[rows] = true;                      // cut by the screen's top
                if (p.t1 < imgs[k]->height) seen_bottom[rows] = true;     // cut by its bottom
                int band_bottom = p.y + rows * imgs[k]->scale;            // the band's last row + 1
                bad += p.ground_y != (band_bottom < 240 ? band_bottom : 240);
            }
        }
        int missing = 0;
        for (int r = 1; r < imgs[k]->height; r++) missing += !seen_top[r] + !seen_bottom[r];
        CHECK(missing == 0);
    }
    CHECK(plans > 10000);
    CHECK(bad == 0);
}

// One column is the same plan as no fold; a stored column maps back to the
// rows it was stacked at
static void test_fold(void) {
    SkyImageInfo whole = ci4;  whole.fold = SKY_PANO_WIDTH;
    int same = 1;
    for (int step = 0; step < 90; step++) {
        SkyView v = view_at(-PI_F + step * 0.07f, -0.1f);
        SkyBandPlan a, b;
        sky_band_plan(&ci4, &v, &a);
        sky_band_plan(&whole, &v, &b);
        same &= a.count == b.count;
        for (int i = 0; i < a.count && i < b.count; i++)
            same &= a.span[i].ls0 == b.span[i].ls0 && a.span[i].ls1 == b.span[i].ls1 && a.span[i].x == b.span[i].x;
    }
    CHECK(same);
    SkyImageInfo f = ci4;  f.fold = 640;
    int x = -1;
    CHECK(sky_fold_column(&f, 0, &x) == 0 && x == 0);
    CHECK(sky_fold_column(&f, 639, &x) == 0 && x == 639);
    CHECK(sky_fold_column(&f, 640, &x) == 1 && x == 0);
    CHECK(sky_fold_column(&f, 1279, &x) == 1 && x == 639);
    CHECK(sky_fold_column(&ci4, 1279, &x) == 0 && x == 1279);

    // 1280 CI8 texels in one column are wider than a texture image: folded, fine
    SkyImageInfo ci8 = ci4;  ci8.bpp = 8;
    SkyImageInfo ci8f = ci8; ci8f.fold = 640;
    SkyView v = view_at(0.5f, -0.2f);
    SkyBandPlan p;
    sky_band_plan(&ci8, &v, &p);
    CHECK(check_plan(&ci8, &p, 320) != 0);
    sky_band_plan(&ci8f, &v, &p);
    CHECK(check_plan(&ci8f, &p, 320) == 0);
}

// The piece counts the format table in docs/SKY.md quotes
static void test_plan_piece_counts(void) {
    SkyBandPlan p;
    SkyView v = view_at(0.0f, -0.2f);
    sky_band_plan(&ci4, &v, &p);
    CHECK(p.count >= 5 && p.count <= 7);             // 320 texels in 64-texel pieces
    SkyImageInfo rows32 = ci4;  rows32.height = 32;
    sky_band_plan(&rows32, &v, &p);
    CHECK(p.count >= 3 && p.count <= 4);             // 128-texel pieces
}

// Turning by one texel's angle scrolls the band by one pixel; yaw -pi and
// +pi are the same view
static void test_scroll_and_wrap(void) {
    SkyBandPlan a, b;
    SkyView v = view_at(0.4f, 0.0f);
    sky_band_plan(&ci4, &v, &a);
    v.yaw += 2.0f * PI_F / SKY_PANO_WIDTH;
    sky_band_plan(&ci4, &v, &b);
    int ua = a.span[0].ds0, ub = b.span[0].ds0;
    CHECK((ub - ua + SKY_PANO_WIDTH) % SKY_PANO_WIDTH == 1);

    SkyView l = view_at(-PI_F, 0.0f), r = view_at(PI_F, 0.0f);
    sky_band_plan(&ci4, &l, &a);
    sky_band_plan(&ci4, &r, &b);
    CHECK(abs(a.span[0].ds0 - b.span[0].ds0) <= 1 || abs(a.span[0].ds0 - b.span[0].ds0) >= SKY_PANO_WIDTH - 1);

    // Looking down -Z the screen's centre column shows texel 0
    SkyView c = view_at(0.0f, 0.0f);
    sky_band_plan(&ci4, &c, &a);
    CHECK(a.span[0].ds0 == SKY_PANO_WIDTH - 160);
}

// The band hangs from the horizon; the gradient stops at its bottom row
static void test_plan_vertical(void) {
    SkyBandPlan p;
    SkyView v = view_at(0.0f, 0.0f);                 // level: horizon at y = 120
    CHECK(sky_band_plan(&ci4, &v, &p) > 0);
    CHECK(p.ground_y == 120 + SKY_PANO_BELOW);
    CHECK(p.t0 == 0 && p.t1 == SKY_PANO_HEIGHT);
    CHECK(p.y == 120 + SKY_PANO_BELOW - SKY_PANO_HEIGHT);

    v = view_at(0.0f, -0.4f);                        // horizon at 120 - 83 = 37: the top rows are off screen
    sky_band_plan(&ci4, &v, &p);
    CHECK(p.y == 0 && p.t0 > 0 && p.t1 == SKY_PANO_HEIGHT);
    CHECK(p.ground_y == 37 + SKY_PANO_BELOW);

    v = view_at(0.0f, -1.0f);                        // looking 45 degrees down: band above the screen
    CHECK(sky_band_plan(&ci4, &v, &p) == 0);
    CHECK(p.ground_y == 0);                          // all ground colour

    v = view_at(0.0f, 1.0f);                         // looking up: band below the screen
    CHECK(sky_band_plan(&ci4, &v, &p) == 0);
    CHECK(p.ground_y == 240);                        // all gradient

    v = view_at(0.0f, 0.6f);                         // looking up a little: horizon at 120 + 125 = 245,
    CHECK(sky_band_plan(&ci4, &v, &p) > 0);          // the band from 189 down past the screen's bottom
    CHECK(p.t0 == 0 && p.y == 245 + SKY_PANO_BELOW - SKY_PANO_HEIGHT);
    CHECK(p.t1 == 240 - p.y && p.t1 < SKY_PANO_HEIGHT);
    CHECK(p.ground_y == 240);                        // no ground fill: the gradient runs under the band
    CHECK(check_plan(&ci4, &p, 320) == 0);

    SkyImageInfo half = ci4;  half.width /= 2; half.height /= 2; half.scale = 2; half.below /= 2;
    v = view_at(0.3f, -0.6f);                        // scaled, top clipped mid-texel
    CHECK(sky_band_plan(&half, &v, &p) > 0);
    CHECK(p.y <= 0 && p.y > -2);
    CHECK(check_plan(&half, &p, 320) == 0);
}

// Fog fades the band into the horizon colour: none without fog, hidden at
// the densest fog
static void test_haze(void) {
    float c, h;
    sky_haze_get_range(&c, &h);
    CHECK(c == SKY_HAZE_CLEAR_FAR_DEFAULT && h == SKY_HAZE_HIDDEN_FAR_DEFAULT);
    CHECK(sky_haze(false, 400.0f) == 0);
    CHECK(sky_haze(true, SKY_HAZE_CLEAR_FAR_DEFAULT) == 0);
    CHECK(sky_haze(true, 5000.0f) == 0);
    CHECK(sky_haze(true, SKY_HAZE_HIDDEN_FAR_DEFAULT) == 255);
    CHECK(sky_haze(true, 100.0f) == 255);
    int mid = sky_haze(true, 0.5f * (SKY_HAZE_CLEAR_FAR_DEFAULT + SKY_HAZE_HIDDEN_FAR_DEFAULT));
    CHECK(mid >= 126 && mid <= 129);
    int last = -1, mono = 1;
    for (float far = 2000.0f; far >= 350.0f; far -= 50.0f) {
        int hz = sky_haze(true, far);
        if (hz < last) mono = 0;
        last = hz;
    }
    CHECK(mono);
}

// A game with a larger world sets its own range (F18); a bad range is refused
// and leaves the one before
static void test_haze_range(void) {
    CHECK(sky_haze_set_range(14000.0f, 3500.0f));
    CHECK(sky_haze(true, 14000.0f) == 0);
    CHECK(sky_haze(true, 3500.0f) == 255);
    CHECK(sky_haze(true, 1400.0f) == 255);                  // the default's clear distance: hidden here
    int mid = sky_haze(true, 0.5f * (14000.0f + 3500.0f));
    CHECK(mid >= 126 && mid <= 129);

    CHECK(!sky_haze_set_range(300.0f, 300.0f));             // no range
    CHECK(!sky_haze_set_range(300.0f, 900.0f));             // reversed
    CHECK(!sky_haze_set_range(900.0f, -1.0f));              // negative
    CHECK(!sky_haze_set_range(NAN, 100.0f));
    float c, h;
    sky_haze_get_range(&c, &h);
    CHECK(c == 14000.0f && h == 3500.0f);                   // unchanged by the refusals
    sky_haze_get_range(NULL, NULL);                         // either may be NULL

    CHECK(sky_haze_set_range(SKY_HAZE_CLEAR_FAR_DEFAULT, SKY_HAZE_HIDDEN_FAR_DEFAULT));   // the default back
    CHECK(sky_haze(true, SKY_HAZE_HIDDEN_FAR_DEFAULT) == 255);
}

// The light on the band against Clear Day's
static void test_light_mul(void) {
    float m[3];
    const float sun[3] = {0.85f, 0.80f, 0.70f}, amb[3] = {0.20f, 0.20f, 0.25f};
    sky_light_mul(sun, 1.0f, amb, m);
    CHECK_NEAR(m[0], 1.0f, 1e-5f);
    CHECK_NEAR(m[1], 1.0f, 1e-5f);
    CHECK_NEAR(m[2], 1.0f, 1e-5f);
    const float zero[3] = {0, 0, 0};
    sky_light_mul(sun, 0.0f, zero, m);
    CHECK(m[0] == 0.0f && m[1] == 0.0f && m[2] == 0.0f);
    const float bright[3] = {2.0f, 2.0f, 2.0f};
    sky_light_mul(bright, 1.0f, bright, m);
    CHECK(m[0] == 1.0f && m[2] == 1.0f);             // never brighter than painted
}

// The palette tint: identity in daylight without fog, the horizon colour at
// full haze, the alpha bit kept, the haze entry exact
static void test_tint(void) {
    const float one[3] = {1, 1, 1}, half[3] = {0.5f, 0.5f, 0.5f};
    color_t sky = RGBA32(0xC0, 0xD8, 0xE8, 0xFF);
    int same = 1;
    for (int c = 0; c < 65536; c += 7) same &= sky_tint_rgba16((uint16_t)c, one, sky, 0) == c;
    CHECK(same);
    CHECK(sky_tint_rgba16(0xFFFF, one, sky, 255) == (sky_pack_rgba16(sky) | 1));
    CHECK((sky_tint_rgba16(0xFFFE, one, sky, 255) & 1) == 0);      // transparent stays transparent
    uint16_t dim = sky_tint_rgba16(0xFFFF, half, sky, 0);
    CHECK(((dim >> 11) & 31) == 15 || ((dim >> 11) & 31) == 16);   // white at half light
    CHECK(sky_pack_rgba16(RGBA32(255, 255, 255, 255)) == 0xFFFF);
    CHECK(sky_pack_rgba16(RGBA32(0, 0, 0, 0)) == 0x0000);

    uint16_t src[4] = {0x0000, 0x1234, 0xF801, 0x07C1}, dst[4];
    sky_tint_palette(src, dst, 4, one, sky, 0, SKY_PANO_HAZE_INDEX);
    CHECK(dst[0] == src[0] && dst[2] == src[2] && dst[3] == src[3]);
    CHECK(dst[SKY_PANO_HAZE_INDEX] == (sky_pack_rgba16(sky) | 1));
    sky_tint_palette(src, dst, 4, one, sky, 0, -1);
    CHECK(dst[1] == src[1]);
}

// The gradient's rectangles: they cover the screen from the top to the stop
// row without gaps, neighbours differ in the 16-bit framebuffer, the ends are
// the first and last bands
static int check_runs(const SkyRun *r, int n, int stop_y) {
    int bad = 0;
    if (n < 1 || n > 240 / SKY_STRIP_H) return 1;
    if (r[0].y0 != 0 || r[n - 1].y1 != stop_y) bad++;
    for (int i = 0; i < n; i++) {
        if (r[i].y0 >= r[i].y1) bad++;
        if (i > 0 && (r[i].y0 != r[i - 1].y1 || sky_pack_rgba16(r[i].c) == sky_pack_rgba16(r[i - 1].c))) bad++;
    }
    return bad;
}

static void test_gradient_runs(void) {
    // Clear Day (atmosphere.c): Bench = Sky counts 28 rectangles
    const color_t day[4] = {
        RGBA32(0x30, 0x50, 0xC0, 0xFF), RGBA32(0x50, 0x80, 0xD0, 0xFF),
        RGBA32(0x90, 0xB0, 0xE0, 0xFF), RGBA32(0xC0, 0xD8, 0xE8, 0xFF),
    };
    SkyRun r[240 / SKY_STRIP_H];
    int n = sky_gradient_runs(day, 4, 240, 240, r);
    CHECK(n == 28);
    CHECK(check_runs(r, n, 240) == 0);
    CHECK(sky_pack_rgba16(r[0].c) == sky_pack_rgba16(day[0]));
    CHECK(sky_pack_rgba16(r[n - 1].c) == sky_pack_rgba16(day[3]));   // the last strip is the last band

    // Stopped at the band's bottom row, mid-strip; above the screen: nothing
    int bad = 0;
    for (int stop = 1; stop <= 240; stop++) {
        int m = sky_gradient_runs(day, 4, 240, stop, r);
        bad += check_runs(r, m, stop);
    }
    CHECK(bad == 0);
    CHECK(sky_gradient_runs(day, 4, 240, 0, r) == 0);

    // A flat gradient is one rectangle; colours within 8 of each other are too
    const color_t flat[2] = {RGBA32(0x40, 0x40, 0x40, 0xFF), RGBA32(0x47, 0x47, 0x47, 0xFF)};
    CHECK(sky_gradient_runs(flat, 2, 240, 240, r) == 1);
    CHECK(r[0].y0 == 0 && r[0].y1 == 240);
    // A steep gradient: a run per 5-bit step, about one every other strip
    const color_t steep[2] = {RGBA32(0x00, 0x00, 0x00, 0xFF), RGBA32(0xFF, 0x00, 0xFF, 0xFF)};
    n = sky_gradient_runs(steep, 2, 240, 240, r);
    CHECK(n >= 30 && check_runs(r, n, 240) == 0);
}

// The grade table: Off draws nothing, every other preset something; Auto
// takes the atmosphere's grade
static void test_grade_table(void) {
    CHECK(grade_def(GRADE_OFF)->tint.a == 0);
    for (int g = GRADE_OFF + 1; g < GRADE_COUNT; g++) {
        CHECK(grade_def(g)->name != NULL && grade_def(g)->tint.a > 0);
    }
    CHECK(grade_def(-3) == grade_def(GRADE_OFF));
    CHECK(grade_def(GRADE_COUNT) == grade_def(GRADE_OFF));
    CHECK(grade_resolve(GRADE_AUTO, GRADE_DUSK) == GRADE_DUSK);
    CHECK(grade_resolve(GRADE_AUTO, -1) == GRADE_OFF);
    CHECK(grade_resolve(GRADE_WARM, GRADE_NIGHT) == GRADE_WARM);
    CHECK(grade_resolve(GRADE_OFF, GRADE_NIGHT) == GRADE_OFF);
    CHECK(grade_resolve(42, GRADE_NIGHT) == GRADE_OFF);

    grade_set(GRADE_NIGHT);
    CHECK(grade_active() && grade_color().a == grade_def(GRADE_NIGHT)->tint.a);
    grade_set_color(RGBA32(0, 0, 0, 128));               // the scene fade at 50 %
    CHECK(grade_active() && grade_color().a == 128);
    grade_set(GRADE_OFF);
    CHECK(!grade_active());
    grade_set_deferred(true);
    CHECK(grade_deferred());
    grade_set_deferred(false);
    CHECK(!grade_deferred());
}

void run_sky_tests(void) {
    RUN_TEST(test_view_from_dir);
    RUN_TEST(test_piece_width);
    RUN_TEST(test_plan_covers_screen);
    RUN_TEST(test_plan_edges);
    RUN_TEST(test_plan_every_row_count);
    RUN_TEST(test_plan_piece_counts);
    RUN_TEST(test_fold);
    RUN_TEST(test_scroll_and_wrap);
    RUN_TEST(test_plan_vertical);
    RUN_TEST(test_haze);
    RUN_TEST(test_haze_range);
    RUN_TEST(test_light_mul);
    RUN_TEST(test_tint);
    RUN_TEST(test_gradient_runs);
    RUN_TEST(test_grade_table);
}

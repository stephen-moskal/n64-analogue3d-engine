#include "sky_band.h"
#include "../debug/engine_debug.h"
#include <math.h>

#define SKY_TWO_PI      6.28318530718f
// Steeper than this the horizon is far off screen anyway; keeps the
// arithmetic in int range when the camera looks straight up or down
#define SKY_MAX_TAN     8.0f

void sky_view_from_dir(float dx, float dy, float dz, float fov_y, int screen_w, int screen_h, SkyView *out) {
    float flat = sqrtf(dx * dx + dz * dz);
    out->yaw = atan2f(dx, -dz);
    float t = flat > 1e-6f ? dy / flat : (dy < 0.0f ? -SKY_MAX_TAN : SKY_MAX_TAN);
    if (t > SKY_MAX_TAN) t = SKY_MAX_TAN;
    if (t < -SKY_MAX_TAN) t = -SKY_MAX_TAN;
    out->pitch_tan = t;
    out->focal = (0.5f * (float)screen_h) / tanf(0.5f * fov_y);
    out->screen_w = screen_w;
    out->screen_h = screen_h;
}

// Texels in one TMEM line (8 bytes)
static int line_texels(const SkyImageInfo *img) {
    return SKY_TMEM_LINE * 8 / img->bpp;
}

int sky_piece_width(const SkyImageInfo *img, int rows) {
    if (rows <= 0) return 0;
    int tmem = img->palette ? SKY_TMEM_BYTES / 2 : SKY_TMEM_BYTES;
    int lines = (tmem / rows) / SKY_TMEM_LINE;       // TMEM lines per row
    // A few rows would fit pieces wider than the tile can address and pitches
    // the 9-bit field would wrap (RGBA16, one row: 4096 bytes)
    int max_lines = SKY_TILE_MAX_TEXELS / line_texels(img);
    if (max_lines > SKY_TILE_MAX_LINES) max_lines = SKY_TILE_MAX_LINES;
    if (lines > max_lines) lines = max_lines;
    return lines * line_texels(img);
}

int sky_band_plan(const SkyImageInfo *img, const SkyView *v, SkyBandPlan *out) {
    out->count = 0;
    out->copy = false;
    const int s = img->scale > 0 ? img->scale : 1;

    // Vertical: the horizon is where a level direction projects; the image's
    // bottom `below` rows hang under it
    float horizon = 0.5f * (float)v->screen_h + v->focal * v->pitch_tan;
    int y_bottom = (int)floorf(horizon + 0.5f) + img->below * s;
    int y_top = y_bottom - img->height * s;
    out->ground_y = y_bottom < 0 ? 0 : (y_bottom > v->screen_h ? v->screen_h : y_bottom);
    int vis_top = y_top > 0 ? y_top : 0;
    int vis_bot = y_bottom < v->screen_h ? y_bottom : v->screen_h;
    if (vis_top >= vis_bot) return 0;
    out->t0 = (vis_top - y_top) / s;
    out->t1 = (vis_bot - y_top + s - 1) / s;
    out->y = y_top + out->t0 * s;
    out->copy = s == 1 && out->t1 - out->t0 >= 2;      // (sky_band.h: one row is not)

    int pw = sky_piece_width(img, out->t1 - out->t0);
    out->piece = pw;
    if (pw <= 0) return 0;

    // Horizontal: the image wraps every width*scale screen pixels (360
    // degrees); the screen's centre column follows the yaw
    const int period = img->width * s;
    float left = v->yaw * ((float)period / SKY_TWO_PI) - 0.5f * (float)v->screen_w;
    left = fmodf(left, (float)period);
    if (left < 0.0f) left += (float)period;
    int left_px = (int)floorf(left);
    if (left_px >= period) left_px -= period;         // fmodf rounding at the top end
    int u = left_px / s;
    int sub = left_px - u * s;                        // screen pixels of texel u left of x = 0
    int remaining = (v->screen_w + sub + s - 1) / s;  // texels that touch the screen
    int x = -sub;
    const int line = line_texels(img);
    const int fold = img->fold > 0 ? img->fold : img->width;

    // Pieces end at multiples of the piece width within a stored column, at
    // the column's end and at the seam, so every load fits TMEM whatever the
    // scroll; each loads only the TMEM lines it shows
    while (remaining > 0 && out->count < SKY_MAX_SPANS) {
        int col = u / fold * fold;
        int col_end = col + fold < img->width ? col + fold : img->width;
        int end = col + ((u - col) / pw + 1) * pw;
        if (end > col_end) end = col_end;
        int take = end - u;
        if (take > remaining) take = remaining;
        SkySpan *sp = &out->span[out->count++];
        sp->ds0 = (int16_t)u;
        sp->ds1 = (int16_t)(u + take);
        sp->ls0 = (int16_t)(u / line * line);
        int ls1 = (u + take + line - 1) / line * line;
        sp->ls1 = (int16_t)(ls1 < img->width ? ls1 : img->width);
        sp->x = (int16_t)x;
        x += take * s;
        remaining -= take;
        u += take;
        if (u >= img->width) u = 0;
    }
    return out->count;
}

int sky_fold_column(const SkyImageInfo *img, int u, int *x) {
    const int fold = img->fold > 0 ? img->fold : img->width;
    int k = u / fold;
    *x = u - k * fold;
    return k;
}

void sky_piece_load(const SkyImageInfo *img, const SkyBandPlan *p, const SkySpan *sp, SkyLoad *out) {
    const int div = img->bpp == 4 ? 2 : 1;           // image texels per load texel
    int sx;
    int k = sky_fold_column(img, sp->ls0, &sx);
    out->s0 = sx / div;
    out->s1 = (sx + sp->ls1 - sp->ls0) / div;
    out->t0 = p->t0 + k * img->height;
    out->t1 = p->t1 + k * img->height;
}

int sky_plan_pitch(const SkyImageInfo *img, const SkyBandPlan *p) {
    return p->piece * img->bpp / 8;
}

void sky_piece_rect(const SkyImageInfo *img, const SkyBandPlan *p, const SkySpan *sp, SkyRect *out) {
    const int s = img->scale > 0 ? img->scale : 1;
    const int rows = p->t1 - p->t0;
    const int w = sp->ds1 - sp->ds0;
    out->tile_s1 = sp->ls1 - sp->ls0;                // TMEM holds the piece from its first line
    out->tile_t1 = rows;
    out->s0 = sp->ds0 - sp->ls0;
    out->s1 = out->s0 + w;
    out->t0 = 0;
    out->t1 = rows;
    out->x0 = sp->x;
    out->y0 = p->y;
    out->x1 = sp->x + w * s;
    out->y1 = p->y + rows * s;
}

int sky_gradient_runs(const color_t *bands, int band_count, int screen_h, int stop_y, SkyRun *out) {
    const int num_strips = screen_h / SKY_STRIP_H;
    const int stops = band_count;
    int n = 0;
    for (int s = 0; s < num_strips; s++) {
        int y0 = s * SKY_STRIP_H;
        int y1 = (s == num_strips - 1) ? screen_h : y0 + SKY_STRIP_H;
        if (y0 >= stop_y) break;
        if (y1 > stop_y) y1 = stop_y;

        color_t c = bands[0];
        if (stops >= 2) {
            // Normalized position [0, 1] across screen height, mapped to a
            // gradient stop pair and the fractional position between them
            float t = (float)s / (float)(num_strips - 1);
            float seg = t * (stops - 1);
            int idx = (int)seg;
            if (idx >= stops - 1) idx = stops - 2;
            float frac = seg - (float)idx;
            float inv = 1.0f - frac;
            color_t c0 = bands[idx];
            color_t c1 = bands[idx + 1];
            c = RGBA32((uint8_t)(c0.r * inv + c1.r * frac),
                       (uint8_t)(c0.g * inv + c1.g * frac),
                       (uint8_t)(c0.b * inv + c1.b * frac),
                       0xFF);
        }
        if (n > 0 && sky_pack_rgba16(c) == sky_pack_rgba16(out[n - 1].c)) {
            out[n - 1].y1 = (int16_t)y1;
            continue;
        }
        out[n++] = (SkyRun){ .y0 = (int16_t)y0, .y1 = (int16_t)y1, .c = c };
    }
    return n;
}

static float haze_clear_far  = SKY_HAZE_CLEAR_FAR_DEFAULT;
static float haze_hidden_far = SKY_HAZE_HIDDEN_FAR_DEFAULT;

bool sky_haze_set_range(float clear_far, float hidden_far) {
    // Also false for NaN: sky_haze() divides by the difference
    if (!(clear_far > hidden_far && hidden_far >= 0.0f)) {
        ENGINE_LOG("sky_haze_set_range(%.1f, %.1f): needs clear_far > hidden_far >= 0; the range stays "
                   "%.1f..%.1f\n", clear_far, hidden_far, haze_clear_far, haze_hidden_far);
        return false;
    }
    haze_clear_far = clear_far;
    haze_hidden_far = hidden_far;
    return true;
}

void sky_haze_get_range(float *clear_far, float *hidden_far) {
    if (clear_far) *clear_far = haze_clear_far;
    if (hidden_far) *hidden_far = haze_hidden_far;
}

int sky_haze(bool fog_on, float fog_far) {
    if (!fog_on) return 0;
    float t = (haze_clear_far - fog_far) / (haze_clear_far - haze_hidden_far);
    if (t <= 0.0f) return 0;
    if (t >= 1.0f) return 255;
    return (int)(t * 255.0f + 0.5f);
}

void sky_light_mul(const float sun_color[3], float sun_intensity, const float ambient[3], float out[3]) {
    // Clear Day's light (atmosphere.c): the image's own colours under it
    static const float ref_sun[3] = {0.85f, 0.80f, 0.70f};
    static const float ref_amb[3] = {0.20f, 0.20f, 0.25f};
    for (int i = 0; i < 3; i++) {
        float m = (ambient[i] + sun_color[i] * sun_intensity) / (ref_amb[i] + ref_sun[i]);
        out[i] = m < 0.0f ? 0.0f : (m > 1.0f ? 1.0f : m);
    }
}

uint16_t sky_pack_rgba16(color_t c) {
    return (uint16_t)(((c.r >> 3) << 11) | ((c.g >> 3) << 6) | ((c.b >> 3) << 1) | (c.a >> 7));
}

uint16_t sky_tint_rgba16(uint16_t c, const float mul[3], color_t toward, int haze) {
    // 5 bits to 8 the way the RDP expands them (top bits repeated)
    int ch[3] = {(c >> 11) & 31, (c >> 6) & 31, (c >> 1) & 31};
    const int to[3] = {toward.r, toward.g, toward.b};
    if (haze < 0) haze = 0;
    if (haze > 255) haze = 255;
    for (int i = 0; i < 3; i++) {
        float lit = (float)((ch[i] << 3) | (ch[i] >> 2)) * mul[i];
        float v = lit + (float)(to[i] - lit) * ((float)haze / 255.0f);
        int q = (int)(v + 0.5f);
        ch[i] = (q < 0 ? 0 : (q > 255 ? 255 : q)) >> 3;
    }
    return (uint16_t)((ch[0] << 11) | (ch[1] << 6) | (ch[2] << 1) | (c & 1));
}

void sky_tint_palette(const uint16_t *src, uint16_t *dst, int n, const float mul[3],
                      color_t horizon, int haze, int haze_index) {
    for (int i = 0; i < n; i++) {
        if (i == haze_index)
            dst[i] = (uint16_t)(sky_pack_rgba16(horizon) | 1);
        else
            dst[i] = sky_tint_rgba16(src[i], mul, horizon, haze);
    }
}

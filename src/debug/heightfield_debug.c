// Seeing a height field (heightfield_debug.h; docs/TERRAIN.md "Seeing the
// field"): lines over the frame in the post-draw, and a HUD line. Cold code.

#include "heightfield_debug.h"
#include "engine_debug.h"
#include "../engine/engine_config.h"
#include <stdio.h>

int heightfield_debug_describe(const HeightField *hf, float x, float z, char *buf, int size) {
    HeightFieldSample s;
    if (heightfield_sample(hf, x, z, &s)) {
        float cx = x, cz = z;                       // an EDGE_CLAMP field answers far outside too
        heightfield_clamp_point(hf, &cx, &cz);
        const int i = (int)((cx - hf->origin_x) * hf->inv_spacing), j = (int)((cz - hf->origin_z) * hf->inv_spacing);
        return snprintf(buf, size, "ground %.1f slope %.2f cell %d,%d", (double)s.height, (double)s.slope, i, j);
    }
    const char *why = heightfield_is_empty(hf) ? "no field"
                    : heightfield_where(hf, x, z) == HEIGHTFIELD_HOLE_CELL ? "over a hole" : "off the field";
    return snprintf(buf, size, "%s", why);
}

#if ENGINE_DEBUG

#define LINE_HALF_WIDTH 0.5f    // pixels each side of a line

typedef struct {
    const Camera *cam;
    int lines;
} Pen;

// A world point on screen; false behind the near plane or past the guard band
static bool project(const Camera *cam, vec3_t p, float out[2]) {
    vec4_t c;
    mat4_mul_vec3(&c, &cam->vp, &p);
    if (c.w < cam->near_plane) return false;
    const float inv = 1.0f / c.w;
    out[0] = (c.x * inv * 0.5f + 0.5f) * (float)ENGINE_SCREEN_W;
    out[1] = (1.0f - (c.y * inv * 0.5f + 0.5f)) * (float)ENGINE_SCREEN_H;
    return out[0] > ENGINE_GUARD_X_MIN && out[0] < ENGINE_GUARD_X_MAX && out[1] > ENGINE_GUARD_Y_MIN &&
           out[1] < ENGINE_GUARD_Y_MAX;
}

// A line as a thin quad: two triangles in the mode set by the caller
static void line(Pen *pen, vec3_t a, vec3_t b) {
    float sa[2], sb[2];
    if (!project(pen->cam, a, sa) || !project(pen->cam, b, sb)) return;
    float dx = sb[0] - sa[0], dy = sb[1] - sa[1];
    const float len = sqrtf(dx * dx + dy * dy);
    if (len < 0.5f) return;
    const float nx = -dy / len * LINE_HALF_WIDTH, ny = dx / len * LINE_HALF_WIDTH;
    float v0[2] = {sa[0] + nx, sa[1] + ny}, v1[2] = {sa[0] - nx, sa[1] - ny};
    float v2[2] = {sb[0] + nx, sb[1] + ny}, v3[2] = {sb[0] - nx, sb[1] - ny};
    rdpq_triangle(&TRIFMT_FILL, v0, v1, v2);
    rdpq_triangle(&TRIFMT_FILL, v1, v3, v2);
    pen->lines++;
}

static vec3_t sample_point(const HeightField *hf, int i, int j, bool *ok) {
    const int16_t s = hf->samples[j * hf->cols + i];
    *ok = s != HEIGHTFIELD_HOLE;
    return (vec3_t){hf->origin_x + (float)i * hf->spacing, hf->height_base + hf->height_scale * (float)s,
                    hf->origin_z + (float)j * hf->spacing};
}

// The grid's edges around (ci, cj); steep: only those steeper than the limit, else only the others
static void grid_edges(Pen *pen, const HeightField *hf, int i0, int i1, int j0, int j1, float max_slope, bool steep) {
    for (int j = j0; j <= j1; j++) {
        for (int i = i0; i <= i1; i++) {
            bool ok, ok2;
            const vec3_t p = sample_point(hf, i, j, &ok);
            if (!ok) continue;
            for (int k = 0; k < 2; k++) {
                const int ni = i + (k == 0), nj = j + (k == 1);
                if (ni > i1 || nj > j1) continue;
                const vec3_t q = sample_point(hf, ni, nj, &ok2);
                if (!ok2) continue;
                const bool is_steep = max_slope > 0.0f && fabsf(q.y - p.y) > max_slope * hf->spacing;
                if (is_steep == steep) line(pen, p, q);
            }
        }
    }
}

int heightfield_debug_draw(const HeightField *hf, const Camera *cam, float x, float z,
                           const HeightFieldDebugOpts *opts) {
    if (heightfield_is_empty(hf) || !cam || !opts) return 0;
    Pen pen = {.cam = cam, .lines = 0};
    // The window of samples around the point, on the field
    float cx = x, cz = z;
    heightfield_clamp_point(hf, &cx, &cz);
    int n = opts->cells > 0 ? opts->cells : 1;
    if (n > HEIGHTFIELD_DEBUG_MAX_CELLS) {
        static bool logged;
        if (!logged) {
            logged = true;
            ENGINE_LOG("heightfield_debug_draw: cells = %d, more than HEIGHTFIELD_DEBUG_MAX_CELLS (%d): drawn as %d "
                       "(logged once)\n", n, HEIGHTFIELD_DEBUG_MAX_CELLS, HEIGHTFIELD_DEBUG_MAX_CELLS);
        }
        n = HEIGHTFIELD_DEBUG_MAX_CELLS;
    }
    const int ci = (int)((cx - hf->origin_x) * hf->inv_spacing), cj = (int)((cz - hf->origin_z) * hf->inv_spacing);
    const int i0 = ci - n < 0 ? 0 : ci - n, i1 = ci + n > hf->cols - 1 ? hf->cols - 1 : ci + n;
    const int j0 = cj - n < 0 ? 0 : cj - n, j1 = cj + n > hf->rows - 1 ? hf->rows - 1 : cj + n;

    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
    rdpq_set_prim_color(RGBA32(0x40, 0xE0, 0x60, 0xFF));
    grid_edges(&pen, hf, i0, i1, j0, j1, opts->max_slope, false);
    if (opts->max_slope > 0.0f) {
        rdpq_set_prim_color(RGBA32(0xFF, 0x40, 0x30, 0xFF));
        grid_edges(&pen, hf, i0, i1, j0, j1, opts->max_slope, true);
    }
    if (opts->normals) {
        rdpq_set_prim_color(RGBA32(0xFF, 0xFF, 0xFF, 0xFF));
        for (int j = j0; j <= j1; j++) {
            for (int i = i0; i <= i1; i++) {
                bool ok;
                const vec3_t p = sample_point(hf, i, j, &ok);
                HeightFieldSample s;
                if (!ok || !heightfield_sample(hf, p.x, p.z, &s)) continue;
                const vec3_t tip = {p.x + s.normal.x * opts->normal_length, p.y + s.normal.y * opts->normal_length,
                                    p.z + s.normal.z * opts->normal_length};
                line(&pen, p, tip);
            }
        }
    }
    if (opts->solids && (hf->post_count || hf->box_count)) {
        // What stands within the window: a post as its axis and a cross on
        // top, a box as its twelve edges
        rdpq_set_prim_color(RGBA32(0xFF, 0xD0, 0x30, 0xFF));
        const float wx0 = hf->origin_x + (float)i0 * hf->spacing, wx1 = hf->origin_x + (float)i1 * hf->spacing;
        const float wz0 = hf->origin_z + (float)j0 * hf->spacing, wz1 = hf->origin_z + (float)j1 * hf->spacing;
        for (int k = 0; k < hf->post_count; k++) {
            const HeightFieldPost *p = &hf->posts[k];
            if (p->x < wx0 || p->x > wx1 || p->z < wz0 || p->z > wz1) continue;
            line(&pen, (vec3_t){p->x, p->y0, p->z}, (vec3_t){p->x, p->y1, p->z});
            line(&pen, (vec3_t){p->x - p->radius, p->y1, p->z}, (vec3_t){p->x + p->radius, p->y1, p->z});
            line(&pen, (vec3_t){p->x, p->y1, p->z - p->radius}, (vec3_t){p->x, p->y1, p->z + p->radius});
        }
        for (int k = 0; k < hf->box_count; k++) {
            const ColliderAABB *b = &hf->boxes[k];
            if (b->max.x < wx0 || b->min.x > wx1 || b->max.z < wz0 || b->min.z > wz1) continue;
            const float xs[2] = {b->min.x, b->max.x}, ys[2] = {b->min.y, b->max.y}, zs[2] = {b->min.z, b->max.z};
            for (int e = 0; e < 4; e++) {
                const int a = e & 1, c = e >> 1;
                line(&pen, (vec3_t){xs[0], ys[a], zs[c]}, (vec3_t){xs[1], ys[a], zs[c]});
                line(&pen, (vec3_t){xs[a], ys[0], zs[c]}, (vec3_t){xs[a], ys[1], zs[c]});
                line(&pen, (vec3_t){xs[a], ys[c], zs[0]}, (vec3_t){xs[a], ys[c], zs[1]});
            }
        }
    }
    return pen.lines;
}

#else

int heightfield_debug_draw(const HeightField *hf, const Camera *cam, float x, float z,
                           const HeightFieldDebugOpts *opts) {
    (void)hf;
    (void)cam;
    (void)x;
    (void)z;
    (void)opts;
    return 0;
}

#endif

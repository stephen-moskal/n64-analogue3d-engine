// Light probes on screen (light_probe_view.h): a tuning view, cold code.

#include "light_probe_view.h"
#include "../engine/engine_config.h"
#include <libdragon.h>

// A colour 0..1 per channel (above 1: full) as an opaque RGBA32
static color_t to_color(float r, float g, float b) {
    const float in[3] = {r, g, b};
    uint8_t out[3];
    for (int c = 0; c < 3; c++) {
        const float v = in[c] * 255.0f;
        out[c] = (uint8_t)(v > 0.0f ? (v < 255.0f ? v + 0.5f : 255.0f) : 0.0f);
    }
    return RGBA32(out[0], out[1], out[2], 0xFF);
}

// A world point on screen; false behind the camera or off the screen
static bool project(const Camera *cam, const vec3_t *p, int *x, int *y) {
    vec4_t c;
    mat4_mul_vec3(&c, &cam->vp, p);
    if (!(c.w > cam->near_plane)) return false;
    const float sx = (c.x / c.w * 0.5f + 0.5f) * (float)ENGINE_SCREEN_W;
    const float sy = (0.5f - c.y / c.w * 0.5f) * (float)ENGINE_SCREEN_H;
    if (!(sx >= 0.0f && sx < (float)ENGINE_SCREEN_W && sy >= 0.0f && sy < (float)ENGINE_SCREEN_H)) return false;
    *x = (int)sx;
    *y = (int)sy;
    return true;
}

static void square(color_t c, int x0, int y0, int w, int h) {
    rdpq_set_prim_color(c);
    rdpq_fill_rectangle(x0, y0, x0 + w, y0 + h);
}

int light_probe_view_draw(const LightProbeSet *set, const Camera *cam, int stride) {
    if (set->kind == LIGHT_PROBE_EMPTY || !set->records) return 0;
    if (stride < 1) stride = 1;
    float reach = LIGHT_PROBE_VIEW_POINT_REACH;
    if (set->kind == LIGHT_PROBE_GRID) {
        reach = 0.0f;
        for (int a = 0; a < 3; a++) {
            if (set->count[a] > 1 && (reach == 0.0f || set->cell[a] < reach)) reach = set->cell[a];
        }
        reach *= LIGHT_PROBE_VIEW_KEY_REACH;
    }
    // Standard mode and the flat combiner: rectangles at any pixel (fill mode
    // on a 16-bit surface works in 4-pixel columns)
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
    const int s = LIGHT_PROBE_VIEW_SIZE, half = s / 2;
    int drawn = 0;
    for (int i = 0; i < set->probes; i++) {
        if (set->kind == LIGHT_PROBE_GRID) {
            const int nx = set->count[0], ny = set->count[1];
            if ((i % nx) % stride || ((i / nx) % ny) % stride || (i / (nx * ny)) % stride) continue;
        } else if (i % stride) {
            continue;
        }
        LightProbeSample p;
        vec3_t at;
        int x, y;
        if (!light_probe_get(set, i, &p, &at) || !project(cam, &at, &x, &y)) continue;
        square(to_color(p.ambient[0], p.ambient[1], p.ambient[2]), x - half, y - half, half, s);
        square(to_color(p.ambient[0] + p.color[0], p.ambient[1] + p.color[1], p.ambient[2] + p.color[2]),
               x, y - half, s - half, s);
        const vec3_t tip = {at.x + p.direction[0] * reach, at.y + p.direction[1] * reach, at.z + p.direction[2] * reach};
        int kx, ky;
        if (p.color[0] + p.color[1] + p.color[2] > 0.0f && project(cam, &tip, &kx, &ky))
            square(to_color(p.color[0], p.color[1], p.color[2]), kx - 1, ky - 1, 2, 2);
        drawn++;
    }
    return drawn;
}

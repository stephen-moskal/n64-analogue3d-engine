#include "lighting.h"
#include "floor.h"              // FLOOR_Y: the default shadow plane
#include "../engine/hot.h"
#include <math.h>
#include <string.h>

static ENGINE_HOT float dot3(const float *a, const float *b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static ENGINE_HOT float clamp(float x, float min, float max) {
    if (x < min) return min;
    if (x > max) return max;
    return x;
}

// Fast integer power via binary exponentiation.
// For shininess=32, only 5 multiplications (vs powf using log/exp).
static ENGINE_HOT float fast_pow_int(float base, int exp) {
    float result = 1.0f;
    while (exp > 0) {
        if (exp & 1) result *= base;
        base *= base;
        exp >>= 1;
    }
    return result;
}

void lighting_init(LightConfig *config) {
    memset(config, 0, sizeof(LightConfig));

    // Ambient light (low intensity, slightly blue)
    config->ambient[0] = 0.15f;
    config->ambient[1] = 0.15f;
    config->ambient[2] = 0.20f;

    // Directional light color (warm white)
    config->sun_color[0] = 0.85f;
    config->sun_color[1] = 0.80f;
    config->sun_color[2] = 0.70f;
    config->sun_intensity = 1.0f;

    // Light direction (normalized, from upper-right-front)
    float len = sqrtf(1.0f + 1.0f + 1.0f);
    config->direction[0] = 1.0f / len;
    config->direction[1] = 1.0f / len;
    config->direction[2] = 1.0f / len;

    // Specular
    config->specular_intensity = 0.5f;
    config->shininess = 8;

    // Point lights off by default
    config->point_light_count = 0;

    // Shadows off by default; when on, lifted above the plane (the decal
    // mode is a scene's choice: floor_shadow_decal()). Copied from .rodata:
    // float literals here would join lighting.o's pinned constant block
    // (engine/hot_data.ld, D37)
    static const ShadowConfig shadow_defaults = {
        .mode = SHADOW_OFF, .darkness = 0.6f, .floor_y = FLOOR_Y, .blob_radius = SHADOW_BLOB_RADIUS_DEFAULT,
        .depth_mode = SHADOW_DEPTH_OFFSET, .offset = SHADOW_OFFSET_DEFAULT, .depth_bias = SHADOW_DEPTH_BIAS_DEFAULT,
    };
    config->shadow = shadow_defaults;
}

ENGINE_HOT color_t lighting_calculate(const LightConfig *config, float normal[3],
                                      float view_dir[3], const float *world_pos) {
    // Ambient component
    float r = config->ambient[0];
    float g = config->ambient[1];
    float b = config->ambient[2];

    // Directional (sun) diffuse component
    float ndotl = dot3(normal, config->direction);
    if (ndotl > 0) {
        float di = config->sun_intensity;
        r += config->sun_color[0] * ndotl * di;
        g += config->sun_color[1] * ndotl * di;
        b += config->sun_color[2] * ndotl * di;
    }

    // Directional specular component (Blinn-Phong): the half vector between
    // the direction to the sun and the direction to the viewer. view_dir is
    // Camera.view_dir, from the camera to its target, so the viewer is at
    // -view_dir (D45: the sum was taken with +view_dir until 2026-12-03, which
    // put the highlights on faces turned away from the camera)
    float half_vec[3] = {
        config->direction[0] - view_dir[0],
        config->direction[1] - view_dir[1],
        config->direction[2] - view_dir[2]
    };
    float half_len = sqrtf(half_vec[0] * half_vec[0] +
                           half_vec[1] * half_vec[1] +
                           half_vec[2] * half_vec[2]);
    if (half_len > 0.001f) {
        half_vec[0] /= half_len;
        half_vec[1] /= half_len;
        half_vec[2] /= half_len;

        float ndoth = dot3(normal, half_vec);
        if (ndoth > 0) {
            float spec = fast_pow_int(ndoth, config->shininess);
            r += config->specular_intensity * spec;
            g += config->specular_intensity * spec;
            b += config->specular_intensity * spec;
        }
    }

    // Point light contributions (only when world_pos is provided)
    if (world_pos && config->point_light_count > 0) {
        for (int i = 0; i < config->point_light_count; i++) {
            const PointLight *pl = &config->point_lights[i];
            if (!pl->active) continue;

            // Direction from surface to light
            float lx = pl->position.x - world_pos[0];
            float ly = pl->position.y - world_pos[1];
            float lz = pl->position.z - world_pos[2];

            // Squared distance — early out before sqrtf
            float dist_sq = lx * lx + ly * ly + lz * lz;
            float radius_sq = pl->radius * pl->radius;
            if (dist_sq >= radius_sq) continue;

            // Distance and normalize
            float dist = sqrtf(dist_sq);
            if (dist < 0.001f) continue;
            float inv_dist = 1.0f / dist;
            lx *= inv_dist;
            ly *= inv_dist;
            lz *= inv_dist;

            // Smooth quadratic falloff: (1 - (d/r)^2)^2
            float t = dist / pl->radius;
            float atten = (1.0f - t * t);
            atten *= atten;
            atten *= pl->intensity;

            // Diffuse contribution (no specular for point lights — CPU budget)
            float pl_dir[3] = {lx, ly, lz};
            float pl_ndotl = dot3(normal, pl_dir);
            if (pl_ndotl > 0) {
                r += pl->color[0] * pl_ndotl * atten;
                g += pl->color[1] * pl_ndotl * atten;
                b += pl->color[2] * pl_ndotl * atten;
            }
        }
    }

    // Convert to 8-bit color
    uint8_t ir = (uint8_t)(clamp(r, 0.0f, 1.0f) * 255.0f);
    uint8_t ig = (uint8_t)(clamp(g, 0.0f, 1.0f) * 255.0f);
    uint8_t ib = (uint8_t)(clamp(b, 0.0f, 1.0f) * 255.0f);

    return RGBA32(ir, ig, ib, 255);
}

// v into the lighting space, times k: x^T v for the object space (x the
// normal matrix), v itself for world space (x NULL)
static __attribute__((noinline)) void to_space(float out[3], const float (*x)[3], const float v[3],
                                               float k) {
    for (int c = 0; c < 3; c++) out[c] = (x ? dot3(x[c], v) : v[c]) * k;
}

// Not ENGINE_HOT: it runs once per smooth draw, and the mesh phase's share of
// the hot block (engine/hot_text.ld) has no room for it beside the per-vertex
// loop it sets up
void lighting_vertex_setup(LightVertex *lv, bool allow_object) {
    const LightConfig *cfg = lv->cfg;
    const float (*m)[4] = lv->model->m;

    // Object space when the 3x3 part M is s * R: equal column lengths s, and
    // det M = s^3 (equal lengths bound it by s^3, reached only by orthogonal
    // columns; a mirror makes it negative). Then cof = s^2 R, so directions
    // map by R^T = cof^T / s^2 and points by M^-1 = cof^T / det.
    float s2 = dot3(m[0], m[0]);
    float det = dot3(m[0], lv->cof[0]);
    float tol = s2 * 1e-4f;
    bool object = allow_object && s2 > 0.0f && fabsf(dot3(m[1], m[1]) - s2) <= tol &&
                  fabsf(dot3(m[2], m[2]) - s2) <= tol && det >= s2 * sqrtf(s2) * (1.0f - 1e-5f);
    const float (*x)[3] = object ? lv->cof : NULL;
    float k_dir = object ? 1.0f / s2 : 1.0f;
    float k_pos = object ? 1.0f / det : 1.0f;
    lv->space = object ? LIGHT_SPACE_OBJECT : LIGHT_SPACE_WORLD;

    to_space(lv->sun, x, cfg->direction, k_dir);
    assertf(cfg->shininess > 0 && (cfg->shininess & (cfg->shininess - 1)) == 0,
            "lighting: shininess %d is not a power of two (smooth materials light it as %d)",
            cfg->shininess, 1 << lighting_spec_squarings(cfg->shininess));
    lv->spec_squarings = (uint8_t)lighting_spec_squarings(cfg->shininess);
    // The half vector as lighting_calculate() makes it: sun direction minus
    // the camera's view direction (none when the camera looks straight at the sun)
    float h[3];
    for (int c = 0; c < 3; c++) h[c] = cfg->direction[c] - lv->view_dir[c];
    float h_len = sqrtf(dot3(h, h));
    to_space(lv->half, x, h, h_len > 0.001f ? k_dir / h_len : 0.0f);

    int n = 0;
    for (int i = 0; i < cfg->point_light_count && i < MAX_POINT_LIGHTS; i++) {
        const PointLight *pl = &cfg->point_lights[i];
        const float pos[3] = {pl->position.x, pl->position.y, pl->position.z};
        const float center[3] = {lv->center.x, lv->center.y, lv->center.z};
        float p[3], d[3];
        for (int c = 0; c < 3; c++) {
            d[c] = pos[c] - center[c];
            p[c] = object ? pos[c] - m[3][c] : pos[c];
        }
        float reach = pl->radius + lv->radius;
        if (!pl->active || !(pl->radius > 0.0f) || dot3(d, d) >= reach * reach) continue;
        to_space(lv->point_pos[n], x, p, k_pos);
        lv->point_inv_r2[n] = (object ? s2 : 1.0f) / (pl->radius * pl->radius);
        lv->point_index[n++] = (uint8_t)i;
    }
    lv->point_count = (uint8_t)n;
}

// Height fields: the queries, the rays and the collider kind (heightfield.h;
// docs/TERRAIN.md). Pure arithmetic: host-tested in tests/host/test_heightfield.c.
// Loading the file is heightfield_load.c.
//
// The surface over a cell is the bilinear patch of its four samples. In the
// cell's own coordinates u, v (0..1 along x and z):
//   H(u, v) = h00 + b u + c v + d u v,  b = h10 - h00, c = h01 - h00, d = h00 - h10 - h01 + h11
// Along a ray, u and v are linear in t, so the ray's height above the patch
// is a quadratic in t: solved per cell, it gives the exact hit on the same
// surface heightfield_height() answers for.

#include "heightfield.h"
#include "../debug/engine_debug.h"
#include <math.h>
#include <string.h>

// Below this the direction's horizontal part counts as none: the ray is
// answered from the point under its origin (heightfield.h: the vertical rays
// of an EDGE_CLAMP field)
#define HF_VERTICAL_EPS 1e-6f
// A point this close to a cell border (in cells) counts as on it: the ray's
// first cell is then the one it goes into
#define HF_BORDER_EPS 1e-4f

// The host tests count the cells a surface ray tests (tests/host/Makefile
// defines HEIGHTFIELD_TEST_HOOKS); nothing in a ROM
#ifdef HEIGHTFIELD_TEST_HOOKS
int heightfield_test_cells;
#define HF_COUNT_CELL() (heightfield_test_cells++)
#define HF_COUNT_RESET() (heightfield_test_cells = 0)
#else
#define HF_COUNT_CELL() ((void)0)
#define HF_COUNT_RESET() ((void)0)
#endif

// A float with its exponent all ones (infinity, NaN), read from its bits:
// -ffast-math may fold isfinite() and NaN comparisons away
static bool hf_finite(float f) {
    uint32_t u;
    memcpy(&u, &f, sizeof(u));
    return ((u >> 23) & 0xFF) != 0xFF;
}

// Finite and not denormal: the VR4300 traps on a denormal operand (and on
// NaN and infinity), so numbers a field computes with are checked once here
static bool hf_usable(float f) {
    uint32_t u;
    memcpy(&u, &f, sizeof(u));
    const uint32_t e = (u >> 23) & 0xFF;
    return e != 0xFF && (e != 0 || (u & 0x7FFFFF) == 0);
}

static inline float hf_minf(float a, float b) { return a < b ? a : b; }
static inline float hf_maxf(float a, float b) { return a > b ? a : b; }

// A ray's reach: an infinite one or one past HEIGHTFIELD_FAR reaches
// HEIGHTFIELD_FAR (dir * reach stays finite: 0 x infinity or an overflow traps
// in debug ROMs); NaN or below 0, nothing (-1)
static float hf_ray_reach(float max_distance) {
    uint32_t u;
    memcpy(&u, &max_distance, sizeof(u));
    if (((u >> 23) & 0xFF) == 0xFF) return (u & 0x7FFFFF) || (u >> 31) ? -1.0f : HEIGHTFIELD_FAR;
    if (!(max_distance >= 0.0f)) return -1.0f;
    return max_distance > HEIGHTFIELD_FAR ? HEIGHTFIELD_FAR : max_distance;
}

// --- Making ---

// The lowest and highest sample (holes left out), as world heights. A field
// of holes only has no height range: min above max
static void hf_scan_range(HeightField *hf) {
    int lo = 32767, hi = -32767;
    const int n = hf->cols * hf->rows;
    for (int k = 0; k < n; k++) {
        const int s = hf->samples[k];
        if (s == HEIGHTFIELD_HOLE) continue;
        if (s < lo) lo = s;
        if (s > hi) hi = s;
    }
    hf->min_y = hf->height_base + hf->height_scale * (float)lo;
    hf->max_y = hf->height_base + hf->height_scale * (float)hi;
}

bool heightfield_init(HeightField *hf, const HeightFieldDef *def) {
    *hf = HEIGHTFIELD_EMPTY;
    const char *why = NULL;
    if (!def || !def->samples) why = "no samples";
    else if (def->cols < 2 || def->rows < 2 || def->cols > HEIGHTFIELD_MAX_SIDE || def->rows > HEIGHTFIELD_MAX_SIDE)
        why = "cols and rows must be 2..HEIGHTFIELD_MAX_SIDE";
    else if (def->cols * def->rows > HEIGHTFIELD_MAX_SAMPLES) why = "more than HEIGHTFIELD_MAX_SAMPLES samples";
    else if (!hf_usable(def->spacing) || !(def->spacing > 0.0f)) why = "spacing must be above 0";
    else if (!hf_usable(def->height_scale) || !(def->height_scale > 0.0f)) why = "height_scale must be above 0";
    else if (!hf_usable(def->origin_x) || !hf_usable(def->origin_z) || !hf_usable(def->height_base))
        why = "origin and height_base must be finite, not denormal";
    else if (def->post_count < 0 || def->post_count > HEIGHTFIELD_MAX_POSTS || (def->post_count && !def->posts))
        why = "posts: 0..HEIGHTFIELD_MAX_POSTS, with an array";
    else if (def->box_count < 0 || def->box_count > HEIGHTFIELD_MAX_BOXES || (def->box_count && !def->boxes))
        why = "boxes: 0..HEIGHTFIELD_MAX_BOXES, with an array";
    else if (def->edge != HEIGHTFIELD_EDGE_NONE && def->edge != HEIGHTFIELD_EDGE_CLAMP) why = "unknown edge";
    if (why) {
        ENGINE_LOG("heightfield_init: %s: the field is empty\n", why);
        return false;
    }
    hf->samples = def->samples;
    hf->cols = (uint16_t)def->cols;
    hf->rows = (uint16_t)def->rows;
    hf->origin_x = def->origin_x;
    hf->origin_z = def->origin_z;
    hf->spacing = def->spacing;
    hf->inv_spacing = 1.0f / def->spacing;
    hf->height_scale = def->height_scale;
    hf->height_base = def->height_base;
    hf->edge = def->edge;
    hf->posts = def->posts;
    hf->post_count = (uint16_t)def->post_count;
    hf->boxes = def->boxes;
    hf->box_count = (uint16_t)def->box_count;
    // The solids as the loader checks them: a bad one would divide by zero
    // (a post of radius 0) or break the walker's probes. The arrays are the
    // caller's, so a kind with a bad one is left out whole
    for (int k = 0; k < hf->post_count; k++) {
        const HeightFieldPost *q = &hf->posts[k];
        if (!hf_usable(q->x) || !hf_usable(q->z) || !hf_usable(q->radius) || !hf_usable(q->y0) ||
            !hf_usable(q->y1) || !(q->radius > 0.0f) || !(q->y1 >= q->y0)) {
            static bool logged;
            if (!logged) {
                logged = true;
                ENGINE_LOG("heightfield_init: post %d has no size or is not a usable number: the field's posts are "
                           "left out (logged once)\n", k);
            }
            hf->posts = NULL;
            hf->post_count = 0;
            break;
        }
    }
    for (int k = 0; k < hf->box_count; k++) {
        const ColliderAABB *b = &hf->boxes[k];
        const float v[6] = {b->min.x, b->min.y, b->min.z, b->max.x, b->max.y, b->max.z};
        bool ok = b->max.x >= b->min.x && b->max.y >= b->min.y && b->max.z >= b->min.z;
        for (int e = 0; e < 6; e++) ok = ok && hf_usable(v[e]);
        if (!ok) {
            static bool logged;
            if (!logged) {
                logged = true;
                ENGINE_LOG("heightfield_init: box %d has min above max or is not a usable number: the field's boxes "
                           "are left out (logged once)\n", k);
            }
            hf->boxes = NULL;
            hf->box_count = 0;
            break;
        }
    }
    hf_scan_range(hf);
    return true;
}

// --- Cells ---

typedef struct {
    int i, j;                   // the cell: samples (i, j) .. (i + 1, j + 1)
    float u, v;                 // where in it, 0..1
    bool flat_x, flat_z;        // clamped along that axis: the surface is flat there (EDGE_CLAMP)
} HfCell;

// The cell under (x, z); false outside the rectangle of an EDGE_NONE field.
// The grid coordinates are clamped before they become integers: a float
// converted out of range, or a NaN, traps on the VR4300. A NaN or infinite
// coordinate is outside (on the low edge of an EDGE_CLAMP field), told from
// its bits: -ffast-math may turn the comparisons below around
static bool hf_locate(const HeightField *hf, float x, float z, HfCell *c) {
    const float last_x = (float)(hf->cols - 1), last_z = (float)(hf->rows - 1);
    float gx = (x - hf->origin_x) * hf->inv_spacing;
    float gz = (z - hf->origin_z) * hf->inv_spacing;
    c->flat_x = c->flat_z = false;
    const bool ok_x = hf_finite(gx), ok_z = hf_finite(gz);
    const bool in_x = ok_x && gx >= 0.0f && gx <= last_x, in_z = ok_z && gz >= 0.0f && gz <= last_z;
    if (!(in_x && in_z)) {
        if (hf->edge != HEIGHTFIELD_EDGE_CLAMP) return false;
        if (!in_x) {
            gx = ok_x && gx > 0.0f ? last_x : 0.0f;
            c->flat_x = true;
        }
        if (!in_z) {
            gz = ok_z && gz > 0.0f ? last_z : 0.0f;
            c->flat_z = true;
        }
    }
    int i = (int)gx, j = (int)gz;
    if (i > hf->cols - 2) i = hf->cols - 2;
    if (j > hf->rows - 2) j = hf->rows - 2;
    c->i = i;
    c->j = j;
    c->u = gx - (float)i;
    c->v = gz - (float)j;
    return true;
}

// The four samples of a cell, in sample steps; false over a hole
static inline bool hf_corners(const HeightField *hf, int i, int j, int *s00, int *s10, int *s01, int *s11) {
    const int16_t *s = hf->samples + j * hf->cols + i;
    *s00 = s[0];
    *s10 = s[1];
    *s01 = s[hf->cols];
    *s11 = s[hf->cols + 1];
    return *s00 != HEIGHTFIELD_HOLE && *s10 != HEIGHTFIELD_HOLE && *s01 != HEIGHTFIELD_HOLE &&
           *s11 != HEIGHTFIELD_HOLE;
}

HeightFieldWhere heightfield_where(const HeightField *hf, float x, float z) {
    if (heightfield_is_empty(hf)) return HEIGHTFIELD_OUTSIDE;
    HfCell c;
    if (!hf_locate(hf, x, z, &c)) return HEIGHTFIELD_OUTSIDE;
    int s00, s10, s01, s11;
    return hf_corners(hf, c.i, c.j, &s00, &s10, &s01, &s11) ? HEIGHTFIELD_OVER : HEIGHTFIELD_HOLE_CELL;
}

bool heightfield_clamp_point(const HeightField *hf, float *x, float *z) {
    if (heightfield_is_empty(hf)) return false;
    const float x1 = hf->origin_x + (float)(hf->cols - 1) * hf->spacing;
    const float z1 = hf->origin_z + (float)(hf->rows - 1) * hf->spacing;
    // A NaN or infinite coordinate ends at the origin's edge (told from its bits)
    *x = hf_finite(*x) && *x > hf->origin_x ? (*x < x1 ? *x : x1) : hf->origin_x;
    *z = hf_finite(*z) && *z > hf->origin_z ? (*z < z1 ? *z : z1) : hf->origin_z;
    return true;
}

bool heightfield_height(const HeightField *hf, float x, float z, float *out_y) {
    if (heightfield_is_empty(hf)) return false;
    HfCell c;
    if (!hf_locate(hf, x, z, &c)) return false;
    int s00, s10, s01, s11;
    if (!hf_corners(hf, c.i, c.j, &s00, &s10, &s01, &s11)) return false;
    // In sample steps, then scaled once
    const float a = (float)s00 + (float)(s10 - s00) * c.u;
    const float b = (float)s01 + (float)(s11 - s01) * c.u;
    *out_y = hf->height_base + hf->height_scale * (a + (b - a) * c.v);
    return true;
}

// The sample's height, gradient and normal at (u, v) of a cell whose corners
// are known
static void hf_fill_sample(const HeightField *hf, const HfCell *c, int s00, int s10, int s01, int s11,
                           HeightFieldSample *out) {
    const float b = (float)(s10 - s00), cc = (float)(s01 - s00), d = (float)(s00 - s10 - s01 + s11);
    const float h = (float)s00 + b * c->u + cc * c->v + d * c->u * c->v;
    const float k = hf->height_scale * hf->inv_spacing;
    const float gx = c->flat_x ? 0.0f : (b + d * c->v) * k;
    const float gz = c->flat_z ? 0.0f : (cc + d * c->u) * k;
    const float len2 = gx * gx + gz * gz;
    const float inv = 1.0f / sqrtf(1.0f + len2);
    out->height = hf->height_base + hf->height_scale * h;
    out->grad_x = gx;
    out->grad_z = gz;
    out->slope = sqrtf(len2);
    out->normal = (vec3_t){-gx * inv, inv, -gz * inv};
}

bool heightfield_sample(const HeightField *hf, float x, float z, HeightFieldSample *out) {
    if (heightfield_is_empty(hf)) return false;
    HfCell c;
    if (!hf_locate(hf, x, z, &c)) return false;
    int s00, s10, s01, s11;
    if (!hf_corners(hf, c.i, c.j, &s00, &s10, &s01, &s11)) return false;
    hf_fill_sample(hf, &c, s00, s10, s01, s11, out);
    return true;
}

// --- Rays: the surface ---

static void hf_hit(const Ray *ray, float t, vec3_t normal, CollisionResult *out) {
    if (!out) return;
    out->hit = true;
    out->distance = t;
    out->point = (vec3_t){ray->origin.x + ray->direction.x * t, ray->origin.y + ray->direction.y * t,
                          ray->origin.z + ray->direction.z * t};
    out->normal = normal;
    out->depth = 0.0f;
}

// The normal at a point of a cell, (u, v) clamped into it
static vec3_t hf_cell_normal(const HeightField *hf, int i, int j, float u, float v,
                             int s00, int s10, int s01, int s11) {
    HfCell c = {.i = i, .j = j, .u = hf_minf(hf_maxf(u, 0.0f), 1.0f), .v = hf_minf(hf_maxf(v, 0.0f), 1.0f)};
    HeightFieldSample s;
    hf_fill_sample(hf, &c, s00, s10, s01, s11, &s);
    return s.normal;
}

// The ray against one cell over [t0, t1]: the first t where it reaches the
// patch from above, or t0 when it is under the patch there already. False:
// no hit in this cell (or a hole)
static bool hf_ray_cell(const HeightField *hf, const Ray *ray, int i, int j, float t0, float t1, float *t_hit,
                        vec3_t *normal) {
    int s00, s10, s01, s11;
    if (!hf_corners(hf, i, j, &s00, &s10, &s01, &s11)) return false;
    const float base = hf->height_base, k = hf->height_scale;
    const float h00 = base + k * (float)s00, h10 = base + k * (float)s10;
    const float h01 = base + k * (float)s01, h11 = base + k * (float)s11;
    const vec3_t *o = &ray->origin, *dir = &ray->direction;
    const float y0 = o->y + dir->y * t0, y1 = o->y + dir->y * t1;
    const float hmax = hf_maxf(hf_maxf(h00, h10), hf_maxf(h01, h11));
    if (y0 > hmax && y1 > hmax) return false;            // the patch lies below the ray all through the cell

    // The cell's own coordinates at t0, and their rates along the ray
    const float cx = hf->origin_x + (float)i * hf->spacing, cz = hf->origin_z + (float)j * hf->spacing;
    const float ua = (o->x + dir->x * t0 - cx) * hf->inv_spacing, va = (o->z + dir->z * t0 - cz) * hf->inv_spacing;
    const float du = dir->x * hf->inv_spacing, dv = dir->z * hf->inv_spacing;
    const float b = h10 - h00, c = h01 - h00, d = h00 - h10 - h01 + h11;
    // g(tau) = ray height - patch height at t0 + tau = A tau^2 + B tau + C
    const float A = -d * du * dv;
    const float B = dir->y - (b * du + c * dv + d * (ua * dv + va * du));
    const float C = y0 - (h00 + b * ua + c * va + d * ua * va);
    const float L = t1 - t0;
    if (C <= 0.0f) {                                     // on or under the surface where the ray enters the cell
        *t_hit = t0;
        *normal = hf_cell_normal(hf, i, j, ua, va, s00, s10, s01, s11);
        return true;
    }
    float tau = -1.0f;
    if (A == 0.0f) {
        if (B < 0.0f) tau = -C / B;
    } else {
        const float disc = B * B - 4.0f * A * C;
        if (disc < 0.0f) return false;
        const float sq = sqrtf(disc);
        const float q = -0.5f * (B + (B < 0.0f ? -sq : sq));
        if (q == 0.0f) return false;
        const float r1 = q / A, r2 = C / q;
        const float lo = hf_minf(r1, r2), hi = hf_maxf(r1, r2);
        tau = lo >= 0.0f ? lo : hi;                      // C > 0: no root at 0, the first ahead is the crossing
    }
    if (!(tau >= 0.0f && tau <= L)) return false;
    *t_hit = t0 + tau;
    *normal = hf_cell_normal(hf, i, j, ua + du * tau, va + dv * tau, s00, s10, s01, s11);
    return true;
}

// The surface's nearest hit within [0, tmax]
static bool hf_ray_surface(const HeightField *hf, const Ray *ray, float tmax, float *t_hit, vec3_t *normal) {
    HF_COUNT_RESET();
    if (heightfield_is_empty(hf) || !(tmax >= 0.0f)) return false;
    const vec3_t *o = &ray->origin, *dir = &ray->direction;
    // The cell walk converts positions on the ray to integers: none from a broken ray
    if (!hf_finite(o->x) || !hf_finite(o->y) || !hf_finite(o->z) || !hf_finite(dir->x) || !hf_finite(dir->y) ||
        !hf_finite(dir->z))
        return false;

    // Straight up or down: the point under the origin (the edge rule applies)
    if (fabsf(dir->x) < HF_VERTICAL_EPS && fabsf(dir->z) < HF_VERTICAL_EPS) {
        HeightFieldSample s;
        if (!heightfield_sample(hf, o->x, o->z, &s)) return false;
        float t;
        if (o->y <= s.height) t = 0.0f;
        else if (dir->y < 0.0f) t = (o->y - s.height) / -dir->y;
        else return false;
        if (t > tmax) return false;
        *t_hit = t;
        *normal = s.normal;
        return true;
    }

    // The ray's part over the rectangle
    const float x0 = hf->origin_x, x1 = hf->origin_x + (float)(hf->cols - 1) * hf->spacing;
    const float z0 = hf->origin_z, z1 = hf->origin_z + (float)(hf->rows - 1) * hf->spacing;
    float ta = 0.0f, tb = tmax;
    if (fabsf(dir->x) >= HF_VERTICAL_EPS) {
        const float inv = 1.0f / dir->x;
        float ea = (x0 - o->x) * inv, eb = (x1 - o->x) * inv;
        if (ea > eb) { const float t = ea; ea = eb; eb = t; }
        ta = hf_maxf(ta, ea);
        tb = hf_minf(tb, eb);
    } else if (o->x < x0 || o->x > x1) {
        return false;
    }
    if (fabsf(dir->z) >= HF_VERTICAL_EPS) {
        const float inv = 1.0f / dir->z;
        float ea = (z0 - o->z) * inv, eb = (z1 - o->z) * inv;
        if (ea > eb) { const float t = ea; ea = eb; eb = t; }
        ta = hf_maxf(ta, ea);
        tb = hf_minf(tb, eb);
    } else if (o->z < z0 || o->z > z1) {
        return false;
    }
    if (!(ta <= tb)) return false;
    // Above the whole field over that stretch, and rising or level: no hit
    const float ya = o->y + dir->y * ta, yb = o->y + dir->y * tb;
    if (ya > hf->max_y && yb > hf->max_y) return false;

    // Walk the cells the ray crosses (Amanatides & Woo), from its entry point
    // The first cell is the one holding the point at ta; on a border (within
    // a ten-thousandth of a cell) the one the ray goes into
    float gx = (o->x + dir->x * ta - x0) * hf->inv_spacing, gz = (o->z + dir->z * ta - z0) * hf->inv_spacing;
    gx = hf_minf(hf_maxf(gx, 0.0f), (float)(hf->cols - 1));
    gz = hf_minf(hf_maxf(gz, 0.0f), (float)(hf->rows - 1));
    int i = (int)gx, j = (int)gz;
    if (dir->x < 0.0f && gx - (float)i < HF_BORDER_EPS && i > 0) i--;
    if (dir->z < 0.0f && gz - (float)j < HF_BORDER_EPS && j > 0) j--;
    if (dir->x > 0.0f && (float)(i + 1) - gx < HF_BORDER_EPS) i++;
    if (dir->z > 0.0f && (float)(j + 1) - gz < HF_BORDER_EPS) j++;
    if (i > hf->cols - 2) i = hf->cols - 2;
    if (j > hf->rows - 2) j = hf->rows - 2;
    const int step_i = dir->x > 0.0f ? 1 : -1, step_j = dir->z > 0.0f ? 1 : -1;
    const bool moves_x = fabsf(dir->x) >= HF_VERTICAL_EPS, moves_z = fabsf(dir->z) >= HF_VERTICAL_EPS;
    float next_x = tb, next_z = tb, delta_x = 0.0f, delta_z = 0.0f;
    if (moves_x) {
        const float edge = x0 + (float)(i + (step_i > 0)) * hf->spacing;
        next_x = (edge - o->x) / dir->x;
        delta_x = hf->spacing / fabsf(dir->x);
    }
    if (moves_z) {
        const float edge = z0 + (float)(j + (step_j > 0)) * hf->spacing;
        next_z = (edge - o->z) / dir->z;
        delta_z = hf->spacing / fabsf(dir->z);
    }
    float t = ta;
    for (int guard = hf->cols + hf->rows + 2; guard > 0 && t <= tb; guard--) {
        const float t_exit = hf_minf(hf_minf(moves_x ? next_x : tb, moves_z ? next_z : tb), tb);
        HF_COUNT_CELL();
        if (hf_ray_cell(hf, ray, i, j, t, hf_maxf(t_exit, t), t_hit, normal)) return true;
        if (t_exit >= tb) break;
        if (moves_x && (!moves_z || next_x <= next_z)) {
            i += step_i;
            t = next_x;
            next_x += delta_x;
        } else {
            j += step_j;
            t = next_z;
            next_z += delta_z;
        }
        if (i < 0 || j < 0 || i > hf->cols - 2 || j > hf->rows - 2) break;
    }
    return false;
}

bool heightfield_raycast_surface(const HeightField *hf, const Ray *ray, CollisionResult *out) {
    float t;
    vec3_t n;
    if (!hf_ray_surface(hf, ray, hf_ray_reach(ray->max_distance), &t, &n)) {
        if (out) out->hit = false;
        return false;
    }
    hf_hit(ray, t, n, out);
    return true;
}

// --- Rays: the solids ---

// The ray against a vertical cylinder over [0, tmax]: the side, the top and
// the bottom; inside it, a hit at 0
static bool hf_ray_post(const HeightFieldPost *p, const Ray *ray, float tmax, float *t_hit, vec3_t *normal) {
    const vec3_t *o = &ray->origin, *dir = &ray->direction;
    const float ox = o->x - p->x, oz = o->z - p->z, r2 = p->radius * p->radius;
    const float c = ox * ox + oz * oz - r2;
    if (c <= 0.0f && o->y >= p->y0 && o->y <= p->y1) {
        *t_hit = 0.0f;
        *normal = (vec3_t){0.0f, 1.0f, 0.0f};
        return true;
    }
    float best = tmax;
    bool hit = false;
    const float a = dir->x * dir->x + dir->z * dir->z;
    if (a > HF_VERTICAL_EPS * HF_VERTICAL_EPS && c > 0.0f) {       // the side, from outside
        const float b = ox * dir->x + oz * dir->z;                  // half of the quadratic's b
        const float disc = b * b - a * c;
        if (disc >= 0.0f && b < 0.0f) {
            const float t = (-b - sqrtf(disc)) / a;
            const float y = o->y + dir->y * t;
            if (t >= 0.0f && t <= best && y >= p->y0 && y <= p->y1) {
                best = t;
                const float inv = 1.0f / p->radius;
                *normal = (vec3_t){(ox + dir->x * t) * inv, 0.0f, (oz + dir->z * t) * inv};
                hit = true;
            }
        }
    }
    if (dir->y != 0.0f) {                                           // the cap the ray comes to first
        const float cap = dir->y < 0.0f ? p->y1 : p->y0;
        const float t = (cap - o->y) / dir->y;
        if (t >= 0.0f && t <= best) {
            const float hx = ox + dir->x * t, hz = oz + dir->z * t;
            if (hx * hx + hz * hz <= r2) {
                best = t;
                *normal = (vec3_t){0.0f, dir->y < 0.0f ? 1.0f : -1.0f, 0.0f};
                hit = true;
            }
        }
    }
    if (hit) *t_hit = best;
    return hit;
}

bool heightfield_raycast(const HeightField *hf, const Ray *ray, CollisionResult *out) {
    float best = hf_ray_reach(ray->max_distance), t;
    if (best < 0.0f || !hf_finite(ray->origin.x) || !hf_finite(ray->origin.y) || !hf_finite(ray->origin.z) ||
        !hf_finite(ray->direction.x) || !hf_finite(ray->direction.y) || !hf_finite(ray->direction.z)) {
        if (out) out->hit = false;
        return false;
    }
    vec3_t n, best_n = {0.0f, 1.0f, 0.0f};
    bool hit = false;
    if (hf_ray_surface(hf, ray, best, &t, &n)) {
        best = t;
        best_n = n;
        hit = true;
    }
    if (hf && (hf->post_count || hf->box_count)) {
        // The ray's 2D box up to the nearest hit so far: a post outside it
        // cannot be hit sooner (four compares a post; the box shrinks with
        // every hit)
        const vec3_t *o = &ray->origin, *dir = &ray->direction;
        float ex = o->x + dir->x * best, ez = o->z + dir->z * best;
        float bx0 = hf_minf(o->x, ex), bx1 = hf_maxf(o->x, ex), bz0 = hf_minf(o->z, ez), bz1 = hf_maxf(o->z, ez);
        for (int k = 0; k < hf->post_count; k++) {
            const HeightFieldPost *p = &hf->posts[k];
            if (p->x + p->radius < bx0 || p->x - p->radius > bx1 || p->z + p->radius < bz0 || p->z - p->radius > bz1)
                continue;
            if (hf_ray_post(p, ray, best, &t, &n)) {
                best = t;
                best_n = n;
                hit = true;
                ex = o->x + dir->x * best;
                ez = o->z + dir->z * best;
                bx0 = hf_minf(o->x, ex);
                bx1 = hf_maxf(o->x, ex);
                bz0 = hf_minf(o->z, ez);
                bz1 = hf_maxf(o->z, ez);
            }
        }
        for (int k = 0; k < hf->box_count; k++) {
            const Ray r = {ray->origin, ray->direction, best};
            CollisionResult br;
            if (collision_ray_aabb(&r, &hf->boxes[k], &br) && br.distance <= best) {
                best = br.distance;
                best_n = br.normal;
                hit = true;
            }
        }
    }
    if (!hit) {
        if (out) out->hit = false;
        return false;
    }
    hf_hit(ray, best, best_n, out);
    return true;
}

// --- Spheres ---

// A sphere against a vertical cylinder: the closest point of the cylinder to
// the centre, or for a centre inside it the nearest way out
static bool hf_sphere_post(const HeightFieldPost *p, const ColliderSphere *s, CollisionResult *out) {
    const float dx = s->center.x - p->x, dz = s->center.z - p->z;
    const float d2 = dx * dx + dz * dz, R = p->radius;
    const float qy = hf_minf(hf_maxf(s->center.y, p->y0), p->y1);
    float qx = dx, qz = dz;
    if (d2 > R * R) {
        const float k = R / sqrtf(d2);
        qx = dx * k;
        qz = dz * k;
    }
    const float ex = dx - qx, ey = s->center.y - qy, ez = dz - qz;
    const float e2 = ex * ex + ey * ey + ez * ez;
    if (e2 > 0.0f) {
        if (e2 >= s->radius * s->radius) return false;
        if (out) {
            const float e = sqrtf(e2), inv = 1.0f / e;
            out->normal = (vec3_t){ex * inv, ey * inv, ez * inv};
            out->depth = s->radius - e;
            out->point = (vec3_t){p->x + qx, qy, p->z + qz};
        }
        return true;
    }
    // The centre is inside: out through the side, the top or the bottom, whichever is nearest
    if (out) {
        const float d = sqrtf(d2), side = R - d, top = p->y1 - s->center.y, bottom = s->center.y - p->y0;
        if (side <= top && side <= bottom && d > 0.0f) {
            out->normal = (vec3_t){dx / d, 0.0f, dz / d};
            out->depth = s->radius + side;
        } else if (top <= bottom) {
            out->normal = (vec3_t){0.0f, 1.0f, 0.0f};
            out->depth = s->radius + top;
        } else {
            out->normal = (vec3_t){0.0f, -1.0f, 0.0f};
            out->depth = s->radius + bottom;
        }
        out->point = s->center;
    }
    return true;
}

bool heightfield_overlap_sphere(const HeightField *hf, const ColliderSphere *sphere, CollisionResult *out) {
    CollisionResult best = {.hit = false}, r = {.hit = false};
    if (heightfield_is_empty(hf)) {
        if (out) out->hit = false;
        return false;
    }
    HeightFieldSample s;
    if (heightfield_sample(hf, sphere->center.x, sphere->center.z, &s)) {
        // Distance of the centre from the plane touching the surface under it
        const float dist = (sphere->center.y - s.height) * s.normal.y;
        if (dist < sphere->radius) {
            best.hit = true;
            best.depth = sphere->radius - dist;
            best.normal = s.normal;
            best.point = (vec3_t){sphere->center.x - s.normal.x * dist, sphere->center.y - s.normal.y * dist,
                                  sphere->center.z - s.normal.z * dist};
        }
    }
    // The solids within reach of the sphere's box (a few compares each) are tested
    const vec3_t *c = &sphere->center;
    const float rad = sphere->radius;
    for (int k = 0; k < hf->post_count; k++) {
        const HeightFieldPost *q = &hf->posts[k];
        const float reach = q->radius + rad;
        if (fabsf(c->x - q->x) > reach || fabsf(c->z - q->z) > reach || c->y + rad < q->y0 || c->y - rad > q->y1)
            continue;
        if (hf_sphere_post(q, sphere, &r) && (!best.hit || r.depth > best.depth)) {
            r.hit = true;
            best = r;
        }
    }
    for (int k = 0; k < hf->box_count; k++) {
        const ColliderAABB *b = &hf->boxes[k];
        if (c->x + rad < b->min.x || c->x - rad > b->max.x || c->y + rad < b->min.y || c->y - rad > b->max.y ||
            c->z + rad < b->min.z || c->z - rad > b->max.z)
            continue;
        if (collision_sphere_aabb(sphere, b, &r) && (!best.hit || r.depth > best.depth)) {
            r.hit = true;
            best = r;
        }
    }
    if (out) {
        best.distance = 0.0f;
        *out = best;
    }
    return best.hit;
}

// --- The collider kind ---

static bool hf_op_raycast(const void *shape, const Ray *ray, CollisionResult *out) {
    return heightfield_raycast((const HeightField *)shape, ray, out);
}

static bool hf_op_overlap(const void *shape, const ColliderSphere *sphere, CollisionResult *out) {
    return heightfield_overlap_sphere((const HeightField *)shape, sphere, out);
}

static const ColliderShapeOps heightfield_ops = {
    .raycast        = hf_op_raycast,
    .overlap_sphere = hf_op_overlap,
};

// The collider's broadphase box: the rectangle (or everywhere, clamped), from
// deep below (everything under the surface is solid) to the highest sample
// or solid
static ColliderAABB hf_bounds(const HeightField *hf) {
    const bool clamp = hf->edge == HEIGHTFIELD_EDGE_CLAMP;
    ColliderAABB b = {
        .min = {clamp ? -HEIGHTFIELD_FAR : hf->origin_x, -HEIGHTFIELD_FAR, clamp ? -HEIGHTFIELD_FAR : hf->origin_z},
        .max = {clamp ? HEIGHTFIELD_FAR : hf->origin_x + (float)(hf->cols - 1) * hf->spacing, hf->max_y,
                clamp ? HEIGHTFIELD_FAR : hf->origin_z + (float)(hf->rows - 1) * hf->spacing},
    };
    for (int k = 0; k < hf->post_count; k++) {
        const HeightFieldPost *p = &hf->posts[k];
        b.min.x = hf_minf(b.min.x, p->x - p->radius);
        b.max.x = hf_maxf(b.max.x, p->x + p->radius);
        b.min.z = hf_minf(b.min.z, p->z - p->radius);
        b.max.z = hf_maxf(b.max.z, p->z + p->radius);
        b.max.y = hf_maxf(b.max.y, p->y1);
    }
    for (int k = 0; k < hf->box_count; k++) {
        b.min = vec3_min(&b.min, &hf->boxes[k].min);
        b.max = vec3_max(&b.max, &hf->boxes[k].max);
    }
    return b;
}

int collision_add_heightfield(CollisionWorld *world, const HeightField *hf,
                              uint16_t layer, uint16_t mask, void *userdata) {
    if (heightfield_is_empty(hf)) {
        ENGINE_LOG("collision_add_heightfield: an empty field: not added, -1\n");
        return -1;
    }
    return collision_add_external(world, COLLIDER_HEIGHTFIELD, hf, &heightfield_ops, hf_bounds(hf), layer, mask,
                                  userdata);
}

void collision_update_heightfield(CollisionWorld *world, int handle) {
    if (!world || handle < 0 || handle >= COLLISION_MAX_COLLIDERS) return;
    Collider *c = &world->colliders[handle];
    const HeightField *hf = collision_collider_heightfield(c);
    if (!heightfield_is_empty(hf)) c->bounds = hf_bounds(hf);
}

const HeightField *collision_collider_heightfield(const Collider *c) {
    return (c && c->active && c->type == COLLIDER_HEIGHTFIELD) ? (const HeightField *)c->shape.external.data : NULL;
}

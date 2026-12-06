#ifndef MODEL_SHAPES_H
#define MODEL_SHAPES_H

// A model's boxes as shapes in the world (Phase 4 T5b; docs/MODELS.md,
// "Shadows of models", "Colliders from a model's parts" and "Parts that are not
// drawn"): which parts a name prefix selects and the order hiding them leaves,
// the footprint a blob shadow takes from a box, and the collider a box becomes
// under a placement. No rendering calls and no Tiny3D
// header: header-only (static inline), host-tested in
// tests/host/test_model_shapes.c. model_shadow.h and model_collider.h include
// it.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include "model_calc.h"                 // ModelBox, model_box_transform()
#include "../collision/collision.h"     // ColliderAABB, ColliderSphere

// Whether `name` starts with `prefix`: "" matches every name; a NULL prefix
// or a NULL name matches nothing. Case counts
static inline bool model_name_has_prefix(const char *name, const char *prefix) {
    if (!name || !prefix) return false;
    while (*prefix) {
        if (*name++ != *prefix++) return false;
    }
    return true;
}

// Whether a float is finite, from its bits (-ffast-math may fold a NaN
// compare away; the VR4300 traps on converting NaN, rdpq_triangle() converts)
static inline bool model_finite(float f) {
    uint32_t u;
    memcpy(&u, &f, sizeof(u));
    return (u & 0x7F800000u) != 0x7F800000u;
}

// The order model_hide_parts() leaves a model's parts in: of the first
// `count` items (each `size` bytes), those whose hide[i] is clear first, then
// those whose hide[i] is set, each kind in the order it had (a stable
// partition in place; hide[] is moved with its items). What lies past `count`
// is not touched: parts hidden by an earlier call stay behind the ones this
// one hides. Returns how many items stay in front. A model's opaque decals,
// last among its drawn parts, stay last among them
static inline int model_partition_shown(void *items, size_t size, uint8_t *hide, int count) {
    unsigned char *b = items;
    int kept = 0;
    for (int i = 0; i < count; i++) {
        if (hide[i]) continue;
        // Down to `kept`, over the hidden items met so far (adjacent swaps:
        // no buffer of an item's size)
        for (int j = i; j > kept; j--) {
            unsigned char *x = b + (size_t)(j - 1) * size, *y = b + (size_t)j * size;
            for (size_t k = 0; k < size; k++) {
                const unsigned char t = x[k];
                x[k] = y[k];
                y[k] = t;
            }
            const uint8_t h = hide[j - 1];
            hide[j - 1] = hide[j];
            hide[j] = h;
        }
        kept++;
    }
    return kept;
}

// The shape a part's box becomes in the collision world
typedef enum {
    MODEL_COLLIDER_AUTO,        // a box while the placement does not turn it (exact); turned, the smaller of
                                //   the box around it and the sphere around it, by volume
    MODEL_COLLIDER_BOX,         // the axis-aligned box around the placed box (exact without a turn)
    MODEL_COLLIDER_SPHERE,      // the sphere around the box: its centre, half its diagonal times the
                                //   largest axis scale (the same whatever the turn: for an object that turns)
} ModelColliderShape;

// Below this, a column's off-axis part (relative to its length) is no turn:
// what a matrix built from rotations of 0 (and rounding) leaves
#define MODEL_SHAPES_TURN_EPS 1e-4f

// Whether an affine matrix (column-major, m[col][row], mat4_t's layout) turns
// its axes: some column has a part off its own axis. A scale, a mirror and a
// translation are no turn
static inline bool model_matrix_turns(const float m[4][4]) {
    for (int c = 0; c < 3; c++) {
        const float on = fabsf(m[c][c]);
        const float off = fabsf(m[c][(c + 1) % 3]) + fabsf(m[c][(c + 2) % 3]);
        if (off > MODEL_SHAPES_TURN_EPS * (on + off)) return true;
    }
    return false;
}

// The sphere around a box under an affine matrix: the box's centre moved by
// it, half its diagonal times the matrix's largest axis scale (holds the box
// under any turn)
static inline ColliderSphere model_box_sphere(const ModelBox *local, const float m[4][4]) {
    float c[3];
    model_box_center(local, c);
    float s2 = 0.0f;
    for (int k = 0; k < 3; k++) {
        const float a2 = m[k][0] * m[k][0] + m[k][1] * m[k][1] + m[k][2] * m[k][2];
        if (a2 > s2) s2 = a2;
    }
    ColliderSphere s;
    s.center = (vec3_t){m[0][0] * c[0] + m[1][0] * c[1] + m[2][0] * c[2] + m[3][0],
                        m[0][1] * c[0] + m[1][1] * c[1] + m[2][1] * c[2] + m[3][1],
                        m[0][2] * c[0] + m[1][2] * c[1] + m[2][2] * c[2] + m[3][2]};
    s.radius = sqrtf(model_box_radius2(local) * s2);
    return s;
}

// The collider a box becomes under a placement: fills *box (the world box,
// model_box_transform()) and *sphere (model_box_sphere()), and returns the
// kind `want` picks (BOX or SPHERE; AUTO decides as ModelColliderShape says).
// A box's volume, for AUTO, is the product of its sides; a box with a side of
// 0 (a flat part) stays a box
static inline ModelColliderShape model_box_collider(const ModelBox *local, const float m[4][4],
                                                    ModelColliderShape want, ColliderAABB *box,
                                                    ColliderSphere *sphere) {
    const ModelBox w = model_box_transform(local, m);
    box->min = (vec3_t){w.min[0], w.min[1], w.min[2]};
    box->max = (vec3_t){w.max[0], w.max[1], w.max[2]};
    *sphere = model_box_sphere(local, m);
    if (want == MODEL_COLLIDER_BOX || want == MODEL_COLLIDER_SPHERE) return want;
    if (!model_matrix_turns(m)) return MODEL_COLLIDER_BOX;
    const float box_v = (w.max[0] - w.min[0]) * (w.max[1] - w.min[1]) * (w.max[2] - w.min[2]);
    const float r = sphere->radius;
    const float sphere_v = 4.18879f * r * r * r;        // 4/3 pi r^3
    return sphere_v < box_v ? MODEL_COLLIDER_SPHERE : MODEL_COLLIDER_BOX;
}

// What a blob shadow takes from a box under a placement: the centre of the
// bottom of the world box (where the blob is centred, and the height the
// blob's cut-off is judged by: ShadowCaster.position) and the radius of its
// footprint, half the horizontal diagonal of the world box
// (ShadowCaster.bound_radius). True when the placement and the box are finite
// (tested by their bits before any arithmetic on them), so are the results, and
// the radius is above 0: a placement with a NaN or an infinity, or a box with
// no footprint, gives nothing a blob can be drawn from (false: *base and
// *radius are 0 when the inputs were not finite)
static inline bool model_box_footprint(const ModelBox *local, const float m[4][4], vec3_t *base, float *radius) {
    bool finite = true;
    for (int c = 0; c < 4; c++)
        for (int r = 0; r < 3; r++) finite &= model_finite(m[c][r]);
    for (int k = 0; k < 3; k++) finite &= model_finite(local->min[k]) && model_finite(local->max[k]);
    if (!finite) {
        *base = (vec3_t){0.0f, 0.0f, 0.0f};
        *radius = 0.0f;
        return false;
    }
    const ModelBox w = model_box_transform(local, m);
    const float ex = 0.5f * (w.max[0] - w.min[0]), ez = 0.5f * (w.max[2] - w.min[2]);
    *base = (vec3_t){0.5f * (w.min[0] + w.max[0]), w.min[1], 0.5f * (w.min[2] + w.max[2])};
    *radius = sqrtf(ex * ex + ez * ez);
    return model_finite(base->x) && model_finite(base->y) && model_finite(base->z) && model_finite(*radius) &&
           *radius > 0.0f;
}

#endif

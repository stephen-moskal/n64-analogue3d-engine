// The engine's instance tables and their drawing loops (instance.h; Wave 5
// WC8, docs/RENDERING.md "Drawing many objects"). The fill and order helpers
// are cold code; the three loops are pinned (src/engine/hot_text.ld), and the
// host tests run them against stand-ins for mesh_draw() and the shadow calls
// (tests/host/test_instance.c).

#include "instance.h"
#include <stddef.h>
#include <string.h>
#include <math.h>
#include "shadow.h"
#include "texture.h"
#include "tmem.h"
#include "draw_order.h"
#include "../engine/hot.h"
#include "../debug/engine_debug.h"
#include "../debug/profiler.h"

// Both layouts over the engine's pinned block (engine/instance_table.h)
#define instances    ((Instance *)engine_instance_table)
#define matrix_table ((InstanceMatrixTable *)engine_instance_table)
_Static_assert(sizeof(Instance) * INSTANCE_MAX <= ENGINE_INSTANCE_TABLE_BYTES, "the table holds INSTANCE_MAX entries");

// How many entries each layout holds (one of the two is 0). instance_draw()
// reads its count after every mesh_draw(): both are pinned with the drawing
// loops' common data (engine/hot_data.ld, colour 0x0000)
static int instance_n;
static int instance_matrix_n;

// --- Position, scale and mesh ---

// The blob's size: the mesh's bounding radius over the wider horizontal axis
// (a blob lies on the floor: the object's height does not widen it)
static float footprint(const Mesh *mesh, vec3_t scale) {
    float sx = fabsf(scale.x), sz = fabsf(scale.z);
    return mesh->bound_radius * (sx > sz ? sx : sz);
}

static bool mesh_given(const Mesh *mesh, const char *who) {
    if (mesh) return true;
    static bool logged;
    if (!logged) {
        logged = true;
        ENGINE_LOG("%s: no mesh: refused (logged once)\n", who);
    }
    (void)who;
    return false;
}

// One layout at a time: filling one empties the other, so a drawing loop never
// reads the other layout's bytes as its own
static void take_table(int *other, const char *who) {
    if (*other == 0) return;
    static bool logged;
    if (!logged) {
        logged = true;
        ENGINE_LOG("%s: the instance table held %d entries of the other layout: emptied (one layout at a time; "
                   "logged once)\n", who, *other);
    }
    (void)who;
    *other = 0;
}

int instance_add(const Mesh *mesh, vec3_t position, vec3_t scale) {
    if (!mesh_given(mesh, "instance_add")) return -1;
    take_table(&instance_matrix_n, "instance_add");
    if (instance_n >= INSTANCE_MAX) {
        static bool logged;
        if (!logged) {
            logged = true;
            ENGINE_LOG("instance_add: the table is full (INSTANCE_MAX = %d): not added, -1 (logged once)\n",
                       INSTANCE_MAX);
        }
        return -1;
    }
    int i = instance_n++;
    instance_set(i, mesh, position, scale);
    return i;
}

// Instance.mesh is const for the game (instance_get() must not let it write
// NULL): the table's storage is the engine's plain byte block, and the entry
// is written whole, or its mesh alone, with memcpy
void instance_set(int i, const Mesh *mesh, vec3_t position, vec3_t scale) {
    if (i < 0 || i >= instance_n || !mesh_given(mesh, "instance_set")) return;
    const Instance e = {
        .position = position, .scale = scale, .mesh = mesh, .shadow_bound = footprint(mesh, scale),
    };
    memcpy(&instances[i], &e, sizeof(e));
}

void instance_set_mesh(int i, const Mesh *mesh) {
    if (i < 0 || i >= instance_n || !mesh_given(mesh, "instance_set_mesh")) return;
    memcpy((void *)&instances[i].mesh, &mesh, sizeof(mesh));
}

Instance *instance_get(int i) {
    return (i >= 0 && i < instance_n) ? &instances[i] : NULL;
}

int instance_count(void) { return instance_n; }

void instance_truncate(int n) {
    if (n >= 0 && n < instance_n) instance_n = n;
}

void instance_clear(void) { instance_n = 0; }

// Runs between every two mesh_draw() calls: pinned with the mesh phase
// (ENGINE_HOT_LOOP, D35). The count is read again after every draw.
// mat4_from_srt() writes all sixteen elements: no pattern fill (ENGINE_NOINIT)
ENGINE_HOT_LOOP void instance_draw(const Camera *cam, const LightConfig *light) {
    for (int i = 0; i < instance_n; i++) {
        const Instance *e = &instances[i];
        mat4_t model ENGINE_NOINIT;
        mat4_from_srt(&model, &e->scale, 0, 0, 0, &e->position);
        mesh_draw(e->mesh, &model, cam, light);
    }
}

// Runs between every two shadow draws: pinned with the shadow code
// (ENGINE_HOT_HEAD). Each entry's own mesh and matrix, its blob sized by
// shadow_bound
ENGINE_HOT_HEAD void instance_shadow_casters(const Camera *cam, const LightConfig *light) {
    for (int i = 0; i < instance_n; i++) {
        const Instance *e = &instances[i];
        mat4_t model ENGINE_NOINIT;
        mat4_from_srt(&model, &e->scale, 0, 0, 0, &e->position);
        ShadowCaster c = {
            .mesh = e->mesh, .model = &model, .position = e->position, .bound_radius = e->shadow_bound,
        };
        if (light->shadow.mode == SHADOW_BLOB) shadow_draw_blob(cam, light, &c);
        else                                   shadow_draw_projected(cam, light, &c);
    }
}

void instance_draw_shadows(const Camera *cam, const LightConfig *light) {
    if (light->shadow.mode == SHADOW_OFF || instance_n == 0) return;
#ifndef NDEBUG
    static bool told;
    if (instance_n > INSTANCE_SHADOW_HOT && !told) {
        told = true;
        debugf("instance_draw_shadows: %d entries cast, past the %d whose colours are clear of the shadow "
               "scratch (INSTANCE_SHADOW_HOT): drawn, a little slower each (logged once)\n",
               instance_n, INSTANCE_SHADOW_HOT);
    }
#endif
    PROF_BEGIN(PROF_SHADOWS);
    shadow_begin(cam, light);
    instance_shadow_casters(cam, light);
    shadow_end();
    PROF_END(PROF_SHADOWS);
}

void instance_order_by_texture(void) {
    texture_order_table(instances, instance_n, (int)sizeof(Instance), (int)offsetof(Instance, mesh));
}

int instance_order_back_to_front(const Camera *cam) {
    return draw_order_table(instances, instance_n, (int)sizeof(Instance), (int)offsetof(Instance, position),
                            (int)offsetof(Instance, mesh), cam);
}

// --- Model matrix and mesh ---

static const mat4_t identity = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};

int instance_matrix_add(const Mesh *mesh, const mat4_t *model) {
    if (!mesh_given(mesh, "instance_matrix_add")) return -1;
    take_table(&instance_n, "instance_matrix_add");
    if (instance_matrix_n >= INSTANCE_MATRIX_MAX) {
        static bool logged;
        if (!logged) {
            logged = true;
            ENGINE_LOG("instance_matrix_add: the table is full (INSTANCE_MATRIX_MAX = %d): not added, -1 "
                       "(logged once)\n", INSTANCE_MATRIX_MAX);
        }
        return -1;
    }
    int i = instance_matrix_n++;
    matrix_table->model[i] = model ? *model : identity;
    matrix_table->mesh[i] = mesh;
    return i;
}

mat4_t *instance_matrix_model(int i) {
    return (i >= 0 && i < instance_matrix_n) ? &matrix_table->model[i] : NULL;
}

const Mesh *instance_matrix_mesh(int i) {
    return (i >= 0 && i < instance_matrix_n) ? matrix_table->mesh[i] : NULL;
}

void instance_matrix_set_mesh(int i, const Mesh *mesh) {
    if (i < 0 || i >= instance_matrix_n || !mesh_given(mesh, "instance_matrix_set_mesh")) return;
    matrix_table->mesh[i] = mesh;
}

int instance_matrix_count(void) { return instance_matrix_n; }

void instance_matrix_truncate(int n) {
    if (n >= 0 && n < instance_matrix_n) instance_matrix_n = n;
}

void instance_matrix_clear(void) { instance_matrix_n = 0; }

// Runs between every two mesh_draw() calls. ENGINE_HOT_LOOP_ALT puts it in
// the head of the hot block (src/engine/hot.h), not in the tail with the mesh
// code, whose room it would take; the tail wraps onto the head, and
// tools/hot_text.py checks this loop as a mesh phase of its own
// ("mesh_matrix"), so it shares no I-cache line with the mesh code. Which
// tail loop it does share lines with depends on the sizes before it: a scene
// that draws both tables pays one refetch of this loop per frame, not per
// object. The count is read once: mesh_draw() could write memory, so a
// global in the condition would be read again after every call
ENGINE_HOT_LOOP_ALT void instance_matrix_draw(const Camera *cam, const LightConfig *light) {
    const int n = instance_matrix_n;
    InstanceMatrixTable *t = matrix_table;
    for (int i = 0; i < n; i++) mesh_draw(t->mesh[i], &t->model[i], cam, light);
}

// The orders of the matrix layout: the strided orders (texture.h,
// draw_order.h) run on a table of keys, one per entry, whose resulting order
// then moves both arrays
typedef struct {
    const Mesh *mesh;
    float       pos[3];
    uint8_t     index;
} MatrixKey;

static void matrix_keys(MatrixKey *keys, int n) {
    for (int i = 0; i < n; i++) {
        const mat4_t *m = &matrix_table->model[i];
        keys[i] = (MatrixKey){matrix_table->mesh[i], {m->m[3][0], m->m[3][1], m->m[3][2]}, (uint8_t)i};
    }
}

// The keys' order applied to both arrays; false when nothing moved
static bool matrix_apply(const MatrixKey *keys, int n) {
    uint8_t order[INSTANCE_MATRIX_MAX];
    bool moved = false;
    for (int k = 0; k < n; k++) {
        order[k] = keys[k].index;
        moved |= order[k] != k;
    }
    if (moved) {
        tmem_apply_order(matrix_table->model, n, (int)sizeof(mat4_t), order);
        tmem_apply_order(matrix_table->mesh, n, (int)sizeof(const Mesh *), order);
    }
    return moved;
}

void instance_matrix_order_by_texture(void) {
    const int n = instance_matrix_n;
    if (n < 2) return;
    MatrixKey keys[INSTANCE_MATRIX_MAX];
    matrix_keys(keys, n);
    texture_order_table(keys, n, (int)sizeof(MatrixKey), (int)offsetof(MatrixKey, mesh));
    matrix_apply(keys, n);
}

int instance_matrix_order_back_to_front(const Camera *cam) {
    const int n = instance_matrix_n;
    if (n < 2) return 0;
    MatrixKey keys[INSTANCE_MATRIX_MAX];
    matrix_keys(keys, n);
    int changed = draw_order_table(keys, n, (int)sizeof(MatrixKey), (int)offsetof(MatrixKey, pos),
                                   (int)offsetof(MatrixKey, mesh), cam);
    if (changed) matrix_apply(keys, n);
    return changed;
}

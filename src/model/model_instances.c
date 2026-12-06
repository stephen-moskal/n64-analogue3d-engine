// Instances: many copies of small models, and LOD chains of models
// (model_instances.h, docs/MODELS.md sections 13 and 14). The choice per frame
// and the order are model_select.c's pure arithmetic; this file keeps the
// table, builds each instance's matrix when it is set, hands each drawn
// instance its matrix (its static one, or a slot of the frame's ring taken for
// all of them in one call) and draws the groups through model_draw_batch().
// The loops that run per instance every frame are MODEL_HOT_LOOP; the rest is
// cold, a few calls per frame or per change.

#include "model_instances.h"
#include "model_internal.h"
#include "../engine/engine.h"
#include "../debug/engine_debug.h"
#include <malloc.h>
#include <math.h>
#include <string.h>
#include <sys/stat.h>

#define ALIGN16(x)     (((x) + 15u) & ~15u)
#define FIXED_RANGE    32767.0f         // a matrix element Tiny3D's 16.16 fixed point holds (model_scenery.c)
#define CHAIN_PATH_MAX 128              // "<base>_lod<k>.t3dm"

_Static_assert(sizeof(ModelMatrixFP) == sizeof(T3DMat4FP) && _Alignof(ModelMatrixFP) >= _Alignof(T3DMat4FP),
               "model_select.h's ModelMatrixFP holds a T3DMat4FP");
_Static_assert(sizeof(ModelInstanceSlot) % 16 == 0, "instances stay 16-byte aligned in an array");

// The refusals, each logged once
enum {
    WHY_DEF, WHY_HEAP, WHY_MEMORY, WHY_KINDS, WHY_KIND, WHY_FULL, WHY_STATICS, WHY_RANGE, WHY_PATH, WHY_SHORT, WHY_COUNT
};

static void refuse(int why, uint32_t a, uint32_t b) {
#if ENGINE_DEBUG
    static bool logged[WHY_COUNT];
    if (logged[why]) return;
    logged[why] = true;
    switch (why) {
    case WHY_DEF:
        ENGINE_LOG("model_instances_init: capacity %u or kinds %u out of range (1..65535, 1..%d): an empty table "
                   "(logged once)\n", (unsigned)a, (unsigned)b, MODEL_INSTANCE_KINDS_MAX);
        break;
    case WHY_HEAP:
        ENGINE_LOG("model_instances_init: no heap for the table (%u bytes): an empty table (logged once)\n",
                   (unsigned)a);
        break;
    case WHY_MEMORY:
        ENGINE_LOG("model_instances_init: def->memory holds %u bytes or is not 16-byte aligned; the table needs %u "
                   "(model_instances_bytes()): an empty table (logged once)\n", (unsigned)a, (unsigned)b);
        break;
    case WHY_KINDS:
        ENGINE_LOG("model_instances_add_model/_chain: the table has its %u kinds (ModelInstancesDef.kinds): -1 "
                   "(logged once)\n", (unsigned)a);
        break;
    case WHY_KIND:
        ENGINE_LOG("model_instances_add: kind %u was never added to the table: -1 (logged once)\n", (unsigned)a);
        break;
    case WHY_FULL:
        ENGINE_LOG("model_instances_add: the table is full (%u instances, ModelInstancesDef.capacity): -1 "
                   "(logged once)\n", (unsigned)a);
        break;
    case WHY_STATICS:
        ENGINE_LOG("model_instances_add: no heap for the static matrices (%u bytes): the instance moves instead "
                   "(a ring slot a frame; logged once)\n", (unsigned)a);
        break;
    case WHY_RANGE:
        ENGINE_LOG("model_instances: instance %u's matrix has an element out of Tiny3D's range (+-32,767: a "
                   "position that far from the origin?): not drawn until a set() in range (logged once)\n",
                   (unsigned)a);
        break;
    case WHY_PATH:
        ENGINE_LOG("model_lod_chain_load: a path of more than %d characters: an empty chain (logged once)\n",
                   CHAIN_PATH_MAX - 1);
        break;
    case WHY_SHORT:
        ENGINE_LOG("model_instances_draw: %u moving instances in view and %u slots left in the frame's ring "
                   "(MODEL_FRAME_MATRICES): the rest of the moving ones not drawn this frame, the static ones "
                   "drawn in their groups (stats.dropped; logged once)\n", (unsigned)a, (unsigned)b);
        break;
    }
#else
    (void)why;
    (void)a;
    (void)b;
#endif
}

// --- LOD chains ---------------------------------------------------------------------

int model_lod_chain_add(ModelLodChain *c, const Model *m) {
    if (!m || !m->data || c->count >= MODEL_LOD_MAX_LEVELS) return -1;
    const int k = c->count++;
    c->level[k] = m;
    c->ratio[k] = k == 0 ? 0.0f : (k == 1 ? MODEL_LOD_DEFAULT_RATIO : 2.0f * c->ratio[k - 1]);
    return k;
}

bool model_lod_chain_set_ratio(ModelLodChain *c, int level, float ratio) {
    if (level < 1 || level >= c->count) return false;
    const float prev = level > 1 ? c->ratio[level - 1] : 0.0f;
    const bool ok = ratio > prev;                       // also catches NaN
    c->ratio[level] = ok ? ratio : (level > 1 ? 2.0f * prev : MODEL_LOD_DEFAULT_RATIO);
    for (int k = level + 1; k < c->count; k++) {        // the later levels stay behind it
        if (!(c->ratio[k] > c->ratio[k - 1])) c->ratio[k] = 2.0f * c->ratio[k - 1];
    }
    return ok;
}

void model_lod_chain_free(ModelLodChain *c) {
    for (int k = 0; k < MODEL_LOD_MAX_LEVELS; k++) model_free(&c->loaded[k]);
    *c = MODEL_LOD_CHAIN_EMPTY;
}

int model_lod_chain_load(ModelLodChain *c, const char *base) {
    model_lod_chain_free(c);
    for (int k = 0; k < MODEL_LOD_MAX_LEVELS; k++) {
        char path[CHAIN_PATH_MAX];
        if (!model_lod_path(path, sizeof(path), base, k)) {
            refuse(WHY_PATH, 0, 0);
            break;
        }
        // A coarser level that is not there ends the chain: checked first, so
        // that model_load() does not log it as a missing file
        struct stat st;
        if (k > 0 && stat(path, &st) != 0) break;
        if (!model_load(&c->loaded[k], path)) break;    // logged by model_load()
        model_lod_chain_add(c, &c->loaded[k]);
    }
    return c->count;
}

// --- The table ------------------------------------------------------------------------

// The table's arrays in one block; mem NULL: only the size
static uint32_t carve(ModelInstances *t, uint8_t *mem, int cap, int kinds) {
    const uint32_t n = (uint32_t)cap, k = (uint32_t)kinds;
    const uint32_t sizes[] = {
        sizeof(ModelInstanceSlot) * n, sizeof(ModelInstanceKind) * k, sizeof(*t->models) * k,
        sizeof(*t->table.mat_of) * n, sizeof(*t->table.mats) * n, sizeof(uint16_t) * n, sizeof(uint16_t) * n,
        sizeof(float) * n, sizeof(uint16_t) * (k * MODEL_LOD_MAX_LEVELS + 1), sizeof(uint16_t) * (n + 1),
        sizeof(uint8_t) * n,
    };
    uint32_t at[sizeof(sizes) / sizeof(sizes[0])], total = 0;
    for (unsigned i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
        at[i] = total;
        total += ALIGN16(sizes[i]);
    }
    if (mem) {
        ModelInstanceTable *tb = &t->table;
        tb->slot = (ModelInstanceSlot *)(mem + at[0]);
        t->kinds = (ModelInstanceKind *)(mem + at[1]);
        tb->kind = t->kinds;
        t->models = (const Model *(*)[MODEL_LOD_MAX_LEVELS])(mem + at[2]);
        tb->mat_of = (const void **)(mem + at[3]);
        tb->mats = (const void **)(mem + at[4]);
        tb->visible = (uint16_t *)(mem + at[5]);
        tb->far = (uint16_t *)(mem + at[6]);
        tb->key = (float *)(mem + at[7]);
        tb->group = (uint16_t *)(mem + at[8]);
        tb->run_start = (uint16_t *)(mem + at[9]);
        tb->run_group = mem + at[10];
        tb->capacity = (uint16_t)cap;
        tb->kinds = (uint8_t)kinds;
    }
    return total;
}

uint32_t model_instances_bytes(const ModelInstancesDef *def) {
    const ModelInstancesDef d = def ? *def : MODEL_INSTANCES_DEF_DEFAULT;
    if (d.capacity < 1 || d.capacity > 0xFFFF || d.kinds < 1 || d.kinds > MODEL_INSTANCE_KINDS_MAX) return 0;
    return carve(NULL, NULL, d.capacity, d.kinds);
}

bool model_instances_init(ModelInstances *t, const ModelInstancesDef *def) {
    model_instances_free(t);
    const ModelInstancesDef d = def ? *def : MODEL_INSTANCES_DEF_DEFAULT;
    if (d.capacity < 1 || d.capacity > 0xFFFF || d.kinds < 1 || d.kinds > MODEL_INSTANCE_KINDS_MAX) {
        refuse(WHY_DEF, (uint32_t)d.capacity, (uint32_t)d.kinds);
        return false;
    }
    const uint32_t bytes = carve(NULL, NULL, d.capacity, d.kinds);
    uint8_t *mem;
    if (d.memory) {
        if (d.memory_bytes < bytes || ((uintptr_t)d.memory & 15u)) {
            refuse(WHY_MEMORY, d.memory_bytes, bytes);
            return false;
        }
        mem = d.memory;
    } else {
        mem = memalign(16, bytes);
        if (!mem) {
            refuse(WHY_HEAP, bytes, 0);
            return false;
        }
    }
    memset(mem, 0, bytes);
    carve(t, mem, d.capacity, d.kinds);
    t->heap = d.memory ? NULL : mem;
    t->hysteresis = d.hysteresis;
    t->lod = t->cull = t->order = true;
    t->bias = 1.0f;
    return true;
}

static void free_uncached_cb(void *p) { free_uncached(p); }

void model_instances_free(ModelInstances *t) {
    // The block is the CPU's alone; the static matrices are read by frames still queued
    if (t->table.statics) engine_call_after_rdp(free_uncached_cb, t->table.statics);
    free(t->heap);
    *t = MODEL_INSTANCES_EMPTY;
}

static int add_kind(ModelInstances *t, const Model *const *level, int count, const float *ratio) {
    if (!t->table.slot) return -1;
    if (t->kinds_used >= t->table.kinds) {
        refuse(WHY_KINDS, t->table.kinds, 0);
        return -1;
    }
    const int id = t->kinds_used++;
    ModelInstanceKind *k = &t->kinds[id];
    *k = (ModelInstanceKind){0};
    if (count > MODEL_LOD_MAX_LEVELS) count = MODEL_LOD_MAX_LEVELS;
    for (int l = 0; l < count; l++) {
        const Model *m = level[l];
        t->models[id][l] = m;
        k->generation = (uint16_t)(k->generation + model_generation(m));
        if (!m || !m->data) continue;
        if (m->parts > m->translucent_parts) k->opaque |= (uint8_t)(1u << l);
        if (m->translucent_parts) k->translucent |= (uint8_t)(1u << l);
    }
    // Every level is measured by level 0's sphere, so the measure does not
    // change with the level drawn
    if (count > 0 && level[0]) {
        float c[3];
        model_box_center(&level[0]->bounds, c);
        k->centre = (vec3_t){c[0], c[1], c[2]};
        k->radius = sqrtf(model_box_radius2(&level[0]->bounds));
    }
    model_lod_bands_set(&k->bands, count > 0 ? count : 1, ratio ? &ratio[1] : NULL, t->hysteresis);
    model_instances_changed(&t->table);
    return id;
}

int model_instances_add_model(ModelInstances *t, const Model *m) {
    return add_kind(t, &m, 1, NULL);
}

int model_instances_add_chain(ModelInstances *t, const ModelLodChain *c) {
    return add_kind(t, c->level, c->count, c->ratio);
}

static bool ensure_statics(ModelInstances *t) {
    if (t->table.statics) return true;
    const uint32_t bytes = sizeof(T3DMat4FP) * t->table.capacity;
    t->table.statics = malloc_uncached(bytes);
    if (!t->table.statics) refuse(WHY_STATICS, bytes, 0);
    return t->table.statics != NULL;
}

// The instance's matrix and sphere from its transform. The matrix is built
// here, once per change, in Tiny3D's fixed point: the draw copies it
static bool transform(ModelInstances *t, int i, const vec3_t *pos, const vec3_t *rot, const vec3_t *scale) {
    ModelInstanceSlot *s = &t->table.slot[i];
    const ModelInstanceKind *k = &t->kinds[s->kind];
    // The kept choice no longer holds: a static instance may move to the ring
    // (its hold), a moving one has another sphere
    model_instances_changed(&t->table);
    mat4_t f;
    if (rot->x == 0.0f && rot->y == 0.0f && rot->z == 0.0f) {
        f = (mat4_t){{{scale->x, 0.0f, 0.0f, 0.0f}, {0.0f, scale->y, 0.0f, 0.0f}, {0.0f, 0.0f, scale->z, 0.0f},
                      {pos->x, pos->y, pos->z, 1.0f}}};
    } else {
        mat4_from_srt(&f, scale, rot->x, rot->y, rot->z, pos);
    }
    for (int c = 0; c < 4; c++) {
        for (int r = 0; r < 3; r++) {
            if (!(f.m[c][r] < FIXED_RANGE && f.m[c][r] > -FIXED_RANGE)) {
                s->flags |= MODEL_SLOT_BAD;
                refuse(WHY_RANGE, (uint32_t)i, 0);
                return false;
            }
        }
    }
    s->flags &= (uint8_t)~MODEL_SLOT_BAD;
    T3DMat4 m;
    memcpy(&m, &f, sizeof(m));
    t3d_mat4_to_fixed_3x4((T3DMat4FP *)&s->fixed, &m);
    const vec3_t c = k->centre;
    s->centre = (vec3_t){f.m[0][0] * c.x + f.m[1][0] * c.y + f.m[2][0] * c.z + f.m[3][0],
                         f.m[0][1] * c.x + f.m[1][1] * c.y + f.m[2][1] * c.z + f.m[3][1],
                         f.m[0][2] * c.x + f.m[1][2] * c.y + f.m[2][2] * c.z + f.m[3][2]};
    const float sx = fabsf(scale->x), sy = fabsf(scale->y), sz = fabsf(scale->z);
    s->radius = k->radius * (sx > sy ? (sx > sz ? sx : sz) : (sy > sz ? sy : sz));
    s->size2 = s->radius > 0.0f ? 1.0f / (s->radius * s->radius) : 0.0f;
    if (s->flags & MODEL_INSTANCE_STATIC) {
        // A static matrix no frame has read is written at once; one a queued
        // frame may still read waits (the ring meanwhile: model_instances_pick())
        s->flags &= (uint8_t)~MODEL_SLOT_STALE;
        if (s->flags & MODEL_SLOT_USED) {
            s->hold = MODEL_RING_DEPTH;
        } else {
            memcpy(&t->table.statics[i], &s->fixed, sizeof(T3DMat4FP));
        }
    }
    return true;
}

int model_instances_add(ModelInstances *t, const ModelInstanceDef *def) {
    if (!t->table.slot) return -1;
    if (def->kind >= t->kinds_used) {
        refuse(WHY_KIND, def->kind, 0);
        return -1;
    }
    const int i = model_instances_slot_take(&t->table);
    if (i < 0) {
        refuse(WHY_FULL, t->table.capacity, 0);
        return -1;
    }
    ModelInstanceSlot *s = &t->table.slot[i];
    // Whether a frame has read this slot's static matrix survives a remove
    s->flags |= (uint8_t)(def->flags & (MODEL_INSTANCE_STATIC | MODEL_INSTANCE_HIDDEN));
    s->kind = def->kind;
    s->level = MODEL_LOD_NONE;
    s->hold = 0;
    if ((s->flags & MODEL_INSTANCE_STATIC) && !ensure_statics(t)) s->flags &= (uint8_t)~MODEL_INSTANCE_STATIC;
    transform(t, i, &def->position, &def->rotation, &def->scale);
    return i;
}

static ModelInstanceSlot *slot_in_use(ModelInstances *t, int index) {
    if (!t->table.slot || index < 0 || index >= t->table.count) return NULL;
    ModelInstanceSlot *s = &t->table.slot[index];
    return (s->flags & MODEL_SLOT_FREE) ? NULL : s;
}

bool model_instances_set(ModelInstances *t, int index, const vec3_t *pos, const vec3_t *rot, const vec3_t *scale) {
    return slot_in_use(t, index) && transform(t, index, pos, rot, scale);
}

void model_instances_show(ModelInstances *t, int index, bool shown) {
    ModelInstanceSlot *s = slot_in_use(t, index);
    if (!s) return;
    s->flags = (uint8_t)(shown ? s->flags & ~MODEL_INSTANCE_HIDDEN : s->flags | MODEL_INSTANCE_HIDDEN);
    model_instances_changed(&t->table);
}

void model_instances_remove(ModelInstances *t, int index) {
    if (slot_in_use(t, index)) model_instances_slot_release(&t->table, index);
}

void model_instances_reset_levels(ModelInstances *t) {
    for (int i = 0; i < t->table.count; i++) t->table.slot[i].level = MODEL_LOD_NONE;
    model_instances_changed(&t->table);
}

// --- The frame ------------------------------------------------------------------------

void model_instances_select(ModelInstances *t, const Camera *cam) {
    ModelInstanceTable *tb = &t->table;
    if (!tb->slot) return;
    model_frame_sync();
    const uint32_t frame = model_pass_state.frame;
    if (tb->chosen && t->frame == frame && t->cam == cam) return;
#if ENGINE_DEBUG
    // Its kinds note which levels have opaque and translucent parts as they
    // were when each was added (model_set_material()). A level freed since
    // (before its table: it draws nothing) is not a change of materials
    for (int k = 0; k < t->kinds_used; k++) {
        uint16_t g = 0;
        bool loaded = true;
        for (int l = 0; l < MODEL_LOD_MAX_LEVELS; l++) {
            const Model *m = t->models[k][l];
            loaded &= !m || m->data != NULL;
            g = (uint16_t)(g + model_generation(m));
        }
        if (loaded && g != t->kinds[k].generation) model_table_stale("model_instances_select");
    }
#endif
    t->stats = (ModelInstanceStats){0};
    memset(tb->group, 0, sizeof(uint16_t) * (tb->kinds * MODEL_LOD_MAX_LEVELS + 1u));
    // A second choice in one frame (another camera, a change of the table)
    // does not count the holds down again
    tb->new_frame = !t->seen || t->frame != frame;
    tb->scale = t->lod ? t->bias * t->bias : 0.0f;
    tb->cull = t->cull;
    t->visible = (uint16_t)model_instances_pick(tb, cam, &t->stats);
    for (int g = 0; g < tb->kinds * MODEL_LOD_MAX_LEVELS; g++)
        t->stats.at_level[g % MODEL_LOD_MAX_LEVELS] = (uint16_t)(t->stats.at_level[g % MODEL_LOD_MAX_LEVELS] +
                                                                 tb->group[g + 1]);
    tb->chosen = t->seen = true;
    t->placed = t->sorted = false;
    t->frame = frame;
    t->cam = cam;
}

// This frame's choice, then the matrices: the ring's slots for the moving
// instances in one call (as many as the frame has left), the plan (a short
// ring takes the moving instances it cannot hold out of the groups, cold),
// the placement (a placed loop)
static void prepare(ModelInstances *t, const Camera *cam) {
    model_instances_select(t, cam);
    if (t->placed) return;
    ModelInstanceTable *tb = &t->table;
    int take = 0;
    if (tb->moving) {
        ModelStats ms;
        model_stats(&ms);
        const int left = MODEL_FRAME_MATRICES - ms.matrices;
        take = tb->moving < left ? tb->moving : left;
    }
    T3DMat4FP *ring = take > 0 ? model_frame_matrices(take) : NULL;
    tb->ring = (ModelMatrixFP *)ring;
    tb->ring_n = (uint16_t)(ring ? take : 0);
    if (tb->ring_n < tb->moving) refuse(WHY_SHORT, tb->moving, tb->ring_n);
    const int n = model_instances_plan(tb, t->visible, t->order);
    const int kept = model_instances_place(tb, n, &t->stats);
    t->stats.dropped = (uint16_t)(tb->dropped + (n - kept));
    t->stats.visible = (uint16_t)kept;
    t->visible = (uint16_t)kept;
    t->placed = true;
}

// The opaque parts: one model_draw_batch() per run of one kind and level
MODEL_HOT_LOOP static int instances_draw_runs(ModelInstances *t) {
    const ModelInstanceTable *tb = &t->table;
    int batches = 0;
    for (int r = 0; r < tb->runs; r++) {
        const unsigned group = tb->run_group[r], kind = group / MODEL_LOD_MAX_LEVELS,
                       level = group % MODEL_LOD_MAX_LEVELS;
        if (kind >= tb->kinds || !(tb->kind[kind].opaque & (1u << level))) continue;
        const int start = tb->run_start[r];
        model_draw_batch(t->models[kind][level], &tb->mats[start], tb->run_start[r + 1] - start, false);
        batches++;
    }
    return batches;
}

// The draws need an open pass (model_draw_batch() does not check); outside
// one nothing is chosen, placed or drawn, as model_draw()'s refusal
static bool in_pass(void) {
    model_frame_sync();
    if (!model_pass_state.open) model_refuse(MODEL_WHY_NO_PASS);
    return model_pass_state.open;
}

int model_instances_draw(ModelInstances *t, const Camera *cam) {
    if (!t->table.slot || !in_pass()) return 0;
    prepare(t, cam);
    const uint32_t tris = model_pass_state.triangles;
    t->stats.batches = (uint16_t)instances_draw_runs(t);
    t->stats.triangles += model_pass_state.triangles - tris;
    return t->visible;
}

// The translucent parts, farthest first, one draw each. Not marked, like the
// rest of the translucent path (model_select_far_first()): few objects, each
// a blended fill
static int draw_far(ModelInstances *t, int n) {
    const ModelInstanceTable *tb = &t->table;
    int drawn = 0;
    for (int k = 0; k < n; k++) {
        const uint16_t i = tb->far[k];
        const void *const *m = &tb->mat_of[i];
        if (!*m || !model_instances_drawable(tb, i)) continue;
        const ModelInstanceSlot *s = &tb->slot[i];
        if (!(tb->kind[s->kind].translucent & (1u << s->level))) continue;
        model_draw_batch(t->models[s->kind][s->level], m, 1, true);
        drawn++;
    }
    return drawn;
}

int model_instances_draw_translucent(ModelInstances *t, const Camera *cam) {
    if (!t->table.slot || !in_pass()) return 0;
    prepare(t, cam);
    if (!t->sorted) {
        model_select_far_first(t->table.far, t->table.key, t->stats.translucent);
        t->sorted = true;
    }
    const uint32_t tris = model_pass_state.triangles;
    const int drawn = draw_far(t, t->stats.translucent);
    t->stats.triangles += model_pass_state.triangles - tris;
    return drawn;
}

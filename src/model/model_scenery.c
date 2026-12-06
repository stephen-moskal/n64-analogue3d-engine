// Scenery: one large model drawn by part (model_scenery.h, docs/MODELS.md
// section 12, docs/LARGE_SCENES.md). The table and the per-frame choice are
// model_select.c's pure arithmetic; this file reads the loaded model into it,
// places the model, and draws the lists. Cold code but for the choice
// (model_scenery_pick(), MODEL_HOT_LOOP): a build once per load, a select and
// one or two draws per frame.

#include "model_scenery.h"
#include "model_internal.h"
#include "../debug/engine_debug.h"
#include <malloc.h>
#include <string.h>

#define ALIGN16(x) (((x) + 15u) & ~15u)
// A matrix element Tiny3D's 16.16 fixed point holds (t3d_mat4_to_fixed_3x4()
// converts with a float-to-integer conversion, which traps past it)
#define FIXED_RANGE 32767.0f

// The refusals, each logged once
enum { WHY_EMPTY, WHY_RANGE, WHY_HEAP, WHY_MEMORY, WHY_COUNT };

static void refuse(int why, const ModelSceneryDef *def, uint32_t bytes) {
#if ENGINE_DEBUG
    static bool logged[WHY_COUNT];
    if (logged[why]) return;
    logged[why] = true;
    switch (why) {
    case WHY_EMPTY:
        ENGINE_LOG("model_scenery_build: an empty model (its load failed?): an empty scenery (logged once)\n");
        break;
    case WHY_RANGE:
        ENGINE_LOG("model_scenery_build: the placement puts a matrix element out of Tiny3D's range "
                   "(+-32,767): an empty scenery (logged once)\n");
        break;
    case WHY_HEAP:
        ENGINE_LOG("model_scenery_build: no heap for its table (%u bytes): an empty scenery (logged once)\n",
                   (unsigned)bytes);
        break;
    case WHY_MEMORY:
        ENGINE_LOG("model_scenery_build: def->memory holds %u bytes or is not 16-byte aligned; the table needs %u "
                   "(model_scenery_bytes()): an empty scenery (logged once)\n",
                   (unsigned)def->memory_bytes, (unsigned)bytes);
        break;
    }
#else
    (void)why;
    (void)def;
    (void)bytes;
#endif
}

// The parts named as a level 1 (the objects' bound) and the translucent ones
static void count_parts(const Model *m, int *level1, int *translucent) {
    *level1 = *translucent = 0;
    for (int i = 0; i < m->parts; i++) {
        *level1 += model_lod_name_level(model_part_name(m, i), NULL) == 1;
        *translucent += model_part_translucent(m, i);
    }
}

// The table's arrays, in one block: parts, objects, the list, the keys
static uint32_t table_bytes(int parts, int level1, int translucent) {
    return ALIGN16(sizeof(ModelSceneryPart) * (uint32_t)parts) +
           ALIGN16(sizeof(ModelSceneryObject) * (uint32_t)level1) +
           ALIGN16(sizeof(uint16_t) * (uint32_t)parts) + sizeof(float) * (uint32_t)translucent;
}

uint32_t model_scenery_bytes(const Model *m) {
    int level1, translucent;
    count_parts(m, &level1, &translucent);
    return m->data ? table_bytes(m->parts, level1, translucent) : 0;
}

static void table_carve(ModelSceneryTable *t, uint8_t *mem, int parts, int level1) {
    t->part = (ModelSceneryPart *)mem;
    mem += ALIGN16(sizeof(ModelSceneryPart) * (uint32_t)parts);
    t->object = (ModelSceneryObject *)mem;
    mem += ALIGN16(sizeof(ModelSceneryObject) * (uint32_t)level1);
    t->list = (uint16_t *)mem;
    mem += ALIGN16(sizeof(uint16_t) * (uint32_t)parts);
    t->key = (float *)mem;
}

static bool is_identity_placement(const ModelSceneryDef *d) {
    return d->position.x == 0.0f && d->position.y == 0.0f && d->position.z == 0.0f && d->rotation.x == 0.0f &&
           d->rotation.y == 0.0f && d->rotation.z == 0.0f && d->scale.x == 1.0f && d->scale.y == 1.0f &&
           d->scale.z == 1.0f;
}

bool model_scenery_build(ModelScenery *s, const Model *m, const ModelSceneryDef *def) {
    model_scenery_free(s);
    const ModelSceneryDef d = def ? *def : MODEL_SCENERY_DEF_DEFAULT;
    if (!m->data || m->parts == 0) {
        refuse(WHY_EMPTY, &d, 0);
        return false;
    }
    // The placement: the model's units are the world's unless the def says otherwise
    mat4_t place;
    const bool identity = is_identity_placement(&d);
    if (!identity) {
        mat4_from_srt(&place, &d.scale, d.rotation.x, d.rotation.y, d.rotation.z, &d.position);
        for (int c = 0; c < 4; c++) {
            for (int r = 0; r < 3; r++) {
                const float v = place.m[c][r];
                if (!(v < FIXED_RANGE && v > -FIXED_RANGE)) {
                    refuse(WHY_RANGE, &d, 0);
                    return false;
                }
            }
        }
    }
    int level1, translucent;
    count_parts(m, &level1, &translucent);
    const uint32_t bytes = table_bytes(m->parts, level1, translucent);
    uint8_t *mem = NULL;
    if (d.memory) {
        if (d.memory_bytes < bytes || ((uintptr_t)d.memory & 15u)) {
            refuse(WHY_MEMORY, &d, bytes);
            return false;
        }
        mem = d.memory;
    } else {
        mem = memalign(16, bytes);
    }
    ModelSceneryIn *in = mem ? malloc(sizeof(ModelSceneryIn) * m->parts) : NULL;
    T3DMat4FP *matrix = in ? model_matrix_alloc() : NULL;
    if (!matrix) {
        if (mem && !d.memory) free(mem);
        free(in);
        refuse(WHY_HEAP, &d, bytes);
        return false;
    }
    if (!identity) model_matrix_srt(matrix, &d.scale, &d.rotation, &d.position);

    // The parts as the planner reads them: their boxes in the world
    for (int i = 0; i < m->parts; i++) {
        ModelBox box;
        model_part_bounds(m, i, &box);
        const int mat = model_part_material(m, i), tris = model_part_triangles(m, i);
        in[i] = (ModelSceneryIn){
            .name = model_part_name(m, i), .box = identity ? box : model_box_transform(&box, place.m),
            .material = (int16_t)mat, .triangles = (uint16_t)(tris > 0xFFFF ? 0xFFFF : tris),
            .translucent = model_part_translucent(m, i),
            .decal = mat >= 0 && model_mat_opaque_decal(m->data->mat[mat].mat),
        };
    }
    table_carve(&s->table, mem, m->parts, level1);
    ModelSceneryPlan plan;
    model_scenery_plan(&s->table, in, m->parts, d.rules, d.rules ? d.rule_count : 0, d.lod_ratio, d.hysteresis,
                       &plan);
    free(in);
    ENGINE_LOG("SCENERY,parts=%d,opaque=%d,translucent=%d,objects=%d,ruled=%d,unpaired=%d,skipped=%d,suspect=%d,"
               "bytes=%u\n", m->parts, plan.opaque, plan.translucent, plan.objects, plan.ruled, plan.unpaired,
               plan.skipped, plan.suspect, (unsigned)bytes);
    s->model = m;
    s->generation = model_generation(m);
    s->matrix = matrix;
    s->heap = d.memory ? NULL : mem;
    s->lod = true;
    s->cull = true;
    s->bias = 1.0f;
    return true;
}

void model_scenery_free(ModelScenery *s) {
    // The table is the CPU's alone; the matrix is read by frames still queued
    free(s->heap);
    model_matrix_free(s->matrix);
    *s = MODEL_SCENERY_EMPTY;
}

void model_scenery_select(ModelScenery *s, const Camera *cam) {
    if (!s->table.part) return;
    model_frame_sync();
    const uint32_t frame = model_pass_state.frame;
    if (s->selected && s->frame == frame && s->cam == cam) return;
#if ENGINE_DEBUG
    // Its lists split the parts as they were at the build (model_set_material())
    if (s->model->data && model_generation(s->model) != s->generation) model_table_stale("model_scenery_select");
#endif
    s->stats = (ModelSceneryStats){0};
    s->table.scale = s->lod ? s->bias * s->bias : 0.0f;
    s->table.cull = s->cull;
    model_scenery_pick(&s->table, cam, &s->stats);
    model_scenery_far_first(&s->table, cam, s->stats.translucent);
    s->selected = true;
    s->frame = frame;
    s->cam = cam;
}

// The draws need an open pass; outside one nothing is chosen or drawn, as
// model_draw()'s refusal (logged once)
static bool in_pass(void) {
    model_frame_sync();
    if (!model_pass_state.open) model_refuse(MODEL_WHY_NO_PASS);
    return model_pass_state.open;
}

int model_scenery_draw(ModelScenery *s, const Camera *cam) {
    if (!s->table.part || !in_pass()) return 0;
    model_scenery_select(s, cam);
    const int n = s->stats.opaque;
    if (n) model_draw_part_list(s->model, s->table.list, n, s->matrix);
    return n;
}

int model_scenery_draw_translucent(ModelScenery *s, const Camera *cam) {
    if (!s->table.part || !in_pass()) return 0;
    model_scenery_select(s, cam);
    const int n = s->stats.translucent;
    if (n) model_draw_part_list(s->model, s->table.list + s->table.opaque_parts, n, s->matrix);
    return n;
}

void model_scenery_reset_levels(ModelScenery *s) {
    if (s->table.object) model_scenery_forget_levels(&s->table);
    s->selected = false;
}

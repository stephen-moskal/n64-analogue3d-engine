// Parts a model loads but never draws (model_parts.h; docs/MODELS.md, "Parts
// that are not drawn"). Every drawing call of the module walks the part
// table up to ModelData.part_count (model.h's Model.parts): hiding a part
// moves it behind that count, where no draw, scenery or instance table looks,
// and lowers the count. Nothing per frame changes, so no marked code does
// (model_hot.h): the drawing loops run as they did over fewer parts. The
// hidden parts stay in the table, after the drawn ones, with their blocks
// (t3d_model_free() frees those through the objects, whatever the count).

// For size, not speed, as the module's other files (the Makefile's -Os)
#include "model_parts.h"
#include "model_shapes.h"
#include "model_internal.h"
#include "../debug/engine_debug.h"
#include <stdlib.h>

// Every part of the file: the drawn ones and the hidden ones after them. The
// table has one entry per object of the file (model_load() counted them so)
static int all_parts(const ModelData *d) {
    int n = 0;
    for (uint32_t i = 0; i < d->t3d->chunkCount; i++) n += d->t3d->chunkOffsets[i].type == T3D_CHUNK_TYPE_OBJECT;
    return n;
}

int model_hidden_parts(const Model *m) {
    return m->data ? all_parts(m->data) - m->data->part_count : 0;
}

static bool hidden_by(const ModelPart *p, const char *prefix) {
    return model_name_has_prefix(p->obj->name, prefix);
}

int model_hide_parts(Model *m, const char *prefix) {
    ModelData *d = m->data;
    if (!d || !prefix) return 0;
    // Drawn parts first in their order, the newly hidden ones after them (in
    // front of those hidden before): model_shapes.h's stable partition
    // (host-tested), over a flag per drawn part
    const int drawn = d->part_count;
    if (drawn == 0) return 0;
    uint8_t *hide = malloc((size_t)drawn);
    if (!hide) {
        ENGINE_LOG("model_hide_parts: no heap for %d flags: nothing hidden\n", drawn);
        return 0;
    }
    int matched = 0;
    for (int i = 0; i < drawn; i++) matched += (hide[i] = hidden_by(&d->part[i], prefix));
    const int kept = matched ? model_partition_shown(d->part, sizeof(ModelPart), hide, drawn) : drawn;
    free(hide);
    const int hidden = drawn - kept;
    if (!hidden) return 0;
    // Tables built from the model hold part indices and which parts were
    // translucent: their next selection logs that they are stale
    d->generation++;
    d->part_count = (uint16_t)kept;
    // The model's figures: those of the parts still drawn
    m->parts = (uint16_t)kept;
    m->translucent_parts = 0;
    m->triangles = 0;
    m->vertices = 0;
    ModelBox all = {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}};
    for (int i = 0; i < kept; i++) {
        const ModelPart *p = &d->part[i];
        m->translucent_parts += p->translucent;
        m->triangles += p->obj->triCount;
        m->vertices += p->vertices;
        const ModelBox b = model_box_from_s16(p->obj->aabbMin, p->obj->aabbMax);
        for (int k = 0; k < 3; k++) {
            all.min[k] = (i == 0 || b.min[k] < all.min[k]) ? b.min[k] : all.min[k];
            all.max[k] = (i == 0 || b.max[k] > all.max[k]) ? b.max[k] : all.max[k];
        }
    }
    m->bounds = all;
    ENGINE_LOG("MODEL_HIDE,prefix=%s,hidden=%d,drawn=%d,tris=%lu\n", prefix, hidden, kept,
               (unsigned long)m->triangles);
    return hidden;
}

int model_part_next(const Model *m, const char *prefix, int from) {
    const ModelData *d = m->data;
    if (!d || !prefix) return -1;
    const int n = all_parts(d);
    for (int i = from < 0 ? 0 : from; i < n; i++) {
        if (hidden_by(&d->part[i], prefix)) return i;
    }
    return -1;
}

static const ModelPart *any_part(const Model *m, int part) {
    return (m->data && part >= 0 && part < all_parts(m->data)) ? &m->data->part[part] : NULL;
}

bool model_part_box(const Model *m, int part, ModelBox *out) {
    const ModelPart *p = any_part(m, part);
    *out = p ? model_box_from_s16(p->obj->aabbMin, p->obj->aabbMax) : (ModelBox){0};
    return p != NULL;
}

const char *model_part_label(const Model *m, int part) {
    const ModelPart *p = any_part(m, part);
    return (p && p->obj->name) ? p->obj->name : "";
}

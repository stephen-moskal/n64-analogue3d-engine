// The scenery's choice per frame (model_select.h, model_scenery_pick()): a
// placed choosing loop (MODEL_HOT_SELECT_LOOP) in a file of its own, so that a game that
// draws no scenery links none of it (the marked code of one file is one
// section, linked whole or not at all). Pure: host-tested in
// tests/host/test_model_select.c.

#include "model_select.h"

MODEL_HOT_SELECT_LOOP void model_scenery_pick(ModelSceneryTable *t, const Camera *cam, ModelSceneryStats *stats) {
    ModelLodEye e = {.eye = cam->position, .scale = t->scale};
    const bool cull = t->cull;
    for (int o = 0; o < t->objects; o++) {
        ModelSceneryObject *ob = &t->object[o];
        const int level = model_lod_choose(&ob->bands, &ob->at, &e, ob->level);
        ob->level = (uint8_t)level;
        stats->objects_at[level]++;
    }
    uint16_t *opaque = t->list, *translucent = t->list + t->opaque_parts;
    int no = 0, nt = 0;
    for (int i = 0; i < t->parts; i++) {
        const ModelSceneryPart *p = &t->part[i];
        // A part of an object with levels is drawn at its object's level only;
        // a part drawn always has level 0 (NONE: never, a level after a gap)
        const int want = p->object == MODEL_SCENERY_ALWAYS ? 0 : t->object[p->object].level;
        if (p->level != want) continue;
        if (cull && !camera_sphere_visible(cam, &p->centre, p->radius)) {
            stats->culled++;
            continue;
        }
        stats->triangles += p->triangles;
        if (!p->translucent) opaque[no++] = p->part;
        else translucent[nt++] = (uint16_t)i;                     // the table's: model_scenery_far_first()
    }
    stats->opaque = (uint16_t)no;
    stats->translucent = (uint16_t)nt;
}

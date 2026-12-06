// The instance tables' choice and placement per frame (model_select.h:
// model_instances_pick(), model_instances_place()): placed loops
// (MODEL_HOT_SELECT_LOOP the choice, MODEL_HOT_LOOP the placement) in a file of their own, so that a game without instance
// tables links none of them (the marked code of one file is one section,
// linked whole or not at all). Pure: host-tested in
// tests/host/test_model_select.c.

#include "model_select.h"

MODEL_HOT_SELECT_LOOP int model_instances_pick(ModelInstanceTable *t, const Camera *cam, ModelInstanceStats *stats) {
    ModelLodEye e = {.eye = cam->position};
    const bool cull = t->cull, new_frame = t->new_frame;
    int n = 0, nt = 0, mv = 0, culled = 0;
    for (int i = 0; i < t->count; i++) {
        ModelInstanceSlot *s = &t->slot[i];
        if (s->flags & (MODEL_SLOT_FREE | MODEL_INSTANCE_HIDDEN | MODEL_SLOT_BAD)) continue;
        // A moved static instance draws from the ring until no queued frame
        // can read its old static matrix; then that matrix may be written
        if (new_frame && s->hold && --s->hold == 0) s->flags |= MODEL_SLOT_STALE;
        if (cull && !camera_sphere_visible(cam, &s->centre, s->radius)) {
            culled++;
            continue;
        }
        const ModelInstanceKind *k = &t->kind[s->kind];
        e.scale = t->scale * s->size2;                          // multiples of its radius
        const int level = model_lod_choose(&k->bands, &s->centre, &e, s->level);
        const float d2 = e.d2;
        s->level = (uint8_t)level;
        const unsigned bit = 1u << level;
        if (!((k->opaque | k->translucent) & bit)) continue;       // a level with nothing to draw
        t->visible[n++] = (uint16_t)i;
        t->group[s->kind * MODEL_LOD_MAX_LEVELS + level + 1]++;
        if (k->translucent & bit) {
            t->far[nt] = (uint16_t)i;
            t->key[nt++] = d2;
        }
        mv += model_instances_on_ring(s);
    }
    stats->visible = (uint16_t)n;
    stats->translucent = (uint16_t)nt;
    stats->culled = (uint16_t)culled;
    t->moving = (uint16_t)mv;
    return n;
}

MODEL_HOT_LOOP int model_instances_place(ModelInstanceTable *t, int n, ModelInstanceStats *stats) {
    const bool ordered = t->ordered;
    int kept = 0, r = 0;
    for (int k = 0; k < n; k++) {
        const uint16_t i = t->visible[k];
        t->mat_of[i] = NULL;
        // Only what the choice can have given: a slot changed since (removed,
        // taken again, hidden) indexes nothing
        if (!model_instances_drawable(t, i)) continue;
        ModelInstanceSlot *s = &t->slot[i];
        const bool ring = model_instances_on_ring(s);
        if (ring ? r >= t->ring_n : !t->statics) continue;         // no matrix for it
        const int g = model_instances_group(t, i);
        const int at = ordered ? t->group[g] : kept;
        if (at >= n) continue;                                      // past the plan's places
        if (ordered) t->group[g] = (uint16_t)(at + 1);
        else t->run_group[at] = (uint8_t)g;                         // a run each (the plan set the starts)
        kept++;
        ModelMatrixFP *dst;
        bool copy = true;
        if (ring) {
            dst = &t->ring[r++];
        } else {
            copy = s->flags & MODEL_SLOT_STALE;
            s->flags = (uint8_t)((s->flags & ~MODEL_SLOT_STALE) | MODEL_SLOT_USED);
            dst = &t->statics[i];
        }
        t->mat_of[i] = t->mats[at] = dst;
        if (!copy) continue;
        // Eight stores, not a memcpy() call (a library call per instance
        // outside the placed block would undo it)
        uint64_t *d = dst->w;
        const uint64_t *src = s->fixed.w;
        d[0] = src[0];
        d[1] = src[1];
        d[2] = src[2];
        d[3] = src[3];
        d[4] = src[4];
        d[5] = src[5];
        d[6] = src[6];
        d[7] = src[7];
    }
    if (!ordered) t->runs = (uint16_t)kept;
    stats->moving = (uint16_t)r;
    return kept;
}

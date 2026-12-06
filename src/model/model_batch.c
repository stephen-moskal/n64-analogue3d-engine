// Many copies of one model in one draw (model_internal.h: model_draw_batch()),
// the instance tables' draw (model_instances.c). A placed loop in a file of
// its own, so that a game without instance tables links none of it (the
// marked code of one file is one section, linked whole or not at all).

// For size, not speed, as the module's other files (the Makefile's -Os)
#include "model_internal.h"

// draw_parts() for count copies at once: part by part, each material's block
// run once for all of them, each copy's matrix set over the pass's (Tiny3D's
// push_pos and set: no push and pop per copy). Opaque parts, or translucent
// ones (one copy at a time, farthest first, from the caller). Per copy and
// part: a matrix set and the part's block; a copy without a matrix (NULL) is
// skipped. The caller has checked the pass, synced the frame and that m has
// parts of the kind asked for (model_instances.c: a run's kind and level have
// such parts); a model freed since (before the table that draws it) draws
// nothing
MODEL_HOT_LOOP void model_draw_batch(const Model *m, const void *const *matrices, int count, bool translucent) {
    const ModelData *d = m->data;
    if (!d) return;
    int copies = 0;
    for (int k = 0; k < count; k++) copies += matrices[k] != NULL;
    if (!copies) return;
    const unsigned extra = model_draw_extra_mask();
    t3d_matrix_push_pos(1);
    rdpq_mode_push();
    int last = -1;
    unsigned state = 0;
    uint32_t tris = 0, verts = 0;
    for (int i = 0; i < d->part_count; i++) {
        const ModelPart *p = &d->part[i];
        if (p->translucent != translucent) continue;
        if (p->mat != last && p->mat != NO_MATERIAL) {
            // As draw_parts(): the block, or the cold change for a material
            // that needs more (a scroll, the fog after a fogless material)
            const ModelMat *mm = &d->mat[p->mat];
            if ((state & MODEL_DRAW_FOG_OFF) || (mm->extra & extra)) state = batch_material_extra(d, mm, state);
            else rspq_block_run(mm->block);
            last = p->mat;
        }
        for (int k = 0; k < count; k++) {
            const T3DMat4FP *mtx = matrices[k];
            if (!mtx) continue;
            t3d_matrix_set(mtx, true);
            rspq_block_run(p->block);
        }
        tris += p->obj->triCount;
        verts += p->vertices;
    }
    if (state & MODEL_DRAW_FOG_OFF) rspq_block_run(d->fog_on);
    rdpq_mode_pop();
    t3d_state_set_drawflags((enum T3DDrawFlags)model_pass_state.drawflags);
    if ((state & MODEL_DRAW_OFFSET) || d->vertex_fx) t3d_state_set_vertex_fx(T3D_VERTEX_FX_NONE, 0, 0);
    t3d_matrix_pop(1);
    model_pass_state.triangles += tris * (uint32_t)copies;
    model_pass_state.vertices += verts * (uint32_t)copies;
    model_pass_state.draws++;
}

// Scene objects that draw a model (model.h, "Scene objects that draw a
// model"; docs/MODELS.md): the on_draw callback MODEL_OBJECT() sets, and the
// batch a scene's pass draws their opaque parts with. A SceneObject keeps its
// 80 bytes: the model is its data, the transform its own fields.

// For size, not speed: the module is cold code (a few calls per pass and
// model), and -Os keeps it within its static-RAM budget (docs/MODELS.md,
// "Costs": about 9 KB of code against 12 KB at -O2). Its functions lose the
// 32-byte alignment libdragon's backtrace uses as a last hint for a leaf
// function without symbols (debug builds have the symbol table)
#include "model_internal.h"

// The objects the last batch drew: their callbacks in that frame draw only
// what the batch left, the translucent parts
static const SceneObject *batch_objects;
static int                batch_count;
static uint32_t           batch_frame;

MODEL_HOT static bool is_model_object(const SceneObject *obj) {
    const Model *m = obj->data;
    return obj->visible && obj->on_draw == model_object_draw && m && m->data;
}

MODEL_HOT static bool has_opaque(const SceneObject *obj) {
    const Model *m = obj->data;
    return is_model_object(obj) && m->parts > m->translucent_parts;
}

// The object's model matrix in slot: scale and position alone when it is not
// turned (half the builder's cost)
MODEL_HOT static void object_matrix(T3DMat4FP *slot, const SceneObject *obj) {
    if (obj->rotation.x == 0.0f && obj->rotation.y == 0.0f && obj->rotation.z == 0.0f)
        model_matrix_st(slot, &obj->scale, &obj->position);
    else
        model_matrix_srt(slot, &obj->scale, &obj->rotation, &obj->position);
}

MODEL_HOT_LOOP int model_draw_objects(const Scene *scene) {
    model_frame_sync();
    if (!model_pass_state.open) {
        model_refuse(MODEL_WHY_NO_PASS);
        return 0;
    }
    const int count = scene->object_count < SCENE_MAX_OBJECTS ? scene->object_count : SCENE_MAX_OBJECTS;
    int n = 0;
    for (int i = 0; i < count; i++) n += has_opaque(&scene->objects[i]);
    if (n == 0) return 0;
    // One slot per object, taken together
    T3DMat4FP *slots = model_frame_matrices(n);
    if (!slots) return 0;
    int k = 0;
    for (int i = 0; i < count && k < n; i++) {
        const SceneObject *obj = &scene->objects[i];
        if (!has_opaque(obj)) continue;
        object_matrix(&slots[k], obj);
        model_draw(obj->data, &slots[k++]);
    }
    batch_objects = scene->objects;
    batch_count = count;
    batch_frame = model_pass_state.frame;
    return n;
}

MODEL_HOT void model_object_draw(SceneObject *obj, const Camera *cam, const LightConfig *light) {
    if (!is_model_object(obj)) return;
    const Model *m = obj->data;
    model_frame_sync();
    const bool batched = batch_frame == model_pass_state.frame && obj >= batch_objects &&
                         obj < batch_objects + batch_count;
    if (batched && m->translucent_parts == 0) return;
    // What the scene's pass did not draw, in a pass of its own (or in the pass
    // a custom draw left open around the call): the whole model, or after the
    // batch its translucent parts (the engine calls an object flagged
    // SCENE_OBJ_TRANSLUCENT after every opaque one, back to front). Its own
    // pass repeats the options of the frame's last pass and whether that was
    // unlit, so an object looks as the scene's pass drew it; the defaults when
    // the frame has begun none
    const bool own = !model_pass_state.open;
    if (own) {
        if (!batched) model_refuse(MODEL_WHY_PASS_ALONE);
        const ModelPassState *p = &model_pass_state;
        const ModelPassOpts opts = p->frame_pass ? p->frame_opts : MODEL_PASS_OPTS_DEFAULT;
        if (!model_pass_begin_ex(cam, (p->frame_pass && p->frame_unlit) ? NULL : light, &opts)) return;
    }
    T3DMat4FP *slot = model_frame_matrix();
    if (slot) {
        object_matrix(slot, obj);
        if (!batched) model_draw(m, slot);
        model_draw_translucent(m, slot);
    }
    if (own) model_pass_end();
}

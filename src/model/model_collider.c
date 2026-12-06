// Colliders from a model's parts (model_collider.h; docs/MODELS.md, "Colliders
// from a model's parts"). Cold code: the shapes come from model_shapes.h
// (pure, host-tested), the colliders from collision.h.

// For size, not speed, as the module's other files (the Makefile's -Os)
#include "model_collider.h"
#include "../debug/engine_debug.h"

static int add_one(CollisionWorld *world, const ModelBox *box, const mat4_t *placement, const ModelColliderDef *d) {
    ColliderAABB b;
    ColliderSphere s;
    const ModelColliderShape kind = model_box_collider(box, placement->m, (ModelColliderShape)d->shape, &b, &s);
    const int h = kind == MODEL_COLLIDER_SPHERE
                ? collision_add_sphere(world, s.center, s.radius, d->layer, d->mask, d->userdata)
                : collision_add_aabb(world, b.min, b.max, d->layer, d->mask, d->userdata);
    if (h >= 0) {
        if (d->is_static) collision_set_static(world, h, true);
        if (d->is_trigger) collision_set_trigger(world, h, true);
    }
    return h;
}

// Why nothing was added, logged once per reason (debug builds)
enum { WHY_EMPTY, WHY_PART, WHY_PREFIX, WHY_COUNT };

static void log_none(int why, const ModelColliderDef *d) {
#if ENGINE_DEBUG
    static bool logged[WHY_COUNT];
    if (logged[why]) return;
    logged[why] = true;
    static const char *const what[WHY_COUNT] = {
        "the model is empty (not loaded, or its load failed)", "the part index is out of range",
        "no part, drawn or hidden, has a name starting with the prefix",
    };
    ENGINE_LOG("model_colliders_add: %s (part %d, prefix \"%s\"): nothing added (logged once)\n", what[why], d->part,
               d->prefix ? d->prefix : "");
#else
    (void)why;
    (void)d;
#endif
}

// Fewer added than the prefix matched: max_handles or a full world (debug
// builds, once per reason)
static void log_short(int added, int matched, bool full, int max_handles, const ModelColliderDef *d) {
#if ENGINE_DEBUG
    static bool logged[2];
    if (logged[full]) return;
    logged[full] = true;
    if (full)
        ENGINE_LOG("model_colliders_add: %d of %d colliders added for prefix \"%s\": the collision world is full "
                   "(COLLISION_MAX_COLLIDERS) (logged once)\n", added, matched, d->prefix);
    else
        ENGINE_LOG("model_colliders_add: %d of %d colliders added for prefix \"%s\": max_handles (%d) reached "
                   "(logged once)\n", added, matched, d->prefix, max_handles);
#else
    (void)added;
    (void)matched;
    (void)full;
    (void)max_handles;
    (void)d;
#endif
}

int model_colliders_add(CollisionWorld *world, const Model *m, const mat4_t *placement,
                        const ModelColliderDef *def, int *handles, int max_handles) {
    const ModelColliderDef d = def ? *def : MODEL_COLLIDER_DEF();
    // Every handle the caller gets back is a collider or -1: removing them
    // all is safe whatever was added (an empty model, a full world)
    for (int i = 0; handles && i < max_handles; i++) handles[i] = -1;
    if (!world || !placement || max_handles < 1) return 0;
    if (!m || !m->data) {
        log_none(WHY_EMPTY, &d);
        return 0;
    }
    ModelBox box;
    if (!d.prefix) {
        if (d.part == MODEL_COLLIDER_WHOLE) {
            box = m->bounds;
        } else if (!model_part_box(m, d.part, &box)) {
            log_none(WHY_PART, &d);
            return 0;
        }
        const int h = add_one(world, &box, placement, &d);
        if (h < 0) return 0;            // the world is full (logged by collision.c)
        if (handles) handles[0] = h;
        return 1;
    }
    int n = 0, matched = 0;
    bool full = false;
    for (int p = model_part_next(m, d.prefix, 0); p >= 0; p = model_part_next(m, d.prefix, p + 1)) {
        matched++;
        if (n >= max_handles || full) continue;    // counted for the log line below
        model_part_box(m, p, &box);
        const int h = add_one(world, &box, placement, &d);
        if (h < 0) {
            full = true;                // the world is full (logged by collision.c)
            continue;
        }
        if (handles) handles[n] = h;
        n++;
    }
    if (matched == 0) log_none(WHY_PREFIX, &d);
    else if (n < matched) log_short(n, matched, full, max_handles, &d);
    return n;
}

void model_colliders_remove(CollisionWorld *world, int *handles, int count) {
    if (!world || !handles) return;
    for (int i = 0; i < count; i++) {
        if (handles[i] >= 0) collision_remove(world, handles[i]);
        handles[i] = -1;
    }
}

int model_object_collider(Scene *scene, int index, const ModelColliderDef *def) {
    const SceneObject *obj = scene_get_object(scene, index);
    if (!obj || obj->on_draw != model_object_draw || !obj->data) return -1;
    ModelColliderDef d = def ? *def : MODEL_COLLIDER_DEF();
    // The scene moves an attached collider: never static, or collision_test_all()
    // would skip it against every static collider (static pairs are not tested)
    d.is_static = false;
    mat4_t place;
    mat4_from_srt(&place, &obj->scale, obj->rotation.x, obj->rotation.y, obj->rotation.z, &obj->position);
    int h = -1;
    if (model_colliders_add(&scene->collision, obj->data, &place, &d, &h, 1) != 1) return -1;
    scene_object_set_collider(scene, index, h);     // removes the collider the object had
    return h;
}

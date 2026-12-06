#include "scene.h"
#include "../render/draw_order.h"
#include "../render/shadow.h"
#include "../engine/hot.h"
#include "../debug/engine_debug.h"
#include <math.h>
#include <string.h>

// Scene objects and what is attached to them: colliders in the scene's
// CollisionWorld and bodies in its PhysicsWorld, their draw order and their
// shadow casters. No other rendering here, so the host tests cover it
// (tests/host/test_scene.c, with stand-ins for the shadow calls).

void scene_objects_init(Scene *scene) {
    scene->object_count = 0;
    collision_world_init(&scene->collision);
    physics_world_init(&scene->physics, &scene->collision);
}

// --- Object management ---

int scene_add_object(Scene *scene, const SceneObject *obj) {
    if (scene->object_count >= SCENE_MAX_OBJECTS) {
        // A full scene is a state a game may run into (spawning until full):
        // the caller gets -1, and the log says which limit it was
        static bool logged;
        if (!logged) {
            logged = true;
            ENGINE_LOG("scene_add_object: scene '%s' is full (SCENE_MAX_OBJECTS = %d): not added, -1 "
                       "(logged once)\n", scene->name ? scene->name : "?", SCENE_MAX_OBJECTS);
        }
        return -1;
    }
    int idx = scene->object_count;
    SceneObject *o = &scene->objects[idx];
    *o = *obj;
    // A zero-initialised object would otherwise own collider 0 and body 0
    o->collider_handle = -1;
    o->body_handle = -1;
    o->collider_offset = VEC3_ZERO;
    scene->object_count++;
    return idx;
}

void scene_remove_object(Scene *scene, int index) {
    // The draw list scene_draw() is walking holds indices: a removal from an
    // on_draw callback would shift objects under it (Phase 3 S8)
    assertf(!scene->drawing_objects, "scene_remove_object(%d) from an object's on_draw: unsupported, the scene "
            "is drawing from its list (remove it in an update)", index);
    if (index < 0 || index >= scene->object_count) return;
    const SceneObject *obj = &scene->objects[index];
    collision_remove(&scene->collision, obj->collider_handle);   // -1: no-op
    physics_body_remove(&scene->physics, obj->body_handle);
    // Shift remaining objects down
    for (int i = index; i < scene->object_count - 1; i++) {
        scene->objects[i] = scene->objects[i + 1];
    }
    scene->object_count--;
}

SceneObject *scene_get_object(Scene *scene, int index) {
    if (index < 0 || index >= scene->object_count) return NULL;
    return &scene->objects[index];
}

int scene_find_object(const Scene *scene, int from, int step, uint16_t flags) {
    const int n = scene->object_count;
    step = step < 0 ? -1 : 1;
    int i = (from >= 0 && from < n) ? from : (step > 0 ? -1 : n);
    for (int k = 0; k < n; k++) {
        i += step;
        if (i >= n) i = 0;
        if (i < 0) i = n - 1;
        if ((scene->objects[i].flags & flags) == flags) return i;
    }
    return -1;
}

// --- Attachments ---

// An external kind's shape (a height field) is a pointer, not a sphere or a
// box: read as floats it is denormals, which trap. Its broadphase box stands
// in (such a collider is never attached: set_collider refuses it)
static vec3_t collider_center(const Collider *c) {
    if (c->type == COLLIDER_SPHERE) return c->shape.sphere.center;
    const ColliderAABB *b = collider_is_external(c) ? &c->bounds : &c->shape.aabb;
    vec3_t sum = vec3_add(&b->min, &b->max);
    return vec3_scale(&sum, 0.5f);
}

void scene_object_set_collider(Scene *scene, int index, int collider) {
    SceneObject *obj = scene_get_object(scene, index);
    if (!obj) return;
    // A height field (an external kind) does not move with an object: refused,
    // and the object keeps what it had
    if (collider >= 0 && collider < COLLISION_MAX_COLLIDERS && scene->collision.colliders[collider].active &&
        collider_is_external(&scene->collision.colliders[collider])) {
        static bool logged;
        if (!logged) {
            logged = true;
            ENGINE_LOG("scene_object_set_collider: collider %d is a height field (it cannot follow an object): "
                       "not attached (logged once)\n", collider);
        }
        return;
    }
    if (obj->collider_handle != collider)
        collision_remove(&scene->collision, obj->collider_handle);
    obj->collider_handle = -1;
    obj->collider_offset = VEC3_ZERO;
    if (collider < 0 || collider >= COLLISION_MAX_COLLIDERS) return;
    const Collider *c = &scene->collision.colliders[collider];
    if (!c->active) return;
    vec3_t center = collider_center(c);
    obj->collider_handle = collider;
    obj->collider_offset = vec3_sub(&center, &obj->position);
}

void scene_object_set_body(Scene *scene, int index, int body) {
    SceneObject *obj = scene_get_object(scene, index);
    if (!obj) return;
    if (obj->body_handle != body)
        physics_body_remove(&scene->physics, obj->body_handle);
    obj->body_handle = physics_body_get(&scene->physics, body) ? body : -1;
}

// --- Per-frame sync ---

void scene_sync_bodies(Scene *scene) {
    for (int i = 0; i < scene->object_count; i++) {
        SceneObject *obj = &scene->objects[i];
        if (obj->body_handle < 0) continue;
        const PhysicsBody *body = physics_body_get(&scene->physics, obj->body_handle);
        if (body) obj->position = body->position;
    }
}

void scene_sync_colliders(Scene *scene) {
    for (int i = 0; i < scene->object_count; i++) {
        const SceneObject *obj = &scene->objects[i];
        if (obj->collider_handle < 0) continue;
        const Collider *c = &scene->collision.colliders[obj->collider_handle];
        if (collider_is_external(c)) continue;               // never attached (set_collider refuses it)
        vec3_t target = vec3_add(&obj->position, &obj->collider_offset);
        if (c->type == COLLIDER_SPHERE) {
            collision_update_sphere(&scene->collision, obj->collider_handle, target);
        } else {
            // Translate the box; unchanged when the object did not move
            vec3_t center = collider_center(c);
            vec3_t delta = vec3_sub(&target, &center);
            if (delta.x == 0.0f && delta.y == 0.0f && delta.z == 0.0f) continue;
            vec3_t min = vec3_add(&c->shape.aabb.min, &delta);
            vec3_t max = vec3_add(&c->shape.aabb.max, &delta);
            collision_update_aabb(&scene->collision, obj->collider_handle, min, max);
        }
    }
}

// --- Draw order (Phase 3 S8) ---

void scene_order_objects(const Scene *scene, const Camera *cam, SceneDrawList *list) {
    const int count = scene->object_count < SCENE_MAX_OBJECTS ? scene->object_count : SCENE_MAX_OBJECTS;
    uint8_t order[SCENE_MAX_OBJECTS] ENGINE_NOINIT;
    uint8_t translucent[SCENE_MAX_OBJECTS] = {0};   // 1: a translucent object to place, 2: placed
    float depth[SCENE_MAX_OBJECTS] ENGINE_NOINIT;      // read for translucent objects only
    int n = 0;
    for (int i = 0; i < count; i++) {
        const SceneObject *obj = &scene->objects[i];
        if (!obj->visible || (!obj->on_draw && !obj->mesh)) continue;
        if (scene_object_translucent(obj)) {
            const float p[3] = {obj->position.x, obj->position.y, obj->position.z};
            depth[i] = draw_order_depth(cam, p) + obj->sort_offset;
            translucent[i] = 1;
        } else {
            order[n++] = (uint8_t)i;
        }
    }
    const int first = n;
    // Last call's translucent order first (the sort's starting point), then
    // the objects that were not in it, in array order
    for (int k = list->first_translucent; k < list->count && k < SCENE_MAX_OBJECTS; k++) {
        const int i = list->index[k];
        if (i < count && translucent[i] == 1) {
            order[n++] = (uint8_t)i;
            translucent[i] = 2;
        }
    }
    for (int i = 0; i < count; i++) {
        if (translucent[i] == 1) order[n++] = (uint8_t)i;
    }
    draw_order_sort(order + first, n - first, depth);
    memcpy(list->index, order, (size_t)n);
    list->first_translucent = (uint8_t)first;
    list->count = (uint8_t)n;
}

// --- Shadow casters (Wave 5 WC8) ---

// Runs between every two shadow draws: pinned with the shadow code
// (ENGINE_HOT_HEAD, D35). Array order, every visible object with
// SCENE_OBJ_CASTS_SHADOW and a mesh, objects added at run time included
// (D20). The blob's size is the mesh's bounding radius over the wider
// horizontal axis, a mirrored one by its size, as an Instance's shadow_bound
// (render/instance.h). mat4_from_srt() writes all sixteen elements: no
// pattern fill (ENGINE_NOINIT)
ENGINE_HOT_HEAD void scene_shadow_casters(const Scene *scene, const Camera *cam, const LightConfig *light) {
    for (int i = 0; i < scene->object_count; i++) {
        const SceneObject *obj = &scene->objects[i];
        if (!obj->visible || !(obj->flags & SCENE_OBJ_CASTS_SHADOW) || !obj->mesh) continue;

        mat4_t model ENGINE_NOINIT;
        mat4_from_srt(&model, &obj->scale, obj->rotation.x, obj->rotation.y, obj->rotation.z, &obj->position);
        const float sx = fabsf(obj->scale.x), sz = fabsf(obj->scale.z);
        ShadowCaster caster = {
            .mesh = obj->mesh,
            .model = &model,
            .position = obj->position,
            .bound_radius = obj->mesh->bound_radius * (sx > sz ? sx : sz),
        };
        if (light->shadow.mode == SHADOW_BLOB) shadow_draw_blob(cam, light, &caster);
        else                                   shadow_draw_projected(cam, light, &caster);
    }
}

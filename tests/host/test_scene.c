#include "test.h"
#include "draw_calls.h"
#include "scene/scene.h"
#include "collision/heightfield.h"
#include <string.h>

// Scene objects and their attachments (src/scene/scene_objects.c): the
// scene owns the physics and collision worlds, objects own their collider
// and body, bodies move objects and objects move colliders (ROADMAP_v2 S7).

static Scene scene;   // ~11 KB: static storage

static SceneObject object_at(vec3_t pos, uint16_t flags) {
    return (SceneObject){
        .position = pos, .scale = {1, 1, 1},
        .active = true, .visible = true, .flags = flags,
    };
}

static int add_with_sphere(vec3_t pos, float radius) {
    SceneObject o = object_at(pos, 0);
    int idx = scene_add_object(&scene, &o);
    scene_object_set_collider(&scene, idx, collision_add_sphere(&scene.collision, pos, radius,
        COLLISION_LAYER_DEFAULT, COLLISION_LAYER_DEFAULT, NULL));
    return idx;
}

// A zero-initialised object owns nothing: scene_add_object clears the handles
// (otherwise it would own collider 0 and body 0 and remove them with itself)
static void test_add_clears_handles(void) {
    scene_objects_init(&scene);
    collision_add_sphere(&scene.collision, (vec3_t){0, 0, 0}, 1, 1, 1, NULL);
    physics_body_add(&scene.physics, &PHYSICS_DEF_BALL, (vec3_t){0, 0, 0});
    SceneObject zero;
    memset(&zero, 0, sizeof(zero));
    int idx = scene_add_object(&scene, &zero);
    CHECK(idx == 0 && scene.object_count == 1);
    CHECK(scene.objects[0].collider_handle == -1 && scene.objects[0].body_handle == -1);
    scene_remove_object(&scene, idx);
    CHECK(scene.object_count == 0);
    CHECK(scene.collision.count == 1 && scene.physics.body_count == 1);   // still there
}

// Removing an object removes its collider and body; later objects shift
// down and keep theirs
static void test_remove_frees_attachments(void) {
    scene_objects_init(&scene);
    int a = add_with_sphere((vec3_t){0, 0, 0}, 10);
    int b = add_with_sphere((vec3_t){100, 0, 0}, 10);
    int c = add_with_sphere((vec3_t){200, 0, 0}, 10);
    int body = physics_body_add(&scene.physics, &PHYSICS_DEF_BALL, (vec3_t){100, 0, 0});
    scene_object_set_body(&scene, b, body);
    CHECK(a == 0 && b == 1 && c == 2);
    CHECK(scene.collision.count == 3 && scene.physics.body_count == 1);
    CHECK(scene.objects[b].body_handle == body);
    int col_b = scene.objects[b].collider_handle;
    int col_c = scene.objects[c].collider_handle;

    scene_remove_object(&scene, b);
    CHECK(scene.object_count == 2);
    CHECK(scene.collision.count == 2 && !scene.collision.colliders[col_b].active);
    CHECK(scene.physics.body_count == 0 && physics_body_get(&scene.physics, body) == NULL);
    CHECK(scene.objects[1].position.x == 200.0f);          // c is now index 1
    CHECK(scene.objects[1].collider_handle == col_c && scene.collision.colliders[col_c].active);

    scene_remove_object(&scene, 5);                          // out of range: ignored
    scene_remove_object(&scene, -1);
    CHECK(scene.object_count == 2 && scene.collision.count == 2);
}

// Attaching again replaces (and removes) the previous collider or body;
// -1 removes it; handles that are not live are refused
static void test_set_replaces(void) {
    scene_objects_init(&scene);
    int idx = add_with_sphere((vec3_t){0, 0, 0}, 10);
    int first = scene.objects[idx].collider_handle;
    int second = collision_add_sphere(&scene.collision, (vec3_t){0, 5, 0}, 3, 1, 1, NULL);
    scene_object_set_collider(&scene, idx, second);
    CHECK(scene.objects[idx].collider_handle == second);
    CHECK(!scene.collision.colliders[first].active);
    CHECK(scene.objects[idx].collider_offset.y == 5.0f);    // measured on attach
    scene_object_set_collider(&scene, idx, second);          // the same one: kept
    CHECK(scene.collision.colliders[second].active);
    scene_object_set_collider(&scene, idx, -1);
    CHECK(scene.objects[idx].collider_handle == -1 && scene.collision.count == 0);
    scene_object_set_collider(&scene, idx, 40);              // no such collider
    CHECK(scene.objects[idx].collider_handle == -1);

    int b1 = physics_body_add(&scene.physics, &PHYSICS_DEF_BALL, (vec3_t){0, 0, 0});
    int b2 = physics_body_add(&scene.physics, &PHYSICS_DEF_BALL, (vec3_t){0, 0, 0});
    scene_object_set_body(&scene, idx, b1);
    scene_object_set_body(&scene, idx, b2);
    CHECK(scene.objects[idx].body_handle == b2 && physics_body_get(&scene.physics, b1) == NULL);
    scene_object_set_body(&scene, idx, 7);                   // no such body
    CHECK(scene.objects[idx].body_handle == -1 && scene.physics.body_count == 0);
}

// Colliders follow their objects at the offset they were attached with
static void test_collider_sync(void) {
    scene_objects_init(&scene);
    SceneObject o = object_at((vec3_t){10, 20, 30}, 0);
    int s = scene_add_object(&scene, &o);
    int sphere = collision_add_sphere(&scene.collision, (vec3_t){10, 25, 30}, 4, 1, 1, NULL);
    scene_object_set_collider(&scene, s, sphere);            // offset (0, 5, 0)
    int b = scene_add_object(&scene, &o);
    int box = collision_add_aabb(&scene.collision, (vec3_t){0, 0, 0}, (vec3_t){20, 10, 60}, 2, 2, NULL);
    scene_object_set_collider(&scene, b, box);               // centre (10,5,30): offset (0,-15,0)

    scene.objects[s].position = (vec3_t){-100, 0, 7};
    scene.objects[b].position = (vec3_t){50, 15, 30};
    scene_sync_colliders(&scene);
    const Collider *cs = &scene.collision.colliders[sphere];
    CHECK(cs->shape.sphere.center.x == -100.0f && cs->shape.sphere.center.y == 5.0f &&
          cs->shape.sphere.center.z == 7.0f);
    CHECK(cs->shape.sphere.radius == 4.0f);
    CHECK(cs->bounds.min.y == 1.0f && cs->bounds.max.y == 9.0f);   // broadphase box too
    const Collider *cb = &scene.collision.colliders[box];
    CHECK(cb->shape.aabb.min.x == 40.0f && cb->shape.aabb.max.x == 60.0f);
    CHECK(cb->shape.aabb.min.y == -5.0f && cb->shape.aabb.max.y == 5.0f);
    CHECK(cb->shape.aabb.min.z == 0.0f && cb->shape.aabb.max.z == 60.0f);
    CHECK(cb->bounds.min.x == 40.0f && cb->bounds.max.x == 60.0f);

    // An object that does not move leaves its box bit-identical
    ColliderAABB before = cb->shape.aabb;
    for (int i = 0; i < 1000; i++) scene_sync_colliders(&scene);
    CHECK(memcmp(&before, &cb->shape.aabb, sizeof(before)) == 0);
}

// Pair tests see colliders where their objects are
static void test_pairs_follow_objects(void) {
    scene_objects_init(&scene);
    int a = add_with_sphere((vec3_t){0, 0, 0}, 10);
    int b = add_with_sphere((vec3_t){100, 0, 0}, 10);
    scene_sync_colliders(&scene);
    CHECK(collision_test_all(&scene.collision) == 0);
    scene.objects[b].position = (vec3_t){15, 0, 0};          // overlaps a
    scene_sync_colliders(&scene);
    CHECK(collision_test_all(&scene.collision) == 1);
    CHECK(scene.collision.results[0].id_a == scene.objects[a].collider_handle);
    CHECK(scene.collision.results[0].id_b == scene.objects[b].collider_handle);
    scene.objects[b].position = (vec3_t){15, 50, 0};
    scene_sync_colliders(&scene);
    CHECK(collision_test_all(&scene.collision) == 0);
}

// A body moves its object, and the object its collider (scene_update's
// order); the collider on the default layer does not stop the body's ENV
// ground raycasts
static void test_body_drives_object(void) {
    scene_objects_init(&scene);
    int floor = collision_add_aabb(&scene.collision, (vec3_t){-500, -20, -500}, (vec3_t){500, 0, 500},
                                   COLLISION_LAYER_DEFAULT | COLLISION_LAYER_ENV,
                                   COLLISION_LAYER_DEFAULT | COLLISION_LAYER_ENV, NULL);
    collision_set_static(&scene.collision, floor, true);
    vec3_t start = {30, 300, -40};
    SceneObject o = object_at(start, SCENE_OBJ_CASTS_SHADOW);
    int idx = scene_add_object(&scene, &o);
    int body = physics_body_add(&scene.physics, &PHYSICS_DEF_BALL, start);
    scene_object_set_body(&scene, idx, body);
    scene_object_set_collider(&scene, idx, collision_add_sphere(&scene.collision, start,
        PHYSICS_DEF_BALL.radius, COLLISION_LAYER_DEFAULT, COLLISION_LAYER_DEFAULT, NULL));

    float lowest = start.y;
    for (int i = 0; i < 60 * 8; i++) {                       // 8 s
        physics_world_update(&scene.physics, PHYSICS_DT);
        scene_sync_bodies(&scene);
        scene_sync_colliders(&scene);
        collision_test_all(&scene.collision);
        if (scene.objects[idx].position.y < lowest) lowest = scene.objects[idx].position.y;
    }
    const SceneObject *obj = &scene.objects[idx];
    const PhysicsBody *pb = physics_body_get(&scene.physics, body);
    CHECK(pb != NULL && physics_body_is_grounded(pb));
    CHECK(obj->position.x == pb->position.x && obj->position.y == pb->position.y &&
          obj->position.z == pb->position.z);
    CHECK(lowest >= PHYSICS_DEF_BALL.radius - 0.5f);           // never through the floor
    CHECK(obj->position.y <= PHYSICS_DEF_BALL.radius + 2.0f);  // resting on it
    const Collider *c = &scene.collision.colliders[obj->collider_handle];
    CHECK(c->shape.sphere.center.y == obj->position.y);

    // Held by game code (kinematic): the object stays where it is put
    PhysicsBody *held = physics_body_get(&scene.physics, body);
    held->kinematic = true;
    held->position = (vec3_t){0, 200, 0};
    held->velocity = VEC3_ZERO;
    for (int i = 0; i < 30; i++) {
        physics_world_update(&scene.physics, PHYSICS_DT);
        scene_sync_bodies(&scene);
    }
    CHECK(obj->position.y == 200.0f);
    held->kinematic = false;                                   // released: falls
    for (int i = 0; i < 30; i++) {
        physics_world_update(&scene.physics, PHYSICS_DT);
        scene_sync_bodies(&scene);
    }
    CHECK(obj->position.y < 200.0f);
}

// Selection and pass membership by flags, including objects added later
// (the demo's ball, D20)
static void test_find_object(void) {
    const uint16_t SEL = SCENE_OBJ_SELECTABLE, SH = SCENE_OBJ_CASTS_SHADOW;
    const uint16_t flags[] = { SEL | SH, 0, SEL, SH, SEL | SH };
    scene_objects_init(&scene);
    for (int i = 0; i < 5; i++) {
        SceneObject o = object_at(VEC3_ZERO, flags[i]);
        scene_add_object(&scene, &o);
    }
    CHECK(scene_find_object(&scene, -1, 1, SEL) == 0);
    CHECK(scene_find_object(&scene, 0, 1, SEL) == 2);
    CHECK(scene_find_object(&scene, 2, 1, SEL) == 4);
    CHECK(scene_find_object(&scene, 4, 1, SEL) == 0);         // wraps
    CHECK(scene_find_object(&scene, 0, -1, SEL) == 4);        // wraps backwards
    CHECK(scene_find_object(&scene, -1, -1, SEL) == 4);       // from the end
    CHECK(scene_find_object(&scene, 4, -1, SEL) == 2);
    CHECK(scene_find_object(&scene, 0, 1, SEL | SH) == 4);    // every bit required
    CHECK(scene_find_object(&scene, 4, 1, SEL | SH) == 0);
    CHECK(scene_find_object(&scene, 1, 1, 0) == 2);           // no flags: any object
    CHECK(scene_find_object(&scene, -1, 1, SCENE_OBJ_FLAG_USER) == -1);

    SceneObject late = object_at(VEC3_ZERO, SEL);
    int idx = scene_add_object(&scene, &late);
    CHECK(scene_find_object(&scene, 4, 1, SEL) == idx);
    CHECK(scene_find_object(&scene, 0, -1, SEL) == idx);

    scene_objects_init(&scene);
    SceneObject one = object_at(VEC3_ZERO, SEL);
    scene_add_object(&scene, &one);
    CHECK(scene_find_object(&scene, 0, 1, SEL) == 0);         // the only match: itself
    CHECK(scene_find_object(&scene, 0, -1, SEL) == 0);
    scene_objects_init(&scene);
    CHECK(scene_find_object(&scene, -1, 1, SEL) == -1);       // empty scene
}

// Init (every scene_init, so every reset) empties objects and both worlds
static void test_reinit_empties(void) {
    scene_objects_init(&scene);
    add_with_sphere((vec3_t){0, 0, 0}, 10);
    int idx = add_with_sphere((vec3_t){50, 0, 0}, 10);
    scene_object_set_body(&scene, idx,
        physics_body_add(&scene.physics, &PHYSICS_DEF_BALL, (vec3_t){50, 0, 0}));
    scene_objects_init(&scene);
    CHECK(scene.object_count == 0);
    CHECK(scene.collision.count == 0 && scene.collision.high == 0);
    CHECK(scene.physics.body_count == 0 && scene.physics.collision == &scene.collision);
}

// --- Draw order (Phase 3 S8): scene_order_objects() ---

static void dummy_draw(SceneObject *obj, const Camera *cam, const LightConfig *light) {
    (void)obj; (void)cam; (void)light;
}

// A translucent and an opaque finalized mesh (one triangle each)
static Mesh glass_mesh, solid_mesh;
static void order_meshes(void) {
    for (int k = 0; k < 2; k++) {
        Mesh *m = k ? &glass_mesh : &solid_mesh;
        mesh_init(m);
        int mat = mesh_add_material(m, MATERIAL_FLAT(1, 2, 3, .transparency = MATERIAL_TRANSPARENCY(k ? 128 : 255)));
        mesh_begin_group(m, mat);
        mesh_add_vertex(m, (MeshVertex){.position = {0, 0, 0}, .normal = {0, 1, 0}});
        mesh_add_vertex(m, (MeshVertex){.position = {0, 0, 1}, .normal = {0, 1, 0}});
        mesh_add_vertex(m, (MeshVertex){.position = {1, 0, 1}, .normal = {0, 1, 0}});
        mesh_add_triangle(m, 0, 1, 2);
        mesh_end_group(m);
        mesh_finalize(m);
    }
}

// An object at depth z (the camera at the origin looks down +Z)
static int add_drawn(float z, const Mesh *mesh, uint16_t flags) {
    SceneObject o = object_at((vec3_t){0, 0, z}, flags);
    o.on_draw = dummy_draw;
    o.mesh = mesh;
    return scene_add_object(&scene, &o);
}

static bool list_is(const SceneDrawList *l, const uint8_t *want, int n, int first) {
    return l->count == n && l->first_translucent == first && memcmp(l->index, want, (size_t)n) == 0;
}

static void test_draw_order_scene(void) {
    order_meshes();
    scene_objects_init(&scene);
    Camera cam;
    memset(&cam, 0, sizeof(cam));
    cam.view_dir = (vec3_t){0, 0, 1};
    SceneDrawList list;
    memset(&list, 0, sizeof(list));

    // 0 glass z10, 1 solid, 2 glass z40, 3 flagged z25 (no mesh), 4 no mesh (opaque),
    // 5 invisible glass, 6 flagged with neither on_draw nor mesh (nothing to draw),
    // 7 inactive solid (drawn: active is about updates)
    add_drawn(10, &glass_mesh, 0);
    add_drawn(50, &solid_mesh, 0);
    add_drawn(40, &glass_mesh, 0);
    add_drawn(25, NULL, SCENE_OBJ_TRANSLUCENT);
    add_drawn(5, NULL, 0);
    scene.objects[add_drawn(90, &glass_mesh, 0)].visible = false;
    scene.objects[add_drawn(80, NULL, SCENE_OBJ_TRANSLUCENT)].on_draw = NULL;
    scene.objects[add_drawn(30, &solid_mesh, 0)].active = false;
    CHECK(scene.object_count == 8);

    scene_order_objects(&scene, &cam, &list);
    static const uint8_t want1[] = {1, 4, 7, 2, 3, 0};          // opaque in order, then 40, 25, 10
    CHECK(list_is(&list, want1, 6, 3));

    // The camera turned round: the translucent part reverses, the opaque part stays
    cam.position = (vec3_t){0, 0, 100};
    cam.view_dir = (vec3_t){0, 0, -1};
    scene_order_objects(&scene, &cam, &list);
    static const uint8_t want2[] = {1, 4, 7, 0, 3, 2};          // depths 90, 75, 60
    CHECK(list_is(&list, want2, 6, 3));

    // sort_offset: object 2 (depth 60) pushed to 80, drawn before 3 (75)
    scene.objects[2].sort_offset = 20.0f;
    scene_order_objects(&scene, &cam, &list);
    static const uint8_t want3[] = {1, 4, 7, 0, 2, 3};
    CHECK(list_is(&list, want3, 6, 3));
    scene.objects[2].sort_offset = 0.0f;

    // Equal keys keep last frame's order: 0 and 2 at the same depth, either
    // way round, stay as the list had them
    scene.objects[0].position.z = 40.0f;
    scene_order_objects(&scene, &cam, &list);           // 0 and 2 tie at 60, 3 is at 75
    static const uint8_t want4[] = {1, 4, 7, 3, 0, 2};     // the tie as last frame had it: 0 before 2
    CHECK(list_is(&list, want4, 6, 3));
    list.index[4] = 2; list.index[5] = 0;               // the other way round last frame
    scene_order_objects(&scene, &cam, &list);
    static const uint8_t want5[] = {1, 4, 7, 3, 2, 0};
    CHECK(list_is(&list, want5, 6, 3));

    // An object removed between frames: the seeded indices shift (stale), the
    // list is rebuilt right; the removed index past the end is dropped
    scene_remove_object(&scene, 1);                     // indices above 1 move down by one
    scene_order_objects(&scene, &cam, &list);
    // now: 0 glass 40, 1 glass 40 (was 2), 2 flagged 25 (was 3), 3 no mesh (was 4), ..., 6 inactive solid
    static const uint8_t want6[] = {3, 6, 2, 0, 1};     // opaque 3, 6; seeded {2, 0} (stale 3 dropped), 1 appended
    CHECK(list_is(&list, want6, 5, 2));
    // ... and one added: appended to the translucent part before sorting
    add_drawn(-50, &glass_mesh, 0);                     // depth 150: farthest
    scene_order_objects(&scene, &cam, &list);
    static const uint8_t want7[] = {3, 6, 7, 2, 0, 1};
    CHECK(list_is(&list, want7, 6, 2));

    // A stale list (indices past the end, from another scene) is safe
    memset(&list, 0, sizeof(list));
    list.count = 5; list.first_translucent = 0;
    for (int k = 0; k < 5; k++) list.index[k] = (uint8_t)(20 + k);
    scene_order_objects(&scene, &cam, &list);
    CHECK(list_is(&list, want7, 6, 2));

    // Nothing translucent: the visible objects in array order, nothing sorted
    scene_objects_init(&scene);
    add_drawn(10, &solid_mesh, 0);
    add_drawn(20, NULL, 0);
    scene_order_objects(&scene, &cam, &list);
    static const uint8_t want8[] = {0, 1};
    CHECK(list_is(&list, want8, 2, 2));
    CHECK(scene_object_translucent(&(SceneObject){.mesh = &glass_mesh}) &&
          scene_object_translucent(&(SceneObject){.flags = SCENE_OBJ_TRANSLUCENT}) &&
          !scene_object_translucent(&(SceneObject){.mesh = &solid_mesh}) &&
          !scene_object_translucent(&(SceneObject){0}));

    scene_objects_init(&scene);
    mesh_cleanup(&glass_mesh);
    mesh_cleanup(&solid_mesh);
}

// --- Objects the engine draws (Wave 5 WC8) ---

// A mesh and no on_draw: the engine draws the object (scene_draw_objects),
// so the list holds it, in the same order as an object with a callback
static void test_engine_drawn_objects(void) {
    order_meshes();
    scene_objects_init(&scene);
    Camera cam;
    memset(&cam, 0, sizeof(cam));
    cam.view_dir = (vec3_t){0, 0, 1};
    SceneDrawList list;
    memset(&list, 0, sizeof(list));

    // 0 solid by the engine, 1 glass z20 by the engine, 2 solid with a callback,
    // 3 glass z60 by the engine, 4 nothing to draw, 5 invisible solid by the engine
    scene_add_object(&scene, &SCENE_OBJECT(.position = {0, 0, 10}, .mesh = &solid_mesh));
    scene_add_object(&scene, &SCENE_OBJECT(.position = {0, 0, 20}, .mesh = &glass_mesh));
    scene_add_object(&scene, &SCENE_OBJECT(.position = {0, 0, 30}, .mesh = &solid_mesh, .on_draw = dummy_draw));
    scene_add_object(&scene, &SCENE_OBJECT(.position = {0, 0, 60}, .mesh = &glass_mesh));
    scene_add_object(&scene, &SCENE_OBJECT(.position = {0, 0, 70}));
    scene_add_object(&scene, &SCENE_OBJECT(.position = {0, 0, 80}, .mesh = &solid_mesh, .visible = false));
    scene_order_objects(&scene, &cam, &list);
    static const uint8_t want[] = {0, 2, 3, 1};         // opaque in array order, then 60, 20
    CHECK(list_is(&list, want, 4, 2));

    scene_objects_init(&scene);
    mesh_cleanup(&glass_mesh);
    mesh_cleanup(&solid_mesh);
}

// The scene's shadow casters (scene_shadow_casters, pinned in the engine):
// every visible object with SCENE_OBJ_CASTS_SHADOW and a mesh, in array
// order, blob or projected by the mode, the blob sized by the footprint
static void test_scene_shadow_casters(void) {
    static Mesh a, b;
    memset(&a, 0, sizeof(a));
    memset(&b, 0, sizeof(b));
    a.bound_radius = 1.5f;
    b.bound_radius = 2.0f;
    scene_objects_init(&scene);
    Camera cam;
    camera_init(&cam, &CAMERA_DEFAULT);
    LightConfig light;
    lighting_init(&light);

    // 0 casts, 1 no flag, 2 casts but invisible, 3 casts without a mesh, 4 casts (rotated)
    scene_add_object(&scene, &SCENE_OBJECT(.position = {10, 20, 30}, .scale = {4, 9, 6}, .mesh = &a,
                                           .flags = SCENE_OBJ_CASTS_SHADOW));
    scene_add_object(&scene, &SCENE_OBJECT(.mesh = &a));
    scene_add_object(&scene, &SCENE_OBJECT(.mesh = &a, .visible = false, .flags = SCENE_OBJ_CASTS_SHADOW));
    scene_add_object(&scene, &SCENE_OBJECT(.flags = SCENE_OBJ_CASTS_SHADOW, .on_draw = dummy_draw));
    scene_add_object(&scene, &SCENE_OBJECT(.position = {-5, 0, 0}, .scale = {3, 1, 2}, .rotation = {0, 1.0f, 0},
                                           .mesh = &b, .flags = SCENE_OBJ_CASTS_SHADOW | SCENE_OBJ_SELECTABLE));

    light.shadow.mode = SHADOW_BLOB;
    draw_calls_reset();
    scene_shadow_casters(&scene, &cam, &light);
    CHECK(draw_call_count == 2);
    const DrawCall *c0 = &draw_calls[0], *c1 = &draw_calls[1];
    CHECK(c0->kind == CALL_BLOB && c0->mesh == &a && c0->cam == &cam && c0->light == &light);
    CHECK(c0->position.x == 10.0f && c0->position.y == 20.0f && c0->position.z == 30.0f);
    CHECK_NEAR(c0->bound, 1.5f * 6.0f, 1e-6);           // max(scale.x, scale.z), not the height 9
    CHECK(c0->model.m[3][0] == 10.0f && c0->model.m[1][1] == 9.0f);
    CHECK(c1->kind == CALL_BLOB && c1->mesh == &b);
    CHECK_NEAR(c1->bound, 2.0f * 3.0f, 1e-6);
    mat4_t want;
    mat4_from_srt(&want, &(vec3_t){3, 1, 2}, 0, 1.0f, 0, &(vec3_t){-5, 0, 0});
    CHECK(memcmp(&c1->model, &want, sizeof(want)) == 0);   // the object's rotation included

    light.shadow.mode = SHADOW_PROJECTED;
    draw_calls_reset();
    scene_shadow_casters(&scene, &cam, &light);
    CHECK(draw_call_count == 2 && draw_calls[0].kind == CALL_PROJECTED && draw_calls[1].kind == CALL_PROJECTED);

    // A mirrored object: its blob is sized by the axes' sizes, as an Instance's
    scene_objects_init(&scene);
    scene_add_object(&scene, &SCENE_OBJECT(.scale = {-40, 9, -60}, .mesh = &a, .flags = SCENE_OBJ_CASTS_SHADOW));
    light.shadow.mode = SHADOW_BLOB;
    draw_calls_reset();
    scene_shadow_casters(&scene, &cam, &light);
    CHECK(draw_call_count == 1);
    CHECK_NEAR(draw_calls[0].bound, 1.5f * 60.0f, 1e-6);
    scene_objects_init(&scene);
}

// A default object draws and updates (F21); the variadic form names more
// fields after the defaults, and a later one wins
static SceneObject static_crates[2] = {
    {SCENE_OBJECT_DEFAULT_FIELDS, .position = {1, 2, 3}},
    {SCENE_OBJECT_DEFAULT_FIELDS, .scale = {2, 2, 2}},
};
static void draw_nothing(SceneObject *obj, const Camera *cam, const LightConfig *light) {
    (void)obj; (void)cam; (void)light;
}

static void test_object_default(void) {
    SceneObject d = SCENE_OBJECT_DEFAULT;
    CHECK(d.visible && d.active);
    CHECK(d.scale.x == 1.0f && d.scale.y == 1.0f && d.scale.z == 1.0f);
    CHECK(d.position.x == 0.0f && d.position.y == 0.0f && d.position.z == 0.0f);
    CHECK(d.collider_handle == -1 && d.body_handle == -1);
    CHECK(d.flags == 0 && d.on_draw == NULL && d.on_update == NULL && d.mesh == NULL && d.data == NULL);
    CHECK(d.sort_offset == 0.0f);

    SceneObject o = SCENE_OBJECT(.position = {5, 6, 7}, .on_draw = draw_nothing, .scale = {3, 3, 3});
    CHECK(o.position.y == 6.0f && o.on_draw == draw_nothing && o.scale.z == 3.0f && o.visible && o.active);
    SceneObject y = SCENE_OBJECT(.scale.y = 4.0f);         // one component: the others stay 1
    CHECK(y.scale.x == 1.0f && y.scale.y == 4.0f && y.scale.z == 1.0f);
    CHECK(static_crates[0].visible && static_crates[0].position.z == 3.0f && static_crates[0].scale.x == 1.0f);
    CHECK(static_crates[1].active && static_crates[1].scale.y == 2.0f);

    scene_objects_init(&scene);
    int idx = scene_add_object(&scene, &SCENE_OBJECT(.position = {0, 50, 0}, .on_draw = draw_nothing));
    CHECK(idx == 0 && scene.objects[0].visible && scene.objects[0].position.y == 50.0f);
    // ... and it is drawn: in the draw list, where a zeroed object is not
    scene_add_object(&scene, &(SceneObject){.on_draw = draw_nothing});
    Camera cam;
    camera_init(&cam, &CAMERA_DEFAULT);
    camera_update(&cam);
    SceneDrawList list = {0};
    scene_order_objects(&scene, &cam, &list);
    CHECK(list.count == 1 && list.index[0] == 0);
    scene_objects_init(&scene);
}

// SCENE_MAX_OBJECTS reached: -1 every time after it (logged once in debug
// builds), and the objects already there stay as they were
static void test_add_when_full(void) {
    scene_objects_init(&scene);
    for (int i = 0; i < SCENE_MAX_OBJECTS; i++)
        CHECK(scene_add_object(&scene, &SCENE_OBJECT(.position = {(float)i, 0, 0})) == i);
    CHECK(scene_add_object(&scene, &SCENE_OBJECT_DEFAULT) == -1);
    CHECK(scene_add_object(&scene, &SCENE_OBJECT_DEFAULT) == -1);
    CHECK(scene.object_count == SCENE_MAX_OBJECTS);
    CHECK(scene.objects[SCENE_MAX_OBJECTS - 1].position.x == (float)(SCENE_MAX_OBJECTS - 1));
    scene_remove_object(&scene, 0);
    CHECK(scene_add_object(&scene, &SCENE_OBJECT_DEFAULT) == SCENE_MAX_OBJECTS - 1);
    scene_objects_init(&scene);
}

// The ranges scene_draw() enforces on the frame's copy of the lighting (the
// pinned renderers read point_light_count lights and cast the shadow grey)
static void test_light_clamp(void) {
    LightConfig L;
    lighting_init(&L);
    CHECK(scene_light_clamp(&L) == 0);                          // the defaults are in range
    L.point_light_count = MAX_POINT_LIGHTS;
    L.shadow.darkness = SHADOW_DARKNESS_MAX;
    CHECK(scene_light_clamp(&L) == 0 && L.point_light_count == MAX_POINT_LIGHTS);
    L.point_light_count = MAX_POINT_LIGHTS + 3;
    CHECK(scene_light_clamp(&L) == SCENE_LIGHT_CLAMPED_COUNT && L.point_light_count == MAX_POINT_LIGHTS);
    L.shadow.darkness = 1.5f;                                   // its grey would go negative
    CHECK(scene_light_clamp(&L) == SCENE_LIGHT_CLAMPED_DARKNESS && L.shadow.darkness == SHADOW_DARKNESS_MAX);
    L.shadow.darkness = -0.2f;
    L.point_light_count = 255;
    CHECK(scene_light_clamp(&L) == (SCENE_LIGHT_CLAMPED_COUNT | SCENE_LIGHT_CLAMPED_DARKNESS));
    CHECK(L.shadow.darkness == SHADOW_DARKNESS_MIN && L.point_light_count == MAX_POINT_LIGHTS);
    L.shadow.darkness = NAN;
    CHECK(scene_light_clamp(&L) == SCENE_LIGHT_CLAMPED_DARKNESS && L.shadow.darkness == SHADOW_DARKNESS_MIN);
    L.shadow.darkness = 0.6f;
    CHECK(scene_light_clamp(&L) == 0 && L.shadow.darkness == 0.6f);
}

// A height field's collider holds pointers, not a sphere or a box: attaching
// it to an object is refused (the object keeps its collider), and the sync
// never moves it, so its shape stays the field
static void test_field_not_attached(void) {
    static int16_t h[4] = {0, 0, 0, 0};
    HeightField hf;
    CHECK(heightfield_init(&hf, &HEIGHTFIELD_DEF(.samples = h, .cols = 2, .rows = 2, .spacing = 100.0f)));
    scene_objects_init(&scene);
    int idx = add_with_sphere((vec3_t){10, 10, 10}, 5);
    const int sphere = scene.objects[idx].collider_handle;
    const int field = collision_add_heightfield(&scene.collision, &hf, COLLISION_LAYER_ENV, COLLISION_LAYER_ALL, NULL);
    CHECK(field >= 0);
    scene_object_set_collider(&scene, idx, field);
    CHECK(scene.objects[idx].collider_handle == sphere);    // refused: unchanged
    CHECK(scene.collision.colliders[sphere].active && scene.collision.colliders[field].active);
    // Even if a game forced the handle in, the sync leaves the field alone
    scene.objects[idx].collider_handle = field;
    scene.objects[idx].position = (vec3_t){500, 500, 500};
    scene_sync_colliders(&scene);
    CHECK(collision_collider_heightfield(&scene.collision.colliders[field]) == &hf);
    Ray down = {{50, 100, 50}, {0, -1, 0}, 1000};
    CollisionResult r;
    CHECK(collision_raycast(&scene.collision, &down, COLLISION_LAYER_ENV, &r) && r.id_b == field);
    scene.objects[idx].collider_handle = sphere;
}

void run_scene_tests(void) {
    RUN_TEST(test_light_clamp);
    RUN_TEST(test_object_default);
    RUN_TEST(test_add_when_full);
    RUN_TEST(test_draw_order_scene);
    RUN_TEST(test_engine_drawn_objects);
    RUN_TEST(test_scene_shadow_casters);
    RUN_TEST(test_add_clears_handles);
    RUN_TEST(test_remove_frees_attachments);
    RUN_TEST(test_set_replaces);
    RUN_TEST(test_collider_sync);
    RUN_TEST(test_field_not_attached);
    RUN_TEST(test_pairs_follow_objects);
    RUN_TEST(test_body_drives_object);
    RUN_TEST(test_find_object);
    RUN_TEST(test_reinit_empties);
}

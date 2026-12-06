#include "test.h"
#include "model/model_shapes.h"
#include "render/camera.h"
#include "collision/collision.h"
#include <stdint.h>
#include <string.h>

// A model's boxes as shapes in the world (src/model/model_shapes.h, Phase 4
// T5b): part names by prefix, the turn test, the sphere and the box a part's
// box becomes under a placement and the choice between them, the footprint a
// blob takes, and the colliders they make in a collision world: a ball between
// a gate's two posts meets the posts' boxes and passes where the whole gate's
// box would stop it.

static const ModelBox post = {{-9.6f, 0.0f, -9.6f}, {9.6f, 102.4f, 9.6f}};      // a post at the origin

static mat4_t place(float sx, float sy, float sz, float rx, float ry, float rz, float x, float y, float z) {
    mat4_t m;
    mat4_from_srt(&m, &(vec3_t){sx, sy, sz}, rx, ry, rz, &(vec3_t){x, y, z});
    return m;
}

static void test_prefix(void) {
    CHECK(model_name_has_prefix("col_post_l", "col_"));
    CHECK(model_name_has_prefix("col_", "col_"));
    CHECK(!model_name_has_prefix("co", "col_"));                // shorter than the prefix
    CHECK(!model_name_has_prefix("Col_post", "col_"));          // case counts
    CHECK(!model_name_has_prefix("gate", "col_"));
    CHECK(model_name_has_prefix("gate", ""));                   // "" matches every name
    CHECK(!model_name_has_prefix(NULL, ""));
    CHECK(!model_name_has_prefix("gate", NULL));
}

static void test_turns(void) {
    const mat4_t id = place(1, 1, 1, 0, 0, 0, 0, 0, 0);
    const mat4_t scaled = place(2, 0.5f, 3, 0, 0, 0, 10, -100, 4);
    const mat4_t mirrored = place(-1, 1, 1, 0, 0, 0, 0, 0, 0);
    CHECK(!model_matrix_turns(id.m));
    CHECK(!model_matrix_turns(scaled.m));                       // scale and translation are no turn
    CHECK(!model_matrix_turns(mirrored.m));
    CHECK(model_matrix_turns(place(1, 1, 1, 0, 0.3f, 0, 0, 0, 0).m));
    CHECK(model_matrix_turns(place(1, 1, 1, 0.01f, 0, 0, 0, 0, 0).m));
    // A quarter turn about Y swaps the axes: a turn (the box stays exact as a box)
    CHECK(model_matrix_turns(place(1, 1, 1, 0, 1.5707964f, 0, 0, 0, 0).m));
}

static void test_sphere(void) {
    // The box's centre moved, half its diagonal times the largest axis scale
    const mat4_t m = place(2, 1, 1, 0, 0.7f, 0, 100, -100, 50);
    const ColliderSphere s = model_box_sphere(&post, m.m);
    CHECK_NEAR(s.center.x, 100.0, 1e-3);                        // the post's axis turns with Y onto itself
    CHECK_NEAR(s.center.y, -100.0 + 51.2, 1e-3);
    CHECK_NEAR(s.center.z, 50.0, 1e-3);
    CHECK_NEAR(s.radius, 2.0 * sqrtf(model_box_radius2(&post)), 1e-3);
}

static void test_collider_choice(void) {
    ColliderAABB b;
    ColliderSphere s;
    // No turn: AUTO is the exact box
    const mat4_t at = place(1, 1, 1, 0, 0, 0, 260, -100, 0);
    CHECK(model_box_collider(&post, at.m, MODEL_COLLIDER_AUTO, &b, &s) == MODEL_COLLIDER_BOX);
    CHECK_NEAR(b.min.x, 250.4, 1e-3);
    CHECK_NEAR(b.max.x, 269.6, 1e-3);
    CHECK_NEAR(b.min.y, -100.0, 1e-3);
    CHECK_NEAR(b.max.y, 2.4, 1e-3);
    // An eighth of a turn about Y: the box around the turned post is still
    // smaller than the sphere around it (a tall post): the box
    const mat4_t turned = place(1, 1, 1, 0, 0.7853982f, 0, 0, 0, 0);
    CHECK(model_box_collider(&post, turned.m, MODEL_COLLIDER_AUTO, &b, &s) == MODEL_COLLIDER_BOX);
    CHECK_NEAR(b.max.x, 9.6 * 1.41421356, 1e-3);               // the turned square's corner
    // A cube turned about every axis: its box grows past the sphere around it
    const ModelBox cube = {{-10, -10, -10}, {10, 10, 10}};
    const mat4_t tumbled = place(1, 1, 1, 0.7853982f, 0.7853982f, 0.7853982f, 0, 0, 0);    // box 1.4 x the sphere
    CHECK(model_box_collider(&cube, tumbled.m, MODEL_COLLIDER_AUTO, &b, &s) == MODEL_COLLIDER_SPHERE);
    CHECK_NEAR(s.radius, sqrtf(300.0f), 1e-3);
    // Asked for: as asked, both filled
    CHECK(model_box_collider(&post, at.m, MODEL_COLLIDER_SPHERE, &b, &s) == MODEL_COLLIDER_SPHERE);
    CHECK_NEAR(b.max.x, 269.6, 1e-3);
    CHECK(model_box_collider(&cube, tumbled.m, MODEL_COLLIDER_BOX, &b, &s) == MODEL_COLLIDER_BOX);
    // A flat part (no thickness) under a turn stays a box (its volume is 0)
    const ModelBox pane = {{-32, 6, 0}, {32, 141, 0}};
    CHECK(model_box_collider(&pane, tumbled.m, MODEL_COLLIDER_AUTO, &b, &s) == MODEL_COLLIDER_BOX);
}

static float bits_float(uint32_t u) {
    float f;
    memcpy(&f, &u, sizeof(f));
    return f;
}

static void test_footprint(void) {
    // A lantern's box (64 wide, 123 tall) at scale 0.8 on the floor at y = -100
    const ModelBox lantern = {{-32, 0, -32}, {32, 123, 32}};
    const mat4_t m = place(0.8f, 0.8f, 0.8f, 0, 0, 0, 150, -100, -90);
    vec3_t base;
    float r;
    CHECK(model_box_footprint(&lantern, m.m, &base, &r));
    CHECK_NEAR(base.x, 150.0, 1e-3);
    CHECK_NEAR(base.y, -100.0, 1e-3);                           // the bottom of its world box
    CHECK_NEAR(base.z, -90.0, 1e-3);
    CHECK_NEAR(r, 25.6 * 1.41421356, 1e-3);                     // half the horizontal diagonal
    // A placement that is not finite: refused before any arithmetic, zeros out
    const float nan = bits_float(0x7FC00000u), inf = bits_float(0x7F800000u);
    mat4_t bad = m;
    bad.m[3][1] = nan;                                          // the translation's y
    CHECK(!model_box_footprint(&lantern, bad.m, &base, &r));
    CHECK(base.x == 0.0f && base.y == 0.0f && base.z == 0.0f && r == 0.0f);
    bad = m;
    bad.m[0][0] = inf;                                          // a scale
    CHECK(!model_box_footprint(&lantern, bad.m, &base, &r));
    ModelBox bad_box = lantern;
    bad_box.max[1] = nan;
    CHECK(!model_box_footprint(&bad_box, m.m, &base, &r));
    // No footprint (a vertical line): nothing a blob can be drawn from
    const ModelBox line = {{0, 0, 0}, {0, 50, 0}};
    CHECK(!model_box_footprint(&line, m.m, &base, &r));
    CHECK(r == 0.0f);
    // A finite placement whose result overflows: refused by the results' test
    const mat4_t huge = place(3e38f, 1, 3e38f, 0, 0, 0, 0, 0, 0);
    CHECK(!model_box_footprint(&lantern, huge.m, &base, &r));
}

// The order model_hide_parts() leaves (model_partition_shown()): items are
// part names, hidden by a prefix as model_hide_parts() hides them
static int partition(const char **names, int count, const char *prefix) {
    uint8_t hide[16];
    for (int i = 0; i < count; i++) hide[i] = model_name_has_prefix(names[i], prefix);
    const int kept = model_partition_shown(names, sizeof(*names), hide, count);
    for (int i = 0; i < count; i++) CHECK(hide[i] == (i >= kept));   // the flags moved with their items
    return kept;
}

static bool order_is(const char **names, const char *const *want, int count) {
    for (int i = 0; i < count; i++)
        if (strcmp(names[i], want[i]) != 0) return false;
    return true;
}

static void test_partition(void) {
    // Hidden and drawn parts interleaved: the drawn ones first, both in order
    const char *a[] = {"gate", "col_a", "post", "col_b", "lintel"};
    CHECK(partition(a, 5, "col_") == 3);
    CHECK(order_is(a, (const char *const[]){"gate", "post", "lintel", "col_a", "col_b"}, 5));
    // A second call over the drawn ones only: what it hides goes in front of
    // the parts hidden before, which stay behind in their order
    CHECK(partition(a, 3, "post") == 2);
    CHECK(order_is(a, (const char *const[]){"gate", "lintel", "post", "col_a", "col_b"}, 5));
    // The opaque decals, last among the drawn parts (model_load()), stay last
    const char *d[] = {"wall", "col_x", "floor", "decal_moss", "col_y", "decal_crack"};
    CHECK(partition(d, 6, "col_") == 4);
    CHECK(order_is(d, (const char *const[]){"wall", "floor", "decal_moss", "decal_crack", "col_x", "col_y"}, 6));
    // Nothing matched: nothing moves
    const char *n[] = {"a", "b", "c"};
    CHECK(partition(n, 3, "col_") == 3);
    CHECK(order_is(n, (const char *const[]){"a", "b", "c"}, 3));
    // Everything matched (""): nothing in front, the order kept
    CHECK(partition(n, 3, "") == 0);
    CHECK(order_is(n, (const char *const[]){"a", "b", "c"}, 3));
    // Items larger than a pointer move whole (ModelPart is 16 bytes on the N64)
    struct { int id; char tag[12]; } big[4] = {{1, "col_1"}, {2, "keep"}, {3, "col_3"}, {4, "keep"}};
    uint8_t hide[4];
    for (int i = 0; i < 4; i++) hide[i] = model_name_has_prefix(big[i].tag, "col_");
    CHECK(model_partition_shown(big, sizeof(big[0]), hide, 4) == 2);
    CHECK(big[0].id == 2 && big[1].id == 4 && big[2].id == 1 && big[3].id == 3);
    CHECK(strcmp(big[2].tag, "col_1") == 0 && strcmp(big[3].tag, "col_3") == 0);
    // No items
    CHECK(model_partition_shown(big, sizeof(big[0]), hide, 0) == 0);
}

// The gate of examples/t3d: posts at x = +-57.6 with their boxes as colliders,
// a ball of radius 10 rolling between them. The posts' boxes stop it at the
// posts' inner faces; the box of the whole gate would hold it at any point of
// the opening
static void test_gate_world(void) {
    CollisionWorld w;
    collision_world_init(&w);
    const mat4_t at = place(1, 1, 1, 0, 0, 0, 260, -100, 0);
    const ModelBox left = {{-67.2f, 0, -9.6f}, {-48.0f, 102.4f, 9.6f}}, right = {{48.0f, 0, -9.6f}, {67.2f, 102.4f, 9.6f}};
    ColliderAABB b;
    ColliderSphere s;
    model_box_collider(&left, at.m, MODEL_COLLIDER_AUTO, &b, &s);
    const int hl = collision_add_aabb(&w, b.min, b.max, 0x10, 0xFFFF, NULL);
    model_box_collider(&right, at.m, MODEL_COLLIDER_AUTO, &b, &s);
    const int hr = collision_add_aabb(&w, b.min, b.max, 0x10, 0xFFFF, NULL);
    CHECK(hl >= 0 && hr >= 0);
    int hits[4];
    // In the opening: nothing (a collision that must not happen)
    CHECK(collision_overlap_sphere(&w, (vec3_t){260.0f, -90.0f, 0.0f}, 10.0f, 0x10, hits, 4) == 0);
    CHECK(collision_overlap_sphere(&w, (vec3_t){260.0f + 37.9f, -90.0f, 0.0f}, 10.0f, 0x10, hits, 4) == 0);
    // At a post's inner face: the post (a collision that must happen)
    CHECK(collision_overlap_sphere(&w, (vec3_t){260.0f + 38.5f, -90.0f, 0.0f}, 10.0f, 0x10, hits, 4) == 1 &&
          hits[0] == hr);
    CHECK(collision_overlap_sphere(&w, (vec3_t){260.0f - 38.5f, -90.0f, 0.0f}, 10.0f, 0x10, hits, 4) == 1 &&
          hits[0] == hl);
    // Another layer's query does not see them
    CHECK(collision_overlap_sphere(&w, (vec3_t){260.0f + 38.5f, -90.0f, 0.0f}, 10.0f, 0x02, hits, 4) == 0);
    // The whole gate's box would hold the ball in the opening
    const ModelBox whole = {{-76.8f, 0, -14.1f}, {76.8f, 118.4f, 14.1f}};
    model_box_collider(&whole, at.m, MODEL_COLLIDER_AUTO, &b, &s);
    const int hw = collision_add_aabb(&w, b.min, b.max, 0x20, 0xFFFF, NULL);
    CHECK(collision_overlap_sphere(&w, (vec3_t){260.0f, -90.0f, 0.0f}, 10.0f, 0x20, hits, 4) == 1 && hits[0] == hw);
}

void run_model_shapes_tests(void) {
    RUN_TEST(test_prefix);
    RUN_TEST(test_turns);
    RUN_TEST(test_sphere);
    RUN_TEST(test_collider_choice);
    RUN_TEST(test_footprint);
    RUN_TEST(test_partition);
    RUN_TEST(test_gate_world);
}

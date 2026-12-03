#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "test.h"
#include "render/draw_order.h"
#include "render/mesh.h"

// Back-to-front order of translucent draws (src/render/draw_order.c), Phase 3
// S8: the sort, its stability, the opaque draws left in their order, the
// table version that table-driven scenes call in their update.

static bool is_permutation(const uint8_t *order, int n) {
    bool seen[DRAW_ORDER_MAX] = {false};
    for (int i = 0; i < n; i++) {
        if (order[i] >= n || seen[order[i]]) return false;
        seen[order[i]] = true;
    }
    return true;
}

static void test_draw_order_sort(void) {
    // Farthest first
    const float depth[6] = {10, 50, 30, 50, 20, 40};
    uint8_t idx[6] = {0, 1, 2, 3, 4, 5};
    draw_order_sort(idx, 6, depth);
    static const uint8_t want[6] = {1, 3, 5, 2, 4, 0};     // 1 before 3: equal depths keep their order
    CHECK(memcmp(idx, want, 6) == 0);

    // Stable the other way round too: 3 before 1 when they come in that order
    uint8_t rev[6] = {3, 1, 0, 2, 4, 5};
    draw_order_sort(rev, 6, depth);
    static const uint8_t want_rev[6] = {3, 1, 5, 2, 4, 0};
    CHECK(memcmp(rev, want_rev, 6) == 0);

    // Already in order (last frame's): no move. Reversed: every pair once
    CHECK(draw_order_sort(idx, 6, depth) == 0);
    float d32[32];
    uint8_t i32[32];
    for (int i = 0; i < 32; i++) { d32[i] = (float)i; i32[i] = (uint8_t)i; }  // nearest first: reversed
    CHECK(draw_order_sort(i32, 32, d32) == 32 * 31 / 2);
    bool desc = true;
    for (int i = 0; i < 32; i++) desc &= i32[i] == 31 - i;
    CHECK(desc);
    CHECK(draw_order_sort(i32, 32, d32) == 0);

    // All equal: nothing moves; none or one draw: nothing to do
    const float same[4] = {5, 5, 5, 5};
    uint8_t s[4] = {2, 0, 3, 1};
    CHECK(draw_order_sort(s, 4, same) == 0 && s[0] == 2 && s[1] == 0 && s[2] == 3 && s[3] == 1);
    CHECK(draw_order_sort(s, 1, same) == 0 && draw_order_sort(s, 0, same) == 0);
}

static void test_draw_order_back_to_front(void) {
    // Draws 0, 2, 5 opaque (their depths are never read: NaN-free garbage)
    const float depth[7] = {-1, 30, 99, 10, 30, -7, 20};
    const uint8_t translucent[7] = {0, 1, 0, 1, 1, 0, 1};
    uint8_t order[7];
    int changed = draw_order_back_to_front(depth, translucent, 7, order);
    static const uint8_t want[7] = {0, 2, 5, 1, 4, 6, 3};   // opaque in order, then 30 30 20 10
    CHECK(memcmp(order, want, 7) == 0);
    CHECK(changed == 5);                                    // places 1, 2, 3, 5, 6 change (0 and 4 stay)
    CHECK(is_permutation(order, 7));

    // Nothing translucent: the identity
    const uint8_t none[7] = {0};
    CHECK(draw_order_back_to_front(depth, none, 7, order) == 0);
    bool identity = true;
    for (int i = 0; i < 7; i++) identity &= order[i] == i;
    CHECK(identity);

    // Everything translucent, already back to front: the identity
    const float far_first[4] = {9, 8, 8, 1};
    const uint8_t all[4] = {1, 1, 1, 1};
    CHECK(draw_order_back_to_front(far_first, all, 4, order) == 0);
    CHECK(order[0] == 0 && order[1] == 1 && order[2] == 2 && order[3] == 3);
    CHECK(draw_order_back_to_front(far_first, all, 0, order) == 0);
}

// The table a benchmark kind or the showcase hands over: position, mesh, padding
typedef struct {
    float pos[3];
    uint32_t tag;
    const Mesh *mesh;
    uint8_t pad[12];
} Entry;

static void quad_mesh(Mesh *m, uint8_t transparency) {
    mesh_init(m);
    int mat = mesh_add_material(m, (Material){.type = MATERIAL_FLAT_COLOR, .texture_slot = -1,
                                              .base_color = {200, 100, 50}, .transparency = transparency});
    mesh_begin_group(m, mat);
    mesh_add_vertex(m, (MeshVertex){.position = {0, 0, 0}, .normal = {0, 1, 0}});
    mesh_add_vertex(m, (MeshVertex){.position = {0, 0, 1}, .normal = {0, 1, 0}});
    mesh_add_vertex(m, (MeshVertex){.position = {1, 0, 1}, .normal = {0, 1, 0}});
    mesh_add_triangle(m, 0, 1, 2);
    mesh_end_group(m);
    mesh_finalize(m);
}

static void test_draw_order_table(void) {
    Mesh opaque, glass;
    quad_mesh(&opaque, 0);
    quad_mesh(&glass, MATERIAL_TRANSPARENCY(128));
    CHECK(!mesh_is_translucent(&opaque) && mesh_is_translucent(&glass));

    // The camera at the origin looking down +Z: depth is z
    Camera cam;
    memset(&cam, 0, sizeof(cam));
    cam.view_dir = (vec3_t){0, 0, 1};

    Entry t[6] = {
        {{0, 0, 10}, 0, &glass, {0}}, {{0, 0, 50}, 1, &opaque, {0}}, {{5, 0, 40}, 2, &glass, {0}},
        {{0, 0, 5}, 3, &opaque, {0}}, {{-5, 3, 40}, 4, &glass, {0}}, {{0, 0, 70}, 5, NULL, {0}},
    };
    int changed = draw_order_table(t, 6, (int)sizeof(Entry), (int)offsetof(Entry, pos),
                                   (int)offsetof(Entry, mesh), &cam);
    // Opaque (and empty) entries in their order, then the glass from z 40, 40 (stable), 10
    static const uint32_t want[6] = {1, 3, 5, 2, 4, 0};
    bool ok = true;
    for (int i = 0; i < 6; i++) ok &= t[i].tag == want[i];
    CHECK(ok);
    CHECK(changed == 5);                                    // tag 4 stays at place 4
    CHECK(t[3].mesh == &glass && t[3].pos[0] == 5.0f && t[5].pos[2] == 10.0f);   // whole entries moved

    // The next frame from the same view: nothing moves
    CHECK(draw_order_table(t, 6, (int)sizeof(Entry), 0, (int)offsetof(Entry, mesh), &cam) == 0);

    // The camera turned round (looking down -Z from z = 100): the glass reverses
    cam.position = (vec3_t){0, 0, 100};
    cam.view_dir = (vec3_t){0, 0, -1};
    changed = draw_order_table(t, 6, (int)sizeof(Entry), 0, (int)offsetof(Entry, mesh), &cam);
    static const uint32_t turned[6] = {1, 3, 5, 0, 2, 4};  // z 10 first (farthest), then 40, 40 in their order
    ok = true;
    for (int i = 0; i < 6; i++) ok &= t[i].tag == turned[i];
    CHECK(ok);
    CHECK(changed == 3);

    // An all-opaque table is left alone
    Entry o[3] = {{{0, 0, 1}, 0, &opaque, {0}}, {{0, 0, 9}, 1, &opaque, {0}}, {{0, 0, 5}, 2, NULL, {0}}};
    CHECK(draw_order_table(o, 3, (int)sizeof(Entry), 0, (int)offsetof(Entry, mesh), &cam) == 0);
    CHECK(o[0].tag == 0 && o[1].tag == 1 && o[2].tag == 2);
    CHECK(draw_order_table(o, 1, (int)sizeof(Entry), 0, (int)offsetof(Entry, mesh), &cam) == 0);

    // View depth: along the view direction, not the distance
    const float p[3] = {30, 0, 60};
    CHECK_NEAR(draw_order_depth(&cam, p), 40.0f, 1e-5);

    mesh_cleanup(&opaque);
    mesh_cleanup(&glass);
}

// The material helpers of mesh.h (Phase 3 S8): the opacity clamped, not
// wrapped; the initialisers leave every field they do not name zero
static void test_draw_order_material_helpers(void) {
    CHECK(MATERIAL_TRANSPARENCY(255) == 0 && MATERIAL_TRANSPARENCY(0) == 255 && MATERIAL_TRANSPARENCY(140) == 115);
    CHECK(MATERIAL_TRANSPARENCY(300) == 0 && MATERIAL_TRANSPARENCY(-5) == 255);
    static const Material s = MATERIAL_FLAT(1, 2, 3, .transparency = MATERIAL_TRANSPARENCY(100));  // a constant
    CHECK(s.type == MATERIAL_FLAT_COLOR && s.texture_slot == -1 && s.base_color[2] == 3 && material_opacity(&s) == 100);
    Material f = MATERIAL_FLAT(9, 8, 7);
    CHECK(f.transparency == 0 && f.flags == 0 && f.shading == MATERIAL_SHADE_FLAT && !f.alpha_cutout);
    Material t = MATERIAL_TEX(5, .alpha_cutout = true);
    CHECK(t.type == MATERIAL_TEXTURED && t.texture_slot == 5 && t.base_color[0] == 255 && t.alpha_cutout &&
          t.transparency == 0 && t.flags == 0);
}

void run_draw_order_tests(void) {
    RUN_TEST(test_draw_order_material_helpers);
    RUN_TEST(test_draw_order_sort);
    RUN_TEST(test_draw_order_back_to_front);
    RUN_TEST(test_draw_order_table);
}

#include <string.h>
#include "test.h"
#include "draw_calls.h"
#include "render/instance.h"
#include "render/texture.h"
#include "debug/profiler.h"

// The engine's instance tables (Wave 5 WC8, render/instance.c): filling,
// capacity, the blob size, the two layouts sharing one block, the pinned
// loops (against stand-ins for mesh_draw() and the shadow calls) and the
// orders. The stand-ins below are also test_scene.c's (draw_calls.h).

// --- Stand-ins for what needs libdragon ---

DrawCall draw_calls[DRAW_CALLS_MAX];
int      draw_call_count;
void draw_calls_reset(void) { draw_call_count = 0; }

static DrawCall *record(int kind, const Camera *cam, const LightConfig *light) {
    DrawCall *c = &draw_calls[draw_call_count < DRAW_CALLS_MAX ? draw_call_count++ : DRAW_CALLS_MAX - 1];
    memset(c, 0, sizeof(*c));
    c->kind = kind;
    c->cam = cam;
    c->light = light;
    return c;
}

void mesh_draw(const Mesh *mesh, const mat4_t *model, const Camera *cam, const LightConfig *light) {
    DrawCall *c = record(CALL_MESH, cam, light);
    c->mesh = mesh;
    c->model = *model;
    c->model_ptr = model;
}

void shadow_begin(const Camera *cam, const LightConfig *light) { record(CALL_SHADOW_BEGIN, cam, light); }
void shadow_end(void) { record(CALL_SHADOW_END, NULL, NULL); }

static void caster(int kind, const Camera *cam, const LightConfig *light, const ShadowCaster *sc) {
    DrawCall *c = record(kind, cam, light);
    c->mesh = sc->mesh;
    c->model = *sc->model;
    c->position = sc->position;
    c->bound = sc->bound_radius;
}
void shadow_draw_blob(const Camera *cam, const LightConfig *light, const ShadowCaster *sc) {
    caster(CALL_BLOB, cam, light, sc);
}
void shadow_draw_projected(const Camera *cam, const LightConfig *light, const ShadowCaster *sc) {
    caster(CALL_PROJECTED, cam, light, sc);
}

// texture.c needs libdragon: this one reverses the table (whole entries of
// `stride` bytes), enough to see that an order reaches every array
static int texture_orders;
void texture_order_table(void *table, int n, int stride, int mesh_offset) {
    (void)mesh_offset;
    texture_orders++;
    uint8_t *t = table, tmp[128];
    for (int i = 0, j = n - 1; i < j; i++, j--) {
        memcpy(tmp, t + i * stride, (size_t)stride);
        memcpy(t + i * stride, t + j * stride, (size_t)stride);
        memcpy(t + j * stride, tmp, (size_t)stride);
    }
}

// The profiler's counters (debug/profiler.c needs libdragon)
bool     g_prof_on;
uint32_t g_prof_ticks[PROF_SLOT_COUNT];
uint16_t g_prof_calls[PROF_SLOT_COUNT];

// --- Helpers ---

static Mesh mesh_a, mesh_b;                 // never drawn for real: the stand-ins only pass them on
static Camera cam;
static LightConfig light;

static void setup(void) {
    instance_clear();
    instance_matrix_clear();
    draw_calls_reset();
    memset(&mesh_a, 0, sizeof(mesh_a));
    memset(&mesh_b, 0, sizeof(mesh_b));
    mesh_a.bound_radius = 2.0f;
    mesh_b.bound_radius = 0.5f;
    camera_init(&cam, &CAMERA_DEFAULT);
    lighting_init(&light);
}

// --- Position, scale and mesh ---

static void test_instance_fill(void) {
    setup();
    CHECK(instance_count() == 0 && instance_get(0) == NULL);
    CHECK(instance_add(&mesh_a, (vec3_t){1, 2, 3}, (vec3_t){10, 40, 20}) == 0);
    CHECK(instance_add(&mesh_b, (vec3_t){4, 5, 6}, (vec3_t){-30, 1, 5}) == 1);
    CHECK(instance_count() == 2);
    Instance *e = instance_get(0);
    CHECK(e && e->mesh == &mesh_a && e->position.y == 2.0f && e->scale.z == 20.0f);
    // The blob's size: the bound over the wider horizontal axis (not the height)
    CHECK_NEAR(e->shadow_bound, 2.0f * 20.0f, 1e-6);
    CHECK_NEAR(instance_get(1)->shadow_bound, 0.5f * 30.0f, 1e-6);   // a mirrored axis counts by its size
    CHECK(instance_get(2) == NULL && instance_get(-1) == NULL);

    // instance_set() rewrites everything, the bound included; out of range: nothing
    instance_set(0, &mesh_b, (vec3_t){7, 8, 9}, (vec3_t){2, 2, 4});
    CHECK(e->mesh == &mesh_b && e->position.x == 7.0f && e->shadow_bound == 0.5f * 4.0f);
    instance_set(5, &mesh_a, (vec3_t){0, 0, 0}, (vec3_t){1, 1, 1});
    CHECK(instance_count() == 2);
    // No mesh: refused, nothing changes
    CHECK(instance_add(NULL, (vec3_t){0, 0, 0}, (vec3_t){1, 1, 1}) == -1);
    instance_set(0, NULL, (vec3_t){0, 0, 0}, (vec3_t){1, 1, 1});
    CHECK(instance_count() == 2 && e->mesh == &mesh_b);

    // The mesh alone (a level of detail): the bound is kept; NULL refused
    instance_get(0)->shadow_bound = 5.0f;
    instance_set_mesh(0, &mesh_a);
    CHECK(e->mesh == &mesh_a && e->shadow_bound == 5.0f && e->position.x == 7.0f);
    instance_set_mesh(0, NULL);
    instance_set_mesh(9, &mesh_b);
    CHECK(e->mesh == &mesh_a);

    instance_truncate(5);                   // more than there are: nothing
    CHECK(instance_count() == 2);
    instance_truncate(1);
    CHECK(instance_count() == 1 && instance_get(1) == NULL);
    instance_clear();
    CHECK(instance_count() == 0);
}

static void test_instance_capacity(void) {
    setup();
    for (int i = 0; i < INSTANCE_MAX; i++) CHECK(instance_add(&mesh_a, (vec3_t){(float)i, 0, 0}, (vec3_t){1, 1, 1}) == i);
    CHECK(instance_count() == INSTANCE_MAX);
    CHECK(instance_add(&mesh_a, (vec3_t){0, 0, 0}, (vec3_t){1, 1, 1}) == -1);   // full: the failure value
    CHECK(instance_count() == INSTANCE_MAX);
    CHECK((int)sizeof(Instance) * INSTANCE_MAX <= ENGINE_INSTANCE_TABLE_BYTES);
    CHECK((int)sizeof(Instance) * INSTANCE_SHADOW_HOT <= ENGINE_INSTANCE_TABLE_HOT);
    // The table is the engine's pinned block
    CHECK((void *)instance_get(0) == (void *)engine_instance_table);
}

// One layout at a time: filling one empties the other
static void test_instance_layouts(void) {
    setup();
    instance_add(&mesh_a, (vec3_t){0, 0, 0}, (vec3_t){1, 1, 1});
    instance_add(&mesh_a, (vec3_t){0, 0, 0}, (vec3_t){1, 1, 1});
    CHECK(instance_matrix_add(&mesh_b, NULL) == 0);
    CHECK(instance_count() == 0 && instance_matrix_count() == 1);
    CHECK(instance_add(&mesh_a, (vec3_t){0, 0, 0}, (vec3_t){1, 1, 1}) == 0);
    CHECK(instance_count() == 1 && instance_matrix_count() == 0);
}

static void test_instance_draw(void) {
    setup();
    instance_add(&mesh_a, (vec3_t){10, 20, 30}, (vec3_t){2, 3, 4});
    instance_add(&mesh_b, (vec3_t){-5, 0, 5}, (vec3_t){1, 1, 1});
    instance_draw(&cam, &light);
    CHECK(draw_call_count == 2);
    const DrawCall *c = &draw_calls[0];
    CHECK(c->kind == CALL_MESH && c->mesh == &mesh_a && c->cam == &cam && c->light == &light);
    // Unrotated: the scale on the diagonal, the position in the last column
    CHECK(c->model.m[0][0] == 2.0f && c->model.m[1][1] == 3.0f && c->model.m[2][2] == 4.0f);
    CHECK(c->model.m[0][1] == 0.0f && c->model.m[1][0] == 0.0f && c->model.m[3][3] == 1.0f);
    CHECK(c->model.m[3][0] == 10.0f && c->model.m[3][1] == 20.0f && c->model.m[3][2] == 30.0f);
    CHECK(draw_calls[1].mesh == &mesh_b && draw_calls[1].model.m[3][0] == -5.0f);

    draw_calls_reset();
    instance_clear();
    instance_draw(&cam, &light);            // an empty table draws nothing
    CHECK(draw_call_count == 0);
}

static void test_instance_shadows(void) {
    setup();
    instance_add(&mesh_a, (vec3_t){10, 20, 30}, (vec3_t){2, 9, 4});
    instance_add(&mesh_b, (vec3_t){-5, 0, 5}, (vec3_t){1, 1, 1});
    instance_get(1)->shadow_bound = 77.0f;  // a size of the game's own

    light.shadow.mode = SHADOW_OFF;         // off: no pass at all
    instance_draw_shadows(&cam, &light);
    CHECK(draw_call_count == 0);

    light.shadow.mode = SHADOW_BLOB;
    g_prof_on = true;
    uint16_t calls = g_prof_calls[PROF_SHADOWS];
    instance_draw_shadows(&cam, &light);
    g_prof_on = false;
    CHECK(g_prof_calls[PROF_SHADOWS] == calls + 1);          // profiled as "shadows"
    CHECK(draw_call_count == 4);
    CHECK(draw_calls[0].kind == CALL_SHADOW_BEGIN && draw_calls[3].kind == CALL_SHADOW_END);
    const DrawCall *a = &draw_calls[1], *b = &draw_calls[2];
    CHECK(a->kind == CALL_BLOB && a->mesh == &mesh_a && a->cam == &cam && a->light == &light);
    CHECK(a->position.x == 10.0f && a->position.z == 30.0f);
    CHECK_NEAR(a->bound, 2.0f * 4.0f, 1e-6);                   // footprint: max(2, 4), not the height 9
    CHECK(a->model.m[1][1] == 9.0f && a->model.m[3][1] == 20.0f);
    CHECK(b->kind == CALL_BLOB && b->bound == 77.0f);

    draw_calls_reset();
    light.shadow.mode = SHADOW_PROJECTED;
    instance_draw_shadows(&cam, &light);
    CHECK(draw_call_count == 4 && draw_calls[1].kind == CALL_PROJECTED && draw_calls[2].kind == CALL_PROJECTED);

    // Only the casters, for a pass of one's own
    draw_calls_reset();
    instance_shadow_casters(&cam, &light);
    CHECK(draw_call_count == 2 && draw_calls[0].kind == CALL_PROJECTED);

    // An empty table: no begin and end either
    draw_calls_reset();
    instance_clear();
    instance_draw_shadows(&cam, &light);
    CHECK(draw_call_count == 0);
}

// --- Model matrix and mesh ---

static mat4_t translation(float x, float y, float z) {
    mat4_t m;
    vec3_t s = {1, 1, 1}, t = {x, y, z};
    mat4_from_srt(&m, &s, 0, 0, 0, &t);
    return m;
}

static void test_instance_matrix(void) {
    setup();
    mat4_t m = translation(1, 2, 3);
    CHECK(instance_matrix_add(&mesh_a, &m) == 0);
    CHECK(instance_matrix_add(&mesh_b, NULL) == 1);             // NULL: identity
    CHECK(instance_matrix_count() == 2);
    CHECK(instance_matrix_mesh(0) == &mesh_a && instance_matrix_mesh(1) == &mesh_b && instance_matrix_mesh(2) == NULL);
    CHECK(memcmp(instance_matrix_model(0), &m, sizeof(m)) == 0);
    const mat4_t *id = instance_matrix_model(1);
    CHECK(id->m[0][0] == 1.0f && id->m[1][1] == 1.0f && id->m[3][3] == 1.0f && id->m[3][0] == 0.0f && id->m[0][1] == 0.0f);
    CHECK(instance_matrix_model(2) == NULL && instance_matrix_model(-1) == NULL);

    // Written in place in update code, a level of detail through set_mesh
    *instance_matrix_model(1) = translation(4, 5, 6);
    instance_matrix_set_mesh(1, &mesh_a);
    instance_matrix_set_mesh(1, NULL);                          // refused
    instance_matrix_set_mesh(7, &mesh_b);                       // out of range: nothing
    CHECK(instance_matrix_mesh(1) == &mesh_a);

    instance_matrix_draw(&cam, &light);
    CHECK(draw_call_count == 2);
    CHECK(draw_calls[0].mesh == &mesh_a && draw_calls[0].model.m[3][2] == 3.0f);
    CHECK(draw_calls[1].mesh == &mesh_a && draw_calls[1].model.m[3][1] == 5.0f);
    // The loop passes the table's own matrices, no copies
    CHECK(draw_calls[0].model_ptr == instance_matrix_model(0) && draw_calls[1].model_ptr == instance_matrix_model(1));
    CHECK(draw_calls[0].cam == &cam && draw_calls[0].light == &light);

    instance_matrix_truncate(1);
    CHECK(instance_matrix_count() == 1);
    // The capacity: the hot part of the block holds every entry
    instance_matrix_clear();
    for (int i = 0; i < INSTANCE_MATRIX_MAX; i++) CHECK(instance_matrix_add(&mesh_a, NULL) == i);
    CHECK(instance_matrix_add(&mesh_a, NULL) == -1);
    CHECK(instance_matrix_count() == INSTANCE_MATRIX_MAX);
    CHECK((void *)instance_matrix_model(0) == (void *)engine_instance_table);
    CHECK((uint8_t *)(instance_matrix_model(INSTANCE_MATRIX_MAX - 1) + 1) <= engine_instance_table + ENGINE_INSTANCE_TABLE_HOT);
}

// --- Orders ---

// A translucent and an opaque finalized mesh (one triangle each), as test_scene.c's
static Mesh glass, solid;
static void build_order_meshes(void) {
    for (int k = 0; k < 2; k++) {
        Mesh *m = k ? &glass : &solid;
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

static void test_instance_orders(void) {
    setup();
    build_order_meshes();
    Camera c;
    memset(&c, 0, sizeof(c));
    c.view_dir = (vec3_t){0, 0, 1};          // at the origin, looking down +Z: depth = z

    // Position layout: glass z10, solid z50, glass z40 -> solid, then glass 40, glass 10
    instance_add(&glass, (vec3_t){0, 0, 10}, (vec3_t){1, 1, 1});
    instance_add(&solid, (vec3_t){0, 0, 50}, (vec3_t){1, 1, 1});
    instance_add(&glass, (vec3_t){0, 0, 40}, (vec3_t){1, 1, 1});
    CHECK(instance_order_back_to_front(&c) > 0);
    CHECK(instance_get(0)->mesh == &solid && instance_get(1)->position.z == 40.0f && instance_get(2)->position.z == 10.0f);
    CHECK(instance_order_back_to_front(&c) == 0);              // in order already
    int orders = texture_orders;
    instance_order_by_texture();
    CHECK(texture_orders == orders + 1 && instance_get(0)->position.z == 10.0f);   // the stand-in reverses

    // Matrix layout: the same, and both arrays move together
    mat4_t m10 = translation(0, 0, 10), m50 = translation(0, 0, 50), m40 = translation(0, 0, 40);
    instance_matrix_add(&glass, &m10);
    instance_matrix_add(&solid, &m50);
    instance_matrix_add(&glass, &m40);
    CHECK(instance_matrix_order_back_to_front(&c) > 0);
    CHECK(instance_matrix_mesh(0) == &solid && instance_matrix_model(0)->m[3][2] == 50.0f);
    CHECK(instance_matrix_mesh(1) == &glass && instance_matrix_model(1)->m[3][2] == 40.0f);
    CHECK(instance_matrix_mesh(2) == &glass && instance_matrix_model(2)->m[3][2] == 10.0f);
    CHECK(instance_matrix_order_back_to_front(&c) == 0);
    instance_matrix_order_by_texture();                         // reversed: both arrays
    CHECK(instance_matrix_mesh(0) == &glass && instance_matrix_model(0)->m[3][2] == 10.0f);
    CHECK(instance_matrix_mesh(2) == &solid && instance_matrix_model(2)->m[3][2] == 50.0f);

    instance_matrix_clear();
    mesh_cleanup(&glass);
    mesh_cleanup(&solid);
}

void run_instance_tests(void) {
    RUN_TEST(test_instance_fill);
    RUN_TEST(test_instance_capacity);
    RUN_TEST(test_instance_layouts);
    RUN_TEST(test_instance_draw);
    RUN_TEST(test_instance_shadows);
    RUN_TEST(test_instance_matrix);
    RUN_TEST(test_instance_orders);
}

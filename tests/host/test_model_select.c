#include "test.h"
#include "model/model_select.h"
#include <stdint.h>
#include <string.h>

// The Tiny3D module's selection arithmetic (src/model/model_select.h, Phase 4
// T5a): names and levels, the switch with hysteresis, the scenery's table
// (objects paired by name and material, the draw order) and its choice per
// frame, the instance table's slots, choice and order; the empty and the full
// table.

static Camera cam;

// A camera at `eye` looking along -Z (the view the tests' parts are laid out for)
static void look_from(float x, float y, float z) {
    camera_init(&cam, &CAMERA_DEFAULT);
    cam.near_plane = 1.0f;
    cam.far_plane = 100000.0f;
    camera_set_fixed(&cam, (vec3_t){x, y, z}, (vec3_t){x, y, z - 100.0f});
    camera_update(&cam);
}

// One frame's choice from the camera, its figures from zero and its
// translucent parts farthest first (as model_scenery_select() does)
static void scenery_pick(ModelSceneryTable *t, bool lod, bool cull, float bias, ModelSceneryStats *st) {
    *st = (ModelSceneryStats){0};
    t->scale = lod ? bias * bias : 0.0f;
    t->cull = cull;
    model_scenery_pick(t, &cam, st);
    model_scenery_far_first(t, &cam, st->translucent);
}

static ModelBox box_at(float x, float y, float z, float half) {
    return (ModelBox){{x - half, y - half, z - half}, {x + half, y + half, z + half}};
}

// --- Names and levels ---------------------------------------------------------------

static void test_names(void) {
    int base;
    CHECK(model_lod_name_level("pines_0l", &base) == 0 && base == 8);
    CHECK(model_lod_name_level("pines_0l_lod1", &base) == 1 && base == 8);
    CHECK(model_lod_name_level("tree_lod3", &base) == 3 && base == 4);
    CHECK(model_lod_name_level("tree_lod4", &base) == 0 && base == 9);     // past MODEL_LOD_MAX_LEVELS: a name
    CHECK(model_lod_name_level("tree_lod0", &base) == 0 && base == 9);
    CHECK(model_lod_name_level("tree_lod12", &base) == 0 && base == 10);
    CHECK(model_lod_name_level("_lod1", &base) == 0 && base == 5);         // no base: a name of its own
    CHECK(model_lod_name_level("a_lod1", &base) == 1 && base == 1);
    CHECK(model_lod_name_level("lanterns_lod", &base) == 0 && base == 12);
    CHECK(model_lod_name_level(NULL, &base) == 0 && base == 0);
    CHECK(model_lod_name_level("x_lod2", NULL) == 2);

    char path[32];
    CHECK(model_lod_path(path, sizeof(path), "rom:/models/tree", 0) && strcmp(path, "rom:/models/tree.t3dm") == 0);
    CHECK(model_lod_path(path, sizeof(path), "rom:/models/tree", 2) &&
          strcmp(path, "rom:/models/tree_lod2.t3dm") == 0);
    char tiny[12];
    CHECK(!model_lod_path(tiny, sizeof(tiny), "rom:/models/tree", 1) && tiny[0] == '\0');
}

// --- The switch and its hysteresis ---------------------------------------------------

static void test_bands(void) {
    ModelLodBands b;
    const float at[3] = {100.0f, 0.0f, 0.0f};
    model_lod_bands_set(&b, 3, at, 0.1f);
    CHECK(b.levels == 3);
    CHECK_NEAR(b.mid[1], 100.0f * 100.0f, 1e-2);
    CHECK_NEAR(b.up[1], 110.0f * 110.0f, 1e-2);
    CHECK_NEAR(b.down[1], 90.0f * 90.0f, 1e-2);
    CHECK_NEAR(b.mid[2], 200.0f * 200.0f, 1e-2);                    // 0: twice the level before
    // A first choice has no hysteresis
    CHECK(model_lod_pick(&b, 99.0f * 99.0f, MODEL_LOD_NONE) == 0);
    CHECK(model_lod_pick(&b, 101.0f * 101.0f, MODEL_LOD_NONE) == 1);
    CHECK(model_lod_pick(&b, 250.0f * 250.0f, MODEL_LOD_NONE) == 2);
    CHECK(model_lod_pick(&b, 250.0f * 250.0f, 7) == 2);             // any prev out of range is a first choice

    // At the switching distance: a camera wobbling +-8 % around it never
    // flips the level it has, either way; past the band it switches once
    for (int start = 0; start < 2; start++) {
        int level = start, flips = 0;
        for (int f = 0; f < 1000; f++) {
            const float d = 100.0f * (1.0f + 0.08f * ((f % 7) - 3) / 3.0f);
            const int next = model_lod_pick(&b, d * d, level);
            flips += next != level;
            level = next;
        }
        CHECK(flips == 0 && level == start);
    }
    int level = 0;
    level = model_lod_pick(&b, 111.0f * 111.0f, level);
    CHECK(level == 1);
    level = model_lod_pick(&b, 91.0f * 91.0f, level);
    CHECK(level == 1);                                              // still above 90: kept
    level = model_lod_pick(&b, 89.0f * 89.0f, level);
    CHECK(level == 0);
    CHECK(model_lod_pick(&b, 1e9f, 0) == 2);                        // far: both switches at once
    CHECK(model_lod_pick(&b, 0.0f, 2) == 0);

    // Hysteresis 0: the plain switch points, "above" exclusive
    model_lod_bands_set(&b, 2, at, 0.0f);
    CHECK(model_lod_pick(&b, 100.0f * 100.0f, 0) == 0 && model_lod_pick(&b, 100.0f * 100.0f, 1) == 0);
    CHECK(model_lod_pick(&b, 100.5f * 100.5f, 0) == 1 && model_lod_pick(&b, 100.5f * 100.5f, 1) == 1);

    // Defaults and clamps: level 1 without a switch point takes the default
    // ratio; a switch point not above the one before doubles it; hysteresis
    // clamped to 0 .. 0.5 (NaN: 0)
    const float bad[3] = {0.0f, 50.0f, 0.0f};
    model_lod_bands_set(&b, 4, bad, 0.9f);
    CHECK_NEAR(b.mid[1], MODEL_LOD_DEFAULT_RATIO * MODEL_LOD_DEFAULT_RATIO, 1e-3);
    CHECK_NEAR(b.mid[2], 50.0f * 50.0f, 1e-2);
    CHECK_NEAR(b.mid[3], 100.0f * 100.0f, 1e-2);
    CHECK_NEAR(b.up[2], 75.0f * 75.0f, 1e-2);                       // 50 * 1.5
    model_lod_bands_set(&b, 2, at, NAN);
    CHECK_NEAR(b.up[1], b.down[1], 1e-3);
    model_lod_bands_set(&b, 9, NULL, 0.1f);
    CHECK(b.levels == MODEL_LOD_MAX_LEVELS);
    model_lod_bands_set(&b, 0, NULL, 0.1f);
    CHECK(b.levels == 1 && model_lod_pick(&b, 1e9f, MODEL_LOD_NONE) == 0);
}

// --- The scenery's table: pairing and order -----------------------------------------

// A model in the importer's order (by name): two-material objects, twins with
// fewer materials, a twin without its full level, a level after a gap, parts
// without a material, translucent parts and a translucent object with levels
#define PARTS 16
static ModelSceneryIn in[PARTS];
static ModelSceneryPart part[PARTS];
static ModelSceneryObject object[PARTS];
static uint16_t list[PARTS];
static float key[PARTS];

static void make_in(void) {
    static const struct { const char *name; int mat; bool translucent; } p[PARTS] = {
        {"gate", 3, false}, {"gate", 4, false}, {"glass", 7, true}, {"glass_lod1", 7, true},
        {"lanterns_0", 5, false}, {"lanterns_0", 6, false}, {"lanterns_0_lod1", 6, false},
        {"pines_0l", 1, false}, {"pines_0l", 2, false}, {"pines_0l_lod1", 1, false}, {"pines_0l_lod1", 2, false},
        {"ridges", -1, false}, {"rocks_lod2", 0, false}, {"terrain", 0, false}, {"terrain_lod2", 0, false},
        {"water", 7, true},
    };
    for (int i = 0; i < PARTS; i++) {
        in[i] = (ModelSceneryIn){.name = p[i].name, .box = box_at(0.0f, 0.0f, -500.0f - 10.0f * i, 10.0f),
                                 .material = (int16_t)p[i].mat, .triangles = (uint16_t)(10 + i),
                                 .translucent = p[i].translucent};
    }
    // The pines: the trunks low, the foliage high and wider, both levels alike
    in[7].box = in[9].box = box_at(0.0f, 0.0f, -1000.0f, 50.0f);
    in[8].box = in[10].box = box_at(0.0f, 200.0f, -1000.0f, 100.0f);
}

static ModelSceneryTable table_of(int n) {
    return (ModelSceneryTable){.part = part, .object = object, .list = list, .key = key, .parts = (uint16_t)n};
}

static const ModelLodRule rules[] = {
    {.prefix = "pines", .distance = {26.0f * 64.0f}},
    {.prefix = "lanterns", .distance = {14.0f * 64.0f, 28.0f * 64.0f}},
    {.prefix = "gate", .distance = {0.0f}},                         // no distance: as if no rule
};

static void test_plan(void) {
    make_in();
    ModelSceneryTable t = table_of(PARTS);
    ModelSceneryPlan plan;
    model_scenery_plan(&t, in, PARTS, rules, 3, MODEL_LOD_DEFAULT_RATIO, 0.1f, &plan);
    // Opaque by material (none first), file order within one; translucent last
    static const uint16_t want[PARTS] = {11, 12, 13, 14, 7, 9, 8, 10, 0, 1, 4, 5, 6, 2, 3, 15};
    int same = 0;
    for (int k = 0; k < PARTS; k++) same += part[k].part == want[k];
    CHECK(same == PARTS);
    CHECK(t.parts == PARTS && t.opaque_parts == 13 && t.translucent_parts == 3);
    CHECK(plan.opaque == 13 && plan.translucent == 3);
    CHECK(plan.objects == 3 && t.objects == 3);
    CHECK(plan.ruled == 2);                                         // pines and lanterns; the gate has no levels
    CHECK(plan.unpaired == 1 && plan.skipped == 1);

    // The pines: every part, both materials and both levels, one object
    const int pines = part[4].object;
    CHECK(pines != MODEL_SCENERY_ALWAYS);
    CHECK(part[5].object == pines && part[6].object == pines && part[7].object == pines);
    CHECK(part[4].level == 0 && part[6].level == 0 && part[5].level == 1 && part[7].level == 1);
    // ... measured from its level-0 parts' box, both materials: not from the
    // trunks' centre alone (y 0) but from the whole (y -50 .. 300)
    CHECK_NEAR(object[pines].at.x, 0.0f, 1e-3);
    CHECK_NEAR(object[pines].at.y, 125.0f, 1e-3);
    CHECK_NEAR(object[pines].at.z, -1000.0f, 1e-3);
    CHECK_NEAR(object[pines].bands.mid[1], 1664.0f * 1664.0f, 1.0);
    CHECK(object[pines].bands.levels == 2 && object[pines].level == MODEL_LOD_NONE);
    // The lanterns: the level-1 twin has one material of two; two distances by rule
    const int lanterns = part[10].object;
    CHECK(lanterns != MODEL_SCENERY_ALWAYS && lanterns != pines);
    CHECK(part[11].object == lanterns && part[12].object == lanterns);
    CHECK(part[10].level == 0 && part[11].level == 0 && part[12].level == 1);
    CHECK_NEAR(object[lanterns].bands.mid[1], 896.0f * 896.0f, 1.0);
    // The glass: a translucent object, its distance by the default ratio
    // (8 times the radius of its level-0 box: half its diagonal, 10 sqrt 3)
    const int glass = part[13].object;
    CHECK(glass != MODEL_SCENERY_ALWAYS && part[14].object == glass && part[14].level == 1);
    CHECK_NEAR(object[glass].bands.mid[1], (8.0f * 17.3205f) * (8.0f * 17.3205f), 2.0);
    // Without levels: the ridges, the gate, the water; rocks_lod2 has no full
    // level (drawn always); terrain_lod2 follows a missing level 1 (never drawn)
    CHECK(part[0].object == MODEL_SCENERY_ALWAYS && part[0].level == 0);
    CHECK(part[1].object == MODEL_SCENERY_ALWAYS && part[1].level == 0);         // rocks_lod2
    CHECK(part[2].object == MODEL_SCENERY_ALWAYS && part[2].level == 0);         // terrain
    CHECK(part[3].level == MODEL_LOD_NONE);                                      // terrain_lod2
    CHECK(part[8].object == MODEL_SCENERY_ALWAYS && part[15].object == MODEL_SCENERY_ALWAYS);
    // The spheres: the box's centre and half its diagonal
    CHECK_NEAR(part[4].radius, 50.0f * 1.73205f, 1e-2);
    CHECK(part[4].triangles == 17);
}

static bool listed(const uint16_t *l, int n, int p) {
    for (int i = 0; i < n; i++) {
        if (l[i] == p) return true;
    }
    return false;
}

static void test_pick(void) {
    make_in();
    // The parts away from the pines out of the way: a translucent pair to
    // order, one part behind the camera
    in[2].box = in[3].box = box_at(0.0f, 0.0f, -300.0f, 50.0f);     // glass, near: its full level
                                                                    //   to 8 x 86.6 units
    in[15].box = box_at(0.0f, 0.0f, -600.0f, 10.0f);                // water, farther
    in[0].box = box_at(0.0f, 0.0f, 500.0f, 10.0f);                  // a gate part behind the camera
    ModelSceneryTable t = table_of(PARTS);
    model_scenery_plan(&t, in, PARTS, rules, 3, MODEL_LOD_DEFAULT_RATIO, 0.1f, NULL);
    ModelSceneryStats st;

    // 1,000 units from the pines: their full level, both materials
    look_from(0.0f, 125.0f, 0.0f);
    scenery_pick(&t, true, true, 1.0f, &st);
    const uint16_t *opq = t.list, *tr = t.list + t.opaque_parts;
    CHECK(listed(opq, st.opaque, 7) && listed(opq, st.opaque, 8));
    CHECK(!listed(opq, st.opaque, 9) && !listed(opq, st.opaque, 10));
    CHECK(!listed(opq, st.opaque, 0) && st.culled >= 1);           // behind the camera
    CHECK(!listed(opq, st.opaque, 14));                             // terrain_lod2: never
    CHECK(listed(opq, st.opaque, 12));                              // rocks_lod2: always
    // The translucent ones, farthest first: the water (600), the glass (300)
    CHECK(st.translucent == 2 && tr[0] == 15 && tr[1] == 2);
    CHECK(st.objects_at[0] + st.objects_at[1] == 3);
    // The opaque list keeps the table's (material) order
    int last = -1, ordered = 1;
    for (int i = 0; i < st.opaque; i++) {
        int at = -1;
        for (int k = 0; k < PARTS; k++) {
            if (part[k].part == opq[i]) at = k;
        }
        ordered &= at > last;
        last = at;
    }
    CHECK(ordered);
    uint32_t tris = 0;
    for (int i = 0; i < st.opaque; i++) tris += in[opq[i]].triangles;
    for (int i = 0; i < st.translucent; i++) tris += in[tr[i]].triangles;
    CHECK(st.triangles == tris);

    // Without the frustum test the part behind is drawn
    scenery_pick(&t, true, false, 1.0f, &st);
    CHECK(listed(t.list, st.opaque, 0) && st.culled == 0);

    // At the switching distance (1,664): the level the object has is kept
    // within +-10 %, whichever it is; both materials always at one level
    const int pines = part[4].object;
    for (int start = 0; start < 2; start++) {
        model_scenery_forget_levels(&t);
        look_from(0.0f, 125.0f, -1000.0f + (start ? 1740.0f : 1590.0f));      // a first choice: 0 or 1
        scenery_pick(&t, true, true, 1.0f, &st);
        CHECK(object[pines].level == start);
        int flips = 0, mixed = 0;
        for (int f = 0; f < 200; f++) {
            const float d = 1664.0f * (1.0f + 0.08f * ((f % 5) - 2) / 2.0f);
            look_from(0.0f, 125.0f, -1000.0f + d);
            scenery_pick(&t, true, true, 1.0f, &st);
            flips += object[pines].level != start;
            const bool full = listed(t.list, st.opaque, 7) && listed(t.list, st.opaque, 8);
            const bool plain = listed(t.list, st.opaque, 9) && listed(t.list, st.opaque, 10);
            mixed += full == plain;                                 // exactly one level drawn, whole
        }
        CHECK(flips == 0 && mixed == 0);
    }
    // Past the band, it switches
    look_from(0.0f, 125.0f, -1000.0f + 1900.0f);
    scenery_pick(&t, true, true, 1.0f, &st);
    CHECK(object[pines].level == 1 && listed(t.list, st.opaque, 9) && listed(t.list, st.opaque, 10));
    // LOD off: the full level however far; a bias of 2: the plain level from half the distance
    scenery_pick(&t, false, true, 1.0f, &st);
    CHECK(object[pines].level == 0 && listed(t.list, st.opaque, 7) && st.objects_at[0] == 3);
    model_scenery_forget_levels(&t);
    look_from(0.0f, 125.0f, 0.0f);                                  // 1,000 units: 2,000 with the bias
    scenery_pick(&t, true, true, 2.0f, &st);
    CHECK(object[pines].level == 1);

    // The empty table: nothing listed, nothing touched
    ModelSceneryTable empty = table_of(0);
    ModelSceneryPlan plan;
    model_scenery_plan(&empty, in, 0, rules, 3, MODEL_LOD_DEFAULT_RATIO, 0.1f, &plan);
    CHECK(empty.parts == 0 && empty.objects == 0 && plan.opaque == 0);
    scenery_pick(&empty, true, true, 1.0f, &st);
    CHECK(st.opaque == 0 && st.translucent == 0 && st.triangles == 0);
}

static void test_far_first(void) {
    uint16_t idx[6] = {0, 1, 2, 3, 4, 5};
    float k[6] = {3, 1, 4, 1, 5, 9};
    model_select_far_first(idx, k, 6);
    static const uint16_t want[6] = {5, 4, 2, 0, 1, 3};             // 1 before 3: equal keys keep their order
    CHECK(memcmp(idx, want, sizeof(want)) == 0);
    CHECK(k[0] == 9 && k[5] == 1);
    model_select_far_first(idx, k, 0);                              // nothing to order
    model_select_far_first(idx, k, 1);
    CHECK(idx[0] == 5);
}

// An opaque decal comes after every other opaque part, whatever its material:
// it draws only where its surface is drawn already (materials in file order
// would put the sign, material 0, before the wall under it, material 2)
static void test_decal_order(void) {
    static const struct { const char *name; int mat; bool translucent, decal; } p[] = {
        {"glass", 0, true, false}, {"sign", 0, false, true}, {"rock", 1, false, false},
        {"wall", 2, false, false}, {"moss", 3, false, true}, {"veil", 1, true, true},
    };
    const int n = (int)(sizeof(p) / sizeof(p[0]));
    for (int i = 0; i < n; i++) {
        in[i] = (ModelSceneryIn){.name = p[i].name, .box = box_at(0.0f, 0.0f, -100.0f * (float)(i + 1), 10.0f),
                                 .material = (int16_t)p[i].mat, .triangles = 1, .translucent = p[i].translucent,
                                 .decal = p[i].decal};
    }
    ModelSceneryTable t = table_of(n);
    model_scenery_plan(&t, in, n, NULL, 0, MODEL_LOD_DEFAULT_RATIO, 0.1f, NULL);
    // rock, wall; then the decals sign, moss; then the translucent glass and veil (a translucent decal)
    static const uint16_t want[] = {2, 3, 1, 4, 0, 5};
    int same = 0;
    for (int k = 0; k < n; k++) same += part[k].part == want[k];
    CHECK(same == n);
    CHECK(t.opaque_parts == 4 && t.translucent_parts == 2);
}

// --- Names a developer may get wrong, rules without a prefix ------------------------------

static void test_suspect_names(void) {
    // A Blender duplicate's name, a suffix with more after it, a level past the
    // last: none is a level; each is an object of its own, drawn always, and
    // the plan counts them for the SCENERY row
    int base;
    CHECK(model_lod_name_level("foo_lod1x", &base) == 0 && base == 9);
    CHECK(model_lod_name_level("pines_0l_lod1.001", &base) == 0 && base == 17);
    static const char *const names[] = {"tree", "tree_lod1", "pines_0l_lod1.001", "foo_lod1x", "bush_lod4",
                                        "lodge", "my_lod_house"};
    const int n = (int)(sizeof(names) / sizeof(names[0]));
    for (int i = 0; i < n; i++) {
        in[i] = (ModelSceneryIn){.name = names[i], .box = box_at(0.0f, 0.0f, -100.0f * (float)(i + 1), 10.0f),
                                 .material = 0, .triangles = 1};
    }
    ModelSceneryTable t = table_of(n);
    ModelSceneryPlan plan;
    model_scenery_plan(&t, in, n, NULL, 0, MODEL_LOD_DEFAULT_RATIO, 0.1f, &plan);
    CHECK(plan.suspect == 3 && plan.objects == 1);                  // "lodge", "my_lod_house": no digit, names
    for (int k = 0; k < n; k++) {
        if (part[k].part == 2) CHECK(part[k].object == MODEL_SCENERY_ALWAYS && part[k].level == 0);
    }
}

static void test_rule_prefixes(void) {
    // A NULL prefix is skipped; the empty prefix matches every name (a catch-all)
    in[0] = (ModelSceneryIn){.name = "rock", .box = box_at(0.0f, 0.0f, -100.0f, 10.0f), .triangles = 1};
    in[1] = (ModelSceneryIn){.name = "rock_lod1", .box = box_at(0.0f, 0.0f, -100.0f, 10.0f), .triangles = 1};
    const ModelLodRule only_null[] = {{.prefix = NULL, .distance = {100.0f}}};
    const ModelLodRule catch_all[] = {{.prefix = NULL, .distance = {100.0f}}, {.prefix = "", .distance = {300.0f}}};
    ModelSceneryTable t = table_of(2);
    ModelSceneryPlan plan;
    model_scenery_plan(&t, in, 2, only_null, 1, MODEL_LOD_DEFAULT_RATIO, 0.0f, &plan);
    CHECK(plan.objects == 1 && plan.ruled == 0);                    // the default ratio: 8 x 10 sqrt 3
    CHECK_NEAR(object[0].bands.mid[1], (8.0f * 17.3205f) * (8.0f * 17.3205f), 2.0);
    model_scenery_plan(&t, in, 2, catch_all, 2, MODEL_LOD_DEFAULT_RATIO, 0.0f, &plan);
    CHECK(plan.objects == 1 && plan.ruled == 1);
    CHECK_NEAR(object[0].bands.mid[1], 300.0f * 300.0f, 1e-2);
}

// --- Instances --------------------------------------------------------------------------

#define CAP    8
#define GROUPS (2 * MODEL_LOD_MAX_LEVELS + 1)
#define GUARD  4                        // entries past each array the placement must never write
static ModelInstanceSlot slot[CAP];
static ModelInstanceKind kind[2];
static uint16_t visible[CAP], far[CAP], group[GROUPS + GUARD], run_start[CAP + 1 + GUARD];
static uint8_t run_group[CAP + GUARD];
static float far_key[CAP];
static const void *mats[CAP + GUARD], *mat_of[CAP];
static ModelMatrixFP statics[CAP], ring[CAP];
#define STALE    ((const void *)&kind[1])   // a matrix of another frame: never left in a place
#define SENTINEL 0xBEEF

static ModelInstanceTable instance_table(void) {
    memset(slot, 0, sizeof(slot));
    for (int g = 0; g < GUARD; g++) {
        group[GROUPS + g] = SENTINEL;
        run_start[CAP + 1 + g] = SENTINEL;
        run_group[CAP + g] = 0xEE;
        mats[CAP + g] = STALE;
    }
    return (ModelInstanceTable){.slot = slot, .kind = kind, .visible = visible, .far = far, .key = far_key,
                                .group = group, .mats = mats, .mat_of = mat_of, .run_start = run_start,
                                .run_group = run_group, .statics = statics, .count = 0, .capacity = CAP,
                                .kinds = 2};
}

static bool guards_intact(void) {
    bool ok = true;
    for (int g = 0; g < GUARD; g++) {
        ok &= group[GROUPS + g] == SENTINEL && run_start[CAP + 1 + g] == SENTINEL && run_group[CAP + g] == 0xEE &&
              mats[CAP + g] == STALE;
    }
    return ok;
}

static void kinds_setup(void) {
    kind[0] = (ModelInstanceKind){.radius = 10.0f, .opaque = 1};
    model_lod_bands_set(&kind[0].bands, 1, NULL, 0.1f);
    kind[1] = (ModelInstanceKind){.radius = 10.0f, .opaque = 3, .translucent = 1};
    const float ratio[3] = {8.0f, 0.0f, 0.0f};
    model_lod_bands_set(&kind[1].bands, 2, ratio, 0.1f);
}

// One choice, the group counts from zero (as model_instances_select() does)
static int ipick(ModelInstanceTable *t, bool lod, bool cull, float bias, bool new_frame, int *moving,
                 ModelInstanceStats *st) {
    memset(group, 0, sizeof(uint16_t) * GROUPS);
    t->scale = lod ? bias * bias : 0.0f;
    t->cull = cull;
    t->new_frame = new_frame;
    const int n = model_instances_pick(t, &cam, st);
    t->chosen = true;
    *moving = t->moving;
    return n;
}

// The plan and the placement as model_instances.c runs them after a choice,
// with ring_n of the ring's slots; every place and matrix left by an earlier
// frame first (STALE), so that what the placement leaves can be told apart
static int iplace(ModelInstanceTable *t, int n, int ring_n, bool ordered, ModelInstanceStats *st) {
    for (int k = 0; k < CAP; k++) mats[k] = mat_of[k] = STALE;
    t->ring = ring;
    t->ring_n = (uint16_t)ring_n;
    const int left = model_instances_plan(t, n, ordered);
    return model_instances_place(t, left, st);
}

static void put(ModelInstanceTable *t, int k, float x, float y, float z, uint8_t flags) {
    const int i = model_instances_slot_take(t);
    ModelInstanceSlot *s = &slot[i];
    s->flags |= flags;
    s->kind = (uint8_t)k;
    s->centre = (vec3_t){x, y, z};
    s->radius = 10.0f;
    s->size2 = 1.0f / 100.0f;
    for (int w = 0; w < 8; w++) s->fixed.w[w] = 0x1000u * (uint64_t)(i + 1) + (uint64_t)w;
}

static bool copied(const ModelMatrixFP *m, int i) {
    return memcmp(m, &slot[i].fixed, sizeof(*m)) == 0;
}

static void test_slots(void) {
    ModelInstanceTable t = instance_table();
    for (int i = 0; i < CAP; i++) CHECK(model_instances_slot_take(&t) == i);
    CHECK(model_instances_slot_take(&t) == -1 && t.count == CAP);   // the full table
    slot[3].flags |= MODEL_SLOT_USED | MODEL_INSTANCE_STATIC;
    t.chosen = true;
    model_instances_slot_release(&t, 3);
    CHECK(!t.chosen);                                               // a change: the next draw chooses again
    CHECK(t.count == CAP && (slot[3].flags & MODEL_SLOT_FREE));
    t.chosen = true;
    CHECK(model_instances_slot_take(&t) == 3);                      // the hole first
    CHECK(!t.chosen);
    CHECK(slot[3].flags == MODEL_SLOT_USED);                        // a frame may still read its static matrix
    CHECK(slot[3].level == MODEL_LOD_NONE);
    model_instances_slot_release(&t, 6);
    model_instances_slot_release(&t, 7);
    CHECK(t.count == 6);                                            // the free end is trimmed
    model_instances_slot_release(&t, 5);
    CHECK(t.count == 5);
    CHECK(model_instances_slot_take(&t) == 5 && t.count == 6);
    model_instances_slot_release(&t, 42);                           // out of range: nothing
    CHECK(t.count == 6);
    t.chosen = true;
    model_instances_changed(&t);
    CHECK(!t.chosen);
    // The empty table: nothing visible, no run, nothing placed
    ModelInstanceTable e = instance_table();
    ModelInstanceStats st = {0};
    int moving = -1;
    look_from(0.0f, 0.0f, 0.0f);
    CHECK(ipick(&e, true, true, 1.0f, true, &moving, &st) == 0 && moving == 0);
    CHECK(iplace(&e, 0, 0, true, &st) == 0 && e.runs == 0 && run_start[0] == 0 && st.moving == 0);
    CHECK(iplace(&e, 0, 0, false, &st) == 0 && e.runs == 0);
    CHECK(guards_intact());
}

// Eight slots, seven in use: in view or not, hidden, static, moved static, removed
static ModelInstanceTable seven(void) {
    kinds_setup();
    ModelInstanceTable t = instance_table();
    put(&t, 0, 0.0f, 0.0f, -100.0f, 0);                             // 0: moving, in view
    put(&t, 1, 0.0f, 0.0f, -50.0f, 0);                              // 1: 5 radii: level 0, translucent parts
    put(&t, 1, 0.0f, 0.0f, -200.0f, 0);                             // 2: 20 radii: level 1, opaque only
    put(&t, 0, 0.0f, 0.0f, 100.0f, 0);                              // 3: behind the camera
    put(&t, 0, 0.0f, 0.0f, -100.0f, MODEL_INSTANCE_HIDDEN);         // 4: hidden
    put(&t, 0, 10.0f, 0.0f, -100.0f, MODEL_INSTANCE_STATIC);        // 5: static
    put(&t, 1, 0.0f, 0.0f, -60.0f, MODEL_INSTANCE_STATIC);          // 6: static, moved: two frames on the ring
    slot[6].flags |= MODEL_SLOT_USED;
    slot[6].hold = 2;
    put(&t, 0, 0.0f, 0.0f, -100.0f, 0);                             // 7: removed below
    model_instances_slot_release(&t, 7);
    return t;
}

static void test_instances(void) {
    ModelInstanceTable t = seven();
    CHECK(t.count == 7);
    look_from(0.0f, 0.0f, 0.0f);
    ModelInstanceStats st = {0};
    int moving;
    const int n = ipick(&t, true, true, 1.0f, true, &moving, &st);
    CHECK(n == 5 && st.visible == 5 && st.culled == 1);
    static const uint16_t want_visible[5] = {0, 1, 2, 5, 6};
    CHECK(memcmp(visible, want_visible, sizeof(want_visible)) == 0);
    CHECK(slot[1].level == 0 && slot[2].level == 1 && slot[6].level == 0);
    // The groups' counts (kind * 4 + level, at [group + 1]): the levels' figures
    CHECK(group[0 + 1] == 2 && group[4 + 1] == 2 && group[5 + 1] == 1 && group[1 + 1] == 0);
    CHECK(moving == 4);                                             // 0, 1, 2 and 6 (hold 1 left); 5 is static
    CHECK(slot[6].hold == 1 && !(slot[6].flags & MODEL_SLOT_STALE));
    CHECK(st.translucent == 2 && far[0] == 1 && far[1] == 6);       // table order; the keys their squared distances
    CHECK_NEAR(far_key[0], 2500.0f, 1e-2);
    model_select_far_first(far, far_key, st.translucent);
    CHECK(far[0] == 6 && far[1] == 1);

    // The placement, ordered: three runs (kind 0, kind 1 level 0, kind 1
    // level 1), table order within each; the ring's slots go to the moving
    // ones in table order (0, 1, 2, then 6 on its hold), the static one its own
    CHECK(iplace(&t, n, moving, true, &st) == 5 && st.moving == 4);
    CHECK(t.runs == 3 && run_start[0] == 0 && run_start[1] == 2 && run_start[2] == 4 && run_start[3] == 5);
    CHECK(run_group[0] == 0 && run_group[1] == 4 && run_group[2] == 5);
    CHECK(mats[0] == &ring[0] && mats[1] == &statics[5] && mats[2] == &ring[1] && mats[3] == &ring[3] &&
          mats[4] == &ring[2]);
    CHECK(mat_of[0] == &ring[0] && mat_of[6] == &ring[3] && mat_of[5] == &statics[5]);
    CHECK(copied(&ring[0], 0) && copied(&ring[1], 1) && copied(&ring[2], 2) && copied(&ring[3], 6));
    CHECK(slot[5].flags & MODEL_SLOT_USED);                         // handed to a frame
    CHECK(t.dropped == 0 && guards_intact());

    // In table order: a run each
    ModelInstanceStats su = {0};
    const int nu = ipick(&t, true, true, 1.0f, false, &moving, &su);
    CHECK(iplace(&t, nu, moving, false, &su) == 5 && t.runs == 5 && run_start[5] == 5);
    CHECK(mats[0] == &ring[0] && mats[1] == &ring[1] && mats[2] == &ring[2] && mats[3] == &statics[5] &&
          mats[4] == &ring[3]);
    CHECK(run_group[0] == 0 && run_group[1] == 4 && run_group[2] == 5 && run_group[3] == 0 && run_group[4] == 4);
    CHECK(guards_intact());

    // The same frame again (another camera): the hold is not counted twice
    ModelInstanceStats st2 = {0};
    ipick(&t, true, true, 1.0f, false, &moving, &st2);
    CHECK(slot[6].hold == 1 && moving == 4);
    // The next frame: the hold runs out, its static matrix is to be written, no ring slot
    ipick(&t, true, true, 1.0f, true, &moving, &st2);
    CHECK(slot[6].hold == 0 && (slot[6].flags & MODEL_SLOT_STALE) && moving == 3);
    CHECK(iplace(&t, 5, moving, true, &st2) == 5 && mat_of[6] == &statics[6] && copied(&statics[6], 6));
    CHECK(!(slot[6].flags & MODEL_SLOT_STALE));                     // written, then no more

    // LOD off: level 0 for all; a bias of 4 takes instance 1 (5 radii) to 20: level 1
    ipick(&t, false, true, 1.0f, false, &moving, &st2);
    CHECK(slot[2].level == 0);
    for (int i = 0; i < t.count; i++) slot[i].level = MODEL_LOD_NONE;
    ipick(&t, true, true, 4.0f, false, &moving, &st2);
    CHECK(slot[1].level == 1);
    // Without the frustum test: the one behind too
    ModelInstanceStats st3 = {0};
    CHECK(ipick(&t, true, false, 1.0f, false, &moving, &st3) == 6 && st3.culled == 0);

    // Hysteresis at the switching ratio (8 radii, 80 units): kept within +-10 %
    for (int i = 0; i < t.count; i++) slot[i].level = MODEL_LOD_NONE;
    int flips = 0;
    look_from(0.0f, 0.0f, -200.0f + 84.0f);                         // 84: a first choice, level 1
    ipick(&t, true, false, 1.0f, false, &moving, &st3);
    CHECK(slot[2].level == 1);
    for (int f = 0; f < 100; f++) {
        look_from(0.0f, 0.0f, -200.0f + 73.0f + (float)(f % 15));  // 73 .. 87
        ipick(&t, true, false, 1.0f, false, &moving, &st3);
        flips += slot[2].level != 1;
    }
    CHECK(flips == 0);
    look_from(0.0f, 0.0f, -200.0f + 71.0f);
    ipick(&t, true, false, 1.0f, false, &moving, &st3);
    CHECK(slot[2].level == 0);

    // A level with nothing to draw (a chain level whose model is empty) is skipped
    kind[1].opaque = 1;
    for (int i = 0; i < t.count; i++) slot[i].level = MODEL_LOD_NONE;
    look_from(0.0f, 0.0f, 0.0f);
    ModelInstanceStats st4 = {0};
    CHECK(ipick(&t, true, true, 1.0f, false, &moving, &st4) == 4);
}

static void test_shortfall(void) {
    // Two ring slots for four moving instances: the first two moving ones in
    // table order are placed, the other two dropped in the plan; the static
    // one keeps its group, and no place is empty or another frame's
    ModelInstanceTable t = seven();
    look_from(0.0f, 0.0f, 0.0f);
    ModelInstanceStats st = {0};
    int moving;
    const int n = ipick(&t, true, true, 1.0f, true, &moving, &st);
    CHECK(n == 5 && moving == 4);
    for (int k = 0; k < CAP; k++) mat_of[k] = STALE;
    CHECK(iplace(&t, n, 2, true, &st) == 3 && t.dropped == 2 && st.moving == 2);
    CHECK(t.runs == 2 && run_group[0] == 0 && run_group[1] == 4 && run_start[2] == 3);
    CHECK(mats[0] == &ring[0] && mats[1] == &statics[5] && mats[2] == &ring[1]);
    CHECK(mat_of[2] == NULL && mat_of[6] == NULL);                  // dropped: their translucent parts too
    CHECK(guards_intact());
    // No slot at all: the static one alone, in its group
    ModelInstanceStats s0 = {0};
    const int n0 = ipick(&t, true, true, 1.0f, false, &moving, &s0);
    CHECK(iplace(&t, n0, 0, true, &s0) == 1 && t.dropped == 4 && t.runs == 1 && mats[0] == &statics[5]);
    // In table order the same
    ModelInstanceStats s1 = {0};
    const int n1 = ipick(&t, true, true, 1.0f, false, &moving, &s1);
    CHECK(iplace(&t, n1, 3, false, &s1) == 4 && t.dropped == 1 && t.runs == 4 && guards_intact());
}

static void test_changed_between(void) {
    look_from(0.0f, 0.0f, 0.0f);
    int moving;
    // (a) A static instance a frame has drawn is moved between the choice and
    // the draw: it now needs a ring slot the choice did not count
    {
        kinds_setup();
        ModelInstanceTable t = instance_table();
        put(&t, 0, 0.0f, 0.0f, -100.0f, 0);                         // moving
        put(&t, 0, 10.0f, 0.0f, -100.0f, MODEL_INSTANCE_STATIC | MODEL_SLOT_USED);
        ModelInstanceStats st = {0};
        const int n = ipick(&t, true, true, 1.0f, true, &moving, &st);
        CHECK(n == 2 && moving == 1);
        slot[1].hold = 3;                                           // what model_instances_set() does to it ...
        model_instances_changed(&t);                                // ... and the choice is no longer kept
        CHECK(!t.chosen);
        // Placed on the old choice anyway: no ring slot left for it, so no
        // matrix and an empty place, never another frame's matrix
        CHECK(iplace(&t, n, moving, true, &st) == 1);
        CHECK(mats[0] == &ring[0] && mats[1] == NULL && mat_of[1] == NULL && guards_intact());
        // Chosen again in the same frame (what the draw does now): both
        // placed, the hold not counted down a second time
        ModelInstanceStats s2 = {0};
        CHECK(ipick(&t, true, true, 1.0f, false, &moving, &s2) == 2 && moving == 2 && slot[1].hold == 3);
        CHECK(iplace(&t, 2, moving, true, &s2) == 2 && mats[1] == &ring[1] && copied(&ring[1], 1));
    }
    // (b) An instance removed and its slot taken again between the choice and
    // the draw: the new instance has no level yet (NONE), so its group would
    // be out of range
    {
        kinds_setup();
        ModelInstanceTable t = instance_table();
        put(&t, 0, 0.0f, 0.0f, -100.0f, 0);
        put(&t, 1, 0.0f, 0.0f, -50.0f, 0);
        put(&t, 0, 0.0f, 0.0f, -150.0f, MODEL_INSTANCE_STATIC);
        ModelInstanceStats st = {0};
        const int n = ipick(&t, true, true, 1.0f, true, &moving, &st);
        CHECK(n == 3);
        model_instances_slot_release(&t, 1);
        CHECK(model_instances_slot_take(&t) == 1 && slot[1].level == MODEL_LOD_NONE && !t.chosen);
        slot[1].kind = 1;
        // Placed on the old choice: the new slot indexes nothing, its place stays empty
        const int kept = iplace(&t, n, moving, true, &st);
        CHECK(kept == 2 && mat_of[1] == NULL && guards_intact());
        for (int k = 0; k < 3; k++) CHECK(mats[k] != STALE);
        // A slot freed after a new choice and not taken again: the same (the
        // module plans once per choice, so the choice is made again first)
        const int n2 = ipick(&t, true, true, 1.0f, false, &moving, &st);
        CHECK(n2 == 3);
        model_instances_slot_release(&t, 2);
        CHECK(t.count == 2 && !t.chosen);
        CHECK(iplace(&t, n2, moving, true, &st) == 2 && mat_of[2] == NULL && mats[1] == NULL &&
              mats[2] == &ring[1] && guards_intact());
    }
}

void run_model_select_tests(void) {
    RUN_TEST(test_names);
    RUN_TEST(test_bands);
    RUN_TEST(test_plan);
    RUN_TEST(test_pick);
    RUN_TEST(test_far_first);
    RUN_TEST(test_decal_order);
    RUN_TEST(test_suspect_names);
    RUN_TEST(test_rule_prefixes);
    RUN_TEST(test_slots);
    RUN_TEST(test_instances);
    RUN_TEST(test_shortfall);
    RUN_TEST(test_changed_between);
}

#include "test.h"
#include "render/mesh_lod.h"
#include "render/mesh_defs.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

// Mesh levels of detail (Phase 3 S10, docs/LOD.md): the selection with its
// hysteresis, the scale-independent metric, the bias, and chains loaded from
// files (<name>.mesh, <name>_lod1.mesh, ...). The chain files are copies of
// the built-in shapes the Makefile builds into build/mesh/ for the loader
// tests: sphere (60 triangles), pillar (32), platform (12), pyramid (6).

#define SHAPE_DIR  "build/mesh"
#define CHAIN_DIR  "build/lodchain"

// Four distinct meshes to fill a chain with: only their addresses and
// bounds matter to the selection
static Mesh fake[4];

static void fake_chain(MeshLOD *lod, int n) {
    mesh_lod_init(lod);
    for (int k = 0; k < n; k++) {
        memset(&fake[k], 0, sizeof(fake[k]));
        fake[k].bound_radius = 1.0f;
        mesh_lod_add(lod, &fake[k]);
    }
}

// The default ratios: level 1 at 8 radii, then doubling; the first pick has
// no hysteresis
static void test_defaults(void) {
    MeshLOD lod;
    fake_chain(&lod, 4);
    CHECK(lod.count == 4);
    CHECK_NEAR(lod.ratio[1], 8.0, 1e-6);
    CHECK_NEAR(lod.ratio[2], 16.0, 1e-6);
    CHECK_NEAR(lod.ratio[3], 32.0, 1e-6);
    CHECK_NEAR(lod.hysteresis, 0.1, 1e-6);
    CHECK(mesh_lod_add(&lod, &fake[0]) == -1);            // full
    CHECK(mesh_lod_add(&lod, NULL) == -1);

    // First pick (prev -1): the plain ratios, radius 1
    CHECK(mesh_lod_select(&lod, 7.99f * 7.99f, 1.0f, -1) == 0);
    CHECK(mesh_lod_select(&lod, 8.0f * 8.0f, 1.0f, -1) == 1);
    CHECK(mesh_lod_select(&lod, 15.9f * 15.9f, 1.0f, -1) == 1);
    CHECK(mesh_lod_select(&lod, 16.0f * 16.0f, 1.0f, -1) == 2);
    CHECK(mesh_lod_select(&lod, 1e6f, 1.0f, -1) == 3);
    CHECK(mesh_lod_select(&lod, 0.0f, 1.0f, -1) == 0);
    CHECK(mesh_lod_select(&lod, 100.0f, 1.0f, 99) == 1);  // prev out of range: a first pick

    // A one-level chain always answers 0; an empty one too
    MeshLOD one;
    fake_chain(&one, 1);
    CHECK(mesh_lod_select(&one, 1e9f, 1.0f, 0) == 0);
    MeshLOD none;
    mesh_lod_init(&none);
    CHECK(mesh_lod_select(&none, 1e9f, 1.0f, -1) == 0);
}

// Hysteresis: coarser from ratio * 1.1, finer below ratio * 0.9, the level
// kept in between whichever way the object came
static void test_hysteresis(void) {
    MeshLOD lod;
    fake_chain(&lod, 3);
    float r1 = 8.0f;
    // Coming from near: stays 0 up to 8.8
    CHECK(mesh_lod_select(&lod, (r1 * 1.09f) * (r1 * 1.09f), 1.0f, 0) == 0);
    CHECK(mesh_lod_select(&lod, (r1 * 1.1f) * (r1 * 1.1f), 1.0f, 0) == 1);
    // Coming from far: stays 1 down to 7.2
    CHECK(mesh_lod_select(&lod, (r1 * 0.91f) * (r1 * 0.91f), 1.0f, 1) == 1);
    CHECK(mesh_lod_select(&lod, (r1 * 0.89f) * (r1 * 0.89f), 1.0f, 1) == 0);
    // A jump over two boundaries at once, both ways
    CHECK(mesh_lod_select(&lod, 40.0f * 40.0f, 1.0f, 0) == 2);
    CHECK(mesh_lod_select(&lod, 1.0f, 1.0f, 2) == 0);

    // An object wobbling +-8 % around a boundary never switches; one that
    // moves out and back past the band switches exactly twice
    int level = mesh_lod_select(&lod, r1 * r1, 1.0f, -1);
    int switches = 0;
    for (int f = 0; f < 1000; f++) {
        float d = r1 * (1.0f + 0.08f * sinf(f * 0.37f));
        int next = mesh_lod_select(&lod, d * d, 1.0f, level);
        switches += next != level;
        level = next;
    }
    CHECK(switches == 0);
    switches = 0;
    level = 0;
    for (int f = 0; f <= 200; f++) {
        float d = r1 * (0.7f + 0.6f * (f <= 100 ? f : 200 - f) / 100.0f);   // 5.6 .. 10.4 .. 5.6
        int next = mesh_lod_select(&lod, d * d, 1.0f, level);
        switches += next != level;
        level = next;
    }
    CHECK(switches == 2);
    CHECK(level == 0);

    // Without hysteresis the same wobble flips the level many times
    mesh_lod_set_hysteresis(&lod, 0.0f);
    level = 0;
    switches = 0;
    for (int f = 0; f < 1000; f++) {
        float d = r1 * (1.0f + 0.08f * sinf(f * 0.37f));
        int next = mesh_lod_select(&lod, d * d, 1.0f, level);
        switches += next != level;
        level = next;
    }
    CHECK(switches > 100);
    mesh_lod_set_hysteresis(&lod, 2.0f);                   // clamped to 0.5
    CHECK_NEAR(lod.hysteresis, 0.5, 1e-6);
    mesh_lod_set_hysteresis(&lod, -1.0f);
    CHECK_NEAR(lod.hysteresis, 0.0, 1e-6);
}

// Ratios must grow with the level
static void test_ratios(void) {
    MeshLOD lod;
    fake_chain(&lod, 4);
    CHECK(mesh_lod_set_ratio(&lod, 1, 5.0f));
    CHECK(mesh_lod_select(&lod, 5.0f * 5.0f, 1.0f, -1) == 1);
    CHECK(mesh_lod_set_ratio(&lod, 2, 12.0f));
    CHECK(!mesh_lod_set_ratio(&lod, 3, 10.0f));            // below level 2's: raised to it
    CHECK_NEAR(lod.ratio[3], 12.0, 1e-6);
    CHECK(!mesh_lod_set_ratio(&lod, 0, 1.0f));             // level 0 has no ratio
    CHECK(!mesh_lod_set_ratio(&lod, 4, 1.0f));
    CHECK(!mesh_lod_set_ratio(&lod, 1, NAN));
    // Raising level 1 past the others drags them along
    CHECK(mesh_lod_set_ratio(&lod, 1, 20.0f));
    CHECK(lod.ratio[2] >= 20.0f && lod.ratio[3] >= lod.ratio[2]);
    CHECK_NEAR(lod.up_sq[2], (lod.ratio[2] * 1.1) * (lod.ratio[2] * 1.1), 1e-2);
}

// The metric is distance / world radius: a mesh scaled by s switches s
// times as far away. The radius is level 0's times the largest axis scale,
// the centre level 0's offset scaled per axis.
static void test_pick_scale(void) {
    MeshLOD lod;
    fake_chain(&lod, 3);
    MeshLodEye eye = mesh_lod_eye((vec3_t){0, 0, 0}, 1.0f);
    for (int i = 0; i < 4; i++) {
        float s = (float)(1 << (i * 2));                   // 1, 4, 16, 64
        vec3_t scale = {s, s, s};
        vec3_t near = {0, 0, 7.5f * s}, mid = {0, 0, 12.0f * s}, far = {0, 0, 20.0f * s};
        CHECK(mesh_lod_pick(&lod, &eye, &near, &scale, -1) == 0);
        CHECK(mesh_lod_pick(&lod, &eye, &mid, &scale, -1) == 1);
        CHECK(mesh_lod_pick(&lod, &eye, &far, &scale, -1) == 2);
    }
    // Non-uniform: the largest axis is the radius
    vec3_t tall = {1, 10, 1};
    vec3_t at = {0, 0, 85.0f};                              // 8.5 tall radii
    CHECK(mesh_lod_pick(&lod, &eye, &at, &tall, -1) == 1);
    vec3_t at2 = {0, 0, 75.0f};
    CHECK(mesh_lod_pick(&lod, &eye, &at2, &tall, -1) == 0);

    // A level 0 whose bounds are off its origin: measured from the centre
    Mesh offset = {0};
    offset.bound_center = (vec3_t){0, 0, 2.0f};
    offset.bound_radius = 1.0f;
    MeshLOD off;
    mesh_lod_init(&off);
    mesh_lod_add(&off, &offset);
    mesh_lod_add(&off, &fake[1]);
    vec3_t one = {1, 1, 1}, s3 = {3, 3, 3};
    vec3_t p = {0, 0, 5.0f};                                // centre at 7: level 0
    CHECK(mesh_lod_pick(&off, &eye, &p, &one, -1) == 0);
    vec3_t p2 = {0, 0, 7.0f};                               // centre at 9: level 1
    CHECK(mesh_lod_pick(&off, &eye, &p2, &one, -1) == 1);
    vec3_t p3 = {0, 0, 18.0f};                              // centre at 24, radius 3: 8 radii
    CHECK(mesh_lod_pick(&off, &eye, &p3, &s3, -1) == 1);
    vec3_t p4 = {0, 0, 17.0f};                              // 7.67 radii
    CHECK(mesh_lod_pick(&off, &eye, &p4, &s3, -1) == 0);

    // The eye can be anywhere
    MeshLodEye e2 = mesh_lod_eye((vec3_t){100, 50, -30}, 1.0f);
    vec3_t q = {100, 50, -30 + 9.0f};
    CHECK(mesh_lod_pick(&lod, &e2, &q, &one, -1) == 1);
}

// The bias multiplies the distance: 2 halves every switch distance
static void test_bias(void) {
    MeshLOD lod;
    fake_chain(&lod, 3);
    vec3_t one = {1, 1, 1};
    vec3_t p = {0, 0, 6.0f};
    MeshLodEye plain = mesh_lod_eye((vec3_t){0, 0, 0}, 1.0f);
    MeshLodEye coarse = mesh_lod_eye((vec3_t){0, 0, 0}, 2.0f);
    MeshLodEye fine = mesh_lod_eye((vec3_t){0, 0, 0}, 0.5f);
    CHECK(mesh_lod_pick(&lod, &plain, &p, &one, -1) == 0);
    CHECK(mesh_lod_pick(&lod, &coarse, &p, &one, -1) == 1);   // 12 radii
    vec3_t p2 = {0, 0, 12.0f};
    CHECK(mesh_lod_pick(&lod, &plain, &p2, &one, -1) == 1);
    CHECK(mesh_lod_pick(&lod, &fine, &p2, &one, -1) == 0);    // 6 radii
    CHECK(mesh_lod_pick(&lod, &coarse, &p2, &one, -1) == 2);  // 24 radii
}

// The precomputed bands pick what mesh_lod_pick picks, from every previous
// level and with an off-centre level 0, at any scale and bias
static void test_bands(void) {
    Mesh base = {0};
    base.bound_center = (vec3_t){0.3f, -0.6f, 0.2f};
    base.bound_radius = 1.2f;
    MeshLOD lod;
    fake_chain(&lod, 4);
    lod.level[0] = &base;
    lod.center = base.bound_center;
    lod.radius = base.bound_radius;
    static const vec3_t scales[] = {{1, 1, 1}, {100, 100, 100}, {40, 90, 40}, {0.5f, 0.5f, 2.0f}};
    static const float biases[] = {1.0f, 2.0f, 0.5f};
    uint32_t lcg = 12345;
    int mismatch = 0, tried = 0, levels[MESH_LOD_MAX_LEVELS] = {0};
    for (unsigned si = 0; si < sizeof(scales) / sizeof(scales[0]); si++) {
        for (unsigned bi = 0; bi < sizeof(biases) / sizeof(biases[0]); bi++) {
            MeshLodBands b;
            mesh_lod_bands(&b, &lod, &scales[si], biases[bi]);
            vec3_t eye = {120.0f, 30.0f, -40.0f};
            MeshLodEye e = mesh_lod_eye(eye, biases[bi]);
            vec3_t be = mesh_lod_band_eye(&b, eye);
            float size = fmaxf(scales[si].x, fmaxf(scales[si].y, scales[si].z)) * lod.radius;
            for (int i = 0; i < 2000; i++) {
                float r[3];
                for (int a = 0; a < 3; a++) {
                    lcg = lcg * 1664525u + 1013904223u;
                    r[a] = ((float)(lcg >> 8) / 16777216.0f - 0.5f) * 90.0f * size;
                }
                vec3_t p = {eye.x + r[0], eye.y + r[1], eye.z + r[2]};
                float dx = p.x - be.x, dy = p.y - be.y, dz = p.z - be.z;
                float d2 = dx * dx + dy * dy + dz * dz;
                for (int prev = -1; prev < MESH_LOD_MAX_LEVELS; prev++) {
                    int a = mesh_lod_pick(&lod, &e, &p, &scales[si], prev);
                    int g = mesh_lod_band_select(&b, d2, prev);
                    mismatch += a != g;
                    tried++;
                    levels[g]++;
                }
            }
        }
    }
    CHECK(tried == 4 * 3 * 2000 * 5);
    CHECK(mismatch == 0);
    for (int k = 0; k < MESH_LOD_MAX_LEVELS; k++) CHECK(levels[k] > 100);   // every level was tried
    // The offset is the scaled centre; a bias of 0 keeps level 0
    MeshLodBands b;
    vec3_t s = {2, 3, 4};
    mesh_lod_bands(&b, &lod, &s, 0.0f);
    CHECK_NEAR(b.offset.x, 0.6, 1e-6);
    CHECK_NEAR(b.offset.y, -1.8, 1e-6);
    CHECK_NEAR(b.offset.z, 0.8, 1e-6);
    CHECK(mesh_lod_band_select(&b, 1e30f, -1) == 0);
    CHECK(mesh_lod_band_select(&b, 1e30f, 2) == 0);
    // One level: always 0
    MeshLOD one;
    fake_chain(&one, 1);
    mesh_lod_bands(&b, &one, &s, 1.0f);
    CHECK(mesh_lod_band_select(&b, 1e30f, -1) == 0);
    CHECK(mesh_lod_band_select(&b, 1e30f, 0) == 0);
}

static void test_level_of(void) {
    MeshLOD lod;
    fake_chain(&lod, 3);
    CHECK(mesh_lod_level_of(&lod, &fake[0]) == 0);
    CHECK(mesh_lod_level_of(&lod, &fake[2]) == 2);
    CHECK(mesh_lod_level_of(&lod, &fake[3]) == -1);
    CHECK(mesh_lod_level_of(&lod, NULL) == -1);
}

static void test_path(void) {
    char buf[64];
    CHECK(mesh_lod_path(buf, sizeof(buf), "rom:/meshes", "boulder", 0));
    CHECK(strcmp(buf, "rom:/meshes/boulder.mesh") == 0);
    CHECK(mesh_lod_path(buf, sizeof(buf), "rom:/meshes", "boulder", 2));
    CHECK(strcmp(buf, "rom:/meshes/boulder_lod2.mesh") == 0);
    char small[16];
    CHECK(!mesh_lod_path(small, sizeof(small), "rom:/meshes", "boulder", 1));
    CHECK(small[0] == '\0');
}

// --- Chains from files ---

static bool copy_file(const char *from, const char *to) {
    FILE *in = fopen(from, "rb");
    if (!in) return false;
    FILE *out = fopen(to, "wb");
    if (!out) { fclose(in); return false; }
    char buf[4096];
    size_t n;
    bool ok = true;
    while ((n = fread(buf, 1, sizeof(buf), in)) > 0) ok &= fwrite(buf, 1, n, out) == n;
    fclose(in);
    fclose(out);
    return ok;
}

static bool write_text(const char *path, const char *text) {
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    fputs(text, f);
    fclose(f);
    return true;
}

static void put(const char *shape, const char *chain_file) {
    char from[96], to[96];
    snprintf(from, sizeof(from), SHAPE_DIR "/%s.mesh", shape);
    snprintf(to, sizeof(to), CHAIN_DIR "/%s", chain_file);
    CHECK(copy_file(from, to));
}

static int resolve_none(const char *name, int w, int h, void *ctx) {
    (void)name; (void)w; (void)h;
    (*(int *)ctx)++;
    return -1;
}

static void test_chain_files(void) {
    mkdir("build", 0755);
    mkdir(CHAIN_DIR, 0755);
    // full: four levels and a fifth file past the limit
    put("sphere", "full.mesh");
    put("pillar", "full_lod1.mesh");
    put("platform", "full_lod2.mesh");
    put("pyramid", "full_lod3.mesh");
    put("pyramid", "full_lod4.mesh");
    // gap: level 2 missing, so level 3 is never reached
    put("sphere", "gap.mesh");
    put("pillar", "gap_lod1.mesh");
    put("pyramid", "gap_lod3.mesh");
    // bad: level 1 is not an MSH1 file
    put("sphere", "bad.mesh");
    CHECK(write_text(CHAIN_DIR "/bad_lod1.mesh", "not a mesh"));
    put("pyramid", "bad_lod2.mesh");
    // badzero: level 0 is not an MSH1 file
    CHECK(write_text(CHAIN_DIR "/badzero.mesh", "nope"));
    put("pillar", "badzero_lod1.mesh");
    // onto: levels 1.. only, for a level 0 built in C
    put("platform", "onto_lod1.mesh");
    put("pyramid", "onto_lod2.mesh");

    int calls = 0;
    MeshLodChain c;
    CHECK(mesh_lod_chain_load(&c, CHAIN_DIR, "full", NULL, resolve_none, &calls) == 4);
    CHECK(calls == 0);                                      // the shapes are flat-coloured
    CHECK(c.lod.count == 4 && c.ended == false);
    static const int tris[4] = {60, 32, 12, 6};
    for (int k = 0; k < 4; k++) {
        CHECK(c.lod.level[k] == &c.mesh[k]);
        CHECK(c.owned[k] && c.status[k] == MESH_LOAD_OK);
        CHECK(mesh_lod_triangles(c.lod.level[k]) == tris[k]);
        CHECK(c.mesh[k].draw != NULL);
        CHECK(c.file_bytes[k] > 0);
    }
    CHECK_NEAR(c.lod.radius, c.mesh[0].bound_radius, 1e-6);
    CHECK(strcmp(c.name, "full") == 0);
    MeshLoadStatus st = MESH_LOAD_OK;
    CHECK(!mesh_lod_chain_load_next(&c, CHAIN_DIR, NULL, NULL, &st));   // full: nothing more
    mesh_lod_chain_free(&c);
    CHECK(c.lod.count == 0 && !c.owned[0] && c.mesh[0].block == NULL);
    mesh_lod_chain_free(&c);                                // twice: harmless

    // A missing level ends the chain silently
    CHECK(mesh_lod_chain_load(&c, CHAIN_DIR, "gap", NULL, NULL, NULL) == 2);
    CHECK(c.ended && c.status[2] == MESH_LOAD_IO && c.file_bytes[2] == -1);
    mesh_lod_chain_free(&c);

    // A broken level ends it too, freed; the levels before it stay
    mesh_lod_chain_begin(&c, "bad", NULL);
    CHECK(mesh_lod_chain_load_next(&c, CHAIN_DIR, NULL, NULL, &st) && st == MESH_LOAD_OK);
    CHECK(mesh_lod_chain_load_next(&c, CHAIN_DIR, NULL, NULL, &st) && st == MESH_LOAD_FORMAT);
    CHECK(c.lod.count == 1 && !c.owned[1] && c.mesh[1].block == NULL);
    CHECK(!mesh_lod_chain_load_next(&c, CHAIN_DIR, NULL, NULL, &st));   // ended
    mesh_lod_chain_free(&c);

    // A broken level 0 stays as an empty level that draws nothing
    CHECK(mesh_lod_chain_load(&c, CHAIN_DIR, "badzero", NULL, NULL, NULL) == 1);
    CHECK(c.status[0] == MESH_LOAD_FORMAT && c.mesh[0].draw == NULL && c.owned[0]);
    mesh_lod_chain_free(&c);

    // No level 0 file: no levels at all
    CHECK(mesh_lod_chain_load(&c, CHAIN_DIR, "nothing", NULL, NULL, NULL) == 0);
    CHECK(c.lod.level[0] == NULL);
    mesh_lod_chain_free(&c);

    // Level 0 from C (not owned), the rest from files
    mesh_defs_init();
    const Mesh *pillar = mesh_defs_get_pillar();
    CHECK(mesh_lod_chain_load(&c, CHAIN_DIR, "onto", pillar, NULL, NULL) == 3);
    CHECK(c.lod.level[0] == pillar && !c.owned[0] && c.owned[1] && c.owned[2]);
    CHECK(mesh_lod_triangles(c.lod.level[1]) == 12 && mesh_lod_triangles(c.lod.level[2]) == 6);
    CHECK_NEAR(c.lod.radius, pillar->bound_radius, 1e-6);
    mesh_lod_chain_free(&c);
    CHECK(pillar->draw != NULL);                            // the caller's mesh is untouched
    mesh_defs_cleanup();

    // A name too long for a path: no levels
    CHECK(mesh_lod_chain_load(&c, CHAIN_DIR "/a/very/long/directory/name/that/goes/on/and/on/and/on/"
                              "for/ever", "x", NULL, NULL, NULL) == 0);
    mesh_lod_chain_free(&c);
}

// The committed LOD chains (assets/meshes/<name>_lod<k>.json) follow the
// contract (docs/LOD.md): each level fewer triangles, around the same origin
// and about level 0's size, since the metric measures every level by level
// 0's bounds: its radius about the origin, and the centre of its box, within
// 25 % of level 0's radius of level 0's. (The box's faces are not checked:
// a coarse level may lose a bulge, as barrel_lod2's five sides do, 0.70
// wide against the barrel's 0.88.) The host builds only the four shapes, so
// this reads the JSON sources: a group's "vertices" rows start with the
// position, and counting its "triangles" rows is enough for the triangle rule.
typedef struct {
    int   tris, verts;
    float radius;
    float lo[3], hi[3];
} JsonMesh;

static bool json_mesh(const char *path, JsonMesh *m) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    static char text[65536];
    size_t n = fread(text, 1, sizeof(text) - 1, f);
    fclose(f);
    text[n] = '\0';
    memset(m, 0, sizeof(*m));
    for (int a = 0; a < 3; a++) { m->lo[a] = 1e30f; m->hi[a] = -1e30f; }
    for (char *p = strstr(text, "\"triangles\""); p; p = strstr(p + 1, "\"triangles\"")) {
        char *open = strchr(p, '[');
        int depth = 0;
        for (char *q = open; q && *q; q++) {
            if (*q == '[') { depth++; if (depth == 2) m->tris++; }
            else if (*q == ']') { if (--depth == 0) break; }
        }
    }
    for (char *p = strstr(text, "\"vertices\""); p; p = strstr(p + 1, "\"vertices\"")) {
        char *open = strchr(p, '[');
        int depth = 0;
        for (char *q = open; q && *q; q++) {
            if (*q == '[') {
                if (++depth != 2) continue;
                char *e = q + 1;
                float v[3], r2 = 0.0f;
                for (int a = 0; a < 3; a++) {
                    v[a] = strtof(e, &e);
                    while (*e == ',' || *e == ' ') e++;
                    if (v[a] < m->lo[a]) m->lo[a] = v[a];
                    if (v[a] > m->hi[a]) m->hi[a] = v[a];
                    r2 += v[a] * v[a];
                }
                if (sqrtf(r2) > m->radius) m->radius = sqrtf(r2);
                m->verts++;
            } else if (*q == ']') {
                if (--depth == 0) break;
            }
        }
    }
    return true;
}

static void test_committed_chains(void) {
    static const char *const chains[] = {"boulder", "barrel", "sphere"};
    int checked = 0, off_size = 0;
    for (unsigned c = 0; c < sizeof(chains) / sizeof(chains[0]); c++) {
        char path[96];
        snprintf(path, sizeof(path), "../../assets/meshes/%s.json", chains[c]);
        JsonMesh base, m;
        CHECK(json_mesh(path, &base));
        CHECK(base.tris > 0 && base.verts > 0 && base.radius > 0.0f);
        int prev = base.tris, levels = 1;
        for (int k = 1; k < MESH_LOD_MAX_LEVELS; k++) {
            snprintf(path, sizeof(path), "../../assets/meshes/%s_lod%d.json", chains[c], k);
            if (!json_mesh(path, &m)) break;
            CHECK(m.tris > 0 && m.tris < prev);
            float tol = 0.25f * base.radius;
            bool ok = fabsf(m.radius - base.radius) <= tol;
            for (int a = 0; a < 3; a++)
                ok = ok && fabsf((m.lo[a] + m.hi[a]) - (base.lo[a] + base.hi[a])) * 0.5f <= tol;
            if (!ok) {
                off_size++;
                printf("    %s_lod%d: radius %.3f (level 0 %.3f), box x %.2f..%.2f y %.2f..%.2f z %.2f..%.2f\n",
                       chains[c], k, m.radius, base.radius, m.lo[0], m.hi[0], m.lo[1], m.hi[1], m.lo[2], m.hi[2]);
            }
            prev = m.tris;
            levels++;
            checked++;
        }
        CHECK(levels >= 2);
    }
    CHECK(checked >= 6);
    CHECK(off_size == 0);
}

// Level files are left out of mesh lists that show one entry per object
static void test_level_file_names(void) {
    CHECK(mesh_lod_is_level_file("boulder_lod1.mesh"));
    CHECK(mesh_lod_is_level_file("barrel_lod12.mesh"));
    CHECK(mesh_lod_is_level_file("a_lod3.mesh"));
    CHECK(!mesh_lod_is_level_file("boulder.mesh"));
    CHECK(!mesh_lod_is_level_file("boulder_lod.mesh"));        // no digit
    CHECK(!mesh_lod_is_level_file("_lod1.mesh"));              // no name
    CHECK(!mesh_lod_is_level_file("boulder_lod1.json"));
    CHECK(!mesh_lod_is_level_file("boulder_lod1x.mesh"));
    CHECK(!mesh_lod_is_level_file("boulderlod1.mesh"));
    CHECK(!mesh_lod_is_level_file("pillar.mesh"));
    CHECK(!mesh_lod_is_level_file(".mesh"));
    CHECK(!mesh_lod_is_level_file(""));
    CHECK(!mesh_lod_is_level_file(NULL));
}

void run_mesh_lod_tests(void) {
    RUN_TEST(test_defaults);
    RUN_TEST(test_hysteresis);
    RUN_TEST(test_ratios);
    RUN_TEST(test_pick_scale);
    RUN_TEST(test_bias);
    RUN_TEST(test_bands);
    RUN_TEST(test_level_of);
    RUN_TEST(test_path);
    RUN_TEST(test_chain_files);
    RUN_TEST(test_committed_chains);
    RUN_TEST(test_level_file_names);
}

// The mesh viewer's and Bench = Assets' pure logic (src/scenes/asset_view.c):
// the sorted, capped file list, the fit to a view, the geometry block's
// colours, the counts and the texture-slot bookkeeping.

#include "test.h"
#include <string.h>
#include <stdio.h>
#include "scenes/asset_view.h"
#include "render/mesh_defs.h"
#include "engine/hot.h"

// Names arrive in directory order and come out sorted; others are ignored
static void test_asset_list_sorted(void) {
    AssetList l;
    asset_list_clear(&l);
    CHECK(asset_list_add(&l, "crate.mesh"));
    CHECK(asset_list_add(&l, "arch.mesh"));
    CHECK(asset_list_add(&l, "pillar.mesh"));
    CHECK(!asset_list_add(&l, "readme.txt"));
    CHECK(!asset_list_add(&l, ".mesh"));               // no base name
    CHECK(!asset_list_add(&l, "crate.mesh.bak"));
    CHECK(asset_list_add(&l, "crate.mesh"));           // a repeat is listed once
    CHECK(l.count == 3);
    CHECK(strcmp(l.names[0], "arch.mesh") == 0);
    CHECK(strcmp(l.names[1], "crate.mesh") == 0);
    CHECK(strcmp(l.names[2], "pillar.mesh") == 0);
    CHECK(asset_list_find(&l, "pillar.mesh") == 2);
    CHECK(asset_list_find(&l, "sphere.mesh") == -1);
    CHECK(l.dropped == 0);

    // A name that does not fit its buffer is counted, not truncated
    char longname[ASSET_NAME_MAX + 8];
    memset(longname, 'a', sizeof(longname));
    strcpy(longname + ASSET_NAME_MAX - 5, ".mesh");    // strlen == ASSET_NAME_MAX
    CHECK(!asset_list_add(&l, longname));
    CHECK(l.dropped == 1 && l.count == 3);
}

// Past the cap the list keeps the first names in sort order, whatever order
// the directory gives them in
static void test_asset_list_cap(void) {
    AssetList fwd, rev;
    asset_list_clear(&fwd);
    asset_list_clear(&rev);
    char name[16];
    int total = ASSET_LIST_MAX + 5;
    for (int i = 0; i < total; i++) {
        snprintf(name, sizeof(name), "m%02d.mesh", i);
        asset_list_add(&fwd, name);
        snprintf(name, sizeof(name), "m%02d.mesh", total - 1 - i);
        asset_list_add(&rev, name);
    }
    CHECK(fwd.count == ASSET_LIST_MAX && rev.count == ASSET_LIST_MAX);
    CHECK(fwd.dropped == 5 && rev.dropped == 5);
    for (int i = 0; i < ASSET_LIST_MAX; i++) {
        snprintf(name, sizeof(name), "m%02d.mesh", i);
        CHECK(strcmp(fwd.names[i], name) == 0);
        CHECK(strcmp(rev.names[i], name) == 0);
    }
}

// The fit: every mesh's bounding sphere gets the same radius, its lowest
// vertex on the floor, its centre over the origin at any yaw
static void test_asset_fit(void) {
    AssetFit f = asset_fit((vec3_t){2.0f, 3.0f, -1.0f}, 4.0f, -1.0f, 100.0f, -100.0f);
    CHECK_NEAR(f.scale, 25.0f, 1e-5);
    CHECK_NEAR(f.base_y, -75.0f, 1e-4);                 // y = -1 lands on -100
    vec3_t t = asset_fit_target(&f);
    CHECK_NEAR(t.x, 0.0f, 1e-5);
    CHECK_NEAR(t.y, 0.0f, 1e-4);                        // -75 + 3 * 25
    CHECK_NEAR(t.z, 0.0f, 1e-5);

    // Through the same matrix the renderer builds, the centre stays put
    const float yaws[] = {0.0f, 0.7f, 2.0f, -2.5f};
    for (unsigned i = 0; i < sizeof(yaws) / sizeof(yaws[0]); i++) {
        vec3_t pos = asset_fit_position(&f, yaws[i]);
        vec3_t s = {f.scale, f.scale, f.scale};
        mat4_t m;
        mat4_from_srt(&m, &s, 0.0f, yaws[i], 0.0f, &pos);
        vec4_t c;
        vec3_t local = {2.0f, 3.0f, -1.0f};
        mat4_mul_vec3(&c, &m, &local);
        CHECK_NEAR(c.x, 0.0f, 1e-3);
        CHECK_NEAR(c.y, 0.0f, 1e-3);
        CHECK_NEAR(c.z, 0.0f, 1e-3);
    }

    // No bounds (an empty or failed mesh): scale 1, nothing divides by zero
    AssetFit e = asset_fit((vec3_t){0, 0, 0}, 0.0f, 0.0f, 100.0f, -100.0f);
    CHECK(e.scale == 1.0f);
}

static void test_asset_min_y(void) {
    MeshVertex v[3] = {
        {.position = {0, 2, 0}}, {.position = {1, -3, 0}}, {.position = {0, 1, 5}},
    };
    CHECK(asset_min_y(v, 3) == -3.0f);
    CHECK(asset_min_y(v, 0) == 0.0f);
    CHECK(asset_min_y(NULL, 3) == 0.0f);
}

// Colours: address & 0x1FF0; the end rounded up to a line; how far it runs
// past the clean range
static void test_asset_block(void) {
    uintptr_t base = 0x80100000u;
    AssetBlock b = asset_block(base + ENGINE_GEOMETRY_COLOUR_LO, base + ENGINE_GEOMETRY_COLOUR_LO + 1000);
    CHECK(b.colour_lo == ENGINE_GEOMETRY_COLOUR_LO);
    CHECK(b.bytes == 1008);
    CHECK(b.colour_hi == ENGINE_GEOMETRY_COLOUR_LO + 1008);
    CHECK(b.past_max == 0);
    // The address's 8 KB page does not matter
    AssetBlock b2 = asset_block(base + 0x6000 + ENGINE_GEOMETRY_COLOUR_LO, base + 0x6000 + ENGINE_GEOMETRY_COLOUR_LO + 1000);
    CHECK(b2.colour_lo == b.colour_lo && b2.bytes == b.bytes);
    // A big block from LO runs past MAX
    int big = ENGINE_GEOMETRY_COLOUR_MAX - ENGINE_GEOMETRY_COLOUR_LO + 96;
    AssetBlock b3 = asset_block(base + ENGINE_GEOMETRY_COLOUR_LO, base + ENGINE_GEOMETRY_COLOUR_LO + big);
    CHECK(b3.past_max == 96);
    CHECK(b3.colour_hi == ENGINE_GEOMETRY_COLOUR_MAX + 96 && !b3.all);
    AssetBlock z = asset_block(base, base);
    CHECK(z.bytes == 0 && z.colour_lo == 0);
}

// A block past the end of the colours: its end colour wraps; one of 8 KB or
// more covers every colour
static void test_asset_block_wraps(void) {
    uintptr_t base = 0x80100000u;
    // 0x1800 + 0x1000 ends at colour 0x0800 of the next page
    AssetBlock w = asset_block(base + 0x1800, base + 0x2800);
    CHECK(w.colour_lo == 0x1800 && w.colour_hi == 0x0800 && !w.all);
    CHECK(w.colour_hi < w.colour_lo);
    CHECK(w.past_max == 0x2800 - ENGINE_GEOMETRY_COLOUR_MAX);
    // Ending exactly at 0x2000: end colour 0, not all
    AssetBlock e = asset_block(base + 0x1000, base + 0x2000);
    CHECK(e.colour_hi == 0 && !e.all && e.bytes == 0x1000);
    // The rock: 8,704 bytes from LO cover every colour; past MAX still counts bytes
    AssetBlock r = asset_block(base + ENGINE_GEOMETRY_COLOUR_LO, base + ENGINE_GEOMETRY_COLOUR_LO + 8704);
    CHECK(r.all && r.colour_hi == ENGINE_DCACHE_BYTES && r.bytes == 8704);
    CHECK(r.past_max == ENGINE_GEOMETRY_COLOUR_LO + 8704 - ENGINE_GEOMETRY_COLOUR_MAX);
    // Exactly 8 KB is every colour too; 16 bytes less is not
    AssetBlock k = asset_block(base + ENGINE_GEOMETRY_COLOUR_LO, base + ENGINE_GEOMETRY_COLOUR_LO + ENGINE_DCACHE_BYTES);
    CHECK(k.all && k.colour_hi == ENGINE_DCACHE_BYTES);
    AssetBlock k2 = asset_block(base + ENGINE_GEOMETRY_COLOUR_LO, base + ENGINE_GEOMETRY_COLOUR_LO + ENGINE_DCACHE_BYTES - 16);
    CHECK(!k2.all && k2.colour_hi == ENGINE_GEOMETRY_COLOUR_LO - 16);

    char line[128];
    CHECK(asset_hud_block(line, sizeof(line), &r));
    CHECK(strncmp(line, "BLOCK 0520-ALL 8704B >MAX+", 26) == 0);
    CHECK(asset_hud_block(line, sizeof(line), &w));
    CHECK(strncmp(line, "BLOCK 1800-0800 4096B >MAX+", 27) == 0);
}

// The built-in shapes as the viewer reports them: the block from the draw
// header to the last index, at the colour placement gave it
static void test_asset_mesh_block_and_counts(void) {
    mesh_placement_reset();
    mesh_defs_init();
    const Mesh *p = mesh_defs_get_pillar();
    AssetBlock b = asset_mesh_block(p);
    size_t head = sizeof(MeshDraw) + p->group_count * sizeof(MeshFaceGroup) + p->material_count * sizeof(Material);
    size_t bytes = ((head + 15) & ~(size_t)15) + p->vertex_count * sizeof(MeshVertex) + p->index_count * sizeof(uint16_t);
    CHECK(b.bytes == (int)((bytes + 15) & ~(size_t)15));
    CHECK(b.colour_lo == ENGINE_GEOMETRY_COLOUR_LO);           // the first mesh placed
    CHECK(b.past_max == 0);

    AssetCounts c = asset_counts(p);
    CHECK(c.vertices == p->vertex_count);
    CHECK(c.triangles == p->index_count / 3);
    CHECK(c.groups == p->group_count && c.planar + c.curved == c.groups);
    CHECK(c.curved == 0);                                      // a pillar is all flat faces
    CHECK(c.materials == 1 && c.flat == 1 && c.textured == 0);
    CHECK(c.smooth == 0 && strcmp(c.shading, "F") == 0);

    AssetCounts s = asset_counts(mesh_defs_get_sphere());
    CHECK(s.curved > 0);                                       // its bands are curved groups
    CHECK(s.smooth == 1 && strcmp(s.shading, "S") == 0);       // the smooth sphere (Phase 3 S5)

    // No draw header: nothing to report
    Mesh empty;
    mesh_init(&empty);
    AssetBlock eb = asset_mesh_block(&empty);
    CHECK(eb.bytes == 0);
    CHECK(asset_counts(&empty).triangles == 0);
    CHECK(asset_counts(NULL).groups == 0);
    mesh_defs_cleanup();
}

// One slot per distinct sprite name; none when they are used up
static void test_asset_textures(void) {
    AssetTextures t;
    asset_textures_clear(&t);
    bool fresh;
    CHECK(asset_textures_assign(&t, "brick", &fresh) == 0 && fresh);
    CHECK(asset_textures_assign(&t, "wood", &fresh) == 1 && fresh);
    CHECK(asset_textures_assign(&t, "brick", &fresh) == 0 && !fresh);   // shared
    CHECK(asset_textures_assign(&t, "", &fresh) == -1 && !fresh);
    char longname[ASSET_TEX_NAME + 4];
    memset(longname, 'x', sizeof(longname) - 1);
    longname[sizeof(longname) - 1] = '\0';
    CHECK(asset_textures_assign(&t, longname, &fresh) == -1);
    char name[8];
    for (int i = 2; i < ASSET_TEX_SLOTS; i++) {
        snprintf(name, sizeof(name), "t%d", i);
        CHECK(asset_textures_assign(&t, name, &fresh) == i && fresh);
    }
    CHECK(asset_textures_assign(&t, "one_more", &fresh) == -1 && !fresh);   // full
    CHECK(asset_textures_assign(&t, "wood", &fresh) == 1 && !fresh);        // still found

    // A failed load gives its slot back
    asset_textures_release(&t, 1);
    CHECK(!asset_textures_used(&t, 1) && asset_textures_used(&t, 0));
    CHECK(asset_textures_assign(&t, "one_more", &fresh) == 1 && fresh);
    asset_textures_release(&t, -1);                         // ignored
    asset_textures_release(&t, ASSET_TEX_SLOTS);
    CHECK(!asset_textures_used(&t, ASSET_TEX_SLOTS));
}

// The sprite's size against the size the mesh's texture coordinates expect
static void test_asset_texture_sizes(void) {
    AssetTextures t;
    asset_textures_clear(&t);
    bool fresh;
    int i = asset_textures_assign(&t, "crate", &fresh);
    CHECK(i == 0 && fresh);
    asset_textures_set_size(&t, i, 32, 32);
    CHECK(asset_textures_size_matches(&t, i, 32, 32));
    CHECK(!asset_textures_size_matches(&t, i, 64, 32));     // another material wants 64x32
    CHECK(!asset_textures_size_matches(&t, i, 32, 64));
    CHECK(!asset_textures_size_matches(&t, 3, 32, 32));     // a free index matches nothing
    asset_textures_release(&t, i);
    CHECK(!asset_textures_size_matches(&t, i, 32, 32));
    CHECK(t.w[i] == 0 && t.h[i] == 0);
    asset_textures_set_size(&t, ASSET_TEX_SLOTS, 8, 8);     // ignored
}

// Every HUD line at the largest values it can show fits a cached UI slot
static void check_hud_line(const char *line, const char *must_end) {
    CHECK(strlen(line) <= ASSET_HUD_CHARS);
    size_t n = strlen(line), m = strlen(must_end);
    CHECK(n >= m && strcmp(line + n - m, must_end) == 0);     // nothing lost at the end
}

static void test_asset_hud_lines(void) {
    char line[128];

    // Title: two-digit positions; a 31-character mesh name (mesh_build.py's
    // limit) fits without its ".mesh"; anything longer is cut with '~'
    asset_hud_title(line, sizeof(line), 37, 37, false, "abcdefghijklmnopqrstuvwxyz01234.mesh");
    check_hud_line(line, "37/37  abcdefghijklmnopqrstuvwxyz01234");
    asset_hud_title(line, sizeof(line), 3, 13, true, "pyramid");
    check_hud_line(line, "3/13  builtin: pyramid");
    asset_hud_title(line, sizeof(line), 13, 13, false, "rock.mesh");
    check_hud_line(line, "13/13  rock");
    char longname[ASSET_NAME_MAX];
    memset(longname, 'n', sizeof(longname) - 1);
    longname[sizeof(longname) - 1] = '\0';
    asset_hud_title(line, sizeof(line), 37, 37, false, longname);
    CHECK(strlen(line) == ASSET_HUD_CHARS && line[ASSET_HUD_CHARS - 1] == '~');

    // Geometry: a mesh at the limits, and the rock
    AssetCounts lim = {.vertices = MESH_MAX_VERTICES, .triangles = MESH_MAX_INDICES / 3,
                       .groups = MESH_MAX_GROUPS, .planar = MESH_MAX_GROUPS, .curved = MESH_MAX_GROUPS,
                       .materials = MESH_MAX_MATERIALS, .flat = MESH_MAX_MATERIALS,
                       .textured = MESH_MAX_MATERIALS, .smooth = 4, .shading = "SSSSFFFF"};
    asset_hud_geometry(line, sizeof(line), &lim);
    check_hud_line(line, "curved:16");
    AssetCounts rock = {.vertices = 240, .triangles = 80, .groups = 8, .curved = 8, .materials = 1, .flat = 1,
                        .shading = "F"};
    asset_hud_geometry(line, sizeof(line), &rock);
    check_hud_line(line, "V:240 T:80 G:8 planar:0 curved:8");

    // Materials: every count at 8 and each material's shading, the longest
    // status name; the override's "all flat"
    CHECK(asset_hud_materials(line, sizeof(line), &lim, false, true, "ok", MESH_MAX_MATERIALS,
                              MESH_MAX_MATERIALS, false));
    check_hud_line(line, "MAT:8 tex:8 SH:SSSSFFFF size:8 miss:8");
    CHECK(asset_hud_materials(line, sizeof(line), &lim, false, true, "ok", MESH_MAX_MATERIALS,
                              MESH_MAX_MATERIALS, true));
    check_hud_line(line, "SH:all flat size:8 miss:8");
    CHECK(!asset_hud_materials(line, sizeof(line), &lim, false, true, "ok", 0, 0, false));
    check_hud_line(line, "SH:SSSSFFFF  loaded ok");
    CHECK(!asset_hud_materials(line, sizeof(line), &rock, true, true, "ok", 0, 0, false));
    check_hud_line(line, "MAT:1 tex:0 SH:F  builtin");
    CHECK(asset_hud_materials(line, sizeof(line), &rock, false, false, "version", 0, 0, false));
    check_hud_line(line, "LOAD FAILED: version");

    // Load: five digits each (a file within the mesh limits is under 84 KB)
    asset_hud_load(line, sizeof(line), 99999, 99999, 99999);
    check_hud_line(line, "LOAD 99999us  HEAP 99999B  FILE 99999B");
    asset_hud_load(line, sizeof(line), 0, -1, -1);
    check_hud_line(line, "(built at init)");

    // Block: the mesh at the limits from LO (19,344 bytes), a wrapped one
    uintptr_t base = 0x80100000u;
    AssetBlock big = asset_block(base + ENGINE_GEOMETRY_COLOUR_LO, base + ENGINE_GEOMETRY_COLOUR_LO + 19344);
    CHECK(asset_hud_block(line, sizeof(line), &big));
    check_hud_line(line, "BLOCK 0520-ALL 19344B >MAX+16272");
    AssetBlock wrap = asset_block(base + 0x1FF0, base + 0x1FF0 + 0x1FE0);
    CHECK(asset_hud_block(line, sizeof(line), &wrap));
    CHECK(strlen(line) <= ASSET_HUD_CHARS);
    AssetBlock small = asset_block(base + ENGINE_GEOMETRY_COLOUR_LO, base + ENGINE_GEOMETRY_COLOUR_LO + 1200);
    CHECK(!asset_hud_block(line, sizeof(line), &small));
    check_hud_line(line, "BLOCK 0520-09D0  1200 B");

    // Perf: a 5-digit draw time, a 2-digit CPU time
    asset_hud_perf(line, sizeof(line), 99999.0f, 60.0f, 99.9f);
    check_hud_line(line, "DRAW 99999 us  FPS 60  CPU 99.9 ms");
}

void run_asset_view_tests(void) {
    RUN_TEST(test_asset_list_sorted);
    RUN_TEST(test_asset_list_cap);
    RUN_TEST(test_asset_fit);
    RUN_TEST(test_asset_min_y);
    RUN_TEST(test_asset_block);
    RUN_TEST(test_asset_block_wraps);
    RUN_TEST(test_asset_mesh_block_and_counts);
    RUN_TEST(test_asset_textures);
    RUN_TEST(test_asset_texture_sizes);
    RUN_TEST(test_asset_hud_lines);
}

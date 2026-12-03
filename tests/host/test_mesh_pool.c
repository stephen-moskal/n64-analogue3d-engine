#include "test.h"
#include "render/mesh_defs.h"
#include "render/mesh_load.h"
#include "engine/hot.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// Geometry pages (Phase 3 S12c, docs/MESH_SYSTEM.md "Geometry placement"):
// the blocks of one pass through the colour window share an allocation,
// with S9.1's colours. Then the scenes' mesh sequences replayed with the
// real files, each trimmed when its loading is done (mesh_placement_trim(),
// as the scene system does after on_init) and then costing at most what one
// allocation per block did: a trimmed page holds its blocks from the colour
// of its first, never more than their separate allocations. The model's
// table goes to build/mesh_heap.csv. Sizes here are the host's (its MeshDraw
// is 64 bytes, 48 on the N64), so the table's bytes differ from a console's
// a little; the console's own are the MESH_HEAP rows.

#define MESH_DIR "build/mesh/"
#define WINDOW   (ENGINE_GEOMETRY_COLOUR_HI - ENGINE_GEOMETRY_COLOUR_LO)

static uint32_t colour_of(const void *p) { return (uint32_t)((uintptr_t)p & (ENGINE_DCACHE_BYTES - 1)); }

// The block's bytes as placed (rounded to MESH_BLOCK_ALIGN)
static uint32_t block_size(const Mesh *m) {
    uint32_t n = (uint32_t)((const char *)(m->indices + m->index_count) - (const char *)m->draw);
    return (n + MESH_BLOCK_ALIGN - 1) & ~(uint32_t)(MESH_BLOCK_ALIGN - 1);
}

// `groups` fans of `rim` + 1 vertices each, one material: a block of a chosen size
static void build_fans(Mesh *m, int groups, int rim) {
    mesh_init(m);
    int mat = mesh_add_material(m, (Material){.type = MATERIAL_FLAT_COLOR, .texture_slot = -1});
    for (int g = 0; g < groups; g++) {
        mesh_begin_group(m, mat);
        int base = m->vertex_count;
        mesh_add_vertex(m, (MeshVertex){.position = {0, (float)g, 0}, .normal = {0, 1, 0}});
        for (int i = 0; i < rim; i++)
            mesh_add_vertex(m, (MeshVertex){.position = {(float)i, (float)g, 1}, .normal = {0, 1, 0}, .uv = {(float)i, 0}});
        for (int i = 0; i + 1 < rim; i++) mesh_add_triangle(m, (uint16_t)base, (uint16_t)(base + 2 + i), (uint16_t)(base + 1 + i));
    }
    mesh_finalize(m);
}

static bool fans_intact(const Mesh *m, int rim) {
    bool ok = m->draw && m->draw->vertices == m->vertices;
    for (int i = 0; ok && i < rim; i++) ok = m->vertices[1 + i].uv[0] == (float)i;
    return ok;
}

static void test_pool_pages(void) {
    MeshPlacementStats s0, s;
    mesh_placement_reset();
    mesh_placement_stats(&s0);
    const uint32_t LO = ENGINE_GEOMETRY_COLOUR_LO, HI = ENGINE_GEOMETRY_COLOUR_HI;

    // The first block after a reset has an allocation of its own size
    Mesh a, b, c, d, big, e;
    build_fans(&a, 1, 20);
    uint32_t sa = block_size(&a);
    CHECK(colour_of(a.draw) == LO);
    mesh_placement_stats(&s);
    CHECK(s.blocks == 1 && s.pages == 1 && s.heap_bytes == (int)(LO + sa) && s.tail_bytes == 0);
    CHECK(s.live_pages == s0.live_pages + 1 && s.unpooled_bytes == (int)(LO + sa));

    // The next opens a page with the window reserved, the one after joins it
    build_fans(&b, 1, 10);
    build_fans(&c, 1, 10);
    uint32_t sb = block_size(&b), sc = block_size(&c);
    CHECK(colour_of(b.draw) == LO + sa && colour_of(c.draw) == LO + sa + sb);   // S9.1's colours
    CHECK(b.block != a.block && c.block == b.block);
    mesh_placement_stats(&s);
    CHECK(s.blocks == 3 && s.pages == 2 && s.live_pages == s0.live_pages + 2);
    CHECK(s.heap_bytes == (int)(LO + sa + HI) && s.tail_bytes == (int)(HI - (LO + sa + sb + sc)));
    CHECK(s.unpooled_bytes == (int)((LO + sa) + (LO + sa + sb) + (LO + sa + sb + sc)));

    // A block larger than the window: alone at LO; the page stays open
    build_fans(&big, 3, 31);
    CHECK(block_size(&big) > WINDOW && colour_of(big.draw) == LO && big.block != b.block);
    build_fans(&e, 1, 4);
    CHECK(e.block == b.block && colour_of(e.draw) == LO + sa + sb + sc);
    uint32_t se = block_size(&e), used = LO + sa + sb + sc + se;
    mesh_placement_stats(&s);
    CHECK(s.big == 1 && s.blocks == 5 && s.past_hi == (int)(LO + block_size(&big) - HI));

    // A block that does not fit ends the pass: the page shrinks to its last
    // block's end, the new block opens a page at LO
    int rim = MESH_GROUP_MAX_VERTS - 1;
    build_fans(&d, 1, rim);
    CHECK(block_size(&d) <= WINDOW);
    CHECK(used + block_size(&d) > HI && colour_of(d.draw) == LO && d.block != b.block);
    mesh_placement_stats(&s);
    CHECK(s.heap_bytes == (int)((LO + sa) + used + (LO + block_size(&big)) + HI));
    CHECK(s.tail_bytes == (int)(HI - (LO + block_size(&d))));

    // Freed one at a time: a page lives while one of its blocks does
    int live = s.live_pages;
    mesh_cleanup(&b);
    mesh_placement_stats(&s);
    CHECK(s.live_pages == live && fans_intact(&c, 10) && fans_intact(&e, 4));
    mesh_cleanup(&c);
    mesh_cleanup(&e);
    mesh_placement_stats(&s);
    CHECK(s.live_pages == live - 1);

    // A reset ends the open page (shrunk; d stays valid) and starts the count
    mesh_placement_reset();
    mesh_placement_stats(&s);
    CHECK(s.blocks == 0 && s.heap_bytes == 0 && s.tail_bytes == 0 && s.live_pages == live - 1);
    CHECK(s.live_bytes == s0.live_bytes + (int)(LO + sa) + (int)(LO + block_size(&big)) + (int)(LO + block_size(&d)));
    CHECK(fans_intact(&d, rim));
    mesh_cleanup(&a);
    mesh_cleanup(&big);
    mesh_cleanup(&d);
    mesh_placement_stats(&s);
    CHECK(s.live_pages == s0.live_pages && s.live_bytes == s0.live_bytes);     // nothing left behind

    // Reused after the frees, at the same colours
    build_fans(&a, 1, 20);
    build_fans(&b, 1, 10);
    CHECK(colour_of(a.draw) == LO && colour_of(b.draw) == LO + sa);
    mesh_cleanup(&b);
    mesh_cleanup(&a);
    mesh_placement_stats(&s);
    CHECK(s.live_pages == s0.live_pages && s.shrink == 1);     // glibc shrinks in place, as newlib does
    mesh_placement_reset();
}

// A scene with two small meshes: the second opens a page that reserves the
// window; mesh_placement_trim() at the end of the loading gives the rest
// back, so the scene costs what one allocation per block did, and later
// blocks go on at the next colour in a page of their own
static void test_pool_trim(void) {
    MeshPlacementStats s;
    const uint32_t LO = ENGINE_GEOMETRY_COLOUR_LO, HI = ENGINE_GEOMETRY_COLOUR_HI;
    mesh_placement_reset();
    Mesh a, b, c;
    build_fans(&a, 1, 3);
    build_fans(&b, 1, 3);
    uint32_t sa = block_size(&a), sb = block_size(&b);
    mesh_placement_stats(&s);
    CHECK(s.heap_bytes == (int)(LO + sa + HI) && s.heap_bytes > s.unpooled_bytes);   // the window reserved
    mesh_placement_trim();
    mesh_placement_stats(&s);
    CHECK(s.heap_bytes == (int)((LO + sa) + (LO + sa + sb)) && s.heap_bytes == s.unpooled_bytes);
    CHECK(s.tail_bytes == 0 && fans_intact(&b, 3));
    build_fans(&c, 1, 3);
    CHECK(colour_of(c.draw) == LO + sa + sb && c.block != b.block);  // the next colour, a page of its own
    mesh_placement_trim();
    mesh_placement_stats(&s);
    CHECK(s.heap_bytes <= s.unpooled_bytes);
    mesh_placement_trim();                                       // nothing open: nothing happens
    mesh_cleanup(&a);
    mesh_cleanup(&b);
    mesh_cleanup(&c);
    mesh_placement_reset();
}

// --- The scenes' sequences (the model) ---

// A C mesh of the counts a builder makes: `groups` quads of 4 vertices
static void build_quads(Mesh *m, int materials, int groups) {
    mesh_init(m);
    for (int i = 0; i < materials; i++)
        mesh_add_material(m, (Material){.type = MATERIAL_FLAT_COLOR, .texture_slot = -1});
    for (int g = 0; g < groups; g++) {
        mesh_begin_group(m, g % materials);
        int base = m->vertex_count;
        for (int v = 0; v < 4; v++)
            mesh_add_vertex(m, (MeshVertex){.position = {(float)(v & 1), (float)g, (float)(v >> 1)}, .normal = {0, 1, 0}});
        mesh_add_triangle(m, (uint16_t)base, (uint16_t)(base + 2), (uint16_t)(base + 1));
        mesh_add_triangle(m, (uint16_t)(base + 1), (uint16_t)(base + 2), (uint16_t)(base + 3));
    }
    mesh_finalize(m);
}

#define MODEL_MAX 24
static Mesh model[MODEL_MAX];
static int  model_count;
static FILE *model_csv;

static void model_file(const char *name) {
    char path[64];
    snprintf(path, sizeof(path), MESH_DIR "%s.mesh", name);
    if (model_count < MODEL_MAX) CHECK(mesh_load(&model[model_count++], path, NULL, NULL) == MESH_LOAD_OK);
}

static void model_quads(int materials, int groups) {
    if (model_count < MODEL_MAX) build_quads(&model[model_count++], materials, groups);
}

// The scene's loading is done (trimmed, as the scene system does after
// on_init): logs it, checks it costs no more than one allocation per block
// did, frees its meshes
static void model_end(const char *scene, bool free_defs) {
    MeshPlacementStats s;
    mesh_placement_trim();
    mesh_placement_stats(&s);
    CHECK(s.heap_bytes <= s.unpooled_bytes);
    if (model_csv)
        fprintf(model_csv, "%s,%d,%d,%d,%d,%d,%d,%d,%d\n", scene, s.blocks, s.block_bytes, s.unpooled_bytes,
                s.heap_bytes, s.unpooled_bytes - s.heap_bytes, s.pages, s.big, s.tail_bytes);
    for (int i = 0; i < model_count; i++) mesh_cleanup(&model[i]);
    model_count = 0;
    if (free_defs) mesh_defs_cleanup();
}

static void test_pool_scenes(void) {
    MeshPlacementStats s0, s;
    mesh_placement_reset();
    mesh_placement_stats(&s0);
    model_csv = fopen("build/mesh_heap.csv", "w");
    if (model_csv) fprintf(model_csv, "scene,blocks,block_bytes,unpooled,pooled,saved,pages,big,tail\n");

    // The scenes' lists mirror their sources: keep them in step when a scene
    // changes what it loads. The Showcase: showcase_scene.c load_meshes(),
    // showcase_view.c's mesh_files order, each chain's levels in turn
    static const char *const showcase[] = {
        "relic_cube", "pedestal", "pedestal_lod1", "column", "column_lod1", "column_lod2", "arch", "torch",
        "torch_lod1", "barrel", "barrel_lod1", "barrel_lod2", "crate", "boulder", "boulder_lod1", "boulder_lod2",
        "pine", "pine_lod1",
    };
    mesh_placement_reset();
    for (unsigned i = 0; i < sizeof(showcase) / sizeof(showcase[0]); i++) model_file(showcase[i]);
    model_end("showcase", false);

    // The Legacy scene (demo_scene.c demo_init: the cube, mesh_defs, demo_lod.c's chains, the billboard)
    mesh_placement_reset();
    model_quads(6, 6);
    mesh_defs_init();
    static const char *const legacy[] = {"boulder", "boulder_lod1", "boulder_lod2", "sphere_lod1", "sphere_lod2"};
    for (unsigned i = 0; i < sizeof(legacy) / sizeof(legacy[0]); i++) model_file(legacy[i]);
    model_quads(1, 1);
    model_end("legacy", true);

    // The viewer (viewer_scene.c viewer_init): the built-in shapes, then one file at a time after a reset
    mesh_placement_reset();
    mesh_defs_init();
    model_quads(6, 6);
    model_end("viewer", false);
    mesh_placement_reset();
    model_file("pyramid");
    model_end("viewer_file", true);

    // The benchmark scene of Bench = Assets (benchmark_scene.c's init: its
    // BENCH_TEX_BOXES texture boxes and the shapes), then a step's file after a reset
    mesh_placement_reset();
    for (int i = 0; i < 8; i++) model_quads(1, 6);
    mesh_defs_init();
    model_end("benchmark", false);
    mesh_placement_reset();
    model_file("pillar");
    model_end("assets_step", true);

    mesh_placement_reset();
    mesh_placement_stats(&s);
    CHECK(s.live_pages == s0.live_pages && s.live_bytes == s0.live_bytes);
    if (model_csv) fclose(model_csv);
    model_csv = NULL;
}

void run_mesh_pool_tests(void) {
    RUN_TEST(test_pool_pages);
    RUN_TEST(test_pool_trim);
    RUN_TEST(test_pool_scenes);
}

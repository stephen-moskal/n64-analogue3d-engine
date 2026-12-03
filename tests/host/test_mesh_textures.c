#include <string.h>
#include "test.h"
#include "render/texture.h"
#include "render/mesh_textures.h"

// Texture slots on demand (Wave 5 WC7, F14 and F15): the slot texture_load()
// picks (texture.h), and the table of the engine's mesh texture resolver
// (render/mesh_textures.c; until Wave 5 the viewer's, asset_view.c). The
// loading itself (sprites, the slot table) needs libdragon: ares.

#define BIT(s) (1u << (s))

// The lowest free slot of a range; none when the range is full or not a range
static void test_slot_pick(void) {
    CHECK(texture_slot_pick(0, 0, TEX_MAX_SLOTS - 1) == 0);
    CHECK(texture_slot_pick(0, 8, 15) == 8);
    CHECK(texture_slot_pick(BIT(8) | BIT(9), 8, 15) == 10);
    CHECK(texture_slot_pick(BIT(8) | BIT(10), 8, 15) == 9);           // a gap first
    CHECK(texture_slot_pick(0xFFu, 0, 15) == 8);                       // below the range taken
    CHECK(texture_slot_pick(0xFF00u, 8, 15) == TEX_SLOT_NONE);         // the full pool
    CHECK(texture_slot_pick(0xFF00u, 0, 15) == 0);                     // a wider range is not full
    CHECK(texture_slot_pick(0, 5, 5) == 5);                            // a range of one
    CHECK(texture_slot_pick(BIT(5), 5, 5) == TEX_SLOT_NONE);
    // Not a range within the slots
    CHECK(texture_slot_pick(0, -1, 3) == TEX_SLOT_NONE);
    CHECK(texture_slot_pick(0, 8, TEX_MAX_SLOTS) == TEX_SLOT_NONE);
    CHECK(texture_slot_pick(0, 9, 8) == TEX_SLOT_NONE);
    // A slot texture_free_slot() emptied is free at once, while its old
    // sprite still waits for the RDP (D43): only the slot's own bit counts
    uint32_t taken = 0xFF00u;
    taken &= ~BIT(11);                                                // freed this frame
    CHECK(texture_slot_pick(taken, 8, 15) == 11);
}

// A slot number within the table (cube_init() draws a face flat otherwise)
static void test_slot_valid(void) {
    CHECK(texture_slot_valid(0) && texture_slot_valid(TEX_MAX_SLOTS - 1));
    CHECK(!texture_slot_valid(-1) && !texture_slot_valid(TEX_MAX_SLOTS) && !texture_slot_valid(1000));
    CHECK(!texture_slot_valid(TEX_SLOT_NONE));
}

// The configuration: the defaults, and a NULL string taking its default
static void test_config(void) {
    MeshTextures t;
    mesh_textures_init(&t, NULL);
    CHECK(strcmp(t.cfg.prefix, MESH_TEXTURES_PREFIX_DEFAULT) == 0);
    CHECK(strcmp(t.cfg.suffix, MESH_TEXTURES_SUFFIX_DEFAULT) == 0);
    CHECK(strcmp(t.cfg.log_row, MESH_TEXTURES_ROW_DEFAULT) == 0);
    CHECK(t.cfg.slot_lo == TEX_MAX_SLOTS / 2 && t.cfg.slot_hi == TEX_MAX_SLOTS - 1);
    CHECK(mesh_textures_count(&t) == 0 && t.loaded == 0 && t.failed == 0 && t.bytes == 0);
    for (int i = 0; i < MESH_TEXTURES_MAX; i++) CHECK(mesh_textures_slot(&t, i) == TEX_SLOT_NONE);

    mesh_textures_init(&t, &MESH_TEXTURES_CONFIG(.prefix = "rom:/props/", .slot_lo = 12));
    CHECK(strcmp(t.cfg.prefix, "rom:/props/") == 0);
    CHECK(strcmp(t.cfg.suffix, MESH_TEXTURES_SUFFIX_DEFAULT) == 0);   // not named: the default
    CHECK(t.cfg.slot_lo == 12 && t.cfg.slot_hi == MESH_TEXTURES_SLOT_HI_DEFAULT);

    MeshTexturesConfig own = { .slot_lo = 2, .slot_hi = 3 };          // NULL strings
    mesh_textures_init(&t, &own);
    CHECK(strcmp(t.cfg.prefix, MESH_TEXTURES_PREFIX_DEFAULT) == 0);
    CHECK(strcmp(t.cfg.log_row, MESH_TEXTURES_ROW_DEFAULT) == 0);
    CHECK(t.cfg.slot_lo == 2 && t.cfg.slot_hi == 3);
}

// prefix + name + suffix, and a path that does not fit
static void test_path(void) {
    MeshTextures t;
    mesh_textures_init(&t, NULL);
    char path[MESH_TEXTURES_PATH];
    CHECK(mesh_textures_path(&t, "crate", path, sizeof(path)) && strcmp(path, "rom:/crate.sprite") == 0);
    mesh_textures_init(&t, &MESH_TEXTURES_CONFIG(.prefix = "rom:/tex16/"));
    CHECK(mesh_textures_path(&t, "crate", path, sizeof(path)) && strcmp(path, "rom:/tex16/crate.sprite") == 0);
    char small[12];
    CHECK(!mesh_textures_path(&t, "crate", small, sizeof(small)));
}

// One entry per distinct sprite name; none when they are used up
static void test_table(void) {
    MeshTextures t;
    mesh_textures_init(&t, NULL);
    bool fresh;
    CHECK(mesh_textures_assign(&t, "brick", &fresh) == 0 && fresh);
    CHECK(mesh_textures_assign(&t, "wood", &fresh) == 1 && fresh);
    CHECK(mesh_textures_assign(&t, "brick", &fresh) == 0 && !fresh);   // shared
    CHECK(mesh_textures_assign(&t, "", &fresh) == -1 && !fresh);
    CHECK(mesh_textures_assign(&t, NULL, &fresh) == -1 && !fresh);
    char longname[MESH_TEXTURES_NAME + 4];
    memset(longname, 'x', sizeof(longname) - 1);
    longname[sizeof(longname) - 1] = '\0';
    CHECK(mesh_textures_assign(&t, longname, &fresh) == -1);
    char name[8];
    for (int i = 2; i < MESH_TEXTURES_MAX; i++) {
        snprintf(name, sizeof(name), "t%d", i);
        CHECK(mesh_textures_assign(&t, name, &fresh) == i && fresh);
    }
    CHECK(mesh_textures_count(&t) == MESH_TEXTURES_MAX);
    CHECK(mesh_textures_assign(&t, "one_more", &fresh) == -1 && !fresh);   // full
    CHECK(mesh_textures_assign(&t, "wood", &fresh) == 1 && !fresh);        // still found

    // A failed load gives its entry back
    mesh_textures_release(&t, 1);
    CHECK(!mesh_textures_used(&t, 1) && mesh_textures_used(&t, 0));
    CHECK(mesh_textures_assign(&t, "one_more", &fresh) == 1 && fresh);
    mesh_textures_release(&t, -1);                          // ignored
    mesh_textures_release(&t, MESH_TEXTURES_MAX);
    CHECK(!mesh_textures_used(&t, MESH_TEXTURES_MAX));
}

// The slot and size an entry loaded, against the size a mesh expects
static void test_loaded_entries(void) {
    MeshTextures t;
    mesh_textures_init(&t, NULL);
    bool fresh;
    int i = mesh_textures_assign(&t, "crate", &fresh);
    CHECK(i == 0 && fresh);
    CHECK(mesh_textures_slot(&t, i) == TEX_SLOT_NONE);       // assigned, not loaded yet
    mesh_textures_set_loaded(&t, i, 9, 32, 32);
    CHECK(mesh_textures_slot(&t, i) == 9);
    CHECK(mesh_textures_size_matches(&t, i, 32, 32));
    CHECK(!mesh_textures_size_matches(&t, i, 64, 32));      // another material wants 64x32
    CHECK(!mesh_textures_size_matches(&t, i, 32, 64));
    CHECK(!mesh_textures_size_matches(&t, 3, 32, 32));      // a free entry matches nothing
    mesh_textures_release(&t, i);
    CHECK(!mesh_textures_size_matches(&t, i, 32, 32));
    CHECK(mesh_textures_slot(&t, i) == TEX_SLOT_NONE);
    CHECK(t.w[i] == 0 && t.h[i] == 0);
    mesh_textures_set_loaded(&t, MESH_TEXTURES_MAX, 8, 8, 8);   // ignored

    // A reused entry starts without the slot its last name had
    i = mesh_textures_assign(&t, "crate", &fresh);
    mesh_textures_set_loaded(&t, i, 12, 16, 16);
    mesh_textures_release(&t, i);
    i = mesh_textures_assign(&t, "glass", &fresh);
    CHECK(fresh && mesh_textures_slot(&t, i) == TEX_SLOT_NONE);
}

void run_mesh_textures_tests(void) {
    RUN_TEST(test_slot_pick);
    RUN_TEST(test_slot_valid);
    RUN_TEST(test_config);
    RUN_TEST(test_path);
    RUN_TEST(test_table);
    RUN_TEST(test_loaded_entries);
}

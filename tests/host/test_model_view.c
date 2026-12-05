#include "test.h"
#include "scenes/asset_view.h"
#include <string.h>

// The mesh viewer's model entries (src/scenes/asset_view.h, Phase 4 T4): the
// list of rom:/models/*.t3dm and the HUD lines a model shows, which must fit
// a cached UI slot (ASSET_HUD_CHARS) at the largest values.

static void test_model_list(void) {
    AssetList l;
    asset_list_clear(&l);
    CHECK(asset_list_add_model(&l, "pane.t3dm"));
    CHECK(asset_list_add_model(&l, "lantern.t3dm"));
    CHECK(!asset_list_add_model(&l, "arch.mesh"));          // a mesh: the other list's
    CHECK(!asset_list_add_model(&l, ".t3dm"));              // no name before the suffix
    CHECK(!asset_list_add_model(&l, "budget.json"));
    CHECK(asset_list_add_model(&l, "pane.t3dm"));           // there already: still listed, once
    CHECK(l.count == 2 && strcmp(l.names[0], "lantern.t3dm") == 0 && strcmp(l.names[1], "pane.t3dm") == 0);
    char longname[ASSET_NAME_MAX + 8];
    memset(longname, 'a', sizeof(longname));
    strcpy(longname + ASSET_NAME_MAX - 3, ".t3dm");          // one byte past the room
    CHECK(!asset_list_add_model(&l, longname) && l.dropped == 1);
    // Full: the first ASSET_LIST_MAX names in order, whatever order they come in
    asset_list_clear(&l);
    char name[16];
    for (int i = ASSET_LIST_MAX + 4; i > 0; i--) {
        snprintf(name, sizeof(name), "m%03d.t3dm", i);
        asset_list_add_model(&l, name);
    }
    CHECK(l.count == ASSET_LIST_MAX && l.dropped == 4);
    CHECK(strcmp(l.names[0], "m001.t3dm") == 0);
    CHECK(strcmp(l.names[ASSET_LIST_MAX - 1], "m032.t3dm") == 0);
}

static void test_model_hud(void) {
    char buf[64], line[ASSET_HUD_CHARS + 1];
    asset_model_title_name(buf, sizeof(buf), "lantern.t3dm");
    CHECK(strcmp(buf, "lantern") == 0);
    asset_model_title_name(buf, sizeof(buf), "odd.name");
    CHECK(strcmp(buf, "odd.name") == 0);

    AssetModelCounts c = {.parts = 2, .translucent = 1, .materials = 2, .textures = 2, .triangles = 38,
                          .vertices = 76, .min = {-48, 0, -9}, .max = {48, 154, 9}};
    asset_hud_model(line, sizeof(line), &c);
    CHECK(strcmp(line, "P:2 T:38 V:76 M:2 X:1") == 0);
    CHECK(!asset_hud_model_status(line, sizeof(line), &c, true, false));
    CHECK(strcmp(line, "Tiny3D  TEX:2  LIT") == 0);
    CHECK(!asset_hud_model_status(line, sizeof(line), &c, true, true));
    CHECK(strcmp(line, "Tiny3D  TEX:2  UNLIT") == 0);
    CHECK(asset_hud_model_status(line, sizeof(line), &c, false, false));     // the warning colour
    CHECK(strcmp(line, "LOAD FAILED (see the log)") == 0);
    asset_hud_box(line, sizeof(line), &c);
    CHECK(strcmp(line, "BOX 96x154x18 Y0..154") == 0);

    // The largest a .t3dm holds (16-bit corners, counts the module keeps in
    // 16 and 32 bits): every line fits the slot uncut
    const AssetModelCounts big = {.parts = 65535, .translucent = 65535, .materials = 64, .textures = 128,
                                  .triangles = 99999, .vertices = 99999,
                                  .min = {-32768, -32768, -32768}, .max = {32767, 32767, 32767}};
    asset_hud_model(buf, sizeof(buf), &big);
    CHECK(strlen(buf) <= ASSET_HUD_CHARS);
    asset_hud_model_status(buf, sizeof(buf), &big, true, true);
    CHECK(strlen(buf) <= ASSET_HUD_CHARS);
    asset_hud_box(buf, sizeof(buf), &big);
    CHECK(strlen(buf) <= ASSET_HUD_CHARS);
}

void run_model_view_tests(void) {
    RUN_TEST(test_model_list);
    RUN_TEST(test_model_hud);
}

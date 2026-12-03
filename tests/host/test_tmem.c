#include <string.h>
#include "test.h"
#include "render/tmem.h"

// The TMEM owner's planning (src/render/tmem.c), Phase 3 S6: placement,
// eviction, invalidation and the draw order by texture.

// 32x32 textures as texture.c describes them
static TmemTexture rgba16(int key) { return (TmemTexture){ .key = (int16_t)key, .bytes = 2048 }; }
static TmemTexture ci4(int key)    { return (TmemTexture){ .key = (int16_t)key, .bytes = 512, .pal_colors = 5 }; }

// Bind a texture; true when it had to be loaded
static bool bind(Tmem *t, TmemTexture tex) { return tmem_bind(t, &tex).load; }

// The global the engine binds through, as the program starts: empty without
// any reset (it runs first, before another test touches tmem_rdp). A zeroed
// Tmem would hold sixteen entries of key 0 and report a hit for slot 0.
static void test_tmem_global_start(void) {
    CHECK(tmem_resident_count(&tmem_rdp) == 0);
    CHECK(tmem_rdp.tile == TMEM_KEY_NONE);
    CHECK(!tmem_resident(&tmem_rdp, 0));
    tmem_drop_key(&tmem_rdp, 0);                             // texture_load_slot(0, ...)
    TmemTexture slot0 = ci4(0);
    TmemBind r = tmem_bind(&tmem_rdp, &slot0);
    CHECK(r.load && r.addr == 0x000 && r.palette == 15 && r.evicted == 0);
    CHECK(tmem_resident_count(&tmem_rdp) == 1);

    // Duplicate keys (only a zeroed Tmem has them): dropping a key drops all
    Tmem z;
    memset(&z, 0, sizeof(z));
    CHECK(tmem_resident_count(&z) == TMEM_MAX_ENTRIES);
    tmem_drop_key(&z, 0);
    CHECK(tmem_resident_count(&z) == 0 && !tmem_resident(&z, 0));
}

static void test_tmem_fits(void) {
    TmemTexture t = rgba16(0);
    CHECK(tmem_fits(&t));
    t.bytes = 4096;                                    // 64x32 RGBA16: all of TMEM
    CHECK(tmem_fits(&t));
    t.bytes = 4104;
    CHECK(!tmem_fits(&t));
    t = ci4(0);
    CHECK(tmem_fits(&t));
    t.bytes = 2048;                                    // CI4 texels: the lower half at most
    CHECK(tmem_fits(&t));
    t.bytes = 2056;
    CHECK(!tmem_fits(&t));
    t = (TmemTexture){ .key = 0, .bytes = 1024, .pal_colors = 256, .pal_fixed = true };   // CI8
    CHECK(tmem_fits(&t));
    t.pal_fixed = false;                               // more than one palette block must start at 0
    CHECK(!tmem_fits(&t));
    t = (TmemTexture){ .key = 0, .bytes = 0 };
    CHECK(!tmem_fits(&t));
}

// Two 2 KB textures fill TMEM; a third evicts the least recently used
static void test_tmem_rgba16_pair(void) {
    Tmem t;
    tmem_reset(&t);
    TmemTexture a = rgba16(1), b = rgba16(2), c = rgba16(3);
    TmemBind r = tmem_bind(&t, &a);
    CHECK(r.load && r.addr == 0x000 && r.palette == -1 && r.evicted == 0);
    r = tmem_bind(&t, &b);
    CHECK(r.load && r.addr == 0x800 && r.evicted == 0);
    CHECK(tmem_resident_count(&t) == 2);

    // Hits: no load; TILE0 is pointed at the texture only when it describes another
    r = tmem_bind(&t, &a);
    CHECK(!r.load && r.set_tile && r.addr == 0x000);
    r = tmem_bind(&t, &a);
    CHECK(!r.load && !r.set_tile);

    // b is now the least recently used: c takes its place
    r = tmem_bind(&t, &c);
    CHECK(r.load && r.addr == 0x800 && r.evicted == 1);
    CHECK(tmem_resident(&t, 1) && !tmem_resident(&t, 2) && tmem_resident(&t, 3));
}

// Four CI4 textures: texels in the lower half, palettes from the top
static void test_tmem_ci4_four(void) {
    Tmem t;
    tmem_reset(&t);
    for (int k = 0; k < 4; k++) {
        TmemTexture x = ci4(k);
        TmemBind r = tmem_bind(&t, &x);
        CHECK(r.load && r.evicted == 0);
        CHECK(r.addr == k * 0x200);
        CHECK(r.palette == 15 - k);
    }
    CHECK(tmem_resident_count(&t) == 4);

    // A fifth evicts the least recently used (key 0) and takes its texels and palette
    TmemTexture e = ci4(4);
    TmemBind r = tmem_bind(&t, &e);
    CHECK(r.load && r.evicted == 1 && r.addr == 0x000 && r.palette == 15);
    CHECK(!tmem_resident(&t, 0) && tmem_resident_count(&t) == 4);

    // A hit reports where its palette is
    TmemTexture k2 = ci4(2);
    r = tmem_bind(&t, &k2);
    CHECK(!r.load && r.set_tile && r.addr == 0x400 && r.palette == 13);
}

// Three CI4 textures leave room for one RGBA16 texture between their texels
// and their palettes (the showcase: the relic cube's faces and the crate)
static void test_tmem_mixed(void) {
    Tmem t;
    tmem_reset(&t);
    for (int k = 0; k < 3; k++) CHECK(bind(&t, ci4(k)));
    TmemTexture big = rgba16(9);
    TmemBind r = tmem_bind(&t, &big);
    CHECK(r.load && r.evicted == 0 && r.addr == 0x600);
    CHECK(tmem_resident_count(&t) == 4);
    for (int k = 0; k < 3; k++) CHECK(!bind(&t, ci4(k)));      // all still there
    CHECK(!bind(&t, rgba16(9)));

    // The other way round: the RGBA16 texture first takes the lower half; the
    // first CI4 texture needs it and evicts it, after which both fit
    tmem_reset(&t);
    CHECK(bind(&t, rgba16(9)));
    r = tmem_bind(&t, &(TmemTexture){ .key = 0, .bytes = 512, .pal_colors = 5 });
    CHECK(r.load && r.evicted == 1 && r.addr == 0x000 && r.palette == 15);
    r = tmem_bind(&t, &big);
    CHECK(r.load && r.evicted == 0 && r.addr == 0x200);
    CHECK(!bind(&t, ci4(0)) && !bind(&t, rgba16(9)));
}

// A texture the draw in progress bound is not evicted while one it did not
// bind is resident (LRU over binds)
static void test_tmem_draw_protected(void) {
    Tmem t;
    tmem_reset(&t);
    for (int k = 0; k < 4; k++) bind(&t, ci4(k));             // an earlier draw: 0 1 2 3
    // This draw binds 3, then 1, then needs two new ones
    bind(&t, ci4(3));
    bind(&t, ci4(1));
    CHECK(bind(&t, ci4(7)));
    CHECK(tmem_resident(&t, 3) && tmem_resident(&t, 1) && !tmem_resident(&t, 0));
    CHECK(bind(&t, ci4(8)));
    CHECK(tmem_resident(&t, 3) && tmem_resident(&t, 1) && !tmem_resident(&t, 2));
    // Now every resident texture is the draw's own: the oldest of them goes
    CHECK(bind(&t, ci4(9)));
    CHECK(!tmem_resident(&t, 3) && tmem_resident(&t, 1) && tmem_resident(&t, 7) && tmem_resident(&t, 8));
}

// Other clients: an overwritten range evicts what overlaps it, any drop
// forgets TILE0
static void test_tmem_drop(void) {
    Tmem t;
    tmem_reset(&t);
    for (int k = 0; k < 4; k++) bind(&t, ci4(k));             // texels 0x000..0x7FF, palettes 15..12
    tmem_drop_range(&t, 0x200, 8);                           // part of key 1's texels
    CHECK(tmem_resident(&t, 0) && !tmem_resident(&t, 1) && tmem_resident(&t, 2) && tmem_resident(&t, 3));
    tmem_drop_range(&t, 0x800 + 15 * 128, 128);              // key 0's palette
    CHECK(!tmem_resident(&t, 0) && tmem_resident(&t, 2));
    // TILE0 is unknown after a drop: the next hit points it again
    TmemTexture k3 = ci4(3);
    TmemBind r = tmem_bind(&t, &k3);
    CHECK(!r.load && r.set_tile);
    r = tmem_bind(&t, &k3);
    CHECK(!r.load && !r.set_tile);                           // key 3 was bound last...
    tmem_drop_range(&t, 0, 0);                               // ...a client that wrote no TMEM but set the tiles
    r = tmem_bind(&t, &k3);
    CHECK(!r.load && r.set_tile);

    tmem_drop_key(&t, 3);                                    // the slot got another sprite
    CHECK(!tmem_resident(&t, 3) && tmem_resident(&t, 2));
    CHECK(bind(&t, ci4(3)));
    tmem_drop_all(&t);
    CHECK(tmem_resident_count(&t) == 0);
    CHECK(bind(&t, ci4(2)));

    // The global instance the clients invalidate
    tmem_reset(&tmem_rdp);
    bind(&tmem_rdp, rgba16(5));
    CHECK(tmem_resident(&tmem_rdp, 5));
    tmem_invalidate();
    CHECK(!tmem_resident(&tmem_rdp, 5) && tmem_rdp.tile == TMEM_KEY_NONE);
}

// More textures than entries: the least recently used entry goes even with
// blocks free; a CI8 palette takes the whole upper half
static void test_tmem_limits(void) {
    Tmem t;
    tmem_reset(&t);
    for (int k = 0; k < TMEM_MAX_ENTRIES; k++)
        CHECK(bind(&t, (TmemTexture){ .key = (int16_t)k, .bytes = 64 }));   // one block each
    CHECK(tmem_resident_count(&t) == TMEM_MAX_ENTRIES);
    TmemBind r = tmem_bind(&t, &(TmemTexture){ .key = 99, .bytes = 64 });
    CHECK(r.load && r.evicted == 1 && !tmem_resident(&t, 0) && tmem_resident(&t, 99));
    CHECK(r.addr == TMEM_MAX_ENTRIES * TMEM_BLOCK);          // first free block

    tmem_reset(&t);
    CHECK(bind(&t, ci4(1)));
    r = tmem_bind(&t, &(TmemTexture){ .key = 2, .bytes = 1024, .pal_colors = 256, .pal_fixed = true });
    CHECK(r.load && r.palette == 0 && r.addr == 0x200 && r.evicted == 1);   // ci4(1)'s palette was in the way
    CHECK(!tmem_resident(&t, 1));
}

// Frames: what a sequence of binds loads in steady state
static int frame_loads(Tmem *t, const int16_t *keys, int n, bool is_ci4) {
    int loads = 0;
    for (int i = 0; i < n; i++) loads += bind(t, is_ci4 ? ci4(keys[i]) : rgba16(keys[i]));
    return loads;
}

static void test_tmem_frames(void) {
    Tmem t;
    tmem_reset(&t);
    static const int16_t two[16] = {0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1};
    CHECK(frame_loads(&t, two, 16, false) == 2);
    CHECK(frame_loads(&t, two, 16, false) == 0);             // nothing else drew: no loads
    tmem_invalidate();                                       // (another instance: no effect on t)
    CHECK(frame_loads(&t, two, 16, false) == 0);
    tmem_drop_all(&t);                                       // text between the frames
    CHECK(frame_loads(&t, two, 16, false) == 2);

    // 16 boxes cycling through 4 RGBA16 textures: LRU misses every time ...
    static const int16_t four[16] = {0, 1, 2, 3, 0, 1, 2, 3, 0, 1, 2, 3, 0, 1, 2, 3};
    tmem_reset(&t);
    CHECK(frame_loads(&t, four, 16, false) == 16);
    // ... grouped by texture, once per texture
    int16_t sorted[16];
    uint8_t order[16];
    tmem_reset(&t);
    tmem_order(&t, four, 16, order);
    for (int i = 0; i < 16; i++) sorted[i] = four[order[i]];
    CHECK(frame_loads(&t, sorted, 16, false) == 4);
    // 4 CI4 textures fit: none after the first frame, in any order
    tmem_reset(&t);
    CHECK(frame_loads(&t, four, 16, true) == 4);
    CHECK(frame_loads(&t, four, 16, true) == 0);
}

// N = 8 textures, of which C = 2 (RGBA16) or 4 (CI4) fit, over four frames,
// what tmem.h says of tmem_order(): re-ordered every frame (resident ones
// first) N - C loads per frame; ordered once, N; with TMEM emptied between
// frames (today's text), N either way
static int steady_loads(bool is_ci4, bool every_frame, bool emptied) {
    static const int16_t eight[16] = {0, 1, 2, 3, 4, 5, 6, 7, 0, 1, 2, 3, 4, 5, 6, 7};
    Tmem t;
    tmem_reset(&t);
    uint8_t order[16];
    int16_t sorted[16];
    int loads = 0;
    for (int frame = 0; frame < 4; frame++) {
        if (frame == 0 || every_frame) {
            tmem_order(&t, eight, 16, order);
            for (int i = 0; i < 16; i++) sorted[i] = eight[order[i]];
        }
        if (emptied) tmem_drop_all(&t);
        loads = frame_loads(&t, sorted, 16, is_ci4);
        if (frame == 0) CHECK(loads == 8);
    }
    return loads;                                            // the last frame's
}

static void test_tmem_order_steady(void) {
    CHECK(steady_loads(false, true, false) == 8 - 2);
    CHECK(steady_loads(true, true, false) == 8 - 4);
    CHECK(steady_loads(false, false, false) == 8);          // a static grouping: LRU evicts
    CHECK(steady_loads(true, false, false) == 8);           // each frame's first textures first
    CHECK(steady_loads(true, true, true) == 8);
    CHECK(steady_loads(true, false, true) == 8);
}

// Palette exhaustion: 16 small CI4 textures take every palette (and every
// entry); the 17th takes the least recently used one's texels, palette and
// entry
static void test_tmem_palettes_full(void) {
    Tmem t;
    tmem_reset(&t);
    for (int k = 0; k < 16; k++) {                            // 8x8 CI4: one 128-byte block of texels
        TmemTexture x = { .key = (int16_t)k, .bytes = 64, .pal_colors = 16 };
        TmemBind r = tmem_bind(&t, &x);
        CHECK(r.load && r.evicted == 0 && r.addr == k * TMEM_BLOCK && r.palette == 15 - k);
    }
    CHECK(tmem_resident_count(&t) == 16);
    CHECK(!bind(&t, (TmemTexture){ .key = 0, .bytes = 64, .pal_colors = 16 }));   // key 1 is now the oldest
    TmemTexture x = { .key = 16, .bytes = 64, .pal_colors = 16 };
    TmemBind r = tmem_bind(&t, &x);
    CHECK(r.load && r.evicted == 1 && r.addr == 1 * TMEM_BLOCK && r.palette == 14);
    CHECK(!tmem_resident(&t, 1) && tmem_resident(&t, 0) && tmem_resident_count(&t) == 16);
}

// A slot reloaded with a sprite of another size and format: the owner drops
// the key, and the next bind is a load planned for the new texture
static void test_tmem_reloaded_slot(void) {
    Tmem t;
    tmem_reset(&t);
    CHECK(bind(&t, ci4(3)));                                 // 0x000, palette 15
    CHECK(bind(&t, ci4(1)));                                 // 0x200, palette 14
    tmem_drop_key(&t, 3);                                    // texture_load_slot(3, an RGBA16 sprite)
    TmemTexture big = rgba16(3);
    TmemBind r = tmem_bind(&t, &big);
    CHECK(r.load && r.evicted == 0 && r.addr == 0x400 && r.palette == -1);   // first 2 KB run clear of key 1
    CHECK(tmem_resident(&t, 1));
    r = tmem_bind(&t, &big);
    CHECK(!r.load && !r.set_tile && r.addr == 0x400 && r.palette == -1);
}

// On an LRU tie the placement that evicts fewer textures wins: one RGBA16
// texture goes rather than it and an older CI4 one
static void test_tmem_fewer_victims(void) {
    Tmem t;
    tmem_reset(&t);
    CHECK(bind(&t, ci4(1)));                                 // texels 0x000, palette 15 (0xF80)
    TmemTexture b = rgba16(2);
    TmemBind r = tmem_bind(&t, &b);
    CHECK(r.load && r.addr == 0x200);                        // blocks 4..19
    TmemTexture c = rgba16(3);
    r = tmem_bind(&t, &c);                                   // every run overlaps key 2; 0x800 would also take key 1's palette
    CHECK(r.load && r.evicted == 1 && r.addr == 0x600);
    CHECK(tmem_resident(&t, 1) && !tmem_resident(&t, 2));
}

// The in-place reorder of a strided table (texture_order_table's second half)
typedef struct {
    int16_t key;
    uint8_t tag;                                             // the entry's original index
    uint8_t payload[21];                                     // whole entries must move
} OrderEntry;

static void test_tmem_apply_order(void) {
    Tmem t;
    tmem_reset(&t);
    static const int16_t keys[10] = {4, 7, TMEM_KEY_NONE, 4, 9, 7, TMEM_KEY_NONE, 9, 4, 7};
    OrderEntry table[10];
    for (int i = 0; i < 10; i++) {
        table[i].key = keys[i];
        table[i].tag = (uint8_t)i;
        for (int b = 0; b < (int)sizeof(table[i].payload); b++) table[i].payload[b] = (uint8_t)(i * 31 + b);
    }
    uint8_t order[10];
    tmem_order(&t, keys, 10, order);
    tmem_apply_order(table, 10, (int)sizeof(OrderEntry), order);
    // Untextured first, then each texture's entries together, in their own order
    static const uint8_t expect[10] = {2, 6, 0, 3, 8, 1, 5, 9, 4, 7};
    for (int i = 0; i < 10; i++) {
        CHECK(table[i].tag == expect[i]);
        CHECK(table[i].key == keys[expect[i]]);
        bool whole = true;
        for (int b = 0; b < (int)sizeof(table[i].payload); b++)
            whole &= table[i].payload[b] == (uint8_t)(expect[i] * 31 + b);
        CHECK(whole);
    }
    // Applying the identity, or to fewer than two entries, changes nothing
    uint8_t identity[10] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9};
    tmem_apply_order(table, 10, (int)sizeof(OrderEntry), identity);
    for (int i = 0; i < 10; i++) CHECK(table[i].tag == expect[i]);
    uint8_t swap[2] = {1, 0};
    tmem_apply_order(table, 1, (int)sizeof(OrderEntry), swap);
    CHECK(table[0].tag == expect[0]);
}

static void test_tmem_order(void) {
    Tmem t;
    tmem_reset(&t);
    static const int16_t keys[8] = {0, 1, 2, 3, 0, 1, 2, 3};
    uint8_t order[8];
    tmem_order(&t, keys, 8, order);
    static const uint8_t grouped[8] = {0, 4, 1, 5, 2, 6, 3, 7};
    for (int i = 0; i < 8; i++) CHECK(order[i] == grouped[i]);

    // Resident textures first, TILE0's before the others, then the rest
    bind(&t, rgba16(2));
    bind(&t, rgba16(3));                                     // TILE0 describes 3
    tmem_order(&t, keys, 8, order);
    static const uint8_t resident_first[8] = {3, 7, 2, 6, 0, 4, 1, 5};
    for (int i = 0; i < 8; i++) CHECK(order[i] == resident_first[i]);

    // Draws without a texture come first, in their order; a permutation always
    static const int16_t some[6] = {5, TMEM_KEY_NONE, 6, 5, TMEM_KEY_NONE, 3};
    tmem_order(&t, some, 6, order);
    static const uint8_t expect[6] = {1, 4, 5, 0, 3, 2};
    for (int i = 0; i < 6; i++) CHECK(order[i] == expect[i]);
    tmem_order(&t, some, 0, order);                          // nothing to order
    CHECK(true);
}

void run_tmem_tests(void) {
    RUN_TEST(test_tmem_global_start);                        // first: tmem_rdp as the program starts
    RUN_TEST(test_tmem_fits);
    RUN_TEST(test_tmem_rgba16_pair);
    RUN_TEST(test_tmem_ci4_four);
    RUN_TEST(test_tmem_mixed);
    RUN_TEST(test_tmem_draw_protected);
    RUN_TEST(test_tmem_drop);
    RUN_TEST(test_tmem_limits);
    RUN_TEST(test_tmem_frames);
    RUN_TEST(test_tmem_order_steady);
    RUN_TEST(test_tmem_palettes_full);
    RUN_TEST(test_tmem_reloaded_slot);
    RUN_TEST(test_tmem_fewer_victims);
    RUN_TEST(test_tmem_order);
    RUN_TEST(test_tmem_apply_order);
}

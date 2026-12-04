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

// Parts (Phase 3 S7b): frames of a 128x64 CI4 sheet (4 KB: never whole in
// TMEM), 32x32 each, loaded on their own with their palette
static TmemRect cell(int f) {
    return (TmemRect){(uint16_t)(f % 4 * 32), (uint16_t)(f / 4 * 32), (uint16_t)(f % 4 * 32 + 32), (uint16_t)(f / 4 * 32 + 32)};
}
static TmemBind bind_frame(Tmem *t, int key, int f) {
    TmemTexture part = ci4(key);                             // 512 bytes of texels and the palette
    return tmem_bind_part(t, &part, cell(f));
}

static void test_tmem_parts(void) {
    Tmem t;
    tmem_reset(&t);
    TmemBind r = bind_frame(&t, 3, 0);
    CHECK(r.load && r.addr == 0x000 && r.palette == 15 && r.evicted == 0);
    CHECK(tmem_resident_part(&t, 3, cell(0)) && !tmem_resident_part(&t, 3, cell(1)));
    CHECK(!tmem_resident(&t, 3));                            // a part is not the whole texture
    r = bind_frame(&t, 3, 0);                                // the same frame: no load, TILE0 as it was
    CHECK(!r.load && !r.set_tile && r.addr == 0x000);

    // Another frame of the sheet is another entry; the first stays
    r = bind_frame(&t, 3, 1);
    CHECK(r.load && r.addr == 0x200 && r.palette == 14);
    r = bind_frame(&t, 3, 0);                                // resident: TILE0 pointed back at it
    CHECK(!r.load && r.set_tile && r.addr == 0x000 && r.palette == 15);
    r = bind_frame(&t, 3, 0);
    CHECK(!r.load && !r.set_tile);

    // A rectangle that differs by a texel is not the same part
    TmemTexture part = ci4(3);
    TmemRect shifted = cell(0);
    shifted.t1 = 31;
    r = tmem_bind_part(&t, &part, shifted);
    CHECK(r.load);

    // Whole textures and parts of the same key are separate; TILE0 knows which
    tmem_reset(&t);
    CHECK(bind(&t, ci4(5)));                                 // slot 5 whole...
    r = bind_frame(&t, 5, 2);                                // ...and a part of slot 5's image
    CHECK(r.load && r.addr == 0x200);
    TmemTexture whole5 = ci4(5);
    r = tmem_bind(&t, &whole5);                              // the whole one: resident, TILE0 back
    CHECK(!r.load && r.set_tile && r.addr == 0x000);
    r = bind_frame(&t, 5, 2);
    CHECK(!r.load && r.set_tile && r.addr == 0x200);

    // Four 512-byte frames fill the lower half; a fifth evicts the least recently used
    tmem_reset(&t);
    for (int f = 0; f < 4; f++) CHECK(bind_frame(&t, 1, f).load);
    for (int f = 0; f < 4; f++) CHECK(!bind_frame(&t, 1, f).load);
    CHECK(!bind_frame(&t, 1, 1).load);                       // frame 0 is now the oldest
    r = bind_frame(&t, 1, 4);
    CHECK(r.load && r.addr == 0x000 && r.evicted == 1);
    CHECK(!tmem_resident_part(&t, 1, cell(0)) && tmem_resident_part(&t, 1, cell(1)) &&
          tmem_resident_part(&t, 1, cell(4)));

    // Eight frames shown, drawn grouped by frame: one load per frame shown;
    // in an order that cycles through more frames than fit: one per draw
    static const int8_t grouped[16] = {0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7};
    static const int8_t cycling[16] = {0, 1, 2, 3, 4, 5, 6, 7, 0, 1, 2, 3, 4, 5, 6, 7};
    int loads_grouped = 0, loads_cycling = 0;
    tmem_reset(&t);
    for (int i = 0; i < 16; i++) loads_grouped += bind_frame(&t, 2, grouped[i]).load;
    tmem_reset(&t);
    for (int i = 0; i < 16; i++) loads_cycling += bind_frame(&t, 2, cycling[i]).load;
    CHECK(loads_grouped == 8 && loads_cycling == 16);

    // Dropping the key (texture_free_slot) drops its parts; other keys stay
    tmem_reset(&t);
    bind_frame(&t, 6, 0);
    bind_frame(&t, 6, 1);
    bind_frame(&t, 7, 0);
    tmem_drop_key(&t, 6);
    CHECK(!tmem_resident_part(&t, 6, cell(0)) && !tmem_resident_part(&t, 6, cell(1)));
    CHECK(tmem_resident_part(&t, 7, cell(0)) && tmem_resident_count(&t) == 1);
    r = bind_frame(&t, 7, 0);                                // TILE0 described 7's frame: still does
    CHECK(!r.load && !r.set_tile);
    tmem_drop_key(&t, 7);                                    // TILE0 described it: unknown now
    CHECK(t.tile == TMEM_KEY_NONE && tmem_resident_count(&t) == 0);
    // Another client's load drops the parts it overlaps, and TILE0
    bind_frame(&t, 8, 0);                                    // 0x000
    bind_frame(&t, 8, 1);                                    // 0x200
    tmem_drop_range(&t, 0x200, 16);
    CHECK(tmem_resident_part(&t, 8, cell(0)) && !tmem_resident_part(&t, 8, cell(1)));
    r = bind_frame(&t, 8, 0);
    CHECK(!r.load && r.set_tile);
    tmem_drop_all(&t);
    CHECK(tmem_resident_count(&t) == 0 && !tmem_resident_part(&t, 8, cell(0)));
    CHECK(!tmem_resident_part(&t, TMEM_KEY_NONE, cell(0)) && !tmem_resident_part(&t, TMEM_KEY_PART, cell(0)));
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

// Mip chains (Phase 3 S11b): levels one after another, each level's rows
// padded to 8 bytes as the loader pads them (a 4-bit width rounded to even)
static void test_tmem_chain_layout(void) {
    CHECK(tmem_pitch(32, 4) == 16 && tmem_pitch(8, 4) == 8 && tmem_pitch(3, 4) == 8 && tmem_pitch(1, 4) == 8);
    CHECK(tmem_pitch(32, 16) == 64 && tmem_pitch(3, 16) == 8 && tmem_pitch(5, 8) == 8 && tmem_pitch(17, 8) == 24);

    // 32x32 CI4 as mksprite --mipmap makes it: 32, 16, 8, 4 (it stops before 2)
    static const uint16_t w[4] = {32, 16, 8, 4}, h[4] = {32, 16, 8, 4};
    TmemChain c;
    CHECK(tmem_chain_layout(&c, 4, w, h, 4));
    CHECK(c.levels == 4 && c.bytes == 512 + 128 + 64 + 32);
    CHECK(c.offset[0] == 0 && c.offset[1] == 512 && c.offset[2] == 640 && c.offset[3] == 704);
    CHECK(c.pitch[0] == 16 && c.pitch[1] == 8 && c.pitch[2] == 8 && c.pitch[3] == 8);
    CHECK(c.width[3] == 4 && c.height[3] == 4);
    // The same as RGBA16: 2 KB + 512 + 128 + 32
    CHECK(tmem_chain_layout(&c, 4, w, h, 16) && c.bytes == 2048 + 512 + 128 + 32 && c.offset[3] == 2688);
    // One level is an ordinary texture
    CHECK(tmem_chain_layout(&c, 1, w, h, 16) && c.levels == 1 && c.bytes == 2048);
    // A chain past TMEM, an empty level, too many levels, an unknown depth: nothing
    static const uint16_t big_w[2] = {64, 32}, big_h[2] = {32, 16};
    CHECK(!tmem_chain_layout(&c, 2, big_w, big_h, 16) && c.levels == 0 && c.bytes == 0);
    static const uint16_t zero[2] = {8, 0};
    CHECK(!tmem_chain_layout(&c, 2, zero, zero, 16));
    uint16_t nine[9] = {256, 128, 64, 32, 16, 8, 4, 2, 1};
    CHECK(!tmem_chain_layout(&c, 9, nine, nine, 4));
    CHECK(!tmem_chain_layout(&c, 0, w, h, 16) && !tmem_chain_layout(&c, 2, w, h, 32));

    // A chain is one entry: bound, hit, evicted whole
    Tmem t;
    tmem_reset(&t);
    TmemTexture chain = { .key = 4, .bytes = 736, .pal_colors = 16 };        // the CI4 chain above
    TmemBind r = tmem_bind(&t, &chain);
    CHECK(r.load && r.addr == 0x000 && r.palette == 15 && tmem_resident_count(&t) == 1);
    CHECK(!bind(&t, chain) && bind(&t, ci4(5)));
    r = tmem_bind(&t, &(TmemTexture){ .key = 6, .bytes = 1536 });           // RGBA16 elsewhere: chain stays
    CHECK(r.load && tmem_resident(&t, 4) && tmem_resident(&t, 5));
}

// Pairs (Phase 3 S11b): a detail texture beside its base, never evicting it
static void test_tmem_pairs(void) {
    Tmem t;
    TmemBind ra, rb;
    tmem_reset(&t);
    TmemTexture base = ci4(1), detail = ci4(2);
    CHECK(tmem_fits_pair(&base, &detail));
    CHECK(tmem_bind_pair(&t, &base, &detail, &ra, &rb));
    CHECK(ra.load && rb.load && ra.addr == 0x000 && rb.addr == 0x200 && ra.palette == 15 && rb.palette == 14);
    CHECK(t.tile == 2);                                       // TILE0 describes the last bound, as after tmem_bind
    CHECK(tmem_bind_pair(&t, &base, &detail, &ra, &rb));      // both resident: two hits
    CHECK(!ra.load && !rb.load && ra.addr == 0x000 && rb.addr == 0x200);
    CHECK(tmem_bind_pair(&t, &base, &base, &ra, &rb) && rb.addr == ra.addr);   // one texture twice: one bind

    // Eviction with a pair: four CI4 textures fill the lower half; the pair's
    // base evicts the least recently used one, its detail the next, never the base
    tmem_reset(&t);
    for (int k = 0; k < 4; k++) bind(&t, ci4(k));
    TmemTexture b5 = ci4(5), d6 = ci4(6);
    CHECK(tmem_bind_pair(&t, &b5, &d6, &ra, &rb));
    CHECK(ra.load && ra.addr == 0x000 && rb.load && rb.addr == 0x200);
    CHECK(tmem_resident(&t, 5) && tmem_resident(&t, 6) && !tmem_resident(&t, 0) && !tmem_resident(&t, 1));
    CHECK(tmem_resident(&t, 2) && tmem_resident(&t, 3));
    // The base just bound is the most recent, so LRU alone would spare it too:
    // here only `keep` does. RGBA16 2 KB base at 0x200 (blocks 4..19, after a
    // CI4 texture): a 2 KB detail fits nowhere beside it (runs start every
    // 512 bytes), so both are placed again from the bottom
    tmem_reset(&t);
    CHECK(bind(&t, ci4(1)));                                  // 0x000
    TmemTexture big_base = rgba16(7), big_detail = rgba16(8);
    CHECK(bind(&t, big_base) && tmem_bind(&t, &big_base).addr == 0x200);
    CHECK(tmem_fits_pair(&big_base, &big_detail));
    CHECK(tmem_bind_pair(&t, &big_base, &big_detail, &ra, &rb));
    CHECK(ra.load && rb.load && ra.addr == 0x000 && rb.addr == 0x800);
    CHECK(tmem_resident(&t, 7) && tmem_resident(&t, 8) && !tmem_resident(&t, 1));
    CHECK(tmem_bind_pair(&t, &big_base, &big_detail, &ra, &rb) && !ra.load && !rb.load);
    // The detail resident already: a hit, the base loads around it
    tmem_reset(&t);
    CHECK(bind(&t, ci4(2)));                                  // the detail, 0x000
    CHECK(tmem_bind_pair(&t, &base, &detail, &ra, &rb));
    CHECK(ra.load && ra.addr == 0x200 && !rb.load && rb.addr == 0x000);

    // Pairs that never fit together: two 3 KB textures; two CI8 palettes at 0
    TmemTexture three_a = { .key = 1, .bytes = 3072 }, three_b = { .key = 2, .bytes = 3072 };
    CHECK(!tmem_fits_pair(&three_a, &three_b));
    tmem_reset(&t);
    CHECK(bind(&t, ci4(9)));
    CHECK(!tmem_bind_pair(&t, &three_a, &three_b, &ra, &rb));     // a bound alone, beside what was there
    CHECK(ra.load && ra.addr == 0x200 && tmem_resident(&t, 1) && !tmem_resident(&t, 2) && tmem_resident(&t, 9));
    TmemTexture ci8a = { .key = 1, .bytes = 512, .pal_colors = 256, .pal_fixed = true };
    TmemTexture ci8b = { .key = 2, .bytes = 512, .pal_colors = 256, .pal_fixed = true };
    CHECK(!tmem_fits_pair(&ci8a, &ci8b));
    CHECK(tmem_fits_pair(&ci8a, &(TmemTexture){ .key = 3, .bytes = 512, .pal_colors = 16 }) == false);  // CI8 takes every palette block
    // A CI4 chain and a CI4 detail fit the lower half together
    TmemTexture chain = { .key = 4, .bytes = 736, .pal_colors = 16 };
    CHECK(tmem_fits_pair(&chain, &detail));
    // A base that takes all of TMEM: the detail never fits; the base is bound
    // alone, and every later bind places as before (keep is cleared)
    tmem_reset(&t);
    TmemTexture full = { .key = 1, .bytes = 4096 };
    CHECK(!tmem_bind_pair(&t, &full, &detail, &ra, &rb));
    CHECK(ra.load && tmem_resident(&t, 1) && !tmem_resident(&t, 2) && t.keep == 0);
    CHECK(!tmem_bind_pair(&t, &full, &detail, &ra, &rb) && tmem_resident(&t, 1));
    CHECK(bind(&t, ci4(2)) && !tmem_resident(&t, 1));         // an ordinary bind evicts it as usual

    // An effect's tiles (TMEM_KEY_EFFECT): any bind, drop or client replaces
    // the mark, which tells the effects' bind its tiles are gone
    tmem_reset(&t);
    bind(&t, ci4(3));
    t.tile = TMEM_KEY_EFFECT;
    TmemTexture k3 = ci4(3);
    ra = tmem_bind(&t, &k3);                                  // a plain bind of the same texture: TILE0 pointed again
    CHECK(!ra.load && ra.set_tile && t.tile == 3);
    t.tile = TMEM_KEY_EFFECT;
    tmem_drop_key(&t, 9);                                     // any slot reloaded: the effect's tiles may have named it
    CHECK(t.tile == TMEM_KEY_NONE);
    t.tile = TMEM_KEY_EFFECT;
    tmem_drop_range(&t, 0, 0);
    CHECK(t.tile == TMEM_KEY_NONE);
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
    RUN_TEST(test_tmem_parts);
    RUN_TEST(test_tmem_order_steady);
    RUN_TEST(test_tmem_palettes_full);
    RUN_TEST(test_tmem_reloaded_slot);
    RUN_TEST(test_tmem_fewer_victims);
    RUN_TEST(test_tmem_order);
    RUN_TEST(test_tmem_apply_order);
    RUN_TEST(test_tmem_chain_layout);
    RUN_TEST(test_tmem_pairs);
}

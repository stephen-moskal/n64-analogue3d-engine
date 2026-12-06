#include <string.h>
#include "test.h"
#include "render/palette.h"
#include "render/material_fx.h"

// Palette operations, the pure half (src/render/palette.c), Phase 4 X1: the
// arithmetic, the cycle on the effect clock at 60 and 30 FPS, PaletteAnim.

#define SEC(s) ((uint64_t)((s) * 4294967296.0))     // seconds on the effect clock

static void test_palette_color(void) {
    CHECK(palette_rgba16(255, 255, 255, 255) == 0xFFFF);
    CHECK(palette_rgba16(255, 0, 0, 255) == 0xF801);
    CHECK(palette_rgba16(0, 0, 255, 0) == 0x003E);
    CHECK(palette_rgba16(8, 8, 8, 127) == ((1 << 11) | (1 << 6) | (1 << 1)));     // alpha under 128: clear
    CHECK(PALETTE_RATE(1) == 16 && PALETTE_RATE(0.5) == 8 && PALETTE_RATE(-2) == -32);
    CHECK(PALETTE_RATE(5000) == PALETTE_RATE_MAX && PALETTE_RATE(-5000) == -PALETTE_RATE_MAX);
}

static void test_palette_cycle_offset(void) {
    const int16_t one = PALETTE_RATE(1);
    CHECK(palette_cycle_offset(one, 0, 4) == 0);
    CHECK(palette_cycle_offset(one, SEC(0.99), 4) == 0);
    CHECK(palette_cycle_offset(one, SEC(1), 4) == 1);
    CHECK(palette_cycle_offset(one, SEC(3.5), 4) == 3);
    CHECK(palette_cycle_offset(one, SEC(4), 4) == 0);
    // Backwards: floored, so it steps at the same instants
    CHECK(palette_cycle_offset(-one, SEC(0.5), 4) == 3);
    CHECK(palette_cycle_offset(-one, SEC(1), 4) == 3);
    CHECK(palette_cycle_offset(-one, SEC(1.5), 4) == 2);
    // Fractional rates: 2.5 entries a second over 6 entries
    CHECK(palette_cycle_offset(PALETTE_RATE(2.5), SEC(2), 6) == 5);
    CHECK(palette_cycle_offset(PALETTE_RATE(2.5), SEC(2.41), 6) == 0);   // 6.025 entries: a whole turn
    CHECK(palette_cycle_offset(PALETTE_RATE(2.5), SEC(2.39), 6) == 5);
    // Nothing to rotate
    CHECK(palette_cycle_offset(one, SEC(10), 1) == 0 && palette_cycle_offset(0, SEC(10), 8) == 0);
    // Exact at any time: a whole period later the same offset, also after
    // 2^31 seconds and at the clock's end, for the fastest rates
    const int16_t rates[] = { PALETTE_RATE_MAX, -PALETTE_RATE_MAX, 1, -1, 37 };
    const uint64_t times[] = { SEC(1.25), (uint64_t)1 << 62, ~(uint64_t)0 - SEC(200) };
    for (unsigned r = 0; r < sizeof(rates) / sizeof(rates[0]); r++)
        for (unsigned k = 0; k < sizeof(times) / sizeof(times[0]); k++) {
            // count * 16 seconds move a range rate * count entries: whole
            // turns for any rate
            const int count = 7;
            uint64_t t = times[k], later = t + SEC(count * 16);
            int a = palette_cycle_offset(rates[r], t, count), b = palette_cycle_offset(rates[r], later, count);
            CHECK(a == b && a >= 0 && a < count);
        }
}

// 60 FPS, 30 FPS and uneven frames reach the same clock, so the same colours
static void test_palette_cycle_frame_rates(void) {
    const int16_t rate = PALETTE_RATE(7.3);
    uint64_t t60 = 0, t30 = 0;
    const uint64_t f60 = material_fx_time_units(1.0f / 60.0f), f30 = material_fx_time_units(1.0f / 30.0f);
    bool same = true;
    for (int frame = 0; frame < 30 * 20; frame++) {           // 20 s at 30 FPS
        t60 += 2 * f60;
        t30 += f30;
        same &= palette_cycle_offset(rate, t60, 12) == palette_cycle_offset(rate, t30, 12);
    }
    CHECK(t60 == t30 && same);
}

static void test_palette_rotate_tint(void) {
    uint16_t src[6] = {10, 11, 12, 13, 14, 15}, dst[6];
    memcpy(dst, src, sizeof(dst));
    palette_rotate(dst, src, 1, 4, 1);                        // entries 1-4 move up one
    const uint16_t want[6] = {10, 14, 11, 12, 13, 15};
    CHECK(memcmp(dst, want, sizeof(want)) == 0);
    palette_rotate(dst, src, 1, 4, 3);
    const uint16_t want3[6] = {10, 12, 13, 14, 11, 15};
    CHECK(memcmp(dst, want3, sizeof(want3)) == 0);

    const uint16_t black = palette_rgba16(0, 0, 0, 255), white = palette_rgba16(255, 255, 255, 255);
    const uint16_t red = palette_rgba16(255, 0, 0, 255), clear = palette_rgba16(255, 255, 255, 0);
    CHECK(palette_tint_color(white, red, 0) == white);
    CHECK(palette_tint_color(white, red, PALETTE_TINT_FULL) == red);
    CHECK(palette_tint_color(black, white, 128) == palette_rgba16(128, 128, 128, 255));   // 31 * 128 / 255 = 15.6: 16
    CHECK(palette_tint_color(white, black, 128) == palette_rgba16(120, 120, 120, 255));   // 31 - 15.6 = 15.4: 15
    CHECK(palette_tint_color(clear, red, PALETTE_TINT_FULL) == (red & ~1u));                // the alpha bit stays
    CHECK(palette_tint_color(black, white, 1000) == white);                                  // clamped
}

static void test_palette_anim(void) {
    uint16_t source[8], base[8], out[8];
    for (int i = 0; i < 8; i++) source[i] = (uint16_t)(100 + i);
    PaletteAnim a;
    palette_anim_init(&a, source, base, 8);
    CHECK(a.colors == 8 && memcmp(base, source, sizeof(base)) == 0);
    CHECK(palette_anim_due(&a, 0));                           // never computed
    palette_anim_compute(&a, 0, out);
    CHECK(memcmp(out, source, sizeof(out)) == 0 && !palette_anim_due(&a, SEC(100)));

    // Set and swap write the base; the source stays
    CHECK(palette_anim_set(&a, 3, 7) && !palette_anim_set(&a, 8, 7) && !palette_anim_set(&a, -1, 7));
    CHECK(palette_anim_due(&a, 0));
    const uint16_t variant[3] = {1, 2, 3};
    CHECK(palette_anim_swap(&a, variant, 3));
    palette_anim_compute(&a, 0, out);
    CHECK(out[0] == 1 && out[2] == 3 && out[3] == 7 && out[7] == 107 && source[3] == 103);
    CHECK(palette_anim_swap(&a, NULL, 0));                    // the source's colours again
    palette_anim_compute(&a, 0, out);
    CHECK(memcmp(out, source, sizeof(out)) == 0);
    CHECK(!palette_anim_swap(&a, variant, 0));                // nothing to copy

    // Cycles: ranges inside the palette, at least two entries, no overlap
    palette_anim_reset(&a);
    CHECK(!palette_anim_cycle(&a, 6, 4, PALETTE_RATE(1)));   // past entry 7
    CHECK(!palette_anim_cycle(&a, 2, 1, PALETTE_RATE(1)));
    CHECK(palette_anim_cycle(&a, 0, 4, PALETTE_RATE(1)));
    CHECK(!palette_anim_cycle(&a, 3, 2, PALETTE_RATE(1)));   // overlaps 0-3
    CHECK(palette_anim_cycle(&a, 4, 2, PALETTE_RATE(-2)));
    CHECK(palette_anim_cycle(&a, 6, 2, 0));                   // stands still: allowed
    CHECK(palette_anim_cycle(&a, 0, 4, PALETTE_RATE(1)));    // the same range again: replaced
    palette_anim_compute(&a, SEC(1), out);                    // 0-3 one up; 4-5 back by two: unchanged; 6-7 still
    const uint16_t at1[8] = {103, 100, 101, 102, 104, 105, 106, 107};
    CHECK(memcmp(out, at1, sizeof(at1)) == 0);
    CHECK(!palette_anim_due(&a, SEC(1)));                     // nothing moved: no new output
    CHECK(palette_anim_due(&a, SEC(1.25)));                   // 4-5 moved on
    palette_anim_compute(&a, SEC(1.25), out);                 // 4-5: -2.5 entries floored = -3 = 1 (mod 2)
    CHECK(out[4] == 105 && out[5] == 104);
    // A fifth cycle has no room (PALETTE_MAX_CYCLES = 4 by default)
    uint16_t big_src[16], big_base[16];
    memset(big_src, 0, sizeof(big_src));
    PaletteAnim b;
    palette_anim_init(&b, big_src, big_base, 16);
    for (int c = 0; c < PALETTE_MAX_CYCLES; c++) CHECK(palette_anim_cycle(&b, c * 2, 2, PALETTE_RATE(1)));
    CHECK(!palette_anim_cycle(&b, 12, 2, PALETTE_RATE(1)));
    CHECK(palette_anim_cycle(&b, 0, 0, 0) && palette_anim_cycle(&b, 12, 2, PALETTE_RATE(1)));   // removed, then room
    CHECK(!palette_anim_cycle(&b, 0, 0, 0));                  // nothing starts at 0 any more

    // The tint applies after the cycles; reset clears all
    palette_anim_tint(&a, palette_rgba16(255, 255, 255, 255), PALETTE_TINT_FULL);
    palette_anim_compute(&a, SEC(1), out);
    CHECK(out[0] == 0xFFFF && out[1] == 0xFFFE);              // white, each entry's alpha bit kept (103 odd, 100 even)
    uint32_t before = a.changes;
    palette_anim_tint(&a, palette_rgba16(255, 255, 255, 255), PALETTE_TINT_FULL);
    CHECK(a.changes == before);                               // the same tint again changes nothing
    palette_anim_reset(&a);
    palette_anim_compute(&a, SEC(1), out);
    CHECK(memcmp(out, source, sizeof(out)) == 0 && a.tint_amount == 0);
}

// The frames the updates observe (texture_palette.c's epochs)
static void test_palette_frame_clock(void) {
    enum { FB_COUNT = 3 };                                      // ENGINE_FB_COUNT
    const uintptr_t fb[FB_COUNT] = {0x1000, 0x2000, 0x3000};
    PaletteFrameClock c = {0};

    // The frame queue on: the submitted count moves every frame
    for (uint32_t f = 0; f < 6; f++) CHECK(palette_frame_observe(&c, f, fb[f % FB_COUNT], true) == f + 1);

    // The queue off: the count stands still, the framebuffers come back every
    // FB_COUNT frames. The engine's once-a-frame call counts every frame, the
    // same framebuffer FB_COUNT frames later included
    c = (PaletteFrameClock){0};
    for (uint32_t f = 0; f < 3 * FB_COUNT; f++) CHECK(palette_frame_observe(&c, 7, fb[f % FB_COUNT], true) == f + 1);
    // ... also across frames in which nothing observed (a scene's reset frame)
    uint32_t e = c.epoch;
    CHECK(palette_frame_observe(&c, 7, fb[(3 * FB_COUNT - 1) % FB_COUNT], true) == e + 1);

    // A game's call in the same frame, before or after the engine's: one frame
    c = (PaletteFrameClock){0};
    CHECK(palette_frame_observe(&c, 7, fb[0], true) == 1);
    CHECK(palette_frame_observe(&c, 7, fb[0], false) == 1);    // the engine's, then the game's
    CHECK(palette_frame_observe(&c, 7, fb[1], false) == 2);    // next frame: the game's first ...
    CHECK(palette_frame_observe(&c, 7, fb[1], true) == 2);     // ... then the engine's
    CHECK(palette_frame_observe(&c, 7, fb[1], false) == 2);    // and the game's again
    // A game with a loop of its own, every frame, the queue off: the
    // framebuffer differs from the frame before every time
    c = (PaletteFrameClock){0};
    for (uint32_t f = 0; f < 2 * FB_COUNT; f++) {
        CHECK(palette_frame_observe(&c, 7, fb[f % FB_COUNT], false) == f + 1);
        CHECK(palette_frame_observe(&c, 7, fb[f % FB_COUNT], false) == f + 1);   // twice in a frame: one
    }
}

// The ring: one buffer per frame, never back before depth - 1 frames
static void test_palette_ring(void) {
    enum { DEPTH = 4, FB_COUNT = 3 };                           // TEXTURE_PALETTE_RING, ENGINE_FB_COUNT
    PaletteRing r;
    palette_ring_init(&r);
    uint32_t age;
    CHECK(palette_ring_write(&r, DEPTH, 1, &age) == 0 && age == UINT32_MAX);
    CHECK(palette_ring_write(&r, DEPTH, 1, &age) == 0 && age == 0);          // the same frame: rewritten
    CHECK(palette_ring_write(&r, DEPTH, 2, &age) == 1 && age == UINT32_MAX);
    CHECK(palette_ring_write(&r, DEPTH, 3, &age) == 2);
    CHECK(palette_ring_write(&r, DEPTH, 4, &age) == 3);
    CHECK(palette_ring_write(&r, DEPTH, 5, &age) == 0 && age == 3);          // buffer 0 left the screen at 2
    // A write every frame for a while: every reuse at least FB_COUNT frames on
    bool safe = true;
    for (uint32_t e = 6; e < 60; e++) {
        palette_ring_write(&r, DEPTH, e, &age);
        safe &= age == UINT32_MAX || age >= FB_COUNT;
    }
    CHECK(safe);

    // The review's case: the frame queue off, a cycle that changes every
    // FB_COUNT frames, observed by the engine every frame. Each write lands in
    // the next buffer (before, a write found the frame's two values equal to
    // the last write's and rewrote the buffer frames in flight still read)
    const uintptr_t fb[FB_COUNT] = {0x1000, 0x2000, 0x3000};
    PaletteFrameClock c = {0};
    palette_ring_init(&r);
    int last = -1;
    bool advanced = true;
    for (uint32_t f = 0; f < 8 * FB_COUNT; f++) {
        uint32_t epoch = palette_frame_observe(&c, 0, fb[f % FB_COUNT], true);
        if (f % FB_COUNT) continue;                              // the palette changes every FB_COUNT frames
        int b = palette_ring_write(&r, DEPTH, epoch, &age);
        advanced &= b != last && (age == UINT32_MAX || age >= FB_COUNT);
        last = b;
    }
    CHECK(advanced);
}

void run_palette_tests(void) {
    RUN_TEST(test_palette_frame_clock);
    RUN_TEST(test_palette_ring);
    RUN_TEST(test_palette_color);
    RUN_TEST(test_palette_cycle_offset);
    RUN_TEST(test_palette_cycle_frame_rates);
    RUN_TEST(test_palette_rotate_tint);
    RUN_TEST(test_palette_anim);
}

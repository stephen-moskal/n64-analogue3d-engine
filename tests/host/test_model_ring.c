#include "test.h"
#include "model/model_ring.h"
#include <stdint.h>
#include <string.h>

// The Tiny3D module's per-frame ring (src/model/model_ring.h, Phase 4 T1):
// which slot each frame gets, when a slot comes back, and the frame identity
// model.c feeds it (the frames submitted before this one, its framebuffer).

#define DEPTH 3
#define SLOTS 4

static void test_one_frame(void) {
    ModelRing r;
    model_ring_init(&r, DEPTH, SLOTS);
    CHECK(model_ring_take(&r) == -1);                       // no frame seen yet
    CHECK(model_ring_begin_pass(&r, 4) == -1);
    CHECK(model_ring_frame(&r, 7, 0x1000));
    for (int i = 0; i < SLOTS; i++) CHECK(model_ring_take(&r) == i);   // segment 0, in order
    CHECK(model_ring_take(&r) == -1);                       // the frame's slots used up
    CHECK(!model_ring_frame(&r, 7, 0x1000));                // the same frame: still used up
    CHECK(model_ring_take(&r) == -1);
}

static void test_segments(void) {
    ModelRing r;
    model_ring_init(&r, DEPTH, SLOTS);
    const uintptr_t fb[3] = {0x1000, 0x2000, 0x3000};
    for (int f = 0; f < 7; f++) {
        CHECK(model_ring_frame(&r, (uint32_t)f, fb[f % 3]));
        CHECK(model_ring_take(&r) == (f % DEPTH) * SLOTS);   // a frame's first slot: its segment's
        CHECK(model_ring_take(&r) == (f % DEPTH) * SLOTS + 1);
    }
}

// Either value changing is a new frame; the same pair is the same frame (a
// frame's update and its draw)
static void test_identity(void) {
    ModelRing r;
    model_ring_init(&r, DEPTH, SLOTS);
    CHECK(model_ring_frame(&r, 10, 0x1000));
    CHECK(!model_ring_frame(&r, 10, 0x1000));
    CHECK(model_ring_frame(&r, 11, 0x1000));                // frame queue on: the serial moved
    CHECK(r.segment == 1);
    CHECK(model_ring_frame(&r, 11, 0x2000));                // frame queue off: only the framebuffer moves
    CHECK(r.segment == 2);
    CHECK(model_ring_frame(&r, 12, 0x3000));
    CHECK(r.segment == 0);                                  // back to the first after DEPTH frames
}

// The property the ring exists for: a slot handed out in frame F is not
// handed out again before frame F + DEPTH, whatever each frame takes
static void test_reuse_distance(void) {
    ModelRing r;
    model_ring_init(&r, DEPTH, SLOTS);
    int last_frame[DEPTH * SLOTS];
    for (int i = 0; i < DEPTH * SLOTS; i++) last_frame[i] = -1000;
    uint32_t seed = 12345;
    int violations = 0, taken = 0;
    for (int f = 0; f < 500; f++) {
        model_ring_frame(&r, (uint32_t)f, (uintptr_t)(0x1000 * (1 + f % 3)));
        seed = seed * 1103515245u + 12345u;
        int want = (int)((seed >> 16) % (SLOTS + 2));      // sometimes more than the frame has
        for (int k = 0; k < want; k++) {
            int s = model_ring_take(&r);
            if (s < 0) break;
            CHECK(s >= 0 && s < DEPTH * SLOTS);
            if (f - last_frame[s] < DEPTH) violations++;
            last_frame[s] = f;
            taken++;
        }
    }
    CHECK(violations == 0);
    CHECK(taken > 500);
}

static void test_passes(void) {
    ModelRing r;
    model_ring_init(&r, DEPTH, SLOTS);
    model_ring_frame(&r, 1, 0x1000);
    CHECK(model_ring_begin_pass(&r, 2) == 0);
    CHECK(model_ring_begin_pass(&r, 2) == 1);
    CHECK(model_ring_begin_pass(&r, 2) == -1);              // the frame's limit
    model_ring_frame(&r, 2, 0x2000);
    CHECK(model_ring_begin_pass(&r, 2) == 0);               // a new frame starts at none
}

static void test_limits(void) {
    ModelRing r;
    model_ring_init(&r, 0, 0);                              // clamped to one frame of one slot
    CHECK(r.depth == 1 && r.per_frame == 1);
    model_ring_frame(&r, 1, 0x1000);
    CHECK(model_ring_take(&r) == 0);
    CHECK(model_ring_take(&r) == -1);
    model_ring_frame(&r, 2, 0x2000);
    CHECK(model_ring_take(&r) == 0);                        // depth 1: the next frame reuses it
}

// n slots in one call (model_frame_matrices): consecutive, from the frame's
// segment, all or none
static void test_take_n(void) {
    ModelRing r;
    model_ring_init(&r, DEPTH, SLOTS);
    CHECK(model_ring_take_n(&r, 1) == -1);                  // no frame seen yet
    model_ring_frame(&r, 1, 0x1000);
    model_ring_frame(&r, 2, 0x2000);                        // segment 1
    CHECK(model_ring_take_n(&r, 3) == SLOTS);               // its first three
    CHECK(model_ring_take_n(&r, 2) == -1);                  // one left: none taken ...
    CHECK(r.used == 3);
    CHECK(model_ring_take_n(&r, 1) == SLOTS + 3);           // ... so the last one is still there
    CHECK(model_ring_take_n(&r, 1) == -1);
    model_ring_frame(&r, 3, 0x3000);
    CHECK(model_ring_take_n(&r, 0) == -1 && model_ring_take_n(&r, -2) == -1 && r.used == 0);
    CHECK(model_ring_take_n(&r, SLOTS) == 2 * SLOTS);       // a whole frame at once
    CHECK(model_ring_take(&r) == -1);
}

void run_model_ring_tests(void) {
    RUN_TEST(test_take_n);
    RUN_TEST(test_one_frame);
    RUN_TEST(test_segments);
    RUN_TEST(test_identity);
    RUN_TEST(test_reuse_distance);
    RUN_TEST(test_passes);
    RUN_TEST(test_limits);
}

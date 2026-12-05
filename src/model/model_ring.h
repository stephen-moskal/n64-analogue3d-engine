#ifndef MODEL_RING_H
#define MODEL_RING_H

// The per-frame ring's arithmetic (Phase 4 T1; pure, host-tested in
// tests/host/test_model_ring.c). model.c keeps Tiny3D's per-frame matrices in
// it; the memory is model.c's, this only says which slot is whose.
//
// Why a ring: Tiny3D's t3d_matrix_set() records a matrix's address, and the
// RSP reads the 64 bytes when it runs the command, frames after the CPU
// wrote them (the spike T0, ROADMAP_v2 §8.2). A slot written for frame F may
// be written again only once F has run, and libdragon hands the CPU a
// framebuffer for frame F + 2 only after F has been shown: so `depth` frames
// of slots, each frame using its own segment, are safe when depth is at
// least ENGINE_FB_COUNT - 1 plus the frames a game writes ahead (model.h
// takes ENGINE_FB_COUNT: one frame ahead is allowed).
//
// A frame is told apart from the one before by two values the caller passes
// (model.c: the frames the engine had submitted when it began, and its
// framebuffer): either one changing is a new frame. A frame in which the ring
// is not used costs nothing; a skipped frame only makes a reuse later.

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t  serial;       // the current frame's first value (model.c: frames submitted before it)
    uintptr_t fb;           // its second (model.c: its framebuffer)
    bool      seen;         // a frame has been seen since model_ring_init()
    uint16_t  depth;        // frames whose slots exist at once
    uint16_t  per_frame;    // slots each frame may take
    uint16_t  segment;      // the current frame's segment, 0 .. depth - 1
    uint16_t  used;         // slots the current frame has taken
    uint16_t  passes;       // passes the current frame has begun (model_ring_begin_pass)
} ModelRing;

// depth >= 1 frames of per_frame >= 1 slots each; no frame seen yet
void model_ring_init(ModelRing *r, int depth, int per_frame);

// The caller is in the frame (serial, fb): when it differs from the last one
// in either value, the next segment becomes the current frame's, with no
// slot taken and no pass begun. Returns whether the frame changed.
bool model_ring_frame(ModelRing *r, uint32_t serial, uintptr_t fb);

// The next free slot of the current frame: an index in 0 .. depth * per_frame
// - 1, or -1 when the frame has taken per_frame slots (or no frame was seen)
int model_ring_take(ModelRing *r);

// n >= 1 consecutive slots of the current frame (Phase 4 T4: an instance
// loop's matrices in one call): the first one's index, or -1, taking none,
// when fewer than n are left (or n < 1, or no frame was seen)
int model_ring_take_n(ModelRing *r, int n);

// Counts a pass of the current frame: its index (0, 1, ...), or -1 when the
// frame has begun max passes already (or no frame was seen)
int model_ring_begin_pass(ModelRing *r, int max);

#endif

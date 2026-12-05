#ifndef MODEL_INTERNAL_H
#define MODEL_INTERNAL_H

// What the module's files share (model.c: the pass and the ring; model_file.c:
// models; model_object.c: scene objects). Not for games: model.h is the API.

#include "model.h"

// The pass the frame has open, as the drawing calls need it
typedef struct {
    bool     open;              // between model_pass_begin*() and model_pass_end()
    bool     fog;               // the open pass's blender reads the shade alpha (the fog bridge)
    uint32_t drawflags;         // the Tiny3D draw flags it set (restored after every model)
    uint32_t frame;             // counts the frames model_frame_sync() has seen: tells frames apart
    // What model_draw*() submitted: this frame so far, and the frame before
    uint32_t triangles, vertices, draws;
    uint32_t triangles_last, vertices_last, draws_last;
} ModelPassState;

extern ModelPassState model_pass_state;

// The current frame's identity (model_ring.h): rotates the frame counters and
// the ring when the caller is in a new frame. Every drawing call starts with it.
void model_frame_sync(void);

// Refusals a drawing call logs once: the reason as model.c's table names it
enum {
    MODEL_WHY_RECORDING, MODEL_WHY_HEAP, MODEL_WHY_SLOTS, MODEL_WHY_PASSES, MODEL_WHY_UNENDED,
    MODEL_WHY_NO_PASS, MODEL_WHY_PASS_ALONE, MODEL_WHY_COUNT
};
void model_refuse(int why);

#endif

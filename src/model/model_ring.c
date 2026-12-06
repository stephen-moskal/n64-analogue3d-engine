#include "model_ring.h"
#include "model_hot.h"       // MODEL_HOT: these run once per matrix slot a loop takes

void model_ring_init(ModelRing *r, int depth, int per_frame) {
    *r = (ModelRing){
        .depth     = (uint16_t)(depth < 1 ? 1 : depth),
        .per_frame = (uint16_t)(per_frame < 1 ? 1 : per_frame),
    };
}

MODEL_HOT bool model_ring_frame(ModelRing *r, uint32_t serial, uintptr_t fb) {
    if (r->seen && r->serial == serial && r->fb == fb) return false;
    // The first frame takes segment 0; each later one the next, so a segment
    // comes back after `depth` frames
    r->segment = r->seen ? (uint16_t)((r->segment + 1) % r->depth) : 0;
    r->seen = true;
    r->serial = serial;
    r->fb = fb;
    r->used = 0;
    r->passes = 0;
    return true;
}

MODEL_HOT int model_ring_take(ModelRing *r) {
    return model_ring_take_n(r, 1);
}

MODEL_HOT int model_ring_take_n(ModelRing *r, int n) {
    if (!r->seen || n < 1 || n > r->per_frame - r->used) return -1;
    const int first = r->segment * r->per_frame + r->used;
    r->used = (uint16_t)(r->used + n);
    return first;
}

int model_ring_begin_pass(ModelRing *r, int max) {
    if (!r->seen || r->passes >= max) return -1;
    return r->passes++;
}

#ifndef MODEL_INTERNAL_H
#define MODEL_INTERNAL_H

// What the module's files share (model.c: the pass and the ring; model_file.c:
// models; model_batch.c: many copies of one model; model_object.c: scene
// objects). Not for games: model.h is the API.

#include "model.h"

// Tiny3D's light slots beside the ambient (t3d_light_set_count: 0..7)
#define T3D_LIGHTS_MAX 7

// A loaded model as the module keeps it (model_file.c builds it; the batch
// draw of model_batch.c reads it)
#define NO_MATERIAL 0xFF        // a part without a material (ModelPart.mat)
_Static_assert(MODEL_MAX_MATERIALS < NO_MATERIAL, "a material index is a byte below NO_MATERIAL");

typedef struct {
    rspq_block_t *block;        // the material's whole state (and Z writes off for a translucent one)
    T3DMaterial  *mat;          // in the file
    int16_t       rate[2];      // scroll along S, T: MATERIAL_FX_RATE units (0: still)
    uint16_t      period[2];    // Texture 0's repeat along S, T in 1/32 texels (model_scroll_period)
    bool          translucent;
    bool          unshaded;     // its triangles carry no shade (the importer: a combiner without SHADE)
} ModelMat;

typedef struct {
    rspq_block_t *block;        // the part's vertex loads and triangles; also its object's userBlock,
                                // which t3d_model_free() frees
    T3DObject    *obj;          // in the file: name, box, triangle count
    uint16_t      vertices;     // what its loads transform
    uint8_t       mat;          // index into ModelData.mat, NO_MATERIAL: none
    bool          translucent;
} ModelPart;

struct ModelData {
    T3DModel  *t3d;
    ModelPart *part;            // part_count entries, after mat[] in the same allocation
    uint16_t   part_count, mat_count;
    bool       vertex_fx;       // a material sets a vertex effect of its own (Fast64's texture generation)
    ModelMat   mat[];
};

// The pass the frame has open, as the drawing calls need it
typedef struct {
    bool     open;              // between model_pass_begin*() and model_pass_end()
    bool     fog;               // the open pass's blender reads the shade alpha (the fog bridge)
    uint32_t drawflags;         // the Tiny3D draw flags it set (restored after every model)
    uint32_t frame;             // counts the frames model_frame_sync() has seen: tells frames apart
    // The frame's last pass begun, for a model object that opens a pass of its
    // own after it (model_object.c): its options and whether it was unlit.
    // Cleared when a new frame begins
    bool          frame_pass;   // the current frame has begun a pass
    bool          frame_unlit;  // its light was NULL
    ModelPassOpts frame_opts;
    // The Tiny3D lights the open pass set (set_lights), which
    // model_light_reset() puts back after an object lit by a probe
    uint8_t  light_ambient[4];
    uint8_t  light_sun_color[4];
    float    light_sun_dir[3];      // world space, toward the sun
    uint8_t  light_count;           // Tiny3D's lights: the sun first when light_sun, then the point lights
    bool     light_sun;
    // What model_draw*() submitted: this frame so far, and the frame before
    uint32_t triangles, vertices, draws;
    uint32_t triangles_last, vertices_last, draws_last;
    uint16_t matrices_last, passes_last;    // the ring's counts of the frame before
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

// count copies of m's opaque parts (translucent: its translucent parts), each
// with its matrix (a T3DMat4FP; NULL: that copy is skipped): each material's
// block once for all of them (model_batch.c; the instance tables' draw,
// model_instances.c). The caller has synced the frame (model_frame_sync()),
// checked that a pass is open, that m has parts of the kind asked for, and
// that count is at least 1: it checks none of them (an emptied m, a model
// freed before its table, draws nothing). One draw in model_stats()
void model_draw_batch(const Model *m, const void *const *matrices, int count, bool translucent);

// What a batch does after a material's block for a material that needs more:
// the shade flag in a fogged pass, a scroll's offset (true when it set one).
// Cold, once per material change of a batch (tools/hot_text.py's
// MODEL_COLD_OK names it); model_file.c's, beside draw_parts()
bool batch_material_extra(const ModelMat *mm);

#endif

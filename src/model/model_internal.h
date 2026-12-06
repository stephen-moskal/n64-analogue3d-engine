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
    bool          fogless;      // what it draws reads the shade alpha, which a fogged pass gives the fog:
                                //   its block turns the fog off (model_combiner_reads_shade_alpha)
    bool          mip_off;      // no texture in a model with mip levels: its block turns them off
    uint8_t       extra;        // MODEL_MAT_*: what a draw does at this material beside its block
} ModelMat;

// ModelMat.extra: a draw hands a change to this material to the cold
// batch_material_extra() when one of these applies (MODEL_MAT_FOGGED only in
// a fogged pass); the common material is its block alone
#define MODEL_MAT_SCROLL 0x01   // a scroll's offset before the parts' vertex loads
#define MODEL_MAT_FOGGED 0x02   // unshaded (sent shaded: the fog blender reads the shade alpha) or fogless
// A draw's state from one material change to the next (batch_material_extra())
#define MODEL_DRAW_FOG_OFF 0x01 // the material before turned the pass's fog off: back on before the next
#define MODEL_DRAW_OFFSET  0x02 // a scroll's offset is set: the draw's end clears it

// A decal lies on a surface drawn before it: an opaque material in the RDP's
// decal Z mode (Fast64's Opaque Decal). model_load() puts such parts after a
// model's other opaque parts, and a scenery orders them so (model_scenery.c)
static inline bool model_mat_opaque_decal(const T3DMaterial *mat) {
    return mat && mat->blendMode == 0 && (mat->otherModeValue & SOM_ZMODE_MASK) == SOM_ZMODE_DECAL;
}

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
    uint16_t   generation;      // model_set_material() counts it up when a part changes between opaque
                                //   and translucent, model_hide_parts() when it hides parts: a scenery or
                                //   an instance table built before reads it at its selection and logs that
                                //   it is stale (model_generation())
    rspq_block_t *fog_on;       // Tiny3D's fog on again after a fogless material (NULL: the model has none).
                                //   A block: -Os keeps t3d_fog_set_enabled() out of line, and the marked
                                //   draws call nothing unmarked per part (model_hot.h)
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

// A draw's change to a material that needs more than its block (ModelMat.extra
// under the draw's mask, or the fog of the material before to put back), for
// draw_parts() and model_draw_batch() alike: the pass's fog back (its mode
// popped and pushed again, Tiny3D's fog on), the material's block, then the
// shade flag of an unshaded material in a fogged pass and a scroll's offset.
// Takes and returns the draw's state (MODEL_DRAW_*); the draw's end turns the
// fog back on after a last fogless material (ModelData.fog_on) and clears an
// offset. Cold, once per such material change (tools/hot_text.py's
// MODEL_COLD_OK names it); model_file.c's
unsigned batch_material_extra(const ModelData *d, const ModelMat *mm, unsigned state);

// The draw's mask of ModelMat.extra: what matters in the open pass
static inline unsigned model_draw_extra_mask(void) {
    return model_pass_state.fog ? MODEL_MAT_SCROLL | MODEL_MAT_FOGGED : MODEL_MAT_SCROLL;
}

// Which of m's parts are drawn and translucent, as a count model_set_material()
// and model_hide_parts() move on (ModelData.generation; 0 for an empty model).
// A table built from m keeps the value it saw and compares it at its
// selection (cold)
static inline uint16_t model_generation(const Model *m) {
    return (m && m->data) ? m->data->generation : 0;
}

// The scenery's and the instance tables' log line for a table built before
// such a change (once a run; model_file.c's)
void model_table_stale(const char *who);

#endif

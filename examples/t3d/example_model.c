// The example's model from Blender (docs/ASSET_PIPELINE.md): the lantern of
// assets/models/lantern.glb, which the build turned into
// rom:/models/lantern.t3dm. Loading and drawing a model is stage T4's model
// API, which does not exist yet: this file does by hand, with Tiny3D's own
// calls, what that API will do, and is what it replaces. The frame queue's
// rules apply as to the cube (docs/RENDER_PATHS.md, "Rules the frame queue
// sets"): the model's commands are recorded once at load, replayed by each
// frame's pass, and everything frames may still read is freed after the RDP.

#include <t3d/t3dmodel.h>               // Tiny3D's model files: a game's files may include Tiny3D
#include "example.h"
#include "engine/engine.h"
#include "model/model.h"
#include "render/floor.h"

#define LANTERN_PATH  "rom:/models/lantern.t3dm"
#define LANTERN_YAW   0.5f              // radians: turned to show two sides
// Its position: on the floor between the pillar and the cube. The scale is 1:
// the file's units are already world units (MODEL_SCALE, 64 per Blender unit)
static const float lantern_pos[3] = {0.0f, FLOOR_Y, 0.0f};

static T3DModel  *lantern;              // the file; its textures in Tiny3D's cache, its commands in userBlock
static T3DMat4FP *lantern_matrix;       // never changes: memory of its own, no ring slot

bool example_model_load(void) {
    lantern_matrix = malloc_uncached(sizeof(T3DMat4FP));
    if (!lantern_matrix) return false;
    const float scale[3] = {1.0f, 1.0f, 1.0f};
    const float rot[3]   = {0.0f, LANTERN_YAW, 0.0f};
    t3d_mat4fp_from_srt_euler(lantern_matrix, scale, rot, lantern_pos);
    // The file, then its commands: recording t3d_model_draw() loads the
    // textures (sprite_load) now, at load time, not in the first frame that
    // draws the model; the block becomes the model's, freed with it
    lantern = t3d_model_load(LANTERN_PATH);
    rspq_block_begin();
    t3d_model_draw(lantern);
    lantern->userBlock = rspq_block_end();
    return true;
}

void example_model_draw(void) {
    if (!lantern) return;
    // Last in the pass: a model leaves Tiny3D's draw flags and the RDP mode
    // as its last material set them (the next pass sets them again)
    t3d_matrix_push(lantern_matrix);
    rspq_block_run(lantern->userBlock);
    t3d_matrix_pop(1);
}

static void free_model(void *model)   { t3d_model_free(model); }     // its block and textures with it
static void free_matrix(void *matrix) { free_uncached(matrix); }

void example_model_free(void) {
    // Frames still queued replay the block and read the matrix
    if (lantern) engine_call_after_rdp(free_model, lantern);
    if (lantern_matrix) engine_call_after_rdp(free_matrix, lantern_matrix);
    lantern = NULL;
    lantern_matrix = NULL;
}

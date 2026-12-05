// The example's models from Blender (docs/MODELS.md, docs/ASSET_PIPELINE.md),
// which the build turned into rom:/models/*.t3dm: a lantern drawn with a
// matrix of its own and again as a scene object, and a water pane in a stone
// frame, a scene object with a translucent, scrolling part. This is all a game
// writes for its models.

#include "example.h"
#include "model/model.h"
#include "render/floor.h"

#define LANTERN_YAW   0.5f              // radians: turned to show two sides
#define WATER_FLOW_S  6.0f              // the pane's water, texels per second
#define WATER_FLOW_T  -3.0f

static Model      lantern, pane;        // empty until loaded, and after a failed load: draw nothing
static T3DMat4FP *lantern_matrix;       // never changes: a matrix of its own, no ring slot

void example_models_load(Scene *scene) {
    // The files, their textures and their draws recorded into blocks (on_init,
    // after model_start()); a missing file is logged and leaves its model empty
    model_load(&lantern, EXAMPLE_LANTERN_PATH);
    model_load(&pane, EXAMPLE_PANE_PATH);
    model_set_scroll(&pane, model_material_find(&pane, "pane_water"), WATER_FLOW_S, WATER_FLOW_T);

    // The lantern on the floor between the pillar and the cube, at scale 1:
    // the file's units are world units (MODEL_SCALE, 64 per Blender unit)
    lantern_matrix = model_matrix_alloc();
    if (lantern_matrix) {
        model_matrix_srt(lantern_matrix, &(vec3_t){1.0f, 1.0f, 1.0f}, &(vec3_t){0.0f, LANTERN_YAW, 0.0f},
                         &(vec3_t){0.0f, FLOOR_Y, 0.0f});
    }
    // Scene objects: the pass draws their opaque parts (model_draw_objects), the
    // engine the pane's water after every opaque object (SCENE_OBJ_TRANSLUCENT)
    scene_add_object(scene, &SCENE_OBJECT(
        .position = {150.0f, FLOOR_Y, -90.0f}, .rotation = {0.0f, -0.8f, 0.0f}, .scale = {0.8f, 0.8f, 0.8f},
        MODEL_OBJECT(&lantern)));
    scene_add_object(scene, &SCENE_OBJECT(
        .position = {70.0f, FLOOR_Y, 80.0f}, .flags = SCENE_OBJ_TRANSLUCENT, MODEL_OBJECT(&pane)));
}

void example_models_draw(void) {
    // In the pass; its RDP mode and draw flags are the pass's again after it, so
    // more Tiny3D drawing may follow (it sets the colours it reads: MODELS.md, 4)
    model_draw(&lantern, lantern_matrix);
}

void example_models_free(void) {
    // After the frames still queued, which draw the models with the matrix
    model_free(&lantern);
    model_free(&pane);
    model_matrix_free(lantern_matrix);
    lantern_matrix = NULL;
}

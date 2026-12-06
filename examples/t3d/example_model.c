// The example's models from Blender (docs/MODELS.md, docs/ASSET_PIPELINE.md),
// which the build turned into rom:/models/*.t3dm: a lantern drawn with a
// matrix of its own and again as a scene object, a water pane in a stone
// frame, a scene object with a translucent, scrolling part, and a row of
// lanterns and a pane behind them from one instance table (docs/MODELS.md,
// "Instances"); the lantern's shadow proxy, a runtime mesh the CPU path
// projects as its shadow (docs/MODELS.md, "Shadows of models"). This is all a
// game writes for its models.

#include "example.h"
#include "model/model.h"
#include "model/model_instances.h"
#include "model/model_shadow.h"
#include "render/floor.h"
#include "render/mesh_load.h"

#define LANTERN_YAW   0.5f              // radians: turned to show two sides
#define WATER_FLOW_S  6.0f              // the pane's water, texels per second
#define WATER_FLOW_T  -3.0f

// The row behind the scene: lanterns, every other one turning, and a pane at its end
#define ROW_LANTERNS  6
#define ROW_X0        -230.0f           // the first lantern's x, then every ROW_STEP
#define ROW_STEP      80.0f
#define ROW_Z         -230.0f
#define ROW_SCALE     0.6f
#define ROW_TURN      0.7f              // the turning ones: radians per radian of the cube's spin

static Model          lantern, pane;    // empty until loaded, and after a failed load: draw nothing
static T3DMat4FP     *lantern_matrix;   // never changes: a matrix of its own, no ring slot
static mat4_t         lantern_world;    // the same placement as floats: what the shadow pass reads
static Mesh           lantern_proxy;    // the lantern's shape in 42 triangles: projected as its shadow
static ModelInstances row;              // the row: culled, ordered by model, drawn in one call
static int            row_lantern[ROW_LANTERNS];  // their indices in the table

void example_models_load(Scene *scene) {
    // The files, their textures and their draws recorded into blocks (on_init,
    // after model_start()); a missing file is logged and leaves its model empty
    model_load(&lantern, EXAMPLE_LANTERN_PATH);
    model_load(&pane, EXAMPLE_PANE_PATH);
    model_set_scroll(&pane, model_material_find(&pane, "pane_water"), WATER_FLOW_S, WATER_FLOW_T);
    // The lantern's shadow proxy: a runtime mesh in the model's units (exported
    // with --scale 64, MODEL_SCALE); a missing file leaves it empty, no shadow
    mesh_load(&lantern_proxy, EXAMPLE_PROXY_PATH, NULL, NULL);

    // The lantern on the floor between the pillar and the cube, at scale 1:
    // the file's units are world units (MODEL_SCALE, 64 per Blender unit)
    const vec3_t one = {1.0f, 1.0f, 1.0f}, turn = {0.0f, LANTERN_YAW, 0.0f}, at = {0.0f, FLOOR_Y, 0.0f};
    lantern_matrix = model_matrix_alloc();
    if (lantern_matrix) model_matrix_srt(lantern_matrix, &one, &turn, &at);
    mat4_from_srt(&lantern_world, &one, turn.x, turn.y, turn.z, &at);
    // Scene objects: the pass draws their opaque parts (model_draw_objects), the
    // engine the pane's water after every opaque object (SCENE_OBJ_TRANSLUCENT).
    // The lantern's mesh is its shadow proxy: never drawn, cast by the scene's
    // shadow pass (SCENE_OBJ_CASTS_SHADOW)
    scene_add_object(scene, &SCENE_OBJECT(
        .position = {150.0f, FLOOR_Y, -90.0f}, .rotation = {0.0f, -0.8f, 0.0f}, .scale = {0.8f, 0.8f, 0.8f},
        .flags = SCENE_OBJ_CASTS_SHADOW, .mesh = &lantern_proxy, MODEL_OBJECT(&lantern)));
    scene_add_object(scene, &SCENE_OBJECT(
        .position = {70.0f, FLOOR_Y, 80.0f}, .flags = SCENE_OBJ_TRANSLUCENT, MODEL_OBJECT(&pane)));

    // The row: one instance table, the two models its kinds. The lanterns
    // that never move are static (a matrix of the table's own, written once),
    // the others turn (example_models_update()); the pane is static too
    model_instances_init(&row, &MODEL_INSTANCES_DEF(.capacity = ROW_LANTERNS + 1, .kinds = 2));
    const int lamp = model_instances_add_model(&row, &lantern);
    const int glass = model_instances_add_model(&row, &pane);
    const vec3_t small = {ROW_SCALE, ROW_SCALE, ROW_SCALE};
    for (int i = 0; i < ROW_LANTERNS; i++) {
        row_lantern[i] = model_instances_add(&row, &MODEL_INSTANCE(
            .kind = lamp, .position = {ROW_X0 + ROW_STEP * i, FLOOR_Y, ROW_Z}, .scale = small,
            .flags = (i & 1) ? 0 : MODEL_INSTANCE_STATIC));
    }
    model_instances_add(&row, &MODEL_INSTANCE(
        .kind = glass, .position = {ROW_X0 + ROW_STEP * ROW_LANTERNS, FLOOR_Y, ROW_Z}, .scale = small,
        .flags = MODEL_INSTANCE_STATIC));
}

void example_models_update(float spin) {
    // The turning lanterns: their matrices built here, in update code; the
    // draw only copies each into the frame's ring
    for (int i = 1; i < ROW_LANTERNS; i += 2) {
        model_instances_set(&row, row_lantern[i], &(vec3_t){ROW_X0 + ROW_STEP * i, FLOOR_Y, ROW_Z},
                            &(vec3_t){0.0f, spin * ROW_TURN + (float)i, 0.0f},
                            &(vec3_t){ROW_SCALE, ROW_SCALE, ROW_SCALE});
    }
}

void example_models_draw(void) {
    // In the pass; its RDP mode and draw flags are the pass's again after it, so
    // more Tiny3D drawing may follow (it sets the colours it reads: MODELS.md, 4)
    model_draw(&lantern, lantern_matrix);
    // The row's opaque parts: the lanterns in view in one draw, the pane's frame in another
    model_instances_draw(&row, scene_view_camera());
}

void example_models_shadow(const Camera *cam, const LightConfig *light) {
    // In the scene's shadow pass: the lantern's proxy flattened along the sun
    // with the lantern's own placement, whatever the scene's shadow mode
    ShadowCaster c;
    if (model_shadow_caster(&c, &lantern, MODEL_SHADOW_WHOLE, &lantern_proxy, &lantern_world))
        shadow_draw_projected(cam, light, &c);
}

void example_models_draw_translucent(void) {
    // After every opaque surface (on_post_draw): the row's translucent parts,
    // the pane's water, in a pass of their own; none in view, no pass
    if (row.stats.translucent && model_pass_begin(scene_view_camera(), scene_view_light())) {
        model_instances_draw_translucent(&row, scene_view_camera());
        model_pass_end();
    }
}

void example_models_free(void) {
    // The table before the models it draws (its static matrices after the
    // frames that read them)
    model_instances_free(&row);
    // After the frames still queued, which draw the models with the matrix
    model_free(&lantern);
    model_free(&pane);
    model_matrix_free(lantern_matrix);
    lantern_matrix = NULL;
    mesh_cleanup(&lantern_proxy);
}

const Model  *example_lantern(void) { return &lantern; }
const Mesh   *example_lantern_proxy(void) { return &lantern_proxy; }
const mat4_t *example_lantern_world(void) { return &lantern_world; }

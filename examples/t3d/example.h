#ifndef EXAMPLE_H
#define EXAMPLE_H

// What main.c and the scene share: the game's actions and options, its one
// scene, and the debug builds' self-check (example_check.c)

#include "scene/scene.h"
#include "input/action.h"
#include "engine/engine_options.h"
#include "model/model.h"
#include "render/shadow_ground.h"
#include "collision/heightfield.h"

enum { ACT_MENU = ACTION_GAME_FIRST };

// The Start menu's options: each id is a row of the table in main.c
enum { OPT_FRAME_RATE, OPT_VIEW, OPT_SHADOWS, OPT_SHADOW_STYLE, OPT_COUNT };
extern const EngineOptionIds example_engine_options;
// OPT_VIEW's choices: where the camera looks (example_world.c)
enum { VIEW_OVERVIEW, VIEW_SHADOWS, VIEW_GATE, VIEW_COUNT };
// OPT_SHADOW_STYLE's choices: the shadow pass hard (shadow_begin()'s grey),
// blended, blended once per pixel, the same with soft blobs, and since SH2
// soft with every caster faded in by its distance to the camera
// (example_world.c)
enum { SHADOW_STYLE_HARD, SHADOW_STYLE_BLEND, SHADOW_STYLE_ONCE, SHADOW_STYLE_SOFT, SHADOW_STYLE_FADED,
       SHADOW_STYLE_COUNT };

Scene *example_scene_get(void);

#define EXAMPLE_LANTERN_PATH "rom:/models/lantern.t3dm"
#define EXAMPLE_PANE_PATH    "rom:/models/pane.t3dm"
#define EXAMPLE_GATE_PATH    "rom:/models/gate.t3dm"
#define EXAMPLE_PROXY_PATH   "rom:/meshes/lantern_proxy.mesh"   // the lantern's shadow proxy

// The models from Blender (example_model.c): loaded in on_init after
// model_start(), with the scene objects and the instance table (a row of
// lanterns and a pane) that draw them, and the lantern's shadow proxy; the
// row's turning lanterns moved in on_update; the lantern and the row's opaque
// parts drawn in the Tiny3D pass, the lantern's projected shadow in the shadow
// pass, the row's translucent parts in on_post_draw; all freed in on_cleanup
void example_models_load(Scene *scene);
void example_models_update(float spin);
void example_models_draw(void);
void example_models_shadow(const Camera *cam, const LightConfig *light);
void example_models_draw_translucent(void);
void example_models_free(void);
// What example_check.c measures: the lantern, its proxy and its float matrix
const Model  *example_lantern(void);
const Mesh   *example_lantern_proxy(void);
const mat4_t *example_lantern_world(void);

// Shadows and colliders (example_world.c): a ramp (a height field in the
// scene's collision world, drawn by the CPU path) with a lantern standing on
// its slope, the gate whose hidden col_ parts are the collision world's boxes
// and a ball rolling between its posts, the shadow pass on the ground under
// each caster, and the camera of each view
void example_world_load(Scene *scene);
void example_world_update(Scene *scene, float dt);
void example_world_draw(void);                  // in the Tiny3D pass: the gate
void example_world_ground(void);                // after the floor: the ramp
void example_world_shadows(Scene *scene);       // after the ramp: the shadow pass
void example_world_free(Scene *scene);
void example_view(Scene *scene, int view);      // VIEW_*: the camera
void example_shadow_style(int style);           // SHADOW_STYLE_*: the shadow pass's, from the next frame
const ShadowBlend *example_shadow_blend(int style);   // a style's blend (NULL: hard)
// What example_check.c reads
typedef struct {
    const HeightField *ramp;
    const Mesh *ramp_mesh, *lantern_box;        // the ramp drawn by the CPU path; the slope lantern's box proxy
    const ShadowGroundConfig *ground;
    const Model *gate;
    const mat4_t *gate_world;
    int gate_colliders, gate_hidden;
    int ramp_lantern;                           // its object index
    int ball;                                   // its object index
    float ball_x_min, ball_x_max;               // how far the ball got either way (world x)
    int contacts;                               // the posts it met
    int lantern_shadow_tris;                    // debug builds: the lantern's projected shadow, last frame
    uint16_t gate_layer;
} ExampleWorld;
const ExampleWorld *example_world(void);

// Debug builds: a T3D_EXAMPLE row every 10 s; make TOUR=1 adds the model
// checks (ten loads and frees, a missing file, the fog and point-light
// bridges), the shadows and colliders, a Reset Soak and a run with the RDP
// validator on, then a T3D_EXAMPLE,END row. example_check_draw() draws the
// checks' model in the scene's pass, example_check_shadows() measures the
// shadows after the scene's shadow pass (nothing in other builds)
void example_check_frame(float dt);
void example_check_draw(void);
void example_check_shadows(void);

#endif

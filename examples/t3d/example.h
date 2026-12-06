#ifndef EXAMPLE_H
#define EXAMPLE_H

// What main.c and the scene share: the game's actions and options, its one
// scene, and the debug builds' self-check (example_check.c)

#include "scene/scene.h"
#include "input/action.h"
#include "engine/engine_options.h"
#include "model/model.h"

enum { ACT_MENU = ACTION_GAME_FIRST };

// The Start menu's one option: each id is a row of the table in main.c
enum { OPT_FRAME_RATE, OPT_COUNT };
extern const EngineOptionIds example_engine_options;

Scene *example_scene_get(void);

#define EXAMPLE_LANTERN_PATH "rom:/models/lantern.t3dm"
#define EXAMPLE_PANE_PATH    "rom:/models/pane.t3dm"

// The models from Blender (example_model.c): loaded in on_init after
// model_start(), with the scene objects and the instance table (a row of
// lanterns and a pane) that draw them; the row's turning lanterns moved in
// on_update; the lantern and the row's opaque parts drawn in the Tiny3D pass,
// the row's translucent parts in on_post_draw; all freed in on_cleanup
void example_models_load(Scene *scene);
void example_models_update(float spin);
void example_models_draw(void);
void example_models_draw_translucent(void);
void example_models_free(void);

// Debug builds: a T3D_EXAMPLE row every 10 s; make TOUR=1 adds the model
// checks (ten loads and frees, a missing file, the fog and point-light
// bridges), a Reset Soak and a run with the RDP validator on, then a
// T3D_EXAMPLE,END row. example_check_draw() draws the checks' model in the
// scene's pass (nothing in other builds)
void example_check_frame(float dt);
void example_check_draw(void);

#endif

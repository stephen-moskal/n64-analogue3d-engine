#ifndef EXAMPLE_H
#define EXAMPLE_H

// What main.c and the scene share: the game's actions and options, its one
// scene, and the debug builds' self-check (example_check.c)

#include "scene/scene.h"
#include "input/action.h"
#include "engine/engine_options.h"

enum { ACT_MENU = ACTION_GAME_FIRST };

// The Start menu's one option: each id is a row of the table in main.c
enum { OPT_FRAME_RATE, OPT_COUNT };
extern const EngineOptionIds example_engine_options;

Scene *example_scene_get(void);

// The lantern, a model from Blender (example_model.c): loaded in on_init after
// model_start(), drawn last in the Tiny3D pass, freed in on_cleanup. By hand
// until stage T4's model API
bool example_model_load(void);
void example_model_draw(void);
void example_model_free(void);

// Debug builds: a T3D_EXAMPLE row every 10 s; make TOUR=1 adds a Reset Soak
// and a run with the RDP validator on, then a T3D_EXAMPLE,END row
void example_check_frame(float dt);

#endif

#ifndef MINIMAL_H
#define MINIMAL_H

// What main.c and the scene share: the game's actions, its options and its
// one scene

#include "scene/scene.h"
#include "input/action.h"
#include "engine/engine_options.h"

// The game's actions: ids from ACTION_GAME_FIRST (the engine's own are below)
enum { ACT_SPIN = ACTION_GAME_FIRST, ACT_MENU };

// The Start menu's options: each id is a row of the table in main.c
enum { OPT_FRAME_RATE, OPT_RUMBLE, OPT_COUNT };

// Which of those rows are the engine's own settings (engine_options_apply)
extern const EngineOptionIds minimal_engine_options;

Scene *minimal_scene_get(void);

#endif

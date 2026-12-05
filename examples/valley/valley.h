#ifndef VALLEY_H
#define VALLEY_H

#include "scene/scene.h"
#include "input/action.h"
#include "engine/engine_options.h"

// Build-time defaults of the Start menu's options (the make line, game.mk):
// a measuring ROM is built with the values it measures
#ifndef VALLEY_AA
#define VALLEY_AA 0
#endif
#ifndef VALLEY_DITHER
#define VALLEY_DITHER 1
#endif
#ifndef VALLEY_CULL
#define VALLEY_CULL 1
#endif
#ifndef VALLEY_LOD
#define VALLEY_LOD 1
#endif
// 1: the model of blocks (valley.glb) in place of the art pass
#ifndef VALLEY_BLOCKS
#define VALLEY_BLOCKS 0
#endif
// 1: the scenery lit by the time of day's sun; 0: its baked dusk light as authored
#ifndef VALLEY_LIT
#define VALLEY_LIT VALLEY_BLOCKS
#endif
// 1: the ROM measures the tour's ten views first (VALLEY rows), then goes on as usual
#ifndef VALLEY_MEASURE
#define VALLEY_MEASURE 0
#endif

enum { ACT_MENU = ACTION_GAME_FIRST };

// The Start menu's options: each id is a row of the table in main.c
enum {
    OPT_TIME, OPT_LIGHT, OPT_AA, OPT_DITHER, OPT_CULL, OPT_LOD, OPT_DEBUG_TEXT, OPT_FRAME_RATE,
    OPT_COUNT
};
extern const EngineOptionIds valley_engine_options;

Scene *valley_scene_get(void);

#endif

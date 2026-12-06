#ifndef VALLEY_SCENE_H
#define VALLEY_SCENE_H

/*
 * The shrine valley (ROADMAP_v2 Phase 4, docs/SHOWCASE2.md): a large
 * environment drawn by Tiny3D, the engine's second render path, with the
 * relic of the first showcase turning on the shrine's pedestal by the CPU
 * path, in one frame. The scene the demo boots into: Debug > Scene = Valley
 * switches back to it, Start opens the game's Start menu, and it can be
 * walked through (stick, C buttons, Z to run, A to fly).
 *
 * It exists in builds with Tiny3D only (ENGINE_T3D: the demo's default):
 * without it (make T3D=0) the file compiles to nothing, the Scene item does
 * not offer it and the game boots into the Showcase.
 *
 * make VALLEY=1 boots into it and measures its views first (thirteen since
 * E2: VALLEY rows, the frame's three clocks per view, and a picture of each),
 * then the game switches through its scenes and back three times
 * (VALLEY_SWITCH rows with the heap at every stop, main.c): the unattended
 * test of a Tiny3D scene among CPU-path scenes.
 */

#include <stdbool.h>
#include "../scene/scene.h"

#if ENGINE_T3D
Scene *valley_scene_get(void);

// make VALLEY=1: the next init measures the views; true once they are
// measured (main.c then switches through the game's scenes, VALLEY_SWITCH rows)
void   valley_scene_boot_tour(void);
bool   valley_scene_tour_done(void);
// Whether every start of the valley showed the Start menu rows it shares with
// the Legacy scene enabled (valley_rows.h; VALLEY_ROWS rows in debug builds):
// the switch soak's end row reports it
bool   valley_scene_rows_ok(void);
#endif

#endif

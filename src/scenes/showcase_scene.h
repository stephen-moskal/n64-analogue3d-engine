#ifndef SHOWCASE_SCENE_H
#define SHOWCASE_SCENE_H

/*
 * Showcase (ROADMAP_v2 Phase 3 S15, docs/SHOWCASE.md): a small shrine
 * courtyard built from the Blender meshes, the relic cube turning over its
 * pedestal in the middle, under four times of day. Entered from Start >
 * Debug > Scene = Showcase; Start leaves it (main.c returns to the demo once
 * showcase_scene_finished()).
 *
 * Its auto tour (Z, or at boot in make SHOWCASE=1) holds each of its named
 * views, measures it and prints one SHOW row per view, then sends a picture
 * of it to the PC (SummerCart64 only): the scene is its own benchmark.
 */

#include <stdbool.h>
#include "../scene/scene.h"

Scene *showcase_scene_get(void);
bool   showcase_scene_finished(void);     // Start was pressed: back to the demo

// The next init starts the tour once, after the boot settle (make SHOWCASE=1)
void   showcase_scene_boot_tour(void);

#endif

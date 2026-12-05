// The valley grey-box (docs/SHOWCASE2.md, stage E1): the engine without audio
// and one scene (valley_scene.c) that draws the shrine valley as one Tiny3D
// model from each of the tour's views and logs the frame's three clocks.
// `make GAME=examples/valley` builds valley-debug.z64; its game.mk switches
// Tiny3D on. A measuring tool, not a game: no menu, no controls.

#include <libdragon.h>
#include "engine/engine.h"
#include "valley.h"

static SceneManager scenes;

int main(void) {
    engine_init_ex(&ENGINE_CONFIG(.title = "Valley grey-box", .audio = false));
    scene_manager_init(&scenes);
    scene_manager_switch(&scenes, valley_scene_get(), TRANSITION_CUT, 0);
    engine_run(&(EngineApp){ .scenes = &scenes });
    return 0;
}

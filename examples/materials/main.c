// The materials example (docs/MATERIALS.md): every material class Tiny3D draws,
// one object each in a gallery (gallery.c), with the frame's three clocks on
// screen. Its game.mk switches Tiny3D on: `make GAME=examples/materials` builds
// materials-debug.z64; `make GAME=examples/materials TOUR=1` the unattended
// tour that pictures and measures each class (tour.c): the developer's
// telemetry for choosing materials.
//
// No Start menu: the controls are the gallery's own. Debug builds keep the
// engine's Debug tab (the RDP validator, Reset Soak) for the tour and the
// overlay (D-Up / D-Down).

#include <libdragon.h>
#include "engine/engine.h"
#include "debug/engine_debug.h"
#include "debug/debug_menu.h"
#include "debug/testbed.h"
#include "materials.h"

static SceneManager scenes;
#if ENGINE_DEBUG
static Menu menu;
#endif

static void app_frame(float dt) {
    materials_tour_frame(dt);       // make TOUR=1 only
}

int main(void) {
    engine_init_ex(&ENGINE_CONFIG(.title = "Tiny3D materials", .audio = false));
    const Menu *tools = NULL;
#if ENGINE_DEBUG
    menu_init(&menu, "Materials");
    debug_menu_init(&menu, menu_add_tab(&menu, "Debug"));
    testbed_init(&scenes, &menu);
    tools = &menu;
#endif
    scene_manager_init(&scenes);
    scene_manager_switch(&scenes, gallery_scene_get(), TRANSITION_CUT, 0);
    engine_run(&(EngineApp){ .scenes = &scenes, .menu = tools, .on_frame = app_frame });
    return 0;
}

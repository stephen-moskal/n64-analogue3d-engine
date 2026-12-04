// The minimal example's one scene (docs/GETTING_STARTED.md): the engine's
// floor, a pyramid lit by the sun that A stops and starts, a row of pillars
// behind it, their shadows, a line of text, and the Start menu. The engine
// draws the objects and their shadows: the scene has no drawing loop.

#include "minimal.h"
#include "engine/util.h"
#include "render/floor.h"
#include "render/mesh_defs.h"
#include "ui/menu_driver.h"
#include "ui/text.h"

#define SPIN_SPEED 1.5f                 // radians per second
#define PILLARS    4                    // in a row behind the pyramid
#define PILLAR_GAP 150.0f               // between two pillars

static const ActionBinding bindings[] = {
    BIND(ACT_SPIN, BTN_A),
    BIND(ACT_MENU, BTN_START),
};
static ActionContext controls;
static bool spinning;
static int  pyramid;                    // its index in scene->objects

static void minimal_init(Scene *scene) {
    mesh_defs_init();                   // the built-in shapes: pillar, platform, pyramid, sphere
    pyramid = scene_add_object(scene, &SCENE_OBJECT(
        .position = {0.0f, FLOOR_Y + 80.0f, 0.0f}, .scale = {60.0f, 80.0f, 60.0f},
        .mesh = mesh_defs_get_pyramid(), .flags = SCENE_OBJ_CASTS_SHADOW));
    for (int i = 0; i < PILLARS; i++) {
        float x = (i - (PILLARS - 1) * 0.5f) * PILLAR_GAP;
        scene_add_object(scene, &SCENE_OBJECT(
            .position = {x, FLOOR_Y + 100.0f, -200.0f}, .scale = {25.0f, 100.0f, 25.0f},
            .mesh = mesh_defs_get_pillar(), .flags = SCENE_OBJ_CASTS_SHADOW));
    }
    scene->lighting.shadow.mode = SHADOW_PROJECTED;   // the meshes' silhouettes, cast by the sun
    floor_shadow_decal(&scene->lighting);             // lying on the floor
    spinning = true;

    action_context_init(&controls, "Minimal", 0, CTX_CONSUME, bindings, ARRAY_LEN(bindings));
    action_push_context(0, &controls);  // player 1's buttons while the scene runs
    menu_driver_begin(NULL, 0);         // the Start menu: every option applies here
}

static void minimal_update(Scene *scene, float dt) {
    bool menu_open = menu_driver_update(ACT_MENU, true);
    engine_options_apply(&minimal_engine_options);   // frame rate and rumble, when they change
    if (menu_open) return;              // the menu has the buttons

    if (action_pressed(0, ACT_SPIN)) spinning = !spinning;
    if (spinning) scene->objects[pyramid].rotation.y += SPIN_SPEED * dt;
}

static void minimal_draw(Scene *scene) {
    floor_draw(scene_view_camera(), scene_view_light());   // the scene's objects draw after this
    scene_draw_shadows(scene);                             // on the floor, under the objects
}

static void minimal_post_draw(Scene *scene) {
    (void)scene;
    TextBoxConfig line = { .x = 16, .y = 24, .font_id = FONT_UI_MONO, .color = RGBA32(0xFF, 0xFF, 0xFF, 0xFF) };
    text_draw(&line, spinning ? "A: stop   Start: menu" : "A: spin   Start: menu");
    menu_driver_draw();                 // last: the open menu covers the rest
}

static void minimal_cleanup(Scene *scene) {
    (void)scene;
    menu_driver_end();                  // an open menu closes as Cancel
    action_pop_context(0, &controls);
    mesh_defs_cleanup();
}

static Scene minimal_scene = {
    .name         = "Minimal",
    .bg_color     = {0x30, 0x40, 0x60, 0xFF},
    .on_init      = minimal_init,
    .on_update    = minimal_update,
    .on_draw      = minimal_draw,
    .on_post_draw = minimal_post_draw,
    .on_cleanup   = minimal_cleanup,
};

Scene *minimal_scene_get(void) { return &minimal_scene; }

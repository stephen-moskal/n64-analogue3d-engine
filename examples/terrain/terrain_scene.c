// The terrain example's one scene (docs/TERRAIN.md): the height field
// rom:/terrain/hills.hf in the scene's collision world, drawn as meshes made
// from its samples (terrain_mesh.c); the posts and boxes it carries drawn as
// pillars and slabs; a walker (a pyramid) the stick moves with the engine's
// walker; a ball, a physics body, that A drops above the walker (and the
// self-check onto the slope) and that rolls into the bowl; an orbiting camera
// whose collision keeps it out of the hills. The Start menu's Field Grid
// draws the field around the walker (heightfield_debug.h).

#include <stdio.h>
#include "terrain.h"
#include "engine/util.h"
#include "render/mesh_defs.h"
#include "debug/heightfield_debug.h"
#include "ui/menu_driver.h"
#include "ui/settings.h"
#include "ui/text.h"

#define TERRAIN_PATH  "rom:/terrain/hills.hf"
#define MAX_TILES     16                // 16 x 16 cells, TERRAIN_TILE_CELLS square each
#define WALK_SPEED    288.0f            // world units a second: 4.5 Blender units
#define ORBIT_SPEED   1.5f              // radians a second
#define EYE_ABOVE     48.0f             // the camera looks at this far above the walker's feet
#define BALL_RADIUS   20.0f
#define BALL_DROP     160.0f            // dropped this far above the ground
#define BALL_HIDDEN_Y (-10000.0f)       // where the ball waits before its first drop
#define ARRIVED       8.0f              // terrain_walk_to(): this close is there

static const vec3_t walker_start = {-192.0f, 0.0f, 128.0f};     // Blender (-3, -2): the bowl

// The walker: the engine's person-sized default, also kept off the ball
// (its collider is on the default layer, the field on the environment's)
static const WalkerDef walker_def = WALKER_DEF(.radius = 20.0f, .height = 100.0f,
                                               .mask = COLLISION_LAYER_ENV | COLLISION_LAYER_DEFAULT);
// A ball that rolls: little friction, a little bounce
static const PhysicsBodyDef ball_def = PHYSICS_BODY_DEF(.restitution = 0.5f, .friction = 0.04f, .damping = 0.01f,
                                                        .radius = BALL_RADIUS);

static const ActionBinding bindings[] = {
    BIND_AXIS(ACT_MOVE_X, AXIS_STICK_X, 1),
    BIND_AXIS(ACT_MOVE_Z, AXIS_STICK_Y, 1),
    BIND(ACT_ORBIT, BTN_C_RIGHT), BIND_NEG(ACT_ORBIT, BTN_C_LEFT),
    BIND(ACT_DROP, BTN_A),
    BIND(ACT_MENU, BTN_START),
};
static ActionContext controls;

static HeightField  field;
static int          field_collider = -1;
static Mesh         tiles[MAX_TILES];
static int          tile_count;
static vec3_t       feet;
static WalkerResult last_move;
static int          walker_obj, ball_obj, ball_body = -1;
static bool         walking_to, show_grid;     // (not "grid": tools/hot_data.py knows the floor's by that name)
static int          grid_lines_drawn;
static vec3_t       walk_target;

static void place_solids(Scene *scene) {
    // The field's posts as pillars (2 tall, radius 1) and boxes as slabs (4 x 0.5 x 2)
    for (int k = 0; k < field.post_count; k++) {
        const HeightFieldPost *p = &field.posts[k];
        scene_add_object(scene, &SCENE_OBJECT(
            .mesh = mesh_defs_get_pillar(), .position = {p->x, (p->y0 + p->y1) * 0.5f, p->z},
            .scale = {p->radius, (p->y1 - p->y0) * 0.5f, p->radius}));
    }
    for (int k = 0; k < field.box_count; k++) {
        const ColliderAABB *b = &field.boxes[k];
        scene_add_object(scene, &SCENE_OBJECT(
            .mesh = mesh_defs_get_platform(),
            .position = {(b->min.x + b->max.x) * 0.5f, (b->min.y + b->max.y) * 0.5f, (b->min.z + b->max.z) * 0.5f},
            .scale = {(b->max.x - b->min.x) * 0.25f, (b->max.y - b->min.y) * 2.0f, (b->max.z - b->min.z) * 0.5f}));
    }
}

static void terrain_init(Scene *scene) {
    mesh_defs_init();                   // the pillar, the slab, the pyramid and the sphere
    // The field and its collider: rays (the ball's ground, the camera) and the walker meet it
    heightfield_load(&field, TERRAIN_PATH);
    field_collider = collision_add_heightfield(&scene->collision, &field, COLLISION_LAYER_ENV,
                                               COLLISION_LAYER_ALL, NULL);
    tile_count = terrain_mesh_build(&field, tiles, MAX_TILES, walker_def.max_slope);
    for (int i = 0; i < tile_count; i++) scene_add_object(scene, &SCENE_OBJECT(.mesh = &tiles[i]));
    place_solids(scene);

    // The walker, standing on the ground at its start
    WalkerGround g = {.y = 0.0f};
    walker_ground(&walker_def, &scene->collision, walker_start.x, walker_start.z, HEIGHTFIELD_FAR, &g);
    feet = (vec3_t){walker_start.x, g.y, walker_start.z};
    last_move = (WalkerResult){.position = feet, .grounded = true, .ground_y = g.y, .obstacle = -1};
    walker_obj = scene_add_object(scene, &SCENE_OBJECT(
        .mesh = mesh_defs_get_pyramid(), .scale = {walker_def.radius, walker_def.height * 0.5f, walker_def.radius}));

    // The ball waits out of sight; its collider (default layer) keeps the walker off it
    ball_obj = scene_add_object(scene, &SCENE_OBJECT(
        .mesh = mesh_defs_get_sphere(), .position = {0.0f, BALL_HIDDEN_Y, 0.0f},
        .scale = {BALL_RADIUS, BALL_RADIUS, BALL_RADIUS}, .visible = false));
    scene_object_set_collider(scene, ball_obj, collision_add_sphere(&scene->collision, scene->objects[ball_obj].position,
        BALL_RADIUS, COLLISION_LAYER_DEFAULT, COLLISION_LAYER_DEFAULT, NULL));
    ball_body = -1;

    // An orbiting camera, kept out of the hills by the field's collider
    Camera *cam = &scene->camera;
    cam->distance = 520.0f;
    cam->elevation = 0.55f;
    cam->azimuth = 0.6f;
    cam->near_plane = 16.0f;
    cam->far_plane = 4000.0f;
    camera_set_collision(cam, &scene->collision, COLLISION_LAYER_ENV);
    walking_to = false;

    action_context_init(&controls, "Terrain", 0, CTX_CONSUME, bindings, ARRAY_LEN(bindings));
    action_push_context(0, &controls);
    menu_driver_begin(NULL, 0);
}

void terrain_drop_ball(float x, float z) {
    Scene *scene = terrain_scene_get();
    WalkerGround g = {.y = 0.0f};
    walker_ground(&walker_def, &scene->collision, x, z, HEIGHTFIELD_FAR, &g);
    const vec3_t at = {x, g.y + BALL_DROP, z};
    PhysicsBody *b = physics_body_get(&scene->physics, ball_body);
    if (!b) {
        ball_body = physics_body_add(&scene->physics, &ball_def, at);
        scene_object_set_body(scene, ball_obj, ball_body);
        b = physics_body_get(&scene->physics, ball_body);
    }
    if (!b) return;                     // the physics world is full
    b->position = at;
    b->velocity = VEC3_ZERO;
    scene->objects[ball_obj].position = at;
    scene->objects[ball_obj].visible = true;
}

void terrain_walk_to(const vec3_t *target) {
    walking_to = target != NULL;
    if (target) walk_target = *target;
}

void terrain_show_grid(bool on) { show_grid = on; }

void terrain_view(TerrainView *out) {
    Scene *scene = terrain_scene_get();
    *out = (TerrainView){.field = &field, .world = &scene->collision, .feet = feet, .last = last_move,
                         .ball = physics_body_get(&scene->physics, ball_body), .ball_radius = BALL_RADIUS,
                         .grid_lines = grid_lines_drawn};
}

// One step of the walker: toward the self-check's target, or as the stick says
// (forward is away from the camera)
static void walk(Scene *scene, float dt, bool stick) {
    float dx = 0.0f, dz = 0.0f;
    const float reach = WALK_SPEED * dt;
    if (walking_to) {
        const float tx = walk_target.x - feet.x, tz = walk_target.z - feet.z, d = sqrtf(tx * tx + tz * tz);
        if (d > ARRIVED) {
            const float k = (d < reach ? d : reach) / d;
            dx = tx * k;
            dz = tz * k;
        }
    } else if (stick) {
        const Camera *cam = &scene->camera;
        float fx = cam->view_dir.x, fz = cam->view_dir.z;
        const float fl = sqrtf(fx * fx + fz * fz);
        if (fl > 0.0f) {
            fx /= fl;
            fz /= fl;
        }
        const float ax = action_value(0, ACT_MOVE_X), az = action_value(0, ACT_MOVE_Z);
        dx = (fx * az - fz * ax) * reach;               // right of forward is (-fz, fx)
        dz = (fz * az + fx * ax) * reach;
    }
    walker_move(&walker_def, &scene->collision, feet, dx, dz, &last_move);
    feet = last_move.position;
}

static void terrain_update(Scene *scene, float dt) {
    const bool menu_open = menu_driver_update(ACT_MENU, true);
    engine_options_apply(&terrain_engine_options);
    if (settings_take(OPT_GRID)) show_grid = settings_bool(OPT_GRID);
    if (!menu_open) {
        if (action_pressed(0, ACT_DROP)) terrain_drop_ball(feet.x, feet.z);
        camera_orbit(&scene->camera, action_value(0, ACT_ORBIT) * ORBIT_SPEED * dt, 0.0f);
    }
    walk(scene, dt, !menu_open);
    SceneObject *w = &scene->objects[walker_obj];
    w->position = (vec3_t){feet.x, feet.y + walker_def.height * 0.5f, feet.z};
    scene->camera.target = (vec3_t){feet.x, feet.y + EYE_ABOVE, feet.z};
    scene->camera.dirty = true;
}

static void terrain_post_draw(Scene *scene) {
    grid_lines_drawn = 0;
    if (show_grid) {
        grid_lines_drawn = heightfield_debug_draw(&field, scene_view_camera(), feet.x, feet.z,
                                            &HEIGHTFIELD_DEBUG_OPTS(.max_slope = walker_def.max_slope));
    }
    char line[80];
    TextBoxConfig box = {.x = 12, .y = 20, .font_id = FONT_UI_MONO, .color = RGBA32(0xFF, 0xFF, 0xFF, 0xFF)};
    text_draw(&box, "Stick walk  C orbit  A ball  Start menu");
    heightfield_debug_describe(&field, feet.x, feet.z, line, sizeof(line));
    box.y += 12;
    text_draw(&box, line);
    const uint8_t h = last_move.hits;
    snprintf(line, sizeof(line), "walker%s%s%s%s%s", h & WALKER_HIT_SLOPE ? " slope" : "",
             h & WALKER_HIT_EDGE ? " edge" : "", h & WALKER_HIT_OBSTACLE ? " obstacle" : "",
             h & WALKER_SLID ? " slid" : "", h & WALKER_BLOCKED ? " blocked" : "");
    box.y += 12;
    text_draw(&box, line);
    const PhysicsBody *b = physics_body_get(&scene->physics, ball_body);
    if (b) {
        snprintf(line, sizeof(line), "ball %s %.0f/s", b->grounded ? "grounded" : "in the air",
                 (double)physics_body_speed(b));
        box.y += 12;
        text_draw(&box, line);
    }
    menu_driver_draw();                 // last: the open menu covers the rest
}

static void terrain_cleanup(Scene *scene) {
    menu_driver_end();                  // an open menu closes as Cancel
    action_pop_context(0, &controls);
    // The collider before the field it points at; the meshes, then the shapes
    collision_remove(&scene->collision, field_collider);
    field_collider = -1;
    heightfield_free(&field);
    for (int i = 0; i < tile_count; i++) mesh_cleanup(&tiles[i]);
    tile_count = 0;
    mesh_defs_cleanup();
    ball_body = -1;
}

static Scene terrain_scene = {
    .name         = "Terrain",
    .bg_color     = {0x58, 0x88, 0xC0, 0xFF},
    .on_init      = terrain_init,
    .on_update    = terrain_update,
    .on_post_draw = terrain_post_draw,
    .on_cleanup   = terrain_cleanup,
};

Scene *terrain_scene_get(void) { return &terrain_scene; }

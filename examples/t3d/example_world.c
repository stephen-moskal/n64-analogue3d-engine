// Shadows and colliders of models (docs/MODELS.md, "Shadows of models" and
// "Colliders from a model's parts"; docs/LIGHTING.md, "Shadows on other
// ground"): a ramp, a height field the scene's collision world holds and the
// CPU path draws, with a lantern standing on its slope whose blob lies in the
// slope; the gate, whose two col_ parts are never drawn but are the collision
// world's boxes on its posts, and a ball rolling between them; the shadow
// pass, which finds the ground under every caster in the collision world.

#include "example.h"
#include "engine/util.h"
#include "model/model_shadow.h"
#include "model/model_collider.h"
#include "render/floor.h"
#include "render/mesh_defs.h"
#include "debug/stats.h"
#include "debug/profiler.h"

// The ramp: a grid of RAMP_COLS x RAMP_ROWS heights RAMP_STEP apart, rising
// RAMP_RISE a cell toward -x up to a plateau RAMP_TOP_CELLS cells wide: a
// slope of RAMP_RISE / RAMP_STEP (0.5, about 27 degrees), its face to the sun
#define RAMP_COLS       9
#define RAMP_ROWS       7
#define RAMP_STEP       24.0f
#define RAMP_RISE       12
#define RAMP_TOP_CELLS  2
#define RAMP_X0         -330.0f         // its corner: x from -330 to -138
#define RAMP_Z0         -60.0f          // z from -60 to 84
// The lantern on its slope, a little into it (the slope lifts the plinth's downhill edge)
#define SLOPE_LANTERN_X     -205.0f
#define SLOPE_LANTERN_Z     12.0f
#define SLOPE_LANTERN_SCALE 0.6f
#define SLOPE_LANTERN_SINK  4.0f

// The gate, facing the camera, and the ball between its posts
#define GATE_X          260.0f
#define GATE_Z          20.0f
#define GATE_LAYER      (1 << 4)        // its colliders: not COLLISION_LAYER_ENV, so not the shadows' ground
#define GATE_COLLIDERS  2
#define BALL_RADIUS     10.0f
#define BALL_SPEED      90.0f           // world units per second
// The scene's ShadowConfig.blob_radius: a blob is this times its caster's
// bound over SHADOW_BLOB_REFERENCE_BOUND (80), clamped to 0.5..2 times this.
// The engine's 80 suits the demo's world; the example's casters are smaller
// (a ball of radius 10: 0.5 x 36 = 18, a lantern at 0.8: 26)
#define BLOB_RADIUS     36.0f

static int16_t        ramp_heights[RAMP_COLS * RAMP_ROWS];
static HeightField    ramp;             // over ramp_heights: no allocation of its own
static int            ramp_collider;    // its handle in the scene's world
static Mesh           ramp_mesh;        // its surface and its front, drawn by the CPU path
static Mesh           lantern_box;      // the slope lantern's shadow proxy: the lantern's box
static Model          gate;
static T3DMat4FP     *gate_matrix;
static mat4_t         gate_world;
static int            gate_handles[GATE_COLLIDERS];
static float          ball_speed;
static ShadowGroundConfig ground;       // the shadows' ground: the scene's collision world
static ExampleWorld   world;

// The Start menu's Shadow Style (main.c): the pass hard, as shadow_begin()
// draws it, or blended by one of these (render/shadow_ground.h, "Blended
// shadows"): the ground darkened by Shadow Dark's strength; once per pixel
// (the pass writes Z, so the lantern proxy's overlapping pieces darken once);
// the same with the blobs soft (in Blob mode); and soft with every caster
// faded in by its distance to the camera (SH2, "Fade by distance": full up to
// FADE_START, none past FADE_END; the shadows' view has its casters about
// 380 units away, in the band)
#define FADE_START 250.0f
#define FADE_END   500.0f
static const ShadowBlend style_blend[SHADOW_STYLE_COUNT] = {
    [SHADOW_STYLE_BLEND] = SHADOW_BLEND(),
    [SHADOW_STYLE_ONCE]  = SHADOW_BLEND(.once = true),
    [SHADOW_STYLE_SOFT]  = SHADOW_BLEND(.once = true, .soft = true),
    [SHADOW_STYLE_FADED] = SHADOW_BLEND_FADED(FADE_START, FADE_END, .once = true, .soft = true),
};

const ShadowBlend *example_shadow_blend(int style) {
    return style > SHADOW_STYLE_HARD && style < SHADOW_STYLE_COUNT ? &style_blend[style] : NULL;
}

// The casters of shadow_ground_casters() take the style's blend from the
// ground's config, and the pass stays blended for the lantern's own
// projection after them
void example_shadow_style(int style) {
    ground.blend = example_shadow_blend(style);
}

static const mat4_t IDENTITY = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};

// One height a sample: the plateau, then the slope down to the floor
static int16_t ramp_height(int i) {
    const int down = RAMP_COLS - 1 - i;         // cells from the low edge
    const int top = RAMP_COLS - 1 - RAMP_TOP_CELLS;
    return (int16_t)((down < top ? down : top) * RAMP_RISE);
}

// A wall from the floor up to the ramp's edge, a group (a plane) of its own:
// edge[k] = {x, z, height above the floor}, left to right seen from outside,
// so that its quads run counter-clockwise from there
static void ramp_wall(int material, const float edge[][3], int count, vec3_t n) {
    int first = -1;
    for (int k = 0; k < count; k++) {
        const int lo = mesh_add_vertex(&ramp_mesh, (MeshVertex){.position = {edge[k][0], FLOOR_Y, edge[k][1]},
                                                                .normal = {n.x, n.y, n.z}});
        mesh_add_vertex(&ramp_mesh, (MeshVertex){.position = {edge[k][0], FLOOR_Y + edge[k][2], edge[k][1]},
                                                 .normal = {n.x, n.y, n.z}});
        if (first < 0) first = lo;
    }
    mesh_begin_group(&ramp_mesh, material);
    for (int k = 0; k + 1 < count; k++) {
        const uint16_t lo = (uint16_t)(first + 2 * k), hi = (uint16_t)(lo + 1);
        if (edge[k + 1][2] > 0.0f) mesh_add_triangle(&ramp_mesh, lo, (uint16_t)(lo + 2), (uint16_t)(hi + 2));
        if (edge[k][2] > 0.0f) mesh_add_triangle(&ramp_mesh, lo, (uint16_t)(hi + 2), hi);
    }
    mesh_end_group(&ramp_mesh);
}

// One plane of the ramp's surface over [x0, x1] x the field's z, its heights
// above the floor h0 at x0 and h1 at x1, a flat group (lit once) with the
// field's normal there: two triangles, counter-clockwise seen from above
static void ramp_plane(int material, float x0, float x1, float h0, float h1) {
    const float z0 = RAMP_Z0, z1 = RAMP_Z0 + (float)(RAMP_ROWS - 1) * RAMP_STEP;
    HeightFieldSample s = {.normal = {0.0f, 1.0f, 0.0f}};
    heightfield_sample(&ramp, 0.5f * (x0 + x1), 0.5f * (z0 + z1), &s);
    const float corner[4][3] = {{x0, h0, z0}, {x0, h0, z1}, {x1, h1, z1}, {x1, h1, z0}};
    int first = -1;
    for (int k = 0; k < 4; k++) {
        const int v = mesh_add_vertex(&ramp_mesh, (MeshVertex){
            .position = {corner[k][0], FLOOR_Y + corner[k][1], corner[k][2]}, .normal = {s.normal.x, s.normal.y, s.normal.z}});
        if (first < 0) first = v;
    }
    mesh_begin_group(&ramp_mesh, material);
    mesh_add_triangle(&ramp_mesh, (uint16_t)first, (uint16_t)(first + 1), (uint16_t)(first + 2));
    mesh_add_triangle(&ramp_mesh, (uint16_t)first, (uint16_t)(first + 2), (uint16_t)(first + 3));
    mesh_end_group(&ramp_mesh);
}

// The field's surface is two planes, the plateau and the slope (its heights
// change in a straight line between the samples, and the break lies on a
// row of them): drawn as those, 4 triangles, not as the grid's 96. With its
// walls down to the floor (front, back, the plateau's end): 24 vertices, a
// geometry block of about 1.2 KB, inside the mesh colour window (mesh.h; the
// grid with its walls needed over 4 KB)
static void ramp_build(void) {
    for (int j = 0; j < RAMP_ROWS; j++)
        for (int i = 0; i < RAMP_COLS; i++) ramp_heights[j * RAMP_COLS + i] = ramp_height(i);
    heightfield_init(&ramp, &HEIGHTFIELD_DEF(.samples = ramp_heights, .cols = RAMP_COLS, .rows = RAMP_ROWS,
                                             .origin_x = RAMP_X0, .origin_z = RAMP_Z0, .spacing = RAMP_STEP,
                                             .height_base = FLOOR_Y));
    mesh_init(&ramp_mesh);
    const int grass = mesh_add_material(&ramp_mesh, MATERIAL_FLAT(112, 150, 84));
    const int earth = mesh_add_material(&ramp_mesh, MATERIAL_FLAT(132, 104, 78));
    const float x_break = RAMP_X0 + (float)RAMP_TOP_CELLS * RAMP_STEP;
    const float x_end = RAMP_X0 + (float)(RAMP_COLS - 1) * RAMP_STEP;
    const float top = (float)ramp_height(0);
    ramp_plane(grass, RAMP_X0, x_break, top, top);      // the plateau
    ramp_plane(grass, x_break, x_end, top, 0.0f);       // the slope
    // The walls: the front (+z) and the back (-z) along x, the plateau's end (-x) along z
    const float z_front = RAMP_Z0 + (RAMP_ROWS - 1) * RAMP_STEP;
    const float front[3][3] = {{RAMP_X0, z_front, top}, {x_break, z_front, top}, {x_end, z_front, 0.0f}};
    const float back[3][3] = {{x_end, RAMP_Z0, 0.0f}, {x_break, RAMP_Z0, top}, {RAMP_X0, RAMP_Z0, top}};
    const float end[2][3] = {{RAMP_X0, RAMP_Z0, top}, {RAMP_X0, z_front, top}};
    ramp_wall(earth, front, 3, (vec3_t){0.0f, 0.0f, 1.0f});
    ramp_wall(earth, back, 3, (vec3_t){0.0f, 0.0f, -1.0f});
    ramp_wall(earth, end, 2, (vec3_t){-1.0f, 0.0f, 0.0f});
    mesh_finalize(&ramp_mesh);
}

void example_world_load(Scene *scene) {
    world = (ExampleWorld){.ramp = &ramp, .ramp_mesh = &ramp_mesh, .lantern_box = &lantern_box, .ground = &ground,
                           .gate = &gate, .gate_world = &gate_world,
                           .gate_layer = GATE_LAYER, .ramp_lantern = -1, .ball = -1};
    // The ramp: in the scene's world, where shadows find it as ground (and a
    // walker or a physics body would stand on it)
    ramp_build();
    ramp_collider = collision_add_heightfield(&scene->collision, &ramp, COLLISION_LAYER_ENV, COLLISION_LAYER_ALL, NULL);
    ground = SHADOW_GROUND_CONFIG(.find = shadow_ground_world, .ctx = &scene->collision);
    scene->lighting.shadow.blob_radius = BLOB_RADIUS;

    // A lantern on the slope, a scene object whose shadow proxy is the box
    // around the lantern (no asset): a blob in the slope, or in the projected
    // mode the box flattened onto the level of the ground under it
    const Model *lantern = example_lantern();
    model_shadow_box(&lantern_box, lantern, MODEL_SHADOW_WHOLE);
    float y = FLOOR_Y;
    heightfield_height(&ramp, SLOPE_LANTERN_X, SLOPE_LANTERN_Z, &y);
    world.ramp_lantern = scene_add_object(scene, &SCENE_OBJECT(
        .position = {SLOPE_LANTERN_X, y - SLOPE_LANTERN_SINK, SLOPE_LANTERN_Z}, .rotation = {0.0f, 0.3f, 0.0f},
        .scale = {SLOPE_LANTERN_SCALE, SLOPE_LANTERN_SCALE, SLOPE_LANTERN_SCALE},
        .flags = SCENE_OBJ_CASTS_SHADOW, .mesh = &lantern_box, MODEL_OBJECT(lantern)));

    // The gate: its col_ parts hidden (the posts' boxes, never drawn) and made
    // the collision world's boxes, on a layer of their own
    model_load(&gate, EXAMPLE_GATE_PATH);
    world.gate_hidden = model_hide_parts(&gate, "col_");
    const vec3_t one = {1.0f, 1.0f, 1.0f}, still = {0.0f, 0.0f, 0.0f}, at = {GATE_X, FLOOR_Y, GATE_Z};
    gate_matrix = model_matrix_alloc();
    if (gate_matrix) model_matrix_srt(gate_matrix, &one, &still, &at);
    mat4_from_srt(&gate_world, &one, still.x, still.y, still.z, &at);
    world.gate_colliders = model_colliders_add(&scene->collision, &gate, &gate_world,
                                               &MODEL_COLLIDER_DEF(.prefix = "col_", .layer = GATE_LAYER),
                                               gate_handles, GATE_COLLIDERS);

    // The ball: a CPU-path sphere with a sphere collider the scene moves with it
    world.ball = scene_add_object(scene, &SCENE_OBJECT(
        .position = {GATE_X, FLOOR_Y + BALL_RADIUS, GATE_Z}, .scale = {BALL_RADIUS, BALL_RADIUS, BALL_RADIUS},
        .flags = SCENE_OBJ_CASTS_SHADOW, .mesh = mesh_defs_get_sphere()));
    scene_object_set_collider(scene, world.ball, collision_add_sphere(&scene->collision,
        scene->objects[world.ball].position, BALL_RADIUS, COLLISION_LAYER_DEFAULT, GATE_LAYER, NULL));
    ball_speed = BALL_SPEED;
    world.ball_x_min = world.ball_x_max = GATE_X;
    world.contacts = 0;
}

// The ball rolls along x; where it overlaps a post's box it is put back out
// and turns round (a query against the gate's layer only)
void example_world_update(Scene *scene, float dt) {
    SceneObject *ball = scene_get_object(scene, world.ball);
    if (!ball) return;
    ball->position.x += ball_speed * dt;
    ball->rotation.z -= ball_speed * dt / BALL_RADIUS;          // rolling
    int hit[GATE_COLLIDERS];
    if (collision_overlap_sphere(&scene->collision, ball->position, BALL_RADIUS, GATE_LAYER, hit, GATE_COLLIDERS)) {
        const Collider *post = &scene->collision.colliders[hit[0]];
        const ColliderAABB *b = &post->shape.aabb;
        ball->position.x = ball_speed > 0.0f ? b->min.x - BALL_RADIUS : b->max.x + BALL_RADIUS;
        ball_speed = -ball_speed;
        world.contacts++;
    }
    if (ball->position.x < world.ball_x_min) world.ball_x_min = ball->position.x;
    if (ball->position.x > world.ball_x_max) world.ball_x_max = ball->position.x;
}

void example_world_draw(void) {
    model_draw(&gate, gate_matrix);
}

void example_world_ground(void) {
    // Before the shadows, which are depth-tested against it
    mesh_draw(&ramp_mesh, &IDENTITY, scene_view_camera(), scene_view_light());
}

void example_world_shadows(Scene *scene) {
    const Camera *cam = scene_view_camera();
    const LightConfig *light = scene_view_light();
    if (light->shadow.mode == SHADOW_OFF) return;
    PROF_BEGIN(PROF_SHADOWS);                       // the Profile page's shadows_us, as the scene's own pass
    shadow_begin(cam, light);
    // Every scene object with SCENE_OBJ_CASTS_SHADOW on the ground under it:
    // the ramp where it is (a height field in the scene's world), else the floor
    shadow_ground_casters(scene, cam, light, &ground);
    // The lantern drawn with a matrix of its own: its proxy, projected
#if ENGINE_STATS
    const uint32_t before = g_stats_cur.tris_shadow;   // debug builds: what it drew (the tour's T3D_PROXY row)
#endif
    example_models_shadow(cam, light);
#if ENGINE_STATS
    world.lantern_shadow_tris = (int)(g_stats_cur.tris_shadow - before);
#endif
    shadow_end();
    PROF_END(PROF_SHADOWS);
}

void example_world_free(Scene *scene) {
    // The colliders would go with the next scene_init(); removed here all the same
    model_colliders_remove(&scene->collision, gate_handles, world.gate_colliders);   // the n it added
    model_free(&gate);
    model_matrix_free(gate_matrix);
    gate_matrix = NULL;
    mesh_cleanup(&ramp_mesh);
    mesh_cleanup(&lantern_box);
    collision_remove(&scene->collision, ramp_collider);   // before the field it points at
    heightfield_free(&ramp);            // a field over the example's array: nothing to free, left empty
}

// The views: the whole scene, the shadows (the ramp and the lanterns), the gate
void example_view(Scene *scene, int view) {
    camera_init(&scene->camera, &CAMERA_DEFAULT);
    if (view == VIEW_SHADOWS)
        camera_set_fixed(&scene->camera, (vec3_t){40.0f, 110.0f, -220.0f}, (vec3_t){-120.0f, -95.0f, -30.0f});
    else if (view == VIEW_GATE)
        camera_set_fixed(&scene->camera, (vec3_t){GATE_X - 40.0f, 10.0f, GATE_Z + 230.0f},
                         (vec3_t){GATE_X, -50.0f, GATE_Z});
}

const ExampleWorld *example_world(void) { return &world; }

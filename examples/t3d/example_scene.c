// The Tiny3D example's one scene (docs/RENDER_PATHS.md, docs/MODELS.md): a cube
// built in C and drawn by Tiny3D, spinning above the engine's floor beside a
// pillar the CPU path draws, models from Blender drawn by Tiny3D
// (example_model.c: a lantern with a matrix of its own, a second lantern and a
// water pane as scene objects, a row of lanterns and a pane from an instance
// table), their shadows and colliders (example_world.c: a ramp with a lantern
// on its slope, a gate whose hidden parts are the colliders a ball rolls
// between), and a line of text. Each frame draws the Tiny3D pass first
// (scene_draw() has drawn the sky and cleared Z before on_draw), then the CPU
// path: the floor and the ramp here, the shadows on them, the pillar and the
// ball (scene objects) after on_draw, then the pane's translucent water, then
// in on_post_draw the row's.

#include "example.h"
#include "engine/engine.h"
#include "engine/util.h"
#include "model/model.h"
#include "render/floor.h"
#include "render/mesh_defs.h"
#include "ui/menu_driver.h"
#include "ui/settings.h"
#include "ui/text.h"
#include "debug/profiler.h"

#define CUBE_HALF   32                  // the cube's half edge in vertex units (Tiny3D's are 16-bit integers)
#define CUBE_SIZE   40.0f               // ... and in world units: the model matrix scales one to the other
#define CUBE_FACES  6
#define CUBE_VERTS  (CUBE_FACES * 4)    // flat faces: four corners of their own each
#define SPIN_SPEED  1.2f                // radians per second

// Each face: its outward normal, two axes in its plane with right x up =
// normal, and its colour. Tiny3D's quads (a, b, c, d) are the triangles a-b-c
// and d-c-b: corners -r-u, +r-u, -r+u, +r+u are counter-clockwise from outside
static const struct { int8_t n[3], r[3], u[3]; uint32_t rgba; } faces[CUBE_FACES] = {
    {{ 1, 0, 0}, { 0, 0, -1}, {0, 1,  0}, 0xD84838FF},
    {{-1, 0, 0}, { 0, 0,  1}, {0, 1,  0}, 0x38B858FF},
    {{ 0, 0, 1}, { 1, 0,  0}, {0, 1,  0}, 0x4870D8FF},
    {{ 0, 0,-1}, {-1, 0,  0}, {0, 1,  0}, 0xE0C040FF},
    {{ 0, 1, 0}, { 1, 0,  0}, {0, 0, -1}, 0xE8E8E8FF},
    {{ 0,-1, 0}, { 1, 0,  0}, {0, 0,  1}, 0x9858C8FF},
};

static const ActionBinding bindings[] = { BIND(ACT_MENU, BTN_START) };
static ActionContext  controls;
static T3DVertPacked *cube_verts;       // uncached: the RSP reads them at every draw
static rspq_block_t  *cube_block;       // the cube's Tiny3D commands, recorded once
static float          spin;

// False when the heap is out: no cube, nothing recorded or drawn
static bool cube_build(void) {
    cube_verts = malloc_uncached(sizeof(T3DVertPacked) * CUBE_VERTS / 2);   // two vertices per entry
    if (!cube_verts) return false;
    for (int f = 0; f < CUBE_FACES; f++) {
        const T3DVec3 normal = {{faces[f].n[0], faces[f].n[1], faces[f].n[2]}};
        for (int c = 0; c < 4; c++) {
            const int v = f * 4 + c, sr = (c & 1) ? 1 : -1, su = (c & 2) ? 1 : -1;
            int16_t *pos = t3d_vertbuffer_get_pos(cube_verts, v);
            for (int k = 0; k < 3; k++)
                pos[k] = (int16_t)((faces[f].n[k] + sr * faces[f].r[k] + su * faces[f].u[k]) * CUBE_HALF);
            *t3d_vertbuffer_get_norm(cube_verts, v) = t3d_vert_pack_normal(&normal);
            *t3d_vertbuffer_get_color(cube_verts, v) = faces[f].rgba;
            int16_t *uv = t3d_vertbuffer_get_uv(cube_verts, v);
            uv[0] = uv[1] = 0;
        }
    }
    return true;
}

// The Start menu's view, shadow mode and shadow style. Taken when they
// change, and once at the end of on_init: a scene reset draws its first
// frame before an update
static void apply_options(Scene *scene, bool all) {
    if (settings_take(OPT_VIEW) || all) example_view(scene, settings_int(OPT_VIEW));
    if (settings_take(OPT_SHADOWS) || all) scene->lighting.shadow.mode = (uint8_t)settings_int(OPT_SHADOWS);
    if (settings_take(OPT_SHADOW_STYLE) || all) example_shadow_style(settings_int(OPT_SHADOW_STYLE));
}

static void example_init(Scene *scene) {
    mesh_defs_init();                   // the CPU path's built-in shapes
    scene_add_object(scene, &SCENE_OBJECT(
        .position = {-70.0f, FLOOR_Y + 60.0f, 0.0f}, .scale = {25.0f, 60.0f, 25.0f},
        .mesh = mesh_defs_get_pillar()));
    // Tiny3D starts here, outside a recorded frame; the cube's commands are
    // recorded once and replayed by every frame's draw
    if (model_start() && cube_build()) {
        rspq_block_begin();
        t3d_vert_load(cube_verts, 0, CUBE_VERTS);
        t3d_quad_draw_unindexed(0, CUBE_FACES);
        cube_block = rspq_block_end();
    }
    // The models from Blender (assets/models/*.glb, which the build turns into
    // rom:/models/*.t3dm) and the scene objects that draw them, then the
    // ground and the colliders their shadows and a ball meet
    example_models_load(scene);
    example_world_load(scene);
    spin = 0.0f;

    action_context_init(&controls, "Tiny3D", 0, CTX_CONSUME, bindings, ARRAY_LEN(bindings));
    action_push_context(0, &controls);
    menu_driver_begin(NULL, 0);
    apply_options(scene, true);
}

static void example_update(Scene *scene, float dt) {
    bool menu_open = menu_driver_update(ACT_MENU, true);
    engine_options_apply(&example_engine_options);
    apply_options(scene, false);
    if (!menu_open) spin += SPIN_SPEED * dt;
    example_models_update(spin);        // the row's turning lanterns
    if (!menu_open) example_world_update(scene, dt);   // the ball
}

static void example_draw(Scene *scene) {
    // Tiny3D first: the scene's camera and light (its sun, its point lights
    // and its fog bridged)
    if (model_pass_begin(scene_view_camera(), scene_view_light())) {
        // The cube's matrix changes every frame, so it comes from this frame's
        // slots: the RSP reads it when it runs the draw, frames later
        T3DMat4FP *m = cube_block ? model_frame_matrix() : NULL;
        if (m) {
            const float scale[3] = {CUBE_SIZE / CUBE_HALF, CUBE_SIZE / CUBE_HALF, CUBE_SIZE / CUBE_HALF};
            const float rot[3]   = {spin * 0.5f, spin, 0.0f};
            const float pos[3]   = {70.0f, FLOOR_Y + 120.0f, 0.0f};
            t3d_mat4fp_from_srt_euler(m, scale, rot, pos);
            t3d_matrix_push(m);
            rspq_block_run(cube_block);
            t3d_matrix_pop(1);
        }
        example_models_draw();          // the lantern, the row's opaque parts
        example_world_draw();           // the gate (its collider parts hidden)
        model_draw_objects(scene);      // the opaque parts of the scene's model objects
        example_check_draw();           // debug builds: the self-check's drawing
        model_pass_end();
    }
    // Then the CPU path: the floor and the ramp, the shadows on them (after
    // the ground they lie on, before the CPU path's objects), and after
    // on_draw the scene's objects (the pillar, the ball, then the pane's
    // water: translucent, after everything opaque)
    PROF_BEGIN(PROF_FLOOR);             // the Profile page's floor_us
    floor_draw(scene_view_camera(), scene_view_light());
    PROF_END(PROF_FLOOR);
    example_world_ground();             // the ramp
    example_world_shadows(scene);       // every caster on the ground under it
    example_check_shadows();            // debug builds: the shadows' costs
}

static void example_post_draw(Scene *scene) {
    (void)scene;
    example_models_draw_translucent();  // the row's water, after every opaque surface
    TextBoxConfig line = { .x = 16, .y = 24, .font_id = FONT_UI_MONO, .color = RGBA32(0xFF, 0xFF, 0xFF, 0xFF) };
    text_draw(&line, "Tiny3D cube + models, CPU pillar   Start: menu");
    menu_driver_draw();
}

static void free_block(void *block) { rspq_block_free(block); }
static void free_verts(void *verts) { free_uncached(verts); }

static void example_cleanup(Scene *scene) {
    menu_driver_end();
    action_pop_context(0, &controls);
    // Frames still queued run the block and read the vertices: both go back
    // to the heap once the RDP is past them, then the models and the
    // module's frame matrices
    if (cube_block) engine_call_after_rdp(free_block, cube_block);
    if (cube_verts) engine_call_after_rdp(free_verts, cube_verts);
    cube_block = NULL;
    cube_verts = NULL;
    example_world_free(scene);
    example_models_free();
    model_release();
    mesh_defs_cleanup();
}

static Scene example_scene = {
    .name         = "Tiny3D example",
    .bg_color     = {0x30, 0x40, 0x60, 0xFF},
    .on_init      = example_init,
    .on_update    = example_update,
    .on_draw      = example_draw,
    .on_post_draw = example_post_draw,
    .on_cleanup   = example_cleanup,
};

Scene *example_scene_get(void) { return &example_scene; }

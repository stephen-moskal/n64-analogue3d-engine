// The lighting example's scene (docs/LIGHTING.md, "Light probes"): a
// courtyard at dusk whose light is baked into its vertex colours in Blender
// (assets/blender/room.py, baked by tools/blender_bake_light.py), drawn by
// Tiny3D in an unlit pass, and two things that walk a loop through its lamp's
// pool, its roofed corner and its sunlit court:
//   - a figure drawn by Tiny3D and lit per object: its own sample of the light
//     probes baked with the courtyard (rom:/probes/room.lpb), smoothed as it
//     walks, set for its draw with model_light_set();
//   - an orb drawn by the CPU path (a scene object): the CPU path lights a
//     frame with one LightConfig, so on_update writes the orb's sample into
//     the scene's light (light_probe_to_light()).
// Light Probes = Off (or A) lights both with the scene's one plain light, a
// sun and an ambient as a game without probes would have; B draws the probes
// over the picture. C buttons turn and zoom the camera. Start: the menu.

#include "court.h"
#include "engine/engine.h"
#include "engine/util.h"
#include "debug/light_probe_view.h"
#include "render/mesh_defs.h"
#include "ui/menu_driver.h"
#include "ui/settings.h"
#include "ui/text.h"

#define UNIT           64.0f            // engine units per Blender unit (MODEL_SCALE)
#define SAMPLE_HEIGHT  (0.8f * UNIT)    // a figure's light is taken half way up it
#define ORB_RADIUS     20.0f
#define ORB_HEIGHT     (0.9f * UNIT)    // the orb floats at about a figure's waist
#define LOOP_SECONDS   24.0f            // one lap of the courtyard
#define ORB_LEAD       0.5f             // the orb walks half a lap ahead of the first figure
#define ORBIT_SPEED    1.2f             // radians a second
#define ZOOM_SPEED     500.0f           // units a second
#define HUD_X          10
#define HUD_Y          18
#define HUD_LINE       11

// The loop the movers walk, Blender's x and y: the lamp's pool, along the
// back wall, the roofed corner, down the left side, the open court, back
static const float path[][2] = {
    {3.0f, 3.9f}, {-1.0f, 4.3f}, {-4.4f, 4.4f}, {-4.3f, 0.0f}, {-2.6f, -3.6f}, {2.2f, -2.8f}, {4.4f, 0.4f},
};
#define PATH_POINTS ((int)ARRAY_LEN(path))
// Where court_scene_place() stands the figure, Blender's x and y; the orb a
// little to its right as the camera sees it
static const float place_at[PLACE_COUNT][2] = {{3.0f, 3.9f}, {-4.5f, 4.5f}, {2.0f, -2.6f}};
static const float orb_beside[2] = {0.75f, 0.45f};
const char *const court_place_names[PLACE_COUNT] = {"lamp", "corner", "open"};
// The orbit that shows each place (court_scene_frame): the lamp's pool from
// the front right, the roofed corner from the right under its roof (clear of
// the alcove's pillar), the open court from the front left, its sunlit side.
// Then the whole courtyard
typedef struct { float azimuth, elevation, distance; } Orbit;
static const Orbit place_view[PLACE_COUNT] = {{0.45f, 0.30f, 330.0f}, {1.57f, 0.18f, 330.0f}, {-0.90f, 0.30f, 330.0f}};
static const Orbit overview = {0.62f, 0.62f, 960.0f};
static const vec3_t overview_target = {-30.0f, 20.0f, -50.0f};
#define VIEW_HEIGHT (0.8f * UNIT)       // a place is looked at half way up the figure
const char *const court_mode_names[LIGHT_MODE_COUNT] = {"probes", "plain", "pass"};

typedef struct {
    vec3_t           pos;       // its feet (a figure) or its centre (the orb), world units
    float            phase;     // 0..1 along the loop
    LightProbeSmooth smooth;
    LightProbeSample light;
} Mover;

CourtState       court;
LightProbeSet    court_probes;
LightProbeSample court_figure_light, court_orb_light;

static const ActionBinding bindings[] = {
    BIND(ACT_MENU, BTN_START), BIND(ACT_PROBES, BTN_A), BIND(ACT_SHOW_PROBES, BTN_B),
    BIND(ACT_ORBIT_LEFT, BTN_C_LEFT), BIND(ACT_ORBIT_RIGHT, BTN_C_RIGHT),
    BIND(ACT_ZOOM_IN, BTN_C_UP), BIND(ACT_ZOOM_OUT, BTN_C_DOWN),
};
static ActionContext    controls;
static Model            room, figure;          // empty until loaded; a failed load draws nothing
static T3DMat4FP       *room_matrix;           // the identity: the room is in world units about the origin
static Mover            figures[COURT_FIGURES_MAX], orb;
static int              orb_object = -1;
static LightProbeSample plain;                 // the light without probes
static float            path_len[PATH_POINTS], path_total;

// A Blender point (x, y, height) in the engine's world (Y up)
static vec3_t world(float bx, float by, float height) {
    return (vec3_t){bx * UNIT, height, -by * UNIT};
}

static void path_measure(void) {
    path_total = 0.0f;
    for (int i = 0; i < PATH_POINTS; i++) {
        const float *a = path[i], *b = path[(i + 1) % PATH_POINTS];
        const float dx = b[0] - a[0], dy = b[1] - a[1];
        path_len[i] = sqrtf(dx * dx + dy * dy);
        path_total += path_len[i];
    }
}

// The point at `phase` (0..1) of the loop, Blender's x and y
static void path_at(float phase, float out[2]) {
    phase -= (float)(int)phase;
    float d = phase * path_total;
    for (int i = 0; i < PATH_POINTS; i++) {
        if (d <= path_len[i] || i == PATH_POINTS - 1) {
            const float t = path_len[i] > 0.0f ? d / path_len[i] : 0.0f;
            const float *a = path[i], *b = path[(i + 1) % PATH_POINTS];
            out[0] = a[0] + (b[0] - a[0]) * t;
            out[1] = a[1] + (b[1] - a[1]) * t;
            return;
        }
        d -= path_len[i];
    }
}

static void walk(Mover *m, float step, float height) {
    m->phase += step;
    if (m->phase >= 1.0f) m->phase -= 1.0f;
    float p[2];
    path_at(m->phase, p);
    m->pos = world(p[0], p[1], height);
}

// A mover's light this frame: its smoothed probe sample, or the plain light
static void take_light(Mover *m, float above, float dt) {
    if (court.mode != LIGHT_MODE_PROBES) {
        light_probe_smooth_reset(&m->smooth);       // the probes take over at once when they come back
        m->light = plain;
        return;
    }
    const vec3_t at = {m->pos.x, m->pos.y + above, m->pos.z};
    LightProbeSample s;
    light_probe_sample(&court_probes, &at, &s);
    light_probe_smooth(&m->smooth, &s, dt, LIGHT_PROBE_SMOOTH_SECONDS, &m->light);
}

void court_scene_place(int place) {
    if (place < 0 || place >= PLACE_COUNT) return;
    court.walking = false;
    const float *p = place_at[place];
    for (int i = 0; i < COURT_FIGURES_MAX; i++) figures[i].pos = world(p[0], p[1], 0.0f);
    orb.pos = world(p[0] + orb_beside[0], p[1] + orb_beside[1], ORB_HEIGHT);
}

static void court_init(Scene *scene) {
    mesh_defs_init();
    path_measure();
    // Tiny3D outside a frame, the models and the probes (on_init: update code).
    // A file that is missing leaves its model or set empty, logged
    model_start();
    model_load(&room, COURT_ROOM_PATH);
    model_load(&figure, COURT_FIGURE_PATH);
    room_matrix = model_matrix_alloc();
    light_probe_load(&court_probes, COURT_PROBES_PATH);

    CameraConfig cc = CAMERA_DEFAULT;
    cc.azimuth = overview.azimuth;
    cc.elevation = overview.elevation;
    cc.distance = overview.distance;
    cc.target = overview_target;
    cc.near_plane = 24.0f;
    cc.far_plane = 3000.0f;
    cc.distance_min = 300.0f;
    cc.distance_max = 1400.0f;
    camera_init(&scene->camera, &cc);

    // The light a game without probes would have: the bake's ambient (with
    // its sky) and its sun, the same everywhere (assets/blender/room_light.json)
    LightConfig L;
    lighting_init(&L);
    L.ambient[0] = 0.30f; L.ambient[1] = 0.33f; L.ambient[2] = 0.48f;
    const vec3_t sun = vec3_normalize(&(vec3_t){-0.6f, 0.6f, -0.45f});      // Blender's (-0.6, 0.45, 0.6)
    L.direction[0] = sun.x; L.direction[1] = sun.y; L.direction[2] = sun.z;
    L.sun_color[0] = 0.60f; L.sun_color[1] = 0.40f; L.sun_color[2] = 0.28f;
    light_probe_from_light(&L, &plain);
    scene->lighting.specular_intensity = 0.15f;      // a dull orb: the key's direction shows in its shading

    court.figures = 1;
    court.walking = true;
    for (int i = 0; i < COURT_FIGURES_MAX; i++) {
        figures[i] = (Mover){.phase = (float)i / COURT_FIGURES_MAX};
        light_probe_smooth_reset(&figures[i].smooth);
        walk(&figures[i], 0.0f, 0.0f);
    }
    orb = (Mover){.phase = ORB_LEAD};
    walk(&orb, 0.0f, ORB_HEIGHT);
    const float r = ORB_RADIUS;
    orb_object = scene_add_object(scene, &SCENE_OBJECT(.mesh = mesh_defs_get_sphere(), .position = orb.pos,
                                                        .scale = {r, r, r}));

    action_context_init(&controls, "Court", 0, CTX_CONSUME, bindings, ARRAY_LEN(bindings));
    action_push_context(0, &controls);
    menu_driver_begin(NULL, 0);
}

static void court_update(Scene *scene, float dt) {
    const bool menu_open = menu_driver_update(ACT_MENU, true);
    engine_options_apply(&court_engine_options);
    if (settings_take(OPT_PROBES)) court.mode = settings_bool(OPT_PROBES) ? LIGHT_MODE_PROBES : LIGHT_MODE_PLAIN;
    if (!menu_open) {
        if (action_pressed(0, ACT_PROBES)) settings_set_bool(OPT_PROBES, !settings_bool(OPT_PROBES));
        if (action_pressed(0, ACT_SHOW_PROBES)) court.show_probes = !court.show_probes;
        const float turn = (action_held(0, ACT_ORBIT_RIGHT) ? 1.0f : 0.0f) - (action_held(0, ACT_ORBIT_LEFT) ? 1.0f : 0.0f);
        const float zoom = (action_held(0, ACT_ZOOM_OUT) ? 1.0f : 0.0f) - (action_held(0, ACT_ZOOM_IN) ? 1.0f : 0.0f);
        if (turn != 0.0f) camera_orbit(&scene->camera, turn * ORBIT_SPEED * dt, 0.0f);
        if (zoom != 0.0f) camera_zoom(&scene->camera, zoom * ZOOM_SPEED * dt);
    }
    if (court.figures < 1) court.figures = 1;
    if (court.figures > COURT_FIGURES_MAX) court.figures = COURT_FIGURES_MAX;

    // The movers walk, then take the light of where they are: each figure its
    // own (Tiny3D draws each with its own light), the orb the scene's (the CPU
    // path lights the whole frame with one)
    const float step = (court.walking && !menu_open) ? dt / LOOP_SECONDS : 0.0f;
    uint32_t sample_ticks = 0;
    for (int i = 0; i < court.figures; i++) {
        if (court.walking) walk(&figures[i], step, 0.0f);
        const uint32_t t0 = TICKS_READ();
        take_light(&figures[i], SAMPLE_HEIGHT, dt);
        sample_ticks += (uint32_t)TICKS_DISTANCE(t0, TICKS_READ());
    }
    court.sample_us = (uint32_t)TICKS_TO_US(sample_ticks);
    if (court.walking) walk(&orb, step, ORB_HEIGHT);
    take_light(&orb, 0.0f, dt);
    light_probe_to_light(&orb.light, &scene->lighting);
    if (orb_object >= 0) scene->objects[orb_object].position = orb.pos;
    court_figure_light = figures[0].light;
    court_orb_light = orb.light;
}

// The figures, each with its own light. A loop over models, marked as the
// module's per-object code is (model_hot.h): it runs model_matrix_st(),
// model_light_set() and model_draw() once per figure
MODEL_HOT_LOOP static void draw_figures(int count, LightMode mode) {
    T3DMat4FP *m = model_frame_matrices(count);
    if (!m) return;
    const vec3_t one = {1.0f, 1.0f, 1.0f};
    for (int i = 0; i < count; i++) {
        model_matrix_st(&m[i], &one, &figures[i].pos);
        if (mode != LIGHT_MODE_PASS) model_light_set(&figures[i].light);
        model_draw(&figure, &m[i]);
    }
    if (mode != LIGHT_MODE_PASS) model_light_reset();
}

static void court_draw(Scene *scene) {
    (void)scene;
    // The courtyard as baked: a pass without light (the vertex colours as
    // authored) and without fog. Then the figures in the same pass, each lit
    // by its own sample; after on_draw the engine draws the orb (CPU path)
    if (!model_pass_begin_ex(scene_view_camera(), NULL, &MODEL_PASS_OPTS(.fog = false, .point_lights = false))) return;
    model_draw(&room, room_matrix);
    const uint32_t t0 = TICKS_READ();
    draw_figures(court.figures, court.mode);
    court.draw_us = (uint32_t)TICKS_TO_US(TICKS_DISTANCE(t0, TICKS_READ()));
    model_pass_end();
}

static void court_post_draw(Scene *scene) {
    (void)scene;
    if (court.show_probes) light_probe_view_draw(&court_probes, scene_view_camera(), 1);
    TextBoxConfig t = {.x = HUD_X, .y = HUD_Y, .font_id = FONT_UI_MONO, .color = RGBA32(0xFF, 0xFF, 0xFF, 0xFF)};
    text_draw_fmt(&t, "Light probes: %s (A)  show (B)", court.mode == LIGHT_MODE_PROBES ? "on" : "off");
    char line[72];
    light_probe_describe(&court_figure_light, line, sizeof(line));
    t.y += HUD_LINE;
    text_draw_fmt(&t, "figure %s", line);
    light_probe_describe(&court_orb_light, line, sizeof(line));
    t.y += HUD_LINE;
    text_draw_fmt(&t, "orb    %s", line);
    menu_driver_draw();
}

static void court_cleanup(Scene *scene) {
    (void)scene;
    menu_driver_end();
    action_pop_context(0, &controls);
    // Frames still queued draw the models with the matrix: the module defers
    // their memory until the RDP is past them. The probe set is read on the
    // CPU only (a sample is a copy): it goes back at once
    model_free(&room);
    model_free(&figure);
    model_matrix_free(room_matrix);
    room_matrix = NULL;
    model_release();
    light_probe_free(&court_probes);
    mesh_defs_cleanup();
    orb_object = -1;
}

static Scene court_scene = {
    .name         = "Courtyard",
    .bg_color     = {0x1C, 0x20, 0x34, 0xFF},
    .on_init      = court_init,
    .on_update    = court_update,
    .on_draw      = court_draw,
    .on_post_draw = court_post_draw,
    .on_cleanup   = court_cleanup,
};

Scene *court_scene_get(void) { return &court_scene; }

void court_scene_frame(int place) {
    Camera *cam = &court_scene.camera;
    const bool whole = place < 0 || place >= PLACE_COUNT;
    const Orbit *o = whole ? &overview : &place_view[place];
    if (whole) {
        cam->target = overview_target;
    } else {
        const float *p = place_at[place];           // between the figure and the orb
        cam->target = world(p[0] + 0.5f * orb_beside[0], p[1] + 0.5f * orb_beside[1], VIEW_HEIGHT);
    }
    cam->azimuth = o->azimuth;
    cam->elevation = o->elevation;
    cam->distance = o->distance;
    cam->dirty = true;
}

// The shrine valley (valley_scene.h, docs/SHOWCASE2.md): a scene of the demo
// that draws a large environment with Tiny3D and the relic with the CPU path.
// It is the worked example of docs/LARGE_SCENES.md, the guide to building a
// large scene on Tiny3D that holds 60 FPS: read that first; this file is the
// code it quotes.
//
// How it draws. The valley is one model (assets/models/valley_art.glb, built
// into rom:/models/valley_art.t3dm; made by assets/blender/valley_art.py)
// whose parts are its regions ("terrain_1l", "pines_0r", ...): a part is a
// Blender object and material, and a region is small enough that a view
// leaves whole regions out. Pines and lanterns come a second time, plainer,
// as "<name>_lod1". model_load() records a block per part and per material.
// Once, after the load, parts_build() makes the frame's table: every part
// with its bounding sphere, in material order, each twin paired with its
// fuller part by name. Per frame, on the CPU (valley_draw): a part with a
// plainer twin is drawn as the one its distance asks for, a part outside the
// view is skipped (camera_sphere_visible()), and what is left goes to
// model_draw_part_list() in one call, material by material, so that a
// texture is loaded once (docs/MODELS.md). The scenery carries its light in
// its vertex colours (a dusk baked in Blender), so the pass is unlit (a NULL
// light) unless Environ > Valley Light says otherwise, and never takes point
// lights or fog; one pass a frame.
//
// The relic turns above the shrine's pedestal: a mesh of the CPU path
// (rom:/meshes/relic_cube.mesh, the first showcase's), a scene object the
// engine draws after the Tiny3D pass into the same Z-buffer.
//
// The camera walks: the stick moves and turns, C-Left / C-Right sidestep,
// C-Up / C-Down look, Z runs, A changes between walking and flying (flying, L
// and R go down and up), B shows the views one after another until the
// controller is touched. Walking follows the ground (valley_ground.inc, written
// by valley_art.py: heights on a one-unit grid, the round things in the way and
// the walls too thin for the grid): walls and the steep upper slopes stop it,
// the stairs do not. The engine has no terrain collision yet: this is the
// scene's own, a pattern for a game, not an engine feature.
//
// make T3D=1 VALLEY=1 boots into the scene's measured tour (tour_update():
// VALLEY rows with the frame's three clocks per view, a picture of each),
// the pattern for measuring a large scene unattended (docs/LARGE_SCENES.md).
//
// The Start menu is the game's (game_menu.h). This scene applies: the system
// options, Settings > Debug Text, LOD and Reset Scene, Environ > Preset (the
// time of day: the sky and the relic's light; "Custom" is the valley's own
// dusk), Valley Light (Baked: the scenery as authored; Sun: lit by the time
// of day's sun), Anti-Alias and Dither (the Tiny3D pass's RDP mode).

#include <libdragon.h>
#include "valley_scene.h"

#if ENGINE_T3D

#include <math.h>
#include <stdio.h>
#include <string.h>
#include "game_menu.h"
#include "game_settings.h"
#include "../model/model.h"
#include "../render/atmosphere.h"
#include "../render/mesh_load.h"
#include "../render/mesh_textures.h"
#include "../render/postfx_grade.h"
#include "../input/action.h"
#include "../ui/text.h"
#include "../ui/menu_driver.h"
#include "../ui/ui_hud.h"
#include "../ui/ui_layer.h"
#include "../ui/ui_style.h"
#include "../debug/engine_debug.h"
#include "../debug/frametime.h"
#include "../debug/profiler.h"
#include "../debug/remote.h"
#include "../engine/engine.h"
#include "../engine/rsp_span.h"
#include "../engine/util.h"

#define MODEL_PATH   "rom:/models/valley_art.t3dm"
#define RELIC_PATH   "rom:/meshes/relic_cube.mesh"
#define UNIT         64.0f              // engine units per Blender unit (MODEL_SCALE)

// Where a plainer twin takes over, in Blender units from the camera
#define LOD_PINES    26.0f
#define LOD_LANTERNS 14.0f
#define LOD_SUFFIX   "_lod1"

// Measuring builds may switch the culling off (-DVALLEY_CULL=0): what the
// views cost uncut (docs/BENCHMARKS.md, "Phase 4 · E1")
#ifndef VALLEY_CULL
#define VALLEY_CULL 1
#endif

#define RELIC_SCALE  34.0f
static const float relic_at[3] = {0.0f, 73.0f, 8.45f};      // above the pedestal (Blender units)

// Walking and flying
#define EYE_HEIGHT   (1.7f * UNIT)
#define BODY_RADIUS  (0.35f * UNIT)
#define WALK_SPEED   (4.5f * UNIT)      // a second
#define RUN_FACTOR   2.4f
#define FLY_SPEED    (12.0f * UNIT)
#define TURN_SPEED   2.2f               // radians a second at full stick
#define LOOK_SPEED   1.2f
#define SLOPE_LIMIT  0.78f              // steeper than this stops a walker (the stairs are 0.5)
static const float walk_start[3] = {0.0f, -6.0f, 0.0f};     // the valley's mouth

// The boot tour (make T3D=1 VALLEY=1)
#define SETTLE_S     15.0f              // the console runs slower for its first seconds (D32)
#define VIEW_SETTLE  60                 // frames a view is shown before it is measured
#define VIEW_MEASURE 240                // frames measured
#define ROUND_HOLD_S 4.0f               // a view of the round (B)

#define HUD_REFRESH        10           // frames between HUD updates (~6 Hz)
#define HUD_RENDER_BUDGET  2            // text lines re-rendered per frame at most

#define MAX_PARTS 96

// The views in Blender's coordinates (x right, y up the valley, z up): where
// the camera stands and what it looks at
typedef struct { const char *name; float pos[3], at[3]; } View;
static const View views[] = {
    {"mouth",        { 0.0f, -7.0f,  2.4f}, { 0.0f, 34.0f,  5.0f}},
    {"gate",         { 0.0f,  5.5f,  1.8f}, { 0.0f, 30.0f,  3.5f}},
    {"lanterns",     { 1.2f, 14.5f,  1.3f}, {-2.9f, 18.0f,  1.2f}},
    {"stairs",       { 0.0f, 22.0f,  2.2f}, { 0.0f, 34.0f,  3.6f}},
    {"terrace_back", { 0.0f, 52.0f,  5.0f}, { 0.0f,  8.0f,  1.5f}},
    {"pines",        {-6.0f, 40.0f,  5.0f}, {-26.0f, 50.0f, 8.0f}},
    {"shrine_ahead", { 0.0f, 56.5f,  6.4f}, { 0.0f, 73.0f,  9.0f}},
    {"relic",        { 0.9f, 64.6f,  7.9f}, { 0.0f, 73.0f,  8.1f}},
    {"overlook",     { 9.0f, 92.0f, 15.0f}, {-1.0f, 34.0f,  1.0f}},
    {"ridges",       { 0.0f, 78.0f,  9.0f}, { 0.0f, 124.0f, 16.0f}},
    {"hillside",     { 8.6f, 47.5f,  4.7f}, {34.0f, 60.0f,  9.0f}},
};
#define VIEW_COUNT ((int)ARRAY_LEN(views))

// ------------------------------------------------------------------------
// Controls: actions of this scene (the Input overlay page names them)
// ------------------------------------------------------------------------

enum {
    VACT_MOVE = ACTION_GAME_FIRST, VACT_TURN,
    VACT_STRAFE, VACT_LOOK, VACT_RISE,
    VACT_RUN, VACT_MODE, VACT_VIEWS,
    VACT_PICTURE,
    VACT_MENU,
    VACT_END
};
#define VALLEY_ACTION_COUNT (VACT_END - ACTION_GAME_FIRST)
_Static_assert(VACT_END <= ACTION_MAX, "the valley's actions fit");

static const ActionBinding valley_bindings[] = {
    BIND_AXIS(VACT_MOVE, AXIS_STICK_Y, 1),
    BIND_AXIS(VACT_TURN, AXIS_STICK_X, 1),
    BIND(VACT_STRAFE, BTN_C_RIGHT), BIND_NEG(VACT_STRAFE, BTN_C_LEFT),
    BIND(VACT_LOOK,   BTN_C_UP),    BIND_NEG(VACT_LOOK,   BTN_C_DOWN),
    BIND(VACT_RISE,   BTN_R),       BIND_NEG(VACT_RISE,   BTN_L),
    BIND(VACT_RUN,     BTN_Z),
    BIND(VACT_MODE,    BTN_A),
    BIND(VACT_VIEWS,   BTN_B),
    BIND(VACT_PICTURE, BTN_D_LEFT),                 // debug ROMs on a SummerCart64: a picture to the PC
    BIND(VACT_MENU,    BTN_START),                  // the Start menu (game_menu.h)
};
static const char *const valley_action_names[VALLEY_ACTION_COUNT] = {
    [VACT_MOVE - ACTION_GAME_FIRST]    = "Move",
    [VACT_TURN - ACTION_GAME_FIRST]    = "Turn",
    [VACT_STRAFE - ACTION_GAME_FIRST]  = "Sidestep",
    [VACT_LOOK - ACTION_GAME_FIRST]    = "Look Up/Down",
    [VACT_RISE - ACTION_GAME_FIRST]    = "Fly Up/Down",
    [VACT_RUN - ACTION_GAME_FIRST]     = "Run",
    [VACT_MODE - ACTION_GAME_FIRST]    = "Walk/Fly",
    [VACT_VIEWS - ACTION_GAME_FIRST]   = "Views",
    [VACT_PICTURE - ACTION_GAME_FIRST] = "Picture",
    [VACT_MENU - ACTION_GAME_FIRST]    = "Menu",
};
static ActionContext valley_ctx;

// The Start menu here (ui/menu_driver.h): the options this scene applies; the
// rest is greyed out while it runs
static const SettingId valley_options[] = {
    GAME_MENU_SYSTEM_OPTIONS, SETTING_DEBUG_TEXT, SETTING_RESET_SCENE, SETTING_LOD,
    SETTING_ATMOSPHERE, SETTING_VALLEY_LIGHT, SETTING_MODEL_AA, SETTING_MODEL_DITHER,
};

// ------------------------------------------------------------------------
// State
// ------------------------------------------------------------------------

// A part of the model as the frame sees it; the table is ordered by material
typedef struct {
    vec3_t   centre;                    // of its box: with the radius, the sphere it is culled by
    vec3_t   level_at;                  // where its object's distance is measured: one point for all its parts
    float    radius;
    float    lod_distance;              // 0: no twin, always this one
    uint16_t part;                      // the model's part index
    uint16_t triangles;
    uint8_t  lod;                       // 1: the plainer twin
} Part;

typedef enum { MODE_WALK, MODE_FLY, MODE_ROUND, MODE_TOUR } Mode;

#include "valley_ground.inc"            // ground_height[][], ground_obstacle[], ground_box[]

static Model        valley;
static T3DMat4FP   *valley_matrix;      // the identity: the model's units are the world's
static Part         parts[MAX_PARTS];
static int          part_count;
static uint16_t     draw_list[MAX_PARTS];
static int          drawn_parts, drawn_triangles;   // the last frame's

static Mesh         relic;
static MeshTextures relic_tex;
static int          relic_object;
static float        relic_time;

static Mode         mode;
static vec3_t       eye;                // the walker's or flyer's eye, engine units
static float        yaw, pitch;         // yaw 0 looks up the valley
static bool         walker_placed;      // false: the next free frame starts at the mouth
static int          view, view_frames;
static float        view_time, elapsed, free_log;
static bool         measuring, boot_tour, tour_done;
static bool         opt_lod, opt_lit, opt_aa, opt_dither;

// HUD: two panels of cached text (docs/UI.md), as the Showcase's
static HudPanel hud_top, hud_bot;
static bool     hud_ready, hud_changed;
static int      hl_title, hl_view, hl_perf, hl_keys;
static float    hud_fps;
static uint32_t hud_fps_ticks;

void valley_scene_boot_tour(void) { boot_tour = true; }
bool valley_scene_tour_done(void) { return tour_done; }

// Blender (x, y, z) to the engine's (x, z, -y), in engine units
static vec3_t to_engine(const float p[3]) {
    return (vec3_t){p[0] * UNIT, p[2] * UNIT, -p[1] * UNIT};
}

static void show_view(Scene *scene, int i) {
    camera_set_fixed(&scene->camera, to_engine(views[i].pos), to_engine(views[i].at));
    view = i;
    view_frames = 0;
    view_time = 0.0f;
    measuring = false;
    hud_changed = true;
}

// ------------------------------------------------------------------------
// The model's parts
// ------------------------------------------------------------------------

static bool ends_with(const char *s, const char *suffix) {
    const size_t n = strlen(s), m = strlen(suffix);
    return n >= m && strcmp(s + n - m, suffix) == 0;
}

// The frame's table from the loaded model: every part with its sphere, in
// material order (model_draw_part_list() then sets each material once), and
// "<name>" paired with "<name>_lod1"
static void parts_build(void) {
    part_count = 0;
    for (int m = -1; m < valley.materials; m++) {
        for (int i = 0; i < valley.parts && part_count < MAX_PARTS; i++) {
            if (model_part_material(&valley, i) != m) continue;
            ModelBox box;
            model_part_bounds(&valley, i, &box);
            Part *p = &parts[part_count++];
            const float dx = (box.max[0] - box.min[0]) * 0.5f, dy = (box.max[1] - box.min[1]) * 0.5f,
                        dz = (box.max[2] - box.min[2]) * 0.5f;
            p->centre = (vec3_t){box.min[0] + dx, box.min[1] + dy, box.min[2] + dz};
            p->radius = sqrtf(dx * dx + dy * dy + dz * dz);
            p->level_at = p->centre;
            p->lod_distance = 0.0f;
            p->part = (uint16_t)i;
            p->triangles = (uint16_t)model_part_triangles(&valley, i);
            p->lod = ends_with(model_part_name(&valley, i), LOD_SUFFIX);
        }
    }
    if (part_count < valley.parts)
        debugf("valley: %d of the model's %d parts fit the table (MAX_PARTS)\n", part_count, valley.parts);
    // An object with twins changes level as a whole: each of its parts (one
    // per material, at both levels: the importer gives them all the object's
    // name) goes by one point, the centre of the object's first fuller part,
    // and one distance. Measured from each part's own centre, the materials
    // of one pine would change at different distances, and between the two
    // one of them would be drawn twice or not at all
    for (int i = 0; i < part_count; i++) {
        const char *name = model_part_name(&valley, parts[i].part);
        const size_t base = strlen(name) - (parts[i].lod ? strlen(LOD_SUFFIX) : 0);
        int first = -1;
        bool twin = false;
        for (int j = 0; j < part_count; j++) {
            const char *other = model_part_name(&valley, parts[j].part);
            const size_t obase = strlen(other) - (parts[j].lod ? strlen(LOD_SUFFIX) : 0);
            if (obase != base || strncmp(name, other, base) != 0) continue;
            if (!parts[j].lod && first < 0) first = j;
            if (parts[j].lod != parts[i].lod) twin = true;
        }
        if (!twin || first < 0) continue;
        parts[i].lod_distance = (strncmp(name, "pines", 5) == 0 ? LOD_PINES : LOD_LANTERNS) * UNIT;
        parts[i].level_at = parts[first].centre;
    }
}

// ------------------------------------------------------------------------
// Walking
// ------------------------------------------------------------------------

// The ground's height under a point, engine units (between the table's samples: bilinear)
static float ground_at(float ex, float ez) {
    float gx = ex / UNIT - GROUND_X0, gy = -ez / UNIT - GROUND_Y0;
    if (gx < 0.0f) gx = 0.0f;
    if (gy < 0.0f) gy = 0.0f;
    if (gx > GROUND_W - 1.001f) gx = GROUND_W - 1.001f;
    if (gy > GROUND_H - 1.001f) gy = GROUND_H - 1.001f;
    const int ix = (int)gx, iy = (int)gy;
    const float fx = gx - ix, fy = gy - iy;
    const float a = ground_height[iy][ix] + (ground_height[iy][ix + 1] - ground_height[iy][ix]) * fx;
    const float b = ground_height[iy + 1][ix] + (ground_height[iy + 1][ix + 1] - ground_height[iy + 1][ix]) * fx;
    return a + (b - a) * fy;
}

static bool walkable(float from_h, float ex, float ez, float len) {
    return fabsf(ground_at(ex, ez) - from_h) <= SLOPE_LIMIT * len + 0.2f;
}

// One step on the ground: stopped by what is too steep (sliding along it
// where one axis is free), pushed out of the round obstacles and the walls
static void walk_step(float dx, float dz) {
    const float len = sqrtf(dx * dx + dz * dz);
    if (len < 0.01f) return;
    const float h = ground_at(eye.x, eye.z);
    float nx = eye.x + dx, nz = eye.z + dz;
    if (!walkable(h, nx, nz, len)) {
        if (walkable(h, nx, eye.z, fabsf(dx)))      nz = eye.z;
        else if (walkable(h, eye.x, nz, fabsf(dz))) nx = eye.x;
        else return;
    }
    for (int i = 0; i < (int)ARRAY_LEN(ground_obstacle); i++) {
        const float ox = ground_obstacle[i].x, oz = -(float)ground_obstacle[i].y;
        const float r = ground_obstacle[i].r + BODY_RADIUS;
        const float ddx = nx - ox, ddz = nz - oz, d2 = ddx * ddx + ddz * ddz;
        if (d2 < r * r && d2 > 0.0001f) {
            const float d = sqrtf(d2);
            nx = ox + ddx * r / d;
            nz = oz + ddz * r / d;
        }
    }
    for (int i = 0; i < (int)ARRAY_LEN(ground_box); i++) {
        // The box grown by the walker's radius; engine z is Blender's -y
        const float x0 = ground_box[i].x0 - BODY_RADIUS, x1 = ground_box[i].x1 + BODY_RADIUS;
        const float z0 = -(float)ground_box[i].y1 - BODY_RADIUS, z1 = -(float)ground_box[i].y0 + BODY_RADIUS;
        if (nx <= x0 || nx >= x1 || nz <= z0 || nz >= z1) continue;
        const float left = nx - x0, right = x1 - nx, near = nz - z0, far = z1 - nz;
        if (left <= right && left <= near && left <= far) nx = x0;          // out by the nearest face
        else if (right <= near && right <= far)           nx = x1;
        else if (near <= far)                             nz = z0;
        else                                              nz = z1;
    }
    const float x_min = (GROUND_X0 + 1) * UNIT, x_max = (GROUND_X0 + GROUND_W - 2) * UNIT;
    const float z_min = -(GROUND_Y0 + GROUND_H - 2) * UNIT, z_max = -(GROUND_Y0 + 1) * UNIT;
    eye.x = nx < x_min ? x_min : nx > x_max ? x_max : nx;
    eye.z = nz < z_min ? z_min : nz > z_max ? z_max : nz;
}

static void place_walker(void) {
    eye = to_engine(walk_start);
    eye.y = ground_at(eye.x, eye.z) + EYE_HEIGHT;
    yaw = pitch = 0.0f;
    walker_placed = true;
}

// The camera on the controller: walking on the ground, or flying
static void free_camera(Scene *scene, float dt) {
    if (action_pressed(0, VACT_MODE)) {
        mode = mode == MODE_WALK ? MODE_FLY : MODE_WALK;
        hud_changed = true;
    }
    const float fwd = action_value(0, VACT_MOVE), turn = action_value(0, VACT_TURN);
    const float side = action_value(0, VACT_STRAFE), look = action_value(0, VACT_LOOK);
    yaw += turn * TURN_SPEED * dt;
    pitch += look * LOOK_SPEED * dt;
    if (pitch > 1.2f) pitch = 1.2f;
    if (pitch < -1.2f) pitch = -1.2f;
    const float sy = sinf(yaw), cy = cosf(yaw), sp = sinf(pitch), cp = cosf(pitch);
    const float speed = (action_held(0, VACT_RUN) ? RUN_FACTOR : 1.0f) * dt;
    if (mode == MODE_WALK) {
        walk_step((sy * fwd + cy * side) * WALK_SPEED * speed, (-cy * fwd + sy * side) * WALK_SPEED * speed);
        const float want = ground_at(eye.x, eye.z) + EYE_HEIGHT;
        const float k = dt * 12.0f > 1.0f ? 1.0f : dt * 12.0f;
        eye.y += (want - eye.y) * k;            // steps and stairs taken smoothly
    } else {
        const float lift = action_value(0, VACT_RISE);
        eye.x += (sy * cp * fwd + cy * side) * FLY_SPEED * speed;
        eye.z += (-cy * cp * fwd + sy * side) * FLY_SPEED * speed;
        eye.y += (sp * fwd + lift) * FLY_SPEED * speed;
        const float floor_y = ground_at(eye.x, eye.z) + 0.5f * UNIT;
        if (eye.y < floor_y) eye.y = floor_y;
    }
    const vec3_t at = {eye.x + sy * cp * 100.0f, eye.y + sp * 100.0f, eye.z - cy * cp * 100.0f};
    camera_set_fixed(&scene->camera, eye, at);
}

static bool controller_touched(void) {
    return fabsf(action_value(0, VACT_MOVE)) > 0.2f || fabsf(action_value(0, VACT_TURN)) > 0.2f ||
           action_value(0, VACT_STRAFE) != 0.0f || action_value(0, VACT_LOOK) != 0.0f ||
           action_pressed(0, VACT_MODE) || action_pressed(0, VACT_VIEWS) || action_held(0, VACT_RUN);
}

// ------------------------------------------------------------------------
// Options
// ------------------------------------------------------------------------

// Environ > Preset as the time of day: "Custom" is the valley's own dusk
static int time_preset(void) {
    const int id = settings_int(SETTING_ATMOSPHERE);
    return (id >= 0 && id < ATMOSPHERE_PRESET_COUNT) ? id : ATMOSPHERE_DUSK;
}

// The time of day: the engine's preset for the sky, the sun and the relic's
// light. No grade pass (1.6 ms of RDP) and no fog: the presets' fog ranges
// are a courtyard's, a tenth of this valley's length
static void apply_time(Scene *scene) {
    scene_apply_atmosphere(scene, &atmosphere_presets[time_preset()]);
    grade_set(GRADE_OFF);
    atmosphere_set_fog_enabled(false);
    if (!opt_lit) {
        // The scenery shows its baked dusk, which is brighter than the dusk
        // preset: lift what the CPU path draws (the relic) to match it
        scene->lighting.ambient[0] = 0.62f;
        scene->lighting.ambient[1] = 0.60f;
        scene->lighting.ambient[2] = 0.78f;
        scene->lighting.sun_intensity = 1.1f;
    }
    hud_changed = true;
}

static void read_options(void) {
    opt_lod    = settings_int(SETTING_LOD) != 0;
    opt_lit    = settings_bool(SETTING_VALLEY_LIGHT);
    opt_aa     = settings_bool(SETTING_MODEL_AA);
    opt_dither = settings_bool(SETTING_MODEL_DITHER);
}

// ------------------------------------------------------------------------
// HUD
// ------------------------------------------------------------------------

// The bottom panel holds its two monospace lines exactly, 8 rows above the
// screen's bottom (the Showcase's layout)
#define HUD_LINE_H   12
#define HUD_BOT_H    (2 * HUD_LINE_H)
#define HUD_BOT_Y    (ENGINE_SCREEN_H - 8 - HUD_BOT_H)
#define HUD_BOT_LINE(i) (HUD_BOT_Y + 8 + (i) * HUD_LINE_H)

static void hud_setup(void) {
    if (hud_ready) return;
    const int w = ENGINE_SCREEN_W;
    hud_panel_init(&hud_top, 0, 2, w, 30, true, HUD_REFRESH, HUD_RENDER_BUDGET);
    hl_title = hud_panel_line(&hud_top, 8, 14, w - 16, FONT_UI_VAR, ALIGN_CENTER);
    hl_view  = hud_panel_line(&hud_top, 8, 27, w - 16, FONT_UI_MONO, ALIGN_CENTER);
    hud_panel_init(&hud_bot, 0, HUD_BOT_Y, w, HUD_BOT_H, true, HUD_REFRESH, HUD_RENDER_BUDGET);
    hl_perf = hud_panel_line(&hud_bot, 6, HUD_BOT_LINE(0), w - 12, FONT_UI_MONO, ALIGN_CENTER);
    hl_keys = hud_panel_line(&hud_bot, 6, HUD_BOT_LINE(1), w - 12, FONT_UI_MONO, ALIGN_CENTER);
    hud_ready = true;
}

static void hud_free(void) {
    if (!hud_ready) return;
    hud_panel_free(&hud_top);
    hud_panel_free(&hud_bot);
    hud_ready = false;
}

static void hud_update(void) {
    const UiStyle *st = &ui_style_debug;
    // hud_panel_due() first: it counts the frames
    const bool top_due = hud_panel_due(&hud_top) || hud_changed;
    const bool bot_due = hud_panel_due(&hud_bot) || hud_changed;
    char line[UI_SLOT_TEXT];
    if (top_due) {
        const bool own = settings_int(SETTING_ATMOSPHERE) < 0;
        snprintf(line, sizeof(line), "Shrine Valley - %s%s", atmosphere_presets[time_preset()].name,
                 opt_lit ? ", sunlit" : own ? "" : ", baked light");
        hud_panel_set(&hud_top, hl_title, st->hud_title, line);
        if (mode == MODE_WALK || mode == MODE_FLY)
            snprintf(line, sizeof(line), "%s  %d/%d parts  %d tris", mode == MODE_WALK ? "Walk" : "Fly",
                     drawn_parts, part_count, drawn_triangles);
        else
            snprintf(line, sizeof(line), "View %d/%d %s  %d tris", view + 1, VIEW_COUNT, views[view].name,
                     drawn_triangles);
        hud_panel_set(&hud_top, hl_view, mode == MODE_TOUR ? st->hud_accent : st->hud_text, line);
    }
    if (bot_due) {
        const uint32_t now = TICKS_READ();
        if (hud_fps_ticks == 0 || TICKS_DISTANCE(hud_fps_ticks, now) > (int32_t)(TICKS_PER_SECOND / 2)) {
            hud_fps = display_get_fps();
            hud_fps_ticks = now;
        }
        // The frame's three clocks (docs/RENDER_PATHS.md section 3); the RSP's
        // and the RDP's are measured in debug ROMs
        RspSpanStats span;
        engine_rsp_span(&span);
        snprintf(line, sizeof(line), "FPS %.0f  CPU %.1f  RSP %.1f  RDP %.1f ms", (double)hud_fps,
                 (double)profiler_cpu_ms(), (double)span.avg_us / 1000.0, (double)profiler_rdp_get()->busy_ms);
        hud_panel_set(&hud_bot, hl_perf, st->hud_accent, line);
        hud_panel_set(&hud_bot, hl_keys, st->hud_text,
                      mode == MODE_WALK  ? "A:fly B:views Z:run C:look Start:menu" :
                      mode == MODE_FLY   ? "A:walk B:views L/R:down/up Start:menu" :
                      mode == MODE_ROUND ? "Stick or B: walk   Start: menu" : "measuring the views");
    }
    hud_changed = false;
}

// ------------------------------------------------------------------------
// Scene callbacks
// ------------------------------------------------------------------------

static int heap_used(void) {
    heap_stats_t hs;
    sys_get_heap_stats(&hs);
    return hs.used;
}

static void valley_init(Scene *scene) {
    const int heap0 = heap_used();
    (void)heap0;                        // debugf is compiled out in release
    action_context_init(&valley_ctx, "Valley", 0, CTX_CONSUME, valley_bindings, ARRAY_LEN(valley_bindings));
    for (int p = 0; p < ACTION_PLAYERS; p++) action_push_context(p, &valley_ctx);
    action_set_names(ACTION_GAME_FIRST, valley_action_names, VALLEY_ACTION_COUNT);
    // The Start menu with this scene's options; the first update applies
    // every one of them, and the ones the first frame shows are applied here
    menu_driver_begin(valley_options, ARRAY_LEN(valley_options));
    read_options();
    apply_time(scene);

    scene->camera.near_plane = 32.0f;
    scene->camera.far_plane  = 9000.0f; // the far ridge is 8,000 units from the mouth
    scene->camera.dirty = true;

    // The valley, by Tiny3D: a failed load leaves an empty model, which draws nothing
    valley = MODEL_EMPTY;
    valley_matrix = NULL;
    part_count = 0;
    if (model_start()) {
        model_load(&valley, MODEL_PATH);
        valley_matrix = model_matrix_alloc();       // the identity
        parts_build();
    }
    // The relic, by the CPU path
    mesh_textures_init(&relic_tex, NULL);
    const MeshLoadStatus st = mesh_load(&relic, RELIC_PATH, mesh_textures_resolve, &relic_tex);
    if (st != MESH_LOAD_OK) debugf("valley: the relic: %s\n", mesh_load_status_name(st));
    relic_object = scene_add_object(scene, &SCENE_OBJECT(
        .mesh = &relic, .position = to_engine(relic_at), .scale = {RELIC_SCALE, RELIC_SCALE, RELIC_SCALE}));
    relic_time = 0.0f;

    debugf("VALLEY_META,parts=%d,materials=%d,triangles=%d,file=%d,cull=%d,lod=%d,aa=%d,dither=%d,lit=%d,"
           "hold_release=%d,heap=%d,heap_scene=%d\n",
           valley.parts, valley.materials, (int)valley.triangles, (int)valley.file_bytes, VALLEY_CULL, opt_lod,
           opt_aa, opt_dither, opt_lit, engine_hold_release_enabled(), heap_used(), heap_used() - heap0);
    elapsed = 0.0f;
    free_log = 0.0f;
    hud_changed = true;
    hud_fps = 0.0f;
    hud_fps_ticks = 0;
    walker_placed = false;
    if (boot_tour) {                    // make VALLEY=1: the views measured first
        boot_tour = false;
        debugf("VALLEY_HDR,view,name,fps,late,cpu_ms,cpu_max_ms,span_ms,span_max_ms,rdp_ms,parts,triangles\n");
        mode = MODE_TOUR;
        show_view(scene, 0);
    } else {
        mode = MODE_WALK;
        place_walker();
        free_camera(scene, 0.0f);
    }
}

// The boot tour: each view settled, measured, written as a VALLEY row and pictured
static void tour_update(Scene *scene) {
    if (elapsed < SETTLE_S) return;
    view_frames++;
    if (!measuring) {
        if (view_frames < VIEW_SETTLE) return;
        frametime_reset();
        measuring = true;
        view_frames = 0;
        return;
    }
    if (view_frames < VIEW_MEASURE) return;

    FrameTimeStats ft;
    frametime_get(&ft, engine_frame_budget_ms());
    RspSpanStats span;
    engine_rsp_span(&span);
    debugf("VALLEY,%d,%s,%.1f,%d,%.2f,%.2f,%.2f,%.2f,%.2f,%d,%d\n", view, views[view].name,
           (double)ft.fps, ft.late, (double)ft.cpu_avg_ms, (double)ft.cpu_max_ms,
           (double)span.avg_us / 1000.0, (double)span.max_us / 1000.0, (double)profiler_rdp_get()->busy_ms,
           drawn_parts, drawn_triangles);
    (void)ft;                           // debugf is compiled out in release
    remote_screenshot(views[view].name);
    if (view + 1 < VIEW_COUNT) {
        show_view(scene, view + 1);
    } else {
        debugf("VALLEY,END,%d\n", VIEW_COUNT);
        tour_done = true;
        mode = MODE_ROUND;
        show_view(scene, 0);
    }
}

static void valley_update(Scene *scene, float dt) {
    elapsed += dt;
    relic_time += dt;
    if (relic_object >= 0) {            // the relic turns and bobs above its pedestal
        SceneObject *o = &scene->objects[relic_object];
        o->rotation.y = relic_time * 0.7f;
        o->position.y = relic_at[2] * UNIT + sinf(relic_time * 1.3f) * 6.0f;
    }

    const bool menu_open = menu_driver_update(VACT_MENU, mode != MODE_TOUR);
    if (!menu_open && settings_trigger(SETTING_RESET_SCENE)) {
        scene->reset_requested = true;
        return;
    }
    game_menu_apply_system();
    read_options();
    if (settings_take(SETTING_ATMOSPHERE) | settings_take(SETTING_VALLEY_LIGHT)) apply_time(scene);

    if (mode == MODE_TOUR) {
        tour_update(scene);
        return;
    }
    if (menu_open) return;              // the menu has the controller
    if (action_pressed(0, VACT_PICTURE)) remote_screenshot("valley");
    if (mode == MODE_ROUND) {           // each view for a few seconds, until the controller is touched
        view_time += dt;
        if (controller_touched()) {
            mode = MODE_WALK;
            if (!walker_placed) place_walker();
            hud_changed = true;
            free_camera(scene, 0.0f);
        } else if (view_time >= ROUND_HOLD_S) {
            show_view(scene, (view + 1) % VIEW_COUNT);
        }
        return;
    }
    if (action_pressed(0, VACT_VIEWS)) {
        mode = MODE_ROUND;
        show_view(scene, 0);
        return;
    }
    free_camera(scene, dt);
    free_log += dt;
    if (free_log >= 2.0f) {             // where the walker is and what the frame costs there
        free_log = 0.0f;
        RspSpanStats span;
        engine_rsp_span(&span);
        debugf("VALLEY_FREE,%s,%.1f,%.1f,%.1f,%.2f,%.2f,%d,%d\n", mode == MODE_WALK ? "walk" : "fly",
               (double)(eye.x / UNIT), (double)(-eye.z / UNIT), (double)(eye.y / UNIT),
               (double)span.avg_us / 1000.0, (double)profiler_rdp_get()->busy_ms, drawn_parts, drawn_triangles);
    }
}

// The Tiny3D pass: the parts this frame shows, in the table's (material) order
static void valley_draw(Scene *scene) {
    (void)scene;
    const Camera *cam = scene_view_camera();
    const ModelPassOpts opts = MODEL_PASS_OPTS(
        .fog = false, .point_lights = false,
        .dither = opt_dither ? MODEL_DITHER_SQUARE : MODEL_DITHER_NONE,
        .antialias = opt_aa ? MODEL_AA_STANDARD : MODEL_AA_NONE);
    if (!model_pass_begin_ex(cam, opt_lit ? scene_view_light() : NULL, &opts)) return;
    int n = 0, triangles = 0;
    for (int i = 0; i < part_count; i++) {
        const Part *p = &parts[i];
        bool far = false;
        if (p->lod_distance > 0.0f && opt_lod) {
            const float dx = p->level_at.x - cam->position.x, dy = p->level_at.y - cam->position.y,
                        dz = p->level_at.z - cam->position.z;
            far = dx * dx + dy * dy + dz * dz > p->lod_distance * p->lod_distance;
        }
        if (far != (p->lod != 0)) continue;                  // the other twin's turn
        if (VALLEY_CULL && !camera_sphere_visible(cam, &p->centre, p->radius)) continue;
        draw_list[n++] = p->part;
        triangles += p->triangles;
    }
    model_draw_part_list(&valley, draw_list, n, valley_matrix);
    model_pass_end();
    drawn_parts = n;
    drawn_triangles = triangles;
}

static void valley_post_draw(Scene *scene) {
    (void)scene;
    // The HUD (Settings > Debug Text), then the Start menu over it: the
    // bottom panel rests while the menu is open (the menu's key line is there)
    if (settings_bool(SETTING_DEBUG_TEXT)) {
        PROF_BEGIN(PROF_HUD);
        hud_setup();
        hud_update();
        hud_panel_draw(&hud_top, &ui_style_debug);
        if (!menu_driver_is_open()) hud_panel_draw(&hud_bot, &ui_style_debug);
        PROF_END(PROF_HUD);
    }
    menu_driver_draw();
}

static void valley_cleanup(Scene *scene) {
    (void)scene;
    if (mode == MODE_TOUR) debugf("VALLEY,ABORTED,%d\n", view);
    menu_driver_end();                  // an open menu closes as Cancel
    hud_free();
    // The model, its matrix and the module's ring go back once the RDP is
    // past the frames that draw them (the module defers each)
    model_free(&valley);
    model_matrix_free(valley_matrix);
    valley_matrix = NULL;
    model_release();
    part_count = 0;
    mesh_cleanup(&relic);
    mesh_textures_free(&relic_tex);
    relic_object = -1;
    for (int p = 0; p < ACTION_PLAYERS; p++) action_pop_context(p, &valley_ctx);
}

static Scene valley_scene = {
    .name         = "Valley",
    .bg_color     = {0x30, 0x28, 0x48, 0xFF},
    .on_init      = valley_init,
    .on_update    = valley_update,
    .on_draw      = valley_draw,
    .on_post_draw = valley_post_draw,
    .on_cleanup   = valley_cleanup,
};

Scene *valley_scene_get(void) { return &valley_scene; }

#endif // ENGINE_T3D

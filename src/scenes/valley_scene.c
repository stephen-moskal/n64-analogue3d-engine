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
// The engine's scenery (model/model_scenery.h, docs/MODELS.md section 12)
// does the rest: built once after the load, it gives every part its sphere,
// puts the parts in material order and pairs each twin with its object; per
// frame it chooses each object's level by its distance (the valley's
// switching distances by name below), skips the parts outside the view, and
// draws what is left with one model_draw_part_list(), material by material,
// so that a texture is loaded once. The scenery carries its light in its
// vertex colours (a dusk baked in Blender), so the pass is unlit (a NULL
// light) unless Environ > Valley Light says otherwise, and never takes point
// lights; it takes the time of day's fog, stretched over the valley's length
// (valley_calc.h); one pass a frame. The shrine's roof has two levels too: its
// near form ("shrine_roof") has an underside, its far one is the plain roof.
//
// The relic turns above the shrine's pedestal: a mesh of the CPU path
// (rom:/meshes/relic_cube.mesh, the first showcase's), a scene object the
// engine draws after the Tiny3D pass into the same Z-buffer.
//
// Around the pass the CPU path adds the valley's effects (valley_fx.h): the
// sky panorama behind the ridges, the shadows and the lanterns' flames after
// the pass, the fireflies in the post-draw. The frame: the sky, the Z clear,
// the Tiny3D pass, the shadows, the flames, the relic, the fireflies, the HUD.
//
// The camera walks: the stick moves and turns, C-Left / C-Right sidestep,
// C-Up / C-Down look, Z runs, A changes between walking and flying (flying, L
// and R go down and up), B shows the views one after another until the
// controller is touched. Walking is the engine's (docs/TERRAIN.md): the
// valley's height field (rom:/terrain/valley.hf, from assets/terrain/valley.json,
// written by valley_art.py with the model: heights on a one-unit grid, the
// round things in the way as posts, the walls too thin for the grid as boxes)
// in the scene's collision world, and the walker (collision/walker.h) moving
// the camera's feet on it: walls and the steep upper slopes stop it, the
// stairs do not.
//
// make VALLEY=1 boots into the scene's measured tour (tour_update():
// VALLEY rows with the frame's three clocks per view, a picture of each),
// the pattern for measuring a large scene unattended (docs/LARGE_SCENES.md).
//
// The Start menu is the game's (game_menu.h). This scene applies: the system
// options, Settings > Debug Text, LOD and Reset Scene, Environ > Preset (the
// time of day: the sky, the fog and the relic's light; "Custom" is the
// valley's own dusk), Fog, Panorama, Valley Light (Baked: the scenery as
// authored; Sun: lit by the time of day's sun), Anti-Alias and Dither (the
// Tiny3D pass's RDP mode), Lighting > Shadows and Shadow Dark. Fog and
// Shadows are rows the Legacy scene shares, off by default there: the valley
// starts from its own choice (On, Projected) and gives the rows back as it
// found them when it ends (own_rows). The flames and the fireflies are always
// on (no row fits them); a measuring build switches every effect with
// VALLEY_FX (valley_fx.h).

#include <libdragon.h>
#include "valley_scene.h"

#if ENGINE_T3D

#include <math.h>
#include <stdio.h>
#include <string.h>
#include "game_menu.h"
#include "game_settings.h"
#include "valley_calc.h"
#include "valley_fx.h"
#include "../collision/heightfield.h"
#include "../collision/walker.h"
#include "../model/model.h"
#include "../model/model_scenery.h"
#include "../render/atmosphere.h"
#include "../render/mesh_load.h"
#include "../render/mesh_textures.h"
#include "../render/particle.h"
#include "../render/postfx_grade.h"
#include "../render/sky_band.h"
#include "../render/skybox.h"
#include "../debug/stats.h"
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
#define TERRAIN_PATH "rom:/terrain/valley.hf"
#define UNIT         VALLEY_UNIT        // engine units per Blender unit (MODEL_SCALE)

// The roof's near form (its underside) within this many units of the camera:
// the overlook (21 units from the roof) and every view farther away see the
// plain roof. VALLEY_FX without VALLEY_FX_ROOF: the plain roof everywhere
#define ROOF_NEAR (VALLEY_FX_ON(VALLEY_FX_ROOF) ? 20.0f * UNIT : 1.0f)

// Where a plainer twin takes over, in Blender units from the camera, by the
// object's name: a pine region's, a row of lanterns', the shrine's roof
static const ModelLodRule valley_lod_rules[] = {
    {.prefix = "pines",       .distance = {26.0f * UNIT}},
    {.prefix = "lanterns",    .distance = {14.0f * UNIT}},
    {.prefix = "shrine_roof", .distance = {ROOF_NEAR}},
};

// Measuring builds may switch the culling off (-DVALLEY_CULL=0): what the
// views cost uncut (docs/BENCHMARKS.md, "Phase 4 · E1")
#ifndef VALLEY_CULL
#define VALLEY_CULL 1
#endif
// The switches' hysteresis: a walker at a switching distance does not see a
// pine region change level every frame. The views measured by the boot tour
// are camera cuts, which forget the levels (model_scenery_reset_levels()), so
// their rows are those of hysteresis 0
#ifndef VALLEY_LOD_HYSTERESIS
#define VALLEY_LOD_HYSTERESIS MODEL_LOD_DEFAULT_HYSTERESIS
#endif

#define RELIC_SCALE  34.0f
static const float relic_at[3] = {0.0f, 73.0f, 8.45f};      // above the pedestal (Blender units)
// Toward the sun the scenery's light was baked with (valley_art.py's SUN_DIR,
// low from the front left of the mouth), in the engine's axes: the relic is
// lit from there, its shadow falls away from it, and Valley Light = Sun
// lights the scenery from there
static const float sun_toward[3] = {-0.7625f, 0.5447f, 0.3486f};

// Walking and flying
#define EYE_HEIGHT   (1.7f * UNIT)
#define BODY_RADIUS  (0.35f * UNIT)
#define WALK_SPEED   (4.5f * UNIT)      // a second
#define RUN_FACTOR   2.4f
#define FLY_SPEED    (12.0f * UNIT)
#define TURN_SPEED   2.2f               // radians a second at full stick
#define LOOK_SPEED   1.2f
#define SLOPE_LIMIT  0.78f              // steeper than this stops a walker (the stairs are 0.5)
#define BODY_HEIGHT  (1.8f * UNIT)      // a post or box wholly above the head is walked under
#define STEP_SLACK   0.2f               // up or down beyond the slope: none to speak of (the stairs are ramps)
static const float walk_start[3] = {0.0f, -6.0f, 0.0f};     // the valley's mouth

// The engine's walker (collision/walker.h), set as the valley's first walk was
// (its own code until H1): only the slope along a step counts, refused slopes
// slide along x, then z; one push-out pass. The field carries the obstacles (posts and boxes), past the collision
// world's 64 colliders
static const WalkerDef walker = WALKER_DEF(
    .radius = BODY_RADIUS, .height = BODY_HEIGHT, .step_height = STEP_SLACK, .max_slope = SLOPE_LIMIT,
    .slope_slack = STEP_SLACK, .max_drop = STEP_SLACK, .slide = WALKER_SLIDE_AXES,
    .steep = WALKER_STEEP_ALONG_STEP, .iterations = 1);

// The boot tour (make VALLEY=1)
#define SETTLE_S     15.0f              // the console runs slower for its first seconds (D32)
#define VIEW_SETTLE  60                 // frames a view is shown before it is measured
#define VIEW_MEASURE 240                // frames measured
#define ROUND_HOLD_S 4.0f               // a view of the round (B)

#define HUD_REFRESH        10           // frames between HUD updates (~6 Hz)
#define HUD_RENDER_BUDGET  2            // text lines re-rendered per frame at most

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
    // Since E2: the new content close up (after the first eleven, whose rows
    // stay comparable): the roof's underside, the fireflies and the flames
    {"eaves",        { 6.0f, 61.6f,  7.5f}, { 1.0f, 70.5f, 10.4f}},
    {"fireflies",    {-0.8f, 10.0f,  1.3f}, { 0.6f, 20.0f,  0.9f}},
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
// rest is greyed out while it runs (and so is the row of an effect a
// measuring build left out: VALLEY_FX)
static const SettingId valley_options[] = {
    GAME_MENU_SYSTEM_OPTIONS, SETTING_DEBUG_TEXT, SETTING_RESET_SCENE, SETTING_LOD,
    SETTING_ATMOSPHERE, SETTING_VALLEY_LIGHT, SETTING_MODEL_AA, SETTING_MODEL_DITHER,
#if VALLEY_FX & VALLEY_FX_FOG
    SETTING_FOG,
#endif
#if VALLEY_FX & VALLEY_FX_PANORAMA
    SETTING_PANORAMA,
#endif
#if VALLEY_FX & VALLEY_FX_SHADOWS
    SETTING_SHADOWS, SETTING_SHADOW_DARKNESS,
#endif
};

// Rows the valley shares with the Legacy scene whose defaults there are not
// the valley's (Fog Off, Shadows Off): the valley starts from its own choice
// and keeps it while it runs; when it ends, the row goes back to what the
// other scene had (own_rows_leave), so neither scene changes the other's look
typedef struct {
    SettingId id;
    int       mine;                     // the valley's choice (a choice index), kept across visits
    int       theirs;                   // the row's choice when the valley started
} OwnRow;
static OwnRow own_rows[] = {
    {SETTING_FOG,     1, 0},            // On
    {SETTING_SHADOWS, 2, 0},            // Projected: the relic's projected, the scenery's blobs
};

static void own_rows_enter(void) {
    for (int i = 0; i < (int)ARRAY_LEN(own_rows); i++) {
        own_rows[i].theirs = settings_choice(own_rows[i].id);
        settings_set_choice(own_rows[i].id, own_rows[i].mine);
    }
}

static void own_rows_leave(void) {
    for (int i = 0; i < (int)ARRAY_LEN(own_rows); i++) {
        own_rows[i].mine = settings_choice(own_rows[i].id);
        settings_set_choice(own_rows[i].id, own_rows[i].theirs);
    }
}

// ------------------------------------------------------------------------
// State
// ------------------------------------------------------------------------

typedef enum { MODE_WALK, MODE_FLY, MODE_ROUND, MODE_TOUR } Mode;

static HeightField  ground;             // rom:/terrain/valley.hf: the heights, the posts and boxes on them
static int          ground_collider = -1;
static vec3_t       feet;               // the walker's, on the ground; the eye follows them

static Model        valley;
static ModelScenery scenery;            // the valley drawn by part: culled, levels of detail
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
static bool         opt_fog, opt_panorama;
static int          opt_shadows;        // ShadowMode
static float        opt_shadow_dark;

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
    model_scenery_reset_levels(&scenery);       // a cut: the view does not inherit the last one's levels
    view = i;
    view_frames = 0;
    view_time = 0.0f;
    measuring = false;
    hud_changed = true;
}

// ------------------------------------------------------------------------
// Walking
// ------------------------------------------------------------------------

// The terrain's height under a point, past the field's edge the edge's: the
// flyer's floor, and where a walker lands that comes down from flying
static float terrain_at(float x, float z) {
    float y = 0.0f;
    heightfield_clamp_point(&ground, &x, &z);
    heightfield_height(&ground, x, z, &y);
    return y;
}

// The walker's feet on the terrain under (x, z), the point first moved onto
// the field if it lay off it
static void seat_walker(float x, float z) {
    heightfield_clamp_point(&ground, &x, &z);
    feet = (vec3_t){x, terrain_at(x, z), z};
    eye.x = feet.x;
    eye.z = feet.z;
}

// The walk stays one sample inside the field, as the valley's first walk did:
// the outermost ring of heights only shapes the cells beside it (and the
// flyer's floor). The walker refuses the field's edge itself; this keeps it
// off the hillsides' last unit, where the first walk stopped
static void keep_in_walk_area(void) {
    if (heightfield_is_empty(&ground)) return;
    const float s = ground.spacing;
    const float x0 = ground.origin_x + s, x1 = ground.origin_x + (float)(ground.cols - 2) * s;
    const float z0 = ground.origin_z + s, z1 = ground.origin_z + (float)(ground.rows - 2) * s;
    const float x = feet.x < x0 ? x0 : feet.x > x1 ? x1 : feet.x;
    const float z = feet.z < z0 ? z0 : feet.z > z1 ? z1 : feet.z;
    if (x == feet.x && z == feet.z) return;
    feet = (vec3_t){x, terrain_at(x, z), z};
}

static void place_walker(void) {
    const vec3_t start = to_engine(walk_start);
    seat_walker(start.x, start.z);
    eye.y = feet.y + EYE_HEIGHT;
    yaw = pitch = 0.0f;
    walker_placed = true;
}

// What moves the camera in a frame: the controller's, or the scripted walk's
typedef struct {
    float fwd, turn, side, look, lift;
    bool run;
} WalkInput;

// The camera walking on the ground, or flying
static void move_camera(Scene *scene, const WalkInput *in, float dt) {
    const float fwd = in->fwd, turn = in->turn, side = in->side, look = in->look;
    yaw += turn * TURN_SPEED * dt;
    pitch += look * LOOK_SPEED * dt;
    if (pitch > 1.2f) pitch = 1.2f;
    if (pitch < -1.2f) pitch = -1.2f;
    const float sy = sinf(yaw), cy = cosf(yaw), sp = sinf(pitch), cp = cosf(pitch);
    const float speed = (in->run ? RUN_FACTOR : 1.0f) * dt;
    if (mode != MODE_FLY) {
        // The engine's walker on the scene's collision world: the terrain,
        // its posts and boxes (collision/walker.h)
        WalkerResult r;
        walker_move(&walker, &scene->collision, feet, (sy * fwd + cy * side) * WALK_SPEED * speed,
                    (-cy * fwd + sy * side) * WALK_SPEED * speed, &r);
        feet = r.position;
        keep_in_walk_area();
        eye.x = feet.x;
        eye.z = feet.z;
        const float want = feet.y + EYE_HEIGHT;
        const float k = dt * 12.0f > 1.0f ? 1.0f : dt * 12.0f;
        eye.y += (want - eye.y) * k;            // steps and stairs taken smoothly
    } else {
        const float lift = in->lift;
        eye.x += (sy * cp * fwd + cy * side) * FLY_SPEED * speed;
        eye.z += (-cy * cp * fwd + sy * side) * FLY_SPEED * speed;
        eye.y += (sp * fwd + lift) * FLY_SPEED * speed;
        const float floor_y = terrain_at(eye.x, eye.z) + 0.5f * UNIT;
        if (eye.y < floor_y) eye.y = floor_y;
    }
    const vec3_t at = {eye.x + sy * cp * 100.0f, eye.y + sp * 100.0f, eye.z - cy * cp * 100.0f};
    camera_set_fixed(&scene->camera, eye, at);
}

// The camera on the controller
static void free_camera(Scene *scene, float dt) {
    if (action_pressed(0, VACT_MODE)) {
        mode = mode == MODE_WALK ? MODE_FLY : MODE_WALK;
        if (mode == MODE_WALK) seat_walker(eye.x, eye.z);  // down from flying, onto the terrain below
        hud_changed = true;
    }
    const WalkInput in = {
        .fwd = action_value(0, VACT_MOVE), .turn = action_value(0, VACT_TURN), .side = action_value(0, VACT_STRAFE),
        .look = action_value(0, VACT_LOOK), .lift = action_value(0, VACT_RISE), .run = action_held(0, VACT_RUN),
    };
    move_camera(scene, &in, dt);
}

// The scripted walk (make VALLEY=1, after the views): the walker driven
// from the mouth by a fixed list of inputs at a fixed step, WALK_STEPS_PER_FRAME
// steps a frame, through the gate, along the walls, into a stair's cheek and
// up a slope; then WALK_WANDER_STEPS of a wander drawn from a fixed sequence
// (the lanterns, the pines, the stairs); its eye every WALK_LOG_EVERY steps
// in a VALLEY_WALK row. Two builds whose rows agree walk alike
#define WALK_DT              (1.0f / 60.0f)
#define WALK_STEPS_PER_FRAME 6
#define WALK_LOG_EVERY       25
#define WALK_WANDER_STEPS    2400
#define WALK_WANDER_SEGMENT  60         // steps between two draws
typedef struct {
    int steps;
    float fwd, turn, side;
    bool run;
} WalkScriptPart;
static const WalkScriptPart walk_script[] = {
    {220, 1.0f,  0.0f,  0.0f, false},   // up through the gate
    {30,  1.0f,  0.5f,  0.0f, false},   // bearing right
    {150, 1.0f,  0.0f,  0.0f, true},    // the right lanterns and pines, the wall beyond them
    {60,  0.0f, -1.0f,  0.0f, false},   // turn left
    {300, 1.0f,  0.0f,  0.0f, true},    // across the valley to the left slope, along it
    {45,  0.0f,  1.0f,  0.0f, false},   // up the valley again
    {400, 1.0f,  0.0f,  0.0f, true},    // along the left hillside into the bank
    {40,  0.0f,  0.0f,  1.0f, true},    // sidestep toward the middle
    {50,  1.0f,  0.5f,  0.0f, false},
    {300, 1.0f,  0.0f,  0.0f, false},   // to the stairs and up
    {200, 1.0f, -0.2f,  0.0f, true},
};
static int walk_part = -1, walk_part_step, walk_steps;     // walk_part -1: not walking

// The wander's input for a segment: mostly forward, a turn, sometimes a
// sidestep or a run, from a hash of the segment's number
static WalkInput wander_input(int segment) {
    uint32_t s = 0x9E3779B9u * (uint32_t)(segment + 1);
    s ^= s >> 15;
    s *= 0x85EBCA6Bu;
    s ^= s >> 13;
    const int side = (int)((s >> 6) & 3);
    return (WalkInput){.fwd = (s & 3) ? 1.0f : 0.5f, .turn = ((float)((s >> 2) & 15) / 7.5f - 1.0f) * 0.6f,
                       .side = side == 1 ? 1.0f : side == 2 ? -1.0f : 0.0f, .run = ((s >> 8) & 1) != 0};
}

// One frame of the scripted walk; true when it has ended
static bool walk_script_frame(Scene *scene) {
    for (int n = 0; n < WALK_STEPS_PER_FRAME; n++) {
        if (walk_part >= (int)ARRAY_LEN(walk_script) + WALK_WANDER_STEPS) return true;
        WalkInput in;
        int part_steps;
        if (walk_part < (int)ARRAY_LEN(walk_script)) {
            const WalkScriptPart *p = &walk_script[walk_part];
            in = (WalkInput){.fwd = p->fwd, .turn = p->turn, .side = p->side, .run = p->run};
            part_steps = p->steps;
        } else {                        // the wander: one step a "part"
            in = wander_input((walk_part - (int)ARRAY_LEN(walk_script)) / WALK_WANDER_SEGMENT);
            part_steps = 1;
        }
        move_camera(scene, &in, WALK_DT);
        walk_steps++;
        if (walk_steps % WALK_LOG_EVERY == 0)
            debugf("VALLEY_WALK,%d,%.3f,%.3f,%.3f\n", walk_steps, (double)(eye.x / UNIT), (double)(-eye.z / UNIT),
                   (double)(eye.y / UNIT));
        if (++walk_part_step >= part_steps) {
            walk_part++;
            walk_part_step = 0;
        }
    }
    return false;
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

// The time of day: the engine's preset for the sky, the fog's colour, the sun
// and the relic's light. The presets' fog ranges are a courtyard's, a tenth of
// this valley's length: stretched (valley_calc.h), the far ridge goes into
// the sky's colour. No grade pass (1.6 ms of RDP)
static void apply_time(Scene *scene) {
    const AtmospherePreset *p = &atmosphere_presets[time_preset()];
    scene_apply_atmosphere(scene, p);
    grade_set(GRADE_OFF);
    atmosphere_set_fog_near(valley_fog_scaled(p->fog.near_distance));
    atmosphere_set_fog_far(valley_fog_scaled(p->fog.far_distance));
    atmosphere_set_fog_enabled(VALLEY_FX_ON(VALLEY_FX_FOG) && opt_fog);
    for (int i = 0; i < 3; i++) scene->lighting.direction[i] = sun_toward[i];
    valley_fx_set_shadows(&scene->lighting, opt_shadows, opt_shadow_dark);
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
    opt_fog    = settings_bool(SETTING_FOG);
    opt_panorama    = settings_bool(SETTING_PANORAMA);
    opt_shadows     = settings_int(SETTING_SHADOWS);
    opt_shadow_dark = settings_float(SETTING_SHADOW_DARKNESS);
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
                     drawn_parts, valley.parts, drawn_triangles);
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
    own_rows_enter();
    menu_driver_begin(valley_options, ARRAY_LEN(valley_options));
    read_options();
    // The panorama fades into the fog by the fog's far distance: over the
    // valley's length, as the fog (docs/SKY.md; every scene_init() puts the
    // game's range back)
    sky_haze_set_range(valley_fog_scaled(SKY_HAZE_CLEAR_FAR_DEFAULT), valley_fog_scaled(SKY_HAZE_HIDDEN_FAR_DEFAULT));
    apply_time(scene);

    scene->camera.near_plane = 32.0f;
    scene->camera.far_plane  = 9000.0f; // the far ridge is 8,000 units from the mouth
    scene->camera.dirty = true;

    // The valley, by Tiny3D: a failed load leaves an empty model, and its
    // scenery empty, which draw nothing. The model is in world units: the
    // scenery's placement is the default, the identity
    valley = MODEL_EMPTY;
    scenery = MODEL_SCENERY_EMPTY;
    if (model_start()) {
        model_load(&valley, MODEL_PATH);
        model_scenery_build(&scenery, &valley, &MODEL_SCENERY_DEF(
            .rules = valley_lod_rules, .rule_count = ARRAY_LEN(valley_lod_rules),
            .hysteresis = VALLEY_LOD_HYSTERESIS));
    }
    // The relic, by the CPU path
    mesh_textures_init(&relic_tex, NULL);
    const MeshLoadStatus st = mesh_load(&relic, RELIC_PATH, mesh_textures_resolve, &relic_tex);
    if (st != MESH_LOAD_OK) debugf("valley: the relic: %s\n", mesh_load_status_name(st));
    relic_object = scene_add_object(scene, &SCENE_OBJECT(
        .mesh = &relic, .position = to_engine(relic_at), .scale = {RELIC_SCALE, RELIC_SCALE, RELIC_SCALE}));
    relic_time = 0.0f;
    // The ground the camera walks on: the height field and what stands on it,
    // in the scene's collision world for the walker. A failed load is an
    // empty field: nothing to stand on, the walker stays where it is put
    const HeightFieldLoadStatus hs = heightfield_load(&ground, TERRAIN_PATH);
    ground_collider = collision_add_heightfield(&scene->collision, &ground, COLLISION_LAYER_ENV,
                                                COLLISION_LAYER_ALL, NULL);
    (void)hs;                           // debugf is compiled out in release

    // The effects (valley_fx.h): the flames' and fireflies' sheets, the
    // emitters, the shadows' ground; then the panorama, as Environ > Panorama says
    const int heap_fx = heap_used();
    valley_fx_init(scene, &ground, &relic, relic_object);
    const int heap_sky = heap_used();
    valley_fx_set_panorama(opt_panorama);
    (void)heap_fx; (void)heap_sky;      // debugf is compiled out in release

    char fx[64];
    debugf("VALLEY_META,parts=%d,materials=%d,triangles=%d,file=%d,cull=%d,lod=%d,aa=%d,dither=%d,lit=%d,"
           "hold_release=%d,terrain=%s,terrain_bytes=%u,posts=%u,boxes=%u,heap=%d,heap_scene=%d,"
           "fx=0x%02x,fx_names=%s,fog=%d,pano=%d,shadows=%d,heap_fx=%d,heap_pano=%d\n",
           valley.parts, valley.materials, (int)valley.triangles, (int)valley.file_bytes, VALLEY_CULL, opt_lod,
           opt_aa, opt_dither, opt_lit, engine_hold_release_enabled(), heightfield_load_status_name(hs),
           (unsigned)heightfield_bytes(&ground), ground.post_count, ground.box_count, heap_used(), heap_used() - heap0,
           VALLEY_FX, valley_fx_names(VALLEY_FX, fx, sizeof(fx)), atmosphere_get_fog_enabled(), skybox_active(),
           scene->lighting.shadow.mode, heap_sky - heap_fx, heap_used() - heap_sky);
    (void)fx;
    elapsed = 0.0f;
    free_log = 0.0f;
    hud_changed = true;
    hud_fps = 0.0f;
    hud_fps_ticks = 0;
    walker_placed = false;
    walk_part = -1;
    if (boot_tour) {                    // make VALLEY=1: the views measured first
        boot_tour = false;
        debugf("VALLEY_HDR,view,name,fps,late,cpu_ms,cpu_max_ms,span_ms,span_max_ms,rdp_ms,parts,triangles,"
               "flames,shadows,fireflies,uploads,sky_us,shadow_us,flame_us,particle_us\n");
        mode = MODE_TOUR;
        show_view(scene, 0);
    } else {
        mode = MODE_WALK;
        place_walker();
        free_camera(scene, 0.0f);
    }
}

// The boot tour: each view settled, measured, written as a VALLEY row and
// pictured; then the scripted walk
static void tour_update(Scene *scene) {
    if (elapsed < SETTLE_S) return;
    if (walk_part >= 0) {
        if (!walk_script_frame(scene)) return;
        debugf("VALLEY_WALK,END,%d,%.3f,%.3f,%.3f\n", walk_steps, (double)(eye.x / UNIT), (double)(-eye.z / UNIT),
               (double)(eye.y / UNIT));
        remote_screenshot("walk_end");
        debugf("VALLEY,END,%d\n", VIEW_COUNT);
        walk_part = -1;
        tour_done = true;
        mode = MODE_ROUND;
        show_view(scene, 0);
        return;
    }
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
    // ... and the effects' share (valley_fx.h): what they drew, the CPU-path
    // texture uploads, their CPU time (valley_fx's averages, the profiler's)
    const ValleyFxStats *fs = valley_fx_stats();
    const ProfilerFrame *pf = profiler_get();
    debugf("VALLEY,%d,%s,%.1f,%d,%.2f,%.2f,%.2f,%.2f,%.2f,%d,%d,%d,%d,%d,%u,%.0f,%.0f,%.0f,%.0f\n", view,
           views[view].name, (double)ft.fps, ft.late, (double)ft.cpu_avg_ms, (double)ft.cpu_max_ms,
           (double)span.avg_us / 1000.0, (double)span.max_us / 1000.0, (double)profiler_rdp_get()->busy_ms,
           drawn_parts, drawn_triangles, fs->flames, fs->shadows, fs->fireflies, (unsigned)stats_get()->tex_uploads,
           (double)pf->avg_us[PROF_SKY], (double)fs->shadow_us, (double)fs->flame_us,
           (double)(pf->avg_us[PROF_PARTICLE_UPDATE] + pf->avg_us[PROF_PARTICLE_DRAW]));
    (void)ft; (void)fs; (void)pf;       // debugf is compiled out in release
    remote_screenshot(views[view].name);
    if (view + 1 < VIEW_COUNT) {
        show_view(scene, view + 1);
    } else {
        // The views are done: the scripted walk from the mouth
        debugf("VALLEY_WALK_HDR,step,x,y,eye_z\n");
        place_walker();
        walk_part = walk_part_step = walk_steps = 0;
        model_scenery_reset_levels(&scenery);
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
    // Fog and the shadows are applied with the time of day (the fog's range
    // is the time's, the shadows sit in the scene's light)
    if (settings_take(SETTING_ATMOSPHERE) | settings_take(SETTING_VALLEY_LIGHT) | settings_take(SETTING_FOG) |
        settings_take(SETTING_SHADOWS) | settings_take(SETTING_SHADOW_DARKNESS))
        apply_time(scene);
    if (settings_take(SETTING_PANORAMA)) valley_fx_set_panorama(opt_panorama);
    valley_fx_update(scene, dt);        // the flames' flicker, the fireflies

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
        HeightFieldSample g = {0};      // the ground under the camera: its height and slope
        heightfield_sample(&ground, eye.x, eye.z, &g);
        const ValleyFxStats *fs = valley_fx_stats();
        debugf("VALLEY_FREE,%s,%.1f,%.1f,%.1f,%.2f,%.2f,%d,%d,ground=%.2f,slope=%.2f,flames=%d,shadows=%d,flies=%d\n",
               mode == MODE_WALK ? "walk" : "fly", (double)(eye.x / UNIT), (double)(-eye.z / UNIT),
               (double)(eye.y / UNIT), (double)span.avg_us / 1000.0, (double)profiler_rdp_get()->busy_ms,
               drawn_parts, drawn_triangles, (double)(g.height / UNIT), (double)g.slope, fs->flames, fs->shadows,
               fs->fireflies);
        (void)fs;
    }
}

// The Tiny3D pass: the parts this frame shows, chosen and drawn by the
// scenery, fogged by the scene's fog (on when Environ > Fog is); then on the
// CPU path the shadows on the scenery and the lanterns' flames (valley_fx.h)
static void valley_draw(Scene *scene) {
    const Camera *cam = scene_view_camera();
    const ModelPassOpts opts = MODEL_PASS_OPTS(
        .fog = true, .point_lights = false,
        .dither = opt_dither ? MODEL_DITHER_SQUARE : MODEL_DITHER_NONE,
        .antialias = opt_aa ? MODEL_AA_STANDARD : MODEL_AA_NONE);
    if (!model_pass_begin_ex(cam, opt_lit ? scene_view_light() : NULL, &opts)) return;
    scenery.lod = opt_lod;              // Settings > LOD
    scenery.cull = VALLEY_CULL;
    model_scenery_draw(&scenery, cam);
    model_pass_end();
    drawn_parts = scenery.stats.opaque + scenery.stats.translucent;
    drawn_triangles = (int)scenery.stats.triangles;
    valley_fx_shadows(scene);
    valley_fx_flames();
}

static void valley_post_draw(Scene *scene) {
    (void)scene;
    // The fireflies, after every opaque surface (Z read, no Z write); called
    // from here and nowhere deeper: the particle phase's stack lies under this
    // frame (tools/hot_game.py lists it)
    if (VALLEY_FX_ON(VALLEY_FX_FIREFLIES)) {
        PROF_BEGIN(PROF_PARTICLE_DRAW);
        particle_draw(scene_view_camera());
        PROF_END(PROF_PARTICLE_DRAW);
    }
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
    own_rows_leave();                   // the shared rows as the other scenes had them
    hud_free();
    valley_fx_cleanup();                // the emitters and sheets, the flames' quad (the panorama: the manager)
    // The scenery (its table at once, its matrix later), then the model and
    // the module's ring: what frames still queued read goes back once the RDP
    // is past them (the module defers each)
    model_scenery_free(&scenery);
    model_free(&valley);
    model_release();
    mesh_cleanup(&relic);
    mesh_textures_free(&relic_tex);
    relic_object = -1;
    collision_remove(&scene->collision, ground_collider);   // before the field it points at
    ground_collider = -1;
    heightfield_free(&ground);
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

// The shrine valley (docs/SHOWCASE2.md, stage E1): one Tiny3D model of the
// valley (assets/models/valley_art.glb, built into rom:/models/valley_art.t3dm),
// drawn from each of the tour's ten views, with a VALLEY row per view that
// holds the frame's three clocks. It answers what a view costs, before the
// engine has the API for any of this: the model is loaded by hand, as
// examples/t3d does, until stage T4, and the culling and the levels of detail
// below are a sketch of stage T5a.
//
// How it draws. The model's objects are the valley's regions ("terrain_1l",
// "pines_0r", ...; assets/blender/valley_art.py); pines and lanterns come a
// second time, plainer, as "<name>_lod1". At load each object's triangles are
// recorded into a block of their own and each material's setup into another.
// Per frame, on the CPU: an object outside the view is skipped, an object with
// a plainer twin is drawn as the one its distance asks for, and what is left
// is drawn material by material, so that a texture is loaded once.
//
// The relic of the first showcase turns above the shrine's pedestal: a mesh
// of the CPU path (assets/meshes/relic_cube.json and its six face sprites),
// drawn by the engine after the Tiny3D pass into the same Z-buffer.
//
// After the measured tour the valley can be walked: the views go round by
// themselves until the controller is touched. Stick: forward, back and turn.
// C-Left / C-Right: sidestep. C-Up / C-Down: look up and down. Z: run.
// A: walk or fly (flying, L and R go down and up). B: the views' round again.
// Walking follows the ground (valley_ground.inc, written by valley_art.py:
// heights on a one-unit grid, and the round things in the way): walls, the
// stairs' cheeks and the steep upper slopes stop it, the stairs do not.
//
// The Start menu (Start) holds the scene's options: the time of day (the sky,
// the relic's light, and the scenery's too when Scenery Light is "Time of
// day": the pass then lights the scenery with the sun instead of showing its
// baked dusk as authored), anti-aliasing, dithering, the culling and the
// levels of detail, the debug text, the frame rate; and the engine's Debug
// tab (overlay pages, the RDP validator, Reset Soak). D-Left sends a picture
// of the screen to the PC.
//
// Build options (the make line; valley.h, game.mk): VALLEY_MEASURE 1 measures
// the tour's ten views first (VALLEY rows, a picture each); VALLEY_BLOCKS 1
// draws the blocks of the first measurement; VALLEY_AA, VALLEY_DITHER,
// VALLEY_CULL, VALLEY_LOD and VALLEY_LIT set the options' defaults, so a
// measuring ROM measures what its name says.

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <libdragon.h>
#include <t3d/t3d.h>
#include <t3d/t3dmodel.h>               // a game's files may include Tiny3D (docs/RENDER_PATHS.md)
#include "valley.h"
#include "engine/engine.h"
#include "engine/rsp_span.h"
#include "model/model.h"
#include "render/atmosphere.h"
#include "render/mesh_load.h"
#include "render/mesh_textures.h"
#include "input/input.h"
#include "ui/menu_driver.h"
#include "ui/settings.h"
#include "render/postfx_grade.h"
#include "ui/text.h"
#include "debug/engine_debug.h"
#include "debug/frametime.h"
#include "debug/profiler.h"
#include "debug/remote.h"

#define MODEL_PATH   (VALLEY_BLOCKS ? "rom:/models/valley.t3dm" : "rom:/models/valley_art.t3dm")
#define UNIT         64.0f              // engine units per Blender unit (MODEL_SCALE)
#define SETTLE_S     15.0f              // the console runs slower for its first seconds (D32)
#define VIEW_SETTLE  60                 // frames a view is shown before it is measured
#define VIEW_MEASURE 240                // frames measured

// Where a plainer twin takes over, in Blender units from the camera
#define LOD_PINES    26.0f
#define LOD_LANTERNS 14.0f
#define LOD_SUFFIX   "_lod1"

#define RELIC_PATH   "rom:/meshes/relic_cube.mesh"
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
#define STICK_DEAD   10
#define STICK_FULL   70.0f
#define SLOPE_LIMIT  0.78f              // steeper than this stops a walker (the stairs are 0.5)

#define MAX_OBJECTS   96
#define MAX_MATERIALS 16

// The tour's views in Blender's coordinates (x right, y up the valley, z up):
// where the camera stands and what it looks at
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
#define VIEW_COUNT ((int)(sizeof(views) / sizeof(views[0])))

// An object of the model as the frame sees it
typedef struct {
    rspq_block_t *block;                // its triangles, without its material
    vec3_t        centre;               // of its bounds, and of its twin's (the one distance both go by)
    float         radius;
    float         lod_distance;         // 0: no twin, always this one
    uint16_t      triangles;
    uint8_t       material;
    uint8_t       lod;                  // 1: the plainer twin
} Object;

// Everything a frame may still read when the scene ends: freed in one call
// after the RDP (engine_call_after_rdp takes 32 calls a frame, not 80)
typedef struct {
    T3DModel     *model;
    T3DMat4FP    *identity;             // the model's matrix never changes
    rspq_block_t *whole;                // the whole model in one block (the blocks; VALLEY_CULL 0 without twins)
    rspq_block_t *material[MAX_MATERIALS];
    Object        object[MAX_OBJECTS];
    int           objects, materials;
} Valley;

#include "valley_ground.inc"            // ground_height[][], ground_obstacle[]

typedef enum { MODE_TOUR, MODE_ROUND, MODE_WALK, MODE_FLY } Mode;

static Valley *valley;
static Mesh         relic;
static MeshTextures relic_tex;
static int          relic_object;
static float        relic_time;
static Mode         mode;
static vec3_t       eye;                // the walker's or flyer's eye, engine units
static float        yaw, pitch;         // yaw 0 looks up the valley
static float        free_log;
static bool         opt_cull, opt_lod;  // the options the object loop reads

static const ActionBinding bindings[] = { BIND(ACT_MENU, BTN_START) };
static ActionContext controls;
static int     view, view_frames;
static float   elapsed;
static bool    measuring, done;
static int     drawn_objects, drawn_triangles;      // the last frame's

// Blender (x, y, z) to the engine's (x, z, -y), in engine units
static vec3_t to_engine(const float p[3]) {
    return (vec3_t){p[0] * UNIT, p[2] * UNIT, -p[1] * UNIT};
}

static void show_view(Scene *scene, int i) {
    camera_set_fixed(&scene->camera, to_engine(views[i].pos), to_engine(views[i].at));
    view = i;
    view_frames = 0;
    measuring = false;
}

static bool ends_with(const char *s, const char *suffix) {
    size_t n = strlen(s), m = strlen(suffix);
    return n >= m && strcmp(s + n - m, suffix) == 0;
}

// The objects and materials of the loaded model, each recorded into its block
static void valley_record(Valley *v) {
    T3DMaterial *mats[MAX_MATERIALS];
    T3DObject   *objs[MAX_OBJECTS];
    T3DModelIter it = t3d_model_iter_create(v->model, T3D_CHUNK_TYPE_OBJECT);
    while (t3d_model_iter_next(&it) && v->objects < MAX_OBJECTS) {
        T3DObject *o = it.object;
        Object *ob = &v->object[v->objects];
        int m = 0;
        while (m < v->materials && mats[m] != o->material) m++;
        if (m == v->materials) {
            if (m == MAX_MATERIALS) continue;
            mats[v->materials++] = o->material;
        }
        ob->material  = (uint8_t)m;
        ob->triangles = o->triCount;
        ob->lod       = ends_with(o->name, LOD_SUFFIX);
        ob->centre    = (vec3_t){(o->aabbMin[0] + o->aabbMax[0]) * 0.5f, (o->aabbMin[1] + o->aabbMax[1]) * 0.5f,
                                 (o->aabbMin[2] + o->aabbMax[2]) * 0.5f};
        const float dx = (o->aabbMax[0] - o->aabbMin[0]) * 0.5f, dy = (o->aabbMax[1] - o->aabbMin[1]) * 0.5f,
                    dz = (o->aabbMax[2] - o->aabbMin[2]) * 0.5f;
        ob->radius = sqrtf(dx * dx + dy * dy + dz * dz);
        rspq_block_begin();
        t3d_model_draw_object(o, NULL);
        ob->block = rspq_block_end();
        objs[v->objects++] = o;
    }
    // Twins: "<name>" and "<name>_lod1" go by one centre (the fuller one's) and one distance
    for (int i = 0; i < v->objects; i++) {
        const char *name = objs[i]->name;
        size_t base = strlen(name) - (v->object[i].lod ? strlen(LOD_SUFFIX) : 0);
        for (int j = 0; j < v->objects; j++) {
            const char *other = objs[j]->name;
            if (v->object[j].lod == v->object[i].lod) continue;
            size_t obase = strlen(other) - (v->object[j].lod ? strlen(LOD_SUFFIX) : 0);
            if (obase != base || strncmp(name, other, base) != 0) continue;
            v->object[i].lod_distance = (strncmp(name, "pines", 5) == 0 ? LOD_PINES : LOD_LANTERNS) * UNIT;
            if (v->object[i].lod) v->object[i].centre = v->object[j].centre;
            break;
        }
    }
    // A material's whole setup (its texture loads here, at load time)
    for (int m = 0; m < v->materials; m++) {
        T3DModelState state = t3d_model_state_create();
        rspq_block_begin();
        t3d_model_draw_material(mats[m], &state);
        v->material[m] = rspq_block_end();
    }
}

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
// where one axis is free), pushed out of the round obstacles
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
    for (int i = 0; i < (int)(sizeof(ground_obstacle) / sizeof(ground_obstacle[0])); i++) {
        const float ox = ground_obstacle[i].x, oz = -(float)ground_obstacle[i].y;
        const float r = ground_obstacle[i].r + BODY_RADIUS;
        const float ddx = nx - ox, ddz = nz - oz, d2 = ddx * ddx + ddz * ddz;
        if (d2 < r * r && d2 > 0.0001f) {
            const float d = sqrtf(d2);
            nx = ox + ddx * r / d;
            nz = oz + ddz * r / d;
        }
    }
    for (int i = 0; i < (int)(sizeof(ground_box) / sizeof(ground_box[0])); i++) {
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

static float stick(int8_t raw) {
    if (raw > -STICK_DEAD && raw < STICK_DEAD) return 0.0f;
    const float v = raw / STICK_FULL;
    return v > 1.0f ? 1.0f : v < -1.0f ? -1.0f : v;
}

static bool pad_touched(const PadState *pad) {
    return pad->held || pad->stick_x <= -STICK_DEAD || pad->stick_x >= STICK_DEAD ||
           pad->stick_y <= -STICK_DEAD || pad->stick_y >= STICK_DEAD;
}

// The camera on the controller: walking on the ground, or flying
static void free_camera(Scene *scene, float dt) {
    const PadState *pad = input_pad(0);
    if (pad->pressed & PAD_BIT(BTN_A)) mode = mode == MODE_WALK ? MODE_FLY : MODE_WALK;
    const float fwd = stick(pad->stick_y), turn = stick(pad->stick_x);
    const float side = ((pad->held & PAD_BIT(BTN_C_RIGHT)) ? 1.0f : 0.0f) - ((pad->held & PAD_BIT(BTN_C_LEFT)) ? 1.0f : 0.0f);
    const float look = ((pad->held & PAD_BIT(BTN_C_UP)) ? 1.0f : 0.0f) - ((pad->held & PAD_BIT(BTN_C_DOWN)) ? 1.0f : 0.0f);
    yaw += turn * TURN_SPEED * dt;
    pitch += look * LOOK_SPEED * dt;
    if (pitch > 1.2f) pitch = 1.2f;
    if (pitch < -1.2f) pitch = -1.2f;
    const float sy = sinf(yaw), cy = cosf(yaw), sp = sinf(pitch), cp = cosf(pitch);
    const float speed = ((pad->held & PAD_BIT(BTN_Z)) ? RUN_FACTOR : 1.0f) * dt;
    if (mode == MODE_WALK) {
        walk_step((sy * fwd + cy * side) * WALK_SPEED * speed, (-cy * fwd + sy * side) * WALK_SPEED * speed);
        const float want = ground_at(eye.x, eye.z) + EYE_HEIGHT;
        const float k = dt * 12.0f > 1.0f ? 1.0f : dt * 12.0f;
        eye.y += (want - eye.y) * k;            // steps and stairs taken smoothly
    } else {
        const float lift = ((pad->held & PAD_BIT(BTN_R)) ? 1.0f : 0.0f) - ((pad->held & PAD_BIT(BTN_L)) ? 1.0f : 0.0f);
        eye.x += (sy * cp * fwd + cy * side) * FLY_SPEED * speed;
        eye.z += (-cy * cp * fwd + sy * side) * FLY_SPEED * speed;
        eye.y += (sp * fwd + lift) * FLY_SPEED * speed;
        const float floor_y = ground_at(eye.x, eye.z) + 0.5f * UNIT;
        if (eye.y < floor_y) eye.y = floor_y;
    }
    const vec3_t at = {eye.x + sy * cp * 100.0f, eye.y + sp * 100.0f, eye.z - cy * cp * 100.0f};
    camera_set_fixed(&scene->camera, eye, at);
}

// The Time of Day option: the engine's preset for the sky, the sun and the
// relic's light; no grade pass (1.6 ms of RDP), no fog on the CPU path (it
// would fall on the relic alone until T4 bridges it to the scenery)
static void apply_time(Scene *scene) {
    scene_apply_atmosphere(scene, &atmosphere_presets[settings_int(OPT_TIME)]);
    grade_set(GRADE_OFF);
    atmosphere_set_fog_enabled(false);
    if (!settings_bool(OPT_LIGHT)) {
        // The scenery shows its baked dusk, which is brighter than the dusk
        // preset: lift what the CPU path draws (the relic) to match it
        scene->lighting.ambient[0] = 0.62f;
        scene->lighting.ambient[1] = 0.60f;
        scene->lighting.ambient[2] = 0.78f;
        scene->lighting.sun_intensity = 1.1f;
    }
}

static void valley_init(Scene *scene) {
    action_context_init(&controls, "Valley", 0, CTX_CONSUME, bindings, 1);
    action_push_context(0, &controls);
    menu_driver_begin(NULL, 0);         // every option counts as changed: the first update applies them
    apply_time(scene);
    opt_cull = settings_bool(OPT_CULL);
    opt_lod = settings_bool(OPT_LOD);
    scene->camera.near_plane = 32.0f;
    scene->camera.far_plane  = 9000.0f; // the far ridge is 8,000 units from the mouth
    scene->camera.dirty = true;

    valley = NULL;
    if (model_start()) {
        Valley *v = calloc(1, sizeof(Valley));
        T3DMat4FP *identity = malloc_uncached(sizeof(T3DMat4FP));
        if (v && identity) {
            t3d_mat4fp_identity(identity);
            v->identity = identity;
            v->model = t3d_model_load(MODEL_PATH);
#if VALLEY_BLOCKS
            rspq_block_begin();
            t3d_model_draw(v->model);
            v->whole = rspq_block_end();
#else
            valley_record(v);
#endif
            valley = v;
        }
    }
    // The relic, by the CPU path
    mesh_textures_init(&relic_tex, NULL);
    const MeshLoadStatus st = mesh_load(&relic, RELIC_PATH, mesh_textures_resolve, &relic_tex);
    if (st != MESH_LOAD_OK) debugf("valley: the relic: %s\n", mesh_load_status_name(st));
    relic_object = scene_add_object(scene, &SCENE_OBJECT(
        .mesh = &relic, .position = to_engine(relic_at), .scale = {RELIC_SCALE, RELIC_SCALE, RELIC_SCALE}));
    relic_time = 0.0f;

    heap_stats_t hs;
    sys_get_heap_stats(&hs);
    debugf("VALLEY_META,model=%s,objects=%d,materials=%d,cull=%d,lod=%d,aa=%d,dither=%d,lit=%d,hold_release=%d,heap=%d\n",
           VALLEY_BLOCKS ? "blocks" : "art", valley ? valley->objects : 0, valley ? valley->materials : 0,
           settings_bool(OPT_CULL), settings_bool(OPT_LOD), settings_bool(OPT_AA), settings_bool(OPT_DITHER),
           settings_bool(OPT_LIGHT), engine_hold_release_enabled(), hs.used);
    debugf("VALLEY_HDR,view,name,fps,late,cpu_ms,cpu_max_ms,span_ms,span_max_ms,rdp_ms,objects,triangles\n");
    elapsed = 0.0f;
    done = !VALLEY_MEASURE;             // without a measurement: straight to the views going round
    mode = done ? MODE_ROUND : MODE_TOUR;
    show_view(scene, 0);
}

static void valley_update(Scene *scene, float dt) {
    elapsed += dt;
    relic_time += dt;
    if (relic_object >= 0) {            // the relic turns and bobs above its pedestal
        SceneObject *o = &scene->objects[relic_object];
        o->rotation.y = relic_time * 0.7f;
        o->position.y = relic_at[2] * UNIT + sinf(relic_time * 1.3f) * 6.0f;
    }
    const bool menu_open = menu_driver_update(ACT_MENU, true);
    engine_options_apply(&valley_engine_options);
    if (settings_take(OPT_TIME) | settings_take(OPT_LIGHT)) apply_time(scene);
    opt_cull = settings_bool(OPT_CULL);
    opt_lod = settings_bool(OPT_LOD);
    if (done) {
        const PadState *pad = input_pad(0);
        if (menu_open) return;          // the menu has the controller
        if (pad->pressed & PAD_BIT(BTN_D_LEFT)) remote_screenshot("valley");
        if (mode == MODE_ROUND) {       // each view for four seconds, until the controller is touched
            if (pad_touched(pad)) {
                mode = MODE_WALK;
                eye = to_engine((float[3]){0.0f, -6.0f, 0.0f});
                eye.y = ground_at(eye.x, eye.z) + EYE_HEIGHT;
                yaw = pitch = 0.0f;
            } else if (++view_frames >= 240) {
                show_view(scene, (view + 1) % VIEW_COUNT);
            }
            return;
        }
        if (pad->pressed & PAD_BIT(BTN_B)) {
            mode = MODE_ROUND;
            show_view(scene, 0);
            return;
        }
        free_camera(scene, dt);
        free_log += dt;
        if (free_log >= 2.0f) {         // where the walker is and what the frame costs there
            free_log = 0.0f;
            RspSpanStats span;
            engine_rsp_span(&span);
            debugf("VALLEY_FREE,%s,%.1f,%.1f,%.1f,%.2f,%.2f,%d,%d\n", mode == MODE_WALK ? "walk" : "fly",
                   (double)(eye.x / UNIT), (double)(-eye.z / UNIT), (double)(eye.y / UNIT),
                   (double)span.avg_us / 1000.0, (double)profiler_rdp_get()->busy_ms, drawn_objects, drawn_triangles);
        }
        return;
    }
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
    const RdpCounters *rdp = profiler_rdp_get();
    debugf("VALLEY,%d,%s,%.1f,%d,%.2f,%.2f,%.2f,%.2f,%.2f,%d,%d\n", view, views[view].name,
           (double)ft.fps, ft.late, (double)ft.cpu_avg_ms, (double)ft.cpu_max_ms,
           (double)span.avg_us / 1000.0, (double)span.max_us / 1000.0, (double)rdp->busy_ms,
           drawn_objects, drawn_triangles);
    remote_screenshot(views[view].name);
    if (view + 1 < VIEW_COUNT) {
        show_view(scene, view + 1);
    } else {
        debugf("VALLEY,END,%d\n", VIEW_COUNT);
        done = true;
        mode = MODE_ROUND;
        show_view(scene, 0);
    }
}

// The objects this frame shows, material by material
static void valley_draw_objects(const Valley *v, const Camera *cam) {
    bool show[MAX_OBJECTS];
    int objects = 0, triangles = 0;
    for (int i = 0; i < v->objects; i++) {
        const Object *ob = &v->object[i];
        show[i] = false;
        bool far = false;
        if (ob->lod_distance > 0.0f && opt_lod) {
            const float dx = ob->centre.x - cam->position.x, dy = ob->centre.y - cam->position.y,
                        dz = ob->centre.z - cam->position.z;
            far = dx * dx + dy * dy + dz * dz > ob->lod_distance * ob->lod_distance;
        }
        if (far != (ob->lod != 0)) continue;                 // the other twin's turn
        if (opt_cull && !camera_sphere_visible(cam, &ob->centre, ob->radius)) continue;
        show[i] = true;
        objects++;
        triangles += ob->triangles;
    }
    for (int m = 0; m < v->materials; m++) {
        bool set = false;
        for (int i = 0; i < v->objects; i++) {
            if (!show[i] || v->object[i].material != m) continue;
            if (!set) { rspq_block_run(v->material[m]); set = true; }
            rspq_block_run(v->object[i].block);
        }
    }
    drawn_objects = objects;
    drawn_triangles = triangles;
}

static void valley_draw(Scene *scene) {
    (void)scene;
    if (!valley) return;
    if (model_pass_begin(scene_view_camera(), settings_bool(OPT_LIGHT) ? scene_view_light() : NULL)) {
        if (settings_bool(OPT_AA)) rdpq_mode_antialias(AA_STANDARD);
        if (settings_bool(OPT_DITHER)) rdpq_mode_dithering(DITHER_SQUARE_SQUARE);
        t3d_matrix_push(valley->identity);
        if (valley->whole) {
            rspq_block_run(valley->whole);
            drawn_objects = 1;
            drawn_triangles = 0;
        } else {
            valley_draw_objects(valley, scene_view_camera());
        }
        t3d_matrix_pop(1);
        model_pass_end();
    }
}

static void valley_post_draw(Scene *scene) {
    (void)scene;
    if (settings_bool(OPT_DEBUG_TEXT) && !menu_driver_is_open()) {
        TextBoxConfig line = { .x = 16, .y = 22, .font_id = FONT_UI_MONO, .color = RGBA32(0xFF, 0xFF, 0xFF, 0xFF) };
        text_draw(&line, mode == MODE_WALK ? "Walk   A: fly   B: views   Start: menu" :
                         mode == MODE_FLY  ? "Fly   L/R: down/up   A: walk   B: views" : views[view].name);
        // The frame's three clocks, and what was drawn
        FrameTimeStats ft;
        frametime_get(&ft, engine_frame_budget_ms());
        RspSpanStats span;
        engine_rsp_span(&span);
        char stats[64];
        snprintf(stats, sizeof(stats), "%2.0f FPS  cpu %.1f  rsp %.1f  rdp %.1f  %d obj %d tri", (double)ft.fps,
                 (double)ft.cpu_avg_ms, (double)span.avg_us / 1000.0, (double)profiler_rdp_get()->busy_ms,
                 drawn_objects, drawn_triangles);
        line.y = 226;
        text_draw(&line, stats);
    }
    menu_driver_draw();
}

// After the RDP: frames still queued replay the blocks and read the matrix
static void valley_free(void *ptr) {
    Valley *v = ptr;
    for (int i = 0; i < v->objects; i++) rspq_block_free(v->object[i].block);
    for (int m = 0; m < v->materials; m++) rspq_block_free(v->material[m]);
    if (v->whole) rspq_block_free(v->whole);
    t3d_model_free(v->model);
    free_uncached(v->identity);
    free(v);
}

static void valley_cleanup(Scene *scene) {
    (void)scene;
    menu_driver_end();
    action_pop_context(0, &controls);
    if (valley) engine_call_after_rdp(valley_free, valley);
    valley = NULL;
    model_release();
    mesh_cleanup(&relic);
    mesh_textures_free(&relic_tex);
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

// Bench = Alpha (ROADMAP_v2 Phase 3 S8): translucent objects, drawn blended
// without Z write and back to front, and decals. param = variant*1000 + objects.
//
// The objects are tinted boxes on a grid tight enough that, seen from the
// benchmark camera, every row overlaps the one behind it. Most steps draw
// them as a table-driven scene does (bench_kind.h): the kind keeps its own
// table (position, scale, mesh) and, at the start of every frame's draw, with
// the frame's camera (scene_view_camera()), orders it with draw_order_table()
// (render/draw_order.h), timed, and hands the scene the new order through
// bench_set_instance*() when it changed; the scene's pinned loop draws its
// table as it stands. That is the recipe of docs/RENDERING.md, "The draw
// order". One step draws the same boxes as Scene.objects with
// SceneObject.mesh set instead: the scene orders them itself
// (scene_order_objects(), timed by scene_order_ticks()). The opaque baseline
// draws the boxes opaque (the order helper runs and finds nothing to sort);
// "unsorted" draws the translucent boxes in the grid's order. One
// BENCH_ALPHA row per step: the order's time (average, worst, and the first
// order from the grid's), the entries that changed place per frame, the
// object loop's, the frame's CPU and the RDP's busy time.

#include <libdragon.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include "bench_kind.h"
#include "../render/draw_order.h"
#include "../render/atmosphere.h"
#include "../render/texture.h"
#include "../render/mesh_defs.h"
#include "../render/floor.h"
#include "../render/mesh_load.h"
#include "../debug/frametime.h"
#include "../debug/profiler.h"
#include "../engine/engine.h"
#include "../debug/remote.h"

enum {
    ALPHAV_OPAQUE,              // the boxes opaque: the baseline
    ALPHAV_UNSORTED,            // translucent, in the grid's order
    ALPHAV_SORTED,              // translucent, back to front every frame
    ALPHAV_FOG,                 // sorted, with fog (the blender's two passes, 2-cycle): flat boxes, CI4 tree
                                // boxes and smooth gems in turn
    ALPHAV_TEXTURED,            // sorted, no fog: the tree (CI4, cut-out texels), the crate (RGBA16), smooth gems
    ALPHAV_SCENE,               // the sorted boxes as Scene.objects with SceneObject.mesh: the scene's own order
    ALPHAV_MIXED,               // sorted: opaque pillars and glass_panes.mesh (opaque base, decal plate, panes)
    ALPHAV_ORBIT,               // sorted, the camera circling once per step: the order changes all the time
    ALPHAV_ORBIT_UNSORTED,      // the same orbit in the grid's order: what the sort fixes
    ALPHAV_DECAL,               // decals: the scene's pillars and their projected shadows on the floor,
                                // the camera grazing far, grazing near, then steep and near
    ALPHAV_COUNT
};

typedef struct {
    const char *desc;           // HUD format, one %d
    bool sorted, fog, orbit;
} AlphaVariant;

static const AlphaVariant variants[ALPHAV_COUNT] = {
    [ALPHAV_OPAQUE]         = {"%d boxes, opaque",                 true,  false, false},
    [ALPHAV_UNSORTED]       = {"%d glass boxes, unsorted",         false, false, false},
    [ALPHAV_SORTED]         = {"%d glass boxes, sorted",           true,  false, false},
    [ALPHAV_FOG]            = {"%d glass: flat/CI4/smooth, fog",   true,  true,  false},
    [ALPHAV_TEXTURED]       = {"%d glass: CI4/RGBA16/smooth",      true,  false, false},
    [ALPHAV_SCENE]          = {"%d glass boxes, Scene.objects",    true,  false, false},
    [ALPHAV_MIXED]          = {"%d: pillars + glass_panes.mesh",   true,  false, false},
    [ALPHAV_ORBIT]          = {"%d glass boxes, orbit, sorted",    true,  false, true},
    [ALPHAV_ORBIT_UNSORTED] = {"%d glass boxes, orbit, unsorted",  false, false, true},
    [ALPHAV_DECAL]          = {"%d pillars, shadow decals",        false, false, false},
};

// The decal step's camera: three views held for a third of the step each,
// looking across the floor at the shadows: far and grazing (the 16-bit
// Z-buffer's coarse steps), near and grazing, near and steep (a depth slope
// near zero, where the decal test has the least room). Static, so pictures
// of two builds taken anywhere in a third show the same frame.
#define DECAL_SPACING 250.0f        // the pillars spread over the floor (+-500), shadows between them
static void decal_camera(Camera *cam, int step_frame) {
    int third = step_frame * 3 / (BENCH_WARMUP_FRAMES + BENCH_MEASURE_FRAMES);
    static const float elevation[3] = {0.06f, 0.12f, 1.2f};
    static const float distance[3] = {1400.0f, 430.0f, 300.0f};
    if (third > 2) third = 2;
    cam->target = (vec3_t){0.0f, FLOOR_Y + 10.0f, 0.0f};
    cam->azimuth = 0.6f;
    cam->elevation = elevation[third];
    cam->distance = distance[third];
    cam->dirty = true;
}

#define ALPHA_MAX       32
#define ALPHA_TINTS     4
#define ALPHA_OPACITY   140         // of 255: the boxes' and gems' glass
#define ALPHA_TEX_OPACITY 176
#define ALPHA_SPACING   100.0f      // the grid; boxes 2 * ALPHA_BOX_SCALE wide, so rows overlap on screen
#define ALPHA_BOX_SCALE 46.0f
#define ALPHA_CRATE_SLOT 8          // the benchmark scene loads slots 0-7
#define ALPHA_ORBIT_FRAMES (BENCH_WARMUP_FRAMES + BENCH_MEASURE_FRAMES)   // one turn per step
#define ALPHA_CAMERA_DISTANCE 760.0f    // nearer than the scene's 1100: the grid fills the picture

static const uint8_t tints[ALPHA_TINTS][3] = {
    {235, 70, 55}, {70, 205, 90}, {70, 120, 245}, {245, 215, 70},
};

// The kind's meshes: the boxes translucent and opaque in four tints, the gems,
// the two textured boxes, and assets/meshes/glass_panes.json (three tinted
// panes on an opaque stone base with a decal plate: one mesh that mixes
// opaque, decal and translucent groups, the mixed step). Their Mesh structs
// (~14 KB) are one heap block, held only while the kind runs: allocated at
// its first step, freed in its teardown with the geometry.
typedef struct {
    Mesh glass_box[ALPHA_TINTS], solid_box[ALPHA_TINTS], gem[ALPHA_TINTS];
    Mesh tree_box, crate_box, panes;
} AlphaMeshes;
static AlphaMeshes *am;
static bool crate_loaded, panes_loaded;

// The kind's table, in drawing order: what draw_order_table() sorts. The mesh
// pointer and the position share the entry's first 16-byte D-cache line: the
// order's scan reads both: a second line per entry cost 10-15 % more in ares
// (RENDERING.md, "The draw order")
typedef struct {
    const Mesh *mesh;
    vec3_t      pos;
    vec3_t      scale;
} __attribute__((aligned(16))) AlphaEntry;
_Static_assert(offsetof(AlphaEntry, pos) + sizeof(vec3_t) <= 16, "AlphaEntry: mesh and pos in one cache line");
static AlphaEntry table[ALPHA_MAX];
static int        table_count;

static int      step_param = -1;
static bool     hdr_printed;
// The scene's camera elevation, distance and target as the kind found them:
// every step sets them, the teardown puts them back; and the scene, whose
// objects the Scene.objects step adds and removes
static Scene   *bench_scene;
static float    cam_elevation, cam_distance;
static vec3_t   cam_target;
static int      scene_objects_added;
// The last frame's order (the draw hook) and the measured frames' totals
static bool     frame_ordered, first_pending;
static uint32_t frame_ticks, frame_changed;
static uint32_t acc_frames, acc_ticks, max_ticks, acc_changed, max_changed, first_ticks;

// A unit cube (+-1), a planar group per face, wound counter-clockwise from
// outside; texture coordinates cover a 32x32 texture once per face
static void build_box(Mesh *m, Material mat) {
    static const float n6[6][3] = {{0,0,1},{0,0,-1},{0,1,0},{0,-1,0},{1,0,0},{-1,0,0}};
    static const float v6[6][4][3] = {
        {{-1,-1, 1},{ 1,-1, 1},{ 1, 1, 1},{-1, 1, 1}},
        {{ 1,-1,-1},{-1,-1,-1},{-1, 1,-1},{ 1, 1,-1}},
        {{-1, 1, 1},{ 1, 1, 1},{ 1, 1,-1},{-1, 1,-1}},
        {{-1,-1,-1},{ 1,-1,-1},{ 1,-1, 1},{-1,-1, 1}},
        {{ 1,-1, 1},{ 1,-1,-1},{ 1, 1,-1},{ 1, 1, 1}},
        {{-1,-1,-1},{-1,-1, 1},{-1, 1, 1},{-1, 1,-1}},
    };
    static const float uv4[4][2] = {{0,32},{32,32},{32,0},{0,0}};
    mesh_init(m);
    int mi = mesh_add_material(m, mat);
    for (int f = 0; f < 6; f++) {
        mesh_begin_group(m, mi);
        int base = m->vertex_count;
        for (int v = 0; v < 4; v++) {
            mesh_add_vertex(m, (MeshVertex){
                .position = {v6[f][v][0], v6[f][v][1], v6[f][v][2]},
                .normal   = {n6[f][0], n6[f][1], n6[f][2]},
                .uv       = {uv4[v][0], uv4[v][1]},
            });
        }
        mesh_add_triangle(m, base, base + 1, base + 2);
        mesh_add_triangle(m, base, base + 2, base + 3);
        mesh_end_group(m);
    }
    mesh_finalize(m);
}

// An icosahedron of radius 1, one smooth group of 12 shared vertices (each
// normal its direction from the centre): a curved group, culled per triangle
static void build_gem(Mesh *m, Material mat) {
    const float t = 1.6180340f, s = 1.0f / sqrtf(1.0f + t * t);
    const float p[12][3] = {
        {-1, t, 0}, {1, t, 0}, {-1, -t, 0}, {1, -t, 0}, {0, -1, t}, {0, 1, t},
        {0, -1, -t}, {0, 1, -t}, {t, 0, -1}, {t, 0, 1}, {-t, 0, -1}, {-t, 0, 1},
    };
    static const uint8_t f[20][3] = {
        {0, 11, 5}, {0, 5, 1}, {0, 1, 7}, {0, 7, 10}, {0, 10, 11}, {1, 5, 9}, {5, 11, 4},
        {11, 10, 2}, {10, 7, 6}, {7, 1, 8}, {3, 9, 4}, {3, 4, 2}, {3, 2, 6}, {3, 6, 8},
        {3, 8, 9}, {4, 9, 5}, {2, 4, 11}, {6, 2, 10}, {8, 6, 7}, {9, 8, 1},
    };
    mesh_init(m);
    int mi = mesh_add_material(m, mat);
    mesh_begin_group(m, mi);
    for (int v = 0; v < 12; v++) {
        float x = p[v][0] * s, y = p[v][1] * s, z = p[v][2] * s;
        mesh_add_vertex(m, (MeshVertex){.position = {x, y, z}, .normal = {x, y, z}});
    }
    for (int k = 0; k < 20; k++) {
        // Counter-clockwise from outside: the face normal points away from the centre
        const float *a = p[f[k][0]], *b = p[f[k][1]], *c = p[f[k][2]];
        float e1[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
        float e2[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
        float out = (e1[1] * e2[2] - e1[2] * e2[1]) * (a[0] + b[0] + c[0]) +
                    (e1[2] * e2[0] - e1[0] * e2[2]) * (a[1] + b[1] + c[1]) +
                    (e1[0] * e2[1] - e1[1] * e2[0]) * (a[2] + b[2] + c[2]);
        if (out > 0.0f) mesh_add_triangle(m, f[k][0], f[k][1], f[k][2]);
        else            mesh_add_triangle(m, f[k][0], f[k][2], f[k][1]);
    }
    mesh_end_group(m);
    mesh_finalize(m);
}

static void build_meshes(void) {
    if (am) return;
    am = malloc(sizeof(*am));
    assertf(am, "Bench = Alpha: no memory for its meshes");
    if (!am) return;
    for (int k = 0; k < ALPHA_TINTS; k++) {
        const uint8_t *c = tints[k];
        build_box(&am->glass_box[k], MATERIAL_FLAT(c[0], c[1], c[2], .transparency = MATERIAL_TRANSPARENCY(ALPHA_OPACITY)));
        build_box(&am->solid_box[k], MATERIAL_FLAT(c[0], c[1], c[2]));
        build_gem(&am->gem[k], MATERIAL_FLAT(c[0], c[1], c[2], .shading = MATERIAL_SHADE_SMOOTH,
                                             .transparency = MATERIAL_TRANSPARENCY(ALPHA_OPACITY)));
    }
    // The tree's transparent texels blend to nothing (its cut-out is ignored:
    // translucent materials need none); the crate is opaque RGBA16
    build_box(&am->tree_box, MATERIAL_TEX(7, .transparency = MATERIAL_TRANSPARENCY(ALPHA_TEX_OPACITY),
                                          .alpha_cutout = true));
    crate_loaded = texture_load_slot(ALPHA_CRATE_SLOT, "rom:/crate.sprite");
    build_box(&am->crate_box, crate_loaded
        ? MATERIAL_TEX(ALPHA_CRATE_SLOT, .transparency = MATERIAL_TRANSPARENCY(ALPHA_TEX_OPACITY))
        : MATERIAL_FLAT(255, 235, 200, .transparency = MATERIAL_TRANSPARENCY(ALPHA_TEX_OPACITY)));
    MeshLoadStatus st = mesh_load(&am->panes, "rom:/meshes/glass_panes.mesh", NULL, NULL);
    panes_loaded = st == MESH_LOAD_OK && mesh_is_translucent(&am->panes);
    if (!panes_loaded) debugf("BENCH_ALPHA,note,glass_panes.mesh: %s: glass boxes instead\n", mesh_load_status_name(st));
}

static void alpha_build_steps(void) {
    hdr_printed = false;
    // The steps to look at first (the decals, the orbit pair: their pictures
    // are easy to time after the boot's settling), then each count's three
    // variants in turn, so drift hits them alike, then the variants at 32
    bench_add_step(BENCH_ALPHA, ALPHAV_DECAL * 1000 + 16);
    bench_add_step(BENCH_ALPHA, ALPHAV_ORBIT * 1000 + 32);
    bench_add_step(BENCH_ALPHA, ALPHAV_ORBIT_UNSORTED * 1000 + 32);
    static const int n[] = {8, 16, 32};
    for (unsigned i = 0; i < sizeof(n) / sizeof(n[0]); i++)
        for (int v = ALPHAV_OPAQUE; v <= ALPHAV_SORTED; v++) bench_add_step(BENCH_ALPHA, v * 1000 + n[i]);
    for (int v = ALPHAV_FOG; v <= ALPHAV_MIXED; v++) bench_add_step(BENCH_ALPHA, v * 1000 + 32);
}

static const Mesh *entry_mesh(int v, int i, vec3_t *scale) {
    const float s = ALPHA_BOX_SCALE;
    *scale = (vec3_t){s, s, s};
    if (!am) return mesh_defs_get_pillar();       // no memory for the kind's meshes
    const vec3_t gem_scale = {s * 1.3f, s * 1.3f, s * 1.3f};
    switch (v) {
    case ALPHAV_OPAQUE: return &am->solid_box[i % ALPHA_TINTS];
    case ALPHAV_FOG:
    case ALPHAV_TEXTURED:
        // Fog: flat boxes, CI4 boxes, smooth gems; no fog: CI4, RGBA16, smooth
        switch (i % 3) {
        case 0:  return v == ALPHAV_FOG ? &am->glass_box[i % ALPHA_TINTS] : &am->tree_box;
        case 1:  return v == ALPHAV_FOG ? &am->tree_box : &am->crate_box;
        default: *scale = gem_scale; return &am->gem[i % ALPHA_TINTS];
        }
    case ALPHAV_MIXED:
        if (i & 1) {
            if (!panes_loaded) break;
            *scale = (vec3_t){s * 1.1f, s * 1.1f, s * 1.1f};
            return &am->panes;
        }
        *scale = (vec3_t){s * 0.6f, s * 1.6f, s * 0.6f};
        return mesh_defs_get_pillar();
    default:
        break;
    }
    return &am->glass_box[i % ALPHA_TINTS];
}

// The kind's table into the scene's, in the kind's order
static void push_table(void) {
    for (int i = 0; i < table_count; i++) {
        bench_set_instance(i, table[i].mesh, table[i].scale);
        bench_set_instance_pos(i, table[i].pos);
    }
}

// The Scene.objects step: the kind's boxes as scene objects, drawn by this
// callback through the scene's own (automatic) order. Not pinned, unlike the
// demo's object_draw: its I-cache cost is in the step's figures.
static void alpha_object_draw(SceneObject *obj, const Camera *cam, const LightConfig *light) {
    mat4_t model;
    mat4_from_srt(&model, &obj->scale, obj->rotation.x, obj->rotation.y, obj->rotation.z, &obj->position);
    mesh_draw(obj->mesh, &model, cam, light);
}

static void remove_scene_objects(Scene *scene) {
    for (; scene_objects_added > 0; scene_objects_added--) scene_remove_object(scene, scene->object_count - 1);
}

static void alpha_setup_step(Scene *scene, int param) {
    if (!hdr_printed) {
        debugf("BENCH_ALPHA_HDR,kind,step,param,objects,translucent,sorted,fog,orbit,frames,sort_us,sort_max_us,"
               "sort_first_us,reordered,reordered_max,objects_us,cpu_avg_ms,rdp_busy_ms\n");
        hdr_printed = true;
    }
    int v = param / 1000, n = param % 1000;
    if (v >= ALPHAV_COUNT) v = ALPHAV_SORTED;
    if (n > ALPHA_MAX) n = ALPHA_MAX;
    const AlphaVariant *av = &variants[v];
    step_param = param;
    build_meshes();
    if (!bench_scene) {
        bench_scene = scene;
        cam_elevation = scene->camera.elevation;
        cam_distance = scene->camera.distance;
        cam_target = scene->camera.target;
    }
    remove_scene_objects(scene);
    scene->camera.elevation = cam_elevation;
    scene->camera.distance = ALPHA_CAMERA_DISTANCE;
    scene->camera.target = cam_target;
    scene->camera.dirty = true;
    table_count = 0;
    first_ticks = 0;
    first_pending = false;
    frame_ordered = false;
    acc_frames = acc_ticks = max_ticks = acc_changed = max_changed = 0;

    // Fog in every step (bench_kind.h): Bench = Mesh's, every object partly fogged
    if (av->fog) {
        atmosphere_set_fog_color(RGBA32(0x60, 0x70, 0x80, 0xFF));
        atmosphere_set_fog_near(600.0f);
        atmosphere_set_fog_far(2000.0f);
        atmosphere_set_fog_enabled(true);
    } else {
        atmosphere_set_fog_enabled(false);
    }

    // Decals: the scene's own grid of pillars on its floor, their projected
    // shadows as decals on it (the scene resets floor, shadows and lighting
    // before every step)
    if (v == ALPHAV_DECAL) {
        int count = bench_layout_grid(n), side = 1;
        while (side * side < count) side++;
        float half = (side - 1) * DECAL_SPACING * 0.5f;
        for (int i = 0; i < count; i++) {
            bench_set_instance_pos(i, (vec3_t){(i % side) * DECAL_SPACING - half, 0.0f,
                                               (i / side) * DECAL_SPACING - half});
        }
        bench_set_floor(true);
        scene->lighting.shadow.mode = SHADOW_PROJECTED;
        floor_shadow_decal(&scene->lighting);
        return;
    }

    // A square grid, rows alternately raised, so rows overlap on screen
    int side = 1;
    while (side * side < n) side++;
    float half = (side - 1) * ALPHA_SPACING * 0.5f;
    for (int i = 0; i < n; i++) {
        int gx = i % side, gz = i / side;
        table[i].pos = (vec3_t){gx * ALPHA_SPACING - half, (gz & 1) ? 30.0f : 0.0f, gz * ALPHA_SPACING - half};
        table[i].mesh = entry_mesh(v, i, &table[i].scale);
    }

    if (v == ALPHAV_SCENE) {
        // The same boxes as scene objects: no instances, the scene orders them
        bench_layout_grid(0);
        for (int i = 0; i < n; i++) {
            SceneObject obj = {
                .position = table[i].pos, .scale = table[i].scale,
                .active = true, .visible = true,
                .on_draw = alpha_object_draw,
                .mesh = table[i].mesh,      // translucent: the scene draws it back to front
            };
            if (scene_add_object(scene, &obj) >= 0) scene_objects_added++;
        }
        table_count = n;                    // for the row's counts; the scene draws them
        return;
    }

    table_count = bench_layout_grid(n);
    push_table();                           // the grid's order; the first draw orders it
    first_pending = av->sorted;
}

// Every frame, in the scene's update: the camera path, the last frame's figures
static void alpha_update(Scene *scene, int step_frame) {
    int v = step_param / 1000;
    const AlphaVariant *av = &variants[v < ALPHAV_COUNT ? v : ALPHAV_SORTED];
    if (av->orbit) {
        scene->camera.azimuth = step_frame * (6.2831853f / ALPHA_ORBIT_FRAMES);
        scene->camera.dirty = true;
    }
    if (v == ALPHAV_DECAL) decal_camera(&scene->camera, step_frame);
#if defined(ENGINE_BENCH_SHOTS) && ENGINE_BENCH_SHOTS
    // make BENCH_SHOTS=1 (picture ROMs, not the timing ones): the scene takes
    // one picture per step in its warm-up; the decal step's other two views
    // and three more sides of the orbit are taken here, in measured frames
    // (each transfer stalls the loop ~0.2 s: these steps' timings in a
    // picture ROM are not comparable)
    static const int decal_frames[] = {150, 250}, orbit_frames[] = {105, 180, 255};
    const int *at = v == ALPHAV_DECAL ? decal_frames : av->orbit ? orbit_frames : NULL;
    int shots = v == ALPHAV_DECAL ? 2 : av->orbit ? 3 : 0;
    for (int k = 0; k < shots; k++) {
        if (step_frame != at[k]) continue;
        char label[48];
        snprintf(label, sizeof(label), "%s_%d_f%d", benchmark_kind_name(BENCH_ALPHA), step_param, step_frame);
        remote_screenshot(label);
    }
#endif
    // The scene's own order is timed by scene_draw() (the last frame's)
    if (v == ALPHAV_SCENE) {
        frame_ticks = scene_order_ticks();
        frame_changed = 0;
        frame_ordered = true;
    }
    if (step_frame <= BENCH_WARMUP_FRAMES) return;
    acc_frames++;
    if (!frame_ordered) return;             // unsorted steps: no order to time
    acc_ticks += frame_ticks;
    if (frame_ticks > max_ticks) max_ticks = frame_ticks;
    acc_changed += frame_changed;
    if (frame_changed > max_changed) max_changed = frame_changed;
}

// Every frame at the start of the scene's draw: the table ordered with the
// frame's camera, as a table-driven scene does in its on_draw (CPU only:
// legal while the frame records)
static void alpha_draw(Scene *scene) {
    (void)scene;
    int v = step_param / 1000;
    if (v < 0 || v >= ALPHAV_COUNT || v == ALPHAV_SCENE || !variants[v].sorted || table_count == 0) return;
    uint32_t t0 = TICKS_READ();
    int changed = draw_order_table(table, table_count, (int)sizeof(AlphaEntry), (int)offsetof(AlphaEntry, pos),
                                   (int)offsetof(AlphaEntry, mesh), scene_view_camera());
    uint32_t ticks = (uint32_t)TICKS_DISTANCE(t0, TICKS_READ());
    if (changed) push_table();
    if (first_pending) {
        first_ticks = ticks;
        first_pending = false;
    }
    frame_ticks = ticks;
    frame_changed = (uint32_t)changed;
    frame_ordered = true;
}

static float ticks_us(float ticks) {
    return ticks * 1e6f / (float)TICKS_PER_SECOND;
}

static void alpha_finish_step(int step, int param) {
    int v = param / 1000;
    const AlphaVariant *av = &variants[v < ALPHAV_COUNT ? v : ALPHAV_SORTED];
    float n = acc_frames ? (float)acc_frames : 1.0f;
    int translucent = 0;
    for (int i = 0; i < table_count; i++) translucent += mesh_is_translucent(table[i].mesh);
    // The decal step draws the scene's own pillars, not the kind's table
    const int objects = v == ALPHAV_DECAL ? param % 1000 : table_count;
    FrameTimeStats ft;
    frametime_get(&ft, engine_frame_budget_ms());
    const RdpCounters *rdp = profiler_rdp_get();
    float objects_us = g_prof_on ? profiler_get()->avg_us[PROF_OBJECTS] : -1.0f;
    float sort_us = ticks_us(acc_ticks / n), sort_max_us = ticks_us((float)max_ticks);
    float sort_first_us = ticks_us((float)first_ticks);
    // The scene's order does not count what moved
    float reordered = v == ALPHAV_SCENE ? -1.0f : acc_changed / n;
    (void)step; (void)av; (void)objects; (void)translucent; (void)ft; (void)rdp; (void)objects_us;   // debugf: debug only
    (void)sort_us; (void)sort_max_us; (void)sort_first_us; (void)reordered;
    debugf("BENCH_ALPHA,%s,%d,%d,%d,%d,%d,%d,%d,%lu,%.1f,%.1f,%.1f,%.2f,%lu,%.0f,%.2f,%.2f\n",
           benchmark_kind_name(BENCH_ALPHA), step, param, objects, translucent, av->sorted, av->fog,
           av->orbit, (unsigned long)acc_frames, sort_us, sort_max_us, sort_first_us, reordered,
           (unsigned long)max_changed, objects_us, ft.cpu_avg_ms, rdp->available ? rdp->busy_ms : -1.0f);
}

// The run leaves the kind: its scene objects removed, fog off, the camera
// back, the meshes and the crate's slot freed
static void alpha_teardown(void) {
    atmosphere_set_fog_enabled(false);
    if (bench_scene) {
        remove_scene_objects(bench_scene);
        bench_scene->camera.elevation = cam_elevation;
        bench_scene->camera.distance = cam_distance;
        bench_scene->camera.target = cam_target;
        bench_scene->camera.dirty = true;
        bench_scene = NULL;
    }
    if (am) {
        for (int k = 0; k < ALPHA_TINTS; k++) {
            mesh_cleanup(&am->glass_box[k]);
            mesh_cleanup(&am->solid_box[k]);
            mesh_cleanup(&am->gem[k]);
        }
        mesh_cleanup(&am->tree_box);
        mesh_cleanup(&am->crate_box);
        mesh_cleanup(&am->panes);              // safe after a failed load: the mesh is empty
        free(am);
        am = NULL;
        panes_loaded = false;
    }
    if (crate_loaded) {
        // Frames still queued may load the crate's texels: the slot defers its
        // sprite until the RDP is past them (D43), no wait needed
        texture_free_slot(ALPHA_CRATE_SLOT);
        crate_loaded = false;
    }
    table_count = 0;
    step_param = -1;
}

static const char *alpha_describe(int param, int *value) {
    *value = param % 1000;
    int v = param / 1000;
    return v < ALPHAV_COUNT ? variants[v].desc : "%d objects";
}

const BenchKindOps bench_alpha_ops = {
    .build_steps = alpha_build_steps,
    .setup_step  = alpha_setup_step,
    .update      = alpha_update,
    .finish_step = alpha_finish_step,
    .teardown    = alpha_teardown,
    .describe    = alpha_describe,
    .draw        = alpha_draw,
};

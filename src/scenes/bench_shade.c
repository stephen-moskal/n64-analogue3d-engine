// Bench = Shade (ROADMAP_v2 Phase 3 S5): smooth (Gouraud) shading against
// flat, drawn by the benchmark scene's object loop (bench_kind.h).
// param = variant*1000 + objects.
//
// A flat variant and its smooth twin draw the same mesh: the flat one with
// the shading override at MESH_SHADING_FLAT (mesh.h), so only the shading
// differs. The sphere is smooth in mesh_defs.c; barrel.mesh has smooth sides
// and flat caps. rock.mesh (flat, a vertex per corner, 80 triangles) and
// boulder.mesh (smooth, shared vertices, 60 triangles in one group) are two
// rocks from Blender, not one geometry: a rough guide to what a rock costs
// authored either way, not a clean A/B. The boulder against itself drawn
// flat, at 64, is one: a small smooth object's fixed cost per draw.

#include <libdragon.h>
#include <stdio.h>
#include "bench_kind.h"
#include "viewer_scene.h"
#include "asset_view.h"
#include "../render/mesh_defs.h"
#include "../render/atmosphere.h"

enum {
    SHADEV_FLAT,                // spheres drawn flat (the override): lit per triangle, as before S5
    SHADEV_SMOOTH,              // the same spheres smooth: lit per vertex, the shade formats
    SHADEV_FOG_FLAT,            // ... with fog: the shade formats for both
    SHADEV_FOG_SMOOTH,
    SHADEV_POINTS_FLAT,         // ... with four point lights reaching every sphere
    SHADEV_POINTS_SMOOTH,
    SHADEV_BARREL_FLAT,         // barrel.mesh drawn flat
    SHADEV_BARREL,              // ... as authored: smooth sides, flat caps
    SHADEV_ROCK,                // rock.mesh: flat, a vertex per corner
    SHADEV_BOULDER,             // boulder.mesh: another rock, smooth, shared vertices
    SHADEV_WORLD,               // smooth spheres lit in world space (mesh_debug_set_world_light)
    SHADEV_WORLD_POINTS,        // ... with the point lights
    SHADEV_BOULDER_FLAT,        // boulder.mesh drawn flat: at 64, a small smooth object's
                                // fixed cost per draw (the lighting setup) against its flat twin
    SHADEV_COUNT
};

typedef struct {
    const char *desc;           // HUD format, one %d
    const char *file;           // rom:/meshes/ file, NULL: the sphere
    bool flat;                  // the override: everything flat
    bool fog;
    bool points;
    bool world;                 // world-space lighting forced
} ShadeVariant;

static const ShadeVariant variants[SHADEV_COUNT] = {
    [SHADEV_FLAT]         = {"%d spheres, flat",                 NULL, true,  false, false, false},
    [SHADEV_SMOOTH]       = {"%d spheres, smooth",               NULL, false, false, false, false},
    [SHADEV_FOG_FLAT]     = {"%d spheres, flat, fog",            NULL, true,  true,  false, false},
    [SHADEV_FOG_SMOOTH]   = {"%d spheres, smooth, fog",          NULL, false, true,  false, false},
    [SHADEV_POINTS_FLAT]  = {"%d spheres, flat, 4 points",       NULL, true,  false, true,  false},
    [SHADEV_POINTS_SMOOTH]= {"%d spheres, smooth, 4 points",     NULL, false, false, true,  false},
    [SHADEV_BARREL_FLAT]  = {"%d barrels, flat",                 "barrel.mesh", true,  false, false, false},
    [SHADEV_BARREL]       = {"%d barrels, as authored",          "barrel.mesh", false, false, false, false},
    [SHADEV_ROCK]         = {"%d rocks (flat)",                  "rock.mesh",    false, false, false, false},
    [SHADEV_BOULDER]      = {"%d boulders (smooth)",             "boulder.mesh", false, false, false, false},
    [SHADEV_WORLD]        = {"%d spheres, smooth, world space",  NULL, false, false, false, true},
    [SHADEV_WORLD_POINTS] = {"%d spheres, world space, 4 points", NULL, false, false, true, true},
    [SHADEV_BOULDER_FLAT] = {"%d boulders, flat",                "boulder.mesh", true,  false, false, false},
};

// A loaded mesh's scale: uniform, its bounding sphere 55 units in radius
// (Bench = Assets' size, half the grid spacing). Uniform, so it is lit in
// object space like the spheres.
#define SHADE_MESH_RADIUS 55.0f

// The point lights: every vertex of every sphere of the 64-object grid
// (corners at +-385) within each light's radius, so every light is lit at
// every vertex of the smooth spheres; dim sun and ambient, as Bench = Lights
#define SHADE_POINT_RADIUS 1000.0f

static const Mesh *step_mesh;           // drawn; NULL when its load failed
static AssetLoad   load;
static int         step_param = -1;
static char        step_desc[64];
static bool        hdr_printed;

static void shade_build_steps(void) {
    hdr_printed = false;
    // Interleaved so drift hits every variant alike; the world-space pair
    // next to its object-space twins at 64
    static const int n[] = {16, 32, 64};
    for (unsigned i = 0; i < sizeof(n) / sizeof(n[0]); i++) {
        for (int v = SHADEV_FLAT; v <= SHADEV_POINTS_SMOOTH; v++) bench_add_step(BENCH_SHADE, v * 1000 + n[i]);
        if (n[i] == 64) {
            bench_add_step(BENCH_SHADE, SHADEV_WORLD * 1000 + 64);
            bench_add_step(BENCH_SHADE, SHADEV_WORLD_POINTS * 1000 + 64);
        }
    }
    for (int v = SHADEV_BARREL_FLAT; v <= SHADEV_BOULDER; v++) bench_add_step(BENCH_SHADE, v * 1000 + 16);
    // 64 boulders as authored, then flat: one group of 32 vertices each, so
    // the smooth draw's fixed cost (lighting_vertex_setup(), outside the
    // pinned block: it may evict hot lines every draw) weighs most here
    bench_add_step(BENCH_SHADE, SHADEV_BOULDER * 1000 + 64);
    bench_add_step(BENCH_SHADE, SHADEV_BOULDER_FLAT * 1000 + 64);
}

static void set_points(Scene *scene) {
    LightConfig *L = &scene->lighting;
    static const vec3_t lp[4] = {{-200, 150, -200}, {200, 150, -200}, {-200, 150, 200}, {200, 150, 200}};
    static const float lc[4][3] = {{1.0f, 0.2f, 0.1f}, {0.1f, 1.0f, 0.2f}, {0.2f, 0.3f, 1.0f}, {1.0f, 1.0f, 0.2f}};
    for (int i = 0; i < 4 && i < MAX_POINT_LIGHTS; i++) {
        L->point_lights[i] = (PointLight){
            .position = lp[i], .color = {lc[i][0], lc[i][1], lc[i][2]},
            .intensity = 1.5f, .radius = SHADE_POINT_RADIUS, .active = true,
        };
    }
    L->point_light_count = 4;
    L->sun_intensity = 0.3f;
    L->ambient[0] = L->ambient[1] = L->ambient[2] = 0.1f;
}

static void shade_setup_step(Scene *scene, int param) {
    if (!hdr_printed) {
        debugf("BENCH_SHADE_HDR,kind,step,param,mesh,status,override,world,fog,points,verts,tris,groups,"
               "curved,materials,smooth,shading\n");
        hdr_printed = true;
    }
    int v = param / 1000;
    const ShadeVariant *sv = &variants[v < SHADEV_COUNT ? v : SHADEV_FLAT];
    step_param = param;

    // The switches in every step (bench_kind.h): the override, the space, fog
    mesh_set_shading_override(sv->flat ? MESH_SHADING_FLAT : MESH_SHADING_MATERIAL);
    mesh_debug_set_world_light(sv->world);
    if (sv->fog) {
        // Bench = Mesh's fog: every object partly fogged whatever the demo had
        // set (the scene restores the demo's fog on exit)
        atmosphere_set_fog_color(RGBA32(0x60, 0x70, 0x80, 0xFF));
        atmosphere_set_fog_near(600.0f);
        atmosphere_set_fog_far(2000.0f);
        atmosphere_set_fog_enabled(true);
    } else {
        atmosphere_set_fog_enabled(false);
    }
    if (sv->points) set_points(scene);

    viewer_free_mesh();
    vec3_t scale = BENCH_BOX_SCALE;
    if (sv->file) {
        // Loaded again every step after mesh_placement_reset() (viewer_load_mesh),
        // so it sits at the window's first colour every time
        const AssetSlot *s = viewer_load_mesh(sv->file, "BENCH_SHADE_TEX");
        load = s->load;
        step_mesh = (load.status == MESH_LOAD_OK && s->mesh.draw) ? &s->mesh : NULL;
        float k = step_mesh && step_mesh->bound_radius > 0.0f ? SHADE_MESH_RADIUS / step_mesh->bound_radius : 1.0f;
        scale = (vec3_t){k, k, k};
    } else {
        step_mesh = mesh_defs_get_sphere();
        load = (AssetLoad){.status = MESH_LOAD_OK, .file_bytes = -1, .heap_bytes = -1};
    }
    snprintf(step_desc, sizeof(step_desc), "%s%s", sv->desc, step_mesh ? "" : " (not loaded)");

    // A mesh that did not load: no instances, the step measures the empty scene
    int n = bench_layout_grid(step_mesh ? param % 1000 : 0);
    for (int i = 0; i < n; i++) bench_set_instance(i, step_mesh, scale);
}

// What the step drew: its mesh, the switches, and the materials' shading
static void shade_finish_step(int step, int param) {
    int v = param / 1000;
    const ShadeVariant *sv = &variants[v < SHADEV_COUNT ? v : SHADEV_FLAT];
    AssetCounts c = asset_counts(step_mesh);
    (void)sv; (void)c; (void)step;                     // debugf is compiled out in release
    debugf("BENCH_SHADE,%s,%d,%d,%s,%s,%s,%d,%d,%d,%d,%d,%d,%d,%d,%d,%s\n",
           benchmark_kind_name(BENCH_SHADE), step, param, sv->file ? sv->file : "builtin:sphere",
           sv->file ? mesh_load_status_name(load.status) : "builtin", sv->flat ? "all_flat" : "material",
           sv->world, sv->fog, sv->points ? 4 : 0, c.vertices, c.triangles, c.groups, c.curved,
           c.materials, c.smooth, c.materials ? c.shading : "-");
}

// The run leaves the kind: the override, the space and the fog back, the
// loaded mesh and its sprites freed
static void shade_teardown(void) {
    mesh_set_shading_override(MESH_SHADING_MATERIAL);
    mesh_debug_set_world_light(false);
    atmosphere_set_fog_enabled(false);
    viewer_free_mesh();
    step_mesh = NULL;
    step_param = -1;
}

static const char *shade_describe(int param, int *value) {
    *value = param % 1000;
    if (param == step_param) return step_desc;
    int v = param / 1000;
    return v < SHADEV_COUNT ? variants[v].desc : "%d objects";
}

const BenchKindOps bench_shade_ops = {
    .build_steps = shade_build_steps,
    .setup_step  = shade_setup_step,
    .finish_step = shade_finish_step,
    .teardown    = shade_teardown,
    .describe    = shade_describe,
};

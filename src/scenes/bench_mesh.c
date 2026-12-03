// Bench = Mesh (ROADMAP_v2 Phase 3 S1, S3): mesh_draw's costs, one variant
// per step, drawn by the benchmark scene's object loop (bench_kind.h).
// param = variant*1000 + objects.
//
// The flat reference: every step draws with the shading override at
// MESH_SHADING_FLAT (mesh.h), so the sphere, smooth since Phase 3 S5, is lit
// per triangle as when the golden RDP captures were recorded
// (docs/benchmarks/2026-09-25-p3-s3-mesh-rdplog-ares.csv). Smooth shading is
// Bench = Shade's (bench_shade.c).

#include <libdragon.h>
#include "bench_kind.h"
#include "../render/mesh_defs.h"
#include "../render/atmosphere.h"

enum {
    MESHV_PILLARS,              // flat pillars
    MESHV_PILLARS_UNSUBMITTED,  // ... transformed, culled and lit but not submitted
    MESHV_SPHERES,              // spheres: curved groups, lit per triangle (forced flat)
    MESHV_SPHERES_UNSUBMITTED,
    MESHV_MIX,                  // pillars, spheres and textured boxes in turn
    MESHV_MIX_FOG,              // ... with fog: the shade triangle formats
    MESHV_PILLARS_NO_REUSE,     // pillars, every corner transformed (no vertex reuse; S3)
    MESHV_SPHERES_NO_REUSE,
    MESHV_COUNT
};
static const char *const mesh_desc[MESHV_COUNT] = {
    "%d pillars", "%d pillars, not submitted", "%d spheres", "%d spheres, not submitted",
    "%d pillars, spheres, textured boxes", "%d pillars, spheres, boxes, fog",
    "%d pillars, no vertex reuse", "%d spheres, no vertex reuse",
};

static void mesh_build_steps(void) {
    // Interleaved so drift hits every variant alike. A variant minus its
    // unsubmitted twin is the cost of submitting the triangles
    // (mesh_debug_set_skip_submit); its no-reuse twin minus it is what the
    // vertex cache saves (mesh_debug_set_no_reuse); the two mixes run all
    // four triangle formats (the golden RDP captures)
    static const int n[] = {16, 32, 64};
    for (unsigned i = 0; i < sizeof(n) / sizeof(n[0]); i++)
        for (int v = 0; v < MESHV_COUNT; v++) bench_add_step(BENCH_MESH, v * 1000 + n[i]);
}

static void mesh_setup_step(Scene *scene, int param) {
    (void)scene;
    int v = param / 1000;
    int n = bench_layout_grid(param % 1000);
    bool spheres = v == MESHV_SPHERES || v == MESHV_SPHERES_UNSUBMITTED || v == MESHV_SPHERES_NO_REUSE;
    bool mix = v == MESHV_MIX || v == MESHV_MIX_FOG;
    const Mesh *sphere = mesh_defs_get_sphere();
    for (int i = 0; i < n; i++) {
        if (spheres || (mix && i % 3 == 1))
            bench_set_instance(i, sphere, BENCH_BOX_SCALE);
        else if (mix && i % 3 == 2)
            bench_set_instance(i, bench_tex_box(i % BENCH_TEX_BOXES), BENCH_BOX_SCALE);
    }
    mesh_set_shading_override(MESH_SHADING_FLAT);
    mesh_debug_set_skip_submit(v == MESHV_PILLARS_UNSUBMITTED || v == MESHV_SPHERES_UNSUBMITTED);
    mesh_debug_set_no_reuse(v == MESHV_PILLARS_NO_REUSE || v == MESHV_SPHERES_NO_REUSE);
    if (v == MESHV_MIX_FOG) {
        // Fixed fog, so every object is partly fogged whatever the demo had
        // set (the scene restores the demo's fog on exit)
        atmosphere_set_fog_color(RGBA32(0x60, 0x70, 0x80, 0xFF));
        atmosphere_set_fog_near(600.0f);
        atmosphere_set_fog_far(2000.0f);
        atmosphere_set_fog_enabled(true);
    } else {
        atmosphere_set_fog_enabled(false);
    }
}

// The switches, the override and the fog back when the run leaves the kind.
// (Before S12a the scene cleared them before every step instead, so a Mesh
// run, whose last step has no vertex reuse, left the demo without it.)
static void mesh_teardown(void) {
    mesh_set_shading_override(MESH_SHADING_MATERIAL);
    mesh_debug_set_skip_submit(false);
    mesh_debug_set_no_reuse(false);
    atmosphere_set_fog_enabled(false);
}

static const char *mesh_describe(int param, int *value) {
    *value = param % 1000;
    return mesh_desc[param / 1000];
}

const BenchKindOps bench_mesh_ops = {
    .build_steps = mesh_build_steps,
    .setup_step  = mesh_setup_step,
    .teardown    = mesh_teardown,
    .describe    = mesh_describe,
};

// Bench = Assets (ROADMAP_v2 Phase 3 S4): meshes loaded from rom:/meshes/
// against the C pillar in one ROM, drawn by the benchmark scene's object loop
// (bench_kind.h). param = variant*1000 + objects: variant 0 the C pillar,
// 1 rom:/meshes/pillar.mesh (at 16, 32 and 64 objects, interleaved with the
// C pillar), 2.. the other .mesh files at 16 objects: the ones measured since
// Phase 3 S4 at their S4 variants (2-8, so bench_compare.py keeps matching
// them), then any added since in name order. LOD levels (<name>_lod<k>.mesh,
// Bench = LOD's) are left out.
//
// Every step loads its mesh again after mesh_placement_reset(), so a loaded
// mesh sits at the window's first colour, where the scene's C pillar landed
// too (the BENCH_ASSET rows show both ranges), and each row has its own load
// time and heap. The file list and the loaded mesh are the viewer's
// (viewer_scene.h): the two scenes never run together.

#include <libdragon.h>
#include <string.h>
#include <stdio.h>
#include "bench_kind.h"
#include "viewer_scene.h"
#include "asset_view.h"
#include "../render/mesh_defs.h"
#include "../render/mesh_lod.h"

#define ASSETS_PILLAR      "pillar.mesh"
#define ASSETS_MAX_OTHERS  8          // files besides the pillar (steps: 6 + 8 = 14)
// The files of Phase 3 S4, in their variants' order (2, 3, ...): a file
// added later must not move them (bench_compare.py matches steps by param)
static const char *const s4_files[] = {
    "arch.mesh", "barrel.mesh", "crate.mesh", "platform.mesh", "pyramid.mesh", "rock.mesh", "sphere.mesh",
};
#define S4_FILES ((int)(sizeof(s4_files) / sizeof(s4_files[0])))
_Static_assert(S4_FILES <= ASSETS_MAX_OTHERS, "the S4 files must fit the variants");
// Scale of a mesh other than the pillar: uniform, its bounding sphere 55
// units in radius, half the grid spacing (110), so neighbours do not overlap.
// pillar.mesh gets the C pillar's BENCH_PILLAR_SCALE, so variants 0 and 1
// draw the same triangles.
#define ASSETS_RADIUS      55.0f

static const AssetList *files;        // scanned when the steps are built
static int           others[ASSETS_MAX_OTHERS];   // per variant from 2: its index in `files`, -1 none
static int           other_count;
static AssetLoad     load;            // of the step's mesh
static const Mesh   *step_mesh;       // drawn; NULL when its load failed
static int           step_param = -1;
static char          step_name[ASSET_NAME_MAX + 8];
static char          step_desc[ASSET_NAME_MAX + 40];
static bool          hdr_printed;

static void assets_build_steps(void) {
    files = viewer_scan_meshes();
    int skipped = 0, slots = S4_FILES;
    for (int v = 0; v < ASSETS_MAX_OTHERS; v++) others[v] = v < S4_FILES ? asset_list_find(files, s4_files[v]) : -1;
    for (int i = 0; i < files->count; i++) {
        const char *name = files->names[i];
        bool s4 = false;
        for (int k = 0; k < S4_FILES; k++) s4 = s4 || strcmp(name, s4_files[k]) == 0;
        if (s4 || strcmp(name, ASSETS_PILLAR) == 0) continue;
        if (mesh_lod_is_level_file(name) || slots >= ASSETS_MAX_OTHERS) skipped++;
        else others[slots++] = i;
    }
    other_count = 0;
    for (int v = 0; v < ASSETS_MAX_OTHERS; v++) other_count += others[v] >= 0;
    (void)skipped;
    debugf("BENCH_ASSET_LIST,files=%d,others=%d,skipped=%d,pillar=%s\n", files->count, other_count,
           skipped + files->dropped, asset_list_find(files, ASSETS_PILLAR) >= 0 ? "yes" : "no");
    hdr_printed = false;

    // The pair interleaved, so drift hits both alike
    static const int n[] = {16, 32, 64};
    for (unsigned i = 0; i < sizeof(n) / sizeof(n[0]); i++) {
        bench_add_step(BENCH_ASSETS, 0 * 1000 + n[i]);
        bench_add_step(BENCH_ASSETS, 1 * 1000 + n[i]);
    }
    for (int v = 0; v < ASSETS_MAX_OTHERS; v++)
        if (others[v] >= 0) bench_add_step(BENCH_ASSETS, (2 + v) * 1000 + 16);
}

// A HUD format with one %d: a file name with a '%' must not become a conversion
static void set_desc(const char *name, const char *note) {
    char safe[ASSET_NAME_MAX + 8];
    snprintf(safe, sizeof(safe), "%s", name);
    for (char *c = safe; *c; c++) if (*c == '%') *c = '_';
    snprintf(step_desc, sizeof(step_desc), "%%d x %s%s", safe, note);
}

static void assets_setup_step(Scene *scene, int param) {
    (void)scene;
    if (!hdr_printed) {
        debugf("BENCH_ASSET_HDR,kind,step,param,name,file_bytes,status,load_us,heap_bytes,verts,tris,"
               "groups,block_bytes,colour_lo,colour_hi,tex_heap,past_max,tex_missing,tex_size\n");
        hdr_printed = true;
    }
    int v = param / 1000;
    viewer_free_mesh();
    step_mesh = NULL;
    step_param = param;
    if (v == 0) {
        step_mesh = mesh_defs_get_pillar();
        load = (AssetLoad){.status = MESH_LOAD_OK, .file_bytes = -1, .heap_bytes = -1};
        snprintf(step_name, sizeof(step_name), "builtin:pillar");
        set_desc("C pillar", "");
    } else {
        const char *name = v == 1 ? ASSETS_PILLAR : files->names[others[v - 2]];
        const AssetSlot *s = viewer_load_mesh(name, "BENCH_ASSET_TEX");
        load = s->load;
        step_mesh = (load.status == MESH_LOAD_OK && s->mesh.draw) ? &s->mesh : NULL;
        snprintf(step_name, sizeof(step_name), "%s", name);
        set_desc(name, step_mesh ? "" : " (not loaded: nothing drawn)");
    }

    // A mesh that did not load: no instances, the step measures the empty scene
    int n = bench_layout_grid(step_mesh ? param % 1000 : 0);
    if (v == 0 || !step_mesh) return;                    // the grid's pillars as they are, or none
    vec3_t scale = BENCH_PILLAR_SCALE;
    if (v >= 2) {
        float s = step_mesh->bound_radius > 0.0f ? ASSETS_RADIUS / step_mesh->bound_radius : 1.0f;
        scale = (vec3_t){s, s, s};
    }
    for (int i = 0; i < n; i++) bench_set_instance(i, step_mesh, scale);
}

// colour_hi is the end colour wrapped into 0x0000-0x1FF0, or 0x2000 when the
// block covers every colour (8 KB or more: asset_view.h)
static void assets_finish_step(int step, int param) {
    AssetCounts c = asset_counts(step_mesh);
    AssetBlock b = asset_mesh_block(step_mesh);
    (void)c; (void)b; (void)step; (void)param;          // debugf is compiled out in release
    debugf("BENCH_ASSET,%s,%d,%d,%s,%d,%s,%lu,%d,%d,%d,%d,%d,0x%04lx,0x%04lx,%d,%d,%d,%d\n",
           benchmark_kind_name(BENCH_ASSETS), step, param, step_name, load.file_bytes,
           param / 1000 == 0 ? "builtin" : mesh_load_status_name(load.status),
           (unsigned long)load.load_us, load.heap_bytes, c.vertices, c.triangles, c.groups, b.bytes,
           (unsigned long)b.colour_lo, (unsigned long)b.colour_hi, load.tex_bytes, b.past_max,
           load.tex_missing, load.tex_size);
}

// The run leaves the kind: the loaded mesh and its sprites go
static void assets_teardown(void) {
    viewer_free_mesh();
    step_mesh = NULL;
    step_param = -1;
}

static const char *assets_describe(int param, int *value) {
    *value = param % 1000;
    return param == step_param ? step_desc : "%d objects";
}

const BenchKindOps bench_assets_ops = {
    .build_steps = assets_build_steps,
    .setup_step  = assets_setup_step,
    .finish_step = assets_finish_step,
    .teardown    = assets_teardown,
    .describe    = assets_describe,
};

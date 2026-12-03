// Bench = LOD (ROADMAP_v2 Phase 3 S10, docs/LOD.md): mesh levels of detail
// and animated point lights, drawn by the benchmark scene's object loop
// (bench_kind.h). param = variant*1000 + objects.
//
// The LOD steps draw a field of boulders (rom:/meshes/boulder*.mesh: 60, 30,
// 14 triangles) spread evenly over a disc around the scene's orbit, so the
// camera sees boulders from ~650 to ~2000 units away whatever the object
// count: LOD off (every boulder at level 0), on, and on with the global bias
// at 2 (coarser levels at half the distance), interleaved at 16, 32 and 64
// boulders; then the barrel chain off and on at 64, and 64 boulders again
// selected with the general mesh_lod_pick() instead of the precomputed bands
// (mesh_lod_bands: every boulder has the same size). The selection runs in
// the kind's update hook, after the frame-locked camera path moved, and
// rewrites the instance table's mesh pointers; the scene's pinned object
// loop draws whatever they point to.
//
// The light steps put 4 point lights over 16 or 32 pillars, animated
// (flicker, pulse, orbit, path; light_anim.h) or static at the same base
// values, so the difference is what the animation costs. Every light stays
// in range of every pillar, so the lighting work is the same in both. A last
// step animates the lights at 16 pillars and times the update a second time
// right after the first with no time passing (anim_warm_us: the same work
// with the code and the records in the caches); that second call stays out
// of the animated/static pairs, so their CPU compares a game's frame.
//
// A BENCH_LOD row per step: drawn triangles, objects per level, level
// switches over the measured frames, the selection's and the animation's
// time per frame. BENCH_LOD_CHAIN rows once per run: each level's file,
// load time, heap and geometry block.

#include <libdragon.h>
#include <math.h>
#include "bench_kind.h"
#include "asset_view.h"
#include "../render/mesh_lod.h"
#include "../render/mesh_defs.h"
#include "../render/light_anim.h"
#include "../debug/stats.h"

#define LOD_DIR         "rom:/meshes"
#define LOD_FIELD_R     1000.0f     // the field's disc around the orbit's target
#define LOD_BOULDER_S   100.0f      // boulder scale: bounding radius ~100
#define LOD_BARREL_S    82.0f       // barrel scale: bounding radius ~100 (its local radius is 1.22)
#define LOD_BIAS        2.0f
#define LOD_LIGHT_RADIUS 900.0f     // the light steps: every pillar of 32 in range of every light
#define LOD_MAX_OBJECTS 64

enum {
    LODV_OFF,           // the boulder field, every boulder at level 0
    LODV_ON,            // a level per boulder per frame, default ratios
    LODV_BIAS,          // ... with the bias at LOD_BIAS
    LODV_LIGHTS_ANIM,   // pillars under 4 animated point lights
    LODV_LIGHTS_STATIC, // ... the same lights at their base values
    LODV_BARREL_OFF,    // the barrel chain at level 0
    LODV_BARREL_ON,
    LODV_PICK,          // as LODV_ON, selected with the general mesh_lod_pick per object
    LODV_LIGHTS_WARM,   // as LODV_LIGHTS_ANIM, the update timed again with the caches warm
    LODV_COUNT
};
static const char *const lod_desc[LODV_COUNT] = {
    "%d boulders, LOD off", "%d boulders, LOD on", "%d boulders, LOD bias 2",
    "%d pillars, 4 animated lights", "%d pillars, 4 static lights",
    "%d barrels, LOD off", "%d barrels, LOD on", "%d boulders, LOD on, pick",
    "%d pillars, 4 lights, warm timing",
};

enum { CHAIN_BOULDER, CHAIN_BARREL, CHAIN_COUNT };
static const char *const chain_names[CHAIN_COUNT] = {"boulder", "barrel"};

static MeshLodChain *chains;             // [CHAIN_COUNT] on the heap while the run is in the kind (~7.8 KB)
static bool         chains_tried;        // load_chains ran this run (chains NULL then: no memory)

// The step
static int          step_variant;
static int          step_chain = -1;     // the field's chain (CHAIN_*), -1 in the light steps
static const MeshLOD *step_lod;          // NULL: no selection this step
static MeshLodBands step_bands;          // its switch points at the step's scale and bias
static float        step_bias;
static vec3_t       step_scale;
static int          step_objects;
static int8_t       level[LOD_MAX_OBJECTS];
static vec3_t       pos[LOD_MAX_OBJECTS];     // the instances' positions, for the selection
static LightAnim    anims[MAX_POINT_LIGHTS];
static int          anim_count;

// Over the measured frames
static uint32_t     frames, tri_frames;
static uint64_t     tris_sum;
static uint32_t     hist[MESH_LOD_MAX_LEVELS];
static uint32_t     switches;
static uint32_t     select_ticks, select_max, anim_ticks, anim_max, anim_warm_ticks;

static bool         hdr_printed;

static int heap_used(void) {
    heap_stats_t hs;
    sys_get_heap_stats(&hs);
    return hs.used;
}

static uint32_t ticks_us(uint32_t ticks) {
    return (uint32_t)((uint64_t)ticks * 1000000u / TICKS_PER_SECOND);
}

static void lod_build_steps(void) {
    // Interleaved so drift hits every variant alike
    static const int n[] = {16, 32, 64};
    for (unsigned i = 0; i < sizeof(n) / sizeof(n[0]); i++)
        for (int v = LODV_OFF; v <= LODV_BIAS; v++) bench_add_step(BENCH_LOD, v * 1000 + n[i]);
    bench_add_step(BENCH_LOD, LODV_BARREL_OFF * 1000 + 64);
    bench_add_step(BENCH_LOD, LODV_BARREL_ON * 1000 + 64);
    bench_add_step(BENCH_LOD, LODV_PICK * 1000 + 64);
    static const int p[] = {16, 32};
    for (unsigned i = 0; i < sizeof(p) / sizeof(p[0]); i++) {
        bench_add_step(BENCH_LOD, LODV_LIGHTS_ANIM * 1000 + p[i]);
        bench_add_step(BENCH_LOD, LODV_LIGHTS_STATIC * 1000 + p[i]);
    }
    bench_add_step(BENCH_LOD, LODV_LIGHTS_WARM * 1000 + 16);
    hdr_printed = false;
}

// Both chains once per run, placed from the window's first colour (D26) so
// their colours do not depend on what ran before; one row per level
static void load_chains(void) {
    chains_tried = true;                        // once per run, also when there is no memory
    debugf("BENCH_LOD_CHAIN_HDR,chain,level,status,file_bytes,load_us,heap_bytes,verts,tris,groups,"
           "block_bytes,colour_lo,colour_hi,past_max,ratio,radius\n");
    chains = malloc(sizeof(*chains) * CHAIN_COUNT);
    if (!chains) {                              // every field step measures the empty scene
        debugf("BENCH_LOD_CHAIN,-,0,nomem,-1,0,0,0,0,0,0,0x0000,0x0000,0,0,0\n");
        return;
    }
    mesh_placement_reset();
    for (int c = 0; c < CHAIN_COUNT; c++) {
        MeshLodChain *ch = &chains[c];
        mesh_lod_chain_begin(ch, chain_names[c], NULL);
        MeshLoadStatus st;
        for (;;) {
            int k = ch->lod.count;
            int heap0 = heap_used();
            uint32_t t0 = TICKS_READ();
            if (!mesh_lod_chain_load_next(ch, LOD_DIR, NULL, NULL, &st)) break;
            uint32_t us = ticks_us((uint32_t)TICKS_DISTANCE(t0, TICKS_READ()));
            int heap = heap_used() - heap0;
            const Mesh *m = k < ch->lod.count ? ch->lod.level[k] : NULL;
            AssetCounts n = asset_counts(m);
            AssetBlock b = asset_mesh_block(m);
            (void)us; (void)heap; (void)n; (void)b;     // debugf is compiled out in release
            debugf("BENCH_LOD_CHAIN,%s,%d,%s,%d,%lu,%d,%d,%d,%d,%d,0x%04lx,0x%04lx,%d,%.1f,%.3f\n",
                   chain_names[c], k, mesh_load_status_name(st), ch->file_bytes[k], (unsigned long)us, heap,
                   n.vertices, n.triangles, n.groups, b.bytes, (unsigned long)b.colour_lo,
                   (unsigned long)b.colour_hi, b.past_max, k > 0 ? ch->lod.ratio[k] : 0.0f, ch->lod.radius);
        }
        if (ch->lod.count == 0) debugf("BENCH_LOD_CHAIN,%s,0,missing,-1,0,0,0,0,0,0,0x0000,0x0000,0,0,0\n",
                                       chain_names[c]);
    }
    mesh_placement_trim();                      // the chains are loaded: the open geometry page gives back its rest
}

// Evenly over the disc at any count (a sunflower: the golden angle between
// neighbours), so 16 and 64 objects see the same spread of distances
static vec3_t field_pos(int i, int n) {
    float r = LOD_FIELD_R * sqrtf((i + 0.5f) / n);
    float a = i * 2.39996323f;
    return (vec3_t){r * sinf(a), 0.0f, r * cosf(a)};
}

static void light_setup(Scene *scene, int n, bool animate) {
    LightConfig *L = &scene->lighting;
    bench_layout_grid(n);
    static const vec3_t lp[4] = {{-200,120,-200},{200,120,-200},{-200,120,200},{200,120,200}};
    static const float lc[4][3] = {{1.0f,0.2f,0.1f},{0.1f,1.0f,0.2f},{0.2f,0.3f,1.0f},{1.0f,1.0f,0.2f}};
    for (int i = 0; i < 4; i++) {
        L->point_lights[i] = (PointLight){
            .position = lp[i], .color = {lc[i][0], lc[i][1], lc[i][2]},
            .intensity = 4.0f, .radius = LOD_LIGHT_RADIUS, .active = true,
        };
    }
    L->point_light_count = 4;
    L->sun_intensity = 0.3f;                    // as Bench = Lights: the point lights dominate
    L->ambient[0] = L->ambient[1] = L->ambient[2] = 0.1f;
    anim_count = 0;
    if (!animate) return;
    // One of each kind, every one in range of every pillar at any moment:
    // flicker and pulse around the static intensity, the orbit around the
    // static position, the path from it halfway to the centre
    anims[0] = light_anim_flicker(0, &L->point_lights[0], 3.0f, 5.0f, 0.04f, 10.0f, 0x5EED0001u);
    anims[1] = light_anim_pulse(1, &L->point_lights[1], 2.0f, 6.0f, 2.0f);
    anims[2] = light_anim_orbit(2, &L->point_lights[2], lp[2], 50.0f, 4.0f, 0.0f);
    anims[3] = light_anim_path(3, &L->point_lights[3], (vec3_t){100.0f, 120.0f, 100.0f}, 5.0f);
    anim_count = 4;
}

static void lod_setup_step(Scene *scene, int param) {
    if (!hdr_printed) {
        debugf("BENCH_LOD_HDR,kind,step,param,variant,chain,objects,levels,bias,tris,l0,l1,l2,l3,switches,"
               "select_us,select_max_us,anim_us,anim_max_us,lights,anim_warm_us\n");
        hdr_printed = true;
    }
    if (!chains_tried) load_chains();
    int v = param / 1000, n = param % 1000;
    if (n > LOD_MAX_OBJECTS) n = LOD_MAX_OBJECTS;
    step_variant = v;
    step_chain = -1;
    step_lod = NULL;
    step_bias = 1.0f;
    step_objects = 0;
    anim_count = 0;
    frames = tri_frames = 0;
    tris_sum = 0;
    switches = 0;
    select_ticks = select_max = anim_ticks = anim_max = anim_warm_ticks = 0;
    for (int k = 0; k < MESH_LOD_MAX_LEVELS; k++) hist[k] = 0;

    if (v == LODV_LIGHTS_ANIM || v == LODV_LIGHTS_STATIC || v == LODV_LIGHTS_WARM) {
        light_setup(scene, n, v != LODV_LIGHTS_STATIC);
        step_objects = n;
        return;
    }

    bool barrel = v == LODV_BARREL_OFF || v == LODV_BARREL_ON;
    if (!chains || chains[barrel ? CHAIN_BARREL : CHAIN_BOULDER].lod.count == 0) {
        bench_layout_grid(0);                   // not in the ROM (or no memory): the step measures the empty scene
        return;
    }
    step_chain = barrel ? CHAIN_BARREL : CHAIN_BOULDER;
    const MeshLOD *lod = &chains[step_chain].lod;
    float s = barrel ? LOD_BARREL_S : LOD_BOULDER_S;
    step_scale = (vec3_t){s, s, s};
    n = bench_layout_grid(n);
    step_objects = n;
    for (int i = 0; i < n; i++) {
        bench_set_instance(i, lod->level[0], step_scale);
        pos[i] = field_pos(i, n);
        bench_set_instance_pos(i, pos[i]);
        level[i] = -1;                          // the first pick has no hysteresis
    }
    if (v == LODV_ON || v == LODV_BIAS || v == LODV_BARREL_ON || v == LODV_PICK) {
        step_lod = lod;
        step_bias = v == LODV_BIAS ? LOD_BIAS : 1.0f;
        mesh_lod_bands(&step_bands, lod, &step_scale, step_bias);
    }
}

// Rare (a few switches per step): out of the selection loops
__attribute__((noinline)) static void set_level(int i, int l, bool measuring) {
    if (level[i] >= 0 && measuring) switches++;
    level[i] = (int8_t)l;
    bench_set_instance(i, step_lod->level[l], step_scale);
}

static void lod_update(Scene *scene, int step_frame) {
    bool measuring = step_frame >= BENCH_WARMUP_FRAMES;
    if (step_frame > BENCH_WARMUP_FRAMES) {     // the previous frame's, as the scene's BENCH row counts them
        tris_sum += stats_tris_total(stats_get());
        tri_frames++;
    }

    if (anim_count > 0) {
        // Frame-locked like the camera: the same lights at the same frame of every run
        uint32_t t0 = TICKS_READ();
        light_anim_update(anims, anim_count, scene->lighting.point_lights, MAX_POINT_LIGHTS, 1.0f / 60.0f);
        uint32_t t = (uint32_t)TICKS_DISTANCE(t0, TICKS_READ());
        uint32_t w = 0;
        if (step_variant == LODV_LIGHTS_WARM) {
            // Again with no time passing (the same lights): the same work with
            // the code and the records in the caches, so the row tells the
            // cache misses from the arithmetic
            uint32_t t1 = TICKS_READ();
            light_anim_update(anims, anim_count, scene->lighting.point_lights, MAX_POINT_LIGHTS, 0.0f);
            w = (uint32_t)TICKS_DISTANCE(t1, TICKS_READ());
        }
        if (measuring) {
            anim_ticks += t;
            anim_warm_ticks += w;
            if (t > anim_max) anim_max = t;
        }
    }

    if (step_lod) {
        // This frame's eye: the path moved the camera just before this hook,
        // and the scene rebuilds it only after the update (then it is clean)
        camera_update(&scene->camera);
        uint32_t t0 = TICKS_READ();
        if (step_variant == LODV_PICK) {
            // The general path: any scale per object, a call per object
            MeshLodEye eye = mesh_lod_eye(scene->camera.position, step_bias);
            for (int i = 0; i < step_objects; i++) {
                int l = mesh_lod_pick(step_lod, &eye, &pos[i], &step_scale, level[i]);
                if (l != level[i]) set_level(i, l, measuring);
            }
        } else {
            // Every boulder has the same size: the switch points are plain
            // squared distances (mesh_lod_bands), one subtraction per axis
            // and two compares per object
            vec3_t eye = mesh_lod_band_eye(&step_bands, scene->camera.position);
            for (int i = 0; i < step_objects; i++) {
                float dx = pos[i].x - eye.x, dy = pos[i].y - eye.y, dz = pos[i].z - eye.z;
                int l = mesh_lod_band_select(&step_bands, dx * dx + dy * dy + dz * dz, level[i]);
                if (l != level[i]) set_level(i, l, measuring);
            }
        }
        uint32_t t = (uint32_t)TICKS_DISTANCE(t0, TICKS_READ());
        if (measuring) {
            select_ticks += t;
            if (t > select_max) select_max = t;
        }
    }

    if (measuring) {
        frames++;
        if (step_chain >= 0)
            for (int i = 0; i < step_objects; i++) hist[step_lod ? level[i] : 0]++;
    }
}

static void lod_finish_step(int step, int param) {
    float f = frames ? (float)frames : 1.0f;
    float tris = tri_frames ? (float)tris_sum / tri_frames : 0.0f;
    const char *chain = step_chain >= 0 ? chain_names[step_chain] : "-";
    int levels = step_chain >= 0 ? chains[step_chain].lod.count : 0;
    (void)f; (void)tris; (void)step; (void)param; (void)chain; (void)levels;   // debugf is compiled out in release
    debugf("BENCH_LOD,%s,%d,%d,%d,%s,%d,%d,%.1f,%.0f,%.2f,%.2f,%.2f,%.2f,%lu,%.1f,%lu,%.1f,%lu,%d,%.1f\n",
           benchmark_kind_name(BENCH_LOD), step, param, step_variant, chain, step_objects, levels,
           step_bias, tris, hist[0] / f, hist[1] / f, hist[2] / f, hist[3] / f, (unsigned long)switches,
           ticks_us(select_ticks) / f, (unsigned long)ticks_us(select_max),
           ticks_us(anim_ticks) / f, (unsigned long)ticks_us(anim_max), anim_count, ticks_us(anim_warm_ticks) / f);
}

// The run leaves the kind: the chains go (the scene resets the lights and
// the instances before every step; the camera only moved along its path)
static void lod_teardown(void) {
    if (chains) {
        for (int c = 0; c < CHAIN_COUNT; c++) mesh_lod_chain_free(&chains[c]);
        free(chains);
        chains = NULL;
    }
    chains_tried = false;
    step_chain = -1;
    step_lod = NULL;
    anim_count = 0;
    step_objects = 0;
}

static const char *lod_describe(int param, int *value) {
    *value = param % 1000;
    int v = param / 1000;
    return v >= 0 && v < LODV_COUNT ? lod_desc[v] : "%d";
}

const BenchKindOps bench_lod_ops = {
    .build_steps = lod_build_steps,
    .setup_step  = lod_setup_step,
    .update      = lod_update,
    .finish_step = lod_finish_step,
    .teardown    = lod_teardown,
    .describe    = lod_describe,
};

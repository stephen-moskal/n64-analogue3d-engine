// Bench = Terrain (Phase 4 H1, docs/TERRAIN.md "Costs"): the height field's
// queries, rays and the walker on the console, run in the scene's update and
// not drawn, behind the benchmark scene's kind interface (bench_kind.h).
// Boot-only (make BENCH=1 BENCH_KIND=TERRAIN). param = variant*1000 + count.
//
// The field is the valley's (rom:/terrain/valley.hf: 97 x 105 samples one
// Blender unit apart, 81 posts and 4 boxes), loaded once per run (timed) and
// registered with the scene's collision world. Every frame of a step runs
// `count` operations at points spread over the valley's floor by a fixed
// sequence (the same every run); the measured frames are timed operation
// batch by batch. A BENCH_TERRAIN row per step: the operation, the count,
// microseconds per operation (mean and the slowest frame's mean), the
// frame's milliseconds of it, and what the operations found (hits, ground);
// a BENCH_TERRAIN_META row once per run: the load and the field's size.

// Only in a boot benchmark that runs it (benchmark_scene.h, BENCH_KIND_TERRAIN):
// any other build compiles this file to nothing
#include "benchmark_scene.h"

#if defined(ENGINE_BENCH_TERRAIN) && ENGINE_BENCH_TERRAIN

#include <libdragon.h>
#include <stdlib.h>
#include "bench_kind.h"
#include "../collision/heightfield.h"
#include "../collision/walker.h"

#define TERRAIN_PATH   "rom:/terrain/valley.hf"
#define TERRAIN_POINTS 1024             // the fixed sequence of points (a power of two)
#define TERRAIN_WALKERS 256
// Where the points fall: the valley's floor and its lower slopes, engine units
#define AREA_X0 (-1600.0f)
#define AREA_X1 1600.0f
#define AREA_Z0 (-5400.0f)
#define AREA_Z1 900.0f
#define RAY_ORIGIN_Y 900.0f             // above every point of the floor
#define RAY_SLANT_ABOVE 100.0f          // a slanted ray's start above the ground under it
#define WALK_STEP    4.8f               // a walker's step at 60 FPS: 4.5 Blender units a second

enum {
    TERRV_HEIGHT,       // heightfield_height()
    TERRV_SAMPLE,       // heightfield_sample(): height, normal, slope
    TERRV_RAY_DOWN,     // straight down from RAY_ORIGIN_Y, 2,000 long: the physics ground ray's shape
    TERRV_RAY_256,      // slanted rays, 256 long (about 4 cells)
    TERRV_RAY_1024,     // ... 1,024 (about 16 cells)
    TERRV_RAY_4096,     // ... 4,096 (about 64 cells): line of sight across the valley
    TERRV_WORLD_RAY,    // collision_raycast() down through the scene's world: the dispatch and the solids
    TERRV_SPHERE,       // heightfield_overlap_sphere(), radius 20, near the ground
    TERRV_WALKER,       // walker_move(): `count` walkers one step each, the valley's walker
    TERRV_COUNT
};
static const char *const terr_name[TERRV_COUNT] = {
    "height", "sample", "ray_down", "ray_256", "ray_1024", "ray_4096", "world_ray", "sphere", "walker",
};
static const char *const terr_desc[TERRV_COUNT] = {
    "%d height queries", "%d samples (height, normal)", "%d rays down", "%d rays of 256", "%d rays of 1024",
    "%d rays of 4096", "%d world raycasts down", "%d sphere tests", "%d walker steps",
};

static HeightField field;
static HeightFieldLoadStatus load_status;
static uint32_t load_us;
static Scene *bench_scene;              // whose collision world holds the field's collider
static int collider = -1;
#define PT 5                            // floats per point: x, z, a direction's x and z, the ground's height
static float *pts;                      // TERRAIN_POINTS x PT, heap, while the run is in the kind
static vec3_t *feet;                    // TERRAIN_WALKERS
static bool meta_printed, hdr_printed;

// The step
static int variant, count;
static uint32_t frames, ticks, max_ticks, found;
static uint32_t seq;

static const WalkerDef bench_walker = WALKER_DEF(.radius = 22.4f, .height = 115.0f, .max_slope = 0.78f);

static uint32_t ticks_us(uint32_t t) { return (uint32_t)((uint64_t)t * 1000000u / TICKS_PER_SECOND); }

// A fixed sequence (a linear congruential generator): the same points every run
static float next_unit(uint32_t *s) {
    *s = *s * 1664525u + 1013904223u;
    return (float)(*s >> 8) * (1.0f / 16777216.0f);
}

static void build_points(void) {
    uint32_t s = 20261205u;
    for (int k = 0; k < TERRAIN_POINTS; k++) {
        float *p = &pts[k * PT];
        p[0] = AREA_X0 + (AREA_X1 - AREA_X0) * next_unit(&s);
        p[1] = AREA_Z0 + (AREA_Z1 - AREA_Z0) * next_unit(&s);
        const float a = 6.2831853f * next_unit(&s);
        p[2] = cosf(a);
        p[3] = sinf(a);
        p[4] = 0.0f;
        heightfield_height(&field, p[0], p[1], &p[4]);
    }
}

static void terr_build_steps(void) {
    // Under 1000 each: the param is variant*1000 + count
    static const int counts[TERRV_COUNT] = {800, 800, 500, 200, 100, 50, 500, 500, 100};
    for (int v = 0; v < TERRV_COUNT; v++) bench_add_step(BENCH_TERRAIN, v * 1000 + counts[v]);
}

static void terr_setup_step(Scene *scene, int param) {
    variant = param / 1000;
    count = param % 1000;
    // Once per run: the field (timed), its collider in the scene's world (kept
    // across the steps: the scene does not empty its world between them), the points
    if (heightfield_is_empty(&field)) {
        const uint32_t t0 = TICKS_READ();
        load_status = heightfield_load(&field, TERRAIN_PATH);
        load_us = ticks_us(TICKS_DISTANCE(t0, TICKS_READ()));
    }
    if (collider < 0) {
        bench_scene = scene;
        collider = collision_add_heightfield(&scene->collision, &field, COLLISION_LAYER_ENV, COLLISION_LAYER_ALL, NULL);
    }
    if (!pts) {
        pts = malloc(sizeof(float) * PT * TERRAIN_POINTS);
        feet = malloc(sizeof(vec3_t) * TERRAIN_WALKERS);
        if (pts) build_points();
    }
    if (!meta_printed) {
        meta_printed = true;
        debugf("BENCH_TERRAIN_META,%s,status=%s,load_us=%lu,bytes=%u,cols=%u,rows=%u,posts=%u,boxes=%u\n",
               TERRAIN_PATH, heightfield_load_status_name(load_status), (unsigned long)load_us,
               (unsigned)heightfield_bytes(&field), field.cols, field.rows, field.post_count, field.box_count);
    }
    if (feet) {
        for (int k = 0; k < TERRAIN_WALKERS && pts; k++) feet[k] = (vec3_t){pts[k * PT], pts[k * PT + 4], pts[k * PT + 1]};
    }
    frames = ticks = max_ticks = found = 0;
    seq = 0;
}

// One frame's batch; returns what it found (hits, ground)
static uint32_t run_batch(Scene *scene) {
    uint32_t hits = 0;
    for (int n = 0; n < count; n++) {
        const float *p = &pts[(seq++ & (TERRAIN_POINTS - 1)) * PT];
        switch (variant) {
        case TERRV_HEIGHT: {
            float y;
            hits += heightfield_height(&field, p[0], p[1], &y);
            break;
        }
        case TERRV_SAMPLE: {
            HeightFieldSample s;
            hits += heightfield_sample(&field, p[0], p[1], &s);
            break;
        }
        case TERRV_RAY_DOWN:
        case TERRV_RAY_256:
        case TERRV_RAY_1024:
        case TERRV_RAY_4096: {
            // Slanted rays start RAY_SLANT_ABOVE over the ground and fall one
            // unit in twenty: on flat ground they would meet it after twenty
            // times that, so the short ones mostly cross their whole length
            // and the long ones meet the floor or a slope
            const float len = variant == TERRV_RAY_DOWN ? 2000.0f : variant == TERRV_RAY_256 ? 256.0f
                            : variant == TERRV_RAY_1024 ? 1024.0f : 4096.0f;
            Ray r = {{p[0], RAY_ORIGIN_Y, p[1]}, {0.0f, -1.0f, 0.0f}, len};
            if (variant != TERRV_RAY_DOWN) {
                r.origin.y = p[4] + RAY_SLANT_ABOVE;
                r.direction = (vec3_t){p[2] * 0.99875f, -0.04994f, p[3] * 0.99875f};
            }
            CollisionResult res;
            hits += heightfield_raycast(&field, &r, &res);
            break;
        }
        case TERRV_WORLD_RAY: {
            const Ray r = {{p[0], RAY_ORIGIN_Y, p[1]}, {0.0f, -1.0f, 0.0f}, 2000.0f};
            CollisionResult res;
            hits += collision_raycast(&scene->collision, &r, COLLISION_LAYER_ENV, &res);
            break;
        }
        case TERRV_SPHERE: {
            const ColliderSphere s = {{p[0], p[4] + 15.0f, p[1]}, 20.0f};
            hits += heightfield_overlap_sphere(&field, &s, NULL);
            break;
        }
        case TERRV_WALKER: {
            vec3_t *f = &feet[n % TERRAIN_WALKERS];
            WalkerResult r;
            hits += walker_move(&bench_walker, &scene->collision, *f, p[2] * WALK_STEP, p[3] * WALK_STEP, &r);
            *f = r.position;
            break;
        }
        }
    }
    return hits;
}

static void terr_update(Scene *scene, int step_frame) {
    if (!pts || !feet) return;
    const uint32_t t0 = TICKS_READ();
    const uint32_t hits = run_batch(scene);
    const uint32_t t = TICKS_DISTANCE(t0, TICKS_READ());
    if (step_frame < BENCH_WARMUP_FRAMES) return;
    frames++;
    ticks += t;
    if (t > max_ticks) max_ticks = t;
    found += hits;
}

static void terr_finish_step(int step, int param) {
    (void)step;
    if (!hdr_printed) {
        hdr_printed = true;
        debugf("BENCH_TERRAIN_HDR,param,op,count,frames,us_per_op,us_per_op_max_frame,ms_per_frame,found_pct\n");
    }
    const double ops = (double)frames * (double)count;
    const double us = (double)ticks_us(ticks);
    debugf("BENCH_TERRAIN,%d,%s,%d,%lu,%.3f,%.3f,%.3f,%.1f\n", param, terr_name[variant], count,
           (unsigned long)frames, ops > 0 ? us / ops : 0.0, count ? (double)ticks_us(max_ticks) / count : 0.0,
           frames ? us / frames / 1000.0 : 0.0, ops > 0 ? 100.0 * found / ops : 0.0);
    (void)ops;                          // debugf is compiled out in release
    (void)us;
    (void)terr_name;
}

static void terr_teardown(void) {
    // The collider before the field it points at
    if (bench_scene && collider >= 0) collision_remove(&bench_scene->collision, collider);
    collider = -1;
    bench_scene = NULL;
    heightfield_free(&field);
    free(pts);
    free(feet);
    pts = NULL;
    feet = NULL;
    meta_printed = false;
}

static const char *terr_describe(int param, int *value) {
    *value = param % 1000;
    const int v = param / 1000;
    return v >= 0 && v < TERRV_COUNT ? terr_desc[v] : "%d";
}

const BenchKindOps bench_terrain_ops = {
    .build_steps = terr_build_steps,
    .setup_step  = terr_setup_step,
    .update      = terr_update,
    .finish_step = terr_finish_step,
    .teardown    = terr_teardown,
    .describe    = terr_describe,
};

#endif // ENGINE_BENCH_TERRAIN

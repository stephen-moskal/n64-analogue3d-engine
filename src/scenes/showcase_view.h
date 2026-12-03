#ifndef SHOWCASE_VIEW_H
#define SHOWCASE_VIEW_H

/*
 * The Showcase scene's pure logic (Phase 3 S15, docs/SHOWCASE.md): what
 * stands where in the courtyard, the times of day, the named views and the
 * auto tour that holds each view, measures it and reports it, and the text
 * of its HUD lines and log rows. No libdragon calls: host-tested in
 * tests/host/test_showcase.c. The scene that loads, lights and draws all of
 * this is showcase_scene.c.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "../math/vec3.h"
#include "../render/floor.h"

#define SHOW_FLOOR_Y    FLOOR_Y
#define SHOW_FLOOR_HALF FLOOR_HALF_SIZE   // the floor grid's half size (floor.h)

// --- Meshes: rom:/meshes/<file>.mesh, then <file>_lod<k>.mesh while they exist ---

typedef enum {
    SHOW_MESH_RELIC,            // relic_cube: the six face sprites in a bronze frame
    SHOW_MESH_PEDESTAL,
    SHOW_MESH_COLUMN,           // + _lod1, _lod2
    SHOW_MESH_ARCH,
    SHOW_MESH_TORCH,
    SHOW_MESH_BARREL,           // + _lod1, _lod2
    SHOW_MESH_CRATE,
    SHOW_MESH_BOULDER,          // + _lod1, _lod2
    SHOW_MESH_PINE,             // + _lod1
    SHOW_MESH_COUNT
} ShowMeshId;

const char *show_mesh_file(int id);         // the file's base name, "" for an id out of range

// --- The courtyard ---

typedef enum { SHOW_SHADOW_NONE, SHOW_SHADOW_BLOB, SHOW_SHADOW_PROJECTED } ShowShadow;

typedef struct {
    uint8_t mesh;               // ShowMeshId
    uint8_t shadow;             // ShowShadow
    vec3_t  pos;                // world position of the mesh's origin
    vec3_t  scale;
    float   yaw;                // radians about Y
} ShowProp;

// Prop 0 is the relic: the scene moves it every frame (turn and bob) above
// the pedestal, prop 1. The point lights: 0 the relic's own, 1.. the
// torches' in the order the torches appear here, then the wisp's (a light
// circling the courtyard after dusk): 4 in all (MAX_POINT_LIGHTS).
#define SHOW_PROP_RELIC     0
#define SHOW_PROP_PEDESTAL  1
#define SHOW_PROP_COUNT     22
#define SHOW_TORCHES        2
#define SHOW_LIGHT_WISP     (1 + SHOW_TORCHES)
#define SHOW_LIGHTS         (SHOW_LIGHT_WISP + 1)
extern const ShowProp show_props[SHOW_PROP_COUNT];

// Where the relic hovers: its centre above the pedestal's top, `t` seconds in
// (a slow bob), and its turn about Y
vec3_t show_relic_position(float t);
float  show_relic_yaw(float t);
float  show_relic_tilt(float t);           // a small rock about X, radians

// The top of a torch prop: where its flame and its light are
vec3_t show_torch_top(const ShowProp *p);

// --- Times of day ---

typedef enum { SHOW_TIME_DAY, SHOW_TIME_SUNSET, SHOW_TIME_DUSK, SHOW_TIME_NIGHT, SHOW_TIME_COUNT } ShowTimeId;

typedef struct {
    const char *name;
    int   atmosphere;           // AtmospherePresetID: fog, sky bands, background
    int   grade;                // GradeId
    float fog_near, fog_far;    // over the preset's: the courtyard stays readable
    float sun_dir[3];           // toward the sun (or the moon), not normalised
    float sun_color[3];
    float sun_intensity;
    float ambient[3];
    float shadow_darkness;
    bool  torches;              // the torches burn: flames and flickering lights
    bool  wisp;                 // the wisp circles the courtyard: a light and its motes
    float glow_min, glow_max;   // the relic's light, pulsing between the two
} ShowTime;

// The point lights a time of day lights (0..count-1 of the order above)
int show_time_lights(const ShowTime *t);

const ShowTime *show_time(int id);         // wraps: any int is a time

// --- Views ---

enum {
    SHOW_VIEW_TINT     = 1 << 0,    // LOD tint on while the tour holds the view
    SHOW_VIEW_FLAT     = 1 << 1,    // every smooth material drawn flat (mesh_set_shading_override)
    SHOW_VIEW_ADDITIVE = 1 << 2,    // the particles blend additively (the default is alpha)
};

typedef struct {
    const char *name;           // log rows and picture labels: no spaces or commas, at most 14 characters
    float   azimuth, elevation, distance;  // the orbit camera around the relic
    float   target_y;           // the height it looks at
    float   orbit;              // radians per second while the tour holds it (0: still)
    uint8_t time;               // ShowTimeId
    uint8_t flags;
} ShowView;

#define SHOW_VIEW_COUNT 10
const ShowView *show_view(int i);          // wraps

// An orbit camera around the relic: azimuth, elevation, distance, look-at height
typedef struct { float az, el, dist, ty; } ShowPose;

// A view's camera `frames` frames into it, orbiting at the view's rate
// (frame-locked: the same path on every run whatever the frame rate)
ShowPose show_view_pose(const ShowView *v, int frames);

// From one pose to another, t in [0, 1] (smoothstep eased; the azimuth the
// short way round, the result's azimuth wrapped into [0, 2 pi))
ShowPose show_glide_pose(const ShowPose *from, const ShowPose *to, float t);

// The tour's camera `frames` frames after it entered view v from pose
// `from`: a glide over SHOW_GLIDE_FRAMES onto the view's path, then the path
#define SHOW_GLIDE_FRAMES 40
ShowPose show_tour_pose(const ShowPose *from, const ShowView *v, int frames);

// From angle a to angle b the short way round, t in [0, 1] (smoothstep eased)
float show_angle_glide(float a, float b, float t);
float show_glide(float a, float b, float t);

// --- The auto tour ---
// Each view: SETTLE frames on screen unmeasured, MEASURE frames measured,
// then its row and its picture. At boot (make SHOWCASE=1) the tour first
// waits until BOOT_SETTLE seconds after reset (D32: the console runs slower
// for the first seconds).

#define SHOW_SETTLE_FRAMES   60
#define SHOW_MEASURE_FRAMES  240     // frametime.h keeps 256
#define SHOW_BOOT_SETTLE_S   15

typedef enum {
    SHOW_TOUR_OFF,              // interactive
    SHOW_TOUR_WAIT,             // the boot settle: the first view shows, nothing is measured
    SHOW_TOUR_SETTLE,
    SHOW_TOUR_MEASURE,
    SHOW_TOUR_SHOT,             // the view was reported this frame
} ShowTourPhase;

// What the scene does in a frame, one or more of
enum {
    SHOW_EV_VIEW    = 1 << 0,   // apply view `view` (camera, time of day, flags)
    SHOW_EV_MEASURE = 1 << 1,   // the measurement starts with this frame: reset the counters
    SHOW_EV_SAMPLE  = 1 << 2,   // the frame before was measured: add its counters
    SHOW_EV_REPORT  = 1 << 3,   // after the sample: the view's row, then its picture
    SHOW_EV_END     = 1 << 4,   // the pass is over (after the last view's report)
};

typedef struct {
    ShowTourPhase phase;
    int  view;                  // the view shown (and measured, and reported)
    int  frame;                 // frames into the phase
    int  views;
    int  settle_frames, measure_frames;
    bool wait_boot;             // the first view waits for `settled`
    bool loop;                  // after the last view: the first again (else the tour ends)
    int  passes;                // complete passes
} ShowTour;

// Starts at view 0. wait_boot: hold it until show_tour_frame() is told the
// boot settle is over.
void show_tour_start(ShowTour *t, int views, bool wait_boot, bool loop);
void show_tour_stop(ShowTour *t);
static inline bool show_tour_on(const ShowTour *t) { return t->phase != SHOW_TOUR_OFF; }
// Once per frame, in the scene's update. settled: the boot settle is over.
// Returns SHOW_EV_* bits.
unsigned show_tour_frame(ShowTour *t, bool settled);

// --- Measurement: the counters of one view's measured frames ---

typedef struct {
    uint32_t frames;
    uint64_t tris, mesh_tris, floor_tris, shadow_tris, particle_tris;
    uint64_t mesh_draws, mesh_culled, particles;
    uint64_t levels[4];         // props with levels of detail, per level (MESH_LOD_MAX_LEVELS); the scene adds them
} ShowMeasure;

static inline void show_measure_reset(ShowMeasure *m) { *m = (ShowMeasure){0}; }
void  show_measure_add(ShowMeasure *m, uint32_t tris, uint32_t mesh_tris, uint32_t floor_tris,
                       uint32_t shadow_tris, uint32_t particle_tris, uint32_t mesh_draws,
                       uint32_t mesh_culled, uint32_t particles);
float show_measure_avg(const ShowMeasure *m, uint64_t sum);

// --- Text ---
// HUD lines fit a cached UI slot (UI_SLOT_TEXT - 1 = 39 characters) at the
// largest values they can show (the host tests check it).

#define SHOW_HUD_CHARS 39

void show_hud_title(char *buf, size_t n, int time);
// view < 0: the free camera; flags: SHOW_VIEW_* in effect (tint, flat shading,
// additive particles), shown as TINT, FLAT, ADD
void show_hud_view(char *buf, size_t n, int view, bool tour, unsigned flags);
void show_hud_perf(char *buf, size_t n, float fps, float cpu_ms, int tris, int draws);

// The SHOW row of one view (no newline) and its header
extern const char SHOW_HDR[];
typedef struct {
    int   index;
    const char *name;
    int   frames;
    float fps, cpu_avg_ms, cpu_max_ms;
    float tris, mesh_draws;
    int   point_lights;
    float particles;
    int   heap_kb;
} ShowRow;
int show_format_row(char *buf, size_t n, const ShowRow *r);

// The SHOW_DETAIL row of one view (no newline) and its header: the triangles
// by source, the LOD levels, the profiler's slots
extern const char SHOW_DETAIL_HDR[];
#define SHOW_DETAIL_SLOTS 8     // update, draw, objects, floor, shadows, sky, particles, hud (us)
typedef struct {
    int   index;
    const char *name, *time;
    unsigned flags;             // SHOW_VIEW_* in effect
    float mesh_tris, floor_tris, shadow_tris, particle_tris, culled_draws;
    float levels[3];            // props at level 0, 1, 2
    float slot_us[SHOW_DETAIL_SLOTS];
    int   late;
    float rdp_busy_ms;
} ShowDetail;
int show_format_detail(char *buf, size_t n, const ShowDetail *d);

#endif

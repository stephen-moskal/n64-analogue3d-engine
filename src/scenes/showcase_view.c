#include "showcase_view.h"
#include <stdio.h>
#include <math.h>
#include "../render/atmosphere.h"
#include "../render/postfx_grade.h"

// The Showcase's pure logic (showcase_view.h, docs/SHOWCASE.md)

// --- Meshes ---

static const char *const mesh_files[SHOW_MESH_COUNT] = {
    [SHOW_MESH_RELIC]    = "relic_cube",
    [SHOW_MESH_PEDESTAL] = "pedestal",
    [SHOW_MESH_COLUMN]   = "column",
    [SHOW_MESH_ARCH]     = "arch",
    [SHOW_MESH_TORCH]    = "torch",
    [SHOW_MESH_BARREL]   = "barrel",
    [SHOW_MESH_CRATE]    = "crate",
    [SHOW_MESH_BOULDER]  = "boulder",
    [SHOW_MESH_PINE]     = "pine",
};

const char *show_mesh_file(int id) {
    return id >= 0 && id < SHOW_MESH_COUNT ? mesh_files[id] : "";
}

// --- The courtyard ---
// Every mesh fits a +-1 box; the transform gives it its size. A mesh standing
// on the floor has its origin `base` of its own units above it (the lowest
// vertex: 1 for most, the pedestal's 0.9); the boulders sink like the demo's.
// Every scale is uniform: smooth materials are lit in object space only then
// (Phase 3 S5, RENDERING.md; a stretched prop lights in world space, ~38 %
// more time on smooth meshes), so the props keep their Blender proportions.

#define STAND(base, sy)   (SHOW_FLOOR_Y + (base) * (sy))
#define SUNK(s)           (SHOW_FLOOR_Y + 0.55f * (s))
#define UNIFORM(s)        {(s), (s), (s)}

// The pedestal: three tiers 0.9 of its units tall, its top at its origin
#define PEDESTAL_S        80.0f
#define PEDESTAL_TOP      STAND(0.9f, PEDESTAL_S)
#define RELIC_SCALE       34.0f
#define RELIC_HOVER       14.0f      // the gap between the pedestal and the relic's lowest point
#define RELIC_BOB         5.0f
#define RELIC_BOB_PERIOD  3.2f
#define RELIC_TURN        0.45f      // radians per second
#define RELIC_TILT        0.10f
#define RELIC_TILT_PERIOD 5.3f

// Four columns on the corners of a square (radius 300, at 45, 135, 225 and
// 315 degrees from +Z towards +X, the default camera's side), a torch either
// side of the relic, the gate on the -Z side, the stores to the left, rocks
// to the right, pines at the floor's edge. 22 props, as many as the draw
// table holds (showcase_scene.c): each is a mesh_draw with a cost of its
// own besides its triangles (a 14-triangle boulder level took ~0.28 ms in
// ares), and a first layout of 27 with the first, heavier column and torch
// needed 21-28 ms of CPU in ares, over the 22 ms that stand for the
// console's 13 (docs/SHOWCASE.md).
#define COLUMN_SCALE      UNIFORM(110.0f)
#define COLUMN_Y          STAND(1.0f, 110.0f)
#define TORCH_SCALE       UNIFORM(50.0f)
#define TORCH_Y           STAND(1.0f, 50.0f)
#define PINE(x, z, s, yaw) {SHOW_MESH_PINE, SHOW_SHADOW_NONE, {(x), STAND(1.0f, (s)), (z)}, UNIFORM(s), (yaw)}

const ShowProp show_props[SHOW_PROP_COUNT] = {
    // The relic and its pedestal
    {SHOW_MESH_RELIC,    SHOW_SHADOW_PROJECTED, {0.0f, 0.0f, 0.0f}, UNIFORM(RELIC_SCALE), 0.0f},
    {SHOW_MESH_PEDESTAL, SHOW_SHADOW_NONE, {0.0f, PEDESTAL_TOP, 0.0f}, UNIFORM(PEDESTAL_S), 0.0f},
    // Columns
    {SHOW_MESH_COLUMN, SHOW_SHADOW_NONE, { 212.1f, COLUMN_Y,  212.1f}, COLUMN_SCALE, 0.79f},
    {SHOW_MESH_COLUMN, SHOW_SHADOW_NONE, { 212.1f, COLUMN_Y, -212.1f}, COLUMN_SCALE, 2.36f},
    {SHOW_MESH_COLUMN, SHOW_SHADOW_NONE, {-212.1f, COLUMN_Y, -212.1f}, COLUMN_SCALE, 3.93f},
    {SHOW_MESH_COLUMN, SHOW_SHADOW_NONE, {-212.1f, COLUMN_Y,  212.1f}, COLUMN_SCALE, 5.50f},
    // The gate
    {SHOW_MESH_ARCH, SHOW_SHADOW_NONE, {0.0f, STAND(1.0f, 120.0f), -430.0f}, UNIFORM(120.0f), 0.0f},
    // Torches (point lights 1 and 2, in this order)
    {SHOW_MESH_TORCH, SHOW_SHADOW_NONE, { 150.0f, TORCH_Y, 30.0f}, TORCH_SCALE, 0.3f},
    {SHOW_MESH_TORCH, SHOW_SHADOW_NONE, {-150.0f, TORCH_Y, 30.0f}, TORCH_SCALE, 2.0f},
    // Stores on the left: three barrels, a crate with another on it
    {SHOW_MESH_BARREL, SHOW_SHADOW_NONE, {-270.0f, STAND(1.0f, 28.0f), 140.0f}, UNIFORM(28.0f), 0.4f},
    {SHOW_MESH_BARREL, SHOW_SHADOW_NONE, {-318.0f, STAND(1.0f, 28.0f), 118.0f}, UNIFORM(28.0f), 1.9f},
    {SHOW_MESH_BARREL, SHOW_SHADOW_NONE, {-292.0f, STAND(1.0f, 28.0f), 186.0f}, UNIFORM(28.0f), 3.1f},
    {SHOW_MESH_CRATE,  SHOW_SHADOW_NONE, {-330.0f, STAND(1.0f, 24.0f), -120.0f}, UNIFORM(24.0f), 0.3f},
    {SHOW_MESH_CRATE,  SHOW_SHADOW_NONE, {-326.0f, STAND(3.0f, 24.0f), -116.0f}, UNIFORM(24.0f), 0.9f},
    // Rocks on the right
    {SHOW_MESH_BOULDER, SHOW_SHADOW_NONE, {320.0f, SUNK(48.0f),  120.0f}, UNIFORM(48.0f), 0.7f},
    {SHOW_MESH_BOULDER, SHOW_SHADOW_NONE, {255.0f, SUNK(56.0f), -330.0f}, UNIFORM(56.0f), 4.4f},
    {SHOW_MESH_BOULDER, SHOW_SHADOW_NONE, {372.0f, SUNK(36.0f), -112.0f}, UNIFORM(36.0f), 2.6f},
    // Pines at the edges
    PINE(-425.0f, -340.0f, 110.0f, 0.2f),
    PINE( 425.0f, -330.0f, 115.0f, 5.0f),
    PINE(-435.0f,  250.0f, 100.0f, 1.4f),
    PINE( 435.0f,  260.0f, 100.0f, 0.9f),
    PINE(-265.0f, -455.0f, 105.0f, 2.9f),
};

// The scene calls these once per frame (libm is fine off the render path)
static float wave(float t, float period) {
    return sinf(t * (6.2831853f / period));
}

vec3_t show_relic_position(float t) {
    float y = PEDESTAL_TOP + RELIC_HOVER + RELIC_SCALE + RELIC_BOB * wave(t, RELIC_BOB_PERIOD);
    return (vec3_t){0.0f, y, 0.0f};
}

float show_relic_yaw(float t) {
    return fmodf(t * RELIC_TURN, 6.2831853f);
}

float show_relic_tilt(float t) {
    return RELIC_TILT * wave(t, RELIC_TILT_PERIOD);
}

vec3_t show_torch_top(const ShowProp *p) {
    return (vec3_t){p->pos.x, p->pos.y + p->scale.y, p->pos.z};
}

// --- Times of day ---
// Each is an atmosphere preset (fog colour, sky bands, panorama haze) and its
// grade, with the light set for the courtyard rather than taken from the
// preset's hint: the hints' night is too dark to see the props by. The fog
// starts later than the presets' so the gate and the pines stay in sight.

static const ShowTime times[SHOW_TIME_COUNT] = {
    [SHOW_TIME_DAY] = {
        .name = "Day", .atmosphere = ATMOSPHERE_CLEAR_DAY, .grade = GRADE_OFF,
        .fog_near = 650.0f, .fog_far = 1800.0f,
        .sun_dir = {0.55f, 0.80f, 0.45f}, .sun_color = {1.00f, 0.95f, 0.85f}, .sun_intensity = 1.0f,
        .ambient = {0.30f, 0.30f, 0.34f}, .shadow_darkness = 0.55f,
        .torches = false, .wisp = false, .glow_min = 0.25f, .glow_max = 0.6f,
    },
    [SHOW_TIME_SUNSET] = {
        .name = "Sunset", .atmosphere = ATMOSPHERE_SUNSET, .grade = GRADE_WARM,
        .fog_near = 600.0f, .fog_far = 1700.0f,
        .sun_dir = {-0.75f, 0.38f, 0.55f}, .sun_color = {1.00f, 0.62f, 0.32f}, .sun_intensity = 0.9f,
        .ambient = {0.22f, 0.15f, 0.16f}, .shadow_darkness = 0.50f,
        .torches = true, .wisp = false, .glow_min = 0.8f, .glow_max = 1.6f,
    },
    [SHOW_TIME_DUSK] = {
        .name = "Dusk", .atmosphere = ATMOSPHERE_DUSK, .grade = GRADE_DUSK,
        .fog_near = 500.0f, .fog_far = 1500.0f,
        .sun_dir = {0.65f, 0.30f, -0.70f}, .sun_color = {0.65f, 0.45f, 0.80f}, .sun_intensity = 0.5f,
        .ambient = {0.13f, 0.11f, 0.20f}, .shadow_darkness = 0.35f,
        .torches = true, .wisp = true, .glow_min = 0.8f, .glow_max = 1.5f,
    },
    [SHOW_TIME_NIGHT] = {
        .name = "Night", .atmosphere = ATMOSPHERE_NIGHT, .grade = GRADE_NIGHT,
        .fog_near = 500.0f, .fog_far = 1600.0f,
        .sun_dir = {0.30f, 0.85f, 0.45f}, .sun_color = {0.50f, 0.60f, 0.95f}, .sun_intensity = 0.35f,
        .ambient = {0.08f, 0.08f, 0.15f}, .shadow_darkness = 0.30f,
        .torches = true, .wisp = true, .glow_min = 0.9f, .glow_max = 1.7f,
    },
};

static int wrap(int i, int n) {
    return ((i % n) + n) % n;
}

const ShowTime *show_time(int id) {
    return &times[wrap(id, SHOW_TIME_COUNT)];
}

// The lights are lit in their order: the relic's, the torches', the wisp's
// (which needs the torches lit before it)
int show_time_lights(const ShowTime *t) {
    if (t->wisp && t->torches) return SHOW_LIGHTS;
    return t->torches ? 1 + SHOW_TORCHES : 1;
}

// --- Views ---
// The tour's order is a story: the courtyard by day, the relic up close, the
// whole place (and its levels of detail), then the light going down. The
// hero view is held twice, smooth and then flat: its two rows are what smooth
// shading costs or saves in this scene. The last view is relic_night again
// with the particles additive: one run gives both blends' pictures and rows.

static const ShowView views[SHOW_VIEW_COUNT] = {
    {"hero",           0.00f, 0.24f,  640.0f,   0.0f, 0.00f, SHOW_TIME_DAY,    0},
    {"hero_flat",      0.00f, 0.24f,  640.0f,   0.0f, 0.00f, SHOW_TIME_DAY,    SHOW_VIEW_FLAT},
    {"relic",          0.60f, 0.18f,  230.0f,   8.0f, 0.10f, SHOW_TIME_DAY,    0},
    {"courtyard",      0.90f, 0.55f, 1000.0f, -20.0f, 0.06f, SHOW_TIME_DAY,    0},
    {"lod_tint",      -2.30f, 0.32f, 1150.0f, -20.0f, 0.06f, SHOW_TIME_DAY,    SHOW_VIEW_TINT},
    {"gate_sunset",    3.14f, 0.16f,  720.0f,   0.0f, 0.00f, SHOW_TIME_SUNSET, 0},
    {"torches_dusk",  -0.30f, 0.22f,  400.0f,   0.0f, 0.00f, SHOW_TIME_DUSK,   0},
    {"relic_night",    0.25f, 0.16f,  320.0f,   0.0f, 0.12f, SHOW_TIME_NIGHT,  0},
    {"night_wide",     1.30f, 0.60f,  950.0f, -20.0f, 0.05f, SHOW_TIME_NIGHT,  0},
    {"relic_additive", 0.25f, 0.16f,  320.0f,   0.0f, 0.12f, SHOW_TIME_NIGHT,  SHOW_VIEW_ADDITIVE},
};

const ShowView *show_view(int i) {
    return &views[wrap(i, SHOW_VIEW_COUNT)];
}

ShowPose show_view_pose(const ShowView *v, int frames) {
    return (ShowPose){v->azimuth + v->orbit * (float)frames * (1.0f / 60.0f), v->elevation, v->distance,
                      v->target_y};
}

static float smooth(float t) {
    if (t <= 0.0f) return 0.0f;
    if (t >= 1.0f) return 1.0f;
    return t * t * (3.0f - 2.0f * t);
}

float show_glide(float a, float b, float t) {
    return a + (b - a) * smooth(t);
}

float show_angle_glide(float a, float b, float t) {
    const float two_pi = 6.2831853f;
    float d = fmodf(b - a, two_pi);
    if (d > 3.14159265f) d -= two_pi;
    if (d < -3.14159265f) d += two_pi;
    return a + d * smooth(t);
}

ShowPose show_glide_pose(const ShowPose *from, const ShowPose *to, float t) {
    return (ShowPose){fmodf(show_angle_glide(from->az, to->az, t) + 12.566371f, 6.2831853f),
                      show_glide(from->el, to->el, t), show_glide(from->dist, to->dist, t),
                      show_glide(from->ty, to->ty, t)};
}

ShowPose show_tour_pose(const ShowPose *from, const ShowView *v, int frames) {
    ShowPose to = show_view_pose(v, frames);
    return show_glide_pose(from, &to, (float)frames / SHOW_GLIDE_FRAMES);
}

// --- The auto tour ---

void show_tour_start(ShowTour *t, int views_n, bool wait_boot, bool loop) {
    *t = (ShowTour){
        .phase = views_n > 0 ? SHOW_TOUR_WAIT : SHOW_TOUR_OFF,
        .views = views_n,
        .settle_frames = SHOW_SETTLE_FRAMES,
        .measure_frames = SHOW_MEASURE_FRAMES,
        .wait_boot = wait_boot,
        .loop = loop,
    };
}

void show_tour_stop(ShowTour *t) {
    t->phase = SHOW_TOUR_OFF;
    t->frame = 0;
}

unsigned show_tour_frame(ShowTour *t, bool settled) {
    switch (t->phase) {
    case SHOW_TOUR_OFF:
        return 0;
    case SHOW_TOUR_WAIT:
        if (t->wait_boot && !settled) return 0;
        t->phase = SHOW_TOUR_SETTLE;
        t->frame = 0;
        return SHOW_EV_VIEW;
    case SHOW_TOUR_SETTLE:
        if (++t->frame < t->settle_frames) return 0;
        t->phase = SHOW_TOUR_MEASURE;
        t->frame = 0;
        return SHOW_EV_MEASURE;
    case SHOW_TOUR_MEASURE:
        // The counters of a frame are complete in the next frame's update:
        // samples 1..N are the frames drawn from the MEASURE frame on
        if (++t->frame < t->measure_frames) return SHOW_EV_SAMPLE;
        t->phase = SHOW_TOUR_SHOT;
        t->frame = 0;
        return SHOW_EV_SAMPLE | SHOW_EV_REPORT;
    case SHOW_TOUR_SHOT:
        // A frame of its own: the picture was taken in the report's update
        // and stalled it, so the next view starts after the stall
        t->frame = 0;
        if (t->view + 1 < t->views) {
            t->view++;
            t->phase = SHOW_TOUR_SETTLE;
            return SHOW_EV_VIEW;
        }
        t->passes++;
        if (!t->loop) {
            t->phase = SHOW_TOUR_OFF;
            return SHOW_EV_END;
        }
        t->view = 0;
        t->phase = SHOW_TOUR_SETTLE;
        return SHOW_EV_END | SHOW_EV_VIEW;
    }
    return 0;
}

// --- Measurement ---

void show_measure_add(ShowMeasure *m, uint32_t tris, uint32_t mesh_tris, uint32_t floor_tris,
                      uint32_t shadow_tris, uint32_t particle_tris, uint32_t mesh_draws,
                      uint32_t mesh_culled, uint32_t particles) {
    m->frames++;
    m->tris += tris;
    m->mesh_tris += mesh_tris;
    m->floor_tris += floor_tris;
    m->shadow_tris += shadow_tris;
    m->particle_tris += particle_tris;
    m->mesh_draws += mesh_draws;
    m->mesh_culled += mesh_culled;
    m->particles += particles;
}

float show_measure_avg(const ShowMeasure *m, uint64_t sum) {
    return m->frames ? (float)((double)sum / m->frames) : 0.0f;
}

// --- Text ---

static float clampf(float v, float lo, float hi) {
    return v < lo ? lo : v > hi ? hi : v;
}

static int clampi(int v, int lo, int hi) {
    return v < lo ? lo : v > hi ? hi : v;
}

void show_hud_title(char *buf, size_t n, int time) {
    snprintf(buf, n, "SHOWCASE  -  %s", show_time(time)->name);
}

void show_hud_view(char *buf, size_t n, int view, bool tour, unsigned flags) {
    const char *t = (flags & SHOW_VIEW_TINT) ? " TINT" : "";
    const char *f = (flags & SHOW_VIEW_FLAT) ? " FLAT" : "";
    const char *a = (flags & SHOW_VIEW_ADDITIVE) ? " ADD" : "";
    if (view < 0) {
        snprintf(buf, n, "FREE CAMERA%s%s%s", t, f, a);
    } else {
        snprintf(buf, n, "%s %d/%d %.14s%s%s%s", tour ? "TOUR" : "VIEW", wrap(view, SHOW_VIEW_COUNT) + 1,
                 SHOW_VIEW_COUNT, show_view(view)->name, t, f, a);
    }
}

void show_hud_perf(char *buf, size_t n, float fps, float cpu_ms, int tris, int draws) {
    snprintf(buf, n, "FPS %.0f  CPU %.1fms  TRI %d  OBJ %d", clampf(fps, 0.0f, 999.0f),
             clampf(cpu_ms, 0.0f, 999.9f), clampi(tris, 0, 99999), clampi(draws, 0, 99));
}

const char SHOW_HDR[] =
    "SHOW_HDR,index,name,frames,fps,cpu_avg_ms,cpu_max_ms,tris,mesh_draws,point_lights,particles,heap_kb";

int show_format_row(char *buf, size_t n, const ShowRow *r) {
    return snprintf(buf, n, "SHOW,%d,%s,%d,%.1f,%.2f,%.2f,%.0f,%.1f,%d,%.1f,%d", r->index,
                    r->name ? r->name : "", r->frames, r->fps, r->cpu_avg_ms, r->cpu_max_ms, r->tris,
                    r->mesh_draws, r->point_lights, r->particles, r->heap_kb);
}

const char SHOW_DETAIL_HDR[] =
    "SHOW_DETAIL_HDR,index,name,time,tint,flat,additive,mesh_tris,floor_tris,shadow_tris,particle_tris,"
    "culled_draws,l0,l1,l2,update_us,draw_us,objects_us,floor_us,shadows_us,sky_us,particle_us,hud_us,"
    "late,rdp_busy_ms";

int show_format_detail(char *buf, size_t n, const ShowDetail *d) {
    const float *u = d->slot_us;
    return snprintf(buf, n, "SHOW_DETAIL,%d,%s,%s,%d,%d,%d,%.0f,%.0f,%.0f,%.0f,%.1f,%.1f,%.1f,%.1f,"
                    "%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%d,%.2f",
                    d->index, d->name ? d->name : "", d->time ? d->time : "", (d->flags & SHOW_VIEW_TINT) != 0,
                    (d->flags & SHOW_VIEW_FLAT) != 0, (d->flags & SHOW_VIEW_ADDITIVE) != 0, d->mesh_tris,
                    d->floor_tris, d->shadow_tris, d->particle_tris, d->culled_draws, d->levels[0],
                    d->levels[1], d->levels[2], u[0], u[1], u[2], u[3], u[4], u[5], u[6], u[7], d->late,
                    d->rdp_busy_ms);
}

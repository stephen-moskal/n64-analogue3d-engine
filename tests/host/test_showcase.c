#include "test.h"
#include "scenes/showcase_view.h"
#include "render/atmosphere.h"
#include "render/postfx_grade.h"
#include "render/lighting.h"
#include <string.h>

// The Showcase's pure logic (Phase 3 S15, docs/SHOWCASE.md): the tour's
// sequencing frame by frame, the view, time and prop tables against the
// engine's limits, the camera's glides through a whole tour, and the HUD
// lines and the SHOW and SHOW_DETAIL rows. Most of the checks are inside
// loops that walk a tour or a glide frame by frame (several thousand per
// run): each is one property of one frame, not a separate case.

// Runs a tour to its end (or `max` frames), counting what happened
typedef struct {
    int views_entered, measures, samples, reports, ends;
    int reported[16];           // the view index at each report
    int samples_per_view[16];
    int first_view_frame;       // the frame of the first SHOW_EV_VIEW
    int frames;
} TourLog;

static TourLog run_tour(ShowTour *t, int max, int settle_at) {
    TourLog log = {.first_view_frame = -1};
    int samples = 0;
    for (int f = 0; f < max && show_tour_on(t); f++) {
        unsigned ev = show_tour_frame(t, f >= settle_at);
        log.frames = f + 1;
        if (ev & SHOW_EV_VIEW) {
            if (log.first_view_frame < 0) log.first_view_frame = f;
            log.views_entered++;
        }
        if (ev & SHOW_EV_MEASURE) {
            log.measures++;
            samples = 0;
        }
        if (ev & SHOW_EV_SAMPLE) {
            log.samples++;
            samples++;
        }
        if (ev & SHOW_EV_REPORT) {
            if (log.reports < 16) {
                log.reported[log.reports] = t->view;
                log.samples_per_view[log.reports] = samples;
            }
            log.reports++;
        }
        if (ev & SHOW_EV_END) log.ends++;
    }
    return log;
}

static void test_tour_once(void) {
    ShowTour t;
    show_tour_start(&t, 3, false, false);
    CHECK(show_tour_on(&t));
    TourLog log = run_tour(&t, 100000, 0);
    CHECK(!show_tour_on(&t));                          // ends by itself
    CHECK(log.views_entered == 3);
    CHECK(log.measures == 3);
    CHECK(log.reports == 3);
    CHECK(log.ends == 1);
    CHECK(log.samples == 3 * SHOW_MEASURE_FRAMES);
    for (int i = 0; i < 3; i++) {
        CHECK(log.reported[i] == i);
        CHECK(log.samples_per_view[i] == SHOW_MEASURE_FRAMES);   // exactly the frametime window's frames
    }
    CHECK(log.first_view_frame == 0);
    CHECK(t.passes == 1);
    // A view: 1 frame entering, the settle, the measurement, the report's
    // frame, then the next view; the end has a frame of its own
    CHECK(log.frames == 3 * (SHOW_SETTLE_FRAMES + SHOW_MEASURE_FRAMES + 1) + 1);
    // Stopped: nothing more happens
    CHECK(show_tour_frame(&t, true) == 0);
}

static void test_tour_phases(void) {
    // Frame by frame through one view
    ShowTour t;
    show_tour_start(&t, 1, false, false);
    CHECK(show_tour_frame(&t, true) == SHOW_EV_VIEW);
    int quiet = 0;
    unsigned ev;
    while ((ev = show_tour_frame(&t, true)) == 0) quiet++;
    // The view is on screen for SETTLE frames (the entering one included)
    // before the frame that starts the measurement
    CHECK(quiet == SHOW_SETTLE_FRAMES - 1);
    CHECK(ev == SHOW_EV_MEASURE);
    CHECK(t.phase == SHOW_TOUR_MEASURE);
    for (int i = 1; i < SHOW_MEASURE_FRAMES; i++) CHECK(show_tour_frame(&t, true) == SHOW_EV_SAMPLE);
    CHECK(show_tour_frame(&t, true) == (SHOW_EV_SAMPLE | SHOW_EV_REPORT));
    CHECK(t.view == 0);                                // the report names the view measured
    CHECK(t.phase == SHOW_TOUR_SHOT);
    CHECK(show_tour_frame(&t, true) == SHOW_EV_END);
    CHECK(t.phase == SHOW_TOUR_OFF);
}

static void test_tour_boot_wait(void) {
    ShowTour t;
    show_tour_start(&t, 2, true, false);
    // Before the settle: the first view holds, nothing is measured
    for (int f = 0; f < 900; f++) CHECK(show_tour_frame(&t, false) == 0);
    CHECK(t.phase == SHOW_TOUR_WAIT);
    CHECK(show_tour_frame(&t, true) == SHOW_EV_VIEW);
    CHECK(t.view == 0);

    TourLog log;
    show_tour_start(&t, 2, true, false);
    log = run_tour(&t, 100000, 500);
    CHECK(log.first_view_frame == 500);
    CHECK(log.reports == 2 && log.ends == 1);

    // Without waiting the settle flag is not read
    show_tour_start(&t, 2, false, false);
    CHECK(show_tour_frame(&t, false) == SHOW_EV_VIEW);
}

static void test_tour_loop_and_stop(void) {
    ShowTour t;
    show_tour_start(&t, 2, false, true);
    int per_pass = 2 * (SHOW_SETTLE_FRAMES + SHOW_MEASURE_FRAMES + 1);
    TourLog log = run_tour(&t, 3 * per_pass + 10, 0);
    CHECK(show_tour_on(&t));                           // a loop goes on
    CHECK(log.ends == 3);
    CHECK(t.passes == 3);
    CHECK(log.reports >= 6);
    CHECK(log.reported[2] == 0 && log.reported[3] == 1);   // the second pass starts over

    // The wrap is one frame: the end and the first view again
    show_tour_start(&t, 1, false, true);
    unsigned ev = 0;
    for (int f = 0; f < 10000 && !(ev & SHOW_EV_END); f++) ev = show_tour_frame(&t, true);
    CHECK(ev == (SHOW_EV_END | SHOW_EV_VIEW));
    CHECK(t.view == 0);

    show_tour_stop(&t);
    CHECK(!show_tour_on(&t));
    CHECK(show_tour_frame(&t, true) == 0);

    // Nothing to show: nothing starts
    show_tour_start(&t, 0, false, true);
    CHECK(!show_tour_on(&t));
}

// Z twice in the middle of a measurement: the half-measured view is dropped
// (no report), and the new tour starts from its first view with a whole
// settle and a whole measurement
static void test_tour_restart(void) {
    ShowTour t;
    show_tour_start(&t, 3, false, true);
    for (int f = 0; f < SHOW_SETTLE_FRAMES + 100; f++) CHECK(!(show_tour_frame(&t, true) & SHOW_EV_REPORT));
    CHECK(t.phase == SHOW_TOUR_MEASURE);
    show_tour_stop(&t);
    CHECK(show_tour_frame(&t, true) == 0);
    show_tour_start(&t, 3, false, true);
    CHECK(t.view == 0 && t.passes == 0);
    TourLog log = run_tour(&t, SHOW_SETTLE_FRAMES + SHOW_MEASURE_FRAMES + 1, 0);
    CHECK(log.first_view_frame == 0);
    CHECK(log.measures == 1);
    CHECK(log.reports == 1);
    CHECK(log.reported[0] == 0);
    CHECK(log.samples_per_view[0] == SHOW_MEASURE_FRAMES);

    // Restarted without a stop (the start resets everything)
    show_tour_start(&t, 3, false, true);
    for (int f = 0; f < SHOW_SETTLE_FRAMES + 30; f++) show_tour_frame(&t, true);
    show_tour_start(&t, 3, false, true);
    CHECK(show_tour_frame(&t, true) == SHOW_EV_VIEW);
    CHECK(t.view == 0 && t.frame == 0 && t.phase == SHOW_TOUR_SETTLE);
}

static bool csv_safe(const char *s) {
    for (; *s; s++)
        if (*s == ',' || *s == ' ' || *s < 0x21 || *s > 0x7E) return false;
    return true;
}

static void test_views(void) {
    for (int i = 0; i < SHOW_VIEW_COUNT; i++) {
        const ShowView *v = show_view(i);
        CHECK(v->name && v->name[0] && csv_safe(v->name));   // row fields and picture labels
        CHECK(strlen(v->name) <= 14);                         // the HUD's view line shows 14
        for (int j = 0; j < i; j++) CHECK(strcmp(v->name, show_view(j)->name) != 0);
        CHECK(v->time < SHOW_TIME_COUNT);
        CHECK(v->elevation > 0.05f && v->elevation < 1.4835f);   // above the floor, under camera.c's clamp
        CHECK(v->distance >= 200.0f && v->distance <= 1500.0f);  // camera.c clamps to [100, 1500]
        CHECK(v->orbit >= 0.0f && v->orbit < 0.5f);              // slow: a measured view stays one view
    }
    CHECK(show_view(-1) == show_view(SHOW_VIEW_COUNT - 1));
    CHECK(show_view(SHOW_VIEW_COUNT) == show_view(0));
    // The tour covers every time of day and the tint
    bool seen[SHOW_TIME_COUNT] = {false};
    bool tint = false;
    for (int i = 0; i < SHOW_VIEW_COUNT; i++) {
        seen[show_view(i)->time] = true;
        tint |= (show_view(i)->flags & SHOW_VIEW_TINT) != 0;
    }
    for (int t = 0; t < SHOW_TIME_COUNT; t++) CHECK(seen[t]);
    CHECK(tint);

    // Exactly one view is drawn flat, right after its smooth twin: the same
    // camera path, time and tint, so the two rows differ by the shading alone
    int flats = 0;
    for (int i = 0; i < SHOW_VIEW_COUNT; i++) {
        const ShowView *v = show_view(i);
        if (!(v->flags & SHOW_VIEW_FLAT)) continue;
        flats++;
        CHECK(i > 0);
        const ShowView *w = show_view(i - 1);
        CHECK(!(w->flags & SHOW_VIEW_FLAT));
        CHECK(v->azimuth == w->azimuth && v->elevation == w->elevation && v->distance == w->distance);
        CHECK(v->target_y == w->target_y && v->orbit == w->orbit && v->time == w->time);
        CHECK((v->flags & ~SHOW_VIEW_FLAT) == w->flags);
    }
    CHECK(flats == 1);

    // The last view is relic_night again with additive particles: the same
    // camera path and time, the blend the only difference
    const ShowView *add = show_view(SHOW_VIEW_COUNT - 1);
    CHECK(add->flags == SHOW_VIEW_ADDITIVE);
    int twins = 0;
    for (int i = 0; i < SHOW_VIEW_COUNT - 1; i++) {
        const ShowView *w = show_view(i);
        CHECK(!(w->flags & SHOW_VIEW_ADDITIVE));
        if (w->azimuth == add->azimuth && w->elevation == add->elevation && w->distance == add->distance &&
            w->target_y == add->target_y && w->orbit == add->orbit && w->time == add->time && w->flags == 0)
            twins++;
    }
    CHECK(twins == 1);

    // Frame-locked orbit: the same camera at the same frame whatever the frame rate
    const ShowView *v = show_view(2);
    CHECK(v->orbit > 0.0f);
    ShowPose p0 = show_view_pose(v, 0), p = show_view_pose(v, 120);
    CHECK_NEAR(p0.az, v->azimuth, 1e-6);
    CHECK_NEAR(p.az, v->azimuth + 2.0f * v->orbit, 1e-5);
    CHECK_NEAR(p.el, v->elevation, 1e-6);
    CHECK_NEAR(p.dist, v->distance, 1e-6);
    CHECK_NEAR(p.ty, v->target_y, 1e-6);
}

static void test_times(void) {
    for (int i = 0; i < SHOW_TIME_COUNT; i++) {
        const ShowTime *t = show_time(i);
        CHECK(t->name && t->name[0]);
        CHECK(t->atmosphere >= 0 && t->atmosphere < ATMOSPHERE_PRESET_COUNT);
        CHECK(t->grade >= 0 && t->grade < GRADE_COUNT);
        CHECK(t->fog_near > 0.0f && t->fog_near < t->fog_far);
        float len = sqrtf(t->sun_dir[0] * t->sun_dir[0] + t->sun_dir[1] * t->sun_dir[1] +
                          t->sun_dir[2] * t->sun_dir[2]);
        CHECK(len > 0.1f);
        // Projected shadows need the light above the horizon (shadow.c: y >= 0.05);
        // at 0.25 the longest shadow is ~4 times its caster's height
        CHECK(t->sun_dir[1] / len >= 0.25f);
        CHECK(t->sun_intensity > 0.0f && t->sun_intensity <= 2.0f);
        CHECK(t->glow_min > 0.0f && t->glow_min < t->glow_max);
        CHECK(t->shadow_darkness > 0.0f && t->shadow_darkness < 1.0f);
        for (int c = 0; c < 3; c++) CHECK(t->ambient[c] >= 0.0f && t->ambient[c] < 1.0f);
    }
    // Torches from Sunset on; each time its own sky
    CHECK(!show_time(SHOW_TIME_DAY)->torches);
    CHECK(show_time(SHOW_TIME_SUNSET)->torches);
    CHECK(show_time(SHOW_TIME_DUSK)->torches);
    CHECK(show_time(SHOW_TIME_NIGHT)->torches);
    // The lights in their order: the wisp only with the torches before it
    for (int i = 0; i < SHOW_TIME_COUNT; i++) CHECK(!show_time(i)->wisp || show_time(i)->torches);
    CHECK(show_time_lights(show_time(SHOW_TIME_DAY)) == 1);
    CHECK(show_time_lights(show_time(SHOW_TIME_SUNSET)) == 1 + SHOW_TORCHES);
    CHECK(show_time_lights(show_time(SHOW_TIME_DUSK)) == SHOW_LIGHTS);
    CHECK(show_time_lights(show_time(SHOW_TIME_NIGHT)) == SHOW_LIGHTS);
    ShowTime odd = *show_time(SHOW_TIME_NIGHT);
    odd.torches = false;                               // a wisp without torches would light the torches' slots
    CHECK(show_time_lights(&odd) == 1);
    for (int i = 0; i < SHOW_TIME_COUNT; i++)
        for (int j = 0; j < i; j++) CHECK(show_time(i)->atmosphere != show_time(j)->atmosphere);
    CHECK(show_time(SHOW_TIME_COUNT) == show_time(0));
    CHECK(show_time(-1) == show_time(SHOW_TIME_COUNT - 1));
}

static void test_props(void) {
    int torches = 0;
    int per_mesh[SHOW_MESH_COUNT] = {0};
    for (int i = 0; i < SHOW_PROP_COUNT; i++) {
        const ShowProp *p = &show_props[i];
        CHECK(p->mesh < SHOW_MESH_COUNT);
        CHECK(show_mesh_file(p->mesh)[0] != '\0');
        CHECK(p->shadow <= SHOW_SHADOW_PROJECTED);
        CHECK(p->scale.x > 0.0f && p->scale.y > 0.0f && p->scale.z > 0.0f);
        // Uniform: smooth materials are lit in object space only then (S5)
        CHECK(p->scale.x == p->scale.y && p->scale.y == p->scale.z);
        // Standing on the floor grid (the meshes are narrower than their
        // +-1 boxes: a pine reaches 0.62, the arch 0.35 deep)
        if (i != SHOW_PROP_RELIC) {
            CHECK(fabsf(p->pos.x) <= SHOW_FLOOR_HALF - 20.0f);
            CHECK(fabsf(p->pos.z) <= SHOW_FLOOR_HALF - 20.0f);
            CHECK(p->pos.y - p->scale.y >= SHOW_FLOOR_Y - 0.5f * p->scale.y);   // not under the floor
        }
        if (p->mesh == SHOW_MESH_TORCH) torches++;
        per_mesh[p->mesh]++;
    }
    CHECK(SHOW_PROP_COUNT <= 32);                      // SCENE_MAX_OBJECTS
    CHECK(torches == SHOW_TORCHES);
    CHECK(SHOW_LIGHTS <= MAX_POINT_LIGHTS);            // the relic's light, the torches', the wisp's
    CHECK(SHOW_LIGHT_WISP == 1 + SHOW_TORCHES);
    for (int m = 0; m < SHOW_MESH_COUNT; m++) CHECK(per_mesh[m] > 0);   // every mesh is used
    CHECK(show_props[SHOW_PROP_RELIC].mesh == SHOW_MESH_RELIC);
    CHECK(show_props[SHOW_PROP_PEDESTAL].mesh == SHOW_MESH_PEDESTAL);
    CHECK(show_props[SHOW_PROP_RELIC].shadow == SHOW_SHADOW_PROJECTED);
    CHECK(strcmp(show_mesh_file(SHOW_MESH_RELIC), "relic_cube") == 0);
    CHECK(strcmp(show_mesh_file(-1), "") == 0);
    CHECK(strcmp(show_mesh_file(SHOW_MESH_COUNT), "") == 0);

    // The relic hovers over the pedestal's top (its origin) at every moment
    // and never sinks into it
    const ShowProp *ped = &show_props[SHOW_PROP_PEDESTAL];
    float half = show_props[SHOW_PROP_RELIC].scale.y;
    float lo = 1e9f, hi = -1e9f;
    for (int i = 0; i < 600; i++) {
        vec3_t r = show_relic_position(i * 0.05f);
        CHECK(r.x == 0.0f && r.z == 0.0f);
        float gap = r.y - half - ped->pos.y;
        if (gap < lo) lo = gap;
        if (gap > hi) hi = gap;
        // A tilted cube reaches lower: its corner by up to half * sin(tilt) * sqrt(2)
        float tilt = fabsf(show_relic_tilt(i * 0.05f));
        CHECK(gap - half * sinf(tilt) * 1.4143f > 0.0f);
        float yaw = show_relic_yaw(i * 0.05f);
        CHECK(yaw >= 0.0f && yaw < 6.2832f);
    }
    CHECK(lo > 5.0f && hi < 30.0f);
    CHECK(hi - lo > 5.0f);                             // it bobs

    // A torch's top is its bowl: the top of its +-1 box
    const ShowProp *torch = NULL;
    for (int i = 0; i < SHOW_PROP_COUNT && !torch; i++)
        if (show_props[i].mesh == SHOW_MESH_TORCH) torch = &show_props[i];
    vec3_t top = show_torch_top(torch);
    CHECK_NEAR(top.y, torch->pos.y + torch->scale.y, 1e-4);
    CHECK_NEAR(top.y - 2.0f * torch->scale.y, SHOW_FLOOR_Y, 1e-3);
}

static void test_glide(void) {
    CHECK_NEAR(show_glide(10.0f, 20.0f, 0.0f), 10.0f, 1e-6);
    CHECK_NEAR(show_glide(10.0f, 20.0f, 1.0f), 20.0f, 1e-6);
    CHECK_NEAR(show_glide(10.0f, 20.0f, 0.5f), 15.0f, 1e-5);
    CHECK_NEAR(show_glide(10.0f, 20.0f, 2.0f), 20.0f, 1e-6);   // clamped
    CHECK_NEAR(show_glide(10.0f, 20.0f, -1.0f), 10.0f, 1e-6);
    // The short way round: from 3.0 to -3.0 is 0.28 rad through pi, not 6
    float end = show_angle_glide(3.0f, -3.0f, 1.0f);
    CHECK_NEAR(end, 3.0f + (6.2831853f - 6.0f), 1e-4);
    float mid = show_angle_glide(3.0f, -3.0f, 0.5f);
    CHECK(mid > 3.0f && mid < end);
    CHECK_NEAR(show_angle_glide(-3.0f, 3.0f, 1.0f), -3.0f - (6.2831853f - 6.0f), 1e-4);
    // Angles many turns apart arrive at the same direction
    float a = show_angle_glide(20.0f, 0.5f, 1.0f);
    CHECK_NEAR(sinf(a), sinf(0.5f), 1e-4);
    CHECK_NEAR(cosf(a), cosf(0.5f), 1e-4);
    CHECK(fabsf(a - 20.0f) <= 3.1416f);
    CHECK_NEAR(show_angle_glide(1.0f, 2.0f, 0.0f), 1.0f, 1e-6);
}

static float angle_diff(float a, float b) {
    float d = fmodf(a - b, 6.2831853f);
    if (d > 3.14159265f) d -= 6.2831853f;
    if (d < -3.14159265f) d += 6.2831853f;
    return d;
}

static bool pose_finite(const ShowPose *p) {
    return isfinite(p->az) && isfinite(p->el) && isfinite(p->dist) && isfinite(p->ty);
}

// The tour's camera as the scene drives it: the pose init sets (the first
// view's, still), then every view entered from the pose the camera has at
// that moment, frame by frame, through two passes of a looping tour (the
// wrap from the last view to the first included). Each view gets one set of
// checks for all its frames.
static void test_tour_camera(void) {
    const int per_view = SHOW_SETTLE_FRAMES + SHOW_MEASURE_FRAMES + 1;   // VIEW to the next VIEW
    ShowPose cur = show_view_pose(show_view(0), 0);
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < SHOW_VIEW_COUNT; i++) {
            const ShowView *v = show_view(i);
            const ShowPose from = cur;
            float max_step = 0.0f, max_off_path = 0.0f;
            bool finite = true, in_range = true, monotonic = true, starts_at_from = true;
            for (int k = 0; k < per_view; k++) {
                ShowPose p = show_tour_pose(&from, v, k);
                finite &= pose_finite(&p);
                in_range &= p.az >= 0.0f && p.az < 6.2832f && p.el > 0.0f && p.el < 1.4835f && p.dist >= 100.0f;
                float step = fabsf(angle_diff(p.az, cur.az));      // the view change itself included
                if (step > max_step) max_step = step;
                if (k == 0) {
                    starts_at_from = fabsf(angle_diff(p.az, from.az)) < 1e-4f && fabsf(p.el - from.el) < 1e-5f &&
                                     fabsf(p.dist - from.dist) < 1e-3f && fabsf(p.ty - from.ty) < 1e-4f;
                } else if (k <= SHOW_GLIDE_FRAMES) {
                    // Elevation, distance and height head for the view's and never turn back
                    monotonic &= (p.el - cur.el) * (v->elevation - from.el) >= -1e-6f;
                    monotonic &= (p.dist - cur.dist) * (v->distance - from.dist) >= -1e-3f;
                    monotonic &= (p.ty - cur.ty) * (v->target_y - from.ty) >= -1e-5f;
                }
                if (k >= SHOW_GLIDE_FRAMES) {
                    ShowPose on = show_view_pose(v, k);
                    float off = fabsf(angle_diff(p.az, on.az)) + fabsf(p.el - on.el) + fabsf(p.ty - on.ty) +
                                fabsf(p.dist - on.dist) * 1e-3f;
                    if (off > max_off_path) max_off_path = off;
                }
                cur = p;
            }
            CHECK(finite);
            CHECK(in_range);
            CHECK(starts_at_from);
            CHECK(monotonic);
            CHECK(max_step < 0.2f);                            // no pop: at most ~11 degrees a frame
            CHECK(max_off_path < 1e-3f);                       // after the glide, the view's own path
        }
    }

    // A glide's ends and its azimuth's wrap
    ShowPose a = {6.0f, 0.2f, 300.0f, 0.0f}, b = {0.5f, 0.6f, 900.0f, -20.0f};
    ShowPose g0 = show_glide_pose(&a, &b, 0.0f), g1 = show_glide_pose(&a, &b, 1.0f);
    CHECK_NEAR(g0.az, 6.0f, 1e-5);
    CHECK_NEAR(g1.az, 0.5f, 1e-5);
    CHECK_NEAR(g1.el, 0.6f, 1e-6);
    CHECK_NEAR(g1.dist, 900.0f, 1e-3);
    CHECK_NEAR(g1.ty, -20.0f, 1e-5);
    ShowPose gm = show_glide_pose(&a, &b, 0.5f);               // through 2 pi, not back across
    CHECK(gm.az > 6.0f || gm.az < 0.5f);
}

static void test_measure(void) {
    ShowMeasure m;
    show_measure_reset(&m);
    CHECK(show_measure_avg(&m, m.tris) == 0.0f);       // no frames: 0, no division
    for (int i = 0; i < 240; i++) show_measure_add(&m, 1000 + (i & 1), 700, 200, 60, 40, 27, 3, i < 120 ? 20 : 30);
    CHECK(m.frames == 240);
    CHECK_NEAR(show_measure_avg(&m, m.tris), 1000.5, 1e-3);
    CHECK_NEAR(show_measure_avg(&m, m.mesh_tris), 700.0, 1e-3);
    CHECK_NEAR(show_measure_avg(&m, m.mesh_draws), 27.0, 1e-3);
    CHECK_NEAR(show_measure_avg(&m, m.mesh_culled), 3.0, 1e-3);
    CHECK_NEAR(show_measure_avg(&m, m.particles), 25.0, 1e-3);
    show_measure_reset(&m);
    CHECK(m.frames == 0 && m.tris == 0);
}

static int fields(const char *s) {
    int n = 1;
    for (; *s; s++) n += *s == ',';
    return n;
}

static void test_text(void) {
    char buf[256];
    // Every HUD line fits its slot at the largest values it can show
    for (int t = 0; t < SHOW_TIME_COUNT; t++) {
        show_hud_title(buf, sizeof(buf), t);
        CHECK(strlen(buf) <= SHOW_HUD_CHARS);
    }
    for (int v = -1; v < SHOW_VIEW_COUNT; v++) {
        for (int f = 0; f < 8; f++) {
            unsigned flags = (f & 1 ? SHOW_VIEW_TINT : 0u) | (f & 2 ? SHOW_VIEW_FLAT : 0u) |
                             (f & 4 ? SHOW_VIEW_ADDITIVE : 0u);
            show_hud_view(buf, sizeof(buf), v, true, flags);
            CHECK(strlen(buf) <= SHOW_HUD_CHARS);
            show_hud_view(buf, sizeof(buf), v, false, flags);
            CHECK(strlen(buf) <= SHOW_HUD_CHARS);
        }
    }
    show_hud_view(buf, sizeof(buf), 2, true, SHOW_VIEW_TINT);
    CHECK(strcmp(buf, "TOUR 3/10 relic TINT") == 0);
    show_hud_view(buf, sizeof(buf), SHOW_VIEW_COUNT - 1, true, SHOW_VIEW_TINT | SHOW_VIEW_FLAT | SHOW_VIEW_ADDITIVE);
    CHECK(strstr(buf, show_view(SHOW_VIEW_COUNT - 1)->name) != NULL);   // the longest name, every marker
    CHECK(strstr(buf, " TINT FLAT ADD") != NULL);
    show_hud_view(buf, sizeof(buf), -1, false, 0);
    CHECK(strcmp(buf, "FREE CAMERA") == 0);
    show_hud_view(buf, sizeof(buf), -1, false, SHOW_VIEW_FLAT);
    CHECK(strcmp(buf, "FREE CAMERA FLAT") == 0);

    show_hud_perf(buf, sizeof(buf), 1e6f, 1e6f, 10000000, 100000);
    CHECK(strlen(buf) <= SHOW_HUD_CHARS);
    show_hud_perf(buf, sizeof(buf), -5.0f, -1.0f, -3, -3);
    CHECK(strlen(buf) <= SHOW_HUD_CHARS);
    show_hud_perf(buf, sizeof(buf), 59.94f, 12.34f, 812, 24);
    CHECK(strcmp(buf, "FPS 60  CPU 12.3ms  TRI 812  OBJ 24") == 0);

    // A SHOW row has its header's columns
    ShowRow r = {
        .index = 7, .name = "night_wide", .frames = 240, .fps = 59.9f, .cpu_avg_ms = 11.234f,
        .cpu_max_ms = 13.5f, .tris = 1012.4f, .mesh_draws = 24.5f, .point_lights = 4,
        .particles = 33.3f, .heap_kb = 1234,
    };
    int len = show_format_row(buf, sizeof(buf), &r);
    CHECK(len > 0 && len < (int)sizeof(buf));
    CHECK(strcmp(buf, "SHOW,7,night_wide,240,59.9,11.23,13.50,1012,24.5,4,33.3,1234") == 0);
    CHECK(fields(buf) == fields(SHOW_HDR));
    CHECK(fields(SHOW_HDR) == 12);
    CHECK(strncmp(SHOW_HDR, "SHOW_HDR,", 9) == 0);

    // A SHOW_DETAIL row too, with every field at a large value
    ShowDetail d = {
        .index = 9, .name = "relic_additive", .time = "Night",
        .flags = SHOW_VIEW_TINT | SHOW_VIEW_FLAT | SHOW_VIEW_ADDITIVE,
        .mesh_tris = 1234.4f, .floor_tris = 200.0f, .shadow_tris = 22.0f, .particle_tris = 76.0f,
        .culled_draws = 4.5f, .levels = {7.0f, 2.5f, 3.25f},
        .slot_us = {700.0f, 19000.0f, 13000.0f, 3700.0f, 650.0f, 430.0f, 1100.0f, 300.0f},
        .late = 3, .rdp_busy_ms = 7.25f,
    };
    char row[512];
    len = show_format_detail(row, sizeof(row), &d);
    CHECK(len > 0 && len < 256);                       // the scene's buffer
    CHECK(fields(row) == fields(SHOW_DETAIL_HDR));
    CHECK(fields(SHOW_DETAIL_HDR) == 25);
    CHECK(strncmp(SHOW_DETAIL_HDR, "SHOW_DETAIL_HDR,", 16) == 0);
    CHECK(strncmp(row, "SHOW_DETAIL,9,relic_additive,Night,1,1,1,1234,200,22,76,4.5,7.0,2.5,3.2", 70) == 0);
    d.flags = 0;
    show_format_detail(row, sizeof(row), &d);
    CHECK(strstr(row, ",Night,0,0,0,") != NULL);
}

void run_showcase_tests(void) {
    RUN_TEST(test_tour_once);
    RUN_TEST(test_tour_phases);
    RUN_TEST(test_tour_boot_wait);
    RUN_TEST(test_tour_loop_and_stop);
    RUN_TEST(test_tour_restart);
    RUN_TEST(test_views);
    RUN_TEST(test_times);
    RUN_TEST(test_props);
    RUN_TEST(test_glide);
    RUN_TEST(test_tour_camera);
    RUN_TEST(test_measure);
    RUN_TEST(test_text);
}

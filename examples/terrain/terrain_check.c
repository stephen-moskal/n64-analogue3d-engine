// The terrain example's rows in the debug log (debug builds; release builds
// compile this file to nothing). Every 10 s a TERRAIN_ROW: frame rate, the
// walker's feet and last move, the ball, the heap. Built with make TOUR=1
// (terrain-debug-tour.z64), the example then checks itself unattended:
//   - TERRAIN_META: the field as loaded (status, size, bytes, posts, boxes);
//   - the ball dropped onto the slope: TERRAIN_BALL rows every half second;
//     it must come to rest (slower than BALL_REST_SPEED, grounded, for
//     BALL_REST_FRAMES frames: TERRAIN,ball_rest) in the bowl, then stay
//     grounded BALL_REST_FRAMES more (TERRAIN,ball_grounded);
//   - meanwhile the walker walks seven legs (TERRAIN_WALK rows every 15
//     frames, a TERRAIN_LEG row each): into the wall (stopped, pushed),
//     around it, past a post (pushed round it), at the ridge (too steep: it
//     slides along its foot: short steps do not climb it), onto the step (its
//     top is the ground), into the hole (refused at its edge), back into the
//     bowl beside the ball. Each leg has the outcome it must have: reached or
//     not, and the hits it must report;
//   - TERRAIN_QUERY rows: a ray down agrees with the height under it, a slanted
//     ray meets the slope, a ray down the hole meets nothing, and the camera's
//     ray from the walker up to the camera;
//   - the field's grid drawn during legs 2 to 4 and again for 3 s at the end,
//     those 3 s with the RDP validator on (TERRAIN_VALIDATOR rows say when;
//     its findings are libdragon's lines in the log; TERRAIN_DEBUG: the
//     lines; pictures to the PC on an SC64);
//   - a Reset Soak (debug/testbed.h: ten scene resets, a SOAK row with the
//     heap's difference, which must be 0);
//   - TERRAIN,END with the number of checks and of those that failed.

#include "terrain.h"
#include "debug/engine_debug.h"

#if ENGINE_DEBUG
#include "engine/engine.h"
#include "debug/frametime.h"
#include "debug/debug_menu.h"
#include "debug/heightfield_debug.h"
#include "debug/remote.h"
#include "debug/testbed.h"

#define ROW_PERIOD_S 10.0f
#define U            64.0f              // engine units per Blender unit

static float elapsed, next_row = ROW_PERIOD_S;

static int heap_used(void) {
    heap_stats_t hs;
    sys_get_heap_stats(&hs);
    return hs.used;
}

static void row(void) {
    FrameTimeStats ft;
    frametime_get(&ft, engine_frame_budget_ms());
    TerrainView v;
    terrain_view(&v);
    debugf("TERRAIN_ROW,t=%.0f,fps=%.1f,late=%d,cpu_ms=%.2f,feet=%.2f/%.2f/%.2f,hits=0x%02x,ball=%d,heap=%d\n",
           (double)elapsed, (double)ft.fps, ft.late, (double)ft.cpu_avg_ms, (double)(v.feet.x / U),
           (double)(-v.feet.z / U), (double)(v.feet.y / U), v.last.hits, v.ball != NULL, heap_used());
}

#if ENGINE_TOUR
#define SETTLE_S          1.0f          // before the first step
#define BALL_AT_X         5.5f          // dropped onto the slope (Blender units)
#define BALL_AT_Y         (-3.0f)
#define BALL_REST_SPEED   2.0f          // units a second
#define BALL_REST_FRAMES  120
#define BALL_LIMIT_FRAMES (60 * 40)     // it must rest within 40 s
#define BOWL_X            (-3.0f)       // where the bowl's bottom is (assets/blender/hills.py)
#define BOWL_Y            (-2.0f)
#define BOWL_RADIUS       2.0f          // the ball rests this near its bottom
#define WALK_ROW_EVERY    15
#define GRID_FRAMES       180
#define FREE_FRAMES       30

// The legs: a target in Blender units, whether it is reached, the hits the
// walk must report on the way (all of them), and, where it matters, the
// height the feet end at
typedef struct {
    float x, y;
    bool reached;
    uint8_t hits;
    bool check_ground;
    float ground;
} Leg;
static const Leg legs[] = {
    {-5.0f,  3.0f,   false, WALKER_HIT_OBSTACLE,            false, 0.0f},     // behind the wall
    { 0.5f,  1.0f,   true,  0,                              false, 0.0f},     // round its end
    { 5.5f,  1.5f,   true,  WALKER_HIT_OBSTACLE,            false, 0.0f},     // past the post at (3.5, 1.5)
    { 4.0f,  6.5f,   false, WALKER_HIT_SLOPE | WALKER_SLID, false, 0.0f},     // up the ridge: too steep
    {-1.25f, -5.75f, true,  0,                              true,  0.1875f},  // onto the step: its top
    {-6.0f,  -6.0f,  false, WALKER_HIT_EDGE,                false, 0.0f},     // into the hole
    {-2.0f,  -2.0f,  true,  0,                              false, 0.0f},     // back into the bowl, beside the ball
};
#define LEGS ((int)(sizeof(legs) / sizeof(legs[0])))

enum { STEP_WAIT, STEP_WALK, STEP_GRID, STEP_SOAK, STEP_DONE };
static int step, step_frames, leg, leg_frames, leg_max, walk_frames, checks, failed;
static uint8_t leg_hits;
static int ball_frames, rest_run, grounded_after;
static bool ball_rested, ball_reported;

static void check(bool ok, const char *what) {
    checks++;
    if (!ok) {
        failed++;
        debugf("TERRAIN,FAIL,%s\n", what);
    }
}

static vec3_t engine_point(float x, float y) { return (vec3_t){x * U, 0.0f, -y * U}; }

// A leg ends there, or after the frames its straight line would take (4.8
// units a frame at 60 FPS: the walker's speed) and half as many again, and 90
static void start_leg(int i) {
    TerrainView v;
    terrain_view(&v);
    const vec3_t t = engine_point(legs[i].x, legs[i].y);
    const float dx = t.x - v.feet.x, dz = t.z - v.feet.z;
    leg_max = (int)(sqrtf(dx * dx + dz * dz) / 4.8f * 1.5f) + 90;
    terrain_walk_to(&t);
    leg = i;
    leg_frames = 0;
    leg_hits = 0;
}

// The ball, every frame from its drop until it has rested and stayed grounded
static void ball_frame(void) {
    if (ball_reported) return;
    TerrainView v;
    terrain_view(&v);
    if (!v.ball) return;
    ball_frames++;
    const PhysicsBody *b = v.ball;
    const float speed = physics_body_speed(b);
    if (ball_frames % 30 == 0)
        debugf("TERRAIN_BALL,%d,%.3f,%.3f,%.3f,%.1f,%d\n", ball_frames, (double)(b->position.x / U),
               (double)(-b->position.z / U), (double)(b->position.y / U), (double)speed, b->grounded);
    if (!ball_rested) {
        rest_run = (b->grounded && speed < BALL_REST_SPEED) ? rest_run + 1 : 0;
        if (rest_run >= BALL_REST_FRAMES) {
            ball_rested = true;
            const float dx = b->position.x / U - BOWL_X, dy = -b->position.z / U - BOWL_Y;
            const bool in_bowl = dx * dx + dy * dy < BOWL_RADIUS * BOWL_RADIUS;
            debugf("TERRAIN,ball_rest,frame=%d,x=%.3f,y=%.3f,z=%.3f,speed=%.2f,in_bowl=%d\n", ball_frames,
                   (double)(b->position.x / U), (double)(-b->position.z / U), (double)(b->position.y / U),
                   (double)speed, in_bowl);
            check(in_bowl, "the ball rests in the bowl");
        } else if (ball_frames > BALL_LIMIT_FRAMES) {
            check(false, "the ball comes to rest within 40 s");
            ball_reported = true;
        }
        return;
    }
    grounded_after = b->grounded ? grounded_after + 1 : -1000000;
    if (++rest_run >= 2 * BALL_REST_FRAMES) {
        const bool ok = grounded_after >= BALL_REST_FRAMES;
        debugf("TERRAIN,ball_grounded,frames=%d,ok=%d\n", BALL_REST_FRAMES, ok);
        check(ok, "the ball stays grounded at rest");
        ball_reported = true;
    }
}

static void walk_frame(void) {
    TerrainView v;
    terrain_view(&v);
    walk_frames++;
    leg_frames++;
    leg_hits |= v.last.hits;
    if (walk_frames % WALK_ROW_EVERY == 0)
        debugf("TERRAIN_WALK,%d,%d,%.3f,%.3f,%.3f,0x%02x\n", walk_frames, leg, (double)(v.feet.x / U),
               (double)(-v.feet.z / U), (double)(v.feet.y / U), v.last.hits);
    const vec3_t t = engine_point(legs[leg].x, legs[leg].y);
    const float dx = t.x - v.feet.x, dz = t.z - v.feet.z;
    const bool there = dx * dx + dz * dz <= 8.0f * 8.0f;
    if (!there && leg_frames < leg_max) return;
    // The leg's outcome
    const Leg *L = &legs[leg];
    bool ok = there == L->reached && (leg_hits & L->hits) == L->hits;
    if (L->check_ground) ok = ok && fabsf(v.feet.y / U - L->ground) < 0.02f;
    debugf("TERRAIN_LEG,%d,to=%.2f/%.2f,reached=%d,want=%d,at=%.3f/%.3f/%.3f,hits=0x%02x,want_hits=0x%02x,frames=%d,ok=%d\n",
           leg, (double)L->x, (double)L->y, there, L->reached, (double)(v.feet.x / U), (double)(-v.feet.z / U),
           (double)(v.feet.y / U), leg_hits, L->hits, leg_frames, ok);
    check(ok, "a walker leg");
    if (leg == 2) remote_screenshot("terrain_post");
    // The field's grid shown while the walker goes past the post and at the
    // ridge (red: too steep) and onto the step
    if (leg == 1) terrain_show_grid(true);
    if (leg == 4) {
        remote_screenshot("terrain_step");
        terrain_show_grid(false);
    }
    if (leg + 1 < LEGS) start_leg(leg + 1);
    else {
        terrain_walk_to(NULL);
        leg = LEGS;
    }
}

static void queries(void) {
    TerrainView v;
    terrain_view(&v);
    const HeightField *hf = v.field;
    // Down at the walker: the ray's hit and the height agree
    CollisionResult r;
    float h = 0.0f;
    const Ray down = {{v.feet.x, v.feet.y + 500.0f, v.feet.z}, {0.0f, -1.0f, 0.0f}, 1000.0f};
    const bool hit = heightfield_raycast_surface(hf, &down, &r) && heightfield_height(hf, v.feet.x, v.feet.z, &h);
    const bool agree = hit && fabsf(r.point.y - h) < 0.01f;
    debugf("TERRAIN_QUERY,down,hit=%d,ray_y=%.3f,height=%.3f,agree=%d\n", hit, (double)r.point.y, (double)h, agree);
    check(agree, "a ray down agrees with the height");
    // From the bowl toward the slope, falling a little: it meets the slope
    Ray across = {engine_point(-3.0f, -2.0f), {1.0f, -0.05f, 0.0f}, 2000.0f};
    across.origin.y = 60.0f;
    across.direction = vec3_normalize(&across.direction);
    const bool met = collision_raycast(v.world, &across, COLLISION_LAYER_ENV, &r);
    const bool on_slope = met && r.point.x > 0.0f && heightfield_height(hf, r.point.x, r.point.z, &h) &&
                          fabsf(r.point.y - h) < 0.05f;
    debugf("TERRAIN_QUERY,across,hit=%d,x=%.3f,y=%.3f,on_surface=%d\n", met, (double)(r.point.x / U),
           (double)(r.point.y / U), on_slope);
    check(on_slope, "a slanted ray meets the slope");
    // Down the hole: nothing (no ground, no solid)
    const vec3_t hole = engine_point(-6.0f, -6.0f);
    const Ray pit = {{hole.x, 500.0f, hole.z}, {0.0f, -1.0f, 0.0f}, 2000.0f};
    const bool through = !collision_raycast(v.world, &pit, COLLISION_LAYER_ENV, &r);
    debugf("TERRAIN_QUERY,hole,through=%d,where=%d\n", through, heightfield_where(hf, hole.x, hole.z));
    check(through && heightfield_where(hf, hole.x, hole.z) == HEIGHTFIELD_HOLE_CELL, "a ray down the hole meets nothing");
    // The ground and the slope under the walker, as a HUD shows them
    char line[64];
    heightfield_debug_describe(hf, v.feet.x, v.feet.z, line, sizeof(line));
    debugf("TERRAIN_QUERY,hud,%s\n", line);
}

static void tour_frame(void) {
    step_frames++;
    ball_frame();
    switch (step) {
    case STEP_WAIT: {
        if (elapsed < SETTLE_S) return;
        TerrainView v;
        terrain_view(&v);
        debugf("TERRAIN_META,cols=%u,rows=%u,spacing=%.0f,bytes=%u,posts=%u,boxes=%u,min=%.1f,max=%.1f,heap=%d\n",
               v.field->cols, v.field->rows, (double)v.field->spacing, (unsigned)heightfield_bytes(v.field),
               v.field->post_count, v.field->box_count, (double)v.field->min_y, (double)v.field->max_y, heap_used());
        check(v.field->cols == 17 && v.field->rows == 17 && v.field->post_count == 3 && v.field->box_count == 2,
              "the field as built");
        terrain_drop_ball(BALL_AT_X * U, -BALL_AT_Y * U);
        remote_screenshot("terrain_start");
        start_leg(0);
        break;
    }
    case STEP_WALK:
        if (leg < LEGS) {
            walk_frame();
            return;
        }
        if (!ball_reported) return;     // the ball's checks end first
        queries();
        terrain_show_grid(true);
        debug_menu_set_item(DBG_ITEM_RDP_CHECK, 1);     // from the next frame boundary
        debugf("TERRAIN_VALIDATOR,on\n");
        break;
    case STEP_GRID: {
        if (step_frames == GRID_FRAMES / 2) remote_screenshot("terrain_grid");
        if (step_frames < GRID_FRAMES) return;
        TerrainView v;
        terrain_view(&v);
        debugf("TERRAIN_DEBUG,lines=%d\n", v.grid_lines);
        check(v.grid_lines > 0, "the field's grid is drawn");
        debug_menu_set_item(DBG_ITEM_RDP_CHECK, 0);
        debugf("TERRAIN_VALIDATOR,off\n");
        terrain_show_grid(false);
        testbed_request_reset_soak();
        break;
    }
    case STEP_SOAK:                     // testbed.c logs SOAK,...,delta=
        if (step_frames < 2 || testbed_busy()) return;
        debugf("TERRAIN,END,checks=%d,failed=%d\n", checks, failed);
        break;
    default:
        return;
    }
    step++;
    step_frames = 0;
}
#endif // ENGINE_TOUR

void terrain_check_frame(float dt) {
    elapsed += dt;
#if ENGINE_TOUR
    tour_frame();
#endif
    if (elapsed >= next_row) {
        next_row += ROW_PERIOD_S;
        row();
    }
}

#else

void terrain_check_frame(float dt) {
    (void)dt;
}

#endif

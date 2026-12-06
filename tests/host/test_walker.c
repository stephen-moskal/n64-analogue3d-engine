#include "test.h"
#include "collision/walker.h"
#include "collision/heightfield.h"
#include <float.h>
#include <stdlib.h>
#include <string.h>

// Fields of 9 x 9 samples, 10 units apart from (0, 0); a walker of radius 2,
// 10 tall, steps of 1, slopes up to 0.8, drops of 2
#define S 9
static int16_t grid[S * S], grid2[S * S];
static HeightField field, field2;
static CollisionWorld world;
static const WalkerDef W = {WALKER_DEF_DEFAULT_FIELDS, .radius = 2.0f, .height = 10.0f, .step_height = 1.0f,
                            .max_slope = 0.8f, .max_drop = 2.0f};

static int setup(int16_t (*h)(int i, int j)) {
    for (int j = 0; j < S; j++)
        for (int i = 0; i < S; i++) grid[j * S + i] = h(i, j);
    heightfield_init(&field, &HEIGHTFIELD_DEF(.samples = grid, .cols = S, .rows = S, .spacing = 10.0f));
    collision_world_init(&world);
    return collision_add_heightfield(&world, &field, COLLISION_LAYER_ENV, COLLISION_LAYER_ALL, NULL);
}

static int16_t flat0(int i, int j) { (void)i; (void)j; return 0; }
static int16_t gentle(int i, int j) { (void)j; return (int16_t)(i * 5); }        // slope 0.5 along x
static int16_t steep(int i, int j) { (void)j; return (int16_t)(i * 20); }        // slope 2 along x
static int16_t cliff(int i, int j) { (void)j; return (int16_t)(i < 4 ? 0 : 50); } // a step of 50 over x = 30..40

static void test_flat_and_climb(void) {
    setup(flat0);
    WalkerResult r;
    CHECK(walker_move(&W, &world, (vec3_t){20, 0, 20}, 3, 0, &r));
    CHECK_NEAR(r.position.x, 23.0f, 1e-5);
    CHECK(r.grounded && r.hits == 0 && r.obstacle == -1);
    CHECK_NEAR(r.ground_normal.y, 1.0f, 1e-6);
    CHECK(!walker_move(&W, &world, (vec3_t){20, 0, 20}, 0, 0, &r));   // no step: the ground under the feet
    CHECK(r.grounded);
    setup(gentle);
    CHECK(walker_move(&W, &world, (vec3_t){20, 10, 20}, 3, 0, &r));
    CHECK_NEAR(r.position.y, 11.5f, 1e-4);                // on the slope, at its height
    CHECK_NEAR(r.ground_slope, 0.5f, 1e-4);
}

// Flat to x = 20, then rising 2 per unit (too steep for W)
static int16_t foothill(int i, int j) { (void)j; return (int16_t)(i <= 2 ? 0 : (i - 2) * 20); }

static void test_slope_limits(void) {
    // On the steep slope everywhere, the slope along the step (the valley's
    // rule): up refused, across the contour taken, down too steep
    setup(steep);
    WalkerResult r;
    WalkerDef along = W;
    along.steep = WALKER_STEEP_ALONG_STEP;
    CHECK(!walker_move(&along, &world, (vec3_t){20, 40, 20}, 1, 0, &r));
    CHECK((r.hits & WALKER_HIT_SLOPE) && (r.hits & WALKER_BLOCKED));
    CHECK_NEAR(r.position.x, 20.0f, 0);
    CHECK_NEAR(r.wall_normal.x, -1.0f, 1e-5);             // the slope faces the walker
    // At a slant (a rise of 2 over 1.12: past 0.8 x 1.12 + the slack): along the contour, level
    CHECK(walker_move(&along, &world, (vec3_t){20, 40, 20}, 1, 0.5f, &r));
    CHECK(r.hits & WALKER_SLID);
    CHECK_NEAR(r.position.x, 20.0f, 1e-4);
    CHECK_NEAR(r.position.z, 20.5f, 1e-4);
    CHECK_NEAR(r.position.y, 40.0f, 1e-4);
    CHECK(!walker_move(&along, &world, (vec3_t){20, 40, 20}, -0.5f, 0, &r));   // down: too steep, a ledge
    CHECK(r.hits & WALKER_HIT_LEDGE);
    // A slope of 2 against limits of 2.01 and 1.99, with no slack
    WalkerDef shallow = along;
    shallow.slope_slack = 0.0f;
    shallow.max_slope = 2.01f;
    CHECK(walker_move(&shallow, &world, (vec3_t){20, 40, 20}, 1, 0, &r));
    shallow.max_slope = 1.99f;
    CHECK(!walker_move(&shallow, &world, (vec3_t){20, 40, 20}, 1, 0, &r));
    // Standing on it with the default rule (WALKER_STEEP_REFUSE): only down, and any way down
    CHECK(!walker_move(&W, &world, (vec3_t){20, 40, 20}, 0, 1, &r));         // level: refused
    CHECK(walker_move(&W, &world, (vec3_t){20, 40, 20}, -2.0f, 0, &r));     // straight down: taken
    CHECK_NEAR(r.position.y, 36.0f, 1e-4);

    // From flat ground to the foot of a hill too steep to stand on
    setup(foothill);
    CHECK(!walker_move(&W, &world, (vec3_t){19, 0, 20}, 2, 0, &r));        // up it: refused
    CHECK((r.hits & WALKER_HIT_SLOPE) && (r.hits & WALKER_BLOCKED));
    // At a slant: the contour would lie on the hill; the refused step slides
    // along its foot instead (along z, on the flat)
    CHECK(walker_move(&W, &world, (vec3_t){19, 0, 20}, 2, 1, &r));
    CHECK(r.hits & WALKER_SLID);
    CHECK_NEAR(r.position.x, 19.0f, 1e-4);
    CHECK_NEAR(r.position.z, 21.0f, 1e-4);
    // Along the axes: the same here
    WalkerDef axes = W;
    axes.slide = WALKER_SLIDE_AXES;
    CHECK(walker_move(&axes, &world, (vec3_t){19, 0, 20}, 2, 1, &r));
    CHECK_NEAR(r.position.z, 21.0f, 1e-4);
    // No slide: refused whole
    WalkerDef none = W;
    none.slide = WALKER_SLIDE_NONE;
    CHECK(!walker_move(&none, &world, (vec3_t){19, 0, 20}, 2, 1, &r));
    // Short steps do not climb it: the step height is not granted between two
    // points of the terrain (only the small slack)
    vec3_t f = {19, 0, 20};
    for (int k = 0; k < 20; k++) {
        walker_move(&W, &world, f, 0.5f, 0, &r);
        f = r.position;
    }
    CHECK(f.x <= 20.0f && f.y == 0.0f);
}

static void test_ledges(void) {
    setup(cliff);
    WalkerResult r;
    // From the top toward the drop: steps on the top are taken, the drop is refused
    CHECK(walker_move(&W, &world, (vec3_t){45, 50, 20}, -3, 0, &r));
    CHECK_NEAR(r.position.y, 50.0f, 1e-4);
    CHECK(!walker_move(&W, &world, (vec3_t){41, 50, 20}, -3, 0, &r));
    CHECK(r.hits & WALKER_HIT_LEDGE);
    CHECK_NEAR(r.wall_normal.x, 1.0f, 1e-5);              // back up, toward the walker
    // Stepping off: taken, in the air at the start's height, the ground below reported
    WalkerDef off = W;
    off.ledges = WALKER_LEDGE_STEP_OFF;
    off.max_step = 3.0f;                                  // one step
    CHECK(walker_move(&off, &world, (vec3_t){41, 50, 20}, -3, 0, &r));
    CHECK((r.hits & WALKER_LEFT_GROUND) && !r.grounded);
    CHECK_NEAR(r.position.y, 50.0f, 0);
    CHECK_NEAR(r.ground_y, 40.0f, 1e-3);                  // the cliff's face at x = 38: 0.8 of the way up
    // In sub-steps (of the radius, 2: two of 1.5) it leaves the ground at the first
    off.max_step = 0.0f;
    CHECK(walker_move(&off, &world, (vec3_t){41, 50, 20}, -3, 0, &r));
    CHECK((r.hits & WALKER_LEFT_GROUND) && !r.grounded);
    CHECK_NEAR(r.position.x, 39.5f, 1e-4);
    CHECK_NEAR(r.ground_y, 47.5f, 1e-3);
    // Up the cliff: too high
    CHECK(!walker_move(&W, &world, (vec3_t){29, 0, 20}, 3, 0, &r));
    CHECK(r.hits & WALKER_HIT_SLOPE);
}

static void test_holes_and_edges(void) {
    setup(flat0);
    grid[4 * S + 4] = HEIGHTFIELD_HOLE;                   // the cells around (40, 40)
    WalkerResult r;
    WalkerDef one = W;                                    // whole steps: the refusal itself
    one.max_step = 5.0f;
    CHECK(!walker_move(&one, &world, (vec3_t){28, 0, 35}, 4, 0, &r));
    CHECK((r.hits & WALKER_HIT_EDGE) && (r.hits & WALKER_BLOCKED));
    // At a slant into the hole: along the axis that stays out of it
    CHECK(walker_move(&one, &world, (vec3_t){28, 0, 35}, 4, 2, &r));
    CHECK(r.hits & WALKER_SLID);
    CHECK_NEAR(r.position.x, 28.0f, 1e-4);
    CHECK_NEAR(r.position.z, 37.0f, 1e-4);
    // In sub-steps (two of 2) the walker comes to within one of the hole,
    // then is refused: it moved, so the edge is reported without BLOCKED
    CHECK(walker_move(&W, &world, (vec3_t){27, 0, 35}, 4, 0, &r));
    CHECK((r.hits & WALKER_HIT_EDGE) && !(r.hits & WALKER_BLOCKED));
    CHECK_NEAR(r.position.x, 29.0f, 1e-4);
    CHECK(walker_move(&W, &world, (vec3_t){28, 0, 35}, 4, 2, &r));     // three of (1.33, 0.67)
    CHECK((r.hits & WALKER_SLID) && r.position.x < 30.0f && r.position.x > 28.0f);
    CHECK_NEAR(r.position.z, 37.0f, 1e-4);
    // Off the field's edge
    CHECK(!walker_move(&W, &world, (vec3_t){79, 0, 20}, 3, 0, &r));
    CHECK(r.hits & WALKER_HIT_EDGE);
    WalkerDef off = W;
    off.ledges = WALKER_LEDGE_STEP_OFF;
    CHECK(walker_move(&off, &world, (vec3_t){28, 0, 35}, 4, 0, &r));
    CHECK(!r.grounded && (r.hits & WALKER_LEFT_GROUND));
}

// Boxes: a wall slid along, a low box stepped onto, a bridge walked under
static void test_boxes(void) {
    setup(flat0);
    const int wall = collision_add_aabb(&world, (vec3_t){30, -5, 0}, (vec3_t){32, 20, 80}, COLLISION_LAYER_ENV,
                                        COLLISION_LAYER_ALL, NULL);
    WalkerResult r;
    CHECK(walker_move(&W, &world, (vec3_t){25, 0, 20}, 3.5f, 3, &r));
    CHECK(r.hits & WALKER_HIT_OBSTACLE);
    CHECK(r.obstacle == wall);
    CHECK_NEAR(r.position.x, 28.0f, 1e-4);                // the face less the radius
    CHECK_NEAR(r.position.z, 23.0f, 1e-4);                // slid along it
    CHECK_NEAR(r.wall_normal.x, -1.0f, 1e-5);
    // On another layer: not in the walker's mask
    world.colliders[wall].layer = COLLISION_LAYER_DEFAULT;
    CHECK(walker_move(&W, &world, (vec3_t){25, 0, 20}, 3.5f, 3, &r));
    CHECK_NEAR(r.position.x, 28.5f, 1e-4);
    collision_remove(&world, wall);
    // A step of 0.8 (under step_height 1): stood on
    collision_add_aabb(&world, (vec3_t){40, -1, 0}, (vec3_t){50, 0.8f, 80}, COLLISION_LAYER_ENV, COLLISION_LAYER_ALL, NULL);
    CHECK(walker_move(&W, &world, (vec3_t){38, 0, 20}, 3, 0, &r));
    CHECK_NEAR(r.position.y, 0.8f, 1e-5);
    CHECK_NEAR(r.position.x, 41.0f, 1e-5);
    // ... and off it again: a drop of 0.8 onto the terrain, within max_drop
    CHECK(walker_move(&W, &world, (vec3_t){41, 0.8f, 20}, -3, 0, &r));
    CHECK_NEAR(r.position.y, 0.0f, 1e-5);
    // A bridge whose underside is above the head: walked under
    collision_add_aabb(&world, (vec3_t){60, 12, 0}, (vec3_t){70, 14, 80}, COLLISION_LAYER_ENV, COLLISION_LAYER_ALL, NULL);
    CHECK(walker_move(&W, &world, (vec3_t){58, 0, 20}, 4, 0, &r));
    CHECK_NEAR(r.position.x, 62.0f, 1e-5);
    CHECK_NEAR(r.position.y, 0.0f, 1e-5);
    // ... and from its deck, the deck is the ground
    CHECK(walker_move(&W, &world, (vec3_t){62, 14, 20}, 2, 0, &r));
    CHECK_NEAR(r.position.y, 14.0f, 1e-5);
    WalkerGround g;
    CHECK(walker_ground(&W, &world, 65.0f, 20.0f, HEIGHTFIELD_FAR, &g) && g.y == 14.0f);
    CHECK(walker_ground(&W, &world, 65.0f, 20.0f, 5.0f, &g) && g.y == 0.0f);
    CHECK(!walker_ground(&W, &world, 500.0f, 20.0f, HEIGHTFIELD_FAR, &g));
}

// Spheres: the circle where the body meets them; above the head, nothing
static void test_spheres(void) {
    setup(flat0);
    const int s = collision_add_sphere(&world, (vec3_t){40, 5, 40}, 3.0f, COLLISION_LAYER_ENV, COLLISION_LAYER_ALL, NULL);
    WalkerResult r;
    CHECK(walker_move(&W, &world, (vec3_t){33, 0, 40}, 3, 0, &r));
    CHECK(r.obstacle == s);
    CHECK_NEAR(r.position.x, 35.0f, 1e-4);                // 3 + 2 from its centre
    collision_update_sphere(&world, s, (vec3_t){40, 14, 40});   // its circle at the head (10): sqrt(9 - 16) < 0
    CHECK(walker_move(&W, &world, (vec3_t){33, 0, 40}, 3, 0, &r));
    CHECK_NEAR(r.position.x, 36.0f, 1e-4);
    collision_update_sphere(&world, s, (vec3_t){40, 12, 40});   // 2 above the head: a circle of sqrt(5)
    CHECK(walker_move(&W, &world, (vec3_t){33, 0, 40}, 3, 0, &r));
    CHECK_NEAR(r.position.x, 40.0f - sqrtf(5.0f) - 2.0f, 1e-4);
}

// A field's posts and boxes are obstacles too; past COLLISION_MAX_COLLIDERS
static void test_field_solids(void) {
    static HeightFieldPost posts[100];
    for (int k = 0; k < 100; k++) posts[k] = (HeightFieldPost){5.0f + (k % 10) * 7.0f, 5.0f + (k / 10) * 7.0f, 1.0f, -1.0f, 30.0f};
    for (int k = 0; k < S * S; k++) grid[k] = 0;
    heightfield_init(&field, &HEIGHTFIELD_DEF(.samples = grid, .cols = S, .rows = S, .spacing = 10.0f,
                                              .posts = posts, .post_count = 100));
    collision_world_init(&world);
    const int h = collision_add_heightfield(&world, &field, COLLISION_LAYER_ENV, COLLISION_LAYER_ALL, NULL);
    WalkerResult r;
    CHECK(walker_move(&W, &world, (vec3_t){8.0f, 0, 61.0f}, 1.5f, 0.0f, &r));    // toward the post at (12, 61)
    CHECK(r.hits & WALKER_HIT_OBSTACLE);
    CHECK(r.obstacle == h);
    const float dx = r.position.x - 12.0f, dz = r.position.z - 61.0f;
    CHECK_NEAR(sqrtf(dx * dx + dz * dz), 3.0f, 1e-3);     // the post's radius and the walker's
}

// Two fields over one rectangle, one 30 above the other: the one within reach
static int16_t flat30(int i, int j) { (void)i; (void)j; return 30; }
static void test_two_fields(void) {
    setup(flat0);
    for (int k = 0; k < S * S; k++) grid2[k] = flat30(0, 0);
    heightfield_init(&field2, &HEIGHTFIELD_DEF(.samples = grid2, .cols = S, .rows = S, .spacing = 10.0f));
    collision_add_heightfield(&world, &field2, COLLISION_LAYER_ENV, COLLISION_LAYER_ALL, NULL);
    WalkerResult r;
    CHECK(walker_move(&W, &world, (vec3_t){20, 0, 20}, 3, 0, &r) && r.position.y == 0.0f);
    CHECK(walker_move(&W, &world, (vec3_t){20, 30, 20}, 3, 0, &r) && r.position.y == 30.0f);
}

// --- The valley's first walk (valley_scene.c at 9d1d130, before H1), as the
// reference: the same steps with WALKER_SLIDE_AXES, a step and a drop of 0.2,
// one push-out pass, must land where it did
#define VS 17
#define VU 64.0f
static int16_t vgrid[VS * VS];
static HeightField vfield;
static const HeightFieldPost vposts[] = {{-192, -300, 40, -10, 400}, {150, -620, 32, -10, 400}, {0, -800, 70, -10, 400}};
static const ColliderAABB vboxes[] = {{{-166, -10, -700}, {-128, 300, -500}}, {{128, -10, -700}, {166, 300, -500}}};

static float old_ground(float ex, float ez) {
    float gx = (ex - vfield.origin_x) / VU, gy = (ez - vfield.origin_z) / VU;
    if (gx < 0.0f) gx = 0.0f;
    if (gy < 0.0f) gy = 0.0f;
    if (gx > VS - 1.001f) gx = VS - 1.001f;
    if (gy > VS - 1.001f) gy = VS - 1.001f;
    const int ix = (int)gx, iy = (int)gy;
    const float fx = gx - ix, fy = gy - iy;
    const int16_t *h = vgrid;
    const float a = h[iy * VS + ix] + (h[iy * VS + ix + 1] - h[iy * VS + ix]) * fx;
    const float b = h[(iy + 1) * VS + ix] + (h[(iy + 1) * VS + ix + 1] - h[(iy + 1) * VS + ix]) * fx;
    return a + (b - a) * fy;
}

static bool old_walkable(float from_h, float ex, float ez, float len) {
    return fabsf(old_ground(ex, ez) - from_h) <= 0.78f * len + 0.2f;
}

static void old_step(float *x, float *z, float dx, float dz, float radius) {
    const float len = sqrtf(dx * dx + dz * dz);
    if (len < 0.01f) return;
    const float h = old_ground(*x, *z);
    float nx = *x + dx, nz = *z + dz;
    if (!old_walkable(h, nx, nz, len)) {
        if (old_walkable(h, nx, *z, fabsf(dx)))      nz = *z;
        else if (old_walkable(h, *x, nz, fabsf(dz))) nx = *x;
        else return;
    }
    for (unsigned i = 0; i < sizeof(vposts) / sizeof(vposts[0]); i++) {
        const float r = vposts[i].radius + radius;
        const float ddx = nx - vposts[i].x, ddz = nz - vposts[i].z, d2 = ddx * ddx + ddz * ddz;
        if (d2 < r * r && d2 > 0.0001f) {
            const float d = sqrtf(d2);
            nx = vposts[i].x + ddx * r / d;
            nz = vposts[i].z + ddz * r / d;
        }
    }
    for (unsigned i = 0; i < sizeof(vboxes) / sizeof(vboxes[0]); i++) {
        const float x0 = vboxes[i].min.x - radius, x1 = vboxes[i].max.x + radius;
        const float z0 = vboxes[i].min.z - radius, z1 = vboxes[i].max.z + radius;
        if (nx <= x0 || nx >= x1 || nz <= z0 || nz >= z1) continue;
        const float left = nx - x0, right = x1 - nx, near = nz - z0, far = z1 - nz;
        if (left <= right && left <= near && left <= far) nx = x0;
        else if (right <= near && right <= far)           nx = x1;
        else if (near <= far)                             nz = z0;
        else                                              nz = z1;
    }
    *x = nx;
    *z = nz;
}

static void test_valley_walk_reference(void) {
    // Terraces along -z, steep sides, a little unevenness; samples one engine unit apart in height
    for (int j = 0; j < VS; j++) {
        for (int i = 0; i < VS; i++) {
            const int side = abs(i - VS / 2);
            const int terrace = j < 6 ? 192 : j < 11 ? 96 : 0;      // rows run along +z: the high terrace first
            const int slope = side > 5 ? (side - 5) * 60 : 0;      // 60 per 64: 0.94, too steep
            vgrid[j * VS + i] = (int16_t)(terrace + slope + ((i * 37 + j * 11) % 7) - 3);
        }
    }
    heightfield_init(&vfield, &HEIGHTFIELD_DEF(.samples = vgrid, .cols = VS, .rows = VS, .spacing = VU,
                                               .origin_x = -8 * VU, .origin_z = -(VS - 1) * VU, .posts = vposts,
                                               .post_count = 3, .boxes = vboxes, .box_count = 2));
    collision_world_init(&world);
    collision_add_heightfield(&world, &vfield, COLLISION_LAYER_ENV, COLLISION_LAYER_ALL, NULL);
    const WalkerDef valley = WALKER_DEF(.radius = 22.4f, .height = 115.0f, .step_height = 0.2f, .max_slope = 0.78f,
                                        .slope_slack = 0.2f, .max_drop = 0.2f, .slide = WALKER_SLIDE_AXES,
                                        .steep = WALKER_STEEP_ALONG_STEP, .iterations = 1);
    float ox = 0.0f, oz = -150.0f;                         // the old walk
    vec3_t feet = {0.0f, 0.0f, -150.0f};                   // the walker's
    WalkerGround g;
    CHECK(walker_ground(&valley, &world, feet.x, feet.z, HEIGHTFIELD_FAR, &g));
    feet.y = g.y;
    float yaw = 0.0f, worst = 0.0f;
    int moved = 0, slid = 0, pushed = 0;
    for (int step = 0; step < 3000; step++) {
        // Forward, turning now and then, sometimes running into the sides
        yaw += ((step / 90) % 4 == 1) ? 0.03f : ((step / 90) % 4 == 3) ? -0.035f : 0.0f;
        const float speed = (step / 250) % 2 ? 11.5f : 4.8f;
        const float dx = sinf(yaw) * speed, dz = -cosf(yaw) * speed;
        old_step(&ox, &oz, dx, dz, 22.4f);
        WalkerResult r;
        moved += walker_move(&valley, &world, feet, dx, dz, &r);
        slid += (r.hits & WALKER_SLID) != 0;
        pushed += (r.hits & WALKER_HIT_OBSTACLE) != 0;
        const vec3_t before = feet;
        feet = r.position;
        const float e = fabsf(feet.x - ox) + fabsf(feet.z - oz);
        if (e > 0.01f && worst <= 0.01f)
            printf("  first difference at step %d: from (%.3f, %.3f, %.3f) by (%.3f, %.3f): old (%.3f, %.3f), "
                   "walker (%.3f, %.3f) hits 0x%x; old ground there %.3f, at the start %.3f\n", step,
                   (double)before.x, (double)before.y, (double)before.z, (double)dx, (double)dz, (double)ox,
                   (double)oz, (double)feet.x, (double)feet.z, r.hits, (double)old_ground(ox, oz),
                   (double)old_ground(before.x, before.z));
        if (e > worst) worst = e;
        if (step % 500 == 499) {
            yaw += 3.14159f;                                // turn round
        }
        // Keep both inside the field as the old table's clamp did (the field is smaller here)
        if (oz < -(VS - 2) * VU || oz > -VU || ox < -7 * VU || ox > 7 * VU) {
            ox = 0.0f; oz = -150.0f;
            feet = (vec3_t){0.0f, 0.0f, -150.0f};
            walker_ground(&valley, &world, feet.x, feet.z, HEIGHTFIELD_FAR, &g);
            feet.y = g.y;
            yaw += 1.0f;
        }
    }
    printf("  valley reference walk: %d moves, %d slides, %d push-outs, largest difference %.4f units\n", moved,
           slid, pushed, (double)worst);
    CHECK(moved > 1000 && slid > 10 && pushed > 0);
    CHECK(worst < 0.01f);
}

static bool finite_result(const WalkerResult *r) {
    return isfinite(r->position.x) && isfinite(r->position.y) && isfinite(r->position.z) && isfinite(r->ground_y) &&
           isfinite(r->ground_slope) && isfinite(r->ground_normal.x) && isfinite(r->ground_normal.y) &&
           isfinite(r->ground_normal.z);
}

// A tree at the foot of a slope too steep to walk (the review's case): the
// step lands on the flat, the post pushes it onto the slope; the walker must
// not take a surface it was never given (the probe's `over`) nor stand on
// the slope: the step is blocked and every number of the result is finite
static void test_push_onto_steep(void) {
    static const HeightFieldPost tree[] = {{17.5f, 40.0f, 1.0f, -1.0f, 30.0f}};
    for (int j = 0; j < S; j++)
        for (int i = 0; i < S; i++) grid[j * S + i] = foothill(i, j);
    CHECK(heightfield_init(&field, &HEIGHTFIELD_DEF(.samples = grid, .cols = S, .rows = S, .spacing = 10.0f,
                                                    .posts = tree, .post_count = 1)));
    collision_world_init(&world);
    collision_add_heightfield(&world, &field, COLLISION_LAYER_ENV, COLLISION_LAYER_ALL, NULL);
    WalkerResult r;
    memset(&r, 0xFE, sizeof(r));                          // the toolchain's pattern, as on the console
    CHECK(!walker_move(&W, &world, (vec3_t){19.9f, 0, 38}, 0, 1.9f, &r));
    CHECK(finite_result(&r));
    CHECK((r.hits & WALKER_HIT_OBSTACLE) && (r.hits & WALKER_BLOCKED));
    CHECK(r.position.x == 19.9f && r.position.z == 38.0f && r.position.y == 0.0f);
    CHECK(r.grounded && r.ground_slope <= W.max_slope);
    // Along the slope's own rule (the slope along the step) the push onto it is taken: finite, on the slope
    WalkerDef along = W;
    along.steep = WALKER_STEEP_ALONG_STEP;
    walker_move(&along, &world, (vec3_t){19.9f, 0, 38}, 0, 1.9f, &r);
    CHECK(finite_result(&r));
}

// Long steps are cut into sub-steps of at most max_step (default: the
// radius): a run at 300 units a second, 10 a step at 30 steps a second and 5
// at 60, does not come out on the far side of a wall 2 thick or of a post
static void test_no_tunnel(void) {
    for (int k = 0; k < S * S; k++) grid[k] = 0;
    static const HeightFieldPost post[] = {{70.0f, 20.0f, 1.0f, -1.0f, 30.0f}};
    heightfield_init(&field, &HEIGHTFIELD_DEF(.samples = grid, .cols = S, .rows = S, .spacing = 10.0f,
                                              .posts = post, .post_count = 1));
    collision_world_init(&world);
    collision_add_heightfield(&world, &field, COLLISION_LAYER_ENV, COLLISION_LAYER_ALL, NULL);
    collision_add_aabb(&world, (vec3_t){50, -5, 40}, (vec3_t){52, 50, 80}, COLLISION_LAYER_ENV, COLLISION_LAYER_ALL,
                       NULL);
    WalkerResult r;
    for (int rate = 30; rate <= 60; rate += 30) {
        const float step = 300.0f / (float)rate;
        vec3_t f = {40, 0, 60};                           // toward the wall
        for (int k = 0; k < 20; k++) {
            walker_move(&W, &world, f, step, 0, &r);
            f = r.position;
        }
        CHECK_NEAR(f.x, 48.0f, 1e-3);                     // its face less the radius
        f = (vec3_t){60, 0, 20};                          // straight at the post's axis
        for (int k = 0; k < 20; k++) {
            walker_move(&W, &world, f, step, 0, &r);
            f = r.position;
        }
        CHECK(f.x <= 67.0f + 1e-3f);                      // not past it
    }
    // Without the sub-steps a step of 10 passes through the wall: what max_step prevents
    WalkerDef whole = W;
    whole.max_step = 1000.0f;
    walker_move(&whole, &world, (vec3_t){45, 0, 60}, 10, 0, &r);
    CHECK(r.position.x > 52.0f);
    // A step longer than WALKER_MAX_SUBSTEPS x max_step is cut into that many
    walker_move(&W, &world, (vec3_t){10, 0, 10}, 30, 0, &r);
    CHECK_NEAR(r.position.x, 40.0f, 1e-4);
}

// Still overlapping when the passes run out (a gap narrower than the body):
// flagged, and the feet stay where they were
static void test_unresolved(void) {
    setup(flat0);
    collision_add_aabb(&world, (vec3_t){40, -5, 30}, (vec3_t){60, 50, 39}, COLLISION_LAYER_ENV, COLLISION_LAYER_ALL, NULL);
    collision_add_aabb(&world, (vec3_t){40, -5, 41}, (vec3_t){60, 50, 50}, COLLISION_LAYER_ENV, COLLISION_LAYER_ALL, NULL);
    WalkerResult r;
    CHECK(!walker_move(&W, &world, (vec3_t){50, 0, 40}, 0, 0.5f, &r));
    CHECK((r.hits & WALKER_UNRESOLVED) && (r.hits & WALKER_BLOCKED));
    CHECK(r.position.x == 50.0f && r.position.z == 40.0f);
    // Outside the gap a push that resolves is not flagged
    CHECK(walker_move(&W, &world, (vec3_t){35, 0, 40}, 3.5f, 0, &r));
    CHECK(!(r.hits & WALKER_UNRESOLVED));
    CHECK_NEAR(r.position.x, 38.0f, 1e-4);
}

// Trigger colliders have no physical response: neither ground nor wall
static void test_triggers(void) {
    setup(flat0);
    const int wall = collision_add_aabb(&world, (vec3_t){30, -5, 0}, (vec3_t){32, 20, 80}, COLLISION_LAYER_ENV,
                                        COLLISION_LAYER_ALL, NULL);
    const int step = collision_add_aabb(&world, (vec3_t){50, -1, 0}, (vec3_t){60, 0.8f, 80}, COLLISION_LAYER_ENV,
                                        COLLISION_LAYER_ALL, NULL);
    collision_set_trigger(&world, wall, true);
    collision_set_trigger(&world, step, true);
    WalkerResult r;
    CHECK(walker_move(&W, &world, (vec3_t){27, 0, 20}, 4, 0, &r));
    CHECK_NEAR(r.position.x, 31.0f, 1e-5);                // through the trigger wall
    CHECK(!(r.hits & WALKER_HIT_OBSTACLE));
    CHECK(walker_move(&W, &world, (vec3_t){52, 0, 20}, 1, 0, &r));
    CHECK_NEAR(r.position.y, 0.0f, 1e-6);                 // not standing on the trigger step
    WalkerGround g;
    CHECK(walker_ground(&W, &world, 55.0f, 20.0f, HEIGHTFIELD_FAR, &g) && g.y == 0.0f);
}

void run_walker_tests(void) {
    RUN_TEST(test_flat_and_climb);
    RUN_TEST(test_slope_limits);
    RUN_TEST(test_ledges);
    RUN_TEST(test_holes_and_edges);
    RUN_TEST(test_boxes);
    RUN_TEST(test_spheres);
    RUN_TEST(test_field_solids);
    RUN_TEST(test_two_fields);
    RUN_TEST(test_push_onto_steep);
    RUN_TEST(test_no_tunnel);
    RUN_TEST(test_unresolved);
    RUN_TEST(test_triggers);
    RUN_TEST(test_valley_walk_reference);
}

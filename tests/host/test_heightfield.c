#include "test.h"
#include "collision/heightfield.h"
#include "physics/physics.h"
#include <float.h>
#include <stdlib.h>
#include <string.h>

extern int heightfield_test_cells;     // HEIGHTFIELD_TEST_HOOKS: cells the last surface ray tested

// Fields of up to 9 x 9 samples, 10 world units apart, from (0, 0); a height
// step of 1 unit unless a test says otherwise
#define S 9
static int16_t grid[S * S];

static HeightField make(int cols, int rows, int16_t (*h)(int i, int j)) {
    for (int j = 0; j < rows; j++)
        for (int i = 0; i < cols; i++) grid[j * cols + i] = h(i, j);
    HeightField hf;
    CHECK(heightfield_init(&hf, &HEIGHTFIELD_DEF(.samples = grid, .cols = cols, .rows = rows, .spacing = 10.0f)));
    return hf;
}

static int16_t flat(int i, int j) { (void)i; (void)j; return 50; }
static int16_t ramp(int i, int j) { (void)j; return (int16_t)(i * 5); }       // rises 5 per 10 along x: slope 0.5
static int16_t ridge(int i, int j) { (void)j; return (int16_t)(40 - abs(i - 4) * 10); }   // peak at x = 40: slope 1
static int16_t bumps(int i, int j) { return (int16_t)(((i * 7 + j * 13) % 11) * 4 + (i == j ? 20 : 0)); }

static Ray ray(float ox, float oy, float oz, float dx, float dy, float dz, float len) {
    vec3_t d = {dx, dy, dz};
    d = vec3_normalize(&d);
    return (Ray){{ox, oy, oz}, d, len};
}

static void test_flat(void) {
    HeightField hf = make(S, S, flat);
    float y = 0.0f;
    CHECK(heightfield_height(&hf, 33.3f, 47.0f, &y));
    CHECK_NEAR(y, 50.0f, 1e-4);
    HeightFieldSample s;
    CHECK(heightfield_sample(&hf, 5.0f, 5.0f, &s));
    CHECK_NEAR(s.normal.y, 1.0f, 1e-6);
    CHECK_NEAR(s.slope, 0.0f, 1e-6);
    CHECK(heightfield_where(&hf, 40.0f, 40.0f) == HEIGHTFIELD_OVER);
    CHECK_NEAR(hf.min_y, 50.0f, 0) ;
    CHECK_NEAR(hf.max_y, 50.0f, 0);
}

static void test_ramp(void) {
    HeightField hf = make(S, S, ramp);
    float y;
    CHECK(heightfield_height(&hf, 25.0f, 13.0f, &y));
    CHECK_NEAR(y, 12.5f, 1e-4);                           // linear: bilinear is exact
    HeightFieldSample s;
    CHECK(heightfield_sample(&hf, 25.0f, 13.0f, &s));
    CHECK_NEAR(s.slope, 0.5f, 1e-5);
    CHECK_NEAR(s.grad_x, 0.5f, 1e-5);
    CHECK_NEAR(s.grad_z, 0.0f, 1e-6);
    CHECK_NEAR(s.normal.x, -0.5f / sqrtf(1.25f), 1e-5);   // leaning away from the rise
    CHECK_NEAR(s.normal.y, 1.0f / sqrtf(1.25f), 1e-5);
    // A height step of 0.5 and a base of 100 scale every answer
    HeightField hs;
    CHECK(heightfield_init(&hs, &HEIGHTFIELD_DEF(.samples = grid, .cols = S, .rows = S, .spacing = 10.0f,
                                                 .height_scale = 0.5f, .height_base = 100.0f)));
    CHECK(heightfield_height(&hs, 25.0f, 13.0f, &y));
    CHECK_NEAR(y, 106.25f, 1e-4);
    CHECK(heightfield_sample(&hs, 25.0f, 13.0f, &s));
    CHECK_NEAR(s.slope, 0.25f, 1e-5);
}

static void test_ridge(void) {
    HeightField hf = make(S, S, ridge);
    float y;
    CHECK(heightfield_height(&hf, 40.0f, 20.0f, &y));
    CHECK_NEAR(y, 40.0f, 1e-4);
    HeightFieldSample a, b;
    CHECK(heightfield_sample(&hf, 35.0f, 20.0f, &a));    // the near side rises along x, the far side falls
    CHECK(heightfield_sample(&hf, 45.0f, 20.0f, &b));
    CHECK_NEAR(a.grad_x, 1.0f, 1e-5);
    CHECK_NEAR(b.grad_x, -1.0f, 1e-5);
    CHECK_NEAR(a.slope, 1.0f, 1e-5);
    CHECK(a.normal.x < 0.0f && b.normal.x > 0.0f);
}

// The rectangle's edges and corners belong to it; past them there is no
// ground, or the edge's height for an EDGE_CLAMP field
static void test_edges(void) {
    HeightField hf = make(S, S, bumps);
    const float far = (S - 1) * 10.0f;
    const float corners[4][2] = {{0.0f, 0.0f}, {far, 0.0f}, {0.0f, far}, {far, far}};
    const int ci[4][2] = {{0, 0}, {S - 1, 0}, {0, S - 1}, {S - 1, S - 1}};
    for (int k = 0; k < 4; k++) {
        float y = -1.0f;
        CHECK(heightfield_height(&hf, corners[k][0], corners[k][1], &y));
        CHECK_NEAR(y, grid[ci[k][1] * S + ci[k][0]], 1e-4);
    }
    float y;
    CHECK(heightfield_height(&hf, far, 35.0f, &y));       // on the +x edge: between samples (8, 3) and (8, 4)
    CHECK_NEAR(y, 0.5f * (grid[3 * S + 8] + grid[4 * S + 8]), 1e-4);
    CHECK(heightfield_height(&hf, 35.0f, 0.0f, &y));      // on the -z edge
    CHECK_NEAR(y, 0.5f * (grid[3] + grid[4]), 1e-4);
    // Past each edge: nothing
    CHECK(!heightfield_height(&hf, -0.01f, 20.0f, &y));
    CHECK(!heightfield_height(&hf, far + 0.01f, 20.0f, &y));
    CHECK(!heightfield_height(&hf, 20.0f, -0.01f, &y));
    CHECK(!heightfield_height(&hf, 20.0f, far + 0.01f, &y));
    CHECK(heightfield_where(&hf, -5.0f, -5.0f) == HEIGHTFIELD_OUTSIDE);
    // Clamped: the nearest edge point's height, flat across the edge
    hf.edge = HEIGHTFIELD_EDGE_CLAMP;
    CHECK(heightfield_height(&hf, -50.0f, -50.0f, &y));
    CHECK_NEAR(y, grid[0], 1e-4);
    CHECK(heightfield_height(&hf, far + 500.0f, 35.0f, &y));
    CHECK_NEAR(y, 0.5f * (grid[3 * S + 8] + grid[4 * S + 8]), 1e-4);
    HeightFieldSample s;
    CHECK(heightfield_sample(&hf, far + 500.0f, 35.0f, &s));
    CHECK_NEAR(s.grad_x, 0.0f, 1e-6);                     // flat outward
    CHECK(heightfield_where(&hf, -5.0f, -5.0f) == HEIGHTFIELD_OVER);
    // A NaN coordinate is clamped to the edge, not converted (the VR4300 traps)
    const float nan = nanf("");
    CHECK(heightfield_height(&hf, nan, 5.0f, &y));
    hf.edge = HEIGHTFIELD_EDGE_NONE;
    CHECK(!heightfield_height(&hf, nan, 5.0f, &y));
    // A point moved onto the rectangle, whatever the edge rule
    float px = -30.0f, pz = 200.0f;
    CHECK(heightfield_clamp_point(&hf, &px, &pz));
    CHECK(px == 0.0f && pz == far);
    px = 12.5f, pz = 33.0f;
    CHECK(heightfield_clamp_point(&hf, &px, &pz) && px == 12.5f && pz == 33.0f);
    px = nan;
    CHECK(heightfield_clamp_point(&hf, &px, &pz) && px == 0.0f);
    HeightField empty = HEIGHTFIELD_EMPTY;
    CHECK(!heightfield_clamp_point(&empty, &px, &pz));
}

// A hole sample takes the four cells around it
static void test_holes(void) {
    HeightField hf = make(S, S, flat);
    grid[4 * S + 4] = HEIGHTFIELD_HOLE;                   // sample (4, 4): x = z = 40
    float y;
    CHECK(!heightfield_height(&hf, 35.0f, 35.0f, &y));
    CHECK(!heightfield_height(&hf, 45.0f, 45.0f, &y));
    CHECK(!heightfield_height(&hf, 45.0f, 35.0f, &y));
    CHECK(heightfield_where(&hf, 35.0f, 45.0f) == HEIGHTFIELD_HOLE_CELL);
    CHECK(heightfield_height(&hf, 25.0f, 35.0f, &y));     // the cell beside them
    CHECK(heightfield_height(&hf, 55.0f, 55.0f, &y));
    // Down through the hole: nothing; beside it: the ground
    CollisionResult r;
    Ray down = ray(40.0f, 100.0f, 40.0f, 0, -1, 0, 1000);
    CHECK(!heightfield_raycast(&hf, &down, &r));
    down.origin.x = 20.0f;
    CHECK(heightfield_raycast(&hf, &down, &r));
    CHECK_NEAR(r.distance, 50.0f, 1e-3);
    // Slanted down into the hole, then sideways under the ground: the hole's wall
    Ray in = ray(40.0f, 100.0f, 40.0f, 0.0f, -10.0f, 1.0f, 1000);   // falls 10 per 1 along z: reaches z = 50 at y = 0
    CHECK(heightfield_raycast(&hf, &in, &r));
    CHECK_NEAR(r.point.z, 50.0f, 0.05);
    CHECK(r.point.y < 50.0f);
    // The field's range leaves the hole out
    CHECK_NEAR(hf.min_y, 50.0f, 0);
}

// The point on the ray where it first meets the ground, by tiny steps (the reference)
static bool brute(const HeightField *hf, const Ray *r, float *t_out) {
    for (float t = 0.0f; t <= r->max_distance; t += 0.01f) {
        const float x = r->origin.x + r->direction.x * t, z = r->origin.z + r->direction.z * t;
        float h;
        if (heightfield_height(hf, x, z, &h) && r->origin.y + r->direction.y * t <= h) {
            *t_out = t;
            return true;
        }
    }
    return false;
}

static void test_rays(void) {
    HeightField hf = make(S, S, ramp);
    CollisionResult r;
    // Straight down onto the ramp, and from under it straight up
    Ray down = ray(25.0f, 100.0f, 30.0f, 0, -1, 0, 1000);
    CHECK(heightfield_raycast(&hf, &down, &r));
    CHECK_NEAR(r.distance, 87.5f, 1e-3);
    CHECK_NEAR(r.normal.y, 1.0f / sqrtf(1.25f), 1e-5);
    down.max_distance = 80.0f;
    CHECK(!heightfield_raycast(&hf, &down, &r));          // max_distance holds
    Ray under = ray(25.0f, 0.0f, 30.0f, 0, 1, 0, 1000);  // starts under the surface: solid, a hit at 0
    CHECK(heightfield_raycast(&hf, &under, &r));
    CHECK_NEAR(r.distance, 0.0f, 0);
    CHECK_NEAR(r.point.y, 0.0f, 0);
    Ray up = ray(25.0f, 20.0f, 30.0f, 0, 1, 0, 1000);    // above, going up: nothing
    CHECK(!heightfield_raycast(&hf, &up, &r));
    // Along the ramp, parallel to it and above: nothing; across it, down: a hit
    // whose point lies on the surface heightfield_height() answers for
    Ray along = ray(0.0f, 10.0f, 30.0f, 2, 1, 0, 1000);  // rises 1 per 2 like the ramp, 10 above it
    CHECK(!heightfield_raycast(&hf, &along, &r));
    Ray level = ray(-5.0f, 20.0f, 30.0f, 1, 0, 0, 1000); // level: meets the ramp where it reaches 20, x = 40
    CHECK(heightfield_raycast(&hf, &level, &r));
    CHECK_NEAR(r.point.x, 40.0f, 1e-3);
    CHECK_NEAR(r.distance, 45.0f, 1e-3);
    float h;
    CHECK(heightfield_height(&hf, r.point.x, r.point.z, &h));
    CHECK_NEAR(r.point.y, h, 1e-3);
    // Along the field's own height, on it: a hit where it starts
    HeightField fl = make(S, S, flat);
    Ray on = ray(5.0f, 50.0f, 5.0f, 1, 0, 1, 1000);
    CHECK(heightfield_raycast(&fl, &on, &r));
    CHECK_NEAR(r.distance, 0.0f, 0);
    Ray skim = ray(5.0f, 50.01f, 5.0f, 1, 0, 1, 1000);   // a hair above it: nothing
    CHECK(!heightfield_raycast(&fl, &skim, &r));
    // From outside the rectangle, down at a slant
    Ray in = ray(-30.0f, 80.0f, 40.0f, 1, -1, 0, 1000);
    CHECK(heightfield_raycast(&fl, &in, &r));
    CHECK_NEAR(r.point.y, 50.0f, 1e-3);
    CHECK_NEAR(r.point.x, 0.0f, 1e-3);
    // Over a ridge: just above its top nothing, just below it the near slope
    HeightField rg = make(S, S, ridge);
    Ray over = ray(0.0f, 40.5f, 20.0f, 1, 0, 0, 1000);
    CHECK(!heightfield_raycast(&rg, &over, &r));
    Ray into = ray(0.0f, 39.0f, 20.0f, 1, 0, 0, 1000);
    CHECK(heightfield_raycast(&rg, &into, &r));
    CHECK_NEAR(r.point.x, 39.0f, 1e-3);
    CHECK(r.normal.x < 0.0f);
    // The surface alone ignores solids (none here): the same answer
    CollisionResult r2;
    CHECK(heightfield_raycast_surface(&rg, &into, &r2));
    CHECK_NEAR(r2.distance, r.distance, 1e-6);
}

// Many rays over a bumpy field against stepping along each in hundredths:
// the cell walk misses no cell and the hit lies on the patch
static void test_rays_against_steps(void) {
    HeightField hf = make(S, S, bumps);
    uint32_t seed = 12345;
    int hits = 0, agree = 0, total = 0;
    for (int n = 0; n < 60; n++) {
        float v[6];
        for (int k = 0; k < 6; k++) {
            seed = seed * 1103515245u + 12345u;
            v[k] = (float)((seed >> 8) & 0xFFFF) / 65535.0f;
        }
        Ray r = ray(-10.0f + v[0] * 100.0f, 30.0f + v[1] * 60.0f, -10.0f + v[2] * 100.0f,
                    v[3] - 0.5f, -0.2f - v[4] * 0.8f, v[5] - 0.5f, 150.0f);
        CollisionResult res;
        float tb;
        const bool got = heightfield_raycast(&hf, &r, &res), want = brute(&hf, &r, &tb);
        total++;
        if (got == want && (!got || fabsf(res.distance - tb) < 0.05f)) agree++;
        else printf("  ray %d: got %d %.3f, stepped %d %.3f\n", n, got, got ? (double)res.distance : 0.0, want,
                    want ? (double)tb : 0.0);
        if (got) {
            hits++;
            // From above the field, the hit lies on the surface; a ray that enters
            // the rectangle from the side below it hits the side of the solid
            float h, h0;
            const bool above = heightfield_height(&hf, r.origin.x, r.origin.z, &h0) && r.origin.y > h0;
            if (heightfield_height(&hf, res.point.x, res.point.z, &h)) {
                CHECK(res.point.y <= h + 0.01f);
                if (above) CHECK_NEAR(res.point.y, h, 0.01);
            }
        }
    }
    CHECK(agree == total);
    CHECK(hits > 30);
}

static void test_solids(void) {
    static const HeightFieldPost posts[] = {{40.0f, 40.0f, 5.0f, 50.0f, 80.0f}};
    static const ColliderAABB boxes[] = {{{60.0f, 40.0f, 0.0f}, {70.0f, 70.0f, 80.0f}}};
    for (int k = 0; k < S * S; k++) grid[k] = 50;
    HeightField hf;
    CHECK(heightfield_init(&hf, &HEIGHTFIELD_DEF(.samples = grid, .cols = S, .rows = S, .spacing = 10.0f,
                                                 .posts = posts, .post_count = 1, .boxes = boxes, .box_count = 1)));
    CollisionResult r;
    Ray side = ray(0.0f, 60.0f, 40.0f, 1, 0, 0, 1000);   // into the post's side
    CHECK(heightfield_raycast(&hf, &side, &r));
    CHECK_NEAR(r.point.x, 35.0f, 1e-3);
    CHECK_NEAR(r.normal.x, -1.0f, 1e-5);
    CHECK(!heightfield_raycast_surface(&hf, &side, &r));  // the surface alone: nothing (level, above it)
    Ray top = ray(41.0f, 100.0f, 40.0f, 0, -1, 0, 1000); // onto its top
    CHECK(heightfield_raycast(&hf, &top, &r));
    CHECK_NEAR(r.point.y, 80.0f, 1e-3);
    CHECK_NEAR(r.normal.y, 1.0f, 1e-6);
    Ray inside = ray(40.0f, 60.0f, 40.0f, 1, 0, 0, 1000);
    CHECK(heightfield_raycast(&hf, &inside, &r));
    CHECK_NEAR(r.distance, 0.0f, 0);
    Ray box = ray(50.0f, 60.0f, 20.0f, 1, 0, 0, 1000);   // past the post, into the box
    CHECK(heightfield_raycast(&hf, &box, &r));
    CHECK_NEAR(r.point.x, 60.0f, 1e-3);
    // Spheres: the post's side and top, the box
    ColliderSphere s = {{47.0f, 60.0f, 40.0f}, 3.0f};
    CHECK(heightfield_overlap_sphere(&hf, &s, &r));
    CHECK_NEAR(r.depth, 1.0f, 1e-4);
    CHECK_NEAR(r.normal.x, 1.0f, 1e-5);
    s.center = (vec3_t){40.0f, 82.0f, 40.0f};
    CHECK(heightfield_overlap_sphere(&hf, &s, &r));
    CHECK_NEAR(r.normal.y, 1.0f, 1e-5);
    s.center = (vec3_t){58.0f, 60.0f, 50.0f};
    CHECK(heightfield_overlap_sphere(&hf, &s, &r));
    CHECK_NEAR(r.normal.x, -1.0f, 1e-5);
}

static void test_spheres(void) {
    HeightField hf = make(S, S, ramp);
    ColliderSphere s = {{40.0f, 40.0f, 40.0f}, 5.0f};    // ground 20 below the centre
    CollisionResult r;
    CHECK(!heightfield_overlap_sphere(&hf, &s, &r));
    s.center.y = 23.0f;                                   // 3 above the ramp: the plane's distance is 3 cos
    CHECK(heightfield_overlap_sphere(&hf, &s, &r));
    CHECK_NEAR(r.depth, 5.0f - 3.0f / sqrtf(1.25f), 1e-4);
    CHECK(r.normal.x < 0.0f && r.normal.y > 0.0f);
    s.center.y = -100.0f;                                 // deep under it: inside the solid
    CHECK(heightfield_overlap_sphere(&hf, &s, NULL));
    s.center = (vec3_t){-50.0f, 0.0f, 0.0f};              // beside the field: nothing
    CHECK(!heightfield_overlap_sphere(&hf, &s, NULL));
}

// What a broken definition gives: an empty field that answers every query
static void test_init_rules_and_empty(void) {
    HeightField hf;
    CHECK(!heightfield_init(&hf, &HEIGHTFIELD_DEF(.samples = NULL, .cols = 4, .rows = 4)));
    CHECK(heightfield_is_empty(&hf));
    CHECK(!heightfield_init(&hf, &HEIGHTFIELD_DEF(.samples = grid, .cols = 1, .rows = 4)));
    CHECK(!heightfield_init(&hf, &HEIGHTFIELD_DEF(.samples = grid, .cols = 4, .rows = HEIGHTFIELD_MAX_SIDE + 1)));
    CHECK(!heightfield_init(&hf, &HEIGHTFIELD_DEF(.samples = grid, .cols = 4, .rows = 4, .spacing = 0.0f)));
    CHECK(!heightfield_init(&hf, &HEIGHTFIELD_DEF(.samples = grid, .cols = 4, .rows = 4, .height_scale = -1.0f)));
    CHECK(!heightfield_init(&hf, &HEIGHTFIELD_DEF(.samples = grid, .cols = 4, .rows = 4, .spacing = nanf(""))));
    CHECK(!heightfield_init(&hf, &HEIGHTFIELD_DEF(.samples = grid, .cols = 4, .rows = 4, .post_count = 2)));
    CHECK(heightfield_is_empty(&hf));
    float y = 7.0f;
    HeightFieldSample s;
    CollisionResult r;
    Ray down = ray(1.0f, 10.0f, 1.0f, 0, -1, 0, 100);
    CHECK(!heightfield_height(&hf, 1.0f, 1.0f, &y) && y == 7.0f);
    CHECK(!heightfield_sample(&hf, 1.0f, 1.0f, &s));
    CHECK(!heightfield_raycast(&hf, &down, &r));
    CHECK(!heightfield_overlap_sphere(&hf, &(ColliderSphere){{1, 1, 1}, 5}, &r));
    CHECK(heightfield_where(&hf, 1.0f, 1.0f) == HEIGHTFIELD_OUTSIDE);
    CollisionWorld w;
    collision_world_init(&w);
    CHECK(collision_add_heightfield(&w, &hf, COLLISION_LAYER_ENV, COLLISION_LAYER_ALL, NULL) == -1);
    heightfield_free(&hf);                                // nothing allocated: nothing to free
    CHECK(heightfield_is_empty(&hf));
}

// The collider kind: rays through the world, the physics ground ray, pairs
static void test_collider(void) {
    HeightField hf = make(S, S, ramp);
    CollisionWorld w;
    collision_world_init(&w);
    int box = collision_add_aabb(&w, (vec3_t){100, 0, 0}, (vec3_t){110, 10, 10}, COLLISION_LAYER_ENV,
                                 COLLISION_LAYER_ALL, NULL);
    int h = collision_add_heightfield(&w, &hf, COLLISION_LAYER_ENV, COLLISION_LAYER_ALL, NULL);
    CHECK(box >= 0 && h == box + 1);
    CHECK(w.colliders[h].type == COLLIDER_HEIGHTFIELD && w.colliders[h].is_static);
    CHECK(collision_collider_heightfield(&w.colliders[h]) == &hf);
    CHECK(collision_collider_heightfield(&w.colliders[box]) == NULL);
    Ray down = ray(25.0f, 100.0f, 30.0f, 0, -1, 0, 1000);
    CollisionResult r;
    CHECK(collision_raycast(&w, &down, COLLISION_LAYER_ENV, &r));
    CHECK(r.id_b == h);
    CHECK_NEAR(r.point.y, 12.5f, 1e-3);
    CHECK(!collision_raycast(&w, &down, COLLISION_LAYER_DEFAULT, &r));   // the mask holds
    // Moving it as a sphere or a box is refused: its shape is a pointer
    collision_update_aabb(&w, h, (vec3_t){0, 0, 0}, (vec3_t){1, 1, 1});
    collision_update_sphere(&w, h, (vec3_t){0, 0, 0});
    CHECK(collision_collider_heightfield(&w.colliders[h]) == &hf);
    CHECK(collision_raycast(&w, &down, COLLISION_LAYER_ENV, &r) && r.id_b == h);
    // A sphere on it: the pair test and the overlap query
    int ball = collision_add_sphere(&w, (vec3_t){40.0f, 22.0f, 40.0f}, 5.0f, COLLISION_LAYER_DEFAULT,
                                    COLLISION_LAYER_ENV, NULL);
    CHECK(collision_test_all(&w) == 1);
    CHECK(w.results[0].id_a == h && w.results[0].id_b == ball);
    CHECK(w.results[0].normal.y < 0.0f);                  // from the sphere toward the field (B toward A)
    CollisionResult pr;
    CHECK(collision_test_pair(&w.colliders[ball], &w.colliders[h], &pr) && pr.normal.y > 0.0f);
    int found[4];
    CHECK(collision_overlap_sphere(&w, (vec3_t){40.0f, 22.0f, 40.0f}, 5.0f, COLLISION_LAYER_ENV, found, 4) == 1);
    CHECK(found[0] == h);
    collision_remove(&w, h);
    CHECK(!collision_raycast(&w, &down, COLLISION_LAYER_ENV, &r));
}

// A ball dropped on a slope that ends in a basin: it bounces, rolls down and
// rests in the basin, grounded on every step (D39's resting contact)
static int16_t basin(int i, int j) { (void)j; return (int16_t)(i < 4 ? 0 : (i - 4) * 40); }   // slope 0.4 from x = 40

static void test_physics_rests(void) {
    static int16_t big[17 * 17];
    for (int j = 0; j < 17; j++)
        for (int i = 0; i < 17; i++) big[j * 17 + i] = basin(i, j);
    HeightField hf;
    CHECK(heightfield_init(&hf, &HEIGHTFIELD_DEF(.samples = big, .cols = 17, .rows = 17, .spacing = 100.0f)));
    CollisionWorld cw;
    collision_world_init(&cw);
    collision_add_heightfield(&cw, &hf, COLLISION_LAYER_ENV, COLLISION_LAYER_ALL, NULL);
    PhysicsWorld pw;
    physics_world_init(&pw, &cw);
    // 120 above the slope's ground (80 at x = 600): its bounces stay on the field
    int b = physics_body_add(&pw, &PHYSICS_DEF_BALL, (vec3_t){600.0f, 200.0f, 800.0f});
    CHECK(b >= 0);
    bool bounced = false;
    int grounded_run = 0;
    for (int step = 0; step < 60 * 40; step++) {
        physics_world_update(&pw, PHYSICS_DT);
        const PhysicsBody *body = &pw.bodies[b];
        if (body->velocity.y > 50.0f) bounced = true;
        grounded_run = body->grounded ? grounded_run + 1 : 0;
    }
    const PhysicsBody *body = &pw.bodies[b];
    CHECK(bounced);
    CHECK(body->position.x < 400.5f);                     // rolled down into the basin (its floor ends at 400)
    CHECK(grounded_run > 600);                            // and stayed grounded the last 10 s
    CHECK(physics_body_speed(body) < 1.0f);
    CHECK_NEAR(body->position.y, PHYSICS_DEF_BALL.radius, 1.0);
}

// A file's bytes as the tool writes them (big-endian), parsed; then the ways one can be broken
static size_t put16(uint8_t *p, int v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; return 2; }
static size_t put32f(uint8_t *p, float f) {
    uint32_t u;
    memcpy(&u, &f, 4);
    p[0] = (uint8_t)(u >> 24); p[1] = (uint8_t)(u >> 16); p[2] = (uint8_t)(u >> 8); p[3] = (uint8_t)u;
    return 4;
}

static uint8_t *file_bytes(size_t *size, int with_post) {
    const int cols = 3, rows = 2;
    const int16_t s[6] = {0, 10, 20, HEIGHTFIELD_HOLE, 40, 50};     // the hole at (0, 1): cell (0, 0) only
    const size_t posts_at = (HEIGHTFIELD_FILE_HEADER + 12 + 3) & ~(size_t)3;
    *size = posts_at + (with_post ? HEIGHTFIELD_FILE_POST : 0);
    uint8_t *b = calloc(1, *size), *p = b;
    memcpy(p, HEIGHTFIELD_FILE_MAGIC, 4); p += 4;
    p += put16(p, HEIGHTFIELD_FILE_VERSION);
    p += put16(p, 1);
    p += put16(p, cols);
    p += put16(p, rows);
    p += put32f(p, 100.0f);
    p += put32f(p, 200.0f);
    p += put32f(p, 10.0f);
    p += put32f(p, 2.0f);
    p += put32f(p, -5.0f);
    p += put16(p, 0);
    p += put16(p, 50);
    p += put16(p, with_post);
    p += put16(p, 0);
    for (int k = 0; k < 6; k++) p += put16(p, s[k]);
    if (with_post) {
        p = b + posts_at;
        p += put32f(p, 110.0f); p += put32f(p, 205.0f); p += put32f(p, 3.0f); p += put32f(p, 0.0f); p += put32f(p, 9.0f);
    }
    return b;
}

static void test_file(void) {
    size_t size;
    HeightField hf;
    uint8_t *b = file_bytes(&size, 1);
    CHECK(heightfield_parse(&hf, b, size) == HEIGHTFIELD_LOAD_OK);
    CHECK(hf.cols == 3 && hf.rows == 2 && hf.post_count == 1 && heightfield_bytes(&hf) == size);
    float y;
    CHECK(heightfield_height(&hf, 110.0f, 200.0f, &y));   // sample (1, 0) = 10 steps of 2 from -5
    CHECK_NEAR(y, 15.0f, 1e-4);
    CHECK(!heightfield_height(&hf, 105.0f, 205.0f, &y));  // in the hole's cell
    CHECK_NEAR(hf.posts[0].radius, 3.0f, 0);
    CHECK_NEAR(hf.min_y, -5.0f, 0);
    CHECK_NEAR(hf.max_y, 95.0f, 0);
    heightfield_free(&hf);
    CHECK(heightfield_is_empty(&hf) && heightfield_bytes(&hf) == 0);

    struct { size_t at; uint8_t value; HeightFieldLoadStatus want; } breaks[] = {
        {0, 'X', HEIGHTFIELD_LOAD_FORMAT},                // magic
        {5, 2, HEIGHTFIELD_LOAD_VERSION},                 // version
        {9, 1, HEIGHTFIELD_LOAD_FORMAT},                  // one column
        {21, 0xFF, HEIGHTFIELD_LOAD_FORMAT},              // spacing's low bits (still a number): passes
        {28, 0x7F, HEIGHTFIELD_LOAD_FORMAT},              // the base's sign and exponent: NaN
        {35, 51, HEIGHTFIELD_LOAD_FORMAT},                // the header's range is not the samples'
        {8, 0x7F, HEIGHTFIELD_LOAD_LIMIT},                // far too many columns
    };
    for (unsigned k = 0; k < sizeof(breaks) / sizeof(breaks[0]); k++) {
        b = file_bytes(&size, 1);
        b[breaks[k].at] = breaks[k].value;
        HeightFieldLoadStatus st = heightfield_parse(&hf, b, size);    // takes b, also on failure
        if (k == 3) {
            CHECK(st == HEIGHTFIELD_LOAD_OK);
            heightfield_free(&hf);
            continue;
        }
        CHECK(st == breaks[k].want);
        CHECK(heightfield_is_empty(&hf));
    }
    b = file_bytes(&size, 1);
    CHECK(heightfield_parse(&hf, b, size - 1) == HEIGHTFIELD_LOAD_FORMAT);   // a short file
    b = file_bytes(&size, 1);
    const size_t posts_at = (HEIGHTFIELD_FILE_HEADER + 12 + 3) & ~(size_t)3;
    b[posts_at] = 0x00;                                   // the post's x: exponent 0, mantissa not: a denormal
    b[posts_at + 1] = 0x0C;
    CHECK(heightfield_parse(&hf, b, size) == HEIGHTFIELD_LOAD_FORMAT);
    b = file_bytes(&size, 1);
    b[20] = 0x00;                                         // the spacing: a denormal
    b[21] = 0x20;
    CHECK(heightfield_parse(&hf, b, size) == HEIGHTFIELD_LOAD_FORMAT);
    CHECK(heightfield_load(&hf, "build/terrain/no_such_file.hf") == HEIGHTFIELD_LOAD_IO);
    CHECK(heightfield_is_empty(&hf));
    CHECK(strcmp(heightfield_load_status_name(HEIGHTFIELD_LOAD_LIMIT), "limit") == 0);
}

// The fixture built by the real tool from tests/host/data/test_hf_bowl.json
// (Blender units, scale 64; the Makefile): the loader reads what the tool wrote
static void test_tool_file(void) {
    HeightField hf;
    CHECK(heightfield_load(&hf, "build/terrain/test_hf_bowl.hf") == HEIGHTFIELD_LOAD_OK);
    CHECK(hf.cols == 5 && hf.rows == 4);
    CHECK_NEAR(hf.spacing, 64.0f, 0);
    CHECK_NEAR(hf.origin_x, -128.0f, 0);                  // Blender x -2
    CHECK_NEAR(hf.origin_z, -192.0f, 0);                  // Blender y 0 .. 3: engine z -192 .. 0
    float y;
    // Blender (x 0, y 0, z 0.25): engine (0, 16, 0); (x 2, y 3, z 1): engine (128, 64, -192)
    CHECK(heightfield_height(&hf, 0.0f, 0.0f, &y));
    CHECK_NEAR(y, 16.0f, 1e-4);
    CHECK(heightfield_height(&hf, 128.0f, -192.0f, &y));
    CHECK_NEAR(y, 64.0f, 1e-4);
    CHECK(heightfield_where(&hf, -100.0f, -10.0f) == HEIGHTFIELD_HOLE_CELL);   // Blender (-2, 0) is a hole
    CHECK(hf.post_count == 1 && hf.box_count == 1);
    CHECK_NEAR(hf.posts[0].x, 64.0f, 1e-4);
    CHECK_NEAR(hf.posts[0].z, -128.0f, 1e-4);
    CHECK_NEAR(hf.boxes[0].min.z, -192.0f, 1e-4);         // Blender y 2 .. 3
    CHECK_NEAR(hf.boxes[0].max.z, -128.0f, 1e-4);
    heightfield_free(&hf);
}

// A ray and stepping along it by hundredths agree (the hit's distance within
// `eps`), on the field the test set up
static void ray_agrees(const HeightField *hf, Ray r, float eps, const char *what) {
    CollisionResult res;
    float tb;
    const bool got = heightfield_raycast_surface(hf, &r, &res), want = brute(hf, &r, &tb);
    const bool ok = got == want && (!got || fabsf(res.distance - tb) < eps);
    if (!ok) printf("  %s: got %d %.4f, stepped %d %.4f\n", what, got, got ? (double)res.distance : 0.0, want,
                    want ? (double)tb : 0.0);
    CHECK(ok);
}

// The cases the random rays may miss: grid corners, cell borders, starts
// under the surface, long rays, far origins, the clamp, a start just before a
// border, infinite reach
static void test_rays_targeted(void) {
    HeightField hf = make(S, S, bumps);
    // Through the grid's corners, diagonally down
    ray_agrees(&hf, ray(0.0f, 70.0f, 0.0f, 1.0f, -0.4f, 1.0f, 150.0f), 0.05f, "corners");
    ray_agrees(&hf, ray(80.0f, 70.0f, 0.0f, -1.0f, -0.4f, 1.0f, 150.0f), 0.05f, "corners back");
    // Along a cell border, down a little
    ray_agrees(&hf, ray(0.0f, 60.0f, 30.0f, 1.0f, -0.3f, 0.0f, 150.0f), 0.05f, "border x");
    ray_agrees(&hf, ray(30.0f, 60.0f, 80.0f, 0.0f, -0.3f, -1.0f, 150.0f), 0.05f, "border z");
    // Starting under the surface: slanted and upward, a hit at 0
    CollisionResult r;
    float h;
    CHECK(heightfield_height(&hf, 35.0f, 35.0f, &h));
    Ray under = ray(35.0f, h - 2.0f, 35.0f, 1.0f, -0.2f, 0.5f, 100.0f);
    CHECK(heightfield_raycast_surface(&hf, &under, &r) && r.distance == 0.0f);
    under = ray(35.0f, h - 2.0f, 35.0f, 0.3f, 1.0f, 0.0f, 100.0f);
    CHECK(heightfield_raycast_surface(&hf, &under, &r) && r.distance == 0.0f);
    Ray on = ray(35.0f, h, 35.0f, 1.0f, 0.0f, 0.0f, 100.0f);    // exactly on it: a hit at 0 as well
    CHECK(heightfield_raycast_surface(&hf, &on, &r) && r.distance == 0.0f);

    // A long ray across a large field: the cells it tests are those it crosses
    static int16_t big[201 * 201];
    for (int j = 0; j < 201; j++)
        for (int i = 0; i < 201; i++) big[j * 201 + i] = (int16_t)(((i * 7 + j * 13) % 11) * 4);
    HeightField large;
    CHECK(heightfield_init(&large, &HEIGHTFIELD_DEF(.samples = big, .cols = 201, .rows = 201, .spacing = 10.0f)));
    Ray across = ray(0.5f, 60.0f, 3.0f, 1.0f, 0.0f, 0.7f, 5000.0f);   // above the highest sample: no hit
    CHECK(!heightfield_raycast_surface(&large, &across, &r) && heightfield_test_cells == 0);
    ray_agrees(&large, ray(0.5f, 50.0f, 3.0f, 1.0f, -0.02f, 0.7f, 1500.0f), 0.05f, "long");
    // Level ground under the ray (one high sample in the far corner keeps it
    // inside the range): the walk visits each cell it crosses once, 200
    // columns and 140 rows to where it leaves at z = 1402.6, and finds nothing
    for (int k = 0; k < 201 * 201; k++) big[k] = 0;
    big[201 * 201 - 1] = 40;
    CHECK(heightfield_init(&large, &HEIGHTFIELD_DEF(.samples = big, .cols = 201, .rows = 201, .spacing = 10.0f)));
    across = ray(0.5f, 20.0f, 3.0f, 1.0f, 0.0f, 0.7f, 5000.0f);
    CHECK(!heightfield_raycast_surface(&large, &across, &r));
    if (heightfield_test_cells < 339 || heightfield_test_cells > 342) printf("  cells %d\n", heightfield_test_cells);
    CHECK(heightfield_test_cells >= 339 && heightfield_test_cells <= 342);

    // A far origin and an offset base: thousands of units from the world's origin
    for (int k = 0; k < S * S; k++) grid[k] = bumps(k % S, k / S);
    HeightField far;
    CHECK(heightfield_init(&far, &HEIGHTFIELD_DEF(.samples = grid, .cols = S, .rows = S, .spacing = 10.0f,
                                                  .origin_x = 5000.0f, .origin_z = -7000.0f, .height_base = 3000.0f,
                                                  .height_scale = 0.5f)));
    ray_agrees(&far, ray(4990.0f, 3040.0f, -6990.0f, 1.0f, -0.5f, 1.0f, 150.0f), 0.05f, "far");

    // EDGE_CLAMP: a vertical ray outside meets the clamped ground, a slanted
    // one ends at the rectangle (and one into it meets the field as before)
    HeightField cl = make(S, S, flat);
    cl.edge = HEIGHTFIELD_EDGE_CLAMP;
    Ray down = ray(-100.0f, 100.0f, 20.0f, 0, -1, 0, 1000);
    CHECK(heightfield_raycast_surface(&cl, &down, &r) && fabsf(r.point.y - 50.0f) < 1e-3f);
    Ray slant_out = ray(-200.0f, 100.0f, 20.0f, -1.0f, -1.0f, 0.0f, 1000);
    CHECK(!heightfield_raycast_surface(&cl, &slant_out, &r));
    Ray slant_in = ray(-30.0f, 80.0f, 20.0f, 1.0f, -1.0f, 0.0f, 1000);
    CHECK(heightfield_raycast_surface(&cl, &slant_in, &r) && fabsf(r.point.y - 50.0f) < 1e-3f);

    // Just before a cell border above a crease: the first cell is the one the
    // origin lies in, not the next one's patch drawn back to it (whatever the
    // ray's length)
    HeightField rg = make(S, S, ridge);                   // its crease at x = 40, height 40
    Ray crease = ray(39.99f, 40.005f, 20.0f, 1.0f, 0.0f, 0.0f, 4096.0f);
    CHECK(!heightfield_raycast_surface(&rg, &crease, &r));
    crease.max_distance = 10.0f;
    CHECK(!heightfield_raycast_surface(&rg, &crease, &r));
}

// Reach: infinite, past HEIGHTFIELD_FAR, NaN, below 0; with solids too
static void test_ray_reach(void) {
    static const HeightFieldPost post[] = {{40.0f, 40.0f, 5.0f, 50.0f, 80.0f}};
    for (int k = 0; k < S * S; k++) grid[k] = 50;
    HeightField hf;
    CHECK(heightfield_init(&hf, &HEIGHTFIELD_DEF(.samples = grid, .cols = S, .rows = S, .spacing = 10.0f,
                                                 .posts = post, .post_count = 1)));
    CollisionResult r;
    Ray side = ray(0.0f, 60.0f, 40.0f, 1, 0, 0, INFINITY);
    CHECK(heightfield_raycast(&hf, &side, &r) && fabsf(r.point.x - 35.0f) < 1e-3f);
    side.max_distance = FLT_MAX;
    CHECK(heightfield_raycast(&hf, &side, &r) && isfinite(r.point.x));
    Ray down = ray(20.0f, 100.0f, 20.0f, 0, -1, 0, INFINITY);
    CHECK(heightfield_raycast(&hf, &down, &r) && fabsf(r.distance - 50.0f) < 1e-3f);
    CHECK(heightfield_raycast_surface(&hf, &down, &r) && fabsf(r.distance - 50.0f) < 1e-3f);
    down.max_distance = nanf("");
    CHECK(!heightfield_raycast(&hf, &down, &r) && !heightfield_raycast_surface(&hf, &down, &r));
    down.max_distance = -1.0f;
    CHECK(!heightfield_raycast(&hf, &down, &r));
    Ray broken = {{20.0f, INFINITY, 20.0f}, {0.0f, -1.0f, 0.0f}, 100.0f};
    CHECK(!heightfield_raycast(&hf, &broken, &r));
}

// Solids a definition gets wrong are left out, the field kept; denormals refused
static void test_init_solids(void) {
    static const HeightFieldPost flat_post[] = {{10.0f, 10.0f, 0.0f, 0.0f, 5.0f}};
    static const HeightFieldPost good_post[] = {{10.0f, 10.0f, 2.0f, 0.0f, 5.0f}};
    static const ColliderAABB bad_box[] = {{{5.0f, 0.0f, 5.0f}, {4.0f, 1.0f, 6.0f}}};
    for (int k = 0; k < S * S; k++) grid[k] = 0;
    HeightField hf;
    CHECK(heightfield_init(&hf, &HEIGHTFIELD_DEF(.samples = grid, .cols = S, .rows = S, .spacing = 10.0f,
                                                 .posts = flat_post, .post_count = 1, .boxes = bad_box,
                                                 .box_count = 1)));
    CHECK(hf.post_count == 0 && hf.box_count == 0 && hf.cols == S);
    CollisionResult r;
    Ray side = ray(0.0f, 2.0f, 10.0f, 1, 0, 0, 100);          // the post of radius 0 would divide by it
    CHECK(!heightfield_raycast(&hf, &side, &r));
    CHECK(heightfield_init(&hf, &HEIGHTFIELD_DEF(.samples = grid, .cols = S, .rows = S, .spacing = 10.0f,
                                                 .posts = good_post, .post_count = 1, .boxes = bad_box,
                                                 .box_count = 1)));
    CHECK(hf.post_count == 1 && hf.box_count == 0);
    CHECK(!heightfield_init(&hf, &HEIGHTFIELD_DEF(.samples = grid, .cols = S, .rows = S, .spacing = 1e-40f)));
    CHECK(!heightfield_init(&hf, &HEIGHTFIELD_DEF(.samples = grid, .cols = S, .rows = S, .origin_x = 1e-41f)));
}

// The edge rule changed after registering: the collider's box follows it
// through collision_update_heightfield()
static void test_edge_after_registering(void) {
    HeightField hf = make(S, S, flat);
    CollisionWorld w;
    collision_world_init(&w);
    const int h = collision_add_heightfield(&w, &hf, COLLISION_LAYER_ENV, COLLISION_LAYER_ALL, NULL);
    Ray down = ray(-100.0f, 100.0f, 20.0f, 0, -1, 0, 1000);
    CollisionResult r;
    CHECK(!collision_raycast(&w, &down, COLLISION_LAYER_ENV, &r));
    hf.edge = HEIGHTFIELD_EDGE_CLAMP;
    CHECK(!collision_raycast(&w, &down, COLLISION_LAYER_ENV, &r));      // the box still the rectangle
    collision_update_heightfield(&w, h);
    CHECK(collision_raycast(&w, &down, COLLISION_LAYER_ENV, &r) && fabsf(r.point.y - 50.0f) < 1e-3f);
    hf.edge = HEIGHTFIELD_EDGE_NONE;
    collision_update_heightfield(&w, h);
    CHECK(!collision_raycast(&w, &down, COLLISION_LAYER_ENV, &r));
    collision_update_heightfield(&w, 63);                 // not a field: nothing
    collision_update_heightfield(&w, -1);
}

void run_heightfield_tests(void) {
    RUN_TEST(test_flat);
    RUN_TEST(test_ramp);
    RUN_TEST(test_ridge);
    RUN_TEST(test_edges);
    RUN_TEST(test_holes);
    RUN_TEST(test_rays);
    RUN_TEST(test_rays_against_steps);
    RUN_TEST(test_rays_targeted);
    RUN_TEST(test_ray_reach);
    RUN_TEST(test_init_solids);
    RUN_TEST(test_edge_after_registering);
    RUN_TEST(test_solids);
    RUN_TEST(test_spheres);
    RUN_TEST(test_init_rules_and_empty);
    RUN_TEST(test_collider);
    RUN_TEST(test_physics_rests);
    RUN_TEST(test_file);
    RUN_TEST(test_tool_file);
}

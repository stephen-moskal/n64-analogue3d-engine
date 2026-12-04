#include "test.h"
#include "render/camera.h"
#include <string.h>

static void test_mat4_identity(void) {
    mat4_t id = {{{1,0,0,0},{0,1,0,0},{0,0,1,0},{0,0,0,1}}};
    mat4_t s;
    vec3_t scale = {2, 3, 4}, t = {10, 20, 30};
    mat4_from_srt(&s, &scale, 0, 0, 0, &t);
    mat4_t out;
    mat4_mul(&out, &id, &s);
    vec3_t p = {1, 1, 1};
    vec4_t r;
    mat4_mul_vec3(&r, &out, &p);
    CHECK_NEAR(r.x, 12, 1e-4);
    CHECK_NEAR(r.y, 23, 1e-4);
    CHECK_NEAR(r.z, 34, 1e-4);
    CHECK_NEAR(r.w, 1, 1e-6);
}

static void test_frustum(void) {
    Camera cam;
    camera_init(&cam, &CAMERA_DEFAULT);   // orbits the origin at distance 300
    camera_update(&cam);

    vec3_t origin = {0, 0, 0};
    CHECK(camera_sphere_visible(&cam, &origin, 10));

    // Directly behind the camera
    vec3_t behind = {
        cam.position.x * 2.0f, cam.position.y * 2.0f, cam.position.z * 2.0f,
    };
    CHECK(!camera_sphere_visible(&cam, &behind, 10));

    // Beyond the far plane (2000) along the view direction
    vec3_t far = {
        cam.position.x - cam.position.x * 10.0f,
        cam.position.y - cam.position.y * 10.0f,
        cam.position.z - cam.position.z * 10.0f,
    };
    CHECK(!camera_sphere_visible(&cam, &far, 10));

    // Far off to the side
    vec3_t side = {5000, 0, 0};
    CHECK(!camera_sphere_visible(&cam, &side, 10));
}

// D6: the camera rebuilds only when something changed through its API;
// follow mode tracks its (moving) target every frame.
static void test_camera_dirty_and_follow(void) {
    Camera cam;
    camera_init(&cam, &CAMERA_DEFAULT);            // orbital, updated by init
    mat4_t vp = cam.vp;

    cam.azimuth += 1.0f;                           // not through the API: no rebuild
    camera_update(&cam);
    CHECK(memcmp(&vp, &cam.vp, sizeof vp) == 0);

    camera_orbit(&cam, 0.5f, 0.0f);                // API marks it dirty
    camera_update(&cam);
    CHECK(memcmp(&vp, &cam.vp, sizeof vp) != 0);
    CHECK(!cam.dirty);

    camera_set_collision(&cam, NULL, 0);           // collision moves the camera: rebuild
    CHECK(cam.dirty);
    camera_update(&cam);

    vec3_t target = {0, 0, 0};
    camera_set_follow_target(&cam, &target, (vec3_t){0, 100, 300});
    camera_update(&cam);
    vec3_t p0 = cam.position;
    target.x = 500.0f;                             // target moves, nobody sets dirty
    camera_update(&cam);
    CHECK(cam.position.x > p0.x);
}

// F17: each camera has its own orbit limits; camera_update() clamps an
// orbital camera to them
static void test_camera_orbit_limits(void) {
    Camera cam;
    camera_init(&cam, &CAMERA_DEFAULT);
    CHECK(cam.elevation_min == -CAMERA_ELEVATION_LIMIT && cam.elevation_max == CAMERA_ELEVATION_LIMIT);
    CHECK(cam.distance_min == CAMERA_DISTANCE_MIN && cam.distance_max == CAMERA_DISTANCE_MAX);
    camera_orbit(&cam, 0.0f, 10.0f);               // far past the default limit
    camera_zoom(&cam, 1e6f);
    camera_update(&cam);
    CHECK(cam.elevation == CAMERA_ELEVATION_LIMIT && cam.distance == CAMERA_DISTANCE_MAX);
    camera_orbit(&cam, 0.0f, -20.0f);
    camera_zoom(&cam, -1e6f);
    camera_update(&cam);
    CHECK(cam.elevation == -CAMERA_ELEVATION_LIMIT && cam.distance == CAMERA_DISTANCE_MIN);

    // A camera's own limits: the current values are clamped at the next update
    camera_set_orbit_limits(&cam, 0.1f, 1.2f, 200.0f, 800.0f);
    CHECK(cam.dirty);
    camera_update(&cam);
    CHECK(cam.elevation == 0.1f && cam.distance == 200.0f);
    camera_orbit(&cam, 0.0f, 5.0f);
    camera_zoom(&cam, 5000.0f);
    camera_update(&cam);
    CHECK(cam.elevation == 1.2f && cam.distance == 800.0f);

    // Not a range: that pair stays as it was, the other one is taken
    camera_set_orbit_limits(&cam, 1.0f, 0.5f, 300.0f, 900.0f);
    CHECK(cam.elevation_min == 0.1f && cam.elevation_max == 1.2f);
    CHECK(cam.distance_min == 300.0f && cam.distance_max == 900.0f);
    camera_set_orbit_limits(&cam, 0.0f, 1.0f, 950.0f, 900.0f);
    CHECK(cam.elevation_min == 0.0f && cam.distance_min == 300.0f);

    // From the config: a pair left at 0, 0 is the default range, so a config
    // written before the fields existed orbits as it did
    CameraConfig cfg = CAMERA_DEFAULT;
    cfg.elevation_min = cfg.elevation_max = 0.0f;
    cfg.distance_min = 50.0f;
    cfg.distance_max = 400.0f;
    camera_init(&cam, &cfg);
    CHECK(cam.elevation_min == -CAMERA_ELEVATION_LIMIT && cam.elevation_max == CAMERA_ELEVATION_LIMIT);
    CHECK(cam.distance_min == 50.0f && cam.distance_max == 400.0f);
    CHECK(cam.distance == 300.0f);                 // the config's distance, inside its limits
    CameraConfig zero = {.mode = CAMERA_MODE_ORBITAL, .distance = 5000.0f, .fov_y = 1.0f,
                         .near_plane = 10.0f, .far_plane = 1000.0f};
    camera_init(&cam, &zero);
    CHECK(cam.distance_max == CAMERA_DISTANCE_MAX && cam.distance == CAMERA_DISTANCE_MAX);

    // Past +-CAMERA_ELEVATION_BOUND (straight up or down): clamped to it
    camera_set_orbit_limits(&cam, -2.0f, 1.6f, 100.0f, 200.0f);
    CHECK(cam.elevation_min == -CAMERA_ELEVATION_BOUND && cam.elevation_max == CAMERA_ELEVATION_BOUND);
    CHECK(CAMERA_ELEVATION_BOUND < 1.5708f && CAMERA_ELEVATION_LIMIT < CAMERA_ELEVATION_BOUND);
    // A horizontal-only orbit: min = max = 0 through the setter (a config's
    // 0, 0 means the default range)
    camera_set_orbit_limits(&cam, 0.0f, 0.0f, 100.0f, 200.0f);
    camera_set_mode(&cam, CAMERA_MODE_ORBITAL);
    camera_orbit(&cam, 0.0f, 0.7f);
    camera_update(&cam);
    CHECK(cam.elevation_min == 0.0f && cam.elevation_max == 0.0f && cam.elevation == 0.0f);

    // Limits act on the orbital mode only: a fixed camera keeps its numbers
    camera_set_orbit_limits(&cam, 0.0f, 0.1f, 100.0f, 200.0f);
    camera_set_fixed(&cam, (vec3_t){0, 500, 500}, (vec3_t){0, 0, 0});
    cam.elevation = 1.0f;
    camera_update(&cam);
    CHECK(cam.elevation == 1.0f);
}

void run_camera_tests(void) {
    RUN_TEST(test_camera_dirty_and_follow);
    RUN_TEST(test_mat4_identity);
    RUN_TEST(test_frustum);
    RUN_TEST(test_camera_orbit_limits);
}

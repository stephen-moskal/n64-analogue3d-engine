// The orbit limits of a camera (camera.h, F17). Cold code in a file of its
// own: camera.c holds pinned code, so every float constant it uses is pinned
// with it (engine/hot_data.ld, the per-object constants at colour 0x1E00, 64
// bytes in all); the limits' constants cost nothing here. Pure: host-tested
// with camera.c (tests/host/test_camera.c).

#include "camera.h"
#include "../debug/engine_debug.h"

static float clamp_elevation(float e) {
    return e > CAMERA_ELEVATION_BOUND ? CAMERA_ELEVATION_BOUND
         : (e < -CAMERA_ELEVATION_BOUND ? -CAMERA_ELEVATION_BOUND : e);
}

void camera_set_orbit_limits(Camera *cam, float elevation_min, float elevation_max,
                             float distance_min, float distance_max) {
    bool el_ok = elevation_min <= elevation_max, di_ok = distance_min <= distance_max;
    if (el_ok) {
        // Straight up or down the view has no defined up (mat4_lookat): a limit
        // past CAMERA_ELEVATION_BOUND is taken as the bound
        float lo = clamp_elevation(elevation_min), hi = clamp_elevation(elevation_max);
        if (lo != elevation_min || hi != elevation_max) {
            static bool logged;
            if (!logged) {
                logged = true;
                ENGINE_LOG("camera_set_orbit_limits: elevation %.3f..%.3f past +-CAMERA_ELEVATION_BOUND (%.4f rad): "
                           "clamped to %.3f..%.3f (logged once)\n", (double)elevation_min, (double)elevation_max,
                           (double)CAMERA_ELEVATION_BOUND, (double)lo, (double)hi);
            }
        }
        cam->elevation_min = lo;
        cam->elevation_max = hi;
    }
    if (di_ok) {
        cam->distance_min = distance_min;
        cam->distance_max = distance_max;
    }
    if (!el_ok || !di_ok) {
        static bool logged;
        if (!logged) {
            logged = true;
            ENGINE_LOG("camera_set_orbit_limits: elevation %.3f..%.3f, distance %.1f..%.1f: a pair whose min is "
                       "above its max keeps the camera's old one (logged once)\n", (double)elevation_min,
                       (double)elevation_max, (double)distance_min, (double)distance_max);
        }
    }
    cam->dirty = true;
}

void camera_orbit_limits_from_config(Camera *cam, const CameraConfig *config) {
    // A pair the config leaves at 0, 0 is the default range (a config written
    // before the fields existed); one that is not a range keeps the default
    bool el = config->elevation_min != 0.0f || config->elevation_max != 0.0f;
    bool di = config->distance_min != 0.0f || config->distance_max != 0.0f;
    cam->elevation_min = -CAMERA_ELEVATION_LIMIT;
    cam->elevation_max = CAMERA_ELEVATION_LIMIT;
    cam->distance_min  = CAMERA_DISTANCE_MIN;
    cam->distance_max  = CAMERA_DISTANCE_MAX;
    camera_set_orbit_limits(cam, el ? config->elevation_min : cam->elevation_min,
                            el ? config->elevation_max : cam->elevation_max,
                            di ? config->distance_min : cam->distance_min,
                            di ? config->distance_max : cam->distance_max);
}

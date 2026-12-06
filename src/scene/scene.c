#include "scene.h"
#include "../debug/stats.h"
#include "../debug/profiler.h"
#include "../render/texture.h"
#include "../render/mesh.h"
#include "../render/atmosphere.h"
#include "../render/postfx.h"
#include "../render/shadow.h"
#include "../render/instance.h"
#include "../render/material_fx.h"
#include "../engine/engine_config.h"
#include "../engine/engine.h"
#include "../engine/frame_queue.h"
#include "../engine/hot.h"
#include "../debug/engine_debug.h"
#include <string.h>

// The camera and lighting the frame is drawn with (scene_view_camera/light),
// linked at a fixed D-cache colour by src/engine/hot_data.ld. mesh_draw reads
// the camera for every object and the lighting for every face group, the
// floor and shadows per vertex; inside a Scene both move whenever the struct
// or the static data before it changes size (D35: S7 moved them onto the
// render stack's lines, +7 % on every mesh step).
static Camera      view_camera;
static LightConfig view_light;

const Camera *scene_view_camera(void) { return &view_camera; }
const LightConfig *scene_view_light(void) { return &view_light; }

// The objects scene_draw_objects() draws, in drawing order (Phase 3 S8):
// rebuilt every frame by scene_order_objects() (scene_objects.c) before the
// pinned loop runs; the loop reads it once per object. Its time goes to
// scene_order_ticks().
static SceneDrawList scene_draw_list;
static uint32_t      scene_order_time;

uint32_t scene_order_ticks(void) { return scene_order_time; }

// Runs between every two mesh_draw calls, so it is pinned with the mesh phase
// (ENGINE_HOT_LOOP, hot_text.ld): unpinned it can share mesh_draw's I-cache
// lines (D35). An object with a mesh and no on_draw is drawn here, its model
// matrix built from its position, rotation and scale every frame, so a scene
// draws its objects without pinned code of its own; an object with an on_draw
// is drawn by that callback. The matrix is fully written by mat4_from_srt()
// before mesh_draw() reads it (ENGINE_NOINIT)
static ENGINE_HOT_LOOP void scene_draw_objects(Scene *scene) {
    const int n = scene_draw_list.count;
    for (int k = 0; k < n; k++) {
        SceneObject *obj = &scene->objects[scene_draw_list.index[k]];
        if (obj->on_draw) {
            obj->on_draw(obj, &view_camera, &view_light);
        } else {
            mat4_t model ENGINE_NOINIT;
            mat4_from_srt(&model, &obj->scale, obj->rotation.x, obj->rotation.y, obj->rotation.z,
                          &obj->position);
            mesh_draw(obj->mesh, &model, &view_camera, &view_light);
        }
    }
}

void scene_draw_shadows(const Scene *scene) {
    if (view_light.shadow.mode == SHADOW_OFF) return;
    PROF_BEGIN(PROF_SHADOWS);
    shadow_begin(&view_camera, &view_light);
    scene_shadow_casters(scene, &view_camera, &view_light);
    shadow_end();
    PROF_END(PROF_SHADOWS);
}

// The pinned renderers trust the lighting they are given: the flat path and
// the floor read point_light_count lights, and the shadow's grey is a uint8_t
// of an expression of darkness. The frame's copy is the one cold place every
// drawn frame passes, so the ranges are enforced there (scene_light_clamp,
// scene.h); the scene's own LightConfig keeps what was written. Two
// compares a frame.
static void view_light_clamp(const Scene *scene) {
    static bool lights_logged, darkness_logged;
    const unsigned changed = scene_light_clamp(&view_light);
    if ((changed & SCENE_LIGHT_CLAMPED_COUNT) && !lights_logged) {
        lights_logged = true;
        ENGINE_LOG("scene '%s': point_light_count %d above MAX_POINT_LIGHTS (%d): drawn with %d (logged once)\n",
                   scene->name, scene->lighting.point_light_count, MAX_POINT_LIGHTS, MAX_POINT_LIGHTS);
    }
    if ((changed & SCENE_LIGHT_CLAMPED_DARKNESS) && !darkness_logged) {
        darkness_logged = true;
        ENGINE_LOG("scene '%s': shadow.darkness %.3f outside SHADOW_DARKNESS_MIN..MAX (%.1f..%.1f): clamped "
                   "(logged once)\n", scene->name, (double)scene->lighting.shadow.darkness,
                   (double)SHADOW_DARKNESS_MIN, (double)SHADOW_DARKNESS_MAX);
    }
    (void)scene;   // only the logs read it, and they are compiled out of release builds
}

// --- Scene lifecycle ---

void scene_init(Scene *scene) {
    // Engine-wide state (fog, sky, grade, panorama, shading override, floor
    // colours, action names, rumble) back to the game's defaults, except what the scene
    // inherits (F23, scene_reset.c): no scene draws with what the last one left
    scene_reset_engine_state(scene->inherit);

    // No objects yet; empty collision and physics worlds
    scene_objects_init(scene);

    // The scene's meshes take their D-cache colours from the start (D26)
    mesh_placement_reset();

    // The engine's instance tables empty: a scene draws only what it fills
    instance_clear();
    instance_matrix_clear();

    // The material effects' clock at 0 and running (Phase 3 S11b): a scene
    // and its soft reset start their scrolls where they were authored
    material_fx_time_reset();

    // Initialize lighting
    lighting_init(&scene->lighting);

    // And the camera: a scene whose on_init sets none would otherwise draw
    // from wherever the previous scene left it (F24)
    camera_init(&scene->camera, &CAMERA_DEFAULT);

    // Load scene textures
    for (int i = 0; i < scene->texture_count; i++) {
        if (scene->texture_paths[i]) {
            texture_load_slot(scene->texture_slots[i], scene->texture_paths[i]);
        }
    }

    // Call scene-specific init (sets up objects, colliders, camera, etc.)
    if (scene->on_init) {
        scene->on_init(scene);
    }
    // The scene's meshes are built: give back what the last geometry page
    // reserved beyond them (a later mesh starts a page of its own)
    mesh_placement_trim();

    scene->loaded = true;
    debugf("Scene loaded: %s (%d objects)\n", scene->name, scene->object_count);
}

void scene_update(Scene *scene, float dt) {
    if (!scene->loaded) return;

    // The material effects' clock (Phase 3 S11b, material_fx.h): the frame's
    // dt, as every other motion of the scene gets it; held while the game
    // pauses it
    material_fx_time_advance(dt);

    // Update objects with per-object callbacks
    for (int i = 0; i < scene->object_count; i++) {
        SceneObject *obj = &scene->objects[i];
        if (obj->active && obj->on_update) {
            obj->on_update(obj, dt);
        }
    }

    // Scene-level update (camera input, game logic, etc.)
    if (scene->on_update) {
        scene->on_update(scene, dt);
    }

    // The frame's texture work after the game's (Phase 4 X1: animated
    // palettes, written at the effect clock's time): set only by a game that
    // uses it (render/texture.h)
    if (texture_frame_hook) texture_frame_hook();

    // Physics (fixed steps), then objects follow their bodies
    PROF_BEGIN(PROF_PHYSICS);
    if (scene->physics.body_count > 0) {
        physics_world_update(&scene->physics, dt);
    }
    scene_sync_bodies(scene);
    PROF_END(PROF_PHYSICS);

    // Camera (after the objects it may follow), colliders follow their
    // objects, then the pair tests
    PROF_BEGIN(PROF_SCENE_SYS);
    camera_update(&scene->camera);
    scene_sync_colliders(scene);
    collision_test_all(&scene->collision);
    STATS_SET(colliders, scene->collision.count);
    STATS_SET(collision_pairs, scene->collision.result_count);
    PROF_END(PROF_SCENE_SYS);
}

void scene_draw(Scene *scene) {
    if (!scene->loaded) return;

    // The frame's camera and lighting, at their pinned colour
    view_camera = scene->camera;
    view_light = scene->lighting;
    view_light_clamp(scene);

    // Background: the sky (gradient and panorama, for this frame's view)
    // when it covers the screen, otherwise a colour clear (never both: the
    // clear would be overdrawn; D14)
    if (sky_covers_screen()) {
        PROF_BEGIN(PROF_SKY);
        sky_draw(&view_camera, &view_light);
        PROF_END(PROF_SKY);
    } else {
        rdpq_clear(scene->bg_color);
    }
    engine_clear_z(ZBUF_MAX);   // rdpq_clear_z() and the wait after its SYNC_FULL (D48); with ENGINE_HOLD_RELEASE also the experiment of engine.h

    // Scene-level draw (main rendering)
    if (scene->on_draw) {
        scene->on_draw(scene);
    }

    // Draw objects with per-object callbacks: the opaque ones, then the
    // translucent ones back to front (the order is prepared here, cold). The
    // debug order check trusts this list (its keys include sort_offset), and
    // removing an object from a callback is unsupported while it draws.
    PROF_BEGIN(PROF_OBJECTS);
    uint32_t t0 = TICKS_READ();
    scene_order_objects(scene, &view_camera, &scene_draw_list);
    scene_order_time = (uint32_t)TICKS_DISTANCE(t0, TICKS_READ());
    scene->drawing_objects = true;
    mesh_debug_set_ordered(true);
    scene_draw_objects(scene);
    mesh_debug_set_ordered(false);
    scene->drawing_objects = false;
    PROF_END(PROF_OBJECTS);

    // The colour grade over the 3-D picture, under the HUD (postfx.h); a
    // scene with 3-D content in its post-draw draws the grade itself
    postfx_scene_grade();

    // Post-draw: HUD, overlays, 2D elements (after all 3D geometry)
    if (scene->on_post_draw) {
        scene->on_post_draw(scene);
    }
}

void scene_cleanup(Scene *scene) {
    if (!scene->loaded) return;

    // Call scene-specific cleanup
    if (scene->on_cleanup) {
        scene->on_cleanup(scene);
    }

    // Free scene textures. Frames still queued may load their texels: the
    // sprites go back to the heap once the RDP is past them (texture.h, D43)
    for (int i = 0; i < scene->texture_count; i++) {
        texture_free_slot(scene->texture_slots[i]);
    }

    scene->object_count = 0;
    scene->loaded = false;
    debugf("Scene unloaded: %s\n", scene->name);
}

// --- Scene Manager ---

void scene_manager_init(SceneManager *mgr) {
    memset(mgr, 0, sizeof(SceneManager));
}

// One SCENE row per switch or soft reset (debug builds): what the frame that
// does it spends in the old scene's cleanup, the queue release and the next
// scene's init
static void log_switch(const char *event, const Scene *scene, uint32_t t0, uint32_t t1,
                       uint32_t t2, uint32_t t3) {
    TextureFreeStats tf;
    texture_free_stats(&tf);
    debugf("SCENE,%s,%s,cleanup_us=%lu,release_us=%lu,init_us=%lu,tex_freed=%lu,tex_queued=%lu,"
           "tex_done=%lu,tex_early=%lu\n", event, scene->name,
           (unsigned long)TICKS_TO_US(TICKS_DISTANCE(t0, t1)), (unsigned long)TICKS_TO_US(TICKS_DISTANCE(t1, t2)),
           (unsigned long)TICKS_TO_US(TICKS_DISTANCE(t2, t3)), (unsigned long)tf.requests,
           (unsigned long)tf.queued, (unsigned long)tf.done, (unsigned long)tf.early);
    (void)event; (void)scene; (void)t0; (void)t1; (void)t2; (void)t3; (void)tf;   // debugf is compiled out in release
}

// From the current scene to `next` (a cut, or the middle of a fade). The
// cleanup hands the old scene's sprites and surfaces to engine_call_after_rdp()
// (D43); a switch to another scene then releases the frame queues, whose wait
// runs those frees, so the next scene's loads reuse that memory. A switch to
// the same scene (the benchmark between kinds) and a soft reset keep the
// queues and do not wait: the frees follow within a frame or two.
static void switch_to(SceneManager *mgr, Scene *next) {
    uint32_t t0 = TICKS_READ();
    if (mgr->current && mgr->current->loaded) {
        scene_cleanup(mgr->current);
        // The panorama it leaves goes now, unless the next scene keeps it:
        // the release's wait below runs that free before the next on_init
        scene_release_engine_state(next->inherit);
    }
    uint32_t t1 = TICKS_READ();
    if (mgr->current != next) engine_frame_queue_release();   // the old scene's queue memory
    uint32_t t2 = TICKS_READ();
    mgr->current = next;
    scene_init(next);
    log_switch("switch", next, t0, t1, t2, TICKS_READ());
}

void scene_manager_switch(SceneManager *mgr, Scene *next,
                          TransitionType type, float speed) {
    if (type == TRANSITION_CUT) {
        // Instant switch
        switch_to(mgr, next);
        mgr->transitioning = false;
    } else {
        // Start fade transition
        mgr->pending = next;
        mgr->transition_type = type;
        mgr->transition_speed = speed;
        mgr->transition_progress = 0.0f;
        mgr->phase = 0;  // fade-out
        mgr->transitioning = true;
    }
}

void scene_manager_update(SceneManager *mgr, float dt) {
    // Handle scene reset request (reusable soft-reset for any scene)
    if (mgr->current && mgr->current->reset_requested) {
        mgr->current->reset_requested = false;
        uint32_t t0 = TICKS_READ();
        scene_cleanup(mgr->current);          // its sprites wait for the RDP (switch_to)
        scene_release_engine_state(mgr->current->inherit);   // its panorama too: no release here
        uint32_t t1 = TICKS_READ();
        scene_init(mgr->current);
        log_switch("reset", mgr->current, t0, t1, t1, TICKS_READ());
        return;  // Let init settle — update starts next frame
    }

    if (!mgr->transitioning) {
        // Normal update
        if (mgr->current) {
            scene_update(mgr->current, dt);
        }
        return;
    }

    // Transition in progress
    mgr->transition_progress += mgr->transition_speed * dt;

    if (mgr->phase == 0) {
        // Fade-out phase: still updating current scene
        if (mgr->current) {
            scene_update(mgr->current, dt);
        }
        if (mgr->transition_progress >= 1.0f) {
            // Fade-out complete — switch scenes
            switch_to(mgr, mgr->pending);
            mgr->pending = NULL;
            mgr->phase = 2;  // fade-in
            mgr->transition_progress = 0.0f;
        }
    } else if (mgr->phase == 2) {
        // Fade-in phase: updating new scene
        if (mgr->current) {
            scene_update(mgr->current, dt);
        }
        if (mgr->transition_progress >= 1.0f) {
            // Transition complete
            mgr->transitioning = false;
            mgr->transition_progress = 1.0f;
        }
    }
}

void scene_manager_draw(SceneManager *mgr) {
    // Draw current scene
    if (mgr->current) {
        scene_draw(mgr->current);
    }

    // Draw transition overlay
    if (mgr->transitioning) {
        // Compute alpha: fade-out = increasing, fade-in = decreasing
        float alpha_f;
        if (mgr->phase == 0) {
            alpha_f = mgr->transition_progress;
        } else {
            alpha_f = 1.0f - mgr->transition_progress;
        }
        if (alpha_f < 0.0f) alpha_f = 0.0f;
        if (alpha_f > 1.0f) alpha_f = 1.0f;
        uint8_t alpha = (uint8_t)(alpha_f * 255.0f);

        // Black or white over the whole frame, HUD included: the colour
        // grade's blended rectangle (postfx.h)
        uint8_t level = mgr->transition_type == TRANSITION_FADE_WHITE ? 0xFF : 0x00;
        postfx_draw_fade(RGBA32(level, level, level, alpha));
    }
}

bool scene_manager_is_transitioning(const SceneManager *mgr) {
    return mgr->transitioning;
}

Scene *scene_manager_current(const SceneManager *mgr) {
    return mgr->current;
}

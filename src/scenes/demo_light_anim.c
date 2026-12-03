#include "demo_light_anim.h"
#include <libdragon.h>
#include "../render/light_anim.h"
#include "../ui/settings.h"

// The demo's animated point lights (demo_light_anim.h, docs/LIGHT_ANIM.md).
// The rebase and restore logic is light_anim_track_update's (host-tested);
// this file is the demo's choice of animations and its two options.

#define ANIM_LIGHTS 2               // the demo's two point lights (apply_point_lights)

static LightAnimTrack track;
static int            pt_shown = -1;     // Pt Lights as Light Anim's row last showed it (-1: not yet)

// Light 0 (the left pillar, under the fire and its torch flame) flickers;
// light 1 (the right pillar's) circles the cube, between it and the pillars,
// starting at its own side
static LightAnim make_anim(int i, const PointLight *base, void *ctx) {
    (void)ctx;
    if (i == 0)
        return light_anim_flicker(0, base, 0.6f * base->intensity, 1.15f * base->intensity,
                                  0.06f, 10.0f, 0x70C4u);
    vec3_t centre = {0.0f, base->position.y + 10.0f, 0.0f};
    return light_anim_orbit(i, base, centre, 180.0f, 6.0f,
                            light_anim_turn_of(base->position.x, base->position.z));
}

void demo_light_anim_init(Scene *scene) {
    (void)scene;
    light_anim_track_reset(&track);
    pt_shown = -1;
}

void demo_light_anim_update(Scene *scene, float dt) {
    settings_take(SETTING_LIGHT_ANIM);
    // Greyed out while there are no point lights, as the other point-light rows
    bool pt = settings_bool(SETTING_POINT_LIGHTS);
    if (pt != pt_shown) {
        settings_set_disabled(SETTING_LIGHT_ANIM, !pt);
        pt_shown = pt;
    }
    LightConfig *lc = &scene->lighting;
    int n = lc->point_light_count < ANIM_LIGHTS ? lc->point_light_count : ANIM_LIGHTS;
    light_anim_track_update(&track, lc->point_lights, n, settings_bool(SETTING_LIGHT_ANIM), dt, make_anim, NULL);
}

void demo_light_anim_cleanup(Scene *scene) {
    (void)scene;
    light_anim_track_reset(&track);
}

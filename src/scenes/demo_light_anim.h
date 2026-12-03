#ifndef DEMO_LIGHT_ANIM_H
#define DEMO_LIGHT_ANIM_H

/*
 * The demo's animated point lights (ROADMAP_v2 Phase 3 S10,
 * docs/LIGHT_ANIM.md): with Pt Lights and the Lighting tab's Light Anim on,
 * the left pillar's light flickers like its torch and the right one circles
 * the cube. With Light Anim off the lights are exactly what the point-light
 * options made them.
 */

#include "../scene/scene.h"

void demo_light_anim_init(Scene *scene);
// In the demo's update, after the point-light options were applied: the
// Light Anim option, then the lights advanced by dt
void demo_light_anim_update(Scene *scene, float dt);
void demo_light_anim_cleanup(Scene *scene);

#endif

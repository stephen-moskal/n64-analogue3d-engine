#ifndef DEMO_SKY_H
#define DEMO_SKY_H

/*
 * The demo's sky panorama and colour grade (Phase 3 S9, docs/SKY.md): the
 * Environ tab's Panorama and Grade options. demo_scene.c calls one function
 * from each of its callbacks.
 */

void demo_sky_init(void);        // demo_init: the grade is drawn by demo_sky_post_draw
void demo_sky_apply(void);       // demo_init, after the atmosphere: both options now, their change flags
                                 //   left for the first update
void demo_sky_update(void);      // demo_update, after the atmosphere options are applied
void demo_sky_post_draw(void);   // demo_post_draw, after the particles and before the HUD
void demo_sky_cleanup(void);     // demo_cleanup (the panorama and the grade: the engine's, F23)

#endif

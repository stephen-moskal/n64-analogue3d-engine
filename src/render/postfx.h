#ifndef POSTFX_H
#define POSTFX_H

/*
 * Full-screen passes over the finished picture (Phase 3 S9, docs/SKY.md):
 * the colour grade (presets in postfx_grade.h) and the scene manager's fade
 * share one blended rectangle. One pass costs the RDP a full read-modify-
 * write of the framebuffer, ~1.6 ms on the A3D (Bench = Fillrate: one
 * blended layer), and the CPU a few microseconds.
 */

#include <libdragon.h>
#include "postfx_grade.h"

// One blended rectangle over the whole screen: every pixel moves c.a/255 of
// the way to c's RGB (standard mode, flat combiner, the MULTIPLY blender).
// Leaves the RDP in standard mode: whatever draws next sets its own.
void postfx_fill(color_t c);

// The scene manager's transition fade (scene.c): black or white at c.a
void postfx_draw_fade(color_t c);

// The frame's grade (grade_color()); nothing while it is off
void postfx_draw_grade(void);

// scene_draw()'s hook after the objects: the grade, unless a scene draws it
// itself (grade_set_deferred)
void postfx_scene_grade(void);

// Full-screen passes drawn since the last call, and their CPU time
typedef struct {
    int      passes;
    uint32_t us;
} PostfxStats;
PostfxStats postfx_stats_take(void);

#endif

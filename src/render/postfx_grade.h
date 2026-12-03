#ifndef POSTFX_GRADE_H
#define POSTFX_GRADE_H

/*
 * Colour grade presets (Phase 3 S9, docs/SKY.md "Colour grade"): the table
 * and the frame's grade, without rendering dependencies (host-tested).
 * postfx.c draws the grade: one blended full-screen rectangle that moves
 * every pixel `strength`/255 of the way to the preset's colour, the RDP
 * blender's one-pass lerp (it cannot multiply by a colour per channel).
 */

#include <libdragon.h>
#include <stdbool.h>

typedef enum {
    GRADE_OFF,
    GRADE_WARM,
    GRADE_COOL,
    GRADE_DUSK,
    GRADE_NIGHT,
    GRADE_COUNT
} GradeId;

// A choice that means "the atmosphere preset's grade" (Off under Custom)
#define GRADE_AUTO  (-1)

typedef struct {
    const char *name;
    color_t     tint;      // RGB the picture moves towards; A = how far (0 = no pass at all)
} GradeDef;

// The preset (Off for an id out of range)
const GradeDef *grade_def(int id);

// The grade a menu choice stands for: Auto takes the atmosphere preset's
// (preset_grade; GRADE_OFF under Custom), anything else is itself
GradeId grade_resolve(int choice, int preset_grade);

// The frame's grade, drawn by postfx_draw_grade(). A colour rather than an
// id, so a caller can grade with any colour (Bench = Sky draws the scene
// fade's rectangle this way); alpha 0 draws nothing.
void    grade_set(GradeId id);
void    grade_set_color(color_t tint);
color_t grade_color(void);
bool    grade_active(void);

// Who draws the grade: scene_draw() after the objects, before on_post_draw,
// unless the scene draws it itself (deferred) after 3-D content of its own
// post-draw, as the demo does after its particles
void grade_set_deferred(bool deferred);
bool grade_deferred(void);

#endif

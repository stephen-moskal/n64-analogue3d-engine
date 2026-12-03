#include "postfx.h"
#include "../engine/engine_config.h"
#include "../debug/stats.h"

static PostfxStats acc;

void postfx_fill(color_t c) {
    uint32_t t0 = TICKS_READ();
    // A rectangle, not two triangles: the same pixels for the RDP, a fraction
    // of the CPU (no edge set-up). Rectangles are safe in any mode
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
    rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
    rdpq_set_prim_color(c);
    rdpq_fill_rectangle(0, 0, ENGINE_SCREEN_W, ENGINE_SCREEN_H);
    STATS_INC(fill_rects);
    acc.passes++;
    acc.us += TICKS_TO_US(TICKS_DISTANCE(t0, TICKS_READ()));
}

void postfx_draw_fade(color_t c) {
    if (c.a) postfx_fill(c);
}

void postfx_draw_grade(void) {
    if (grade_active()) postfx_fill(grade_color());
}

void postfx_scene_grade(void) {
    if (!grade_deferred()) postfx_draw_grade();
}

PostfxStats postfx_stats_take(void) {
    PostfxStats s = acc;
    acc = (PostfxStats){0};
    return s;
}

#include "postfx_grade.h"

// Strengths are kept low: the lerp lifts the blacks towards the tint as much
// as it moves the whites, so a strong grade washes the picture out. Night's
// tint is a mid blue, not a dark one: the Night preset's light is dark
// already, and a dark tint on top hid the scene (ares, S9).
static const GradeDef grades[GRADE_COUNT] = {
    [GRADE_OFF]   = { "Off",   {0x00, 0x00, 0x00, 0x00} },
    [GRADE_WARM]  = { "Warm",  {0xFF, 0x90, 0x30, 0x28} },
    [GRADE_COOL]  = { "Cool",  {0x30, 0x70, 0xFF, 0x28} },
    [GRADE_DUSK]  = { "Dusk",  {0xA0, 0x40, 0x90, 0x38} },
    [GRADE_NIGHT] = { "Night", {0x20, 0x30, 0x70, 0x30} },
};

static color_t current;
static bool    deferred;

const GradeDef *grade_def(int id) {
    if (id < 0 || id >= GRADE_COUNT) id = GRADE_OFF;
    return &grades[id];
}

GradeId grade_resolve(int choice, int preset_grade) {
    int id = choice == GRADE_AUTO ? preset_grade : choice;
    return (id >= 0 && id < GRADE_COUNT) ? (GradeId)id : GRADE_OFF;
}

void grade_set(GradeId id) {
    current = grade_def(id)->tint;
}

void grade_set_color(color_t tint) {
    current = tint;
}

color_t grade_color(void) {
    return current;
}

bool grade_active(void) {
    return current.a != 0;
}

void grade_set_deferred(bool d) {
    deferred = d;
}

bool grade_deferred(void) {
    return deferred;
}

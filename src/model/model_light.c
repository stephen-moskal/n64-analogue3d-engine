// Light for one object at a time in a Tiny3D pass (model_light.h): a light
// probe's sample in place of the pass's ambient and sun, and the pass's light
// back afterwards from what model.c's set_lights() kept of it. Per-object
// code: both functions are MODEL_HOT and call nothing outside the block but
// Tiny3D's light setters (and, outside a pass, the module's cold refusal).

// For size, not speed, like the rest of the module (model.c): the Makefile
// compiles src/model/ with -Os
#include "model_internal.h"
#include <string.h>

// Below this squared length a sample's direction is none: Tiny3D normalises
// the direction, and a zero vector would make a NaN its conversion traps on
#define DIR_MIN_LEN2 1e-6f

// With no sun in the pass, the key goes after the point lights: the bridge
// uses at most MAX_POINT_LIGHTS of Tiny3D's slots then
_Static_assert(MAX_POINT_LIGHTS < T3D_LIGHTS_MAX, "a slot after the point lights for the probe's key");

// Finite, judged by the bits (inline: no call out of the block). libdragon
// builds with -ffast-math, under which GCC may turn !(x >= y) into x < y, a
// test a NaN passes; the VR4300 traps on converting a NaN or an infinity to
// an integer, as Tiny3D does with the direction and this file with colours
static inline __attribute__((always_inline)) bool finite_bits(float f) {
    uint32_t b;
    memcpy(&b, &f, sizeof(b));
    return (b & 0x7F800000u) != 0x7F800000u;
}

// 0..1 per channel as Tiny3D's 8 bits (model.c's rgba8(), which is cold): in
// the block itself, one copy for both colours. Each value is checked by its
// bits and clamped before the conversion, which then converts the clamped
// value whatever order the compiler gives the steps
MODEL_HOT static __attribute__((noinline)) void to_rgba8(uint8_t out[4], const float rgb[3]) {
    for (int c = 0; c < 3; c++) {
        float v = finite_bits(rgb[c]) ? rgb[c] : 0.0f;
        v = v > 0.0f ? v : 0.0f;
        v = v < 1.0f ? v : 1.0f;
        out[c] = (uint8_t)(int)(v * 255.0f + 0.5f);
    }
    out[3] = 0xFF;
}

MODEL_HOT void model_light_set(const LightProbeSample *s) {
    model_frame_sync();
    const ModelPassState *p = &model_pass_state;
    if (!p->open) {
        model_refuse(MODEL_WHY_NO_PASS);
        return;
    }
    uint8_t ambient[4], color[4];
    to_rgba8(ambient, s->ambient);
    to_rgba8(color, s->color);
    const float *d = s->direction;
    T3DVec3 dir = {{d[0], d[1], d[2]}};
    const float len2 = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
    if (!finite_bits(len2) || len2 < DIR_MIN_LEN2) {
        // No direction, or one that is not finite (a NaN or an infinity in
        // any component makes len2 one): no key, from above
        dir = (T3DVec3){{0.0f, 1.0f, 0.0f}};
        color[0] = color[1] = color[2] = 0;
    }
    t3d_light_set_ambient(ambient);
    if (p->light_sun) {
        // The pass's sun is light 0: the key takes its place, the point lights stay
        t3d_light_set_directional(0, color, &dir);
    } else {
        // No sun (an unlit pass, or a sun without a direction): the key after
        // the point lights, and one light more
        t3d_light_set_directional(p->light_count, color, &dir);
        t3d_light_set_count(p->light_count + 1);
    }
}

MODEL_HOT void model_light_reset(void) {
    model_frame_sync();                     // as model_light_set(): a pass a past frame left open is closed first
    const ModelPassState *p = &model_pass_state;
    if (!p->open) return;
    t3d_light_set_ambient(p->light_ambient);
    if (p->light_sun) {
        const T3DVec3 dir = {{p->light_sun_dir[0], p->light_sun_dir[1], p->light_sun_dir[2]}};
        t3d_light_set_directional(0, p->light_sun_color, &dir);
    } else {
        t3d_light_set_count(p->light_count);
    }
}

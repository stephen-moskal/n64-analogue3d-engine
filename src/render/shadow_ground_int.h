#ifndef SHADOW_GROUND_INT_H
#define SHADOW_GROUND_INT_H

// What shadow_ground.c, shadow_ground_blend.c and since SH2 shadow_ground_clip.c
// and shadow_ground_fade.c share; internal to them (a game includes
// shadow_ground.h). The projection and the blob's corner count are in
// shadow_ground_proj.inc, a static copy in each file that projects.

#include "shadow_ground.h"

struct Scene;

// How a caster's shadow is drawn in the scene-level loop: shadow_draw_grounded()'s signature
typedef int (*ShadowGroundedFn)(const Camera *cam, const LightConfig *light, const ShadowCaster *caster,
                                const ShadowGroundConfig *cfg);

// The scene-level casters' loop: each visible object with
// SCENE_OBJ_CASTS_SHADOW and a mesh as a ShadowCaster, drawn by
// shadow_ground_loop_blob when the blended form has set it (its soft blobs;
// NULL again after the loop), else by shadow_draw_grounded(). The drawer
// travels beside the call, not in it: with four arguments (the o64 ABI's
// registers) shadow_ground_casters() reaches the loop by a jump and puts no
// frame of its own over the loop's. Since SH2 the faded and the clipped
// forms set it as well (their drawer per caster)
extern ShadowGroundedFn shadow_ground_loop_blob;
void shadow_ground_casters_loop(const struct Scene *scene, const Camera *cam, const LightConfig *light,
                                const ShadowGroundConfig *cfg);

// The blended form's soft blob of a caster (shadow_ground_blend.c's
// grounded_soft(): on the ground found, else on the floor plane); the faded
// loop draws with it too
extern const ShadowGroundedFn shadow_ground_soft_drawer;

// Whether the running blended or soft pass's colour is at its full strength
// (Phase 4 SH2): set by pass_mode() (shadow_ground_blend.c) at every blended or
// soft pass's start, whoever starts it, cleared by a fade below full strength,
// which from then on knows the alpha it issued (shadow_ground_fade.c) and
// issues a colour only when the alpha changes
extern bool shadow_pass_full;

// Whether a blend pointer can be read: 4-aligned, its ShadowBlend inside
// RDRAM's cached window. A ShadowGroundConfig filled field by field on the
// stack holds the toolchain's 0xFEFEFEFE in .blend, which is not. Read from
// __boot_memsize as particle.c does: get_memory_size() would also mark
// libdragon's expansion-pak warning as handled (docs/LIBDRAGON_FINDINGS.md).
// No call: shadow_ground_casters() keeps no frame of its own
static inline bool shadow_blend_readable(const ShadowBlend *b) {
    const uintptr_t at = (uintptr_t)b - (uintptr_t)KSEG0_START_ADDR;     // below KSEG0: wraps, refused
    return !((uintptr_t)b & 3) && at <= (uintptr_t)(uint32_t)__boot_memsize - sizeof(ShadowBlend);
}

// A blend the scene-level calls use: readable, and built with SHADOW_BLEND()
// (its .casters a function of the program, between libdragon's __text_start
// and __text_end), the test shadow_ground_casters() makes
static inline bool shadow_blend_usable(const ShadowBlend *b) {
    extern char __text_start[], __text_end[];
    if (!b || !shadow_blend_readable(b)) return false;
    const uintptr_t f = (uintptr_t)b->casters;
    return f >= (uintptr_t)__text_start && f < (uintptr_t)__text_end && !(f & 3);
}

// A bool of a blend read as its byte: a ShadowBlend filled field by field
// carries the toolchain's 0xFE there, which as a _Bool the compiler may hand
// on as it is
static inline bool shadow_blend_flag(const bool *field) {
    uint8_t raw;
    memcpy(&raw, field, 1);
    return raw != 0;
}

#endif

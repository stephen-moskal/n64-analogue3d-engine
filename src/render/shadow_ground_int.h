#ifndef SHADOW_GROUND_INT_H
#define SHADOW_GROUND_INT_H

// What shadow_ground.c and shadow_ground_blend.c share; internal to the two (a
// game includes shadow_ground.h). The projection and the blob's corner count
// are in shadow_ground_proj.inc, a static copy in each file.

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
// frame of its own over the loop's
extern ShadowGroundedFn shadow_ground_loop_blob;
void shadow_ground_casters_loop(const struct Scene *scene, const Camera *cam, const LightConfig *light,
                                const ShadowGroundConfig *cfg);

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

#endif

// Blended shadows faded in by distance (shadow_ground.h, "Fade by distance";
// docs/LIGHTING.md "Fade by distance"; Phase 4 SH2): a caster's strength set by
// one SET_PRIM_COLOR before its shadow, the blended loop with each caster
// faded. Cold code in a file of its own, named to sort after
// shadow_ground_blend.c: the functions linked before it keep their addresses
// in a game that fades (docs/LIGHTING.md, "Placement"). Linked by a game that
// calls shadow_pass_fade() or builds a blend with SHADOW_BLEND_FADED() (which
// names shadow_ground_casters_fade()); a game that blends without fading links
// none of it.

#include "shadow_ground.h"
#include "shadow_ground_int.h"
#include "../scene/scene.h"

// The faded loop's state: set before the loop, read per caster
static struct {
    const ShadowBlend *blend;
    ShadowGroundedFn   draw;
    float              start, end;
} fade;

// The alpha the last fade issued; what is in force when shadow_pass_full
// (shadow_ground_blend.c's pass_mode() sets it at every blended or soft pass's
// start) is clear
static uint8_t fade_alpha;

bool shadow_pass_fade(const LightConfig *light, const ShadowBlend *b, float factor) {
    // Full strength asked with full strength in force: nothing to do
    if (shadow_pass_full && factor >= 1.0f) return true;
    // The pass's colour at its full strength, as shadow_pass_blend() computes
    // it: NULL, or a blend that cannot be read, the defaults, as there
    const bool ok = b && shadow_blend_readable(b);
    const float lo = ok ? b->strength_lo : SHADOW_BLEND_STRENGTH_LO_DEFAULT;
    const float hi = ok ? b->strength_hi : SHADOW_BLEND_STRENGTH_HI_DEFAULT;
    const uint8_t full = shadow_blend_alpha(light->shadow.darkness, lo, hi);
    const uint8_t a = shadow_fade_alpha(full, factor);
    if (a == 0) return false;
    if (a != (shadow_pass_full ? full : fade_alpha))
        rdpq_set_prim_color(ok ? RGBA32(b->tint[0], b->tint[1], b->tint[2], a) : RGBA32(0, 0, 0, a));
    shadow_pass_full = a == full;
    fade_alpha = a;
    return true;
}

// A caster of the faded loop: its distance to the camera, its strength from
// the band, then the loop's drawer; nothing past the band's end (skipped
// after the loop has built its caster, before its ground and its shadow). Its
// last call is a jump: no frame of its own under the drawer's
static int fade_caster(const Camera *cam, const LightConfig *light, const ShadowCaster *caster,
                       const ShadowGroundConfig *cfg) {
    const float dx = caster->position.x - cam->position.x, dy = caster->position.y - cam->position.y;
    const float dz = caster->position.z - cam->position.z;
    const float f = shadow_fade_factor(dx * dx + dy * dy + dz * dz, fade.start, fade.end);
    if (!(f > 0.0f) || !shadow_pass_fade(light, fade.blend, f)) return SHADOW_CAST_NONE;
    return fade.draw(cam, light, caster, cfg);
}

// The blended loop with the band on: shadow_ground_casters_blend()'s pass (soft
// for SHADOW_BLOB's blobs with .soft), its casters each faded. Out of line,
// with the loop's four arguments: the frame over the loop is this one alone,
// as the blended loop's is
static __attribute__((noinline)) void casters_faded(const Scene *scene, const Camera *cam, const LightConfig *light,
                                                    const ShadowGroundConfig *cfg) {
    const ShadowBlend *b = cfg->blend;
    const bool soft = shadow_blend_flag(&b->soft) && light->shadow.mode == SHADOW_BLOB;
    if (soft) shadow_pass_soft(light, b);
    else      shadow_pass_blend(light, b);
    fade.blend = b;
    fade.draw = soft ? shadow_ground_soft_drawer : shadow_draw_grounded;
    fade.start = b->fade_start;
    fade.end = b->fade_end;
    shadow_ground_loop_blob = fade_caster;
    shadow_ground_casters_loop(scene, cam, light, cfg);
    shadow_ground_loop_blob = NULL;
    if (soft) shadow_pass_blend(light, b);      // back to the flat blend, as the blended loop leaves it
    else      shadow_pass_fade(light, b, 1.0f); // its full strength again
}

void shadow_ground_casters_fade(const Scene *scene, const Camera *cam, const LightConfig *light,
                                const ShadowGroundConfig *cfg) {
    // No band (or no blend that can be read: the blended loop draws such a
    // config's casters hard, as it always has): the blended loop, by a jump
    const ShadowBlend *b = cfg ? cfg->blend : NULL;
    if (!b || !shadow_blend_readable(b) || !shadow_fade_on(b->fade_start, b->fade_end)) {
        shadow_ground_casters_blend(scene, cam, light, cfg);
        return;
    }
    casters_faded(scene, cam, light, cfg);
}

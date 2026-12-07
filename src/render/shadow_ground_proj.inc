// The helpers shadow_ground.c and shadow_ground_blend.c both use, one source and a
// static copy in each (included where shadow_ground.c has always defined
// them, so its code is what it was before shadow_ground_blend.c existed)

// One corner on screen as shadow_draw_blob() projects it; false behind the
// camera, outside the guard band, or not finite (rdpq_triangle() converts the
// coordinates to fixed point, which traps on NaN and overflow)
static bool project(const Camera *cam, const vec3_t *p, float half_depth, float out[3]) {
    vec4_t clip;
    mat4_mul_vec3(&clip, &cam->vp, p);
    if (!shadow_ground_finite(clip.w) || clip.w < 1.0f) return false;
    const float inv_w = 1.0f / clip.w;
    const float x = (clip.x * inv_w * 0.5f + 0.5f) * (float)ENGINE_SCREEN_W;
    const float y = (1.0f - (clip.y * inv_w * 0.5f + 0.5f)) * (float)ENGINE_SCREEN_H;
    float depth = clip.z * inv_w * 0.5f + half_depth;
    if (!shadow_ground_finite(x) || !shadow_ground_finite(y) || !shadow_ground_finite(depth)) return false;
    if (x < ENGINE_GUARD_X_MIN || x > ENGINE_GUARD_X_MAX || y < ENGINE_GUARD_Y_MIN || y > ENGINE_GUARD_Y_MAX)
        return false;
    if (depth < 0.0f) depth = 0.0f;
    if (depth > 1.0f) depth = 1.0f;
    out[0] = x;
    out[1] = y;
    out[2] = depth;
    return true;
}

// A config filled field by field instead of with SHADOW_GROUND_CONFIG() leaves
// .sides at whatever was there (-ftrivial-auto-var-init's pattern is 0xFE):
// debug builds say so once; the value is clamped either way
static int blob_sides(const ShadowGroundConfig *c) {
#ifndef NDEBUG
    static bool told;
    if (c->sides > SHADOW_GROUND_MAX_SIDES && !told) {
        told = true;
        debugf("shadow_ground: ShadowGroundConfig.sides = %u, above SHADOW_GROUND_MAX_SIDES (%d): clamped; build the "
               "config with SHADOW_GROUND_CONFIG() (logged once)\n", (unsigned)c->sides, SHADOW_GROUND_MAX_SIDES);
    }
#endif
    return shadow_ground_sides(c->sides);
}

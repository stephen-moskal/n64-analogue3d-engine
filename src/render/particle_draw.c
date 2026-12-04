#include "particle_internal.h"
#include "../debug/stats.h"
#include "atmosphere.h"
#include "../engine/hot.h"
#include "../engine/engine_config.h"

// Particle renderer (hot path). The simulation is in particle.c.

ENGINE_HOT void particle_draw(const Camera *cam) {
    // The live particles by blend mode (particle.c, once per frame): the
    // emitters are read there, the drawing loops below touch only the pool
    ParticleBatch batch[PARTICLE_BLEND_COUNT] ENGINE_NOINIT;
    int alive = particle_batches(batch);
    STATS_SET(particles_alive, alive);
    if (alive == 0) return;

    bool use_fog = atmosphere_get_fog_enabled();

    // A particle is a quad spanned by the camera's right and up axes, so it
    // is parallel to the image plane (the camera has no roll) and projects to
    // a screen-aligned square at a single depth. One transform of the centre
    // gives all four corners exactly: half-size in pixels = scale * P / w,
    // with P the projection's x/y scale times half the screen size (D14; this
    // replaces four corner transforms and a frustum sphere test).
    const float px = cam->proj.m[0][0] * (0.5f * ENGINE_SCREEN_W);
    const float py = cam->proj.m[1][1] * (0.5f * ENGINE_SCREEN_H);

    // The loop reads the matrix for every particle: a copy on the stack, as
    // the camera (scene_view_camera(), pinned at 0x0368) shares D-cache
    // colours with the particle pool (src/engine/hot_data.ld, D35)
    const mat4_t vp = cam->vp;
    const float near_plane = cam->near_plane;

    // One RDP mode for every particle; only the blender changes between the
    // two batches. Z read on, Z write off (same as shadows): opaque geometry
    // hides the particles behind it, and particles never hide each other.
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
    rdpq_mode_zbuf(true, false);

    int tri_count = 0;
    // The prim colour last set, packed RGBA: 0 (alpha 0) is never drawn, so it
    // stands for "none yet". One compare per particle (Phase 3 S7b; four
    // byte compares and a flag before, the same commands)
    uint32_t last_rgba = 0;
    // A textured emitter's slice (Phase 3 S7b) sets a mode of its own; the
    // next flat slice puts the flat one back. Without textured emitters no
    // command changes
    bool mode_textured = false;
    // Each particle's corners: X Y Z, and for a textured slice S T 1/W
    // (TRIFMT_ZBUF_TEX; the flat format reads the first three). Here rather
    // than in the loop: a textured slice writes the constant 1/W once
    float screen[4][6] ENGINE_NOINIT;

    // Alpha-blended particles first: smoke covers what is behind it. Then the
    // additive ones: a glow is order-independent, and fire seen through smoke
    // stays bright. Neither batch is sorted by depth (D13, PARTICLES.md).
    for (int pass = 0; pass < PARTICLE_BLEND_COUNT; pass++) {
        const bool additive = pass == 1;
        const ParticleBatch *b = &batch[additive ? PARTICLE_BLEND_ADDITIVE : PARTICLE_BLEND_ALPHA];
        if (b->count == 0) continue;
        rdpq_mode_blender(additive ? RDPQ_BLENDER_ADDITIVE : RDPQ_BLENDER_MULTIPLY);

        for (int s = 0; s < b->slices; s++) {
            const int to = b->to[s];
            // The slice's mode and sheet, once per emitter (cold code): every
            // particle of a textured emitter draws from one bind, its frame
            // chosen by its texture coordinates
            ParticleSliceTex st ENGINE_NOINIT;
            const bool slice_tex = (b->textured >> s) & 1;
            bool tex = false;
            if (slice_tex || mode_textured) {
                int m = particle_slice_mode(slice_tex ? b->from[s] : -1, additive, mode_textured, &st);
                if (m < 0) continue;                            // its sheet was freed: nothing to draw
                tex = m > 0;
                mode_textured = tex;
                // The quad lies at one depth: a constant 1/W draws it exactly
                // without perspective
                if (tex) screen[0][5] = screen[1][5] = screen[2][5] = screen[3][5] = 1.0f;
            }
            const rdpq_trifmt_t *fmt = tex ? &TRIFMT_ZBUF_TEX : &TRIFMT_ZBUF;
            for (int i = b->from[s]; i < to; i++) {
                const Particle *p = &particle_pool[i];
                if (!p->alive) continue;

                // Skip fully transparent particles
                if (p->color[3] == 0) continue;

                vec4_t clip;
                mat4_mul_vec3(&clip, &vp, &p->position);
                if (clip.w < near_plane) continue;              // centre in front of the near plane

                float inv_w = 1.0f / clip.w;
                float ndc_z = clip.z * inv_w;
                if (ndc_z > 1.0f) continue;                     // beyond the far plane

                float cx = (clip.x * inv_w * 0.5f + 0.5f) * (float)ENGINE_SCREEN_W;
                float cy = (1.0f - (clip.y * inv_w * 0.5f + 0.5f)) * (float)ENGINE_SCREEN_H;
                float hx = p->scale * px * inv_w;
                float hy = p->scale * py * inv_w;

                // Entirely off screen, or past the guard band
                if (cx + hx < 0.0f || cx - hx > (float)ENGINE_SCREEN_W || cy + hy < 0.0f || cy - hy > (float)ENGINE_SCREEN_H)
                    continue;
                if (cx - hx < ENGINE_GUARD_X_MIN || cx + hx > ENGINE_GUARD_X_MAX ||
                    cy - hy < ENGINE_GUARD_Y_MIN || cy + hy > ENGINE_GUARD_Y_MAX)
                    continue;

                float depth = ndc_z * 0.5f + 0.5f;
                if (depth < 0.0f) depth = 0.0f;

                // Fog: an additive particle fades to black (adds less light,
                // where blending toward the fog colour would brighten it); an
                // alpha particle keeps its colour and thins out
                uint8_t pr = p->color[0], pg = p->color[1];
                uint8_t pb = p->color[2], pa = p->color[3];
                if (use_fog) {
                    float dim = 1.0f - fog_calculate_factor(clip.w);
                    if (additive) {
                        pr = (uint8_t)(pr * dim);
                        pg = (uint8_t)(pg * dim);
                        pb = (uint8_t)(pb * dim);
                    }
                    pa = (uint8_t)(pa * dim);
                    if (pa == 0) continue;
                }

                // Only change prim color when it differs
                const uint32_t rgba = (uint32_t)pr << 24 | (uint32_t)pg << 16 | (uint32_t)pb << 8 | pa;
                if (rgba != last_rgba) {
                    rdpq_set_prim_color(color_from_packed32(rgba));
                    last_rgba = rgba;
                }

                // Corners TL, TR, BL, BR (screen Y points down); a textured
                // slice's S T: the frame's texels in the sheet from its
                // origin, half a texel inside on every side (anim_rect_uv())
                screen[0][0] = cx - hx; screen[0][1] = cy - hy; screen[0][2] = depth;
                screen[1][0] = cx + hx; screen[1][1] = cy - hy; screen[1][2] = depth;
                screen[2][0] = cx - hx; screen[2][1] = cy + hy; screen[2][2] = depth;
                screen[3][0] = cx + hx; screen[3][1] = cy + hy; screen[3][2] = depth;
                if (tex) {
                    const float s0 = (float)p->frame_s + ANIM_UV_INSET, s1 = s0 + st.span_w;
                    const float t0 = (float)p->frame_t + ANIM_UV_INSET, t1 = t0 + st.span_h;
                    screen[0][3] = s0; screen[0][4] = t0;
                    screen[1][3] = s1; screen[1][4] = t0;
                    screen[2][3] = s0; screen[2][4] = t1;
                    screen[3][3] = s1; screen[3][4] = t1;
                }

                // Emit 2 triangles: (TL, TR, BR) and (TL, BR, BL)
                rdpq_triangle(fmt, screen[0], screen[1], screen[3]);
                rdpq_triangle(fmt, screen[0], screen[3], screen[2]);
                tri_count += 2;
            }
        }
    }

    STATS_ADD(tris_particle, tri_count);
    STATS_ADD(particles_drawn, tri_count / 2);
}

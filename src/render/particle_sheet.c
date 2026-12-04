#include "particle_internal.h"
#include "texture.h"

// Textured particles' render mode (Phase 3 S7b): cold code that
// particle_draw() calls once per emitter slice, never per particle, so the
// pinned renderer only grows by its texture coordinates. Its own file:
// particle_draw.o is pinned whole (its float constants too, engine/hot_data.ld).

// The sheet the textured mode was last set up with: a textured slice right
// after another of the same sheet keeps the mode and the bind (the pass's
// blender is set by particle_draw() itself)
static const AnimTexture *bound_sheet;

// The textured emitter whose slice starts at pool index `from` (a textured
// slice is in a batch only with particles alive, so it is not empty and no
// other textured emitter starts there)
static const ParticleEmitter *emitter_at(int from) {
    for (int e = 0; e < PARTICLE_MAX_EMITTERS; e++) {
        const ParticleEmitter *em = &particle_emitters[e];
        if (em->def && em->textured && em->pool_count > 0 && em->pool_start == from) return em;
    }
    return NULL;
}

// The slice's texture-coordinate spans (ParticleSliceTex)
static void slice_frame(const AnimTexture *at, ParticleSliceTex *out) {
    out->span_w = (float)at->sheet.frame_w - 2.0f * ANIM_UV_INSET;
    out->span_h = (float)at->sheet.frame_h - 2.0f * ANIM_UV_INSET;
}

int particle_slice_mode(int from, bool additive, bool textured_now, ParticleSliceTex *out) {
    const ParticleEmitter *em = from >= 0 ? emitter_at(from) : NULL;
    if (from >= 0 && !em) return -1;
    const AnimTexture *at = em && em->def ? em->def->sheet : NULL;
    if (em && (!anim_texture_ready(at) || !at->whole || !particle_sheet_origins_fit(&at->sheet)))
        return -1;   // freed (or reloaded larger) under its emitter: the mode stays
    if (em && textured_now && at == bound_sheet) {
        slice_frame(at, out);
        return 1;
    }
    bound_sheet = at;

    // The flat mode as particle_draw() sets it at its start, or the same with
    // the texture: TEX0 x PRIM in colour and alpha, so the particle's colour
    // tints the frame and its alpha fades it (and a cut-out texel blends to
    // nothing), in either blender; Z read without Z write
    rdpq_set_mode_standard();
    rdpq_mode_combiner(em ? RDPQ_COMBINER_TEX_FLAT : RDPQ_COMBINER_FLAT);
    rdpq_mode_zbuf(true, false);
    rdpq_mode_blender(additive ? RDPQ_BLENDER_ADDITIVE : RDPQ_BLENDER_MULTIPLY);
    if (!em) return 0;

    // The whole sheet through the TMEM owner (an emitter is created only with
    // a sheet that fits): resident, it costs no load, whichever frames its
    // particles show; a colour-indexed one sets the TLUT mode
    rdpq_mode_filter(FILTER_BILINEAR);
    texture_bind(at->slot, -1);
    slice_frame(at, out);
    return 1;
}

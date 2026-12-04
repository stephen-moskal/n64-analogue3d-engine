#ifndef PARTICLE_INTERNAL_H
#define PARTICLE_INTERNAL_H

// State shared by the two halves of the particle system: particle.c (pool,
// emitters, update; no rendering, so it runs in the host tests) and
// particle_draw.c (the renderer, hot path). Not a public API: use particle.h.

#include "particle.h"

typedef struct {
    vec3_t  position;
    vec3_t  velocity;
    float   lifetime;           // seconds left
    float   inv_max_lifetime;   // 1 / lifetime at spawn (interpolation without a divide)
    uint8_t color[4];
    float   scale;
    bool    alive;
    // A textured emitter's (Phase 3 S7b): the frame shown, as its texel
    // origin in the sheet, set by the update (the renderer then needs no
    // multiplication per particle). In what was padding: the pool keeps its
    // size and D-cache colours (engine/hot_data.ld)
    uint8_t frame_s, frame_t;
} Particle;
_Static_assert(sizeof(Particle) == 44, "Particle keeps its 44 bytes: the pool is pinned (hot_data.ld)");

// The largest texel origin a frame of a particle sheet may have (the bytes
// above): every frame starts within the sheet's first 256 texels across and
// down. A sheet whose last column or row starts further is refused at create.
#define PARTICLE_SHEET_MAX_ORIGIN 255
static inline bool particle_sheet_origins_fit(const AnimSheet *s) {
    return (s->columns - 1) * s->frame_w <= PARTICLE_SHEET_MAX_ORIGIN &&
           (s->rows - 1) * s->frame_h <= PARTICLE_SHEET_MAX_ORIGIN;
}

typedef struct {
    const ParticleEmitterDef *def;
    vec3_t   position;
    bool     active;            // continuous spawning on
    bool     textured;          // def->sheet passed the checks at create (Phase 3 S7b)
    int      pool_start;        // first particle of this emitter's slice of the pool
    int      pool_count;        // particles reserved for this emitter
    float    spawn_accum;       // fractional accumulator for continuous spawning
} ParticleEmitter;

extern Particle        particle_pool[PARTICLE_MAX_POOL];
extern ParticleEmitter particle_emitters[PARTICLE_MAX_EMITTERS];
extern int             particle_pool_allocated;   // particles in use: [0, allocated)
extern bool            particle_initialized;

// The live particles of one blend mode: one pool range [from, to) per
// emitter of that mode (every emitter owns a contiguous slice of the pool)
// Small fields (Phase 3 S7b): the two batches lie on particle_draw()'s stack,
// whose lowest line is close above the particle pool's D-cache colours
// (engine/hot_data.ld; CONFIG.md, PARTICLE_MAX_POOL)
typedef struct {
    uint16_t count;             // live particles (at most PARTICLE_MAX_POOL)
    uint8_t  slices;
    uint8_t  textured;          // bit s: slice s is a textured emitter's (Phase 3 S7b)
    uint8_t  from[PARTICLE_MAX_EMITTERS];
    uint8_t  to[PARTICLE_MAX_EMITTERS];
} ParticleBatch;
_Static_assert(PARTICLE_MAX_POOL <= 255 && PARTICLE_MAX_EMITTERS <= 8, "ParticleBatch keeps pool indices in "
               "bytes and the textured slices in one byte");

// Groups the emitters' slices by blend mode and counts each mode's live
// particles; returns the total. particle_draw() calls it once per frame
// (particle.c: outside the hot-text block, and host-tested).
int particle_batches(ParticleBatch batch[PARTICLE_BLEND_COUNT]);

// A textured slice's span of texture coordinates, for the renderer: a
// particle's frame at texel origin (s, t) is drawn from s + ANIM_UV_INSET to
// that + span_w (anim_rect_uv(): half a texel inside the frame on every
// side), computed once per slice
typedef struct {
    float span_w, span_h;       // frame_w - 2 * ANIM_UV_INSET, frame_h - 2 * ANIM_UV_INSET
} ParticleSliceTex;

// The render mode for the next slice (Phase 3 S7b): `from` is the slice's
// first pool index when the batch marks it textured, else -1. -1: the flat
// particles' mode, as particle_draw() sets it at its start (its blender from
// `additive`); returns 0. A textured emitter (found by its slice): the textured
// mode and its sheet bound through the TMEM owner (once per slice: every
// particle of it shares the sheet; nothing at all when `textured_now`, the
// slice before set the textured mode, and it was for the same sheet); fills
// `out` and returns 1. -1: the emitter's sheet was freed under it (or loaded
// again larger than TMEM, or with frames past PARTICLE_SHEET_MAX_ORIGIN): skip the slice. Cold code in particle_sheet.c,
// called per slice, never per particle.
int particle_slice_mode(int from, bool additive, bool textured_now, ParticleSliceTex *out);

#endif

#ifndef PARTICLE_H
#define PARTICLE_H

#include <libdragon.h>
#include <stdbool.h>
#include "../math/vec3.h"
#include "camera.h"
#include "anim_texture.h"

// --- Constants ---

#define PARTICLE_MAX_POOL     128
#define PARTICLE_MAX_EMITTERS 8

// --- Enums ---

// Additive particles add colour x alpha to the framebuffer (fire, sparks,
// magic: order-independent). Alpha particles cover what is behind them by
// their alpha (smoke, dust); they are drawn first, unsorted (PARTICLES.md).
typedef enum {
    PARTICLE_BLEND_ADDITIVE,
    PARTICLE_BLEND_ALPHA,
    PARTICLE_BLEND_COUNT
} ParticleBlendMode;

typedef enum {
    PARTICLE_SPAWN_POINT,
    PARTICLE_SPAWN_SPHERE,
} ParticleSpawnShape;

// Textured particles (Phase 3 S7b): which frame of the clip a particle shows
typedef enum {
    PARTICLE_ANIM_AGE,          // its age, at the clip's own durations (loop, once, ping-pong as the clip says)
    PARTICLE_ANIM_LIFE,         // one pass of the clip stretched over the particle's life, whatever it lasts
} ParticleAnimTime;

// --- Effect definition (static const, data-driven) ---

typedef struct {
    int   burst_count;          // Particles per burst (0 = continuous only)
    float spawn_rate;           // Particles/sec for continuous mode (0 = burst only)

    float lifetime_min;         // Min lifetime in seconds
    float lifetime_max;         // Max lifetime in seconds

    vec3_t velocity_min;        // Per-axis min initial velocity
    vec3_t velocity_max;        // Per-axis max initial velocity

    vec3_t gravity;             // Acceleration per second^2
    float  drag;                // Velocity damping per second (0=none, 1=full stop)

    uint8_t color_start[4];    // RGBA at birth
    uint8_t color_end[4];      // RGBA at death

    float scale_start;          // Quad half-size at birth
    float scale_end;            // Quad half-size at death

    ParticleSpawnShape spawn_shape;
    float spawn_radius;         // Sphere radius for PARTICLE_SPAWN_SPHERE

    ParticleBlendMode blend_mode;

    // Textured, animated particles (Phase 3 S7b, docs/PARTICLES.md
    // "Textured particles"). NULL (the default): flat squares, drawn as
    // before. Set: each particle shows a frame of the sheet's clip, chosen
    // from its age, tinted and faded by its colour as a flat one is. The
    // sheet must be loaded and fit TMEM whole when the emitter is created
    // (anim_texture.h; one upload per emitter and frame at most), else the
    // create fails.
    const AnimTexture *sheet;
    uint8_t clip;               // the sheet's clip (index: anim_sheet_clip_index())
    uint8_t anim_time;          // ParticleAnimTime: PARTICLE_ANIM_AGE (default) or _LIFE
} ParticleEmitterDef;

// An effect that shows (audit finding F21): soft white additive puffs that
// rise a little and fade, 10 per burst and 10 a second while active, about a
// second each. A zero-initialised definition spawns nothing (no burst, no
// rate), and what it would spawn dies at once, at size 0, transparent. Name
// the fields to change after the defaults; the definition needs static
// storage (particle_emitter_create keeps the pointer):
//   static const ParticleEmitterDef sparks = PARTICLE_EMITTER_DEF(
//       .burst_count = 24, .spawn_rate = 0.0f, .color_start = {255, 200, 80, 255});
// (that initialiser uses GCC's constant compound literal extension;
// { PARTICLE_EMITTER_DEF_DEFAULT_FIELDS, ... } is the same in plain C).
// Overriding a default warns under -Wextra (-Woverride-init; not on here).
#define PARTICLE_EMITTER_DEF_DEFAULT_FIELDS                                           \
    .burst_count = 10, .spawn_rate = 10.0f, .lifetime_min = 0.8f, .lifetime_max = 1.2f, \
    .velocity_min = {-10.0f, 20.0f, -10.0f}, .velocity_max = {10.0f, 40.0f, 10.0f},    \
    .color_start = {255, 255, 255, 255}, .color_end = {255, 255, 255, 0},              \
    .scale_start = 6.0f, .scale_end = 2.0f,                                            \
    .spawn_shape = PARTICLE_SPAWN_POINT, .blend_mode = PARTICLE_BLEND_ADDITIVE
#define PARTICLE_EMITTER_DEF(...)     ((ParticleEmitterDef){PARTICLE_EMITTER_DEF_DEFAULT_FIELDS, __VA_ARGS__})
#define PARTICLE_EMITTER_DEF_DEFAULT  PARTICLE_EMITTER_DEF()

// --- API ---

void particle_init(void);
void particle_cleanup(void);

// Create an emitter. Returns handle (0..MAX-1) or -1 on failure: before
// particle_init(), no definition, a negative pool_size, every emitter in use
// (PARTICLE_MAX_EMITTERS) or not enough of the pool left (PARTICLE_MAX_POOL),
// or a sheet that is not loaded, does not fit TMEM whole or has no such clip.
// Running out is a normal condition: the call returns -1 and debug builds log
// which limit it was, once.
// The emitter keeps the `def` pointer (it is not copied): the definition must
// stay valid until the emitter is destroyed (use static storage; debug builds
// assert when it lies on the stack).
// pool_size: number of particles reserved for this emitter from global pool.
int  particle_emitter_create(const ParticleEmitterDef *def, vec3_t position,
                             int pool_size);
void particle_emitter_destroy(int handle);
void particle_emitter_set_position(int handle, vec3_t position);
void particle_emitter_burst(int handle);
void particle_emitter_set_active(int handle, bool active);

void particle_update(float dt);
void particle_draw(const Camera *cam);
int  particle_alive_count(void);

#endif

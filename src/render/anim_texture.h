#ifndef ANIM_TEXTURE_H
#define ANIM_TEXTURE_H

/*
 * A sprite sheet ready to draw (Phase 3 S7b, docs/SPRITE_ANIM.md "Drawing a
 * sheet"): the sheet's clips (an AnimSheet, render/anim_sprite.h) and its
 * image in a texture slot, loaded together, checked against each other and
 * freed together. The billboards (BillboardData.sheet) and the particles
 * (ParticleEmitterDef.sheet) draw from one.
 *
 *   static AnimTexture gem;                          // static storage: players and drawers keep pointers
 *   anim_texture_load(&gem, "rom:/anim/gem_spin.anim", 8, 15);    // on_init: a slot of 8..15
 *   anim_sprite_init(&player, &gem.sheet);
 *   ...
 *   anim_texture_free(&gem);                          // on_cleanup
 *
 * The image is the sprite the .anim names (rom:/<image>.sprite). Loading
 * checks that it exists (a missing sprite is a status, not libdragon's
 * assert), that its texel format is the sheet's and its size the grid's. A
 * sheet whose image fits TMEM whole (2 KB of CI4 texels: a 64x32 sheet of
 * 16x16 frames) is drawn with one upload for all its frames, the frame
 * chosen by texture coordinates; a larger one (the 128x64 sheets of 32x32
 * frames) uploads the frame it draws, through the TMEM owner
 * (texture_load_sheet(), render/texture.h). Particles need the first kind.
 *
 * Pure fields, no libdragon in this header: the particle simulation (host-
 * tested) reads them. The functions are in anim_texture.c.
 */

#include <stdbool.h>
#include <stdint.h>
#include "anim_sprite.h"

typedef enum {
    ANIM_TEXTURE_OK,
    ANIM_TEXTURE_SHEET,         // the .anim did not load (sheet_status says why)
    ANIM_TEXTURE_MISSING,       // the sprite the sheet names is not in the ROM
    ANIM_TEXTURE_NO_SLOT,       // no free slot in the range, or the sprite cannot be bound (texture.c logs which)
    ANIM_TEXTURE_FORMAT,        // the sprite's texel format is not the sheet's
    ANIM_TEXTURE_SIZE,          // the sprite is not the grid's size (columns x frame_w by rows x frame_h)
} AnimTextureStatus;

// A loaded sheet and its image. Lives where its users can point at it (a
// static, a struct the scene keeps): players point at `sheet`, billboards
// and emitter definitions at the AnimTexture. Never copy one that is loaded.
typedef struct {
    AnimSheet sheet;            // the clips: anim_sprite_init(&player, &t.sheet)
    int16_t   slot;             // the texture slot of the image (TEX_SLOT_NONE when not loaded)
    bool      loaded;           // both loaded and checked (a zeroed AnimTexture: false)
    bool      whole;            // the image fits TMEM whole: bound whole, its frames by texture coordinates
                                //   (one upload for every frame, unless the TMEM owner cannot plan the
                                //   sprite: mipmaps, its own texparms, RGBA32 upload at every bind)
    uint8_t   status;           // AnimTextureStatus of the last load
    uint8_t   sheet_status;     // AnimLoadStatus of the .anim
} AnimTexture;

// Loads the sheet at `anim_path` ("rom:/anim/<name>.anim") and its sprite
// into the lowest free texture slot of lo..hi (lo == hi: that slot, when it
// is free). `t` must be zeroed (static storage) or freed: loading over a
// loaded one would leave its slot and sheet behind (debug builds assert;
// anim_texture_free() it first). On any status but ANIM_TEXTURE_OK nothing
// stays loaded: the sheet is empty (its players show frame 0, no events), the
// slot is TEX_SLOT_NONE, drawing it draws nothing, and a log line says why.
// Load code: it reads the cartridge.
AnimTextureStatus anim_texture_load(AnimTexture *t, const char *anim_path, int lo, int hi);

// Frees the image (its slot: the sprite goes back to the heap once the RDP is
// past the frames that use it, D43) and the sheet (its players show frame
// 0). Safe on one never loaded or freed already.
void anim_texture_free(AnimTexture *t);

static inline bool anim_texture_ready(const AnimTexture *t) {
    return t && t->loaded;
}

const char *anim_texture_status_name(AnimTextureStatus status);

#endif

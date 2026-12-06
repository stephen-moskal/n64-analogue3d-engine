#ifndef TEXTURE_SLOT_H
#define TEXTURE_SLOT_H

// The texture slot table's entry: a slot's texture and how it sits in TMEM
// (tmem.h). texture.c owns the table and is the only writer; texture_bind()
// (pinned in the warm block) reads it, so its layout stays as it is. Visible
// to texture.h for its inline queries (texture_slot_loaded(),
// texture_slot_size(), texture_slot_sprite()): a static billboard makes two
// of them per draw, and as functions of their own they lay wherever the
// code linked before them ended. Phase 4 X1's code put them on the I-cache
// lines of fill_records() and mesh_draw(), which the same draw runs next,
// and a static billboard cost 8 us more on the console. Read a slot through
// those queries, never through the table.

#include <libdragon.h>
#include <stdbool.h>
#include <stdint.h>
#include "tmem.h"

typedef struct TexSlot {
    sprite_t    *sprite;
    TmemTexture  tmem;          // key = the slot; a mip chain's bytes are all its levels (Phase 3 S11b)
    uint8_t      fmt;           // tex_format_t
    uint8_t      tlut;          // rdpq_tlut_t to draw it with
    bool         resident;      // planned by the TMEM owner; false: loaded whole at every bind, or a part
                                // or a mip chain bound by their own paths
    uint8_t      levels;        // a mip chain's levels (Phase 3 S11b), 0 for any other texture: in what
                                // was padding, so the fields texture_bind() reads keep their offsets
    uint16_t     pitch;         // TMEM bytes per row
    uint16_t     width, height; // the tile's extent (a 4-bit width rounded up to even)
    uint16_t     load_bytes;    // RDRAM bytes a load reads: texels (every level), then the palette
} TexSlot;
_Static_assert(sizeof(TexSlot) == 24 && __builtin_offsetof(TexSlot, pitch) == 16,
               "TexSlot as texture_bind() (the warm block) reads it");

// The table, TEX_MAX_SLOTS entries (texture.c)
extern TexSlot texture_slots[];

#endif

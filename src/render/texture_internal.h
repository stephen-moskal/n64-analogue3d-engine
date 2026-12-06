#ifndef TEXTURE_INTERNAL_H
#define TEXTURE_INTERNAL_H

// Shared by texture.c, texture_part.c and texture_fx.c only: not an API
// (render/texture.h is).

#include <libdragon.h>
#include "tmem.h"

// A slot's texture and how it sits in TMEM (tmem.h). texture_bind() (pinned
// in the warm block) reads it: its layout stays as it is.
typedef struct {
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

// The RDP commands of a part's bind (Phase 3 S7b), as the TMEM owner planned
// it: the palette and the rectangle's texels at b->addr, or TILE0 pointed at
// them; then the mode bits texture.c tracks (mipmapping off when `mipmap_off`,
// the TLUT mode when `tlut` >= 0). In a file of its own: libdragon's inline
// mode and tile helpers called from a second place in texture.c would make
// GCC outline parts of them out of texture_bind(), which is pinned at a fixed
// I-cache colour (the warm block) and must keep its code.
void texture_part_commands(const TexSlot *ts, int pitch, const TmemBind *b, TmemRect r, bool mipmap_off, int tlut);

// --- Phase 3 S11b: mip chains and material effects (texture_fx.c) ---

// A loaded slot's entry (NULL: out of range or empty), and its levels in TMEM:
// a texture without mipmaps is a chain of one level. False for an empty slot
// or a chain that cannot be planned.
const TexSlot *texture_slot_entry(int slot);
bool texture_slot_chain(int slot, TmemChain *out);
// Whether the TMEM owner places a loaded slot's texture (texels and palette
// where it chooses): a plain texture or a mip chain, not a sheet bound a part
// at a time, nor an RGBA32 texture (placed by the owner since Phase 4 X1, but
// bound by its own path: drawn without effects), nor a sprite loaded whole by
// libdragon (texparms of its own, a detail or SHQ sprite)
static inline bool planned(const TexSlot *ts) { return ts->resident || ts->levels; }

// The mode bits texture.c tracks within mesh_draw's mode run (texture_bind's
// `prev`), handed to the cold binds below, which update them
typedef struct {
    uint8_t *tlut;              // rdpq_tlut_t the mode has
    bool    *mipmap;            // mipmapping may be on
} TexModeTrack;

// A mip chain bound by a material without effects (texture_bind() of its
// slot): planned by the owner like any texture, every level loaded at once;
// drawn from its first level, clamped (mipmapping is the effect
// MATERIAL_FX_MIPMAP)
void texture_chain_bind(int slot, TexModeTrack mode);
// A material with effects (texture_bind() of a drawn material's texture_slot
// that is an effect's handle, material_fx.h): its base and detail textures
// through the owner, its tiles (repeat, scroll, detail scale, mip levels),
// the detail combiner, mipmapping and TLUT. `prev` as texture_bind()'s.
void texture_fx_bind(int handle, int prev, TexModeTrack mode);
// Marks TILE1 .. TILE(tiles - 1) in use in libdragon's autosync, which marks
// only the tile a triangle names (TILE0): the tiles the triangles about to
// be drawn also read (mip levels, a detail texture), so whoever changes them
// next gets its SYNC_TILE
void texture_tiles_in_use(int tiles);

// --- Phase 4 X1: palettes and RGBA32 ---

// The palette a colour-indexed slot's loads read: the one the palette
// operations published for it (texture_palette.h), else the sprite's own
uint16_t *texture_slot_palette(const TexSlot *ts);
// A TLUT load of the slot's palette (its pal_colors entries) at palette
// entry `first_entry`, counted (texture_palette_loads()). Every load path
// of a planned colour-indexed texture goes through it
void texture_upload_palette(const TexSlot *ts, int first_entry);
// What texture_slot_palette() answers from now on (NULL: the sprite's own)
void texture_slot_set_palette(int slot, const uint16_t *palette);
// Called by free_slot() for a loaded slot that is freed or loaded over,
// before its sprite goes: NULL until the palette module is first used
extern void (*texture_slot_freed_hook)(int slot);
// Whether the slot's texture is loaded whole by libdragon's sprite upload at
// every bind (its own texparms, a detail or SHQ sprite): its palette is
// read from the sprite itself
bool texture_slot_unplanned(int slot);
// An RGBA32 texture through the owner (texture_split.c): its texels in both
// halves of TMEM, loaded when not resident, TILE0 pointed at them otherwise;
// mipmapping off, no TLUT
void texture_split_bind(const TexSlot *ts, TexModeTrack mode);

#endif

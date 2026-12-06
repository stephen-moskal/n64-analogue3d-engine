#ifndef TEXTURE_INTERNAL_H
#define TEXTURE_INTERNAL_H

// Shared by the texture module's files only (texture*.c): not an API
// (render/texture.h is).

#include <libdragon.h>
#include "texture.h"
#include "texture_slot.h"
#include "tmem.h"

// A slot's texture and how it sits in TMEM: TexSlot (texture_slot.h)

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

// Defined in texture_hooks.c, not beside the slot table: texture.c's static
// data keeps its size, and what follows it its D-cache colours (texture.c).
// The palette module (texture_palette.c) sets the pointers when it is first
// used, so a game that never animates a palette links none of it:
// - the palettes it published, one per slot (texture_slot_palette() reads
//   them; NULL in the table: the sprite's own), NULL until then
extern const uint16_t *const *texture_published_palettes;
// - called by free_slot() for a loaded slot that is freed or loaded over,
//   before its sprite goes
extern void (*texture_slot_freed_hook)(int slot);
// The TLUT loads since boot (texture_palette_loads()): every load path counts
// its own
extern TexturePaletteLoads texture_palette_load_count;
static inline void texture_count_palette_load(int colors) {
    texture_palette_load_count.loads++;
    texture_palette_load_count.bytes += (uint32_t)colors * sizeof(uint16_t);
}
// Whether the slot's texture is loaded whole by libdragon's sprite upload at
// every bind (its own texparms, a detail or SHQ sprite): its palette is
// read from the sprite itself
bool texture_slot_unplanned(int slot);
// An RGBA32 texture through the owner (texture_split.c): its texels in both
// halves of TMEM, loaded when not resident, TILE0 pointed at them otherwise;
// mipmapping off, no TLUT
void texture_split_bind(const TexSlot *ts, TexModeTrack mode);

#endif

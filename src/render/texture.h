#ifndef TEXTURE_H
#define TEXTURE_H

#include <libdragon.h>
#include <stdbool.h>
#include <stdint.h>

// Texture slots (docs/TEXTURES.md, "Texture slots"): a numbered table of
// loaded sprites that materials and billboards name. Slots are global; which
// slot holds what is the game's plan (the demo's: src/scenes/game_textures.h).
#define TEX_MAX_SLOTS 16
_Static_assert(TEX_MAX_SLOTS <= 32, "texture_slot_pick() keeps the slots in a 32-bit mask");

// texture_load()'s failure value: no slot
#define TEX_SLOT_NONE (-1)

// Texture coordinates are in texels of the texture they were made for. Code
// that builds them from a slot's size (cube_init(), the billboards) uses this
// size for a slot that holds nothing when it is asked
#define TEX_SIZE_DEFAULT 32

// Empties every slot (each sprite goes back to the heap once the RDP is past
// it, like texture_free_slot())
void texture_cleanup(void);

// Bind a slot's texture to TILE0 for the triangles that follow (mesh_draw,
// at each textured face group whose slot differs from the group before).
// TMEM residency (tmem.h, Phase 3 S6): a texture still in TMEM is not loaded
// again, across draws and frames, only TILE0 is pointed at it if needed; a
// colour-indexed one also gets the TLUT render mode. `prev` is the slot this
// draw bound last with no render-mode reset since (rdpq_set_mode_standard()
// clears the TLUT mode), -1 otherwise. A material with effects (Phase 3
// S11b) passes its effect record's handle instead of a slot (mesh.h
// MaterialFx, material_fx.h): its textures, tiles and mode bits are then set
// by the effects' cold bind. A mipmapped sprite (mksprite --mipmap) is
// planned and loaded with all its levels; a material without effects draws
// its first level (mipmapping is the effect MATERIAL_FX_MIPMAP).
void texture_bind(int slot, int prev);

// Dynamic per-slot loading (for scene-based texture management). A slot is
// empty as soon as it is freed or loaded over, but its old sprite goes back
// to the heap only once the RDP has finished the frames recorded before
// (engine_call_after_rdp, D43; a scene switch runs those frees before the
// next scene loads). So neither waits, and both are safe in update, cleanup
// and draw code. In draw code (while a frame records) at most
// ENGINE_AFTER_RDP_PER_FRAME (32) frees per frame, slots and UiLayer
// surfaces together; past that a sprite stays allocated (a leak, counted by
// engine_after_rdp_dropped(); debug builds assert): free many in update code.
// texture_load_slot() frees the slot first. The path must name a sprite in
// the ROM: libdragon's file layer asserts on a missing file (look first with
// stat() for one that may be missing, as mesh_textures.h does: each look is
// one more walk of the ROM's directory). A sprite too big for TMEM asserts.
bool texture_load_slot(int slot, const char *path);
void texture_free_slot(int slot);

// Loads a sprite into the lowest free slot of lo..hi (both included) and
// returns that slot, for code that does not plan slot numbers itself (a mesh's
// textures, mesh_textures.h). TEX_SLOT_NONE when every slot of the range
// holds a texture or the range is not within 0..TEX_MAX_SLOTS-1 (debug builds
// log the range and TEX_MAX_SLOTS, once per boot), or when the path is NULL
// or the sprite does not load (logged); the path follows texture_load_slot()'s
// rule (a missing file asserts in libdragon). A slot counts as free from the moment
// texture_free_slot() empties it, while its old sprite may still wait for
// the RDP (D43): loading into it at once is safe. Free the slot with
// texture_free_slot() as any other.
int  texture_load(const char *path, int lo, int hi);

// The slots that hold a texture now: bit i for slot i
uint32_t texture_slots_taken(void);

// A slot number within the table (0..TEX_MAX_SLOTS-1); says nothing of
// whether it holds a texture (texture_slot_loaded())
static inline bool texture_slot_valid(int slot) {
    return slot >= 0 && slot < TEX_MAX_SLOTS;
}

#if defined(N64)
// The queries below read the slot table inline (texture_slot.h says why)
#include "texture_slot.h"

// Whether a slot holds a texture
static inline bool texture_slot_loaded(int slot) {
    return texture_slot_valid(slot) && texture_slots[slot].sprite != NULL;
}

// The sprite a slot holds, NULL for an empty slot or one out of range; the
// slot owns it (texture_free_slot())
static inline sprite_t *texture_slot_sprite(int slot) {
    return texture_slot_valid(slot) ? texture_slots[slot].sprite : NULL;
}

// The size in texels of the sprite a slot holds (the size its texture
// coordinates span); false, and 0 x 0, for an empty slot or one out of range
static inline bool texture_slot_size(int slot, int *w, int *h) {
    const sprite_t *s = texture_slot_sprite(slot);
    if (w) *w = s ? s->width : 0;
    if (h) *h = s ? s->height : 0;
    return s != NULL;
}
#else
// Host unit tests: the shim has no sprite type
bool texture_slot_loaded(int slot);
bool texture_slot_size(int slot, int *w, int *h);
#endif

// The slot texture_load() would take: the lowest of lo..hi whose bit in
// `taken` is clear; TEX_SLOT_NONE when there is none or the range is not
// within 0..TEX_MAX_SLOTS-1. Pure (host-tested).
static inline int texture_slot_pick(uint32_t taken, int lo, int hi) {
    if (lo < 0 || hi >= TEX_MAX_SLOTS || lo > hi) return TEX_SLOT_NONE;
    for (int s = lo; s <= hi; s++)
        if (!(taken & (1u << s))) return s;
    return TEX_SLOT_NONE;
}

// A slot's texel format (libdragon's tex_format_t); FMT_NONE for an empty slot
int  texture_slot_format(int slot);

// --- Sprite sheets (Phase 3 S7b, docs/TEXTURES.md "Sheets and frames") ---
// A sheet's image may be larger than TMEM (the 128x64 CI4 sheets: 4 KB of
// texels, where CI4 may use 2). texture_load_sheet() loads such a sprite
// (texture_load_slot() asserts on it) into the lowest free slot of lo..hi,
// as texture_load() does. A sheet that fits TMEM whole is an ordinary slot:
// bound whole, its frames chosen by texture coordinates, one load for every
// frame. One that does not is bound one part at a time: before each draw that
// binds it (a billboard's mesh_draw), texture_select_part() names the
// rectangle; the TMEM owner keys the part by the slot and the rectangle, so
// draws of the same frame share one load and a stale frame never shows. Such
// a sprite must be one the owner can plan (no mipmaps, no texparms of its
// own, not RGBA32): else TEX_SLOT_NONE and a log line. Most code uses
// render/anim_texture.h, which loads a sheet with its sprite and checks one
// against the other.
int  texture_load_sheet(const char *path, int lo, int hi);
// The slot holds a sheet larger than TMEM: bound a part at a time
bool texture_slot_parts(int slot);
// The part of a texture_slot_parts() slot the next binds load: texels
// [s0, s1) x [t0, t1), within the sprite (a 4-bit sprite's from an even s0).
// Draw it with texture coordinates in the sprite's own texels, s0..s1 x
// t0..t1. Ignored for a slot bound whole. Cold code, a few stores.
void texture_select_part(int slot, int s0, int t0, int s1, int t1);

// Slot frees since boot (debug builds; zeros in release): sprites freed,
// how many of those while frames that may have used them were still queued
// (the D43 case), how many reached the heap (done) and how many of those
// before the frames queued at their free had run (early: must stay 0), and
// how many were not tracked (the check's list was full). Each freed sprite's
// texels are overwritten with magenta just before it goes back to the heap.
typedef struct {
    uint32_t requests, queued, done, early, unchecked;
} TextureFreeStats;

void texture_free_stats(TextureFreeStats *out);

// What a loaded slot holds and how it is bound (Phase 4 X1, for tools, HUDs
// and benchmark rows; the format's own description is texture_format.h's
// texture_format_info(fmt))
typedef enum {
    TEX_BIND_NONE,              // an empty slot
    TEX_BIND_OWNER,             // placed by the TMEM owner, resident across draws while nothing evicts it
    TEX_BIND_CHAIN,             // the same, a mip chain (all levels in one entry)
    TEX_BIND_SPLIT,             // the same, RGBA32 (both halves of TMEM)
    TEX_BIND_PARTS,             // a sheet larger than TMEM: a part at a time
    TEX_BIND_WHOLE,             // loaded whole by libdragon at every bind (its own texparms, detail, SHQ)
} TexBindKind;
typedef struct {
    int      fmt;               // tex_format_t; FMT_NONE for an empty slot
    uint16_t width, height;     // texels
    uint16_t pal_colors;        // palette entries its texels use (0: not colour-indexed)
    uint16_t tmem_bytes;        // TMEM it takes when resident: texels (every level; both halves for
                                // RGBA32) and palette blocks
    uint8_t  levels;            // mip levels (1: none)
    uint8_t  bind;              // TexBindKind
} TextureSlotInfo;
bool texture_slot_info(int slot, TextureSlotInfo *out);   // false (bind NONE) for an empty slot

// The engine's per-frame hook for texture work: scene_update() calls it once
// per frame, after on_update, when it is set. The palette operations set it
// at their first use (texture_palette.h: the frame's palettes are written
// there), so a game that never animates a palette calls and links nothing
extern void (*texture_frame_hook)(void);

// Palette (TLUT) loads since boot (Phase 4 X1), by every bind path: how many
// and the RDRAM bytes they read (2 per colour). Each one is also part of a
// texture's load (EngineStats.tex_uploads); a consumer takes the difference
// between two frames for a per-frame count (the overlay's Stats page, Bench
// = Formats)
typedef struct {
    uint32_t loads, bytes;
} TexturePaletteLoads;
void texture_palette_loads(TexturePaletteLoads *out);
// The palette loads since this function's previous call: for one consumer
// that calls it once per frame (the overlay, whatever page shows), for
// whom it is the frame before's
uint32_t texture_palette_loads_frame(void);

// Material effects (Phase 3 S11b, docs/RENDERING.md "Material effects"):
// binds of a material with effects since boot, how many of them found their
// tiles still set (the same material again, nothing bound since), and how
// often one switched the detail texture's combiner on or off (Bench =
// Material's rows)
typedef struct {
    uint32_t binds, tiles_kept, combiner_changes;
} TextureFxStats;
void texture_fx_stats(TextureFxStats *out);

// Draw order by texture for a table-driven scene (tmem_order(), which says
// what it saves when), in update or setup code: reorders `n` entries of
// `stride` bytes (at most 128), each holding a `const Mesh *` at
// `mesh_offset`. A mesh's key is the slot of its first group with triangles
// and a textured material; a mesh with several textures is ordered by that
// one; an entry with no textured mesh counts as untextured. The loop that
// draws the table then draws it in its new order. The engine's instance
// tables have this built in (instance_order_by_texture(), render/instance.h).
void texture_order_table(void *table, int n, int stride, int mesh_offset);

#endif

#ifndef TEXTURE_PALETTE_H
#define TEXTURE_PALETTE_H

/*
 * Palette operations on textures (Phase 4 X1, docs/TEXTURES.md "Palette
 * operations"): swap, cycle, tint and write the colours of a CI4 or CI8
 * texture while the game runs. The operations are PaletteAnim's
 * (render/palette.h, pure); this is where the result is shown.
 *
 * A texture slot (the CPU path: meshes, billboards, particles, sheets):
 *
 *   static PaletteAnim *water;
 *   water = texture_palette(TEX_WATER);                     // in on_init: keep the pointer
 *   if (water) palette_anim_cycle(water, 1, 6, PALETTE_RATE(8));   // entries 1-6, 8 a second
 *
 * and nothing more: the engine writes every animated slot's palette once a
 * frame, after on_update (scene_update(), through texture_frame_hook, which
 * the first texture_palette() sets: a game that animates no palette links
 * none of this). A game with a frame loop of its own, outside scene_update(),
 * calls texture_palette_update() once per frame in its update.
 *
 * When a change shows. The update writes each changed palette into a buffer
 * of the slot's own ring (TEXTURE_PALETTE_RING buffers) and points the
 * slot's loads at it; the TMEM owner forgets the slot's copy, so the next
 * bind loads texels and palette again, once (the owner keeps texels and
 * palette as one entry, and the bind that would load the palette alone is
 * pinned code). The RDP reads a palette from RDRAM when it runs the load, a
 * frame or two after it was recorded (the frame queue): frames recorded
 * before the update keep the buffer they were recorded with, which is not
 * written again until ENGINE_FB_COUNT more frames have started (each frame in
 * flight holds a framebuffer, the reason the sky's tinted palette uses the
 * same ring). The frames are counted by the updates themselves
 * (palette_frame_observe(), palette.h): every update observes the frame, the
 * engine's once a frame, so the count holds with the frame queue off too. So
 * a change made in update code shows in the very next frame, whole, never in
 * a frame already queued; two changes within one frame write the same buffer
 * (a frame shows one state of a palette), and two updates in one frame (the
 * engine's and a game's) are one.
 *
 * A sprite drawn by something else (Tiny3D's model materials, which upload
 * the sprite's own palette from RAM, rdpq_sprite_blit()):
 *
 *   PaletteAnim *pal = sprite_palette_create(sprite);
 *   palette_anim_tint(pal, PALETTE_COLOR(RGBA32(255, 0, 0, 255)), 128);
 *   sprite_palette_update(pal);                             // every frame
 *   sprite_palette_free(pal);                               // the sprite's colours back
 *
 * writes the sprite's palette in place. The renderer's commands read it when
 * the RDP runs them, so a change can show up to two frames early (in frames
 * already queued), and a palette load that runs while the CPU writes the
 * palette back can mix old and new entries for one frame. A rotation that
 * moves by one entry hides that; a swap may flicker for a frame. Slots whose
 * sprite libdragon loads whole at every bind (texparms of its own, a detail
 * or SHQ sprite: TEX_BIND_WHOLE) are written in place the same way.
 *
 * Cost (measured on the console, Bench = Formats; docs/TEXTURES.md): a due check per
 * animated slot per update; a computed palette costs a copy of its entries,
 * the rotations and the tint per entry, and a cache write-back; a slot
 * changed in a frame loads its texels again only if they were still in TMEM
 * (in today's scenes the HUD's text empties TMEM every frame, so never).
 * Heap: (TEXTURE_PALETTE_RING + 1) x entries x 2 bytes per slot, plus the
 * state (CI4: 296 bytes in a debug build, CI8 of 256 colours: 2.6 KB); sprite_palette_create()
 * 3 x entries x 2 bytes.
 */

#include <libdragon.h>
#include "palette.h"
#include "../engine/engine_config.h"

// Palette buffers per animated slot: one per frame in flight and the one
// recording (the sky's tinted palette uses the same ring, skybox.c)
#define TEXTURE_PALETTE_RING (ENGINE_FB_COUNT + 1)

// The animation of a slot's palette, made at the first call (heap: above)
// and freed when the slot is freed or loaded over; NULL for an empty slot,
// one that is not colour-indexed, or when the heap is full (logged once per
// slot, and not tried again until the slot holds another texture). Keep the
// pointer from on_init. The palette's entries are those the texels use: 0 up
// to the highest index any texel holds (a cycle's range must lie within them).
PaletteAnim *texture_palette(int slot);
// Every animated slot's palette at the effect clock's time (material_fx.h).
// The engine calls it once per frame after on_update (scene_update()); a
// game with a loop of its own calls it once per frame in its update. A
// second call in the same frame writes only what changed since, into the
// same buffers. Costs a due check per animated slot when nothing changed.
void texture_palette_update(void);
// The slot's own colours again, its animation gone (also when the slot is
// freed or loaded over); the buffers go back once the RDP is past them
void texture_palette_release(int slot);

// A sprite's own palette animated in place (above). NULL for a sprite without
// a palette or when the heap is full. Update every frame like the slots';
// free restores the sprite's colours and must come before the sprite's own
// free.
PaletteAnim *sprite_palette_create(sprite_t *sprite);
void sprite_palette_update(PaletteAnim *anim);
void sprite_palette_free(PaletteAnim *anim);

// Since boot: palettes computed and written (ring buffers and in place), of
// those written into the buffer a frame already had (two changes in one
// frame) and in place, buffers reused fewer than ENGINE_FB_COUNT frames
// after they were last shown or before the RSP had run the frames recorded
// with them (debug builds; must stay 0), and now: the animated slots and the
// heap they hold
typedef struct {
    uint32_t written, rewrites, in_place, early;
    uint16_t slots;
    uint32_t heap_bytes;
} TexturePaletteStats;
void texture_palette_stats(TexturePaletteStats *out);

#endif

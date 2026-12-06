#ifndef PALETTE_H
#define PALETTE_H

/*
 * Palette operations, the pure half (Phase 4 X1, docs/TEXTURES.md "Palette
 * operations"): the arithmetic on RGBA5551 palettes (the colours of CI4 and
 * CI8 textures) and PaletteAnim, the state a palette is animated by. No
 * rendering calls: host-tested in tests/host/test_palette.c. The engine side
 * that shows the result is render/texture_palette.h (a texture slot's
 * palette, or a sprite's own for Tiny3D and libdragon's sprite drawing).
 *
 * A PaletteAnim holds:
 *   - the source: the texture's own colours (read only);
 *   - the base: the colours the effects start from. A swap replaces entries
 *     of it (variants, team colours, day and night), a set writes one;
 *   - up to PALETTE_MAX_CYCLES cycles: a range of entries rotated at a rate
 *     (water, fire, lights);
 *   - a tint: every entry moved a part of the way toward one colour (a
 *     damage flash, dusk, a fade to black).
 * What is drawn is tint(cycles(base)), computed for a time of the engine's
 * effect clock (material_fx.h: fixed point, advanced by scene_update(), the
 * clock the texture scrolls run on), so a cycle shows the same colours at the
 * same moment at 60 FPS, at 30 FPS and over uneven frames.
 */

#include <stdbool.h>
#include <stdint.h>

#ifndef PALETTE_MAX_CYCLES
#define PALETTE_MAX_CYCLES 4            // cycles per palette (8 bytes each in PaletteAnim)
#endif
#define PALETTE_MAX_COLORS 256          // a CI8 palette

// A colour as a palette entry: RGBA5551, as libdragon's color_to_packed16()
// packs a color_t (5 bits per channel, the top ones; alpha 1 from 128 up).
// The macro is a constant expression for constant arguments (palette tables)
#define PALETTE_RGBA16(r, g, b, a) \
    ((uint16_t)(((((r) & 255) >> 3) << 11) | ((((g) & 255) >> 3) << 6) | ((((b) & 255) >> 3) << 1) | (((a) & 255) >> 7)))
static inline uint16_t palette_rgba16(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    return PALETTE_RGBA16(r, g, b, a);
}
#define PALETTE_COLOR(c) palette_rgba16((c).r, (c).g, (c).b, (c).a)

// Cycle rates: entries per second in steps of 1/16, like MATERIAL_FX_RATE()
// (rounded to the nearest, halves away from zero, clamped to
// +-PALETTE_RATE_MAX). Positive: each colour moves to the next higher entry
// of the range (the last wraps to the first); negative: the other way.
#define PALETTE_RATE_ONE   16
#define PALETTE_RATE_MAX   32767        // 2047.9 entries per second
#define PALETTE_RATE(entries_per_second) ((int16_t)( \
    (entries_per_second) * PALETTE_RATE_ONE >= PALETTE_RATE_MAX ? PALETTE_RATE_MAX : \
    (entries_per_second) * PALETTE_RATE_ONE <= -PALETTE_RATE_MAX ? -PALETTE_RATE_MAX : \
    (entries_per_second) >= 0 ? (int)((entries_per_second) * PALETTE_RATE_ONE + 0.5) \
                              : -(int)(0.5 - (entries_per_second) * PALETTE_RATE_ONE)))

// Tint amounts: 0 none .. PALETTE_TINT_FULL the tint colour itself
#define PALETTE_TINT_FULL  255

// --- The arithmetic ---

// How far a range of `count` entries has rotated at clock time `time`
// (material_fx.h units: 2^32 a second) at `rate`: 0 .. count - 1. Exact at
// any time: rate x time is kept in 64-bit integers, never a float.
int palette_cycle_offset(int16_t rate, uint64_t time, int count);
// dst[first + (i + offset) % count] = src[first + i] for the range; the rest
// of dst is not touched. dst and src may be the same array only when offset is 0.
void palette_rotate(uint16_t *dst, const uint16_t *src, int first, int count, int offset);
// c moved amount / 255 of the way toward `toward`, per 5-bit channel, rounded
// to the nearest; c's alpha bit kept (a transparent entry stays transparent)
uint16_t palette_tint_color(uint16_t c, uint16_t toward, int amount);

// --- The state ---

typedef struct {
    uint16_t first;             // the range's first entry
    uint16_t count;             // entries in the range; 0: the cycle is unused
    int16_t  rate;              // PALETTE_RATE() units; 0: stands still
    int16_t  shown;             // the offset the output was last computed with
} PaletteCycle;

typedef struct {
    const uint16_t *source;     // the texture's own colours (`colors` entries), never written
    uint16_t *base;             // `colors` entries: the colours the effects start from
    uint16_t  colors;           // entries (1..PALETTE_MAX_COLORS)
    uint16_t  tint;             // RGBA5551
    uint8_t   tint_amount;      // 0..PALETTE_TINT_FULL
    bool      computed_once;    // an output was computed (palette_anim_due() compares with it)
    uint32_t  changes;          // raised by every operation that changes the output
    uint32_t  computed;         // `changes` when the output was last computed
    PaletteCycle cycle[PALETTE_MAX_CYCLES];
} PaletteAnim;

// The state over a texture's colours: base (caller's memory, `colors`
// entries) starts as a copy of source; no cycle, no tint
void palette_anim_init(PaletteAnim *a, const uint16_t *source, uint16_t *base, int colors);

// The operations. Each takes effect at the next computed output (with a
// texture slot: the next frame recorded after texture_palette_update()).
// Swap: entries 0..count-1 of the base become colors[0..count-1] (count is
// clamped to the palette's entries); colors NULL: the source's colours, the
// whole base. Set: one entry of the base. False for an index outside the palette.
bool palette_anim_swap(PaletteAnim *a, const uint16_t *colors, int count);
bool palette_anim_set(PaletteAnim *a, int index, uint16_t rgba16);
// Cycle entries first..first+count-1 at `rate`. A cycle whose range starts at
// `first` is replaced (rate 0 stops it, count 0 removes it); ranges may not
// overlap. False (nothing changed) for a range outside the palette, under
// two entries, overlapping another cycle, or when all PALETTE_MAX_CYCLES
// are in use.
bool palette_anim_cycle(PaletteAnim *a, int first, int count, int16_t rate);
// Every entry amount / 255 of the way toward `toward` (0: no tint)
void palette_anim_tint(PaletteAnim *a, uint16_t toward, int amount);
// The source's colours, no cycle, no tint
void palette_anim_reset(PaletteAnim *a);

// Whether the output at `time` differs from the one last computed: an
// operation since, or a cycle that moved on. Cheap: the cycles' offsets.
bool palette_anim_due(const PaletteAnim *a, uint64_t time);
// The output at `time` into out[0..colors-1] (not the base, not the
// source), recorded as the last computed
void palette_anim_compute(PaletteAnim *a, uint64_t time, uint16_t *out);

// --- Frames and the ring of buffers a shown palette is written into ---
// (texture_palette.c; pure here so that the decision is host-tested)
//
// A palette written for frame F is read by the RDP frames later, so it must
// not be written again while a frame that loaded it may be in flight. The
// frames are counted by observing each update: an epoch is one frame.
// Two values tell a frame from the one before: the frames handed to the RSP
// (the frame queue's count, which does not move with the queue off) and the
// frame's framebuffer (which comes back every ENGINE_FB_COUNT frames). Either
// changing is a new frame. The engine's own update, once per frame from
// scene_update() (`engine_tick`), is a new frame also when both values
// repeat, as they do with the queue off ENGINE_FB_COUNT frames later: only a
// call of the game's made after a call of its own in the same frame is not.
typedef struct {
    uint32_t  epoch;            // frames observed (0: none yet)
    uint32_t  frames;           // the last observation's frames handed to the RSP
    uintptr_t fb;               // and its framebuffer
    bool      by_engine;        // the last observation was an engine tick
} PaletteFrameClock;

// The epoch the caller is in, after observing (frames, fb); engine_tick:
// the engine's once-a-frame call. Calling it twice in one frame, in any
// order of the engine's call and the game's, observes one frame.
uint32_t palette_frame_observe(PaletteFrameClock *c, uint32_t frames, uintptr_t fb, bool engine_tick);

#define PALETTE_RING_MAX 8      // buffers a ring may have
typedef struct {
    int8_t   shown;             // the buffer the loads read; -1: none written yet
    uint32_t written;           // the epoch it was last written in
    uint32_t retired[PALETTE_RING_MAX];   // the epoch each buffer stopped being shown in (0: never shown)
} PaletteRing;

void palette_ring_init(PaletteRing *r);
// The buffer a palette written in `epoch` goes into, of `depth` (2 ..
// PALETTE_RING_MAX): the shown one again within the epoch it was written in
// (a frame shows one state of a palette), else the next one, which becomes
// the shown one. *age: epochs since the returned buffer stopped being shown
// (UINT32_MAX for one never shown, 0 for the shown one rewritten); a buffer
// comes back after depth - 1 epochs at the least, which must cover the frames
// in flight (texture_palette.h: ENGINE_FB_COUNT + 1 buffers).
int palette_ring_write(PaletteRing *r, int depth, uint32_t epoch, uint32_t *age);

#endif

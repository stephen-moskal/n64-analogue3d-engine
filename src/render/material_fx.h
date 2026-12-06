#ifndef MATERIAL_FX_H
#define MATERIAL_FX_H

/*
 * Material effects, the pure half (Phase 3 S11b, docs/RENDERING.md "Material
 * effects"): the clock the scrolls run on, the scroll arithmetic, the tile
 * descriptors an effect draws with, and the handle a drawn material carries
 * to its record. No rendering calls: host-tested in tests/host/test_material_fx.c.
 * The records are MaterialFx (mesh.h), added with mesh_add_material_fx(); the
 * RDP half is texture_fx.c, reached through texture_bind().
 *
 * The clock. One engine-wide time for every effect, in fixed point
 * (MATERIAL_FX_TIME_ONE units per second), so a scroll is the same at 60 FPS,
 * at 30 FPS and over uneven frames: scene_update() advances it by the frame's
 * dt (the same dt every other motion of the scene gets, capped by the engine
 * after a hitch), scene_init() sets it back to 0 and running, so a scene and
 * its soft reset start their water from the authored position. A Start menu
 * that leaves the scene updating leaves the water flowing (the demo's do); a
 * game whose pause stops its world calls material_fx_time_pause(true) and
 * false again on resume.
 *
 * A scroll's position is rate x time, kept modulo the texture's size in exact
 * integer arithmetic (rates and sizes are powers-of-two friendly fixed
 * point), so it wraps at the texture's period with no jump and never loses
 * precision however long the clock runs. The RDP takes it in quarter texels
 * (SET_TILE_SIZE's 10.2 fixed point): a slow scroll moves in quarter-texel
 * steps.
 */

#include <stdint.h>
#include <stdbool.h>
#include "mesh.h"

// --- The clock ---
#define MATERIAL_FX_TIME_SHIFT 32
#define MATERIAL_FX_TIME_ONE   (1ull << MATERIAL_FX_TIME_SHIFT)     // clock units per second

uint64_t material_fx_time(void);
// Advances the clock by dt seconds unless it is paused. dt <= 0, NaN or 1024 s
// and more advance nothing (judged by its bits: no FPU conversion of an
// unchecked float, as anim_sprite.h does). scene_update() calls it.
void material_fx_time_advance(float dt);
// Back to 0, running. scene_init() calls it.
void material_fx_time_reset(void);
// Holds the clock while paused (every scroll stands still)
void material_fx_time_pause(bool paused);
bool material_fx_time_paused(void);
// Sets the clock (a game that saves and restores a scene's state; the tests)
void material_fx_time_set(uint64_t t);

// dt in clock units, from its bits: what (uint64_t)(dt * 2^32) gives for
// 0 < dt < 1024 s, 0 for everything else (zero, negative, NaN, infinite)
uint64_t material_fx_time_units(float dt);

// --- Scrolls and tiles ---

// log2 of n when n is a power of two (1, 2, 4 ...), else -1
int material_fx_log2(int n);

// Where a texture of `size` texels (a power of two) scrolled at `rate`
// (MATERIAL_FX_RATE units) is at clock time `time`: the tile origin in
// quarter texels, 0 .. 4 * size - 1. 0 for a size that is not a power of two.
uint32_t material_fx_phase(int16_t rate, uint64_t time, int size);

// A tile descriptor as an effect draws with it: rdpq_tileparms_t's masks and
// shifts, rdpq_set_tile_size_fx()'s rectangle (10.2 fixed point)
typedef struct {
    uint8_t  mask_s, mask_t;        // log2 of the repeat; 0: clamped (a side that is not a power of two)
    int8_t   shift_s, shift_t;      // texture coordinates divided by 2^shift (negative: multiplied)
    uint16_t s0, t0, s1, t1;        // s1, t1 exclusive
} MaterialFxTile;

// The tile of a w x h texture (texels) repeated across the surface, its
// coordinates shifted by `shift`, its origin at (phase_s, phase_t) quarter
// texels of this texture (material_fx_phase(); 0 for a side that does not
// repeat)
void material_fx_tile(MaterialFxTile *out, int w, int h, int shift, uint32_t phase_s, uint32_t phase_t);

// The tile of mip level k of a w x h base scrolled to (phase_s, phase_t)
// quarter texels of level 0: the level's own size (w >> k, h >> k), shift k,
// the origin divided down to the level
void material_fx_level_tile(MaterialFxTile *out, int w, int h, int k, uint32_t phase_s, uint32_t phase_t);

// --- Flipbooks (Phase 4 X1) ---
// The frame a flipbook of `frames` frames shows at clock time `time`, at
// `fps` frames a second: 0 .. frames - 1, looping. Exact at any time (integer
// arithmetic), so 60 FPS, 30 FPS and uneven frames show the same frame.
int material_fx_flip_frame(int fps, int frames, uint64_t time);

// Where a frame of a flipbook lies: its size in texels and its first byte
// from the texture's TMEM address (TILE0 is pointed there, the texture's
// own row pitch kept)
typedef struct {
    uint16_t w, h;
    uint16_t offset;
} MaterialFxFlip;

// Frame `frame` of the grid MATERIAL_FX_GRID(cols, rows) over a w x h
// texture of `bits` per texel (4, 8, 16) whose rows are `pitch` bytes apart
// in TMEM: MATERIAL_FX_FLIP_OK, or why it cannot be shown (*out zeroed)
typedef enum {
    MATERIAL_FX_FLIP_OK,
    MATERIAL_FX_FLIP_DIVIDE,    // the grid does not divide the texture into whole frames
    MATERIAL_FX_FLIP_WORD,      // a frame's first texel would not start a TMEM word (8 bytes: the tile
                                // address's unit): with several columns, a frame's width in bytes is not a
                                // multiple of 8
    MATERIAL_FX_FLIP_ODD_ROWS,  // a frame's height is odd and the grid has rows below the first (TMEM
                                // stores odd rows interleaved: a tile must start on an even row)
    MATERIAL_FX_FLIP_DEPTH,     // not a 4-, 8- or 16-bit texture
} MaterialFxFlipStatus;
MaterialFxFlipStatus material_fx_flip_at(MaterialFxFlip *out, uint8_t grid, int w, int h, int bits, int pitch,
                                         int frame);

// --- Records changing ---
// A count the builder raises whenever it writes a record into a geometry
// block (mesh_finalize(), mesh_set_material_fx()): the effects' bind keeps
// the tiles it set for one record while nothing changed (texture_fx.c), and a
// record rewritten in place, or a new one at a freed one's address, must not
// pass for the old
uint32_t material_fx_generation(void);
void     material_fx_records_changed(void);

// --- The handle a drawn material carries (Material.texture_slot) ---
// On the console the record's physical address: records live in RDRAM above
// libdragon's first 1 KB, so every handle is at least MATERIAL_FX_HANDLE_MIN
// and never a texture slot. The host tests keep a table instead.
#define MATERIAL_FX_HANDLE_MIN 0x400
#if defined(N64)
_Static_assert(sizeof(void *) == 4, "a record's address fits Material.texture_slot");
static inline int material_fx_handle(const MaterialFx *fx) {
    return (int)((uint32_t)(uintptr_t)fx & 0x1FFFFFFFu);
}
static inline const MaterialFx *material_fx_record(int handle) {
    return (const MaterialFx *)(uintptr_t)(0x80000000u | (uint32_t)handle);
}
#else
int material_fx_handle(const MaterialFx *fx);
const MaterialFx *material_fx_record(int handle);
#endif
static inline bool material_fx_is_handle(int slot) { return slot >= MATERIAL_FX_HANDLE_MIN; }

#endif

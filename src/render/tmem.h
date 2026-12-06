#ifndef TMEM_H
#define TMEM_H

/*
 * The TMEM owner (Phase 3 S6, docs/TEXTURES.md "TMEM residency").
 *
 * What the RDP's 4 KB of texture memory will hold, in command order: which
 * textures are resident and where, and which of them the drawing tile (TILE0)
 * describes. texture_bind() (texture.c) asks it at every texture switch of
 * mesh_draw(), so a texture already in TMEM costs no load, also across draws
 * and frames. This half is the planning and is pure (no libdragon, host-tested
 * in tests/host/test_tmem.c): it decides, texture.c issues the RDP commands.
 *
 * TMEM is planned in 128-byte blocks, the size of one 16-colour palette (the
 * RDP stores each palette entry four times: 8 bytes). The texels of a
 * colour-indexed texture must lie in the lower half (blocks 0-15: the RDP
 * reads palettes from the upper half), its palette in the upper half
 * (palette p at 0x800 + 128 * p, p = 0..15); other formats go anywhere.
 * A 32x32 RGBA16 texture takes 16 blocks, so two fit; a 32x32 CI4 texture
 * takes 4 blocks of texels and one palette block, so four fit (with up to
 * twelve palettes to spare); one RGBA16 texture at 0x600 and three CI4 ones
 * fit together.
 *
 * Placement: texels first-fit from the bottom (aligned to 512 bytes when
 * they take 512 or more), palettes from the top. When nothing is free, the
 * placement that evicts the least recently used textures wins (LRU over
 * binds; then the one that evicts fewer textures, then fewer blocks), so a
 * texture the draw in progress has bound is evicted only when every resident
 * texture has been bound by it. A sequence of more textures than fit,
 * repeated (16 boxes cycling through 4 RGBA16 textures), then misses every
 * time: order such draws by texture (tmem_order()).
 *
 * Every other TMEM client overwrites what it finds: it calls tmem_invalidate()
 * (text, UI layer blits, the sky band). A recorded rspq block that binds
 * textures must not be replayed: the plan is made when the commands are
 * written.
 *
 * Parts (Phase 3 S7b): a texture too large for TMEM (a sprite sheet) is
 * loaded one rectangle at a time, each its own entry keyed by the texture's
 * key with TMEM_KEY_PART set and the rectangle (tmem_bind_part()). Two binds
 * of the same rectangle share one load; another rectangle of the same
 * texture is another entry, so a stale frame can never be taken for the one
 * asked. Parts are placed and evicted like whole textures (a CI4 part loads
 * its palette with it: 32x32 CI4 frames, four at once).
 *
 * Mip chains (Phase 3 S11b): a texture with mipmaps is one entry whose bytes
 * are all its levels, one after another from the entry's address, each level's
 * rows padded as the loader pads them (tmem_chain_layout()). A chain is loaded
 * and evicted whole, so a bind of it costs one entry like any texture.
 *
 * Pairs (Phase 3 S11b): a detail texture is drawn over its base in the same
 * triangles, so both must be resident at once. tmem_bind_pair() binds the
 * base, then the detail without evicting the base; when the base sits where
 * the detail cannot go beside it, both are placed again from an empty TMEM
 * (two loads, rare: only after a fragmenting sequence of other textures).
 */

#include <stdint.h>
#include <stdbool.h>

#define TMEM_BYTES        4096
#define TMEM_BLOCK        128                       // bytes per planning block: one CI4 palette
#define TMEM_BLOCKS       (TMEM_BYTES / TMEM_BLOCK)
#define TMEM_PAL_BLOCK0   (TMEM_BLOCKS / 2)         // palette 0 at 0x800: the upper half
#define TMEM_MAX_ENTRIES  16
#define TMEM_KEY_NONE     (-1)
#define TMEM_KEY_PART     0x4000                    // set in a part's key (keys below it are whole textures)
// Tmem.tile after a material effect set the tiles itself (Phase 3 S11b,
// texture_fx.c): no texture's descriptor; any bind, load, drop or other
// client replaces it, which tells the effect its tiles are gone
#define TMEM_KEY_EFFECT   0x7FFF

// A part of a texture: texels [s0, s1) x [t0, t1) of its image (Phase 3 S7b)
typedef struct {
    uint16_t s0, t0, s1, t1;
} TmemRect;

// What TMEM holds. Struct of arrays: a bind scans the keys (two D-cache
// lines) and touches the rest only for the entry it finds.
typedef struct {
    int16_t  key[TMEM_MAX_ENTRIES];        // texture key (texture.c: the slot), TMEM_KEY_NONE: unused
    uint8_t  first[TMEM_MAX_ENTRIES];      // first texel block
    uint8_t  count[TMEM_MAX_ENTRIES];      // texel blocks
    uint8_t  pal_first[TMEM_MAX_ENTRIES];  // first palette block (TMEM_PAL_BLOCK0..), when pal_count
    uint8_t  pal_count[TMEM_MAX_ENTRIES];  // palette blocks, 0: not colour-indexed
    uint32_t stamp[TMEM_MAX_ENTRIES];      // the bind that used it last
    uint32_t clock;                        // binds so far
    int16_t  tile;                         // key TILE0 describes, TMEM_KEY_NONE: unknown
    // Parts (Phase 3 S7b), after the fields above so that tmem_bind() reads
    // the struct as before
    int8_t   tile_part;                    // the entry TILE0 describes while `tile` is a part's key
    TmemRect part[TMEM_MAX_ENTRIES];       // the rectangle a part's entry holds
    // Pairs (Phase 3 S11b), after the fields above for the same reason: the
    // entries a placement may not evict (bit e: entry e). 0 outside
    // tmem_bind_pair(), so every other bind places as before
    uint16_t keep;
} Tmem;
_Static_assert(TMEM_MAX_ENTRIES <= 16, "Tmem.keep holds one bit per entry");

// A texture as TMEM sees it
typedef struct {
    int16_t  key;
    uint16_t bytes;           // texel bytes in TMEM (TMEM pitch x rows); a split texture's in each half
    uint16_t pal_colors;      // palette entries loaded with it; 0: not colour-indexed
    bool     pal_fixed;       // CI8: its palette starts at entry 0 (palette number 0)
    // RGBA32 (X1): the RDP keeps red and green in the lower half and blue and
    // alpha at the same place in the upper half, 0x800 above. Its texels are
    // planned in the lower half and the same blocks of the upper half are
    // recorded as the entry's palette blocks (pal_first = first + 16), so
    // eviction and tmem_drop_range() see both; it has no palette.
    // In what was padding: the struct keeps its size (TexSlot embeds it)
    bool     split;
} TmemTexture;
_Static_assert(sizeof(TmemTexture) == 8, "TmemTexture lies in TexSlot, which texture_bind() (the warm block) reads");

// What a bind must do
typedef struct {
    bool     load;            // not resident: load the texels at addr (and the palette), which sets TILE0
    bool     set_tile;        // resident, but TILE0 describes something else: point it at addr
    uint16_t addr;            // TMEM address of the texels
    int8_t   palette;         // palette number (tile palette; TLUT entry palette * 16), -1: none
    uint8_t  evicted;         // textures evicted to make room
} TmemBind;

void tmem_reset(Tmem *t);                               // empty, TILE0 unknown

// Whether the texture can be resident at all (fits its half, palettes fit)
bool tmem_fits(const TmemTexture *tex);

// Plan the bind of a texture that tmem_fits() and record its effect: after
// it the texture is resident and TILE0 describes it
TmemBind tmem_bind(Tmem *t, const TmemTexture *tex);

// The same for one rectangle of a texture (Phase 3 S7b): `tex` describes the
// part as loaded on its own (key: the texture's, below TMEM_KEY_PART; bytes:
// the rectangle's TMEM pitch x rows; its palette) and must tmem_fits(). A
// load sets TILE0 to the rectangle; a hit points TILE0 at it unless it
// describes it already.
TmemBind tmem_bind_part(Tmem *t, const TmemTexture *tex, TmemRect rect);

// --- Mip chains (Phase 3 S11b) ---
// Level k of a chain is (width >> k) x (height >> k) texels as mksprite
// --mipmap makes it (it stops before a side under 4). TMEM_MAX_LEVELS is the
// RDP's limit: a chain's levels are tiles base..base+7.
#define TMEM_MAX_LEVELS   8
typedef struct {
    uint8_t  levels;                        // 1: no mipmaps
    uint16_t bytes;                         // the whole chain: the entry's TmemTexture.bytes
    uint16_t offset[TMEM_MAX_LEVELS];       // each level's first byte, from the texture's TMEM address
    uint16_t pitch[TMEM_MAX_LEVELS];        // TMEM bytes per row (8-byte multiple)
    uint16_t width[TMEM_MAX_LEVELS];        // texels (as given: the tile's extent)
    uint16_t height[TMEM_MAX_LEVELS];
} TmemChain;

// TMEM bytes per row of `width` texels of `bits` (4, 8, 16) per texel, as
// rdpq's loader lays a texture out: a 4-bit width rounded up to even, the row
// padded to 8 bytes
int  tmem_pitch(int width, int bits);
// The layout of a chain of `levels` (1..TMEM_MAX_LEVELS) levels of the given
// sizes: each level 8-byte aligned after the one before. False (and `out`
// describing nothing) for a level of no texels, more levels than the RDP has
// tiles, or a chain past TMEM_BYTES. Pure: host-tested.
bool tmem_chain_layout(TmemChain *out, int levels, const uint16_t *width, const uint16_t *height, int bits);

// --- Pairs (Phase 3 S11b) ---
// Whether a and b can be resident together (each fits, the texels of both
// fit their halves together, the palettes too)
bool tmem_fits_pair(const TmemTexture *a, const TmemTexture *b);
// Binds a, then b without evicting a: *ra and *rb say what each bind must do
// (load or point a tile). When b cannot be placed beside a where a is, every
// texture is dropped and both are placed again from the bottom (both load).
// False when the two never fit together (!tmem_fits_pair()): then only a is
// bound (*ra) and *rb means nothing. TILE0 is left
// describing the last texture bound, as after tmem_bind(); a caller that sets
// the tiles itself sets `tile` after. The same key twice binds it once
// (*rb = *ra). a must tmem_fits().
bool tmem_bind_pair(Tmem *t, const TmemTexture *a, const TmemTexture *b, TmemBind *ra, TmemBind *rb);

// Another client overwrote TMEM bytes [addr, addr + bytes), and the tile
// descriptors: every texture that overlaps them is gone, TILE0 is unknown
void tmem_drop_range(Tmem *t, int addr, int bytes);
void tmem_drop_all(Tmem *t);
// The key's texture changed or was freed: its whole copy and every part
void tmem_drop_key(Tmem *t, int key);

bool tmem_resident(const Tmem *t, int key);
bool tmem_resident_part(const Tmem *t, int key, TmemRect rect);
int  tmem_resident_count(const Tmem *t);

// Draw order by texture, for a table of n <= 255 draws in update or setup
// code (never inside a drawing loop): keys[i] is the texture draw i binds
// (TMEM_KEY_NONE: none). Writes a permutation of 0..n-1 to order[]: the draws
// without a texture, then those whose texture is resident now (TILE0's
// first), then the others; draws of one texture together, textures in the
// order of their first draw, the draws of a texture in their own order.
// What it saves, for N distinct textures of which C fit, per frame:
//   - order recomputed every frame, in the update, from what TMEM holds
//     then (resident ones first): N - C loads (none when N <= C), provided
//     no other client empties TMEM between two frames;
//   - order computed once (a static grouping): N loads when N > C, none
//     when N <= C: LRU evicts the textures the next frame starts with
//     before it draws them;
//   - today's scenes: text or the panorama empties TMEM every frame, so
//     either way N loads, against up to one per textured draw unordered.
void tmem_order(const Tmem *t, const int16_t *keys, int n, uint8_t *order);

// Apply an order from tmem_order() (or draw_order_back_to_front(), Phase 3
// S8: draw_order_table() reorders with it) to a table of n entries of
// `stride` bytes (at most TMEM_ORDER_MAX_STRIDE), in place: entry i becomes
// the entry that was at order[i]. Whole entries move; nothing else is touched.
#define TMEM_ORDER_MAX_STRIDE 128
void tmem_apply_order(void *table, int n, int stride, const uint8_t *order);

// The RDP's TMEM in command order: texture.c binds through it
extern Tmem tmem_rdp;

// For TMEM clients: the commands just written (or about to be) overwrite
// TMEM and the tile descriptors. Text (text.c), UI layer blits (ui_layer.c)
// and the sky band (skybox.c) call it. Code that loads a texture any other
// way than texture_bind() must call it too (or bind through the owner).
void tmem_invalidate(void);

#endif

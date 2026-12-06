#include "texture_internal.h"
#include "texture.h"
#include "material_fx.h"
#include "mesh_combiners.h"
#include "atmosphere.h"
#include "../debug/stats.h"
#include "../debug/engine_debug.h"
#include "../engine/hot.h"

// Material effects and mip chains, the RDP half (Phase 3 S11b, material_fx.h,
// docs/RENDERING.md "Material effects"). Cold code, reached through
// texture_bind() (pinned in the warm block) once per effect material a draw
// binds: every texture goes through the TMEM owner, so an effect costs no
// load a plain material would not, and only the tile descriptors and a few
// mode bits are new. In a file of its own for the reason texture_part.c is
// (texture_internal.h). texture_fx_bind() runs between a group's mode and its
// triangles, in the middle of the mesh phase: what it runs on every bind is
// kept to a few hundred instructions, the rest (loads, logs) out of line.

// Levels a chain draws with: tiles TILE0..TILE6. TILE7 is libdragon's own
// (palette loads), and mksprite makes 7 levels at most of a texture that fits
// TMEM (its smallest side stays 4 or more)
#define FX_MAX_LEVELS 7

// texture_bind() tells a slot from an effect handle by its value alone
_Static_assert(TEX_MAX_SLOTS < MATERIAL_FX_HANDLE_MIN, "effect handles must lie above every texture slot");

static TextureFxStats fx_stats;

void texture_fx_stats(TextureFxStats *out) {
    *out = fx_stats;
}

// Why a texture or an effect is drawn otherwise: each logged once (debug
// builds), out of line
enum {
    NOTE_NOT_PLANNED, NOTE_NO_LEVELS, NOTE_MIP_AND_DETAIL, NOTE_DETAIL_EMPTY, NOTE_DETAIL_NOT_PLANNED,
    NOTE_DETAIL_TLUT, NOTE_PAIR_TOO_BIG, NOTE_NOT_POW2, NOTE_COUNT,
    NOTE_FLIP_FIRST = NOTE_COUNT    // then a flipbook's reasons (MaterialFxFlipStatus, fx_flip_note)
};

#if ENGINE_DEBUG
// Whether a note (fx_note) or a flipbook's reason (fx_flip_note) is told
// for the first time: a bit each, in the 8 bytes the notes' flags took
// before Phase 4 X1 (data added here moves the data after it)
static bool fx_note_first(int bit) {
    static uint64_t told;
    if (told & (1ull << bit)) return false;
    told |= 1ull << bit;
    return true;
}
_Static_assert(NOTE_FLIP_FIRST + MATERIAL_FX_FLIP_DEPTH < 64, "fx_note_first() keeps a bit per note");
#endif

static __attribute__((cold, noinline)) void fx_note(int why, int a, int b) {
#if ENGINE_DEBUG
    if (!fx_note_first(why)) return;
    static const char *const text[NOTE_COUNT] = {
        [NOTE_NOT_PLANNED]        = "slot %d cannot be placed by the TMEM owner (a sheet, RGBA32, texparms of its "
                                    "own): drawn without its effects",
        [NOTE_NO_LEVELS]          = "slot %d has no mip levels: drawn without mipmaps (build its sprite with mksprite "
                                    "--mipmap BOX, in its .mksprite file)",
        [NOTE_MIP_AND_DETAIL]     = "slot %d: mipmaps and a detail texture: drawn without the detail",
        [NOTE_DETAIL_EMPTY]       = "detail slot %d holds no texture: drawn without it",
        [NOTE_DETAIL_NOT_PLANNED] = "detail slot %d cannot be placed by the TMEM owner (a sheet, RGBA32, texparms "
                                    "of its own): drawn without it",
        [NOTE_DETAIL_TLUT]        = "detail slot %d and its base must both be colour-indexed or neither (one TLUT "
                                    "mode for both tiles): drawn without the detail",
        [NOTE_PAIR_TOO_BIG]       = "slots %d and %d do not fit TMEM together: drawn without the detail",
        [NOTE_NOT_POW2]           = "slot %d is %d texels wide or high, not a power of two: clamped there, not "
                                    "repeated or scrolled",
    };
    debugf("texture_fx: ");
    debugf(text[why], a, b);
    debugf(" (logged once)\n");
#else
    (void)why; (void)a; (void)b;
#endif
}


// A texture's levels in TMEM as the binds read them: each level's offset
// from the entry's address and its pitch. A texture without mipmaps (the
// common case) reads its slot; a chain reads its layout (texture_slot_chain).
typedef struct {
    int count;
    const uint16_t *offset, *pitch;
} Levels;
static const uint16_t level0_offset;

static Levels levels_of(int slot, const TexSlot *ts, TmemChain *chain) {
    if (ts->levels > 1 && texture_slot_chain(slot, chain))
        return (Levels){ chain->levels, chain->offset, chain->pitch };
    return (Levels){ 1, &level0_offset, &ts->pitch };
}

// The texels of every level and the palette where the owner placed them
static __attribute__((noinline)) void fx_load_planned(const TexSlot *ts, const Levels *lv, const TmemBind *b) {
    const int palette = b->palette > 0 ? b->palette : 0;
    for (int k = 0; k < lv->count; k++) {
        surface_t surf = sprite_get_lod_pixels(ts->sprite, k);
        rdpq_tex_upload(TILE0, &surf, &(rdpq_texparms_t){ .tmem_addr = b->addr + lv->offset[k], .palette = palette });
    }
    if (ts->tmem.pal_colors) texture_upload_palette(ts, palette * 16);
    STATS_INC(tex_misses);
    STATS_INC(tex_uploads);
    STATS_ADD(tex_upload_bytes, ts->load_bytes);
}

// A texture through the owner on its own: loaded when it is not resident
static __attribute__((noinline)) TmemBind fx_bind_one(const TexSlot *ts, const Levels *lv) {
    TmemBind b = tmem_bind(&tmem_rdp, &ts->tmem);
    if (b.load) fx_load_planned(ts, lv, &b);
    else        STATS_INC(tex_hits);
    return b;
}

// A tile descriptor and its size. Repeating: wrapped at the texture's size
// (MaterialFxTile.mask; a side that is not a power of two is clamped).
// Otherwise clamped at the tile's extent, as the owner's other tiles are.
static __attribute__((noinline)) void fx_set_tile(rdpq_tile_t tile, tex_format_t fmt, int addr, int pitch, int palette,
                                               const MaterialFxTile *t, bool repeat) {
    const uint8_t ms = repeat ? t->mask_s : 0, mt = repeat ? t->mask_t : 0;
    rdpq_set_tile(tile, fmt, addr, (uint16_t)pitch, &(rdpq_tileparms_t){
        .palette = (uint8_t)palette,
        .s = { .clamp = ms == 0, .mask = ms, .shift = t->shift_s },
        .t = { .clamp = mt == 0, .mask = mt, .shift = t->shift_t },
    });
    rdpq_set_tile_size_fx(tile, t->s0, t->t0, t->s1, t->t1);
}

// A texture's tiles TILE0..TILE0+n-1: level k at its offset, shift k, the
// origin (quarter texels of level 0) divided down to the level
static __attribute__((noinline)) void fx_set_level_tiles(const TexSlot *ts, const Levels *lv, int n, const TmemBind *b,
                                                      uint32_t phase_s, uint32_t phase_t, bool repeat) {
    const int palette = b->palette > 0 ? b->palette : 0;
    const int w = ts->sprite->width, h = ts->sprite->height;
    for (int k = 0; k < n; k++) {
        MaterialFxTile t;
        material_fx_level_tile(&t, w, h, k, phase_s, phase_t);
        fx_set_tile((rdpq_tile_t)(TILE0 + k), (tex_format_t)ts->fmt, b->addr + lv->offset[k], lv->pitch[k],
                 palette, &t, repeat);
    }
}

// Mipmapping on with `n` levels, or off; the TLUT mode a texture needs
static __attribute__((noinline)) void fx_set_modes(bool mip, int n, uint8_t tlut, TexModeTrack mode) {
    if (mip) {
        // As rdpq_sprite_upload() sets a mipmapped sprite up: the levels after
        // the first (the RDP interpolates towards the next tile)
        rdpq_mode_mipmap(MIPMAP_INTERPOLATE, n - 1);
        *mode.mipmap = true;
    } else if (*mode.mipmap) {
        rdpq_mode_mipmap(MIPMAP_NONE, 0);
        *mode.mipmap = false;
    }
    if (tlut != *mode.tlut) {
        rdpq_mode_tlut((rdpq_tlut_t)tlut);
        *mode.tlut = tlut;
    }
}

// libdragon's autosync knows only the tile a triangle names (TILE0; rdpq_tri.c
// has a FIXME on multi-texturing): the tiles past it that the triangles about
// to be drawn read (the detail's TILE1, the mip levels') are marked in use
// here, so whoever changes them next (the next effect, text, the sky band)
// gets its SYNC_TILE. __rdpq_autosync_use() is libdragon's own: it sets
// these bits in its tracking state, as a triangle sets TILE0's.
extern void __rdpq_autosync_use(uint32_t res);
static void tiles_in_use(int tiles) {
    if (tiles > 1) __rdpq_autosync_use((AUTOSYNC_TILE(tiles) - 1) & ~AUTOSYNC_TILE(0));
}

// The same for texture.c's whole-sprite bind (texture_internal.h)
void texture_tiles_in_use(int tiles) {
    tiles_in_use(tiles < 8 ? tiles : 8);
}

static int clamp_levels(int n) { return n < FX_MAX_LEVELS ? n : FX_MAX_LEVELS; }

// A plain material draws a mip chain's first level, clamped, in the mode the
// material set: mipmaps are an effect (MATERIAL_FX_MIPMAP), so a material
// pays for 2-cycle mode only when it asks for them. The chain stays resident
// whole, as the owner planned it; its levels are laid out only to load it.
// TILE0 then holds the descriptor texture_bind() gives a resident texture
// (clamped, the first level's size), so the owner's record of it stands and
// a bind that finds it there sends nothing, as for any texture.
void texture_chain_bind(int slot, TexModeTrack mode) {
    const TexSlot *ts = texture_slot_entry(slot);
    if (!ts) return;
    TmemBind b = tmem_bind(&tmem_rdp, &ts->tmem);
    if (b.load) {
        TmemChain chain ENGINE_NOINIT;          // written whole by texture_slot_chain() before it is read
        const Levels lv = levels_of(slot, ts, &chain);
        fx_load_planned(ts, &lv, &b);
    } else {
        STATS_INC(tex_hits);
    }
    if (b.load || b.set_tile) {
        const Levels first = { 1, &level0_offset, &ts->pitch };
        fx_set_level_tiles(ts, &first, 1, &b, 0, 0, false);
    }
    fx_set_modes(false, 0, ts->tlut, mode);
}

// The combiner a material's groups draw with: its detail variant, or the one
// set_mode_special() (mesh.c) gave the material, set back after a detail
// material of the same mode
static __attribute__((noinline)) void fx_set_combiner(bool detail, const MaterialFx *fx) {
    const bool shaded = atmosphere_get_fog()->enabled ||
                        (fx->shading == MATERIAL_SHADE_SMOOTH && mesh_get_shading_override() != MESH_SHADING_FLAT);
    const bool blend = fx->transparency != 0;
    rdpq_combiner_t c;
    if (detail) c = blend ? (shaded ? COMBINER_DETAIL_SHADE_ALPHA : COMBINER_DETAIL_FLAT_ALPHA)
                          : (shaded ? COMBINER_DETAIL_SHADE : COMBINER_DETAIL_FLAT);
    else        c = blend ? (shaded ? COMBINER_TEX_SHADE_ALPHA : COMBINER_TEX_FLAT_ALPHA)
                          : (shaded ? RDPQ_COMBINER_TEX_SHADE : RDPQ_COMBINER_TEX_FLAT);
    rdpq_mode_combiner(c);
    fx_stats.combiner_changes++;
}

// The base and the detail through the owner (tmem_bind_pair: the detail
// never evicts the base), the detail's tile on TILE1; NULL, with the base
// bound alone, when the detail cannot be drawn (logged once)
static __attribute__((noinline)) const TexSlot *fx_bind_detail(const MaterialFx *fx, const TexSlot *base,
                                                           const Levels *lv, TmemBind *bb) {
    const TexSlot *d = texture_slot_entry(fx->detail_slot);
    int why = !d ? NOTE_DETAIL_EMPTY : !planned(d) ? NOTE_DETAIL_NOT_PLANNED :
              d->tlut != base->tlut ? NOTE_DETAIL_TLUT : -1;
    TmemBind bd = {0};
    if (why < 0) {
        // When the two never fit together the base is bound alone (*bb)
        if (!tmem_bind_pair(&tmem_rdp, &base->tmem, &d->tmem, bb, &bd)) why = NOTE_PAIR_TOO_BIG;
    } else {
        *bb = tmem_bind(&tmem_rdp, &base->tmem);
    }
    if (bb->load) fx_load_planned(base, lv, bb);
    else          STATS_INC(tex_hits);
    if (why >= 0) {
        fx_note(why, why == NOTE_PAIR_TOO_BIG ? fx->base_slot : fx->detail_slot, fx->detail_slot);
        return NULL;
    }
    TmemChain chain ENGINE_NOINIT;              // written whole by texture_slot_chain() before it is read
    const Levels dlv = levels_of(fx->detail_slot, d, &chain);
    if (bd.load) fx_load_planned(d, &dlv, &bd);
    else         STATS_INC(tex_hits);
    // Detail texels per base texel 2^scale: the coordinates shifted left
    const int dw = d->sprite->width, dh = d->sprite->height;
    const uint64_t now = material_fx_time();
    MaterialFxTile t;
    material_fx_tile(&t, dw, dh, -fx->detail_scale, material_fx_phase(fx->detail_scroll_s, now, dw),
                     material_fx_phase(fx->detail_scroll_t, now, dh));
    fx_set_tile(TILE1, (tex_format_t)d->fmt, bd.addr, dlv.pitch[0], bd.palette > 0 ? bd.palette : 0, &t, true);
    return d;
}

// Fog on an opaque material drawn in 2-cycle mode kept in the blender's first
// pass (BLENDER_PASS_THROUGH, mesh_combiners.h), or the second pass cleared
// again (the material set no blender: translucent ones never get here)
static __attribute__((noinline)) void fx_set_fog_pass(bool on) {
    rdpq_mode_blender(on ? BLENDER_PASS_THROUGH : 0);
}

// Why a flipbook's sheet is drawn whole, each reason logged once (debug
// builds), with what the rule asks of it
static __attribute__((cold, noinline)) void fx_flip_note(MaterialFxFlipStatus why, int slot, int w, int h,
                                                         uint8_t grid, int bits) {
#if ENGINE_DEBUG
    if ((unsigned)why > MATERIAL_FX_FLIP_DEPTH || !fx_note_first(NOTE_FLIP_FIRST + (int)why)) return;
    const int cols = MATERIAL_FX_GRID_COLS(grid), rows = MATERIAL_FX_GRID_ROWS(grid);
    debugf("texture_fx: slot %d (%dx%d, %d-bit) as a flipbook of %d x %d frames: ", slot, w, h, bits, cols, rows);
    switch (why) {
    case MATERIAL_FX_FLIP_DIVIDE:
        debugf("the grid does not divide it into whole frames");
        break;
    case MATERIAL_FX_FLIP_WORD:
        debugf("a frame %d texels wide does not start on 8 bytes of TMEM (with several columns a frame's width must "
               "be a multiple of %d texels)", w / cols, bits ? 64 / bits : 0);
        break;
    case MATERIAL_FX_FLIP_ODD_ROWS:
        debugf("a frame %d texels high is odd, and TMEM stores odd rows interleaved (with several rows a frame's "
               "height must be even)", h / rows);
        break;
    default:
        debugf("not a 4-, 8- or 16-bit texture");
        break;
    }
    debugf(": drawn whole (logged once)\n");
#else
    (void)why; (void)slot; (void)w; (void)h; (void)grid; (void)bits;
#endif
}

// A flipbook (Phase 4 X1): TILE0 at the frame the effect clock shows, the
// sheet's own row pitch, the frame's size (repeated within the frame when it
// is a power of two, else clamped at its edges, so no texel of a neighbour
// shows), scrolled within the frame. The whole sheet is resident: changing
// frames costs a tile, never a load. False, with nothing set, for a grid the
// sheet does not divide into frames TMEM can address (logged once): the
// caller draws the sheet whole
static __attribute__((noinline)) bool fx_set_flip_tile(const MaterialFx *fx, const TexSlot *base, const TmemBind *bb,
                                                       uint64_t now) {
    const int w = base->sprite->width, h = base->sprite->height;
    const int frames = MATERIAL_FX_GRID_COLS(fx->flip_grid) * MATERIAL_FX_GRID_ROWS(fx->flip_grid);
    const int bits = TEX_FORMAT_BITDEPTH((tex_format_t)base->fmt);
    MaterialFxFlip f;
    const MaterialFxFlipStatus st = material_fx_flip_at(&f, fx->flip_grid, w, h, bits, base->pitch,
                                                        material_fx_flip_frame(fx->flip_fps, frames, now));
    if (st != MATERIAL_FX_FLIP_OK) {
        fx_flip_note(st, fx->base_slot, w, h, fx->flip_grid, bits);
        return false;
    }
    MaterialFxTile t;
    material_fx_tile(&t, f.w, f.h, 0, material_fx_phase(fx->scroll_s, now, f.w), material_fx_phase(fx->scroll_t, now, f.h));
    fx_set_tile(TILE0, (tex_format_t)base->fmt, bb->addr + f.offset, base->pitch, bb->palette > 0 ? bb->palette : 0,
                &t, true);
    return true;
}

// What the tiles an effect bind set hold: still there while Tmem.tile is
// TMEM_KEY_EFFECT (no bind, load, drop or other TMEM client since), for the
// same record at the same clock time (and no record rewritten since): a scene
// drawing many objects of one effect material in a frame sets them once
// (Bench = Material's boxes, the field's tiles). The mode bits are set again
// at every bind: mesh_draw() resets the mode at each draw.
typedef struct {
    const MaterialFx *fx;
    uint64_t time;
    uint32_t generation;
    bool     detail;                // TILE1 holds the detail
    uint8_t  levels;                // TILE0.. hold this many levels
} FxTiles;
static FxTiles fx_tiles;

// The textures through the owner and the tiles: TILE0.. the base's levels
// repeated and scrolled, TILE1 the detail at its scale. What it decided
// (detail drawn, levels) goes to fx_tiles.
static __attribute__((noinline)) void fx_bind_textures(const MaterialFx *fx, const TexSlot *base, uint64_t now) {
    TmemChain chain ENGINE_NOINIT;              // written whole by texture_slot_chain() before it is read
    const Levels lv = levels_of(fx->base_slot, base, &chain);
    bool mip = (fx->flags & MATERIAL_FX_MIPMAP) != 0;
    if (mip && lv.count < 2) {
        fx_note(NOTE_NO_LEVELS, fx->base_slot, 0);
        mip = false;
    }
    const bool want_detail = fx->detail_slot >= 0;
    if (want_detail && mip) fx_note(NOTE_MIP_AND_DETAIL, fx->base_slot, 0);

    TmemBind bb ENGINE_NOINIT;                  // written whole by both binds
    const TexSlot *detail = NULL;
    if (want_detail && !mip) detail = fx_bind_detail(fx, base, &lv, &bb);
    else                     bb = fx_bind_one(base, &lv);

    const int w = base->sprite->width, h = base->sprite->height;
    const int n = mip ? clamp_levels(lv.count) : 1;
    if (fx->flip_fps && !mip && fx_set_flip_tile(fx, base, &bb, now)) {
        // A flipbook (Phase 4 X1): TILE0 on this frame of the sheet
    } else {
        if ((w & (w - 1)) || (h & (h - 1))) fx_note(NOTE_NOT_POW2, fx->base_slot, w);
        fx_set_level_tiles(base, &lv, n, &bb, material_fx_phase(fx->scroll_s, now, w),
                           material_fx_phase(fx->scroll_t, now, h), true);
    }
    // TILE0 holds an effect's descriptor: the next plain bind points it again
    tmem_rdp.tile = TMEM_KEY_EFFECT;
    fx_tiles = (FxTiles){ fx, now, material_fx_generation(), detail != NULL, (uint8_t)n };
}

// Whether this mode run (mesh_draw's, since its last mode set) has the detail
// combiner (set_mode_special() set the textured one) and the fog's
// pass-through second pass (it set none)
static bool detail_combiner, fog_pass;

// A base texture the owner cannot place (a sheet bound in parts, RGBA32, its
// own texparms ...): drawn without its effects, as texture_bind() draws such
// a slot, in the mode set_mode_special() gave the material. An earlier
// effect group of the same mode run may have left the detail combiner and
// the fog's second pass: both go first, also because libdragon's sprite
// upload turns mipmapping on for a sprite with levels, which its RSP refuses
// under a two-pass combiner (RDPQ_ASSERT_MIPMAP_COMB2). Cold: a material
// takes this way only when its texture cannot be drawn with its effects.
static __attribute__((noinline)) void fx_bind_plain(const MaterialFx *fx, int prev) {
    fx_note(NOTE_NOT_PLANNED, fx->base_slot, 0);
    if (detail_combiner) {
        fx_set_combiner(false, fx);
        detail_combiner = false;
    }
    if (fog_pass) {
        fx_set_fog_pass(false);
        fog_pass = false;
    }
    texture_bind(fx->base_slot, prev);
}

void texture_fx_bind(int handle, int prev, TexModeTrack mode) {
    if (prev < 0) detail_combiner = fog_pass = false;

    const MaterialFx *fx = material_fx_is_handle(handle) ? material_fx_record(handle) : NULL;
    assertf(fx, "texture_bind: %d is neither a loaded texture slot nor a material effect", handle);
    if (!fx) return;                            // release: TILE0 as it was
    const TexSlot *base = texture_slot_entry(fx->base_slot);
    assertf(base, "texture_bind: slot %d is not loaded (a material effect's texture)", fx->base_slot);
    if (!base) return;
    fx_stats.binds++;
    if (!planned(base)) {
        fx_bind_plain(fx, prev);
        return;
    }

    const uint64_t now = material_fx_time();
    if (tmem_rdp.tile == TMEM_KEY_EFFECT && fx_tiles.fx == fx && fx_tiles.time == now &&
        fx_tiles.generation == material_fx_generation()) {
        STATS_ADD(tex_hits, fx_tiles.detail ? 2 : 1);   // resident, its tiles set: nothing to send
        fx_stats.tiles_kept++;
    } else {
        fx_bind_textures(fx, base, now);
    }
    const bool detail = fx_tiles.detail, mip = fx_tiles.levels > 1;
    const int n = fx_tiles.levels;

    // The mode: mipmapping off before a detail combiner (the RDP mode API
    // asserts on a two-pass combiner with interpolated mipmaps), the
    // combiner, mipmapping on once the textured combiner is back; an opaque
    // material's fog in the blender's first pass while 2-cycle
    if (!mip) fx_set_modes(false, 0, base->tlut, mode);
    if (detail != detail_combiner) {
        fx_set_combiner(detail, fx);
        detail_combiner = detail;
    }
    if (mip) fx_set_modes(true, n, base->tlut, mode);
    const bool want_fog_pass = (detail || mip) && fx->transparency == 0 && atmosphere_get_fog()->enabled;
    if (want_fog_pass != fog_pass) {
        fx_set_fog_pass(want_fog_pass);
        fog_pass = want_fog_pass;
    }
    tiles_in_use(detail ? 2 : n);
}

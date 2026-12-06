#include "texture.h"
#include "texture_internal.h"
#include "tmem.h"
#include "mesh.h"
#include <assert.h>
#include <malloc.h>
#include <string.h>
#include "../debug/stats.h"
#include "../debug/engine_debug.h"
#include "../engine/engine.h"
#include "../engine/frame_queue.h"

// A slot's texture and how it sits in TMEM: TexSlot (texture_internal.h)
static TexSlot slots[TEX_MAX_SLOTS];
static int slot_count = 0;

// What a slot needs beside TexSlot, whose layout texture_bind() (pinned in
// the warm block) reads as it is. Sheets larger than TMEM (Phase 3 S7b): such
// a slot is bound one part at a time, the rectangle texture_select_part()
// chose. RGBA32 (Phase 4 X1): planned by the owner in both halves of TMEM
// and bound by texture_split.c. Both reach their binds through bind_whole(),
// the path of every slot the owner cannot plan whole. And the palette a
// colour-indexed slot's loads read (X1, texture_palette.h): NULL for the
// sprite's own.
typedef struct {
    bool     parts;             // the sprite does not fit TMEM: bound a part at a time
    bool     split;             // RGBA32 the owner plans (TmemTexture.split): texture_split_bind()
    TmemRect rect;              // the part the next binds load
    const uint16_t *palette;    // the palette loads read; NULL: the sprite's
} TexPart;
static TexPart tex_part[TEX_MAX_SLOTS];

// TLUT loads issued since boot, by every bind path (texture.h)
static TexturePaletteLoads palette_loads;

// Told when a slot is freed or loaded over (texture_internal.h): the palette
// module's (texture_palette.c), set when it is first used, so a game that
// never animates a palette links none of it
void (*texture_slot_freed_hook)(int slot);
// Called by scene_update() once per frame (texture.h): the same module's
// update, set the same way
void (*texture_frame_hook)(void);

// Mip chains (Phase 3 S11b): a sprite built with mksprite --mipmap is one
// entry of the TMEM owner, all its levels (TexSlot.tmem.bytes, TexSlot.levels).
// texture_bind() reaches such a slot through bind_whole(), as before S11b,
// which binds the chain planned (texture_chain_bind()).

// The render mode as texture_bind() left it within mesh_draw's current mode
// run (texture_bind's `prev`): its TLUT setting, and whether a sprite loaded
// whole may have set mipmapping
static uint8_t mode_tlut;
static bool    mode_mipmap;

// Recompute the "highest slot in use + 1" bound after a slot is freed
static void update_slot_count(void) {
    slot_count = 0;
    for (int i = 0; i < TEX_MAX_SLOTS; i++) {
        if (slots[i].sprite) slot_count = i + 1;
    }
}

// Palette entries a colour-indexed image uses: its highest index + 1 (read
// from the texels: libdragon's own count is a preview API); `top` the most
// found so far (a chain's levels share the palette)
static int palette_colors_from(const surface_t *surf, tex_format_t fmt, int top) {
    top -= 1;
    for (int y = 0; y < surf->height; y++) {
        const uint8_t *row = (const uint8_t *)surf->buffer + y * surf->stride;
        if (fmt == FMT_CI8) {
            for (int x = 0; x < surf->width; x++) if (row[x] > top) top = row[x];
        } else {
            for (int x = 0; x < surf->width; x++) {
                int i = (x & 1) ? (row[x >> 1] & 15) : (row[x >> 1] >> 4);
                if (i > top) top = i;
            }
        }
    }
    return top + 1;
}

static int palette_colors(const surface_t *surf, tex_format_t fmt) {
    return palette_colors_from(surf, fmt, 0);
}

// A mipmapped sprite's levels as the TMEM owner lays them out (tmem.h), from
// the sprite; false (out describing nothing) for a sprite of one level or a
// chain that cannot be planned. Each level must be the one before halved, as
// mksprite --mipmap makes them: an SHQ sprite's two levels of one size are no
// chain (libdragon loads it whole)
static bool sprite_chain(sprite_t *s, tex_format_t fmt, TmemChain *out) {
    int levels = sprite_get_lod_count(s);
    uint16_t w[TMEM_MAX_LEVELS] = {0}, h[TMEM_MAX_LEVELS] = {0};
    bool halved = levels >= 2 && levels <= TMEM_MAX_LEVELS;
    for (int k = 0; halved && k < levels; k++) {
        surface_t lod = sprite_get_lod_pixels(s, k);
        w[k] = (uint16_t)(lod.buffer ? lod.width : 0);
        h[k] = (uint16_t)(lod.buffer ? lod.height : 0);
        halved = w[k] == w[0] >> k && h[k] == h[0] >> k;
    }
    if (!halved) {
        memset(out, 0, sizeof(*out));
        return false;
    }
    return tmem_chain_layout(out, levels, w, h, TEX_FORMAT_BITDEPTH(fmt));
}

// What TMEM needs for a sprite: its texels as the texture loader lays them
// out (rdpq_tex.c: rows padded to 8 bytes, a 4-bit width rounded up to
// even), and its palette. A sprite the owner cannot plan for (a detail
// texture or SHQ, its own sampling parameters, RGBA32 or YUV, which split
// across both halves, a colour-indexed one without a palette) is loaded
// whole by rdpq_sprite_upload() at every bind, as before Phase 3 S6. A
// mipmapped sprite (Phase 3 S11b) is planned as one entry of all its levels
// and bound by its own path (texture_chain_bind(), reached from bind_whole()).
// A sheet (texture_load_sheet, Phase 3 S7b) that does not fit TMEM whole is
// bound one part at a time; that takes a sprite the owner can plan. Returns
// false for a sheet that can be bound neither way.
static bool describe(TexSlot *ts, int slot, bool sheet) {
    sprite_t *s = ts->sprite;
    tex_format_t fmt = sprite_get_format(s);
    surface_t surf = sprite_get_pixels(s);
    int w = surf.width;
    if (TEX_FORMAT_BITDEPTH(fmt) == 4) w = (w + 1) & ~1;
    // RGBA32 (Phase 4 X1): a 16-bit row in each half of TMEM (rdpq_tex.c);
    // the owner plans the lower half's bytes and mirrors them (tmem.h)
    const bool split = fmt == FMT_RGBA32;
    int pitch = split ? tmem_pitch(w, 16) : (TEX_FORMAT_PIX2BYTES(fmt, w) + 7) & ~7;
    bool ci = fmt == FMT_CI4 || fmt == FMT_CI8;
    int colors = ci ? palette_colors(&surf, fmt) : 0;
    int bytes = pitch * surf.height;                    // a sheet's may exceed 16 bits: then it never fits
    int rdram = surf.stride * surf.height;

    // A mip chain: every level's texels in TMEM, the palette's colours as the
    // levels use them (mksprite quantises them to the first level's palette)
    TmemChain chain;
    bool mip = !sheet && sprite_chain(s, fmt, &chain);
    if (mip) {
        bytes = chain.bytes;
        for (int k = 1; k < chain.levels; k++) {
            surface_t lod = sprite_get_lod_pixels(s, k);
            rdram += lod.stride * lod.height;
            if (ci) colors = palette_colors_from(&lod, fmt, colors);
        }
    }

    ts->fmt = (uint8_t)fmt;
    ts->tlut = (uint8_t)rdpq_tlut_from_format(fmt);
    ts->pitch = (uint16_t)pitch;
    ts->width = (uint16_t)w;
    ts->height = (uint16_t)surf.height;
    ts->load_bytes = (uint16_t)(rdram + colors * (int)sizeof(uint16_t));
    ts->tmem = (TmemTexture){
        .key = (int16_t)slot, .bytes = (uint16_t)(bytes > 0xFFFF ? 0xFFFF : bytes),
        .pal_colors = (uint16_t)colors, .pal_fixed = fmt == FMT_CI8, .split = split,
    };

    // An SHQ sprite has two levels, so the level count covers it
    rdpq_texparms_t own;
    sprite_detail_t detail;
    bool plannable = !sprite_get_texparms(s, &own) && (sprite_get_lod_count(s) <= 1 || mip) &&
                     !sprite_get_detail_pixels(s, &detail, NULL).buffer &&
                     fmt != FMT_YUV16 && (!ci || sprite_get_palette(s));
    bool fits = tmem_fits(&ts->tmem);
    // A chain is not `resident` to texture_bind(): it takes bind_whole()'s way
    // to its own bind, which plans it with the owner. So does an RGBA32
    // texture (Phase 4 X1): texture_bind()'s own load and re-point know one
    // half of TMEM
    ts->resident = plannable && fits && !mip && !split;
    ts->levels = (uint8_t)(plannable && fits && mip ? chain.levels : 0);
    tex_part[slot] = (TexPart){.parts = sheet && !fits, .split = split && plannable && fits};
    if (tex_part[slot].parts) {
        if (!plannable || split) {
            ENGINE_LOG("Texture slot %d: a %dx%d %s sheet larger than TMEM that cannot be bound a part at a time "
                       "(mipmaps, its own texparms, RGBA32 or a palette missing): not loaded\n", slot,
                       surf.width, surf.height, tex_format_name(fmt));
            return false;
        }
        debugf("Texture slot %d: a %dx%d %s sheet larger than TMEM, bound a part at a time\n", slot,
               surf.width, surf.height, tex_format_name(fmt));
    } else if (ts->levels) {
        debugf("Texture slot %d: %s with %d mip levels, %d bytes of TMEM\n", slot, tex_format_name(fmt),
               ts->levels, ts->tmem.bytes);
    } else if (tex_part[slot].split) {
        debugf("Texture slot %d: RGBA32, %d bytes in each half of TMEM\n", slot, ts->tmem.bytes);
    } else if (!ts->resident) {
        debugf("Texture slot %d: %s, loaded whole at every bind (no TMEM residency)\n", slot,
               tex_format_name(fmt));
    }
    return true;
}

// A load into the region the owner chose: the texels through TILE0 (which
// the loader leaves describing them), the palette at its number. Out of
// line: texture_bind's hit path stays a few cache lines long.
static __attribute__((noinline)) void load(const TexSlot *ts, const TmemBind *b) {
    surface_t surf = sprite_get_pixels(ts->sprite);
    int palette = b->palette > 0 ? b->palette : 0;
    rdpq_tex_upload(TILE0, &surf, &(rdpq_texparms_t){ .tmem_addr = b->addr, .palette = palette });
    if (ts->tmem.pal_colors) texture_upload_palette(ts, palette * 16);
}

// --- For texture_part.c, texture_fx.c, texture_split.c (texture_internal.h) ---

uint16_t *texture_slot_palette(const TexSlot *ts) {
    const uint16_t *own = tex_part[ts->tmem.key].palette;
    return own ? (uint16_t *)own : sprite_get_palette(ts->sprite);
}

void texture_upload_palette(const TexSlot *ts, int first_entry) {
    rdpq_tex_upload_tlut(texture_slot_palette(ts), first_entry, ts->tmem.pal_colors);
    palette_loads.loads++;
    palette_loads.bytes += ts->tmem.pal_colors * (uint32_t)sizeof(uint16_t);
}

void texture_slot_set_palette(int slot, const uint16_t *palette) {
    if (texture_slot_valid(slot)) tex_part[slot].palette = palette;
}

bool texture_slot_unplanned(int slot) {
    const TexSlot *ts = texture_slot_valid(slot) ? &slots[slot] : NULL;
    return ts && ts->sprite && !ts->resident && !ts->levels && !tex_part[slot].parts && !tex_part[slot].split;
}

void texture_palette_loads(TexturePaletteLoads *out) {
    *out = palette_loads;
}

// TILE0 onto a resident texture: the descriptor the loader set for it (whole
// texture, clamped, no wrap or shift)
static void point_tile(const TexSlot *ts, const TmemBind *b) {
    rdpq_set_tile(TILE0, (tex_format_t)ts->fmt, b->addr, ts->pitch,
                  &(rdpq_tileparms_t){ .palette = (uint8_t)(b->palette > 0 ? b->palette : 0),
                                       .s.clamp = true, .t.clamp = true });
    rdpq_set_tile_size(TILE0, 0, 0, ts->width, ts->height);
}

// A sheet larger than TMEM (Phase 3 S7b): the part texture_select_part()
// chose, loaded on its own where the owner places it (tmem_bind_part: binds
// of one rectangle share a load, another rectangle is another entry), the
// palette first. TILE0 then describes the rectangle at the sheet's own
// texture coordinates (rdpq_tex_upload_sub keeps them), so the quad that
// shows it is drawn with s0..s1 x t0..t1.
static __attribute__((noinline)) void bind_part(const TexSlot *ts, int slot) {
    const TmemRect r = tex_part[slot].rect;
    assertf(r.s1 > r.s0 && r.t1 > r.t0, "texture_bind: slot %d holds a sheet larger than TMEM: select the part to "
            "draw first (texture_select_part)", slot);
    if (r.s1 <= r.s0 || r.t1 <= r.t0) return;          // release: TILE0 as it was
    const tex_format_t fmt = (tex_format_t)ts->fmt;
    int w = r.s1 - r.s0;
    if (TEX_FORMAT_BITDEPTH(fmt) == 4) w = (w + 1) & ~1;
    const int pitch = (TEX_FORMAT_PIX2BYTES(fmt, w) + 7) & ~7;
    TmemTexture part = ts->tmem;
    part.bytes = (uint16_t)(pitch * (r.t1 - r.t0));
    assertf(tmem_fits(&part), "texture_bind: slot %d's part %d,%d-%d,%d does not fit TMEM", slot, r.s0, r.t0, r.s1, r.t1);
    TmemBind b = tmem_bind_part(&tmem_rdp, &part, r);
    texture_part_commands(ts, pitch, &b, r, mode_mipmap, ts->tlut != mode_tlut ? ts->tlut : -1);
    mode_mipmap = false;
    mode_tlut = ts->tlut;
}

// A sprite the owner does not plan for: loaded whole from TMEM address 0 with
// its own mode bits (TLUT, mipmapping), as before Phase 3 S6. Nothing else
// stays resident. A sheet larger than TMEM takes the same way out of
// texture_bind() and is bound a part at a time instead, a mip chain (Phase 3
// S11b) planned by the owner (texture_fx.c).
static __attribute__((noinline)) void bind_whole(const TexSlot *ts) {
    const int slot = ts->tmem.key;
    if (tex_part[slot].parts) {
        bind_part(ts, slot);
        return;
    }
    if (ts->levels) {
        texture_chain_bind(slot, (TexModeTrack){ &mode_tlut, &mode_mipmap });
        return;
    }
    if (tex_part[slot].split) {
        texture_split_bind(ts, (TexModeTrack){ &mode_tlut, &mode_mipmap });
        return;
    }
    // The sprite's own palette, which libdragon's upload loads (the palette
    // operations write such a slot's palette in the sprite: texture_palette.c)
    if (ts->tmem.pal_colors) {
        palette_loads.loads++;
        palette_loads.bytes += ts->tmem.pal_colors * (uint32_t)sizeof(uint16_t);
    }
    rdpq_sprite_upload(TILE0, ts->sprite, NULL);
    // Its mip levels (and detail) on TILE1 and up, which libdragon's autosync
    // does not know the triangles read (Phase 3 S11b)
    texture_tiles_in_use(sprite_get_lod_count(ts->sprite) +
                         (sprite_get_detail_pixels(ts->sprite, NULL, NULL).buffer ? 1 : 0));
    tmem_drop_all(&tmem_rdp);
    mode_tlut = ts->tlut;
    mode_mipmap = true;
    STATS_INC(tex_misses);
    STATS_INC(tex_uploads);
    STATS_ADD(tex_upload_bytes, ts->load_bytes);
}

// A drawn material with effects (Phase 3 S11b): its texture_slot is the
// effect record's handle (material_fx.h), anything else out of the slots'
// range an error the effects' bind reports
static __attribute__((noinline)) void bind_fx(int handle, int prev) {
    texture_fx_bind(handle, prev, (TexModeTrack){ &mode_tlut, &mode_mipmap });
}

void texture_bind(int slot, int prev) {
    // prev < 0: mesh_draw set the render mode since its last bind (no TLUT,
    // no mipmapping); else it is as that bind left it
    if (prev < 0) {
        mode_tlut = TLUT_NONE;
        mode_mipmap = false;
    }
    if ((unsigned)slot >= TEX_MAX_SLOTS) {
        bind_fx(slot, prev);
        return;
    }
    assertf(slot < slot_count && slots[slot].sprite, "texture_bind: slot %d is not loaded", slot);
    if (!slots[slot].sprite) return;            // release: TILE0 as it was
    const TexSlot *ts = &slots[slot];

    if (!ts->resident) {
        bind_whole(ts);
        return;
    }

    TmemBind b = tmem_bind(&tmem_rdp, &ts->tmem);
    if (b.load) {
        load(ts, &b);
        STATS_INC(tex_misses);
        STATS_INC(tex_uploads);
        STATS_ADD(tex_upload_bytes, ts->load_bytes);
    } else {
        if (b.set_tile) point_tile(ts, &b);
        STATS_INC(tex_hits);
    }
    if (mode_mipmap) {
        rdpq_mode_mipmap(MIPMAP_NONE, 0);
        mode_mipmap = false;
    }
    if (ts->tlut != mode_tlut) {
        rdpq_mode_tlut((rdpq_tlut_t)ts->tlut);
        mode_tlut = ts->tlut;
    }
}

// A freed slot's sprite goes back to the heap only once the RDP is past every
// command recorded before the free (D43): frames still queued may load its
// texels or palette, and the next scene's loads would reuse the memory under
// them. engine_call_after_rdp() defers it without a wait; a scene switch's
// engine_frame_queue_release() runs it before the next scene loads.
#ifndef NDEBUG
// D43's check, debug builds. Each sprite waiting for the RDP is listed with
// the frame serial at its free; when it reaches the heap, every frame up to
// that one must have run on the RSP (else it counts as early; an RDP still
// drawing the last one is not seen, the poison is the stronger check), and
// its texels (every mip level) and its palette are first overwritten with magenta
// (0xF83F), so a frame that still loaded them would show it. The palette is
// poisoned only as far as the slot's texels index it (TmemTexture.pal_colors,
// never more entries than the file stores: mksprite keeps an indexed PNG's
// own palette size, and the palette ends the allocation). A sprite freed
// while the list is full goes back the same way, unchecked, its texels
// poisoned, its palette not.
#define FREE_CHECKS   (2 * TEX_MAX_SLOTS)
#define POISON_RGBA16 0xF83F
static struct {
    sprite_t *sprite;
    uint32_t  serial;
    uint16_t  pal_colors;
} free_check[FREE_CHECKS];
static TextureFreeStats free_stats;

static void free_check_request(sprite_t *s, int pal_colors) {
    uint32_t serial = engine_frame_serial();
    free_stats.requests++;
    if (!engine_frames_ran(serial)) free_stats.queued++;
    for (int i = 0; i < FREE_CHECKS; i++) {
        if (!free_check[i].sprite) {
            free_check[i].sprite = s;
            free_check[i].serial = serial;
            free_check[i].pal_colors = (uint16_t)pal_colors;
            return;
        }
    }
    free_stats.unchecked++;
}

// Overwrites `bytes` at `buf` inside the sprite's own allocation (asserted:
// a poison past it would corrupt the heap)
static void poison(sprite_t *s, void *buf, int bytes) {
    assertf((uint8_t *)buf >= (uint8_t *)s &&
            (uint8_t *)buf + bytes <= (uint8_t *)s + malloc_usable_size(s),
            "texture poison past the sprite's allocation: %d bytes at +%d of %d",
            bytes, (int)((uint8_t *)buf - (uint8_t *)s), (int)malloc_usable_size(s));
    uint16_t *p = buf;
    for (int i = 0; i < bytes / 2; i++) p[i] = POISON_RGBA16;
    data_cache_hit_writeback(buf, bytes);
}

static void free_check_release(sprite_t *s) {
    int pal_colors = 0;
    for (int i = 0; i < FREE_CHECKS; i++) {
        if (free_check[i].sprite != s) continue;
        if (!engine_frames_ran(free_check[i].serial)) {
            free_stats.early++;
            debugf("TEXFREE,early,%p,serial=%lu\n", (void *)s, (unsigned long)free_check[i].serial);
        }
        pal_colors = free_check[i].pal_colors;
        free_check[i].sprite = NULL;
        break;
    }
    free_stats.done++;
    surface_t px = sprite_get_pixels(s);
    poison(s, px.buffer, px.stride * px.height);
    // Every mip level too (a chain is loaded whole, Phase 3 S11b): a frame
    // drawing a minified level would show the magenta as well
    for (int k = 1; k < sprite_get_lod_count(s); k++) {
        surface_t lod = sprite_get_lod_pixels(s, k);
        if (lod.buffer) poison(s, lod.buffer, lod.stride * lod.height);
    }
    uint16_t *pal = sprite_get_palette(s);
    if (pal && pal_colors > 0) poison(s, pal, pal_colors * (int)sizeof(uint16_t));
}
#endif

static void sprite_free_after_rdp(void *arg) {
#ifndef NDEBUG
    free_check_release(arg);
#endif
    sprite_free(arg);
}

void texture_free_stats(TextureFreeStats *out) {
#ifndef NDEBUG
    *out = free_stats;
#else
    memset(out, 0, sizeof(*out));
#endif
}

static void free_slot(int slot) {
    sprite_t *s = slots[slot].sprite;
    // A palette animated on the slot goes first: it may restore the sprite's
    // own colours (texture_palette.c)
    if (s && texture_slot_freed_hook) texture_slot_freed_hook(slot);
    if (s) {
#ifndef NDEBUG
        free_check_request(s, slots[slot].tmem.pal_colors);
#endif
        engine_call_after_rdp(sprite_free_after_rdp, s);
    }
    memset(&slots[slot], 0, sizeof(slots[slot]));
    tex_part[slot] = (TexPart){.parts = false};
    tmem_drop_key(&tmem_rdp, slot);      // its TMEM copy (or parts) no longer its texture
}

// --- For texture_fx.c (texture_internal.h, Phase 3 S11b) ---

const TexSlot *texture_slot_entry(int slot) {
    return texture_slot_valid(slot) && slots[slot].sprite ? &slots[slot] : NULL;
}

bool texture_slot_chain(int slot, TmemChain *out) {
    const TexSlot *ts = texture_slot_entry(slot);
    if (ts && ts->levels) return sprite_chain(ts->sprite, (tex_format_t)ts->fmt, out);
    uint16_t w = ts ? ts->width : 0, h = ts ? ts->height : 0;
    return tmem_chain_layout(out, 1, &w, &h, ts ? TEX_FORMAT_BITDEPTH((tex_format_t)ts->fmt) : 16);
}

void texture_cleanup(void) {
    for (int i = 0; i < TEX_MAX_SLOTS; i++) free_slot(i);
    slot_count = 0;
    tmem_drop_all(&tmem_rdp);
}

// A sheet (Phase 3 S7b) may be larger than TMEM: it is bound a part at a time
static bool load_slot(int slot, const char *path, bool sheet) {
    assert(slot >= 0 && slot < TEX_MAX_SLOTS);
    free_slot(slot);                      // free the existing sprite, if any
    sprite_t *s = sprite_load(path);
    if (!s) {
        debugf("Failed to load texture: %s\n", path);
        update_slot_count();
        return false;
    }
    assertf(sheet || sprite_fits_tmem(s), "Sprite %s too large for TMEM", path);
    slots[slot].sprite = s;
    if (!describe(&slots[slot], slot, sheet)) {
        free_slot(slot);                  // never bound: the deferred free costs nothing
        update_slot_count();
        return false;
    }
    debugf("Loaded texture slot %d: %s (%dx%d %s)\n", slot, path, s->width, s->height,
           tex_format_name(sprite_get_format(s)));
    // Track highest slot in use
    if (slot >= slot_count) slot_count = slot + 1;
    return true;
}

bool texture_load_slot(int slot, const char *path) {
    return load_slot(slot, path, false);
}

void texture_free_slot(int slot) {
    assert(slot >= 0 && slot < TEX_MAX_SLOTS);
    free_slot(slot);
    update_slot_count();
}

bool texture_slot_loaded(int slot) {
    if (slot < 0 || slot >= TEX_MAX_SLOTS) return false;
    return slots[slot].sprite != NULL;
}

uint32_t texture_slots_taken(void) {
    uint32_t taken = 0;
    for (int i = 0; i < slot_count; i++)
        if (slots[i].sprite) taken |= 1u << i;
    return taken;
}

static int load_range(const char *path, int lo, int hi, bool sheet) {
    if (!path) {
        ENGINE_LOG("texture_load: no path (slots %d..%d): TEX_SLOT_NONE\n", lo, hi);
        return TEX_SLOT_NONE;
    }
    int slot = texture_slot_pick(texture_slots_taken(), lo, hi);
    if (slot == TEX_SLOT_NONE) {
        // A full range is a state a game may reach (one texture too many for
        // the slots it set aside): the caller gets the failure, logged once
        static bool logged_full, logged_range;
        bool range_ok = lo >= 0 && hi < TEX_MAX_SLOTS && lo <= hi;
        if (range_ok && !logged_full) {
            logged_full = true;
            ENGINE_LOG("texture_load: no free slot in %d..%d (TEX_MAX_SLOTS = %d) for %s: TEX_SLOT_NONE "
                       "(logged once)\n", lo, hi, TEX_MAX_SLOTS, path);
        } else if (!range_ok && !logged_range) {
            logged_range = true;
            ENGINE_LOG("texture_load: slots %d..%d are not a range within 0..%d (TEX_MAX_SLOTS = %d) for %s: "
                       "TEX_SLOT_NONE (logged once)\n", lo, hi, TEX_MAX_SLOTS - 1, TEX_MAX_SLOTS, path);
        }
        return TEX_SLOT_NONE;
    }
    return load_slot(slot, path, sheet) ? slot : TEX_SLOT_NONE;
}

int texture_load(const char *path, int lo, int hi) {
    return load_range(path, lo, hi, false);
}

int texture_load_sheet(const char *path, int lo, int hi) {
    return load_range(path, lo, hi, true);
}

bool texture_slot_size(int slot, int *w, int *h) {
    const sprite_t *s = texture_slot_valid(slot) ? slots[slot].sprite : NULL;
    if (w) *w = s ? s->width : 0;
    if (h) *h = s ? s->height : 0;
    return s != NULL;
}

int texture_slot_format(int slot) {
    return texture_slot_valid(slot) && slots[slot].sprite ? slots[slot].fmt : FMT_NONE;
}

bool texture_slot_parts(int slot) {
    return texture_slot_valid(slot) && slots[slot].sprite && tex_part[slot].parts;
}

void texture_select_part(int slot, int s0, int t0, int s1, int t1) {
    if (!texture_slot_valid(slot)) return;
    assertf(!slots[slot].sprite || (s0 >= 0 && t0 >= 0 && s0 < s1 && t0 < t1 && s1 <= slots[slot].sprite->width &&
            t1 <= slots[slot].sprite->height && (TEX_FORMAT_BITDEPTH((tex_format_t)slots[slot].fmt) != 4 || !(s0 & 1))),
            "texture_select_part: slot %d, %d,%d-%d,%d is not a part of its %dx%d sprite (a 4-bit one starts at an "
            "even texel)", slot, s0, t0, s1, t1, slots[slot].sprite->width, slots[slot].sprite->height);
    tex_part[slot].rect = (TmemRect){(uint16_t)s0, (uint16_t)t0, (uint16_t)s1, (uint16_t)t1};
}

// A mesh's key for the draw order: the slot of its first group (in group
// order, whatever the view culls) that has triangles and a textured
// material. A mesh with several textures (the cube: one per face) is ordered
// by that one alone; its others do not count. A material with effects (Phase
// 3 S11b) counts by its base texture's slot.
static int16_t mesh_key(const Mesh *m) {
    const MeshDraw *d = m ? m->draw : NULL;
    if (!d) return TMEM_KEY_NONE;
    for (int g = 0; g < d->group_count; g++) {
        const Material *mat = &d->materials[d->groups[g].material_index];
        int slot = mat->texture_slot;
        if (mat->flags & MATERIAL_FX) slot = mesh_material_slot(m, d->groups[g].material_index);
        if (d->groups[g].index_count > 0 && mat->type == MATERIAL_TEXTURED && slot >= 0)
            return (int16_t)slot;
    }
    return TMEM_KEY_NONE;
}

void texture_order_table(void *table, int n, int stride, int mesh_offset) {
    enum { MAX_ORDERED = 255 };
    assertf(n >= 0 && n <= MAX_ORDERED && stride > 0 && stride <= TMEM_ORDER_MAX_STRIDE &&
            mesh_offset >= 0 && mesh_offset + (int)sizeof(const Mesh *) <= stride,
            "texture_order_table: %d entries of %d bytes", n, stride);
    if (n < 2 || n > MAX_ORDERED || stride > TMEM_ORDER_MAX_STRIDE) return;
    const uint8_t *base = table;
    int16_t keys[MAX_ORDERED];
    uint8_t order[MAX_ORDERED];
    for (int i = 0; i < n; i++) {
        const Mesh *m;
        memcpy(&m, base + i * stride + mesh_offset, sizeof(m));
        keys[i] = mesh_key(m);
    }
    tmem_order(&tmem_rdp, keys, n, order);
    tmem_apply_order(table, n, stride, order);
}

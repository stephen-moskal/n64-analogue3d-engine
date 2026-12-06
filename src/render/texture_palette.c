#include "texture_palette.h"
#include "texture.h"
#include "texture_internal.h"
#include "material_fx.h"
#include "tmem.h"
#include <malloc.h>
#include <string.h>
#include "../engine/engine.h"
#include "../engine/frame_queue.h"
#include "../debug/engine_debug.h"

// Palette operations shown on textures (texture_palette.h). Cold code:
// operations and texture_palette_update() run in update code, never per
// triangle; the binds read the buffer written here through
// texture_slot_palette() (texture.c), on a load only.

// A slot's animated palette. One allocation holds its colours: the base,
// then the ring (a buffer per frame in flight and the one recording), or for
// a slot written in place the source's copy and a scratch buffer.
typedef struct {
    PaletteAnim anim;
    uint16_t   *mem;
    uint16_t   *ring;           // TEXTURE_PALETTE_RING buffers of `stride` entries; NULL: in place
    uint16_t   *scratch;        // in place: the output before it is copied into the sprite
    uint16_t   *target;         // in place: the sprite's palette
    uint16_t    stride;         // entries per buffer (whole 16-byte cache lines)
    PaletteRing ring_state;     // which buffer the loads read, and when each was shown (palette.h)
#ifndef NDEBUG
    uint32_t    retired_serial[TEXTURE_PALETTE_RING];   // the frame queue's serial when each stopped being shown
#endif
    uint32_t    heap;
} SlotPalette;
_Static_assert(TEXTURE_PALETTE_RING <= PALETTE_RING_MAX, "the ring's arithmetic (palette.h) holds this many buffers");

static SlotPalette *slot_pal[TEX_MAX_SLOTS];
// The ring buffer each slot's loads read (texture_slot_palette(), through
// texture_published_palettes): NULL for the sprite's own
static const uint16_t *published[TEX_MAX_SLOTS];
static uint32_t refused;                // slots whose texture_palette() failed since they were loaded (bit per slot)
static TexturePaletteStats pstats;
static PaletteFrameClock frame_clock;   // the frames observed by the updates (palette.h)

static int stride_of(int colors) { return (colors + 7) & ~7; }

// The output into the sprite's palette: computed apart, then copied and
// written back in one go, so the window in which the RDP could read a mix
// is a copy of `colors` entries long
static void write_in_place(PaletteAnim *a, uint16_t *scratch, uint16_t *target, uint64_t now) {
    palette_anim_compute(a, now, scratch);
    memcpy(target, scratch, a->colors * sizeof(uint16_t));
    data_cache_hit_writeback(target, a->colors * sizeof(uint16_t));
    pstats.written++;
    pstats.in_place++;
}

// Into the ring buffer palette_ring_write() chooses for this epoch (frame):
// the shown one again within the frame it was written in (the frame
// recording, if any, reads it when the RDP runs, whole), else the next one.
// A buffer comes back only after TEXTURE_PALETTE_RING - 1 = ENGINE_FB_COUNT
// further frames, by which time the RDP has finished every frame that read
// it: a frame in flight holds a framebuffer
static void publish(int slot, SlotPalette *sp, uint64_t now, uint32_t epoch) {
    if (!sp->ring) {
        write_in_place(&sp->anim, sp->scratch, sp->target, now);
        return;
    }
    const int was = sp->ring_state.shown;
    uint32_t age;
    const int b = palette_ring_write(&sp->ring_state, TEXTURE_PALETTE_RING, epoch, &age);
    if (b == was) {
        pstats.rewrites++;
    } else {
#ifndef NDEBUG
        // The check, both halves: the frames counted by the updates (also with
        // the frame queue off) since the buffer was last shown must cover the
        // frames in flight, and with the queue on every frame recorded with it
        // ran on the RSP (the RDP may still draw the last one)
        if (was >= 0) sp->retired_serial[was] = engine_frame_serial();
        if ((age != UINT32_MAX && age < ENGINE_FB_COUNT) ||
            (sp->retired_serial[b] && !engine_frames_ran(sp->retired_serial[b]))) {
            pstats.early++;
            debugf("TEXPAL,early,slot=%d,buffer=%d,frames_since=%lu,serial=%lu\n", slot, b, (unsigned long)age,
                   (unsigned long)sp->retired_serial[b]);
        }
#endif
    }
    uint16_t *dst = sp->ring + b * sp->stride;
    palette_anim_compute(&sp->anim, now, dst);
    data_cache_hit_writeback(dst, sp->anim.colors * sizeof(uint16_t));
    published[slot] = dst;
    // The owner's copy holds the old colours: the next bind loads again
    tmem_drop_key(&tmem_rdp, slot);
    pstats.written++;
}

// The slot's state goes: the buffers once the RDP is past every frame that
// may read them (engine_call_after_rdp: the same deferral as the slot's
// sprite), the sprite's colours restored when it stays loaded
static void drop(int slot, bool restore) {
    SlotPalette *sp = slot_pal[slot];
    if (!sp) return;
    slot_pal[slot] = NULL;
    if (sp->ring) {
        published[slot] = NULL;
        tmem_drop_key(&tmem_rdp, slot);
        engine_call_after_rdp(free, sp->mem);
    } else {
        // In place: the RDP reads only the sprite's palette, never this memory
        if (restore) {
            memcpy(sp->target, sp->anim.source, sp->anim.colors * sizeof(uint16_t));
            data_cache_hit_writeback(sp->target, sp->anim.colors * sizeof(uint16_t));
        }
        free(sp->mem);
    }
    pstats.slots--;
    pstats.heap_bytes -= sp->heap;
    free(sp);
}

// texture.c, when a slot is freed or loaded over: its sprite goes too, and
// a texture loaded there next may be animated again
static void slot_freed(int slot) {
    drop(slot, false);
    refused &= ~(1u << slot);
}

void texture_palette_release(int slot) {
    if (texture_slot_valid(slot)) drop(slot, true);
}

static void update(bool engine_tick) {
    // Every call observes the frame, so that the epochs count frames also
    // while no palette is due
    const uint32_t epoch = palette_frame_observe(&frame_clock, engine_frames_submitted,
                                                 (uintptr_t)engine_framebuffer_inline(), engine_tick);
    if (!pstats.slots) return;
    const uint64_t now = material_fx_time();
    for (int s = 0; s < TEX_MAX_SLOTS; s++) {
        SlotPalette *sp = slot_pal[s];
        if (sp && palette_anim_due(&sp->anim, now)) publish(s, sp, now, epoch);
    }
}

void texture_palette_update(void) {
    update(false);
}

// scene_update(), once per frame after on_update (texture_frame_hook)
static void engine_update(void) {
    update(true);
}

// A refusal is logged once per slot and load, and not tried again until the
// slot holds another texture (texture_palette() may be called every frame)
static PaletteAnim *refuse(int slot, const char *why, int a, int b) {
    if (!(refused & (1u << slot))) {
        refused |= 1u << slot;
        ENGINE_LOG("texture_palette: slot %d: ", slot);
        ENGINE_LOG(why, a, b);
        ENGINE_LOG(": NULL (logged once while the slot holds this texture)\n");
    }
    (void)why; (void)a; (void)b;
    return NULL;
}

PaletteAnim *texture_palette(int slot) {
    if (!texture_slot_valid(slot)) return NULL;
    if (slot_pal[slot]) return &slot_pal[slot]->anim;
    // The slot's frees reach this module from now on (refusals are forgotten
    // with the texture), the engine updates the palettes every frame, and
    // the loads read what this module publishes
    texture_slot_freed_hook = slot_freed;
    texture_frame_hook = engine_update;
    texture_published_palettes = published;
    if (refused & (1u << slot)) return NULL;
    const TexSlot *ts = texture_slot_entry(slot);
    uint16_t *own = ts && ts->tmem.pal_colors ? sprite_get_palette(ts->sprite) : NULL;
    if (!own) return refuse(slot, "holds no colour-indexed texture", 0, 0);
    const int colors = ts->tmem.pal_colors;
    const int stride = stride_of(colors);
    // libdragon's sprite upload reads the sprite's own palette at every bind:
    // such a slot is written in place (texture_palette.h)
    const bool in_place = texture_slot_unplanned(slot);
    const int buffers = in_place ? 3 : 1 + TEXTURE_PALETTE_RING;
    SlotPalette *sp = calloc(1, sizeof(*sp));
    uint16_t *mem = memalign(16, (size_t)buffers * stride * sizeof(uint16_t));
    if (!sp || !mem) {
        free(sp);
        free(mem);
        return refuse(slot, "no heap for %d buffers of %d colours", buffers, colors);
    }
    sp->mem = mem;
    sp->stride = (uint16_t)stride;
    palette_ring_init(&sp->ring_state);
    sp->heap = (uint32_t)(sizeof(*sp) + (size_t)buffers * stride * sizeof(uint16_t));
    if (in_place) {
        // The source is a copy: the sprite's palette is the output
        memcpy(mem, own, colors * sizeof(uint16_t));
        sp->scratch = mem + 2 * stride;
        sp->target = own;
        palette_anim_init(&sp->anim, mem, mem + stride, colors);
    } else {
        sp->ring = mem + stride;
        palette_anim_init(&sp->anim, own, mem, colors);
    }
    slot_pal[slot] = sp;
    pstats.slots++;
    pstats.heap_bytes += sp->heap;
    debugf("texture_palette: slot %d, %d colours, %s, %lu bytes of heap\n", slot, colors,
           in_place ? "written in place (the sprite is loaded whole by libdragon)" : "ring", (unsigned long)sp->heap);
    return &sp->anim;
}

void texture_palette_stats(TexturePaletteStats *out) {
    *out = pstats;
}


// --- A sprite's own palette, in place ---

typedef struct {
    PaletteAnim anim;           // first: the PaletteAnim * handed out is this struct
    uint16_t   *target;         // the sprite's palette
    uint16_t   *mem;            // the source's copy, the base, the scratch buffer
    uint16_t   *scratch;
} SpritePalette;

// Palette entries the sprite's texels use, every level: the highest index + 1
// (texture.c counts a slot's the same way; libdragon's own count is a
// preview API)
static int sprite_colors(sprite_t *s) {
    tex_format_t fmt = sprite_get_format(s);
    int top = -1;
    int levels = sprite_get_lod_count(s);
    for (int k = 0; k < (levels > 0 ? levels : 1); k++) {
        surface_t surf = k ? sprite_get_lod_pixels(s, k) : sprite_get_pixels(s);
        if (!surf.buffer) continue;
        for (int y = 0; y < surf.height; y++) {
            const uint8_t *row = (const uint8_t *)surf.buffer + y * surf.stride;
            for (int x = 0; x < surf.width; x++) {
                int i = fmt == FMT_CI8 ? row[x] : (x & 1) ? (row[x >> 1] & 15) : (row[x >> 1] >> 4);
                if (i > top) top = i;
            }
        }
    }
    return top + 1;
}

PaletteAnim *sprite_palette_create(sprite_t *sprite) {
    tex_format_t fmt = sprite ? sprite_get_format(sprite) : FMT_NONE;
    uint16_t *own = (fmt == FMT_CI4 || fmt == FMT_CI8) ? sprite_get_palette(sprite) : NULL;
    if (!own) {
        ENGINE_LOG("sprite_palette_create: not a colour-indexed sprite with a palette: NULL\n");
        return NULL;
    }
    const int colors = sprite_colors(sprite);
    const int stride = stride_of(colors);
    SpritePalette *sp = calloc(1, sizeof(*sp));
    uint16_t *mem = malloc((size_t)3 * stride * sizeof(uint16_t));
    if (!sp || !mem || colors < 1) {
        free(sp);
        free(mem);
        ENGINE_LOG("sprite_palette_create: no heap for %d colours: NULL\n", colors);
        return NULL;
    }
    memcpy(mem, own, colors * sizeof(uint16_t));
    sp->target = own;
    sp->mem = mem;
    sp->scratch = mem + 2 * stride;
    palette_anim_init(&sp->anim, mem, mem + stride, colors);
    return &sp->anim;
}

void sprite_palette_update(PaletteAnim *anim) {
    if (!anim) return;
    SpritePalette *sp = (SpritePalette *)anim;
    const uint64_t now = material_fx_time();
    if (palette_anim_due(anim, now)) write_in_place(anim, sp->scratch, sp->target, now);
}

void sprite_palette_free(PaletteAnim *anim) {
    if (!anim) return;
    SpritePalette *sp = (SpritePalette *)anim;
    memcpy(sp->target, anim->source, anim->colors * sizeof(uint16_t));
    data_cache_hit_writeback(sp->target, anim->colors * sizeof(uint16_t));
    free(sp->mem);
    free(sp);
}

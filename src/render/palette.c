#include "palette.h"
#include <string.h>

// Palette operations, the pure half (palette.h). Host-tested in test_palette.c.

// The clock (material_fx.h): 2^32 units a second
#define TIME_SHIFT 32

// rate x time in sixteenths of an entry, from whole seconds and the fraction
// apart, so no product passes 2^47 whatever the time: rate * seconds is an
// integer count of sixteenths, the fraction's part is floored by the
// arithmetic shift (also for a negative rate). Then entries, floored, taken
// modulo the range.
int palette_cycle_offset(int16_t rate, uint64_t time, int count) {
    if (count < 2 || rate == 0) return 0;
    const int64_t secs = (int64_t)(time >> TIME_SHIFT);
    const int64_t frac = (int64_t)(time & 0xFFFFFFFFu);
    const int64_t sixteenths = (int64_t)rate * secs + (((int64_t)rate * frac) >> TIME_SHIFT);
    int64_t entries = sixteenths >> 4;                  // PALETTE_RATE_ONE: floors for negatives too
    int64_t m = entries % count;
    return (int)(m < 0 ? m + count : m);
}

void palette_rotate(uint16_t *dst, const uint16_t *src, int first, int count, int offset) {
    for (int i = 0; i < count; i++) {
        int j = i + offset;
        if (j >= count) j -= count;
        dst[first + j] = src[first + i];
    }
}

uint16_t palette_tint_color(uint16_t c, uint16_t toward, int amount) {
    if (amount <= 0) return c;
    if (amount > PALETTE_TINT_FULL) amount = PALETTE_TINT_FULL;
    uint16_t out = c & 1u;                              // the alpha bit stays
    for (int shift = 1; shift <= 11; shift += 5) {
        int a = (c >> shift) & 31, b = (toward >> shift) & 31;
        int v = a + ((b - a) * amount + (b >= a ? 127 : -127)) / PALETTE_TINT_FULL;
        out |= (uint16_t)(v << shift);
    }
    return out;
}

void palette_anim_init(PaletteAnim *a, const uint16_t *source, uint16_t *base, int colors) {
    memset(a, 0, sizeof(*a));
    if (colors < 1) colors = 1;
    if (colors > PALETTE_MAX_COLORS) colors = PALETTE_MAX_COLORS;
    a->source = source;
    a->base = base;
    a->colors = (uint16_t)colors;
    memcpy(base, source, (size_t)colors * sizeof(uint16_t));
}

bool palette_anim_swap(PaletteAnim *a, const uint16_t *colors, int count) {
    if (!colors) {
        colors = a->source;
        count = a->colors;
    }
    if (count > a->colors) count = a->colors;
    if (count <= 0) return false;
    memcpy(a->base, colors, (size_t)count * sizeof(uint16_t));
    a->changes++;
    return true;
}

bool palette_anim_set(PaletteAnim *a, int index, uint16_t rgba16) {
    if (index < 0 || index >= a->colors) return false;
    a->base[index] = rgba16;
    a->changes++;
    return true;
}

bool palette_anim_cycle(PaletteAnim *a, int first, int count, int16_t rate) {
    int at = -1, free_at = -1;
    for (int c = 0; c < PALETTE_MAX_CYCLES; c++) {
        if (a->cycle[c].count && a->cycle[c].first == first) at = c;
        else if (!a->cycle[c].count && free_at < 0) free_at = c;
    }
    if (count == 0) {                                   // removes the cycle starting at `first`
        if (at < 0) return false;
        a->cycle[at].count = 0;
        a->changes++;
        return true;
    }
    if (first < 0 || count < 2 || first + count > a->colors) return false;
    for (int c = 0; c < PALETTE_MAX_CYCLES; c++) {
        const PaletteCycle *o = &a->cycle[c];
        if (c != at && o->count && first < o->first + o->count && o->first < first + count) return false;
    }
    if (at < 0) at = free_at;
    if (at < 0) return false;
    a->cycle[at] = (PaletteCycle){ .first = (uint16_t)first, .count = (uint16_t)count, .rate = rate, .shown = 0 };
    a->changes++;
    return true;
}

void palette_anim_tint(PaletteAnim *a, uint16_t toward, int amount) {
    if (amount < 0) amount = 0;
    if (amount > PALETTE_TINT_FULL) amount = PALETTE_TINT_FULL;
    if (a->tint == toward && a->tint_amount == amount) return;
    a->tint = toward;
    a->tint_amount = (uint8_t)amount;
    a->changes++;
}

void palette_anim_reset(PaletteAnim *a) {
    memcpy(a->base, a->source, (size_t)a->colors * sizeof(uint16_t));
    memset(a->cycle, 0, sizeof(a->cycle));
    a->tint = 0;
    a->tint_amount = 0;
    a->changes++;
}

bool palette_anim_due(const PaletteAnim *a, uint64_t time) {
    if (!a->computed_once || a->changes != a->computed) return true;
    for (int c = 0; c < PALETTE_MAX_CYCLES; c++) {
        const PaletteCycle *cy = &a->cycle[c];
        if (cy->count && palette_cycle_offset(cy->rate, time, cy->count) != cy->shown) return true;
    }
    return false;
}

void palette_anim_compute(PaletteAnim *a, uint64_t time, uint16_t *out) {
    memcpy(out, a->base, (size_t)a->colors * sizeof(uint16_t));
    for (int c = 0; c < PALETTE_MAX_CYCLES; c++) {
        PaletteCycle *cy = &a->cycle[c];
        if (!cy->count) continue;
        cy->shown = (int16_t)palette_cycle_offset(cy->rate, time, cy->count);
        if (cy->shown) palette_rotate(out, a->base, cy->first, cy->count, cy->shown);
    }
    if (a->tint_amount)
        for (int i = 0; i < a->colors; i++) out[i] = palette_tint_color(out[i], a->tint, a->tint_amount);
    a->computed = a->changes;
    a->computed_once = true;
}

uint32_t palette_frame_observe(PaletteFrameClock *c, uint32_t frames, uintptr_t fb, bool engine_tick) {
    const bool same = c->epoch && c->frames == frames && c->fb == fb;
    // The engine ticks once a frame: after a tick of its own, the same two
    // values mean frames have passed (the queue off, the framebuffer back);
    // after a call of the game's, the same frame
    if (!same || (engine_tick && c->by_engine)) c->epoch++;
    c->frames = frames;
    c->fb = fb;
    c->by_engine = engine_tick;
    return c->epoch;
}

void palette_ring_init(PaletteRing *r) {
    memset(r, 0, sizeof(*r));
    r->shown = -1;
}

int palette_ring_write(PaletteRing *r, int depth, uint32_t epoch, uint32_t *age) {
    if (depth < 2) depth = 2;
    if (depth > PALETTE_RING_MAX) depth = PALETTE_RING_MAX;
    if (r->shown >= 0 && r->written == epoch) {
        *age = 0;
        return r->shown;
    }
    int b = 0;
    if (r->shown >= 0) {
        r->retired[r->shown] = epoch;
        b = (r->shown + 1) % depth;
    }
    *age = r->retired[b] ? epoch - r->retired[b] : UINT32_MAX;
    r->shown = (int8_t)b;
    r->written = epoch;
    return b;
}

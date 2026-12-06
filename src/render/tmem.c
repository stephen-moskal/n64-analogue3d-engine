#include "tmem.h"
#include <assert.h>
#include <string.h>

// The TMEM owner's planning (tmem.h). Pure: host-tested in test_tmem.c.

// Empty from the first instruction: a zeroed Tmem would hold sixteen
// entries of key 0 (slot 0) and claim TILE0 describes slot 0
Tmem tmem_rdp = {
    .key  = { [0 ... TMEM_MAX_ENTRIES - 1] = TMEM_KEY_NONE },
    .tile = TMEM_KEY_NONE,
};

void tmem_invalidate(void) {
    tmem_drop_all(&tmem_rdp);
}

void tmem_reset(Tmem *t) {
    memset(t, 0, sizeof(*t));
    for (int e = 0; e < TMEM_MAX_ENTRIES; e++) t->key[e] = TMEM_KEY_NONE;
    t->tile = TMEM_KEY_NONE;
}

static int blocks_of(int bytes) {
    return (bytes + TMEM_BLOCK - 1) / TMEM_BLOCK;
}

// Palette blocks: 16 entries each. A split texture (RGBA32) has none: its
// upper-half blocks mirror its texels (TmemTexture.split)
static int pal_blocks_of(const TmemTexture *tex) {
    return (tex->pal_colors + 15) / 16;
}

bool tmem_fits(const TmemTexture *tex) {
    int need = blocks_of(tex->bytes);
    int pneed = pal_blocks_of(tex);
    if (need <= 0) return false;
    if (tex->split) return need <= TMEM_PAL_BLOCK0 && pneed == 0;
    if (pneed == 0) return need <= TMEM_BLOCKS;
    // Texels in the lower half; a CI4 palette is one block anywhere in the
    // upper half, a CI8 one starts at palette 0
    return need <= TMEM_PAL_BLOCK0 && pneed <= TMEM_BLOCKS - TMEM_PAL_BLOCK0 &&
           (pneed == 1 || tex->pal_fixed);
}

static int find(const Tmem *t, int key) {
    for (int e = 0; e < TMEM_MAX_ENTRIES; e++)
        if (t->key[e] == key) return e;
    return -1;
}

bool tmem_resident(const Tmem *t, int key) {
    return key != TMEM_KEY_NONE && find(t, key) >= 0;
}

int tmem_resident_count(const Tmem *t) {
    int n = 0;
    for (int e = 0; e < TMEM_MAX_ENTRIES; e++) n += t->key[e] != TMEM_KEY_NONE;
    return n;
}

static void drop_entry(Tmem *t, int e) {
    if (t->tile == t->key[e]) t->tile = TMEM_KEY_NONE;
    t->key[e] = TMEM_KEY_NONE;
}

// Every entry of the key: tmem_bind() never creates a second one (it adds an
// entry only after find() missed), but a Tmem that was zeroed instead of
// reset holds sixteen of key 0. The key's parts go with it.
void tmem_drop_key(Tmem *t, int key) {
    const int part = key | TMEM_KEY_PART;
    for (int e = 0; e < TMEM_MAX_ENTRIES; e++)
        if (t->key[e] == key || t->key[e] == part) drop_entry(t, e);
    // An effect's tiles may describe the key's texture (Phase 3 S11b): forgotten too
    if (t->tile == key || t->tile == part || t->tile == TMEM_KEY_EFFECT) t->tile = TMEM_KEY_NONE;
}

static bool same_rect(TmemRect a, TmemRect b) {
    return a.s0 == b.s0 && a.t0 == b.t0 && a.s1 == b.s1 && a.t1 == b.t1;
}

// A part's entry: its key (TMEM_KEY_PART set) and its rectangle
static int find_part(const Tmem *t, int key, TmemRect rect) {
    for (int e = 0; e < TMEM_MAX_ENTRIES; e++)
        if (t->key[e] == key && same_rect(t->part[e], rect)) return e;
    return -1;
}

bool tmem_resident_part(const Tmem *t, int key, TmemRect rect) {
    return key >= 0 && key < TMEM_KEY_PART && find_part(t, key | TMEM_KEY_PART, rect) >= 0;
}

static bool overlaps(int a0, int an, int b0, int bn) {
    return an > 0 && bn > 0 && a0 < b0 + bn && b0 < a0 + an;
}

void tmem_drop_range(Tmem *t, int addr, int bytes) {
    if (bytes > 0) {
        // Whole blocks: a partly overwritten block is gone
        int b0 = addr / TMEM_BLOCK;
        int bn = (addr + bytes + TMEM_BLOCK - 1) / TMEM_BLOCK - b0;
        for (int e = 0; e < TMEM_MAX_ENTRIES; e++) {
            if (t->key[e] == TMEM_KEY_NONE) continue;
            if (overlaps(t->first[e], t->count[e], b0, bn) ||
                overlaps(t->pal_first[e], t->pal_count[e], b0, bn))
                drop_entry(t, e);
        }
    }
    t->tile = TMEM_KEY_NONE;           // the client set the tiles it drew with
}

void tmem_drop_all(Tmem *t) {
    for (int e = 0; e < TMEM_MAX_ENTRIES; e++) t->key[e] = TMEM_KEY_NONE;
    t->tile = TMEM_KEY_NONE;
}

// What placing something on blocks [first, first + n) costs: the entries
// there (except those in `freed`, already chosen for eviction), the most
// recent bind among them (0: none, the block run is free), how many there
// are and how many blocks they hold there; `blocked` when one of them may not
// be evicted (Tmem.keep, a pair's first texture: Phase 3 S11b)
typedef struct {
    uint32_t newest;
    int      count;
    int      used;
    uint32_t victims;                  // entry mask
    bool     blocked;
} Cost;

static Cost cost_of(const Tmem *t, const int8_t *owner, int first, int n, uint32_t freed) {
    Cost c = {0, 0, 0, 0, false};
    for (int b = first; b < first + n; b++) {
        int e = owner[b];
        if (e < 0 || (freed & (1u << e))) continue;
        c.used++;
        if (!(c.victims & (1u << e))) c.count++;
        c.victims |= 1u << e;
        if (t->stamp[e] > c.newest) c.newest = t->stamp[e];
        if (t->keep & (1u << e)) c.blocked = true;
    }
    return c;
}

// Two block runs one texture takes (a split texture's halves): one cost
static void cost_add(Cost *a, const Cost *b) {
    if (b->newest > a->newest) a->newest = b->newest;
    a->count += b->count;
    a->used += b->used;
    a->victims |= b->victims;
    a->blocked |= b->blocked;
}

// place()'s answer when every placement would evict a kept entry
#define PLACE_FAILED TMEM_BYTES

// Least recently used first, then fewer textures evicted, then fewer blocks
// overwritten; on a tie the candidate found first stays
static bool cheaper(const Cost *a, const Cost *b) {
    if (a->victims == 0 || b->victims == 0) return a->victims == 0 && b->victims != 0;
    if (a->newest != b->newest) return a->newest < b->newest;
    if (a->count != b->count) return a->count < b->count;
    return a->used < b->used;
}

// A bind that misses: where the texture goes and what it evicts. Out of
// line, so a hit (mesh_draw, between triangle batches) runs a few
// instructions of cold code instead of this. Placements that would evict an
// entry of Tmem.keep are skipped; when none is left, nothing changes and the
// answer's addr is PLACE_FAILED (only with keep set: tmem_bind_pair()).
static __attribute__((noinline)) TmemBind place(Tmem *t, const TmemTexture *tex, uint32_t now) {
    assert(tex->key != TMEM_KEY_NONE && tmem_fits(tex));
    TmemBind r = {.load = true, .set_tile = false, .addr = 0, .palette = -1, .evicted = 0};
    const TmemBind failed = {.load = false, .set_tile = false, .addr = PLACE_FAILED, .palette = -1, .evicted = 0};

    // Which entry holds each block now
    int8_t owner[TMEM_BLOCKS];
    memset(owner, -1, sizeof(owner));
    for (int i = 0; i < TMEM_MAX_ENTRIES; i++) {
        if (t->key[i] == TMEM_KEY_NONE) continue;
        for (int b = 0; b < t->count[i]; b++) owner[t->first[i] + b] = (int8_t)i;
        for (int b = 0; b < t->pal_count[i]; b++) owner[t->pal_first[i] + b] = (int8_t)i;
    }

    // Texels: the cheapest run, first-fit from the bottom; runs of 512 bytes
    // or more start on 512-byte boundaries, so they leave whole CI4 slots
    const int need = blocks_of(tex->bytes);
    const int pneed = pal_blocks_of(tex);
    const int top = pneed || tex->split ? TMEM_PAL_BLOCK0 : TMEM_BLOCKS;
    const int step = need >= 4 ? 4 : 1;
    int at = -1;
    Cost best = {0, 0, 0, 0, false};
    for (int s = 0; s + need <= top; s += step) {
        Cost c = cost_of(t, owner, s, need, 0);
        if (tex->split) {                  // RGBA32: the same blocks of the upper half too
            Cost upper = cost_of(t, owner, s + TMEM_PAL_BLOCK0, need, c.victims);
            cost_add(&c, &upper);
        }
        if (c.blocked) continue;
        if (at < 0 || cheaper(&c, &best)) { at = s; best = c; }
    }
    assert(at >= 0 || t->keep);
    if (at < 0) return failed;
    uint32_t victims = best.victims;

    // Palette: from the top, so palettes stay clear of the texels' first fit;
    // a block the texels' victims free costs nothing
    int pal_at = 0;
    if (pneed) {
        if (tex->pal_fixed) {
            pal_at = TMEM_PAL_BLOCK0;
            Cost c = cost_of(t, owner, pal_at, pneed, victims);
            if (c.blocked) return failed;
            victims |= c.victims;
        } else {
            Cost pbest = {0, 0, 0, 0, false};
            pal_at = -1;
            for (int p = TMEM_BLOCKS - pneed; p >= TMEM_PAL_BLOCK0; p--) {
                Cost c = cost_of(t, owner, p, pneed, victims);
                if (c.blocked) continue;
                if (pal_at < 0 || cheaper(&c, &pbest)) { pal_at = p; pbest = c; }
            }
            if (pal_at < 0) return failed;
            victims |= pbest.victims;
        }
    }

    // An entry for it: a free one once the victims are gone, else the least
    // recently used entry goes (more than TMEM_MAX_ENTRIES tiny textures; its
    // blocks are elsewhere), never a kept one
    if (!victims && find(t, TMEM_KEY_NONE) < 0) {
        int lru = -1;
        for (int i = 0; i < TMEM_MAX_ENTRIES; i++)
            if (!(t->keep & (1u << i)) && (lru < 0 || t->stamp[i] < t->stamp[lru])) lru = i;
        if (lru < 0) return failed;
        victims = 1u << lru;
    }

    for (int i = 0; i < TMEM_MAX_ENTRIES; i++) {
        if (victims & (1u << i)) {
            drop_entry(t, i);
            r.evicted++;
        }
    }
    int e = find(t, TMEM_KEY_NONE);
    assert(e >= 0);
    t->key[e] = tex->key;
    t->first[e] = (uint8_t)at;
    t->count[e] = (uint8_t)need;
    t->pal_first[e] = (uint8_t)(pneed ? pal_at : 0);
    t->pal_count[e] = (uint8_t)pneed;
    if (tex->split) {
        // The upper half's blocks as the entry's palette blocks: evicted and
        // dropped with it. A hit then answers palette = the texels' first
        // block, which the RGBA32 bind (texture_split.c) does not read
        t->pal_first[e] = (uint8_t)(at + TMEM_PAL_BLOCK0);
        t->pal_count[e] = (uint8_t)need;
    }
    t->stamp[e] = now;
    t->tile = tex->key;                // the load sets TILE0

    r.addr = (uint16_t)(at * TMEM_BLOCK);
    r.palette = pneed ? (int8_t)(pal_at - TMEM_PAL_BLOCK0) : -1;
    return r;
}

TmemBind tmem_bind(Tmem *t, const TmemTexture *tex) {
    assert(tex->key != TMEM_KEY_NONE);    // (a free entry's key)
    uint32_t now = ++t->clock;
    int e = find(t, tex->key);
    if (e < 0) return place(t, tex, now);
    t->stamp[e] = now;
    TmemBind r = {
        .load = false, .set_tile = t->tile != tex->key,
        .addr = (uint16_t)(t->first[e] * TMEM_BLOCK),
        .palette = t->pal_count[e] ? (int8_t)(t->pal_first[e] - TMEM_PAL_BLOCK0) : -1, .evicted = 0,
    };
    t->tile = tex->key;
    return r;
}

// Parts (Phase 3 S7b): the whole-texture path above is left as it was (it is
// linked at a fixed I-cache colour, the warm block); a part keeps the
// texture's key with TMEM_KEY_PART set, and which rectangle an entry holds
// and which one TILE0 describes are recorded beside it
TmemBind tmem_bind_part(Tmem *t, const TmemTexture *tex, TmemRect rect) {
    assert(tex->key >= 0 && tex->key < TMEM_KEY_PART);
    TmemTexture pt = *tex;
    pt.key = (int16_t)(tex->key | TMEM_KEY_PART);
    uint32_t now = ++t->clock;
    int e = find_part(t, pt.key, rect);
    if (e < 0) {
        TmemBind r = place(t, &pt, now);
        // place() stamped the new entry with this bind: the only one so stamped
        for (e = 0; e < TMEM_MAX_ENTRIES; e++)
            if (t->key[e] == pt.key && t->stamp[e] == now) break;
        assert(e < TMEM_MAX_ENTRIES);
        t->part[e] = rect;
        t->tile_part = (int8_t)e;
        return r;
    }
    t->stamp[e] = now;
    TmemBind r = {
        .load = false, .set_tile = t->tile != pt.key || t->tile_part != e,
        .addr = (uint16_t)(t->first[e] * TMEM_BLOCK),
        .palette = t->pal_count[e] ? (int8_t)(t->pal_first[e] - TMEM_PAL_BLOCK0) : -1, .evicted = 0,
    };
    t->tile = pt.key;
    t->tile_part = (int8_t)e;
    return r;
}

// --- Mip chains and pairs (Phase 3 S11b) ---

int tmem_pitch(int width, int bits) {
    if (bits == 4) width = (width + 1) & ~1;
    return (width * bits / 8 + 7) & ~7;
}

bool tmem_chain_layout(TmemChain *out, int levels, const uint16_t *width, const uint16_t *height, int bits) {
    memset(out, 0, sizeof(*out));
    if (levels < 1 || levels > TMEM_MAX_LEVELS || !(bits == 4 || bits == 8 || bits == 16)) return false;
    int at = 0;
    for (int k = 0; k < levels; k++) {
        if (width[k] == 0 || height[k] == 0) break;
        int pitch = tmem_pitch(width[k], bits);
        out->offset[k] = (uint16_t)at;
        out->pitch[k] = (uint16_t)pitch;
        out->width[k] = width[k];
        out->height[k] = height[k];
        at += pitch * height[k];
        if (at > TMEM_BYTES) break;
        if (k == levels - 1) {
            out->levels = (uint8_t)levels;
            out->bytes = (uint16_t)at;
            return true;
        }
    }
    memset(out, 0, sizeof(*out));
    return false;
}

// Both textures placed from an empty TMEM, a then b beside it: what
// tmem_bind_pair() falls back to, so what tmem_fits_pair() answers
static bool place_pair_fresh(Tmem *t, const TmemTexture *a, const TmemTexture *b, TmemBind *ra, TmemBind *rb) {
    tmem_drop_all(t);
    t->keep = 0;
    *ra = place(t, a, ++t->clock);
    t->keep = (uint16_t)(1u << find(t, a->key));
    *rb = place(t, b, ++t->clock);
    t->keep = 0;
    return rb->addr != PLACE_FAILED;
}

bool tmem_fits_pair(const TmemTexture *a, const TmemTexture *b) {
    if (a->key == TMEM_KEY_NONE || b->key == TMEM_KEY_NONE || !tmem_fits(a) || !tmem_fits(b)) return false;
    if (a->key == b->key) return true;
    Tmem scratch;
    tmem_reset(&scratch);
    TmemBind ra, rb;
    return place_pair_fresh(&scratch, a, b, &ra, &rb);
}

bool tmem_bind_pair(Tmem *t, const TmemTexture *a, const TmemTexture *b, TmemBind *ra, TmemBind *rb) {
    *ra = tmem_bind(t, a);
    if (b->key == a->key) {
        *rb = *ra;
        return true;
    }
    if (find(t, b->key) >= 0) {             // resident: a hit evicts nothing
        *rb = tmem_bind(t, b);
        return true;
    }
    if (!tmem_fits(b)) return false;
    t->keep = (uint16_t)(1u << find(t, a->key));
    *rb = place(t, b, ++t->clock);         // a failed placement changes nothing
    t->keep = 0;
    if (rb->addr != PLACE_FAILED) return true;
    // a sits where b cannot go beside it: both again, from the bottom, unless
    // the two never fit together (then a stays bound alone)
    if (!tmem_fits_pair(a, b)) return false;
    bool ok = place_pair_fresh(t, a, b, ra, rb);
    assert(ok);
    return ok;
}

void tmem_order(const Tmem *t, const int16_t *keys, int n, uint8_t *order) {
    assert(n >= 0 && n <= 255);
    bool placed[256];
    memset(placed, 0, (size_t)n);
    int k = 0;

    // Place every draw of the key keys[i] (from draw i on, in order)
    #define PLACE_GROUP(i) do {                                              \
        for (int j_ = (i); j_ < n; j_++)                                     \
            if (!placed[j_] && keys[j_] == keys[i]) { placed[j_] = true; order[k++] = (uint8_t)j_; } \
    } while (0)

    for (int i = 0; i < n; i++)                        // no texture: TMEM is not involved
        if (keys[i] == TMEM_KEY_NONE) { placed[i] = true; order[k++] = (uint8_t)i; }
    for (int i = 0; i < n; i++)                        // the texture TILE0 describes
        if (!placed[i] && keys[i] == t->tile) PLACE_GROUP(i);
    for (int i = 0; i < n; i++)                        // the other resident ones
        if (!placed[i] && tmem_resident(t, keys[i])) PLACE_GROUP(i);
    for (int i = 0; i < n; i++)                        // the rest, grouped
        if (!placed[i]) PLACE_GROUP(i);
    #undef PLACE_GROUP
    assert(k == n);
}

void tmem_apply_order(void *table, int n, int stride, const uint8_t *order) {
    assert(n >= 0 && n <= 255 && stride > 0 && stride <= TMEM_ORDER_MAX_STRIDE);
    if (n < 2 || n > 255 || stride <= 0 || stride > TMEM_ORDER_MAX_STRIDE) return;
    uint8_t *base = table;
    // Entry i takes entry order[i], in place: each cycle of the permutation
    // through one spare entry
    uint8_t spare[TMEM_ORDER_MAX_STRIDE] __attribute__((aligned(16)));
    bool done[255];
    memset(done, 0, (size_t)n);
    for (int i = 0; i < n; i++) {
        if (done[i] || order[i] == i) continue;
        memcpy(spare, base + i * stride, (size_t)stride);
        int j = i;
        while (order[j] != i) {
            memcpy(base + j * stride, base + order[j] * stride, (size_t)stride);
            done[j] = true;
            j = order[j];
        }
        memcpy(base + j * stride, spare, (size_t)stride);
        done[j] = true;
    }
}

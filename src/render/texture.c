#include "texture.h"
#include "tmem.h"
#include "mesh.h"
#include <assert.h>
#include <string.h>
#include "../debug/stats.h"

// A slot's texture and how it sits in TMEM (tmem.h)
typedef struct {
    sprite_t    *sprite;
    TmemTexture  tmem;          // key = the slot
    uint8_t      fmt;           // tex_format_t
    uint8_t      tlut;          // rdpq_tlut_t to draw it with
    bool         resident;      // planned by the TMEM owner; false: loaded whole at every bind
    uint16_t     pitch;         // TMEM bytes per row
    uint16_t     width, height; // the tile's extent (a 4-bit width rounded up to even)
    uint16_t     load_bytes;    // RDRAM bytes a load reads: texels, then the palette
} TexSlot;

static TexSlot slots[TEX_MAX_SLOTS];
static int slot_count = 0;

// The render mode as texture_bind() left it within mesh_draw's current mode
// run (texture_bind's `prev`): its TLUT setting, and whether a sprite loaded
// whole may have set mipmapping
static uint8_t mode_tlut;
static bool    mode_mipmap;

static const char *cube_face_paths[] = {
    "rom:/face_front.sprite",
    "rom:/face_back.sprite",
    "rom:/face_top.sprite",
    "rom:/face_bottom.sprite",
    "rom:/face_right.sprite",
    "rom:/face_left.sprite",
};

// Recompute the "highest slot in use + 1" bound after a slot is freed
static void update_slot_count(void) {
    slot_count = 0;
    for (int i = 0; i < TEX_MAX_SLOTS; i++) {
        if (slots[i].sprite) slot_count = i + 1;
    }
}

// Load the six cube-face textures into slots 0-5. Idempotent: reloading frees
// the previous sprites first (D1), and slots above 5 are left untouched (D21).
void texture_init(void) {
    for (int i = 0; i < 6; i++) {
        bool ok = texture_load_slot(i, cube_face_paths[i]);
        assertf(ok, "Failed to load %s", cube_face_paths[i]);
        (void)ok;   // assertf is compiled out in release
    }
}

// Paths of the cube-face textures, for scenes that declare them in
// Scene.texture_paths instead of calling texture_init().
const char *texture_cube_face_path(int face) {
    return (face >= 0 && face < 6) ? cube_face_paths[face] : NULL;
}

// Palette entries a colour-indexed image uses: its highest index + 1 (read
// from the texels: libdragon's own count is a preview API)
static int palette_colors(const surface_t *surf, tex_format_t fmt) {
    int top = 0;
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

// What TMEM needs for a sprite: its texels as the texture loader lays them
// out (rdpq_tex.c: rows padded to 8 bytes, a 4-bit width rounded up to
// even), and its palette. A sprite the owner cannot plan for (mipmaps, a
// detail texture or SHQ, its own sampling parameters, RGBA32 or YUV, which
// split across both halves, a colour-indexed one without a palette) is loaded
// whole by rdpq_sprite_upload() at every bind, as before Phase 3 S6.
static void describe(TexSlot *ts, int slot) {
    sprite_t *s = ts->sprite;
    tex_format_t fmt = sprite_get_format(s);
    surface_t surf = sprite_get_pixels(s);
    int w = surf.width;
    if (TEX_FORMAT_BITDEPTH(fmt) == 4) w = (w + 1) & ~1;
    int pitch = (TEX_FORMAT_PIX2BYTES(fmt, w) + 7) & ~7;
    bool ci = fmt == FMT_CI4 || fmt == FMT_CI8;
    int colors = ci ? palette_colors(&surf, fmt) : 0;

    ts->fmt = (uint8_t)fmt;
    ts->tlut = (uint8_t)rdpq_tlut_from_format(fmt);
    ts->pitch = (uint16_t)pitch;
    ts->width = (uint16_t)w;
    ts->height = (uint16_t)surf.height;
    ts->load_bytes = (uint16_t)(surf.stride * surf.height + colors * (int)sizeof(uint16_t));
    ts->tmem = (TmemTexture){
        .key = (int16_t)slot, .bytes = (uint16_t)(pitch * surf.height),
        .pal_colors = (uint16_t)colors, .pal_fixed = fmt == FMT_CI8,
    };

    // An SHQ sprite has two levels, so the level count covers it
    rdpq_texparms_t own;
    sprite_detail_t detail;
    ts->resident = !sprite_get_texparms(s, &own) && sprite_get_lod_count(s) <= 1 &&
                   !sprite_get_detail_pixels(s, &detail, NULL).buffer &&
                   fmt != FMT_RGBA32 && fmt != FMT_YUV16 && (!ci || sprite_get_palette(s)) &&
                   tmem_fits(&ts->tmem);
    if (!ts->resident)
        debugf("Texture slot %d: %s, loaded whole at every bind (no TMEM residency)\n", slot,
               tex_format_name(fmt));
}

// A load into the region the owner chose: the texels through TILE0 (which
// the loader leaves describing them), the palette at its number. Out of
// line: texture_bind's hit path stays a few cache lines long.
static __attribute__((noinline)) void load(const TexSlot *ts, const TmemBind *b) {
    surface_t surf = sprite_get_pixels(ts->sprite);
    int palette = b->palette > 0 ? b->palette : 0;
    rdpq_tex_upload(TILE0, &surf, &(rdpq_texparms_t){ .tmem_addr = b->addr, .palette = palette });
    if (ts->tmem.pal_colors)
        rdpq_tex_upload_tlut(sprite_get_palette(ts->sprite), palette * 16, ts->tmem.pal_colors);
}

// TILE0 onto a resident texture: the descriptor the loader set for it (whole
// texture, clamped, no wrap or shift)
static void point_tile(const TexSlot *ts, const TmemBind *b) {
    rdpq_set_tile(TILE0, (tex_format_t)ts->fmt, b->addr, ts->pitch,
                  &(rdpq_tileparms_t){ .palette = (uint8_t)(b->palette > 0 ? b->palette : 0),
                                       .s.clamp = true, .t.clamp = true });
    rdpq_set_tile_size(TILE0, 0, 0, ts->width, ts->height);
}

// A sprite the owner does not plan for: loaded whole from TMEM address 0 with
// its own mode bits (TLUT, mipmapping), as before Phase 3 S6. Nothing else
// stays resident.
static __attribute__((noinline)) void bind_whole(const TexSlot *ts) {
    rdpq_sprite_upload(TILE0, ts->sprite, NULL);
    tmem_drop_all(&tmem_rdp);
    mode_tlut = ts->tlut;
    mode_mipmap = true;
    STATS_INC(tex_misses);
    STATS_INC(tex_uploads);
    STATS_ADD(tex_upload_bytes, ts->load_bytes);
}

void texture_bind(int slot, int prev) {
    // prev < 0: mesh_draw set the render mode since its last bind (no TLUT,
    // no mipmapping); else it is as that bind left it
    if (prev < 0) {
        mode_tlut = TLUT_NONE;
        mode_mipmap = false;
    }
    assertf(slot >= 0 && slot < slot_count && slots[slot].sprite, "texture_bind: slot %d is not loaded", slot);
    if (slot < 0 || slot >= TEX_MAX_SLOTS || !slots[slot].sprite) return;   // release: TILE0 as it was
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

static void free_slot(int slot) {
    if (slots[slot].sprite) sprite_free(slots[slot].sprite);
    memset(&slots[slot], 0, sizeof(slots[slot]));
    tmem_drop_key(&tmem_rdp, slot);      // its TMEM copy is no longer its texture
}

void texture_cleanup(void) {
    for (int i = 0; i < TEX_MAX_SLOTS; i++) free_slot(i);
    slot_count = 0;
    tmem_drop_all(&tmem_rdp);
}

bool texture_load_slot(int slot, const char *path) {
    assert(slot >= 0 && slot < TEX_MAX_SLOTS);
    free_slot(slot);                      // free the existing sprite, if any
    sprite_t *s = sprite_load(path);
    if (!s) {
        debugf("Failed to load texture: %s\n", path);
        update_slot_count();
        return false;
    }
    assertf(sprite_fits_tmem(s), "Sprite %s too large for TMEM", path);
    slots[slot].sprite = s;
    describe(&slots[slot], slot);
    debugf("Loaded texture slot %d: %s (%dx%d %s)\n", slot, path, s->width, s->height,
           tex_format_name(sprite_get_format(s)));
    // Track highest slot in use
    if (slot >= slot_count) slot_count = slot + 1;
    return true;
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

// A mesh's key for the draw order: the slot of its first group (in group
// order, whatever the view culls) that has triangles and a textured
// material. A mesh with several textures (the cube: one per face) is ordered
// by that one alone; its others do not count.
static int16_t mesh_key(const Mesh *m) {
    const MeshDraw *d = m ? m->draw : NULL;
    if (!d) return TMEM_KEY_NONE;
    for (int g = 0; g < d->group_count; g++) {
        const Material *mat = &d->materials[d->groups[g].material_index];
        if (d->groups[g].index_count > 0 && mat->type == MATERIAL_TEXTURED && mat->texture_slot >= 0)
            return (int16_t)mat->texture_slot;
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

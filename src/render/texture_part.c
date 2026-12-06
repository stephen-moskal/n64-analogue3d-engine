#include "texture_internal.h"
#include "../debug/stats.h"

// A sheet's part, loaded or re-pointed (texture.c's bind_part plans it with
// the TMEM owner; texture_internal.h says why these commands live here)

void texture_part_commands(const TexSlot *ts, int pitch, const TmemBind *b, TmemRect r, bool mipmap_off, int tlut) {
    const tex_format_t fmt = (tex_format_t)ts->fmt;
    const int pal_colors = ts->tmem.pal_colors;
    const int palette = b->palette > 0 ? b->palette : 0;
    if (b->load) {
        // The palette first (the TLUT load uses libdragon's internal tile),
        // then the texels, which leave TILE0 describing them at the sheet's
        // own texture coordinates
        if (pal_colors) texture_upload_palette(ts, palette * 16);
        surface_t surf = sprite_get_pixels(ts->sprite);
        rdpq_tex_upload_sub(TILE0, &surf, &(rdpq_texparms_t){ .tmem_addr = b->addr, .palette = palette },
                            r.s0, r.t0, r.s1, r.t1);
        int w = r.s1 - r.s0;
        if (TEX_FORMAT_BITDEPTH(fmt) == 4) w = (w + 1) & ~1;
        STATS_INC(tex_misses);
        STATS_INC(tex_uploads);
        STATS_ADD(tex_upload_bytes, TEX_FORMAT_PIX2BYTES(fmt, w) * (r.t1 - r.t0) + pal_colors * (int)sizeof(uint16_t));
    } else {
        // Resident: TILE0 as the load left it (clamped, the rectangle's size)
        if (b->set_tile) {
            rdpq_set_tile(TILE0, fmt, b->addr, pitch, &(rdpq_tileparms_t){ .palette = (uint8_t)palette,
                                                                           .s.clamp = true, .t.clamp = true });
            rdpq_set_tile_size(TILE0, r.s0, r.t0, r.s1, r.t1);
        }
        STATS_INC(tex_hits);
    }
    if (mipmap_off) rdpq_mode_mipmap(MIPMAP_NONE, 0);
    if (tlut >= 0) rdpq_mode_tlut((rdpq_tlut_t)tlut);
}

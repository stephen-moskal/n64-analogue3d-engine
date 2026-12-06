#include "texture_internal.h"
#include "texture_format.h"
#include "../debug/stats.h"

// RGBA32 through the TMEM owner (Phase 4 X1, docs/TEXTURES.md "Formats").
// The RDP keeps an RGBA32 texel's red and green in the lower half of TMEM
// and its blue and alpha 2 KB above, at the same offset; libdragon's loader
// splits the texels itself (rdpq_tex.c) and its tile pitch is the 16-bit
// row's. The owner places the lower half's blocks and keeps the same blocks
// of the upper half with them (TmemTexture.split, tmem.c), so the largest
// texture is 2 KB per half: 32x32 (all of TMEM), and a 16x16 one (512 bytes
// per half) stays resident beside other textures. Until X1 every RGBA32 bind
// loaded the sprite whole from address 0 and emptied the owner.
//
// Reached from texture_bind() through bind_whole() (cold), never per
// triangle; in a file of its own for the reason texture_part.c is
// (texture_internal.h).

// texture_format.h numbers the formats without libdragon: the same values
_Static_assert(TEX_FMT_RGBA16 == FMT_RGBA16 && TEX_FMT_RGBA32 == FMT_RGBA32 && TEX_FMT_CI4 == FMT_CI4 &&
               TEX_FMT_CI8 == FMT_CI8 && TEX_FMT_IA4 == FMT_IA4 && TEX_FMT_IA8 == FMT_IA8 &&
               TEX_FMT_IA16 == FMT_IA16 && TEX_FMT_I4 == FMT_I4 && TEX_FMT_I8 == FMT_I8,
               "TEX_FMT_* (texture_format.h) must equal libdragon's tex_format_t");

void texture_split_bind(const TexSlot *ts, TexModeTrack mode) {
    TmemBind b = tmem_bind(&tmem_rdp, &ts->tmem);
    if (b.load) {
        // The loader sets TILE0 to the texture (clamped, as texture.c's load)
        surface_t surf = sprite_get_pixels(ts->sprite);
        rdpq_tex_upload(TILE0, &surf, &(rdpq_texparms_t){ .tmem_addr = b.addr });
        STATS_INC(tex_misses);
        STATS_INC(tex_uploads);
        STATS_ADD(tex_upload_bytes, ts->load_bytes);
    } else {
        if (b.set_tile) {
            rdpq_set_tile(TILE0, FMT_RGBA32, b.addr, ts->pitch,
                          &(rdpq_tileparms_t){ .s.clamp = true, .t.clamp = true });
            rdpq_set_tile_size(TILE0, 0, 0, ts->width, ts->height);
        }
        STATS_INC(tex_hits);
    }
    if (*mode.mipmap) {
        rdpq_mode_mipmap(MIPMAP_NONE, 0);
        *mode.mipmap = false;
    }
    if (*mode.tlut != TLUT_NONE) {
        rdpq_mode_tlut(TLUT_NONE);
        *mode.tlut = TLUT_NONE;
    }
}

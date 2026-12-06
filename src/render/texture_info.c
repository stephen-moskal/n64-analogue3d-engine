#include "texture.h"
#include "texture_internal.h"
#include <string.h>

// texture_slot_info() (texture.h, Phase 4 X1): what a slot holds and how it
// is bound, for tools, HUDs and benchmark rows. Cold, in a file of its own so
// a game that never asks links none of it.

bool texture_slot_info(int slot, TextureSlotInfo *out) {
    memset(out, 0, sizeof(*out));
    out->fmt = FMT_NONE;
    const TexSlot *ts = texture_slot_entry(slot);
    if (!ts) return false;
    out->fmt = ts->fmt;
    out->width = (uint16_t)ts->sprite->width;
    out->height = (uint16_t)ts->sprite->height;
    out->pal_colors = ts->tmem.pal_colors;
    out->levels = (uint8_t)(ts->levels ? ts->levels : 1);
    // Palette blocks as the owner plans them: 16 colours a block, 8 bytes a colour
    int pal = (ts->tmem.pal_colors + 15) / 16 * TMEM_BLOCK;
    int bytes = ts->tmem.bytes * (ts->tmem.split ? 2 : 1) + pal;
    out->tmem_bytes = (uint16_t)(bytes > 0xFFFF ? 0xFFFF : bytes);
    out->bind = texture_slot_parts(slot) ? TEX_BIND_PARTS : ts->levels ? TEX_BIND_CHAIN :
                ts->resident ? TEX_BIND_OWNER : texture_slot_unplanned(slot) ? TEX_BIND_WHOLE : TEX_BIND_SPLIT;
    return true;
}

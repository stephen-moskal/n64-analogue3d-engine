#ifndef TEXTURE_INTERNAL_H
#define TEXTURE_INTERNAL_H

// Shared by texture.c and texture_part.c only: not an API (render/texture.h is).

#include <libdragon.h>
#include "tmem.h"

// The RDP commands of a part's bind (Phase 3 S7b), as the TMEM owner planned
// it: the palette and the rectangle's texels at b->addr, or TILE0 pointed at
// them; then the mode bits texture.c tracks (mipmapping off when `mipmap_off`,
// the TLUT mode when `tlut` >= 0). In a file of its own: libdragon's inline
// mode and tile helpers called from a second place in texture.c would make
// GCC outline parts of them out of texture_bind(), which is pinned at a fixed
// I-cache colour (the warm block) and must keep its code.
void texture_part_commands(sprite_t *sprite, tex_format_t fmt, int pitch, int pal_colors, const TmemBind *b,
                           TmemRect r, bool mipmap_off, int tlut);

#endif

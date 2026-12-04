#ifndef MESH_COMBINERS_H
#define MESH_COMBINERS_H

// The colour combiners of mesh_draw()'s cold mode helper (mesh.c,
// set_mode_special) and of the material effects' bind (texture_fx.c), which
// replaces a textured material's combiner by its detail variant and back.
// Internal to the renderer.

#include <libdragon.h>

// Translucent materials (Phase 3 S8): the opaque combiners' colour, and as
// alpha the material's opacity from the env colour, times the texel's alpha
// for textures (a cut-out texel blends to nothing). The shaded ones read
// shade RGB only: with fog, shade alpha is the fog factor.
#define COMBINER_FLAT_ALPHA      RDPQ_COMBINER1((0,0,0,PRIM),     (0,0,0,ENV))
#define COMBINER_SHADE_ALPHA     RDPQ_COMBINER1((0,0,0,SHADE),    (0,0,0,ENV))
#define COMBINER_TEX_FLAT_ALPHA  RDPQ_COMBINER1((TEX0,0,PRIM,0),  (TEX0,0,ENV,0))
#define COMBINER_TEX_SHADE_ALPHA RDPQ_COMBINER1((TEX0,0,SHADE,0), (TEX0,0,ENV,0))

// Detail textures (Phase 3 S11b): the first cycle multiplies the base
// texture (TEX0, the tile the triangle names) by the detail (TEX1, the next
// tile), the second lights the product as the textured combiners above light
// a texel (prim colour flat, shade colour smooth or fogged). Alpha: the
// base's, times the opacity when translucent. No shade alpha (the fog factor).
#define COMBINER_DETAIL_FLAT        RDPQ_COMBINER2((TEX0,0,TEX1,0), (0,0,0,TEX0),   (COMBINED,0,PRIM,0),  (0,0,0,COMBINED))
#define COMBINER_DETAIL_SHADE       RDPQ_COMBINER2((TEX0,0,TEX1,0), (0,0,0,TEX0),   (COMBINED,0,SHADE,0), (0,0,0,COMBINED))
#define COMBINER_DETAIL_FLAT_ALPHA  RDPQ_COMBINER2((TEX0,0,TEX1,0), (TEX0,0,ENV,0), (COMBINED,0,PRIM,0),  (0,0,0,COMBINED))
#define COMBINER_DETAIL_SHADE_ALPHA RDPQ_COMBINER2((TEX0,0,TEX1,0), (TEX0,0,ENV,0), (COMBINED,0,SHADE,0), (0,0,0,COMBINED))

// Fog on an opaque material in 2-cycle mode (a detail texture or mipmaps,
// Phase 3 S11b): libdragon puts a lone fog formula in the blender's second
// pass, where the RDP reads shade alpha (the fog factor) from the next pixel
// (a hardware bug its validator warns of). This second pass, the colour
// through unchanged (C * 0 + C * 1, no framebuffer read), keeps fog in the
// first.
#define BLENDER_PASS_THROUGH RDPQ_BLENDER((IN_RGB, ZERO, IN_RGB, ONE))

#endif

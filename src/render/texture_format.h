#ifndef TEXTURE_FORMAT_H
#define TEXTURE_FORMAT_H

/*
 * Texel formats of the texture slots (Phase 4 X1, docs/TEXTURES.md
 * "Formats"): what each format holds, which mksprite flags make it, how the
 * CPU path draws it, and what TMEM a texture of it takes under the TMEM
 * owner's rules (tmem.h). Pure (no libdragon): host-tested in
 * tests/host/test_texture_format.c, and usable by tools and HUDs alike.
 *
 * Every format below is drawn by every drawer that binds a slot: meshes
 * (mesh_draw), billboards, textured particles and sprite sheets. How the
 * drawing combines a texel with the material's or sprite's colour:
 *
 *   RGBA16, RGBA32, CI4, CI8   colour x the lit colour; alpha as stored
 *   I4, I8                     the intensity is the colour (grey, so the lit
 *                              colour tints it) and the alpha as well
 *   IA4, IA8, IA16             intensity as the colour, alpha as stored
 *
 * An opaque material ignores alpha, a cut-out drops texels whose alpha is 0,
 * a translucent material and particles blend by texel alpha x their own.
 */

#include <stdbool.h>
#include <stdint.h>

// libdragon's tex_format_t values (surface.h: the RDP's format << 2 | size),
// so this header needs no libdragon; texture_split.c asserts that they agree
// with libdragon's (after an upgrade that renumbers them, update these and
// ANIM_FMT_* in anim_sprite.h together)
#define TEX_FMT_RGBA16  2
#define TEX_FMT_RGBA32  3
#define TEX_FMT_CI4     8
#define TEX_FMT_CI8     9
#define TEX_FMT_IA4     12
#define TEX_FMT_IA8     13
#define TEX_FMT_IA16    14
#define TEX_FMT_I4      16
#define TEX_FMT_I8      17

// What a texel holds
typedef enum {
    TEX_KIND_RGBA,          // colour and alpha
    TEX_KIND_CI,            // an index into a palette of RGBA5551 colours
    TEX_KIND_IA,            // intensity and alpha
    TEX_KIND_I,             // intensity, which is the alpha too
} TexKind;

// Where its texels may lie in TMEM (the RDP's rules, tmem.h)
typedef enum {
    TEX_TMEM_ANYWHERE,      // anywhere in the 4 KB
    TEX_TMEM_LOW_HALF,      // colour-indexed: texels in the lower 2 KB, the palette in the upper
    TEX_TMEM_SPLIT,         // RGBA32: red and green in the lower half, blue and alpha 2 KB above
} TexTmemRule;

typedef struct {
    const char *name;           // "I4", as mksprite's --format and libdragon's tex_format_name() spell it
    uint8_t     fmt;            // TEX_FMT_*
    uint8_t     bits;           // bits per texel in RDRAM
    uint8_t     kind;           // TexKind
    uint8_t     tmem;           // TexTmemRule
    uint8_t     colour_bits;    // per colour channel (intensity for I and IA; a palette entry's for CI)
    uint8_t     alpha_bits;     // 0: no alpha of its own (I: the intensity; RGBA16 and palettes: 1)
    uint16_t    palette_max;    // CI: entries a palette may have (16, 256); 0 for the others
    const char *mksprite;       // the line of an assets/<name>.mksprite sidecar that makes it
    const char *source;         // what the PNG should be
    const char *use;            // what it is for, in a few words
} TextureFormatInfo;

// The format's description; NULL for a format the slots do not draw (YUV16,
// the depth format, FMT_NONE)
const TextureFormatInfo *texture_format_info(int fmt);
// Every format the slots draw, in the order above: TEXTURE_FORMAT_COUNT entries
#define TEXTURE_FORMAT_COUNT 9
const TextureFormatInfo *texture_format_at(int i);

// What a width x height texture of `fmt` takes in TMEM, as the TMEM owner
// places it (texture.c describes each loaded sprite the same way)
typedef struct {
    uint16_t pitch;             // TMEM bytes per row (an RGBA32 texture's in each half)
    uint16_t texel_bytes;       // the texels (an RGBA32 texture's in each half: as much again above)
    uint16_t palette_bytes;     // its palette: a CI4 one a 128-byte block, a CI8 one 8 bytes per colour
                                // (in blocks of 16 colours)
    uint16_t total;             // every TMEM byte it holds
    bool     fits;              // the owner can place it (else: a sheet, bound a part at a time, or refused)
    uint8_t  together;          // how many such textures the owner holds at once (0 when it does not fit)
} TextureTmem;

// `colors`: palette entries the texels use (the highest index + 1; the
// format's maximum when 0); ignored for the formats without a palette.
// False (and *out zeroed) for a format the slots do not draw or a size
// under 1 texel or over 1024.
bool texture_format_tmem(int fmt, int width, int height, int colors, TextureTmem *out);

#endif

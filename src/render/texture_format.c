#include "texture_format.h"
#include "tmem.h"
#include <string.h>

// The formats of the texture slots and their TMEM arithmetic
// (texture_format.h). Pure: host-tested in test_texture_format.c.

static const TextureFormatInfo formats[TEXTURE_FORMAT_COUNT] = {
    { "RGBA16", TEX_FMT_RGBA16, 16, TEX_KIND_RGBA, TEX_TMEM_ANYWHERE, 5, 1, 0, "--format RGBA16",
      "any PNG (the default without a sidecar)", "colour textures, a one-bit cut-out" },
    { "RGBA32", TEX_FMT_RGBA32, 32, TEX_KIND_RGBA, TEX_TMEM_SPLIT, 8, 8, 0, "--format RGBA32",
      "an RGBA PNG", "full colour with smooth alpha, small (32x32 fills TMEM)" },
    { "CI4", TEX_FMT_CI4, 4, TEX_KIND_CI, TEX_TMEM_LOW_HALF, 5, 1, 16, "--format CI4",
      "a PNG of at most 16 colours (an indexed PNG keeps its index order)", "16 colours: most textures; palette effects" },
    { "CI8", TEX_FMT_CI8, 8, TEX_KIND_CI, TEX_TMEM_LOW_HALF, 5, 1, 256, "--format CI8",
      "a PNG of at most 256 colours (an indexed PNG keeps its index order)", "256 colours; long palette cycles" },
    { "IA4", TEX_FMT_IA4, 4, TEX_KIND_IA, TEX_TMEM_ANYWHERE, 3, 1, 0, "--format IA4",
      "a grey PNG with alpha", "tinted shapes with a one-bit cut-out (foliage, fences, text)" },
    { "IA8", TEX_FMT_IA8, 8, TEX_KIND_IA, TEX_TMEM_ANYWHERE, 4, 4, 0, "--format IA8",
      "a grey PNG with alpha", "tinted soft-edged shapes (smoke, light shafts, glows)" },
    { "IA16", TEX_FMT_IA16, 16, TEX_KIND_IA, TEX_TMEM_ANYWHERE, 8, 8, 0, "--format IA16",
      "a grey PNG with alpha", "smooth tinted shapes and gradients" },
    { "I4", TEX_FMT_I4, 4, TEX_KIND_I, TEX_TMEM_ANYWHERE, 4, 0, 0, "--format I4",
      "a grey PNG (a colour one is converted to its brightness)", "tinted greyscale detail; glows (bright = opaque)" },
    { "I8", TEX_FMT_I8, 8, TEX_KIND_I, TEX_TMEM_ANYWHERE, 8, 0, 0, "--format I8",
      "a grey PNG (a colour one is converted to its brightness)", "smooth greyscale: smoke, glows, light maps" },
};

const TextureFormatInfo *texture_format_info(int fmt) {
    for (int i = 0; i < TEXTURE_FORMAT_COUNT; i++)
        if (formats[i].fmt == fmt) return &formats[i];
    return NULL;
}

const TextureFormatInfo *texture_format_at(int i) {
    return i >= 0 && i < TEXTURE_FORMAT_COUNT ? &formats[i] : NULL;
}

#define TEX_SIZE_MAX 1024           // the RDP's tile coordinates stop at 1023

bool texture_format_tmem(int fmt, int width, int height, int colors, TextureTmem *out) {
    memset(out, 0, sizeof(*out));
    const TextureFormatInfo *f = texture_format_info(fmt);
    if (!f || width < 1 || height < 1 || width > TEX_SIZE_MAX || height > TEX_SIZE_MAX) return false;
    const bool split = f->tmem == TEX_TMEM_SPLIT;
    // An RGBA32 row is two 16-bit rows, one in each half (rdpq_tex.c)
    const int pitch = tmem_pitch(width, split ? 16 : f->bits);
    const int bytes = pitch * height;
    if (colors <= 0 || colors > f->palette_max) colors = f->palette_max;
    out->pitch = (uint16_t)pitch;
    out->texel_bytes = (uint16_t)(bytes > 0xFFFF ? 0xFFFF : bytes);
    // A CI4 palette is one 128-byte block; a CI8 one starts at entry 0, 8
    // bytes per colour, planned in blocks of 16 colours (tmem.c)
    out->palette_bytes = (uint16_t)((colors + 15) / 16 * TMEM_BLOCK);
    int total = bytes * (split ? 2 : 1) + out->palette_bytes;
    out->total = (uint16_t)(total > 0xFFFF ? 0xFFFF : total);

    const TmemTexture tex = {
        .key = 0, .bytes = out->texel_bytes, .pal_colors = (uint16_t)colors,
        .pal_fixed = fmt == TEX_FMT_CI8, .split = split,
    };
    out->fits = bytes <= 0xFFFF && tmem_fits(&tex);
    // How many the owner holds at once: bind copies (keys 0, 1, ...) into an
    // empty TMEM until one evicts another
    if (out->fits) {
        Tmem t;
        tmem_reset(&t);
        int n = 0;
        while (n < TMEM_MAX_ENTRIES) {
            TmemTexture k = tex;
            k.key = (int16_t)n;
            if (tmem_bind(&t, &k).evicted) break;
            n++;
        }
        out->together = (uint8_t)n;
    }
    return true;
}

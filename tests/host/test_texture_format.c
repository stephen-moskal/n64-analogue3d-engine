#include <string.h>
#include "test.h"
#include "render/texture_format.h"
#include "render/tmem.h"

// The slots' texel formats and their TMEM arithmetic (src/render/texture_format.c),
// Phase 4 X1: the table docs/TEXTURES.md "Formats" prints, and RGBA32's two
// halves in the TMEM owner (tmem.c).

static void test_format_info(void) {
    CHECK(texture_format_info(0) == NULL);                   // FMT_NONE
    CHECK(texture_format_info(1) == NULL);                   // YUV16: not drawn from slots
    int n = 0;
    for (int i = 0; i < TEXTURE_FORMAT_COUNT; i++) {
        const TextureFormatInfo *f = texture_format_at(i);
        CHECK(f && texture_format_info(f->fmt) == f);
        CHECK(f->mksprite && strstr(f->mksprite, f->name));   // "--format <name>"
        CHECK((f->kind == TEX_KIND_CI) == (f->palette_max > 0));
        CHECK((f->kind == TEX_KIND_CI) == (f->tmem == TEX_TMEM_LOW_HALF));
        n++;
    }
    CHECK(n == 9 && texture_format_at(TEXTURE_FORMAT_COUNT) == NULL);
    const TextureFormatInfo *i4 = texture_format_info(TEX_FMT_I4), *ia8 = texture_format_info(TEX_FMT_IA8);
    CHECK(i4->bits == 4 && i4->kind == TEX_KIND_I && i4->alpha_bits == 0 && i4->colour_bits == 4);
    CHECK(ia8->bits == 8 && ia8->kind == TEX_KIND_IA && ia8->alpha_bits == 4 && ia8->colour_bits == 4);
    CHECK(texture_format_info(TEX_FMT_RGBA32)->tmem == TEX_TMEM_SPLIT);
    CHECK(texture_format_info(TEX_FMT_CI8)->palette_max == 256 && texture_format_info(TEX_FMT_CI4)->palette_max == 16);
}

// One row of the table: bytes in TMEM and how many fit at once
static void check_size(int fmt, int w, int h, int total, int together) {
    TextureTmem t;
    CHECK(texture_format_tmem(fmt, w, h, 0, &t));
    if (t.total != total || t.together != together)
        printf("    %s %dx%d: total %d together %d (expected %d, %d)\n", texture_format_info(fmt)->name, w, h,
               t.total, t.together, total, together);
    CHECK(t.total == total && t.together == together && t.fits == (together > 0));
}

static void test_format_tmem_table(void) {
    //                          16x16         32x32          64x32         64x64
    check_size(TEX_FMT_RGBA16, 16, 16, 512, 8);   check_size(TEX_FMT_RGBA16, 32, 32, 2048, 2);
    check_size(TEX_FMT_RGBA16, 64, 32, 4096, 1);  check_size(TEX_FMT_RGBA16, 64, 64, 8192, 0);
    check_size(TEX_FMT_IA16, 16, 16, 512, 8);     check_size(TEX_FMT_IA16, 32, 32, 2048, 2);
    check_size(TEX_FMT_IA16, 64, 32, 4096, 1);    check_size(TEX_FMT_IA16, 64, 64, 8192, 0);
    // RGBA32: as much again in the upper half
    check_size(TEX_FMT_RGBA32, 16, 16, 1024, 4);  check_size(TEX_FMT_RGBA32, 32, 32, 4096, 1);
    check_size(TEX_FMT_RGBA32, 64, 32, 8192, 0);  check_size(TEX_FMT_RGBA32, 64, 64, 16384, 0);
    // 8-bit intensity: 64x64 fills TMEM
    check_size(TEX_FMT_I8, 16, 16, 256, 16);      check_size(TEX_FMT_I8, 32, 32, 1024, 4);
    check_size(TEX_FMT_I8, 64, 32, 2048, 2);      check_size(TEX_FMT_I8, 64, 64, 4096, 1);
    check_size(TEX_FMT_IA8, 32, 32, 1024, 4);     check_size(TEX_FMT_IA8, 64, 64, 4096, 1);
    // 4-bit: 16 entries at most (the owner's table), whatever the bytes allow
    check_size(TEX_FMT_I4, 16, 16, 128, 16);      check_size(TEX_FMT_I4, 32, 32, 512, 8);
    check_size(TEX_FMT_I4, 64, 32, 1024, 4);      check_size(TEX_FMT_I4, 64, 64, 2048, 2);
    check_size(TEX_FMT_IA4, 32, 32, 512, 8);      check_size(TEX_FMT_IA4, 64, 64, 2048, 2);
    // CI4: texels in the lower half, a 128-byte palette block each
    check_size(TEX_FMT_CI4, 16, 16, 256, 16);     check_size(TEX_FMT_CI4, 32, 32, 640, 4);
    check_size(TEX_FMT_CI4, 64, 32, 1152, 2);     check_size(TEX_FMT_CI4, 64, 64, 2176, 1);
    // CI8 of 256 colours: the whole upper half for its palette, one at a time
    check_size(TEX_FMT_CI8, 16, 16, 2304, 1);     check_size(TEX_FMT_CI8, 32, 32, 3072, 1);
    check_size(TEX_FMT_CI8, 64, 32, 4096, 1);     check_size(TEX_FMT_CI8, 64, 64, 6144, 0);

    // Fewer colours: a CI8 palette of 40 colours takes 3 blocks, still from entry 0
    TextureTmem t;
    CHECK(texture_format_tmem(TEX_FMT_CI8, 32, 32, 40, &t) && t.palette_bytes == 384 && t.together == 1);
    // A palette over the format's limit counts as the limit
    CHECK(texture_format_tmem(TEX_FMT_CI4, 32, 32, 300, &t) && t.palette_bytes == 128);
    // Odd 4-bit widths round up to even texels, rows to 8 bytes
    CHECK(texture_format_tmem(TEX_FMT_I4, 15, 4, 0, &t) && t.pitch == 8 && t.texel_bytes == 32);
    CHECK(texture_format_tmem(TEX_FMT_RGBA32, 20, 8, 0, &t) && t.pitch == 40 && t.texel_bytes == 320 && t.total == 640);
    // Refused
    CHECK(!texture_format_tmem(1, 32, 32, 0, &t) && t.total == 0 && !t.fits);
    CHECK(!texture_format_tmem(TEX_FMT_RGBA16, 0, 32, 0, &t));
    CHECK(!texture_format_tmem(TEX_FMT_RGBA16, 2048, 1, 0, &t));
}

// RGBA32 in the owner: both halves taken, evicted and dropped together
static void test_tmem_split(void) {
    Tmem t;
    tmem_reset(&t);
    const TmemTexture big = { .key = 1, .bytes = 2048, .split = true };      // 32x32: all of TMEM
    const TmemTexture small = { .key = 2, .bytes = 512, .split = true };     // 16x16: 512 bytes a half
    const TmemTexture ci = { .key = 3, .bytes = 512, .pal_colors = 16 };     // 32x32 CI4
    const TmemTexture rgba = { .key = 4, .bytes = 2048 };                    // 32x32 RGBA16
    CHECK(tmem_fits(&big) && tmem_fits(&small));
    TmemTexture over = big;
    over.bytes = 2056;
    CHECK(!tmem_fits(&over));                                 // past the lower half
    over = small;
    over.pal_colors = 16;
    CHECK(!tmem_fits(&over));                                 // a split texture has no palette

    TmemBind r = tmem_bind(&t, &small);
    CHECK(r.load && r.addr == 0x000 && r.palette == -1);
    r = tmem_bind(&t, &ci);                                   // beside it: texels at 0x200, palette 15
    CHECK(r.load && r.addr == 0x200 && r.palette == 15 && r.evicted == 0);
    r = tmem_bind(&t, &small);
    CHECK(!r.load && r.set_tile && r.addr == 0x000);
    // The upper half's mirror is the entry's: a client overwriting 0x800.. drops it
    tmem_drop_range(&t, 0x800, 64);
    CHECK(!tmem_resident(&t, 2) && tmem_resident(&t, 3));

    // The big one takes every block: both others go
    tmem_reset(&t);
    tmem_bind(&t, &small);
    tmem_bind(&t, &ci);
    r = tmem_bind(&t, &big);
    CHECK(r.load && r.addr == 0 && r.evicted == 2 && tmem_resident_count(&t) == 1);
    // An RGBA16 texture over its lower half (placed at 0x000, the LRU place):
    // it goes, upper half and all
    r = tmem_bind(&t, &rgba);
    CHECK(r.load && r.addr == 0x000 && r.evicted == 1 && !tmem_resident(&t, 1));
    // A palette block in the upper half where the split texture's mirror would go
    tmem_reset(&t);
    tmem_bind(&t, &ci);                                       // texels 0x000, palette 15 (0xF80)
    r = tmem_bind(&t, &big);
    CHECK(r.load && r.evicted == 1);

    // A CI8 palette (fixed from block 16, the upper half's first) over a small
    // RGBA32 texture's upper-half copy: the CI8 texels go beside it in the
    // lower half, its palette evicts it
    const TmemTexture ci8 = { .key = 5, .bytes = 1024, .pal_colors = 256, .pal_fixed = true };
    tmem_reset(&t);
    tmem_bind(&t, &small);                                    // blocks 0-3, copy at 16-19
    r = tmem_bind(&t, &ci8);
    CHECK(r.load && r.addr == 0x200 && r.palette == 0 && r.evicted == 1);
    CHECK(!tmem_resident(&t, 2) && tmem_resident(&t, 5));

    // A CI4 palette placed onto that copy once the RGBA32 texture is the least
    // recently used and the other palettes are newer: twelve 16x16 CI4
    // textures take the lower half's other twelve blocks and palettes 15-4,
    // a thirteenth evicts the RGBA32 texture and takes its blocks, its
    // palette the copy's highest block (palette 3: block 19)
    tmem_reset(&t);
    tmem_bind(&t, &small);
    for (int k = 0; k < 12; k++) {
        TmemTexture c4 = { .key = (int16_t)(10 + k), .bytes = 128, .pal_colors = 16 };
        r = tmem_bind(&t, &c4);
        CHECK(r.load && r.evicted == 0 && r.addr == (uint16_t)(0x200 + 128 * k) && r.palette == 15 - k);
    }
    TmemTexture c13 = { .key = 30, .bytes = 128, .pal_colors = 16 };
    r = tmem_bind(&t, &c13);
    CHECK(r.load && r.evicted == 1 && r.addr == 0x000 && r.palette == 3);
    CHECK(!tmem_resident(&t, 2) && tmem_resident(&t, 10) && tmem_resident(&t, 21) && tmem_resident_count(&t) == 13);
}

void run_texture_format_tests(void) {
    RUN_TEST(test_format_info);
    RUN_TEST(test_format_tmem_table);
    RUN_TEST(test_tmem_split);
}

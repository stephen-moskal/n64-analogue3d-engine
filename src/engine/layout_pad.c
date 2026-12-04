// Layout-stability test (ROADMAP_v2 D34, D35): `make LAYOUT_PAD=<bytes>` puts
// that many unused bytes right after the hot text and after each pinned data
// group (src/engine/hot_text.ld, hot_data.ld), so every function and every
// static variable that is not pinned moves by that much, as it would when
// unrelated code or data grows. What the render path touches is pinned, so
// tools/hot_text.py, tools/hot_data.py and the benchmark must report the same
// as without the pad. Normal builds compile nothing here.
//
// Until S7.1 the pad sat at the end of .text, where the pinned groups' own
// pads absorbed it: nothing moved but the heap, by a whole 8 KB (D35).

// make LAYOUT_PAD_TEXT=N moves only the code; LAYOUT_PAD_DATA=N only the
// static data, or one part of it with LAYOUT_PAD_RODATA / _SBSS / _BSS=N: which
// of them a timing follows (D37). The read-only pad also puts N bytes in
// front of the engine's and the game's .data. What the pads cannot move since
// D47: the libraries' .data and .bss and the heap's start, which hot_data.ld
// anchors at fixed colours (that is the point of anchoring them).

#define PAD_STR2(x) #x
#define PAD_STR(x)  PAD_STR2(x)
#ifndef ENGINE_LAYOUT_PAD_TEXT
#define ENGINE_LAYOUT_PAD_TEXT 0
#endif
#ifndef ENGINE_LAYOUT_PAD_RODATA
#define ENGINE_LAYOUT_PAD_RODATA 0
#endif
#ifndef ENGINE_LAYOUT_PAD_SBSS
#define ENGINE_LAYOUT_PAD_SBSS 0
#endif
#ifndef ENGINE_LAYOUT_PAD_BSS
#define ENGINE_LAYOUT_PAD_BSS 0
#endif

#if ENGINE_LAYOUT_PAD_TEXT > 0
__asm__(".pushsection .text.engine_layout_pad, \"ax\", @progbits\n"
        ".globl engine_layout_pad\n"
        "engine_layout_pad:\n"
        ".fill (" PAD_STR(ENGINE_LAYOUT_PAD_TEXT) ") / 4, 4, 0\n"
        ".popsection\n");
#endif

#if ENGINE_LAYOUT_PAD_RODATA > 0
__asm__(".pushsection .rodata.engine_layout_pad, \"a\", @progbits\n"
        ".space " PAD_STR(ENGINE_LAYOUT_PAD_RODATA) "\n"
        ".popsection\n");
#endif

#if ENGINE_LAYOUT_PAD_RODATA > 0
__asm__(".pushsection .data.engine_layout_pad, \"aw\", @progbits\n"
        ".space " PAD_STR(ENGINE_LAYOUT_PAD_RODATA) "\n"
        ".popsection\n");
#endif

#if ENGINE_LAYOUT_PAD_SBSS > 0
__asm__(".pushsection .sbss.engine_layout_pad, \"aw\", @nobits\n"
        ".space " PAD_STR(ENGINE_LAYOUT_PAD_SBSS) "\n"
        ".popsection\n");
#endif

#if ENGINE_LAYOUT_PAD_BSS > 0
__asm__(".pushsection .bss.engine_layout_pad, \"aw\", @nobits\n"
        ".space " PAD_STR(ENGINE_LAYOUT_PAD_BSS) "\n"
        ".popsection\n");
#endif

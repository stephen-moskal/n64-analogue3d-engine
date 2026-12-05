/* ---- The tail: Tiny3D placed last (src/engine/tail.ld, Phase 4 T1) --------
 * A build with Tiny3D switched on (make T3D=1, GAME_T3D := 1; the Makefile,
 * "Tiny3D") links two more archives: Tiny3D's (build/t3d/libt3d.a, packed
 * from its objects by tools/t3d_build.sh) and the engine's module that calls
 * it (src/model/, packed into <build>/model/libmodel.a). Linked where the
 * input order puts them, they would sit between the engine's objects and
 * libdragon's (the spike T0: its 18.8 KB of RSP programs right after the
 * anchored libraries' data), and every engine, game and libdragon symbol
 * behind them would change colour with the switch.
 *
 * So src/engine/engine_ld.awk takes their files out of n64.ld's generic
 * input patterns (EXCLUDE_FILE: the "files" part below) and inserts the other
 * parts last in each output section. A build with Tiny3D then keeps the code
 * addresses and the data colours of its twin without it:
 *   - .text: the tail is the end of .text, so no other code moves;
 *   - the sections after .text start at the colours hot_data.ld pads them to
 *     (.rodata at 0x0200, .data at 0x0070, .sdata at 0x1E00, .sbss at 0, the
 *     pinned .bss groups, the heap at 0x1400): they move by whole 8 KB steps,
 *     and every variable in them keeps its colour;
 *   - read-only data goes into an output section of its own after .rodata:
 *     the linker merges the strings and constants of all the input sections
 *     of one output section into the first of them, so inside .rodata
 *     Tiny3D's assert strings would grow the engine's.
 * What still moves (tools/layout_twin.py lists it; docs/RENDER_PATHS.md,
 * section 8): library members taken in another order. Tiny3D's references
 * to libm (roundf, acosf, tanf) make the linker extract libm's members in
 * another order, and members the game links anyway land elsewhere in .text
 * and small data. In the demo: libm_a-sf_nan.o (nanf) and libm_a-ef_sqrt.o
 * (__ieee754_sqrtf, its constants tiny and one) are taken earlier, and the
 * 21 libm functions between their two places move 8 or 408 bytes; all cold.
 * A libdragon or libc function only Tiny3D or the module reached would be
 * placed where its archive puts it, too: in the demo there is none (the module
 * reads the engine's frame state through inline readers, frame_queue.h, so
 * that it links no engine function a game without it does not). A game that
 * calls none of the module links no member of either archive: its image is
 * its twin's (layout_twin.py --identical in CI).
 * In a build without Tiny3D the parts are empty and set no symbols: its
 * layout and symbol table are unchanged.
 *
 * Since Phase 4 T2 the RSP span's
 * objects (src/engine/rsp_span.c, rsp_span_track.c; debug builds) last as
 * well, BEFORE Tiny3D's lines, so that a build with Tiny3D keeps them where
 * its twin without it has them. Their 3 KB of code and 528 bytes of .bss then
 * move nothing behind them; in a release build they are empty.
 */

/* ==== files ==== */
*rsp_span.o *rsp_span_track.o *libt3d.a:* *libmodel.a:*

/* ==== text ==== */
        *rsp_span.o(.text .text.*)
        *rsp_span_track.o(.text .text.*)
        *libt3d.a:*(.text .text.*)
        *libmodel.a:*(.text .text.*)

/* ==== rodata ==== */
    .engine_tail_rodata : {
        *rsp_span.o(.rdata .rodata .rodata.*)
        *rsp_span_track.o(.rdata .rodata .rodata.*)
        *libt3d.a:*(.rdata .rodata .rodata.*)
        *libmodel.a:*(.rdata .rodata .rodata.*)
    }
    . = ALIGN(4);

/* ==== data ==== */
        *rsp_span.o(.data .data.*)
        *rsp_span_track.o(.data .data.*)
        *libt3d.a:*(.data .data.*)
        *libmodel.a:*(.data .data.*)

/* ==== sdata ==== */
        *rsp_span.o(.sdata .sdata.*)
        *rsp_span_track.o(.sdata .sdata.*)
        *libt3d.a:*(.sdata .sdata.*)
        *libmodel.a:*(.sdata .sdata.*)

/* ==== sbss ==== */
        *rsp_span.o(.sbss .sbss.* .scommon .scommon.*)
        *rsp_span_track.o(.sbss .sbss.* .scommon .scommon.*)
        *libt3d.a:*(.sbss .sbss.* .scommon .scommon.*)
        *libmodel.a:*(.sbss .sbss.* .scommon .scommon.*)

/* ==== bss ==== */
        *rsp_span.o(.bss .bss* COMMON)
        *rsp_span_track.o(.bss .bss* COMMON)
        *libt3d.a:*(.bss .bss* COMMON)
        *libmodel.a:*(.bss .bss* COMMON)

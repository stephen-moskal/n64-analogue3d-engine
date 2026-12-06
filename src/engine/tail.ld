/* ---- The tail: Tiny3D placed last (src/engine/tail.ld, Phase 4 T1) --------
 * A build with Tiny3D switched on (T3D=1, GAME_T3D[_DEFAULT]; the Makefile,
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
 * Since Phase 4 T5a the tail's code starts with the model block's second
 * part: Tiny3D's per-object functions and the code marked MODEL_HOT, padded
 * to the cache colour where the block's fixed part ends (hot_text.ld, "the
 * model path's fixed part"). The padding is in the tail, so it moves nothing
 * else; a game that links none of the module has none.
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
        /* The model block's second part (Phase 4 T5a; hot_text.ld, "the model
         * path's fixed part"): Tiny3D's per-object functions and the code
         * marked MODEL_HOT, the module's and a game's, on the cache colours
         * right behind the fixed part's. The padding is there only when the
         * module is linked (model_frame_sync is what every draw runs): a
         * game with Tiny3D on that calls none of it keeps its twin's image.
         * It costs up to 16 KB of ROM and static RAM, 8 KB on average. */
        /* First the choosing loops (MODEL_HOT_SELECT: culling, levels of
         * detail), on the fixed part's own colours: they run on their own,
         * never in turn with a draw, and call nothing of the fixed part, so
         * they may lie on its lines and take none of the block's room. They
         * must fit in the fixed part's size (tools/hot_text.py checks). Then
         * the padding to the colour the fixed part ends on. */
        . += DEFINED(model_frame_sync) ? ((0x4000 - ((. - __engine_model_fixed_start) & 0x3fff)) & 0x3fff) : 0;
        __engine_model_select_start = .;
        *(.model_hot_select)
        __engine_model_select_end = .;
        . += DEFINED(model_frame_sync) ? ((0x4000 - ((. - __engine_model_fixed_end) & 0x3fff)) & 0x3fff) : 0;
        __engine_model_hot_start = .;
        *libt3d.a:*(.text.t3d_matrix_push .text.t3d_matrix_pop .text.t3d_matrix_set .text.t3d_matrix_push_pos .text.t3d_matrix_stack)
        *libt3d.a:*(.text.t3d_dmem_set_u16 .text.t3d_dmem_set_u32 .text.t3d_state_set_drawflags .text.t3d_state_set_vertex_fx)
        *libt3d.a:*(.text.t3d_mat4_to_fixed_3x4)
        /* a light per object (Phase 4 L1, model_light_set()): its three setters */
        *libt3d.a:*(.text.t3d_light_set_ambient .text.t3d_light_set_directional .text.t3d_light_set_count)
        *(.model_hot)
        __engine_model_hot_end = .;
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

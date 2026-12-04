#ifndef ENGINE_HOT_H
#define ENGINE_HOT_H

/*
 * Code placement for the per-triangle render path (ROADMAP_v2 D25).
 *
 * The VR4300 instruction cache is 16 KB, direct-mapped, 32-byte lines: two
 * routines whose addresses are equal modulo 16 KB share cache lines and evict
 * each other. When a triangle loop collides with libdragon's
 * rdpq_triangle_rsp, every triangle pays ~1,100 extra cycles (measured on the
 * A3D: +38 % CPU in the Objects benchmark), and which functions collide
 * changes whenever any code before them changes size.
 *
 * ENGINE_HOT puts a function in the hot-text block that src/engine/hot_text.ld
 * links contiguously at the start of .text, next to the libdragon triangle
 * path. Mark the functions a per-triangle loop runs through (the loop itself
 * and what it calls every triangle or group). tools/hot_text.py checks after
 * each build that no two functions of one render phase share a cache line.
 *
 * ENGINE_NOINIT opts a local scratch array out of libdragon's
 * -ftrivial-auto-var-init=pattern, which otherwise memsets it on every loop
 * iteration. Only for arrays fully written before they are read.
 *
 * Per-object loops. The loop that calls mesh_draw or shadow_draw_* for each
 * object runs between every two calls, so unpinned it can land on the
 * phase's lines too (D35: the benchmark's object loop took 36 of the mesh
 * phase's lines, +22 us per object). ENGINE_HOT_LOOP pins such a loop at the
 * end of the block, with mesh_draw; ENGINE_HOT_HEAD at the start, for loops
 * around the shadow and floor code (the block is longer than the cache, so
 * its tail wraps onto its head: tail code shares lines only with head code).
 * Both keep the function out of line and unrenamed (noipa), so it stays in
 * its section and tools/hot_text.py finds it by name. The engine's own
 * per-object loops use them (render/instance.c, scene_draw_objects() in
 * scene/scene.c, the shadow passes): a game that draws through those writes
 * no pinned code (docs/RENDERING.md, "Drawing many objects").
 *
 * ENGINE_HOT_FLOOR pins a helper only the floor uses, defined in another
 * file, next to the floor code in the head instead of with its own file's
 * code in the tail (fog_blend_color: 580 bytes the mesh phase's tail would
 * otherwise wrap onto rdpq_triangle_rsp with, Phase 3 S3).
 */

/*
 * Mesh geometry colours (S9.1, D26). The D-cache is 8 KB, direct-mapped,
 * 16-byte lines: data whose addresses are equal modulo 8 KB (the same
 * "colour") share lines. The render path's static data is pinned
 * (hot_data.ld) and the render stack's colours are fixed, but mesh vertices
 * and indices, read for every triangle, came from the heap wherever it
 * happened to be: S9's static data growth moved the pillar's onto the mesh
 * phase's stack lines and the pinned rdpq state (+13 % per triangle).
 * mesh_finalize() places each geometry block at a chosen colour instead:
 * packed inside [LO, HI), the window no drawing phase that reads meshes uses
 * (above the pinned render data, below the projected shadows' scratch at
 * 0x0F20). Since Phase 3 S3b the block also holds the mesh's draw header,
 * face groups and materials, first, so no drawing reads the Mesh struct per
 * group. A block too big for the window starts at LO: up to MAX (3 KB, the
 * 6x6 sphere's 2.9 KB) it stays clear of everything the mesh phase reads, as
 * the mesh vertex cache starts there; a bigger block reaches the vertex
 * cache, then the render stack (~0x1800).
 * tools/hot_data.py checks both ranges against the pinned groups and the
 * computed stack ranges: [LO, MAX) for the mesh phase, [LO, HI) for the
 * projected shadows.
 */
#define ENGINE_DCACHE_BYTES         8192
#define ENGINE_GEOMETRY_COLOUR_LO   0x0520
#define ENGINE_GEOMETRY_COLOUR_HI   0x0F20
#define ENGINE_GEOMETRY_COLOUR_MAX  0x1120

#if defined(N64)
  #define ENGINE_HOT       __attribute__((section(".text.engine_hot")))
  #define ENGINE_HOT_LOOP  __attribute__((section(".text.engine_hot"), noipa))
  #define ENGINE_HOT_HEAD  __attribute__((section(".text.engine_hot_head"), noipa))
  // A per-object loop around mesh_draw() placed in the head instead of the
  // tail, which holds the mesh code and has little room: the tail wraps onto
  // the head, so tools/hot_text.py checks such a loop as a mesh phase of its
  // own (an entry in ENGINE_VARIANTS, or VARIANTS in a game's hot_game.py),
  // which guarantees it shares no I-cache line with the mesh code. The
  // engine's matrix-table loop, instance_matrix_draw, is one.
  #define ENGINE_HOT_LOOP_ALT __attribute__((section(".text.engine_hot_loop_alt"), noipa))
  #define ENGINE_HOT_FLOOR __attribute__((section(".text.engine_hot_floor")))
  #define ENGINE_NOINIT    __attribute__((uninitialized))
#else
  // Host unit tests (and Mach-O, which rejects ELF section names)
  #define ENGINE_HOT
  #define ENGINE_HOT_LOOP
  #define ENGINE_HOT_HEAD
  #define ENGINE_HOT_LOOP_ALT
  #define ENGINE_HOT_FLOOR
  #define ENGINE_NOINIT
#endif

#endif

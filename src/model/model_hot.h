#ifndef MODEL_HOT_H
#define MODEL_HOT_H

/*
 * Code placement for the Tiny3D path's per-object code (Phase 4 T5a).
 *
 * The VR4300's instruction cache is 16 KB, direct-mapped: two functions whose
 * addresses are equal modulo 16 KB share cache lines, and code that runs them
 * in turn loads those lines again every time. A loop over Tiny3D objects runs
 * the module's code, Tiny3D's and libdragon's block call in turn for every
 * object, and left to the linker these land on each other in some builds and
 * not in others: 3 to 8 us per object, measured on the console
 * (docs/BENCHMARKS.md, "Phase 4 · T4").
 *
 * So the code that runs once per object, or once per part, of a Tiny3D draw
 * is marked and linked as one block: libdragon's and libm's part of it at a
 * fixed place in every build (src/engine/hot_text.ld, "the model path's
 * fixed part"), Tiny3D's and the marked code right behind it in cache
 * colour (src/engine/tail.ld; the section is ".model_hot", not ".text.*",
 * so that only the tail's line places it). tools/hot_text.py checks that no
 * two functions of the block share a cache line and that marked code calls
 * nothing outside it but what is listed as rare:
 *
 *   MODEL_HOT        a function a per-object loop calls (a draw, a matrix
 *                    builder, a ring slot)
 *   MODEL_HOT_LOOP   a per-object or per-part loop itself; noipa keeps the
 *                    compiler from cloning or inlining it elsewhere
 *
 *   MODEL_HOT_SELECT, MODEL_HOT_SELECT_LOOP
 *                    the same for code that only CHOOSES what a frame draws
 *                    (culling, levels of detail): a loop that draws nothing
 *                    and builds no matrix. Such loops run on their own, never
 *                    in turn with a draw, so they are linked on the cache
 *                    colours of the block's fixed part (libdragon's block
 *                    call, libm), which they do not run, and take none of
 *                    the block's room. They may call each other, inline
 *                    arithmetic and camera_sphere_visible(); the checker
 *                    fails a call from them into the rest of the block
 *
 * Rules for marked code: no logging and no error handling in the function
 * itself (call a cold helper, kept out of line, on the path that never
 * runs); nothing that allocates; and the block is small (its budget is in
 * tools/hot_text.py), so a loop's set-up and its rare cases stay unmarked.
 * A game's own loop over models may be marked the same way: the checker
 * takes every function it finds in the block, so there is nothing to list.
 */

#if defined(N64)
  #define MODEL_HOT       __attribute__((section(".model_hot")))
  #define MODEL_HOT_LOOP  __attribute__((section(".model_hot"), noipa))
  #define MODEL_HOT_SELECT       __attribute__((section(".model_hot_select")))
  #define MODEL_HOT_SELECT_LOOP  __attribute__((section(".model_hot_select"), noipa))
#else
  // Host unit tests (and Mach-O, which rejects ELF section names)
  #define MODEL_HOT
  #define MODEL_HOT_LOOP
  #define MODEL_HOT_SELECT
  #define MODEL_HOT_SELECT_LOOP
#endif

#endif

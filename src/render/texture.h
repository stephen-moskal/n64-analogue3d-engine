#ifndef TEXTURE_H
#define TEXTURE_H

#include <libdragon.h>

#define TEX_MAX_SLOTS 16

// Cube face texture slot indices
#define TEX_CUBE_FRONT  0
#define TEX_CUBE_BACK   1
#define TEX_CUBE_TOP    2
#define TEX_CUBE_BOTTOM 3
#define TEX_CUBE_RIGHT  4
#define TEX_CUBE_LEFT   5

// Load the six cube-face textures into slots 0-5 (idempotent; frees first)
void texture_init(void);
const char *texture_cube_face_path(int face);
void texture_cleanup(void);

// Bind a slot's texture to TILE0 for the triangles that follow (mesh_draw,
// at each textured face group whose slot differs from the group before).
// TMEM residency (tmem.h, Phase 3 S6): a texture still in TMEM is not loaded
// again, across draws and frames, only TILE0 is pointed at it if needed; a
// colour-indexed one also gets the TLUT render mode. `prev` is the slot this
// draw bound last with no render-mode reset since (rdpq_set_mode_standard()
// clears the TLUT mode), -1 otherwise.
void texture_bind(int slot, int prev);

// Dynamic per-slot loading (for scene-based texture management). A slot is
// empty as soon as it is freed or loaded over, but its old sprite goes back
// to the heap only once the RDP has finished the frames recorded before
// (engine_call_after_rdp, D43; a scene switch runs those frees before the
// next scene loads). So neither waits, and both are safe in update, cleanup
// and draw code. In draw code (while a frame records) at most
// ENGINE_AFTER_RDP_PER_FRAME (32) frees per frame, slots and UiLayer
// surfaces together; past that a sprite stays allocated (a leak, counted by
// engine_after_rdp_dropped(); debug builds assert): free many in update code.
bool texture_load_slot(int slot, const char *path);
void texture_free_slot(int slot);
bool texture_slot_loaded(int slot);

// Slot frees since boot (debug builds; zeros in release): sprites freed,
// how many of those while frames that may have used them were still queued
// (the D43 case), how many reached the heap (done) and how many of those
// before the frames queued at their free had run (early: must stay 0), and
// how many were not tracked (the check's list was full). Each freed sprite's
// texels are overwritten with magenta just before it goes back to the heap.
typedef struct {
    uint32_t requests, queued, done, early, unchecked;
} TextureFreeStats;

void texture_free_stats(TextureFreeStats *out);

// Draw order by texture for a table-driven scene (tmem_order(), which says
// what it saves when), in update or setup code: reorders `n` entries of
// `stride` bytes (at most 128), each holding a `const Mesh *` at
// `mesh_offset`. A mesh's key is the slot of its first group with triangles
// and a textured material; a mesh with several textures is ordered by that
// one; an entry with no textured mesh counts as untextured. The scene's
// pinned loop then draws the table in its new order.
void texture_order_table(void *table, int n, int stride, int mesh_offset);

#endif

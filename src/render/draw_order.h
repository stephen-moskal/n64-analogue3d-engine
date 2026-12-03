#ifndef DRAW_ORDER_H
#define DRAW_ORDER_H

/*
 * Back-to-front order of translucent draws (Phase 3 S8, docs/RENDERING.md,
 * "Transparency").
 *
 * Translucent groups blend with what is behind them and write no Z, so a
 * translucent object must be drawn after every opaque one and after every
 * translucent one behind it. The order is computed per object (the view depth
 * of its position) in update or setup code, never in a pinned drawing loop:
 * those loops draw their table or list as it stands. Within a mesh the groups
 * draw in their own order.
 *
 * Insertion sort, stable: started from last frame's order (a table keeps its
 * entries where the last sort put them), a moving camera costs about one
 * comparison per draw; the worst case, the order reversed, n * (n - 1) / 2.
 * Pure apart from the camera and mesh types: host-tested (test_draw_order.c).
 */

#include <stdbool.h>
#include <stdint.h>
#include "camera.h"

#define DRAW_ORDER_MAX 255      // draws per call: orders are uint8_t

// View depth of a point: its distance in front of the camera along the view
// direction (camera_update() sets position and view_dir)
static inline float draw_order_depth(const Camera *cam, const float p[3]) {
    return (p[0] - cam->position.x) * cam->view_dir.x + (p[1] - cam->position.y) * cam->view_dir.y +
           (p[2] - cam->position.z) * cam->view_dir.z;
}

// Sorts idx[0..n) from the farthest to the nearest, depth[idx[k]] being draw
// idx[k]'s view depth; draws of equal depth keep their order. Returns how
// many single moves the sort made (0: already in order).
int draw_order_sort(uint8_t *idx, int n, const float *depth);

// A permutation of 0..n-1 into order[] (n <= DRAW_ORDER_MAX): the opaque
// draws first, in their order, then the translucent ones (translucent[i]
// non-zero) from the farthest to the nearest by depth[i], which is read for
// translucent draws only; equal depths keep their order. Returns how many
// draws change place (order[i] != i).
int draw_order_back_to_front(const float *depth, const uint8_t *translucent, int n, uint8_t *order);

// The order applied to a table-driven scene's per-object table (the
// benchmark's, the showcase's: engine/instance_table.h), in place: n entries
// of `stride` bytes (at most TMEM_ORDER_MAX_STRIDE), each holding its world
// position as 3 floats at pos_offset and a `const Mesh *` at mesh_offset. An
// entry whose mesh is translucent (mesh_is_translucent()) moves behind the
// opaque ones, which keep their order (a grouping by texture,
// texture_order_table(), survives), and the translucent entries are sorted by
// their view depth from `cam`. Call it every frame the camera or the objects
// move, after camera_update(). Returns how many entries changed place.
int draw_order_table(void *table, int n, int stride, int pos_offset, int mesh_offset, const Camera *cam);

#endif

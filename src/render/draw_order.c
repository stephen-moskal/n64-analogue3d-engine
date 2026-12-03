#include "draw_order.h"
#include "mesh.h"
#include "tmem.h"
#include "../engine/hot.h"
#include <string.h>

// Back-to-front order of translucent draws (draw_order.h). No rendering
// calls: host-tested in test_draw_order.c.

int draw_order_sort(uint8_t *idx, int n, const float *depth) {
    int moves = 0;
    for (int k = 1; k < n; k++) {
        const uint8_t v = idx[k];
        const float d = depth[v];
        int j = k;
        // Strictly nearer only: an equal depth stays behind (stable)
        while (j > 0 && depth[idx[j - 1]] < d) {
            idx[j] = idx[j - 1];
            j--;
            moves++;
        }
        idx[j] = v;
    }
    return moves;
}

int draw_order_back_to_front(const float *depth, const uint8_t *translucent, int n, uint8_t *order) {
    assertf(n >= 0 && n <= DRAW_ORDER_MAX, "draw_order_back_to_front: %d draws", n);
    if (n <= 0 || n > DRAW_ORDER_MAX) return 0;
    int o = 0;
    for (int i = 0; i < n; i++) if (!translucent[i]) order[o++] = (uint8_t)i;
    const int first = o;
    for (int i = 0; i < n; i++) if (translucent[i]) order[o++] = (uint8_t)i;
    draw_order_sort(order + first, n - first, depth);
    int changed = 0;
    for (int i = 0; i < n; i++) changed += order[i] != i;
    return changed;
}

int draw_order_table(void *table, int n, int stride, int pos_offset, int mesh_offset, const Camera *cam) {
    assertf(n >= 0 && n <= DRAW_ORDER_MAX && stride > 0 && stride <= TMEM_ORDER_MAX_STRIDE &&
            pos_offset >= 0 && pos_offset + 3 * (int)sizeof(float) <= stride &&
            mesh_offset >= 0 && mesh_offset + (int)sizeof(const Mesh *) <= stride,
            "draw_order_table: %d entries of %d bytes", n, stride);
    if (n < 2 || n > DRAW_ORDER_MAX || stride <= 0 || stride > TMEM_ORDER_MAX_STRIDE) return 0;
    const uint8_t *base = table;
    // Fully written before they are read (depth only for translucent entries):
    // no pattern fill, which would cost more than the sort
    float depth[DRAW_ORDER_MAX] ENGINE_NOINIT;
    uint8_t translucent[DRAW_ORDER_MAX] ENGINE_NOINIT;
    uint8_t order[DRAW_ORDER_MAX] ENGINE_NOINIT;
    // One pass over the table, which also tells whether it is in order
    // already (last frame's sort, a camera that moved little): then nothing
    // else runs, which is most frames
    bool in_order = true, seen = false;
    float last = 0.0f;
    for (int i = 0; i < n; i++) {
        const uint8_t *e = base + i * stride;
        const Mesh *m;
        memcpy(&m, e + mesh_offset, sizeof(m));
        translucent[i] = mesh_is_translucent(m);
        if (translucent[i]) {
            float p[3];
            memcpy(p, e + pos_offset, sizeof(p));
            float d = draw_order_depth(cam, p);
            depth[i] = d;
            if (seen && d > last) in_order = false;
            last = d;
            seen = true;
        } else if (seen) {
            in_order = false;                   // an opaque entry after a translucent one
        }
    }
    if (in_order) return 0;
    int changed = draw_order_back_to_front(depth, translucent, n, order);
    if (changed) tmem_apply_order(table, n, stride, order);
    return changed;
}

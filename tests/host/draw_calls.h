#ifndef TEST_DRAW_CALLS_H
#define TEST_DRAW_CALLS_H

/*
 * Stand-ins for the drawing calls the engine's pinned loops make (Wave 5
 * WC8): mesh_draw() and the shadow calls need libdragon, so host tests link
 * these recorders instead (defined in test_instance.c, used by
 * test_instance.c and test_scene.c). Each call is recorded in order.
 */

#include "render/mesh.h"
#include "render/shadow.h"

enum { CALL_MESH, CALL_BLOB, CALL_PROJECTED, CALL_SHADOW_BEGIN, CALL_SHADOW_END };

typedef struct {
    int                kind;            // CALL_*
    const Mesh        *mesh;
    mat4_t             model;           // a copy: the loops pass a stack matrix
    const mat4_t      *model_ptr;       // where it was
    vec3_t             position;        // shadows: ShadowCaster.position
    float              bound;           // shadows: ShadowCaster.bound_radius
    const Camera      *cam;
    const LightConfig *light;
} DrawCall;

#define DRAW_CALLS_MAX 160
extern DrawCall draw_calls[DRAW_CALLS_MAX];
extern int      draw_call_count;
void draw_calls_reset(void);

#endif

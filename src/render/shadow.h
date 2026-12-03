#ifndef SHADOW_H
#define SHADOW_H

#include <libdragon.h>
#include "../math/vec3.h"
#include "camera.h"
#include "lighting.h"
#include "mesh.h"

// Blob shadows (shadow_draw_blob): a caster whose bound_radius is
// SHADOW_BLOB_REFERENCE_BOUND gets a blob of ShadowConfig.blob_radius, others
// one scaled by their bound (between half and twice that); a caster more than
// SHADOW_BLOB_MAX_HEIGHT above floor_y casts none. World units at the demo's
// scale. Constants of pinned code (shadow.c), compile-time only: -D in
// CFLAGS and a clean build (a #define in a game file does not reach
// shadow.c). A value that is not a round float can add a constant to
// shadow.o's pinned block (docs/CONFIG.md, tools/hot_data.py checks it)
#ifndef SHADOW_BLOB_REFERENCE_BOUND
#define SHADOW_BLOB_REFERENCE_BOUND 80.0f
#endif
#ifndef SHADOW_BLOB_MAX_HEIGHT
#define SHADOW_BLOB_MAX_HEIGHT      400.0f
#endif

// Shadow caster data (passed from scene to shadow system)
typedef struct {
    const Mesh   *mesh;         // Mesh geometry to project
    const mat4_t *model;        // World transform of the mesh
    vec3_t        position;     // Object world position (for blob center)
    float         bound_radius; // Bounding radius scaled (for blob sizing)
} ShadowCaster;

// Begin shadow pass: sets up RDP state for shadow rendering.
// Must be called after floor_draw(), before object rendering.
void shadow_begin(const Camera *cam, const LightConfig *light);

// Draw a blob shadow (dark quad) under the given caster
void shadow_draw_blob(const Camera *cam, const LightConfig *light,
                      const ShadowCaster *caster);

// Draw a projected shadow of the caster's mesh onto the floor plane
void shadow_draw_projected(const Camera *cam, const LightConfig *light,
                           const ShadowCaster *caster);

// End shadow pass
void shadow_end(void);

#endif

#ifndef INSTANCE_H
#define INSTANCE_H

/*
 * Drawing many objects from the engine's pinned table (Wave 5 WC8,
 * docs/RENDERING.md "Drawing many objects").
 *
 * A scene that draws dozens of meshes every frame fills a table in its
 * on_init / on_update and calls one engine function in its on_draw. The
 * loops that walk the table are pinned beside mesh_draw() and the shadow code
 * (src/engine/hot_text.ld): what each object costs is the same in every
 * build, with no ENGINE_HOT code, no hot_game.py entry and no linker-script
 * line in the game. The table is the engine's 2 KB block at a fixed D-cache
 * colour (engine/instance_table.h), so the per-object reads have a fixed
 * place too.
 *
 * Two layouts, one at a time (they share the block): whichever a scene fills
 * last is the table, and filling one empties the other.
 *  - Instance: position, scale and mesh, no rotation (32 bytes; 64 entries):
 *    grids of pillars, crates, trees. instance_draw(), and a shadow pass,
 *    instance_draw_shadows().
 *  - InstanceMatrixTable: a model matrix and a mesh (68 bytes; 22 entries):
 *    rotated or animated props, whose matrices are built in update code, once
 *    for those that stand still. instance_matrix_draw(). No shadow pass of the
 *    engine's: a scene draws their shadows from its own list (shadow_begin(),
 *    shadow_draw_blob() or shadow_draw_projected() per caster, shadow_end()).
 *
 * When: fill the table, and order it by texture, in on_init or on_update;
 * order it back to front at the top of on_draw, with scene_view_camera()
 * (the camera is final only after scene_update(); a camera_update() of your
 * own would run a follow camera twice). The drawing loops draw the table as
 * it stands. scene_init() empties both layouts before every on_init, so
 * nothing survives a scene switch or a soft reset. An entry keeps its mesh
 * pointer: the mesh must stay valid while an entry names it (clear or
 * truncate the table before mesh_cleanup() of a mesh it draws).
 */

#include <stdbool.h>
#include <stdint.h>
#include "../math/vec3.h"
#include "../engine/instance_table.h"
#include "camera.h"
#include "lighting.h"
#include "mesh.h"

// --- Position, scale and mesh ---

typedef struct {
    vec3_t      position;       // world position: the model matrix's translation
    vec3_t      scale;          // per axis, in the mesh's local frame; no rotation
    const Mesh *const mesh;     // never NULL (mesh_draw() reads it): set through instance_add(), instance_set()
                                //   or instance_set_mesh(), which refuse NULL; an empty finalized mesh draws nothing
    float       shadow_bound;   // the blob's size, ShadowCaster.bound_radius (shadow.h): instance_add() and
                                //   instance_set() set the mesh's bound radius times max(scale.x, scale.z),
                                //   the footprint; 0 draws a blob of ShadowConfig.blob_radius
} __attribute__((aligned(16))) Instance;
// On the N64; host tests have 8-byte pointers
_Static_assert(sizeof(void *) != 4 || sizeof(Instance) == 32,
               "an Instance is two D-cache lines (instance_draw reads both per object)");

// Entries the table holds, and how many a shadow pass reads at fixed colours:
// past INSTANCE_SHADOW_HOT the entries share colours with the projected
// shadows' scratch (engine/hot_data.ld), which costs a shadow per object more
// but draws the same
#define INSTANCE_MAX         (ENGINE_INSTANCE_TABLE_BYTES / (int)sizeof(Instance))   // 64
#define INSTANCE_SHADOW_HOT  (ENGINE_INSTANCE_TABLE_HOT / (int)sizeof(Instance))     // 48

// Appends an entry; returns its index, or -1 when the mesh is NULL or the
// table holds INSTANCE_MAX entries (debug builds log the first time). Empties
// the matrix layout if that was the table's.
int  instance_add(const Mesh *mesh, vec3_t position, vec3_t scale);
// Rewrites entry i (shadow_bound included); out of range: nothing
void instance_set(int i, const Mesh *mesh, vec3_t position, vec3_t scale);
// Entry i for direct writes in update code (a moving object's `position`, a
// blob's `shadow_bound`); NULL outside [0, instance_count()). The mesh is
// const here: change it with instance_set_mesh(). A direct write keeps
// shadow_bound as it was.
Instance *instance_get(int i);
// Entry i's mesh (a level of detail), shadow_bound kept; NULL or out of range:
// nothing (debug builds log a NULL the first time)
void instance_set_mesh(int i, const Mesh *mesh);
int  instance_count(void);
// Keeps the first n entries (0: none); n above the count changes nothing
void instance_truncate(int n);
void instance_clear(void);

// Draws every entry with mesh_draw(), in table order (pinned, D35). Pass the
// frame's scene_view_camera() / scene_view_light().
void instance_draw(const Camera *cam, const LightConfig *light);
// The shadow pass (call it after the floor, before the objects): nothing when
// light->shadow.mode is SHADOW_OFF, else shadow_begin(), every entry's shadow,
// blob or projected by the mode, and shadow_end(). Profiled as "shadows".
void instance_draw_shadows(const Camera *cam, const LightConfig *light);
// Only the entries' shadows (pinned), for a pass that also draws others
// between shadow_begin() and shadow_end() (scene_shadow_casters(), scene.h)
void instance_shadow_casters(const Camera *cam, const LightConfig *light);

// Orders the table. By texture (TMEM residency, texture_order_table(),
// render/texture.h), in on_init or on_update: every texture's entries
// together, those TMEM holds first. Back to front (translucency,
// draw_order_table(), render/draw_order.h), at the top of on_draw with
// scene_view_camera(), every frame the camera or the objects move: the
// translucent entries behind the opaque ones, farthest first, by the view
// depth of `position`; returns how many entries moved. A texture grouping
// survives the translucent order (opaque entries keep their order). Both move
// entries: an index kept from instance_add() names another entry afterwards.
void instance_order_by_texture(void);
int  instance_order_back_to_front(const Camera *cam);

// --- Model matrix and mesh ---

// The matrices and the mesh pointers are two arrays side by side, 68 bytes an
// entry: 22 entries fit the block's first ENGINE_INSTANCE_TABLE_HOT bytes (an
// entry holding both, 16-byte aligned, would take 80, and 19 would fit).
// Host tests, with 8-byte pointers, get 21.
#define INSTANCE_MATRIX_MAX (ENGINE_INSTANCE_TABLE_HOT / (int)(sizeof(mat4_t) + sizeof(const Mesh *)))   // 22
typedef struct {
    mat4_t      model[INSTANCE_MATRIX_MAX];
    const Mesh *mesh[INSTANCE_MATRIX_MAX];
} InstanceMatrixTable;
_Static_assert(sizeof(InstanceMatrixTable) <= ENGINE_INSTANCE_TABLE_HOT, "the matrix table stays in the block's hot part");

// Appends an entry (the matrix is copied; NULL: identity); returns its index,
// or -1 when the mesh is NULL or the table holds INSTANCE_MATRIX_MAX entries
// (debug builds log the first time). Empties the position layout if that was
// the table's.
int  instance_matrix_add(const Mesh *mesh, const mat4_t *model);
// Entry i's matrix for writing in update code (mat4_from_srt() straight into
// it); NULL outside [0, instance_matrix_count()). The meshes are read and set
// through the two calls below only, which refuse NULL
mat4_t *instance_matrix_model(int i);
const Mesh *instance_matrix_mesh(int i);
// Entry i's mesh (a level of detail); out of range: nothing
void instance_matrix_set_mesh(int i, const Mesh *mesh);
int  instance_matrix_count(void);
void instance_matrix_truncate(int n);
void instance_matrix_clear(void);

// Draws every entry with mesh_draw(), in table order (pinned)
void instance_matrix_draw(const Camera *cam, const LightConfig *light);

// The orders above for the matrix layout, at the same places (by texture in
// update code, back to front at the top of on_draw): by the view depth of each
// matrix's translation. Both arrays move together.
void instance_matrix_order_by_texture(void);
int  instance_matrix_order_back_to_front(const Camera *cam);

#endif

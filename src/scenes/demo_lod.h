#ifndef DEMO_LOD_H
#define DEMO_LOD_H

/*
 * The demo's levels of detail (ROADMAP_v2 Phase 3 S10, docs/LOD.md): four
 * boulders around the play area (rom:/meshes/boulder*.mesh) and the sphere
 * and the physics ball (the C sphere, then rom:/meshes/sphere_lod1/2.mesh),
 * under the Settings tab's LOD option (Off / On / Tint).
 *
 * Every frame demo_lod_update() picks a level for each mesh object whose
 * mesh is a level of one of the chains and writes it into the object's mesh
 * pointer, the one the pinned object_draw() reads. demo_scene.c's mesh
 * objects (SCENE_OBJ_CASTS_SHADOW) keep that pointer as the first member of
 * their ObjectData (asserted there).
 */

#include <stdbool.h>
#include "../scene/scene.h"
#include "../render/mesh.h"

// The LOD option's values (game_settings.c)
enum { DEMO_LOD_OFF, DEMO_LOD_ON, DEMO_LOD_TINT };

// The demo's spawn_object(): a selectable, shadow-casting mesh object;
// returns its index or -1
typedef int (*DemoSpawnFn)(Scene *scene, const char *name, const Mesh *mesh, vec3_t pos,
                           vec3_t scale, bool auto_rotate, float rot_speed_x, float rot_speed_y);

// After mesh_defs_init(): loads the chains and spawns the boulders
void demo_lod_init(Scene *scene, DemoSpawnFn spawn);
// In the demo's update, after the options: the LOD option and every mesh
// object's level (the eye is the camera of the last frame)
void demo_lod_update(Scene *scene);
// Frees the chains (the objects pointing at them go with the scene)
void demo_lod_cleanup(void);

#endif

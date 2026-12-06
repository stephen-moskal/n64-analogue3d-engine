#ifndef TERRAIN_EXAMPLE_H
#define TERRAIN_EXAMPLE_H

// What the terrain example's files share (docs/TERRAIN.md): its actions, its
// options, its scene, the meshes it draws the field with, and the handle its
// self-check (terrain_check.c) has on the scene

#include "scene/scene.h"
#include "input/action.h"
#include "engine/engine_options.h"
#include "collision/heightfield.h"
#include "collision/walker.h"
#include "physics/physics.h"

// The game's actions: ids from ACTION_GAME_FIRST
enum { ACT_MOVE_X = ACTION_GAME_FIRST, ACT_MOVE_Z, ACT_ORBIT, ACT_DROP, ACT_MENU };

// The Start menu's options: rows of the table in main.c
enum { OPT_FRAME_RATE, OPT_GRID, OPT_COUNT };
extern const EngineOptionIds terrain_engine_options;

Scene *terrain_scene_get(void);

// The field drawn by the CPU path (terrain_mesh.c): TERRAIN_TILE_CELLS square
// cells to a mesh, two triangles a cell, the cells steeper than `steep` in a
// second material, holes left out. Returns the meshes made (finalized; free
// them with mesh_cleanup())
#define TERRAIN_TILE_CELLS 4
int terrain_mesh_build(const HeightField *hf, Mesh *tiles, int max_tiles, float steep);

// The self-check's handle on the scene (terrain_check.c)
typedef struct {
    const HeightField *field;
    const CollisionWorld *world;
    vec3_t feet;                        // the walker's
    WalkerResult last;                  // its last move
    const PhysicsBody *ball;            // NULL before the first drop
    float ball_radius;
    int grid_lines;                     // the lines the field's grid drew last frame (0: off)
} TerrainView;
void terrain_view(TerrainView *out);
void terrain_walk_to(const vec3_t *target);    // walk there at walking speed; NULL: the stick again
void terrain_drop_ball(float x, float z);       // above the ground there
void terrain_show_grid(bool on);                // the field's debug drawing (heightfield_debug.h)

// Debug builds: rows in the log; TOUR builds: the unattended check (terrain_check.c)
void terrain_check_frame(float dt);

#endif

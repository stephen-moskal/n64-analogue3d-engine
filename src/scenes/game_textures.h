#ifndef GAME_TEXTURES_H
#define GAME_TEXTURES_H

/*
 * The demo game's texture slots (render/texture.h; until Wave 5 the cube
 * faces' paths and slots were engine constants, audit finding F14). Slots
 * 0-5: the cube's faces, 6-7: the billboards, 8-15: the textures of runtime
 * meshes, loaded on demand by the engine's resolver (render/mesh_textures.h,
 * its default range) in the Showcase and the mesh viewer.
 */

#include "../render/cube.h"

enum {
    TEX_CUBE_FRONT, TEX_CUBE_BACK, TEX_CUBE_TOP, TEX_CUBE_BOTTOM, TEX_CUBE_RIGHT, TEX_CUBE_LEFT,
    TEX_BILLBOARD_MARKER,
    TEX_BILLBOARD_TREE,
};

// Sprite sheets (Phase 3 S7b, render/anim_texture.h), loaded on demand into
// the lowest free slot of a range: the Legacy scene and the benchmark into
// 8-15 (no runtime meshes there), the Showcase into 0-7 (its meshes'
// textures take 8-15, its scene declares none)
#define GAME_SHEET_SLOT_LO          8
#define GAME_SHEET_SLOT_HI          15
#define GAME_SHOWCASE_SHEET_SLOT_LO 0
#define GAME_SHOWCASE_SHEET_SLOT_HI 7

// The cube's faces for a Scene initialiser, in CubeFace order:
//   .texture_paths = { GAME_CUBE_FACE_PATHS, ... }, .texture_slots = { GAME_CUBE_FACE_SLOTS, ... }
#define GAME_CUBE_FACE_PATHS \
    "rom:/face_front.sprite", "rom:/face_back.sprite", "rom:/face_top.sprite", \
    "rom:/face_bottom.sprite", "rom:/face_right.sprite", "rom:/face_left.sprite"
#define GAME_CUBE_FACE_SLOTS \
    TEX_CUBE_FRONT, TEX_CUBE_BACK, TEX_CUBE_TOP, TEX_CUBE_BOTTOM, TEX_CUBE_RIGHT, TEX_CUBE_LEFT
#define GAME_CUBE_FACE_COUNT 6

// cube_init()'s argument: each face's slot
extern const int game_cube_slots[CUBE_FACES];

// The faces into their slots, for code that loads by hand instead of
// declaring them in its Scene (the benchmark). Asserts on a face that does
// not load (debug builds).
void game_textures_load_cube(void);

#endif

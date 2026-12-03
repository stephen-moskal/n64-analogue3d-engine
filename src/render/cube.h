#ifndef CUBE_H
#define CUBE_H

#include <libdragon.h>
#include "mesh.h"
#include "lighting.h"
#include "camera.h"

// A unit cube (-1..1 on each axis), one face group and one material per
// face, each face tinted with its own base colour (docs/MESH_SYSTEM.md,
// "The cube"). Its faces, in the order cube_init() takes their textures:
typedef enum {
    CUBE_FACE_FRONT,    // +Z
    CUBE_FACE_BACK,     // -Z
    CUBE_FACE_TOP,      // +Y
    CUBE_FACE_BOTTOM,   // -Y
    CUBE_FACE_RIGHT,    // +X
    CUBE_FACE_LEFT,     // -X
    CUBE_FACES
} CubeFace;

// Builds the cube. face_slots[CUBE_FACE_*] is the texture slot each face
// shows (texture.h), multiplied by the face's colour; a slot outside
// 0..TEX_MAX_SLOTS-1 (a negative one, say), or face_slots NULL, draws that
// face flat in its colour. Each face's texture
// coordinates span the sprite its slot holds at this call, so load the
// textures first (a scene's declared textures are loaded before its on_init);
// a face whose slot is empty then gets them for TEX_SIZE_DEFAULT x
// TEX_SIZE_DEFAULT texels (debug builds log it). One cube at a time: a
// second cube_init() needs a cube_cleanup() first.
void cube_init(const int face_slots[CUBE_FACES]);
void cube_cleanup(void);

// Returns pointer to the static cube mesh (valid after cube_init)
const Mesh *cube_get_mesh(void);

#endif

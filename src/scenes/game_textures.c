#include "game_textures.h"
#include <libdragon.h>
#include "../render/texture.h"

_Static_assert(GAME_CUBE_FACE_COUNT == CUBE_FACES, "a path and a slot for every face of the cube");

const int game_cube_slots[CUBE_FACES] = { GAME_CUBE_FACE_SLOTS };

static const char *const cube_face_paths[CUBE_FACES] = { GAME_CUBE_FACE_PATHS };

void game_textures_load_cube(void) {
    for (int f = 0; f < CUBE_FACES; f++) {
        bool ok = texture_load_slot(game_cube_slots[f], cube_face_paths[f]);
        assertf(ok, "Failed to load %s", cube_face_paths[f]);
        (void)ok;   // assertf is compiled out in release
    }
}

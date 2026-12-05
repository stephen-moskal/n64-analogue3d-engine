#ifndef MODEL_T3D_H
#define MODEL_T3D_H

// The engine's one door to Tiny3D's headers (Phase 4 T1, docs/RENDER_PATHS.md).
// Tiny3D (external/tiny3d, MIT, pinned by commit) is written in C23; its
// public headers compile under the engine's gnu17 -Wall -Werror unchanged
// (the spike T0: no pragma needed). They use C23 [[deprecated]] on a few
// viewport fields, so touching one of those warns, and the CI fails.
//
// Only src/model/ and a game's own files see Tiny3D's include path (the
// Makefile gives it to them when Tiny3D is switched on), and only this file
// includes its headers in the engine (tools/check_boundary.sh): a game
// includes model/model.h, which includes this.

#include <t3d/t3d.h>
#include <t3d/t3dmath.h>
#include "../render/camera.h"

// The camera bridge copies the engine's matrices into Tiny3D's as they are:
// both are column-major float[4][4] (m[col][row]) with OpenGL's conventions
_Static_assert(sizeof(T3DMat4) == sizeof(mat4_t), "T3DMat4 and mat4_t must have one layout (model.c copies one into the other)");
// The matrix ring hands out slots of this size and alignment (model.h)
_Static_assert(sizeof(T3DMat4FP) == 64 && _Alignof(T3DMat4FP) == 16, "T3DMat4FP: 64 bytes, 16-aligned");

#endif

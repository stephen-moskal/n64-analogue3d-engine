#ifndef MESH_LOAD_H
#define MESH_LOAD_H

/*
 * Runtime mesh assets (ROADMAP_v2 Phase 3 S4, docs/MESH_SYSTEM.md). A mesh
 * authored in Blender is exported as JSON (assets/meshes/<name>.json), built
 * by tools/mesh_build.py into filesystem/meshes/<name>.mesh (the MSH1
 * format), and loaded here into an ordinary Mesh: the loader validates the
 * file, then builds through the mesh builder, so mesh_finalize() gives the
 * loaded mesh its group vertex ranges and draw header like any C mesh.
 *
 * A loaded mesh is drawn with mesh_draw() and freed with mesh_cleanup().
 * Pure C (no rendering dependencies): mesh_parse() is in the host tests.
 */

#include <stddef.h>
#include "mesh.h"

typedef enum {
    MESH_LOAD_OK,
    MESH_LOAD_IO,           // the file could not be opened or read
    MESH_LOAD_FORMAT,       // not an MSH1 file, truncated, or inconsistent
    MESH_LOAD_VERSION,      // an MSH1 version this loader does not know
    MESH_LOAD_CRC,          // checksum mismatch
    MESH_LOAD_LIMIT,        // over an engine limit (mesh.h MESH_MAX_*)
    MESH_LOAD_TEXTURE,      // reserved: a texture the caller requires is missing
    MESH_LOAD_NOMEM,
} MeshLoadStatus;

// Maps a texture name of the file (the sprite's base name, e.g. "face_top")
// to a texture slot (render/texture.h); w and h are the size in texels the
// mesh's coordinates were made for. Returns the slot, or < 0 when it has
// none: the material then falls back to flat colour, with a warning in the
// log. A NULL resolver resolves nothing.
typedef int (*MeshTextureResolver)(const char *name, int w, int h, void *ctx);

// Builds `out` from an MSH1 file in memory. `out` needs no mesh_init(); on
// any status but MESH_LOAD_OK it is left cleaned up (drawing it draws
// nothing).
MeshLoadStatus mesh_parse(Mesh *out, const void *data, size_t size,
                          MeshTextureResolver resolve, void *ctx);

// The same from a file, e.g. "rom:/meshes/crate.mesh"
MeshLoadStatus mesh_load(Mesh *out, const char *rom_path,
                         MeshTextureResolver resolve, void *ctx);

const char *mesh_load_status_name(MeshLoadStatus status);

#endif

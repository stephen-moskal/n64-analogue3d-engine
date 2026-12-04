#ifndef VIEWER_SCENE_H
#define VIEWER_SCENE_H

/*
 * Mesh viewer (ROADMAP_v2 Phase 3 S4, docs/VIEWER.md): a developer's scene
 * that shows one mesh at a time, the built-in shapes and then every
 * .mesh file in rom:/meshes/, with its counts, load cost, heap, geometry block
 * colours and draw time. Entered and left through Start > Debug > Scene, like
 * every scene: Start opens the Start menu here too (scenes/game_menu.h).
 *
 * The file-system side of runtime meshes, shared with Bench = Assets
 * (bench_assets.c), is here too: the directory scan and the measured load,
 * whose sprites the engine's resolver (render/mesh_textures.h) loads into
 * texture slots 8-15 on demand. The two are different scenes, never live
 * together, and each frees the loaded mesh in its cleanup, so they share one
 * file list and one loaded mesh.
 */

#include <stdbool.h>
#include <stdint.h>
#include "../scene/scene.h"
#include "../render/mesh_load.h"
#include "../render/mesh_textures.h"
#include "asset_view.h"

Scene *viewer_scene_get(void);

// Scans rom:/meshes/ again and returns its .mesh files, sorted (empty when
// the directory is missing). The list stays valid until the next scan.
const AssetList *viewer_scan_meshes(void);

// One load of rom:/meshes/<name>, measured
typedef struct {
    MeshLoadStatus status;
    int      file_bytes;        // -1: not in the ROM (status MESH_LOAD_IO, mesh_load() not called)
    uint32_t load_us;           // mesh_load(), its texture loads included (not the size checks)
    int      heap_bytes;        // heap the mesh kept (its geometry block, the placement offset)
    int      tex_bytes;         // heap the sprites its materials loaded kept
    int      tex_missing;       // materials left flat: sprite missing or too big for TMEM, no slot left
    int      tex_size;          // materials left flat: the sprite's size is not the mesh's
} AssetLoad;

// The one runtime mesh loaded at a time
typedef struct {
    Mesh          mesh;         // drawable when load.status == MESH_LOAD_OK and mesh.draw is set
    MeshTextures  tex;          // its sprites, slots 8-15 (the resolver's default range)
    AssetLoad     load;
    bool          live;         // mesh needs mesh_cleanup()
} AssetSlot;

// Frees the mesh loaded before, then mesh_placement_reset() and mesh_load()
// with the engine's resolver (mesh_textures_resolve): the mesh is placed like
// the first mesh of a scene. Texture requests are logged as `tex_row` rows
// (debug builds). The last mesh's sprites go back to the heap once the RDP is
// past the frames that use them (texture_free_slot, D43): no wait. Call from
// update code.
const AssetSlot *viewer_load_mesh(const char *name, const char *tex_row);

// Frees the loaded mesh and its sprites (the same way); harmless when none
void viewer_free_mesh(void);

// Asks the viewer to show the entry of this name (a built-in shape's name or
// a mesh file's, with or without ".mesh") at its next update; an unknown name
// changes nothing. For scripted runs (the screenshot tour): a player steps
// through the list with D-Left / D-Right. The string must stay valid until then.
void viewer_scene_request(const char *name);

#endif

#ifndef VIEWER_SCENE_H
#define VIEWER_SCENE_H

/*
 * Mesh viewer (ROADMAP_v2 Phase 3 S4, docs/VIEWER.md): a developer's scene
 * that shows one mesh at a time, the built-in shapes and then every
 * .mesh file in rom:/meshes/, with its counts, load cost, heap, geometry block
 * colours and draw time. Entered from Start > Debug > Scene = Viewer; Start
 * leaves it (main.c returns to the Showcase once viewer_scene_finished()).
 *
 * The file-system side of runtime meshes, shared with Bench = Assets
 * (bench_assets.c), is here too: the directory scan, the measured load and
 * the texture resolver that loads sprites into slots 8-15 on demand. The two
 * are different scenes, never live together, and each frees the loaded mesh
 * in its cleanup, so they share one file list and one loaded mesh.
 */

#include <stdbool.h>
#include <stdint.h>
#include "../scene/scene.h"
#include "../render/mesh_load.h"
#include "asset_view.h"

Scene *viewer_scene_get(void);
bool   viewer_scene_finished(void);     // Start was pressed: back to the Showcase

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
    AssetTextures tex;          // its sprites, slots 8-15
    AssetLoad     load;
    bool          live;         // mesh needs mesh_cleanup()
} AssetSlot;

// Frees the mesh loaded before, then mesh_placement_reset() and mesh_load()
// with viewer_resolve_texture: the mesh is placed like the first mesh of a
// scene. Texture requests are logged as `tex_row` rows (debug builds). Waits
// for the RDP when the last mesh had sprites: call from update code, never
// while a frame is recorded.
const AssetSlot *viewer_load_mesh(const char *name, const char *tex_row);

// Frees the loaded mesh and its sprites (the same wait); harmless when none
void viewer_free_mesh(void);

// The MeshTextureResolver (ctx: an AssetTextures): rom:/<name>.sprite into
// texture slots 8-15, one slot per distinct name, when the sprite is the
// w x h texels the mesh was made for. -1 (the material is drawn flat) when it
// is missing, another size, too big for TMEM, or the slots are used up.
int  viewer_resolve_texture(const char *name, int w, int h, void *ctx);

#endif

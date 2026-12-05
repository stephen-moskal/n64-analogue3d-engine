#ifndef ASSET_VIEW_H
#define ASSET_VIEW_H

/*
 * Runtime mesh assets as the mesh viewer (viewer_scene.c) and Bench = Assets
 * (bench_assets.c) see them: the list of rom:/meshes/ files, the fit of a
 * mesh to a view, its geometry block's D-cache colours and its counts. The
 * texture slots its materials load on demand are the engine's resolver's
 * (render/mesh_textures.h; here until Wave 5).
 *
 * Pure C (no libdragon calls): host-tested in tests/host/test_asset_view.c.
 * The file system and texture side is in viewer_scene.c. docs/VIEWER.md.
 */

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "../math/vec3.h"
#include "../render/mesh.h"

// --- The file list ---

#define ASSET_DIR       "rom:/meshes"
#define ASSET_SUFFIX    ".mesh"
#define ASSET_LIST_MAX  32      // files listed: the first 32 in name order
#define ASSET_NAME_MAX  48      // bytes per file name, the terminator included

typedef struct {
    char names[ASSET_LIST_MAX][ASSET_NAME_MAX];
    int  count;
    int  dropped;               // .mesh files left out: past the cap or names too long
} AssetList;

void asset_list_clear(AssetList *list);

// A directory entry. A name ending in ".mesh" is inserted in strcmp order;
// when the list is full the name that sorts last is dropped, so the list
// holds the first ASSET_LIST_MAX names whatever order the directory returns
// them in. Returns true when the name is in the list afterwards.
bool asset_list_add(AssetList *list, const char *name);

// Index of a name, or -1
int  asset_list_find(const AssetList *list, const char *name);

// --- Fit to a view ---
// A mesh is drawn at a uniform scale that gives its bounding sphere the same
// radius whatever the mesh's own units, standing on the floor (its lowest
// vertex on floor_y) with its bounding centre above the origin, also while it
// turns about Y (the viewer's turntable).

typedef struct {
    float  scale;               // uniform scale
    vec3_t center;              // local bounding centre times the scale
    float  base_y;              // world y of the local origin
} AssetFit;

// radius: the world radius the bounding sphere gets. A mesh without bounds
// (radius <= 0: empty or not loaded) gets scale 1.
AssetFit asset_fit(vec3_t bound_center, float bound_radius, float min_y,
                   float radius, float floor_y);

// The translation for mat4_from_srt(scale, 0, yaw, 0, translation): the
// bounding centre over the origin with the mesh turned by yaw about Y
vec3_t asset_fit_position(const AssetFit *fit, float yaw);

// The bounding centre in world space (where the camera looks)
vec3_t asset_fit_target(const AssetFit *fit);

// Lowest local y of n vertices (0 for none)
float asset_min_y(const MeshVertex *vertices, int n);

// --- Geometry block ---
// mesh_finalize() puts everything drawing reads in one block at a chosen
// D-cache colour (engine/hot.h, D26). Colour = address & 0x1FF0 (the 8 KB
// direct-mapped D-cache, 16-byte lines).

typedef struct {
    uint32_t colour_lo;         // first colour
    uint32_t colour_hi;         // end colour (exclusive), wrapped into 0x0000-0x1FF0: below
                                // colour_lo when the block wraps; ENGINE_DCACHE_BYTES (0x2000)
                                // when it covers every colour (`all`)
    bool     all;               // 8 KB or more: the block covers every colour
    int      bytes;             // whole 16-byte lines
    int      past_max;          // bytes beyond ENGINE_GEOMETRY_COLOUR_MAX (0: in the clean range)
} AssetBlock;

// The block [start, end)
AssetBlock asset_block(uintptr_t start, uintptr_t end);

// A finalized mesh's block: from mesh->draw to the end of its indices (all
// zero without a draw header)
AssetBlock asset_mesh_block(const Mesh *mesh);

// --- Counts ---

typedef struct {
    int vertices, triangles, groups;
    int planar, curved;         // face groups lit once / per triangle
    int materials, flat, textured;
    int smooth;                 // materials shaded smooth (Gouraud, Phase 3 S5)
    char shading[MESH_MAX_MATERIALS + 1];   // per material in order: 'S' smooth, 'F' flat
} AssetCounts;

AssetCounts asset_counts(const Mesh *mesh);

// --- HUD lines ---
// The viewer's HUD lines, formatted here so the host tests can check them at
// the largest values: a cached UI slot holds ASSET_HUD_CHARS characters
// (UI_SLOT_TEXT - 1, ui/ui_layer.h; the viewer asserts they agree). Each
// writes at most `n` bytes; the bool ones return true for the warning colour.

#define ASSET_HUD_CHARS 39

// "3/13  builtin: pyramid"; a name too long for the slot ends in '~'
void asset_hud_title(char *buf, size_t n, int index, int count, bool builtin, const char *name);
// "V:240 T:80 G:8 planar:0 curved:8"
void asset_hud_geometry(char *buf, size_t n, const AssetCounts *c);
// "MAT:2 tex:1 SH:SF  loaded ok" (SH: each material's shading, S smooth or F
// flat; "SH:all flat" while the shading override draws them all flat),
// "... size:1 miss:0" when materials were left untextured (warning),
// "LOAD FAILED: crc" (warning)
bool asset_hud_materials(char *buf, size_t n, const AssetCounts *c, bool builtin, bool ok,
                         const char *status, int tex_missing, int tex_size, bool all_flat);
// "LOAD 1234us  HEAP 4632B  FILE 1979B"; heap -1: a built-in shape
void asset_hud_load(char *buf, size_t n, uint32_t load_us, int heap_bytes, int file_bytes);
// "BLOCK 0520-1BD0 5808B >MAX+2736" (warning past MAX), "BLOCK 0520-ALL 8704B ..."
bool asset_hud_block(char *buf, size_t n, const AssetBlock *b);
// "DRAW 530 us  FPS 60  CPU 4.7 ms"
void asset_hud_perf(char *buf, size_t n, float draw_us, float fps, float cpu_ms);

// --- Tiny3D models (Phase 4 T4) ---
// Builds with Tiny3D on list rom:/models/*.t3dm after the meshes and show a
// model with these lines. Inline, so that a build without Tiny3D, which never
// calls them, is the build it was (an unused static inline function leaves
// no code or string behind); the host tests call them (test_model_view.c).

#define ASSET_MODEL_DIR     "rom:/models"
#define ASSET_MODEL_SUFFIX  ".t3dm"

// A model's counts and box as the viewer shows them: filled from the module's
// Model, plain numbers here (this file needs no Tiny3D header)
typedef struct {
    int   parts, translucent, materials, textures;
    long  triangles, vertices;
    float min[3], max[3];               // its box, engine units
} AssetModelCounts;

// A directory entry ending in ASSET_MODEL_SUFFIX, inserted as
// asset_list_add() inserts a mesh's name; its name without the suffix, for
// the HUD's title (asset_hud_title() strips only ".mesh"), is
// asset_model_title_name()
static inline bool asset_list_add_model(AssetList *list, const char *name) {
    const size_t n = strlen(name), s = strlen(ASSET_MODEL_SUFFIX);
    if (n <= s || strcmp(name + n - s, ASSET_MODEL_SUFFIX) != 0) return false;
    if (n >= ASSET_NAME_MAX) { list->dropped++; return false; }
    if (asset_list_find(list, name) >= 0) return true;
    int at = list->count;
    while (at > 0 && strcmp(list->names[at - 1], name) > 0) at--;
    if (list->count == ASSET_LIST_MAX) {
        list->dropped++;
        if (at == ASSET_LIST_MAX) return false;
        list->count--;
    }
    memmove(list->names[at + 1], list->names[at], (size_t)(list->count - at) * ASSET_NAME_MAX);
    strcpy(list->names[at], name);
    list->count++;
    return true;
}

// The name without ASSET_MODEL_SUFFIX into buf (n bytes)
static inline void asset_model_title_name(char *buf, size_t n, const char *name) {
    size_t len = strlen(name), s = strlen(ASSET_MODEL_SUFFIX);
    if (len > s && strcmp(name + len - s, ASSET_MODEL_SUFFIX) == 0) len -= s;
    snprintf(buf, n, "%.*s", (int)len, name);
}

// "P:2 T:38 V:76 M:2 X:1": parts, triangles, vertices transformed,
// materials, translucent parts (the geometry line)
static inline void asset_hud_model(char *buf, size_t n, const AssetModelCounts *c) {
    snprintf(buf, n, "P:%d T:%ld V:%ld M:%d X:%d", c->parts, c->triangles, c->vertices, c->materials,
             c->translucent);
}

// "Tiny3D  TEX:2  LIT" (UNLIT: the pass without lights, C-Right), or "LOAD
// FAILED (see the log)", true then: the warning colour (the materials line)
static inline bool asset_hud_model_status(char *buf, size_t n, const AssetModelCounts *c, bool ok, bool unlit) {
    if (!ok) {
        snprintf(buf, n, "LOAD FAILED (see the log)");
        return true;
    }
    snprintf(buf, n, "Tiny3D  TEX:%d  %s", c->textures, unlit ? "UNLIT" : "LIT");
    return false;
}

// "BOX 96x154x18 Y0..154": the box's size, its height range (the block line)
static inline void asset_hud_box(char *buf, size_t n, const AssetModelCounts *c) {
    snprintf(buf, n, "BOX %.0fx%.0fx%.0f Y%.0f..%.0f", (double)(c->max[0] - c->min[0]),
             (double)(c->max[1] - c->min[1]), (double)(c->max[2] - c->min[2]), (double)c->min[1],
             (double)c->max[1]);
}

#endif

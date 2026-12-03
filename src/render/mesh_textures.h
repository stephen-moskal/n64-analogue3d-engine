#ifndef MESH_TEXTURES_H
#define MESH_TEXTURES_H

/*
 * Textures for runtime meshes (docs/MESH_SYSTEM.md, "The textures of a
 * runtime mesh"; Wave 5 WC7, audit finding F15). mesh_load() asks a
 * MeshTextureResolver (mesh_load.h) for each textured material's sprite, by
 * name and with the size in texels its texture coordinates were made for.
 * mesh_textures_resolve() is such a resolver: it loads the sprite
 * <prefix><name><suffix> ("rom:/<name>.sprite" by default) into the lowest
 * free texture slot of a range (texture_load(), texture.h), one slot per
 * distinct name, shared by every material and mesh it resolves, and records
 * what it loaded so that one call frees it all. A material whose sprite is
 * missing, another size, too big for TMEM, or finds no slot or table entry
 * left is drawn flat in its base colour; the load still succeeds. Debug
 * builds log one row per request (below).
 *
 *   static MeshTextures crate_tex;
 *   static Mesh crate;
 *   // on_init
 *   mesh_textures_init(&crate_tex, NULL);                   // the defaults
 *   mesh_load(&crate, "rom:/meshes/crate.mesh", mesh_textures_resolve, &crate_tex);
 *   // on_cleanup
 *   mesh_cleanup(&crate);
 *   mesh_textures_free(&crate_tex);
 *
 * The table (mesh_textures.c) is pure C, host-tested; the loading
 * (mesh_textures_load.c) uses the texture module.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "texture.h"
#include "mesh_load.h"

// --- Defaults (a game sets its own in a MeshTexturesConfig, or with -D) ---
#ifndef MESH_TEXTURES_PREFIX_DEFAULT
#define MESH_TEXTURES_PREFIX_DEFAULT  "rom:/"       // the sprite's path: prefix, name, suffix
#endif
#ifndef MESH_TEXTURES_SUFFIX_DEFAULT
#define MESH_TEXTURES_SUFFIX_DEFAULT  ".sprite"
#endif
#ifndef MESH_TEXTURES_SLOT_LO_DEFAULT
#define MESH_TEXTURES_SLOT_LO_DEFAULT (TEX_MAX_SLOTS / 2)   // the slots it may load into: the upper half
#endif
#ifndef MESH_TEXTURES_SLOT_HI_DEFAULT
#define MESH_TEXTURES_SLOT_HI_DEFAULT (TEX_MAX_SLOTS - 1)
#endif
#ifndef MESH_TEXTURES_ROW_DEFAULT
#define MESH_TEXTURES_ROW_DEFAULT     "MESH_TEX"    // the debug log rows' name
#endif

// --- Limits ---
#ifndef MESH_TEXTURES_MAX
#define MESH_TEXTURES_MAX  8        // distinct sprites one MeshTextures tracks (~37 B each)
#endif
#define MESH_TEXTURES_NAME 32       // bytes per sprite name, the terminator included
#define MESH_TEXTURES_PATH 96       // bytes of a sprite's path, the terminator included

typedef struct {
    const char *prefix;         // before the name (NULL: MESH_TEXTURES_PREFIX_DEFAULT)
    const char *suffix;         // after it (NULL: MESH_TEXTURES_SUFFIX_DEFAULT)
    int         slot_lo;        // the texture slots it may load into, both included (texture_load())
    int         slot_hi;
    const char *log_row;        // debug log rows' name (NULL: MESH_TEXTURES_ROW_DEFAULT)
} MeshTexturesConfig;

#define MESH_TEXTURES_CONFIG_DEFAULT_FIELDS                                              \
    .prefix = MESH_TEXTURES_PREFIX_DEFAULT, .suffix = MESH_TEXTURES_SUFFIX_DEFAULT,      \
    .slot_lo = MESH_TEXTURES_SLOT_LO_DEFAULT, .slot_hi = MESH_TEXTURES_SLOT_HI_DEFAULT,  \
    .log_row = MESH_TEXTURES_ROW_DEFAULT
// The defaults with the fields you name after them (a later field wins):
//   mesh_textures_init(&t, &MESH_TEXTURES_CONFIG(.prefix = "rom:/props/", .slot_lo = 10));
#define MESH_TEXTURES_CONFIG(...)    ((MeshTexturesConfig){MESH_TEXTURES_CONFIG_DEFAULT_FIELDS, __VA_ARGS__})
#define MESH_TEXTURES_CONFIG_DEFAULT ((MeshTexturesConfig){MESH_TEXTURES_CONFIG_DEFAULT_FIELDS})

// What one resolver loaded; the counts are since mesh_textures_init() or
// mesh_textures_free()
typedef struct {
    MeshTexturesConfig cfg;
    char     name[MESH_TEXTURES_MAX][MESH_TEXTURES_NAME];   // "" = a free entry
    int8_t   slot[MESH_TEXTURES_MAX];                       // the texture slot each entry's sprite is in
    uint16_t w[MESH_TEXTURES_MAX], h[MESH_TEXTURES_MAX];    // its size in texels
    int      bytes;             // heap the loaded sprites took
    int      loaded;            // distinct sprites loaded
    int      failed;            // requests left flat: sprite missing or too big for TMEM, no slot or entry left
    int      mismatched;        // requests left flat: the sprite is not the size the mesh's coordinates expect
    uint32_t check_ticks;       // TICKS spent checking sprites before loading them (not the loads)
} MeshTextures;

// Starts empty with a configuration (NULL: MESH_TEXTURES_CONFIG_DEFAULT; NULL
// strings in it take their defaults). Frees nothing: mesh_textures_free()
// what it loaded before.
void mesh_textures_init(MeshTextures *t, const MeshTexturesConfig *cfg);

// The MeshTextureResolver (mesh_load.h); ctx is a MeshTextures. The slot of
// the sprite `name` (loaded now, or by an earlier material), or -1: the
// material is drawn flat. Load code only: it reads the ROM. Debug builds log
// <log_row>,<name>,<result>,<sprite w>,<sprite h>,<mesh w>,<mesh h>,<slot>
// per request, result ok, size, missing, tmem or noslot (-1: not known).
int  mesh_textures_resolve(const char *name, int w, int h, void *ctx);

// Frees every slot it loaded (texture_free_slot(): each sprite goes back to
// the heap once the RDP is past the frames that may use it, D43; no wait)
// and empties the table and the counts; the configuration stays. Harmless
// when it loaded nothing. Free it after the meshes it resolved are cleaned up
// (or no longer drawn): their materials keep the slot numbers, so a mesh
// drawn after this asserts in texture_bind() in debug builds ("slot is not
// loaded") and, in release, draws with whatever texture TILE0 holds, or with
// the texture a later load puts in that slot.
void mesh_textures_free(MeshTextures *t);

// --- The table (pure: mesh_textures_resolve()'s bookkeeping, host-tested) ---

// The entry for a sprite name: the one it has (*fresh = false), else a free
// one, recorded (*fresh = true: load it). -1 when every entry is taken or the
// name is empty or too long.
int  mesh_textures_assign(MeshTextures *t, const char *name, bool *fresh);
// Records the slot and size of the sprite an entry loaded
void mesh_textures_set_loaded(MeshTextures *t, int index, int slot, int w, int h);
// Whether an entry holds a sprite of w x h texels
bool mesh_textures_size_matches(const MeshTextures *t, int index, int w, int h);
// Forgets an entry (its sprite failed to load or did not fit)
void mesh_textures_release(MeshTextures *t, int index);
bool mesh_textures_used(const MeshTextures *t, int index);
// An entry's texture slot; TEX_SLOT_NONE for a free one
int  mesh_textures_slot(const MeshTextures *t, int index);
// Entries in use
int  mesh_textures_count(const MeshTextures *t);
// A name's sprite path, prefix + name + suffix; false when it does not fit `n`
bool mesh_textures_path(const MeshTextures *t, const char *name, char *out, size_t n);

#endif

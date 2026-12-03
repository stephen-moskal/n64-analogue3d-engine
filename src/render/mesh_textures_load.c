// The mesh texture resolver's loading (mesh_textures.h): sprites into
// texture slots on demand, and their release. Load code: it reads the ROM.

#include "mesh_textures.h"
#include <libdragon.h>
#include <string.h>
#include <sys/stat.h>
#include "../debug/engine_debug.h"

static int heap_used(void) {
    heap_stats_t hs;
    sys_get_heap_stats(&hs);
    return hs.used;
}

// One row per request: <row>,<name>,<result>,<sprite w>,<sprite h>,<mesh w>,<mesh h>,<slot>
static void log_request(const MeshTextures *t, const char *name, const char *result,
                        int sw, int sh, int w, int h, int slot) {
    debugf("%s,%s,%s,%d,%d,%d,%d,%d\n", t->cfg.log_row ? t->cfg.log_row : MESH_TEXTURES_ROW_DEFAULT,
           name ? name : "", result, sw, sh, w, h, slot);
    (void)t; (void)name; (void)result; (void)sw; (void)sh; (void)w; (void)h; (void)slot;
}

// A request that finds no table entry: MESH_TEXTURES_MAX names are tracked
// (or the name is empty or too long), named once per boot
static void log_table_full(const char *name) {
    static bool logged;
    if (logged || !name || !name[0] || strlen(name) >= MESH_TEXTURES_NAME) return;
    logged = true;
    ENGINE_LOG("mesh_textures_resolve: '%s' finds no entry (MESH_TEXTURES_MAX = %d sprites per MeshTextures): "
               "drawn flat (logged once)\n", name, MESH_TEXTURES_MAX);
}

// A request that finds every slot of the range taken (or a range outside the
// slots), named once per boot
static void log_no_slot(const MeshTextures *t, const char *name) {
    static bool logged;
    if (logged) return;
    logged = true;
    ENGINE_LOG("mesh_textures_resolve: no free texture slot in %d..%d (TEX_MAX_SLOTS = %d) for '%s': drawn flat "
               "(logged once)\n", t->cfg.slot_lo, t->cfg.slot_hi, TEX_MAX_SLOTS, name);
    (void)t; (void)name;
}

int mesh_textures_resolve(const char *name, int w, int h, void *ctx) {
    MeshTextures *t = ctx;
    bool fresh;
    int i = mesh_textures_assign(t, name, &fresh);
    if (i < 0) {
        t->failed++;
        log_table_full(name);
        log_request(t, name, "noslot", -1, -1, w, h, -1);
        return -1;
    }
    if (!fresh) {
        // Loaded for an earlier material: it must be the size this one expects too
        if (mesh_textures_size_matches(t, i, w, h)) return t->slot[i];
        t->mismatched++;
        log_request(t, name, "size", t->w[i], t->h[i], w, h, -1);
        return -1;
    }
    // No slot of the range free: nothing to check or load
    if (texture_slot_pick(texture_slots_taken(), t->cfg.slot_lo, t->cfg.slot_hi) == TEX_SLOT_NONE) {
        mesh_textures_release(t, i);
        t->failed++;
        log_no_slot(t, name);
        log_request(t, name, "noslot", -1, -1, w, h, -1);
        return -1;
    }

    // The sprite's size first: texture coordinates are in texels of the size
    // the mesh was made for, and texture_load_slot() asserts on a sprite too
    // big for TMEM. sprite_load() asserts on a missing file: look before that.
    char path[MESH_TEXTURES_PATH];
    uint32_t c0 = TICKS_READ();
    struct stat st;
    int sw = -1, sh = -1;
    bool fits = false;
    if (mesh_textures_path(t, name, path, sizeof(path)) && stat(path, &st) == 0) {
        sprite_t *s = sprite_load(path);
        if (s) {
            sw = s->width;
            sh = s->height;
            fits = sprite_fits_tmem(s);
            sprite_free(s);
        }
    }
    t->check_ticks += (uint32_t)TICKS_DISTANCE(c0, TICKS_READ());
    if (sw < 0 || !fits || sw != w || sh != h) {
        mesh_textures_release(t, i);        // nothing else uses it: it was just assigned
        if (sw < 0)       { t->failed++;     log_request(t, name, "missing", sw, sh, w, h, -1); }
        else if (!fits)   { t->failed++;     log_request(t, name, "tmem", sw, sh, w, h, -1); }
        else              { t->mismatched++; log_request(t, name, "size", sw, sh, w, h, -1); }
        return -1;
    }

    int before = heap_used();
    int slot = texture_load(path, t->cfg.slot_lo, t->cfg.slot_hi);
    if (slot == TEX_SLOT_NONE) {
        mesh_textures_release(t, i);
        t->failed++;
        log_request(t, name, "missing", sw, sh, w, h, -1);
        return -1;
    }
    t->bytes += heap_used() - before;
    t->loaded++;
    mesh_textures_set_loaded(t, i, slot, sw, sh);
    log_request(t, name, "ok", sw, sh, w, h, slot);
    return slot;
}

void mesh_textures_free(MeshTextures *t) {
    for (int i = 0; i < MESH_TEXTURES_MAX; i++) {
        int slot = mesh_textures_slot(t, i);
        if (slot != TEX_SLOT_NONE) texture_free_slot(slot);
    }
    MeshTexturesConfig cfg = t->cfg;
    mesh_textures_init(t, &cfg);
}

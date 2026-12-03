// The mesh texture resolver's table (mesh_textures.h): pure C, host-tested in
// tests/host/test_mesh_textures.c. The loading is in mesh_textures_load.c.

#include "mesh_textures.h"
#include <stdio.h>
#include <string.h>

void mesh_textures_init(MeshTextures *t, const MeshTexturesConfig *cfg) {
    memset(t, 0, sizeof(*t));
    t->cfg = cfg ? *cfg : MESH_TEXTURES_CONFIG_DEFAULT;
    if (!t->cfg.prefix)  t->cfg.prefix = MESH_TEXTURES_PREFIX_DEFAULT;
    if (!t->cfg.suffix)  t->cfg.suffix = MESH_TEXTURES_SUFFIX_DEFAULT;
    if (!t->cfg.log_row) t->cfg.log_row = MESH_TEXTURES_ROW_DEFAULT;
    for (int i = 0; i < MESH_TEXTURES_MAX; i++) t->slot[i] = TEX_SLOT_NONE;
}

int mesh_textures_assign(MeshTextures *t, const char *name, bool *fresh) {
    *fresh = false;
    if (!name || !name[0] || strlen(name) >= MESH_TEXTURES_NAME) return -1;
    int free_index = -1;
    for (int i = 0; i < MESH_TEXTURES_MAX; i++) {
        if (!t->name[i][0]) {
            if (free_index < 0) free_index = i;
        } else if (strcmp(t->name[i], name) == 0) {
            return i;
        }
    }
    if (free_index < 0) return -1;
    strcpy(t->name[free_index], name);
    t->slot[free_index] = TEX_SLOT_NONE;
    *fresh = true;
    return free_index;
}

void mesh_textures_set_loaded(MeshTextures *t, int index, int slot, int w, int h) {
    if (index < 0 || index >= MESH_TEXTURES_MAX) return;
    t->slot[index] = (int8_t)slot;
    t->w[index] = (uint16_t)w;
    t->h[index] = (uint16_t)h;
}

bool mesh_textures_size_matches(const MeshTextures *t, int index, int w, int h) {
    return mesh_textures_used(t, index) && t->w[index] == w && t->h[index] == h;
}

void mesh_textures_release(MeshTextures *t, int index) {
    if (index < 0 || index >= MESH_TEXTURES_MAX) return;
    t->name[index][0] = '\0';
    t->slot[index] = TEX_SLOT_NONE;
    t->w[index] = t->h[index] = 0;
}

bool mesh_textures_used(const MeshTextures *t, int index) {
    return index >= 0 && index < MESH_TEXTURES_MAX && t->name[index][0] != '\0';
}

int mesh_textures_slot(const MeshTextures *t, int index) {
    return mesh_textures_used(t, index) ? t->slot[index] : TEX_SLOT_NONE;
}

int mesh_textures_count(const MeshTextures *t) {
    int n = 0;
    for (int i = 0; i < MESH_TEXTURES_MAX; i++) n += mesh_textures_used(t, i);
    return n;
}

bool mesh_textures_path(const MeshTextures *t, const char *name, char *out, size_t n) {
    int len = snprintf(out, n, "%s%s%s", t->cfg.prefix ? t->cfg.prefix : MESH_TEXTURES_PREFIX_DEFAULT,
                       name ? name : "", t->cfg.suffix ? t->cfg.suffix : MESH_TEXTURES_SUFFIX_DEFAULT);
    return len >= 0 && (size_t)len < n;
}

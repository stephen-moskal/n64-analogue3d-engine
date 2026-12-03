#include "mesh_lod.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

// Mesh levels of detail (mesh_lod.h, docs/LOD.md). No rendering
// dependencies: compiled into the host unit tests.

// The squared switch points of level k from its ratio and the hysteresis
static void derive(MeshLOD *lod, int k) {
    float r = lod->ratio[k];
    float up = r * (1.0f + lod->hysteresis);
    float down = r * (1.0f - lod->hysteresis);
    lod->up_sq[k] = up * up;
    lod->down_sq[k] = down * down;
    lod->mid_sq[k] = r * r;
}

void mesh_lod_init(MeshLOD *lod) {
    memset(lod, 0, sizeof(*lod));
    lod->hysteresis = MESH_LOD_DEFAULT_HYSTERESIS;
}

int mesh_lod_add(MeshLOD *lod, const Mesh *mesh) {
    if (!mesh || lod->count >= MESH_LOD_MAX_LEVELS) return -1;
    int k = lod->count++;
    lod->level[k] = mesh;
    if (k == 0) {
        lod->center = mesh->bound_center;
        lod->radius = mesh->bound_radius;
    } else {
        lod->ratio[k] = k == 1 ? MESH_LOD_DEFAULT_RATIO : lod->ratio[k - 1] * 2.0f;
        derive(lod, k);
    }
    return k;
}

bool mesh_lod_set_ratio(MeshLOD *lod, int level, float ratio) {
    if (level < 1 || level >= lod->count) return false;
    bool ok = true;
    float prev = level > 1 ? lod->ratio[level - 1] : 0.0f;
    if (!(ratio > prev)) { ratio = prev; ok = false; }      // also catches NaN
    lod->ratio[level] = ratio;
    derive(lod, level);
    // Keep the later levels ordered behind it
    for (int k = level + 1; k < lod->count; k++) {
        if (lod->ratio[k] < lod->ratio[k - 1]) {
            lod->ratio[k] = lod->ratio[k - 1];
            derive(lod, k);
        }
    }
    return ok;
}

void mesh_lod_set_hysteresis(MeshLOD *lod, float h) {
    if (!(h >= 0.0f)) h = 0.0f;
    if (h > 0.5f) h = 0.5f;
    lod->hysteresis = h;
    for (int k = 1; k < lod->count; k++) derive(lod, k);
}

int mesh_lod_select(const MeshLOD *lod, float dist_sq, float radius_sq, int prev) {
    int n = lod->count;
    if (n <= 1) return 0;
    int level = 0;
    if (prev < 0 || prev >= n) {
        while (level + 1 < n && dist_sq >= lod->mid_sq[level + 1] * radius_sq) level++;
        return level;
    }
    // Coarser past the upper edge of a band, finer below its lower edge; in
    // between the level stays (the two loops never both move: up > down)
    level = prev;
    while (level + 1 < n && dist_sq >= lod->up_sq[level + 1] * radius_sq) level++;
    while (level > 0 && dist_sq < lod->down_sq[level] * radius_sq) level--;
    return level;
}

int mesh_lod_pick(const MeshLOD *lod, const MeshLodEye *eye, const vec3_t *pos,
                  const vec3_t *scale, int prev) {
    float dx = pos->x + lod->center.x * scale->x - eye->eye.x;
    float dy = pos->y + lod->center.y * scale->y - eye->eye.y;
    float dz = pos->z + lod->center.z * scale->z - eye->eye.z;
    float sx = scale->x * scale->x, sy = scale->y * scale->y, sz = scale->z * scale->z;
    float s = sx > sy ? (sx > sz ? sx : sz) : (sy > sz ? sy : sz);
    float radius_sq = lod->radius * lod->radius * s;
    return mesh_lod_select(lod, (dx * dx + dy * dy + dz * dz) * eye->bias_sq, radius_sq, prev);
}

int mesh_lod_level_of(const MeshLOD *lod, const Mesh *mesh) {
    for (int k = 0; k < lod->count; k++)
        if (lod->level[k] == mesh) return k;
    return -1;
}

void mesh_lod_bands(MeshLodBands *b, const MeshLOD *lod, const vec3_t *scale, float bias) {
    memset(b, 0, sizeof(*b));
    b->count = lod->count;
    b->offset = (vec3_t){lod->center.x * scale->x, lod->center.y * scale->y, lod->center.z * scale->z};
    float sx = scale->x * scale->x, sy = scale->y * scale->y, sz = scale->z * scale->z;
    float s = sx > sy ? (sx > sz ? sx : sz) : (sy > sz ? sy : sz);
    float bias_sq = bias * bias;
    // As mesh_lod_pick compares dist_sq * bias_sq with ratio_sq * radius_sq
    // (a bias of 0 makes every distance 0 there: level 0 always)
    float k_sq = bias_sq > 0.0f ? lod->radius * lod->radius * s / bias_sq : INFINITY;
    for (int k = 1; k < lod->count; k++) {
        b->up[k] = lod->up_sq[k] * k_sq;
        b->down[k] = lod->down_sq[k] * k_sq;
        b->mid[k] = lod->mid_sq[k] * k_sq;
    }
}

// --- Chains from files ---

bool mesh_lod_path(char *buf, size_t n, const char *dir, const char *name, int level) {
    int len = level == 0 ? snprintf(buf, n, "%s/%s.mesh", dir, name)
                         : snprintf(buf, n, "%s/%s_lod%d.mesh", dir, name, level);
    if (len < 0 || (size_t)len >= n) {
        if (n > 0) buf[0] = '\0';
        return false;
    }
    return true;
}

bool mesh_lod_is_level_file(const char *file) {
    size_t n = file ? strlen(file) : 0;
    if (n < 5 || strcmp(file + n - 5, ".mesh") != 0) return false;
    const char *end = file + n - 5, *d = end;
    while (d > file && d[-1] >= '0' && d[-1] <= '9') d--;
    // At least one digit, "_lod" before them, and a name before that
    return d < end && d - file > 4 && memcmp(d - 4, "_lod", 4) == 0;
}

void mesh_lod_chain_begin(MeshLodChain *c, const char *name, const Mesh *base) {
    memset(c, 0, sizeof(*c));
    mesh_lod_init(&c->lod);
    snprintf(c->name, sizeof(c->name), "%s", name ? name : "");
    for (int k = 0; k < MESH_LOD_MAX_LEVELS; k++) {
        c->status[k] = MESH_LOAD_IO;
        c->file_bytes[k] = -1;
    }
    if (base) {
        mesh_lod_add(&c->lod, base);
        c->status[0] = MESH_LOAD_OK;
    }
}

bool mesh_lod_chain_load_next(MeshLodChain *c, const char *dir, MeshTextureResolver resolve,
                              void *ctx, MeshLoadStatus *status) {
    int k = c->lod.count;
    if (c->ended || k >= MESH_LOD_MAX_LEVELS) return false;
    char path[96];
    struct stat st;
    // A missing level is the end of the chain, not an error: checked first,
    // so the loader does not log it as one (and libdragon's file layer does
    // not assert on it in debug builds)
    if (!mesh_lod_path(path, sizeof(path), dir, c->name, k) || stat(path, &st) != 0) {
        c->ended = true;
        return false;
    }
    c->file_bytes[k] = (int)st.st_size;
    MeshLoadStatus s = mesh_load(&c->mesh[k], path, resolve, ctx);
    c->status[k] = s;
    if (status) *status = s;
    if (s == MESH_LOAD_OK || k == 0) {
        c->owned[k] = true;                  // empty on failure: mesh_cleanup() is harmless
        mesh_lod_add(&c->lod, &c->mesh[k]);
    } else {
        mesh_cleanup(&c->mesh[k]);
    }
    if (s != MESH_LOAD_OK) c->ended = true;  // a coarser level after a hole would skip one
    return true;
}

int mesh_lod_chain_load(MeshLodChain *c, const char *dir, const char *name, const Mesh *base,
                        MeshTextureResolver resolve, void *ctx) {
    mesh_lod_chain_begin(c, name, base);
    MeshLoadStatus s;
    while (mesh_lod_chain_load_next(c, dir, resolve, ctx, &s)) { }
    return c->lod.count;
}

void mesh_lod_chain_free(MeshLodChain *c) {
    for (int k = 0; k < MESH_LOD_MAX_LEVELS; k++) {
        if (c->owned[k]) mesh_cleanup(&c->mesh[k]);
        c->owned[k] = false;
    }
    mesh_lod_init(&c->lod);
    c->ended = true;
}

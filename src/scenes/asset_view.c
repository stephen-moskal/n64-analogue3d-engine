#include "asset_view.h"
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "../engine/hot.h"

// --- The file list ---

void asset_list_clear(AssetList *list) {
    memset(list, 0, sizeof(*list));
}

static bool has_suffix(const char *name, const char *suffix) {
    size_t n = strlen(name), s = strlen(suffix);
    return n > s && strcmp(name + n - s, suffix) == 0;
}

bool asset_list_add(AssetList *list, const char *name) {
    if (!has_suffix(name, ASSET_SUFFIX)) return false;
    if (strlen(name) >= ASSET_NAME_MAX) { list->dropped++; return false; }
    if (asset_list_find(list, name) >= 0) return true;

    // Sorted insert: the position of the first name that sorts after it
    int at = list->count;
    while (at > 0 && strcmp(list->names[at - 1], name) > 0) at--;
    if (list->count == ASSET_LIST_MAX) {
        list->dropped++;                       // one name leaves: this one or the last
        if (at == ASSET_LIST_MAX) return false;
        list->count--;
    }
    memmove(list->names[at + 1], list->names[at], (size_t)(list->count - at) * ASSET_NAME_MAX);
    strcpy(list->names[at], name);
    list->count++;
    return true;
}

int asset_list_find(const AssetList *list, const char *name) {
    for (int i = 0; i < list->count; i++)
        if (strcmp(list->names[i], name) == 0) return i;
    return -1;
}

// --- Fit to a view ---

AssetFit asset_fit(vec3_t bound_center, float bound_radius, float min_y,
                   float radius, float floor_y) {
    float s = bound_radius > 0.0f ? radius / bound_radius : 1.0f;
    return (AssetFit){
        .scale  = s,
        .center = {bound_center.x * s, bound_center.y * s, bound_center.z * s},
        .base_y = floor_y - min_y * s,
    };
}

// mat4_from_srt with only a Y rotation maps a scaled local point p to
// (cy*px + sy*pz + tx, py + ty, -sy*px + cy*pz + tz): solve for the centre at x = z = 0
vec3_t asset_fit_position(const AssetFit *fit, float yaw) {
    float cy = cosf(yaw), sy = sinf(yaw);
    const vec3_t *c = &fit->center;
    return (vec3_t){-(cy * c->x + sy * c->z), fit->base_y, sy * c->x - cy * c->z};
}

vec3_t asset_fit_target(const AssetFit *fit) {
    return (vec3_t){0.0f, fit->base_y + fit->center.y, 0.0f};
}

float asset_min_y(const MeshVertex *vertices, int n) {
    if (!vertices || n <= 0) return 0.0f;
    float m = vertices[0].position[1];
    for (int i = 1; i < n; i++)
        if (vertices[i].position[1] < m) m = vertices[i].position[1];
    return m;
}

// --- Geometry block ---

AssetBlock asset_block(uintptr_t start, uintptr_t end) {
    AssetBlock b = {0};
    if (end <= start) return b;
    b.bytes = (int)((end - start + 15) & ~(uintptr_t)15);
    b.colour_lo = (uint32_t)(start & (ENGINE_DCACHE_BYTES - 16));
    uint32_t end_colour = b.colour_lo + (uint32_t)b.bytes;       // not wrapped
    b.all = b.bytes >= ENGINE_DCACHE_BYTES;
    b.colour_hi = b.all ? ENGINE_DCACHE_BYTES : end_colour & (ENGINE_DCACHE_BYTES - 1);
    if (end_colour > ENGINE_GEOMETRY_COLOUR_MAX)
        b.past_max = (int)(end_colour - ENGINE_GEOMETRY_COLOUR_MAX);
    return b;
}

AssetBlock asset_mesh_block(const Mesh *mesh) {
    const MeshDraw *d = mesh ? mesh->draw : NULL;
    if (!d) return (AssetBlock){0};
    // The block's layout (mesh_finalize): header, groups, materials, vertices, indices
    uintptr_t end = (uintptr_t)(d + 1);
    if (d->vertices) end = (uintptr_t)(d->vertices + d->vertex_count);
    if (d->indices)  end = (uintptr_t)(d->indices + mesh->index_count);
    return asset_block((uintptr_t)d, end);
}

// --- Counts ---

AssetCounts asset_counts(const Mesh *mesh) {
    AssetCounts c = {0};
    if (!mesh) return c;
    c.vertices = mesh->vertex_count;
    c.triangles = mesh->index_count / 3;
    // What drawing reads: the draw header's copies once finalized
    const MeshDraw *d = mesh->draw;
    const MeshFaceGroup *groups = d ? d->groups : mesh->groups;
    const Material *mats = d ? d->materials : mesh->materials;
    c.groups = d ? d->group_count : mesh->group_count;
    for (int g = 0; g < c.groups; g++) {
        if (groups[g].planar) c.planar++;
        else                  c.curved++;
    }
    c.materials = mesh->material_count < MESH_MAX_MATERIALS ? mesh->material_count : MESH_MAX_MATERIALS;
    for (int m = 0; m < c.materials; m++) {
        if (mats[m].type == MATERIAL_TEXTURED) c.textured++;
        else                                   c.flat++;
        bool smooth = mats[m].shading == MATERIAL_SHADE_SMOOTH;
        c.smooth += smooth;
        c.shading[m] = smooth ? 'S' : 'F';
    }
    return c;
}

// --- On-demand texture slots ---

void asset_textures_clear(AssetTextures *t) {
    memset(t, 0, sizeof(*t));
}

int asset_textures_assign(AssetTextures *t, const char *name, bool *fresh) {
    *fresh = false;
    if (!name || !name[0] || strlen(name) >= ASSET_TEX_NAME) return -1;
    int free_index = -1;
    for (int i = 0; i < ASSET_TEX_SLOTS; i++) {
        if (!t->name[i][0]) {
            if (free_index < 0) free_index = i;
        } else if (strcmp(t->name[i], name) == 0) {
            return i;
        }
    }
    if (free_index < 0) return -1;
    strcpy(t->name[free_index], name);
    *fresh = true;
    return free_index;
}

void asset_textures_set_size(AssetTextures *t, int index, int w, int h) {
    if (index < 0 || index >= ASSET_TEX_SLOTS) return;
    t->w[index] = (uint16_t)w;
    t->h[index] = (uint16_t)h;
}

bool asset_textures_size_matches(const AssetTextures *t, int index, int w, int h) {
    return asset_textures_used(t, index) && t->w[index] == w && t->h[index] == h;
}

void asset_textures_release(AssetTextures *t, int index) {
    if (index < 0 || index >= ASSET_TEX_SLOTS) return;
    t->name[index][0] = '\0';
    t->w[index] = t->h[index] = 0;
}

bool asset_textures_used(const AssetTextures *t, int index) {
    return index >= 0 && index < ASSET_TEX_SLOTS && t->name[index][0] != '\0';
}

// --- HUD lines ---

void asset_hud_title(char *buf, size_t n, int index, int count, bool builtin, const char *name) {
    char head[48];
    snprintf(head, sizeof(head), "%d/%d  %s", index, count, builtin ? "builtin: " : "");
    size_t room = ASSET_HUD_CHARS - strlen(head);
    // Without ".mesh" (the built-ins say "builtin:"), a 31-character mesh name fits
    size_t len = strlen(name);
    if (has_suffix(name, ASSET_SUFFIX)) len -= strlen(ASSET_SUFFIX);
    if (len <= room) snprintf(buf, n, "%s%.*s", head, (int)len, name);
    else             snprintf(buf, n, "%s%.*s~", head, (int)(room - 1), name);
}

void asset_hud_geometry(char *buf, size_t n, const AssetCounts *c) {
    snprintf(buf, n, "V:%d T:%d G:%d planar:%d curved:%d",
             c->vertices, c->triangles, c->groups, c->planar, c->curved);
}

// The untextured count is MAT - tex: its room went to the shading (Phase 3 S5)
bool asset_hud_materials(char *buf, size_t n, const AssetCounts *c, bool builtin, bool ok,
                         const char *status, int tex_missing, int tex_size, bool all_flat) {
    if (!ok) {
        snprintf(buf, n, "LOAD FAILED: %s", status);
        return true;
    }
    const char *sh = all_flat ? "all flat" : c->shading;
    bool flat_fallback = tex_missing > 0 || tex_size > 0;
    if (flat_fallback)
        snprintf(buf, n, "MAT:%d tex:%d SH:%s size:%d miss:%d",
                 c->materials, c->textured, sh, tex_size, tex_missing);
    else
        snprintf(buf, n, "MAT:%d tex:%d SH:%s  %s",
                 c->materials, c->textured, sh, builtin ? "builtin" : "loaded ok");
    return flat_fallback;
}

void asset_hud_load(char *buf, size_t n, uint32_t load_us, int heap_bytes, int file_bytes) {
    if (heap_bytes < 0) snprintf(buf, n, "LOAD -  HEAP -  (built at init)");
    else snprintf(buf, n, "LOAD %luus  HEAP %dB  FILE %dB", (unsigned long)load_us, heap_bytes, file_bytes);
}

bool asset_hud_block(char *buf, size_t n, const AssetBlock *b) {
    if (b->bytes == 0) {
        snprintf(buf, n, "BLOCK -");
        return false;
    }
    char end[12];
    if (b->all) snprintf(end, sizeof(end), "ALL");
    else        snprintf(end, sizeof(end), "%04lX", (unsigned long)b->colour_hi);
    if (b->past_max > 0)
        snprintf(buf, n, "BLOCK %04lX-%s %dB >MAX+%d", (unsigned long)b->colour_lo, end, b->bytes, b->past_max);
    else
        snprintf(buf, n, "BLOCK %04lX-%s  %d B", (unsigned long)b->colour_lo, end, b->bytes);
    return b->past_max > 0;
}

void asset_hud_perf(char *buf, size_t n, float draw_us, float fps, float cpu_ms) {
    snprintf(buf, n, "DRAW %.0f us  FPS %.0f  CPU %.1f ms", draw_us, fps, cpu_ms);
}

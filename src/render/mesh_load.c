#include "mesh_load.h"
#include <libdragon.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// MSH1 version 1, written by tools/mesh_build.py. The byte layout is the one
// documented in docs/MESH_SYSTEM.md ("Runtime meshes"): this file is written
// from that table, not from the tool. Big-endian; every field is read byte by
// byte, so the host tests (little-endian) read the same values as the N64.
#define MSH1_VERSION          1
#define MSH1_HEADER_BYTES     24
#define MSH1_MATERIAL_BYTES   12
#define MSH1_EFFECT_BYTES     16        // Phase 3 S11b
#define MSH1_GROUP_BYTES      12
#define MSH1_VERTEX_BYTES     32
#define MSH1_NONE16           0xFFFF
#define MSH1_MAX_STRING_BYTES 0xFFFF
#define MSH1_HDR_CULL         0x0001    // header flags
#define MSH1_HDR_EFFECTS      0x0002    // Phase 3 S11b: an effects section follows the materials
#define MSH1_MAT_CUTOUT       0x01      // material flags
#define MSH1_MAT_CULL         0x02
#define MSH1_MAT_DECAL        0x04      // Phase 3 S8
#define MSH1_FX_MIPMAP        0x01      // effect flags (Phase 3 S11b)
#define MSH1_TYPE_FLAT        0
#define MSH1_TYPE_TEXTURED    1
#define MSH1_SHADING_SMOOTH   1
#define MSH1_MAX_POSITION     1e6f      // bounds of the vertex values, inclusive
#define MSH1_MAX_NORMAL       2.0f
#define MSH1_MAX_TEXCOORD     32768.0f

// The largest file within the engine's limits: mesh_load() refuses anything
// bigger before allocating for it
#define MSH1_MAX_FILE_BYTES (MSH1_HEADER_BYTES + MESH_MAX_MATERIALS * (MSH1_MATERIAL_BYTES + MSH1_EFFECT_BYTES) + \
                             MESH_MAX_GROUPS * MSH1_GROUP_BYTES + MESH_MAX_VERTICES * MSH1_VERTEX_BYTES + \
                             ((MESH_MAX_INDICES * 2 + 3) & ~3) + MSH1_MAX_STRING_BYTES)

// A group's vertex range is checked with one bit per vertex
_Static_assert(MESH_GROUP_MAX_VERTS <= 32, "MSH1 v1 checks group ranges in a 32-bit mask");

// Where the sections of a checked file start, and its counts
typedef struct {
    const uint8_t *materials, *effects, *groups, *vertices, *indices;
    const char *strings;
    int material_count, effect_count, group_count, vertex_count, index_count;
    uint32_t string_bytes;
    bool backface_cull;
} Msh1;

static uint16_t rd16(const uint8_t *p) { return (uint16_t)((p[0] << 8) | p[1]); }
static uint32_t rd32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}
static float rdf32(const uint8_t *p) {
    uint32_t u = rd32(p);
    float f;
    memcpy(&f, &u, sizeof(f));
    return f;
}

// CRC-32 as zlib computes it (reflected, polynomial 0xEDB88320), four bits
// at a time: a 64-byte table instead of 1 KB, and loading is not hot
static uint32_t msh1_crc32(const uint8_t *p, size_t n) {
    static const uint32_t nibble[16] = {
        0x00000000, 0x1DB71064, 0x3B6E20C8, 0x26D930AC, 0x76DC4190, 0x6B6B51F4, 0x4DB26158, 0x5005713C,
        0xEDB88320, 0xF00F9344, 0xD6D6A3E8, 0xCB61B38C, 0x9B64C2B0, 0x86D3D2D4, 0xA00AE278, 0xBDBDF21C,
    };
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) {
        c ^= p[i];
        c = (c >> 4) ^ nibble[c & 15];
        c = (c >> 4) ^ nibble[c & 15];
    }
    return ~c;
}

// Why a file was refused goes to the log (debug builds); the caller gets the status
#define REJECT(status, why) do { debugf("mesh_parse: %s\n", why); return (status); } while (0)

// Everything the builder would trip on, checked before it runs: the builder
// functions fail silently past their limits, so a bad file stops here
static MeshLoadStatus msh1_check(Msh1 *f, const uint8_t *d, size_t size) {
    if (!d || size < MSH1_HEADER_BYTES) REJECT(MESH_LOAD_FORMAT, "shorter than the MSH1 header");
    if (memcmp(d, "MSH1", 4) != 0) REJECT(MESH_LOAD_FORMAT, "not an MSH1 file");
    if (rd16(d + 4) != MSH1_VERSION) REJECT(MESH_LOAD_VERSION, "unknown MSH1 version (rebuild with tools/mesh_build.py)");
    uint16_t flags = rd16(d + 6);
    if (flags & ~(MSH1_HDR_CULL | MSH1_HDR_EFFECTS)) REJECT(MESH_LOAD_FORMAT, "unknown header flags");
    f->material_count = rd16(d + 8);
    f->group_count = rd16(d + 10);
    f->vertex_count = rd16(d + 12);
    f->index_count = rd16(d + 14);
    f->string_bytes = rd32(d + 16);
    f->backface_cull = (flags & MSH1_HDR_CULL) != 0;
    if (f->material_count > MESH_MAX_MATERIALS || f->group_count > MESH_MAX_GROUPS ||
        f->vertex_count > MESH_MAX_VERTICES || f->index_count > MESH_MAX_INDICES)
        REJECT(MESH_LOAD_LIMIT, "a count over the engine's limits (mesh.h MESH_MAX_*)");
    if (!f->material_count || !f->group_count || !f->vertex_count || !f->index_count ||
        f->index_count % 3 != 0)
        REJECT(MESH_LOAD_FORMAT, "empty, or an index count that is not whole triangles");
    if (f->string_bytes == 0 || f->string_bytes > MSH1_MAX_STRING_BYTES)
        REJECT(MESH_LOAD_FORMAT, "bad string table size");

    // Effects (Phase 3 S11b): a material's byte 11 numbers its record in the
    // effects section, 1, 2 ... in material order; the header flag says the
    // section is there
    f->materials = d + MSH1_HEADER_BYTES;
    if (size < MSH1_HEADER_BYTES + (size_t)f->material_count * MSH1_MATERIAL_BYTES)
        REJECT(MESH_LOAD_FORMAT, "file size does not match the header (truncated?)");
    f->effect_count = 0;
    for (int m = 0; m < f->material_count; m++) {
        int k = f->materials[m * MSH1_MATERIAL_BYTES + 11];
        if (k == 0) continue;
        if (k != f->effect_count + 1) REJECT(MESH_LOAD_FORMAT, "effect records not numbered 1, 2 ... in material order");
        f->effect_count++;
    }
    if (((flags & MSH1_HDR_EFFECTS) != 0) != (f->effect_count > 0))
        REJECT(MESH_LOAD_FORMAT, "the header's effects flag and the materials' effect numbers disagree");

    size_t index_bytes = ((size_t)f->index_count * 2 + 3) & ~(size_t)3;
    size_t need = MSH1_HEADER_BYTES + (size_t)f->material_count * MSH1_MATERIAL_BYTES +
                  (size_t)f->effect_count * MSH1_EFFECT_BYTES +
                  (size_t)f->group_count * MSH1_GROUP_BYTES + (size_t)f->vertex_count * MSH1_VERTEX_BYTES +
                  index_bytes + f->string_bytes;
    if (size != need) REJECT(MESH_LOAD_FORMAT, "file size does not match the header (truncated?)");
    if (msh1_crc32(d + MSH1_HEADER_BYTES, size - MSH1_HEADER_BYTES) != rd32(d + 20))
        REJECT(MESH_LOAD_CRC, "checksum mismatch");

    f->effects = f->materials + f->material_count * MSH1_MATERIAL_BYTES;
    f->groups = f->effects + f->effect_count * MSH1_EFFECT_BYTES;
    f->vertices = f->groups + f->group_count * MSH1_GROUP_BYTES;
    f->indices = f->vertices + f->vertex_count * MSH1_VERTEX_BYTES;
    f->strings = (const char *)(f->indices + index_bytes);

    // Strings: every one ends inside the table when its last byte is NUL
    if (f->strings[f->string_bytes - 1] != '\0') REJECT(MESH_LOAD_FORMAT, "string table not terminated");

    for (int m = 0; m < f->material_count; m++) {
        const uint8_t *r = f->materials + m * MSH1_MATERIAL_BYTES;
        uint8_t type = r[0], shading = r[1], mflags = r[2];
        uint16_t name = rd16(r + 6);
        // Byte 10 is the transparency (Phase 3 S8): any value; byte 11 the
        // effect number (Phase 3 S11b), checked above
        if (type > MSH1_TYPE_TEXTURED || shading > MSH1_SHADING_SMOOTH ||
            (mflags & ~(MSH1_MAT_CUTOUT | MSH1_MAT_CULL | MSH1_MAT_DECAL)))
            REJECT(MESH_LOAD_FORMAT, "bad material record (type, shading, flags or reserved bytes)");
        if (type == MSH1_TYPE_TEXTURED) {
            if (name >= f->string_bytes || f->strings[name] == '\0')
                REJECT(MESH_LOAD_FORMAT, "texture name outside the string table");
        } else if (name != MSH1_NONE16 || r[8] != 0 || r[9] != 0) {
            REJECT(MESH_LOAD_FORMAT, "flat material with texture fields");
        } else if (r[11] != 0) {
            REJECT(MESH_LOAD_FORMAT, "effects on a flat material");
        }
    }

    // Effect records (Phase 3 S11b): known flags, zero reserved bytes, a
    // detail texture named in the table with its scale in range, or no detail
    // fields at all; mipmaps and a detail texture never together
    for (int e = 0; e < f->effect_count; e++) {
        const uint8_t *r = f->effects + e * MSH1_EFFECT_BYTES;
        uint16_t name = rd16(r + 8);
        int8_t scale = (int8_t)r[12];
        if ((r[13] & ~MSH1_FX_MIPMAP) || rd16(r + 14) != 0)
            REJECT(MESH_LOAD_FORMAT, "bad effect record (flags or reserved bytes)");
        if (name == MSH1_NONE16) {
            if (r[10] || r[11] || r[12] || rd16(r + 4) || rd16(r + 6))
                REJECT(MESH_LOAD_FORMAT, "effect record with detail fields but no detail texture");
        } else {
            if (name >= f->string_bytes || f->strings[name] == '\0')
                REJECT(MESH_LOAD_FORMAT, "detail texture name outside the string table");
            if (scale < MATERIAL_FX_DETAIL_SCALE_MIN || scale > MATERIAL_FX_DETAIL_SCALE_MAX)
                REJECT(MESH_LOAD_FORMAT, "detail scale out of range");
            if (r[13] & MSH1_FX_MIPMAP) REJECT(MESH_LOAD_FORMAT, "mipmaps and a detail texture in one effect");
        }
    }

    // Groups tile the vertices and the indices in order, and each group's
    // triangles use exactly its vertex range: mesh_finalize() then finds every
    // range tight and keeps the file's groups as they are
    int next_vertex = 0, next_index = 0;
    for (int g = 0; g < f->group_count; g++) {
        const uint8_t *r = f->groups + g * MSH1_GROUP_BYTES;
        int material = r[0], vcount = r[1];
        int vstart = rd16(r + 2), istart = rd16(r + 4), icount = rd16(r + 6);
        if (rd32(r + 8) != 0) REJECT(MESH_LOAD_FORMAT, "bad group record (reserved bytes)");
        if (vcount > MESH_GROUP_MAX_VERTS) REJECT(MESH_LOAD_LIMIT, "a group over MESH_GROUP_MAX_VERTS vertices");
        if (material >= f->material_count || vcount == 0 || icount == 0 || icount % 3 != 0 ||
            vstart != next_vertex || istart != next_index ||
            vstart + vcount > f->vertex_count || istart + icount > f->index_count)
            REJECT(MESH_LOAD_FORMAT, "bad group record (material, ranges)");
        uint32_t used = 0;
        for (int i = istart; i < istart + icount; i++) {
            int v = rd16(f->indices + 2 * i) - vstart;
            if (v < 0 || v >= vcount) REJECT(MESH_LOAD_FORMAT, "an index outside its group's vertices");
            used |= 1u << v;
        }
        if (used != (vcount == 32 ? 0xFFFFFFFFu : (1u << vcount) - 1))
            REJECT(MESH_LOAD_FORMAT, "a group vertex no triangle uses");
        next_vertex += vcount;
        next_index += icount;
    }
    if (next_vertex != f->vertex_count || next_index != f->index_count)
        REJECT(MESH_LOAD_FORMAT, "groups do not cover the vertices and indices");
    if ((f->index_count & 1) && rd16(f->indices + 2 * f->index_count) != 0)
        REJECT(MESH_LOAD_FORMAT, "non-zero padding after the indices");

    // Every vertex value as the FPU can take it, judged by its bits before any
    // float operation: NaN or infinity would poison the bounds and every
    // transform, and the VR4300 traps on a denormal operand, release builds
    // too (libdragon flushes denormal results, not inputs). Then sanity
    // bounds that keep mesh_finalize()'s sums of squares finite (an overflow
    // traps in debug builds); the tool writes unit normals.
    for (int i = 0; i < f->vertex_count * 8; i++) {
        uint32_t u = rd32(f->vertices + 4 * i), exponent = u & 0x7F800000u;
        if (exponent == 0x7F800000u) REJECT(MESH_LOAD_FORMAT, "a vertex value that is not finite");
        if (exponent == 0 && (u & 0x007FFFFFu)) REJECT(MESH_LOAD_FORMAT, "a denormal vertex value");
        int field = i % 8;              // x y z, nx ny nz, s t
        float x = rdf32(f->vertices + 4 * i);
        float limit = field < 3 ? MSH1_MAX_POSITION : field < 6 ? MSH1_MAX_NORMAL : MSH1_MAX_TEXCOORD;
        if (x > limit || x < -limit) REJECT(MESH_LOAD_FORMAT, "a vertex value out of range");
    }
    return MESH_LOAD_OK;
}

// A mesh that holds nothing and draws nothing: finalized and empty, so
// mesh_draw() returns at once (no assert) and mesh_cleanup() frees nothing
static void mesh_set_empty(Mesh *out) {
    mesh_init(out);
    mesh_finalize(out);
}

MeshLoadStatus mesh_parse(Mesh *out, const void *data, size_t size,
                          MeshTextureResolver resolve, void *ctx) {
    Msh1 f;
    mesh_init(out);
    MeshLoadStatus status = msh1_check(&f, data, size);
    if (status != MESH_LOAD_OK) {
        mesh_set_empty(out);
        return status;
    }

    out->backface_cull = f.backface_cull;
    for (int m = 0; m < f.material_count; m++) {
        const uint8_t *r = f.materials + m * MSH1_MATERIAL_BYTES;
        // A cut-out only on a textured material: on a flat one mesh_draw()
        // would still switch to alpha compare, which discards fully fogged
        // pixels
        // Transparency is 255 - alpha, so files written before S8 (a zero
        // there) load opaque
        Material mat = {
            .type = MATERIAL_FLAT_COLOR, .texture_slot = -1,
            .shading = r[1] == MSH1_SHADING_SMOOTH ? MATERIAL_SHADE_SMOOTH : MATERIAL_SHADE_FLAT,
            .transparency = r[10],
            .flags = (r[2] & MSH1_MAT_DECAL) ? MATERIAL_DECAL : 0,
            .base_color = {r[3], r[4], r[5]},
        };
        if (r[0] == MSH1_TYPE_TEXTURED) {
            const char *name = f.strings + rd16(r + 6);
            int w = r[8] + 1, h = r[9] + 1;
            int slot = resolve ? resolve(name, w, h, ctx) : -1;
            if (slot >= 0) {
                mat.type = MATERIAL_TEXTURED;
                mat.texture_slot = slot;
                mat.alpha_cutout = (r[2] & MSH1_MAT_CUTOUT) != 0;
            } else {
                // Flat in its base colour, so no cut-out either (nor effects)
                debugf("mesh_parse: texture '%s' (%dx%d) not resolved: material %d drawn flat\n",
                       name, w, h, m);
            }
        }
        if (r[11] && mat.type == MATERIAL_TEXTURED) {
            // Its effects (Phase 3 S11b); a detail texture that does not
            // resolve is left out, the rest stays
            const uint8_t *e = f.effects + (r[11] - 1) * MSH1_EFFECT_BYTES;
            MaterialFx fx = MATERIAL_FX_DEF(
                .scroll_s = (int16_t)rd16(e), .scroll_t = (int16_t)rd16(e + 2),
                .detail_scroll_s = (int16_t)rd16(e + 4), .detail_scroll_t = (int16_t)rd16(e + 6),
                .detail_scale = (int8_t)e[12], .flags = (e[13] & MSH1_FX_MIPMAP) ? MATERIAL_FX_MIPMAP : 0);
            if (rd16(e + 8) != MSH1_NONE16) {
                const char *name = f.strings + rd16(e + 8);
                int w = e[10] + 1, h = e[11] + 1;
                int slot = resolve ? resolve(name, w, h, ctx) : -1;
                fx.detail_slot = (int8_t)(slot >= 0 ? slot : -1);
                if (slot < 0)
                    debugf("mesh_parse: detail texture '%s' (%dx%d) not resolved: material %d drawn without it\n",
                           name, w, h, m);
            }
            mesh_add_material_fx(out, mat, &fx);
        } else {
            mesh_add_material(out, mat);
        }
    }

    for (int g = 0; g < f.group_count; g++) {
        const uint8_t *r = f.groups + g * MSH1_GROUP_BYTES;
        int vstart = rd16(r + 2), vcount = r[1], istart = rd16(r + 4), icount = rd16(r + 6);
        mesh_begin_group(out, r[0]);
        for (int v = vstart; v < vstart + vcount; v++) {
            const uint8_t *p = f.vertices + v * MSH1_VERTEX_BYTES;
            MeshVertex vert = {
                .position = {rdf32(p), rdf32(p + 4), rdf32(p + 8)},
                .normal = {rdf32(p + 12), rdf32(p + 16), rdf32(p + 20)},
                .uv = {rdf32(p + 24), rdf32(p + 28)},
            };
            if (mesh_add_vertex(out, vert) < 0) status = MESH_LOAD_NOMEM;
        }
        for (int i = istart; i < istart + icount; i += 3) {
            const uint8_t *p = f.indices + 2 * i;
            mesh_add_triangle(out, rd16(p), rd16(p + 2), rd16(p + 4));
        }
        mesh_end_group(out);
    }
    // Checked above to be within the limits, so a short count means the build
    // arrays could not grow
    if (out->vertex_count != f.vertex_count || out->index_count != f.index_count) status = MESH_LOAD_NOMEM;
    if (status == MESH_LOAD_OK) {
        mesh_finalize(out);
        if (!out->draw) status = MESH_LOAD_NOMEM;       // no geometry block
    }
    if (status != MESH_LOAD_OK) {
        mesh_cleanup(out);
        mesh_set_empty(out);
    }
    return status;
}

MeshLoadStatus mesh_load(Mesh *out, const char *rom_path,
                         MeshTextureResolver resolve, void *ctx) {
    MeshLoadStatus status = MESH_LOAD_IO;
    bool parsed = false;
    void *buf = NULL;
    FILE *f = rom_path ? fopen(rom_path, "rb") : NULL;
    if (f) {
        long size = -1;
        if (fseek(f, 0, SEEK_END) == 0) size = ftell(f);
        if (size > MSH1_MAX_FILE_BYTES) {
            status = MESH_LOAD_LIMIT;               // bigger than any mesh the engine can hold
        } else if (size >= 0 && fseek(f, 0, SEEK_SET) == 0) {
            buf = malloc(size > 0 ? (size_t)size : 1);
            if (!buf) {
                status = MESH_LOAD_NOMEM;
            } else if (fread(buf, 1, (size_t)size, f) == (size_t)size) {
                status = mesh_parse(out, buf, (size_t)size, resolve, ctx);
                parsed = true;
            }
        }
        fclose(f);
    }
    free(buf);
    if (!parsed) mesh_set_empty(out);               // mesh_parse() leaves `out` empty itself
    if (status != MESH_LOAD_OK)
        debugf("mesh_load: %s: %s\n", rom_path ? rom_path : "(null)", mesh_load_status_name(status));
    return status;
}

const char *mesh_load_status_name(MeshLoadStatus status) {
    static const char *const names[] = {
        "ok", "io", "format", "version", "crc", "limit", "texture", "nomem",
    };
    return (unsigned)status < sizeof(names) / sizeof(names[0]) ? names[status] : "?";
}

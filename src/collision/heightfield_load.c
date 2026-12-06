// Height field files (heightfield.h; docs/TERRAIN.md "The file"): HFD1,
// written by tools/heightfield_build.py. Big-endian, as the N64 reads it: the
// samples and solids are used in place on the console; a little-endian host
// (the tests) turns them around once after reading. The header is read byte
// by byte. Every number is checked before the field points into the block,
// so a bad file is an empty field and a log line, never an assert.

#include "heightfield.h"
#include "../debug/engine_debug.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint16_t rd16(const uint8_t *p) { return (uint16_t)((p[0] << 8) | p[1]); }
static uint32_t rd32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}
// A float's bits, refused when infinite, NaN or denormal (read from the bits:
// -ffast-math may fold isfinite() away, and the VR4300 traps on a denormal
// operand)
static bool rdf32(const uint8_t *p, float *out) {
    const uint32_t u = rd32(p);
    const uint32_t e = (u >> 23) & 0xFF;
    if (e == 0xFF || (e == 0 && (u & 0x7FFFFF) != 0)) return false;
    memcpy(out, &u, sizeof(*out));
    return true;
}

// The file's arrays as the CPU reads them
static void to_native16(uint8_t *p, size_t count) {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    for (size_t k = 0; k < count; k++, p += 2) {
        const uint8_t t = p[0];
        p[0] = p[1];
        p[1] = t;
    }
#else
    (void)p;
    (void)count;
#endif
}

static bool floats_ok(uint8_t *p, size_t count) {
    for (size_t k = 0; k < count; k++, p += 4) {
        float f;
        if (!rdf32(p, &f)) return false;
        memcpy(p, &f, sizeof(f));                   // native order
    }
    return true;
}

#define REJECT(status, why) do { ENGINE_LOG("heightfield_parse: %s\n", why); free(data); return (status); } while (0)

HeightFieldLoadStatus heightfield_parse(HeightField *hf, void *data, size_t size) {
    *hf = HEIGHTFIELD_EMPTY;
    uint8_t *b = data;
    if (!b || size < HEIGHTFIELD_FILE_HEADER || memcmp(b, HEIGHTFIELD_FILE_MAGIC, 4) != 0)
        REJECT(HEIGHTFIELD_LOAD_FORMAT, "not an " HEIGHTFIELD_FILE_MAGIC " file");
    if (rd16(b + 4) != HEIGHTFIELD_FILE_VERSION) REJECT(HEIGHTFIELD_LOAD_VERSION, "a version this engine does not read");
    const int cols = rd16(b + 8), rows = rd16(b + 10);
    const int posts = rd16(b + 36), boxes = rd16(b + 38);
    if (cols < 2 || rows < 2) REJECT(HEIGHTFIELD_LOAD_FORMAT, "fewer than 2 samples along a side");
    if (cols > HEIGHTFIELD_MAX_SIDE || rows > HEIGHTFIELD_MAX_SIDE || cols * rows > HEIGHTFIELD_MAX_SAMPLES ||
        posts > HEIGHTFIELD_MAX_POSTS || boxes > HEIGHTFIELD_MAX_BOXES)
        REJECT(HEIGHTFIELD_LOAD_LIMIT, "past a HEIGHTFIELD_MAX_* limit");
    const size_t n = (size_t)cols * (size_t)rows;
    const size_t posts_at = (HEIGHTFIELD_FILE_HEADER + n * 2 + 3) & ~(size_t)3;
    const size_t boxes_at = posts_at + (size_t)posts * HEIGHTFIELD_FILE_POST;
    if (size != boxes_at + (size_t)boxes * HEIGHTFIELD_FILE_BOX) REJECT(HEIGHTFIELD_LOAD_FORMAT, "the size does not match the counts");
    float ox, oz, spacing, scale, base;
    if (!rdf32(b + 12, &ox) || !rdf32(b + 16, &oz) || !rdf32(b + 20, &spacing) || !rdf32(b + 24, &scale) ||
        !rdf32(b + 28, &base) || !(spacing > 0.0f) || !(scale > 0.0f))
        REJECT(HEIGHTFIELD_LOAD_FORMAT, "origin, spacing, scale or base not a usable number");

    to_native16(b + HEIGHTFIELD_FILE_HEADER, n);
    const int16_t *s = (const int16_t *)(b + HEIGHTFIELD_FILE_HEADER);
    int lo = 32767, hi = -32767;
    for (size_t k = 0; k < n; k++) {
        if (s[k] == HEIGHTFIELD_HOLE) continue;
        if (s[k] < lo) lo = s[k];
        if (s[k] > hi) hi = s[k];
    }
    // The header's range is the tool's: a file whose samples disagree with it is damaged
    if (lo <= hi && ((int16_t)rd16(b + 32) != lo || (int16_t)rd16(b + 34) != hi))
        REJECT(HEIGHTFIELD_LOAD_FORMAT, "the samples do not match the header's range");

    if (!floats_ok(b + posts_at, (size_t)posts * 5) || !floats_ok(b + boxes_at, (size_t)boxes * 6))
        REJECT(HEIGHTFIELD_LOAD_FORMAT, "a post or box not a usable number");
    const HeightFieldPost *pp = (const HeightFieldPost *)(b + posts_at);
    for (int k = 0; k < posts; k++)
        if (!(pp[k].radius > 0.0f) || !(pp[k].y1 >= pp[k].y0)) REJECT(HEIGHTFIELD_LOAD_FORMAT, "a post without size");
    const ColliderAABB *bb = (const ColliderAABB *)(b + boxes_at);
    for (int k = 0; k < boxes; k++)
        if (!(bb[k].max.x >= bb[k].min.x && bb[k].max.y >= bb[k].min.y && bb[k].max.z >= bb[k].min.z))
            REJECT(HEIGHTFIELD_LOAD_FORMAT, "a box with min above max");

    _Static_assert(sizeof(HeightFieldPost) == HEIGHTFIELD_FILE_POST, "a post is the file's five floats");
    _Static_assert(sizeof(ColliderAABB) == HEIGHTFIELD_FILE_BOX, "a box is the file's six floats");
    HeightFieldDef def = HEIGHTFIELD_DEF(.samples = s, .cols = cols, .rows = rows, .origin_x = ox, .origin_z = oz,
                                         .spacing = spacing, .height_scale = scale, .height_base = base,
                                         .posts = posts ? pp : NULL, .post_count = posts,
                                         .boxes = boxes ? bb : NULL, .box_count = boxes);
    if (!heightfield_init(hf, &def)) {
        free(data);
        return HEIGHTFIELD_LOAD_FORMAT;
    }
    hf->block = data;
    hf->block_bytes = (uint32_t)size;
    return HEIGHTFIELD_LOAD_OK;
}

// The largest file within the limits: refused before allocating for it
#define HF_MAX_FILE_BYTES (HEIGHTFIELD_FILE_HEADER + (size_t)HEIGHTFIELD_MAX_SAMPLES * 2 + 4 + \
                           (size_t)HEIGHTFIELD_MAX_POSTS * HEIGHTFIELD_FILE_POST + \
                           (size_t)HEIGHTFIELD_MAX_BOXES * HEIGHTFIELD_FILE_BOX)

HeightFieldLoadStatus heightfield_load(HeightField *hf, const char *path) {
    *hf = HEIGHTFIELD_EMPTY;
    HeightFieldLoadStatus status = HEIGHTFIELD_LOAD_IO;
    FILE *f = path ? fopen(path, "rb") : NULL;
    if (f) {
        long size = -1;
        if (fseek(f, 0, SEEK_END) == 0) size = ftell(f);
        if (size > (long)HF_MAX_FILE_BYTES) {
            status = HEIGHTFIELD_LOAD_LIMIT;
        } else if (size >= 0 && fseek(f, 0, SEEK_SET) == 0) {
            void *buf = malloc(size > 0 ? (size_t)size : 1);
            if (!buf) {
                status = HEIGHTFIELD_LOAD_NOMEM;
            } else if (fread(buf, 1, (size_t)size, f) == (size_t)size) {
                status = heightfield_parse(hf, buf, (size_t)size);  // takes buf
            } else {
                free(buf);
            }
        }
        fclose(f);
    }
    if (status != HEIGHTFIELD_LOAD_OK)
        ENGINE_LOG("heightfield_load: %s: %s: the field is empty\n", path ? path : "(null)",
                   heightfield_load_status_name(status));
    return status;
}

const char *heightfield_load_status_name(HeightFieldLoadStatus status) {
    static const char *const names[] = {"ok", "io", "format", "version", "limit", "nomem"};
    return (unsigned)status < sizeof(names) / sizeof(names[0]) ? names[status] : "?";
}

void heightfield_free(HeightField *hf) {
    if (!hf) return;
    free(hf->block);
    *hf = HEIGHTFIELD_EMPTY;
}

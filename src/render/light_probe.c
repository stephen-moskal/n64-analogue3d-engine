// Light probes (light_probe.h, docs/LIGHTING.md "Light probes"): sets loaded
// from LPB1 files, sampled, blended and applied. Pure code; host-tested.
//
// LPB1 (big-endian, written by tools/probe_build.py):
//   0  "LPB1"                    4  u16 version (LIGHT_PROBE_FILE_VERSION)
//   6  u8 kind (1 grid, 2 points) 7  u8 record bytes (LIGHT_PROBE_RECORD_BYTES)
//   8  u16 count x, y, z (a grid; 0 for points)
//   14 u16 probes                16 f32 origin x, y, z (a grid; 0 for points)
//   28 f32 cell x, y, z (a grid); a set of points: its reach, 0, 0
//   40 u32 CRC-32 of the bytes after the header
//   44 u32 reserved, 0
//   48 points only: probes * f32 x, y, z
//      then probes * LIGHT_PROBE_RECORD_BYTES: ambient r, g, b and colour r, g,
//      b (u8, LIGHT_PROBE_COLOR_ONE per 1.0), direction x, y, z (s8,
//      LIGHT_PROBE_DIR_ONE per 1.0); a grid's x fastest, then y, then z
//      then zeros to a multiple of 4 bytes

#include "light_probe.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <libdragon.h>          // debugf (compiled out of release builds)

#define KIND_GRID   1
#define KIND_POINTS 2
// The largest file within the limits: every sample, a grid's or the points'
#define MAX_FILE_BYTES (LIGHT_PROBE_HEADER_BYTES + LIGHT_PROBE_MAX_PROBES * LIGHT_PROBE_RECORD_BYTES + 4)
// Below this squared length the first moment has no direction: all ambient
#define MIN_MOMENT2 1e-10f

_Static_assert(LIGHT_PROBE_MAX_POINTS * (LIGHT_PROBE_RECORD_BYTES + LIGHT_PROBE_POINT_BYTES) <=
               LIGHT_PROBE_MAX_PROBES * LIGHT_PROBE_RECORD_BYTES, "a set of points fits the largest file");
_Static_assert(LIGHT_PROBE_MAX_PROBES <= 65535 && LIGHT_PROBE_MAX_SIDE <= 65535, "counts are u16 in the file");

// --- Reading the file ---

static uint32_t rd16(const uint8_t *p) { return (uint32_t)p[0] << 8 | p[1]; }
static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

static float bits_float(uint32_t b) {
    float f;
    memcpy(&f, &b, sizeof(f));
    return f;
}

// Finite, judged by the bits: the VR4300 traps on converting a NaN or an
// infinity, and -ffast-math lets the compiler assume a float is neither
static bool finite_bits(float f) {
    uint32_t b;
    memcpy(&b, &f, sizeof(b));
    return (b & 0x7F800000u) != 0x7F800000u;
}

// The standard CRC-32 (zlib's, Python's zlib.crc32), four bits at a time
static uint32_t lpb_crc32(const uint8_t *p, size_t n) {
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

typedef struct {
    int      kind, probes;
    int      count[3];
    float    origin[3], cell[3];
    uint32_t records_at;        // offset of the records
} Lpb1;

// Why a file was refused goes to the log (debug builds); the caller gets the status
#define REJECT(status, why) do { debugf("light_probe: %s\n", why); return (status); } while (0)

static size_t padded(size_t n) { return (n + 3) & ~(size_t)3; }

// Everything sampling could trip on, checked before the set is used
static LightProbeStatus lpb1_check(Lpb1 *h, const uint8_t *d, size_t size) {
    if (!d || size < LIGHT_PROBE_HEADER_BYTES) REJECT(LIGHT_PROBE_FORMAT, "shorter than the LPB1 header");
    if (memcmp(d, "LPB1", 4) != 0) REJECT(LIGHT_PROBE_FORMAT, "not an LPB1 file");
    if (rd16(d + 4) != LIGHT_PROBE_FILE_VERSION) REJECT(LIGHT_PROBE_VERSION, "an LPB1 of another version (rebuild it)");
    if (d[7] != LIGHT_PROBE_RECORD_BYTES || rd32(d + 44) != 0) REJECT(LIGHT_PROBE_FORMAT, "unknown record size or reserved bytes");
    h->kind = d[6];
    h->probes = (int)rd16(d + 14);
    for (int a = 0; a < 3; a++) {
        h->count[a] = (int)rd16(d + 8 + 2 * a);
        h->origin[a] = bits_float(rd32(d + 16 + 4 * a));
        h->cell[a] = bits_float(rd32(d + 28 + 4 * a));
        if (!finite_bits(h->origin[a]) || !finite_bits(h->cell[a])) REJECT(LIGHT_PROBE_FORMAT, "a number that is not finite");
    }
    if (h->probes < 1) REJECT(LIGHT_PROBE_FORMAT, "no probe");
    size_t body;
    if (h->kind == KIND_GRID) {
        for (int a = 0; a < 3; a++) {
            if (h->count[a] < 1) REJECT(LIGHT_PROBE_FORMAT, "a grid side of no probe");
            if (h->count[a] > LIGHT_PROBE_MAX_SIDE) REJECT(LIGHT_PROBE_LIMIT, "a grid side over LIGHT_PROBE_MAX_SIDE");
            // A side of one probe has no spacing; a longer one needs a positive one
            if (h->count[a] > 1 && !(h->cell[a] > 0.0f)) REJECT(LIGHT_PROBE_FORMAT, "a grid spacing that is not positive");
        }
        if (h->count[0] * h->count[1] * h->count[2] != h->probes) REJECT(LIGHT_PROBE_FORMAT, "probes != nx * ny * nz");
        if (h->probes > LIGHT_PROBE_MAX_PROBES) REJECT(LIGHT_PROBE_LIMIT, "more probes than LIGHT_PROBE_MAX_PROBES");
        h->records_at = LIGHT_PROBE_HEADER_BYTES;
        body = (size_t)h->probes * LIGHT_PROBE_RECORD_BYTES;
    } else if (h->kind == KIND_POINTS) {
        if (h->count[0] || h->count[1] || h->count[2]) REJECT(LIGHT_PROBE_FORMAT, "a set of points with grid counts");
        // A set of points keeps its reach in cell[0]
        if (!(h->cell[0] > 0.0f) || h->cell[1] != 0.0f || h->cell[2] != 0.0f)
            REJECT(LIGHT_PROBE_FORMAT, "a set of points without a positive reach");
        if (h->probes > LIGHT_PROBE_MAX_POINTS) REJECT(LIGHT_PROBE_LIMIT, "more points than LIGHT_PROBE_MAX_POINTS");
        h->records_at = LIGHT_PROBE_HEADER_BYTES + (uint32_t)h->probes * LIGHT_PROBE_POINT_BYTES;
        body = (size_t)h->probes * (LIGHT_PROBE_POINT_BYTES + LIGHT_PROBE_RECORD_BYTES);
    } else {
        REJECT(LIGHT_PROBE_FORMAT, "unknown kind");
    }
    if (size != padded(LIGHT_PROBE_HEADER_BYTES + body)) REJECT(LIGHT_PROBE_FORMAT, "file size does not match the header (truncated?)");
    if (lpb_crc32(d + LIGHT_PROBE_HEADER_BYTES, size - LIGHT_PROBE_HEADER_BYTES) != rd32(d + 40))
        REJECT(LIGHT_PROBE_CRC, "checksum mismatch");
    if (h->kind == KIND_POINTS) {
        for (int i = 0; i < 3 * h->probes; i++) {
            if (!finite_bits(bits_float(rd32(d + LIGHT_PROBE_HEADER_BYTES + 4 * i))))
                REJECT(LIGHT_PROBE_FORMAT, "a point that is not finite");
        }
    }
    return LIGHT_PROBE_OK;
}

void light_probe_set_empty(LightProbeSet *set) {
    *set = LIGHT_PROBE_SET_EMPTY;
}

// `buf` (size bytes, from malloc) becomes the set, or is freed
static LightProbeStatus adopt(LightProbeSet *set, uint8_t *buf, size_t size) {
    Lpb1 h;
    const LightProbeStatus status = lpb1_check(&h, buf, size);
    if (status != LIGHT_PROBE_OK) {
        free(buf);
        return status;
    }
    if (h.kind == KIND_POINTS) {
        // The positions as native floats, read in place: a no-op on the N64
        float *p = (float *)(buf + LIGHT_PROBE_HEADER_BYTES);
        for (int i = 0; i < 3 * h.probes; i++) p[i] = bits_float(rd32((const uint8_t *)&p[i]));
    }
    *set = LIGHT_PROBE_SET_EMPTY;
    set->data = buf;
    set->bytes = (uint32_t)size;
    set->records = buf + h.records_at;
    set->points = h.kind == KIND_POINTS ? (const float *)(buf + LIGHT_PROBE_HEADER_BYTES) : NULL;
    set->kind = h.kind == KIND_GRID ? LIGHT_PROBE_GRID : LIGHT_PROBE_POINTS;
    set->probes = (uint16_t)h.probes;
    if (h.kind == KIND_POINTS) {
        set->reach = h.cell[0];
    } else {
        for (int a = 0; a < 3; a++) {
            set->count[a] = (uint16_t)h.count[a];
            set->origin[a] = h.origin[a];
            set->cell[a] = h.cell[a];
            set->inv_cell[a] = h.cell[a] > 0.0f ? 1.0f / h.cell[a] : 0.0f;
        }
    }
    return LIGHT_PROBE_OK;
}

LightProbeStatus light_probe_parse(LightProbeSet *set, const void *data, size_t size) {
    light_probe_set_empty(set);
    Lpb1 h;
    LightProbeStatus status = lpb1_check(&h, data, size);     // before allocating for it
    if (status != LIGHT_PROBE_OK) return status;
    uint8_t *buf = malloc(size);
    if (!buf) return LIGHT_PROBE_NOMEM;
    memcpy(buf, data, size);
    return adopt(set, buf, size);
}

LightProbeStatus light_probe_load(LightProbeSet *set, const char *path) {
    light_probe_set_empty(set);
    LightProbeStatus status = LIGHT_PROBE_IO;
    FILE *fp = path ? fopen(path, "rb") : NULL;
    if (fp) {
        long size = -1;
        if (fseek(fp, 0, SEEK_END) == 0) size = ftell(fp);
        if (size > MAX_FILE_BYTES) {
            status = LIGHT_PROBE_LIMIT;             // larger than any set within the limits
        } else if (size >= 0 && fseek(fp, 0, SEEK_SET) == 0) {
            uint8_t *buf = malloc(size > 0 ? (size_t)size : 1);
            if (!buf) {
                status = LIGHT_PROBE_NOMEM;
            } else if (fread(buf, 1, (size_t)size, fp) == (size_t)size) {
                status = adopt(set, buf, (size_t)size);
            } else {
                free(buf);
            }
        }
        fclose(fp);
    }
    if (status != LIGHT_PROBE_OK)
        debugf("light_probe_load: %s: %s: an empty set\n", path ? path : "(null)", light_probe_status_name(status));
    return status;
}

void light_probe_free(LightProbeSet *set) {
    free(set->data);
    light_probe_set_empty(set);
}

const char *light_probe_status_name(LightProbeStatus status) {
    static const char *const names[] = {"ok", "io", "format", "version", "crc", "limit", "nomem"};
    return (unsigned)status < sizeof(names) / sizeof(names[0]) ? names[status] : "?";
}

// --- The linear form: mean irradiance m and first moment u per channel ---

typedef struct {
    float m[3];
    float u[3][3];
} Moments;

// One probe record, weighted, into the moments: m = ambient + colour / 4 (the
// mean of colour * max(0, n.d) over every n is a quarter of it), u = colour * d
static void add_record(Moments *s, const uint8_t *r, float w) {
    const float k = w * (1.0f / LIGHT_PROBE_COLOR_ONE);
    const float dk = 1.0f / LIGHT_PROBE_DIR_ONE;
    const float d[3] = {(float)(int8_t)r[6] * dk, (float)(int8_t)r[7] * dk, (float)(int8_t)r[8] * dk};
    for (int ch = 0; ch < 3; ch++) {
        const float c = (float)r[3 + ch] * k;
        s->m[ch] += (float)r[ch] * k + 0.25f * c;
        for (int a = 0; a < 3; a++) s->u[ch][a] += c * d[a];
    }
}

static void add_sample(Moments *s, const LightProbeSample *p, float w) {
    for (int ch = 0; ch < 3; ch++) {
        const float c = p->color[ch] * w;
        s->m[ch] += p->ambient[ch] * w + 0.25f * c;
        for (int a = 0; a < 3; a++) s->u[ch][a] += c * p->direction[a];
    }
}

// Back to an ambient and one directional term: the direction of the
// luminance-weighted first moment, each channel's colour its moment along
// it, the ambient what is left of the mean
static void refit(const Moments *s, LightProbeSample *out) {
    float l[3];
    for (int a = 0; a < 3; a++)
        l[a] = LIGHT_PROBE_LUMA_R * s->u[0][a] + LIGHT_PROBE_LUMA_G * s->u[1][a] + LIGHT_PROBE_LUMA_B * s->u[2][a];
    const float len2 = l[0] * l[0] + l[1] * l[1] + l[2] * l[2];
    // By its bits first: -ffast-math lets GCC turn !(x > y) into x <= y, which a NaN passes
    if (!finite_bits(len2) || len2 <= MIN_MOMENT2) {
        for (int ch = 0; ch < 3; ch++) {
            out->ambient[ch] = s->m[ch] > 0.0f ? s->m[ch] : 0.0f;
            out->color[ch] = 0.0f;
        }
        out->direction[0] = 0.0f;
        out->direction[1] = 1.0f;
        out->direction[2] = 0.0f;
        return;
    }
    const float inv = 1.0f / __builtin_sqrtf(len2);
    for (int a = 0; a < 3; a++) out->direction[a] = l[a] * inv;
    for (int ch = 0; ch < 3; ch++) {
        float c = s->u[ch][0] * out->direction[0] + s->u[ch][1] * out->direction[1] + s->u[ch][2] * out->direction[2];
        if (c < 0.0f) c = 0.0f;
        float a = s->m[ch] - 0.25f * c;
        out->color[ch] = c;
        out->ambient[ch] = a > 0.0f ? a : 0.0f;
    }
}

// --- Sampling ---

// p is finite (light_probe_sample() checked its bits)
static void grid_sample(const LightProbeSet *set, const float p[3], Moments *s) {
    int i0[3], i1[3];
    float f[3];
    for (int a = 0; a < 3; a++) {
        const int n = set->count[a];
        // The position in probes along this axis, clamped to the grid BEFORE
        // the conversion, which then takes the clamped value whatever order
        // the compiler gives the two (the VR4300 traps on converting a value
        // out of an int's range; a conversion under a range test can be run
        // ahead of the test, docs/SPRITE_ANIM.md)
        float t = (p[a] - set->origin[a]) * set->inv_cell[a];
        if (!finite_bits(t) || n < 2) t = 0.0f;             // a far position, a side of one probe
        const float last = (float)(n > 1 ? n - 1 : 0);
        t = t > 0.0f ? t : 0.0f;
        t = t < last ? t : last;
        int i = (int)t;
        if (i > n - 2) i = n > 1 ? n - 2 : 0;               // on the last probe: the last cell's far end
        i0[a] = i;
        i1[a] = n > 1 ? i + 1 : 0;
        f[a] = n > 1 ? t - (float)i : 0.0f;
    }
    const int nx = set->count[0], nxy = set->count[0] * set->count[1];
    for (int c = 0; c < 8; c++) {
        const float w = ((c & 1) ? f[0] : 1.0f - f[0]) * ((c & 2) ? f[1] : 1.0f - f[1]) * ((c & 4) ? f[2] : 1.0f - f[2]);
        if (w <= 0.0f) continue;
        const int idx = ((c & 1) ? i1[0] : i0[0]) + nx * ((c & 2) ? i1[1] : i0[1]) + nxy * ((c & 4) ? i1[2] : i0[2]);
        add_record(s, set->records + (size_t)idx * LIGHT_PROBE_RECORD_BYTES, w);
    }
}

// Every point within the set's reach R, weighted 1/d^2 - 1/R^2 (d no less
// than LIGHT_PROBE_POINT_NEAR): each weight is a continuous function of the
// position that reaches 0 at R, so the blend has no step anywhere, also where
// points are equally far (a section of a corridor, the centre of a box), and
// the weights cannot all vanish while one point is within R. Near a point its
// weight, 1/NEAR^2 - 1/R^2, outweighs a point at d by about (d / NEAR)^2: a
// sample there is that point's light to that ratio, not exactly. Outside
// every point's reach: the nearest point's light (the last point to drop out
// of the blend is the nearest, so leaving the reach is no step either)
static void points_sample(const LightProbeSet *set, const float p[3], Moments *s) {
    const float near2 = LIGHT_PROBE_POINT_NEAR * LIGHT_PROBE_POINT_NEAR;
    const float reach2 = set->reach * set->reach;
    const float inv_reach2 = 1.0f / reach2;
    float sum = 0.0f, nearest_d2 = 0.0f;
    int nearest = 0;
    for (int i = 0; i < set->probes; i++) {
        const float *q = set->points + 3 * i;
        const float dx = q[0] - p[0], dy = q[1] - p[1], dz = q[2] - p[2];
        float d2 = dx * dx + dy * dy + dz * dz;
        if (i == 0 || d2 < nearest_d2) {
            nearest_d2 = d2;
            nearest = i;
        }
        if (d2 >= reach2) continue;                         // no division for a point out of reach
        if (d2 < near2) d2 = near2;
        const float w = 1.0f / d2 - inv_reach2;
        if (w <= 0.0f) continue;
        add_record(s, set->records + (size_t)i * LIGHT_PROBE_RECORD_BYTES, w);
        sum += w;
    }
    if (sum > 0.0f) {
        // The weights normalised afterwards: the moments are linear in them
        const float inv = 1.0f / sum;
        for (int ch = 0; ch < 3; ch++) {
            s->m[ch] *= inv;
            for (int a = 0; a < 3; a++) s->u[ch][a] *= inv;
        }
    } else {
        add_record(s, set->records + (size_t)nearest * LIGHT_PROBE_RECORD_BYTES, 1.0f);
    }
}

void light_probe_sample(const LightProbeSet *set, const vec3_t *position, LightProbeSample *out) {
    if (set->kind == LIGHT_PROBE_EMPTY || !set->records) {
        *out = set->fallback;
        return;
    }
    float p[3] = {position->x, position->y, position->z};
    // Checked by its bits, once for both kinds: a position that is not finite
    // samples at the grid's origin or on the first point (no NaN reaches the
    // weights, the integer conversion or the light it gives)
    if (!finite_bits(p[0]) || !finite_bits(p[1]) || !finite_bits(p[2])) {
        const float *at = set->kind == LIGHT_PROBE_GRID ? set->origin : set->points;
        p[0] = at[0];
        p[1] = at[1];
        p[2] = at[2];
    }
    Moments s = {0};
    if (set->kind == LIGHT_PROBE_GRID) grid_sample(set, p, &s);
    else points_sample(set, p, &s);
    refit(&s, out);
}

bool light_probe_get(const LightProbeSet *set, int index, LightProbeSample *out, vec3_t *position) {
    if (set->kind == LIGHT_PROBE_EMPTY || !set->records || index < 0 || index >= set->probes) return false;
    if (out) {
        Moments s = {0};
        add_record(&s, set->records + (size_t)index * LIGHT_PROBE_RECORD_BYTES, 1.0f);
        refit(&s, out);
    }
    if (position) {
        if (set->kind == LIGHT_PROBE_POINTS) {
            const float *q = set->points + 3 * index;
            *position = (vec3_t){q[0], q[1], q[2]};
        } else {
            const int nx = set->count[0], ny = set->count[1];
            const int ix = index % nx, iy = (index / nx) % ny, iz = index / (nx * ny);
            *position = (vec3_t){set->origin[0] + (float)ix * set->cell[0], set->origin[1] + (float)iy * set->cell[1],
                                 set->origin[2] + (float)iz * set->cell[2]};
        }
    }
    return true;
}

bool light_probe_bounds(const LightProbeSet *set, vec3_t *min, vec3_t *max) {
    if (set->kind == LIGHT_PROBE_EMPTY || !set->records) return false;
    float lo[3], hi[3];
    if (set->kind == LIGHT_PROBE_GRID) {
        for (int a = 0; a < 3; a++) {
            lo[a] = set->origin[a];
            hi[a] = set->origin[a] + (float)(set->count[a] - 1) * set->cell[a];
        }
    } else {
        for (int a = 0; a < 3; a++) lo[a] = hi[a] = set->points[a];
        for (int i = 1; i < set->probes; i++) {
            for (int a = 0; a < 3; a++) {
                const float v = set->points[3 * i + a];
                if (v < lo[a]) lo[a] = v;
                if (v > hi[a]) hi[a] = v;
            }
        }
    }
    *min = (vec3_t){lo[0], lo[1], lo[2]};
    *max = (vec3_t){hi[0], hi[1], hi[2]};
    return true;
}

// --- Blending ---

// A sample from the caller, made safe to compute with: a number that is not
// finite becomes 0 (judged by its bits), a direction without length up. The
// samples this file makes are finite already
static LightProbeSample finite_sample(const LightProbeSample *in) {
    LightProbeSample s = *in;
    for (int k = 0; k < 3; k++) {
        if (!finite_bits(s.ambient[k])) s.ambient[k] = 0.0f;
        if (!finite_bits(s.color[k])) s.color[k] = 0.0f;
        if (!finite_bits(s.direction[k])) s.direction[k] = 0.0f;
    }
    if (s.direction[0] == 0.0f && s.direction[1] == 0.0f && s.direction[2] == 0.0f) s.direction[1] = 1.0f;
    return s;
}

void light_probe_mix(const LightProbeSample *a, const LightProbeSample *b, float t, LightProbeSample *out) {
    if (!finite_bits(t)) t = 0.0f;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    const LightProbeSample fa = finite_sample(a), fb = finite_sample(b);
    Moments s = {0};
    add_sample(&s, &fa, 1.0f - t);
    add_sample(&s, &fb, t);
    refit(&s, out);
}

void light_probe_smooth_reset(LightProbeSmooth *state) {
    memset(state, 0, sizeof(*state));
}

// e^-x for x >= 0 without libm: 1 / (the first five terms of e^x); within
// 0.2 % of e^-x up to x = 1, and a step is rarely more than a fraction of the
// time constant
static float exp_neg(float x) {
    if (!finite_bits(x) || x >= 16.0f) return 0.0f;
    const float p = 1.0f + x * (1.0f + x * (0.5f + x * (1.0f / 6.0f + x * (1.0f / 24.0f))));
    return 1.0f / p;
}

void light_probe_smooth(LightProbeSmooth *state, const LightProbeSample *target, float dt, float seconds,
                        LightProbeSample *out) {
    const LightProbeSample ft = finite_sample(target);
    Moments t = {0};
    add_sample(&t, &ft, 1.0f);
    float k = 1.0f;
    if (state->primed && finite_bits(seconds) && seconds > 0.0f && finite_bits(dt) && dt >= 0.0f)
        k = 1.0f - exp_neg(dt / seconds);
    for (int ch = 0; ch < 3; ch++) {
        state->m[ch] += k * (t.m[ch] - state->m[ch]);
        for (int a = 0; a < 3; a++) state->u[ch][a] += k * (t.u[ch][a] - state->u[ch][a]);
    }
    state->primed = true;
    Moments s;
    memcpy(s.m, state->m, sizeof(s.m));
    memcpy(s.u, state->u, sizeof(s.u));
    refit(&s, out);
}

// --- Applying a sample ---

void light_probe_to_light(const LightProbeSample *in, LightConfig *light) {
    const LightProbeSample fs = finite_sample(in);       // the scene's light never takes a NaN
    const LightProbeSample *s = &fs;
    float top = 0.0f;
    for (int ch = 0; ch < 3; ch++) {
        light->ambient[ch] = s->ambient[ch] > 0.0f ? s->ambient[ch] : 0.0f;
        if (s->color[ch] > top) top = s->color[ch];
    }
    // The CPU path takes the colour as 0..1 and a multiplier: a brighter key
    // goes into the multiplier
    const float scale = top > 1.0f ? 1.0f / top : 1.0f;
    for (int ch = 0; ch < 3; ch++) light->sun_color[ch] = s->color[ch] > 0.0f ? s->color[ch] * scale : 0.0f;
    light->sun_intensity = top > 1.0f ? top : 1.0f;
    for (int a = 0; a < 3; a++) light->direction[a] = s->direction[a];
}

void light_probe_from_light(const LightConfig *light, LightProbeSample *out) {
    for (int ch = 0; ch < 3; ch++) {
        out->ambient[ch] = light->ambient[ch];
        out->color[ch] = light->sun_color[ch] * light->sun_intensity;
    }
    for (int a = 0; a < 3; a++) out->direction[a] = light->direction[a];
}

// --- Telemetry ---

// An integer into buf at *n, with a sign when asked; nothing past size - 1
static void put_int(char *buf, int size, int *n, int v, bool sign) {
    char digits[12];
    int k = 0;
    const bool neg = v < 0;
    unsigned u = neg ? 0u - (unsigned)v : (unsigned)v;
    do {
        digits[k++] = (char)('0' + u % 10u);
        u /= 10u;
    } while (u && k < (int)sizeof(digits));
    if ((neg || sign) && *n < size - 1) buf[(*n)++] = neg ? '-' : '+';
    while (k > 0 && *n < size - 1) buf[(*n)++] = digits[--k];
}

static void put_str(char *buf, int size, int *n, const char *s) {
    while (*s && *n < size - 1) buf[(*n)++] = *s++;
}

// A value as an integer, rounded, within what an int holds
static int rounded(float v, float scale) {
    if (!finite_bits(v)) return 0;
    v *= scale;
    if (v > 99999.0f) v = 99999.0f;
    if (v < -99999.0f) v = -99999.0f;
    return (int)(v < 0.0f ? v - 0.5f : v + 0.5f);
}

int light_probe_describe(const LightProbeSample *s, char *buf, int size) {
    if (!buf || size < 1) return 0;
    int n = 0;
    const char *const labels[3] = {"amb ", " key ", " dir "};
    const float *const values[3] = {s->ambient, s->color, s->direction};
    for (int g = 0; g < 3; g++) {
        put_str(buf, size, &n, labels[g]);
        for (int k = 0; k < 3; k++) {
            if (k) put_str(buf, size, &n, " ");
            put_int(buf, size, &n, rounded(values[g][k], g == 2 ? 100.0f : 255.0f), g == 2);
        }
    }
    buf[n] = '\0';
    return n;
}

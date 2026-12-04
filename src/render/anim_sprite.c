#include "anim_sprite.h"
#include <libdragon.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Animated sprites (anim_sprite.h, docs/SPRITE_ANIM.md). No rendering
// dependencies: compiled into the host unit tests.

// --- ANM1 version 1 ---
//
// Written by tools/anim_build.py; the byte layout is the table in
// docs/SPRITE_ANIM.md, which this loader is written from. Big-endian. The
// header is read byte by byte; the clips and entries are read in place as
// AnimClip / AnimEntry records once checked (the N64 reads big-endian, and a
// little-endian host swaps them first).

#define ANM1_VERSION          1
#define ANM1_HEADER_BYTES     32
#define ANM1_RECORD_BYTES     8                 // a clip, an entry
#define ANM1_MAX_STRING_BYTES 0xFFFF
#define ANM1_MAX_DURATION     ((uint32_t)ANIM_MAX_DURATION_S * ANIM_TICKS_PER_SECOND)
#define ANM1_MAX_PATH         (ANIM_NAME_MAX + 16)              // "rom:/" + a name + ".sprite"

// The largest file within the limits: anim_sheet_load() refuses anything
// bigger before allocating for it
#define ANM1_MAX_FILE_BYTES (ANM1_HEADER_BYTES + 2 * ((ANIM_MAX_EVENT_IDS + 1) & ~1) + \
                             ANM1_RECORD_BYTES * (ANIM_MAX_CLIPS + ANIM_MAX_CLIPS * ANIM_MAX_CLIP_FRAMES) + \
                             ANM1_MAX_STRING_BYTES)

_Static_assert(sizeof(AnimClip) == ANM1_RECORD_BYTES && sizeof(AnimEntry) == ANM1_RECORD_BYTES,
               "ANM1 records are read in place");
_Static_assert(ANIM_MAX_EVENT_IDS <= 16, "AnimSprite.fired and AnimEntry.events have 16 bits");
_Static_assert(ANIM_MAX_FRAMES <= 255 && ANIM_MAX_CLIPS <= 255 && ANIM_MAX_CLIP_FRAMES <= 255,
               "frames, clips and entry positions are bytes");
_Static_assert(sizeof(void *) != 4 || sizeof(AnimSprite) == 32, "AnimSprite is 32 bytes on the N64");
_Static_assert(_Alignof(AnimSprite) == 16, "an update's 16 bytes are one D-cache line");
_Static_assert(ANIM_MAX_DURATION_S <= 65535, "durations are u32 ticks of 2^-16 s");

// Where the sections of a checked file start, and its counts
typedef struct {
    const uint8_t *names, *clips, *entries;
    const char *strings;
    int frame_w, frame_h, columns, rows, frame_count, format;
    int clip_count, event_count, entry_count, sprite_path;
    uint32_t string_bytes;
} Anm1;

static uint16_t rd16(const uint8_t *p) { return (uint16_t)((p[0] << 8) | p[1]); }
static uint32_t rd32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

// CRC-32 as zlib computes it (reflected, polynomial 0xEDB88320), four bits
// at a time: a 64-byte table, and loading is not hot
static uint32_t anm1_crc32(const uint8_t *p, size_t n) {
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

// Bits per texel of a format; 0 for one a sheet cannot have
static int format_bits(int fmt) {
    switch (fmt) {
    case ANIM_FMT_CI4: case ANIM_FMT_IA4: case ANIM_FMT_I4:     return 4;
    case ANIM_FMT_CI8: case ANIM_FMT_IA8: case ANIM_FMT_I8:     return 8;
    case ANIM_FMT_RGBA16: case ANIM_FMT_IA16:                   return 16;
    case ANIM_FMT_RGBA32:                                       return 32;
    default:                                                    return 0;
    }
}

// One frame uploaded on its own, as rdpq_tex.c lays it out: 4-bit rows
// rounded to whole bytes, each row padded to 8 bytes, RGBA32 split into two
// halves, and the upper 2 KB left to a palette (CI) or the second half
// (RGBA32)
static bool frame_fits_tmem(int fmt, int w, int h) {
    int bits = format_bits(fmt);
    if (bits == 4) w = (w + 1) & ~1;
    int bytes = w * bits / 8;
    if (fmt == ANIM_FMT_RGBA32) bytes /= 2;
    int pitch = (bytes + 7) & ~7;
    int tmem = (fmt == ANIM_FMT_CI4 || fmt == ANIM_FMT_CI8 || fmt == ANIM_FMT_RGBA32) ? 2048 : 4096;
    return pitch * h <= tmem;
}

// A string of the table: inside it, not empty, shorter than `max` with its NUL
static bool string_ok(const Anm1 *f, uint32_t off, size_t max) {
    if (off >= f->string_bytes || f->strings[off] == '\0') return false;
    return strnlen(f->strings + off, f->string_bytes - off) < max;
}

// Why a file was refused goes to the log (debug builds); the caller gets the status
#define REJECT(status, why) do { debugf("anim_parse: %s\n", why); return (status); } while (0)

// Everything a player could trip on, checked before the sheet is used: the
// player indexes clips, entries and frames without checking them again
static AnimLoadStatus anm1_check(Anm1 *f, const uint8_t *d, size_t size) {
    if (!d || size < ANM1_HEADER_BYTES) REJECT(ANIM_LOAD_FORMAT, "shorter than the ANM1 header");
    if (memcmp(d, "ANM1", 4) != 0) REJECT(ANIM_LOAD_FORMAT, "not an ANM1 file");
    if (rd16(d + 4) != ANM1_VERSION) REJECT(ANIM_LOAD_VERSION, "unknown ANM1 version (rebuild with tools/anim_build.py)");
    if (rd16(d + 6) != 0 || rd16(d + 26) != 0) REJECT(ANIM_LOAD_FORMAT, "unknown header flags or reserved bytes");
    f->frame_w = rd16(d + 8);
    f->frame_h = rd16(d + 10);
    f->columns = rd16(d + 12);
    f->rows = rd16(d + 14);
    f->frame_count = d[16];
    f->format = d[17];
    f->clip_count = d[18];
    f->event_count = d[19];
    f->entry_count = rd16(d + 20);
    f->sprite_path = rd16(d + 22);
    f->string_bytes = rd16(d + 24);
    if (!f->frame_w || !f->frame_h || !f->columns || !f->rows || !f->frame_count || !f->clip_count ||
        !f->entry_count || !f->string_bytes)
        REJECT(ANIM_LOAD_FORMAT, "a size or count of zero");
    if ((uint32_t)f->columns * (uint32_t)f->frame_w > ANIM_MAX_SHEET_SIDE ||
        (uint32_t)f->rows * (uint32_t)f->frame_h > ANIM_MAX_SHEET_SIDE ||
        f->frame_count > ANIM_MAX_FRAMES || f->clip_count > ANIM_MAX_CLIPS ||
        f->event_count > ANIM_MAX_EVENT_IDS || f->entry_count > ANIM_MAX_CLIPS * ANIM_MAX_CLIP_FRAMES)
        REJECT(ANIM_LOAD_LIMIT, "a count over the engine's limits (anim_sprite.h ANIM_MAX_*)");
    if (f->frame_count > f->columns * f->rows) REJECT(ANIM_LOAD_FORMAT, "more frames than the grid holds");
    int bits = format_bits(f->format);
    if (!bits) REJECT(ANIM_LOAD_FORMAT, "unknown texel format");
    if (bits == 4 && (f->frame_w & 1)) REJECT(ANIM_LOAD_FORMAT, "a 4-bit sheet with an odd frame width");
    if (!frame_fits_tmem(f->format, f->frame_w, f->frame_h)) REJECT(ANIM_LOAD_LIMIT, "a frame does not fit TMEM");

    size_t names_bytes = 2 * (((size_t)f->event_count + 1) & ~(size_t)1);
    size_t need = ANM1_HEADER_BYTES + names_bytes +
                  ANM1_RECORD_BYTES * ((size_t)f->clip_count + (size_t)f->entry_count) + f->string_bytes;
    if (size != need) REJECT(ANIM_LOAD_FORMAT, "file size does not match the header (truncated?)");
    if (anm1_crc32(d + ANM1_HEADER_BYTES, size - ANM1_HEADER_BYTES) != rd32(d + 28))
        REJECT(ANIM_LOAD_CRC, "checksum mismatch");

    f->names = d + ANM1_HEADER_BYTES;
    f->clips = f->names + names_bytes;
    f->entries = f->clips + ANM1_RECORD_BYTES * f->clip_count;
    f->strings = (const char *)(f->entries + ANM1_RECORD_BYTES * f->entry_count);

    if (f->strings[f->string_bytes - 1] != '\0') REJECT(ANIM_LOAD_FORMAT, "string table not terminated");
    if (!string_ok(f, 0, ANIM_NAME_MAX) || !string_ok(f, f->sprite_path, ANM1_MAX_PATH))
        REJECT(ANIM_LOAD_FORMAT, "bad sheet name or sprite path");

    for (int i = 0; i < f->event_count; i++) {
        uint16_t name = rd16(f->names + 2 * i);
        if (!string_ok(f, name, ANIM_NAME_MAX)) REJECT(ANIM_LOAD_FORMAT, "bad event name");
        for (int k = 0; k < i; k++)
            if (strcmp(f->strings + name, f->strings + rd16(f->names + 2 * k)) == 0)
                REJECT(ANIM_LOAD_FORMAT, "two events of one name");
    }
    if ((f->event_count & 1) && rd16(f->names + 2 * f->event_count) != 0)
        REJECT(ANIM_LOAD_FORMAT, "non-zero padding after the event names");

    // Clips tile the entries in order; each entry shows a frame of the sheet
    // and fires declared events only
    int next = 0;
    for (int c = 0; c < f->clip_count; c++) {
        const uint8_t *r = f->clips + ANM1_RECORD_BYTES * c;
        uint16_t name = rd16(r);
        int first = rd16(r + 2), count = r[4], mode = r[5];
        if (!string_ok(f, name, ANIM_NAME_MAX)) REJECT(ANIM_LOAD_FORMAT, "bad clip name");
        for (int k = 0; k < c; k++)
            if (strcmp(f->strings + name, f->strings + rd16(f->clips + ANM1_RECORD_BYTES * k)) == 0)
                REJECT(ANIM_LOAD_FORMAT, "two clips of one name");
        if (count > ANIM_MAX_CLIP_FRAMES) REJECT(ANIM_LOAD_LIMIT, "a clip over ANIM_MAX_CLIP_FRAMES entries");
        if (count == 0 || mode > ANIM_PINGPONG || rd16(r + 6) != 0 || first != next ||
            first + count > f->entry_count)
            REJECT(ANIM_LOAD_FORMAT, "bad clip record (entries, mode or reserved bytes)");
        int events = 0;
        for (int i = first; i < first + count; i++) {
            const uint8_t *e = f->entries + ANM1_RECORD_BYTES * i;
            uint32_t duration = rd32(e);
            uint16_t mask = rd16(e + 4);
            if (duration == 0 || duration > ANM1_MAX_DURATION) REJECT(ANIM_LOAD_FORMAT, "a frame duration out of range");
            if (e[6] >= f->frame_count) REJECT(ANIM_LOAD_FORMAT, "an entry shows a frame the sheet does not have");
            if ((uint32_t)mask >> f->event_count) REJECT(ANIM_LOAD_FORMAT, "an event id the sheet does not name");
            if (e[7] != __builtin_popcount(mask)) REJECT(ANIM_LOAD_FORMAT, "an entry's event count does not match");
            events += e[7];
        }
        if (events > ANIM_MAX_EVENTS) REJECT(ANIM_LOAD_LIMIT, "a clip over ANIM_MAX_EVENTS events");
        next += count;
    }
    if (next != f->entry_count) REJECT(ANIM_LOAD_FORMAT, "clips do not cover the entries");
    return ANIM_LOAD_OK;
}

// --- Sheets ---

// What an empty sheet plays: one entry showing frame 0 for 18 hours, again
// and again, with no events
static const AnimClip empty_clip = {.name = 0, .first = 0, .count = 1, .mode = ANIM_LOOP};
static const AnimEntry empty_entry = {.duration = 0xFFFFFFFFu, .frame = 0};
static const AnimSheet empty_sheet = {
    .clips = &empty_clip, .entries = &empty_entry, .strings = "",
    .columns = 1, .rows = 1, .column_recip = (1u << 24) + 1, .entry_count = 1, .frame_count = 1, .clip_count = 1,
};

void anim_sheet_set_empty(AnimSheet *sheet) {
    *sheet = empty_sheet;
}

#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
static void swap16(uint8_t *p) { uint8_t t = p[0]; p[0] = p[1]; p[1] = t; }
#endif

// The checked file as the records' native layout: a no-op on the N64
static void anm1_to_native(uint8_t *d, const Anm1 *f) {
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    uint8_t *names = d + (f->names - (const uint8_t *)d);
    for (int i = 0; i < f->event_count; i++) swap16(names + 2 * i);
    uint8_t *r = d + (f->clips - (const uint8_t *)d);
    for (int i = 0; i < f->clip_count + f->entry_count; i++, r += ANM1_RECORD_BYTES) {
        if (i < f->clip_count) {
            swap16(r); swap16(r + 2); swap16(r + 6);    // name, first, reserved
        } else {
            uint8_t t = r[0]; r[0] = r[3]; r[3] = t;    // duration
            t = r[1]; r[1] = r[2]; r[2] = t;
            swap16(r + 4);                              // events
        }
    }
#else
    (void)d; (void)f;
#endif
}

// `buf` (size bytes, from malloc) becomes the sheet, or is freed
static AnimLoadStatus adopt(AnimSheet *out, uint8_t *buf, size_t size) {
    Anm1 f;
    AnimLoadStatus status = anm1_check(&f, buf, size);
    if (status != ANIM_LOAD_OK) {
        free(buf);
        return status;
    }
    anm1_to_native(buf, &f);
    *out = (AnimSheet){
        .clips = (const AnimClip *)f.clips, .entries = (const AnimEntry *)f.entries,
        .event_names = (const uint16_t *)f.names, .strings = f.strings,
        .data = buf, .bytes = (uint32_t)size,
        .frame_w = (uint16_t)f.frame_w, .frame_h = (uint16_t)f.frame_h,
        .columns = (uint16_t)f.columns, .rows = (uint16_t)f.rows,
        .column_recip = (1u << 24) / (uint32_t)f.columns + 1,
        .entry_count = (uint16_t)f.entry_count, .sprite_path = (uint16_t)f.sprite_path,
        .frame_count = (uint8_t)f.frame_count, .format = (uint8_t)f.format,
        .clip_count = (uint8_t)f.clip_count, .event_count = (uint8_t)f.event_count,
    };
    return ANIM_LOAD_OK;
}

AnimLoadStatus anim_sheet_parse(AnimSheet *out, const void *data, size_t size) {
    anim_sheet_set_empty(out);
    Anm1 f;
    AnimLoadStatus status = anm1_check(&f, data, size);       // before allocating for it
    if (status != ANIM_LOAD_OK) return status;
    uint8_t *buf = malloc(size);
    if (!buf) return ANIM_LOAD_NOMEM;
    memcpy(buf, data, size);
    return adopt(out, buf, size);
}

AnimLoadStatus anim_sheet_load(AnimSheet *out, const char *path) {
    anim_sheet_set_empty(out);
    AnimLoadStatus status = ANIM_LOAD_IO;
    FILE *fp = path ? fopen(path, "rb") : NULL;
    if (fp) {
        long size = -1;
        if (fseek(fp, 0, SEEK_END) == 0) size = ftell(fp);
        if (size > ANM1_MAX_FILE_BYTES) {
            status = ANIM_LOAD_LIMIT;               // bigger than any sheet within the limits
        } else if (size >= 0 && fseek(fp, 0, SEEK_SET) == 0) {
            uint8_t *buf = malloc(size > 0 ? (size_t)size : 1);
            if (!buf) {
                status = ANIM_LOAD_NOMEM;
            } else if (fread(buf, 1, (size_t)size, fp) == (size_t)size) {
                status = adopt(out, buf, (size_t)size);
            } else {
                free(buf);
            }
        }
        fclose(fp);
    }
    if (status != ANIM_LOAD_OK) debugf("anim_load: %s: %s\n", path ? path : "(null)", anim_load_status_name(status));
    return status;
}

void anim_sheet_free(AnimSheet *sheet) {
    free(sheet->data);
    anim_sheet_set_empty(sheet);
}

const char *anim_load_status_name(AnimLoadStatus status) {
    static const char *const names[] = {"ok", "io", "format", "version", "crc", "limit", "nomem"};
    return (unsigned)status < sizeof(names) / sizeof(names[0]) ? names[status] : "?";
}

int anim_sheet_clip_index(const AnimSheet *sheet, const char *name) {
    for (int i = 0; name && i < sheet->clip_count; i++)
        if (strcmp(sheet->strings + sheet->clips[i].name, name) == 0) return i;
    return -1;
}

int anim_sheet_event_id(const AnimSheet *sheet, const char *name) {
    for (int i = 0; name && i < sheet->event_count; i++)
        if (strcmp(sheet->strings + sheet->event_names[i], name) == 0) return i;
    return -1;
}

const char *anim_sheet_clip_name(const AnimSheet *sheet, int clip) {
    return clip >= 0 && clip < sheet->clip_count ? sheet->strings + sheet->clips[clip].name : "";
}

const char *anim_sheet_event_name(const AnimSheet *sheet, int id) {
    return id >= 0 && id < sheet->event_count ? sheet->strings + sheet->event_names[id] : "";
}

bool anim_clip_pass(const AnimSheet *sheet, int clip, uint32_t *ticks, int *events) {
    if (clip < 0 || clip >= sheet->clip_count) return false;
    const AnimClip *c = &sheet->clips[clip];
    const AnimEntry *e = &sheet->entries[c->first];
    uint32_t t = 0;
    int n = 0;
    for (int i = 0; i < c->count; i++) {
        // A ping-pong pass enters its inner entries twice (there and back)
        int times = c->mode == ANIM_PINGPONG && c->count > 1 && i > 0 && i < c->count - 1 ? 2 : 1;
        t += times * e[i].duration;
        n += times * e[i].event_count;
    }
    if (ticks) *ticks = t;
    if (events) *events = n;
    return true;
}

AnimRect anim_sheet_frame_rect(const AnimSheet *sheet, int frame) {
    if (sheet->columns == 0) return (AnimRect){0, 0, 0, 0};       // never loaded (all zeros)
    if (frame < 0 || frame >= sheet->frame_count) frame = 0;
    int s0 = frame % sheet->columns * sheet->frame_w, t0 = frame / sheet->columns * sheet->frame_h;
    return (AnimRect){(uint16_t)s0, (uint16_t)t0, (uint16_t)(s0 + sheet->frame_w), (uint16_t)(t0 + sheet->frame_h)};
}

AnimImageCheck anim_sheet_check_image(const AnimSheet *sheet, int format, int width, int height) {
    if (!sheet || !sheet->data || sheet->frame_w == 0) return ANIM_IMAGE_NO_SHEET;
    if (format != sheet->format) return ANIM_IMAGE_FORMAT;
    if (width != sheet->columns * sheet->frame_w || height != sheet->rows * sheet->frame_h) return ANIM_IMAGE_SIZE;
    return ANIM_IMAGE_OK;
}

// --- Frames without a player ---

// The pass is anim_clip_pass()'s, summed here rather than by calling it: a
// second caller would change how GCC builds the player's advance, which
// calls it on its rare path
bool anim_clip_time_init(AnimClipTime *ct, const AnimSheet *sheet, int clip) {
    if (!sheet || clip < 0 || clip >= sheet->clip_count) {
        // The empty sheet's one entry: frame 0, about 18 hours long
        *ct = (AnimClipTime){.entries = &empty_entry, .pass = empty_entry.duration, .count = 1, .mode = ANIM_LOOP};
        return false;
    }
    const AnimClip *c = &sheet->clips[clip];
    const AnimEntry *e = &sheet->entries[c->first];
    uint32_t pass = 0;
    for (int i = 0; i < c->count; i++)      // a ping-pong pass enters its inner entries twice
        pass += (c->mode == ANIM_PINGPONG && i > 0 && i < c->count - 1 ? 2u : 1u) * e[i].duration;
    *ct = (AnimClipTime){.entries = e, .pass = pass, .count = c->count, .mode = c->mode};
    return true;
}

int anim_clip_time_frame(const AnimClipTime *ct, uint32_t ticks) {
    const AnimEntry *e = ct->entries;
    const int n = ct->count;
    if (ticks >= ct->pass) {
        if (ct->mode == ANIM_ONCE) return e[n - 1].frame;   // the last entry stays
        ticks %= ct->pass;
    }
    for (int i = 0; i < n; i++) {
        if (ticks < e[i].duration) return e[i].frame;
        ticks -= e[i].duration;
    }
    // A ping-pong's way back, over the inner entries (anim_clip_pass counts
    // them twice; a loop or once-clip never gets here)
    for (int i = n - 2; i >= 1; i--) {
        if (ticks < e[i].duration) return e[i].frame;
        ticks -= e[i].duration;
    }
    return e[n - 1].frame;
}

int anim_clip_frame_at(const AnimSheet *sheet, int clip, uint32_t ticks) {
    AnimClipTime ct;
    anim_clip_time_init(&ct, sheet, clip);
    return anim_clip_time_frame(&ct, ticks);
}

// --- The player ---
//
// Time is fixed point: `remaining` counts 2^-32 s, a frame's duration is its
// ticks of 2^-16 s shifted up by 16. A float times 2^32 is exact, and a float
// of 2^23 or more is a whole number, so dt * |speed| from 2^-9 s (2 ms) up
// converts without rounding: the sum of the steps is the sum of the floats,
// and dt and two halves of it give the same time to the unit. The update runs
// once per player per frame: the common case (the frame does not change) is
// inline in the header, a multiply, a conversion and a 64-bit subtract on the
// struct's first 16 bytes; frame changes and everything rare are here.

#define TIME_SHIFT      16                          // entry ticks (2^-16 s) -> player time (2^-32 s)
#define TIME_ONE_F      4294967296.0f               // 2^32: one second of player time
#define STEP_MAX        ((uint64_t)1 << 42)         // the most one update advances: 1024 s

_Static_assert(ANIM_STEP_MAX_BITS == 0x54800000u, "the bits of 2^42 as a float");

static inline uint64_t entry_time(const AnimEntry *e) {
    return (uint64_t)e->duration << TIME_SHIFT;
}

// The frame's place in the grid without a division (37 cycles on the VR4300):
// frame * ceil'(2^24 / columns) >> 24 is the row for every frame below 256 and
// every grid up to 1024 columns (frame * columns < 2^24)
static void set_frame(AnimSprite *p, const AnimSheet *s, int frame) {
    uint32_t row = ((uint32_t)frame * s->column_recip) >> 24;
    p->frame = (uint8_t)frame;
    p->s0 = (uint16_t)((frame - row * s->columns) * s->frame_w);
    p->t0 = (uint16_t)(row * s->frame_h);
}

// The sheet a player plays: its own, or the empty one while that is a struct
// of zeros (not loaded yet). The player keeps its pointer, so play() after
// the load finds the loaded clips.
static inline const AnimSheet *sheet_of(const AnimSprite *p) {
    return p->sheet->clip_count ? p->sheet : &empty_sheet;
}

// The sign of a stored speed, from its bits: set_speed() keeps speeds finite
// and 0 positive, and no FPU compare runs on them
static inline bool backwards(const AnimSprite *p) {
    union { float f; uint32_t u; } b = {p->speed};
    return b.u >> 31;
}

static void start(AnimSprite *p, int clip) {
    const AnimSheet *s = sheet_of(p);
    const AnimClip *c = &s->clips[clip];
    bool back = backwards(p);
    int pos = back ? c->count - 1 : 0;
    const AnimEntry *e = &s->entries[c->first + pos];
    p->clip = (uint8_t)clip;
    p->pos = (uint8_t)pos;
    p->dir = back ? -1 : 1;
    p->remaining = entry_time(e);
    p->flags = (p->flags & ANIM_SPRITE_PAUSED) | ANIM_SPRITE_PENDING;
    set_frame(p, s, e->frame);
}

// The sheet was freed or reloaded under the player: its first clip again
static void check_place(AnimSprite *p) {
    const AnimSheet *s = sheet_of(p);
    if (p->clip >= s->clip_count || p->pos >= s->clips[p->clip].count) start(p, 0);
}

void anim_sprite_init(AnimSprite *p, const AnimSheet *sheet) {
    memset(p, 0, sizeof(*p));
    p->sheet = sheet ? sheet : &empty_sheet;
    p->speed = 1.0f;
    p->rate = TIME_ONE_F;
    start(p, 0);
}

bool anim_sprite_play(AnimSprite *p, int clip) {
    if (clip < 0 || clip >= sheet_of(p)->clip_count) return false;
    start(p, clip);
    return true;
}

bool anim_sprite_play_name(AnimSprite *p, const char *name) {
    return anim_sprite_play(p, anim_sheet_clip_index(p->sheet, name));
}

void anim_sprite_restart(AnimSprite *p) {
    check_place(p);
    start(p, p->clip);
}

void anim_sprite_pause(AnimSprite *p, bool paused) {
    if (paused) p->flags |= ANIM_SPRITE_PAUSED;
    else        p->flags &= (uint8_t)~ANIM_SPRITE_PAUSED;
}

#define SPEED_MAX_BITS  0x49800000u                 // ANIM_MAX_SPEED (2^20) as a float
#define FLOAT_INF_BITS  0x7F800000u
#define TIME_ONE_EXP    (32u << 23)                 // * 2^32, added to a normal float's exponent

_Static_assert(ANIM_MAX_SPEED == 1 << 20, "SPEED_MAX_BITS is 2^20");

// The speed is judged and scaled by its bits alone: with -ffinite-math-only
// `speed != speed` may be folded away, `<` is a signalling compare, and
// libdragon enables the Invalid and Overflow exceptions, so a NaN or an
// infinity must never reach an FPU instruction (nor a product that overflows
// in the next update)
void anim_sprite_set_speed(AnimSprite *p, float speed) {
    union { float f; uint32_t u; } in = {speed}, out, rate;
    uint32_t mag = in.u & 0x7FFFFFFFu;
    if (mag > FLOAT_INF_BITS || mag < 0x00800000u) mag = 0;     // NaN, denormal (and 0): frozen
    else if (mag > SPEED_MAX_BITS) mag = SPEED_MAX_BITS;        // infinity and beyond 2^20
    bool back = mag && (in.u >> 31);                            // -0 is 0
    out.u = mag | (back ? 0x80000000u : 0u);
    rate.u = mag ? mag + TIME_ONE_EXP : 0;                      // |speed| * 2^32, exactly
    if (back != backwards(p)) {
        // Turning round inside an entry: what was left of it is what was
        // played, and a once-clip at its end plays back from there
        check_place(p);
        const AnimSheet *s = sheet_of(p);
        uint64_t d = entry_time(&s->entries[s->clips[p->clip].first + p->pos]);
        p->remaining = p->remaining < d ? d - p->remaining : 0;
        p->dir = (int8_t)-p->dir;
        p->flags &= (uint8_t)~ANIM_SPRITE_FINISHED;
    }
    p->speed = out.f;
    p->rate = rate.f;
}

// Crosses the boundary out of the current entry and goes on through as many
// entries as `step` (the time left after that boundary) covers. Returns the
// events fired and ORs their ids into *mask.
static uint32_t cross(AnimSprite *p, const AnimSheet *s, uint64_t step, uint32_t *mask) {
    const AnimClip *c = &s->clips[p->clip];
    const AnimEntry *e = &s->entries[c->first];
    int n = c->count, pos = p->pos, dir = p->dir, mode = c->mode;
    if (mode == ANIM_PINGPONG && n < 2) mode = ANIM_LOOP;           // nowhere to turn
    // A pass (all entries, or there and back) brings the playhead back to the
    // boundary it started from, going the same way: once one pass is through,
    // whole passes are skipped by division, so a long step costs at most two
    // passes of work and still fires every event of every pass
    int period = mode == ANIM_PINGPONG ? 2 * n - 2 : n, entered = 0;
    uint64_t d = 0;
    uint32_t count = 0;
    for (;;) {
        int next = pos + dir;
        if (next < 0 || next >= n) {
            if (mode == ANIM_LOOP) {
                next = dir > 0 ? 0 : n - 1;
            } else if (mode == ANIM_PINGPONG) {
                dir = -dir;
                next = pos + dir;
            } else {                                    // once: the last frame stays
                p->flags |= ANIM_SPRITE_FINISHED;
                d = step = 0;
                break;
            }
        }
        pos = next;
        *mask |= e[pos].events;
        count += e[pos].event_count;
        d = entry_time(&e[pos]);
        if (step < d) break;
        step -= d;
        if (++entered == period && mode != ANIM_ONCE) {
            // Rare (a step of a whole pass or more): the pass from the clip
            uint32_t ticks;
            int events;
            anim_clip_pass(s, p->clip, &ticks, &events);
            uint64_t pass = (uint64_t)ticks << TIME_SHIFT;
            uint64_t k = step / pass;
            step -= k * pass;
            count += (uint32_t)k * (uint32_t)events;
        }
    }
    p->pos = (uint8_t)pos;
    p->dir = (int8_t)dir;
    p->remaining = d - step;
    if (e[pos].frame != p->frame) set_frame(p, s, e[pos].frame);
    return count;
}

// Everything but the common case (anim_sprite_update() in the header): a
// frame change, a clip just started, a paused, finished or frozen player, a
// step out of the fast path's range
int anim_sprite_advance(AnimSprite *p, float x) {
    check_place(p);
    const AnimSheet *s = sheet_of(p);
    uint32_t mask = 0, count = 0;
    if (p->flags & ANIM_SPRITE_PENDING) {
        const AnimEntry *e = &s->entries[s->clips[p->clip].first + p->pos];
        p->flags &= (uint8_t)~ANIM_SPRITE_PENDING;
        mask = e->events;
        count = e->event_count;
    }
    union { float f; uint32_t u; } b = {x};
    uint64_t step = 0;
    if (b.u - 1u < ANIM_STEP_MAX_BITS - 1u) step = anim_time_units(b.u);
    else if (b.u >= ANIM_STEP_MAX_BITS && b.u <= 0x7F800000u) step = STEP_MAX;    // up to +infinity; NaN: none
    if (!(p->flags & (ANIM_SPRITE_PAUSED | ANIM_SPRITE_FINISHED)) && step) {
        if (step < p->remaining) p->remaining -= step;
        else count += cross(p, s, step - p->remaining, &mask);
    }
    p->fired = (uint16_t)mask;
    p->fired_count = (uint8_t)(count < 255 ? count : 255);
    return (int)count;
}

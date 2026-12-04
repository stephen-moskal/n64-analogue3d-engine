#ifndef ANIM_SPRITE_H
#define ANIM_SPRITE_H

/*
 * Animated sprites: sheets and the player (ROADMAP_v2 Phase 3 S7a,
 * docs/SPRITE_ANIM.md). Drawing them is S7b's: the billboard and particle
 * renderers read a player's frame rectangle and upload that part of the
 * sheet's sprite.
 *
 * A sheet is a grid of equal frames in one sprite (assets/<image>.png, CI4
 * through its .mksprite sidecar) plus clips, described in
 * assets/anim/<name>.json and compiled by tools/anim_build.py into
 * rom:/anim/<name>.anim (ANM1). A clip is a list of the sheet's frames, a
 * duration per frame, a loop mode (once, loop, ping-pong) and events at some
 * of its frames ("footstep", "spawn"). anim_sheet_load() reads a file into
 * one allocation of its size and checks every field; a refused file leaves an
 * empty sheet, which plays frame 0 with no events.
 *
 * An AnimSprite plays one clip of one sheet. Its time is fixed point: a float
 * dt (times the speed) converts exactly into 2^-32 s units whenever
 * dt * |speed| is 2 ms or more, so two steps of dt/2 land exactly where one
 * step of dt does, and 60 FPS, 30 FPS and uneven 1-and-2-vblank steps show
 * the same frame and fire the same events at the same moment, bit for bit. No
 * libm, no allocation, no rendering: the host tests run it
 * (tests/host/test_anim.c).
 *
 * Events fire when the playhead enters their frame, in either direction:
 * once per pass of a loop (also when one update skips frames or wraps), once
 * per leg of a ping-pong for an inner frame, once per cycle for its end
 * frames. play() enters the clip's first frame; the next update reports it.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Limits. tools/anim_build.py reads them from this header (the
// "#define NAME number" lines), so the tool and the loader cannot drift.
#define ANIM_MAX_FRAMES       64      // frames in one sheet
#define ANIM_MAX_CLIPS        16      // clips in one sheet
#define ANIM_MAX_CLIP_FRAMES  64      // frame entries in one clip
#define ANIM_MAX_EVENTS       8       // events in one clip
#define ANIM_MAX_EVENT_IDS    16      // event names in one sheet: AnimSprite.fired has a bit per id
#define ANIM_NAME_MAX         32      // bytes of a clip, event or sheet name with its NUL
#define ANIM_MAX_SHEET_SIDE   1024    // sheet width and height in texels (RDP tile coordinates)

// Frame durations in a sheet are whole ticks of 2^-16 s, at most this long
#define ANIM_TICKS_PER_SECOND 65536
#define ANIM_MAX_DURATION_S   60      // seconds one frame may be shown
// Speeds are clamped to +- this (2^20): an update's step stays finite
#define ANIM_MAX_SPEED        1048576

typedef enum {
    ANIM_ONCE,          // to the last frame, which stays; then finished
    ANIM_LOOP,          // from the last frame back to the first
    ANIM_PINGPONG,      // forward, then backward over the inner frames, and again
} AnimMode;

// The sheet's texel format: libdragon's tex_format_t values (the RDP's format
// code, format << 2 | size), so S7b can pass it on as it is
#define ANIM_FMT_RGBA16   2
#define ANIM_FMT_RGBA32   3
#define ANIM_FMT_CI4      8
#define ANIM_FMT_CI8      9
#define ANIM_FMT_IA4      12
#define ANIM_FMT_IA8      13
#define ANIM_FMT_IA16     14
#define ANIM_FMT_I4       16
#define ANIM_FMT_I8       17

// A clip and a frame entry, as stored in the file and read in place
typedef struct {
    uint16_t name;          // string offset
    uint16_t first;         // its first entry in AnimSheet.entries
    uint8_t  count;         // entries: 1 .. ANIM_MAX_CLIP_FRAMES
    uint8_t  mode;          // AnimMode
    uint16_t reserved;
} AnimClip;

typedef struct {
    uint32_t duration;      // ticks of 2^-16 s, at least 1
    uint16_t events;        // the event ids that fire when it is entered (bit = id)
    uint8_t  frame;         // the sheet frame shown
    uint8_t  event_count;   // bits set in `events`
} AnimEntry;

// A loaded sheet. The struct is the owner's (a static, a field); what it
// points to is the loaded file, freed by anim_sheet_free(). Players keep a
// pointer to the struct, so it must outlive them.
typedef struct {
    const AnimClip  *clips;         // clip_count clips
    const AnimEntry *entries;       // entry_count entries, clip after clip
    const uint16_t  *event_names;   // event_count string offsets, by event id
    const char      *strings;       // NUL-terminated; offset 0 is the sheet's name
    void            *data;          // the file: one allocation (NULL when empty)
    uint32_t         bytes;         // its size
    uint16_t         frame_w, frame_h;  // a frame in texels (0 when empty)
    uint16_t         columns, rows;     // the frame grid; frame f is at column f % columns, row f / columns
    uint32_t         column_recip;  // 2^24 / columns + 1: the row of a frame by multiplication
    uint16_t         entry_count;
    uint16_t         sprite_path;   // string offset: "rom:/<image>.sprite"
    uint8_t          frame_count;
    uint8_t          format;        // ANIM_FMT_*
    uint8_t          clip_count;
    uint8_t          event_count;
} AnimSheet;

typedef enum {
    ANIM_LOAD_OK,
    ANIM_LOAD_IO,           // the file could not be opened or read
    ANIM_LOAD_FORMAT,       // not an ANM1 file, truncated, or inconsistent
    ANIM_LOAD_VERSION,      // an ANM1 version this loader does not know
    ANIM_LOAD_CRC,          // checksum mismatch
    ANIM_LOAD_LIMIT,        // over a limit above, or a frame that does not fit TMEM
    ANIM_LOAD_NOMEM,        // no memory for the file
} AnimLoadStatus;

// Checks an ANM1 file in memory and copies it into one allocation of its
// size. `out` needs no initialisation, and what it held is not freed. On any
// status but ANIM_LOAD_OK it is left empty: nothing held, one clip of one
// entry that shows frame 0 for ever, no events.
AnimLoadStatus anim_sheet_parse(AnimSheet *out, const void *data, size_t size);
// The same from a file, e.g. "rom:/anim/flipbook.anim", read into the
// allocation the sheet keeps
AnimLoadStatus anim_sheet_load(AnimSheet *out, const char *path);
// Frees the file and leaves the sheet empty (its players show frame 0)
void anim_sheet_free(AnimSheet *sheet);
// Makes a sheet empty without freeing anything
void anim_sheet_set_empty(AnimSheet *sheet);
const char *anim_load_status_name(AnimLoadStatus status);

// Lookups (not for per-frame loops: they compare strings). -1 / "" when absent.
int         anim_sheet_clip_index(const AnimSheet *sheet, const char *name);
int         anim_sheet_event_id(const AnimSheet *sheet, const char *name);
const char *anim_sheet_clip_name(const AnimSheet *sheet, int clip);
const char *anim_sheet_event_name(const AnimSheet *sheet, int id);
// "" for a sheet never loaded (all zeros)
static inline const char *anim_sheet_name(const AnimSheet *sheet) {
    return sheet->strings ? sheet->strings : "";
}
static inline const char *anim_sheet_sprite_path(const AnimSheet *sheet) {
    return sheet->strings ? sheet->strings + sheet->sprite_path : "";
}

// One pass of a clip: all its entries (once, loop) or there and back
// (ping-pong: 2n - 2 entries). Its duration in ticks of 2^-16 s and the
// events fired in it; false for a clip that does not exist.
bool anim_clip_pass(const AnimSheet *sheet, int clip, uint32_t *ticks, int *events);

// The texels of a frame in the sheet: [s0, s1) x [t0, t1), what S7b passes to
// rdpq_tex_upload_sub()
typedef struct {
    uint16_t s0, t0, s1, t1;
} AnimRect;

AnimRect anim_sheet_frame_rect(const AnimSheet *sheet, int frame);

// A frame's texture coordinates on a quad drawn with bilinear filtering
// (Phase 3 S7b): its texels inset by ANIM_UV_INSET on every side. The filter
// blends every sample with its neighbouring texels, so a quad that spans a
// frame's [s0, s1) edge to edge takes part of its last column and row from
// the next frame when the sheet is bound whole (the tile clamps only at the
// sheet's edges). Inset by half a texel, the edges sample the frame's own
// outer texels whether the sheet is bound whole or a frame at a time (where
// the tile is clamped to the frame). The billboards use this; the particle
// renderer applies the same inset, computed once per slice.
#define ANIM_UV_INSET 0.5f
typedef struct {
    float s0, t0, s1, t1;
} AnimUV;

static inline AnimUV anim_rect_uv(AnimRect r) {
    return (AnimUV){r.s0 + ANIM_UV_INSET, r.t0 + ANIM_UV_INSET, r.s1 - ANIM_UV_INSET, r.t1 - ANIM_UV_INSET};
}

// A frame's column and row in the grid: the player's multiply by
// column_recip instead of a division (exact for every frame below 256)
static inline void anim_sheet_frame_cell(const AnimSheet *sheet, int frame, int *col, int *row) {
    uint32_t r = ((uint32_t)frame * sheet->column_recip) >> 24;
    *row = (int)r;
    *col = frame - (int)(r * sheet->columns);
}

// Whether an image is the one a sheet was cut from (Phase 3 S7b): the
// sheet's texel format (ANIM_FMT_*: libdragon's tex_format_t) and the grid's
// size, columns x frame_w by rows x frame_h texels. The .anim names its
// sprite but does not hold it; anim_texture_load() checks the sprite it
// loads with this.
typedef enum {
    ANIM_IMAGE_OK,
    ANIM_IMAGE_NO_SHEET,    // the sheet is empty (never loaded, refused or freed)
    ANIM_IMAGE_FORMAT,      // the image's texel format is not the sheet's
    ANIM_IMAGE_SIZE,        // the image is not the grid's size
} AnimImageCheck;

AnimImageCheck anim_sheet_check_image(const AnimSheet *sheet, int format, int width, int height);

// --- Frames without a player (Phase 3 S7b) ---
// The frame a clip shows a given time after it started at speed 1, with
// nothing stored: for things that keep no AnimSprite, such as particles (a
// frame from each one's age). Once holds its last entry, loop wraps,
// ping-pong goes there and back over the inner entries, as the player does;
// no events. anim_clip_time_init() walks the clip once (its pass); each
// lookup is then a modulo and a walk to the entry (an early exit: a few
// instructions per entry passed).
typedef struct {
    const AnimEntry *entries;   // the clip's entries
    uint32_t pass;              // one pass in ticks of 2^-16 s (anim_clip_pass())
    uint8_t  count;             // entries
    uint8_t  mode;              // AnimMode
} AnimClipTime;

// false for a clip that does not exist, or a sheet never loaded (all zeros):
// the timeline then shows frame 0 for ever, as an empty sheet's clip 0 does
bool anim_clip_time_init(AnimClipTime *ct, const AnimSheet *sheet, int clip);
// The sheet frame shown `ticks` (2^-16 s, ANIM_TICKS_PER_SECOND) after the start
int  anim_clip_time_frame(const AnimClipTime *ct, uint32_t ticks);
// The two in one, for an occasional lookup
int  anim_clip_frame_at(const AnimSheet *sheet, int clip, uint32_t ticks);

// --- The player ---

#define ANIM_SPRITE_PAUSED    0x01
#define ANIM_SPRITE_FINISHED  0x02
#define ANIM_SPRITE_PENDING   0x04      // play() entered a frame the next update reports

// 32 bytes on the N64, owned by its user. The first 16 bytes are all an
// update reads and writes while the frame does not change: one D-cache line,
// as long as the player is 16-byte aligned. The type asks for it, which holds
// for statics, struct fields and the stack; a heap array of players must come
// from memalign(16, ...) (newlib's malloc aligns to 8).
typedef struct __attribute__((aligned(16))) {
    uint64_t remaining;         // clip time left in the current entry, 2^-32 s, in the playing direction
    float    rate;              // |speed| * 2^32
    union {
        struct {
            uint16_t fired;         // the event ids the last update fired (bit = id)
            uint8_t  fired_count;   // how many events it fired (an id crossed twice counts twice; at most 255)
            uint8_t  flags;         // ANIM_SPRITE_*
        };
        uint32_t state;             // the three as one word: the update clears them with one store
    };
    const AnimSheet *sheet;     // as given (a sheet loaded later is picked up by play())
    float    speed;             // as set (clamped): 1 normal, 0 frozen, < 0 backwards
    uint8_t  clip;
    uint8_t  pos;               // the entry within the clip
    uint8_t  frame;             // its sheet frame
    int8_t   dir;               // +1 / -1: the way through the clip's entries now
    uint16_t s0, t0;            // the frame's texel origin in the sheet
} AnimSprite;

// Clip 0 of `sheet` from its start at speed 1, playing. A NULL sheet plays
// an empty one (frame 0, no events). So does a sheet not loaded yet (all
// zeros): the player keeps its pointer, and play() after the load plays the
// loaded clips.
void anim_sprite_init(AnimSprite *p, const AnimSheet *sheet);
// Starts a clip from its first frame (its last when the speed is negative);
// the next update reports that frame's events. A paused player stays paused.
// false (and nothing changes) for a clip that does not exist.
bool anim_sprite_play(AnimSprite *p, int clip);
bool anim_sprite_play_name(AnimSprite *p, const char *name);
void anim_sprite_restart(AnimSprite *p);
// Speed scale: 0 freezes, a negative speed plays backwards from where the
// playhead is (a finished once-clip plays back from its end). Judged by its
// bits, with no FPU operation on it (libdragon enables the Invalid and
// Overflow exceptions): NaN and denormal speeds are 0, infinities and
// anything beyond +-ANIM_MAX_SPEED are clamped to it.
void anim_sprite_set_speed(AnimSprite *p, float speed);
void anim_sprite_pause(AnimSprite *p, bool paused);

// The bits of 2^42 as a float: 2^42 units of 2^-32 s (1024 s) are the most
// one update advances
#define ANIM_STEP_MAX_BITS  0x54800000u

// The update's out-of-line part: frame changes and everything rare
int anim_sprite_advance(AnimSprite *p, float x);

// A float in (0, 2^42), given by its bits, truncated to an integer: what
// trunc.l.s gives, in integer instructions. With libdragon's -ffast-math the
// compiler may run an FPU conversion ahead of the range check that guards
// it, and the VR4300 traps on converting NaN, infinity or an overflow.
static inline uint64_t anim_time_units(uint32_t bits) {
    int shift = (int)(bits >> 23) - 150;                // exponent - 127 - 23
    uint64_t m = (bits & 0x7FFFFFu) | 0x800000u;
    if (shift >= 0) return m << shift;
    return shift > -24 ? m >> -shift : 0;
}

// Advances by dt seconds times the speed (dt <= 0: no time passes; one
// update advances at most 1024 s). dt must be finite, as the engine's is: a
// NaN dt passes no time on the host, but the console's FPU may trap on it.
// Sets `fired` / `fired_count` to what this update fired and returns the
// number of events.
//
// Inline: it runs for every player every frame, and while the frame does not
// change it is this much. The clip time dt * |speed| is converted to 2^-32 s
// (exact from 2 ms up); one unsigned compare of the float's bits takes
// 0 < x < 2^42 (positive floats order as their bits: zero, negative numbers,
// NaN and infinities fall outside); the event fields and the zero flags are
// one 32-bit store. A product too small to be normal is already 0: libdragon
// flushes denormal results, and the VR4300 would trap on converting one.
// A player that cannot change (paused, finished, frozen or dt <= 0) with
// nothing left to report returns at once too: a particle whose once-clip
// finished costs no more than this test for the rest of its life.
static inline int anim_sprite_update(AnimSprite *p, float dt) {
    union { float f; uint32_t u; } x = {dt * p->rate};
    if (p->flags == 0 && x.u - 1u < ANIM_STEP_MAX_BITS - 1u) {
        uint64_t step = anim_time_units(x.u);
        if (step < p->remaining) {
            p->remaining -= step;
            p->state = 0;                               // fired, fired_count and flags (already 0)
            return 0;
        }
    } else if (!(p->flags & ANIM_SPRITE_PENDING) && (p->flags || (int32_t)x.u <= 0)) {
        p->fired = 0;                                   // flags stay (FINISHED, PAUSED)
        p->fired_count = 0;
        return 0;
    }
    return anim_sprite_advance(p, x.f);
}

static inline int  anim_sprite_frame(const AnimSprite *p)    { return p->frame; }
static inline int  anim_sprite_clip(const AnimSprite *p)     { return p->clip; }
static inline bool anim_sprite_finished(const AnimSprite *p) { return (p->flags & ANIM_SPRITE_FINISHED) != 0; }
static inline bool anim_sprite_paused(const AnimSprite *p)   { return (p->flags & ANIM_SPRITE_PAUSED) != 0; }
static inline float anim_sprite_speed(const AnimSprite *p)   { return p->speed; }
static inline bool anim_sprite_fired(const AnimSprite *p, int id) {
    return id >= 0 && id < ANIM_MAX_EVENT_IDS && (p->fired >> id) & 1;
}
static inline AnimRect anim_sprite_rect(const AnimSprite *p) {
    return (AnimRect){p->s0, p->t0, (uint16_t)(p->s0 + p->sheet->frame_w), (uint16_t)(p->t0 + p->sheet->frame_h)};
}

#endif

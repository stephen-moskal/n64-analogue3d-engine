#include "test.h"
#include "render/anim_sprite.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Animated sprites (Phase 3 S7a): ANM1 sheets built by tools/anim_build.py
// (the Makefile builds them into build/anim/ before the tests run) from the
// placeholder sheet assets/anim/flipbook.json and the fixtures in data/, and
// the player that plays their clips. File offsets follow the ANM1 table in
// docs/SPRITE_ANIM.md.

#define ANIM_DIR "build/anim/"

// Clip time: 2^-32 s per unit, a file tick (2^-16 s) is 2^16 units
#define UNITS_PER_TICK  65536ull

// The whole file in a fresh buffer with one spare byte (for a trailing-byte test)
static uint8_t *read_file(const char *path, size_t *size) {
    *size = 0;
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    static uint8_t buf[65536];
    size_t n = fread(buf, 1, sizeof(buf), f);
    fclose(f);
    uint8_t *copy = malloc(n + 1);
    if (copy) { memcpy(copy, buf, n); copy[n] = 0; *size = n; }
    return copy;
}

static bool load(AnimSheet *s, const char *name) {
    char path[64];
    snprintf(path, sizeof(path), ANIM_DIR "%s.anim", name);
    AnimLoadStatus st = anim_sheet_load(s, path);
    if (st != ANIM_LOAD_OK) printf("  %s: %s\n", path, anim_load_status_name(st));
    return st == ANIM_LOAD_OK;
}

// What a refused file or a freed sheet leaves: nothing held, one clip of one
// entry showing frame 0, no events
static bool sheet_is_empty(const AnimSheet *s) {
    return s->data == NULL && s->bytes == 0 && s->clip_count == 1 && s->entry_count == 1 &&
           s->frame_count == 1 && s->event_count == 0 && s->frame_w == 0 && s->frame_h == 0 &&
           s->clips[0].count == 1 && s->entries[0].frame == 0 && s->entries[0].events == 0 &&
           s->strings[0] == '\0';
}

static bool same_rect(AnimRect a, AnimRect b) {
    return a.s0 == b.s0 && a.t0 == b.t0 && a.s1 == b.s1 && a.t1 == b.t1;
}

// --- Sheets ---

static void test_anim_sheet_flipbook(void) {
    AnimSheet s;
    memset(&s, 0xA5, sizeof(s));                        // needs no initialisation
    CHECK(load(&s, "flipbook"));
    size_t file_bytes;
    uint8_t *file = read_file(ANIM_DIR "flipbook.anim", &file_bytes);
    CHECK(file && s.data && s.bytes == file_bytes);     // one allocation of the file's size
    free(file);
    CHECK(s.frame_w == 32 && s.frame_h == 32 && s.columns == 4 && s.rows == 2 && s.frame_count == 8);
    CHECK(s.format == ANIM_FMT_CI4 && s.clip_count == 5 && s.event_count == 4 && s.entry_count == 30);
    CHECK(strcmp(anim_sheet_name(&s), "flipbook") == 0);
    CHECK(strcmp(anim_sheet_sprite_path(&s), "rom:/flipbook.sprite") == 0);

    static const char *const clips[] = {"count", "fill", "bounce", "countdown", "blink"};
    static const uint8_t modes[] = {ANIM_LOOP, ANIM_ONCE, ANIM_PINGPONG, ANIM_LOOP, ANIM_LOOP};
    for (int i = 0; i < 5; i++) {
        CHECK(anim_sheet_clip_index(&s, clips[i]) == i && strcmp(anim_sheet_clip_name(&s, i), clips[i]) == 0);
        CHECK(s.clips[i].mode == modes[i]);
    }
    static const char *const events[] = {"wrap", "half", "done", "turn"};
    for (int i = 0; i < 4; i++)
        CHECK(anim_sheet_event_id(&s, events[i]) == i && strcmp(anim_sheet_event_name(&s, i), events[i]) == 0);
    CHECK(anim_sheet_clip_index(&s, "walk") == -1 && anim_sheet_clip_index(&s, NULL) == -1);
    CHECK(anim_sheet_event_id(&s, "jump") == -1 && strcmp(anim_sheet_event_name(&s, 4), "") == 0);
    CHECK(strcmp(anim_sheet_clip_name(&s, -1), "") == 0 && strcmp(anim_sheet_clip_name(&s, 5), "") == 0);

    // count: 8 fps = 8192 ticks a frame, wrap at 0, half at 4
    const AnimEntry *e = &s.entries[s.clips[0].first];
    bool count_ok = s.clips[0].first == 0 && s.clips[0].count == 8;
    for (int i = 0; i < 8; i++) {
        count_ok &= e[i].duration == 8192 && e[i].frame == i &&
                    e[i].events == (i == 0 ? 1 : i == 4 ? 2 : 0) && e[i].event_count == (i == 0 || i == 4);
    }
    CHECK(count_ok);
    // fill: 100 ms = 6553.6 ticks, stored to the nearest; countdown runs backwards
    CHECK(s.entries[s.clips[1].first].duration == 6554);
    CHECK(s.entries[s.clips[3].first].frame == 7 && s.entries[s.clips[3].first + 7].frame == 0);

    // One pass of each clip: its length and its events
    static const uint32_t pass_ticks[] = {65536, 8 * 6554, 65536, 32768, 65536};
    static const int pass_events[] = {2, 1, 4, 1, 0};
    for (int i = 0; i < 5; i++) {
        uint32_t t = 0;
        int n = -1;
        CHECK(anim_clip_pass(&s, i, &t, &n) && t == pass_ticks[i] && n == pass_events[i]);
    }
    CHECK(!anim_clip_pass(&s, 5, NULL, NULL));

    // Frame rectangles: row by row from the top left
    CHECK(same_rect(anim_sheet_frame_rect(&s, 0), (AnimRect){0, 0, 32, 32}));
    CHECK(same_rect(anim_sheet_frame_rect(&s, 3), (AnimRect){96, 0, 128, 32}));
    CHECK(same_rect(anim_sheet_frame_rect(&s, 5), (AnimRect){32, 32, 64, 64}));
    CHECK(same_rect(anim_sheet_frame_rect(&s, 8), (AnimRect){0, 0, 32, 32}));     // no such frame: frame 0

    anim_sheet_free(&s);
    CHECK(sheet_is_empty(&s));
    anim_sheet_free(&s);                                // again: nothing to free
    CHECK(sheet_is_empty(&s));
}

// 32 frames of 16x16 over the same image, 16 event ids (bit 15 too), a clip
// of ANIM_MAX_CLIP_FRAMES entries; 64x64 frames (CI4 at TMEM's 2 KB)
static void test_anim_sheet_limits_content(void) {
    AnimSheet s;
    CHECK(load(&s, "test_anim_grid"));
    CHECK(s.frame_w == 16 && s.frame_h == 16 && s.columns == 8 && s.rows == 4 && s.frame_count == 32);
    CHECK(s.event_count == 16 && anim_sheet_event_id(&s, "e15") == 15);
    CHECK(same_rect(anim_sheet_frame_rect(&s, 31), (AnimRect){112, 48, 128, 64}));
    CHECK(same_rect(anim_sheet_frame_rect(&s, 9), (AnimRect){16, 16, 32, 32}));
    int there = anim_sheet_clip_index(&s, "there_and_back");
    CHECK(there >= 0 && s.clips[there].count == ANIM_MAX_CLIP_FRAMES);
    const AnimEntry *all = &s.entries[s.clips[0].first];
    CHECK(all[31].events == 0x8000 && all[31].event_count == 1 && all[31].frame == 31);
    int mixed = anim_sheet_clip_index(&s, "mixed");
    uint32_t t;
    int n;
    CHECK(anim_clip_pass(&s, mixed, &t, &n) && t == 65536 && n == ANIM_MAX_EVENTS);
    anim_sheet_free(&s);

    CHECK(load(&s, "test_anim_big"));
    CHECK(s.frame_w == 64 && s.frame_h == 64 && s.columns == 2 && s.rows == 1 && s.frame_count == 2);
    CHECK(s.event_count == 1 && s.format == ANIM_FMT_CI4);
    CHECK(same_rect(anim_sheet_frame_rect(&s, 1), (AnimRect){64, 0, 128, 64}));
    anim_sheet_free(&s);
}

// The player finds a frame's row by multiplying with the sheet's
// column_recip (2^24 / columns + 1) instead of dividing: exact for every
// frame a sheet can have in every grid it can have. Then every frame of the
// 32-frame grid, as the player reports it, against the sheet's division.
static void test_anim_frame_grid(void) {
    bool exact = true;
    for (uint32_t c = 1; c <= ANIM_MAX_SHEET_SIDE; c++) {
        uint32_t recip = (1u << 24) / c + 1;
        for (uint32_t f = 0; f < 256; f++) exact &= ((f * recip) >> 24) == f / c;
    }
    CHECK(exact);

    // The update converts clip time from a float's bits, as trunc.l.s would:
    // every float from the smallest above 0 to the largest below 2^42
    bool same_units = true;
    for (uint32_t bits = 1; bits < ANIM_STEP_MAX_BITS; bits += 0x1003) {
        union { uint32_t u; float f; } x = {bits};
        same_units &= anim_time_units(bits) == (uint64_t)(int64_t)x.f;
    }
    union { uint32_t u; float f; } top = {ANIM_STEP_MAX_BITS - 1};
    CHECK(same_units && anim_time_units(top.u) == (uint64_t)(int64_t)top.f);
    CHECK(anim_time_units(0x4B800000u) == 1u << 24 && anim_time_units(0x3F7FFFFFu) == 0);   // 2^24; 0.99999994

    AnimSheet s;
    CHECK(load(&s, "test_anim_grid"));
    CHECK(s.column_recip == (1u << 24) / 8 + 1);
    AnimSprite p;
    anim_sprite_init(&p, &s);
    anim_sprite_play_name(&p, "all");                   // frames 0..31 at 32 fps
    bool same = true;
    for (int i = 0; i < 64; i++) {
        same &= anim_sprite_frame(&p) == i % 32 && same_rect(anim_sprite_rect(&p), anim_sheet_frame_rect(&s, i % 32));
        anim_sprite_update(&p, 1.0f / 32.0f);
    }
    CHECK(same);
    // A frame's cell, as the player finds it
    bool cells = true;
    for (int f = 0; f < 32; f++) {
        int col, row;
        anim_sheet_frame_cell(&s, f, &col, &row);
        cells &= col == f % 8 && row == f / 8;
    }
    CHECK(cells);
    anim_sheet_free(&s);
}

// --- Sheets and their images (Phase 3 S7b) ---

static void test_anim_check_image(void) {
    AnimSheet s;
    CHECK(load(&s, "flipbook"));                        // 8 frames of 32x32 in a 4 x 2 grid, CI4
    CHECK(anim_sheet_check_image(&s, ANIM_FMT_CI4, 128, 64) == ANIM_IMAGE_OK);
    CHECK(anim_sheet_check_image(&s, ANIM_FMT_RGBA16, 128, 64) == ANIM_IMAGE_FORMAT);
    CHECK(anim_sheet_check_image(&s, ANIM_FMT_CI8, 128, 64) == ANIM_IMAGE_FORMAT);
    CHECK(anim_sheet_check_image(&s, ANIM_FMT_CI4, 128, 32) == ANIM_IMAGE_SIZE);
    CHECK(anim_sheet_check_image(&s, ANIM_FMT_CI4, 64, 128) == ANIM_IMAGE_SIZE);
    anim_sheet_free(&s);
    CHECK(anim_sheet_check_image(&s, ANIM_FMT_CI4, 128, 64) == ANIM_IMAGE_NO_SHEET);   // freed: empty
    AnimSheet zero;
    memset(&zero, 0, sizeof(zero));                     // never loaded
    CHECK(anim_sheet_check_image(&zero, ANIM_FMT_CI4, 128, 64) == ANIM_IMAGE_NO_SHEET);
    CHECK(anim_sheet_check_image(NULL, ANIM_FMT_CI4, 128, 64) == ANIM_IMAGE_NO_SHEET);
}

// A frame's texture coordinates (Phase 3 S7b): half a texel inside the frame
// on every side, in the billboards' form (anim_rect_uv) and the particles'
// (cell x frame size + ANIM_UV_INSET, then + the span the renderer computes
// once per slice): the same floats. The first and last frame of a row and of
// a column, for 32- and 16-texel frames
static bool uv_frame_ok(const AnimSheet *s, int col, int row) {
    int frame = row * s->columns + col;
    AnimUV uv = anim_rect_uv(anim_sheet_frame_rect(s, frame));
    const float fw = s->frame_w, fh = s->frame_h;
    const float span_w = fw - 2.0f * ANIM_UV_INSET, span_h = fh - 2.0f * ANIM_UV_INSET;   // particle_sheet.c
    const float ps0 = (float)col * fw + ANIM_UV_INSET, ps1 = ps0 + span_w;                 // particle_draw.c
    const float pt0 = (float)row * fh + ANIM_UV_INSET, pt1 = pt0 + span_h;
    bool ok = uv.s0 == col * fw + 0.5f && uv.s1 == (col + 1) * fw - 0.5f &&
              uv.t0 == row * fh + 0.5f && uv.t1 == (row + 1) * fh - 0.5f;
    ok &= uv.s0 == ps0 && uv.s1 == ps1 && uv.t0 == pt0 && uv.t1 == pt1;
    ok &= uv.s0 > col * fw && uv.s1 < (col + 1) * fw && uv.t0 > row * fh && uv.t1 < (row + 1) * fh;
    if (!ok) printf("  uv of frame %d (%d, %d): %g,%g-%g,%g\n", frame, col, row, uv.s0, uv.t0, uv.s1, uv.t1);
    return ok;
}

static void test_anim_frame_uv(void) {
    static const char *const sheets[] = {"flipbook", "test_anim_grid"};    // 4 x 2 of 32x32, 8 x 4 of 16x16
    for (unsigned k = 0; k < 2; k++) {
        AnimSheet s;
        CHECK(load(&s, sheets[k]));
        const int c = s.columns - 1, r = s.rows - 1;
        CHECK(uv_frame_ok(&s, 0, 0) && uv_frame_ok(&s, c, 0));           // a row's first and last
        CHECK(uv_frame_ok(&s, 0, r) && uv_frame_ok(&s, c, r));           // a column's last, the other corner
        int col, row;
        anim_sheet_frame_cell(&s, s.frame_count - 1, &col, &row);       // the cell the particles store
        CHECK(col == c && row == r && uv_frame_ok(&s, col, row));
        anim_sheet_free(&s);
    }
}

// --- Frames without a player (Phase 3 S7b) ---

// Every clip of the placeholder against a player stepped 1/64 s at a time
// (exact: 1024 ticks a step) for six seconds: the same frame at every step,
// forwards, in once, loop and ping-pong clips, with uneven durations (bounce,
// blink) and 100 ms ones (fill: 6554 ticks, not a binary fraction)
static void test_anim_frame_at(void) {
    AnimSheet s;
    CHECK(load(&s, "flipbook"));
    bool same = true;
    for (int clip = 0; clip < s.clip_count; clip++) {
        AnimClipTime ct;
        CHECK(anim_clip_time_init(&ct, &s, clip));
        AnimSprite p;
        anim_sprite_init(&p, &s);
        anim_sprite_play(&p, clip);
        for (int step = 0; step <= 6 * 64; step++) {
            int want = anim_sprite_frame(&p);
            same &= anim_clip_time_frame(&ct, (uint32_t)step * 1024u) == want &&
                    anim_clip_frame_at(&s, clip, (uint32_t)step * 1024u) == want;
            anim_sprite_update(&p, 1.0f / 64.0f);
        }
    }
    CHECK(same);

    // By the numbers. count: 8 fps (8192 ticks a frame), a loop
    AnimClipTime ct;
    anim_clip_time_init(&ct, &s, 0);
    CHECK(ct.pass == 65536 && ct.count == 8 && ct.mode == ANIM_LOOP);
    CHECK(anim_clip_time_frame(&ct, 0) == 0 && anim_clip_time_frame(&ct, 8191) == 0);
    CHECK(anim_clip_time_frame(&ct, 8192) == 1 && anim_clip_time_frame(&ct, 65535) == 7);
    CHECK(anim_clip_time_frame(&ct, 65536) == 0 && anim_clip_time_frame(&ct, 10 * 65536 + 3 * 8192) == 3);
    // fill: once, 8 x 6554 ticks; the last frame stays
    anim_clip_time_init(&ct, &s, 1);
    CHECK(anim_clip_time_frame(&ct, 7 * 6554 - 1) == 6 && anim_clip_time_frame(&ct, 7 * 6554) == 7);
    CHECK(anim_clip_time_frame(&ct, 8 * 6554) == 7 && anim_clip_time_frame(&ct, 0xFFFFFFFFu) == 7);
    // bounce: ping-pong over 0-3, 250/125/125/250 ms: 0 1 2 3 2 1, a pass of one second
    anim_clip_time_init(&ct, &s, 2);
    CHECK(ct.pass == 65536);
    static const struct { uint32_t ms; int frame; } bounce[] = {
        {0, 0}, {249, 0}, {250, 1}, {375, 2}, {500, 3}, {749, 3}, {750, 2}, {875, 1}, {999, 1}, {1000, 0}, {1250, 1},
    };
    bool pp = true;
    for (unsigned i = 0; i < sizeof(bounce) / sizeof(bounce[0]); i++)
        pp &= anim_clip_time_frame(&ct, bounce[i].ms * 65536u / 1000u) == bounce[i].frame;
    CHECK(pp);
    // countdown: backwards through the sheet, 7 first
    CHECK(anim_clip_frame_at(&s, 3, 0) == 7 && anim_clip_frame_at(&s, 3, 4096) == 6);

    // A clip that does not exist, a sheet never loaded: frame 0 for ever
    CHECK(!anim_clip_time_init(&ct, &s, 5) && anim_clip_time_frame(&ct, 123456) == 0);
    CHECK(!anim_clip_time_init(&ct, &s, -1) && anim_clip_frame_at(&s, 9, 1) == 0);
    AnimSheet zero;
    memset(&zero, 0, sizeof(zero));
    CHECK(!anim_clip_time_init(&ct, &zero, 0) && anim_clip_time_frame(&ct, 0xFFFFFFFFu) == 0);
    anim_sheet_free(&s);                                // empty: its clip 0 shows frame 0
    CHECK(anim_clip_time_init(&ct, &s, 0) && anim_clip_time_frame(&ct, 1000000) == 0);
}

// --- The player ---

// Exact steps: binary fractions of a second
#define S8   (1.0f / 8.0f)
#define S16  (1.0f / 16.0f)

static void test_anim_player_basics(void) {
    AnimSheet s;
    CHECK(load(&s, "flipbook"));
    AnimSprite p;
    anim_sprite_init(&p, &s);
    CHECK(sizeof(AnimSprite) == (sizeof(void *) == 4 ? 32u : 48u) && _Alignof(AnimSprite) == 16);
    CHECK(p.sheet == &s && anim_sprite_clip(&p) == 0 && anim_sprite_frame(&p) == 0 && anim_sprite_speed(&p) == 1.0f);
    CHECK(!anim_sprite_finished(&p) && !anim_sprite_paused(&p));
    CHECK(same_rect(anim_sprite_rect(&p), (AnimRect){0, 0, 32, 32}));

    // init entered frame 0 (wrap): the first update reports it, once
    CHECK(anim_sprite_update(&p, 0.0f) == 1 && anim_sprite_fired(&p, 0) && p.fired == 1 && p.fired_count == 1);
    CHECK(anim_sprite_update(&p, 0.0f) == 0 && p.fired == 0 && p.fired_count == 0);

    // A frame lasts 1/8 s; it ends exactly at its time
    CHECK(anim_sprite_update(&p, S16) == 0 && anim_sprite_frame(&p) == 0);
    CHECK(anim_sprite_update(&p, S16) == 0 && anim_sprite_frame(&p) == 1);
    CHECK(p.remaining == 8192 * UNITS_PER_TICK);
    CHECK(same_rect(anim_sprite_rect(&p), (AnimRect){32, 0, 64, 32}));

    // Skipping frames 2..4 in one step still fires half (at 4), once
    CHECK(anim_sprite_update(&p, 0.5f) == 1 && anim_sprite_frame(&p) == 5 && anim_sprite_fired(&p, 1) &&
          !anim_sprite_fired(&p, 0));
    // Wrapping from 5 over 7 to 1 fires wrap (at 0), once
    CHECK(anim_sprite_update(&p, 0.5f) == 1 && anim_sprite_frame(&p) == 1 && p.fired == 1);
    // Three whole passes in one step: every event of every pass
    CHECK(anim_sprite_update(&p, 3.0f) == 6 && anim_sprite_frame(&p) == 1 && p.fired == 3 && p.fired_count == 6);
    CHECK(p.remaining == 8192 * UNITS_PER_TICK);
    // A long hitch is bounded work and still exact; past 1024 s it is cut there
    CHECK(anim_sprite_update(&p, 1000.0f) == 2000 && anim_sprite_frame(&p) == 1 && p.fired_count == 255);
    CHECK(anim_sprite_update(&p, 5000.0f) == 2048 && anim_sprite_frame(&p) == 1);
    CHECK(anim_sprite_update(&p, -1.0f) == 0 && anim_sprite_update(&p, NAN) == 0 && anim_sprite_frame(&p) == 1);
    CHECK(anim_sprite_update(&p, INFINITY) == 2048);

    // Speed 0 and pause: no time passes, nothing fires
    anim_sprite_set_speed(&p, 0.0f);
    CHECK(anim_sprite_update(&p, 10.0f) == 0 && anim_sprite_frame(&p) == 1);
    anim_sprite_set_speed(&p, 1.0f);
    anim_sprite_pause(&p, true);
    CHECK(anim_sprite_paused(&p) && anim_sprite_update(&p, 10.0f) == 0 && anim_sprite_frame(&p) == 1);
    CHECK(p.remaining == 8192 * UNITS_PER_TICK);
    // play() while paused: the start frame's events still come with the next update
    CHECK(anim_sprite_play(&p, 0) && anim_sprite_paused(&p));
    CHECK(anim_sprite_update(&p, 10.0f) == 1 && anim_sprite_frame(&p) == 0 && anim_sprite_update(&p, 1.0f) == 0);
    anim_sprite_pause(&p, false);
    CHECK(anim_sprite_update(&p, 0.5f) == 1 && anim_sprite_frame(&p) == 4);

    // NaN speed is 0; the speed is kept as set
    anim_sprite_set_speed(&p, NAN);
    CHECK(anim_sprite_speed(&p) == 0.0f && anim_sprite_update(&p, 1.0f) == 0);
    anim_sprite_set_speed(&p, 2.0f);
    CHECK(anim_sprite_update(&p, S16) == 0 && anim_sprite_frame(&p) == 5);
    CHECK(anim_sprite_speed(&p) == 2.0f && p.rate == 2.0f * 4294967296.0f);

    // Clip switching mid-frame: the new clip from its start, its start events once
    CHECK(anim_sprite_update(&p, 1.0f / 32.0f) == 0 && anim_sprite_frame(&p) == 5);
    anim_sprite_set_speed(&p, 1.0f);
    CHECK(anim_sprite_play_name(&p, "bounce") && anim_sprite_clip(&p) == 2 && anim_sprite_frame(&p) == 0);
    CHECK(p.remaining == 16384 * UNITS_PER_TICK && (p.flags & ANIM_SPRITE_PENDING));
    CHECK(anim_sprite_update(&p, S8) == 1 && anim_sprite_fired(&p, 3));
    // Unknown clips change nothing
    CHECK(!anim_sprite_play(&p, 5) && !anim_sprite_play(&p, -1) && !anim_sprite_play_name(&p, "walk"));
    CHECK(anim_sprite_clip(&p) == 2 && anim_sprite_frame(&p) == 0);
    // restart: from the start, its start events again
    CHECK(anim_sprite_update(&p, S8) == 1 && anim_sprite_frame(&p) == 1);
    anim_sprite_restart(&p);
    CHECK(anim_sprite_frame(&p) == 0 && anim_sprite_update(&p, 0.0f) == 1 && anim_sprite_fired(&p, 3));

    anim_sheet_free(&s);
    // The sheet freed under the player: it shows frame 0 of the empty sheet
    CHECK(anim_sprite_update(&p, 1.0f) == 0 && anim_sprite_frame(&p) == 0 && anim_sprite_clip(&p) == 0);
    CHECK(same_rect(anim_sprite_rect(&p), (AnimRect){0, 0, 0, 0}));
}

// A ping-pong pass: 0 1 2 3 2 1, its ends once, its inner frames twice
static void test_anim_player_pingpong(void) {
    AnimSheet s;
    CHECK(load(&s, "flipbook"));
    AnimSprite p;
    anim_sprite_init(&p, &s);
    CHECK(anim_sprite_play_name(&p, "bounce"));         // 250 125 125 250 ms; turn at 0 and 3, half at 1
    // After each 1/8 s: the frame, and the events that update fired
    static const int frames[] = {0, 1, 2, 3, 3, 2, 1, 0, 0, 1, 2, 3, 3, 2, 1, 0};
    static const int fired[]  = {1, 1, 0, 1, 0, 0, 1, 1, 0, 1, 0, 1, 0, 0, 1, 1};
    static const uint16_t mask[] = {8, 2, 0, 8, 0, 0, 2, 8, 0, 2, 0, 8, 0, 0, 2, 8};
    bool ok = true;
    for (int i = 0; i < 16; i++) {
        int n = anim_sprite_update(&p, S8);
        ok &= n == fired[i] && anim_sprite_frame(&p) == frames[i] && p.fired == mask[i];
        if (!(n == fired[i] && anim_sprite_frame(&p) == frames[i] && p.fired == mask[i]))
            printf("  bounce step %d: frame %d fired %d mask %d\n", i, anim_sprite_frame(&p), n, p.fired);
    }
    CHECK(ok);
    CHECK(p.dir == -1);                                 // t = 2 s: back at the start, to turn on leaving it

    // A step across the far turn: 3 (turn) then 2, 1 (half), one each
    anim_sprite_play_name(&p, "bounce");
    anim_sprite_update(&p, 0.375f);                     // t = 0.375 s: frame 2, going forward
    CHECK(anim_sprite_frame(&p) == 2 && p.dir == 1);
    CHECK(anim_sprite_update(&p, 0.5f) == 2 && anim_sprite_frame(&p) == 1 && p.dir == -1 && p.fired == (8 | 2));
    // Whole passes in one step: 4 events each, back to the same place and way
    CHECK(anim_sprite_update(&p, 5.0f) == 20 && anim_sprite_frame(&p) == 1 && p.dir == -1);

    // Backwards: from the last entry, turning at the first
    anim_sprite_set_speed(&p, -1.0f);
    anim_sprite_play_name(&p, "bounce");
    CHECK(anim_sprite_frame(&p) == 3 && p.dir == -1);
    CHECK(anim_sprite_update(&p, S8) == 1 && p.fired == 8);         // the start frame (turn), half of it
    CHECK(anim_sprite_update(&p, S8) == 0 && anim_sprite_frame(&p) == 2);
    CHECK(anim_sprite_update(&p, S8) == 1 && anim_sprite_frame(&p) == 1 && p.fired == 2);
    CHECK(anim_sprite_update(&p, S8) == 1 && anim_sprite_frame(&p) == 0 && p.fired == 8);
    CHECK(anim_sprite_update(&p, 0.25f) == 1 && anim_sprite_frame(&p) == 1 && p.dir == 1);

    // One- and two-entry ping-pongs have nowhere to turn: they loop
    AnimSheet g;
    CHECK(load(&g, "test_anim_grid"));
    AnimSprite q;
    anim_sprite_init(&q, &g);
    CHECK(anim_sprite_play_name(&q, "single_pong") && anim_sprite_update(&q, 0.0f) == 1);
    float tenth = 6554.0f / 65536.0f;                   // 100 ms as stored
    CHECK(anim_sprite_update(&q, 10.0f * tenth) == 10 && anim_sprite_frame(&q) == 6);
    CHECK(anim_sprite_play_name(&q, "pair_pong") && anim_sprite_update(&q, 0.0f) == 0);
    CHECK(anim_sprite_update(&q, S8) == 1 && anim_sprite_frame(&q) == 9 && anim_sprite_fired(&q, 4));
    CHECK(anim_sprite_update(&q, 0.375f) == 0 && anim_sprite_frame(&q) == 8);
    CHECK(anim_sprite_update(&q, 2.0f) == 4 && anim_sprite_frame(&q) == 8);
    anim_sheet_free(&g);
    anim_sheet_free(&s);
}

static void test_anim_player_once(void) {
    AnimSheet s;
    CHECK(load(&s, "flipbook"));
    AnimSprite p;
    anim_sprite_init(&p, &s);
    CHECK(anim_sprite_play_name(&p, "fill"));          // 8 x 6554 ticks, done at 7
    float frame = 6554.0f / 65536.0f;                   // exact in a float
    CHECK(anim_sprite_update(&p, 6.0f * frame) == 0 && anim_sprite_frame(&p) == 6);
    CHECK(anim_sprite_update(&p, frame) == 1 && anim_sprite_frame(&p) == 7 && anim_sprite_fired(&p, 2));
    CHECK(!anim_sprite_finished(&p));                   // the last frame is shown its full time
    CHECK(anim_sprite_update(&p, frame / 2.0f) == 0 && !anim_sprite_finished(&p));
    CHECK(anim_sprite_update(&p, frame / 2.0f) == 0 && anim_sprite_finished(&p) && anim_sprite_frame(&p) == 7);
    CHECK(anim_sprite_update(&p, 100.0f) == 0 && anim_sprite_frame(&p) == 7 && p.remaining == 0);

    // A finished once-clip played backwards comes back from its end, without
    // firing the last frame's event again
    anim_sprite_set_speed(&p, -1.0f);
    CHECK(!anim_sprite_finished(&p) && p.remaining == 6554 * UNITS_PER_TICK);
    CHECK(anim_sprite_update(&p, frame) == 0 && anim_sprite_frame(&p) == 6);
    CHECK(anim_sprite_update(&p, 100.0f) == 0 && anim_sprite_finished(&p) && anim_sprite_frame(&p) == 0);

    // One long step: through to the end, done once
    anim_sprite_set_speed(&p, 1.0f);
    CHECK(anim_sprite_play_name(&p, "fill"));
    CHECK(anim_sprite_update(&p, 60.0f) == 1 && anim_sprite_finished(&p) && anim_sprite_frame(&p) == 7);
    // play() starts it again
    CHECK(anim_sprite_play_name(&p, "fill") && !anim_sprite_finished(&p) && anim_sprite_frame(&p) == 0);

    // Turning round inside a frame: what was left of it is what was played
    CHECK(anim_sprite_play_name(&p, "count") && anim_sprite_update(&p, 3.0f / 16.0f) == 1);
    CHECK(anim_sprite_frame(&p) == 1 && p.remaining == 4096 * UNITS_PER_TICK);
    anim_sprite_set_speed(&p, -1.0f);
    CHECK(p.remaining == 4096 * UNITS_PER_TICK && p.dir == -1);
    CHECK(anim_sprite_update(&p, S16) == 1 && anim_sprite_frame(&p) == 0 && p.fired == 1);   // wrap, entering 0
    CHECK(anim_sprite_update(&p, S8) == 0 && anim_sprite_frame(&p) == 7);                     // wrapped backwards
    CHECK(anim_sprite_update(&p, 0.375f) == 1 && anim_sprite_frame(&p) == 4 && p.fired == 2);  // half

    // The 64-entry once-clip there and back over 32 frames, its event at the very end
    AnimSheet g;
    CHECK(load(&g, "test_anim_grid"));
    anim_sprite_init(&p, &g);
    anim_sprite_set_speed(&p, 4.0f);
    CHECK(anim_sprite_play_name(&p, "there_and_back") && anim_sprite_update(&p, 0.0f) == 0);
    CHECK(anim_sprite_update(&p, 0.125f) == 0 && anim_sprite_frame(&p) == 31);   // entry 32 at 4x 1/64 s
    CHECK(same_rect(anim_sprite_rect(&p), (AnimRect){112, 48, 128, 64}));
    // Entry 63 (frame 0) 31/256 s on: its event e1
    CHECK(anim_sprite_update(&p, 0.12109375f) == 1 && anim_sprite_frame(&p) == 0 && p.fired == 2);
    CHECK(!anim_sprite_finished(&p) && anim_sprite_update(&p, 1.0f / 256.0f) == 0 && anim_sprite_finished(&p));
    // All of it in one step: e1 once
    CHECK(anim_sprite_play_name(&p, "there_and_back") && anim_sprite_update(&p, 1.0f) == 1 && anim_sprite_fired(&p, 1));
    // Two events at one entry, ids 13 and 14
    CHECK(anim_sprite_play_name(&p, "upper") && anim_sprite_update(&p, 0.0f) == 2 && p.fired == 0x6000);
    anim_sheet_free(&g);
    anim_sheet_free(&s);
}

// An empty sheet (no file, or a NULL one) plays frame 0 with no events
static void test_anim_player_empty(void) {
    AnimSprite p;
    anim_sprite_init(&p, NULL);
    CHECK(anim_sprite_frame(&p) == 0 && same_rect(anim_sprite_rect(&p), (AnimRect){0, 0, 0, 0}));
    CHECK(anim_sprite_update(&p, 0.0f) == 0 && anim_sprite_update(&p, 1000.0f) == 0 && !anim_sprite_finished(&p));
    AnimSheet s;
    CHECK(anim_sheet_load(&s, ANIM_DIR "missing.anim") == ANIM_LOAD_IO && sheet_is_empty(&s));
    anim_sprite_init(&p, &s);
    CHECK(!anim_sprite_play_name(&p, "count") && anim_sprite_play(&p, 0));
    anim_sprite_set_speed(&p, -3.0f);
    CHECK(anim_sprite_update(&p, 5000.0f) == 0 && anim_sprite_frame(&p) == 0);
    // A struct of zeros (not loaded yet) plays as the empty sheet, and the
    // player keeps it: loaded afterwards, play() finds its clips
    AnimSheet later;
    memset(&later, 0, sizeof(later));
    anim_sprite_init(&p, &later);
    CHECK(p.sheet == &later && anim_sprite_update(&p, 1.0f) == 0 && anim_sprite_frame(&p) == 0);
    CHECK(!anim_sprite_play(&p, 1) && !anim_sprite_play_name(&p, "count"));
    CHECK(same_rect(anim_sprite_rect(&p), (AnimRect){0, 0, 0, 0}));
    anim_sprite_set_speed(&p, -1.0f);                   // turning round on it, too
    anim_sprite_set_speed(&p, 1.0f);
    CHECK(load(&later, "flipbook"));
    CHECK(anim_sprite_play_name(&p, "count") && p.sheet == &later && anim_sprite_update(&p, 0.5f) == 2);
    CHECK(anim_sprite_frame(&p) == 4 && same_rect(anim_sprite_rect(&p), (AnimRect){0, 32, 32, 64}));
    anim_sheet_free(&later);

    // Outside a player: a struct of zeros has a zero rectangle and no names
    AnimSheet zeros;
    memset(&zeros, 0, sizeof(zeros));
    CHECK(same_rect(anim_sheet_frame_rect(&zeros, 3), (AnimRect){0, 0, 0, 0}));
    CHECK(strcmp(anim_sheet_name(&zeros), "") == 0 && strcmp(anim_sheet_sprite_path(&zeros), "") == 0);
    CHECK(anim_sheet_clip_index(&zeros, "count") == -1 && anim_sheet_event_id(&zeros, "wrap") == -1);
    CHECK(!anim_clip_pass(&zeros, 0, NULL, NULL) && strcmp(anim_sheet_clip_name(&zeros, 0), "") == 0);
}

// Speeds are judged by their bits: NaN and denormals are 0, infinities and
// huge values are clamped to +-ANIM_MAX_SPEED, -0 is 0; the rate is exactly
// |speed| * 2^32. A player that cannot change returns at once with nothing
// fired, keeping its flags.
static void test_anim_player_speed_values(void) {
    AnimSheet s;
    CHECK(load(&s, "flipbook"));
    AnimSprite p;
    anim_sprite_init(&p, &s);
    static const struct { float in, speed; } cases[] = {
        {1.0f, 1.0f}, {-2.5f, -2.5f}, {NAN, 0.0f}, {-NAN, 0.0f}, {INFINITY, ANIM_MAX_SPEED},
        {-INFINITY, -ANIM_MAX_SPEED}, {1e30f, ANIM_MAX_SPEED}, {-1e30f, -ANIM_MAX_SPEED},
        {1e-40f, 0.0f}, {-0.0f, 0.0f}, {ANIM_MAX_SPEED, ANIM_MAX_SPEED}, {0.25f, 0.25f},
    };
    bool ok = true;
    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        anim_sprite_set_speed(&p, cases[i].in);
        float sp = anim_sprite_speed(&p), mag = sp < 0 ? -sp : sp;
        bool good = sp == cases[i].speed && !signbit(sp) == !(cases[i].speed < 0) &&
                    p.rate == mag * 4294967296.0f && p.dir == (sp < 0 ? -1 : 1);
        if (!good) printf("  speed %g: %g (rate %g, dir %d)\n", (double)cases[i].in, (double)sp, (double)p.rate, p.dir);
        ok &= good;
    }
    CHECK(ok);
    // The clamped speed runs, exactly: 2^20 for 1/1024 s is 1024 s, the most
    // one update advances (2048 passes of the count clip, 2 events each)
    anim_sprite_set_speed(&p, INFINITY);
    CHECK(anim_sprite_play(&p, 0) && anim_sprite_update(&p, 1.0f / 1024.0f) == 1 + 2048);

    // Cannot change: frozen, paused, finished (and dt <= 0) return 0 at once
    anim_sprite_set_speed(&p, 0.0f);
    CHECK(anim_sprite_play(&p, 0) && anim_sprite_update(&p, 1.0f) == 1);     // the start is still reported
    CHECK(anim_sprite_update(&p, 1.0f) == 0 && p.state == 0 && p.remaining == 8192 * UNITS_PER_TICK);
    anim_sprite_set_speed(&p, 1.0f);
    CHECK(anim_sprite_update(&p, -1.0f) == 0 && anim_sprite_update(&p, 0.0f) == 0 && p.state == 0);
    CHECK(anim_sprite_play_name(&p, "fill") && anim_sprite_update(&p, 10.0f) == 1 && anim_sprite_finished(&p));
    CHECK(anim_sprite_update(&p, 1.0f) == 0 && p.fired == 0 && p.fired_count == 0 &&
          p.flags == ANIM_SPRITE_FINISHED && anim_sprite_frame(&p) == 7);
    anim_sprite_pause(&p, true);
    CHECK(anim_sprite_update(&p, 1.0f) == 0 && p.flags == (ANIM_SPRITE_FINISHED | ANIM_SPRITE_PAUSED));
    anim_sprite_pause(&p, false);
    CHECK(anim_sprite_play_name(&p, "count"));
    anim_sprite_pause(&p, true);
    CHECK(anim_sprite_update(&p, 1.0f) == 1 && p.flags == ANIM_SPRITE_PAUSED);    // the start, while paused
    CHECK(anim_sprite_update(&p, 1.0f) == 0 && p.flags == ANIM_SPRITE_PAUSED && anim_sprite_frame(&p) == 0);
    anim_sheet_free(&s);
}

// --- Determinism ---

// Events a player fires in its first t units (2^-32 s) of clip time after
// play(), the start frame included: from the clip's definition, a sum over
// one pass of where each entry starts, independent of the player's code
static long expected_events(const AnimSheet *s, int clip, bool backwards, uint64_t t) {
    const AnimClip *c = &s->clips[clip];
    const AnimEntry *e = &s->entries[c->first];
    int n = c->count, seq[2 * ANIM_MAX_CLIP_FRAMES], len = 0;
    for (int i = 0; i < n; i++) seq[len++] = backwards ? n - 1 - i : i;
    if (c->mode == ANIM_PINGPONG && n > 2)
        for (int i = n - 2; i >= 1; i--) seq[len++] = backwards ? n - 1 - i : i;
    uint64_t pass = 0;
    for (int j = 0; j < len; j++) pass += e[seq[j]].duration * UNITS_PER_TICK;
    long count = 0;
    uint64_t start = 0;
    for (int j = 0; j < len; j++) {
        if (t >= start) count += (long)e[seq[j]].event_count * (c->mode == ANIM_ONCE ? 1 : (long)((t - start) / pass + 1));
        start += e[seq[j]].duration * UNITS_PER_TICK;
    }
    return count;
}

#define RUN_VBLANKS 7200            // two minutes at 60 Hz

typedef struct {
    bool     valid;
    uint64_t remaining;
    int      pos, frame, dir, flags;
    long     events;
    int      per_id[ANIM_MAX_EVENT_IDS];
} Sample;

static Sample run_ref[RUN_VBLANKS + 1], run_cmp[RUN_VBLANKS + 1];

// Plays a clip for RUN_VBLANKS vblanks of `unit` seconds, in steps of the
// pattern's vblank counts, and records the state after each step
static void run_pattern(Sample *out, const AnimSheet *s, int clip, float speed, float unit,
                        const int *steps, int nsteps) {
    memset(out, 0, sizeof(Sample) * (RUN_VBLANKS + 1));
    AnimSprite p;
    anim_sprite_init(&p, s);
    anim_sprite_set_speed(&p, speed);
    anim_sprite_play(&p, clip);
    long events = 0;
    int per_id[ANIM_MAX_EVENT_IDS] = {0};
    for (int v = 0, k = 0; v < RUN_VBLANKS; k++) {
        int n = steps[k % nsteps];
        if (v + n > RUN_VBLANKS) n = RUN_VBLANKS - v;
        events += anim_sprite_update(&p, (float)n * unit);
        for (int id = 0; id < ANIM_MAX_EVENT_IDS; id++) per_id[id] += anim_sprite_fired(&p, id);
        v += n;
        Sample *o = &out[v];
        o->valid = true;
        o->remaining = p.remaining;
        o->pos = p.pos;
        o->frame = p.frame;
        o->dir = p.dir;
        o->flags = p.flags;
        o->events = events;
        memcpy(o->per_id, per_id, sizeof(per_id));
    }
}

// Every vblank both runs stopped at: the same state, bit for bit
static int compare_runs(const char *what) {
    int common = 0, bad = 0;
    for (int v = 1; v <= RUN_VBLANKS; v++) {
        const Sample *a = &run_ref[v], *b = &run_cmp[v];
        if (!a->valid || !b->valid) continue;
        common++;
        if (a->remaining != b->remaining || a->pos != b->pos || a->frame != b->frame || a->dir != b->dir ||
            a->flags != b->flags || a->events != b->events || memcmp(a->per_id, b->per_id, sizeof(a->per_id))) {
            if (!bad) printf("  %s: differs at vblank %d (frame %d/%d, events %ld/%ld)\n", what, v,
                             a->frame, b->frame, a->events, b->events);
            bad++;
        }
    }
    return bad ? -bad : common;
}

static void test_anim_frame_rates(void) {
    AnimSheet s, g;
    CHECK(load(&s, "flipbook") && load(&g, "test_anim_grid"));
    static const int one[] = {1}, two[] = {2}, uneven[] = {1, 2, 2, 1, 1, 2, 1, 1, 2, 2, 2, 1};
    const float v60 = 1.0f / 60.0f, ntsc = 1.0f / 59.826f;     // the D39 step patterns (test_physics.c)
    static const struct { int sheet; const char *clip; float speed; } cases[] = {
        {0, "count", 1.0f}, {0, "count", 0.5f}, {0, "count", 1.5f}, {0, "count", -1.0f},
        {0, "bounce", 1.0f}, {0, "bounce", -0.75f}, {0, "fill", 1.0f}, {0, "fill", -1.0f},
        {0, "countdown", 3.0f}, {0, "blink", 2.25f}, {1, "all", 4.0f}, {1, "mixed", 1.0f},
        {1, "pair_pong", 1.25f}, {1, "single", 0.25f},
    };
    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        const AnimSheet *sh = cases[i].sheet ? &g : &s;
        int clip = anim_sheet_clip_index(sh, cases[i].clip);
        CHECK(clip >= 0);
        if (clip < 0) continue;
        char what[64];
        for (int family = 0; family < 2; family++) {
            float unit = family ? ntsc : v60;
            run_pattern(run_ref, sh, clip, cases[i].speed, unit, one, 1);
            snprintf(what, sizeof(what), "%s x%.2f %s 2-vblank", cases[i].clip, cases[i].speed, family ? "NTSC" : "60");
            run_pattern(run_cmp, sh, clip, cases[i].speed, unit, two, 1);
            CHECK(compare_runs(what) == RUN_VBLANKS / 2);
            snprintf(what, sizeof(what), "%s x%.2f %s uneven", cases[i].clip, cases[i].speed, family ? "NTSC" : "60");
            run_pattern(run_cmp, sh, clip, cases[i].speed, unit, uneven, 12);
            CHECK(compare_runs(what) > RUN_VBLANKS / 2);
        }
        // ... and what the clip defines: the events of two minutes at 60 Hz,
        // counted from the entries' start times
        run_pattern(run_ref, sh, clip, cases[i].speed, v60, one, 1);
        float step = v60 * (cases[i].speed < 0 ? -cases[i].speed : cases[i].speed) * 4294967296.0f;
        uint64_t t = (uint64_t)step * RUN_VBLANKS;
        long want = expected_events(sh, clip, cases[i].speed < 0, t);
        if (run_ref[RUN_VBLANKS].events != want)
            printf("  %s x%.2f: %ld events, the clip defines %ld\n", cases[i].clip, cases[i].speed,
                   run_ref[RUN_VBLANKS].events, want);
        CHECK(run_ref[RUN_VBLANKS].events == want);
    }
    // At speed 1 the count's two events per second hold over the whole run:
    // two minutes are 120 passes and the start frame of the 121st
    CHECK(expected_events(&s, 0, false, (uint64_t)(v60 * 4294967296.0f) * RUN_VBLANKS) == 241);
    anim_sheet_free(&g);
    anim_sheet_free(&s);
}

// --- Corrupt files ---

static uint16_t rd16(const uint8_t *p) { return (uint16_t)((p[0] << 8) | p[1]); }
static void wr16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void wr32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}

// CRC-32 as zlib computes it, a bit at a time (independent of the loader's)
static uint32_t crc32_bits(const uint8_t *p, size_t n) {
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) {
        c ^= p[i];
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

// Section offsets of an ANM1 file, from its header
typedef struct {
    int events, clips, entries;
    size_t names_off, clip_off, entry_off, string_off, end;
} Layout;

static Layout layout_of(const uint8_t *d) {
    Layout l;
    l.events = d[19];
    l.clips = d[18];
    l.entries = rd16(d + 20);
    l.names_off = 32;
    l.clip_off = l.names_off + 2 * (size_t)((l.events + 1) & ~1);
    l.entry_off = l.clip_off + 8 * (size_t)l.clips;
    l.string_off = l.entry_off + 8 * (size_t)l.entries;
    l.end = l.string_off + rd16(d + 24);
    return l;
}

// A corruption that the CRC would catch first gets a fresh checksum, so the
// check behind it is the one tested
static void fix_crc(uint8_t *d, const Layout *l) { wr32(d + 28, crc32_bits(d + 32, l->end - 32)); }

static void expect_rejected(const uint8_t *d, size_t n, AnimLoadStatus want, const char *what) {
    AnimSheet s;
    memset(&s, 0xA5, sizeof(s));
    AnimLoadStatus st = anim_sheet_parse(&s, d, n);
    if (st != want) printf("  %s: %s, expected %s\n", what, anim_load_status_name(st), anim_load_status_name(want));
    CHECK(st == want);
    CHECK(sheet_is_empty(&s));
    anim_sheet_free(&s);
}

typedef void (*Corrupt)(uint8_t *d, const Layout *l);

#define CORRUPT(name, body) static void name(uint8_t *d, const Layout *l) { (void)l; body; }
#define CLIP(c)   (d + l->clip_off + 8 * (c))
#define ENTRY(e)  (d + l->entry_off + 8 * (e))

CORRUPT(c_magic, d[1] = 'X')
CORRUPT(c_version, wr16(d + 4, 2))
CORRUPT(c_flags, d[7] = 1)
CORRUPT(c_reserved, d[27] = 1)
CORRUPT(c_crc_field, d[31] ^= 1)
CORRUPT(c_body_bit, ENTRY(0)[2] ^= 0x10)
CORRUPT(c_zero_width, wr16(d + 8, 0))
CORRUPT(c_zero_columns, wr16(d + 12, 0))
CORRUPT(c_wide_grid, wr16(d + 12, 33))                              // 33 x 32 texels > 1024
CORRUPT(c_tall_grid, wr16(d + 10, 513); wr16(d + 14, 2))            // 1026 rows of texels
CORRUPT(c_huge_side, wr16(d + 8, 0xFFFF); wr16(d + 12, 0xFFFF))     // no int overflow either
CORRUPT(c_too_many_frames, d[16] = ANIM_MAX_FRAMES + 1)
CORRUPT(c_frames_over_grid, d[16] = 9)
CORRUPT(c_format, d[17] = 4)                                        // YUV16
CORRUPT(c_odd_ci4_width, wr16(d + 8, 33))
CORRUPT(c_tmem, wr16(d + 8, 128); wr16(d + 10, 64); wr16(d + 12, 1); wr16(d + 14, 1); d[16] = 1)
CORRUPT(c_no_clips, d[18] = 0)
CORRUPT(c_too_many_clips, d[18] = ANIM_MAX_CLIPS + 1)
CORRUPT(c_too_many_event_ids, d[19] = ANIM_MAX_EVENT_IDS + 1)
CORRUPT(c_no_entries, wr16(d + 20, 0))
CORRUPT(c_too_many_entries, wr16(d + 20, ANIM_MAX_CLIPS * ANIM_MAX_CLIP_FRAMES + 1))
CORRUPT(c_no_strings, wr16(d + 24, 0))
CORRUPT(c_unterminated, d[l->end - 1] = 'x'; fix_crc(d, l))
CORRUPT(c_path_outside, wr16(d + 22, rd16(d + 24)); fix_crc(d, l))
CORRUPT(c_path_empty, wr16(d + 22, rd16(d + 24) - 1); fix_crc(d, l))
CORRUPT(c_name_empty, d[l->string_off] = 0; fix_crc(d, l))
CORRUPT(c_event_name_outside, wr16(d + l->names_off, 0xFFF0); fix_crc(d, l))
CORRUPT(c_event_names_twice, wr16(d + l->names_off + 2, rd16(d + l->names_off)); fix_crc(d, l))
CORRUPT(c_clip_name_twice, wr16(CLIP(1), rd16(CLIP(0))); fix_crc(d, l))
CORRUPT(c_name_long, memset(d + l->string_off, 'n', ANIM_NAME_MAX); fix_crc(d, l))
CORRUPT(c_clip_empty, CLIP(1)[4] = 0; fix_crc(d, l))
CORRUPT(c_clip_too_long, CLIP(1)[4] = ANIM_MAX_CLIP_FRAMES + 1; fix_crc(d, l))
CORRUPT(c_clip_mode, CLIP(0)[5] = 3; fix_crc(d, l))
CORRUPT(c_clip_reserved, CLIP(0)[7] = 1; fix_crc(d, l))
CORRUPT(c_clip_gap, wr16(CLIP(1) + 2, rd16(CLIP(1) + 2) + 1); fix_crc(d, l))
CORRUPT(c_clips_short, CLIP(l->clips - 1)[4] -= 1; fix_crc(d, l))
CORRUPT(c_clips_long, CLIP(l->clips - 1)[4] += 1; fix_crc(d, l))
CORRUPT(c_duration_zero, wr32(ENTRY(3), 0); fix_crc(d, l))
CORRUPT(c_duration_long, wr32(ENTRY(3), ANIM_MAX_DURATION_S * 65536 + 1); fix_crc(d, l))
CORRUPT(c_frame_missing, ENTRY(2)[6] = 8; fix_crc(d, l))
CORRUPT(c_event_undeclared, wr16(ENTRY(1) + 4, 0x10); ENTRY(1)[7] = 1; fix_crc(d, l))
CORRUPT(c_event_count, ENTRY(0)[7] = 2; fix_crc(d, l))
CORRUPT(c_clip_events, for (int i = 1; i < 4; i++) { wr16(ENTRY(i) + 4, 0xF); ENTRY(i)[7] = 4; } fix_crc(d, l))

static void test_anim_corrupt(void) {
    size_t n;
    uint8_t *orig = read_file(ANIM_DIR "flipbook.anim", &n);
    CHECK(orig != NULL && n > 32);
    if (!orig || n <= 32) { free(orig); return; }
    const Layout l = layout_of(orig);
    CHECK(l.end == n && l.events == 4 && l.clips == 5 && l.entries == 30);
    uint8_t *d = malloc(n + 1);

    // The untouched file parses: a copy of its own, the caller's bytes untouched
    AnimSheet s;
    memcpy(d, orig, n);
    CHECK(anim_sheet_parse(&s, d, n) == ANIM_LOAD_OK && s.data != d && s.bytes == n && memcmp(d, orig, n) == 0);
    CHECK(s.clip_count == 5 && s.entries[29].frame == 7);
    anim_sheet_free(&s);

    // Truncated at every section boundary, inside the header and the
    // strings, one byte too long, nothing at all
    const size_t cuts[] = {0, 4, 31, 32, l.clip_off, l.entry_off, l.string_off, n - 1};
    for (size_t i = 0; i < sizeof(cuts) / sizeof(cuts[0]); i++) {
        memcpy(d, orig, n);
        expect_rejected(d, cuts[i], ANIM_LOAD_FORMAT, "truncated");
    }
    memcpy(d, orig, n);
    d[n] = 0;
    expect_rejected(d, n + 1, ANIM_LOAD_FORMAT, "trailing byte");
    expect_rejected(NULL, 0, ANIM_LOAD_FORMAT, "no data");

    static const struct { Corrupt fn; AnimLoadStatus want; const char *what; } cases[] = {
        {c_magic, ANIM_LOAD_FORMAT, "bad magic"},
        {c_version, ANIM_LOAD_VERSION, "version 2"},
        {c_flags, ANIM_LOAD_FORMAT, "unknown header flag"},
        {c_reserved, ANIM_LOAD_FORMAT, "header reserved bytes"},
        {c_crc_field, ANIM_LOAD_CRC, "checksum field flipped"},
        {c_body_bit, ANIM_LOAD_CRC, "duration bit flipped"},
        {c_zero_width, ANIM_LOAD_FORMAT, "frame width 0"},
        {c_zero_columns, ANIM_LOAD_FORMAT, "no columns"},
        {c_wide_grid, ANIM_LOAD_LIMIT, "sheet wider than 1024"},
        {c_tall_grid, ANIM_LOAD_LIMIT, "sheet taller than 1024"},
        {c_huge_side, ANIM_LOAD_LIMIT, "65535 x 65535"},
        {c_too_many_frames, ANIM_LOAD_LIMIT, "frames over ANIM_MAX_FRAMES"},
        {c_frames_over_grid, ANIM_LOAD_FORMAT, "more frames than the grid"},
        {c_format, ANIM_LOAD_FORMAT, "unknown texel format"},
        {c_odd_ci4_width, ANIM_LOAD_FORMAT, "odd CI4 frame width"},
        {c_tmem, ANIM_LOAD_LIMIT, "128x64 CI4 frame over TMEM"},
        {c_no_clips, ANIM_LOAD_FORMAT, "no clips"},
        {c_too_many_clips, ANIM_LOAD_LIMIT, "clips over ANIM_MAX_CLIPS"},
        {c_too_many_event_ids, ANIM_LOAD_LIMIT, "event names over ANIM_MAX_EVENT_IDS"},
        {c_no_entries, ANIM_LOAD_FORMAT, "no entries"},
        {c_too_many_entries, ANIM_LOAD_LIMIT, "entries over the limit"},
        {c_no_strings, ANIM_LOAD_FORMAT, "no strings"},
        {c_unterminated, ANIM_LOAD_FORMAT, "string table not terminated"},
        {c_path_outside, ANIM_LOAD_FORMAT, "sprite path outside the table"},
        {c_path_empty, ANIM_LOAD_FORMAT, "empty sprite path"},
        {c_name_empty, ANIM_LOAD_FORMAT, "empty sheet name"},
        {c_event_name_outside, ANIM_LOAD_FORMAT, "event name outside the table"},
        {c_event_names_twice, ANIM_LOAD_FORMAT, "two events of one name"},
        {c_clip_name_twice, ANIM_LOAD_FORMAT, "two clips of one name"},
        {c_name_long, ANIM_LOAD_FORMAT, "a sheet name of ANIM_NAME_MAX characters"},
        {c_clip_empty, ANIM_LOAD_FORMAT, "clip of no entries"},
        {c_clip_too_long, ANIM_LOAD_LIMIT, "clip over ANIM_MAX_CLIP_FRAMES"},
        {c_clip_mode, ANIM_LOAD_FORMAT, "unknown mode"},
        {c_clip_reserved, ANIM_LOAD_FORMAT, "clip reserved byte"},
        {c_clip_gap, ANIM_LOAD_FORMAT, "clips not contiguous"},
        {c_clips_short, ANIM_LOAD_FORMAT, "clips do not cover the entries"},
        {c_clips_long, ANIM_LOAD_FORMAT, "a clip past the entries"},
        {c_duration_zero, ANIM_LOAD_FORMAT, "duration 0"},
        {c_duration_long, ANIM_LOAD_FORMAT, "duration over 60 s"},
        {c_frame_missing, ANIM_LOAD_FORMAT, "entry shows frame 8 of 8"},
        {c_event_undeclared, ANIM_LOAD_FORMAT, "event id 4 of 4"},
        {c_event_count, ANIM_LOAD_FORMAT, "event count does not match the mask"},
        {c_clip_events, ANIM_LOAD_LIMIT, "clip over ANIM_MAX_EVENTS events"},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        memcpy(d, orig, n);
        cases[i].fn(d, &l);
        expect_rejected(d, n, cases[i].want, cases[i].what);
    }

    // Accepted: the longest frame duration
    memcpy(d, orig, n);
    wr32(d + l.entry_off + 8 * 3, ANIM_MAX_DURATION_S * 65536);
    fix_crc(d, &l);
    CHECK(anim_sheet_parse(&s, d, n) == ANIM_LOAD_OK && s.entries[3].duration == ANIM_MAX_DURATION_S * 65536u);
    anim_sheet_free(&s);
    free(d);
    free(orig);

    // The event-name padding (an odd count: the 64x64 fixture has one event)
    orig = read_file(ANIM_DIR "test_anim_big.anim", &n);
    CHECK(orig != NULL && n > 32);
    if (orig && n > 32) {
        const Layout b = layout_of(orig);
        CHECK(b.events == 1 && b.clip_off == 36 && b.end == n);
        CHECK(anim_sheet_parse(&s, orig, n) == ANIM_LOAD_OK);
        anim_sheet_free(&s);
        orig[b.names_off + 3] = 1;
        fix_crc(orig, &b);
        expect_rejected(orig, n, ANIM_LOAD_FORMAT, "event-name padding not zero");
    }
    free(orig);

    CHECK(anim_sheet_load(&s, NULL) == ANIM_LOAD_IO && sheet_is_empty(&s));
    CHECK(strcmp(anim_load_status_name(ANIM_LOAD_CRC), "crc") == 0);
    CHECK(strcmp(anim_load_status_name((AnimLoadStatus)99), "?") == 0);
}

void run_anim_tests(void) {
    RUN_TEST(test_anim_sheet_flipbook);
    RUN_TEST(test_anim_sheet_limits_content);
    RUN_TEST(test_anim_frame_grid);
    RUN_TEST(test_anim_check_image);
    RUN_TEST(test_anim_frame_uv);
    RUN_TEST(test_anim_frame_at);
    RUN_TEST(test_anim_player_basics);
    RUN_TEST(test_anim_player_pingpong);
    RUN_TEST(test_anim_player_once);
    RUN_TEST(test_anim_player_empty);
    RUN_TEST(test_anim_player_speed_values);
    RUN_TEST(test_anim_frame_rates);
    RUN_TEST(test_anim_corrupt);
}

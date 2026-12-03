// Bench = Anim (ROADMAP_v2 Phase 3 S7a, docs/SPRITE_ANIM.md): the sprite
// player on the console, updated and not drawn (drawing is S7b's), behind
// the benchmark scene's kind interface (bench_kind.h). param = variant*1000 +
// players.
//
// Every step loads the placeholder sheet (rom:/anim/flipbook.anim, timed)
// and plays 0, 16, 64 or 128 players: player i plays clip "count" (loop),
// "bounce" (ping-pong) or "countdown" (loop, backwards through the sheet)
// by i % 3, at speed 1, 2, 0.5, -1 or 1.5 by i % 5, started at warm-up frame
// i % 48 so the players cross their frames on different frames. Time is
// frame-locked (dt = 1/60 per frame, like the camera path), so a run repeats
// exactly. The update loop is timed every frame. Step 4 updates 128 players
// twice per frame with dt/2 and times the second pass on its own: the same
// work with the code and the players in the caches (two halves of dt land
// exactly where one dt does, so its events are those of one update). Step 5
// plays the once-clip "fill" on 128 players, all finished before the measured
// frames: what a particle whose animation ended costs every frame after.
//
// A BENCH_ANIM row per step: the load (status, bytes, time, heap), the
// player's size, the update's time per frame and per player, and the events
// fired over the measured frames next to the number the clips define,
// counted from their entries' start times with no player code: `match` must
// be "yes". BENCH_ANIM_SHEET rows once per run: every rom:/anim/*.anim
// loaded and its sprite checked against it (format, size, palette alpha).

#include <libdragon.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "bench_kind.h"
#include "../render/anim_sprite.h"

// anim_sprite.h keeps libdragon's format codes without including it
_Static_assert(ANIM_FMT_RGBA16 == FMT_RGBA16 && ANIM_FMT_RGBA32 == FMT_RGBA32 && ANIM_FMT_CI4 == FMT_CI4 &&
               ANIM_FMT_CI8 == FMT_CI8 && ANIM_FMT_IA4 == FMT_IA4 && ANIM_FMT_IA8 == FMT_IA8 &&
               ANIM_FMT_IA16 == FMT_IA16 && ANIM_FMT_I4 == FMT_I4 && ANIM_FMT_I8 == FMT_I8,
               "ANIM_FMT_* are tex_format_t values");

#define ANIM_SHEET_PATH    "rom:/anim/flipbook.anim"
#define ANIM_DIR           "rom:/anim"
#define ANIM_MAX_PLAYERS   128
#define ANIM_DT            (1.0f / 60.0f)
#define ANIM_START_SPREAD  48           // player i starts at warm-up frame i % 48
#define ANIM_UNITS_PER_TICK 65536ull    // player time (2^-32 s) per file tick (2^-16 s)

enum { ANIMV_ONE, ANIMV_WARM, ANIMV_FINISHED, ANIMV_COUNT };
static const char *const anim_desc[ANIMV_COUNT] = {
    "%d sprite players, not drawn", "%d players, 2 half updates (warm)", "%d players, once-clips finished",
};
#define ANIM_FINISHED_SPREAD 8          // ANIMV_FINISHED: player i starts at frame i % 8, done by frame 57

static const char *const clip_names[] = {"count", "bounce", "countdown"};
#define CLIP_KINDS  (int)(sizeof(clip_names) / sizeof(clip_names[0]))
static const float speeds[] = {1.0f, 2.0f, 0.5f, -1.0f, 1.5f};
#define SPEED_KINDS (int)(sizeof(speeds) / sizeof(speeds[0]))

static AnimSheet    sheet;              // reloaded every step; the players point to it
static AnimSprite  *players;            // [ANIM_MAX_PLAYERS], 16-byte aligned, while the run is in the kind (4 KB)
static int          clip_of[CLIP_KINDS], clip_fill;
static bool         hdr_printed, sheets_logged;

// The step
static int            step_variant, step_players;
static AnimLoadStatus step_status;
static uint32_t       step_load_us;
static int            step_heap;

// Over the measured frames
static uint32_t     frames, update_ticks, update_max, warm_ticks;
static long         events;

// What player i plays in the step: its clip, speed and starting frame
static void plan(int i, int *clip, float *speed, int *start) {
    if (step_variant == ANIMV_FINISHED) {
        *clip = clip_fill;
        *speed = 1.0f;
        *start = i % ANIM_FINISHED_SPREAD;
    } else {
        *clip = clip_of[i % CLIP_KINDS];
        *speed = speeds[i % SPEED_KINDS];
        *start = i % ANIM_START_SPREAD;
    }
}

static int heap_used(void) {
    heap_stats_t hs;
    sys_get_heap_stats(&hs);
    return hs.used;
}

static uint32_t ticks_us(uint32_t ticks) {
    return (uint32_t)((uint64_t)ticks * 1000000u / TICKS_PER_SECOND);
}

// What a player's update converts dt into: 2^-32 s of clip time
static uint64_t step_units(float dt, float speed) {
    union { float f; uint32_t u; } x = {dt * (speed < 0.0f ? -speed : speed) * 4294967296.0f};
    return anim_time_units(x.u);
}

// The events a player fires in its first t units of clip time after play(),
// its start frame included, from the clip's definition alone: each entry of
// one pass (in the order the playhead enters them) is entered at its start
// time and then once per pass
static long events_by(const AnimSheet *s, int clip, bool backwards, uint64_t t) {
    const AnimClip *c = &s->clips[clip];
    const AnimEntry *e = &s->entries[c->first];
    int n = c->count, seq[2 * ANIM_MAX_CLIP_FRAMES], len = 0;
    for (int i = 0; i < n; i++) seq[len++] = backwards ? n - 1 - i : i;
    if (c->mode == ANIM_PINGPONG && n > 2)
        for (int i = n - 2; i >= 1; i--) seq[len++] = backwards ? n - 1 - i : i;
    uint64_t pass = 0, start = 0;
    for (int j = 0; j < len; j++) pass += e[seq[j]].duration * ANIM_UNITS_PER_TICK;
    long count = 0;
    for (int j = 0; j < len; j++) {
        if (t >= start)
            count += (long)e[seq[j]].event_count * (c->mode == ANIM_ONCE ? 1 : (long)((t - start) / pass + 1));
        start += e[seq[j]].duration * ANIM_UNITS_PER_TICK;
    }
    return count;
}

// Every sheet in the ROM, loaded, and its sprite against it: what S7b will
// upload frame by frame (a CI4 sheet keeps its 16 palette entries, entry 0
// transparent: alpha_mask bit 0 clear)
static void log_sheets(void) {
    debugf("BENCH_ANIM_SHEET_HDR,file,status,bytes,load_us,frame_w,frame_h,frames,clips,events,format,"
           "sprite,sprite_format,sprite_w,sprite_h,alpha_mask,palette\n");
    static const char hex[] = "0123456789abcdef";
    dir_t d;
    for (int r = dir_findfirst(ANIM_DIR, &d); r == 0; r = dir_findnext(ANIM_DIR, &d)) {
        if (d.d_type != DT_REG) continue;
        char path[sizeof(ANIM_DIR) + 1 + sizeof(d.d_name)];
        snprintf(path, sizeof(path), ANIM_DIR "/%s", d.d_name);
        AnimSheet s;
        uint32_t t0 = TICKS_READ();
        AnimLoadStatus st = anim_sheet_load(&s, path);
        uint32_t us = ticks_us((uint32_t)TICKS_DISTANCE(t0, TICKS_READ()));
        const char *sprite_path = anim_sheet_sprite_path(&s);
        struct stat fs;
        sprite_t *spr = st == ANIM_LOAD_OK && stat(sprite_path, &fs) == 0 ? sprite_load(sprite_path) : NULL;
        int sfmt = -1, sw = -1, sh = -1;
        unsigned alpha = 0;
        char pal[16 * 4 + 1] = "-";             // the first 16 entries, RGBA 5551 in hex
        if (spr) {
            sfmt = sprite_get_format(spr);
            sw = spr->width;
            sh = spr->height;
            const uint16_t *p = sprite_get_palette(spr);
            for (int k = 0; p && k < 16; k++) {
                alpha |= (unsigned)(p[k] & 1) << k;
                for (int digit = 0; digit < 4; digit++) pal[4 * k + digit] = hex[(p[k] >> (12 - 4 * digit)) & 15];
                pal[4 * k + 4] = '\0';
            }
        }
        const char *check = !spr ? "missing" :
            sfmt == s.format && sw == s.columns * s.frame_w && sh == s.rows * s.frame_h ? "ok" : "mismatch";
        (void)us; (void)check; (void)sfmt; (void)sw; (void)sh; (void)alpha; (void)pal;   // debugf is compiled out in release
        debugf("BENCH_ANIM_SHEET,%s,%s,%lu,%lu,%d,%d,%d,%d,%d,%s,%s,%s,%d,%d,0x%04x,%s\n",
               d.d_name, anim_load_status_name(st), (unsigned long)s.bytes, (unsigned long)us, s.frame_w,
               s.frame_h, s.frame_count, s.clip_count, s.event_count,
               s.format ? tex_format_name((tex_format_t)s.format) : "-", check,
               sfmt >= 0 ? tex_format_name((tex_format_t)sfmt) : "-", sw, sh, alpha, pal);
        if (spr) sprite_free(spr);              // never drawn: no RDP use to wait for
        anim_sheet_free(&s);
    }
}

static void anim_build_steps(void) {
    static const int n[] = {0, 16, 64, 128};
    for (unsigned i = 0; i < sizeof(n) / sizeof(n[0]); i++) bench_add_step(BENCH_ANIM, ANIMV_ONE * 1000 + n[i]);
    bench_add_step(BENCH_ANIM, ANIMV_WARM * 1000 + ANIM_MAX_PLAYERS);
    bench_add_step(BENCH_ANIM, ANIMV_FINISHED * 1000 + ANIM_MAX_PLAYERS);
    hdr_printed = false;
    sheets_logged = false;
}

static void anim_setup_step(Scene *scene, int param) {
    (void)scene;
    if (!hdr_printed) {
        debugf("BENCH_ANIM_HDR,kind,step,param,variant,players,status,file_bytes,load_us,heap_bytes,player_bytes,"
               "update_us,per_player_us,update_max_us,warm_us,warm_per_player_us,events,events_expected,"
               "events_per_s,defined_per_s,match,finished\n");
        hdr_printed = true;
    }
    if (!sheets_logged) {
        log_sheets();
        sheets_logged = true;
    }
    // memalign: each player's 16 update bytes on one D-cache line (newlib's
    // malloc aligns to 8)
    if (!players) players = memalign(16, sizeof(AnimSprite) * ANIM_MAX_PLAYERS);

    // The sheet anew every step: its load time is a sample per step
    anim_sheet_free(&sheet);
    int heap0 = heap_used();
    uint32_t t0 = TICKS_READ();
    step_status = anim_sheet_load(&sheet, ANIM_SHEET_PATH);
    step_load_us = ticks_us((uint32_t)TICKS_DISTANCE(t0, TICKS_READ()));
    step_heap = heap_used() - heap0;
    for (int c = 0; c < CLIP_KINDS; c++) clip_of[c] = anim_sheet_clip_index(&sheet, clip_names[c]);
    clip_fill = anim_sheet_clip_index(&sheet, "fill");

    int n = param % 1000;
    step_variant = param / 1000;
    step_players = !players ? 0 : n > ANIM_MAX_PLAYERS ? ANIM_MAX_PLAYERS : n;
    for (int i = 0; i < step_players; i++) anim_sprite_init(&players[i], &sheet);
    frames = update_ticks = update_max = warm_ticks = 0;
    events = 0;
}

static void anim_update(Scene *scene, int step_frame) {
    (void)scene;
    bool measuring = step_frame >= BENCH_WARMUP_FRAMES;
    // Each player starts its clip at its own warm-up frame (an unknown clip,
    // on an empty sheet, leaves it on what init set)
    if (step_frame < ANIM_START_SPREAD) {
        for (int i = 0; i < step_players; i++) {
            int clip, start;
            float speed;
            plan(i, &clip, &speed, &start);
            if (start != step_frame) continue;
            anim_sprite_set_speed(&players[i], speed);
            anim_sprite_play(&players[i], clip);
        }
    }

    long fired = 0;
    uint32_t t = 0, w = 0;
    if (step_variant == ANIMV_WARM) {
        uint32_t t0 = TICKS_READ();
        for (int i = 0; i < step_players; i++) fired += anim_sprite_update(&players[i], ANIM_DT * 0.5f);
        uint32_t t1 = TICKS_READ();
        for (int i = 0; i < step_players; i++) fired += anim_sprite_update(&players[i], ANIM_DT * 0.5f);
        w = (uint32_t)TICKS_DISTANCE(t1, TICKS_READ());
        t = (uint32_t)TICKS_DISTANCE(t0, t1);
    } else {
        uint32_t t0 = TICKS_READ();
        for (int i = 0; i < step_players; i++) fired += anim_sprite_update(&players[i], ANIM_DT);
        t = (uint32_t)TICKS_DISTANCE(t0, TICKS_READ());
    }
    if (measuring) {
        frames++;
        update_ticks += t;
        warm_ticks += w;
        if (t > update_max) update_max = t;
        events += fired;
    }
}

static void anim_finish_step(int step, int param) {
    // What the clips define for the updates measured: player i's measured
    // updates cover its clip time from (warm-up - start) steps to that plus
    // `frames` steps
    long expected = 0;
    float defined = 0.0f;
    int finished = 0;
    for (int i = 0; i < step_players; i++) {
        finished += anim_sprite_finished(&players[i]);
        int clip, start;
        float speed;
        plan(i, &clip, &speed, &start);
        if (clip < 0) continue;
        uint64_t unit = step_units(ANIM_DT, speed);
        uint64_t a = (uint64_t)(BENCH_WARMUP_FRAMES - start) * unit;
        uint64_t b = a + (uint64_t)frames * unit;
        expected += events_by(&sheet, clip, speed < 0.0f, b) - events_by(&sheet, clip, speed < 0.0f, a);
        uint32_t pass;
        int per_pass;
        if (sheet.clips[clip].mode != ANIM_ONCE && anim_clip_pass(&sheet, clip, &pass, &per_pass))
            defined += per_pass * (speed < 0.0f ? -speed : speed) * (float)ANIM_TICKS_PER_SECOND / pass;
    }
    float f = frames ? (float)frames : 1.0f;
    float n = step_players ? (float)step_players : 1.0f;
    float update_us = ticks_us(update_ticks) / f, warm_us = ticks_us(warm_ticks) / f;
    float per_s = events / (f * ANIM_DT);
    (void)step; (void)param; (void)n; (void)update_us; (void)warm_us; (void)per_s; (void)defined;
    (void)expected; (void)finished;                     // debugf is compiled out in release
    debugf("BENCH_ANIM,%s,%d,%d,%d,%d,%s,%lu,%lu,%d,%d,%.2f,%.3f,%lu,%.2f,%.3f,%ld,%ld,%.3f,%.3f,%s,%d\n",
           benchmark_kind_name(BENCH_ANIM), step, param, step_variant, step_players,
           anim_load_status_name(step_status), (unsigned long)sheet.bytes, (unsigned long)step_load_us, step_heap,
           (int)sizeof(AnimSprite), update_us, step_players ? update_us / n : 0.0f,
           (unsigned long)ticks_us(update_max), warm_us, step_players ? warm_us / n : 0.0f,
           events, expected, per_s, defined, events == expected ? "yes" : "NO", finished);
}

// The run leaves the kind: the players and the sheet go
static void anim_teardown(void) {
    free(players);
    players = NULL;
    anim_sheet_free(&sheet);
    step_players = 0;
}

static const char *anim_describe(int param, int *value) {
    *value = param % 1000;
    int v = param / 1000;
    return v >= 0 && v < ANIMV_COUNT ? anim_desc[v] : "%d";
}

const BenchKindOps bench_anim_ops = {
    .build_steps = anim_build_steps,
    .setup_step  = anim_setup_step,
    .update      = anim_update,
    .finish_step = anim_finish_step,
    .teardown    = anim_teardown,
    .describe    = anim_describe,
};

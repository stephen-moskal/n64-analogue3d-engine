# Animated Sprites

> **Status (2026-12-03): the logic and the assets exist; nothing draws animated sprites yet.** Drawing them is stage S7b (ROADMAP_v2 §7.3, planned). Today a game **can** author sheets (`assets/anim/<name>.json` with an indexed PNG and its `.mksprite` sidecar), have the build check and compile them to `.anim` files, load them (`anim_sheet_load()`), play clips with exact, frame-rate-independent timing, react to their events, and read the rectangle of the frame to show (`anim_sprite_rect()`); Bench = Anim measures the players on the console. A game **cannot** yet put an animated frame on screen through the engine: no billboard or particle renderer reads a player, the billboard quad's texture coordinates span one whole texture (any size since Wave 5, not a frame of a sheet: [BILLBOARDS.md](BILLBOARDS.md#limits)), and particles are flat-coloured squares. A game that needs it before S7b must upload the frame and draw the quad itself, as [What S7b reads](#what-s7b-reads) describes, and then counts as a TMEM client that calls `tmem_invalidate()` ([TEXTURES.md](TEXTURES.md#other-tmem-clients)). The recipe in EXTENDING.md ("Add an animated sprite sheet") ends at the same point.

Sprite sheets and the logic that plays them (ROADMAP_v2 Phase 3 S7a): sheets described in JSON, compiled at build time, loaded at run time, and played by a deterministic fixed-point player. Drawing them is S7b's: the billboard and particle renderers read a player's frame rectangle and upload that part of the sheet. Nothing here draws or touches the RDP.

```
assets/<image>.png + assets/<image>.mksprite ──── mksprite (the sprite rule) ────► rom:/<image>.sprite
assets/anim/<name>.json ──── tools/anim_build.py (every rule below; limits     ─► rom:/anim/<name>.anim (ANM1)
   (committed source)        read from anim_sprite.h; the grid checked
                             against the PNG and its sidecar)
                                                     │ anim_sheet_load() (checks every field; one allocation)
                                                     ▼
                                      AnimSheet ◄── AnimSprite (one per animated thing, 32 bytes)
                                                     │ anim_sprite_update(p, dt): frame, events
                                                     ▼
                                      anim_sprite_rect(p): the texels S7b uploads
```

The model is the runtime mesh pipeline ([MESH_SYSTEM.md](MESH_SYSTEM.md#runtime-meshes-phase-3-s4)): the tool is the one place that enforces the rules, the loader is written from the byte layout in this document and refuses anything else, and the host tests run the real tool on committed JSON.

## Files

| File | Contents |
|---|---|
| [src/render/anim_sprite.h](../src/render/anim_sprite.h), [anim_sprite.c](../src/render/anim_sprite.c) | `AnimSheet` and its loader, `AnimSprite` (the player); the limits. No rendering, no libm: compiled into the host tests |
| [tools/anim_build.py](../tools/anim_build.py) | JSON source → ANM1, the rules, `--selftest` (CI, "Tools") |
| [tools/gen_placeholder_sheet.py](../tools/gen_placeholder_sheet.py) | writes `assets/flipbook.png`, the placeholder sheet (run by hand; the PNG is committed) |
| `assets/anim/*.json` | the sheets: `flipbook` (placeholder), `gem_spin`, `flame`, `sparkle` (rendered in Blender, `assets/blender/sprites.blend`) |
| [src/scenes/bench_anim.c](../src/scenes/bench_anim.c) | Bench = Anim |
| [tests/host/test_anim.c](../tests/host/test_anim.c) | host tests; fixtures `tests/host/data/test_anim_*.json` |

## The source format: `assets/anim/<name>.json`

The placeholder sheet, `assets/anim/flipbook.json`:

```json
{
  "format": "n64anim",
  "version": 1,
  "name": "flipbook",
  "source": {"generator": "tools/gen_placeholder_sheet.py"},
  "image": "flipbook",
  "frame_size": [32, 32],
  "events": ["wrap", "half", "done", "turn"],
  "clips": [
    {"name": "count", "mode": "loop", "range": [0, 7], "fps": 8,
     "events": [{"at": 0, "event": "wrap"}, {"at": 4, "event": "half"}]},
    {"name": "fill", "mode": "once", "range": [0, 7], "ms": 100,
     "events": [{"at": 7, "event": "done"}]},
    {"name": "bounce", "mode": "pingpong", "range": [0, 3], "durations_ms": [250, 125, 125, 250],
     "events": [{"at": 0, "event": "turn"}, {"at": 3, "event": "turn"}, {"at": 1, "event": "half"}]},
    {"name": "countdown", "mode": "loop", "range": [7, 0], "fps": 16,
     "events": [{"at": 7, "event": "wrap"}]},
    {"name": "blink", "mode": "loop", "frames": [0, 7], "durations_ms": [750, 250]}
  ]
}
```

Top level (unknown keys are errors, so a typo fails the build; so are duplicate keys and `NaN`/`Infinity`):

| Key | Required | Value |
|---|---|---|
| `format` | yes | `"n64anim"` |
| `version` | yes | `1` (the source format's, not ANM1's) |
| `name` | yes | 1–31 characters: letters, digits, `_` and `-`, not starting with `-` (`ANIM_NAME_MAX` − 1). String offset 0 of the file |
| `source` | no | an object of strings saying where the sheet came from; not stored |
| `image` | yes | the sprite's base name, as `name`: `assets/<image>.png`, in the ROM as `rom:/<image>.sprite` (the path the file stores) |
| `frame_size` | yes | `[width, height]` of one frame in texels |
| `frame_count` | no | 1 .. columns × rows (default: all of them), for a grid whose last cells are empty |
| `events` | no | the sheet's event names, each once; an event's id is its place in this list (0..15) |
| `clips` | yes | 1 to `ANIM_MAX_CLIPS` (16) clips |

Clip:

| Key | Value |
|---|---|
| `name` | as the sheet's `name`; unique in the sheet |
| `mode` | `"loop"` (default), `"once"` or `"pingpong"` |
| `range` *or* `frames` | `range: [first, last]`: sheet frames first..last inclusive, either way round (`[7, 0]` plays backwards through the sheet). `frames: [...]`: any list of sheet frames, repeats allowed. 1 to `ANIM_MAX_CLIP_FRAMES` (64) entries |
| `fps` *or* `ms` *or* `durations_ms` | the time each entry is shown: `fps` (every entry 1/fps s), `ms` (every entry), or `durations_ms` (a list, one per entry). Each above 0, at most 60 s, stored in ticks of 1/65536 s rounded to the nearest (ties up): 1/8 s or 62.5 ms are exact, 100 ms is 6,554 ticks (100.006 ms), 12 fps is 5,461 ticks (83.33 ms) |
| `events` | a list of `{"at": <entry>, "event": <name or id>}`: `at` is the entry of the clip (0 = its first), not a sheet frame; the event is a declared name or its id. An event at most once per entry, at most `ANIM_MAX_EVENTS` (8) per clip |

Frames are numbered row by row from the top left: frame *f* of a sheet with *C* columns is at column *f* % *C*, row *f* / *C*.

## Rules (`tools/anim_build.py`)

`python3 tools/anim_build.py <in.json> -o <out.anim>` (the Makefile rule `filesystem/anim/%.anim`; `--assets DIR` looks the image up in another folder, `--anim-h FILE` reads the limits from another header) stops at the first error with its place in the file:

1. **Structure:** the keys and values of the tables above.
2. **The image:** `assets/<image>.png` exists and is a PNG, each side at most `ANIM_MAX_SHEET_SIDE` (1,024 texels: the RDP's tile coordinates). Its sprite format is the `--format` (or `-f`) of `assets/<image>.mksprite`, `RGBA16` without a sidecar (the Makefile's `MKSPRITE_FLAGS`); a sidecar without a format is an error (mksprite would choose one itself). Formats: RGBA16, RGBA32, CI4, CI8, IA4, IA8, IA16, I4, I8.
3. **The grid divides the image exactly** (`frames of 48x32 do not divide assets/x.png (128x64) exactly: 2.66667 columns, 2 rows`), and holds at most `ANIM_MAX_FRAMES` (64) frames.
4. **One frame fits TMEM** in the sheet's format, uploaded on its own as `rdpq_tex.c` lays it out: rows padded to 8 bytes, a 4-bit row rounded to whole bytes, at most 2,048 bytes for CI4 and CI8 (the upper half of TMEM holds the palette) and RGBA32 (split into two halves), 4,096 for the others. A 4-bit sheet needs an even frame width (TMEM loads start at an even texel).
5. **Palettes:** a CI4 or CI8 sheet that is an indexed PNG may use only the first 16 or 256 entries, and must not be interlaced (its indices could not be checked); a true-colour PNG is a warning (mksprite quantises it, and its palette is not the artist's). A row with an unknown PNG filter type is a broken file.
6. **Clips:** every frame exists, every duration is above 0 and at most `ANIM_MAX_DURATION_S` (60 s), names are unique, events are declared and lie inside their clip, the limits hold.
7. **Limits** come from `src/render/anim_sprite.h`, so they cannot drift; the tool refuses a header whose limits ANM1 version 1 cannot hold.

Warnings (printed, the build goes on): a true-colour PNG for a CI format; an event declared that no clip fires. Notes: an image without a sidecar; a ping-pong clip of one or two entries (it has nothing to turn at and plays like a loop). The output is a pure function of the input and is written whole or not at all. Since the image's grid is checked, a sheet is rebuilt when any `assets/*.png` or `*.mksprite` changes.

What a user sees:

```
error: assets/anim/torch.json: clips[1] ('flare'): frame 10 (entry 2) does not exist: the sheet has frames 0..7
error: assets/anim/big.json: a 64x64 frame in CI8 takes 4096 bytes of TMEM (rows padded to 8 bytes), over the 2048 bytes it can have (the upper half holds the palette)
error: assets/anim/torch.json: clips[0] ('burn').events[1]: event 'crackel' is not declared in the sheet's "events" (crackle)
error: assets/anim/torch.json: clips[0] ('burn').events[0]: 'at' must be an entry of the clip, 0..7 (not a sheet frame)
```

## The sheet image

An ordinary sprite: the Makefile's sprite rule builds `assets/<image>.png` into `rom:/<image>.sprite` with the flags of its sidecar. Sheets are CI4: 16 colours, a 32×32 frame is 512 bytes of TMEM, a 64×64 frame 2 KB. Make them indexed PNGs with entry 0 transparent (a `tRNS` chunk): mksprite then keeps the PNG's palette and indices as they are (it quantises only true-colour input or mipmapped sprites, `tools/mksprite/mksprite.c`, `load_png_image()`), and an alpha below 128 becomes the transparent bit of RGBA 5551. Bench = Anim checks it on the console: every sheet's sprite in the ROM, its format and size against the sheet, and its first 16 palette entries (`BENCH_ANIM_SHEET`). In ares all four sheets' palettes are exactly the PNGs' palettes in RGBA 5551, entry 0 transparent (`alpha_mask` 0xfffe).

| Sheet | Image | Frames | Clips | `.anim` |
|---|---|---|---|---|
| `flipbook` | 128×64 CI4, `tools/gen_placeholder_sheet.py`: frame *k* is a tile in its own colour with the digit *k* and *k* + 1 of 8 cells filled | 8 of 32×32 | `count` (loop, 8 fps; `wrap` at 0, `half` at 4), `fill` (once, 100 ms; `done` at 7), `bounce` (ping-pong over 0–3, 250/125/125/250 ms; `turn` at both ends, `half` at 1), `countdown` (loop 7→0, 16 fps; `wrap` at its last entry), `blink` (0 for 750 ms, 7 for 250 ms) | 404 B |
| `gem_spin` | 128×64 CI4 (Blender) | 8 of 32×32 | `spin` (loop, 12 fps; `turn` at 0: a quarter turn of a four-fold crystal, seamless) | 148 B |
| `flame` | 128×64 CI4 (Blender) | 8 of 32×32 | `burn` (loop, 12 fps) | 133 B |
| `sparkle` | 128×64 CI4 (Blender) | 8 of 32×32 | `twinkle` (once, 16 fps; `peak` at 3), `idle` (ping-pong over 0–3, 12 fps) | 194 B |

The host tests and Bench = Anim depend on `flipbook` only, so that new content never breaks them. Its durations are binary fractions of a second (1/8, 1/16, 1/4 s), so its event rates are exact numbers (2, 4 and 2 per second at speed 1).

## ANM1 (`.anim`), version 1

Big-endian (as the N64 reads it); every section starts 4-byte aligned. The file is exactly 32 + 4⌈N / 2⌉ + 8C + 8E + S bytes:

| Section | Offset | Size |
|---|---|---|
| Header | 0 | 32 |
| Event names | 32 | 2 × N, then 2 zero bytes when N is odd |
| Clips | 32 + 4⌈N / 2⌉ | 8 × C |
| Entries | after the clips | 8 × E |
| Strings | after the entries | S |

**Header** (32 bytes):

| Offset | Type | Field |
|---|---|---|
| 0 | char[4] | magic `"ANM1"` |
| 4 | u16 | version: 1 |
| 6 | u16 | flags: zero |
| 8 | u16 | frame width, texels (≥ 1) |
| 10 | u16 | frame height |
| 12 | u16 | columns (≥ 1); columns × frame width ≤ `ANIM_MAX_SHEET_SIDE` |
| 14 | u16 | rows (≥ 1); rows × frame height ≤ `ANIM_MAX_SHEET_SIDE` |
| 16 | u8 | frame count: 1 .. `ANIM_MAX_FRAMES`, at most columns × rows |
| 17 | u8 | texel format: libdragon's `tex_format_t` (the RDP's format << 2 \| size): 2 RGBA16, 3 RGBA32, 8 CI4, 9 CI8, 12 IA4, 13 IA8, 14 IA16, 16 I4, 17 I8 |
| 18 | u8 | C, clips: 1 .. `ANIM_MAX_CLIPS` |
| 19 | u8 | N, event names: 0 .. `ANIM_MAX_EVENT_IDS` |
| 20 | u16 | E, entries: 1 .. `ANIM_MAX_CLIPS` × `ANIM_MAX_CLIP_FRAMES` |
| 22 | u16 | the sprite's path: a string offset (`"rom:/<image>.sprite"`) |
| 24 | u16 | S, string table bytes (≥ 1) |
| 26 | u16 | reserved: zero |
| 28 | u32 | CRC-32 of every byte after the header (zlib's: reflected, polynomial 0xEDB88320). The header's own bytes 0–27 are not covered: a known limit of version 1, which the field checks below make up for (every header value is checked against the limits and the file's size) |

**Event name** (2 bytes): u16 string offset. Event id *i* is the *i*-th.

**Clip** (8 bytes, `AnimClip`), in entry order:

| Offset | Type | Field |
|---|---|---|
| 0 | u16 | name: string offset |
| 2 | u16 | first entry |
| 4 | u8 | entry count: 1 .. `ANIM_MAX_CLIP_FRAMES` |
| 5 | u8 | mode: 0 once, 1 loop, 2 ping-pong |
| 6 | u16 | reserved: zero |

The clips tile the entries: clip 0 starts at entry 0, each next clip where the previous one ended, the last one ends at E.

**Entry** (8 bytes, `AnimEntry`), one per frame of a clip, in play order:

| Offset | Type | Field |
|---|---|---|
| 0 | u32 | duration: ticks of 1/65536 s, 1 .. 60 × 65536 |
| 4 | u16 | events: the ids that fire when the entry is entered, one bit per id, only ids below N |
| 6 | u8 | sheet frame shown: below the frame count |
| 7 | u8 | the number of bits set in `events` |

A clip's entries hold at most `ANIM_MAX_EVENTS` events in all.

**Strings:** NUL-terminated ASCII, each stored once. Offset 0 holds the sheet's name; the sprite's path, the event names and the clip names follow. Every name is 1 .. `ANIM_NAME_MAX` − 1 characters, the path at most `ANIM_NAME_MAX` + 15; the table's last byte is NUL. Event names are unique, and so are clip names.

**What the loader checks** before anything uses the file (`anim_sheet_parse()`, `anim_sheet_load()`): every field of the tables above, in this order:

| Check | Status |
|---|---|
| at least 32 bytes; magic | `ANIM_LOAD_FORMAT` |
| version 1 | `ANIM_LOAD_VERSION` |
| header flags and reserved bytes zero; no size or count of zero | `ANIM_LOAD_FORMAT` |
| the grid within `ANIM_MAX_SHEET_SIDE`; frames, clips, event names, entries within their limits | `ANIM_LOAD_LIMIT` |
| more frames than the grid; an unknown format; an odd frame width in a 4-bit format | `ANIM_LOAD_FORMAT` |
| a frame that does not fit TMEM (rule 4) | `ANIM_LOAD_LIMIT` |
| the file size against the header (truncated, or trailing bytes) | `ANIM_LOAD_FORMAT` |
| CRC-32 | `ANIM_LOAD_CRC` |
| strings: terminated; the sheet name, sprite path, event and clip names inside the table, not empty, short enough, unique; the event-name padding zero | `ANIM_LOAD_FORMAT` |
| a clip over `ANIM_MAX_CLIP_FRAMES` entries, or over `ANIM_MAX_EVENTS` events | `ANIM_LOAD_LIMIT` |
| a clip: no entries, an unknown mode, reserved bytes, not tiling the entries | `ANIM_LOAD_FORMAT` |
| an entry: duration 0 or over 60 s, a frame the sheet does not have, an undeclared event id, its event count | `ANIM_LOAD_FORMAT` |

A file larger than any sheet within the limits (~74 KB) is refused by `anim_sheet_load()` before it allocates (`ANIM_LOAD_LIMIT`); a file that cannot be opened or read is `ANIM_LOAD_IO`, an allocation that fails `ANIM_LOAD_NOMEM`. The reason goes to the log in debug builds (`anim_parse: ...`, `anim_load: <path>: <status>`).

## Loading

```c
#include "../render/anim_sprite.h"

static AnimSheet sheet;                 // owned by the scene; outlives its players
AnimLoadStatus st = anim_sheet_load(&sheet, "rom:/anim/flipbook.anim");    // on_init
if (st != ANIM_LOAD_OK) debugf("flipbook: %s\n", anim_load_status_name(st)); // empty: frame 0, no events
...
anim_sheet_free(&sheet);                // on_cleanup
```

| | Behaviour |
|---|---|
| `anim_sheet_load(out, path)` | Reads the file whole (stdio; `rom:/` through the DFS) into **one allocation of the file's size**, checks it, and keeps it: the clips, entries and strings are read in place (a little-endian host swaps the records once; on the N64 the file is already in the records' layout). `out` needs no initialisation; what it held is not freed |
| `anim_sheet_parse(out, data, size)` | The same from memory: checks `data` first, then copies it into one allocation (the caller's bytes are not touched) |
| On failure | `out` is left **empty**: no memory held, one clip of one entry that shows frame 0 for 18 hours at a time, no events, no name; players on it are safe and show a zero-size rectangle |
| `anim_sheet_free(sheet)` | Frees the allocation and leaves the sheet empty. Its players then show frame 0 (the next update that is not the common case moves them to clip 0 of the empty sheet); play them again after loading another file into the same struct |
| Lookups | `anim_sheet_clip_index(sheet, "walk")`, `anim_sheet_event_id(sheet, "footstep")` (−1 when absent), `anim_sheet_clip_name()`, `anim_sheet_event_name()`, `anim_sheet_name()`, `anim_sheet_sprite_path()`. They compare strings: look up once, in `on_init` |
| `anim_clip_pass(sheet, clip, &ticks, &events)` | one pass of a clip (all entries; there and back for a ping-pong) in ticks of 1/65536 s and the events in it |
| `anim_sheet_frame_rect(sheet, frame)` | a frame's texels: `[s0, s1) × [t0, t1)` |

Memory: the sheet's allocation (404 bytes for the placeholder, 408 bytes of heap with the allocator's header in ares) and the `AnimSheet` struct (44 bytes on the N64) in the owner's storage. Load time in ares: 0.4–0.7 ms per sheet, almost all of it the DFS opening and reading the file.

## The player

```c
AnimSprite p;                           // 32 bytes on the N64, owned by its user
anim_sprite_init(&p, &sheet);           // clip 0 from its start, speed 1, playing
anim_sprite_play_name(&p, "count");     // or anim_sprite_play(&p, clip_index)
...
int n = anim_sprite_update(&p, dt);     // every frame: events fired by this update
if (n && anim_sprite_fired(&p, EV_HALF)) { ... }
AnimRect r = anim_sprite_rect(&p);      // what to draw
```

| Function | Behaviour |
|---|---|
| `anim_sprite_init(p, sheet)` | clip 0 from its start at speed 1, playing; a NULL sheet plays an empty one. A sheet not loaded yet (a struct of zeros) plays as the empty one too, but the player keeps its pointer: `play()` after `anim_sheet_load()` into that struct plays the loaded clips |
| `anim_sprite_play(p, clip)`, `_play_name(p, name)` | the clip from its first entry (its last when the speed is negative), its time from the start; the next update reports that entry's events (also while paused). A clip that does not exist returns false and changes nothing. Always restarts, also the clip already playing |
| `anim_sprite_restart(p)` | the current clip again from its start |
| `anim_sprite_set_speed(p, speed)` | a scale on dt: 1 normal, 2 twice as fast, 0 frozen, negative backwards from where the playhead is. Turning round inside an entry keeps the time already played of it; a finished once-clip turned round plays back from its end (a door that opened closes). The value is judged by its bits, never by an FPU instruction (libdragon enables the Invalid and Overflow exceptions, and with `-ffinite-math-only` a `speed != speed` test may be folded away): NaN and denormal speeds are 0, −0 is 0, infinities and anything beyond ±`ANIM_MAX_SPEED` (2^20) are clamped to it, and the rate (\|speed\| × 2^32) is made by adding to the exponent |
| `anim_sprite_pause(p, on)` | no time passes while paused; `play()` keeps the pause |
| `anim_sprite_update(p, dt)` | advances `dt` × \|speed\| seconds; sets `fired` (the event ids fired, one bit each) and `fired_count` (how many, an id crossed twice counts twice, at most 255) and returns the count. `dt` ≤ 0: no time passes. `dt` must be finite, as the engine's is (a NaN `dt` passes no time on the host, but the console's FPU may trap on the multiply). One update advances at most 1,024 s of clip time. A player that cannot change (paused, finished, speed 0, or `dt` ≤ 0) with nothing pending returns at once from the inline part, keeping its flags: a particle whose once-clip finished pays that test and nothing more |
| `anim_sprite_frame(p)`, `_clip(p)`, `_finished(p)`, `_paused(p)`, `_speed(p)`, `_fired(p, id)` | the state |
| `anim_sprite_rect(p)` | the current frame's texels in the sheet, `[s0, s1) × [t0, t1)`, kept by the player (no division per draw) |

**Modes.** *Once*: plays to its last entry, which stays on screen for its full duration; then `finished` is set and the playhead stays on that frame. Backwards, it ends on its first entry. *Loop*: from the last entry to the first (backwards: from the first to the last). *Ping-pong*: forward to the last entry, then backwards over the inner entries to the first, and again: a pass of *n* entries is 0, 1, …, *n*−1, *n*−2, …, 1 (2*n* − 2 entries), each end shown once per pass. A ping-pong of one or two entries has nothing to turn at and plays like a loop.

**Events** fire when the playhead **enters** their entry, in either direction, never while it stays in one:

- a loop's events once per pass, also when one update skips several entries or wraps round (all the skipped entries' events fire, each once per pass crossed);
- an inner entry of a ping-pong twice per pass (there and back), its end entries once;
- a once-clip's events once, on the way to its end;
- the first entry's events when `play()` (or `init`) enters it, reported by the next update;
- nothing while frozen (speed 0) or paused, nothing after a once-clip finished.

What an update reports is a **mask and a count**: `fired` has one bit per event id that fired at least once, `fired_count` how many firings there were (saturating at 255; the return value is the exact count). The order of the events within one update and how often each id fired are not kept: a step that crosses `footstep` twice sets its bit once and counts 2. At 60 FPS with frames of 30 ms or more an update enters at most one entry, so this only matters for hitches and very fast clips.

A long step (a hitch, a fast-forward) costs at most two passes of work: once one pass is through, whole passes are counted by division, every event of each of them included. The host tests check every case above.

**The struct** (32 bytes on the N64, 16-byte aligned; 48 on a 64-bit host):

| Offset | Field | |
|---|---|---|
| 0 | `uint64_t remaining` | clip time left in the current entry, 2^-32 s, in the playing direction |
| 8 | `float rate` | \|speed\| × 2^32 |
| 12 | `uint16_t fired`, `uint8_t fired_count`, `uint8_t flags` | the last update's events; `ANIM_SPRITE_PAUSED` / `_FINISHED` / `_PENDING`. One word (`state`): the update clears them with one store |
| 16 | `const AnimSheet *sheet` | |
| 20 | `float speed` | as set |
| 24 | `uint8_t clip, pos, frame; int8_t dir` | the clip, the entry in it, its sheet frame, the way through the entries |
| 28 | `uint16_t s0, t0` | the frame's texel origin |

The first 16 bytes are all an update reads and writes while the frame does not change: **one D-cache line, as long as the player is 16-byte aligned**. The type is `aligned(16)`, which statics, struct fields and the stack honour; newlib's `malloc` aligns to 8 only, so **a heap array of players must come from `memalign(16, n * sizeof(AnimSprite))`** (Bench = Anim does; S7b's arrays of players must too). Unaligned, half the players straddle two lines and the measured cost moves with the heap's layout.

## Timing and determinism

Time is fixed point. A player keeps the time left in its current entry as an integer of 2^-32 s; an entry's duration is its ticks of 2^-16 s shifted up by 16. Each update converts `dt × |speed|` (one float multiply) into 2^-32 s:

- a float times 2^32 is exact, and a float of 2^23 or more is a whole number, so every `dt × |speed|` from 2^-9 s (**2 ms**) up converts **without rounding**: the player's time is exactly the sum of the floats it was given;
- `dt` and two steps of `dt / 2` are the same float sum, so 60 FPS (1/60 s), 30 FPS (2/60 s) and uneven steps of one and two vblanks reach **the same entry with the same time left, bit for bit**, at every moment they share, and fire the same events in the same updates' sum. The host test plays 14 clip and speed combinations for two minutes at the three step patterns of D39 (`test_physics.c`): 1/60 s, 1/30 s, and NTSC vblanks of 1/59.826 s one, two, or one-and-two at a time, and compares the state at every common vblank: identical. It also counts the events each run fired against the number the clip defines (from its entries' start times, without the player's code): equal;
- below 2 ms (speed 0.1 at 60 FPS: 1.7 ms) the conversion truncates to the unit (2^-32 s, 0.23 ns): still deterministic, but 60 and 30 FPS then differ by up to one unit per frame;
- the conversion is integer arithmetic on the float's bits (`anim_time_units()`), not an FPU conversion: with libdragon's `-ffast-math` GCC ran `trunc.l.s` ahead of the range check that guarded it, and the VR4300 traps on converting NaN, infinity or an overflow. One unsigned compare of the bits takes 0 < x < 2^42: zero, negative values, NaN and infinities fall outside.

The common case (the frame does not change) is inline in the header: a multiply, the range compare, the conversion, a 64-bit compare and subtract, one store (about 25 instructions in the benchmark's loop, no FPU conversion and no division). A frame change goes out of line (`anim_sprite_advance()`, ~1.1 KB): the entries crossed, their events, and the frame's place in the grid by a multiply with the sheet's `column_recip` (2^24 / columns + 1, exact for every frame below 256 in every grid up to 1,024 columns; the host test checks all of them) instead of a 37-cycle division.

## What S7b reads

Per sprite and frame: `anim_sprite_rect(&p)` (`s0, t0, s1, t1`, exclusive ends), and per sheet: `anim_sheet_sprite_path()` (load it with `sprite_load()`), `sheet.format` (a `tex_format_t`, checked against the sprite: `bench_anim.c` asserts that the `ANIM_FMT_*` values equal libdragon's), `frame_w` / `frame_h`. Upload one frame with `rdpq_tex_upload_sub(TILE0, &surface, &parms, r.s0, r.t0, r.s1, r.t1)` after the palette (`rdpq_tex_upload_tlut()` for CI4): the tool has checked that a frame fits TMEM on its own with the palette's half free, and a 4-bit sheet's frames start at even texels. The quad is then drawn with the sheet's own texture coordinates, `s0..s1 × t0..t1` (`rdpq_tex_upload_sub()` keeps them; a `surface_make_sub()` of the frame would start at 0, 0 but needs the frame's first byte 8-byte aligned, which a CI4 frame narrower than 16 texels does not give). Frames of one sheet share a palette; an empty sheet's rectangle is zero-size (draw nothing).

What a renderer still has to do itself, because S7a leaves it out:

- **Load the sheet's sprite** (`sprite_load(anim_sheet_sprite_path(&sheet))`, after a `stat()`: `sprite_load()` asserts on a missing file), keep it as long as the sheet, free it after the RDP is done with it (`engine_call_after_rdp()`), and **check its format and size against the sheet** (`sprite_get_format()` == `sheet.format`, width == columns × frame_w, height == rows × frame_h): the `.anim` names the sprite but does not hold it. `log_sheets()` in `bench_anim.c` does exactly this check.
- **Hold players in 16-byte aligned storage** (`memalign(16, ...)` for heap arrays), and update each once per frame in the scene's `on_update`, never in draw code.
- **Particles**: there is no stateless "frame at age t" yet; a particle that wants its own animation holds an `AnimSprite` (32 bytes) and updates it, or the renderer computes a frame from the particle's age itself. A finished once-clip costs only the inline test per update.
- **Events** arrive as the mask and count of the last update: act on them right after the update that returned them.

## Bench = Anim

`make BENCH=1 BENCH_KIND=ANIM` (or Debug → Bench = Anim): the player on the console, updated and **not drawn**, six steps of 5 s (param = variant × 1000 + players). Each step loads `rom:/anim/flipbook.anim` (timed) and plays 0, 16, 64 or 128 players: player *i* plays `count` (loop), `bounce` (ping-pong) or `countdown` (loop, backwards through the sheet) by *i* % 3, at speed 1, 2, 0.5, −1 or 1.5 by *i* % 5, started at warm-up frame *i* % 48. Time is frame-locked (dt = 1/60 per frame, like the camera path), so a run repeats exactly. Variant 1 updates 128 players twice per frame with dt/2 and times the second pass on its own (`warm_us`: the same work with the code and the players in the caches; two halves of dt land exactly where one dt does, so the events are those of variant 0). Variant 2 plays the once-clip `fill` at speed 1 on 128 players started at warm-up frames 0–7, all finished before the measured frames: what a finished animation costs per frame (the `finished` column counts them; their events are 0). The players are one `memalign(16, ...)` array, so each player's 16 update bytes are one D-cache line.

Rows (debug ROMs):

| Row | Contents |
|---|---|
| `BENCH_ANIM_SHEET` | once per run, every `rom:/anim/*.anim`: status, bytes, load µs, frame size, frames, clips, events, format; its sprite (`ok`, `mismatch`, `missing`), the sprite's format and size, the alpha bits of its first 16 palette entries (`0xfffe`: entry 0 transparent) and the entries in hex (RGBA 5551) |
| `BENCH_ANIM` | per step: variant, players, load status, file bytes, load µs, heap bytes, `sizeof(AnimSprite)`, the update loop's µs per frame, per player, worst frame; `warm_us` and per player (variant 1); the events fired over the measured frames, **`events_expected`** (counted from the clips' entries, independently of the player), events per second of animation time, the rate the clips define (looping clips; 0 in variant 2), **`match`** (`yes` when the events equal the expected count exactly), and `finished` (players whose once-clip ended) |

On the Analogue 3D (2026-12-03, 3Dos 1.7.0 Unleashed+, debug ROM): 0.92 µs per player at 128 players (the target was 1), 0.98 at 64, 1.59 at 16; the warm half 0.50 µs; a finished player 0.37 µs; the events fired equal the defined count in every step ([BENCHMARKS.md](BENCHMARKS.md), "S7a"). The same run in ares, for the ratio:

| Players | Update µs / frame | µs per player | Events (expected) | Events / s (defined) |
|---|---|---|---|---|
| 0 | 0.0 | – | 0 (0) | 0 |
| 16 | 35.1 | 2.19 | 200 (200) | 50.0 (50.0) |
| 64 | 91.3 | 1.43 | 820 (820) | 205.0 (205.0) |
| 128 | 211.2 | 1.65 | 1,644 (1,644) | 411.0 (411.0) |
| 128, two halves | 163.8 (first half) | 1.28; warm 0.84 | 1,644 (1,644) | 411.0 (411.0) |
| 128, once-clips finished | 99.1 | 0.77 | 0 (0) | – (128 finished) |

`match` is `yes` in every step. Aligning the players to 16 bytes (`memalign`) took the 128-player step from 2.14 to 1.65 µs per player in ares. The target is 1 µs per player per update on the Analogue 3D. In ares the cold update is 1.4–2.2 µs, the warm one 0.84 µs and a finished player 0.77 µs: most of the cold cost is the player's cache line (one 16-byte line per player, which the rest of the frame evicts; a finished player pays nearly only that) and the out-of-line code being fetched once per frame (it weighs most at 16 players). Cold per-frame code ran about 1.7 times faster on the console than in ares in earlier stages ([LIGHT_ANIM.md](LIGHT_ANIM.md#cost)), which predicted about 1.0–1.25 µs; the console measured 0.92 (1.8 times faster than ares at 128 players, 1.4 times at 16).

## Host tests

`tests/host/test_anim.c` loads sheets built by the real tool (the host Makefile builds `assets/anim/flipbook.json` and the fixtures `tests/host/data/test_anim_*.json` into `tests/host/build/anim/`): `test_anim_grid` cuts the placeholder's image into 32 frames of 16×16 with 16 event ids and a clip of 64 entries, `test_anim_big` into two 64×64 frames (CI4 at TMEM's 2 KB, one event: the name table's padding). They cover the sheet's fields and lookups, the frame rectangles and the reciprocal, the player's modes, events (skips, wraps, whole passes, ping-pong turns, backwards, speed 0, pause, play while paused, a sheet freed under a player), clip switching, the three step patterns, the event counts against the clips' definition, every corruption of the loader's table on the placeholder (each leaves the sheet empty) and truncation at every section boundary.

## Limits

| Limit (`anim_sprite.h`) | Value | Why |
|---|---|---|
| `ANIM_MAX_FRAMES` | 64 | frames per sheet (the format holds 255) |
| `ANIM_MAX_CLIPS` | 16 | clips per sheet |
| `ANIM_MAX_CLIP_FRAMES` | 64 | entries per clip (positions are bytes) |
| `ANIM_MAX_EVENTS` | 8 | events per clip |
| `ANIM_MAX_EVENT_IDS` | 16 | event names per sheet: `fired` and an entry's event mask have 16 bits |
| `ANIM_NAME_MAX` | 32 | bytes of a name with its NUL |
| `ANIM_MAX_SHEET_SIDE` | 1,024 | sheet width and height in texels (RDP tile coordinates) |
| `ANIM_MAX_DURATION_S` | 60 | the longest frame, in s (durations are ticks of 1/65536 s, `ANIM_TICKS_PER_SECOND`); the tool reads it too |
| `ANIM_MAX_SPEED` | 2^20 | speeds are clamped to ± this |
| one update | 1,024 s of clip time | |

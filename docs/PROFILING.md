# Profiling

Tools for answering "where does the frame go?" on the Analogue 3D and in ares. Numbers and the benchmark baseline are in [BENCHMARKS.md](BENCHMARKS.md); logging and validation in [DEBUGGING.md](DEBUGGING.md).

## At a glance

| Tool | Where | What it measures | Cost |
|---|---|---|---|
| HUD `FPS … CPU x.x ms` | demo HUD | frame rate and average CPU work per frame | — |
| Overlay pages | D-Up / Debug → Overlay | stats, per-phase CPU, memory, frame time and presented frames, RDP load, input (pads, players, read timing, lag) | cached text since S5.2 (~0.6 ms in ares; was 2.3–4.2 ms on the A3D), 0 when off |
| CSV dump | D-Down / Debug → Dump CSV | STATS, PROF_AVG/PEAK, RDP, RSP, FT, FTP, MEM rows over the debug log, ~2 s (120 menu-closed frames) after the request | one-off |
| Benchmark scene | Debug → Scene = Benchmark, or a `BENCH=1` ROM | stress run (28 steps for All); per step a BENCH, BENCH_PRESENT, BENCH_PROF (profiler on), BENCH_RSPSTATE and BENCH_INPUT row | — |
| `tools/bench_compare.py` | host or container | regression check between two benchmark runs; `--prof <slots>` adds BENCH_PROF slots per step | — |
| `tools/bench_slots.py` | host or container | every BENCH_PROF slot of every step, new minus baseline: where a CPU change sits | — |

All modules are in `src/debug/`.

## CPU profiler (`profiler.c/h`)

The engine times named scopes with the CPU tick counter (libdragon's `profile.h` only reports through `profile_dump()`, so it cannot feed the overlay):

```c
PROF_BEGIN(PROF_FLOOR);
floor_draw(scene_view_camera(), scene_view_light());
PROF_END(PROF_FLOOR);
```

- Scopes compile out in release (`ENGINE_PROFILE=0`) and are skipped at runtime when Debug → Profiler is Off. Overhead measured on the A3D: ~0.1 ms per frame.
- A slot can be entered many times per frame (once per mesh); time and calls accumulate. Nested slots are timed separately, so a parent includes its children.
- Values: exponential moving average over ~32 frames (`avg_us`), last frame (`last_us`), and peak since boot or Reset Peaks (`peak_us`).
- `frame` and the three waits (`wait_display`, `pace`, `wait_input`) are always measured. **CPU work = frame − wait_display − pace − wait_input** (the HUD's CPU value). The 30 FPS wait is inside `wait_display` (S6.2).

Slots and nesting:

```
frame                 loop top to loop top (wall time)
  wait_display        blocked in display_get() for a free framebuffer = idle headroom
  pace                low-latency pacing: waiting for the last frame to reach the screen (idle; S9, ENGINE.md)
  wait_input          waiting for the vblank's controller read (idle; S9, input.h INPUT_SYNC_AUTO / FRESH)
  input               input_poll(): the pads sampled and mapped to every player's actions
  update              scene_manager_update
    physics (step + body sync) / particle_upd / scene_sys (camera, collider sync, collision)
  draw                scene_manager_draw
    sky / floor / shadows / objects / particle_draw / hud / menu / dialog
      objects > mesh_cull / mesh_light / mesh_tris
  overlay             debug overlay page
  audio               snd_update, at the sound poll point (default: right after display_get; AUDIO.md)
  rsp_wait            the CPU spinning on the RSP: full command buffers, the audio mix's sync (S10)
    audio_wait        the part of rsp_wait inside snd_update() (Phase 3 S2)
```

`rsp_wait` is not a scope: `profiler_frame_end()` reads libdragon's own time accounting (`acct_get_ticks(ACCT_CAT_RSPQ)`, every spin-wait in `rspq` and the mixer) once per frame. The time is already inside the slots where the waits happen (`audio` for the mix, `draw` for full command buffers), so it is a breakdown, not an addition. `audio_wait` is the same count taken across `snd_update()` alone. Both are in the CSV rows and `BENCH_PROF` (`rsp_wait_us`, `audio_wait_us`), not on the overlay page. libdragon does not account interrupt time on hardware. With the frame queue and the asynchronous mix (Phase 3 S2, [ENGINE.md](ENGINE.md)) both read 0 in every step of the S2 and S3 captures (All, Mesh, Audio, UI); a value above 0 means something waits for the RSP again.

`sky` and `objects` are timed in `scene_draw()` (the sky is the frame's background there; the benchmark times its own object loop); `floor`, `shadows`, `particle_draw`, `hud` and `menu` in the scene callbacks; the `mesh_*` slots inside `mesh_draw()`. `dialog` is the text box, both its update (inside `update`) and its draw, so it is listed under `draw` but also counts time from `update`; it is in the CSV rows and `BENCH_PROF`, not on the overlay page.

To add a scope: add a slot to `ProfSlot` in `profiler.h` and its name/depth to `slot_info` in `profiler.c`, then wrap the code. `PROF_BEGIN` declares a variable, so use a slot at most once per C scope. A new slot appears in the PROF CSV rows automatically, but on the Profiler overlay page only when it is added to `all_rows[]` in `page_profiler()` (`overlay.c`), and in `BENCH_PROF` only when it is appended there. Step-by-step: [EXTENDING.md](EXTENDING.md).

## Unified stats (`stats.c/h`)

Per-frame counters written with `STATS_INC(field)`, `STATS_ADD(field, n)` and `STATS_SET(field, v)`; `stats_get()` returns the last complete frame. Kept in release builds. A new counter needs a field in `EngineStats`, a column appended to the end of the `STATS_HDR` / `STATS` rows in `stats.c` (existing column positions stay stable), and optionally a line on the Stats overlay page ([EXTENDING.md](EXTENDING.md)). The CSV header shortens a few names (`rej_near`, `rej_guard`, `mesh_culled`, `groups_culled`, `tex_bytes`, `tris_backface`); its last columns, appended since Phase 1, are `tris_backface`, `snd_voices`, `snd_buffers`, `ui_renders`, `ui_blits` and `snd_starved`. Glossary:

| Counter | Meaning |
|---|---|
| `tris_mesh / floor / shadow / particle / ui` | triangles submitted to the RDP, by source |
| `tris_rejected_near / guard` | mesh triangles dropped at the near plane / guard band |
| `mesh_draws`, `mesh_culled_frustum` | `mesh_draw()` calls and those rejected by the bounding-sphere test |
| `groups_drawn`, `groups_culled_backface` | face groups submitted / skipped as back-facing |
| `tris_culled_backface` | curved-group triangles skipped by the per-triangle winding test (CSV column `tris_backface`) |
| `mode_changes` | `rdpq_set_mode_standard()` in `mesh_draw` |
| `tex_uploads`, `tex_upload_bytes` | texture loads issued (only for groups that survive culling, and since Phase 3 S6 only for textures that are not resident in TMEM) |
| `tex_hits`, `tex_misses` | texture binds the TMEM owner answered without a load, and with one (Phase 3 S6, [TEXTURES.md](TEXTURES.md)) |
| `fill_rects` | fill rectangles (sky, benchmark layers) |
| `particles_alive / drawn` | particle pool usage |
| `colliders`, `collision_pairs`, `raycasts` | collision world size, overlapping pairs, raycasts this frame |
| `physics_bodies`, `physics_steps` | active bodies, fixed steps run this frame |
| `ui_renders`, `ui_blits` | UI text slots rendered this frame (cached layers: only what changed) and cached layers drawn ([UI.md](UI.md)) |
| `snd_voices`, `snd_buffers` | sound-effect voices playing; audio buffers mixed this frame (about 0.7 on average at 60 FPS: the ring's 512-sample buffers at 22,050 Hz are used up about 43 times a second; 2 after a long frame) |
| `snd_starved` | polls that found the AI queue empty: an audible gap (AUDIO.md) |

## Memory (`memstats.c/h`)

RDRAM size and Expansion Pak flag, heap total/used/peak (`sys_get_heap_stats`), **heap delta** since boot or Reset Peaks (leak indicator: Reset Scene ×N should return to 0; Debug → Reset Soak automates the check; a step of about 4 KB that comes once and does not repeat is a sound voice playing for the first time: libdragon's mixer allocates each channel's sample ring then and keeps it, [LIBDRAGON_FINDINGS.md](LIBDRAGON_FINDINGS.md)), framebuffer and Z-buffer sizes, and the **stack high-water mark**: the 64 KiB stack at the top of RDRAM is painted at startup (interrupts disabled) and scanned every 30 frames.

## Frame time (`frametime.c/h`)

A 256-frame ring of loop time and CPU time: fps, average/min/max, p99, 1 % low (1000 / mean of the slowest 1 % of frames), CPU average/max, frames whose CPU work exceeded the budget by 10 %, and a 24-bucket histogram (1.5 ms per bucket). Pure C, unit-tested on the host.

With triple buffering the loop is paced by framebuffer availability, not vsync, so loop times alternate short/long (≈12.5 / 21 ms) at a steady 60 FPS (defect D19). Judge load by CPU time and fps, not by individual loop times.

**Presented frames** (S6.2) measure what the player sees instead: the engine's vblank handler records how many vblanks each frame stayed on screen (a 256-present ring). "Late" counts frames shown longer than the target interval (1 vblank at 60 FPS, 2 at 30), each a visible hitch. A flip that happens after the VI started scanning the picture is "torn" (the handler reads the current half-line; D18). The Frame page shows "Late N torn T of M" (yellow when either is above 0) and the 1 / 2 / 3+ vblank counts; `FTP` and `BENCH_PRESENT` rows end with `torn` and `torn_worst_halfline`.

**Boot log** (S6.2, D32): for the first 20 s after boot, debug builds print one `BOOT` row per second (averages of frame, wait_display, update, draw, audio and RDP busy, in ms). On the A3D the first ~7.5 s after every reset run ~35–47 % slower (HARDWARE.md): measure after that.

## RDP load (hardware counters)

The RDP's cycle counters `DP_CLOCK`, `DP_BUSY`, `DP_PIPE_BUSY` and `DP_TMEM_BUSY` are read and reset once per loop and scaled by the measured counter rate. **On the Analogue 3D they tick at 93.75 MHz** (1.5× the 62.5 MHz RCP clock), so the code scales by the measured clock rather than assuming a frequency.

- **busy**: cycles the RDP had commands to process. Close to the frame time means RDP-bound.
- **pipe**: cycles the pixel pipeline was active (fill work).
- **tmem**: cycles spent loading TMEM.

Shown on the overlay's RSP page and in `RDP` CSV rows. Result so far: the demo is **CPU-bound**. RDP busy is 5–7 ms of 16.7, and pipe is only ~30 % of busy.

## libdragon's RSP profiler (blocked)

libdragon can also time each RSP microcode overlay (`rspq_profile.h`), but only when built with `RSPQ_PROFILE=1`, a hard `#define` in `libdragon/include/rspq_constants.h`. It cannot be used with this engine yet:

- At the original pin (`10f3bd43e`) the core `rsp_rdpq` microcode (and H.264) overflowed the RSP's 4 KB IMEM by 96 bytes.
- At the current pin (`39d0d6096`, Phase 2 S4b) `rsp_rdpq` fits, but the audio mixer's microcode overflows its DMEM data region by 8 bytes, and the mixer cannot be left out.

`tools/rspq_profile.ps1` and `tools/patches/rspq_profile.patch` were written for the original pin; the patch no longer applies. A retry needs another libdragon upgrade, and the plan of 2026-12-04 has one only if Tiny3D requires it (stage U1, [ROADMAP_v2.md](ROADMAP_v2.md) §8.2). Until then RDP load comes from the hardware counters (RDP rows) and CPU time from the profiler above; the engine does not measure RSP time.

**What is planned instead** (Phase 4 stage T2, ROADMAP_v2 §8.3; not built): RSP time per frame without libdragon's profiler. A syncpoint is queued before each recorded frame runs, and an SP interrupt handler takes timestamps, giving the RSP's span for the frame; a status sampler at about 4 kHz is to be a benchmark-only option. T2's acceptance asks the instrument to cost at most 0.05 ms; it is to give the third of the three clocks (CPU, RSP, RDP) that Phase 4's stages are judged on (§8.4).

When it works, the RSP page adds per-overlay RSP time and "Wait RDP" / "Wait CPU" (RSP blocked on the RDP, or starved by the CPU). Never commit the submodule while the patch is applied.

## CSV rows

All rows go through `debugf()` (debug builds), so the same capture works over `sc64deployer debug` and ares. The STATS, PROF, FT, FTP and MEM headers are printed once per boot, before the first dump; the BENCH headers at the start of every benchmark run (column lists and their order: [EXTENDING.md](EXTENDING.md#add-a-benchmark-kind)):

```
STATS_HDR / STATS,<frame>,...            CSV dump: stats counters (stats.c)
PROF_HDR / PROF_AVG / PROF_PEAK          CSV dump: per-slot µs, averages and peaks (profiler.c)
RDP,<frame>,counter_mhz=...,busy_us=...  CSV dump: RDP counters (profiler.c)
RSP,<frame>,...                          CSV dump: RSP profile, "unavailable" unless RSPQ_PROFILE (profiler.c)
FT_HDR / FT,<frame>,count,fps,...        CSV dump: frame-time window + histogram (frametime.c)
FTP_HDR / FTP,<frame>,presents,vb1,...   CSV dump: presented frames: vblanks per frame, late, torn, input lag (frametime.c)
MEM_HDR / MEM,<frame>,rdram,...          CSV dump: memory (memstats.c)
BOOT_HDR / BOOT,<sec>,frames,...         per-second averages for the first 20 s after boot (engine.c)
BENCH_SETTLE,start / done                boot-to-benchmark run waiting out the slow start after reset (D32)
BENCH_META                               the run: build, date, RDRAM, kind, steps, heap_pad, layout_pad (benchmark_scene.c)
BENCH_HDR / BENCH,...                    per step: frames, fps, CPU, RDP busy, tris, uploads, heap (BENCHMARKS.md)
BENCH_PRESENT_HDR / BENCH_PRESENT,...    per step: presented frames: vblanks 1/2/3/4+, late, average, torn, worst torn half-line, input lag
BENCH_PROF_HDR / BENCH_PROF,...          per step: CPU breakdown, µs per slot (profiler on)
BENCH_ASSET_HDR / BENCH_ASSET,...        per step of Bench = Assets: the mesh (file bytes, load status and µs, heap, counts, block size and colours); BENCH_ASSET_LIST once, BENCH_ASSET_TEX per texture request (Phase 3 S4, VIEWER.md)
VIEWER_HDR / VIEWER,...                  the mesh viewer: one row per selection; VIEWER_DRAW (frames shown, average draw µs) when a mesh is left; VIEWER_TEX per texture request
BENCH_RSPSTATE_HDR / BENCH_RSPSTATE,...  per step: the RSP and RDP state at each sound poll (RSP running, RDP busy, RDP commands pending) and the step's audio gaps (Phase 3 S2)
BENCH_INPUT_HDR / BENCH_INPUT,...        per step: input sync and pacing, fresh reads, read and wait times, timeouts, auto skips (input.h)
BENCH_LAYOUT,...                         once per run: render stack, pillar geometry, its Mesh struct and draw header, one row per Layout copy (D26); RDRAM buffers: command queue, RDP buffers, Z-buffer, framebuffers (D37)
BENCH_RDPLOG,<kind>,<index>,<param>      make BENCH_RDPLOG=1: a step's RDP capture follows (RDPLOG_BEGIN..END; DEBUGGING.md)
BENCH,END / BENCH,ABORTED                end of a benchmark run (one kind)
BENCH_PLAYLIST,END                       end of a boot-benchmark ROM, after its last kind: kinds started, planned, their names
SOAK,... / SWEEP,...                     Reset Soak and Menu Sweep (testbed.c, DEBUGGING.md)
BALL,rest,fps=...,t=...,bounces=...      the demo's ball: launch to rest, once per launch (demo_scene.c, PHYSICS.md)
TOUR,<step>,<name>,<seconds>             make TOUR=1: each state of the screenshot tour as it begins (demo_tour.c, DEBUGGING.md)
TOUR_HEAP,<step>,<name>,<bytes>          make TOUR=1: the heap in use as that state ends (the Legacy scene after init: the first row)
RDPLOG_BEGIN ... RDPLOG_END              RDP command capture (rdp_debug.c, DEBUGGING.md)
```

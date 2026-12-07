# Benchmarks

Measured performance of the engine on real hardware and in ares. Every feature that changes performance adds a row here (ROADMAP_v2 principle 6: measure before and after). Comparable numbers come from the benchmark scene ([Benchmark scene](#benchmark-scene-p18)); demo-view measurements come from Dump CSV rows (below).

## How to capture

1. Build and upload the debug ROM: `libdragon make`, `sc64deployer upload engine-debug.z64`.
2. Start the capture: `tools\usb_capture.ps1 start build\capture.log` (Windows; it runs `sc64deployer debug` detached, `tools\usb_capture.ps1 stop` ends it), or `sc64deployer debug | Tee-Object capture.log` in a second terminal (Windows PowerShell 5.1 writes that file as UTF-16, which the Python tools in `tools/` read).
3. Reset the console, set up the view, then press **D-Down** (or Start → Debug → Dump CSV). The dump is written 120 frames (~2 s) later, once the ~32-frame averages have settled without the menu; keep the view steady until it appears.
4. Each dump writes one `STATS` row, `PROF_AVG` / `PROF_PEAK` rows (microseconds), and `RDP`, `RSP`, `FT`, `FTP` and `MEM` rows ([PROFILING.md](PROFILING.md)). Column names are in the `*_HDR` lines printed with the first dump.

Definitions:
- **frame** = wall time per loop iteration (16.7 ms at 60 FPS).
- **wait_display** = time blocked in `display_get()` for a free framebuffer: idle headroom.
- **CPU** = frame − wait_display − pace − wait_input: CPU work per frame (the HUD's `CPU:` value; `pace` and `wait_input` are the other two idle waits).
- **avg** = exponential moving average over ~32 frames; **peak** = maximum since boot or Reset Peaks.
- Slot hierarchy: `frame` ⊃ wait_display, pace, wait_input, input, update, draw, overlay, audio, rsp_wait; `update` ⊃ physics, particle_upd, scene_sys; `draw` ⊃ sky, floor, shadows, objects, particle_draw, hud, menu, dialog; `objects` ⊃ mesh_cull, mesh_light, mesh_tris; `rsp_wait` ⊃ audio_wait. `rsp_wait` is libdragon's count of CPU time spent waiting for the RSP, already included in the slots where the waits happen; `dialog` also counts the text box's update (PROFILING.md).

## Environment

| Item | Value |
|---|---|
| Hardware | Analogue 3D (HDMI, 60 Hz 4K TV) via SummerCart64 fw v2.20.2 |
| Emulator | ares v148 (Homebrew Mode) |
| Toolchain | libdragon `10f3bd43e` (preview, 2026-02-27) at P1; `39d0d6096` (2026-09-15) since Phase 2 S4b; GCC 16.2.0 |
| Debug ROM | 360,448 bytes (2026-09-23, P1.1) |
| Release ROM | 327,680 bytes |

## Baseline — CPU profile, demo scene (2026-09-23, commit after P1.3, debug build, Analogue 3D)

Default demo settings (no fog, no sky, no shadows, point lights off), camera at the start position. 252 triangles (floor 200, meshes 52), 6 texture uploads, 8 mesh draws, 19 face groups back-face culled.

| Phase | Validator off: avg ms | Validator on: avg ms |
|---|---|---|
| frame (wall) | 16.6 | 16.9–17.4 |
| wait_display (idle) | 8.6 | 3.9–4.2 |
| **CPU work** | **8.0** | **12.7–13.2** |
| update | 0.33 | 0.6–0.8 |
| — input / physics / particles / scene_sys | 0.05 / 0.02 / 0.02 / 0.17 | 0.2 / 0.03 / 0.06 / 0.2 |
| draw | 6.0 | 8.3–11.2 |
| — floor | 2.79 | 2.2–3.8 |
| — objects | 2.01 | 1.6–2.0 |
| — of which mesh triangle loop | 1.08 | 0.9–1.1 |
| — of which culling + lighting | 0.12 | 0.10 |
| — hud (6 text lines) | 1.13 | 4.0–5.2 |
| — sky / shadows | 0 / 0 (disabled) | 0 / 0 |
| audio (`snd_update`) | 1.30 (peak 6.7) | 0.65–0.78 |

Other measurements from the same session:

| Case | CPU ms | Notes |
|---|---|---|
| Particle burst (B), validator off | ~10.4 | 60–76 particles alive, 106–152 particle triangles; particles cost ≈2.3 ms |
| Particle burst, validator on | ~16.0 | wait_display 0.6–1.0 ms: at the edge of the frame budget |
| Menu open, validator on | 19 (user reading) | `menu` peak 6.1–9.0 ms in one frame → frame overruns → D18 flicker |
| Profiler off vs on (quiet view) | 7.9 vs 8.0 | profiler overhead ≈ 0.1 ms (P1.3 acceptance: ≤ 0.1 ms) |
| Peaks seen once after starting the validator | frame 118 ms, floor 99 ms | one-off stall; to be characterised with the frame-time histogram (P1.5) |

Takeaways for later phases:
- The **floor** (2.8 ms for 200 flat triangles) is the most expensive CPU item. Candidate fixes: vertex cache (P3.1), fewer or larger tiles, or a textured floor.
- **Text** is expensive: 1.1 ms for six HUD lines, and the menu costs several ms in a single frame. Text caching or fewer `rdpq_font_style` calls belong in Phase 2 (they are the root of D18's overrun).
- **Audio** averages 1.3 ms with 6.7 ms peaks on the CPU; worth a look when music is replaced by XM (P2 / audio work).

## Memory and frame pacing (2026-09-23, P1.4 / P1.5, debug build, Analogue 3D)

| Measurement | Value |
|---|---|
| RDRAM | 8,388,608 bytes: the Analogue 3D reports an Expansion Pak |
| Heap available to malloc | 7,860,744 bytes |
| Heap in use, demo scene after boot | 913,544 bytes |
| Heap after 5× Reset Scene | 1,014,432 bytes: **+101,616 B, ≈ 20 KB leaked per reset** (defect D1) |
| Framebuffers (3 × 320×240×16-bit) / Z-buffer | 460,800 / 153,600 bytes |
| Stack high-water mark | 3,096 bytes of 65,536 (4,520 with the RDP validator on) |

Frame-time window (256 frames), columns `FT`:

| Case | fps | CPU avg / max ms | Loop time histogram (1.5 ms buckets) |
|---|---|---|---|
| Quiet view | 60.1 | 7.3 / 11.7 | bimodal: 103 frames at 12–13.5 ms, 90 at 19.5–21 ms (avg 16.65) |
| After 5 resets | 60.0 | 11.4 / 26.5 | reload frames up to 26.5 ms |
| Menu open + RDP validator | 52.4 | 18.7 / 23.7 | CPU over budget in most frames (D18) |

Notes:
- The bimodal loop time at a steady 60 FPS is triple-buffer pacing: the loop waits for a free framebuffer, not for vsync, so iterations alternate short and long. Use `fps` and CPU time to judge load; the jitter itself is tracked as defect D19 because `dt` inherits it.
- `over_budget` counts frames whose CPU work exceeds the budget by 10 % (changed after this run; the first run counted wall time and flagged 102 of 256 healthy frames).

## Debug overlay cost (2026-09-23, P1.6, debug build, Analogue 3D)

Overlay pages drawn over the demo in a quiet view (demo HUD also on). `overlay` = PROF_OVERLAY average.

| Implementation | Profiler page | Stats | Memory | Frame | RSP (4 lines) | Off |
|---|---|---|---|---|---|---|
| One `text_draw` per line | 5.4–5.9 ms | 4.3 | 4.5 | 4.3 | — | 0.0 |
| One multi-line paragraph per page (`^xx` styles) | 4.5 | 4.6 | 4.0–4.2 | 4.1–4.4 | 2.9 | 0.02 |
| Paragraph built at 4 Hz, rendered every frame | 4.1 | 4.2 | 3.7–3.9 | 3.0–3.8 | 2.3–2.9 | 0.04 |

Findings:
- Text costs roughly 15–20 µs per glyph on the A3D with the builtin outlined debug font, and **most of it is not layout**: caching the built paragraph saved only ~0.4 ms. The cost is in issuing the glyphs (texture-rectangle commands and atlas loads), so the CPU is probably stalling on a full RSP command queue while the RDP draws. P1.7 (RSP/RDP profiling) is needed to separate CPU from RDP time.
- The same cost explains the demo HUD (1.1 ms for 6 lines) and the menu (D18). Candidate Phase 2 fixes: a non-outlined font for dense debug text, fewer glyphs, drawing the overlay at a lower rate into a cached surface, or blitting pre-rendered static labels.
- With a page up the demo still holds 60 FPS (CPU 10–11 ms); Overlay Off costs nothing.

## RDP load from hardware counters (2026-09-23, P1.7, debug build, Analogue 3D)

The RSP page reads the RDP's cycle counters (`DP_CLOCK`, `DP_BUSY`, `DP_PIPE_BUSY`, `DP_TMEM_BUSY`) every loop and scales them by the measured counter rate. **On the Analogue 3D the counters tick at 93.75 MHz** (1.5× the 62.5 MHz RCP clock); percentages are rate-independent. `RDP` rows in the CSV dump.

| Case | CPU ms | RDP busy ms | RDP pipe ms | TMEM ms | RDP busy % |
|---|---|---|---|---|---|
| Quiet view, overlay off | 8.8 | 5.4 | 1.7 | 0.10 | 32 |
| Profiler page up | 11.6 | 7.2 | 2.2 | 0.11 | 44 |
| RSP page up | 11.0 | 6.3 | 1.9 | 0.11 | 38 |
| Particle burst (39 alive, 387 tris) + RSP page | 14.7 | 6.9 | 2.0 | 0.11 | 41 |
| Menu open (then closed) + RSP page | 13.3 | 6.9 | 2.2 | 0.16 | 42 |

Findings:
- **The engine is CPU-bound, not RDP-bound.** RDP busy never exceeds ~7 ms of the 16.7 ms frame; CPU work is what approaches the budget. Phase 2/3 optimisation should target CPU: text issue (overlay +4 ms CPU vs +1.8 ms RDP), the floor, particles.
- `pipe` (pixel pipeline active) is only ~30 % of `busy`: most RDP busy time is command/memory overhead rather than filling pixels, so fill rate has lots of headroom.
- TMEM loading is negligible (~0.1 ms) at the demo's 6 uploads per frame.

## Benchmark scene (P1.8)

### Running it

1. Build and upload the **debug** ROM (`engine-debug.z64`). Release builds compile `debugf` out, so they print no CSV. Both variants are `-O2`; the debug build adds asserts and profiler scopes, measured at ~0.1 ms, so its numbers stand for release.
2. Start the capture: `tools\usb_capture.ps1 start build\capture.log`, or `sc64deployer debug | Tee-Object build\capture.log` (the SC64 must not be busy with another `debug` session). Stop it only once the run has printed `BENCH,END`.
3. Reset the console, then Start → **Debug** → **Bench** (All or one test) → **Scene = Benchmark** → A. The scene fades in, runs every step (60 warm-up + 240 measured frames each, fixed camera path), and fades back to the scene the game boots into (the valley; the Showcase in a `T3D=0` build). Start aborts.
4. For unattended runs, `libdragon make BENCH=1` builds a ROM that boots straight into "All" (or into one kind with `BENCH_KIND=<kind>`, e.g. `AUDIO`, or into several, one after another after one reset, with `BENCH_KIND="ALL MESH"`): `engine-debug-bench.z64`, built in its own directory (`build/debug-bench/`), so the normal build and ROM are untouched and no clean is needed. **Since 2026-12-06 (stage V1) the demo builds with Tiny3D by default, the benchmark ROMs too**: against the build without it (`T3D=0`) their pinned code and data are where they were, but they link the valley and the module, so most cold code and data moved (`tools/layout_twin.py` in CI: 3,028 of 3,365 symbols at another address). Measured on the console on 2026-12-06: the demo built with Tiny3D ran Bench = All, Audio and UI (52 steps) within −0.5 to +1.2 % of the plain anchor of the same sitting ("Phase 4 · X1, M1 and H1", below). So an anchor and the ROM compared with it are built with the same switch, and a record or anchor from before that date is the plain demo: compare it with `make BENCH=1 T3D=0` (`engine-debug-bench-plain.z64`, `build/debug-bench-plain/`), whose code is the old default's byte for byte. Upload that ROM instead. On the A3D every reset is followed by ~7.5 s of slower CPU, RSP and RDP (D32), so such a run first holds its first step's scene, unmeasured, until 15 s after reset ("settling", `BENCH_SETTLE` rows). With several kinds each prints its own `BENCH_META` … `BENCH,END` block and the settle happens once, before the first. After the last kind (also when there is only one) a row `BENCH_PLAYLIST,END,<started>,<planned>,<kinds>` ends the run, e.g. `BENCH_PLAYLIST,END,2,2,all mesh`, and the ROM returns to the valley (to the Showcase in a `T3D=0` build): stop a capture on that row. Start aborts the current kind and the rest of the playlist. Later kinds of a playlist start on a heap the earlier ones have used, so compare a kind with the same kind from the same playlist position; and `bench_compare.py` matches steps by kind and param, so a playlist that runs a kind twice ("ALL OBJECTS") keeps only the later rows. A run holds at most 48 steps (`MAX_STEPS`; All uses 28, Mesh 24); debug builds assert past it.
5. Compare the capture with the previous stage's CSV, from the same console sitting where possible (the console's firmware and overclock setting move every number, D41). Phase 3 stages commit theirs as `docs/benchmarks/<date>-<stage>-<kind>[-bootbench]-debug-a3d.csv` (`<stage>`: `p3-s8`, `w5-wc8` ...); the current comparison point is `docs/benchmarks/2026-12-03-w5-wc8-all-bootbench-debug-a3d.csv`, and the Phase 3 start reference on the current console setup is `docs/benchmarks/2026-12-02-p3-start-p2s13-all-bootbench-debug-a3d.csv`. `bench_compare.py` reads the `BENCH` step rows, `BENCH_META` as a label and, with `--prof`, the `BENCH_PROF` rows, and ignores every other line, so a raw capture works; it reads UTF-8 and UTF-16 files. To keep just the benchmark rows: `Select-String '^BENCH' build\capture.log | % Line > new.csv`.

```powershell
py tools/bench_compare.py docs/benchmarks/2026-12-03-w5-wc8-all-bootbench-debug-a3d.csv new.csv
# or without host Python: libdragon exec python3 tools/bench_compare.py <baseline> <new>
# exit 0 = OK, 1 = regression (CPU +5 % and +0.15 ms, or a step that held 60 FPS no longer does), 2 = no BENCH rows / bad file
# --prof mesh_tris,particle adds the named BENCH_PROF slots per step, with µs per drawn triangle (not gated)
# tools/bench_slots.py <baseline> <new> [kind:param ...] lists every BENCH_PROF slot's difference per step
```

Timings depend on code and data layout (D25, D26, D37): compare runs of the same day where possible, and compare renderer changes inside one ROM when a result is close to the limit.

With the profiler on (the debug default), each step also prints a `BENCH_PROF` row: the moving-average µs of `update`, `draw`, `objects`, `mesh_cull`, `mesh_light`, `mesh_tris`, `audio`, `menu`, `hud`, `dialog`, `input`, `wait_input`, `particle_draw`, `rsp_wait` and `audio_wait`, to pin a CPU regression to a stage of `mesh_draw` (or to the mixer, or to waiting for the RSP). Every step also prints `BENCH_PRESENT` (presented frames and input lag), `BENCH_RSPSTATE` (the RSP and RDP state at each sound poll, and the audio gaps) and `BENCH_INPUT` (controller-read timing). Once per run, `BENCH_LAYOUT` rows log the addresses of `bench_draw`'s stack frame, of the pillar's vertex and index arrays, its `Mesh` struct and its draw header, then where the RDRAM buffers landed (command queue, RDP command buffers, Z-buffer, framebuffers), and with Bench = Layout one row per copy, to relate timing changes to D-cache aliasing (D26) and RDRAM placement (D37). Row formats: [EXTENDING.md](EXTENDING.md#add-a-benchmark-kind).

The tests run with fog and sky off (restored afterwards; Mesh variant 5 sets a fog of its own) on the benchmark scene's dark background; Overload, Audio, UI and Latency draw the floor. "All" runs the empty scene and the objects, particles, lights, textures, shadows and fill-rate steps, 28 in total; the other kinds run on their own. Three kinds are **boot-only** since 2026-12-04 (layout, rsp, display): they are not in the Debug tab's Bench item, which holds 24 choices, and run from a boot-benchmark ROM (`make BENCH=1 BENCH_KIND=LAYOUT`); every kind can be run that way:

| Bench | Steps | Load |
|---|---|---|
| all step 0 | — | empty scene: engine + status text baseline |
| objects | 8, 16, 24, 32, 48, 64 | flat-shaded pillars (32 tris each) on a grid |
| particles | 32, 64, 96, 128, 1128, 2128 | 4 continuous emitters; param = blend × 1000 + particles: additive, all alpha (1128), two of each (2128) |
| lights | 0, 1, 2, 4 | 16 pillars under N coloured point lights (sun and ambient dimmed) |
| textures | 1, 2, 4, 8 | 16 boxes cycling through N distinct 32×32 RGBA16 textures |
| shadows | 0, 1, 2 | 16 pillars with shadows off / blob / projected |
| fillrate | 1, 2, 4, 8 | N full-screen blended rectangles (RDP read-modify-write) |
| layout | 32, 64 × variants 0–5 | data-placement check (D26): the shared pillar (0), copies at D-cache colours 0/2/4/6 KB (1–4), a reversed-winding copy (5); param = variant × 1000 + pillars. Debug only, not in All |
| overload | 0, 10, 14, 17, 20, 25 | floor + 16 pillars + N ms of CPU busy-wait per frame: deliberate overruns, for the D18 flicker (not in All) |
| ui | 0, 10, 1, 11, 2, 12, 3, 13, 4, 14, 20, 30, 40, 41, 50, 51 | floor + 16 pillars with UI on top. 0–14: the Start menu (a copy), param = mode × 10 + input (mode 0 direct, 1 cached; input 0 none, 1 cursor every 8 frames, 2 value every 2, 3 tab every 30, 4 closed 30 of every 100 frames). 20 / 30: the cached menu in the Classic / Minimal style. 40 / 41: a demo-like HUD (title + six readouts changing every frame) drawn direct every frame / cached at ~6 Hz. 50 / 51: the demo conversation in the text box at reading pace / skipping. Not in All ([UI.md](UI.md)) |
| audio | 8 steps (10 with `SND_OPUS=1`) | floor + 16 pillars with the music at full volume; param = codec × 100 + poll point × 10 + effects (codec 0 none, 1 raw, 2 VADPCM, 3 Opus; poll point 0 after present, 1 before `display_get`, 2 after; effects 1 = a new sound every 4 frames). Opus runs first, so VADPCM later reuses its channel (D31). Steps whose track is not in the ROM are skipped; not in All ([AUDIO.md](AUDIO.md)) |
| latency | 0, 100, 200, 4, 104, 204, 8, 108, 208 | floor + 16 pillars + a CPU burn; param = latency setting × 100 + burn ms (0 Classic, 1 Low, 2 Lowest): input lag per setting at three loads. Not in All ([INPUT.md](INPUT.md)) |
| rsp | 32, 48, 64 × variants 0–2 | pillars with the demo's music; param = variant × 1000 + pillars: the audio mix waited for and no frame queue (0, the pre-S2 frame), the mix not waited for (1), and the frame queue with it (2, the S2 default). The `BENCH_RSPSTATE` rows (every kind prints them) give the RSP and RDP state at each sound poll and the audio gaps. Not in All ([ENGINE.md](ENGINE.md), frame queue) |
| assets | 16, 32, 64 × variants 0–1, then 16 × variants 2.. (at most 14 steps) | runtime meshes (Phase 3 S4); param = variant × 1000 + objects: the C pillar (0), `rom:/meshes/pillar.mesh` at the C pillar's scale (1, right after the C pillar step with as many objects), then the other `.mesh` files in name order, at most 8, each scaled to a 55-unit bounding sphere (2..). Each file is loaded after `mesh_placement_reset()`, so its block starts at the colour of the scene's first mesh. A file that does not load gives an empty step. One `BENCH_ASSET` row per step: `kind,step,param,name,file_bytes,status,load_us,heap_bytes,verts,tris,groups,block_bytes,colour_lo,colour_hi,tex_heap,past_max,tex_missing,tex_size` (`colour_hi` 0x2000: the block covers every D-cache colour), a `BENCH_ASSET_TEX` row per texture request and `BENCH_ASSET_LIST` once. Not in All ([VIEWER.md](VIEWER.md#bench--assets)) |
| sky | 0 and 16 pillars × variants 0–7 | the sky and the full-screen passes (Phase 3 S9); param = variant × 1000 + pillars: gradient (0), panorama CI4 (1), + grade (2), fade at 50 % (3), CI8 (4), RGBA16 (5), 32 rows (6), half size at 2× (7); `BENCH_SKY` rows: `sky_us`, loads, texels, pass time |
| lod | 16, 32, 64 × variants 0–2, then 64 or 16–32 × variants 3–8 (17 steps) | mesh LOD and animated lights (Phase 3 S10); param = variant × 1000 + objects: boulders with LOD off (0), on (1), bias 2 (2), four animated lights (3) against static (4), barrels off (5) and on (6), boulders picked one by one (7), the light update timed twice (8); `BENCH_LOD` rows: level histogram, switches, selection and animation time |
| shade | 16, 32, 64 × variants 0–5, then single steps (26 steps) | flat against smooth shading (Phase 3 S5); param = variant × 1000 + objects: spheres flat (0) and smooth (1), with fog (2, 3), with four point lights (4, 5), barrel forced flat (6) and as authored (7), rock (8), boulder as authored (9), spheres in world space (10; 11 with points), boulder forced flat (12); `BENCH_SHADE` rows: mesh, override, vertices, materials |
| display | 12 modes × parts | every VI filter × gamma combination over one fixed load (Phase 3 S11a); param = (filter × 10 + gamma) × 100 + part; `BENCH_DISPLAY` rows. Not in All ([DISPLAY.md](DISPLAY.md#measuring)) |
| anim | 0, 16, 64, 128 players, then warm and finished players (6 steps) | the sprite-animation player's update cost, updated and not drawn (Phase 3 S7a); param = variant × 1000 + players; one `BENCH_ANIM_SHEET` row per `rom:/anim/*.anim` checking its sprite. Not in All ([SPRITE_ANIM.md](SPRITE_ANIM.md#bench--anim)) |
| tmem | 1, 2, 4, 8 textures × variants 0–3 (16 steps) | TMEM residency (Phase 3 S6): 16 boxes over k distinct textures; param = variant × 1000 + k: RGBA16 twins (0), grouped by texture (1), CI4 (2), CI4 grouped (3); `BENCH_TMEM` rows. Release ROMs have no twins. Not in All ([TEXTURES.md](TEXTURES.md#bench--tmem)) |
| alpha | 16 steps | translucent materials, their draw order, fog with translucency and decals (Phase 3 S8); param = variant × 1000 + objects; `BENCH_ALPHA` rows. Not in All ([RENDERING.md](RENDERING.md#bench--alpha)) |
| sprites | 23 steps | animated billboards and textured particles (Phase 3 S7b); param = variant × 1000 + count: 8–64 billboards of a sheet larger than TMEM in list order (0) and grouped by frame (1), of a sheet bound whole (2), of four whole sheets grouped by sheet (3), static billboards (4); Bench = All's particle definition flat (5 additive, 6 alpha) and textured with `flame16` (7 additive at 32–128, 8 alpha, 9 two of each); 32 billboards with 128 textured particles (10); 16 large, slow textured particles for a picture of the frames (11, not a cost step: its emitters run a lifetime at setup, so the picture halfway through the warm-up holds all 16; `make BENCH_SHOTS=1` logs a `BENCH_SPRITES_SHOT` row per step with the particles alive and drawn at the picture's frame). `BENCH_SPRITES` rows (uploads against the sheets drawn, `uploads_ok`, bytes, the owner's hits and misses, µs per billboard and per particle), `BENCH_SPRITES_SHEET` once per sheet. Not in All ([SPRITE_ANIM.md](SPRITE_ANIM.md#cost-bench--sprites)) |
| material | 17 steps (18 in debug ROMs) | material effects (Phase 3 S11b); param = variant × 1000 + objects: 16 boxes of the water texture plain (0), repeated through the effects' path (1), scrolled (2), with a detail texture (3), both layers scrolling (4), two-layer translucent smooth water sorted back to front (5); 0, 2 and 4 again at 32 boxes; 16 boxes of the mipmapped ground texture without (6) and with mipmaps (7), as a plain material (8), 6 and 7 with fog (9, 10); the fill-rate field, 36 ground tiles filling the screen, without mipmaps (11), mipmapped (12), with a detail texture (13); in debug ROMs a correctness step, boxes with detail sides and a top whose texture the TMEM owner cannot place, drawn plain (14). `BENCH_MATERIAL` rows (triangles, near-plane rejects, uploads and bytes, the owner's hits and misses, mode changes, effect binds, tiles kept, combiner changes, the object loop's µs, and on the field the far and near pixel-contrast measure of shimmer). Not in All ([RENDERING.md](RENDERING.md#cost-bench--material)) |
| t3d | 48 steps in 7 groups | the two render paths on the three clocks (Phase 4 T2; boot-only, and only in `make BENCH=1 BENCH_KIND=T3D`, which needs Tiny3D (the demo's default; `T3D=0` stops with an error); `BENCH_T3D_GROUPS=<mask>` runs some groups, `BENCH_T3D_LONG=<param>` one step for 30 s); param = variant × 1000 + count: 64 pillars on the CPU path without the sampler (19) and on Tiny3D (17: sun, recorded blocks, Tiny3D's rotation builder; the A/B pair), both with the sampler (0, 1), Tiny3D with the span's marks off too (16), with music (15); 32–256 Tiny3D pillars (1); at 64: a scale-and-translate builder (2), static matrices (3), commands sent every frame (4), unlit (5), sun + 4 point lights (6), 7 lights (7), RDP anti-aliasing (8), 4 points with anti-aliasing (9, T0's late frames); a wall of 2 or 2,048 triangles over the same pixels (10, count = cells a side); 32 Tiny3D pillars and 32 CPU-path textured boxes in 1, 4 or 16 passes (11–13); 1, 2 and 4 full-screen layers of each fill class (20 flat shaded, 21 textured, 22 textured with fog, 23 anti-aliased, 24 2-cycle detail, 25 alpha cut-out, 26 blended); the frame's Z clear filled by the RDP instead of `rdpq_clear_z()`'s fence (18 at 64 and 128 pillars, 27: 4 flat layers). The RSP span's status sampler runs in every step but 16, 17 and 19. `BENCH_T3D` rows: the CPU's and the RSP span's average and 99th percentile, the span's wait at the frame's start and its rest, the RDP's busy time, the limiting clock and the 80 % rule ([RENDER_PATHS.md](RENDER_PATHS.md#3-budgeting-a-frame-on-three-clocks)); without an SC64, `T3D_FB` rows hold a half-size picture per step. Not in All |
| mesh | 16, 32, 64 × variants 0–7 | `mesh_draw`'s costs (Phase 3 S1, S3); param = variant × 1000 + objects: pillars (0), pillars not submitted (1), spheres (2), spheres not submitted (3), pillars, spheres and textured boxes in turn (4), the same with fog (5), pillars and spheres without vertex reuse (6, 7: `mesh_debug_set_no_reuse`, every corner transformed as before S3). A not-submitted variant transforms, culls and lights every triangle but skips `rdpq_triangle()` (`mesh_debug_set_skip_submit`, debug builds): the difference in `mesh_tris` is the cost of submitting. Variants 4 and 5 use all four triangle formats (golden RDP captures, [DEBUGGING.md](DEBUGGING.md)). Not in All |

### Baseline (2026-09-23, debug build, Analogue 3D, `docs/benchmarks/2026-09-23-baseline-debug-a3d.csv`)

| Bench | Param | FPS | 1 % low | CPU avg / max ms | RDP busy ms (%) | Tris | Uploads |
|---|---|---|---|---|---|---|---|
| empty | 0 | 60.0 | 55.5 | 1.20 / 3.7 | 1.1 (7) | 0 | 0 |
| objects | 8 | 60.0 | 54.6 | 4.53 / 7.8 | 2.4 (14) | 128 | 0 |
| objects | 16 | 60.0 | 51.0 | 7.88 / 11.9 | 3.6 (22) | 256 | 0 |
| objects | 24 | 59.9 | 48.0 | 11.35 / 16.3 | 5.0 (30) | 384 | 0 |
| objects | 32 | **54.6** | 42.8 | 18.09 / 23.4 | 6.2 (33) | 512 | 0 |
| objects | 48 | **36.7** | 28.4 | 27.27 / 35.3 | 8.9 (32) | 768 | 0 |
| objects | 64 | **27.6** | 21.4 | 36.21 / 46.7 | 11.2 (31) | 1024 | 0 |
| particles | 32 (27 alive) | 60.0 | 57.6 | 2.59 / 4.9 | 1.3 (8) | 55 | 0 |
| particles | 64 (58) | 60.0 | 57.2 | 4.07 / 6.3 | 1.4 (8) | 117 | 0 |
| particles | 96 (89) | 60.0 | 57.0 | 5.60 / 8.0 | 1.5 (9) | 178 | 0 |
| particles | 128 (121) | 60.0 | 56.6 | 7.21 / 9.7 | 1.6 (10) | 242 | 0 |
| lights | 0 | 60.0 | 51.0 | 7.91 / 12.1 | 3.7 (22) | 256 | 0 |
| lights | 1 | 60.0 | 51.0 | 8.06 / 12.2 | 3.6 (22) | 256 | 0 |
| lights | 2 | 60.0 | 51.1 | 8.13 / 12.1 | 3.6 (22) | 256 | 0 |
| lights | 4 | 60.0 | 51.1 | 8.37 / 12.5 | 3.7 (22) | 256 | 0 |
| textures | 1 | 60.0 | 54.5 | 7.54 / 10.8 | 2.5 (15) | 96 | 48 |
| textures | 8 | 60.0 | 54.6 | 7.72 / 9.8 | 2.5 (15) | 96 | 48 |
| shadows | off | 60.0 | 51.0 | 8.06 / 12.1 | 3.7 (22) | 256 | 0 |
| shadows | blob | 60.1 | 48.0 | 8.99 / 14.0 | 4.9 (29) | 288 | 0 |
| shadows | projected | **40.5** | 32.0 | 24.70 / 31.2 | 7.2 (29) | 768 | 0 |
| fillrate | 1 | 60.0 | 57.1 | 1.14 / 3.8 | 2.8 (17) | 0 | 0 |
| fillrate | 2 | 60.0 | 57.1 | 1.14 / 3.7 | 4.5 (27) | 0 | 0 |
| fillrate | 4 | 60.0 | 57.1 | 1.15 / 3.6 | 7.9 (48) | 0 | 0 |
| fillrate | 8 | 60.0 | 56.9 | 1.15 / 3.7 | 14.7 (88) | 0 | 0 |

(textures 2 and 4 match 1 and 8 within 0.2 ms; full rows in the CSV.)

What the baseline says about the CPU path:
- **Object ceiling ≈ 24–28 pillars (~400–450 triangles) at 60 FPS**, CPU-bound: ~0.42 ms CPU per 32-triangle pillar (≈13 µs per triangle), with the RDP only ~33 % busy. This is the number Tiny3D (Phase 4) and the vertex cache (P3.1) must beat. [2026-12-04: the CPU path beat it on its own in Phase 3: 64 pillars at 60 FPS with 14.7 ms of CPU and about 9 µs per drawn triangle in the console's current timing mode (Phase 3 S7b, below). Phase 4's acceptance is now relative: 64 pillars on the Tiny3D path for at most a quarter of the CPU path's CPU time in one ROM (ROADMAP_v2 §8.4).]
- **Particles** cost ~1.5 ms CPU per 30 particles (≈50 µs each) and little RDP.
- **Point lights** are cheap on this path (~0.12 ms each for 16 objects) because lighting is per face group; per-vertex lighting (P3.2) will change that.
- **Textures:** 48 uploads per frame whatever the number of distinct textures, because every visible face re-uploads (no residency, P3.3). TMEM upload cost is low at this scale.
- **Projected shadows** are the most expensive feature measured: +16.6 ms CPU for 16 casters (defect D14). Blob shadows cost ~0.9 ms.
- **Fill rate:** ~1.7 ms of RDP per full-screen blended layer; 8 layers use 88 % of the RDP and still hold 60 FPS. The RDP has plenty of headroom for post-effects; the CPU is the bottleneck.
- The 1 % lows (≈51–58 fps even when the average is 60) reflect the loop-pacing jitter in D19, not dropped frames.

## Phase 2 kickoff (2026-09-23)

Phase 2 (engine hardening, ROADMAP_v2 §6) is measured against these start references:

| Reference | Value |
|---|---|
| Benchmark baseline | `docs/benchmarks/2026-09-23-baseline-debug-a3d.csv` (26 steps, debug build, A3D) |
| Demo quiet-view CPU | 8.0 ms (floor 2.8, objects 2.0, audio 1.3, HUD 1.1) |
| Demo heap after init | 913,544 bytes |
| Reset Scene leak (D1) | ~20 KB per reset |
| Menu (validator on) | `menu_draw` peaks 6–9 ms |

Each Phase 2 stage commits its own CSV as `docs/benchmarks/<date>-p2-s<N>-debug-a3d.csv`; it becomes the comparison point for the next stage (moving baseline). The exit comparison (S13) is against the 2026-09-23 baseline.

## Phase 2 progress snapshot: baseline → S6.3 (2026-09-24, debug build, Analogue 3D)

Bench = All at the start of Phase 2 (`docs/benchmarks/2026-09-23-baseline-debug-a3d.csv`) against the build after S6.3 (`docs/benchmarks/2026-09-24-p2-s6_3-all-bootbench-debug-a3d.csv`, a boot-to-benchmark run with the D32 settle and the profiler **on**, which costs ~0.1 ms the baseline did not pay). `bench_compare.py`: **all 26 steps improved, 0 regressions.**

| Step | FPS | CPU avg ms | CPU change | RDP busy ms | 1 % low FPS |
|---|---|---|---|---|---|
| empty scene | 60 → 60 | 1.20 → 0.88 | −27 % | 1.11 → 0.93 | 55.5 → 59.3 |
| objects 8 | 60 → 60 | 4.53 → 3.92 | −13 % | 2.36 → 2.20 | 54.6 → 59.2 |
| objects 16 | 60 → 60 | 7.88 → 6.68 | −15 % | 3.63 → 3.44 | 51.0 → 59.5 |
| objects 24 | 59.9 → 60 | 11.35 → 9.42 | −17 % | 4.95 → 4.64 | 48.0 → 59.2 |
| **objects 32** | **54.6 → 60** | 18.09 → 12.60 | **−30 %** | 6.16 → 5.86 | 42.8 → 59.2 |
| objects 48 | 36.7 → 40.3 | 27.27 → 24.82 | −9 % | 8.85 → 8.44 | 28.4 → 39.9 |
| objects 64 | 27.6 → 30.3 | 36.21 → 32.97 | −9 % | 11.19 → 11.00 | 21.4 → 30.0 |
| particles 32 | 60 → 60 | 2.59 → 2.06 | −21 % | 1.28 → 1.10 | 57.6 → 59.2 |
| particles 64 | 60 → 60 | 4.07 → 2.80 | −31 % | 1.37 → 1.19 | 57.2 → 59.1 |
| particles 96 | 60 → 60 | 5.60 → 3.56 | −36 % | 1.47 → 1.29 | 57.0 → 59.2 |
| **particles 128** | 60 → 60 | 7.21 → 4.35 | **−40 %** | 1.60 → 1.40 | 56.6 → 59.1 |
| lights 0 / 1 / 2 / 4 | 60 → 60 | 7.91–8.37 → 6.69–7.33 | −12..−15 % | 3.64–3.72 → 3.46 | 51.0 → 59.4 |
| **textures 1 / 2 / 4 / 8** | 60 → 60 | 7.54–7.72 → 5.23–5.49 | **−29..−31 %** | 2.45 → 1.94 | 54.5 → 59.2–59.5 |
| shadows off | 60 → 60 | 8.06 → 6.72 | −17 % | 3.68 → 3.50 | 51.0 → 59.4 |
| shadows blob | 60 → 60 | 8.99 → 7.32 | −19 % | 4.85 → 4.66 | 48.0 → 59.4 |
| **shadows projected** | **40.5 → 60** | 24.70 → 11.13 | **−55 %** | 7.21 → 5.25 | 32.0 → 59.3 |
| fill rate 1 / 2 / 4 / 8 layers | 60 → 60 | 1.14–1.15 → 0.90–0.91 | −21 % | 2.82–14.71 → 2.66–14.52 | 57.1 → 59.3 |

**Headlines**
- **Object ceiling at 60 FPS: ~24–28 → 32+ pillars** (512 triangles): objects 32 went from 54.6 FPS to a steady 60 with 4 ms to spare.
- **Projected shadows: 40.5 → 60 FPS** for 16 casters (S3: vertices transformed once per caster and the caster frustum test; S6.3: the shadow scratch off the stack's cache lines).
- **Particles −21 to −40 %** (S3: emitter index instead of a scan; S6.3: the pool off the stack's cache lines, D33).
- **Textures −30 %** (S3: no re-upload of a texture already in TMEM; 48 → 16 uploads per frame in this bench).
- **Smoothness:** every step that runs at 60 FPS now shows all 239 measured frames for exactly one vblank (`BENCH_PRESENT`, S6.2), and the 1 % lows rose from 48–57.6 to 59.1–59.5 FPS. Over budget, frames repeat in whole vblanks: objects 48 averages 1.49 vblanks per frame, objects 64 1.98.
- **Reproducible numbers:** builds that differ only in unrelated code now agree within ±0.5 % (S6.3, D34); before, mesh-heavy steps moved 7–12 %.

**Outside the benchmark** (stage sections below):

| Measure | Phase 2 start | Now | Stage |
|---|---|---|---|
| Reset Scene leak (Reset Soak ×10) | ~13.5–20 KB per reset | **0 B** | S1 |
| Demo heap (Reset Soak `heap_before`) | 946,992 B (S1) | 843,336 B (−101 KB) | S4 |
| Start menu, open and idle | 4.07 ms per frame | **0.31 ms** | S5.1 |
| Demo HUD | 1.1–1.4 ms | ~0.6 ms (cached, with shadow) | S5.2 |
| Audio with music playing | 1.3 ms (2.69 avg, 10.2 peak and dropped frames after the S4b.1 upgrade) | 0.46 ms (VADPCM, mixing right after `display_get`) | S4b.2 |
| Dialog text box | — | 0.30 ms reading, 0.53 ms skipping | S5.3 |
| Frame pacing (D19) | loop 12.5 / 21 ms, dt jittered | dt from the display; 256/256 demo frames on time | S6.2 |
| Slow start after reset (D32) | unexplained | A3D/cart: ~7.5 s at −35..−47 %; boot runs settle 15 s | S6.2 |

## Phase 2 · S0 measurement prep (2026-09-23, debug build, Analogue 3D)

New tools: **Reset Soak** and **Menu Sweep** (Debug tab, `src/debug/testbed.c`), the **Overload** benchmark kind, and a static sphere in the demo (the S2 shading test object; it adds ~1 ms of CPU for its 60 triangles).

| Check | Result |
|---|---|
| Reset Soak (1 warm-up + 10 resets) | heap 960,488 → 1,095,368 B: **+134,880 B, 13.5 KB per reset** (D1) |
| Menu Sweep with RDP Check on | 24 items, 123 options, no crash; no validator warnings except the known 15 start-up artifacts |
| Demo dumps with the sphere | objects 3.05 ms (was 2.0), floor 2.87, HUD 1.4, menu 2.6 avg while open; heap after boot 913,552 B |

Overload (`docs/benchmarks/2026-09-23-p2-s0-overload-debug-a3d.csv`, validator off; a validator-on run is in `...-overload-validator-debug-a3d.csv`): floor + 16 pillars + a fixed CPU burn.

| Burn | FPS | CPU avg / max ms | RDP busy ms | Flicker on the A3D |
|---|---|---|---|---|
| 0 | 60.0 | 11.2 / 17.1 | 5.9 | no |
| +10 ms | 46.3 | 21.6 / 27.0 | 6.0 | no |
| +14 ms | 39.1 | 25.6 / 30.9 | 6.0 | no |
| +17 ms | 34.8 | 28.7 / 34.0 | 5.9 | no |
| +20 ms | 30.9 | 32.4 / 37.1 | 6.0 | no |
| +25 ms | 26.4 | 37.8 / 42.0 | 6.0 | no |

Findings:
- **Frame overruns alone do not flicker** on the A3D, with or without the validator. D18 needs the menu to be on screen during the overrun, so the menu drawing path (translucent background triangles, text) is the suspect, not the frame loop.
- Under overload the frame rate degrades smoothly (46 → 26 FPS) instead of snapping to 30/20: with triple buffering the loop never waits for vsync. Relevant to D19 and the S6 pacing work.

## Phase 2 · S1 resource lifecycle (2026-09-23, debug build, Analogue 3D)

The demo now declares its eight textures (six cube faces, two billboards) in `Scene.texture_paths`; `scene_init`/`scene_cleanup` load and free them. `texture_init()` is idempotent and no longer touches slots above 5.

| Check | Result |
|---|---|
| Reset Soak (1 warm-up + 10 resets), run 1 | heap 946,992 → 946,992 B: **0 B** (was +13.5 KB per reset, D1) |
| Bench = Textures, then back to the demo | CPU 7.66–7.93 ms vs baseline 7.54–7.72, 60 FPS; demo textures intact after the scene switch (D21) |
| Reset Soak, run 2 (after the scene switch) | 946,992 → 946,992 B: **0 B** |

Heap after the warm-up reset is 13.5 KB lower than in S0 (960,488 B), because the stale cube sprites are gone.

## Phase 2 · S2 renderer correctness (2026-09-23, debug build, Analogue 3D)

Spheres no longer vanish (D24). Flat face groups are culled by one exact plane test and lit once; curved groups (sphere bands) are culled per triangle by screen winding and lit per triangle. With the sphere in view the Stats page shows 30–34 triangles culled by the winding test (`bf`).

**The first S2 build was 17–20 % slower in the Objects benchmark**, with the same triangle counts and RDP time. Separate ROMs could not say why:

| Build | Objects CPU ms, 8 / 64 pillars |
|---|---|
| Phase 1 baseline | 4.53 / 36.21 |
| S2, first build | 5.33 / 42.54 |
| S1, rebuilt the same day | 4.37 / 34.82 |
| S1 plus the `BENCH_PROF` logging only | 4.64 / 36.91 |

The last two builds differ only in benchmark logging, yet CPU time moved 6 %: timings depend on code layout. A same-ROM A/B (Mesh A/B: the new renderer, the S1 renderer, and the new renderer on a second copy of the pillar data, interleaved) settled it. CPU ms:

| Pillars | New | S1 renderer | New, other data copy |
|---|---|---|---|
| 16 | 11.36 | 8.36 | 10.70 |
| 32 | 24.72 | 17.66 | 23.26 |
| 64 | 49.07 | 35.54 | 46.10 |

`BENCH_PROF` put the loss in the triangle loop (33.2 vs 21.2 ms at 64 pillars for the same triangles). The link map explained it: the new loop sat a multiple of 16 KB away from `rdpq_triangle_rsp` and shared all 46 of its I-cache lines, so each evicted the other on every triangle (D25). After the hot-text fix (HARDWARE.md), same ROM:

| Pillars | New | S1 renderer | New, other data copy |
|---|---|---|---|
| 16 | 8.49 | 8.19 | 7.79 |
| 32 | 18.78 | 17.25 | 16.90 |
| 64 | 37.41 | 34.82 | 34.07 |

The triangle loops now cost the same (20.9 vs 20.4 ms at 64 pillars). What remains is per-group work plus data layout: identical code on two copies of the same data differs by up to 9 % (D26, S3).

**Gate** against the Phase 1 baseline, `bench_compare.py`: 0 regressions. This run is the comparison point for S3 (`docs/benchmarks/2026-09-23-p2-s2-objects-debug-a3d.csv`).

| Pillars | CPU ms, baseline → S2 | FPS |
|---|---|---|
| 8 | 4.53 → 4.65 (+2.6 %) | 60 |
| 16 | 7.88 → 8.08 (+2.5 %) | 60 |
| 24 | 11.35 → 11.65 (+2.6 %) | 60 |
| 32 | 18.09 → 18.45 (+2.0 %) | 54.6 → 53.4 |
| 48 | 27.27 → 27.90 (+2.3 %) | 36.7 → 35.8 |
| 64 | 36.21 → 37.12 (+2.5 %) | 27.6 → 26.9 |

The Mesh A/B runs are in `2026-09-23-p2-s2-meshab-collision-debug-a3d.csv` (before the fix) and `...-meshab-hottext-...` (after). The A/B code itself is in commit 44203e6, so the measured build can be rebuilt.

## Phase 2 · S3 CPU hot paths (2026-09-23, debug build, Analogue 3D)

Full benchmark (All) against the Phase 1 baseline, `bench_compare.py`: **0 regressions**. `docs/benchmarks/2026-09-23-p2-s3-all-debug-a3d.csv` is the comparison point for S4.

| Target | Baseline → S3 CPU ms | Change | Acceptance |
|---|---|---|---|
| Shadows, projected (16 casters) | 24.70 → 13.20 (40.5 → 60 FPS) | **−46.6 %**; the shadow pass itself 16.6 → 5.1 ms (−69 %) | −40 % ✓ |
| Particles, 128 | 7.21 → 4.75 | **−34.1 %** (32/64/96: −14 / −24 / −31 %) | −20 % ✓ |
| Demo `update` (quiet view) | 0.33 → 0.22 | **−34 %**; `scene_sys` (camera + collision) 0.17 → 0.04 | −20 % ✓ |
| Textures, 1–8 | 7.54–7.72 → 5.80–6.04 | **−22 to −23 %** (uploads 48 → 16 per frame) | no regression ✓ |
| Objects, 8–64 | | −0.2 to −3.3 % | no regression ✓ |
| Everything else | | within ±2 % | ✓ |

What made the difference:
- **Projected shadows:** one composed matrix per caster (`VP × floor projection × model`), each vertex projected at most once, only light-facing faces drawn (flat groups tested once with their normal, curved groups by projected winding), and the whole shadow culled when off screen. Shadow triangles for 16 pillars: 512 → 256.
- **Particles:** the update walks each emitter's own pool slice (no per-particle owner search, constants hoisted); the renderer projects each particle's centre once, since a camera-facing quad is a screen-aligned square at one depth.
- **Demo update:** the camera rebuilds only when something changes (D6); collision scans stop at the highest active slot; menu settings are applied on change (D23).
- **Textures:** the first S3 build measured the Textures bench **+15 %** (7.54 → 8.72 ms, `...-p2-s3-first-build-all-...`). Each textured face group ran libdragon's sprite upload (~7 KB of code) between triangle batches, evicting ~70 lines of `mesh_draw` and lighting from the I-cache, about 25 µs per upload. Pinning that code into the hot-text block does not fit (the mesh phase would need ~17 KB and collide with `rdpq_triangle_rsp`), so `mesh_draw` now skips a texture already uploaded earlier in the same draw. The same-texture faces of each box share one upload.

Demo dump (`...-p2-s3-demo-dump-...`, taken with D-Down after boot): `update` 0.22 ms (input 0.05, physics 0.02, particles 0.04, scene_sys 0.04). The view at that moment drew 174 triangles instead of the usual 252 (the camera had moved), so its draw times are not compared with the baseline.

**D26 (data layout), not resolved.** `BENCH_LAYOUT` rows: in the first S3 build the pillar's vertex and index arrays (`0x8016FAF0`, `0x80173AF8`) shared D-cache sets with the render stack (`0x807FFCF8` and below); in the final build (`0x8016EAA0`, `0x80172AA8`) they did not. The two builds' Objects results differ by at most 3 %, so stack/vertex aliasing does not explain the 9 % seen in the S2 Mesh A/B.

## Phase 2 · S4 mesh right-sizing (2026-09-23, debug build, Analogue 3D)

Every mesh used to reserve 512 vertices + 1024 indices (18 KB) on its first vertex (D8). Build arrays now grow as needed and `mesh_finalize()` packs each mesh into one exact-size, 16-byte aligned block.

| Check | Result |
|---|---|
| Demo heap (Reset Soak `heap_before`, same measurement as S1) | 946,992 → 843,336 B: **−101 KB** (target −90 KB) |
| Benchmark scene heap (`heap_kb` column) | 1,049 → 828 KB (**−221 KB**: its 8 texture boxes too) |
| Reset Soak ×10 | delta **0 B** |
| Full benchmark vs S3 (`bench_compare.py`) | **0 regressions**, every step within ±5 % (objects −0.3 to +1.2 %) |

`docs/benchmarks/2026-09-23-p2-s4-all-debug-a3d.csv` is the comparison point for the next stage.

**D26, data placement (Bench = Layout, `...-p2-s4-layout-...`).** Same code, same pillar data, placed at chosen D-cache colours (address modulo the 8 KB direct-mapped D-cache). CPU ms:

| Variant | Geometry sets | `Mesh` struct sets | 32 pillars | 64 pillars |
|---|---|---|---|---|
| 1: copy at 0 KB | 0x0000–0x0700 | 0x0C88–0x0FD8 | 16.75 | 33.76 |
| 2: copy at 2 KB | 0x0800–0x0F00 | 0x0FA4–0x12F4 | **16.12** | **33.15** |
| 3: copy at 4 KB | 0x1000–0x1700 | 0x12C0–0x1610 | 16.64 | 33.49 |
| 4: copy at 6 KB | 0x1800–0x1F00 | 0x15DC–0x192C | 17.39 | 34.88 |
| 5: reversed winding at 0 KB | 0x0000–0x0700 | 0x18F8–0x1C48 | 17.69 | 35.34 |
| 0: the shared pillar | 0x15B0–0x1CB0 | 0x17D0–0x1B20 | **18.04** | **35.96** |

The render stack sits just below `0x807FFCF0` (`bench_draw` frame 280 B, `mesh_draw` 688 B, `rdpq_triangle` 48 B), on D-cache sets **≈0x1880–0x1CF0**. Every slow variant has its geometry or its `Mesh` struct (face groups, read per group) on those sets; the three copies that avoid them are the fastest. Aliasing between hot mesh data and the render stack costs **4–8.5 %** on object-heavy frames; the shared pillar, which aliases with both, is the worst case (and is what the Objects bench measures). The winding effect cannot be separated from variant 5's struct placement. Mitigation belongs with the vertex cache (P3.1): the triangle loop would read one static transformed-vertex buffer at a known colour instead of mesh data, and placement can be checked with this bench.

**RSP crash (D28).** After the Reset Soak, with the menu open, the console stopped with `rspq_highpri_sync ... wait loop timed out` (status 0x3403). The dump shows the RSP asleep at its idle `break` with HIGHPRI_RUNNING still set after the high-priority epilogue ran: a race between the audio mixer's high-priority work and a low-priority buffer switch in the pinned libdragon. Fixed upstream in `7c57c409d` (2026-08-23, "rspq: make lowpri buffer handoff atomic"), which depends on the April rspq rework `cd9d88c64`; the libdragon upgrade is scheduled as its own stage (S4b).

## Phase 2 · S4b.1 libdragon upgrade (2026-09-23, debug build, Analogue 3D)

libdragon `10f3bd43e` (2026-02-27) → `39d0d6096` (preview, 2026-09-15; 466 commits), toolchain image `:latest` (2026-08-29) → `:preview` (GCC 16.2, binutils 2.45, `-mfix4300`). The engine compiled without changes or warnings; assets were regenerated (sprites compressed, music VADPCM).

| Check | Result |
|---|---|
| Full benchmark vs S4 (`bench_compare.py`, `...-p2-s4b1-all-...`) | **0 regressions**; objects −4 to −5 % at 24–64 pillars, everything else within ±5 % |
| Reset Soak ×10 | delta **0 B** (heap after init 836,856 B, −6.5 KB vs S4) |
| Menu Sweep | 24 items, 123 options, no crash |
| RAM footprint (release ELF) | 453.5 → 502.0 KB (+48.5 KB: code +41 KB, bss +7 KB; mostly the Opus/ULC codecs that `wav64` now always links) |
| ROM (release) | 352 → 400 KB |
| Demo `audio` slot | **2.69 ms average, 10.2 ms peak** with the music playing: the music is now VADPCM (the new `audioconv64` default) and is decoded on the RSP while the mixer waits. Addressed by the S4b.2 audio rework |

## Phase 2 · S4b.2 sound module rework (2026-09-23, debug build, Analogue 3D)

The `snd_*` module was rewritten ([AUDIO.md](AUDIO.md)):
- music crossfades, and stops decoding while muted;
- eight effect voices steal by priority;
- positional effects (the physics ball's bounces now make a sound);
- master, music and SFX volumes ramp;
- the mixing runs right after `display_get()` instead of after `rdpq_detach_show()`.

The new Audio benchmark kind measures the mixer per encoding and per poll point.

**Bench = Audio** (`docs/benchmarks/2026-09-23-p2-s4b2-audio-debug-a3d.csv`): floor + 16 pillars, music at full volume. `audio` is the profiler slot's average per frame:

| Param | Music | Poll point | Effects | `audio` ms | CPU avg / max ms | p99 ms | 1 % low FPS |
|---|---|---|---|---|---|---|---|
| 20 | none | after `display_get` | — | 0.09 | 9.78 / 11.9 | 17.1 | 58.5 |
| 200 | VADPCM | after present (old) | — | 2.07 | 11.81 / 16.7 | **21.5** | **46.4** |
| 210 | VADPCM | before `display_get` | — | 3.34 | 13.05 / 14.6 | 17.0 | 58.7 |
| 220 | VADPCM | after `display_get` (default) | — | **0.48** | 10.26 / 12.5 | 17.6 | 56.8 |
| 100 | raw PCM | after present | — | 1.81 | 11.79 / 16.7 | 21.6 | 46.3 |
| 120 | raw PCM | after `display_get` | — | 0.52 | 10.30 / 12.5 | 17.7 | 56.4 |
| 201 | VADPCM | after present | every 4 frames | 1.99 | 12.09 / 16.8 | 21.7 | 46.1 |
| 221 | VADPCM | after `display_get` | every 4 frames | 0.94 | 10.74 / 13.3 | 18.5 | 53.9 |

- **The poll point decides the cost.** With music, mixing after `display_get()` costs 0.48 ms per frame, against 2.07 ms after present and 3.34 ms before `display_get`.
  - The CPU waits for each buffer's high-priority RSP job. At 60 FPS the loop has no limiter and is paced by `display_get()`, so the other two points run just after the previous frame was queued, while the RSP is most likely still busy with it.
  - Before `display_get` the wait apparently replaces time the loop would spend blocked there anyway: frames stay on time, but the CPU is busy longer.
- **The old placement drops frames with music playing** (p99 21.5 ms, 1 % low 46 FPS). That was S4b.1's demo `audio` slot of 2.69 ms average and 10.2 ms peak.
- **Encoding does not matter for cost.** VADPCM costs the same as raw PCM, so VADPCM stays the default (the demo track is 46 KB instead of 176 KB).
- **Busy effect voices add ~0.45 ms per frame.**
- **The mixer now runs twice as often.** The upgrade doubled libdragon's audio buffer rate (`BUFFERS_PER_SECOND` 25 → 50), so the mixer runs ~0.8 times per frame at 60 FPS instead of ~0.4.
- **Opus** was not in this build (`SND_OPUS=0`); it was measured separately, below.

**Opus** (`...-p2-s4b2-audio-opus-...`, a `make BENCH=1 BENCH_KIND=AUDIO SND_OPUS=1` ROM, which runs the Opus steps first):

| Param | Music | Poll point | `audio` ms | CPU avg / max ms | p99 ms | 1 % low FPS |
|---|---|---|---|---|---|---|
| 300 | Opus | after present | 4.23 | 14.88 / 35.2 | 32.0 | 29.9 |
| 320 | Opus | after `display_get` | **3.15** | 13.32 / 17.2 | 22.0 | 44.4 |
| 220 | VADPCM | after `display_get` | 0.46 | 10.19 / 12.2 | 17.4 | 57.4 |

- **Opus costs ~2.7 ms more CPU per frame than VADPCM** at the default point, because most of the decoder is CPU code. At this load it pushes frames over budget.
- **Opus adds ~33 KB of heap while it plays** (`heap_kb` 794 → 827): decoder state and a 48 kHz ring. The other steps match the first run within a few percent.
- **Step 0 (silence) was slow** in this run: CPU and RDP ~40 % slower than usual, and `audio` at 4.1 ms. It is the first ~5 s after reset, the only difference from the other steps and runs (D32).
- **The first Opus attempt asserted twice, both fixed in this stage:**
  - *frequency 48000 exceeds configured limit 22047 on channel 0*: channels are limited to the output rate unless raised, and Opus is 48 kHz (D30);
  - after that fix, ares hit *samplebuffer too small* when VADPCM followed Opus on the same channel, a libdragon ring-reuse bug worked around with a fresh ring per track (D31).

**Full benchmark vs S4b.1** (`...-p2-s4b2-all-...`, `bench_compare.py`): **0 regressions.** This file is the comparison point for the next stage.

| Step | S4b.1 → S4b.2 CPU ms | Change |
|---|---|---|
| empty | 1.14 → 0.97 | −14.9 % |
| fillrate 1–8 | 1.14–1.17 → 1.02–1.03 | −10 to −13 % |
| shadows blob / projected | 9.10 → 7.82 / 13.37 → 11.52 | −14.1 / −13.8 % |
| shadows off, lights 0–4 | 7.64–8.13 → 7.22–7.99 | −1.7 to −5.9 % |
| objects 16 / 24 | 7.58 → 7.19 / 10.91 → 10.14 | −5.1 / −7.1 % |
| objects 32 / 48 / 64 | 16.77 → 17.15 / 25.60 → 26.30 / 33.97 → 34.89 | +2.3 / +2.7 / +2.7 % |
| everything else | | within ±2 % |

The mixer runs even with no music playing, and it no longer waits behind the frame's RSP work. That saves most on the triangle-heavy steps.

Two things differ from the S4b.1 run:
- **The profiler was off** in this run and on in S4b.1. It costs ~0.1 ms per frame, which is most of the empty step's gain.
- **The pillar data landed partly on the render stack's D-cache sets** (`BENCH_LAYOUT` `pillar_vtx` 0x80153360, sets 0x1360–0x1A60; D26). That fits the +2–3 % on the overloaded objects steps.

| Check | Result |
|---|---|
| Sound check on the A3D | music fade-in, menu sounds, the positional bounce sound, Sound tab volumes and mute all as expected |
| Reset Soak ×3 (30 resets, music on) | **0 B, 0 B, +320 B.** A CSV dump fired inside the third soak, and the dump's own MEM row already shows the +320 B. The nine resets after it added nothing, so it is a one-time allocation during the dump, not a per-reset leak. |
| Stability (D28) | **no RSP crash** in about 40 minutes of testing across several boots: Reset Soak ×4 (40 resets; the fourth also 0 B), Menu Sweep (24 items, 123 options), Bench = All, and Bench = Audio three times, once with Opus. The first Opus attempt stopped on the D30 assert, which is a CPU assertion, not an RSP crash. |
| RAM (release ELF) | 502.0 → 511.6 KB (+9.6 KB: the sound module and the Audio benchmark). `SND_OPUS=1` would add ~94 KB (the full Opus decoder); keeping it opt-in saved that much against the first S4b.2 build. |
| ROM (release) | 400 KB, unchanged. The benchmark tracks are debug-only; the debug ROM carries the 176 KB raw track. |

## Phase 2 · S5.1 UI core and cached menu (2026-09-24, debug build, Analogue 3D)

The Start menu's text now renders into an offscreen RGBA16 surface only when a slot changes, and each frame is drawn with one copy-mode blit ([UI.md](UI.md)). Other changes in this stage:
- the menu is split into a model (`menu.c`, host-tested) and a view in a style (`menu_view.c`);
- a scroll bar replaces the "..." markers, and the cursor can visit disabled items;
- `text_draw` no longer draws rdpq_text's AA-fix rectangle (the display has no VI anti-aliasing) and sets standard mode before each print instead.

**Bench = UI** (`docs/benchmarks/2026-09-24-p2-s5_1-ui-debug-a3d.csv`, validator off): a copy of the Start menu over the floor and 16 pillars. Direct draws every text element every frame (the pre-S5 cost); cached re-renders only what changed.

| Input | `menu` ms direct → cached | CPU avg ms direct → cached | CPU max ms cached |
|---|---|---|---|
| none | 4.07 → **0.31** | 16.69 → 10.28 | 12.3 |
| cursor move every 8 frames | 4.09 → 0.49 | 16.71 → 10.91 | 18.3 |
| value change every 2 frames | 4.06 → 0.49 | 16.75 → 11.72 | 16.9 |
| tab switch every 30 frames | 3.77 → 0.49 | 16.25 → 10.53 | 18.3 |
| close 30 of every 100 frames | 1.54 → 0.12 | 14.25 → 10.16 | 12.3 |

- **The idle menu costs 92 % less** (4.07 → 0.31 ms), and the frame goes from 16.7 ms (at the budget, 1 % low 53 FPS) to 10.3 ms.
- **A change frame still costs a few ms.** It pays the text of what changed: two rows for a cursor move, the whole panel for a tab switch. The cached CPU maximum is 16.9–18.3 ms against 12.3 ms idle. S5.2 can spread re-renders over frames if that matters.
- **The S5 target is met on average** (`menu` ≤ 1.5 ms). The ≤ 3 ms peak target is not met on change frames.
- **Direct text now costs more** than the 2.6 ms measured in S0 (~4 ms). This benchmark draws over a heavier scene, and the benchmark's own status line (`hud_us`, ~3.3 ms in the direct steps against ~0.6 ms in the cached ones) waits behind the RSP work the direct menu queued.
- **Heap:** +96 KB for the menu's text surface (`heap_kb` 903 → 999).

**With the RDP validator on** (`...-s5_1-ui-validator-...`):
- direct menu: 7.1 ms per frame, CPU 22.9 ms (44 FPS);
- cached menu, idle: 0.31 ms, but CPU still 18.0 ms, because the validator makes everything slower (the two status lines cost 4–5 ms);
- cached menu, change frames: up to 32–48 ms.

The lower-screen flicker (D18) no longer appears with the validator on and the menu open (A3D, user check). The remaining over-budget frames under the validator are a whole-frame issue, so the rest of D18 moves to S6.

**The validator found a bug in the first S5.1 build.** Slot clears used fill mode with a scissor starting at x=14, and fill mode on a 16-bit surface needs 4-pixel alignment (undefined on hardware). Slot boxes now snap to 4-pixel columns; the next validator run showed 0 of these errors.

**Full benchmark vs S4b.2** (`...-p2-s5_1-all-...`, `bench_compare.py`): **4 steps over the gate**, in code this stage did not touch:

| Step | S4b.2 → S5.1 CPU ms | Where (BENCH_PROF against S4b.1, also profiler on) |
|---|---|---|
| particles 64 / 96 / 128 | 2.93 → 3.24 / 3.69 → 4.22 / 4.55 → 5.19 (+11 to +14 %) | `draw` 3.81 → 4.35 ms at 128: the particle renderer |
| textures 2 | 5.76 → 6.21 (+7.8 %) | `mesh_light` 0.58 → 0.78 ms; textures 1/4/8 +0.5 to +3.8 % |
| everything else | within ±5 % (most −0.5 to −4 %) | |

- **The profiler was on in this run and off in S4b.2**, which accounts for ~0.1 ms.
- **The rest is most likely data layout (D26 family).** Static data grew by 11 KB (the benchmark's menu copy and the views), which moves every static array. The 128-particle pool, which spans most of the 8 KB direct-mapped D-cache, now starts at cache offset 0x0F18. The RDP is slightly less busy than before (1.42 vs 1.60 ms at 128 particles).
- **This is not proven.** It is tracked as D33 and re-checked with the S5.2 build; a same-ROM A/B settles it if it persists.

`docs/benchmarks/2026-09-24-p2-s5_1-all-debug-a3d.csv` is the comparison point for S5.2.

## Phase 2 · S5.2 HUD, overlay and styles (2026-09-24, debug build, Analogue 3D)

The demo HUD and the debug overlay now use cached UI layers:
- the HUD as two `HudPanel`s, refreshed at ~6 Hz with at most 2 lines re-rendered per frame and a drop shadow;
- the overlay with one slot per row.

Two styles were added (Classic, Minimal), selectable live from Settings → UI Style ([UI.md](UI.md)).

**Bench = UI** (`docs/benchmarks/2026-09-24-p2-s5_2-ui-debug-a3d.csv`, profiler off, so no `BENCH_PROF` rows). CPU ms:

| Step | CPU avg / max | Note |
|---|---|---|
| cached menu, Debug style (10) | 10.24 / 12.4 | as in S5.1 (10.28) |
| cached menu, Classic (20) | 10.37 / 12.5 | +0.13 ms: 8 gradient bands and a 2 px frame |
| cached menu, Minimal (30) | 10.34 / 12.6 | +0.10 ms |
| HUD direct, every frame, with shadow (40) | 15.97 / 18.4 | 13 text prints per frame |
| HUD cached (41) | 10.56 / 15.5 | **−5.4 ms**; p99 22.1 ms, 1 % low 45 FPS: a refresh frame can overrun |

- **The cached HUD costs about 0.6 ms per frame on average.** That is the step's CPU minus the cached static menu step's, which shares the scene. It compares with 1.1–1.4 ms for the old demo HUD in S0, which had no shadow and fewer glyphs. The S5 target of ≤ 0.4 ms is not reached.
- **Refresh frames still spike** by ~3 ms, even with the 2-line budget, because the shadow doubles each line's glyphs. Two ways down: a budget of 1, or a backdrop instead of the shadow (the Classic style's HUD already uses backdrops).
- **Bench = All vs S5.1** (`...-s5_2-all-...`): **0 regressions.**
  - Textures swung back −7 to −13 % (S5.1's +7.8 % was layout); lights, shadows and objects +2 to +4 %.
  - Against S4b.2, particles 64–128 are still +11 to +16 % (D33). The particle update is up ~10 % as well, which is pure CPU. The pool no longer aliases the render stack's D-cache sets in this build, so data layout alone does not explain it; code placement (the update is outside the hot-text block) is the next suspect. A same-ROM A/B is planned.

`docs/benchmarks/2026-09-24-p2-s5_2-all-debug-a3d.csv` is the comparison point for the next stage.

## Phase 2 · S5.3 dialog system and text box (2026-09-24, debug build, Analogue 3D)

Dialog conversations are compiled from JSON into `.dlg` banks and shown by a `TextBox` ([DIALOG.md](DIALOG.md)). The text box renders each page once into a cached layer, then draws the typewriter reveal as copy-mode blits of that page.

Bench = UI gained two steps (the `dialog` profiler slot; `dialog_us` appended to `BENCH_PROF`):
- **50**: the demo conversation at reading pace (a scripted reader waits 0.4 s per finished page, 1 s per choice list);
- **51**: skipping (A every 3 frames, so a new page is laid out and rendered every few frames: the worst case).

**Bench = UI** (`docs/benchmarks/2026-09-24-p2-s5_3-ui-debug-a3d.csv`, profiler on):

| Step | `dialog_us` avg | CPU avg / max ms | p99 ms | 1 % low FPS |
|---|---|---|---|---|
| cached menu, static (10), for reference | — | 10.30 / 12.3 | 17.0 | 58.8 |
| dialog, reading pace (50) | **297** | 10.32 / 15.9 | 17.1 | 49.4 |
| dialog, skipping (51) | **534** | 10.81 / 15.8 | 22.1 | 45.0 |

(ares measured 450 / 658 µs: the emulator's timings are only indicative.)

- **A reading text box costs 0.3 ms per frame** on average, about the same CPU as an open static menu. The per-frame work doesn't depend on the text length: a few rectangles (box, frame, name plate, choice box) and two or three blits.
- **A new page costs one layout and one text render** of up to ~130 glyphs, up to ~5.5 ms in that frame (CPU max 15.9 ms against ~10.3 for a quiet frame). CPU never passes 16.7 ms, but when skipping (a page every ~6 frames) p99 frame time reaches 22 ms, the same pattern as the menu's change steps (3, 5, 7, 13: p99 21–24 ms with CPU max 17–18 ms). That is frame pacing around busy frames, which S6 takes up (D19). A render budget for pages (lay out on one frame, render on the next) is the fix if it shows in play.
- **Against S5.2** (`...-s5_2-ui-...`): 0 regressions at 5 % / 0.15 ms on the 14 shared steps, although the profiler was on in this run and off in the reference.

`docs/benchmarks/2026-09-24-p2-s5_3-ui-debug-a3d.csv` is the UI comparison point; `...-s5_2-all-...` stays the Bench = All reference.

## Phase 2 · S6.1 engine core (2026-09-24, debug build, Analogue 3D)

The frame loop and hardware init moved from `main.c` to `src/engine/engine.c`, and the screen and guard-band literals to `engine_config.h` ([ENGINE.md](ENGINE.md)). No behaviour change was intended; the hot-text block kept its size. Bench = All: `docs/benchmarks/2026-09-24-p2-s6_1-all-debug-a3d.csv` (profiler **on**, ~0.1 ms per frame; the S5.2 and S4b.2 references ran with it off).

- **Against S5.2: 0 regressions.** Most steps are 1–4 % faster; lights −4 to −6 %, particles 64–128 −7 to −10 %.
- **D33 mostly gone.** Against S4b.2 (before the slowdown), particles 32–128 are −1.4 / +2.7 / +5.1 / +5.1 % (+0.19 and +0.23 ms at 96 and 128), of which ~0.1 ms is the profiler. In S5.1–S5.2 they were +11 to +16 %. Nothing in the particle code changed, so this is layout again: moving the loop code shifted every later function. The same-ROM A/B (S6.3) still decides whether the particle update should join the hot-text block.
- Projected shadows (2): +1.5 % against S5.2, +5.5 % (+0.6 ms) against S4b.2, flagged by the 5 % gate with the profiler's share inside it. Watch it in S6.2.
- Textures −4 to −6 % and objects −0.3 to −1.9 % against S4b.2.

`docs/benchmarks/2026-09-24-p2-s6_1-all-debug-a3d.csv` is the comparison point for the next stage.

## Phase 2 · S6.2 frame pacing (2026-09-24, debug build, Analogue 3D)

The 30 FPS cap is libdragon's `display_set_fps_limit()` instead of a busy-wait, `dt` comes from `display_get_delta_time()`, the Z-buffer from `display_get_zbuf()`, and a vblank handler records how many vblanks each frame stays on screen ([ENGINE.md](ENGINE.md), "Pacing and time"). Bench = All: `docs/benchmarks/2026-09-24-p2-s6_2-all-debug-a3d.csv` (profiler on), now with a `BENCH_PRESENT` row per step.

**What reaches the screen** (the new measurement):

| Where | Presented frames | Shown for 1 / 2 / 3 vblanks | Late |
|---|---|---|---|
| demo, quiet view, 60 FPS (CSV dump) | 256 | 256 / 0 / 0 | 0 |
| every Bench = All step at 60 FPS (22 steps) | 239 each | 239 / 0 / 0 | 0 |
| objects 32 (57.7 FPS) | 240 | 231 / 9 / 0 | 9 |
| objects 48 (38.7 FPS) | 239 | 107 / 132 / 0 | 132 |
| objects 64 (29.1 FPS) | 239 | 0 / 225 / 14 | 239 |

- **D19 is a loop artefact, not a visible one.** In the same demo dump the loop still ranged 12.4–20.9 ms (the triple-buffer pattern), yet every frame was on screen for exactly one vblank. Since `dt` now follows the display rather than the loop, animation and physics no longer inherit the loop's jitter either.
- **Over budget, frames repeat in whole vblanks**, and the presentation rows show how many: at 38.7 FPS about half the frames are held for 2 vblanks. That is the measurement to watch for stutter from now on; loop p99 alone misreads it (step 0's loop p99 rose to 17.6 ms while all its frames were on time).
- **30 FPS** (checked in ares, and visually on the A3D): every frame 2 vblanks, the wait all inside `wait_display`, `limiter` 0.

**Against S6.1: 0 regressions.** Most steps are 1–3 % faster, projected shadows −5.7 % (back within 0.5 % of S4b.2) and particles 96–128 −6 %. The near-idle steps (step 0, fill rate) gained 0.08–0.14 ms, under the gate: the benchmark's status-line text (`hud_us` 444 → 515 µs) and `update` (+10 µs), code S6.2 didn't touch, so layout again (the engine file grew and everything linked after it moved).

**Z-buffer at the top of RDRAM:** no measurable RDP change on the A3D (objects 64, the most Z-heavy step: RDP busy 11.00 → 11.00 ms). Kept, since it costs nothing and frees the malloc heap of 150 KB of long-lived data. (`heap_used` doesn't move: libdragon counts top-of-RAM allocations as used.)

**Boot (D32):** the demo boot's `BOOT` rows show no slow start (16.67 ms frames and 0.1 ms audio from the first second). D32 was only ever seen in boot-to-benchmark (`BENCH=1`) runs; that case is checked separately.

### D32: the slow start after reset

Two boot-to-benchmark runs of the S6.2 code:
- `docs/benchmarks/2026-09-24-p2-s6_2-d32-bootbench-debug-a3d.csv`, starting at once: step 0 (the empty scene) CPU 1.19 ms and RDP 1.39 ms against 1.01 and 0.95 in the demo-launched run, step 1 CPU +13 %; every later step normal.
- `...-d32-bootbench-settle-debug-a3d.csv`, holding the empty scene until 15 s after reset: identical content every second, so the `BOOT` rows isolate time since reset.

| Seconds after reset | draw (CPU) | update | audio | RDP busy |
|---|---|---|---|---|
| 1–6 | 0.58 ms | 0.08 | 0.09 | 1.26–1.33 ms |
| 8–13 | 0.43 ms | 0.06 | 0.07 | 0.90 ms |

For ~7.5 s after every reset the same work costs ~35 % more CPU, ~47 % more RDP and ~25 % more audio mixing (an RSP job), then drops within one second. The demo boot shows the same window (seconds 1–7). Nothing in the engine changes at that moment and ares shows nothing, so it is the A3D or the cart after reset. The mixer's 4.1 ms from the original report is gone. After the settle, step 0 measures 0.91 ms CPU and 0.95 ms RDP, like a demo-launched run.

### D34: libdragon's queue pointer on the stack's cache sets

The two boot ROMs above differ only by the settle code (448 bytes, never run during the steps), yet every mesh-heavy step of the second is 7–12 % slower (`mesh_tris` +14 %, RDP unchanged). `BENCH_LAYOUT` and `nm` show why: libdragon's command-queue pointer (`rspq_cur_pointer`, read and written by every rdpq command) moved from D-cache set 0x1750 to 0x1920, onto the render stack's sets (≈0x1880–0x1CF0), so each triangle refetches both. Until S6.3 pins hot static data, compare mesh-heavy steps only between builds with the same layout, or inside one ROM.

`docs/benchmarks/2026-09-24-p2-s6_2-all-debug-a3d.csv` is the comparison point for the next stage.

## Phase 2 · S6.3 hot data pinned (2026-09-24, debug build, Analogue 3D)

The static data every drawing loop touches (libdragon's command queue and rdpq state, the triangle formats, fog, the profiler and stats counters, the particle pool, the shadow scratch, the floor grid) is pinned to fixed D-cache colours away from the render stack by `src/engine/hot_data.ld`, and `tools/hot_data.py` checks it in CI ([HARDWARE.md](HARDWARE.md), "Hot data"). Two boot-to-benchmark runs (with the D32 settle), profiler on:
- `docs/benchmarks/2026-09-24-p2-s6_3-all-bootbench-debug-a3d.csv`: the pinned build;
- `...-s6_3-all-bootbench-pad448-debug-a3d.csv`: the same build with `make LAYOUT_PAD=448`, 448 bytes of unused code moving all data after it, the shift that cost 7–12 % in D34.

**Layout stability: the two builds agree within ±0.5 %** on every step but one (objects 32, at the edge of the frame budget: −1.7 %); fill rate +1.1 %, i.e. 0.01 ms. Before S6.3 the same shift moved every mesh-heavy step by 7–12 %.

| Against | Mesh-heavy steps (lights, textures, shadows, objects) | Particles 32–128 | Other |
|---|---|---|---|
| the slow build of D34 (queue pointer on the stack) | −6..−10 %; objects 32 back to 60 FPS (17.8 → 12.6 ms) | −2.5..−3 % | fill rate −3..−4 % |
| the fast build of D34 (queue pointer just off the stack by luck) | ±2 % | −3..−5.5 % | fill rate −6..−8 % |
| S4b.2, before D33 (profiler off there) | shadows −3..−7 % | **−3.5..−5.5 %** | |

- **D33 is closed:** particles are faster than before the slowdown, although this run carries the profiler's ~0.1 ms. `hot_data.py` showed the particle pool on 47 of the particle loop's stack lines in every earlier build.
- The floor grid (58 stack lines before) is pinned too, but Bench = All draws no floor; the demo's `floor` slot shows it.
- The pads cost 9–14 KB of RAM (`rom_budget.py` now counts gaps between sections).

`docs/benchmarks/2026-09-24-p2-s6_3-all-bootbench-debug-a3d.csv` is the comparison point for the next stage. With the render path's static data pinned, boot-to-benchmark runs (unattended, `make BENCH=1`) compare directly with it.

## Phase 2 · S6.4 D18 root-caused: the RDP validator tears the display (2026-09-24, debug build, Analogue 3D)

Two boot-to-benchmark runs of Bench = UI, identical except for the validator (`make BENCH=1 BENCH_KIND=UI [BENCH_VALIDATOR=1]`). The UI bench still has the pre-S5 direct-menu steps (n = 0–4), the path that used to flicker. The engine now counts **torn** flips: framebuffer flips that happen after the VI started scanning the picture ([ENGINE.md](ENGINE.md), "Pacing and time").

| Step (n) | Validator on: FPS | late / torn of ~240 | worst torn half-line | Validator off: FPS | late / torn |
|---|---|---|---|---|---|
| direct menu, idle (0) | 46.8 | 67 / 26 | 90 | 60.0 | 0 / 0 |
| cached menu, idle (10) | 59.8 | 0 / 12 | 116 | 60.0 | 0 / 0 |
| direct, cursor moves (1) | 46.8 | 68 / 28 | 86 | 60.0 | 0 / 0 |
| cached, cursor moves (11) | 59.2 | 3 / 28 | 112 | 60.0 | 0 / 0 |
| direct, value changes (2) | 46.7 | 69 / 28 | 90 | 60.0 | 0 / 0 |
| cached, value changes (12) | 58.6 | 5 / 34 | 110 | 60.0 | 0 / 0 |
| direct, tab switches (3) | 48.9 | 54 / 26 | 88 | 60.0 | 0 / 0 |
| cached, tab switches (13) | 59.7 | 1 / 46 | 160 | 60.0 | 0 / 0 |
| direct, close/reopen (4) | 51.2 | 43 / 14 | 90 | 60.1 | 0 / 0 |
| cached, close/reopen (14) | 60.1 | 0 / 23 | 116 | 60.0 | 0 / 0 |
| Classic / Minimal styles (20, 30) | 58.4 / 58.2 | 6–8 / 34–45 | 178 / 190 | 60.0 | 0 / 0 |
| HUD direct / cached (40, 41) | 47.0 / 60.1 | 66 / 20, 0 / 0 | 88, — | 60.0 | 0 / 0 |
| dialog reading / skipping (50, 51) | 59.6 / 60.0 | 1 / 8, 0 / 1 | 408, 36 | 60.0 | 0 / 0 |

- **With the validator: 952 libdragon `VI WARNING: __vblank_interrupt outside of vblank period` lines; without it: 0** (and 0 in every earlier run without the validator). The user saw the lower-screen flicker return in the validator runs, with the scene or the menu changing.
- **Cause (libdragon):** `rdpq_debug` validates each RDP buffer inside the RSP and RDP interrupt handlers with interrupts disabled (`__rdpq_trace_fetch` → `__rdpq_trace_flush`, marked "FIXME: remove this", unchanged in upstream preview). Validation of a command-heavy buffer takes milliseconds, the vblank interrupt waits, and the display flips `VI_ORIGIN` mid-picture: the lines below the flip show the new frame. Text is command-heavy, which is why menus showed it first and why S5.1's cached menu (fewer commands) seemed to fix it. The only step with 0 torn flips is the cached HUD, which issues almost no text commands per frame.
- **Frame overruns are not the cause:** under the validator the cached-menu steps run at ~60 FPS with 0–5 late frames and still tear 12–46 times; without it every step presents all frames on time with 0 torn.
- **Validator off, against S5.3** (`...-s5_3-ui-...`): every UI step −4 to −8 % CPU, 0 regressions; the direct-menu steps now hold 60 FPS.

Captures: `docs/benchmarks/2026-09-24-p2-s6_4-ui-validator-bootbench-debug-a3d.csv` and `...-s6_4-ui-bootbench-debug-a3d.csv` (the libdragon warnings are in the raw USB logs only). Resolution: tearing while RDP Check is on is expected and documented ([DEBUGGING.md](DEBUGGING.md)); the engine's torn-frame counter shows it. `docs/benchmarks/2026-09-24-p2-s6_3-all-bootbench-debug-a3d.csv` stays the Bench = All comparison point.

## Phase 2 · S7 scene owns physics and colliders (2026-09-24, debug build, Analogue 3D)

Boot-to-benchmark Bench = All (`make BENCH=1`, 15 s settle), then the demo. In the demo the ball casts its shadow, is selected and held, and lands on the moved platform; the Demo↔Benchmark fade works both ways; no asserts or RSP errors. Against S6.3 (`bench_compare.py`, 5 % / 0.15 ms gate):

| Step | S6.3 CPU ms | S7 CPU ms | Δ | FPS |
|---|---|---|---|---|
| objects 8 / 16 / 24 | 3.92 / 6.68 / 9.42 | 4.15 / 7.14 / 10.10 | +5.9 / +6.9 / +7.2 % | 60 |
| objects 32 | 12.60 | 17.11 | +35.8 % | 60.0 → 56.8 |
| objects 48 / 64 | 24.82 / 32.97 | 26.21 / 34.81 | +5.6 % | 40.3 → 38.1, 30.3 → 28.7 |
| lights 0 / 1 / 2 / 4 | 6.69 / 6.82 / 6.95 / 7.33 | 7.12 / 7.31 / 7.52 / 8.02 | +6.4 / +7.2 / +8.2 / +9.4 % | 60 |
| textures 1–8 | 5.23–5.49 | 5.71–5.98 | +8.8 to +9.2 % | 60 |
| shadows off / blob / projected | 6.72 / 7.32 / 11.13 | 7.19 / 7.82 / 11.56 | +7.0 / +6.8 / +3.9 % | 60 |
| particles 32–128 | 2.06–4.35 | 2.14–4.47 | +2.8 to +3.9 % | 60 |
| idle, fill-rate 1–8 | 0.88–0.91 | 0.96–0.99 | +0.07 ms (under the noise floor) | 60 |

16 steps over the gate. **None of it is S7's code:** the benchmark scene has no objects, bodies or scene colliders, so S7 adds two empty loops per frame there. The per-stage profile (`BENCH_PROF`) places the cost:

- `mesh_tris`, the per-triangle loop, is unchanged (−0.5 %).
- The per-object part of `objects` outside the cull, light and triangle slots grew by **21.6 µs per object**, and `mesh_light` by **3.7 µs per object per point light**. The HUD's text costs 40–60 µs more in every step.
- **D-cache:** `SceneObject` grew from 56 to 72 bytes, so `Scene.camera` and `Scene.lighting` moved 512 bytes into the struct. In the benchmark scene they went from colours 0x1680–0x1908 to 0x18A0–0x1B28, onto the render stack's hot sets (D26's ≈0x1880–0x1CF0); the point lights now share lines with `mesh_draw`'s own frame. `mesh_draw` reaches both through pointers, which `tools/hot_data.py` does not follow. The triangle loop also re-reads the `Mesh` struct (group index range, index and vertex pointers) every triangle, and the pillar's `Mesh` moved from 0x1EA8 to 0x00B0, next to the pinned rdpq state.
- **I-cache:** `bench_draw`, the unpinned per-object loop around `mesh_draw`, now shares 36 I-cache lines with the mesh phase (0 in S6.3). `tools/hot_text.py` checks the phase's callees, not the loop that calls it.
- The same ROM's Debug-tab Objects run, with the pillar's vertex data at another heap colour (0x0E50 instead of 0x0490), agrees within 1 %: heap placement is not the cause.

S6.3's `LAYOUT_PAD` check shifted code only; the static data kept its colours. S7 is the first stage to resize static data the draw path reads. Filed as **D35**, fixed in S7.1. Captures: `docs/benchmarks/2026-09-24-p2-s7-all-bootbench-debug-a3d.csv` (the USB log also holds the Objects run from the Debug tab).

## Phase 2 · S7.1 per-object draw path pinned (D35) (2026-09-24, debug build, Analogue 3D)

Four boot-to-benchmark Bench = All runs (`make BENCH=1`, 15 s settle). The S7.1 code was measured before and after pinning libdragon's command-buffer switch, each time plain and with `make LAYOUT_PAD=448`, which moves every function and static variable that is not pinned by 448 bytes. Reset Soak ×10 in the demo: heap delta 0 B.

| Run | Build | vs S6.3 (5 % gate) | Notes |
|---|---|---|---|
| 1 | S7.1a: camera and lighting copies pinned, `Mesh` reads in locals, per-object loops pinned | 3 steps over: objects 32 +5.3 % (every frame still on time), particles 64 / 96 +5.7 / +5.1 % | vs S7: 0 regressions; objects 32 17.11 → 13.27 ms (56.8 → 59.8 FPS), mesh, light and shadow steps −5 to −9 % |
| 2 | S7.1a + `LAYOUT_PAD=448` | 0 | 1–4 % faster than run 1 in every step, idle included |
| 3 | S7.1: run 1 + the buffer switch pinned | **0** | mesh steps −3.9 to +1.5 %, textures −0.2 to −2.6 %, objects 32 12.17 ms (−3.4 %) at 60 FPS |
| 4 | S7.1 + `LAYOUT_PAD=448` | 0 | particles within ±1 % of run 3; mesh steps 1.5–2.8 % faster |

- **D35 fixed.** Run 1 against S7 removes the per-object (+21.6 µs) and per-light (+3.7 µs per object) costs S7 had added, and objects 32 is back at 60 FPS.
- **Runs 1 and 2 exposed one more layout effect.** libdragon's command buffers are 2 KB, so `rspq_next_buffer` runs every ~20–30 triangles and clears the next buffer with `memset`. `hot_text.py` listed it as a rare path. Unpinned, its ~40 lines fell on the shadow code in S6.3 and on the particle code in S7 and S7.1a (+3–4 % there). It is pinned since run 3, and the particle steps of runs 3 and 4 agree within ±1 %.
- **What still moves with layout (runs 3 and 4):**
  - The heap's vertex data (D26). In the plain build the pillar's vertices (heap colour 0x0490) overlap the pinned camera copy's matrix and frustum. `mesh_cull` goes 95 → 67 µs and the per-object setup ~90 µs for 16 objects: about 6 µs per object, ~2 % of a mesh step. The pinned per-triangle work (`mesh_tris`, `mesh_light`) agrees within ±0.5 %. The P3.1 vertex cache fixes this.
  - The benchmark's status text, which is cold libdragon code: `hud` 466 → 431 µs.
- **Against S6.3** a flat ~0.1 ms per frame remains: `hud` +50 µs, `update` +10–20 µs (S7's physics and sync steps and the moved update code), and ~5 µs for the two out-of-line object loops. It reads as +10 % in the 1 ms idle and fill-rate steps and +2–5 % in the particle steps; the particle renderer itself is within +1 %.

Captures: `docs/benchmarks/2026-09-24-p2-s7_1a-all-bootbench-debug-a3d.csv` and `...-s7_1a-...-pad448-...` (runs 1–2), `...-s7_1-all-bootbench-debug-a3d.csv` (run 3, the new Bench = All comparison point) and `...-s7_1-...-pad448-...` (run 4).

## Phase 2 · S8 settings module (2026-09-24, debug build, Analogue 3D)

Boot-to-benchmark Bench = All, then the demo: a walk-through of every tab, Cancel, Reset Scene with shadows and point lights on, and Debug → Menu Sweep (25 items, 126 options). No asserts. S8 does not touch the draw path.

- **Against S7.1: 0 regressions.** Every step is 1.2–4 % faster: objects 16 6.71 → 6.55 ms, objects 32 12.17 → 11.88 ms, projected shadows 10.70 → 10.57 ms.
- The gain is layout, not S8's code. The pillar's heap vertex data moved to colour 0x0650, off the pinned camera copy's lines (D26). S7.1's `LAYOUT_PAD=448` build had the same heap colour and the same result (objects 16: 6.54 ms). The idle and fill-rate steps are 3–7 % faster from the HUD text's cold code alone.

Capture: `docs/benchmarks/2026-09-24-p2-s8-all-bootbench-debug-a3d.csv` (the new comparison point).

## Phase 2 · S9 input: players, contexts, lowest-latency polling (2026-09-25, debug build, Analogue 3D)

Demo walk-through with the debug ROM: menu, D-Up/D-Down (all seven overlay pages, the new Input page), the dialog (the shortcuts stay quiet while it is open), a Controls remap onto D-Up, the Latency choices, and a second controller: it shows on the Input page, its Start opens the menu and only it drives the menu, its B launches the ball. No asserts. Then boot-to-benchmark Bench = All and Bench = Latency from the Debug tab.

**Input lag, Bench = Latency** (floor + 16 pillars, plus a CPU burn; lag = vblanks from the controller read a frame used to the vblank it reached the screen, over the 240 measured frames):

| Load (CPU) | Classic (latest, render ahead) | Low (fresh, render ahead; default) | Lowest (fresh, low-latency pacing) |
|---|---|---|---|
| light (9.6 ms) | 60.0 FPS, lag **3.00** | 60.0 FPS, lag **2.00** | 60.0 FPS, lag **1.00** |
| +4 ms (16.5 ms) | 59.0 FPS, lag 2.08 | 58.6 FPS, lag 2.05 | 30.0 FPS, lag 2.00 |
| +8 ms (21.8 ms) | 45.8 FPS, lag 2.38 | 45.6 FPS, lag 2.34 | 30.0 FPS, lag 2.00 |

- The A3D's controller read arrives **0.69 ms** after its vblank (ares: 1.76 ms). The fresh-read wait costs 0.57 ms of idle time per frame in a light scene and 0.02–0.05 ms once the CPU is the bottleneck (the read is already in); no wait timed out.
- Lowest removes a vblank of lag while a frame fits the budget and halves the frame rate when it does not; Classic and Low converge once the CPU is late, because frames no longer queue.
- `input` (`input_poll`: four pads sampled and mapped to four players' actions) costs **70–83 µs** per frame; `update` fell by ~35 µs (input left it).

**Bench = All against S8: 20 steps +8–11 % CPU, objects 32 60 → 56.1 FPS. Not S9's code: the pillar's vertex data (D26).** `BENCH_PROF`: `mesh_tris` +12–13 % (objects 16 4.27 → 4.85 ms), `mesh_light` +9 %, the textured boxes' `mesh_cull` +20–36 %, particles' draw +3–9 %; the empty scene and fill-rate steps are flat (0.92 → 0.94 ms). `BENCH_LAYOUT`: S9's larger static data moved the heap by 38 KB, and the pillar's vertices (1,600 bytes, read for every triangle) went from D-cache colour 0x0650 (clear of everything hot; S8's gain was this) to 0x1BB0–0x21F0, which covers the mesh phase's stack lines (0x1750–0x1DC0) and wraps onto the pinned rspq/rdpq/profiler state (0x0000–0x01F0). S9.1 places mesh geometry by colour.

Captures: `docs/benchmarks/2026-09-25-p2-s9-all-bootbench-debug-a3d.csv`, `docs/benchmarks/2026-09-25-p2-s9-latency-debug-a3d.csv`. The comparison point stays S8 until S9.1.

## Phase 2 · S9.1 mesh geometry by colour, input sync AUTO (2026-09-25, debug build, Analogue 3D)

Three boot-to-benchmark Bench = All runs and a Bench = Latency run. `mesh_finalize()` now puts each geometry block at a fixed D-cache colour, inside a window (0x0520–0x0F1F) that is clear of the render stack and of the pinned data the mesh phase reads. `BENCH_LAYOUT` shows the pillar's vertices at colour 0x0520 and its indices at 0x0B60 in every build. After run 2 the default input sync became `INPUT_SYNC_AUTO`: wait for the vblank's controller read only while the CPU work is under 70 % of the budget.

| Run | Build | vs S8 (5 % gate) | Notes |
|---|---|---|---|
| 1 | S9.1a: geometry by colour | 8 steps over: particles 64–128 +7.7 to +9.8 %, textures 1–8 +6.6 to +8.3 %, objects 32 at 58.8 FPS | mesh steps +3.4 to +4.2 % (S9: +8 to +11 %) |
| 2 | S9.1a + `LAYOUT_PAD=448` | 1 over: objects 32 CPU +13.7 %, at 60.1 FPS | 2–6 % faster than run 1 in the mesh, texture and particle steps: vs S8, mesh steps +1.1 to +2.1 %, textures +1.2 to +2.1 %, particles +3.8 to +4.2 % |
| 3 | S9.1: run 1 + `INPUT_SYNC_AUTO` | 7 over: particles 64–128 +7.0 to +8.7 %, textures 1, 2 and 8 +5.2 to +6.5 %, objects 32 at 59.7 FPS | **vs S9: 0 regressions.** Mesh, light and shadow steps −6 to −7 %; objects 32 56.1 → 59.7 FPS, 48 37.8 → 40.1, 64 28.5 → 30.2. Mesh steps vs S8: +2.3 to +3.1 % |

- **The geometry no longer moves.** `mesh_tris` at 16 pillars: S8 4.27 ms, S9 4.85, run 1 4.54, run 3 4.40, run 2 4.39. A static-data change can no longer put the pillar's vertices on the render stack's lines (S9: +13 %).
- **`INPUT_SYNC_AUTO`.** In run 1 the fresh-read wait (0.4–0.6 ms of idle time in light steps) also ran in the heavy steps. At 32 pillars it made frames end late, and the audio mix then waited behind them (D38): 58.8 FPS, `audio` 2.9 ms. AUTO skips the wait while the average CPU work is at or above 70 % of the budget: 151 of 240 frames at 32 pillars, 7 at 48, 6 at 64, none in the lighter steps, where it waits like FRESH.
- **What still differs from S8 is not the geometry:**
  - **Particles +7–9 % (+4 % in run 2).** Since S9 the particle renderer costs 23.6 µs per particle. S6.3–S8 measured 20.8–21.5 µs, and run 2 21.8 µs. Every function and variable of the particle phase is pinned, and `hot_text.py` and `hot_data.py` report the same placement as in S8, so the cost follows something the tools don't track. Filed as D37; S10 measures it with libdragon's time accounting (interrupt time, CPU waits on the RSP).
  - **Textures +5–6.5 % (+1–2 % in run 2).** The texture upload path is unpinned by design ([HARDWARE.md](HARDWARE.md)). The textured boxes' `Mesh` structs (6.4 KB of face groups and materials, read per group) are benchmark statics, and 90 of their lines share colours with the mesh stack in this build. Across the S6.3–S9.1 builds the textures steps' `draw` has ranged 4.65–5.34 ms.
  - **Objects 32: 59.7 FPS** (1 of 240 frames late), `audio` 2.2 ms. The step sits at the 60 FPS edge: a frame that ends late makes the next audio mix wait for the RSP. That wait is 0.1–0.6 ms or 2.2–3.2 ms depending on the build (S7.1, S8 and run 2 the first, S7, S9 and runs 1 and 3 the second), and 6 ms at 48 pillars and 10 ms at 64 in every build since S6. Filed as D38.
- **Heap:** each geometry block is 8 KB-aligned and starts at its colour, and the bytes before it stay unused: +22 KB in the benchmark scene (799 → 821 KB).

**Input lag, Bench = Latency** (the S9 scene and loads):

| Load (CPU) | Classic (latest, render ahead) | Low (AUTO, render ahead; default) | Lowest (fresh, low-latency pacing) |
|---|---|---|---|
| light (9.3 ms) | 60.0 FPS, lag **3.00** | 60.0 FPS, lag **2.00** | 60.0 FPS, lag **1.00** |
| +4 ms (15.0 ms) | 59.9 FPS, lag 2.21 | 59.8 FPS, lag 2.16 | 30.0 FPS, lag 2.00 |
| +8 ms (21.4 ms) | 46.6 FPS, lag 2.38 | 46.5 FPS, lag 2.39 | 30.0 FPS, lag 2.00 |

Low now keeps up with Classic near the budget (S9 with FRESH: 58.6 vs 59.0 FPS) and keeps its vblank of lag in light scenes. At +4 ms AUTO skipped 38 of 240 waits; in the other frames the read was already in (3 µs of waiting on average).

Captures: `docs/benchmarks/2026-09-25-p2-s9_1a-all-bootbench-debug-a3d.csv` and `...-s9_1a-all-bootbench-pad448-...` (runs 1–2), `...-s9_1-all-bootbench-debug-a3d.csv` (run 3, the new Bench = All comparison point), `...-s9_1-latency-debug-a3d.csv`.

## Phase 2 · S10 particle blend modes (2026-09-25, debug build, Analogue 3D)

Boot-to-benchmark Bench = All, now 28 steps (Particles gained an all-alpha step, param 1128, and a two-and-two step, 2128), then the demo: bursts with the new smoke, RDP Check on while bursting and in the menu, and the physics ball at 60 and 30 FPS (for S11). `BENCH_PROF` gained `particle_us` and `rsp_wait_us`, the CPU's spin-waits on the RSP from libdragon's time accounting.

| Particles step | CPU ms | `particle_draw` µs | RDP busy ms | RSP wait µs |
|---|---|---|---|---|
| 32 additive | 2.27 | 1155 | 1.17 | 308 |
| 64 additive | 3.05 | 1854 | 1.26 | 300 |
| 96 additive | 3.85 | 2545 | 1.36 | 307 |
| 128 additive | 4.68 | 3260 | 1.47 | 286 |
| 128 alpha (1128) | 4.69 | 3279 | 1.47 | 307 |
| 64 + 64 (2128) | 4.70 | 3277 | 1.48 | 309 |

- **Alpha costs what additive costs**, on the CPU and the RDP, and two batches with a blender change in between cost nothing measurable. Against S9.1 the particle steps are −1.7 to +2.7 % (the step's longer description line costs the HUD ~70 µs); the renderer costs 21.9 µs per particle (S9.1: 23.6, S8: 20.8, by `draw`).
- **D37, one candidate ruled out:** the CPU waits for the RSP a constant ~0.3 ms per frame in these steps, whatever the particle count, so the per-particle cost is CPU work, not waiting.
- **Mesh steps +3.0 to +4.9 % against S9.1 (each under the gate), objects 32 at 57.3 FPS (59.7); not S10's code,** which runs nothing new in those steps. `mesh_tris` is +7 % (objects 16: 4.40 → 4.72 ms, ~116 CPU cycles per drawn triangle). Every mesh-phase function moved by exactly 160 bytes (the particle renderer at the head of the hot-text block grew), so the phase's I-cache layout is the same pattern shifted; its data, geometry and stack sit on the same D-cache colours (`hot_data.py`, `BENCH_LAYOUT`); and the CPU waits 56–65 µs per frame for the RSP. The same kind of move as the particles in S9: per-primitive costs change between builds in a way the cache tools don't capture. D37 now covers both.
- **D38, measured:** at 32 and 48 pillars the frame waits 4.0 and 7.2 ms for the RSP, of which 3.1 and 6.4 ms in the audio mix; the other ~0.9 ms is spent at full command buffers, against ~60 µs in the lighter steps.
- **RDP Check** was clean with smoke, fire and the menu, apart from one burst of errors in the frame it started (commands already in the RDP's buffer, seen without their setup; DEBUGGING.md). The screen tore while it was on (D18: 230 late vblanks), as documented.
- **Demo:** the smoke looks right on the A3D, and the ball behaved the same at 60 and 30 FPS ("framerate fine").

Capture: `docs/benchmarks/2026-09-25-p2-s10-all-bootbench-debug-a3d.csv` (the new Bench = All comparison point).

## Phase 2 · S11 physics on hardware (2026-09-25, debug build, Analogue 3D)

The demo's ball relaunched five times, twice at 60 FPS and three times at 30 FPS (Settings → Frame Rate). Debug builds log `BALL,rest` once the ball has stayed grounded for 0.5 s.

| Frame rate | Launch to rest | Bounces (≥ 60 units/s) | At rest, y |
|---|---|---|---|
| 60 FPS | 2.23 s, 2.22 s | 4, 4 | −65.0 |
| 30 FPS | 2.23 s, 2.23 s, 2.23 s | 4, 4, 4 | −65.0 |

The host simulation of the same launch gives 2.23 s at dt = 1/60 and 1/30 s (2.24 s at the NTSC frame times). Physics steps at a fixed 1/60 s, so the frame rate only changes when the result is seen. Before the resting-contact fix (D39), `grounded` flipped every step at rest and was never set in a 30 FPS frame; the ball looked the same either way. No benchmark: S11 does not touch the render path. Capture: `docs/benchmarks/2026-09-25-p2-s11-ball-debug-a3d.csv`.

## Phase 2 exit (S13): start of Phase 2 → exit (2026-09-25, debug build, Analogue 3D)

Bench = All at the start of Phase 2 (`docs/benchmarks/2026-09-23-baseline-debug-a3d.csv`) against the exit build (S12's code: a boot-to-benchmark run with the D32 settle and the profiler **on**, which costs ~0.1 ms the baseline did not pay). `bench_compare.py`: **all 26 steps faster, 0 regressions.** Every step that fits the budget presented all 239 measured frames on time, with 2 vblanks of input lag.

| Step | FPS | CPU avg ms | CPU change | RDP busy ms | 1 % low FPS |
|---|---|---|---|---|---|
| empty scene | 60 → 60 | 1.20 → 0.92 | −23 % | 1.11 → 0.95 | 55.5 → 59.6 |
| objects 8 | 60 → 60 | 4.53 → 4.03 | −11 % | 2.36 → 2.20 | 54.6 → 59.4 |
| objects 16 | 60 → 60 | 7.88 → 6.85 | −13 % | 3.63 → 3.44 | 51.0 → 59.6 |
| objects 24 | 59.9 → 60 | 11.35 → 9.64 | −15 % | 4.95 → 4.64 | 48.0 → 59.5 |
| objects 32 | 54.6 → 58.6 | 18.09 → 16.15 | −11 % | 6.16 → 5.87 | 42.8 → 57.0 |
| objects 48 | 36.7 → 39.4 | 27.27 → 25.39 | −7 % | 8.85 → 8.43 | 28.4 → 38.8 |
| objects 64 | 27.6 → 29.7 | 36.21 → 33.67 | −7 % | 11.19 → 10.99 | 21.4 → 29.3 |
| particles 32 / 64 / 96 / 128 | 60 → 60 | 2.59 / 4.07 / 5.60 / 7.21 → 2.24 / 2.99 / 3.76 / 4.55 | −14 / −27 / −33 / −37 % | 1.28–1.60 → 1.17–1.46 | 56.6–57.6 → 58.8–59.2 |
| particles 128 alpha, 64 + 64 (new in S10) | 60 | 4.57, 4.58 | — | 1.47 | 59.4, 58.8 |
| lights 0 / 1 / 2 / 4 | 60 → 60 | 7.91–8.37 → 6.85–7.36 | −12..−13 % | 3.64–3.72 → 3.45–3.46 | 51.0 → 59.5 |
| textures 1 / 2 / 4 / 8 | 60 → 60 | 7.54–7.72 → 5.58–5.74 | −26 % | 2.45 → 1.93 | 54.5 → 59.3–59.5 |
| shadows off | 60 → 60 | 8.06 → 6.89 | −15 % | 3.68 → 3.49 | 51.0 → 59.6 |
| shadows blob | 60 → 60 | 8.99 → 7.50 | −17 % | 4.85 → 4.66 | 48.0 → 59.5 |
| **shadows projected** | **40.5 → 60** | 24.70 → 11.18 | **−55 %** | 7.21 → 5.25 | 32.0 → 59.5 |
| fill rate 1 / 2 / 4 / 8 layers | 60 → 60 | 1.14–1.15 → 0.95–0.96 | −17 % | 2.82–14.71 → 2.66–14.52 | 57.1 → 59.4–59.5 |

**Headlines**
- **Every step needs less CPU, 7 to 55 %,** and every step that fits the budget shows each frame for exactly one vblank (1 % lows 48–57.6 → 57.0–59.6 FPS).
- **Projected shadows 40.5 → 60 FPS** for 16 casters (S3, S6.3). **Particles −14 to −37 %**, now also alpha-blended at the same cost (S3, S6.3, S10). **Textures −26 %** (S3).
- **Objects:** 24 pillars hold 60 FPS with 7 ms to spare (9.6 ms). 32 pillars went 54.6 → 58.6 FPS (6 of 239 frames late): at that load the audio mix waits ~3 ms for the RSP (D38, 4.0 ms of RSP waits per frame), which held 32 at 60 FPS in some builds (S6.3, S7.1, S8) and not in others. 48 and 64 pillars +2 FPS.

**Outside the benchmark:**

| Measure | Phase 2 start | Exit | Stages |
|---|---|---|---|
| Demo quiet-view CPU | 8.0 ms (floor 2.8, objects 2.0, audio 1.3, HUD 1.1) | **4.1–4.7 ms** (draw 3.73, update 0.21, audio 0.08), with the S0 test sphere the start did not have | S3, S5.2, S6, S7.1 |
| Reset Scene leak (Reset Soak ×10) | 13.5–20 KB per reset | **0 B** (964,592 → 964,592 B) | S1 |
| Demo heap | 913,544 B after boot | ~866 KB after init; 964,592 B once the menu has been opened (its 98 KB text cache) | S4 (−101 KB of meshes), S5 (+98 KB cache), S9.1 (+~22 KB placement) |
| Start menu (Bench = UI, validator off) | 4.07 ms per frame open | 0.33 ms idle; frames that re-render text (cursor move, value change, tab switch) peak at 16.3–17.5 ms in the benchmark's floor + 16 pillars scene (~9.8 ms), about 12 ms over the demo's view | S5 |
| Input lag, light scene | 3 vblanks | 2 (default), 1 (Lowest) | S9, S9.1 |
| Audio with music | 1.3 ms per frame | 0.08 ms in the quiet view | S4b.2 |
| Physics | verified in ares only | A3D: at rest in 2.22–2.23 s at 60 and 30 FPS, as in the host simulation | S11 |

Measured: the quiet view from the BOOT rows of two demo boots (seconds 10–19, after the A3D's slow start; frame minus the display wait, so the upper value includes the ~0.5 ms input wait); the menu from Bench = UI (0 regressions against S6.4); the soak from the Debug tab. Captures: `docs/benchmarks/2026-09-25-p2-s13-all-bootbench-debug-a3d.csv`, `...-s13-ui-debug-a3d.csv`, `...-s13-soak-debug-a3d.csv`, `...-s13-demo-boot-debug-a3d.csv`. The exit criteria and their results are in ROADMAP_v2 §6.3.

## Phase 3 kickoff (2026-09-25)

Phase 3 (ROADMAP_v2 §7) is measured against the Phase 2 exit: `docs/benchmarks/2026-09-25-p2-s13-all-bootbench-debug-a3d.csv` (Bench = All, 28 steps), `...-p2-s13-ui-debug-a3d.csv` (Bench = UI) and the quiet view of `...-p2-s13-demo-boot-debug-a3d.csv` (4.1–4.7 ms). Stages commit their CSVs as `docs/benchmarks/<date>-p3-s<N>-...-a3d.csv`; each becomes the next stage's comparison point, and the Phase 3 exit compares against the Phase 2 exit files.

## Phase 3 · S1 measurement: transform vs submission, heap placement (2026-09-25, debug build, Analogue 3D)

Runs (`make BENCH=1`, boot to Bench = All, 15 s settle):

| File | ROM | What |
|---|---|---|
| `...-p3-s1-all-bootbench-debug-a3d.csv` | S1 | Bench = All: this stage's reference |
| `...-p3-s1-mesh-debug-a3d.csv` | S1, same boot | Bench = Mesh from the Debug tab (18 steps) |
| `...-p3-s1-all-bootbench-heappad-debug-a3d.csv` | S1 + `HEAP_PAD=0x100040` | every heap block 1 MB + 64 B further into RDRAM; code, symbols and static data identical |
| `...-p3-s1-all-bootbench-aa-debug-a3d.csv` | S1 again | a first `HEAP_PAD` build whose pad GCC had deleted (its `BENCH_META` says `heap_pad=1048640`, its `BENCH_LAYOUT` rows show the heap unmoved): the same layout booted twice |
| `...-p3-s1-mesh-rdplog-ares.csv` | S1 + `BENCH_RDPLOG=1`, ares | golden triangle hashes of the 18 Mesh steps ([DEBUGGING.md](DEBUGGING.md)) |

**Against the Phase 3 start (S13): 0 regressions.** Every mesh step is 3–6 % faster (`mesh_tris` at 16 pillars 4.66 → 4.36 ms) with the heap at the same addresses in both `BENCH_LAYOUT` rows. S1 added only debug code to `mesh_draw` (a skip branch, 10 instructions, otherwise the same code with renamed registers) and to the benchmark's pinned object loop. Objects 32 is 60.1 FPS with CPU 12.40 ms (S13: 58.6 FPS, 16.15 ms): in S13 the audio mix waited 3.0 ms for the RSP (D38) and here it did not, a threshold effect that flips between builds.

**Noise floor.** The A/A pair (the same layout, two boots) matches within ±0.3 % on every `BENCH_PROF` slot and ±0.4 % CPU, except where D38's wait is active (objects 32–64: CPU ±2 %, `mesh_tris` ±1.3 %).

**D37: not RDRAM placement.** Moving the heap by 1 MB (framebuffers, the RDP command buffers, libdragon's queue, textures, the pillar's geometry at its fixed colour) left every step's CPU within ±0.2 % (fill rate 8: +0.01 ms), RDP time unchanged, and every per-primitive slot within ±0.5 % (`mesh_tris` at 48/64 ±1.3 %, as in the A/A pair). The 6 % that S1 moved against S13 came with an unchanged heap and an unchanged loop body, so what moves per-primitive costs between builds is where code sits, beyond what `hot_text.py` models; the next candidate is code that runs while a phase draws but is not in its model, the interrupt handlers (ROADMAP_v2 S12).

**Transform vs submission (Bench = Mesh, one ROM).** A variant and its not-submitted twin run the same transforms, culls and lighting; the second skips `rdpq_triangle()`:

| Shape | n | Drawn tris | `mesh_tris` µs | not submitted | Submission share | per drawn triangle: all / engine / submission |
|---|---|---|---|---|---|---|
| pillars | 16 | 253 | 4,353 | 1,937 | 55.5 % | 17.21 / 7.66 / 9.55 |
| pillars | 32 | 506 | 8,430 | 3,850 | 54.3 % | 16.66 / 7.61 / 9.05 |
| pillars | 64 | 1,011 | 16,915 | 7,613 | 55.0 % | 16.73 / 7.53 / 9.20 |
| spheres | 16 | 467 | 16,088 | 11,615 | 27.8 % | 34.45 / 24.87 / 9.58 |
| spheres | 32 | 935 | 31,851 | 23,300 | 26.8 % | 34.07 / 24.92 / 9.15 |
| spheres | 64 | 1,867 | 63,519 | 46,478 | 26.8 % | 34.02 / 24.89 / 9.13 |

- libdragon's submission (`rdpq_triangle()`: the CPU converts the corners and writes the triangle to the RSP queue) costs 9.1–9.6 µs (~870 cycles) per triangle for both shapes, more than the engine's own work on a pillar. A vertex cache cannot reduce it.
- A pillar's engine share, 7.6 µs per drawn triangle, is mostly its three corner transforms: planar groups are lit once per face (3.1 µs per drawn triangle, outside `mesh_tris`).
- A sphere's engine share, 24.9 µs, is its per-triangle lighting (7.9 µs; curved groups light inside the triangle loop) and the transform of all 60 triangles to cull about half by winding: 180 corner transforms for 29 drawn triangles.
- Fog adds 4.8–5.2 µs per drawn triangle (mixed shapes: the per-corner fog factor and the larger shaded commands).
- The mixed variants, 16–64 objects: 27.6–28.5 µs per drawn triangle, 32.6–33.7 with fog.

**S3's target from this split.** The drawn triangles of a pillar use 25 unique vertices for 48 corners (−48 % transforms), a sphere's 72 for 180 (−60 %). At 1.6–2.1 µs per corner (transform, divide, clip tests and copies, estimated from the code) that is −13 to −21 % `mesh_tris` per drawn triangle on pillars and −16 to −22 % on spheres. S3's acceptance stays −12 % on pillars and becomes −15 % on spheres (was −25 %): a sphere's lighting stays per triangle until S5, and submission is a quarter of its cost. Build-to-build moves of this size (above) mean S3 is judged inside one ROM, with the current path still selectable.

## Phase 3 · S2a the audio mix's RSP wait and the frame queue (D38) (2026-09-25, debug build, Analogue 3D)

Bench = RSP (boot to benchmark, pillars with the demo's music), two rounds, then the S2a defaults through Bench = All, Audio, Latency, Overload, UI and a Reset Soak in one session. Files: `...-p3-s2-rsp-round1-bootbench-...`, `...-rsp-round2-bootbench-...`, `...-p3-s2-{all-bootbench,audio,latency,overload,ui,soak}-debug-a3d.csv`.

**Round 1: the audio mix was the victim, not the cause.** Mixing without waiting (`mixer_try_play`) removed the audio slot's wait (48 pillars: `audio` 6.2 → 0.5 ms), but the wait moved into the triangle submission (`mesh_tris` +5.2 ms, `rsp_wait` unchanged at 6.5 ms): the RSP was a frame behind, and whichever call reached it first waited. Clearing the Z-buffer with an RDP fill instead of libdragon's fence and RSP DMA changed nothing at 48–64 pillars and cost 3 ms of audio wait at 32 (the RDP work it adds). Every mix-start sample at 48+ pillars found the RSP running and the RDP busy with commands pending. libdragon's source gave the cause: after each frame's `SYNC_FULL` the RSP sends nothing more until the RDP has finished that frame (HARDWARE.md), and the CPU can run only 2 KB ahead of it.

**Round 2: the frame queue** (ENGINE.md) records each frame and submits it whole:

| Pillars | sync mix (pre-S2) | async mix | frame queue + async mix |
|---|---|---|---|
| 32 | 60 FPS, CPU 12.26 ms, `rsp_wait` 0.19 | 12.16 ms | 60 FPS, **10.85 ms**, 0 |
| 48 | 40.7 FPS, 24.54 ms, 6.93 | 41.5 FPS, 24.05 ms | **60.0 FPS**, 15.54 ms, 0 |
| 64 | 30.6 FPS, 32.65 ms, 9.53 | 31.2 FPS, 32.00 ms | **40.0 FPS**, 20.61 ms, 0 |

Adding the RDP Z clear to the queue changed nothing (±0.05 ms CPU, +0.5 ms RDP), so it was dropped. Input lag at these steps: 2.28 → 2.00, 2.58 → 2.27, 3.00 → 3.00 vblanks.

**S2a defaults (frame queue, async mix) against S1, Bench = All: 0 regressions, every step faster or equal.** Objects 48 40.6 → 60.0 FPS (CPU 24.62 → 15.36 ms, −38 %), objects 64 30.6 → 40.0 FPS, objects 32 12.40 → 10.59 ms (6.1 ms spare at 60 FPS). Mesh, light, texture and shadow steps −11 to −14 %, particles −22 to −26 %, fill rate unchanged (RDP −0.24 ms). `rsp_wait` 0 in every step. `mesh_tris` per drawn triangle 17.25 → 14.12 µs at 16 pillars: without the ring buffer, libdragon no longer switches and clears a 2 KB uncached buffer every 20–30 triangles.

- **Audio:** 0 starved polls in all 67 steps (All, Audio, Latency, Overload, UI). The music loop no longer pops (a generator bug: the placeholder tune's "seamless loop" crossfade made it jump from ~0 to −17 % of full scale at every wrap; `tools/gen_placeholder_audio.py`, `demo.wav` regenerated).
- **Frames:** 0 torn frames anywhere. Late frames fell (objects 48 114 → 0, objects 64 229 → 120, Latency 8 ms steps 69 → 0).
- **Input lag** (vblanks, BENCH_PRESENT): Bench = UI 2.8–2.9 → 2.0, objects 32 2.85 → 2.0, Latency Low+4 ms 2.16 → 2.0. **Longer where the RDP's share of the frame is large**, because the RDP now starts a frame only once the CPU has recorded all of it: Classic+4 ms 2.21 → 3.0, Classic+8 ms 2.38 → 2.97, Low+8 ms 2.39 → 2.97, objects 48 2.58 → 2.97 (at 60 instead of 41 FPS), objects 64 3.02 → 3.50. Lowest (low-latency pacing) is unchanged at 1.0 / 2.0 / 2.0. S2b submits the frame in segments to win this back.
- **Memory:** Reset Soak ×10: 0 B. Each queue keeps its largest frame (~100 bytes per triangle): the demo's heap after the benchmarks was 1,172,112 B against 964,592 B at S13 (+207 KB). S2b releases queue memory on scene switches.
- **Mix start (`BENCH_RSPSTATE`):** with the frame queue, the RDP is idle at almost every mix start (48 pillars: busy 6 of 239 samples, against 239 of 239 before). `SP_PC` sampling was dropped: the A3D reported every sample in the first 256 bytes of IMEM, ares anywhere.

## Phase 3 · S2b frame-queue segments measured, queue memory released (2026-09-25, debug build, Analogue 3D)

**Segments.** A build submitting each frame in segments (every 8 drawn meshes and between `scene_draw()`'s phases) ran Bench = All, Latency and RSP (`...-p3-s2b-segments-*`). Bench = RSP compared it in one ROM with the single segment:

| Pillars | one segment: CPU / lag | segments: CPU / lag |
|---|---|---|
| 32 | 10.95 ms / 2.00 vblanks | 11.24 ms (+2.6 %) / 2.00 |
| 48 | 15.87 ms / 2.93 | 16.40 ms (+3.3 %) / 2.76 |
| 64 | 20.98 ms / 3.50 | 21.55 ms (+2.7 %) / 3.50 |

Bench = Latency was no better (Classic and Low with 4–8 ms burns 2.9–3.0 vblanks either way, Lowest 1.0 / 2.0 / 2.0). The RSP cannot forward frame N+1 before the RDP has finished frame N, and the lag added in S2a is frames queuing ahead in the triple buffer once the CPU keeps up with the display, which Latency = Lowest already prevents. Segments were dropped.

**Kept:** the queues come from a pool of four (lowest finished first) and are destroyed on scene switches. Final build (`...-p3-s2b-all-bootbench-...`, `...-p3-s2b-soak-...`): Bench = All within ±1.7 % of S2a in every step, 0 regressions; Reset Soak ×10 0 B; the demo's heap after two benchmark runs 1,025,744 B (S2a 1,172,112, S13 964,592: the demo's own frame queues are ~61 KB). The benchmark was entered and left three times and the dialog opened with no fault. In ares one demo tour in four froze with no crash output (the screen stopped ~10 emulated seconds before the log); the other three, all earlier builds and the A3D session ran clean, so it is taken for an emulator hiccup. This Bench = All is S3's comparison point.

## Phase 3 · S3a vertex cache (P3.1) (2026-09-25, debug build, Analogue 3D)

Runs (`make BENCH=1`, boot to Bench = All, 15 s settle):

| File | ROM | What |
|---|---|---|
| `...-p3-s3-all-bootbench-debug-a3d.csv` | S3a | Bench = All: this stage's reference |
| `...-p3-s3-mesh-debug-a3d.csv` | S3a, same boot | Bench = Mesh from the Debug tab, 24 steps: variants 6 and 7 are pillars and spheres without vertex reuse (every corner transformed, as before S3) |
| `...-p3-s3-all-bootbench-pad448-debug-a3d.csv` | S3a + `LAYOUT_PAD=448` | every unpinned function and static variable 448 bytes further |
| `...-p3-s3-mesh-rdplog-ares.csv` | S3a + `BENCH_RDPLOG=1`, ares | triangle hashes of the 24 Mesh steps |

**Golden captures: identical.** The 18 steps S1 captured have the same triangle hashes (`rdp_log_to_hex.py --golden`), in all four triangle formats, and each no-reuse step hashes the same as its twin: the vertex cache hands libdragon the same triangles bit for bit.

**Vertex reuse in one ROM (Bench = Mesh).** `mesh_tris` per drawn triangle, every corner transformed (variants 6, 7) → each visible group's vertices transformed once:

| Shape | n | µs per drawn triangle | CPU ms | FPS |
|---|---|---|---|---|
| pillars | 16 | 14.42 → **10.87 (−24.6 %)** | 5.82 → 4.86 | 60 → 60 |
| pillars | 32 | 14.43 → **10.84 (−24.9 %)** | 10.66 → 8.78 | 60 → 60 |
| pillars | 64 | 14.42 → **10.76 (−25.4 %)** | 20.42 → 16.70 | 40.0 → 44.4 |
| spheres | 16 | 32.41 → **22.05 (−32.0 %)** | 16.64 → 11.65 | 60 → 60 |
| spheres | 32 | 32.17 → **22.14 (−31.2 %)** | 32.14 → 22.66 | 31.1 → 43.6 |
| spheres | 64 | 32.10 → **22.08 (−31.2 %)** | 62.98 → 44.16 | 15.9 → 22.6 |

- S3's targets (−12 % on pillars, −15 % on spheres) are exceeded, and so is S1's estimate (−13 to −21 %, −16 to −22 %): a saved transform is worth 2.5 µs on a pillar and 2.8 µs on a sphere (the estimate assumed 1.6–2.1).
- **Against S1's split** (per drawn triangle, all / engine / submission): pillars 17.21 / 7.66 / 9.55 → 10.87 / 4.31 / 6.56, spheres 34.45 / 24.87 / 9.58 → 22.05 / 15.52 / 6.53. Submission fell with S2's frame queue (no 2 KB ring to switch and clear); the engine's share is S3's: −44 % on pillars, −38 % on spheres, whose 7.5 µs of per-triangle lighting stays until S5.
- Mixed shapes (all four triangle formats): 27.6–28.5 → 18.3–18.8 µs per drawn triangle, with fog 32.6–33.7 → 21.5–21.9 (−34 % against S1).

**Bench = All against S2b: 0 regressions.**
- Objects 8–64 −12.7 to −18.0 % CPU (objects 32 10.60 → 8.83 ms, objects 64 40.0 → 43.1 FPS), lights −13.5 to −14.9 %, shadows −9.5 to −14.7 %. `mesh_tris` per drawn triangle 14.1–14.4 → 10.7–11.1 µs.
- Textures +0.2 to +2.5 %: the boxes' `mesh_tris` −7 to −9 % (a face's two triangles share only two corners), but the time around the texture uploads, unpinned libdragon code (D25), +0.2 ms at 8 textures.
- Particles +1.8 to +4.0 % (the renderer +5.9 %) and fill rate +0.02 ms. In the `LAYOUT_PAD=448` build the particle steps are within ±0.6 % of S2b, so this is layout (D37: all the particle phase's code and data are pinned).

**`LAYOUT_PAD=448`: not within ±2 %.** Against the plain build, objects 32–64 +5.2 to +5.9 % and lights 4 +7.1 % (4 over the 5 % gate), the other mesh steps +3.7 to +4.8 %; `mesh_tris` per drawn triangle +2.0 to +3.7 % (textures 1 +5.2 %); particles −3.3 to −3.6 %. At 16 pillars `objects` is 3,987 → 4,207 µs: `mesh_light` +77 µs (+10 %), `mesh_tris` +59 (+2.1 %), the rest of the per-object work +88 (+22 %), about 14 µs per pillar. That is the D26 remainder, which the vertex cache did not remove: the pillar's `Mesh` struct (a static in `mesh_defs.c`, its ten face groups read once per group) covers colours 0x167C–0x185C in the plain build and 0x183C–0x1A1C with the pad, where the per-triangle stack frames are (`rdpq_triangle_rsp` 0x1940–0x1A30, `fill_records` 0x1998–0x1A60, `mesh_draw` 0x1A60–0x1C60, from `hot_data.py`'s stack model). Each group read evicts stack lines the next triangle needs. S3b places the face groups and materials with the geometry, at its fixed colour.

## Re-baseline: 3Dos 1.7.0 with Unleashed+ is the reference (2026-12-02, debug build, Analogue 3D)

The project resumed after two months. The first ROM run was `build/a3d-s3b.z64`, byte for byte the ROM measured on 2026-09-26, and it did not reproduce that run:

| Same ROM (S3b plain) | 2026-09-26 | 2026-12-02 |
|---|---|---|
| Empty scene: CPU / RDP | 0.94 / 0.70 ms | 0.95 / 0.42 ms |
| Objects 16: CPU / RDP | 4.93 / 3.18 ms | 4.44 / 2.41 ms (−9.9 % / −24 %) |
| Objects 32: CPU | 8.85 ms | 7.81 ms (−11.8 %) |
| Objects 64 | 41.9 FPS, 16.74 ms | 60.0 FPS, 14.65 ms |
| Particles 128: CPU | 3.52 ms | 3.13 ms (−11.1 %) |
| Textures 8: CPU | 5.00 ms | 4.73 ms (−5.4 %) |
| Fill rate 8 layers: RDP | 14.27 ms | 13.46 ms |
| `mesh_tris` per drawn triangle (pillars) | 10.87 µs | 9.22 µs |

- **Cause: the console's timing mode.** The Analogue 3D runs 3Dos 1.7.0 with its new **Unleashed+** overclock selected. September's firmware version and mode were never recorded (the checklist of ROADMAP_v2 §11.2 asks for it; from now on every section names them).
- **What changed and what did not.** Work that stays in the CPU and its caches barely moves (the empty scene's CPU time +1 %, `mesh_light` −4 %, `mesh_cull` −3 %). Faster: everything that writes RDP commands (`mesh_tris` −15 %: libdragon's triangle submission 6.56 → 5.13 µs per triangle, the engine's share 4.31 → 4.09), the particle renderer (−18 %), and the RDP itself (a frame's fixed cost 0.70 → 0.42 ms, a blended full-screen layer 1.69 → 1.63 ms, 16 pillars 3.18 → 2.41 ms).
- **Decision (the developer's, 2026-12-02): Unleashed+ on 3Dos 1.7.0 is the benchmark reference from now on.** The CSVs dated 2026-09 are records of the earlier mode and are no longer comparison points: a result is only compared with a run of the same sitting. The numbers no longer describe a stock N64.
- **Baselines measured again today**, each ROM booted once (`BENCH=1`, 15 s settle):

| File | ROM | Role |
|---|---|---|
| `2026-12-02-p3-start-p2s13-all-bootbench-debug-a3d.csv` | Phase 2 exit (`9fe0905`, rebuilt today) | the Phase 3 start reference |
| `2026-12-02-p3-s3a-all-bootbench-debug-a3d.csv`, `...-s3a-all-bootbench-pad448-...` | S3a (`build/a3d-s3.z64`, `a3d-s3-pad448.z64` of 2026-09-25) | S3b's comparison point and its layout check |
| `2026-12-02-p3-s3b-all-bootbench-debug-a3d.csv`, `...-s3b-all-bootbench-pad448-...`, `...-s3b-mesh-...` | S3b (`build/a3d-s3b.z64`, `a3d-s3b-pad448.z64` of 2026-09-25) | this stage |

**Phase 3 so far, in the new reference (start → S3b):** every step is faster, 0 regressions. Objects 16 6.13 → 4.44 ms (−27.6 %), objects 32 11.13 → 7.81 ms, objects 48 45.5 → 60 FPS, **objects 64 34.4 → 60 FPS** (29.08 → 14.65 ms), lights and shadows −25 to −28 %, textures −12 to −15 %, particles −14 to −18 %, the empty and fill-rate steps −5 to −7 %. The relative gains match what September's mode showed stage by stage; the frame-rate ceilings are higher because the RDP and the submission are faster.

## Phase 3 · S3b face groups and materials placed with the geometry (D26) (2026-12-02, debug build, Analogue 3D, 3Dos 1.7.0 Unleashed+)

`mesh_finalize()` now writes a draw header, the face groups and the materials at the start of each mesh's geometry block, at the block's fixed D-cache colour; `mesh_draw()` and the projected shadows read only `mesh->draw` from the `Mesh`. The vertex cache moved to colours 0x1120–0x173F, so a block too big for the geometry window has 1 KB of clean colours after it. The ROMs are the ones built on 2026-09-25; CI (1,402 host checks) and the golden RDP captures (24 of 24 identical, `...-p3-s3-mesh-rdplog-ares.csv`) passed then and again today.

**Acceptance: a `LAYOUT_PAD=448` build within ±2 % on the mesh steps. Met.** Plain build against padded build, CPU, both S3a and S3b measured in this sitting:

| Steps | S3a: pad448 vs plain | S3b: pad448 vs plain |
|---|---|---|
| Objects 8–64 | +4.0 to +7.0 % | **+0.5 to +0.8 %** |
| Lights 0–4 | +4.6 to +8.0 % | **+0.2 to +0.7 %** |
| Shadows off / blob / projected | +4.9 / +4.1 / +5.5 % | **+0.7 / +0.6 / +1.6 %** |
| Particles 32–128 | −1.9 to −4.0 % | +0.4 to +1.3 % |
| Textures 1–8 | +2.0 to +3.6 % | −2.1 to −3.1 % |
| Empty, fill rate | 0 to −1.0 % | 0 to −1.0 % |

- **D26 is fixed.** In S3a the pad moves the pillar's `Mesh` struct onto the per-triangle stack frames and costs 14 µs per pillar (objects 16: `mesh_light` +77 µs, `mesh_tris` +62 µs, the per-object rest +88 µs; the same microseconds as in September, so this penalty does not depend on the timing mode). In S3b the same pad changes objects 16 by +22 µs in all (`mesh_tris` +1.0 %).
- **The particle steps stopped moving too** (S3a −4 % with the pad, S3b +0.4 to +1.3 %), although S3b does not touch the particle path: its only change there is `mat4_mul_vec3` now sitting first in the camera code, 64 bytes away from `particle_draw`'s first line (the collision `hot_text.py` reported while S3b was built). One data point for D37.
- **Textures still move by 2–3 %**, in the padded build's favour this time. The texture upload path is unpinned by design, and the benchmark's textured boxes are separate `Mesh` structs whose `draw` pointers are read once per object.

**Against S3a, same sitting: 0 regressions.** Mesh, light and shadow steps −0.4 to +0.3 % (objects 32 7.81 → 7.81 ms), particles −1.9 to −3.7 %, textures +0.2 to +2.7 %, empty and fill-rate steps unchanged. Heap in the benchmark +3 KB (853 → 856 KB at 16 pillars): the headers, groups and materials in six geometry blocks. No torn frame, no late frame and no audio gap in any step.

**Vertex reuse in one ROM (Bench = Mesh, S3b):** `mesh_tris` per drawn triangle, every corner transformed (variants 6, 7) → each visible group's vertices once:

| Shape | n | µs per drawn triangle | CPU ms | FPS |
|---|---|---|---|---|
| pillars | 16 | 12.55 → **9.22 (−26.5 %)** | 5.30 → 4.40 | 60 → 60 |
| pillars | 32 | 12.44 → **9.13 (−26.6 %)** | 9.51 → 7.78 | 60 → 60 |
| pillars | 64 | 12.48 → **9.08 (−27.3 %)** | 18.32 → 14.60 | 45.0 → 60 |
| spheres | 16 | 28.76 → **19.54 (−32.1 %)** | 14.75 → 10.39 | 60 → 60 |
| spheres | 32 | 28.76 → **19.62 (−31.8 %)** | 28.87 → 20.17 | 34.6 → 48.0 |
| spheres | 64 | 28.72 → **19.56 (−31.9 %)** | 56.32 → 39.13 | 17.7 → 25.5 |

Per drawn triangle, all / engine / submission: pillars 9.22 / 4.09 / 5.13 µs, spheres 19.54 / 14.48 / 5.06 µs (September's mode: 10.87 / 4.31 / 6.56 and 22.05 / 15.52 / 6.53). libdragon's submission is still more than half of a pillar's triangle cost.

The S3b Bench = All capture is the next stage's comparison point; the Phase 3 exit compares against `2026-12-02-p3-start-p2s13-all-bootbench-debug-a3d.csv`.

## Phase 3 · S12a benchmark kinds from one list, the object loop driven by a table (2026-12-02, debug build, Analogue 3D, 3Dos 1.7.0 Unleashed+)

The first stage built by a stage agent in a worktree, reviewed by a second agent and integrated on a wave branch (ROADMAP_v2 §7.7). It changes how the benchmark is put together, not what it draws: the kinds come from one `BENCH_KINDS` list, Bench = Mesh lives in its own file behind `bench_kind.h`, and the pinned object loop `bench_draw_objects` reads an instance table instead of deciding per kind (752 → 216 bytes; the hot text 24.9 → 24.4 KB, the mesh phase 15.1 → 14.6 KB). A boot ROM can run several kinds after one reset (`BENCH_KIND="ALL MESH"`). `MAX_STEPS` is 48 and a menu item holds 24 choices.

**The sitting:** an anchor first (the S3b ROM again), then S12a plain and S12a with `LAYOUT_PAD=448`, each a playlist of All and Mesh from one reset. Files: `2026-12-02-p3-s12a-anchor-s3b-all-bootbench-...`, `...-p3-s12a-all-bootbench-...`, `...-p3-s12a-mesh-bootbench-...`, and the two `...-pad448-...` files.

- **Noise floor.** The anchor against the same ROM's run 90 minutes earlier: 27 of 28 steps equal to the last digit printed, one +0.2 %.
- **Golden RDP captures: 24 of 24 identical**, for the agent's branch and again for the integrated tree.
- **Against the anchor (S3b): 0 regressions.** Objects, lights and shadows +0.4 to +1.4 % (objects 32 7.81 → 7.86 ms; `mesh_tris` +0.8 %, the object loop itself +8 to +30 µs per frame), textures −0.4 to −1.1 %, particles +0.6 to +2.9 % (at most +0.06 ms: the benchmark HUD's status text, cold code, +8 to +32 µs per frame), empty and fill rate 0 to +1.1 %. Triangles, uploads and heap (856 KB at 16 pillars) are the same in every step; no torn or late frame, no audio gap.
- **`LAYOUT_PAD=448` against plain:** objects +1.0 to +1.1 %, lights +0.8 to +1.3 %, shadows +0.8 to +1.1 %, textures −0.2 to +0.2 %, particles +0.9 to +2.5 %; the empty and fill-rate steps +2.1 to +3.1 %, which is +0.03 ms of HUD text (the known cold-code effect). Mesh steps within ±2 %: accepted.
- **Bench = Mesh, same ROM, second in the playlist:** within −0.7 to +0.5 % of S3b's run from the Debug tab, and the reuse table is unchanged (pillars 12.6 → 9.2 µs per drawn triangle, −26.4 to −27.3 %; spheres 28.7 → 19.5 µs, −32 %). The fogged mixed steps (variant 5) are 3.5 to 3.9 % faster than in S3b (`mesh_tris` −4.5 %, `mesh_light` −5.4 %) with identical triangles and the same result in the padded build: a build-to-build move of the fog path the cache tools do not explain (D37).
- **What the review changed.** As delivered, the branch kept three per-instance arrays that the linker had put on the mesh phase's stack lines and on the pinned rdpq state. At integration they became one table of 32-byte entries pinned at D-cache colour 0x0920, in the 2 KB that used to be padding before the vertex cache (no RAM cost). A stack-frame padding trick that kept the old frame sizes was dropped: `bench_draw()`'s frame is 16 bytes lower than in S3b (`BENCH_LAYOUT draw_frame` 0x807ffd80).
- **Cost:** static RAM +3.9 KB (640.0 → 643.9 KB: two `Menu` structs with 24 choice slots per item, the step list); heap unchanged.

The S12a Bench = All capture is the next stage's comparison point (as its anchor ROM: `build/a3d-s12a.z64` rebuilt from the commit).

## Phase 3 · S12b hygiene: D40, the menu text cache freed while the menu is closed (2026-12-02, debug build, Analogue 3D, 3Dos 1.7.0 Unleashed+)

Wave 1, first ROM of its sitting. A stage agent fixed D40 in the menu model (a tab with no enabled item has no cursor) and made the demo release the Start menu's text cache when the menu closes; a second agent reviewed it. The review also confirmed a soft lock that was already there (a reset or scene switch with the menu open left it open with no player driving it), fixed in the same stage: the demo's cleanup closes an open menu as Cancel.

**The sitting:** the anchor (the S12a commit rebuilt with the playlist All + UI), then S12b with the same playlist, then S12b's plain debug ROM for the checks that need a controller. Files: `2026-12-02-p3-s12b-anchor-s12a-all-bootbench-...`, `...-anchor-s12a-ui-...`, `...-p3-s12b-all-bootbench-...`, `...-p3-s12b-ui-bootbench-...`, `...-p3-s12b-demo-checks-...` (the `MEM`, `SOAK`, `SWEEP`, `FT` and `FTP` rows of the controller run).

- **Noise floor.** The anchor against the S12a run of that morning (same code, another build): 25 of 28 steps equal to the last digit printed, two +0.01 ms (+0.2 %), one fill-rate step −0.01 ms.
- **Against the anchor: 0 regressions; every step of All and UI is 0.6 to 2.2 % faster** with identical RDP times, triangles and uploads (empty 0.96 → 0.94 ms; objects 16 4.47 → 4.40, 32 7.86 → 7.75, 64 14.72 → 14.48 ms; the UI steps 6.17–7.23 → 6.05–7.16 ms). The stage is hot-neutral (`hot_map.py`: identical pinned layout) and changes no code the benchmark runs, so this is layout: the benchmark HUD's text is 17–24 µs per frame cheaper (cold code that moved, the known effect) and the pinned object loop 3.3 µs per pillar cheaper (objects 64: `objects` −214 µs, of which `mesh_tris` −83 µs), with the same code at the same addresses. A D37 data point: about 1.5 % on mesh steps from a change that moved only unpinned code. The padded twin was built and not needed (decision rule, ROADMAP_v2 §7.7).
- **Heap, demo, controller run.** Heap in use before the first menu open 926,000 B; peak while the menu is open 1,028,328 B; after five open/close cycles 930,088 B. Before this stage the 98,216 B of the cache (a 264×186 16-bit surface) stayed allocated after the first open for the rest of the session. The 4 KB that remain are not the cache (it is 98 KB and the peak shows it was freed); most likely the frame queues, which keep the size of their largest frame, and a frame that draws the menu is larger than a frame of the quiet scene. Not traced further.
- **The opening frame.** Every open now renders the whole tab (ares: `menu_draw` 2.8–3.0 ms where a reopen on the same tab took 0.4 ms). On the console the menu appeared complete on its first frame in all three UI styles, and both frame dumps (256 presented frames each, the second right after the five opens) show 0 frames shown late.
- **Menu Sweep:** `SWEEP,END,items=27,options=131`, no assert. **Reset Soak ×10:** `delta=0`.
- **The soft lock:** a second Reset Soak with Start pressed during the resets ended with the menu closed and usable. Its row reads `heap_before=1032832,heap_after=934616,delta=-98216`: the menu was open when the soak took its first sample and the cleanup released the cache, so the figure is the cache, not a negative leak.
- **Host tests:** 1,409 → 1,461 checks. The first 41 new ones were shown to fail on the old `menu.c` (19 failures).
- **Found, not fixed (D42):** with the RDP validator on, Bench = UI step 50 (the dialog box's reveal) reports 9 "texel outside of the tile in COPY mode" errors, identically on the stage and on its base.
- **Cost:** static RAM +0.6 KB of code; the hot-data pads moved by 7.7 KB (643.9 → 651.9 KB), which is where the linker happened to end, not a cost of the stage. ROM unchanged.

The S12b Bench = All capture is the comparison point for S4, the next ROM of the same sitting.

## Phase 3 · S4 runtime mesh assets, the mesh viewer, Bench = Assets (2026-12-02, debug build, Analogue 3D, 3Dos 1.7.0 Unleashed+)

Wave 1, second ROM of its sitting. Two stage agents built it against a loader contract fixed beforehand (`mesh_load.h`): S4a the pipeline (`assets/meshes/*.json` → `tools/mesh_build.py` → `rom:/meshes/*.mesh`, the loader, the exporter's JSON mode), S4b the mesh viewer scene and Bench = Assets. Each was reviewed by a second agent. The four test meshes (crate, barrel, rock, arch) were made in Blender 5.2.2 through the MCP server, from `assets/blender/engine_template.blend`.

**The sitting:** S4 against the S12b ROM before it (playlist All + Assets), then the plain debug ROM for the viewer. Files: `2026-12-02-p3-s4-all-bootbench-...`, `...-p3-s4-assets-bootbench-...`, `...-p3-s4-viewer-...` (the viewer's `VIEWER` rows from the console).

- **Against S12b (All): 0 regressions.** Objects +0.7 to +1.0 % (16: 4.40 → 4.43 ms, 64: 14.48 → 14.63), lights +0.6 to +0.9 %, shadows −1.1 to +0.9 %, textures −1.5 to −2.2 %, particles −0.4 to −1.3 %, empty and fill rate 0 to +1.1 %; RDP times identical. The stage is hot-neutral; the padded twin was built and not needed.
- **The loaded pillar against the C pillar, same ROM, consecutive steps** (the acceptance: within ±2 %):

  | Objects | C pillar CPU | `pillar.mesh` CPU | | `mesh_tris` C / loaded |
  |---|---|---|---|---|
  | 16 | 4.38 ms | 4.40 ms | +0.5 % | 2,334 / 2,333 µs |
  | 32 | 7.76 ms | 7.78 ms | +0.3 % | 4,626 / 4,626 µs |
  | 64 | 14.57 ms | 14.60 ms | +0.2 % | 9,169 / 9,168 µs |

  Both blocks are 2,336 bytes at colours 0x0520–0x0E40 and draw the same triangles; every mesh slot is equal to within 3 µs, and the 0.02 ms is the benchmark HUD's longer status text. A second run of the kind, started from the Debug tab afterwards, repeats every step within 0.02 ms.
- **The other files, 16 objects each** (CPU per frame, triangles drawn per frame, `mesh_tris` per drawn triangle; the empty frame is 0.95 ms):

  | Mesh | Vertices / triangles / groups | Block | CPU | Drawn | µs per triangle | Load |
  |---|---|---|---|---|---|---|
  | pillar (C or loaded) | 50 / 32 / 10 planar | 2,336 B | 4.38 ms | 253 | 9.2 | 1.64 ms |
  | platform | 24 / 12 / 6 planar | 1,200 B | 2.73 ms | 96 | 10.4 | 0.95 ms |
  | pyramid | 16 / 6 / 5 planar | 864 B | 2.11 ms | 35 | 12.4 | 0.72 ms |
  | crate (textured) | 24 / 12 / 6 planar | 1,200 B + a 2,248 B sprite | 4.28 ms | 96 | 15.0 | 4.03 ms with its sprite |
  | arch | 90 / 56 / 16 planar | 4,064 B (992 B past the clean colours) | 5.71 ms | 360 | 9.5 | 2.74 ms |
  | barrel | 48 / 60 / 1 curved + 2 planar | 2,128 B | 8.67 ms | 469 | 15.5 | 1.64 ms |
  | sphere | 72 / 60 / 6 curved | 3,024 B | 10.54 ms | 463 | 20.1 | 2.16 ms |
  | rock | 240 / 80 / 8 curved | 8,608 B (every D-cache colour) | 21.38 ms (46.6 FPS) | 697 | 27.4 | 5.83 ms |

- **Large meshes (the measurement S4 owed).** A block that runs 1 KB into the vertex cache's colours costs nothing measurable: the arch draws a triangle for 9.5 µs against the pillar's 9.2, with more groups per triangle. The rock is the expensive case, 27.4 µs per drawn triangle against the sphere's 20.1 (both lit per triangle): it is flat-shaded on a curved shape, so every triangle has three vertices of its own (240 vertices for 80 triangles; the sphere shares them, 72 for 60), and all of them are transformed whether or not their triangle faces the camera. Per drawn triangle that is 5.5 vertices against the sphere's 2.5. Lighting, which runs after the back-face test, costs the same per lit triangle in both (7.5 against 7.3 µs), so a block larger than the 8 KB D-cache shows no cost of its own in this measurement: the difference is the vertices. Block placement could not help a block that covers every colour anyway, so pooled placement stays in S12c; the remedy is fewer vertices (smooth shading, S5, turns the rock into 42 vertices and a 1.6 KB block) or splitting a prop into meshes under ~3 KB. The viewer shows a block past the clean colours in red.
- **The viewer on the console:** entered from Debug → Scene, all 13 entries (5 built-in, 8 files) stepped through, every file `ok`, the crate textured, orbit, zoom, light and atmosphere presets, the Input page showing the viewer's actions, back to the demo and in again. Draw time of one mesh at the viewer's scale (`VIEWER_DRAW`): platform 0.17 ms, pillar 0.31, crate 0.32, arch 0.49, barrel 0.64, sphere 0.67, rock 1.50 ms. No assert, no load failure.
- **In ares, before the sitting:** the viewer and Bench = Assets with the RDP validator on, 0 errors; a file with one byte changed shows `LOAD FAILED: crc` and an empty benchmark step; Reset Soak in the viewer on the textured crate 0 B; the viewer's default view against Blender renders from the same camera for the four Blender meshes (shape, proportions, colours and the crate's texture agree; the barrel's smooth sides are faceted until S5).
- **Host tests:** 1,461 → 1,904 checks (the loader 248, the viewer's pure logic 195). The tool's and the dialog compiler's self-tests run in CI.
- **What the reviews changed.** The loader and the tool accepted denormal floats, which raise an exception on the VR4300 at the first arithmetic on them (the host cannot show it): now flushed by the tool and rejected by the loader. The texture-size rule ignored TMEM's 8-byte rows. In Blender 4.2 and later every material came out as a cut-out (found by running the exporter in Blender). The viewer's block colour did not wrap for blocks over 8 KB.
- **Cost:** static RAM +38.3 KB (651.9 → 690.2 KB: code +16.9 KB with the loader's 2.75 KB, data +13.1 KB of which 11.5 KB is the viewer's `Scene`, bss +6.6 KB); the release ROM 464 → 496 KB; eight mesh files (21 KB) and one sprite in the ROM. Heap: nothing at boot or in the demo; in the viewer 65 KB of HUD cache plus the loaded mesh (2.2–9.9 KB for these files, at most ~20.7 KB at the mesh limits).

The S4 Bench = All capture is the next comparison point (anchor ROM for Wave 2: the S4 commit rebuilt with the playlist that wave needs).

## Phase 3 · Wave 2 tooling: remote restart, pictures from the console, D37 fixed (2026-12-02, debug build, Analogue 3D, 3Dos 1.7.0 Unleashed+)

Before Wave 2's stages were measured, the sitting itself was automated, and the automation was used at once on the layout defect that had followed every stage since Phase 2.

**Remote restart (`src/debug/remote.c`, `tools/a3d_run.ps1`).** A debug ROM answers the SummerCart64's Halt and Reboot requests (`sc64deployer upload --reboot`): it stops, and after the upload re-enters the new ROM's boot code. The Analogue 3D delivers the cart interrupt the requests arrive on (`REMOTE,sc64,...,mode=irq`), so the module costs nothing per frame; forced to poll instead (`make REMOTE_POLL=1`, identical code) it costs about 20 µs per frame (empty scene 0.96 → 0.98 ms).

- **A/A, reset button against remote restart, the same ROM:** 27 of 28 steps of Bench = All equal to the last printed digit, one 0.01 ms apart (lights 2: 4.94 / 4.95 ms). A remotely restarted run measures like a reset one. `reset_type` is 0 after the Analogue 3D's reset button and 1 after a remote restart.
- **Repeatability over a long chain:** the first ROM of a 16-ROM chain, run again as its last 20 minutes later, gave the same numbers to the last digit (objects 64: 14.99 ms, 9.54 µs per drawn triangle).
- **Time per ROM:** 160 s for Bench = All, 80 s for a two-kind playlist, upload and restart included, with nobody at the console. More than 50 ROMs ran this way during the wave.
- **Pictures:** `remote_screenshot()` sends the framebuffer on screen over USB and the cart's debug tool saves a PNG. `make BENCH=1 BENCH_SHOTS=1` sends one per benchmark step (13 of 13 arrived for Bench = Assets), `make TOUR=1` one per tour stop.

**D37: the per-triangle cost that moved with the build.** The sweep: Bench = Objects and Particles (`BENCH_KIND="OBJECTS PARTICLES"`), 27 ROMs that differ only in pads (`docs/benchmarks/2026-12-02-p3-w2-d37-sweep-debug-a3d.csv`).

| What was moved | By (bytes) | µs per drawn pillar triangle (objects 64) | objects 64 CPU | particles 128 CPU |
|---|---|---|---|---|
| nothing | 0 (and its repeat) | 9.54 | 14.99 ms | 3.23 ms |
| the unpinned code only | 32, 64, 128, 256, 512, 1024, 2048, 4096 | 9.54–9.57 | 14.98–15.00 | 3.22–3.24 |
| all unpinned static data | 32, 64 | 10.14, 10.15 | 15.56 | 3.33 |
| | 128, 256 | 9.00, 8.98 | 14.40, 14.35 | 3.09, 3.15 |
| | 448, 1024 | 9.40, 9.13 (lighting +6 %, +4 %) | 15.15, 14.74 | 3.09, 3.10 |
| `.rodata` tail, `.data`, `.sdata` only | 32 / 128 | 10.15 / 9.02 | 15.60 / 14.48 | 3.33 / 3.09 |
| `.sbss` only | 32 / 128 | 9.54 / 9.54 | 14.95 / 14.95 | 3.23 / 3.23 |
| `.bss` only | 32 / 128 | 9.54 / 9.54 | 14.98 / 14.99 | 3.22 / 3.23 |
| **constants pinned** | 0 / 32 / 64 / 128 / 448 | **8.98 in all five** | 14.45 / 14.44 / 14.41 / 14.40 / 14.51 | 3.10 / 3.09 / 3.09 / 3.09 / 3.10 |

- **The cause** is in HARDWARE.md ("Unnamed constants"): the float constants libdragon's triangle routine and the engine's vertex and lighting code load for every triangle live in unnamed, unpinned `.sdata` blocks, and in the slow builds they shared D-cache lines with the pinned triangle formats.
- **The fix** pins those blocks (`hot_data.ld`, colours 0x1C00 and 0x1E40; the five verification builds had the second part at 0x1E00, moved up 64 bytes afterwards to stay clear of the release build's stack) and makes `hot_data.py` check unnamed constants. Cost: up to 8 KB more static RAM (one more pad), no code.
- **What it explains:** the particle and mesh shifts of S9 to S10 in Phase 2, the ±1.5 % of hot-neutral stages in Wave 1, and the first Wave 2 anchor, which measured +6.7 % on objects 64 against S4 (15.61 against 14.63 ms) with nothing but a debug module added.
- **What it leaves:** objects 64 still spreads 0.8 % across the five pinned builds (per-object work outside the triangle loop), and cold per-frame code such as the benchmark HUD's text moves as before.

**The wave's anchor** (the S4 code with the wave base, the remote module and the pinned constants; playlist All + UI; files `2026-12-02-p3-w2-anchor-{all,ui}-...` and `...-anchor-pad448-{all,ui}-...`, split from the playlist logs with `tools/bench_split.py`):

- **Against the S4 run:** 0 regressions. Objects −0.4 to −1.2 % (64 pillars 14.63 → 14.46 ms), lights −0.6 to −0.8 %, shadows −0.4 to −0.9 %, textures −2.4 to −3.2 % (16 boxes: 4.35 → 4.21 ms), particles +0.3 to +0.6 %, the empty scene +0.01 ms. S4's build had been a fairly lucky one.
- **Plain against `LAYOUT_PAD=448`:** objects +0.0 to +0.5 %, lights and shadows +0.2 to +0.3 %, textures +0.0 to +0.5 %, particles +0.0 to +0.4 %. The same comparison before the fix, on the same evening: objects +1.1 %, textures +2.3 to +2.8 %, particles −2.5 to −4.0 %. What still moves with the pad is the empty scene (0.96 → 0.94 ms, the benchmark HUD's text) and through it the fill-rate and menu steps (−2 %).
- **Bench = UI against S12b's run:** −0.5 to +1.6 %, 0 regressions.

This anchor's Bench = All and UI captures are the comparison point for S9, the first stage ROM of the wave.

## Phase 3 · S9 sky panorama and colour grade (2026-12-02, debug build, Analogue 3D, 3Dos 1.7.0 Unleashed+)

Wave 2, first stage ROM of an unattended chain (anchor → S9 → S10 → picture ROM → tour ROM; `tools/a3d_run.ps1`). Playlist All + UI + Sky; files `2026-12-02-p3-s9-{all,ui,sky}-bootbench-debug-a3d.csv`. A stage agent built it, a second one reviewed it (no must-fix; RDP load limits and tests tightened), the orchestrator made the panorama in Blender.

**Bench = Sky** (empty scene / 16 pillars; `sky_us` is all of `sky_draw()`, RDP is `rdp_busy_ms`):

| Variant | `sky_us` | TMEM loads | Texels | RDP ms | RDP over the gradient |
|---|---|---|---|---|---|
| gradient (28 rectangles) | 198 / 199 | 0 | 0 | 0.41 / 2.54 | — |
| **panorama, CI4 1:1, 64 rows** | **230 / 233** | 6 | 21,442 | 0.68 / 2.81 | **+0.27** |
| + grade (Dusk) | 230 / 233 | 6 | 21,442 | 2.30 / 4.44 | +1.62 for the grade |
| scene fade at 50 % (no panorama) | 198 / 199 | 0 | 0 | 2.09 / 4.22 | +1.68 for the fade |
| CI8 (two columns) | 261 / 264 | 11 | 20,929 | 0.76 / 2.89 | +0.35 |
| RGBA16 (two columns) | 245 / 247 | 11 | 20,673 | 0.80 / 2.94 | +0.39 |
| CI4, bottom 32 rows | 210 / 214 | 3.5 | 10,721 | 0.52 / 2.66 | +0.11 |
| CI4 640×32 at 2× | 213 / 217 | 2.3 | 5,615 | 0.67 / 2.81 | +0.26 |

- **Acceptance.** Sky CPU ≤ 0.3 ms: 0.23 ms. RDP ≤ 1.5 ms over the gradient: 0.27 ms. Fade and grade ≤ 1 ms of RDP each: **not met, 1.6–1.7 ms**, the cost of one blended full-screen pass (Bench = Fillrate's 1.63 ms per layer); 76,800 read-modify-write pixels take 1.23 ms at the RDP's rate before any overhead, so no single pass can meet it. The grade is therefore off by default; the fade cost the same before, as two triangles. A grade without an RDP pass (tinting light, fog, sky and palette colours) is a possible follow-up.
- **The whole frame** with the panorama: CPU 1.06 → 1.14 ms on the empty scene, 4.54 → 4.61 ms with 16 pillars.
- **ares against the console:** `sky_us` 378 against 230 (×1.64), close to the ×1.7 the agents assume for cold per-frame code.
- **Bench = All against the anchor:** 0 regressions. Objects +0.4 to +0.7 %, lights and shadows +0.6 to +0.8 %, particles +0.6 to +1.9 %, the empty scene +0.01 ms; the texture steps +2.5 to +3.1 % (16 boxes 4.21 → 4.34 ms). The benchmark draws no sky, so this is layout: in the `LAYOUT_PAD=448` twin the mesh steps stay within +0.5 % of the plain build while textures (+2.2 %) and particles (+1.9 to +3.8 %) move. The pinned constants hold the triangle loop still; what still moves is the unpinned texture-upload code (about 3 µs per upload) and a remainder in the particle steps.
- **Bench = UI against the anchor:** −3.2 to +0.3 %.
- **The stack moved.** S9 changed frames above the scene's draw call, which raised every render stack range by 32 bytes (the release build's to 0x1E1F): the pinned constants went from 0x1E00 to 0x1E40 and `hot_data.py` now checks that gap.
- **Follow-up in the same wave:** with exactly one row of the band on screen libdragon's RDP validator reported texels outside the tile; nothing was read outside it (the validator miscounts a one-row copy rectangle), and such a row is now drawn in 1-cycle mode with the same pixels. With that change `sky_us` is 255 µs with the panorama (the gradient 200), RDP unchanged.
- **Pictures from the console** (`BENCH_SHOTS=1`, the tour ROM): the band behind the demo at day, sunset and night, tinted by each preset; a first version's foot showed as a row of dots (a two-colour dither into the haze), so the panorama now ends as a silhouette on the ground colour.
- **Cost:** static RAM +8.2 KB, release ROM 496 → 528 KB, 41,328 B of heap while the panorama is shown; host tests 1,904 → 2,044.

## Phase 3 · S10 mesh LOD and animated point lights (2026-12-02, debug build, Analogue 3D, 3Dos 1.7.0 Unleashed+)

Wave 2, second stage ROM of the chain (S9 + S10). Playlist All + UI + LOD + Assets; files `2026-12-02-p3-s10-{all,ui,lod,assets}-bootbench-debug-a3d.csv`. A stage agent built it, a second one reviewed it (the logic sound; measurement and evidence tightened), the orchestrator made the level chains in Blender.

**Bench = LOD** (objects spread over a disc so the camera sees them from 650 to 2,000 units; levels switch at distance / radius 8, 16 and 32 with ±10 % hysteresis):

| Step | Triangles | CPU ms | FPS | Objects at level 0 / 1 / 2 | Switches | Selection µs |
|---|---|---|---|---|---|---|
| 16 boulders, off / on / bias 2 | 394 / 204 / 111 | 7.72 / 4.66 / 3.15 | 60 | 16 / 1.7·11.2·3.1 / 0·1.7·14.3 | – / 6 / 3 | – / 16.7 / 16.1 |
| 32 boulders, off / on / bias 2 | 778 / 417 / 225 | 14.28 / 8.37 / 5.29 | 60 | | – / 8 / 6 | – / 28.8 / 27.0 |
| **64 boulders, off / on** / bias 2 | **1,519 / 792** / 433 | **27.22 / 15.04** / 9.20 | **36.6 / 60** / 60 | 64 / 9.9·40.9·13.2 / 0·9.9·54.1 | – / 21 / 13 | – / 53.8 / 47.6 |
| 64 barrels, off / on | 1,537 / 769 | 26.07 / 14.37 | 37.7 / 60 | 64 / 9.0·41.2·13.8 | – / 18 | – / 53.7 |
| 64 boulders, on, picked one by one | 792 | 15.13 | 60 | | 21 | 126.2 |

- **Acceptance** (restated for the reference timing mode; September's "64 objects at 45 FPS" was already met there): at 64 objects LOD on draws 48 % (boulders) and 50 % (barrels) fewer triangles and needs 45 % less CPU, against ≥ 40 % and ≥ 25 %. Selection takes 54 µs a frame for 64 objects with precomputed bands (≤ 100 µs); `mesh_lod_pick`, which works for any scale per object, takes 126 µs. 21 level switches in 240 frames × 64 objects, the same count as in ares: no flicker at a boundary.
- **The boulders are smooth meshes drawn before S5:** their triangles are lit one by one from shared vertices (17 µs per drawn triangle against a pillar's 9); S5 lights such meshes per vertex.
- **Animated lights** (4 lights: flicker, pulse, orbit, path; over 16 and 32 pillars): 25.4 µs a frame against the 20 µs target, **missed by 5 µs**; a second call in the same frame takes 7.4 µs, so the rest is cache misses on 1.2 KB of cold code. The animated steps cost +0.3 to +0.8 % CPU against the same four lights static (16 pillars: 5.03 against 4.99 ms), inside ±5 %. Accepted as measured.
- **Bench = All against the S9 ROM:** 0 regressions; every step within ±0.2 % except the texture steps (+1.8 to +2.3 %, layout as in S9) and single ±1 % outliers. **Bench = UI:** +0.1 to +2.1 %; the Settings and Lighting tabs have one more row each.
- **Bench = Assets** keeps S4's files under S4's params (arch 2016 … sphere 8016), skips level files, and adds `boulder.mesh` as 9016.
- **Pictures from the console:** the 64-boulder field with LOD on shows the three levels by distance; the demo's boulders and sphere switch levels when the camera pulls back.
- **Cost:** static RAM +10 KB, release ROM 528 → 544 KB, +22 KB of heap in the demo; host tests 2,044 → 2,320. Reset Soak ×10: 0 B (ares, a temporary auto-start build); Menu Sweep `items=29,options=136`.

## Phase 3 · S5 Gouraud shading (2026-12-02, debug build, Analogue 3D, 3Dos 1.7.0 Unleashed+)

Wave 2, the hot-changing stage, integrated last. One unattended chain: the S10 tree's Bench = Mesh (the flat reference before S5), S5 with All + UI + Shade, S5 with Mesh + LOD + Assets, S5 `LAYOUT_PAD=448` with All + Shade, a picture ROM for Bench = Shade, the tour ROM. Files `2026-12-02-p3-s5-{all,ui,shade,mesh,lod,assets}-...`, `...-s5-pad448-{all,shade}-...`, `...-s10-mesh-...`. A stage agent built it; a second one reviewed it (the object-space math re-derived, the flat path compared line by line).

**The flat path** (materials that are not smooth keep their code path):

- **Golden RDP captures** (ares, the September manifest): 24 of 24 steps identical. Bench = Mesh forces flat shading, so its sphere steps stay comparable.
- **Bench = All against the S10 ROM:** 0 regressions; objects +0.0 to +0.7 % (64 pillars 14.53 → 14.63 ms), lights +0.0 to +0.2 %, shadows +0.2 to +0.4 %, particles −0.3 to −0.8 %, textures −1.9 to −2.7 % (the upload code moved again). **Bench = UI:** −0.8 to +1.4 %.
- **Bench = Mesh against the S10 tree:** pillars +0.2 to +0.6 %, flat spheres +1.4 to +2.0 % (39.53 against 38.86 ms at 64): the lighting and transform helpers are calls now, which is what made room in the I-cache. Inside the ±2 % gate.
- **Plain against `LAYOUT_PAD=448`:** every mesh, light and shadow step within ±0.3 %, every Shade step within ±0.5 % except the two world-space ones (−2 %, cold code). Before the constants were pinned this comparison moved mesh steps by 1 to 6 %.

**Bench = Shade** (`objects` time per drawn triangle, µs; spheres are the 6×6 sphere, 29 drawn triangles of 60 each):

| Pair | Flat | Smooth | Smooth / flat | CPU at 64 (flat / smooth) |
|---|---|---|---|---|
| spheres | 20.6 | 19.3 | **0.93** | 39.55 / 37.07 ms |
| spheres, fog | 24.1 | 20.5 | 0.85 | 46.00 / 39.32 |
| spheres, 4 point lights in reach | 28.1 | 30.6 | 1.08 | 53.56 / 58.16 |
| barrel (16; smooth sides, flat caps) | 16.5 | 14.5 | 0.88 | — |
| boulder (64; 32 vertices, one group) | 16.6 | 13.5 | 0.81 | 34.04 / 27.71 |
| spheres smooth, world space forced | | 26.6 (38.7 with points) | +38 % over object space | 50.81 (73.40) |

- **Acceptance.** Smooth sphere ≤ 1.3 × the flat sphere's CPU in one ROM: 0.93 × (1.08 × with four point lights, which the flat path evaluates once per triangle and the smooth one once per vertex of every visible group). Flat path within ±2 %: met. Demo: the hero view of the tour 11.1 → 10.6 ms of CPU at 60 FPS.
- **Small smooth objects are not penalised by the per-draw setup** (about 1.2 KB of cold code per smooth draw, which ares cannot show): 64 boulders are 19 % faster smooth than forced flat.
- **ares against the console:** ares put smooth / flat at 0.91, 0.84 and 1.07; the console says 0.93, 0.85 and 1.08.
- **What Blender meshes gain.** Meshes with smooth materials were lit one triangle at a time until this stage: in Bench = LOD 64 boulders with LOD off go from 27.22 to 22.93 ms (36.6 → 43.3 FPS) and with LOD on from 15.04 to 13.43 ms; in Bench = Assets the boulder goes from 9.12 to 7.62 ms, the barrel from 8.52 to 7.69, the sphere from 10.34 to 9.86.
- **Pictures from the console:** round spheres in the demo and in Bench = Shade, the barrel's smooth sides and flat caps, point lights as soft pools on the spheres.
- **Cost:** the mesh phase 14.9 → 15.6 KB of the 16 KB instruction cache (debug; 15.1 KB release), the pinned constants 376 → 380 of 448 bytes, static RAM +8 KB, no heap; host tests 2,320 → 2,404.

**The wave against its anchor** (S9 + S10 + S5, Bench = All): 0 regressions; objects +0.7 to +1.2 % (64 pillars 14.46 → 14.63 ms), lights +0.7 to +0.9 %, shadows +0.8 to +1.1 %, particles +0.0 to +0.6 %, textures +2.4 to +3.3 % (the unpinned texture-upload code, about 3 µs per upload either way between builds: S6's TMEM owner removes most uploads), the empty scene −0.01 ms.

## Phase 3 · S15 the showcase scene, and the wave's final tree (2026-12-02, debug build, Analogue 3D, 3Dos 1.7.0 Unleashed+)

The closing stage of Wave 2. `make SHOWCASE=1` boots into the scene, waits 15 s, and walks ten views: 60 frames to settle, 240 measured, one `SHOW` row, one picture over USB (`tools\a3d_run.ps1 -Until "^SHOW,END"`, `tools\a3d_shots.ps1`). File `2026-12-02-p3-s15-showcase-debug-a3d.csv`; the final tree's Bench = All and Shade and its padded twin: `2026-12-02-p3-w2-final-{all,shade}-...`, `...-final-pad448-all-...`.

| View | Time of day | FPS | CPU avg / max ms | Triangles | Lights | Particles | ares CPU avg (÷ console) |
|---|---|---|---|---|---|---|---|
| hero | Day | 60.0 | 10.21 / 12.92 | 527 | 1 | 15 | 18.34 (1.80) |
| hero_flat (shading forced flat) | Day | 60.0 | 10.31 / 13.07 | 527 | 1 | 15 | 18.63 |
| relic | Day | 60.0 | 8.25 / 11.37 | 392 | 1 | 16 | 14.59 (1.77) |
| courtyard | Day | 60.0 | 9.77 / 12.55 | 516 | 1 | 15 | 17.53 |
| lod_tint | Day | 60.0 | 9.51 / 12.32 | 500 | 1 | 15 | 17.06 |
| gate_sunset | Sunset | 60.0 | 10.95 / 13.74 | 544 | 3 | 28 | 19.37 |
| torches_dusk | Dusk | 60.0 | 10.06 / 12.82 | 478 | 4 | 38 | 17.80 |
| relic_night | Night | 60.0 | 9.87 / 12.99 | 459 | 4 | 37 | 17.43 |
| night_wide | Night | 60.0 | 11.10 / 13.79 | 559 | 4 | 38 | 19.57 (1.76) |
| relic_additive (particles additive) | Night | 60.0 | 9.86 / 12.76 | 455 | 4 | 36 | 17.41 |

- **Acceptance:** 60 FPS and CPU ≤ 13 ms in every view: 8.3–11.1 ms. 22 props (22 mesh draws a frame), 390–560 triangles including the floor, the relic's projected shadow, the panorama, a grade from Sunset on. The scene's cost is its draws more than its triangles: about 0.25 ms per prop.
- **ares predicted the console within 6 %** once divided by 1.7 to 1.8, the ratio the agents had been told to assume for this kind of load.
- **Smooth against flat in a real scene** (hero / hero_flat, the same frames): 10.21 against 10.31 ms, −1 %. Most props are small; the gain of S5 is in what the meshes can look like, not in this frame time.
- **Additive particles wrap on the console as in ares** (`relic_additive`: flames and motes turn into green and pink squares over bright pixels; the RDP's additive blend does not saturate). The scene's effects are alpha-blended; the cost is the same (9.87 against 9.86 ms).
- **Heap:** 147 KB allocated by the scene's init (meshes 59 KB, sprites 16 KB, the panorama 41 KB, tables 30 KB) plus 34 KB of HUD cache; in ares the heap is the same at every one of ten entries and 0 B stay after leaving.
- **Layout.** The scene's object loop (148 bytes) did not fit the mesh phase: S5 left about 110 bytes of I-cache. It sits in the head of the hot block instead, on the I-cache lines of the benchmark's object loop (`ENGINE_HOT_LOOP_ALT`): only one scene's loop runs at a time. Its table is the engine's pinned per-object block, shared with the benchmark.
- **The final tree, Bench = All against the S5 ROM:** mesh, light and shadow steps +0.1 to +0.7 %, particles +0.0 to +1.3 %, textures +1.8 to +2.8 %, the empty scene 0.95 → 0.98 ms (cold per-frame code moved with 13 KB of new text). **Against the wave's anchor:** objects +1.2 to +1.5 % (64 pillars 14.46 → 14.64 ms), lights +1.0 to +1.1 %, shadows +0.7 to +1.4 %, particles +0.6 to +1.4 %; textures +4.3 to +5.2 % (two steps over the 5 % line by 0.01 ms; +1.2 to +2.2 % in the padded twin, so layout: the unpinned texture-upload code, which S6 reworks). **Plain against `LAYOUT_PAD=448`:** every mesh, light, shadow and particle step within −1.3 to −0.2 %; textures −3 %.

## Phase 3 · Wave 3 base: the game boots into the Showcase (2026-12-03, debug build, Analogue 3D, 3Dos 1.7.0 Unleashed+)

Asked for by the owner before Wave 3: the Showcase is the scene the game boots into and returns to, and the original demo is the Legacy scene (Debug → Scene = Legacy). The Start menu's driver moved out of the demo scene into `src/scenes/game_menu.c`, so the Showcase offers the menu too; a scene's scope greys out the options it does not apply. One unattended chain of four ROMs (`tools\a3d_run.ps1`): the anchor (the Wave 2 final ROM), this commit's Bench = All and Shade, its `make SHOWCASE=1` tour, and its `make TOUR=1` tour, which now ends in the Showcase with the menu open and a Reset Soak. Files `2026-12-03-p3-w3-anchor-all-...`, `2026-12-03-p3-w3-base-{all,shade}-...`, `2026-12-03-p3-w3-base-showcase-debug-a3d.csv`.

| | Anchor (Wave 2 final) | This commit |
|---|---|---|
| Bench = All, 28 steps | | 0 regressions: every step −0.3 to −1.0 % |
| 64 pillars | 14.64 ms | 14.57 ms |
| Textures 1 / 8 | 4.43 / 4.64 ms | 4.39 / 4.61 ms |
| Bench = Shade, 26 steps | | 0 regressions: −0.2 to +0.6 % |
| Showcase tour, ten views (CPU avg) | 8.25–11.10 ms (S15's run, 2026-12-02) | 8.21–11.04 ms, 60.0 FPS in every view |
| Reset Soak in the Showcase (ten resets) | not run on the console before | 0 B |

- **The anchor repeated yesterday's run of the same ROM** (64 pillars 14.64 ms in both sittings), so the two days compare.
- **Hot-neutral:** `tools/hot_map.py` shows the pinned layout of the Wave 2 final build. The small gain on every step is unpinned per-frame code that moved (the empty scene 0.98 → 0.97 ms).
- **The Showcase with the menu's driver in its update** costs what it cost without it: the driver is two tests per frame while the menu is closed. The system options (frame rate, latency, rumble, sound, UI style) are now applied by the Showcase's first update, with the defaults the engine boots with.
- **Seen in the console's own pictures** (`build\shots\w3-base-tour`): the Legacy scene's menu and dialog as before; the Showcase with the Start menu on the Debug tab (Scene = Showcase, the bottom HUD panel resting under the menu's key line). After the boot benchmark the log shows `Scene loaded: Showcase`.
- **Comparison point for Wave 3:** `2026-12-03-p3-w3-base-all-bootbench-debug-a3d.csv`.

## Phase 3 · S11a display options: VI filter and gamma (2026-12-03, debug build, Analogue 3D, 3Dos 1.7.0 Unleashed+)

Settings → VI Filter and Gamma, applied through libdragon's `display_change()` at a frame boundary ([DISPLAY.md](DISPLAY.md)). One ROM, `make BENCH=1 BENCH_KIND="ALL DISPLAY DISPLAY DISPLAY"`, after the sitting's anchor (the Wave 3 base ROM again: 64 pillars 14.57 ms, as in the morning): Bench = All, then every one of the twelve modes for 60 s over 16 pillars, the floor and a sky gradient. Files `2026-12-03-p3-w3-anchor2-all-...`, `2026-12-03-p3-s11a-{all,display}-...` (the display file holds the `BENCH_DISPLAY` and `DISPLAY` rows of the three runs).

| Filter | Gamma | VI_CTRL (libdragon's copy = the register) | X_SCALE | Flips in 60 s | Late / torn | CPU avg ms | RDP busy ms |
|---|---|---|---|---|---|---|---|
| Bilinear (boot default) | Off | 0x03202 | 0x200 | 3,589 | 0 / 0 | 5.99 | 3.58 |
| Off | Off | 0x03302 | 0x201 | 3,600 | 0 / 0 | 6.01 | 3.59 |
| AA | Off | 0x03012 | 0x200 | 3,600 | 0 / 0 | 6.01 | 3.63 |
| AA+Dedither | Off | 0x13012 | 0x200 | 3,600 | 0 / 0 | 6.03 | 3.66 |
| Bilinear | On | 0x0320A | 0x200 | 3,589 | 0 / 0 | 5.99 | 3.57 |
| Off | On | 0x0330A | 0x201 | 3,600 | 0 / 0 | 6.01 | 3.60 |
| AA | On | 0x0301A | 0x200 | 3,600 | 0 / 0 | 6.00 | 3.61 |
| AA+Dedither | On | 0x1301A | 0x200 | 3,600 | 0 / 0 | 6.03 | 3.66 |
| Bilinear | On+Dither | 0x0320E | 0x200 | 3,589 | 0 / 0 | 6.01 | 3.60 |
| Off | On+Dither | 0x0330E | 0x201 | 3,600 | 0 / 0 | 6.04 | 3.62 |
| AA | On+Dither | 0x0301E | 0x200 | 3,600 | 0 / 0 | 6.02 | 3.65 |
| AA+Dedither | On+Dither | 0x1301E | 0x200 | 3,600 | 0 / 0 | 6.05 | 3.68 |

- **Acceptance (each mode stable for 60 s; a cost table):** met in the log. 60.0 FPS, no late and no torn flip in any mode, no libdragon VI warning in the whole run. (The first mode of a run counts 3,589 flips: the run's first ten frames, its scene load, are left out.)
- **The console sets what is asked.** The VI_CTRL register read back from the hardware equals libdragon's copy in all twelve modes, the de-dither bit (bit 16, which ares does not read back) included; a change is on the VI three frames after the request.
- **Cost:** CPU within 1 % of the default in every mode (5.99–6.05 ms). RDP busy time rises with the VI's fetches: +0.05 ms with AA, +0.08 ms with AA+Dedither (3.58 → 3.66), nothing for Off or gamma.
- **Bench = All against the anchor:** 0 regressions (64 pillars 14.57 → 14.56 ms; the empty scene 0.97 → 0.96 ms). Hot-neutral. Benchmarks now force the boot display mode and name it in `BENCH_META` (`vi_filter=bilinear,gamma=off`).
- **What the log cannot say:** how each mode looks. Pictures from the console are the framebuffer before the VI. **The owner's verdict at the TV (2026-12-03, Analogue 3D on 3Dos 1.7.0, HDMI):** Bilinear against AA: minimal, if any difference at all. De-dither smears the picture a little, noticeable only with the console's own "clean" display filter; with its BVM/PVM filters on, even less. The one clear difference is **Off: the whole picture shifts about one pixel horizontally** against the filtered modes (D44). Gamma was not commented on. So Bilinear stays the default, and none of the other filters earns a recommendation on this console.
- **libdragon at this pin:** `GAMMA_CORRECT` sets the gamma-dither bit, not the gamma bit (commit ce46e61e0); the engine passes bit 3 itself and a static assert watches the constant. An upstream report is the owner's call, as for D18 and D31. (Decided 2026-12-04: documented in [LIBDRAGON_FINDINGS.md](LIBDRAGON_FINDINGS.md), not reported.)

## Phase 3 · S7a sprite animation: logic and assets (2026-12-03, debug build, Analogue 3D, 3Dos 1.7.0 Unleashed+)

Sheets and players without a renderer ([SPRITE_ANIM.md](SPRITE_ANIM.md)); the renderer is S7b. One ROM, `make BENCH=1 BENCH_KIND="ALL ANIM"`, after the S11a ROM in the same sitting. Bench = Anim loads `rom:/anim/flipbook.anim` in every step and updates the players without drawing them. Files `2026-12-03-p3-s7a-{all,anim}-...`.

| Step | Players | Update µs per frame | µs per player | ares (÷ console) | Events fired = defined |
|---|---|---|---|---|---|
| 0 | 0 | 0.75 | – | | 0 = 0 |
| 1 | 16 | 25.4 | 1.59 | 2.19 (1.38) | 200 = 200 |
| 2 | 64 | 62.8 | 0.98 | 1.43 (1.46) | 820 = 820 |
| 3 | 128 | 118.0 | **0.92** | 1.65 (1.79) | 1,644 = 1,644 |
| 4 | 128, updated in two halves | 91.1 | 0.71; the warm half 0.50 | 1.28; 0.84 | 1,644 = 1,644 |
| 5 | 128, once-clips finished | 47.0 | 0.37 | 0.77 (2.1) | 0 = 0, 128 finished |

- **Acceptance (≤ 1 µs per player per update):** 0.92 µs at 128 players, 0.98 at 64. At 16 players the once-per-frame fetch of the out-of-line code weighs most (1.59 µs each, 25 µs in all). A finished or paused player costs 0.37 µs, nearly all of it its cache line.
- **Timing on hardware is exact:** in every step the events fired equal the count the clips define (50, 205 and 411 per second of animation time).
- **Load:** a sheet is one allocation of the file's size (404 B for the placeholder, 408 B of heap) and loads in 0.42–0.44 ms; the four sheets in the ROM (the placeholder and the three rendered in Blender: gem_spin, flame, sparkle) load with status ok, CI4, 128×64, their 16 palette entries equal to the PNGs' and entry 0 transparent.
- **Bench = All against the S11a ROM:** 0 regressions (64 pillars 14.56 → 14.53 ms). Hot-neutral. Release ROM 576 → 592 KB (the player and the loader 5.6 KB, the benchmark kind 2.6 KB, the sheets 4.8 KB).
- **Found on the way:** with libdragon's `-ffast-math` GCC may run an FPU float-to-integer conversion ahead of the range check that guards it, and the VR4300 traps on converting NaN, infinity or an overflow. The player converts times and speeds from the float's bits with integer code.

## Phase 3 · S6 the TMEM owner and CI4 textures, and the wave's final tree (2026-12-03, debug build, Analogue 3D, 3Dos 1.7.0 Unleashed+)

`texture_bind()` loads a texture only when the TMEM owner (`src/render/tmem.c`) says it is not resident, and re-points TILE0 otherwise; the cube faces, the marker and the tree ship as CI4 ([TEXTURES.md](TEXTURES.md)). The wave's hot-changing stage, integrated last: this tree holds S11a and S7a too. One chain after the S7a ROM: `BENCH_KIND="ALL TMEM MESH"`, its `LAYOUT_PAD=448` twin (All and TMEM), the `make SHOWCASE=1` tour and the `make TOUR=1` tour. Files `2026-12-03-p3-s6-{all,tmem,mesh}-...`, `...-s6-pad448-{all,tmem}-...`, `2026-12-03-p3-s6-showcase-debug-a3d.csv`.

Bench = All, Textures steps (16 textured boxes; before: the S7a ROM):

| Distinct textures | Uploads per frame | CPU ms | RDP busy ms | `LAYOUT_PAD=448` twin, CPU ms |
|---|---|---|---|---|
| 1 | 16 → 1 | 4.33 → 3.38 (−22 %) | 1.23 → 1.08 | 3.45 |
| 2 | 16 → 2 | 4.34 → 3.50 (−19 %) | 1.23 → 1.07 | 3.57 |
| 4 | 16 → 4 | 4.52 → 3.74 (−17 %) | 1.23 → 1.09 | 3.81 |
| 8 | 16 → 8 | 4.53 → 4.20 (−7 %) | 1.23 → 1.10 | 4.28 |

Bench = TMEM (16 boxes, CPU ms; uploads per frame in brackets):

| Textures | RGBA16 | RGBA16 grouped | CI4 | CI4 grouped |
|---|---|---|---|---|
| 1 | 3.30 (1) | 3.34 (1) | 3.33 (1) | 3.36 (1) |
| 2 | 3.60 (2) | 3.46 (2) | 3.65 (2) | 3.48 (2) |
| 4 | 4.92 (16) | 3.69 (4) | 4.03 (4) | 3.73 (4) |
| 8 | 4.93 (16) | 4.13 (8) | 5.07 (16) | 4.19 (8) |

- **Acceptance, as restated when the stage started** (uploads per frame at most the number of distinct textures, from 16): met, 1 / 2 / 4 / 8. The roadmap's "0 uploads" and "8 textures ≤ 4" are not reachable while text, HUD blits or the panorama write TMEM every frame: every frame starts with an empty TMEM, so each texture drawn loads once. A test build of the Showcase without HUD and panorama held 0.01 uploads per frame in ares.
- **What an upload costs:** about 100 µs each with everything it evicts (4 textures ungrouped RGBA16, 16 loads: 4.92 ms; grouped, 4 loads: 3.69 ms). A re-pointed tile costs about 15 µs (2 textures ungrouped against grouped: 0.14 ms for 14 re-points), so grouping by texture pays even when everything is resident. CI4 against RGBA16 at the same upload count: +0.03 to +0.06 ms (one TLUT mode change per draw).
- **Scenes** (uploads per frame, counted in ares): Legacy 5.8 → 4.8, the bytes loaded 11.8 → 2.5 KB; Showcase 4.9 → 3.9, 10 → 3.5 KB. The Showcase tour on the console: 8.10–10.92 ms (before: 8.21–11.04), 60.0 FPS in every view; its heap 1,074 → 1,066 KB (the CI4 sprites).
- **Nothing drawn differently:** the golden RDP check in ares, 24 of 24 Bench = Mesh steps with identical triangle commands; the CI4 sprites decode to the same RGBA5551 texels as their RGBA16 versions (checked by the developer and again by the reviewer); the console's pictures of the Legacy scene, the relic and the crates look as before. The crate stays RGBA16 (16 colours shift 786 of its 1,024 texels).
- **The rest of Bench = All against the S7a ROM:** +0.3 to +2.2 %, 0 regressions (64 pillars 14.53 → 14.63 ms; the anchor 14.57; the empty scene 0.93 → 0.95 ms). `mesh_draw` is the same 1,002 instructions; the stats block grew by 8 bytes (`tex_hits`, `tex_misses`) and the static data moved the render stack down by 32 bytes. **Plain against the padded twin:** objects, lights and shadows −0.4 to +0.2 %, particles +0.6 to +1.9 %, textures +1.9 to +2.1 % (the bind path and libdragon's load path are unpinned), TMEM steps alike.
- **Reset Soak in the Showcase (ten resets, the tour ROM):** 0 B.
- **Comparison point for Wave 4:** `2026-12-03-p3-s6-all-bootbench-debug-a3d.csv` (the wave's final tree).

## Phase 3 · S12c defects D42, D43, D44 and the Start menu in the mesh viewer (2026-12-03, debug build, Analogue 3D, 3Dos 1.7.0 Unleashed+)

The first stage of Wave 4, hot-neutral. One unattended chain: the wave's anchor (the Wave 3 final code, `BENCH_KIND="ALL UI TMEM"`), this stage with the same playlist, and its `make TOUR=1` ROM. Files `2026-12-03-p3-w4-anchor-{all,ui,tmem}-...`, `2026-12-03-p3-s12c-{all,ui,tmem}-...`.

| | Anchor | This stage |
|---|---|---|
| Bench = All, 28 steps | | 0 regressions: −0.3 to +2.1 % (64 pillars 14.63 → 14.64 ms, 16 textured boxes 3.38 → 3.40 ms, the empty scene 0.95 → 0.97 ms) |
| Bench = UI, 16 steps | | 0 regressions: −0.4 to +0.8 %; the dialog steps 6.06 → 6.11 and 6.16 → 6.21 ms |
| Bench = TMEM, 16 steps | | 0 regressions |
| `SCENE` rows (every switch and reset of the three ROMs) | none before | `tex_early=0` in all 18 |
| Reset Soak in the Showcase (the tour ROM) | 0 B | 0 B |

- **D42 (fixed).** The RDP validator's errors on the dialog box's reveal were its own: it misreads a one-row last strip of a copy-mode blit. UiLayer blits are now split so that no such strip is sent (`src/ui/ui_blit.c`, host-tested against a model of the RDP's reads and of the validator's). In ares Bench = UI goes from 9 errors to 0. The dialog steps cost 0.05 ms more on the console (one more texture-image and tile command on the frames that split; within the gate).
- **D43 (fixed).** A texture slot hands its sprite to `engine_call_after_rdp()` when it is freed or replaced, so scene switches, soft resets and the benchmark's slot swaps need no wait and no order. Debug builds poison a freed sprite's texels with magenta and count frees that ran before the frames recorded ahead of them (`tex_early`, 0 everywhere on the console; in ares an A/B with the old immediate free turned a crate magenta and counted 599). The limit of calls per recorded frame (`ENGINE_AFTER_RDP_PER_FRAME`, 32) now holds in release builds: a call past it is dropped and counted, never written past the list.
- **D44 (explained, no fix).** With VI Filter = Off the VI point-samples at libdragon's X_SCALE 0x201: pixels left of x ≈ 256 sit half an output dot right of where the filtered modes put them, pixels right of it half a dot left ([DISPLAY.md](DISPLAY.md)). Nothing in the VI's registers corrects half a dot. The owner's check at the TV (direction and size, in the mesh viewer) is open. (2026-12-04: the owner confirmed the shift; D44 closed as documented, direction and size not measured.)
- **The mesh viewer** offers the Start menu through the same four `game_menu` calls as the Showcase and is left through Debug → Scene.
- Review: one must-fix, in the new debug check itself (the poison assumed full palettes and wrote past a sprite with a short one), fixed and shown in ares with an 8-colour CI4 sprite.

## Phase 3 · S12c-2 mesh memory: the vertex-group split and geometry pages (2026-12-03, debug build, Analogue 3D, 3Dos 1.7.0 Unleashed+)

Hot-neutral. One unattended chain: an anchor (the tree before this stage, `BENCH_KIND="ALL MESH ASSETS LOD"`), this stage with the same playlist, its `make SHOWCASE=1` tour and its `make TOUR=1` ROM. Files `2026-12-03-p3-w4-anchor2-{all,mesh,assets,lod}-...`, `2026-12-03-p3-s12m-{all,mesh,assets,lod}-...`, `2026-12-03-p3-s12m-showcase-debug-a3d.csv`.

| | Anchor | This stage |
|---|---|---|
| Bench = All, Mesh, Assets, LOD | | 0 regressions in all four (64 pillars 14.64 → 14.64 ms; 16 textured boxes 3.40 → 3.50 ms; the empty scene 0.97 → 1.00 ms) |
| Showcase tour, ten views (CPU avg) | 8.10–10.92 ms (S6's run) | 8.10–10.92 ms, 60.0 FPS in every view |
| Showcase: heap of the meshes (`SHOW_HEAP`) | 59,008 B | 46,552 B |
| Showcase: heap in use during the tour (`heap_kb`) | 1,066 KB | 1,053 KB |
| Legacy scene: geometry (`MESH_HEAP` heap / what one allocation per block would take) | 34,400 B | 21,168 B |
| Benchmark scene: geometry | 38,768 B | 28,720 B |
| Reset Soak in the Showcase | 0 B | 0 B; no geometry page alive after any cleanup |

- **Geometry pages.** The blocks of one pass through the colour window share one 8 KB-aligned allocation with a reference count, at exactly the D-cache colours they had (the `SHOW_LOAD` and `BENCH_ASSET` colours are unchanged); `scene_init()` trims the open page once a scene's meshes are built. Saved: 12.5 KB in the Showcase, 13.2 KB in the Legacy scene, 10.0 KB in the benchmark scene. A scene that loads one mesh at a time (the viewer, Bench = Assets) costs what it did.
- **The split.** A group over 32 vertices is cut into parts grown over adjacent triangles when that beats the cut in triangle order: Phase 3 S10's first Blender boulder (42 vertices, 80 triangles), which became 3 groups and 85 vertices and left the colour window, is now 2 groups and 53 vertices (the minimum for two parts is 52) in a 2,336-byte block inside it. The same algorithm runs in `mesh_finalize()` and in `tools/mesh_build.py` (compared bit for bit by the host tests); every one of the 25 shipped `.mesh` files is byte-identical to before. A worst-case split on the console (one group of 341 triangles built with the C builder) takes about 52 ms in ares; meshes from files are split at build time.
- **Draw time:** unchanged within the gate. The texture steps moved +2.9 % (0.10 ms) with the bind path unpinned, as in every stage since S6; mesh, LOD and asset steps within ±0.5 %.
- Review: no must-fix. Its findings that changed the stage: an open page kept the whole window reserved for the scene's lifetime (now trimmed), and a release build had no safe path on an allocator that moves a shrunk block (now probed once; such an allocator never shrinks).

## Phase 3 · S8 transparency and decals, and Wave 4's stages together (2026-12-03, debug build, Analogue 3D, 3Dos 1.7.0 Unleashed+)

Translucent materials, back-to-front order, decal groups and decal shadows ([RENDERING.md](RENDERING.md)). The wave's hot-changing stage, integrated last: this tree holds S12c-1, S12c-2 and the documentation packages too. One chain after the S12c-2 ROM: `BENCH_KIND="ALL ALPHA TMEM SHADE"`, its `LAYOUT_PAD=448` twin (All and Alpha), `BENCH_KIND=ALPHA BENCH_SHOTS=1` for pictures, the `make SHOWCASE=1` tour and the `make TOUR=1` tour. Files `2026-12-03-p3-s8-{all,alpha,tmem,shade}-...`, `...-s8-pad448-{all,alpha}-...`, `2026-12-03-p3-s8-showcase-debug-a3d.csv`.

Bench = Alpha (boxes of 12 triangles; CPU and RDP busy in ms, the sort in µs per frame):

| Step | CPU | RDP busy | Sort avg / worst frame | Entries reordered per frame |
|---|---|---|---|---|
| 8 boxes: opaque / translucent unsorted / sorted | 1.99 / 2.10 / 2.11 | 0.95 / 1.22 / 1.22 | 8.7 (scan only) / – / 15.7 / 46 | 0 / – / 0.06 |
| 16 boxes | 2.94 / 3.11 / 3.10 | 1.58 / 2.09 / 2.09 | 12.4 / – / 24.4 / 65 | 0 / – / 0.21 |
| 32 boxes | 4.78 / 5.12 / 5.05 | 2.72 / 3.70 / 3.69 | 19.9 / – / **42.6** / 99 | 0 / – / 1.08 |
| 32, the camera orbiting: sorted / unsorted | 5.08 / 5.09 | 3.82 / 3.83 | 55.4 / 113 | 4.78 |
| 32 sorted, fog (flat, CI4 and smooth boxes; 2-cycle) | 6.66 | 3.84 | 43.5 / 98 | 1.08 |
| 32 sorted, CI4 / RGBA16 / smooth | 6.55 | 3.66 | 43.2 / 99 | 1.08 |
| 32 as `Scene.objects` (ordered by the engine) | 5.25 | 3.72 | 65.7 / 68 | – |
| 16 pillars + 16 `glass_panes.mesh` (with a decal plate) | 9.31 | 4.12 | 43.7 / 100 | 0.24 |
| 16 pillars, projected shadows as decals | 6.88 | 8.48 | – | – |

- **Acceptance.** *Correct from all angles:* the console's pictures of the orbit show near boxes tinted over far ones from every side with the sort, and far boxes painted over near ones without it. *Sort ≤ 0.1 ms at 32 objects:* 43 µs on average, 55 µs with the camera orbiting, 66 µs through `Scene.objects`; the worst frame of a step is 99–113 µs (the first frame, which sorts from nothing). *No Z-fighting at grazing angles:* the decal shadows are clean in the console's pictures of the near, far and steep views; the lifted-offset mode, still the default, draws what it drew before (Bench = All's Shadows steps: 4.52 / 4.88 / 7.30 ms and 2.46 / 3.47 / 4.02 ms of RDP, as in the ROM before).
- **What translucency costs:** 32 boxes blended against opaque: +0.27 ms of CPU (the cold mode helper per material change) and +0.97 ms of RDP (blending, no early Z rejection). Fog on top needs the RDP's 2-cycle mode: +1.6 ms of CPU for 32 boxes.
- **Opaque drawing is unchanged:** the golden RDP check in ares, 24 of 24 Bench = Mesh steps with identical triangle commands; Bench = All against the S12c-2 ROM 0 regressions, −2.5 to +1.1 % (64 pillars 14.64 → 14.67 ms; the texture steps 1.4 to 2.5 % faster); Bench = TMEM 0 regressions. `mesh_draw` is 32 bytes smaller (the mode setup of translucent and decal materials is a cold helper), so the mesh phase has about 176 bytes of I-cache where it had 112.
- **Layout.** The pinned copy of the frame's `LightConfig` had 4 bytes of room before the mesh geometry window; the three new shadow fields did not fit, so `shininess`, `point_light_count` and the two shadow modes became bytes sharing two words (216 bytes, asserted). The scene's draw order (34 bytes) is pinned with the common state. **Plain against the padded twin:** Bench = All within +1.0 % (textures up to +2.6 %); the translucent steps of Bench = Alpha are 3 to 5 % *faster* in the padded build (5.05 → 4.82 ms at 32 boxes): the cold mode helper runs once per translucent material change, and where it lands against the pinned code decides what it evicts. A scene with many translucent materials will see that spread until the helper is pinned.
- **The Showcase tour** (its shadows now decals): 8.04–10.75 ms, 60.0 FPS in every view (the ROM before: 8.10–10.92). Reset Soak in the Showcase 0 B; `tex_early` 0.
- **Comparison point for the next wave:** `2026-12-03-p3-s8-all-bootbench-debug-a3d.csv` (the Wave 4 final tree).

## D45 · specular highlights on the side turned to the viewer (2026-12-03, debug build, Analogue 3D, 3Dos 1.7.0 Unleashed+)

Since v1 the Blinn-Phong half vector was built from the direction to the sun plus the camera's view direction, which points away from the viewer: a face turned to the camera got no highlight, the highlights fell on faces turned away (often culled), and the floor's specular followed the camera's pitch. Found while LIGHTING.md was written. The fix is a sign in `lighting_calculate()` and `lighting_vertex_setup()` (same code size, the pinned layout unchanged) and a host test that pins the side. One chain after the S8 ROM: `BENCH_KIND="ALL SHADE"`, `BENCH_KIND=SHADE BENCH_SHOTS=1`, the `make SHOWCASE=1` tour, the `make TOUR=1` tour. Files `2026-12-03-p3-d45-{all,shade}-...`.

- **Cost:** none. Bench = All and Shade against the S8 ROM 0 regressions (+0.0 to +1.3 %; 64 pillars 14.67 → 14.74 ms); the Showcase tour 8.04–10.75 ms; Reset Soak 0 B.
- **The picture changes, as it must.** Compared pixel by pixel on the console's own pictures (the tours are frame-locked): the Legacy scene's Sunset view changes most (39 % of its pixels: the flat highlight that washed the whole floor at that camera pitch is gone, the faces turned to the camera are brighter); the Legacy default view 10 % (the pyramid, pillars and cube faces towards the camera, +8 of 255 on average); the Showcase's views 5–39 % of their pixels by 1–5 of 255 (its specular strength is 0.3); 64 smooth spheres 14 %, +7 of 255.
- **Golden RDP hashes:** 21 of the 24 Bench = Mesh steps keep their triangle commands; the three that differ are the fogged mixes (variant 5 at 16, 32 and 64 objects: their triangles carry the lit colour), with the same triangle counts. The golden file from here on is `2026-12-03-p3-d45-mesh-rdplog-ares.csv` (`2026-09-25-p3-s3-mesh-rdplog-ares.csv` stays as the record of the old lighting).

## Wave 5 · WC2 the sound bank as game data, WC4 the layout checkers' game roots (2026-12-03, debug build, Analogue 3D, 3Dos 1.7.0 Unleashed+)

The first packages of the engine/game boundary (ROADMAP_v2 §7.8), both hot-neutral. One unattended chain: the wave's anchor (the tree after D45, WC4 and the Makefile change; `BENCH_KIND="ALL AUDIO RSP UI"`), WC2 with the same playlist, and its `make TOUR=1` ROM. Files `2026-12-03-w5-anchor-{all,audio,rsp,ui}-...`, `2026-12-03-w5-wc2-{all,audio,rsp,ui}-...`.

| | Anchor | WC2 |
|---|---|---|
| Bench = All, Audio, RSP, UI | | 0 regressions in all four (64 pillars 14.74 → 14.77 ms; the empty scene 0.99 → 0.96 ms; the audio steps −0.3 to +0.5 %) |
| `snd_starved` | 0 | 0 in every step |
| Reset Soak in the Showcase (the tour ROM) | 0 B | 0 B |

- **WC2 (F4).** The engine's sound module holds no sound: the game registers its bank (`snd_set_bank()`, `SND_BANK(table)`); the demo's ids and table are `src/scenes/game_sounds.c/h`, unchanged. The boot log shows the bank loading (`Sound bank: 12 ids, 8 effects open, 2 tracks, 1 missing`: the Opus benchmark track is only built with `SND_OPUS=1`, and a missing file is now a log line and silence where a debug ROM used to stop). Per-sound state is allocated to fit the bank: static RAM −564 B against the tree before. In ares: an empty bank boots to the Showcase silently; 33 bank switches with the music playing and every voice busy, across raw, VADPCM and Opus effects and two rates, without an assert, a starved buffer or a leaked byte (5–8 ms a switch there).
- **WC4 (F5).** `tools/hot_text.py` and `tools/hot_data.py` check the engine's phases from the engine's functions; the demo's scene loops and stack chains are listed in `tools/hot_game.py`, where a name missing from the ELF is a note. Same numbers on the shipped ELF; with an empty game file the checks pass on the engine's roots alone.
- **Found (D46):** libdragon reads an Opus `.wav64` as one stream through its single open file, so an Opus effect that overlaps itself on two voices asserts in the decoder ("opus decode error"). Effects stay VADPCM (the default); Opus is for music (AUDIO.md).

## Wave 5 · WC3 cold engine APIs: presets and fonts a game defines, defaults, limits that log (2026-12-03, debug build, Analogue 3D, 3Dos 1.7.0 Unleashed+)

The third package of the engine/game boundary (ROADMAP_v2 §7.8: F18, F19, F21, F22, F24, F33, F38). No pinned function changed, but the render path's stack sits 16 bytes higher (`engine_run`'s frame grew by a saved register), so the stage ran with a `LAYOUT_PAD=448` twin. One unattended chain after the WC2 ROM of the same sitting: WC3 and its pad448 twin (`BENCH_KIND="ALL AUDIO RSP UI"`), the `make SHOWCASE=1` tour, the `make TOUR=1` tour. Files `2026-12-03-w5-wc3-{all,audio,rsp,ui}-...`, `2026-12-03-w5-wc3-pad448-all-...`.

| | WC2 | WC3 | WC3 pad448 |
|---|---|---|---|
| Bench = All, Audio, RSP, UI against WC2 | | 0 regressions in all four | |
| 64 pillars | 14.77 ms | 14.73 ms | 14.82 ms |
| Empty scene | 0.96 ms | 0.98 ms | 0.99 ms |
| 16 textured boxes, 1 / 8 textures | 3.49 / 4.21 ms | 3.54 / 4.26 ms | 3.49 / 4.11 ms |
| Showcase tour, ten views | | 8.13–10.94 ms, 60 FPS | |
| Reset Soak in the Showcase (the tour ROM) | 0 B | 0 B | |

- **Against WC2:** object, light, shadow and particle steps −0.5 to +0.0 %; the texture steps +1.2 to +1.6 % and the fill-rate steps +1.0 % (the unpinned bind path and cold per-frame code, as in earlier stages); the empty scene +2.1 % (0.02 ms).
- **Plain against pad448:** +0.5 to +1.9 % on every step but the texture ones (−1.4 to −3.5 %). The 16-byte move of the render stack costs nothing that can be measured.
- **The new limit logs stay silent:** no "(logged once)" line and no refused frame-rate cap in any of the five logs. The demo stays inside every limit it is given.
- **What a game gets:** its own atmosphere presets (`atmosphere_apply()`, `scene_apply_atmosphere()`), its own fonts (`text_load_font()`, `FONT_GAME(n)`), initialisers with the engine's defaults (`SCENE_OBJECT()`, `POINT_LIGHT()`, `PARTICLE_EMITTER_DEF()`, `PHYSICS_BODY_DEF()`), any divisor of the display's rate as a frame-rate cap, and a log line in place of a silent drop when a pool runs out.

## Wave 5 · WC5 the game's options, menu and Debug items as game data (2026-12-03, debug build, Analogue 3D, 3Dos 1.7.0 Unleashed+)

The fourth package of the engine/game boundary (ROADMAP_v2 §7.8: F1, F2, F7, F9–F13, F35, F36), hot-neutral (the pinned layout is identical to WC3's). One unattended chain after the WC3 ROM of the same sitting: WC5 with `BENCH_KIND="ALL AUDIO RSP UI"`, the `make SHOWCASE=1` tour, and the `make TOUR=1` tour, which from this stage on ends with a Menu Sweep in the Legacy scene. Files `2026-12-03-w5-wc5-{all,audio,rsp,ui}-...`.

| | WC3 | WC5 |
|---|---|---|
| Bench = All, Audio, RSP, UI against WC3 | | 0 regressions in all four |
| 64 pillars | 14.73 ms | 14.72 ms |
| 16 textured boxes, 1 / 8 textures | 3.54 / 4.26 ms | 3.45 / 4.23 ms |
| Bench = UI steps | | −0.5 to −3.6 % |
| Showcase tour, ten views | 8.13–10.94 ms | 8.25–11.18 ms (+0.1 to +2.2 %), 60 FPS |
| Menu Sweep in the Legacy scene (the tour ROM) | | `SWEEP,END,items=34,options=153`, no assert |
| Reset Soak in the Showcase (the tour ROM) | 0 B | 0 B |
| Heap free in the Showcase | 1,157,640 B | 1,153,552 B (−4,088 B: the option table's state and the menu driver) |

- **Against WC3:** object, light and shadow steps −0.1 to +0.7 %, textures −0.7 to −2.5 %, fill rate +1.0 to +2.0 %, particles −0.3 to +1.9 %, the empty scene +2.0 % (0.02 ms).
- **The Showcase's +2 % is code placement, and it is explained.** The stage adds no work to drawing (the scene calls `menu_driver_*` where it called `game_menu_*`). The smooth-shaded views draw their objects 3.2 % slower (hero 6,340 → 6,543 µs), the flat view does not (6,702 → 6,740 µs). Five more runs settle what it is: each ROM repeats within 0.01 ms; a `LAYOUT_PAD=448` twin and two `HEAP_PAD` twins (2,048 and 4,096) measure the same as the plain WC5 ROM, so it is neither the heap nor a general shift. The two cold functions that run once per smooth draw, `lighting_vertex_setup` (1,220 B) and `shade_records_cold` (1,960 B), moved with the 5.4 KB of new code: in the WC3 ROM they lie on I-cache lines 0x0420–0x10A8 (over the matrix helpers, the flat lighting and the head of `shade_records`), in the WC5 ROM on 0x0DE0–0x1A68 (over all of `shade_records`, `light_material`, `fill_records` and the first kilobyte of `mesh_draw`), so every smooth draw evicts the vertex and triangle code it is about to run: about 9 µs per draw, 22 draws. Padding by 448 bytes leaves them on `fill_records` and `mesh_draw`. The mesh phase leaves about 2 KB of I-cache lines free and these helpers need 3.2 KB, so some overlap is unavoidable, but which lines they take should not depend on the build: pinning the per-draw cold helpers (these two, `set_mode_special`, the texture bind path) at fixed, measured colours is part of WC8.
- **What a game gets:** its options are its own table (`settings_init(menu, &table)`; the demo's is `src/scenes/game_settings.c`), the Start menu runs through the engine's `menu_driver` with a callback for its events, the Debug tab takes the game's scenes and items by registration, `engine_options_apply()` applies the system options a game names, and `tools/check_boundary.sh` (CI) fails when an engine directory includes, declares or links a game symbol.

## Wave 5 · WC6 `EngineConfig`, `make GAME=`, the minimal example game (2026-12-03, debug build, Analogue 3D, 3Dos 1.7.0 Unleashed+)

The fifth package of the engine/game boundary (ROADMAP_v2 §7.8: F3, F34), hot-neutral. One unattended chain after the WC5 ROM of the same sitting: WC6 with `BENCH_KIND="ALL AUDIO RSP UI"`, the `make SHOWCASE=1` tour, the `make TOUR=1` tour, then `minimal-debug.z64` (`make GAME=examples/minimal`). Files `2026-12-03-w5-wc6-{all,audio,rsp,ui}-...`.

| | WC5 | WC6 |
|---|---|---|
| Bench = All, Audio, RSP, UI against WC5 | | 0 regressions in all four |
| 64 pillars | 14.72 ms | 14.77 ms |
| 16 textured boxes, 1 / 8 textures | 3.45 / 4.23 ms | 3.42 / 4.13 ms |
| Bench = UI and Audio steps | | −0.1 to +0.5 % |
| Showcase tour, ten views | 8.25–11.18 ms | 8.21–11.11 ms, 60 FPS |
| Menu Sweep, Reset Soak (the tour ROM) | 34 items, 153 options; 0 B | the same |

- **The demo is unchanged** (`engine_init()` is `engine_init_ex()` with the defaults): the same boot rows (bank, `Audio initialized`), object, light, shadow and particle steps −0.0 to +1.0 %.
- **The minimal example game on the console** (158 lines of C; audio off): it boots to its scene in 4.3 ms of scene init and runs at 60 FPS with 1.5 ms of CPU per frame (update 0.04 ms, draw 1.45 ms, audio 0.01 ms) once the first seconds are over (D32). Its log shows the title, `Audio: off (EngineConfig.audio)`, no limit log and no assert. ROM 384 KB (release) / 432 KB (debug) against the demo's 624 / 864 KB; static RAM 558 KB against 818 KB. Not looked at by hand yet (a picture needs someone at the TV; its menu and Debug tab were shown in ares).
- **What a game gets:** `make GAME=<dir>` builds a game that lives in its own directory, with its own assets and ROM name, against the engine; `engine_init_ex(&ENGINE_CONFIG(...))` chooses audio, fonts, title, bank and the boot display state; CI builds `examples/minimal` in both variants, so the engine linking without the demo is checked on every change, and checks that `docs/GETTING_STARTED.md` quotes the example's real code.

## Wave 5 · WC7 textures, cube and floor without demo knowledge; engine state resets with the scene (2026-12-03, debug build, Analogue 3D, 3Dos 1.7.0 Unleashed+)

The sixth package (ROADMAP_v2 §7.8: F14, F15, F16, F23, F37), hot-neutral. One unattended chain: an anchor of the WC6 tree with `BENCH_KIND="ALL TMEM ASSETS SHADE"`, WC7 with the same playlist, its `LAYOUT_PAD=448` twin, the `make SHOWCASE=1` tour and the `make TOUR=1` tour. Files `2026-12-03-w5-wc7anchor-{all,tmem,assets,shade}-...`, `2026-12-03-w5-wc7-{all,tmem,assets,shade}-...`, `2026-12-03-w5-wc7-pad448-{all,tmem}-...`.

| | Anchor (WC6) | WC7 | WC7 pad448 |
|---|---|---|---|
| Bench = All, Assets, Shade against the anchor | | 0 regressions | 0 regressions |
| Bench = TMEM against the anchor | | +1.6 to +5.2 % (three steps at the gate: +5.0, +5.1, +5.2 %) | +0.8 to +4.1 %, 0 regressions |
| 64 pillars | 14.77 ms | 14.79 ms | 14.82 ms |
| 16 textured boxes, 1 / 8 textures (Bench = All) | 3.42 / 4.13 ms | 3.53 / 4.24 ms | 3.48 / 4.20 ms |
| `BENCH_TMEM` uploads, bytes, hits, misses | | equal in every step | |
| Showcase tour, ten views | 8.21–11.11 ms | 8.24–11.16 ms, 60 FPS | |
| Menu Sweep, Reset Soak (the tour ROM) | 34 items, 153 options; 0 B | the same; every `SCENE` row `tex_early=0` | |

- **Accepted by the rule for a hot-neutral stage** (the padded twin is inside the gate), and the texture steps' cost is explained: `texture_bind()` is the same code in all three ROMs (756 bytes, its source untouched) but it is not pinned, and removing `texture_init()` above it moved it. In the anchor it lies on I-cache lines 0x27E0–0x2AD4 (mostly lines the mesh phase leaves free), in the WC7 ROM on 0x37C0–0x3AB4 and in the twin on 0x3980–0x3C74 (libdragon's mode-change code, which every draw runs), and `tmem_bind()` moved onto the flat lighting's tail. About 5 µs per bind. The same lottery moved the Showcase by 2 % in WC5; WC8 pins the per-draw cold helpers (below).
- **Object, light, shadow and particle steps** +0.0 to +0.4 %; smooth steps ±0.4 % (the two world-space steps −4.3 and −4.5 %: the same cold-code lottery, in their favour).
- **Behaviour:** the Legacy scene now applies its options before its first frame after a reset (its scene init 49.2 → 52.8 ms with the panorama on: the load moved from the first update into init); the Showcase's `SHOW_HEAP` rows count its sprites (the wait before the row now comes after every free is queued).

### The per-draw cold helpers: where they lie decides 2–5 % (measured for WC8)

Five layouts of a "warm" block, a group of cold functions that run once per draw or per material change, linked at a fixed I-cache colour right after the hot block (scratch branch `stage/wc8a`, on the WC5 tree; each against the WC5 ROM of the same sitting; `BENCH_KIND="SHADE ALPHA TMEM MESH"` and the Showcase tour):

| Layout | Showcase hero view | Smooth steps | TMEM steps | Alpha steps | Flat mesh steps |
|---|---|---|---|---|---|
| WC5 as built (helpers wherever the linker put them) | 10.21 ms | | | | |
| 1: light setup and `shade_records_cold` on the buffer-switch code's lines | 9.95 ms | −1.8 to −3.2 % | +0 to +5.2 % | ±1 % | +0.2 to +0.5 % |
| 2: + the bind path before them, `set_mode_special` between | 9.93 ms | −1.6 to −3.1 %, one world-space step +2.9 % | +0 to +2.0 % | +0 to +1.6 % | +0.0 % |
| 3: `shade_records_cold` before the zone, light setup in it, the bind path over the free camera lines | 9.89 ms | −1.3 to −3.7 % | −5.1 to +3.2 % | −1.8 to +1.0 % | −1.6 to +0.2 % |
| 4: the bind path in the zone, the light setup after it | 10.06 ms | −0.9 to −3.1 % | −4.7 to −0.6 % | −2.0 to +3.6 % | −1.7 to +0.2 % |
| **5: `set_mode_special` and `shade_records_cold` before the zone, the light setup in it, the bind path right after** | **9.83 ms** | **−1.6 to −3.7 %** | **−2.3 to +1.7 %** | **−1.8 to +1.0 %** | **−1.1 to +0.3 %** |

The zone is the I-cache lines of libdragon's buffer-switch code (`rspq_next_buffer`, `__rspq_deferred_poll`, `memset`: about 1.6 KB that the mesh phase holds but, with the frame queue, hardly ever runs). Layout 5 is the one WC8 adopts: no step is more than 1.7 % slower than the best position the linker happened to find, and the Showcase is 3.7 % faster than in the WC5 ROM (1.9 % faster than in the WC3 ROM, where the helpers lay well by chance).

## Wave 5 · WC8a the warm block: per-draw cold helpers at fixed I-cache colours (2026-12-03, debug build, Analogue 3D, 3Dos 1.7.0 Unleashed+)

The first part of the wave's hot-changing stage, the orchestrator's: `hot_text.ld` links `lighting_vertex_setup`, `shade_records_cold`, `set_mode_special`, `tmem_bind` and `texture_bind` in a block after the hot block (layout 5 of the table above; [HARDWARE.md](HARDWARE.md), "Warm code"). The hot block itself is byte for byte the same, so the golden RDP captures hold by construction. One unattended chain: a WC7 anchor with `BENCH_KIND="ALPHA MESH"` (the WC7 ROM of the same sitting covers All, TMEM, Assets and Shade), WC8a with `BENCH_KIND="ALL TMEM ASSETS SHADE ALPHA MESH"`, its `LAYOUT_PAD=448` twin, the `make SHOWCASE=1` tour plain and padded, the `make TOUR=1` tour. Files `2026-12-03-w5-wc8a-{all,tmem,assets,shade,alpha,mesh}-...`, `2026-12-03-w5-wc8a-pad448-{all,tmem,shade,alpha,mesh}-...`, `2026-12-03-w5-wc8aanchor-{alpha,mesh}-...`.

| | WC7 | WC8a | WC8a pad448 |
|---|---|---|---|
| Regressions in the six kinds against WC7 | | 0 | 0 |
| 64 pillars | 14.79 ms | 14.78 ms | 14.83 ms |
| 16 textured boxes, 1 / 8 textures (Bench = All) | 3.53 / 4.24 ms | 3.41 / 4.17 ms | 3.42 / 4.16 ms |
| Bench = TMEM steps | | −0.6 to −4.8 % | −1.0 to −3.3 % |
| Bench = Shade, smooth steps | | −2.2 to −3.4 % | −2.4 to −3.7 % |
| Bench = Assets, textured and smooth meshes | | −2.3 to −3.1 % | −2.4 to −3.5 % |
| Bench = Alpha steps | | −2.7 to +1.6 % | −1.5 to +3.1 % |
| Bench = Mesh (flat reference) | | −0.6 to +0.4 % | −0.2 to +0.4 % |
| Showcase tour, ten views | 8.24–11.16 ms | 8.11–10.86 ms | 8.04–10.82 ms |
| Menu Sweep, Reset Soak (the tour ROM) | 34 items, 153 options; 0 B | the same; every `SCENE` row `tex_early=0` | |

- **The point is the third column.** The padded twin now measures what the plain build measures on the texture, smooth and Showcase rows (within 0.1–1.9 %, where WC7's twin differed from WC7 by up to 2.5 % on TMEM steps and builds differed from each other by up to 5 %): the helpers no longer move with the rest of the code.
- **Against WC7:** the Showcase 2.3 % faster in its hero view (10.22 → 9.98 ms), the texture steps 1.7–3.4 %, the smooth steps 2.2–3.4 %; object, light, shadow, particle and flat mesh steps unchanged (−0.4 to +0.4 %).
- **Still moving:** the Alpha steps (±3 %): their mode changes run libdragon's unpinned `rdpq_mode_*` code; and the Showcase's flat view (10.37 → 10.43 ms). Static RAM is unchanged in the demo (the block's padding, 1.2 KB, came out of the pads behind it); the minimal game pays 8 KB of padding (558 → 566 KB).

## Wave 5 · WC8 the engine owns the per-object draw loops (2026-12-03, debug build, Analogue 3D, 3Dos 1.7.0 Unleashed+)

The last package of the engine/game boundary and the second part of the wave's hot-changing stage (ROADMAP_v2 §7.8: F6, the hot remainders of F16 and F17): `render/instance.h` (two layouts over the pinned instance table with the loops `instance_draw`, `instance_matrix_draw`, `instance_shadow_casters`), scene objects with a mesh drawn by `scene_draw_objects`, `scene_draw_shadows()`, `floor_set_colors()`, per-camera orbit limits. No game file holds pinned code any more. One unattended chain against the WC8a ROMs of the same sitting: WC8 with `BENCH_KIND="ALL TMEM ASSETS SHADE ALPHA MESH"`, its `LAYOUT_PAD=448` twin, the `make SHOWCASE=1` tour, the `make TOUR=1` tour, then `minimal-debug.z64`. Files `2026-12-03-w5-wc8-{all,tmem,assets,shade,alpha,mesh}-...`, `2026-12-03-w5-wc8-pad448-{all,tmem,alpha,mesh}-...`.

| | WC8a | WC8 | WC8 pad448 |
|---|---|---|---|
| Regressions in the six kinds against WC8a | | 0 | 0 |
| 8 / 64 pillars | 2.80 / 14.78 ms | 2.73 / 14.63 ms | 2.76 / 14.67 ms |
| 16 pillars with shadows off / blob / projected | 4.55 / 4.91 / 7.36 ms | 4.46 / 4.82 / 7.24 ms | 4.50 / 4.84 / 7.26 ms |
| 16 textured boxes, 1 / 8 textures (Bench = All) | 3.41 / 4.17 ms | 3.37 / 4.21 ms | 3.40 / 4.25 ms |
| Bench = Alpha steps | | −3.5 to +0.0 % | −2.3 to +0.9 % |
| Bench = Mesh, Shade, Assets steps | | −2.2 to +1.2 %, −0.8 to −0.1 %, −3.7 to −0.2 % | −1.3 to +1.7 %, −0.7 to +0.0 %, −1.8 to −0.0 % |
| Bench = TMEM steps | | −1.5 to +3.0 % | −0.9 to +4.7 % |
| Showcase tour, ten views | 8.11–10.86 ms | 8.07–10.82 ms, the same draws and triangles | |
| Menu Sweep, Reset Soak (the tour ROM) | 34 items, 153 options; 0 B | the same; every `SCENE` row `tex_early=0` | |
| Golden RDP captures (ares, Bench = Mesh) | | 24 of 24 steps identical | |

- **The engine's loops are the old loops, and a little faster.** `instance_draw` is the benchmark's object loop and `instance_matrix_draw` the Showcase's, instruction for instruction, minus the eight pattern stores per object that the compiler added for the model matrix (`ENGINE_NOINIT`): object, light, shadow and particle steps 1.0–3.1 % less CPU, about 2.3 µs per pillar. The Legacy scene's objects no longer go through a 472-byte callback each.
- **Layout:** the hot block shrank from 25,856 to 25,248 bytes and the mesh phase from 15,604 to 15,160 (608 bytes spare, where there were 160); the warm block moved with the rare zone and shares the same lines as before (42 / 59 / 0 / 0 / 19).
- **A game gets this for nothing:** the minimal example now draws five objects with projected shadows through the engine's paths, with no pinned code, no `hot_game.py` roots and no line in a layout file: 2.84 ms of CPU a frame at 60 FPS on the console (it was 1.49 ms with one object and no shadows). In ares 64 pillars from an instance table cost what Bench = Objects costs (25.9 against 26.1 ms there), and a scene object about 3 µs more than a table entry.
- **The floor:** its colours are run-time values now, and its point-light path reads them from the stack where it had constants: the Showcase's floor takes 1.1 % longer (1,784 → 1,804 µs in the hero view), which the faster object loops more than pay for.
- **Still moving:** the TMEM steps that upload a texture for nearly every object (+2.3 to +4.7 %): libdragon's upload path, about 7 KB, is not pinned; the bind path is.
- **Not comparable with earlier runs:** Bench = Alpha step 5 (its scene objects are now drawn by the engine's path, 3.3 % faster), and the minimal game (another scene).

## D47 · anchored data: the libraries' static data and the heap at fixed D-cache colours (2026-12-04, debug build, Analogue 3D, 3Dos 1.7.0 Unleashed+)

Found while S7b (animated billboards and particles) was measured: its first ROM made **every** Bench = All step 0.13–0.17 ms slower than the anchor of the same sitting, five steps past the gate, while its own code measured the same (the particle slot ±5 µs, identical RDP commands). The profiler put the cost in three places that the stage does not touch: the benchmark's HUD (+83 to +150 µs), its update (+24 to +38 µs) and the entry of the object pass (+18 to +30 µs). A `LAYOUT_PAD=448` twin halved it and did not remove it.

**The cause.** The stage added 3.3 KB of `.data` and 3.9 KB of `.bss`. libdragon's static data is linked after the engine's and the game's, and the heap after all of it, so all three moved by that much: libdragon's built-in font (`__fontdb_monogram`, 3.2 KB, read for every glyph the HUD prints) from D-cache colours 0x0BE0–0x1887 to 0x1940–0x05E7, its font table from 0x06A0 to 0x15E0 and its paragraph builder from 0x0AA0 to 0x19E0, onto the colours of the frame loop's stack (0x1800–0x1FFF). Every glyph then evicted stack lines and was evicted by them. Nothing new ran. A pad of 448 bytes cannot show a shift of 3–4 KB, which is why the twin did not explain it.

**The proof**, in one console chain (each ROM `BENCH_KIND=ALL`; differences against the anchor, per profiler slot, the same in all 28 steps):

| ROM | font at colour | HUD | update | 32 particles | empty scene |
|---|---|---|---|---|---|
| Anchor (the tree before S7b) | 0x0BE0 | | | 1.56 ms | 0.95 ms |
| S7b as built | 0x1940 | +58 to +65 µs | +8 to +13 µs | 1.65 ms | 1.03 ms |
| S7b, `LAYOUT_PAD_RODATA=4768 LAYOUT_PAD_BSS=4288` (its data back at the anchor's colours) | 0x0BE0 | +11 to +18 µs | −1 to +3 µs | 1.57 ms | 0.96 ms |
| The anchor's tree, `LAYOUT_PAD_RODATA=3424 LAYOUT_PAD_BSS=3904` (its data at S7b's colours) | 0x1940 | +43 to +51 µs | +3 to +8 µs | 1.61 ms | 1.00 ms |

**The fix** (`src/engine/hot_data.ld`, [HARDWARE.md](HARDWARE.md) "Anchored data"): the libraries' `.data` comes first in `.data` from colour 0x0070 (the fonts first), the libraries' `.bss` first in `.bss` after the particle pool, from colour 0x06A0 (the text state first), and the heap starts at colour 0x1400: the colours of the anchor build. A game's size no longer moves any of them. Second chain, the same sitting:

| ROM | HUD against the row above | 64 pillars | 32 / 128 particles | 16 boxes, 1 / 8 textures |
|---|---|---|---|---|
| Anchor (not anchored) | | 14.63 ms | 1.56 / 3.13 ms | 3.37 / 4.21 ms |
| The same tree, anchored | −3 to +4 µs | 14.60 ms | 1.56 / 3.14 ms | 3.33 / 4.18 ms |
| The same, `LAYOUT_PAD=448` | +8 to +14 µs | 14.68 ms | 1.59 / 3.16 ms | 3.36 / 4.25 ms |
| S7b on the anchored layout | +9 to +16 µs against the anchored base | 14.65 ms | 1.58 / 3.15 ms | 3.34 / 4.18 ms |
| The same, `LAYOUT_PAD=448` | +10 to +19 µs | 14.71 ms | 1.58 / 3.16 ms | 3.36 / 4.18 ms |

- The anchored tree against the anchor: 0 regressions, every step −1.2 to +1.1 %. S7b on it against the anchored tree: 0 regressions, every step +0.0 to +1.3 % (at most 0.05 ms), plain and padded: the stage's real cost on the steps that do not use it.
- **Cost:** 17.9 KB of static RAM in the demo (818.1 → 836.0 KB) and 14 KB in the minimal game: the padding in front of the three anchors.
- **What still moves:** the engine's and the game's own unpinned data (linked after the libraries', it moves with what is linked before it: the HUD's remaining 10–15 µs), and unpinned code (the Alpha steps, libdragon's texture upload path).
- **The lesson for measuring:** a constant that appears in every step and in no slot the change touches is placement until shown otherwise, and a 448-byte pad only tests shifts of that size: compare symbol colours (`nm`, address modulo 8 KB for data and 16 KB for code) between the two ELFs.

## Phase 3 · S7b sprite animation drawn: animated billboards, textured particles (2026-12-04, debug build, Analogue 3D, 3Dos 1.7.0 Unleashed+)

The renderer for S7a's sheets ([SPRITE_ANIM.md](SPRITE_ANIM.md)): `render/anim_texture`, parts of a sheet in the TMEM owner, `BillboardData.anim`, `ParticleEmitterDef.sheet`. Hot-changing (`particle_draw` 1,800 → 1,948 bytes). Three review rounds; the first console run led to D47 (above). One unattended acceptance chain on the anchored layout: an anchor of the tree before the stage (`BENCH_KIND=ALL`), S7b with `BENCH_KIND="ALL SPRITES"`, its `LAYOUT_PAD=448` twin, the `make SHOWCASE=1` tour, `BENCH_KIND=SPRITES BENCH_SHOTS=1` (a picture of every step), the `make TOUR=1` tour. Files `2026-12-04-p3-s7b-anchor-all-...`, `2026-12-04-p3-s7b-{all,sprites}-...`, `2026-12-04-p3-s7b-pad448-{all,sprites}-...`.

| | Anchor | S7b | S7b pad448 |
|---|---|---|---|
| Bench = All against the anchor | | 0 regressions, +0.2 to +2.1 % (at most 0.07 ms) | 0 regressions, +0.0 to +2.1 % |
| 64 pillars | 14.61 ms | 14.68 ms | 14.76 ms |
| Flat particles, 32 / 128 (Bench = All) | 1.57 / 3.15 ms | 1.60 / 3.17 ms | 1.59 / 3.16 ms |
| 16 textured boxes, 1 / 8 textures | 3.34 / 4.19 ms | 3.37 / 4.20 ms | 3.37 / 4.20 ms |
| Menu Sweep, Reset Soak (the tour ROM) | | 34 items, 153 options; 0 B; every `SCENE` row `tex_early=0` | |
| Golden RDP captures (ares, Bench = Mesh); flat particle captures | | 24 of 24 identical; 6 of 6 identical | |

**Bench = Sprites** (23 steps; `uploads_ok=yes` in every step whose sheets fit TMEM whole):

| Step | Uploads a frame | Cost |
|---|---|---|
| 8 / 32 / 64 billboards of one sheet larger than TMEM (`gem_spin`, 32×32 frames), in list order | 8 / 32 / 64 | 208 / 199 / 200 µs each |
| 32 / 64 of them grouped by frame | 8 / 8 | 131 / 118 µs each |
| 8 / 32 / 64 billboards of one sheet that fits whole (`gem_spin16`) | 1 | 108 / 88 / 85 µs each |
| 32 / 64 billboards of four whole sheets, grouped | 4 | 98 / 90 µs each |
| 32 / 64 static billboards (reference) | 1 | 92 / 89 µs each |
| 64 / 128 flat particles, additive; 128 alpha | 0 | 14.9 / 14.2 µs; 14.1 µs each |
| 32 / 64 / 96 / 128 textured particles, additive | 1 | 28.8 / 24.8 / 23.5 / 22.9 µs each |
| 128 textured particles, alpha; both blends | 1 | 22.9; 23.0 µs each |
| 32 billboards + 128 textured particles | 2 | 92 µs; 22.0 µs each |
| 16 large textured particles (the picture step) | 1 | 34.5 µs each |

- **The acceptance metric holds:** uploads per frame equal the sheets on screen for sheets that fit TMEM whole, however many sprites show them. An animated billboard of such a sheet costs what a static billboard costs. A sheet larger than TMEM uploads a frame at a time: one upload per billboard in list order, one per distinct frame when the game groups them.
- **A textured particle costs 1.6 times a flat one** (22.9 against 14.2 µs at 128): libdragon's textured triangle. The flat path is unchanged: the same RDP commands, the particle slot within 12 µs of the anchor in every step.
- **The demo:** the Showcase's torches burn with the `flame16` sheet: its torch-lit views take 0.22–0.27 ms more than before (gate at sunset 10.65 → 10.87 ms, night wide 10.82 → 11.08 ms; `particle_us` 460–609 → 703–857 µs), its day views the same (hero 9.92 → 9.89 ms); 60 FPS in every view. The Legacy scene's crystal (one animated billboard of the oversized `gem_spin` sheet, a glint on its turn event) adds 0.40 ms of drawing there (6.58 → 6.98 ms).
- **Pictures from the console** (`BENCH_SHOTS=1`): all four sheets draw as billboards with clean frame edges (frames are inset by half a texel), the picture step shows its sixteen flames, the Showcase's torches show flames. The first build's picture step was empty (the picture was taken before its slow emitter had spawned): it now starts full, and logs how many particles are alive at the picture's frame.
- **Budgets:** ROM 624 → 640 KB, static RAM 836.0 → 852.0 KB (the sprite benchmark, the engine's sheet code, the four 16-texel sheets); the particle phase has 176 bytes of its I-cache span left and its stack starts 0x30 above the particle pool in the debug build.

## Wave 6 · S11b-base boot-only benchmark kinds (2026-12-04, debug build, Analogue 3D, 3Dos 1.7.0 Unleashed+)

A preparation for the stages that add benchmark kinds: the Debug tab's Bench item holds 24 choices and had 23. `BENCH_KINDS` is two lists now, the menu's (20 kinds) and the boot-only ones (Layout, RSP, Display: `make BENCH=1 BENCH_KIND=<NAME>`). Hot-neutral. One chain: an anchor of the tree before, the change with `BENCH_KIND="ALL LAYOUT"`, the `make SHOWCASE=1` tour. File `2026-12-04-w6-s11bbase-all-...`.

- Bench = All against the anchor: 0 regressions, every step −1.0 to +0.0 % (64 pillars 14.68 → 14.64 ms). Bench = Layout, now boot-only, ran its 12 steps from the boot ROM.
- With it: a Showcase tour started with Z no longer sends a picture per view to a listening PC (each transfer stalls the game for about 0.2 s; found in the log of a hands-on session); the boot tour of `make SHOWCASE=1` still sends its ten.

## Phase 4 · T0 the Tiny3D spike (2026-12-04, debug builds, Analogue 3D, 3Dos 1.7.0 Unleashed+)

A throwaway game on the engine (`examples/t0spike`, the local branch `stage/t0`; nothing merged) that draws with Tiny3D `2f509c4` inside the frame queue, beside the CPU path. Four chains in one sitting: the cost ROM, the mixed ROM (agreement, texture memory, validator, rings, Reset Soak, a 600 s soak with music), the same sequence with 4 MB taken away at boot, and the second ring test; a fifth ROM drew a model authored in Blender with Fast64. Rows: `2026-12-04-p4-t0-{cost,mixed,ring2}-debug-a3d.csv`. What each answer means for Phase 4: [ROADMAP_v2.md](ROADMAP_v2.md) §8.2.

**Cost** (the benchmark's pillar grid and camera, no floor; 240 measured frames a step; the Tiny3D steps submit all 2,048 triangles, the CPU path draws the 1,011 that face the camera):

| Step | Pillars | FPS | CPU ms | Pass µs | RDP busy ms | Late of 240 |
|---|---|---|---|---|---|---|
| CPU path | 64 | 60.0 | 14.59 | 13,647 | 8.38 | 0 |
| Tiny3D, sun, blocks | 64 | 60.0 | 1.96 | 1,077 | 8.36 | 0 |
| Tiny3D, unlit, blocks | 64 | 60.0 | 1.96 | 1,066 | 8.37 | 0 |
| Tiny3D, sun + 4 point lights, blocks | 64 | 60.0 | 2.01 | 1,100 | 8.37 | 0 |
| Tiny3D, sun, immediate (no blocks) | 64 | 60.0 | 2.51 | 1,621 | 8.35 | 0 |
| Tiny3D, sun, blocks, scale-and-translate matrices | 64 | 60.0 | 1.52 | 604 | 8.38 | 0 |
| Tiny3D, sun, blocks, static matrices | 64 | 60.0 | 1.17 | 264 | 8.38 | 0 |
| Tiny3D, sun, blocks, RDP anti-aliasing | 64 | 60.0 | 2.05 | 1,091 | 12.52 | 0 |
| Tiny3D, sun + 4 point lights, blocks, anti-aliasing | 64 | 55.8 | 2.07 | 1,143 | 12.41 | 19 |
| Tiny3D, sun, blocks | 128 | 53.5 | 2.98 | 2,045 | 15.76 | 29 |
| Tiny3D, sun, blocks | 256 | 38.5 | 4.90 | 3,930 | 22.76 | 134 |
| Tiny3D, sun, blocks, with music | 64 | 60.0 | 2.34 | 1,079 | 8.38 | 0 |
| CPU path, with music | 64 | 60.0 | 14.93 | 13,656 | 8.40 | 0 |

- **CPU: 13 % of the CPU path's** for the same 64 pillars (1.96 against 14.59 ms for the whole frame; the pass alone 1.08 against 13.65 ms, 8 %). Per object the pass costs 17 µs, of which Tiny3D's rotation-matrix builder and the fixed-point conversion are most: 9 µs with a scale-and-translate builder, 4 µs with a static matrix, 25 µs without blocks. The CPU path costs 213 µs per pillar.
- **The RDP is the limit.** Its time is the same on both paths (8.4 ms for 64 pillars); 128 pillars keep it busy 15.8 ms and drop to 53.5 FPS with 3 ms of CPU; anti-aliasing costs +50 % RDP time. Lighting on the RSP is nearly free for the CPU; sun and four point lights with anti-aliasing dropped 19 frames with the RDP at 70 % of the frame, which points at the RSP (not measured here).
- No audio gap in any step.

**The mixed frame** (17 Tiny3D pillars, a quad and Tiny3D's example model, then 17 CPU-path pillars, two textured crates, particles and text): 60.0 FPS, 6.32 ms of CPU, RDP 7.19 ms, 0 late, 0 torn. Position and depth agree between the paths (a shared pillar: 1,730 pixels by both, 0 by Tiny3D alone, 2 by the CPU path alone; depth within 40 of 2^18 units). Without `tmem_invalidate()` after the Tiny3D pass the next CPU-path crate shows the model's texture (its average colour 987/945/975 against 869/666/522 with it). Validator on for 300 frames: 0 errors. Reset Soak ×10: 0 bytes. 600 s with music: 36,240 frames, 0 late, 0 torn, 0 audio gaps. With 4 MB taken at boot: the same results.

**Matrix rings** (256 pillars, no artificial load, the first, middle and last object's matrix read back from the RSP; frames in which the RSP used another frame's matrix, of 119):

| Load | Matrices written | Ring 1 | Ring 2 | Ring 3 | Ring 4 |
|---|---|---|---|---|---|
| large pillars (RDP-bound) | in the frame's own update | 0 / 99 / 119 | 0 / 0 / 0 | 0 / 0 / 0 | 0 / 0 / 0 |
| large pillars | one frame ahead | 119 / 119 / 119 | 0 / 59 / 119 | 0 / 0 / 0 | 0 / 0 / 0 |
| small pillars, 5 lights (RSP-bound) | in the frame's own update | 7 / 119 / 119 | 0 / 0 / 0 | 0 / 0 / 0 | 0 / 0 / 0 |
| small pillars, 5 lights | one frame ahead | 119 / 119 / 119 | 0 / 113 / 119 | 0 / 0 / 0 | 0 / 0 / 0 |

Tiny3D reads a matrix when the RSP runs the command, so one slot per object is overwritten while the earlier frame still needs it: the pictures of the ring-of-1 steps show pillars at two heights. Ares shows the same pattern. The first ring test (64 pillars behind an RDP load) could not fail: the CPU waited in `display_get` while the RSP read the matrices, and it probed the object read first.

**A model from Blender.** A lantern with two Fast64 materials (Blender 5.2.2, Fast64 2.6.1 at `4851cd3`, background mode) → `.glb` → `gltf_to_t3d` → 2,112 bytes, drawn on the console. The first export asserted in libdragon at load (a texture 96 texels wide set to repeat); the rule and two others are in ROADMAP_v2 §8.2.

## Phase 3 · S11b material effects: repeat, scroll, a detail texture, mipmaps (2026-12-04, debug build, Analogue 3D, 3Dos 1.7.0 Unleashed+)

A textured material can repeat and scroll its texture, multiply a detail texture over it and draw its mip levels ([RENDERING.md](RENDERING.md), "Material effects"). Hot-changing in the warm block only (5,664 → 7,488 B); the hot block, the pinned data and the anchors are identical, and Bench = Mesh's golden RDP capture is 24 of 24 in ares. One chain of six ROMs: an anchor of the tree before (`BENCH_KIND="ALL MESH TEXTURES TMEM ALPHA SPRITES"`), the stage with the same kinds and Material, a `LAYOUT_PAD=448` twin (All, Material), Material with a picture per step, the tour, the Showcase tour. Files `2026-12-04-p3-s11b-*`.

- **What was there before: 0 regressions in every kind** against the anchor. Bench = All −2.2 to +0.6 % (64 pillars 14.64 → 14.60 ms); Mesh −0.6 to 0.0 %; Textures −2.4 to −0.6 %; TMEM −3.8 to −0.2 %; Alpha −1.7 to −0.1 %; Sprites −9.9 to 0.0 % (the steps that upload a texture per billboard are 5–10 % cheaper: the bind path's code moved, and that path is known to move with layout).
- **The Showcase tour:** 60 FPS in all ten views, 8.11–11.12 ms of CPU (8.04–11.08 before), heap 1,056 KB (1,055). **The tour:** `TOUR,18,end`, the Menu Sweep 35 items and 157 options (one new option, Environ → Water FX), ten resets 0 bytes, `tex_early=0` in every scene switch.

**Bench = Material** (16 or 32 boxes of a 32×32 CI4 texture, then a field of 36 ground tiles that fills the screen; object loop µs per frame):

| Step | Objects µs | Per draw against plain | Uploads / frame | RDP busy ms |
|---|---|---|---|---|
| 16 boxes plain | 2,370 | — | 1 | 1.06 |
| 16 boxes repeat / scrolled | 2,670 / 2,663 | +19 / +18 µs | 1 | 1.09 / 1.05 |
| 16 boxes detail / detail, both scrolling | 2,876 / 2,861 | +32 / +31 µs | 2 | 1.10 / 1.11 |
| 16 boxes two-layer translucent smooth | 3,391 | | 2 | 1.38 |
| 32 boxes plain / scrolled / two-layer | 4,502 / 5,065 / 5,396 | +18 / +28 µs | 1 / 1 / 2 | 1.67 / 1.67 / 1.75 |
| 16 ground boxes without / with mipmaps | 2,752 / 2,815 | +4 µs for the mipmaps | 1 | 1.09 / 1.12 |
| the same with fog | 3,111 / 3,169 | | 1 | 1.09 / 1.12 |
| field without mipmaps / mipmapped / with detail | 3,198 / 3,276 / 3,402 | | 1 / 1 / 2 | 3.66 / 4.38 / 4.38 |

- **A scroll costs no upload and nothing beyond the effect path** (+18 µs per draw: the bind's check and the mode bits); a detail texture +31 µs per draw and one more upload a frame. Tiles are set once per material and frame (15 of 16 binds find them set).
- **2-cycle mode on the RDP:** nothing measurable on small objects; a full screen of ground +0.72 ms (+20 %).
- **Mipmaps halve the far field's shimmer:** the mean difference between neighbouring pixels in the far band 8.47 → 3.81, the near band unchanged (6.92). The pictures show the moiré of the far ground gone.
- **The padded twin:** Bench = All's mesh steps +0.9 % (64 pillars 14.60 → 14.73 ms), every step within 0.03 ms otherwise. The Material steps +0.5 to +3.2 % (at most 0.14 ms): above the 2 % of the acceptance on six of eighteen steps. They call libdragon's unpinned mode code at every draw, as the translucent steps do.
- **The Legacy scene** with the pond (two translucent layers) and the mipmapped path: 60 FPS; about 1.9 ms more CPU in the boot view than before (7.3 → 9.2 ms in the `BOOT` rows).
- **Heap:** +8.5 KB in the Legacy scene, 0 in the Showcase. A step of about 4 KB that the developer could not place was traced to libdragon's mixer: a voice's sample ring is allocated the first time a sound plays on it ([LIBDRAGON_FINDINGS.md](LIBDRAGON_FINDINGS.md)).
- **Load time:** the Showcase's init 166 → 173 ms (+4 %) with five more files in the ROM's directory.
- **In ares, not on the console:** the validator over all 18 steps (0 messages), and the fallback check: a material whose texture the TMEM owner cannot place, drawn after a detail material, tripped libdragon's RSP assert before the review's fix and draws plain after it.

## Phase 3 · S14 exit (2026-12-04, debug build, Analogue 3D, 3Dos 1.7.0)

The exit build (the tree after S11b) measured in one evening. First, at the owner's hands, two ROMs with the console's **overclock off**; then on **Unleashed+** (the reference mode): every benchmark kind in one playlist ROM, the boot-only kinds, the tour and the Showcase tour, and last the start build of the phase (`9fe0905`, 2026-09-25) as the sitting's anchor. Files `2026-12-04-p3-exit-*`.

**Against the start build, same sitting** (Bench = All; the start build's run equals its run of 2026-12-02, 0 regressions either way):

| Step | Start | Exit | CPU |
|---|---|---|---|
| empty scene | 0.98 ms | 0.98 ms | 0 % |
| 8 / 16 / 24 / 32 pillars | 3.61 / 6.12 / 8.61 / 11.11 ms | 2.76 / 4.46 / 6.14 / 7.83 ms | −24 to −30 % |
| 48 pillars | 45.5 FPS, 21.91 ms | 60 FPS, 11.26 ms | −49 % |
| 64 pillars | 34.4 FPS, 29.08 ms | 60 FPS, 14.62 ms | −50 % |
| lights 0–4 | 6.13–6.68 ms | 4.46–5.02 ms | −25 to −27 % |
| textures 1–8 | 5.29–5.45 ms | 3.33–4.08 ms | −25 to −37 % |
| shadows 0 / 1 / 2 | 6.16 / 6.72 / 9.90 ms | 4.49 / 4.84 / 7.26 ms | −27 to −28 % |
| particles 32–128 | 1.80–3.80 ms | 1.60–3.18 ms | −11 to −16 % |
| fill rate 1–8 layers | 1.00–1.02 ms | 0.97–0.98 ms | −3 to −4 % |

No step is slower. RDP time is unchanged except the texture steps (1.23 → 1.08 ms: CI4 and residency, S6).

**The other kinds** (each against the last run of the stage that added or last touched it; other sittings, same mode): Audio −0.9 to 0 %, 0 gaps; UI −0.6 to +3.3 %; Assets −1.5 to +0.4 %; Sky 0 to +3.8 %; LOD −1.9 to +1.0 %; Shade −0.5 to +0.3 %; Anim within 0.15 ms; RSP −1.5 to 0 %; Mesh, TMEM, Alpha, Sprites and Material within +1.8 % of the afternoon's S11b run: 0 regressions in every kind. Overload (60 FPS up to 10 ms of added work, then 48.7 / 43.2 / 38.2 / 32.1 FPS), Latency and Layout ran as designed; Display: twelve modes at 60 FPS, 0 late, 0 torn. The Showcase tour: 60 FPS in ten views, 8.09–11.14 ms. The tour: `TOUR,18,end`, Menu Sweep 35 items / 157 options, ten resets 0 bytes.

**With the overclock off** (the owner's setting; the same ROMs, minutes apart):

| Step | Unleashed+ | Overclock off |
|---|---|---|
| empty scene | 0.96 ms, RDP 0.42 | 1.40 ms, RDP 1.17 |
| 32 pillars | 60 FPS, 7.82 ms, RDP 4.33 | 60 FPS, 12.09 ms, RDP 10.53 |
| 48 pillars | 60 FPS, 11.25 ms | 39.9 FPS, 17.43 ms |
| 64 pillars | 60 FPS, 14.60 ms, RDP 8.53 | 30.0 FPS, 22.64 ms, RDP 20.17 |
| 8 fill layers | 60 FPS, RDP 13.46 | 43.7 FPS, RDP 22.47 |
| Showcase tour, day views | 60 FPS, 8.1–10.4 ms | 55–60 FPS, 12.8–16.3 ms |
| Showcase tour, sunset to night | 60 FPS, 10.0–11.1 ms | 40–46 FPS, 15.3–17.2 ms |

Every step needs 44–65 % more CPU time and the RDP 1.7–2.8 times as long. libdragon logged six late vblank interrupts in these two runs and none on Unleashed+. This is the record for stock timing that D41 asked for; it is far from September's runs (6–12 % slower than Unleashed+), so September's console was in another mode.

**Heap** (the tour ROM's new `TOUR_HEAP` rows: the heap in use as each stop ends): the Legacy scene after init 1,049,152 B, with the menu open 1,147,368 B; the Showcase after boot 915,664 B, in the tour 1,155,296 B and 1,253,512 B with its menu open (the peak); the mesh viewer 956,176–991,464 B. The exit criterion as written (the Legacy scene under 1,000 KB and within 8 KB of the ledger) is not met; the owner restated it: the tour's peak at most 1,536 KB ([ROADMAP_v2.md](ROADMAP_v2.md) §7.6).

## Phase 4 · T1 Tiny3D build integration (2026-12-05, debug builds, Analogue 3D, 3Dos 1.7.0 Unleashed+)

What linking Tiny3D costs a game that does not draw with it, and the example that does ([RENDER_PATHS.md](RENDER_PATHS.md)). One chain of six ROMs built with one `SOURCE_DATE_EPOCH`: the demo's benchmark build (`BENCH_KIND="ALL AUDIO UI"`), its twin with Tiny3D and the module linked (`T3D=1 T3D_KEEP=1`: the module's functions kept as link roots, none called), the plain build a second time as the noise reference, the same pair for Bench = RSP, and `examples/t3d`'s self-checking ROM. Files `2026-12-05-p4-t1-*`.

| Kind | Linked twin against plain | Plain against its own repeat |
|---|---|---|
| All (28 steps) | −0.2 to +1.0 % | −0.2 to +1.0 % |
| Audio (8 steps) | −0.2 to 0.0 %, 0 gaps | −0.2 to 0.0 % |
| UI | −0.2 to 0.0 % | −0.1 to +0.2 % |
| RSP | −0.1 to 0.0 % | — |

- **Within the ±1 % of the acceptance, and within the sitting's own noise.** The one +1.0 % is the empty scene, 0.96 → 0.97 ms, which the plain build's repeat shows as well. 64 pillars: 14.60 ms and RDP 8.53 ms in both builds.
- **A build that switches Tiny3D on and never calls it** (`T3D=1` alone) links nothing of it: its stripped ELF, symbols and filesystem are byte-identical to its twin (CI), so it was not run.
- **What the linked twin moves** (`tools/layout_twin.py`, debug and release): the hot map, pinned code, pinned data and the three anchors are unchanged; the sections after `.text` move by whole 8 KB steps and keep their cache colours; 25 symbols of 18 cold libm members land in another order. Static RAM 868 → 900 KB, ROM 656 → 672 KB.
- **The example** (the floor, a CPU-path pillar, a Tiny3D cube; its picture is in the README): 60 FPS, 0 late; 2.2–2.6 ms of CPU a frame outside the reset test; ten resets 0 bytes; the validator on for 300 frames: 0 errors (32 warnings in the frame it joined); 26,112 B of heap for the scene's matrix ring and camera matrices. The row that spans the picture transfer and the resets shows 57.3 FPS and one torn flip, as those do.

## Phase 4 · T3 a model from Blender in the example (2026-12-05, debug build, Analogue 3D, 3Dos 1.7.0 Unleashed+)

The asset pipeline ([ASSET_PIPELINE.md](ASSET_PIPELINE.md)) changes no engine code, so its console check is the example game with a model that went through the whole chain: a lantern authored in Blender 5.2.2 with Fast64 2.6.1 (72 triangles, 152 vertices, two materials, one CI4 texture; `.t3dm` 3,290 bytes), drawn by Tiny3D between the CPU-path pillar and the Tiny3D cube. File `2026-12-05-p4-t3-example-debug-a3d.csv`.

- **60 FPS, 0 late frames; 2.64 ms of CPU a frame** (2.61 ms before the model: T1); ten resets 0 bytes; the validator on for 300 frames: 0 errors. The cube, drawn before the model in the same pass, keeps its flat colours, and no stone texel shows on the pillar or the floor: no state leaks between them.
- **Heap:** 4,448 bytes for the model, its texture and its recorded block (ares, the stage's probe).
- **An unattended run of the T1 example** (the ROM left on the console between sittings): 5,850 s, 586 rows, every one at 60.0 FPS with 0 late and 0 torn frames, the heap constant at 834,568 bytes.

## Phase 4 · T2 the RSP's clock and Bench = T3D (2026-12-05, debug builds, Analogue 3D, 3Dos 1.7.0 Unleashed+)

The RSP span ([PROFILING.md](PROFILING.md)) and the benchmark that puts both render paths and every fill class in one ROM ([RENDER_PATHS.md](RENDER_PATHS.md) section 3). One chain with one build date: an anchor of the tree before, the stage (`BENCH_KIND="ALL AUDIO UI"`), its `LAYOUT_PAD=448` twin, Bench = T3D with a picture per step; then one more ROM, an experiment (below). Files `2026-12-05-p4-t2-*`.

**The gate.** Against the anchor: 0 regressions in All, Audio (0 gaps) and UI. Every step is slower by 0.04 to 0.07 ms, the texture steps by 0.10 to 0.17 ms: the instrument and the 1.3 KB by which it moves cold code. Inside one ROM the two marks cost 0.03 ms a frame (1.95 → 1.98 ms at 64 Tiny3D pillars). The padded twin: 0 to +4 % (at most 0.04 ms). The acceptance asked for at most 0.05 ms: met for the marks, not for every step of the ROM-to-ROM comparison.

**Both paths, 64 pillars, the sampler off:** the CPU path 14.73 ms of CPU a frame, Tiny3D 1.98 ms: 13 % (the limit is 25 %). Per Tiny3D object: 15 µs with the rotation builder, 7.5 µs with scale and translation, 4.4 µs with a static matrix, 26 µs without a recorded block. The 4 kHz sampler costs the CPU path 2.7 ms a frame (17.43 against 14.73 ms) and Tiny3D 0.16 ms: CPU figures come from the sampler-off steps.

**The RSP span is the RDP's busy time plus the time to the first release**, in every step:

| Step | Span ms | RDP busy ms | Span − RDP | FPS | Late of 240 |
|---|---|---|---|---|---|
| CPU path, 64 pillars | 13.67 | 8.55 | 5.1 | 60.0 | 0 |
| Tiny3D 32 / 64 / 96 pillars, sun | 6.49 / 11.02 / 15.02 | 4.25 / 8.48 / 12.48 | 2.2 / 2.5 / 2.5 | 60.0 | 0 |
| Tiny3D 128 / 192 / 256 pillars | 18.72 / 23.61 / 26.08 | 15.97 / 20.57 / 22.92 | 2.8 / 3.0 / 3.2 | 53.1 / 42.3 / 38.3 | 31 / 100 / 135 |
| 64 pillars unlit / sun / sun + 4 point lights / 7 lights | 10.93 / 11.02 / 13.67 / 14.80 | 8.47 / 8.48 / 8.48 / 8.48 | 2.5 / 2.5 / 5.2 / 6.3 | 60.0 | 0 |
| 64 pillars, RDP anti-aliasing | 15.23 | 12.67 | 2.6 | 60.0 | 0 |
| 64 pillars, 4 point lights + anti-aliasing (T0's case) | 18.00 | 12.62 | 5.4 | 55.4 | 20 |
| 4 full-screen layers, flat | 7.83 | 7.63 | 0.2 | 60.0 | 0 |

The wait at the frame's start, which the review expected to be the large part, is 0.23 ms in every step, and clearing Z through the RDP in place of libdragon's fence changes nothing (10.98 against 11.02 ms at 64 pillars; 53.5 against 53.1 FPS at 128). The sampler shows where the time goes: for 2.3 to 2.7 ms of every frame the RSP runs with the RDP idle (5.3 ms with four point lights), then the RDP is busy until the span ends. libdragon holds a frame's RDP commands back until the RSP's first buffer switch ([LIBDRAGON_FINDINGS.md](LIBDRAGON_FINDINGS.md), finding 11): the RDP starts each frame that much late, and the frame's cost on that side is the time to the first release plus the RDP's work. T0's dropped frames are 5.4 + 12.6 ms against a 16.7 ms frame.

**The experiment: ending the hold at the frame's start.** A temporary build (not committed) runs a block that holds one RDP command right after the Z clear, which makes the RSP switch buffers and so releases the hold at once:

| Step | Span ms | FPS | Late of 240 |
|---|---|---|---|
| CPU path, 64 pillars | 13.67 → 8.77 | 60.0 | 0 |
| Tiny3D 64 / 96 pillars | 11.02 → 8.76, 15.02 → 12.74 | 60.0 | 0 |
| Tiny3D 128 pillars | 18.72 → 16.37 | 53.1 → 60.0 | 31 → 0 |
| Tiny3D 192 / 256 pillars | 23.61 → 21.28, 26.08 → 23.69 | 42.3 → 46.9, 38.3 → 42.2 | 100 → 66, 135 → 101 |
| 64 pillars, sun + 4 point lights / 7 lights | 13.67 → 9.69, 14.80 → 11.39 | 60.0 | 0 |
| 64 pillars, 4 point lights + anti-aliasing | 18.00 → 13.03 | 55.4 → 60.0 | 20 → 0 |
| the fill steps, the steps that clear Z through the RDP (not patched) | unchanged | | |

RDP busy time and CPU time are unchanged; the RSP and the RDP then overlap from the frame's first command. The ceiling moves from 96 to 128 Tiny3D pillars, and the CPU path's frames reach the screen 4.9 ms sooner. It becomes stage T2b; the cost table of RENDER_PATHS section 3 is filled from the sitting after it.

**Fill, per full screen** (RDP busy, the slope over 1, 2 and 4 layers; the empty frame with sky and HUD is about 0.4 ms): flat or textured with Z 1.80 ms, with fog 1.81, cut-out 1.44, blended 2.39, RDP anti-aliasing 2.48, 2-cycle (detail) 2.52. **Triangle setup on the RDP:** the same pixels as 2 or as 2,048 triangles: 1.87 against 7.77 ms, about 2.9 µs per triangle. **Passes:** the same 64 objects in 1, 4 or 16 Tiny3D passes: 8.22, 9.89 and 13.50 ms of CPU, 0.35 to 0.56 ms for each further pass with the texture uploads it forces.

## Phase 4 · T2b the hold released: measured, then switched off (2026-12-05, debug builds, Analogue 3D, 3Dos 1.7.0 Unleashed+)

The engine's Z clear followed by a block that makes the RSP switch RDP buffers, which ends libdragon's hold on the frame's RDP commands ([ENGINE.md](ENGINE.md#the-hold-released-experimental-off-by-default)). One chain: the T2 build as anchor, the change (`BENCH_KIND="ALL AUDIO UI"`), its `LAYOUT_PAD=448` twin, Bench = T3D, then the tour, the Showcase tour and the example. Files `2026-12-05-p4-t2b-*`.

- **The four benchmark ROMs ran clean.** Against the anchor: 0 regressions in All, Audio (0 gaps) and UI; CPU time 0 to +2.0 %. The RSP span: the empty scene 0.56 ms in both; 8 / 32 / 64 pillars 2.13 → 1.53, 6.88 → 4.46 and 13.68 → 8.77 ms; shadows 6.29 → 4.10 ms; 8 textured boxes 2.04 → 1.40 ms; eight fill layers unchanged (13.6 ms). Bench = T3D as in T2's experiment: 64 Tiny3D pillars 8.76 ms, 128 pillars 60.0 FPS with 0 late frames, four point lights with anti-aliasing 60.0 FPS. The golden RDP capture in ares: 24 of 24.
- **The tour ROM hung the RDP** 41 s in, at its dialog stop in the Legacy scene: `RSP CRASH | rsp_queue | display_get`, "wait loop timed out", "RDP CRASHED: the code triggered a RDP hardware bug"; DP_STATUS busy with a start and an end pending, the RDP's current address inside a dynamic buffer and a 256-byte buffer queued behind it; the commands around it are the text box's offscreen layer being attached (`2026-12-05-p4-t2b-tour-rdp-crash-debug-a3d.txt`). The Showcase tour and the example did not run.
- **Decision:** the release is an opt-in experiment (`make HOLD_RELEASE=1`); a normal build contains none of its code and no function of it moved against the T2 tree. The cause of the hang is not known.
- **Later the same day:** the hang was not the release's. It is D48, a defect a normal build has too, found and fixed in the next section; with the fix two tours with the release on ran through. The release stays opt-in until it has been soaked.

## Phase 4 · D48 the RDP stopped after a SYNC_FULL inside a frame: found and fixed (2026-12-05, debug builds, Analogue 3D, 3Dos 1.7.0 Unleashed+)

The hang first seen in T2b's tour, chased the same day at the owner's decision. About 30 console runs of test ROMs, most of them temporary variants of the tour ROM that are not in the tree (their logs: `build/hang/` at the time; the records kept: `docs/benchmarks/2026-12-05-p4-d48-*`). A run either ends by itself or stops with libdragon's crash screen ("RDP CRASHED: the code triggered a RDP hardware bug"), which needs the reset button. What the defect is: [LIBDRAGON_FINDINGS.md](LIBDRAGON_FINDINGS.md), finding 13; the rule and the engine's wrappers: [ENGINE.md](ENGINE.md#after-a-sync_full-inside-a-frame-d48).

**What stopped.** Always the same picture in the crash dump: `DP_STATUS` 0x740 (busy, DMA busy, start and end valid), the RDP's read position inside the buffer it was reading, a second buffer registered behind it and never taken, the RSP waiting for that slot, the CPU in `display_get()`. In the dialog's frame the read position was each time within the 13 commands after the name plate's rectangle, whichever way those commands had reached the RDP.

**Narrowing it down.** Two minutes of stress in the Legacy scene per ROM unless noted; "release" is the hold release of T2b (`make HOLD_RELEASE=1`, switched off at run time where the column says off).

| Test | Release | Result |
|---|---|---|
| every UI layer re-rendered every frame | on | clean (7,200 frames) |
| a 150 ms CPU stall every 30 frames (what a screenshot does); the stall with a layer re-render in the next frame | on | clean, both |
| the tour's first nine stops in a loop, 16 passes, with and without the screenshots | on | both stopped at the dialog stop, in pass 8 and pass 10 |
| the dialog opened and closed every 20 frames (360 opens): plain; with fog on; with all the tour stop changes; after the tour's earlier stops; two seconds apart (60 opens); with its layers at the addresses of a tour that had stopped | on | clean, all six: more than 2,000 opens |
| the loop with short stops; a loop of only hero, dialog and scene switch | on | stopped in pass 7; in pass 6 |
| **the dialog every 20 frames, the text box reset at each close** (so every open is like a scene's first: the body layer has no text and is only cleared) | on | stopped after 1 open, and after 4 |
| the same | **off** | stopped after 4 opens |
| the same, built without the RSP span instrument | off | stopped after 20 opens (one run) |
| the same, `rdpq_sync_pipe()` before the layer's `rdpq_detach()` | on | stopped after 2 opens |
| the same, the release block run again after the `rdpq_detach()` | on | stopped after 4 opens |
| the same, the RSP waiting only until the RDP is idle after the `rdpq_detach()` (libdragon's `RDPQ_CMD_WAIT_IDLE`) | on | stopped after 9 opens |
| **the same, the RSP waiting for the CPU's SYNC_FULL acknowledgement after the `rdpq_detach()`** | on | clean, 360 opens |
| the same | off | clean, 360 opens |

So: not the hold release, not the layer render as such, not a stall, fog, a pause or an address. It takes a scene's first dialog, whose first layer is cleared and detached with nothing drawn in between, and it goes away when the RSP waits for the CPU's acknowledgement; waiting for the RDP alone is not enough.

**The fix on the console** (`engine_rdp_settle()` in `engine_detach()` and `engine_clear_z()`; the tour ROM with its new Dialog Soak stop, 60 first-style opens):

| ROM | Result |
|---|---|
| the tour, twice | `DIALOG_SOAK,END,opens=60` and `TOUR,19,end` both times; Menu Sweep 35 items, 157 options; Reset Soak 0 bytes; the `TOUR_HEAP` peak 1,224 KB (budget 1,536 KB) |
| the control, `make TOUR=1 RDP_SETTLE=0` (the same source without the wait) | stopped in the Dialog Soak after 4 opens |
| the tour built with `HOLD_RELEASE=1`, twice | ran through both times, as the first row |

**What the wait costs.** Bench = All of the fixed tree against its twin without the wait (`RDP_SETTLE=0`), one after the other: 0 regressions, 60.0 FPS in all 28 steps of both, CPU time equal to within 0.02 ms (64 pillars 14.67 ms in both), RDP busy equal to 0.01 ms, and the RSP span +0.4 µs on average (−4 to +4 µs by step, the instrument's noise). Files `2026-12-05-p4-d48-fix-all-…` and `…-nosettle-all-…`.

**What it changes elsewhere.** T2b's tour hang was this defect, so the hold release has no known fault of its own. **A soak with the release on followed** (2026-12-05, the fixed tree, `HOLD_RELEASE=1`): six tours (`DIALOG_SOAK,END,opens=60` and `TOUR,19,end` in each), two playlists of Bench = All, Audio and UI, Bench = T3D (48 steps) and the Showcase tour (ten views at 60.0 FPS), ten ROMs and about 35 minutes of running: every one ran to its end, no crash screen. It stays opt-in until the owner decides. The tour ROM is 12 s longer and ends with `TOUR,19,end`.

## Phase 4 · E1 the valley as blocks, drawn uncut (2026-12-05, debug builds, Analogue 3D, 3Dos 1.7.0 Unleashed+)

The second showcase's valley ([SHOWCASE2.md](SHOWCASE2.md)) as one Tiny3D model of blocks: 1,776 triangles, 4,068 vertices, 10 objects in 65 vertex loads, one vertex-coloured 1-cycle material, 75.7 KB as a `.t3dm`. `examples/valley` loads it by hand (as `examples/t3d` does), draws the whole model from each of the tour's ten views (15 s of settling, then per view 60 frames shown and 240 measured) and prints a `VALLEY` row per view: FPS, late frames, CPU average and maximum, the RSP span's average and maximum, RDP busy. Six ROMs in one chain; files `2026-12-05-p4-e1-valley-blocks-{base,rel,dither,aa,unlit,reldither}-debug-a3d.csv`. Heap with the scene loaded: 870 KB.

| View | CPU ms | Span ms | RDP ms | Hold release on: span | Dithering: span | Anti-aliasing: span / RDP | Unlit: span |
|---|---|---|---|---|---|---|---|
| mouth | 0.79 | 5.39 | 4.61 | 5.39 | 5.41 | 7.39 / 7.00 | 5.24 |
| gate | 0.74 | 5.45 | 5.11 | 5.45 | 5.48 | 7.79 / 7.46 | 5.45 |
| lanterns | 0.76 | 4.47 | 4.14 | 4.47 | 4.49 | 6.17 / 5.91 | 4.43 |
| stairs | 0.75 | 6.91 | 5.44 | 6.90 | 6.92 | 9.26 / 8.11 | 6.78 |
| terrace_back | 0.77 | 3.71 | 3.17 | 3.71 | 3.73 | 4.98 / 4.59 | 3.56 |
| pines | 0.75 | 4.37 | 3.66 | 4.36 | 4.40 | 5.71 / 5.24 | 4.29 |
| shrine_ahead | 0.77 | 5.26 | 4.14 | 5.27 | 5.29 | 6.53 / 5.91 | 5.11 |
| relic | 0.75 | 5.71 | 4.44 | 5.70 | 5.73 | 7.11 / 6.43 | 5.55 |
| overlook | 0.76 | 5.95 | 5.59 | 5.96 | 5.98 | 8.60 / 8.27 | 5.95 |
| ridges | 0.75 | 4.82 | 2.85 | 4.83 | 4.85 | 5.83 / 3.92 | 4.68 |

60.0 FPS and 0 late frames in every view of every build; the RDP's time is the same to 0.01 ms in all builds but the anti-aliased one.

- **The worst view takes 6.9 ms beside the CPU, of 13.3.** The CPU's own work is 0.75 ms.
- **The hold release makes no difference** when the frame's drawing is a model's recorded block: the block has RDP commands of its own, so the hold ends when it runs. The time the RSP works before the RDP has anything is the span less the RDP's time: 0.3 to 2.0 ms here.
- **Dithering +0.02 ms; lighting by the sun +0.1 ms against unlit; anti-aliasing +1.0 to +2.7 ms** of RDP time (the overlook +48 %).
- **The RSP's cost of drawing uncut:** the ridges view, where little reaches the RDP, still has a span of 4.8 ms: about 1.2 µs for each of the model's 4,068 vertices, lit, with their triangles' tests. Chunks outside the view have to be skipped on the CPU for the scene to grow (T5a).

**The first art pass, the same day** (`valley_art`: 5,528 triangles, 8,112 vertices in 126 loads, nine materials, eight 16-colour textures up to 64×64, light baked into vertex colours; drawn unlit, dithered, uncut; files `2026-12-05-p4-e1-valley-art-dither{,-aa}-debug-a3d.csv`; heap 995 KB):

| View | CPU ms | Span ms | RDP ms | Anti-aliased: FPS / span / RDP |
|---|---|---|---|---|
| mouth | 0.77 | 12.29 | 8.44 | 60.0 / 15.00 / 12.83 |
| gate | 0.74 | 11.41 | 7.80 | 60.0 / 13.61 / 11.91 |
| lanterns | 0.75 | 9.01 | 5.83 | 60.0 / 10.68 / 8.66 |
| stairs | 0.74 | 11.52 | 7.33 | 60.0 / 14.04 / 11.12 |
| terrace_back | 0.76 | 9.58 | 5.83 | 60.0 / 11.29 / 8.63 |
| pines | 0.74 | 8.35 | 5.29 | 60.0 / 10.56 / 7.76 |
| shrine_ahead | 0.76 | 10.76 | 6.57 | 60.0 / 13.61 / 9.60 |
| relic | 0.74 | 11.25 | 6.64 | 60.0 / 14.16 / 9.62 |
| overlook | 0.75 | 14.50 | 11.24 | 52.4 (35 late) / 19.08 / 17.01 |
| ridges | 0.74 | 8.40 | 3.59 | 60.0 / 9.86 / 5.16 |

60.0 FPS and 0 late frames in all ten views without anti-aliasing; the overlook is over the 13.3 ms rule. The span less the RDP's time, the RSP's own share when everything is drawn, is 3.3 to 4.8 ms in every view.

**Culling by object and two levels of detail, a sketch of T5a in the measuring game** (the art pass exported as 68 objects by kind and region, pines and lanterns with a plainer twin; per frame a sphere test per object against the frustum, the twin by distance, the visible objects drawn material by material from per-object and per-material blocks; three views moved and the shrine's ceiling added, so the uncut column is measured again; files `2026-12-05-p4-e1-valley-art2-{uncut,cull,cull-lod,cull-lod-aa}-debug-a3d.csv`; heap 1,021 KB):

| View | Uncut: CPU / span / RDP | Culled: span / triangles sent | Culled + levels: CPU / span / RDP / triangles | + anti-aliasing: span / RDP |
|---|---|---|---|---|
| mouth | 0.98 / 12.05 / 8.35 | 12.05 / 5,522 | 1.12 / 8.66 / 7.04 / 3,154 | 11.73 / 10.56 |
| gate | 0.94 / 11.11 / 7.63 | 11.07 / 5,492 | 1.08 / 8.59 / 6.76 / 3,700 | 11.19 / 10.24 |
| lanterns | 0.95 / 8.69 / 5.65 | 6.77 / 3,193 | 1.02 / 6.02 / 5.22 / 2,425 | 8.14 / 7.73 |
| stairs | 0.94 / 10.83 / 6.88 | 10.45 / 5,140 | 1.06 / 8.38 / 6.01 / 3,684 | 10.81 / 9.08 |
| terrace_back | 0.96 / 9.47 / 5.75 | 8.09 / 3,666 | 1.04 / 6.75 / 5.12 / 2,754 | 8.40 / 7.57 |
| pines | 0.94 / 8.51 / 5.20 | 6.15 / 2,110 | 0.96 / 5.88 / 4.91 / 1,514 | 8.14 / 7.23 |
| shrine_ahead | 0.97 / 8.64 / 5.58 | 6.70 / 2,094 | 1.00 / 6.46 / 5.56 / 1,806 | 8.87 / 8.32 |
| relic | 0.94 / 10.94 / 8.08 | 9.26 / 1,875 | 0.97 / 9.25 / 8.03 / 1,875 | 13.13 / 11.95 |
| overlook | 0.95 / 14.33 / 11.04 | 14.30 / 5,512 | 1.09 / 11.08 / 9.70 / 3,384 | 15.54 / 14.67 |
| ridges | 0.94 / 8.12 / 4.02 | 4.50 / 926 | 0.95 / 4.51 / 4.02 / 926 | 6.21 / 5.73 |

60.0 FPS and 0 late frames in every view of all four builds. Drawing through 50 per-object blocks instead of one block costs nothing measurable (the uncut column against the one-block run above); the culling and the per-object draws cost the CPU 0.1 to 0.2 ms.

### The valley as a scene of the demo, on the model API (2026-12-05)

`engine-debug-valley-t3d.z64` (`make T3D=1 VALLEY=1`, the tree after T4's review fixes): the demo boots into its Valley scene, which draws the art pass through `model_load()` and `model_draw_part_list()` and measures its eleven views (60 frames settled, 240 measured each; anti-aliasing off, dithering on, baked light, the HUD on). Record: `docs/benchmarks/2026-12-05-p4-e1-valley-demo-scene-a3d.txt`.

| View | FPS | Late | CPU ms | CPU max ms | RSP span ms | RSP span max ms | RDP ms | Parts | Triangles |
|---|---|---|---|---|---|---|---|---|---|
| mouth | 60.0 | 0 | 2.32 | 4.90 | 9.88 | 9.93 | 8.34 | 50 | 3,582 |
| gate | 60.0 | 0 | 2.29 | 5.22 | 9.69 | 9.88 | 8.06 | 49 | 4,128 |
| lanterns | 60.0 | 0 | 1.41 | 4.37 | 6.48 | 6.54 | 6.05 | 28 | 2,761 |
| stairs | 60.0 | 0 | 2.26 | 5.21 | 8.79 | 9.80 | 7.50 | 41 | 4,112 |
| terrace_back | 60.0 | 0 | 1.41 | 4.40 | 7.20 | 7.23 | 6.12 | 29 | 2,994 |
| pines | 60.0 | 0 | 1.37 | 4.34 | 6.40 | 6.61 | 5.50 | 16 | 1,800 |
| shrine_ahead | 60.0 | 0 | 2.17 | 5.13 | 7.46 | 8.01 | 7.23 | 20 | 1,994 |
| relic | 60.0 | 0 | 2.10 | 4.95 | 9.47 | 10.46 | 9.32 | 16 | 2,058 |
| overlook | 60.0 | 0 | 2.29 | 5.24 | 11.97 | 12.21 | 10.87 | 48 | 3,812 |
| ridges | 60.0 | 0 | 1.33 | 4.27 | 6.15 | 6.23 | 6.02 | 10 | 1,114 |
| hillside | 60.0 | 0 | 1.36 | 4.33 | 5.37 | 5.66 | 4.97 | 15 | 1,511 |

- **The API costs nothing over the hand-written loop**: the overlook's 11.97 ms is the measuring game's 12.0 ms, and every view is at 60 FPS with no frame shown late. Both clocks stay under the budget's 13.3 ms.
- **The CPU's 1.3 to 2.3 ms** is the measuring game's 1.1 to 2.7 ms: the HUD's two cached panels in place of two printed lines, the Start menu's driver, the relic.
- **Heap**: the scene holds 271 KB (the model's file 194 KB, its 77 blocks, the module's ring, the relic and its six textures); 1,060 KB are in use while it runs, of the 1,536 KB budget.
- **Measured since**, in T4's sitting (the next section): the scene-switch soak that follows the views in this build, and Bench = All of the Tiny3D build against the plain build.
- The "RSP span max" column is the longest of the last 32 frames of a view, not of its 240 measured frames (the instrument keeps a window of 32).

## Phase 4 · T4: the model API's sitting, and the valley among the demo's scenes (2026-12-05)

Analogue 3D, 3Dos 1.7.0, Unleashed+ overclock; debug builds; five chains run unattended with `tools\a3d_run.ps1` (17 ROMs, each restarted remotely, no reset pressed). The anchor is `main` at `10377e3` (the tree after T2 and the valley's first walk), built the same evening. Records: `docs/benchmarks/2026-12-05-p4-t4-*`.

### The CPU path and the plain build

`make BENCH=1 BENCH_KIND="ALL AUDIO UI"`, three ROMs: the anchor, the plain build of this tree, and this tree with Tiny3D (`T3D=1`). `tools/bench_compare.py`, 52 steps each.

| Compared | Result |
|---|---|
| anchor → plain build | 0 regressions; 47 of 52 steps equal to the hundredth of a millisecond, the other five 0.01 to 0.03 ms apart (64 pillars 14.67 ms in both) |
| plain build → build with Tiny3D | 0 regressions; every step within ±3.0 %: the object, light, shadow, particle, fill and audio steps +0.01 to 0.04 ms, the texture steps up to 0.13 ms faster (8 textures 4.27 → 4.14 ms), the UI steps −0.15 to +0.04 ms |
| audio gaps, frames shown late, torn frames | 0 in all three ROMs |

The plain demo build is what it was before T4: it stays the benchmark reference. The build with Tiny3D is no longer a layout twin of it, because it carries the valley scene among the game's code (about 2,400 unpinned symbols move); what it shows is the documented movement of unpinned per-frame code, not a cost of Tiny3D.

### The model API's checklist (`make GAME=examples/t3d TOUR=1`)

| Check | Result on the console |
|---|---|
| The example | 60.0 FPS and 0 frames late outside the rows that span a picture transfer or the resets (one late frame each), 0 torn; 2.4 to 3.0 ms of CPU a frame; 26,112 B of heap for the module |
| Ten loads and frees of the lantern | `T3D_MODELS,loads=10,ok=10,...,heap_delta=0` |
| The pane | 2 parts (1 translucent), 2 materials, 2 textures, 38 triangles; loaded in 2.7 ms; 4,752 B of heap |
| A missing file | refused once with its log line, `loaded=0,empty=1`; drawn as nothing |
| The scroll | the frame's bricks half a brick further at the clock's 2 s (pictures) |
| The fog bridge | half fog colour on the CPU pillar (0.50) and on the Tiny3D lantern's base (0.48 to 0.55), read off the pictures: as in ares |
| The point-light bridge | the pillar's side, the lantern and the floor lit by one light (picture) |
| The falloff | four quads at 40, 60, 80, 120 units read 224, 144, 88, 40: the same values as in ares |
| Reset Soak, twice | `delta=0` both times |
| The RDP validator, 300 frames | no error as the scene is, with the fog, or with the point light; 34 warnings in the frame the validator joined (the combiner it had not seen set), as at T1 |

![The fog bridge on the console](images/t4-fog-a3d.png)

### The valley as a scene of the demo (`make T3D=1 VALLEY=1`)

The build of the section above, with the level-of-detail pairing corrected (below). 60 frames settled and 240 measured per view; anti-aliasing off, dithering on, baked light, the HUD on.

| View | FPS | Late | CPU ms | RSP span ms | RDP ms | Parts | Triangles |
|---|---|---|---|---|---|---|---|
| mouth | 60.0 | 0 | 2.28 | 9.89 | 8.35 | 50 | 3,582 |
| gate | 60.0 | 0 | 2.22 | 9.68 | 8.06 | 49 | 4,128 |
| lanterns | 60.0 | 0 | 1.36 | 6.50 | 6.06 | 28 | 2,761 |
| stairs | 60.0 | 0 | 2.20 | 8.77 | 7.50 | 41 | 4,112 |
| terrace_back | 60.0 | 0 | 1.36 | 7.22 | 6.12 | 29 | 2,994 |
| pines | 60.0 | 0 | 1.29 | 6.38 | 5.50 | 16 | 1,800 |
| shrine_ahead | 60.0 | 0 | 2.09 | 7.44 | 7.23 | 20 | 1,994 |
| relic | 60.0 | 0 | 2.03 | 9.48 | 9.32 | 16 | 2,058 |
| overlook | 60.0 | 0 | 2.22 | 11.96 | 10.86 | 48 | 3,812 |
| ridges | 60.0 | 0 | 1.27 | 6.17 | 6.02 | 10 | 1,114 |
| hillside | 60.0 | 0 | 1.29 | 5.34 | 4.97 | 14 | 1,461 |

**The scene-switch soak.** After the views the ROM switches Legacy, Valley, Showcase, Valley, Viewer, Valley three times round through the Debug tab's Scene item, 4 s per stop, and logs the heap in use as each stop ends:

| Stop | Round 1 | Round 2 | Round 3 |
|---|---|---|---|
| Legacy | 976,400 | 943,664 | 943,664 |
| Valley (after Legacy) | 1,143,608 | 1,143,640 | 1,143,640 |
| Showcase | 1,147,832 | 1,147,864 | 1,147,864 |
| Valley (after Showcase) | 1,143,608 | 1,143,640 | 1,143,640 |
| Viewer | 998,000 | 998,000 | 998,000 |
| Valley (after Viewer) | 1,143,640 | 1,143,640 | 1,143,640 |

- **No leak:** rounds 2 and 3 are equal to the byte at every stop. Round 1 differs by what comes once (32 bytes in the valley and the Showcase; the Legacy scene's first visit holds 32.7 KB more than its later ones).
- **No hang and no texture freed early** in 18 switches (`tex_early=0` in every `SCENE` row). A switch into the valley takes 107 ms (`init_us`), into the Showcase 165 ms, into the Legacy scene 88 ms.
- The valley holds 270,104 B of heap (271,096 B with the measuring tour's state).

**The level-of-detail pairing.** The documentation audit of this wave found that the scene paired a plainer twin with the first part of its object's name whatever its material; the parts of a two-material object (a pine region's bark and foliage, a lantern row's stone and paper) share the object's name, so one material's two levels measured their distance from different centres, and in a band of distance that material was drawn twice or not at all. Fixed (every part of an object changes level by one point, `Part.level_at`) and run again in this sitting: the hillside view goes from 15 parts and 1,511 triangles to 14 and 1,461, the other ten views are unchanged, and the soak above is that build's.

### The tours

| ROM | Dialog Soak | Reset Soak | Menu Sweep | Peak `TOUR_HEAP` |
|---|---|---|---|---|
| `make TOUR=1` | `opens=60` | `delta=0` | `items=35,options=157` | 1,253,656 B (the Showcase's menu) |
| `make TOUR=1 T3D=1` | `opens=60` | `delta=0` | `items=38,options=163` (the valley's three rows) | 1,253,680 B |

Both end `TOUR,19,end`; the heap budget's figure (1,536 KB) is unchanged.

### Found: a Tiny3D object's cost moves with where the module's code lands

Bench = T3D (`make BENCH=1 BENCH_KIND=T3D T3D=1`) of this tree against the anchor's: every step that draws Tiny3D pillars with a matrix per frame was 15 to 43 % slower (64 pillars 1.99 → 2.46 ms of CPU, 256 pillars 4.79 → 6.83 ms: 4 to 8 µs per pillar), while the step with static matrices, the fill steps and the CPU path's pillars were unchanged. What the pillar steps add per pillar is one `model_frame_matrix()`.

It is placement, not the code the stage changed. The VR4300's I-cache is 16 KB and direct-mapped; a pillar's loop runs the module's ring code (`model_frame_matrix()` and what it calls, 0.5 KB), Tiny3D's matrix builder and libdragon's `rspq_block_run()` in turn. In the anchor's link the three lay on different cache lines. In this tree's link the module had grown and shifted: 380 bytes of its ring code shared lines with `rspq_block_run()`, and another 176 bytes with Tiny3D's `t3d_mat4_from_srt_euler()`, so each pillar loaded those lines again.

| Build of Bench = T3D | Overlaps in a pillar's loop | 64 pillars, CPU ms | 256 pillars |
|---|---|---|---|
| the anchor (T2's module) | none | 1.99 | 4.79 |
| this tree, module `-Os` | ring code / `rspq_block_run()`; ring code / matrix builder | 2.46 | 6.83 |
| this tree, module `-O2` (control) | ring code / `rspq_block_run()` | 2.27 | 6.11 |
| `-Os`, Tiny3D and the module moved 2 KB (probe) | ring code / matrix builder | 2.29 | 6.03 |
| `-O2`, moved 2 KB (probe) | none | 2.01 | 4.84 |
| this tree, the loop's matrices taken in one call | (the ring code runs once per pass) | 1.97 | 4.63 |

- **Each overlap costs 3 to 4.5 µs per pillar; with none left the anchor's figure is back.** The module's `-Os` (T4 builds `src/model/` for size) costs nothing that shows: the `-O2` control carries the same overlap and the same cost.
- **`LAYOUT_PAD=448` twins did not show it** (2.52 and 2.35 ms): the pad moves libdragon's code and the tail together. The probe was a pad inside the tail (`. += 0x800` before Tiny3D's text in `tail.ld`, not committed).
- **What a game does today:** a loop takes its matrices in one call, `model_frame_matrices(n)`. The benchmark's loop does so now (the last row: 0 regressions against the anchor in 48 steps, −6.4 to +1.6 %), as `model_draw_objects()` always did. `model_frame_matrix()` per object stays correct and costs between nothing and 8 µs more per call, depending on the link.
- **What the engine owes:** the Tiny3D path's per-object code (the module's ring and draw functions, Tiny3D's matrix functions, `rspq_block_run()`) is not pinned, unlike the CPU path's. T5a, which brings the engine's own loops for many models, decides the pinning; the plan's threshold for it (a mixed scene losing more than 3 % and 0.15 ms) is met by this finding.
- The valley draws with one matrix and is not affected (its views above are from the build with both overlaps).

## Phase 4 · T5a: the model block, the Tiny3D path's per-object code pinned (2026-12-05)

Analogue 3D, 3Dos 1.7.0, Unleashed+ overclock; debug builds; one unattended chain of twelve ROMs. The anchor is `main` at `cf6a9e2` (the tree after T4's sitting), built the same evening. Records: `docs/benchmarks/2026-12-05-p4-t5apin-*`.

**What changed.** T4's sitting found that a Tiny3D object cost 3 to 8 µs more in a link that put the module's ring code on the I-cache lines of libdragon's block call or of Tiny3D's matrix builder (the section above). Now everything a loop over Tiny3D objects runs per object is linked as one run of cache colours, the *model block* ([HARDWARE.md](HARDWARE.md#cpu-caches-and-code-placement)): libdragon's `rspq_block_run()` and mode push and pop, fmath's and libm's sine and cosine in every build, Tiny3D's matrix and state calls and the code marked `MODEL_HOT` behind them. `tools/hot_text.py` fails a build in which two of them share a line.

### The per-object cost no longer moves

Bench = T3D (`make BENCH=1 BENCH_KIND=T3D T3D=1`), CPU ms of the sun-lit pillar steps:

| Build | 32 pillars | 64 | 128 | 256 |
|---|---|---|---|---|
| the anchor: one call for the loop's matrices, unpinned (a link without an overlap) | 1.70 | 2.10 | 2.97 | 4.63 |
| the model block, one call | 1.73 | 2.13 | 3.04 | 4.75 |
| the model block, one `model_frame_matrix()` per pillar (`BENCH_T3D_PERCALL=1`) | 1.76 | 2.19 | 3.16 | 4.98 |
| ... and the unpinned code moved by 2 KB (`LAYOUT_PAD_TEXT=2048`) | 1.72 | 2.14 | 3.09 | 4.88 |
| before the block, one call per pillar, in T4's link (the sitting above) | 1.96 | 2.61 | 4.07 | 6.83 |

- **One call per object now costs 0.9 µs more than one call for the loop** (64 pillars 2.19 against 2.13 ms; 256 pillars 4.98 against 4.75): the ring code's own instructions. Before the block the same form cost about 8 µs more per pillar in the link T4's sitting met.
- **Moving the unpinned code does not bring the cost back**: with 2 KB of padding every pillar step is within 0.04 to 0.10 ms of the unpadded build, on the faster side.
- **Against the anchor the pinned one-call form is 0.5 µs per pillar slower** (256 pillars +0.12 ms, +2.6 %; 64 pillars +0.03 ms). The anchor's link happened to have no overlap, so this is not the block removing a collision; the difference is of the size the padding moves (the row above) and under the 5 % gate.
- Static matrices (step 3064: 1.45 → 1.46 ms), the fill steps (within 0.02 ms) and the CPU path's 64 pillars in this ROM (14.75 → 14.74 ms) are unchanged.

### The CPU path

| Compared | Result |
|---|---|
| anchor → pinned, `BENCH_KIND="ALL AUDIO UI"`, 52 steps | 0 regressions. The UI steps are 1.0 to 1.9 % faster, the pillar steps +0.1 % (64 pillars 14.67 → 14.68 ms), 8 textures +1.2 % (4.27 → 4.32 ms), everything else within 0.02 ms |
| pinned plain build → pinned build with Tiny3D | 0 regressions; every step within ±1.5 % (it was ±3 % in T4's sitting) |
| the Showcase tour (`make SHOWCASE=1`), ten views | every view 60.0 FPS in both; CPU +0.01 to +0.08 ms per view (8.09 → 8.14 ms at the least, 11.13 → 11.18 ms at the most), under 1 % |
| audio gaps, frames shown late, torn frames | 0 in the three benchmark ROMs |
| the golden RDP capture (`BENCH_KIND=MESH BENCH_RDPLOG=1`, in ares) | 24 of 24 steps identical: the triangles the CPU path sends are what they were |

The plain build changed too: the block's fixed part (3,776 bytes, libdragon's and libm's functions gathered after the warm block) is in every build, so all unpinned code moved by its size. The figures above are that move's whole effect.

### The scenes

- **The valley** (`make T3D=1 VALLEY=1`): eleven views at 60.0 FPS, 0 late; CPU 1.27 to 2.30 ms, RSP span 5.33 to 11.97 ms, RDP 4.97 to 10.87 ms, the parts and triangles of T4's record; 18 scene switches, the heap repeating from round 2 (1,143,624 bytes in the valley).
- **The Tiny3D example's tour**: `heap_delta=0`, both Reset Soaks `delta=0`, no validator error, 60.0 FPS and 2.43 ms of CPU at its end.
- **The demo's tour** (`make TOUR=1`): the Dialog Soak `opens=60`, Reset Soak `delta=0`, the Menu Sweep `items=35,options=157`, `TOUR,19,end`.

### Found: many passes a frame still move with the link

Bench = T3D's mixed steps draw 32 Tiny3D pillars and 32 CPU-path boxes in 1, 4 and 16 passes:

| Build | 1 pass (11032) | 4 passes (12032) | 16 passes (13032) |
|---|---|---|---|
| the anchor | 8.00 | 9.59 | 12.88 |
| the model block | 8.29 | 10.17 | 13.79 |
| the model block, unpinned code moved by 2 KB | 7.86 | 9.67 | 13.24 |
| T4's sitting, three unpinned builds | 8.00 to 8.28 | 9.77 to 10.03 | 13.31 to 13.39 |

- Two of these steps are over the gate against the anchor (+6.0 and +7.1 %) and back within it with 2 KB of padding: they move by ±5 % with where the linker puts unpinned code, as they did between the unpinned builds of T4's sitting. What they pay per pass is not per-object code: beginning and ending a pass (its mode, lights and viewport, cold code of the module and of Tiny3D), and the CPU path's mesh code fetched again after each pass (`mesh_tris` 3.36 → 3.86 ms from 1 to 16 passes in the anchor: the CPU path's hot code fills the I-cache, so a Tiny3D pass always evicts part of it, wherever it is linked).
- The block is on the mesh code's colours by design (they are the colours a Tiny3D pass does not run). In a frame of many passes that costs up to about 25 µs more per pass than the luckiest unpinned link (16 passes: 13.24 to 13.79 ms against 12.88 to 13.39).
- **What a game does:** one Tiny3D pass a frame, as [RENDER_PATHS.md](RENDER_PATHS.md#5-mixing-the-paths-in-one-scene) says; every further pass costs 0.35 to 0.56 ms (T2) and that figure moves by a tenth with the link. The per-pass code is not pinned; it would be the next candidate if a game needed many passes.
- Step 64 of this kind (the CPU path's 64 pillars under the 4 kHz sampler) sits on the frame's edge at 16.2 to 17.3 ms and reads 60.0 or 52.9 FPS from one build to the next, in both sittings: not a measure of anything.

### What it costs

| | Before | With the block |
|---|---|---|
| Static RAM, the plain demo | 868.0 KB | 868.0 KB |
| Static RAM, the demo with Tiny3D | 964.0 KB | 972.0 KB (the tail's padding to the block's colour: up to 16 KB, 8 KB here) |
| The block in Bench = T3D | none | 7.5 KB: 3.7 fixed + 3.8 marked, 3.0 KB of the cache left behind it before the pinned mode code it calls |
| The block in the demo with Tiny3D | none | 6.3 KB: 3.7 fixed + 2.6 marked |

## Phase 4 · T5a and L1: scenery, instance tables, light probes; the block with room (2026-12-06)

Analogue 3D, 3Dos 1.7.0, Unleashed+ overclock; debug builds; one unattended chain of thirteen ROMs. The anchor is `main` at `82ff429` (the model block as first measured, the section above), built the same night. The tree under test is `wave/10` at `2d749b4`: T5a (scenery and instance tables), L1 (baked light and light probes), and the block's changes since its first sitting (Tiny3D's Euler builder and the fmath sines out of it, Tiny3D's light setters in it, the choosing loops on the fixed part's colours). Records: `docs/benchmarks/2026-12-06-p4-t5a-l1-*`.

### The CPU path

| Compared | Result |
|---|---|
| anchor → this tree, `BENCH_KIND="ALL AUDIO UI"`, 52 steps | 0 regressions. The UI steps are 1.1 to 3.2 % slower (7.32 → 7.53 ms at the most), the fill and particle steps +0.02 to 0.03 ms, the pillar, light, shadow, texture and audio steps within 0.9 % |
| this tree's plain build → its build with Tiny3D | 0 regressions; the UI steps 1.8 to 2.6 % faster, every other step within 1.5 % |
| the Showcase tour, ten views | 60.0 FPS in every view of both; CPU within 0.05 ms (8.12 to 11.13 ms) |
| audio gaps, frames shown late | 0 in the three benchmark ROMs |

The UI steps are the text-heavy ones: in the first sitting of the block they were 1 to 2 % faster than their anchor, here 1 to 3 % slower, and 2 % faster again with Tiny3D linked. That is the engine's unpinned text code moving with the link by ±3 % of these steps (0.1 to 0.2 ms), the band HARDWARE.md names for cold per-frame code. The fixed part shrank by 576 bytes in this tree, so every unpinned function moved again.

### Bench = T3D with the module's matrix builders

The pillar steps build their matrices with `model_matrix_srt()` / `model_matrix_st()` in this tree (Tiny3D's `t3d_mat4fp_from_srt_euler()` in the anchor), so the two columns are not one series: the difference is the builder.

| Sun-lit turning pillars, CPU ms | 32 | 64 | 128 | 256 |
|---|---|---|---|---|
| the anchor (Tiny3D's builder, one call for the loop's matrices) | 1.73 | 2.13 | 3.04 | 4.75 |
| this tree (the module's builder) | 1.63 | 1.93 | 2.63 | 3.93 |
| this tree, one `model_frame_matrix()` per pillar (`BENCH_T3D_PERCALL=1`) | 1.66 | 1.98 | 2.74 | 4.15 |

- **The module's builder is 3 µs per object cheaper than Tiny3D's** (256 pillars −0.82 ms): it converts the engine's matrix in place, without a copy.
- **A matrix taken per object still costs under 1 µs more than one call for the loop** (256 pillars +0.22 ms), as in the first sitting.
- The unlit step (17064) goes 1.97 → 1.79 ms; pillars that do not turn (2064: 1.63 → 1.65 ms), static matrices (1.46 ms) and the CPU path's 64 pillars in this ROM (14.74 ms) are unchanged. The mixed steps stay where the first sitting put them (8.11, 10.04 and 13.81 ms for 1, 4 and 16 passes).

### Instance tables (`make BENCH=1 BENCH_KIND=T3D T3D=1 BENCH_T3D_GROUPS=128`)

Lanterns of 72 triangles in a grid; the camera sees 64 of 64 and 207 of 256 (49 culled).

| Step | In view | Batches | FPS | CPU ms | RDP ms |
|---|---|---|---|---|---|
| 64 static | 64 | 1 | 60.0 | 1.99 | 5.53 |
| 256 static | 207 | 1 | 30.7 | 3.73 | 14.14 |
| 64 turning | 64 | 1 | 60.0 | 3.06 | 5.65 |
| 256 turning | 207 | 1 | 30.7 | 8.27 | 14.67 |
| 64 with two levels | 64 (45 + 19) | 2 | 60.0 | 1.98 | 5.52 |
| 256 with two levels | 207 (92 + 115) | 2 | 30.5 | 3.75 | 14.27 |
| 64 of four kinds, grouped | 64 | 4 | 60.0 | 2.00 | 5.60 |
| 256 of four kinds, grouped | 207 | 4 | 30.3 | 3.76 | 14.18 |
| 64 of four kinds, table order | 64 | 64 | 52.9 | 3.28 | 6.43 |
| 256 of four kinds, table order | 207 | 207 | 17.0 | 7.12 | 16.77 |

- **A static instance in view costs about 12 µs of CPU** ((3.73 − 1.99) ms for 143 more in view, with the culled ones' tests): its sphere test, its level, and per part one matrix command and one block call.
- **One that turns costs 17 to 22 µs more** (64: +1.07 ms; 207: +4.54 ms): the matrix built from its scale, angles and position, and its ring slot.
- **Levels and kinds are free when grouped**: two levels or four kinds cost what one does (±0.03 ms).
- **Table order is the expensive way**: one draw per instance runs every material's block again, so 64 instances cost 1.28 ms of CPU and 0.83 ms of RDP time more than grouped, and miss 60 FPS; 207 run at 17 FPS against 30.
- **256 lanterns are 14,900 triangles**: at 30 FPS, held by the RSP and the RDP (14.1 ms busy), not by the table's 3.7 ms of CPU. That is a scene for the 30 FPS lock (26.7 ms by the 80 % rule); 64 of them (4,600 triangles) fit 60 FPS with 5.5 ms of RDP time.

### The valley through the scenery, and the examples

- **The valley** (`make T3D=1 VALLEY=1`): `SCENERY,parts=68,opaque=68,translucent=0,objects=9,ruled=9,unpaired=0,skipped=0,suspect=0,bytes=3008`; its eleven views hand Tiny3D the parts and triangles of T4's record, at 60.0 FPS with 0 late; CPU 1.28 to 2.30 ms (1.27 to 2.30 ms with the scene's own loop in the anchor's sitting), RSP span 5.33 to 11.98 ms, RDP 4.97 to 10.87 ms. Eighteen scene switches, the heap repeating from round 2 (1,146,672 bytes in the valley: 3,048 more than before, the scenery's table).
- **The Tiny3D example's tour**: ten loads and frees `heap_delta=0`; the chain check `T3D_CHAIN,file=1,missing=0,hand=2,ratio_ok=1`; a full table of 48 instances refuses the 49th with its log line; grouped 3 batches against 33 in table order; the forced shortfall (`T3D_SHORT`: 144 moving instances, 122 slots left: 22 dropped, the groups kept, `ok=1`); `T3D_TABLE_FREE heap_delta=0`; both Reset Soaks `delta=0`; the validator 0 errors; 60.0 FPS and 2.75 ms of CPU at its end.
- **The demo's tour**: the Dialog Soak `opens=60`, Reset Soak `delta=0`, the Menu Sweep `items=35,options=157`, the heap's peak 1,253,680 bytes.

### Light probes (`make GAME=examples/lighting TOUR=1`)

![The lighting example on the console: the figure and the orb warm in the lamp's pool](images/l1-court-lamp-probes-a3d.png)

| Figures | Mode | FPS | CPU ms | RSP span ms | Sample per figure µs | Draw per figure µs |
|---|---|---|---|---|---|---|
| 1 | the pass's light | 60.0 | 2.06 | 7.28 | 8.0 | 23.1 |
| 1 | probes | 60.0 | 2.19 | 7.29 | 77.7 | 42.2 |
| 8 | the pass's light | 60.0 | 2.18 | 9.78 | 6.0 | 11.4 |
| 8 | one plain light set per figure | 60.0 | 2.25 | 9.82 | 6.1 | 19.5 |
| 8 | probes | 60.0 | 2.68 | 9.82 | 51.6 | 19.5 |
| 32 | the pass's light | 54.0 | 2.86 | 18.36 | 7.0 | 11.3 |
| 32 | one plain light set per figure | 53.2 | 3.06 | 18.57 | 6.9 | 18.3 |
| 32 | probes | 53.2 | 4.65 | 18.55 | 50.5 | 18.5 |

- **A probe sample costs 44 µs per mover** (50 to 52 µs against the same loop's 6 to 7 µs without sampling), with its smoothing; ares had said 85.
- **A light per object costs 7 to 8 µs** (`model_light_set()` and the reset: 18.3 to 19.5 against 11.3 to 11.4 µs per figure drawn).
- **Against the frame**: 8 probe-lit movers 0.50 ms of CPU (4 % of the 60 FPS budget), 32 movers 1.79 ms (13 %; 7 % of the 30 FPS budget). The 32 figures themselves are 6,784 triangles and hold the frame at 54 FPS by their RSP span, with or without probes.
- The samples the HUD shows are those of the ares run (at the lamp `amb 82 67 71 key 216 141 101`, in the corner `amb 36 39 56 key 30 36 56`); the pictures show the figure warm at the lamp and dim and blue in the corner, and one flat dusk light with probes off.
- 13 loads and frees `heap_delta=0`; a missing set falls back; Reset Soak `delta=8` then `delta=0` (the first soak's allocator settling, as in ares); the validator 0 errors; the probe view 113.9 bytes of frame queue per probe.

### What the tree costs

| Build | Static RAM | The model block |
|---|---|---|
| The plain demo | 868.0 KB | 3.1 KB fixed, nothing marked |
| The demo with the whole module linked (the keep twin) | 980.0 KB | 9.1 KB: 3.1 fixed + 6.0 marked, 1,308 bytes of room; choosing loops 1.2 KB on the fixed part's colours |
| `examples/t3d` | 644.0 KB | 8.5 KB, 1,912 bytes of room |
| `examples/lighting` | 636.0 KB | 7.2 KB, 3,304 bytes of room |

## Phase 4 · X1, M1 and H1: texture formats and palettes, materials on Tiny3D, terrain (2026-12-06)

Analogue 3D, 3Dos 1.7.0, Unleashed+ overclock; debug builds. The anchor is `main` at `e37c0d6` (T5a and L1, the section above), built for each sitting. The tree under test is `wave/10`: X1 (texture formats, palette operations, flipbook materials), M1 (every material class on Tiny3D) and H1 (height fields and the walker). Three unattended chains in one day: the first found two regressions, both fixed by their stages' developers; H1 ran its own; the last (`f62ec49`, 22 ROMs with seven anchors, then seven more for one question) is the record: `docs/benchmarks/2026-12-06-p4-x1-m1-h1-*`.

### What the tree changed in what was there before

| Compared in the last sitting | Result |
|---|---|
| anchor → this tree, `BENCH_KIND="ALL AUDIO UI"`, 52 steps | 0 regressions: −3.1 to +0.1 % (the text-heavy UI steps 1.4 to 3.1 % faster, the band of unpinned text code); 64 pillars 14.69 ms in both; 0 frames late, 0 torn, 0 audio gaps |
| anchor → this tree's build with Tiny3D, the same 52 steps | 0 regressions: −0.5 to +1.2 % |
| anchor → this tree, `BENCH_KIND="TMEM ALPHA SPRITES MATERIAL"`, 73 steps | 0 regressions: −4.3 to +0.6 % |
| the Showcase tour, ten views | 60.0 FPS in every view of both; CPU within 0.04 ms (8.11 to 11.13 ms) |
| Bench = T3D, 48 steps | 0 regressions: −3.2 to +2.2 % (step 18064, 64 pillars: 1.92 → 1.91 ms) |
| Bench = T3D's instance group, 10 steps | the eight grouped steps within 2.1 %; the two in table order 3.29 → 3.42 ms (64 instances, +4.0 %) and 7.12 → 7.59 ms (256, +6.6 %, over the gate): see "Found in the last sitting" below |
| the valley, eleven views (`make T3D=1 VALLEY=1`) | the same parts and triangles; 60.0 FPS, 0 late; CPU within 0.01 ms (1.28 to 2.31 ms); RSP span within 0.01 ms in ten views (the overlook 11.98 ms in both), the relic view 9.47 → 9.40; RDP time equal |
| the lighting example's tour | RSP span equal (8 figures 9.78 ms, 32 figures 18.36 ms); a probe sample 47.5 against 51.5 µs per figure |

The golden RDP capture of Bench = Mesh, taken in ares from this tree after the sitting: 24 of 24 steps identical (as at X1's hand-off).

### Found in the first sitting, and fixed

**A static billboard cost 8 µs more** (32 billboards of a sheet that fits TMEM: 70.4 → 78.8 µs each; 64: 67.0 → 75.2). X1 changes no pinned code, and its new cold code moved two small cold functions that a billboard asks per draw, `texture_slot_loaded()` and `texture_slot_size()`, from I-cache lines the draw never runs onto lines of `fill_records()` and `mesh_draw()`, which the same draw runs next. `LAYOUT_PAD` builds of 448, 1,024 and 2,304 bytes all measured the same 8 µs: the mesh phase spans 5 KB of colours, and a pad smaller than the phase a cold function lies on moves it along the phase, not off it. The fix makes the two queries inline reads of the slot table (`src/render/texture_slot.h`). After it: 70.7 and 66.8 µs against the anchor's 69.9 and 66.4.

**A material change on the Tiny3D path cost 25 to 30 µs more of RSP time.** M1's review round had wrapped Tiny3D's material in rdpq's mode freeze on both sides, so a material block changed between the two RSP overlays six times instead of twice, and each change loads the other overlay's code (TINY3D_FINDINGS). It showed where materials change most: 64 instances drawn in table order 52.9 → 43.5 FPS, the valley's RSP span +0.18 to +0.28 ms a view. The fix records a plain material's block word for word as before M1 and puts one freeze ahead of Tiny3D's material only where a material needs it; debug builds log each block (`MODEL_BLOCK,<file>,<material>,words=,frozen=`). After it the span is the anchor's in every row above (64 in table order 18.85 ms in both).

Both were found by pairing each ROM with an anchor of the same sitting, and neither showed in ares.

### Found in the last sitting: draws in table order move with the heap

One step stayed over the gate: 256 instances of four kinds, one draw per instance (207 in view), 7.12 → 7.59 ms of CPU (+6.6 %), with the RSP span equal (58.95 and 58.96 ms). The code it runs is the model block, at the same colours in both builds. The same two ROMs built with the heap moved (`HEAP_PAD`, identical code):

| 207 draws in table order, CPU ms | heap as built | +1,040 | +2,064 | +4,112 |
|---|---|---|---|---|
| the anchor | 7.12 | 6.92 | – | 7.37 |
| this tree | 7.59 | 7.22 | 7.37 | 7.35 |
| 64 draws: the anchor / this tree | 3.28 / 3.42 | 3.20 / 3.28 | – / 3.33 | 3.36 / 3.32 |

Each tree moves by 0.4 ms (±3 %, about 1 µs per draw) with where the heap lies, and the two ranges overlap. A draw in table order reads its model's records (parts, materials, blocks), four models in turn, from wherever the allocator put them; which of those lines share a D-cache colour with the stack or with each other is the heap's layout, which a game's load order decides. It is not a cost of M1. The grouped draws, which read each model's records once a frame, do not move (2.00 ms for 64 of four kinds in every one of these builds). Table order remains the expensive way; its figure is now given as a range.

### X1: texel formats, palettes, flipbooks (`make BENCH=1 BENCH_KIND=FORMATS`)

Every one of the 29 steps at 60.0 FPS, 0 late. Uploads, hits and palette counts as in ares.

| 16 boxes of one 32×32 texture | TMEM bytes | Fit at once | Upload bytes / frame | CPU ms |
|---|---|---|---|---|
| RGBA16 | 2,048 | 2 | 2,048 | 3.43 |
| CI4 (with its palette) | 640 | 4 | 544 | 3.40 |
| CI8 (with its palette) | 3,072 | 1 | 1,536 | 3.43 |
| I4 / IA4 | 512 | 8 | 512 | 3.37 / 3.38 |
| I8 / IA8 | 1,024 | 4 | 1,024 | 3.38 |
| IA16 | 2,048 | 2 | 2,048 | 3.39 |
| RGBA32 32×32 / 16×16 | 4,096 / 1,024 | 1 / 4 | 4,096 / 1,024 | 3.45 / 3.47 |

- **A format costs its upload, once a frame**: one upload and fifteen hits in every row, RGBA32 included (before X1 it loaded at every draw). Per draw RGBA32 is 5 µs dearer (two tiles).
- Four formats in one frame, grouped (I4, IA8, CI4, RGBA32 16×16): 4 uploads, 12 hits, 3.76 ms: all four resident together.
- Billboards of IA4 or I4: 73 µs each; 64 textured particles of I8 or I4: 23 µs each; a flipbook material: +18 µs per draw (a scroll's cost).

| Palette work, 16 CI4 boxes over k textures | k = 1 | 4 | 16 |
|---|---|---|---|
| cycle, an entry a frame: palette µs a frame | 39 | 75 | 226 |
| swap of two colours every frame | 34 | 55 | 149 |
| tint every frame | | | 322 |
| CI8 cycle of 256 entries | 82 | 263 | |
| attached and still / no palette work | | | 32 / 9 |

- **A written CI4 palette is 9 to 20 µs** (swap, cycle, tint), a 256-entry CI8 one 64 to 73 µs, an animated slot that did not change 1.4 µs. Sixteen palettes changed every frame: 0.14 to 0.31 ms, 1.1 to 2.4 % of a 60 FPS frame's 13.3 ms.
- With the frame queue off (`BENCH_FORMATS_GROUPS=8`): `written=1588,rewrites=0,early=0`; no `TEXPAL` line in either run.

### M1: a screen of each material class (`make GAME=examples/materials TOUR=1`)

![The material gallery on the console: fifteen objects, one per class](images/m1-gallery-a3d.png)

Four full-screen layers of a class, 240 frames; the RDP column is per screen. The tour ran to `MATERIALS,END,shots=41,measured=24`; the RDP validator over the gallery and every layer, fogged and unfogged: 0 errors; the mipmap and 2-cycle pairs that asserted on the RSP before M1's fix (`MATERIALS_PAIRS`): drawn; Reset Soak `delta=0`. One picture of 41 (`fog_pairs`) was lost on the way to the PC while the validator filled the log.

| Class | RDP ms per screen | RSP span ms (four layers) |
|---|---|---|
| cut-out | 1.47 | 3.56 |
| opaque, vertex colour, decal, environment map, cel, scroll, tint | 1.85–1.87 | 4.29–4.37 |
| translucent, additive | 2.44 / 2.45 | 5.48 / 5.50 |
| detail, blend by vertex alpha, blend by vertex colour, mip levels | 2.60–2.61 | 5.79–5.87 |
| fogged: opaque / 2-cycle classes | 1.86 / 2.60–2.61 | 4.35 / 5.80–5.87 |
| fogged: translucent | 3.19 | 6.97 |
| an outline around a screen-sized sphere of 360 triangles | +2.69 | +3.2 per sphere (four: 48.6 FPS) |

- CPU: 0.61 to 0.66 ms for the four draws of any class (the empty frame 0.41).
- Screens that fill a frame's 80 % alone, at 60 / 30 FPS (13.3 / 26.7 ms): cut-out 9.0 / 18.1, 1-cycle 7.1 / 14.3, blended 5.4 / 10.9, 2-cycle 5.1 / 10.2, fogged translucent 4.1 / 8.3. MATERIALS.md, "Choosing", works an example on the valley.

### H1: terrain (`make BENCH=1 BENCH_KIND=TERRAIN`, `make GAME=examples/terrain TOUR=1`)

![The terrain example on the console: the field's grid around the walker](images/terrain-example-grid-a3d.png)

The valley's field: 97 × 105 heights, 81 posts and 4 boxes, 22,128 bytes, loaded in 9.7 ms. Two builds (H1's own sitting / the last):

| Operation | µs each |
|---|---|
| height | 2.88 / 2.88 |
| sample (height, normal, slope) | 4.05 / 4.05 |
| ray straight down, with the 85 solids | 29.0 / 27.3 |
| the same through `collision_raycast()` | 34.0 / 36.9 |
| slanted ray of 256 / 1,024 / 4,096 units | 41.2 / 64.8 / 93.6 and 40.7 / 64.5 / 94.0 |
| sphere against the ground | 19.3 / 19.3 |
| a walker's step among the 85 solids | 80.9 / 77.5 |

- One walker and a dozen bodies' ground rays: under 0.5 ms a frame. A hundred long rays: 9.4 ms, a third of a 30 FPS frame's budget.
- The example's tour: `TERRAIN,END,checks=14,failed=0` (the walk's legs, the ball at rest, the camera kept out of the hills), Reset Soak `delta=0`, the validator 0 errors.
- **The valley walks on the field**: `VALLEY_WALK,END,4195,46.367,12.889,16.033`, the figures of ares to the last digit; `VALLEY_SWITCH,END,18` with the heap repeating (1,168,864 bytes in the valley: 22,192 more than the anchor, the field now on the heap while the scene runs instead of in static data).

### The tours

- **The Tiny3D example**: `T3D_EXAMPLE,END`; both Reset Soaks `delta=0`; the forced shortfall `T3D_SHORT ... dropped=22 ... ok=1`; 60.0 FPS and 2.80 ms of CPU at its end.
- **The lighting example**: `LIGHTING,END`; 13 loads and frees `heap_delta=0`; Reset Soak `delta=0`, then `delta=8` once (the allocator settling, as before).
- **The demo's tour**: the Dialog Soak `opens=60`, Reset Soak `delta=0`, the Menu Sweep `items=35,options=157`, the heap's peak 1,253,688 bytes (1,224 of the budget's 1,536 KB).

### What the tree costs

| Build | Static RAM |
|---|---|
| The plain demo | 868.0 KB |
| The demo with the whole module linked (the keep twin) | 980.0 of 1,024 KB; the model block 9.0 KB with 1,456 bytes of room |
| `examples/minimal` | 596.0 KB |
| `examples/t3d` | 652.0 KB |
| `examples/lighting` / `examples/materials` / `examples/terrain` | 636.0 / 596.0 / 636.0 KB |

## Phase 4 · V1: the valley is the demo's default (2026-12-06, debug builds, Analogue 3D, 3Dos 1.7.0 Unleashed+)

The owner's decision of 2026-12-06: the demo's default build has Tiny3D on and boots into the shrine valley; `make T3D=0` is the CPU-path-only demo (suffix `-plain`), which boots into the Showcase ([RENDER_PATHS.md](RENDER_PATHS.md), section 4). One unattended chain of eight ROMs, no reset pressed. The anchors are yesterday's ROMs of `main` (`bc82d8c`), run again in this sitting.

**The `T3D=0` build is the old default.** Its stripped ELFs and filesystem are byte for byte the base's in debug and release (the review compared them section by section), and on the console its Bench = All, Audio and UI (52 steps) repeat the anchor's: −0.2 to +0.2 %, 64 pillars 14.69 ms in both. Records and anchors from before this date are therefore compared with a `T3D=0` build.

**What the default build costs the CPU path.** The default build links the valley and the model module: its pinned code and data are where the `T3D=0` build has them (the hot map is identical), but most cold code and data lie elsewhere (3,028 of 3,365 symbols). Against the `T3D=0` build of the same tree, same sitting:

| Kind | Steps | CPU, default against `T3D=0` | The largest |
|---|---|---|---|
| All | 28 | 0.0 to +3.1 %, 0 regressions | textures 8: 4.21 → 4.34 ms; the fill-rate steps 1.01 → 1.04 ms (the benchmark HUD's text, in every step); 64 pillars 14.69 ms in both |
| Audio | 4 | +0.2 to +0.5 % | 6.71 → 6.74 ms |
| UI | 20 | +1.1 to +3.9 % | the Start menu's steps 7.02 → 7.28 ms (+0.26 ms) |
| The Showcase's tour (`make SHOWCASE=1`) | 10 views | +0.04 to +0.10 ms | 8.09–11.13 → 8.17–11.22 ms, every view 60 FPS |

RDP time and FPS are equal in every step. The differences are cold per-frame code at other addresses: text and menu drawing, which no profiler slot of the mesh path shows and which the pinned blocks do not hold (the cold per-frame code, which the pinned layout leaves to the linker). They stay under the gate (5 % and 0.15 ms together) in every step but the menu steps, which pass on the 5 %. Pinning the text path is a layout-stage item (ROADMAP_v2 §8.3, "Waves").

**The valley** (`make VALLEY=1`) against yesterday's `T3D=1 VALLEY=1` ROM of the same code: the eleven views equal within 0.01 ms of CPU and of RSP span (the overlook 11.98 ms in both), the same parts and triangles, 60 FPS with no frame late; `VALLEY_WALK,END,4195,46.367,12.889,16.033` in both; `VALLEY_SWITCH,END,18` with the heap at each stop repeating from round to round (the valley 1,168,864 bytes, within 32 bytes of the anchor's).

**The tour** (`make TOUR=1`, now with Tiny3D): `DIALOG_SOAK,END,opens=60`, the Showcase's Reset Soak `delta=0`, `SWEEP,END,items=38,options=163` (the valley's three Environ rows are in the sweep), the new stop `valley` with its picture, its Reset Soak `SOAK,resets=10,heap_before=1181560,heap_after=1181560,delta=0`, `TOUR,21,end`. The heap budget's figure, the peak of the `TOUR_HEAP` rows, is unchanged: 1,253,728 bytes (the Showcase's menu) of 1,536 KB; the valley's stop holds 1,181,560. At boot the default ROM holds 1,085,336 bytes after the valley's init, 296 KB of it the scene's.

**What the default costs in memory:** ROM 944 KB (688 KB with `T3D=0`), static RAM 972 of 1,024 KB (868 KB with `T3D=0`).

Records: `docs/benchmarks/2026-12-06-p4-v1-{plain,default}-{all,audio,ui}-bootbench-debug-a3d.csv`, `...-v1-valley-debug-a3d.txt`, `...-v1-showcase-{plain,default}-debug-a3d.txt`, `...-v1-tour-debug-a3d.txt`.

## Phase 4 · T5b: shadows and colliders of models (2026-12-06, debug builds, Analogue 3D, 3Dos 1.7.0 Unleashed+)

What the stage built: blob shadows on any ground (a height field's slope included) and projected shadows from a proxy mesh for models drawn by Tiny3D, colliders from a model's parts, parts hidden from drawing ([MODELS.md](MODELS.md) sections 15–17, [LIGHTING.md](LIGHTING.md) "Shadows on other ground"). All of it is cold code in new files; no pinned code, pinned struct or layout file changed. One unattended chain of five ROMs after V1's; the anchors are V1's default benchmark ROM and yesterday's example tour of `main`, run again in this sitting.

**Nothing that existed moved.** The builds that do not call the new code are byte for byte their base's (the `T3D=0` demo in debug and release; the default demo's release image; its debug image differs by one longer log string). On the console the default demo's Bench = All, Audio and UI (52 steps): −0.3 to +0.0 % against V1's ROM, 0 regressions; the valley's eleven views equal within 0.01 ms (the overlook 11.98 ms of RSP span), its walk and its 18 switches as before.

**The example's tour** (`make GAME=examples/t3d TOUR=1`) ran to `T3D_EXAMPLE,END` with every self-check `ok=1`: the blob's four corners on the ramp's surface and the draws counted (`T3D_SHADOW_GROUND`), the proxy's box against the model's (`T3D_PROXY`, the unit rule between the two asset routes), the gate's hidden collider posts turning the ball back (`T3D_GATE`: 1 part drawn, 2 hidden, 79 contacts at the posts, none in the opening), a collider that follows its object and is not static (`T3D_MOVER`).

| Per call, CPU | µs on the console | ares, for comparison |
|---|---|---|
| A model's caster: its matrix with a turn and `model_shadow_caster()` | 16.5 | 27 |
| + a blob on the floor (`shadow_draw_blob()`, pinned) | 38.3 | 66 |
| + a blob on given ground (`shadow_draw_blob_ground()`, cold) | 37.4 | 63 |
| + a blob with the ground found in the collision world (`shadow_draw_grounded()`) | 59.6 | 107 |
| + the lantern's proxy projected on the floor (42 triangles, 21.8 drawn) | 248.9 | 470 |
| + the same onto a plane at another height (`shadow_draw_projected_at()`) | 253.6 | 484 |
| A sphere's overlap test against the example's five colliders | 2.3 | 4.0 |
| The shadows' ground query (`walker_ground()`, five colliders) | 7.0 | 12.4 |
| Adding the gate's two colliders (`model_colliders_add()`) | 63 | 92 |

So a grounded blob for a model costs 76 µs with its caster, and a drawn shadow triangle of a projected proxy 11 µs: sixteen grounded blobs are 1.2 ms (9 % of a 60 FPS frame's 13.3 ms, 5 % of a 30 FPS frame's 26.7 ms), sixteen 42-triangle proxies 4.3 ms. The cold blob is no dearer than the pinned one. The example's frame, by its new `T3D_PROFILE` rows: 3.5 to 4.0 ms of CPU against 2.8 to 3.4 ms before the stage, of which its shadows take 0.50 ms in blob mode and 0.76 ms projected (eight casters), the ramp, the gate and the ball the rest.

**Seen in the tour, not failures:** the two Reset Soaks end 8 bytes up and 8 bytes down (958,248 → 958,256 → 958,248, `per_reset=0`): no leak; where the 8 bytes come from was not looked into (in ares both are 0). One torn frame is counted while the RDP validator runs (D18). The example's heap is 892 KB at its start (881 KB before the stage) and 958 KB after the cost steps, which draw every caster many times in a frame: the frame queues keep their largest frame until a scene switch.

**What it costs to link:** about 5.3 KB of code in a game that uses all of it (the keep twin 980 → 988 of 1,024 KB of static RAM); nothing in a game that does not. Left for the layout stage: a projected shadow in a slope (the projection plane as an argument of the pinned function); today it lies on the level under the caster, so slopes take blobs.

Pictures: the example's shadows on the console are `docs/images/t5b-shadow-blob-a3d.png` and `t5b-gate-a3d.png`. Records: `docs/benchmarks/2026-12-06-p4-t5b-{anchor,default}-{all,audio,ui}-bootbench-debug-a3d.csv`, `...-t5b-valley-debug-a3d.txt`, `...-t5b-t3dex-tour-debug-a3d.txt`, `...-t5b-anchor-t3dex-tour-debug-a3d.txt`.

## Phase 4 · E2: the shrine valley's last art pass (2026-12-06, debug builds, Analogue 3D, 3Dos 1.7.0 Unleashed+)

What the stage put into the valley, each behind a switch of the measuring build (`make VALLEY=1 VALLEY_FX=<mask>`; [SHOWCASE2.md](SHOWCASE2.md), "The last art pass"): fog in each time of day's colour, the valley's own panorama, flames in the lanterns from one animated sheet, up to 32 fireflies, shadows (the lanterns and the gate's posts projected along the sun from proxies or as round blobs, the relic's on its plinth), the roof's underside as a near form, and a re-bake of its vertex colours with the engine's tool as a commit of its own. Game code and assets, and one engine addition: round blobs in the cold ground-shadow code (`ShadowGroundConfig.sides`). Four sittings on one day, 24 ROMs in unattended chains: the stage as handed in with each effect switched, then one sitting after each of its three fix rounds (the review's, the owner's tour of the console ROM, the second review's with the console's own finding).

![The valley from its gate on the console after the pass](images/e2-gate-a3d.png)

**Every view at 60 FPS with no frame late, the tightest inside the limit.** The thirteen views of the final tree (the first eleven are the earlier tour's, unchanged in name, camera and triangles), everything on, baked light, Shadows = Projected:

| View | CPU ms | RSP span ms (max) | RDP ms | Triangles | Before E2: CPU / span |
|---|---|---|---|---|---|
| mouth | 3.70 | 10.47 (10.63) | 8.62 | 3,582 | 2.31 / 9.89 |
| gate | 4.87 | 10.65 (10.69) | 8.56 | 4,128 | 2.27 / 9.70 |
| lanterns | 2.98 | 7.03 (7.25) | 6.44 | 2,761 | 1.38 / 6.50 |
| stairs | 3.84 | 9.37 (10.15) | 7.79 | 4,112 | 2.24 / 8.77 |
| terrace_back | 3.76 | 8.04 (8.07) | 6.51 | 2,994 | 1.38 / 7.23 |
| pines | 2.10 | 6.71 (6.76) | 5.74 | 1,800 | 1.30 / 6.38 |
| shrine_ahead | 3.89 | 8.86 (9.15) | 8.30 | 2,306 | 2.15 / 7.46 |
| relic | 3.06 | 10.97 (11.89) | 10.68 | 2,370 | 2.06 / 9.41 |
| overlook | 2.67 | 12.27 (12.48) | 11.11 | 3,812 | 2.28 / 11.97 |
| ridges | 1.71 | 6.69 (6.75) | 6.40 | 1,426 | 1.29 / 6.17 |
| hillside | 2.06 | 5.67 (5.92) | 5.22 | 1,461 | 1.29 / 5.31 |
| eaves (new) | 4.10 | 10.26 (10.30) | 9.39 | 2,327 | — |
| fireflies (new) | 4.77 | 10.21 (10.38) | 8.36 | 4,087 | — |

The limit is 13.3 ms of span (the 80 % rule of a 60 FPS frame); the overlook, the tightest view, has 1.0 ms left, and a 30 FPS frame's 26.7 ms would hold the scene twice. The CPU has 8.4 ms to spare in its dearest view.

**What each addition costs** (the first sitting: everything on against a ROM without the one thing; `VALLEY_FX=0` itself equals the valley before E2 within 0.02 ms in every view):

| Addition | CPU | RSP span and RDP | Where |
|---|---|---|---|
| Fog (the Tiny3D pass and the CPU path's layers) | +0.03 to +0.10 ms | nothing measurable | every view |
| The panorama | `sky_us` 183 → 232–297 µs | +0.22 to +0.28 ms | every view (the overlook 12.00 → 12.26 ms) |
| The roof's underside (the near form, +312 triangles within 20 units) | none | +0.8 to +1.2 ms (relic 9.86 → 10.95, eaves 8.91 → 10.14, shrine_ahead 7.99 → 8.76) | the three views near the shrine |
| Flames (one animated sheet, an upload a frame) | about 148 µs a flame (590 µs for four) | within the CPU layers' +0.0 to +0.4 ms | lanterns within 16 units |
| Fireflies (at most 32, one sheet) | 250–630 µs for 11–29 alive | the same | near the path |
| Shadows as blobs (the handed-in form: eight squares) | 39 µs a blob (310 µs for eight) | the same | lanterns and posts within 24 units |
| Shadows projected (the final form) | the gate's eight casters 1.31 ms: +1.0 ms over eight blobs; the relic's 383–524 µs | +0.35 ms at the gate (10.38 → 10.73 ms when it came in) | where the ground is level, the nearest eight |

**Valley Light = Sun** (the pass lights the scenery from Lighting → Sun Dir), measured at the gate's view: baked 4.87 ms of CPU and 10.66 ms of span; Sun with Front 4.90 / 10.81, Top 4.57 / 10.59, Sunset 4.89 / 10.79: 60 FPS in each, +0.15 ms of span for the lit pass.

![Valley Light = Sun, Sun Dir = Sunset, on the console](images/e2-sun-sunset-a3d.png)

**Found in the sittings and by the owner, and fixed:**
- *The owner's tour of the console ROM:* Valley Light = Sun showed almost no change (the stage had pinned the pass's sun to the bake's direction); there was no way to turn the sun; the lanterns' blob shadows read as boxes. The second round gave the valley the Sun Dir row, projected the lanterns and posts along the sun and made blobs octagons.
- *The next sitting's pictures:* Valley Light = Sun was then nearly black: a lit pass multiplies the baked vertex colours by the light, and it was given the dusk's own dim light. Now an ambient of 0.55 and a sun of 0.65 in the time of day's colour half-way to white: about the bake's brightness, with shading that turns.
- *The first review:* Fog and Panorama greyed and stuck after a visit to the Legacy scene; 8 KB of static RAM taken by a pad overrun; the mesh phase's stack margin at 0 bytes. *The second review:* a projected caster was culled by a blob-sized sphere at its foot, so a shadow in view popped as the camera turned.
- *The first sitting:* a Reset Scene held two copies of the scene, 1,569,192 bytes at its peak (the budget is 1,572,864): the reset now waits for the RDP as a switch does, and peaked at 1,191,992 bytes in the next sitting. Fireflies near the camera were stars 25–35 pixels across: now soft points, none drawn within 3 units of the eye.

**The tours and the soaks** (final tree): `VALLEY_WALK,END,4195,46.367,12.889,16.033` (the walk unchanged); the light check `VALLEY_LIGHT,END,ok=1`; the rows the valley offers enabled at each of its eleven starts (`VALLEY_ROWS,offered=21,shown=20,sun_dir=grey,ok=1`); `VALLEY_SWITCH,END,18,rows=ok` with the heap repeating (the valley 1,251,296 bytes; 1,168,896 before E2). The demo's tour: `DIALOG_SOAK,END,opens=60`, `SWEEP,END,items=38,options=163`, the valley's Reset Soak `heap_before=1264024,heap_after=1264024,delta=0`, `TOUR,21,end`. **The heap budget's figure, the peak of the `TOUR_HEAP` rows, is now the valley's stop: 1,264,024 bytes of 1,536 KB** (it was the Showcase's menu, 1,253,808).

**The rest of the demo:** Bench = All, Audio and UI of the default build (52 steps) against the wave's earlier builds, 0 regressions in each step of the stage: −2.9 to +0.4 % with its first link (the UI steps −2.2 to −1.0 %), −2.8 to +2.2 % with its last. Those are the cold text and menu code landing at other addresses (the pinned layout is identical), the effect "Phase 4 · V1" describes. The Tiny3D example's tour passes its checks with the round blob measured: 95 µs against the square's 46 µs on given ground (the pinned floor blob 41 µs); its Reset Soaks end 8 bytes up and 8 down again, net 0 (seen in T5b's sitting, absent in one sitting between: timing, not looked into further).

**Memory:** ROM 976 KB; static RAM 988 of 1,024 KB (the keep twin 1,004 KB): the stage's code took the 16 KB step of the pad before the model block, of which 2,232 bytes of room are left in the release build before the next (measured from the final ELF; "about 4 KB" was the figure before the third fix round). The next step takes the release demo to 1,004 KB and the keep twin to 1,020 KB.

**The re-bake** is its own commit; the console pictures before and after are in the sitting's folder, and the owner toured the re-baked ROM. It covers the terrain, pines, lanterns, rocks and the roof; the masonry keeps the script's light.

Records: `docs/benchmarks/2026-12-06-p4-e2-valley-debug-a3d.txt` (the final tree), `...-e2-valley-{before,fx0,nofog,nopano,noroof,nocpu,handed-in}-debug-a3d.txt` (the first sitting), `...-e2-tour-debug-a3d.txt`, `...-e2-{anchor,default}-{all,audio,ui}-bootbench-debug-a3d.csv`, `...-e2-t3dex-tour-debug-a3d.txt`.

## Phase 4 · E3 exit (2026-12-06, debug builds, Analogue 3D, 3Dos 1.7.0 Unleashed+)

The exit tree (`main` after E2 and the documentation's last pass) measured in one sitting of 22 ROMs in three unattended chains, about two and a half hours, no reset pressed: every benchmark kind three ways (the Phase 4 start build, whose ROMs are the Phase 3 exit's, run again; the exit tree's `T3D=0` build, the like-for-like comparison; the exit tree's default build, with Tiny3D and the valley), the boot-only kinds, the Showcase tour, Phase 4's own meters (Bench = T3D, Formats, Terrain; the valley; the demo's tour; the four example games' tours), and in ares the golden RDP capture and a boot with 4 MB. Files `2026-12-06-p4-exit-*`.

**Against the start build, like for like** (the exit tree's `T3D=0` build; 243 steps in 15 kinds, and the three boot-only kinds): **0 regressions.**

| Kind | Steps | CPU against the start build | Notes |
|---|---|---|---|
| All | 28 | +0.6 to +5.2 % | a constant +0.04 to +0.06 ms in every step (the empty scene 0.97 → 1.01 ms): put down to the RSP clock debug builds carry since T2 (accepted then at ≤ 0.05 ms a frame), not isolated in this sitting; 64 pillars 14.60 → 14.69 ms |
| Mesh, Shade, LOD, Overload, Latency, Audio | 90 | 0.0 to +1.7 % | the pinned paths |
| UI | 16 | −2.9 to +1.0 % | |
| Sky, Anim, Assets, Alpha | 52 | +0.2 to +5.9 % | the same constant on small steps (sky 1.19 → 1.26 ms) |
| TMEM, Material | 34 | +0.9 to +4.9 % | texture-heavy steps +3 to +5 % (TMEM 4.84 → 5.06 ms, one material step 9.31 → 9.77 ms): under the gate; X1's format support in the bind path is the likely source, not confirmed |
| Sprites | 23 | −15.4 to +3.6 % | billboards 3 to 15 % faster (64 static billboards 6.30 → 5.33 ms, 64 animated 7.88 → 7.31 ms) |
| Layout, RSP, Display (boot-only) | | +0.1 to +1.0 % | |

The Showcase's tour: 8.09–11.13 ms in the start build, 8.10–11.11 in the `T3D=0` build, 8.09–11.13 in the default build: equal.

**The default build against the `T3D=0` build of the same tree, and the exit's one finding.** Everything pinned is within 0.6 % (Mesh, Shade and LOD within 0.4 %; Overload, Latency, Audio and the boot-only kinds within 0.6 %). **Cold code paths are slower in the default build:**

| Path | Default against `T3D=0`, same sitting |
|---|---|
| Billboards (Bench = Sprites; measured twice, 9 and 8 of 23 steps over the gate) | +9 to +16 %: 64 animated billboards 7.28 → 8.44 ms, 64 static 5.34 → 6.10 ms; the other sprite steps +0.6 to +2.5 % |
| Billboards in Bench = Formats (IA4, I4) | +8.2 % (3.41 → 3.69 ms); the other 27 steps under the gate |
| Terrain queries (µs per call) | a height 2.88 → 3.41, a sample 4.05 → 6.80, a sphere test 19.3 → 22.6, a walker's step 77.5 → 85.3; rays equal; a ray through the collision world 36.9 → 31.1 (faster) |
| The Start menu and UI (Bench = UI) | +0.5 to +4.6 % |
| Bench = All's texture and fill steps | up to +3.0 % |

*The billboards' cause, from the two ELFs' symbol colours:* in the default link `billboard_draw_at` (1,164 bytes) lies on I-cache colours 0x0400–0x088B, the lines of `mat4_mul`, `camera_sphere_visible`, `lighting_calculate` and `texture_bind`, which `mesh_draw` calls for every billboard; each billboard evicts them and is evicted in turn, 12 to 18 µs a billboard. In the `T3D=0` link it lies on 0x24C0–0x294B, the tail of `mesh_draw` that a quad does not run. Neither position is chosen: it is cold per-object code at the linker's mercy, the item RENDER_PATHS.md section 8 lists for the layout stage. The terrain's and the menu's differences are of the same kind (cold code that the valley and the module move), not analysed function by function.

**Not fixed in Phase 4, by the owner's decision of 2026-12-06:** the phase closes with this documented, and **the layout stage opens Phase 5, before the animation spike**, with the billboard path first. Until then: the default build's billboards cost 9 to 16 % more than the `T3D=0` build's (a flame in the valley about 148 µs where 85–108 µs is documented for an animated billboard), and a per-call cost of unpinned code is compared only between builds with the same Tiny3D switch. *This was missed in V1's sitting, which ran All, Audio and UI but not Sprites: a sitting that changes what is linked runs every kind.*

**Phase 4's own meters** (the default build):
- **Bench = T3D** (48 steps): 0 regressions against the record of Wave 10 (−4.9 to +0.1 %).
- **The valley** (`make VALLEY=1`): thirteen views at 60 FPS with no frame late, the overlook 12.27 ms of RSP span (max 12.48) against 13.3, the gate 4.86 ms of CPU; the light check and the 18-switch soak pass (`VALLEY_LIGHT,END,ok=1`, `VALLEY_SWITCH,END,18,rows=ok`). The figures of "Phase 4 · E2" within 0.02 ms.
- **The demo's tour:** `DIALOG_SOAK,END,opens=60`, `SWEEP,END,items=38,options=163`, both Reset Soaks 0 bytes, `TOUR,21,end`; the heap budget's figure, the peak of the `TOUR_HEAP` rows, 1,263,984 bytes of 1,572,864 (1,536 KB).
- **The examples' tours:** `T3D_EXAMPLE,END`, `LIGHTING,END` (a probe sample 45.9 µs per figure), `MATERIALS,END,shots=41,measured=24` (a screen of a class 1.47 / 1.86 / 2.44 / 2.60 / 3.19 ms of RDP time, as in Wave 10), `TERRAIN,END,checks=14,failed=0`. The Tiny3D and lighting examples' Reset Soaks end 8 bytes apart between runs with 0 per reset (not looked into).
- **Bench = Formats and Terrain, `T3D=0`:** equal to their records of Wave 10 (−0.3 to 0.0 %; the terrain's figures to the digit).

**In ares:** the golden RDP capture of the exit tree, 24 of 24 steps identical (`docs/benchmarks/2026-12-03-p3-d45-mesh-rdplog-ares.csv`). **A boot with 4 MB** (`tools\ares_run.ps1 -Setting "Nintendo64/ExpansionPak=false"`, the ROM reports `rdram=4194304`): the valley's measuring ROM runs its thirteen views, the light check and the switch soak to `VALLEY_SWITCH,END,18,rows=ok`, and the demo's tour runs to `TOUR,21,end` with both soaks at 0 bytes.

**The phase's acceptance metrics (ROADMAP_v2 §8.4):**

| Metric | Result |
|---|---|
| A/B in one ROM: 64 pillars on Tiny3D for at most 25 % of the CPU path's CPU time | 13 % (1.98 against 14.73 ms; T2) |
| The ceiling per path, and which clock limits it | 64 pillars on the CPU path (the CPU), 96 on Tiny3D (the RDP); T2 |
| Three clocks under 80 % of the frame, 0 late, 0 torn, 0 audio gaps | the valley's thirteen views: CPU at most 4.87 ms, the RSP span (which contains the RDP's time) at most 12.27 ms of 13.3 |
| The environment's tour at 60.0 FPS; 2,000–3,000 drawn triangles | 60.0 FPS in every view; 1,426 to 4,128 triangles a view |
| The heap inside its budget; a boot with 4 MB | 1,263,984 bytes of 1,572,864; boots and tours with 4 MB in ares |
| Optionality: `examples/minimal` without Tiny3D; a Tiny3D build's CPU path within ±1 % of its twin | the minimal game is byte for byte the same with `T3D=1` (CI); a game that links the module without calling it: ±0.2 % (T1). **The demo's default build, which calls it: pinned paths within 0.4 %, cold paths as above: not met for billboards** |
| Input lag for Latency = Low and Lowest | not measured in the valley (Bench = Latency's figures are the CPU path's: unchanged against the start build) |

**What the phase costs in memory** (release builds, CI): the demo 976 KB of ROM and 988 KB of static RAM of 1,024 (704 and 868 KB with `T3D=0`; 640 and 852 KB at the phase's start), with 2,232 bytes of code room before the next 16 KB step; the minimal game 400 and 596 KB.

Records: `docs/benchmarks/2026-12-06-p4-exit-{start,plain,default}-<kind>-bootbench-debug-a3d.csv` (15 kinds and the three boot-only kinds each), `...-exit-{start,plain,default}-showcase-debug-a3d.txt`, `...-exit-default-t3d-...csv`, `...-exit-{plain,default}-{formats,terrain}-...csv`, `...-exit-{plain,default}-{sprites,material}-rerun-...csv` (the second measurement of the billboard finding), `...-exit-{valley,tour,t3dex-tour,lighting-tour,materials-tour,terrain-tour}-debug-a3d.txt`, `...-exit-4mb-{valley,tour}-ares.txt`. **The Phase 5 start reference is the `default` set** (the build that ships), with the `plain` set beside it for like-for-like comparisons.

## SH1: blended shadows (2026-12-06, debug builds, Analogue 3D, 3Dos 1.7.0 Unleashed+)

Built after the Phase 4 exit and before Phase 5, on the owner's question whether a shadow can darken the ground instead of replacing it ([LIGHTING.md](LIGHTING.md), "Blended shadows"; the valley's styles in [SHOWCASE2.md](SHOWCASE2.md#blended-shadows-sh1-2026-12-06)). Three sittings, unattended chains: the first of the branch as handed in (each style's ROM against the exit's valley ROM), the second after the first review's round (the build without the option against the exit's; the styles by height and by depth), the third after the second review's round (the blend code's file renamed). Every valley ROM ended `VALLEY_SWITCH,END,18,rows=ok` and every example tour `T3D_EXAMPLE,END`.

**A build without `VALLEY_SHADOW` is the exit's build.** Section by section the ELFs are identical (debug, `T3D=0`, release, `VALLEY=1`; one `SOURCE_DATE_EPOCH`), and on the console the option-less valley ROM measures as the exit's ROM in the same chain: CPU within 0.01 ms in all 13 views, the RSP span within 0.02 ms, RDP time within 0.03 ms, the shadow pass within 1 µs.

**The gate at Sun Dir = Sunset, every style in one ROM** (the light check of the `VALLEY_SHADOW=5` build, sitting 2; 8 shadows, 7 projected; 60 FPS and no late frame in every state):

| Style | CPU ms | Shadow pass µs | RSP span ms | RDP ms |
|---|---|---|---|---|
| 0 Hard | 4.89 | 1,226 | 10.78 | 8.53 |
| 1 Blend | 4.89 | 1,248 | 10.79 | 8.71 |
| 2 Once (Z written) | 4.91 | 1,246 | 10.79 | 8.73 |
| 3 Soft blobs | 5.10 | 1,427 | 10.87 | 8.71 |
| 4 Stack (a lantern's pieces by plane height; with 2 and 3) | 5.53 | 1,833 | 10.88 | 8.72 |
| 5 Depth (the pieces by depth bias; with 2 and 3) | 5.51 | 1,845 | 10.87 | 8.70 |

Blending costs the CPU one mode batch a pass (about 20 µs) and the RDP 0.18 ms at this view: the blended pixels read the framebuffer. That is five times the estimate from the ares picture's pixel count (0.035 ms). Writing Z costs nothing measurable. Projecting the lanterns piece by piece costs this view 0.4 ms of CPU over style 3: three projection calls a lantern instead of one.

**The thirteen views, a ROM that boots in each style** (sitting 2; CPU ms, every view 60.0 FPS with no late frame; styles 4 and 5 draw their blobs soft):

| View | Shadows | No option | 1 Blend | 4 Stack | 5 Depth | Span, no option → 5 |
|---|---|---|---|---|---|---|
| mouth | 4 | 3.70 | 3.78 | 3.92 | 3.92 | 10.48 → 10.49 |
| gate | 8 | 4.88 | 4.89 | 5.31 | 5.31 | 10.65 → 10.66 |
| lanterns | 8 | 2.97 | 2.96 | 3.22 | 3.24 | 7.02 → 7.02 |
| stairs | 12 | 3.86 | 3.86 | 4.69 | 4.69 | 9.38 → 9.58 |
| terrace_back | 8 | 3.75 | 3.73 | 4.17 | 4.20 | 8.04 → 8.07 |
| pines | 8 | 2.10 | 2.13 | 2.36 | 2.37 | 6.71 → 6.73 |
| shrine_ahead | 10 | 3.90 | 3.96 | 4.60 | 4.60 | 8.85 → 8.98 |
| relic | 7 | 3.06 | 3.11 | 3.29 | 3.29 | 10.96 → 10.98 |
| overlook | 0 | 2.64 | 2.75 | 2.75 | 2.73 | 12.26 → 12.28 |
| ridges | 3 | 1.72 | 1.77 | 1.83 | 1.83 | 6.69 → 6.70 |
| hillside | 8 | 2.06 | 2.08 | 2.30 | 2.29 | 5.68 → 5.67 |
| eaves | 9 | 4.11 | 4.17 | 4.65 | 4.64 | 10.26 → 10.37 |
| fireflies | 8 | 4.81 | 4.81 | 5.08 | 5.07 | 10.22 → 10.19 |

The overlook draws no shadow and moves 0.1 ms with the option: an option build links the style code and its cold code lies elsewhere, so a difference of that size between two of these ROMs is placement; the light check above compares the styles inside one ROM. RDP time with Blend: +0.17 ms at the gate and the fireflies view, +0.04 to +0.07 at the mouth, the lanterns and the terrace, nothing elsewhere. The stairs and the shrine pay most for styles 3 to 5 (+0.7 to +0.8 ms): their shadows are mostly blobs, and a soft blob with a core is 22 shade triangles against 6 flat ones. The worst view stays the overlook, 12.28 of 13.3 ms of span.

**What the pictures show** (`docs/images/sh1-lantern-shadows-a3d.png`: hard, blend, depth). Hard is a blue-black slab. Blend shows the path through the shadow, and the lantern's three pieces darken twice where they overlap. Once does not help in the valley: at its low views the depths two triangles of one plane compute for a pixel differ by more than the strict test's margin (it does help in the example's higher view). Stack and Depth give one even shadow; Stack shifts the upper pieces by 1 to 2 pixels near the eye, Depth keeps the outline and leaves single pixels darkened twice. Where two casters' shadows cross, every blended style darkens twice.

**Per call, the Tiny3D example's tour** (`T3D_SHADOW_COST` rows, net µs; sitting 3, the final tree against the exit's example in the same chain):

| Kind | Exit's example | Final tree, hard | Final tree, blended |
|---|---|---|---|
| square blob on given ground | 46.0 | 43.4 | 40.2 |
| blob with its ground found | 62.6 | 62.1 | – |
| octagon blob | 94.9 | 93.0 | 86.0 |
| projected proxy (21.8 triangles drawn) | 256.7 | 261.3 | 264.0; once 254.7 |
| soft octagon, a cone (8 shade triangles) | – | – | 136.9 |
| soft octagon with a core (22) | – | – | 251.6 |
| a switch to blended and back | – | 15.1 | |

Blended costs what hard does. **The file's name mattered:** as `shadow_blend.c` the blend code linked before `shadow_ground.o` and moved the T5b functions 6 KB, `shadow_draw_projected_at()` onto the pinned projection's own I-cache lines, and the same hard rows read 53.4, 79.0, 101.1 and 265.6 µs (sittings 1 and 2, and again in sitting 3's chain: +3 to +26 % against the exit's example, with byte-equal code). Renamed `shadow_ground_blend.c` it links after them and they keep their addresses. The caster's own row stays 16.4 µs against the exit's 13.2: the example's cost loop itself grew and moved onto the lines of `sinf()` and `cosf()`, which every row calls.

**Memory.** A build without the option: unchanged (the release demo 988 KB of static RAM, the valley's heap as at the exit). With it: the valley holds 5,536 bytes more (the styles' three piece meshes; 1,256,832 against 1,251,296 at the switch soak's stops), and a release demo takes the next 16 KB step of static RAM, 1,004 of 1,024 KB. The Tiny3D example, which links the blend code, went from 684 to 700 KB.

**The owner at the TV (2026-12-07, the hands-on ROM, every style while walking):** the valley's default stays Hard for now. Stack looks best. Blend and Once show the lantern's overlapping pieces, and they flicker while the camera moves, Once most; Depth is still being judged. A blended default would put the blend code into the demo's default build (the 16 KB step, and a sitting of every benchmark kind for the cold code it moves), which belongs with Phase 5's layout stage.

Two defects were seen in that sitting, in every style and so in the default build too; both go to a follow-up stage (SH2):

- **Shadows appear abruptly**, about two lanterns away: a caster farther than the valley's `SHADOW_RANGE` (24 units) casts nothing and one inside it casts at full strength. A hard shadow cannot fade; a blended one can, by its strength.
- **A long projected shadow near the camera disappears part by part** (the gate's posts): `shadow_draw_projected()` drops every triangle with a vertex behind the eye's plane (w < 1) or outside the guard band, it does not clip, and the post's proxy is one box 5.35 units tall, so each of its shadow's triangles spans the shadow's whole length. The CPU path's meshes drop such triangles too (`tris_rejected_near`); it shows on shadows because they lie on the ground under the eye.

Records: `docs/benchmarks/2026-12-06-sh1-valley-{anchor,nooption,s1,s4,s5}-debug-a3d.txt` (the exit's ROM, the final tree without the option, and the styles; `s2` and `s3` are the first sitting's, `-round0-`), `...-sh1-t3dex-tour-{anchor,oldname,}-debug-a3d.txt`.

## SH2: shadows near and far (2026-12-07, debug builds, Analogue 3D, 3Dos 1.7.0 Unleashed+)

The two defects of SH1's hands-on sitting (above), answered with two opt-in pieces of cold code ([LIGHTING.md](LIGHTING.md), "Long shadows beside the camera", "Fade by distance"): a clipped projection for the shadows that reach beside or under the camera, and a fade by distance for blended passes. `shadow.c` and the layout files are untouched, the hot map is identical, and a build that does not ask for them is its base's byte for byte (default debug, `T3D=0`, release, `VALLEY=1`, `examples/minimal`: equal loaded sections with one `SOURCE_DATE_EPOCH`; the default debug build's loaded image compared again by the orchestrator, 979,144 bytes equal). The two ROM files of such a pair still differ: a debug ROM carries its symbol table with the build folder's path. Compare ELF sections, not ROMs, across checkouts.

Three chains, 14 ROM runs, every one to its end marker (`VALLEY_SWITCH,END,18,rows=ok`, `T3D_EXAMPLE,END`), no RDP hang in any clipped state. Anchors are ROMs of `main` (SH1, 6ed0b5d) built the same hour with the same options.

**The valley, thirteen views, both fixes on** (`make VALLEY=1 VALLEY_SHADOW=4` and `=0`; SH1's ROM → SH2's, the tree after fix round 1; the final tree, one small round later, is within 14 µs of it in every row of the stacked ROM):

| View | CPU ms, stacked | shadow pass µs, stacked | CPU ms, hard | shadow pass µs, hard |
|---|---|---|---|---|
| mouth | 3.90 → 3.93 | 781 → 840 | 3.71 → 3.72 | 608 → 642 |
| gate | 5.29 → 5.27 | 1,675 → 1,686 | 4.84 → 4.84 | 1,229 → 1,272 |
| lanterns | 3.23 → 3.20 | 850 → 862 | 2.94 → 2.98 | 571 → 631 |
| stairs | 4.61 → 4.59 | 1,492 → 1,488 | 3.84 → 3.81 | 709 → 720 |
| terrace_back | 4.13 → 3.99 | 1,407 → 1,295 | 3.71 → 3.65 | 956 → 942 |
| pines | 2.32 → 2.23 | 422 → 334 | 2.08 → 2.06 | 181 → 165 |
| shrine_ahead | 4.55 → 4.46 | 1,335 → 1,276 | 3.90 → 3.88 | 683 → 698 |
| relic | 3.25 → 3.27 | 680 → 699 | 3.05 → 3.08 | 483 → 516 |
| overlook | 2.73 → 2.72 | 101 → 121 | 2.70 → 2.67 | 72 → 79 |
| ridges | 1.80 → 1.80 | 220 → 228 | 1.70 → 1.72 | 132 → 156 |
| hillside | 2.27 → 2.18 | 418 → 330 | 2.02 → 1.99 | 179 → 163 |
| eaves | 4.59 → 4.60 | 1,453 → 1,483 | 4.11 → 4.14 | 980 → 1,029 |
| fireflies | 5.04 → 5.07 | 1,412 → 1,456 | 4.78 → 4.83 | 1,149 → 1,245 |

Every view at 60.0 FPS with 0 frames shown late in all four ROMs; the RSP span within 0.07 ms and the RDP's time within 0.01 ms of the anchor in every view (the overlook 12.28 → 12.27 ms of span). The views where the pass got cheaper are those whose nearest casters lie outside the view: the test sends them to the clipped path (7 to 24 calls, nothing cut), which there costs less than the pinned call does in this link (not explained; SHOWCASE2.md).

**The first round** (the smoke chain, the code before fix round 1) cost the stacked style up to +590 µs of shadow pass a view (gate 1,674 → 2,265, fireflies 1,413 → 1,950): it asked the test for each of a lantern's three pieces and worked out every caster's fade between the projections. Fix round 1 decides once per caster before the pass and keeps the answers of casters that stand still while the view-projection, the sun and the style hold. Only the console showed the cost as a figure worth a round: in ares it was the same proportion.

**The light check's states at the gate, Sunset** (the `VALLEY_SHADOW=4` ROMs; shadow pass µs, SH1 → SH2):

| State | SH1 | SH2 | |
|---|---|---|---|
| `sunset_hard` | 1,231 | 1,277 | the clip's decision, 12 µs, and the calls through it |
| `sunset_blended` | 1,252 | 1,353 | + two faded casters |
| `sunset_soft` | 1,429 | 1,532 | |
| `sunset_stack` | 1,835 | 1,845 | |
| `sunset_depth` | 1,848 | 1,845 | |
| `sun_top` | 1,345 | 1,561 | the sun overhead puts a near lantern's shadow under the camera: 2 calls clipped, 3 triangles cut |
| `post_clip_off` | | 817 | beside the gate post, hard: the post's shadow missing |
| `post_clip_on` | | 1,126 | whole: 2 calls through the clipped path, 6 triangles cut; the RDP 6.6 → 7.0 ms |
| `post_stack`, `post_depth` | | 1,588 | whole and blended, 4 calls clipped, 6 cut; no seam in the pictures at four times |
| `row_fade_off` | | 1,402 | down the lantern row |
| `row_fade_on` | | 1,458 | two shadows faded (`fade_us` 24) |

The clip's decision (`clip_us`) is 12 to 13 µs a frame with eight projected casters at rest and 22 to 26 where the relic, which turns, is asked every frame; the fade (`fade_us`) 21 to 39 µs for 2 to 4 faded casters. The RDP validator's states (`validator_blended`, `validator_depth`, `validator_post`) end `ok=1`.

**The example's tour** (`make GAME=examples/t3d TOUR=1`; net µs per call; the final tree):

| Row | SH1 | SH2 | |
|---|---|---|---|
| `projected_plane` (pinned) | 264.2 | 254.1 | |
| `blend_blob` / `blend_projected` | 40.2 / 264.0 | 41.5 / 252.0 | |
| `pass_switch` | 15.1 | 18.6 | once or twice a frame; the start of a pass now also marks its full strength |
| `auto_projected` | | 272.5 | the test prepared and asked per call: +18 µs |
| `clip_projected` | | 350.2 | the clipped path with nothing to cut: 1.38 times the pinned call |
| `fade_blob` / `fade_projected` | | 49.3 / 265.0 | +8 and +13 µs over the blended rows, a colour command every call |
| the clip stop, pinned call | | 170.6 | 7 triangles drawn, the shadow cut off |
| the clip stop, `auto_crossing` | | 488.6 | 15 drawn, 7 of them cut: whole |

SH1's other rows are within −7 to +4 % of the anchor's (the hard rows 1 to 6 % cheaper in this link, the blended blobs 3 to 4 % dearer); `T3D_FADE_NULL,...,ok=1`.

**Memory.** The release demo built with `VALLEY_SHADOW` stays at 1,004 of 1,024 KB of static RAM, with 160 bytes of code before its next 16 KB step and 184 bytes of `.bss` before its next 8 KB step (during fix round 1 it had taken the 16 KB step, 1,020 KB, and was brought back: the valley's telemetry is debug-only). The valley's scene heap is 704 bytes larger in an option build. The Tiny3D example stays at 700 KB. A game links 6.4 KB of code and 1.3 KB of static RAM for the clip, 1.9 KB of code for the fade, and nothing for either if it calls neither.

**Not built:** blobs are not clipped (a blob with a corner behind the eye is dropped whole); the change between a blob and a projection as a caster becomes one of the valley's eight nearest still shows as a change of shape; a longer range for the faded styles (32 units) was measured in ares and rejected (the mouth 4 → 8 shadows, the overlook +1.6 ms of CPU and +0.37 ms of span).

**In the default build:** nothing yet. The valley's default stays Hard without the clip; the clip, the fade and the owner's choice of style go into the default build with Phase 5's layout stage, which measures every benchmark kind.

Records: `docs/benchmarks/2026-12-07-sh2-valley-{s4,s0}-anchor-debug-a3d.txt` (SH1's tree), `...-valley-{s4,s0}-round1-...` (the measured sitting), `...-valley-s4-debug-a3d.txt` (the final tree), `...-valley-s4-round0-...` (the first round), `...-sh2-t3dex-tour-{anchor,}-debug-a3d.txt`.

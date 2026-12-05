# Development Roadmap v2

*Supersedes [ROADMAP.md](ROADMAP.md) (2026-09-12). v1 remains the delivery record for Features 1–10; this document plans everything from here.*

The engine's purpose: a **flexible, modular N64 engine that is efficient for developers to build different games on**, with **extensive debugging and benchmarking tooling**, and **as many modern graphics-engine features as the hardware honestly allows** — a "state of the art" N64 engine. Every step is **incremental and testable**, verified on the Analogue 3D through the SummerCart64, and measured.

## 0. How to read this document

- **Feature IDs.** Numbers from v1 are kept (Feature 8, Features 11–21). New work is `P<phase>.<n>`, e.g. `P1.3`.
- **Status vocabulary** (in every feature header): `planned → built → verified-host → verified-ares → verified-hw`. Only `verified-hw` (Analogue 3D via SummerCart64) counts as done for anything that touches the RDP, VI, audio, timing or memory. Pure-logic modules may stop at `verified-ares` plus host tests.
- **Template.** Every Phase 0–3 feature uses Appendix A: Problem / Solution / Files / Dependencies / Test plan / Benchmark metric & acceptance / Docs / Definition of Done. Phase 4 has its own stage table, rules and acceptance metrics (§8, planned 2026-12-04); Phases 5–6 carry the v1 text plus a test plan and one metric each.
- **Phases are sequential by default**, but items inside a phase are ordered by dependency and can be picked up individually (the one exception so far: Phase 4's Tiny3D spike T0 runs beside Phase 3's last wave, §8.2). Each phase ends with a benchmark row, so regressions are visible per phase.

## 1. Vision and guiding principles

Long-term vision (unchanged from v1): an action-RPG engine supporting souls-like combat and Final Fantasy Tactics-style battles, general enough for other genres. The first playable is a 1v1 arena; the tactics battle is the second track on the same foundation.

1. **Make each layer boring before building the next.**
2. **Verify on real hardware early and often.** ares is lenient; the Analogue 3D via SummerCart64 is the source of truth.
3. **Document as you build.** Every system gets a `docs/*.md` with architecture, API and the why.
4. **Respect the hardware.** 4 MB RDRAM, 4 KB TMEM, 16-bit Z. Design around the constraints.
5. **Prefer libdragon's built-in systems.** Build custom only when libdragon lacks it or the educational value justifies it.
6. **Measure before and after.** *(new)* No feature merges without a row in `docs/BENCHMARKS.md` showing what it cost or saved.
7. **Debug builds are strict, release builds are lean.** *(new)* Validators, asserts and the profiler are on in `BUILD=debug` and compiled out in `BUILD=release`; both variants build in CI.

## 2. Current state (2026-12-04)

*Brought up to date by S14a (2026-12-04): the end of Wave 5, the documentation audit, D47 and S7b. The stage-by-stage record is §7.3 (stages) and §7.7 (waves and their console sittings); this section is the summary.*

**Delivered (v1 Features 1–7, 9, 10):** mesh system + shape library, multi-object scenes with selection/manipulation, audio (music + SFX; rewritten in Phase 2 S4b.2), billboards, configurable sun + 4 point lights + blob/projected shadows, 128-particle system with direct RDP batching, fog/atmosphere with 7 presets and sky gradient, semi-fixed-timestep physics, remappable action mapping with a Controls tab, tabbed menu, text. Details in [ROADMAP.md](ROADMAP.md). v1's Feature 8 (sprite animation) was delivered in Phase 3 (S7a, S7b).

**Delivered in v2:** Phase 0 (Windows 11 environment, 2026-09-12), Phase 1 (developer tooling, 2026-09-23) and Phase 2 (engine hardening, 2026-09-25; §6). Phase 1 brought debug/release builds, a Debug menu tab, unified stats, CPU profiler, memory stats, frame-time history, overlay pages, RDP hardware-counter load, benchmark scene with a committed A3D baseline, host unit tests, CI, crash test and RDP frame capture. See §5.14–§5.15 and [BENCHMARKS.md](BENCHMARKS.md).

**Size** (2026-12-04, the tree after S7b): 96 `.c` files and 85 headers under `src/`, about 32,000 lines. The engine (every directory of `src/` but `src/scenes/`) is 69 `.c` files and 68 headers, about 22,400 lines, of which `src/debug/` about 2,650; the demo game (`src/main.c` and `src/scenes/`) 27 `.c` files and 17 headers, about 9,550 lines; the minimal example game (`examples/minimal/`) about 170 lines. Host tests: about 10,500 lines in 35 files under `tests/host/` (8,616 checks).

**Not started from v1:** Milestones 2–3 (Phases 5–6). Milestone 1 (Tiny3D and glTF) is Phase 4, planned again from scratch on 2026-12-04 (§8).

**Phase 2, engine hardening (§6), complete 2026-09-25.** Against its start: every Bench = All step 7–55 % less CPU, the demo's quiet view 8.0 → 4.1–4.7 ms, 0 B leaked over 10 resets, input lag 3 → 2 vblanks (1 with low-latency pacing), physics verified on the A3D; the total heap is 47 KB lower rather than 90 (§6.3). Stage history: S0–S4b verified on the A3D 2026-09-23 (S4b: libdragon upgrade for the RSP race D28, sound module rework), S5.1 (UI core, cached menu) and S5.2 (HUD, overlay, UI styles) 2026-09-24; S5.3 (dialog system and text box) verified 2026-09-24; S6 (engine core, frame pacing, hot data pinned, D18 root-caused) verified 2026-09-24; S7 (the scene owns physics and colliders, D11 and D20), S7.1 (the per-object draw path pinned, D35) and S8 (settings module, D10 and D27) verified 2026-09-24; S9 (input unification, D12), S9.1 (mesh geometry by D-cache colour, D26; input sync AUTO), S10 (particle blend modes, D13; smoke), S11 (physics on hardware, D16; resting contact, D39) verified 2026-09-25, S12 (hygiene and docs, D22) done, and S13 (exit) verified 2026-09-25 ([BENCHMARKS.md](BENCHMARKS.md), "Phase 2 exit").

**Phase 3 (§7), complete 2026-12-04.** Every Phase 3 stage except the dropped S13 was built and verified on the Analogue 3D between 2026-09-25 and 2026-12-04, and the exit (S14) measured the whole against the start build in one sitting (§7.6, §7.9):
- **Performance first** (2026-09-25 and 2026-12-02): S1 measurement, S2 the frame queue and the asynchronous audio mix (D38 fixed), S3a and S3b the vertex cache and the mesh draw header (D26 fixed). 64 pillars went from 34.4 to 60 FPS against the phase's start reference.
- **Parallel waves** since 2026-12-02 (§7.3, §7.7): stage branches developed side by side in git worktrees, integrated one at a time, each measured on the console before its commit; since Wave 2 a console sitting is a chain of ROMs that runs unattended.
- **Content and features:** meshes from Blender loaded at run time and the mesh viewer (S4); Gouraud shading (S5); TMEM residency and CI4 textures (S6); sprite animation, its logic (S7a) and its renderer (S7b: animated billboards, textured particles); translucent materials, draw order and decals (S8); the sky panorama and colour grades (S9); LOD chains and animated point lights (S10); VI filter and gamma options (S11a); the Showcase (S15), the scene the game boots into since 2026-12-03 (the original demo is the Legacy scene).
- **Hygiene and layout:** S12a–S12c; the layout defects D37 (Wave 2: the render path's unnamed constants) and D47 (2026-12-04: the libraries' static data and the heap at fixed D-cache colours).
- **The engine as a product for developers** (§7.8, Waves 4–5): the game supplies its option table, sound bank, textures, presets and fonts; `EngineConfig`; `make GAME=<dir>` and the minimal example game built in CI; engine state that resets with each scene; the engine owns the pinned per-object draw loops; six documentation packages (WD1–WD6).

Wave 6 closes the phase: S11b (material effects on the CPU path, ✔ verified-hw 2026-12-04), S14a (this housekeeping) and S14 (the exit measurements, ✔ 2026-12-04), with Phase 4's Tiny3D spike T0 beside them (§7.7; go, §8.2). S13 (PGO) was dropped on 2026-12-04. **After Phase 3: Phase 4** (§8, approved by the owner 2026-12-04): Tiny3D as a second, optional render path, a Blender → Fast64 → glTF pipeline, the guide `RENDER_PATHS.md` and a second showcase, a large environment at 60 FPS.

**The benchmark reference** since 2026-12-02 is the Analogue 3D on 3Dos 1.7.0 with the **Unleashed+** overclock (D41): the S3b sitting showed that the same ROM needs 6–12 % less CPU and the RDP is much faster than in September's unrecorded mode, so the September CSVs were retired as comparison points and the baselines measured again ([BENCHMARKS.md](BENCHMARKS.md), "Re-baseline"). In that mode, on the last measured tree (S7b, 2026-12-04, `docs/benchmarks/2026-12-04-p3-s7b-all-bootbench-debug-a3d.csv`): 64 pillars (about 1,000 drawn triangles) at 60 FPS with 14.68 ms of CPU, 32 with 7.87 ms; about 9.0 µs per drawn flat triangle and 13.5–19 µs per smooth one; the Showcase at 60 FPS in all ten views of its tour with 8.0–11.1 ms of CPU.

**Environment numbers** (measured at Phase 0 unless dated; performance numbers are in [BENCHMARKS.md](BENCHMARKS.md)):

| Measurement | Value |
|---|---|
| Toolchain (Phase 0) | libdragon submodule `10f3bd43e` (preview, 2026-02-27) compiled by GCC 16.2.0 in `ghcr.io/dragonminded/libdragon:latest` |
| Toolchain (since Phase 2 S4b) | libdragon submodule `39d0d6096` (preview, 2026-09-15; still the head of `preview` on 2026-12-02), GCC 16.2, binutils 2.45, image `ghcr.io/dragonminded/libdragon:preview` |
| `libdragon init` (build libdragon into the container) | ~50 s (16 cores) |
| `libdragon make` | ~5 s warm |
| ROM (2026-09-23) | `engine-debug.z64` 360 KB, `engine.z64` 352 KB (was `hello_cube.z64` 344,064 B at Phase 0) |
| ROM (2026-12-02, Phase 3 S3b) | `engine-debug.z64` 688 KB, `engine.z64` 464 KB |
| ROM (2026-12-04, Phase 3 S7b) | `engine-debug.z64` 896 KB, `engine.z64` 640 KB; the minimal example game 432 KB (debug) / 384 KB (release). Static RAM in release (code, data, bss and the layout pads): 852 KB, the minimal game 588 KB, of a 1,024 KB budget (`tools/rom_budget.py`) |
| Full CI in a seeded worktree (2026-12-02) | 21 s (`tools/wt.sh <id> ci`, both ROMs, host tests, budgets, layout checks); 76 s on 2026-12-04 for the first run in a newly seeded worktree, which since Wave 5 also builds the minimal game |
| Upload (sc64deployer 2.20.2, SC64 firmware v2.20.2) | 0.2 s |
| Emulator | ares v148 (Homebrew Mode) |
| Console (since 2026-12-02) | Analogue 3D on 3Dos 1.7.0 with the **Unleashed+** overclock: the benchmark reference. September's runs used an earlier firmware and mode that were not recorded (D41) |

**Known-defect register** (the 2026-09 assessment, the Phase 1 findings and every defect found since, D1–D47). Status: `open`, `fixed` (with the commit or the stage), `mitigated` or `worked around`, or the stage that owns it. The status cells are records written as each stage ended; S14a (2026-12-04) added a closing note where a row had been left on "next" or "open". **Not closed on 2026-12-04:** D41 (one run in the console's original timing mode, on S14's list). Decided by the owner that day: D44 is closed as documented behaviour of the unfiltered mode (the owner confirmed the shift at the TV), and the libdragon findings (D18, D31, D46, the `GAMMA_CORRECT` bit, D44's cause, D42's validator rule) are not reported upstream but written up, each ready to be reported, in [LIBDRAGON_FINDINGS.md](LIBDRAGON_FINDINGS.md).

| # | Defect | Where (2026-09-23) | Status |
|---|---|---|---|
| D1 | Leak on Reset Scene: `texture_init()` re-loads slots 0–5 without freeing; `demo_cleanup` never calls `texture_cleanup()`. **Measured on the A3D: Reset Soak (S0) +134,880 B over 10 resets = 13.5 KB per reset** (P1.4 had estimated ~20 KB including a warm-up reset); the six sprites explain ~12 KB | `src/render/texture.c:17-26`, `src/scenes/demo_scene.c:1299-1324` | fixed S1 (Reset Soak ×10: 0 B) |
| D2 | Flat-color materials drawn with `TRIFMT_ZBUF_TEX`. Found by the RDP validator's first hardware run (~41,000 warnings, which also made the first debug build crawl) | `src/render/mesh.c` | **fixed** fad76ab |
| D3 | Lighting and back-face culling use one normal per face group (the group's first vertex) and the object-centre view direction: spheres shade wrong, near/large meshes cull wrong faces. Visible symptom: see D24 | `src/render/mesh.c:170-177, 243-265` | fixed S2 (flat groups: exact plane test; curved groups: per-triangle winding cull and lighting) |
| D4 | Texture upload happened before the group cull (wasted TMEM loads, `U:` over-reported) | `src/render/mesh.c` | **fixed** 907754d |
| D5 | `rdpq_mode_alphacompare(1)` is never cleared; state leaks to later groups/draws | `src/render/mesh.c:233-235` | fixed S2 (mode reset when alpha cutout changes) |
| D6 | `camera.dirty = true` forced every frame defeats the dirty flag (6 `sqrtf` + trig per frame) | `src/scenes/demo_scene.c:1000`, `benchmark_scene.c:336` | fixed S3 (camera rebuilds only when dirty or following; setters mark dirty) |
| D7 | HUD raycast and visible-object scan ran with the HUD hidden | `src/scenes/demo_scene.c` | **fixed** f4628e0 |
| D8 | Every `Mesh` mallocs full capacity (16,384 + 2,048 B) regardless of size | `src/render/mesh_build.c` (`mesh_add_vertex`, `mesh_add_triangle`) | fixed S4 (`mesh_finalize()`: exact-size block; demo heap −101 KB) |
| D9 | Screen size (320/240) and guard-band constants duplicated across the renderer | `main.c:21-23`, `mesh.c:127-130,337`, `floor.c:21-24,121`, `shadow.c:12-15,90,166`, `particle.c:54-57,431`, `atmosphere.c:309-346`, `camera.c:164`, `scene.c:244`, `benchmark_scene.c:419` | fixed S6.1: `src/engine/engine_config.h` (verified-hw 2026-09-24) |
| D10 | Menu option strings live in `main.c`, their meanings in `demo_scene.c`, coupled by raw index with no bounds checks | `src/main.c:34-158`, `src/scenes/demo_scene.c:250-365` | **fixed S8 (verified-hw 2026-09-24):** `src/ui/settings.c/h`: each option's label, choices, default and values in one table (static asserts on every choice/value pair and tab size, `SettingId` instead of raw indices, typed accessors); `main.c` calls `settings_init()`; the demo lost its index macros, lookup tables and caches; host `test_settings.c` |
| D11 | `PhysicsWorld` is a demo static; `SceneObject.collider_handle` never used (demo keeps `obj_colliders[]`); scene texture manager unused | `src/scenes/demo_scene.c`, `src/scene/scene.c` | textures fixed S1; **fixed S7 (verified-hw 2026-09-24):** `Scene.physics`, objects own a collider and a body (`scene_object_set_collider/_body()`, removed with the object), `scene_update()` steps physics and syncs bodies → objects → colliders (`src/scene/scene_objects.c`, host-tested) |
| D12 | Three input paths: action layer, raw joypad in `menu.c`, raw START/shortcut/abort reads | `src/ui/menu.c` (`menu_update`), `demo_scene.c` (Start handling in `demo_update`), `debug_menu.c` (D-Up/D-Down shortcuts), `benchmark_scene.c` (abort) | **fixed S9 (verified-hw 2026-09-25):** one path. The engine polls (`input_poll`), every reader asks actions: menus and the dialog through the engine's modal UI context (`menu_update` / `textbox_update` take a `UiInput`), the shortcuts through the debug context below every game context, the benchmark's abort through its own context |
| D13 | `ParticleBlendMode` declared and set but the renderer hardcodes additive (point spawn already works implicitly) | `src/render/particle.c:341-346` | **fixed S10 (verified-hw 2026-09-25):** `particle_draw()` draws the alpha-blended emitters (`RDPQ_BLENDER_MULTIPLY`), then the additive ones, one blender change per frame; the demo's smoke is alpha-blended. Point spawn (`PARTICLE_SPAWN_POINT`) works and is documented in PARTICLES.md |
| D14 | Projected shadows transform every vertex twice per triangle with no culling (+16.6 ms for 16 casters); particle→emitter lookup is O(particles × emitters); the sky repaints the cleared framebuffer; collision queries scan all 64 slots | `shadow.c:114-191`, `particle.c:248-259`, `scene.c:63` + `atmosphere.c:307-347`, `collision.c:32,473,510,538` | fixed S3 (projected shadows −69 % of pass cost, particles −34 % at 128, sky replaces the clear, collision scans bounded by `CollisionWorld.high`) |
| D15 | Makefile had no `all:`, no `.d` includes, hand-listed `OBJS` | `Makefile` | **fixed** 642135c |
| D16 | Physics (Feature 9) only verified in ares | — | **fixed S11 (verified-hw 2026-09-25):** host tests at dt = 1/60, 1/30 and the NTSC frame times (at rest in 2.23 s, no tunnelling, steps follow the display's time); on the A3D the ball rests in 2.22–2.23 s at 60 and at 30 FPS (`BALL` rows). Found D39 |
| D17 | Committed generated `filesystem/` assets (a version-2 `.wav64` asserted `invalid version` at boot) | `.gitignore` | **fixed** d0d5bc0 |
| D18 | **Frame-overrun flicker on the Analogue 3D.** Frames over 16.7 ms (debug build + RDP validator + menu open) flicker in the lower screen area on the A3D (HDMI, 60 Hz 4K TV); ares shows only the FPS drop; the release ROM does not flicker. P1.3 measured the trigger: with the validator on, `menu_draw` peaks at 6–9 ms (text costs ~4× more under the validator). Mitigated by the validator being off at boot. **S0 Overload result: frame overruns alone do not flicker** (validator on or off, down to 26 FPS), so the flicker needs the menu on screen during an overrun: the menu drawing path (translucent background triangles, text) is the suspect | `src/main.c` frame loop, `src/ui/menu.c`, `src/ui/text.c` | S5.1: the cached menu removes the per-frame menu text; with the validator on the flicker no longer shows (A3D, 2026-09-24), but change frames and the validator's own cost still overrun 16.7 ms → S6. **Root-caused S6.4 (2026-09-24): libdragon, not the engine.** `rdpq_debug` validates each RDP buffer inside the RSP/RDP interrupt handlers with interrupts disabled (`__rdpq_trace_fetch` → `__rdpq_trace_flush`, "FIXME: remove this", unchanged in upstream preview), so on command-heavy frames the vblank interrupt runs up to ~400 half-lines late and the framebuffer flip lands mid-picture: a tear in the lower screen, visible when the picture changes. A Bench = UI boot run with the validator (`make BENCH=1 BENCH_VALIDATOR=1`) reproduced it: 906–952 libdragon `VI WARNING` lines and 0–46 torn flips per 240 frames; no run without the validator has logged a late vblank. S5.1 only hid it (fewer commands per buffer). ares has the late interrupts but draws no tear. Resolution: the validator is a debug tool, so tearing while RDP Check is on is expected and documented (DEBUGGING.md); the engine now counts torn flips (Frame page, `FTP`, `BENCH_PRESENT`). A libdragon report or a local patch (validate outside the interrupt) is optional, the user's call. **Status (2026-12-04): root-caused and mitigated (documented, counted); upstream report: the owner's call** (no report recorded) **Status (2026-12-04): root-caused, libdragon's; not reported upstream (the owner's decision): written up in [LIBDRAGON_FINDINGS.md](LIBDRAGON_FINDINGS.md), finding 1** |
| D19 | **Loop pacing jitter.** Under triple buffering the loop is paced by framebuffer availability, not vsync: at a steady 60 FPS iterations alternate ~12.5 / ~21 ms (P1.5). `dt` inherits it (possible micro-stutter) | `src/main.c:189-192, 250` | fixed S6.2: dt from `display_get_delta_time()`; presented frames measured by a vblank handler: 256/256 frames on screen for exactly 1 vblank in the demo while the loop still ranged 12.4–20.9 ms (verified-hw 2026-09-24) |
| D20 | The runtime physics ball never gets a shadow and is never selectable: `selectable_object_count` is snapshotted before billboards and the ball are added, and the shadow loop is bounded by it | `src/scenes/demo_scene.c` (`selectable_object_count` set in `demo_init`; shadow loop in `demo_draw`) | **fixed S7 (verified-hw 2026-09-24):** `SceneObject.flags` (`SCENE_OBJ_CASTS_SHADOW`, `SCENE_OBJ_SELECTABLE`) drive the shadow pass and selection (`scene_find_object()`); the ball casts a shadow and can be selected and held |
| D21 | `texture_init()` resets `slot_count` to 6; if billboard slots were loaded first, `texture_upload` would assert | `src/render/texture.c:17-29` | fixed S1 |
| D22 | `assets/grass_tex.png` is unused but still packed into the ROM (2.9 KB) | `Makefile` wildcard, `assets/` | fixed S12 (removed; a stale generated `filesystem/grass_tex.sprite` goes with `libdragon make clean`) |
| D23 | The demo re-applies point lights, control bindings, background colour and Environ item states every frame instead of on change | `src/scenes/demo_scene.c:1047-1135` | fixed S3 (point lights, torches, bindings, Environ disabled states on change; the background colour is still a per-frame 4-byte assignment by design) |
| D24 | Spheres vanish when seen from their −Z side, which in the demo is usually a view with the pillars or cube in front, so it looks like a Z-buffer fault. Cause is D3: every latitude-band group of the UV sphere starts at longitude 0 (+Z), so the group back-face test culls almost the whole sphere. Reported on the A3D 2026-09-23 | `src/render/mesh.c:243-265`, `src/render/mesh_defs.c:279-365` | fixed S2 (A3D 2026-09-23) |
| D25 | Render-loop speed depends on code placement. The VR4300 I-cache is 16 KB and direct-mapped: the first S2 triangle loop shared all 46 cache lines of `rdpq_triangle_rsp`, costing ~1,100 cycles per triangle (+38 % CPU in a same-ROM A/B), and unrelated edits moved benchmark CPU by ~6 % between builds. libdragon's `-ftrivial-auto-var-init=pattern` also memset the triangle scratch arrays on every triangle | `Makefile`, `src/engine/hot_text.ld`, `src/render/*.c` | fixed S2 (hot-text block, `tools/hot_text.py` in CI, `ENGINE_NOINIT`); S3: texture uploads run ~7 KB of libdragon code between face groups and cannot be pinned (the mesh phase would need ~17 KB), so `mesh_draw` skips repeat uploads (Textures bench −22 %) and the checker follows callees transitively; S7.1 (D35): the per-object loops around the drawing functions and libdragon's command-buffer switch (every ~20–30 triangles, not a rare path) are pinned and checked too |
| D26 | Data layout moves render timings by up to ~9 %: identical `mesh_draw` code on two copies of the same pillar data differed by 9 % in one ROM (Mesh A/B), most likely 8 KB direct-mapped D-cache aliasing between vertex data and stack scratch | `src/render/mesh.c`, mesh heap allocations | characterised S4 (Bench = Layout): geometry or `Mesh` structs on the render stack's D-cache sets (≈0x1880–0x1CF0) cost 4–8.5 %; S7.1: `mesh_draw` no longer reads the `Mesh` struct per triangle, and with everything else pinned the heap's vertex data is the main layout effect left (~2 % on mesh steps between a plain and a `LAYOUT_PAD=448` build: the pillar's vertices on the pinned camera copy's lines); mitigation → P3.1 (vertex cache: the triangle loop reads one static vertex buffer at a known colour). S9 (2026-09-25): +4 KB of static data moved the heap by 38 KB and the pillar's vertices onto the mesh phase's stack lines and the pinned rspq/rdpq state (colour 0x1BB0–0x21F0): `mesh_tris` +13 %, Bench = All 20 steps +8–11 %, objects 32 60 → 56 FPS → S9.1 places mesh geometry blocks by D-cache colour. **Geometry fixed S9.1 (verified-hw 2026-09-25):** `mesh_finalize()` puts each block at a fixed colour in a window (0x0520–0x0F1F) clear of the render stack and the pinned data, and `hot_data.py` checks the window in CI; mesh steps back to +2.3–3.1 % of S8 (S9: +8–11 %). A `LAYOUT_PAD=448` build still differs by 1–2.5 % on mesh steps and ~6 % on textures: `Mesh` structs (face groups and materials, read per group) and per-object data are placed by their owners → Phase 3 S3 (vertex cache: the triangle loop no longer reads mesh data per corner) and S12. **Phase 3 S3a (verified-hw 2026-09-25):** the vertex cache took the vertex data off the triangle loop, but a `LAYOUT_PAD=448` build still costs ~14 µs more per pillar (objects 32–64 +5–6 %): the pillar's `Mesh` struct and its face groups, read once per group, moved from 0x167C–0x185C onto the per-triangle stack frames (0x1940–0x1C60) → S3b places the face groups and materials with the geometry. **Fixed S3b (verified-hw 2026-12-02):** `mesh_finalize()` writes a draw header, the face groups and the materials at the start of the geometry block, and drawing reads only `mesh->draw`. `LAYOUT_PAD=448` against plain, same sitting: S3a +4.0 to +7.0 % on objects (+8.0 % lights 4), S3b +0.5 to +0.8 % (+0.4 %). What remains is per-object data placed by its owner (the benchmark's instance tables, a scene's `ObjectData`), below 1 % → S12c. *(Note, S14a 2026-12-04: S12c's record (§7.3) does not take this remainder up. The tables it named were pinned elsewhere: the benchmark's per-object table at colour 0x0920 in S12a, the same block for the Showcase in S15, and since Wave 5 WC8 the engine's instance tables (`render/instance.h`) are that block. An array of `Scene.objects` stays where its scene puts it (RENDERING.md, "Drawing many objects"). Plain against `LAYOUT_PAD=448` has stayed inside the ±2 % gate on the mesh steps in every padded twin measured since Wave 2 (BENCHMARKS.md).)* |
| D27 | At boot the scene keeps `lighting_init()`'s ambient (0.15) while the Lighting tab shows Ambient 20 % (0.20): the demo applies menu values only on change and its lighting caches start at the menu defaults, so the menu and the scene disagree until a Lighting item changes | `src/scenes/demo_scene.c` (`last_*` lighting caches, `demo_init`) | **fixed S8 (verified-hw 2026-09-24):** `settings_invalidate()` in `demo_init()` makes the next update apply every option, so the scene matches the menu after boot and after every reset; an atmosphere preset owns sun colour, brightness and ambient (greyed out on the Lighting tab) instead of whichever changed last |
| D28 | Intermittent RSP crash: `rspq_highpri_sync` wait loop times out (status 0x3403) — the RSP sleeps at its idle `break` with HIGHPRI_RUNNING still set. A race between the audio mixer's high-priority work and a low-priority buffer switch in the pinned libdragon; seen twice (P1 validator toggle; S4 after Reset Soak + menu). Fixed upstream in `7c57c409d` (2026-08-23), which needs the rspq rework `cd9d88c64` | `libdragon/src/rspq/rspq.c` (`rspq_next_buffer`) | fixed in S4b.1 (libdragon `39d0d6096` includes `7c57c409d`); verified on the S4b.2 build: no RSP crash in ~40 minutes across several boots (Reset Soak ×4, Menu Sweep, Bench = All, Bench = Audio ×3) |
| D29 | Audio mixing waited behind the frame's RSP work. `snd_update()` ran after `rdpq_detach_show()`, and each mixed buffer is a high-priority RSP job the CPU waits for; there the RSP is still busy with the frame just queued. With music the demo's `audio` slot averaged 2.7 ms (10.2 ms peak) after the libdragon upgrade, which also raised the buffer rate (25 → about 43 per second: seven 512-sample buffers at 22,050 Hz; "50" in the S4b notes was libdragon's nominal rate); Bench = Audio: 2.07 ms per frame, p99 21.5 ms, 1 % low 46 FPS | `src/main.c` frame loop, `src/audio/audio.c` | fixed S4b.2 (mixing right after `display_get()`: 0.48 ms per frame with music, 1 % low 57 FPS; the poll point stays selectable for Bench = Audio) |
| D30 | A sound faster than the mixer's output rate asserted `frequency … exceeds configured limit` when it started. Each channel is limited to the output rate (22,050 Hz) unless raised, and release builds don't check. Opus is always 48 kHz, so the first Opus benchmark stopped at its first Opus step. A 44.1 kHz WAV would have failed the same way, and the old module had the same gap | `src/audio/audio.c` (`snd_init`) | fixed S4b.2 (`snd_init()` reads every sound's rate at boot and raises each channel group's limit to its fastest sound) |
| D31 | libdragon: a channel whose sample ring last served Opus or ULC asserts `samplebuffer too small` when it starts a waveform with another sample unit, such as VADPCM. `mixer_ch_play` resizes the reused ring with the old codec's append margin: `samplebuffer_set_unit_bytes` runs before `samplebuffer_set_waveform` updates `append_units`. Found in ares when the demo's VADPCM track followed the Opus benchmark step on one channel | `libdragon/src/audio/mixer.c` (`mixer_ch_play`) | worked around S4b.2 (a music slot gets a fresh ring whenever a different track starts; effects share one encoding); not yet reported upstream. **Status (2026-12-04): worked around; not reported upstream (the owner's decision): written up in [LIBDRAGON_FINDINGS.md](LIBDRAGON_FINDINGS.md), finding 2** |
| D32 | In a boot-to-benchmark run (`BENCH=1`) on the A3D, step 0 ran ~40 % slower on both CPU and RDP, with the mixer at 4.1 ms instead of 0.09. That step is the first ~5 s after reset; every later step was normal. Cause unknown | boot sequence, `src/main.c` | root-caused and mitigated S6.2 (2026-09-24): measured with constant content (boot-to-benchmark holding the empty scene, `BOOT` rows per second), for ~7.5 s after **every** reset the same work costs ~35 % more CPU, ~47 % more RDP time and ~25 % more audio mixing, then drops to normal within one second. The demo boot shows the same window (s 1–7). Code and content are constant across the step, and ares shows nothing: the A3D or the cart after reset, not the engine. The 4.1 ms mixer spike is gone. Mitigation: boot-to-benchmark runs settle 15 s before step 0 (`BENCH_SETTLE` rows); take no A3D measurement in the first 10 s after reset |
| D33 | S5.1 Bench = All: particles 64–128 +11 to +14 % CPU (`draw`, the particle renderer) and textures 2 +7.8 % (`mesh_light`), in code the stage did not touch. Most likely data layout (static data +11 KB moved every static array; the 128-particle pool spans most of the D-cache); ~0.1 ms is the profiler, on in this run and off in the S4b.2 reference | `src/render/particle_draw.c`, bss layout | S5.2: textures back to −7..−13 % (layout), particles still +11..16 % with the pool clear of the stack sets and the particle update also +10 % (pure CPU): code placement suspected → same-ROM A/B, scheduled in S6 (decided 2026-09-24). S6.1: back to +3–5 % vs S4b.2 with the profiler on (~0.1 ms of it), no particle code changed: layout. A/B in S6.3. **Fixed S6.3 (verified-hw 2026-09-24):** `tools/hot_data.py` showed the particle pool on 47 of the particle loop's stack lines in every build; pinned (`src/engine/hot_data.ld`), particles are 3.5–5.5 % faster than S4b.2 |
| D34 | libdragon's command-queue write pointer (`rspq_cur_pointer` / `rspq_cur_sentinel`, read and written by every rdpq command) lives in static data after all code, so it slides through the 8 KB D-cache when code grows. In one build it sat at set 0x1750, just below the render stack's hot sets (≈0x1880–0x1CF0, D26); 448 bytes of unrelated code (the D32 settle) moved it to 0x1920, onto them: `mesh_tris` +14 %, every mesh-heavy Bench step +7..12 %, RDP unchanged (about 117 extra cycles per triangle) | libdragon `.bss`, `n64.ld` data placement | found S6.2 (2026-09-24, two boot-to-benchmark builds compared with `BENCH_LAYOUT` and `nm`) **fixed S6.3 (verified-hw 2026-09-24):** `src/engine/hot_data.ld` pins the render path's static data (libdragon's rspq/rdpq state, triangle formats, fog, profiler and stats counters, particle pool, shadow scratch, floor grid) to fixed colours away from the stack; `tools/hot_data.py` checks it in CI; with `make LAYOUT_PAD=448` (the D34 shift) Bench = All agrees within ±0.5 % (±1.7 % at the budget edge), where it moved 7–12 % before |
| D35 | The draw path still reads unpinned data whose D-cache colour moves when static data changes size, and runs an unpinned per-object loop. S7 grew `SceneObject` by 16 bytes: `Scene.camera` and `Scene.lighting` (read by `mesh_draw` per object and per face group, through pointers) moved onto the render stack's hot sets, the pillar's `Mesh` (re-read every triangle for the group's index range and the index/vertex pointers) onto the pinned rdpq state, and `bench_draw` onto 36 of the mesh phase's I-cache lines. Bench = All: +21.6 µs per object, +3.7 µs per object per point light, objects 32 60 → 56.8 FPS. `hot_data.py` checks only data the phases name, `hot_text.py` only the phases' callees, and S6.3's `LAYOUT_PAD` check shifted code, never static data | `src/scene/scene.h` (`Scene` layout), `src/render/mesh.c`, `src/scenes/benchmark_scene.c`, `tools/hot_data.py`, `tools/hot_text.py` | found S7 (2026-09-24); **fixed S7.1 (verified-hw 2026-09-24):** the camera and lighting the renderers read are per-frame copies at a pinned colour (`scene_view_camera()` / `scene_view_light()`), `mesh_draw` keeps its per-triangle values in locals, the per-object loops (`ENGINE_HOT_LOOP` / `ENGINE_HOT_HEAD`) and libdragon's command-buffer switch are pinned and checked, `hot_data.py` follows `REACHED` data, and `LAYOUT_PAD` now moves all unpinned code and data. Bench = All: 0 regressions vs S6.3 in both layouts; a `LAYOUT_PAD=448` build agrees within ±1 % on particles and the per-triangle work, ~2 % on mesh steps (heap vertex data, D26) |
| D36 | The presented-frame tracking (S6.2) and the torn-flip check (S6.4) saw each flip one vblank late. The engine's vblank handler read the hardware `VI_ORIGIN`, which libdragon writes only after every vblank handler has run (`vi_show()` updates its register copy). The vblanks-per-frame counts were right (every frame shifted alike), but the torn half-line was the next interrupt's, and S9's lag metric read 3 vblanks where 2 was true, and low-latency pacing ran at 30 FPS, in the first ares runs | `src/engine/engine.c` (`on_vblank`) | found and **fixed S9 (verified-hw 2026-09-25):** the handler reads `vi_read(VI_ORIGIN)`, the framebuffer about to be scanned |
| D37 | Since S9 the particle renderer costs 23.6 µs per particle instead of 20.8–21.5 (S6.3–S8), +13 %; 21.8 µs in a `LAYOUT_PAD=448` build. Every function and variable of the particle phase is pinned, and `hot_text.py` / `hot_data.py` report the same placement as in S8, so the cost follows something the tools don't track. Candidates: interrupt handlers (S9's input core added vblank and SI work), the cold wait path of libdragon's buffer switch (`acct_switch`, `__rsp_check_assert`), and RDRAM placement of the heap (command buffers, framebuffers). Bench = All particles 64–128 +7–9 % vs S8 | `src/render/particle_draw.c`, `mesh_draw`, interrupt handlers, heap | found S9.1 (2026-09-25). S10: libdragon accounts no interrupt time on hardware, but its RSP-wait time (`rsp_wait`) is a constant ~0.3 ms per frame in the particle steps, so the per-particle cost is CPU work. S10 also moved the mesh steps +3–5 % (`mesh_tris` +7 %, ~116 cycles per triangle) while the mesh phase's code shifted uniformly by 160 bytes and its data, geometry and stack colours stayed put. Left: RDRAM placement of the heap (libdragon's command buffers, written uncached for every primitive; framebuffers and Z-buffer) and the interrupt entry code. S12 (Phase 2) logs those addresses in `BENCH_LAYOUT` → Phase 3 S1 (`HEAP_PAD` probe). **S1: not RDRAM placement.** Moving the whole heap 1 MB with identical code left every step within ±0.2 % CPU and every per-primitive slot within ±0.5 % (the noise of the same build booted twice). Against S13, S1 moved `mesh_tris` −6 % with the heap at the same addresses and `mesh_draw` compiled to the same code plus a debug branch. Left: code placement the cache tools don't model, first the interrupt handlers that run while a phase draws → Phase 3 S12. **Fixed Phase 3 Wave 2 (2026-12-02).** Root cause: the render path's unnamed float constants. The compiler keeps each file's constants in that file's `.sdata` block, loaded `$gp`-relative, without symbols; libdragon's `rdpq_triangle_rsp` reads nine per triangle, and wherever they shared D-cache lines with the pinned triangle formats a drawn triangle cost 10.1 µs instead of 9.0. Found with unattended pad sweeps (code position: no effect; `.sdata` position: 8.98–10.15 µs); `hot_data.ld` now pins those blocks at colours 0x1C00 and 0x1E40, `hot_data.py` checks unnamed constants, and five differently padded builds measure 8.98 µs each (HARDWARE.md, BENCHMARKS.md "Phase 3 · Wave 2 tooling") |
| D38 | Near and over the frame budget the audio mix waits for the RSP. At 32 pillars the `audio` slot is 0.1–0.6 ms or 2.2–3.2 ms depending on the build (the step sits at the 60 FPS edge: S7, S9 and S9.1 run at 56–59.7 FPS), 6 ms at 48 pillars and 10 ms at 64 in every build since S6 (25–30 % of the frame), and 2.3–4.2 ms in Bench = Latency's +4 and +8 ms steps. `mixer_poll()` waits for a high-priority RSP job, and the RSP switches to the high-priority queue only between two commands (`RSPQ_Loop`), not while it spins in rdpq's wait for an idle RDP (every frame's `rdpq_clear_z()` runs on the RSP behind an `rdpq_fence()`) or for RDP buffer space | `src/audio/audio.c`, `src/scene/scene.c` (`rdpq_clear_z`), libdragon `rspq` / `rdpq` | found S9.1 (2026-09-25). S10 measured the CPU's RSP waits: 4.0 ms per frame at 32 pillars and 7.2 at 48, of which 3.1 and 6.4 ms in the audio mix and ~0.9 ms at full command buffers (lighter steps: ~60 µs). Next: SP/DP status when the mix starts. Candidates: clear Z with an RDP fill (no fence), mix where the RSP is idle, fewer and larger audio buffers → Phase 3 S2, which also tries libdragon's non-blocking `mixer_try_play()` (the wait tracks the previous frame's RDP time, not only the fence). **Fixed in Phase 3 S2a (2026-09-25).** Cause: after each frame's `SYNC_FULL` libdragon's RSP sends nothing until the RDP has finished that frame (an RDP hardware-bug workaround), and the CPU can run only 2 KB ahead of the RSP, so the first RSP-bound call of the next frame waited for the RDP: the mix, or with an asynchronous mix the triangle submission. Fix: the frame queue (the frame recorded into rspq queues, submitted whole) and the asynchronous mix. `rsp_wait` 0 in every Bench = All step; 48 pillars 40.6 → 60 FPS |
| D39 | A body resting on the ground flipped `grounded` every physics step. Each step's gravity (~16 units/s) came back as a 0.7 × 16 = 11.2 units/s bounce, above the 10 units/s rest threshold. At 60 FPS `physics_body_is_grounded()` was false on every other frame; at 30 FPS (two steps per frame) it was false on every frame the game saw, so a jump gated on it (PHYSICS.md's own example) would miss inputs. Invisible in the demo: the ball stays on the surface, and bounce sounds need 60 units/s | `src/physics/physics.c` (`physics_step`) | found and **fixed S11 (verified-hw 2026-09-25):** an impact slower than two steps of gravity is a resting contact (the normal velocity stops, `grounded` set); host tests check the flag stays set at 60 and 30 FPS and at the NTSC frame times |
| D40 | A menu tab whose items are all disabled would leave the cursor at -1: `find_next_enabled()` returns its start (-1) when no item is enabled, and `menu_change_value()` / `menu_switch_tab()` then read `items[-1]`. No tab reaches it today | `src/ui/menu.c` | found S12 (doc audit); **fixed Phase 3 S12b** (2026-12-02): a tab without an enabled item has no cursor (`MENU_NO_CURSOR`), moving and value changes do nothing there, the view lights no row and reads its rows from a clamped scroll offset; host tests that fail on the old code |
| D41 | Benchmark results depend on the console's firmware and timing mode, and neither was recorded: on 2026-12-02 the ROM measured on 2026-09-26 needed 6–12 % less CPU on every step with geometry (libdragon's triangle submission 6.56 → 5.13 µs per triangle), and the RDP was 4–40 % faster (empty frame 0.70 → 0.42 ms), under 3Dos 1.7.0 with the Unleashed+ overclock. Work inside the CPU caches is unchanged; layout penalties (D26) are the same in microseconds | the Analogue 3D's settings; every `docs/benchmarks/2026-09-*.csv` | found Phase 3 S3b. **Mitigated:** Unleashed+ on 3Dos 1.7.0 is the reference; every BENCHMARKS section names firmware and mode; a result is compared only with a run of the same sitting (the anchor ROM, §7.7); the Phase 3 start reference was measured again (`2026-12-02-p3-start-p2s13-...`). Open: one run in the console's original-timing mode at the phase exit, to keep a figure for stock hardware. **Status (2026-12-04): mitigated; the open run is on S14's list** (§7.6, "What S14 has to measure and decide"): Bench = All of the exit build with the console in its original timing mode (the overclock off), recorded as a figure for stock hardware, not as a comparison point **Closed 2026-12-04 (S14):** the run with the overclock off is recorded (§7.6 "Measured at the exit"; `2026-12-04-p3-exit-stock-*`): +44–65 % CPU, the RDP 1.7–2.8 times the time, 64 pillars 30 FPS |
| D42 | With the RDP validator on, Bench = UI step 50 (the dialog box revealing its text) reports 9 errors "draw primitive accesses texel … outside of the tile in COPY mode": the text box's 1-row reveal blit. Present before S12b (identical on its base); nothing visible on the A3D | `src/ui/textbox.c`, `ui_layer_draw_part` (`src/ui/ui_layer.c`) | found Phase 3 S12b (stage agent, ares) **fixed Phase 3 S12c (verified-hw 2026-12-03):** the validator misreads a one-row last strip of a copy-mode blit (the RDP reads the right row); UiLayer blits are split so that none is sent (`ui_blit.c`, host-tested); Bench = UI under the validator 9 errors → 0 |
| D43 | `scene_cleanup()` frees a scene's textures before the frames still in flight have run: on a fade switch `engine_frame_queue_release()` comes after the texture frees, and a soft reset does not wait at all, so `scene_init()` can reuse the memory while a queued frame still reads texels from it. No fault seen (the frames are usually done); the mesh viewer waits before it frees its own slots | `src/scene/scene.c` (`scene_cleanup`, the switch in `scene_manager_update`) | found Phase 3 S4 (review of S4b) **fixed Phase 3 S12c (verified-hw 2026-12-03):** a texture slot hands its sprite to `engine_call_after_rdp()` on free or replace, one mechanism for every path and no wait; debug builds poison freed sprites and count early frees (`SCENE` rows: `tex_early` 0 on the console) |
| D44 | With Settings → VI Filter = Off the whole picture sits about one pixel further sideways than in the filtered modes (seen by the owner on the Analogue 3D, HDMI; the log shows X_SCALE 0x201 in that mode, libdragon's workaround for a VI bug at 320 pixels without resampling, against 0x200 otherwise). Not yet known whether the shift is that workaround, the VI's behaviour without resampling, or the Analogue 3D's scaler | libdragon `src/display.c` (the 320-px workaround), `src/engine/display_opts.c` | found Phase 3 S11a (owner, at the TV, 2026-12-03) **explained Phase 3 S12c (2026-12-03), no fix:** point sampling at libdragon's X_SCALE 0x201 puts pixels left of x ≈ 256 half an output dot right of the filtered modes and pixels right of it half a dot left; H_VIDEO moves whole dots and libdragon rewrites X_SCALE every vblank (DISPLAY.md). The owner's check at the TV (direction and size) is open. **Status (2026-12-04): explained, no fix; open: the owner's check at the TV.** What it is: in the mesh viewer, a photo of the HUD's bottom line with VI Filter = Bilinear and another with Off; the model predicts the left word a quarter of a letter stroke (half a dot) to the right and the right word a quarter stroke to the left. Opposite directions confirm the model (inherent to Off at 320 pixels); the same direction, or a whole pixel, points at the Analogue 3D's scaler instead (the steps: [DISPLAY.md](DISPLAY.md#off-and-the-pictures-position-d44)). It needs someone at the TV; nothing in a console chain can show it, because pictures sent from the console are taken before the VI **Closed 2026-12-04, documented, no fix:** the owner confirmed at the TV that the pixels shift when the VI filter is off. Direction and size on each side of the seam were not measured there, so whether the Analogue 3D's scaler adds to the VI's half dot stays unknown; the two-photo check stays in DISPLAY.md for whoever needs it. The cause is libdragon's `X_SCALE` workaround: [LIBDRAGON_FINDINGS.md](LIBDRAGON_FINDINGS.md), finding 5 |
| D45 | Specular highlights are computed for the wrong side: the Blinn-Phong half vector is built as `direction + view_dir`, and `Camera.view_dir` points from the camera to its target, away from the viewer. A face turned to the camera gets no highlight; highlights fall mostly on faces turned away (often culled), and the floor's specular varies with camera pitch. Present since v1 | `src/render/lighting.c:79-83`, `:185`; `src/render/camera.c:352-354` | found 2026-12-03 (documentation agent writing LIGHTING.md; confirmed by the reviewer and the orchestrator) **fixed 2026-12-03 (verified-hw):** the half vector is the direction to the sun minus the view direction; a host test pins the side; Bench = All and Shade 0 regressions, the pinned layout unchanged; the golden RDP file re-baselined (3 fogged steps of 24 differ, as they must); before/after pictures from the console in BENCHMARKS.md "D45" |
| D46 | An Opus-encoded sound effect that overlaps itself on two voices asserts in libdragon's decoder ("opus decode error: invalid argument", inside `mixer_try_play`): libdragon reads an Opus `.wav64` as one stream through its single open file and seeks only when a play starts; VADPCM, raw and ULC read by position. The demo's effects are VADPCM | libdragon `src/audio/wav64_opus.c:106-131`; `src/audio/audio.c` (a guard would need the codec, which libdragon's stable API does not expose) | found Wave 5 WC2 (2026-12-03, a bank-switch probe in ares) → documented (AUDIO.md: effects in VADPCM, Opus for music); an upstream report is the owner's call, with D18 and D31. **Status (2026-12-04): worked around (effects stay VADPCM, documented); not reported upstream (the owner's decision): written up in [LIBDRAGON_FINDINGS.md](LIBDRAGON_FINDINGS.md), finding 3** |
| D47 | Unpinned static data of the libraries and the heap had no fixed D-cache colour: libdragon's `.data` and `.bss` were linked after the engine's and the game's, the heap after all of it, so any stage that added data moved them. S7b's 3.3 KB of `.data` and 3.9 KB of `.bss` put libdragon's built-in font (read per glyph), its font table and its paragraph builder on the colours of the frame loop's stack: every Bench = All step +0.13–0.17 ms (the benchmark HUD +83–150 µs, the update +24–38 µs) with no new code running; `LAYOUT_PAD=448` twins cannot show a shift of that size | `src/engine/hot_data.ld`, `src/engine/engine_ld.awk`, `tools/hot_data.py` | found in the S7b console run 2026-12-03 (the stage's developer traced it in ares with pads that restore the colours, confirmed on the console with three probe ROMs) → **fixed 2026-12-04 (verified-hw):** the libraries' `.data` and `.bss` come first, each from a fixed colour, and the heap starts at a fixed colour; `hot_data.py` checks the three anchors and that the text data stays off the stack's colours; the anchored tree measures as the anchor did (HUD within 4 µs), S7b on it within 0.05 ms on every step; +17.9 KB of static RAM (BENCHMARKS.md "D47") |

## 3. Phase overview

| Phase | Name | Status | Exit criterion |
|---|---|---|---|
| 0 | Environment re-establishment & baseline (Windows 11) | ✔ **complete** 2026-09-12 (d0d5bc0) | ROM builds via Docker on Windows, boots in ares and on the Analogue 3D, `debugf` visible on both channels, baseline recorded, `docs/SETUP.md` reproducible from a clean machine |
| 1 | Developer tooling & benchmarking foundation | ✔ **complete** 2026-09-23 (642135c..b6fba17); CI green on GitHub Actions from the first push | Overlay pages (stats, profiler, memory, frame time, RSP), benchmark scene + CSV + baseline table, debug/release variants, CI green, DEBUGGING / PROFILING / BENCHMARKS / HARDWARE docs |
| 2 | Engine hardening | ✔ **complete** 2026-09-25 (4077c46..S13): every benchmark step 7–55 % less CPU, quiet view −41..−49 %, 0 B per reset, one input path, physics verified-hw; total heap −47 KB of the −90 KB target (UI text caches, §6.3) | Defect register closed (except items explicitly deferred), 0 B heap growth over 10 resets, heap −90 KB, demo CPU −15 %, menu frames within budget, one input path, `demo_scene.c` no longer owns menu semantics, physics verified-hw (§6.3) |
| 3 | Graphics features independent of Tiny3D | ✔ **complete** 2026-12-04 — §7 (stages S0–S15 in parallel waves, §7.3, §7.7; the stage log in §7.9): every stage verified-hw, 2026-09-25 to 2026-12-04, the exit S14 measured in one sitting against the start build (no step slower, 64 pillars 34.4 → 60 FPS), with the engine/game boundary of §7.8 (Wave 5), D47 and S7b; S13 dropped | §7.6: the 32- and 48-pillar targets, the audio wait, the Blender → engine workflow verified on the A3D, every stage verified-hw with its metric, no step more than 5 % slower than the Phase 3 start, heap inside its declared budget |
| 4 | Milestone 1: Tiny3D as a second render path, the glTF pipeline, the environment showcase | planned 2026-12-04 (§8); its spike T0 passed on the console the same day (go, §8.2); opens when Phase 3 closes (Wave 6) | §8: 64 pillars on the Tiny3D path for at most a quarter of the CPU path's CPU time in one ROM; CPU work, RSP span and RDP busy each ≤ 80 % of the frame with 0 late frames and 0 audio gaps; a Blender → Fast64 → glTF → ROM pipeline built in CI; a large environment at 60 FPS in every view of its tour; a game without Tiny3D unchanged |
| 5 | Milestone 2: animation & characters (F17–21) | planned | Stick-controlled animated character, entity pattern, FFT grid track |
| 6 | Milestone 3: game framework | planned | Souls-like 1v1 arena, FFT battle loop, save/load, AI |

**Why this order.** Phase 0 isolates environment faults by building with the unchanged Makefile. Phase 1 comes before engine or graphics work because every later phase is judged by numbers (Tiny3D's value is "objects per frame at 60 FPS", hardening's value is "ms saved and KB freed") and because the RDP validator in debug builds turns "works in ares, hangs on hardware" from a mystery into a log line. Phase 2 removes debt before it is copied into a second render path. Phase 3 takes the features that are valuable on the CPU path, which stays the engine's default when Tiny3D arrives as a second, optional path (§8.1), and on the layers that stay CPU-rendered in a scene that uses Tiny3D (floor, particles, billboards, shadows, HUD), and that raise the demo's visual bar now. Phase 4, as planned on 2026-12-04 (§8), starts with the spike T0 in Wave 6, beside Phase 3's last stages: a throwaway build that answers whether Tiny3D builds and draws through the engine's frame queue at the libdragon pin (§8.2). T1, the build integration (Tiny3D as a submodule pinned by commit, the `make T3D=1` switch, the `src/model/` module), follows in Wave 7, after a libdragon upgrade stage U1 only if T0 requires one (§8.3). The P4.0 of the first plan (Tiny3D vendored, a fresh baseline, a bake-off against libdragon's `model64`) and the v1 Features 11–16 are replaced by §8's stages; the libdragon upgrade P4.0 once included was done in Phase 2 S4b. Phases 5–6 carry Milestones 2–3 with the template applied lightly.

---

## 4. Phase 0 — Environment re-establishment & baseline

### P0.1 Windows 11 toolchain & first build — status: verified-hw

**Problem.** Development moved from macOS to a Windows 11 machine with nothing installed; the docs were macOS-only; the working tree was CRLF (Git for Windows `core.autocrlf=true`), which breaks `make`/`bash` inside the Linux build container; the SummerCart64 had no USB driver.

**Solution (as executed).** WSL2 (`wsl --install --no-distribution`, reboot) → Docker Desktop → Node 24 + `npm i -g libdragon` → ares via winget (Homebrew Mode) → sc64deployer to `C:\tools\sc64deployer` → FTDI CDM driver via `pnputil` (cart appears as `serial://COM3`) → `.gitattributes` (`* text=auto eol=lf`) plus `core.autocrlf=false`/`core.eol=lf` in the repo and the submodule, re-checkout → `libdragon init` → `libdragon make`. The stale committed `.wav64` files (D17) asserted at boot; `make clean` + rebuild regenerated them, and they are no longer tracked.

**Files.** `.gitattributes`, `.gitignore`, `.vscode/tasks.json` (per-OS commands), `docs/SETUP.md`, `docs/WORKFLOW.md`, `README.md`, `CLAUDE.md`.

**Test plan.** ares: scene, menu, `SMozN64 Dev Engine` in the log. Hardware: `sc64deployer upload` + reset, scene runs, `sc64deployer debug` shows the asset-load lines and the banner. ✔ both on 2026-09-12.

**Benchmark metric.** Build times, ROM/ELF sizes (table in §2).

**Definition of Done.** ✔ Clean-machine walkthrough of SETUP.md reproduces the build; both log channels work; generated assets rebuild from `assets/`; `git ls-files --eol` shows `w/lf`.

### P0.2 Baseline capture — status: verified-hw (completed through Phase 1)

*Outcome:* the numbers are in [BENCHMARKS.md](BENCHMARKS.md): demo CPU profile, memory, RDP load and the 26-step benchmark baseline (`docs/benchmarks/2026-09-23-baseline-debug-a3d.csv`), all on the Analogue 3D. The physics-ball hardware check moved to P2.10 (S11); canonical-view screenshots are folded into the Phase 2 exit (S13).

**Problem.** No recorded reference numbers; the RAM figure in v1 is an estimate; physics was never seen on hardware.

**Solution.** Record into `docs/BENCHMARKS.md` (created in P1.8; until then in §2): ROM/ELF/DFS sizes (done), build/upload times (done), HUD FPS + `T:`/`U:`/`OBJ`/`VIS` on ares and hardware in five canonical camera views with point lights and fog on/off, the physics ball on hardware, ares version, SC64 firmware. Re-shoot the five `docs/images/*.png` views.

**Test plan.** Hardware checklist §11.2 items 1–6 against the unchanged ROM.

**Definition of Done.** Dated, commit-tagged table; Feature 9 hardware result recorded; screenshots archived under `docs/images/verification/baseline/`.

### P0.3 Documentation refresh — status: done (d0d5bc0)

Cross-platform SETUP.md (Windows 11 primary), WORKFLOW.md without the aspirational Tiny3D snippets, CLAUDE.md with the real layout and gotchas, README prerequisites/quick start, v1 roadmap banner. Remaining stale docs (MENU_SYSTEM.md details, RENDERING.md source table, missing AUDIO/PARTICLES/HARDWARE docs) are scheduled in §12.

### P0.4 Repo hygiene — status: done (d0d5bc0)

Generated outputs and the ares `.pak` save untracked and ignored (D17); `.gitattributes` committed. The ROM rename to `engine.z64` / `engine-debug.z64` happened in P1.1 (642135c). Left for P2.11 (S12): the orphan `assets/grass_tex.png` (D22).

---

## 5. Phase 1 — Developer tooling & benchmarking foundation

Goal: answer "where does the frame go, and did this change make it better or worse?" on both ares and hardware, cheaply, every day.

> §5.1–§5.12 are the design sketches written before implementation; names, CSV rows and file layout differ in places from what was built. The reference for the implemented tools is the code and [DEBUGGING.md](DEBUGGING.md), [PROFILING.md](PROFILING.md) and [BENCHMARKS.md](BENCHMARKS.md); §5.13–§5.15 record what was delivered.

### 5.1 Module layout

```
src/debug/engine_debug.h        build switches: ENGINE_DEBUG / ENGINE_PROFILE / ENGINE_STATS; ENGINE_ASSERT, ENGINE_LOG
src/debug/profiler.c/h          named CPU scope timers (TICKS_READ), moving averages, peaks, CSV dump, RSP/RDP bridge
src/debug/stats.c/h             unified per-frame counters (replaces TextureStats)
src/debug/memstats.c/h          heap (sys_get_heap_stats / mallinfo), stack watermark, FB/Z sizes, RDRAM size
src/debug/frametime.c/h         256-frame ring: avg / min / max / p99 / 1 %-low, histogram
src/debug/overlay.c/h           on-screen pages: Stats, Profiler, Memory, FrameTime, RSP
src/debug/rdp_debug.c/h         rdpq_debug_start() gating, one-frame RDP log capture, TMEM dump
src/scenes/benchmark_scene.c/h  deterministic stress harness with CSV output
tests/host/                     host (gcc) unit tests for pure-C modules + a small libdragon.h shim
tools/bench_compare.py          baseline.csv vs new.csv with a regression threshold
tools/rdp_log_to_hex.py         rdpq_debug_log text -> hex for `rdpvalidate`
tools/rom_budget.py             parses the .map, enforces ROM/BSS caps
.github/workflows/build.yml     CI: both variants + host tests in the libdragon image
```

### 5.2 Build switches — `engine_debug.h`

```c
#ifndef ENGINE_DEBUG
#define ENGINE_DEBUG   1          // Makefile passes -DENGINE_DEBUG=0 for BUILD=release
#endif
#ifndef ENGINE_PROFILE
#define ENGINE_PROFILE ENGINE_DEBUG
#endif
#ifndef ENGINE_STATS
#define ENGINE_STATS   1          // counters are cheap; kept in release unless overridden
#endif
#if ENGINE_DEBUG
  #define ENGINE_ASSERT(cond, ...)  assertf(cond, __VA_ARGS__)
  #define ENGINE_LOG(...)           debugf(__VA_ARGS__)
#else
  #define ENGINE_ASSERT(cond, ...)  ((void)0)
  #define ENGINE_LOG(...)           ((void)0)
#endif
```

libdragon already compiles `debugf`/`assertf`/`debug_init_*` to no-ops under `-DNDEBUG`, and its `PROFILE_START/STOP` macros vanish with `-DLIBDRAGON_PROFILE=0`, so a release build carries no logging or profiling code.

### 5.3 Profiler — `profiler.h`

The engine owns its scope timers (two `TICKS_READ()` per scope) because libdragon's `profile.h` exposes per-slot data only through `profile_dump()`; the HUD, histogram and CSV need the values every frame. An optional `-DENGINE_PROFILE_LIBDRAGON=1` mirrors each scope into `PROFILE_START/STOP` so `profile_dump()` and emulator profilers see the same slots.

```c
typedef enum {
    PROF_FRAME,            // display_get() return -> rdpq_detach_show() return (+ audio)
    PROF_WAIT_DISPLAY,     // time blocked in display_get()
    PROF_INPUT, PROF_UPDATE, PROF_PHYSICS, PROF_PARTICLE_UPDATE,
    PROF_SKY, PROF_FLOOR, PROF_CULL, PROF_TRANSFORM, PROF_LIGHTING, PROF_SUBMIT,
    PROF_SHADOWS, PROF_PARTICLE_DRAW, PROF_HUD, PROF_OVERLAY, PROF_AUDIO,
    PROF_SLOT_COUNT
} ProfSlot;

typedef struct {
    uint32_t last_ticks[PROF_SLOT_COUNT];   // completed frame
    uint16_t calls[PROF_SLOT_COUNT];
    float    avg_us[PROF_SLOT_COUNT];       // 64-frame moving average
    float    peak_us[PROF_SLOT_COUNT];      // since profiler_reset_peaks()
    uint32_t frame_index;
} ProfilerFrame;

void  profiler_init(void);
void  profiler_frame_begin(void);
void  profiler_frame_end(void);             // rolls counters, frametime_record(), rspq_profile_next_frame()
const ProfilerFrame *profiler_get(void);
const char *profiler_slot_name(ProfSlot s);
void  profiler_reset_peaks(void);
void  profiler_dump_csv(void);              // debugf("PROF,<frame>,<slot0_us>,...\n")
static inline void profiler_record(ProfSlot s, uint32_t ticks);

#if ENGINE_PROFILE
  #define PROF_BEGIN(slot)  uint32_t __prof_t0_##slot = TICKS_READ()
  #define PROF_END(slot)    profiler_record(slot, TICKS_DISTANCE(__prof_t0_##slot, TICKS_READ()))
#else
  #define PROF_BEGIN(slot)  ((void)0)
  #define PROF_END(slot)    ((void)0)
#endif

// RSP/RDP bridge — valid only when the installed libdragon was built with RSPQ_PROFILE=1
typedef struct {
    bool  available;
    float rdp_busy_pct;
    float rsp_overlay_pct[RSPQ_PROFILE_SLOT_COUNT];
    const char *overlay_name[RSPQ_PROFILE_SLOT_COUNT];
} RspProfile;
bool profiler_rsp_get(RspProfile *out);     // rspq_profile_get_data() under #if RSPQ_PROFILE, else available=false
```

**RSP/RDP numbers need an instrumented libdragon.** `RSPQ_PROFILE` is a hard `#define RSPQ_PROFILE 0` in `libdragon/include/rspq_constants.h`, not overridable from project CFLAGS. P1.7 documents the procedure: flip it to 1 in the submodule (kept as `tools/patches/rspq_profile.patch`), `libdragon install`, and the engine detects it with `#if RSPQ_PROFILE`. Normal builds show "RSP profile not available" on the RSP page.

### 5.4 Unified stats — `stats.h`

```c
typedef struct {
    uint16_t objects_total, objects_drawn, objects_culled_frustum;
    uint16_t groups_drawn, groups_culled_backface;
    uint32_t tris_submitted, tris_rejected_near, tris_rejected_guard;
    uint32_t draw_calls, fill_rects, mode_changes;
    uint16_t tex_uploads, tex_uploads_skipped; uint32_t tex_upload_bytes;
    uint16_t particles_alive, particles_drawn, emitters_active, billboards_drawn, shadows_drawn;
    uint16_t colliders, collision_pairs, raycasts, physics_bodies, physics_steps;
    uint16_t sfx_playing;
} EngineStats;

extern EngineStats g_stats_cur;             // written during the frame
void stats_frame_begin(void);               // cur -> last, zero cur
const EngineStats *stats_get(void);         // last completed frame
void stats_dump_csv_header(void);
void stats_dump_csv_row(void);
#if ENGINE_STATS
  #define STATS_ADD(field, n) (g_stats_cur.field += (n))
#else
  #define STATS_ADD(field, n) ((void)0)
#endif
#define STATS_INC(field) STATS_ADD(field, 1)
```

Migration: `texture_stats_*` become thin wrappers for one phase, then go; `texture_upload()` counts only when a load is actually issued (and, after P3.3, `tex_uploads_skipped` on residency hits); `mesh.c` moves the upload after the group cull (D4); `demo_post_draw` reads `stats_get()`.

### 5.5 Memory stats — `memstats.h`

```c
typedef struct {
    int  rdram_total; bool expansion_pak;                       // get_memory_size(), is_memory_expanded()
    int  heap_total, heap_used, heap_free, heap_largest_free;   // sys_get_heap_stats() + mallinfo()
    int  fb_bytes, zbuf_bytes;                                  // 3 x 153,600 and 153,600 at 320x240x16
    int  stack_painted, stack_watermark;                        // paint-and-scan
} MemStats;
void memstats_init(void);       // paint the stack region below SP with a pattern
void memstats_update(void);     // every 60 frames: heap stats + scan for the high-water mark
const MemStats *memstats_get(void);
void memstats_dump(void);       // debugf("MEM,heap_used,heap_free,largest,stack_wm\n")
```

Leak protocol: the Memory page shows `heap_used`; "Reset Scene" ×10 must return to the same value. The tooling should demonstrate D1 (~12 KB per reset) before Phase 2 fixes it.

### 5.6 Frame-time history — `frametime.h`

```c
#define FRAMETIME_WINDOW  256
#define FRAMETIME_BUCKETS 24            // 1.5 ms buckets, 0-36 ms, last bucket = overflow
typedef struct { float fps, avg_ms, min_ms, max_ms, p99_ms, low1_fps; uint16_t over_budget; } FrameTimeStats;
void frametime_record(uint32_t frame_ticks);   // from profiler_frame_end()
void frametime_get(FrameTimeStats *out);       // low1_fps = 1000 / mean of the slowest 1 % of frames
const uint16_t *frametime_histogram(int *count, float *bucket_ms);
void frametime_reset(void);
```

Budget line = 16.67 ms (60 FPS) or 33.3 ms (30 FPS) from the target frame rate.

### 5.7 Overlay pages — `overlay.h`

```c
typedef enum { OVERLAY_OFF, OVERLAY_STATS, OVERLAY_PROFILER, OVERLAY_MEMORY,
               OVERLAY_FRAMETIME, OVERLAY_RSP, OVERLAY_PAGE_COUNT } OverlayPage;
void overlay_init(void);
void overlay_set_page(OverlayPage p);
OverlayPage overlay_get_page(void);
void overlay_draw(void);                   // after scene post_draw, before menu_draw
void overlay_request_csv_dump(void);       // next frame: profiler + stats + memstats CSV rows over debugf
```

- Selection (as built): a dedicated **Debug** menu tab (Overlay, Profiler, RDP Check, Dump CSV, Reset Peaks, Scene, Bench, RDP Log, Crash Test) plus fixed shortcuts D-Up (cycle pages) and D-Down (dump CSV) while those buttons are unbound. The shortcuts read the raw joypad for now; P2.8 (S9) moves them onto the action layer.
- Rendering: dark panel via `rdpq_set_mode_fill` + `rdpq_fill_rectangle` (rectangles only — hardware-safe), labels via `text_draw_fmt`, bars via fill rectangles at 10 px/ms with a budget marker, green/yellow/red at < 60 % / < 90 % / ≥ 90 % of budget.
- `PROF_OVERLAY` measures the overlay itself (expect < 0.3 ms with a page on, 0 when off).

### 5.8 Main-loop instrumentation (`src/main.c`; moves to `src/engine/engine.c` in P2.5 / S6)

```c
profiler_init(); memstats_init(); overlay_init();
#if ENGINE_DEBUG
rdpq_debug_start();                         // right after rdpq_init()
#endif
while (1) {
    PROF_BEGIN(PROF_WAIT_DISPLAY); surface_t *fb = display_get(); PROF_END(PROF_WAIT_DISPLAY);
    profiler_frame_begin(); stats_frame_begin();
    PROF_BEGIN(PROF_FRAME);
      /* dt as today */
      PROF_BEGIN(PROF_UPDATE); scene_manager_update(&mgr, dt); PROF_END(PROF_UPDATE);
      rdpq_attach(fb, &zbuf);
      scene_manager_draw(&mgr);             // sky/floor/objects/shadows/particles/HUD bracketed inside their modules
      overlay_draw();
      rdpq_detach_show();
      // audio: PROF_BEGIN(PROF_AUDIO); snd_update(dt); PROF_END(PROF_AUDIO); ran here until S4b.2,
      // now right after display_get() (D29, AUDIO.md)
    PROF_END(PROF_FRAME);
    memstats_update(); profiler_frame_end();
}
```

`mesh_draw()` brackets `PROF_CULL`, `PROF_TRANSFORM`, `PROF_LIGHTING`, `PROF_SUBMIT`; `demo_update` brackets `PROF_INPUT`, `PROF_PHYSICS`, `PROF_PARTICLE_UPDATE`; `sky_draw`, `floor_draw`, `shadow_*`, `particle_draw` and the HUD bracket their own slots. Nested scopes accumulate independently, so `PROF_FRAME` is wall time and the sub-slots explain it.

### 5.9 Build variants — Makefile (P1.1)

```make
BUILD     ?= debug                          # debug | release
BUILD_DIR  = build/$(BUILD)
SOURCE_DIR = src
include $(N64_INST)/include/n64.mk
ROM_NAME   = engine$(if $(filter release,$(BUILD)),,-debug)
N64_ROM_TITLE = "SMozN64 Engine"
CFLAGS += -I$(SOURCE_DIR)
ifeq ($(BUILD),release)
  N64_CFLAGS += -DNDEBUG -DLIBDRAGON_PROFILE=0 -DENGINE_DEBUG=0 -DENGINE_PROFILE=0
else
  N64_CFLAGS += -DENGINE_DEBUG=1 -DENGINE_PROFILE=1
endif
SRCS := $(wildcard $(SOURCE_DIR)/*.c $(SOURCE_DIR)/*/*.c)
OBJS := $(SRCS:$(SOURCE_DIR)/%.c=$(BUILD_DIR)/%.o)
all: $(ROM_NAME).z64
$(ROM_NAME).z64: $(BUILD_DIR)/$(ROM_NAME).dfs
$(BUILD_DIR)/$(ROM_NAME).elf: $(OBJS)
-include $(wildcard $(BUILD_DIR)/*.d $(BUILD_DIR)/*/*.d)
.PHONY: all clean
```

Separate `build/<variant>` directories prevent stale objects; `-include` of the `.d` files fixes D15; the ROM is renamed from `hello_cube` to `engine` (docs, tasks and the deployer command follow). The cost of `rdpq_debug_start()` is measured once and recorded, so BENCHMARKS rows always state the variant.

### 5.10 Benchmark scene (P1.8)

```c
typedef enum { BENCH_OBJECTS, BENCH_PARTICLES, BENCH_LIGHTS, BENCH_TEXTURES,
               BENCH_SHADOWS, BENCH_FILLRATE, BENCH_ALL } BenchKind;
typedef struct { BenchKind kind; int frames_per_step; bool loop; } BenchConfig;   // default 300 frames/step
Scene *benchmark_scene_get(void);
void   benchmark_scene_configure(const BenchConfig *cfg);
```

Deterministic: fixed orbital camera at 0.2 rad/s, seeded RNG, no menu. Steps:

| Bench | Ramp | What it finds |
|---|---|---|
| OBJECTS | 8, 16, 24, 32, 48, 64 pillars (32 tris each) on a grid | the CPU-path ceiling v1 estimated at 20–30 objects |
| PARTICLES | 32, 64, 96, 128 alive | particle update/draw cost |
| LIGHTS | 0, 1, 2, 4 point lights over OBJECTS(16) | lighting cost per light |
| TEXTURES | 1, 2, 4, 8 distinct textures over OBJECTS(16) | TMEM upload cost (motivates P3.3) |
| SHADOWS | off, blob ×16, projected ×16 | shadow cost |
| FILLRATE | 1, 2, 4, 8 full-screen textured layers | RDP-bound fill rate (Mpix/s) |

One CSV line per step over `debugf`: `BENCH,<kind>,<step>,<param>,<frames>,<avg_ms>,<p99_ms>,<low1_fps>,<tris>,<uploads>,<heap_used>,<rdp_busy_pct|-1>`, then `BENCH,END`. Selected by a Settings item **Scene** (Demo/Benchmark) or `-DENGINE_BOOT_SCENE=benchmark` for unattended runs. Capture: hardware `sc64deployer debug | Tee-Object docs/benchmarks/<date>-<commit>-hw.csv`; ares terminal for `-ares.csv`. `tools/bench_compare.py baseline.csv new.csv --threshold 0.05` prints a table and exits 1 on regression.

### 5.11 CI and host tests (P1.9)

`.github/workflows/build.yml`: job `rom` runs in `ghcr.io/dragonminded/libdragon:latest` (same tag as `.libdragon/config.json`), checks out with submodules, `make -C libdragon install` (cached by submodule SHA), `make BUILD=debug` and `make BUILD=release`, `tools/rom_budget.py`, uploads `*.z64`, `.sym`, `.map`. Job `host-tests` builds `tests/host` with the host gcc and runs it.

Host tests cover the pure-C modules: `test_vec3.c`, `test_collision.c` (sphere/sphere, sphere/AABB, ray/sphere, layer masks, nearest hit), `test_physics.c` (free fall matches ½gt² within 1 %, restitution, rest detection, max-steps clamp), `test_action.c`, `test_camera_math.c` (`mat4_*`, `camera_sphere_visible`), `test_frametime.c`. `tests/host/shim/libdragon.h` provides `color_t`/`RGBA32`, `joypad_*` stubs backed by a test-settable state, and `fm_*` → libm. `collision.c`, `physics.c` and `vec3.h` use no libdragon symbols; `action.c` uses only the joypad calls. Phase 2 moves `#include <libdragon.h>` out of `action.h`/`camera.h`/`lighting.h` into the `.c` files so the shim stays small.

### 5.12 Crash diagnostics and RDP validation (P1.10)

- The `.sym` file is already embedded in the ROM by n64.mk, so the on-console inspector shows a symbolized backtrace and also writes it to `debugf` (visible over `sc64deployer debug`). CI keeps `.sym`/`.map` as artifacts.
- `docs/DEBUGGING.md` covers: log channels, inspector pages, `assertf`, `debug_backtrace()`, `rdpq_debug_start()` messages and what the common ones mean here (fill-mode triangles, `TRIFMT_ZBUF_*` without Z attached, combiner/format mismatches, TMEM overflow), one-frame RDP capture (`rdp_debug_capture_next_frame()` around `rdpq_debug_log(true/false)`), `tools/rdp_log_to_hex.py` → `libdragon exec rdpvalidate` offline, and `rdpq_debug_get_tmem()` dumps.

### 5.13 Phase 1 features

| ID | Feature | Problem → Solution | Files | Deps | Test (ares / hw / host) | Metric & acceptance | Docs | Status |
|---|---|---|---|---|---|---|---|---|
| P1.1 | Build variants & Makefile restructure | D15; no debug/release split → §5.9 | `Makefile`, `src/debug/engine_debug.h`, `.vscode/tasks.json` (debug/release tasks), docs/CLAUDE.md (ROM name) | P0.1 | both ROMs boot on ares + hw; a header edit triggers a rebuild; a deliberate fill-mode triangle in a scratch scene is reported by the validator in debug only | release ROM ≤ debug ROM size; build times recorded | WORKFLOW.md, CLAUDE.md | ✔ verified-hw 2026-09-23 · 642135c, fad76ab |
| P1.2 | Unified stats | scattered counters, D4 → §5.4 | `src/debug/stats.c/h`, `texture.c`, `mesh.c`, `particle.c`, `collision.c`, `physics.c`, `shadow.c`, `billboard.c`, `demo_scene.c` | P1.1 | Stats page matches hand counts for the demo (≈345 tris steady / 455 in a burst; 8 uploads with all faces visible, fewer when culled) | uploads/frame in the demo drop from ≥ 8 to ≤ 6 after cull-before-upload; overhead ≤ 0.05 ms | PROFILING.md (glossary) | ✔ verified-hw 2026-09-23 · 907754d |
| P1.3 | CPU profiler + overlay bars | no per-phase timing → §5.3, §5.8 | `src/debug/profiler.c/h`, `main.c`, `mesh.c`, `demo_scene.c`, `floor.c`, `shadow.c`, `particle.c`, `atmosphere.c` | P1.1 | slot sum ≈ `PROF_FRAME` ± 5 % on ares and hw; CSV parses; peaks reset | profiler overhead ≤ 0.1 ms/frame (toggle `ENGINE_PROFILE`); first per-phase table for the demo | PROFILING.md | ✔ verified-hw 2026-09-23 · 1937119 |
| P1.4 | Memory stats | no heap/stack visibility → §5.5 | `src/debug/memstats.c/h` | P1.1 | hw: Expansion-Pak/RDRAM value recorded for the Analogue 3D; Reset ×10 shows D1 | heap_used baseline row; stack watermark < 50 % of the painted region | HARDWARE.md, BENCHMARKS.md | ✔ verified-hw 2026-09-23 · df93381 |
| P1.5 | Frame-time history / histogram / 1 % lows | only a 2 Hz smoothed FPS → §5.6 | `src/debug/frametime.c/h`, `tests/host/test_frametime.c` | P1.3 | host: p99 / 1 %-low math; ares: single-bucket histogram at a steady 60 | — | PROFILING.md | ✔ verified-hw 2026-09-23 · df93381 |
| P1.6 | Debug overlay pages | ad-hoc HUD → §5.7 | `src/debug/overlay.c/h`, `main.c` (menu items), `demo_scene.c` (menu enums) | P1.2–1.5 | each page renders with zero validator messages; Off costs 0 | `PROF_OVERLAY` measured and reported; ≤ 5 ms with a page on (target revised 2026-09-23 from 0.3 ms: text costs ~15–20 µs per glyph on the A3D, see BENCHMARKS.md) | DEBUGGING.md | ✔ verified-hw 2026-09-23 · f4628e0 |
| P1.7 | RSP/RDP profiling | Revised scope: libdragon's RSPQ_PROFILE cannot be built at the pinned commit: with it on, the core `rsp_rdpq` microcode (and the H.264 one) overflows the 4 KB IMEM by 96 bytes. Shipped instead: RDP load from the hardware counters (DP_CLOCK/BUSY/PIPE/TMEM), always available, on the RSP page and in `RDP` CSV rows. The opt-in patch + `tools/rspq_profile.ps1` are kept for a retry after the P4.0 libdragon upgrade. *(2026-12-04: that upgrade came early, in Phase 2 S4b, and the profiler stayed blocked (§5.14). P4.0 no longer exists; a retry happens only if the upgrade stage U1 of §8.2 happens, and §8.3 T2 plans to measure RSP time per frame without the profiler.)* | `src/debug/profiler.c`, `src/debug/overlay.c`, `tools/patches/rspq_profile.patch`, `tools/rspq_profile.ps1` | P1.3 | hw: RSP page shows RDP busy/pipe/TMEM; counter rate measured (93.75 MHz on the A3D) | first RDP numbers: 5.4 ms busy (32 %) in the quiet demo; engine is CPU-bound | PROFILING.md | ✔ verified-hw 2026-09-23 (revised scope) · 7a477d0 |
| P1.8 | Benchmark scene + CSV + compare tool | no stress harness → §5.10 | `src/scenes/benchmark_scene.c/h`, `tools/bench_compare.py`, `docs/BENCHMARKS.md`, `docs/benchmarks/*.csv` | P1.2–1.6 | full run on ares + hw (~10 min); CSV parses; compare tool exit codes | 26-step baseline on the A3D (debug build; release prints no CSV); object ceiling ≈ 24–28 pillars at 60 FPS | BENCHMARKS.md | ✔ verified-hw 2026-09-23 · f1d5d28 |
| P1.9 | CI + host tests | no CI / tests → §5.11 | `.github/workflows/build.yml`, `tests/host/**`, `tools/rom_budget.py` | P1.1 | CI green on push; a deliberately broken collision test fails CI | CI wall time ≤ 10 min | WORKFLOW.md | ✔ verified 2026-09-23 · 6c855e4 — GitHub Actions green (first run on b6fba17) |
| P1.10 | Crash diagnostics & RDP validation workflow | undocumented → §5.12 | `src/debug/rdp_debug.c/h`, `tools/rdp_log_to_hex.py`, `docs/DEBUGGING.md`, `docs/HARDWARE.md` | P1.1 | hw: a forced `assertf` shows the inspector and the USB backtrace; a one-frame capture validates clean offline | — | DEBUGGING.md, HARDWARE.md | ✔ verified-hw 2026-09-23 · b6fba17 |

Definition of Done for every row: builds in both variants, CI green, BENCHMARKS row committed, docs updated, status `verified-hw`.

### 5.14 Phase 1 status (2026-09-23) — complete

All ten features are built, exercised on the Analogue 3D through the in-engine Debug tab, and documented (DEBUGGING.md, PROFILING.md, BENCHMARKS.md, HARDWARE.md).

| ID | Status | Notes |
|---|---|---|
| P1.1 | verified-hw | debug/release variants, auto sources, header deps; validator made opt-in after it exposed D2 and D18 |
| P1.2 | verified-hw | unified stats; D4 (upload before cull) fixed |
| P1.3 | verified-hw | 21 scopes; overhead ≈ 0.1 ms |
| P1.4 | verified-hw | A3D has 8 MB (Expansion Pak); D1 leak measured at ~20 KB per reset |
| P1.5 | verified-hw | host-tested; revealed loop pacing jitter (new D19) |
| P1.6 | verified-hw | 2.3–4.2 ms per page (target revised: text ≈ 15–20 µs per glyph) |
| P1.7 | verified-hw (revised) | RDP load from hardware counters (93.75 MHz on the A3D); libdragon RSPQ_PROFILE blocked at this commit (IMEM overflow), retried at `39d0d6096` (S4b): the mixer microcode now overflows DMEM by 8 bytes, still blocked. Next retry only with a libdragon upgrade, which Phase 4 plans only if T0 needs one (U1, §8.2); T2 (§8.3) plans RSP time per frame without the profiler |
| P1.8 | verified-hw | 26-step baseline committed; object ceiling ≈ 24–28 pillars at 60 FPS |
| P1.9 | verified | 67 host checks at the time (123 by Phase 2 S3); GitHub Actions green from the first push (b6fba17) |
| P1.10 | verified-hw | crash inspector + USB backtrace; two-frame RDP capture validates clean offline (0 warnings, 188 triangles) |

Findings that feed Phase 2/3: the engine is **CPU-bound** (RDP busy 32–44 %); text drawing is the largest avoidable cost (HUD 1.1 ms, menu peaks 6–9 ms with the validator, overlay pages 2–4 ms); the floor (2.8 ms) and projected shadows (+16.6 ms for 16 casters) are the next biggest; state changes (SET_OTHER_MODES / SET_COMBINE_MODE) are a third of the RDP command stream.

### 5.15 Phase 1 stage log

How Phase 1 actually ran, stage by stage. Each stage was built in both variants, uploaded to the SummerCart64, tested by hand on the Analogue 3D (and in ares where relevant), then committed.

| Stage | Commit | What shipped | What the A3D test showed | Defects |
|---|---|---|---|---|
| 1 · Build variants | 642135c | `BUILD=debug/release`, wildcard sources, `.d` includes, `engine(-debug).z64` | Debug build with the RDP validator at boot crawled (30–40 FPS reported, <10 FPS felt) and flickered | D15 fixed; D2 found (~41,000 validator warnings) |
| 1b · D2 fix + Debug tab | fad76ab | flat materials use `TRIFMT_ZBUF`; Debug tab (Overlay, Profiler, RDP Check, Dump CSV, Reset Peaks); D-Up/D-Down shortcuts | 60 FPS restored; validator on → ~50 FPS + lower-screen flicker; toggling mid-frame gave bogus errors and one RSP crash in the mixer → toggle at a frame boundary | D2 fixed; D18 found |
| 2 · Unified stats | 907754d | `EngineStats`, STATS CSV | quiet view 254 tris (floor 200), 6 uploads with 17 groups culled | D4 fixed |
| 3 · CPU profiler | 1937119 | 21 scopes, PROF CSV, HUD CPU ms | CPU 8.0 ms quiet (floor 2.8, objects 2.0, audio 1.3, HUD 1.1); profiler overhead ≈ 0.1 ms; `menu` peaks 6–9 ms with the validator | D18 trigger measured |
| 4 · Memory + frame time | df93381 | memstats, frametime ring + histogram | A3D has 8 MB (Expansion Pak); Reset ×5 leaked 101.6 KB; loop times bimodal 12.5 / 21 ms at 60 FPS | D1 measured; D19 found |
| 5 · Overlay pages | f4628e0 | Stats / Profiler / Memory / Frame / RSP pages | first layout overflowed the TV; re-laid out from the measured font (6 px advance, 13 px line); text ≈ 15–20 µs per glyph, pages 2.3–4.2 ms | D7 fixed |
| 6 · RDP load | 7a477d0 | DP hardware counters on the RSP page, RDP CSV | counters tick at 93.75 MHz; RDP busy 5.4–7.2 ms (32–44 %): **engine is CPU-bound**; libdragon RSPQ_PROFILE fails to build (IMEM +96 B) | — |
| 7 · Benchmark scene | f1d5d28 | 26-step benchmark, bench_compare.py, baseline CSV | first runs: particles invisible (stack-allocated emitter def), faint fill layers, 32-bit timer wrap — fixed; object ceiling ≈ 24–28 pillars | — |
| 8 · Tests + CI | 6c855e4 | 67 host checks, ci_build.sh, rom_budget.py, GitHub workflow | tests caught `action_analog_x()` doc/behaviour mismatch | — |
| 9 · Crash + RDP capture | b6fba17 | Crash Test, RDP Log capture, rdp_log_to_hex.py, DEBUGGING/PROFILING/HARDWARE docs | inspector + symbolized USB backtrace on hardware; capture needed two frames and full-triangle logging, then validated with 0 warnings (1,740 words, 188 triangles) | — |

---

## 6. Phase 2 — Engine hardening — status: ✔ complete 2026-09-25 (S0–S13)

Close the defect register and remove the structural debt that would otherwise be copied into the Tiny3D path, measuring every change with the Phase 1 tools. Order: **measure → fix leaks and correctness → performance → engine core → structural refactors → completeness → hygiene → exit.** Each stage is one commit and must pass the stage gate in §6.4.

Scope decisions (2026-09-23): a text/menu performance stage is added (P2.12, the root of D18); D18 and D19 are investigated and fixed in the engine core (P2.5), with a deliberate-overload benchmark to reproduce D18; both structural refactors stay in (P2.7 settings module, P2.8 input unification).

**Start reference:** `docs/benchmarks/2026-09-23-baseline-debug-a3d.csv` plus the demo numbers in BENCHMARKS.md (quiet view CPU 8.0 ms, heap 913 KB, D1 ≈ 20 KB per reset).

### 6.1 Stages

| Stage | ID | Status | Work | Key files | Acceptance (measured on the A3D unless noted) |
|---|---|---|---|---|---|
| S0 | P2.0 **Measurement prep** | ✔ verified-hw 2026-09-23 | New benchmark kind `OVERLOAD` (CPU burn stepping 12 → 25 ms plus a text-heavy page) to reproduce D18 **without** the validator. New Debug item **Reset Soak** (10 scene resets in a row, MEM rows before/after, prints heap delta). Record demo-view dumps (quiet / menu / particles) as the Phase 2 start rows. | `benchmark_scene.c`, `debug_menu.c`, `main.c`, BENCHMARKS.md | Soak reproduces D1 (~20 KB/reset); OVERLOAD answers "does a late frame flicker without the validator?" |
| S1 | P2.1 **Resource lifecycle** (D1, D21, part of D11) | ✔ verified-hw 2026-09-23 | `texture_init()` frees before loading and preserves `slot_count`; `demo_cleanup` calls `texture_cleanup()`; the demo loads billboard textures through `Scene.texture_paths` (first real use of the scene texture manager); `billboard_data_count` reset in init; account for the ~8 KB the sprites don't explain. | `texture.c`, `demo_scene.c`, `scene.c` | Reset Soak ×10 → heap delta **0 B** |
| S2 | P2.2 **Renderer correctness** (D3, D5, D24, D25) | ✔ verified-hw 2026-09-23 | Per-triangle back-face cull by screen-space winding (exact, no `sqrtf`), replacing the object-centre group test; group lighting normal = average of the group's vertex normals, precomputed when the mesh is built; alpha compare set **or cleared** on every material change. Counter `tris_culled_backface`. | `mesh.c/h`, `stats.h` | Sphere and pillars shade correctly (A3D photo vs ares); RDP Log capture validates with 0 warnings; OBJECTS bench CPU within +5 % of the start reference |
| S3 | P2.3 **CPU hot paths** (D6, D14, D23) | ✔ verified-hw 2026-09-23 | Camera dirty only on change (follow mode marks dirty when its target moves); projected shadows transform each vertex once and frustum-test the caster; `Particle` stores its emitter index (removes the O(particles × emitters) scan); collision loops bounded by the highest active slot; skip the colour clear when the sky covers the screen; demo applies menu settings only when they change. | `demo_scene.c`, `shadow.c`, `particle.c`, `collision.c`, `scene.c` | SHADOWS projected CPU −40 %; PARTICLES 128 CPU −20 %; demo `update` −20 %; no other step regresses |
| S4 | P2.4 **Mesh right-sizing** (D8) | ✔ verified-hw 2026-09-23 | `mesh_finalize()` reallocs vertices and indices to their exact size; every builder calls it (cube, mesh_defs, billboard, benchmark boxes). | `mesh.c/h`, `cube.c`, `mesh_defs.c`, `billboard.c`, `benchmark_scene.c` | heap_used after demo init −90 KB |
| S4b | P2.13 **libdragon upgrade + sound module** (pulled forward from P4.0; D28–D31) | ✔ verified-hw 2026-09-23 (S4b.1 libdragon upgrade; S4b.2 sound module, Opus measured, D28 soak passed) | **S4b.1:** move the submodule to current `preview` (≥ `7c57c409d`), `libdragon install`, `libdragon make clean` (asset formats), fix API drift, align `.libdragon/config.json` and CI; retry RSPQ_PROFILE (P1.7: still blocked). **S4b.2:** rewrite the sound module on libdragon's stable mixer API. It adds music crossfades that stop decoding while muted, 8 effect voices with priority stealing, positional effects, and master/music/SFX volume ramps. Mixing moves to right after `display_get()` (D29). Also: Bench = Audio (encoding × poll point), Opus opt-in (`SND_OPUS`), and debug-only ROM data outside `filesystem/`. Tiny3D stays in P4.0. *(2026-12-04: P4.0 is gone from the plan; Phase 4 begins with the spike T0 and the build integration T1, §8.2–§8.3, and a further libdragon upgrade (U1) only if T0 requires one.)* | `libdragon/`, `src/audio/`, `src/main.c`, `Makefile`, `benchmark_scene.c`, AUDIO.md, SETUP.md, HARDWARE.md | CI green; full benchmark: no regression > 5 % unexplained (S4b.1 vs S4, S4b.2 vs S4b.1); A3D sound check; no RSP crash across Reset Soak ×3, Menu Sweep and 30 min of use with the menu |
| S5 | P2.12 **Text & menu performance + UI modularity** (D18 root) | S5.1 ✔ verified-hw 2026-09-24 (UI core, cached menu, styles, scroll bar); S5.2 ✔ verified-hw 2026-09-24 (HUD panels and overlay on cached layers, Classic and Minimal styles, Settings → UI Style); S5.3 ✔ verified-hw 2026-09-24 (dialog system: JSON source compiled by `tools/dialog_build.py` to `.dlg` banks, `DialogRunner` with event/condition/variable hooks, host-tested; `TextBox` with pages, typewriter reveal, pauses, choices, in every UI style; Debug → Dialog; Bench = UI steps 50/51; docs/DIALOG.md) | `text_draw` sets the font style only when the colour changes; the demo HUD becomes one cached paragraph rebuilt at 4 Hz (the overlay's `text_build` pattern); the menu caches its layout and rebuilds only when the cursor, tab or a value changes. | `text.c/h`, `demo_scene.c` (HUD), `menu.c` | `hud` ≤ 0.4 ms (from 1.1); `menu` avg ≤ 1.5 ms, peak ≤ 3 ms with the validator off; menu frames stay under 16.7 ms with the validator on |
| S6 | P2.5 **Engine core + frame pacing** (D9, D18, D19, D33) | S6.1 ✔ verified-hw 2026-09-24 (engine_config.h, engine.c owns init and the loop, main.c = the demo game; ENGINE.md; Bench = All 0 regressions vs S5.2); S6.2 ✔ verified-hw 2026-09-24 (display_set_fps_limit, display_get_delta_time, display_get_zbuf; presented-frame tracking, BENCH_PRESENT and FTP rows, BOOT rows; D19 fixed; 0 regressions vs S6.1; D32 root-caused as the A3D/cart after reset, mitigated with a 15 s settle in boot runs; D34 found); S6.3 ✔ verified-hw 2026-09-24 (hot data pinned: `hot_data.ld`, `engine_ld.awk`, `tools/hot_data.py` in CI, `make LAYOUT_PAD`; D33 and D34 fixed; layout shifts no longer move the benchmark; RAM budget counts pads; PGO added to Phase 3 as experiment P3.14); S6.4 ✔ verified-hw 2026-09-24 (D18 root-caused in libdragon's validator; torn-frame counter; `make BENCH=1 BENCH_VALIDATOR=1`). **S6 complete** | `src/engine/engine_config.h` (screen size, FB count, guard bands, max dt) replaces every hardcoded 320/240 and guard band; `src/engine/engine.c/h` owns init and the frame loop (`main.c` shrinks to setup); `dt` from `display_get_delta_time()`; 30/60 FPS through `display_set_fps_limit()` instead of the busy-wait; Z-buffer from `display_get_zbuf()`. Use OVERLOAD to settle D18 (does a late frame flicker without the validator; does the FPS limit or buffer count change it) and document the answer in HARDWARE.md. | new `src/engine/`, `main.c`, `mesh.c`, `floor.c`, `shadow.c`, `particle.c`, `atmosphere.c`, `camera.c`, `scene.c`, `benchmark_scene.c` | Frame page loop-time histogram single-moded at 60 FPS (D19 gone); 30 FPS mode holds 30 with `limiter` ≈ 0 ms of spinning; D18 root cause written up and fixed or mitigated |
| S7 | P2.6 **Scene owns physics & colliders** (D11, D20) | ✔ verified-hw 2026-09-24 (`Scene.physics`; objects own a collider and a body, synced by `scene_update()`; object flags; the ball casts a shadow and can be selected and held (kinematic bodies); the platform's box collider moves with it; `test_scene.c`; fade works). Bench = All found D35 (layout, not S7's code) → S7.1 | `Scene.physics`; `SceneObject.collider_handle` actually used (`scene_object_set_collider()`, `scene_sync_colliders()`) in place of `obj_colliders[]`; shadow casting and selection driven by per-object flags rather than an index snapshot, so the ball gets a shadow. | `scene.c/h`, `demo_scene.c` | The ball casts a shadow on the A3D; host `test_scene.c` (add/remove/collider sync); Demo↔Benchmark fade still works |
| S7.1 | **Layout-proof per-object draw path** (D35) | ✔ verified-hw 2026-09-24 (as planned, plus libdragon's command-buffer switch pinned: it runs every ~20–30 triangles and had landed on the shadow code in S6.3 and the particle code in S7; no separate `DATA_PAD`: `LAYOUT_PAD` itself now moves all unpinned code and data. Bench = All: 0 regressions vs S6.3 plain and padded; objects 32 at 60 FPS; the padded build agrees within ±1 % on particles and per-triangle work, ~2 % on mesh steps (heap vertex data, D26 → P3.1); Reset Soak 0 B) | The camera and lighting the draw path reads are copied once per frame to a pinned D-cache colour, and every scene draws with the copies; `mesh_draw` keeps the per-triangle values it re-reads (group index range, index and vertex pointers, material type) in locals; the per-object loops around `mesh_draw` and `shadow_draw_*` (benchmark, scene, demo) are pinned in the hot-text block; `hot_data.py` checks the copies against every phase's stack, `hot_text.py` checks the loops against the phases they drive; a static-data layout check (`make DATA_PAD`) joins `LAYOUT_PAD`. | `scene.c/h`, `mesh.c`, `benchmark_scene.c`, `demo_scene.c`, `hot_data.ld`, `hot_text.ld`, `tools/hot_data.py`, `tools/hot_text.py` | Bench = All back within 5 % of S6.3 (objects 32 at 60 FPS); a data-pad build agrees within ±1 % |
| S8 | P2.7 **Settings module** (D10) | ✔ verified-hw 2026-09-24 (`src/ui/settings.c/h`: one table of options, choices and values with static asserts, typed accessors, change tracking; Controls tab generated from the action module; D10 and D27 fixed; an atmosphere preset owns sun colour, brightness and ambient; A3D walk-through, Cancel, Reset Scene and Menu Sweep (25 items, 126 options) clean; Bench = All 0 regressions vs S7.1; CI fails on compiler warnings) | `src/ui/settings.c/h` holds tab/item enums, option strings **and** their value tables side by side; `_Static_assert` on every table size; `menu_add_item` counts come from `ARRAY_LEN`; `demo_scene.c` loses the TAB_/ITEM_ macros and lookup tables (~300 lines). | `settings.c/h`, `main.c`, `demo_scene.c`, `menu.c` | Every menu item still applies and Cancel reverts (A3D walk-through); host test that every value table matches its string table |
| S9 | P2.8 **Input unification** (D12) | ✔ verified-hw 2026-09-25 (extended at the user's request: modular, lowest latency, multiplayer). Input core `src/input/input.c` (joypad, pads, fresh-read wait, vblank sampling of skipped reads, rumble, read timing), pure action layer `action.c` (4 players on any port, priority-ordered context stacks with consume/modal, buttons, chords, stick directions, analog axes with radial deadzones and curves, repeat, held time; `action_chord_pressed()`), `UiInput` for the menu and text box, the engine's UI and debug contexts; the loop polls after `display_get()` and can pace for low latency; input lag measured per presented frame (Frame and new Input overlay pages, `FTP`, `BENCH_PRESENT`, `BENCH_INPUT`, Bench = Latency: 3 / 2 / 1 vblanks for Classic / Low / Lowest); presented frames now detected in the right vblank (D36); `make TOUR=1` screenshot tour; README refreshed. D12 fixed. Bench = All +8–11 % on mesh steps from heap vertex placement (D26) → S9.1 | `ACTION_CTX_MENU` with fixed menu actions; menu navigation, START, the debug shortcuts and benchmark abort read actions instead of the raw joypad; `action_chord_pressed()`; `_Static_assert(MENU_MAX_ITEMS >= ACTION_COUNT)`. | `action.c/h`, `menu.c`, `demo_scene.c`, `debug_menu.c`, `benchmark_scene.c` | Host `test_action.c` covers contexts and chords; menu, D-Up/D-Down and Start behave as before on the A3D |
| S9.1 | **Mesh geometry by colour** (D26) | ✔ verified-hw 2026-09-25, partly met. `mesh_finalize()` places every geometry block in a D-cache window (0x0520–0x0F1F, `engine/hot.h`) clear of the render stack and the pinned data; `hot_data.py` checks the window against the mesh and shadow phases; `scene_init()` restarts the placement, so a scene's meshes take the same colours after every reset. Added: `INPUT_SYNC_AUTO`, the new default, which waits for the vblank's read only while the CPU work is under 70 % of the budget (Bench = Latency: Low keeps up with Classic near the budget, 59.8 vs 59.9 FPS, and keeps 2 vblanks of lag in light scenes). Bench = All vs S9: 0 regressions, mesh steps −6 to −7 %, objects 32 56.1 → 59.7 FPS. vs S8: mesh steps +2.3–3.1 %, but particles +7–9 % (D37) and textures +5–6.5 % (cold upload path, unpinned `Mesh` structs) remain, and a `LAYOUT_PAD=448` build is 2–6 % faster, not within ±1 %. Found D37 and D38 | `mesh_finalize()` places each geometry block (vertices, indices) on D-cache colours clear of the render stack and the pinned render data, so a static-data change no longer moves mesh timings; checked in CI | `mesh_build.c`, `tools/hot_data.py` | Bench = All back to S8 or better, and a `LAYOUT_PAD=448` build within ±1 % |
| S10 | P2.9 **Particle completeness** (D13) | ✔ verified-hw 2026-09-25. `blend_mode` honoured: `particle_batches()` (host-tested) groups the emitters' slices by mode once per frame, and `particle_draw()` draws the alpha batch, then the additive one, changing only the blender; fog thins alpha particles and darkens additive ones. The demo's smoke bursts with the fire and looks translucent on the A3D; RDP Check clean after its start-up frame. Bench = Particles: 128 alpha and 64 + 64 cost the same as 128 additive (4.69 / 4.70 / 4.68 ms), particle steps −1.7 to +2.7 % vs S9.1. `BENCH_PROF` gained `particle_us` and `rsp_wait_us` (libdragon's RSP-wait accounting). Mesh steps +3–5 % from layout (D37), not S10's code | Honour `blend_mode` (additive, or alpha via `RDPQ_BLENDER_MULTIPLY`), batched per mode; document that point spawn already works; add a smoke effect to the demo. | `particle.c/h`, `demo_scene.c` | Smoke renders translucent on the A3D; validator clean; PARTICLES bench unchanged |
| S11 | P2.10 **Physics on hardware** (D16) | ✔ verified-hw 2026-09-25. The host tests run the demo's ball in the demo's layout at dt = 1/60, 1/30 and the NTSC frame times: at rest in 2.23 s at every rate, never below the platform's top, and a ball at terminal speed does not tunnel through the 15-unit platform. They found D39 (`grounded` flipped every step at rest), fixed with a resting-contact rule. The demo logs `BALL,rest` rows; on the A3D the ball rests in 2.22–2.23 s at 60 and at 30 FPS with 4 bounces each, as in the host simulation | Ball test at 60 and 30 FPS on the A3D with the new `dt`; host physics tests at dt = 1/30 as well as 1/60. | `tests/host/test_physics.c` | Ball comes to rest within 5 s, no tunnelling, same behaviour at both rates |
| S12 | P2.11 **Hygiene + docs** (D22) | ✔ done 2026-09-25 (docs and CI; no hardware change). `grass_tex.png` removed (D22). `tests/host/build/` is covered by the `build/` ignore. AUDIO.md, PARTICLES.md and ENGINE.md were written in S4b, S3 and S6, and MENU_SYSTEM, INPUT and PHYSICS were updated in S5, S9 and S11. An audit of MENU_SYSTEM, SCENE_SYSTEM, RENDERING, UI and ARCHITECTURE against the code fixed the frame-loop order, init ownership, the UI render modes and blending, and style registration (Billboards was accurate); it found D40. `BENCH_LAYOUT` now also logs where the RDRAM buffers are (D37) | Drop or use `grass_tex.png`; ignore `tests/host/build/`; new AUDIO.md, PARTICLES.md, ENGINE.md; fix MENU_SYSTEM.md (16 options, `menu_item_set_disabled`, single-tab header, `menu_add_item` signature), SCENE_SYSTEM, INPUT, PHYSICS, RENDERING, ARCHITECTURE (Billboard section); CLAUDE/README. | docs, `.gitignore`, `assets/` | Link check clean; CI green |
| S13 | **Phase 2 exit** | ✔ verified-hw 2026-09-25. Bench = All against the start reference: all 26 steps faster (−7 to −55 %), 0 regressions; Bench = UI 0 regressions vs S6.4; Reset Soak ×10 0 B; quiet view 4.1–4.7 ms from the BOOT rows. Exit criteria in §6.3 (all met except the total heap); stage log in §6.5. The README screenshots from S9's tour stay current | Full benchmark (All) and demo-view dumps on the A3D compared with the start reference; BENCHMARKS "post-hardening" rows; canonical-view screenshots; statuses here and a Phase 2 stage log (same format as §5.15). | BENCHMARKS.md, ROADMAP_v2.md | §6.3 exit criteria |

### 6.2 Why this order

S0 first so every later claim can be measured, and so D18 is reproduced without the validator before anything touches frame pacing. S1–S4 are small, local fixes (leaks, correctness, hot paths, memory) whose effect shows cleanly in the benchmark. S5 removes the biggest avoidable CPU cost before S6 changes the loop, so the pacing work isn't confounded by text overruns. S6 comes before S7–S9 because those refactors all touch `main.c` / scene setup, which S6 restructures. S10–S12 finish completeness, hardware verification and docs; S13 closes the phase against the start reference.

### 6.3 Exit criteria

- Defect register: D1, D3, D5, D6, D8–D14, D16, D19–D23 fixed; D18 root-caused and fixed or mitigated (documented in HARDWARE.md).
- Reset Soak ×10 heap delta 0 B; heap after demo init ≥ 90 KB lower than 913 KB.
- Demo quiet-view CPU ≥ 15 % lower than 8.0 ms; menu-open frames never exceed 16.7 ms with the validator off.
- No benchmark step regresses by more than 5 %; SHADOWS projected ≥ 40 % faster; the OBJECTS ceiling is reported (the +25 % goal is aspirational here — the vertex cache in P3.1 is the big win).
- `demo_scene.c` holds no menu tables; one input path; CI green; docs updated.

**Results (S13, 2026-09-25; BENCHMARKS.md "Phase 2 exit"):**

| Criterion | Result |
|---|---|
| Defect register: D1, D3, D5, D6, D8–D14, D16, D19–D23 fixed; D18 root-caused and fixed or mitigated | ✔ All fixed. D18 is root-caused: the validator tears the display (DEBUGGING.md, HARDWARE.md) |
| Reset Soak ×10 heap delta 0 B | ✔ 0 B (964,592 → 964,592 B) |
| Heap after demo init ≥ 90 KB lower than 913 KB | ✘ **Not met as written:** ~866 KB after init (−47 KB); 964,592 B once the menu has been opened. The mesh memory the target was set for fell 101 KB (S4, D8). S5 then spent 98 KB on the menu's text cache (menu 4.07 → 0.31 ms per frame), and S9.1 ~22 KB on colour placement. Phase 3: free or shrink the cache while the menu is closed, and pool the geometry blocks |
| Demo quiet-view CPU ≥ 15 % lower than 8.0 ms | ✔ 4.1–4.7 ms (−41 to −49 %), with the test sphere the start did not have |
| Menu-open frames ≤ 16.7 ms, validator off | ✔ In the demo, by composition (not measured there directly): the quiet view (~4.5 ms) plus the worst menu frame (a tab switch re-renders its text, ~7.7 ms) comes to ~12 ms. In Bench = UI's heavier scene (floor + 16 pillars, ~9.8 ms) those frames reach 16.3–17.5 ms, unchanged since S5.3 |
| No benchmark step regresses > 5 % | ✔ All 26 steps faster (−7 to −55 %) |
| Projected shadows ≥ 40 % faster | ✔ −55 % (40.5 → 60 FPS) |
| Objects ceiling reported | ✔ 60 FPS through 24 pillars (9.6 ms, ~380 triangles drawn); 32 at 58.6 FPS (D38), 48 at 39.4, 64 at 29.7 |
| No menu tables in `demo_scene.c`; one input path; CI green; docs updated | ✔ S8, S9; CI green; S12 audit |

Carried into Phase 3: D26's remaining placement effect (`Mesh` structs, per-object data: the vertex cache P3.1 removes the triangle loop's mesh reads), D37 (per-primitive costs that move with the build; the `BENCH_LAYOUT` RDRAM row is there to compare builds), D38 (the audio mix waiting for the RSP near the budget; fixed in Phase 3 S2a), D40 (menu cursor with every item disabled), and the heap items above. *(2026-12-04: D26 fixed in Phase 3 S3b, D37 in Wave 2, D40 in S12b; of the heap items, the menu's text cache is freed while the menu is closed (S12b, −98 KB) and the geometry blocks share pages (S12c-2, −13 KB in the Legacy scene); whether the heap meets Phase 3's budget is S14's measurement, §7.6.)*

### 6.4 Hardening test plan

**Stage gate** (every stage, before its commit):
1. `libdragon exec bash tools/ci_build.sh` passes: both ROMs with no compiler warning, host tests, ROM/RAM budgets, hot-text layout (`tools/hot_text.py`, D25) and hot-data layout (`tools/hot_data.py`, D34).
2. ares smoke test: boots, menu works, the change is visible where applicable.
3. A3D checklist (§11.2) for the areas touched; the user runs it on the console and reports.
4. Benchmark compare: run the affected bench kinds (or All) and `python tools/bench_compare.py <previous>.csv <new>.csv`. No regression above 5 % unless the stage intends it; the compare output goes into the commit message. Timings move with code and data layout (D25, D26): when a render change lands near the limit, compare old and new code inside one ROM (the S2 Mesh A/B, commit 44203e6) before drawing conclusions.
5. The stage-specific proof from the matrix below, recorded as a BENCHMARKS row.

**Test matrix:**

| Stage | Automated (host / CI) | Engine tool on the A3D | Visual check on the A3D |
|---|---|---|---|
| S0 | — | OVERLOAD bench; Reset Soak | flicker with the validator **off**? |
| S1 | — | Reset Soak delta 0; Memory page | textures intact after resets |
| S2 | `test_mesh.c`: winding of every built-in mesh, group planarity, sphere visible from 8 sides; `hot_text.py` | Stats `tris_culled_backface`; Objects bench + same-ROM Mesh A/B | sphere visible from every side; shading vs ares |
| S3 | collision with sparse slots; particle update | SHADOWS / PARTICLES / OBJECTS benches; Profiler page | shadows unchanged |
| S4 | mesh builder keeps data after `mesh_finalize()` | Memory page heap after init | scene unchanged |
| S4b | `test_audio.c`: voice stealing, positional gains | Bench = All; Bench = Audio; Reset Soak ×3, Menu Sweep, 30-minute soak | music fade-in, menu sounds, bounce panning, Sound tab volumes and mute |
| S5 | — | Profiler `hud` and `menu` slots; menu open with RDP Check on | text identical; no flicker |
| S6 | frame-time histogram test for single-mode pacing | Frame page histogram; 30 FPS `limiter`; OVERLOAD | no tearing/flicker at 30 and 60 FPS |
| S7 | `test_scene.c` | Stats colliders / pairs | ball shadow |
| S8 | settings table-size test | — | every menu item + Cancel |
| S9 | `test_action.c` contexts and chords | — | menu nav, D-Up/D-Down, Start |
| S9.1 | `test_mesh.c` placement (colours in the window, packing, same colours after a reset); `hot_data.py` geometry window | Bench = All plain and `LAYOUT_PAD=448`; Bench = Latency | — |
| S10 | `test_particle.c`: batches by blend mode | validator on; Bench = Particles additive, alpha, mixed | smoke translucency |
| S11 | `test_physics.c`: the demo's ball at 1/60, 1/30 and NTSC frame times (rest time, tunnelling, `grounded` at rest, steps against time) | `BALL` rows (launch to rest) | ball at 30 and 60 FPS |
| S12 | link check; CI | — | — |
| S13 | full CI | benchmark All + demo dumps | full demo walk-through |

**Regression guard:** each stage commits its benchmark CSV under `docs/benchmarks/` (`<date>-p2-s<N>-debug-a3d.csv`), and that file becomes the comparison point for the next stage (a moving baseline). The 2026-09-23 baseline stays the reference for the S13 exit comparison. Phase 3 started from `docs/benchmarks/2026-09-25-p2-s13-all-bootbench-debug-a3d.csv`; since the console's timing mode changed (D41) its reference is that build measured again, `docs/benchmarks/2026-12-02-p3-start-p2s13-all-bootbench-debug-a3d.csv`.

### 6.5 Phase 2 stage log

How Phase 2 ran, stage by stage. Each stage was built in both variants and passed `tools/ci_build.sh`. It was checked in ares, uploaded to the SummerCart64, tested by the user on the Analogue 3D with boot-to-benchmark runs captured over USB, then committed. Timings moved with code and data layout more than with most changes (D25, D26, D33–D35, D37), so several stages are as much about measurement as about features.

| Stage | Commit | What shipped | What the A3D test showed | Defects |
|---|---|---|---|---|
| S0 · Measurement prep | 21bb1ef | Reset Soak, Menu Sweep, Overload bench, test sphere | Reset Soak +13.5 KB per reset; late frames alone don't flicker | D1 reproduced |
| S1 · Resource lifecycle | 492d034 | scene-declared textures; `texture_init()` keeps its slots | Reset Soak ×10: 0 B | D1, D21 fixed |
| S2 · Renderer correctness | 44203e6, 95e2d40 | exact back-face cull, group normals, alpha compare per material; hot-text block and `hot_text.py`; a same-ROM Mesh A/B | sphere visible from every side; RDP capture 0 warnings; the first triangle loop shared all of `rdpq_triangle_rsp`'s I-cache lines (+38 %) | D3, D5, D24 fixed; D25 found and fixed |
| S3 · CPU hot paths | 7bf62f3 | camera dirty flag, shadows transform each vertex once, particle emitter index, bounded collision loops, sky replaces the clear, settings applied on change | projected-shadow pass −69 %, particles −34 % at 128, textures −30 % | D6, D14, D23 fixed |
| S4 · Mesh right-sizing | d223c06 | `mesh_finalize()`: exact-size geometry | demo heap −101 KB; Bench = Layout: data placement moves mesh timing 4–8.5 % | D8 fixed; D26 characterised |
| S4b · libdragon upgrade, sound module | f8f98c8, 27adf26 | libdragon preview `39d0d6096`; `snd_*` module (crossfades, 8 voices, positional sound, volume ramps), mixing after `display_get()`, Bench = Audio | no RSP crash in ~40 min; music 2.07 → 0.48 ms per frame | D28, D29, D30 fixed; D31 worked around |
| S5 · UI core, HUD, dialog | b1c757e, b72644e, 531072e | cached text layers, three UI styles, menu model and view, HUD panels, dialog runner and text box, Bench = UI | open menu 4.07 → 0.31 ms per frame; HUD ~0.6 ms; dialog 0.30 / 0.53 ms | D18's trigger removed |
| S6 · Engine core, pacing, hot data, D18 | 675b0e1, c73c13c, de379d8, 3439b6f, 33e4230 | `engine.c`, `engine_config.h`; display FPS limit and dt; presented-frame tracking; the render path's data pinned (`hot_data.ld`, `hot_data.py`); torn-frame counter | every 60 FPS frame on time; the A3D runs slow for ~7.5 s after reset; the validator tears the display | D9, D19, D33, D34 fixed; D18 root-caused; D32 mitigated |
| S7 · Scene owns physics | 87270f9 | `Scene.physics`, objects own colliders and bodies, object flags | the ball is shadowed and selectable; mesh steps +6–9 % from layout | D11, D20 fixed; D35 found |
| S7.1 · Per-object draw path pinned | 0404bb7 | pinned camera and lighting copies, per-object loops and buffer switch; `LAYOUT_PAD` moves all unpinned code and data | 0 regressions vs S6.3 in both layouts | D35 fixed |
| S8 · Settings module | cb13d28 | the game's options as one table, typed accessors, change tracking | walk-through, Cancel and Menu Sweep clean | D10, D27 fixed |
| S9 · Input unification | a5ebd27 | input core, 4 players, action contexts, low-latency pacing, lag measurement; screenshot tour | lag 3 / 2 / 1 vblanks; a second controller; mesh steps +8–11 % from heap layout | D12, D36 fixed |
| S9.1 · Geometry by colour | 67e880f | mesh geometry at fixed D-cache colours; `INPUT_SYNC_AUTO` | mesh steps −6 to −7 % vs S9; objects 32 56.1 → 59.7 FPS | D26 geometry fixed; D37, D38 found |
| S10 · Particle blend modes | e5b07c9 | alpha and additive batches, demo smoke, `rsp_wait` slot | smoke translucent; alpha costs what additive costs | D13 fixed |
| S11 · Physics on hardware | 3fc4f20 | frame-rate host tests, resting contact, `BALL` rows | the ball rests in 2.22–2.23 s at 60 and 30 FPS | D16 fixed; D39 found and fixed |
| S12 · Hygiene and docs | 045e8f0 | unused texture removed, docs audited against the code, RDRAM placement row | — | D22 fixed; D40 found |
| S13 · Exit | 9fe0905 | benchmark and demo measurements against the start reference | all 26 steps faster (−7 to −55 %), quiet view −41 to −49 %, 0 B over 10 resets | — |

---

## 7. Phase 3 — Graphics features independent of Tiny3D — status: ✔ complete 2026-12-04 (S0 2026-09-25 to the exit S14 2026-12-04; stage log in §7.9)

Phase 3 starts from what Phase 2 measured. The CPU triangle path, the audio mix's RSP wait (D38) and the layout effects (D26, D37) come first; then a Blender runtime-asset workflow; then the graphics features. Decisions (2026-09-25):
- **Performance first.**
- **Blender content arrives as runtime assets:** JSON exported through the Blender MCP server, built into ROM files the engine loads, previewed in a mesh viewer scene. Level layout export comes later.

Start reference: the Phase 2 exit build (`9fe0905`), measured on 2026-09-25 (`docs/benchmarks/2026-09-25-p2-s13-all-bootbench-debug-a3d.csv`) and again on 2026-12-02 in the console's current timing mode (`docs/benchmarks/2026-12-02-p3-start-p2s13-all-bootbench-debug-a3d.csv`, 3Dos 1.7.0 Unleashed+; D41). The second file is the one the exit compares against.

### 7.1 Candidate list with honest feasibility (written before Phase 2; current status in §7.2 and §7.3)

The table is the list as written before Phase 2. Its **When** column now also says what became of each item (S14a, 2026-12-04): the stage that delivered it, or that it was restated, dropped or left for Phase 4; the results are in §7.3.

Ratings: **High** = known technique, fits TMEM/RAM/RDP with today's data; **Medium** = feasible with a measurable cost or constraint; **Experimental** = needs a spike before committing. "CPU path" = the current `mesh_draw()` layers, which stay CPU-rendered under Tiny3D for floor, particles, billboards, shadows, HUD.

| Feature | Feasibility | Needs T3D? | When | Cost / constraint |
|---|---|---|---|---|
| Post-transform vertex cache (each mesh vertex transformed once, not per triangle corner) | High | No | P3.1 (S3) → **done** S3a (2026-09-25), S3b (2026-12-02) | vertices are shared only within a face group, and the triangle submission costs more than the transforms: S1 measured submission at 55 % of a pillar's `mesh_tris` and 27 % of a sphere's, so −13 to −21 % is expected on pillars and −16 to −22 % on spheres (the earlier −40–50 % estimate predates the measurement). **Measured S3a:** −25 % on pillars and −31 % on spheres per drawn triangle in one ROM; prerequisite for Gouraud |
| Per-vertex Gouraud lighting (`TRIFMT_ZBUF_SHADE(_TEX)`, `RDPQ_COMBINER_SHADE`/`TEX_SHADE`) | High | No | P3.2 (S5) → **done** S5 (2026-12-02) | `MeshVertex` already stores a normal; +1 normal transform + Blinn-Phong per unique vertex (≈1 ms for 500 verts with 4 lights); smooth normals needed in `mesh_defs` |
| Sprite animation (Feature 8) | High | No | F8 (S7) → **done** S7a (the logic, 2026-12-03), S7b (drawn, 2026-12-04) | sheets: 64×32 RGBA16 = 4 KB fills TMEM → use CI4 (128×32 = 2 KB + 32 B TLUT) or `rdpq_tex_upload_sub` per frame |
| TMEM residency manager + CI4 textures | High | No | P3.3 (S6) → **done** S6 (2026-12-03); "zero per-frame uploads" restated, as not reachable while text, HUD blits and the panorama write TMEM every frame: at most one upload per distinct texture | 32×32 CI4 = 512 B + palette: all six cube faces, both billboards and a sprite sheet fit in 4 KB at once → zero per-frame uploads in the demo; `mksprite --format CI4`, `rdpq_tex_multi_begin/end` |
| Texture atlas for billboards/particles | High | No | in P3.3 (S6) → **not built as an atlas**: S6 left it out (CI4 makes each billboard texture 512 B); a sprite sheet that fits TMEM whole does the job for animated billboards and textured particles since S7b | same TMEM math; UV sub-rects |
| TTF fonts via `mkfont` (`rdpq_font_load`) | High | No | P3.6 — **done in Phase 2 S5.1** | `FONT_UI_MONO` / `FONT_UI_VAR` from `assets/fonts/`; still missing: a builtin fallback and a recorded ROM delta |
| VI options: `FILTERS_RESAMPLE_ANTIALIAS(_DEDITHER)`, `GAMMA_CORRECT(_DITHER)`, `rdpq_mode_dithering` | High | No | P3.5 (S11) → **done** S11a (2026-12-03): VI filter and gamma; RDP dithering left out (a render-mode change in pinned code) | menu items + a measured table; AA/dedither cost RDRAM bandwidth, visible in `PROF_WAIT_DISPLAY` / RDP busy |
| Decals & Z modes (`ZMODE_DECAL`, `rdpq_mode_zoverride`) | High | No | P3.4 (S8) → **done** S8 (2026-12-03) | replaces manual Z-bias tricks for shadows; trivial RDP cost |
| Skybox: yaw-scrolled 2-D panorama via `rdpq_tex_blit` | High | No | P3.7 (S9) → **done** S9 (2026-12-02): a 1280×64 CI4 band in copy mode with hand-made TMEM loads, not `rdpq_tex_blit` | replaces 60 fill rectangles; a 256×64 CI4 panorama is 8 KB in ROM; textured 3-D dome is Medium (more tris, fog interaction) |
| Sorted transparency pass (back-to-front translucent objects + alpha particles) | High | No | P3.8 (S8) → **done** S8 (2026-12-03) | insertion sort over ≤ 32 objects per frame; Z-write off for translucents |
| Dynamic / animated point lights + radius culling | High | No | P3.13 (S10) → **done** S10 (the animation, 2026-12-02); point lights culled per object by their reach since S5 | animation is free; per-vertex lighting makes it look right |
| UV scroll / water | High | No | P3.9 (S11) → ✔ S11b (Wave 6, 2026-12-04): repeat and scroll by tile origin, the pond's two layers | per-frame UV offset; a second layer needs a second tile resident (fine with CI4) |
| 2-cycle combiner effects: detail/multi-texture, fake specular map, sphere-map environment (view-space normal → UV on the CPU) | Medium | No | P3.9 (S11, after S5) → ✔ S11b (Wave 6, 2026-12-04) built the detail texture only; the specular map and the sphere-map environment are not planned | two tiles resident; 2-cycle halves fill rate on those triangles — measure with FILLRATE |
| Mipmapping (`mksprite --mipmap`, `rdpq_mode_mipmap`, `tex_mipmaps`) | Medium | No | P3.10 (S11) → ✔ S11b (Wave 6, 2026-12-04), restated: mipmaps on a textured ground mesh's material, because the engine's floor is untextured | 32×32 RGBA16 chain = 2.7 KB; needs 2-cycle and correct LOD (W is already computed); fixes floor shimmer |
| LOD switching (distance-based mesh swap) | High | No | P3.12 (S10) → **done** S10 (2026-12-02) | `MeshLOD { const Mesh *lod[3]; float dist[3]; }` on the object |
| Full-screen fade / colour grade (blended full-screen rectangle) | High | No | P3.11 (S9) → **done** S9 (2026-12-02), at 1.6 ms of RDP rather than the estimate: no single blended full-screen pass is cheaper, so the grade is off by default | ≈0.5–1 ms RDP; transitions already draw such a rectangle |
| Cheap bloom / motion blur via framebuffer-as-texture (chunked `rdpq_tex_blit`, downsample, additive) | Experimental | No | P3.11 spike (S9) → **no-go** in S9 ([SKY.md](SKY.md)) | ≈40 TMEM-sized blits per full-screen pass → 2–4 ms RDP; previous-frame reads need the triple-buffer index; likely 30 FPS only |
| 640×480 interlaced / 512×240; anamorphic widescreen via `vi_set_xscale` | Medium (widescreen: High) | No | option → **not taken up** in Phase 3: the screen stays 320×240, which the pinned render code folds into its arithmetic (S11a; [CONFIG.md](CONFIG.md#the-screen-resolution)) | 640×480×16-bit ×3 = 1.8 MB FB + 614 KB Z → needs the Expansion Pak (the Analogue 3D reports one) and halves the CPU raster budget; widescreen via VI scaling is free |
| Render-to-texture shadow maps projected in 2-cycle | Medium / Experimental | No (works on both) | after T3D | second pass of casters into a 32×32 surface; affordable once T&L is on the RSP; no stencil → no shadow volumes |
| Occlusion / portal culling | Medium | No | after T3D | only pays off with large authored scenes (Fast64 custom properties) |
| Terrain heightmap | Medium (CPU) / High (T3D) | prefer T3D | after T3D | CPU path limited to ≈16×16 visible chunks |
| Instancing | T3D-only | Yes | after T3D | matrix stack + shared vertex buffers |
| Profile-guided optimisation (GCC `-fprofile-generate` / `-fprofile-use`) | Experimental | No | P3.14 spike (S13) → **dropped** 2026-12-04 (§7.3) | the GCC 16 toolchain ships `libgcov` with `__gcov_info_to_gcda` and `-fprofile-info-section`, the embedded path (no file system: counters streamed over ISViewer/USB); profiles can be gathered in ares, since branch counts do not depend on timing. Costs a two-pass build and profiles that go stale with every change; libdragon needs the same treatment for the rdpq path; `n64.ld` does not group `.text.hot` / `.text.unlikely`. Expected gain: a few % in branchy CPU code (update, UI, collision), little in the FP transform |

### 7.2 Where Phase 3 started (2026-09-25)

What Phase 2's exit run and a code audit showed at the kickoff (each point with what became of it; the table's "Builds on" column is the state at the kickoff, its status column is current on 2026-12-04):
- **The CPU triangle path.** At 16 pillars, `mesh_tris` (transform and submission in `mesh_draw`) is 4.66 of 6.43 ms: about 18 µs, ~1,700 cycles, per drawn triangle. libdragon's `rdpq_triangle_rsp` converts every corner itself and writes ~26 uncached words per triangle (`rdpq_tri.c`), so a vertex cache removes only the engine's transform share. *Since:* 10.8 µs per drawn triangle after S2 (no command-buffer switches) and S3 (the vertex cache); 9.0 µs in the reference timing mode since D37 was fixed (Wave 2).
- **Vertex reuse.** Meshes share vertices only within a face group (flat normals duplicate vertices per face): a pillar's visible groups need ~25 vertices for ~47 corners, a sphere band 14 for 36. That gives the estimate in §7.1.
- **D38.** From 32 pillars up, the audio mix waits 3–10 ms per frame for the RSP. The wait tracks the previous frame's RDP time rather than the Z-clear fence, because the mix is queued before the fence. libdragon's RSP spins on the RDP inside several commands and takes high-priority work only between them. `mixer_try_play()` mixes without waiting while audio is queued, and `AUDIO_BUFFERS 4` is really a latency: ~160 ms, which the mixer cuts into 7 buffers of 512 samples. *Since:* fixed in S2a; the cause was libdragon's SYNC_FULL hold, the fix the frame queue.
- **Layout.** The mesh phase uses 14.5 of the 16 KB I-cache. The shadow scratch's D-cache colours (0x0F20–0x151F) are free while meshes draw. Per-primitive costs still move 5–13 % between builds (D37). *Since:* the mesh phase was 15.1 KB (~350 bytes spare) at S3b and down to about 110 spare bytes after S5; since Wave 5 WC8 moved the per-object loops into the engine it has about 600 (debug build, BENCHMARKS.md "WC8"). The vertex cache took the colours 0x1120–0x173F, and D37 is fixed (Wave 2).
- **Blender MCP** tools load only in Claude Code sessions started after the server is registered. Blender-assisted work runs in a session with Blender open ([BLENDER_MCP.md](BLENDER_MCP.md)).

| Item | Status | Builds on |
|---|---|---|
| Item | Status (2026-12-04) | Builds on (2026-09-25) |
|---|---|---|
| P3.1 vertex cache | **done (S3a, S3b)** | per-corner transform in `mesh_draw`; the projected shadows' pinned once-per-vertex scratch |
| P3.2 Gouraud | **done (S5)** | the fog path already uses `TRIFMT_ZBUF_SHADE(_TEX)`, with one colour per triangle; the sphere already has smooth normals |
| P3.3 TMEM + CI4 | **done (S6)**, acceptance restated (§7.6) | repeat uploads skipped within one draw only (Phase 2 S3); RGBA16 only |
| P3.4 decals | **done (S8)**: shadows as decals where a scene opts in (`floor_shadow_decal()`), decal mesh groups; the floor keeps its bias, now `FLOOR_Z_BIAS` | manual Z-bias tricks for the shadows (§7.1) |
| P3.5 VI options | **done (S11a)**: VI filter and gamma; RDP dithering left out | `display_init` in `engine.c`; libdragon's `display_change()` |
| P3.6 TTF fonts | **done (Phase 2 S5.1)**; a game's own fonts since Wave 5 WC3 (`text_load_font()`) | builtin fallback and ROM delta missing |
| P3.7 skybox | **done (S9)** | 60 screen-fixed fill strips |
| P3.8 transparency | **done (S8)**: translucent materials, objects ordered back to front | particles batched alpha → additive (Phase 2 S10), after every object |
| P3.11 post-fx | **done (S9)**: grade and fade as one blended rectangle each (1.6 ms of RDP); bloom no-go | the scene transition fade |
| P3.12 LOD, P3.13 animated lights | **done (S10)** | — |
| F8 sprite animation | **done (S7a, S7b)** | — |
| P3.9 material effects, P3.10 mipmaps | ✔ S11b (Wave 6), verified-hw 2026-12-04 | — |
| P3.14 PGO | dropped 2026-12-04 (S13) | — |

Bench = All uses 28 of the benchmark's 32 step slots, so Phase 3's measurement kinds run on their own (S12a raised the limit to 48 and let one boot run several kinds).

### 7.3 Stages

Each stage is one commit (a/b sub-stages allowed) and passes the stage gate of §6.4. Since 2026-12-02 the stages are grouped into **waves** (the Wave column): the stages of a wave are developed in parallel in git worktrees, integrated one at a time and measured in one console sitting, one ROM per stage (§7.7). A wave holds at most one **hot-changing** stage (one that changes the pinned render path's layout), integrated last. Against the plan of 2026-09-25: S7 is split and moved behind S6 (its upload target needs S6's TMEM owner), S10 moved up beside S5, S11 and S12 are split, and S12a is new. Moving baseline: each stage's Bench = All CSV is the next one's comparison point; the exit compares against the start reference.

| Stage | Wave | Work | Blender use | Status | Acceptance (A3D unless noted) |
|---|---|---|---|---|---|
| S0 · Kickoff | — | Commit the Blender MCP doc and exporter; this rewrite; stale doc numbers | — | ✔ done 2026-09-25 (docs) | link check |
| S1 · Measurement | — | `BENCH_MESH` kind (pillars and spheres, each also not submitted; mixed shapes with and without fog), `make HEAP_PAD=N` (D37 probe), golden RDP captures (§7.4) | — | ✔ verified-hw 2026-09-25. Submission is 9.1–9.6 µs per triangle: 55 % of a pillar's `mesh_tris`, 27 % of a sphere's. D37 is not RDRAM placement. 18 golden captures cover all four triangle formats. S3's sphere target revised to −15 %. Bench = All vs S13: 0 regressions (BENCHMARKS.md) | transform vs submit split and the D37 verdict recorded; S3's target set |
| S2 · Audio/RSP wait (D38) | — | split `rsp_wait`, snapshot SP/DP state at the mix; `BENCH_RSP` A/B: Z clear by RDP fill, async mix (`mixer_try_play`), both; `snd_starved` counter. As built: the frame queue (§7.4) | — | S2a ✔ verified-hw 2026-09-25: frame queue + async mix are the defaults, the RDP Z clear was dropped (no gain). Bench = All vs S1: 0 regressions, −11 to −38 % CPU, objects 48 40.6 → 60 FPS, objects 64 30.6 → 40 FPS, `rsp_wait` 0; 0 audio gaps and 0 torn frames in All, Audio, Latency, Overload, UI; soak 0 B. Not met: lag unchanged (up to +1 vblank where the RDP's share is large) → S2b. The exit targets for 32 and 48 pillars are met. S2b ✔ verified-hw 2026-09-25: segmented submission measured and dropped (+3 % CPU, no less lag: the added lag is frames queuing ahead in the triple buffer once the CPU keeps up; Latency = Lowest is unchanged); the queues come from a pool and are released on scene switches (demo heap after the benchmarks 1,172 → 1,026 KB); Bench = All = S2a ±1.7 %; soak 0 B | objects 32/48/64 `audio_us` ≤ 0.3 ms, `rsp_wait` ≤ 1.0 ms; 32 pillars at 60 FPS with CPU ≤ 13.5 ms; no starvation in Audio, Latency, Overload; FILLRATE, lag and torn counts unchanged |
| S3 · Vertex cache (P3.1, D26) | — (S3b: 0) | per-group vertex ranges; each visible group's vertices transformed once into a pinned scratch that libdragon's triangle formats read directly (§7.4) | — | S3a ✔ verified-hw 2026-09-25: golden captures identical; in one ROM `mesh_tris` per drawn triangle −25 % on pillars (14.4 → 10.8 µs), −31 % on spheres (32.2 → 22.1 µs); Bench = All vs S2b 0 regressions, objects −13 to −18 %, objects 64 40 → 43.1 FPS. Not met: `LAYOUT_PAD=448` +2.0 to +3.7 % `mesh_tris`, +5–6 % CPU at 32–64 pillars (D26: the `Mesh` struct's face groups on the render stack's colours) → S3b. **S3b ✔ verified-hw 2026-12-02** (3Dos 1.7.0 Unleashed+): `LAYOUT_PAD=448` within +0.5 to +0.8 % on objects, +0.2 to +0.7 % on lights, ≤ +1.6 % on shadows (S3a in the same sitting: +4.0 to +8.0 %); vs S3a 0 regressions; golden captures identical; Bench = Mesh: reuse saves 27 % (pillars) and 32 % (spheres) per drawn triangle. Phase 3 start → S3b in the new reference: objects 16 6.13 → 4.44 ms, objects 64 34.4 → 60 FPS | golden RDP captures identical (`rdp_log_to_hex.py --golden`); `mesh_tris` per drawn triangle −12 % on pillars, −15 % on spheres, measured in one ROM against the current path; no step worse than +5 %; `LAYOUT_PAD=448` within ±2 % |
| S12a · Merge refactors | 0 | one `BENCH_KINDS` list generating the enum, names, descriptions and menu labels; new benchmark kinds in their own `bench_<kind>.c` behind an ops struct; `bench_draw_objects` table-driven, so new mesh variants cost no hot bytes; `MAX_STEPS` 48 and `MENU_MAX_OPTIONS` 24, overflow asserts; boot-bench playlist (`BENCH_KIND="ALL MESH"`); per-asset `mksprite` flags | — | ✔ verified-hw 2026-12-02 (3Dos 1.7.0 Unleashed+). Golden captures 24 of 24 identical; vs the anchor (S3b) 0 regressions (objects, lights, shadows +0.4 to +1.4 %, particles at most +0.06 ms); `LAYOUT_PAD=448` +0.8 to +1.3 % on mesh steps; `bench_draw_objects` 752 → 216 bytes, the mesh phase 14.6 KB (~900 bytes of I-cache spare, was ~350). The review found the new per-instance arrays on the stack's cache lines: pinned as one table at colour 0x0920 at integration | golden RDP captures identical; Bench = All vs S3b inside the gate; `LAYOUT_PAD=448` within ±2 % on mesh steps; sprites byte-identical |
| S4 · Blender runtime assets + viewer | 1 | JSON sources → `tools/mesh_build.py` → `rom:/meshes/*.mesh`; `mesh_load()`; exporter JSON mode with smooth normals; mesh viewer scene; `BENCH_ASSETS` (§7.4). Built as S4a (pipeline and loader) and S4b (viewer and `BENCH_ASSETS`) against a fixed loader contract, integrated as one ROM | template `.blend`; test meshes authored and exported through MCP, one of them over 3 KB of geometry | ✔ verified-hw 2026-12-02 (3Dos 1.7.0 Unleashed+). Bench = All vs the S12b ROM 0 regressions (−2.2 to +1.1 %); the loaded pillar +0.2 to +0.5 % of the C pillar in the same ROM (mesh slots equal within 3 µs); loads 0.7–6 ms per file; crate, barrel, rock and arch made in Blender 5.2.2 and shown in the viewer on the A3D; CI builds the meshes without Blender; 1,904 host checks. Large meshes: a 4 KB block costs nothing measurable, an 8.6 KB flat-shaded rock 27 µs per drawn triangle against the sphere's 20 (three vertices per triangle; placement cannot help, S5 can). Found: D43 | a Blender-made mesh shows in the viewer in ares and on the A3D; loaded pillar within ±2 % of the C pillar in the same ROM; CI builds meshes without Blender; a large mesh measured against the pillar (a block over ~3 KB reaches the vertex cache's colours) |
| S12b · Hygiene | 1 | D40 with a host test; the menu's text cache freed while the menu is closed (§6.3 heap item); the tools' self-tests in CI | — | ✔ verified-hw 2026-12-02 (3Dos 1.7.0 Unleashed+). D40 fixed; the cache (98,216 B) released on close: heap 926,000 B before the first open, 930,088 B after five open/close cycles (it stayed at ~1,024 KB before); the menu complete on its opening frame in all three styles, 0 frames shown late; Bench = All and UI 0 regressions (0.6–2.2 % faster: layout, a D37 data point); Menu Sweep clean; Reset Soak 0 B. Also fixed: an open menu with no player driving it after a reset or scene switch (soft lock). The tools' self-tests went into CI with S4. Found: D42 | heap with the menu closed ~98 KB lower; the menu-opening frame inside the budget in the demo; Bench = UI 0 regressions; Reset Soak ×10 0 B |
| S5 · Gouraud (P3.2) | 2 | `Material.shading`; per-vertex diffuse into the vertex records, specular per group, point lights culled per object; shaded formats also without fog | smooth test meshes; a Blender render with the same light as a reference | ✔ verified-hw 2026-12-02 (3Dos 1.7.0 Unleashed+). Smooth groups are lit per vertex (object space when the scale is uniform) and drawn with the shade formats; specular per vertex, not per group as planned (a group-wide highlight would look wrong on a curved group). **Flat path:** golden RDP captures 24 of 24 identical; Bench = All vs the S10 ROM +0.0 to +0.7 % on mesh, light and shadow steps; Bench = Mesh (forced flat) pillars +0.2 to +0.6 %, flat spheres +1.4 to +2.0 %. **Smooth against flat in one ROM:** spheres 0.93×, with fog 0.85×, with four point lights 1.08×, barrel 0.88×, 64 boulders 27.7 against 34.0 ms (0.81×); world space forced +38 %. **Layout:** plain against `LAYOUT_PAD=448` within ±0.3 % on mesh, light and shadow steps and ±0.5 % on Shade (the best result since the test exists: the D37 fix); the mesh phase is 15.6 of 16 KB of I-cache (debug), the pinned constants 380 of 448 bytes. Demo hero view 11.1 → 10.6 ms. Smooth meshes from Blender now cost what their vertex count suggests: 64 boulders with LOD off 27.2 → 22.9 ms | flat path within ±2 % (same ROM); smooth sphere ≤ 1.3× the flat sphere's CPU; demo p99 ≤ 16.8 ms |
| S9 · Skybox + post-fx (P3.7, P3.11) | 2 | yaw-scrolled panorama (gradient kept); colour grade; bloom spike with a go/no-go; the sky blit counts its own uploads and is a TMEM client S6 must know | rendered panorama strip | ✔ verified-hw 2026-12-02 (3Dos 1.7.0 Unleashed+). A 1280×64 CI4 horizon band over the gradient, copy mode, six hand-made TMEM loads a frame, tinted by fog and light through its palette: sky CPU 230 µs (the gradient alone 198), RDP +0.27 ms. Grade presets and the scene fade as one blended rectangle: 1.62 and 1.68 ms of RDP, **over the 1 ms target and not reachable** (76,800 blended pixels take 1.23 ms before overhead), so the grade is off by default. Bloom: no-go (docs/SKY.md); glow sprites → S7. Bench = All and UI vs the anchor 0 regressions (the texture steps +2.5 to +3.1 %, +5 % in the padded twin: the unpinned upload code). The panorama is a Blender render. Hot-neutral; the constants pin moved to 0x1E40 because this stage raised the render stack by 32 bytes | sky CPU ≤ 0.3 ms, RDP ≤ 1.5 ms; fade ≤ 1 ms RDP |
| S10 · LOD + animated lights (P3.12, P3.13) | 2 | `MeshLOD` distance switching, chosen in update (not in the pinned draw loops); flickering and moving point lights in a new `light_anim.c` | LOD chains by Decimate, exported as meshes | ✔ verified-hw 2026-12-02 (3Dos 1.7.0 Unleashed+). 64 boulders: LOD off 27.2 ms (36.6 FPS, 1,519 triangles), on 15.0 ms (60 FPS, 792): −48 % triangles, −45 % CPU; barrels −50 % / −45 %; selection 54 µs a frame for 64 objects (bands; 126 µs object by object), 21 level switches in a step, as in ares. Animated lights: 25.4 µs a frame for four (the 20 µs target missed by cache misses on cold code: 7.4 µs warm), the animated steps +0.3 to +0.8 % CPU. Bench = All vs the S9 ROM 0 regressions (±0.2 % but textures +2 %, layout). Demo: boulders with LOD and colliders, the sphere on a chain, options LOD and Light Anim. Chains from Blender (boulder 60 / 30 / 14, barrel 60 / 32 / 16 triangles). Hot-neutral | Objects 64 at ≥ 45 FPS or drawn triangles −40 %; lighting within ±5 %. Restated for the reference mode (the FPS figure was already met): LOD on ≥ 40 % fewer triangles and ≥ 25 % less CPU at 64 objects in one ROM, selection ≤ 0.1 ms, light animation ≤ 20 µs |
| S15 · Showcase scene | 2 (closing) | a second, richer scene on this wave's features, asked for by the owner: the cube as a relic in a bronze frame on a pedestal, a courtyard of Blender props with LOD chains, four animated lights, particles, the panorama, times of day with grades; a measured tour (`make SHOWCASE=1`); the object loop on the benchmark loop's I-cache lines (`ENGINE_HOT_LOOP_ALT`), the table in the engine's pinned block | relic cube, pedestal, column, torch and pine with levels (`showcase.blend`) | ✔ verified-hw 2026-12-02 (3Dos 1.7.0 Unleashed+). 60.0 FPS in all ten views, 8.3–11.1 ms of CPU (22 props, 390–560 triangles a frame, up to four lights and 38 particles), 0 B left after leaving (ares, ten rounds); ten pictures from the console; Bench = All of the final tree vs the S5 ROM: mesh steps +0.1 to +0.7 %; additive particles wrap into coloured squares on the console too, so the scene's effects are alpha-blended | every view at 60 FPS with CPU ≤ 13 ms; ≤ 900 drawn triangles; heap ≤ 200 KB over the baseline and 0 B left after leaving; Bench = All 0 regressions |
| S6 · TMEM + CI4 (P3.3) | 3 | per-asset format rule; TLUT in upper TMEM; one TMEM owner across draws; texture-sorted draw list; billboard atlas | palette-limited textures | ✔ verified-hw 2026-12-03 (3Dos 1.7.0 Unleashed+). The TMEM owner (`render/tmem.c`, pure, host-tested) knows what TMEM holds across draws; `texture_bind()` loads only a texture that is not resident and re-points TILE0 otherwise (`mesh_draw` keeps its size: one call changed). The cube faces, marker and tree ship as CI4 (bit-identical at RGBA5551), the crate stays RGBA16; text, UiLayer blits and the sky band invalidate. Tables can be grouped by texture (`texture_order_table`). Console: the Textures steps 16 → 1 / 2 / 4 / 8 uploads per frame and 7–22 % less CPU, RDP 1.23 → 1.08 ms; the Showcase tour 0.1 ms lower; golden RDP 24/24; plain against the padded twin within 2.1 %. **Not reachable as written:** a steady 0 uploads and "8 textures ≤ 4", because text, HUD blits and the panorama empty TMEM every frame (restated at the stage's start: at most one upload per distinct texture). No billboard atlas (CI4 makes both billboards 512 B) and no draw list for scene objects: S8 builds it on the documented hook | Textures 4 (CI4) steady at 0 uploads, Textures 8 ≤ 4; demo 0 uploads |
| S11a · Display options (P3.5) | 3 | VI filter, gamma and dither options through `display_change` (keeps D36's vblank-handler order). The resolution stays 320×240: `fill_records` uses the screen size as constants | — | ✔ verified-hw 2026-12-03 (3Dos 1.7.0 Unleashed+). Settings → VI Filter (Off / Bilinear / AA / AA+Dedither) and Gamma (Off / On / On+Dither), system options applied in every scene with the menu, through `display_change()` at a frame boundary (the display is never closed). Bench = Display: all twelve modes 60 s each at 60.0 FPS, no late or torn flip, the VI_CTRL register reads back every mode; CPU within 1 % of the default, RDP busy +0.05 to +0.08 ms in the AA modes. Bench = All 0 regressions; hot-neutral. Found: libdragon's `GAMMA_CORRECT` is the gamma-dither bit at this pin (the engine sets bit 3). RDP-side dithering and AA are render-mode changes in pinned code and stay out. The owner at the TV: AA is hardly different from Bilinear, de-dither smears slightly, and Off shifts the picture by about a pixel (D44) | each mode stable for 60 s; cost table |
| S7a · Sprite animation: logic (F8) | 3 | `anim_sprite.c/h` (frames, timing, events); sheet build rule; host `test_anim.c` | rendered sprite sheets | ✔ verified-hw 2026-12-03 (3Dos 1.7.0 Unleashed+). `assets/anim/<name>.json` → `tools/anim_build.py` → `rom:/anim/<name>.anim` (ANM1); `anim_sheet_load()`, `AnimSprite` (32 bytes, 16-byte aligned; fixed-point time, bit-identical at 60 FPS, 30 FPS and uneven vblanks; loop, once, ping-pong, backwards; events once per pass). Bench = Anim on the console: 0.92 µs per player per update at 128 players (target 1), a finished player 0.37 µs, events exactly as defined. Four sheets: a generated placeholder and three rendered in Blender (a turning gem, a flame, a sparkle; `assets/blender/sprites.blend`). Bench = All 0 regressions; hot-neutral. No renderer: S7b draws `anim_sprite_rect()` through S6's TMEM owner | host `test_anim.c`; sheets build in CI |
| S8 · Transparency + decals (P3.8, P3.4) | 4 | translucent objects back-to-front with Z-write off, sharing S6's draw list; `ZMODE_DECAL` for shadows | overlapping glass panes | ✔ verified-hw 2026-12-03 (3Dos 1.7.0 Unleashed+). `Material.transparency` (JSON `alpha`; MSH1 unchanged in version, old files opaque) draws a group blended, Z read without Z write, through a cold mode helper (`mesh_draw` 32 bytes smaller); scene objects order themselves back to front (`SceneObject.mesh`, `sort_offset`), table-driven scenes call `draw_order_table()` in their draw; `MATERIAL_DECAL` groups; shadows as decals per scene (`ShadowConfig.depth_mode`, `floor_shadow_decal()`; the lifted offset stays the default, so a game with its own ground keeps its shadows). Console: the sort 43–66 µs at 32 objects (worst frame 99–113), translucency +0.27 ms CPU and +0.97 ms RDP for 32 boxes, fog +1.6 ms more (2-cycle); Bench = All 0 regressions, golden RDP 24/24; plain against the padded twin within 1 % on All, 3–5 % on the translucent steps (the cold mode helper). `glass_panes.mesh`; Bench = Alpha. Review: one must-fix (shadows had come to depend on the engine's floor) and eight should-fix | correct from all angles; sort ≤ 0.1 ms at 32 objects; no Z-fighting at grazing angles |
| S12c · Hygiene | 4 | geometry blocks pooled and large blocks placed (§6.3 heap item; D26's per-object remainder); a Start-menu driver shared by the demo and the viewer; the vertex-group split in `mesh_build.py` and `mesh_finalize()` (a 42-vertex smooth group became 85 vertices in three groups); docs audit | — | in two stages. **S12c-1 ✔ verified-hw 2026-12-03** (3Dos 1.7.0 Unleashed+): D42 and D43 fixed, D44 explained, the Start menu in the mesh viewer (the shared driver existed since the Wave 3 base); Bench = All, UI and TMEM 0 regressions, `tex_early` 0, Reset Soak 0 B; hot-neutral. **S12c-2 ✔ verified-hw 2026-12-03:** a group over 32 vertices is split into parts grown over adjacent triangles, the same in `mesh_finalize()` and `tools/mesh_build.py` (the 42-vertex boulder: 3 groups and 85 vertices → 2 and 53; every shipped `.mesh` byte-identical); the geometry blocks of one pass through the colour window share a page (colours unchanged; the Showcase's meshes 59.0 → 46.6 KB, the Legacy scene −13.2 KB); Bench = All, Mesh, Assets and LOD 0 regressions; hot-neutral. *The acceptance (heap inside the declared budget) has no recorded result: S14 measures it (S14a note, 2026-12-04; §7.6)* | heap inside the declared budget (§7.6) |
| S7b · Sprite animation: renderer (F8) | 4, own sitting | animated billboards and particles on S6's TMEM owner and CI4 atlas (frames by sub-surface upload where a sheet is not resident) | sprite sheets | ✔ verified-hw 2026-12-04 (3Dos 1.7.0 Unleashed+). `render/anim_texture` (a sheet with its sprite in a slot), parts of a sheet in the TMEM owner, `BillboardData.anim/.sheet`, `ParticleEmitterDef.sheet/.clip/.anim_time` (frame from the particle's age, half-texel inset, one bind per emitter slice), Bench = Sprites, the Showcase's torches on `flame16`, the Legacy crystal. On the console: Bench = All 0 regressions plain and pad448 (at most 0.07 ms a step); uploads per frame = whole sheets on screen; an animated billboard of a whole sheet 85–108 µs (static 89–92), of an oversized sheet 118–208 µs; a textured particle 22.9 µs (flat 14.2); the Showcase's torch views +0.22–0.27 ms, 60 FPS; golden RDP 24 of 24. Three review rounds; its first console run found D47 | uploads per frame ≤ distinct sheets on screen; the particle steps inside the gate |
| S11b · Material effects (P3.9, P3.10) | 6 | S11b-base first: benchmark kinds can be boot-only (off the Debug menu, which holds 23 of 24). Then UV scroll by tile offset; a 2-cycle detail texture; mipmaps on a textured ground mesh material (the engine's floor is untextured, so the "floor mipmaps" of the first plan are restated); Bench = Material | water and detail textures | ✔ verified-hw 2026-12-04 (hot-changing in the warm block only: 5,664 → 7,488 B, seven per-draw functions; the hot block, the pinned data and the anchors identical; golden RDP 24 of 24 in ares, before and after the review's fixes; on the console Bench = All, Mesh, Textures, TMEM, Alpha and Sprites 0 regressions against the anchor (64 pillars 14.64 → 14.60 ms); Bench = Material, 17 steps (18 in debug ROMs): repeat or scroll +18 µs per draw, a detail texture +31 µs, mipmaps +4 µs, one upload a frame (two with a detail); a full screen of mipmapped ground +0.72 ms of RDP time (3.66 → 4.38) and its far contrast 8.47 → 3.81; the Legacy scene's pond and mipmapped path with Environ → Water FX; the tour's Menu Sweep 35 items, 157 options, resets 0 bytes; the Showcase tour 8.11–11.12 ms. The padded twin: §7.6's table) | cost table (CPU, RDP, uploads per effect); golden RDP 24 of 24; plain against pad448 within 2 %; before and after pictures |
| S13 · PGO spike (P3.14, optional) | — | as in §7.1 | — | dropped 2026-12-04 (the owner's plan for Phase 4: the CPU path is no longer where the next gains are) | recorded at S14 |
| S14 · Phase 3 exit | 6 | S14a housekeeping (stale sections of this document, defect notes, docs that still describe Tiny3D as a distant future, merged local branches); then every benchmark kind against the start reference, the heap ledger reconciled by measurement, §7.6 restated and checked, the stage log, §8 confirmed or corrected from the Tiny3D spike (T0, §8.2) | refreshed images | ✔ verified-hw 2026-12-04: the exit measured in one sitting (§7.6 "Measured at the exit"; BENCHMARKS.md "Phase 3 · S14"); the heap budget restated by the owner; the stage log is §7.9 | §7.6 |

### 7.4 Stage details: S1–S4

**S1 · Measurement (as built).**
- **`BENCH_MESH`** (not in All): param = variant × 1000 + objects (16, 32, 64), interleaved like Layout, 18 steps.
  - Variants: pillars (0), pillars not submitted (1), spheres (2), spheres not submitted (3), pillars, spheres and textured boxes in turn (4), the same with fog (5).
  - A not-submitted variant runs `mesh_draw()` in full but hands the corners to a `noipa` sink instead of `rdpq_triangle()` (`mesh_debug_set_skip_submit`, debug builds; the flag is read once per draw).
  - Compare `mesh_tris_us` (`bench_compare.py --prof mesh_tris` gives µs per drawn triangle); CPU averages include the D38 wait.
- **`make HEAP_PAD=N`** allocates N bytes first thing in `engine_init()`. N is a variable in `.data`, so builds that differ only in N have identical code and symbols; an empty `asm` keeps the `malloc()`, which GCC deletes when its result is unused.
- **`make BENCH=1 BENCH_KIND=MESH BENCH_RDPLOG=1`** captures one frame of every step in its warm-up (ares). `rdp_log_to_hex.py --tagged` writes the frames and a manifest of triangle counts and a SHA-256 of the triangle commands per step. `--golden` compares a new run with the committed manifest (`docs/benchmarks/2026-09-25-p3-s1-mesh-rdplog-ares.csv`, 18 steps; since S3a `...-p3-s3-mesh-rdplog-ares.csv` with all 24).
- The capture's final `rspq_wait()` timed out in ares, because libdragon prints the log inside its RSP interrupt. `rdp_debug_frame_end()` now waits for the RSP without a time limit first (DEBUGGING.md).
- Results: BENCHMARKS.md, "Phase 3 · S1".

**S2 · Audio/RSP wait.**
- **Diagnose:**
  - `rsp_wait` splits into the wait inside the mix (`audio_wait`) and the rest.
  - Debug builds snapshot the SP and DP status registers, the RDP's current and end pointers, and the RSP program counter when the mix starts.
  - libdragon's RSP profiler is still blocked at this pin (PROFILING.md).
- **`BENCH_RSP`** (not in All) compares, at 32, 48 and 64 pillars:
  - today;
  - the Z-buffer cleared by an RDP fill (colour image set to the Z-buffer, fill mode, one rectangle; no fence);
  - the mix made asynchronous with `mixer_try_play()`;
  - both.
- The winner becomes the default. A `snd_starved` counter (no buffer queued at poll time) guards the audio.
- **As built (S2a).** Round 1 showed the mix was not the cause: made asynchronous, its wait moved into the triangle submission, and the RDP Z clear changed nothing. The RSP was held by libdragon's SYNC_FULL workaround (HARDWARE.md). The fix is the **frame queue**: each frame is recorded into one of two rspq queues and submitted at the end of the frame, so the CPU never writes into libdragon's 2 KB ring while the RSP is held. Drawing code must not wait for the RSP while it records; surfaces are freed with `engine_call_after_rdp()` (ENGINE.md). The asynchronous mix is the default; the RSP probe keeps RSP running / RDP busy / RDP behind (`SP_PC` is not live on the A3D).
- **S2b (as built).** Segmented submission (a pool of queues, each run once; flushes every 8 mesh draws and between the scene's draw phases) was measured on the A3D in one ROM against the single segment: +2.6 to +3.3 % CPU, lag 2.93 → 2.76 vblanks at 48 pillars and unchanged elsewhere, Bench = Latency no better. The RSP cannot forward frame N+1 before the RDP has finished frame N, and the added lag is frames queuing ahead in the triple buffer once the CPU keeps up with the display, which Latency = Lowest already prevents. Segments were dropped; the pool (four queues, lowest finished first) and the release on scene switches stay.

**S3 · Vertex cache.**
- **Group ranges.** `MeshFaceGroup` gains a vertex range. `mesh_finalize()` computes it, keeps each group's vertices contiguous, and splits groups over 32 vertices. That is a no-op for today's builders, and host-tested.
- **Fill loop.** `mesh_draw()` transforms each visible group's vertices once into a pinned scratch, in today's expression order (so results are bit-identical). Records match libdragon's triangle formats, so `rdpq_triangle()` reads them directly:
  - flat: 16 B;
  - textured, or flat with fog: 32 B;
  - textured with fog: 48 B.
- **Rejection.** A per-vertex flag marks the near plane and the guard band. A triangle is rejected when any of its corners is flagged, which is exactly today's rule.
- **Curved groups** keep the winding cull and per-triangle lighting.
- **Scratch placement.** The scratch is 1.5 KB of static data in the shadow scratch's D-cache colours (a different phase): at 0x0F20 in S3a, at 0x1120–0x173F since S3b. The plan was to keep the mesh phase ≤ 15.3 KB of I-cache so S5 fits; it was 15.1 KB at S3b (~350 bytes spare) and is 14.6 KB since S12a shrank the benchmark's pinned loop (~900 bytes spare), so S5 starts with a byte budget.
- **Measurement.** Builds move `mesh_tris` by up to 6 % on their own (S1, D37), so the current per-corner path stays selectable in debug builds, and Bench = Mesh compares both paths in one ROM. The expected gain from S1's split is −13 to −21 % on pillars and −16 to −22 % on spheres.
- **As built (S3a):**
  - A group whose triangles do not use one tight range is rebuilt: its vertices are copied in the order its triangles first use them (a vertex two groups share is duplicated), the indices rewritten, and the group split at a triangle boundary past 32 vertices. Every built-in shape is already tight.
  - The per-corner path is the same fill code called for each triangle's three corners (`mesh_debug_set_no_reuse`, Bench = Mesh variants 6 and 7), so the A/B isolates vertex reuse.
  - The mesh phase is 14.9 KB. Its 132 new bytes made the hot text's tail wrap onto `rdpq_triangle_rsp`, so the head was reordered (particles, the shadow loops and code, the floor with `fog_blend_color`, pinned by the new `ENGINE_HOT_FLOOR`) and the middle now holds fog, camera math and lighting (HARDWARE.md). About 560 bytes are left for the mesh phase and 50 for the particle phase.
  - Results: BENCHMARKS.md, "Phase 3 · S3a".
- **S3b (the D26 remainder; as built).**
  - `mesh_finalize()` writes a `MeshDraw` header (vertex and index pointers, group and material pointers, counts, back-face flag, bounds), then the face groups and the materials, at the start of the geometry block; the vertices and indices follow. `mesh_draw()` and the projected shadows read only `mesh->draw` from the `Mesh`, so everything they read sits at the block's fixed colour instead of wherever the `Mesh` lives.
  - Materials change after finalizing through `mesh_set_material()` (billboards, per draw); `mesh_add_material()` fails after `mesh_finalize()`. A `Mesh` copied by value needs its own header (Bench = Layout's copies).
  - The vertex cache moved from colour 0x0F20 to 0x1120 and `ENGINE_GEOMETRY_COLOUR_MAX` from 0x1700 to 0x1120: a block too big for the 2.5 KB window (the 6×6 sphere: 2.9 KB) runs on into 1 KB of colours nothing else in the mesh phase uses; a block over ~3 KB reaches the vertex cache, which S4 measures with a large Blender mesh.
  - The shadow code grew by 64 bytes, which put `mat4_mul_vec3`'s last line on `particle_draw`'s first; `mat4_mul_vec3` now comes before `mat4_mul` in `camera.c`. Mesh phase 15.1 KB, particle span ~300 bytes spare.
  - Acceptance (a `LAYOUT_PAD=448` build within ±2 % on the mesh steps): met; results in BENCHMARKS.md, "Phase 3 · S3b".

**S12a · Merge refactors (as built).**
- **One list.** `BENCH_KINDS(X)` in `benchmark_scene.h` generates the `BenchKind` enum, the CSV names, the HUD descriptions and the Debug tab's labels; a kind in its own file names its `BenchKindOps` object in its line (`src/scenes/bench_kind.h`: steps, step setup, optional step rows, teardown and HUD text). Bench = Mesh moved to `bench_mesh.c` as the proof; its teardown also fixes a leak of its debug switches into the demo.
- **The instance table.** `bench_draw_objects()` draws `bench_instances[]` (position, scale, mesh: 32 bytes per object) and no longer branches per kind, so a new mesh kind adds no pinned code. The table is pinned at D-cache colour 0x0920 (`hot_data.ld`), inside the mesh geometry's colours on purpose: there a per-object read evicts two clean geometry lines, not stack lines or the rdpq state.
- **Playlist.** `make BENCH=1 BENCH_KIND="ALL MESH"` runs several kinds after one reset; `BENCH_PLAYLIST,END,<started>,<planned>,<kinds>` ends every boot-benchmark run.
- **Limits.** 48 steps per run (asserts past it), 24 choices per menu item; `assets/<name>.mksprite` overrides the sprite flags per asset.
- Results: BENCHMARKS.md, "Phase 3 · S12a".

**S4 · as built (2026-12-02).**
- **Pipeline.** `assets/meshes/<name>.json` is the committed source; `tools/mesh_build.py` (standard library only, `--selftest` in CI) enforces the rules with the limits read from `mesh.h`, splits groups over 32 vertices exactly as `mesh_finalize()` does, and writes MSH1 (`docs/MESH_SYSTEM.md`, "Runtime meshes": 24-byte header with a CRC, 12-byte material and group records with reserved bytes, `MeshVertex` records, 16-bit indices, strings). Values the VR4300 cannot take are refused: denormals (flushed by the tool, rejected by the loader), positions over ±1e6.
- **Loader.** `mesh_parse()` checks the whole file before it touches the builder and then builds through the builder API, so a loaded mesh gets its draw header from `mesh_finalize()` like a C mesh; a failed load leaves an empty finalized mesh. `shading` is carried in the file and unused until S5; a cut-out needs a texture.
- **Fixtures without Blender.** The four `mesh_defs.c` shapes are committed as JSON (dumped by the host tests, which fail when the files drift); on the host a loaded shape is bitwise equal to the C shape, on the console the C shapes differ in the last bit of some coordinates (newlib's `sinf`/`cosf`), which is why Bench = Assets compares timings, not bytes.
- **Blender.** `assets/blender/engine_template.blend` (the engine's camera, sun and ambient, a ±1 bounds guide) and `props.blend` (crate, barrel, rock, arch); `tools/blender_mesh_export.py --json`, verified in Blender 5.2.2 through the MCP server and with `--background`.
- **Viewer and benchmark.** `src/scenes/viewer_scene.c` (the third choice of Debug → Scene; `docs/VIEWER.md`), its pure logic in `asset_view.c`, `bench_assets.c` through the `BenchKindOps` interface with no change to `benchmark_scene.c`: the S12a refactor held.
- **For later stages.** S5: `Material.shading` from the file, and the sphere's JSON says `flat` although its normals are per vertex. S6: the viewer's texture resolver loads sprites into slots 8–15 and checks their size and TMEM fit before the upload path sees them. S12c: D42, D43, pooled block placement. A mesh's geometry block should stay under ~3 KB (about 80 vertices); the viewer shows the block's colours and marks one that is past the clean range.
- Results: BENCHMARKS.md, "Phase 3 · S4".

**S4 · Blender runtime assets and the viewer (the plan).**
- **Sources.** `assets/meshes/<name>.json` holds format and version, a source record, `materials` and `groups`:
  - materials: type flat or textured, texture sprite name and size, sRGB base colour, shading flat or smooth, alpha cutout, back-face cull;
  - groups: material, vertices as position, normal and texels, triangles as local indices.
- **Build.** `tools/mesh_build.py` (standard library only, `--selftest`) reads the limits from `mesh.h` and validates finite values, unit normals, degenerate triangles, winding against normals, and texture existence and size. It splits groups to S3's cap and writes `filesystem/meshes/<name>.mesh`.
  - `MSH1` is big-endian: header with CRC32, materials, groups, `MeshVertex` records, 16-bit indices, strings. The material record carries shading, back-face cull and reserved flag bytes from the start, so S5, S8 and S11b extend `Material` without a new format version. (S11b took the record's last free byte, byte 11, as the effect number, and header flag bit 1 for the effects section: the next addition needs a format version.)
  - The Makefile rule follows the dialog one.
- **Load.** `src/render/mesh_load.c/h`. The header is fixed before S4a and S4b start, with a stub that returns the C pillar, so the viewer does not wait for the loader:

  ```c
  typedef enum { MESH_LOAD_OK, MESH_LOAD_IO, MESH_LOAD_FORMAT, MESH_LOAD_VERSION,
                 MESH_LOAD_CRC, MESH_LOAD_LIMIT, MESH_LOAD_TEXTURE, MESH_LOAD_NOMEM } MeshLoadStatus;
  typedef int (*MeshTextureResolver)(const char *name, int w, int h, void *ctx);   // slot, < 0 = none
  MeshLoadStatus mesh_parse(Mesh *out, const void *data, size_t size, MeshTextureResolver r, void *ctx);
  MeshLoadStatus mesh_load(Mesh *out, const char *rom_path, MeshTextureResolver r, void *ctx);
  const char *mesh_load_status_name(MeshLoadStatus s);    // a loaded mesh is freed with mesh_cleanup()
  ```

  - `mesh_parse()` validates everything, then builds through the builder API, so `mesh_finalize()` produces the group ranges and the draw header as for a C mesh. It is compiled into the host tests.
  - `mesh_load()` reads a `rom:/` file.
  - The resolver maps texture names to slots: the scene's texture table, or on-demand sprites in slots 8–15 in the viewer. An unresolved texture falls back to a flat material with a warning.
- **Exporter.** JSON mode: smooth faces use Blender's corner normals, UVs are scaled by the image's own size, and cutout and culling come from the material. The C output stays.
- **Viewer scene.** Debug → Scene: Viewer lists `rom:/meshes/`.
  - Controls: the stick orbits, C buttons zoom, the D-pad changes the mesh, L/R and Z cycle light and atmosphere presets, and Start returns to the demo.
  - It shows vertices, triangles, planar and curved groups, draw and load time, heap and geometry colour.
- **`BENCH_ASSETS`** measures the C pillar against `pillar.mesh` and the Blender test meshes.
- **CI** runs the dialog and mesh tools' self-tests. `test_mesh_load.c` checks a `pillar.json` round trip bitwise against the C pillar.

### 7.5 Blender integration

- **Blender authors, it never builds.** The committed sources are `assets/meshes/*.json` and PNGs; `.blend` files live in `assets/blender/`. CI and `libdragon make` never need Blender.
- **One rulebook.** `mesh_build.py` enforces the engine's limits and conventions (reading `mesh.h`); the exporter only extracts and pre-checks.
- **The loop** (a Claude Code session with the MCP tools loaded):
  1. Inspect or model in Blender.
  2. Export JSON with `execute_blender_code`.
  3. `libdragon make`.
  4. The viewer in ares (window-only capture), compared with Blender's own render.
  5. The A3D run.
- **Per-stage test content from Blender:** test and stress meshes (S4), smooth meshes with reference renders (S5), palette-limited textures (S6), sprite sheets (S7), glass panes (S8), a panorama (S9), LOD chains (S10), water and detail textures (S11).
- Level layout export is not in Phase 3; the same asset format can carry it later.

### 7.6 Exit criteria and test plan

**Exit criteria** (written 2026-09-25; the state of each on 2026-12-04, from the records in §7.3 and [BENCHMARKS.md](BENCHMARKS.md), written by S14a; all are measured again at S14):
- 32 pillars at 60 FPS with ≥ 4 ms spare; 48 pillars at ≥ 55 FPS. *Met since S2a/S3a (September's mode: 32 pillars 8.8 ms, 48 at 60 FPS). In the reference mode at S3b: 32 pillars 7.8 ms, 48 pillars 11.3 ms, 64 pillars 14.7 ms, all at 60 FPS. On the S7b tree (2026-12-04): 7.87, 11.31 and 14.68 ms, all at 60 FPS.*
- Heavy-step audio wait ≤ 0.3 ms. *Met since S2a: `audio` 0.07–0.09 ms, no wait for the RSP. On the S7b tree: `audio` 0.07 ms and `rsp_wait` 0 at 32, 48 and 64 pillars.*
- The Blender → engine runtime workflow documented and verified on the A3D. *Met in S4 (verified-hw 2026-12-02: four meshes made in Blender 5.2.2 shown in the mesh viewer on the console; [BLENDER_MCP.md](BLENDER_MCP.md#runtime-meshes)); used since for the panorama (S9), the LOD chains (S10), the Showcase's props (S15) and the sprite sheets (S7a).*
- Every feature stage verified-hw with its metric. *On 2026-12-04: S1, S2a, S2b, S3a, S3b, S12a, S4, S12b, S5, S9, S10, S15, S6, S11a, S7a, S12c-1, S12c-2, S8, S7b and S11b are verified-hw; S13 was dropped. Not every acceptance was met as written: see the table below.*
- No benchmark step more than 5 % slower than the start reference (layout checked with `LAYOUT_PAD`). *At S3b, both measured on 2026-12-02: every step is 5–50 % faster. Indicative since (two sittings, so not a gate result): the S7b tree's Bench = All (2026-12-04) against the start reference (2026-12-02) is faster in all 28 steps, the empty scene and the fill-rate steps by 2–4 %, the other 23 steps by 12–50 %. Most other benchmark kinds did not exist in the start build: S14 decides what they are compared with.*
- Heap within the declared budget; docs updated; CI green. *Not measured as defined since the game began to boot into the Showcase (Wave 3): S14 measures it (the note under the ledger below). CI green at every integration.*

**Measured at the exit (S14, 2026-12-04; one sitting on the Analogue 3D, 3Dos 1.7.0 Unleashed+, the exit build against the start build `9fe0905` run in the same sitting; [BENCHMARKS.md](BENCHMARKS.md), "Phase 3 · S14").**
- **32 pillars at 60 FPS with ≥ 4 ms spare; 48 pillars at ≥ 55 FPS: met.** 32 pillars 7.83 ms of CPU (8.8 ms spare), 48 pillars 11.26 ms and 64 pillars 14.62 ms, all at 60 FPS with no frame shown late.
- **Heavy-step audio wait ≤ 0.3 ms: met.** `audio` 0.06 ms, `rsp_wait` 0 and `audio_wait` 0 at 32, 48 and 64 pillars; Bench = Audio 0 gaps in its eight steps.
- **The Blender → engine workflow: met** (S4, used by five stages since; T0 added a Fast64 model for Phase 4).
- **Every feature stage verified-hw: met** (S13 dropped); the acceptances restated or not met as written are in the table below.
- **No benchmark step more than 5 % slower than the start reference: met.** Against the start build in the same sitting no step of Bench = All is slower: the empty scene and the fill-rate steps are 0–4 % faster, the other 23 steps 11–50 % (64 pillars 34.4 → 60 FPS, 29.08 → 14.62 ms). The start build measured today equals its run of 2026-12-02 (0 regressions either way). Overload, Audio, UI, Latency, Layout and the kinds added in Phase 3 were not in a boot playlist of the start build, so each is compared with the last run of the stage that added or last touched it (another sitting, same mode): 0 regressions in Audio, UI, Assets, Sky, LOD, Shade, Anim, RSP, Mesh, TMEM, Alpha, Sprites and Material; Overload, Latency, Layout and Display ran to their ends as designed (Display: twelve modes at 60 FPS, 0 late, 0 torn).
- **Heap within the declared budget: not met as written, restated by the owner** (below). **Docs updated, CI green: met.**
- **D41's open run:** Bench = All and the Showcase tour of the exit build with the console's overclock off (the owner's setting, 2026-12-04): every step needs 44–65 % more CPU and the RDP 1.7–2.8 times the time; 32 pillars 60 FPS (12.09 ms), 48 pillars 39.9 FPS, 64 pillars 30.0 FPS (22.64 ms); the Showcase tour 40–60 FPS (12.8–17.2 ms). That gap is far larger than the 6–12 % between September's runs and Unleashed+: September's mode was not this one. The figures are a record for stock timing, not a comparison point.

Targets written in September (the two pillar counts above, and stage acceptances stated in FPS such as S10's "Objects 64 at ≥ 45 FPS") were set in the console's earlier timing mode and are already met in the reference mode. Each such acceptance is restated in CPU time or drawn triangles when its wave starts.

**Stage acceptances restated or not met as written** (S14a, 2026-12-04; each from the stage's row in §7.3 and its BENCHMARKS.md section; every other verified stage met its acceptance as written):

| Stage | Acceptance as written | What happened | Recorded in |
|---|---|---|---|
| S2 | FILLRATE, lag and torn counts unchanged | **Lag not unchanged:** up to +1 vblank where the RDP's share is large, because once the CPU keeps up frames queue ahead in the triple buffer (S2a). S2b measured segmented submission and dropped it (+3 % CPU, no less lag); Latency = Lowest avoids the extra vblank. Fill rate and torn counts unchanged | §7.3 S2; §7.4 "S2b (as built)"; BENCHMARKS.md "Phase 3 · S2a", "S2b" |
| S3 | `LAYOUT_PAD=448` within ±2 % (with the per-triangle targets −12 % pillars, −15 % spheres, the latter restated by S1) | S3a: **not met** (+2.0 to +3.7 % `mesh_tris`, +5–6 % CPU at 32–64 pillars, D26); met by S3b (+0.5 to +0.8 %). The per-triangle targets were met (−25 %, −31 %) | §7.3 S1, S3; BENCHMARKS.md "Phase 3 · S3a", "S3b" |
| S5 | demo p99 ≤ 16.8 ms (with the flat path ±2 % and the smooth sphere ≤ 1.3×, both met) | **Recorded otherwise:** the demo tour's hero view at 60 FPS with 11.1 → 10.6 ms of CPU on average; no p99 figure is quoted | §7.3 S5; BENCHMARKS.md "Phase 3 · S5" |
| S6 | Textures 4 (CI4) steady at 0 uploads, Textures 8 ≤ 4; demo 0 uploads | **Restated at the stage's start, not reachable as written:** text, HUD blits and the panorama empty TMEM every frame, so each texture drawn loads once a frame. Restated acceptance (uploads per frame at most the distinct textures) met: 1 / 2 / 4 / 8. The scenes upload 4.8 (Legacy) and 3.9 (Showcase) textures a frame (ares). No billboard atlas and no draw list for scene objects (S8 built the latter) | §7.3 S6; BENCHMARKS.md "Phase 3 · S6" |
| S8 | sort ≤ 0.1 ms at 32 objects | **Met on average** (43 µs; 55 µs with the camera orbiting; 66 µs through `Scene.objects`); the first frame of a step, which sorts from nothing, takes 99–113 µs | §7.3 S8; BENCHMARKS.md "Phase 3 · S8" |
| S9 | sky CPU ≤ 0.3 ms, RDP ≤ 1.5 ms; fade ≤ 1 ms RDP | Sky met (0.23 ms, +0.27 ms RDP). **Fade and grade not met:** 1.68 and 1.62 ms of RDP; one blended full-screen pass of 76,800 pixels takes 1.23 ms before any overhead, so no single pass can meet it. The grade is off by default. The bloom spike: no-go | §7.3 S9; BENCHMARKS.md "Phase 3 · S9"; [SKY.md](SKY.md) |
| S10 | Objects 64 at ≥ 45 FPS or drawn triangles −40 %; lighting within ±5 % | **Restated** for the reference mode (the FPS figure was already met): LOD met (−48 % triangles, −45 % CPU, selection 54 µs ≤ 0.1 ms); **the light animation's ≤ 20 µs not met:** 25.4 µs for four lights (7.4 µs warm; the rest cache misses on cold code), accepted as measured | §7.3 S10; BENCHMARKS.md "Phase 3 · S10" |
| S11b | plain against `LAYOUT_PAD=448` within 2 %; golden RDP 24 of 24; a cost table; pictures | Golden capture, cost table and pictures met. **The padded twin: met for what was there before, not for the new steps.** Bench = All in the padded build: the mesh steps +0.9 % (64 pillars 14.60 → 14.73 ms), every step within +0.03 ms. Bench = Material's steps: +0.5 to +3.2 % (at most 0.14 ms), six of eighteen above 2 %; they make libdragon's unpinned mode calls at every draw, like the Alpha steps (±3 %) | §7.3 S11b; BENCHMARKS.md "Phase 3 · S11b" |
| S12c | heap inside the declared budget (§7.6) | **No recorded result:** S12c-1 and S12c-2 recorded their deltas (ledger below), not the total against the budget. S14 measures it | §7.3 S12c; BENCHMARKS.md "Phase 3 · S12c", "S12c-2" |

One exit criterion also needs a decision: the heap budget is defined on "the heap after demo init", and since Wave 3 the game no longer boots into the demo (the note under the ledger).

**Heap budget.** Start: ~866 KB after demo init at the Phase 2 exit (964,592 B once the menu has been opened). Every stage that changes the heap adds a line with its measured delta, and at the exit the heap after demo init must equal the start plus the ledger within 8 KB and stay under 1,000 KB.

| Stage | Heap after demo init | Why |
|---|---|---|
| S2 | +61 KB | the demo's two frame queues (they keep the size of their largest frame; released on scene switches) |
| S3b | +3 KB | draw header, face groups and materials in each of the six meshes' geometry blocks (the pillar: 544 B) |
| S12a | 0 (static RAM +3.9 KB) | two `Menu` structs with 24 choice slots per item, the 48-step list; the instance table took the place of a pad |
| S12b | −98 KB while the menu is closed (static RAM +0.6 KB) | the Start menu's text cache (98,216 B) exists only while the menu is open |
| S4 | 0 in the demo (static RAM +38.3 KB, ROM +32 KB) | the loader, the viewer scene and Bench = Assets; in the viewer 65 KB of HUD cache plus one loaded mesh (at most ~20.7 KB) |
| S9 | 0 in the demo with the panorama off; +41 KB while it is shown (static RAM +8.2 KB, ROM +32 KB) | the panorama sprite (40,960 B of CI4) and its palette ring; freed when the sky or the option goes off |
| S10 | +22 KB in the demo (static RAM +10 KB, ROM +16 KB) | five more geometry blocks (boulder levels 0–2, sphere levels 1–2: 14.4 KB) and two chain structs (7.8 KB) |
| S5 | 0 (static RAM +8 KB) | per-vertex lighting code and its cold per-draw setup; no heap |
| S15 | 0 in the demo (static RAM +36 KB, ROM +32 KB) | the showcase scene allocates 147 KB of its own while it runs (meshes 59 KB, sprites 16 KB, the panorama 41 KB, its tables 30 KB) plus 34 KB of HUD cache, all freed on leaving |
| S6 | −8 KB in the Showcase (CI4 sprites) | texture slots: the cube faces, marker and tree as CI4 |
| S12c-1 | 0 at rest (old and new sprites coexist for one or two frames on a reset, at most ~66 KB) | texture slots defer their sprites past the frames in flight (D43) |
| S12c-2 | −13.2 KB in the Legacy scene (−12.5 KB in the Showcase, −10.0 KB in the benchmark scene; static RAM +56 B) | geometry blocks share pages (the pooling planned for S12c: S9.1 had spent ~22 KB on alignment); the group split grown over adjacent triangles |
| S11b | +8.5 KB in the Legacy scene, 0 in the Showcase (static RAM +16 KB, ROM +16 KB; a game without effects: +9 KB of code) | the pond and the path: geometry pages 21,168 → 27,664 B with their effect records, and three CI4 textures (about 2 KB, estimated). Found on the way: libdragon's mixer allocates a sound voice's sample ring (4,080 B) the first time it plays and keeps it, so the heap steps up by about 4 KB at moments that depend on timing, up to about 33 KB for eight voices ([LIBDRAGON_FINDINGS.md](LIBDRAGON_FINDINGS.md)); S14's heap figures have to be read with that |

> **Note for S14 (S14a, 2026-12-04): what the exit has to measure and decide about the heap.** The definition above stays as written. But it names "the heap after demo init", and since Wave 3 (2026-12-03) the game boots into the Showcase; the original demo is the Legacy scene, reached through Debug → Scene. The last measurement under the definition is S12b's (2026-12-02, when the game still booted into the demo): 926,000 B in use before the menu's first open. S14 measures, on the console, in one sitting:
> 1. **the Legacy scene after its init** (the definition's figure), against the start plus this ledger within 8 KB and under 1,000 KB;
> 2. **the Showcase after boot**, the scene a player sees first (913,920 B in use in ares at Wave 5 WC6, [ENGINE.md](ENGINE.md));
> 3. **the peak during the Showcase's measured tour** (`make SHOWCASE=1`, the `heap_kb` column of its `SHOW` rows: 1,066 KB at S6, 1,053 KB at S12c-2 and at S8, the last tour committed as a CSV, `2026-12-03-p3-s8-showcase-debug-a3d.csv`).
>
> And decides: which of the three the criterion is judged on from now on, and whether the 1,000 KB ceiling applies to the Showcase, whose tour is above it. The ledger has no row for S11a, S7a, S8, D45, the Wave 5 packages, D47 or S7b, whether or not they changed the heap. What their records say: S7a, a sheet is one allocation of its file's size; WC5, 4,088 B less free heap in the Showcase; D47, static RAM +17.9 KB and the heap now starts at a fixed D-cache colour; S7b, static RAM +16 KB and sheets loaded in the Showcase and the Legacy scene. S14 reconciles the ledger by measurement. S12c's own acceptance, "heap inside the declared budget", has no recorded result for the same reason.

**The heap at the exit, and the budget from now on (S14 and the owner, 2026-12-04).** Measured on the console with the tour ROM, which now logs the heap as each stop ends (`TOUR_HEAP` rows, `make TOUR=1`):

| Where | Heap in use |
|---|---|
| the Legacy scene after its init (the definition's figure) | 1,049,152 B |
| the Legacy scene with the Start menu open / with an overlay page | 1,147,368 / 1,168,968 B |
| the Showcase after boot (its init's own figure: entry 788,832 + 126,832) | 915,664 B |
| the Showcase in the tour, running / with its menu open (the tour's peak) | 1,155,296 / **1,253,512 B** |
| the mesh viewer (arch / relic cube) | 956,176 / 991,464 B |

**The criterion as written is not met:** the Legacy scene's 1,049 KB is over the 1,000 KB ceiling and 60 KB above the start plus the ledger (866.4 + 61 + 3 + 22 − 13.2 + 8.5 = 947.7 KB, + 41.3 KB for the panorama the scene now shows: 989 KB). The 60 KB are not attributed: the ledger has no row for S7a and S7b's sheets, S8, the Wave 5 packages or D47, and libdragon's mixer allocates each voice's sample ring at first play (S11b's row). Reset Soak returns 0 bytes in every scene, so nothing leaks; the figure is what the scenes hold.

**The owner's decision:** the budget is judged on the **peak of the tour ROM's `TOUR_HEAP` rows against 1,536 KB**, about half of what a 4 MB console's heap holds in the debug build (4,096 KB less 868 KB of static RAM and the 64 KB stack). Today's peak is 1,254 KB (the Showcase with its menu open): **met under the restated rule**. The ledger above stays as the record of Phase 3; from Phase 4 on a stage records its heap delta from the tour's rows, and a phase exit compares the peak with the ceiling.

**What S14 has to measure and decide** (collected by S14a, 2026-12-04; it adds to the S14 row of §7.3 what the records leave open):
- **Every benchmark kind** of the exit build, in one sitting. Bench = All against the start reference (`2026-12-02-p3-start-p2s13-all-bootbench-debug-a3d.csv`); by D41's same-sitting rule the start build (`9fe0905`) runs again in that sitting as its anchor. The start build also has Overload, Layout, Audio, UI and Latency, which compare the same way. For every kind added in Phase 3 (Mesh, RSP, Assets, Sky, LOD, Shade, Display, Anim, TMEM, Alpha, Sprites, and S11b's), S14 decides the comparison point (the run of the stage that introduced the kind is the natural one).
- **The heap**, as in the note above: Legacy after init, the Showcase after boot, the tour's peak, and the decision.
- **D41:** one Bench = All run of the exit build with the console in its original timing mode (no overclock), recorded as the figure for stock hardware, not as a comparison point.
- **The exit criteria** above, each measured again, and the acceptances in the table above confirmed as recorded or re-measured.
- **The stage log** of Phase 3 (the format of §6.5) and the BENCHMARKS.md exit section; refreshed README pictures.
- **§8** confirmed or corrected from T0's answers (§8.2), as §8 itself says.
- **Decided by the owner on 2026-12-04, nothing left for S14:** D44 is closed as documented (the shift with the VI filter off is confirmed at the TV), and the libdragon findings (D18, D31, D46, the `GAMMA_CORRECT` bit) are documented in [LIBDRAGON_FINDINGS.md](LIBDRAGON_FINDINGS.md) and not reported upstream.

**Test plan:** the stage gate of §6.4 for every stage. Same-ROM A/B variants decide S1–S3, and S3's triangle commands must match S1's golden RDP captures bit for bit (`rdp_log_to_hex.py --golden`). From S4, the host tests cover the mesh format and loader, and CI runs the tools' self-tests.

| Stage | Automated (host / CI) | Engine tool on the A3D | Visual check |
|---|---|---|---|
| S1 | — | `BENCH_MESH`, `HEAP_PAD` runs, RDP captures | — |
| S2 | — | `BENCH_RSP`; Bench = Audio, Latency, Overload | audio clean at 30 and 60 FPS |
| S3 | `test_mesh.c` group ranges, splits and the draw header; `hot_data.py` scratch | `BENCH_MESH`, Bench = All, `LAYOUT_PAD=448` | ares tour pictures before and after |
| S12a | host tests; golden RDP captures; sprites byte-identical | Bench = All and Mesh from one boot (playlist), `LAYOUT_PAD=448` | benchmark HUD unchanged |
| S4 | `test_mesh_load.c`; tool self-tests | `BENCH_ASSETS`; viewer | viewer vs Blender render |
| S12b | `test_menu.c` (D40) | Bench = UI; Reset Soak; Menu Sweep; Memory page | menu opens and closes cleanly |
| S5 | `test_lighting.c` | Objects, spheres (same ROM) | smooth shading vs reference |
| S6–S11 | per stage (`test_anim.c`, sort order, LOD selection) | the stage's bench kind; hot-changing stages also the golden captures and `LAYOUT_PAD=448` | per stage |
| S12c | `test_mesh.c` (pooled placement) | Bench = All, Layout; Memory page | — |
| S13 (dropped 2026-12-04) | — | Bench = All with and without the profile | — |
| S14 | full CI | Bench = All, UI, Latency; demo measurements | full walk-through |

### 7.7 Parallel development

From 2026-12-02 the remaining stages are built in waves by several agents at once and tested on the one console in sequence. The mechanics (worktrees, the build wrapper, the hot map, a console sitting step by step) are in [WORKFLOW.md](WORKFLOW.md#parallel-work-in-worktrees); this section is the model and its rules.

**Roles.**
- **Orchestrator** (the session the developer talks to): writes the stage briefs, creates the worktrees, integrates, does all cache-layout work, drives Blender, runs every console test with the developer, and writes BENCHMARKS.md, this roadmap and the commits on `main`.
- **Stage developer** (`.claude/agents/n64-stage-dev.md`, Opus): one stage in its own worktree and branch `stage/<id>`: code, host tests, the subsystem's doc. It passes CI in its worktree and shows the change in ares. It commits on its branch only.
- **Stage reviewer** (`.claude/agents/n64-stage-review.md`, Opus, read-only, fresh context): checks the branch against its brief and the hardware rules before integration; its findings go back to the developer agent.
- A wave uses up to three developers at once and one reviewer per stage.

**What stays serial, and why.**
- **The console.** One Analogue 3D, one cart, one COM port: stages are measured one after another, one ROM per stage, in one sitting per wave. ROM k holds the wave's stages 1..k, so every stage is compared with the ROM before it and keeps its own result and commit. Since Wave 2 a sitting is a chain that runs by itself: debug ROMs restart into the next uploaded ROM on request (`src/debug/remote.c`, `tools/a3d_run.ps1`), and send pictures of the screen for the visual checks (`BENCH_SHOTS=1`, the tour ROM). The developer presses reset once when the console is not already running such a ROM, and looks at the final ROM with a controller.
- **The pinned render path.** Timings on this hardware depend on where code and data sit (D25, D26, D34, D35, D37). A stage is *hot-neutral* when its hot map (`tools/hot_map.py`) equals its base's, and *hot-changing* otherwise; any new `ENGINE_HOT*` function makes it hot-changing, whatever file it is in. A wave has at most one hot-changing stage, integrated last, and only the orchestrator edits `hot_text.ld`, `hot_data.ld`, `hot_text.py` and `hot_data.py`: the few hundred spare bytes of each phase are shared by every stage.
- **Blender.** One instance behind one MCP connection: the orchestrator authors and exports; agents receive JSON and PNG files.
- **The toolchain.** One container: `libdragon install` and submodule changes happen on `main` between waves.

**A stage brief contains:** the goal and the acceptance metric from §7.3; the base commit, worktree and branch; the files the stage owns (new files preferred) and the exact insertions it may make in shared files (one line in the `BENCH_KINDS` list, one call per scene callback, the menu rows it was given); its budgets (hot bytes, 0 unless granted; heap; menu rows; benchmark steps); and what the hand-off report must show (CI tail and host check count, the hot-map difference, the diff against the ownership list, line endings, ares log and pictures, init/cleanup pairs, what to test on the console).

**Commits.** Agents commit work in progress on their local `stage/<id>` branches; nothing is pushed. Integration happens on a local `wave/<n>` branch, one squashed commit per stage. `main` receives each stage's commit only after its console result, with its BENCHMARKS section, CSVs and status here.

**Decision rule at a sitting** (ROM k against ROM k−1 of the same sitting; an *anchor* ROM of the last committed stage runs first as the day's baseline):
- Crash, a benchmark that does not finish, a visual fault, new torn frames or audio gaps: stage k is rejected; the stages before it are committed; later ROMs are run again without it.
- A step slower by more than 5 % and 0.15 ms, or a step the stage does not touch moving by more than 3 %: the stage's `LAYOUT_PAD=448` twin is run. A hot-neutral stage is accepted when either build is inside the gate (recorded as a D37 data point) and rejected when both are outside.
- A hot-changing stage must also keep plain and `LAYOUT_PAD=448` within ±2 % of each other on the mesh steps, pass the golden RDP captures, and show its gain in a same-ROM A/B where it has one.

**Wave log.**

| Wave | Stages | Sitting | Result |
|---|---|---|---|
| 0 | S3b; then S12a (first stage through the agent flow); the 2026-12-02 docs audit fixed by three docs agents | 2026-12-02 | S3b ✔ (D26 fixed). The same ROM ran 6–12 % faster than in September: 3Dos 1.7.0 Unleashed+ (D41), now the reference; baselines measured again. Docs audit merged (≈110 fixes by three agents; the reviewer checked ≈380 claims: 1 must-fix and 6 should-fix, applied). S12a ✔: one developer agent and one reviewer; the review's one finding (per-instance arrays on stack lines) was fixed at integration; second sitting of three ROMs (anchor, plain, pad448), each from one reset |
| 1 | S12b ∥ S4a ∥ S4b; Blender: template, test meshes, exporter JSON mode | 2026-12-02 | S12b ✔ and S4 ✔. Three developer agents in parallel and one reviewer each; one fix round per stage (S4a: 1 must-fix, denormal floats; S12b and S4b: none). One sitting of five ROMs: anchor, S12b playlist, S12b debug (controller), S4 playlist, S4 debug (viewer); the anchor reproduced the morning's run (25 of 28 steps to the last digit). Both stages hot-neutral; S12b moved mesh steps by −1.5 % and S4 by +0.9 % through unpinned code alone (D37). The Blender tools did not load into the session; the orchestrator drove the registered MCP server with a small client. S4b was developed against a stub loader and rebased onto the real one for its fix round: the contract-first split worked |
| 2 | S9 ∥ S10 ∥ S5 (hot); then S15 (the showcase scene); tooling and D37 by the orchestrator | 2026-12-02 | S9 ✔, S10 ✔, S5 ✔, S15 ✔. **The sitting ran itself:** debug ROMs now restart into the next uploaded ROM on request and send pictures of the screen, so after one press of reset more than 50 ROMs ran as unattended chains through the evening (benchmarks, padded twins, picture runs, tours). **D37 found and fixed with them** (the render path's unnamed float constants, pinned at colours 0x1C00 / 0x1E40): a drawn triangle costs 8.98 µs in every build, and plain against `LAYOUT_PAD=448` is within ±0.5 % on mesh steps for every stage of the wave. Four developer agents (S9, S10, S5, S15) and four reviewers; every review led to a fix round, none found a must-fix in a stage's own logic except S15's NULL path; S9 came back once more for a validator finding that turned out to be libdragon's. Blender by the orchestrator: the panorama, the boulder and barrel level chains, the showcase props. What stays open: the texture steps drift +2 to +3 % per stage with the unpinned upload code (+5 % over the wave, +2 % in the padded twin) → S6; the light animation's 25 µs against 20; the grade's 1.6 ms of RDP; the mesh phase has about 110 bytes of I-cache left |
| 3 | base: the game boots into the Showcase; then S11a ∥ S7a ∥ S6 (hot) | 2026-12-03 | Base ✔ verified-hw 2026-12-03 (asked for by the owner): the Showcase is the scene the game boots into and returns to, the original demo is the Legacy scene (Debug → Scene = Showcase / Benchmark / Viewer / Legacy), and the Start menu's driver is shared (`scenes/game_menu.c`; a scene's scope greys out the options it does not apply, which also covers the shared Start-menu driver planned for S12c). Bench = All and Shade 0 regressions against the Wave 2 final ROM in one unattended chain, the Showcase tour 8.2–11.0 ms at 60 FPS, Reset Soak in the Showcase 0 B, hot-neutral ([BENCHMARKS.md](BENCHMARKS.md), "Wave 3 base"). Stages: S11a ✔, S7a ✔, S6 ✔, all verified-hw 2026-12-03 in two unattended chains (11 ROMs, no reset by hand), the owner watching the display modes at the TV. Three developer agents and three reviewers; S11a and S7a came back with no must-fix, S6 with one (the TMEM owner's state started zeroed, so slot 0 could count as resident before any load; the host test had hidden it by resetting first). Decisions by the orchestrator: S6's acceptance restated before it started; Bench = Display runs a mode as twelve 5-second parts (three runs of the kind in one ROM); benchmarks force the boot display mode. Blender by the orchestrator: three sprite sheets for S7 (`assets/blender/sprites.blend`). What stays open: D44 (the picture shifts about a pixel with VI Filter = Off); libdragon's `GAMMA_CORRECT` (upstream report optional); texture steps +2 % with the layout pad (the bind and load paths are unpinned); cross-frame TMEM residency needs text and blits confined to part of TMEM; the mesh phase still has about 110 bytes of I-cache |
| 4 | S12c (two agents: defects and the viewer menu; mesh memory) ∥ S8 (hot); the developer-usability audit (§7.8) and its documentation packages WD1–WD4; then S7b (hot) | 2026-12-03 | S12c-1 ✔, S12c-2 ✔, S8 ✔ (all verified-hw 2026-12-03 in four unattended chains, 16 ROMs), WD1–WD4 ✔. Six developer agents (three stages, two documentation packages, and the audit as a seventh, read-only) and five reviewers. Every review changed its stage: S12c-1's new debug check overwrote sprites with short palettes; S8 had made shadows depend on the engine's floor and left three paths undrawn; S12c-2 used more heap than before in scenes with few small meshes; the docs told the reader to switch scenes every frame. The orchestrator's part: the developer rule and the audit (§7.8), the layout fix for S8 (`LightConfig` packed to 216 bytes), `scene_draw_list` pinned, the trim call in `scene_init()`. Found: D44 (explained), D45 (specular highlights on the wrong side, fix pending). What stays open: S7b; the translucent steps' 3–5 % layout spread (pin the mode helper); the owner's TV check for D44; texture steps ±3 % with the bind path unpinned |
| 5 | the engine/game boundary (§7.8): WC5 ∥ WC2 ∥ WC3, WC4; then WC6 ∥ WC7; then WC8 (hot); WD5, WD6 and `GETTING_STARTED.md` | 2026-12-03 – 2026-12-04 | WC4 ✔ (the layout checkers' game roots in `tools/hot_game.py`), WC2 ✔ verified-hw 2026-12-03 (`snd_set_bank()`; Bench = All, Audio, RSP and UI 0 regressions); the Makefile tolerates deleted headers (`-MP`) and `make clean` keeps `build/`'s captures; WC3 ✔ verified-hw 2026-12-03 (presets and fonts a game defines, default initialisers, limits that log, any divisor of the display rate as a cap; All, Audio, RSP and UI 0 regressions, the pad448 twin within +1.9 %, the Showcase tour 8.13–10.94 ms); WC5 ✔ verified-hw 2026-12-03 (the game's option table, `menu_driver`, Debug items by registration, `engine_options_apply()`, `tools/check_boundary.sh` in CI; All, Audio, RSP and UI 0 regressions; the tour ROM now runs Menu Sweep: 34 items, 153 options). Found with it: the Showcase is 0.1–2.2 % slower because the cold per-draw light setup (`lighting_vertex_setup`, `shade_records_cold`, 3.2 KB) moved onto the I-cache lines of `fill_records` and `mesh_draw`; neither `LAYOUT_PAD` nor `HEAP_PAD` moves it off → WC8 pins the per-draw cold helpers at measured colours (with `set_mode_special` and the bind path); WC6 ✔ verified-hw 2026-12-03 (`engine_init_ex()` / `EngineConfig`, `make GAME=<dir>`, `examples/minimal` built in CI, `docs/GETTING_STARTED.md`; All, Audio, RSP and UI 0 regressions; the minimal game on the console: 60 FPS, 1.5 ms of CPU, ROM 384 KB); WC7 ✔ verified-hw 2026-12-03 (`texture_load()` and the demo's texture plan as game data, `mesh_textures`, floor and shadow defines, `scene_init()` resets engine state, `Scene.inherit`; All, Assets and Shade 0 regressions, TMEM inside the gate in the padded twin: the unpinned bind path moved); the layout checker skips a phase a game never draws (`PHASES_USED`); five layouts of a warm block for the per-draw cold helpers measured (BENCHMARKS.md): layout 5 went into WC8a ✔ verified-hw 2026-12-03 (the warm block in `hot_text.ld`, checked by `hot_text.py`: the Showcase 2.3 % faster, texture and smooth steps 2–3 %, and the padded twin now measures the same as the plain build); WC8 ✔ verified-hw 2026-12-03 (the engine owns the per-object loops: `render/instance.h`, scene objects with a mesh, `scene_draw_shadows()`; `floor_set_colors()`; per-camera orbit limits; no game file holds pinned code, `hot_game.py` lists no roots; 0 regressions in six kinds, 64 pillars 14.78 → 14.63 ms, the hot block 608 bytes shorter, golden RDP 24 of 24). **The boundary (§7.8) is done: F1–F7, F9–F24, F33–F38 closed.** Then, 2026-12-04: the docs audit WD5/WD6 ✔ (every doc checked against the code from the newcomer's path; 18 snippet files compiled in both variants; the link check joined CI); D47 found and fixed ✔ verified-hw (anchored data: found in S7b's first console run, every Bench = All step +0.13–0.17 ms from moved library data; the anchored tree measures as the anchor did, every step −1.2 to +1.1 %; +17.9 KB of static RAM); S7b ✔ verified-hw (animated billboards and textured particles: Bench = All 0 regressions plain and pad448, at most 0.07 ms a step; uploads per frame = the sheets on screen; a textured particle 22.9 µs against a flat one's 14.2; the Showcase's torch views +0.22–0.27 ms at 60 FPS; golden RDP 24 of 24; three review rounds; planned in Wave 4, §7.3, and verified in its own sitting after this wave's packages). Phase 3's last stages, S11b and the exit S14, are Wave 6 |
| 6 | closes Phase 3: S11b-base, then S11b (hot) ∥ S14a housekeeping ∥ T0 (the Tiny3D spike of §8.2: a throwaway worktree, nothing merged); then S14 exit. S13 dropped | 2026-12-04 – | plan approved by the owner 2026-12-04; S11b-base ✔ verified-hw 2026-12-04 (benchmark kinds can be boot-only: `BENCH_KINDS_MENU` 20 of 24, `BENCH_KINDS_BOOT` Layout, RSP, Display; Bench = All 0 regressions against the anchor, −1.0 to +0.0 %, Bench = Layout runs from its boot ROM; only the Showcase's boot tour sends pictures); S14a ✔ 2026-12-04 (docs only: this document's stale sections, the exit criteria's honest state in §7.6 and what S14 has to measure, defect notes, the docs that still described Tiny3D as a distant future); S11b and T0 in development **Housekeeping 2026-12-04 (the owner's decisions):** the 35 local `stage/*` and `wave/*` branches of Waves 2–5 and S14a deleted (their content is on `main`; none was pushed; `main`, `wave/6` and the two running stage branches stay); the libdragon findings written up in [LIBDRAGON_FINDINGS.md](LIBDRAGON_FINDINGS.md) in place of upstream reports; D44 closed as documented. **T0 ✔ 2026-12-04, go** (the Tiny3D spike on the console, four chains: Tiny3D `2f509c4` unpatched at the pin and through the frame queue; 64 pillars 14.59 → 1.96 ms of CPU; a mixed frame correct with `tmem_invalidate()`; 600 s with music 0 late, 0 torn, 0 gaps; resets leak 0 bytes; it runs in 4 MB; a ring of 1 matrix slot fails and the depth rule is known; a Blender 5.2 + Fast64 model drawn; U1 dropped: §8.2). One reset asked of the owner: the first Blender test model asserted in libdragon (a repeating texture 96 texels wide), which became a rule for T3's checker. **S11b ✔ verified-hw 2026-12-04** (material effects: repeat, scroll on a fixed-point clock, a 2-cycle detail texture, mipmaps as one TMEM-owner chain; the MSH1 effects section; host 8,813 checks; a developer agent cut off once by a network error and resumed from its uncommitted work; a fresh reviewer: no must-fix, three should-fix items fixed (a plain fallback that kept the detail combiner tripped libdragon's RSP assert in ares before the fix), golden RDP 24 of 24 before and after; one console chain of six ROMs: 0 regressions, the cost table, eighteen pictures; the heap step the developer could not explain traced to libdragon's mixer). Left for S14: the exit measurements. **S14 ✔ 2026-12-04: Phase 3 is complete.** The exit sitting: the overclock off for two ROMs at the owner's hands (the stock-timing record), then on Unleashed+ every benchmark kind, the boot-only kinds, the tour and the Showcase unattended, the start build as the anchor last (it predates remote restart, so the owner reset the console once after it). No step slower than the start build; the heap criterion not met as written and restated by the owner (peak of the tour's `TOUR_HEAP` rows ≤ 1,536 KB; today 1,254 KB); the stage log (§7.9) drafted by an agent from §7.3, the wave log and BENCHMARKS.md: its commit hashes are checked against the history, its figures are quoted from those records, not measured again. |
| 7 | Phase 4 opens: T1 (the Tiny3D build integration), alone | 2026-12-04 – 2026-12-05 | **T1 ✔ verified-hw 2026-12-05.** One developer agent with one fix round, a fresh reviewer: one must-fix (the module was the only caller of two small engine functions in release builds, so linking it moved every function after `engine.o`; the module now reads the engine's frame state through inline readers) and the smaller items done (an out-of-memory path that could pass the after-RDP limit, boundary rule 6 accepting guards that are always true, CI comparing only the debug twin, an unchecked allocation in the quoted example, `docs/THIRD_PARTY.md`). Integration: one docs conflict; found on Windows that a freshly initialised submodule checks out with CRLF (SETUP.md has the commands). One chain of six ROMs with one build date: the plain benchmark build, its twin with the module linked, the plain build again, the same pair for Bench = RSP, the example's self-check. The linked twin against the plain build: Bench = All −0.2 to +1.0 % (the +1.0 % is 0.01 ms on the empty scene, and the plain build's own repeat shows the same), Audio, UI and RSP within ±0.2 %, 0 audio gaps, 64 pillars 14.60 ms in both. The example on the console: the Tiny3D cube beside the CPU-path pillar at 60 FPS, ten resets 0 bytes, the validator 0 errors. `main` moved after the result. |
| 8 | T2 (measurement; touches the frame loop: integrated last) ∥ T3 (the asset pipeline) | 2026-12-05 – | **T3 ✔ verified-hw 2026-12-05.** One developer agent with one fix round; it ran Blender in background mode only, with Fast64 in a folder of its own (one early run read the owner's Blender configuration without saving anything, because it lacked `--factory-startup`; every documented command line has the flag now, the CPU path's exporter included). A fresh reviewer: one must-fix (the checker accepted, and its message recommended, a palettised texture paired with another kind in one material, which Tiny3D draws through the wrong palette mode: refused now), and it confirmed in Tiny3D's source every importer defect the developer had met and found three more: [TINY3D_FINDINGS.md](TINY3D_FINDINGS.md), written by the orchestrator. No engine code changed (the demo and the minimal game byte-identical). On the console: the example with the lantern from Blender at 60 FPS, 2.64 ms of CPU (2.61 before the model), ten resets 0 bytes, the validator 0 errors, the cube beside it unchanged. Beside it, the T1 example had run 97 minutes on the console unattended: 586 rows at 60 FPS, none late or torn, the heap constant. T2: built and in review. |

**What became of the open items of Waves 2–4** (S14a, 2026-12-04; the rows above are the records as written):
- **Wave 2.** The texture steps' drift with the unpinned bind and upload code: S6 made most uploads unnecessary, Wave 5 WC8a pinned the bind path in the warm block; libdragon's upload path (~7 KB) is still unpinned, so steps that upload for nearly every object still move 2–5 % (WC8). The light animation's 25 µs against 20: accepted as measured (§7.6). The grade's 1.6 ms of RDP: no single pass can be cheaper; the grade is off by default. The mesh phase's ~110 bytes of I-cache: about 600 since WC8.
- **Wave 3.** D44: explained in S12c; closed 2026-12-04 as documented behaviour (the owner confirmed the shift at the TV, §2). libdragon's `GAMMA_CORRECT`: documented in [LIBDRAGON_FINDINGS.md](LIBDRAGON_FINDINGS.md) (finding 4), not reported upstream (the owner, 2026-12-04). The texture steps with the layout pad: WC8a (above). Cross-frame TMEM residency (text and blits confined to part of TMEM): not taken up; text, HUD blits and the panorama still empty TMEM every frame ([TEXTURES.md](TEXTURES.md)). The mesh phase: WC8.
- **Wave 4.** S7b: verified 2026-12-04 (Wave 5's row). D45: fixed and verified on 2026-12-03, between the Wave 4 and Wave 5 sittings. The translucent steps' 3–5 % layout spread: WC8a pinned the mode helper `set_mode_special`; the Alpha steps still move about ±3 % with libdragon's unpinned `rdpq_mode_*` code (WC8a, WC8). D44's TV check: the shift confirmed 2026-12-04, D44 closed as documented. The texture steps with the bind path unpinned: WC8a.

**Phase 4 scouting.** The side track planned here (one agent builds Tiny3D against the pinned libdragon in a throwaway worktree) never ran in Waves 2–5. It is stage T0 of Wave 6 now, with a full question list and go/no-go criteria (§8.2). **It ran on 2026-12-04: go (§8.2).**

---

### 7.8 The engine as a product for developers (audit of 2026-12-03)

The owner, 2026-12-03: "make sure that the documentation of all these new features are up to date so that developers know how to leverage this features. Make sure everything is modular and configurable and nothing is hardcoded - remember this is a engine that we want the developer to have full control over its feature set and be as easy as possible to use." The rule is in CLAUDE.md (Conventions) and in the stage agents' definitions; every stage brief carries it from Wave 4 on. A read-only audit of the tree at `2cb7078` measured the distance. Its verdict: each subsystem is well built and several Phase 3 features are documented to a high standard (LOD, SKY, SPRITE_ANIM, TEXTURES, DISPLAY, LIGHT_ANIM), but the engine as a whole is still the demo with an engine inside it: it does not compile without the demo, `engine_init()` loads the demo's fonts and sounds unconditionally, the demo's option table, sound bank, scene list, cube textures and floor live in engine directories, nothing can be switched off, CI requires the demo's functions, a game that wants fast drawing must write pinned code, and there is no newcomer path in the docs. The rendering core can stay as it is.

**Findings** (F-numbers are referred to by the work packages and their briefs; "hot" = the fix touches pinned code or data):

| Id | Kind | Where | What is wrong → fix |
|---|---|---|---|
| F1 | boundary | `src/ui/settings.h:19`, `settings.c` | The settings module is the demo's option table and includes `scenes/demo_controls.h` → the engine keeps the mechanism and takes a game-supplied table (`settings_init(menu, &table)`); the demo's ids and table move to `src/scenes/` |
| F2 | boundary | `src/debug/debug_menu.c:6,14-26`, `main.c` | The Debug tab hardcodes the game's scenes and the benchmark kinds, and its Dialog item is one scene's → `debug_menu_set_scenes()`, game-registered items |
| F3 | switchable | `src/engine/engine.c:301-340`, `ui/text.c:34`, `audio/audio.c:220` | `engine_init()` takes no configuration: always audio, two fixed fonts, every sound of the bank (asserts when one is missing), a fixed banner → `engine_init_ex(const EngineConfig *)` with `ENGINE_CONFIG_DEFAULT` |
| F4 | boundary | `src/audio/sound_bank.*`, `audio.c:75`, `scenes/game_menu.c:43-60` | The audio module compiles in the demo's sound list; the menu driver hardwires `SFX_MENU_*` → `snd_set_bank()`, the demo's table in `src/scenes/`, menu sounds from a struct |
| F5 | switchable | `tools/hot_text.py:59`, `hot_data.py:56`, `hot_data.ld:89` | The layout checkers name demo, benchmark and showcase functions as roots and fail without them → engine roots and game roots apart, a missing game root is a note |
| F6 | ergonomics, hot | `demo_scene.c:299,1100`, `showcase_scene.c:176`, `MESH_SYSTEM.md:589` | No engine-owned mesh-object draw callback, shadow-caster pass or instance-table loop: every scene writes pinned code, and the mesh phase has ~110 B → engine-owned draw paths (the existing loops moved byte-identical), scenes migrate |
| F7 | docs | `README.md`, `docs/` | No path from clone to "my own scene, mesh, texture, sound, options, controls"; no index by task; no engine/game map → `GETTING_STARTED.md`, `INDEX.md` |
| F8 | docs | `EXTENDING.md:34-81`, `INPUT.md:25-58` | The minimal-scene example does not compile (`ARRAY_LEN` without `engine/util.h`, `my_scene.h` not shown) → fix; compile doc examples in CI |
| F9 | docs | `EXTENDING.md:95-113`, `SCENE_SYSTEM.md:106`, `MENU_SYSTEM.md:253`, `ARCHITECTURE.md:526`, `DEBUGGING.md:23` | Docs still say the demo scene drives the Start menu, and show the old manual snippet → one canonical `game_menu_*` snippet |
| F10 | docs | `EXTENDING.md:327-346` | Menu capacity row wrong (Settings 12/12, Sound 3, Lighting 12/12, Environ 8, Controls 11, Debug 12/12); the recipe's example adds an option to a full tab and fails a static assert |
| F11 | docs | `README.md:9,65-137` | The ROM boots into the Showcase but "Current Demo" and the controls describe the Legacy scene |
| F12 | docs | `ARCHITECTURE.md:264-460` | Lighting, shadows, the floor and atmosphere have no subsystem doc or API reference → `LIGHTING.md` |
| F13 | ergonomics | `src/debug/testbed.c:61-67` | Menu Sweep skips tabs and items by label string: a renamed Debug tab gets swept (Crash Test fires) → a no-sweep flag on tabs and items |
| F14 | boundary | `render/texture.c:29-54`, `cube.c` | `texture_init()` loads the demo's six cube faces; `TEX_CUBE_*` are engine constants; no slot allocator → paths to the game, `cube_init(slots)`, `texture_load(path, lo, hi)` |
| F15 | boundary | `scenes/viewer_scene.h:50-64`, `asset_view.c:129` | The reusable mesh texture resolver lives in the viewer scene; the showcase borrows it → engine `render/mesh_textures.c` |
| F16 | hardcoded | `render/floor.*`, `lighting.c:58` | The floor is fixed (y −100, ±500, 10×10, greys); `lighting_init` repeats −100 and 80 → named overridable defines, a colour setter (the setter is hot-changing) |
| F17 | hardcoded | `render/camera.c:8-10,311` | Orbit limits are file statics for every camera → fields of `CameraConfig` (the pinned camera copy grows: layout check) |
| F18 | hardcoded | `render/atmosphere.*`, `sky_band.h:141` | Presets are a closed enum applied by id; haze thresholds tuned to the demo's world scale → `atmosphere_apply(const AtmospherePreset *)`, thresholds configurable |
| F19 | hardcoded | `ui/text.*` | Four fixed fonts, no API for a game's font → `text_load_font(id, path)` |
| F20 | ergonomics | `render/mesh.h:22-27` | `MATERIAL_TEXTURED` is 0, so a zero-initialised material is textured on slot 0 → `MATERIAL_FLAT()` / `MATERIAL_TEX()` initialisers (the enum stays: MSH1, hot compares) |
| F21 | ergonomics | `scene/scene.h:27-49` | A zero-initialised `SceneObject` is invisible, inactive, scale 0 → `SCENE_OBJECT_DEFAULT` |
| F22 | ergonomics | scene_objects, collision, physics, particle, mesh_build, settings | Limits fail silently → a log and a debug assert at each (cold paths) |
| F23 | ergonomics | grade, panorama, shading override, action names, display options, fog/sky | Engine state survives scene switches and every scene restores it by hand → the scene manager resets a documented set |
| F24 | ergonomics | `scene/scene.c:39-63` | `scene_init` does not reset the camera |
| F25 | docs | EXTENDING, MESH_SYSTEM, UI, RENDERING, ARCHITECTURE, README, DEBUGGING, AUDIO, SHOWCASE, ENGINE, SCENE_SYSTEM | Stale statements: "Gouraud is planned", uploads per draw, "no VI anti-aliasing", kind counts, "back to the demo", the missing `update` hook, old comparison CSV, `ENGINE_HOT_LOOP` for the showcase's loop |
| F26 | docs | `README.md:139-239`, `ARCHITECTURE.md:695+` | Doc lists and the project structure omit Phase 3 modules and docs |
| F27 | docs | `engine_config.h:4-6` vs UI styles, overlay, panorama | The config header invites changing the resolution; much assumes 320×240 → document as fixed, list what a change touches |
| F28 | hardcoded | limits in ~17 headers | Limits are scattered, with no table and no word on which are safe to change and which are bound to the pinned layout → `CONFIG.md`, then `#ifndef` guards on the safe ones |
| F29 | docs | `SPRITE_ANIM.md`, `EXTENDING.md:264` | Nothing draws animated sprites before S7b, but the recipe reads as complete |
| F30 | docs | `SHOWCASE.md` | A stage report, not "how a scene like this is built" |
| F31 | docs | EXTENDING, instance_table.h | No decision guide for drawing many objects |
| F32 | docs | `EXTENDING.md` | No recipes for sky and grade, LOD chain, animated light, particle effect, billboard, physics body, camera, atmosphere, UI style, font, HUD panel, display options, booting into one's own scene |
| F33 | hardcoded | `engine.c:120-130` | The frame budget only knows 30 and 60 FPS |
| F34 | switchable | `Makefile` | Every ROM links the benchmark, viewer, showcase; the game's identity (title, ROM names, twin list) is in the shared Makefile → `ENGINE_DEMO=0`, `GAME_TITLE` |
| F35 | boundary | `scenes/game_menu.*` | The menu driver, an engine component, lives in `src/scenes` and depends on `main.c`'s global → `src/ui/menu_driver.*` with the menu passed in |
| F36 | boundary | `settings.c:291-303` | Only the Legacy scene's actions for player 1 can be remapped |
| F37 | hardcoded | `billboard.c:32`, `cube.c:4` | Billboards and the cube assume 32×32 textures |
| F38 | ergonomics | `particle.h:66` | An emitter definition on the stack silently gives no particles → debug assert |
| F39 | ergonomics | `scene/scene.h:53-87` | Every static `Scene` embeds its worlds: ~11 KB of BSS per scene |
| F40 | ergonomics | loaders, getters | Inconsistent naming and return conventions → a documented convention for new APIs |
| F41 | docs | `ENGINE.md` | Does not say what `engine_init` needs in the ROM, nor the 32-call limit of `engine_call_after_rdp` |
| F42 | docs | `CLAUDE.md` | Stale gotchas → fixed with the Wave 3 and Wave 4 edits; recheck at the wave's end |
| F43 | nit | `src/main.c:37-38` | A garbled duplicated comment |

**Work packages.** Documentation: WD1 newcomer path (README, `INDEX.md`; `GETTING_STARTED.md` once a minimal game exists: WC6); WD2 `LIGHTING.md` + ARCHITECTURE (F12, F26); WD3 `CONFIG.md` (F27, F28); WD4 feature doc fixes (F25, F29, F30, F31); WD5 EXTENDING (F8, F9, F10, F32) and WD6 the docs the Wave 4 stages are editing, after those stages. Code: WC1 Menu Sweep flags (F13); WC2 the sound bank as game data (F4); WC3 cold engine APIs (F17, F18, F19, F21, F22, F38); WC4 the layout checkers' roots (F5, orchestrator); WC5 engine/game decoupling (F1, F2, F35, F36) with a CI check that no engine directory includes `scenes/`; WC6 `EngineConfig`, build switches and a minimal example game built in CI (F3, F33, F34); WC7 render ergonomics (F14, F15, F16, F20, F23, F24, F37); WC8 engine-owned pinned draw paths (F6, hot-changing). Status is kept in the wave log (§7.7). **Done 2026-12-03 (Wave 4):** WD1 without `GETTING_STARTED.md` (README, `INDEX.md`), WD2 (`LIGHTING.md`, ARCHITECTURE), WD3 (`CONFIG.md`: 135 limits with their class, the build and runtime options), WD4 (the Showcase walkthrough and decision guide, quick starts and fixes in eleven feature docs): two documentation agents and one reviewer; every example compiled against the headers in both variants; the review caught an instruction that would hang a game (a scene switch called every frame), six limits classed safe that were not, and estimates quoted where console measurements existed. Found by them, for the code packages: the specular half vector uses the camera's view direction with the wrong sign (`lighting.c:79`, `:185`: highlights fall on faces turned away; D45, a sign flip in pinned code that changes the picture); `point_light_count` is not clamped in the flat and floor paths; the mesh limits are repeated as literals in `tools/blender_mesh_export.py`; `STACK_SIZE_BYTES` mirrors libdragon's private value unchecked.

**Status on 2026-12-04** (S14a, from the wave log and the documents; nothing re-audited): **closed** F1–F7, F9–F24 and F33–F38 (Wave 5, §7.7), F12 and F26–F28 (WD2, WD3), F25 and F29–F31 (WD4), F9, F10 and part of F32 (WD5), F41 (ENGINE.md documents `EngineConfig`, what each option loads, and the 32-call limit of `engine_call_after_rdp()`), F42 (CLAUDE.md, rechecked at each wave's end) and F43 (the comment in `src/main.c` reads cleanly). **Partly open:** F8 (CI checks that GETTING_STARTED.md, MENU_SYSTEM.md and the README quote the minimal example's real code, `tools/doc_snippets.py`; the other docs' examples were compiled once in WD5/WD6, not in CI) and F32 (INDEX.md still lists nine tasks with "no recipe yet"). **Open:** F39 (every `Scene` still embeds its object, collision and physics arrays, ~11 KB of BSS per scene; CONFIG.md "Other fixed parts") and F40 (no documented convention for the names and return values of new APIs was found in the docs). The documentation agents' findings for the code packages: D45 fixed; `point_light_count` clamped on the frame's copy (`scene_light_clamp()`, WC3); the exporter reads the limits from `mesh.h` through `tools/mesh_build.py` when it runs from its file (its literals are the fallback when its text is pasted into Blender); `src/debug/memstats.c` derives the stack size and logs a value other than libdragon's (`STACK_SIZE_EXPECTED`).

---

### 7.9 Phase 3 stage log

How Phase 3 ran, stage by stage, in the order the stages were verified. S0–S3 were built in sequence in September 2026; from 2026-12-02 (S3b's console result on) the stages ran in parallel waves (§7.7): developer and reviewer agents in git worktrees, one squashed commit per stage, and a console sitting per wave that starts with an anchor ROM of the last committed stage and, since Wave 2, runs as an unattended chain. Every result from S3b on is in the reference mode, the Analogue 3D on 3Dos 1.7.0 with Unleashed+ (D41), and "0 regressions" compares Bench = All with the ROM before it in the same sitting unless other kinds are named.

| Stage | Commit | What shipped | What the A3D test showed | Defects |
|---|---|---|---|---|
| S0 · Kickoff | f0c646c | §7 rewritten from what Phase 2 measured (stages S0–S14); `docs/BLENDER_MCP.md` and `tools/blender_mesh_export.py` committed | docs only | — |
| S1 · Measurement | f573e87 | Bench = Mesh (each shape also not submitted), `make HEAP_PAD=N`, golden RDP captures (`rdp_log_to_hex.py --golden`, 18 steps) | libdragon's submission 9.1–9.6 µs per triangle: 55 % of a pillar's `mesh_tris`, 27 % of a sphere's; the heap moved 1 MB: every step within ±0.2 % CPU; vs S13 0 regressions | D37: not RDRAM placement |
| S2 · Audio/RSP wait (S2a, S2b) | 99ba47e, 80b73b5 | the frame queue (`engine_call_after_rdp()`), the asynchronous mix (`mixer_try_play`), `snd_starved`, Bench = RSP; the queues from a pool of four, released on scene switches | objects 48 40.6 → 60 FPS, objects 64 30.6 → 40 FPS, `rsp_wait` 0, 0 audio gaps; lag up to +1 vblank where the RDP's share is large; segmented submission +3 % CPU and no less lag: dropped | D38 fixed |
| S3a · Vertex cache | 95a4984 | each visible face group's vertices transformed once into records the triangle formats read; `mesh_finalize()` splits groups over 32 vertices; the old path selectable in Bench = Mesh | `mesh_tris` per drawn triangle in one ROM: pillars 14.4 → 10.8 µs (−25 %), spheres 32.2 → 22.1 µs (−31 %); golden captures identical; objects 64 40 → 43.1 FPS; `LAYOUT_PAD=448` +5–6 % CPU at 32–64 pillars | D26's remainder located |
| S3b · Mesh draw header (Wave 0) | b8e116e | `mesh_finalize()` writes a draw header, the face groups and the materials into the geometry block; drawing reads only `mesh->draw`; `mesh_set_material()` | `LAYOUT_PAD=448` vs plain +0.5 to +0.8 % on objects (S3a in the same sitting +4.0 to +7.0 %); vs S3a 0 regressions; the same ROM ran 6–12 % faster than in September, so the baselines were measured again; start → S3b: objects 64 34.4 → 60 FPS | D26 fixed; D41 found, mitigated |
| Wave 0 · Worktree tooling, docs audit | a25db7d, 3d5ca34 | `tools/wt.sh`, `tools/hot_map.py`, the stage developer and reviewer agents, `docs/WORKFLOW.md`, §7.7; about 110 stale statements fixed in 17 documents | not measured on its own: comment-only source edits, the hot map unchanged | — |
| S12a · Merge refactors (Wave 0) | 6b22801 | benchmark kinds from one `BENCH_KINDS` list, a kind in its own `bench_<kind>.c` behind `bench_kind.h`, `bench_draw_objects` driven by a pinned instance table, boot playlists (`BENCH_KIND="ALL MESH"`), per-asset `.mksprite` flags | vs the anchor (S3b) 0 regressions (objects, lights, shadows +0.4 to +1.4 %); golden captures 24 of 24; `LAYOUT_PAD=448` +0.8 to +1.3 % on mesh steps; `bench_draw_objects` 752 → 216 bytes | — |
| S12b · Hygiene (Wave 1) | 1c33cb9 | a tab with no enabled item has no cursor (`MENU_NO_CURSOR`); the Start menu's text cache freed while the menu is closed; a scene's cleanup closes an open menu as Cancel | heap 926,000 B before the first open, 930,088 B after five open/close cycles (the 98,216 B cache stayed allocated before); Bench = All and UI 0 regressions (0.6–2.2 % faster: layout); Reset Soak 0 B | D40 fixed; D42 found |
| S4 · Runtime meshes, viewer (Wave 1) | 2ad14fe | `assets/meshes/*.json` → `tools/mesh_build.py` → `rom:/meshes/*.mesh` (MSH1), `mesh_load()`, the exporter's JSON mode, the mesh viewer scene, Bench = Assets | the loaded pillar +0.2 to +0.5 % of the C pillar in one ROM; loads 0.7–6 ms per file; four Blender meshes shown in the viewer; an 8.6 KB flat-shaded rock 27 µs per drawn triangle against the sphere's 20; vs S12b 0 regressions | D43 found |
| Wave 2 tooling · Remote restart, pictures, D37 | ff8b30f, edbfbb9 | `src/debug/remote.c`, `tools/a3d_run.ps1`, `BENCH_SHOTS=1`; the render path's unnamed float constants pinned (`hot_data.ld`, colours 0x1C00 and 0x1E40) and checked by `hot_data.py` | a remotely restarted run measures like a reset one (27 of 28 steps equal); more than 50 ROMs ran unattended; a drawn triangle 8.98–10.15 µs across padded builds before the pin, 8.98 µs in all five after | D37 root-caused and fixed |
| S9 · Sky panorama, grade (Wave 2) | e5ad9f0 | `sky_draw()` with a 1280×64 CI4 horizon band over the gradient; grade presets and the scene fade as one blended rectangle each (`postfx.c`); Bench = Sky; bloom: no-go | sky 230 µs of CPU (the gradient alone 198), RDP +0.27 ms; grade 1.62 and fade 1.68 ms of RDP against a 1 ms target no single pass can meet: the grade is off by default; Bench = All and UI 0 regressions | — |
| S10 · LOD, animated lights (Wave 2) | 3423d4f | `MeshLOD` chains chosen in update (`mesh_lod_select`, `mesh_lod_bands`), `light_anim.c` (flicker, pulse, orbit, path), Bench = LOD | 64 boulders 27.2 → 15.0 ms (36.6 → 60 FPS), 1,519 → 792 triangles; selection 54 µs a frame; four animated lights 25.4 µs a frame against a 20 µs target; vs S9 0 regressions | — |
| S5 · Gouraud shading (Wave 2) | c1c055f | `Material.shading`: smooth groups lit per vertex and drawn with the shade formats; `mesh_set_shading_override()`; Bench = Shade | smooth against flat in one ROM: spheres 0.93×, with four point lights 1.08×, 64 boulders 27.7 against 34.0 ms; flat path: golden captures 24 of 24, Bench = All +0.0 to +0.7 % on mesh steps; `LAYOUT_PAD=448` within ±0.3 % | — |
| S15 · Showcase scene (Wave 2) | 4d1694f, fef4e78 | a courtyard of 22 Blender props around the relic cube: LOD chains, four animated lights, times of day with grades; the measured tour (`make SHOWCASE=1`); the pinned per-object table in `engine/instance_table.h` | 60.0 FPS in all ten views with 8.25–11.10 ms of CPU (390–560 triangles); the final tree vs the S5 ROM: mesh steps +0.1 to +0.7 %; additive particles wrap into coloured squares, so the scene's effects are alpha-blended | — |
| Wave 3 base · Showcase as the boot scene | 0ee3610 | the game boots into the Showcase, the original demo is the Legacy scene (Debug → Scene); the Start menu's driver shared in `scenes/game_menu.c`, a scene's scope greys out options (`settings_set_scope`) | vs the Wave 2 final ROM Bench = All and Shade 0 regressions (64 pillars 14.64 → 14.57 ms); the Showcase tour 8.21–11.04 ms at 60 FPS; Reset Soak in the Showcase 0 B | — |
| S11a · Display options (Wave 3) | 084abc9 | Settings → VI Filter and Gamma through `display_change()` at a frame boundary (`engine_set_vi_filter()`, `engine_set_gamma()`); Bench = Display | all twelve modes 60 s at 60.0 FPS, no late or torn flip, VI_CTRL reads back every mode; CPU within 1 % of the default, RDP +0.05 to +0.08 ms in the AA modes; at the TV, Off shifts the picture about one pixel | D44 found; libdragon's `GAMMA_CORRECT` is the dither bit |
| S7a · Sprite animation: logic (Wave 3) | 9549812 | `assets/anim/*.json` → `tools/anim_build.py` → `rom:/anim/*.anim` (ANM1), `anim_sheet_load()`, the `AnimSprite` player, Bench = Anim | 0.92 µs per player per update at 128 players (target 1), a finished player 0.37 µs; events fired equal the events defined in every step; Bench = All 0 regressions | — |
| S6 · TMEM owner, CI4 (Wave 3) | fd426d4 | the TMEM owner (`render/tmem.c`): `texture_bind()` loads only a texture that is not resident; cube faces, marker and tree as CI4; `texture_order_table()`; Bench = TMEM | the Textures steps 16 → 1 / 2 / 4 / 8 uploads per frame and 7–22 % less CPU (one texture 4.33 → 3.38 ms), RDP 1.23 → 1.08 ms; golden RDP 24 of 24; the Showcase tour 8.10–10.92 ms | — |
| Wave 4 · Developer rule, audit (§7.8) | 2cb7078, 45971e6 | the rule in CLAUDE.md and the agents' definitions (documented, modular, configurable, no game knowledge in the engine's directories); a read-only audit: findings F1–F43, work packages WD1–WD6 and WC1–WC8 | docs only | — |
| Wave 4 · WD1–WD4 documentation | a751dae, b5e6b16 | `docs/INDEX.md`, `docs/LIGHTING.md`, `docs/CONFIG.md` (135 limits with their class), README and ARCHITECTURE brought up to the tree, quick starts and fixes in eleven feature docs | docs only; every example compiled against the headers in both variants | D45 found |
| S12c · Hygiene (Wave 4; S12c-1, S12c-2) | 9c62e5b, 4cbe85d | texture slots defer their sprites (`engine_call_after_rdp()`), UiLayer blits split (`ui_blit.c`), the Start menu in the mesh viewer; the vertex-group split grown over adjacent triangles; geometry blocks share pages | Bench = UI under the validator 9 errors → 0 (ares); `tex_early` 0 in all 18 `SCENE` rows; the boulder 3 groups and 85 vertices → 2 and 53; the Showcase's meshes 59.0 → 46.6 KB; All, UI, TMEM, Mesh, Assets and LOD 0 regressions | D42, D43 fixed; D44 explained |
| S8 · Transparency, decals (Wave 4) | f652c1e | `Material.transparency`, back-to-front order (`SceneObject.mesh`, `draw_order_table()`), `MATERIAL_DECAL`, shadows as decals (`floor_shadow_decal()`), Bench = Alpha | the sort 43–66 µs at 32 objects (worst frame 99–113); 32 translucent boxes +0.27 ms CPU and +0.97 ms RDP; Bench = All 0 regressions, golden RDP 24 of 24; the translucent steps move 3–5 % with the layout pad | — |
| D45 · Specular side | bc26374 | the half vector built towards the viewer (`lighting_calculate()`, `lighting_vertex_setup()`); a host test pins the side; the golden RDP file re-baselined | Bench = All and Shade 0 regressions (64 pillars 14.67 → 14.74 ms); the picture changes as it must: the Legacy Sunset view in 39 % of its pixels; 21 of 24 golden steps keep their commands, the three fogged mixes differ | D45 fixed |
| WC4 · Layout checkers' game roots (Wave 5) | ee65b3e, 8228e25 | a game's loops and stack chains listed in `tools/hot_game.py`, where a missing name is a note; the Makefile tolerates deleted headers (`-MP`), `make clean` keeps `build/`'s captures | part of the wave's anchor ROM; the checkers report the same numbers on the shipped ELF | — |
| WC2 · Sound bank as game data (Wave 5) | a8db47c | `snd_set_bank()` / `SND_BANK(table)`, the demo's table in `src/scenes/game_sounds.c/h`; a missing file is a log line and silence | Bench = All, Audio, RSP and UI 0 regressions (64 pillars 14.74 → 14.77 ms); `snd_starved` 0 in every step; Reset Soak 0 B | D46 found, documented |
| WC3 · Cold engine APIs (Wave 5) | 53fd540 | a game's atmosphere presets (`scene_apply_atmosphere()`) and fonts (`text_load_font()`), default initialisers (`SCENE_OBJECT()` ...), limits that log, any divisor of the display rate as a cap | All, Audio, RSP and UI 0 regressions (64 pillars 14.77 → 14.73 ms); the pad448 twin +0.5 to +1.9 % (texture steps −1.4 to −3.5 %); the Showcase tour 8.13–10.94 ms | — |
| WC5 · Options, menu, Debug items as game data (Wave 5) | 7af59ca, 27c02ab | `settings_init(menu, &table)`, `src/ui/menu_driver.c`, Debug scenes and items by registration, `engine_options_apply()`, `tools/check_boundary.sh` in CI; the tour ends with a Menu Sweep | All, Audio, RSP and UI 0 regressions; Menu Sweep 34 items, 153 options, no assert; the Showcase tour +0.1 to +2.2 % (8.25–11.18 ms): the cold per-draw light setup moved onto the mesh code's I-cache lines | — |
| WC6 · `EngineConfig`, `make GAME=` (Wave 5) | 8ec1d56, cfe1aa1 | `engine_init_ex(&ENGINE_CONFIG(...))`, `make GAME=<dir>`, `examples/minimal` built in CI (the checker's `PHASES_USED`), `docs/GETTING_STARTED.md` | All, Audio, RSP and UI 0 regressions (64 pillars 14.72 → 14.77 ms); the minimal game at 60 FPS with 1.5 ms of CPU, ROM 384 KB (release) | — |
| WC7 · Textures, floor, scene reset (Wave 5) | cffc425 | `texture_load()`, the demo's slot plan as game data, `render/mesh_textures`, floor and shadow defines, `scene_init()` resets engine state (`Scene.inherit`) | All, Assets and Shade 0 regressions; Bench = TMEM +1.6 to +5.2 % plain, +0.8 to +4.1 % in the padded twin (the unpinned bind path moved): accepted by the hot-neutral rule; five warm-block layouts measured for WC8 | — |
| WC8a · Warm block (Wave 5) | 46dd9e7 | the per-draw cold helpers (`lighting_vertex_setup`, `shade_records_cold`, `set_mode_special`, `tmem_bind`, `texture_bind`) linked at fixed I-cache colours after the hot block, checked by `hot_text.py` | the Showcase's hero view 10.22 → 9.98 ms (−2.3 %), texture steps 1.7–3.4 % and smooth steps 2.2–3.4 % faster; the padded twin measures as the plain build; 0 regressions in six kinds | — |
| WC8 · Engine-owned draw loops (Wave 5) | 0d804fb | `render/instance.h` (`instance_draw()`, `instance_matrix_draw()`), scene objects with a mesh drawn by the engine, `scene_draw_shadows()`, `floor_set_colors()`, per-camera orbit limits; no game file holds pinned code | 0 regressions in six kinds; 64 pillars 14.78 → 14.63 ms; the hot block 25,856 → 25,248 bytes; golden RDP 24 of 24; the minimal game draws five objects with projected shadows in 2.84 ms | — |
| WD5/WD6 · Documentation audit | fca92a6 | every doc checked against the code from the newcomer's path; 18 snippet files compiled in both variants; the link check in CI | docs only | — |
| D47 · Anchored data | 06a1d2d | the libraries' `.data` and `.bss` linked first from fixed D-cache colours, the heap from colour 0x1400 (`hot_data.ld`); `hot_data.py` checks the three anchors | S7b's first ROM: every Bench = All step +0.13–0.17 ms with no new code running; the anchored tree vs the anchor −1.2 to +1.1 % (HUD within 4 µs); +17.9 KB of static RAM | D47 found and fixed |
| S7b · Sprite animation: renderer (own sitting) | 676dea5 | `anim_texture_load()`, `BillboardData.anim` / `.sheet`, `ParticleEmitterDef.sheet` / `.clip`, parts of a sheet in the TMEM owner, Bench = Sprites; the Showcase's torches on `flame16` | uploads per frame = whole sheets on screen; an animated billboard 85–108 µs (static 89–92); a textured particle 22.9 µs (flat 14.2); Bench = All 0 regressions plain and pad448; the torch views +0.22–0.27 ms | D47 found by its first run |
| README rewrite | f43f119 | the README around the features with 25 console pictures enlarged 3× (`tools/png_scale.py`); two mesh-viewer stops in the tour | no benchmark; the pictures are the console's own framebuffer, the tour ends `TOUR,18,end` | — |
| S11b-base · Boot-only benchmark kinds (Wave 6) | 2c0a5fa, af16ab8 | `BENCH_KINDS_MENU` (20 of 24) and `BENCH_KINDS_BOOT` (Layout, RSP, Display); only the Showcase's boot tour sends pictures | Bench = All vs the anchor 0 regressions, −1.0 to +0.0 % (64 pillars 14.68 → 14.64 ms); Bench = Layout ran its 12 steps from the boot ROM | — |
| S14a · Housekeeping (Wave 6) | 97fd33b | the roadmap's stale sections, the exit criteria's state and what S14 has to measure (§7.6), closing notes in the defect register | docs only | — |
| libdragon findings (Wave 6) | ed28ad0 | `docs/LIBDRAGON_FINDINGS.md`: eight findings at the pin, each ready to be reported, and a checklist for after an upgrade; the 35 merged local branches deleted | docs only; the owner confirmed at the TV that the picture shifts with VI Filter = Off | D44 closed as documented; D18, D31, D46 written up, not reported |
| T0 · Tiny3D spike (a Phase 4 stage, beside Wave 6) | 1cdb443 (results; the spike is not merged) | Tiny3D `2f509c4` unpatched at the pin, drawing inside the frame queue beside the CPU path (`examples/t0spike` on the local branch `stage/t0`); go for Phase 4, the answers in §8.2 | 64 pillars 14.59 → 1.96 ms of CPU, the RDP 8.4 ms on both paths; a mixed frame correct with `tmem_invalidate()`; 600 s with music 0 late, 0 torn, 0 gaps; a ring of 1 matrix slot fails | — |
| S11b · Material effects (Wave 6) | a4716b1 | repeat, scroll, a 2-cycle detail texture and mipmaps on textured materials (the MSH1 effects section); Bench = Material; the Legacy scene's pond and path | repeat or scroll +18 µs per draw, a detail texture +31 µs, mipmaps +4 µs; a full screen of mipmapped ground +0.72 ms of RDP, far contrast 8.47 → 3.81; six kinds 0 regressions (64 pillars 14.64 → 14.60 ms); the Material steps up to +3.2 % in the padded twin | — |
| S13 · PGO spike | — | dropped 2026-12-04 when Wave 6 and Phase 4 were planned (§7.3) | not run | — |
| S14 · Phase 3 exit (Wave 6) | 10af0f7 | every benchmark kind of the exit build in one sitting, with the start build as its anchor; a run with the console's overclock off; `TOUR_HEAP` rows (the heap as each tour stop ends); the heap budget restated by the owner; this log | no step slower than the start build, 23 of 28 steps 11–50 % faster (64 pillars 34.4 → 60 FPS, 29.08 → 14.62 ms); every other kind 0 regressions against its last run; overclock off: +44–65 % CPU, 64 pillars 30 FPS; heap peak 1,254 KB of the 1,536 KB ceiling | D41's open run done |

## 8. Phase 4 — Milestone 1: Tiny3D as a second render path, and the environment showcase

Planned 2026-12-04 from the engine as it stands at the end of Wave 5, Tiny3D's repository as of late November 2026 (MIT, v1.0.0, actively maintained) and a design review; approved by the owner the same day. **The spike (T0, §8.2) ran on 2026-12-04 and its result is go**: Tiny3D works unpatched with libdragon at the pin and through the frame queue, on the console. Its answers are in §8.2, with what they changed in the stages. Nothing else of this section has been built yet.

Why: the CPU path is CPU-bound at about 9 µs per drawn triangle (1,000 triangles in 14.7 ms). Tiny3D moves vertex transform and lighting to the RSP, loads models exported from Blender through Fast64 and glTF, and brings culling data, fog and, for Phase 5, skeletal animation. The limits then move to the RSP and the RDP, and scenes several times larger become possible.

### 8.1 Decisions and rules

**The owner's decisions (2026-12-04).**
- Tiny3D is a **second, optional** render path. A game switches it on at build time (`make T3D=1`, or `GAME_T3D := 1` in its `game.mk`); `examples/minimal` still builds without it; a scene may mix both paths. The CPU path stays: whether it is ever retired is not planned.
- The phase ends with **Showcase 2: a large environment at 60 FPS, without an animated character** (skeletal animation stays in Phase 5). It is a camera tour and a free camera, not a walkable level: the engine has sphere and box colliders only, and terrain collision belongs to the character phase.
- The **README and this roadmap are updated as each stage lands**, and a guide (`docs/RENDER_PATHS.md`, §8.6) documents CPU rendering against Tiny3D: when to use which, and how.

**Rules for every stage of this phase.**
1. A stage's integration commit carries its `README.md` change (feature line, doc-table row, build command, a console picture at 3× when the ROM shows something new), its row here and in the wave log, its subsystem doc and `EXTENDING.md` recipe, and its part of the guide. It is a line of the stage brief's hand-off and of the reviewer's checklist.
2. The process of §7.7 stays: developer agents in worktrees, a fresh reviewer per stage, one squashed commit per stage, an anchor ROM and an unattended chain per console sitting.
3. **The CPU path stays byte for byte what it is** through the phase unless a stage says otherwise: the hot map equal, the golden RDP captures 24 of 24, and Bench = All of a Tiny3D build within ±1 % of its twin without Tiny3D.

**What the planning research changed against the first plan of this section** (the v1 Features 11–16 and their deltas, kept in git history):
- The old headline target, "≥ 64 pillars at 60 FPS", is **already met by the CPU path** (14.7 ms). The acceptance metrics are new (§8.4).
- Tiny3D names no libdragon commit, uses a libdragon-internal symbol and ships generated RSP assembly: **whether it matches the pin (`39d0d6096`) is the first risk**. An older Tiny3D commit, then a libdragon upgrade stage (U1), are the fallbacks.
- While the engine's frame queue records, libdragon asserts on `rspq_block_begin` and `rspq_overlay_register`. So Tiny3D is initialised outside recording, and a model's display lists are **recorded at load and replayed** in the frame (`rspq_block_run` is allowed). Tiny3D loads a material's texture at its first draw and frees a model's memory at once: the engine preloads at load time and frees through `engine_call_after_rdp()` (D43's rule).
- `libt3d.a` is one relocatable object, not an archive: the anchored-data patterns of `hot_data.ld` (`*libdragon.a:*`, D47) do not match it. The linker script places it explicitly, last, so that a Tiny3D build leaves every engine, game and libdragon symbol at the colour it has without Tiny3D.
- Tiny3D is C23 and the engine `gnu17` with a CI that fails on any warning: its headers are included through one wrapper header in one engine directory.
- That directory is **`src/model/`**, with the API prefix `model_` (`src/t3d/` would clash with `<t3d/t3d.h>` under `-I src`).
- **The RDP, not transform, is the likely 60 FPS limit** of an environment: the CPU path already keeps it busy 8.5 ms at 1,000 small triangles, and one blended full-screen layer costs 1.2–1.6 ms. A scene is budgeted in screens of fill per material class before anything is modelled.
- libdragon's own RSP model path (magma, `model64`) is in the tree at the pin, but the one-day bake-off of the first plan is dropped: it has no Fast64 material path and nothing suggests it is cheaper. It is looked at only if no Tiny3D and libdragon pair passes T0.

### 8.2 T0: the Tiny3D spike (Wave 6, beside S11b; a throwaway worktree, nothing merged)

Half a day of desk study first (Tiny3D's sources at the candidate commit against libdragon at the pin: every libdragon symbol it uses, and `rsp_queue.inc` / `rsp_rdpq.inc` at the pin against the version its RSP code was generated for), then a throwaway build. It answers:

| # | Question | Evidence |
|---|---|---|
| 1 | Does it build at the pin without patches? If not: which Tiny3D commit does, or which libdragon commit is needed? | the library and `gltf_to_t3d` built in the container |
| 2 | Do its headers compile inside an engine file under the CI's warning rule? | one wrapper header, `gnu17`, an empty warning grep |
| 3 | A quad and a `.t3dm` drawn **through the frame queue** | ares, then 10 minutes on the console: music on, 0 audio gaps, 0 late or torn frames, no RSP crash |
| 4 | Geometry blocks recorded at load and replayed in the queue; matrices valid with 2–4 frames in flight | a spinning grid under load with a ring of 4 matrices per object (a ring of 1 must visibly fail, which proves the test) |
| 5 | A mixed frame: sky → Z clear → Tiny3D → CPU meshes, particles, text | a correct picture with `tmem_invalidate()` after the Tiny3D pass; the RDP validator clean |
| 6 | Depth and camera agreement between the paths | a CPU pillar and a Tiny3D pillar coincide; an intersection line sits where the geometry says |
| 7 | Texture preload and deferred free | Reset Soak ×10 returns 0 bytes |
| 8 | Does it fit 4 MB? | ares with 4 MB; a heap table (model, sprites, blocks, matrices, queues) |
| 9 | First costs | 64 pillars as Tiny3D geometry: CPU ms, RDP busy, FPS; unlit, sun, sun + 4 point lights; with and without RDP anti-aliasing |
| 10 | One real asset | Fast64 in Blender → `.glb` → `gltf_to_t3d` → on screen (the orchestrator, through the Blender MCP) |
| 11 | Where libt3d's code, data and RSP code land in the link; the ROM and RAM they cost | `nm` of the linked ROM |

**Go:** 1–5 and 7 clean on the console, 8 fits, and 64 Tiny3D pillars cost at most a quarter of the CPU path's 14.7 ms of CPU at 60 FPS. **Fallbacks, in this order:** an older Tiny3D commit that matches the pin; Tiny3D drawn between two queue segments; the frame queue off in scenes that use Tiny3D; a libdragon upgrade stage (U1: the frame queue's preview API, the linker anchors of `engine_ld.awk`, the libdragon names `hot_text.ld` and `hot_data.ld` pin, every asset format, and a full re-baseline on the console).

**Result (2026-12-04): go. No fallback is needed, and no libdragon upgrade (U1 is dropped).** Tiny3D `main` at `2f509c4` (2026-11-25, v1.0.0) builds, links and runs unpatched against libdragon at the pin, inside the engine's frame queue, on the Analogue 3D (3Dos 1.7.0, Unleashed+). The spike is the game `examples/t0spike` on the local branch `stage/t0` (a throwaway: nothing of it is merged; T1 reads it and writes its own). Measurements: [BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · T0".

![One frame from both render paths on the console: Tiny3D's pillars, plate and model, then the CPU path's pillars, crates, particles and text](images/t0-mixed-paths.png)

| # | Answer (on the console unless it says ares) |
|---|---|
| 1 | **Yes, unpatched.** The library and `gltf_to_t3d` build in the container with 0 warnings. Tiny3D falls back by itself where the pin's rdpq lacks two newer constants (no "frozen" blocks, nothing the engine needs). Every libdragon symbol it uses, the internal ones included, exists at the pin, and its RSP code is assembled against the installed `rsp_queue.inc` at build time, so the kernel's SYNC_FULL hold logic matches |
| 2 | **Yes.** Every public header compiles in a `gnu17` `-Wall -Werror` file with no pragma; the wrapper header is two `#include` lines. The headers use C23 `[[deprecated]]`: touching a deprecated field warns, and a future `-Wpedantic` would complain |
| 3 | **Yes.** 600 s with music: 36,240 frames, 0 late, 0 torn, 0 audio gaps, no RSP crash |
| 4 | **Blocks: yes** (recorded in scene init, replayed with `rspq_block_run` while the frame records). **Matrices: a ring is needed, and its depth is known.** Tiny3D reads a matrix when the RSP runs the command, not when it is recorded. With one slot per object the last of 256 objects is drawn with another frame's matrix in 119 of 119 frames; a ring of 2 is clean when a frame writes its matrices in its own update or draw, a ring of 3 when a game prepares them one frame ahead. The rule: `ENGINE_FB_COUNT` − 1, plus the frames a game writes ahead (libdragon hands out a framebuffer only when the frame two back has been shown) |
| 5 | **Yes**, and `tmem_invalidate()` after the Tiny3D pass is required: without it a CPU-path crate drawn afterwards shows the model's stone texels. Validator: 0 errors (19 warnings in the frame it joined) |
| 6 | **Yes.** The engine's view and projection matrices are copied unchanged. A CPU pillar and a Tiny3D pillar cover the same pixels (1,730 shared, 0 and 2 single), with equal silhouette edges and depth within 40 of 2^18 units (about 1.5 world units at a distance of 450); an intersection predicted at row 141.64 lies between rows 141 and 142. Coplanar surfaces from the two paths will z-fight |
| 7 | **Yes.** Recording a model's block at load loads its textures there; everything is freed through `engine_call_after_rdp()`; ten scene resets return 0 bytes. While a reset runs, the old and the new scene's Tiny3D data exist together (+147 KB in the spike) |
| 8 | **Yes.** With 4 MB taken away at boot the whole sequence ran. Tiny3D's own fixed cost is small (its matrix stack 520 B, a buffered viewport 520 B); a model costs its file plus textures and block (37 KB + 8–12 KB for Tiny3D's example); a matrix slot 64 bytes per frame of the ring; a Tiny3D object 16 bytes of frame queue against about 100 per triangle on the CPU path |
| 9 | **64 pillars: 14.59 ms of CPU on the CPU path, 1.96 ms on Tiny3D (13 %, the go limit was 25 %)**, both at 60 FPS with the RDP busy 8.4 ms. Static matrices 1.17 ms. RDP anti-aliasing raises RDP time to 12.5 ms. 128 pillars need 2.98 ms of CPU and run at 53.5 FPS: the RDP is busy 15.8 ms. The full table is in BENCHMARKS.md |
| 10 | **Yes.** A lantern with two Fast64 materials, authored in Blender 5.2.2 with Fast64 2.6.1 (run in background mode from an isolated add-on folder), exported as `.glb` with custom properties, converted by `gltf_to_t3d` unchanged (88 vertices, 2.1 KB) and drawn on the console. Three traps on the way, all for T3's checker (below) |
| 11 | libt3d adds 10.1 KB of code (cold text), one merged `.data` of 18.8 KB that holds all three RSP programs whether used or not (4.7 KB is the particle program), and about 30 KB of static RAM in all. Its data lands right after the anchored libraries' data and moves what follows. The layout checkers pass on the spike |

**What T0 changes in the stages below.**
- **U1 is dropped.** Risk 1 (the pin) and risk 10 (C23 headers) are retired.
- **T1:** build Tiny3D with its own Makefiles and never install it (it writes generated headers into its own tree); link `libt3d.a` before `-ldragon`; give its include path to `src/model/` only; place its sections last in each output section by the input name `*libt3d.a:`; decide whether to keep the unused particle program (4.7 KB) or build the library without it.
- **T2:** the RDP is the first limit, as planned for: at 64 pillars it is busy half the frame on either path, and twice the pillars drop frames with 3 ms of CPU. In the Tiny3D pass the CPU's time is mostly building matrices (17 µs per object with Tiny3D's rotation builder, 9 µs with a scale-and-translate builder, 4 µs when the matrix is static; 25 µs without blocks): the cost table measures those variants. Sun and four point lights with anti-aliasing dropped 19 of 240 frames at 64 pillars with the RDP at 70 %: that needs T2's RSP clock to explain.
- **T3: rules for `tools/model_check.py`, each met on the way to the lantern.** (1) A texture may wrap or mirror only along a side that is a power of two: libdragon asserts at load otherwise (seen on the console: a 96-texel-wide texture set to repeat). (2) Blender stores only the Fast64 properties that were set, and the importer reads an axis's low, high, mask and shift without defaults: an export sets every tile field, and the checker refuses a material without them. (3) The material's Fast64 texture format must be the sprite's format: left at the default, Fast64's own TMEM check fails the export, and reports it in a popup that crashes Blender in background mode, so a command-line export replaces that report. Also: export the selection only (Fast64's material library adds a plane otherwise); the importer makes texture paths relative to the directory it runs in (run it from the repository root with `--asset-path=<game>/assets`); it writes only the `.t3dm`, the PNG is converted as an ordinary sprite in the format the material names.
- **T4:** the matrix ring's depth is `ENGINE_FB_COUNT` (3), derived from that constant and documented with the rule of answer 4, not the 4 first planned. Use a buffered viewport; write its projection matrix directly and then set the view matrix (`t3d_viewport_set_projection_matrix()` on a fresh viewport divides 0 by 0 and the FPU traps); set the depth normalisation from the camera's near and far planes; set lights after the viewport is attached. At the start of a pass set the whole RDP mode and a combiner, the draw flags last (Tiny3D's `t3d_frame_start()` sets no combiner). "Unlit" is no lights and a white ambient. Never destroy Tiny3D with frames queued. Offer static matrices and a cheap builder beside the general one. Budget the transient peak of a reset.
- **§8.4:** the A/B figure is met in the spike (13 % against the limit of 25 %); T2 measures it in the benchmark.
- **Not answered by T0:** how lighting looks side by side (per-vertex diffuse against per-face Blinn-Phong); the near plane (Tiny3D clips at the eye with clamped depth, the CPU path rejects at w < 1); the RSP's time (T2).

### 8.3 Stages

| Stage | Wave | What a game developer gets | Console acceptance | Layout |
|---|---|---|---|---|
| U1 | — | **dropped 2026-12-04**: T0 showed that Tiny3D works at the pin, so no libdragon upgrade is needed | — | — |
| T1 · Build integration ✔ verified-hw 2026-12-05 | 7 | `external/tiny3d` as a submodule pinned by commit, built by `tools/t3d_build.sh`; the build switch; `src/model/` compiled only with it; the linker placement of libt3d; CI builds the demo with Tiny3D, `examples/minimal` without, and a new `examples/t3d` (one quad, later one model: the guide's compiling example) | a Tiny3D build's Bench = All, Audio, RSP and UI within ±1 % of its twin in one sitting; symbol colours and the hot map equal; the minimal game unchanged; budgets reported | the layout files (orchestrator) |
| T2 · Measurement | 8 | RSP time per frame without `rspq_profile` (a syncpoint before the queue runs, timestamps in an SP interrupt handler; a 4 kHz status sampler as a benchmark-only option); Bench = T3D with geometry built in C: CPU against Tiny3D pillars, lighting levels, immediate against block replay, the paths grouped against interleaved, and the fill classes (1-cycle, fog, anti-aliased, 2-cycle, cut-out, translucent) as full-screen layers; the cost table and the phase's targets | the cost table; the instrument costs ≤ 0.05 ms; Bench = Audio 0 gaps | touches `engine.c`: integrated last in its wave |
| T3 · Asset pipeline ✔ verified-hw 2026-12-05 | 8 | Blender + Fast64 → `<game>/assets/models/<name>.glb` (committed; Blender never runs in the build) → `gltf_to_t3d` → `rom:/models/<name>.t3dm`; textures stay ordinary sprites (CI4 by default; a material's tiles and palette within the 4 KB of TMEM); `tools/model_check.py` with a budget file per game (triangles, vertices, the 16-bit coordinate range, TMEM per material, cycle type and blend against the fill budget, chunk sizes); the unit-scale convention; a Fast64 template `.blend` | a Blender model on screen in `examples/t3d`; CI builds it without Blender | neutral |
| T4 · Model API | 9 | `model_load` / `model_free` (textures preloaded, blocks recorded, the free deferred, a failed load leaving an empty model that is safe to draw), `model_scene_begin(cam, light)`, a scene object that draws a model, the camera, light and fog bridges, the per-frame matrix ring (`ENGINE_FB_COUNT` frames × `MODEL_FRAME_MATRICES`, 128 by default, about 24 KB; the depth rule is T0's, §8.2), models in the mesh viewer | Reset Soak 0 bytes; pictures of lights and fog on both paths side by side; the A/B metric of §8.4 | neutral |
| T5a · Many and large | 10 | a model instance table, LOD chains for models, `model_env_draw` (a BVH frustum query, the visible parts ordered by material), translucent parts drawn back to front through the scene's existing order | the paths grouped against interleaved; **the decision whether any model-side CPU code is pinned** (only if a mixed scene loses more than 3 % and 0.15 ms) | neutral unless it pins |
| T5b · Shadows and collision | 10 | blob shadows from a model's bounds, projected shadows from a proxy `.mesh`, colliders from the bounds of a model's named parts (the pure core host-tested) | pictures; host tests | neutral |
| E0 · Showcase concept | 8, beside T2 and T3 | one page: the place, its landmarks, the tour's path; **the budget sheet from T2's cost table** (triangles, parts, screens of fill per material class, textures, heap, RSP and RDP headroom); a grey-box picture from Blender; what is drawn by which path | **the owner approves it before anything is modelled** | — |
| E1 · Grey-box in the engine | 11 | untextured blocks with the real chunking (a chunk is a Blender object and a BVH leaf: a grid cell of roughly 400–600 world units, 40–150 triangles, split by material), the tour, the three clocks in every view | a hands-on sitting; it passes with ≥ 20 % headroom before the art starts | neutral |
| E2 · Art | 12 | the models and materials (the orchestrator in Blender, through the MCP), baked light, water with scrolling UVs, fog, times of day, the CPU path's layers (sky, particles, sprites, HUD) | pictures | neutral |
| E3 · Polish and the Phase 4 exit | 12 | the tour metric in every view; a boot with 4 MB in ares; Reset Soak; every benchmark kind 0 regressions; the guide's last pass with this scene as its worked example; README pictures; this document | a hands-on sitting | neutral |

Waves: 7 is T1 alone; 8 is T2 ∥ T3, with E0 by the orchestrator and the owner; 9 is T4 against a fixed API contract, with a documentation agent on the guide; 10 is T5a ∥ T5b; 11 and 12 are the showcase.

**Design rules of the module.**
- **Beside, not instead.** The pinned instance tables, `MeshLOD`, `draw_order_table` and the projected shadows keep reading `Mesh`; models get cold equivalents of their own in `src/model/`. `SceneObject` stays 80 bytes: a model object uses the existing `on_draw` and `data`.
- **State in a mixed frame.** The order is sky → Z clear → Tiny3D → the CPU path → grade → HUD. Every `model_*` draw call sets its whole RDP mode and ends with `tmem_invalidate()`. Hence one call for an environment and one for an instance table, never one per prop; a game groups its objects by path.
- **Bridges, with the differences shown in pictures.** The camera's matrices are copied, not rebuilt on Tiny3D's side. The sun becomes a directional light and the four point lights Tiny3D point lights, with one calibrated falloff constant. Tiny3D has no specular highlight and lights per vertex only: an environment uses baked vertex colour with the ambient and sun tint. Fog range and colour come from `FogConfig`. The sky panorama, the colour grade, particles, billboards and text stay on rdpq, unchanged.
- **Lazy start.** The first scene that asks for models initialises Tiny3D; scenes and benchmarks of the CPU path keep their heap order and their numbers.
- **Boundary.** Only `src/model/` includes Tiny3D's headers and `tools/check_boundary.sh` enforces it; no other engine directory depends on `model/` outside `#if ENGINE_T3D`.

### 8.4 Acceptance metrics of the phase

- **A/B in one ROM:** 64 pillars on the Tiny3D path with at most 25 % of the CPU path's CPU time (T2 fixes the final figure).
- **Ceiling:** the largest pillar count per path with 0 frames shown late over 30 s, and which of the three clocks limits it.
- **Three clocks:** CPU work, RSP span and RDP busy each at p99 ≤ 80 % of the frame (13.3 ms), with 0 late frames, 0 torn frames and 0 audio gaps.
- **The environment's tour:** every view at 60.0 FPS under the three-clock rule; drawn triangles at or above the target T2 sets (the expectation is 2,000–3,000, four to six times the first Showcase); the heap inside its declared budget; a boot with 4 MB in ares; input lag reported for Latency = Low and Lowest.
- **Optionality:** `examples/minimal` builds without Tiny3D; a Tiny3D demo build's Bench = All within ±1 % of its twin; hot map and symbol colours equal.

The first Showcase stays in the ROM as a scene; which scene the game boots into is decided at E3.

### 8.5 Risks, and the stage that retires each

| # | Risk | Retired by |
|---|---|---|
| 1 | Tiny3D and the libdragon pin do not match (the build, or what its RSP code assumes) | T0 ✔ retired 2026-12-04 |
| 2 | Lifetimes with frames in flight: matrices, a model's free, the lazy texture load | T0 ✔ proved it 2026-12-04 (a ring of 1 fails, the depth rule of §8.2; deferred free and preload leak 0 bytes); T4 enforces it |
| 3 | The RDP's fill rate caps the environment (anti-aliasing, 2-cycle fog, overdraw) | T2's table, E1's grey-box |
| 4 | No RSP time measurement, so budgets are guesses | T2 |
| 5 | Linking libt3d moves unpinned code and data | T1 ✔ 2026-12-05: Tiny3D and the module are linked last in every section; the hot map, pinned code, pinned data and anchors are unchanged, only cold libm members land in another order (`tools/layout_twin.py` in CI, debug and release); the linked twin is within ±0.2 % on the console |
| 6 | The asset chain: Fast64, the Blender version's glTF export, the importer's texture paths | T0 ✔ one asset 2026-12-04 (Blender 5.2.2, Fast64 2.6.1; three traps for the checker, §8.2); T3 ✔ 2026-12-05: the chain runs in the build without Blender, and every trap met is a rule of `tools/model_check.py` or a fix in the export script; what the importer itself does wrong is in [TINY3D_FINDINGS.md](TINY3D_FINDINGS.md) |
| 7 | Audio gaps from long RSP commands | T0, T2 |
| 8 | Depth, fog and light differ where the paths meet | T0, T4 |
| 9 | Memory: 852 of 1,024 KB of static RAM in the demo, and the 4 MB rule | T1 ✔ measured 2026-12-05: 868 → 900 KB of static RAM with the module linked, 26.1 KB of heap per scene that draws with it and 992 B for the run; T4, E1 |
| 10 | C23 headers under the no-warnings rule | T0 ✔ retired 2026-12-04 (no pragma needed) |
| 11 | The CPU path's pinned loops lose I-cache lines to model code in a mixed scene | T5a |
| 12 | Input lag when frames queue behind the RSP | E1 |
| 13 | Scope: a walkable level, a character | E0 |
| 14 | An active upstream dependency drifts | T1 ✔ 2026-12-05: the submodule is pinned at `2f509c4`, rebuilt when the installed libdragon changes; upgrades only between waves |

### 8.6 Documentation of the phase

**`docs/RENDER_PATHS.md`: "CPU rendering or Tiny3D: which and how"**, written stage by stage:

| Section | Written by |
|---|---|
| 1. The two paths in one table: what runs where, costs, limits | T1 |
| 2. A decision guide by kind of object (a small game; props that need flat shading, specular or projected shadows; many instances; large static scenery; translucent; sprites and particles) | T5 |
| 3. Budgeting a frame on three clocks, with the measured cost table and a worked example | T2 |
| 4. Switching Tiny3D on: the build switch and the compiling example (`examples/t3d`, quoted and checked by `tools/doc_snippets.py`) | T1 |
| 5. Mixing the paths in one scene: frame order, grouping, texture memory and RDP mode, lifetimes, what not to do while the frame records | T4 |
| 6. Matching the look: lights, fog, baked colour, anti-aliasing | T4 |
| 7. Which asset pipeline for which path (JSON → `.mesh`, or Fast64 → `.glb` → `.t3dm`) | T3 |
| 8. Limits, costs, troubleshooting, moving an object from one path to the other | T5; the last pass at E3 |

The README links the guide from T1 on and gains a "Two render paths" section. [TINY3D_INTEGRATION.md](TINY3D_INTEGRATION.md) (2026-12-04) is the phase's status page: the stages and their state, what the console proved, the rules of a mixed frame, the limits; each stage's integration commit updates it with its roadmap row. Other new documents: `MODELS.md` (the model API, T4), `ASSET_PIPELINE.md` and `BLENDER_SETUP.md` (Fast64, T3), `SHOWCASE2.md` (E2). The `T3D_INTEGRATION.md` of the first plan is folded into `RENDER_PATHS.md` and `MODELS.md`; `LOD_WORKFLOW.md` into the existing `LOD.md`; `FAST64_MATERIALS.md` into `BLENDER_SETUP.md` (how to set a material up) and `ASSET_PIPELINE.md` (what the importer and the validator accept).

Triangle budgets per object carry over from v1 until T2 replaces them with measured ones: environment prop 20–50, architectural 30–80, humanoid character 150–300, boss or hero 300–500, vehicle or large prop 100–200.

## 9. Phase 5 — Milestone 2: animation & character system

v1 Features 17–21 as written, each with a test plan (ares + hardware checklist) and one metric:

| Feature | Metric |
|---|---|
| F17 Skeletal animation (rigged character, idle + walk, `AnimController`) | CPU skeleton update ≤ 1 ms per character; bones vs RSP time recorded |
| F18 Animation blending & state queries (crossfade, speed, skeleton buffers that outlive the frame queue: up to four frames can be in flight) | blend cost per character recorded; no RSP DMA tearing on hardware |
| F19 Character controller (stick movement, facing lerp, physics grounding) | input → animation state latency ≤ 1 frame |
| F20 Animation state machine (named states, transition rules, keyframe events) | host tests for transitions and events |
| F21 Entity/actor pattern (Transform / Renderable / Collidable / Animated / Controller / Combat / GameData capability pointers; 1 player + 1 enemy attack/dodge loop) | per-entity update cost recorded; 60 FPS with 2 animated characters + particles + shadows |
| Grid-based movement (FFT track: tile grid, snapping, A*, tile-to-tile lerp) | A* on a 32×32 grid ≤ 1 ms (host test) |

*Note (S14a, 2026-12-04; not a redesign).* F17–F21 were written in v1, before Tiny3D's facts were gathered for §8. Read against them: Tiny3D provides skinned meshes, animation blending and animation streaming from ROM, so F17 and F18 become mostly an engine API over Tiny3D's skeletons and the `src/model/` module of §8 rather than code of their own (this rests on Tiny3D's documentation as read for §8; T0 confirms what it can at the commit it pins). F18's "skeleton buffers that outlive the frame queue" is the same lifetime problem as Phase 4's per-frame matrix ring (§8.3 T4: four frames of matrices, because up to four recorded frames can be in flight), and follows its rule. The FFT grid track and the character controller (F19) do not depend on the render path and are unaffected. Phase 5 is planned in detail when Phase 4 ends.

## 10. Phase 6 — Milestone 3: game framework

v1 text applies: game state machine (Title → World Map → Battle Setup → Battle → Victory/Defeat → Save), souls-like combat test scene (1v1 arena, light/heavy attacks, dodge with i-frames and stamina, hit reactions, health/stamina HUD), turn-based battle system (initiative queue, Move/Attack/Ability/Item/Wait, tile targeting, damage model), save/load (SRAM or Controller Pak; set `N64_ROM_SAVETYPE` so `sc64deployer upload` configures the save), AI foundation (decision trees, A*, threat assessment). Metrics: save/load round-trip on ares and the SummerCart64; the combat loop at 60 FPS with two animated characters, particles and shadows; battle turn resolution ≤ 2 ms.

---

## 11. Testing & verification strategy

### 11.1 Definitions

- **built** — compiles in both variants; CI green.
- **verified-host** — host unit tests pass (pure-C modules).
- **verified-ares** — runs in ares (Homebrew Mode) with `rdpq_debug_start()` on and zero validator errors or warnings during ≥ 2 minutes of interaction covering the feature.
- **verified-hw** — the same ROM on the Analogue 3D via SummerCart64 passes the checklist below. Hardware is the source of truth; ares never substitutes for it on anything touching the RDP, VI, audio, timing or memory.

### 11.2 Hardware verification checklist

1. Boots from `sc64deployer upload` + reset; no inspector screen for ≥ 5 minutes idle and ≥ 2 minutes of interaction.
2. `sc64deployer debug` log: no `assert`, no validator messages (debug build), the expected startup lines present.
3. FPS overlay at target (60, or 30 in 30-FPS mode) in the demo's five canonical views.
4. Reset Scene ×10 → Memory page heap delta 0 B.
5. Every menu item the feature touches: Apply and Cancel both behave.
6. Visual parity vs ares pictures of the same view (allowing VI filter differences; ares pictures come from `tools/ares_run.ps1`, the console is judged by eye).
7. Benchmark run captured to `docs/benchmarks/<date>-p<phase>-s<stage>-<kind>-debug-a3d.csv` (the debug ROM: release builds print no rows).
8. Feature-specific checks (audio underruns, save round-trip, 30-FPS timing, …).
9. SC64 firmware, Analogue 3D firmware (3Dos) version and its overclock setting recorded in the BENCHMARKS section (D41: the reference is 3Dos 1.7.0 with Unleashed+; a result is compared only with a run of the same sitting).

### 11.3 `docs/BENCHMARKS.md` format

Header: how to run (menu item / boot define), how to capture (PowerShell `Tee-Object`, ares terminal), definitions (avg, p99, 1 % low = 1000 / mean of the slowest 1 % of a 256-frame window).

As practised since Phase 2: a reference part (how to run and capture, the row formats, the kinds), the baseline table, then one dated section per stage with its comparison against the previous stage's CSV, the stage's proof and the capture file names. The numbers themselves live in the committed CSVs (`BENCH`, `BENCH_PRESENT`, `BENCH_PROF`, `BENCH_INPUT`, `BENCH_RSPSTATE`, `BENCH_LAYOUT` rows).

### 11.4 Catching regressions

- CI builds both variants (any compiler warning fails), runs the host tests, checks the ROM/RAM budgets and the I- and D-cache layout of the render path. It does not check the committed CSVs.
- Hardware cannot run in CI, so `tools/bench_compare.py <previous>.csv <new>.csv` must pass before a stage's status becomes `verified-hw`; its result goes into the commit message and the stage's BENCHMARKS section.
- A step regresses when its CPU average grows by more than 5 % **and** more than 0.15 ms, or when it held 60 FPS and no longer does. A regression blocks the stage until it is explained: near the gate, with a same-ROM A/B or a `LAYOUT_PAD=448` build (§7.7 has the decision rule for stages integrated in a wave).

### 11.5 What Phase 4 adds to a stage's gate

A Phase 4 stage passes everything above and the rules of §8.1. Its integration commit carries its README change, its rows in §8.3 and the wave log, its subsystem doc, its `EXTENDING.md` recipe and its part of `RENDER_PATHS.md` (rule 1; on the reviewer's checklist). The CPU path stays byte for byte what it was unless the stage says otherwise (rule 3): the hot map equal, the golden RDP captures 24 of 24, and Bench = All of a Tiny3D build within ±1 % of its twin built without Tiny3D, in one sitting; `examples/minimal` still builds without Tiny3D (§8.4, optionality). Where a stage draws with Tiny3D, its console runs are judged on the three clocks of §8.4: CPU work, RSP span and RDP busy each at p99 ≤ 80 % of the frame (13.3 ms at 60 FPS), with 0 late frames, 0 torn frames and 0 audio gaps. The RSP span has no instrument before T2 (§8.3), so until T2 lands a stage reports CPU and RDP and says that the third clock is unmeasured. The stage table adds its own console checks on top, such as Reset Soak at 0 bytes where models are loaded and freed (T0, T4) and a boot with 4 MB in ares for the environment (§8.4, E3).

---

## 12. Documentation plan

| Phase | Create | Update |
|---|---|---|
| 0 | `ROADMAP_v2.md`, `.gitattributes` | `SETUP.md` (cross-platform), `WORKFLOW.md`, `CLAUDE.md`, `README.md`, `.vscode/tasks.json`, `.gitignore`, `ROADMAP.md` (superseded banner) ✔ |
| 1 | `DEBUGGING.md` (log channels, inspector/backtrace, assertf, RDP validator, one-frame capture + rdpvalidate, TMEM dump), `PROFILING.md` (slots, stats glossary, memory page, frame-time definitions, instrumented-libdragon procedure), `BENCHMARKS.md`, `HARDWARE.md` (Analogue 3D specifics: FPGA, measured RDRAM, SC64 upload/debug/save types, USB driver; consolidated RDP rules; ares-vs-hardware differences) | WORKFLOW.md (variants, CI, benchmark capture), README.md, CLAUDE.md |
| 2 | `AUDIO.md` (mixer init 22050 Hz / 4 DMA buffers, channel policy, `snd_*` API, sound bank, placeholder generator), `PARTICLES.md` (pool, emitters, defs, renderer, blend modes, CPU fog, animation hooks), `ENGINE.md` (engine core, config header, frame loop, settings module) | `MENU_SYSTEM.md` (MAX_OPTIONS 16, `menu_item_set_disabled`, single-tab header, `menu_add_item` signature, settings module), `SCENE_SYSTEM.md` (physics/collider ownership, transitions), `INPUT.md` (menu context, chords), `PHYSICS.md` (hardware verification), `RENDERING.md` (source table, culling), `ARCHITECTURE.md` (Billboard section, dependency graph, memory budget from memstats) |
| 3 | done: `LIBDRAGON_FINDINGS.md` (2026-12-04: what was found in libdragon itself, each finding ready to be reported, and the checklist after an upgrade), `BLENDER_MCP.md` (written before S0; the runtime workflow in S4), `VIEWER.md` (S4), `SKY.md` (S9), `LOD.md`, `LIGHT_ANIM.md` (S10), `SHOWCASE.md` (S15, a walkthrough since WD4), `DISPLAY.md` (S11a), `SPRITE_ANIM.md` (S7a), `INDEX.md`, `LIGHTING.md`, `CONFIG.md` (Wave 4, WD1–WD3), `GETTING_STARTED.md` (Wave 5 WC6) | done: `ENGINE.md` (frame queue, `EngineConfig`, frame-rate caps), `AUDIO.md` (asynchronous mix, the game's sound bank), `DEBUGGING.md` (golden RDP captures, remote restart), `MESH_SYSTEM.md` (group vertex ranges, vertex cache, draw header, mesh format and loader, shading flag, the texture resolver), `HARDWARE.md` (hot text order, colour map, SYNC_FULL hold, D37, the warm block), `WORKFLOW.md` (parallel work in worktrees), `RENDERING.md` (Gouraud, transparency, decals, 2-cycle, the engine's draw loops), `TEXTURES.md` (CI4, residency, slots on demand), `SCENE_SYSTEM.md` (viewer scene, the engine state a scene starts from, how objects are drawn), `MENU_SYSTEM.md` (the settings module, menu driver and Debug tab as registration), `EXTENDING.md` (a new game, a Blender mesh, many objects, translucency, decals, a game's own options, fonts, presets, the floor), `ARCHITECTURE.md` (skybox), the 2026-12-02 audit of every doc against the code, and its successors after Wave 4 (WD1–WD4) and Wave 5 (WD5, WD6); `BILLBOARDS.md`, `PARTICLES.md` and `SPRITE_ANIM.md` (the renderer, S7b, 2026-12-04); the stale statements about Phase 4 in `MESH_SYSTEM.md`, `BLENDER_MCP.md`, `PROFILING.md`, `ARCHITECTURE.md`, `AUDIO.md` and `WORKFLOW.md` (S14a). To come: `RENDERING.md` and `TEXTURES.md` (material effects, and mipmaps on a textured ground mesh rather than the untextured floor, S11b), `README.md` images and `BENCHMARKS.md` (the exit, S14), recipes for what `INDEX.md` still lists as "no recipe yet" (F32) |
| 4 (as §8.6 plans it) | `RENDER_PATHS.md` ("CPU rendering or Tiny3D: which and how", written stage by stage from T1 to T5, its last pass at E3), `MODELS.md` (the model API, T4), `ASSET_PIPELINE.md` and `BLENDER_SETUP.md` (Fast64, T3), `SHOWCASE2.md` (E2). Folded, not created: the first plan's `T3D_INTEGRATION.md` into `RENDER_PATHS.md` and `MODELS.md`, `LOD_WORKFLOW.md` into the existing `LOD.md`; its `FAST64_MATERIALS.md` has no document of its own in §8.6, where Fast64 is the subject of `BLENDER_SETUP.md` and `ASSET_PIPELINE.md` | `README.md` (a "Two render paths" section and the guide's link from T1 on; every stage's feature line, §8.1 rule 1), each stage's subsystem doc and `EXTENDING.md` recipe (rule 1), `LOD.md` (LOD chains for models, T5a), `BENCHMARKS.md` (every stage), `SETUP.md` and `WORKFLOW.md` (the Tiny3D submodule and its build, T1) |
| 5–6 | `ANIMATION.md`, `ENTITY_SYSTEM.md`, `GAME_FRAMEWORK.md` | — |

---

## 13. Reference

### Hardware budget (corrected; figures of 2026-12-04, the tree after Phase 3 S7b and D47)

| Resource | Total | Used / measured | Notes |
|---|---|---|---|
| RDRAM | 4 MB (8 MB with Expansion Pak; the Analogue 3D reports 8 MB) | framebuffers 3 × 153,600 B + Z 153,600 B = 614,400 B; static RAM (text + data + bss + layout pads) 852 KB of a 1,024 KB budget in the release build, 588 KB for the minimal example game (both since S7b and D47's anchors); heap in use 913,920 B after boot with the Showcase loaded (ares, Wave 5 WC6), 1,053 KB during the Showcase's tour on the console (its `SHOW` rows, S12c-2 and S8, 2026-12-03; S14 measures it again) | design for 4 MB regardless |
| TMEM | 4 KB | 2 KB per 32×32 RGBA16, 512 B and a 128-B palette per 32×32 CI4; the TMEM owner (S6) keeps 2 RGBA16 or 4 CI4 textures resident, so a table grouped by texture uploads each distinct texture once per frame; a sprite sheet that fits whole (2 KB of CI4 with its palette) uploads once per frame however many sprites show it (S7b) | the demo's cube faces, marker and tree ship as CI4 |
| CPU per frame | 16.67 ms @ 60 / 33.3 ms @ 30 | 64 pillars (~1,000 drawn triangles) 14.68 ms at 60 FPS, 32 pillars 7.87 ms; ~9.0 µs per drawn flat triangle, 13.5–19 µs smooth; the Showcase 8.0–11.1 ms (S7b, 3Dos 1.7.0 Unleashed+) | the engine is CPU-bound |
| RSP per frame | 16.67 ms | the audio mixer and every RDP command pass through the RSP; transform and lighting move there with Tiny3D (Phase 4, §8) | not measured: libdragon's RSP profiler is blocked at this pin (PROFILING.md); the engine measures the CPU's waits on the RSP (0 since S2); §8.3 T2 plans RSP time per frame |
| RDP per frame | 16.67 ms | from the hardware counters in the reference mode (S7b): 0.42 ms empty scene, 2.41 ms 16 pillars, 8.53 ms 64 pillars; a full-screen blended layer (the colour grade, a fill-rate layer) ≈ 1.6 ms. September's figures (P1.7, before the console's current timing mode): 0.7, 3.2 and 10.7 ms (D41) | |
| ROM | 64 MB (SC64) | release 640 KB, debug 896 KB (S7b); the minimal example game 384 KB (release); CI fails a release ROM over 4,096 KB | |

### External tools

| Tool | Purpose | When |
|---|---|---|
| Docker Desktop + [libdragon CLI](https://github.com/anacierdem/libdragon-docker) | build container (`ghcr.io/dragonminded/libdragon`) | now |
| [ares](https://ares-emu.net/) (Homebrew Mode) | emulator with ISViewer output, tracer, memory viewer | now |
| [sc64deployer](https://github.com/Polprzewodnikowy/SummerCart64) + FTDI VCP driver | upload, USB debug log, save types | now |
| [Tiny3D](https://github.com/HailToDodongo/tiny3d) | RSP rendering, glTF, skeletal animation: the second, optional render path of Phase 4 | Phase 4: the spike T0 in Wave 6, the build integration T1 in Wave 7 (§8.2, §8.3) |
| [Blender](https://www.blender.org/) 5.x + [Blender Lab MCP server](https://www.blender.org/lab/mcp-server/) | authoring meshes, textures, sprite sheets and the panorama, driven from Claude Code ([BLENDER_MCP.md](BLENDER_MCP.md)) | since Phase 3; Phase 4 adds the Fast64 → glTF pipeline beside the JSON one |
| [Fast64](https://github.com/Fast-64/fast64) | N64-oriented materials and glTF export from Blender | Phase 4 (one asset in T0, the pipeline in T3) |
| libdragon `model64`/`mkmodel` | libdragon's own RSP model path (magma), in the tree at the pin | only if no Tiny3D and libdragon pair passes T0 (§8.1: the bake-off planned for P4.0 is dropped) |
| [MilkyTracker](https://milkytracker.org/), [Audacity](https://www.audacityteam.org/) | XM music, WAV editing | audio content |

### Documentation index

Existing (2026-12-04; what each is for, in one line: [INDEX.md](INDEX.md#every-document)): ARCHITECTURE, AUDIO, BENCHMARKS, BILLBOARDS, BLENDER_MCP, CAMERA, COLLISION, CONFIG, DEBUGGING, DIALOG, DISPLAY, ENGINE, EXTENDING, GETTING_STARTED, HARDWARE, INDEX, INPUT, LIGHTING, LIGHT_ANIM, LOD, MENU_SYSTEM, MESH_SYSTEM, PARTICLES, PHYSICS, PROFILING, RENDERING, ROADMAP (v1), ROADMAP_v2, SCENE_SYSTEM, SETUP, SHOWCASE, SKY, SPRITE_ANIM, TEXTURES, UI, VIEWER, WORKFLOW. Planned (phase): RENDER_PATHS, MODELS, ASSET_PIPELINE, BLENDER_SETUP, SHOWCASE2 (4, §8.6); ANIMATION, ENTITY_SYSTEM, GAME_FRAMEWORK (5–6).

---

## Appendix A — Feature template

```
### <ID> <Name> — status: planned | built | verified-host | verified-ares | verified-hw
**Problem** — what is wrong or missing today, with file:line where applicable.
**Solution** — the design, detailed enough to implement without re-deciding.
**Files** — new/modified paths.
**Dependencies** — feature IDs that must land first; libdragon APIs used.
**Test plan**
  - ares: what to run, what to look for, expected log lines.
  - hardware: applicable items from §11.2 plus feature-specific checks.
  - host: unit tests to add under tests/host (pure-C modules only).
**Benchmark metric & acceptance** — the BENCHMARKS.md row(s) this feature produces, the metric, the threshold.
**Docs** — docs to create or update.
**Definition of Done** — builds in both variants; CI green; benchmark row committed; docs updated; status reached.
```

## Appendix B — Benchmark CSV schema

> Planning sketch. The rows the engine actually prints are documented in [PROFILING.md](PROFILING.md) (PROF, STATS, MEM, FRAME, RDP, RSP, SOAK, SWEEP, RDPLOG) and [BENCHMARKS.md](BENCHMARKS.md) (BENCH, BENCH_PROF, BENCH_LAYOUT).

```
PROF,<frame_index>,<slot_0_us>,...,<slot_N_us>           one row per profiler dump
STATS,<objects_drawn>,<tris_submitted>,<tex_uploads>,... one row per stats dump (header row emitted first)
MEM,<heap_used>,<heap_free>,<largest_free>,<stack_watermark>
BENCH,<kind>,<step>,<param>,<frames>,<avg_ms>,<p99_ms>,<low1_fps>,<tris>,<uploads>,<heap_used>,<rdp_busy_pct|-1>
BENCH,END
```

All rows go through `debugf()`, so the same capture works over `sc64deployer debug` (hardware) and the ares terminal (emulator).

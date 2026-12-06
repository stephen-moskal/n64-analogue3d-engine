# Debugging

How to see what the engine is doing, catch hardware-only mistakes, and read crashes, on the Analogue 3D (via SummerCart64) and in ares. Performance tools are in [PROFILING.md](PROFILING.md); hardware facts in [HARDWARE.md](HARDWARE.md).

## Build variants

| | Debug (`libdragon make`) | Release (`libdragon make BUILD=release`) |
|---|---|---|
| ROM | `engine-debug.z64` | `engine.z64` |
| `debugf` / `assertf` / USB + ISViewer log | on | compiled out (`NDEBUG`) |
| RDP validator, RDP capture, crash test | available (Debug tab) | compiled out, items greyed |
| CPU profiler scopes | on (Debug tab toggle) | compiled out, item greyed |
| Stats, memory, frame time, RDP counters, overlay | on | on |
| Reset Soak, Menu Sweep | run, results in the log | run, on-screen status only |
| Optimisation | `-O2` | `-O2` |

Use the debug ROM day to day; its extra cost is about 0.1 ms per frame. Switches live in `src/debug/engine_debug.h` (`ENGINE_DEBUG`, `ENGINE_PROFILE`, `ENGINE_STATS`, `ENGINE_ASSERT`, `ENGINE_LOG`).

Two more debug variants build into their own directory and ROM: `make BENCH=1` boots straight into a benchmark ([BENCHMARKS.md](BENCHMARKS.md)), `make TOUR=1` runs the screenshot tour (below).

## The Debug tab

Start → L/R to the **Debug** tab (the Start menu exists in every scene that offers it: the Showcase, the mesh viewer and the Legacy scene). Values apply when the menu closes with A; B reverts. One-shot items (`Dump!`, `Reset!`, `Capture!`, `Assert!`, `Run!`, `Talk!`) fire once and reset to `---`.

The tab is the engine's (`src/debug/debug_menu.h`), and a game fills part of it: the engine's tooling items, then the **Scene** item with the scenes the game registers and the game's own items right after it, then the engine's tools. In the demo:

| Row | Item | Owner | Options | What it does |
|---|---|---|---|---|
| 1 | Overlay | engine | Off / Stats / Profiler / Memory / Frame / RSP / Input | on-screen page (see PROFILING.md; Input: INPUT.md, "Debugging"); hidden while the menu is open. Text is cached per row (docs/UI.md); ~120 KB while a page is shown |
| 2 | Profiler | engine | On / Off | CPU scope timing (debug) |
| 3 | RDP Check | engine | Off / On | runtime RDP validator (debug) |
| 4 | Dump CSV | engine | --- / Dump! | writes STATS, PROF, RDP, RSP, FT, FTP, MEM rows to the log, 120 frames (~2 s) after the menu closes so the averages no longer include the menu |
| 5 | Reset Peaks | engine | --- / Reset! | clears profiler peaks, frame-time window, heap baseline |
| 6 | Scene | engine item, the game's scenes | Showcase / Benchmark / Viewer / Legacy / Valley (the Valley in builds with Tiny3D, the default) | switches scene with a fade (Valley: the shrine valley, the scene the game boots into, [SHOWCASE2.md](SHOWCASE2.md); Showcase: the courtyard, where a `T3D=0` build boots, [SHOWCASE.md](SHOWCASE.md); Viewer: the mesh viewer, below; Legacy: the original demo with every option). The demo registers the names and the choice the item starts on, its home scene (`debug_menu_set_scenes()`, `GAME_SCENE_HOME`, `src/scenes/game_menu.c`) and `main.c` turns a request into a switch (`debug_consume_scene_request()`) |
| 7 | Bench | game | the benchmark kinds of `BENCH_KINDS_MENU` (`benchmark_scene.h`): All, Objects, Particles, ... (the boot-only kinds, `BENCH_KINDS_BOOT`: Layout, RSP, Display, run from a `make BENCH=1 BENCH_KIND=<NAME>` ROM) | which benchmark Scene = Benchmark runs (BENCHMARKS.md); `main.c` reads it with the scene request |
| 8 | Dialog | game | --- / Talk! | starts the conversation in the text box once the menu has closed (`[debug] Dialog requested`); greyed out except in the Legacy scene, which enables it and asks `debug_menu_game_item_fired()` ([DIALOG.md](DIALOG.md)) |
| 9 | RDP Log | engine | --- / Capture! | logs two frames of RDP commands (debug) |
| 10 | Crash Test | engine | --- / Assert! | triggers `assertf()` (debug) |
| 11 | Reset Soak | engine | --- / Run! | one warm-up and 10 measured scene resets, logs the heap delta (see below) |
| 12 | Menu Sweep | engine | --- / Run! | steps every menu option, restores the originals (see below) |

A game's items form one block right after the Scene item, in registration order (until Wave 5 the demo's Dialog was the last row); a game without scenes to register has no Scene item, and its items go at the end. The tab holds 12 rows (`MENU_MAX_ITEMS`), so with the engine's nine and the Scene item a game has two rows of its own (the demo uses both), three without the Scene item. How a game registers them: [MENU_SYSTEM.md](MENU_SYSTEM.md#the-debug-tab).

Shortcuts with the menu closed: **D-Up** cycles overlay pages, **D-Down** dumps CSV (with the same ~2 s delay). They are the engine's debug context (`action_ctx_debug`, [INPUT.md](INPUT.md)), which the Debug tab pushes for player 1 below every game context. A game binding on D-Up or D-Down (the Controls tab) therefore takes the button first, and so do a menu or a dialog, whose UI context is modal. They work in every scene, the benchmark's included.

The tab is built by `debug_menu_init()` and the registration calls (`src/debug/debug_menu_items.c`, host-tested in `tests/host/test_debug_menu.c`) and applied by `debug_menu_update()` (`src/debug/debug_menu.c`); the engine's items are named by the `DebugMenuItem` enum, read and set with `debug_menu_item_value()` / `debug_menu_set_item()` whatever their row. How to add an item, the engine's or a game's: [EXTENDING.md](EXTENDING.md#add-a-debug-tab-item).

## Reset Soak and Menu Sweep

Automated robustness checks in `src/debug/testbed.c`, started from the Debug tab. While one runs, an orange status line (`RESET SOAK n/10`, `SWEEP <tab>: <item> <option>`) is drawn at the top of the screen.

- **Reset Soak** requests a soft reset of the current scene ([SCENE_SYSTEM.md](SCENE_SYSTEM.md)) 11 times, 30 frames apart: one warm-up reset, then 10 measured ones. It logs `SOAK,start,resets=10` and at the end `SOAK,resets=10,heap_before=…,heap_after=…,delta=…,per_reset=…`, then resets the Memory page's heap baseline. A leak-free scene reports `delta=0`. It runs in every scene with the Start menu: the Showcase, the Legacy scene and the mesh viewer (Phase 3 S12c: 0 B in all three in ares, the viewer with the textured crate shown). Freed textures go back to the heap a frame or two after a reset (D43, below); the 30 frames between resets cover that.

**`SCENE` rows** (debug builds, Phase 3 S12c): one per scene switch and soft reset, from the scene manager, with what that frame spent and the texture-free check ([TEXTURES.md](TEXTURES.md#freeing-while-frames-are-in-flight-d43-phase-3-s12c)):

```
SCENE,switch,Viewer,cleanup_us=1212,release_us=712,init_us=19261,tex_freed=188,tex_queued=0,tex_done=188,tex_early=0
SCENE,reset,Showcase,cleanup_us=5526,release_us=0,init_us=120223,tex_freed=93,tex_queued=8,tex_done=86,tex_early=0
```

`cleanup_us` is the old scene's `scene_cleanup()`, `release_us` the frame-queue release with its wait for the RDP (0 on a reset and on a switch of a scene to itself), `init_us` the new scene's `scene_init()`; the name is the scene entered. The `tex_` counts run from boot: sprites freed from texture slots, how many of those while frames that could still read them were queued (the D43 case), how many have gone back to the heap, and how many went back before those frames had run. **`tex_early` must be 0**; a freed sprite is also painted magenta just before it goes back, so a frame that still read it would show a magenta texture.
- **Menu Sweep** runs with the menu closed (it pauses while the menu is open). It steps every item of every tab through all its options, holding each for 15 frames so the scene applies it, restores each item's original value, and logs one `SWEEP,<tab>,<item>,<options>` line per item and `SWEEP,END,items=…,options=…`. It leaves alone what the menu marks as not sweepable (`menu_item_sweepable()`): the Debug tab (its tools would run), the Controls rows (they would rebind the player's buttons), every action option (Reset Scene) and any option a game marks `SETTING_NO_SWEEP`. Until Wave 5 it recognised them by their labels, so a renamed Debug tab would have been swept, Crash Test included (F13). In the demo it logs 34 items and 153 options. Run it with RDP Check on to validate every menu combination.

## Mesh viewer

Debug tab → **Scene → Viewer** opens the mesh viewer (`src/scenes/viewer_scene.c`, [VIEWER.md](VIEWER.md)): one mesh at a time, the built-in shapes and then every `.mesh` file in `rom:/meshes/` (D-Left/D-Right), with its counts, load time, heap, geometry block colours and measured draw time in the HUD; Start opens the Start menu (the Debug tab included: RDP Check, Reset Soak, Scene), and Debug → Scene leaves it. Use it to check an exported mesh before it goes into a scene: a file that does not load shows `LOAD FAILED: <status>` and draws nothing, a block past the clean colour window shows `>MAX+<bytes>`. The debug log gets `VIEWER_LIST,<files>,<dropped>,<dir>` once per entry and `VIEWER,<index>,<name>,<status>,<verts>,<tris>,<groups>,<load_us>,<heap>,…` per selection (columns in the `VIEWER_HDR` row), `VIEWER_TEX,<name>,<result>,…` per texture request (a sprite missing or of another size leaves its material flat), and `VIEWER_DRAW,<index>,<name>,<frames>,<draw_us>` when a mesh shown for at least a second is left. Reset Soak checks it for leaks with the mesh shown; the Memory overlay page (D-Up) shows whether stepping through the list or leaving and re-entering leaks. Bench = Assets measures the same files in the benchmark ([VIEWER.md](VIEWER.md#bench--assets)).

## Screenshot tour

`libdragon make TOUR=1` builds `engine-debug-tour.z64`: the game walks itself through a fixed list of states on a timer, no controller needed (`src/scenes/demo_tour.c`). This ROM boots into the Legacy scene, whose options most stops show, and ends where the game boots: in the valley in a build with Tiny3D (the default), in the Showcase in a `T3D=0` build (`engine-debug-tour-plain.z64`, which has no valley stops). A stop that starts a test (Reset Soak, Menu Sweep) lasts at least its seconds and until the test is through. Each state logs `TOUR,<step>,<name>,<seconds since boot>` as it begins:

| Step | Seconds | On screen |
|---|---|---|
| hero | 0–6 | Clear Day, projected shadows, the default front view |
| menu_settings | 6–11 | the Start menu, Settings tab, cursor on Latency |
| menu_classic | 11–16 | the Lighting tab in the Classic style |
| sunset | 16–21 | the Sunset preset |
| night | 21–26 | the Night preset with point lights (torches) |
| profiler / frame / input | 26–41 | the three overlay pages, 5 s each (HUD off for the Profiler page) |
| dialog | 41–48 | the demo conversation's first page |
| dialog_soak | 48–60 | Dialog Soak: the dialog closed and opened again 60 times, the text box reset before each open so that each is like a scene's first (the frame in which D48 stopped the RDP; [ENGINE.md](ENGINE.md#after-a-sync_full-inside-a-frame-d48)). Ends with `DIALOG_SOAK,END,opens=60`; a build without the wait (`make TOUR=1 RDP_SETTLE=0`, the control) stops here with the crash screen |
| benchmark | 60–89 | Bench = Objects (8 to 64 pillars); the stop ends, and its picture is taken, in the 64-pillar step |
| showcase | 89–97 | Scene = Showcase from the Debug tab: the benchmark is cut short, the courtyard fades in |
| showcase_menu | 97–102 | the Start menu in the Showcase, on the Debug tab |
| showcase_soak | 102–122 | the menu closed, Reset Soak in the Showcase (`SOAK` rows) |
| legacy_again | 122–127 | Scene = Legacy again: the scene that offers every option |
| menu_sweep | 127–~179 | Menu Sweep: every option of every tab applied once (`SWEEP` rows, ending in `SWEEP,END,items=<n>,options=<n>`: `items=38,options=163` in a build with Tiny3D, which adds the valley's three Environ rows, `items=35,options=157` in a `T3D=0` build); the stop ends with the sweep |
| viewer_arch | ~179–185 | Scene = Viewer on the arch, a mesh made in Blender, with its counts, load time, heap and draw time |
| viewer_relic | ~185–190 | the viewer on the relic cube: textured faces in a smooth-shaded frame |
| showcase_end | ~190–196 | Scene = Showcase: a `T3D=0` build's tour ends here, where that build boots (`TOUR,19,end`) |
| valley | ~196–204 | builds with Tiny3D: Scene = Valley, the fade, then the valley's mouth (the scene starts walking there), its picture and its `TOUR_HEAP` row |
| valley_soak | ~204–224 | Reset Soak in the valley (`SOAK` rows: the model, its scenery, the height field and the module's ring loaded and freed ten times; `delta=0`); the stop ends with the soak, the tour ends here (`TOUR,21,end`) |

The README's pictures are the console's own framebuffer: the tour ROM, `make SHOWCASE=1` and `make BENCH=1 BENCH_KIND="..." BENCH_SHOTS=1` send one picture per stop, view or step over USB ("Pictures of the screen", below); `tools\a3d_shots.ps1` names them and `libdragon exec python3 tools/png_scale.py <in.png> docs/images/<name>.png` enlarges each three times with sharp pixels (320×240 → 960×720), so they are readable on a modern display without a browser's smoothing. The minimal example game sends none: its picture came from a scratch copy with one `remote_screenshot()` call. Re-shoot them after a visible change, and compare a tour run before and after a change that should not alter the picture. The tour only sets options and the Debug tab through their public calls (`settings_set_choice`, `debug_menu_set_item`, `debug_menu_game_item_set_value`), so it also checks that those paths still reach the scene.

**Showcase tour.** `libdragon make SHOWCASE=1` builds `engine-debug-showcase.z64`, which boots into the Showcase scene ([SHOWCASE.md](SHOWCASE.md)) and runs its auto tour once: it holds the first view until 15 s after reset (`SHOW_SETTLE` rows, D32), then shows each of its ten named views for one second, measures 240 frames and prints one `SHOW,<index>,<name>,…` row (columns in `SHOW_HDR`; a `SHOW_DETAIL` row splits the triangles and the CPU time), then sends a picture of the view labelled with its name (`remote_screenshot`). `SHOW,END,<views>` ends the run; the scene then stays interactive. On the console: `tools\a3d_run.ps1 -Roms engine-debug-showcase.z64 -Until "^SHOW,END"`, then `tools\a3d_shots.ps1` names the pictures. Z in the scene runs the same tour by hand, looping.

## Remote restart and pictures from the console

Debug ROMs on a SummerCart64 contain a small remote module (`src/debug/remote.c`): the PC can restart the console into a new ROM and receive pictures of the screen, so a row of test ROMs runs with nobody at the console. Release ROMs and ares do not have it.

**Restart.** `sc64deployer upload --reboot <rom>` sends the running program two messages over the cart's AUX register, a 32-bit mailbox that raises the cart interrupt: *Halt* before the upload and *Reboot* after it. The module answers both.

- On Halt it never returns from the interrupt handler, so nothing reads the ROM while the PC overwrites it. The picture freezes and the sound stops.
- On Reboot it halts the RSP, clears the RDP's status flags, masks and acknowledges every interrupt source, stops audio and blanks video, copies the new ROM's boot code (IPL3, 4,032 bytes at ROM offset 0x40) into the RSP's data memory and enters it with the registers the console's boot ROM would have set. This is a warm boot: RDRAM stays initialised, libdragon's IPL3 clears it and loads the program as after a reset.
- Every boot prints `REMOTE,sc64,reset_type=<n>,mode=<irq|poll>`. `reset_type` is 1 after a remote restart; on the Analogue 3D the reset button gives 0 (a cold boot).
- `mode`: at boot the module asks the cart to raise its interrupt once. Where it arrives (the Analogue 3D: `irq`) the module costs nothing per frame; where it does not, the engine reads the cart's status once per frame instead (`poll`). `make REMOTE_POLL=1` forces polling with identical code, for comparing the two.
- The deployer waits 0.5 s for each answer and carries on without one ("no response" warnings). A ROM without the module, a release ROM, or a program stopped on a crash screen cannot answer: the upload still happens, and the console needs its reset button once.
- Measured 2026-12-02 on the Analogue 3D (3Dos 1.7.0, Unleashed+): the same benchmark ROM started by the reset button and by a remote restart gave 27 of 28 steps equal to the last printed digit, the other one 0.01 ms apart.

**Pictures.** `remote_screenshot(label)` prints `SHOT,<label>,<w>,<h>` and sends the framebuffer on screen over USB; `sc64deployer debug` saves it as `screenshot-<time>.png` in its working directory (`tools\usb_capture.ps1` runs it in the log's folder). The transfer stalls the frame loop for about 0.2 s, so it must not sit inside a measurement or be called while a frame is recorded. Two builds use it:

- `make BENCH=1 BENCH_SHOTS=1 [BENCH_KIND=...]`: one picture halfway through every benchmark step's warm-up, labelled `<kind>_<step>_<param>`. Measure with a ROM built without it.
- `make TOUR=1`: one picture at the end of every tour stop, labelled with the stop's name.

`tools\a3d_shots.ps1 -Log <log> [-OutDir <dir>]` moves the pictures of a captured run to `<label>.png`.

**A chain of ROMs.** `tools\a3d_run.ps1 -Roms a.z64,b.z64,... [-Until <regex>] [-TimeoutMin n] [-FirstByReset]` uploads each ROM with `--reboot`, captures its log to `build\usb-<rom name>.log` and goes on when the log shows the end marker (default `^BENCH_PLAYLIST,END`). It prints `A3D_RUN,NEEDS_RESET` when the running program did not answer and then waits for the log as usual, so pressing reset continues the chain; `-FirstByReset` skips the restart request for the first ROM.

## Log channels

`engine_init()` (`src/engine/engine.c`) enables both channels:

- **Hardware:** `debug_init_usblog()` → `sc64deployer debug`. Start it before resetting the console. It holds the cart's COM port, so stop it before `sc64deployer upload`. It exits when its stdin closes; from scripts keep stdin open, e.g. `ping -n 86400 127.0.0.1 >nul | sc64deployer debug > log.txt` (cmd) or `sleep 86400 | sc64deployer debug` (bash). On Windows, `tools\usb_capture.ps1 start <log>` runs exactly that as a detached process, so the capture survives the terminal that started it; `tools\usb_capture.ps1 status` shows it and `stop` ends it and frees the port.
- **Emulator:** `debug_init_isviewer()` → ares with **Homebrew Mode** enabled. On Windows, `tools\ares_run.ps1 -Rom <rom> -Seconds <n> [-Until <regex>]` runs a ROM in ares and writes its output to `build\ares\<rom name>.log` (one ares at a time; `-Shots` saves pictures of the ares window).

Every boot prints the texture/audio load lines and `SMozN64 Dev Engine [debug build, <date>]`. A silent log means the ROM did not start or the capture is not attached.

**Capture files for the Python tools.** `tools/bench_compare.py`, `tools/bench_slots.py` and `tools/rdp_log_to_hex.py` read UTF-8 as well as the UTF-16 files that Windows PowerShell 5.1's `Tee-Object` and `>` write, so any of the capture forms above works.

**Keep the log quiet.** Each line goes over USB; a message printed every triangle floods the link and stalls every frame (the first validator run printed one warning ~41,000 times and the demo crawled).

## RDP validator (RDP Check)

libdragon's `rdpq_debug_start()` checks every RDP command against the hardware rules and prints `[RDPQ_VALIDATION] WARN/ERROR` lines. It catches the mistakes ares forgives but the Analogue 3D does not.

- Off at boot. Turn it on to check a feature, off to judge performance: it costs CPU time (quiet demo 8 → 13 ms) and pushes heavy frames past 16.7 ms.
- **The screen tears while it is on (D18).** libdragon validates each RDP buffer inside the RSP and RDP interrupt handlers, with interrupts disabled (`__rdpq_trace_fetch` → `__rdpq_trace_flush`, marked `FIXME` in libdragon, still there upstream). A command-heavy buffer, text above all, takes milliseconds, so the vblank interrupt that flips the framebuffer runs late and the flip lands while the picture is being scanned: the lines below it show the new frame, the lines above the old one. You see it in the lower part of the screen when the picture changes. libdragon logs each late vblank as `VI WARNING: __vblank_interrupt outside of vblank period`, and the Frame overlay page counts torn frames ("torn N"). Nothing in the engine causes it: without the validator no run has logged a late vblank. ares shows the late interrupts but draws no tear. The cause in libdragon's source, with the other things found in libdragon: [LIBDRAGON_FINDINGS.md](LIBDRAGON_FINDINGS.md).
- For unattended checks, `make BENCH=1 BENCH_VALIDATOR=1` boots a benchmark with RDP Check already on.
- The engine drains the RSP/RDP (`rspq_wait()`) before starting or stopping it; stopping it mid-frame once halted the RSP (an RSP crash in the audio mixer's `rspq_highpri_sync`).
- **Ignore the first frame after it starts.** The validator begins with the rest of the RDP's current command buffer, commands it sees without the state they were set up with. That frame reports errors such as `drawing command before a SET_COLOR_IMAGE was sent`, `... before a SET_SCISSOR was sent` and `Z buffer image not configured` (S10: 45 errors in that one frame, then clean frames with the menu open and particles bursting), or about 15 `textured primitive ... combiner` warnings on text glyphs with `SET_COMBINE_MODE last sent at 0x0`. An error that keeps repeating is real.

Messages seen in this codebase:

| Message | Meaning | Fix |
|---|---|---|
| `textured primitive drawn but the color combiner does not use TEX0...` (repeating) | textured triangle format with a flat combiner | use `TRIFMT_ZBUF` for flat materials (was defect D2) |
| `drawing command before a SET_COLOR_IMAGE was sent` | validator started mid-frame | toggle at a frame boundary (the Debug tab does) |
| `Z buffer image not configured but Z buffer mode was requested` | Z-buffered drawing without `rdpq_attach(fb, &zbuf)` (or a capture trimmed after `SET_Z_IMAGE`) | attach the Z-buffer |
| fill-mode triangles | `rdpq_set_mode_fill()` then `rdpq_triangle()` | standard mode for triangles; fill mode only for rectangles |

## One-frame RDP capture and offline validation

For a full listing of what the RDP receives:

1. Start the USB capture into a file (see Log channels).
2. Debug tab → **RDP Log → Capture!**, close with A. The game pauses a few seconds while two frames of commands are printed (every triangle in full; libdragon's `RDPQ_LOG_FLAG_SHOWTRIS`). The capture spans two frames because logging begins when the RSP reaches the marker, part-way through the first frame. libdragon prints from its RSP interrupt with interrupts off, one command buffer at a time, so the picture stalls and tears while it runs (D18). `rdp_debug_frame_end()` waits for the RSP without a time limit before its `rspq_wait()`: that wait gives up after 200 ms and checks the clock before the RSP, so a long print inside it reported an RSP crash although the RSP was idle (Phase 3 S1, in ares at ~1,000 lines; USB prints slower still).
3. Extract the complete frame and validate it in the container (the capture file must be inside the repo, which is what the container sees; host Python works too: `py` on Windows, `python3` on macOS):

```powershell
libdragon exec python3 tools/rdp_log_to_hex.py capture.log frame.rdp   # keeps SET_Z_IMAGE..next frame
libdragon exec bash -c '$N64_INST/bin/rdpvalidate frame.rdp'        # validate
libdragon exec bash -c '$N64_INST/bin/rdpvalidate -d -t frame.rdp'  # disassemble incl. triangles
```

Reference result (2026-09-23, demo scene): 1,740 command words, 188 `TRI_Z`, 95 `TEX_RECT` (text glyphs), 63 `SET_OTHER_MODES`, 56 `SET_COMBINE_MODE`; **0 warnings, 0 errors**. Mode and combiner changes are a third of the frame's commands, which is where state-batching work (Phase 2/3) pays off.

### Golden captures of a benchmark (Phase 3 S1)

`libdragon make BENCH=1 BENCH_KIND=MESH BENCH_RDPLOG=1` builds a ROM that captures one frame of every step, 30 frames into its warm-up, each after a `BENCH_RDPLOG,<kind>,<index>,<param>` row. The camera path is frame-locked, so every build captures the same frame. Run it in ares with its output redirected (SETUP.md), on Windows with `tools\ares_run.ps1 -Rom engine-debug-bench.z64 -Seconds 2400 -Until "^BENCH,END"`, which writes `build\ares\engine-debug-bench.log`. The emulated console stops for a few seconds at every capture; Bench = Mesh's 24 steps took 20–26 minutes. Then:

```powershell
libdragon exec python3 tools/rdp_log_to_hex.py build/ares/engine-debug-bench.log build/rdplog --tagged --golden docs/benchmarks/2026-12-03-p3-d45-mesh-rdplog-ares.csv
```

`--tagged` writes one `<kind>-<param>.rdp` per step and a `manifest.csv`: per step, the triangle count per command and a SHA-256 of the triangle commands. Only triangles are compared, because the rest of the frame holds buffer addresses that move between builds and HUD text that changes with timing. `--golden` compares the manifest with a committed one and exits 1 when a step's triangles differ. The committed manifest (Phase 3 S3a) holds all 24 steps: `TRI_Z`, `TRI_TEX_Z`, `TRI_SHADE_Z` and `TRI_TEX_SHADE_Z`, the sphere's curved groups, the not-submitted variants (no triangles) and the no-reuse variants, which hash the same as their twins. Its 18 older steps match S1's manifest (`...-p3-s1-mesh-rdplog-ares.csv`), where three builds with different code layouts gave the same hashes. A change that must not alter the picture (code placement, the vertex cache) has to pass this check.

## Crashes and assertions

libdragon's inspector takes over the screen on an exception or a failed `assertf()` and shows the message, the failed expression, the file/line/function and a **symbolized backtrace** (the `.sym` file is embedded in the ROM by n64.mk). The same text is printed to the debug log. Debug tab → **Crash Test → Assert!** triggers one on purpose; on the A3D it reports `file "src/debug/rdp_debug.c", line …, function: rdp_debug_crash_test` followed by the backtrace. Reset the console afterwards.

Crashes seen so far:

| Symptom | Cause | Fix |
|---|---|---|
| `ASSERTION FAILED: wav64 ...: invalid version` at boot | generated assets from another libdragon version | `libdragon make clean; libdragon make` |
| `RSP CRASH ... rspq_highpri_sync ... wait loop timed out` | RDP validator stopped mid-frame while the RSP was paused for a trace fetch | toggle at a frame boundary (fixed) |
| `RSP CRASH ... rspq_syncpoint_wait ... wait loop timed out (200 ms)` from `rdp_debug_frame_end`, RSP halted and idle | an RDP capture's print, inside libdragon's RSP interrupt, outlasted `rspq_wait()`'s 200 ms | wait for the RSP without a time limit first (fixed, Phase 3 S1) |
| RSP timeout in `display_get` | RDP pipeline misconfiguration | enable RDP Check, fix what it reports |

`debug_backtrace()` prints the current call stack at any point, and `rdpq_debug_get_tmem()` returns a 32×64 surface with the current TMEM contents (free it with `surface_free`).

## Unit tests

Modules without rendering dependencies have host tests in `tests/host`, one suite per `test_<name>.c` (34 suites after Wave 5): the engine core (`EngineConfig`'s checks, the frame-rate caps, the display options' tracker), vec3, collision (including sparse collider slots), physics (including kinematic bodies), scene objects (collider and body ownership, the per-frame sync, flag queries, the draw order) and the engine state a scene starts from (`scene_reset.c`), the instance tables, the action layer (contexts, chords, players, analog), the menu model, the settings module, the Debug tab's registration and the UI blit split, camera math and the camera's dirty/follow behaviour, frame-time statistics, the sound module's bank lookup, voice choice and positional gains (`snd_mix.c`), the dialog runner (a bank compiled by `tools/dialog_build.py`, and malformed banks), mesh building (`mesh_finalize()`: the exact-size block, its placement at a fixed D-cache colour and its pages, the draw header, the per-group vertex ranges and the split of large groups), the built-in shapes (winding, planar groups), the mesh loader, levels of detail and the mesh texture resolver, lighting, animated lights, the atmosphere presets, the sky band and the grade, the TMEM owner and the translucent draw order, sprite animation, the particle simulation, and the demo's pure scene logic (the viewer's and the Showcase's). They are compiled with the host compiler against a small libdragon stand-in, `tests/host/shim/libdragon.h` (colour types, `debugf`/`assertf`, `TICKS_READ()`; the action layer takes `PadState` snapshots, so no joypad), with `-Wall -Werror`:

```powershell
libdragon exec make -C tests/host run      # 8,616 checks, 0 failures (after Phase 3 S7b, 2026-12-04)
```

Every `tests/host/test_<name>.c` is a suite: the Makefile compiles it and calls its `run_<name>_tests()` through a generated list, so a new test file needs no registration. The tests run in CI on every push (`.github/workflows/build.yml` → `tools/ci_build.sh`, which also builds both ROMs and fails on any compiler warning, checks ROM/RAM budgets with `tools/rom_budget.py`, the I-cache layout of the render path with `tools/hot_text.py` and its D-cache layout with `tools/hot_data.py`). How to add a test: [EXTENDING.md](EXTENDING.md#add-a-host-unit-test).

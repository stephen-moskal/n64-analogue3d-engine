# Development Workflow

Daily loop for this engine on Windows 11 or macOS. Environment setup is in [SETUP.md](SETUP.md).

## Build Cycle

```powershell
# 1. Edit code in src/
# 2. Build (make runs inside the libdragon Docker container)
libdragon make

# 3. Test in the emulator
ares .\engine-debug.z64             # macOS: open -a ares engine-debug.z64

# 4. Test on hardware (Analogue 3D + SummerCart64 over USB)
sc64deployer upload .\engine-debug.z64
# then power on / reset the console — the cart is set to boot the ROM directly
```

`libdragon make clean` removes the demo's build folders (`build/debug*`, `build/release*`, its Tiny3D models' `build/t3d-fs/`), its ROMs and the generated outputs under `filesystem/` (`*.sprite`, `audio/`, `fonts/`, `dialog/`, `meshes/`, `anim/`); the next `make` regenerates them from `assets/`. The rest of `build/` stays: console logs, pictures and benchmark CSVs live there, and so do other games' builds (`build/games/`). Clean whenever the libdragon submodule changes (asset formats are version-specific) and after changing a `-D` define in a `game.mk` (make does not track `CFLAGS`).

The same loop builds any other game on the engine with `GAME=<dir>`: `libdragon make GAME=examples/minimal` builds the minimal example into `build/games/minimal/` and `minimal-debug.z64` ([GETTING_STARTED.md](GETTING_STARTED.md)); its assets come from `<dir>/assets/` and go to `build/games/<name>/filesystem/`, and `libdragon make GAME=<dir> clean` removes that game's build only.

### VS Code tasks

`Ctrl+Shift+B` (macOS `Cmd+Shift+B`) runs the default build task. Tasks have per-OS commands.

| Task | Action |
|------|--------|
| Build ROM (debug) | `libdragon make` → `engine-debug.z64` (default build task) |
| Build ROM (release) | `libdragon make BUILD=release` → `engine.z64` |
| Clean Build | `libdragon make clean` |
| Rebuild | Clean Build, then Build ROM (debug) |
| Run in ares (debug / release) | Build, then launch the emulator with the ROM |
| Upload to SummerCart64 (debug / release) | Build, then upload to the cart |
| Debug (USB Log) | `sc64deployer debug` in a dedicated terminal |

## Debugging

### Log channels

`engine_init()` (`src/engine/engine.c`) enables both channels at startup:

```c
debug_init_isviewer();   // emulator: ares shows it (Homebrew Mode on)
debug_init_usblog();     // hardware: sc64deployer debug shows it
```

Use `debugf()` anywhere:

```c
debugf("Player position: %f, %f\n", x, y);
```

- **Hardware:** `sc64deployer debug` in a second terminal, before you reset the console. The ROM prints `SMozN64 Dev Engine` on boot, so a silent log means the ROM did not start or the debug tool is not attached.
- **Emulator:** ares prints ISViewer output to its terminal/log window.

### Crashes and assertions

libdragon's inspector takes over the screen on an exception or `assertf()` failure and shows the message, the failed expression and a symbolized backtrace (the `.sym` file is embedded in the ROM by n64.mk). The same text goes to the debug log. Example seen on 2026-09-12: `wav64 rom:/audio/sfx/menu_open.wav64: invalid version` from `snd_init` — stale generated assets, fixed by a clean rebuild.

### RDP validation and crash diagnostics

Moved to [DEBUGGING.md](DEBUGGING.md): the Debug tab, RDP Check (validator) cautions, one-frame RDP capture with offline `rdpvalidate`, the crash inspector and the Crash Test item.

### Emulator tools

ares (Homebrew Mode on): Tools → Tracer (CPU trace), Tools → Memory. Remember that ares is lenient: an RDP misuse that works there can hang the console, so test on hardware before calling a feature done.

Unattended runs on Windows: `tools\ares_run.ps1 -Rom <rom> -Seconds 30 -OutDir build\ares -Shots "10:boot"` runs a ROM, writes its `debugf` output to a log (ares prints ISViewer output on stdout) and saves pictures of the ares window. `-Until "^BENCH_PLAYLIST,END"` stops when a benchmark ROM has finished all its kinds. It captures the window itself, never the desktop, and lets one ares run at a time. (From a shell other than PowerShell: `powershell -NoProfile -ExecutionPolicy Bypass -File tools/ares_run.ps1 ...`; Windows blocks unsigned scripts started with a bare `-File`.) Pair it with ROMs that drive themselves: `make BENCH=1 [BENCH_KIND=<kind>]` and `make TOUR=1`.

### Common patterns

- **Crash on startup** — asset format mismatch (see above), a `sprite_load`/`wav64_open` path typo (paths are `rom:/...`), or a DMA buffer that is not uncached/8-byte aligned.
- **Graphics wrong on hardware only** — RDP mode/format mismatch (fill mode with triangles, `TRIFMT_ZBUF_*` without an attached Z-buffer, combiner vs vertex format). Enable `rdpq_debug_start()`.
- **RSP timeout in `display_get`** — RDP pipeline misconfiguration; same checks.
- **Input not working** — the scene must push a context that binds the action (`action_push_context`), and a modal context above it (a menu or dialog left open) hides everything; the Input overlay page shows each player's port and context stack. Check the port.

## Performance

The in-engine tools (all in `src/debug/`, toggled from the Start menu's **Debug** tab) are described in [PROFILING.md](PROFILING.md):

- HUD `FPS … CPU x.x ms`; **D-Up** cycles overlay pages (Stats, Profiler, Memory, Frame, RSP, Input); **D-Down** dumps CSV rows to the debug log (about 2 s later, once the averages have settled).
- **Benchmark scene** (Debug → Scene = Benchmark, or `libdragon make BENCH=1` for `engine-debug-bench.z64`, which boots straight into it): 28 deterministic steps for All, one CSV row each ([BENCHMARKS.md](BENCHMARKS.md)). Capture and compare against the previous stage's committed CSV:

```powershell
tools\usb_capture.ps1 start build\capture.log        # then reset the console and run the benchmark
tools\usb_capture.ps1 stop                           # once it has finished
libdragon exec python3 tools/bench_compare.py docs/benchmarks/<previous stage>.csv build/capture.log
```

`bench_compare.py` ignores non-benchmark lines and reads UTF-8 or the UTF-16 files Windows PowerShell 5.1 writes; `--prof <slots>` adds profiler slots per step, and `tools/bench_slots.py` lists every slot's difference. The Python tools run in the container (`libdragon exec python3 tools/<tool>.py ...`; files must be inside the repo), so the host needs no Python.

Rule of thumb ([BENCHMARKS.md](BENCHMARKS.md); the reference since 2026-12-02 is the Analogue 3D on 3Dos 1.7.0 with the Unleashed+ overclock, D41): the engine is CPU-bound; 64 flat 32-triangle pillars fit in a 60 FPS frame on the CPU path (14.6 ms), and a drawn triangle costs about 9 µs (flat pillar) to 13.5–19 µs (smooth boulder, smooth sphere).

## Tests and CI

```powershell
libdragon exec make -C tests/host run      # host unit tests (modules without rendering dependencies)
libdragon exec bash tools/ci_build.sh      # what CI runs: both ROMs, tests, ROM/RAM budgets, hot-text and hot-data layout
```

CI also builds the minimal example game in both variants (the engine linked without the demo: an engine function that needs the demo's code fails the link), checks the engine/game boundary on its objects, runs the layout checkers on its ELFs with its own `hot_game.py`, prints its ROM and RAM next to the demo's, and checks that every code block of [GETTING_STARTED.md](GETTING_STARTED.md) that names a file is a slice of that file (`tools/doc_snippets.py`).

GitHub Actions (`.github/workflows/build.yml`) runs the same on every push and pull request and uploads the demo's ROMs (`engine.z64`, `engine-debug.z64`), `.sym` and `.map` files as artifacts; the minimal example's ROMs are built and checked but not uploaded. Hardware checks stay manual (see ROADMAP_v2 §11). The engine and the host tests compile with `-Wall -Werror`: a warning fails the build.

## Asset Pipeline

Sources live in `assets/`; `make` converts them with the container's tools into `filesystem/`, which `mkdfs` bundles into the ROM. For a game in a directory of its own (`make GAME=<dir>`) the same rules read `<dir>/assets/` and write `build/games/<name>/filesystem/`; the engine's UI fonts (`assets/fonts/`) are added to every game's (a game font of the same file name replaces them).

| Source | Tool (Makefile rule) | Output | Loaded with |
|--------|----------------------|--------|-------------|
| `assets/*.png` | `mksprite $(MKSPRITE_FLAGS)` (`--format RGBA16`), or the flags of the sprite's sidecar `assets/<name>.mksprite` (one line; the cube faces, the billboards, the sprite sheets and the panorama use `--format CI4`); a sprite is rebuilt when its sidecar changes | `filesystem/*.sprite` | `texture_load_slot(slot, "rom:/name.sprite")`, `texture_load(path, lo, hi)` (the lowest free slot of a range) or a scene's `texture_paths` for textures `mesh_draw()` draws ([TEXTURES.md](TEXTURES.md)); `sprite_load()` for anything else |
| `assets/sky_panorama.png` + `.mksprite` (`--format CI4`) | the sprite rule; the image must follow the panorama contract (1280×64, 16 colours, entry 0 transparent, entry 1 the haze, horizon at row 56: [SKY.md](SKY.md#panorama-contract)) | `filesystem/sky_panorama.sprite` | `skybox_load("rom:/sky_panorama.sprite")` |
| `assets/audio/sfx/*.wav` | `audioconv64 $(AUDIOCONV_SFX_FLAGS)` (VADPCM) | `filesystem/audio/sfx/*.wav64` | a row of the game's sound bank (`snd_set_bank()`, [AUDIO.md](AUDIO.md#the-sound-bank)), opened when the bank loads, played with `snd_play()` / `snd_play_at()` |
| `assets/audio/music/*.wav` | `audioconv64 $(AUDIOCONV_MUSIC_FLAGS)` (VADPCM) | `filesystem/audio/music/*.wav64` | `snd_music_play()` (looped, crossfaded) |
| `assets/audio/music/demo.wav` (debug builds) | `audioconv64 --wav-compress 0` / `3` | `build/<variant>/fs-debug/audio/bench/*.wav64` | the audio benchmark's other encodings; debug ROMs only (AUDIO.md) |
| `assets/fonts/*.ttf` | `mkfont --monochrome --range 20-7F` | `filesystem/fonts/*.font64` | UI fonts for cached text (docs/UI.md) |
| `assets/dialog/*.json` | `tools/dialog_build.py` (checks every reference; fails with the JSON location of a mistake) | `filesystem/dialog/*.dlg` | `dialog_bank_load("rom:/dialog/name.dlg")` ([DIALOG.md](DIALOG.md)) |
| `assets/meshes/*.json` (exported from Blender, `tools/blender_mesh_export.py`) | `tools/mesh_build.py` (the mesh rules; limits read from `mesh.h`) | `filesystem/meshes/*.mesh` (MSH1) | `mesh_load(&mesh, "rom:/meshes/name.mesh", resolver, ctx)` ([MESH_SYSTEM.md](MESH_SYSTEM.md#runtime-meshes-phase-3-s4)) |
| `assets/meshes/<name>_lod<k>.json` | the same rule, one file per level of detail | `filesystem/meshes/<name>_lod<k>.mesh` | with level 0, `mesh_lod_chain_load()` ([LOD.md](LOD.md#chains-from-files)) |
| `assets/anim/*.json` (a sprite sheet's frames, clips, events; the image is an ordinary sprite with its sidecar) | `tools/anim_build.py` (checks the grid against the PNG, every frame against TMEM; limits read from `anim_sprite.h`) | `filesystem/anim/*.anim` (ANM1) | `anim_sheet_load(&sheet, "rom:/anim/name.anim")`; to draw one, `anim_texture_load()` loads the sheet with its image into a texture slot for animated billboards and textured particles (Phase 3 S7b, [SPRITE_ANIM.md](SPRITE_ANIM.md#drawing-a-sheet-phase-3-s7b)) |
| `assets/audio/music/*.xm` | `audioconv64` | `filesystem/audio/music/*.xm64` | converted, but not playable yet: the audio module has no XM player |
| `<assets>/models/*.glb` (Blender + Fast64, `tools/blender_model_export.py`), builds with Tiny3D on only | `tools/model_check.py` (the rules, the budget `<assets>/models/budget.json`), Tiny3D's `gltf_to_t3d`, the check again | `build/t3d-fs/models/*.t3dm` (a game's: `build/games/<name>/t3d-fs/`), packed into Tiny3D builds' ROMs as `rom:/models/` | `model_load(&model, "rom:/models/name.t3dm")`, the model API ([MODELS.md](MODELS.md), [ASSET_PIPELINE.md](ASSET_PIPELINE.md)) |
| `assets/blender/*.blend`, `*.py` | none: Blender never runs in the build | — | the sources of the mesh JSON, the panorama, the sprite sheets ([BLENDER_MCP.md](BLENDER_MCP.md)) and the Tiny3D models' template (`model_template.py`, [BLENDER_SETUP.md](BLENDER_SETUP.md)) |

The asset tools are the one place that enforces the rules of their format: they stop the build at the first mistake with its place in the file, and the loaders refuse anything else. `make` rebuilds a mesh, a sheet or a dialog bank when its source or its tool changes, a mesh or a sheet also when the engine header its tool reads the limits from changes, and a sheet when any `assets/*.png` or `.mksprite` changes, because its grid is checked against its image; a sprite is rebuilt when its PNG or its sidecar changes. Build options that change how assets are converted (`MKSPRITE_FLAGS`, `MKFONT_FLAGS`, `AUDIOCONV_*`) do not re-convert existing files: [CONFIG.md](CONFIG.md#build-options).

Generated outputs are ignored by git. Placeholder WAVs can be regenerated with `py tools/gen_placeholder_audio.py` (or `python3` on macOS). Tiny3D models (`.glb` sources from Blender and Fast64, built into `rom:/models/*.t3dm`) have their own pipeline beside the mesh pipeline above since Phase 4 T3 ([ASSET_PIPELINE.md](ASSET_PIPELINE.md)).

Adding a texture, a sound or any other content: the recipes are in [EXTENDING.md](EXTENDING.md); background in [TEXTURES.md](TEXTURES.md) and [AUDIO.md](AUDIO.md).

## Version Control

Committed: `src/`, `assets/`, `docs/` (including the benchmark CSVs in `docs/benchmarks/`), `tests/`, `tools/`, `Makefile`, `.github/`, `.vscode/` (tasks, settings), `.devcontainer/`, `.libdragon/config.json`, `.gitattributes`, `.gitignore`, `README.md`, `CLAUDE.md`, and the `libdragon` submodule pointer.
Ignored: `build/` (at any depth, so also `tests/host/build/`), `*.z64/*.elf/*.dfs/*.sym/*.map`, object and dependency files, generated `filesystem/*.sprite`, `filesystem/audio/`, `fonts/`, `dialog/`, `meshes/` and `anim/`, `*.pak` (emulator saves), `*.log`, Blender's `*.blend1` backups, and `.claude/worktrees/`.

Line endings are forced to LF by `.gitattributes`; on Windows also set `core.autocrlf=false` in the repo and the submodule (SETUP.md step 6).

```bash
git checkout -b feature/thing
libdragon make && ares engine-debug.z64      # iterate
sc64deployer upload engine-debug.z64         # verify on hardware before merging
git commit -am "Feature: thing"
```

Before a change is committed it passes the stage gate: `tools/ci_build.sh` clean, an ares smoke test, the Analogue 3D checklist for the areas touched, a benchmark comparison with `bench_compare.py`, and a BENCHMARKS.md row for anything that changes performance. The full procedure is in [EXTENDING.md](EXTENDING.md) and ROADMAP_v2 §6.4.

## Parallel Work in Worktrees

Several roadmap stages can be developed at the same time, each in its own git worktree, and are then integrated and tested on the console one after another. The stage plan and its rules are in [ROADMAP_v2.md §7.7](ROADMAP_v2.md#77-parallel-development); this section is the mechanics.

### One container, many checkouts

A build needs only the libdragon that is installed inside the container (`$N64_INST`: `n64.mk`, `n64.ld`, the libraries and asset tools). It never reads the `libdragon/` submodule's sources, so a worktree builds with that folder empty. The container mounts the main checkout, so worktrees live inside it:

```bash
git worktree add .claude/worktrees/s4a -b stage/s4a <base sha>    # .claude/worktrees/ is git-ignored
bash tools/wt.sh s4a seed            # copy the main checkout's generated assets (saves most of a cold build),
                                     # check out the Tiny3D submodule (external/tiny3d)
bash tools/wt.sh s4a make            # or: make BUILD=release, make BENCH=1 BENCH_KIND=MESH, make TOUR=1
bash tools/wt.sh s4a host            # host unit tests
bash tools/wt.sh s4a ci              # everything CI runs; log in build/wt/s4a-ci.log
bash tools/wt.sh s4a hotmap main     # hot-layout difference against the main checkout's debug build
bash tools/wt.sh s4a hotmap main debug-plain   # ... of the demo without Tiny3D (T3D=0); main debug debug-plain:
                                     # a worktree from before V1 (its build/debug is the plain demo) against main
git worktree remove .claude/worktrees/s4a && git branch -D stage/s4a    # when the stage is integrated
```

**Never run the `libdragon` CLI with a worktree as the working directory.** It finds its project by the nearest `.libdragon/config.json`, which a worktree has, and its container by `<root>/.git/libdragon-docker-container`, which a worktree lacks (its `.git` is a file). It then creates a second container and fails on the empty submodule. `tools/wt.sh` always runs the CLI from the main root against the worktree's path, takes a lock so one heavy build runs at a time, and refuses to run from a worktree's own copy. Likewise `libdragon install` and anything that changes the submodule change the one toolchain every checkout shares: do them on `main`, between waves.

`seed` also gives the worktree the submodule `external/tiny3d`, which `git worktree add` leaves empty and the builds with Tiny3D on need, the demo's default build among them ([RENDER_PATHS.md](RENDER_PATHS.md#4-switching-tiny3d-on)): borrowed from the main checkout's copy when it has one, else cloned from its URL, and checked out with LF line endings. A worktree builds its own Tiny3D (`build/t3d/` and the submodule's ignored build folders) the first time a build needs it.

Build outputs (`build/`, `filesystem/`, `*.z64`, `tests/host/build/`) are per checkout. Shared between checkouts, and therefore serial: the container's toolchain, the emulator (`tools/ares_run.ps1` lets one ares run at a time), Blender's MCP connection, the SummerCart64's COM port and the console.

### Hot-neutral or hot-changing

The render path's code and data sit at fixed cache positions with a few hundred bytes to spare ([HARDWARE.md](HARDWARE.md)). `tools/hot_map.py` prints that layout without absolute addresses: every function in the hot-text block (offset, size) and every symbol of the pinned data groups. A stage whose map equals its base's is **hot-neutral**: it can move unpinned code and data (which `LAYOUT_PAD=448` exists to test) but not the render path. Any difference makes it **hot-changing**: it needs the golden RDP check ([DEBUGGING.md](DEBUGGING.md)) and both a plain and a `LAYOUT_PAD=448` run on the console. Any new `ENGINE_HOT*` function counts, whatever file it is in: it lands in the tail of the mesh phase. A wave holds at most one hot-changing stage, integrated last, and only the integrator edits `hot_text.ld`, `hot_data.ld`, `hot_text.py` and `hot_data.py`, because the spare bytes are shared by all stages.

### Integrating a wave

1. Stage branches all start from the same commit of `main`. Integration happens on a local branch `wave/<n>` in its own worktree (`.claude/worktrees/int`); `main` does not move until a stage has passed on the console.
2. Per stage, hot-neutral ones first: review, then rebase the stage onto `wave/<n>`, rerun CI, and `git merge --squash` it as one commit. A later fix is a fixup commit, never a second squash of the same branch.
3. Build one boot-to-benchmark ROM per stage commit (ROM k holds stages 1..k), each with a `LAYOUT_PAD=448` twin, plus an **anchor** ROM of the last committed stage so every comparison has a baseline from the same sitting. An anchor and the ROMs compared with it are built with the same Tiny3D switch: since 2026-12-06 (V1) the demo builds with Tiny3D by default, and an anchor, CSV or record from before that date is the plain demo, so compare it with a `T3D=0` build (`make BENCH=1 T3D=0`, `make SHOWCASE=1 T3D=0`), whose code is the old default's byte for byte. Boot each ROM in ares first.
4. Run the sitting (below), then commit each stage that passed to `main` in order, with its BENCHMARKS section, CSVs and roadmap status.

### A console sitting

A sitting is a chain of boot-to-benchmark ROMs that runs by itself: `tools\a3d_run.ps1 -Roms <anchor>,<stage 1>,... -FirstByReset` uploads each ROM, restarts the console into it over USB (debug ROMs answer the cart's restart request: [DEBUGGING.md](DEBUGGING.md#remote-restart-and-pictures-from-the-console)), captures its log to `build\usb-<rom name>.log` and goes on when the log shows `BENCH_PLAYLIST,END` (the last row of a boot-benchmark ROM, after each kind's own `BENCH,END`). The tester presses reset once, for the first ROM, when the program on the console is not a debug ROM of this engine; after a crash screen the chain stops and asks for the button again. `make BENCH=1 BENCH_KIND="ALL MESH"` builds a ROM that runs several kinds in one boot.

What a stage shows is checked from the console's own pictures first: a `BENCH_SHOTS=1` build of the stage's benchmark kind and the tour ROM send one picture per step or stop (`tools\a3d_shots.ps1`). A hands-on look with a controller remains for what a still picture cannot show (motion, input, sound), once per wave on the final ROM.

By hand, for a single ROM: `sc64deployer upload <rom>`, `tools\usb_capture.ps1 start <log>`, reset the console, wait, then `tools\usb_capture.ps1 stop`. A capture is never stopped while somebody may still be running a test.

Each ROM is compared with the one before it in the same sitting:

- A crash, a missing `BENCH,END`, a visual fault, or new torn-frame or audio-gap counts: the stage is rejected. Stages before it are committed; later ROMs contain it and are run again without it.
- A step slower by more than 5 % and 0.15 ms (`bench_compare.py`), or a step the stage does not touch that moves by more than 3 %: run the stage's `LAYOUT_PAD=448` twin. A hot-neutral stage is accepted when either build is inside the gate (the difference is layout, D37) and rejected when both are outside.
- A hot-changing stage also needs plain and `LAYOUT_PAD=448` within ±2 % of each other on the mesh steps, and its same-ROM A/B where it has one.

## Real Hardware Testing

1. Build: `libdragon make`
2. Connect the cart (USB); the console may be off during upload.
3. Upload: `sc64deployer upload engine-debug.z64` (sets boot mode to "Bootloader → ROM").
4. Start `sc64deployer debug` in another terminal (or `tools\usb_capture.ps1 start <log>` for a detached capture to a file), then power on / reset the console.
5. Check the HUD FPS and exercise the feature; note anything that differs from ares.

| Aspect | ares | Analogue 3D (FPGA N64) |
|--------|------|------------------------|
| Speed / timing | close, not exact | real |
| RDP strictness | lenient (fill-mode triangles "work") | strict (hangs / RSP timeout) |
| Debug output | ISViewer (Homebrew Mode) | USB log via sc64deployer |
| Inspector / backtrace | yes | yes (also over USB) |

A feature is not done until it runs on the console. See ROADMAP_v2 §11 for the verification checklist.

# Environment Setup Guide

This guide sets up the N64 homebrew toolchain for this engine on **Windows 11** (primary, verified 2026-09-12) and **macOS** (the original development platform). Both use the same build path: the `libdragon` CLI runs `make` inside a Docker container that holds the MIPS toolchain and the vendored libdragon submodule.

```
edit src/ -> libdragon make -> engine-debug.z64 -> ares (emulator)
                                              -> sc64deployer upload -> reset the console (Analogue 3D + SummerCart64)
```

---

## Windows 11

### 0. Requirements

- Windows 11 with hardware virtualization enabled in firmware (Docker Desktop needs it; if `wsl --status` later says "virtualization is not enabled", enable Intel VT-x / AMD-V in the BIOS).
- [Git for Windows](https://git-scm.com/download/win) and `winget` (built into Windows 11).
- A terminal: Windows PowerShell 5.1 or PowerShell 7. Commands below are PowerShell unless noted. Steps marked **(admin)** need an elevated prompt (UAC).
- Optional: Python 3 on the host for the scripts in `tools/` (the launcher is `py`; a bare `python` may be the Microsoft Store stub). Without it, run them in the build container: `libdragon exec python3 tools/<tool>.py …`.

### 1. WSL2 (admin, reboot)

Docker Desktop uses the WSL2 backend. No Linux distribution is needed.

```powershell
wsl --install --no-distribution
# "Changes will not be effective until the system is rebooted." -> reboot now
wsl --status        # after the reboot: "Default Version: 2"
```

### 2. Docker Desktop (admin)

```powershell
winget install -e --id Docker.DockerDesktop
```

Launch Docker Desktop, accept the terms, keep the default WSL2 engine. Verify from a new terminal:

```powershell
docker --version              # 27.2 or newer is required by the libdragon CLI
docker run --rm hello-world
```

### 3. Node.js 24 + libdragon CLI

```powershell
winget install -e --id OpenJS.NodeJS.LTS      # Node >= 24 is required by the CLI
# open a NEW terminal so PATH picks up Node
npm install -g libdragon
libdragon version                              # e.g. libdragon-cli v12.2.1
```

`libdragon` is installed as `%APPDATA%\npm\libdragon.ps1`; that folder is on the user PATH.

### 4. ares emulator

```powershell
winget install -e --id ares-emulator.ares
```

winget installs the portable build under `%LOCALAPPDATA%\Microsoft\WinGet\Packages\ares-emulator.ares_...\ares-v148\` and links `ares.exe` into `%LOCALAPPDATA%\Microsoft\WinGet\Links` (on PATH in new terminals). In ares, open **Settings -> Options** and turn on **Homebrew Mode** (libdragon needs it for ISViewer log output and other developer features).

### 5. SummerCart64 deployer + USB driver

1. Download `sc64-deployer-windows-vX.Y.Z.zip` from the [SummerCart64 releases](https://github.com/Polprzewodnikowy/SummerCart64/releases) (v2.20.2 verified), extract it to `C:\tools\sc64deployer\`, and add that folder to your user PATH:
   ```powershell
   [Environment]::SetEnvironmentVariable('Path', [Environment]::GetEnvironmentVariable('Path','User') + ';C:\tools\sc64deployer', 'User')
   ```
2. **USB driver.** The cart's FT232H shows up as an unknown "SC64" device (Device Manager problem code 28) until the FTDI driver is installed. Download the **CDM WHQL Certified** driver zip from [ftdichip.com -> Drivers -> VCP](https://ftdichip.com/drivers/vcp-drivers/) (2.12.36.20 verified; the site blocks scripted downloads, use a browser), extract it, and install both INFs from an **admin** PowerShell:
   ```powershell
   pnputil /add-driver "$env:USERPROFILE\Downloads\CDM-v2.12.36.20-WHQL-Certified\ftdibus.inf"  /install
   pnputil /add-driver "$env:USERPROFILE\Downloads\CDM-v2.12.36.20-WHQL-Certified\ftdiport.inf" /install
   ```
   Device Manager should now show **USB Serial Converter** and **USB Serial Port (COMx)**. (Right-clicking each INF -> *Install* does the same.)
3. Verify with the cart connected (the console can be off; the cart runs on USB power):
   ```powershell
   sc64deployer list
   #  1: [SC64XXXXXXA] at port [serial://COM3] (using "serial" backend)
   sc64deployer info      # firmware version, boot mode, save type...
   ```

### 6. Clone and fix line endings (important)

The container is Linux: `make` and `bash` read `Makefile`, `n64.mk` and `build.sh` straight from the bind-mounted working tree, and **CRLF line endings break them**. Git for Windows defaults to `core.autocrlf=true`. The repo's `.gitattributes` forces LF for the project files, but the two submodules, libdragon and Tiny3D (`external/tiny3d`, [below](#tiny3d-the-second-render-path)), have their own attributes, so configure all three once:

```powershell
git clone --recurse-submodules https://github.com/<you>/n64-analogue3d-engine.git
cd n64-analogue3d-engine

git config core.autocrlf false; git config core.eol lf
git -C libdragon config core.autocrlf false; git -C libdragon config core.eol lf
git -C external/tiny3d config core.autocrlf false; git -C external/tiny3d config core.eol lf

# re-checkout the working trees with LF (safe on a clean tree)
git rm -r --cached -q . ; git reset --hard -q
git -C libdragon rm -r --cached -q . ; git -C libdragon reset --hard -q
git -C external/tiny3d rm -r --cached -q . ; git -C external/tiny3d reset --hard -q

git ls-files --eol Makefile                    # want: i/lf  w/lf
git -C libdragon ls-files --eol n64.mk         # want: i/lf  w/lf
git -C external/tiny3d ls-files --eol Makefile # want: i/lf  w/lf
```

(Alternative: `git config --global core.autocrlf false` before cloning.)

### 7. Build

```powershell
libdragon init      # existing project: pulls ghcr.io/dragonminded/libdragon:preview, creates the
                    # container, and compiles the vendored libdragon submodule into it (~1 min on 16 cores)
libdragon make                  # debug build   -> engine-debug.z64 (~5 s warm), with Tiny3D: boots into the valley
libdragon make BUILD=release    # release build -> engine.z64
libdragon make T3D=0            # the demo without Tiny3D -> engine-debug-plain.z64 (no submodule needed)
```

Expected build output (a first build also converts the assets with `[SPRITE]` / `[WAV64]` lines, builds Tiny3D once, `[T3D]` lines, and converts the valley's model, `[MODEL]`; sizes vary, and the `[DFS]` and `[LD]` lines may come in either order):

```
    [CC] src/main.c
    ... (one [CC] line per .c file under src/) ...
    [AR] build/debug/model/libmodel.a
    [LDSCRIPT] build/debug/engine.ld
    [DFS] build/debug/engine-debug.dfs
    [LD] build/debug/engine-debug.elf
      text       data        bss      total filename
       ...        ...        ...        ... build/debug/engine-debug.elf
    [Z64] engine-debug.z64
```

The release build goes to `build/release/`; `libdragon make BENCH=1` (a ROM that boots into the benchmark) to `build/debug-bench/` and `engine-debug-bench.z64`; `T3D=0` adds `-plain` to the folder and the ROM (`build/debug-plain/`, `engine-debug-plain.z64`, `engine-debug-bench-plain.z64` ...).

`libdragon make` does **not** rebuild libdragon itself; after changing the submodule (or its commit) run `libdragon install`, then `libdragon make clean` so the generated assets are rebuilt with the matching tools.

### Tiny3D (the second render path)

[Tiny3D](https://github.com/HailToDodongo/tiny3d) (MIT) is the optional second render path ([RENDER_PATHS.md](RENDER_PATHS.md)): the git submodule `external/tiny3d`, pinned by commit. Builds that switch it on need it, and **the demo's default build is one of them**: `libdragon make` builds the demo with Tiny3D, which draws the shrine valley it boots into (its `src/scenes/game.mk` says `GAME_T3D_DEFAULT := 1`). So do `libdragon make GAME=examples/t3d` and every game with `GAME_T3D := 1` or `GAME_T3D_DEFAULT := 1`, and `T3D=1` on any game's command line. A game that leaves Tiny3D off (`examples/minimal`, a game of your own unless it says otherwise) never reads it.

**Without the submodule** (a checkout made without `--recurse-submodules`, or no network for the clone): `libdragon make T3D=0` builds the demo without Tiny3D, the CPU path alone, into `engine-debug-plain.z64` (`build/debug-plain/`; `BUILD=release` → `engine-plain.z64`): the four scenes without the valley, booting into the Showcase. It is the demo as it was before the valley became the default, byte for byte the same code.

```powershell
git submodule update --init external/tiny3d     # a checkout cloned without --recurse-submodules
# Windows: give the new submodule LF line endings before the first build (step 6 does this for a fresh clone)
git -C external/tiny3d config core.autocrlf false; git -C external/tiny3d config core.eol lf
git -C external/tiny3d rm -r --cached -q . ; git -C external/tiny3d reset --hard -q
libdragon make GAME=examples/t3d                # builds Tiny3D the first time, then the example
```

There is nothing to install. `tools/t3d_build.sh` (the Makefile runs it in the container when the library is missing or older than Tiny3D's sources, the script or the installed libdragon) builds Tiny3D with its own Makefile in its own tree and packs its objects into `build/t3d/libt3d.a`; `libdragon exec bash tools/t3d_build.sh importer` builds its glTF importer, `gltf_to_t3d`, the same way (CI builds both: `all`). It never runs Tiny3D's `make install`, so the container stays as every other checkout expects it. Tiny3D writes generated headers and objects into its own tree, all covered by its `.gitignore`: `git -C external/tiny3d status` stays clean. After a libdragon upgrade (`libdragon install`) the next build starts Tiny3D clean by itself; `libdragon exec bash tools/t3d_build.sh clean` removes its output by hand (`libdragon make clean` leaves it).

A build with Tiny3D on in a checkout without the submodule stops with `T3D: external/tiny3d is empty: git submodule update --init external/tiny3d (docs/SETUP.md)`; for the demo (and any game whose default is on) the message adds `; or build without Tiny3D: make T3D=0`. `libdragon make clean` works without it.

**Models from Blender** (optional, to author Tiny3D models only): Blender 5.2 and the Fast64 add-on, installed as [BLENDER_SETUP.md](BLENDER_SETUP.md#installing-fast64) says. The build never runs Blender: the Makefile builds the importer when a game with Tiny3D on has models (`<assets>/models/*.glb`) and converts them from the committed files ([ASSET_PIPELINE.md](ASSET_PIPELINE.md)).

### 8. Run

```powershell
ares .\engine-debug.z64                       # emulator
sc64deployer upload .\engine-debug.z64        # cart (0.2 s); then power on / reset the console
sc64deployer debug                          # in a second terminal: shows debugf()/usblog output from the ROM
```

The ROM prints `SMozN64 Dev Engine` at startup (after the texture/audio load lines), so `sc64deployer debug` (cart) and the ares terminal with Homebrew Mode (ISViewer) should both show it.

### 9. VS Code

`.vscode/tasks.json` has per-OS commands: **Build ROM** (`Ctrl+Shift+B`), **Build ROM (debug, without Tiny3D)** (`T3D=0`), **Clean Build**, **Rebuild**, **Run in ares** (also without Tiny3D), **Upload to SummerCart64**, **Debug (USB Log)**. Restart VS Code after installing tools so its terminals see the new PATH.

The `.devcontainer/` config (image `ghcr.io/dragonminded/libdragon:preview`) is an alternative for editing with IntelliSense inside the container; it uses the same image tag as `.libdragon/config.json` and CI (`:preview`). An existing checkout that still has a `:latest` container switches with `libdragon init -i ghcr.io/dragonminded/libdragon:preview`, then `libdragon make clean`. The container is only a toolchain; `sc64deployer` and ares always run on the Windows host.

---

## macOS

```bash
brew install --cask docker        # Docker Desktop
brew install --cask ares          # emulator (enable Homebrew Mode in Settings -> Options)
brew install node                 # Node >= 24
npm install -g libdragon
# sc64deployer: download the macOS tgz from the SummerCart64 releases, then
mv sc64deployer /usr/local/bin/ && chmod +x /usr/local/bin/sc64deployer

git clone --recurse-submodules <repo> && cd n64-analogue3d-engine
libdragon init && libdragon make
open -a ares engine-debug.z64
sc64deployer upload engine-debug.z64   # then reset the console
```

Apple Silicon: the image is linux/amd64 and runs under Rosetta; builds are a little slower but work.

---

## Troubleshooting

**`ASSERTION FAILED: wav64 rom:/audio/sfx/...: invalid version` (or a sprite/DFS assert) at boot, in ares and on hardware.** Generated assets in `filesystem/` are stale: their binary format is tied to the libdragon version that produced them. Rebuild them with the container's tools: `libdragon make clean; libdragon make`. Generated `*.sprite` / `*.wav64` files are no longer tracked in git for this reason.

**`libdragon` is not recognized.** Open a new terminal (PATH), check that `%APPDATA%\npm` is on the user PATH, and that PowerShell's execution policy allows the `libdragon.ps1` shim (`Set-ExecutionPolicy -Scope CurrentUser RemoteSigned`).

**`docker: error during connect` / "WSL2 is unable to start since virtualization is not enabled".** Docker Desktop is not running, or the reboot after `wsl --install` has not happened, or virtualization is off in firmware. `wsl --status` should report default version 2.

**`make: *** missing separator`, paths ending in `\r`, `bad interpreter: ^M`.** CRLF line endings reached the container. Redo step 6, including the submodules.

**`n64.mk: No such file` / `mips64-elf-gcc: not found`.** The container has no libdragon installed: run `libdragon init` (or `libdragon install`).

**libdragon itself fails to compile during `libdragon init` with `-Werror` warnings.** The image's GCC is newer than the toolchain the pinned submodule commit was written for (the project's image, `ghcr.io/dragonminded/libdragon:preview` with GCC 16.2, builds the current pin cleanly, so this is only a fallback). First check that `imageName` in `.libdragon/config.json` is still that image. Otherwise, from `libdragon/`, run `libdragon exec bash -c "make -j8 install-mk && make -j8 libdragon tools LIBDRAGON_CFLAGS=-Wno-error && make install tools-install"`.

**`sc64deployer list` -> "No SC64 devices found".** No FTDI driver (Device Manager: "SC64" with problem code 28): do step 5. If only "USB Serial Converter" appears without a COM port: Device Manager -> USB Serial Converter -> Properties -> Advanced -> tick **Load VCP**, then unplug/replug. Also check the USB cable (data, not charge-only).

**`sc64deployer debug` prints `Started` then `Stopped` immediately.** It exits when its stdin closes; run it in an interactive terminal (or `sleep 900 | sc64deployer debug` from a script).

**Upload fails with the port busy.** Another `sc64deployer debug` is holding the COM port; stop it first.

**ares boots the ROM but shows no log output.** Enable Homebrew Mode (Settings -> Options); ISViewer output is only routed with it on.

**Slow builds.** Windows bind mounts are slower than native, but this project builds in about 5 s warm. If it ever matters, clone the repo inside the WSL2 filesystem and use VS Code Remote-WSL; the CLI works the same there.

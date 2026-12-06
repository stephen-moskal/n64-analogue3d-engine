#!/usr/bin/env bash
# CI build steps (ROADMAP_v2 P1.9). Runs inside the libdragon container, with
# libdragon already installed into $N64_INST:
#   - GitHub Actions: .github/workflows/build.yml installs libdragon from the
#     submodule, then runs this script.
#   - Locally:        libdragon exec bash tools/ci_build.sh
set -euo pipefail
cd "$(dirname "$0")/.."

JOBS="$(nproc 2>/dev/null || echo 4)"

# One build date for every ROM of the run: the Tiny3D twins below are compared
# symbol by symbol, and __DATE__/__TIME__ strings compiled in different seconds
# would move read-only data (the Makefile records it: a new date rebuilds).
# The commit's time where git can read the checkout, else now
SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-$(git log -1 --format=%ct 2>/dev/null || date +%s)}"
export SOURCE_DATE_EPOCH

# Builds with the output shown, and fails on any compiler warning: libdragon's
# n64.mk keeps the -Wunused-* family out of -Werror, so without this an unused
# variable only prints (S8: one that exists only for an assert, in release)
build_rom() {
    local log
    log="$(mktemp)"
    make -j"$JOBS" "$@" 2>&1 | tee "$log"
    if grep -q "warning:" "$log"; then
        echo "::error::compiler warnings in the $* build (listed above)"
        exit 1
    fi
}

echo "::group::Tools (self-tests)"
python3 tools/dialog_build.py --selftest
python3 tools/mesh_build.py --selftest
python3 tools/anim_build.py --selftest
python3 tools/probe_build.py --selftest
python3 tools/blender_bake_light.py --selftest   # the light baker's arithmetic (outside Blender)
python3 tools/doc_snippets.py --selftest
bash tools/check_boundary.sh --selftest
bash tools/check_rdp_sync.sh --selftest
python3 tools/hot_data.py --selftest
python3 tools/sheet_halve.py --selftest
python3 tools/png_scale.py --selftest
python3 tools/layout_twin.py --selftest
python3 tools/model_check.py --selftest      # every rule of the Tiny3D model check, a bad .glb per rule
python3 tools/heightfield_build.py --selftest   # the height field source's rules and the HFD1 layout
python3 -m py_compile tools/blender_model_export.py assets/blender/model_template.py examples/t3d/assets/blender/lantern.py examples/t3d/assets/blender/pane.py examples/t3d/assets/blender/gate.py examples/t3d/assets/blender/lantern_proxy.py assets/blender/valley_art.py examples/materials/assets/blender/gallery.py tools/blender_bake_light.py examples/lighting/assets/blender/room.py
python3 -m py_compile tools/blender_heightfield.py examples/terrain/assets/blender/hills.py
bash tools/check_boundary.sh                  # no engine file includes the game's code
bash tools/check_rdp_sync.sh                  # no SYNC_FULL inside a frame without the wait after it (D48)
python3 tools/linkcheck.py                    # every relative link in the docs resolves
python3 tools/doc_snippets.py docs/GETTING_STARTED.md docs/MENU_SYSTEM.md docs/RENDER_PATHS.md docs/ASSET_PIPELINE.md docs/MODELS.md docs/LARGE_SCENES.md docs/LIGHTING.md docs/MATERIALS.md docs/TERRAIN.md docs/EXTENDING.md README.md   # their quotes are the examples' code
# The Makefile's T3D_KEEP_SYMBOLS (the roots of the T3D_KEEP twin) are the
# functions the module's public headers declare (MODEL_API_HEADERS: model.h,
# the headers it includes for a game, and the headers a game includes beside
# it; a new public header of the module is added here): a function added
# there and not to the Makefile's list would leave the twin without it
MODEL_API_HEADERS="src/model/model.h src/model/model_light.h src/model/model_scenery.h src/model/model_instances.h src/model/model_shadow.h src/model/model_collider.h src/model/model_parts.h"
keep="$(sed -n 's/^T3D_KEEP_SYMBOLS := //p' Makefile | tr ' ' '\n' | grep . | sort)"
# shellcheck disable=SC2086
declared="$(grep -hoE '^[A-Za-z_][A-Za-z0-9_ *]*[ *]model_[a-z0-9_]+\(' $MODEL_API_HEADERS | grep -oE 'model_[a-z0-9_]+' | sort -u)"
if [ -z "$keep" ] || [ "$keep" != "$declared" ]; then
    echo "T3D_KEEP_SYMBOLS: $(echo $keep)"
    echo "the headers declare: $(echo $declared)"
    echo "::error::the Makefile's T3D_KEEP_SYMBOLS differ from the functions $MODEL_API_HEADERS declare"
    exit 1
fi
echo "T3D_KEEP_SYMBOLS: the $(echo "$keep" | wc -l) functions of $MODEL_API_HEADERS"
echo "::endgroup::"

# The demo's ROMs. Its default builds have Tiny3D (GAME_T3D_DEFAULT := 1 in
# src/scenes/game.mk) and boot into the valley: first Tiny3D itself, the
# submodule external/tiny3d built with its own Makefiles (the library and
# the gltf_to_t3d importer; nothing installed), then the ROMs, the valley's
# model converted on the way. Then the demo without Tiny3D (T3D=0, -plain),
# the CPU path alone, booting into the Showcase. Both variants of each
echo "::group::Debug ROM"
t_demo=$SECONDS
bash tools/t3d_build.sh all
build_rom BUILD=debug
# The valley's model, built from the committed .glb without Blender, inside
# the demo's budget (assets/models/budget.json)
test -s build/t3d-fs/models/valley_art.t3dm
echo "::endgroup::"

echo "::group::Release ROM"
build_rom BUILD=release
echo "::endgroup::"

echo "::group::The demo without Tiny3D (T3D=0)"
build_rom BUILD=debug T3D=0
build_rom BUILD=release T3D=0
echo "the demo: four ROMs (with Tiny3D and without, debug and release) in $((SECONDS - t_demo)) s"
echo "::endgroup::"

# The minimal example game (docs/GETTING_STARTED.md): the engine linked
# without the demo's src/main.c and src/scenes/, so an engine function that
# needs the demo's code fails this link; both variants, warnings fail
MINIMAL=examples/minimal
echo "::group::Minimal example game ($MINIMAL)"
t_minimal=$SECONDS
build_rom GAME=$MINIMAL BUILD=debug
build_rom GAME=$MINIMAL BUILD=release
echo "minimal game: both ROMs in $((SECONDS - t_minimal)) s"
echo "::endgroup::"

# The terrain example (docs/TERRAIN.md): a height field built from its
# committed JSON, drawn by the CPU path, walked on and rolled on; both variants
TERRAIN_EXAMPLE=examples/terrain
echo "::group::Terrain example game ($TERRAIN_EXAMPLE)"
build_rom GAME=$TERRAIN_EXAMPLE BUILD=debug
build_rom GAME=$TERRAIN_EXAMPLE BUILD=release
test -s build/games/terrain/filesystem/terrain/hills.hf
echo "::endgroup::"

# Tiny3D, the optional second render path (docs/RENDER_PATHS.md), built
# above with the demo; then
#   - the minimal game with T3D=1: Tiny3D on and never called, so the same
#     image as its debug ROM above (layout_twin.py --identical, below);
#   - the demo's measuring build (VALLEY=1: the views' rows and the
#     scene-switch soak a console sitting runs);
#   - the demo with T3D_KEEP=1: the whole module linked as in a game that
#     draws with all of Tiny3D, the twin the layout check compares (debug)
#     and the static RAM the budget counts (release);
#   - the Tiny3D example game, both variants (GAME_T3D := 1 in its game.mk);
#   - the lighting example game, both variants (baked light, light probes);
#   - the materials example (docs/MATERIALS.md), both variants and its tour;
#   - the demo's boot benchmark Bench = T3D (Phase 4 T2: the two paths and the
#     three clocks, src/scenes/bench_t3d.c), which exists only in that build,
#     and a benchmark build with Tiny3D without it (the twin of a console
#     sitting: the kind and its limits must stay out of it)
T3D_EXAMPLE=examples/t3d
LIGHTING_EXAMPLE=examples/lighting
MATERIALS_EXAMPLE=examples/materials
echo "::group::Tiny3D (external/tiny3d) and the builds with it"
t_t3d=$SECONDS
build_rom GAME=$MINIMAL BUILD=debug T3D=1
build_rom BUILD=debug VALLEY=1
build_rom BUILD=debug T3D_KEEP=1
build_rom BUILD=release T3D_KEEP=1
build_rom GAME=$T3D_EXAMPLE BUILD=debug
build_rom GAME=$T3D_EXAMPLE BUILD=release
# The lighting example (docs/LIGHTING.md, "Light probes"): baked light, its probes
build_rom GAME=$LIGHTING_EXAMPLE BUILD=debug
build_rom GAME=$LIGHTING_EXAMPLE BUILD=release
# Its model, built from the committed .glb without Blender, inside its budget
# (examples/t3d/assets/models/budget.json; docs/ASSET_PIPELINE.md)
test -s build/games/t3d/t3d-fs/models/lantern.t3dm && test -s build/games/t3d/t3d-fs/models/pane.t3dm
test -s build/games/lighting/t3d-fs/models/room.t3dm && test -s build/games/lighting/filesystem/probes/room.lpb
build_rom GAME=$MATERIALS_EXAMPLE BUILD=debug
build_rom GAME=$MATERIALS_EXAMPLE BUILD=release
build_rom GAME=$MATERIALS_EXAMPLE BUILD=debug TOUR=1
test -s build/games/materials/t3d-fs/models/gallery.t3dm && test -s build/games/materials/t3d-fs/models/layers.t3dm
build_rom BENCH=1 BENCH_KIND=T3D
build_rom BENCH=1 BENCH_KIND=ALL T3D_KEEP=1
echo "Tiny3D: the examples' models and thirteen ROMs in $((SECONDS - t_t3d)) s"
echo "::endgroup::"

echo "::group::Engine/game boundary (objects)"
bash tools/check_boundary.sh build/debug      # nor uses or names its symbols
bash tools/check_boundary.sh build/debug-plain
bash tools/check_boundary.sh build/games/minimal/debug --game-objects game
bash tools/check_boundary.sh build/games/terrain/debug --game-objects game
bash tools/check_boundary.sh build/debug-t3dkeep
bash tools/check_boundary.sh build/games/t3d/debug --game-objects game
bash tools/check_boundary.sh build/games/lighting/debug --game-objects game
bash tools/check_boundary.sh build/games/materials/debug --game-objects game
echo "::endgroup::"

echo "::group::Host unit tests"
make -C tests/host clean >/dev/null
make -C tests/host run
echo "::endgroup::"

echo "::group::Budgets"
printf 'demo (with Tiny3D, the valley): '
python3 tools/rom_budget.py --rom engine.z64 --elf build/release/engine.elf \
    --max-rom-kb 4096 --max-ram-kb 1024
printf 'demo without Tiny3D (T3D=0): '
python3 tools/rom_budget.py --rom engine-plain.z64 --elf build/release-plain/engine-plain.elf \
    --max-rom-kb 4096 --max-ram-kb 1024
printf 'minimal game: '
python3 tools/rom_budget.py --rom minimal.z64 --elf build/games/minimal/release/minimal.elf \
    --max-rom-kb 4096 --max-ram-kb 1024
printf 'demo with Tiny3D linked: '
python3 tools/rom_budget.py --rom engine-t3dkeep.z64 --elf build/release-t3dkeep/engine-t3dkeep.elf \
    --max-rom-kb 4096 --max-ram-kb 1024
printf 'Tiny3D example: '
python3 tools/rom_budget.py --rom t3d.z64 --elf build/games/t3d/release/t3d.elf \
    --max-rom-kb 4096 --max-ram-kb 1024
printf 'lighting example: '
python3 tools/rom_budget.py --rom lighting.z64 --elf build/games/lighting/release/lighting.elf \
    --max-rom-kb 4096 --max-ram-kb 1024
printf 'materials example: '
python3 tools/rom_budget.py --rom materials.z64 --elf build/games/materials/release/materials.elf \
    --max-rom-kb 4096 --max-ram-kb 1024
printf 'terrain example: '
python3 tools/rom_budget.py --rom terrain.z64 --elf build/games/terrain/release/terrain.elf \
    --max-rom-kb 4096 --max-ram-kb 1024
echo "::endgroup::"

# The demo's four ROMs: with Tiny3D (the default) and without (T3D=0)
echo "::group::Hot text (I-cache layout)"
python3 tools/hot_text.py build/debug/engine-debug.elf
python3 tools/hot_text.py build/release/engine.elf
python3 tools/hot_text.py build/debug-plain/engine-debug-plain.elf
python3 tools/hot_text.py build/release-plain/engine-plain.elf
echo "::endgroup::"

echo "::group::Hot data (D-cache layout)"
python3 tools/hot_data.py build/debug/engine-debug.elf
python3 tools/hot_data.py build/release/engine.elf
python3 tools/hot_data.py build/debug-plain/engine-debug-plain.elf
python3 tools/hot_data.py build/release-plain/engine-plain.elf
echo "::endgroup::"

# The minimal game's layout with its own hot_game.py: no pinned code of its
# own, the mesh and floor phases drawn (PHASES_USED); the shadow and
# particle functions it never calls are not linked, a note
echo "::group::Hot text and data of the minimal game"
for elf in build/games/minimal/debug/minimal-debug.elf build/games/minimal/release/minimal.elf; do
    HOT_GAME_FILE=$MINIMAL/hot_game.py python3 tools/hot_text.py "$elf"
    HOT_GAME_FILE=$MINIMAL/hot_game.py python3 tools/hot_data.py "$elf"
done
for elf in build/games/terrain/debug/terrain-debug.elf build/games/terrain/release/terrain.elf; do
    HOT_GAME_FILE=$TERRAIN_EXAMPLE/hot_game.py python3 tools/hot_text.py "$elf"
    HOT_GAME_FILE=$TERRAIN_EXAMPLE/hot_game.py python3 tools/hot_data.py "$elf"
done
echo "::endgroup::"

# The builds with Tiny3D: their pinned layout, and against their twin
# without it (src/engine/tail.ld places Tiny3D last; tools/layout_twin.py).
# Then Tiny3D's tree is as checked out: its build writes only ignored files
echo "::group::Layout of the builds with Tiny3D"
for elf in build/debug-t3dkeep/engine-debug-t3dkeep.elf build/release-t3dkeep/engine-t3dkeep.elf; do
    python3 tools/hot_text.py "$elf"
    python3 tools/hot_data.py "$elf"
done
for elf in build/games/t3d/debug/t3d-debug.elf build/games/t3d/release/t3d.elf; do
    HOT_GAME_FILE=$T3D_EXAMPLE/hot_game.py python3 tools/hot_text.py "$elf"
    HOT_GAME_FILE=$T3D_EXAMPLE/hot_game.py python3 tools/hot_data.py "$elf"
done
for elf in build/games/lighting/debug/lighting-debug.elf build/games/lighting/release/lighting.elf; do
    HOT_GAME_FILE=$LIGHTING_EXAMPLE/hot_game.py python3 tools/hot_text.py "$elf"
    HOT_GAME_FILE=$LIGHTING_EXAMPLE/hot_game.py python3 tools/hot_data.py "$elf"
done
for elf in build/games/materials/debug/materials-debug.elf build/games/materials/release/materials.elf; do
    HOT_GAME_FILE=$MATERIALS_EXAMPLE/hot_game.py python3 tools/hot_text.py "$elf"
    HOT_GAME_FILE=$MATERIALS_EXAMPLE/hot_game.py python3 tools/hot_data.py "$elf"
done
# Tiny3D on and never called (the minimal game): the same symbols, and with
# one build date the same loadable bytes (the stripped ELF the ROM packs),
# symbol file and filesystem; the two ROMs differ only in their table of
# contents, which names the files (minimal-debug... against minimal-debug-t3d...)
python3 tools/layout_twin.py --identical build/games/minimal/debug/minimal-debug.elf build/games/minimal/debug-t3d/minimal-debug-t3d.elf
for f in elf.stripped elf.sym dfs; do
    cmp "build/games/minimal/debug/minimal-debug.$f" "build/games/minimal/debug-t3d/minimal-debug-t3d.$f"
done
echo "the minimal game's T3D=1 build: its stripped ELF, symbols and filesystem are the plain build's"
# The module linked: what moves, debug and release (moves outside the pinned
# and anchored layout are reported, not failed), each against the demo
# without Tiny3D (T3D=0). The demo's default build (the valley and its
# viewer's model code), then the keep twins
python3 tools/layout_twin.py build/debug-plain/engine-debug-plain.elf build/debug/engine-debug.elf
python3 tools/layout_twin.py build/release-plain/engine-plain.elf build/release/engine.elf
python3 tools/layout_twin.py build/debug-plain/engine-debug-plain.elf build/debug-t3dkeep/engine-debug-t3dkeep.elf
python3 tools/layout_twin.py build/release-plain/engine-plain.elf build/release-t3dkeep/engine-t3dkeep.elf
if git -C external/tiny3d status --porcelain 2>/dev/null | grep -q .; then
    git -C external/tiny3d status --porcelain
    echo "::error::the build left files in external/tiny3d that its .gitignore does not cover"
    exit 1
fi
echo "::endgroup::"

echo "CI build OK"

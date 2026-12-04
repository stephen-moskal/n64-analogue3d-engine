#!/usr/bin/env bash
# CI build steps (ROADMAP_v2 P1.9). Runs inside the libdragon container, with
# libdragon already installed into $N64_INST:
#   - GitHub Actions: .github/workflows/build.yml installs libdragon from the
#     submodule, then runs this script.
#   - Locally:        libdragon exec bash tools/ci_build.sh
set -euo pipefail
cd "$(dirname "$0")/.."

JOBS="$(nproc 2>/dev/null || echo 4)"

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
python3 tools/doc_snippets.py --selftest
bash tools/check_boundary.sh --selftest
python3 tools/hot_data.py --selftest
python3 tools/sheet_halve.py --selftest
python3 tools/png_scale.py --selftest
bash tools/check_boundary.sh                  # no engine file includes the game's code
python3 tools/linkcheck.py                    # every relative link in the docs resolves
python3 tools/doc_snippets.py docs/GETTING_STARTED.md docs/MENU_SYSTEM.md README.md   # their quotes are the example's code
echo "::endgroup::"

echo "::group::Debug ROM"
build_rom BUILD=debug
echo "::endgroup::"

echo "::group::Release ROM"
build_rom BUILD=release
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

echo "::group::Engine/game boundary (objects)"
bash tools/check_boundary.sh build/debug      # nor uses or names its symbols
bash tools/check_boundary.sh build/games/minimal/debug --game-objects game
echo "::endgroup::"

echo "::group::Host unit tests"
make -C tests/host clean >/dev/null
make -C tests/host run
echo "::endgroup::"

echo "::group::Budgets"
python3 tools/rom_budget.py --rom engine.z64 --elf build/release/engine.elf \
    --max-rom-kb 4096 --max-ram-kb 1024
printf 'minimal game: '
python3 tools/rom_budget.py --rom minimal.z64 --elf build/games/minimal/release/minimal.elf \
    --max-rom-kb 4096 --max-ram-kb 1024
echo "::endgroup::"

echo "::group::Hot text (I-cache layout)"
python3 tools/hot_text.py build/debug/engine-debug.elf
python3 tools/hot_text.py build/release/engine.elf
echo "::endgroup::"

echo "::group::Hot data (D-cache layout)"
python3 tools/hot_data.py build/debug/engine-debug.elf
python3 tools/hot_data.py build/release/engine.elf
echo "::endgroup::"

# The minimal game's layout with its own hot_game.py: no pinned code of its
# own, the mesh and floor phases drawn (PHASES_USED); the shadow and
# particle functions it never calls are not linked, a note
echo "::group::Hot text and data of the minimal game"
for elf in build/games/minimal/debug/minimal-debug.elf build/games/minimal/release/minimal.elf; do
    HOT_GAME_FILE=$MINIMAL/hot_game.py python3 tools/hot_text.py "$elf"
    HOT_GAME_FILE=$MINIMAL/hot_game.py python3 tools/hot_data.py "$elf"
done
echo "::endgroup::"

echo "CI build OK"

#!/usr/bin/env bash
# Tiny3D for the builds that switch it on (T3D=1, GAME_T3D_DEFAULT := 1 or GAME_T3D := 1;
# docs/RENDER_PATHS.md, "Switching Tiny3D on"). Runs inside the libdragon
# container (it needs $N64_INST), from any directory:
#
#   tools/t3d_build.sh lib        the library: build/t3d/libt3d.a (the Makefile runs this when
#                                 the archive is missing or older than Tiny3D's sources)
#   tools/t3d_build.sh importer   the gltf_to_t3d importer (.glb -> .t3dm; T3)
#   tools/t3d_build.sh all        both (CI)
#   tools/t3d_build.sh clean      removes what the two left (Tiny3D's own build output too)
#
# Tiny3D is the submodule external/tiny3d, pinned by commit. It is built with
# its own Makefiles and never installed: nothing is written to $N64_INST,
# so the container stays as every other worktree and game expects it. Its
# Makefile writes generated headers (src/t3d/rsp/rsp_tiny3d.h, rsp_tinypx.h)
# and its objects into its own tree; its .gitignore covers them, so the
# submodule stays clean in `git status`.
#
# The library is repacked. Tiny3D's Makefile links its objects into one
# relocatable object (ld -r) named libt3d.a, which merges the three RSP
# programs into one .data section that the linker keeps or drops whole: a
# game that never calls the tpx_* particle API would still carry its 4.7 KB
# program. The same objects packed into a real archive are linked one by
# one, as libdragon's are: the particle code and its RSP program only when a
# game calls them. It also lets the engine's linker script name the members
# as it names libdragon's (*libt3d.a:*, src/engine/tail.ld).
#
# Tiny3D's Makefile does not see a libdragon upgrade (its RSP code is
# assembled against libdragon's installed rsp_queue.inc, and its Makefile
# reads dependency files for its C objects only): a stamp of the installed
# libdragon (build/t3d/libdragon.stamp) makes the next build start clean when
# libdragon changed, and so does a Tiny3D build output with no stamp beside
# it (build/ removed, external/tiny3d/build left).
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
T3D_DIR="$root/external/tiny3d"
OUT_DIR="$root/build/t3d"
LIB="$OUT_DIR/libt3d.a"
STAMP="$OUT_DIR/libdragon.stamp"
JOBS="$(nproc 2>/dev/null || echo 4)"

usage() { sed -n '2,11p' "$0" | sed 's/^# \{0,1\}//'; exit 2; }

# Tiny3D's make on its own: not a part of the engine build that runs this
# script (its flags, its jobserver and its directory messages stay out)
submake() { env -u MAKEFLAGS -u MFLAGS -u MAKELEVEL -u MAKEOVERRIDES make --no-print-directory "$@"; }

need_tree() {
    if [ ! -f "$T3D_DIR/Makefile" ]; then
        echo "t3d_build: external/tiny3d is empty: run 'git submodule update --init external/tiny3d' (docs/SETUP.md)" >&2
        exit 1
    fi
    if [ -z "${N64_INST:-}" ]; then
        echo "t3d_build: N64_INST is not set: run this inside the libdragon container (libdragon exec ...)" >&2
        exit 1
    fi
}

# What the installed libdragon is: its library and the RSP include Tiny3D's
# programs are assembled against
libdragon_id() {
    cksum "$N64_INST/mips64-elf/lib/libdragon.a" "$N64_INST/mips64-elf/include/rsp_queue.inc" 2>/dev/null \
        | awk '{print $1, $2}'
}

build_lib() {
    need_tree
    mkdir -p "$OUT_DIR"
    local id
    id="$(libdragon_id)"
    # Tiny3D's own build output stays in its tree when build/ is removed: with
    # no stamp beside it, which libdragon it was built against is unknown
    if { [ -f "$STAMP" ] && [ "$(cat "$STAMP")" != "$id" ]; } || \
       { [ ! -f "$STAMP" ] && [ -d "$T3D_DIR/build" ]; }; then
        echo "    [T3D] Tiny3D's build is from another libdragon (or of unknown origin): it starts clean"
        submake -s -C "$T3D_DIR" clean >/dev/null
        rm -f "$LIB"
    fi
    echo "    [T3D] external/tiny3d (Tiny3D's Makefile)"
    submake -s -C "$T3D_DIR" -j"$JOBS" all
    # The objects Tiny3D's Makefile links, by its own list (OBJ), so a
    # Tiny3D update that adds or drops a file needs no change here
    local objs
    objs="$(submake -s -C "$T3D_DIR" --eval 't3d_build_objs: ; @echo $(OBJ)' t3d_build_objs)"
    [ -n "$objs" ] || { echo "t3d_build: Tiny3D's Makefile lists no objects (OBJ)" >&2; exit 1; }
    local o paths=()
    for o in $objs; do
        [ -f "$T3D_DIR/$o" ] || { echo "t3d_build: $o was not built" >&2; exit 1; }
        paths+=("$T3D_DIR/$o")
    done
    # D: deterministic (no dates or owners): the same objects give the same bytes
    rm -f "$LIB.tmp"
    "$N64_INST/bin/mips64-elf-ar" rcsD "$LIB.tmp" "${paths[@]}"
    mv "$LIB.tmp" "$LIB"
    echo "$id" > "$STAMP"
    echo "    [T3D] build/t3d/libt3d.a ($(echo "$objs" | wc -w) objects)"
}

build_importer() {
    need_tree
    echo "    [T3D] gltf_to_t3d (Tiny3D's importer)"
    submake -s -C "$T3D_DIR/tools/gltf_importer" -j"$JOBS" all
}

clean() {
    if [ -f "$T3D_DIR/Makefile" ]; then
        submake -s -C "$T3D_DIR" clean >/dev/null || true
        # (Tiny3D's clean leaves its particle program's generated header)
        rm -f "$T3D_DIR/src/t3d/rsp/rsp_tinypx.h"
        submake -s -C "$T3D_DIR/tools/gltf_importer" clean >/dev/null || true
    fi
    rm -rf "$OUT_DIR"
}

[ $# -eq 1 ] || usage
case "$1" in
    lib)      build_lib ;;
    importer) build_importer ;;
    all)      build_lib; build_importer ;;
    clean)    clean ;;
    *)        usage ;;
esac

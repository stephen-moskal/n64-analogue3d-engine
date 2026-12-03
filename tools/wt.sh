#!/usr/bin/env bash
# Build and check a git worktree of this repo through the main checkout's
# libdragon container (parallel work: docs/WORKFLOW.md).
#
#   tools/wt.sh <id> seed              copy the main checkout's generated assets into the worktree
#   tools/wt.sh <id> make [args...]    make in the worktree (BUILD=release, BENCH=1 ..., TOUR=1)
#   tools/wt.sh <id> ci                the worktree's tools/ci_build.sh
#   tools/wt.sh <id> host              the worktree's host unit tests
#   tools/wt.sh <id> hotmap [base]     hot map of the worktree's debug ELF; with a base (another
#                                      worktree id, or "main") only the difference (exit 1 if any)
#
# <id> names .claude/worktrees/<id>, created by the orchestrator with
#   git worktree add .claude/worktrees/<id> -b stage/<id> <sha>
#
# Why a wrapper: the libdragon CLI finds its project by the nearest
# .libdragon/config.json and its container by <root>/.git/libdragon-docker-container.
# A worktree has the config but its .git is a file, so the CLI run from inside
# one starts a second container and fails on the empty libdragon/ submodule.
# The build itself only needs the container's installed libdragon ($N64_INST),
# and the container mounts the main checkout, worktrees included. So every
# command here runs the CLI from the main root against the worktree's path.
# Never run `libdragon` with a worktree as the working directory.
#
# make and ci take a lock (one heavy build at a time) and write their output
# to build/wt/<id>-<cmd>.log in the main checkout; the last lines are printed.
# A cold ci run can take longer than a tool call may last: run it in the
# background and read the log.
set -uo pipefail

usage() { sed -n '2,12p' "$0" | sed 's/^# \{0,1\}//'; exit 2; }

script_root="$(cd "$(dirname "$0")/.." && pwd)"
if [ ! -d "$script_root/.git" ]; then
    echo "wt.sh: $script_root is a worktree (its .git is a file)." >&2
    echo "       Run the main checkout's tools/wt.sh from the main checkout instead." >&2
    exit 2
fi
root="$script_root"
[ $# -ge 2 ] || usage
id="$1"; cmd="$2"; shift 2
rel=".claude/worktrees/$id"
wt="$root/$rel"
if [ ! -f "$wt/.git" ]; then
    echo "wt.sh: no worktree at $rel (create it with: git worktree add $rel -b stage/$id <sha>)" >&2
    exit 2
fi
cd "$root" || exit 2
mkdir -p build/wt

LOCK="$root/build/wt/.lock"
take_lock() {
    local waited=0
    until mkdir "$LOCK" 2>/dev/null; do
        # A lock older than 30 minutes belongs to a run that was killed
        if [ -n "$(find "$LOCK" -maxdepth 0 -mmin +30 2>/dev/null)" ]; then
            echo "wt.sh: removing a stale lock ($(cat "$LOCK/owner" 2>/dev/null))" >&2
            rm -rf "$LOCK"
            continue
        fi
        [ $((waited % 60)) -eq 0 ] && echo "wt.sh: waiting for the build lock ($(cat "$LOCK/owner" 2>/dev/null))" >&2
        sleep 5; waited=$((waited + 5))
    done
    echo "$id $cmd pid $$ $(date +%H:%M:%S)" > "$LOCK/owner"
    trap 'rm -rf "$LOCK"' EXIT
}

# Run a command, keep its whole output in a log, print the end of it
logged() {
    local log="build/wt/$id-$cmd.log"
    take_lock
    local t0=$SECONDS
    "$@" > "$log" 2>&1
    local status=$?
    grep -n -E "error:|warning:|FAIL|Error [0-9]|\*\*\*" "$log" | head -20
    tail -n 12 "$log"
    echo "wt.sh: $id $cmd exit $status after $((SECONDS - t0)) s; full log: build/wt/$id-$cmd.log"
    return $status
}

case "$cmd" in
    seed)
        # Generated assets are not in git, and building them is most of a cold
        # build. Copies get a new timestamp so make sees them as newer than the
        # freshly checked-out sources.
        mkdir -p "$wt/filesystem"
        n=0
        for item in filesystem/*.sprite filesystem/audio filesystem/fonts filesystem/dialog filesystem/meshes; do
            [ -e "$item" ] || continue
            cp -r "$item" "$wt/filesystem/" && n=$((n + 1))
        done
        find "$wt/filesystem" -type f -exec touch {} +
        # A copy is only good while its source is the main checkout's: where the
        # worktree's source differs (or is new), drop the copy so make builds it
        # (the fresh timestamp would otherwise keep a stale mesh or sprite)
        stale=0
        same_source() { [ -f "$1" ] && [ -f "$wt/$1" ] && cmp -s "$1" "$wt/$1"; }
        for out in "$wt"/filesystem/meshes/*.mesh; do
            [ -e "$out" ] || continue
            b="$(basename "$out" .mesh)"
            same_source "assets/meshes/$b.json" || { rm -f "$out"; stale=$((stale + 1)); }
        done
        for out in "$wt"/filesystem/*.sprite; do
            [ -e "$out" ] || continue
            b="$(basename "$out" .sprite)"
            ok=1
            same_source "assets/$b.png" || ok=0
            if [ -f "assets/$b.mksprite" ] || [ -f "$wt/assets/$b.mksprite" ]; then same_source "assets/$b.mksprite" || ok=0; fi
            [ $ok -eq 1 ] || { rm -f "$out"; stale=$((stale + 1)); }
        done
        for out in "$wt"/filesystem/dialog/*.dlg; do
            [ -e "$out" ] || continue
            b="$(basename "$out" .dlg)"
            same_source "assets/dialog/$b.json" || { rm -f "$out"; stale=$((stale + 1)); }
        done
        echo "wt.sh: seeded $rel/filesystem with $n generated entries from the main checkout ($stale dropped: their sources differ)"
        ;;
    make)
        logged libdragon exec make -C "$rel" "$@"
        ;;
    ci)
        logged libdragon exec bash "$rel/tools/ci_build.sh"
        ;;
    host)
        logged libdragon exec make -C "$rel/tests/host" run
        ;;
    hotmap)
        elf="$rel/build/debug/engine-debug.elf"
        [ -f "$elf" ] || { echo "wt.sh: $elf not built (tools/wt.sh $id make)" >&2; exit 2; }
        if [ $# -ge 1 ]; then
            if [ "$1" = "main" ]; then base="build/debug/engine-debug.elf"
            else base=".claude/worktrees/$1/build/debug/engine-debug.elf"; fi
            [ -f "$base" ] || { echo "wt.sh: base ELF $base not built" >&2; exit 2; }
            libdragon exec python3 tools/hot_map.py "$elf" --diff "$base"
        else
            libdragon exec python3 tools/hot_map.py "$elf"
        fi
        ;;
    *)
        usage
        ;;
esac

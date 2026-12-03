#!/usr/bin/env bash
# The engine/game boundary (ROADMAP_v2 §7.8; docs/INDEX.md, "Engine or game").
# The engine's directories must build and work without the game: a second
# game supplies its own options, scenes, Debug items and menu sounds without
# editing them. The engine is every directory under src/ except the game's
# (GAME_DIR below); the game is that directory and src/GAME_MAIN. This check
# fails when an engine file
#
#   1. includes a path under GAME_DIR/ or GAME_ROOTS/ (the games in directories
#      of their own: examples/...) or the game's main (.c or .h);
#   2. (given a build directory) is compiled into an object that uses a symbol
#      only the game's objects define (main.o and GAME_DIR/*.o: main.c's
#      globals, a scene's functions, a game table);
#   3. (given a build directory) declares such a symbol: an extern declaration
#      or a file-scope prototype (comments and strings do not count; a plain
#      use is rule 2's, so a member or local of the same name is fine).
#
#   tools/check_boundary.sh                  rule 1 (CI: the Tools group)
#   tools/check_boundary.sh build/debug      rules 1-3 against that build's objects
#   tools/check_boundary.sh build/games/minimal/debug --game-objects game
#                                            the same for a game outside src/ (make
#                                            GAME=<dir>): its objects are <build>/game/
#   tools/check_boundary.sh --selftest       the rules against made-up trees
#
# Options: --root DIR (the tree to check, default the repository), --symbols
# FILE (the game's symbols, one per line, instead of reading main.o and
# GAME_DIR/*.o: rule 3 only), --game-objects SUBDIR (the game's objects are
# every .o under <build>/SUBDIR instead). Environment: NM, the nm that reads
# the objects (default: $N64_INST/bin/mips64-elf-nm, else nm).
# A game outside src/ is also checked by its link: its ROM links the engine
# without src/main.c and src/scenes/, so an engine function that needs the
# demo's code fails it (CI builds examples/minimal for that).
# What it cannot see: game data written into an engine file as literals (a
# label compared as a string, a path, a count that fits only this game), and
# assumptions about the game's content (texture sizes, the floor); see
# docs/INDEX.md for the ones still open.
set -euo pipefail

# Where the games live: a game laid out differently changes these
GAME_DIR="scenes"        # src/scenes/: the game's code
GAME_MAIN="main.c"       # src/main.c: the game's main(); its object is main.o
GAME_ROOTS="examples"     # games in directories of their own (make GAME=<dir>): no engine file includes them

root="$(cd "$(dirname "$0")/.." && pwd)"
build=""
symbols_file=""
game_objects_dir=""      # --game-objects: a game outside src/ (its objects under <build>/<this>)
selftest=0
while [ $# -gt 0 ]; do
    case "$1" in
        --root)         root="$2"; shift 2 ;;
        --symbols)      symbols_file="$2"; shift 2 ;;
        --game-objects) game_objects_dir="$2"; shift 2 ;;
        --selftest)     selftest=1; shift ;;
        -h|--help)      sed -n '2,36p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *)              build="$1"; shift ;;
    esac
done

nm_tool() {
    if [ -n "${NM:-}" ]; then echo "$NM"
    elif [ -n "${N64_INST:-}" ] && [ -x "$N64_INST/bin/mips64-elf-nm" ]; then echo "$N64_INST/bin/mips64-elf-nm"
    else echo nm
    fi
}

# The engine's directories: every src/*/ but the game's (names only)
engine_dirs() {
    local d name
    for d in "$1"/src/*/; do
        [ -d "$d" ] || continue
        name="$(basename "$d")"
        [ "$name" = "$GAME_DIR" ] && continue
        printf '%s\n' "$name"
    done
}

# The engine's sources, NUL-separated (paths may hold spaces)
engine_sources() {
    local name
    while IFS= read -r name; do
        find "$1/src/$name" -type f \( -name '*.c' -o -name '*.h' \) -print0
    done < <(engine_dirs "$1")
}

# Prints the lines of a list with the tree's prefix removed, indented
report() {
    local tree="$1" line
    while IFS= read -r line; do printf '  %s\n' "${line#"$tree/"}"; done
}

# Rule 1: includes of the game's code
check_includes() {
    local tree="$1" files=() hits rc=0
    mapfile -d '' files < <(engine_sources "$tree")
    [ ${#files[@]} -gt 0 ] || { echo "check_boundary: no engine sources under $tree/src"; return 1; }
    local main_base="${GAME_MAIN%.c}"
    hits="$(grep -nHE "^[[:space:]]*#[[:space:]]*include[[:space:]]*[<\"]([^\">]*/)?(${GAME_DIR}/[^\">]*|${GAME_ROOTS}/[^\">]*|${main_base}\\.[ch])[\">]" \
            "${files[@]}")" || rc=$?
    [ $rc -le 1 ] || { echo "check_boundary: grep failed ($rc)"; return 1; }
    if [ -n "$hits" ]; then
        echo "check_boundary: engine files include the game's code:"
        printf '%s\n' "$hits" | report "$tree"
        return 1
    fi
    return 0
}

# The game's objects in a build: main.o and GAME_DIR/*.o, or with
# --game-objects every object under that subdirectory
game_objects() {
    local dir="$1" o
    if [ -n "$game_objects_dir" ]; then
        [ -d "$dir/$game_objects_dir" ] && find "$dir/$game_objects_dir" -type f -name '*.o' -print0
        return 0
    fi
    [ -f "$dir/${GAME_MAIN%.c}.o" ] && printf '%s\0' "$dir/${GAME_MAIN%.c}.o"
    for o in "$dir/$GAME_DIR"/*.o; do [ -f "$o" ] && printf '%s\0' "$o"; done
    return 0
}

# The game's global symbols in a build, one per line, into a file
game_symbols() {
    local dir="$1" out="$2" objs=() listing
    mapfile -d '' objs < <(game_objects "$dir")
    [ ${#objs[@]} -gt 0 ] || { echo "check_boundary: no game objects in $dir"; return 1; }
    listing="$("$(nm_tool)" -g --defined-only "${objs[@]}")" || { echo "check_boundary: $(nm_tool) failed on the game's objects"; return 1; }
    printf '%s\n' "$listing" | awk 'NF >= 3 { print $3 }' | sort -u > "$out"
}

# Rule 2: engine objects that use a game symbol
check_objects() {
    local tree="$1" dir="$2" syms="$3" bad=0 name o undef used
    while IFS= read -r name; do
        for o in "$dir/$name"/*.o; do
            [ -f "$o" ] || continue
            undef="$("$(nm_tool)" -u "$o")" || { echo "check_boundary: $(nm_tool) failed on $o"; return 1; }
            used="$(printf '%s\n' "$undef" | awk 'NR == FNR { game[$1] = 1; next } ($NF in game) { print $NF }' "$syms" -)"
            if [ -n "$used" ]; then
                echo "check_boundary: ${o#"$dir/"} uses the game's $(printf '%s' "$used" | tr '\n' ',' | sed 's/,$//')"
                bad=1
            fi
        done
    done < <(engine_dirs "$tree")
    return $bad
}

# Rule 3: engine code that declares a game symbol: extern declarations and
# file-scope prototypes (comments, strings, preprocessor lines removed)
check_declarations() {
    local tree="$1" syms="$2" files=() hits
    mapfile -d '' files < <(engine_sources "$tree")
    hits="$(awk -v SYMS="$syms" '
        function report(name, what) { print FILENAME ":" stmt_line ": " what " of the game'"'"'s " name }
        function check(st,   k, t, tok, p, head, n, name) {
            if (st ~ /(^|[^A-Za-z0-9_])extern([^A-Za-z0-9_]|$)/) {
                k = split(st, tok, /[^A-Za-z0-9_]+/)
                for (t = 1; t <= k; t++) if (tok[t] in game) report(tok[t], "an extern declaration")
                return
            }
            if (st ~ /(^|[^A-Za-z0-9_])typedef([^A-Za-z0-9_]|$)/) return
            p = index(st, "(")
            if (p == 0) return
            head = substr(st, 1, p - 1)
            if (head ~ /=/) return
            n = split(head, tok, /[^A-Za-z0-9_]+/)
            name = ""
            for (t = n; t >= 1; t--) if (tok[t] != "") { name = tok[t]; break }
            if (name in game) report(name, "a prototype")
        }
        FILENAME == SYMS { game[$1] = 1; next }
        FNR == 1 { in_block = 0; depth = 0; stmt = ""; stmt_line = 0; pp = 0 }
        {
            line = $0
            if (pp || line ~ /^[ \t]*#/) { pp = (line ~ /\\$/); next }
            out = ""; i = 1; n = length(line)
            while (i <= n) {
                c = substr(line, i, 1); d = substr(line, i, 2)
                if (in_block) { if (d == "*/") { in_block = 0; i += 2 } else i++; continue }
                if (d == "/*") { in_block = 1; i += 2; continue }
                if (d == "//") break
                if (c == "\"" || c == "\047") {
                    q = c; i++
                    while (i <= n) { c = substr(line, i, 1); if (c == "\\") { i += 2; continue } i++; if (c == q) break }
                    out = out " "; continue
                }
                out = out c; i++
            }
            for (i = 1; i <= length(out); i++) {
                c = substr(out, i, 1)
                if (c == "{") { if (depth == 0) stmt = ""; depth++; continue }
                if (c == "}") { if (depth > 0) depth--; continue }
                if (depth > 0) continue
                if (c == ";") { check(stmt); stmt = ""; continue }
                if (stmt ~ /^[ \t]*$/ && c !~ /[ \t]/) stmt_line = FNR
                stmt = stmt c
            }
            if (depth == 0) stmt = stmt " "
        }' "$syms" "${files[@]}")" || { echo "check_boundary: awk failed"; return 1; }
    if [ -n "$hits" ]; then
        echo "check_boundary: engine code declares the game's symbols:"
        printf '%s\n' "$hits" | report "$tree"
        return 1
    fi
    return 0
}

run_checks() {
    local tree="$1" dir="$2" symfile="$3" status=0 tmp=""
    check_includes "$tree" || status=1
    if [ -n "$dir" ] || [ -n "$symfile" ]; then
        if [ -z "$symfile" ]; then
            tmp="$(mktemp)"
            if ! game_symbols "$dir" "$tmp"; then rm -f "$tmp"; return 1; fi
            symfile="$tmp"
        fi
        if [ -n "$dir" ]; then check_objects "$tree" "$dir" "$symfile" || status=1; fi
        check_declarations "$tree" "$symfile" || status=1
        if [ -n "$tmp" ]; then rm -f "$tmp"; fi
    fi
    return $status
}

if [ $selftest -eq 1 ]; then
    base="$(mktemp -d)"
    trap 'rm -rf "$base"' EXIT
    t="$base/a tree with spaces"            # paths with spaces must work (S3)
    mkdir -p "$t/src/ui" "$t/src/render" "$t/src/$GAME_DIR" "$t/bin" \
             "$t/build/ui" "$t/build/render" "$t/build/$GAME_DIR"
    # A stand-in nm: "-g --defined-only objs..." lists <obj>.def, "-u obj" lists <obj>.undef
    cat > "$t/bin/nm" <<'EOF'
#!/usr/bin/env bash
if [ "$1" = "-u" ]; then [ -f "$2.undef" ] && sed 's/^/         U /' "$2.undef"; exit 0; fi
shift 2
for f in "$@"; do [ -f "$f.def" ] && sed 's/^/00000000 T /' "$f.def"; done
exit 0
EOF
    printf '#!/usr/bin/env bash\nexit 2\n' > "$t/bin/broken"
    chmod +x "$t/bin/nm" "$t/bin/broken"
    touch "$t/build/${GAME_MAIN%.c}.o" "$t/build/$GAME_DIR/game.o" "$t/build/ui/clean.o" "$t/build/render/lod.o"
    printf 'start_menu\nlevel\n' > "$t/build/${GAME_MAIN%.c}.o.def"
    printf 'game_menu_bench\ngame_menu_init\n' > "$t/build/$GAME_DIR/game.o.def"
    printf 'menu_init\n' > "$t/build/ui/clean.o.undef"
    sel_build="$t/build"
    expect() {   # expect <pass|fail> <what>
        if NM="$t/bin/nm" run_checks "$t" "$sel_build" "" >/dev/null; then got=pass; else got=fail; fi
        [ "$got" = "$1" ] || { echo "check_boundary selftest: $2: expected $1, got $got"; exit 1; }
    }
    cat > "$t/src/ui/clean.c" <<'EOF'
#include "menu.h"
#include "../input/action.h"
// start_menu in a comment is fine, /* and game_menu_bench here */ too
static const char *s = "start_menu in a string";
int menu_count(void) { return 1; }
EOF
    cat > "$t/src/render/lod.c" <<'EOF'
// A member and a local named like a game global: uses, rule 2's business
typedef struct { int level; } Lod;
int lod_level(const Lod *lod) { int level = lod->level; return level; }
EOF
    cat > "$t/src/$GAME_DIR/game.c" <<'EOF'
#include "../ui/menu.h"
Menu start_menu;
EOF
    expect pass "a clean tree"
    printf '#include "../%s/game_settings.h"\n' "$GAME_DIR" > "$t/src/ui/bad.c"
    expect fail "an include of $GAME_DIR/"
    printf '  #  include <%s/demo.h>\n' "$GAME_DIR" > "$t/src/ui/bad.c"
    expect fail "an include of $GAME_DIR/ with spaces"
    printf '#include "../%s.h"\n' "${GAME_MAIN%.c}" > "$t/src/ui/bad.c"
    expect fail "an include of the game's main header"
    printf '#include "../../%s/minimal/minimal.h"\n' "$GAME_ROOTS" > "$t/src/ui/bad.c"
    expect fail "an include of a game in a directory of its own ($GAME_ROOTS/)"
    printf '#include "examples_of_use.h"\n' > "$t/src/ui/bad.c"
    expect pass "a header whose name only starts like $GAME_ROOTS"
    rm "$t/src/ui/bad.c"
    printf 'extern Menu start_menu;\n' > "$t/src/render/bad.h"
    expect fail "an extern of main.c's global"
    printf 'void game_menu_init(\n    Menu *menu);\n' > "$t/src/render/bad.h"
    expect fail "a prototype of a game function over two lines"
    printf '/* extern Menu start_menu;\n   still a comment */ int x;\n' > "$t/src/render/bad.h"
    expect pass "a declaration in a block comment"
    printf '#define USE_IT extern Menu start_menu\n' > "$t/src/render/bad.h"
    expect pass "a macro (preprocessor lines are not read)"
    rm "$t/src/render/bad.h"
    printf 'game_menu_bench\n' > "$t/build/render/lod.o.undef"
    expect fail "an engine object that uses a game symbol (rule 2)"
    rm "$t/build/render/lod.o.undef"
    expect pass "the tree clean again"
    # A game outside src/ (make GAME=<dir>): its objects anywhere under
    # <build>/game/, the engine's beside them as usual
    mkdir -p "$t/build-game/game/sub" "$t/build-game/ui"
    touch "$t/build-game/game/main.o" "$t/build-game/game/sub/scene.o" "$t/build-game/ui/clean.o"
    printf 'my_scene_get\n' > "$t/build-game/game/sub/scene.o.def"
    sel_build="$t/build-game"
    game_objects_dir=game
    expect pass "a game outside src/, clean"
    printf 'my_scene_get\n' > "$t/build-game/ui/clean.o.undef"
    expect fail "an engine object that uses a symbol of a game outside src/"
    rm "$t/build-game/ui/clean.o.undef"
    game_objects_dir=""
    expect fail "a game outside src/ checked without --game-objects (no game objects)"
    sel_build="$t/build"
    if NM="$t/bin/broken" run_checks "$t" "$t/build" "" >/dev/null; then
        echo "check_boundary selftest: a failing nm passed"; exit 1
    fi
    echo "check_boundary selftest OK"
    exit 0
fi

case "$build" in
    ""|/*) ;;
    *)     build="$root/$build" ;;
esac
if run_checks "$root" "$build" "$symbols_file"; then
    echo "check_boundary: OK (engine directories: $(engine_dirs "$root" | tr '\n' ' ' | sed 's/ $//')${build:+; objects of ${build#"$root/"}}${game_objects_dir:+, game objects in $game_objects_dir/})"
else
    echo "::error::the engine includes, uses or declares the game's code (tools/check_boundary.sh, docs/INDEX.md)"
    exit 1
fi

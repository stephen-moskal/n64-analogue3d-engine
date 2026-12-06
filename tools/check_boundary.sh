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
#      use is rule 2's, so a member or local of the same name is fine);
#   4. names one of the game's asset files: a string literal (comments do not
#      count) that is a rom:/ path ending in one of ASSET_EXTS, the kinds of
#      file a game ships (Wave 5 WC7: the cube faces' paths were in
#      texture.c). A directory or a prefix ("rom:/meshes", "rom:/") is fine.
#      Fonts (.font64) are not in the list: the engine ships its own UI fonts
#      and names their default paths (src/ui/text.c), and a font path cannot
#      be told apart from a game's by its name.
#   5. includes one of Tiny3D's headers (<t3d/...>) outside src/MODEL_DIR/, or
#      inside it anywhere but its wrapper (T3D_WRAPPER): Tiny3D is optional
#      and the Makefile gives its include path to the module and the game
#      only (Phase 4 T1, docs/RENDER_PATHS.md);
#   6. outside src/MODEL_DIR/, includes one of the module's headers or names
#      one of the identifiers its headers declare (model_*, MODEL_*, Model*)
#      anywhere but where ENGINE_T3D's value is tested true: the branch of
#      `#if ENGINE_T3D` (also `== 1`, `!= 0`, or `&&` with other terms) or the
#      `#else` of `#if !ENGINE_T3D` (`== 0`, `!= 1`). The module is compiled
#      only when Tiny3D is on, and the Makefile defines ENGINE_T3D in every
#      build (0 or 1), so `#ifdef ENGINE_T3D`, `defined(ENGINE_T3D)` alone,
#      `#ifndef`'s `#else` and any condition with `||` guard nothing.
#      Comments and strings do not count.
#
#   tools/check_boundary.sh                  rules 1 and 4-6 (CI: the Tools group)
#   tools/check_boundary.sh build/debug      rules 1-6 (2 and 3 read that build's objects)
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
# What it cannot see: game data written into an engine file as other
# literals (a label compared as a string, a path built from pieces, a count
# that fits only this game), and assumptions about the game's content; see
# docs/INDEX.md for the ones still open.
set -euo pipefail

# Where the games live: a game laid out differently changes these
GAME_DIR="scenes"        # src/scenes/: the game's code
GAME_MAIN="main.c"       # src/main.c: the game's main(); its object is main.o
GAME_ROOTS="examples"     # games in directories of their own (make GAME=<dir>): no engine file includes them
# Rule 4: the extensions of the files a game ships under rom:/ (sprites,
# meshes, sprite sheets, dialog banks, sounds, tracker music, Tiny3D models)
ASSET_EXTS="sprite|mesh|anim|dlg|wav64|xm64|ym64|t3dm|lpb|hf"
# Rules 5 and 6: the engine's Tiny3D module and its one file that includes
# Tiny3D's headers (relative to src/)
MODEL_DIR="model"
T3D_WRAPPER="model/model_t3d.h"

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
        -h|--help)      sed -n '2,52p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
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

# Rule 4: string literals that are rom:/ paths of the game's asset files
# (comments removed; preprocessor lines are read, so a #define counts)
check_asset_paths() {
    local tree="$1" files=() hits
    mapfile -d '' files < <(engine_sources "$tree")
    hits="$(awk -v EXTS="$ASSET_EXTS" '
        FNR == 1 { in_block = 0 }
        {
            line = $0; i = 1; n = length(line)
            while (i <= n) {
                c = substr(line, i, 1); d = substr(line, i, 2)
                if (in_block) { if (d == "*/") { in_block = 0; i += 2 } else i++; continue }
                if (d == "/*") { in_block = 1; i += 2; continue }
                if (d == "//") break
                if (c == "\047") {
                    i++
                    while (i <= n) { c = substr(line, i, 1); if (c == "\\") { i += 2; continue } i++; if (c == "\047") break }
                    continue
                }
                if (c == "\"") {
                    s = ""; i++
                    while (i <= n) {
                        c = substr(line, i, 1)
                        if (c == "\\") { s = s substr(line, i, 2); i += 2; continue }
                        i++
                        if (c == "\"") break
                        s = s c
                    }
                    if (s ~ ("^rom:/.*[.](" EXTS ")$")) print FILENAME ":" FNR ": \"" s "\""
                    continue
                }
                i++
            }
        }' "${files[@]}")" || { echo "check_boundary: awk failed"; return 1; }
    if [ -n "$hits" ]; then
        echo "check_boundary: engine files name the game's asset files (the game passes them in):"
        printf '%s\n' "$hits" | report "$tree"
        return 1
    fi
    return 0
}

# Rule 5: Tiny3D's headers, outside the module or outside its wrapper
check_t3d_includes() {
    local tree="$1" files=() hits rc=0 f rel out=""
    mapfile -d '' files < <(engine_sources "$tree")
    for f in "${files[@]}"; do
        rel="${f#"$tree/src/"}"
        [ "$rel" = "$T3D_WRAPPER" ] && continue
        hits="$(grep -nHE '^[[:space:]]*#[[:space:]]*include[[:space:]]*[<"]t3d/' "$f")" || rc=$?
        [ $rc -le 1 ] || { echo "check_boundary: grep failed ($rc)"; return 1; }
        rc=0
        [ -n "$hits" ] && out="$out$hits"$'\n'
    done
    if [ -n "$out" ]; then
        echo "check_boundary: Tiny3D's headers included outside src/$T3D_WRAPPER (include it, or model/model.h, in src/$MODEL_DIR/ or a game):"
        printf '%s' "$out" | report "$tree"
        return 1
    fi
    return 0
}

# Rule 6: the module's headers and identifiers outside `#if ENGINE_T3D`
# (comments and strings removed; the identifiers are those its headers name)
check_model_refs() {
    local tree="$1" files=() others=() f hits ids
    [ -d "$tree/src/$MODEL_DIR" ] || return 0
    mapfile -d '' files < <(engine_sources "$tree")
    for f in "${files[@]}"; do
        case "${f#"$tree/src/"}" in "$MODEL_DIR"/*) ;; *) others+=("$f") ;; esac
    done
    [ ${#others[@]} -gt 0 ] || return 0
    ids="$(find "$tree/src/$MODEL_DIR" -maxdepth 1 -name '*.h' -print0 | xargs -0 cat | \
           sed -e 's://.*$::' | grep -oE '\b(model_[a-z0-9_]+|MODEL_[A-Z0-9_]+|Model[A-Z][A-Za-z0-9_]*)\b' | sort -u | tr '\n' ' ')"
    hits="$(awk -v IDS="$ids" -v MODDIR="$MODEL_DIR" '
        BEGIN { n = split(IDS, l, " "); for (i = 1; i <= n; i++) if (l[i] != "") id[l[i]] = 1 }
        function guarded(   i) { for (i = 1; i <= depth; i++) if ((kind[i] == "pos" && !inelse[i]) || (kind[i] == "neg" && inelse[i])) return 1; return 0 }
        # What an #if or #elif condition says about ENGINE_T3D, which every
        # build defines (0 or 1): "pos" when its branch needs it 1, "neg" when
        # its #else does, "none" otherwise (defined() is always true, and a
        # condition with || needs neither)
        function kind_of(cond,   c) {
            c = cond
            sub(/^(el)?if[ \t]*/, "", c)
            if (c ~ /\|\|/) return "none"
            gsub(/defined[ \t]*\([ \t]*ENGINE_T3D[ \t]*\)/, "1", c)
            gsub(/defined[ \t]+ENGINE_T3D/, "1", c)
            if (c !~ /ENGINE_T3D/) return "none"
            if (c ~ /![ \t]*\(?[ \t]*ENGINE_T3D/ || c ~ /ENGINE_T3D[ \t]*(==[ \t]*0|!=[ \t]*1)/)
                return (c ~ /&&/) ? "none" : "neg"
            return "pos"
        }
        FNR == 1 { in_block = 0; depth = 0; pp = 0 }
        {
            line = $0
            # A preprocessor line: conditionals move the stack, includes are checked
            if (!pp && line ~ /^[ \t]*#/) {
                d = line; sub(/^[ \t]*#[ \t]*/, "", d)
                if (d ~ /^ifn?def[ \t]/)     { depth++; kind[depth] = "none"; inelse[depth] = 0 }
                else if (d ~ /^if[ \t(!]/)   { depth++; kind[depth] = kind_of(d); inelse[depth] = 0 }
                else if (d ~ /^elif/ && depth) { kind[depth] = kind_of(d); inelse[depth] = 0 }
                else if (d ~ /^else/ && depth) { inelse[depth] = !inelse[depth] }
                else if (d ~ /^endif/ && depth) { depth-- }
                else if (d ~ ("^include[ \t]*[<\"]([^\">]*/)?" MODDIR "/") && !guarded())
                    print FILENAME ":" FNR ": includes the module outside #if ENGINE_T3D"
                pp = (line ~ /\\$/)
                next
            }
            if (pp) { pp = (line ~ /\\$/); next }
            # Code: comments and strings out, then the identifiers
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
            if (guarded()) next
            k = split(out, tok, /[^A-Za-z0-9_]+/)
            for (t = 1; t <= k; t++) if (tok[t] in id) { print FILENAME ":" FNR ": " tok[t] " outside #if ENGINE_T3D"; break }
        }' "${others[@]}")" || { echo "check_boundary: awk failed"; return 1; }
    if [ -n "$hits" ]; then
        echo "check_boundary: engine files use the Tiny3D module (src/$MODEL_DIR/, compiled only with Tiny3D) outside #if ENGINE_T3D:"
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
    check_asset_paths "$tree" || status=1
    check_t3d_includes "$tree" || status=1
    check_model_refs "$tree" || status=1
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
    cat > "$t/src/render/tex.c" <<'EOF'
static const char *face = "rom:/face_top.sprite";
EOF
    expect fail "a game asset's path in a string (rule 4)"
    cat > "$t/src/render/tex.c" <<'EOF'
#define CRATE_MESH "rom:/meshes/crate.mesh"
EOF
    expect fail "a game asset's path in a #define (rule 4)"
    cat > "$t/src/render/tex.c" <<'EOF'
static const char *song = "rom:/music/theme.xm64";
EOF
    expect fail "a game's tracker music in a string (rule 4)"
    cat > "$t/src/render/tex.c" <<'EOF'
// loads "rom:/face_top.sprite" for the cube
/* or "rom:/audio/a.wav64" */ static const char *dir = "rom:/meshes", *pre = "rom:/", *suf = ".sprite";
static const char *font = "rom:/fonts/ui.font64", *q = "say \"rom:/x.sprite\"";
static const char c = '"';
EOF
    expect pass "asset paths in comments; a directory, a prefix, a font, an escaped quote (rule 4)"
    rm "$t/src/render/tex.c"
    # Rules 5 and 6: the Tiny3D module, its wrapper, and code outside it
    mkdir -p "$t/src/$MODEL_DIR"
    printf '#include <t3d/t3d.h>\n' > "$t/src/$T3D_WRAPPER"
    printf '#include "%s"\ntypedef struct { int n; } ModelStats;\n#define MODEL_FRAME_MATRICES 128\nbool model_pass_begin(void);\n' \
        "$(basename "$T3D_WRAPPER")" > "$t/src/$MODEL_DIR/model.h"
    printf '#include "model.h"\nbool model_pass_begin(void) { return 1; }\n' > "$t/src/$MODEL_DIR/model.c"
    expect pass "the module and its wrapper"
    printf '#include <t3d/t3dmath.h>\n' > "$t/src/$MODEL_DIR/extra.h"
    expect fail "a second file of the module that includes Tiny3D (rule 5)"
    rm "$t/src/$MODEL_DIR/extra.h"
    printf '#if ENGINE_T3D\n#include <t3d/t3d.h>\n#endif\n' > "$t/src/render/bad.c"
    expect fail "Tiny3D included by another engine directory, even under ENGINE_T3D (rule 5)"
    printf '#include "../%s/model.h"\n' "$MODEL_DIR" > "$t/src/render/bad.c"
    expect fail "the module included outside #if ENGINE_T3D (rule 6)"
    printf 'void f(void) {\n    model_pass_begin();\n}\n' > "$t/src/render/bad.c"
    expect fail "a module function called outside #if ENGINE_T3D (rule 6)"
    printf 'static int n = MODEL_FRAME_MATRICES;\n' > "$t/src/render/bad.c"
    expect fail "a module limit outside #if ENGINE_T3D (rule 6)"
    printf '#if !ENGINE_T3D\nstatic int n;\n#else\nstatic int n = MODEL_FRAME_MATRICES;\n#endif\n' > "$t/src/render/bad.c"
    expect pass "a module limit in the #else of #if !ENGINE_T3D (rule 6)"
    cat > "$t/src/render/bad.c" <<'EOF'
#include "../model/model_none.h"
#if defined(ENGINE_T3D) && ENGINE_T3D
#include "../model/model.h"
#if ENGINE_DEBUG
static ModelStats s;            // nested in another #if
#endif
void f(void) { model_pass_begin(); }
#else
// model_pass_begin() in a comment, "model_pass_begin" in a string
static void model_point(void) {}  /* a name of its own: not the module's */
#endif
EOF
    expect fail "an include of the module before the #if (rule 6)"
    tail -n +2 "$t/src/render/bad.c" > "$t/bad.tmp" && mv "$t/bad.tmp" "$t/src/render/bad.c"
    expect pass "the module under #if ENGINE_T3D, nested #if, comments, strings, a name of its own (rule 6)"
    printf '#if ENGINE_T3D\nvoid f(void) { model_pass_begin(); }\n#endif\nvoid g(void) { model_pass_begin(); }\n' \
        > "$t/src/render/bad.c"
    expect fail "a module call after the #endif (rule 6)"
    printf '#ifdef ENGINE_T3D\nvoid f(void) { model_pass_begin(); }\n#endif\n' > "$t/src/render/bad.c"
    expect fail "#ifdef ENGINE_T3D, true in every build, guards nothing (rule 6)"
    printf '#if defined(ENGINE_T3D)\nvoid f(void) { model_pass_begin(); }\n#endif\n' > "$t/src/render/bad.c"
    expect fail "defined(ENGINE_T3D) alone guards nothing (rule 6)"
    printf '#ifndef ENGINE_T3D\nstatic int n;\n#else\nvoid f(void) { model_pass_begin(); }\n#endif\n' > "$t/src/render/bad.c"
    expect fail "the #else of #ifndef ENGINE_T3D guards nothing (rule 6)"
    printf '#if ENGINE_T3D || ENGINE_DEBUG\nvoid f(void) { model_pass_begin(); }\n#endif\n' > "$t/src/render/bad.c"
    expect fail "a condition with || guards nothing (rule 6)"
    printf '#if ENGINE_DEBUG && ENGINE_T3D == 1\nvoid f(void) { model_pass_begin(); }\n#elif ENGINE_T3D\nstatic ModelStats s;\n#endif\n' \
        > "$t/src/render/bad.c"
    expect pass "&& with a value test, and an #elif that tests it (rule 6)"
    printf '#if !ENGINE_T3D && ENGINE_DEBUG\nstatic int n;\n#else\nvoid f(void) { model_pass_begin(); }\n#endif\n' \
        > "$t/src/render/bad.c"
    expect fail "the #else of a negation with && guards nothing (rule 6)"
    printf '#if ENGINE_T3D == 0\nstatic int n;\n#else\nvoid f(void) { model_pass_begin(); }\n#endif\n' > "$t/src/render/bad.c"
    expect pass "the #else of ENGINE_T3D == 0 (rule 6)"
    rm -r "$t/src/render/bad.c" "$t/src/$MODEL_DIR"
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
    echo "::error::the engine includes, uses or declares the game's code, or names its assets (tools/check_boundary.sh, docs/INDEX.md)"
    exit 1
fi

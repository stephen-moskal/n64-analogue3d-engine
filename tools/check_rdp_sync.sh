#!/bin/bash
# D48: a SYNC_FULL inside a frame must be followed by engine_rdp_settle()
# (src/engine/engine.h), or the RDP can stop for good on the console. Two
# checks, run by tools/ci_build.sh:
#
#   1. No code in src/ or examples/ calls rdpq_detach(), rdpq_fence() or
#      rdpq_sync_full() itself. The engine's wrappers do: engine_detach() for a
#      nested render target, engine_clear_z() for the frame's Z clear; after
#      any other SYNC_FULL, engine_rdp_settle(). A file that must call one of
#      the three goes into ALLOW below with the reason.
#      (rdpq_detach_show(), the frame's end, is the engine's and is safe: the
#      next frame's first SYNC_FULL waits for its acknowledgement.)
#   2. The number engine_rdp_settle() uses for libdragon's internal command
#      RSPQ_CMD_TEST_WRITE_STATUS is the one in libdragon's command table
#      (libdragon/include/rsp_queue.inc): it is not in a public header, so a
#      libdragon upgrade could move it without a compile error.
#
# Usage: bash tools/check_rdp_sync.sh [--selftest]
set -u
cd "$(dirname "$0")/.."

# file:reason, one per line
ALLOW="src/engine/engine.h:the wrappers themselves"

PATTERN='(^|[^A-Za-z0-9_])(rdpq_detach|rdpq_fence|rdpq_sync_full)[[:space:]]*\('

# Prints the lines of stdin ("file:line:text", as grep -n prints them) that
# call one of the three outside a comment
calls() {
    grep -E "$PATTERN" | grep -v -E '^[^:]*:[0-9]+:[[:space:]]*(//|\*|/\*)' \
        | sed -E 's|//.*$||' | grep -E "$PATTERN"
}

if [ "${1:-}" = "--selftest" ]; then
    fail=0
    t() {  # t <expected count> <line>
        n=$(printf '%s\n' "$2" | calls | wc -l)
        if [ "$n" -ne "$1" ]; then echo "check_rdp_sync selftest: expected $1, got $n: $2"; fail=1; fi
    }
    t 1 'src/a.c:10:    rdpq_detach();'
    t 1 'src/a.c:10:    if (x) rdpq_fence();'
    t 1 'src/a.c:10:    rdpq_sync_full(NULL, NULL);'
    t 0 'src/a.c:10:    rdpq_detach_show();'
    t 0 'src/a.c:10:    engine_detach();            // rdpq_detach() and the wait'
    t 0 'src/a.c:10:// restored by rdpq_detach(), the scissor is not'
    t 0 'src/a.c:10: * rdpq_fence() waits for the RDP'
    t 0 'src/a.c:10:    my_rdpq_detach();'
    [ "$fail" -eq 0 ] && echo "check_rdp_sync selftest: ok"
    exit "$fail"
fi

status=0

# 1. bare calls
found=$(grep -rn -E "$PATTERN" src examples --include='*.c' --include='*.h' 2>/dev/null | calls)
while IFS= read -r line; do
    [ -z "$line" ] && continue
    file=${line%%:*}
    if printf '%s\n' "$ALLOW" | grep -q "^$file:"; then continue; fi
    echo "check_rdp_sync: $line"
    status=1
done <<EOF
$found
EOF
if [ "$status" -ne 0 ]; then
    echo "check_rdp_sync: a SYNC_FULL inside a frame needs engine_rdp_settle() after it (D48)."
    echo "  Use engine_detach() for a nested render target and engine_clear_z() for the Z clear;"
    echo "  a file that must call libdragon's function goes into ALLOW in tools/check_rdp_sync.sh."
fi

# 2. the internal command's number
table=libdragon/include/rsp_queue.inc
# A worktree has no libdragon/ checkout (tools/wt.sh builds it against the
# installed library): there the installed header is the one the build uses
[ -f "$table" ] || table="${N64_INST:-/n64_toolchain}/mips64-elf/include/rsp_queue.inc"
want=$(sed -n 's/^#define ENGINE_RSPQ_CMD_TEST_WRITE_STATUS[[:space:]]*\(0x[0-9A-Fa-f]*\).*/\1/p' src/engine/engine.h)
have=$(awk '/^RSPQ_INTERNAL_COMMAND_TABLE:/ {on=1; n=0; next}
            on && /^RSPQ_DefineCommand/ { if ($2 ~ /^RSPQCmd_TestWriteStatus,/) { printf "0x%02x", n; exit } n++ }' "$table")
if [ -z "$want" ] || [ -z "$have" ]; then
    echo "check_rdp_sync: cannot read the command number (engine.h: '$want', $table: '$have')"
    status=1
elif [ $((want)) -ne $((have)) ]; then
    echo "check_rdp_sync: ENGINE_RSPQ_CMD_TEST_WRITE_STATUS is $want, libdragon's table says $have ($table)"
    status=1
fi

[ "$status" -eq 0 ] && echo "check_rdp_sync: ok (no bare SYNC_FULL call; TEST_WRITE_STATUS = $have)"
exit "$status"

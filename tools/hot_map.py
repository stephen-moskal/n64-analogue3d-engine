#!/usr/bin/env python3
"""Map of the pinned render path of an ELF: the hot-text block and the pinned
data groups (src/engine/hot_text.ld, hot_data.ld; docs/HARDWARE.md).

    libdragon exec python3 tools/hot_map.py build/debug/engine-debug.elf
    libdragon exec python3 tools/hot_map.py new.elf --diff base.elf

Text lines are "T <offset in the block> <size> <name>" ("W" for the warm
block, "M" for the model block's fixed part, "N" for its marked part in the
tail, whose offsets count from that part's start), data lines
"D <group colour> <offset in the group> <size> <name>": no absolute addresses,
so two builds whose maps are equal have the same hot layout whatever else moved.
A stage whose map equals its base's is "hot-neutral"; any difference makes it
"hot-changing" and it needs the golden RDP check and a LAYOUT_PAD=448 run
(docs/WORKFLOW.md, parallel work). --icache adds each function's I-cache index
range. --diff prints only the lines that differ and exits 1 when any does.
"""
import argparse
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hot_data   # noqa: E402  (GROUPS: the pinned data groups and their colours)
import hot_text   # noqa: E402  (tool lookup)

ICACHE_MASK = 0x3FFF


def symbols(elf):
    nm = hot_text.tool("mips64-elf-nm")
    if not nm:
        raise RuntimeError("mips64-elf-nm not found (run inside the libdragon container)")
    out = subprocess.run([nm, "-n", "-S", elf], check=True, capture_output=True, text=True).stdout
    sized, marks = [], {}
    for line in out.splitlines():
        p = line.split()
        if len(p) == 4:
            sized.append((int(p[0], 16), int(p[1], 16), p[2], p[3]))
        elif len(p) == 3:
            marks[p[2]] = int(p[0], 16)
    return sized, marks


def hot_map(elf, icache=False):
    sized, marks = symbols(elf)
    lines = []
    lo, hi = marks["__engine_hot_start"], marks["__engine_hot_end"]
    for addr, size, kind, name in sized:
        if kind in "tT" and lo <= addr < hi:
            extra = ""
            if icache:
                extra = f"  icache {addr & ICACHE_MASK:#06x}..{(addr + size - 1) & ICACHE_MASK:#06x}"
            lines.append(f"T {addr - lo:6d} {size:5d} {name}{extra}")
    lines.append(f"T block {hi - lo} bytes")
    # The warm block after it (hot_text.ld): fixed I-cache colours too, so a
    # change there is a change of the pinned layout
    if "__engine_warm_start" in marks and "__engine_warm_end" in marks:
        wlo, whi = marks["__engine_warm_start"], marks["__engine_warm_end"]
        for addr, size, kind, name in sized:
            if kind in "tT" and wlo <= addr < whi:
                lines.append(f"W {addr - lo:6d} {size:5d} {name}")
        lines.append(f"W block {whi - wlo} bytes at {wlo - lo}")
    # The model block (Phase 4 T5a): its fixed part after the warm block, in
    # every build, and the marked part in the tail of a build that links the
    # Tiny3D module (N lines: a build without the module has none, and
    # tools/layout_twin.py leaves them out when it compares such twins)
    if all(m in marks for m in hot_text.MODEL_MARKS):
        flo, fhi, hlo, hhi = (marks[m] for m in hot_text.MODEL_MARKS)
        for addr, size, kind, name in sized:
            if kind in "tT" and flo <= addr < fhi:
                lines.append(f"M {addr - lo:6d} {size:5d} {name}")
        lines.append(f"M block {fhi - flo} bytes at {flo - lo}")
        # The choosing loops, before the marked part, on the fixed part's colours
        if all(m in marks for m in hot_text.MODEL_SELECT_MARKS):
            slo, shi = (marks[m] for m in hot_text.MODEL_SELECT_MARKS)
            for addr, size, kind, name in sized:
                if kind in "tT" and slo <= addr < shi:
                    lines.append(f"N select {addr - slo:6d} {size:5d} {name}")
        for addr, size, kind, name in sized:
            if kind in "tT" and hlo <= addr < hhi:
                lines.append(f"N {addr - hlo:6d} {size:5d} {name}")
        if hhi > hlo:
            lines.append(f"N block {hhi - hlo} bytes, {(hlo - fhi) & ICACHE_MASK} bytes of colour after the M block")
    for start, end, colour, _names in hot_data.GROUPS:
        if start not in marks or end not in marks:
            lines.append(f"D {colour:#06x} group {start} missing")
            continue
        glo, ghi = marks[start], marks[end]
        colour = hot_data.colour(glo)       # where the group really is, not where GROUPS wants it
        if not _names:
            lines.append(f"D {colour:#06x} group {start}")     # unnamed data: its size moves with any constant
        for addr, size, kind, name in sized:
            if kind in hot_data.DATA_TYPES and glo <= addr < ghi:
                lines.append(f"D {colour:#06x} {addr - glo:6d} {size:5d} {name}")
    for mark, _want in hot_data.ANCHORS:        # anchored data (D47): where it is, not where it should be
        if mark in marks:
            lines.append(f"A {hot_data.colour(marks[mark]):#06x} {mark}")
    return lines


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("elf")
    ap.add_argument("--diff", metavar="BASE_ELF", help="print only the lines that differ from this ELF's map")
    ap.add_argument("--icache", action="store_true", help="add I-cache index ranges (absolute placement)")
    args = ap.parse_args()
    try:
        new = hot_map(args.elf, args.icache)
        if not args.diff:
            print("\n".join(new))
            return 0
        base = hot_map(args.diff, args.icache)
    except (OSError, RuntimeError, KeyError, subprocess.CalledProcessError) as e:
        print(f"error: {e}", file=sys.stderr)
        return 2
    gone = [l for l in base if l not in set(new)]
    added = [l for l in new if l not in set(base)]
    for l in gone:
        print("- " + l)
    for l in added:
        print("+ " + l)
    print(f"hot map: {'identical (hot-neutral)' if not (gone or added) else f'{len(gone)} lines removed, {len(added)} added (hot-changing)'}")
    return 1 if (gone or added) else 0


if __name__ == "__main__":
    sys.exit(main())

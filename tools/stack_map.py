#!/usr/bin/env python3
"""Stack frames of a render phase and the D-cache colours they occupy, from
the same model tools/hot_data.py checks with (frame sizes read from each
function's prologue; the stack top calibrated on the Analogue 3D).

    libdragon exec python3 tools/stack_map.py build/debug-bench/engine-debug-bench.elf \\
        bench_draw,bench_draw_objects,mesh_draw,rdpq_triangle [--phase mesh]

Prints every function of the phase (frame size, code size, callees inside the
phase), then the call path given, one frame per line with its address range
and colours (address modulo the 8 KB D-cache). Use it to see what a piece of
static or heap data at some colour would evict (docs/HARDWARE.md, D26).
"""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hot_data   # noqa: E402
import hot_text   # noqa: E402


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("elf")
    ap.add_argument("path", help="comma-separated call path below scene_manager_draw")
    ap.add_argument("--phase", default="mesh", choices=sorted(hot_text.PHASES))
    args = ap.parse_args()

    funcs, tmarks = hot_text.read_symbols(args.elf)
    members = hot_text.phase_members(args.elf, funcs, tmarks)[args.phase][0]
    texts = {}

    def frame(f):
        if f not in texts:
            a, s = funcs[f]
            texts[f] = hot_data.disasm(args.elf, a, s)
        return hot_data.frame_size(texts[f])

    upper = sum(frame(f) for f in hot_data.UPPER if f in funcs)
    sp = hot_data.STACK_TOP - hot_data.ENTRY_BYTES - upper
    print(f"caller sp {sp:#x} colour {hot_data.colour(sp):#06x} (below {', '.join(hot_data.UPPER)})")
    for f in sorted(m for m in members if m in funcs):
        a, size = funcs[f]
        callees = sorted(c for c in hot_text.direct_callees(args.elf, a, size) if c in members)
        print(f"{f:30s} frame {frame(f):4d} size {size:5d} -> {', '.join(callees)}")
    print("path:")
    for f in args.path.split(","):
        if f not in funcs:
            print(f"  {f}: not in this ELF")
            return 1
        n = frame(f)
        lo = sp - n
        print(f"  {f:28s} frame {n:4d}  {lo:#x}..{sp:#x}  colours {hot_data.colour(lo):#06x}..{hot_data.colour(sp - 1):#06x}")
        sp = lo
    return 0


if __name__ == "__main__":
    sys.exit(main())

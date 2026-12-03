#!/usr/bin/env python3
"""Split the log of a boot-benchmark playlist (make BENCH=1 BENCH_KIND="ALL UI")
into one CSV per kind, as committed under docs/benchmarks/.

    python3 tools/bench_split.py build/usb-run.log docs/benchmarks/2026-12-02-p3-s9-{kind}-bootbench-debug-a3d.csv

{kind} in the output name becomes each kind's name (all, ui, sky ...). A
kind's file holds the log from the start (the first kind: the boot rows) or
from the kind's BENCH_META row up to its BENCH,END row. Text the ROM did not
print as rows (the cart tool's own lines) is dropped. Prints the files written.
"""
import re
import sys


def main():
    if len(sys.argv) != 3 or "{kind}" not in sys.argv[2]:
        print(__doc__.strip(), file=sys.stderr)
        return 2
    data = open(sys.argv[1], "rb").read()
    text = data.decode("utf-16") if data[:2] in (b"\xff\xfe", b"\xfe\xff") else data.decode("utf-8", "replace")
    lines = [l.rstrip("\r") for l in text.split("\n")]
    lines = [l for l in lines if l and not l.startswith("[Debug]") and "Wrote " not in l]
    metas = [i for i, l in enumerate(lines) if l.startswith("BENCH_META,")]
    if not metas:
        print("no BENCH_META row in the log", file=sys.stderr)
        return 1
    for n, start in enumerate(metas):
        m = re.search(r"benchmark=([a-z0-9_]+)", lines[start])
        kind = m.group(1) if m else f"kind{n}"
        end = next((i for i in range(start, len(lines)) if lines[i].startswith("BENCH,END")), None)
        if end is None:
            print(f"{kind}: no BENCH,END row (run not finished)", file=sys.stderr)
            return 1
        # The boot rows before the first kind belong to it; a BENCH_SETTLE row
        # printed just before a META row too
        first = 0 if n == 0 else start
        out = sys.argv[2].replace("{kind}", kind)
        with open(out, "w", encoding="utf-8", newline="\n") as f:
            f.write("\n".join(lines[first:end + 1]) + "\n")
        print(f"{out}: {end + 1 - first} rows")
    return 0


if __name__ == "__main__":
    sys.exit(main())

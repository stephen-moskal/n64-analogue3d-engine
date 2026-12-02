#!/usr/bin/env python3
"""Per-slot difference of two benchmark captures: every BENCH_PROF column of
every step, new minus baseline, in microseconds. Shows where a CPU change
found by bench_compare.py sits (which stage of mesh_draw, the HUD, the mixer).

    libdragon exec python3 tools/bench_slots.py base.csv new.csv
    libdragon exec python3 tools/bench_slots.py base.csv new.csv objects:16 textures:8

Reads raw USB logs or committed CSVs (UTF-8 or UTF-16, like bench_compare.py).
Steps are named kind:param; with none given, every step both files have is
listed in the baseline's order.
"""
import sys


def read_lines(path):
    data = open(path, "rb").read()
    for enc in ("utf-8-sig", "utf-16"):
        try:
            return data.decode(enc).splitlines()
        except UnicodeError:
            continue
    return data.decode("latin-1").splitlines()


def load(path):
    hdr, rows = None, {}
    for line in read_lines(path):
        f = line.strip().split(",")
        if f[0] == "BENCH_PROF_HDR":
            hdr = f[4:]
        elif f[0] == "BENCH_PROF" and len(f) > 4:
            try:
                rows[(f[1], f[3])] = [float(x) for x in f[4:]]
            except ValueError:
                pass
    return hdr, rows


def main():
    if len(sys.argv) < 3 or sys.argv[1] in ("-h", "--help"):
        print(__doc__)
        return 2
    hdr, base = load(sys.argv[1])
    hdr2, new = load(sys.argv[2])
    hdr = hdr or hdr2
    if not hdr or not base or not new:
        print("error: no BENCH_PROF rows (the profiler must be on: debug ROM)", file=sys.stderr)
        return 2
    wanted = set(sys.argv[3:])
    print("%-16s" % "step" + "".join("%11s" % s.replace("_us", "")[:10] for s in hdr))
    for key, a in base.items():
        if wanted and f"{key[0]}:{key[1]}" not in wanted:
            continue
        b = new.get(key)
        if b is None:
            continue
        print("%-16s" % f"{key[0]} {key[1]}" + "".join("%11s" % f"{y - x:+.0f}" for x, y in zip(a, b)))
    return 0


if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
"""Build a light-probe set: JSON source -> LPB1 file that light_probe_load() reads.

Usage:
    python3 tools/probe_build.py assets/probes/room.json -o filesystem/probes/room.lpb
    python3 tools/probe_build.py --selftest

Options:
    --header FILE   the engine's limits are read from it (default: src/render/light_probe.h)

The Makefile runs it for every <assets>/probes/*.json. The source is what
tools/blender_bake_light.py --probes writes, or a set written by hand; world
units and the engine's axes (Y up). docs/LIGHTING.md, "Light probes", has the
whole format; in short:

    { "format": "n64probes", "version": 1, "name": "room",
      "kind": "grid",
      "grid": { "origin": [-352, 32, -352], "cell": [64, 64, 64], "count": [12, 3, 12] },
      "probes": [ [0.30, 0.29, 0.40, 0.72, 0.45, 0.29, -0.62, 0.45, 0.64], ... ] }

    { "format": "n64probes", "version": 1, "name": "cave", "kind": "points",
      "points": [ [0, 40, 0], [300, 40, 0] ], "reach": 600,
      "probes": [ {"ambient": [0.2, 0.2, 0.25], "color": [0.9, 0.6, 0.3], "direction": [0, 1, 0]}, ... ] }

A probe is nine numbers (ambient r, g, b, colour r, g, b, direction x, y, z)
or an object with "ambient", "color" and "direction". A grid's probes run x
fastest, then y, then z, from its origin (the minimum corner) in steps of its
cell; loose points stand where "points" says, in the order of "probes", and
each point's light reaches "reach" world units (a sample blends the points
within it, light_probe.h); without "reach", LIGHT_PROBE_REACH_SPACINGS times
the set's widest spacing (the largest distance from a point to its nearest
neighbour). Numbers must fit a float32.
Colours are the values a white surface shows (0..1 black to full), stored in
bytes of 1/LIGHT_PROBE_COLOR_ONE: above 255/LIGHT_PROBE_COLOR_ONE (1.99) they
are clamped, with a warning. A direction is normalised (toward the light);
it may be all zeros only where the colour is black. Keys starting with "_"
are comments. The output is a pure function of the input and is written
whole or not at all.
"""
import argparse
import json
import math
import os
import re
import struct
import sys
import tempfile
import zlib

SOURCE_FORMAT = "n64probes"
SOURCE_VERSION = 1
MAGIC = b"LPB1"
KIND_GRID, KIND_POINTS = 1, 2

NAME_RE = re.compile(r"[A-Za-z0-9_][A-Za-z0-9_-]*")
LIMIT_NAMES = ("LIGHT_PROBE_MAX_SIDE", "LIGHT_PROBE_MAX_PROBES", "LIGHT_PROBE_MAX_POINTS", "LIGHT_PROBE_COLOR_ONE",
               "LIGHT_PROBE_DIR_ONE", "LIGHT_PROBE_RECORD_BYTES", "LIGHT_PROBE_POINT_BYTES",
               "LIGHT_PROBE_HEADER_BYTES", "LIGHT_PROBE_FILE_VERSION", "LIGHT_PROBE_REACH_SPACINGS")
# What LPB1 version 2 can hold: u16 counts, byte colours, signed-byte directions,
# a 9-byte record, a 12-byte point and a 48-byte header (a set of points keeps
# its reach where a grid keeps its cell)
FORMAT_LIMITS = {"LIGHT_PROBE_MAX_SIDE": (1, 0xFFFF), "LIGHT_PROBE_MAX_PROBES": (1, 0xFFFF),
                 "LIGHT_PROBE_MAX_POINTS": (1, 0xFFFF), "LIGHT_PROBE_COLOR_ONE": (1, 255),
                 "LIGHT_PROBE_DIR_ONE": (1, 127), "LIGHT_PROBE_RECORD_BYTES": (9, 9),
                 "LIGHT_PROBE_POINT_BYTES": (12, 12), "LIGHT_PROBE_HEADER_BYTES": (48, 48),
                 "LIGHT_PROBE_FILE_VERSION": (2, 2), "LIGHT_PROBE_REACH_SPACINGS": (1, 1000)}
FLOAT_MAX = 3.4028234663852886e38       # the largest float32: the file's numbers are float32

TOP_KEYS = {"format", "version", "name", "kind", "grid", "points", "reach", "probes", "source"}
GRID_KEYS = {"origin", "cell", "count"}
PROBE_KEYS = {"ambient", "color", "direction"}

TOOL_DIR = os.path.dirname(os.path.abspath(__file__))
DEFAULT_HEADER = os.path.normpath(os.path.join(TOOL_DIR, "..", "src", "render", "light_probe.h"))


class ProbeError(Exception):
    pass


# --- Inputs ---

def read_limits(path):
    """The LIGHT_PROBE_* limits from the engine's header, so they cannot drift."""
    try:
        with open(path, encoding="utf-8") as f:
            text = f.read()
    except OSError as e:
        raise ProbeError("{}: cannot read the engine's probe limits ({})".format(path, e.strerror))
    limits = {}
    for name in LIMIT_NAMES:
        m = re.search(r"^[ \t]*#[ \t]*define[ \t]+" + name + r"[ \t]+(\d+)\b", text, re.M)
        if not m:
            raise ProbeError("{}: no '#define {} <number>' (the limits are read from this header)".format(path, name))
        limits[name] = int(m.group(1))
        lo, hi = FORMAT_LIMITS[name]
        if not lo <= limits[name] <= hi:
            raise ProbeError("{}: {} = {} does not fit LPB1 version 1 ({}..{}): the format needs a new version"
                             .format(path, name, limits[name], lo, hi))
    return limits


def load_json(path):
    """JSON without NaN/Infinity tokens and without duplicate keys."""
    def no_constant(token):
        raise ProbeError("{}: {} is not a JSON number".format(path, token))

    def no_duplicates(pairs):
        obj = {}
        for k, v in pairs:
            if k in obj:
                raise ProbeError("{}: duplicate key '{}'".format(path, k))
            obj[k] = v
        return obj

    with open(path, encoding="utf-8") as f:
        return json.load(f, parse_constant=no_constant, object_pairs_hook=no_duplicates)


def is_number(x):
    """A finite number a float32 holds (JSON allows 1e39; the file's struct.pack would not)."""
    return isinstance(x, (int, float)) and not isinstance(x, bool) and math.isfinite(x) and abs(x) <= FLOAT_MAX


def is_int(x):
    return isinstance(x, int) and not isinstance(x, bool)


def check_keys(obj, allowed, where):
    if not isinstance(obj, dict):
        raise ProbeError("{}: must be an object".format(where))
    unknown = sorted(k for k in set(obj) - allowed if not str(k).startswith("_"))      # "_comment" and the like
    if unknown:
        raise ProbeError("{}: unknown key(s) {} (allowed: {})".format(where, ", ".join(unknown), ", ".join(sorted(allowed))))


def vec3(v, what, where):
    if not (isinstance(v, list) and len(v) == 3 and all(is_number(c) for c in v)):
        raise ProbeError("{}: '{}' must be three finite numbers within a float's range".format(where, what))
    return [float(c) for c in v]


# --- Probes ---

def probe_values(p, where):
    """(ambient, colour, direction) of one probe, nine numbers or an object."""
    if isinstance(p, list):
        if len(p) != 9 or not all(is_number(c) for c in p):
            raise ProbeError("{}: a probe is nine finite numbers within a float's range (ambient rgb, colour rgb, "
                             "direction xyz)".format(where))
        return [float(c) for c in p[0:3]], [float(c) for c in p[3:6]], [float(c) for c in p[6:9]]
    check_keys(p, PROBE_KEYS, where)
    missing = sorted(PROBE_KEYS - set(p))
    if missing:
        raise ProbeError("{}: missing {}".format(where, ", ".join(missing)))
    return vec3(p["ambient"], "ambient", where), vec3(p["color"], "color", where), vec3(p["direction"], "direction", where)


def quantise(ambient, color, direction, where, limits, warnings):
    """The 9-byte record of one probe."""
    one = limits["LIGHT_PROBE_COLOR_ONE"]
    top = 255.0 / one
    rec = bytearray()
    for what, values in (("ambient", ambient), ("color", color)):
        for c in values:
            if c < 0.0:
                raise ProbeError("{}: {} {} is negative".format(where, what, c))
            if c > top + 0.5 / one:
                warnings.append("{}: {} {:.3f} above the stored range (0..{:.2f}): clamped".format(where, what, c, top))
            rec.append(max(0, min(255, int(math.floor(c * one + 0.5)))))
    length = math.sqrt(sum(d * d for d in direction))
    dark = max(color) * one < 0.5
    if length < 1e-6:
        if not dark:
            raise ProbeError("{}: a direction of length 0 with a colour that is not black".format(where))
        direction, length = [0.0, 1.0, 0.0], 1.0
    d_one = limits["LIGHT_PROBE_DIR_ONE"]
    for d in direction:
        q = int(math.floor(d / length * d_one + 0.5))
        rec.append(max(-d_one, min(d_one, q)) & 0xFF)
    return bytes(rec)


def default_reach(points, spacings):
    """How far a point's light reaches when the source does not say: `spacings`
    times the widest spacing of the set (the largest distance from a point to
    the nearest other point at another place), so that every point's window
    reaches its neighbours'; 1 world unit for a single place."""
    widest = 0.0
    for i, p in enumerate(points):
        nearest = None
        for j, q in enumerate(points):
            d = math.sqrt(sum((p[k] - q[k]) ** 2 for k in range(3)))
            if j != i and d > 0.0 and (nearest is None or d < nearest):
                nearest = d
        if nearest is not None and nearest > widest:
            widest = nearest
    return spacings * widest if widest > 0.0 else 1.0


def build(doc, src, limits, warnings=None):
    """The LPB1 bytes of a parsed source document."""
    warnings = warnings if warnings is not None else []
    check_keys(doc, TOP_KEYS, src)
    if doc.get("format") != SOURCE_FORMAT:
        raise ProbeError("{}: 'format' must be \"{}\"".format(src, SOURCE_FORMAT))
    if doc.get("version") != SOURCE_VERSION:
        raise ProbeError("{}: 'version' must be {} (this tool's source version)".format(src, SOURCE_VERSION))
    name = doc.get("name")
    if not (isinstance(name, str) and NAME_RE.fullmatch(name)):
        raise ProbeError("{}: 'name' must be letters, digits, '_' and '-'".format(src))
    kind = doc.get("kind")
    probes = doc.get("probes")
    if not isinstance(probes, list) or not probes:
        raise ProbeError("{}: 'probes' must be a list of at least one probe".format(src))
    origin, cell, count, points = [0.0] * 3, [0.0] * 3, [0, 0, 0], []
    if kind == "grid":
        if "points" in doc or "reach" in doc:
            raise ProbeError("{}: a grid has no 'points' and no 'reach' (its cell is its reach)".format(src))
        grid = doc.get("grid")
        check_keys(grid, GRID_KEYS, src + ": grid")
        origin = vec3(grid.get("origin"), "origin", src + ": grid")
        cell = vec3(grid.get("cell"), "cell", src + ": grid")
        count = grid.get("count")
        if not (isinstance(count, list) and len(count) == 3 and all(is_int(n) for n in count)):
            raise ProbeError("{}: grid: 'count' must be three integers".format(src))
        for a, n in enumerate(count):
            if n < 1:
                raise ProbeError("{}: grid: count {} along {} (at least 1)".format(src, n, "xyz"[a]))
            if n > limits["LIGHT_PROBE_MAX_SIDE"]:
                raise ProbeError("{}: grid: {} probes along {}, above LIGHT_PROBE_MAX_SIDE ({})"
                                 .format(src, n, "xyz"[a], limits["LIGHT_PROBE_MAX_SIDE"]))
            if n > 1 and not cell[a] > 0.0:
                raise ProbeError("{}: grid: the cell along {} must be positive".format(src, "xyz"[a]))
        total = count[0] * count[1] * count[2]
        if total > limits["LIGHT_PROBE_MAX_PROBES"]:
            raise ProbeError("{}: grid: {} probes, above LIGHT_PROBE_MAX_PROBES ({})"
                             .format(src, total, limits["LIGHT_PROBE_MAX_PROBES"]))
        if len(probes) != total:
            raise ProbeError("{}: {} probes for a grid of {} x {} x {} = {}".format(src, len(probes), *count, total))
        kind_byte = KIND_GRID
    elif kind == "points":
        if "grid" in doc:
            raise ProbeError("{}: a set of points has no 'grid'".format(src))
        raw = doc.get("points")
        if not isinstance(raw, list) or not raw:
            raise ProbeError("{}: 'points' must be a list of positions".format(src))
        if len(raw) > limits["LIGHT_PROBE_MAX_POINTS"]:
            raise ProbeError("{}: {} points, above LIGHT_PROBE_MAX_POINTS ({})"
                             .format(src, len(raw), limits["LIGHT_PROBE_MAX_POINTS"]))
        points = [vec3(p, "points[{}]".format(i), src) for i, p in enumerate(raw)]
        if len(probes) != len(points):
            raise ProbeError("{}: {} probes for {} points".format(src, len(probes), len(points)))
        if "reach" in doc:
            reach = doc["reach"]
            if not (is_number(reach) and reach > 0.0):
                raise ProbeError("{}: 'reach' must be a positive number (world units)".format(src))
        else:
            reach = default_reach(points, limits["LIGHT_PROBE_REACH_SPACINGS"])
        cell = [float(reach), 0.0, 0.0]
        kind_byte = KIND_POINTS
    else:
        raise ProbeError("{}: 'kind' must be \"grid\" or \"points\"".format(src))

    body = bytearray()
    for p in points:
        body += struct.pack(">3f", *p)
    for i, p in enumerate(probes):
        where = "{}: probes[{}]".format(src, i)
        a, c, d = probe_values(p, where)
        body += quantise(a, c, d, where, limits, warnings)
    while (limits["LIGHT_PROBE_HEADER_BYTES"] + len(body)) % 4:
        body.append(0)
    header = MAGIC + struct.pack(">HBB3HH3f3fII", limits["LIGHT_PROBE_FILE_VERSION"], kind_byte,
                                 limits["LIGHT_PROBE_RECORD_BYTES"], count[0], count[1], count[2], len(probes),
                                 *origin, *cell, zlib.crc32(bytes(body)) & 0xFFFFFFFF, 0)
    assert len(header) == limits["LIGHT_PROBE_HEADER_BYTES"]
    return bytes(header + body)


def build_file(src, dst, header):
    limits = read_limits(header)
    try:
        doc = load_json(src)
    except json.JSONDecodeError as e:
        raise ProbeError("{}:{}:{}: JSON error: {}".format(src, e.lineno, e.colno, e.msg))
    except OSError as e:
        raise ProbeError("{}: {}".format(src, e.strerror))
    warnings = []
    data = build(doc, src, limits, warnings)
    for w in warnings[:8]:
        print("warning: " + w, file=sys.stderr)
    if len(warnings) > 8:
        print("warning: ... and {} more".format(len(warnings) - 8), file=sys.stderr)
    out_dir = os.path.dirname(os.path.abspath(dst))
    os.makedirs(out_dir, exist_ok=True)
    fd, tmp = tempfile.mkstemp(dir=out_dir, prefix=".probe_build.")
    try:
        with os.fdopen(fd, "wb") as f:
            f.write(data)
        os.replace(tmp, dst)
    except BaseException:
        if os.path.exists(tmp):
            os.unlink(tmp)
        raise
    reach = ",reach={:.1f}".format(struct.unpack(">f", data[28:32])[0]) if doc["kind"] == "points" else ""
    print("PROBES,{},kind={},probes={},bytes={}{}".format(doc["name"], doc["kind"], len(doc["probes"]), len(data), reach))
    return data


# --- Reading back (the self-test, and a check of a built file) ---

def read_lpb1(data, limits):
    """The fields of an LPB1 file, as the engine's loader reads them."""
    if len(data) < 48 or data[:4] != MAGIC:
        raise ProbeError("not an LPB1 file")
    version, kind, rec_bytes, nx, ny, nz, probes = struct.unpack(">HBB3HH", data[4:16])
    origin = struct.unpack(">3f", data[16:28])
    cell = struct.unpack(">3f", data[28:40])
    crc, reserved = struct.unpack(">II", data[40:48])
    if crc != zlib.crc32(data[48:]) & 0xFFFFFFFF:
        raise ProbeError("checksum mismatch")
    at = 48
    points = []
    if kind == KIND_POINTS:
        for i in range(probes):
            points.append(struct.unpack(">3f", data[at:at + 12]))
            at += 12
    one, d_one = limits["LIGHT_PROBE_COLOR_ONE"], limits["LIGHT_PROBE_DIR_ONE"]
    records = []
    for i in range(probes):
        r = data[at:at + rec_bytes]
        at += rec_bytes
        records.append(([b / one for b in r[0:3]], [b / one for b in r[3:6]],
                        [(b - 256 if b > 127 else b) / d_one for b in r[6:9]]))
    return {"version": version, "kind": kind, "count": (nx, ny, nz), "probes": probes, "origin": origin,
            "cell": cell, "points": points, "records": records, "reserved": reserved, "size": len(data)}


def selftest():
    limits = read_limits(DEFAULT_HEADER) if os.path.isfile(DEFAULT_HEADER) else {
        "LIGHT_PROBE_MAX_SIDE": 64, "LIGHT_PROBE_MAX_PROBES": 8192, "LIGHT_PROBE_MAX_POINTS": 256,
        "LIGHT_PROBE_COLOR_ONE": 128, "LIGHT_PROBE_DIR_ONE": 127, "LIGHT_PROBE_RECORD_BYTES": 9,
        "LIGHT_PROBE_POINT_BYTES": 12, "LIGHT_PROBE_HEADER_BYTES": 48, "LIGHT_PROBE_FILE_VERSION": 2,
        "LIGHT_PROBE_REACH_SPACINGS": 2}

    def grid(count=(2, 1, 3), probes=None, **extra):
        n = count[0] * count[1] * count[2]
        doc = {"format": SOURCE_FORMAT, "version": 1, "name": "t", "kind": "grid",
               "grid": {"origin": [-10, 0, 5], "cell": [20, 4, 8], "count": list(count)},
               "probes": probes if probes is not None else [[0.25, 0.5, 1.0, 1.0, 0.5, 0.0, 0, 1, 0]] * n}
        doc.update(extra)
        return doc

    def fails(doc, text):
        try:
            build(doc, "t.json", limits)
        except ProbeError as e:
            assert text in str(e), (text, str(e))
            return
        raise AssertionError("no error for: " + text)

    # A grid round trip: header, quantisation, order, padding, checksum
    data = build(grid(), "t.json", limits)
    f = read_lpb1(data, limits)
    assert f["kind"] == KIND_GRID and f["count"] == (2, 1, 3) and f["probes"] == 6 and f["version"] == 2
    assert f["origin"] == (-10.0, 0.0, 5.0) and f["cell"] == (20.0, 4.0, 8.0) and f["reserved"] == 0
    assert len(data) == 48 + 56 and len(data) % 4 == 0, len(data)
    a, c, d = f["records"][0]
    assert a == [32 / 128, 64 / 128, 128 / 128] and c == [1.0, 0.5, 0.0] and d == [0.0, 1.0, 0.0], f["records"][0]
    # The same bytes every time
    assert build(grid(), "t.json", limits) == data
    # Objects and arrays alike; directions normalised; a dark probe may have none
    obj = {"ambient": [0.25, 0.5, 1.0], "color": [1.0, 0.5, 0.0], "direction": [0, 3, 0]}
    assert build(grid(count=(1, 1, 1), probes=[obj]), "t.json", limits)[48:57] == data[48:57]
    dark = build(grid(count=(1, 1, 1), probes=[[0.1, 0.1, 0.1, 0, 0, 0, 0, 0, 0]]), "t.json", limits)
    assert read_lpb1(dark, limits)["records"][0][2] == [0.0, 1.0, 0.0]
    diag = read_lpb1(build(grid(count=(1, 1, 1), probes=[[0, 0, 0, 1, 1, 1, 1, 1, 1]]), "t.json", limits), limits)
    assert all(abs(x - 0.5773) < 0.006 for x in diag["records"][0][2]), diag
    # Clamped colours warn
    w = []
    build(grid(count=(1, 1, 1), probes=[[3.0, 0, 0, 0, 0, 0, 0, 1, 0]]), "t.json", limits, w)
    assert w and "clamped" in w[0], w
    # Points: positions first, then the records
    pts = {"format": SOURCE_FORMAT, "version": 1, "name": "p", "kind": "points",
           "points": [[1, 2, 3], [-4, 5.5, 6]], "probes": [obj, [0, 0, 0, 0.5, 0.5, 0.5, 1, 0, 0]]}
    pf = read_lpb1(build(pts, "p.json", limits), limits)
    assert pf["kind"] == KIND_POINTS and pf["count"] == (0, 0, 0) and pf["points"] == [(1, 2, 3), (-4, 5.5, 6)]
    assert pf["size"] == 48 + 24 + 18 + 2 and pf["records"][1][2] == [1.0, 0.0, 0.0], pf
    # Its reach: twice the widest spacing (both points 6.8 apart), or as given
    assert abs(pf["cell"][0] - 2 * 46.25 ** 0.5) < 1e-4 and pf["cell"][1:] == (0.0, 0.0), pf["cell"]
    assert read_lpb1(build(dict(pts, reach=40), "p.json", limits), limits)["cell"] == (40.0, 0.0, 0.0)
    assert abs(default_reach([[0, 0, 0], [0, 0, 0], [3, 4, 0]], 2) - 10.0) < 1e-9     # coincident points skipped
    assert default_reach([[5, 5, 5]], 2) == 1.0 and default_reach([[1, 1, 1]] * 3, 2) == 1.0
    # Refusals
    fails(grid(format="x"), "'format'")
    fails(grid(version=2), "'version'")
    fails(grid(name="a b"), "'name'")
    fails(grid(kind="cloud"), "'kind'")
    fails(grid(count=(2, 1, 2), probes=[[0, 0, 0, 0, 0, 0, 0, 1, 0]] * 6), "6 probes for a grid")
    fails(grid(count=(0, 1, 1), probes=[]), "'probes'")
    fails(grid(count=(65, 1, 1)), "LIGHT_PROBE_MAX_SIDE")
    fails(grid(count=(64, 64, 4)), "LIGHT_PROBE_MAX_PROBES")
    fails(grid(probes=[[0.1] * 8] * 6), "nine finite numbers")
    fails(grid(probes=[[-0.1, 0, 0, 0, 0, 0, 0, 1, 0]] * 6), "negative")
    fails(grid(probes=[[0.1, 0, 0, 1, 0, 0, 0, 0, 0]] * 6), "length 0")
    fails(grid(probes=[{"ambient": [0, 0, 0], "color": [0, 0, 0]}] * 6), "missing direction")
    fails(grid(probes=[dict(obj, glow=1)] * 6), "unknown key")
    fails(grid(extra=1), "unknown key")
    bad_cell = grid()
    bad_cell["grid"]["cell"] = [0, 0, 8]
    fails(bad_cell, "cell along x")
    fails(dict(pts, points=[[0, 0, 0]]), "2 probes for 1 points")
    fails(dict(pts, reach=0), "'reach'")
    fails(dict(pts, reach=-5), "'reach'")
    fails(dict(pts, reach="far"), "'reach'")
    fails(dict(pts, reach=1e39), "'reach'")
    fails(grid(reach=10), "no 'reach'")
    # Numbers a float32 cannot hold are refused where they stand, not at packing
    fails(dict(pts, points=[[1e39, 0, 0], [0, 0, 0]]), "t.json: 'points[0]' must be three finite numbers within")
    big = grid()
    big["grid"]["origin"] = [0, -1e39, 0]
    fails(big, "t.json: grid: 'origin' must be three finite numbers within")
    fails(grid(probes=[[1e39, 0, 0, 0, 0, 0, 0, 1, 0]] * 6), "t.json: probes[0]: a probe is nine finite numbers within")
    fails(dict(pts, points=[[0, 0, 0]] * 257, probes=[obj] * 257), "LIGHT_PROBE_MAX_POINTS")
    fails(dict(pts, grid={}), "no 'grid'")
    # A damaged file is refused by the reader as by the engine
    broken = bytearray(data)
    broken[60] ^= 1
    try:
        read_lpb1(bytes(broken), limits)
        raise AssertionError("damaged file read")
    except ProbeError as e:
        assert "checksum" in str(e)
    print("probe_build selftest OK")


def main(argv):
    parser = argparse.ArgumentParser(prog="probe_build.py", description="JSON light-probe set -> LPB1 (.lpb)")
    parser.add_argument("source", nargs="?", help="<assets>/probes/<name>.json")
    parser.add_argument("-o", dest="output", help="<fs>/probes/<name>.lpb")
    parser.add_argument("--header", default=DEFAULT_HEADER, help="header with the LIGHT_PROBE_* limits")
    parser.add_argument("--selftest", action="store_true", help="run the built-in tests")
    args = parser.parse_args(argv[1:])
    if args.selftest:
        selftest()
        return 0
    if not args.source or not args.output:
        parser.print_usage(sys.stderr)
        return 2
    try:
        build_file(args.source, args.output, args.header)
    except ProbeError as e:
        print("error: {}".format(e), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))

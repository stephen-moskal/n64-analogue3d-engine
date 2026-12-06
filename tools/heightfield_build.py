#!/usr/bin/env python3
"""Build a height field: JSON source -> HFD1 file that heightfield_load() reads.

Usage:
    python3 tools/heightfield_build.py assets/terrain/valley.json -o filesystem/terrain/valley.hf --scale 64
    python3 tools/heightfield_build.py --selftest

Options:
    --scale N       engine units per Blender unit (the Makefile passes MODEL_SCALE, 64)
    --hf-h FILE     the engine's limits and the file's constants are read from it
                    (default: src/collision/heightfield.h)
    --define NAME=N a limit raised for the game (-DHEIGHTFIELD_MAX_*=N in its CFLAGS;
                    the Makefile passes every -DHEIGHTFIELD_* it finds); names the
                    tool does not read are ignored
    -v, --verbose   a TERRAIN row for every field (size, bytes, range, the largest rounding)

The Makefile runs it for every <assets>/terrain/*.json. The source is written by
tools/blender_heightfield.py (rays cast down onto a Blender scene's ground), by a
game's own script (assets/blender/valley_art.py), or by hand. docs/TERRAIN.md
documents the source, every rule checked here and the HFD1 layout field by
field; the loader (src/collision/heightfield_load.c) is written from that
document. In short:

    { "format": "n64heightfield", "version": 1, "name": "hills",
      "units": "blender",
      "origin": [x0, y0], "spacing": 1.0, "cols": 17, "rows": 17,
      "height_step": 0.015625,
      "heights": [[z, z, ..., null, ...], ...],
      "posts": [[x, y, radius, z0, z1], ...],
      "boxes": [[x0, y0, z0, x1, y1, z1], ...] }

"units": "blender" (the default): Blender's axes and units, Z up; sample (i, j)
lies at (x0 + i * spacing, y0 + j * spacing), so the rows run along +Y; the
build multiplies by --scale and turns Blender's Y into the engine's -Z, as
Tiny3D's importer does for models, so a field made from a model's .blend fits
that model. "units": "engine": the engine's axes and units already (rows along
+Z, "origin" is [x0, z0], heights are Y). A null height is a hole. Heights are
stored as 16-bit steps of height_step (default: one engine unit); the step must
hold the field's range in 65,535 steps. The output is a pure function of the
input (same bytes). Every number the file stores is checked after scaling: a
32-bit float, not a denormal (the loader refuses both).
"""
import argparse
import contextlib
import io
import json
import math
import os
import re
import struct
import sys
import tempfile

SOURCE_FORMAT = "n64heightfield"
SOURCE_VERSION = 1
TOP_KEYS = {"format", "version", "name", "source", "units", "origin", "spacing", "cols", "rows",
            "height_step", "heights", "posts", "boxes"}
UNITS = ("blender", "engine")
NAME_RE = re.compile(r"[A-Za-z0-9_][A-Za-z0-9_-]{0,30}")
HEADER_STRUCT = struct.Struct(">4sHHHHfffffhhHH")
FLAG_HOLES = 0x0001
SAMPLE_MIN, SAMPLE_MAX = -32767, 32767      # -32768 is the hole
FLOAT32_MAX = 3.4028234663852886e38
FLOAT32_MIN = 1.1754943508222875e-38       # the smallest normal: below it a stored float is a denormal

# Read from the header so that they cannot drift
LIMIT_NAMES = ("HEIGHTFIELD_MAX_SIDE", "HEIGHTFIELD_MAX_SAMPLES", "HEIGHTFIELD_MAX_POSTS", "HEIGHTFIELD_MAX_BOXES",
               "HEIGHTFIELD_FILE_VERSION", "HEIGHTFIELD_FILE_HEADER", "HEIGHTFIELD_FILE_POST", "HEIGHTFIELD_FILE_BOX")
FORMAT_LIMITS = {"HEIGHTFIELD_MAX_SIDE": 0xFFFF, "HEIGHTFIELD_MAX_SAMPLES": 0x7FFFFFFF,
                 "HEIGHTFIELD_MAX_POSTS": 0xFFFF, "HEIGHTFIELD_MAX_BOXES": 0xFFFF}

TOOL_DIR = os.path.dirname(os.path.abspath(__file__))
DEFAULT_HF_H = os.path.normpath(os.path.join(TOOL_DIR, "..", "src", "collision", "heightfield.h"))


class FieldError(Exception):
    pass


def read_limits(path, defines=None):
    """The HEIGHTFIELD_* limits and the file's constants from the engine's header,
    with the limits a game overrides (defines: "NAME=VALUE" strings, as -D takes them)."""
    try:
        with open(path, encoding="utf-8") as f:
            text = f.read()
    except OSError as e:
        raise FieldError("{}: cannot read the engine's height field limits ({})".format(path, e.strerror))
    limits = {}
    for name in LIMIT_NAMES:
        m = re.search(r"^[ \t]*#[ \t]*define[ \t]+" + name + r"[ \t]+(\d+)\b", text, re.M)
        if not m:
            raise FieldError("{}: no '#define {} <number>' (the tool reads it from this header)".format(path, name))
        limits[name] = int(m.group(1))
    for d in defines or ():
        name, _, value = d.partition("=")
        if name not in FORMAT_LIMITS:
            continue                    # another HEIGHTFIELD_* define: not the tool's
        try:
            limits[name] = int(value.strip().rstrip("uUlL"), 0)
        except ValueError:
            raise FieldError("--define {}: the value must be a whole number".format(d))
        if not 1 <= limits[name] <= FORMAT_LIMITS[name]:
            raise FieldError("--define {} = {} does not fit HFD1 (1..{})".format(name, limits[name],
                                                                                FORMAT_LIMITS[name]))
    for name, top in FORMAT_LIMITS.items():
        if not 1 <= limits[name] <= top:
            raise FieldError("{}: {} = {} does not fit HFD1 (1..{})".format(path, name, limits[name], top))
    m = re.search(r'^[ \t]*#[ \t]*define[ \t]+HEIGHTFIELD_FILE_MAGIC[ \t]+"(\w{4})"', text, re.M)
    m_hole = re.search(r"^[ \t]*#[ \t]*define[ \t]+HEIGHTFIELD_HOLE[ \t]+\(?(-?\d+)\)?", text, re.M)
    if not m or not m_hole:
        raise FieldError("{}: no HEIGHTFIELD_FILE_MAGIC or HEIGHTFIELD_HOLE".format(path))
    limits["MAGIC"] = m.group(1).encode("ascii")
    if int(m_hole.group(1)) != -32768 or limits["HEIGHTFIELD_FILE_HEADER"] != HEADER_STRUCT.size or \
            limits["HEIGHTFIELD_FILE_POST"] != 20 or limits["HEIGHTFIELD_FILE_BOX"] != 24 or \
            limits["HEIGHTFIELD_FILE_VERSION"] != 1:
        raise FieldError("{}: the file's layout in the header is not the one this tool writes (HFD1 version 1)"
                         .format(path))
    return limits


def _number(v, where):
    if isinstance(v, bool) or not isinstance(v, (int, float)) or not math.isfinite(v) or abs(v) > FLOAT32_MAX:
        raise FieldError("{}: {!r} is not a finite number".format(where, v))
    return float(v)


def _stored(x, where):
    """A number the file stores as a 32-bit float (after scaling): finite there and not
    a denormal, which the loader refuses (the VR4300 traps on denormal operands)."""
    if not math.isfinite(x) or abs(x) > FLOAT32_MAX:
        raise FieldError("{}: {:.6g} engine units does not fit a 32-bit float".format(where, x))
    if x != 0.0 and abs(x) < FLOAT32_MIN:
        raise FieldError("{}: {:.6g} engine units is too small for a 32-bit float (a denormal): use 0 or a larger "
                         "value".format(where, x))
    return x


def compile_field(src, limits, scale, where="field"):
    """The source dict -> (bytes, report dict). Raises FieldError on the first broken rule."""
    if not isinstance(src, dict):
        raise FieldError("{}: the top level must be an object".format(where))
    unknown = sorted(set(src) - TOP_KEYS)
    if unknown:
        raise FieldError("{}: unknown key(s) {} (known: {})".format(where, ", ".join(unknown), ", ".join(sorted(TOP_KEYS))))
    if src.get("format") != SOURCE_FORMAT:
        raise FieldError("{}: \"format\" must be \"{}\"".format(where, SOURCE_FORMAT))
    if src.get("version") != SOURCE_VERSION:
        raise FieldError("{}: \"version\" must be {} (this tool's)".format(where, SOURCE_VERSION))
    name = src.get("name", "")
    if not isinstance(name, str) or not NAME_RE.fullmatch(name):
        raise FieldError("{}: \"name\" must be 1-31 letters, digits, '_' or '-'".format(where))
    units = src.get("units", "blender")
    if units not in UNITS:
        raise FieldError("{}: \"units\" must be one of {}".format(where, ", ".join(UNITS)))
    if not (isinstance(scale, (int, float)) and scale > 0):
        raise FieldError("{}: --scale must be above 0".format(where))
    k = float(scale) if units == "blender" else 1.0

    cols, rows = src.get("cols"), src.get("rows")
    side = limits["HEIGHTFIELD_MAX_SIDE"]
    for key, v in (("cols", cols), ("rows", rows)):
        if isinstance(v, bool) or not isinstance(v, int) or not 2 <= v <= side:
            raise FieldError("{}: \"{}\" must be a whole number 2..{} (HEIGHTFIELD_MAX_SIDE)".format(where, key, side))
    if cols * rows > limits["HEIGHTFIELD_MAX_SAMPLES"]:
        raise FieldError("{}: {} x {} = {} samples, more than HEIGHTFIELD_MAX_SAMPLES ({}): split it into tiles "
                         "(several fields)".format(where, cols, rows, cols * rows, limits["HEIGHTFIELD_MAX_SAMPLES"]))
    origin = src.get("origin")
    if not isinstance(origin, list) or len(origin) != 2:
        raise FieldError("{}: \"origin\" must be [x, {}]".format(where, "y" if units == "blender" else "z"))
    ox, oy = (_number(v, where + ": origin") for v in origin)
    spacing = _number(src.get("spacing"), where + ": spacing")
    if not spacing > 0:
        raise FieldError("{}: \"spacing\" must be above 0".format(where))
    step = src.get("height_step", 1.0 / k)
    step = _number(step, where + ": height_step")
    if not step > 0:
        raise FieldError("{}: \"height_step\" must be above 0".format(where))
    spacing_e = _stored(spacing * k, where + ": spacing")
    step_e = _stored(step * k, where + ": height_step")

    heights = src.get("heights")
    if not isinstance(heights, list) or len(heights) != rows:
        raise FieldError("{}: \"heights\" must be {} rows (\"rows\")".format(where, rows))
    grid = []
    for j, row in enumerate(heights):
        if not isinstance(row, list) or len(row) != cols:
            raise FieldError("{}: heights[{}] must hold {} numbers (\"cols\")".format(where, j, cols))
        grid.append([None if v is None else
                     _stored(_number(v, "{}: heights[{}][{}]".format(where, j, i)) * k,
                             "{}: heights[{}][{}]".format(where, j, i))
                     for i, v in enumerate(row)])
    # Engine order: rows along +z. Blender's rows run along +y = -z: the last first
    if units == "blender":
        grid.reverse()
        origin_x, origin_z = ox * k, -(oy + (rows - 1) * spacing) * k
    else:
        origin_x, origin_z = ox, oy
    origin_x = _stored(origin_x, where + ": origin")
    origin_z = _stored(origin_z, where + ": origin (with rows x spacing)")
    present = [v for row in grid for v in row if v is not None]
    if not present:
        raise FieldError("{}: every sample is a hole".format(where))
    lo, hi = min(present), max(present)
    # Base 0 when the range fits as it is (the samples are then the heights in
    # steps), else its middle on the step grid
    base = 0.0
    if round(lo / step_e) < SAMPLE_MIN or round(hi / step_e) > SAMPLE_MAX:
        base = _stored(round((lo + hi) * 0.5 / step_e) * step_e, where + ": the heights' middle")
    samples, worst = [], 0.0
    for row in grid:
        for v in row:
            if v is None:
                samples.append(-32768)
                continue
            s = int(round((v - base) / step_e))
            if not SAMPLE_MIN <= s <= SAMPLE_MAX:
                raise FieldError("{}: the heights span {:.4g} to {:.4g} engine units, more than 65,535 steps of {:.4g}: "
                                 "raise \"height_step\"".format(where, lo, hi, step_e))
            samples.append(s)
            worst = max(worst, abs(base + s * step_e - v))
    s_lo = min(s for s in samples if s != -32768)
    s_hi = max(s for s in samples if s != -32768)

    def solids(key, width, limit_name, convert):
        items = src.get(key, [])
        if not isinstance(items, list):
            raise FieldError("{}: \"{}\" must be a list".format(where, key))
        if len(items) > limits[limit_name]:
            raise FieldError("{}: {} {}, more than {} ({})".format(where, len(items), key, limits[limit_name], limit_name))
        out = []
        for n, it in enumerate(items):
            w = "{}: {}[{}]".format(where, key, n)
            if not isinstance(it, list) or len(it) != width:
                raise FieldError("{}: must be {} numbers".format(w, width))
            out.append(tuple(_stored(x, w) for x in convert([_number(v, w) for v in it], w)))
        return out

    def post(v, w):
        x, y, r, z0, z1 = v
        if not r > 0 or not z1 >= z0:
            raise FieldError("{}: [x, {}, radius, bottom, top] needs radius > 0 and top >= bottom".format(
                w, "y" if units == "blender" else "z"))
        if units == "blender":
            return (x * k, -y * k, r * k, z0 * k, z1 * k)
        return (x, y, r, z0, z1)

    def box(v, w):
        x0, y0, z0, x1, y1, z1 = v
        if not (x1 >= x0 and y1 >= y0 and z1 >= z0):
            raise FieldError("{}: [min x, y, z, max x, y, z] needs each max >= its min".format(w))
        if units == "blender":      # Blender (x, y, z) -> engine (x, z, -y)
            return (x0 * k, z0 * k, -y1 * k, x1 * k, z1 * k, -y0 * k)
        return (x0, y0, z0, x1, y1, z1)

    posts = solids("posts", 5, "HEIGHTFIELD_MAX_POSTS", post)
    boxes = solids("boxes", 6, "HEIGHTFIELD_MAX_BOXES", box)

    holes = samples.count(-32768)
    out = bytearray(HEADER_STRUCT.pack(limits["MAGIC"], SOURCE_VERSION, FLAG_HOLES if holes else 0, cols, rows,
                                       origin_x, origin_z, spacing_e, step_e, base, s_lo, s_hi,
                                       len(posts), len(boxes)))
    out += struct.pack(">{}h".format(len(samples)), *samples)
    while len(out) % 4:
        out += b"\0"
    for p in posts:
        out += struct.pack(">5f", *p)
    for b in boxes:
        out += struct.pack(">6f", *b)
    report = {"name": name, "cols": cols, "rows": rows, "bytes": len(out), "holes": holes, "posts": len(posts),
              "boxes": len(boxes), "spacing": spacing_e, "step": step_e, "base": base,
              "min": base + s_lo * step_e, "max": base + s_hi * step_e, "worst": worst,
              "origin": (origin_x, origin_z)}
    return bytes(out), report


def read_field(data, limits):
    """HFD1 bytes -> dict, as the loader reads them (the self-test's reader)."""
    if len(data) < HEADER_STRUCT.size:
        raise FieldError("short file")
    (magic, version, flags, cols, rows, ox, oz, spacing, scale, base, s_lo, s_hi, posts,
     boxes) = HEADER_STRUCT.unpack_from(data, 0)
    n = cols * rows
    samples = list(struct.unpack_from(">{}h".format(n), data, HEADER_STRUCT.size))
    at = (HEADER_STRUCT.size + 2 * n + 3) & ~3
    p = [struct.unpack_from(">5f", data, at + 20 * i) for i in range(posts)]
    at += 20 * posts
    b = [struct.unpack_from(">6f", data, at + 24 * i) for i in range(boxes)]
    at += 24 * boxes
    if magic != limits["MAGIC"] or at != len(data):
        raise FieldError("not an HFD1 file, or its size does not match")
    return {"version": version, "flags": flags, "cols": cols, "rows": rows, "origin": (ox, oz), "spacing": spacing,
            "scale": scale, "base": base, "range": (s_lo, s_hi), "samples": samples, "posts": p, "boxes": b}


def build_file(source, output, scale, hf_h, verbose, defines=None):
    limits = read_limits(hf_h, defines)
    try:
        with open(source, encoding="utf-8") as f:
            src = json.load(f)
    except OSError as e:
        raise FieldError("{}: {}".format(source, e.strerror))
    except ValueError as e:
        raise FieldError("{}: not JSON ({})".format(source, e))
    data, rep = compile_field(src, limits, scale, where=source)
    out_dir = os.path.dirname(os.path.abspath(output))
    os.makedirs(out_dir, exist_ok=True)
    fd, tmp = tempfile.mkstemp(dir=out_dir, suffix=".tmp")
    with os.fdopen(fd, "wb") as f:
        f.write(data)
    os.replace(tmp, output)
    if verbose:
        print("TERRAIN,{name},{cols}x{rows},spacing={spacing:g},step={step:g},bytes={bytes},holes={holes},"
              "posts={posts},boxes={boxes},min={min:.1f},max={max:.1f},rounding={worst:.3g}".format(**rep))


# --- Self-test ---

def selftest():
    limits = read_limits(DEFAULT_HF_H)
    fails = []

    def expect_error(src, needle, scale=64):
        try:
            compile_field(src, limits, scale)
        except FieldError as e:
            if needle not in str(e):
                fails.append("expected '{}' in: {}".format(needle, e))
            return
        fails.append("expected an error with '{}'".format(needle))

    def base(**kw):
        src = {"format": SOURCE_FORMAT, "version": 1, "name": "t", "origin": [-1.0, 2.0], "spacing": 1.0,
               "cols": 3, "rows": 2, "heights": [[0.0, 0.5, None], [1.0, 1.5, 2.0]]}
        src.update(kw)
        return src

    # A Blender-unit field: rows reversed into +z, origin and solids converted, a hole
    data, rep = compile_field(base(posts=[[0.0, 2.5, 0.25, 0.0, 3.0]], boxes=[[0.0, 2.0, 0.0, 1.0, 3.0, 0.5]]),
                              limits, 64)
    f = read_field(data, limits)
    if (f["cols"], f["rows"]) != (3, 2) or f["origin"] != (-64.0, -192.0) or f["spacing"] != 64.0:
        fails.append("grid: {} {} {}".format(f["cols"], f["origin"], f["spacing"]))
    # Blender row 1 (y = 3) is engine row 0 (z = -192); one step is one engine unit
    if f["samples"] != [64, 96, 128, 0, 32, -32768] or f["scale"] != 1.0 or f["base"] != 0.0:
        fails.append("samples: {} scale {} base {}".format(f["samples"], f["scale"], f["base"]))
    if f["range"] != (0, 128) or not f["flags"] & FLAG_HOLES:
        fails.append("range or flags: {} {}".format(f["range"], f["flags"]))
    if f["posts"] != [(0.0, -160.0, 16.0, 0.0, 192.0)] or f["boxes"] != [(0.0, 0.0, -192.0, 64.0, 32.0, -128.0)]:
        fails.append("solids: {} {}".format(f["posts"], f["boxes"]))
    if len(data) != 40 + 12 + 20 + 24 or rep["holes"] != 1:
        fails.append("size {} holes {}".format(len(data), rep["holes"]))
    # Engine units: as written, rows along +z
    data, _ = compile_field(base(units="engine", origin=[10.0, 20.0], spacing=8.0,
                                 heights=[[1.0, 2.0, 3.0], [4.0, 5.0, 6.0]]), limits, 64)
    f = read_field(data, limits)
    if f["origin"] != (10.0, 20.0) or f["samples"] != [1, 2, 3, 4, 5, 6] or f["spacing"] != 8.0:
        fails.append("engine units: {} {}".format(f["origin"], f["samples"]))
    # A range wider than 65,535 steps: an offset base keeps it, a coarser step past that
    data, rep = compile_field(base(units="engine", heights=[[0.0, 40000.0, 1.0], [2.0, 3.0, 4.0]]), limits, 64)
    f = read_field(data, limits)
    if f["base"] != 20000.0 or f["samples"][1] != 20000 or f["samples"][0] != -20000:
        fails.append("offset base: {} {}".format(f["base"], f["samples"]))
    expect_error(base(units="engine", heights=[[0.0, 70000.0, 1.0], [2.0, 3.0, 4.0]]), "raise \"height_step\"")
    data, _ = compile_field(base(units="engine", height_step=4.0, heights=[[0.0, 70000.0, 1.0], [2.0, 3.0, 5.0]]),
                            limits, 64)
    if read_field(data, limits)["scale"] != 4.0:
        fails.append("height_step 4")
    # Reproducible
    if compile_field(base(), limits, 64)[0] != compile_field(base(), limits, 64)[0]:
        fails.append("not reproducible")
    # The rules
    expect_error(base(format="x"), "\"format\"")
    expect_error(base(version=2), "\"version\"")
    expect_error(base(extra=1), "unknown key")
    expect_error(base(name="a b"), "\"name\"")
    expect_error(base(units="feet"), "\"units\"")
    expect_error(base(cols=1, heights=[[0.0], [0.0]]), "\"cols\"")
    expect_error(base(rows=limits["HEIGHTFIELD_MAX_SIDE"] + 1), "\"rows\"")
    expect_error(base(heights=[[0.0, 0.5], [1.0, 1.5, 2.0]]), "heights[0]")
    expect_error(base(heights=[[0.0, 0.5, 1.0]]), "\"heights\" must be 2 rows")
    expect_error(base(heights=[[0.0, "x", 1.0], [1.0, 1.5, 2.0]]), "not a finite number")
    expect_error(base(heights=[[None] * 3, [None] * 3]), "every sample is a hole")
    expect_error(base(spacing=0), "\"spacing\"")
    expect_error(base(spacing=float("nan")), "not a finite number")
    expect_error(base(height_step=-1), "\"height_step\"")
    expect_error(base(origin=[0.0]), "\"origin\"")
    expect_error(base(posts=[[0.0, 0.0, 0.0, 0.0, 1.0]]), "radius > 0")
    expect_error(base(posts=[[0.0, 0.0, 1.0, 2.0, 1.0]]), "top >= bottom")
    expect_error(base(posts=[[0.0, 0.0, 1.0]]), "5 numbers")
    expect_error(base(boxes=[[1.0, 0.0, 0.0, 0.0, 1.0, 1.0]]), "max >= its min")
    expect_error(base(posts=[[0.0, 0.0, 1.0, 0.0, 1.0]] * (limits["HEIGHTFIELD_MAX_POSTS"] + 1)), "HEIGHTFIELD_MAX_POSTS")
    side = limits["HEIGHTFIELD_MAX_SIDE"]
    big = limits["HEIGHTFIELD_MAX_SAMPLES"] // side + 1
    if big <= side:
        expect_error(base(cols=side, rows=big, heights=[[0.0] * side] * big), "HEIGHTFIELD_MAX_SAMPLES")
    # Scaled values the file cannot hold: an error naming where, never a traceback
    expect_error(base(origin=[1e37, 0.0]), "origin")
    expect_error(base(posts=[[0.0, 0.0, 1e37, 0.0, 1.0]]), "posts[0]")
    expect_error(base(boxes=[[0.0, 0.0, 0.0, 1.0, 1.0, 1e37]]), "boxes[0]")
    expect_error(base(heights=[[0.0, 1e37, 1.0], [1.0, 1.5, 2.0]]), "heights[0][1]")
    expect_error(base(spacing=1e-40), "denormal")
    expect_error(base(posts=[[1e-41, 0.0, 1.0, 0.0, 1.0]]), "denormal")
    expect_error(base(height_step=1e-300), "denormal")
    # A game's limits (--define): lowered, raised, other names ignored, a bad value refused
    two = base(posts=[[0.0, 0.0, 1.0, 0.0, 1.0]] * 2)
    try:
        compile_field(two, read_limits(DEFAULT_HF_H, ["HEIGHTFIELD_MAX_POSTS=1"]), 64)
        fails.append("--define HEIGHTFIELD_MAX_POSTS=1 not applied")
    except FieldError as e:
        if "HEIGHTFIELD_MAX_POSTS" not in str(e):
            fails.append("define error: {}".format(e))
    raised = read_limits(DEFAULT_HF_H, ["HEIGHTFIELD_MAX_SIDE=2048", "HEIGHTFIELD_MAX_SAMPLES=4096",
                                        "HEIGHTFIELD_TEST_HOOKS", "HEIGHTFIELD_DEBUG_MAX_CELLS=4"])
    if raised["HEIGHTFIELD_MAX_SIDE"] != 2048 or raised["HEIGHTFIELD_MAX_SAMPLES"] != 4096:
        fails.append("raised limits: {}".format(raised))
    try:
        compile_field(base(cols=2000, rows=2, heights=[[0.0] * 2000] * 2), raised, 64)
    except FieldError as e:
        fails.append("a side of 2000 refused with HEIGHTFIELD_MAX_SIDE=2048: {}".format(e))
    for bad_define in ("HEIGHTFIELD_MAX_BOXES=many", "HEIGHTFIELD_MAX_SIDE=70000"):
        try:
            read_limits(DEFAULT_HF_H, [bad_define])
            fails.append("--define {} accepted".format(bad_define))
        except FieldError:
            pass
    # The header's limits are read, and refused when they do not fit the format
    with tempfile.TemporaryDirectory() as d:
        h = os.path.join(d, "hf.h")
        with open(DEFAULT_HF_H, encoding="utf-8") as fsrc:
            text = fsrc.read()
        with open(h, "w", encoding="utf-8") as fdst:
            fdst.write(text.replace("#define HEIGHTFIELD_MAX_SIDE     1024", "#define HEIGHTFIELD_MAX_SIDE     70000"))
        try:
            read_limits(h)
            fails.append("a limit past the format was accepted")
        except FieldError as e:
            if "does not fit HFD1" not in str(e):
                fails.append("limit error: {}".format(e))
        # A file through main(): written whole, -v prints the row
        src = os.path.join(d, "t.json")
        with open(src, "w", encoding="utf-8") as fj:
            json.dump(base(), fj)
        out = os.path.join(d, "out", "t.hf")
        if main(["heightfield_build.py", src, "-o", out, "--scale", "64"]) != 0 or not os.path.exists(out):
            fails.append("main() did not write the file")
        with contextlib.redirect_stderr(io.StringIO()) as err:
            status = main(["heightfield_build.py", src, "-o", out + "3", "--define", "HEIGHTFIELD_MAX_SIDE=2"])
        if status != 1 or os.path.exists(out + "3") or "HEIGHTFIELD_MAX_SIDE" not in err.getvalue():
            fails.append("main() ignored --define")
        bad = os.path.join(d, "bad.json")
        with open(bad, "w", encoding="utf-8") as fj:
            fj.write("{")
        with contextlib.redirect_stderr(io.StringIO()) as err:
            status = main(["heightfield_build.py", bad, "-o", out + "2"])
        if status != 1 or os.path.exists(out + "2") or "not JSON" not in err.getvalue():
            fails.append("main() accepted a broken file")
    if fails:
        for f in fails:
            print("FAIL", f)
        raise SystemExit(1)
    print("heightfield_build.py: self-test OK")


def main(argv):
    parser = argparse.ArgumentParser(prog="heightfield_build.py", description="JSON height field -> HFD1 (.hf)")
    parser.add_argument("source", nargs="?", help="<assets>/terrain/<name>.json")
    parser.add_argument("-o", dest="output", help="<fs>/terrain/<name>.hf")
    parser.add_argument("--scale", type=float, default=64.0, help="engine units per Blender unit (MODEL_SCALE)")
    parser.add_argument("--hf-h", dest="hf_h", default=DEFAULT_HF_H, help="header with the HEIGHTFIELD_* limits")
    parser.add_argument("--define", action="append", default=[], metavar="NAME=VALUE",
                        help="a HEIGHTFIELD_MAX_* limit as the game's CFLAGS set it (repeatable)")
    parser.add_argument("-v", "--verbose", action="store_true", help="print a TERRAIN row for the field")
    parser.add_argument("--selftest", action="store_true", help="run the built-in tests")
    args = parser.parse_args(argv[1:])
    if args.selftest:
        selftest()
        return 0
    if not args.source or not args.output:
        parser.print_usage(sys.stderr)
        return 2
    try:
        build_file(args.source, args.output, args.scale, args.hf_h, args.verbose, args.define)
    except FieldError as e:
        print("error: {}".format(e), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))

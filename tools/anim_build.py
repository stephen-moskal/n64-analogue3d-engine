#!/usr/bin/env python3
"""Build an animated sprite sheet: JSON source -> ANM1 file that anim_sheet_load() reads.

Usage:
    python3 tools/anim_build.py assets/anim/flipbook.json -o filesystem/anim/flipbook.anim
    python3 tools/anim_build.py --selftest

Options:
    --assets DIR    the sheet image is DIR/<image>.png, its sprite format comes from
                    DIR/<image>.mksprite (default: the repo's assets/)
    --anim-h FILE   the engine's limits are read from it (default: src/render/anim_sprite.h)

The Makefile runs it for every assets/anim/*.json. It is the one place that
enforces the sheet rules; docs/SPRITE_ANIM.md documents the source format,
every rule checked here and the ANM1 byte layout field by field, and the
loader (src/render/anim_sprite.c) is written from that document. In short:

    { "format": "n64anim", "version": 1, "name": "flipbook",
      "image": "flipbook", "frame_size": [32, 32],
      "events": ["wrap", "half"],
      "clips": [ { "name": "count", "mode": "loop", "range": [0, 7], "fps": 8,
                   "events": [ {"at": 0, "event": "wrap"}, {"at": 4, "event": "half"} ] } ] }

The image is an ordinary sprite (assets/<image>.png, its format in the
optional assets/<image>.mksprite sidecar, RGBA16 without one); frames are
numbered row by row from the top left. The output is a pure function of the
input (the same bytes every time) and is written whole or not at all.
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
from fractions import Fraction

SOURCE_FORMAT = "n64anim"
SOURCE_VERSION = 1
ANM1_MAGIC = b"ANM1"
ANM1_VERSION = 1
HEADER_BYTES = 32
RECORD_BYTES = 8                    # a clip, a frame entry
MAX_STRING_BYTES = 0xFFFF           # string offsets and the table size are u16
MODES = {"once": 0, "loop": 1, "pingpong": 2}

# Texel formats a sheet can have: libdragon's tex_format_t value (the RDP's
# format << 2 | size) and bits per texel
FORMATS = {"RGBA16": (2, 16), "RGBA32": (3, 32), "CI4": (8, 4), "CI8": (9, 8), "IA4": (12, 4),
           "IA8": (13, 8), "IA16": (14, 16), "I4": (16, 4), "I8": (17, 8)}
DEFAULT_FORMAT = "RGBA16"           # the Makefile's MKSPRITE_FLAGS, for an image without a sidecar
TMEM_ROW_BYTES = 8
TMEM_HALF = 2048                    # CI formats keep the palette in the upper half; RGBA32 its second half

NAME_RE = re.compile(r"[A-Za-z0-9_][A-Za-z0-9_-]*")       # used with fullmatch
LIMIT_NAMES = ("ANIM_MAX_FRAMES", "ANIM_MAX_CLIPS", "ANIM_MAX_CLIP_FRAMES", "ANIM_MAX_EVENTS",
               "ANIM_MAX_EVENT_IDS", "ANIM_NAME_MAX", "ANIM_MAX_SHEET_SIDE", "ANIM_TICKS_PER_SECOND",
               "ANIM_MAX_DURATION_S")
# What ANM1 version 1 can hold: byte-sized frame numbers, clip counts and
# positions, a 16-bit event mask, names whose offsets fit the u16 table,
# 16-bit sides, and durations in u32 ticks of 2^-16 s
FORMAT_LIMITS = {"ANIM_MAX_FRAMES": (1, 255), "ANIM_MAX_CLIPS": (1, 255), "ANIM_MAX_CLIP_FRAMES": (1, 255),
                 "ANIM_MAX_EVENTS": (1, 255), "ANIM_MAX_EVENT_IDS": (1, 16), "ANIM_NAME_MAX": (2, 256),
                 "ANIM_MAX_SHEET_SIDE": (1, 0xFFFF), "ANIM_TICKS_PER_SECOND": (65536, 65536),
                 "ANIM_MAX_DURATION_S": (1, 65535)}

TOP_KEYS = {"format", "version", "name", "source", "image", "frame_size", "frame_count", "events", "clips"}
CLIP_KEYS = {"name", "mode", "frames", "range", "fps", "ms", "durations_ms", "events"}
EVENT_KEYS = {"at", "event"}

TOOL_DIR = os.path.dirname(os.path.abspath(__file__))
DEFAULT_ANIM_H = os.path.normpath(os.path.join(TOOL_DIR, "..", "src", "render", "anim_sprite.h"))
DEFAULT_ASSETS = os.path.normpath(os.path.join(TOOL_DIR, "..", "assets"))


class AnimError(Exception):
    pass


def shown(path):
    """A path as messages show it: relative to the working directory when it can be."""
    try:
        rel = os.path.relpath(path)
    except ValueError:              # another drive (Windows)
        return path
    return path if rel.startswith(".." + os.sep + "..") else rel


# --- Inputs ---

def read_limits(path):
    """The ANIM_* limits from the engine's header, so they cannot drift."""
    try:
        with open(path, encoding="utf-8") as f:
            text = f.read()
    except OSError as e:
        raise AnimError("{}: cannot read the engine's sprite limits ({})".format(path, e.strerror))
    limits = {}
    for name in LIMIT_NAMES:
        m = re.search(r"^[ \t]*#[ \t]*define[ \t]+" + name + r"[ \t]+(\d+)\b", text, re.M)
        if not m:
            raise AnimError("{}: no '#define {} <number>' (the limits are read from this header)".format(path, name))
        limits[name] = int(m.group(1))
        lo, hi = FORMAT_LIMITS[name]
        if not lo <= limits[name] <= hi:
            raise AnimError("{}: {} = {} does not fit ANM1 version {} ({}..{}): the format needs a new version"
                            .format(path, name, limits[name], ANM1_VERSION, lo, hi))
    return limits


def load_json(path):
    """JSON without NaN/Infinity tokens and without duplicate keys."""
    def no_constant(token):
        raise AnimError("{}: {} is not a JSON number".format(path, token))

    def no_duplicates(pairs):
        obj = {}
        for k, v in pairs:
            if k in obj:
                raise AnimError("{}: duplicate key '{}'".format(path, k))
            obj[k] = v
        return obj

    with open(path, encoding="utf-8") as f:
        return json.load(f, parse_constant=no_constant, object_pairs_hook=no_duplicates)


class Png:
    """A PNG's size, colour type and, for a palette image, its palette and the
    highest index its pixels use (decoded: stdlib zlib only)."""

    def __init__(self, path):
        try:
            with open(path, "rb") as f:
                data = f.read()
        except OSError as e:
            raise AnimError("{}: {}".format(shown(path), e.strerror))
        self.path = path
        if data[:8] != b"\x89PNG\r\n\x1a\n":
            raise AnimError("{}: not a PNG file".format(shown(path)))
        chunks, idat, off = {}, b"", 8
        while off + 8 <= len(data):
            n, kind = struct.unpack(">I4s", data[off:off + 8])
            body = data[off + 8:off + 8 + n]
            off += 12 + n
            if kind == b"IDAT":
                idat += body
            elif kind not in chunks:
                chunks[kind] = body
        if b"IHDR" not in chunks or len(chunks[b"IHDR"]) != 13:
            raise AnimError("{}: not a PNG file (no IHDR)".format(shown(path)))
        (self.width, self.height, self.bit_depth, self.color_type,
         _, _, self.interlace) = struct.unpack(">IIBBBBB", chunks[b"IHDR"])
        self.palette = len(chunks.get(b"PLTE", b"")) // 3
        self.max_index = None
        if self.color_type == 3 and not self.interlace:
            try:
                self.max_index = self._max_index(zlib.decompress(idat))
            except (zlib.error, IndexError):
                raise AnimError("{}: cannot decode its pixels".format(shown(path)))

    def _max_index(self, raw):
        w, h, bits = self.width, self.height, self.bit_depth
        stride = (w * bits + 7) // 8
        prev, best, p = bytearray(stride), 0, 0
        for _ in range(h):
            kind, line = raw[p], bytearray(raw[p + 1:p + 1 + stride])
            p += 1 + stride
            if kind > 4:
                raise AnimError("{}: a row with PNG filter type {} (there are 0..4): a broken file"
                                .format(shown(self.path), kind))
            for i in range(stride):
                a = line[i - 1] if i else 0             # palette pixels are at most a byte: bpp 1
                b, c = prev[i], prev[i - 1] if i else 0
                if kind == 1:
                    line[i] = (line[i] + a) & 255
                elif kind == 2:
                    line[i] = (line[i] + b) & 255
                elif kind == 3:
                    line[i] = (line[i] + (a + b) // 2) & 255
                elif kind == 4:
                    q = a + b - c
                    pa, pb, pc = abs(q - a), abs(q - b), abs(q - c)
                    line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
            mask = (1 << bits) - 1
            for x in range(w):
                bit = x * bits
                v = (line[bit // 8] >> (8 - bits - bit % 8)) & mask
                best = max(best, v)
            prev = line
        return best


def sidecar_format(path):
    """The --format of an image's .mksprite sidecar (one line of mksprite flags);
    without a sidecar the Makefile's default."""
    if not os.path.isfile(path):
        return DEFAULT_FORMAT, False
    with open(path, encoding="utf-8") as f:
        words = f.read().split()
    fmt = None
    for i, w in enumerate(words):
        if w in ("--format", "-f") and i + 1 < len(words):
            fmt = words[i + 1]
        elif w.startswith("--format="):
            fmt = w.split("=", 1)[1]
    if fmt is None:
        raise AnimError("{}: names no --format (mksprite would choose one itself): a sheet's format must be known, "
                        "e.g. --format CI4".format(shown(path)))
    if fmt.upper() not in FORMATS:
        raise AnimError("{}: --format {} is not a sheet format ({})".format(shown(path), fmt, ", ".join(FORMATS)))
    return fmt.upper(), True


def tmem_bytes(fmt, w, h):
    """TMEM one frame takes when uploaded on its own, as rdpq_tex.c lays it out."""
    bits = FORMATS[fmt][1]
    if bits == 4:
        w = (w + 1) & ~1
    row = w * bits // 8
    if fmt == "RGBA32":
        row //= 2                   # split into two halves of 16 bits
    return (row + TMEM_ROW_BYTES - 1) // TMEM_ROW_BYTES * TMEM_ROW_BYTES * h


def tmem_limit(fmt):
    return TMEM_HALF if fmt in ("CI4", "CI8", "RGBA32") else 2 * TMEM_HALF


# --- Validation ---

def is_int(x):
    return isinstance(x, int) and not isinstance(x, bool)


def is_number(x):
    return isinstance(x, (int, float)) and not isinstance(x, bool)


def check_keys(obj, allowed, where):
    if not isinstance(obj, dict):
        raise AnimError("{}: must be an object".format(where))
    unknown = sorted(set(obj) - allowed)
    if unknown:
        raise AnimError("{}: unknown keys {} (known: {})".format(where, unknown, ", ".join(sorted(allowed))))


def check_name(value, what, where, limits):
    n = limits["ANIM_NAME_MAX"] - 1
    if not isinstance(value, str) or not NAME_RE.fullmatch(value) or len(value) > n:
        raise AnimError("{}: {} must be letters, digits, _ and - (not starting with -), at most {} characters"
                        .format(where, what, n))
    return value


def ticks_of(seconds, where, max_s):
    """Seconds (a Fraction) -> whole ticks of 2^-16 s, the nearest (ties up)."""
    t = math.floor(seconds * 65536 + Fraction(1, 2))
    if t < 1:
        raise AnimError("{}: {:.6g} ms rounds to 0 ticks of 1/65536 s: too short".format(where, float(seconds) * 1000))
    if t > max_s * 65536:
        raise AnimError("{}: {:.6g} ms is longer than {} s per frame".format(where, float(seconds) * 1000,
                                                                              max_s))
    return t


def positive(x, what, where):
    if not is_number(x) or not math.isfinite(x) or x <= 0:
        raise AnimError("{}: {} must be a number above 0, not {!r}".format(where, what, x))
    return Fraction(x)


class Clip:
    pass


def parse_clip(c, where, frame_count, event_names, limits, warnings, notes):
    check_keys(c, CLIP_KEYS, where)
    clip = Clip()
    clip.name = check_name(c.get("name"), "'name'", where, limits)
    where = "{} ('{}')".format(where, clip.name)
    mode = c.get("mode", "loop")
    if mode not in MODES:
        raise AnimError("{}: 'mode' must be one of {}".format(where, ", ".join(MODES)))
    clip.mode = MODES[mode]

    if ("frames" in c) == ("range" in c):
        raise AnimError("{}: give its frames as \"frames\": [list] or \"range\": [first, last], one of them"
                        .format(where))
    if "range" in c:
        r = c["range"]
        if not (isinstance(r, list) and len(r) == 2 and all(is_int(v) for v in r)):
            raise AnimError("{}: 'range' is [first, last], sheet frames (inclusive, either way round)".format(where))
        step = 1 if r[1] >= r[0] else -1
        frames = list(range(r[0], r[1] + step, step))
    else:
        frames = c["frames"]
        if not isinstance(frames, list) or not frames or not all(is_int(v) for v in frames):
            raise AnimError("{}: 'frames' must be a non-empty list of sheet frames".format(where))
    for k, f in enumerate(frames):
        if not 0 <= f < frame_count:
            raise AnimError("{}: frame {} (entry {}) does not exist: the sheet has frames 0..{}"
                            .format(where, f, k, frame_count - 1))
    if len(frames) > limits["ANIM_MAX_CLIP_FRAMES"]:
        raise AnimError("{}: {} frames (max {}, ANIM_MAX_CLIP_FRAMES)"
                        .format(where, len(frames), limits["ANIM_MAX_CLIP_FRAMES"]))
    clip.frames = frames
    if clip.mode == MODES["pingpong"] and len(frames) < 3:
        notes.append("{}: a ping-pong clip of {} frame(s) has no inner frames: it plays like a loop"
                     .format(where, len(frames)))

    max_s = limits["ANIM_MAX_DURATION_S"]
    timing = [k for k in ("fps", "ms", "durations_ms") if k in c]
    if len(timing) != 1:
        raise AnimError("{}: give its timing as one of \"fps\", \"ms\" (every frame) or \"durations_ms\" (a list)"
                        .format(where))
    if "fps" in c:
        d = ticks_of(1 / positive(c["fps"], "'fps'", where), where + ": 1/fps", max_s)
        clip.durations = [d] * len(frames)
    elif "ms" in c:
        d = ticks_of(positive(c["ms"], "'ms'", where) / 1000, where + ": 'ms'", max_s)
        clip.durations = [d] * len(frames)
    else:
        ds = c["durations_ms"]
        if not isinstance(ds, list) or len(ds) != len(frames):
            raise AnimError("{}: 'durations_ms' must list one duration per frame ({})".format(where, len(frames)))
        clip.durations = [ticks_of(positive(x, "durations_ms[{}]".format(k), where) / 1000,
                                   "{}: durations_ms[{}]".format(where, k), max_s) for k, x in enumerate(ds)]

    events = c.get("events", [])
    if not isinstance(events, list):
        raise AnimError("{}: 'events' must be a list of {{\"at\": <entry>, \"event\": <name or id>}}".format(where))
    clip.masks = [0] * len(frames)
    for k, e in enumerate(events):
        ew = "{}.events[{}]".format(where, k)
        check_keys(e, EVENT_KEYS, ew)
        at, ev = e.get("at"), e.get("event")
        if not is_int(at) or not 0 <= at < len(frames):
            raise AnimError("{}: 'at' must be an entry of the clip, 0..{} (not a sheet frame)"
                            .format(ew, len(frames) - 1))
        if isinstance(ev, str):
            if ev not in event_names:
                raise AnimError("{}: event '{}' is not declared in the sheet's \"events\" ({})"
                                .format(ew, ev, ", ".join(event_names) or "none"))
            eid = event_names.index(ev)
        elif is_int(ev):
            if not 0 <= ev < len(event_names):
                raise AnimError("{}: event id {} is not declared: the sheet's \"events\" has ids 0..{}"
                                .format(ew, ev, len(event_names) - 1))
            eid = ev
        else:
            raise AnimError("{}: 'event' must be a declared name or its id".format(ew))
        if clip.masks[at] >> eid & 1:
            raise AnimError("{}: event '{}' is at entry {} twice".format(ew, event_names[eid], at))
        clip.masks[at] |= 1 << eid
    clip.event_count = sum(bin(m).count("1") for m in clip.masks)
    if clip.event_count > limits["ANIM_MAX_EVENTS"]:
        raise AnimError("{}: {} events (max {}, ANIM_MAX_EVENTS)"
                        .format(where, clip.event_count, limits["ANIM_MAX_EVENTS"]))
    return clip


# --- Build ---

def build(doc, src, limits, assets_dir, warnings=None, notes=None):
    """Validate a parsed JSON source and return the ANM1 bytes."""
    warnings = warnings if warnings is not None else []
    notes = notes if notes is not None else []
    check_keys(doc, TOP_KEYS, src)
    if doc.get("format") != SOURCE_FORMAT:
        raise AnimError("{}: \"format\" must be \"{}\"".format(src, SOURCE_FORMAT))
    version = doc.get("version")
    if not is_int(version) or version != SOURCE_VERSION:
        raise AnimError("{}: \"version\" {!r} is not one this tool reads ({})".format(src, version, SOURCE_VERSION))
    name = check_name(doc.get("name"), "\"name\"", src, limits)
    source = doc.get("source", {})
    if not isinstance(source, dict) or not all(isinstance(v, str) for v in source.values()):
        raise AnimError("{}: \"source\" must be an object of strings".format(src))

    # The image and its frame grid
    image = check_name(doc.get("image"), "\"image\" (the sprite's base name: assets/<image>.png)", src, limits)
    png_path = os.path.join(assets_dir, image + ".png")
    if not os.path.isfile(png_path):
        raise AnimError("{}: image '{}': no such file {}".format(src, image, shown(png_path)))
    png = Png(png_path)
    fmt, has_sidecar = sidecar_format(os.path.join(assets_dir, image + ".mksprite"))
    side = limits["ANIM_MAX_SHEET_SIDE"]
    if png.width > side or png.height > side:
        raise AnimError("{}: {} is {}x{}: over {} texels a side (ANIM_MAX_SHEET_SIDE, the RDP's tile coordinates)"
                        .format(src, shown(png_path), png.width, png.height, side))
    size = doc.get("frame_size")
    if not (isinstance(size, list) and len(size) == 2 and all(is_int(v) and v >= 1 for v in size)):
        raise AnimError("{}: \"frame_size\" must be [width, height] in texels".format(src))
    fw, fh = size
    if png.width % fw or png.height % fh:
        raise AnimError("{}: frames of {}x{} do not divide {} ({}x{}) exactly: {} columns, {} rows"
                        .format(src, fw, fh, shown(png_path), png.width, png.height,
                                png.width / fw, png.height / fh))
    columns, rows = png.width // fw, png.height // fh
    frame_count = doc.get("frame_count", columns * rows)
    if not is_int(frame_count) or not 1 <= frame_count <= columns * rows:
        raise AnimError("{}: \"frame_count\" must be 1..{} (the grid's {} columns x {} rows)"
                        .format(src, columns * rows, columns, rows))
    if frame_count > limits["ANIM_MAX_FRAMES"]:
        raise AnimError("{}: {} frames (max {}, ANIM_MAX_FRAMES); set \"frame_count\" if the grid has unused cells"
                        .format(src, frame_count, limits["ANIM_MAX_FRAMES"]))
    bits = FORMATS[fmt][1]
    if bits == 4 and fw % 2:
        raise AnimError("{}: frames {} texels wide in {}: a 4-bit sheet needs an even frame width (TMEM loads "
                        "start at an even texel)".format(src, fw, fmt))
    need, limit = tmem_bytes(fmt, fw, fh), tmem_limit(fmt)
    if need > limit:
        why = "the upper half holds the palette" if fmt.startswith("CI") else (
            "the upper half holds the other 16 bits" if fmt == "RGBA32" else "TMEM")
        raise AnimError("{}: a {}x{} frame in {} takes {} bytes of TMEM (rows padded to {} bytes), over the {} "
                        "bytes it can have ({})".format(src, fw, fh, fmt, need, TMEM_ROW_BYTES, limit, why))
    if fmt in ("CI4", "CI8"):
        colours = 16 if fmt == "CI4" else 256
        if png.color_type != 3:
            warnings.append("{}: {} is not a palette image: mksprite will quantise it to {} colours for {} "
                            "(an indexed PNG keeps its own palette)".format(src, shown(png_path), colours, fmt))
        elif png.interlace:
            raise AnimError("{}: {} is interlaced: its palette indices cannot be checked here; save it "
                            "without interlacing".format(src, shown(png_path)))
        elif png.max_index is not None and png.max_index >= colours:
            raise AnimError("{}: {} uses palette index {}: {} holds {} colours"
                            .format(src, shown(png_path), png.max_index, fmt, colours))
    if not has_sidecar:
        notes.append("{}: {} has no sidecar {}.mksprite: the sprite is {}".format(src, shown(png_path), image, fmt))

    # Events and clips
    event_names = doc.get("events", [])
    if not isinstance(event_names, list):
        raise AnimError("{}: \"events\" must be a list of event names (their ids are their places)".format(src))
    for k, e in enumerate(event_names):
        check_name(e, "events[{}]".format(k), src, limits)
    dup = sorted({e for e in event_names if event_names.count(e) > 1})
    if dup:
        raise AnimError("{}: \"events\" names {} more than once".format(src, dup[0]))
    if len(event_names) > limits["ANIM_MAX_EVENT_IDS"]:
        raise AnimError("{}: {} event names (max {}, ANIM_MAX_EVENT_IDS)"
                        .format(src, len(event_names), limits["ANIM_MAX_EVENT_IDS"]))
    clips_src = doc.get("clips")
    if not isinstance(clips_src, list) or not clips_src:
        raise AnimError("{}: \"clips\" must be a non-empty list".format(src))
    if len(clips_src) > limits["ANIM_MAX_CLIPS"]:
        raise AnimError("{}: {} clips (max {}, ANIM_MAX_CLIPS)".format(src, len(clips_src), limits["ANIM_MAX_CLIPS"]))
    clips = [parse_clip(c, "{}: clips[{}]".format(src, i), frame_count, event_names, limits, warnings, notes)
             for i, c in enumerate(clips_src)]
    seen = set()
    for i, c in enumerate(clips):
        if c.name in seen:
            raise AnimError("{}: clips[{}]: a second clip named '{}'".format(src, i, c.name))
        seen.add(c.name)
    used = 0
    for c in clips:
        for m in c.masks:
            used |= m
    for i, e in enumerate(event_names):
        if not used >> i & 1:
            warnings.append("{}: event '{}' is declared but no clip fires it".format(src, e))
    return pack(name, "rom:/{}.sprite".format(image), fmt, fw, fh, columns, rows, frame_count, event_names, clips)


def pack(name, sprite_path, fmt, fw, fh, columns, rows, frame_count, event_names, clips):
    strings = bytearray()
    offsets = {}

    def add(s):
        if s not in offsets:
            offsets[s] = len(strings)
            strings.extend(s.encode("ascii") + b"\0")
        return offsets[s]

    add(name)                           # offset 0: the sheet's name
    path = add(sprite_path)
    body = bytearray()
    names = [add(e) for e in event_names]
    clip_names = [add(c.name) for c in clips]
    if len(strings) > MAX_STRING_BYTES:
        raise AnimError("string table of {} bytes (max {})".format(len(strings), MAX_STRING_BYTES))
    for off in names:
        body += struct.pack(">H", off)
    if len(names) % 2:
        body += b"\0\0"                 # the clips start 4-byte aligned
    first = 0
    for c, off in zip(clips, clip_names):
        body += struct.pack(">HHBBH", off, first, len(c.frames), c.mode, 0)
        first += len(c.frames)
    for c in clips:
        for frame, ticks, mask in zip(c.frames, c.durations, c.masks):
            body += struct.pack(">IHBB", ticks, mask, frame, bin(mask).count("1"))
    body += strings
    header = ANM1_MAGIC + struct.pack(">HHHHHHBBBBHHHHI", ANM1_VERSION, 0, fw, fh, columns, rows, frame_count,
                                      FORMATS[fmt][0], len(clips), len(event_names), first, path, len(strings), 0,
                                      zlib.crc32(bytes(body)) & 0xFFFFFFFF)
    assert len(header) == HEADER_BYTES
    return bytes(header + body)


def build_file(src, dst, assets_dir, anim_h):
    limits = read_limits(anim_h)
    try:
        doc = load_json(src)
    except json.JSONDecodeError as e:
        raise AnimError("{}:{}:{}: JSON error: {}".format(src, e.lineno, e.colno, e.msg))
    except OSError as e:
        raise AnimError("{}: {}".format(src, e.strerror))
    warnings, notes = [], []
    data = build(doc, src, limits, assets_dir, warnings, notes)
    for w in warnings:
        print("warning: " + w, file=sys.stderr)
    for n in notes:
        print("note: " + n, file=sys.stderr)
    # Written whole or not at all: a failed build leaves no half file for make
    out_dir = os.path.dirname(os.path.abspath(dst))
    fd, tmp = tempfile.mkstemp(dir=out_dir, prefix=".anim_build.")
    try:
        with os.fdopen(fd, "wb") as f:
            f.write(data)
        os.replace(tmp, dst)
    except BaseException:
        if os.path.exists(tmp):
            os.unlink(tmp)
        raise
    return data


# --- Self-test ---

def _chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)


def _png_indexed(w, h, index_of, colours=16, bits=4, transparent=True, interlace=0, bad_filter=False):
    """A w x h palette PNG, pixel (x, y) = index_of(x, y), with a filter per
    row that changes from row to row (the decoder must undo every one)."""
    pal = b"".join(struct.pack("BBB", (i * 37) & 255, (i * 91) & 255, (i * 13) & 255) for i in range(colours))
    stride = (w * bits + 7) // 8
    raw, prev = bytearray(), bytearray(stride)
    for y in range(h):
        line = bytearray(stride)
        for x in range(w):
            bit = x * bits
            line[bit // 8] |= (index_of(x, y) & ((1 << bits) - 1)) << (8 - bits - bit % 8)
        kind = y % 5
        out = bytearray(stride)
        for i in range(stride):
            a, b, c = line[i - 1] if i else 0, prev[i], prev[i - 1] if i else 0
            if kind == 4:
                q = a + b - c
                pa, pb, pc = abs(q - a), abs(q - b), abs(q - c)
                pred = a if pa <= pb and pa <= pc else b if pb <= pc else c
            else:
                pred = (0, a, b, (a + b) // 2)[kind]
            out[i] = (line[i] - pred) & 255
        raw += bytes([5 if bad_filter and y == h - 1 else kind]) + out      # 5: no such filter
        prev = line
    trns = _chunk(b"tRNS", b"\0") if transparent else b""
    return (b"\x89PNG\r\n\x1a\n" + _chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, bits, 3, 0, 0, interlace)) +
            _chunk(b"PLTE", pal) + trns + _chunk(b"IDAT", zlib.compress(bytes(raw))) + _chunk(b"IEND", b""))


def _png_rgba(w, h):
    raw = b"".join(b"\0" + b"\xff\x80\x00\xff" * w for _ in range(h))
    return (b"\x89PNG\r\n\x1a\n" + _chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)) +
            _chunk(b"IDAT", zlib.compress(raw)) + _chunk(b"IEND", b""))


def _read_anm1(data):
    """An independent reading of the file, for the self-test."""
    assert data[:4] == ANM1_MAGIC
    (ver, flags, fw, fh, cols, rows, nframes, fmt, nclips, nevents, nentries, path, nstr, res,
     crc) = struct.unpack(">HHHHHHBBBBHHHHI", data[4:32])
    off = HEADER_BYTES
    names = list(struct.unpack(">{}H".format(nevents), data[off:off + 2 * nevents]))
    off += 2 * ((nevents + 1) & ~1)
    clips = [struct.unpack(">HHBBH", data[off + 8 * k:off + 8 * k + 8]) for k in range(nclips)]
    off += 8 * nclips
    entries = [struct.unpack(">IHBB", data[off + 8 * k:off + 8 * k + 8]) for k in range(nentries)]
    off += 8 * nentries
    strings = data[off:]
    assert len(strings) == nstr, (len(strings), nstr)
    assert zlib.crc32(data[HEADER_BYTES:]) & 0xFFFFFFFF == crc

    def s(o):
        return strings[o:strings.index(b"\0", o)].decode("ascii")
    return {"version": ver, "flags": flags, "frame": (fw, fh), "grid": (cols, rows), "frames": nframes,
            "format": fmt, "path": s(path), "reserved": res, "name": s(0), "events": [s(o) for o in names],
            "clips": [(s(c[0]),) + c[1:] for c in clips], "entries": entries}


def selftest():
    limits = {"ANIM_MAX_FRAMES": 64, "ANIM_MAX_CLIPS": 16, "ANIM_MAX_CLIP_FRAMES": 64, "ANIM_MAX_EVENTS": 8,
              "ANIM_MAX_EVENT_IDS": 16, "ANIM_NAME_MAX": 32, "ANIM_MAX_SHEET_SIDE": 1024,
              "ANIM_TICKS_PER_SECOND": 65536, "ANIM_MAX_DURATION_S": 60}
    with tempfile.TemporaryDirectory() as tmp:
        def write(name, data, text=False):
            with open(os.path.join(tmp, name), "w" if text else "wb") as f:
                f.write(data)

        write("sheet.png", _png_indexed(128, 64, lambda x, y: (x // 32 + 4 * (y // 32) + x + y) % 16))
        write("sheet.mksprite", "--format CI4\n", text=True)
        write("rgba.png", _png_rgba(64, 32))                    # no sidecar: RGBA16
        write("big.png", _png_rgba(128, 128))
        write("big.mksprite", "-f RGBA16 --dither NONE\n", text=True)
        write("ci8.png", _png_indexed(64, 64, lambda x, y: (x * 7 + y) % 200, colours=256, bits=8))
        write("ci8.mksprite", "--format=CI8", text=True)
        write("over.png", _png_indexed(32, 32, lambda x, y: 17 if (x, y) == (31, 31) else 1, colours=32, bits=8))
        write("over.mksprite", "--format CI4", text=True)
        write("true.png", _png_rgba(64, 32))
        write("true.mksprite", "--format CI4", text=True)
        write("auto.png", _png_rgba(32, 32))
        write("auto.mksprite", "--dither ORDERED", text=True)
        write("odd.png", _png_indexed(30, 10, lambda x, y: 1))
        write("odd.mksprite", "--format CI4", text=True)
        write("wide.png", _png_rgba(2048, 8))
        write("laced.png", _png_indexed(32, 32, lambda x, y: 1, interlace=1))
        write("laced.mksprite", "--format CI4", text=True)
        write("badrow.png", _png_indexed(32, 32, lambda x, y: 1, bad_filter=True))
        write("badrow.mksprite", "--format CI4", text=True)
        write("bogus.png", b"not a png at all")

        def run(doc, warnings=None, notes=None):
            return build(doc, "t.json", limits, tmp, warnings, notes)

        def doc(clips, **extra):
            d = {"format": SOURCE_FORMAT, "version": 1, "name": "test", "image": "sheet", "frame_size": [32, 32],
                 "events": ["step", "spawn"], "clips": clips}
            d.update(extra)
            return d

        loop = {"name": "walk", "range": [0, 7], "fps": 8,
                "events": [{"at": 0, "event": "step"}, {"at": 4, "event": "step"}, {"at": 4, "event": 1}]}
        once = {"name": "pop", "mode": "once", "frames": [7, 6, 6, 0], "ms": 100}
        pong = {"name": "bob", "mode": "pingpong", "range": [3, 1], "durations_ms": [250, 62.5, 1000]}

        # Layout, sizes, CRC, determinism
        d = doc([loop, once, pong])
        data = run(d)
        assert data == run(d), "output must be deterministic"
        f = _read_anm1(data)
        assert f["version"] == 1 and f["flags"] == 0 and f["reserved"] == 0
        assert f["frame"] == (32, 32) and f["grid"] == (4, 2) and f["frames"] == 8 and f["format"] == 8, f
        assert f["name"] == "test" and f["path"] == "rom:/sheet.sprite" and f["events"] == ["step", "spawn"]
        assert f["clips"] == [("walk", 0, 8, 1, 0), ("pop", 8, 4, 0, 0), ("bob", 12, 3, 2, 0)], f["clips"]
        assert f["entries"][0] == (8192, 1, 0, 1) and f["entries"][4] == (8192, 3, 4, 2), f["entries"][:5]
        assert f["entries"][8] == (6554, 0, 7, 0)               # 100 ms = 6553.6 ticks, to the nearest
        assert [e[0] for e in f["entries"][12:]] == [16384, 4096, 65536]
        assert [e[2] for e in f["entries"][12:]] == [3, 2, 1]   # a range may run backwards
        assert len(data) == 32 + 4 + 8 * 3 + 8 * 15 + len(b"test\0rom:/sheet.sprite\0step\0spawn\0walk\0pop\0bob\0")

        # Odd event counts pad the name table; numbered events; frame_count
        # below the grid; formats from the sidecar or the Makefile's default
        numbered = {"name": "x", "range": [0, 4], "fps": 8,
                    "events": [{"at": 4, "event": 0}, {"at": 4, "event": "b"}, {"at": 1, "event": 2}]}
        f = _read_anm1(run(doc([numbered], events=["a", "b", "c"], frame_count=5)))
        assert f["frames"] == 5 and f["events"] == ["a", "b", "c"], f
        assert f["entries"][4][1] == 3 and f["entries"][4][3] == 2 and f["entries"][1][1] == 4, f["entries"]
        notes = []
        f = _read_anm1(run(doc([{"name": "x", "frames": [0, 1], "ms": 20}], image="rgba", events=[]), notes=notes))
        assert f["format"] == 2 and f["grid"] == (2, 1) and any("no sidecar" in n for n in notes), notes
        f = _read_anm1(run(doc([{"name": "x", "frames": [0], "ms": 20}], image="ci8", frame_size=[64, 32],
                               events=[])))
        assert f["format"] == 9 and f["grid"] == (1, 2)
        # 64x64 frames, and 32 frames of 16x16 (the content S7b expects)
        f = _read_anm1(run(doc([{"name": "x", "range": [0, 31], "fps": 30}], frame_size=[16, 16], events=[])))
        assert f["frames"] == 32 and f["grid"] == (8, 4)
        run(doc([{"name": "x", "frames": [0, 1], "fps": 4}], frame_size=[64, 64], events=[]))
        notes = []
        run(doc([{"name": "b", "mode": "pingpong", "range": [0, 1], "ms": 50}]), notes=notes)
        assert any("plays like a loop" in n for n in notes), notes
        warnings = []
        run(doc([dict(loop, events=[])]), warnings)
        assert any("'step' is declared but no clip" in w for w in warnings), warnings

        # TMEM: rows padded to 8 bytes, palettes and RGBA32's halves in the upper 2 KB
        assert tmem_bytes("CI4", 64, 64) == 2048 and tmem_bytes("CI4", 3, 1) == 8
        assert tmem_bytes("RGBA16", 64, 32) == 4096 and tmem_bytes("RGBA16", 61, 33) == 4224
        assert tmem_bytes("RGBA32", 32, 32) == 2048 and tmem_bytes("I4", 15, 2) == 16
        assert ticks_of(Fraction(1, 3), "x", 60) == 21845 and ticks_of(Fraction(1, 131072), "x", 60) == 1

        # Every rule, with the message a user sees
        cases = [
            (dict(doc([loop]), format="anim"), '"format" must be'),
            (dict(doc([loop]), version=2), "is not one this tool reads"),
            (dict(doc([loop]), extra=1), "unknown keys ['extra']"),
            (dict(doc([loop]), name="a b"), '"name" must be letters'),
            (dict(doc([loop]), name="x" * 32), "at most 31 characters"),
            (dict(doc([loop]), image="nope"), "no such file"),
            (dict(doc([loop]), image="bogus"), "not a PNG file"),
            (dict(doc([loop]), frame_size=[48, 32]), "frames of 48x32 do not divide"),
            (dict(doc([loop]), frame_size=[32]), '"frame_size" must be [width, height]'),
            (dict(doc([loop]), frame_count=9), '"frame_count" must be 1..8'),
            (dict(doc([{"name": "x", "frames": [0], "ms": 9}]), image="big", frame_size=[64, 64]),
             "a 64x64 frame in RGBA16 takes 8192 bytes of TMEM"),
            (dict(doc([{"name": "x", "frames": [0], "ms": 9}]), image="ci8", frame_size=[64, 64]),
             "a 64x64 frame in CI8 takes 4096 bytes of TMEM (rows padded to 8 bytes), over the 2048 bytes it can "
             "have (the upper half holds the palette)"),
            (dict(doc([{"name": "x", "frames": [0], "ms": 9}]), image="big", frame_size=[1, 1]),
             "16384 frames (max 64, ANIM_MAX_FRAMES)"),
            (dict(doc([{"name": "x", "frames": [0], "ms": 9}]), image="odd", frame_size=[15, 10]),
             "a 4-bit sheet needs an even frame width"),
            (dict(doc([{"name": "x", "frames": [0], "ms": 9}]), image="over"), "uses palette index 17: CI4 holds 16"),
            (dict(doc([{"name": "x", "frames": [0], "ms": 9}]), image="auto"), "names no --format"),
            (dict(doc([{"name": "x", "frames": [0], "ms": 9}]), image="wide", frame_size=[8, 8]),
             "over 1024 texels a side"),
            (doc([dict(loop, range=[0, 8])]), "frame 8 (entry 8) does not exist"),
            (doc([dict(loop, frames=[0, 1])]), "one of them"),
            (doc([{"name": "x", "ms": 5}]), "one of them"),
            (doc([dict(loop, fps=0)]), "'fps' must be a number above 0"),
            (doc([dict(loop, ms=10)]), "one of \"fps\", \"ms\""),
            (doc([dict(once, ms=-1)]), "'ms' must be a number above 0"),
            (doc([dict(once, ms=0.001)]), "rounds to 0 ticks"),
            (doc([dict(once, ms=60001)]), "longer than 60 s per frame"),
            (doc([dict(pong, durations_ms=[1, 2])]), "one duration per frame (3)"),
            (doc([dict(loop, mode="bounce")]), "'mode' must be one of"),
            (doc([dict(loop, events=[{"at": 8, "event": "step"}])]), "'at' must be an entry of the clip, 0..7"),
            (doc([dict(loop, events=[{"at": 1, "event": "jump"}])]), "event 'jump' is not declared"),
            (doc([dict(loop, events=[{"at": 1, "event": 2}])]), "event id 2 is not declared"),
            (doc([dict(loop, events=[{"at": 1, "event": "step"}, {"at": 1, "event": 0}])]), "is at entry 1 twice"),
            (doc([dict(loop, events=[{"at": k, "event": "step"} for k in range(8)] + [{"at": 0, "event": 1}])]),
             "9 events (max 8, ANIM_MAX_EVENTS)"),
            (doc([loop, dict(once, name="walk")]), "a second clip named 'walk'"),
            (doc([dict(loop, name="w-%d" % k) for k in range(17)]), "17 clips (max 16, ANIM_MAX_CLIPS)"),
            (doc([dict(once, frames=[0] * 65)]), "65 frames (max 64, ANIM_MAX_CLIP_FRAMES)"),
            (doc([loop], events=["step", "step"]), "names step more than once"),
            (doc([loop], events=["e%d" % k for k in range(17)]), "17 event names (max 16"),
            (doc([]), '"clips" must be a non-empty list'),
            (doc([{"name": "x", "frames": [0, 1.5], "ms": 5}]), "list of sheet frames"),
            (dict(doc([{"name": "x", "frames": [0], "ms": 9}]), image="laced"), "laced.png is interlaced"),
            (dict(doc([{"name": "x", "frames": [0], "ms": 9}]), image="badrow"), "a row with PNG filter type 5"),
            (doc([dict(loop, range=[0])]), "'range' is [first, last]"),
            (doc([dict(loop, range=[0, "7"])]), "'range' is [first, last]"),
            (dict(doc([loop]), source="blender"), '"source" must be an object of strings'),
            (dict(doc([loop]), source={"blend": 1}), '"source" must be an object of strings'),
        ]
        for d, msg in cases:
            try:
                run(d)
            except AnimError as e:
                assert msg in str(e), (msg, str(e))
            else:
                raise AssertionError("expected an error: " + msg)
        warnings = []
        run(dict(doc([{"name": "x", "frames": [0], "ms": 9}], events=[]), image="true"), warnings)
        assert any("will quantise it to 16 colours" in w for w in warnings), warnings

        # JSON without NaN, Infinity or a key twice
        for text, msg in (('{"a": NaN}', "NaN is not a JSON number"), ('{"a": -Infinity}', "is not a JSON number"),
                          ('{"a": 1, "a": 2}', "duplicate key 'a'")):
            path = os.path.join(tmp, "bad.json")
            with open(path, "w") as f:
                f.write(text)
            try:
                load_json(path)
            except AnimError as e:
                assert msg in str(e), (msg, str(e))
            else:
                raise AssertionError("expected a JSON error: " + msg)

        # The limits come from the header
        hdr = os.path.join(tmp, "anim_sprite.h")
        with open(hdr, "w") as f:
            f.write("".join("#define {} {}   // x\n".format(n, limits[n]) for n in LIMIT_NAMES))
        assert read_limits(hdr) == limits
        for text, msg in (("#define ANIM_MAX_FRAMES 64\n", "ANIM_MAX_CLIPS"),
                          ("".join("#define {} {}\n".format(n, 17 if n == "ANIM_MAX_EVENT_IDS" else limits[n])
                                   for n in LIMIT_NAMES), "ANIM_MAX_EVENT_IDS = 17 does not fit ANM1")):
            with open(hdr, "w") as f:
                f.write(text)
            try:
                read_limits(hdr)
            except AnimError as e:
                assert msg in str(e), (msg, str(e))
            else:
                raise AssertionError("expected a limit error: " + msg)
    if os.path.isfile(DEFAULT_ANIM_H):
        read_limits(DEFAULT_ANIM_H)
    print("anim_build selftest OK")


def main(argv):
    parser = argparse.ArgumentParser(prog="anim_build.py", description="JSON sprite sheet source -> ANM1 (.anim)")
    parser.add_argument("source", nargs="?", help="assets/anim/<name>.json")
    parser.add_argument("-o", dest="output", help="filesystem/anim/<name>.anim")
    parser.add_argument("--assets", default=DEFAULT_ASSETS, help="directory of the sheet images (<image>.png)")
    parser.add_argument("--anim-h", dest="anim_h", default=DEFAULT_ANIM_H, help="header with the ANIM_* limits")
    parser.add_argument("--selftest", action="store_true", help="run the built-in tests")
    args = parser.parse_args(argv[1:])
    if args.selftest:
        selftest()
        return 0
    if not args.source or not args.output:
        parser.print_usage(sys.stderr)
        return 2
    try:
        build_file(args.source, args.output, args.assets, args.anim_h)
    except AnimError as e:
        print("error: {}".format(e), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))

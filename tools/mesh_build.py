#!/usr/bin/env python3
"""Build a runtime mesh: JSON source -> MSH1 file that mesh_load() reads.

Usage:
    python3 tools/mesh_build.py assets/meshes/crate.json -o filesystem/meshes/crate.mesh
    python3 tools/mesh_build.py --selftest

Options:
    --assets DIR    textures are looked up as DIR/<texture>.png (default: the repo's assets/)
    --mesh-h FILE   the engine's mesh limits and geometry block sizes are read from it
                    (default: src/render/mesh.h)
    --hot-h FILE    the geometry colour window is read from it (default: src/engine/hot.h)
    -v, --verbose   a note on every mesh's geometry block, not only on a split
                    mesh or a block larger than the window

The Makefile runs it for every assets/meshes/*.json. It is the one place that
enforces the engine's mesh rules (tools/blender_mesh_export.py only extracts).
docs/MESH_SYSTEM.md, "Runtime meshes", documents the source format, every rule
checked here and the MSH1 byte layout field by field; the loader
(src/render/mesh_load.c) is written from that document, not from this file.
In short:

    { "format": "n64mesh", "version": 1, "name": "crate",
      "source": { "blend": "assets/blender/crate.blend", "object": "Crate",
                  "exporter": "tools/blender_mesh_export.py" },
      "materials": [ { "name": "wood", "type": "flat", "base_color": [140, 100, 60],
                       "alpha": 255, "shading": "flat", "alpha_cutout": false,
                       "decal": false, "backface_cull": true } ],
      "groups": [ { "material": 0,
                    "vertices": [[px, py, pz, nx, ny, nz, s, t], ...],
                    "triangles": [[0, 1, 2], ...] } ] }

Positions and normals in the engine's space (Y up, counter-clockwise front
faces), texture coordinates in texels, triangle indices local to their group.
A group of more than MESH_GROUP_MAX_VERTS vertices is split exactly as
mesh_finalize() splits one (parts grown over adjacent triangles, or cut in
triangle order when that is no worse), so the file holds the groups the engine
draws; a note says what happened and what the mesh's geometry block costs. The
output is a pure function of the input (same bytes).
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

SOURCE_FORMAT = "n64mesh"
SOURCE_VERSION = 1
MSH1_MAGIC = b"MSH1"
MSH1_VERSION = 1
HEADER_BYTES = 24
MATERIAL_BYTES = 12
EFFECT_BYTES = 16               # Phase 3 S11b
GROUP_BYTES = 12
VERTEX_BYTES = 32
NONE16 = 0xFFFF
MAX_STRING_BYTES = 0xFFFF       # string offsets are u16, 0xFFFF = none
HEADER_FLAG_CULL = 0x0001
HEADER_FLAG_EFFECTS = 0x0002    # Phase 3 S11b: an effects section follows the materials
MAT_FLAG_CUTOUT = 0x01
MAT_FLAG_CULL = 0x02
MAT_FLAG_DECAL = 0x04           # Phase 3 S8
FX_FLAG_MIPMAP = 0x01           # effect record flags (Phase 3 S11b)
MAT_TYPES = {"flat": 0, "textured": 1}
SHADINGS = {"flat": 0, "smooth": 1}

TMEM_BYTES = 4096
TEXEL_BYTES = 2                 # RGBA16, the sprites' default format (Makefile MKSPRITE_FLAGS)
MAX_TEXTURE_SIDE = 256          # the material record stores side - 1 in a byte
TMEM_ROW_BYTES = 8              # TMEM rows are 8 bytes: rdpq pads each texture row to them
RDP_TEXCOORD_LIMIT = 1024.0     # the RDP's texture coordinates are s10.5 texels
MAX_POSITION = 1e6              # sanity bounds, also in the loader: beyond them the
MAX_TEXCOORD = 32768.0          # bounds' sums of squares can overflow (a trap in debug ROMs)
NORMAL_TOLERANCE = 1e-3         # | |n| - 1 |
DEGENERATE_RATIO = 1e-6         # |e1 x e2| <= ratio * longest edge^2: no area
UV_SLACK = 1e-3
FLT_MIN = 1.1754943508222875e-38    # the smallest normal float32

NAME_RE = re.compile(r"[A-Za-z0-9_][A-Za-z0-9_-]{0,30}")      # used with fullmatch
LIMIT_NAMES = ("MESH_MAX_VERTICES", "MESH_MAX_INDICES", "MESH_MAX_MATERIALS",
               "MESH_MAX_GROUPS", "MESH_GROUP_MAX_VERTS")
# What MSH1 version 1 can hold: u16 counts, a u8 material index in a group
# record, a u8 group vertex count, and the loader's one-bit-per-vertex check of
# a group's range (32 bits)
FORMAT_LIMITS = {"MESH_MAX_VERTICES": 0xFFFF, "MESH_MAX_INDICES": 0xFFFF, "MESH_MAX_MATERIALS": 256,
                 "MESH_MAX_GROUPS": 0xFFFF, "MESH_GROUP_MAX_VERTS": 32}

TOP_KEYS = {"format", "version", "name", "source", "materials", "groups"}
MATERIAL_KEYS = {"name", "type", "texture", "texture_size", "base_color", "alpha", "shading",
                 "alpha_cutout", "decal", "backface_cull", "repeat", "scroll", "detail", "mipmap"}
DETAIL_KEYS = {"texture", "texture_size", "scale", "scroll"}
GROUP_KEYS = {"material", "vertices", "triangles"}

# Material effects (Phase 3 S11b): their limits, read from mesh.h like the
# mesh limits; sprites are built with the flags of their .mksprite sidecar,
# else the Makefile's MKSPRITE_FLAGS
FX_LIMIT_NAMES = ("MATERIAL_FX_RATE_ONE", "MATERIAL_FX_RATE_MAX", "MATERIAL_FX_DETAIL_SCALE_MIN",
                  "MATERIAL_FX_DETAIL_SCALE_MAX")
DEFAULT_MKSPRITE_FLAGS = ["--format", "RGBA16"]
FORMAT_BITS = {"RGBA16": 16, "RGBA32": 32, "CI4": 4, "CI8": 8, "I4": 4, "I8": 8, "IA4": 4, "IA8": 8, "IA16": 16}
TMEM_BLOCK = 128                # the TMEM owner's planning block (src/render/tmem.h)
MKSPRITE_MIN_LEVEL_SIDE = 4     # mksprite --mipmap stops before a level side under 4
MAX_FX_LEVELS = 7               # tiles TILE0..TILE6 (src/render/texture_fx.c)

# The geometry block mesh_finalize() makes of a mesh (draw header, face groups,
# materials, vertices, indices) and the D-cache colour window it is placed in:
# read from the engine's headers to tell the author what a mesh costs
STRUCT_NAMES = ("MeshDraw", "MeshFaceGroup", "Material", "MeshVertex", "MaterialFx")    # _Static_assert(sizeof(X) == n) in mesh.h
WINDOW_NAMES = ("ENGINE_GEOMETRY_COLOUR_LO", "ENGINE_GEOMETRY_COLOUR_HI", "ENGINE_GEOMETRY_COLOUR_MAX",
                "ENGINE_DCACHE_BYTES")
INDEX_BYTES = 2                 # uint16_t, as in the file

TOOL_DIR = os.path.dirname(os.path.abspath(__file__))
DEFAULT_MESH_H = os.path.normpath(os.path.join(TOOL_DIR, "..", "src", "render", "mesh.h"))
DEFAULT_HOT_H = os.path.normpath(os.path.join(TOOL_DIR, "..", "src", "engine", "hot.h"))
DEFAULT_ASSETS = os.path.normpath(os.path.join(TOOL_DIR, "..", "assets"))


class MeshError(Exception):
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
    """The MESH_* limits from the engine's header, so they cannot drift."""
    try:
        with open(path, encoding="utf-8") as f:
            text = f.read()
    except OSError as e:
        raise MeshError("{}: cannot read the engine's mesh limits ({})".format(path, e.strerror))
    limits = {}
    for name in LIMIT_NAMES:
        m = re.search(r"^[ \t]*#[ \t]*define[ \t]+" + name + r"[ \t]+(\d+)\b", text, re.M)
        if not m:
            raise MeshError("{}: no '#define {} <number>' (the limits are read from this header)".format(path, name))
        limits[name] = int(m.group(1))
        if not 1 <= limits[name] <= FORMAT_LIMITS[name]:
            raise MeshError("{}: {} = {} does not fit MSH1 version {} (1..{}): the format needs a new version"
                            .format(path, name, limits[name], MSH1_VERSION, FORMAT_LIMITS[name]))
    for name in FX_LIMIT_NAMES:
        m = re.search(r"^[ \t]*#[ \t]*define[ \t]+" + name + r"[ \t]+\(?[ \t]*(-?\d+)[ \t]*\)?", text, re.M)
        if not m:
            raise MeshError("{}: no '#define {} <number>' (the effects' limits are read from this header)"
                            .format(path, name))
        limits[name] = int(m.group(1))
    if not (-128 <= limits["MATERIAL_FX_DETAIL_SCALE_MIN"] <= limits["MATERIAL_FX_DETAIL_SCALE_MAX"] <= 127 and
            1 <= limits["MATERIAL_FX_RATE_MAX"] <= 32767 and limits["MATERIAL_FX_RATE_ONE"] >= 1):
        raise MeshError("{}: the effects' limits do not fit MSH1's effect record (rates i16, scale i8)".format(path))
    return limits


def read_layout(mesh_h, hot_h):
    """The geometry block's sizes (mesh.h: the structs' asserted sizes and
    MESH_BLOCK_ALIGN) and the colour window (hot.h), so the notes follow the
    engine. sizeof(MeshDraw) is the N64's (asserted only there)."""
    def text_of(path):
        try:
            with open(path, encoding="utf-8") as f:
                return f.read()
        except OSError as e:
            raise MeshError("{}: cannot read the engine's geometry layout ({})".format(path, e.strerror))
    layout = {}
    text = text_of(mesh_h)
    for name in STRUCT_NAMES:
        m = re.search(r"_Static_assert\s*\(\s*sizeof\s*\(\s*" + name + r"\s*\)\s*==\s*(\d+)", text)
        if not m:
            raise MeshError("{}: no '_Static_assert(sizeof({}) == <bytes>, ...)'".format(mesh_h, name))
        layout[name] = int(m.group(1))
    m = re.search(r"^[ \t]*#[ \t]*define[ \t]+MESH_BLOCK_ALIGN[ \t]+(\d+)\b", text, re.M)
    if not m:
        raise MeshError("{}: no '#define MESH_BLOCK_ALIGN <bytes>'".format(mesh_h))
    layout["MESH_BLOCK_ALIGN"] = int(m.group(1))
    text = text_of(hot_h)
    for name in WINDOW_NAMES:
        m = re.search(r"^[ \t]*#[ \t]*define[ \t]+" + name + r"[ \t]+(0x[0-9A-Fa-f]+|\d+)\b", text, re.M)
        if not m:
            raise MeshError("{}: no '#define {} <colour>'".format(hot_h, name))
        layout[name] = int(m.group(1), 0)
    return layout


def block_bytes(layout, materials, groups, vertices, indices, effects=0):
    """Bytes of the geometry block mesh_finalize() allocates for a mesh (its
    materials' effect records after the materials, Phase 3 S11b)"""
    a = layout["MESH_BLOCK_ALIGN"]
    up = lambda n: (n + a - 1) // a * a
    head = up(layout["MeshDraw"] + groups * layout["MeshFaceGroup"] + materials * layout["Material"] +
              (effects * layout["MaterialFx"] if effects else 0))
    return up(head + vertices * layout["MeshVertex"] + indices * INDEX_BYTES)


def describe_block(layout, nbytes):
    """Where a block of nbytes sits in the colour window, and what helps when it
    does not fit, in words (docs/MESH_SYSTEM.md, "Geometry placement")"""
    lo, hi, top = (layout[n] for n in WINDOW_NAMES[:3])
    window, clean = hi - lo, top - lo
    if nbytes <= window:
        return "inside the {:,}-byte colour window".format(window), None
    fewer = lambda limit: -(-(nbytes - limit) // layout["MeshVertex"])
    if nbytes <= clean:
        return ("larger than the {:,}-byte colour window: it gets an allocation of its own at colour {:#06x} "
                "and ends at {:#06x}, below the mesh vertex cache ({:#06x})".format(window, lo, lo + nbytes, top),
                "about {} fewer vertices would let it share memory with other meshes".format(fewer(window)))
    onto = ("every colour of the {:,}-byte D-cache, the render stack's and the pinned render data's included"
            .format(layout["ENGINE_DCACHE_BYTES"]) if lo + nbytes > layout["ENGINE_DCACHE_BYTES"]
            else "the mesh vertex cache's colours")
    return ("larger than the {:,}-byte colour window: placed at colour {:#06x}, it runs {:,} bytes past {:#06x} onto "
            "{}, which can slow its drawing".format(window, lo, lo + nbytes - top, top, onto),
            "about {} fewer vertices would keep it clear (merge smooth vertices, use fewer flat faces, "
            "or split the object into two meshes)".format(fewer(clean)))


def png_size(path):
    """(width, height) from a PNG's IHDR chunk."""
    try:
        with open(path, "rb") as f:
            head = f.read(24)
    except OSError as e:
        raise MeshError("{}: {}".format(shown(path), e.strerror))
    if len(head) < 24 or head[:8] != b"\x89PNG\r\n\x1a\n" or head[12:16] != b"IHDR":
        raise MeshError("{}: not a PNG file".format(shown(path)))
    return struct.unpack(">II", head[16:24])


def load_json(path):
    """JSON without NaN/Infinity tokens and without duplicate keys."""
    def no_constant(token):
        raise MeshError("{}: {} is not a JSON number".format(path, token))

    def no_duplicates(pairs):
        obj = {}
        for k, v in pairs:
            if k in obj:
                raise MeshError("{}: duplicate key '{}'".format(path, k))
            obj[k] = v
        return obj

    with open(path, encoding="utf-8") as f:
        return json.load(f, parse_constant=no_constant, object_pairs_hook=no_duplicates)


# --- Validation ---

def is_int(x):
    return isinstance(x, int) and not isinstance(x, bool)


def is_number(x):
    return isinstance(x, (int, float)) and not isinstance(x, bool)


def to_f32(x, where):
    """x rounded to a 32-bit float, as the file stores it. A denormal becomes a
    zero of the same sign: the VR4300 traps on a denormal operand (the loader
    refuses one), and every check after this sees what the file holds."""
    if not is_number(x):
        raise MeshError("{}: {!r} is not a number".format(where, x))
    try:
        x = float(x)
        if not math.isfinite(x):
            raise OverflowError
        f = struct.unpack(">f", struct.pack(">f", x))[0]
    except OverflowError:
        raise MeshError("{}: {!r} is not a finite 32-bit float".format(where, x))
    return math.copysign(0.0, f) if abs(f) < FLT_MIN else f


def tmem_bytes(w, h):
    """TMEM a w x h RGBA16 texture takes: rows padded to 8 bytes (rdpq_tex.c)."""
    return (w * TEXEL_BYTES + TMEM_ROW_BYTES - 1) // TMEM_ROW_BYTES * TMEM_ROW_BYTES * h


# --- Material effects (Phase 3 S11b) ---

def tmem_pitch(w, bits):
    """TMEM bytes per row as rdpq's loader lays a texture out (tmem_pitch() in
    src/render/tmem.c): a 4-bit width rounded up to even, rows padded to 8 bytes"""
    if bits == 4:
        w = (w + 1) & ~1
    return (w * bits // 8 + TMEM_ROW_BYTES - 1) // TMEM_ROW_BYTES * TMEM_ROW_BYTES


def sprite_build(assets_dir, name, where):
    """(format, mipmap) of the sprite the Makefile builds from <assets>/<name>.png:
    the flags of its .mksprite sidecar, else MKSPRITE_FLAGS (--format RGBA16)"""
    path = os.path.join(assets_dir, name + ".mksprite")
    flags = DEFAULT_MKSPRITE_FLAGS
    if os.path.isfile(path):
        with open(path, encoding="utf-8") as f:
            flags = f.read().split()
    fmt, mip = None, False
    for i, flag in enumerate(flags[:-1]):
        if flag in ("-f", "--format"):
            fmt = flags[i + 1].upper()
        elif flag in ("-m", "--mipmap"):
            mip = flags[i + 1].upper() != "NONE"
    if fmt not in FORMAT_BITS or fmt == "RGBA32":
        raise MeshError("{}: texture '{}': its sprite's format must be given in {} (--format CI4, RGBA16, ...; not "
                        "RGBA32): an effect needs to know its TMEM size".format(where, name, shown(path)))
    return fmt, mip


def mip_sizes(w, h, bits, ci):
    """The levels mksprite --mipmap BOX makes of a w x h texture: halved while both
    sides stay at least 4 and its TMEM count (a palette counted as 2 KB) at most 4096"""
    sizes = [(w, h)]
    usage = tmem_pitch(w, bits) * h + (2048 if ci else 0)
    while len(sizes) < 8:
        mw, mh = sizes[-1][0] // 2, sizes[-1][1] // 2
        if mw < MKSPRITE_MIN_LEVEL_SIDE or mh < MKSPRITE_MIN_LEVEL_SIDE:
            break
        usage += tmem_pitch(mw, bits) * mh
        if usage > TMEM_BYTES:
            break
        sizes.append((mw, mh))
    return sizes


class TexInfo:
    """A texture as the TMEM owner plans it: its texels (every level of a mip
    chain) and whether it has a palette"""
    def __init__(self, name, size, fmt, mip):
        self.name, self.size, self.fmt, self.mip = name, size, fmt, mip
        bits = FORMAT_BITS[fmt]
        self.ci = fmt in ("CI4", "CI8")
        self.levels = mip_sizes(size[0], size[1], bits, self.ci) if mip else [size]
        self.bytes = sum(tmem_pitch(w, bits) * h for w, h in self.levels)
        self.half = TMEM_BYTES // 2 if self.ci else TMEM_BYTES     # colour-indexed texels: the lower half

    def describe(self):
        return "'{}' ({}x{} {}{}: {} bytes of TMEM)".format(
            self.name, self.size[0], self.size[1], self.fmt,
            ", {} mip levels".format(len(self.levels)) if len(self.levels) > 1 else "", self.bytes)


def pair_fits(a, b):
    """Whether the TMEM owner places b beside a from an empty TMEM
    (tmem_fits_pair(), src/render/tmem.c): a at the bottom, b at the first start
    past it (runs of 4 blocks or more start on a 4-block boundary), each within
    its half; a CI8 palette takes every palette block"""
    blocks = lambda n: (n + TMEM_BLOCK - 1) // TMEM_BLOCK
    na, nb = blocks(a.bytes), blocks(b.bytes)
    if (a.ci and a.fmt == "CI8") or (b.ci and b.fmt == "CI8"):
        return False
    step = 4 if nb >= 4 else 1
    start = (na + step - 1) // step * step
    return na * TMEM_BLOCK <= a.half and start + nb <= b.half // TMEM_BLOCK


def is_pow2(n):
    return n > 0 and n & (n - 1) == 0


class Effect:
    pass


def rate_units(x, one):
    """Texels per second in rate units, rounded to the nearest with halves away
    from zero: what MATERIAL_FX_RATE() makes of the same number in C (mesh.h),
    so a rate written in C and in a mesh file is the same record"""
    r = math.floor(abs(x) * one + 0.5)
    return int(r) if x >= 0 else -int(r)


def parse_rates(v, key, where, limits):
    """A [s, t] pair of texels per second, in the record's MATERIAL_FX_RATE units"""
    one, top = limits["MATERIAL_FX_RATE_ONE"], limits["MATERIAL_FX_RATE_MAX"]
    if not (isinstance(v, list) and len(v) == 2 and all(is_number(x) and math.isfinite(x) for x in v)):
        raise MeshError("{}: '{}' must be [s, t] in texels per second".format(where, key))
    out = [rate_units(x, one) for x in v]
    if any(abs(r) > top for r in out):
        raise MeshError("{}: '{}' {} is outside -{:g}..{:g} texels per second".format(
            where, key, v, top / one, top / one))
    return out


def parse_texture_ref(m, where, assets_dir, label):
    """'texture' and 'texture_size' of a material or a detail: the PNG exists
    and has that size"""
    tex = m.get("texture")
    if not isinstance(tex, str) or not NAME_RE.fullmatch(tex):
        raise MeshError("{}: '{}texture' must be a sprite's base name (letters, digits, _ and -, at most 31 "
                        "characters), e.g. \"face_top\" for assets/face_top.png".format(where, label))
    size = m.get("texture_size")
    if not (isinstance(size, list) and len(size) == 2 and all(is_int(c) and 1 <= c <= MAX_TEXTURE_SIDE for c in size)):
        raise MeshError("{}: '{}texture_size' must be [width, height] in texels, each 1..{}"
                        .format(where, label, MAX_TEXTURE_SIDE))
    png = os.path.join(assets_dir, tex + ".png")
    if not os.path.isfile(png):
        raise MeshError("{}: {}texture '{}': no such file {}".format(where, label, tex, shown(png)))
    pw, ph = png_size(png)
    if (pw, ph) != tuple(size):
        raise MeshError("{}: '{}texture_size' is [{}, {}] but {} is {}x{}".format(
            where, label, size[0], size[1], shown(png), pw, ph))
    return tex, tuple(size)


def parse_effects(m, mat, where, assets_dir, limits):
    """A material's effects (Phase 3 S11b, docs/RENDERING.md "Material
    effects"), or None. Every effect repeats its textures (powers of two)."""
    keys = [k for k in ("scroll", "detail", "mipmap") if k in m]
    repeat = get_bool(m, "repeat", bool(keys), where)
    if keys and not repeat:
        raise MeshError("{}: 'repeat' is false but the material has {}: every effect repeats its textures"
                        .format(where, ", ".join("'{}'".format(k) for k in keys)))
    if not repeat:
        return None
    if not mat.textured:
        raise MeshError("{}: effects ('repeat', 'scroll', 'detail', 'mipmap') are only for a textured material"
                        .format(where))
    fx = Effect()
    fx.scroll = parse_rates(m.get("scroll", [0, 0]), "scroll", where, limits)
    fx.mipmap = get_bool(m, "mipmap", False, where)
    if not all(is_pow2(c) for c in mat.size):
        raise MeshError("{}: texture '{}' is {}x{}: a texture with effects repeats, so its sides must be powers of "
                        "two".format(where, mat.texture, mat.size[0], mat.size[1]))
    fmt, mip = sprite_build(assets_dir, mat.texture, where)
    if fx.mipmap and not mip:
        raise MeshError("{}: 'mipmap' needs the sprite's mip levels: add --mipmap BOX to {}".format(
            where, shown(os.path.join(assets_dir, mat.texture + ".mksprite"))))
    base = TexInfo(mat.texture, mat.size, fmt, mip)
    if base.bytes > base.half:
        raise MeshError("{}: texture {} does not fit TMEM ({} bytes{})".format(
            where, base.describe(), base.half, ", the lower half: colour-indexed texels" if base.ci else ""))
    if fx.mipmap and len(base.levels) < 2:
        raise MeshError("{}: 'mipmap': mksprite makes no mip levels of texture {}: its first level fills TMEM "
                        "already (mksprite counts a palette as 2 KB) or a side is under {}".format(
                            where, base.describe(), 2 * MKSPRITE_MIN_LEVEL_SIDE))
    if len(base.levels) > MAX_FX_LEVELS:
        raise MeshError("{}: texture {}: the engine draws at most {} mip levels".format(
            where, base.describe(), MAX_FX_LEVELS))
    fx.detail = None
    if "detail" in m:
        d = m["detail"]
        dwhere = where + ".detail"
        check_keys(d, DETAIL_KEYS, dwhere)
        if fx.mipmap:
            raise MeshError("{}: 'mipmap' and 'detail' on one material: the RDP's mode API has no combiner for both "
                            "(a detail texture needs the second cycle that mipmaps take); choose one".format(where))
        if mat.alpha_cutout:
            raise MeshError("{}: 'alpha_cutout' with a detail texture: it draws in 2-cycle mode, where the engine "
                            "keeps no cut-out".format(where))
        tex, size = parse_texture_ref(d, dwhere, assets_dir, "")
        if not all(is_pow2(c) for c in size):
            raise MeshError("{}: texture '{}' is {}x{}: a detail texture repeats, so its sides must be powers of two"
                            .format(dwhere, tex, size[0], size[1]))
        scale = d.get("scale", 1)
        lo, hi = limits["MATERIAL_FX_DETAIL_SCALE_MIN"], limits["MATERIAL_FX_DETAIL_SCALE_MAX"]
        if not (is_number(scale) and scale > 0 and math.isfinite(scale) and
                math.log2(scale) == int(math.log2(scale)) and lo <= int(math.log2(scale)) <= hi):
            raise MeshError("{}: 'scale' must be detail texels per base texel, a power of two from 1/{} to {}"
                            .format(dwhere, 2 ** -lo, 2 ** hi))
        dfmt, dmip = sprite_build(assets_dir, tex, dwhere)
        detail = TexInfo(tex, size, dfmt, dmip)
        if detail.ci != base.ci:
            raise MeshError("{}: the detail texture {} and the base {} must both be colour-indexed or neither "
                            "(one TLUT mode for both tiles)".format(dwhere, detail.describe(), base.describe()))
        if not pair_fits(base, detail):
            raise MeshError("{}: the base {} and the detail {} do not fit TMEM together ({} bytes{}, one palette "
                            "each)".format(where, base.describe(), detail.describe(), base.half,
                                           " for colour-indexed texels" if base.ci else ""))
        fx.detail = detail
        fx.detail_scale = int(math.log2(scale))
        fx.detail_scroll = parse_rates(d.get("scroll", [0, 0]), "scroll", dwhere, limits)
    elif fx.mipmap and mat.alpha_cutout:
        raise MeshError("{}: 'alpha_cutout' with mipmaps: they draw in 2-cycle mode, where the engine keeps no "
                        "cut-out".format(where))
    return fx


def check_keys(obj, allowed, where):
    if not isinstance(obj, dict):
        raise MeshError("{}: must be an object".format(where))
    unknown = sorted(set(obj) - allowed)
    if unknown:
        raise MeshError("{}: unknown keys {} (known: {})".format(where, unknown, ", ".join(sorted(allowed))))


def get_bool(obj, key, default, where):
    v = obj.get(key, default)
    if not isinstance(v, bool):
        raise MeshError("{}: '{}' must be true or false".format(where, key))
    return v


class Material:
    pass


def parse_material(m, where, assets_dir, warnings, limits):
    check_keys(m, MATERIAL_KEYS, where)
    # A material with effects is checked against its sprite's own format
    # (parse_effects); the others against RGBA16, the default
    effects = any(k in m for k in ("scroll", "detail", "mipmap")) or m.get("repeat") is True
    mat = Material()
    mat.name = m.get("name", "")
    if not isinstance(mat.name, str):
        raise MeshError("{}: 'name' must be a string".format(where))
    if mat.name:
        where = "{} ('{}')".format(where, mat.name)
    kind = m.get("type")
    if kind not in MAT_TYPES:
        raise MeshError("{}: 'type' must be one of {}".format(where, ", ".join(sorted(MAT_TYPES))))
    mat.type = MAT_TYPES[kind]
    mat.textured = kind == "textured"
    color = m.get("base_color")
    if not (isinstance(color, list) and len(color) == 3 and all(is_int(c) and 0 <= c <= 255 for c in color)):
        raise MeshError("{}: 'base_color' must be [r, g, b], sRGB bytes 0..255".format(where))
    mat.color = tuple(color)
    # Opacity (Phase 3 S8): the record stores 255 - alpha, so a file without
    # it, or written before S8, holds 0 there and loads opaque
    alpha = m.get("alpha", 255)
    if not (is_int(alpha) and 0 <= alpha <= 255):
        raise MeshError("{}: 'alpha' must be an opacity 0..255 (255 opaque)".format(where))
    mat.alpha = alpha
    mat.decal = get_bool(m, "decal", False, where)
    shading = m.get("shading", "flat")
    if shading not in SHADINGS:
        raise MeshError("{}: 'shading' must be one of {}".format(where, ", ".join(sorted(SHADINGS))))
    mat.shading = SHADINGS[shading]
    mat.alpha_cutout = get_bool(m, "alpha_cutout", False, where)
    mat.cull = get_bool(m, "backface_cull", True, where)
    mat.texture, mat.size = None, (0, 0)
    if mat.textured:
        tex = m.get("texture")
        if not isinstance(tex, str) or not NAME_RE.fullmatch(tex):
            raise MeshError("{}: 'texture' must be a sprite's base name (letters, digits, _ and -, "
                            "at most 31 characters), e.g. \"face_top\" for assets/face_top.png".format(where))
        size = m.get("texture_size")
        if not (isinstance(size, list) and len(size) == 2 and
                all(is_int(c) and 1 <= c <= MAX_TEXTURE_SIDE for c in size)):
            raise MeshError("{}: 'texture_size' must be [width, height] in texels, each 1..{}"
                            .format(where, MAX_TEXTURE_SIDE))
        w, h = size
        if tmem_bytes(w, h) > TMEM_BYTES and not effects:
            raise MeshError("{}: texture '{}' is {}x{}: {} bytes of TMEM as RGBA16 (rows padded to {} bytes), "
                            "over the {} bytes of TMEM"
                            .format(where, tex, w, h, tmem_bytes(w, h), TMEM_ROW_BYTES, TMEM_BYTES))
        png = os.path.join(assets_dir, tex + ".png")
        if not os.path.isfile(png):
            raise MeshError("{}: texture '{}': no such file {}".format(where, tex, shown(png)))
        pw, ph = png_size(png)
        if (pw, ph) != (w, h):
            raise MeshError("{}: 'texture_size' is [{}, {}] but {} is {}x{}"
                            .format(where, w, h, shown(png), pw, ph))
        mat.texture, mat.size = tex, (w, h)
    else:
        for key in ("texture", "texture_size"):
            if key in m:
                raise MeshError("{}: '{}' is only for a textured material".format(where, key))
        if mat.alpha_cutout:
            # Not written: on a flat material it would still switch mesh_draw()
            # to alpha compare, which discards fully fogged pixels
            warnings.append("{}: alpha_cutout has no effect on a flat material (not written)".format(where))
            mat.alpha_cutout = False
    mat.fx = parse_effects(m, mat, where, assets_dir, limits)
    return mat


def sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


class Group:
    pass


def parse_group(g, where, materials, warnings):
    check_keys(g, GROUP_KEYS, where)
    grp = Group()
    mi = g.get("material")
    if not is_int(mi) or not 0 <= mi < len(materials):
        raise MeshError("{}: 'material' must be a material index, 0..{}".format(where, len(materials) - 1))
    grp.material = mi
    mat = materials[mi]
    verts = g.get("vertices")
    if not isinstance(verts, list) or not verts:
        raise MeshError("{}: 'vertices' must be a non-empty list".format(where))
    grp.vertices = []
    uv_outside = False
    for k, v in enumerate(verts):
        vw = "{}.vertices[{}]".format(where, k)
        if not isinstance(v, list) or len(v) != 8:
            raise MeshError("{}: a vertex is [px, py, pz, nx, ny, nz, s, t]".format(vw))
        f = tuple(to_f32(x, vw) for x in v)
        if any(abs(c) > MAX_POSITION for c in f[0:3]):
            raise MeshError("{}: position ({:g}, {:g}, {:g}) is outside -{:d}..{:d}"
                            .format(vw, f[0], f[1], f[2], int(MAX_POSITION), int(MAX_POSITION)))
        if any(abs(c) > MAX_TEXCOORD for c in f[6:8]):
            raise MeshError("{}: texture coordinates ({:g}, {:g}) are outside -{:d}..{:d}"
                            .format(vw, f[6], f[7], int(MAX_TEXCOORD), int(MAX_TEXCOORD)))
        n = f[3:6]
        length = math.sqrt(dot(n, n))
        if abs(length - 1.0) > NORMAL_TOLERANCE:
            raise MeshError("{}: normal ({:g}, {:g}, {:g}) has length {:g}, not 1 (within {:g})"
                            .format(vw, n[0], n[1], n[2], length, NORMAL_TOLERANCE))
        if mat.textured:
            s, t = f[6], f[7]
            if abs(s) >= RDP_TEXCOORD_LIMIT or abs(t) >= RDP_TEXCOORD_LIMIT:
                raise MeshError("{}: texture coordinates ({:g}, {:g}) are outside the RDP's range "
                                "(s10.5: -1024..1024 texels)".format(vw, s, t))
            w, h = mat.size
            uv_outside |= not (-UV_SLACK <= s <= w + UV_SLACK and -UV_SLACK <= t <= h + UV_SLACK)
        grp.vertices.append(f)
    if uv_outside and mat.fx is None:       # a texture with effects repeats (Phase 3 S11b)
        warnings.append("{}: texture coordinates outside 0..{} x 0..{}: the sprite is clamped there, not tiled "
                        "(a material with \"repeat\": true tiles it)".format(where, mat.size[0], mat.size[1]))

    tris = g.get("triangles")
    if not isinstance(tris, list) or not tris:
        raise MeshError("{}: 'triangles' must be a non-empty list".format(where))
    nv = len(grp.vertices)
    used = [False] * nv
    grp.triangles = []
    for k, tri in enumerate(tris):
        tw = "{}.triangles[{}]".format(where, k)
        if not (isinstance(tri, list) and len(tri) == 3 and all(is_int(i) for i in tri)):
            raise MeshError("{}: a triangle is [i, j, k], indices into the group's vertices".format(tw))
        for i in tri:
            if not 0 <= i < nv:
                raise MeshError("{}: index {} out of range (the group has {} vertices, 0..{})"
                                .format(tw, i, nv, nv - 1))
        tw = "{} [{} {} {}]".format(tw, *tri)
        if len(set(tri)) < 3:
            raise MeshError("{}: degenerate triangle (a vertex repeats)".format(tw))
        p = [grp.vertices[i][0:3] for i in tri]
        e1, e2, e3 = sub(p[1], p[0]), sub(p[2], p[0]), sub(p[2], p[1])
        c = cross(e1, e2)
        longest = max(dot(e1, e1), dot(e2, e2), dot(e3, e3))
        if longest == 0.0 or math.sqrt(dot(c, c)) <= DEGENERATE_RATIO * longest:
            raise MeshError("{}: degenerate triangle (no area)".format(tw))
        navg = [sum(grp.vertices[i][3 + a] for i in tri) for a in range(3)]
        if dot(c, navg) <= 0.0:
            raise MeshError("{}: wound clockwise seen from the side its vertex normals point to (front faces "
                            "are counter-clockwise seen from outside): swap two indices, or flip the normals"
                            .format(tw))
        for i in tri:
            used[i] = True
        grp.triangles.append(tuple(tri))
    unused = [i for i in range(nv) if not used[i]]
    if unused:
        raise MeshError("{}: vertices {} are not used by any triangle".format(where, unused[:8]))
    return grp


# --- Group split (mesh_finalize) ---
#
# docs/MESH_SYSTEM.md "Vertex ranges" specifies it; mesh_build.c's
# split_sequential(), split_grow() and rebuild_groups() are the same steps in
# C, and the host tests check that both make the same bytes. Integers only,
# ties by triangle order: no dict order or float comparison decides anything.

def split_sequential(idx, max_verts):
    """The sequential cut: the triangles in order, a new part at the triangle
    that would take the part past max_verts. Returns (part of each triangle,
    parts, vertices of all parts)."""
    part, held, parts, verts = [], [], 0, 0
    for t in range(len(idx) // 3):
        tri = idx[3 * t:3 * t + 3]
        need = sum(1 for k in range(3) if tri[k] not in held and tri[k] not in tri[:k])
        if parts == 0 or len(held) + need > max_verts:
            verts += len(held)
            held = []
            parts += 1
        for v in tri:
            if v not in held:
                held.append(v)
        part.append(parts - 1)
    return part, parts, verts + len(held)


def split_grow(idx, max_verts):
    """Growth: a part starts at the free triangle whose corners have the fewest
    free triangles left (live), then takes, one at a time, the free triangle
    with the fewest corners not in the part, then the least live summed over
    its corners in the part, then the first; until none fits. Returns (part of
    each triangle, parts, vertices of all parts)."""
    tris = len(idx) // 3
    live, mark = {}, {}
    for v in idx:
        live[v] = live.get(v, 0) + 1
    part = [-1] * tris
    parts = verts = 0
    left = tris
    while left:
        p = parts
        parts += 1
        t, best = -1, None
        for u in range(tris):
            if part[u] < 0:
                s = live[idx[3 * u]] + live[idx[3 * u + 1]] + live[idx[3 * u + 2]]
                if best is None or s < best:
                    t, best = u, s
        held = 0
        while t >= 0:
            for v in idx[3 * t:3 * t + 3]:
                if mark.get(v) != p:
                    mark[v] = p
                    held += 1
                live[v] -= 1
            part[t] = p
            left -= 1
            t, bkey = -1, None
            for u in range(tris):
                if part[u] >= 0:
                    continue
                c = idx[3 * u:3 * u + 3]
                fresh = sum(1 for k in range(3) if mark.get(c[k]) != p and c[k] not in c[:k])
                if held + fresh > max_verts:
                    continue
                key = (fresh, sum(live[v] for v in c if mark.get(v) == p))
                if bkey is None or key < bkey:
                    t, bkey = u, key
        verts += held
    return part, parts, verts


def split_plan(groups_idx, max_verts, max_groups, max_vertices):
    """The parts of a mesh's groups (each group's indices, global), as
    mesh_finalize() chooses them: a group within max_verts is one part; a
    larger one takes growth when growth needs at most max_groups parts and
    fewer parts than the cut, or as many and fewer vertices, else the cut; and
    if those choices take the mesh past max_vertices, every group where growth
    uses more vertices than the cut takes the cut. Returns, per group, (part of
    each triangle or None for one part, parts, vertices)."""
    cuts = [split_sequential(idx, max_verts) for idx in groups_idx]
    grown = [split_grow(idx, max_verts) if c[1] > 1 else None for idx, c in zip(groups_idx, cuts)]
    use = [g is not None and g[1] <= max_groups and g[1:] < c[1:] for c, g in zip(cuts, grown)]
    if sum((g if u else c)[2] for c, g, u in zip(cuts, grown, use)) > max_vertices:
        use = [u and g[2] <= c[2] for c, g, u in zip(cuts, grown, use)]
    return [g if u else (c if c[1] > 1 else (None,) + c[1:]) for c, g, u in zip(cuts, grown, use)]


def split_groups(groups, vertices, indices, max_verts, max_groups, max_vertices):
    """mesh_finalize()'s rebuild_groups() (src/render/mesh_build.c), step for
    step: each group is cut into parts (split_plan), each part's vertices are
    copied in the order its triangles first use them and its indices
    rewritten; a part is a group with the source group's material, its
    triangles in their order. groups: (material, index_start, index_count).
    Returns (groups as (material, vertex_start, vertex_count, index_start,
    index_count), vertices, indices); the limits are checked by the caller."""
    nv, ni, ng = [], [], []
    plan = split_plan([indices[i:i + n] for _, i, n in groups], max_verts, max_groups, max_vertices)
    for (mat, istart, icount), (part_of, parts, _) in zip(groups, plan):
        idx = indices[istart:istart + icount]
        for p in range(max(parts, 1)):
            vstart, istart_p = len(nv), len(ni)
            local_src = []              # source vertex of each local vertex
            for t in range(icount // 3):
                if part_of is not None and part_of[t] != p:
                    continue
                for v in idx[3 * t:3 * t + 3]:
                    if v not in local_src:
                        local_src.append(v)
                        nv.append(vertices[v])
                    ni.append(vstart + local_src.index(v))
            ng.append((mat, vstart, len(local_src), istart_p, len(ni) - istart_p))
    return ng, nv, ni


# --- Build ---

def build(doc, src, limits, assets_dir, warnings=None, notes=None, layout=None, verbose=False):
    """Validate a parsed JSON source and return the MSH1 bytes. With a layout
    (read_layout), a note says what the mesh's geometry block costs when a
    group was split, when the block does not fit the colour window, or always
    (verbose)."""
    warnings = warnings if warnings is not None else []
    notes = notes if notes is not None else []
    check_keys(doc, TOP_KEYS, src)
    if doc.get("format") != SOURCE_FORMAT:
        raise MeshError("{}: \"format\" must be \"{}\"".format(src, SOURCE_FORMAT))
    version = doc.get("version")
    if not is_int(version) or version != SOURCE_VERSION:
        raise MeshError("{}: \"version\" {!r} is not one this tool reads ({})".format(src, version, SOURCE_VERSION))
    name = doc.get("name")
    if not isinstance(name, str) or not NAME_RE.fullmatch(name):
        raise MeshError("{}: \"name\" must be letters, digits, _ and -, at most 31 characters".format(src))
    source = doc.get("source", {})
    if not isinstance(source, dict) or not all(isinstance(v, str) for v in source.values()):
        raise MeshError("{}: \"source\" must be an object of strings".format(src))

    mats_src = doc.get("materials")
    if not isinstance(mats_src, list) or not mats_src:
        raise MeshError("{}: \"materials\" must be a non-empty list".format(src))
    if len(mats_src) > limits["MESH_MAX_MATERIALS"]:
        raise MeshError("{}: {} materials (max {}, MESH_MAX_MATERIALS)"
                        .format(src, len(mats_src), limits["MESH_MAX_MATERIALS"]))
    materials = [parse_material(m, "{}: materials[{}]".format(src, i), assets_dir, warnings, limits)
                 for i, m in enumerate(mats_src)]

    groups_src = doc.get("groups")
    if not isinstance(groups_src, list) or not groups_src:
        raise MeshError("{}: \"groups\" must be a non-empty list (a mesh needs at least one triangle)".format(src))
    groups = [parse_group(g, "{}: groups[{}]".format(src, i), materials, warnings)
              for i, g in enumerate(groups_src)]

    used = {g.material for g in groups}
    for i, m in enumerate(materials):
        if i not in used:
            raise MeshError("{}: materials[{}]{} is not used by any group"
                            .format(src, i, " ('{}')".format(m.name) if m.name else ""))
    # Translucency (Phase 3 S8): what the engine will do differently from
    # what the file seems to ask for, as notes (the build goes on)
    for i, m in enumerate(materials):
        if m.alpha < 255 and m.alpha_cutout:
            notes.append("{}: materials[{}]{}: alpha_cutout is ignored while the material is translucent "
                         "(alpha {}): a texel of alpha 0 blends to nothing anyway"
                         .format(src, i, " ('{}')".format(m.name) if m.name else "", m.alpha))
    seen_translucent = None
    for i, g in enumerate(groups):
        if materials[g.material].alpha < 255:
            seen_translucent = i if seen_translucent is None else seen_translucent
        elif seen_translucent is not None:
            notes.append("{}: groups[{}] is opaque and follows the translucent groups[{}]: the mesh draws its "
                         "groups in order, so this one paints over that glass where it lies behind it; put "
                         "opaque groups first (docs/RENDERING.md, \"Transparency\")".format(src, i, seen_translucent))
            break
    if len({m.cull for m in materials}) > 1:
        raise MeshError("{}: the materials disagree on backface_cull ({}): the engine has one flag per mesh"
                        .format(src, ", ".join("{}={}".format(m.name or i, str(m.cull).lower())
                                               for i, m in enumerate(materials))))

    # The mesh as the C builder would hold it: each group's vertices after the
    # previous group's, triangle indices made global
    vertices, indices, ranges = [], [], []
    for g in groups:
        base, istart = len(vertices), len(indices)
        vertices.extend(g.vertices)
        for tri in g.triangles:
            indices.extend(base + i for i in tri)
        ranges.append((g.material, base, len(g.vertices), istart, len(indices) - istart))
    if len(indices) > limits["MESH_MAX_INDICES"]:
        raise MeshError("{}: {} triangles = {} indices (max {}, MESH_MAX_INDICES)"
                        .format(src, len(indices) // 3, len(indices), limits["MESH_MAX_INDICES"]))

    # Every vertex is used, so a group's range is tight unless it is too big;
    # mesh_finalize() leaves tight meshes alone and rebuilds all groups otherwise
    max_gv = limits["MESH_GROUP_MAX_VERTS"]
    split = [i for i, g in enumerate(groups) if len(g.vertices) > max_gv]
    after = fix = ""
    if split:
        indices_before = indices
        new_ranges, vertices, indices = split_groups([(r[0], r[3], r[4]) for r in ranges], vertices, indices,
                                                     max_gv, limits["MESH_MAX_GROUPS"], limits["MESH_MAX_VERTICES"])
        for i in split:
            lo, hi = ranges[i][3], ranges[i][3] + ranges[i][4]      # a group's parts keep its index range
            sizes = [r[2] for r in new_ranges if lo <= r[3] < hi]
            _, seq_parts, seq_verts = split_sequential(indices_before[lo:hi], max_gv)
            how = ("cut in triangle order" if (len(sizes), sum(sizes)) == (seq_parts, seq_verts) else
                   "grown over adjacent triangles; cut in triangle order it would be {} groups and {} vertices"
                   .format(seq_parts, seq_verts))
            copies = sum(sizes) - len(groups[i].vertices)
            notes.append("{}: groups[{}] has {} vertices, more than the {} a face group may use: split into {} "
                         "groups of {} vertices, {} ({})"
                         .format(src, i, len(groups[i].vertices), max_gv, len(sizes),
                                 sizes[0] if len(set(sizes)) == 1 else " + ".join(map(str, sizes)),
                                 "{} of them copies of vertices on the seams".format(copies) if copies
                                 else "no vertex copied", how))
        ranges = new_ranges
        shown_split = ", ".join(str(i) for i in split[:8]) + (", ..." if len(split) > 8 else "")
        after = " after splitting groups to {} vertices (groups over it: {})".format(max_gv, shown_split)
        fix = ("; each part of a split group holds at most {} vertices, so give the large groups fewer vertices "
               "(merge smooth vertices, use fewer flat faces) or split the object into two meshes".format(max_gv))
    if len(ranges) > limits["MESH_MAX_GROUPS"]:
        raise MeshError("{}: {} face groups (max {}, MESH_MAX_GROUPS){}: a group is one material, or one plane "
                        "of a flat material; use fewer materials or planes{}"
                        .format(src, len(ranges), limits["MESH_MAX_GROUPS"], after,
                                fix or ", or split the object into two meshes"))
    if len(vertices) > limits["MESH_MAX_VERTICES"]:
        raise MeshError("{}: {} vertices (max {}, MESH_MAX_VERTICES){}: flat faces need their own vertices, "
                        "smooth ones share them; use fewer faces or split the object into two meshes"
                        .format(src, len(vertices), limits["MESH_MAX_VERTICES"], after))

    # What the mesh costs once loaded: its geometry block and where it sits
    if layout is not None:
        nbytes = block_bytes(layout, len(materials), len(ranges), len(vertices), len(indices),
                             sum(1 for m in materials if m.fx is not None))
        where, hint = describe_block(layout, nbytes)
        if split or hint or verbose:
            notes.append("{}: {} groups, {} vertices, {} triangles: a geometry block of {:,} bytes, {}{}"
                         .format(src, len(ranges), len(vertices), len(indices) // 3, nbytes, where,
                                 "; " + hint if hint else ""))

    return pack(name, materials, ranges, vertices, indices, materials[0].cull)


def pack(name, materials, ranges, vertices, indices, cull):
    strings = bytearray()
    offsets = {}

    def add(s):
        if s not in offsets:
            offsets[s] = len(strings)
            strings.extend(s.encode("ascii") + b"\0")
        return offsets[s]

    add(name)                           # offset 0: the mesh's name
    body = bytearray()
    effects = []                        # Phase 3 S11b: byte 11 numbers a material's record, 1, 2 ...
    for m in materials:
        flags = ((MAT_FLAG_CUTOUT if m.alpha_cutout else 0) | (MAT_FLAG_CULL if m.cull else 0) |
                 (MAT_FLAG_DECAL if m.decal else 0))
        if m.textured:
            tex, w1, h1 = add(m.texture), m.size[0] - 1, m.size[1] - 1
        else:
            tex, w1, h1 = NONE16, 0, 0
        if m.fx is not None:
            effects.append(m.fx)
        body += struct.pack(">BBBBBBHBBBB", m.type, m.shading, flags, m.color[0], m.color[1], m.color[2],
                            tex, w1, h1, 255 - m.alpha, len(effects) if m.fx is not None else 0)
    for fx in effects:
        d = fx.detail
        if d is not None:
            dtex, dw1, dh1, dscale, dscroll = add(d.name), d.size[0] - 1, d.size[1] - 1, fx.detail_scale, fx.detail_scroll
        else:
            dtex, dw1, dh1, dscale, dscroll = NONE16, 0, 0, 0, [0, 0]
        body += struct.pack(">hhhhHBBbBH", fx.scroll[0], fx.scroll[1], dscroll[0], dscroll[1], dtex, dw1, dh1, dscale,
                            FX_FLAG_MIPMAP if fx.mipmap else 0, 0)
    for mat, vstart, vcount, istart, icount in ranges:
        body += struct.pack(">BBHHHI", mat, vcount, vstart, istart, icount, 0)
    for v in vertices:
        body += struct.pack(">8f", *v)
    body += struct.pack(">{}H".format(len(indices)), *indices)
    if len(indices) % 2:
        body += b"\0\0"                 # the string table starts 4-byte aligned
    if len(strings) > MAX_STRING_BYTES:
        raise MeshError("string table of {} bytes (max {})".format(len(strings), MAX_STRING_BYTES))
    body += strings
    header = MSH1_MAGIC + struct.pack(">HHHHHHII", MSH1_VERSION,
                                      (HEADER_FLAG_CULL if cull else 0) | (HEADER_FLAG_EFFECTS if effects else 0),
                                      len(materials), len(ranges), len(vertices), len(indices),
                                      len(strings), zlib.crc32(bytes(body)) & 0xFFFFFFFF)
    assert len(header) == HEADER_BYTES
    return bytes(header + body)


def build_file(src, dst, assets_dir, mesh_h, hot_h=DEFAULT_HOT_H, verbose=False):
    limits = read_limits(mesh_h)
    layout = read_layout(mesh_h, hot_h)
    try:
        doc = load_json(src)
    except json.JSONDecodeError as e:
        raise MeshError("{}:{}:{}: JSON error: {}".format(src, e.lineno, e.colno, e.msg))
    except OSError as e:
        raise MeshError("{}: {}".format(src, e.strerror))
    warnings, notes = [], []
    data = build(doc, src, limits, assets_dir, warnings, notes, layout, verbose)
    for w in warnings:
        print("warning: " + w, file=sys.stderr)
    for n in notes:
        print("note: " + n, file=sys.stderr)
    # Written whole or not at all: a failed build leaves no half file for make
    out_dir = os.path.dirname(os.path.abspath(dst))
    fd, tmp = tempfile.mkstemp(dir=out_dir, prefix=".mesh_build.")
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

def _png(w, h):
    """A w x h RGBA PNG (stdlib only)."""
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)
    raw = b"".join(b"\0" + b"\xff\x80\x00\xff" * w for _ in range(h))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


def _quad(material=0, y=0.0, uv=(0.0, 0.0)):
    """A unit quad facing +Y (counter-clockwise seen from above)."""
    s, t = uv
    return {"material": material,
            "vertices": [[0, y, 0, 0, 1, 0, s, t], [0, y, 1, 0, 1, 0, s, t + 8],
                         [1, y, 1, 0, 1, 0, s + 8, t + 8], [1, y, 0, 0, 1, 0, s + 8, t]],
            "triangles": [[0, 1, 2], [0, 2, 3]]}


def _fan(n):
    """A centre and n rim vertices in the XZ plane, facing +Y: one group of n + 1 vertices."""
    verts = [[0, 0, 0, 0, 1, 0, 0, 0]]
    for i in range(n):
        a = 2 * math.pi * i / n
        verts.append([math.cos(a), 0, math.sin(a), 0, 1, 0, 0, 0])
    return {"material": 0, "vertices": verts,
            "triangles": [[0, 1 + (i + 1) % n, 1 + i] for i in range(n)]}


def _icosphere(freq, order="vertex"):
    """A smooth unit icosphere, each of the icosahedron's 20 faces cut into
    freq * freq triangles: 42 vertices and 80 triangles at freq 2, 162 and 320
    at freq 4; one group, normals = positions. order "vertex" lists the
    triangles by their lowest vertex (as an exporter that walks the vertices
    does; the sequential cut makes 3 groups of 92 vertices of freq 2), "face"
    face by face. Also tests/host/data/make_split_meshes.py's source."""
    g = (1 + 5 ** 0.5) / 2
    corners = [(-1, g, 0), (1, g, 0), (-1, -g, 0), (1, -g, 0), (0, -1, g), (0, 1, g), (0, -1, -g), (0, 1, -g),
               (g, 0, -1), (g, 0, 1), (-g, 0, -1), (-g, 0, 1)]
    faces = [(0, 11, 5), (0, 5, 1), (0, 1, 7), (0, 7, 10), (0, 10, 11), (1, 5, 9), (5, 11, 4), (11, 10, 2),
             (10, 7, 6), (7, 1, 8), (3, 9, 4), (3, 4, 2), (3, 2, 6), (3, 6, 8), (3, 8, 9), (4, 9, 5), (2, 4, 11),
             (6, 2, 10), (8, 6, 7), (9, 8, 1)]
    points, ids, tris = [], {}, []
    for c, p in enumerate(corners):         # the icosahedron's corners first, then the points between
        s = math.sqrt(sum(x * x for x in p))
        ids[((c, freq),)] = c
        points.append([x / s for x in p])
    for face in faces:
        at = {}
        for i in range(freq + 1):
            for j in range(freq + 1 - i):
                w = {face[0]: i, face[1]: j, face[2]: freq - i - j}
                key = tuple(sorted((c, n) for c, n in w.items() if n))   # shared by the faces on an edge
                if key not in ids:
                    p = [sum(n * corners[c][a] for c, n in w.items()) for a in range(3)]
                    s = math.sqrt(sum(x * x for x in p))
                    ids[key] = len(points)
                    points.append([x / s for x in p])
                at[i, j] = ids[key]
        for i in range(freq):
            for j in range(freq - i):
                tris.append((at[i, j], at[i + 1, j], at[i, j + 1]))
                if i + j < freq - 1:
                    tris.append((at[i + 1, j], at[i + 1, j + 1], at[i, j + 1]))
    if order == "vertex":
        tris = [t for _, _, t in sorted((min(t), k, t) for k, t in enumerate(tris))]
    return {"material": 0, "vertices": [p + p + [0, 0] for p in points], "triangles": [list(t) for t in tris]}


def _torus(rings, sides, radius=2.0, tube=0.5):
    """A smooth torus, its triangles ring by ring: one group of rings * sides
    vertices, which the sequential cut splits better than growth (12 x 8: 4
    groups of 32, against growth's 5 groups and 146 vertices)."""
    verts = []
    for i in range(rings):
        a = 2 * math.pi * i / rings
        for j in range(sides):
            b = 2 * math.pi * j / sides
            n = [math.cos(a) * math.cos(b), math.sin(b), math.sin(a) * math.cos(b)]
            c = [radius * math.cos(a), 0.0, radius * math.sin(a)]
            verts.append([c[k] + tube * n[k] for k in range(3)] + n + [0, 0])
    v = lambda i, j: (i % rings) * sides + j % sides
    tris = []
    for i in range(rings):
        for j in range(sides):
            tris += [[v(i, j), v(i, j + 1), v(i + 1, j + 1)], [v(i, j), v(i + 1, j + 1), v(i + 1, j)]]
    return {"material": 0, "vertices": verts, "triangles": tris}


def _flat(name="m", **extra):
    m = {"name": name, "type": "flat", "base_color": [10, 20, 30]}
    m.update(extra)
    return m


def _doc(materials, groups, **extra):
    d = {"format": SOURCE_FORMAT, "version": 1, "name": "test", "materials": materials, "groups": groups}
    d.update(extra)
    return d


def _read_msh1(data):
    """An independent reading of the header and records, for the self-test."""
    assert data[:4] == MSH1_MAGIC
    ver, flags, m, g, v, i, s, crc = struct.unpack(">HHHHHHII", data[4:24])
    off = HEADER_BYTES
    mats = [struct.unpack(">BBBBBBHBBBB", data[off + k * 12:off + k * 12 + 12]) for k in range(m)]
    off += 12 * m
    e = sum(1 for r in mats if r[10])
    assert (e > 0) == bool(flags & HEADER_FLAG_EFFECTS)
    fxs = [struct.unpack(">hhhhHBBbBH", data[off + k * 16:off + k * 16 + 16]) for k in range(e)]
    off += 16 * e
    grps = [struct.unpack(">BBHHHI", data[off + k * 12:off + k * 12 + 12]) for k in range(g)]
    off += 12 * g
    verts = [struct.unpack(">8f", data[off + k * 32:off + k * 32 + 32]) for k in range(v)]
    off += 32 * v
    idx = list(struct.unpack(">{}H".format(i), data[off:off + 2 * i]))
    off += (2 * i + 3) & ~3
    strings = data[off:]
    assert len(strings) == s, (len(strings), s)
    assert zlib.crc32(data[HEADER_BYTES:]) & 0xFFFFFFFF == crc
    return {"version": ver, "flags": flags, "materials": mats, "effects": fxs, "groups": grps, "vertices": verts,
            "indices": idx, "strings": strings}


FX_LIMITS_DEFAULT = {"MATERIAL_FX_RATE_ONE": 16, "MATERIAL_FX_RATE_MAX": 32767, "MATERIAL_FX_DETAIL_SCALE_MIN": -10,
                     "MATERIAL_FX_DETAIL_SCALE_MAX": 5}


def selftest():
    limits = {"MESH_MAX_VERTICES": 512, "MESH_MAX_INDICES": 1024, "MESH_MAX_MATERIALS": 8,
              "MESH_MAX_GROUPS": 16, "MESH_GROUP_MAX_VERTS": 32}
    limits.update(FX_LIMITS_DEFAULT)
    with tempfile.TemporaryDirectory() as tmp:
        with open(os.path.join(tmp, "wide.png"), "wb") as f:
            f.write(_png(16, 8))
        with open(os.path.join(tmp, "big.png"), "wb") as f:
            f.write(_png(64, 64))

        def run(doc, warnings=None, notes=None):
            return build(doc, "t.json", limits, tmp, warnings, notes)

        # A flat quad: layout, sizes, CRC, determinism
        doc = _doc([_flat()], [_quad()])
        data = run(doc)
        assert data == run(doc), "output must be deterministic"
        f = _read_msh1(data)
        assert f["version"] == 1 and f["flags"] == HEADER_FLAG_CULL
        assert f["materials"] == [(0, 0, MAT_FLAG_CULL, 10, 20, 30, NONE16, 0, 0, 0, 0)], f["materials"]
        assert f["groups"] == [(0, 4, 0, 0, 6, 0)], f["groups"]
        assert f["indices"] == [0, 1, 2, 0, 2, 3] and f["strings"] == b"test\0"
        assert len(data) == 24 + 12 + 12 + 4 * 32 + 12 + 5
        assert f["vertices"][1] == (0.0, 0.0, 1.0, 0.0, 1.0, 0.0, 0.0, 8.0)

        # Textured (non-square), smooth, cut-out, no culling; a second group
        # with an odd index count pads the index section
        tex = {"name": "leaf", "type": "textured", "texture": "wide", "texture_size": [16, 8],
               "base_color": [255, 255, 255], "shading": "smooth", "alpha_cutout": True, "backface_cull": False}
        tri = {"material": 1, "vertices": [[0, 1, 0, 0, 1, 0, 0, 0], [0, 1, 1, 0, 1, 0, 0, 0],
                                           [1, 1, 1, 0, 1, 0, 0, 0]], "triangles": [[0, 1, 2]]}
        doc = _doc([tex, _flat(backface_cull=False)], [_quad(0), tri], name="leafy")
        f = _read_msh1(run(doc))
        assert f["flags"] == 0
        assert f["materials"][0] == (1, 1, MAT_FLAG_CUTOUT, 255, 255, 255, 6, 15, 7, 0, 0), f["materials"][0]
        assert f["strings"] == b"leafy\0wide\0"
        assert f["groups"][1] == (1, 3, 4, 6, 3, 0) and len(f["indices"]) == 9

        # A group over the vertex cache's size is split like mesh_finalize():
        # a fan of 40 triangles fills 32 vertices with its first 30 triangles,
        # the other 10 start a group of their own (12 vertices, the shared
        # centre and rim vertex copied)
        notes = []
        f = _read_msh1(run(_doc([_flat()], [_fan(40)]), notes=notes))
        assert [(g[1], g[2], g[3], g[4]) for g in f["groups"]] == [(32, 0, 0, 90), (12, 32, 90, 30)], f["groups"]
        assert len(f["vertices"]) == 44 and "split into 2 groups" in notes[0], notes
        # ... while tight groups keep their vertex order (no rebuild)
        f = _read_msh1(run(_doc([_flat()], [_fan(20)])))
        assert f["indices"][:3] == [0, 2, 1] and len(f["groups"]) == 1

        # Growth (Phase 3 S12c): a smooth 42-vertex icosphere, listed by lowest
        # vertex, takes 3 groups and 92 vertices cut in triangle order, 2
        # groups of 32 + 21 grown (the least for two parts: 52, through a
        # 10-vertex seam). Every part within the limit, every triangle kept
        # with its corners in order, the same bytes every time.
        smooth = _flat(shading="smooth")

        def corners(f):
            out = []
            for g in f["groups"]:
                ix = f["indices"][g[3]:g[3] + g[4]]
                out += [tuple(f["vertices"][v] for v in ix[k:k + 3]) for k in range(0, len(ix), 3)]
            return sorted(out)

        for order in ("vertex", "face"):
            ico = _icosphere(2, order)
            assert len(ico["vertices"]) == 42 and len(ico["triangles"]) == 80
            notes = []
            data = run(_doc([smooth], [ico]), notes=notes)
            assert data == run(_doc([smooth], [ico])), "the split must be deterministic"
            f = _read_msh1(data)
            assert [g[1] for g in f["groups"]] == [32, 21] and len(f["vertices"]) == 53, f["groups"]
            want = sorted(tuple(tuple(to_f32(x, "") for x in ico["vertices"][v]) for v in t) for t in ico["triangles"])
            assert corners(f) == want, "every triangle kept, corners in order"
            assert "grown over adjacent triangles" in notes[0] and "11 of them copies" in notes[0], notes
            if order == "vertex":
                assert "it would be 3 groups and 92 vertices" in notes[0], notes
        assert split_sequential([v for t in _icosphere(2)["triangles"] for v in t], 32)[1:] == (3, 92)
        # 162 vertices: 8 groups of at most 32 (the sequential cut: 10 groups, 312)
        f = _read_msh1(run(_doc([smooth], [_icosphere(4)])))
        assert len(f["groups"]) == 8 and len(f["vertices"]) == 247 and max(g[1] for g in f["groups"]) == 32
        # A torus listed ring by ring is cut better in triangle order (4 x 32)
        # than grown (5 groups, 146 vertices): the cut stays
        notes = []
        f = _read_msh1(run(_doc([smooth], [_torus(12, 8)]), notes=notes))
        assert [g[1] for g in f["groups"]] == [32] * 4 and "cut in triangle order" in notes[0], notes
        assert split_grow([v for t in _torus(12, 8)["triangles"] for v in t], 32)[1:] == (5, 146)

        # The mesh-wide vertex limit: in this group growth saves a part but adds
        # a vertex (3 parts and 63 vertices cut, 2 and 64 grown). Under a limit
        # of 63 the cut is kept; with a second group (the icosphere: growth
        # 53, cut 92) only the group whose growth adds vertices goes back.
        # (With the default limits, 16 groups of 32 cannot pass 512 vertices.)
        case = [[0, 28, 30], [47, 12, 31], [0, 50, 48], [8, 6, 24], [41, 3, 28], [42, 29, 5], [32, 15, 2],
                [5, 36, 26], [10, 52, 4], [52, 47, 15], [48, 0, 46], [42, 52, 3], [41, 23, 6], [2, 44, 29],
                [6, 13, 17], [44, 24, 1], [15, 29, 1], [49, 33, 37], [27, 45, 22], [6, 49, 29], [28, 34, 26],
                [38, 15, 27], [11, 38, 51], [34, 11, 26], [44, 33, 26], [18, 23, 21], [40, 36, 7], [45, 27, 36],
                [11, 45, 34], [54, 43, 36], [30, 25, 9], [30, 22, 32], [38, 39, 11], [39, 11, 49], [52, 44, 9],
                [9, 34, 37], [2, 20, 14]]
        case_idx = [v for t in case for v in t]
        ico_idx = [100 + v for t in _icosphere(2)["triangles"] for v in t]
        assert split_sequential(case_idx, 32)[1:] == (3, 63) and split_grow(case_idx, 32)[1:] == (2, 64)
        assert split_plan([case_idx], 32, 16, 512)[0][1:] == (2, 64)
        assert split_plan([case_idx], 32, 16, 63)[0][1:] == (3, 63)
        assert [p[1:] for p in split_plan([ico_idx, case_idx], 32, 16, 116)] == [(2, 53), (3, 63)]
        assert [p[1:] for p in split_plan([ico_idx, case_idx], 32, 16, 117)] == [(2, 53), (2, 64)]
        # Triangles with a repeated corner (the C builder accepts them; the
        # same list is in tests/host/test_mesh_split.c): a 40-triangle fan
        # listed with stride 7, three such triangles among them
        fan = [(0, 1 + (i + 1) % 40, 1 + i) for i in range(40)]
        rep = [fan[(7 * k) % 40] for k in range(40)]
        rep.insert(5, (0, 0, 9))
        rep.insert(17, (12, 12, 12))
        rep.insert(30, (3, 4, 3))
        rep_idx = [v for t in rep for v in t]
        assert split_sequential(rep_idx, 32)[1:] == (3, 84) and split_plan([rep_idx], 32, 16, 512)[0][1:] == (2, 44)

        # What a mesh costs, from the engine's layout: notes only when a group
        # was split or the block leaves the window, unless verbose
        layout = {"MeshDraw": 48, "MeshFaceGroup": 48, "Material": 12, "MeshVertex": 32, "MESH_BLOCK_ALIGN": 16,
                  "ENGINE_GEOMETRY_COLOUR_LO": 0x520, "ENGINE_GEOMETRY_COLOUR_HI": 0xF20,
                  "ENGINE_GEOMETRY_COLOUR_MAX": 0x1120, "ENGINE_DCACHE_BYTES": 0x2000}
        assert block_bytes(layout, 1, 2, 53, 240) == 2336           # 160 + 53 * 32 + 480
        assert describe_block(layout, 2560)[1] is None and "own" in describe_block(layout, 2576)[0]
        assert "runs 16 bytes past 0x1120" in describe_block(layout, 3088)[0]
        assert "every colour" in describe_block(layout, 8192)[0]
        assert "1 fewer vertices" in describe_block(layout, 3088)[1]
        notes = []
        build(_doc([smooth], [_icosphere(2)]), "t.json", limits, tmp, None, notes, layout)
        assert "a geometry block of 2,336 bytes, inside the 2,560-byte colour window" in notes[1], notes
        notes = []
        build(_doc([_flat()], [_quad()]), "t.json", limits, tmp, None, notes, layout)
        assert notes == []
        build(_doc([_flat()], [_quad()]), "t.json", limits, tmp, None, notes, layout, verbose=True)
        assert "inside the" in notes[0], notes

        # Denormals become zeros of the same sign before any check (the
        # normal (1e-40, 1, 0) is then exactly unit length)
        q = _quad()
        q["vertices"][0][0], q["vertices"][1][0], q["vertices"][2][3] = 1e-40, -1e-40, 1e-40
        f = _read_msh1(run(_doc([_flat()], [q])))
        bits = [struct.unpack(">I", struct.pack(">f", f["vertices"][k][c]))[0] for k, c in ((0, 0), (1, 0), (2, 3))]
        assert bits == [0, 0x80000000, 0], [hex(b) for b in bits]
        assert to_f32(FLT_MIN, "x") == FLT_MIN and to_f32(-3e-39, "x") == 0.0

        # A cut-out on a flat material is not written (a warning says so)
        warnings = []
        f = _read_msh1(run(_doc([_flat(alpha_cutout=True)], [_quad()]), warnings))
        assert f["materials"][0][2] == MAT_FLAG_CULL and any("not written" in w for w in warnings), warnings

        # Opacity and decal (Phase 3 S8): byte 10 holds 255 - alpha (0, as
        # before S8, without the key), flag bit 2 the decal; byte 11 stays 0
        doc = _doc([_flat(alpha=96, decal=True), _flat("clear", alpha=0), _flat("solid", alpha=255)],
                   [_quad(0), _quad(1, y=1.0), _quad(2, y=2.0)])
        f = _read_msh1(run(doc))
        assert [(r[2], r[9], r[10]) for r in f["materials"]] == [
            (MAT_FLAG_CULL | MAT_FLAG_DECAL, 159, 0), (MAT_FLAG_CULL, 255, 0), (MAT_FLAG_CULL, 0, 0)], f["materials"]
        tex_alpha = {"type": "textured", "texture": "wide", "texture_size": [16, 8], "base_color": [1, 2, 3],
                     "alpha": 128, "alpha_cutout": True}
        notes = []
        f = _read_msh1(run(_doc([tex_alpha], [_quad()]), notes=notes))
        assert f["materials"][0][2] == MAT_FLAG_CUTOUT | MAT_FLAG_CULL and f["materials"][0][9] == 127, f["materials"]
        assert any("alpha_cutout is ignored while the material is translucent" in n for n in notes), notes
        # An opaque group after a translucent one is noted (drawn in group order)
        notes = []
        run(_doc([_flat("glass", alpha=100), _flat("stone")], [_quad(0), _quad(1, y=1.0)]), notes=notes)
        assert any("groups[1] is opaque and follows the translucent groups[0]" in n for n in notes), notes
        notes = []
        run(_doc([_flat("stone"), _flat("glass", alpha=100)], [_quad(0), _quad(1, y=1.0)]), notes=notes)
        assert not notes, notes

        # TMEM rows are 8 bytes
        assert [tmem_bytes(*s) for s in ((16, 8), (3, 1), (64, 32), (61, 33))] == [256, 8, 4096, 4224]

        # Material effects (Phase 3 S11b): the sprites' formats from their
        # .mksprite sidecars, mip chains as mksprite makes them, the record
        for name, size, flags in (("water", (32, 32), "--format CI4"), ("ripple", (32, 32), "--format CI4\n"),
                                  ("ground", (32, 32), "--format CI4 --mipmap BOX"), ("rgb", (32, 32), None),
                                  ("rgbmip", (32, 32), "--format RGBA16 --mipmap BOX"), ("bigrgb", (64, 32), None),
                                  ("bigmip", (64, 32), "--format RGBA16 --mipmap BOX"),
                                  ("odd24", (24, 8), "--format CI4"), ("auto", (32, 32), "--mipmap BOX"),
                                  ("ci8", (32, 32), "--format CI8")):
            with open(os.path.join(tmp, name + ".png"), "wb") as f:
                f.write(_png(*size))
            if flags is not None:
                with open(os.path.join(tmp, name + ".mksprite"), "w") as f:
                    f.write(flags)
        assert mip_sizes(32, 32, 4, True) == [(32, 32), (16, 16), (8, 8), (4, 4)]
        assert TexInfo("g", (32, 32), "CI4", True).bytes == 512 + 128 + 64 + 32       # as tmem_chain_layout()
        assert TexInfo("g", (64, 32), "RGBA16", True).levels == [(64, 32)]   # 4 KB already: mksprite makes no levels
        assert TexInfo("g", (32, 32), "RGBA16", True).bytes == 2048 + 512 + 128 + 32
        assert pair_fits(TexInfo("a", (32, 32), "CI4", False), TexInfo("b", (32, 32), "CI4", False))
        assert pair_fits(TexInfo("a", (32, 32), "RGBA16", False), TexInfo("b", (32, 32), "RGBA16", False))
        assert not pair_fits(TexInfo("a", (64, 32), "RGBA16", False), TexInfo("b", (8, 8), "RGBA16", False))
        assert not pair_fits(TexInfo("a", (32, 32), "CI8", False), TexInfo("b", (8, 8), "CI4", False))
        # a 6-block chain, then a 4-block texture on the next 4-block boundary: 8..11 of the lower half's 16
        assert pair_fits(TexInfo("a", (32, 32), "CI4", True), TexInfo("b", (32, 32), "CI4", False))
        # 5 + 11 blocks are the lower half's 16, but the 11 start on block 8
        assert not pair_fits(TexInfo("a", (32, 40), "CI4", False), TexInfo("b", (32, 88), "CI4", False))
        water = {"name": "water", "type": "textured", "texture": "water", "texture_size": [32, 32],
                 "base_color": [200, 220, 255], "alpha": 200, "scroll": [6, -1.5],
                 "detail": {"texture": "ripple", "texture_size": [32, 32], "scale": 4, "scroll": [-3, 2.0625]}}
        ground = {"name": "ground", "type": "textured", "texture": "ground", "texture_size": [32, 32],
                  "base_color": [255, 255, 255], "mipmap": True, "scroll": [0.1, -2.03125]}
        tiled = {"type": "textured", "texture": "rgb", "texture_size": [32, 32], "base_color": [9, 9, 9],
                 "repeat": True}
        warnings, notes = [], []
        far_uv = _quad(1, y=3.0, uv=(100.0, 0.0))               # tiles: no clamping warning
        doc = _doc([_flat("stone"), water, ground, tiled], [_quad(0), far_uv, _quad(2, y=1.0), _quad(3, y=2.0)])
        data = run(doc, warnings, notes)
        assert data == run(doc) and not any("clamped" in w for w in warnings), warnings
        f = _read_msh1(data)
        assert f["flags"] == HEADER_FLAG_CULL | HEADER_FLAG_EFFECTS
        assert [r[10] for r in f["materials"]] == [0, 1, 2, 3], f["materials"]
        ripple_at = f["strings"].index(b"ripple\0")
        assert f["effects"][0] == (96, -24, -48, 33, ripple_at, 31, 31, 2, 0, 0), f["effects"]
        # rates as MATERIAL_FX_RATE() rounds them: 1.6 units to 2, -32.5 away from zero
        assert f["effects"][1] == (2, -33, 0, 0, NONE16, 0, 0, 0, FX_FLAG_MIPMAP, 0), f["effects"]
        assert [rate_units(x, 16) for x in (2.03125, -2.03125, 0.03, 0.04, -0.1, 6)] == [33, -33, 0, 1, -2, 96]
        assert f["effects"][2] == (0, 0, 0, 0, NONE16, 0, 0, 0, 0, 0), f["effects"]
        # A file without effects is as before S11b: no flag, byte 11 zero, no section
        f = _read_msh1(run(_doc([_flat()], [_quad()])))
        assert f["flags"] == HEADER_FLAG_CULL and f["effects"] == [] and f["materials"][0][10] == 0
        # "repeat": false is a material without effects
        f = _read_msh1(run(_doc([dict(tiled, repeat=False)], [_quad()])))
        assert f["effects"] == [] and f["materials"][0][10] == 0
        # The block holds a record per material with effects
        layout16 = dict(layout, MaterialFx=16)
        assert block_bytes(layout16, 2, 1, 4, 6, 1) - block_bytes(layout16, 2, 1, 4, 6) == 16
        # The rules, with what a user reads
        detail = water["detail"]
        fx_cases = [
            (dict(water, scroll=[3000, 0]), "'scroll' [3000, 0] is outside -2047.94..2047.94 texels per second"),
            (dict(water, scroll=[1, "x"]), "'scroll' must be [s, t]"),
            (dict(ground, texture="water"), "'mipmap' needs the sprite's mip levels: add --mipmap BOX"),
            (dict(ground, detail=detail), "'mipmap' and 'detail' on one material"),
            (dict(water, alpha_cutout=True), "'alpha_cutout' with a detail texture"),
            (dict(ground, alpha_cutout=True), "'alpha_cutout' with mipmaps"),
            (_flat(scroll=[1, 0]), "only for a textured material"),
            (dict(water, repeat=False), "'repeat' is false but the material has 'scroll', 'detail'"),
            (dict(tiled, texture="odd24", texture_size=[24, 8]), "its sides must be powers of two"),
            (dict(water, detail=dict(detail, texture="odd24", texture_size=[24, 8])),
             "a detail texture repeats, so its sides must be powers of two"),
            (dict(water, detail=dict(detail, texture="rgb")), "must both be colour-indexed or neither"),
            (dict(tiled, texture="bigrgb", texture_size=[64, 32], detail=dict(detail, texture="rgb")),
             "do not fit TMEM together"),
            (dict(water, detail=dict(detail, scale=3)), "'scale' must be detail texels per base texel"),
            (dict(water, detail=dict(detail, scale=64)), "a power of two from 1/1024 to 32"),
            (dict(water, detail=dict(detail, spin=1)), "unknown keys ['spin']"),
            (dict(water, detail=dict(detail, texture="nope")), "no such file"),
            (dict(tiled, texture="auto", mipmap=True), "its sprite's format must be given"),
            (dict(tiled, texture="ci8", detail=dict(detail, texture="water")), "do not fit TMEM together"),
            (dict(tiled, texture="bigmip", texture_size=[64, 32], mipmap=True), "mksprite makes no mip levels"),
        ]
        for mat, msg in fx_cases:
            try:
                run(_doc([mat], [_quad()]))
            except MeshError as e:
                assert msg in str(e), (msg, str(e))
            else:
                raise AssertionError("expected an error: " + msg)
        # The detail scale as a fraction; RGBA16 pairs; a mip chain beside its 4 KB limit
        f = _read_msh1(run(_doc([dict(tiled, detail=dict(detail, texture="rgb", scale=0.25))], [_quad()])))
        assert f["effects"][0][7] == -2
        f = _read_msh1(run(_doc([dict(tiled, texture="rgbmip", mipmap=True)], [_quad()])))
        assert f["effects"][0][8] == FX_FLAG_MIPMAP

        # Every rule, with the message a user sees
        def nonunit():
            q = _quad()
            q["vertices"][2][4] = 2
            return q

        def winding():
            q = _quad()
            q["triangles"][1] = [0, 3, 2]
            return q

        def collinear():
            return {"material": 0, "vertices": [[0, 0, 0, 0, 1, 0, 0, 0], [1, 0, 0, 0, 1, 0, 0, 0],
                                                [2, 0, 0, 0, 1, 0, 0, 0]], "triangles": [[0, 1, 2]]}

        def unused_vertex():
            q = _quad()
            q["vertices"].append([5, 0, 5, 0, 1, 0, 0, 0])
            return q

        def far():
            q = _quad()
            q["vertices"][3][0] = 2e6
            return q

        bad_uv = _quad(0, uv=(1100.0, 0.0))
        big = dict(tex, texture="big", texture_size=[64, 64], backface_cull=True)
        odd = dict(tex, texture="odd", texture_size=[61, 33], backface_cull=True)
        cases = [
            (dict(_doc([_flat()], [_quad()]), format="mesh"), '"format" must be'),
            (dict(_doc([_flat()], [_quad()]), version=2), "is not one this tool reads"),
            (dict(_doc([_flat()], [_quad()]), extra=1), "unknown keys ['extra']"),
            (_doc([_flat()], [nonunit()]), "groups[0].vertices[2]: normal (0, 2, 0) has length 2"),
            (_doc([_flat()], [winding()]), "groups[0].triangles[1] [0 3 2]: wound clockwise"),
            (_doc([_flat()], [collinear()]), "degenerate triangle (no area)"),
            (_doc([_flat()], [dict(_quad(), triangles=[[0, 1, 1]])]), "degenerate triangle (a vertex repeats)"),
            (_doc([_flat()], [dict(_quad(), triangles=[[0, 1, 4]])]), "index 4 out of range"),
            (_doc([_flat()], [unused_vertex()]), "vertices [4] are not used by any triangle"),
            (_doc([_flat(), _flat("spare")], [_quad()]), "materials[1] ('spare') is not used by any group"),
            (_doc([_flat(), _flat("b", backface_cull=False)], [_quad(0), _quad(1, y=1.0)]),
             "disagree on backface_cull"),
            (_doc([dict(tex, texture="nope")], [_quad()]), "no such file"),
            (_doc([dict(tex, texture_size=[8, 8])], [_quad()]), "wide.png is 16x8"),
            (_doc([big], [_quad()]), "64x64: 8192 bytes of TMEM as RGBA16 (rows padded to 8 bytes), over the 4096"),
            (_doc([odd], [_quad()]), "61x33: 4224 bytes of TMEM"),
            (_doc([dict(tex, backface_cull=True)], [bad_uv]), "outside the RDP's range"),
            (_doc([_flat()], [far()]), "groups[0].vertices[3]: position (2e+06, 0, 0) is outside -1000000..1000000"),
            (_doc([_flat()], [_quad(0, uv=(40000.0, 0.0))]), "texture coordinates (40000, 0) are outside -32768..32768"),
            (dict(_doc([_flat()], [_quad()]), name="crate\n"), '"name" must be letters'),
            (_doc([dict(tex, texture="wide\n", backface_cull=True)], [_quad()]), "'texture' must be a sprite's base name"),
            (_doc([_flat()] * 9, [_quad()]), "9 materials (max 8"),
            (_doc([_flat()], [_quad()] * 17), "17 face groups (max 16, MESH_MAX_GROUPS)"),
            (_doc([_flat()], [_fan(33)] * 9), "18 face groups (max 16, MESH_MAX_GROUPS) after splitting groups to 32 vertices"),
            (_doc([_flat()], [_quad(0, uv=(0.5, 0))]), None),
            (_doc([_flat()], [dict(_quad(), vertices=[[0, 0, 0, 0, 1, 0, 0, float("nan")]] * 4)]),
             "not a finite 32-bit float"),
            (_doc([_flat()], [dict(_quad(), material=1)]), "'material' must be a material index"),
            (_doc([dict(_flat(), texture="wide")], [_quad()]), "'texture' is only for a textured material"),
            (_doc([_flat(alpha=256)], [_quad()]), "'alpha' must be an opacity 0..255"),
            (_doc([_flat(alpha=-1)], [_quad()]), "'alpha' must be an opacity 0..255"),
            (_doc([_flat(alpha=0.5)], [_quad()]), "'alpha' must be an opacity 0..255"),
            (_doc([_flat(alpha=True)], [_quad()]), "'alpha' must be an opacity 0..255"),
            (_doc([_flat(decal=1)], [_quad()]), "'decal' must be true or false"),
        ]
        for doc, msg in cases:
            try:
                run(doc)
            except MeshError as e:
                assert msg is not None and msg in str(e), (msg, str(e))
            else:
                assert msg is None, "expected an error: " + msg
        warnings = []
        run(_doc([dict(tex, backface_cull=True)], [_quad(0, uv=(12.0, 0.0))]), warnings)
        assert any("clamped" in w for w in warnings), warnings

        # The limits come from the header (the effects' too, a negative one in brackets)
        hdr = os.path.join(tmp, "mesh.h")
        fx_lines = "#define MATERIAL_FX_RATE_ONE   16\n#define MATERIAL_FX_RATE_MAX   32767  // x\n" \
                   "#define MATERIAL_FX_DETAIL_SCALE_MIN (-10)\n#define MATERIAL_FX_DETAIL_SCALE_MAX 5\n"
        with open(hdr, "w") as f:
            f.write("".join("#define {} {}   // x\n".format(n, limits[n]) for n in LIMIT_NAMES) + fx_lines)
        assert read_limits(hdr) == limits
        for text, msg in (("#define MESH_MAX_VERTICES 512\n", "MESH_MAX_INDICES"),
                          ("".join("#define {} {}\n".format(n, 300 if n == "MESH_MAX_MATERIALS" else limits[n])
                                   for n in LIMIT_NAMES), "MESH_MAX_MATERIALS = 300 does not fit MSH1"),
                          ("".join("#define {} {}\n".format(n, limits[n]) for n in LIMIT_NAMES),
                           "MATERIAL_FX_RATE_ONE")):
            with open(hdr, "w") as f:
                f.write(text)
            try:
                read_limits(hdr)
            except MeshError as e:
                assert msg in str(e), (msg, str(e))
            else:
                raise AssertionError("expected a limit error: " + msg)
    if os.path.isfile(DEFAULT_MESH_H):
        real = read_limits(DEFAULT_MESH_H)
        assert real["MESH_GROUP_MAX_VERTS"] <= 32, real
        if os.path.isfile(DEFAULT_HOT_H):
            real = read_layout(DEFAULT_MESH_H, DEFAULT_HOT_H)
            assert real["ENGINE_GEOMETRY_COLOUR_LO"] < real["ENGINE_GEOMETRY_COLOUR_HI"] <= \
                real["ENGINE_GEOMETRY_COLOUR_MAX"] < real["ENGINE_DCACHE_BYTES"], real
    print("mesh_build selftest OK")


def main(argv):
    parser = argparse.ArgumentParser(prog="mesh_build.py", description="JSON mesh source -> MSH1 (.mesh)")
    parser.add_argument("source", nargs="?", help="assets/meshes/<name>.json")
    parser.add_argument("-o", dest="output", help="filesystem/meshes/<name>.mesh")
    parser.add_argument("--assets", default=DEFAULT_ASSETS, help="directory of the textures' <name>.png")
    parser.add_argument("--mesh-h", dest="mesh_h", default=DEFAULT_MESH_H,
                        help="header with the MESH_* limits and the geometry block's sizes")
    parser.add_argument("--hot-h", dest="hot_h", default=DEFAULT_HOT_H, help="header with the geometry colour window")
    parser.add_argument("-v", "--verbose", action="store_true", help="say what every mesh costs, not only notable ones")
    parser.add_argument("--selftest", action="store_true", help="run the built-in tests")
    args = parser.parse_args(argv[1:])
    if args.selftest:
        selftest()
        return 0
    if not args.source or not args.output:
        parser.print_usage(sys.stderr)
        return 2
    try:
        build_file(args.source, args.output, args.assets, args.mesh_h, args.hot_h, args.verbose)
    except MeshError as e:
        print("error: {}".format(e), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))

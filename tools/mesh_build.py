#!/usr/bin/env python3
"""Build a runtime mesh: JSON source -> MSH1 file that mesh_load() reads.

Usage:
    python3 tools/mesh_build.py assets/meshes/crate.json -o filesystem/meshes/crate.mesh
    python3 tools/mesh_build.py --selftest

Options:
    --assets DIR    textures are looked up as DIR/<texture>.png (default: the repo's assets/)
    --mesh-h FILE   the engine's mesh limits are read from it (default: src/render/mesh.h)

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
                       "shading": "flat", "alpha_cutout": false, "backface_cull": true } ],
      "groups": [ { "material": 0,
                    "vertices": [[px, py, pz, nx, ny, nz, s, t], ...],
                    "triangles": [[0, 1, 2], ...] } ] }

Positions and normals in the engine's space (Y up, counter-clockwise front
faces), texture coordinates in texels, triangle indices local to their group.
A group of more than MESH_GROUP_MAX_VERTS vertices is split at triangle
boundaries exactly as mesh_finalize() splits one, so the file holds the groups
the engine draws. The output is a pure function of the input (same bytes).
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
GROUP_BYTES = 12
VERTEX_BYTES = 32
NONE16 = 0xFFFF
MAX_STRING_BYTES = 0xFFFF       # string offsets are u16, 0xFFFF = none
HEADER_FLAG_CULL = 0x0001
MAT_FLAG_CUTOUT = 0x01
MAT_FLAG_CULL = 0x02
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
MATERIAL_KEYS = {"name", "type", "texture", "texture_size", "base_color", "shading",
                 "alpha_cutout", "backface_cull"}
GROUP_KEYS = {"material", "vertices", "triangles"}

TOOL_DIR = os.path.dirname(os.path.abspath(__file__))
DEFAULT_MESH_H = os.path.normpath(os.path.join(TOOL_DIR, "..", "src", "render", "mesh.h"))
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
    return limits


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


def parse_material(m, where, assets_dir, warnings):
    check_keys(m, MATERIAL_KEYS, where)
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
        if tmem_bytes(w, h) > TMEM_BYTES:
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
    if uv_outside:
        warnings.append("{}: texture coordinates outside 0..{} x 0..{}: the sprite is clamped there, not tiled"
                        .format(where, mat.size[0], mat.size[1]))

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

def split_groups(groups, vertices, indices, max_verts):
    """mesh_finalize()'s rebuild_groups() (src/render/mesh_build.c), step for
    step: each group's vertices are copied in the order its triangles first use
    them, its indices rewritten, and a group continues in a new one with the
    same material, at a triangle boundary, once it would use more than
    max_verts vertices. groups: (material, index_start, index_count).
    Returns (groups as (material, vertex_start, vertex_count, index_start,
    index_count), vertices, indices); the limits are checked by the caller."""
    nv, ni, ng = [], [], []
    for mat, istart, icount in groups:
        idx = indices[istart:istart + icount]
        local_src = []                  # source vertex of each local vertex
        part = None
        t = 0
        while t < icount or part is None:
            need = 0                    # distinct corners the part does not hold yet
            if t < icount:
                for k in range(3):
                    v = idx[t + k]
                    if v not in local_src and v not in idx[t:t + k]:
                        need += 1
            if part is None or len(local_src) + need > max_verts:
                part = [mat, len(nv), 0, len(ni), 0]
                ng.append(part)
                local_src = []
            if t >= icount:
                break
            for k in range(3):
                v = idx[t + k]
                if v in local_src:
                    local = local_src.index(v)
                else:
                    local = len(local_src)
                    local_src.append(v)
                    nv.append(vertices[v])
                ni.append(part[1] + local)
            part[4] += 3
            part[2] = len(local_src)
            t += 3
    return [tuple(p) for p in ng], nv, ni


# --- Build ---

def build(doc, src, limits, assets_dir, warnings=None, notes=None):
    """Validate a parsed JSON source and return the MSH1 bytes."""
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
    materials = [parse_material(m, "{}: materials[{}]".format(src, i), assets_dir, warnings)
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
    after = ""
    if split:
        new_ranges, vertices, indices = split_groups([(r[0], r[3], r[4]) for r in ranges],
                                                     vertices, indices, max_gv)
        for i in split:
            lo, hi = ranges[i][3], ranges[i][3] + ranges[i][4]      # a split keeps the triangle order
            parts = sum(1 for r in new_ranges if lo <= r[3] < hi)
            notes.append("{}: groups[{}] ({} vertices) is split into {} groups of at most {} vertices"
                         .format(src, i, len(groups[i].vertices), parts, max_gv))
        ranges = new_ranges
        shown_split = ", ".join(str(i) for i in split[:8]) + (", ..." if len(split) > 8 else "")
        after = " after splitting groups to {} vertices (groups over it: {})".format(max_gv, shown_split)
    if len(ranges) > limits["MESH_MAX_GROUPS"]:
        raise MeshError("{}: {} face groups (max {}, MESH_MAX_GROUPS){}"
                        .format(src, len(ranges), limits["MESH_MAX_GROUPS"], after))
    if len(vertices) > limits["MESH_MAX_VERTICES"]:
        raise MeshError("{}: {} vertices (max {}, MESH_MAX_VERTICES){}"
                        .format(src, len(vertices), limits["MESH_MAX_VERTICES"], after))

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
    for m in materials:
        flags = (MAT_FLAG_CUTOUT if m.alpha_cutout else 0) | (MAT_FLAG_CULL if m.cull else 0)
        if m.textured:
            tex, w1, h1 = add(m.texture), m.size[0] - 1, m.size[1] - 1
        else:
            tex, w1, h1 = NONE16, 0, 0
        body += struct.pack(">BBBBBBHBBH", m.type, m.shading, flags, m.color[0], m.color[1], m.color[2],
                            tex, w1, h1, 0)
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
    header = MSH1_MAGIC + struct.pack(">HHHHHHII", MSH1_VERSION, HEADER_FLAG_CULL if cull else 0,
                                      len(materials), len(ranges), len(vertices), len(indices),
                                      len(strings), zlib.crc32(bytes(body)) & 0xFFFFFFFF)
    assert len(header) == HEADER_BYTES
    return bytes(header + body)


def build_file(src, dst, assets_dir, mesh_h):
    limits = read_limits(mesh_h)
    try:
        doc = load_json(src)
    except json.JSONDecodeError as e:
        raise MeshError("{}:{}:{}: JSON error: {}".format(src, e.lineno, e.colno, e.msg))
    except OSError as e:
        raise MeshError("{}: {}".format(src, e.strerror))
    warnings, notes = [], []
    data = build(doc, src, limits, assets_dir, warnings, notes)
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
    mats = [struct.unpack(">BBBBBBHBBH", data[off + k * 12:off + k * 12 + 12]) for k in range(m)]
    off += 12 * m
    grps = [struct.unpack(">BBHHHI", data[off + k * 12:off + k * 12 + 12]) for k in range(g)]
    off += 12 * g
    verts = [struct.unpack(">8f", data[off + k * 32:off + k * 32 + 32]) for k in range(v)]
    off += 32 * v
    idx = list(struct.unpack(">{}H".format(i), data[off:off + 2 * i]))
    off += (2 * i + 3) & ~3
    strings = data[off:]
    assert len(strings) == s, (len(strings), s)
    assert zlib.crc32(data[HEADER_BYTES:]) & 0xFFFFFFFF == crc
    return {"version": ver, "flags": flags, "materials": mats, "groups": grps, "vertices": verts,
            "indices": idx, "strings": strings}


def selftest():
    limits = {"MESH_MAX_VERTICES": 512, "MESH_MAX_INDICES": 1024, "MESH_MAX_MATERIALS": 8,
              "MESH_MAX_GROUPS": 16, "MESH_GROUP_MAX_VERTS": 32}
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
        assert f["materials"] == [(0, 0, MAT_FLAG_CULL, 10, 20, 30, NONE16, 0, 0, 0)], f["materials"]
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
        assert f["materials"][0] == (1, 1, MAT_FLAG_CUTOUT, 255, 255, 255, 6, 15, 7, 0), f["materials"][0]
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

        # TMEM rows are 8 bytes
        assert [tmem_bytes(*s) for s in ((16, 8), (3, 1), (64, 32), (61, 33))] == [256, 8, 4096, 4224]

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

        # The limits come from the header
        hdr = os.path.join(tmp, "mesh.h")
        with open(hdr, "w") as f:
            f.write("".join("#define {} {}   // x\n".format(n, limits[n]) for n in LIMIT_NAMES))
        assert read_limits(hdr) == limits
        for text, msg in (("#define MESH_MAX_VERTICES 512\n", "MESH_MAX_INDICES"),
                          ("".join("#define {} {}\n".format(n, 300 if n == "MESH_MAX_MATERIALS" else limits[n])
                                   for n in LIMIT_NAMES), "MESH_MAX_MATERIALS = 300 does not fit MSH1")):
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
    print("mesh_build selftest OK")


def main(argv):
    parser = argparse.ArgumentParser(prog="mesh_build.py", description="JSON mesh source -> MSH1 (.mesh)")
    parser.add_argument("source", nargs="?", help="assets/meshes/<name>.json")
    parser.add_argument("-o", dest="output", help="filesystem/meshes/<name>.mesh")
    parser.add_argument("--assets", default=DEFAULT_ASSETS, help="directory of the textures' <name>.png")
    parser.add_argument("--mesh-h", dest="mesh_h", default=DEFAULT_MESH_H, help="header with the MESH_* limits")
    parser.add_argument("--selftest", action="store_true", help="run the built-in tests")
    args = parser.parse_args(argv[1:])
    if args.selftest:
        selftest()
        return 0
    if not args.source or not args.output:
        parser.print_usage(sys.stderr)
        return 2
    try:
        build_file(args.source, args.output, args.assets, args.mesh_h)
    except MeshError as e:
        print("error: {}".format(e), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))

#!/usr/bin/env python3
"""Check a Tiny3D model before and after Tiny3D's importer: <game>/assets/models/<name>.glb
(Blender + Fast64, docs/ASSET_PIPELINE.md) -> gltf_to_t3d -> rom:/models/<name>.t3dm.

Usage:
    python3 tools/model_check.py MODEL.glb --assets DIR [--scale 64] [--budget FILE]
                                 [--sprite-flags "--format RGBA16"] [--t3dm MODEL.t3dm]
    python3 tools/model_check.py --total --assets DIR --t3dm-dir DIR [--budget FILE] MODEL.glb ...
    python3 tools/model_check.py --selftest

The Makefile runs it on every .glb before the importer (the rules below; an
error stops the build with the object, the material and the Blender setting to
change), then again with --t3dm on the importer's output (what the importer made:
vertex loads, the file's size, the texture paths it wrote; the budget), and once
with --total over all of a game's models. tools/blender_model_export.py runs the
first check inside Blender after an export.

Every rule exists because breaking it crashes, asserts or misdraws on the
console, or because Tiny3D's importer (external/tiny3d/tools/gltf_importer,
read at the pin 2f509c4) does something silently; docs/ASSET_PIPELINE.md lists
each rule with its message and its fix. The importer is emulated where it
decides something: the node transforms, the 16-bit rounding of positions and
texture coordinates, how it finds a texture's PNG, the render-mode tables.

Output: errors and warnings as "model_check: <file>: error [<rule>]: ...", and
one summary row per model, MODEL,<name>,tris=...,  one MODEL_MAT row per
material, MODELS,total,... for --total. Standard library only (the container's
Python 3.10, Blender's 3.13).
"""

import argparse
import json
import math
import os
import shlex
import shutil
import struct
import sys
import tempfile
import zlib

# ---- conventions and limits -------------------------------------------------

# One Blender unit is MODEL_SCALE engine world units: the importer's --base-scale
# (an integer), the Makefile's MODEL_SCALE; a model drawn with a unit scale
# matrix then has the size it has in Blender (docs/ASSET_PIPELINE.md, "Units")
MODEL_SCALE_DEFAULT = 64
# The Makefile's MKSPRITE_FLAGS: the flags of a texture without a sidecar
MKSPRITE_FLAGS_DEFAULT = "--format RGBA16"
BUDGET_FILE_NAME = "budget.json"
TMEM_BYTES = 4096                 # texels, palettes and mip levels of one material
TMEM_PALETTE_HALF = 2048          # a CI texture's palettes live in TMEM's upper half
T3D_VERTEX_LOAD = 70              # Tiny3D's vertex cache (T3D_VERTEX_CACHE_SIZE): one load
INT16_MIN, INT16_MAX = -32768, 32767
UV_TEXEL_LIMIT = 1023             # the importer writes texels x 32 as int16: |uv x size| < 1024
T3DM_MAGIC = b"T3M\x04"           # Tiny3D's model format, version 4 (t3dmodel.c, T3DM_VERSION)

# Budget keys (docs/ASSET_PIPELINE.md, "The budget file"): "model" limits every
# model, "models" overrides them per model name, "total" limits the sum over all
# of a game's models (textures: distinct files; tmem_bytes: the largest).
# None: no limit. The defaults are what breaks: TMEM, the format's 24-bit
# offsets, and degenerate triangles (none allowed unless a budget says so)
BUDGET_KEYS = ("triangles", "vertices", "objects", "parts", "materials", "textures", "tmem_bytes",
               "file_bytes", "cycle2_materials", "cutout_materials", "translucent_materials",
               "decal_materials", "fog_materials", "degenerate_triangles")
DEFAULT_BUDGET = {
    "model": {"tmem_bytes": TMEM_BYTES, "file_bytes": 0xFFFFFF, "degenerate_triangles": 0},
    "total": {},
}
# Keys that need the importer's output (not checked by the export script's pre-check)
T3DM_KEYS = ("vertices", "parts", "file_bytes")

# What Tiny3D's importer reads of a Fast64 material without a default: a missing
# one makes it throw or assert (parser/materialParser.cpp)
RDP_REQUIRED = ("g_mdsft_cycletype", "g_cull_back", "g_cull_front", "g_fog", "g_mdsft_text_filt",
                "g_tex_gen", "set_rendermode")
RDP_RENDERMODE_REQUIRED = ("rendermode_preset_cycle_1", "rendermode_preset_cycle_2")
COMBINER_FIELDS = ("A", "B", "C", "D", "A_alpha", "B_alpha", "C_alpha", "D_alpha")
COMBINER_RANGE = {"A": 8, "B": 8, "C": 16, "D": 7, "A_alpha": 7, "B_alpha": 7, "C_alpha": 7, "D_alpha": 7}
TILE_REQUIRED = ("low", "high", "mask", "shift")
COLOR_SWITCHES = (("set_prim", "prim_color", "Primitive Color"), ("set_env", "env_color", "Environment Color"),
                  ("set_blend", "blend_color", "Blend Color"))

# Fast64's enums, by stored index (Fast64 2.6.1, f3d/f3d_enums.py)
FAST64_TEX_FORMATS = ("I4", "I8", "IA4", "IA8", "IA16", "CI4", "CI8", "RGBA16", "RGBA32")
FAST64_TEX_FORMAT_DEFAULT = "RGBA16"
FAST64_CYCLE_TYPES = ("1 Cycle", "2 Cycle", "Copy", "Fill")
FAST64_TEXT_FILTERS = ("point", "average", "bilinear")
# Render-mode presets: (Fast64's name, the engine's class or None if unsupported)
PRESETS_1 = (("Background", "opaque"), ("Opaque", "opaque"), ("Opaque Decal", "decal"),
             ("Opaque Intersecting", None), ("Cutout", "cutout"), ("Transparent", "translucent"),
             ("Transparent Decal", "translucent_decal"), ("Transparent Intersecting", None),
             ("Fog Shade", "2cycle_first"), ("Fog Primitive", "2cycle_first"), ("Pass", "2cycle_first"),
             ("Add", None), ("No Op", None), ("Opaque (No AA)", "opaque"), ("Opaque Decal (No AA)", "decal"),
             ("Transparent (No AA)", "translucent"), ("Transparent Decal (No AA)", "translucent_decal"),
             ("Opaque (No AA, No ZBuf)", None), ("Cloud (No AA)", None), ("Terrain", None))
PRESETS_2 = (("Background", "opaque"), ("Opaque", "opaque"), ("Opaque Decal", "decal"),
             ("Opaque Intersecting", None), ("Cutout", "cutout"), ("Transparent", "translucent"),
             ("Transparent Decal", "translucent_decal"), ("Transparent Intersecting", None), ("Add", None),
             ("No Op", None), ("Opaque (No AA)", "opaque"), ("Opaque Decal (No AA)", "decal"),
             ("Transparent (No AA)", "translucent"), ("Transparent Decal (No AA)", "translucent_decal"),
             ("Cloud (No AA)", None), ("Overlay (No AA)", None), ("Terrain", None),
             ("Opaque (No AA, No ZBuf)", None))
# The importer's own tables, indexed with Fast64's stored index (fast64Types.h): its
# cycle-2 table has 17 entries against Fast64's 18 and lists the last four in
# another order; only the blend (translucent or not) and the Z mode / alpha compare
# bits matter to the engine
_ALPHA_COMPARE, _ZMODE_INTERPEN, _ZMODE_DECAL = 1, 1 << 10, 3 << 10
IMPORTER_RM1 = ((False, 0), (False, 0), (False, _ZMODE_DECAL), (False, _ZMODE_INTERPEN), (False, _ALPHA_COMPARE),
                (True, 0), (True, _ZMODE_DECAL), (True, _ZMODE_INTERPEN), (False, 0), (False, 0), (False, 0),
                (False, 0), (False, 0), (False, 0), (False, _ZMODE_DECAL), (True, 0), (True, _ZMODE_DECAL),
                (False, 0), (False, 0), (False, 0))
IMPORTER_RM2 = ((False, 0), (False, 0), (False, _ZMODE_DECAL), (False, _ZMODE_INTERPEN), (False, _ALPHA_COMPARE),
                (True, 0), (True, _ZMODE_DECAL), (True, _ZMODE_INTERPEN), (False, 0), (False, 0), (False, 0),
                (False, _ZMODE_DECAL), (True, 0), (True, _ZMODE_DECAL), (False, 0), (False, 0), (False, 0))
# The combiner inputs the importer looks for (structs.h, CC::), and the RDP's
# (Fast64 stores the RDP's numbers): Primitive, Environment, their alphas as the
# colour's multiplier, Shade Alpha
CC_TEX0, CC_TEX1, CC_SHADE, CC_TEX0_ALPHA, CC_TEX1_ALPHA = 1, 2, 4, 8, 9
CC_PRIM, CC_ENV, CC_PRIM_ALPHA, CC_SHADE_ALPHA, CC_ENV_ALPHA = 3, 5, 10, 11, 12
CC_COMBINED_ALPHA = 7            # the colour multiplier: the first cycle's alpha
CC_ALPHA_COMBINED = 0            # an alpha input A, B or D: the first cycle's alpha (C: the LOD fraction)
# The RDP's fill cost per screen of the classes a warning names (docs/RENDER_PATHS.md,
# section 3: the console, stage T2): 1 cycle, 2 cycles, blended
FILL_MS_1CYCLE, FILL_MS_2CYCLE, FILL_MS_BLENDED = 1.80, 2.52, 2.39

# mksprite's formats: bits per texel, whether a palette is loaded
SPRITE_FORMATS = {"I4": 4, "IA4": 4, "CI4": 4, "I8": 8, "IA8": 8, "CI8": 8, "RGBA16": 16, "IA16": 16,
                  "RGBA32": 32}


class CheckError(Exception):
    pass


# ---- the report ---------------------------------------------------------------

class Report:
    """What one check found: errors stop the build, warnings do not."""

    def __init__(self, path):
        self.path = path
        self.errors = []          # (rule, message)
        self.warnings = []
        self.rows = []            # MODEL / MODEL_MAT rows
        self.stats = {}

    def error(self, rule, msg):
        self.errors.append("%s: error [%s]: %s" % (self.path, rule, msg))

    def warn(self, rule, msg):
        self.warnings.append("%s: warning [%s]: %s" % (self.path, rule, msg))

    def rules(self):
        return sorted({e.split("[", 1)[1].split("]", 1)[0] for e in self.errors})

    def lines(self):
        return ["model_check: " + e for e in self.errors + self.warnings] + self.rows


def _where(obj=None, mat=None):
    parts = []
    if obj is not None:
        parts.append('object "%s"' % obj)
    if mat is not None:
        parts.append('material "%s"' % mat)
    return ", ".join(parts)


# ---- glTF binary ----------------------------------------------------------------

_COMPONENT = {5120: ("b", 1), 5121: ("B", 1), 5122: ("h", 2), 5123: ("H", 2), 5125: ("I", 4), 5126: ("f", 4)}
_TYPE_COUNT = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}
_NORMALIZE = {5120: 127.0, 5121: 255.0, 5122: 32767.0, 5123: 65535.0}


def read_glb(path):
    """(json document, binary chunk) of a glTF binary file."""
    with open(path, "rb") as fh:
        data = fh.read()
    if len(data) < 20 or data[:4] != b"glTF":
        raise CheckError("not a glTF binary (.glb): export with Format glTF Binary")
    version, total = struct.unpack_from("<II", data, 4)
    if version != 2:
        raise CheckError("glTF version %d, not 2" % version)
    jlen, jtype = struct.unpack_from("<II", data, 12)
    if jtype != 0x4E4F534A:
        raise CheckError("the first chunk is not JSON")
    try:
        doc = json.loads(data[20:20 + jlen].decode("utf-8"))
    except ValueError as exc:
        raise CheckError("the JSON chunk does not parse: %s" % exc)
    binary = b""
    off = 20 + jlen
    if off + 8 <= len(data):
        blen, btype = struct.unpack_from("<II", data, off)
        if btype == 0x004E4942:
            binary = data[off + 8:off + 8 + blen]
    return doc, binary


def accessor(doc, binary, index):
    """An accessor's elements as tuples of numbers (normalized integers as floats)."""
    acc = doc["accessors"][index]
    fmt, size = _COMPONENT[acc["componentType"]]
    n = _TYPE_COUNT[acc["type"]]
    count = acc["count"]
    if "bufferView" not in acc:
        return [tuple([0] * n)] * count
    view = doc["bufferViews"][acc["bufferView"]]
    if view.get("buffer", 0) != 0:
        raise CheckError("accessor %d reads an external buffer: export as glTF Binary (.glb)" % index)
    base = view.get("byteOffset", 0) + acc.get("byteOffset", 0)
    stride = view.get("byteStride") or size * n
    if base + stride * (count - 1) + size * n > len(binary):
        raise CheckError("accessor %d runs past the binary chunk" % index)
    norm = _NORMALIZE.get(acc["componentType"]) if acc.get("normalized") else None
    out = []
    unpack = struct.Struct("<" + fmt * n).unpack_from
    for i in range(count):
        v = unpack(binary, base + i * stride)
        out.append(tuple(x / norm for x in v) if norm else v)
    return out


# ---- the importer's transforms (parser/nodeParser.cpp, math/mat4.h) -------------

def _mat_mul(a, b):
    return [[sum(a[i][k] * b[k][j] for k in range(4)) for j in range(4)] for i in range(4)]


def _node_local(node):
    # Translation, rotation and scale only, as the importer reads a node; a node
    # that carries a "matrix" instead is refused (_check_doc)
    t = node.get("translation", [0.0, 0.0, 0.0])
    x, y, z, w = node.get("rotation", [0.0, 0.0, 0.0, 1.0])
    s = node.get("scale", [1.0, 1.0, 1.0])
    r = [[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
         [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
         [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]
    return [[r[0][0] * s[0], r[0][1] * s[1], r[0][2] * s[2], t[0]],
            [r[1][0] * s[0], r[1][1] * s[1], r[1][2] * s[2], t[1]],
            [r[2][0] * s[0], r[2][1] * s[1], r[2][2] * s[2], t[2]],
            [0.0, 0.0, 0.0, 1.0]]


def node_world_matrices(doc):
    """Each node's matrix as the importer builds it: T * R * S, times its parents',
    values under 0.0001 set to 0."""
    nodes = doc.get("nodes", [])
    parent = {}
    for i, n in enumerate(nodes):
        for c in n.get("children", []):
            parent[c] = i
    out = {}

    def world(i, depth=0):
        if i in out:
            return out[i]
        if depth > len(nodes):
            raise CheckError("the node hierarchy has a cycle")
        m = _node_local(nodes[i])
        if i in parent:
            m = _mat_mul(world(parent[i], depth + 1), m)
        out[i] = m
        return m
    result = {}
    for i in range(len(nodes)):
        m = [row[:] for row in world(i)]
        for r in range(4):
            for c in range(4):
                if abs(m[r][c]) < 0.0001:
                    m[r][c] = 0.0
        result[i] = m
    return result


def _transform(m, p):
    return tuple(m[r][0] * p[0] + m[r][1] * p[1] + m[r][2] * p[2] + m[r][3] for r in range(3))


def _round_half_away(x):
    return math.floor(x + 0.5) if x >= 0 else -math.floor(-x + 0.5)


# ---- PNGs and sprites ---------------------------------------------------------------

def png_size(path):
    with open(path, "rb") as fh:
        head = fh.read(33)
    if len(head) < 24 or head[:8] != b"\x89PNG\r\n\x1a\n" or head[12:16] != b"IHDR":
        raise CheckError("%s is not a PNG" % path)
    return struct.unpack(">II", head[16:24])


def parse_sprite_flags(flags):
    """(format or None, mipmap levels requested, detail) from a line of mksprite flags."""
    words = shlex.split(flags)
    fmt, mipmap, detail = None, False, False
    i = 0
    while i < len(words):
        w = words[i]
        if w in ("--format", "-f") and i + 1 < len(words):
            fmt = words[i + 1].upper()
            i += 1
        elif w in ("--mipmap", "-m") and i + 1 < len(words):
            mipmap = words[i + 1].upper() != "NONE"
            i += 1
        elif w == "--detail":
            detail = True
        i += 1
    return fmt, mipmap, detail


def _tmem_level(fmt, w, h):
    bits = SPRITE_FORMATS[fmt]
    align = 4 if fmt == "RGBA32" else 8
    pitch = (w * bits + 7) // 8
    pitch = (pitch + align - 1) // align * align
    return pitch * h


def sprite_levels(fmt, w, h, mipmap):
    """The sizes of the levels mksprite stores (spritemaker_fit_tmem, spritemaker_calc_lods):
    halved while both sides stay at 4 or more and its own count (the levels' texels,
    plus TMEM's upper half for a palette) stays within TMEM."""
    total = _tmem_level(fmt, w, h)
    sizes = [(w, h)]
    pal = TMEM_PALETTE_HALF if fmt in ("CI4", "CI8") else 0
    if mipmap and total + pal <= TMEM_BYTES:
        mw, mh = w, h
        for _ in range(1, 8):
            mw, mh = mw // 2, mh // 2
            if mw < 4 or mh < 4:
                break
            add = _tmem_level(fmt, mw, mh)
            if total + pal + add > TMEM_BYTES:
                break
            total += add
            sizes.append((mw, mh))
    return sizes


def sprite_tmem(fmt, w, h, mipmap):
    """mksprite's TMEM count for a sprite: (bytes, levels)."""
    sizes = sprite_levels(fmt, w, h, mipmap)
    pal = TMEM_PALETTE_HALF if fmt in ("CI4", "CI8") else 0
    return sum(_tmem_level(fmt, lw, lh) for lw, lh in sizes) + pal, len(sizes)


def upload_bytes(fmt, w, h):
    """libdragon's count of one level in a multi-texture upload (rdpq_tex.c, the tex
    loader and rdpq_tex_can_upload): a 4-bit row of an even number of texels, rows
    padded to 8 bytes, an RGBA32 row counted at half (its other half lies in the
    upper half of TMEM, at the same offset)."""
    bits = SPRITE_FORMATS[fmt]
    if bits == 4:
        w = (w + 1) & ~1
    row = (w * bits + 7) // 8
    if fmt == "RGBA32":
        row >>= 1
    return (row + 7) // 8 * 8 * h


# ---- textures: how the importer finds a PNG (parser/materialParser.cpp) -------------

def texture_base(name):
    """The file name the importer's scan looks for: the image name's last part,
    Blender's ".png.001" suffix dropped."""
    base = os.path.basename(name)
    if ".png." in base:
        base = base[:base.find(".png") + 4]
    return base


def resolve_texture(glb_path, assets, name):
    """The PNG the importer loads for a Fast64 texture name: <the .glb's folder>/<name>
    if it is a PNG, else the PNG under the assets folder whose path ends in
    /<base name> (Blender's ".png.001" suffix dropped). Returns (path, candidates)."""
    if name.startswith("/"):
        return (name if os.path.isfile(name) else None), []
    direct = os.path.join(os.path.dirname(os.path.abspath(glb_path)), name)
    if os.path.isfile(direct):
        try:
            png_size(direct)
            return os.path.normpath(direct), []
        except CheckError:
            pass
    base = texture_base(name)
    found = []
    for root, _dirs, files in os.walk(assets):
        for f in files:
            # the importer's scan: the extension exactly ".png", the whole file name
            if f.endswith(".png") and f == base:
                found.append(os.path.normpath(os.path.join(root, f)))
    found.sort()
    return (found[0] if len(found) == 1 else None), found


def similar_files(assets, name):
    """Files under the assets folder whose name differs from `name` only in case
    (STONE.PNG for stone.png): neither the importer nor the build sees them."""
    out = []
    for root, _dirs, files in os.walk(assets):
        for f in files:
            if f.lower() == name.lower() and f != name:
                out.append(os.path.normpath(os.path.join(root, f)))
    return sorted(out)


# ---- one material ----------------------------------------------------------------------

def _combiner(f3d, key):
    cc = f3d.get(key)
    if not isinstance(cc, dict):
        return None
    return cc


def _uses_texture(cc, tex):
    """The importer's isCCUsingTexture, for one texture (CC_TEX0 or CC_TEX1)."""
    alpha_c = CC_TEX0_ALPHA if tex == CC_TEX0 else CC_TEX1_ALPHA
    if tex in (cc["A"], cc["B"], cc["C"], cc["D"]) or cc["C"] == alpha_c:
        return True
    return tex in (cc["A_alpha"], cc["B_alpha"], cc["C_alpha"], cc["D_alpha"])


def _alpha_reads(cc, value, with_mul=True):
    """A cycle's alpha reads `value` in A, B or D, or (with_mul) in C"""
    return value in (cc["A_alpha"], cc["B_alpha"], cc["D_alpha"]) or (with_mul and cc["C_alpha"] == value)


def _reads_shade_alpha(cc1, cc2, two, alpha_used):
    """Whether what the material draws depends on the shade alpha (the vertex alpha):
    a colour multiplier SHADE_ALPHA, or an alpha input SHADE where the alpha is used
    (alpha_used: blended or alpha-compared; in 2 cycles also the first cycle's alpha
    when the second reads it, as COMBINED_ALPHA or as an alpha input). What
    model_combiner_reads_shade_alpha() finds at load: an opaque surface whose alpha
    nobody reads (Fast64's MODULATERGBA without a compare) keeps its fog."""
    if not two:
        return cc1["C"] == CC_SHADE_ALPHA or (alpha_used and _alpha_reads(cc1, CC_SHADE))
    if CC_SHADE_ALPHA in (cc1["C"], cc2["C"]) or (alpha_used and _alpha_reads(cc2, CC_SHADE)):
        return True
    first_used = cc2["C"] == CC_COMBINED_ALPHA or (alpha_used and _alpha_reads(cc2, CC_ALPHA_COMBINED, False))
    return first_used and _alpha_reads(cc1, CC_SHADE)


def _uses_input(cc, value):
    """The colour combiner reads `value` (PRIMITIVE, ENVIRONMENT) as a colour, or its alpha"""
    alpha_c = {CC_PRIM: CC_PRIM_ALPHA, CC_ENV: CC_ENV_ALPHA}[value]
    return value in (cc["A"], cc["B"], cc["C"], cc["D"], cc["A_alpha"], cc["B_alpha"], cc["C_alpha"],
                     cc["D_alpha"]) or cc["C"] == alpha_c


def check_material(rep, glb_path, assets, mat, obj, sprite_flags):
    """The rules of one glTF material; returns its description (class, cycle,
    textures, TMEM) or None when it cannot be described."""
    name = mat.get("name") or ""
    where = _where(obj, name or "(no name)")
    if not name:
        rep.error("material-name", "%s: a material without a name: Tiny3D's importer then writes a default "
                  "material that draws with whatever the frame set before. Name the material in Blender" % where)
        return None
    extras = mat.get("extras")
    if not isinstance(extras, dict) or not extras:
        rep.error("fast64-missing", "%s: no Fast64 data in the material: export with Include > Custom Properties "
                  "on (tools/blender_model_export.py does), and use a Fast64 material (Material > Create F3D "
                  "Material, or one of the template's)" % where)
        return None
    f3d = extras.get("f3d_mat")
    if not f3d:
        f3d = extras.get("f3d_mat.001")        # Blender 5 exports a copy under this name in some cases
    if not isinstance(f3d, dict) or not f3d:
        rep.error("fast64-missing", "%s: the material's custom properties hold no f3d_mat: it is not a Fast64 "
                  "material. Convert it (Fast64: Convert to F3D) or use one of the template's" % where)
        return None

    missing = []
    rdp = f3d.get("rdp_settings")
    if not isinstance(rdp, dict):
        rdp = {}
        missing.append("rdp_settings")
    for key in RDP_REQUIRED:
        if key not in rdp:
            missing.append("rdp_settings." + key)
    if rdp.get("set_rendermode"):
        for key in RDP_RENDERMODE_REQUIRED:
            if key not in rdp:
                missing.append("rdp_settings." + key)
    ccs = {}
    for key in ("combiner1", "combiner2"):
        cc = _combiner(f3d, key)
        if cc is None:
            missing.append(key)
            continue
        for field in COMBINER_FIELDS:
            if field not in cc:
                missing.append("%s.%s" % (key, field))
        ccs[key] = cc
    for switch, colour, _label in COLOR_SWITCHES:
        if switch in f3d:
            c = f3d.get(colour)
            if not (isinstance(c, list) and len(c) == 4):
                missing.append(colour)
    if missing:
        rep.error("field-missing", "%s: Tiny3D's importer reads %s without a default, and the file does not "
                  "have %s: Blender stores a property only once it has been set. Export with "
                  "tools/blender_model_export.py (it stores every one), or set the field in Fast64's material "
                  "panel" % (where, "these fields" if len(missing) > 1 else "this field", ", ".join(missing)))
        return None
    for key, cc in ccs.items():
        for field in COMBINER_FIELDS:
            v = cc[field]
            if not isinstance(v, int) or v < 0 or v > COMBINER_RANGE[field]:
                rep.error("combiner", "%s: %s.%s is %r, not a colour-combiner input Fast64 writes" % (
                    where, key, field, v))
                return None

    info = {"name": name, "textures": [], "tmem": 0, "cycle": 1, "fog": False, "class": "opaque",
            "filter": "point", "cull": "none", "uvgen": False, "threshold": None, "fogless": False,
            "from_draw": []}
    cycletype = rdp["g_mdsft_cycletype"]
    if cycletype not in (0, 1):
        rep.error("cycle-type", "%s: Cycle Type is %s: copy and fill modes are for rectangles, never triangles "
                  "(fill mode crashes the console), and the importer would treat it as 2-cycle. Set Cycle Type to "
                  "1 Cycle (or 2 Cycle) in the material's Other Mode settings" % (
                      where, FAST64_CYCLE_TYPES[cycletype] if 0 <= cycletype < 4 else cycletype))
        return None
    two = cycletype == 1
    info["cycle"] = 2 if two else 1
    if two:
        rep.warn("cost", "%s: 2 Cycle: the RDP fills about %.2f ms per screen against %.2f in 1 Cycle (two textures, "
                 "a blend by the vertex alpha or colour need it; docs/MATERIALS.md). A budget can refuse it: "
                 "cycle2_materials 0" % (where, FILL_MS_2CYCLE, FILL_MS_1CYCLE))
    cc1, cc2 = ccs["combiner1"], ccs["combiner2"]
    info["fog"] = bool(rdp["g_fog"])
    info["uvgen"] = bool(rdp["g_tex_gen"])
    filt = rdp["g_mdsft_text_filt"]
    if not isinstance(filt, int) or not 0 <= filt <= 2:
        rep.error("field-missing", "%s: rdp_settings.g_mdsft_text_filt is %r: set Texture Filter to Point, "
                  "Average or Bilinear" % (where, filt))
        return None
    info["filter"] = FAST64_TEXT_FILTERS[filt]
    info["cull"] = {(0, 0): "none", (1, 0): "back", (0, 1): "front", (1, 1): "both"}[
        (1 if rdp["g_cull_back"] else 0, 1 if rdp["g_cull_front"] else 0)]

    # The surface: what the importer makes of the render mode (blend, Z mode, alpha compare)
    if rdp["set_rendermode"]:
        if rdp.get("rendermode_advanced_enabled"):
            rep.error("render-mode", "%s: Render Mode is set with Advanced on: Tiny3D's importer reads only the "
                      "two presets and ignores the advanced blender settings. Turn Advanced off and choose a "
                      "preset" % where)
            return None
        p1, p2 = rdp["rendermode_preset_cycle_1"], rdp["rendermode_preset_cycle_2"]
        if not (isinstance(p1, int) and 0 <= p1 < len(PRESETS_1)) or not (isinstance(p2, int) and 0 <= p2 < len(PRESETS_2)):
            rep.error("render-mode", "%s: a render-mode preset index (%r, %r) outside Fast64's lists" % (where, p1, p2))
            return None
        n1, c1 = PRESETS_1[p1]
        n2, c2 = PRESETS_2[p2]
        supported = "Opaque, Opaque Decal, Cutout, Transparent or Transparent Decal (with or without AA)"
        if "Add" in (n1, n2):
            rep.error("render-mode", "%s: Render Mode 'Add': Tiny3D's importer has no additive blender and draws "
                      "Fast64's Add as opaque (its tables, fast64Types.h). Choose Transparent and make the material "
                      "additive in the game after the load: model_set_material(&model, material, "
                      "&MODEL_MATERIAL_OPTS(.blend = MODEL_BLEND_ADD)) (docs/MATERIALS.md)" % where)
            return None
        if two:
            if c1 != "2cycle_first":
                rep.error("render-mode", "%s: 2-cycle material with %r as cycle 1's render mode: in 2-cycle mode "
                          "cycle 1 is Fog Shade, Fog Primitive or Pass and cycle 2 the surface (%s)" % (where, n1, supported))
                return None
            if c2 is None or p2 >= len(IMPORTER_RM2):
                rep.error("render-mode", "%s: Render Mode cycle 2 %r is not a surface the engine supports (the "
                          "importer draws it as another one, or reads past its table): use %s" % (where, n2, supported))
                return None
        else:
            if c1 is None or c1 == "2cycle_first":
                rep.error("render-mode", "%s: Render Mode %r is not a surface the engine supports in 1-cycle mode: "
                          "use %s" % (where, n1, supported))
                return None
            if c2 is None or p2 >= len(IMPORTER_RM2) or IMPORTER_RM2[p2][1] != IMPORTER_RM1[p1][1]:
                rep.error("render-mode", "%s: in 1-cycle mode Render Mode cycle 2 (%r) must name the same surface as "
                          "cycle 1 (%r): Tiny3D's importer takes the Z mode and alpha compare of both cycles. Set "
                          "cycle 2 to %r" % (where, n2, n1, n1))
                return None
        blend = IMPORTER_RM2[p2][0] if two else IMPORTER_RM1[p1][0]
        som = IMPORTER_RM1[p1][1] | IMPORTER_RM2[p2][1]
        info["preset"] = n2 if two else n1
    else:
        layer = f3d.get("draw_layer") or {}
        oot, sm64 = layer.get("oot", 0), layer.get("sm64", 0)
        if oot > sm64:
            blend, som = (oot == 1), (_ALPHA_COMPARE if oot == 2 else 0)
        else:
            blend, som = (sm64 > 4), (_ALPHA_COMPARE if 1 < sm64 <= 4 else 0)
        info["preset"] = "draw layer"
        rep.warn("render-mode", "%s: Set Render Mode is off: the importer takes the surface from Fast64's draw "
                 "layer (%s). Set the render mode explicitly to choose it" % (where, "translucent" if blend else
                                                                              "cutout" if som else "opaque"))
    if blend:
        info["class"] = "translucent_decal" if (som & _ZMODE_DECAL) == _ZMODE_DECAL else "translucent"
        rep.warn("translucent", "%s: translucent: blended over what is behind it, Z read without Z write (the "
                 "importer leaves Z writes on; the module turns them off for this material). Draw its parts with "
                 "model_draw_translucent() (or as a scene object flagged SCENE_OBJ_TRANSLUCENT), after every opaque "
                 "surface, CPU path included; a scenery or an instance table orders its own back to front, other "
                 "translucent objects are the game's to order (docs/MODELS.md, 'Translucent parts'); additive: "
                 "model_set_material() (docs/MATERIALS.md). A blended fill costs about %.2f ms of RDP time per "
                 "screen against %.2f opaque; a budget can refuse it: translucent_materials 0" % (
                     where, FILL_MS_BLENDED, FILL_MS_1CYCLE))
    elif som & _ALPHA_COMPARE:
        info["class"] = "cutout"
        bc = f3d.get("blend_color") if "set_blend" in f3d else None
        info["threshold"] = int(max(0.0, min(1.0, bc[3])) * 255.0) if bc else 128
        if info["threshold"] >= 255:
            rep.warn("cutout", "%s: the cut-out threshold is %d (Blend Color's alpha, which the importer reads "
                     "whenever Set Blend Color is stored, on or off): only fully opaque texels are drawn, and "
                     "bilinear filtering eats the edges. Set Blend Color's alpha to 0.5 (the export script does "
                     "when it was never set)" % (where, info["threshold"]))
    elif (som & _ZMODE_DECAL) == _ZMODE_DECAL:
        info["class"] = "decal"

    if info["fog"]:
        rep.warn("fog", "%s: Fog is on (Geometry Mode > Fog), and the engine does not read it: the module's "
                 "pass fogs every material by the scene's fog, with this switch on or off, unshaded "
                 "materials included (sent shaded then), and a pass with .fog = false fogs none "
                 "(docs/MODELS.md, 'The fog bridge'). Turn Fog off; in a fogged pass Tiny3D's fog takes "
                 "the shade alpha" % where)
    # The shade alpha: in a fogged pass Tiny3D writes the fog amount there, so the
    # module draws a material whose picture depends on it without fog (model_load())
    if _reads_shade_alpha(cc1, cc2, two, bool(blend) or bool(som & _ALPHA_COMPARE)):
        info["fogless"] = True
        rep.warn("fog", "%s: what the material draws depends on the shade alpha (the vertex alpha, Fast64's Alpha "
                 "attribute: the colour reads it, or the alpha does and is blended or compared): in a fogged pass "
                 "Tiny3D puts the fog amount there, so the module draws this material without fog "
                 "(docs/MATERIALS.md, 'Fog'). Fine in a pass without fog; for a fogged scene take the alpha or the "
                 "blend from elsewhere (a texture's alpha, the vertex colour in an unlit pass)" % where)
    # The colours the material leaves to the draw: a tint per object, or a mistake
    for value, switch, label, call in ((CC_PRIM, "set_prim", "Primitive Color", "rdpq_set_prim_color"),
                                       (CC_ENV, "set_env", "Environment Color", "rdpq_set_env_color")):
        if (_uses_input(cc1, value) or (two and _uses_input(cc2, value))) and not f3d.get(switch):
            info["from_draw"].append(label.split()[0].lower())
            rep.warn("color", "%s: the combiner reads the %s, but Set %s is off: the material does not set it, "
                     "so it draws with the colour the frame holds. A tint per object: %s() in the pass before "
                     "each draw (docs/MATERIALS.md, 'Tints'); else turn Set %s on" % (
                         where, label, label, call, label))

    # Textures: the importer loads Texture 0 and Texture 1 (whichever has an image)
    # as soon as the combiner uses either. In a 2-cycle material's second cycle
    # the RDP reads Texture 1 for TEXEL0 and the next pixel's Texture 0 for
    # TEXEL1 (libdragon's TEX0_BUG): Fast64 previews them swapped as well
    used0 = _uses_texture(cc1, CC_TEX0) or (two and _uses_texture(cc2, CC_TEX1))
    used1 = _uses_texture(cc1, CC_TEX1) or (two and _uses_texture(cc2, CC_TEX0))
    if info["uvgen"] and not used0:
        rep.error("texture-missing", "%s: Texture Gen is on but the combiner uses no Texture 0: Tiny3D's spherical "
                  "effect places Texture 0 by the normal, sized by its image. Use Texture 0 in the combiner, or "
                  "turn Texture Gen off" % where)
        return None
    if not (used0 or used1):
        return info
    if used1 and not used0:
        rep.error("texture-missing", "%s: the combiner uses Texture 1 but not Texture 0: Tiny3D's importer scales "
                  "every texture coordinate by Texture 0's size (or a size of its own when Texture 0 has no "
                  "image), so Texture 1 would be sampled at the wrong scale. Put the image in Texture 0 and use "
                  "Texture 0 in the combiner" % where)
        return None
    if used1 and not two:
        rep.error("texture-cycle", "%s: the combiner reads Texture 1 in a 1-cycle material: the RDP samples one "
                  "texel per pixel in 1-cycle mode, and its TEXEL1 input is the next pixel's Texture 0 (libdragon's "
                  "one-pass combiners have no TEX1). Set Cycle Type to 2 Cycle, sample both textures in cycle 1 "
                  "and use Combined in cycle 2 (docs/MATERIALS.md, 'Two textures')" % where)
        return None
    if two and _uses_texture(cc2, CC_TEX1):
        rep.warn("texture-cycle", "%s: combiner cycle 2 reads TEXEL1: in the second cycle the RDP reads the next "
                 "pixel's Texture 0 there (libdragon's TEX0_BUG), one pixel off what Fast64 previews. Sample the "
                 "textures in cycle 1 and use Combined in cycle 2" % where)
    if two and cc1["C"] == CC_SHADE and {cc1["A"], cc1["B"]} == {CC_TEX0, CC_TEX1}:
        rep.warn("shade-blend", "%s: blends Texture 0 and Texture 1 by the shade colour: in a lit pass the light "
                 "is part of it and moves the blend. Draw these parts in an unlit pass (model_pass_begin_ex() "
                 "with a NULL light), or blend by the vertex alpha in a pass without fog (docs/MATERIALS.md, "
                 "'Two textures')" % where)
    textures = []
    for slot, key, used in ((0, "tex0", used0), (1, "tex1", used1)):
        tex = f3d.get(key)
        tex = tex if isinstance(tex, dict) else {}
        image = (tex.get("tex") or {}).get("name") if isinstance(tex.get("tex"), dict) else None
        if tex.get("use_tex_reference"):
            rep.error("texture-missing", "%s: Texture %d is a texture reference: models draw only images (a "
                      "reference needs a callback the engine does not have yet). Set an image" % (where, slot))
            return None
        if not used:
            if image:
                rep.error("texture-unused", "%s: Texture %d has an image (%s) the combiner does not use: Tiny3D's "
                          "importer loads it anyway (it ignores Use Texture), costing TMEM and an upload per draw. "
                          "Remove the image from Texture %d" % (where, slot, image, slot))
                return None
            continue
        if not image:
            rep.error("texture-missing", "%s: the combiner uses Texture %d but it has no image: Tiny3D would draw "
                      "with whatever texture memory holds. Choose the image in Texture %d" % (where, slot, slot))
            return None
        axes = {}
        for axis in ("S", "T"):
            fields = tex.get(axis)
            fields = fields if isinstance(fields, dict) else {}
            lack = [f for f in TILE_REQUIRED if f not in fields]
            if lack:
                rep.error("tile-fields", "%s: Texture %d %s lacks %s: Tiny3D's importer reads Low, High, Mask and "
                          "Shift of each axis without defaults, and Blender stores only fields that were set "
                          "(with Autoprop on, often none). Export with tools/blender_model_export.py, which "
                          "stores them, or turn Autoprop off and set the four fields of S and T" % (
                              where, slot, axis, ", ".join(lack)))
                return None
            axes[axis] = fields
        path, candidates = resolve_texture(glb_path, assets, image)
        base = texture_base(image)
        cased = similar_files(assets, base)
        if path is None and (cased or (base.lower().endswith(".png") and not base.endswith(".png"))):
            want = os.path.splitext(base)[0] + ".png"
            rep.error("texture-missing", "%s: Texture %d %s: %s, but the importer and the build see only file "
                      "names ending in a lower-case .png. Rename the file and the Blender image to %s" % (
                          where, slot, image,
                          "the file is " + ", ".join(os.path.relpath(c, assets) for c in cased) if cased
                          else "the name ends in another case of .png", want))
            return None
        if path is None:
            if len(candidates) > 1:
                rep.error("texture-missing", "%s: Texture %d %s matches %d files under %s (%s): the importer takes "
                          "whichever it finds first. Keep one file of that name in the assets folder" % (
                              where, slot, image, len(candidates), assets,
                              ", ".join(os.path.relpath(c, assets) for c in candidates)))
            else:
                rep.error("texture-missing", "%s: Texture %d %s is not a PNG in %s: Tiny3D's importer finds a "
                          "texture by its image's name, which must be the file's name (\"stone.png\"). Save the "
                          "image as <assets>/<name>.png and give the Blender image that name" % (
                              where, slot, image, assets))
            return None
        if os.path.normcase(os.path.dirname(os.path.abspath(path))) != os.path.normcase(os.path.abspath(assets)):
            rep.error("texture-missing", "%s: Texture %d is %s, not at the top of %s: the build converts only "
                      "<assets>/*.png into sprites, and the importer would name rom:/%s. Move the PNG to %s" % (
                          where, slot, os.path.relpath(path, assets), assets,
                          os.path.relpath(os.path.splitext(path)[0], assets).replace(os.sep, "/") + ".sprite", assets))
            return None
        stem = os.path.splitext(os.path.basename(path))[0]
        w, h = png_size(path)
        sidecar = os.path.join(assets, stem + ".mksprite")
        flags = open(sidecar).read().strip() if os.path.isfile(sidecar) else sprite_flags
        fmt, mipmap, detail = parse_sprite_flags(flags)
        source = os.path.basename(sidecar) if os.path.isfile(sidecar) else "the default flags (%s)" % sprite_flags
        if fmt is None or fmt == "AUTO" or fmt not in SPRITE_FORMATS:
            rep.error("texture-format", "%s: %s gives %s.png no explicit --format (%s): mksprite would choose "
                      "one by itself. Write it, e.g. --format CI4" % (where, source, stem, fmt or "none"))
            return None
        if detail:
            rep.error("texture-format", "%s: %s gives %s.png a detail texture (--detail): a detail sprite "
                      "takes a second tile, which Tiny3D's materials use themselves. Remove --detail" % (
                          where, source, stem))
            return None
        f64 = tex.get("tex_format", FAST64_TEX_FORMATS.index(FAST64_TEX_FORMAT_DEFAULT))
        f64name = FAST64_TEX_FORMATS[f64] if isinstance(f64, int) and 0 <= f64 < len(FAST64_TEX_FORMATS) else str(f64)
        if f64name != fmt:
            rep.error("texture-format", "%s: Texture %d Format is %s in Fast64, but %s.png becomes a %s "
                      "sprite (%s): the console loads the sprite, while Fast64 previews and checks TMEM for its own "
                      "format. Set Format to %s (the export script does), or change the sidecar" % (
                          where, slot, f64name, stem, fmt, source, fmt))
            return None
        for axis, size in (("S", w), ("T", h)):
            f = axes[axis]
            if not f.get("clamp") and size & (size - 1):
                rep.error("texture-wrap", "%s: Texture %d %s.png is %dx%d and %s %s along %s: libdragon wraps and "
                          "mirrors a texture only along a side that is a power of two, and asserts at load "
                          "otherwise. Turn on Clamp %s in Texture %d, or make the image's %s a power of two" % (
                              where, slot, stem, w, h, "mirrors" if f.get("mirror") else "wraps",
                              "its " + ("width" if axis == "S" else "height"), axis, axis, slot,
                              "width" if axis == "S" else "height"))
                return None
        sizes = sprite_levels(fmt, w, h, mipmap)
        textures.append({"slot": slot, "path": path, "stem": stem, "fmt": fmt, "w": w, "h": h,
                         "mipmap": len(sizes) > 1, "levels": len(sizes), "axes": axes,
                         "upload": sum(upload_bytes(fmt, lw, lh) for lw, lh in sizes)})
    # Two textures: Tiny3D uploads Texture 0, then Texture 1 (the same file once,
    # rdpq_tex_reuse), each with rdpq_sprite_upload(), which sets the TLUT mode from
    # its sprite's format and loads a CI palette into palette 0
    distinct = {}
    for t in textures:
        distinct.setdefault(t["path"], t)
    names = ", ".join("%s.png (%s)" % (t["stem"], t["fmt"]) for t in distinct.values())
    if len(distinct) > 1:
        ci = [t for t in distinct.values() if t["fmt"] in ("CI4", "CI8")]
        if len(ci) > 1:
            rep.error("texture-pair", "%s: two different CI textures (%s): Tiny3D loads each one's palette into "
                      "palette 0, so the second's colours replace the first's. Use one CI texture, the same CI file "
                      "in both slots, or two textures that are not CI" % (where, names))
            return None
        if ci:
            rep.error("texture-pair", "%s: a CI texture and one that is not (%s): each texture's upload sets the "
                      "RDP's palette (TLUT) mode for its own format and the second one's wins, so one of them is "
                      "drawn through the wrong mode (CI indices read as intensities, or texels looked up in the "
                      "palette). Make both CI (the same file) or neither" % (where, names))
            return None
        if any(t["mipmap"] for t in textures):
            rep.error("texture-pair", "%s: a texture with mip levels and a second texture: the mip levels take "
                      "the tiles after Texture 0, Texture 1's among them. Drop --mipmap or the second texture" % where)
            return None
    if any(t["mipmap"] for t in textures):
        if two:
            rep.error("tmem", "%s: a mipmapped texture in a 2-cycle material: interpolated mip levels need the "
                      "second cycle themselves, and libdragon's RSP code asserts on a 2-cycle combiner with them. "
                      "Use 1 Cycle, or drop --mipmap" % where)
            return None
        info["cycle"] = 2                       # the RDP blends two levels in its second cycle
        rep.warn("cost", "%s: mip levels: the RDP interpolates them in its second cycle, about %.2f ms per screen "
                 "against %.2f without (docs/MATERIALS.md, 'Mip levels'); counted as cycle2_materials" % (
                     where, FILL_MS_2CYCLE, FILL_MS_1CYCLE))
    # TMEM as libdragon's multi-texture upload counts it: the levels' rows padded to
    # 8 bytes (RGBA32 at half), within 4,096 bytes, or 2,048 once a CI texture (its
    # palettes take the upper half) or an RGBA32 one (its second half lies there) is in
    data = sum(t["upload"] for t in distinct.values())
    half = [t for t in distinct.values() if t["fmt"] in ("CI4", "CI8", "RGBA32")]
    limit = TMEM_PALETTE_HALF if half else TMEM_BYTES
    if data > limit:
        rep.error("tmem", "%s: its textures need %d bytes of TMEM (%s)%s, more than the %d %s: libdragon asserts "
                  "when the material loads. Use a smaller image or a 4-bit format (CI4, I4)" % (
                      where, data, " + ".join("%s.png %s %dx%d%s" % (
                          t["stem"], t["fmt"], t["w"], t["h"], " with %d levels" % t["levels"] if t["mipmap"] else "")
                          for t in distinct.values()),
                      " in its lower half" if half else "", limit,
                      "of the lower half (a %s texture uses the upper half for %s)" % (
                          half[0]["fmt"], "its palettes" if half[0]["fmt"] != "RGBA32" else "its second half")
                      if half else "there are"))
        return None
    # What the material takes of TMEM: its texels, the palettes' half, RGBA32's second half
    tmem = data + (TMEM_PALETTE_HALF if any(t["fmt"] in ("CI4", "CI8") for t in half) else 0) + \
        sum(t["upload"] for t in half if t["fmt"] == "RGBA32")
    info["textures"] = textures
    info["tmem"] = tmem
    return info


# ---- the model --------------------------------------------------------------------------

def load_budget(path):
    """The budget: the defaults, the file's "model", "models" and "total" over them."""
    budget = {"model": dict(DEFAULT_BUDGET["model"]), "models": {}, "total": dict(DEFAULT_BUDGET["total"])}
    if not path:
        return budget
    try:
        with open(path) as fh:
            data = json.load(fh)
    except (OSError, ValueError) as exc:
        raise CheckError("budget %s: %s" % (path, exc))
    if not isinstance(data, dict):
        raise CheckError("budget %s: the file is a JSON object with \"model\", \"models\" and \"total\"" % path)

    def limits(obj, where):
        if not isinstance(obj, dict):
            raise CheckError("budget %s: %s is an object of limits" % (path, where))
        out = {}
        for k, v in obj.items():
            if k.startswith("_"):
                continue                        # a comment
            if k not in BUDGET_KEYS:
                raise CheckError("budget %s: %s has no limit %r (the keys: %s)" % (path, where, k, ", ".join(BUDGET_KEYS)))
            if v is not None and (not isinstance(v, int) or isinstance(v, bool) or v < 0):
                raise CheckError("budget %s: %s.%s is %r: a count of 0 or more, or null for no limit" % (path, where, k, v))
            out[k] = v
        return out
    for k in data:
        if k not in ("model", "models", "total") and not k.startswith("_"):
            raise CheckError("budget %s: unknown section %r (model, models, total)" % (path, k))
    budget["model"].update(limits(data.get("model", {}), "model"))
    budget["total"].update(limits(data.get("total", {}), "total"))
    models = data.get("models", {})
    if not isinstance(models, dict):
        raise CheckError("budget %s: models maps a model's name to its limits" % path)
    for name, obj in models.items():
        if not name.startswith("_"):
            budget["models"][name] = limits(obj, "models." + name)
    return budget


def model_name(path):
    return os.path.splitext(os.path.basename(path))[0]


def check_model(glb_path, assets, scale=MODEL_SCALE_DEFAULT, budget_path=None, sprite_flags=MKSPRITE_FLAGS_DEFAULT,
                t3dm_path=None, name=None):
    """Every rule on one .glb (and, with t3dm_path, on the importer's output). Returns a Report."""
    rep = Report(glb_path)
    name = name or model_name(glb_path)
    try:
        budget = load_budget(budget_path)
    except CheckError as exc:
        rep.error("budget", str(exc))
        return rep
    try:
        doc, binary = read_glb(glb_path)
        _check_doc(rep, doc, binary, glb_path, assets, scale, sprite_flags)
        if t3dm_path and not rep.errors:
            _check_t3dm(rep, t3dm_path)
        if not rep.errors:
            limits = dict(budget["model"])
            limits.update(budget["models"].get(name, {}))
            _check_budget(rep, rep.stats, limits, "model %s" % name, skip=() if t3dm_path else T3DM_KEYS)
            _rows(rep, name, t3dm_path is not None)
    except CheckError as exc:
        rep.error("glb", str(exc))
    except (KeyError, IndexError, TypeError, ValueError, struct.error) as exc:
        rep.error("glb", "the file does not parse as an exported glTF model (%s: %s)" % (type(exc).__name__, exc))
    return rep


def _check_doc(rep, doc, binary, glb_path, assets, scale, sprite_flags):
    if doc.get("skins"):
        rep.error("skin", "the file holds %d skin(s) (an armature): skinned models and skeletal animation come "
                  "with Phase 5. Export the meshes without the armature" % len(doc["skins"]))
    if doc.get("animations"):
        rep.error("animation", "the file holds %d animation(s): animations come with Phase 5 (Tiny3D's importer "
                  "would add them to the model). Export without animation (Animation > off)" % len(doc["animations"]))
    if rep.errors:
        return
    nodes = doc.get("nodes", [])
    mats = doc.get("materials", [])
    parent = {c: i for i, n in enumerate(nodes) for c in n.get("children", [])}
    for ni, node in enumerate(nodes):
        if "mesh" not in node:
            continue
        chain, i = [], ni
        while i is not None and len(chain) <= len(nodes):
            chain.append(i)
            i = parent.get(i)
        for i in chain:
            if "matrix" in nodes[i]:
                rep.error("geometry", "%s: node \"%s\" carries its transform as a matrix: Tiny3D's importer reads "
                          "a node's translation, rotation and scale only, and would place the object as if it had "
                          "none. Export from Blender's glTF exporter, which writes them separately" % (
                              _where(node.get("name") or "node %d" % ni), nodes[i].get("name") or "node %d" % i))
                return
    worlds = node_world_matrices(doc)
    stats = {"scale": scale, "triangles": 0, "objects": 0, "degenerate_triangles": 0, "in_vertices": 0, "materials": 0,
             "textures": 0, "tmem_bytes": 0, "cycle2_materials": 0, "cutout_materials": 0,
             "translucent_materials": 0, "decal_materials": 0, "fog_materials": 0}
    mat_info, mat_tris = {}, {}
    lo, hi = [INT16_MAX] * 3, [INT16_MIN] * 3
    for ni, node in enumerate(nodes):
        if "mesh" not in node:
            continue
        nname = node.get("name") or "node %d" % ni
        if nname.startswith("fast64_f3d_material_library"):
            continue
        mesh = doc["meshes"][node["mesh"]]
        m = worlds[ni]
        for pi, prim in enumerate(mesh.get("primitives", [])):
            attrs = prim.get("attributes", {})
            where = _where(nname)
            if prim.get("mode", 4) != 4:
                rep.error("geometry", "%s: primitive %d is not triangles (glTF mode %d): Tiny3D's importer reads "
                          "triangles only" % (where, pi, prim.get("mode")))
                continue
            if "targets" in prim:
                rep.error("animation", "%s: shape keys (morph targets): Tiny3D has none and its importer drops "
                          "them. Apply or remove the shape keys" % where)
                continue
            if "JOINTS_0" in attrs or "WEIGHTS_0" in attrs:
                rep.error("skin", "%s: skinned vertices (joints and weights): skinned models come with Phase 5. "
                          "Export without the armature" % where)
                continue
            if "material" not in prim:
                rep.error("material-missing", "%s: faces without a material: Tiny3D's importer drops them "
                          "silently. Give every face a Fast64 material" % where)
                continue
            if "POSITION" not in attrs or "NORMAL" not in attrs:
                rep.error("geometry", "%s: no %s: export with normals (the export script does)" % (
                    where, "positions" if "POSITION" not in attrs else "normals"))
                continue
            if "indices" not in prim:
                rep.error("geometry", "%s: the primitive has no index list: Tiny3D's importer draws nothing of it. "
                          "Export from Blender's glTF exporter, which writes one" % where)
                continue
            mat = mats[prim["material"]]
            mname = mat.get("name") or ""
            if mname not in mat_info:
                mat_info[mname] = check_material(rep, glb_path, assets, mat, nname, sprite_flags)
                mat_tris[mname] = 0
            info = mat_info[mname]
            pos = accessor(doc, binary, attrs["POSITION"])
            idx = [i[0] for i in accessor(doc, binary, prim["indices"])]
            stats["in_vertices"] += len(pos)
            if len(idx) % 3:
                rep.error("geometry", "%s: %d indices, not a multiple of 3" % (where, len(idx)))
                continue
            q = []
            bad = None
            for p in pos:
                w = _transform(m, p)
                r = tuple(int(_round_half_away(c * scale)) for c in w)
                if bad is None and any(c < INT16_MIN or c > INT16_MAX for c in r):
                    bad = (w, r)
                q.append(r)
                for k in range(3):
                    lo[k], hi[k] = min(lo[k], r[k]), max(hi[k], r[k])
            if bad:
                lim = INT16_MAX / float(scale)
                rep.error("position-range", "%s: a vertex at (%.2f, %.2f, %.2f) Blender units (glTF axes) is "
                          "(%d, %d, %d) after the scale of %d: outside the 16-bit range of Tiny3D's vertices "
                          "(+-32767; +-%.0f Blender units at this scale), where it would wrap to the other side. "
                          "Move the object nearer the origin, split the model, or lower MODEL_SCALE" % (
                              where, bad[0][0], bad[0][1], bad[0][2], bad[1][0], bad[1][1], bad[1][2], scale, lim))
                continue
            if info and info["textures"] and "TEXCOORD_0" in attrs:
                tw, th = info["textures"][0]["w"], info["textures"][0]["h"]
                for uv in accessor(doc, binary, attrs["TEXCOORD_0"]):
                    if abs(uv[0] * tw) > UV_TEXEL_LIMIT or abs(uv[1] * th) > UV_TEXEL_LIMIT:
                        rep.error("uv-range", "%s: a texture coordinate (%.2f, %.2f) is %d texels "
                                  "from the image's origin: Tiny3D stores coordinates as 16-bit numbers of 1/32 "
                                  "texel, so beyond +-%d texels they wrap. Keep the UVs within +-%.1f repeats of "
                                  "the %dx%d image (move the island nearer 0..1)" % (
                                      _where(nname, mname), uv[0], uv[1], int(max(abs(uv[0] * tw), abs(uv[1] * th))),
                                      UV_TEXEL_LIMIT + 1, (UV_TEXEL_LIMIT + 1) / float(max(tw, th)), tw, th))
                        break
            elif info and info["textures"]:
                rep.error("uv-range", "%s: the material is textured but the mesh has no UV map: "
                          "add one named UVMap" % _where(nname, mname))
            for t in range(0, len(idx), 3):
                a, b, c = idx[t:t + 3]
                if max(a, b, c) >= len(q):
                    raise CheckError("%s: an index past the vertex list" % where)
                pa, pb, pc = q[a], q[b], q[c]
                u = (pb[0] - pa[0], pb[1] - pa[1], pb[2] - pa[2])
                v = (pc[0] - pa[0], pc[1] - pa[1], pc[2] - pa[2])
                cross = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
                if cross == (0, 0, 0):
                    stats["degenerate_triangles"] += 1
            tris = len(idx) // 3
            stats["triangles"] += tris
            stats["objects"] += 1
            mat_tris[mname] = mat_tris.get(mname, 0) + tris
    if stats["objects"] == 0 and not rep.errors:
        rep.error("geometry", "the file has no mesh with triangles (only the selection is exported: was the "
                  "object selected?)")
    textures = set()
    for mname, info in mat_info.items():
        if info is None:
            continue
        stats["materials"] += 1
        for t in info["textures"]:
            textures.add(t["path"])
        stats["tmem_bytes"] = max(stats["tmem_bytes"], info["tmem"])
        stats["cycle2_materials"] += info["cycle"] == 2
        stats["cutout_materials"] += info["class"] == "cutout"
        stats["translucent_materials"] += info["class"] in ("translucent", "translucent_decal")
        stats["decal_materials"] += info["class"] in ("decal", "translucent_decal")
        stats["fog_materials"] += info["fog"]
        info["tris"] = mat_tris.get(mname, 0)
    stats["textures"] = len(textures)
    stats["texture_files"] = sorted(textures)
    stats["bounds"] = (lo, hi) if stats["objects"] else None
    rep.stats.update(stats)
    rep.stats["material_info"] = [mat_info[k] for k in sorted(mat_info) if mat_info[k] is not None]


# ---- the importer's output (Tiny3D's model format, version 4; docs/modelFormat.md) -------

def read_t3dm(path):
    """What the importer wrote: objects, their parts (vertex loads), vertices, the texture paths."""
    with open(path, "rb") as fh:
        data = fh.read()
    if data[:4] != T3DM_MAGIC:
        raise CheckError("%s is not a Tiny3D model of version 4 (T3M\\x04)" % path)
    chunks, = struct.unpack_from(">I", data, 4)
    string_table, = struct.unpack_from(">I", data, 0x18)
    out = {"objects": 0, "parts": 0, "vertices": 0, "triangles": 0, "max_load": 0, "materials": [],
           "file_bytes": len(data)}

    def cstr(off):
        end = data.index(b"\0", string_table + off)
        return data[string_table + off:end].decode("utf-8", "replace")
    for c in range(chunks):
        word, = struct.unpack_from(">I", data, 0x2C + c * 4)
        kind, off = chr(word >> 24), word & 0xFFFFFF
        if kind == "O":
            _name, nparts, ntris = struct.unpack_from(">IHH", data, off)
            out["objects"] += 1
            out["triangles"] += ntris
            for p in range(nparts):
                _vo, vcount = struct.unpack_from(">IH", data, off + 0x20 + p * 0x18)
                out["parts"] += 1
                out["vertices"] += vcount
                out["max_load"] = max(out["max_load"], vcount)
        elif kind == "M":
            name_off, = struct.unpack_from(">I", data, off + 0x30)
            paths = []
            for t in (0x34, 0x60):
                _ref, path_off, _hash = struct.unpack_from(">III", data, off + t)
                if path_off:
                    paths.append(cstr(path_off))
            out["materials"].append((cstr(name_off), paths))
    return out


def _check_t3dm(rep, t3dm_path, assets_prefix="rom:/"):
    t = read_t3dm(t3dm_path)
    rep.stats["vertices"] = t["vertices"]
    rep.stats["parts"] = t["parts"]
    rep.stats["max_load"] = t["max_load"]
    rep.stats["file_bytes"] = t["file_bytes"]
    expect = {}
    for info in rep.stats.get("material_info", []):
        expect[info["name"]] = sorted({assets_prefix + tx["stem"] + ".sprite" for tx in info["textures"]})
    for mname, paths in t["materials"]:
        if mname in expect and sorted(set(paths)) != expect[mname]:
            rep.error("texture-missing", 'material "%s": Tiny3D\'s importer wrote the texture path(s) %s where the '
                      "build converts %s: the file would load a sprite that is not in the ROM" % (
                          mname, ", ".join(paths) or "none", ", ".join(expect[mname])))
    if t["max_load"] > T3D_VERTEX_LOAD:
        rep.error("geometry", "the importer wrote a vertex load of %d vertices, more than Tiny3D's %d" % (
            t["max_load"], T3D_VERTEX_LOAD))


# ---- budget and rows ----------------------------------------------------------------------

def _check_budget(rep, stats, limits, what, skip=()):
    for key in BUDGET_KEYS:
        lim = limits.get(key)
        if lim is None or key in skip or key not in stats:
            continue
        if stats[key] > lim:
            if key == "degenerate_triangles":
                rep.error("degenerate", "%s: %d triangle(s) have no area once positions are rounded to whole "
                          "engine units (1/%d of a Blender unit at MODEL_SCALE %d): they cost the RSP and draw "
                          "nothing. Merge by distance (Mesh > Clean Up), dissolve degenerate faces, or allow "
                          "them in the budget (degenerate_triangles)" % (
                              what, stats[key], stats.get("scale", MODEL_SCALE_DEFAULT),
                              stats.get("scale", MODEL_SCALE_DEFAULT)))
            else:
                rep.error("budget", "%s: %s %d is over the budget's %d (%s)" % (what, key, stats[key], lim,
                                                                                    "the game's budget file"))


def _rows(rep, name, have_t3dm):
    s = rep.stats

    def val(key):
        return str(s[key]) if have_t3dm or key not in T3DM_KEYS else "-"
    b = s.get("bounds")
    bounds = "%d..%d/%d..%d/%d..%d" % (b[0][0], b[1][0], b[0][1], b[1][1], b[0][2], b[1][2]) if b else "-"
    rep.rows.append("MODEL,%s,tris=%d,verts=%s,objects=%d,parts=%s,max_load=%s,materials=%d,textures=%d,"
                    "tmem_max=%d,bytes=%s,cycle2=%d,cutout=%d,translucent=%d,decal=%d,fog=%d,degenerate=%d,"
                    "bounds=%s" % (
                        name, s["triangles"], val("vertices"), s["objects"], val("parts"),
                        str(s["max_load"]) if have_t3dm else "-", s["materials"], s["textures"], s["tmem_bytes"],
                        val("file_bytes"), s["cycle2_materials"], s["cutout_materials"],
                        s["translucent_materials"], s["decal_materials"], s["fog_materials"],
                        s["degenerate_triangles"], bounds))
    for info in s.get("material_info", []):
        tex = "+".join("%s:%s:%dx%d%s" % (t["stem"], t["fmt"], t["w"], t["h"], ":mip%d" % t["levels"] if t["mipmap"] else "")
                       for t in info["textures"]) or "-"
        rep.rows.append("MODEL_MAT,%s,%s,class=%s,cycle=%d,tris=%d,tex=%s,tmem=%d,filter=%s,cull=%s,fog=%d%s%s%s%s" % (
            name, info["name"], info["class"], info["cycle"], info.get("tris", 0), tex, info["tmem"],
            info["filter"], info["cull"], 1 if info["fog"] else 0,
            ",threshold=%d" % info["threshold"] if info["threshold"] is not None else "",
            ",uvgen=1" if info.get("uvgen") else "", ",fogless=1" if info.get("fogless") else "",
            ",from_draw=%s" % "+".join(info["from_draw"]) if info.get("from_draw") else ""))


def check_total(glbs, assets, t3dm_dir, scale=MODEL_SCALE_DEFAULT, budget_path=None,
                sprite_flags=MKSPRITE_FLAGS_DEFAULT):
    """The "total" budget over all of a game's models. Returns a Report."""
    rep = Report("models")
    try:
        budget = load_budget(budget_path)
    except CheckError as exc:
        rep.error("budget", str(exc))
        return rep
    total = {k: 0 for k in BUDGET_KEYS}
    textures = set()
    for glb in glbs:
        t3dm = os.path.join(t3dm_dir, model_name(glb) + ".t3dm")
        one = check_model(glb, assets, scale, budget_path, sprite_flags, t3dm if os.path.isfile(t3dm) else None)
        if one.errors:
            rep.errors += one.errors
            continue
        for k in BUDGET_KEYS:
            if k == "tmem_bytes":
                total[k] = max(total[k], one.stats.get(k, 0))
            elif k != "textures":
                total[k] += one.stats.get(k, 0)
        textures.update(one.stats.get("texture_files", []))
    total["textures"] = len(textures)
    if not rep.errors:
        _check_budget(rep, total, budget["total"], "all models")
    rep.rows.append("MODELS,total,count=%d,tris=%d,verts=%d,objects=%d,parts=%d,materials=%d,textures=%d,"
                    "tmem_max=%d,bytes=%d,cycle2=%d,cutout=%d,translucent=%d,decal=%d,fog=%d" % (
                        len(glbs), total["triangles"], total["vertices"], total["objects"], total["parts"],
                        total["materials"], total["textures"], total["tmem_bytes"], total["file_bytes"],
                        total["cycle2_materials"], total["cutout_materials"], total["translucent_materials"],
                        total["decal_materials"], total["fog_materials"]))
    return rep


# ---- the self-test ------------------------------------------------------------------------
#
# Every rule against a file built here from a small dict: a good model, then one
# copy per rule that breaks exactly that rule. No binary fixture is committed.

def write_glb(path, doc, binary):
    text = json.dumps(doc).encode("utf-8")
    text += b" " * (-len(text) % 4)
    binary = binary + b"\0" * (-len(binary) % 4)
    out = struct.pack("<III", 0x46546C67, 2, 12 + 8 + len(text) + 8 + len(binary))
    out += struct.pack("<II", len(text), 0x4E4F534A) + text
    out += struct.pack("<II", len(binary), 0x004E4942) + binary
    with open(path, "wb") as fh:
        fh.write(out)


def _png_bytes(w, h):
    raw = b"".join(b"\0" + b"\x80" * w for _ in range(h))
    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 0, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


def _f3d(textured=True, image="stone.png", fmt="CI4", **over):
    """A Fast64 material's custom properties as Blender 5.2 + Fast64 2.6.1 export them
    after tools/blender_model_export.py (1-cycle, opaque, every field stored)."""
    tile = {"low": 0.0, "high": 31.0, "mask": 5, "shift": 0, "clamp": 0, "mirror": 0}
    f3d = {
        "combiner1": {"A": 1, "B": 8, "C": 4, "D": 7, "A_alpha": 7, "B_alpha": 7, "C_alpha": 7, "D_alpha": 6}
        if textured else {"A": 8, "B": 8, "C": 16, "D": 4, "A_alpha": 7, "B_alpha": 7, "C_alpha": 7, "D_alpha": 6},
        "combiner2": {"A": 8, "B": 8, "C": 16, "D": 0, "A_alpha": 7, "B_alpha": 7, "C_alpha": 7, "D_alpha": 0},
        "tex0": {"tex_set": 1, "tex": {"name": image, "type": "Image"},
                 "tex_format": FAST64_TEX_FORMATS.index(fmt), "autoprop": 0, "S": dict(tile), "T": dict(tile)}
        if textured else {"tex_set": 1},
        "tex1": {"tex_set": 1},
        "set_prim": 0, "prim_color": [1.0, 1.0, 1.0, 1.0], "set_env": 0, "env_color": [1.0, 1.0, 1.0, 1.0],
        "set_blend": 0, "blend_color": [0.0, 0.0, 0.0, 0.5],
        "rdp_settings": {"g_mdsft_cycletype": 0, "g_cull_back": 1, "g_cull_front": 0, "g_fog": 0,
                         "g_mdsft_text_filt": 2, "g_tex_gen": 0, "set_rendermode": 1,
                         "rendermode_advanced_enabled": 0, "rendermode_preset_cycle_1": 1,
                         "rendermode_preset_cycle_2": 1},
    }
    for k, v in over.items():
        f3d[k] = v
    return f3d


def make_model(mats=None, positions=None, triangles=None, uvs=None, node=None, extra=None):
    """(doc, binary) of a one-object model: a quad by default, one primitive per material."""
    positions = positions or [(0.0, 0.0, 0.0), (1.0, 0.0, 0.0), (1.0, 1.0, 0.0), (0.0, 1.0, 0.0)]
    triangles = triangles or [(0, 1, 2), (0, 2, 3)]
    uvs = uvs or [(0.0, 0.0), (1.0, 0.0), (1.0, 1.0), (0.0, 1.0)][:len(positions)] + \
        [(0.0, 0.0)] * max(0, len(positions) - 4)
    mats = mats if mats is not None else [{"name": "stone", "extras": {"f3d_mat": _f3d()}}]
    binary = b""
    views, accs = [], []

    def add(data, ctype, typ, count):
        nonlocal binary
        binary += b"\0" * (-len(binary) % 4)
        views.append({"buffer": 0, "byteOffset": len(binary), "byteLength": len(data)})
        binary += data
        accs.append({"bufferView": len(views) - 1, "componentType": ctype, "type": typ, "count": count})
        return len(accs) - 1
    p = add(b"".join(struct.pack("<fff", *v) for v in positions), 5126, "VEC3", len(positions))
    n = add(struct.pack("<fff", 0, 0, 1) * len(positions), 5126, "VEC3", len(positions))
    t = add(b"".join(struct.pack("<ff", *v) for v in uvs), 5126, "VEC2", len(positions))
    prims = []
    for mi in range(max(1, len(mats))):
        i = add(b"".join(struct.pack("<HHH", *tri) for tri in triangles), 5123, "SCALAR", 3 * len(triangles))
        prim = {"attributes": {"POSITION": p, "NORMAL": n, "TEXCOORD_0": t}, "indices": i}
        if mats:
            prim["material"] = mi
        prims.append(prim)
    doc = {"asset": {"version": "2.0"}, "scene": 0, "scenes": [{"nodes": [0]}],
           "nodes": [dict({"mesh": 0, "name": "box"}, **(node or {}))],
           "meshes": [{"name": "box", "primitives": prims}], "materials": mats,
           "accessors": accs, "bufferViews": views, "buffers": [{"byteLength": len(binary)}]}
    if extra:
        doc.update(extra)
    return doc, binary


def _write_t3dm(path, tex_path="rom:/stone.sprite", parts=((4, 6),), mat_name="stone"):
    """A minimal Tiny3D model file (version 4): one object, one material."""
    strings = b"S\0" + mat_name.encode() + b"\0" + tex_path.encode() + b"\0"
    name_off, tex_off = 2, 2 + len(mat_name) + 1
    chunks = 2
    head = bytearray(0x2C + 4 * chunks)
    obj = struct.pack(">IHHIIIhhhhhh", 0, len(parts), sum(p[1] // 3 for p in parts), 0, 0, 0, 0, 0, 0, 1, 1, 1)
    for vcount, nidx in parts:
        obj += struct.pack(">IHHIHHBBBBBBBB", 0, vcount, 0, 0, nidx, 0xFFFF, 0, 0, 0, 0, 0, 0, 0, 0)
    mat = bytearray(0x8C)
    struct.pack_into(">I", mat, 0x30, name_off)
    struct.pack_into(">III", mat, 0x34, 0, tex_off, 1)
    o_obj = len(head)
    o_mat = o_obj + len(obj)
    o_str = o_mat + len(mat)
    head[0:4] = T3DM_MAGIC
    struct.pack_into(">I", head, 4, chunks)
    struct.pack_into(">I", head, 0x18, o_str)
    struct.pack_into(">I", head, 0x2C, (ord("O") << 24) | o_obj)
    struct.pack_into(">I", head, 0x30, (ord("M") << 24) | o_mat)
    with open(path, "wb") as fh:
        fh.write(bytes(head) + obj + bytes(mat) + strings)


def selftest(verbose=False):
    tmp = tempfile.mkdtemp(prefix="model_check_")
    try:
        return _selftest(tmp, verbose)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


def _selftest(tmp, verbose):
    failures = []
    counts = {"accepted": 0, "refused": 0}
    assets = os.path.join(tmp, "assets")
    models = os.path.join(assets, "models")
    os.makedirs(models)
    os.makedirs(os.path.join(assets, "blender"))
    for name, (w, h), flags in (("stone", (32, 32), "--format CI4"), ("wide", (96, 32), "--format CI4"),
                                ("big", (64, 64), "--format RGBA16"), ("rgba", (32, 32), None),
                                ("auto", (32, 32), "--dither NONE"), ("mip", (32, 32), "--format CI4 --mipmap BOX"),
                                ("detail", (32, 32), "--format I4 --detail"), ("leaf", (32, 32), "--format CI4"),
                                ("i4", (32, 32), "--format I4"), ("mipi4", (32, 32), "--format I4 --mipmap BOX"),
                                ("ia8", (32, 32), "--format IA8"), ("rgba32", (32, 32), "--format RGBA32"),
                                ("rgba32s", (16, 16), "--format RGBA32"), ("rgba16", (32, 32), "--format RGBA16"),
                                ("case", (32, 32), "--format CI4")):
        with open(os.path.join(assets, name + ".png"), "wb") as fh:
            fh.write(_png_bytes(w, h))
        if flags:
            with open(os.path.join(assets, name + ".mksprite"), "w") as fh:
                fh.write(flags + "\n")
    os.rename(os.path.join(assets, "case.png"), os.path.join(assets, "case.PNG"))   # a file named in capitals
    with open(os.path.join(assets, "upper.PNG"), "wb") as fh:
        fh.write(_png_bytes(32, 32))
    with open(os.path.join(models, "next.png"), "wb") as fh:          # a PNG beside the .glb
        fh.write(_png_bytes(32, 32))
    for d in ("blender", ""):                                         # one name twice
        with open(os.path.join(assets, d, "twice.png"), "wb") as fh:
            fh.write(_png_bytes(32, 32))
    with open(os.path.join(assets, "blender", "deep.png"), "wb") as fh:
        fh.write(_png_bytes(32, 32))

    def run(label, doc_bin, expect, budget=None, t3dm=None, scale=MODEL_SCALE_DEFAULT):
        path = os.path.join(models, label + ".glb")
        write_glb(path, *doc_bin)
        bpath = None
        if budget is not None:
            bpath = os.path.join(tmp, label + ".budget.json")
            with open(bpath, "w") as fh:
                json.dump(budget, fh)
        rep = check_model(path, assets, scale=scale, budget_path=bpath, t3dm_path=t3dm)
        got = rep.rules()
        if expect is None and got:
            failures.append("%s: expected no error, got %s" % (label, "; ".join(rep.errors)))
        elif expect is not None and got != [expect]:
            failures.append("%s: expected [%s] alone, got %s" % (label, expect, "; ".join(rep.errors) or "no error"))
        elif expect is not None:
            counts["refused"] += 1
            if verbose:
                print("selftest %-22s refused: %s" % (label, rep.errors[0].split(": error ", 1)[1]))
        else:
            counts["accepted"] += 1
        return rep

    def mat(name="stone", **over):
        return {"name": name, "extras": {"f3d_mat": _f3d(**over)}}

    def mat_rdp(name="stone", textured=True, image="stone.png", fmt="CI4", **rdp):
        f = _f3d(textured, image, fmt)
        f["rdp_settings"].update(rdp)
        return {"name": name, "extras": {"f3d_mat": f}}

    def mat_tile(axis_over, slot="tex0", image="stone.png"):
        f = _f3d(image=image)
        for axis, over in axis_over.items():
            f[slot][axis].update(over)
        return {"name": "stone", "extras": {"f3d_mat": f}}

    # The good model, a .t3dm beside it, and the rows
    good = run("good", make_model(), None)
    t3dm = os.path.join(tmp, "good.t3dm")
    _write_t3dm(t3dm)
    good2 = run("good_t3dm", make_model(), None, t3dm=t3dm)
    if not any(r.startswith("MODEL,good_t3dm,tris=2,verts=4,objects=1,parts=1,") for r in good2.rows):
        failures.append("good_t3dm: unexpected row %s" % good2.rows[:1])
    if not any(r.startswith("MODEL_MAT,good,stone,class=opaque,cycle=1,tris=2,tex=stone:CI4:32x32,tmem=2560")
               for r in good.rows):
        failures.append("good: unexpected material row %s" % good.rows[1:2])
    # Blender 5's copy under f3d_mat.001 is read as the importer reads it
    run("f3d_mat_001", make_model([{"name": "stone", "extras": {"f3d_mat": {}, "f3d_mat.001": _f3d()}}]), None)
    # Untextured, vertex-coloured; translucent; cut-out with its threshold; 2-cycle fog shade + opaque
    run("vcol", make_model([mat("vcol", textured=False)]), None)
    tr = run("translucent", make_model([mat_rdp("glass", False, rendermode_preset_cycle_1=5,
                                                rendermode_preset_cycle_2=5)]), None)
    if "translucent_materials" not in tr.stats or tr.stats["translucent_materials"] != 1:
        failures.append("translucent: not counted")
    cut = mat_rdp("leaf", True, "leaf.png", rendermode_preset_cycle_1=4, rendermode_preset_cycle_2=4)
    cut["extras"]["f3d_mat"]["set_blend"] = 1
    cr = run("cutout", make_model([cut]), None)
    if not any("class=cutout" in r and "threshold=127" in r for r in cr.rows):
        failures.append("cutout: no class or threshold in %s" % cr.rows)
    run("two_cycle", make_model([mat_rdp(g_mdsft_cycletype=1, rendermode_preset_cycle_1=8,
                                         rendermode_preset_cycle_2=1)]), None)
    run("clamped_96", make_model([mat_tile({"S": {"clamp": 1, "high": 95.0, "mask": 7}}, image="wide.png")]), None)

    # One file per rule
    with open(os.path.join(models, "not_glb.glb"), "wb") as fh:
        fh.write(b"not a glb")
    if "glb" not in check_model(os.path.join(models, "not_glb.glb"), assets).rules():
        failures.append("not_glb: not refused")
    run("no_material", make_model(mats=[]), "material-missing")
    run("material_name", make_model([{"name": "", "extras": {"f3d_mat": _f3d()}}]), "material-name")
    run("no_fast64", make_model([{"name": "plain"}]), "fast64-missing")
    run("no_f3d_mat", make_model([{"name": "plain", "extras": {"other": 1}}]), "fast64-missing")
    f = _f3d()
    del f["tex0"]["S"]["mask"]
    run("tile_fields", make_model([{"name": "stone", "extras": {"f3d_mat": f}}]), "tile-fields")
    f = _f3d()
    del f["rdp_settings"]["g_mdsft_text_filt"]
    run("rdp_field", make_model([{"name": "stone", "extras": {"f3d_mat": f}}]), "field-missing")
    f = _f3d()
    del f["combiner2"]["D_alpha"]
    run("combiner_field", make_model([{"name": "stone", "extras": {"f3d_mat": f}}]), "field-missing")
    f = _f3d(set_prim=1)
    del f["prim_color"]
    run("colour_field", make_model([{"name": "stone", "extras": {"f3d_mat": f}}]), "field-missing")
    run("cycle_fill", make_model([mat_rdp(g_mdsft_cycletype=3)]), "cycle-type")
    run("rm_add", make_model([mat_rdp(rendermode_preset_cycle_1=11, rendermode_preset_cycle_2=8)]), "render-mode")
    run("rm_cycle2_mismatch", make_model([mat_rdp(rendermode_preset_cycle_2=4)]), "render-mode")
    run("rm_advanced", make_model([mat_rdp(rendermode_advanced_enabled=1)]), "render-mode")
    run("rm_2cycle_first", make_model([mat_rdp(g_mdsft_cycletype=1, rendermode_preset_cycle_1=1)]), "render-mode")
    run("rm_past_table", make_model([mat_rdp(g_mdsft_cycletype=1, rendermode_preset_cycle_1=8,
                                             rendermode_preset_cycle_2=17)]), "render-mode")
    run("wrap_96", make_model([mat_tile({"S": {"high": 95.0, "mask": 7}}, image="wide.png")]), "texture-wrap")
    run("mirror_96", make_model([mat_tile({"S": {"mirror": 1, "high": 95.0, "mask": 7}}, image="wide.png")]),
        "texture-wrap")
    run("format_mismatch", make_model([mat(fmt="RGBA16")]), "texture-format")
    run("format_default", make_model([mat(image="rgba.png")]), "texture-format")
    run("format_auto", make_model([mat(image="auto.png")]), "texture-format")
    run("format_detail", make_model([mat(image="detail.png", fmt="I4")]), "texture-format")
    run("tmem_big", make_model([mat(image="big.png", fmt="RGBA16")]), "tmem")
    f = _f3d()
    f["combiner1"]["B"] = 2                                           # TEXEL1 too, in 2 cycles
    f["rdp_settings"].update(g_mdsft_cycletype=1, rendermode_preset_cycle_1=8, rendermode_preset_cycle_2=1)
    f["tex1"] = {"tex_set": 1, "tex": {"name": "leaf.png"}, "tex_format": 5, "S": f["tex0"]["S"], "T": f["tex0"]["T"]}
    run("two_ci", make_model([{"name": "stone", "extras": {"f3d_mat": f}}]), "texture-pair")
    f = _f3d(image="mip.png")
    f["combiner1"]["B"] = 2                                           # TEXEL1 too, in 2 cycles
    f["rdp_settings"].update(g_mdsft_cycletype=1, rendermode_preset_cycle_1=8, rendermode_preset_cycle_2=1)
    f["tex1"] = {"tex_set": 1, "tex": {"name": "i4.png"}, "tex_format": 0, "S": f["tex0"]["S"], "T": f["tex0"]["T"]}
    run("mip_two", make_model([{"name": "stone", "extras": {"f3d_mat": f}}]), "texture-pair")
    run("mip_2cycle", make_model([mat_rdp(image="mip.png", g_mdsft_cycletype=1, rendermode_preset_cycle_1=8,
                                          rendermode_preset_cycle_2=1)]), "tmem")
    f = _f3d()
    f["tex1"] = {"tex_set": 1, "tex": {"name": "i4.png"}}
    run("texture_unused", make_model([{"name": "stone", "extras": {"f3d_mat": f}}]), "texture-unused")
    run("texture_none", make_model([mat(image="")]), "texture-missing")
    run("texture_absent", make_model([mat(image="nowhere.png")]), "texture-missing")
    run("texture_renamed", make_model([mat(image="Stone Texture")]), "texture-missing")
    run("texture_twice", make_model([mat(image="twice.png")]), "texture-missing")
    run("texture_deep", make_model([mat(image="deep.png")]), "texture-missing")
    run("texture_beside", make_model([mat(image="next.png")]), "texture-missing")
    # The shade alpha where it reaches the picture (blended, alpha-compared, the
    # colour's multiplier): drawn without fog. On an opaque surface whose alpha
    # nobody reads: fogged as any other (Fast64's MODULATERGBA)
    def shade_alpha(label, preset, alpha, rgb_c=None, two=None, textured=False, expect_fogless=True):
        f = _f3d(textured, image="leaf.png") if textured else _f3d(False)
        f["rdp_settings"].update(rendermode_preset_cycle_1=preset, rendermode_preset_cycle_2=preset)
        f["combiner1"].update(zip(("A_alpha", "B_alpha", "C_alpha", "D_alpha"), alpha))
        if rgb_c is not None:
            f["combiner1"]["C"] = rgb_c
        if two:
            f["rdp_settings"].update(g_mdsft_cycletype=1, rendermode_preset_cycle_1=10, rendermode_preset_cycle_2=preset)
            f["combiner2"] = dict(zip(COMBINER_FIELDS, two))
        r = run(label, make_model([{"name": "glass", "extras": {"f3d_mat": f}}]), None)
        said = any("[fog]" in w and "without fog" in w for w in r.warnings)
        row = any(",fogless=1" in x for x in r.rows)
        if said != expect_fogless or row != expect_fogless:
            failures.append("%s: fogless expected %s, warning %s, row %s: %s" % (label, expect_fogless, said, row,
                                                                               r.warnings))
    shade_alpha("fog_shade_alpha", 5, (7, 7, 7, 4))                   # Transparent, the alpha from Shade
    shade_alpha("shade_alpha_cutout", 4, (1, 7, 4, 7), textured=True) # Cutout, TEXEL0 x SHADE
    shade_alpha("shade_alpha_rgb", 1, (7, 7, 7, 6), rgb_c=CC_SHADE_ALPHA)   # opaque, the colour x SHADE_ALPHA
    shade_alpha("shade_alpha_opaque", 1, (1, 7, 4, 7), textured=True, expect_fogless=False)  # MODULATERGBA
    shade_alpha("shade_alpha_vertex_opaque", 1, (7, 7, 7, 4), expect_fogless=False)
    # Two cycles: the first cycle's shade alpha counts where the second reads it
    shade_alpha("shade_alpha_combined_alpha", 1, (7, 7, 7, 4),
                two=(0, 8, CC_COMBINED_ALPHA, 7, 7, 7, 7, 6))          # cycle 2: COMBINED x COMBINED_ALPHA
    shade_alpha("shade_alpha_passed_blended", 5, (7, 7, 7, 4), two=(0, 8, 4, 7, 7, 7, 7, 0))
    shade_alpha("shade_alpha_passed_opaque", 1, (7, 7, 7, 4), two=(0, 8, 4, 7, 7, 7, 7, 0), expect_fogless=False)
    shade_alpha("shade_alpha_ignored", 5, (7, 7, 7, 4), two=(0, 8, 4, 7, 7, 7, 7, 6), expect_fogless=False)
    far = [(600.0, 0.0, 0.0), (601.0, 0.0, 0.0), (601.0, 1.0, 0.0), (600.0, 1.0, 0.0)]
    run("position_range", make_model(positions=far), "position-range")
    run("position_node", make_model(node={"translation": [0.0, 0.0, -520.0]}), "position-range")
    run("position_scaled_ok", make_model(positions=far), None, scale=32)
    run("uv_range", make_model(uvs=[(0.0, 0.0), (40.0, 0.0), (40.0, 1.0), (0.0, 1.0)]), "uv-range")
    run("degenerate", make_model(positions=[(0, 0, 0), (1, 0, 0), (2, 0, 0), (0, 1, 0)]), "degenerate")
    run("degenerate_small", make_model(positions=[(0, 0, 0), (0.004, 0, 0), (0, 0.004, 0), (1, 1, 0)],
                                       triangles=[(0, 1, 2), (0, 1, 3)]), "degenerate")
    run("degenerate_allowed", make_model(positions=[(0, 0, 0), (1, 0, 0), (2, 0, 0), (0, 1, 0)]), None,
        budget={"model": {"degenerate_triangles": 1}})
    f = _f3d()
    f["combiner1"]["A"] = 12
    run("combiner_range", make_model([{"name": "stone", "extras": {"f3d_mat": f}}]), "combiner")
    f = _f3d()
    f["tex0"]["use_tex_reference"] = 1
    run("texture_reference", make_model([{"name": "stone", "extras": {"f3d_mat": f}}]), "texture-missing")
    f = _f3d(set_rendermode=0)
    f["rdp_settings"]["set_rendermode"] = 0
    f["draw_layer"] = {"sm64": 5}
    dl = run("draw_layer", make_model([{"name": "stone", "extras": {"f3d_mat": f}}]), None)
    if not any("[render-mode]" in w for w in dl.warnings) or dl.stats.get("translucent_materials") != 1:
        failures.append("draw_layer: no warning, or not translucent: %s" % dl.warnings)
    doc, b = make_model()
    doc["meshes"][0]["primitives"][0]["mode"] = 1
    run("geometry_lines", (doc, b), "geometry")
    doc, b = make_model()
    del doc["meshes"][0]["primitives"][0]["indices"]
    run("geometry_no_indices", (doc, b), "geometry")
    doc, b = make_model()
    del doc["meshes"][0]["primitives"][0]["attributes"]["NORMAL"]
    run("geometry_no_normals", (doc, b), "geometry")
    doc, b = make_model()
    del doc["meshes"][0]["primitives"][0]["attributes"]["TEXCOORD_0"]
    run("uv_missing", (doc, b), "uv-range")
    doc, b = make_model()
    doc["meshes"][0]["primitives"][0]["targets"] = [{"POSITION": 0}]
    run("shape_keys", (doc, b), "animation")
    doc, b = make_model()
    doc["meshes"][0]["primitives"][0]["attributes"]["JOINTS_0"] = 0
    run("skinned_vertices", (doc, b), "skin")
    run("skin", make_model(extra={"skins": [{"joints": [0]}]}), "skin")
    run("animation", make_model(extra={"animations": [{"channels": [], "samplers": []}]}), "animation")
    run("budget_tris", make_model(), "budget", budget={"model": {"triangles": 1}})
    run("budget_model", make_model(), "budget", budget={"models": {"budget_model": {"materials": 0}}})
    run("budget_ok", make_model(), None, budget={"model": {"triangles": 2}, "models": {"x": {"triangles": 0}}})
    run("budget_bad_key", make_model(), "budget", budget={"model": {"triangle": 2}})
    run("budget_t3dm", make_model(), "budget", budget={"model": {"parts": 0}}, t3dm=t3dm)
    wrong = os.path.join(tmp, "wrong.t3dm")
    _write_t3dm(wrong, tex_path="rom:/models/stone.sprite")
    run("t3dm_path", make_model(), "texture-missing", t3dm=wrong)
    # Two textures (the review of T3): CI with non-CI refused, either way round;
    # two non-CI and one CI file in both slots accepted; RGBA32 counted as libdragon does
    def two_tex(img0, fmt0, img1, fmt1, cycles=2):
        f = _f3d(image=img0, fmt=fmt0)
        f["combiner1"]["B"] = 2                                       # TEXEL0 - TEXEL1: both used
        if cycles == 2:
            f["rdp_settings"].update(g_mdsft_cycletype=1, rendermode_preset_cycle_1=8, rendermode_preset_cycle_2=1)
        f["tex1"] = {"tex_set": 1, "tex": {"name": img1}, "tex_format": FAST64_TEX_FORMATS.index(fmt1),
                     "S": dict(f["tex0"]["S"]), "T": dict(f["tex0"]["T"])}
        return make_model([{"name": "stone", "extras": {"f3d_mat": f}}])
    run("ci4_i4", two_tex("stone.png", "CI4", "i4.png", "I4"), "texture-pair")
    run("i4_ci4", two_tex("i4.png", "I4", "stone.png", "CI4"), "texture-pair")
    run("i4_ia8", two_tex("i4.png", "I4", "ia8.png", "IA8"), None)
    run("ci4_same_file", two_tex("stone.png", "CI4", "stone.png", "CI4"), None)
    run("mip_pair", two_tex("mipi4.png", "I4", "i4.png", "I4"), "texture-pair")
    run("rgba32_alone", make_model([mat(image="rgba32.png", fmt="RGBA32")]), None)
    run("rgba32_pair", two_tex("rgba32s.png", "RGBA32", "rgba16.png", "RGBA16"), "tmem")
    # Texture 1 needs 2 cycles (M1): in 1 cycle the RDP's TEXEL1 is the next pixel's Texture 0
    run("tex1_one_cycle", two_tex("i4.png", "I4", "ia8.png", "IA8", cycles=1), "texture-cycle")
    f = _f3d(textured=False)
    f["combiner1"]["A"] = 2                                           # TEXEL1 only
    f["tex1"] = {"tex_set": 1, "tex": {"name": "i4.png"}, "tex_format": 0,
                 "S": {"low": 0.0, "high": 31.0, "mask": 5, "shift": 0}, "T": {"low": 0.0, "high": 31.0, "mask": 5, "shift": 0}}
    run("tex1_only", make_model([{"name": "stone", "extras": {"f3d_mat": f}}]), "texture-missing")
    run("png_case_file", make_model([mat(image="case.png")]), "texture-missing")
    run("png_case_name", make_model([mat(image="upper.PNG")]), "texture-missing")
    run("node_matrix", make_model(node={"matrix": [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]}), "geometry")
    doc, b = make_model()
    acc = doc["accessors"][doc["meshes"][0]["primitives"][0]["indices"]]
    acc["count"] = 5
    run("indices_not_3", (doc, b), "geometry")
    # A strided (interleaved) position accessor and normalized texture coordinates are read
    def interleaved(positions):
        doc, b = make_model(positions=positions)
        inter = b"".join(struct.pack("<ffffff", *(p + (0.0, 0.0, 1.0))) for p in positions)
        start = len(b) + (-len(b) % 4)
        b = b + b"\0" * (-len(b) % 4) + inter
        doc["bufferViews"].append({"buffer": 0, "byteOffset": start, "byteLength": len(inter), "byteStride": 24})
        doc["accessors"][0] = {"bufferView": len(doc["bufferViews"]) - 1, "componentType": 5126, "type": "VEC3",
                               "count": len(positions)}
        doc["accessors"][1] = {"bufferView": len(doc["bufferViews"]) - 1, "byteOffset": 12, "componentType": 5126,
                               "type": "VEC3", "count": len(positions)}
        uv = struct.pack("<8H", 0, 0, 65535, 0, 65535, 65535, 0, 65535)
        start = len(b)
        b = b + uv
        doc["bufferViews"].append({"buffer": 0, "byteOffset": start, "byteLength": len(uv)})
        doc["accessors"][2] = {"bufferView": len(doc["bufferViews"]) - 1, "componentType": 5123, "normalized": True,
                               "type": "VEC2", "count": 4}
        doc["buffers"][0]["byteLength"] = len(b)
        return doc, b
    st = run("strided_ok", interleaved([(0.0, 0.0, 0.0), (1.0, 0.0, 0.0), (1.0, 1.0, 0.0), (0.0, 1.0, 0.0)]), None)
    if st.stats.get("bounds") != ([0, 0, 0], [64, 64, 0]):
        failures.append("strided_ok: bounds %s" % (st.stats.get("bounds"),))
    run("strided_far", interleaved([(0.0, 0.0, 0.0), (1.0, 0.0, 0.0), (1.0, 600.0, 0.0), (0.0, 1.0, 0.0)]),
        "position-range")
    big = os.path.join(tmp, "big_load.t3dm")
    _write_t3dm(big, parts=((72, 6),))
    run("load_over_70", make_model(), "geometry", t3dm=big)
    # Warnings: a translucent material, a cut-out at threshold 255
    tr2 = run("translucent_warn", make_model([mat_rdp("glass", False, rendermode_preset_cycle_1=5,
                                                     rendermode_preset_cycle_2=5)]), None)
    if not any("[translucent]" in w for w in tr2.warnings):
        failures.append("translucent_warn: no warning")
    cut255 = mat_rdp("leaf", True, "leaf.png", rendermode_preset_cycle_1=4, rendermode_preset_cycle_2=4)
    cut255["extras"]["f3d_mat"]["blend_color"] = [0.0, 0.0, 0.0, 1.0]
    c2 = run("cutout_255", make_model([cut255]), None)
    if not any("[cutout]" in w for w in c2.warnings):
        failures.append("cutout_255: no warning")
    # The material classes (M1, docs/MATERIALS.md): accepted, each with its warning
    def mat2(name, cc1, cc2, **over):
        f = _f3d(image="i4.png", fmt="I4")
        f["rdp_settings"].update(g_mdsft_cycletype=1, rendermode_preset_cycle_1=8, rendermode_preset_cycle_2=1)
        f["combiner1"] = dict(zip(COMBINER_FIELDS, cc1))
        f["combiner2"] = dict(zip(COMBINER_FIELDS, cc2))
        f["tex1"] = {"tex_set": 1, "tex": {"name": "ia8.png"}, "tex_format": FAST64_TEX_FORMATS.index("IA8"),
                     "S": dict(f["tex0"]["S"]), "T": dict(f["tex0"]["T"])}
        f.update(over)
        return make_model([{"name": name, "extras": {"f3d_mat": f}}])
    lit = (0, 8, 4, 7, 7, 7, 7, 0)                                    # (COMBINED - 0) x SHADE, alpha COMBINED
    detail = run("class_detail", mat2("detail", (1, 8, 2, 7, 7, 7, 7, 6), lit), None)
    if not any("[cost]" in w for w in detail.warnings) or detail.stats.get("cycle2_materials") != 1:
        failures.append("class_detail: no cost warning, or not counted 2-cycle: %s" % detail.warnings)
    # ... and none it should not have: no fog note (it reads no shade alpha), no
    # second-cycle TEXEL1 (it samples both textures in cycle 1)
    if any("[fog]" in w or "[texture-cycle]" in w for w in detail.warnings) or \
            any(",fogless=1" in r for r in detail.rows):
        failures.append("class_detail: a fog or texture-cycle warning it should not have: %s" % detail.warnings)
    if any("[fog]" in w for w in good.warnings) or any(",fogless=1" in r for r in good.rows):
        failures.append("good: a fog warning or fogless row: %s %s" % (good.warnings, good.rows))
    by_alpha = run("class_blend_alpha", mat2("ground", (2, 1, 11, 1, 7, 7, 7, 6), lit), None)
    if not any("[fog]" in w for w in by_alpha.warnings):
        failures.append("class_blend_alpha: no warning that it draws without fog")
    if any("[shade-blend]" in w for w in by_alpha.warnings):
        failures.append("class_blend_alpha: a shade-blend warning (it blends by the alpha): %s" % by_alpha.warnings)
    by_colour = run("class_blend_color", mat2("ground", (2, 1, 4, 1, 7, 7, 7, 6), (0, 8, 3, 7, 7, 7, 7, 0),
                                              set_prim=1), None)
    if not any("[shade-blend]" in w for w in by_colour.warnings):
        failures.append("class_blend_color: no warning about the light in the blend")
    bug = run("class_cycle2_texel1", mat2("detail", (1, 8, 2, 7, 7, 7, 7, 6), (0, 8, 2, 7, 7, 7, 7, 0)), None)
    if not any("[texture-cycle]" in w for w in bug.warnings):
        failures.append("class_cycle2_texel1: no warning about the second cycle's TEXEL1")
    env = run("class_tint", make_model([mat("tint", textured=False,
                                            combiner1={"A": 5, "B": 8, "C": 4, "D": 7, "A_alpha": 7, "B_alpha": 7,
                                                       "C_alpha": 7, "D_alpha": 6})]), None)
    if not any("[color]" in w and "Environment" in w for w in env.warnings) or \
            not any(",from_draw=environment" in r for r in env.rows):
        failures.append("class_tint: no warning or row for a colour from the draw: %s %s" % (env.warnings, env.rows))
    env_set = run("env_set", make_model([mat("tint", textured=False, set_env=1,
                                             combiner1={"A": 5, "B": 8, "C": 4, "D": 7, "A_alpha": 7, "B_alpha": 7,
                                                        "C_alpha": 7, "D_alpha": 6})]), None)
    if any("[color]" in w for w in env_set.warnings) or any("from_draw" in r for r in env_set.rows):
        failures.append("env_set: Set Env Color on, still a colour from the draw: %s" % env_set.warnings)
    # The second cycle's TEXEL0 is Texture 1 (the swap): a material that samples
    # Texture 0 in cycle 1 and TEXEL0 in cycle 2 uses both, so Texture 1 needs
    # an image; without the swap the checker would take it for Texture 0 alone
    swap = (0, 8, 1, 7, 7, 7, 7, 0)                                   # cycle 2: COMBINED x TEXEL0 (= Texture 1)
    swapped = mat2("swap", (1, 8, 4, 7, 7, 7, 7, 6), swap)
    swapped[0]["materials"][0]["extras"]["f3d_mat"]["tex1"] = {"tex_set": 1}
    run("cycle2_swap_tex1", swapped, "texture-missing")
    run("cycle2_swap_tex1_ok", mat2("swap", (1, 8, 4, 7, 7, 7, 7, 6), swap), None)
    gen = run("class_texgen", make_model([mat_rdp(g_tex_gen=1)]), None)
    if not any(",uvgen=1" in r for r in gen.rows):
        failures.append("class_texgen: no uvgen in the row: %s" % gen.rows)
    run("texgen_no_texture", make_model([mat_rdp("shiny", False, g_tex_gen=1)]), "texture-missing")
    dec = run("class_decal", make_model([mat_rdp(rendermode_preset_cycle_1=2, rendermode_preset_cycle_2=2)]), None)
    if dec.stats.get("decal_materials") != 1:
        failures.append("class_decal: not counted")
    mip = run("class_mipmap", make_model([mat(image="mip.png")]), None)
    if not any("[cost]" in w and "mip" in w for w in mip.warnings) or not any(":mip" in r for r in mip.rows):
        failures.append("class_mipmap: no cost warning or levels in the row: %s" % mip.warnings)

    # Fog on alone: a warning that the switch is not read (the pass decides), no error
    fogw = _f3d(False)
    fogw["rdp_settings"]["g_fog"] = 1
    fw = run("fog_warn", make_model([{"name": "mist", "extras": {"f3d_mat": fogw}}]), None)
    if not any("[fog]" in w and "does not read it" in w for w in fw.warnings):
        failures.append("fog_warn: no warning, or the old one: %s" % fw.warnings)

    # The total budget over two models
    total = check_total([os.path.join(models, "good.glb"), os.path.join(models, "vcol.glb")], assets, tmp)
    if total.errors or not any(r.startswith("MODELS,total,count=2,tris=4,") for r in total.rows):
        failures.append("total: %s %s" % (total.errors, total.rows))
    bpath = os.path.join(tmp, "total.budget.json")
    with open(bpath, "w") as fh:
        json.dump({"total": {"triangles": 3}}, fh)
    if "budget" not in check_total([os.path.join(models, "good.glb"), os.path.join(models, "vcol.glb")],
                                   assets, tmp, budget_path=bpath).rules():
        failures.append("total: the budget was not enforced")
    # The PNG writer, the sprite TMEM count against mksprite's
    if sprite_tmem("CI4", 32, 32, False) != (2560, 1) or sprite_tmem("RGBA16", 32, 32, True) != (2720, 4):
        failures.append("sprite_tmem: %s %s" % (sprite_tmem("CI4", 32, 32, False), sprite_tmem("RGBA16", 32, 32, True)))

    for f in failures:
        print("selftest FAILED: " + f)
    print("model_check selftest: %s (%d good files accepted, %d bad files refused, each by its rule%s)" % (
        "FAILED" if failures else "OK", counts["accepted"], counts["refused"],
        "" if verbose else "; -v prints each message"))
    return 1 if failures else 0


# ---- command line ---------------------------------------------------------------------------

def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("glb", nargs="*", help="the model(s): <assets>/models/<name>.glb")
    ap.add_argument("--assets", help="the game's assets folder (its PNGs and .mksprite sidecars)")
    ap.add_argument("--scale", type=int, default=MODEL_SCALE_DEFAULT,
                    help="MODEL_SCALE: engine units per Blender unit, the importer's --base-scale (default 64)")
    ap.add_argument("--budget", help="the budget file (default: <assets>/models/budget.json if it exists)")
    ap.add_argument("--sprite-flags", default=MKSPRITE_FLAGS_DEFAULT,
                    help="mksprite's flags for a texture without a sidecar (the Makefile's MKSPRITE_FLAGS)")
    ap.add_argument("--t3dm", help="the importer's output for the model: also check it and print its row")
    ap.add_argument("--total", action="store_true", help="the budget over all models given (with --t3dm-dir)")
    ap.add_argument("--t3dm-dir", help="--total: the folder of the models' .t3dm files")
    ap.add_argument("--selftest", action="store_true")
    ap.add_argument("-q", "--quiet", action="store_true", help="errors and warnings only, no rows")
    ap.add_argument("-v", "--verbose", action="store_true", help="--selftest: print every refusal's message")
    args = ap.parse_args(argv)
    if args.selftest:
        return selftest(args.verbose)
    if not args.glb or not args.assets:
        ap.error("give the model(s) and --assets")
    budget = args.budget
    if budget is None:
        candidate = os.path.join(args.assets, "models", BUDGET_FILE_NAME)
        budget = candidate if os.path.isfile(candidate) else None
    if args.total:
        rep = check_total(args.glb, args.assets, args.t3dm_dir or ".", args.scale, budget, args.sprite_flags)
    else:
        if len(args.glb) != 1:
            ap.error("one model at a time (or --total)")
        rep = check_model(args.glb[0], args.assets, args.scale, budget, args.sprite_flags, args.t3dm)
    for line in rep.lines():
        if line.startswith("model_check:"):
            print(line, file=sys.stderr)
        elif not args.quiet:
            print(line)
    return 1 if rep.errors else 0


if __name__ == "__main__":
    sys.exit(main())

"""The materials example's models (examples/materials, docs/MATERIALS.md): a gallery
with one object per material class that Tiny3D draws, on a floor, and a second
model of flat layers, one per class, which the example's tour stretches over the
whole screen to measure what a screen of each class costs.

    blender --background --factory-startup --python examples/materials/assets/blender/gallery.py \\
        -- --save build/gallery.blend
    blender --background --factory-startup build/gallery.blend --python tools/blender_model_export.py \\
        -- --out examples/materials/assets/models/gallery.glb --collection gallery
    blender --background --factory-startup build/gallery.blend --python tools/blender_model_export.py \\
        -- --out examples/materials/assets/models/layers.glb --collection layers

(Fast64 installed, BLENDER_USER_SCRIPTS and BLENDER_USER_CONFIG for batch runs:
docs/BLENDER_SETUP.md.) The textures are written into the example's assets folder
when they are missing, each with its .mksprite sidecar. Where it builds: as the
template does (a new scene "gallery" in Blender's window; the current scene,
emptied, in a background run).

The classes, by object name (the example finds each one's part by it):
    opaque, vcol, cutout, decal (+ decal_base), translucent (+ translucent_post),
    additive (+ additive_wall), detail, blend_alpha, blend_color, mipmap (+ mipmap_off),
    envmap, cel, outline, scroll, tint
Their materials come from the template (assets/blender/model_template.py: make_material
for the first four classes, make_class_material for the rest). What Fast64 cannot say
the game sets in code: the additive blend, cel shading, the outline, the scroll and the
tints (examples/materials/gallery.c).
"""

import math
import os
import struct
import sys
import zlib

import bpy
import bmesh

HERE = os.path.dirname(os.path.abspath(__file__))
ASSETS = os.path.normpath(os.path.join(HERE, ".."))
sys.path.insert(0, os.path.normpath(os.path.join(HERE, "..", "..", "..", "..", "assets", "blender")))
import model_template as tpl     # noqa: E402 (the template's materials)

# The gallery's grid (Blender units): five classes a row, three rows
SPACING_X = 2.6
SPACING_Y = 3.0
ROWS = (("opaque", "vcol", "cutout", "decal", "translucent"),
        ("additive", "detail", "blend_alpha", "blend_color", "mipmap"),
        ("envmap", "cel", "outline", "scroll", "tint"))
FLOOR = (15.0, 10.0)             # its size; one stone repeat per FLOOR_TILE units
FLOOR_TILE = 0.5
LAYER_HALF = 1.0                 # the layers' quads: 2 x 2 Blender units, centred on the origin


# ---- textures ---------------------------------------------------------------

def _chunk(tag, data):
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)


def png_rgba(w, h, pixels):
    """An 8-bit RGBA PNG (colour type 6) of rows of (r, g, b, a)."""
    rows = b"".join(b"\0" + bytes(c for px in pixels[y * w:(y + 1) * w] for c in px) for y in range(h))
    return (b"\x89PNG\r\n\x1a\n" + _chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)) +
            _chunk(b"IDAT", zlib.compress(rows, 9)) + _chunk(b"IEND", b""))


def png_grey(w, h, values):
    """An 8-bit greyscale PNG (colour type 0): what mksprite makes an I8 sprite of."""
    rows = b"".join(b"\0" + bytes(values[y * w:(y + 1) * w]) for y in range(h))
    return (b"\x89PNG\r\n\x1a\n" + _chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 0, 0, 0, 0)) +
            _chunk(b"IDAT", zlib.compress(rows, 9)) + _chunk(b"IEND", b""))


def _noise(seed):
    state = [seed & 0xFFFFFFFF]

    def nxt():
        state[0] = (state[0] * 1103515245 + 12345) & 0x7FFFFFFF
        return state[0] >> 16
    return nxt


def _clamp(v):
    return max(0, min(255, int(v)))


def texture_data(name):
    """(kind, width, height, data) of the gallery's texture `name`: kind "ci" (palette,
    indices), "rgba" (pixels) or "grey" (values). Deterministic: the same bytes on
    every machine."""
    n = 32
    rnd = _noise(sum(ord(c) * (i + 1) for i, c in enumerate(name)))
    if name == "gal_leaf":
        # Leaves on a transparent ground (entry 0): ellipses along a stem
        palette = [(0, 0, 0, 0)] + [(30 + 8 * i, 70 + 10 * i, 25 + 4 * i, 255) for i in range(15)]
        px = []
        for y in range(n):
            for x in range(n):
                inside = False
                for cx, cy, a, b in ((10, 8, 7, 4), (22, 12, 7, 4), (9, 19, 7, 4), (22, 24, 7, 4), (15, 28, 5, 3)):
                    if ((x - cx) / a) ** 2 + ((y - cy) / b) ** 2 <= 1.0:
                        inside = True
                stem = abs(x - 16) <= 1
                px.append(max(1, min(15, 8 + rnd() % 6 - 2)) if inside else (4 if stem else 0))
        return "ci", n, n, (palette, px)
    if name == "gal_sign":
        # A hazard marking: yellow and black stripes inside a white border
        palette = [(20, 20, 20, 255), (235, 200, 40, 255), (240, 240, 235, 255)] + [(0, 0, 0, 255)] * 13
        px = []
        for y in range(n):
            for x in range(n):
                border = x < 3 or y < 3 or x >= n - 3 or y >= n - 3
                px.append(2 if border else (1 if ((x + y) // 5) % 2 else 0))
        return "ci", n, n, (palette, px)
    if name == "gal_water":
        palette = [(20 + 6 * i, 60 + 9 * i, 110 + 9 * i, 255) for i in range(16)]
        px = []
        for y in range(n):
            for x in range(n):
                a = (x * 2 + y) % n
                b = (x + y * 3) % n
                v = (8 + (7 if a < 3 else 0) + (4 if b < 2 else 0) + ((x * 5 + y * 7) % 3)) // 2
                px.append(max(0, min(15, v)))
        return "ci", n, n, (palette, px)
    if name == "gal_glow":
        # A soft round glow: bright centre, black edge (its intensity is its alpha)
        vals = []
        for y in range(n):
            for x in range(n):
                d = math.hypot(x - 15.5, y - 15.5) / 15.5
                vals.append(_clamp(255 * max(0.0, 1.0 - d) ** 1.6))
        return "grey", n, n, vals
    if name == "gal_grain":
        # A detail texture: fine grain around 85 % brightness (multiplied, it darkens little)
        return "grey", n, n, [_clamp(200 + rnd() % 56) for _ in range(n * n)]
    if name == "gal_brick":
        px = []
        for y in range(n):
            for x in range(n):
                course = y // 8
                bx = (x + (8 if course % 2 else 0)) % n
                mortar = y % 8 == 7 or bx % 16 == 15
                if mortar:
                    px.append((150, 145, 135, 255))
                else:
                    k = 0.85 + (rnd() % 30) / 100.0
                    px.append((_clamp(170 * k), _clamp(80 * k), _clamp(60 * k), 255))
        return "rgba", n, n, px
    if name == "gal_grass":
        return "rgba", n, n, [(_clamp(50 + rnd() % 40), _clamp(120 + rnd() % 60), _clamp(30 + rnd() % 30), 255)
                              for _ in range(n * n)]
    if name == "gal_dirt":
        px = []
        for _ in range(n * n):
            k = rnd() % 50
            px.append((_clamp(120 + k), _clamp(85 + k * 0.8), _clamp(50 + k * 0.5), 255))
        return "rgba", n, n, px
    if name in ("gal_check", "gal_check_flat"):
        # A fine checker: its mip levels average it to grey, a texture without them shimmers
        return "rgba", n, n, [((230, 230, 230, 255) if ((x // 2) + (y // 2)) % 2 else (40, 40, 60, 255))
                              for y in range(n) for x in range(n)]
    if name == "gal_env":
        # A sky over ground with a sun, as a sphere reflects it
        px = []
        for y in range(n):
            for x in range(n):
                t = y / (n - 1.0)
                if t < 0.5:
                    c = (90 + 140 * t, 140 + 180 * t, 230, 255)
                else:
                    c = (200 - 160 * (t - 0.5), 170 - 130 * (t - 0.5), 120 - 90 * (t - 0.5), 255)
                if math.hypot(x - 22, y - 9) < 4:
                    c = (255, 250, 220, 255)
                px.append(tuple(_clamp(v) for v in c))
        return "rgba", n, n, px
    if name == "gal_ramp":
        # Three light bands for cel shading: S is the light, 0..255 over the 8 texels
        bands = [(70, 60, 90, 255)] * 3 + [(170, 150, 200, 255)] * 3 + [(250, 240, 255, 255)] * 2
        return "rgba", 8, 1, bands
    raise ValueError("no texture %s" % name)


# The sidecar of each texture: its sprite's format (and mip levels)
SIDECARS = {
    "gal_leaf": "--format CI4", "gal_sign": "--format CI4", "gal_water": "--format CI4",
    "gal_glow": "--format I8", "gal_grain": "--format I8",
    "gal_brick": "--format RGBA16", "gal_grass": "--format RGBA16", "gal_dirt": "--format RGBA16",
    "gal_check": "--format RGBA16 --mipmap BOX", "gal_check_flat": "--format RGBA16",
    "gal_env": "--format RGBA16", "gal_ramp": "--format RGBA16",
}


def write_texture(assets, name):
    """<assets>/<name>.png and its sidecar, unless they exist. Returns the PNG's path."""
    path = os.path.join(assets, name + ".png")
    if name == "gal_stone":
        return tpl.write_texture(path, "stone")
    if not os.path.exists(path):
        kind, w, h, data = texture_data(name)
        with open(path, "wb") as fh:
            if kind == "ci":
                fh.write(tpl.png_indexed(w, h, data[0], data[1]))
            elif kind == "rgba":
                fh.write(png_rgba(w, h, data))
            else:
                fh.write(png_grey(w, h, data))
    sidecar = os.path.join(assets, name + ".mksprite")
    if not os.path.exists(sidecar):
        with open(sidecar, "w", newline="\n") as fh:
            fh.write(SIDECARS[name] + "\n")
    return path


# ---- geometry ----------------------------------------------------------------

def _box(bm, cx, cy, sx, sy, z0, z1):
    v = [bm.verts.new(p) for p in ((cx - sx, cy - sy, z0), (cx + sx, cy - sy, z0), (cx + sx, cy + sy, z0),
                                   (cx - sx, cy + sy, z0), (cx - sx, cy - sy, z1), (cx + sx, cy - sy, z1),
                                   (cx + sx, cy + sy, z1), (cx - sx, cy + sy, z1))]
    return [bm.faces.new([v[i] for i in q]) for q in ((0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7),
                                                       (4, 5, 6, 7), (3, 2, 1, 0))]


def _front_quad(bm, cx, y, half_w, z0, z1):
    """A quad facing -Y (Blender's front view; the engine's +Z)."""
    return bm.faces.new([bm.verts.new(p) for p in ((cx - half_w, y, z0), (cx + half_w, y, z0),
                                                   (cx + half_w, y, z1), (cx - half_w, y, z1))])


def _uv_box_faces(faces, uv, tile=1.0):
    """One repeat per face (or per `tile` units along each face)."""
    for f in faces:
        n = f.normal
        for loop in f.loops:
            p = loop.vert.co
            if abs(n.z) > 0.5:
                s, t = p.x, p.y
            elif abs(n.x) > 0.5:
                s, t = p.y, p.z
            else:
                s, t = p.x, p.z
            loop[uv].uv = (s / tile, t / tile)


def _uv_planar(faces, uv, origin, size, repeats, axes="xz"):
    """Texture coordinates 0..repeats over a rectangle of `size` from `origin`."""
    a, b = axes
    for f in faces:
        for loop in f.loops:
            p = loop.vert.co
            loop[uv].uv = ((getattr(p, a) - origin[0]) / size[0] * repeats[0],
                           (getattr(p, b) - origin[1]) / size[1] * repeats[1])


def _grid(bm, cx, cy, half, z, cells):
    """A flat square of cells x cells quads facing +Z."""
    step = 2.0 * half / cells
    verts = [[bm.verts.new((cx - half + i * step, cy - half + j * step, z)) for i in range(cells + 1)]
             for j in range(cells + 1)]
    return [bm.faces.new((verts[j][i], verts[j][i + 1], verts[j + 1][i + 1], verts[j + 1][i]))
            for j in range(cells) for i in range(cells)]


def _sphere(bm, cx, cy, cz, r, segments=16, rings=8):
    geom = bmesh.ops.create_uvsphere(bm, u_segments=segments, v_segments=rings, radius=r, calc_uvs=True)
    for v in geom["verts"]:
        v.co.x += cx
        v.co.y += cy
        v.co.z += cz
    # Smooth: the environment map, cel shading and the outline read the normals.
    # The faces in the bmesh's own order (a set's order changes between runs)
    new = set(geom["verts"])
    faces = [f for f in bm.faces if any(v in new for v in f.verts)]
    for f in faces:
        f.smooth = True
    return faces


def _object(scene_coll, name, build):
    """A mesh object built by build(bm, uv)."""
    me = bpy.data.meshes.new(name)
    obj = bpy.data.objects.new(name, me)
    scene_coll.objects.link(obj)
    bm = bmesh.new()
    uv = bm.loops.layers.uv.new("UVMap")
    build(bm, uv)
    bm.normal_update()
    bm.to_mesh(me)
    bm.free()
    return obj


def _linear(c):
    """A colour as it looks (sRGB) to the linear value Blender stores: the export
    writes linear colours and Tiny3D's importer turns them back"""
    return c ** 2.2


def _paint(obj, colour=None):
    """Fast64's vertex colours, after its material made the attributes: "Col" the
    colour, "Alpha" the alpha as grey (Fast64's export writes its brightness into
    Col's alpha; docs/MATERIALS.md). colour(co) gives (r, g, b, a) as they look;
    None: white, opaque."""
    me = obj.data
    col = me.color_attributes.get("Col") or me.color_attributes.new("Col", "FLOAT_COLOR", "CORNER")
    alpha = me.color_attributes.get("Alpha") or me.color_attributes.new("Alpha", "FLOAT_COLOR", "CORNER")
    for li, loop in enumerate(me.loops):
        r, g, b, a = colour(me.vertices[loop.vertex_index].co) if colour else (1.0, 1.0, 1.0, 1.0)
        col.data[li].color = (_linear(r), _linear(g), _linear(b), 1.0)
        alpha.data[li].color = (a, a, a, 1.0)
    me.color_attributes.active_color = col


# ---- materials ---------------------------------------------------------------

class Materials:
    """The gallery's materials, made once (on the first object that uses each) and shared
    by the gallery and the layers: Tiny3D loads a texture once for both models."""

    def __init__(self, assets):
        self.assets = assets
        self.made = {}
        self.images = {}

    def image(self, name):
        if name not in self.images:
            self.images[name] = tpl.load_image(write_texture(self.assets, name))
        return self.images[name]

    def put(self, obj, name):
        if name in self.made:
            obj.data.materials.append(self.made[name])
            return self.made[name]
        im = self.image
        if name == "m_floor" or name == "m_opaque" or name == "m_decal_base":
            mat = tpl.make_material("opaque_textured", name, obj, im("gal_stone"))
        elif name in ("m_vcol", "m_outline", "m_dark"):
            mat = tpl.make_material("opaque_vcol", name, obj)
        elif name == "m_cutout":
            mat = tpl.make_material("cutout", name, obj, im("gal_leaf"))
            mat.f3d_mat.rdp_settings.g_cull_back = False          # leaves: both sides
        elif name == "m_translucent":
            mat = tpl.make_material("translucent", name, obj)
            mat.f3d_mat.rdp_settings.g_cull_back = False
            if "t3d_note" in mat:
                del mat["t3d_note"]
        elif name == "m_decal":
            mat = tpl.make_class_material("decal", name, obj, im("gal_sign"))
        elif name == "m_additive":
            mat = tpl.make_class_material("glow", name, obj, im("gal_glow"), fmt="I8")
            mat.f3d_mat.rdp_settings.g_cull_back = False
        elif name == "m_detail":
            mat = tpl.make_class_material("detail", name, obj, im("gal_brick"), im("gal_grain"), fmt="RGBA16",
                                          fmt2="I8")
        elif name == "m_blend_alpha":
            mat = tpl.make_class_material("blend_alpha", name, obj, im("gal_grass"), im("gal_dirt"),
                                          fmt="RGBA16", fmt2="RGBA16")
        elif name == "m_blend_color":
            mat = tpl.make_class_material("blend_color", name, obj, im("gal_grass"), im("gal_dirt"),
                                          fmt="RGBA16", fmt2="RGBA16")
        elif name == "m_mipmap":
            mat = tpl.make_material("opaque_textured", name, obj, im("gal_check"))
            mat.f3d_mat.tex0.tex_format = "RGBA16"
        elif name == "m_mipmap_off":
            mat = tpl.make_material("opaque_textured", name, obj, im("gal_check_flat"))
            mat.f3d_mat.tex0.tex_format = "RGBA16"
        elif name == "m_envmap":
            mat = tpl.make_class_material("envmap", name, obj, im("gal_env"), fmt="RGBA16")
        elif name == "m_cel":
            mat = tpl.make_class_material("cel", name, obj, im("gal_ramp"), fmt="RGBA16",
                                          color=(1.0, 0.55, 0.35, 1.0))
        elif name == "m_scroll":
            mat = tpl.make_material("opaque_textured", name, obj, im("gal_water"))
        elif name == "m_tint":
            mat = tpl.make_class_material("tint", name, obj)
        elif name == "m_solid2":
            # Two cycles without a texture: the lit vertex colour x the primitive
            # colour, then x the environment colour. The tour's check of adjacent
            # materials draws it right after a mipmapped one (TINY3D_FINDINGS R9)
            mat = tpl.make_class_material("tint", name, obj)
            f3d = mat.f3d_mat
            f3d.rdp_settings.g_mdsft_cycletype = "G_CYC_2CYCLE"
            f3d.rdp_settings.rendermode_preset_cycle_1 = "G_RM_PASS"
            f3d.rdp_settings.rendermode_preset_cycle_2 = "G_RM_AA_ZB_OPA_SURF2"
            tpl._set_combiner(f3d.combiner1, ("SHADE", "0", "PRIMITIVE", "0"), ("0", "0", "0", "1"))
            tpl._set_combiner(f3d.combiner2, ("COMBINED", "0", "ENVIRONMENT", "0"), ("0", "0", "0", "COMBINED"))
            f3d.set_prim, f3d.prim_color = True, (1.0, 0.8, 0.5, 1.0)
            f3d.set_env, f3d.env_color = True, (0.7, 0.85, 1.0, 1.0)
        else:
            raise ValueError("no material %s" % name)
        self.made[name] = mat
        return mat


# ---- the gallery ---------------------------------------------------------------

def stop_position(cls):
    for r, row in enumerate(ROWS):
        if cls in row:
            c = row.index(cls)
            return ((c - (len(row) - 1) / 2.0) * SPACING_X, (1 - r) * SPACING_Y)
    raise ValueError(cls)


def _warm_gradient(co):
    t = max(0.0, min(1.0, co.z / 1.0))
    return (0.9 - 0.5 * t, 0.35 + 0.4 * t, 0.2 + 0.7 * t, 1.0)


def _patch_factor(co, cx, cy):
    """0..1 over a ground patch: a winding band of dirt through the grass."""
    x, y = co.x - cx, co.y - cy
    band = abs(y - 0.45 * math.sin(x * 2.2))
    return max(0.0, min(1.0, 1.0 - (band - 0.15) / 0.35))


def build_gallery(coll, mats):
    def add(name, material, build, colour=None):
        obj = _object(coll, name, build)
        mats.put(obj, material)
        _paint(obj, colour)
        return obj

    # The floor, below everything: tiles of one Blender unit, not one quad, so
    # that the triangles near the camera stay small enough for Tiny3D's
    # clipping (a floor of two triangles lost its near half in ares)
    def floor(bm, uv):
        nx, ny = int(FLOOR[0]), int(FLOOR[1])
        x0, y0 = -FLOOR[0] / 2, -FLOOR[1] / 2
        verts = [[bm.verts.new((x0 + i, y0 + j, 0.0)) for i in range(nx + 1)] for j in range(ny + 1)]
        faces = [bm.faces.new((verts[j][i], verts[j][i + 1], verts[j + 1][i + 1], verts[j + 1][i]))
                 for j in range(ny) for i in range(nx)]
        _uv_planar(faces, uv, (x0, y0), FLOOR, (FLOOR[0] / FLOOR_TILE, FLOOR[1] / FLOOR_TILE), "xy")
    add("floor", "m_floor", floor, lambda co: (0.55, 0.55, 0.6, 1.0))

    def at(cls):
        return stop_position(cls)

    cx, cy = at("opaque")
    add("opaque", "m_opaque", lambda bm, uv: _uv_box_faces(_box(bm, cx, cy, 0.45, 0.45, 0.0, 0.9), uv, 0.9))
    vx, vy = at("vcol")
    add("vcol", "m_vcol", lambda bm, uv: _uv_box_faces(_box(bm, vx, vy, 0.45, 0.45, 0.0, 0.9), uv), _warm_gradient)

    # Two crossed leaf quads, seen from both sides
    lx, ly = at("cutout")

    def leaves(bm, uv):
        a = bm.faces.new([bm.verts.new(p) for p in ((lx - 0.6, ly, 0.0), (lx + 0.6, ly, 0.0), (lx + 0.6, ly, 1.4),
                                                    (lx - 0.6, ly, 1.4))])
        b = bm.faces.new([bm.verts.new(p) for p in ((lx, ly - 0.6, 0.0), (lx, ly + 0.6, 0.0), (lx, ly + 0.6, 1.4),
                                                    (lx, ly - 0.6, 1.4))])
        _uv_planar([a], uv, (lx - 0.6, 0.0), (1.2, 1.4), (1.0, 1.0), "xz")
        _uv_planar([b], uv, (ly - 0.6, 0.0), (1.2, 1.4), (1.0, 1.0), "yz")
    add("cutout", "m_cutout", leaves)

    # A slab and the marking on its front face, in the same plane: the decal's
    # name sorts before its base's, which the module's draw order corrects
    dx, dy = at("decal")
    add("decal_base", "m_decal_base", lambda bm, uv: _uv_box_faces(_box(bm, dx, dy, 0.7, 0.1, 0.0, 1.4), uv, 0.7))

    def mark(bm, uv):
        f = _front_quad(bm, dx, dy - 0.1, 0.45, 0.25, 1.15)
        _uv_planar([f], uv, (dx - 0.45, 0.25), (0.9, 0.9), (1.0, 1.0), "xz")
    add("decal", "m_decal", mark)

    # A pane of glass in front of a post
    tx, ty = at("translucent")
    add("translucent_post", "m_vcol", lambda bm, uv: _uv_box_faces(_box(bm, tx, ty + 0.5, 0.15, 0.15, 0.0, 1.5), uv),
        _warm_gradient)
    add("translucent", "m_translucent", lambda bm, uv: _front_quad(bm, tx, ty - 0.2, 0.6, 0.1, 1.3),
        lambda co: (0.55, 0.8, 1.0, 1.0))

    # A glow in front of a dark wall (additive: set by the game)
    ax, ay = at("additive")
    add("additive_wall", "m_dark", lambda bm, uv: _uv_box_faces(_box(bm, ax, ay + 0.3, 0.7, 0.1, 0.0, 1.4), uv),
        lambda co: (0.08, 0.08, 0.12, 1.0))

    def glow(bm, uv):
        f = _front_quad(bm, ax, ay - 0.2, 0.55, 0.15, 1.25)
        _uv_planar([f], uv, (ax - 0.55, 0.15), (1.1, 1.1), (1.0, 1.0), "xz")
    add("additive", "m_additive", glow)

    # A brick slab with a detail texture four times as fine
    ex, ey = at("detail")
    add("detail", "m_detail", lambda bm, uv: _uv_box_faces(_box(bm, ex, ey, 0.7, 0.1, 0.0, 1.4), uv, 0.7))

    # Ground patches: grass to dirt by vertex alpha, and by vertex colour
    for cls, mat in (("blend_alpha", "m_blend_alpha"), ("blend_color", "m_blend_color")):
        px, py = at(cls)

        def patch(bm, uv, px=px, py=py):
            faces = _grid(bm, px, py, 1.0, 0.01, 8)
            _uv_planar(faces, uv, (px - 1.0, py - 1.0), (2.0, 2.0), (2.0, 2.0), "xy")
        if cls == "blend_alpha":
            colour = (lambda co, px=px, py=py: (1.0, 1.0, 1.0, _patch_factor(co, px, py)))
        else:
            colour = (lambda co, px=px, py=py: (lambda f: (f, f, f, 1.0))(_patch_factor(co, px, py)))
        add(cls, mat, patch, colour)

    # Two strips of a fine checker running away from the camera: mip levels and none
    mx, my = at("mipmap")
    for name, mat, off in (("mipmap", "m_mipmap", 0.45), ("mipmap_off", "m_mipmap_off", -0.45)):
        def strip(bm, uv, x0=mx + off):
            f = bm.faces.new([bm.verts.new(p) for p in ((x0 - 0.4, my - 1.4, 0.01), (x0 + 0.4, my - 1.4, 0.01),
                                                        (x0 + 0.4, my + 1.4, 0.01), (x0 - 0.4, my + 1.4, 0.01))])
            _uv_planar([f], uv, (x0 - 0.4, my - 1.4), (0.8, 2.8), (4.0, 14.0), "xy")
        add(name, mat, strip)

    # Spheres: an environment map, cel shading, an outline
    sx, sy = at("envmap")
    add("envmap", "m_envmap", lambda bm, uv: _sphere(bm, sx, sy, 0.6, 0.55))
    cx2, cy2 = at("cel")
    add("cel", "m_cel", lambda bm, uv: _sphere(bm, cx2, cy2, 0.6, 0.55, 20, 10))
    ox, oy = at("outline")
    add("outline", "m_outline", lambda bm, uv: _sphere(bm, ox, oy, 0.6, 0.55, 20, 10),
        lambda co: (0.35, 0.75, 0.45, 1.0))

    # Water that the game scrolls
    wx, wy = at("scroll")

    def water(bm, uv):
        f = _front_quad(bm, wx, wy, 0.7, 0.0, 1.4)
        _uv_planar([f], uv, (wx - 0.7, 0.0), (1.4, 1.4), (2.0, 2.0), "xz")
    add("scroll", "m_scroll", water)

    # One cube the game draws three times, each in its own tint
    ix, iy = at("tint")
    add("tint", "m_tint", lambda bm, uv: _uv_box_faces(_box(bm, ix, iy, 0.3, 0.3, 0.0, 0.6), uv),
        lambda co: (0.85 + 0.15 * co.z / 0.6,) * 3 + (1.0,))


# ---- the layers ----------------------------------------------------------------
#
# One quad per class, 2 x 2 Blender units facing -Y around the origin (the engine's
# +Z, toward a camera on that side), each with its class's material; the decal's
# base and mark share the plane. The tour draws a class's quad several times over
# the whole screen and measures the frame (examples/materials/tour.c). "solid2" is
# no class: an untextured 2-cycle material for the tour's check of materials that
# follow each other in one draw (a mipmapped one before it).

LAYERS = (("opaque", "m_opaque", 4), ("vcol", "m_vcol", 4), ("cutout", "m_cutout", 4),
          ("decal_base", "m_decal_base", 4), ("decal", "m_decal", 4), ("translucent", "m_translucent", 4),
          ("additive", "m_additive", 2), ("detail", "m_detail", 4), ("blend_alpha", "m_blend_alpha", 4),
          ("blend_color", "m_blend_color", 4), ("mipmap", "m_mipmap", 16), ("mipmap_off", "m_mipmap_off", 16),
          ("envmap", "m_envmap", 4), ("cel", "m_cel", 4), ("scroll", "m_scroll", 4), ("tint", "m_tint", 4),
          ("solid2", "m_solid2", 1))


def build_layers(coll, mats):
    for cls, material, repeats in LAYERS:
        def quad(bm, uv, repeats=repeats):
            f = _front_quad(bm, 0.0, 0.0, LAYER_HALF, -LAYER_HALF, LAYER_HALF)
            _uv_planar([f], uv, (-LAYER_HALF, -LAYER_HALF), (2 * LAYER_HALF, 2 * LAYER_HALF), (repeats, repeats), "xz")
        if cls == "blend_alpha":
            colour = lambda co: (1.0, 1.0, 1.0, (co.x + LAYER_HALF) / (2 * LAYER_HALF))     # noqa: E731
        elif cls == "blend_color":
            colour = lambda co: (lambda f: (f, f, f, 1.0))((co.x + LAYER_HALF) / (2 * LAYER_HALF))   # noqa: E731
        elif cls in ("vcol", "translucent"):
            colour = _warm_gradient
        else:
            colour = None
        obj = _object(coll, "L_" + cls, quad)
        mats.put(obj, material)
        _paint(obj, colour)
    # The outline's measure: a sphere as large as the quads
    obj = _object(coll, "L_outline", lambda bm, uv: _sphere(bm, 0.0, 0.0, 0.0, LAYER_HALF, 20, 10))
    mats.put(obj, "m_outline")
    _paint(obj, lambda co: (0.35, 0.75, 0.45, 1.0))


def build(assets=ASSETS):
    tpl.ensure_fast64()
    scene = tpl.setup_scene(tpl.target_scene("gallery"))
    if bpy.app.background:
        for o in list(scene.objects):
            bpy.data.objects.remove(o, do_unlink=True)
    mats = Materials(assets)
    gallery = bpy.data.collections.new("gallery")
    layers = bpy.data.collections.new("layers")
    scene.collection.children.link(gallery)
    scene.collection.children.link(layers)
    build_gallery(gallery, mats)
    build_layers(layers, mats)
    print("GALLERY,objects=%d,layers=%d,materials=%d,textures=%d" % (
        len(gallery.objects), len(layers.objects), len(mats.made), len(mats.images)))


if __name__ == "__main__":
    import argparse
    ap = argparse.ArgumentParser(prog="gallery.py")
    ap.add_argument("--save", help="save the scene as this .blend")
    args = ap.parse_args(sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else [])
    build()
    if args.save:
        bpy.ops.wm.save_as_mainfile(filepath=os.path.abspath(args.save))
        print("GALLERY,saved,%s" % args.save)

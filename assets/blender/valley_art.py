"""The shrine valley, first art pass, for the Tiny3D path (docs/SHOWCASE2.md).

Shaped and textured models (the blocks they replaced are in the history), with the dusk's
light baked into vertex colours: a cool ambient, a low warm sun, and a pool of
lantern light around each of the sixteen lanterns. Drawn unlit (the colours as
authored), so what Blender shows is what the console shows. Everything is made
by this script, the eight textures included (16-colour PNGs with their
.mksprite sidecars, written to the game's assets folder when they are missing).

    blender --background --factory-startup --python assets/blender/valley_art.py \\
        -- --save build/valley_art.blend
    blender --background --factory-startup build/valley_art.blend --python tools/blender_model_export.py \\
        -- --out assets/models/valley_art.glb --collection valley

(Fast64 installed and enabled, BLENDER_USER_SCRIPTS and BLENDER_USER_CONFIG set
for a batch run: docs/BLENDER_SETUP.md.) Run from Blender's window (Text editor,
Run Script) it builds in a new scene, "valley", and leaves the open file alone.

One Blender unit is 64 engine units (MODEL_SCALE); Z is up; the valley runs up
+Y from its mouth. Faces are wound by hand, counter-clockwise seen from outside.

Since E2 (docs/SHOWCASE2.md, "The last art pass") the shrine's roof is an object
of its own in two levels: "shrine_roof", with the undersides of both tiers, the
eave boards and a collar between the tiers, and "shrine_roof_lod1", the plain
roof of the first art pass; valley_scene.c switches them at 20 units.
"""

import math
import os
import random
import sys

import bpy
import bmesh
from mathutils import Vector

HERE = os.path.dirname(os.path.abspath(__file__))
ASSETS = os.path.normpath(os.path.join(HERE, ".."))
sys.path.insert(0, HERE)
import model_template as tpl     # noqa: E402 (the template's materials and PNG writer)

HALF_W = 24.0
LEVELS = ((-28.0, 33.4, 0.0), (34.0, 59.4, 3.0), (60.0, 100.0, 6.0))   # y from, y to, height
SHRINE_Y = 73.0
LANTERNS = [(x, y, z) for y, z in ((12, 0), (18, 0), (24, 0), (38, 3), (44, 3), (50, 3), (63, 6), (67, 6))
            for x in (-2.9, 2.9)]

# ---------------------------------------------------------------- textures


def _hash(x, y, seed):
    h = (x * 374761393 + y * 668265263 + seed * 1442695041) & 0xFFFFFFFF
    h = ((h ^ (h >> 13)) * 1274126177) & 0xFFFFFFFF
    return ((h ^ (h >> 16)) & 0xFFFF) / 65535.0


def _noise(x, y, cell, size, seed):
    """Value noise that tiles over `size` texels."""
    gx, gy = x / cell, y / cell
    x0, y0 = int(math.floor(gx)), int(math.floor(gy))
    fx, fy = gx - x0, gy - y0
    fx, fy = fx * fx * (3 - 2 * fx), fy * fy * (3 - 2 * fy)
    n = size // cell
    def v(i, j): return _hash(i % n, j % n, seed)
    return (v(x0, y0) * (1 - fx) + v(x0 + 1, y0) * fx) * (1 - fy) + (v(x0, y0 + 1) * (1 - fx) + v(x0 + 1, y0 + 1) * fx) * fy


def _ramp(dark, light, n=16):
    return [tuple(int(round(dark[c] + (light[c] - dark[c]) * i / (n - 1))) for c in range(3)) + (255,) for i in range(n)]


def _texture(name, w, h, palette, shade):
    """Writes assets/<name>.png (16 colours) and its sidecar unless they exist; shade(x, y) is 0..1."""
    path = os.path.join(ASSETS, name + ".png")
    if not os.path.exists(path):
        pixels = [max(0, min(15, int(shade(x, y) * 15.999))) for y in range(h) for x in range(w)]
        with open(path, "wb") as fh:
            fh.write(tpl.png_indexed(w, h, palette, pixels))
    sidecar = os.path.join(ASSETS, name + ".mksprite")
    if not os.path.exists(sidecar):
        with open(sidecar, "w", newline="\n") as fh:
            fh.write("--format CI4\n")
    return tpl.load_image(path)


def make_textures():
    t = {}
    t["grass"] = _texture("valley_grass", 64, 64, _ramp((34, 52, 30), (112, 138, 70)),
        lambda x, y: 0.15 + 0.5 * _noise(x, y, 16, 64, 1) + 0.25 * _noise(x, y, 4, 64, 2) + 0.2 * _hash(x, y, 3) * (_hash(x // 2, y, 4) > 0.6))
    t["dirt"] = _texture("valley_dirt", 32, 32, _ramp((70, 54, 40), (176, 150, 112)),
        lambda x, y: 0.25 + 0.45 * _noise(x, y, 8, 32, 5) + 0.2 * _hash(x, y, 6) + (0.25 if _hash(x // 3, y // 3, 7) > 0.9 else 0.0))

    def stone(x, y):
        course = y // 8
        bx = (x + (course * 11) % 16) % 64
        if y % 8 == 7 or bx % 16 == 15:
            return 0.05
        block = _hash(bx // 16, course, 8)
        return 0.38 + 0.3 * block + 0.2 * _noise(x, y, 4, 64, 9) + 0.08 * _hash(x, y, 10)
    t["stone"] = _texture("valley_stone", 64, 64, _ramp((52, 50, 54), (188, 186, 180)), stone)
    t["wood"] = _texture("valley_wood", 32, 64, _ramp((92, 22, 16), (214, 76, 44)),
        lambda x, y: 0.35 + 0.4 * _noise(x * 4, y, 16, 64, 11) + 0.2 * _hash(x, y // 6, 12) - (0.25 if _hash(x, 0, 13) > 0.85 else 0.0))

    def roof(x, y):
        row = y // 8
        tx = (x + (4 if row % 2 else 0)) % 8
        if y % 8 == 0:
            return 0.08
        return 0.3 + 0.35 * (1.0 - abs(tx - 3.5) / 4.0) + 0.25 * (y % 8) / 8.0 + 0.08 * _hash(x, y, 14)
    t["roof"] = _texture("valley_roof", 32, 32, _ramp((26, 30, 44), (116, 126, 150)), roof)
    t["bark"] = _texture("valley_bark", 16, 32, _ramp((40, 28, 20), (120, 92, 66)),
        lambda x, y: 0.3 + 0.5 * _noise(x * 4, y, 8, 32, 15) + 0.2 * _hash(x, y // 4, 16))
    t["pine"] = _texture("valley_pine", 32, 32, _ramp((14, 40, 26), (96, 142, 78)),
        lambda x, y: 0.2 + 0.4 * _noise(x, y, 8, 32, 17) + 0.4 * (((x + y * 2) % 7) < 2) * _hash(x // 2, y // 2, 18) + 0.15 * (y / 32.0))

    def paper(x, y):
        if x % 16 in (0, 15) or y % 16 in (0, 15) or x % 16 == 8:
            return 0.1
        return 0.75 + 0.25 * (1.0 - abs((y % 16) - 9) / 9.0) - 0.1 * _hash(x, y, 19)
    t["paper"] = _texture("valley_paper", 32, 32, _ramp((70, 34, 14), (255, 226, 150)), paper)
    return t


# ---------------------------------------------------------------- geometry

class Part:
    """One Blender object: corners with texture coordinates, a material and a
    shading flag per face, and per-face light hints."""
    def __init__(self, name):
        self.name = name
        self.verts, self.faces, self.uvs = [], [], []
        self.mats, self.smooth, self.tint, self.glow = [], [], [], []

    def face(self, pts, mat, uv=None, tile=4.0, smooth=False, tint=(1.0, 1.0, 1.0), glow=0.0):
        n = len(self.verts)
        self.verts.extend(pts)
        self.faces.append(tuple(range(n, n + len(pts))))
        self.uvs.append(uv if uv else _planar(pts, tile))
        self.mats.append(mat)
        self.smooth.append(smooth)
        self.tint.append(tint)
        self.glow.append(glow)

    def box(self, lo, hi, mat, tile=4.0, bottom=False, **kw):
        x0, y0, z0 = lo
        x1, y1, z1 = hi
        v = [(x0, y0, z0), (x1, y0, z0), (x1, y1, z0), (x0, y1, z0), (x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1)]
        quads = [(4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)] + ([(0, 3, 2, 1)] if bottom else [])
        for q in quads:
            self.face([v[i] for i in q], mat, tile=tile, **kw)

    def tube(self, base, r0, r1, height, sides, mat, tile=2.0, cap=True, turn=0.0, **kw):
        """A tapered cylinder standing on `base`; the texture wraps once around."""
        bx, by, bz = base
        def ring(r, z): return [(bx + r * math.cos(turn + 2 * math.pi * i / sides), by + r * math.sin(turn + 2 * math.pi * i / sides), z) for i in range(sides)]
        lo, hi = ring(r0, bz), ring(r1, bz + height)
        for i in range(sides):
            j = (i + 1) % sides
            u0, u1 = i / sides, (i + 1) / sides
            self.face([lo[i], lo[j], hi[j], hi[i]], mat, uv=[(u0, 0.0), (u1, 0.0), (u1, height / tile), (u0, height / tile)], smooth=True, **kw)
        if cap:
            for i in range(sides):
                self.face([hi[i], hi[(i + 1) % sides], (bx, by, bz + height)], mat, tile=tile, **kw)


def _planar(pts, tile):
    """Texture coordinates by size: one repeat per `tile` units, from the face's first corner."""
    a, b, c = Vector(pts[0]), Vector(pts[1]), Vector(pts[2])
    n = (b - a).cross(c - a)
    n = n.normalized() if n.length > 1e-9 else Vector((0, 0, 1))
    t = Vector((0, 0, 1)).cross(n)
    t = Vector((1, 0, 0)) if t.length < 1e-6 else t.normalized()
    bt = n.cross(t)
    return [((Vector(p) - a).dot(t) / tile, (Vector(p) - a).dot(bt) / tile) for p in pts]


def ground_z(x, y, side=0.0):
    """The terrain's height: the level of its terrace, the slopes, a little unevenness.
    `side` (-1 or +1) says which side of a terrace's edge the point belongs to when it
    lies on one; the unevenness always goes by the exact point, so two faces that
    share an edge get the same height along it (else hairline gaps show between them)."""
    ly = y + side * 0.01
    level = 0.0 if ly < 33.7 else (3.0 if ly < 59.7 else 6.0)
    ax = abs(x)
    slope = 0.0 if ax <= HALF_W else ((ax - HALF_W) * 4.0 / 6.0 if ax < 30 else 4.0 + (ax - 30.0) * 7.0 / 8.0 if ax < 38 else 11.0 + (ax - 38.0) * 0.4)
    rough = 0.0 if ax < 3.0 else 0.22 * (_noise(x + 64, y + 64, 8, 256, 21) - 0.5) * min(1.0, (ax - 3.0) / 3.0)
    # The valley closes behind the shrine and rises a little in front of the mouth,
    # so that no view ends at an edge with nothing behind it
    rim = (y - 86.0) * 0.9 if y > 86.0 else ((-14.0 - y) * 0.45 if y < -14.0 else 0.0)
    return level + slope + rough + rim


def build_parts():
    # A part per kind and region ("terrain_1l": the middle terrace's left third),
    # so that the game can skip what the camera does not see; pines and lanterns
    # also as a second, plainer level of detail ("pines_1l_lod1") for the distance
    class Parts(dict):
        def __missing__(self, name):
            self[name] = Part(name)
            return self[name]
    p = Parts()

    def band_of(y):
        return 0 if y < 33.7 else (1 if y < 59.7 else 2)

    def region(x, y):
        return "%d%s" % (band_of(y), "l" if x < -8 else ("r" if x > 8 else "c"))

    # --- terrain: a sheet per level, columns 2 units wide near the path, the
    #     path's columns in the dirt material; vertices shared (smooth)
    xs = [-64, -48, -40, -32, -24, -20, -16, -12, -8, -6, -4, -2, 0, 2, 4, 6, 8, 12, 16, 20, 24, 32, 40, 48, 64]
    for y_from, y_to, _ in LEVELS:
        ys = []
        y = y_from
        while y < y_to - 0.01:
            ys.append(y)
            y = min(y + 4.0, y_to) if (y_to - y) > 4.01 else y_to
        ys.append(y_to)
        for j in range(len(ys) - 1):
            for i in range(len(xs) - 1):
                x0, x1, y0, y1 = xs[i], xs[i + 1], ys[j], ys[j + 1]
                pts = [(x0, y0, ground_z(x0, y0, 1)), (x1, y0, ground_z(x1, y0, 1)),
                       (x1, y1, ground_z(x1, y1, -1)), (x0, y1, ground_z(x0, y1, -1))]
                path = -2 <= x0 and x1 <= 2
                p["terrain_" + region((x0 + x1) / 2, (y0 + y1) / 2)].face(pts, "dirt" if path else "grass",
                                  uv=[(q[0] / (4.0 if path else 8.0), (q[1] - 36.0) / (4.0 if path else 8.0)) for q in pts], smooth=True)

    # --- the hillsides' banks: where a terrace ends, the slope beside it steps
    #     up as well, and without a bank one would look through the step
    for n in (1, 2):
        y_lo, y_hi = LEVELS[n - 1][1], LEVELS[n][0]
        for i in range(len(xs) - 1):
            x0, x1 = xs[i], xs[i + 1]
            if -HALF_W <= x0 and x1 <= HALF_W:
                continue                                    # the stone wall's stretch
            pts = [(x0, y_lo, ground_z(x0, y_lo, -1)), (x1, y_lo, ground_z(x1, y_lo, -1)),
                   (x1, y_hi, ground_z(x1, y_hi, 1)), (x0, y_hi, ground_z(x0, y_hi, 1))]
            p["terrain_" + region((x0 + x1) / 2, y_hi + 1.0)].face(
                pts, "grass", uv=[(q[0] / 8.0, q[2] / 8.0) for q in pts], tint=(0.78, 0.78, 0.76))

    # --- walls with cap stones, left and right of each flight
    for n in (1, 2):
        y0, z, zb = LEVELS[n][0], LEVELS[n][2], LEVELS[n - 1][2]
        for x0, x1 in ((-HALF_W, -2.6), (2.6, HALF_W)):
            p["walls_%d" % n].box((x0, y0 - 0.6, zb - 0.3), (x1, y0, z), "stone")
            p["walls_%d" % n].box((x0, y0 - 0.75, z), (x1, y0 + 0.1, z + 0.22), "stone", tile=2.0, bottom=True, tint=(1.08, 1.08, 1.08))

    # --- stairs: twelve steps a flight, cheeks with caps
    for n in (1, 2):
        y_bot, y_top = LEVELS[n - 1][1] - 5.4, LEVELS[n][0]
        z_bot, z_top = LEVELS[n - 1][2], LEVELS[n][2]
        run, rise = (y_top - y_bot) / 12, (z_top - z_bot) / 12
        for s in range(12):
            ya, za = y_bot + s * run, z_bot + s * rise
            p["stairs_%d" % n].face([(-2, ya, za), (2, ya, za), (2, ya, za + rise), (-2, ya, za + rise)], "stone", tile=2.0, tint=(0.82, 0.82, 0.84))
            p["stairs_%d" % n].face([(-2, ya, za + rise), (2, ya, za + rise), (2, ya + run, za + rise), (-2, ya + run, za + rise)], "stone", tile=2.0)
        for x0, x1 in ((-2.6, -2.0), (2.0, 2.6)):
            p["stairs_%d" % n].box((x0, y_bot, z_bot - 0.3), (x1, y_top, z_top + 0.45), "stone")

    # --- the gate: tapered posts on stone feet, a tie beam, a lintel with upturned ends
    gy = 8.0
    for x in (-2.6, 2.6):
        p["gate"].tube((x, gy, 0.0), 0.50, 0.46, 0.35, 8, "stone", tile=1.0)
        p["gate"].tube((x, gy, 0.35), 0.34, 0.28, 5.0, 8, "wood", tile=2.5, cap=False)
    p["gate"].box((-3.5, gy - 0.16, 4.0), (3.5, gy + 0.16, 4.42), "wood", tile=2.0, bottom=True)
    p["gate"].box((-0.22, gy - 0.12, 4.42), (0.22, gy + 0.12, 5.2), "wood", tile=2.0)
    p["gate"].box((-3.3, gy - 0.26, 5.2), (3.3, gy + 0.26, 5.55), "wood", tile=2.0, bottom=True)
    segs = 8                                   # the top beam, curving up to its ends
    def beam_z(x): return 5.55 + 0.55 * (abs(x) / 4.4) ** 2.2
    for s in range(segs):
        xa, xb = -4.4 + s * 8.8 / segs, -4.4 + (s + 1) * 8.8 / segs
        za, zb = beam_z(xa), beam_z(xb)
        y0, y1, th = gy - 0.38, gy + 0.38, 0.42
        a = [(xa, y0, za), (xb, y0, zb), (xb, y1, zb), (xa, y1, za)]                # bottom corners
        b = [(q[0], q[1], q[2] + th) for q in a]                                    # top corners
        dark = (0.5, 0.5, 0.55)
        p["gate"].face([b[0], b[1], b[2], b[3]], "roof", tile=2.0)                  # top, tiled dark
        p["gate"].face([a[0], a[1], b[1], b[0]], "wood", tile=2.0)                  # front
        p["gate"].face([a[2], a[3], b[3], b[2]], "wood", tile=2.0)                  # back
        p["gate"].face([a[3], a[2], a[1], a[0]], "wood", tile=2.0, tint=dark)       # underside
        if s == 0:
            p["gate"].face([a[3], a[0], b[0], b[3]], "wood", tile=2.0)
        if s == segs - 1:
            p["gate"].face([a[1], a[2], b[2], b[1]], "wood", tile=2.0)

    # --- sixteen stone lanterns: foot, shaft, table, a lit box, a roof, a finial
    for x, y, z in LANTERNS:
        L = p["lanterns_%d" % band_of(y)]
        L1 = p["lanterns_%d_lod1" % band_of(y)]
        L1.tube((x, y, z), 0.30, 0.14, 1.1, 4, "stone", tile=1.0, cap=False, turn=math.pi / 4)
        box1 = [(x - 0.23, y - 0.23), (x + 0.23, y - 0.23), (x + 0.23, y + 0.23), (x - 0.23, y + 0.23)]
        eave1 = [(x - 0.52, y - 0.52), (x + 0.52, y - 0.52), (x + 0.52, y + 0.52), (x - 0.52, y + 0.52)]
        for i in range(4):
            j = (i + 1) % 4
            L1.face([(box1[i][0], box1[i][1], z + 1.1), (box1[j][0], box1[j][1], z + 1.1),
                     (box1[j][0], box1[j][1], z + 1.5), (box1[i][0], box1[i][1], z + 1.5)], "paper",
                    uv=[(0.0, 0.0), (0.5, 0.0), (0.5, 0.5), (0.0, 0.5)], glow=1.0)
            L1.face([(eave1[i][0], eave1[i][1], z + 1.5), (eave1[j][0], eave1[j][1], z + 1.5), (x, y, z + 1.9)], "stone", tile=1.0)
        L.box((x - 0.36, y - 0.36, z), (x + 0.36, y + 0.36, z + 0.16), "stone", tile=1.0)
        L.tube((x, y, z + 0.16), 0.17, 0.13, 0.84, 6, "stone", tile=1.0, cap=False)
        L.box((x - 0.32, y - 0.32, z + 1.0), (x + 0.32, y + 0.32, z + 1.1), "stone", tile=1.0, bottom=True)
        fb = [(x - 0.23, y - 0.23), (x + 0.23, y - 0.23), (x + 0.23, y + 0.23), (x - 0.23, y + 0.23)]
        for i in range(4):
            (ax, ay), (bx, by) = fb[i], fb[(i + 1) % 4]
            L.face([(ax, ay, z + 1.1), (bx, by, z + 1.1), (bx, by, z + 1.5), (ax, ay, z + 1.5)], "paper",
                   uv=[(0.0, 0.0), (0.5, 0.0), (0.5, 0.5), (0.0, 0.5)], glow=1.0)
        r = 0.52
        eave = [(x - r, y - r, z + 1.5), (x + r, y - r, z + 1.5), (x + r, y + r, z + 1.5), (x - r, y + r, z + 1.5)]
        for i in range(4):
            L.face([eave[i], eave[(i + 1) % 4], (x, y, z + 1.86)], "stone", tile=1.0)
        L.face(list(reversed(eave)), "stone", tile=1.0, tint=(0.6, 0.6, 0.62))
        L.tube((x, y, z + 1.84), 0.07, 0.03, 0.16, 4, "stone", tile=1.0)

    # --- the shrine: a stepped plinth, four posts, beams, a roof in two curved tiers
    sy = SHRINE_Y
    S = p["shrine"]
    S.box((-5.4, sy - 5.4, 6.0), (5.4, sy + 5.4, 6.25), "stone")
    S.box((-4.8, sy - 4.8, 6.25), (4.8, sy + 4.8, 6.5), "stone")
    for x in (-3.6, 3.6):
        for y in (sy - 3.6, sy + 3.6):
            S.tube((x, y, 6.5), 0.45, 0.42, 0.25, 8, "stone", tile=1.0)
            S.tube((x, y, 6.75), 0.30, 0.26, 3.1, 8, "wood", tile=2.5, cap=False)
    for (xa, ya), (xb, yb) in (((-3.9, sy - 3.6), (3.9, sy - 3.6)), ((-3.9, sy + 3.6), (3.9, sy + 3.6))):
        S.box((xa, ya - 0.18, 9.6), (xb, yb + 0.18, 10.0), "wood", tile=2.0, bottom=True)
    for xc in (-3.6, 3.6):
        S.box((xc - 0.18, sy - 3.9, 9.6), (xc + 0.18, sy + 3.9, 10.0), "wood", tile=2.0, bottom=True)

    def roof_tier(R, r_in, r_out, z_in, z_out, lift, cols, vs, under=0.0):
        """A hipped roof tier around the shrine's axis: four curved sides whose corners
        turn up, in rows at the slope positions `vs` (0 the inner edge, 1 the eave).
        under > 0: the tier is that thick, with its underside (dark wood, the top's
        grid lowered and turned down) and a board closing the eave. Returns the tier's
        point(side, u, v, drop) for the pieces built against it."""
        def point(side, u, v, drop=0.0):               # u -1..1 along the side, v 0 (inner) .. 1 (eave)
            r = r_in + (r_out - r_in) * v
            sag = (z_in - z_out) * (v ** 0.65)
            z = z_in - sag + lift * (abs(u) ** 3) * v - drop
            x, y = u * r, -r                           # the side that faces -y, then turned
            for _ in range(side):
                x, y = -y, x
            return (x, sy + y, z)
        for side in range(4):
            for c in range(cols):
                u0, u1 = -1 + 2 * c / cols, -1 + 2 * (c + 1) / cols
                for v0, v1 in zip(vs, vs[1:]):
                    quad = [point(side, u0, v1), point(side, u1, v1), point(side, u1, v0), point(side, u0, v0)]
                    R.face(quad, "roof", uv=[(u0 * 3, v1 * 2), (u1 * 3, v1 * 2), (u1 * 3, v0 * 2), (u0 * 3, v0 * 2)], smooth=True)
                    if under:
                        corners = ((u0, v0), (u1, v0), (u1, v1), (u0, v1))
                        R.face([point(side, u, v, under) for u, v in corners], "wood",
                               uv=[(u * 3, v * 2) for u, v in corners], smooth=True, tint=SOFFIT)
                if under:                              # the eave's board, from the top's edge to the underside's
                    a, b = point(side, u0, 1.0), point(side, u1, 1.0)
                    a2, b2 = point(side, u0, 1.0, under), point(side, u1, 1.0, under)
                    R.face([a2, b2, b, a], "wood", uv=[(u0 * 3, 0.0), (u1 * 3, 0.0), (u1 * 3, 0.1), (u0 * 3, 0.1)],
                           tint=EAVE_BOARD)
        return point

    # The roof has two forms (an object with a level of detail, switched by the
    # game: valley_scene.c's rule for "shrine_roof"). Far, the roof as the first
    # art pass made it: two tiers seen from above, a flat ring under the eaves.
    # Near, the same tops with an underside: seen from below or from the side,
    # the far form shows the sky between the tiers and under the lifted corners
    SOFFIT, EAVE_BOARD, CEILING = (0.42, 0.42, 0.48), (0.6, 0.6, 0.62), (0.42, 0.42, 0.48)
    THICK = 0.12
    near, far = p["shrine_roof"], p["shrine_roof_lod1"]
    roof_tier(far, 2.6, 7.4, 11.3, 9.9, 0.9, 4, (0.0, 1 / 3, 2 / 3, 1.0))
    roof_tier(far, 0.25, 3.4, 13.4, 11.4, 0.6, 4, (0.0, 0.5, 1.0))
    c, e = 3.9, 7.3
    ring_in = [(-c, sy - c, 10.0), (c, sy - c, 10.0), (c, sy + c, 10.0), (-c, sy + c, 10.0)]
    ring_out = [(-e, sy - e, 9.95), (e, sy - e, 9.95), (e, sy + e, 9.95), (-e, sy + e, 9.95)]
    for i in range(4):
        j = (i + 1) % 4
        far.face([ring_out[j], ring_out[i], ring_in[i], ring_in[j]], "wood", tile=2.0, tint=CEILING)
    lower = roof_tier(near, 2.6, 7.4, 11.3, 9.9, 0.9, 4, (0.0, 1 / 3, 2 / 3, 1.0), under=THICK)
    # The upper tier's rows: the far form's, and one where its underside passes
    # over the lower tier's inner edge (radius 2.6), for the collar below
    v_collar = (2.6 - 0.25) / (3.4 - 0.25)
    upper = roof_tier(near, 0.25, 3.4, 13.4, 11.4, 0.6, 4, (0.0, 0.5, v_collar, 1.0), under=THICK)
    # The collar: a band from the lower tier's inner edge (its underside) up to
    # the upper tier's underside, all round, so that nothing shows between them
    for side in range(4):
        for k in range(4):
            u0, u1 = -1 + 2 * k / 4, -1 + 2 * (k + 1) / 4
            near.face([lower(side, u0, 0.0, THICK), lower(side, u1, 0.0, THICK),
                       upper(side, u1, v_collar, THICK), upper(side, u0, v_collar, THICK)], "wood", tile=1.0, tint=CEILING)
    # The ceiling, seen from below: a panel between the beams (the far form's ring
    # out to the eaves above)
    S.face([(-c, sy + c, 10.0), (c, sy + c, 10.0), (c, sy - c, 10.0), (-c, sy - c, 10.0)], "wood", tile=2.0, tint=CEILING)
    S.tube((0.0, sy, 13.3), 0.22, 0.05, 0.9, 6, "wood", tile=1.0)
    S.box((-0.7, sy - 0.7, 6.5), (0.7, sy + 0.7, 7.4), "stone", tile=1.0)

    # --- 36 pines: a trunk and three drooping tiers, each a little different
    random.seed(7)
    pines = []
    for side in (-1, 1):
        for i in range(18):
            y = 4.0 + i * 4.6 + random.uniform(-1.2, 1.2)
            x = side * random.uniform(10.0, 34.0)
            h = random.uniform(5.0, 8.5)
            turn = random.uniform(0, 6.28)
            z = ground_z(x, y) - 0.1
            pines.append((x, y, z, h))
            P = p["pines_" + region(x, y)]
            P1 = p["pines_" + region(x, y) + "_lod1"]
            P1.tube((x, y, z), 0.24, 0.16, h * 0.3, 3, "bark", tile=1.5, cap=False)
            for k in range(2):
                zb1 = z + h * (0.22 + 0.30 * k)
                rad1 = h * (0.34 - 0.12 * k)
                top1 = z + h * (0.72 + 0.28 * k)
                ring1 = [(x + rad1 * math.cos(turn + 2 * math.pi * s / 5), y + rad1 * math.sin(turn + 2 * math.pi * s / 5), zb1) for s in range(5)]
                for s in range(5):
                    P1.face([ring1[s], ring1[(s + 1) % 5], (x, y, top1)], "pine",
                            uv=[(s / 2.5, 0.0), ((s + 1) / 2.5, 0.0), ((s + 0.5) / 2.5, 2.0)], smooth=True, tint=(0.8, 0.85, 0.78))
            P.tube((x, y, z), 0.26, 0.16, h * 0.34, 5, "bark", tile=1.5, cap=False)
            for k in range(3):
                zb = z + h * (0.22 + 0.24 * k)
                rad = h * (0.36 - 0.085 * k)
                top = z + h * (0.62 + 0.19 * k)
                mid_z, mid_r = zb + (top - zb) * 0.42, rad * 0.5
                def ring(r, zz, droop=0.0): return [(x + r * math.cos(turn + 2 * math.pi * s / 6), y + r * math.sin(turn + 2 * math.pi * s / 6), zz - droop * (s % 2)) for s in range(6)]
                low, mid = ring(rad, zb, droop=0.18 * rad), ring(mid_r, mid_z)
                shade_low, shade_top = (0.62, 0.66, 0.62), (1.0 + 0.05 * k, 1.05 + 0.05 * k, 0.95)
                for s in range(6):
                    t = (s + 1) % 6
                    P.face([low[s], low[t], mid[t], mid[s]], "pine", uv=[(s / 3, 0.0), ((s + 1) / 3, 0.0), ((s + 1) / 3, 1.0), (s / 3, 1.0)], smooth=True, tint=shade_low)
                    P.face([mid[s], mid[t], (x, y, top)], "pine", uv=[(s / 3, 1.0), ((s + 1) / 3, 1.0), ((s + 0.5) / 3, 2.0)], smooth=True, tint=shade_top)

    # --- rocks along the slopes' feet and beside the path
    random.seed(23)
    rocks = []
    for i in range(22):
        if i < 14:
            x = random.choice((-1, 1)) * random.uniform(22.0, 27.0)
            y = random.uniform(-10.0, 84.0)
        else:
            x = random.choice((-1, 1)) * random.uniform(3.4, 7.0)
            y = random.uniform(-6.0, 84.0)
        z = ground_z(x, y) - 0.08
        r, hh = random.uniform(0.35, 0.95), random.uniform(0.35, 0.8)
        turn = random.uniform(0, 6.28)
        rocks.append((x, y, r, z, hh))
        ring = [(x + r * (0.8 + 0.4 * random.random()) * math.cos(turn + 2 * math.pi * s / 5),
                 y + r * (0.8 + 0.4 * random.random()) * math.sin(turn + 2 * math.pi * s / 5), z + hh * 0.25 * random.random()) for s in range(5)]
        for s in range(5):
            p["rocks_" + region(x, y)].face([ring[s], ring[(s + 1) % 5], (x + 0.1 * r, y, z + hh)], "stone", tile=1.5, smooth=True, tint=(0.9, 0.9, 0.95))

    # --- two ridges, in vertex colours alone: haze at the foot, dusk blue above
    for n, (y, zmax, w, col) in enumerate(((104.0, 26.0, 78.0, (0.30, 0.30, 0.44)), (124.0, 38.0, 100.0, (0.38, 0.34, 0.50)))):
        random.seed(11 + n)
        count = 16
        xs2 = [-w + i * (2 * w / count) for i in range(count + 1)]
        tops = [zmax * (0.5 + 0.5 * random.random()) for _ in xs2]
        haze = (0.52, 0.42, 0.56)
        for i in range(count):
            mid0, mid1 = tops[i] * 0.45, tops[i + 1] * 0.45
            p["ridges"].face([(xs2[i], y, -2.0), (xs2[i + 1], y, -2.0), (xs2[i + 1], y, mid1), (xs2[i], y, mid0)], "ridge", tint=haze, glow=-1.0)
            p["ridges"].face([(xs2[i], y, mid0), (xs2[i + 1], y, mid1), (xs2[i + 1], y, tops[i + 1]), (xs2[i], y, tops[i])], "ridge", tint=col, glow=-1.0)
    return p, pines, rocks


# ---------------------------------------------------------------- the ground, for walking

GROUND_X0, GROUND_X1, GROUND_Y0, GROUND_Y1 = -48, 48, -16, 88      # the table's extent, one sample a unit


def walk_z(x, y):
    """The height a walker stands at: the terrain, the stairs as ramps, their
    cheeks as walls, the shrine's plinth."""
    z = ground_z(x, y)
    for n in (1, 2):
        y_bot, y_top = LEVELS[n - 1][1] - 5.4, LEVELS[n][0]
        z_bot, z_top = LEVELS[n - 1][2], LEVELS[n][2]
        if y_bot <= y <= y_top:
            if abs(x) <= 2.6:                               # the flight, cheeks included: they are boxes below
                z = z_bot + (y - y_bot) / (y_top - y_bot) * (z_top - z_bot)
    if abs(x) <= 5.4 and abs(y - SHRINE_Y) <= 5.4:
        z = 6.5 if (abs(x) <= 4.8 and abs(y - SHRINE_Y) <= 4.8) else 6.25
    return z


def _q(v):
    """A length on the grid of one engine unit (1/64 of a Blender unit): what the
    walk was measured on, and exact in the JSON (a multiple of 1/64 prints whole)."""
    return round(v * 64) / 64


def write_ground(pines, rocks):
    """assets/terrain/valley.json, the valley's height field for walking
    (docs/TERRAIN.md): the heights on a one-unit grid, and what stands on the
    ground as the field's solids: the round things as posts (trunks, lanterns,
    the gate's and the shrine's posts, the pedestal, rocks), each from just below
    its foot to its top, and the walls too thin for the grid (the stairs'
    cheeks) as boxes. Blender units; the build multiplies by MODEL_SCALE.
    valley_scene.c registers it with the scene's collision world and walks on it
    with the engine's walker."""
    w, h = GROUND_X1 - GROUND_X0 + 1, GROUND_Y1 - GROUND_Y0 + 1
    heights = [[_q(walk_z(GROUND_X0 + i, GROUND_Y0 + j)) for i in range(w)] for j in range(h)]
    # [x, y, radius, bottom, top]: radii as the first walk's circles, heights the objects'
    posts = [(x, y, 0.5, z, z + ph) for x, y, z, ph in pines]
    posts += [(x, y, 0.55, z - 0.1, z + 2.0) for x, y, z in LANTERNS]
    posts += [(x, 8.0, 0.6, -0.1, 5.35) for x in (-2.6, 2.6)]
    posts += [(x, y, 0.55, 6.4, 9.85) for x in (-3.6, 3.6) for y in (SHRINE_Y - 3.6, SHRINE_Y + 3.6)]
    posts += [(0.0, SHRINE_Y, 1.1, 6.4, 7.4)] + [(x, y, r * 0.8, z - 0.1, z + rh) for x, y, r, z, rh in rocks]
    boxes = []
    for n in (1, 2):
        y_bot, y_top = LEVELS[n - 1][1] - 5.4, LEVELS[n][0]
        z_bot, z_top = LEVELS[n - 1][2], LEVELS[n][2]
        for x0, x1 in ((-2.6, -2.0), (2.0, 2.6)):
            boxes.append((x0, y_bot, z_bot - 0.3, x1, y_top, z_top + 0.45))
    rows = ["    [" + ", ".join(repr(v) for v in row) + "]" for row in heights]
    def nums(item):
        return "[" + ", ".join(repr(_q(v)) for v in item) + "]"
    out = ['{', '  "format": "n64heightfield", "version": 1, "name": "valley",',
           '  "source": {"script": "assets/blender/valley_art.py", "function": "walk_z",',
           '             "note": "generated with the model: do not edit; regenerate both and commit both"},',
           '  "units": "blender", "origin": [%d, %d], "spacing": 1, "cols": %d, "rows": %d,' % (GROUND_X0, GROUND_Y0, w, h),
           '  "posts": [' + ", ".join(nums(p) for p in posts) + '],',
           '  "boxes": [' + ", ".join(nums(b) for b in boxes) + '],',
           '  "heights": [', ",\n".join(rows), '  ]', '}']
    path = os.path.normpath(os.path.join(ASSETS, "terrain", "valley.json"))
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", newline="\n") as fh:
        fh.write("\n".join(out) + "\n")
    print("VALLEY_ART,ground,%dx%d,posts=%d,boxes=%d,%s" % (w, h, len(posts), len(boxes), path))


# ---------------------------------------------------------------- baked light

AMBIENT = Vector((0.36, 0.35, 0.52))
SUN_DIR = Vector((-0.70, -0.32, 0.50)).normalized()         # low, from the front left of the mouth's view
SUN = Vector((1.00, 0.62, 0.40)) * 0.72
SKY = Vector((0.06, 0.07, 0.12))
LAMP = Vector((1.00, 0.56, 0.20))


def baked_colour(pos, normal, tint, glow, part_name, pines):
    """The colour a corner shows on screen (0..1 per channel), before the texture."""
    if glow < 0.0:                                          # authored as it is (the ridges)
        return tint
    if glow > 0.0:                                          # a lit lantern pane
        return (1.0, 0.93, 0.74)
    light = AMBIENT + SKY * max(0.0, normal.z) + SUN * max(0.0, normal.dot(SUN_DIR))
    for lx, ly, lz in LANTERNS:
        d = Vector((lx, ly, lz + 1.3)) - pos
        dist = d.length
        if dist < 9.0:
            facing = max(0.25, normal.dot(d / max(dist, 1e-6)))
            light += LAMP * (1.35 * facing / (1.0 + (dist / 1.6) ** 2))
    shade = 1.0
    kind = part_name.split("_")[0]
    if kind == "terrain":
        for px, py, _, h in pines:                          # a soft shadow under each pine
            d2 = (pos.x - px) ** 2 + (pos.y - py) ** 2
            if d2 < (h * 0.45) ** 2:
                shade = min(shade, 0.62 + 0.38 * math.sqrt(d2) / (h * 0.45))
        for wall_y in (LEVELS[1][0], LEVELS[2][0]):         # ... and at the foot of each wall
            gap = wall_y - 0.6 - pos.y
            if 0.0 <= gap < 2.5 and abs(pos.x) > 2.6:
                shade = min(shade, 0.66 + 0.34 * gap / 2.5)
        if abs(pos.x) < 7.6 and abs(pos.y - SHRINE_Y) < 7.6 and pos.z > 5.0:
            shade = min(shade, 0.7)                         # under the shrine's roof
    elif kind in ("lanterns", "gate", "shrine", "walls", "stairs", "rocks"):
        height = pos.z - ground_z(pos.x, pos.y)
        shade = 0.74 + 0.26 * min(1.0, max(0.0, height) / 1.2)       # darker where it meets the ground
        if kind == "shrine" and pos.z < 10.2 and abs(pos.x) < 5.0:
            shade *= 0.8                                    # in the roof's shade
    c = [min(1.0, max(0.0, tint[i] * light[i] * shade)) for i in range(3)]
    return c


def srgb_to_linear(c):
    return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4


# ---------------------------------------------------------------- the scene

# Parts whose flat faces (the roof's eave boards and collar) are welded to
# smooth ones (the tiers and their undersides): their shared edges are marked
# sharp, so that a smooth surface's normals, which the light is baked by, stay
# its own at the seam and the near roof's tops are lit as the far roof's are
SHARP_AT_SHADING_CHANGE = ("shrine_roof",)


def sharp_where_shading_changes(me):
    shading = {}
    for poly in me.polygons:
        for key in poly.edge_keys:
            shading.setdefault(key, []).append(poly.use_smooth)
    for e in me.edges:
        s = shading.get(e.key, [])
        if len(s) == 2 and s[0] != s[1]:
            e.use_edge_sharp = True


def build_valley():
    tpl.ensure_fast64()
    scene = tpl.setup_scene(tpl.target_scene("valley"))
    if bpy.app.background:
        for o in list(scene.objects):
            bpy.data.objects.remove(o, do_unlink=True)
    coll = bpy.data.collections.get("valley") or bpy.data.collections.new("valley")
    if coll.name not in scene.collection.children:
        scene.collection.children.link(coll)
    images = make_textures()
    materials = {}
    parts, pines, rocks = build_parts()
    write_ground(pines, rocks)
    total_tris = total_verts = 0

    for part in parts.values():
        me = bpy.data.meshes.new(part.name)
        me.from_pydata(part.verts, [], part.faces)
        me.update()
        obj = bpy.data.objects.new(part.name, me)
        coll.objects.link(obj)

        # Per-corner data before welding (welding keeps corners, merges positions)
        uv = me.uv_layers.new(name="UVMap")
        names = []
        for poly in me.polygons:
            poly.use_smooth = part.smooth[poly.index]
            for k, li in enumerate(poly.loop_indices):
                uv.data[li].uv = part.uvs[poly.index][k]
            name = part.mats[poly.index]
            if name not in names:
                names.append(name)
        bm = bmesh.new()
        bm.from_mesh(me)
        bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=0.0005)
        bm.to_mesh(me)
        bm.free()
        if part.name in SHARP_AT_SHADING_CHANGE:
            sharp_where_shading_changes(me)
        me.update()
        assert len(me.polygons) == len(part.faces), "%s: the weld removed faces" % part.name
        # The colour layer only now: a layer made before the weld is a dead reference after it
        col = me.color_attributes.new("Col", "BYTE_COLOR", "CORNER")

        # Faces keep their order through the weld: light each corner
        normals = [n.vector.copy() for n in me.corner_normals]
        outward = 0
        for poly in me.polygons:
            tint, glow = part.tint[poly.index], part.glow[poly.index]
            for li in poly.loop_indices:
                pos = me.vertices[me.loops[li].vertex_index].co
                c = baked_colour(pos, normals[li], tint, glow, part.name, pines)
                col.data[li].color = [srgb_to_linear(v) for v in c] + [1.0]
            outward += poly.normal.z > -0.2
        # The faces' own colours for the engine's bake (valley_bake.py: tools/
        # blender_bake_light.py --tint Tint): the tints above, without the shade
        # baked_colour() paints by hand, which that bake makes with rays. Not
        # exported (the model's vertex colours are "Col")
        tints = me.color_attributes.new("Tint", "BYTE_COLOR", "CORNER")
        for poly in me.polygons:
            t = [min(1.0, v) for v in part.tint[poly.index]] + [1.0]
            for li in poly.loop_indices:
                tints.data[li].color_srgb = t
        me.color_attributes.active_color = col

        # Materials in this object's own slot order
        bpy.context.view_layer.objects.active = obj
        for name in names:
            if name in materials:
                me.materials.append(materials[name])
            elif name == "ridge":
                materials[name] = tpl.make_material("opaque_vcol", "valley_ridge", obj)
            else:
                materials[name] = tpl.make_material("opaque_textured", "valley_" + name, obj, images[name])
        for poly in me.polygons:
            poly.material_index = names.index(part.mats[poly.index])

        tris = sum(len(f) - 2 for f in part.faces)
        total_tris += tris
        total_verts += len(me.vertices)
        print("VALLEY_ART,%s,tris=%d,verts=%d,materials=%s,up_or_side=%d%%" % (
            part.name, tris, len(me.vertices), "+".join(names), 100 * outward // max(1, len(me.polygons))))
    print("VALLEY_ART,total,tris=%d,verts=%d,materials=%d" % (total_tris, total_verts, len(materials)))


if __name__ == "__main__":
    import argparse
    ap = argparse.ArgumentParser(prog="valley_art.py")
    ap.add_argument("--save", help="save the scene as this .blend")
    ap.add_argument("--ground-only", action="store_true",
                    help="write assets/terrain/valley.json alone (no scene, no Fast64 needed)")
    args = ap.parse_args(sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else [])
    if args.ground_only:
        _, pines, rocks = build_parts()
        write_ground(pines, rocks)
        sys.exit(0)
    build_valley()
    if args.save:
        bpy.ops.wm.save_as_mainfile(filepath=os.path.abspath(args.save))
        print("VALLEY_ART,saved,%s" % args.save)

"""The shrine valley as blocks, for the Tiny3D path (docs/SHOWCASE2.md, stage E1).

The same layout as the concept's sketch (assets/blender/showcase2_greybox.py),
built as a model the engine can draw: one Blender object per kind of thing
(ground, path, walls, stairs, gate, lanterns, shrine, slopes, pines, ridges),
all in one vertex-coloured Fast64 material from the template
(assets/blender/model_template.py), so a frame's cost can be measured on the
console before anything is textured.

    blender --background --factory-startup --python examples/valley/assets/blender/valley.py \\
        -- --save build/valley.blend
    blender --background --factory-startup build/valley.blend --python tools/blender_model_export.py \\
        -- --out examples/valley/assets/models/valley.glb --collection valley

(Fast64 installed and enabled, BLENDER_USER_SCRIPTS and BLENDER_USER_CONFIG set
for the batch run: docs/BLENDER_SETUP.md.) One Blender unit is 64 engine units
(MODEL_SCALE); Z is up; the valley runs up +Y from its mouth.

Faces are wound by hand, counter-clockwise seen from outside or above: the
ground, the slopes and the stairs are open sheets, for which Blender's "recalculate
normals" has no outside to go by.
"""

import math
import os
import random
import sys

import bpy

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.normpath(os.path.join(HERE, "..", "..", "..", "..", "assets", "blender")))
import model_template as tpl     # noqa: E402 (the template's materials)

CHUNK = 8.0
HALF_W = 24.0
LEVEL = [(0.0, 28.0, 0.0), (34.0, 54.0, 3.0), (60.0, 84.0, 6.0)]   # y from, y to, height
SHRINE_Y = 73.0

# A colour per kind, as the grey-box sketch's (baked into Fast64's "Col")
COLOUR = {
    "ground": (0.20, 0.26, 0.16), "path": (0.42, 0.38, 0.30), "wall": (0.46, 0.46, 0.48),
    "stairs": (0.50, 0.50, 0.52), "gate": (0.55, 0.16, 0.10), "lantern": (0.46, 0.46, 0.48),
    "glow": (1.00, 0.72, 0.35), "shrine": (0.50, 0.20, 0.14), "roof": (0.16, 0.18, 0.22),
    "slope": (0.17, 0.23, 0.14), "pine": (0.08, 0.20, 0.12), "bark": (0.22, 0.15, 0.10),
    "ridge": (0.30, 0.32, 0.42),
}


class Part:
    """One Blender object: vertices, faces and a colour per face."""
    def __init__(self, name):
        self.name, self.verts, self.faces, self.colours = name, [], [], []

    def face(self, pts, colour):
        n = len(self.verts)
        self.verts.extend(pts)
        self.faces.append(tuple(range(n, n + len(pts))))
        self.colours.append(COLOUR[colour])

    def box(self, lo, hi, colour, bottom=False):
        x0, y0, z0 = lo
        x1, y1, z1 = hi
        v = [(x0, y0, z0), (x1, y0, z0), (x1, y1, z0), (x0, y1, z0), (x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1)]
        quads = [(4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)]
        if bottom:
            quads.append((0, 3, 2, 1))
        for q in quads:                       # a block standing on something has no visible bottom
            self.face([v[i] for i in q], colour)

    def cone(self, base, radius, height, sides, colour, turn=0.0):
        bx, by, bz = base
        ring = [(bx + radius * math.cos(turn + 2 * math.pi * i / sides),
                 by + radius * math.sin(turn + 2 * math.pi * i / sides), bz) for i in range(sides)]
        for i in range(sides):
            self.face([ring[i], ring[(i + 1) % sides], (bx, by, bz + height)], colour)


def build_parts():
    p = {k: Part(k) for k in ("ground", "path", "wall", "stairs", "gate", "lantern", "shrine", "slope", "pine", "ridge")}

    # Terraces in 8-unit strips, a path down the middle, a wall where a level ends
    for n, (y0, y1, z) in enumerate(LEVEL):
        y = y0
        while y < y1 - 0.01:
            ye = min(y + CHUNK, y1)
            for x0, x1 in ((-HALF_W, -16.0), (-16.0, -8.0), (-8.0, -2.0), (2.0, 8.0), (8.0, 16.0), (16.0, HALF_W)):
                p["ground"].face([(x0, y, z), (x1, y, z), (x1, ye, z), (x0, ye, z)], "ground")
            p["path"].face([(-2.0, y, z), (2.0, y, z), (2.0, ye, z), (-2.0, ye, z)], "path")
            y = ye
        if n > 0:
            zb = LEVEL[n - 1][2]
            for x0, x1 in ((-HALF_W, -2.6), (2.6, HALF_W)):
                p["wall"].box((x0, y0 - 0.6, zb), (x1, y0, z), "wall")

    # Two flights of twelve steps, with cheeks
    for n in (1, 2):
        y_bot, y_top = LEVEL[n - 1][1], LEVEL[n][0]
        z_bot, z_top = LEVEL[n - 1][2], LEVEL[n][2]
        run, rise = (y_top - y_bot) / 12, (z_top - z_bot) / 12
        for s in range(12):
            ya, za = y_bot + s * run, z_bot + s * rise
            p["stairs"].face([(-2, ya, za), (2, ya, za), (2, ya, za + rise), (-2, ya, za + rise)], "stairs")
            p["stairs"].face([(-2, ya, za + rise), (2, ya, za + rise), (2, ya + run, za + rise), (-2, ya + run, za + rise)], "stairs")
        for x0, x1 in ((-2.6, -2.0), (2.0, 2.6)):
            p["stairs"].box((x0, y_bot, z_bot), (x1, y_top, z_top + 0.4), "wall")

    # The gate
    for x in (-2.6, 2.6):
        p["gate"].box((x - 0.3, 7.7, 0.0), (x + 0.3, 8.3, 5.2), "gate")
    p["gate"].box((-3.8, 7.6, 5.2), (3.8, 8.4, 5.8), "gate", bottom=True)
    p["gate"].box((-3.0, 7.8, 4.1), (3.0, 8.2, 4.5), "gate", bottom=True)

    # Sixteen lanterns: a base, a lit box, a cap
    for y, z in ((12, 0), (18, 0), (24, 0), (38, 3), (44, 3), (50, 3), (63, 6), (67, 6)):
        for x in (-2.9, 2.9):
            p["lantern"].box((x - 0.22, y - 0.22, z), (x + 0.22, y + 0.22, z + 1.0), "lantern")
            p["lantern"].box((x - 0.28, y - 0.28, z + 1.0), (x + 0.28, y + 0.28, z + 1.45), "glow")
            p["lantern"].cone((x, y, z + 1.45), 0.5, 0.4, 4, "lantern", turn=math.pi / 4)

    # The shrine: plinth, four posts, a roof in two tiers, the relic's pedestal
    sy = SHRINE_Y
    p["shrine"].box((-5.0, sy - 5.0, 6.0), (5.0, sy + 5.0, 6.5), "wall")
    for x in (-3.6, 3.6):
        for y in (sy - 3.6, sy + 3.6):
            p["shrine"].box((x - 0.3, y - 0.3, 6.5), (x + 0.3, y + 0.3, 10.0), "shrine")
    p["shrine"].cone((0.0, sy, 10.0), 7.2, 1.6, 4, "roof", turn=math.pi / 4)
    p["shrine"].cone((0.0, sy, 11.2), 4.4, 2.2, 4, "roof", turn=math.pi / 4)
    p["shrine"].box((-0.6, sy - 0.6, 6.5), (0.6, sy + 0.6, 7.4), "wall")

    # The slopes, three strips a side
    for side in (-1, 1):
        y = 0.0
        while y < 84.0:
            ye = y + CHUNK
            lift = 0.0 if y < 31 else (3.0 if y < 57 else 6.0)
            for (xa, za), (xb, zb) in (((HALF_W, 0.0), (30.0, 4.0)), ((30.0, 4.0), (38.0, 11.0)), ((38.0, 11.0), (48.0, 15.0))):
                a, b = (side * xa, y, za + lift), (side * xb, y, zb + lift)
                c, d = (side * xb, ye, zb + lift), (side * xa, ye, za + lift)
                p["slope"].face([a, b, c, d] if side > 0 else [b, a, d, c], "slope")
            y = ye

    # 36 pines: a trunk and two tiers
    random.seed(7)
    for side in (-1, 1):
        for i in range(18):
            y = 4.0 + i * 4.6 + random.uniform(-1.2, 1.2)
            x = side * random.uniform(10.0, 34.0)
            lift = 0.0 if y < 31 else (3.0 if y < 57 else 6.0)
            ax = abs(x)
            z = lift + (0.0 if ax < HALF_W else (ax - HALF_W) * 4.0 / 6.0 if ax < 30 else 4.0 + (ax - 30.0) * 7.0 / 8.0)
            h = random.uniform(4.5, 7.5)
            p["pine"].box((x - 0.2, y - 0.2, z), (x + 0.2, y + 0.2, z + 1.2), "bark")
            p["pine"].cone((x, y, z + 1.0), h * 0.32, h * 0.6, 6, "pine")
            p["pine"].cone((x, y, z + 1.0 + h * 0.4), h * 0.22, h * 0.6, 6, "pine")

    # Two ridges behind the shrine
    for n, (y, zmax, w) in enumerate(((104.0, 26.0, 70.0), (124.0, 38.0, 96.0))):
        random.seed(11 + n)
        xs = [-w + i * (2 * w / 10) for i in range(11)]
        tops = [zmax * (0.55 + 0.45 * random.random()) for _ in xs]
        for i in range(10):
            p["ridge"].face([(xs[i], y, 0.0), (xs[i + 1], y, 0.0), (xs[i + 1], y, tops[i + 1]), (xs[i], y, tops[i])], "ridge")
    return p


def build_valley():
    tpl.ensure_fast64()
    scene = tpl.setup_scene(tpl.target_scene("valley"))
    if bpy.app.background:
        for o in list(scene.objects):
            bpy.data.objects.remove(o, do_unlink=True)
    coll = bpy.data.collections.get("valley") or bpy.data.collections.new("valley")
    if coll.name not in scene.collection.children:
        scene.collection.children.link(coll)

    material = None
    total = 0
    for part in build_parts().values():
        me = bpy.data.meshes.new(part.name)
        me.from_pydata(part.verts, [], part.faces)
        me.update()
        obj = bpy.data.objects.new(part.name, me)
        coll.objects.link(obj)
        me.uv_layers.new(name="UVMap")
        col = me.color_attributes.new("Col", "BYTE_COLOR", "CORNER")
        for poly in me.polygons:
            for li in poly.loop_indices:
                col.data[li].color = (*part.colours[poly.index], 1.0)
        me.color_attributes.active_color = col
        if material is None:
            bpy.context.view_layer.objects.active = obj
            material = tpl.make_material("opaque_vcol", "valley_blocks", obj)
        else:
            me.materials.append(material)
        tris = sum(len(f) - 2 for f in part.faces)
        total += tris
        print("VALLEY,%s,verts=%d,tris=%d" % (part.name, len(part.verts), tris))
    print("VALLEY,total,tris=%d" % total)


if __name__ == "__main__":
    import argparse
    ap = argparse.ArgumentParser(prog="valley.py")
    ap.add_argument("--save", help="save the scene as this .blend")
    args = ap.parse_args(sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else [])
    build_valley()
    if args.save:
        bpy.ops.wm.save_as_mainfile(filepath=os.path.abspath(args.save))
        print("VALLEY,saved,%s" % args.save)

"""The terrain example's ground (examples/terrain, docs/TERRAIN.md): a basin, a
slope a ball rolls down, a ridge too steep to walk, a hole, three posts, a wall
and a step, made in Blender so that the field comes the way a game's would:

    blender --background --factory-startup --python examples/terrain/assets/blender/hills.py \\
        -- --save build/hills.blend
    blender --background --factory-startup build/hills.blend --python tools/blender_heightfield.py \\
        -- --ground hills_ground --posts "post_*" --boxes wall step \\
        --origin -8 -8 --spacing 1 --size 17 17 --out examples/terrain/assets/terrain/hills.json

The first builds the scene (no add-on needed); the second casts a ray down at
every grid point onto the ground and writes the source of rom:/terrain/hills.hf
(the committed JSON; Blender never runs in the build). One Blender unit is 64
engine units; Z is up; the grid covers -8..8 on X and Y.
"""

import math
import os
import sys

import bpy
import bmesh

HALF = 8.0                       # the ground covers -8..8 on X and Y
QUADS = 64                       # its mesh: finer than the field's grid, which samples it
HOLE = (-7.0, -5.5, -7.0, -5.5)  # x0, x1, y0, y1: no faces there (the field's hole)
POSTS = [(2.0, 0.0), (3.5, 1.5), (5.0, -1.0)]
POST_RADIUS, POST_HEIGHT = 0.3, 2.5


def height(x, y):
    """Up the slope toward +X (0.35 a unit), a ridge at the back (Y > 4, 1.3 a
    unit: too steep to walk), a bowl around (-3, -2), a little unevenness on
    the slope; the rest of the basin (X < 0) is level."""
    slope = 0.35 * max(0.0, x)
    ridge = 1.3 * max(0.0, y - 4.0)
    r2 = (x + 3.0) ** 2 + (y + 2.0) ** 2
    bowl = 0.6 * (1.0 - r2 / 9.0) if r2 < 9.0 else 0.0
    bumps = 0.12 * math.sin(x * 1.3) * math.cos(y * 1.1) if x > 0.0 else 0.0
    return slope + ridge - bowl + bumps


def _object(name, bm, location=(0.0, 0.0, 0.0), scale=(1.0, 1.0, 1.0)):
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    obj = bpy.data.objects.new(name, me)
    obj.location = location
    obj.scale = scale
    bpy.context.scene.collection.objects.link(obj)
    return obj


def build():
    scene = bpy.context.scene
    for o in list(scene.objects):
        bpy.data.objects.remove(o, do_unlink=True)
    # The ground: a grid of quads, the hole's faces left out
    bm = bmesh.new()
    n = QUADS + 1
    step = 2.0 * HALF / QUADS
    verts = [[bm.verts.new((-HALF + i * step, -HALF + j * step, height(-HALF + i * step, -HALF + j * step)))
              for i in range(n)] for j in range(n)]
    for j in range(QUADS):
        for i in range(QUADS):
            cx, cy = -HALF + (i + 0.5) * step, -HALF + (j + 0.5) * step
            if HOLE[0] <= cx <= HOLE[1] and HOLE[2] <= cy <= HOLE[3]:
                continue
            bm.faces.new((verts[j][i], verts[j][i + 1], verts[j + 1][i + 1], verts[j + 1][i]))
    _object("hills_ground", bm)
    # Three posts standing on the slope
    for k, (x, y) in enumerate(POSTS):
        bm = bmesh.new()
        bmesh.ops.create_cone(bm, cap_ends=True, segments=8, radius1=POST_RADIUS, radius2=POST_RADIUS,
                              depth=POST_HEIGHT)
        base = height(x, y) - 0.1
        _object("post_%d" % (k + 1), bm, location=(x, y, base + POST_HEIGHT * 0.5))
    # A low wall across the basin's back, and a step on its level part that
    # a walker climbs onto (0.18 high: under its step height of a quarter unit)
    for name, (x0, y0, x1, y1), (z0, z1) in (("wall", (-6.0, 1.5, -1.0, 1.8), (-0.6, 1.2)),
                                             ("step", (-2.0, -6.5, -0.5, -5.0), (-0.6, 0.18))):
        bm = bmesh.new()
        bmesh.ops.create_cube(bm, size=1.0)
        _object(name, bm, location=((x0 + x1) * 0.5, (y0 + y1) * 0.5, (z0 + z1) * 0.5),
                scale=(x1 - x0, y1 - y0, z1 - z0))
    print("HILLS,built,%d objects" % len(scene.objects))


if __name__ == "__main__":
    import argparse
    ap = argparse.ArgumentParser(prog="hills.py")
    ap.add_argument("--save", help="save the scene as this .blend")
    args = ap.parse_args(sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else [])
    build()
    if args.save:
        path = os.path.abspath(args.save)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        bpy.ops.wm.save_as_mainfile(filepath=path)
        print("HILLS,saved,%s" % path)

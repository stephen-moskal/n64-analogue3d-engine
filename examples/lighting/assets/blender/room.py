"""The lighting example's models (examples/lighting, docs/LIGHTING.md "Light probes"):
a walled courtyard at dusk for baked light, and a figure for light probes.

  - collection "room": a courtyard 12 Blender units square, a wall along its back
    and its left side, a roofed alcove in the back-left corner, a pillar, and a
    lamp post in the shadow of the back wall. Textured stone (two 32x32 CI4
    textures this script draws) and vertex-coloured metal and glass. Its light is
    baked by tools/blender_bake_light.py, not here: this script writes only a
    "Tint" attribute (the colour of the surfaces without a texture), which the
    bake multiplies its light by;
  - collection "figure": a figure about 1.6 units tall standing on the origin,
    smooth, its vertex colours its own (light grey): drawn lit, by a probe's
    sample, as it walks through the courtyard.

The whole chain, from the repository's root (Fast64 for the materials:
docs/BLENDER_SETUP.md, "Batch runs"; BLENDER_USER_SCRIPTS and BLENDER_USER_CONFIG
set as it says):

    blender --background --factory-startup --python examples/lighting/assets/blender/room.py \\
        -- --save build/lighting/room.blend
    blender --background --factory-startup build/lighting/room.blend --python tools/blender_bake_light.py \\
        -- --rig examples/lighting/assets/blender/room_light.json --collection room --tint Tint \\
           --occluders baked --probes examples/lighting/assets/blender/room_probes.json \\
           --probes-out examples/lighting/assets/probes/room.json --save build/lighting/room_baked.blend
    blender --background --factory-startup build/lighting/room_baked.blend --python tools/blender_model_export.py \\
        -- --out examples/lighting/assets/models/room.glb --collection room
    blender --background --factory-startup build/lighting/room_baked.blend --python tools/blender_model_export.py \\
        -- --out examples/lighting/assets/models/figure.glb --collection figure

Run from Blender's window (Text editor, Run Script) it builds in a new scene,
"lighting", and leaves the open file alone. One Blender unit is 64 engine units
(MODEL_SCALE); Z is up. The textures are written into the game's assets folder
when they are missing, with their .mksprite sidecars.
"""

import math
import os
import sys

import bpy
import bmesh

HERE = os.path.dirname(os.path.abspath(__file__))
ASSETS = os.path.normpath(os.path.join(HERE, ".."))
sys.path.insert(0, os.path.normpath(os.path.join(HERE, "..", "..", "..", "..", "assets", "blender")))
import model_template as tpl     # noqa: E402 (the template's materials and PNG writer)

HALF = 6.0                       # the courtyard's half side
WALL_IN = 5.8                    # the walls' inner faces (x = -WALL_IN, y = +WALL_IN)
WALL_T = 0.4
WALL_H = 3.4
ALCOVE = (-6.0, 2.5, -2.5, 6.0)  # the alcove's roof: x0, y0, x1, y1
ROOF_Z = (2.6, 2.85)
PILLAR = (-1.5, -1.5)            # the free-standing pillar
LAMP = (3.2, 4.6)                # the lamp post; its light hangs at LAMP_Z, inside the glass
LAMP_Z = 2.05
STEP = 0.5                       # the courtyard's faces are cut into cells this size, for the light
TILE = 1.0                       # Blender units per texture repeat
_MATERIALS = {}


def _ramp(dark, light, n=16):
    return [tuple(int(round(dark[c] + (light[c] - dark[c]) * i / (n - 1))) for c in range(3)) + (255,) for i in range(n)]


def _hash(x, y, seed):
    h = (x * 374761393 + y * 668265263 + seed * 1442695041) & 0xFFFFFFFF
    h = ((h ^ (h >> 13)) * 1274126177) & 0xFFFFFFFF
    return ((h ^ (h >> 16)) & 0xFFFF) / 65535.0


def _texture(name, palette, shade, size=32):
    """<assets>/<name>.png (16 colours) and its sidecar unless they exist; shade(x, y) is 0..1."""
    path = os.path.join(ASSETS, name + ".png")
    if not os.path.exists(path):
        pixels = [max(0, min(15, int(shade(x, y) * 15.999))) for y in range(size) for x in range(size)]
        with open(path, "wb") as fh:
            fh.write(tpl.png_indexed(size, size, palette, pixels))
    sidecar = os.path.join(ASSETS, name + ".mksprite")
    if not os.path.exists(sidecar):
        with open(sidecar, "w", newline="\n") as fh:
            fh.write("--format CI4\n")
    return tpl.load_image(path)


def make_textures():
    def flags(x, y):
        # Flagstones: rows of slabs of two widths, dark joints, a little grain
        row = y // 8
        bx = (x + (5 if row % 2 else 0)) % 32
        w = 11 if (bx // 11 + row) % 2 else 10
        if y % 8 == 0 or bx % w == 0:
            return 0.05
        return 0.45 + 0.25 * _hash(bx // w, row, 3) + 0.15 * _hash(x, y, 4)
    floor = _texture("lighting_floor", _ramp((48, 44, 42), (196, 186, 170)), flags)

    def bricks(x, y):
        course = y // 6
        bx = (x + (4 if course % 2 else 0)) % 32
        if y % 6 == 5 or bx % 8 == 7:
            return 0.08
        return 0.42 + 0.3 * _hash(bx // 8, course, 5) + 0.12 * _hash(x, y, 6)
    wall = _texture("lighting_wall", _ramp((60, 48, 44), (214, 190, 160)), bricks)
    return floor, wall


# ---- geometry: planar cells, wound counter-clockwise seen from outside ----------

def _sheet(bm, origin, u, v, nu, nv, mat, smooth=False):
    """A planar quad from origin spanning the vectors u and v, cut into nu x nv
    cells; its front is the side u x v points to."""
    grid = [[bm.verts.new(tuple(origin[k] + u[k] * i / nu + v[k] * j / nv for k in range(3)))
             for i in range(nu + 1)] for j in range(nv + 1)]
    for j in range(nv):
        for i in range(nu):
            f = bm.faces.new((grid[j][i], grid[j][i + 1], grid[j + 1][i + 1], grid[j + 1][i]))
            f.material_index = mat
            f.smooth = smooth


def _cells(length, step=STEP):
    return max(1, int(round(length / step)))


def _box(bm, lo, hi, mat, bottom=False, step=STEP, skip=()):
    """A box from its corners, each face cut into cells about `step` across;
    `skip` names faces nobody sees (a wall's outer side): "front" (-y), "back"
    (+y), "left" (-x), "right" (+x)."""
    x0, y0, z0 = lo
    x1, y1, z1 = hi
    dx, dy, dz = x1 - x0, y1 - y0, z1 - z0
    nx, ny, nz = _cells(dx, step), _cells(dy, step), _cells(dz, step)
    _sheet(bm, (x0, y0, z1), (dx, 0, 0), (0, dy, 0), nx, ny, mat)          # top (+z)
    if "front" not in skip:
        _sheet(bm, (x0, y0, z0), (dx, 0, 0), (0, 0, dz), nx, nz, mat)      # front (-y)
    if "back" not in skip:
        _sheet(bm, (x1, y1, z0), (-dx, 0, 0), (0, 0, dz), nx, nz, mat)     # back (+y)
    if "left" not in skip:
        _sheet(bm, (x0, y1, z0), (0, -dy, 0), (0, 0, dz), ny, nz, mat)     # left (-x)
    if "right" not in skip:
        _sheet(bm, (x1, y0, z0), (0, dy, 0), (0, 0, dz), ny, nz, mat)      # right (+x)
    if bottom:
        _sheet(bm, (x0, y1, z0), (dx, 0, 0), (0, -dy, 0), nx, ny, mat)     # bottom (-z)


def _planar_uvs(bm, tile=TILE):
    """Texture coordinates by world size: the two axes across each face's normal."""
    uv = bm.loops.layers.uv.new("UVMap")
    for f in bm.faces:
        n = f.normal
        a = max(range(3), key=lambda k: abs(n[k]))
        s, t = [k for k in range(3) if k != a]
        for loop in f.loops:
            p = loop.vert.co
            loop[uv].uv = (p[s] / tile, p[t] / tile)


def _object(name, bm, coll, materials, tints=None):
    me = bpy.data.meshes.new(name)
    _planar_uvs(bm)
    bm.normal_update()
    bm.to_mesh(me)
    bm.free()
    obj = bpy.data.objects.new(name, me)
    coll.objects.link(obj)
    for kind, mname, image in materials:
        # One material per name, shared by the objects that use it: one block
        # and one texture upload in the model, however many parts show it
        if mname in _MATERIALS:
            me.materials.append(_MATERIALS[mname])
        else:
            _MATERIALS[mname] = tpl.make_material(kind, mname, obj, image)
    # The surfaces' own colour (white where a texture gives it): the bake multiplies its light by it
    tint = me.color_attributes.new("Tint", "BYTE_COLOR", "CORNER")
    for poly in me.polygons:
        c = (tints or {}).get(poly.material_index, (1.0, 1.0, 1.0))
        for li in poly.loop_indices:
            tint.data[li].color_srgb = list(c) + [1.0]
    return obj


def build_room(coll, floor_tex, wall_tex):
    stone, wall = 0, 0
    # The floor: one sheet in cells of STEP, its vertices shared (smooth light across it)
    bm = bmesh.new()
    n = _cells(2 * HALF)
    _sheet(bm, (-HALF, -HALF, 0.0), (2 * HALF, 0, 0), (0, 2 * HALF, 0), n, n, stone, smooth=True)
    _object("floor", bm, coll, [("opaque_textured", "lighting_floor", floor_tex)])

    # The two walls, finer near the floor where the occlusion and the lamp change fastest
    bm = bmesh.new()
    _box(bm, (-HALF - WALL_T + 0.2, WALL_IN, 0.0), (HALF + 0.2, WALL_IN + WALL_T, WALL_H), wall, skip=("back",))
    _box(bm, (-HALF - WALL_T + 0.2, -HALF, 0.0), (-WALL_IN, WALL_IN, WALL_H), wall, skip=("left", "back"))
    _object("walls", bm, coll, [("opaque_textured", "lighting_wall", wall_tex)])

    # The alcove: a roof slab on the two walls and a pillar at its open corner
    bm = bmesh.new()
    x0, y0, x1, y1 = ALCOVE
    _box(bm, (-WALL_IN, y0, ROOF_Z[0]), (x1, WALL_IN, ROOF_Z[1]), wall, bottom=True, skip=("left", "back"))
    _box(bm, (x1 - 0.3, y0 - 0.3, 0.0), (x1 + 0.3, y0 + 0.3, ROOF_Z[0]), wall)
    _box(bm, (PILLAR[0] - 0.3, PILLAR[1] - 0.3, 0.0), (PILLAR[0] + 0.3, PILLAR[1] + 0.3, 2.4), wall)
    _object("alcove", bm, coll, [("opaque_textured", "lighting_wall", wall_tex)])

    # The lamp post: dark metal, and a glass box the light hangs in (the bake's emissive material)
    bm = bmesh.new()
    metal, glass = 0, 1
    lx, ly = LAMP
    _box(bm, (lx - 0.25, ly - 0.25, 0.0), (lx + 0.25, ly + 0.25, 0.12), metal, step=1.0)
    _box(bm, (lx - 0.07, ly - 0.07, 0.12), (lx + 0.07, ly + 0.07, 1.85), metal, step=1.0)
    _box(bm, (lx - 0.2, ly - 0.2, 1.85), (lx + 0.2, ly + 0.2, 2.3), glass, bottom=True, step=1.0)
    _box(bm, (lx - 0.27, ly - 0.27, 2.3), (lx + 0.27, ly + 0.27, 2.42), metal, bottom=True, step=1.0)
    _object("lamp", bm, coll, [("opaque_vcol", "lighting_metal", None), ("opaque_vcol", "lighting_glass", None)],
            tints={metal: (0.22, 0.22, 0.24), glass: (1.0, 1.0, 1.0)})


def build_figure(coll):
    """A figure on the origin: a tapered body and a head, smooth, light grey."""
    bm = bmesh.new()
    body = bmesh.ops.create_cone(bm, cap_ends=True, cap_tris=False, segments=12, radius1=0.30, radius2=0.20,
                                 depth=1.1)
    bmesh.ops.translate(bm, vec=(0.0, 0.0, 0.55), verts=body["verts"])
    head = bmesh.ops.create_uvsphere(bm, u_segments=12, v_segments=8, radius=0.24)
    bmesh.ops.translate(bm, vec=(0.0, 0.0, 1.36), verts=head["verts"])
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    for f in bm.faces:
        f.smooth = True
    bm.loops.layers.uv.new("UVMap")                 # no texture: coordinates of 0
    me = bpy.data.meshes.new("figure")
    bm.to_mesh(me)
    bm.free()
    obj = bpy.data.objects.new("figure", me)
    coll.objects.link(obj)
    tpl.make_material("opaque_vcol", "figure_skin", obj)
    col = me.color_attributes.new("Col", "BYTE_COLOR", "CORNER")
    for poly in me.polygons:
        for li in poly.loop_indices:
            z = me.vertices[me.loops[li].vertex_index].co.z
            c = (0.92, 0.88, 0.82) if z > 1.1 else (0.70, 0.76, 0.86)          # a head, a blue-grey coat
            col.data[li].color_srgb = list(c) + [1.0]
    me.color_attributes.active_color = col
    return obj


def build():
    tpl.ensure_fast64()
    scene = tpl.setup_scene(tpl.target_scene("lighting"))
    if bpy.app.background:
        for o in list(scene.objects):
            bpy.data.objects.remove(o, do_unlink=True)
    colls = {}
    for name in ("room", "figure"):
        coll = bpy.data.collections.get(name) or bpy.data.collections.new(name)
        if coll.name not in scene.collection.children:
            scene.collection.children.link(coll)
        colls[name] = coll
    floor_tex, wall_tex = make_textures()
    build_room(colls["room"], floor_tex, wall_tex)
    build_figure(colls["figure"])
    for coll in colls.values():
        for obj in coll.objects:
            tris = sum(len(p.vertices) - 2 for p in obj.data.polygons)
            print("ROOM,%s,%s,tris=%d,verts=%d" % (coll.name, obj.name, tris, len(obj.data.vertices)))


if __name__ == "__main__":
    import argparse
    ap = argparse.ArgumentParser(prog="room.py")
    ap.add_argument("--save", help="save the scene as this .blend")
    args = ap.parse_args(sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else [])
    build()
    if args.save:
        os.makedirs(os.path.dirname(os.path.abspath(args.save)), exist_ok=True)
        bpy.ops.wm.save_as_mainfile(filepath=os.path.abspath(args.save))
        print("ROOM,saved,%s" % args.save)

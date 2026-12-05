"""The Tiny3D example's model: a stone lantern (examples/t3d, docs/ASSET_PIPELINE.md).

Builds the lantern in Blender from the template's materials
(assets/blender/model_template.py): a cut-stone body in the opaque textured
material (the game's lantern_stone.png, CI4, repeating once per half Blender
unit) and a lamp in the opaque vertex-coloured material (warm colours baked into
Fast64's "Col" attribute). About 1.9 Blender units tall, standing on the origin:
120 engine units at the example's MODEL_SCALE of 64, the height of the example's
CPU-path pillar.

    blender --background --factory-startup --python examples/t3d/assets/blender/lantern.py \\
        -- --save build/lantern.blend
    blender --background --factory-startup build/lantern.blend --python tools/blender_model_export.py \\
        -- --out examples/t3d/assets/models/lantern.glb --object lantern

(Fast64 installed and enabled: docs/BLENDER_SETUP.md; for batch runs set
BLENDER_USER_SCRIPTS and BLENDER_USER_CONFIG as it says.) The texture is written
when it is missing (the template's stone pattern) with its .mksprite sidecar.

Where it builds: run from Blender's window (Text editor > Run Script), in a NEW
scene, "lantern", that it switches the window to: the open file's scenes and
objects are left alone. In a background run, in the current scene, after removing
that scene's objects (factory startup's cube, camera and light): a background run
changes no file unless --save names it.
"""

import math
import os
import sys

import bpy
import bmesh

HERE = os.path.dirname(os.path.abspath(__file__))
ASSETS = os.path.normpath(os.path.join(HERE, ".."))
sys.path.insert(0, os.path.normpath(os.path.join(HERE, "..", "..", "..", "..", "assets", "blender")))
import model_template as tpl     # noqa: E402 (the template's materials)

TILE = 0.5                       # Blender units per repeat of the 32x32 stone texture
LAMP_TOP = (1.0, 0.86, 0.42)     # the lamp's baked colours (sRGB-looking, stored linear)
LAMP_BOTTOM = (0.95, 0.42, 0.12)


def _face_uvs(face, uv, tile):
    """Texture coordinates by world size: one repeat per `tile` units on every face."""
    n = face.normal
    up = (0.0, 0.0, 1.0)
    t = (n.y * up[2] - n.z * up[1], n.z * up[0] - n.x * up[2], n.x * up[1] - n.y * up[0])
    tl = math.sqrt(sum(c * c for c in t))
    t = (1.0, 0.0, 0.0) if tl < 1e-6 else tuple(c / tl for c in t)
    b = (n.y * t[2] - n.z * t[1], n.z * t[0] - n.x * t[2], n.x * t[1] - n.y * t[0])
    for loop in face.loops:
        p = loop.vert.co
        loop[uv].uv = ((p.x * t[0] + p.y * t[1] + p.z * t[2]) / tile,
                       (p.x * b[0] + p.y * b[1] + p.z * b[2]) / tile)


def _box(bm, x, y, z0, z1, mat):
    v = [bm.verts.new(p) for p in ((-x, -y, z0), (x, -y, z0), (x, y, z0), (-x, y, z0),
                                   (-x, -y, z1), (x, -y, z1), (x, y, z1), (-x, y, z1))]
    for q in ((0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7), (4, 5, 6, 7), (3, 2, 1, 0)):
        bm.faces.new([v[i] for i in q]).material_index = mat


def _pyramid(bm, half, z0, z1, mat):
    base = [bm.verts.new(p) for p in ((-half, -half, z0), (half, -half, z0), (half, half, z0), (-half, half, z0))]
    top = bm.verts.new((0.0, 0.0, z1))
    for i in range(4):
        bm.faces.new((base[i], base[(i + 1) % 4], top)).material_index = mat
    bm.faces.new(list(reversed(base))).material_index = mat


def build_lantern(assets=ASSETS):
    tpl.ensure_fast64()
    scene = tpl.setup_scene(tpl.target_scene("lantern"))
    if bpy.app.background:
        for o in list(scene.objects):
            bpy.data.objects.remove(o, do_unlink=True)
    image = tpl.load_image(tpl.write_texture(os.path.join(assets, "lantern_stone.png"), "stone"))

    me = bpy.data.meshes.new("lantern")
    obj = bpy.data.objects.new("lantern", me)
    scene.collection.objects.link(obj)
    bm = bmesh.new()
    stone, lamp = 0, 1
    _box(bm, 0.50, 0.50, 0.00, 0.20, stone)        # plinth
    _box(bm, 0.36, 0.36, 0.20, 0.32, stone)        # step
    _box(bm, 0.14, 0.14, 0.32, 1.00, stone)        # post
    _box(bm, 0.34, 0.34, 1.00, 1.10, stone)        # the lamp's floor
    _box(bm, 0.26, 0.26, 1.10, 1.46, lamp)         # the lamp
    _pyramid(bm, 0.48, 1.46, 1.80, stone)          # roof
    _pyramid(bm, 0.07, 1.80, 1.92, stone)          # finial
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    uv = bm.loops.layers.uv.new("UVMap")
    for f in bm.faces:
        _face_uvs(f, uv, TILE)
    bm.to_mesh(me)
    bm.free()

    # Fast64's vertex colours ("Col"): white on the stone (the texture as it is),
    # a warm gradient on the lamp; the lamp's material multiplies them by the light
    col = me.color_attributes.get("Col") or me.color_attributes.new("Col", "BYTE_COLOR", "CORNER")
    for poly in me.polygons:
        for li in poly.loop_indices:
            if poly.material_index == lamp:
                z = me.vertices[me.loops[li].vertex_index].co.z
                t = (z - 1.10) / 0.36
                col.data[li].color = [LAMP_BOTTOM[i] + (LAMP_TOP[i] - LAMP_BOTTOM[i]) * t for i in range(3)] + [1.0]
            else:
                col.data[li].color = (1.0, 1.0, 1.0, 1.0)
    me.color_attributes.active_color = col

    tpl.make_material("opaque_textured", "lantern_stone", obj, image)
    tpl.make_material("opaque_vcol", "lantern_lamp", obj)
    print("LANTERN,verts=%d,faces=%d,materials=%s" % (len(me.vertices), len(me.polygons),
                                                      ",".join(s.material.name for s in obj.material_slots)))
    return obj


if __name__ == "__main__":
    import argparse
    ap = argparse.ArgumentParser(prog="lantern.py")
    ap.add_argument("--save", help="save the scene as this .blend")
    args = ap.parse_args(sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else [])
    build_lantern()
    if args.save:
        bpy.ops.wm.save_as_mainfile(filepath=os.path.abspath(args.save))
        print("LANTERN,saved,%s" % args.save)

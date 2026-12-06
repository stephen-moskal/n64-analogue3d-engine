"""The Tiny3D example's third model: a stone gate with collider-only parts
(examples/t3d, docs/MODELS.md, "Colliders from a model's parts").

Two posts and a lintel in one object, "gate", in the template's opaque textured
material (the game's lantern_stone.png, which the lantern and the pane use too:
Tiny3D loads it once), and two more objects, "col_post_l" and "col_post_r",
boxes on the posts that the game never draws: it hides them at load
(model_hide_parts(&gate, "col_")) and builds the collision world's boxes from
them (model_colliders_add(... .prefix = "col_" ...)), so a ball rolls through
the opening under the lintel and bounces off the posts, where the box of the
whole gate would stop it at the opening. About 2.4 Blender units wide and 1.85
tall, standing on the origin: 154 x 118 engine units at the example's
MODEL_SCALE of 64.

    blender --background --factory-startup --python examples/t3d/assets/blender/gate.py \\
        -- --save build/gate.blend
    blender --background --factory-startup build/gate.blend --python tools/blender_model_export.py \\
        -- --out examples/t3d/assets/models/gate.glb --object gate --object col_post_l --object col_post_r

(Fast64 installed and enabled, BLENDER_USER_SCRIPTS and BLENDER_USER_CONFIG for
batch runs: docs/BLENDER_SETUP.md.) Where it builds: as lantern.py does (a new
scene "gate" in Blender's window; the current scene, emptied, in a background run).

A collider part is an ordinary object: any shape (its box is what the game
reads), any of the model's materials (a material of its own costs a block at
load). Keep it simple: a box costs 12 triangles of the file and a block of
about 700 bytes of heap once loaded, drawn or not.
"""

import os
import sys

import bpy
import bmesh

HERE = os.path.dirname(os.path.abspath(__file__))
ASSETS = os.path.normpath(os.path.join(HERE, ".."))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.normpath(os.path.join(HERE, "..", "..", "..", "..", "assets", "blender")))
import model_template as tpl     # noqa: E402 (the template's materials)
import lantern                   # noqa: E402 (its box and face-UV helpers)

TILE = 0.5                       # Blender units per repeat of the stone texture (the lantern's)
POST_X = 0.9                     # the posts' axes, either side of the origin
POST_HALF = 0.15                 # the posts' half side
POST_TOP = 1.6
LINTEL_HALF_X = 1.2
LINTEL_HALF_Y = 0.22
LINTEL_TOP = 1.85


def _post(bm, x, mat):
    v = [bm.verts.new(p) for p in ((x - POST_HALF, -POST_HALF, 0.0), (x + POST_HALF, -POST_HALF, 0.0),
                                   (x + POST_HALF, POST_HALF, 0.0), (x - POST_HALF, POST_HALF, 0.0),
                                   (x - POST_HALF, -POST_HALF, POST_TOP), (x + POST_HALF, -POST_HALF, POST_TOP),
                                   (x + POST_HALF, POST_HALF, POST_TOP), (x - POST_HALF, POST_HALF, POST_TOP))]
    for q in ((0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7), (4, 5, 6, 7), (3, 2, 1, 0)):
        bm.faces.new([v[i] for i in q]).material_index = mat


def _finish(me, bm):
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    uv = bm.loops.layers.uv.new("UVMap")
    for f in bm.faces:
        lantern._face_uvs(f, uv, TILE)
    bm.to_mesh(me)
    bm.free()
    col = me.color_attributes.get("Col") or me.color_attributes.new("Col", "BYTE_COLOR", "CORNER")
    for c in col.data:
        c.color = (1.0, 1.0, 1.0, 1.0)
    me.color_attributes.active_color = col


def build_gate(assets=ASSETS):
    tpl.ensure_fast64()
    scene = tpl.setup_scene(tpl.target_scene("gate"))
    if bpy.app.background:
        for o in list(scene.objects):
            bpy.data.objects.remove(o, do_unlink=True)
    stone_img = tpl.load_image(tpl.write_texture(os.path.join(assets, "lantern_stone.png"), "stone"))

    # What is drawn: the posts and the lintel, one object
    me = bpy.data.meshes.new("gate")
    gate = bpy.data.objects.new("gate", me)
    scene.collection.objects.link(gate)
    bm = bmesh.new()
    for x in (-POST_X, POST_X):
        _post(bm, x, 0)
    lantern._box(bm, LINTEL_HALF_X, LINTEL_HALF_Y, POST_TOP, LINTEL_TOP, 0)
    _finish(me, bm)
    stone = tpl.make_material("opaque_textured", "gate_stone", gate, stone_img)

    # What collides: a box on each post, never drawn (the game hides "col_"
    # parts at load), in the gate's material (no block of its own)
    for name, x in (("col_post_l", -POST_X), ("col_post_r", POST_X)):
        cm = bpy.data.meshes.new(name)
        obj = bpy.data.objects.new(name, cm)
        scene.collection.objects.link(obj)
        bm = bmesh.new()
        _post(bm, x, 0)
        _finish(cm, bm)
        cm.materials.append(stone)
    print("GATE,objects=%s,material=%s" % (",".join(sorted(o.name for o in scene.objects)), stone.name))
    return gate


if __name__ == "__main__":
    import argparse
    ap = argparse.ArgumentParser(prog="gate.py")
    ap.add_argument("--save", help="save the scene as this .blend")
    args = ap.parse_args(sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else [])
    build_gate()
    if args.save:
        bpy.ops.wm.save_as_mainfile(filepath=os.path.abspath(args.save))
        print("GATE,saved,%s" % args.save)

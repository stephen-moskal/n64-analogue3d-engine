"""The Tiny3D example's second model: a water pane in a stone frame (examples/t3d,
docs/MODELS.md, "Translucent parts" and "Scrolling textures").

Two posts and a lintel in the template's opaque textured material (the game's
lantern_stone.png, which the lantern uses too: Tiny3D loads it once), and between
them a pane of water: translucent (the primitive colour's alpha, 0.6) and
textured with the game's pane_water.png (CI4, 32x32, written when it is missing
with its .mksprite sidecar), repeating twice across, so that the game can scroll
it (model_set_scroll). About 1.4 Blender units wide and 2.4 tall, standing on the
origin: 90 x 154 engine units at the example's MODEL_SCALE of 64.

    blender --background --factory-startup --python examples/t3d/assets/blender/pane.py \\
        -- --save build/pane.blend
    blender --background --factory-startup build/pane.blend --python tools/blender_model_export.py \\
        -- --out examples/t3d/assets/models/pane.glb --object pane

(Fast64 installed and enabled, BLENDER_USER_SCRIPTS and BLENDER_USER_CONFIG for
batch runs: docs/BLENDER_SETUP.md.) Where it builds: as lantern.py does (a new
scene "pane" in Blender's window; the current scene, emptied, in a background run).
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
WATER_REPEATS = 2                # the water texture's repeats across the pane


def water_texture(path, size=32):
    """A CI4 water texture: blue bands with lighter ripples, repeating seamlessly."""
    if not os.path.exists(path):
        palette = [(20 + 6 * i, 60 + 9 * i, 110 + 9 * i, 255) for i in range(16)]
        pixels = []
        for y in range(size):
            for x in range(size):
                # Two ripple directions whose periods divide the size: seamless
                a = (x * 2 + y) % size
                b = (x + y * 3) % size
                v = (8 + (7 if a < 3 else 0) + (4 if b < 2 else 0) + ((x * 5 + y * 7) % 3)) // 2
                pixels.append(max(0, min(15, v)))
        with open(path, "wb") as fh:
            fh.write(tpl.png_indexed(size, size, palette, pixels))
    sidecar = os.path.splitext(path)[0] + ".mksprite"
    if not os.path.exists(sidecar):
        with open(sidecar, "w", newline="\n") as fh:
            fh.write("--format CI4\n")
    return path


def build_pane(assets=ASSETS):
    tpl.ensure_fast64()
    scene = tpl.setup_scene(tpl.target_scene("pane"))
    if bpy.app.background:
        for o in list(scene.objects):
            bpy.data.objects.remove(o, do_unlink=True)
    stone_img = tpl.load_image(tpl.write_texture(os.path.join(assets, "lantern_stone.png"), "stone"))
    water_img = tpl.load_image(water_texture(os.path.join(assets, "pane_water.png")))

    me = bpy.data.meshes.new("pane")
    obj = bpy.data.objects.new("pane", me)
    scene.collection.objects.link(obj)
    bm = bmesh.new()
    stone, water = 0, 1
    for x in (-0.6, 0.6):                                       # the posts
        v = [bm.verts.new(p) for p in ((x - 0.1, -0.1, 0.0), (x + 0.1, -0.1, 0.0), (x + 0.1, 0.1, 0.0),
                                       (x - 0.1, 0.1, 0.0), (x - 0.1, -0.1, 2.2), (x + 0.1, -0.1, 2.2),
                                       (x + 0.1, 0.1, 2.2), (x - 0.1, 0.1, 2.2))]
        for q in ((0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7), (4, 5, 6, 7), (3, 2, 1, 0)):
            bm.faces.new([v[i] for i in q]).material_index = stone
    lantern._box(bm, 0.75, 0.14, 2.2, 2.4, stone)              # the lintel
    # The pane: one quad facing -Y (Blender's front view; the engine's +Z), between the posts
    q = [bm.verts.new(p) for p in ((-0.5, 0.0, 0.1), (0.5, 0.0, 0.1), (0.5, 0.0, 2.2), (-0.5, 0.0, 2.2))]
    bm.faces.new(q).material_index = water
    bmesh.ops.recalc_face_normals(bm, faces=[f for f in bm.faces if f.material_index == stone])
    uv = bm.loops.layers.uv.new("UVMap")
    for f in bm.faces:
        if f.material_index == stone:
            lantern._face_uvs(f, uv, TILE)
        else:
            for loop in f.loops:
                p = loop.vert.co
                loop[uv].uv = ((p.x + 0.5) * WATER_REPEATS, (p.z - 0.1) / 2.1 * WATER_REPEATS)
    bm.to_mesh(me)
    bm.free()
    col = me.color_attributes.get("Col") or me.color_attributes.new("Col", "BYTE_COLOR", "CORNER")
    for c in col.data:
        c.color = (1.0, 1.0, 1.0, 1.0)
    me.color_attributes.active_color = col

    tpl.make_material("opaque_textured", "pane_stone", obj, stone_img)
    mat = tpl.make_material("translucent", "pane_water", obj)
    # The template's translucent material, textured: the water texel times the
    # lit vertex colour, the primitive colour's alpha (0.6)
    f3d = mat.f3d_mat
    tpl._set_combiner(f3d.combiner1, ("TEXEL0", "0", "SHADE", "0"), ("0", "0", "0", "PRIMITIVE"))
    f3d.prim_color = (1.0, 1.0, 1.0, 0.6)
    f3d.tex0.tex = water_img
    f3d.tex0.tex_set = True
    f3d.tex0.tex_format = "CI4"
    f3d.tex0.ci_format = "RGBA16"
    tpl._set_tile(f3d.tex0, water_img.size, wrap_s=True, wrap_t=True)
    if "t3d_note" in mat:
        del mat["t3d_note"]
    # Seen from both sides: no culling
    f3d.rdp_settings.g_cull_back = False
    print("PANE,verts=%d,faces=%d,materials=%s" % (len(me.vertices), len(me.polygons),
                                                   ",".join(s.material.name for s in obj.material_slots)))
    return obj


if __name__ == "__main__":
    import argparse
    ap = argparse.ArgumentParser(prog="pane.py")
    ap.add_argument("--save", help="save the scene as this .blend")
    args = ap.parse_args(sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else [])
    build_pane()
    if args.save:
        bpy.ops.wm.save_as_mainfile(filepath=os.path.abspath(args.save))
        print("PANE,saved,%s" % args.save)

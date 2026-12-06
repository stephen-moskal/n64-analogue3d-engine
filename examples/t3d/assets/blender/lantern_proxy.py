"""The lantern's shadow proxy (examples/t3d, docs/MODELS.md, "Shadows of models"):
a low-polygon copy of the lantern (lantern.py) that the CPU path projects as the
model's shadow, exported as a runtime mesh, rom:/meshes/lantern_proxy.mesh.

What it keeps: the plinth, the post, the lamp with its floor as one box and the
roof, each a closed box or pyramid, 42 triangles against the lantern's 72; the
step and the finial are left out (a shadow does not show them). A copy of a
shape made of many small faces would be decimated instead (Blender's Decimate
modifier, Collapse, on a duplicate; then Apply), as long as it stays closed.

The units rule: the model's file is in world coordinates (the export script's
default origin) times MODEL_SCALE (64 engine units per Blender unit), the
runtime mesh in its object's local coordinates times --scale. So the proxy's
object has no transform of its own (build it at the origin, or Object > Apply >
All Transforms) and is exported with --scale 64: then one matrix places both,
and the example's tour checks that their boxes agree (T3D_PROXY row).

    blender --background --factory-startup --python examples/t3d/assets/blender/lantern_proxy.py \\
        -- --save build/lantern_proxy.blend
    blender --background --factory-startup build/lantern_proxy.blend --python tools/blender_mesh_export.py \\
        -- --object lantern_proxy --json --name lantern_proxy --scale 64 \\
           --out examples/t3d/assets/meshes/lantern_proxy.json

No Fast64 needed: the proxy is a CPU-path mesh with one plain material, its
faces culled from behind (the projected shadow then draws only the faces
turned to the sun, which cover the silhouette of a closed mesh), shaded smooth
so that its faces share their corners.
"""

import os
import sys

import bpy
import bmesh

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.normpath(os.path.join(HERE, "..", "..", "..", "..", "assets", "blender")))
import lantern                   # noqa: E402 (its box and pyramid helpers: the same sizes)


def build_proxy():
    scene = bpy.context.scene
    if bpy.app.background:
        for o in list(scene.objects):
            bpy.data.objects.remove(o, do_unlink=True)
    me = bpy.data.meshes.new("lantern_proxy")
    obj = bpy.data.objects.new("lantern_proxy", me)
    scene.collection.objects.link(obj)
    bm = bmesh.new()
    lantern._box(bm, 0.50, 0.50, 0.00, 0.20, 0)         # plinth
    lantern._box(bm, 0.14, 0.14, 0.20, 1.00, 0)         # post
    lantern._box(bm, 0.34, 0.34, 1.00, 1.46, 0)         # the lamp and its floor
    lantern._pyramid(bm, 0.48, 1.46, 1.80, 0)           # roof
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(me)
    bm.free()
    # Smooth: the faces share their corners (29 vertices, not one set per face:
    # 88), so the projection transforms each corner once and the mesh's block
    # stays inside the colour window. A proxy is never lit; the projection of a
    # smooth group tests each triangle by its winding, not by its normal
    for p in me.polygons:
        p.use_smooth = True
    mat = bpy.data.materials.new("lantern_shadow")
    mat.diffuse_color = (0.2, 0.2, 0.2, 1.0)
    mat.use_backface_culling = True                     # closed: the shadow skips faces turned away from the sun
    me.materials.append(mat)
    print("LANTERN_PROXY,verts=%d,faces=%d,tris=%d" % (len(me.vertices), len(me.polygons),
                                                      sum(len(p.vertices) - 2 for p in me.polygons)))
    return obj


if __name__ == "__main__":
    import argparse
    ap = argparse.ArgumentParser(prog="lantern_proxy.py")
    ap.add_argument("--save", help="save the scene as this .blend")
    args = ap.parse_args(sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else [])
    build_proxy()
    if args.save:
        bpy.ops.wm.save_as_mainfile(filepath=os.path.abspath(args.save))
        print("LANTERN_PROXY,saved,%s" % args.save)

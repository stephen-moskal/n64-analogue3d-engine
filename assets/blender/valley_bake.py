"""The shrine valley's light, baked by the engine's tool (Phase 4 E2; docs/SHOWCASE2.md,
"The re-bake"; docs/LIGHTING.md, "Baking light").

valley_art.py bakes the valley's dusk itself (baked_colour(): an ambient, a low sun,
the lanterns' pools, and shade painted by hand under the pines, at the foot of the
walls, under the roof). This script bakes it again with tools/blender_bake_light.py
from the rig assets/blender/valley_light.json: the same lights, with the sun's
shadows and ambient occlusion by rays instead of the hand-painted shade, times
the per-face tint valley_art.py writes ("Tint"). The lanterns' paper is emissive,
the ridges keep their painted colours (the rig's skip_materials).

Only the objects whose surfaces have vertices where such light changes are baked
again (REBAKE: the terrain, the pines, the lanterns, the rocks, the roof). The
masonry (the walls, the stairs, the gate, the shrine) keeps valley_art.py's light:
its faces are single quads whose lower corners lie in the ground and whose upper
ones under a cap stone, so rays darken such a face whole (seen in ares, E2) where
the hand-made shade grades it. Everything casts shadows and occludes.

The levels of detail lie inside one another (a pine and its plainer twin, the
roof's two forms): baked together, each would shadow the other. So two passes:
every object at its full level with the plainer twins hidden, then the twins with
their full objects hidden.

    blender --background --factory-startup build/valley_art.blend --python assets/blender/valley_bake.py \\
        -- --rig assets/blender/valley_light.json --save build/valley_baked.blend
    blender --background --factory-startup build/valley_baked.blend --python tools/blender_model_export.py \\
        -- --out assets/models/valley_art.glb --collection valley

(BLENDER_USER_SCRIPTS and BLENDER_USER_CONFIG set to folders of the run's own:
docs/BLENDER_SETUP.md, "Batch runs". The bake needs no Fast64; the export does.)
Each object's BAKE row says how far the new light is from valley_art.py's, in
steps of what the console gets (compare=Col: mean_steps, max_steps, within2).
"""

import argparse
import importlib.util
import os
import re
import sys

import bpy

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
TOOL = os.path.join(ROOT, "tools", "blender_bake_light.py")
LEVEL = re.compile(r"^(.*)_lod([1-3])$")
# The objects baked again, by name prefix (their twins with them)
REBAKE = ("terrain_", "pines_", "lanterns_", "rocks_", "shrine_roof")


def load_tool():
    spec = importlib.util.spec_from_file_location("blender_bake_light", TOOL)
    tool = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(tool)
    return tool


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    ap = argparse.ArgumentParser(prog="valley_bake.py")
    ap.add_argument("--rig", required=True, help="the light rig (assets/blender/valley_light.json)")
    ap.add_argument("--collection", default="valley")
    ap.add_argument("--save", help="save the baked scene as this .blend")
    ap.add_argument("--attribute", default="Col", help="the attribute written (default Col, what the export reads)")
    ap.add_argument("--ao", type=int, help="occlusion rays, over the rig's (0: none)")
    ap.add_argument("--no-shadows", action="store_true", help="no shadow rays (with --ao 0: the script's own light)")
    args = ap.parse_args(argv)
    opts = dict(tint="Tint", compare="Col", attribute=args.attribute, ao=args.ao, shadows=not args.no_shadows)
    tool = load_tool()
    coll = bpy.data.collections.get(args.collection)
    if coll is None:
        print("VALLEY_BAKE,error,no collection %s" % args.collection)
        return 1
    objs = [o for o in coll.all_objects if o.type == "MESH"]
    baked = [o for o in objs if o.name.startswith(REBAKE)]
    coarse = [o for o in objs if LEVEL.match(o.name)]
    bases = {LEVEL.match(o.name).group(1) for o in coarse}
    full = [o for o in objs if o.name in bases]
    rows, warnings = [], []
    try:
        # The full levels and everything without levels, the twins out of the way
        for o in coarse:
            o.hide_set(True)
        r = tool.bake(rig=args.rig, objects=[o.name for o in baked if o not in coarse], **opts)
        rows += r["rows"]
        warnings += r["warnings"]
        # The twins, their full objects out of the way
        for o in coarse:
            o.hide_set(False)
        for o in full:
            o.hide_set(True)
        r = tool.bake(rig=args.rig, objects=[o.name for o in coarse if o in baked], **opts)
        rows += r["rows"]
        warnings += r["warnings"]
    finally:
        for o in objs:
            o.hide_set(False)
    for row in rows:
        print(row)
    for w in warnings:
        print("VALLEY_BAKE,warning,%s" % w)
    print("VALLEY_BAKE,objects=%d,baked=%d,full=%d,twins=%d" % (len(objs), len(baked), len(full), len(coarse)))
    if args.save:
        bpy.ops.wm.save_as_mainfile(filepath=os.path.abspath(args.save))
        print("VALLEY_BAKE,saved,%s" % args.save)
    return 0


if __name__ == "__main__":
    status = main()
    if bpy.app.background and status:
        sys.exit(status)

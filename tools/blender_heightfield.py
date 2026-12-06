"""A height field from a Blender scene's ground (docs/TERRAIN.md, "Authoring in Blender").

Runs inside Blender, in background mode with its factory settings:

    blender --background --factory-startup <scene>.blend --python tools/blender_heightfield.py -- \\
        --ground "terrain*" [--posts "pine_*_trunk" "lamp_*"] [--post-radius R] [--boxes "wall_*"] \\
        [--origin X Y] [--spacing 1] [--size COLS ROWS] --out <assets>/terrain/<name>.json

It casts a ray straight down at every point of a regular grid onto the objects
named as ground and writes the highest hit as the sample (none: a hole), in
Blender units, Z up: the source tools/heightfield_build.py turns into
rom:/terrain/<name>.hf, MODEL_SCALE engine units per Blender unit and Blender's
Y as the engine's -Z, as for models, so the field fits a model exported from
the same .blend.

    --ground PATTERN...   objects whose surface is the ground: names or shell patterns
                          ("terrain*"), or the names of collections whose objects are
    --posts PATTERN...    objects that stand on the ground as vertical cylinders (trunks,
                          pillars): each one's world bounding box gives the axis (its middle),
                          the radius (half its larger side) and the bottom and top. Name the
                          trunk objects, not the whole tree: a crown in the same object widens
                          the box and the post with it (split the trunk off, or --post-radius)
    --post-radius R       every post's radius in Blender units instead of its box's (the
                          axis, bottom and top still come from the box)
    --boxes PATTERN...    objects that stand on the ground as boxes (walls): their world
                          bounding boxes
    --origin X Y          the grid's first sample (default: the ground's lowest corner)
    --spacing S           Blender units between samples (default 1)
    --size COLS ROWS      samples along X and Y (default: what covers the ground)
    --scale N             engine units per Blender unit (MODEL_SCALE, default 64): heights
                          are rounded to one engine unit (the file's step)
    --name NAME           the field's name (default: the output's file name)
    --out PATH            the JSON to write

Exit codes: 0 written, 1 a usage or content error (nothing written), 2 an
exception (its traceback is printed). Prints one HEIGHTFIELD row: size, holes,
solids, the range. The objects are evaluated (modifiers applied); hidden
objects count too. Nothing in the .blend is changed.
"""

import fnmatch
import json
import math
import os
import sys
import traceback

try:
    import bpy
    from mathutils import Vector
except ImportError:             # outside Blender: the module still imports (py_compile in CI)
    bpy = None


class Refused(Exception):
    pass


def _parse(argv):
    import argparse
    ap = argparse.ArgumentParser(prog="blender_heightfield.py")
    ap.add_argument("--ground", nargs="+", required=True)
    ap.add_argument("--posts", nargs="*", default=[])
    ap.add_argument("--post-radius", type=float)
    ap.add_argument("--boxes", nargs="*", default=[])
    ap.add_argument("--origin", nargs=2, type=float)
    ap.add_argument("--spacing", type=float, default=1.0)
    ap.add_argument("--size", nargs=2, type=int)
    ap.add_argument("--scale", type=float, default=64.0)
    ap.add_argument("--name")
    ap.add_argument("--out", required=True)
    return ap.parse_args(argv)


def _matching(patterns):
    """The scene's mesh objects whose name, or whose collection's name, matches a pattern."""
    found = []
    for obj in bpy.context.scene.objects:
        if obj.type != "MESH":
            continue
        names = [obj.name] + [c.name for c in obj.users_collection]
        if any(fnmatch.fnmatchcase(n, p) for p in patterns for n in names):
            found.append(obj)
    return sorted(found, key=lambda o: o.name)


def _world_box(obj):
    corners = [obj.matrix_world @ Vector(c) for c in obj.bound_box]
    lo = Vector((min(c.x for c in corners), min(c.y for c in corners), min(c.z for c in corners)))
    hi = Vector((max(c.x for c in corners), max(c.y for c in corners), max(c.z for c in corners)))
    return lo, hi


def _ray_down(objs, depsgraph, x, y, top, nudge):
    """The highest hit of a ray from (x, y, top) straight down on the objects;
    None: a miss. A ray exactly on a mesh's border can slip past it: a miss is
    tried again a hair (`nudge`) to each side before it counts as a hole."""
    down = Vector((0.0, 0.0, -1.0))
    for dx, dy in ((0.0, 0.0), (nudge, 0.0), (-nudge, 0.0), (0.0, nudge), (0.0, -nudge),
                   (nudge, nudge), (-nudge, -nudge), (nudge, -nudge), (-nudge, nudge)):
        best = None
        for obj in objs:
            inv = obj.matrix_world.inverted()
            o = inv @ Vector((x + dx, y + dy, top))
            d = (inv.to_3x3() @ down).normalized()
            hit, loc, _normal, _index = obj.ray_cast(o, d, depsgraph=depsgraph)
            if hit:
                z = (obj.matrix_world @ loc).z
                if best is None or z > best:
                    best = z
        if best is not None:
            return best
    return None


def _q(v, step):
    return round(v / step) * step


def build(args):
    if not (args.spacing > 0 and args.scale > 0):
        raise Refused("--spacing and --scale must be above 0")
    if args.post_radius is not None and not args.post_radius > 0:
        raise Refused("--post-radius must be above 0")
    ground = _matching(args.ground)
    if not ground:
        raise Refused("no mesh object or collection matches --ground {}".format(" ".join(args.ground)))
    posts, boxes = _matching(args.posts), _matching(args.boxes)
    overlap = {o.name for o in ground} & ({o.name for o in posts} | {o.name for o in boxes})
    if overlap:
        raise Refused("named as ground and as a solid: {}".format(", ".join(sorted(overlap))))
    depsgraph = bpy.context.evaluated_depsgraph_get()
    lo = Vector((math.inf, math.inf, math.inf))
    hi = Vector((-math.inf, -math.inf, -math.inf))
    for obj in ground:
        a, b = _world_box(obj)
        lo = Vector((min(lo.x, a.x), min(lo.y, a.y), min(lo.z, a.z)))
        hi = Vector((max(hi.x, b.x), max(hi.y, b.y), max(hi.z, b.z)))
    s = args.spacing
    ox, oy = args.origin if args.origin else (math.floor(lo.x / s) * s, math.floor(lo.y / s) * s)
    if args.size:
        cols, rows = args.size
    else:
        cols = int(math.ceil((hi.x - ox) / s - 1e-9)) + 1
        rows = int(math.ceil((hi.y - oy) / s - 1e-9)) + 1
    if cols < 2 or rows < 2:
        raise Refused("the grid needs 2 samples or more along each side ({} x {})".format(cols, rows))
    step = 1.0 / args.scale                     # one engine unit
    top = hi.z + 1.0
    heights, holes = [], 0
    for j in range(rows):
        row = []
        for i in range(cols):
            z = _ray_down(ground, depsgraph, ox + i * s, oy + j * s, top, s * 1e-4)
            if z is None:
                holes += 1
                row.append(None)
            else:
                row.append(_q(z, step))
        heights.append(row)
    if holes == cols * rows:
        raise Refused("no ray met the ground: is the grid over it? (--origin, --size)")

    def post(obj):
        a, b = _world_box(obj)
        r = args.post_radius if args.post_radius is not None else max(b.x - a.x, b.y - a.y) * 0.5
        return [_q((a.x + b.x) * 0.5, step), _q((a.y + b.y) * 0.5, step), _q(r, step), _q(a.z, step), _q(b.z, step)]

    def box(obj):
        a, b = _world_box(obj)
        return [_q(a.x, step), _q(a.y, step), _q(a.z, step), _q(b.x, step), _q(b.y, step), _q(b.z, step)]

    name = args.name or os.path.splitext(os.path.basename(args.out))[0]
    present = [v for row in heights for v in row if v is not None]
    src = {
        "format": "n64heightfield", "version": 1, "name": name,
        "source": {"blend": os.path.basename(bpy.data.filepath) or "(unsaved)",
                   "tool": "tools/blender_heightfield.py", "ground": [o.name for o in ground]},
        "units": "blender", "origin": [ox, oy], "spacing": s, "cols": cols, "rows": rows,
        "height_step": step,
        "posts": [post(o) for o in posts],
        "boxes": [box(o) for o in boxes],
        "heights": heights,
    }
    out = os.path.abspath(args.out)
    os.makedirs(os.path.dirname(out), exist_ok=True)
    lines = ['{']
    for key in ("format", "version", "name", "source", "units", "origin", "spacing", "cols", "rows", "height_step",
                "posts", "boxes"):
        lines.append('  {}: {},'.format(json.dumps(key), json.dumps(src[key])))
    lines.append('  "heights": [')
    lines.append(",\n".join("    " + json.dumps(row) for row in heights))
    lines.append('  ]')
    lines.append('}')
    with open(out, "w", newline="\n") as fh:
        fh.write("\n".join(lines) + "\n")
    print("HEIGHTFIELD,{},{}x{},spacing={:g},holes={},posts={},boxes={},min={:.3f},max={:.3f},{}".format(
        name, cols, rows, s, holes, len(posts), len(boxes), min(present), max(present), out))


def main(argv):
    try:
        args = _parse(argv)
    except SystemExit as e:
        return 1 if e.code else 0
    try:
        build(args)
    except Refused as e:
        print("error: {}".format(e), file=sys.stderr)
        return 1
    except Exception:
        traceback.print_exc()
        return 2
    return 0


if __name__ == "__main__":
    if bpy is None:
        print("blender_heightfield.py runs inside Blender (see its first lines)", file=sys.stderr)
        sys.exit(1)
    code = main(sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else [])
    sys.stdout.flush()
    sys.exit(code)

#!/usr/bin/env python3
"""Writes the group-split fixtures (Phase 3 S12c) from tools/mesh_build.py's
own test shapes, so they can be regenerated rather than edited:

    python3 tests/host/data/make_split_meshes.py

  tests/host/data/test_mesh_geo42.json    smooth icosphere, 42 vertices, 80 triangles,
                                          listed by lowest vertex (the sequential cut:
                                          3 groups, 92 vertices; growth: 2, 53)
  tests/host/data/test_mesh_geo162.json   smooth icosphere, 162 vertices, 320 triangles
  tests/host/data/test_mesh_torus.json    smooth 12 x 8 torus, ring by ring: the
                                          sequential cut (4 x 32) beats growth
  tests/host/data/test_mesh_multi.json   three groups, two materials: the 42-vertex
                                          icosphere (grown), the torus beside it (cut)
                                          and a quad (one part)
  assets/meshes/geosphere.json            the 42-vertex one, for the mesh viewer

Each vertex on its own line, every number the shortest text that reads back as
the same 32-bit float (test_mesh_split.c reads them with strtof and builds the
same mesh in C).
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import mesh_build  # noqa: E402


def f32_text(x):
    f = struct.unpack(">f", struct.pack(">f", x))[0]
    if f == 0.0:
        return "-0.0" if str(f).startswith("-") else "0"
    for digits in range(1, 10):                 # the shortest that reads back exactly
        s = "{:.{}g}".format(f, digits)
        if struct.unpack(">f", struct.pack(">f", float(s)))[0] == f:
            return s
    return "{:.9g}".format(f)


STONE = {"name": "stone", "color": (150, 140, 120), "shading": "smooth"}


def write(path, name, groups, source, materials=(STONE,)):
    """groups: [(material index, group)], each group as mesh_build._icosphere() returns it"""
    lines = ["{", '  "format": "n64mesh",', '  "version": 1,', '  "name": "{}",'.format(name),
             '  "source": {{"generator": "{}", "exporter": "tests/host/data/make_split_meshes.py"}},'.format(source),
             '  "materials": [']
    for k, m in enumerate(materials):
        lines.append('    {{"name": "{}", "type": "flat", "base_color": [{}, {}, {}], "shading": "{}", '
                     '"alpha_cutout": false, "backface_cull": true}}{}'
                     .format(m["name"], *m["color"], m["shading"], "," if k + 1 < len(materials) else ""))
    lines += ["  ],", '  "groups": [']
    for g, (mat, group) in enumerate(groups):
        lines += ['    {{"material": {},'.format(mat), '     "vertices": [']
        verts = group["vertices"]
        for k, v in enumerate(verts):
            lines.append("      [" + ", ".join(f32_text(x) for x in v) + "]" + ("," if k + 1 < len(verts) else ""))
        lines.append('     ],')
        lines.append('     "triangles": [' + ", ".join("[{}, {}, {}]".format(*t) for t in group["triangles"]) +
                     "]}" + ("," if g + 1 < len(groups) else ""))
    lines += ["  ]", "}"]
    with open(path, "w", newline="\n") as f:
        f.write("\n".join(lines) + "\n")


def moved(group, dx):
    return dict(group, vertices=[[v[0] + dx] + v[1:] for v in group["vertices"]])


def main():
    data = os.path.join(ROOT, "tests", "host", "data")
    ico2, ico4, torus = mesh_build._icosphere(2), mesh_build._icosphere(4), mesh_build._torus(12, 8)
    write(os.path.join(data, "test_mesh_geo42.json"), "test_mesh_geo42", [(0, ico2)], "tools/mesh_build.py _icosphere(2)")
    write(os.path.join(data, "test_mesh_geo162.json"), "test_mesh_geo162", [(0, ico4)], "tools/mesh_build.py _icosphere(4)")
    write(os.path.join(data, "test_mesh_torus.json"), "test_mesh_torus", [(0, torus)], "tools/mesh_build.py _torus(12, 8)")
    quad = {"vertices": [[6, 1, 0, 0, 1, 0, 0, 0], [6, 1, 1, 0, 1, 0, 0, 0], [7, 1, 1, 0, 1, 0, 0, 0],
                         [7, 1, 0, 0, 1, 0, 0, 0]], "triangles": [[0, 1, 2], [0, 2, 3]]}
    write(os.path.join(data, "test_mesh_multi.json"), "test_mesh_multi",
          [(0, ico2), (1, moved(torus, 4.0)), (1, quad)], "tools/mesh_build.py _icosphere(2), _torus(12, 8), a quad",
          (STONE, {"name": "moss", "color": (90, 120, 70), "shading": "flat"}))
    write(os.path.join(ROOT, "assets", "meshes", "geosphere.json"), "geosphere", [(0, ico2)],
          "tools/mesh_build.py _icosphere(2)", ({"name": "stone", "color": (176, 164, 140), "shading": "smooth"},))


if __name__ == "__main__":
    main()

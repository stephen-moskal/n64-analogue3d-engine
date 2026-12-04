#!/usr/bin/env python3
"""Generate the material-effect test assets (Phase 3 S11b).

Writes, as committed sources (generators never run in the build):

  assets/fx_water.png    32x32, 16 colours: tiling water, the base of two-layer water
  assets/fx_ripple.png   32x32, 16 colours: bright tiling noise, a detail texture
                         multiplied over the water (white leaves the base as it is)
  assets/fx_ground.png   32x32, 16 colours: mottled ground of one-texel contrast,
                         which shimmers in the distance without mipmaps
  assets/<each>.mksprite their sidecars: CI4; the ground with --mipmap BOX
  assets/meshes/fx_pond.json    a stone basin holding two-layer water: scrolling
                                water, a detail texture scrolling another way
  assets/meshes/fx_ground.json  a ground strip 160 x 640 units, tessellated for
                                the CPU path's near-plane rejection, its texture
                                repeated and mipmapped

The PNGs are 4-bit palette images (colour type 3), as the CI4 sidecars expect;
every pattern is periodic over 32 texels, so the textures repeat seamlessly.
The output is the same every run (a fixed hash, no random module).

Usage: python3 tools/gen_material_assets.py [--assets assets]
"""
import argparse
import json
import math
import os
import struct
import zlib

SIZE = 32


def write_png(path, pixels, palette):
    """A 4-bit palette PNG of SIZE x SIZE: pixels[y][x] index palette (16 RGB)."""
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)
    raw = bytearray()
    for row in pixels:
        raw.append(0)
        for x in range(0, SIZE, 2):
            raw.append((row[x] << 4) | row[x + 1])
    plte = b"".join(struct.pack("BBB", *c) for c in palette)
    data = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", SIZE, SIZE, 4, 3, 0, 0, 0)) +
            chunk(b"PLTE", plte) + chunk(b"IDAT", zlib.compress(bytes(raw), 9)) + chunk(b"IEND", b""))
    with open(path, "wb") as f:
        f.write(data)


def ramp(a, b, n=16):
    """n colours from a to b"""
    return [tuple(int(round(a[c] + (b[c] - a[c]) * k / (n - 1))) for c in range(3)) for k in range(n)]


def quantize(v):
    """0..1 to a palette index 0..15"""
    return max(0, min(15, int(v * 15.999)))


def hash01(x, y, seed):
    """A fixed hash of a lattice point, 0..1"""
    h = (x * 374761393 + y * 668265263 + seed * 2246822519) & 0xFFFFFFFF
    h = ((h ^ (h >> 13)) * 1274126177) & 0xFFFFFFFF
    return ((h ^ (h >> 16)) & 0xFFFF) / 65535.0


def value_noise(x, y, cell, seed):
    """Smooth noise on a lattice of `cell` texels that wraps at SIZE"""
    n = SIZE // cell
    gx, gy = x / cell, y / cell
    x0, y0 = int(gx), int(gy)
    fx, fy = gx - x0, gy - y0
    sx, sy = fx * fx * (3 - 2 * fx), fy * fy * (3 - 2 * fy)
    v = lambda i, j: hash01(i % n, j % n, seed)
    top = v(x0, y0) * (1 - sx) + v(x0 + 1, y0) * sx
    bottom = v(x0, y0 + 1) * (1 - sx) + v(x0 + 1, y0 + 1) * sx
    return top * (1 - sy) + bottom * sy


def water():
    palette = ramp((12, 40, 92), (120, 200, 235))
    tau = 2 * math.pi / SIZE
    pixels = [[quantize(0.5 + 0.22 * math.sin(tau * (2 * x + y)) + 0.18 * math.sin(tau * (x - 3 * y) + 1.3) +
                        0.10 * math.sin(tau * 5 * y + 0.4)) for x in range(SIZE)] for y in range(SIZE)]
    return pixels, palette


def ripple():
    # Mostly bright (the multiply keeps the base where the detail is white),
    # with a network of darker lines where the noise crosses its middle: the
    # look of ripples, which the two scrolls slide over each other
    palette = ramp((70, 105, 150), (255, 255, 255))
    pixels = []
    for y in range(SIZE):
        row = []
        for x in range(SIZE):
            n = 0.6 * value_noise(x, y, 8, 1) + 0.4 * value_noise(x, y, 4, 2)
            row.append(quantize(abs(2 * n - 1) ** 0.45))
        pixels.append(row)
    return pixels, palette


def ground():
    # Earth tones in a gradient (mip levels average to the middle ones); the
    # texels alternate dark and light, with speckles: high contrast at one
    # texel, the pattern that shimmers when a texel is smaller than a pixel
    palette = ramp((38, 30, 20), (214, 190, 140))
    pixels = []
    for y in range(SIZE):
        row = []
        for x in range(SIZE):
            checker = 0.28 if (x + y) & 1 else -0.28
            v = 0.5 + checker + 0.25 * (hash01(x, y, 7) - 0.5) + 0.12 * (value_noise(x, y, 8, 3) - 0.5)
            row.append(quantize(v))
        pixels.append(row)
    return pixels, palette


# --- Meshes ---

def vert(p, n, uv):
    return [float(p[0]), float(p[1]), float(p[2]), float(n[0]), float(n[1]), float(n[2]), float(uv[0]), float(uv[1])]


def wound(group):
    """Each triangle counter-clockwise seen from the side its normals point to
    (the rule tools/mesh_build.py checks): two corners swapped where not"""
    v = group["vertices"]
    for tri in group["triangles"]:
        a, b, c = (v[i] for i in tri)
        e1 = [b[k] - a[k] for k in range(3)]
        e2 = [c[k] - a[k] for k in range(3)]
        cross = [e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]]
        if sum(cross[k] * (a[3 + k] + b[3 + k] + c[3 + k]) for k in range(3)) < 0:
            tri[1], tri[2] = tri[2], tri[1]
    return group


def quad_group(material, corners, normal, uvs):
    """One planar group of two triangles"""
    return wound({"material": material, "vertices": [vert(c, normal, uv) for c, uv in zip(corners, uvs)],
                  "triangles": [[0, 1, 2], [0, 2, 3]]})


def grid_group(material, x0, x1, z0, z1, y, nx, nz, texels_per_unit, origin=(0.0, 0.0)):
    """A planar grid facing +Y of nx x nz quads, texture coordinates from the
    position (texels_per_unit), counter-clockwise seen from above"""
    verts, tris = [], []
    for j in range(nz + 1):
        for i in range(nx + 1):
            x = x0 + (x1 - x0) * i / nx
            z = z0 + (z1 - z0) * j / nz
            verts.append(vert((x, y, z), (0, 1, 0), ((x - origin[0]) * texels_per_unit,
                                                    (z - origin[1]) * texels_per_unit)))
    for j in range(nz):
        for i in range(nx):
            a = j * (nx + 1) + i
            b, c, d = a + nx + 1, a + nx + 2, a + 1      # (x, z), (x, z+1), (x+1, z+1), (x+1, z)
            tris += [[a, b, c], [a, c, d]]
    return wound({"material": material, "vertices": verts, "triangles": tris})


def pond():
    # The water fills the basin nearly to the brim, so its inner walls are a
    # 1-unit lip and need no faces: 7 groups and 37 vertices, a geometry block
    # inside the colour window (docs/MESH_SYSTEM.md)
    ox, oz = 90.0, 65.0             # outer half sizes
    t = 12.0                        # rim thickness
    ix, iz = ox - t, oz - t
    top, bottom, surface = 14.0, 1.0, 13.0
    groups = []
    # Rim top: a ring of 8 vertices, counter-clockwise seen from above
    outer = [(-ox, top, -oz), (-ox, top, oz), (ox, top, oz), (ox, top, -oz)]
    inner = [(-ix, top, -iz), (-ix, top, iz), (ix, top, iz), (ix, top, -iz)]
    ring = outer + inner
    tris = []
    for k in range(4):
        o0, o1, i0, i1 = k, (k + 1) % 4, 4 + k, 4 + (k + 1) % 4
        tris += [[o0, o1, i1], [o0, i1, i0]]
    groups.append(wound({"material": 0, "vertices": [vert(p, (0, 1, 0), (0, 0)) for p in ring], "triangles": tris}))
    # Outer sides, facing out; inner sides, facing in
    sides = [((-1, 0, 0), [(-ox, 0, oz), (-ox, 0, -oz), (-ox, top, -oz), (-ox, top, oz)]),
             ((1, 0, 0), [(ox, 0, -oz), (ox, 0, oz), (ox, top, oz), (ox, top, -oz)]),
             ((0, 0, -1), [(-ox, 0, -oz), (ox, 0, -oz), (ox, top, -oz), (-ox, top, -oz)]),
             ((0, 0, 1), [(ox, 0, oz), (-ox, 0, oz), (-ox, top, oz), (ox, top, oz)])]
    for n, c in sides:
        groups.append(quad_group(0, c, n, [(0, 0)] * 4))
    # The basin's floor, then the water over it (translucent: last), in 2 x 2
    # quads: the CPU path drops a triangle with a corner behind the near
    # plane, so a close camera loses a quarter at a time, not the pond
    groups.append(quad_group(1, [(-ix, bottom, -iz), (-ix, bottom, iz), (ix, bottom, iz), (ix, bottom, -iz)],
                             (0, 1, 0), [(0, 0)] * 4))
    groups.append(grid_group(2, -ix, ix, -iz, iz, surface, 2, 2, 1.0, origin=(-ix, -iz)))
    materials = [
        {"name": "stone", "type": "flat", "base_color": [150, 142, 128]},
        {"name": "basin", "type": "flat", "base_color": [24, 44, 52]},
        {"name": "water", "type": "textured", "texture": "fx_water", "texture_size": [SIZE, SIZE],
         "base_color": [215, 235, 255], "alpha": 200, "shading": "smooth", "scroll": [5.0, 1.5],
         "detail": {"texture": "fx_ripple", "texture_size": [SIZE, SIZE], "scale": 4, "scroll": [-9.0, 6.0]}},
    ]
    return {"format": "n64mesh", "version": 1, "name": "fx_pond",
            "source": {"generator": "tools/gen_material_assets.py"}, "materials": materials, "groups": groups}


def ground_strip():
    materials = [{"name": "ground", "type": "textured", "texture": "fx_ground", "texture_size": [SIZE, SIZE],
                  "base_color": [255, 255, 255], "mipmap": True}]
    # 0.8 texels a unit: 128 x 512 texels, the texture repeated 4 x 16 times
    groups = [grid_group(0, -80.0, 80.0, -320.0, 320.0, 0.0, 3, 10, 0.8, origin=(-80.0, -320.0))]
    return {"format": "n64mesh", "version": 1, "name": "fx_ground",
            "source": {"generator": "tools/gen_material_assets.py"}, "materials": materials, "groups": groups}


def write_json(path, doc):
    def fmt(v):
        if isinstance(v, float):
            return "%.9g" % v if v != int(v) else "%d.0" % v if v != 0 or math.copysign(1, v) > 0 else "-0.0"
        return json.dumps(v)

    def dump(v, indent):
        pad = "  " * indent
        if isinstance(v, dict):
            items = ['{}"{}": {}'.format(pad + "  ", k, dump(x, indent + 1)) for k, x in v.items()]
            return "{\n" + ",\n".join(items) + "\n" + pad + "}"
        if isinstance(v, list) and v and all(isinstance(x, (int, float)) for x in v):
            return "[" + ", ".join(fmt(x) for x in v) + "]"
        if isinstance(v, list):
            return "[\n" + ",\n".join(pad + "  " + dump(x, indent + 1) for x in v) + "\n" + pad + "]"
        return fmt(v)
    with open(path, "w", newline="\n") as f:
        f.write(dump(doc, 0) + "\n")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--assets", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets"))
    args = ap.parse_args()
    for name, (pixels, palette), flags in (("fx_water", water(), "--format CI4"),
                                           ("fx_ripple", ripple(), "--format CI4"),
                                           ("fx_ground", ground(), "--format CI4 --mipmap BOX")):
        write_png(os.path.join(args.assets, name + ".png"), pixels, palette)
        with open(os.path.join(args.assets, name + ".mksprite"), "w", newline="\n") as f:
            f.write(flags + "\n")
    write_json(os.path.join(args.assets, "meshes", "fx_pond.json"), pond())
    write_json(os.path.join(args.assets, "meshes", "fx_ground.json"), ground_strip())
    print("wrote fx_water, fx_ripple, fx_ground (PNG + .mksprite) and meshes/fx_pond.json, meshes/fx_ground.json")


if __name__ == "__main__":
    main()

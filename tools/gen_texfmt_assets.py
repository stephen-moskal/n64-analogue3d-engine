#!/usr/bin/env python3
"""Generate Bench = Formats' textures (Phase 4 X1, docs/TEXTURES.md "Formats").

Writes, as committed sources (generators never run in the build), into
assets/bench/formats/ (debug ROMs only: src/scenes/game.mk builds them under
the debug filesystem, rom:/texfmt/<name>.sprite and the two sheets'
rom:/<name>.sprite with rom:/anim/<name>.anim):

  fmt_rgba16  32x32 RGBA16  a colour gradient, the reference
  fmt_ci4     32x32 CI4     a checker of 16 colours
  fmt_ci8     32x32 CI8     a wheel of 256 colours (64 hues x 4 rings)
  fmt_i4      32x32 I4      grey rings (16 levels)
  fmt_i8      32x32 I8      a smooth glow
  fmt_ia4     32x32 IA4     a star cut out (one alpha bit)
  fmt_ia8     32x32 IA8     a soft puff (16 alpha levels)
  fmt_ia16    32x32 IA16    a light shaft fading downwards
  fmt_rgba32  32x32 RGBA32  a colour ring with smooth alpha
  fmt_rgba32s 16x16 RGBA32  the same, small
  pal_water   32x32 CI4     diagonal waves in entries 1-8 (cycled), sand in 9, foam in 10
  pal_team    32x32 CI4     a shield in team colours, entries 1-3 (swapped)
  pal_fire    32x32 CI8     a plasma over all 256 entries of a periodic fire ramp (cycled)
  fmt_flip    64x32 CI4     a flipbook of 4x2 frames of 16x16: a ball going round, the frame's
                            number as a bar
  fmt_smoke   64x32 I8      a particle sheet of 4x2 frames: a puff growing and fading
  fmt_glow    64x32 I4      a particle sheet of 4x2 frames: a star that turns and pulses
  <each>.mksprite           its sidecar (--format ...)
  fmt_smoke.json, fmt_glow.json   the two sheets (tools/anim_build.py)

Grey images are greyscale PNGs, grey-with-alpha ones colour type 4, indexed
ones palette PNGs whose index order mksprite keeps. The output is the same
every run (no random module).

Usage: python3 tools/gen_texfmt_assets.py [--out assets/bench/formats]
"""
import argparse
import json
import math
import os
import struct
import zlib


def write_png(path, w, h, colour_type, rows, bitdepth=8, palette=None):
    """rows: one bytes object per row, already packed for the colour type."""
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)
    raw = b"".join(b"\x00" + bytes(r) for r in rows)
    out = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, bitdepth, colour_type, 0, 0, 0))
    if palette is not None:
        out += chunk(b"PLTE", b"".join(struct.pack("BBB", *c) for c in palette))
    out += chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(out)


def clamp8(v):
    return max(0, min(255, int(round(v))))


def hsv(h, s, v):
    """h in 0..1, s and v in 0..1 -> (r, g, b) 0..255"""
    i = int(h * 6) % 6
    f = h * 6 - int(h * 6)
    p, q, t = v * (1 - s), v * (1 - f * s), v * (1 - (1 - f) * s)
    r, g, b = [(v, t, p), (q, v, p), (p, v, t), (p, q, v), (t, p, v), (v, p, q)][i]
    return (clamp8(r * 255), clamp8(g * 255), clamp8(b * 255))


def grey(path, w, h, fn):
    write_png(path, w, h, 0, [[clamp8(fn(x, y)) for x in range(w)] for y in range(h)])


def grey_alpha(path, w, h, fn):
    rows = []
    for y in range(h):
        row = []
        for x in range(w):
            g, a = fn(x, y)
            row += [clamp8(g), clamp8(a)]
        rows.append(row)
    write_png(path, w, h, 4, rows)


def rgba(path, w, h, fn):
    rows = []
    for y in range(h):
        row = []
        for x in range(w):
            row += [clamp8(c) for c in fn(x, y)]
        rows.append(row)
    write_png(path, w, h, 6, rows)


def indexed(path, w, h, fn, palette, bits):
    rows = []
    for y in range(h):
        idx = [fn(x, y) for x in range(w)]
        if bits == 4:
            rows.append([(idx[x] << 4) | idx[x + 1] for x in range(0, w, 2)])
        else:
            rows.append(idx)
    write_png(path, w, h, 3, rows, bitdepth=bits, palette=palette)


def radius(x, y, cx, cy):
    return math.hypot(x + 0.5 - cx, y + 0.5 - cy)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--out", default=os.path.join("assets", "bench", "formats"))
    args = ap.parse_args()
    os.makedirs(args.out, exist_ok=True)
    out = lambda name: os.path.join(args.out, name)       # noqa: E731
    sidecars = {}

    # fmt_rgba16: red across, green down, blue the other way, a white border
    def gradient(x, y):
        if x in (0, 31) or y in (0, 31):
            return (255, 255, 255, 255)
        return (x * 8, y * 8, 255 - (x + y) * 4, 255)
    rgba(out("fmt_rgba16.png"), 32, 32, gradient)
    sidecars["fmt_rgba16"] = "--format RGBA16"

    # fmt_ci4: 16 colours in a 4x4 checker of 8x8 cells
    pal16 = [hsv(k / 16.0, 0.75 if k % 2 else 1.0, 1.0 if k < 8 else 0.6) for k in range(16)]
    indexed(out("fmt_ci4.png"), 32, 32, lambda x, y: (y // 8) * 4 + x // 8, pal16, 4)
    sidecars["fmt_ci4"] = "--format CI4"

    # fmt_ci8: 64 hues around the centre in 4 rings of brightness: 256 colours
    pal256 = [hsv((k % 64) / 64.0, 0.9, 1.0 - 0.2 * (k // 64)) for k in range(256)]

    def wheel(x, y):
        ang = math.atan2(y + 0.5 - 16, x + 0.5 - 16) / (2 * math.pi) % 1.0
        ring = min(3, int(radius(x, y, 16, 16) / 5.0))
        return ring * 64 + int(ang * 64) % 64
    indexed(out("fmt_ci8.png"), 32, 32, wheel, pal256, 8)
    sidecars["fmt_ci8"] = "--format CI8"

    # fmt_i4: rings; fmt_i8: a glow
    grey(out("fmt_i4.png"), 32, 32, lambda x, y: 127.5 + 127.5 * math.cos(radius(x, y, 16, 16) * 0.9))
    grey(out("fmt_i8.png"), 32, 32, lambda x, y: 255 * max(0.0, 1.0 - radius(x, y, 16, 16) / 16.0) ** 1.5)
    sidecars["fmt_i4"] = "--format I4"
    sidecars["fmt_i8"] = "--format I8"

    # fmt_ia4: a five-pointed star, shaded, cut out
    def star(x, y):
        dx, dy = x + 0.5 - 16, y + 0.5 - 16
        r = math.hypot(dx, dy)
        a = math.atan2(dy, dx)
        edge = 7 + 7 * (0.5 + 0.5 * math.cos(5 * a))
        inside = r <= edge
        return (255 - r * 6, 255 if inside else 0)
    grey_alpha(out("fmt_ia4.png"), 32, 32, star)
    sidecars["fmt_ia4"] = "--format IA4"

    # fmt_ia8: a soft puff, lighter in the middle
    grey_alpha(out("fmt_ia8.png"), 32, 32,
               lambda x, y: (180 + 75 * max(0.0, 1 - radius(x, y, 16, 16) / 16),
                             255 * max(0.0, 1 - radius(x, y, 16, 16) / 15) ** 0.8))
    sidecars["fmt_ia8"] = "--format IA8"

    # fmt_ia16: a light shaft: bright stripes, alpha fading downwards
    grey_alpha(out("fmt_ia16.png"), 32, 32,
               lambda x, y: (200 + 55 * math.cos(x * 0.6), 255 * (1 - y / 31.0) * (0.6 + 0.4 * math.cos(x * 0.3))))
    sidecars["fmt_ia16"] = "--format IA16"

    # fmt_rgba32: a colour ring, alpha smooth inside and out
    def ring(size):
        c = size / 2.0

        def fn(x, y):
            r = radius(x, y, c, c) / c
            ang = math.atan2(y + 0.5 - c, x + 0.5 - c) / (2 * math.pi) % 1.0
            col = hsv(ang, 0.8, 1.0)
            a = 255 * max(0.0, 1 - abs(r - 0.6) / 0.4)
            return (col[0], col[1], col[2], a)
        return fn
    rgba(out("fmt_rgba32.png"), 32, 32, ring(32))
    rgba(out("fmt_rgba32s.png"), 16, 16, ring(16))
    sidecars["fmt_rgba32"] = "--format RGBA32"
    sidecars["fmt_rgba32s"] = "--format RGBA32"

    # pal_water: 8 blues in 1-8 along diagonal waves (the cycle's range), a
    # sand border in 9, foam crests in 10; 0 unused
    blues = [hsv(0.58, 0.85 - 0.06 * k, 0.35 + 0.08 * k) for k in range(8)]
    water_pal = [(0, 0, 40)] + blues + [(200, 180, 120), (230, 240, 255)] + [(0, 0, 0)] * 5

    def water(x, y):
        if x in (0, 31) or y in (0, 31):
            return 9
        band = (x + y + int(round(2 * math.sin(y / 4.0)))) // 4 % 8
        if band == 7 and (x * 7 + y * 3) % 5 == 0:
            return 10
        return 1 + band
    indexed(out("pal_water.png"), 32, 32, water, water_pal, 4)
    sidecars["pal_water"] = "--format CI4"

    # pal_team: a shield on stone; 1-3 the team's dark, mid and light red,
    # 4 the outline, 5 gold rivets, 0 the stone
    team_pal = [(110, 110, 120), (120, 20, 20), (200, 40, 40), (255, 140, 120), (20, 20, 20), (240, 200, 60)] + \
               [(0, 0, 0)] * 10

    def shield(x, y):
        dx = abs(x + 0.5 - 16)
        top, bottom = 4, 28
        half = 11 if y < 18 else 11 * max(0.0, (bottom - y) / (bottom - 18.0))
        if y < top or y > bottom or dx > half + 1:
            return 0
        if dx > half - 1 or y == top:
            return 4
        if (x, y) in ((8, 6), (23, 6), (16, 26)):
            return 5
        if abs(x - 15.5) < 2.5 or abs(y - 13.5) < 2:
            return 3                      # the cross
        return 1 if (x + y) % 6 < 3 else 2
    indexed(out("pal_team.png"), 32, 32, shield, team_pal, 4)
    sidecars["pal_team"] = "--format CI4"

    # pal_fire: a plasma over all 256 entries of a fire ramp that runs up and
    # down twice, so a rotation of the palette flows without a seam
    fire_pal = []
    for k in range(256):
        t = 0.5 - 0.5 * math.cos(2 * math.pi * k / 128.0)
        fire_pal.append((clamp8(255 * min(1.0, t * 1.6)), clamp8(255 * max(0.0, t * 1.6 - 0.5)),
                         clamp8(255 * max(0.0, t * 2.0 - 1.4))))

    def plasma(x, y):
        v = (math.sin(x / 4.0) + math.sin(y / 5.0) + math.sin((x + y) / 6.0) +
             math.sin(math.hypot(x - 16, y - 16) / 3.0))
        return min(255, int((v + 4) / 8 * 256))
    pixels = [[plasma(x, y) for x in range(32)] for y in range(32)]
    pixels[0][0] = 255                    # every entry counts: the texels name the last one
    indexed(out("pal_fire.png"), 32, 32, lambda x, y: pixels[y][x], fire_pal, 8)
    sidecars["pal_fire"] = "--format CI8"

    # fmt_flip: 8 frames of 16x16; in frame k a ball at k * 45 degrees round
    # the centre and a bar k + 1 texels long along the bottom
    flip_pal = [(30, 30, 60), (90, 90, 140), (255, 220, 40), (255, 255, 255)] + [(0, 0, 0)] * 12

    def flip(x, y):
        k = (y // 16) * 4 + x // 16
        fx, fy = x % 16, y % 16
        if fx == 0 or fy == 0 or fx == 15 or fy == 15:
            return 1
        bx = 7.5 + 4.5 * math.cos(k * math.pi / 4)
        by = 7.0 - 4.5 * math.sin(k * math.pi / 4)
        if math.hypot(fx - bx, fy - by) < 2.2:
            return 2
        if fy == 13 and 2 <= fx < 3 + k:
            return 3
        return 0
    indexed(out("fmt_flip.png"), 64, 32, flip, flip_pal, 4)
    sidecars["fmt_flip"] = "--format CI4"

    # Particle sheets: fmt_smoke (I8: the intensity is the alpha, so the dark
    # edge is transparent) and fmt_glow (I4)
    def smoke(x, y):
        k = (y // 16) * 4 + x // 16
        r = radius(x % 16, y % 16, 8, 8)
        size = 3.0 + 0.6 * k
        return 255 * (1.0 - 0.09 * k) * max(0.0, 1 - r / size) ** 1.2
    grey(out("fmt_smoke.png"), 64, 32, smoke)
    sidecars["fmt_smoke"] = "--format I8"

    def glow(x, y):
        k = (y // 16) * 4 + x // 16
        dx, dy = x % 16 + 0.5 - 8, y % 16 + 0.5 - 8
        r = math.hypot(dx, dy)
        a = math.atan2(dy, dx) + k * math.pi / 16
        arms = max(0.0, math.cos(4 * a)) ** 6 * max(0.0, 1 - r / 7.5)
        core = max(0.0, 1 - r / (2.0 + 0.4 * (k % 4)))
        return 255 * min(1.0, core + arms)
    grey(out("fmt_glow.png"), 64, 32, glow)
    sidecars["fmt_glow"] = "--format I4"

    for name, flags in sidecars.items():
        with open(out(name + ".mksprite"), "w", newline="\n") as f:
            f.write(flags + "\n")
    for name, clip in (("fmt_smoke", "puff"), ("fmt_glow", "pulse")):
        doc = {"format": "n64anim", "version": 1, "name": name,
               "source": {"generator": "tools/gen_texfmt_assets.py"},
               "image": name, "frame_size": [16, 16],
               "clips": [{"name": clip, "mode": "loop", "range": [0, 7], "fps": 8}]}
        with open(out(name + ".json"), "w", newline="\n") as f:
            json.dump(doc, f, indent=2)
            f.write("\n")
    print("{} images, {} sheets in {}".format(len(sidecars), 2, args.out))


if __name__ == "__main__":
    main()

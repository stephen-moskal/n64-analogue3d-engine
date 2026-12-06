"""The shrine valley's effect images (src/scenes/valley_fx.c; docs/SHOWCASE2.md):
the sky panorama, and the flames' and fireflies' sprite sheets.

The panorama: distant dusk ridges round the horizon. Writes
assets/valley_sky.png (1280 x 64, 16 colours, CI4) and its sidecar
assets/valley_sky.mksprite, under the contract of docs/SKY.md ("Panorama
contract"): entry 0 transparent, entry 1 the haze (the sky's horizon colour
at run time), the horizon at row 56 with rows 57-63 all haze, the scenery a
clean silhouette standing on the horizon, column 1279 continuing into column 0.
Three ranges behind one another, lighter and hazier the farther they are,
the nearest with a fringe of pines; their crests lit warm on the side that
faces the low sun (the sun the valley's light was baked with, valley_art.py's
SUN_DIR), and a few long clouds lit from below near it. Painted for the
valley's dusk: valley_scene.c draws it under the valley's lifted light, so
the band shows these colours, faded toward the horizon colour by the fog.

The flame: assets/valley_flame.png is the engine demo's flame16 sheet with
its transparent entry coloured like the sprite's edge. A bilinear filter
blends each edge texel with its transparent neighbours (docs/SPRITE_ANIM.md,
"Limits of the drawing"): with the black of the original a flame drawn over
the lantern's lit paper had a dark outline.

The fireflies: assets/valley_fly.png, a soft dot that brightens and fades
over eight 16 x 16 frames (64 x 32, I4 by its sidecar: 1 KB, TMEM whole, no
palette). An I texel is its own alpha, so the dot's edge fades out in colour
and coverage together (a colour-indexed sheet has one bit of alpha per
entry: no soft edge); the particle's colour tints it. Until the console's
pictures of 2026-12-06 it was the demo's sparkle16 star, which near the eye
read as a large four-point star. The clips are assets/anim/valley_flame.json
and valley_fly.json.

Plain Python, no Blender: every shape of the panorama is a sum of whole
periods over the 1280 columns (seamless), every random choice from a fixed
seed (the same files every run).

    python3 assets/blender/valley_fx_assets.py            # writes the PNGs and their sidecars
    python3 assets/blender/valley_fx_assets.py --check    # checks the panorama against the contract
"""

import argparse
import math
import os
import random
import struct
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ASSETS = os.path.normpath(os.path.join(HERE, ".."))
OUT = os.path.join(ASSETS, "valley_sky.png")

W, H = 1280, 64
HORIZON = 56                     # the last row of scenery; 57..63 are haze
# Where the sun stands in the band: the screen's centre column shows texel
# yaw / 2pi * 1280, yaw 0 looking up the valley (the engine's -Z, Blender's +Y),
# increasing to the right. valley_art.py's SUN_DIR, toward the sun, is
# (-0.70, -0.32) in Blender's x, y: atan2(-0.70, -0.32) = -114.6 degrees
SUN_COL = round((-114.6 % 360.0) / 360.0 * W)          # 873

TRANSPARENT, HAZE = 0, 1
# Entries 2-15: three ranges (body, the crest's lit rim, the shaded flank),
# the pines, four cloud tones. Dusk colours, before the run time's haze
PALETTE = [
    (0, 0, 0),          # 0 transparent
    (64, 48, 96),       # 1 haze: replaced by the horizon colour at run time
    (112, 98, 142),     # 2 far: body
    (170, 128, 150),    # 3 far: lit crest
    (94, 82, 126),      # 4 far: shaded flank
    (80, 68, 112),      # 5 middle: body
    (132, 96, 124),     # 6 middle: lit crest
    (66, 56, 96),       # 7 middle: shaded flank
    (48, 42, 76),       # 8 near: body
    (84, 60, 88),       # 9 near: lit crest
    (40, 34, 64),       # 10 near: shaded flank
    (34, 30, 56),       # 11 pines
    (236, 168, 148),    # 12 cloud: lit from below, near the sun
    (196, 132, 140),    # 13 cloud: warm
    (130, 110, 156),    # 14 cloud: cool
    (96, 84, 128),      # 15 cloud: dark
]
FAR, MID, NEAR = (2, 3, 4), (5, 6, 7), (8, 9, 10)
PINE = 11


def wave(x, terms, seed):
    """A seamless profile: whole periods over W, phases from the seed."""
    rnd = random.Random(seed)
    v = 0.0
    for cycles, amp in terms:
        v += amp * math.sin(2.0 * math.pi * cycles * x / W + rnd.uniform(0.0, 2.0 * math.pi))
    return v


def wrap_delta(a, b):
    """b - a the short way round the band, in columns (-W/2 .. W/2)."""
    d = (b - a) % W
    return d - W if d > W // 2 else d


def sun_light(x):
    """1 at the sun's column, 0 from a third of the round away."""
    d = abs(wrap_delta(SUN_COL, x))
    return max(0.0, 1.0 - d / (W / 3.0))


def ridge(px, base, terms, seed, shades, lit_rows):
    """A range: its crest's height in rows above the horizon per column, then
    each column filled from the crest down to the horizon. The crest is lit
    where its slope faces the sun and the sun is near; the flank that faces
    away is shaded."""
    body, lit, shade = shades
    tops = [base + wave(x, terms, seed) for x in range(W)]
    for x in range(W):
        top = max(1, int(round(tops[x])))
        slope = tops[(x + 1) % W] - tops[(x - 1) % W]           # rising to the right: > 0
        toward_sun = 1.0 if wrap_delta(x, SUN_COL) > 0 else -1.0  # the sun to the right: +1
        faces_sun = -slope * toward_sun > 0.15                  # the flank that falls toward the sun
        glow = sun_light(x)
        for r in range(top):
            row = HORIZON - r
            if row < 0:
                break
            c = body
            depth = top - 1 - r                                 # rows below the crest
            if faces_sun and glow > 0.25 and depth < lit_rows:
                c = lit
            elif not faces_sun and abs(slope) > 0.15 and depth < 2 + int(glow * 3):
                c = shade
            px[row][x] = c
    return tops


def pines(px, tops, seed, every, shade):
    """A fringe of pines on a range's crest: narrow triangles, 3 to 6 rows,
    in groves (a few stretches bare)."""
    rnd = random.Random(seed)
    x = 0
    while x < W:
        grove = wave(x, [(3, 1.0), (7, 0.6)], seed + 1) > -0.3
        if grove:
            h = rnd.randint(3, 6)
            base = int(round(tops[x]))
            for r in range(h):
                half = (h - 1 - r) * 0.45
                for dx in range(-int(half), int(half) + 1):
                    row = HORIZON - base - r + 1
                    if 0 <= row <= HORIZON:
                        px[row][(x + dx) % W] = shade
        x += every + rnd.randint(0, every)


def clouds(px, seed):
    """Long thin clouds high in the band, lit from below near the sun."""
    rnd = random.Random(seed)
    for _ in range(9):
        cx = rnd.randrange(W)
        row = rnd.randint(7, 22)
        length = rnd.randint(70, 190)
        thick = rnd.randint(1, 3)
        for dx in range(-length // 2, length // 2):
            x = (cx + dx) % W
            t = abs(dx) / (length / 2.0)
            rows = max(1, int(round(thick * (1.0 - t * t))) + (1 if wave(x, [(37, 1.0)], seed + 2) > 0.7 else 0))
            if t > 0.92 and rnd.random() < 0.5:
                continue                                        # ragged ends
            glow = sun_light(x)
            for k in range(rows):
                r = row + k
                if not 0 <= r < HORIZON - 30:
                    continue
                under = k == rows - 1                           # the bottom row faces the low sun
                if glow > 0.55:
                    c = 12 if under else 13
                elif glow > 0.2:
                    c = 13 if under else 14
                else:
                    c = 14 if under else 15
                px[r][x] = c


def build():
    px = [[TRANSPARENT] * W for _ in range(H)]
    clouds(px, 31)
    # Peaks up to about 38 rows (14 degrees): the views down the valley see the
    # whole band over the mouth's rim; up the valley its own ridges hide it
    ridge(px, 21.0, [(2, 6.0), (3, 4.0), (7, 3.0), (13, 1.5), (29, 0.6)], 41, FAR, 2)
    ridge(px, 11.0, [(3, 4.0), (5, 3.0), (11, 1.6), (23, 0.8)], 42, MID, 1)
    near = ridge(px, 4.5, [(4, 2.0), (9, 1.2), (19, 0.6)], 43, NEAR, 1)
    pines(px, near, 44, 3, PINE)
    for r in range(HORIZON + 1, H):
        px[r] = [HAZE] * W
    return px


def png(path, px):
    """A 4-bit indexed PNG with entry 0 transparent (tRNS)."""
    raw = bytearray()
    for row in px:
        raw.append(0)
        for x in range(0, W, 2):
            raw.append((row[x] << 4) | row[x + 1])

    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF)

    data = b"\x89PNG\r\n\x1a\n"
    data += chunk(b"IHDR", struct.pack(">IIBBBBB", W, H, 4, 3, 0, 0, 0))
    data += chunk(b"PLTE", b"".join(bytes(c) for c in PALETTE))
    data += chunk(b"tRNS", bytes([0] + [255] * (len(PALETTE) - 1)))
    data += chunk(b"IDAT", zlib.compress(bytes(raw), 9))
    data += chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(data)


def check(px):
    """The contract of docs/SKY.md, on the pixels."""
    errors = []
    for r in range(HORIZON + 1, H):
        if any(c != HAZE for c in px[r]):
            errors.append("row %d is not all haze" % r)
    for r in range(HORIZON + 1):
        if any(c == HAZE for c in px[r]):
            errors.append("row %d holds the haze entry above the horizon" % r)
    if any(c == TRANSPARENT for c in px[HORIZON]):
        errors.append("the horizon row has a gap")
    for x in range(W):                                          # no sky under scenery in a column
        seen = False
        for r in range(HORIZON + 1):
            c = px[r][x]
            if c in FAR + MID + NEAR + (PINE,):
                seen = True
            elif seen and c == TRANSPARENT:
                errors.append("column %d: a hole under its scenery at row %d" % (x, r))
                break
    used = sorted({c for row in px for c in row})
    if used != list(range(16)):
        errors.append("entries used: %s (all 16 expected)" % used)
    return errors


# The recoloured sheets: (source, copy, the colour the transparent entry
# takes). The flame's edge is its pale body at the sides and its orange tip
SHEETS = [
    ("flame16.png", "valley_flame.png", (255, 196, 90)),
]

# The firefly's dot: each frame's brightness (the clip "blink" plays them over
# a firefly's life), its rim as 3 + 3 x brightness texels from the frame's
# centre (at most 6: the frame's half is 8, and frames are drawn half a texel
# inside), its intensity brightness x (1 - (d / rim)^2): an I4 texel is its
# own alpha, so the colour and the coverage fall off together
FLY_OUT = "valley_fly.png"
FLY_FRAME, FLY_COLS, FLY_ROWS = 16, 4, 2
FLY_GLOW = (0.25, 0.55, 0.85, 1.0, 0.95, 0.75, 0.5, 0.25)


def fly_sheet():
    """The firefly sheet's intensities, 0..255, frames row by row."""
    w, h = FLY_FRAME * FLY_COLS, FLY_FRAME * FLY_ROWS
    px = [[0] * w for _ in range(h)]
    c = (FLY_FRAME - 1) / 2.0
    for k, glow in enumerate(FLY_GLOW):
        ox, oy = (k % FLY_COLS) * FLY_FRAME, (k // FLY_COLS) * FLY_FRAME
        rim = 3.0 + 3.0 * glow
        for y in range(FLY_FRAME):
            for x in range(FLY_FRAME):
                t = max(0.0, 1.0 - (math.hypot(x - c, y - c) / rim) ** 2)
                px[oy + y][ox + x] = round(255 * glow * t)
    return px


def png_grey(path, px):
    """An 8-bit greyscale PNG (colour type 0)."""
    h, w = len(px), len(px[0])
    raw = bytearray()
    for row in px:
        raw.append(0)
        raw += bytes(row)

    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF)

    data = b"\x89PNG\r\n\x1a\n"
    data += chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 0, 0, 0, 0))
    data += chunk(b"IDAT", zlib.compress(bytes(raw), 9))
    data += chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(data)


def png_chunks(data):
    pos, out = 8, []
    while pos < len(data):
        n, kind = struct.unpack(">I4s", data[pos:pos + 8])
        out.append((kind, data[pos + 8:pos + 8 + n]))
        pos += 12 + n
    return out


def recolour_transparent(src, dst, rgb):
    """src's PNG with palette entry 0 (transparent by its tRNS) given `rgb`; every
    other chunk, the pixels included, as it is."""
    with open(src, "rb") as f:
        data = f.read()
    out = data[:8]
    for kind, body in png_chunks(data):
        if kind == b"PLTE":
            body = bytes(rgb) + body[3:]
        elif kind == b"tRNS" and body[:1] != b"\x00":
            raise ValueError("%s: palette entry 0 is not transparent" % src)
        out += struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF)
    with open(dst, "wb") as f:
        f.write(out)


def main():
    ap = argparse.ArgumentParser(prog="valley_fx_assets.py")
    ap.add_argument("--check", action="store_true", help="check the panorama against the contract, write nothing")
    args = ap.parse_args()
    px = build()
    errors = check(px)
    for e in errors:
        print("VALLEY_SKY,error,%s" % e)
    if args.check:
        return 1 if errors else 0
    if errors:
        return 1
    png(OUT, px)
    with open(os.path.join(ASSETS, "valley_sky.mksprite"), "w", newline="\n") as f:
        f.write("--format CI4\n")
    print("VALLEY_SKY,%s,%dx%d,sun_col=%d" % (OUT, W, H, SUN_COL))
    for src, dst, rgb in SHEETS:
        recolour_transparent(os.path.join(ASSETS, src), os.path.join(ASSETS, dst), rgb)
        with open(os.path.join(ASSETS, dst[:-4] + ".mksprite"), "w", newline="\n") as f:
            f.write("--format CI4\n")
        print("VALLEY_SHEET,%s,from=%s,transparent_rgb=%d/%d/%d" % (dst, src, rgb[0], rgb[1], rgb[2]))
    png_grey(os.path.join(ASSETS, FLY_OUT), fly_sheet())
    with open(os.path.join(ASSETS, FLY_OUT[:-4] + ".mksprite"), "w", newline="\n") as f:
        f.write("--format I4\n")
    print("VALLEY_SHEET,%s,dot,frames=%d" % (FLY_OUT, len(FLY_GLOW)))
    return 0


if __name__ == "__main__":
    sys.exit(main())

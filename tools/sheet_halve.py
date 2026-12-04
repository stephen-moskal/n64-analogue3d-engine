#!/usr/bin/env python3
"""Halve a sprite sheet's image: a sheet of 32x32 frames becomes one of 16x16
(Phase 3 S7b, docs/SPRITE_ANIM.md "The sheet image": "Whole in TMEM or a frame at a time").

A 128x64 CI4 sheet (8 frames of 32x32) is 4 KB of texels, twice what TMEM can
hold of a colour-indexed image: billboards draw it a frame at a time, but
particles need a sheet that fits whole (every particle of an emitter draws
from one upload). Halved, it is 64x32: 1 KB, its frames 16x16, which is as
much detail as a particle a few dozen pixels wide shows.

Input and output are indexed PNGs (bit depth 1, 2, 4 or 8, not interlaced).
The output keeps the input's palette and transparency (PLTE, tRNS), so a CI4
sidecar keeps its colours exactly. Each 2x2 block becomes one texel: a
transparent one when three or four of the four are transparent (alpha below
128, as mksprite reads it), else the palette entry nearest to the average of
its opaque texels. Frame borders stay frame borders as long as the frame size
is even, which anim_build.py checks of the halved grid.

It runs once, by hand; the PNG is committed (generators never run in the
build), with a JSON sheet of its own naming it.

Usage (the tools run in the libdragon container):
       libdragon exec python3 tools/sheet_halve.py assets/flame.png assets/flame16.png
       libdragon exec python3 tools/sheet_halve.py --selftest
"""
import argparse
import struct
import sys
import zlib


class SheetError(Exception):
    pass


def chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)


def read_indexed(data, name="image"):
    """(width, height, palette [(r, g, b)], alpha [a per entry], rows of indices)"""
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise SheetError("{}: not a PNG file".format(name))
    chunks, idat, off = {}, b"", 8
    while off + 8 <= len(data):
        n, kind = struct.unpack(">I4s", data[off:off + 8])
        body = data[off + 8:off + 8 + n]
        off += 12 + n
        if kind == b"IDAT":
            idat += body
        elif kind not in chunks:
            chunks[kind] = body
    w, h, bits, colour, _, _, interlace = struct.unpack(">IIBBBBB", chunks[b"IHDR"])
    if colour != 3:
        raise SheetError("{}: not an indexed PNG (colour type {})".format(name, colour))
    if interlace:
        raise SheetError("{}: interlaced".format(name))
    if bits not in (1, 2, 4, 8):
        raise SheetError("{}: bit depth {}".format(name, bits))
    plte = chunks.get(b"PLTE", b"")
    palette = [tuple(plte[i:i + 3]) for i in range(0, len(plte) - 2, 3)]
    trns = chunks.get(b"tRNS", b"")
    alpha = [trns[i] if i < len(trns) else 255 for i in range(len(palette))]
    raw = zlib.decompress(idat)
    stride = (w * bits + 7) // 8
    prev, rows, p = bytearray(stride), [], 0
    for _ in range(h):
        kind, line = raw[p], bytearray(raw[p + 1:p + 1 + stride])
        p += 1 + stride
        if kind > 4:
            raise SheetError("{}: a row with PNG filter type {}".format(name, kind))
        for i in range(stride):
            a = line[i - 1] if i else 0             # palette pixels: one byte per filter unit
            b, c = prev[i], prev[i - 1] if i else 0
            if kind == 1:
                line[i] = (line[i] + a) & 255
            elif kind == 2:
                line[i] = (line[i] + b) & 255
            elif kind == 3:
                line[i] = (line[i] + (a + b) // 2) & 255
            elif kind == 4:
                q = a + b - c
                pa, pb, pc = abs(q - a), abs(q - b), abs(q - c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        mask = (1 << bits) - 1
        rows.append([(line[x * bits // 8] >> (8 - bits - x * bits % 8)) & mask for x in range(w)])
        prev = line
    return w, h, palette, alpha, rows, bits


def write_indexed(w, h, palette, alpha, rows, bits):
    per = 8 // bits
    raw = b""
    for row in rows:
        line = bytearray((w * bits + 7) // 8)
        for x, v in enumerate(row):
            line[x // per] |= v << (8 - bits - (x % per) * bits)
        raw += b"\0" + bytes(line)
    out = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, bits, 3, 0, 0, 0)) +
           chunk(b"PLTE", b"".join(bytes(c) for c in palette)))
    last = max((i for i, a in enumerate(alpha) if a != 255), default=-1)
    if last >= 0:
        out += chunk(b"tRNS", bytes(alpha[:last + 1]))
    return out + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")


def halve(w, h, palette, alpha, rows):
    if w % 2 or h % 2:
        raise SheetError("{}x{}: not even".format(w, h))
    clear = next((i for i, a in enumerate(alpha) if a < 128), None)
    opaque = [i for i, a in enumerate(alpha) if a >= 128]
    out = []
    for y in range(0, h, 2):
        line = []
        for x in range(0, w, 2):
            block = [rows[y][x], rows[y][x + 1], rows[y + 1][x], rows[y + 1][x + 1]]
            solid = [i for i in block if alpha[i] >= 128]
            if len(solid) <= 1 and clear is not None:
                line.append(clear)
                continue
            r = sum(palette[i][0] for i in solid) / len(solid)
            g = sum(palette[i][1] for i in solid) / len(solid)
            b = sum(palette[i][2] for i in solid) / len(solid)
            line.append(min(opaque, key=lambda i: (palette[i][0] - r) ** 2 + (palette[i][1] - g) ** 2 +
                                                  (palette[i][2] - b) ** 2))
        out.append(line)
    return w // 2, h // 2, out


def _filtered_png(w, h, palette, rows, kinds):
    """An 8-bit indexed PNG whose row i is written with PNG filter kinds[i]
    (0 None, 1 Sub, 2 Up, 3 Average, 4 Paeth), as Blender or an image editor
    may write one: read_indexed() must undo every filter"""
    raw, prev = b"", bytes(w)
    for row, kind in zip(rows, kinds):
        cur, out = bytes(row), bytearray()
        for i, x in enumerate(cur):
            a = cur[i - 1] if i else 0
            b, c = prev[i], prev[i - 1] if i else 0
            if kind == 1:
                pred = a
            elif kind == 2:
                pred = b
            elif kind == 3:
                pred = (a + b) // 2
            elif kind == 4:
                q = a + b - c
                pa, pb, pc = abs(q - a), abs(q - b), abs(q - c)
                pred = a if pa <= pb and pa <= pc else b if pb <= pc else c
            else:
                pred = 0
            out.append((x - pred) & 255)
        raw += bytes([kind]) + bytes(out)
        prev = cur
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 3, 0, 0, 0)) +
            chunk(b"PLTE", b"".join(bytes(c) for c in palette)) + chunk(b"tRNS", b"\0") +
            chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def selftest():
    pal = [(0, 0, 0), (255, 0, 0), (0, 0, 255), (128, 0, 128)]
    alpha = [0, 255, 255, 255]
    rows = [[1, 1, 0, 0], [1, 1, 0, 1], [1, 2, 2, 2], [2, 1, 2, 2]]
    png = write_indexed(4, 4, pal, alpha, rows, 4)
    w, h, p2, a2, r2, bits = read_indexed(png, "selftest")
    ok = (w, h, p2, a2, r2, bits) == (4, 4, pal, alpha, rows, 4)
    hw, hh, half = halve(w, h, p2, a2, r2)
    # red block; three clear -> clear; half red half blue -> purple; all blue
    ok &= (hw, hh) == (2, 2) and half == [[1, 0], [3, 2]]
    # Every filter type, rows that make each predictor matter (8-bit indices)
    frows = [[3, 1, 2, 3, 0, 1], [1, 2, 3, 0, 2, 1], [2, 3, 3, 1, 0, 0], [0, 1, 2, 3, 3, 2], [3, 3, 0, 1, 2, 1]]
    fpng = _filtered_png(6, 5, pal, frows, [0, 1, 2, 3, 4])
    fw, fh, _, _, fr, fbits = read_indexed(fpng, "selftest-filtered")
    ok &= (fw, fh, fbits) == (6, 5, 8) and fr == frows
    print("sheet_halve selftest " + ("OK" if ok else "FAILED"))
    return 0 if ok else 1


def main(argv):
    ap = argparse.ArgumentParser(description="halve an indexed sprite sheet's image (32x32 frames -> 16x16)")
    ap.add_argument("src", nargs="?")
    ap.add_argument("dst", nargs="?")
    ap.add_argument("--selftest", action="store_true")
    args = ap.parse_args(argv)
    if args.selftest:
        return selftest()
    if not args.src or not args.dst:
        ap.error("a source and a destination PNG are needed")
    try:
        with open(args.src, "rb") as f:
            w, h, palette, alpha, rows, bits = read_indexed(f.read(), args.src)
        hw, hh, half = halve(w, h, palette, alpha, rows)
    except (OSError, SheetError) as e:
        print("error: {}".format(e), file=sys.stderr)
        return 1
    data = write_indexed(hw, hh, palette, alpha, half, max(bits, 4))
    with open(args.dst, "wb") as f:
        f.write(data)
    print("{} ({}x{}) -> {} ({}x{}, {} bytes)".format(args.src, w, h, args.dst, hw, hh, len(data)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))

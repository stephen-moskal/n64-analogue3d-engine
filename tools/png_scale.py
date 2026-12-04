#!/usr/bin/env python3
"""Enlarge a PNG by a whole factor with nearest-neighbour sampling.

The console's pictures (tools/a3d_shots.ps1) are the 320x240 framebuffer. On a
modern display that is a thumbnail, and a browser that enlarges it smooths the
pixels away. This writes every source pixel as an N x N block, so a README
picture is large and still exactly what the hardware drew.

    python3 tools/png_scale.py in.png out.png            # 3x (320x240 -> 960x720)
    python3 tools/png_scale.py in.png out.png --scale 4
    python3 tools/png_scale.py --selftest

Standard library only (it runs in the build container: `libdragon exec python3
tools/png_scale.py ...`). Reads 8-bit greyscale, RGB and RGBA PNGs without
interlacing, which is what the capture tools write; writes RGB or RGBA.
"""
import argparse
import struct
import sys
import zlib

SIGNATURE = b"\x89PNG\r\n\x1a\n"
CHANNELS = {0: 1, 2: 3, 6: 4}       # colour type -> bytes per pixel at 8 bits


def read_png(data):
    """-> (width, height, channels, rows) with rows as a list of bytes objects."""
    if data[:8] != SIGNATURE:
        raise ValueError("not a PNG file")
    pos, idat, head = 8, [], None
    while pos < len(data):
        (length,), kind = struct.unpack(">I", data[pos:pos + 4]), data[pos + 4:pos + 8]
        body = data[pos + 8:pos + 8 + length]
        if kind == b"IHDR":
            head = struct.unpack(">IIBBBBB", body)
        elif kind == b"IDAT":
            idat.append(body)
        elif kind == b"IEND":
            break
        pos += 12 + length
    if head is None:
        raise ValueError("no IHDR chunk")
    width, height, depth, ctype, _comp, _filt, interlace = head
    if depth != 8 or ctype not in CHANNELS or interlace:
        raise ValueError(f"unsupported PNG (bit depth {depth}, colour type {ctype}, interlace {interlace}): "
                         "8-bit greyscale, RGB or RGBA without interlacing is read")
    bpp = CHANNELS[ctype]
    stride = width * bpp
    raw = zlib.decompress(b"".join(idat))
    if len(raw) != height * (stride + 1):
        raise ValueError("image data has the wrong length")
    rows, prev = [], bytearray(stride)
    for y in range(height):
        ftype = raw[y * (stride + 1)]
        line = bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        if ftype == 1:
            for x in range(bpp, stride):
                line[x] = (line[x] + line[x - bpp]) & 255
        elif ftype == 2:
            for x in range(stride):
                line[x] = (line[x] + prev[x]) & 255
        elif ftype == 3:
            for x in range(stride):
                left = line[x - bpp] if x >= bpp else 0
                line[x] = (line[x] + ((left + prev[x]) >> 1)) & 255
        elif ftype == 4:
            for x in range(stride):
                a = line[x - bpp] if x >= bpp else 0
                b = prev[x]
                c = prev[x - bpp] if x >= bpp else 0
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[x] = (line[x] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        elif ftype != 0:
            raise ValueError(f"unknown filter type {ftype} in row {y}")
        rows.append(bytes(line))
        prev = line
    return width, height, bpp, rows


def write_png(width, height, bpp, rows):
    """Rows of RGB (bpp 3) or RGBA (bpp 4) bytes -> PNG file bytes."""
    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF)
    raw = b"".join(b"\x00" + row for row in rows)
    return (SIGNATURE + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2 if bpp == 3 else 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def scale(width, height, bpp, rows, factor):
    """Every pixel becomes a factor x factor block. Greyscale is written as RGB."""
    out = []
    for row in rows:
        if bpp == 1:
            wide = b"".join(bytes([v]) * (3 * factor) for v in row)
        else:
            wide = b"".join(row[x:x + bpp] * factor for x in range(0, len(row), bpp))
        out.extend([wide] * factor)
    return width * factor, height * factor, (3 if bpp == 1 else bpp), out


def selftest():
    ok = True
    # 3x2 RGB picture, each row with another filter type on the way in
    pixels = [bytes([10, 20, 30, 40, 50, 60, 70, 80, 90]), bytes([1, 2, 3, 250, 251, 252, 9, 8, 7])]
    w, h, bpp = 3, 2, 3
    stride = w * bpp

    def filtered(ftype):
        raw, prev = b"", bytes(stride)
        for row in pixels:
            line = bytearray(stride)
            for x in range(stride):
                a = row[x - bpp] if x >= bpp else 0
                b = prev[x]
                c = prev[x - bpp] if x >= bpp else 0
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                pred = [0, a, b, (a + b) >> 1, a if pa <= pb and pa <= pc else b if pb <= pc else c][ftype]
                line[x] = (row[x] - pred) & 255
            raw += bytes([ftype]) + bytes(line)
            prev = row
        def chunk(kind, body):
            return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF)
        return (SIGNATURE + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))

    for ftype in range(5):
        got = read_png(filtered(ftype))
        if got != (w, h, bpp, pixels):
            print(f"selftest FAIL: filter type {ftype} decodes wrongly")
            ok = False
    sw, sh, sbpp, srows = scale(w, h, bpp, pixels, 3)
    if (sw, sh, sbpp, len(srows)) != (9, 6, 3, 6):
        print("selftest FAIL: scaled size")
        ok = False
    for y in range(sh):
        for x in range(sw):
            if srows[y][x * 3:x * 3 + 3] != pixels[y // 3][(x // 3) * 3:(x // 3) * 3 + 3]:
                print(f"selftest FAIL: pixel {x},{y} is not its source pixel")
                ok = False
    if read_png(write_png(sw, sh, sbpp, srows)) != (sw, sh, sbpp, srows):
        print("selftest FAIL: a written file does not read back")
        ok = False
    grey = scale(2, 1, 1, [bytes([5, 200])], 2)
    if grey != (4, 2, 3, [bytes([5] * 6 + [200] * 6)] * 2):
        print("selftest FAIL: greyscale to RGB")
        ok = False
    try:
        read_png(b"not a png")
        print("selftest FAIL: a file that is not a PNG was accepted")
        ok = False
    except ValueError:
        pass
    print("png_scale selftest OK" if ok else "png_scale selftest FAILED")
    return 0 if ok else 1


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("src", nargs="?")
    ap.add_argument("dst", nargs="?")
    ap.add_argument("--scale", type=int, default=3, help="whole factor, 1 to 8 (default 3)")
    ap.add_argument("--selftest", action="store_true")
    args = ap.parse_args()
    if args.selftest:
        return selftest()
    if not args.src or not args.dst:
        ap.error("a source and a destination file are needed")
    if not 1 <= args.scale <= 8:
        ap.error("--scale takes 1 to 8")
    try:
        with open(args.src, "rb") as f:
            width, height, bpp, rows = read_png(f.read())
    except (OSError, ValueError, zlib.error) as e:
        print(f"png_scale: {args.src}: {e}", file=sys.stderr)
        return 1
    width, height, bpp, rows = scale(width, height, bpp, rows, args.scale)
    with open(args.dst, "wb") as f:
        f.write(write_png(width, height, bpp, rows))
    print(f"{args.dst}: {width}x{height}")
    return 0


if __name__ == "__main__":
    sys.exit(main())

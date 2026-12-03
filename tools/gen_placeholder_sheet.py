#!/usr/bin/env python3
"""Generate the placeholder sprite sheet for the animated sprites (Phase 3 S7a).

Writes assets/flipbook.png: 8 frames of 32x32 in a 4 x 2 grid (frame 0 top
left, row by row), a 4-bit palette PNG of 16 colours whose entry 0 is
transparent, as the CI4 sidecar assets/flipbook.mksprite expects. Frame k is
a rounded tile in its own colour with the digit k on it and k + 1 of the 8
cells along its bottom filled, so the frame shown, its order and a skipped
frame are visible at a glance, and its transparent corners show the cut-out.

It runs once, by hand; the PNG is committed (generators never run in the
build). The host tests and Bench = Anim depend on this sheet, not on the
Blender ones, so that new content never breaks them: change it only with them.

Usage: python3 tools/gen_placeholder_sheet.py [--out assets/flipbook.png]
"""
import argparse
import os
import struct
import zlib

FRAME = 32
COLUMNS, ROWS = 4, 2

# Palette: 0 transparent, 1 outline, 2 digit and filled cells, 3-10 one
# colour per frame, 11 empty cells, 12-15 unused
PALETTE = [
    (0, 0, 0), (16, 16, 16), (255, 255, 255),
    (220, 60, 60), (230, 140, 40), (220, 200, 40), (70, 180, 70),
    (50, 170, 190), (60, 100, 220), (140, 80, 200), (210, 70, 160),
    (70, 70, 70), (0, 0, 0), (0, 0, 0), (0, 0, 0), (0, 0, 0),
]
TRANSPARENT, OUTLINE, WHITE, FIRST_COLOUR, EMPTY = 0, 1, 2, 3, 11

DIGITS = {      # 5 x 7
    0: [".###.", "#...#", "#..##", "#.#.#", "##..#", "#...#", ".###."],
    1: ["..#..", ".##..", "..#..", "..#..", "..#..", "..#..", ".###."],
    2: [".###.", "#...#", "....#", "...#.", "..#..", ".#...", "#####"],
    3: ["#####", "...#.", "..#..", "...#.", "....#", "#...#", ".###."],
    4: ["...#.", "..##.", ".#.#.", "#..#.", "#####", "...#.", "...#."],
    5: ["#####", "#....", "####.", "....#", "....#", "#...#", ".###."],
    6: ["..##.", ".#...", "#....", "####.", "#...#", "#...#", ".###."],
    7: ["#####", "....#", "...#.", "..#..", ".#...", ".#...", ".#..."],
}
SCALE = 3                       # the digit: 15 x 21 texels
DIGIT_X, DIGIT_Y = 9, 3
CELL_X, CELL_Y, CELL_W, CELL_H = 4, 26, 3, 3


def inside_tile(x, y, r=5):
    """The rounded square covering texels 1..30: its corners are transparent."""
    lo, hi = 1, FRAME - 2
    if not (lo <= x <= hi and lo <= y <= hi):
        return False
    cx = min(max(x, lo + r), hi - r)
    cy = min(max(y, lo + r), hi - r)
    return (x - cx) ** 2 + (y - cy) ** 2 <= r * r


def frame_pixels(k):
    px = [[TRANSPARENT] * FRAME for _ in range(FRAME)]
    for y in range(FRAME):
        for x in range(FRAME):
            if inside_tile(x, y):
                edge = not all(inside_tile(x + dx, y + dy) for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)))
                px[y][x] = OUTLINE if edge else FIRST_COLOUR + k
    for row, bits in enumerate(DIGITS[k]):
        for col, b in enumerate(bits):
            if b == "#":
                for dy in range(SCALE):
                    for dx in range(SCALE):
                        px[DIGIT_Y + row * SCALE + dy][DIGIT_X + col * SCALE + dx] = WHITE
    for cell in range(8):
        for dy in range(CELL_H):
            for dx in range(CELL_W - 1):    # a one-texel gap between cells
                px[CELL_Y + dy][CELL_X + cell * CELL_W + dx] = WHITE if cell <= k else EMPTY
    return px


def chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)


def sheet_png():
    w, h = FRAME * COLUMNS, FRAME * ROWS
    image = [[0] * w for _ in range(h)]
    for k in range(COLUMNS * ROWS):
        ox, oy = k % COLUMNS * FRAME, k // COLUMNS * FRAME
        for y, row in enumerate(frame_pixels(k)):
            image[oy + y][ox:ox + FRAME] = row
    raw = b"".join(b"\0" + bytes((row[x] << 4) | row[x + 1] for x in range(0, w, 2)) for row in image)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 4, 3, 0, 0, 0)) +
            chunk(b"PLTE", b"".join(bytes(c) for c in PALETTE)) + chunk(b"tRNS", b"\0") +
            chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def main():
    base = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    parser = argparse.ArgumentParser(description="the placeholder sprite sheet (assets/flipbook.png)")
    parser.add_argument("--out", default=os.path.join(base, "assets", "flipbook.png"))
    args = parser.parse_args()
    data = sheet_png()
    with open(args.out, "wb") as f:
        f.write(data)
    print("Generated {} ({} bytes, {}x{}, {} frames of {}x{})".format(
        args.out, len(data), FRAME * COLUMNS, FRAME * ROWS, COLUMNS * ROWS, FRAME, FRAME))


if __name__ == "__main__":
    main()

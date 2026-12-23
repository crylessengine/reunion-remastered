#!/usr/bin/env python3
"""Draws the PS Vita bubble's pictures: icon0.png, bg.png and startup.png.

    tools/vita/livearea.py OUT_DIR [PICTURE.bmp]

The art is the script's own (stars, a planet, the name), as the repository has
nothing of the original's. With a picture (24 or 32-bit BMP) the icon and the
start button show its middle instead, for a build of one's own.

The Vita installs only PNGs with a palette (8 bits, no alpha).
"""
import math
import os
import random
import struct
import sys
import zlib

FONT = {
    'R': '1111010001111101010010010', 'E': '1111110000111101000011111',
    'U': '1000110001100011000101110', 'N': '1000111001101011001110001',
    'I': '1111100100001000010011111', 'O': '0111010001100011000101110',
}


def write_png(path, w, h, rgb):
    counts = {}
    for c in rgb:
        counts[c] = counts.get(c, 0) + 1
    if len(counts) > 256:  # coarser colours until they fit
        for bits in (3, 4, 5, 6):
            half = 1 << (bits - 1)
            snap = lambda v: min(255, (v >> bits << bits) + half)
            rgb = [tuple(snap(v) for v in c) for c in rgb]
            if len(set(rgb)) <= 256:
                break
    palette = sorted(set(rgb))
    assert len(palette) <= 256, len(palette)
    index = {c: i for i, c in enumerate(palette)}
    rows = b''.join(b'\0' + bytes(index[c] for c in rgb[y * w:(y + 1) * w]) for y in range(h))

    def chunk(kind, data):
        return (struct.pack('>I', len(data)) + kind + data
                + struct.pack('>I', zlib.crc32(kind + data)))

    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 3, 0, 0, 0))
                + chunk(b'PLTE', b''.join(bytes(c) for c in palette))
                + chunk(b'IDAT', zlib.compress(rows, 9)) + chunk(b'IEND', b''))


def space(w, h, cx, cy, radius, scale, text_y):
    random.seed(w * h)
    px = [(4, 6, 14)] * (w * h)
    for _ in range(w * h // 700):
        v = random.choice((70, 110, 170, 230))
        px[random.randrange(w * h)] = (v, v, min(255, v + 20))
    for y in range(max(0, int(cy - radius)), min(h, int(cy + radius) + 1)):
        for x in range(max(0, int(cx - radius)), min(w, int(cx + radius) + 1)):
            dx, dy = (x - cx) / radius, (y - cy) / radius
            d = dx * dx + dy * dy
            if d > 1:
                continue
            light = max(0.0, -0.55 * dx - 0.5 * dy + 0.67 * math.sqrt(1 - d))
            band = 0.85 + 0.15 * math.sin(9 * dy + 2 * math.sin(3 * dx))
            level = int(light * band * 11 + ((x ^ y) & 1) * 0.5) / 11
            px[y * w + x] = (int(14 + 60 * level), int(20 + 165 * level), int(26 + 170 * level))
    word = 'REUNION'
    left = (w - (len(word) * 6 - 1) * scale) // 2
    for shift, color in ((max(1, scale // 3), (10, 40, 44)), (0, (232, 208, 56))):
        for n, letter in enumerate(word):
            for i, bit in enumerate(FONT[letter]):
                if bit == '0':
                    continue
                for y in range(scale):
                    for x in range(scale):
                        px[(text_y + i // 5 * scale + y + shift) * w
                           + left + (n * 6 + i % 5) * scale + x + shift] = color
    return px


def read_bmp(path):
    data = open(path, 'rb').read()
    start, = struct.unpack_from('<I', data, 10)
    w, h = struct.unpack_from('<ii', data, 18)
    bits, = struct.unpack_from('<H', data, 28)
    assert data[:2] == b'BM' and bits in (24, 32), 'needs a 24 or 32-bit BMP'
    n, line = bits // 8, (w * bits + 31) // 32 * 4
    rows = []
    for y in range(abs(h)):
        at = start + y * line
        rows.append([(data[at + x * n + 2], data[at + x * n + 1], data[at + x * n]) for x in range(w)])
    return rows if h < 0 else rows[::-1]


def middle(rows, w, h):
    """The picture's middle at w x h, each pixel the mean of those it covers."""
    ph, pw = len(rows), len(rows[0])
    k = min(pw / w, ph / h)
    x0, y0 = (pw - w * k) / 2, (ph - h * k) / 2
    out = []
    for y in range(h):
        ya, yb = int(y0 + y * k), max(int(y0 + y * k) + 1, int(y0 + (y + 1) * k))
        for x in range(w):
            xa, xb = int(x0 + x * k), max(int(x0 + x * k) + 1, int(x0 + (x + 1) * k))
            cells = [rows[j][i] for j in range(ya, min(yb, ph)) for i in range(xa, min(xb, pw))]
            out.append(tuple(sum(c[i] for c in cells) // len(cells) for i in range(3)))
    return out


def main():
    out = sys.argv[1]
    contents = os.path.join(out, 'livearea', 'contents')
    os.makedirs(contents, exist_ok=True)
    picture = read_bmp(sys.argv[2]) if len(sys.argv) > 2 else None
    write_png(os.path.join(out, 'icon0.png'), 128, 128,
              middle(picture, 128, 128) if picture else space(128, 128, 64, 78, 40, 2, 12))
    write_png(os.path.join(contents, 'startup.png'), 280, 158,
              middle(picture, 280, 158) if picture else space(280, 158, 140, 200, 110, 5, 28))
    write_png(os.path.join(contents, 'bg.png'), 840, 500, space(840, 500, 610, 420, 260, 12, 60))


main()

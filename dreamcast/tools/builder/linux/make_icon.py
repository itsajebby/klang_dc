#!/usr/bin/env python3
"""KLANG!'s AppImage icon (phase APPIMG): a 256 x 256 PNG drawn here, no image file: the orange orb and two crossed katanas, the window's mark. Pure Python.

    make_icon.py OUT.png"""

import math
import struct
import sys
import zlib

SIZE = 256


def mix(a, b, t):
    return tuple(a[i] * (1 - t) + b[i] * t for i in range(3))


def pixel(x, y):
    dx, dy = (x + 0.5 - SIZE / 2) / (SIZE / 2), (y + 0.5 - SIZE / 2) / (SIZE / 2)
    r = math.hypot(dx, dy)
    if r > 0.94:
        return (0, 0, 0, 0)
    edge = max(0.0, min(1.0, (0.94 - r) * 40))
    # the orb: a lit centre, the deep orange rim, a highlight up and to the left
    lit = max(0.0, 1 - math.hypot(dx + 0.25, dy + 0.35) / 0.9)
    colour = mix((0.80, 0.22, 0.06), (1.0, 0.82, 0.52), lit ** 1.3)
    shine = max(0.0, 1 - math.hypot((dx + 0.32) / 0.5, (dy + 0.55) / 0.22))
    colour = mix(colour, (1.0, 1.0, 1.0), 0.65 * shine)
    # two katanas: blades along the diagonals, a guard near the upper end
    for sign in (1, -1):
        along = (dx * sign + dy) / math.sqrt(2) if sign == 1 else (-dx + dy) / math.sqrt(2)
        across = (dx - dy) / math.sqrt(2) if sign == 1 else (dx + dy) / math.sqrt(2)
        if abs(along) < 0.62 and abs(across) < 0.045 * (1 - 0.3 * (along + 0.62) / 1.24):
            colour = mix(colour, (0.40, 0.09, 0.03), 0.92)
        if abs(along + 0.5) < 0.04 and abs(across) < 0.12:
            colour = mix(colour, (0.30, 0.06, 0.02), 0.95)
    rim = max(0.0, (r - 0.86) / 0.08)
    colour = mix(colour, (1.0, 0.78, 0.55), 0.5 * min(1.0, rim))
    return tuple(int(round(max(0.0, min(1.0, c)) * 255)) for c in colour) + (int(edge * 255),)


def png(rows):
    raw = b"".join(b"\x00" + bytes(v for p in row for v in p) for row in rows)

    def chunk(kind, data):
        body = kind + data
        return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body) & 0xFFFFFFFF)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", SIZE, SIZE, 8, 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    with open(sys.argv[1], "wb") as out:
        out.write(png([[pixel(x, y) for x in range(SIZE)] for y in range(SIZE)]))

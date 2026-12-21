#!/usr/bin/env python3
"""The disc's cover for GD Menu and openMenu (BUI, the user, 2026-12-17: "the image would be for gdmenu"): the player's own
picture as 0GDTEX.PVR at the disc's root. Python's standard library only (the builder carries no image library).

    gdtex.py PICTURE OUT.PVR [--fit crop|letterbox] [--preview OUT.PNG]

The file, as official discs carry it and GD Menu's users report it (256 x 256 is the size discs use; 128 x 128 hangs GD
Menu on one disc):
  - "GBIX", 8 (the bytes after this field), global index 0 (4 bytes), 4 bytes of 0;
  - "PVRT", the bytes after this field (8 + the pixels), pixel format 0x01 (RGB565), data format 0x01 (square, twiddled),
    two bytes of 0, width 256, height 256 (16 bits each, little-endian);
  - 256 x 256 RGB565 pixels, little-endian, twiddled: the pixel at (x, y) at the index whose bits interleave y's and x's,
    y's lowest bit lowest (KallistiOS's TWIDOUT, kernel/arch/dreamcast/hardware/pvr/pvr_texture.c; the pixels checked
    byte for byte against KallistiOS's pvrtex -f RGB565, BUI's Result). pvrtex's own header (no GBIX, its size field the
    file's) is not used: its README calls its .PVR "incomplete".
The picture is a PNG (8 or 16 bits a channel; grey, RGB, palette, with or without alpha; not interlaced); a JPEG or
another kind is converted to PNG first by the window (macOS: AppKit; Windows: .NET's System.Drawing; elsewhere: ask for a
PNG). Square-cropped about its centre (crop) or fitted whole on black (letterbox), then box-filtered down to 256.
"""

import argparse
import struct
import sys
import zlib
from pathlib import Path

SIZE = 256


class CoverError(Exception):
    pass


# ---------- PNG in

def read_png(path) -> tuple:
    """(width, height, rows): rows of (r, g, b) tuples, 8 bits a channel, alpha composited on black"""
    data = Path(path).read_bytes()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise CoverError(f"{Path(path).name} is not a PNG picture.")
    pos, idat, palette, alpha_table = 8, [], None, None
    width = height = depth = kind = interlace = None
    while pos < len(data):
        length, tag = struct.unpack_from(">I4s", data, pos)
        body = data[pos + 8:pos + 8 + length]
        pos += 12 + length
        if tag == b"IHDR":
            width, height, depth, kind, _, _, interlace = struct.unpack(">IIBBBBB", body)
        elif tag == b"PLTE":
            palette = [tuple(body[i:i + 3]) for i in range(0, len(body), 3)]
        elif tag == b"tRNS":
            alpha_table = body
        elif tag == b"IDAT":
            idat.append(body)
        elif tag == b"IEND":
            break
    if width is None:
        raise CoverError(f"{Path(path).name} is a damaged PNG.")
    if interlace:
        raise CoverError(f"{Path(path).name} is an interlaced PNG: save it again without interlacing.")
    channels = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}.get(kind)
    if channels is None or depth not in (1, 2, 4, 8, 16) or (depth < 8 and kind != 3 and kind != 0):
        raise CoverError(f"{Path(path).name} is a PNG of a kind the builder does not read.")
    raw = zlib.decompress(b"".join(idat))
    bits = channels * depth
    stride = (width * bits + 7) // 8
    step = max(1, bits // 8)
    rows, previous, at = [], bytearray(stride), 0
    for _ in range(height):
        method = raw[at]
        line = bytearray(raw[at + 1:at + 1 + stride])
        at += 1 + stride
        if method == 1:
            for i in range(step, stride):
                line[i] = (line[i] + line[i - step]) & 255
        elif method == 2:
            for i in range(stride):
                line[i] = (line[i] + previous[i]) & 255
        elif method == 3:
            for i in range(stride):
                left = line[i - step] if i >= step else 0
                line[i] = (line[i] + ((left + previous[i]) >> 1)) & 255
        elif method == 4:
            for i in range(stride):
                a = line[i - step] if i >= step else 0
                b = previous[i]
                c = previous[i - step] if i >= step else 0
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        previous = line
        rows.append(unpack_row(bytes(line), width, depth, kind, channels, palette, alpha_table))
    return width, height, rows


def unpack_row(line, width, depth, kind, channels, palette, alpha_table):
    if depth < 8:
        per = 8 // depth
        mask = (1 << depth) - 1
        values = [(line[i // per] >> (8 - depth * (i % per + 1))) & mask for i in range(width)]
        if kind == 3:
            out = []
            for v in values:
                r, g, b = palette[v]
                a = alpha_table[v] if alpha_table and v < len(alpha_table) else 255
                out.append((r * a // 255, g * a // 255, b * a // 255))
            return out
        scale = 255 // mask
        return [(v * scale,) * 3 for v in values]
    if depth == 16:
        line = line[::2]          # (the high byte of each sample)
    samples = [line[i:i + channels] for i in range(0, width * channels, channels)]
    if kind == 0:
        return [(s[0],) * 3 for s in samples]
    if kind == 2:
        return [tuple(s) for s in samples]
    if kind == 3:
        out = []
        for s in samples:
            r, g, b = palette[s[0]]
            a = alpha_table[s[0]] if alpha_table and s[0] < len(alpha_table) else 255
            out.append((r * a // 255, g * a // 255, b * a // 255))
        return out
    if kind == 4:
        return [(s[0] * s[1] // 255,) * 3 for s in samples]
    return [(s[0] * s[3] // 255, s[1] * s[3] // 255, s[2] * s[3] // 255) for s in samples]


# ---------- the square

def squared(width, height, rows, fit) -> list:
    """SIZE x SIZE rows of (r, g, b): the centre square (crop) or the whole picture on black (letterbox), box-filtered"""
    if fit == "crop":
        side = min(width, height)
        x0, y0 = (width - side) // 2, (height - side) // 2
        return resample([row[x0:x0 + side] for row in rows[y0:y0 + side]], side, side, SIZE, SIZE)
    scale = SIZE / max(width, height)
    w, h = max(1, round(width * scale)), max(1, round(height * scale))
    inner = resample(rows, width, height, w, h)
    out = [[(0, 0, 0)] * SIZE for _ in range(SIZE)]
    x0, y0 = (SIZE - w) // 2, (SIZE - h) // 2
    for y in range(h):
        out[y0 + y][x0:x0 + w] = inner[y]
    return out


def spans(source, target):
    """for each target pixel, the source pixels it covers and their weights (a box filter)"""
    ratio = source / target
    out = []
    for t in range(target):
        a, b = t * ratio, (t + 1) * ratio
        cover = []
        for s in range(int(a), min(source, int(b - 1e-9) + 1)):
            weight = min(b, s + 1) - max(a, s)
            if weight > 0:
                cover.append((s, weight / ratio))
        out.append(cover)
    return out


def resample(rows, width, height, w, h):
    across = spans(width, w)
    wide = []
    for row in rows:
        line = []
        for cover in across:
            r = g = b = 0.0
            for s, k in cover:
                p = row[s]
                r += p[0] * k; g += p[1] * k; b += p[2] * k
            line.append((r, g, b))
        wide.append(line)
    down = spans(height, h)
    out = []
    for cover in down:
        line = []
        for x in range(w):
            r = g = b = 0.0
            for s, k in cover:
                p = wide[s][x]
                r += p[0] * k; g += p[1] * k; b += p[2] * k
            line.append((min(255, round(r)), min(255, round(g)), min(255, round(b))))
        out.append(line)
    return out


# ---------- the PVR out

def twiddled_index(x, y) -> int:
    """KallistiOS's TWIDOUT(x, y): y's bit k at 2k, x's bit k at 2k + 1"""
    index = 0
    for k in range(9):
        index |= ((y >> k) & 1) << (2 * k) | ((x >> k) & 1) << (2 * k + 1)
    return index


def pvr(square) -> bytes:
    pixels = bytearray(SIZE * SIZE * 2)
    for y, row in enumerate(square):
        for x, (r, g, b) in enumerate(row):
            struct.pack_into("<H", pixels, twiddled_index(x, y) * 2, (r >> 3) << 11 | (g >> 2) << 5 | (b >> 3))
    return (b"GBIX" + struct.pack("<III", 8, 0, 0) +
            b"PVRT" + struct.pack("<IBBHHH", 8 + len(pixels), 0x01, 0x01, 0, SIZE, SIZE) + bytes(pixels))


def cover(picture, fit="crop") -> bytes:
    """the 0GDTEX.PVR for PICTURE (a PNG)"""
    if fit not in ("crop", "letterbox"):
        raise CoverError(f"fit is crop or letterbox, not {fit}")
    width, height, rows = read_png(picture)
    return pvr(squared(width, height, rows, fit))


def write_png(path, rows):
    """a plain RGB PNG of ROWS (the preview)"""
    raw = b"".join(b"\0" + bytes(c for p in row for c in p) for row in rows)
    def chunk(tag, body):
        return struct.pack(">I", len(body)) + tag + body + struct.pack(">I", zlib.crc32(tag + body))
    Path(path).write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", len(rows[0]), len(rows), 8, 2, 0, 0, 0))
                           + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def main() -> int:
    parser = argparse.ArgumentParser(description="the player's picture as the disc's 0GDTEX.PVR (GD Menu's cover)")
    parser.add_argument("picture")
    parser.add_argument("out")
    parser.add_argument("--fit", choices=("crop", "letterbox"), default="crop")
    parser.add_argument("--preview", help="also write the 256 x 256 square as a PNG")
    options = parser.parse_args()
    try:
        width, height, rows = read_png(options.picture)
        square = squared(width, height, rows, options.fit)
    except CoverError as error:
        print(error, file=sys.stderr)
        return 1
    Path(options.out).write_bytes(pvr(square))
    if options.preview:
        write_png(options.preview, square)
    return 0


if __name__ == "__main__":
    sys.exit(main())

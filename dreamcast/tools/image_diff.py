#!/usr/bin/env python3
"""Compare two screenshots (PNG, 8-bit RGB or RGBA) pixel by pixel.

    image_diff.py A.png B.png [--threshold N] [--region X0,Y0,X1,Y1] [--ignore X0,Y0,X1,Y1 ...] [--out DIFF.png]
    image_diff.py crop A.png X0,Y0,X1,Y1 SCALE OUT.png
    image_diff.py A.png --count-colour R,G,B[,TOL] [--region ...] [--ignore ...] [--out MASK.png]

Prints the share of pixels whose largest channel difference is over the
threshold (default 8: Flycast's frames differ by a level or two between
runs), the largest difference, and its mean. --region limits the
comparison to a rectangle (e.g. away from the first-person weapon, which
sways between runs). --ignore (repeatable) leaves a rectangle out of the comparison: a live particle (a spark,
a puff) lands where the build's frame timing leaves it when the scene freezes, so two builds of different speed
differ in the few pixels it covers (N33, Damnation's freeze, 2026-10-30: the same 15 pixels with --no-fog-kernel,
which draws bit for bit the same); name its rectangle instead of reading the count past it. --out writes the differing pixels in white on black.
--count-colour (phase HV3): one picture, the pixels whose three channels are each within TOL (default 0: exactly) of R,G,B
(HV's check build draws what the sets drop in 255,0,255); each is a leak. Prints the count and the first 20 places (x,y), and
by quadrant (the split screen's views, left to right, top to bottom) when the picture is 640x480. --out writes the pixels.
Standard library only (zlib).
"""

import argparse
import struct
import sys
import zlib
from pathlib import Path


def read_png(path: Path) -> tuple:
    """(width, height, channels, rows of bytes)"""
    data = path.read_bytes()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        sys.exit(f"{path}: not a PNG")
    at, idat, width = 8, b"", 0
    while at < len(data):
        length, kind = struct.unpack(">I4s", data[at:at + 8])
        body = data[at + 8:at + 8 + length]
        if kind == b"IHDR":
            width, height, depth, color, _, _, interlace = struct.unpack(">IIBBBBB", body)
            if depth != 8 or color not in (2, 6) or interlace:
                sys.exit(f"{path}: only 8-bit RGB or RGBA, not interlaced")
            channels = 3 if color == 2 else 4
        elif kind == b"IDAT":
            idat += body
        at += 12 + length
    raw = zlib.decompress(idat)
    stride = width * channels
    rows, previous = [], bytearray(stride)
    for y in range(height):
        start = y * (stride + 1)
        kind, line = raw[start], bytearray(raw[start + 1:start + 1 + stride])
        for x in range(stride):
            left = line[x - channels] if x >= channels else 0
            up = previous[x]
            corner = previous[x - channels] if x >= channels else 0
            if kind == 1:
                line[x] = (line[x] + left) & 255
            elif kind == 2:
                line[x] = (line[x] + up) & 255
            elif kind == 3:
                line[x] = (line[x] + (left + up) // 2) & 255
            elif kind == 4:
                p = left + up - corner
                pa, pb, pc = abs(p - left), abs(p - up), abs(p - corner)
                line[x] = (line[x] + (left if pa <= pb and pa <= pc else up if pb <= pc else corner)) & 255
        rows.append(line)
        previous = line
    return width, height, channels, rows


def write_mask(path: Path, width: int, height: int, mask: list) -> None:
    raw = b"".join(b"\0" + bytes(255 if mask[y * width + x] else 0 for x in range(width)) for y in range(height))
    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body) & 0xffffffff)
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 0, 0, 0, 0)) +
                     chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


def write_rgb(path: Path, width: int, height: int, rows: list) -> None:
    raw = b"".join(b"\0" + bytes(row) for row in rows)
    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body) & 0xffffffff)
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)) +
                     chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


def crop(source: Path, region: str, scale: int, out: Path) -> None:
    """a region of a screenshot, enlarged by scale (each pixel a block), as RGB"""
    width, height, channels, rows = read_png(source)
    x0, y0, x1, y1 = map(int, region.split(","))
    result = []
    for y in range(y0, y1):
        line = bytearray()
        for x in range(x0, x1):
            line += bytes(rows[y][x * channels:x * channels + 3]) * scale
        for _ in range(scale):
            result.append(line)
    write_rgb(out, (x1 - x0) * scale, (y1 - y0) * scale, result)


def main() -> None:
    if len(sys.argv) > 1 and sys.argv[1] == "crop":
        # image_diff.py crop A.png X0,Y0,X1,Y1 SCALE OUT.png: a region enlarged
        crop(Path(sys.argv[2]), sys.argv[3], int(sys.argv[4]), Path(sys.argv[5]))
        return
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("a", type=Path)
    parser.add_argument("b", type=Path, nargs="?")
    parser.add_argument("--count-colour", metavar="R,G,B[,TOL]",
                        help="count the pixels of this colour in A (no B), within TOL of each channel (default 0)")
    parser.add_argument("--threshold", type=int, default=8)
    parser.add_argument("--region", help="X0,Y0,X1,Y1 (exclusive)")
    parser.add_argument("--ignore", action="append", default=[], metavar="X0,Y0,X1,Y1",
                        help="a rectangle left out of the comparison (repeatable; exclusive end)")
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    wa, ha, ca, ra = read_png(args.a)
    if args.count_colour:
        want = list(map(int, args.count_colour.split(",")))
        tolerance = want[3] if len(want) > 3 else 0
        x0, y0, x1, y1 = map(int, args.region.split(",")) if args.region else (0, 0, wa, ha)
        ignored = [tuple(map(int, rectangle.split(","))) for rectangle in args.ignore]
        found, mask = [], [False] * (wa * ha)
        for y in range(y0, y1):
            for x in range(x0, x1):
                if any(a <= x < c and b <= y < d for a, b, c, d in ignored):
                    continue
                if all(abs(ra[y][x * ca + c] - want[c]) <= tolerance for c in range(3)):
                    found.append((x, y))
                    mask[y * wa + x] = True
        quadrants = ""
        if (wa, ha) == (640, 480) and found:
            names = ["top left", "top right", "bottom left", "bottom right"]
            counts = [sum(1 for x, y in found if (x >= 320) + 2 * (y >= 240) == q) for q in range(4)]
            quadrants = "; " + ", ".join(f"{n} {c}" for n, c in zip(names, counts) if c)
        print(f"{len(found)} pixels of colour {want[0]},{want[1]},{want[2]} (tolerance {tolerance}){quadrants}")
        if found:
            print("first: " + " ".join(f"{x},{y}" for x, y in found[:20]))
        if args.out:
            write_mask(args.out, wa, ha, mask)
        return
    if not args.b:
        sys.exit("image_diff.py: a second picture, or --count-colour")
    wb, hb, cb, rb = read_png(args.b)
    if (wa, ha) != (wb, hb):
        sys.exit(f"sizes differ: {wa}x{ha} and {wb}x{hb}")
    x0, y0, x1, y1 = map(int, args.region.split(",")) if args.region else (0, 0, wa, ha)
    differing, largest, total, count = 0, 0, 0, 0
    mask = [False] * (wa * ha)
    ignored = [tuple(map(int, rectangle.split(","))) for rectangle in args.ignore]
    for y in range(y0, y1):
        for x in range(x0, x1):
            if any(a <= x < c and b <= y < d for a, b, c, d in ignored):
                continue
            difference = max(abs(ra[y][x * ca + c] - rb[y][x * cb + c]) for c in range(3))
            total += difference
            count += 1
            largest = max(largest, difference)
            if difference > args.threshold:
                differing += 1
                mask[y * wa + x] = True
    print(f"{100.0 * differing / count:.2f}% of {count} pixels differ by more than {args.threshold} "
          f"(largest {largest}, mean {total / count:.2f}); {differing} pixels")
    if args.out:
        write_mask(args.out, wa, ha, mask)


if __name__ == "__main__":
    main()

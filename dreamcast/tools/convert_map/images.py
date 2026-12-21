"""Images as the converter holds them: (width, height, texels), the texels
ARGB8888 integers in rows. Resampling, comparison and PNG output."""

import math
import struct
import zlib


def channels(texel: int) -> tuple:
    return (texel >> 24 & 255, texel >> 16 & 255, texel >> 8 & 255, texel & 255)


def box_half(width: int, height: int, texels: list) -> tuple:
    """the next mipmap level: each texel the mean of the 2x2 (or 2x1) under it"""
    new_width, new_height = max(width // 2, 1), max(height // 2, 1)
    out = []
    for y in range(new_height):
        rows = (2 * y, min(2 * y + 1, height - 1))
        for x in range(new_width):
            columns = (2 * x, min(2 * x + 1, width - 1))
            a = r = g = b = 0
            for sy in rows:
                for sx in columns:
                    t = texels[sy * width + sx]
                    a += t >> 24 & 255
                    r += t >> 16 & 255
                    g += t >> 8 & 255
                    b += t & 255
            out.append((a + 2) // 4 << 24 | (r + 2) // 4 << 16 | (g + 2) // 4 << 8 | (b + 2) // 4)
    return new_width, new_height, out


def resample(width: int, height: int, texels: list, new_width: int, new_height: int) -> list:
    """to another size: halved by boxes while it can be, then nearest texel
    (a texel's centre maps to the texel under it, so whole-number stretches
    repeat texels exactly)"""
    while new_width <= width // 2 and new_height <= height // 2:
        width, height, texels = box_half(width, height, texels)
    if (width, height) == (new_width, new_height):
        return list(texels)
    xs = [min(width - 1, (2 * x + 1) * width // (2 * new_width)) for x in range(new_width)]
    out = []
    for y in range(new_height):
        row = min(height - 1, (2 * y + 1) * height // (2 * new_height)) * width
        out.extend(texels[row + x] for x in xs)
    return out


def _halve_axis(width: int, height: int, texels: list, across: bool) -> tuple:
    """each pair of texels along one axis (across: the columns) averaged"""
    out = []
    if across:
        for y in range(height):
            row = y * width
            for x in range(0, width - 1, 2):
                a, b = texels[row + x], texels[row + x + 1]
                out.append(sum((((a >> s) & 255) + ((b >> s) & 255) + 1) // 2 << s for s in (24, 16, 8, 0)))
        return width // 2, height, out
    for y in range(0, height - 1, 2):
        for x in range(width):
            a, b = texels[y * width + x], texels[(y + 1) * width + x]
            out.append(sum((((a >> s) & 255) + ((b >> s) & 255) + 1) // 2 << s for s in (24, 16, 8, 0)))
    return width, height // 2, out


def _stretch_axis(width: int, height: int, texels: list, size: int, across: bool) -> tuple:
    """one axis stretched to size, linearly between texel centres (clamped at the ends)"""
    old = width if across else height
    positions = []
    for i in range(size):
        x = (i + 0.5) * old / size - 0.5
        x0 = max(0, min(old - 1, int(x // 1)))
        f = min(1.0, max(0.0, x - x0)) if x0 + 1 < old else 0.0
        positions.append((x0, min(old - 1, x0 + 1), f))
    out = []
    new_width, new_height = (size, height) if across else (width, size)
    for y in range(new_height):
        for x in range(new_width):
            x0, x1, f = positions[x if across else y]
            a = texels[y * width + x0] if across else texels[x0 * width + x]
            b = texels[y * width + x1] if across else texels[x1 * width + x]
            out.append(sum(int(((a >> s) & 255) * (1 - f) + ((b >> s) & 255) * f + 0.5) << s for s in (24, 16, 8, 0)))
    return new_width, new_height, out


def resample_axes(width: int, height: int, texels: list, new_width: int, new_height: int) -> list:
    """to another size an axis at a time: halved by pairs while it shrinks by
    two or more, stretched linearly where it grows (an elongated texture made
    square: one axis shrinks while the other grows, where resample's nearest
    texel would drop every other column)"""
    for across, target in ((True, new_width), (False, new_height)):
        while (width if across else height) >= 2 * target:
            width, height, texels = _halve_axis(width, height, texels, across)
        if (width if across else height) != target:
            width, height, texels = _stretch_axis(width, height, texels, target, across)
    return texels


def alpha_kind(texels: list) -> str:
    """'opaque', 'binary' (every alpha 0 or 255, within 8) or 'alpha'"""
    seen = set(t >> 24 for t in texels)
    if all(a >= 248 for a in seen):
        return "opaque"
    if all(a >= 248 or a < 8 for a in seen):
        return "binary"
    return "alpha"


def squared_error(a: list, b: list, use_alpha: bool) -> float:
    """the mean squared error per channel of two images of the same size"""
    total = 0
    for x, y in zip(a, b):
        if x == y:
            continue
        dr = (x >> 16 & 255) - (y >> 16 & 255)
        dg = (x >> 8 & 255) - (y >> 8 & 255)
        db = (x & 255) - (y & 255)
        total += dr * dr + dg * dg + db * db
        if use_alpha:
            da = (x >> 24 & 255) - (y >> 24 & 255)
            total += da * da
    return total / (len(a) * (4 if use_alpha else 3))


def psnr(a: list, b: list, use_alpha: bool) -> float:
    mse = squared_error(a, b, use_alpha)
    return 99.0 if mse == 0 else min(99.0, 10 * math.log10(255 * 255 / mse))


def dither_4444(width: int, height: int, texels: list) -> list:
    """four bits a channel, by error diffusion (Floyd-Steinberg), each channel
    a multiple of 17 as the PVR expands it: a gradient keeps its mean where
    rounding would band it (a sky's blue in rings of other hues)"""
    out = [0] * (width * height)
    for shift in (24, 16, 8, 0):
        errors = [0.0] * (width * height)
        for y in range(height):
            row = y * width
            for x in range(width):
                index = row + x
                want = (texels[index] >> shift & 255) + errors[index]
                level = min(15, max(0, int(want * 15.0 / 255.0 + 0.5)))
                out[index] |= level * 17 << shift
                error = want - level * 17
                if x + 1 < width:
                    errors[index + 1] += error * 7 / 16
                if y + 1 < height:
                    below = index + width
                    if x > 0:
                        errors[below - 1] += error * 3 / 16
                    errors[below] += error * 5 / 16
                    if x + 1 < width:
                        errors[below + 1] += error / 16
    return out


GRADIENT_TOLERANCE = 8   # (half of a 4-bit step, 17)


def _near(a: int, b: int) -> bool:
    return all(abs((a >> shift & 255) - (b >> shift & 255)) <= GRADIENT_TOLERANCE for shift in (24, 16, 8, 0))


def gradient_axis(width: int, height: int, texels: list):
    """"rows" when every row is one colour (within GRADIENT_TOLERANCE of 255 a
    channel: a gradient top to bottom), "columns" when every column is, else
    None (and None for a texture of one colour, or one texel wide or high)"""
    if width < 2 or height < 2:
        return None
    rows = all(_near(texels[y * width + x], texels[y * width]) for y in range(height) for x in range(width))
    columns = all(_near(texels[y * width + x], texels[x]) for y in range(height) for x in range(width))
    if rows == columns:
        return None
    return "rows" if rows else "columns"


def _mean(values: list) -> int:
    out = 0
    for shift in (24, 16, 8, 0):
        out |= int(sum(v >> shift & 255 for v in values) / len(values) + 0.5) << shift
    return out


def write_png(path, width: int, height: int, texels: list) -> None:
    raw = bytearray()
    for y in range(height):
        raw.append(0)
        for t in texels[y * width:(y + 1) * width]:
            raw += bytes((t >> 16 & 255, t >> 8 & 255, t & 255, t >> 24 & 255))

    def chunk(kind: bytes, body: bytes) -> bytes:
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))

    with open(path, "wb") as out:
        out.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)) +
                  chunk(b"IDAT", zlib.compress(bytes(raw), 6)) + chunk(b"IEND", b""))

"""Phase SF (convert --plasma-pattern): a plasma shader's lacework tile, baked.

The shield's flare is a plasma shader (shader_transparent_plasma, `characters\\cyborg\\shaders\\shield hit`;
rasterizer_xbox_plasma_energy.c). Its pixel shader compares two animated 3D noise maps (a8y8, 32 x 32 x 32), the primary
at scale S0 and the secondary at S1 over the model's position, each sliding through the texture:

    D1 = a1 - a0 + .5      D2 = y0 - y1 + .5      f = clamp(4 * (D2 >= .5 ? D1 : D2)^2)      g = (f >= .5 ? (2f - 1)^2 : 0)
    colour = (f * v1 + g / 2) * f^2        alpha = v0.a * v1.a        blend SRCALPHA, ONE

(v1: the shader's parallel colour lerped to its perpendicular one by the eye's angle; an internal note 2.8; the
combiners are nv2a_combiners.py's). On the Xbox that is thin bright filaments over dark, moving and changing shape. The
console drew the colour alone, flat (its noise maps left out), over the whole body: three times the Xbox's mean
brightness, in the blend of orange and blue (magenta) where the eye's angle is between the two.

This bakes, for each plasma shader with two a8y8 3D noise maps, one tile of that pattern: the brightness
T = min(1, f^3 + g f^2 / 2) over one periodic cell (a cell is C = 5 primary periods and 3 secondary ones: the lcm of the
two scales' periods, so the tile repeats), the third coordinate fixed, supersampled four times a side so the filaments
come out as lines, not as speckle. The game draws it as one pass over the model, the tile scrolled as the primary map
is, times the colour the eye's angle lerps (dc_xbox_native.c plasma_recipe). Rigid scrolling stands in for the
two maps' sliding apart.

A record a shader in BITM: tag_index and tag_salt the PLASMA SHADER's tag (no bitmap's record has its index), bitmap_index
0, layer 0, class plasma, RGB565, SIZE x SIZE, not VQ (VQ blurs lines), not mipmapped (FORMAT.md, "BITM"). Pure Python
(the build machine's has no numpy): a few seconds a shader.
"""

import math
import struct

from . import images, pvr
from .xbox_bitmaps import bitmaps_of, decode_level

SIZE = 64
SUPERSAMPLE = 4
# the cell: 5 primary periods (scale 10) = 3 secondary (scale 6) = half a world unit; the shaders' scales are read, and
# the cell chosen to hold a whole number of each (the stock scales 10 and 6; anything else is skipped)
CELL_PRIMARY_PERIODS = 5
# the third coordinate of the primary map (the secondary's follows from the scales: both are 3D position over z)
Z = 0.05
# shader_transparent_plasma_definition (game/source/rasterizer/xbox/rasterizer_xbox_plasma_energy.c; the shader's own
# header, 0x28 bytes, before it)
HEADER = 0x28
# (the maps are `long` tag indices at these offsets: the tag reference's index, its group and name before them)
PRIMARY_SCALE, PRIMARY_MAP = 0xA8, 0xB8
SECONDARY_SCALE, SECONDARY_MAP = 0xF0, 0x100


def _volume(xmap, tag_index):
    """a 3D a8y8 bitmap's largest level as (side, [y planes], [a planes]): [slice][row][column] of 0-1 floats, or None"""
    for bitmap in bitmaps_of(xmap):
        if bitmap.tag_index == (tag_index & 0xFFFF) and bitmap.bitmap_index == 0 and \
                not bitmap.problem(len(xmap.data)) and bitmap.type == 1 and bitmap.format_name == "a8y8":
            side, depth = bitmap.width, bitmap.depth
            if bitmap.height != side or depth != side:
                return None
            y_planes, a_planes = [], []
            for layer in range(depth):
                width, height, texels = decode_level(xmap.data, bitmap, 0, layer)[:3]
                y_planes.append([(t >> 16 & 255) / 255.0 for t in texels])
                a_planes.append([(t >> 24 & 255) / 255.0 for t in texels])
            return side, y_planes, a_planes
    return None


def _blend(planes, side, w):
    """the volume at the third coordinate w (wrapped, trilinear's two slices lerped): one plane [row * side + column]"""
    z = w * side - 0.5
    z0 = math.floor(z)
    f = z - z0
    a, b = planes[z0 % side], planes[(z0 + 1) % side]
    return [a[i] * (1.0 - f) + b[i] * f for i in range(side * side)]


def _bilinear(plane, side, u, v):
    x, y = u * side - 0.5, v * side - 0.5
    x0, y0 = math.floor(x), math.floor(y)
    fx, fy = x - x0, y - y0
    x1, y1 = (x0 + 1) % side, (y0 + 1) % side
    x0, y0 = x0 % side, y0 % side
    return (plane[y0 * side + x0] * (1 - fx) * (1 - fy) + plane[y0 * side + x1] * fx * (1 - fy) +
            plane[y1 * side + x0] * (1 - fx) * fy + plane[y1 * side + x1] * fx * fy)


def bake(primary, secondary, primary_scale, secondary_scale):
    """the tile's brightness T, [row * SIZE + column] of 0-1 floats; primary and secondary are _volume's"""
    side0, y0_planes, a0_planes = primary
    side1, y1_planes, a1_planes = secondary
    cell = CELL_PRIMARY_PERIODS / primary_scale          # world units: x, y over [0, cell)
    y0 = _blend(y0_planes, side0, primary_scale * Z)
    a0 = _blend(a0_planes, side0, primary_scale * Z)
    y1 = _blend(y1_planes, side1, secondary_scale * Z)
    a1 = _blend(a1_planes, side1, secondary_scale * Z)
    n = SIZE * SUPERSAMPLE
    out = [0.0] * (SIZE * SIZE)
    for j in range(n):
        py = (j + 0.5) / n * cell
        v0, v1 = py * primary_scale, py * secondary_scale
        row = (j // SUPERSAMPLE) * SIZE
        for i in range(n):
            px = (i + 0.5) / n * cell
            u0, u1 = px * primary_scale, px * secondary_scale
            ta0, ty0 = _bilinear(a0, side0, u0, v0), _bilinear(y0, side0, u0, v0)
            ta1, ty1 = _bilinear(a1, side1, u1, v1), _bilinear(y1, side1, u1, v1)
            d1 = min(max(ta1 + 0.5 - ta0, 0.0), 1.0)
            d2 = min(max(ty0 + 0.5 - ty1, 0.0), 1.0)
            x = d1 if d2 >= 0.5 else d2
            f = min(4.0 * x * x, 1.0)
            g = (2.0 * f - 1.0) ** 2 if f >= 0.5 else 0.0
            out[row + i // SUPERSAMPLE] += min(f * f * f + 0.5 * g * f * f, 1.0)
    return [t / (SUPERSAMPLE * SUPERSAMPLE) for t in out]


def records(xmap) -> list:
    """[(shader tag index, salt, word, data, skip, psnr, name)] for the map's plasma shaders with two a8y8 3D noise maps
    at the stock scales"""
    out = []
    data = xmap.data
    cache = {}
    for tag in xmap.tags_of("spla"):
        o = tag.offset + HEADER
        primary_map, secondary_map = struct.unpack_from("<i", data, o + PRIMARY_MAP)[0], \
            struct.unpack_from("<i", data, o + SECONDARY_MAP)[0]
        if primary_map == -1 or secondary_map == -1:
            continue
        s0 = struct.unpack_from("<f", data, o + PRIMARY_SCALE)[0]
        s1 = struct.unpack_from("<f", data, o + SECONDARY_SCALE)[0]
        if abs(s0 - 10.0) > 1e-3 or abs(s1 - 6.0) > 1e-3:
            continue
        key = (primary_map & 0xFFFF, secondary_map & 0xFFFF)
        if key not in cache:
            first, second = _volume(xmap, primary_map), _volume(xmap, secondary_map)
            cache[key] = bake(first, second, s0, s1) if first and second else None
        tile = cache[key]
        if tile is None:
            continue
        texels = []
        for t in tile:
            v = round(min(max(t, 0.0), 1.0) * 255)
            texels.append(0xFF000000 | v << 16 | v << 8 | v)
        word = pvr.texture_word(pvr.RGB565, False, False)
        encoded = pvr.encode_plain([(SIZE, SIZE, texels)], pvr.RGB565)
        decoded = pvr.decode(encoded, word, SIZE, SIZE, 0)[0][2]
        out.append((tag.index, tag.datum >> 16 & 0xFFFF, word, encoded, 0, images.psnr(decoded, texels, False),
                    tag.name))
    return out

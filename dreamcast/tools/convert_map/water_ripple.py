"""Phase WPB's W3 (convert --water-ripple; the project plan D201): a water shader's ripple tile, baked.

The Xbox's water (rasterizer_xbox_water.c) adds a reflection over its base map's multiply: the reflection cube map
along the eye's reflection off a bump the four ripple layers make (ripple maps, each layer drifting), times a tint the
camera's angle to the water lerps, added where the frame's alpha (the base map's) says. The console's water drew the
multiply alone. This bakes, for each water shader with a reflection and ripples, the reflection over one tile of the
ripple map at rest: the four layers' normals (their own offsets; each pair lerped by its contributions, the pairs by
their sums, as rasterizer_water_build_bumpmap's constants do), a view 25 degrees below the horizon reflected off them,
the cube looked up along it (D3D's face axes). The console draws the tile twice over the water, each pass drifting as
one ripple pair does, times the view's tint, added by the frame's alpha (dc_xbox_native.c, water_ripple_draw). It does
not follow the eye: the sparkle and the drift do (phase WP's W3: 14.5 and 17.6 dB against the off-line Xbox, motion 26
of its 31).

A record a shader in BITM: tag_index and tag_salt the WATER SHADER's tag (no bitmap's record has its index), bitmap_index
0, layer 0, class ripple, RGB565 VQ, SIZE x SIZE, not mipmapped (FORMAT.md, "BITM"). Pure Python (the build machine's
has no numpy): about a second a shader.
"""

import math
import struct

from . import images, pvr, vq
from .xbox_bitmaps import bitmaps_of, decode_level

SIZE = 128
VIEW_BELOW_DEGREES = 25.0
# shader_transparent_water_definition (game/source/rasterizer/xbox/rasterizer_xbox_water.c)
WATER_REFLECTION_MAP = 0x9C
WATER_RIPPLE_MAPS = 0xC8
WATER_RIPPLES = 0x124
RIPPLE_SIZE = 0x4C
RIPPLE_CONTRIBUTION, RIPPLE_OFFSET, RIPPLE_MAP_INDEX = 0x04, 0x30, 0x3A
TAG_REFERENCE_INDEX = 12


def _reference(data, offset):
    return struct.unpack_from("<i", data, offset + TAG_REFERENCE_INDEX)[0]


def _image(xmap, tag_index, bitmap_index=0, layer=0):
    """(width, height, [(r, g, b) 0-1]) of a bitmap's largest level, or None"""
    for bitmap in bitmaps_of(xmap):
        if bitmap.tag_index == (tag_index & 0xFFFF) and bitmap.bitmap_index == bitmap_index and \
                not bitmap.problem(len(xmap.data)):
            width, height, texels = decode_level(xmap.data, bitmap, 0, layer)[:3]
            return width, height, [((t >> 16 & 255) / 255, (t >> 8 & 255) / 255, (t & 255) / 255) for t in texels]
    return None


def _bilinear(image, u, v):
    width, height, texels = image
    x, y = u * width - 0.5, v * height - 0.5
    x0, y0 = math.floor(x), math.floor(y)
    fx, fy = x - x0, y - y0
    x1, y1 = (x0 + 1) % width, (y0 + 1) % height
    x0, y0 = x0 % width, y0 % height
    a, b = texels[y0 * width + x0], texels[y0 * width + x1]
    c, d = texels[y1 * width + x0], texels[y1 * width + x1]
    return [a[k] * (1 - fx) * (1 - fy) + b[k] * fx * (1 - fy) + c[k] * (1 - fx) * fy + d[k] * fx * fy for k in range(3)]


def _cube(faces, d):
    """D3D's cube faces +x, -x, +y, -y, +z, -z along d"""
    x, y, z = d
    ax, ay, az = abs(x), abs(y), abs(z)
    if ax >= ay and ax >= az:
        face, s, t, m = (0, -z, -y, ax) if x > 0 else (1, z, -y, ax)
    elif ay > ax and ay >= az:
        face, s, t, m = (2, x, z, ay) if y > 0 else (3, x, -z, ay)
    else:
        face, s, t, m = (4, x, -y, az) if z > 0 else (5, -x, -y, az)
    return _bilinear(faces[face], 0.5 * (s / m + 1), 0.5 * (t / m + 1))


def bake(waves, faces, ripples):
    """the tile's texels (ARGB32): ripples [(contribution, offset u, offset v)] x 4"""
    view = (0.0, math.cos(math.radians(VIEW_BELOW_DEGREES)), -math.sin(math.radians(VIEW_BELOW_DEGREES)))
    (c0, _, _), (c1, _, _), (c2, _, _), (c3, _, _) = ripples
    first = [c0 / (c0 + c1), c1 / (c0 + c1)] if c0 + c1 > 0 else [0.5, 0.5]
    second = [c2 / (c2 + c3), c3 / (c2 + c3)] if c2 + c3 > 0 else [0.5, 0.5]
    k = (c0 + c1) / (c0 + c1 + c2 + c3) if c0 + c1 + c2 + c3 > 0 else 0.5
    weights = [first[0] * k, first[1] * k, second[0] * (1 - k), second[1] * (1 - k)]
    out = []
    for j in range(SIZE):
        v = (j + 0.5) / SIZE
        for i in range(SIZE):
            u = (i + 0.5) / SIZE
            n = [0.0, 0.0, 0.0]
            for (_, ou, ov), w in zip(ripples, weights):
                texel = _bilinear(waves, u + ou, v + ov)
                for axis in range(3):
                    n[axis] += w * (texel[axis] * 2 - 1)
            n[2] = max(n[2], 0.2)
            length = math.sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2])
            n = [a / length for a in n]
            dot = n[0] * view[0] + n[1] * view[1] + n[2] * view[2]
            r = [view[a] - 2 * dot * n[a] for a in range(3)]
            rgb = _cube(faces, r)
            out.append(0xFF000000 | round(min(max(rgb[0], 0), 1) * 255) << 16 |
                       round(min(max(rgb[1], 0), 1) * 255) << 8 | round(min(max(rgb[2], 0), 1) * 255))
    return out


def records(xmap) -> list:
    """[(shader tag index, salt, word, data, skip, psnr, name)] for the map's water shaders with ripples"""
    out = []
    data = xmap.data
    for tag in xmap.tags_of("swat"):
        o = tag.offset
        cube, ripple_maps = _reference(data, o + WATER_REFLECTION_MAP), _reference(data, o + WATER_RIPPLE_MAPS)
        layers = xmap.block(o + WATER_RIPPLES, RIPPLE_SIZE)
        if cube == -1 or ripple_maps == -1 or len(layers) < 4:
            continue
        ripples = []
        for at in layers[:4]:
            contribution = struct.unpack_from("<f", data, at + RIPPLE_CONTRIBUTION)[0]
            ou, ov = struct.unpack_from("<2f", data, at + RIPPLE_OFFSET)
            index = struct.unpack_from("<h", data, at + RIPPLE_MAP_INDEX)[0]
            ripples.append((max(contribution, 0.0), ou, ov, max(index, 0)))
        waves = _image(xmap, ripple_maps, ripples[0][3])
        faces = [_image(xmap, cube, 0, face) for face in range(6)]
        if waves is None or any(face is None for face in faces):
            continue
        texels = bake(waves, faces, [(c, ou, ov) for c, ou, ov, _ in ripples])
        blocks = pvr.vq_blocks(SIZE, SIZE, texels)
        word = pvr.texture_word(pvr.RGB565, True, False)
        codebook, indices = vq.quantize(blocks, pvr.RGB565)
        encoded, skip = pvr.encode_vq(codebook, [indices], pvr.RGB565)
        decoded = pvr.decode(encoded, word, SIZE, SIZE, skip)[0][2]
        out.append((tag.index, tag.datum >> 16 & 0xFFFF, word, encoded, skip, images.psnr(decoded, texels, False),
                    tag.name))
    return out

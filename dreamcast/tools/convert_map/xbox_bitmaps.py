"""The bitmap tags of an Xbox map, and their pixels decoded to ARGB8888.

A bitmap tag (bitmap_group, 0x6C bytes, source/bitmaps/bitmap_group.h) has
a block of bitmaps (bitmap_data, 0x30 bytes). A cache file's bitmaps were
made ready for the texture cache when the map was built
(texture_cache_bitmap_new): pixels_offset is where the bitmap's pixels are
in the unpacked map, pixels_size how many bytes the texture cache reads.

The pixels are what the Xbox's GPU reads (port/linux/src/xbox_textures.c):
- one level after another, from the largest, mipmap_count + 1 of them;
- swizzled (Morton order, x in the lowest bit, then y, then z, each
  dimension dropping out when its bits run out) unless the bitmap is linear
  or compressed;
- linear: one level, rows padded to 64 bytes;
- DXT1/3/5: 4x4 blocks in rows, a level's sizes rounded up to blocks;
- a cube map: six faces, in the hardware's order (+X, -X, +Y, -Y, +Z, -Z),
  each its whole chain of levels, padded to 128 bytes;
- a 3D texture: each level all its slices, swizzled in three dimensions.

Texels decode to ARGB8888 as the Xbox's texture units read them: a8 is
white with alpha, y8 is grey and opaque, ay8 is grey with the same alpha,
a8y8's high byte is alpha; p8 (p8_bump) indexes the game's vector palette.
"""

from dataclasses import dataclass

from .xbox_palette import VECTOR_PALETTE

BITMAP_GROUP_SIZE = 0x6C
BITMAP_GROUP_BITMAPS_OFFSET = 0x60
BITMAP_DATA_SIZE = 0x30

# bitmap_group.type and .usage
GROUP_TYPES = ("2d textures", "3d textures", "cube maps", "sprites", "interface bitmaps")
GROUP_2D, GROUP_3D, GROUP_CUBE, GROUP_SPRITES, GROUP_INTERFACE = range(5)
USAGES = ("alpha blend", "default", "height map", "detail map", "light map", "vector map")
USAGE_ALPHA_BLEND, USAGE_DEFAULT, USAGE_HEIGHT, USAGE_DETAIL, USAGE_LIGHT, USAGE_VECTOR = range(6)

# bitmap_data.type
TYPE_2D, TYPE_3D, TYPE_CUBE = range(3)

# bitmap_data.format (source/bitmaps/bitmaps.c), with bits per texel
FORMATS = {
    0: ("a8", 8), 1: ("y8", 8), 2: ("ay8", 8), 3: ("a8y8", 16),
    6: ("r5g6b5", 16), 8: ("a1r5g5b5", 16), 9: ("a4r4g4b4", 16),
    10: ("x8r8g8b8", 32), 11: ("a8r8g8b8", 32),
    14: ("dxt1", 4), 15: ("dxt3", 8), 16: ("dxt5", 8), 17: ("p8", 8),
}
DXT1, DXT3, DXT5, P8 = 14, 15, 16, 17

# bitmap_data.flags
FLAG_POWER_OF_TWO, FLAG_COMPRESSED, FLAG_PALETTIZED, FLAG_SWIZZLED, FLAG_LINEAR = (1 << bit for bit in range(5))

PITCH_ALIGNMENT = 64
CUBE_FACE_ALIGNMENT = 128


@dataclass
class XboxBitmap:
    tag_index: int       # the tag's index in the instance table
    tag_datum: int       # salt << 16 | index
    tag_name: str
    bitmap_index: int    # in the tag's bitmaps block
    group_type: int
    usage: int
    width: int
    height: int
    depth: int
    type: int
    format: int
    flags: int
    mipmap_count: int
    pixels_offset: int
    pixels_size: int

    @property
    def format_name(self) -> str:
        return FORMATS.get(self.format, (f"format {self.format}", 0))[0]

    @property
    def compressed(self) -> bool:
        return self.format in (DXT1, DXT3, DXT5)

    @property
    def linear(self) -> bool:
        return bool(self.flags & FLAG_LINEAR) and not self.compressed

    @property
    def layers(self) -> int:
        return 6 if self.type == TYPE_CUBE else self.depth if self.type == TYPE_3D else 1

    @property
    def levels(self) -> int:
        """the levels the Xbox's texture has (rasterizer_xbox_bitmap_get_max_mipmap_count):
        none past the first for a linear texture, none smaller than a block
        for a compressed one"""
        if self.linear or not self.flags & FLAG_POWER_OF_TWO:
            return 1
        largest = max(self.width // 4, self.height // 4, self.depth) if self.compressed else max(self.width, self.height, self.depth)
        return min(self.mipmap_count, max(largest, 1).bit_length() - 1) + 1

    def level_size(self, level: int) -> tuple:
        return (max(self.width >> level, 1), max(self.height >> level, 1),
                max(self.depth >> level, 1) if self.type == TYPE_3D else 1)

    def level_bytes(self, level: int) -> int:
        """one level's bytes, of one face for a cube map, all slices for a 3D texture"""
        width, height, depth = self.level_size(level)
        bits = FORMATS[self.format][1]
        if self.compressed:
            return ((width + 3) // 4) * ((height + 3) // 4) * (8 if self.format == DXT1 else 16) * depth
        if self.linear:
            return row_pitch(width, bits) * height
        return width * height * depth * bits // 8

    def layout(self) -> list:
        """(face, level, file offset, bytes) of each level of each face"""
        face_bytes = sum(self.level_bytes(level) for level in range(self.levels))
        face_stride = -(-face_bytes // CUBE_FACE_ALIGNMENT) * CUBE_FACE_ALIGNMENT
        result = []
        for face in range(6 if self.type == TYPE_CUBE else 1):
            offset = self.pixels_offset + face * face_stride
            for level in range(self.levels):
                size = self.level_bytes(level)
                result.append((face, level, offset, size))
                offset += size
        return result

    def total_bytes(self) -> int:
        face, level, offset, size = self.layout()[-1]
        return offset + size - self.pixels_offset

    def problem(self, file_length: int) -> str | None:
        """why the bitmap can't be decoded, or None"""
        if self.format not in FORMATS:
            return f"format {self.format} is not one the Xbox draws"
        if self.type not in (TYPE_2D, TYPE_3D, TYPE_CUBE):
            return f"type {self.type}"
        if self.width <= 0 or self.height <= 0 or self.depth <= 0 or self.width > 4096 or self.height > 4096:
            return f"size {self.width}x{self.height}x{self.depth}"
        if self.type == TYPE_3D and self.compressed:
            return "a compressed 3D texture"
        power_of_two = all(value & (value - 1) == 0 for value in (self.width, self.height, self.depth))
        if not self.linear and not power_of_two:
            return f"a swizzled texture of {self.width}x{self.height}x{self.depth}"
        if self.mipmap_count < 0 or (1 << self.mipmap_count) > max(self.width, self.height, self.depth):
            return f"{self.mipmap_count} mipmaps"
        if self.pixels_offset < 0 or self.pixels_offset + self.total_bytes() > file_length:
            return f"pixels at {self.pixels_offset:#x}+{self.total_bytes():#x} outside the map"
        return None


def row_pitch(width: int, bits: int) -> int:
    return -(-(width * bits // 8) // PITCH_ALIGNMENT) * PITCH_ALIGNMENT


def bitmaps_of(xmap) -> list:
    """every bitmap of every bitmap tag in the map"""
    result = []
    for tag in xmap.tags_of("bitm"):
        group_type, _, usage = xmap.unpack("hhh", tag.offset)
        for index, offset in enumerate(xmap.block(tag.offset + BITMAP_GROUP_BITMAPS_OFFSET, BITMAP_DATA_SIZE)):
            (width, height, depth, kind, fmt, flags, _, _, mipmap_count, _,
             pixels_offset, pixels_size) = xmap.unpack("5hH2h2h2i", offset + 4)
            result.append(XboxBitmap(tag.index, tag.datum, tag.name, index, group_type, usage, width, height,
                                     depth, kind, fmt, flags, mipmap_count, pixels_offset, pixels_size))
    return result


# ---------- decoding

def _spread_table(count: int, mask: int) -> list:
    """spread(mask, value) for each value below count: the value's bits put
    in the mask's set bits, lowest first"""
    positions = [bit for bit in range(32) if mask >> bit & 1]
    table = []
    for value in range(count):
        result = 0
        for index, position in enumerate(positions):
            if value >> index & 1:
                result |= 1 << position
        table.append(result)
    return table


def swizzle_masks(width: int, height: int, depth: int) -> tuple:
    masks = [0, 0, 0]
    bit, mask_bit = 1, 1
    while True:
        done = True
        for axis, size in enumerate((width, height, depth)):
            if bit < size:
                masks[axis] |= mask_bit
                mask_bit <<= 1
                done = False
        bit <<= 1
        if done:
            return tuple(masks)


def _expand5(v): return (v << 3) | (v >> 2)
def _expand6(v): return (v << 2) | (v >> 4)


def _texel_decoder(fmt: int):
    """a function of (data, offset) to ARGB8888, and the texel's bytes"""
    if fmt == 0:
        return (lambda d, o: d[o] << 24 | 0xFFFFFF), 1
    if fmt == 1:
        return (lambda d, o: 0xFF000000 | d[o] * 0x010101), 1
    if fmt == 2:
        return (lambda d, o: d[o] * 0x01010101), 1
    if fmt == 3:
        return (lambda d, o: d[o + 1] << 24 | d[o] * 0x010101), 2
    if fmt == 6:
        def r5g6b5(d, o):
            v = d[o] | d[o + 1] << 8
            return 0xFF000000 | _expand5(v >> 11) << 16 | _expand6(v >> 5 & 63) << 8 | _expand5(v & 31)
        return r5g6b5, 2
    if fmt == 8:
        def a1r5g5b5(d, o):
            v = d[o] | d[o + 1] << 8
            return (0xFF000000 if v & 0x8000 else 0) | _expand5(v >> 10 & 31) << 16 | _expand5(v >> 5 & 31) << 8 | _expand5(v & 31)
        return a1r5g5b5, 2
    if fmt == 9:
        def a4r4g4b4(d, o):
            v = d[o] | d[o + 1] << 8
            return (v >> 12) * 0x11 << 24 | (v >> 8 & 15) * 0x11 << 16 | (v >> 4 & 15) * 0x11 << 8 | (v & 15) * 0x11
        return a4r4g4b4, 2
    if fmt == 10:
        return (lambda d, o: 0xFF000000 | d[o] | d[o + 1] << 8 | d[o + 2] << 16), 4
    if fmt == 11:
        return (lambda d, o: d[o] | d[o + 1] << 8 | d[o + 2] << 16 | d[o + 3] << 24), 4
    if fmt == P8:
        return (lambda d, o: VECTOR_PALETTE[d[o]]), 1
    raise ValueError(f"format {fmt}")


def _color565(v: int) -> tuple:
    return (_expand5(v >> 11), _expand6(v >> 5 & 63), _expand5(v & 31))


def _dxt_colors(block: bytes, at: int, dxt1: bool) -> list:
    c0 = block[at] | block[at + 1] << 8
    c1 = block[at + 2] | block[at + 3] << 8
    p0, p1 = _color565(c0), _color565(c1)
    palette = [0xFF000000 | p0[0] << 16 | p0[1] << 8 | p0[2], 0xFF000000 | p1[0] << 16 | p1[1] << 8 | p1[2]]
    if c0 > c1 or not dxt1:
        for wa, wb in ((2, 1), (1, 2)):
            palette.append(0xFF000000 | (p0[0] * wa + p1[0] * wb) // 3 << 16 |
                           (p0[1] * wa + p1[1] * wb) // 3 << 8 | (p0[2] * wa + p1[2] * wb) // 3)
    else:
        palette.append(0xFF000000 | (p0[0] + p1[0]) // 2 << 16 | (p0[1] + p1[1]) // 2 << 8 | (p0[2] + p1[2]) // 2)
        palette.append(0)
    bits = block[at + 4] | block[at + 5] << 8 | block[at + 6] << 16 | block[at + 7] << 24
    return [palette[bits >> (2 * index) & 3] for index in range(16)]


def _dxt_alpha(block: bytes, at: int, fmt: int) -> list:
    if fmt == DXT3:
        return [(block[at + index // 2] >> ((index & 1) * 4) & 15) * 0x11 for index in range(16)]
    a0, a1 = block[at], block[at + 1]
    if a0 > a1:
        values = [a0, a1] + [((8 - i) * a0 + (i - 1) * a1) // 7 for i in range(2, 8)]
    else:
        values = [a0, a1] + [((6 - i) * a0 + (i - 1) * a1) // 5 for i in range(2, 6)] + [0, 255]
    bits = int.from_bytes(block[at + 2:at + 8], "little")
    return [values[bits >> (3 * index) & 7] for index in range(16)]


def _decode_dxt(data: bytes, offset: int, fmt: int, width: int, height: int) -> list:
    blocks_x, blocks_y = (width + 3) // 4, (height + 3) // 4
    size = 8 if fmt == DXT1 else 16
    out = [0] * (width * height)
    for by in range(blocks_y):
        for bx in range(blocks_x):
            at = offset + (by * blocks_x + bx) * size
            if fmt == DXT1:
                texels = _dxt_colors(data, at, True)
            else:
                colors = _dxt_colors(data, at + 8, False)
                alpha = _dxt_alpha(data, at, fmt)
                texels = [(c & 0xFFFFFF) | a << 24 for c, a in zip(colors, alpha)]
            for y in range(4):
                py = by * 4 + y
                if py >= height:
                    break
                row = py * width
                for x in range(4):
                    px = bx * 4 + x
                    if px < width:
                        out[row + px] = texels[y * 4 + x]
    return out


def decode_level(data: bytes, bitmap: XboxBitmap, level: int, layer: int = 0) -> tuple:
    """(width, height, ARGB8888 texels in rows) of one level of one face or
    slice"""
    width, height, depth = bitmap.level_size(level)
    face = layer if bitmap.type == TYPE_CUBE else 0
    slice_index = min(layer, depth - 1) if bitmap.type == TYPE_3D else 0
    offset = next(o for f, l, o, s in bitmap.layout() if f == face and l == level)
    if bitmap.compressed:
        return width, height, _decode_dxt(data, offset, bitmap.format, width, height)
    decode, size = _texel_decoder(bitmap.format)
    if bitmap.linear:
        pitch = row_pitch(width, FORMATS[bitmap.format][1])
        return width, height, [decode(data, offset + y * pitch + x * size) for y in range(height) for x in range(width)]
    mask_x, mask_y, mask_z = swizzle_masks(width, height, depth)
    xs = [value * size for value in _spread_table(width, mask_x)]
    ys = [value * size for value in _spread_table(height, mask_y)]
    z = _spread_table(slice_index + 1, mask_z)[slice_index] * size
    base = offset + z
    return width, height, [decode(data, base + ys[y] + xs[x]) for y in range(height) for x in range(width)]

"""PVR texture layouts: what the converter writes, and the decoder the
checker reads them back with.

The PowerVR samples twiddled textures: texel (x, y) of a w x h texture is at
the Morton index with y's bits in the even places and x's in the odd ones,
for as many bits as the smaller side has; the larger side's remaining bits
go above them (so a 2:1 texture is two twiddled squares, one after the
other). Sides are powers of two from 8 to 1024.

Texture control word (the third word of a polygon header): bit 31 mipmapped,
bit 30 VQ, bits 29-27 texel format (0 ARGB1555, 1 RGB565, 2 ARGB4444), bit 26
scan order (0: twiddled), bits 20-0 the address in video memory / 8.

Mipmaps (square textures only) are stored smallest first: a 16-bit
texture's 1x1 level at byte 6, after 6 bytes of padding, then 2x2, 4x4, and
on up (KOS utils/pvrtex MipMapOffset).

VQ: a codebook of up to 256 entries of 4 texels (8 bytes each: the texels
of a 2x2 block in twiddled order, (0,0) (0,1) (1,0) (1,1) as (x, y)), then
one byte per 2x2 block, in the twiddled order of the half-size image. Each
index selects the entry at (texture address + 8 * index), so a codebook of
k < 256 entries is stored as entries 256 - k to 255: the indices are biased
by 256 - k and the texture's address is put that many entries before the
data. Mipmapped, the indices of the 1x1 level are at 0 (one byte: entry
texel 0), 2x2 at 1, 4x4 at 2, 8x8 at 6, and so on.
"""

ARGB1555, RGB565, ARGB4444 = 0, 1, 2
# (8 bits a texel, an index into a 256-entry bank of the palette: the
# self-illumination's plasma texture, bitmaps.py)
PAL8 = 6
FORMAT_NAMES = {ARGB1555: "ARGB1555", RGB565: "RGB565", ARGB4444: "ARGB4444", PAL8: "PAL8"}
WORD_MIPMAP = 1 << 31
WORD_VQ = 1 << 30
WORD_FORMAT_SHIFT = 27
WORD_NONTWIDDLED = 1 << 26
MINIMUM_SIZE, MAXIMUM_SIZE = 8, 1024
CODEBOOK_ENTRIES = 256
CODEBOOK_ENTRY_BYTES = 8
MIPMAP_PADDING = 6


def texture_word(fmt: int, vq: bool, mipmapped: bool) -> int:
    return (WORD_MIPMAP if mipmapped else 0) | (WORD_VQ if vq else 0) | fmt << WORD_FORMAT_SHIFT


def word_format(word: int) -> int:
    return word >> WORD_FORMAT_SHIFT & 7


# ---------- texels

def _round(value: int, bits: int) -> int:
    top = (1 << bits) - 1
    return (value * top + 127) // 255


def pack(texel: int, fmt: int) -> int:
    a, r, g, b = texel >> 24 & 255, texel >> 16 & 255, texel >> 8 & 255, texel & 255
    if fmt == RGB565:
        return _round(r, 5) << 11 | _round(g, 6) << 5 | _round(b, 5)
    if fmt == ARGB1555:
        return (0x8000 if a >= 128 else 0) | _round(r, 5) << 10 | _round(g, 5) << 5 | _round(b, 5)
    return _round(a, 4) << 12 | _round(r, 4) << 8 | _round(g, 4) << 4 | _round(b, 4)


def unpack(value: int, fmt: int) -> int:
    def e5(v): return v << 3 | v >> 2
    if fmt == RGB565:
        return 0xFF000000 | e5(value >> 11) << 16 | ((value >> 5 & 63) << 2 | value >> 9 & 3) << 8 | e5(value & 31)
    if fmt == ARGB1555:
        return (0xFF000000 if value & 0x8000 else 0) | e5(value >> 10 & 31) << 16 | e5(value >> 5 & 31) << 8 | e5(value & 31)
    return (value >> 12) * 0x11 << 24 | (value >> 8 & 15) * 0x11 << 16 | (value >> 4 & 15) * 0x11 << 8 | (value & 15) * 0x11


# ---------- twiddling

def twiddle_order(width: int, height: int) -> list:
    """the linear index (y * width + x) of each twiddled position"""
    shared = min(width, height).bit_length() - 1

    def spread(value: int, odd: int) -> int:
        result = 0
        for bit in range(shared):
            if value >> bit & 1:
                result |= 1 << (2 * bit + odd)
        return result | (value >> shared) << (2 * shared)

    xs = [spread(x, 1) for x in range(width)]
    ys = [spread(y, 0) for y in range(height)]
    order = [0] * (width * height)
    for y in range(height):
        for x in range(width):
            order[ys[y] | xs[x]] = y * width + x
    return order


def twiddle(width: int, height: int, values: list) -> list:
    return [values[index] for index in twiddle_order(width, height)]


# ---------- writing

def mipmap_chain_sizes(size: int) -> list:
    """the sides of a square texture's levels, largest first"""
    return [size >> level for level in range(size.bit_length())]


def encode_plain(levels: list, fmt: int) -> bytes:
    """16-bit twiddled texels; levels is [(width, height, texels)], largest
    first: one, or a square's whole chain down to 1x1"""
    out = bytearray()
    if len(levels) > 1:
        out += bytes(MIPMAP_PADDING)
    packed = {}
    for width, height, texels in reversed(levels):
        values = []
        for t in texels:
            value = packed.get(t)
            if value is None:
                value = packed[t] = pack(t, fmt)
            values.append(value)
        for value in twiddle(width, height, values):
            out += value.to_bytes(2, "little")
    return bytes(out)


def vq_blocks(width: int, height: int, texels: list) -> list:
    """a level's 2x2 blocks in the order of its indices: each block's four
    texels in twiddled order (a 1x1 level is one block of its texel)"""
    if width == 1 and height == 1:
        return [(texels[0],) * 4]
    twiddled = twiddle(width, height, texels)
    return [tuple(twiddled[i:i + 4]) for i in range(0, len(twiddled), 4)]


def encode_vq(codebook: list, level_indices: list, fmt: int) -> tuple:
    """(data, skip): the stored codebook entries (each 4 packed texels) then
    each level's indices, smallest level first; skip is how many entries
    the codebook leaves out before its first"""
    skip = CODEBOOK_ENTRIES - len(codebook)
    out = bytearray()
    for entry in codebook:
        for value in entry:
            out += value.to_bytes(2, "little")
    for indices in reversed(level_indices):
        out += bytes(index + skip for index in indices)
    return bytes(out), skip


# ---------- reading (the checker's): independent of the writer's tables, as
# the hardware addresses it, by Morton masks (KOS utils/pvrtex)

def _morton_masks(width: int, height: int) -> tuple:
    x_bits, y_bits = width.bit_length(), height.bit_length()
    shared = min(x_bits, y_bits)
    x_extra, y_extra = x_bits - shared, y_bits - shared
    shared = (shared - 1) * 2
    full = (1 << shared) - 1
    x_mask = (0xAAAAAAAA & full) | ((1 << x_extra) - 1) << shared
    y_mask = (0x55555555 & full) | ((1 << y_extra) - 1) << shared
    return x_mask, y_mask


def detwiddle(width: int, height: int, values: list) -> list:
    x_mask, y_mask = _morton_masks(width, height)
    x_inc, y_inc = (2 | ~x_mask) & 0xFFFFFFFF, (1 | ~y_mask) & 0xFFFFFFFF
    out, y_morton = [], 0
    for _ in range(height):
        x_morton = 0
        for _ in range(width):
            out.append(values[x_morton | y_morton])
            x_morton = (x_morton + x_inc) & x_mask
        y_morton = (y_morton + y_inc) & y_mask
    return out


def decode(data: bytes, word: int, width: int, height: int, skip: int = 0) -> list:
    """every level of a texture as [(width, height, ARGB8888 texels)],
    largest first"""
    fmt = word_format(word)
    mipmapped = bool(word & WORD_MIPMAP)
    sizes = [(s, s) for s in mipmap_chain_sizes(width)] if mipmapped else [(width, height)]
    levels = []
    if word & WORD_VQ:
        entries = (CODEBOOK_ENTRIES - skip)
        codebook_bytes = entries * CODEBOOK_ENTRY_BYTES
        offset = codebook_bytes
        # (each entry's four texels unpacked once)
        table = [tuple(unpack(int.from_bytes(data[entry + 2 * texel:entry + 2 * texel + 2], "little"), fmt)
                       for texel in range(4)) for entry in range(0, codebook_bytes, CODEBOOK_ENTRY_BYTES)]
        for w, h in reversed(sizes):
            count = max(w * h // 4, 1)
            texels = []
            for index in data[offset:offset + count]:
                if not 0 <= index - skip < entries:
                    raise ValueError(f"VQ index {index} outside the codebook")
                texels.extend(table[index - skip])
            offset += count
            levels.append((w, h, [texels[0]] if w * h == 1 else detwiddle(w, h, texels)))
    else:
        offset = MIPMAP_PADDING if mipmapped else 0
        for w, h in reversed(sizes):
            values = [int.from_bytes(data[offset + 2 * i:offset + 2 * i + 2], "little") for i in range(w * h)]
            offset += 2 * w * h
            levels.append((w, h, detwiddle(w, h, [unpack(v, fmt) for v in values])))
    return list(reversed(levels))

"""The baked sky's dome (phase N65; FORMAT.md, BITM's sky panorama records): its shape, shared with the console's
draw (dc_sky_dome.c), and the direction each texel of its texture is baked from.

The dome is SEGMENTS columns round the eye by rings at ELEVATIONS (degrees; the last, 90, a single pole): each
column's quads are two triangles, (00, 10, 11) and (00, 11, 01) with 1 the higher ring, and the top ring's quad is a
fan triangle to the pole. A vertex (i, j) has u = i / SEGMENTS and v = (90 - elevation) / (90 - ELEVATIONS[0]); the
pole's u is its fan triangle's middle, (i + 0.5) / SEGMENTS. The texture is baked in that (u, v): each texel holds
the colour seen through its point of its facet, so a dome this coarse draws the sky exactly (the PVR interpolates
(u, v) perspective-correct across each facet); only the texture's size is lost. At 2048 wide the texture is two
1024-wide halves, the first for columns 0..SEGMENTS/2-1 and the second for the rest (layers 0 and 1).

Heading 0 is the world's +x, 90 its +y; elevation is up from the horizontal (+z).

Phase SKV (2026-12-02): a sky whose model reaches below the dome's lowest ring (the space skies, Carousel's and Boarding
Action's: a sphere of stars and a planet down to -36 degrees) takes the SPHERE layout: rings at -60 and SPHERE's others,
a fan to the pole straight down, each band its own rows (SPHERE_ROWS), so a view down (Carousel's floor glass, Boarding
Action's gap) sees the sky that is there, not the -30 row drawn to the nadir. The texture stays 1024 x 512; the record
carries the layout (layout_block, dc_sky_dome.c reads it). The other skies end above -5 degrees: their cap's one colour
(the fog's) is the sky there, and they keep the layout above, byte for byte."""

import functools
import math
import struct

SEGMENTS = 12
ELEVATIONS = (-30.0, -5.0, 15.0, 40.0, 65.0, 90.0)
BOTTOM = ELEVATIONS[0]


def v_of(elevation: float) -> float:
    return (90.0 - elevation) / (90.0 - BOTTOM)


class Layout:
    """a dome's rings (elevations, the last the pole straight up) and each one's v; below the lowest ring a fan to the
    pole straight down at v 1 (in the hemisphere's, the lowest ring is at v 1 too, so the fan is that row)"""

    def __init__(self, name: str, elevations: tuple, vs: tuple):
        self.name, self.elevations, self.vs = name, elevations, vs

    def __repr__(self):
        return f"Layout({self.name})"


HEMISPHERE = Layout("hemisphere", ELEVATIONS, tuple(v_of(e) for e in ELEVATIONS))
# (the sphere's rows from the zenith down: the hemisphere's 120 degrees at 400 of the 512 rows, 3.33 a degree against
# 4.27; -30..-60 72 rows, 2.4 a degree; the fan to the nadir 40, its columns 1.07 degrees of heading or less apart)
SPHERE_ELEVATIONS = (-60.0,) + ELEVATIONS
SPHERE_ROWS = (84, 84, 84, 64, 84, 72, 40)
SPHERE = Layout("sphere", SPHERE_ELEVATIONS,
                tuple(sum(SPHERE_ROWS[:len(SPHERE_ELEVATIONS) - 1 - ring]) / 512 for ring in range(len(SPHERE_ELEVATIONS))))
# (a sky whose parts reach within this of the dome's lowest ring takes the sphere)
SPHERE_MARGIN = 5.0
LAYOUT_MAGIC = b"SKL1"
LAYOUT_RINGS = 8
# (the record's last bytes, a whole number of 32: the game reads the tail of the record's 32-aligned size)
LAYOUT_BYTES = 96


def layout_block(layout: Layout) -> bytes:
    """the record's tail for a layout other than the hemisphere (FORMAT.md, "The sky panorama"): magic, u32 ring count,
    f32 x LAYOUT_RINGS elevations, f32 x LAYOUT_RINGS v (the rings' order, the pole last; zeros after), zeros to
    LAYOUT_BYTES"""
    n = len(layout.elevations)
    if n > LAYOUT_RINGS:
        raise ValueError("a dome of more rings than the record holds")
    pad = (0.0,) * (LAYOUT_RINGS - n)
    block = LAYOUT_MAGIC + struct.pack(f"<I{LAYOUT_RINGS}f{LAYOUT_RINGS}f", n, *layout.elevations, *pad,
                                       *layout.vs, *pad)
    return block + bytes(LAYOUT_BYTES - len(block))


# (a bake on a layout other than the hemisphere says so in its PNG, a tEXt chunk after IHDR: the converter takes the layout
# from the bake itself, so a hemisphere bake, every one made before phase SKV, is never drawn on another dome)
PNG_KEYWORD = b"halo-sky-layout"


def png_chunk(layout: Layout) -> bytes:
    """the PNG's chunk naming the layout (b"" for the hemisphere, whose PNGs carry none)"""
    if layout is HEMISPHERE:
        return b""
    import zlib
    body = PNG_KEYWORD + b"\0" + layout.name.encode()
    return struct.pack(">I", len(body)) + b"tEXt" + body + struct.pack(">I", zlib.crc32(b"tEXt" + body) & 0xFFFFFFFF)


def png_layout(path) -> Layout:
    """the layout a bake (a PNG) was drawn on: its tEXt chunk's, else the hemisphere"""
    blob = open(path, "rb").read()
    at = 8
    while at + 8 <= len(blob):
        size, kind = struct.unpack_from(">I4s", blob, at)
        if kind == b"tEXt":
            keyword, _, text = blob[at + 8:at + 8 + size].partition(b"\0")
            if keyword == PNG_KEYWORD:
                for layout in (HEMISPHERE, SPHERE):
                    if text == layout.name.encode():
                        return layout
                raise ValueError(f"{path}: a sky layout this converter does not know ({text!r})")
        if kind in (b"IDAT", b"IEND"):
            break
        at += 12 + size
    return HEMISPHERE


def lowest_elevation(positions) -> float:
    """the lowest elevation (degrees) of the points, seen from the origin (the sky model's eye)"""
    out = 90.0
    for x, y, z in positions:
        length = math.sqrt(x * x + y * y + z * z)
        if length > 0.0:
            out = min(out, math.degrees(math.asin(max(-1.0, min(1.0, z / length)))))
    return out


def layout_for(lowest: float) -> Layout:
    """the layout a sky takes, by the lowest elevation its drawn parts reach"""
    return SPHERE if lowest < BOTTOM + SPHERE_MARGIN else HEMISPHERE


def layout_of_model(xmap, model_index: int) -> Layout:
    """the layout of the map's sky model (its drawn parts' vertices: sky_soft.py's parts, the groups the sky draws)"""
    from . import geometry as G
    from .xbox_map import group_name
    reader = G.Reader(xmap)
    model = xmap.tags[model_index]
    shaders = reader.block(0, model.offset + G.MODEL_SHADERS, G.SHADER_REFERENCE_SIZE)
    lowest = 90.0
    for geometry in reader.block(0, model.offset + G.MODEL_GEOMETRIES, G.GEOMETRY_SIZE):
        for at in reader.block(0, geometry + G.GEOMETRY_PARTS, G.PART_SIZE):
            shader_index = struct.unpack_from("<h", xmap.data, at + G.PART_SHADER_INDEX)[0]
            tag = reader.tag(G.u32(xmap.data, shaders[shader_index] + 12)) if 0 <= shader_index < len(shaders) else None
            if tag is None or group_name(tag.group) not in ("sotr", "schi", "scex"):
                continue
            source = reader.part(model, at, shaders, set())
            if not source.reason:
                lowest = min(lowest, lowest_elevation(source.positions))
    return layout_for(lowest)


# Phase VQF's D (the converter's --sky-half): the same dome on a texture half as high, 1024 x 256, whose rows the
# ring bands share where players look, not by elevation: the rows from the zenith down to each ring below it
# (the zenith fan 90..65, then 65..40, 40..15, 15..-5, -5..-30: the bands of today's 25 / 25 / 25 / 20 / 25 degrees
# of the 120). A ring's v is its band's row count so far over HALF_HEIGHT, so the dome stays exact (v linear in each
# band); the cap's pole stays at 1. dc_sky_dome.c's ring_v_half is these six values; it takes them when the record's
# texture is HALF_HEIGHT high
HALF_HEIGHT = 256
HALF_ROWS = (24, 48, 72, 80, 32)


def half_v_of_ring(ring: int) -> float:
    """the v of ELEVATIONS[ring] in the half-height texture (ring 5, the pole, is 0; ring 0, the lowest, is 1)"""
    return sum(HALF_ROWS[:len(ELEVATIONS) - 1 - ring]) / HALF_HEIGHT


@functools.lru_cache(maxsize=None)
def corner(i: int, j: int, layout: Layout = HEMISPHERE) -> tuple:
    """vertex (i, j)'s direction, u and v (j indexes the layout's rings, -1 the pole straight down; the last ring is the
    pole straight up)"""
    if j < 0:
        return (0.0, 0.0, -1.0), i / SEGMENTS, 1.0
    a = i / SEGMENTS * 2.0 * math.pi
    e = math.radians(layout.elevations[j])
    return (math.cos(e) * math.cos(a), math.cos(e) * math.sin(a), math.sin(e)), i / SEGMENTS, layout.vs[j]


def cell_of(u: float, v: float, layout: Layout = HEMISPHERE) -> tuple:
    """the texel's column and band: j the band's lower ring (-1: the fan to the pole straight down)"""
    i = min(max(int(u * SEGMENTS), 0), SEGMENTS - 1)
    j = len(layout.elevations) - 2
    while j >= 0 and v > layout.vs[j]:
        j -= 1
    return i, j


@functools.lru_cache(maxsize=None)
def cell_triangles(i: int, j: int, layout: Layout = HEMISPHERE) -> tuple:
    """the cell's two triangles, each three (direction, u, v)"""
    p00, u00, v00 = corner(i, j, layout)
    p10, u10, v10 = corner(i + 1, j, layout)
    p01, u01, v01 = corner(i, j + 1, layout)
    p11, u11, v11 = corner(i + 1, j + 1, layout)
    if j + 1 == len(layout.elevations) - 1:
        u01 = u11 = (i + 0.5) / SEGMENTS
    if j < 0:
        u00 = u10 = (i + 0.5) / SEGMENTS
    return (((p00, u00, v00), (p10, u10, v10), (p11, u11, v11)),
            ((p00, u00, v00), (p11, u11, v11), (p01, u01, v01)))


def direction(u: float, v: float, layout: Layout = HEMISPHERE) -> tuple:
    """the direction texel (u, v) is baked from: its point on its facet, by its barycentrics in (u, v), made unit"""
    i, j = cell_of(u, v, layout)
    best, out = None, None
    for (pa, ua, va), (pb, ub, vb), (pc, uc, vc) in cell_triangles(i, j, layout):
        den = (vb - vc) * (ua - uc) + (uc - ub) * (va - vc)
        if abs(den) < 1e-12:
            continue
        ba = ((vb - vc) * (u - uc) + (uc - ub) * (v - vc)) / den
        bb = ((vc - va) * (u - uc) + (ua - uc) * (v - vc)) / den
        bc = 1.0 - ba - bb
        err = max(-ba, -bb, -bc, 0.0)
        if best is None or err < best:
            best = err
            out = tuple(ba * a + bb * b + bc * c for a, b, c in zip(pa, pb, pc))
    length = math.sqrt(sum(x * x for x in out))
    return tuple(x / length for x in out)

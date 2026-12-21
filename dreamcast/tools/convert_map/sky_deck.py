"""The sky's cloud deck as a record (phase CLB, the project plan D204; an internal note is the design).

On the Xbox the afternoon sky (Blood Gulch, Beaver Creek, Hang 'Em High, Prisoner, Wizard) draws its clouds as a part of
the sky model of its own: 29 vertices on a flattened dome (27,000 units out at the horizon, 6,700 at its top, 29 degrees
up) with a planar projection, a chicago shader of two maps: the cloud mask (A8, static) and the clouds (DXT1, tiled 6x,
u sliding one tile every 30 s), colour and alpha "multiply", alpha-blended. The baked dome (sky_panorama.py) freezes the
clouds into the sky at time 0; with `--sky-cloud-deck` the dome is baked without them (sky_bake.py --clouds) and the
console draws this deck over it in three passes of the PVR's secondary accumulation buffer (dc_sky_clouds.c).

The deck is a record keyed to the sky's model tag, bitmap_index DECK_BITMAP_INDEX, layer 0, class sky, flag SKY_ONLY: its
texture is a placeholder (8 x 8 ARGB4444, never loaded: the preload skips it, nothing draws it) and the deck's block is
the last DECK_SIZE bytes of its record (read from the file by dc_xbox_pvr_record_tail, as the ring strip's geometry
is). The two textures it draws with are the sky's own bitmap tags (the mask, the clouds), already in the container, which
the converter leaves out of the sky-only set so the map-start preload loads them.

The block (little endian; positions are the vectors from the eye, the deck scaled radially about it so that its
farthest vertex is MAX_RADIUS out, inside the dome's 8,000, and its nearest is at least MIN_RADIUS out; which is the
1/w window the sky's draws keep, behind every terrain pixel and in front of the dome):

    +0   u32 magic 'CDK1' (0x314B4443)
    +4   u16 vertex_count, u16 triangle_count
    +8   u32 mask bitmap tag datum, u32 clouds bitmap tag datum
    +16  f32 mask scale u, v, offset u, v
    +32  f32 clouds scale u, v, offset u, v
    +48  clouds map's animation, two axes (u then v) of 16 bytes: u8 function, 3 pad, f32 period, phase, scale
    +80  vertex_count x (f32 x, y, z, u, v)
    then triangle_count x 3 u8 vertex indices, zero-padded to BLOCK_SIZE bytes

The clouds' texture coordinate on an axis is  scale * uv + offset + scale_of_function * function((phase + t) / period),
t the game's time (shaders.c, shader_texture_animation_evaluate); only the slide function (6) is supported, which is
fraction(x).
"""

import math
import struct

from . import materials as M
from .geometry import (Reader, GEOMETRY_SIZE, MODEL_GEOMETRIES, MODEL_SHADERS, PART_SIZE, GEOMETRY_PARTS,
                       SHADER_REFERENCE_SIZE, PART_SHADER_INDEX, u32)
from .sky_mean import reference
from .xbox_bitmaps import bitmaps_of
from .xbox_map import group_name

DECK_BITMAP_INDEX = 2
MAGIC = 0x314B4443
HEADER_SIZE = 80
MAX_VERTICES = 64
MAX_TRIANGLES = 64
BLOCK_SIZE = 1664              # the block, padded to this (80 + 64 x 20 + 64 x 3 = 1,552, to 32; 1,664 for a margin): the game reads this many
# (a triangle is cut in four, at its edges' midpoints, while an edge spans more of the sky than this: the console leaves a
# triangle with a corner behind the eye out whole, which no facet that is seen from the eye can have (dc_sky_dome.c: the
# dome's facets span under 40 degrees, a view's corners are 41 from its centre; the flat top of the deck spans 62))
MAX_EDGE_DEGREES = 40.0
# (the dome is 8,000 out; the world's far plane keeps every terrain pixel nearer than the nearest of these)
MAX_RADIUS = 7600.0
MIN_RADIUS = 1000.0
MINIMUM_TEXTURE = 128         # a moving layer's map is at least this wide (dc_xbox_native.c's sky_part_moving)
SLIDE = 6
PLACEHOLDER_SIZE = 8


def _animation(data: bytes, at: int) -> tuple:
    """the clouds map's animation at the map element `at`: ((function, period, phase, scale) for u, v)"""
    values = struct.unpack_from("<hhfffhhfffhhfff", data, at + M.CHICAGO_MAP_ANIMATION)
    return tuple((values[5 * axis + 1], values[5 * axis + 2], values[5 * axis + 3], values[5 * axis + 4])
                 for axis in range(2))


def _moves(animation: tuple) -> bool:
    return any(function >= 2 and scale != 0.0 and period != 0.0 for function, period, _, scale in animation)


def _geometry(reader, model, shaders: list, part: int) -> tuple:
    """(positions, uvs 0-1, triangles) of a model part: from the Xbox's own buffers, or, in a trimmed map (the converter's
    input: the trim put each part's vertices in a GEOM block, geometry.py, which its buffers point at), from the block, its
    meshlets' vertices joined where a position and uv are the same; None where neither reads"""
    from .geometry import (MAGIC, PART_VERTEX_BUFFER, PART_TRIANGLE_BUFFER, TRIANGLE_BUFFER_COUNT, TRIANGLE_BUFFER_OBJECT,
                           BUFFER_COUNT, decode, strip_triangles)
    data = reader.data
    vertex_count = struct.unpack_from("<i", data, part + PART_VERTEX_BUFFER + BUFFER_COUNT)[0]
    triangle_count = struct.unpack_from("<i", data, part + PART_TRIANGLE_BUFFER + TRIANGLE_BUFFER_COUNT)[0]
    if vertex_count <= 0 or triangle_count <= 0:
        return None
    vertices = reader.buffer_data(0, part + PART_VERTEX_BUFFER)
    if data[vertices:vertices + 4] == MAGIC:
        _, meshlets = decode(bytes(data[vertices:]))
        positions, uvs, triangles, known = [], [], [], {}
        for meshlet in meshlets:
            local = []
            for position, uv in zip(meshlet.positions, meshlet.uvs):
                key = (position, uv)
                if key not in known:
                    known[key] = len(positions)
                    positions.append(position)
                    uvs.append(uv)
                local.append(known[key])
            for strip in meshlet.strips:
                triangles += [tuple(local[i] for i in t) for t in strip_triangles(strip)]
        return positions, uvs, triangles
    source = reader.part(model, part, shaders, set())
    if source.reason or not source.positions:
        return None
    return source.positions, [(u / 32767.0, v / 32767.0) for u, v in source.uvs], source.triangles


def find(xmap, model_index: int, widths: dict = None):
    """the cloud deck of the sky model (tag index) as a dict (its vertices as the model has them, uv 0-1, and the two
    maps' parameters), or None: the model has no part that is a chicago shader of exactly a static map (the mask) and a
    map that slides (the clouds), both MINIMUM_TEXTURE or more across"""
    model = xmap.tags[model_index]
    if model.offset < 0:
        return None
    reader = Reader(xmap)
    data = xmap.data
    shaders = reader.block(0, model.offset + MODEL_SHADERS, SHADER_REFERENCE_SIZE)
    if widths is None:
        widths = {bitmap.tag_index: bitmap.width for bitmap in bitmaps_of(xmap) if bitmap.bitmap_index == 0}
    found = None
    for geometry in reader.block(0, model.offset + MODEL_GEOMETRIES, GEOMETRY_SIZE):
        for part in reader.block(0, geometry + GEOMETRY_PARTS, PART_SIZE):
            shader_index = struct.unpack_from("<h", data, part + PART_SHADER_INDEX)[0]
            if not 0 <= shader_index < len(shaders):
                continue
            tag = reader.tag(u32(data, shaders[shader_index] + 12))
            if tag is None or group_name(tag.group) != "schi":
                continue
            maps = xmap.block(tag.offset + M.TRANSPARENT_MAPS, M.CHICAGO_MAP_SIZE)
            if len(maps) != 2:
                continue
            animations = [_animation(data, m) for m in maps]
            moving = [_moves(a) for a in animations]
            if sorted(moving) != [False, True]:
                continue
            clouds = moving.index(True)
            bitmaps = [reference(xmap, m + M.CHICAGO_MAP_BITMAP) for m in maps]
            if -1 in bitmaps or any(widths.get(b, 0) < MINIMUM_TEXTURE for b in bitmaps):
                continue
            if any(function != SLIDE for function, period, _, scale in animations[clouds]
                   if function >= 2 and scale != 0.0 and period != 0.0):
                continue
            if found is not None:
                raise SystemExit(f"{model.name}: two cloud decks")
            geometry_of = _geometry(reader, model, shaders, part)
            if geometry_of is None:
                raise SystemExit(f"{model.name}: the cloud deck's vertices cannot be read")
            positions, uvs, triangles = geometry_of
            scales = [struct.unpack_from("<5f", data, m + M.CHICAGO_MAP_SCALE) for m in maps]
            found = {"name": model.name, "positions": positions, "uvs": uvs, "triangles": triangles,
                     "mask": 1 - clouds, "clouds": clouds, "bitmaps": bitmaps, "scales": scales,
                     "animation": animations[clouds]}
    return found


def _angle(a: tuple, b: tuple) -> float:
    dot = sum(x * y for x, y in zip(a, b)) / ((sum(x * x for x in a) * sum(x * x for x in b)) ** 0.5)
    return math.degrees(math.acos(max(-1.0, min(1.0, dot))))


def cut(positions: list, uvs: list, triangles: list) -> tuple:
    """(positions, uvs, triangles) with every triangle whose edge spans over MAX_EDGE_DEGREES from the eye cut in four, at
    its edges' midpoints (the deck is planar, so a midpoint is on it and its uv is the mean of the two ends'), again
    until none does"""
    positions, uvs, triangles = list(positions), list(uvs), [tuple(t) for t in triangles]
    while True:
        midpoints, out, again = {}, [], False

        def middle(a: int, b: int) -> int:
            key = (min(a, b), max(a, b))
            if key not in midpoints:
                positions.append(tuple((x + y) / 2.0 for x, y in zip(positions[a], positions[b])))
                uvs.append(tuple((x + y) / 2.0 for x, y in zip(uvs[a], uvs[b])))
                midpoints[key] = len(positions) - 1
            return midpoints[key]

        for a, b, c in triangles:
            if max(_angle(positions[i], positions[j]) for i, j in ((a, b), (b, c), (c, a))) > MAX_EDGE_DEGREES:
                ab, bc, ca = middle(a, b), middle(b, c), middle(c, a)
                out += [(a, ab, ca), (ab, b, bc), (ca, bc, c), (ab, bc, ca)]
                again = True
            else:
                out.append((a, b, c))
        triangles = out
        if not again:
            return positions, uvs, triangles


def geometry(deck: dict) -> tuple:
    """(positions scaled to the sky's depth window, uvs 0-1, triangles) of the deck as the block holds it"""
    positions, uvs, triangles = cut(deck["positions"], deck["uvs"], deck["triangles"])
    radii = [sum(c * c for c in p) ** 0.5 for p in positions]
    if len(positions) > MAX_VERTICES or len(triangles) > MAX_TRIANGLES or min(radii) <= 0:
        raise SystemExit(f"{deck['name']}: the cloud deck has {len(positions)} vertices and {len(triangles)} triangles")
    scale = MAX_RADIUS / max(radii)
    return [tuple(c * scale for c in p) for p in positions], uvs, triangles


def block(xmap, deck: dict) -> bytes:
    """the deck's block (the format above)"""
    positions, uvs, triangles = geometry(deck)
    radii = [sum(c * c for c in p) ** 0.5 for p in positions]
    if min(radii) < MIN_RADIUS:
        raise SystemExit(f"{deck['name']}: the cloud deck's radii span {max(radii) / min(radii):.2f}:1, past the sky's "
                         f"depth window ({MAX_RADIUS / MIN_RADIUS:.1f}:1)")
    mask, clouds = deck["mask"], deck["clouds"]
    out = struct.pack("<IHHII", MAGIC, len(positions), len(triangles),
                      xmap.tags[deck["bitmaps"][mask]].datum, xmap.tags[deck["bitmaps"][clouds]].datum)
    for which in (mask, clouds):
        us, vs, uo, vo, _ = deck["scales"][which]
        out += struct.pack("<4f", us, vs, uo, vo)
    for function, period, phase, scale_of in deck["animation"]:
        out += struct.pack("<B3xfff", function, period, phase, scale_of)
    for (x, y, z), (u, v) in zip(positions, uvs):
        out += struct.pack("<5f", x, y, z, u, v)
    for triangle in triangles:
        out += struct.pack("<3B", *triangle)
    return out + bytes(BLOCK_SIZE - len(out))


def bitmap_tags(xmap, deck: dict) -> set:
    """the deck's two bitmap tags (by tag index): not sky-only, the deck draws with them"""
    return {b for b in deck["bitmaps"]}


def depth_window(xmap, deck: dict) -> tuple:
    """(nearest, farthest) radius of the block's vertices, and the ratio the sky's depth window must span"""
    radii = [sum(c * c for c in p) ** 0.5 for p in geometry(deck)[0]]
    return min(radii), max(radii)

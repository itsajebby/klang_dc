"""A sky part drawn as a disc (phase MPB, an internal note; the menu's planet and moon): a quad whose
texture is a round body inside a clear corner, its edge a few texels of alpha ramp.

The Xbox draws it alpha-blended. The console's ARGB4444 (4 bits of alpha, and of each colour) bands the body's dark side,
so the converter's --sky-disc-opaque draws the body opaque, RGB565, and --trim-sky-disc-edge makes the edge by geometry:
the part's triangles inside the disc stay, the ones the edge crosses are cut to the circle (a polygon of SEGMENTS sides,
at the alpha's 50% contour), the ones outside are dropped.
"""

import math
import struct

SEGMENTS = 96            # (the circle's polygon: its sagitta under 0.15 texel on 512; a part the sky subdivision left whole,
SMALL_SEGMENTS = 32      # a small one such as the moon, SMALL_SEGMENTS)
MASK_ALPHA = 128
# (a disc: its mask differs from the circle of the same area by less than this share of the circle's area)
FIT_TOLERANCE = 0.02
MODEL_UV_SCALE = 0x30      # (the model tag's u and v scales: the int16 texcoords' ranges, 2.0 and 1.0 on the menu's sky)


def find(xmap) -> tuple:
    """({bitmap tag index: disc}, {shader tag index: disc}): a disc is (cx, cy, r) in texture units (0..1), for the
    bitmaps a sky's shaders reference whose alpha is one filled disc, and the shaders that draw them"""
    from . import tag_walk
    from .xbox_bitmaps import bitmaps_of, decode_level
    from .xbox_map import group_name

    walk = tag_walk.walk(xmap, bsps=False)
    references = {}
    for tag, label, datum, _, _ in walk.references:
        if tag < 0 or datum == 0xFFFFFFFF or (datum & 0xFFFF) >= len(xmap.tags) or "predicted_resources" in label:
            continue
        if group_name(xmap.tags[datum & 0xFFFF].group) == "bitm":
            references.setdefault(tag, set()).add(datum & 0xFFFF)
    shaders = _sky_shaders(xmap, walk)
    wanted = set().union(*(references.get(tag, set()) for tag in shaders)) if shaders else set()
    by_bitmap = {}
    for bitmap in bitmaps_of(xmap):
        if bitmap.tag_index in wanted and bitmap.bitmap_index == 0:
            disc = _fit(*decode_level(xmap.data, bitmap, 0))
            if disc:
                by_bitmap[bitmap.tag_index] = disc
    by_shader = {}
    for tag in shaders:
        maps = references.get(tag, set())
        if len(maps) == 1 and next(iter(maps)) in by_bitmap:
            by_shader[tag] = by_bitmap[next(iter(maps))]
    return by_bitmap, by_shader


def _sky_shaders(xmap, walk) -> set:
    from .xbox_map import group_name
    targets = {}
    for tag, label, datum, _, _ in walk.references:
        if tag < 0 or datum == 0xFFFFFFFF or (datum & 0xFFFF) >= len(xmap.tags) or "predicted_resources" in label:
            continue
        targets.setdefault(tag, set()).add(datum & 0xFFFF)
    found, frontier = set(), {sky.index for sky in xmap.tags_of("sky ")}
    for _ in range(2):
        frontier = {target for tag in frontier for target in targets.get(tag, ())} - found
        found |= frontier
    return {tag for tag in found if group_name(xmap.tags[tag].group) not in ("bitm", "mod2", "sky ")}


def _fit(width: int, height: int, texels: list):
    """(cx, cy, r) of the texture's alpha mask if it is one filled disc, else None"""
    inside = [i for i, t in enumerate(texels) if t >> 24 >= MASK_ALPHA]
    if not inside or len(inside) == len(texels):
        return None
    sx = sum(i % width + 0.5 for i in inside) / len(inside)
    sy = sum(i // width + 0.5 for i in inside) / len(inside)
    radius = math.sqrt(len(inside) / math.pi)
    wrong = sum(1 for i in range(len(texels))
                if ((i % width + 0.5 - sx) ** 2 + (i // width + 0.5 - sy) ** 2 <= radius * radius) !=
                (texels[i] >> 24 >= MASK_ALPHA))
    if wrong > FIT_TOLERANCE * math.pi * radius * radius or width != height:
        return None
    return (sx / width, sy / height, radius / width)


def uv_scales(xmap, model_name: str) -> tuple:
    """(u scale, v scale) of the model: its int16 texcoords / 32767 times these are the texture coordinates (the menu's
    sky: u 2.0, so the planet's quad reads u 1..2 over its 0..1 texture, which the wrap folds)"""
    from .xbox_map import group_name
    tag = next(t for t in xmap.tags if t.name == model_name and group_name(t.group) != "sky ")
    return struct.unpack_from("<2f", xmap.data, tag.offset + MODEL_UV_SCALE)


def clip(source, disc: tuple, u_scale: float, v_scale: float, segments: int = SEGMENTS) -> tuple:
    """the source's triangles cut to the disc (its edge a polygon of SEGMENTS sides), in place; (triangles before,
    triangles after)"""
    cx, cy, r = disc
    # (the texture coordinate of each vertex, the u range folded to the first 0..1 the part's vertices are in)
    raw_u = [u * u_scale / 32767.0 for u, _ in source.uvs]
    fold = math.floor(min(raw_u))
    st = [(raw_u[i] - fold, v * v_scale / 32767.0) for i, (_, v) in enumerate(source.uvs)]
    ring = [(cx + r * math.cos(2 * math.pi * k / segments), cy + r * math.sin(2 * math.pi * k / segments))
            for k in range(segments)]

    def inside(point, a, b):
        return (b[0] - a[0]) * (point[1] - a[1]) - (b[1] - a[1]) * (point[0] - a[0]) >= -1e-12

    def cut(polygon, a, b):
        out = []
        for index, p in enumerate(polygon):
            q = polygon[(index + 1) % len(polygon)]
            p_in, q_in = inside(p[0], a, b), inside(q[0], a, b)
            if p_in:
                out.append(p)
            if p_in != q_in:
                dp = (b[0] - a[0]) * (p[0][1] - a[1]) - (b[1] - a[1]) * (p[0][0] - a[0])
                dq = (b[0] - a[0]) * (q[0][1] - a[1]) - (b[1] - a[1]) * (q[0][0] - a[0])
                t = dp / (dp - dq)
                out.append((tuple(p[0][k] + t * (q[0][k] - p[0][k]) for k in range(2)),
                            tuple(p[1][k] + t * (q[1][k] - p[1][k]) for k in range(3))))
        return out

    positions, uvs, normals, skins, triangles = [], [], [], [], []
    found = {}

    def vertex(weights, tri):
        a, b, c = tri
        key = (round(sum(w * st[i][0] for w, i in zip(weights, tri)), 6),
               round(sum(w * st[i][1] for w, i in zip(weights, tri)), 6))
        if key in found:
            return found[key]
        for w, i in zip(weights, tri):
            if abs(w - 1.0) < 1e-9:       # (a corner: its own data, exactly)
                weights = tuple(1.0 if j == i else 0.0 for j in tri)
                break

        def mix(values):
            return tuple(sum(w * values[i][k] for w, i in zip(weights, tri)) for k in range(len(values[a])))
        position = mix(source.positions)
        uv = tuple(int(round(v)) for v in mix(source.uvs))
        normal = mix(source.normals)
        length = math.sqrt(sum(v * v for v in normal)) or 1.0
        found[key] = len(positions)
        positions.append(position)
        uvs.append(uv)
        normals.append(tuple(v / length for v in normal))
        skins.append(source.skins[a] if source.skins else None)
        return found[key]

    before = len(source.triangles)
    for tri in source.triangles:
        polygon = [(st[tri[0]], (1.0, 0.0, 0.0)), (st[tri[1]], (0.0, 1.0, 0.0)), (st[tri[2]], (0.0, 0.0, 1.0))]
        for k in range(segments):
            polygon = cut(polygon, ring[k], ring[(k + 1) % segments])
            if len(polygon) < 3:
                break
        if len(polygon) < 3:
            continue
        ids = [vertex(w, tri) for _, w in polygon]
        for k in range(1, len(ids) - 1):
            if len({ids[0], ids[k], ids[k + 1]}) == 3:
                triangles.append((ids[0], ids[k], ids[k + 1]))
    source.positions, source.uvs, source.normals = positions, uvs, normals
    source.skins = skins if source.skins else None
    source.triangles = triangles
    source.vertex_count = len(positions)
    return before, len(triangles)

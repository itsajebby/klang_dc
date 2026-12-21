"""A far level for a see-through tree (phase PF2, an internal note; --trim-pine-far; the user's pick of
2026-11-15, "L2": six crossed planes carrying one shared baked picture of the tree).

A scenery model qualifies by what it is (a rule, not a name): an upright model whose largest part is see-through
(alpha-tested) cards, 40 or more, none sharing a vertex, that part two-sided; its other parts (the bark) opaque. Sidewinder's two
snow pines are the maps' only ones today (tools/pine_far_levels.py has the picture sheet's study: cards cannot be
removed without shrinking the silhouette, a solid hull is a barrel, planes with a baked picture are not).

The far level of such a model is its opaque parts as they are (the bark) and six vertical quads through the trunk's
axis, at 30 degrees, each carrying the same 64 x 128 picture: the tree rendered side on (orthographic, 4 x 4 samples a
texel, its base map's own colours, no light: the planes carry the tree's mean normal and are lit by the game as
the cards are), a texel opaque where half its samples drew, and where it is its row's or column's first or last
drawn texel at all (the silhouette's guard: the cover rule). The quads are 1/cos 15 degrees wider than the foliage's
radius, the picture stretched to them, so the silhouette seen between two planes is not narrower than seen head-on.
The picture rides in the map as a bitmap added to the cards' own base map's bitmap tag (fp_redesign's way: a bitmap of
the tag, the far part a shader reference of its own with that permutation), so it is VQ like any surface bitmap; the
two models' pictures side by side in one bitmap (a model's UV rectangle).

The model's cutoff (the pixels under which the game draws the far level) is the one at which the largest drawn
size is a tree 150 pixels tall: the game's choice by size (models.c's render_model) with --lod-hysteresis's 15%
(finer only above cutoff x 1.15) and the 0.7 of the model's size at 3 and 4 views (D92): cutoff = limit / 1.15 x 0.7.
The silhouette is checked against the cards' (10 azimuths) at each of TREE_STEPS: the limit is the largest size up to
which no row or column falls short by more than SHORT_LIMIT pixels (a model with none keeps today's).

Standard library only (a software renderer: the bake and the check take a second or two a model)."""

import math
import struct

from . import geometry, mesh_simplify, tiers
from .plugins import trim

PICTURE = (64, 128)
PLANES = 6
SAMPLES = 8
LIMIT_TREE_PIXELS = 150.0       # the largest tree height (pixels) the far level is drawn at
HYSTERESIS = 0.15               # build.py --lod-hysteresis (models.c LOD_HYSTERESIS)
SPLIT_SCALE = 0.7               # D92: a model's size at 3 and 4 views
SHORT_LIMIT = 2                 # the most a row or column may fall short, in pixels, at any size up to the limit
TREE_STEPS = (90.0, 105.0, 120.0, 135.0, 150.0)      # (the sizes checked, tree pixels tall, from the smallest)
MINIMUM_CARDS = 40
MINIMUM_VERTICES = 200
FOCAL_HALF = 320.0 / (math.tan(math.radians(35.0)) * 0.85) / 2      # a 240-high view's pixels at depth 1
AZIMUTHS = (0.0, 11.25, 22.5, 33.75, 45.0, 67.5, 90.0, 112.5, 135.0, 157.5)
SHADER_MODEL_BASE_MAP = 0xA4
MODEL_BASE_MAP_SCALE = 0x30     # struct model's base_map_scale: a vertex's decoded pair ((v*2 + 1)/65535) times it is the texture coordinate
UP = (0.0, 0.0, 1.0)
# (the baker's light and flat normal: shade 1.0 exactly, so the picture is the base map's own colours)
LIGHT = (0.45, 0.35, 0.82)


def _unit(v):
    n = math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]) or 1.0
    return (v[0] / n, v[1] / n, v[2] / n)


def _sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def _dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def _cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


# ---------- reading a model

class Part:
    """a decoded part: positions, normals, uvs (0..1), triangles, skins, texels of its base map (None: not a model
    shader's), the shader tag and index, its vertex bytes and strip, its file offset"""


def texture_of(xmap, shader, cache):
    """(width, height, texels) of a model shader's base map, or None"""
    from . import xbox_bitmaps
    if shader is None or geometry.group_name(shader.group) != "soso":
        return None
    if shader.index in cache:
        return cache[shader.index]
    datum = struct.unpack_from("<I", xmap.data, shader.offset + SHADER_MODEL_BASE_MAP + 12)[0]
    found = None
    if datum != 0xFFFFFFFF:
        bitmap = next((b for b in xbox_bitmaps.bitmaps_of(xmap) if b.tag_index == datum & 0xFFFF and not b.bitmap_index),
                      None)
        if bitmap is not None and not bitmap.problem(len(xmap.data)):
            found = xbox_bitmaps.decode_level(xmap.data, bitmap, 0)
    cache[shader.index] = found
    return found


def read_model(xmap, reader, instance, see_through_cache, texture_cache):
    """(parts of the model's one drawn geometry, its source geometry's index), or None where the model is not one
    geometry of parts the walk reads"""
    data = xmap.data
    geometries = xmap.block(instance.offset + trim.MODEL_GEOMETRIES, trim.GEOMETRY_SIZE)
    permutations = [p for region in xmap.block(instance.offset + trim.MODEL_REGIONS, trim.REGION_SIZE)
                    for p in xmap.block(region + trim.REGION_PERMUTATIONS, trim.PERMUTATION_SIZE)]
    indices = [struct.unpack_from("<5h", data, p + trim.PERMUTATION_GEOMETRY_INDICES) for p in permutations]
    sources = sorted({idx[0] for idx in indices if 0 <= idx[0] < len(geometries)})
    if len(sources) != 1 or any(idx[0] != idx[1] for idx in indices):
        return None
    shaders = reader.block(0, instance.offset + geometry.MODEL_SHADERS, geometry.SHADER_REFERENCE_SIZE)
    base = reader.regions[0][0]
    scale = struct.unpack_from("<2f", data, instance.offset + MODEL_BASE_MAP_SCALE)
    parts = []
    for at in xmap.block(geometries[sources[0]] + trim.GEOMETRY_PARTS, trim.PART_SIZE):
        source = reader.part(instance, at, shaders, set())
        if source is None or source.reason:
            return None
        part = Part()
        part.at = at
        part.vertex_bytes = data[base + source.data_offset:base + source.data_offset + source.vertex_count * 32]
        part.count = source.vertex_count
        part.strip = list(struct.unpack_from(f"<{source.index_size // 2}H", data, base + source.index_offset))
        part.shader_index = struct.unpack_from("<h", data, at + geometry.PART_SHADER_INDEX)[0]
        part.shader = reader.tag(struct.unpack_from("<I", data, shaders[part.shader_index] + 12)[0]) \
            if 0 <= part.shader_index < len(shaders) else None
        part.positions = source.positions
        part.normals = source.normals
        part.uvs = [((u * 2 + 1) / 65535.0 * scale[0], (v * 2 + 1) / 65535.0 * scale[1]) for u, v in source.uvs]
        part.uv_scale = scale
        part.triangles = source.triangles
        part.skins = source.skins
        part.see_through = tiers.see_through(xmap, part.shader, see_through_cache)
        part.texture = texture_of(xmap, part.shader, texture_cache)
        parts.append(part)
    return parts


def cards_of(part):
    """connected triangle groups of a part (lists of triangle indices)"""
    parent = list(range(len(part.positions)))

    def find(a):
        while parent[a] != a:
            parent[a] = parent[parent[a]]
            a = parent[a]
        return a

    for a, b, c in part.triangles:
        parent[find(a)] = find(b)
        parent[find(b)] = find(c)
    groups = {}
    for t, (a, _, _) in enumerate(part.triangles):
        groups.setdefault(find(a), []).append(t)
    return list(groups.values())


def qualifies(xmap, parts):
    """(the leaf part, why not): an upright model whose largest part is many separate see-through two-sided cards"""
    if not parts:
        return None, "no parts"
    leaf = max(parts, key=lambda p: p.count)
    if not leaf.see_through or leaf.texture is None:
        return None, "its largest part is not see-through"
    if leaf.count < MINIMUM_VERTICES:
        return None, "its leaves are few"
    from . import materials
    if not materials.u16(xmap.data, leaf.shader.offset + materials.SOSO_FLAGS) & materials.SOSO_TWO_SIDED:
        return None, "its leaf shader is one-sided"
    if len(cards_of(leaf)) < MINIMUM_CARDS:
        return None, "its leaves are not many cards"
    if any(p.see_through for p in parts if p is not leaf):
        return None, "another part is see-through"
    points = [p for part in parts for p in part.positions]
    height = max(p[2] for p in points) - min(p[2] for p in points)
    width = 2 * max(math.hypot(p[0], p[1]) for p in leaf.positions)
    if height < 1.5 * width:
        return None, "it is not upright"
    return leaf, ""


# ---------- the renderer

def look(middle, distance, azimuth, pitch):
    a, p = math.radians(azimuth), math.radians(pitch)
    forward = (math.cos(p) * math.cos(a), math.cos(p) * math.sin(a), -math.sin(p))
    eye = tuple(middle[k] - distance * forward[k] for k in range(3))
    left = _unit(_cross(UP, forward))
    up = _cross(forward, left)
    return eye, forward, left, up


def raster(parts, view, focal, width, height, supersample):
    """parts: [(positions, normals, uvs, triangles, texture)] -> (colour or None a pixel from the drawn samples'
    mean, drawn samples a pixel). Every triangle two-sided, alpha-tested at half, nearest texel"""
    eye, forward, left, up = view
    w, h, f = width * supersample, height * supersample, focal * supersample
    colour = [None] * (w * h)
    depth = [0.0] * (w * h)
    for positions, normals, uvs, triangles, texture in parts:
        tw, th, texels = texture
        screen = []
        for p in positions:
            d = (p[0] - eye[0], p[1] - eye[1], p[2] - eye[2])
            q = (_dot(d, forward), _dot(d, left), _dot(d, up))
            x = max(q[0], 1e-4)
            screen.append((w / 2 - f * q[1] / x, h / 2 - f * q[2] / x, 1.0 / x, q[0]))
        for a, b, c in triangles:
            if min(screen[a][3], screen[b][3], screen[c][3]) <= 0.01:
                continue
            (x0, y0, z0, _), (x1, y1, z1, _), (x2, y2, z2, _) = screen[a], screen[b], screen[c]
            area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0)
            if area == 0.0:
                continue
            (u0, v0), (u1, v1), (u2, v2) = uvs[a], uvs[b], uvs[c]
            for y in range(max(0, int(min(y0, y1, y2))), min(h - 1, int(max(y0, y1, y2)) + 1) + 1):
                py = y + 0.5
                for x in range(max(0, int(min(x0, x1, x2))), min(w - 1, int(max(x0, x1, x2)) + 1) + 1):
                    px = x + 0.5
                    l0 = ((x1 - px) * (y2 - py) - (x2 - px) * (y1 - py)) / area
                    l1 = ((x2 - px) * (y0 - py) - (x0 - px) * (y2 - py)) / area
                    l2 = 1.0 - l0 - l1
                    if l0 < 0 or l1 < 0 or l2 < 0:
                        continue
                    z = l0 * z0 + l1 * z1 + l2 * z2
                    at = y * w + x
                    if z <= depth[at]:
                        continue
                    k0, k1, k2 = l0 * z0 / z, l1 * z1 / z, l2 * z2 / z
                    u = (k0 * u0 + k1 * u1 + k2 * u2) % 1.0
                    v = (k0 * v0 + k1 * v1 + k2 * v2) % 1.0
                    texel = texels[min(th - 1, int(v * th)) * tw + min(tw - 1, int(u * tw))]
                    if (texel >> 24) & 255 < 128:
                        continue
                    depth[at] = z
                    colour[at] = ((texel >> 16) & 255, (texel >> 8) & 255, texel & 255)
    mean, samples = [], []
    n = supersample * supersample
    for y in range(height):
        for x in range(width):
            taps = [colour[(y * supersample + j) * w + x * supersample + i]
                    for j in range(supersample) for i in range(supersample)]
            drawn = [c for c in taps if c is not None]
            samples.append(len(drawn))
            mean.append(tuple(sum(c[k] for c in drawn) // len(drawn) for k in range(3)) if drawn else None)
    return mean, samples


# ---------- the bake

def bake(leaf, bark_height_range):
    """(texels (ARGB, PICTURE), the quad's UV rectangle (u0, v0, u1, v1), the quad's half width, the foliage's
    radius) from the leaf part's cards, a side view each plane's azimuth, merged into one picture: a texel opaque
    where half the views' are, the outline the union of theirs, the colour the mean"""
    tw, th = PICTURE
    z0, z1 = bark_height_range
    foliage = max(math.hypot(p[0], p[1]) for p in leaf.positions)
    height = z1 - z0
    half_width = foliage / math.cos(math.radians(90.0 / PLANES))
    ppw = th / (height * 1.04)
    if 2 * foliage * ppw > tw:
        ppw = tw / (2 * foliage * 1.02)
    middle = (0.0, 0.0, (z0 + z1) / 2)
    flat = [(leaf.positions, leaf.normals, leaf.uvs, leaf.triangles, leaf.texture)]
    views = []
    for k in range(PLANES):
        distance = 400.0
        view = look(middle, distance, k * 180.0 / PLANES, 0.0)
        mean, samples = raster(flat, view, ppw * distance, tw, th, SAMPLES)
        covered = [s >= SAMPLES * SAMPLES // 2 for s in samples]
        any_sample = [s > 0 for s in samples]
        for y in range(th):
            xs = [x for x in range(tw) if any_sample[y * tw + x]]
            if xs:
                covered[y * tw + xs[0]] = covered[y * tw + xs[-1]] = True
        for x in range(tw):
            ys = [y for y in range(th) if any_sample[y * tw + x]]
            if ys:
                covered[ys[0] * tw + x] = covered[ys[-1] * tw + x] = True
        views.append((mean, covered, any_sample))
    need = (PLANES + 1) // 2
    texels = [0] * (tw * th)
    opaque = [False] * (tw * th)
    for at in range(tw * th):
        on = [v[0][at] for v in views if v[1][at] and v[0][at] is not None]
        if len(on) >= need:
            c = tuple(sum(x[k] for x in on) // len(on) for k in range(3))
            texels[at], opaque[at] = 0xFF000000 | c[0] << 16 | c[1] << 8 | c[2], True
    # (the outline: every view's first and last texel of a row, and of a column, the union)
    for y in range(th):
        for x in {x for v in views for x in _extremes([i for i in range(tw) if v[2][y * tw + i]])}:
            _outline(texels, opaque, views, y * tw + x)
    for x in range(tw):
        for y in {y for v in views for y in _extremes([j for j in range(th) if v[2][j * tw + x]])}:
            _outline(texels, opaque, views, y * tw + x)
    u0, u1 = (tw / 2 - foliage * ppw) / tw, (tw / 2 + foliage * ppw) / tw
    v0, v1 = (th / 2 - (height / 2) * ppw) / th, (th / 2 + (height / 2) * ppw) / th
    return texels, (u0, v0, u1, v1), half_width


def _extremes(values):
    return (values[0], values[-1]) if values else ()


def _outline(texels, opaque, views, at):
    if opaque[at]:
        return
    for v in views:
        if v[0][at] is not None:
            c = v[0][at]
            texels[at], opaque[at] = 0xFF000000 | c[0] << 16 | c[1] << 8 | c[2], True
            return


def planes(half_width, rect, z_range, normal, node):
    """the quads: (positions, uvs, normals, triangles) of PLANES vertical planes through the axis, each
    (u0, v0) top left"""
    u0, v0, u1, v1 = rect
    z0, z1 = z_range
    positions, uvs, triangles = [], [], []
    for k in range(PLANES):
        a = math.radians(k * 180.0 / PLANES)
        right = (math.sin(a), -math.cos(a))
        base = len(positions)
        for u, v, along, z in ((u0, v0, -half_width, z1), (u1, v0, half_width, z1),
                               (u0, v1, -half_width, z0), (u1, v1, half_width, z0)):
            positions.append((along * right[0], along * right[1], z))
            uvs.append((u, v))
        triangles += [(base, base + 2, base + 1), (base + 1, base + 2, base + 3)]
    return positions, uvs, [normal] * len(positions), triangles


# ---------- the check

def silhouette_short(leaf, bark_parts, plane_part, tree_pixels, radius):
    """(rows short, largest in pixels) over AZIMUTHS at a size where the tree is tree_pixels tall: the rows' and
    columns' first and last drawn pixel of the cards (and the bark) that the planes' (and the bark) fall inside of"""
    points = [p for part in [leaf] + bark_parts for p in part.positions]
    z0, z1 = min(p[2] for p in points), max(p[2] for p in points)
    middle = (0.0, 0.0, (z0 + z1) / 2)
    sphere = tree_pixels / ((z1 - z0) / (2 * radius))
    focal = FOCAL_HALF
    distance = focal * 2 * radius / sphere
    width, height = int(tree_pixels * 0.55) + 16, int(tree_pixels * 1.04) + 10
    today = [(p.positions, p.normals, p.uvs, p.triangles, p.texture) for p in [leaf] + bark_parts]
    far = [(p.positions, p.normals, p.uvs, p.triangles, p.texture) for p in bark_parts + [plane_part]]
    worst, short_rows = 0, 0
    for az in AZIMUTHS:
        view = look(middle, distance, az, 0.0)
        _, a = raster(today, view, focal, width, height, 2)
        _, b = raster(far, view, focal, width, height, 2)
        for lines_a, lines_b in ((_row_extents(a, width, height), _row_extents(b, width, height)),
                                 (_row_extents(_transpose(a, width, height), height, width),
                                  _row_extents(_transpose(b, width, height), height, width))):
            for ea, eb in zip(lines_a, lines_b):
                if ea is None:
                    continue
                short = (ea[1] - ea[0] + 1) if eb is None else max(0, eb[0] - ea[0]) + max(0, ea[1] - eb[1])
                if short > 0:
                    short_rows += 1
                    worst = max(worst, short)
    return short_rows / len(AZIMUTHS), worst


def _row_extents(samples, width, height):
    out = []
    for y in range(height):
        xs = [x for x in range(width) if samples[y * width + x]]
        out.append((xs[0], xs[-1]) if xs else None)
    return out


def _transpose(samples, width, height):
    return [samples[y * width + x] for x in range(width) for y in range(height)]


# ---------- the plan

def stage(xmap, log=print):
    """(the map with the pictures' pixels appended as one A8R8G8B8 bitmap's, plan): plan = {"atlas": (file offset,
    width, height, format), "models": {model tag name: {...}}}, or (xmap, None) where no model qualifies"""
    from . import fp_redesign
    from .xbox_map import XboxMap
    reader = geometry.Reader(xmap)
    see_cache, tex_cache = {}, {}
    chosen = []
    covers = tiers.cover_models(xmap)          # (the models scenery draws: the largest bounding diameter)
    for instance in xmap.tags_of("mode"):
        if trim.FIRST_PERSON.search(instance.name) or instance.offset < 0 or instance.offset not in covers:
            continue
        parts = read_model(xmap, reader, instance, see_cache, tex_cache)
        if not parts:
            continue
        leaf, why = qualifies(xmap, parts)
        if leaf is None:
            continue
        chosen.append((instance, parts, leaf))
    if not chosen:
        return xmap, None
    models, pictures = {}, []
    for instance, parts, leaf in chosen:
        bark = [p for p in parts if p is not leaf]
        points = [p for part in parts for p in part.positions]
        z0, z1 = min(p[2] for p in points), max(p[2] for p in points)
        texels, rect, half_width = bake(leaf, (z0, z1))
        # (the cards' mean normal, not made a unit vector: a vertex's diffuse light is linear in its normal, so a normal
        # that short lights the planes as the cards' average (their normals point every way; a unit one lit them as
        # the brightest)
        mean = tuple(sum(n[k] for n in leaf.normals) / len(leaf.normals) for k in range(3))
        positions, uvs, normals, triangles = planes(half_width, rect, (z0, z1), mean, 0)
        radius = covers[instance.offset] / 2.0
        tree_height = z1 - z0
        plane = type("Plane", (), {})()
        plane.positions, plane.normals = positions, normals
        plane.uvs, plane.triangles = [(u, v) for u, v in uvs], triangles
        plane.texture = (PICTURE[0], PICTURE[1], texels)
        # (the largest tree height, of LIMIT_TREE_PIXELS and the steps below it, up to which the silhouette is not short)
        limit, rows, worst = 0.0, 0.0, 0
        for size in TREE_STEPS:
            rows_here, worst_here = silhouette_short(leaf, bark, plane, size, radius)
            if worst_here > SHORT_LIMIT:
                break
            limit, rows, worst = size, rows_here, max(worst, worst_here)
        pictures.append(texels)
        sphere_limit = limit / (tree_height / (2 * radius)) if limit else 0.0
        cutoff = sphere_limit / (1.0 + HYSTERESIS) * SPLIT_SCALE
        log(f"trim: --trim-pine-far: {instance.name}: {len(leaf.positions)} vertices of {len(cards_of(leaf))} cards -> "
            f"{len(positions)} vertices of {PLANES} planes; drawn under {cutoff:.0f} px (up to a tree {limit:.0f} px tall; "
            f"there {rows:.1f} rows short a view, at most {worst} px)")
        if not limit:
            log(f"trim: --trim-pine-far: {instance.name} keeps today's model (its silhouette falls short even at a tree "
                f"{TREE_STEPS[0]:.0f} px tall)")
            pictures.pop()
            continue
        index = len(pictures) - 1
        models[instance.name] = {"leaf": leaf.at, "head": leaf.shader_index, "rect": rect, "slot": index,
                                 "positions": positions, "uvs": uvs, "normals": normals, "triangles": triangles,
                                 "cutoff": cutoff, "skin": leaf.skins[0] if leaf.skins else (0, 0, 255), "uv scale": leaf.uv_scale,
                                 "bitmap": leaf.shader}
    if not models:
        return xmap, None
    # (the atlas: the pictures side by side, a power of two wide)
    width = 1
    while width < PICTURE[0] * len(pictures):
        width *= 2
    texels = [0] * (width * PICTURE[1])
    for slot, picture in enumerate(pictures):
        for y in range(PICTURE[1]):
            for x in range(PICTURE[0]):
                texels[y * width + slot * PICTURE[0] + x] = picture[y * PICTURE[0] + x]
    for name, model in models.items():
        u0, v0, u1, v1 = model["rect"]
        scale, shift = PICTURE[0] / width, model["slot"] * PICTURE[0] / width
        model["uvs"] = [(shift + u * scale, v) for u, v in model["uvs"]]
    data = bytearray(xmap.data)
    data += bytes(-len(data) % fp_redesign.PIXEL_ALIGNMENT)
    offset = len(data)
    data += fp_redesign.swizzled_argb(width, PICTURE[1], texels)
    data += bytes(-len(data) % fp_redesign.PIXEL_ALIGNMENT)
    struct.pack_into("<I", data, 8, len(data))
    return XboxMap(xmap.path, data), {"atlas": (offset, width, PICTURE[1], fp_redesign.FORMAT_A8R8G8B8), "models": models}


def vertices(model):
    """(vertex bytes, count, strip) of a model's planes, model_compressed vertices"""
    from . import fp_bake
    records = bytearray()
    node0, node1, weight = model["skin"]
    su, sv = model["uv scale"]
    for (x, y, z), (u, v), n in zip(model["positions"], model["uvs"], model["normals"]):
        # (the texture coordinate over the model's base_map_scale: the game multiplies the decoded pair by it)
        uu, vv = (max(-32768, min(32767, int(round((c / s * 65535.0 - 1.0) / 2.0)))) for c, s in ((u, su), (v, sv)))
        records += mesh_simplify.VERTEX.pack(x, y, z, fp_bake.normal_pack(n), 0, 0, uu, vv, 3 * node0, 3 * node1,
                                             int(round(weight * 32767.0 / 255.0)))
    return bytes(records), len(model["positions"]), mesh_simplify.stripify(model["triangles"])

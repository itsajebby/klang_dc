"""The structure's static glows baked into the lightmaps (phase N69; the
user, 2026-11-04: "bake the wall lights and other similar effects";
the working rules, "an equivalent before a cut").

A structure material drawn by a transparent shader (generic or chicago)
whose blend adds (the light strips, ring panels and green lights on
Carousel's walls) is drawn after the opaque pass, every frame, in every
view: each piece's vertices through the transparent kernel, each draw's
set-up. Where a piece lies on an opaque wall and its shader does not
move, what it adds is the same from every angle, so it can be added to the
wall's lightmap once, offline, and the piece left out.

Each transparent material's surfaces are joined by shared vertices into
pieces (as dc_transparent_hidden.c's units). A piece is classed:

- **(a) baked**: blend add, its shader still (no map or stage-colour
  animation, no fade by angle, its first map not on the screen nor scaled
  by distance), and every sample of every triangle within WALL_DISTANCE of
  a parallel opaque structure surface that faces it (not alpha tested, a
  lightmap page drawn) and inside that surface;
- **(b) animated**: the shader moves (a scrolling or flickering map, a
  stage colour that animates): kept;
- **(c) in the air**: some of it is not on a wall (the cones, the shafts of
  light): kept; baking it into what is behind would be right from one
  angle only;
- (v) view-dependent: faded by angle, or screen-space: kept;
- **(i) invisible**: its shader adds black at every texel of its maps
  (adds_nothing): the maps' light emitters for the lightmaps' radiosity
  (the cones, the black lights, the green lights). Drawn, it changes no
  pixel, on the Xbox as on the console; --trim-glow-invisible leaves it
  out (bit 29, MARK_AIR): cut tier 1.

The bake: each lightmap texel the baked pieces cover takes what the piece
adds there, the shader's colour (its stages emulated: nv2a_combiners, at
the maps' texels under the piece, SUPER x SUPER samples a texel) divided by
what multiplies the lightmap in the wall's draw (its material colour and
its base map's mean, as reflection_bake.py's unlit share), added to the
texel (r5g6b5, clamped at 1: the share clamped is reported). Overlapping
pieces add, as the blend did.

The piece is then left out: each subcluster's reference to a baked surface
has bit 28 set (MARK_WALL), which structure_visibility.c's walk and
masks skip as "a surface index that is no surface", as every reader of the
references does (dc_transparent_hidden.c's ranges, the cluster lists). No
container or GEOM change; the console draws nothing more. The A/B build
(build.py --glow-bake-ab) reads the bits back and draws the pieces in its
baseline windows (bit 29 marks class (b), (c) and (v) pieces left out to
size them, bit 30 the triangles a cone's beam does not use).

What the bake cannot keep: the glow's detail finer than a lightmap texel
(a strip narrower than a texel becomes a band of its mean), and a glow
brighter than the lightmap can add over a dark base map (clamped).
"""

import math
import struct
from collections import defaultdict

from . import geometry as G
from . import materials as M
from .xbox_map import group_name

# a subcluster's reference to a surface left out, by why (the A/B build
# tells them apart; every other reader skips any as no surface)
MARK_WALL = 1 << 28    # a class (a) piece (baked, or left out to size it)
MARK_AIR = 1 << 29     # a class (b), (c) or (v) piece left out (sizing)
MARK_BEAM = 1 << 30    # a cone's triangles its beam does not use
SURFACE_BAKED = MARK_WALL
BLEND_ADD = 3
# how far off its wall a piece may sit (world units; Carousel's panels sit
# 0.014-0.033 off), and how parallel (the normals' dot)
WALL_DISTANCE = 0.08
WALL_PARALLEL = 0.9
# a sample this far outside the wall's triangle (world units) is still on it
WALL_EDGE = 0.02
# a texel's samples a side
SUPER = 4
# the wall's lightmap multiplier is taken as no darker than this
MULTIPLIER_FLOOR = 0.05
GRID = 1.0
# what a texel the glow takes past 1 keeps: "channel", each channel clamped
# (the most light, its hue toward the wall's own), or "hue", the added light
# scaled down evenly (its hue, less light)
CLAMP = "channel"

# struct structure_bsp, clusters and subclusters (structure_visibility.c)
SBSP_CLUSTERS, CLUSTER_SIZE = 0x134, 0x68
CLUSTER_SUBCLUSTERS = 0x34
SUBCLUSTER_SIZE, SUBCLUSTER_SURFACES = 0x24, 0x18
# struct shader_environment
SENV_FLAGS, SENV_ALPHA_TESTED = 0x28, 1
SENV_BASE_MAP, SENV_MATERIAL_COLOR = 0x88, 0x10C
# a generic map's flags: u and v clamped
MAP_U_CLAMPED, MAP_V_CLAMPED = 1 << 1, 1 << 2
FUNCTION_ONE, FUNCTION_ZERO = 0, 1


def _sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def _cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def _dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


class Triangle:
    __slots__ = ("points", "normal", "area", "surface", "uvs", "luvs", "material")

    def __init__(self, points, normal, area, surface, uvs, luvs, material):
        self.points, self.normal, self.area, self.surface = points, normal, area, surface
        self.uvs, self.luvs, self.material = uvs, luvs, material


def _triangle(positions, uvs, luvs, t, surface, material):
    a, b, c = positions[t[0]], positions[t[1]], positions[t[2]]
    n = _cross(_sub(b, a), _sub(c, a))
    length = math.sqrt(_dot(n, n))
    if length == 0:
        return None
    return Triangle((a, b, c), (n[0] / length, n[1] / length, n[2] / length), length / 2, surface,
                    (uvs[t[0]], uvs[t[1]], uvs[t[2]]),
                    (luvs[t[0]], luvs[t[1]], luvs[t[2]]) if luvs else None, material)


class Material:
    """one structure material of a BSP"""

    def __init__(self, region, at, shader, group, page, positions, uvs, luvs, triangles, surfaces):
        self.region, self.at, self.shader, self.group, self.page = region, at, shader, group, page
        self.positions, self.uvs, self.luvs, self.triangles, self.surfaces = positions, uvs, luvs, triangles, surfaces


def materials_of(xmap):
    """every structure material of every BSP: (region, root, [Material])"""
    reader, data = G.Reader(xmap), xmap.data
    result = []
    for region in range(1, len(reader.regions)):
        file_offset, base, _ = reader.regions[region]
        root = file_offset + G.u32(data, file_offset) - base
        bitmaps = struct.unpack_from("<i", data, root + 12)[0]
        surfaces = [struct.unpack_from("<3H", data, at) for at in reader.block(region, root + G.SBSP_SURFACES, 6)]
        found = []
        for lightmap in reader.block(region, root + G.SBSP_LIGHTMAPS, G.LIGHTMAP_SIZE):
            bitmap_index = struct.unpack_from("<h", data, lightmap)[0]
            for at in reader.block(region, lightmap + G.LIGHTMAP_MATERIALS, G.MATERIAL_SIZE):
                shader = reader.tag(G.u32(data, at + G.MATERIAL_SHADER))
                if shader is None:
                    continue
                first = G.i32(data, at + G.MATERIAL_FIRST_SURFACE)
                count = G.i32(data, at + G.MATERIAL_SURFACE_COUNT)
                vertex_count = G.i32(data, at + G.MATERIAL_VERTICES + G.BUFFER_COUNT)
                lightmap_type = struct.unpack_from("<h", data, at + G.MATERIAL_LIGHTMAP_VERTICES + G.BUFFER_TYPE)[0]
                lightmap_count = G.i32(data, at + G.MATERIAL_LIGHTMAP_VERTICES + G.BUFFER_COUNT)
                if vertex_count <= 0 or count <= 0:
                    continue
                try:
                    vertices = reader.buffer_data(region, at + G.MATERIAL_VERTICES)
                except (ValueError, struct.error):
                    continue
                positions, uvs = [], []
                for index in range(vertex_count):
                    x, y, z, _, _, _, u, v = G.ENVIRONMENT_VERTEX.unpack_from(data, vertices + index * 32)
                    positions.append((x, y, z))
                    uvs.append((u, v))
                luvs = None
                if lightmap_type == G.VERTEX_TYPE_LIGHTMAP and lightmap_count >= vertex_count and bitmap_index >= 0:
                    lightmaps = reader.buffer_data(region, at + G.MATERIAL_LIGHTMAP_VERTICES)
                    luvs = [G.LIGHTMAP_VERTEX.unpack_from(data, lightmaps + index * 8)[1:] for index in range(vertex_count)]
                triangles, numbers = [], []
                for index in range(count):
                    a, b, c = surfaces[first + index]
                    if a == b or b == c or a == c or max(a, b, c) >= vertex_count:
                        continue
                    triangles.append((a, b, c))
                    numbers.append(first + index)
                page = ((bitmaps & 0xFFFF), bitmap_index) if bitmaps != -1 and bitmap_index >= 0 else None
                found.append(Material(region, at, shader, group_name(shader.group), page, positions, uvs, luvs,
                                      triangles, numbers))
        result.append((region, root, found))
    return result


# ---------- the shaders

class Glow:
    """a transparent shader's facts for the bake"""

    def __init__(self, xmap, tag):
        generic = group_name(tag.group) == "sotr"
        self.tag, self.generic = tag, generic
        self.shader = M.read_transparent(xmap, tag, generic)
        d = xmap.data
        size, bitmap_at = (M.GENERIC_MAP_SIZE, M.GENERIC_MAP_BITMAP) if generic else (M.CHICAGO_MAP_SIZE,
                                                                                       M.CHICAGO_MAP_BITMAP)
        scale_at, animation_at = (M.GENERIC_MAP_SCALE, M.GENERIC_MAP_ANIMATION) if generic else (
            M.CHICAGO_MAP_SCALE, M.CHICAGO_MAP_ANIMATION)
        self.maps, self.moves = [], []
        for m in xmap.block(tag.offset + M.TRANSPARENT_MAPS, size)[:4]:
            flags = struct.unpack_from("<H", d, m)[0]
            u_scale, v_scale, u_offset, v_offset, rotation = struct.unpack_from("<5f", d, m + scale_at)
            animation = struct.unpack_from("<hhfffhhfffhhfff", d, m + animation_at)
            for k, name in ((0, "u"), (5, "v"), (10, "rotation")):
                source, function, period, _, scale = animation[k:k + 5]
                if scale != 0 and ((function not in (FUNCTION_ONE, FUNCTION_ZERO) and period != 0) or 0 < source < 5):
                    self.moves.append(f"its map's {name} animates")
            bitmap = struct.unpack_from("<i", d, m + bitmap_at + M.TAG_REFERENCE_INDEX)[0]
            self.maps.append((bitmap & 0xFFFF if bitmap != -1 else None, u_scale or 1.0, v_scale or 1.0, u_offset,
                              v_offset, rotation, bool(flags & MAP_U_CLAMPED), bool(flags & MAP_V_CLAMPED)))
        if generic:
            self.config, animated = M.generic_config(xmap, self.shader, False)
            for s in self.shader.stages[:M.GENERIC_MAXIMUM_STAGES]:
                stage_flags = struct.unpack_from("<H", d, s)[0]
                source = struct.unpack_from("<h", d, s + 4)[0]
                if struct.unpack_from("<4f", d, s + 0x0C) != struct.unpack_from("<4f", d, s + 0x1C) or \
                        0 < source < 5 or stage_flags & M.GENERIC_STAGE_A_OUT_CONTROLS_COLOR0:
                    self.moves.append("a stage's colour animates")
                    break
        else:
            self.config = M.chicago_config(xmap, self.shader, tag)
        self.view = []
        if self.shader.fade_mode:
            self.view.append("faded by the angle it is seen at")
        if self.shader.flags & (M.TRANSPARENT_FLAG_FIRST_MAP_SCREEN | M.TRANSPARENT_FLAG_SCALE_FIRST_MAP_WITH_DISTANCE):
            self.view.append("its first map on the screen or scaled with distance")
        self.memo = {}

    def colour(self, texels):
        """what the shader adds at these maps' texels ([r, g, b, a] each)"""
        key = tuple(tuple(t) for t in texels)
        got = self.memo.get(key)
        if got is None:
            import nv2a_combiners as nv2a
            white = [1.0, 1.0, 1.0, 1.0]
            out = nv2a.evaluate(self.config, white, white, list(texels) + [[0.0] * 4] * (4 - len(texels)))
            got = self.memo[key] = out[:3]
        return got


class Textures:
    """the maps' level-0 texels, decoded once"""

    def __init__(self, xmap):
        from .xbox_bitmaps import bitmaps_of
        self.xmap = xmap
        self.found = {}
        for bitmap in bitmaps_of(xmap):
            if bitmap.bitmap_index == 0 and bitmap.tag_index not in self.found:
                self.found[bitmap.tag_index] = bitmap
        self.decoded = {}

    def get(self, tag_index):
        if tag_index not in self.decoded:
            from .xbox_bitmaps import decode_level
            bitmap = self.found.get(tag_index)
            got = None
            if bitmap and not bitmap.problem(len(self.xmap.data)):
                try:
                    w, h, texels = decode_level(self.xmap.data, bitmap, 0)
                    got = (w, h, [[(t >> 16 & 255) / 255.0, (t >> 8 & 255) / 255.0, (t & 255) / 255.0,
                                   (t >> 24 & 255) / 255.0] for t in texels])
                except (ValueError, IndexError, StopIteration):
                    got = None
            self.decoded[tag_index] = got
        return self.decoded[tag_index]

    def mean(self, tag_index):
        got = self.get(tag_index)
        if not got:
            return [0.5, 0.5, 0.5]
        texels = got[2]
        return [sum(t[c] for t in texels) / len(texels) for c in range(3)]


def _sample(texture, u, v, u_clamped, v_clamped):
    """bilinear, as the Xbox filters"""
    w, h, texels = texture
    x, y = u * w - 0.5, v * h - 0.5
    x0, y0 = math.floor(x), math.floor(y)
    fx, fy = x - x0, y - y0

    def at(px, py):
        px = min(max(px, 0), w - 1) if u_clamped else px % w
        py = min(max(py, 0), h - 1) if v_clamped else py % h
        return texels[py * w + px]

    a, b, c, d = at(x0, y0), at(x0 + 1, y0), at(x0, y0 + 1), at(x0 + 1, y0 + 1)
    # (quantised, so the shader's memo finds repeats)
    return [round(((a[k] * (1 - fx) + b[k] * fx) * (1 - fy) + (c[k] * (1 - fx) + d[k] * fx) * fy) * 64) / 64
            for k in range(4)]


# ---------- what adds nothing

# the most texel combinations tried; a shader with more is taken to add
# something (the multiplayer maps' invisible ones have one 8x8 map)
NOTHING_COMBINATIONS = 20000


def _texel_set(xmap, tag_index, cache={}):
    """every texel value of every level of a bitmap tag's bitmaps, as
    [r, g, b, a] in 0..1, or None if one cannot be decoded"""
    key = (id(xmap), tag_index)
    if key not in cache:
        from .xbox_bitmaps import bitmaps_of, decode_level
        values = set()
        found = [b for b in bitmaps_of(xmap) if b.tag_index == tag_index]
        ok = bool(found)
        for bitmap in found:
            if bitmap.problem(len(xmap.data)):
                ok = False
                break
            for level in range(bitmap.levels):
                for layer in range(bitmap.layers):
                    try:
                        values |= set(decode_level(xmap.data, bitmap, level, layer)[2])
                    except (ValueError, IndexError, StopIteration):
                        ok = False
        cache[key] = [[(t >> 16 & 255) / 255.0, (t >> 8 & 255) / 255.0, (t & 255) / 255.0, (t >> 24 & 255) / 255.0]
                      for t in values] if ok else None
    return cache[key]


def adds_nothing(xmap, glow):
    """an additive shader whose colour is black at every combination of its
    maps' texels (every level, every bitmap of the tag), its stages' colours
    still: drawn, it leaves every pixel as it was, on the Xbox as here (the
    multiplayer maps' light emitters for the lightmaps' radiosity: the cones,
    the black lights, the green lights)"""
    if glow.shader.blend != BLEND_ADD or glow.moves:
        return False
    sets = []
    for m in glow.maps:
        if m[0] is None:
            sets.append([[0.0, 0.0, 0.0, 0.0]])
            continue
        texels = _texel_set(xmap, m[0])
        if not texels:
            return False
        sets.append(texels)
    if not sets:
        sets = [[[0.0, 0.0, 0.0, 0.0]]]
    total = 1
    for texels in sets:
        total *= len(texels)
    if total > NOTHING_COMBINATIONS:
        return False
    import itertools
    return all(max(glow.colour(list(combo))) <= 0.5 / 255.0 for combo in itertools.product(*sets))


# ---------- the classes

def _units(material):
    """the material's triangles joined by shared vertices (or positions) into pieces: lists of triangle indices"""
    parent = list(range(len(material.positions)))

    def find(x):
        while parent[x] != x:
            parent[x] = parent[parent[x]]
            x = parent[x]
        return x

    by_position = {}
    for index, p in enumerate(material.positions):
        key = (round(p[0], 4), round(p[1], 4), round(p[2], 4))
        other = by_position.setdefault(key, index)
        if other != index:
            parent[find(index)] = find(other)
    for a, b, c in material.triangles:
        parent[find(b)] = find(a)
        parent[find(c)] = find(a)
    pieces = defaultdict(list)
    for index, t in enumerate(material.triangles):
        pieces[find(t[0])].append(index)
    return list(pieces.values())


class Walls:
    """the opaque structure triangles a glow may lie on, by grid cell"""

    def __init__(self, materials, xmap):
        self.triangles = []
        self.cells = defaultdict(list)
        for material in materials:
            if material.group != "senv" or material.luvs is None or material.page is None:
                continue
            if struct.unpack_from("<H", xmap.data, material.shader.offset + SENV_FLAGS)[0] & SENV_ALPHA_TESTED:
                continue
            for t, surface in zip(material.triangles, material.surfaces):
                tri = _triangle(material.positions, material.uvs, material.luvs, t, surface, material)
                if tri is None:
                    continue
                index = len(self.triangles)
                self.triangles.append(tri)
                lo = [math.floor((min(p[k] for p in tri.points) - WALL_DISTANCE) / GRID) for k in range(3)]
                hi = [math.floor((max(p[k] for p in tri.points) + WALL_DISTANCE) / GRID) for k in range(3)]
                for x in range(lo[0], hi[0] + 1):
                    for y in range(lo[1], hi[1] + 1):
                        for z in range(lo[2], hi[2] + 1):
                            self.cells[(x, y, z)].append(index)

    def under(self, point, normal):
        """the walls a point lies on: (distance, wall) sorted nearest first"""
        found = []
        cell = tuple(math.floor(point[k] / GRID) for k in range(3))
        for index in self.cells.get(cell, ()):
            wall = self.triangles[index]
            if _dot(normal, wall.normal) < WALL_PARALLEL and _dot(normal, wall.normal) > -WALL_PARALLEL:
                continue
            # (in front of the wall's face, within the distance: the game's
            # triangles are wound clockwise, so the cross product of their
            # edges points into the wall)
            distance = -_dot(_sub(point, wall.points[0]), wall.normal)
            if not -0.005 <= distance <= WALL_DISTANCE:
                continue
            if _inside(point, wall, WALL_EDGE):
                found.append((distance, wall))
        found.sort(key=lambda entry: entry[0])
        return found


def _inside(point, tri, tolerance):
    a, b, c = tri.points
    for p, q in ((a, b), (b, c), (c, a)):
        edge = _sub(q, p)
        length = math.sqrt(_dot(edge, edge)) or 1.0
        if _dot(_cross(edge, _sub(point, p)), tri.normal) / length < -tolerance:
            return False
    return True


def _samples(tri):
    a, b, c = tri.points
    centre = tuple((a[k] + b[k] + c[k]) / 3 for k in range(3))
    points = [centre]
    for p in (a, b, c):
        points.append(tuple(p[k] * 0.8 + centre[k] * 0.2 for k in range(3)))
    for p, q in ((a, b), (b, c), (c, a)):
        points.append(tuple((p[k] + q[k]) * 0.4 + centre[k] * 0.2 for k in range(3)))
    return points


def classify(xmap, hide=()):
    """each transparent structure material's pieces, classed: a list of dicts
    (one a shader), the baked pieces' triangles by region, and the walls by
    region"""
    rows, baked, walls_by_region, hidden = {}, defaultdict(list), {}, defaultdict(list)
    glows = {}
    for region, root, materials in materials_of(xmap):
        walls = walls_by_region[region] = Walls(materials, xmap)
        for material in materials:
            if material.group not in ("sotr", "schi", "scex"):
                if material.group != "senv":
                    row = rows.setdefault(material.shader.index, dict(
                        name=material.shader.name, group=material.group, blend="-", pieces=defaultdict(int),
                        triangles=defaultdict(int), area=defaultdict(float), why=[]))
                    row["pieces"]["other"] += 1
                    row["triangles"]["other"] += len(material.triangles)
                continue
            glow = glows.get(material.shader.index)
            if glow is None:
                glow = glows[material.shader.index] = Glow(xmap, material.shader)
                glow.nothing = adds_nothing(xmap, glow)
            blend = glow.shader.blend
            row = rows.setdefault(material.shader.index, dict(
                name=material.shader.name, group=material.group,
                blend=M.FRAMEBUFFER[blend][0] if 0 <= blend < len(M.FRAMEBUFFER) else str(blend),
                pieces=defaultdict(int), triangles=defaultdict(int), area=defaultdict(float),
                why=sorted(set(glow.moves + glow.view)), glow=glow))
            for piece in _units(material):
                tris = [_triangle(material.positions, material.uvs, None, material.triangles[i],
                                  material.surfaces[i], material) for i in piece]
                tris = [t for t in tris if t]
                if not tris:
                    continue
                if blend != BLEND_ADD:
                    kind = "other blend"
                elif glow.nothing:
                    kind = "i"
                elif glow.moves:
                    kind = "b"
                elif glow.view:
                    kind = "v"
                else:
                    on = all(walls.under(p, t.normal) for t in tris for p in _samples(t))
                    kind = "a" if on else "c"
                row["pieces"][kind] += 1
                row["triangles"][kind] += len(tris)
                row["area"][kind] += sum(t.area for t in tris)
                if kind == "a":
                    baked[region].append((tris, glow))
                elif kind in hide:
                    # (sizing only: left out, not baked)
                    hidden[region].append((tris, glow))
    if hide:
        return list(rows.values()), baked, walls_by_region, hidden
    return list(rows.values()), baked, walls_by_region


# ---------- the bake

def _barycentric_2d(p, a, b, c):
    det = (b[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (b[1] - a[1])
    if det == 0:
        return None
    l1 = ((p[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (p[1] - a[1])) / det
    l2 = ((b[0] - a[0]) * (p[1] - a[1]) - (p[0] - a[0]) * (b[1] - a[1])) / det
    return 1 - l1 - l2, l1, l2


def _plane_axes(tri):
    """two axes in the triangle's plane: a point's 2D coordinates"""
    n = tri.normal
    u = _sub(tri.points[1], tri.points[0])
    length = math.sqrt(_dot(u, u))
    u = (u[0] / length, u[1] / length, u[2] / length)
    v = _cross(n, u)
    return u, v


def _texel_uv(luv, width, height):
    # (the Xbox's int16 lightmap coordinates, as reflection_bake.py reads them)
    return ((luv[0] * 2 + 1) / 65535.0 * width, (luv[1] * 2 + 1) / 65535.0 * height)


def bake(xmap, baked, walls_by_region, textures=None, stats=None):
    """{(lightmap tag, bitmap index): {texel index: [r, g, b]}}: what the
    baked pieces add to each lightmap texel (the framebuffer's colour they
    added, over what multiplies the lightmap in the wall's draw)"""
    from .xbox_bitmaps import bitmaps_of
    textures = textures or Textures(xmap)
    multiplier = {}
    found = {(b.tag_index, b.bitmap_index): b for b in bitmaps_of(xmap)}
    pages = defaultdict(dict)
    for region, pieces in baked.items():
        walls_here = walls_by_region[region]
        for tris, glow in pieces:
            maps = [(textures.get(m[0]) if m[0] is not None else None,) + m[1:] for m in glow.maps]
            for tri in tris:
                walls = {}
                for p in _samples(tri):
                    for _, wall in walls_here.under(p, tri.normal):
                        walls[id(wall)] = wall
                ux, vx = _plane_axes(tri)
                a2 = [(_dot(p, ux), _dot(p, vx)) for p in tri.points]
                # (this triangle's glow by texel: a texel two walls give, the larger)
                mine = defaultdict(dict)
                for wall in walls.values():
                    page = wall.material.page
                    bitmap = found.get(page)
                    if not bitmap:
                        continue
                    width, height = bitmap.width, bitmap.height
                    lt = [_texel_uv(luv, width, height) for luv in wall.luvs]
                    if _barycentric_2d((0.0, 0.0), *lt) is None:
                        continue
                    x0 = max(int(math.floor(min(p[0] for p in lt))) - 1, 0)
                    x1 = min(int(math.floor(max(p[0] for p in lt))) + 1, width - 1)
                    y0 = max(int(math.floor(min(p[1] for p in lt))) - 1, 0)
                    y1 = min(int(math.floor(max(p[1] for p in lt))) + 1, height - 1)
                    out = mine[page]
                    shader = wall.material.shader
                    if shader.index not in multiplier:
                        multiplier[shader.index] = wall_multiplier(xmap, shader, textures)
                    scale = multiplier[shader.index]
                    for y in range(y0, y1 + 1):
                        for x in range(x0, x1 + 1):
                            # (texels within a texel of the wall's triangle: the bilinear filter's edge)
                            if not _near((x + 0.5, y + 0.5), lt, 1.0):
                                continue
                            total = [0.0, 0.0, 0.0]
                            hits = 0
                            for sy in range(SUPER):
                                for sx in range(SUPER):
                                    l = _barycentric_2d((x + (sx + 0.5) / SUPER, y + (sy + 0.5) / SUPER), *lt)
                                    point = tuple(sum(l[i] * wall.points[i][k] for i in range(3)) for k in range(3))
                                    q = _barycentric_2d((_dot(point, ux), _dot(point, vx)), *a2)
                                    if q is None or min(q) < 0:
                                        continue
                                    hits += 1
                                    u = sum(q[i] * tri.uvs[i][0] for i in range(3))
                                    v = sum(q[i] * tri.uvs[i][1] for i in range(3))
                                    sampled = [_sample(texture, u * us + uo, v * vs + vo, uc, vc) if texture
                                               else [0.0, 0.0, 0.0, 0.0] for texture, us, vs, uo, vo, _, uc, vc in maps]
                                    colour = glow.colour(sampled)
                                    for k in range(3):
                                        total[k] += colour[k]
                            if hits:
                                value = [t / (SUPER * SUPER) / scale[k] for k, t in enumerate(total)]
                                have = out.get(y * width + x)
                                out[y * width + x] = value if have is None else [max(have[k], value[k]) for k in range(3)]
                for page, texels in mine.items():
                    out = pages[page]
                    for key, value in texels.items():
                        have = out.get(key)
                        out[key] = value if have is None else [have[k] + value[k] for k in range(3)]
    if stats is not None:
        stats["texels"] = sum(len(t) for t in pages.values())
    return pages


def wall_multiplier(xmap, shader, textures):
    """what multiplies a lightmap texel in an environment shader's draw: its
    material colour and its base map's mean (reflection_bake.py's unlit
    share; the detail map's neutral 1)"""
    d = xmap.data
    material = struct.unpack_from("<3f", d, shader.offset + SENV_MATERIAL_COLOR)
    base = struct.unpack_from("<i", d, shader.offset + SENV_BASE_MAP + M.TAG_REFERENCE_INDEX)[0]
    mean = textures.mean(base & 0xFFFF) if base != -1 else [1.0, 1.0, 1.0]
    return [max(material[k], MULTIPLIER_FLOOR) * max(mean[k], MULTIPLIER_FLOOR) for k in range(3)]


def lightmap_patches(xmap, pages, earlier=(), stats=None):
    """(file offset, bytes) of each lightmap level 0 so changed (r5g6b5,
    swizzled as the Xbox's), over the earlier patches of the same bytes
    (the reflection bake's), and the share of the added light clamped"""
    from .xbox_bitmaps import bitmaps_of, decode_level, swizzle_masks, _spread_table
    data = bytearray(xmap.data)
    for offset, blob in earlier:
        data[offset:offset + len(blob)] = blob
    found = {(b.tag_index, b.bitmap_index): b for b in bitmaps_of(xmap)}
    patches, added, clamped, skipped = [], 0.0, 0.0, 0
    for page, texels in pages.items():
        bitmap = found.get(page)
        if not bitmap or bitmap.format_name != "r5g6b5" or bitmap.linear or bitmap.compressed:
            skipped += 1
            continue
        width, height, decoded = decode_level(bytes(data), bitmap, 0)
        mask_x, mask_y, _ = swizzle_masks(width, height, 1)
        xs, ys = _spread_table(width, mask_x), _spread_table(height, mask_y)
        offset = next(o for f, level, o, size in bitmap.layout() if f == 0 and level == 0)
        out = bytearray(data[offset:offset + width * height * 2])
        for index, extra in texels.items():
            x, y = index % width, index // width
            t = decoded[index]
            have = [(t >> 16 & 0xFF) / 255.0, (t >> 8 & 0xFF) / 255.0, (t & 0xFF) / 255.0]
            if CLAMP == "hue" and any(have[k] + extra[k] > 1.0 for k in range(3)):
                # (the added light scaled down evenly until its brightest channel fits, so its hue is kept)
                scale = min((max(1.0 - have[k], 0.0) / extra[k]) for k in range(3) if extra[k] > 0)
                extra = [e * scale for e in extra]
            new = [have[k] + extra[k] for k in range(3)]
            for k in range(3):
                added += extra[k]
                clamped += max(new[k] - 1.0, 0.0)
            r, g, b = (min(255, round(255 * v)) for v in new)
            struct.pack_into("<H", out, (ys[y] + xs[x]) * 2, (r >> 3) << 11 | (g >> 2) << 5 | b >> 3)
        patches.append((offset, bytes(out)))
    if stats is not None:
        stats.update(pages=len(patches), pages_skipped=skipped,
                     clamped=round(clamped / added, 3) if added else 0.0)
    return patches


def surface_marks(xmap, baked, bit=MARK_WALL):
    """(region, offset in its region, bytes) for each subcluster's reference
    to a baked surface: its index with the bit"""
    return marks_of(xmap, {region: {tri.surface: bit for tris, _ in pieces for tri in tris}
                           for region, pieces in baked.items()})


def marks_of(xmap, surfaces_by_region):
    """(region, offset in its region, bytes) for each subcluster's reference
    to these surfaces ({region: {surface: bits}}): its index with the bits"""
    reader, data = G.Reader(xmap), xmap.data
    patches = []
    for region, surfaces in surfaces_by_region.items():
        if not surfaces:
            continue
        file_offset, base, _ = reader.regions[region]
        root = file_offset + G.u32(data, file_offset) - base
        for cluster in reader.block(region, root + SBSP_CLUSTERS, CLUSTER_SIZE):
            # (the clusters' own surface lists are grouped by material, and empty in every retail map)
            for at in [s + SUBCLUSTER_SURFACES for s in reader.block(region, cluster + CLUSTER_SUBCLUSTERS,
                                                                      SUBCLUSTER_SIZE)]:
                for reference in reader.block(region, at, 4):
                    index = struct.unpack_from("<i", data, reference)[0]
                    if index in surfaces:
                        patches.append((region, reference - file_offset, struct.pack("<i", index | surfaces[index])))
    return patches


def report(xmap, rows):
    lines = []
    for row in sorted(rows, key=lambda r: -sum(r["triangles"].values())):
        kinds = ", ".join(f"{kind}: {row['pieces'][kind]} pieces {row['triangles'][kind]} tris"
                          f"{' %.1f u2' % row['area'][kind] if kind in row['area'] else ''}"
                          for kind in sorted(row["pieces"]))
        why = f" ({'; '.join(row['why'])})" if row.get("why") else ""
        lines.append(f"{row['group']} {row['blend']:>8}  {row['name'].split(chr(92))[-1]}: {kinds}{why}")
    return lines


def _near(p, triangle, distance):
    for i in range(3):
        a, b = triangle[i], triangle[(i + 1) % 3]
        dx, dy = b[0] - a[0], b[1] - a[1]
        length = dx * dx + dy * dy
        t = 0.0 if length == 0 else max(0.0, min(1.0, ((p[0] - a[0]) * dx + (p[1] - a[1]) * dy) / length))
        ex, ey = a[0] + t * dx - p[0], a[1] + t * dy - p[1]
        if ex * ex + ey * ey <= distance * distance:
            return True
    l = _barycentric_2d(p, *triangle)
    return l is not None and min(l) >= 0


# ---------- the cones as beams (the user, 2026-11-04: "cones can be sized as a beam")

# a cone's sides kept: every BEAM_STEP'th corner of each ring
BEAM_STEP = 2
BEAM_LEAST_CORNERS = 8


def _rings(material, piece):
    """a piece that is a frustum of two rings of N corners about an axis (N >=
    BEAM_LEAST_CORNERS, its texture coordinates one point, as the cones'):
    (top corners, bottom corners) as lists of vertex indices in the order of
    their angle, matched, or None"""
    vertices = sorted({v for i in piece for v in material.triangles[i]})
    if len({(round(material.uvs[v][0], 4), round(material.uvs[v][1], 4)) for v in vertices}) != 1:
        return None
    unique = {}
    for v in vertices:
        unique.setdefault(tuple(round(c, 4) for c in material.positions[v]), v)
    points = list(unique.items())
    for axis in range(3):
        levels = defaultdict(list)
        for key, v in points:
            levels[round(key[axis], 2)].append((key, v))
        if len(levels) != 2:
            continue
        a, b = [k for k in range(3) if k != axis]
        rings = []
        for ring in levels.values():
            cx = sum(key[a] for key, _ in ring) / len(ring)
            cy = sum(key[b] for key, _ in ring) / len(ring)
            far = max(math.hypot(key[a] - cx, key[b] - cy) for key, _ in ring)
            # (a cap's centre, where it is a fan, left out of its ring)
            rings.append([(key, v) for key, v in ring if math.hypot(key[a] - cx, key[b] - cy) > 0.2 * far])
        if len(rings[0]) != len(rings[1]) or len(rings[0]) < BEAM_LEAST_CORNERS or len(rings[0]) % BEAM_STEP:
            continue
        ordered = []
        for ring in rings:
            cx = sum(key[a] for key, _ in ring) / len(ring)
            cy = sum(key[b] for key, _ in ring) / len(ring)
            ring = sorted(ring, key=lambda entry: math.atan2(entry[0][b] - cy, entry[0][a] - cx))
            radii = [math.hypot(key[a] - cx, key[b] - cy) for key, _ in ring]
            if min(radii) < 0.9 * max(radii) or min(radii) <= 0:
                break
            ordered.append(([v for _, v in ring], (cx, cy), [math.atan2(key[b] - cy, key[a] - cx) for key, _ in ring]))
        else:
            # (the rings' corners matched by angle)
            (top, _, angles_top), (bottom, _, angles_bottom) = ordered
            shift = min(range(len(bottom)), key=lambda s: abs(math.remainder(angles_bottom[s] - angles_top[0], 2 * math.pi)))
            bottom = bottom[shift:] + bottom[:shift]
            return top, bottom, axis, ordered[0][1], ordered[1][1]
    return None


def beam(material, piece):
    """the piece as a frustum of every BEAM_STEP'th corner: (its triangles as
    vertex triples, wound as the piece's, and {vertex: new position}: the
    kept corners pushed out so each ring's area is the same), or None"""
    found = _rings(material, piece)
    if not found:
        return None
    top, bottom, axis, centre_top, centre_bottom = found
    n = len(top)
    kept = n // BEAM_STEP
    # (the area of a regular polygon of n corners on a radius r: n/2 r^2 sin(2 pi/n))
    scale = math.sqrt((n * math.sin(2 * math.pi / n)) / (kept * math.sin(2 * math.pi / kept)))
    a, b = [k for k in range(3) if k != axis]
    moved = {}
    for ring, (cx, cy) in ((top, centre_top), (bottom, centre_bottom)):
        for v in ring[::BEAM_STEP]:
            p = list(material.positions[v])
            p[a] = cx + (p[a] - cx) * scale
            p[b] = cy + (p[b] - cy) * scale
            moved[v] = tuple(p)
    t, u = top[::BEAM_STEP], bottom[::BEAM_STEP]
    wanted = []
    for i in range(kept):
        j = (i + 1) % kept
        wanted += [(t[i], u[i], u[j]), (t[i], u[j], t[j])]
    for ring in (t, u):
        wanted += [(ring[0], ring[k], ring[k + 1]) for k in range(1, kept - 1)]
    # the winding: as most of the piece's triangles face out from its centre
    every = [material.positions[v] for i in piece for v in material.triangles[i]]
    centre = tuple(sum(p[k] for p in every) / len(every) for k in range(3))

    def outward(tri, positions):
        p0, p1, p2 = (positions(v) for v in tri)
        n_ = _cross(_sub(p1, p0), _sub(p2, p0))
        mid = tuple((p0[k] + p1[k] + p2[k]) / 3 for k in range(3))
        return _dot(n_, _sub(mid, centre)) > 0

    votes = sum(1 if outward(material.triangles[i], lambda v: material.positions[v]) else -1 for i in piece)
    want_out = votes > 0
    triangles = []
    for tri in wanted:
        if outward(tri, lambda v: moved.get(v, material.positions[v])) != want_out:
            tri = (tri[0], tri[2], tri[1])
        triangles.append(tri)
    if len(triangles) > len(piece):
        return None
    return triangles, moved


def beam_patches(xmap, materials_by_region, stats=None):
    """each cone (a class (c) piece of two rings) as a beam: (region, offset in
    its region, bytes) for the surfaces rewritten and the corners moved, and
    the pieces' left-over surfaces by region (to mark as left out)"""
    reader, data = G.Reader(xmap), xmap.data
    patches, left = [], defaultdict(set)
    before = after = cones = 0
    for region, root, materials in materials_by_region:
        file_offset = reader.regions[region][0]
        surfaces_at = reader.block(region, root + G.SBSP_SURFACES, 6)
        for material in materials:
            if material.group not in ("sotr", "schi", "scex"):
                continue
            glow = Glow(xmap, material.shader)
            if glow.shader.blend != BLEND_ADD or glow.moves or glow.view:
                continue
            vertices = reader.buffer_data(region, material.at + G.MATERIAL_VERTICES)
            for piece in _units(material):
                made = beam(material, piece)
                if not made:
                    continue
                triangles, moved = made
                cones += 1
                before += len(piece)
                after += len(triangles)
                for slot, tri in zip(piece, triangles):
                    surface = material.surfaces[slot]
                    patches.append((region, surfaces_at[surface] - file_offset, struct.pack("<3H", *tri)))
                for slot in piece[len(triangles):]:
                    left[region].add(material.surfaces[slot])
                for v, p in moved.items():
                    # (every vertex at a moved corner's place moves with it)
                    for w, q in enumerate(material.positions):
                        if q == material.positions[v]:
                            patches.append((region, vertices + w * 32 - file_offset, struct.pack("<3f", *p)))
    if stats is not None:
        stats.update(beams=cones, beam_triangles=[before, after])
    return patches, left

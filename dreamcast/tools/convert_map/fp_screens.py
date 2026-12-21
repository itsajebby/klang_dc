"""A redesigned first person's screens drawn opaque (phase FPS, an internal note;
an internal note, section 7; --trim-fp-screens-opaque).

Today a redesign keeps the Xbox's transparent screen parts beside its own opaque part: the assault rifle's `ar data`
and `icons` (display_fp), its two `numbers` digits (numbers_plate, 10 frames) and its `compass` (compass_plate, 8
frames by heading). Each is a chicago shader of one 2D map added to the frame buffer, drawn as a transparent group a
view. Additive light over a panel whose light is baked is the same picture pre-blended, so a level's screens become
one opaque part of the model, with one texture of its own, the composite (COMPOSITE_SIZE at each level, square):

- its left half, the plate: the panel under the screens (the level's redesign atlas, at the panel's light at
  PANEL_SCALE) with every static screen part added, clamped, as the PVR adds them (no fade);
- its right half, a grid of CELL_COLUMNS x CELL_ROWS cells, SLOT_CELLS a numeric part (a "slot"): cell
  slot * SLOT_CELLS + frame holds the plate under that part with the part's frame added. A slot's vertices take
  their frame-0 cell's coordinates; the game (build.py --fp-screens-opaque, dc_xbox_native.c's fp_screens) moves
  them to the frame's cell each draw, by the frame today's draw binds (the digit of the counter, the heading's
  octant). A slot is the k-th numeric chicago shader reference of the model's shaders block, in order, the
  game's rule too.

Each texel's place on the screens is (s, t) in the screens' plane, the same at every level; each part's
vertices lie on it, so a triangle's texture coordinates are an affine of its place, as its own map's are. The
part's triangles are the screens' own, in place: the slots' whole, the static parts' less the slots' hulls, so
none overlaps another. The screens drew with no depth test, over the panel where the panel stands above them
(its rim); the game draws the part a little nearer than it is (its 1/w scaled by FP_SCREENS_DEPTH_BIAS,
dc_xbox_native.c), which moves no pixel. The part is drawn unlit (the block's FLAG_SCREENS): its texels are the
pixels.

Standard library only.
"""

import math
import struct

from . import fp_redesign, geometry, images, mesh_simplify
from .materials import TRANSPARENT_BLEND, TRANSPARENT_FIRST_MAP_TYPE, TRANSPARENT_FLAGS, TRANSPARENT_MAPS, \
    CHICAGO_MAP_SIZE, CHICAGO_MAP_BITMAP, TRANSPARENT_FLAG_FIRST_MAP_SCREEN, TRANSPARENT_FLAG_NUMERIC
from .xbox_bitmaps import bitmaps_of, decode_level
from .xbox_map import group_name

# the composite's side at each level (the redesign's levels: 1 view A, 2 views C, 3-4 views D), its plate the left
# half, its cells the right half's grid (the game's rule: dc_xbox_native.c's FP_SCREENS_*)
COMPOSITE_SIZE = {"1": 256, "2": 128, "34": 128}
CELL_COLUMNS, CELL_ROWS, SLOT_CELLS = 4, 8, 10
# (the composite is mipmapped, as the screens' own maps are, so the PVR filters it as it filtered them: each cell and
# the plate keep a margin of an eighth of a cell a side, which the levels the first person reads do not cross)
MARGIN_SHARE = 8
SUPERSAMPLE = 3                 # samples a texel side: the screens' maps are minified several times over
# the panel's light under the screens: its pixel is the atlas texel times 2.0 (fp_redesign.SHADE) times the model's
# tint (dc_xbox_native.c's shade_tint_of); the composite is drawn unlit, so the plate holds it at this scale
PANEL_SCALE = 1.0
PANEL_REACH = 0.003             # metres: the panel surface sought within this height of the screens' plane
FACING = 0.2                    # the least cosine between a panel face's normal and the plane's
SHADE_BYTE = 127                # the composite's vertices' shade (the game's FLAG_SCREENS draw ignores it)
BLEND_ADD = 3                   # shader_transparent_chicago's framebuffer blend function: add


def parse(spec: str) -> dict:
    """--trim-fp-screens-opaque STEM[:LEVEL+LEVEL][,...] (a design's file name, the levels whose screens go opaque,
    "34+2" by default): {stem: (levels)}"""
    out = {}
    for item in [entry for entry in (spec or "").split(",") if entry]:
        stem, _, levels = item.partition(":")
        levels = tuple(levels.split("+")) if levels else ("34", "2")
        for level in levels:
            if level not in COMPOSITE_SIZE:
                raise SystemExit(f"--trim-fp-screens-opaque {item}: level {level} not one of {', '.join(COMPOSITE_SIZE)}")
        out[stem] = levels
    return out


def _tag(xmap, datum):
    index = datum & 0xFFFF
    return None if datum == 0xFFFFFFFF or index >= len(xmap.tags) or xmap.tags[index].offset < 0 else xmap.tags[index]


def _u32(data, at):
    return struct.unpack_from("<I", data, at)[0]


def _part_mesh(xmap, part):
    """(strip, raw vertex records) of a part of the source map, its buffers the Xbox's"""
    from .plugins import trim
    data = xmap.data
    triangle_count = struct.unpack_from("<i", data, part + trim.PART_TRIANGLE_COUNT)[0]
    vertex_count = struct.unpack_from("<i", data, part + trim.PART_VERTEX_COUNT)[0]
    found = []
    for field in (trim.PART_TRIANGLE_BUFFER_OBJECT, trim.PART_VERTEX_BUFFER_OBJECT):
        buffer_object = xmap.offset(_u32(data, part + field))
        found.append(xmap.offset(_u32(data, buffer_object + 4)))
    strip = list(struct.unpack_from(f"<{triangle_count + 2}H", data, found[0]))
    records = [data[found[1] + i * mesh_simplify.VERTEX_SIZE:found[1] + (i + 1) * mesh_simplify.VERTEX_SIZE]
               for i in range(vertex_count)]
    return strip, records


def screen_parts(xmap, instance):
    """(the model's source geometry's screen parts, why not): each {"part": its file offset, "shader": its shader
    reference's index, "bitmap": its map's bitmap tag, "slot": its numeric slot or None, "frames": its map's
    bitmap count, "records", "triangles"}. A screen part: a chicago shader of one 2D map, added, not in screen
    space, under trim.FP_MINIMUM_TRIANGLES"""
    from .plugins import trim
    data = xmap.data
    refs = xmap.block(instance.offset + geometry.MODEL_SHADERS, geometry.SHADER_REFERENCE_SIZE)
    permutations = [p for region in xmap.block(instance.offset + trim.MODEL_REGIONS, trim.REGION_SIZE)
                    for p in xmap.block(region + trim.REGION_PERMUTATIONS, trim.PERMUTATION_SIZE)]
    geometries = xmap.block(instance.offset + trim.MODEL_GEOMETRIES, trim.GEOMETRY_SIZE)
    sources = sorted({struct.unpack_from("<5h", data, p + trim.PERMUTATION_GEOMETRY_INDICES)[1] for p in permutations})
    sources = [s for s in sources if 0 <= s < len(geometries)]
    if len(sources) != 1:
        return None, "not one source geometry"
    # (the numeric chicago references in order: their slots, the game's rule)
    numeric = []
    for k, at in enumerate(refs):
        shader = _tag(xmap, _u32(data, at + 12))
        if shader is not None and group_name(shader.group) == "schi" and \
                data[shader.offset + TRANSPARENT_FLAGS] & TRANSPARENT_FLAG_NUMERIC:
            numeric.append(k)
    out = []
    for part in xmap.block(geometries[sources[0]] + trim.GEOMETRY_PARTS, trim.PART_SIZE):
        k = struct.unpack_from("<h", data, part + geometry.PART_SHADER_INDEX)[0]
        shader = _tag(xmap, _u32(data, refs[k] + 12)) if 0 <= k < len(refs) else None
        if shader is None or group_name(shader.group) != "schi":
            continue
        flags = data[shader.offset + TRANSPARENT_FLAGS]
        first_map_type, blend = struct.unpack_from("<hh", data, shader.offset + TRANSPARENT_FIRST_MAP_TYPE)
        maps = xmap.block(shader.offset + TRANSPARENT_MAPS, CHICAGO_MAP_SIZE)
        layers = struct.unpack_from("<i", data, shader.offset + 0x48)[0]          # (extra layers' count)
        bitmap = _tag(xmap, _u32(data, maps[0] + CHICAGO_MAP_BITMAP + 12)) if maps else None
        strip, records = _part_mesh(xmap, part)
        triangles = mesh_simplify.strip_triangles(strip)
        if blend != BLEND_ADD or len(maps) != 1 or first_map_type != 0 or layers or bitmap is None or \
                flags & TRANSPARENT_FLAG_FIRST_MAP_SCREEN or len(triangles) >= trim.FP_MINIMUM_TRIANGLES:
            return None, f"{shader.name} is not a screen of one added 2D map"
        out.append({"part": part, "shader": k, "name": shader.name, "bitmap": bitmap,
                    "slot": numeric.index(k) if k in numeric else None, "records": records, "triangles": triangles})
    if not out:
        return None, "no screen parts"
    if sum(1 for p in out if p["slot"] is not None) > CELL_COLUMNS * CELL_ROWS // SLOT_CELLS:
        return None, "more numeric parts than the composite has slots"
    return out, None


class Plane:
    """the screens' plane: an origin, s across (the model's y), t along it, n its normal toward the eye (the parts'
    winding's)"""

    def __init__(self, parts):
        points, normal = [], [0.0, 0.0, 0.0]
        for part in parts:
            positions = [mesh_simplify.VERTEX.unpack(r)[0:3] for r in part["records"]]
            points += positions
            for a, b, c in part["triangles"]:
                u = [positions[b][i] - positions[a][i] for i in range(3)]
                v = [positions[c][i] - positions[a][i] for i in range(3)]
                # (outward: the game's winding turned, as tiers.xbox_parts takes it)
                n = (-(u[1] * v[2] - u[2] * v[1]), -(u[2] * v[0] - u[0] * v[2]), -(u[0] * v[1] - u[1] * v[0]))
                for i in range(3):
                    normal[i] += n[i]
        length = math.sqrt(sum(c * c for c in normal))
        self.n = [c / length for c in normal]
        self.origin = [sum(p[i] for p in points) / len(points) for i in range(3)]
        y = (0.0, 1.0, 0.0)
        along = sum(y[i] * self.n[i] for i in range(3))
        s = [y[i] - along * self.n[i] for i in range(3)]
        length = math.sqrt(sum(c * c for c in s))
        self.s = [c / length for c in s]
        self.t = [self.n[1] * self.s[2] - self.n[2] * self.s[1], self.n[2] * self.s[0] - self.n[0] * self.s[2],
                  self.n[0] * self.s[1] - self.n[1] * self.s[0]]

    def local(self, p):
        d = [p[i] - self.origin[i] for i in range(3)]
        return (sum(d[i] * self.s[i] for i in range(3)), sum(d[i] * self.t[i] for i in range(3)),
                sum(d[i] * self.n[i] for i in range(3)))


class Bitmap:
    """a bitmap's frames' levels, decoded once: (width, height, [(r, g, b) a texel])"""

    def __init__(self, xmap, tag):
        self.frames = []
        for bitmap in sorted((b for b in bitmaps_of(xmap) if b.tag_index == tag.index), key=lambda b: b.bitmap_index):
            levels = []
            for level in range(bitmap.levels):
                width, height, texels = decode_level(xmap.data, bitmap, level)
                levels.append((width, height, [(t >> 16 & 255, t >> 8 & 255, t & 255) for t in texels]))
            self.frames.append(levels)

    def sample(self, frame, level, u, v):
        """bilinear at (u, v) (v from the top row), clamped to the edge"""
        levels = self.frames[frame]
        width, height, texels = levels[min(level, len(levels) - 1)]
        x, y = u * width - 0.5, v * height - 0.5
        x0, y0 = math.floor(x), math.floor(y)
        fx, fy = x - x0, y - y0
        out = [0.0, 0.0, 0.0]
        for dy, wy in ((0, 1.0 - fy), (1, fy)):
            row = min(max(y0 + dy, 0), height - 1) * width
            for dx, wx in ((0, 1.0 - fx), (1, fx)):
                texel = texels[row + min(max(x0 + dx, 0), width - 1)]
                w = wx * wy
                for c in range(3):
                    out[c] += w * texel[c]
        return out

    def size(self, frame=0):
        width, height, _ = self.frames[frame][0]
        return width, height


class Canvas:
    """a rectangle of composite texels and the (s, t) it shows: texel (x0 + i, y0 + j) at (s0 + (i - m + 0.5) *
    ds, t0 + (j - m + 0.5) * dt) for i in 0 .. width - 1, the m texels at each edge a margin (the screens' light
    and panel carried on past the parts' box, so the mipmap levels and the bilinear filter read no other cell),
    SUPERSAMPLE squared samples a texel, each a sum of light (r, g, b)"""

    def __init__(self, x0, y0, width, height, low, high, margin=1):
        self.x0, self.y0, self.width, self.height, self.m = x0, y0, width, height, margin
        self.s0, self.t0 = low
        self.ds = (high[0] - low[0]) / (width - 2 * margin)
        self.dt = (high[1] - low[1]) / (height - 2 * margin)
        k = SUPERSAMPLE
        self.samples = [[0.0, 0.0, 0.0] for _ in range(width * height * k * k)]

    def sample_place(self, si, sj):
        k = SUPERSAMPLE
        return (self.s0 + ((si + 0.5) / k - self.m) * self.ds, self.t0 + ((sj + 0.5) / k - self.m) * self.dt)

    def uv(self, s, t, size):
        """the composite's coordinates (u, v from the top) of a place"""
        return ((self.x0 + self.m + (s - self.s0) / self.ds) / size, (self.y0 + self.m + (t - self.t0) / self.dt) / size)

    def rasterize(self, corners, shade):
        """shade(sample index, barycentrics) for each sample inside a triangle of (s, t) corners"""
        k = SUPERSAMPLE
        (sa, ta), (sb, tb), (sc, tc) = corners
        area = (sb - sa) * (tc - ta) - (sc - sa) * (tb - ta)
        if abs(area) < 1e-18:
            return
        columns, rows = self.width * k, self.height * k
        lo_i = max(0, int(math.floor(((min(sa, sb, sc) - self.s0) / self.ds + self.m) * k - 0.5)))
        hi_i = min(columns - 1, int(math.ceil(((max(sa, sb, sc) - self.s0) / self.ds + self.m) * k - 0.5)))
        lo_j = max(0, int(math.floor(((min(ta, tb, tc) - self.t0) / self.dt + self.m) * k - 0.5)))
        hi_j = min(rows - 1, int(math.ceil(((max(ta, tb, tc) - self.t0) / self.dt + self.m) * k - 0.5)))
        for sj in range(lo_j, hi_j + 1):
            for si in range(lo_i, hi_i + 1):
                s, t = self.sample_place(si, sj)
                w1 = ((s - sa) * (tc - ta) - (sc - sa) * (t - ta)) / area
                w2 = ((sb - sa) * (t - ta) - (s - sa) * (tb - ta)) / area
                w0 = 1.0 - w1 - w2
                if w0 < -1e-9 or w1 < -1e-9 or w2 < -1e-9:
                    continue
                shade(sj * columns + si, (w0, w1, w2))

    def texels(self, panel):
        """[(r, g, b) bytes] a texel, rows from the top: each texel's samples' mean over panel's (r, g, b) at its
        centre (the panel's own resolution is the atlas's), clamped"""
        k = SUPERSAMPLE
        columns = self.width * k
        out = []
        for j in range(self.height):
            for i in range(self.width):
                base = panel[j * self.width + i]
                total = [0.0, 0.0, 0.0]
                for sj in range(j * k, j * k + k):
                    for si in range(i * k, i * k + k):
                        light = self.samples[sj * columns + si]
                        for c in range(3):
                            total[c] += min(255.0, base[c] + light[c])
                out.append(tuple(int(round(total[c] / (k * k))) for c in range(3)))
        return out


def _add_part(canvas, plane, part, bitmap, frame):
    """a part's light at a frame of its map, added to the canvas's samples (bilinear at the level whose texels are
    nearest the samples' spacing)"""
    positions = [mesh_simplify.VERTEX.unpack(r) for r in part["records"]]
    width, height = bitmap.size(frame)
    for a, b, c in part["triangles"]:
        corners = [plane.local(positions[x][0:3])[0:2] for x in (a, b, c)]
        uvs = [tuple((2.0 * q + 1.0) / 65535.0 for q in positions[x][6:8]) for x in (a, b, c)]
        # (texels a sample: the map's area over the samples' area)
        place = abs((corners[1][0] - corners[0][0]) * (corners[2][1] - corners[0][1]) -
                    (corners[2][0] - corners[0][0]) * (corners[1][1] - corners[0][1]))
        texture = abs((uvs[1][0] - uvs[0][0]) * (uvs[2][1] - uvs[0][1]) -
                      (uvs[2][0] - uvs[0][0]) * (uvs[1][1] - uvs[0][1])) * width * height
        if place <= 0.0 or texture <= 0.0:
            continue
        spacing = canvas.ds * canvas.dt / (SUPERSAMPLE * SUPERSAMPLE)
        ratio = math.sqrt(texture / place * spacing)
        level = max(0, int(math.floor(math.log2(ratio)))) if ratio > 1.0 else 0

        def shade(index, weights, uvs=uvs, level=level):
            u = sum(weights[k] * uvs[k][0] for k in range(3))
            v = sum(weights[k] * uvs[k][1] for k in range(3))
            light = bitmap.sample(frame, level, u, v)
            sample = canvas.samples[index]
            for k in range(3):
                sample[k] += light[k]
        canvas.rasterize(corners, shade)


def _panel_hits(canvas, plane, variant):
    """each texel centre's panel: (height over the plane, atlas u, v) of the redesign's surface highest there within
    PANEL_REACH of the plane, facing the eye; None where there is none"""
    vertices = variant["vertices"]
    local = [plane.local(v[0:3]) for v in vertices]
    best = [None] * (canvas.width * canvas.height)
    for a, b, c in variant["triangles"]:
        pa, pb, pc = local[a], local[b], local[c]
        if min(pa[2], pb[2], pc[2]) > PANEL_REACH or max(pa[2], pb[2], pc[2]) < -PANEL_REACH:
            continue
        # (facing the eye: its normal along the plane's; Blender's winding, counter-clockwise outward)
        u = [pb[i] - pa[i] for i in range(3)]
        v = [pc[i] - pa[i] for i in range(3)]
        nz = u[0] * v[1] - u[1] * v[0]
        size = math.sqrt((u[1] * v[2] - u[2] * v[1]) ** 2 + (u[2] * v[0] - u[0] * v[2]) ** 2 + nz * nz)
        if size <= 0.0 or nz / size < FACING:
            continue
        area = (pb[0] - pa[0]) * (pc[1] - pa[1]) - (pc[0] - pa[0]) * (pb[1] - pa[1])
        if abs(area) < 1e-18:
            continue
        lo_i = max(0, int(math.floor((min(pa[0], pb[0], pc[0]) - canvas.s0) / canvas.ds + canvas.m - 0.5)))
        hi_i = min(canvas.width - 1, int(math.ceil((max(pa[0], pb[0], pc[0]) - canvas.s0) / canvas.ds + canvas.m + 0.5)))
        lo_j = max(0, int(math.floor((min(pa[1], pb[1], pc[1]) - canvas.t0) / canvas.dt + canvas.m - 0.5)))
        hi_j = min(canvas.height - 1, int(math.ceil((max(pa[1], pb[1], pc[1]) - canvas.t0) / canvas.dt + canvas.m + 0.5)))
        for j in range(lo_j, hi_j + 1):
            for i in range(lo_i, hi_i + 1):
                s, t = canvas.s0 + (i - canvas.m + 0.5) * canvas.ds, canvas.t0 + (j - canvas.m + 0.5) * canvas.dt
                w1 = ((s - pa[0]) * (pc[1] - pa[1]) - (pc[0] - pa[0]) * (t - pa[1])) / area
                w2 = ((pb[0] - pa[0]) * (t - pa[1]) - (s - pa[0]) * (pb[1] - pa[1])) / area
                w0 = 1.0 - w1 - w2
                if w0 < -1e-6 or w1 < -1e-6 or w2 < -1e-6:
                    continue
                h = w0 * pa[2] + w1 * pb[2] + w2 * pc[2]
                if abs(h) > PANEL_REACH:
                    continue
                index = j * canvas.width + i
                if best[index] is None or h > best[index][0]:
                    best[index] = (h, w0 * vertices[a][3] + w1 * vertices[b][3] + w2 * vertices[c][3],
                                   w0 * vertices[a][4] + w1 * vertices[b][4] + w2 * vertices[c][4])
    return best


def _panel(canvas, plane, variant, atlas, stats):
    """each texel's panel colour at its centre (_panel_hits' surface, its atlas texel times PANEL_SCALE; a texel
    with none takes its nearest's: stats' "missing" counts them)"""
    width, height, texels = atlas
    best = _panel_hits(canvas, plane, variant)
    missing = [index for index, found in enumerate(best) if found is None]
    stats["missing"] = stats.get("missing", 0) + len(missing)
    if len(missing) == len(best):
        return [(0.0, 0.0, 0.0)] * len(best)
    # (the nearest found texel's, breadth first)
    frontier = [index for index, found in enumerate(best) if found is not None]
    while frontier:
        grown = []
        for index in frontier:
            i, j = index % canvas.width, index // canvas.width
            for di, dj in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                if 0 <= i + di < canvas.width and 0 <= j + dj < canvas.height:
                    other = (j + dj) * canvas.width + i + di
                    if best[other] is None:
                        best[other] = best[index]
                        grown.append(other)
        frontier = grown
    out = []
    for h, uu, vv in best:
        x, y = uu * width - 0.5, vv * height - 0.5
        x0, y0 = math.floor(x), math.floor(y)
        fx, fy = x - x0, y - y0
        colour = [0.0, 0.0, 0.0]
        for dy, wy in ((0, 1.0 - fy), (1, fy)):
            row = min(max(y0 + dy, 0), height - 1) * width
            for dx, wx in ((0, 1.0 - fx), (1, fx)):
                texel = texels[row + min(max(x0 + dx, 0), width - 1)]
                for k, shift in enumerate((16, 8, 0)):
                    colour[k] += wx * wy * (texel >> shift & 255)
        out.append(tuple(min(255.0, c * PANEL_SCALE) for c in colour))
    return out


def _above(parts, places, canvas, variant):
    """the most the panel stands above the screens' triangles (metres; 0 where it is wholly under them), at the
    canvas's texel centres each covers"""
    surface = [found[0] if found else None for found in _panel_hits(canvas, plane_of(parts), variant)]
    most = 0.0
    for part in parts:
        for triangle in part["triangles"]:
            (sa, ta, ha), (sb, tb, hb), (sc, tc, hc) = [places[id(part)][x] for x in triangle]
            area = (sb - sa) * (tc - ta) - (sc - sa) * (tb - ta)
            if abs(area) < 1e-18:
                continue
            lo_i = max(0, int(math.floor((min(sa, sb, sc) - canvas.s0) / canvas.ds + canvas.m - 0.5)))
            hi_i = min(canvas.width - 1, int(math.ceil((max(sa, sb, sc) - canvas.s0) / canvas.ds + canvas.m + 0.5)))
            lo_j = max(0, int(math.floor((min(ta, tb, tc) - canvas.t0) / canvas.dt + canvas.m - 0.5)))
            hi_j = min(canvas.height - 1, int(math.ceil((max(ta, tb, tc) - canvas.t0) / canvas.dt + canvas.m + 0.5)))
            for j in range(lo_j, hi_j + 1):
                for i in range(lo_i, hi_i + 1):
                    s, t = canvas.s0 + (i - canvas.m + 0.5) * canvas.ds, canvas.t0 + (j - canvas.m + 0.5) * canvas.dt
                    w1 = ((s - sa) * (tc - ta) - (sc - sa) * (t - ta)) / area
                    w2 = ((sb - sa) * (t - ta) - (s - sa) * (tb - ta)) / area
                    w0 = 1.0 - w1 - w2
                    under = surface[j * canvas.width + i]
                    if min(w0, w1, w2) < 0.0 or under is None:
                        continue
                    most = max(most, under - (w0 * ha + w1 * hb + w2 * hc))
    return most


_PLANES = {}


def plane_of(parts):
    key = tuple(part["part"] for part in parts)
    if key not in _PLANES:
        _PLANES[key] = Plane(parts)
    return _PLANES[key]


def _hull(points):
    """the convex hull of (s, t) points, counter-clockwise"""
    points = sorted(set(points))
    if len(points) < 3:
        return points

    def cross(o, a, b):
        return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0])
    lower, upper = [], []
    for p in points:
        while len(lower) >= 2 and cross(lower[-2], lower[-1], p) <= 0:
            lower.pop()
        lower.append(p)
    for p in reversed(points):
        while len(upper) >= 2 and cross(upper[-2], upper[-1], p) <= 0:
            upper.pop()
        upper.append(p)
    return lower[:-1] + upper[:-1]


def _area(polygon):
    return 0.5 * sum(polygon[k - 1][0] * polygon[k][1] - polygon[k][0] * polygon[k - 1][1]
                     for k in range(len(polygon)))


def _split(polygon, a, b):
    """(the part of a convex polygon of (s, t, w0, w1, w2) points left of the line a -> b, the part right of it)"""
    def side(p):
        return (b[0] - a[0]) * (p[1] - a[1]) - (b[1] - a[1]) * (p[0] - a[0])
    left, right = [], []
    for k in range(len(polygon)):
        p, q = polygon[k], polygon[(k + 1) % len(polygon)]
        sp, sq = side(p), side(q)
        if sp >= 0:
            left.append(p)
        if sp <= 0:
            right.append(p)
        if (sp > 0 > sq) or (sp < 0 < sq):
            f = sp / (sp - sq)
            x = tuple(p[i] + f * (q[i] - p[i]) for i in range(len(p)))
            left.append(x)
            right.append(x)
    return left, right


def _cut(corners, hulls):
    """a triangle of (s, t) corners less the hulls (counter-clockwise): convex pieces of (s, t, w0, w1, w2) points,
    the w its barycentrics in the triangle"""
    pieces = [[corners[0] + (1.0, 0.0, 0.0), corners[1] + (0.0, 1.0, 0.0), corners[2] + (0.0, 0.0, 1.0)]]
    if _area(pieces[0]) < 0:
        pieces[0].reverse()
    for hull in hulls:
        out = []
        for piece in pieces:
            current, cut = piece, []
            for k in range(len(hull)):
                inside, outside = _split(current, hull[k], hull[(k + 1) % len(hull)])
                if len(outside) >= 3 and _area(outside) > 1e-14:
                    cut.append(outside)
                current = inside
                if len(current) < 3 or _area(current) <= 1e-14:
                    break
            # (a piece the hull does not reach stays whole)
            out += cut if len(current) >= 3 and _area(current) > 1e-14 else [piece]
        pieces = out
    return _merged(pieces)


def _convex(polygon):
    return all(((polygon[(k + 1) % len(polygon)][0] - polygon[k][0]) *
                (polygon[(k + 2) % len(polygon)][1] - polygon[k][1]) -
                (polygon[(k + 1) % len(polygon)][1] - polygon[k][1]) *
                (polygon[(k + 2) % len(polygon)][0] - polygon[k][0])) >= -1e-14 for k in range(len(polygon)))


def _merged(pieces):
    """convex pieces (counter-clockwise) that share an edge joined while their union is convex"""
    def same(p, q):
        return abs(p[0] - q[0]) < 1e-12 and abs(p[1] - q[1]) < 1e-12
    joined = True
    while joined:
        joined = False
        for a in range(len(pieces)):
            for b in range(len(pieces)):
                if a == b:
                    continue
                pa, pb = pieces[a], pieces[b]
                for i in range(len(pa)):
                    for j in range(len(pb)):
                        # (pa's edge i -> i+1 is pb's edge j+1 -> j)
                        if same(pa[i], pb[(j + 1) % len(pb)]) and same(pa[(i + 1) % len(pa)], pb[j]):
                            union = pa[:i + 1] + [pb[(j + 2 + k) % len(pb)] for k in range(len(pb) - 2)] + pa[i + 1:]
                            # (collinear points dropped)
                            union = [union[k] for k in range(len(union)) if abs(
                                (union[k][0] - union[k - 1][0]) * (union[(k + 1) % len(union)][1] - union[k - 1][1]) -
                                (union[k][1] - union[k - 1][1]) * (union[(k + 1) % len(union)][0] - union[k - 1][0]))
                                > 1e-14]
                            if _convex(union):
                                pieces = [p for k, p in enumerate(pieces) if k not in (a, b)] + [union]
                                joined = True
                                break
                    if joined:
                        break
                if joined:
                    break
            if joined:
                break
    return pieces


def composite(xmap, parts, variant, size):
    """(the composite's texels (0xAARRGGBB, rows from the top, size x size), its part's mesh (vertex bytes, count,
    strip), stats): the screens over the variant's panel"""
    plane = plane_of(parts)
    bitmaps = {}
    for part in parts:
        if part["bitmap"].index not in bitmaps:
            bitmaps[part["bitmap"].index] = Bitmap(xmap, part["bitmap"])
    atlas = fp_redesign.read_png(fp_redesign.atlas_file(variant["atlas"]))
    places = {id(part): [plane.local(mesh_simplify.VERTEX.unpack(r)[0:3]) for r in part["records"]] for part in parts}
    stats = {}

    def box(chosen):
        points = [p for part in chosen for p in places[id(part)]]
        return (min(p[0] for p in points), min(p[1] for p in points)), (max(p[0] for p in points),
                                                                          max(p[1] for p in points))
    half, cell = size // 2, size // 2 // CELL_COLUMNS
    texels = [0xFF000000] * (size * size)

    def paint(canvas, chosen, frames=None):
        """the canvas's texels: its panel, each chosen part's light (a slot's at frames[slot])"""
        panel = _panel(canvas, plane, variant, atlas, stats)
        for part in chosen:
            frame = frames.get(part["slot"], 0) if frames is not None and part["slot"] is not None else 0
            _add_part(canvas, plane, part, bitmaps[part["bitmap"].index], frame)
        out = canvas.texels(panel)
        for j in range(canvas.height):
            for i in range(canvas.width):
                r, g, b = out[j * canvas.width + i]
                texels[(canvas.y0 + j) * size + canvas.x0 + i] = 0xFF000000 | r << 16 | g << 8 | b
    statics = [part for part in parts if part["slot"] is None]
    slots = sorted({part["slot"] for part in parts if part["slot"] is not None})
    # (the plate: every part's box, the static parts' light)
    plate_low, plate_high = box(parts)
    margin = max(1, cell // MARGIN_SHARE)
    plate = Canvas(0, 0, half, size, plate_low, plate_high, margin)
    paint(plate, statics)
    canvases = {}
    for slot in slots:
        mine = [part for part in parts if part["slot"] == slot]
        low, high = box(mine)
        # (a slot's box takes no other slot's part: a cell shows one slot's frame)
        for other in slots:
            if other != slot:
                o_low, o_high = box([part for part in parts if part["slot"] == other])
                if o_low[0] < high[0] and low[0] < o_high[0] and o_low[1] < high[1] and low[1] < o_high[1]:
                    raise ValueError(f"slots {slot} and {other} overlap")
        frames = len(bitmaps[mine[0]["bitmap"].index].frames)
        if frames > SLOT_CELLS:
            raise ValueError(f"slot {slot}'s map has {frames} frames, more than {SLOT_CELLS}")
        for frame in range(frames):
            c = slot * SLOT_CELLS + frame
            canvas = Canvas(half + (c % CELL_COLUMNS) * cell, (c // CELL_COLUMNS) * cell, cell, cell, low, high, margin)
            paint(canvas, statics + mine, {slot: frame})
            if frame == 0:
                canvases[slot] = canvas
    stats["above"] = _above(parts, places, plate, variant)
    # (the part: the slots' triangles, and the static parts' less the slots' hulls, so no two overlap; each
    # vertex's coordinates its place in the plate or in its slot's frame-0 cell. Drawn nearer than the panel by the
    # game's depth bias, FP_SCREENS_DEPTH_BIAS: the screens drew with no depth test)
    from . import fp_bake
    normal = fp_bake.normal_pack((SHADE_BYTE / 127.0, 0.0, 0.0))
    hulls = []
    for slot in slots:
        mine = [part for part in parts if part["slot"] == slot]
        hull = _hull([p[0:2] for part in mine for p in places[id(part)]])
        covered = sum(abs(_area([places[id(part)][x][0:2] for x in triangle]))
                      for part in mine for triangle in part["triangles"])
        if abs(covered - _area(hull)) > 0.01 * _area(hull):
            raise ValueError(f"slot {slot}'s triangles do not cover their hull")
        hulls.append(hull)
    records, triangles = [], []

    def vertex(part, triangle, weights, s, t, canvas):
        """a record: the triangle's position at the weights, its first vertex's other fields, the canvas's
        coordinates, the shade"""
        corners = [mesh_simplify.VERTEX.unpack(part["records"][x]) for x in triangle]
        if len({c[8:11] for c in corners}) != 1:
            raise ValueError(f"{part['name']}: a triangle of more than one skin")
        v = list(corners[0])
        for i in range(3):
            v[i] = sum(weights[k] * corners[k][i] for k in range(3))
        u, w = canvas.uv(s, t, size)
        v[3], v[4], v[5] = normal, 0, 0
        v[6], v[7] = (max(-32768, min(32767, int(round((c * 65535.0 - 1.0) / 2.0)))) for c in (u, w))
        records.append(mesh_simplify.VERTEX.pack(*v))
        return len(records) - 1
    pieces = 0
    for part in parts:
        canvas = plate if part["slot"] is None else canvases[part["slot"]]
        for triangle in part["triangles"]:
            corners = [places[id(part)][x][0:2] for x in triangle]
            wound = _area(corners)
            if part["slot"] is not None:
                polygons = [[corners[k] + tuple(1.0 if j == k else 0.0 for j in range(3)) for k in range(3)]]
            else:
                polygons = _cut(corners, hulls)
            for polygon in polygons:
                pieces += 1
                indices = [vertex(part, triangle, p[2:5], p[0], p[1], canvas) for p in polygon]
                for k in range(1, len(indices) - 1):
                    fan = (indices[0], indices[k], indices[k + 1])
                    # (the source triangle's winding)
                    if (_area([polygon[0][0:2], polygon[k][0:2], polygon[k + 1][0:2]]) > 0) != (wound > 0):
                        fan = (fan[0], fan[2], fan[1])
                    triangles.append(fan)
    # (vertices of one record welded)
    first, remap, welded = {}, [], []
    for record in records:
        if record not in first:
            first[record] = len(welded)
            welded.append(record)
        remap.append(first[record])
    triangles = [tuple(remap[x] for x in t) for t in triangles]
    triangles = [t for t in triangles if len(set(t)) == 3]
    stats["triangles"] = len(triangles)
    stats["slots"] = len(slots)
    return texels, (b"".join(welded), len(welded), mesh_simplify.stripify(triangles)), stats


def plan(xmap, designs: list, spec: dict, levels=fp_redesign.LEVELS, log=print) -> dict:
    """{model: {"parts": {source part offsets}, "levels": {level: (mesh, stats)}, "texels": {level: texels}}} of the
    designs spec names, at the levels the map draws"""
    import json
    names = {instance.name: instance for instance in xmap.tags_of("mode")}
    models = {}
    for stem in spec:
        path = fp_redesign.DIRECTORY / f"{stem}.json"
        if not path.exists():
            raise SystemExit(f"--trim-fp-screens-opaque {stem}: no fp_redesign/{stem}.json")
        models[json.loads(path.read_text())["model"]] = stem
    out = {}
    for design in designs:
        stem = models.get(design["model"])
        if stem is None or design["model"] not in names:
            continue
        parts, why = screen_parts(xmap, names[design["model"]])
        if parts is None:
            log(f"trim: --trim-fp-screens-opaque: {design['model']} keeps its screens: {why}")
            continue
        entry = {"parts": {part["part"] for part in parts}, "levels": {}, "texels": {}}
        for level in spec[stem]:
            if level not in levels or level not in design["levels"]:
                continue
            variant = design["variants"][design["levels"][level]]
            try:
                texels, mesh, stats = composite(xmap, parts, variant, COMPOSITE_SIZE[level])
            except ValueError as error:
                log(f"trim: --trim-fp-screens-opaque: {design['model']} level {level} keeps its screens: {error}")
                continue
            entry["levels"][level] = (mesh, stats)
            entry["texels"][level] = texels
            log(f"trim: --trim-fp-screens-opaque: {design['model']} level {level} ({design['levels'][level]}): "
                f"{len(parts)} screen parts, {stats['slots']} slots, {stats['triangles']} triangles, "
                f"{COMPOSITE_SIZE[level]}-texel composite, {mesh[1]} vertices, the panel up to "
                f"{stats.get('above', 0.0) * 1000:.2f} mm above the screens, "
                f"{stats.get('missing', 0)} texels with no panel (their nearest's)")
        if entry["levels"]:
            out[design["model"]] = entry
    return out


def stage(xmap, screens: dict):
    """(the map with each composite's pixels appended as DXT1, as the redesigns' atlases are (fp_redesign.stage), and
    its mipmap levels after them, {(model, level): (file offset, width, height, format, mipmap levels past the
    first)})"""
    from .xbox_map import XboxMap
    from .xbox_bitmaps import DXT1
    data = bytearray(xmap.data)
    data += bytes(-len(data) % fp_redesign.PIXEL_ALIGNMENT)
    placed = {}
    for model, entry in screens.items():
        for level, texels in entry["texels"].items():
            size = COMPOSITE_SIZE[level]
            # (the levels down to a DXT1 block, each the last halved: the bitmaps plug-in makes the PVR's chain)
            chain, width, current = [], size, texels
            while width >= 4:
                chain.append(fp_redesign.dxt1(width, width, current))
                if width == 4:
                    break
                _, _, current = images.box_half(width, width, current)
                width //= 2
            placed[(model, level)] = (len(data), size, size, DXT1, len(chain) - 1)
            data += b"".join(chain)
            data += bytes(-len(data) % fp_redesign.PIXEL_ALIGNMENT)
    if not placed:
        return xmap, placed
    struct.pack_into("<I", data, 8, len(data))
    return XboxMap(xmap.path, data), placed


def swap(parts: list, baked: list, entry: dict, level: str, shader: int) -> tuple:
    """a level's parts and baked meshes with its screen parts (entry's "parts", kept by the redesign as other
    shaders' parts) in one part: the composite's mesh, its shader reference the composite's"""
    mesh, _ = entry["levels"][level]
    if sum(1 for p in parts if p[0] in entry["parts"]) != len(entry["parts"]):
        print(f"trim: --trim-fp-screens-opaque: level {level} keeps its screens: not all its screen parts are in it")
        return parts, baked
    kept = [(p, b) for p, b in zip(parts, baked) if p[0] not in entry["parts"]]
    first = next(p[0] for p in parts if p[0] in entry["parts"])
    return [p for p, _ in kept] + [(first,) + tuple(mesh) + (shader,)], [b for _, b in kept] + [tuple(mesh)]

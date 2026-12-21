"""A cover-safe far model (an internal note): a
scenery part's simpler mesh for when it is small on the screen, made so
that it never shows a player the original hides. The user's rule
(2026-11-03): a far rock must still hide a player standing behind it; its
simpler model keeps its silhouette and surface angles and never shrinks.

A progressive hull (Sander, Gu, Gortler, Hoppe and Snyder, "Silhouette
clipping", 2000): mesh_simplify's half-edge collapses, each allowed only
where the vertex it keeps lies on or outside the plane of every triangle
around the vertex it removes. Each step's mesh then encloses the one
before, and so the original. A collapse is also refused where a triangle
it leaves would lie more than the bound from the original's surface
(measured at its corners' middles and centre). The bound is set by the
switch size, one pixel at the size the game switches to it. Collapses are
made cheapest first (mesh_simplify's quadrics), and the mesh stops where
no collapse is left. Every kept vertex is the original's own, bytes and
all (its texture coordinate, normal and skin), so no new texture is made.

check() measures what is built: how far the original pokes out of it (it
should not), and how far it lies from the original.
"""

import math
import struct

from . import mesh_simplify as ms

# (a hair of the piece's size: the keep-out test's tolerance, for float rounding)
OUTSIDE_TOLERANCE = 1e-5
# the shrink a made mesh may keep, a share of the bound (a hundredth of a pixel at the switch, for a bound of 2)
SHRINK_TOLERANCE = 0.005
# a point the original pokes out at keeps the vertices within this many bounds of it, for the next try
PIN_REACH = 2.0
PIN_TRIES = 8


def sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def add(a, b):
    return (a[0] + b[0], a[1] + b[1], a[2] + b[2])


def scale(a, s):
    return (a[0] * s, a[1] * s, a[2] * s)


def dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def length(a):
    return math.sqrt(dot(a, a))


def point_triangle_distance(p, a, b, c) -> float:
    """the distance from p to the triangle abc (Ericson, Real-Time Collision
    Detection, 5.1.5)"""
    ab, ac, ap = sub(b, a), sub(c, a), sub(p, a)
    d1, d2 = dot(ab, ap), dot(ac, ap)
    if d1 <= 0 and d2 <= 0:
        return length(ap)
    bp = sub(p, b)
    d3, d4 = dot(ab, bp), dot(ac, bp)
    if d3 >= 0 and d4 <= d3:
        return length(bp)
    vc = d1 * d4 - d3 * d2
    if vc <= 0 and d1 >= 0 and d3 <= 0:
        return length(sub(p, add(a, scale(ab, d1 / (d1 - d3)))))
    cp = sub(p, c)
    d5, d6 = dot(ab, cp), dot(ac, cp)
    if d6 >= 0 and d5 <= d6:
        return length(cp)
    vb = d5 * d2 - d1 * d6
    if vb <= 0 and d2 >= 0 and d6 <= 0:
        return length(sub(p, add(a, scale(ac, d2 / (d2 - d6)))))
    va = d3 * d6 - d5 * d4
    if va <= 0 and (d4 - d3) >= 0 and (d5 - d6) >= 0:
        w = (d4 - d3) / ((d4 - d3) + (d5 - d6))
        return length(sub(p, add(b, scale(sub(c, b), w))))
    denominator = 1.0 / (va + vb + vc)
    return length(sub(p, add(a, add(scale(ab, vb * denominator), scale(ac, vc * denominator)))))


class Surface:
    """a mesh's triangles (as points), for distances to it"""

    def __init__(self, triangles: list):
        self.triangles = triangles
        self.boxes = [([min(t[k][j] for k in range(3)) for j in range(3)],
                       [max(t[k][j] for k in range(3)) for j in range(3)]) for t in triangles]

    def nearest(self, p):
        """the distance to the nearest triangle, and that triangle"""
        best, found = float("inf"), None
        for t, (low, high) in zip(self.triangles, self.boxes):
            gap = 0.0
            for j in range(3):
                if p[j] < low[j]:
                    gap += (low[j] - p[j]) ** 2
                elif p[j] > high[j]:
                    gap += (p[j] - high[j]) ** 2
            if gap >= best * best:
                continue
            d = point_triangle_distance(p, *t)
            if d < best:
                best, found = d, t
        return best, found

    def distance(self, p) -> float:
        return self.nearest(p)[0]


def samples(points):
    """a triangle's points the bound is measured at: its edges' middles and
    centre (its corners are the original's own)"""
    a, b, c = points
    return (scale(add(a, b), 0.5), scale(add(b, c), 0.5), scale(add(c, a), 0.5),
            scale(add(add(a, b), c), 1.0 / 3.0))


class OutwardSimplifier(ms.Simplifier):
    """mesh_simplify's collapses, outward only and within bound of the
    original's surface"""

    def __init__(self, positions, normals, skins, triangles, bound: float, locked=None):
        super().__init__(positions, normals, skins, triangles, locked)
        self.bound = bound
        # (which side is out: the game's triangles face in, clockwise as the right hand counts, so their
        # cross products point into the mesh; the signed volume says which way a part's go)
        self.out = orientation([tuple(positions[x] for x in t) for t in triangles])
        self.surface = Surface([tuple(positions[x] for x in t) for t in triangles])
        self.cache = {}

    def distance(self, p) -> float:
        key = (round(p[0], 6), round(p[1], 6), round(p[2], 6))
        found = self.cache.get(key)
        if found is None:
            found = self.cache[key] = self.surface.distance(p)
        return found

    def evaluate(self, u: int, v: int):
        found = super().evaluate(u, v)
        if found is None:
            return None
        target = self.position[v]
        size = math.sqrt(self.size2[u])
        for t in self.incident[u]:
            g = self.groups(t)
            if v in g:
                continue
            old = [self.position[x] for x in g]
            normal, _ = self.face(old)
            # (the vertex kept on or outside every plane around the one removed: the new mesh encloses the old)
            if normal is None or self.out * dot(normal, sub(target, old[0])) < -OUTSIDE_TOLERANCE * size:
                return self.refuse("inward")
            new = [target if x == u else self.position[x] for x in g]
            if any(self.distance(p) > self.bound for p in samples(new)):
                return self.refuse("bound")
        return found


def simplify(vertex_bytes: bytes, vertex_count: int, indices: list, bound: float, weld: bool = False):
    """the part's cover-safe far mesh within bound (model units): its vertex
    bytes, count and strip, and what was done (mesh_simplify.simplify_part's
    shape). weld: one vertex a point and skin first, as tier B's far geometry
    is made (tiers.far_part: its first copy's texture coordinate, the copies'
    normals averaged), so seams don't hold collapses back"""
    # (phase BLD: the outcome carried, keyed to the part and the settings: results.py; the triangles kept as indices,
    # no position)
    from . import results
    from pathlib import Path
    k = results.key("far_hull", results.code(__file__, ms.__file__, Path(__file__).with_name("tiers.py")),
                    vertex_bytes[:vertex_count * ms.VERTEX_SIZE], vertex_count, list(indices), bound, weld)
    found = results.get("far_hull", k)
    if found is not None:
        kept_list, info = found
        return _finish(vertex_bytes, vertex_count, indices, weld, [tuple(t) for t in kept_list], info)
    made = _simplify(vertex_bytes, vertex_count, indices, bound, weld)
    results.put("far_hull", k, [[list(t) for t in made[0]], made[1]])
    return _finish(vertex_bytes, vertex_count, indices, weld, made[0], made[1])


def _records(vertex_bytes, vertex_count, indices, weld):
    records = [vertex_bytes[i * ms.VERTEX_SIZE:(i + 1) * ms.VERTEX_SIZE] for i in range(vertex_count)]
    triangles = ms.strip_triangles(indices)
    if weld == "normals":
        from . import tiers
        vertex_bytes, vertex_count, indices = tiers.normal_weld(vertex_bytes, vertex_count, indices)
        records = [vertex_bytes[i * ms.VERTEX_SIZE:(i + 1) * ms.VERTEX_SIZE] for i in range(vertex_count)]
        triangles = ms.strip_triangles(indices)
    elif weld:
        records, triangles = weld_points(records, triangles)
    return records, triangles


def _finish(vertex_bytes, vertex_count, indices, weld, kept, info):
    records, _ = _records(vertex_bytes, vertex_count, indices, weld)
    strip = ms.stripify(kept)
    if not ms.check_strip(strip, kept):
        raise ValueError("the strip doesn't draw the simplified triangles")
    used = sorted({x for t in kept for x in t})
    remap = {old: new for new, old in enumerate(used)}
    report = {"triangles": info["triangles"], "vertices": [vertex_count, len(used)]}
    report.update((k, v) for k, v in info.items() if k != "triangles")
    return b"".join(records[x] for x in used), len(used), [remap[x] for x in strip], report


def _simplify(vertex_bytes, vertex_count, indices, bound, weld):
    """(kept triangles, the report's facts but the vertex counts)"""
    records = [vertex_bytes[i * ms.VERTEX_SIZE:(i + 1) * ms.VERTEX_SIZE] for i in range(vertex_count)]
    triangles = ms.strip_triangles(indices)
    if weld == "normals":
        from . import tiers
        vertex_bytes, vertex_count, indices = tiers.normal_weld(vertex_bytes, vertex_count, indices)
        records = [vertex_bytes[i * ms.VERTEX_SIZE:(i + 1) * ms.VERTEX_SIZE] for i in range(vertex_count)]
        triangles = ms.strip_triangles(indices)
    elif weld:
        records, triangles = weld_points(records, triangles)
    decoded = [ms.VERTEX.unpack(r) for r in records]
    positions = [tuple(v[0:3]) for v in decoded]
    normals = [ms.normal_unpack(v[3]) for v in decoded]
    skins = [ms.skin_of(v[8], v[9], v[10]) for v in decoded]
    original = [tuple(positions[x] for x in t) for t in triangles]
    # (a collapse's test is local: in a concave place the new triangles can pass inside a neighbour's. So the
    # mesh is checked, the points near where the original pokes out are kept as they are, and it is made again)
    pinned, tries = [], 0
    while True:
        def locked(p):
            return any(sum((p[k] - q[k]) ** 2 for k in range(3)) <= (PIN_REACH * bound) ** 2 for q in pinned)
        simplifier = OutwardSimplifier(positions, normals, skins, triangles, bound, locked if pinned else None)
        kept = simplifier.run(1, float("inf"))
        found = check(original, [tuple(positions[x] for x in t) for t in kept], SHRINK_TOLERANCE * bound)
        tries += 1
        if found["shrink"] <= SHRINK_TOLERANCE * bound or tries >= PIN_TRIES:
            break
        pinned += found["out"]
    return kept, {"triangles": [len(ms.strip_triangles(indices)), len(kept)],
                  "refused": dict(simplifier.refused), "bound": bound, "tries": tries, "pinned": len(pinned),
                  "shrink": found["shrink"], "growth": found["growth"]}


def weld_points(records: list, triangles: list) -> tuple:
    """one vertex a point and skin (tiers.far_part's weld): its first copy's
    bytes, its normal the copies' summed over their triangles; the records
    kept and the triangles on them"""
    from . import tiers
    decoded = [ms.VERTEX.unpack(r) for r in records]
    first, weld = {}, []
    for index, v in enumerate(decoded):
        weld.append(first.setdefault((v[0:3], v[8], v[9], v[10] & 0xFF if v[8] != v[9] else 0), index))
    welded = [t for t in ((weld[a], weld[b], weld[c]) for a, b, c in triangles) if len(set(t)) == 3]
    used = sorted({x for t in welded for x in t})
    sums = {x: [0.0, 0.0, 0.0] for x in used}
    for t in triangles:
        for x in t:
            if weld[x] in sums:
                n = ms.normal_unpack(decoded[x][3])
                for k in range(3):
                    sums[weld[x]][k] += n[k]
    out = []
    for x in used:
        n = sums[x]
        size = math.sqrt(dot(n, n)) or 1.0
        record = bytearray(records[x])
        struct.pack_into("<I", record, 12, tiers._normal_pack((n[0] / size, n[1] / size, n[2] / size)))
        out.append(bytes(record))
    compact = {old: new for new, old in enumerate(used)}
    return out, [(compact[a], compact[b], compact[c]) for a, b, c in welded]


def orientation(triangles: list) -> int:
    """1 where the triangles' cross products point out of the mesh (its
    signed volume positive), else -1"""
    volume = sum(dot(a, cross(b, c)) for a, b, c in triangles)
    return 1 if volume >= 0 else -1


def winding(p, triangles: list) -> float:
    """the generalized winding number of the mesh around p (Jacobson, Kavan
    and Sorkine-Hornung, 2013): about 1 inside a closed mesh, 0 outside, and
    in between near a hole (a rock's open underside)"""
    total = 0.0
    for a, b, c in triangles:
        x, y, z = sub(a, p), sub(b, p), sub(c, p)
        lx, ly, lz = length(x), length(y), length(z)
        if lx * ly * lz == 0:
            continue
        numerator = dot(x, cross(y, z))
        denominator = lx * ly * lz + dot(x, y) * lz + dot(y, z) * lx + dot(z, x) * ly
        total += 2.0 * math.atan2(numerator, denominator)
    return total / (4.0 * math.pi)


def check(original_triangles: list, simplified_triangles: list, tolerance: float = 0.0) -> dict:
    """the built mesh against the original (each a list of point triples):
    how far the original pokes out of it ("shrink": 0 for a mesh that
    encloses it; a point counts as out where the built mesh winds less
    around it than the original does, by a quarter turn), the points that
    poke out by more than tolerance ("out"), and how far the built mesh lies
    from the original at most ("growth")"""
    built = Surface(simplified_triangles)
    original = Surface(original_triangles)
    out_side = orientation(original_triangles)
    shrink, out = 0.0, []
    seen = set()
    for t in original_triangles:
        for p in t + samples(t):
            if p in seen:
                continue
            seen.add(p)
            d = built.distance(p)
            if d <= tolerance:
                continue
            if out_side * winding(p, simplified_triangles) < out_side * winding(p, original_triangles) - 0.25:
                shrink = max(shrink, d)
                out.append(p)
    growth = max((original.distance(p) for t in simplified_triangles for p in t + samples(t)), default=0.0)
    return {"shrink": shrink, "growth": growth, "out": out}

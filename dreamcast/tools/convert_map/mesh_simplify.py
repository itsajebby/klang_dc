"""A model part's skinned triangle strip simplified by quadric edge collapse
and stripped again, for the trim plug-in's fp-triangles trim (first-person
weapons and arms: thousands of triangles of a pixel or two at 640x480).

A part is a vertex buffer of model_vertex_compressed (32 bytes: position,
packed normal, binormal and tangent, texture coordinate, two node indices
times 3 and the first node's weight) and a strip of 16-bit indices, the
game's precompiled strip: triangle k (k >= 2) is indices k-2, k-1, k, wound
the other way when k is odd (dc_xbox_native.c's strip_submit), and a
triangle with an index twice is a join.

The simplification (Garland and Heckbert's quadrics, half-edge collapses as
meshoptimizer makes them):
- vertices are welded by position into groups, the topology's vertices; a
  group's vertices (its wedges) are the same point with another texture
  coordinate, normal or skin. A collapse moves a group onto a neighbouring
  group's position, and each of its vertices onto the neighbour's vertex
  that shares its triangles across the edge: no new vertex, every kept
  vertex is the original's, bytes and all (its normal, texture coordinate
  and skin, the endpoint's).
- a collapse is refused when a vertex of the group has no partner there (a
  seam that doesn't run along the edge, a corner where three seams meet, a
  shell that only touches), when a partner's skin is not the vertex's (a
  different node, or a weight more than SKIN_TOLERANCE away), when the
  group is on the open edge of the mesh and the edge isn't open (the
  boundary would move in), when the edge is not manifold or the collapse
  would make it so (the link condition), and when a triangle that stays
  would turn by more than MAX_TURN.
- the cost is the summed quadric at the target over the triangles' area (a
  mean squared distance), with planes along open edges and seams (so
  outlines, part boundaries and seams keep their shape) and a term for the
  normals' difference (the shading), over the size squared of the piece of
  connected triangles it is in (at least PIECE_FLOOR of the part's), so a
  small piece such as the rifle's knob keeps its shape. A part is
  simplified until it has the target's triangles or the cheapest collapse
  costs more than the limit squared (the trim's --trim-fp-max-error).
The result is one strip again (stripify): greedy strips, joined by
repeating the last index of one and the first of the next (once more when
the next would begin on an odd index), as the game's are.
"""

import heapq
import math
import struct
from collections import Counter, defaultdict

from . import results

# (phase BLD: the code a carried result is this code's: results.py)
CODE = results.code(__file__)

VERTEX = struct.Struct("<3f3I2h2Bh")
VERTEX_SIZE = VERTEX.size            # 32

SKIN_TOLERANCE = 0.2                 # the most a vertex's influences may move (L1 / 2)
MAX_TURN_COS = math.cos(math.radians(60))
BOUNDARY_WEIGHT = 8.0                # a plane along an open edge or a seam, against a triangle's
PIECE_FLOOR = 0.25                   # a piece's size counts as at least this of the part's
NORMAL_WEIGHT = 1.0                  # (1 - n.n') times the edge's length squared

# ---------- the game's formats

def normal_unpack(packed: int) -> tuple:
    """11, 11 and 10 signed bits (rasterizer_geometry.c, dc_xbox_native.c's normal_unpack)"""
    def signed(value, bits):
        return value - (1 << bits) if value & (1 << (bits - 1)) else value
    x = (signed(packed & 0x7FF, 11) * 2 + 1) / 2047.0
    y = (signed((packed >> 11) & 0x7FF, 11) * 2 + 1) / 2047.0
    z = (signed((packed >> 22) & 0x3FF, 10) * 2 + 1) / 1023.0
    length = math.sqrt(x * x + y * y + z * z) or 1.0
    return x / length, y / length, z / length


def skin_of(nodes0: int, nodes1: int, weight: int) -> dict:
    """the influences as the game blends them: the first node's by the
    weight's low byte over 255, the second's by the rest"""
    first, second = nodes0 // 3, nodes1 // 3
    w = (weight & 0xFF) / 255.0
    out = defaultdict(float)
    out[first] += w
    out[second] += 1.0 - w
    return {node: value for node, value in out.items() if value > 0.0}


def skin_distance(a: dict, b: dict) -> float:
    return sum(abs(a.get(node, 0.0) - b.get(node, 0.0)) for node in set(a) | set(b)) / 2.0


def strip_triangles(indices) -> list:
    """the strip's triangles, each wound as the game draws it; joins left out"""
    out = []
    for k in range(2, len(indices)):
        a, b, c = indices[k - 2], indices[k - 1], indices[k]
        if a == b or b == c or a == c:
            continue
        out.append((b, a, c) if k & 1 else (a, b, c))
    return out


def strip_join_count(indices) -> int:
    return sum(1 for k in range(2, len(indices))
               if len({indices[k - 2], indices[k - 1], indices[k]}) < 3)


# ---------- vectors and quadrics

def sub(a, b):
    return a[0] - b[0], a[1] - b[1], a[2] - b[2]


def cross(a, b):
    return a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]


def dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def plane_quadric(normal, point, weight: float) -> list:
    """the quadric of a plane (unit normal through point), times weight: the
    10 terms of the symmetric 4x4 matrix"""
    a, b, c = normal
    d = -dot(normal, point)
    return [weight * v for v in (a * a, a * b, a * c, a * d, b * b, b * c, b * d, c * c, c * d, d * d)]


def quadric_add(q, r) -> None:
    for index in range(10):
        q[index] += r[index]


def quadric_error(q, p) -> float:
    x, y, z = p
    return (q[0] * x * x + 2 * q[1] * x * y + 2 * q[2] * x * z + 2 * q[3] * x +
            q[4] * y * y + 2 * q[5] * y * z + 2 * q[6] * y +
            q[7] * z * z + 2 * q[8] * z + q[9])


# ---------- the simplification

class Simplifier:
    def __init__(self, positions: list, normals: list, skins: list, triangles: list, locked=None):
        self.normals, self.skins = normals, skins
        # the groups: vertices welded by position
        group_of = {}
        self.group = []
        self.position = []
        for position in positions:
            key = position
            if key not in group_of:
                group_of[key] = len(self.position)
                self.position.append(position)
            self.group.append(group_of[key])
        count = len(self.position)
        self.triangles = [list(t) for t in triangles]
        self.alive = [True] * len(triangles)
        self.live = len(triangles)
        self.incident = [set() for _ in range(count)]
        for index, (a, b, c) in enumerate(triangles):
            for vertex in (a, b, c):
                self.incident[self.group[vertex]].add(index)
        self.removed = [False] * count
        self.stamp = [0] * count
        self.quadric = [[0.0] * 10 for _ in range(count)]
        self.area = [0.0] * count          # the triangles' area each quadric holds
        self.refused = Counter()
        # (the groups no collapse may move: locked(position) is TRUE)
        self.locked = [bool(locked and locked(p)) for p in self.position]
        self._quadrics()
        self._sizes()

    def _sizes(self) -> None:
        """each group's piece's size squared: the connected triangles' bounding
        box's diagonal. A collapse's error is measured against its piece's
        size, so a small piece (a knob, a rivet) keeps its shape as a large
        one does, not only to the part's tolerance"""
        parent = list(range(len(self.position)))

        def find(x):
            while parent[x] != x:
                parent[x] = parent[parent[x]]
                x = parent[x]
            return x

        for t in range(len(self.triangles)):
            a, b, c = (find(x) for x in self.groups(t))
            parent[b] = a
            parent[find(c)] = a
        boxes = {}
        for g, p in enumerate(self.position):
            root = find(g)
            box = boxes.setdefault(root, [list(p), list(p)])
            for axis in range(3):
                box[0][axis] = min(box[0][axis], p[axis])
                box[1][axis] = max(box[1][axis], p[axis])
        def size2(low, high):
            return sum((high[axis] - low[axis]) ** 2 for axis in range(3))

        whole = size2([min(p[axis] for p in self.position) for axis in range(3)],
                      [max(p[axis] for p in self.position) for axis in range(3)])
        floor = PIECE_FLOOR * PIECE_FLOOR * whole
        self.size2 = [max(size2(*boxes[find(g)]), floor, 1e-12) for g in range(len(self.position))]

    # (a triangle's groups, its normal and area)
    def groups(self, t):
        return [self.group[v] for v in self.triangles[t]]

    def face(self, points):
        n = cross(sub(points[1], points[0]), sub(points[2], points[0]))
        length = math.sqrt(dot(n, n))
        return (n[0] / length, n[1] / length, n[2] / length) if length > 0 else None, length / 2

    def _quadrics(self) -> None:
        edges = defaultdict(list)        # an edge of groups -> (triangle, its vertices' pair)
        for t, tri in enumerate(self.triangles):
            g = self.groups(t)
            normal, area = self.face([self.position[x] for x in g])
            if normal is None:
                continue
            q = plane_quadric(normal, self.position[g[0]], area)
            for x in g:
                quadric_add(self.quadric[x], q)
                self.area[x] += area
            for i in range(3):
                a, b = g[i], g[(i + 1) % 3]
                edges[(min(a, b), max(a, b))].append((t, {tri[i], tri[(i + 1) % 3]}, normal))
        # planes along the open edges and the seams (an edge whose two
        # triangles use other vertices of the same points)
        for (a, b), uses in edges.items():
            if len(uses) == 2 and uses[0][1] == uses[1][1]:
                continue
            pa, pb = self.position[a], self.position[b]
            edge = sub(pb, pa)
            length2 = dot(edge, edge)
            for _, _, normal in uses:
                n = cross(edge, normal)
                size = math.sqrt(dot(n, n))
                if size <= 0:
                    continue
                q = plane_quadric((n[0] / size, n[1] / size, n[2] / size), pa, BOUNDARY_WEIGHT * length2)
                quadric_add(self.quadric[a], q)
                quadric_add(self.quadric[b], q)

    def neighbours(self, g) -> dict:
        """each neighbouring group, and how many triangles the edge to it has"""
        out = defaultdict(int)
        for t in self.incident[g]:
            for x in self.groups(t):
                if x != g:
                    out[x] += 1
        return out

    def evaluate(self, u: int, v: int):
        """the cost of moving group u onto group v, and the vertices' map;
        None if it may not"""
        if self.locked[u]:
            return self.refuse("locked")
        around = self.neighbours(u)
        edge = around.get(v, 0)
        if edge not in (1, 2) or any(count > 2 for count in around.values()):
            return self.refuse("not manifold")
        open_edges = [x for x, count in around.items() if count == 1]
        if open_edges:
            if len(open_edges) != 2 or edge != 1:
                return self.refuse("boundary")   # (a boundary vertex moves only along its boundary)
        elif edge != 2:
            return self.refuse("boundary")
        # the link condition: the two share only the triangles' third points
        shared = [t for t in self.incident[u] if v in self.groups(t)]
        thirds = {x for t in shared for x in self.groups(t) if x not in (u, v)}
        around_v = self.neighbours(v)
        if any(count > 2 for count in around_v.values()):
            return self.refuse("not manifold")
        if (set(around) & set(around_v)) != thirds:
            return self.refuse("link")
        if edge == 1 and len(around) == 2 and len(around_v) == 2:
            return self.refuse("link")   # (a lone triangle)
        # each of u's vertices onto v's across the edge
        mapping = {}
        for t in shared:
            tri = self.triangles[t]
            a = next(x for x in tri if self.group[x] == u)
            b = next(x for x in tri if self.group[x] == v)
            if mapping.setdefault(a, b) != b:
                return self.refuse("seam")
        staying = [t for t in self.incident[u] if t not in shared]
        for t in staying:
            if not any(x in mapping for x in self.triangles[t]):
                return self.refuse("seam")
        normal_cost = 0.0
        for a, b in mapping.items():
            if skin_distance(self.skins[a], self.skins[b]) > SKIN_TOLERANCE:
                return self.refuse("skin")
            normal_cost += 1.0 - dot(self.normals[a], self.normals[b])
        # the triangles that stay may not turn over, nor much
        target = self.position[v]
        for t in staying:
            g = self.groups(t)
            old = [self.position[x] for x in g]
            new = [target if x == u else self.position[x] for x in g]
            before, _ = self.face(old)
            after, _ = self.face(new)
            if after is None or (before is not None and dot(before, after) < MAX_TURN_COS):
                return self.refuse("turn")
        q = list(self.quadric[u])
        quadric_add(q, self.quadric[v])
        edge_vector = sub(self.position[u], target)
        # (a squared distance, the error over the triangles' area, against
        # the piece's size squared)
        cost = (max(quadric_error(q, target), 0.0) / max(self.area[u] + self.area[v], 1e-30) +
                NORMAL_WEIGHT * normal_cost * dot(edge_vector, edge_vector)) / self.size2[u]
        return cost, mapping

    def refuse(self, why: str):
        self.refused[why] += 1
        return None

    def best(self, u: int):
        best = None
        for v in self.neighbours(u):
            found = self.evaluate(u, v)
            if found and (best is None or found[0] < best[0]):
                best = (found[0], v)
        return best

    def collapse(self, u: int, v: int, mapping: dict) -> None:
        for t in list(self.incident[u]):
            g = self.groups(t)
            if v in g:
                self.alive[t] = False
                self.live -= 1
                for x in g:
                    self.incident[x].discard(t)
            else:
                self.triangles[t] = [mapping.get(x, x) for x in self.triangles[t]]
                self.incident[v].add(t)
        self.incident[u] = set()
        self.removed[u] = True
        quadric_add(self.quadric[v], self.quadric[u])
        self.area[v] += self.area[u]

    def run(self, target: int, max_error: float) -> list:
        heap = []
        self.stopped = "target" if self.live <= target else "no collapse left"

        def push(g):
            self.stamp[g] += 1
            found = self.best(g)
            if found:
                heapq.heappush(heap, (found[0], g, found[1], self.stamp[g]))

        for g in range(len(self.position)):
            if self.incident[g]:
                push(g)
        while heap and self.live > target:
            cost, u, v, stamp = heapq.heappop(heap)
            if self.removed[u] or stamp != self.stamp[u] or self.removed[v]:
                continue
            found = self.evaluate(u, v)
            # (a cost a hair under zero, two welded normals' dot a hair over
            # 1, would otherwise be pushed again for ever)
            if found is None or found[0] > cost + abs(cost) * 0.0001 + 1e-30:
                push(u)              # (its neighbourhood changed since)
                continue
            if cost > max_error:
                self.stopped = "error"
                break
            self.collapse(u, v, found[1])
            self.stopped = "target" if self.live <= target else "no collapse left"
            touched = set(self.neighbours(v)) | {v}
            for g in touched:
                push(g)
        return [tuple(self.triangles[t]) for t in range(len(self.triangles)) if self.alive[t]]


# ---------- strips

def stripify(triangles: list) -> list:
    """the triangles (each wound as drawn) as one strip of the game's kind:
    strips grown greedily both ways from the triangle with the fewest free
    neighbours, the longest of its three corners', joined"""
    if not triangles:
        return []
    by_edge = defaultdict(list)          # a directed edge -> the triangles that have it
    for t, (a, b, c) in enumerate(triangles):
        for x, y in ((a, b), (b, c), (c, a)):
            by_edge[(x, y)].append(t)
    used = [False] * len(triangles)

    def neighbours(t):
        a, b, c = triangles[t]
        return [s for x, y in ((a, b), (b, c), (c, a)) for s in by_edge.get((y, x), ()) if s != t]

    def free_count(t):
        return sum(1 for s in neighbours(t) if not used[s])

    def across(position, x, y, taken):
        """a free triangle that continues a strip ending x, y with its next
        index at position, and its third vertex: the triangle at an odd
        position k is wound s[k-1], s[k-2], s[k] (it has the edge y -> x),
        at an even one s[k-2], s[k-1], s[k] (x -> y)"""
        for s in by_edge.get((y, x) if position & 1 else (x, y), ()):
            if not used[s] and s not in taken:
                p, q, r = triangles[s]
                return s, ({p, q, r} - {x, y}).pop()
        return None

    def extend(strip, members, taken):
        """grown while a triangle continues it; where the next one's free
        neighbour is across its other edge, a swap (its first two indices
        again, one more index: a join of one triangle) turns to it"""
        while True:
            x, y = strip[-2], strip[-1]
            found = across(len(strip), x, y, taken)
            if not found:
                return
            s, z = found
            taken.add(s)
            if not across(len(strip) + 1, y, z, taken) and across(len(strip) + 2, x, z, taken):
                strip += [x, z]
            else:
                strip.append(z)
            members.append(s)

    def grow(t, rotation):
        """a strip through t, begun at one of its corners and grown forward,
        then backward (the strip reversed, which winds its triangles as they
        were when its length is even: a repeated first index makes it so)"""
        corners = tuple(triangles[t])
        strip = list(corners[rotation:] + corners[:rotation])
        members, taken = [t], {t}
        extend(strip, members, taken)
        back = strip[::-1] if len(strip) % 2 == 0 else [strip[-1]] + strip[::-1]
        count = len(members)
        extend(back, members, taken)
        if len(members) > count:
            strip = back
        return strip, members

    heap = [(free_count(t), t) for t in range(len(triangles))]
    heapq.heapify(heap)
    out = []
    while heap:
        count, start = heapq.heappop(heap)
        if used[start]:
            continue
        current = free_count(start)
        if current != count:
            heapq.heappush(heap, (current, start))
            continue
        best = None
        for rotation in range(3):
            strip, members = grow(start, rotation)
            # (the fewest indices a triangle, a join's 2.5 counted)
            if best is None or (len(strip) + 2.5) * len(best[1]) < (len(best[0]) + 2.5) * len(members):
                best = (strip, members)
        strip, members = best
        for t in members:
            used[t] = True
        for t in members:
            for s in neighbours(t):
                if not used[s]:
                    heapq.heappush(heap, (free_count(s), s))
        if out:
            # the join: the last index again and the next strip's first
            # (twice, if the strip would begin on an odd index)
            out += [out[-1], strip[0]]
            if len(out) & 1:
                out.append(strip[0])
        out.extend(strip)
    return out


def check_strip(strip: list, triangles: list) -> bool:
    """the strip draws these triangles, each once and wound the same"""
    def canonical(t):
        a, b, c = t
        rotations = [(a, b, c), (b, c, a), (c, a, b)]
        return min(rotations)
    return sorted(canonical(t) for t in strip_triangles(strip)) == sorted(canonical(t) for t in triangles)


# ---------- a part

def simplify_part(vertex_bytes: bytes, vertex_count: int, indices: list, ratio: float,
                  max_error_fraction: float, locked=None):
    """the part's new vertex bytes and strip, and what was done; None if it
    is left as it is. locked(position): TRUE for a point no collapse may
    move"""
    records = [vertex_bytes[i * VERTEX_SIZE:(i + 1) * VERTEX_SIZE] for i in range(vertex_count)]
    decoded = [VERTEX.unpack(r) for r in records]
    positions = [tuple(v[0:3]) for v in decoded]
    normals = [normal_unpack(v[3]) for v in decoded]
    skins = [skin_of(v[8], v[9], v[10]) for v in decoded]
    triangles = strip_triangles(indices)
    target = max(1, int(math.ceil(len(triangles) * ratio)))
    xs, ys, zs = zip(*positions)
    diagonal = math.sqrt((max(xs) - min(xs)) ** 2 + (max(ys) - min(ys)) ** 2 + (max(zs) - min(zs)) ** 2)
    # (phase BLD: the collapses' outcome carried, keyed to the part and the settings: results.py; the triangles kept,
    # as indices of the part's own vertices, no position)
    k = results.key("simplify", CODE, vertex_bytes[:vertex_count * VERTEX_SIZE], vertex_count, list(indices), ratio,
                    max_error_fraction, [bool(locked(p)) for p in positions] if locked else None)
    found = results.get("simplify", k)
    if found is not None:
        kept, stopped = [tuple(t) for t in found[0]], found[1]
    else:
        simplifier = Simplifier(positions, normals, skins, triangles, locked)
        kept = simplifier.run(target, max_error_fraction ** 2)
        stopped = simplifier.stopped
        results.put("simplify", k, [[list(t) for t in kept], stopped])
    strip = stripify(kept)
    if not check_strip(strip, kept):
        raise ValueError("the strip doesn't draw the simplified triangles")
    used = sorted({x for t in kept for x in t})
    remap = {old: new for new, old in enumerate(used)}
    new_strip = [remap[x] for x in strip]
    new_vertices = b"".join(records[x] for x in used)
    return new_vertices, len(used), new_strip, {
        "triangles": [len(triangles), len(kept)], "strip": [len(indices), len(new_strip)],
        "vertices": [vertex_count, len(used)], "stopped": stopped, "size": round(diagonal, 4)}

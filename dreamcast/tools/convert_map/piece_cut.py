"""A campaign piece's BSP cut to its clusters (phase CPF2; campaign_pieces.py's levers; converter only, no runtime
change). The design: an internal note, section 3.

**The collision cut** (`--collision-cut`). The collision BSP's leaves of the clusters a piece does not hold are emptied
(no bsp2d references; their flags, so their contents, stay); the 3D tree, its planes and every leaf keep their
indices, so a point finds the same leaf and cluster as before, anywhere. What only the emptied leaves reach goes:
their bsp2d references and nodes, and the surfaces, edges and vertices no kept surface needs, renumbered. Kept:
- every surface a kept leaf's bsp2d trees reach (the surfaces a test can hit);
- the ring of surfaces around them: every surface that shares a vertex with one, as data no leaf reaches, so that a
  kept surface's edges have both their surfaces, and its vertices their whole fans (the sphere and pill tests'
  features, the AI's walks around a vertex, the breakable surfaces' flood);
- every edge of a kept surface's ring, and their vertices.
An edge's link to a surface or edge that went is NONE; a vertex whose first edge went names a kept edge of its own.
The blocks indexed by collision surface or edge follow: the pathfinding surfaces' and edges' bytes (cut and
reordered), the breakable surfaces' collision surface (renumbered, NONE if it went).

**The other blocks cut** (`--bsp-cut`): only what a reader finds through an index the cut rewrites, no field
narrowed. The structure leaves of other clusters lose their surface references (the references compacted, each kept
leaf's first index rewritten); the other clusters' predicted resources, subclusters (with their surface indices) and
surface indices are emptied (count 0). Kept whole: every cluster element (its sky, fog, sounds, portal indices,
mirrors), the PVS, the portals, the render surfaces, the leaves, the nodes.

**The checker** (`check_collision`): the game's tests ported (bsp3d_test_point, collision_bsp_test_vector with
collision_leaf_test_vector, bsp2d_test_point and collision_surface_test_point), run on the whole BSP and on the cut
one, on sampled points and rays in the piece's clusters and around its gates' portals. A point must find the same
leaf; a ray whose answer (hit or miss) the whole BSP finds in a piece's leaf the same answer from the cut (hit or
miss, t, the surface mapped back, plane, flags, material, the leaves it passed). A ray the whole BSP stops in
another piece's leaf is counted apart (that geometry is absent by design). And the topology: each kept leaf's
surfaces' polygons, their edges' surfaces and their vertices' fans, mapped back, are the whole BSP's.
"""

import math
import random
import struct
from collections import defaultdict

from . import level_measure as lm

NONE = -1
NODE_SIGN = 0x80000000
MAX_RING = 64

# collision_bsp blocks: name -> (field in the collision_bsp element, element size, struct format)
COLLISION = {name: (field, size, fmt) for name, field, size, fmt, _ in lm.COLLISION_BLOCKS}
COLLISION_ORDER = [name for name, *_ in lm.COLLISION_BLOCKS]

# structure_bsp (structure_bsp_definitions.h) and its cluster (structure_visibility.c's structure_bsp_cluster)
SBSP_BREAKABLE_SURFACES, BREAKABLE_SURFACE_SIZE, BREAKABLE_COLLISION_SURFACE = 0x16C, 0x30, 0x10
SBSP_PATHFINDING_SURFACES, SBSP_PATHFINDING_EDGES = 0x1E4, 0x1F0
CLUSTER_PREDICTED_RESOURCES, CLUSTER_SUBCLUSTERS, CLUSTER_SURFACE_INDICES = 0x28, 0x34, 0x44
LEAF_SIZE, LEAF_REFERENCE_COUNT, LEAF_FIRST_REFERENCE = 16, 10, 12
SURFACE_REFERENCE_SIZE = 8

# collision test flags (collisions.h)
FRONT, BACK, IGNORE_TWO_SIDED, IGNORE_INVISIBLE, IGNORE_BREAKABLE = 1, 2, 4, 8, 16
SURFACE_TWO_SIDED, SURFACE_INVISIBLE, SURFACE_CLIMBABLE, SURFACE_BREAKABLE = 1, 2, 4, 8
LEAF_TWO_SIDED = 1
SOLID, EMPTY, SEMI_EMPTY, UNKNOWN = 0, 1, 2, 3
MAPPINGS = (((2, 1), (1, 2)), ((0, 2), (2, 0)), ((1, 0), (0, 1)))   # global_projection3d_mappings
MAX_BSP3D_DEPTH, MAX_BSP2D_DEPTH = 128, 128


class Collision:
    """one structure BSP's collision_bsp[0], its blocks as rows"""

    def __init__(self, data, reader, root):
        count, element = reader.block(root + lm.SBSP_COLLISION_BSP, lm.COLLISION_ELEMENT)
        self.element = element if count else None
        self.rows, self.starts = {}, {}
        for name in COLLISION_ORDER:
            field, size, fmt = COLLISION[name]
            n, start = reader.block(element + field, size) if count else (0, None)
            self.starts[name] = start
            self.rows[name] = list(struct.iter_unpack(fmt, data[start:start + n * size])) if n else []
        self.nodes = self.rows["bsp3d nodes"]
        self.planes = [struct.unpack("<4f", struct.pack("<4I", *p)) for p in self.rows["planes"]]
        self.leaves = self.rows["leaves"]
        self.refs = self.rows["bsp2d references"]
        self.nodes2 = [(struct.unpack("<3f", struct.pack("<3I", *n[:3])), n[3], n[4])
                       for n in self.rows["bsp2d nodes"]]
        self.surfaces = self.rows["surfaces"]
        self.edges = self.rows["edges"]
        self.points = [struct.unpack("<3f", struct.pack("<3I", *v[:3])) for v in self.rows["vertices"]]
        self.vertex_edge = [v[3] for v in self.rows["vertices"]]

    def block_bytes(self):
        return {name: len(self.rows[name]) * COLLISION[name][1] for name in COLLISION_ORDER}

    # ---------- topology
    def ring(self, s):
        """a surface's edges in ring order"""
        out = []
        e = self.surfaces[s][1]
        first = e
        while 0 <= e < len(self.edges) and len(out) < MAX_RING:
            out.append(e)
            edge = self.edges[e]
            e = edge[3] if edge[5] == s else edge[2]
            if e == first:
                break
        return out

    def topology(self):
        """every surface's ring and every vertex's surfaces (once a BSP)"""
        if getattr(self, "_rings", None) is None:
            self._rings = [self.ring(s) for s in range(len(self.surfaces))]
            self._vertex_surfaces = defaultdict(set)
            for s, ring in enumerate(self._rings):
                for e in ring:
                    self._vertex_surfaces[self.edges[e][0]].add(s)
                    self._vertex_surfaces[self.edges[e][1]].add(s)
        return self._rings, self._vertex_surfaces

    def leaf_surfaces(self, leaf):
        """the surfaces (and bsp2d nodes, references) a leaf's bsp2d trees reach"""
        _, count, first = self.leaves[leaf]
        surfaces, nodes, refs = set(), set(), []
        for r in range(first, first + max(0, count)):
            if not 0 <= r < len(self.refs):
                continue
            refs.append(r)
            todo = [self.refs[r][1]]
            while todo:
                n = todo.pop()
                if n == NONE:
                    continue
                if n < 0:
                    surfaces.add(n & 0x7FFFFFFF)
                    continue
                if n < len(self.nodes2) and n not in nodes:
                    nodes.add(n)
                    todo.extend(self.nodes2[n][1:])
        return surfaces, nodes, refs

    # ---------- the game's tests (bsp3d.c, bsp2d.c, collision_bsp.c), in double on both BSPs alike
    def test_point(self, p):
        n, depth = 0, 0
        while not n & NODE_SIGN:
            if n < 0 or n >= len(self.nodes) or depth >= MAX_BSP3D_DEPTH:
                return NONE
            depth += 1
            plane = self.planes[self.nodes[n][0]]
            n = self.nodes[n][1 + (plane[0] * p[0] + plane[1] * p[1] + plane[2] * p[2] - plane[3] >= 0.0)]
            n &= 0xFFFFFFFF
        return NONE if n == 0xFFFFFFFF else n & 0x7FFFFFFF

    def bsp2d_test_point(self, point2d, n):
        depth = 0
        while n >= 0:
            if n >= len(self.nodes2) or depth >= MAX_BSP2D_DEPTH:
                return NONE
            depth += 1
            (i, j, d), back, front = self.nodes2[n]
            n = (back, front)[(i * point2d[0] + j * point2d[1]) - d >= 0.0]
        return NONE if n == NONE else n & 0x7FFFFFFF

    def surface_test_point(self, breakable, s, projection, sign, point2d):
        if not 0 <= s < len(self.surfaces):
            return False
        surface = self.surfaces[s]
        first = surface[1]
        if not 0 <= first < len(self.edges):
            return False
        if surface[2] & SURFACE_BREAKABLE and breakable is not None:
            b = surface[3]
            if b < len(breakable) and not breakable[b]:
                return False
        mx, my = MAPPINGS[projection][sign]
        e, count = first, 0
        while True:
            edge = self.edges[e]
            reverse = edge[5] == s
            v0, v1 = self.points[edge[0 + reverse]], self.points[edge[1 - reverse]]
            p0 = (v0[mx], v0[my])
            p1 = (v1[mx], v1[my])
            a = (point2d[0] - p0[0], point2d[1] - p0[1])
            b = (p1[0] - p0[0], p1[1] - p0[1])
            if a[0] * b[1] - a[1] * b[0] > 0.0:
                return False
            e = edge[2 + reverse]
            count += 1
            if e == first or not (0 <= e < len(self.edges) and count < 8):
                return True

    def leaf_test_vector(self, breakable, point, vector, leaf, plane_index, t, test_surface):
        _, count, first = self.leaves[leaf]
        for r in range(first, first + count):
            designator, root = self.refs[r]
            if designator & 0x7FFFFFFF != plane_index:
                continue
            plane = self.planes[plane_index]
            ai, aj, ak = abs(plane[0]), abs(plane[1]), abs(plane[2])
            if ak >= aj and ak >= ai:
                projection = 2
            else:
                projection = 1 if aj >= ai else 0
            sign = (plane[projection] > 0.0) != (designator < 0)
            hit = (vector[0] * t + point[0], vector[1] * t + point[1], vector[2] * t + point[2])
            mx, my = MAPPINGS[projection][sign]
            point2d = (hit[mx], hit[my])
            s = self.bsp2d_test_point(point2d, root)
            if 0 <= s < len(self.surfaces) and (
                    not test_surface or self.surface_test_point(breakable, s, projection, sign, point2d)):
                return s
        return NONE

    def valid_leaf(self, leaf):
        if not 0 <= leaf < len(self.leaves):
            return False
        _, count, first = self.leaves[leaf]
        return count == 0 or (first >= 0 and count > 0 and first <= len(self.refs) - count)

    def test_vector(self, flags, point, vector, maximum_t=1.0, breakable=None):
        """collision_bsp_test_vector: (hit, t, surface, plane index, test leaf, leaves passed)"""
        state = {"t": max(0.0, maximum_t), "last_leaf": NONE, "last_plane": NONE, "last_contents": UNKNOWN,
                 "nodes_left": len(self.nodes), "leaves": [], "surface": NONE, "plane": NONE, "test_leaf": NONE}
        t = min(max(maximum_t, 0.0), 1.0)

        def recurse(n, t0, t1, depth):
            if not n & NODE_SIGN:
                if not (n < len(self.nodes) and depth < MAX_BSP3D_DEPTH):
                    return False
                state["nodes_left"] -= 1
                if state["nodes_left"] < 0:
                    return False
                node = self.nodes[n]
                plane = self.planes[node[0]]
                distance = plane[0] * point[0] + plane[1] * point[1] + plane[2] * point[2] - plane[3]
                dot = vector[0] * plane[0] + vector[1] * plane[1] + vector[2] * plane[2]
                d0, d1 = dot * t0 + distance, dot * t1 + distance
                back, front_ = d0 < 0.0 or d1 < 0.0, d0 >= 0.0 or d1 >= 0.0
                if back and front_:
                    front = dot > 0.0
                    tt = -(distance / dot)
                    if recurse(node[1 + (not front)] & 0xFFFFFFFF, t0, tt, depth + 1):
                        return True
                    if state["t"] <= tt:
                        return False
                    state["last_plane"] = node[0]
                    return recurse(node[1 + front] & 0xFFFFFFFF, tt, t1, depth + 1)
                return recurse(node[1 + front_] & 0xFFFFFFFF, t0, t1, depth + 1)
            leaf, contents, test_surface = NONE, SOLID, False
            if n != 0xFFFFFFFF and self.valid_leaf(n & 0x7FFFFFFF):
                leaf = n & 0x7FFFFFFF
                contents = SEMI_EMPTY if self.leaves[leaf][0] & LEAF_TWO_SIDED else EMPTY
            last = state["last_contents"]
            if flags & FRONT and last in (EMPTY, SEMI_EMPTY) and contents == SOLID:
                test = state["last_leaf"]
            elif flags & BACK and last == SOLID and contents in (EMPTY, SEMI_EMPTY):
                test = leaf
            elif not flags & IGNORE_TWO_SIDED and last == SEMI_EMPTY and contents == SEMI_EMPTY:
                test = state["last_leaf"] if flags & FRONT else leaf
                test_surface = True
            else:
                test = NONE
            if test != NONE:
                s = self.leaf_test_vector(breakable, point, vector, test, state["last_plane"], t0, test_surface)
                if s != NONE:
                    surface_flags = self.surfaces[s][2]
                    if (not surface_flags & SURFACE_INVISIBLE or not flags & IGNORE_INVISIBLE) and \
                            (not surface_flags & SURFACE_BREAKABLE or not flags & IGNORE_BREAKABLE):
                        state.update(t=t0, surface=s, plane=state["last_plane"], test_leaf=test)
                        return True
            if leaf != NONE:
                state["leaves"].append(leaf)
            state["last_leaf"], state["last_contents"] = leaf, contents
            return False

        hit = recurse(0, 0.0, t, 0)
        return hit, state


# ---------- the collision cut

def cut_collision(coll, keep_leaves):
    """the cut collision's blocks as bytes, and the maps old -> new of its surfaces and edges"""
    kept_refs, kept_nodes2, leaf_surfaces = set(), set(), set()
    for leaf in keep_leaves:
        surfaces, nodes, refs = coll.leaf_surfaces(leaf)
        leaf_surfaces |= surfaces
        kept_nodes2 |= nodes
        kept_refs.update(refs)
    # the ring: every surface sharing a vertex with a reached one
    rings, vertex_surfaces = coll.topology()
    keep_surfaces = set(leaf_surfaces)
    for s in leaf_surfaces:
        for e in rings[s]:
            keep_surfaces |= vertex_surfaces[coll.edges[e][0]] | vertex_surfaces[coll.edges[e][1]]
    keep_edges = set()
    for s in keep_surfaces:
        keep_edges.update(rings[s])
    keep_vertices = set()
    for e in keep_edges:
        keep_vertices.update(coll.edges[e][:2])

    def renumber(kept):
        order = sorted(kept)
        return order, {old: new for new, old in enumerate(order)}

    refs, ref_map = renumber(kept_refs)
    nodes2, node2_map = renumber(kept_nodes2)
    surfaces, surface_map = renumber(keep_surfaces)
    edges, edge_map = renumber(keep_edges)
    vertices, vertex_map = renumber(keep_vertices)
    keep_leaves = set(keep_leaves)
    out = {}
    rows = []
    for i, (flags, count, first) in enumerate(coll.leaves):
        if i in keep_leaves and count > 0:
            rows.append(struct.pack("<Hhi", flags, count, ref_map[first]))
        elif i in keep_leaves:
            rows.append(struct.pack("<Hhi", flags, count, first))
        else:
            rows.append(struct.pack("<Hhi", flags, 0, 0))
    out["leaves"] = b"".join(rows)

    def child2(c):
        if c == NONE:
            return NONE
        if c < 0:
            return -0x80000000 | surface_map[c & 0x7FFFFFFF]
        return node2_map[c]

    out["bsp2d references"] = b"".join(struct.pack("<ii", coll.refs[r][0], child2(coll.refs[r][1])) for r in refs)
    raw = coll.rows["bsp2d nodes"]
    out["bsp2d nodes"] = b"".join(struct.pack("<3Iii", *raw[n][:3], child2(raw[n][3]), child2(raw[n][4]))
                                  for n in nodes2)
    out["surfaces"] = b"".join(struct.pack("<iiBBh", coll.surfaces[s][0], edge_map[coll.surfaces[s][1]],
                                           *coll.surfaces[s][2:]) for s in surfaces)
    out["edges"] = b"".join(struct.pack("<6i", vertex_map[edge[0]], vertex_map[edge[1]],
                                        edge_map.get(edge[2], NONE), edge_map.get(edge[3], NONE),
                                        surface_map.get(edge[4], NONE), surface_map.get(edge[5], NONE))
                            for edge in (coll.edges[e] for e in edges))
    incident = defaultdict(list)
    for e in edges:
        incident[coll.edges[e][0]].append(e)
        incident[coll.edges[e][1]].append(e)
    rows = []
    for v in vertices:
        first = coll.vertex_edge[v]
        if first not in edge_map:
            first = min(incident[v])
        rows.append(struct.pack("<3Ii", *coll.rows["vertices"][v][:3], edge_map[first]))
    out["vertices"] = b"".join(rows)
    return out, {"surfaces": surface_map, "edges": edge_map, "vertices": vertex_map, "refs": ref_map,
                 "nodes2": node2_map, "leaf_surfaces": leaf_surfaces, "keep_surfaces": keep_surfaces}


class CutCollision(Collision):
    """a Collision from cut_collision's blocks (the planes and 3D nodes the whole BSP's)"""

    def __init__(self, whole, blocks):
        self.rows = dict(whole.rows)
        for name, data in blocks.items():
            self.rows[name] = list(struct.iter_unpack(COLLISION[name][2], data))
        self.nodes, self.planes = whole.nodes, whole.planes
        self.leaves = self.rows["leaves"]
        self.refs = self.rows["bsp2d references"]
        self.nodes2 = [(struct.unpack("<3f", struct.pack("<3I", *n[:3])), n[3], n[4])
                       for n in self.rows["bsp2d nodes"]]
        self.surfaces = self.rows["surfaces"]
        self.edges = self.rows["edges"]
        self.points = [struct.unpack("<3f", struct.pack("<3I", *v[:3])) for v in self.rows["vertices"]]
        self.vertex_edge = [v[3] for v in self.rows["vertices"]]


# ---------- the checker

def check_collision(whole, cut, maps, keep_leaves, leaf_cluster, clusters, model, gates, seed=1,
                    points=3000, rays_per_point=2, gate_samples=400):
    """the cut collision against the whole: (counts, differences listed)"""
    rng = random.Random(seed)
    clusters = set(clusters)
    keep_leaves = set(keep_leaves)
    inverse_surface = {new: old for old, new in maps["surfaces"].items()}
    inverse_edge = {new: old for old, new in maps["edges"].items()}
    inverse_vertex = {new: old for old, new in maps["vertices"].items()}
    counts = {"points": 0, "rays": 0, "gate_points": 0, "gate_rays": 0, "hits": 0, "beyond": 0,
              "differences": 0, "topology": 0, "topology_differences": 0}
    differences = []

    def in_piece(p):
        leaf = whole.test_point(p)
        return leaf != NONE and leaf < len(leaf_cluster) and leaf_cluster[leaf] in clusters

    def compare_point(p, kind):
        a, b = whole.test_point(p), cut.test_point(p)
        counts[kind] += 1
        if a != b:
            counts["differences"] += 1
            differences.append(("point", p, a, b))

    flag_sets = (FRONT, FRONT | BACK, FRONT | IGNORE_TWO_SIDED, BACK, FRONT | IGNORE_INVISIBLE | IGNORE_BREAKABLE)

    def compare_ray(p, v, kind):
        flags = flag_sets[rng.randrange(len(flag_sets))]
        hit_a, a = whole.test_vector(flags, p, v)
        hit_b, b = cut.test_vector(flags, p, v)
        counts[kind] += 1
        counts["hits"] += hit_a
        if hit_a and a["test_leaf"] not in keep_leaves:
            counts["beyond"] += 1
            return
        surface_b = inverse_surface.get(b["surface"], NONE) if hit_b else NONE
        same = (hit_a == hit_b and a["t"] == b["t"] and (not hit_a or (a["surface"] == surface_b and
                                                                      a["plane"] == b["plane"] and
                                                                      a["test_leaf"] == b["test_leaf"])))
        if same and hit_a:
            sa, sb = whole.surfaces[a["surface"]], cut.surfaces[b["surface"]]
            same = sa[0] == sb[0] and sa[2:] == sb[2:]
        if same:
            same = a["leaves"] == b["leaves"]
        if not same:
            counts["differences"] += 1
            if len(differences) < 20:
                differences.append(("ray", flags, p, v, (hit_a, a["t"], a["surface"], a["test_leaf"]),
                                    (hit_b, b["t"], surface_b, b["test_leaf"])))

    def direction(scale):
        while True:
            v = (rng.uniform(-1, 1), rng.uniform(-1, 1), rng.uniform(-1, 1))
            n = math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])
            if 0.1 < n <= 1.0:
                break
        if rng.random() < 0.3:      # a floor below or a ceiling above
            v = (v[0] * 0.2, v[1] * 0.2, -1.0 if rng.random() < 0.7 else 1.0)
        elif rng.random() < 0.3:    # a wall
            v = (v[0], v[1], 0.0)
        n = math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]) or 1.0
        return (v[0] / n * scale, v[1] / n * scale, v[2] / n * scale)

    # points and rays in the piece's clusters
    boxes = [model.cluster_box[c] for c in sorted(clusters)]
    tries = 0
    while counts["points"] < points and tries < points * 40:
        tries += 1
        low, high = boxes[rng.randrange(len(boxes))]
        p = tuple(rng.uniform(low[i], high[i]) for i in range(3))
        if not in_piece(p):
            continue
        compare_point(p, "points")
        for _ in range(rays_per_point):
            compare_ray(p, direction(rng.choice((0.5, 2.0, 8.0, 30.0))), "rays")
    # around the gates' portals: points within the portal's reach on both sides, rays every way and across
    for portal in gates:
        centre, normal = portal["centre"], portal["normal"]
        reach = max(1.0, math.sqrt(portal["area"]))
        for _ in range(gate_samples):
            p = tuple(centre[i] + rng.uniform(-reach, reach) * 0.75 + normal[i] * rng.uniform(-2.0, 2.0)
                      for i in range(3))
            compare_point(p, "gate_points")
            if not in_piece(p):
                continue
            compare_ray(p, direction(rng.choice((0.5, 2.0, 8.0))), "gate_rays")
            across = tuple(-normal[i] * rng.choice((-1, 1)) * 4.0 for i in range(3))
            compare_ray(p, across, "gate_rays")
    # every kept leaf, exhaustively: its references (planes) and their bsp2d trees node for node, surfaces mapped back
    def same_tree(a, b, depth=0):
        if a == NONE or b == NONE:
            return a == b
        if a < 0 or b < 0:
            return a < 0 and b < 0 and inverse_surface.get(b & 0x7FFFFFFF) == a & 0x7FFFFFFF
        if depth > MAX_BSP2D_DEPTH or a >= len(whole.nodes2) or b >= len(cut.nodes2):
            return False
        na, nb = whole.nodes2[a], cut.nodes2[b]
        return na[0] == nb[0] and same_tree(na[1], nb[1], depth + 1) and same_tree(na[2], nb[2], depth + 1)

    for leaf in sorted(keep_leaves):
        counts["leaves"] = counts.get("leaves", 0) + 1
        la, lb = whole.leaves[leaf], cut.leaves[leaf]
        same = la[:2] == lb[:2]
        for i in range(la[1] if same else 0):
            ra, rb = whole.refs[la[2] + i], cut.refs[lb[2] + i]
            if ra[0] != rb[0] or not same_tree(ra[1], rb[1]):
                same = False
                break
        if not same:
            counts["leaf_differences"] = counts.get("leaf_differences", 0) + 1
            if len(differences) < 20:
                differences.append(("leaf", leaf))
    counts.setdefault("leaf_differences", 0)
    # the topology: each surface a kept leaf reaches, its polygon, its edges' surfaces and its vertices' fans
    for s in sorted(maps["leaf_surfaces"]):
        counts["topology"] += 1
        new = maps["surfaces"][s]
        ring_a = whole.ring(s)
        ring_b = [inverse_edge.get(e) for e in cut.ring(new)]
        problem = ring_a != ring_b
        if not problem:
            for e in ring_a:
                ea, eb = whole.edges[e], cut.edges[maps["edges"][e]]
                if [inverse_vertex.get(x) for x in eb[:2]] != list(ea[:2]) or \
                        [inverse_edge.get(x, NONE) for x in eb[2:4]] != list(ea[2:4]) or \
                        [inverse_surface.get(x, NONE) for x in eb[4:6]] != list(ea[4:6]):
                    problem = True
                    break
                for v in ea[:2]:
                    nv = maps["vertices"][v]
                    if whole.points[v] != cut.points[nv] or \
                            inverse_edge.get(cut.vertex_edge[nv]) != whole.vertex_edge[v]:
                        problem = True
        if problem:
            counts["topology_differences"] += 1
            if len(differences) < 20:
                differences.append(("topology", s))
    return counts, differences


# ---------- the other blocks

def leaf_surface_references(data, reader, root, keep_leaves):
    """the structure leaves' surface references cut to the kept leaves: (new leaves bytes, new references bytes,
    the old sizes)"""
    count, start = reader.block(root + lm.SBSP_LEAVES, LEAF_SIZE)
    rcount, rstart = reader.block(root + lm.SBSP_SURFACE_REFERENCES, SURFACE_REFERENCE_SIZE)
    leaves = bytearray(data[start:start + count * LEAF_SIZE]) if count else bytearray()
    references = bytearray()
    for leaf in range(count):
        at = leaf * LEAF_SIZE
        n, first = struct.unpack_from("<hi", leaves, at + LEAF_REFERENCE_COUNT)
        if leaf in keep_leaves and n > 0 and 0 <= first and first + n <= rcount:
            struct.pack_into("<i", leaves, at + LEAF_FIRST_REFERENCE, len(references) // SURFACE_REFERENCE_SIZE)
            references += data[rstart + first * SURFACE_REFERENCE_SIZE:rstart + (first + n) * SURFACE_REFERENCE_SIZE]
        elif leaf not in keep_leaves:
            struct.pack_into("<hi", leaves, at + LEAF_REFERENCE_COUNT, 0, 0)
    return bytes(leaves), bytes(references), count * LEAF_SIZE, rcount * SURFACE_REFERENCE_SIZE

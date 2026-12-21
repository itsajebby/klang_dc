"""Phase ML (an internal note; an internal note section 1): fewer, larger structure meshlets.

A structure material's meshlets are made member by member (geometry.member_meshlets), so a small isolated patch of a
material is a meshlet of its own, two passes' hand-off each. This merges groups of one block (one material) by nearness:
two groups merge when the union holds at most 128 vertices (source vertices, once each), 256 triangles, 512 strip
indices and 32 pieces, the spheres of the two lie within GAP world units of each other (or they share a position), and the
merged sphere's radius is at most RATIO times the larger member's. The members' strips are kept as they are (no
restripping): the same triangles, the same strips, a bigger sphere. A merged meshlet is drawn whenever any of its
members' surfaces is seen, and the mask keeps the unseen members' triangles out of the walk: tier 1.

Exactness: the position grid and the base-uv grid stay the unmerged ones (geometry.blocks_of makes them first), and a merge
that would not fit the int16 steps of either is not made. The merge's table (geometry.HEADER_MERGE) lists each merged
meshlet's members (their original numbers, strip counts and origins), so that the HVIS bake can read the unmerged
meshlets: its sets are baked once per unmerged map and OR-ed per merged meshlet (hv_bake.py)."""
import math
from collections import defaultdict

from . import geometry as G

GAP = 2.0           # world units between two meshlets' spheres (an internal note: "near")
RATIO = 2.0         # the merged sphere's radius over the larger member's
LIMIT = 0.999 * 32767   # (the share of the int16 range a merged meshlet's extent may use)


def _row(source, index, meshlet, step):
    points = [source.positions[x] for x in meshlet.vertices]
    center, radius = G.sphere_of(points)
    origin = tuple(round(c / step) for c in center)
    return dict(members=[(index, len(meshlet.strips), origin)], meshlets=[meshlet], vertices=list(meshlet.vertices),
                have=set(meshlet.vertices), positions={tuple(source.positions[x]) for x in meshlet.vertices},
                triangles=sum(len(s) - 2 for s in meshlet.strips), indices=sum(len(s) + 1 for s in meshlet.strips),
                pieces=len(meshlet.pieces) if meshlet.pieces else 1, pieced=bool(meshlet.pieces),
                center=center, radius=radius, max_radius=radius, first=index)


def merge(source, meshlets, step, uv_step, stats=None):
    """the block's meshlets after the merge, in the order of each group's first member; each Meshlet's `members`
    [(original number, strips, origin in position steps)] is set (a lone meshlet's too)"""
    rows = {i: _row(source, i, m, step) for i, m in enumerate(meshlets)}
    owner = defaultdict(set)
    for i, g in rows.items():
        for p in g["positions"]:
            owner[p].add(i)

    def neighbours(i):
        g = rows[i]
        out = set()
        for p in g["positions"]:
            out |= owner[p]
        for j, h in rows.items():
            if j != i and math.dist(g["center"], h["center"]) - g["radius"] - h["radius"] <= GAP:
                out.add(j)
        out.discard(i)
        return out

    def fits(g, h):
        """the union's vertices, or None when the merge is not allowed"""
        if g["pieced"] != h["pieced"]:
            return None
        if g["triangles"] + h["triangles"] > G.MESHLET_TRIANGLES or g["indices"] + h["indices"] > G.MESHLET_INDICES:
            return None
        if g["pieced"] and g["pieces"] + h["pieces"] > G.PIECES_MOST:
            return None
        size = len(g["have"] | h["have"])
        if size > G.MESHLET_VERTICES:
            return None
        union = g["have"] | h["have"]
        points = [source.positions[x] for x in union]
        center, radius = G.sphere_of(points)
        if radius > RATIO * max(g["max_radius"], h["max_radius"]):
            return None
        if G.half_extent(points) > LIMIT * step:
            return None
        us, vs = zip(*(source.uvs[x] for x in union))
        if max(max(us) - min(us), max(vs) - min(vs)) / 2 > LIMIT * uv_step:
            return None
        return size, center, radius

    changed = True
    while changed:
        changed = False
        for i in sorted(rows, key=lambda k: (len(rows[k]["have"]), k)):
            if i not in rows:
                continue
            g = rows[i]
            best = None
            for j in neighbours(i):
                trial = fits(g, rows[j])
                if trial and (best is None or trial[0] > best[0]):
                    best = (trial[0], j, trial)
            if best is None:
                continue
            j, (_, center, radius) = best[1], best[2]
            h = rows.pop(j)
            for p in h["positions"]:
                owner[p].discard(j)
                owner[p].add(i)
            g["members"] += h["members"]
            g["meshlets"] += h["meshlets"]
            g["vertices"] += [x for x in h["vertices"] if x not in g["have"]]
            g["have"] |= h["have"]
            g["positions"] |= h["positions"]
            for k in ("triangles", "indices", "pieces"):
                g[k] += h[k]
            g["max_radius"] = max(g["max_radius"], h["max_radius"])
            g["center"], g["radius"] = center, radius
            g["first"] = min(g["first"], h["first"])
            changed = True
    out = []
    for g in sorted(rows.values(), key=lambda r: r["first"]):
        if len(g["meshlets"]) == 1:
            m = g["meshlets"][0]
            m.members = g["members"]
            out.append(m)
            continue
        # (the members in their original order: the strips, surfaces and pieces in that order)
        order = sorted(range(len(g["meshlets"])), key=lambda k: g["members"][k][0])
        members = [g["members"][k] for k in order]
        parts = [g["meshlets"][k] for k in order]
        vertices, have = [], set()
        for m in parts:
            for x in m.vertices:
                if x not in have:
                    have.add(x)
                    vertices.append(x)
        local = {x: n for n, x in enumerate(vertices)}
        strips, surfaces, pieces = [], [], []
        for m in parts:
            if g["pieced"]:
                pieces += [(surface, first + len(strips)) for surface, first in m.pieces]
            strips += [[local[m.vertices[x]] for x in strip] for strip in m.strips]
            surfaces += list(m.surfaces)
        merged = G.Meshlet(vertices, strips, surfaces, None, G.NO_NODE, pieces if g["pieced"] else None)
        merged.members = members
        out.append(merged)
    if stats is not None:
        stats["before"] = stats.get("before", 0) + len(meshlets)
        stats["after"] = stats.get("after", 0) + len(out)
        stats["vertices_before"] = stats.get("vertices_before", 0) + sum(len(m.vertices) for m in meshlets)
        stats["vertices_after"] = stats.get("vertices_after", 0) + sum(len(m.vertices) for m in out)
    return out

"""Hand-made stand-ins for a map's structure above the players' reach (phase DAM1, an internal note
and-standins.md; N102's class D2; cut tier 3, tier 4 from an upper level).

A stand-in is the same shape with fewer sides and rings: a pipe's every other line along it and every other ring
dropped, each by an edge collapse (a point moved onto its neighbour; the triangles on the edge between them vanish,
the others follow it). The data is geometry only, per map, in convert_map/standins/<map>.json, made offline by
standins_author.py:
    touched     the triangles it may change, each by its three corners' positions (rounded to 1/1000 wu)
    collapses   [[from point, to point], ...] in the order they are made
So it applies to the map's Sources as the trim has them when their GEOM blocks are built (geometry.blocks_of), after
the lightmap atlas has merged materials and moved their lightmap coordinates: the collapses are made again here,
over those Sources' own vertices.

Each collapse is checked here as it was offline (the same function): a point another triangle uses (pinned), on the
touched set's edge (unless it moves along that edge), whose move would turn a triangle more than FOLD degrees or grow
it more than GROWTH times, or break the surface's topology, stays. A moved triangle's vertex at the new point takes
the record of a vanishing triangle that shared its record at the old one (the same lightmap chart); else a new
vertex: the base map carried on in the triangle's plane, the lightmap coordinate of the old point (its chart
stretched). New vertices go after the material's Xbox ones; the block's map names none for them (geometry.encode).
An Xbox vertex only removed triangles used reads back as zeros (dc_xbox_native.c, geometry_xbox_vertex).

trim's --trim-standins sets STANDINS from the map's file; check_geometry.py checks the blocks as the game draws them.
"""
import json
import math
from collections import defaultdict
from pathlib import Path

HERE = Path(__file__).resolve().parent / "standins"
FOLD = 30.0            # the most a collapse may turn a triangle (a merged face is half its two faces' turn)
GROWTH = 4.5           # nor grow it more than this (two faces merged twice over, across and along)

# the map's data ({} unless trim's --trim-standins is on and the map has a file)
STANDINS = {}


def key(p):
    return (round(p[0], 3), round(p[1], 3), round(p[2], 3))


def triangle_key(points):
    return tuple(sorted(key(p) for p in points))


def load(map_name: str) -> dict:
    path = HERE / f"{map_name}.json"
    if not path.exists():
        return {}
    data = json.loads(path.read_text())
    return {"touched": {tuple(tuple(c) for c in t) for t in data["touched"]},
            "collapses": [(tuple(u), tuple(v)) for u, v in data["collapses"]], "map": data["map"]}


def sub(a, b): return (a[0] - b[0], a[1] - b[1], a[2] - b[2])
def cross(a, b): return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])
def dot(a, b): return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
def unit(a):
    length = math.sqrt(dot(a, a))
    return (a[0] / length, a[1] / length, a[2] / length) if length else (0.0, 0.0, 0.0)


def plane_axes(normal):
    helper = (1.0, 0.0, 0.0) if abs(normal[0]) < 0.9 else (0.0, 1.0, 0.0)
    u = unit(cross(normal, helper))
    return u, cross(normal, u)


def execute(corners, records, pinned, collapses, attributes, why=None):
    """make the collapses over the touched triangles: corners {t: [3 point keys]}, records {t: [3 records]} (changed in
    place); attributes(record) -> (position, uv, lightmap uv, normal); new(t, position, uv, lightmap uv, normal) ->
    record. Returns (the triangles still alive, the collapses made)"""
    new = attributes.new
    why = why if why is not None else defaultdict(int)
    alive = set(corners)
    by_point = defaultdict(set)
    edge_count = defaultdict(int)
    for t, c in corners.items():
        for i in range(3):
            by_point[c[i]].add(t)
            edge_count[frozenset((c[i], c[(i + 1) % 3]))] += 1

    def normal_of(c):
        return unit(cross(sub(c[1], c[0]), sub(c[2], c[0])))

    def area(c):
        n = cross(sub(c[1], c[0]), sub(c[2], c[0]))
        return math.sqrt(dot(n, n)) / 2

    made, gone_to = [], {}
    for u, v in collapses:
        while v in gone_to:
            v = gone_to[v]
        if u == v or not by_point.get(u) or not by_point.get(v):
            continue
        if u in pinned:
            why["pinned"] += 1
            continue
        edge_u = {w for e, n in edge_count.items() if n == 1 and u in e for w in e}
        if edge_u and v not in edge_u:
            why["on the edge"] += 1
            continue
        around_u = {w for t in by_point[u] for w in corners[t]} - {u}
        around_v = {w for t in by_point[v] for w in corners[t]} - {v}
        shared = [t for t in by_point[u] if v in corners[t]]
        if not shared or len(around_u & around_v) != len(shared):
            why["topology"] += 1
            continue
        moved, ok = {}, True
        for t in by_point[u]:
            if t in shared:
                continue
            c = [v if w == u else w for w in corners[t]]
            if len(set(c)) < 3 or dot(normal_of(corners[t]), normal_of(c)) < math.cos(math.radians(FOLD)) or \
                    area(c) > GROWTH * max(area(corners[t]), 1e-9):
                ok = False
                break
            moved[t] = c
        if not ok:
            why["would fold"] += 1
            continue
        swap = {}
        for t in shared:
            swap.setdefault(records[t][corners[t].index(u)], records[t][corners[t].index(v)])
        for t, c in moved.items():
            i = corners[t].index(u)
            ru = records[t][i]
            if ru in swap:
                records[t][i] = swap[ru]
            else:
                # the base map carried on in the triangle's own plane; the lightmap coordinate kept (stretched)
                _, uv_u, luv_u, n_u = attributes(ru)
                points = [attributes(r)[0] for r in records[t]]
                uvs = [attributes(r)[1] for r in records[t]]
                ua, va = plane_axes(normal_of(points))
                flat = [(dot(p, ua), dot(p, va)) for p in points]
                uv = uv_u
                d = (flat[1][0] - flat[0][0]) * (flat[2][1] - flat[0][1]) - (flat[2][0] - flat[0][0]) * \
                    (flat[1][1] - flat[0][1])
                if abs(d) > 1e-12:
                    x, y = dot(v, ua), dot(v, va)
                    b1 = ((x - flat[0][0]) * (flat[2][1] - flat[0][1]) - (flat[2][0] - flat[0][0]) *
                          (y - flat[0][1])) / d
                    b2 = ((flat[1][0] - flat[0][0]) * (y - flat[0][1]) - (x - flat[0][0]) *
                          (flat[1][1] - flat[0][1])) / d
                    uv = tuple(uvs[0][k] + b1 * (uvs[1][k] - uvs[0][k]) + b2 * (uvs[2][k] - uvs[0][k])
                               for k in range(2))
                records[t][i] = new(t, v, uv, luv_u, n_u)
                why["vertex made"] += 1
            corners[t] = c
        for t in shared:
            alive.discard(t)
            for w in corners[t]:
                by_point[w].discard(t)
            for i in range(3):
                e = frozenset((corners[t][i], corners[t][(i + 1) % 3]))
                edge_count[e] -= 1
        for t in moved:
            by_point[v].add(t)
        for e in [e for e in edge_count if u in e]:
            del edge_count[e]
        for t in by_point[v]:
            for i in range(3):
                e = frozenset((corners[t][i], corners[t][(i + 1) % 3]))
                edge_count[e] = sum(1 for s in by_point[corners[t][i]] if corners[t][(i + 1) % 3] in corners[s])
        del by_point[u]
        gone_to[u] = v
        made.append((u, v))
    return alive, made


def splice(sources) -> dict:
    """make the map's stand-ins over one BSP's structure Sources (in place); a report"""
    if not STANDINS or not sources:
        return {}
    touched_keys = STANDINS["touched"]
    corners, records, owner = {}, {}, {}
    pinned = set()
    for si, source in enumerate(sources):
        for t, tri in enumerate(source.triangles):
            points = [source.positions[x] for x in tri]
            if triangle_key(points) in touched_keys:
                corners[(si, t)] = [key(p) for p in points]
                records[(si, t)] = [(si, x) for x in tri]
                owner[(si, t)] = si
            else:
                pinned.update(key(p) for p in points)
    if not corners:
        return {}
    added = defaultdict(list)            # si: new vertices (position, uv, lightmap uv, normal)
    made_once = {}

    def attributes(record):
        si, x = record
        source = sources[si]
        if x >= source.vertex_count:
            return added[si][x - source.vertex_count]
        normal = source.normals[x] if source.normals is not None else (0.0, 0.0, 1.0)
        return source.positions[x], source.uvs[x], source.lightmap_uvs[x], normal

    def new(t, position, uv, luv, normal):
        si = owner[t]
        luv = tuple(int(round(min(32767, max(-32768, c)))) for c in luv)
        same = (si, key(position), round(uv[0], 4), round(uv[1], 4), luv)
        if same not in made_once:
            added[si].append((tuple(position), tuple(uv), luv, tuple(normal)))
            made_once[same] = (si, sources[si].vertex_count + len(added[si]) - 1)
        return made_once[same]
    attributes.new = new

    before = {r for rs in records.values() for r in rs}
    alive, made = execute(corners, records, pinned, STANDINS["collapses"], attributes)
    after = {r for t in alive for r in records[t]}
    for si, source in enumerate(sources):
        mine = [t for t in corners if t[0] == si]
        if not mine and not added[si]:
            continue
        changed = {t[1] for t in mine if t not in alive or records[t] != [(si, x) for x in source.triangles[t[1]]]}
        if not changed:
            continue
        triangles, surfaces = [], []
        for t, (tri, surface) in enumerate(zip(source.triangles, source.surfaces)):
            if t not in changed:
                triangles.append(tri)
                surfaces.append(surface)
            elif (si, t) in alive:
                triangles.append(tuple(x for _, x in records[(si, t)]))
                surfaces.append(surface)
        for position, uv, luv, normal in added[si]:
            source.positions.append(position)
            source.uvs.append(uv)
            source.lightmap_uvs.append(luv)
            if source.normals is not None:
                source.normals.append(normal)
        source.triangles, source.surfaces = triangles, surfaces
    return {"collapses": [len(made), len(STANDINS["collapses"])], "triangles": [len(corners), len(alive)],
            "vertices": [len(before), len(after)], "new_vertices": sum(len(v) for v in added.values())}

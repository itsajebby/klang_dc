"""Far versions of a map's structure (phase BAE, an internal note; trim's --trim-far-versions, off).

A far version is a simpler copy of one part of the structure (Boarding Action's ships: each one, as the other ship's
players see it), drawn in place of that part by a view whose eye is inside the version's eye box, the places a player
can be that see it only from afar. The user's pick E (2026-11-15, BAF's sheet an internal picture folder
baf-sheet-e.png): the part's opaque environment triangles welded across their materials into one mesh, collapsed
outward only within a pixel at each point's nearest distance from the eye box, re-baked into one texture (its light
and its materials' tints) and drawn as one structure material whose base map, the pattern, tiles over it, so the far
ship keeps its panels.

The data, per map, in convert_map/far_versions/<map>.json:
    versions        [{"name", "plane": [a, b, c, d]}]: a version takes the triangles whose centre p has
                    a.x + b.y + c.z + d >= 0; its eye box is the other side's floors (below)
    keep            words of shaders left as they are (a light strip whose detail the bake would blur away)
    split           "after": the groups' triangles collapsed as one mesh, then split by group (each far triangle the
                    group of the original under it): no locked boundary between the groups; else each group alone
    groups          [{"name", "pattern", "shaders", "pin"}]: each version is one far material a group, its triangles those of
                    the shaders named by a word in "shaders" (a group without it: every shader no other group names);
                    "pattern" a word of the shader whose base map is the group's pattern pass (the material colour
                    and base map's mean of each of its shaders are baked into the texture over it). A dark pattern
                    cannot carry a bright shader (the bake clamps at 1): Boarding Action's hull pattern, poa-tile, is
                    at most 0.28, so the bright panels are a group of their own under panel strip's pattern.
                    "pin": [u, v] for a pattern that is no tiling one (panel strip's map is a strip of different
                    panels, a grille and a yellow stripe): a chart that does not fit the pattern's own coordinates
                    takes that spot alone, its bake divided by the spot's colour
    view_pixel      a pixel's size at 1 wu in the finest view the version serves (2 views: 640 wide, 0.002188)
    pixels          the collapse's tolerance, in those pixels at each point's distance from the eye box (1)
    bake_pixels     the bake's texel, in those pixels at each chart's nearest distance (16 at 2 views: 8 at 4)
    chart_degrees   the most a chart's triangles turn from its first (45)
    band_ratio      a chart's triangles' nearest distances within one band of this ratio (1.5), so its texels are
                    the bake's size at each one's distance, not at its nearest
    eye_height      [low, high]: the eye above a floor (0.3, 2.2: crouched to the top of a jump)
    floors          [low corner, high corner]: the floors the eye box is made of lie in this box (Boarding Action's
                    decks: not the pit below them, nor the hulls' outer tops). An eye outside the eye box draws the
                    original, so a smaller box is never wrong, only used less
    drop_back       (phase BAE2; trim's --trim-far-versions-back) true: a far triangle every corner of the eye box lies
                    behind (on or behind its plane) is left out of the version. The structure is drawn with back faces
                    culled, so no eye in the box ever draws it: nothing seen changes (cut tier 1). The collapse and
                    the cover check run before; every original is still replaced and still baked
    one_pass        (phase BAE2's F; trim's --trim-far-versions-one-pass) true: the version drawn by its lightmap pass
                    alone (the pattern and detail passes go, as G1F's far structure): the bake is the light times each
                    shader's colour and base map's mean over the template's material colour (the lightmap pass's
                    multiplier), no pin; its record's magic FAR1 in place of FARV (cut tier 4)

What a version leaves as it is: every transparent piece, every alpha-tested or self-illuminated shader (the ladder,
the light strips), and every triangle on the other side.

The cover rule (the project plan section 2): a collapse is refused unless every original point it takes off lies on or behind
the new surface (the surface only moves toward its front: the far version contains the original), within the
tolerance; the mesh's open and non-manifold edges stay (no crack opens); every surface is drawn. Nothing is
fog-limited: the far version is drawn as far as the original was.

The eye box: the axis-aligned box of every eye over the other side's up-facing environment triangles (normal z at
least FLOOR_UP), from eye_height[0] to eye_height[1] above them. A point's tolerance is pixels x view_pixel x its
distance from the box; an eye outside the box (falling into the gap) draws the original.

The map: like fixtures_fold.py, a stage that returns an ordinary map (the BSP rebuilt by tag_rebuild.py and moved to
the file's end, since it grows), run after the lightmap atlas and the fixtures, before the walk:
- each version a new structure material of the pattern's shader, in a new lightmap of its own whose bitmap is the
  version's bake (a bitmap of the BSP's lightmap tag, in one of the slots the atlas freed: the tag data does not
  grow; its pixels RGB565 swizzled at the file's end, marked lightmap_atlas.MARKER_VQ, so the bitmaps plug-in makes
  it VQ at its own size);
- its vertices: the far mesh's, one a (position, chart): the pattern's coordinates (the chart's fit to the pattern
  shader's own coordinates where they fit, else the chart's plane at the pattern's mean scale) and the bake's;
- its surfaces after the BSP's last; no cluster names them (the game never walks them): the console sets them in a
  view whose eye is in the box (structure_visibility.c, dc_far_versions.c) and clears the originals then;
- FAR_RECORDS: the GEOM block of each version's material carries its eye box and its originals' surfaces
  (geometry.encode, FLAG_FAR).
"""

import heapq
import json
import math
import struct
from collections import defaultdict
from pathlib import Path

from . import fixtures_fold as FF
from . import geometry as G
from . import glow_bake as GB
from . import lightmap_atlas as LA
from . import materials as M
from . import tag_walk
from .tag_rebuild import Rebuild
from .xbox_bitmaps import BITMAP_DATA_SIZE, BITMAP_GROUP_BITMAPS_OFFSET, FLAG_POWER_OF_TWO, FLAG_SWIZZLED, \
    bitmaps_of, decode_level
from .xbox_map import XboxMap, group_name

HERE = Path(__file__).resolve().parent / "far_versions"
WELD = 0.005                # positions this close are one
FLOOR_UP = 0.7              # a floor's normal z at least
TURN = 0.5                  # a collapse may not turn a triangle more than 60 degrees (cos)
MIN_DISTANCE = 1.0          # a point's distance from the eye box, at least (wu)
GUTTER = 1                  # texels round each chart (the lightmap pass filters bilinearly: half a texel reads it)
SMALL_CHART = 8.0           # a chart of fewer texels joins a neighbour (a bevel's sliver), if it turns at most
SMALL_TURN = 85.0           # this many degrees from it
BAKE_SUPER = 2              # samples a texel side
SPOT = 8                    # a pinned pattern spot's colour: the mean of this many texels each way round it

# geometry.encode's: {(region, first surface): the far record's bytes}, set by apply
FAR_RECORDS = {}
# {region: the far versions' surface count} (G1's pieces count the walked surfaces only)
FAR_SURFACES = {}
# {(region, first surface): the BSP surfaces a version replaces}
FAR_ORIGINALS = {}
FAR_MAGIC = b"FARV"
FAR_ONE_PASS_MAGIC = b"FAR1"   # (phase BAE2's F: a far version drawn by its lightmap pass alone)


def _masks(surfaces):
    """[(word, bits)]: the surfaces as 32-bit words of a bit vector, by word"""
    words = defaultdict(int)
    for s in surfaces:
        words[s >> 5] |= 1 << (s & 31)
    return sorted(words.items())


def _runs(surfaces):
    runs = []
    for s in sorted(surfaces):
        if runs and runs[-1][0] + runs[-1][1] == s:
            runs[-1][1] += 1
        else:
            runs.append([s, 1])
    return runs


def signature_marks():
    """{region: {surface: a bit of its version's}}: each version's replaced surfaces, for G1's piece signatures
    (geometry.subcluster_signatures: bits 20-27, below the converter's reference marks)"""
    out = {}
    for number, ((region, _), surfaces) in enumerate(sorted(FAR_ORIGINALS.items())):
        into = out.setdefault(region, {})
        for surface in surfaces:
            into[surface] = into.get(surface, 0) | (1 << (20 + number % 8))
    return out


def surface_zones(xmap, region):
    """{BSP surface: its zones}: every subcluster (numbered over the BSP's clusters in turn, as the game's subcluster
    masks number them) that names it, unmarked"""
    reader, data = G.Reader(xmap), xmap.data
    file_offset, base, _ = reader.regions[region]
    root = file_offset + G.u32(data, file_offset) - base
    out, number = {}, 0
    for cluster in reader.block(region, root + GB.SBSP_CLUSTERS, GB.CLUSTER_SIZE):
        for sub in reader.block(region, cluster + GB.CLUSTER_SUBCLUSTERS, GB.SUBCLUSTER_SIZE):
            for reference in reader.block(region, sub + GB.SUBCLUSTER_SURFACES, 4):
                index = struct.unpack_from("<i", data, reference)[0]
                if index >= 0 and not index & ~G.SURFACE_INDEX_MASK:
                    out.setdefault(index, set()).add(number)
            number += 1
    return out


def load(name):
    path = HERE / f"{name}.json"
    return json.loads(path.read_text()) if path.exists() else None


# ---------- vectors

def _sub(a, b): return (a[0] - b[0], a[1] - b[1], a[2] - b[2])
def _add(a, b): return (a[0] + b[0], a[1] + b[1], a[2] + b[2])
def _scale(a, s): return (a[0] * s, a[1] * s, a[2] * s)
def _dot(a, b): return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
def _cross(a, b): return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])
def _norm(a): return math.sqrt(_dot(a, a))


def _unit(a):
    n = _norm(a)
    return _scale(a, 1.0 / n) if n > 1e-12 else (0.0, 0.0, 1.0)


def _closest(p, a, b, c):
    """the point of triangle abc nearest p (Ericson's)"""
    w = FF._closest_on_triangle(p, a, b, c)
    return tuple(w[0] * a[k] + w[1] * b[k] + w[2] * c[k] for k in range(3))


def _box_distance(p, box):
    lo, hi = box
    return math.sqrt(sum(max(lo[k] - p[k], 0.0, p[k] - hi[k]) ** 2 for k in range(3)))


# ---------- what a version takes

class Original:
    """one structure triangle a version replaces"""
    __slots__ = ("material", "surface", "points", "uvs", "luvs", "lightmap_records", "normal", "area", "pattern",
                 "group", "zones")

    def __init__(self, material, surface, points, uvs, luvs, records, pattern):
        self.material, self.surface, self.points, self.uvs, self.luvs = material, surface, points, uvs, luvs
        self.lightmap_records, self.pattern = records, pattern
        n = _cross(_sub(points[1], points[0]), _sub(points[2], points[0]))
        self.area = _norm(n) / 2
        self.normal = _unit(n)


def _shader_facts(xmap, shader, textures):
    """(alpha tested or self-illuminated: kept as it is, its multiplier: material colour x base map mean, its base
    map's tag index)"""
    d = xmap.data
    flags = struct.unpack_from("<H", d, shader.offset + M.SENV_FLAGS)[0]
    glow = struct.unpack_from("<i", d, shader.offset + M.SENV_SELF_ILLUMINATION_MAP + M.TAG_REFERENCE_INDEX)[0]
    base = struct.unpack_from("<i", d, shader.offset + GB.SENV_BASE_MAP + M.TAG_REFERENCE_INDEX)[0]
    kept = bool(flags & M.SENV_ALPHA_TESTED) or glow != -1
    return kept, GB.wall_multiplier(xmap, shader, textures), (base & 0xFFFF) if base != -1 else None


def eye_box(materials, plane, low, high, limits=None):
    """the box of the eyes over the up-facing environment triangles on the plane's other side (within limits)"""
    lo, hi = [float("inf")] * 3, [float("-inf")] * 3
    for m in materials:
        if m.group != "senv":
            continue
        for t in m.triangles:
            p = [m.positions[i] for i in t]
            centre = tuple(sum(q[k] for q in p) / 3 for k in range(3))
            if _dot(plane[:3], centre) + plane[3] >= 0:
                continue
            n = _unit(_cross(_sub(p[1], p[0]), _sub(p[2], p[0])))
            if n[2] < FLOOR_UP:
                continue
            if limits and any(not (limits[0][k] <= centre[k] <= limits[1][k]) for k in range(3)):
                continue
            for q in p:
                for k in range(3):
                    lo[k] = min(lo[k], q[k] + (low if k == 2 else 0.0))
                    hi[k] = max(hi[k], q[k] + (high if k == 2 else 0.0))
    return tuple(lo), tuple(hi)


# ---------- the merged mesh and its collapses (BAF's baf_merge.py, the whole part)

class Surface:
    """the original triangles, for "is this point within d of the original surface" (each triangle in the cells
    its box, grown by REACH, touches: a query looks in its own cell)"""
    CELL, REACH = 1.0, 0.3

    def __init__(self, triangles):
        self.cells = defaultdict(list)
        for tri in triangles:
            lo = [min(p[k] for p in tri) - self.REACH for k in range(3)]
            hi = [max(p[k] for p in tri) + self.REACH for k in range(3)]
            for x in range(int(math.floor(lo[0] / self.CELL)), int(math.floor(hi[0] / self.CELL)) + 1):
                for y in range(int(math.floor(lo[1] / self.CELL)), int(math.floor(hi[1] / self.CELL)) + 1):
                    for z in range(int(math.floor(lo[2] / self.CELL)), int(math.floor(hi[2] / self.CELL)) + 1):
                        self.cells[(x, y, z)].append(tri)

    def near(self, q, d, normal=None):
        """a point of the original surface within d of q (facing within about 78 degrees of normal, when given)"""
        for tri in self.cells.get(tuple(int(math.floor(q[k] / self.CELL)) for k in range(3)), ()):
            if _norm(_sub(_closest(q, *tri), q)) <= d:
                if normal is None:
                    return True
                n = _unit(_cross(_sub(tri[1], tri[0]), _sub(tri[2], tri[0])))
                if _dot(n, normal) > 0.2:
                    return True
        return False


class Front:
    """the transparent pieces' points (the lights on the walls, 0.01-0.03 wu off them): each must stay in front of
    the far surface, or it fails the depth test behind it and the piece is gone"""
    CELL = 1.0

    def __init__(self, points):
        self.cells = defaultdict(list)
        for p in points:
            self.cells[tuple(int(math.floor(p[k] / self.CELL)) for k in range(3))].append(p)

    def within(self, lo, hi):
        out = []
        for x in range(int(math.floor(lo[0] / self.CELL)), int(math.floor(hi[0] / self.CELL)) + 1):
            for y in range(int(math.floor(lo[1] / self.CELL)), int(math.floor(hi[1] / self.CELL)) + 1):
                for z in range(int(math.floor(lo[2] / self.CELL)), int(math.floor(hi[2] / self.CELL)) + 1):
                    out += self.cells.get((x, y, z), ())
        return out


FRONT_REACH = 0.25          # a transparent point this near a new triangle's plane, over it, must be in front of it
FRONT_MARGIN = 0.002        # by at least this (wu)


class Mesh:
    def __init__(self, points, triangles, tolerance, surface=None, tolerance_at=None, front=None):
        self.p = points
        self.tolerance = tolerance          # a position -> its tolerance (wu)
        # (the two-sided test: each new triangle's centre and edge middles within the tolerance at that point of the
        # original surface, so no triangle bridges a gap: far_hull.py's test)
        self.surface, self.tolerance_at, self.front = surface, tolerance_at, front
        self.tris = dict(enumerate(triangles))
        self.vt = defaultdict(set)
        for i, t in self.tris.items():
            for v in t:
                self.vt[v].add(i)
        edges = defaultdict(int)
        for t in triangles:
            for a, b in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0])):
                edges[(min(a, b), max(a, b))] += 1
        self.locked = set()
        for e, n in edges.items():
            if n != 2:
                self.locked.update(e)
        self.points = defaultdict(list)     # a triangle -> the original positions taken off onto it

    def neighbours(self, v):
        n = set()
        for t in self.vt[v]:
            n.update(self.tris[t])
        n.discard(v)
        return n

    def tn(self, tri):
        return _cross(_sub(self.p[tri[1]], self.p[tri[0]]), _sub(self.p[tri[2]], self.p[tri[0]]))

    def try_collapse(self, u, v):
        if u in self.locked:
            return None
        if len(self.neighbours(u) & self.neighbours(v)) != 2:
            return None
        keep, drop = {}, []
        for t in self.vt[u]:
            tri = self.tris[t]
            if v in tri:
                drop.append(t)
                continue
            new = tuple(v if x == u else x for x in tri)
            n0, n1 = self.tn(tri), self.tn(new)
            l0, l1 = _norm(n0), _norm(n1)
            if l1 < 1e-9 or _dot(n0, n1) < TURN * l0 * l1:
                return None
            keep[t] = new
        if not keep:
            return None
        if self.surface is not None:
            for a, b, c in keep.values():
                pa, pb, pc = self.p[a], self.p[b], self.p[c]
                # (its centre over an original facing its way: no triangle turned over by the collapses)
                centre = tuple((pa[k] + pb[k] + pc[k]) / 3 for k in range(3))
                if not self.surface.near(centre, self.tolerance_at(centre), _unit(self.tn((a, b, c)))):
                    return None
                for q in (tuple((pa[k] + pb[k]) / 2 for k in range(3)), tuple((pb[k] + pc[k]) / 2 for k in range(3)),
                          tuple((pc[k] + pa[k]) / 2 for k in range(3))):
                    if not self.surface.near(q, self.tolerance_at(q)):
                        return None
        if self.front is not None:
            for a, b, c in keep.values():
                pa, pb, pc = self.p[a], self.p[b], self.p[c]
                lo = [min(pa[k], pb[k], pc[k]) - FRONT_REACH for k in range(3)]
                hi = [max(pa[k], pb[k], pc[k]) + FRONT_REACH for k in range(3)]
                candidates = self.front.within(lo, hi)
                if not candidates:
                    continue
                n = _unit(_cross(_sub(pb, pa), _sub(pc, pa)))
                for q in candidates:
                    d = _dot(_sub(q, pa), n)
                    if abs(d) > FRONT_REACH or d >= FRONT_MARGIN:
                        continue
                    # (over the triangle: its foot inside it)
                    foot = _sub(q, _scale(n, d))
                    w = FF._closest_on_triangle(foot, pa, pb, pc)
                    at = tuple(w[0] * pa[k] + w[1] * pb[k] + w[2] * pc[k] for k in range(3))
                    if _norm(_sub(at, foot)) < 1e-4:
                        return None
        pts = [u]
        for t in self.vt[u]:
            pts.extend(self.points[t])
        home = {}
        for q in pts:
            best = None
            for t, (a, b, c) in keep.items():
                at = _closest(self.p[q], self.p[a], self.p[b], self.p[c])
                d = _norm(_sub(at, self.p[q]))
                if best is None or d < best[0]:
                    best = (d, t, at)
            d, t, at = best
            if d > self.tolerance[q]:
                return None
            if d > 1e-4:
                n = self.tn(keep[t])
                # (q in front of the new surface: the surface moved back, uncovering what it hid)
                if _dot(_sub(self.p[q], at), n) > 1e-4 * _norm(n):
                    return None
            home[q] = t
        return keep, drop, home

    def collapse(self, u, v, keep, drop, home):
        for t in list(self.vt[u]):
            self.points.pop(t, None)
        for t in drop:
            for x in self.tris[t]:
                self.vt[x].discard(t)
            del self.tris[t]
        for t, new in keep.items():
            self.tris[t] = new
            self.vt[v].add(t)
        for q, t in home.items():
            self.points[t].append(q)
        del self.vt[u]

    def simplify(self):
        heap = []

        def cost(u, v):
            return _norm(_sub(self.p[u], self.p[v]))

        for u in self.vt:
            if u not in self.locked:
                for v in self.neighbours(u):
                    heapq.heappush(heap, (cost(u, v), u, v))
        while heap:
            _, u, v = heapq.heappop(heap)
            if u not in self.vt or v not in self.vt or v not in self.neighbours(u):
                continue
            r = self.try_collapse(u, v)
            if r is None:
                continue
            self.collapse(u, v, *r)
            for w in self.neighbours(v) | {v}:
                if w in self.locked or w not in self.vt:
                    continue
                for x in self.neighbours(w):
                    heapq.heappush(heap, (cost(w, x), w, x))


def check(mesh, box, view_pixel):
    """the cover rule measured: each original position's distance from the far mesh and how far it pokes out in
    front of it (the far version shrunk there: it must not), in pixels at its distance from the eye box; (worst
    distance, worst poke, positions)"""
    P = mesh.p
    cell = 2.0
    grid = defaultdict(list)
    for i, t in mesh.tris.items():
        lo = [min(P[v][k] for v in t) for k in range(3)]
        hi = [max(P[v][k] for v in t) for k in range(3)]
        for x in range(int(math.floor(lo[0] / cell)), int(math.floor(hi[0] / cell)) + 1):
            for y in range(int(math.floor(lo[1] / cell)), int(math.floor(hi[1] / cell)) + 1):
                for z in range(int(math.floor(lo[2] / cell)), int(math.floor(hi[2] / cell)) + 1):
                    grid[(x, y, z)].append(i)
    worst_distance = worst_poke = 0.0
    for p in P:
        g = tuple(int(math.floor(p[k] / cell)) for k in range(3))
        best = None
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                for dz in (-1, 0, 1):
                    for i in grid.get((g[0] + dx, g[1] + dy, g[2] + dz), ()):
                        t = mesh.tris[i]
                        q = _closest(p, P[t[0]], P[t[1]], P[t[2]])
                        d = _norm(_sub(p, q))
                        if best is None or d < best[0]:
                            best = (d, q, i)
        if best is None:
            continue
        d, q, i = best
        pixel = view_pixel * max(_box_distance(p, box), MIN_DISTANCE)
        n = _unit(mesh.tn(mesh.tris[i]))
        poke = _dot(_sub(p, q), n)
        worst_distance = max(worst_distance, d / pixel)
        if d > 1e-4:
            worst_poke = max(worst_poke, poke / pixel)
    return worst_distance, worst_poke, len(P)


# ---------- charts, their texels and the packing

class Chart:
    def __init__(self, number, normal):
        self.number, self.normal = number, normal
        self.axes = _plane_axes(normal)
        self.triangles = []             # far triangle ids
        self.originals = []             # Original
        self.distance = float("inf")
        self.texel = 0.0                # wu a texel
        self.low = self.high = (0.0, 0.0)
        self.at = (0, 0)                # its texel rectangle's corner in the bake (gutter included)
        self.size = (0, 0)
        self.pattern = None             # (a, b, c, d, e, f): u = a s + b t + c, v = d s + e t + f

    def project(self, p):
        return (_dot(p, self.axes[0]), _dot(p, self.axes[1]))

    def texel_of(self, p):
        """a point's place in the bake, in texels"""
        s, t = self.project(p)
        return (self.at[0] + GUTTER + (s - self.low[0]) / self.texel, self.at[1] + GUTTER + (t - self.low[1]) / self.texel)


def _plane_axes(n):
    a = (1.0, 0.0, 0.0) if abs(n[0]) < 0.9 else (0.0, 1.0, 0.0)
    u = _unit(_cross(n, a))
    return u, _cross(n, u)


def _charts(mesh, degrees, band=None):
    T = mesh.tris
    band = band or {}
    normals = {i: _unit(mesh.tn(t)) for i, t in T.items()}
    area = {i: _norm(mesh.tn(t)) / 2 for i, t in T.items()}
    adjacency = defaultdict(list)
    for i, t in T.items():
        for a, b in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0])):
            adjacency[(min(a, b), max(a, b))].append(i)
    limit = math.cos(math.radians(degrees))
    chart_of, charts = {}, []
    # (seeds largest first: a chart takes its plane from its largest triangle)
    for seed in sorted(T, key=lambda i: -area[i]):
        if seed in chart_of:
            continue
        chart = Chart(len(charts), normals[seed])
        charts.append(chart)
        chart_of[seed] = chart
        stack = [seed]
        while stack:
            i = stack.pop()
            chart.triangles.append(i)
            t = T[i]
            for a, b in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0])):
                for j in adjacency[(min(a, b), max(a, b))]:
                    if j not in chart_of and _dot(normals[j], chart.normal) > limit and \
                            band.get(j) == band.get(seed):
                        chart_of[j] = chart
                        stack.append(j)
    return charts, chart_of


def _pack(rects, width):
    """skyline packing of (w, h) rectangles (each even) into a strip width wide, tallest first, each at the lowest
    place it fits (then the leftmost): [(x, y)], the height"""
    order = sorted(range(len(rects)), key=lambda i: (-rects[i][1], -rects[i][0]))
    at = [None] * len(rects)
    sky = [0] * (width // 2)                # the skyline's height every 2 texels
    for i in order:
        w, h = rects[i]
        if w > width:
            return None, None
        cells = w // 2
        best = None
        run_max = None
        for x in range(0, len(sky) - cells + 1):
            y = max(sky[x:x + cells])
            if best is None or y < best[1]:
                best = (x, y)
                if y == 0:
                    break
        x, y = best
        at[i] = (2 * x, y)
        for k in range(x, x + cells):
            sky[k] = y + h
        del run_max
    return at, max(sky)


def _join_small(mesh, charts, chart_of):
    """each chart of fewer than SMALL_CHART texels into the neighbour sharing an edge that turns least from it (at
    most SMALL_TURN degrees), smallest first; the charts left, numbered again"""
    T = mesh.tris
    adjacency = defaultdict(list)
    for i, t in T.items():
        for a, b in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0])):
            adjacency[(min(a, b), max(a, b))].append(i)
    limit = math.cos(math.radians(SMALL_TURN))

    def texels(chart):
        return sum(_norm(mesh.tn(T[i])) / 2 for i in chart.triangles) / (chart.texel * chart.texel)

    for chart in sorted(charts, key=texels):
        if texels(chart) >= SMALL_CHART:
            continue
        best = None
        for i in chart.triangles:
            t = T[i]
            for a, b in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0])):
                for j in adjacency[(min(a, b), max(a, b))]:
                    other = chart_of[j]
                    if other is chart:
                        continue
                    d = _dot(other.normal, chart.normal)
                    if d > limit and (best is None or d > best[0]):
                        best = (d, other)
        if best:
            other = best[1]
            other.triangles += chart.triangles
            for i in chart.triangles:
                chart_of[i] = other
            chart.triangles = []
    left = [c for c in charts if c.triangles]
    for number, chart in enumerate(left):
        chart.number = number
    return left


def _orient(chart, points):
    """the chart's axes turned in its plane to its points' tightest rectangle (of its edges' directions)"""
    u0, v0 = _plane_axes(chart.normal)
    st = [(_dot(p, u0), _dot(p, v0)) for p in points]
    angles = {0.0}
    for k in range(0, len(st) - 2, 3):
        for a, b in ((0, 1), (1, 2), (2, 0)):
            ds, dt = st[k + b][0] - st[k + a][0], st[k + b][1] - st[k + a][1]
            if ds * ds + dt * dt > 1e-8:
                angles.add(round(math.atan2(dt, ds) % (math.pi / 2), 3))
    best = None
    for angle in sorted(angles)[:64]:
        c, s = math.cos(angle), math.sin(angle)
        xs = [c * a + s * b for a, b in st]
        ys = [-s * a + c * b for a, b in st]
        area = (max(xs) - min(xs) + 1e-3) * (max(ys) - min(ys) + 1e-3)
        if best is None or area < best[0]:
            best = (area, c, s)
    _, c, s = best
    chart.axes = (_add(_scale(u0, c), _scale(v0, s)), _add(_scale(u0, -s), _scale(v0, c)))


# ---------- one version

class Version:
    def __init__(self, spec, name, plane, group=None):
        self.spec, self.name, self.plane, self.group = spec, name, plane, group
        self.box = None
        self.originals = []
        self.report = {"name": name}


def _in_group(name, group, groups):
    if group.get("shaders") is not None:
        return any(k in name for k in group["shaders"])
    return not any(any(k in name for k in g.get("shaders") or ()) for g in groups if g is not group)


def _front_points(materials, plane):
    """the transparent structure's points on the plane's side (and its triangles' centres and edge middles)"""
    out = []
    for m in materials:
        if m.group == "senv":
            continue
        for t in m.triangles:
            p = [m.positions[i] for i in t]
            centre = tuple(sum(q[k] for q in p) / 3 for k in range(3))
            if _dot(plane[:3], centre) + plane[3] < 0:
                continue
            out += p + [centre] + [tuple((p[a][k] + p[b][k]) / 2 for k in range(3)) for a, b in ((0, 1), (1, 2), (2, 0))]
    return out


def _drawn_winding(materials):
    """(phase BAE2) the materials with each triangle's winding turned, so that in this module a triangle's front is
    the side its winding's normal (cross(b - a, c - a)) points to. The map's own winding is the other way: the
    structure is drawn with counter-clockwise triangles culled, and a drawn face's front is the side that normal
    points away from (hv_bake.front_normal). Until 2026-11-23 this module took the map's winding as it is, so its
    "outward only" collapse moved the far surface inward (within the tolerance), its eye box stood on the ceilings,
    and the bake's facing tests were mirrored; the far triangles are written back in the map's winding"""
    for m in materials:
        m.triangles = [(a, c, b) for a, b, c in m.triangles]
    return materials


def _box_corners(box):
    return [(x, y, z) for x in (box[0][0], box[1][0]) for y in (box[0][1], box[1][1]) for z in (box[0][2], box[1][2])]


def _drop_back(mesh, box, log):
    """(phase BAE2, spec["drop_back"]) the far triangles that face away from every eye in the box left out: the
    structure's back faces are culled (dc_xbox_native.c, DC_PVR_CULL_COUNTER_CLOCKWISE), so none of them is drawn by a
    view whose eye is in the box, the only views that draw the version. Returns how many were left out"""
    corners = _box_corners(box)
    dropped = 0
    for i, t in list(mesh.tris.items()):
        a, b, c = (mesh.p[v] for v in t)
        n = _cross(_sub(b, a), _sub(c, a))
        if _norm(n) > 1e-12 and any(_dot(n, _sub(q, a)) > 0.0 for q in corners):
            continue
        for v in t:
            mesh.vt[v].discard(i)
            if not mesh.vt[v]:
                del mesh.vt[v]
        del mesh.tris[i]
        dropped += 1
    log(f"far versions: {dropped} far triangles face away from every eye in the box: left out")
    return dropped


def _collapsed(spec, plane, materials, facts, box, groups, log):
    """(phase BAE, "split": "after") the part's triangles of every group as one mesh, collapsed once; each far
    triangle then given to the group of the original nearest its centre that faces its way, and each original to
    the group of its nearest far triangle: the groups' meshes share their boundary as the collapse left it (no lock
    between them), and a group's bake takes the originals under its triangles. ({group index: (mesh, originals)},
    the cover check over the whole mesh)"""
    view_pixel, pixels = spec["view_pixel"], spec.get("pixels", 1.0)
    keep = spec.get("keep", ())
    originals = []
    for m in materials:
        if m.group != "senv" or facts[m.shader.index][0] or not m.luvs or any(k in m.shader.name for k in keep):
            continue
        g = next((i for i, group in enumerate(groups) if _in_group(m.shader.name, group, groups)), None)
        if g is None:
            continue
        for t, surface in zip(m.triangles, m.surfaces):
            points = tuple(m.positions[i] for i in t)
            centre = tuple(sum(q[k] for q in points) / 3 for k in range(3))
            if _dot(plane[:3], centre) + plane[3] < 0:
                continue
            o = Original(m, surface, points, tuple(m.uvs[i] for i in t), tuple(m.luvs[i] for i in t),
                         tuple(m.lightmap_records[i] for i in t) if m.lightmap_records else (0, 0, 0), False)
            o.group = g
            if o.area > 1e-9:
                originals.append(o)
    key, P, triangles = {}, [], []
    for o in originals:
        ids = []
        for p in o.points:
            k = tuple(round(c / WELD) for c in p)
            if k not in key:
                key[k] = len(P)
                P.append(p)
            ids.append(key[k])
        if len(set(ids)) == 3:
            triangles.append(tuple(ids))
    tolerance = [pixels * view_pixel * max(_box_distance(p, box), MIN_DISTANCE) for p in P]
    mesh = Mesh(P, triangles, tolerance, Surface([o.points for o in originals]),
                lambda q: pixels * view_pixel * max(_box_distance(q, box), MIN_DISTANCE),
                Front(_front_points(materials, plane)))
    mesh.simplify()
    cover = check(mesh, box, view_pixel)
    dropped = _drop_back(mesh, box, log) if spec.get("drop_back") else 0
    normals = {i: _unit(mesh.tn(t)) for i, t in mesh.tris.items()}
    # (each far triangle's group: the original nearest its centre facing its way)
    cell = 2.0
    grid = defaultdict(list)
    for o in originals:
        c = tuple(sum(q[k] for q in o.points) / 3 for k in range(3))
        grid[tuple(int(math.floor(c[k] / cell)) for k in range(3))].append(o)
    group_of = {}
    for i, t in mesh.tris.items():
        c = tuple(sum(P[v][k] for v in t) / 3 for k in range(3))
        g = tuple(int(math.floor(c[k] / cell)) for k in range(3))
        best = None
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                for dz in (-1, 0, 1):
                    for o in grid.get((g[0] + dx, g[1] + dy, g[2] + dz), ()):
                        if _dot(o.normal, normals[i]) < 0.3:
                            continue
                        d = _norm(_sub(_closest(c, *o.points), c))
                        if best is None or d < best[0]:
                            best = (d, o.group)
        group_of[i] = best[1] if best else 0
    # (each original's group: its nearest far triangle's)
    tgrid = defaultdict(list)
    for i, t in mesh.tris.items():
        lo = [min(P[v][k] for v in t) for k in range(3)]
        hi = [max(P[v][k] for v in t) for k in range(3)]
        for x in range(int(math.floor(lo[0] / cell)), int(math.floor(hi[0] / cell)) + 1):
            for y in range(int(math.floor(lo[1] / cell)), int(math.floor(hi[1] / cell)) + 1):
                for z in range(int(math.floor(lo[2] / cell)), int(math.floor(hi[2] / cell)) + 1):
                    tgrid[(x, y, z)].append(i)
    out = {g: ([], []) for g in range(len(groups))}
    for o in originals:
        c = tuple(sum(q[k] for q in o.points) / 3 for k in range(3))
        g = tuple(int(math.floor(c[k] / cell)) for k in range(3))
        best = None
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                for dz in (-1, 0, 1):
                    for i in tgrid.get((g[0] + dx, g[1] + dy, g[2] + dz), ()):
                        if _dot(normals[i], o.normal) < 0.3:
                            continue
                        t = mesh.tris[i]
                        d = _norm(_sub(_closest(c, P[t[0]], P[t[1]], P[t[2]]), c))
                        if best is None or d < best[0]:
                            best = (d, i)
        out[group_of[best[1]] if best else o.group][1].append(o)
    for g in range(len(groups)):
        sub = Mesh.__new__(Mesh)
        sub.p, sub.tolerance, sub.locked, sub.points = P, tolerance, mesh.locked, mesh.points
        sub.tris = {i: t for i, t in mesh.tris.items() if group_of[i] == g}
        sub.vt = defaultdict(set)
        for i, t in sub.tris.items():
            for v in t:
                sub.vt[v].add(i)
        out[g] = (sub, out[g][1])
    log(f"far versions: {len(originals)} triangles -> {len(mesh.tris)} as one mesh, split by group: "
        f"{[len(out[g][0].tris) for g in out]}")
    return out, cover, (len(originals), len(P), len(mesh.locked), dropped), originals


def _build(version, materials, facts, pattern_index, log, split=None):
    spec = version.spec
    plane = version.plane
    view_pixel, pixels = spec["view_pixel"], spec.get("pixels", 1.0)
    low, high = spec.get("eye_height", (0.3, 2.2))
    version.box = eye_box(materials, plane, low, high, spec.get("floors"))
    box = version.box
    keep = spec.get("keep", ())
    if split is not None:
        if plane not in split:
            split[plane] = _collapsed(spec, plane, materials, facts, box, spec["groups"], log)
        by_group, cover, counts, everything = split[plane]
        mesh, version.originals = by_group[spec["groups"].index(version.group)]
        version.all_originals = everything
        for o in version.originals:
            o.pattern = o.material.shader.index == pattern_index
        version.mesh = mesh
        version.report.update(eye_box=[list(map(lambda v: round(v, 3), c)) for c in box],
                              originals=len(version.originals), triangles=[counts[0], len(mesh.tris)],
                              back_dropped=counts[3],
                              cover_worst_distance_px=round(cover[0], 3), cover_worst_poke_px=round(cover[1], 4))
        P = mesh.p
        _charted(version, spec, mesh, P, box, view_pixel, log)
        return
    for m in materials:
        if m.group != "senv" or facts[m.shader.index][0] or not m.luvs or any(k in m.shader.name for k in keep):
            continue
        if version.group is not None and not _in_group(m.shader.name, version.group, version.spec["groups"]):
            continue
        for t, surface in zip(m.triangles, m.surfaces):
            points = tuple(m.positions[i] for i in t)
            centre = tuple(sum(q[k] for q in points) / 3 for k in range(3))
            if _dot(plane[:3], centre) + plane[3] < 0:
                continue
            o = Original(m, surface, points, tuple(m.uvs[i] for i in t), tuple(m.luvs[i] for i in t),
                         tuple(m.lightmap_records[i] for i in t) if m.lightmap_records else (0, 0, 0),
                         m.shader.index == pattern_index)
            if o.area > 1e-9:
                version.originals.append(o)
    # (welded by position)
    key, P, triangles = {}, [], []
    for o in version.originals:
        ids = []
        for p in o.points:
            k = tuple(round(c / WELD) for c in p)
            if k not in key:
                key[k] = len(P)
                P.append(p)
            ids.append(key[k])
        if len(set(ids)) == 3:
            triangles.append(tuple(ids))
    tolerance = [pixels * view_pixel * max(_box_distance(p, box), MIN_DISTANCE) for p in P]
    mesh = Mesh(P, triangles, tolerance, Surface([o.points for o in version.originals]),
                lambda q: pixels * view_pixel * max(_box_distance(q, box), MIN_DISTANCE))
    mesh.simplify()
    version.mesh = mesh
    distance_px, poke_px, _ = check(mesh, box, view_pixel)
    if spec.get("drop_back"):
        version.report.update(back_dropped=_drop_back(mesh, box, log))
    version.report.update(cover_worst_distance_px=round(distance_px, 3), cover_worst_poke_px=round(poke_px, 4))
    version.report.update(eye_box=[list(map(lambda v: round(v, 3), c)) for c in box],
                          originals=len(version.originals), positions=len(P), triangles=[len(triangles), len(mesh.tris)],
                          locked=len(mesh.locked))
    _charted(version, spec, mesh, P, box, view_pixel, log)


def _charted(version, spec, mesh, P, box, view_pixel, log):
    # (each kept point's nearest distance to the box: a chart's density)
    distance_of = getattr(version, "distance_of", None)
    distance = {v: distance_of(v) if distance_of else max(_box_distance(P[v], box), MIN_DISTANCE) for v in mesh.vt}
    ratio = math.log(spec.get("band_ratio", 1.5))
    band = {i: int(math.floor(math.log(min(distance[v] for v in t)) / ratio)) for i, t in mesh.tris.items()}
    charts, chart_of = _charts(mesh, spec.get("chart_degrees", 45.0), band)
    texel_pixels = spec["bake_pixels"]
    for chart in charts:
        chart.distance = min(distance[v] for i in chart.triangles for v in mesh.tris[i])
        chart.texel = texel_pixels * view_pixel * chart.distance
    version.report["charts_before_joins"] = len(charts)
    charts = _join_small(mesh, charts, chart_of)
    for chart in charts:
        chart.distance = min(distance[v] for i in chart.triangles for v in mesh.tris[i])
        chart.texel = texel_pixels * view_pixel * chart.distance
        _orient(chart, [P[v] for i in chart.triangles for v in mesh.tris[i]])
        st = [chart.project(P[v]) for i in chart.triangles for v in mesh.tris[i]]
        chart.low = (min(s for s, _ in st), min(t for _, t in st))
        chart.high = (max(s for s, _ in st), max(t for _, t in st))
        w = math.ceil((chart.high[0] - chart.low[0]) / chart.texel) + 1 + 2 * GUTTER
        h = math.ceil((chart.high[1] - chart.low[1]) / chart.texel) + 1 + 2 * GUTTER
        chart.size = (w + (w & 1), h + (h & 1))
    version.charts, version.chart_of = charts, chart_of
    # (each original to the chart of its nearest far triangle that faces its way)
    grid = defaultdict(list)
    cell = 2.0
    for i, t in mesh.tris.items():
        lo = [min(P[v][k] for v in t) for k in range(3)]
        hi = [max(P[v][k] for v in t) for k in range(3)]
        for x in range(int(math.floor(lo[0] / cell)), int(math.floor(hi[0] / cell)) + 1):
            for y in range(int(math.floor(lo[1] / cell)), int(math.floor(hi[1] / cell)) + 1):
                for z in range(int(math.floor(lo[2] / cell)), int(math.floor(hi[2] / cell)) + 1):
                    grid[(x, y, z)].append(i)
    normals = {i: _unit(mesh.tn(t)) for i, t in mesh.tris.items()}
    lost = 0
    for o in version.originals:
        c = tuple(sum(q[k] for q in o.points) / 3 for k in range(3))
        g = tuple(int(math.floor(c[k] / cell)) for k in range(3))
        best = None
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                for dz in (-1, 0, 1):
                    for i in grid.get((g[0] + dx, g[1] + dy, g[2] + dz), ()):
                        if _dot(normals[i], o.normal) < 0.3:
                            continue
                        t = mesh.tris[i]
                        d = _norm(_sub(_closest(c, P[t[0]], P[t[1]], P[t[2]]), c))
                        if best is None or d < best[0]:
                            best = (d, i)
        if best is None:
            lost += 1
            continue
        chart_of[best[1]].originals.append(o)
    version.report["originals_unplaced"] = lost
    # (the pattern's coordinates: a chart's own fit to the pattern shader's coordinates where they fit)
    pattern_scale = _pattern_scale(version.originals)
    fitted = fitted_area = total_area = 0.0
    for chart in charts:
        area = sum(o.area for o in chart.originals)
        total_area += area
        chart.pattern = _fit_pattern(chart, pattern_scale)
        chart.divisor = version.pattern_multiplier
        if chart.pattern[6]:
            fitted += 1
            fitted_area += area
        elif getattr(version, "pin", None):
            # (the group's pattern is no tiling one: its coordinates pinned to one even spot, the bake over its colour)
            u, v, divisor = version.pin
            chart.pattern = (0.0, 0.0, u, 0.0, 0.0, v, False)
            chart.divisor = divisor
        chart.pattern = chart.pattern[:6]
    version.report.update(charts=len(charts), charts_fitted=int(fitted),
                          area_fitted=round(fitted_area / total_area, 3) if total_area else 0,
                          pattern_world_per_uv=round(pattern_scale, 4))
    log(f"far versions: {version.name}: {len(version.originals)} triangles -> {len(mesh.tris)}, {len(charts)} charts "
        f"({int(fitted)} with the pattern's own coordinates, {100 * version.report['area_fitted']:.0f}% of the area), "
        f"eye box {version.report['eye_box']}")


def _pattern_scale(originals):
    """the pattern shader's world units a base coordinate unit (median over its triangles' edges)"""
    rs = []
    for o in originals:
        if not o.pattern:
            continue
        for a, b in ((0, 1), (1, 2), (2, 0)):
            w = _norm(_sub(o.points[a], o.points[b]))
            u = math.hypot(o.uvs[a][0] - o.uvs[b][0], o.uvs[a][1] - o.uvs[b][1])
            if u > 1e-9 and w > 1e-6:
                rs.append(w / u)
    rs.sort()
    return rs[len(rs) // 2] if rs else 1.0


def _fit_pattern(chart, scale):
    """(a, b, c, d, e, f, fitted): the chart's (s, t) to the pattern's (u, v). Fitted when every pattern triangle of
    the chart (most of its area) is one affine map within a twentieth of a repeat; else the plane at the mean scale"""
    rows = []
    area = sum(o.area for o in chart.originals) or 1.0
    pattern_area = sum(o.area for o in chart.originals if o.pattern)
    if pattern_area >= 0.5 * area:
        for o in chart.originals:
            if o.pattern:
                for p, uv in zip(o.points, o.uvs):
                    s, t = chart.project(p)
                    rows.append((s, t, uv[0], uv[1], o.area))
    if len(rows) >= 3:
        fit = _affine(rows)
        if fit:
            worst = max(math.hypot(fit[0] * s + fit[1] * t + fit[2] - u, fit[3] * s + fit[4] * t + fit[5] - v)
                        for s, t, u, v, _ in rows)
            if worst <= 0.05:
                return fit + (True,)
    return (1.0 / scale, 0.0, 0.0, 0.0, 1.0 / scale, 0.0, False)


def _affine(rows):
    """weighted least squares of u and v on (s, t, 1)"""
    # (centred for conditioning)
    w = sum(r[4] for r in rows)
    ms = sum(r[0] * r[4] for r in rows) / w
    mt = sum(r[1] * r[4] for r in rows) / w
    a = [[0.0] * 3 for _ in range(3)]
    bu, bv = [0.0] * 3, [0.0] * 3
    for s, t, u, v, k in rows:
        x = (s - ms, t - mt, 1.0)
        for i in range(3):
            bu[i] += k * x[i] * u
            bv[i] += k * x[i] * v
            for j in range(3):
                a[i][j] += k * x[i] * x[j]
    su, sv = _solve3(a, bu), _solve3(a, bv)
    if su is None or sv is None:
        return None
    return (su[0], su[1], su[2] - su[0] * ms - su[1] * mt, sv[0], sv[1], sv[2] - sv[0] * ms - sv[1] * mt)


def _solve3(a, b):
    m = [row[:] + [b[i]] for i, row in enumerate(a)]
    for c in range(3):
        p = max(range(c, 3), key=lambda r: abs(m[r][c]))
        if abs(m[p][c]) < 1e-12:
            return None
        m[c], m[p] = m[p], m[c]
        for r in range(3):
            if r != c:
                f = m[r][c] / m[c][c]
                for k in range(c, 4):
                    m[r][k] -= f * m[c][k]
    return [m[i][3] / m[i][i] for i in range(3)]


# ---------- the bake

class Lightmaps:
    """the BSP's lightmap pages' level 0, decoded once"""

    def __init__(self, xmap):
        self.xmap = xmap
        self.found = {(b.tag_index, b.bitmap_index): b for b in bitmaps_of(xmap)}
        self.decoded = {}

    def get(self, page):
        if page not in self.decoded:
            bitmap = self.found.get(page)
            w, h, texels = decode_level(self.xmap.data, bitmap, 0)
            self.decoded[page] = (w, h, [((t >> 16 & 255) / 255.0, (t >> 8 & 255) / 255.0, (t & 255) / 255.0)
                                         for t in texels])
        return self.decoded[page]

    def sample(self, page, u, v):
        w, h, texels = self.get(page)
        x, y = u * w - 0.5, v * h - 0.5
        x0, y0 = math.floor(x), math.floor(y)
        fx, fy = x - x0, y - y0

        def at(px, py):
            return texels[min(max(py, 0), h - 1) * w + min(max(px, 0), w - 1)]

        a, b, c, d = at(x0, y0), at(x0 + 1, y0), at(x0, y0 + 1), at(x0 + 1, y0 + 1)
        return tuple((a[k] * (1 - fx) + b[k] * fx) * (1 - fy) + (c[k] * (1 - fx) + d[k] * fx) * fy for k in range(3))


def _bake(version, width, height, lightmaps, facts, pattern_multiplier):
    """the version's texels (r, g, b in 0..1, None where no chart lies), and its share clamped. Each texel inside a far
    triangle, BAKE_SUPER x BAKE_SUPER samples: each sample's point on the far surface takes the light of the original
    surface nearest it that faces its way (its lightmap there, times its shader's multiplier, over the chart's
    divisor). By texel, not by original: an original that lies under two far triangles (two charts, or two groups)
    lights both, and a texel at a chart's edge takes only what lies under it"""
    texels = [None] * (width * height)
    sums = {}
    version.far_zones = defaultdict(set)    # (a far triangle -> the zones of the originals its samples took)
    clamped = total = 0.0
    cell = Surface.CELL
    grid = defaultdict(list)
    for o in version.all_originals:
        lo = [min(p[k] for p in o.points) - Surface.REACH for k in range(3)]
        hi = [max(p[k] for p in o.points) + Surface.REACH for k in range(3)]
        for gx in range(int(math.floor(lo[0] / cell)), int(math.floor(hi[0] / cell)) + 1):
            for gy in range(int(math.floor(lo[1] / cell)), int(math.floor(hi[1] / cell)) + 1):
                for gz in range(int(math.floor(lo[2] / cell)), int(math.floor(hi[2] / cell)) + 1):
                    grid[(gx, gy, gz)].append(o)
    mesh = version.mesh
    missed = 0
    for chart in version.charts:
        for i in chart.triangles:
            t = mesh.tris[i]
            n = _unit(mesh.tn(t))
            pts = [mesh.p[v] for v in t]
            q = [chart.texel_of(p) for p in pts]
            for y in range(max(int(math.floor(min(a[1] for a in q))), 0), min(int(math.ceil(max(a[1] for a in q))), height - 1) + 1):
                for x in range(max(int(math.floor(min(a[0] for a in q))), 0), min(int(math.ceil(max(a[0] for a in q))), width - 1) + 1):
                    for sy in range(BAKE_SUPER):
                        for sx in range(BAKE_SUPER):
                            l = GB._barycentric_2d((x + (sx + 0.5) / BAKE_SUPER, y + (sy + 0.5) / BAKE_SUPER), *q)
                            if l is None or min(l) < -1e-6:
                                continue
                            point = tuple(sum(l[j] * pts[j][c] for j in range(3)) for c in range(3))
                            best = None
                            for o in grid.get(tuple(int(math.floor(point[c] / cell)) for c in range(3)), ()):
                                if _dot(o.normal, n) < 0.3:
                                    continue
                                w = FF._closest_on_triangle(point, *o.points)
                                at = tuple(sum(w[j] * o.points[j][c] for j in range(3)) for c in range(3))
                                d = _norm(_sub(at, point))
                                if best is None or d < best[0]:
                                    best = (d, o, w)
                            if best is None:
                                missed += 1
                                continue
                            _, o, w = best
                            version.far_zones[i] |= o.zones
                            luv = [((lq[0] * 2 + 1) / 65535.0, (lq[1] * 2 + 1) / 65535.0) for lq in o.luvs]
                            c = lightmaps.sample(o.material.page, sum(w[j] * luv[j][0] for j in range(3)),
                                                 sum(w[j] * luv[j][1] for j in range(3)))
                            own = facts[o.material.shader.index][1]
                            k = y * width + x
                            acc = sums.setdefault(k, [0.0, 0.0, 0.0, 0])
                            for j in range(3):
                                acc[j] += c[j] * own[j] / chart.divisor[j]
                            acc[3] += 1
    # (a sliver no texel centre lies in: its centre and corners sampled into the texels they fall in, where none was)
    for chart in version.charts:
        for i in chart.triangles:
            t = mesh.tris[i]
            n = _unit(mesh.tn(t))
            pts = [mesh.p[v] for v in t]
            for point in [tuple(sum(p[c] for p in pts) / 3 for c in range(3))] + pts:
                tx, ty = chart.texel_of(point)
                x, y = min(max(int(tx), 0), width - 1), min(max(int(ty), 0), height - 1)
                k = y * width + x
                best = None
                for o in grid.get(tuple(int(math.floor(point[c] / cell)) for c in range(3)), ()):
                    if _dot(o.normal, n) < 0.3:
                        continue
                    w = FF._closest_on_triangle(point, *o.points)
                    at = tuple(sum(w[j] * o.points[j][c] for j in range(3)) for c in range(3))
                    d = _norm(_sub(at, point))
                    if best is None or d < best[0]:
                        best = (d, o, w)
                if best is None:
                    continue
                _, o, w = best
                version.far_zones[i] |= o.zones
                if k in sums:
                    continue
                luv = [((lq[0] * 2 + 1) / 65535.0, (lq[1] * 2 + 1) / 65535.0) for lq in o.luvs]
                c = lightmaps.sample(o.material.page, sum(w[j] * luv[j][0] for j in range(3)),
                                     sum(w[j] * luv[j][1] for j in range(3)))
                own = facts[o.material.shader.index][1]
                sums[k] = [c[j] * own[j] / chart.divisor[j] for j in range(3)] + [1]
    for k, acc in sums.items():
        value = [acc[j] / acc[3] for j in range(3)]
        for j in range(3):
            total += value[j]
            clamped += max(value[j] - 1.0, 0.0)
        texels[k] = tuple(min(v, 1.0) for v in value)
    version.report["bake_samples_missed"] = missed
    # (each chart's uncovered texels, its gutter too, from its nearest covered one: rings outward)
    for chart in version.charts:
        x0, y0 = chart.at
        w, h = chart.size
        for _ in range(max(w, h)):
            fill = []
            for y in range(y0, y0 + h):
                for x in range(x0, x0 + w):
                    if texels[y * width + x] is not None:
                        continue
                    near = [texels[yy * width + xx] for xx, yy in ((x - 1, y), (x + 1, y), (x, y - 1), (x, y + 1))
                            if x0 <= xx < x0 + w and y0 <= yy < y0 + h and texels[yy * width + xx] is not None]
                    if near:
                        fill.append((y * width + x, tuple(sum(n[j] for n in near) / len(near) for j in range(3))))
            if not fill:
                break
            for k, value in fill:
                texels[k] = value
    return texels, (clamped / total if total else 0.0), len(sums)


# ---------- the stage

def _environment_vertex(p, n, uv):
    t = _plane_axes(n)
    return G.ENVIRONMENT_VERTEX.pack(p[0], p[1], p[2], FF._pack_normal(n), FF._pack_normal(t[1]),
                                     FF._pack_normal(t[0]), uv[0], uv[1])


def _uv16(value):
    return max(-32768, min(32767, round((value * 65535.0 - 1) / 2)))


def _swizzled(width, height, texels):
    packed = []
    for t in texels:
        r, g, b = (min(255, max(0, round(255 * v))) for v in (t or (0.0, 0.0, 0.0)))
        packed.append(r << 16 | g << 8 | b)
    return LA._swizzled_565(width, height, packed)


def apply(xmap, spec, capacity: dict, log=print):
    """(the map with each version in its structure, a report). capacity: {lightmap tag index: its bitmaps block's
    elements in the map as the Xbox linked it (the slots the atlas left)}"""
    if spec.get("mode") == "zones":
        return apply_zones(xmap, spec, capacity, log)
    FAR_RECORDS.clear()
    FAR_SURFACES.clear()
    FAR_ORIGINALS.clear()
    reader = G.Reader(xmap)
    data = xmap.data
    report = {"versions": []}
    if len(reader.regions) != 2:
        report["why"] = "not one BSP"
        return xmap, report
    region = 1
    found = GB.materials_of(xmap)
    materials = _drawn_winding(found[0][2])
    textures = GB.Textures(xmap)
    # (each material's lightmap records' file offsets, for the radiosity word)
    for m in materials:
        m.lightmap_records = None
        try:
            if m.luvs:
                at = reader.buffer_data(region, m.at + G.MATERIAL_LIGHTMAP_VERTICES)
                m.lightmap_records = [at + i * 8 for i in range(len(m.positions))]
        except (ValueError, struct.error):
            pass
    facts = {}
    for m in materials:
        if m.group == "senv" and m.shader.index not in facts:
            facts[m.shader.index] = _shader_facts(xmap, m.shader, textures)
    groups = spec.get("groups") or [{"name": "", "pattern": spec["pattern"]}]
    spec["groups"] = groups
    lightmaps = Lightmaps(xmap)
    versions = []
    split = {}
    zones = surface_zones(xmap, region)
    for entry in spec["versions"]:
        for group in groups:
            pattern = [m for m in materials if m.group == "senv" and group["pattern"] in m.shader.name]
            if not pattern:
                report["why"] = f"no shader named {group['pattern']!r}"
                return xmap, report
            version = Version(spec, f"{entry['name']}{', ' + group['name'] if group['name'] else ''}",
                              tuple(entry["plane"]), group)
            version.template = pattern[0]
            version.pattern_multiplier = facts[pattern[0].shader.index][1]
            version.pin = None
            if spec.get("one_pass"):
                # (F: no pattern pass; the lightmap pass multiplies by the template's material colour, as G1F's)
                colour = struct.unpack_from("<3f", data, pattern[0].shader.offset + GB.SENV_MATERIAL_COLOR)
                version.pattern_multiplier = [max(colour[k], GB.MULTIPLIER_FLOOR) for k in range(3)]
            elif group.get("pin"):
                # (the spot's colour: the base map's mean over SPOT texels round it, as a share of the map's mean)
                u, v = group["pin"]
                base = facts[pattern[0].shader.index][2]
                w, h, tex = textures.get(base)
                cx, cy = int(u * w), int(v * h)
                box = [tex[(y % h) * w + (x % w)] for y in range(cy - SPOT, cy + SPOT) for x in range(cx - SPOT, cx + SPOT)]
                spot = [sum(t[k] for t in box) / len(box) for k in range(3)]
                mean = textures.mean(base)
                version.pin = (u, v, [version.pattern_multiplier[k] * spot[k] / max(mean[k], 0.05) for k in range(3)])
            _build(version, materials, facts, pattern[0].shader.index, log,
                   split if spec.get("split") == "after" else None)
            if not hasattr(version, "all_originals"):
                version.all_originals = version.originals
            for o in version.all_originals:
                o.zones = zones.get(o.surface, set())
            if version.originals and version.mesh.tris:
                versions.append(version)

    # the bakes: each version's charts packed into the smallest power-of-two texture that holds them
    bake_bytes = []
    for version in versions:
        rects = [c.size for c in version.charts]
        chosen = None
        for width in (64, 128, 256, 512, 1024):
            at, height = _pack(rects, width)
            if at is None:
                continue
            side = 1 << max(3, (height - 1).bit_length())
            if side <= width and (chosen is None or width * side < chosen[0] * chosen[1]):
                chosen = (width, side, at)
        if chosen is None:
            raise ValueError(f"far versions: {version.name}: its charts fit no texture to 1024")
        width, height, at = chosen
        for chart, corner in zip(version.charts, at):
            chart.at = corner
        texels, clamped, covered = _bake(version, width, height, lightmaps, facts, version.pattern_multiplier)
        version.bake = (width, height, texels)
        # (VQ: a byte a 2x2 and the codebook's 2 KB)
        version.report.update(bake=[width, height], bake_vq_bytes=width * height // 4 + 2048,
                              bake_texels_used=sum(c.size[0] * c.size[1] for c in version.charts),
                              bake_covered=covered, bake_clamped=round(clamped, 4))
        log(f"far versions: {version.name}: bake {width}x{height} (VQ {(width * height // 4 + 2048) // 1024} KB), "
            f"{len(version.charts)} charts, {100 * clamped:.1f}% of the light clamped")

    # each version's vertices: one a (position, chart)
    for version in versions:
        mesh, P = version.mesh, version.mesh.p
        width, height, _ = version.bake
        wedge, vertices, lightmap, triangles, wedge_normal = {}, [], [], [], defaultdict(lambda: [0.0, 0.0, 0.0])
        for i, t in mesh.tris.items():
            n = mesh.tn(t)
            for v in t:
                acc = wedge_normal[(v, version.chart_of[i].number)]
                for k in range(3):
                    acc[k] += n[k]
        nearest = {}
        for o in version.originals:
            for p, record in zip(o.points, o.lightmap_records):
                nearest.setdefault(tuple(round(c / WELD) for c in p), record)
        version.tri_order = []
        # (the far triangles by their first zone: a zone's far surfaces a short run, and its meshlets near together)
        for i, t in sorted(mesh.tris.items(), key=lambda e: (min(version.far_zones.get(e[0]) or {1 << 30}), e[0])):
            version.tri_order.append(i)
            chart = version.chart_of[i]
            ids = []
            for v in t:
                k = (v, chart.number)
                if k not in wedge:
                    wedge[k] = len(vertices)
                    p = P[v]
                    s, tt = chart.project(p)
                    a, b, c, d, e, f = chart.pattern
                    uv = (a * s + b * tt + c, d * s + e * tt + f)
                    x, y = chart.texel_of(p)
                    vertices.append(_environment_vertex(p, _unit(tuple(wedge_normal[k])), uv))
                    record = nearest.get(tuple(round(c / WELD) for c in p), 0)
                    radiosity = struct.unpack_from("<I", data, record)[0] if record else 0
                    lightmap.append(struct.pack("<I2h", radiosity, _uv16(x / width), _uv16(y / height)))
                ids.append(wedge[k])
            triangles.append(tuple(ids))
        if len(vertices) > 0xFFFF:
            raise ValueError(f"far versions: {version.name}: {len(vertices)} vertices, past a surface's u16")
        version.vertices, version.lightmap, version.triangles = vertices, lightmap, triangles
        version.report.update(vertices=len(vertices))

    out_map, rewrite_report = _rewrite(xmap, reader, region, versions, capacity, log)
    report["versions"] = [v.report for v in versions]
    report.update(rewrite_report)
    return out_map, report

# ---------- G1F: a far level for every map's structure, a zone a subcluster (an internal note)

# (trim's --trim-far-structure: every map, no file; spec keys as above, and "distance": the 2-view distance (wu) from
# its subcluster's box past which a zone's far version is within "pixels" of the original, "min_triangles": a zone of
# fewer exclusive triangles keeps no far version)
ZONES_SPEC = {"mode": "zones", "view_pixel": 0.002188, "pixels": 1.0, "distance": 50.0, "bake_pixels": 8,
              "chart_degrees": 60, "keep": [], "min_triangles": 4}
FARZ_MAGIC = b"FARZ"


def subcluster_bounds(xmap, region):
    """{subcluster number: ((x0, y0, z0), (x1, y1, z1))}: each subcluster's world bounds, as the walk tests them"""
    reader, data = G.Reader(xmap), xmap.data
    file_offset, base, _ = reader.regions[region]
    root = file_offset + G.u32(data, file_offset) - base
    out, number = {}, 0
    for cluster in reader.block(region, root + GB.SBSP_CLUSTERS, GB.CLUSTER_SIZE):
        for sub in reader.block(region, cluster + GB.CLUSTER_SUBCLUSTERS, GB.SUBCLUSTER_SIZE):
            x0, x1, y0, y1, z0, z1 = struct.unpack_from("<6f", data, sub)
            out[number] = ((x0, y0, z0), (x1, y1, z1))
            number += 1
    return out


def apply_zones(xmap, spec, capacity, log=print):
    """G1F: every subcluster's own opaque structure (each triangle no other subcluster names) welded across its
    materials into one mesh, collapsed outward within spec["pixels"] 2-view pixels at spec["distance"] from the
    subcluster's box (its open edges, the zone's boundary, locked: the zones meet as today), all the zones' meshes
    re-baked into one texture (the light, each shader's colour and base map's mean) and drawn as one material in one
    pass (the lightmap pass alone: the base map's pattern goes). The game draws a zone's far version in place of its
    originals in a view whose eye lies past the zone's distance from the subcluster's box, chosen in the walk a
    subcluster at a time (structure_visibility.c, HALO_DC_FAR_STRUCTURE): the walk's culling holds. The record (FARZ)
    names each zone's subcluster, its distance, its far surfaces and its originals as masks of the surface flags"""
    FAR_RECORDS.clear()
    FAR_SURFACES.clear()
    FAR_ORIGINALS.clear()
    reader = G.Reader(xmap)
    data = xmap.data
    report = {"versions": []}
    if len(reader.regions) != 2:
        report["why"] = "not one BSP"
        return xmap, report
    region = 1
    materials = _drawn_winding(GB.materials_of(xmap)[0][2])
    textures = GB.Textures(xmap)
    for m in materials:
        m.lightmap_records = None
        try:
            if m.luvs:
                at = reader.buffer_data(region, m.at + G.MATERIAL_LIGHTMAP_VERTICES)
                m.lightmap_records = [at + i * 8 for i in range(len(m.positions))]
        except (ValueError, struct.error):
            pass
    facts = {}
    for m in materials:
        if m.group == "senv" and m.shader.index not in facts:
            facts[m.shader.index] = _shader_facts(xmap, m.shader, textures)
    zones = surface_zones(xmap, region)
    bounds = subcluster_bounds(xmap, region)
    keep = spec.get("keep", ())
    view_pixel, pixels, distance = spec["view_pixel"], spec.get("pixels", 1.0), spec["distance"]
    by_zone, area_by_shader = defaultdict(list), defaultdict(float)
    for m in materials:
        if m.group != "senv" or facts[m.shader.index][0] or not m.luvs or any(k in m.shader.name for k in keep):
            continue
        for t, surface in zip(m.triangles, m.surfaces):
            zs = zones.get(surface, set())
            if len(zs) != 1:
                continue
            o = Original(m, surface, tuple(m.positions[i] for i in t), tuple(m.uvs[i] for i in t),
                         tuple(m.luvs[i] for i in t),
                         tuple(m.lightmap_records[i] for i in t) if m.lightmap_records else (0, 0, 0), False)
            o.zones = zs
            o.group = 0
            if o.area > 1e-9:
                by_zone[next(iter(zs))].append(o)
                area_by_shader[m.shader.index] += o.area
    if not by_zone:
        report["why"] = "no zone"
        return xmap, report
    # (the template: the material of the shader of the largest area; the lightmap pass multiplies by its colour)
    template_shader = max(area_by_shader, key=area_by_shader.get)
    template = next(m for m in materials if m.group == "senv" and m.shader.index == template_shader)
    colour = struct.unpack_from("<3f", data, template.shader.offset + GB.SENV_MATERIAL_COLOR)
    version = Version(spec, "far structure", None, None)
    version.template = template
    version.pattern_multiplier = [max(colour[k], GB.MULTIPLIER_FLOOR) for k in range(3)]
    version.pin = None
    version.report["eye_box"] = f"zones past {distance} wu (2 views)"
    front = Front(_front_points(materials, (0.0, 0.0, 0.0, 1.0)))
    P, tris, zone_of, reach, originals = [], {}, {}, {}, []
    locked, homes = set(), defaultdict(list)
    kept = before = 0
    for z in sorted(by_zone):
        zone = by_zone[z]
        if len(zone) < spec.get("min_triangles", 4):
            continue
        key, Pz, triangles = {}, [], []
        for o in zone:
            ids = []
            for p in o.points:
                k = tuple(round(c / WELD) for c in p)
                if k not in key:
                    key[k] = len(Pz)
                    Pz.append(p)
                ids.append(key[k])
            if len(set(ids)) == 3:
                triangles.append(tuple(ids))
        # (a point outside the subcluster's box is nearer an eye past the distance than the box is: its share less)
        outside = max(_box_distance(p, bounds[z]) for p in Pz)
        reach[z] = distance + outside
        tol = pixels * view_pixel * distance
        mesh = Mesh(Pz, triangles, [tol] * len(Pz), Surface([o.points for o in zone]), lambda q, tol=tol: tol, front)
        mesh.simplify()
        before += len(triangles)
        kept += len(mesh.tris)
        base = len(P)
        P.extend(Pz)
        for i, t in mesh.tris.items():
            n = len(tris)
            tris[n] = tuple(base + v for v in t)
            zone_of[n] = z
            homes[n] = [base + q for q in mesh.points[i]]
        locked.update(base + v for v in mesh.locked)
        originals.extend(zone)
    combined = Mesh.__new__(Mesh)
    combined.p, combined.tris, combined.locked, combined.points = P, tris, locked, homes
    combined.tolerance = None
    combined.vt = defaultdict(set)
    for i, t in tris.items():
        for v in t:
            combined.vt[v].add(i)
    version.mesh, version.originals, version.all_originals = combined, originals, originals
    version.zone_of, version.reach = zone_of, reach
    version.distance_of = lambda v: distance
    version.report.update(zones=len(reach), originals=len(originals), triangles=[before, kept], positions=len(P))
    log(f"far structure: {len(reach)} zones, {before} triangles -> {kept} ({len(originals)} originals)")
    _charted(version, spec, combined, P, None, view_pixel, log)
    lightmaps = Lightmaps(xmap)
    rects = [c.size for c in version.charts]
    chosen = None
    for width in (64, 128, 256, 512, 1024):
        at, height = _pack(rects, width)
        if at is None:
            continue
        side = 1 << max(3, (height - 1).bit_length())
        if side <= width and (chosen is None or width * side < chosen[0] * chosen[1]):
            chosen = (width, side, at)
    if chosen is None:
        raise ValueError("far structure: its charts fit no texture to 1024")
    width, height, at = chosen
    for chart, corner in zip(version.charts, at):
        chart.at = corner
    texels, clamped, covered = _bake(version, width, height, lightmaps, facts, version.pattern_multiplier)
    version.bake = (width, height, texels)
    version.report.update(bake=[width, height], bake_vq_bytes=width * height // 4 + 2048,
                          bake_texels_used=sum(c.size[0] * c.size[1] for c in version.charts),
                          bake_clamped=round(clamped, 4))
    log(f"far structure: bake {width}x{height} (VQ {(width * height // 4 + 2048) // 1024} KB), {len(version.charts)} "
        f"charts, {100 * clamped:.1f}% of the light clamped")
    # (each far vertex one a (position, chart); the triangles by zone, then chart: a zone's far surfaces one run)
    wedge, vertices, lightmap, triangles, wedge_normal = {}, [], [], [], defaultdict(lambda: [0.0, 0.0, 0.0])
    for i, t in tris.items():
        n = combined.tn(t)
        for v in t:
            acc = wedge_normal[(v, version.chart_of[i].number)]
            for k in range(3):
                acc[k] += n[k]
    nearest = {}
    for o in originals:
        for p, record in zip(o.points, o.lightmap_records):
            nearest.setdefault(tuple(round(c / WELD) for c in p), record)
    version.tri_order = []
    for i in sorted(tris, key=lambda i: (zone_of[i], version.chart_of[i].number, i)):
        version.tri_order.append(i)
        chart = version.chart_of[i]
        ids = []
        for v in tris[i]:
            k = (v, chart.number)
            if k not in wedge:
                wedge[k] = len(vertices)
                p = P[v]
                s, tt = chart.project(p)
                a, b, c, d, e, f = chart.pattern
                x, y = chart.texel_of(p)
                vertices.append(_environment_vertex(p, _unit(tuple(wedge_normal[k])), (a * s + b * tt + c,
                                                                                        d * s + e * tt + f)))
                record = nearest.get(tuple(round(c / WELD) for c in p), 0)
                radiosity = struct.unpack_from("<I", data, record)[0] if record else 0
                lightmap.append(struct.pack("<I2h", radiosity, _uv16(x / width), _uv16(y / height)))
            ids.append(wedge[k])
        triangles.append(tuple(ids))
    if len(vertices) > 0xFFFF:
        raise ValueError(f"far structure: {len(vertices)} vertices, past a surface's u16")
    version.vertices, version.lightmap, version.triangles = vertices, lightmap, triangles
    version.report.update(vertices=len(vertices))
    out_map, rewrite_report = _rewrite(xmap, reader, region, [version], capacity, log)
    report["versions"] = [version.report]
    report.update(rewrite_report)
    return out_map, report


def _zones_record(version, first):
    """G1F's record: FARZ, the zone count and a pad word; a row a zone (its subcluster, its distance from the box in
    2-view wu as a float, its far surfaces' first mask and count, its originals' first mask and count in the pool);
    then the pool (a mask: a 32-bit word of the surface flags and its bits)"""
    zone_far, zone_originals = defaultdict(list), defaultdict(set)
    for index, i in enumerate(version.tri_order):
        zone_far[version.zone_of[i]].append(first + index)
    for o in version.originals:
        zone_originals[next(iter(o.zones))].add(o.surface)
    pool, rows = [], []
    for z in sorted(zone_far):
        far, mine = _masks(zone_far[z]), _masks(zone_originals[z])
        rows.append(struct.pack("<IfIIII", z, version.reach[z], len(pool), len(far), len(pool) + len(far), len(mine)))
        pool += far + mine
    record = struct.pack("<4sII", FARZ_MAGIC, len(rows), 0) + b"".join(rows)
    record += b"".join(struct.pack("<II", w, b) for w, b in pool)
    version.report.update(zone_rows=len(rows), zone_masks=len(pool), record_bytes=len(record))
    return record


def _rewrite(xmap, reader, region, versions, capacity, log):
    data = xmap.data
    bsp = LA.Bsp(xmap, reader, region)
    fo = bsp.file_offset
    walk = tag_walk.walk(xmap)
    rebuild = Rebuild(xmap, walk)
    tags = walk.regions[0]
    bsp_region = walk.regions[region]
    end = bsp_region.size
    first_surface = len(bsp.surfaces_at)
    report = {"bytes": 0}

    # the bakes: bitmaps of the lightmap tag in the slots the atlas left, their pixels at the file's end
    tag = xmap.tags[bsp.lightmap_tag & 0xFFFF]
    count, _ = struct.unpack_from("<iI", data, tag.offset + BITMAP_GROUP_BITMAPS_OFFSET)
    elements = xmap.block(tag.offset + BITMAP_GROUP_BITMAPS_OFFSET, BITMAP_DATA_SIZE)
    room = capacity.get(bsp.lightmap_tag & 0xFFFF, count)
    if count + len(versions) > room:
        raise ValueError(f"far versions: the lightmap tag has {room - count} free bitmap slots, not {len(versions)}")
    address = struct.unpack_from("<I", data, tag.offset + BITMAP_GROUP_BITMAPS_OFFSET + 4)[0]
    first_element = elements[0]
    pixels = bytearray()
    file_end = len(data) + (-len(data) % LA.PIXEL_ALIGNMENT)
    for number, version in enumerate(versions):
        width, height, texels = version.bake
        at = file_end + len(pixels)
        pixels += _swizzled(width, height, texels)
        pixels += bytes(-len(pixels) % LA.PIXEL_ALIGNMENT)
        element = bytearray(data[first_element:first_element + BITMAP_DATA_SIZE])
        struct.pack_into("<hhh", element, LA.BITMAP_WIDTH, width, height, 1)
        flags = struct.unpack_from("<H", element, LA.BITMAP_FLAGS)[0]
        struct.pack_into("<hH", element, LA.BITMAP_FORMAT, LA.FORMAT_R5G6B5, flags | FLAG_POWER_OF_TWO | FLAG_SWIZZLED)
        struct.pack_into("<hh", element, LA.BITMAP_REGISTRATION, LA.MARKER, LA.MARKER_VQ)
        struct.pack_into("<h", element, LA.BITMAP_MIPMAPS, 0)
        struct.pack_into("<ii", element, LA.BITMAP_PIXELS, at, width * height * 2)
        slot = first_element + (count + number) * BITMAP_DATA_SIZE
        rebuild.patch(0, slot - tags.file_offset, bytes(element))
        version.bitmap = count + number
    rebuild.patch(0, tag.offset + BITMAP_GROUP_BITMAPS_OFFSET - tags.file_offset,
                  struct.pack("<i", count + len(versions)))
    del address

    # the materials (fixtures_fold's), one a version, each in a lightmap of its own
    header = fo
    vertex_count = FF._i32(data, header + FF.BSP_HEADER_VERTEX_COUNT)
    light_count = FF._i32(data, header + FF.BSP_HEADER_LIGHT_COUNT)
    vertex_table = FF._u32(data, header + FF.BSP_HEADER_VERTEX_TABLE) - bsp.base
    light_table = FF._u32(data, header + FF.BSP_HEADER_LIGHT_TABLE) - bsp.base
    template_object = bytes(data[fo + vertex_table:fo + vertex_table + FF.BUFFER_OBJECT_SIZE])
    new_surfaces = bytearray()
    vertex_objects, light_objects, vertex_object_pointers = bytearray(), [], []
    entries = []
    for version in versions:
        template = next(m for l in bsp.lightmaps for m in l.materials if m.at == version.template.at)
        version.template_lightmap = next(l for l in bsp.lightmaps for m in l.materials if m.at == version.template.at)
        element, pointers = LA._copy_element(rebuild, walk, region, template.at - fo, LA.MATERIAL_SIZE, data,
                                              template.at)
        first = first_surface + len(new_surfaces) // 6
        for a, b, c in version.triangles:
            new_surfaces += struct.pack("<3H", a, c, b)     # (phase BAE2: back to the map's winding)
        n = len(version.vertices)
        points = [struct.unpack_from("<3f", v, 0) for v in version.vertices]
        centroid = tuple(sum(p[k] for p in points) / n for k in range(3))
        struct.pack_into("<hHii", element, LA.MATERIAL_PERMUTATION, 0, 0, first, len(version.triangles))
        struct.pack_into("<3f", element, FF.MATERIAL_CENTROID, *centroid)
        struct.pack_into("<h", element, LA.MATERIAL_BREAKABLE, -1)
        vertices = b"".join(version.vertices)
        lightmap = b"".join(version.lightmap)
        blob = vertices + lightmap
        blob += bytes(-len(blob) % 4)
        inserted = rebuild.insert(region, end, blob, alignment=16, why="far versions: vertices")
        report["bytes"] += len(blob)
        struct.pack_into("<hhi", element, G.MATERIAL_VERTICES, G.VERTEX_TYPE_ENVIRONMENT, 0, n)
        struct.pack_into("<hhi", element, G.MATERIAL_LIGHTMAP_VERTICES, G.VERTEX_TYPE_LIGHTMAP, 0, n)
        struct.pack_into("<I", element, G.MATERIAL_LIGHTMAP_VERTICES + LA.BUFFER_OFFSET,
                         FF._u32(element, G.MATERIAL_VERTICES + LA.BUFFER_OFFSET) + n * 32)
        struct.pack_into("<i", element, LA.MATERIAL_UNCOMPRESSED_DATA, 0)
        struct.pack_into("<iI", element, G.MATERIAL_COMPRESSED_DATA, len(vertices) + len(lightmap), 0)
        pointers = [p for p in pointers if p[0] not in (LA.MATERIAL_UNCOMPRESSED_DATA + LA.DATA_ADDRESS,)]
        struct.pack_into("<I", element, LA.MATERIAL_UNCOMPRESSED_DATA + LA.DATA_ADDRESS, 0)
        LA._set_pointer(pointers, G.MATERIAL_COMPRESSED_DATA + LA.DATA_ADDRESS, (inserted, 0))
        k = len(vertex_objects) // FF.BUFFER_OBJECT_SIZE
        vertex_objects.extend(template_object)
        vertex_object_pointers.append([k * FF.BUFFER_OBJECT_SIZE + 4, (inserted, 0)])
        light_objects.append((inserted, n * 32))
        entries.append((version, element, pointers, k, first))

    vertex_insert = rebuild.insert(region, vertex_table + vertex_count * FF.BUFFER_OBJECT_SIZE, bytes(vertex_objects),
                                   vertex_object_pointers, alignment=4, why="far versions: vertex objects")
    light_bytes, light_pointers = bytearray(), []
    for k, (inserted, offset) in enumerate(light_objects):
        light_bytes += template_object
        light_pointers.append([k * FF.BUFFER_OBJECT_SIZE + 4, (inserted, offset)])
    light_insert = rebuild.insert(region, light_table + light_count * FF.BUFFER_OBJECT_SIZE, bytes(light_bytes),
                                  light_pointers, alignment=4, why="far versions: lightmap objects")
    added = len(light_objects)
    rebuild.patch(region, FF.BSP_HEADER_VERTEX_COUNT, struct.pack("<i", vertex_count + added))
    rebuild.patch(region, FF.BSP_HEADER_LIGHT_COUNT, struct.pack("<i", light_count + added))

    lightmaps_count, lightmaps_address = struct.unpack_from("<iI", data, bsp.root + LA.SBSP_LIGHTMAPS)
    lightmaps_end = lightmaps_address - bsp.base + lightmaps_count * LA.LIGHTMAP_SIZE
    blob, blob_pointers = bytearray(), []
    for version, element, pointers, k, first in entries:
        LA._set_pointer(pointers, G.MATERIAL_VERTICES + G.BUFFER_OBJECT, (vertex_insert, k * FF.BUFFER_OBJECT_SIZE))
        LA._set_pointer(pointers, G.MATERIAL_LIGHTMAP_VERTICES + G.BUFFER_OBJECT,
                        (light_insert, k * FF.BUFFER_OBJECT_SIZE))
        materials_insert = rebuild.insert(region, end, bytes(element), [(o, t) for o, t in pointers], alignment=4,
                                          why="far versions: material")
        lm, lm_pointers = LA._copy_element(rebuild, walk, region, version.template_lightmap.at - fo, LA.LIGHTMAP_SIZE,
                                           data, version.template_lightmap.at)
        struct.pack_into("<h", lm, 0, version.bitmap)
        struct.pack_into("<i", lm, LA.LIGHTMAP_MATERIALS, 1)
        LA._set_pointer(lm_pointers, LA.LIGHTMAP_MATERIALS + 4, (materials_insert, 0))
        at = len(blob)
        blob += lm
        blob_pointers += [(at + offset, target) for offset, target in lm_pointers]
        # (the record its GEOM block carries: the eye box and the runs of the originals' surfaces)
        surfaces = sorted({o.surface for o in version.originals})
        runs = []
        for s in surfaces:
            if runs and runs[-1][0] + runs[-1][1] == s:
                runs[-1][1] += 1
            else:
                runs.append([s, 1])
        if hasattr(version, "zone_of"):
            FAR_ORIGINALS[(region, first)] = surfaces
            FAR_RECORDS[(region, first)] = _zones_record(version, first)
            version.report.update(surfaces_first=first)
            continue
        lo, hi = version.box
        # (the zones: a far surface is drawn in a view whose walk saw a subcluster naming an original under it. The
        # record holds what the game ORs into and clears from its surface flags, made here and read in place from the
        # tag cache (nothing of the far versions on the heap): the version's originals' masks (cleared whole), then a
        # zone a row (its subcluster, its far surfaces' masks in the pool), then the pool)
        zone_far = defaultdict(set)
        for index, i in enumerate(version.tri_order):
            zs = version.far_zones.get(i)
            if not zs:
                # (no sample gave it a zone: the zones of the original nearest its centre)
                t = version.mesh.tris[i]
                c = tuple(sum(version.mesh.p[v][k] for v in t) / 3 for k in range(3))
                zs = min(version.originals, key=lambda o: _norm(_sub(c, tuple(sum(q[k] for q in o.points) / 3
                                                                            for k in range(3))))).zones
            for z in zs:
                zone_far[z].add(first + index)
        # (an original's zones all draw some far surface over it: one no sample reached takes the nearest's)
        centres = [(first + index, tuple(sum(version.mesh.p[v][k] for v in version.mesh.tris[i]) / 3 for k in range(3)))
                   for index, i in enumerate(version.tri_order)]
        for o in version.originals:
            for z in o.zones:
                if not zone_far.get(z):
                    c = tuple(sum(q[k] for q in o.points) / 3 for k in range(3))
                    zone_far[z].add(min(centres, key=lambda e: _norm(_sub(c, e[1])))[0])
        zone_list = sorted(zone_far)
        version_masks = _masks(surfaces)
        pool, table = [], []
        for z in zone_list:
            far_masks = _masks(zone_far[z])
            table.append((z, len(pool), len(far_masks)))
            pool += far_masks
        record = struct.pack("<4s6fII", FAR_ONE_PASS_MAGIC if version.spec.get("one_pass") else FAR_MAGIC, *lo, *hi,
                             len(zone_list), len(version_masks))
        record += b"".join(struct.pack("<II", w, b) for w, b in version_masks)
        record += b"".join(struct.pack("<3I", *row) for row in table)
        record += b"".join(struct.pack("<II", w, b) for w, b in pool)
        version.report.update(zones=len(zone_list), zone_masks=len(pool), version_masks=len(version_masks),
                              far_in_zones=round(sum(len(v) for v in zone_far.values()) / max(len(version.tri_order), 1), 2))
        FAR_ORIGINALS[(region, first)] = surfaces
        FAR_RECORDS[(region, first)] = record
        version.report.update(surfaces_first=first, record_bytes=len(record))
    rebuild.insert(region, lightmaps_end, bytes(blob), blob_pointers, alignment=4, why="far versions: lightmaps")
    rebuild.patch(region, bsp.root - fo + LA.SBSP_LIGHTMAPS, struct.pack("<i", lightmaps_count + len(entries)))

    surfaces_blob = bytes(data[bsp.surfaces_at[0]:bsp.surfaces_at[0] + first_surface * 6]) + bytes(new_surfaces)
    surfaces_blob += bytes(-len(surfaces_blob) % 4)
    surfaces_insert = rebuild.insert(region, end, surfaces_blob, alignment=4, why="far versions: surfaces")
    rebuild.drop(region, bsp.surfaces_at[0] - fo, first_surface * 6, "far versions: surfaces moved")
    rebuild.patch(region, bsp.root - fo + LA.SBSP_SURFACES, struct.pack("<i", first_surface + len(new_surfaces) // 6))
    rebuild.retarget(region, bsp.root - fo + LA.SBSP_SURFACES + 4, surfaces_insert, 0)
    FAR_SURFACES[region] = len(new_surfaces) // 6
    report["surfaces"] = [first_surface, len(new_surfaces) // 6]

    built = rebuild.build(lambda index, size: walk.regions[index].base)
    if len(built.regions[0]) != tags.size:
        raise ValueError(f"the tag data rebuilt is {len(built.regions[0])} bytes, not {tags.size}")
    out = bytearray(data)
    out[tags.file_offset:tags.file_offset + tags.size] = built.regions[0]
    out += bytes(-len(out) % LA.PIXEL_ALIGNMENT) + pixels
    new_bsp = built.regions[region]
    bsp_at = len(out) + (-len(out) % FF.FILE_ALIGNMENT)
    out += bytes(bsp_at - len(out)) + new_bsp
    out += bytes(-len(out) % FF.FILE_ALIGNMENT)
    scenario = xmap.tags[xmap.scenario_index & 0xFFFF]
    reference = xmap.block(scenario.offset + FF.SCENARIO_BSPS, FF.SCENARIO_BSP_SIZE)[0]
    struct.pack_into("<ii", out, reference, bsp_at, len(new_bsp))
    struct.pack_into("<I", out, 8, len(out))
    report["bsp_bytes"] = [bsp_region.size, len(new_bsp)]
    log(f"far versions: {len(versions)} versions into the structure: {report['surfaces'][1]} surfaces, BSP "
        f"{bsp_region.size} -> {len(new_bsp)} bytes, bakes {len(pixels)} bytes of pixels")
    return XboxMap(xmap.path, bytes(out)), report

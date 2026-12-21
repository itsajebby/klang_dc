"""Phase HV1: the visibility set baked per cell (an internal note, an internal note).

The converter's side of the bake: from a trimmed map (its GEOM blocks), the inputs of the prover (dreamcast/tools/host/hv_prove.c,
a host tool), which does the bake itself:
- the targets: every drawn structure meshlet (near blocks and BAE's far versions), its triangles wound as the walk draws them;
- the occluders: the opaque meshlets' triangles (a senv shader that is not alpha-tested), each corner's welded number;
- the walls: the original map's solid structure triangles (environment shaders, opaque or alpha-tested, and glass; not
  the transparent effect sheets, such as Damnation's light cones, that a player walks through), which bound
  the eye region (its floors, the ceiling over a column, the 0.125 wu clearance). Not the drawn GEOM: a converted
  stand-in surface may lie below the floor a player walks on;
- the floors an eye can stand over: the walls' up-facing triangles (front normal z >= 0.6; grates and other see-through
  floors too: walkable is not opaque) reachable from the scenario's player
  starting locations and netgame flags (teleporters' exits among them) over floors that meet: a step up of at most
  JUMP_UP across a gap of at most JUMP_GAP, more gap for a drop.

Files (little-endian): targets: int32 meshlets; each int32 flags (1 opaque, 2 far), int32 triangles, 9 float32 a triangle.
Occluders and walls: int32 n; n x (9 float32, 3 int32 welded corners). Floors: int32 n; n x 9 float32."""
import math
import os
import struct
import sys
import zlib
from bisect import bisect_right
from collections import defaultdict

from . import geometry as G
from .glow_bake import SENV_FLAGS, SENV_ALPHA_TESTED, materials_of
from .xbox_map import XboxMap

# (the scenario's player starting locations and netgame flags: tag blocks, positions first)
SCENARIO_PLAYER_STARTS, PLAYER_START_SIZE = 0x354, 0x34
SCENARIO_NETGAME_FLAGS, NETGAME_FLAG_SIZE = 0x378, 0x94
FLOOR_NORMAL_Z = 0.6
WALL_GROUPS = ("senv", "sgla")     # (the shader groups a player collides with)
# reachability between floors (generous: a floor too many costs bake time, never correctness, as an eye outside every
# baked box draws as today)
JUMP_UP, JUMP_GAP, DROP_GAP_PER_WU = 1.0, 1.5, 0.7
SEED_ABOVE = 1.0          # (a seed's floor: the highest floor under it, within this much below)


def group_name(tag) -> str:
    return struct.pack(">I", tag.group).decode("latin-1")


def geom_materials(xmap):
    """{GEOM block's file offset: shader tag} for every GEOM'd structure material"""
    reader, data = G.Reader(xmap), xmap.data
    out = {}
    for region in range(1, len(reader.regions)):
        file_offset, base, _ = reader.regions[region]
        root = file_offset + G.u32(data, file_offset) - base
        for lightmap in reader.block(region, root + G.SBSP_LIGHTMAPS, G.LIGHTMAP_SIZE):
            for material in reader.block(region, lightmap + G.LIGHTMAP_MATERIALS, G.MATERIAL_SIZE):
                try:
                    at = reader.buffer_data(region, material + G.MATERIAL_VERTICES)
                except (ValueError, struct.error):
                    continue
                if data[at:at + 4] == G.MAGIC:
                    out[at] = reader.tag(G.u32(data, material + G.MATERIAL_SHADER))
    return out


def structure_blocks(data, unmerged=True):
    """every structure GEOM block of the file: (offset, header, meshlets)"""
    out, at = [], 0
    while True:
        at = data.find(G.MAGIC, at)
        if at < 0:
            return out
        if at + 64 <= len(data) and data[at + 4] in (1, 2) and data[at + 5] == 0:
            try:
                header, meshlets = G.decode(data[at:])
            except Exception:
                header = None
            if header and header["kind"] == G.KIND_STRUCTURE:
                # (phase ML: a merged block's meshlets are read as they were before the merge, so that the bake's inputs
                # are the unmerged map's and its cached bake serves; merge_groups maps its sets back)
                out.append((at, header, G.unmerge(header, meshlets) if unmerged else meshlets))
        at += 4


def meshlet_triangles(m):
    """a decoded meshlet's triangles as the walk draws them (the odd ones turned), as position triples"""
    out = []
    for strip in m.strips:
        for t in range(len(strip) - 2):
            a, b, c = strip[t + (t & 1)], strip[t + 1 - (t & 1)], strip[t + 2]
            if a == b or b == c or a == c:
                continue
            out.append((m.positions[a], m.positions[b], m.positions[c]))
    return out


def front_normal(t):
    e1 = [t[1][k] - t[0][k] for k in range(3)]
    e2 = [t[2][k] - t[0][k] for k in range(3)]
    n = (e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0])
    length = math.sqrt(sum(c * c for c in n))
    if length < 1e-12:
        return None
    return (-n[0] / length, -n[1] / length, -n[2] / length)      # (the front faces away from the winding's normal)


def merge_groups(xmap):
    """(phase ML) None for a map whose blocks were not merged, else (the unmerged meshlets' count, [the unmerged meshlets'
    numbers, in the file's block order, each merged meshlet holds]) for every meshlet of the map"""
    groups, base = [], 0
    merged = False
    for at, header, meshlets in structure_blocks(xmap.data, unmerged=False):
        table = header.get("merge")
        if table:
            merged = True
            groups += [[base + number for number, _, _ in members] for members in table]
            base += 1 + max(number for members in table for number, _, _ in members)
        else:
            groups += [[base + i] for i in range(len(meshlets))]
            base += len(meshlets)
    return (base, groups) if merged else None


def targets_of(xmap, unmerged=True):
    """[(opaque, far, triangles)] for every structure meshlet, in the file's block order (phase ML: the unmerged meshlets,
    or the map's own)"""
    shaders = geom_materials(xmap)
    out = []
    for at, header, meshlets in structure_blocks(xmap.data, unmerged):
        shader = shaders.get(at)
        opaque = bool(shader) and group_name(shader) == "senv" and not (
            struct.unpack_from("<H", xmap.data, shader.offset + SENV_FLAGS)[0] & SENV_ALPHA_TESTED)
        far = bool(header["flags"] & G.FLAG_FAR)
        for m in meshlets:
            out.append((opaque, far, meshlet_triangles(m)))
    return out


# ---------- phase HPB: HV's sets by G1 piece (an internal note, an internal note)

def _pieced_blocks(xmap):
    """every structure block's (offset, header, its meshlets as stored, the unmerged meshlets, the pieces' first triangles
    of each unmerged meshlet: a list a meshlet, [] for a meshlet without pieces), in the file's block order"""
    data = xmap.data
    out, at = [], 0
    while True:
        at = data.find(G.MAGIC, at)
        if at < 0:
            return out
        if at + 64 <= len(data) and data[at + 4] in (1, 2) and data[at + 5] == 0:
            try:
                header, meshlets = G.decode(data[at:])
            except Exception:
                header = None
            if header and header["kind"] == G.KIND_STRUCTURE:
                unmerged = G.unmerge(header, meshlets)
                pieces = header.get("pieces") or [[] for _ in meshlets]
                firsts = [[] for _ in unmerged]
                table = header.get("merge")
                if not table:
                    for k, rows in enumerate(pieces):
                        firsts[k] = [row[2] for row in rows]
                else:
                    # (phase ML: a merged meshlet's pieces are its members' in order, never across two: each piece goes to
                    # the member its first triangle lies in)
                    for rows, members in zip(pieces, table):
                        start = 0
                        for number, _, _ in members:
                            count = sum(len(s) - 2 for s in unmerged[number].strips)
                            firsts[number] = [row[2] - start for row in rows if start <= row[2] < start + count]
                            start += count
                        if sum(len(firsts[number]) for number, _, _ in members) != len(rows):
                            raise ValueError("hvp: a merged meshlet's piece straddles two members")
                out.append((at, header, meshlets, unmerged, firsts))
        at += 4


def piece_targets_of(xmap, context=None):
    """(phase HPB) the piece bake's targets: [(opaque, far, triangles)] a G1 piece of each unmerged structure meshlet that has
    pieces (the meshlets in targets_of's order, each one's pieces in order; a piece's triangles as the walk draws them), and
    each unmerged meshlet's piece count (0: none). context, a list: each meshlet without pieces appended to it, (opaque, far,
    triangles), for the bake's visibility pass (its sampled check: a meshlet left out there is a hole the check sees through)"""
    shaders = geom_materials(xmap)
    targets, counts = [], []
    for at, header, _, unmerged, firsts in _pieced_blocks(xmap):
        shader = shaders.get(at)
        opaque = bool(shader) and group_name(shader) == "senv" and not (
            struct.unpack_from("<H", xmap.data, shader.offset + SENV_FLAGS)[0] & SENV_ALPHA_TESTED)
        far = bool(header["flags"] & G.FLAG_FAR)
        for m, starts in zip(unmerged, firsts):
            counts.append(len(starts))
            if not starts:
                if context is not None:
                    context.append((opaque, far, meshlet_triangles(m)))
                continue
            by = [[] for _ in starts]
            t = 0
            for strip in m.strips:
                for j in range(len(strip) - 2):
                    a, b, c = strip[j + (j & 1)], strip[j + 1 - (j & 1)], strip[j + 2]
                    if not (a == b or b == c or a == c):
                        by[bisect_right(starts, t) - 1].append((m.positions[a], m.positions[b], m.positions[c]))
                    t += 1
            targets += [(opaque, far, tris) for tris in by]
    return targets, counts


def piece_order(xmap):
    """(phase HPB) the runtime's piece bits in order: for each structure meshlet as the game numbers them (HVIS's: the blocks
    in file order, each one's meshlets as stored, merged or not), the numbers of its pieces among piece_targets_of's
    targets; a meshlet without pieces has an empty list"""
    out, base_meshlet, base_piece = [], 0, 0
    for at, header, meshlets, unmerged, firsts in _pieced_blocks(xmap):
        start, at_piece = [], base_piece
        for starts in firsts:
            start.append(at_piece)
            at_piece += len(starts)
        table = header.get("merge")
        groups = [[number for number, _, _ in members] for members in table] if table else [[k] for k in range(len(meshlets))]
        for members in groups:
            out.append([start[number] + p for number in members for p in range(len(firsts[number]))])
        base_meshlet += len(unmerged)
        base_piece = at_piece
    return out


def write_piece_targets(folder, xmap):
    """targets_p.bin (targets.bin's layout, a target a piece) beside the meshlets' inputs; the pieces' costs (G1C's units, as
    meshlet_costs: 54 a position the piece adds to the ones before it in its meshlet, 64 a triangle; a piece has no pass of
    its own), the unmerged meshlets' piece counts and the pieces' triangles"""
    context = []
    targets, counts = piece_targets_of(xmap, context)
    # (the meshlets without pieces after the pieces, as context targets: flag 4, drawn for the eye points' visibility pass and
    # its check, never proven (HV4's); the pieces' numbers are unchanged, and a map whose meshlets all have pieces bakes as before)
    with open(os.path.join(folder, "targets_p.bin"), "wb") as f:
        f.write(struct.pack("<i", len(targets) + len(context)))
        for k, (opaque, far, tris) in enumerate(targets + context):
            flags = (1 if opaque else 0) | (2 if far else 0) | (TARGET_CONTEXT if k >= len(targets) else 0)
            f.write(struct.pack("<ii", flags, len(tris)))
            for t in tris:
                f.write(struct.pack("<9f", *[c for p in t for c in p]))
    costs, at = [], 0
    for n in counts:
        seen = set()
        for opaque, far, tris in targets[at:at + n]:
            own = {p for t in tris for p in t}
            costs.append(54 * len(own - seen) + 64 * len(tris))
            seen |= own
        at += n
    return costs, counts, [len(t[2]) for t in targets]


def seeds_of(xmap):
    """the scenario's player starting locations and netgame flags (every type: teleporters' exits too)"""
    scenario = xmap.tags[xmap.scenario_index & 0xFFFF]
    out = []
    for field, size in ((SCENARIO_PLAYER_STARTS, PLAYER_START_SIZE), (SCENARIO_NETGAME_FLAGS, NETGAME_FLAG_SIZE)):
        for at in xmap.block(scenario.offset + field, size):
            out.append(struct.unpack_from("<3f", xmap.data, at))
    return out


def z_on(t, x, y):
    (x0, y0, z0), (x1, y1, z1), (x2, y2, z2) = t
    det = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0)
    if abs(det) < 1e-12:
        return None
    a = ((x - x0) * (y2 - y0) - (x2 - x0) * (y - y0)) / det
    b = ((x1 - x0) * (y - y0) - (x - x0) * (y1 - y0)) / det
    if a < -1e-6 or b < -1e-6 or a + b > 1 + 1e-6:
        return None
    return z0 + a * (z1 - z0) + b * (z2 - z0)


def seg_seg_xy(p, q, r, s):
    """the xy distance between segments pq and rs, and the two closest points' parameters"""
    best = (1e30, 0.0, 0.0)

    def pt_seg(a, b, c):
        dx, dy = c[0] - b[0], c[1] - b[1]
        l2 = dx * dx + dy * dy
        t = 0.0 if l2 <= 0 else max(0.0, min(1.0, ((a[0] - b[0]) * dx + (a[1] - b[1]) * dy) / l2))
        ex, ey = b[0] + t * dx - a[0], b[1] + t * dy - a[1]
        return math.sqrt(ex * ex + ey * ey), t
    for a, (u, v), which in ((p, (r, s), 0), (q, (r, s), 1), (r, (p, q), 2), (s, (p, q), 3)):
        d, t = pt_seg(a, u, v)
        if d < best[0]:
            best = (d, which, t)
    d, which, t = best
    # (the parameters on pq and rs of the closest pair)
    if which == 0:
        return d, 0.0, t
    if which == 1:
        return d, 1.0, t
    if which == 2:
        return d, t, 0.0
    return d, t, 1.0


def reachable_floors(floors, seeds):
    """the floors reachable from the seeds, a list of indices"""
    bucket = 2.0
    grid = defaultdict(list)
    boxes = []
    for i, t in enumerate(floors):
        lo = [min(p[k] for p in t) for k in range(3)]
        hi = [max(p[k] for p in t) for k in range(3)]
        boxes.append((lo, hi))
        for x in range(math.floor(lo[0] / bucket), math.floor(hi[0] / bucket) + 1):
            for y in range(math.floor(lo[1] / bucket), math.floor(hi[1] / bucket) + 1):
                grid[(x, y)].append(i)

    def edges(t):
        return ((t[0], t[1]), (t[1], t[2]), (t[2], t[0]))

    def lerp(a, b, s):
        return tuple(a[k] + (b[k] - a[k]) * s for k in range(3))

    def inside_xy(t, p):
        return z_on(t, p[0], p[1]) is not None

    def link(i, j):
        """can a player go from floor i to floor j (a step up, a jump, a drop)?"""
        ti, tj = floors[i], floors[j]
        (li, hi_), (lj, hj) = boxes[i], boxes[j]
        if lj[2] > hi_[2] + JUMP_UP:
            return False
        reach = JUMP_GAP + DROP_GAP_PER_WU * max(0.0, hi_[2] - lj[2])
        if any(lj[k] > hi_[k] + reach or li[k] > hj[k] + reach for k in range(2)):
            return False
        # (the overlapping or nearest points of the two footprints, and the heights there)
        best = None
        for a, b in edges(ti):
            for c, d in edges(tj):
                dist, s, u = seg_seg_xy(a, b, c, d)
                pa, pb = lerp(a, b, s), lerp(c, d, u)
                if best is None or dist < best[0]:
                    best = (dist, pa, pb)
        for p in ti:
            if inside_xy(tj, p):
                best = (0.0, p, (p[0], p[1], z_on(tj, p[0], p[1])))
                break
        else:
            for p in tj:
                if inside_xy(ti, p):
                    best = (0.0, (p[0], p[1], z_on(ti, p[0], p[1])), p)
                    break
        dist, pa, pb = best
        rise = pb[2] - pa[2]
        if rise > JUMP_UP:
            return False
        return dist <= JUMP_GAP + DROP_GAP_PER_WU * max(0.0, -rise)

    start = set()
    for s in seeds:
        best = None
        for i in grid.get((math.floor(s[0] / bucket), math.floor(s[1] / bucket)), ()):
            z = z_on(floors[i], s[0], s[1])
            if z is not None and s[2] - SEED_ABOVE <= z <= s[2] + 0.25 and (best is None or z > best[0]):
                best = (z, i)
        if best:
            start.add(best[1])
    seen = set(start)
    stack = list(start)
    while stack:
        i = stack.pop()
        (lo, hi) = boxes[i]
        reach = JUMP_GAP + DROP_GAP_PER_WU * 30.0
        cand = set()
        for x in range(math.floor((lo[0] - reach) / bucket), math.floor((hi[0] + reach) / bucket) + 1):
            for y in range(math.floor((lo[1] - reach) / bucket), math.floor((hi[1] + reach) / bucket) + 1):
                cand.update(grid.get((x, y), ()))
        for j in cand:
            if j not in seen and link(i, j):
                seen.add(j)
                stack.append(j)
    return sorted(seen), len(start)


def walls_of(original):
    """the original map's solid structure triangles (the first BSP's: a multiplayer map has one)"""
    out = []
    for region, root, materials in materials_of(original):
        for m in materials:
            if m.group not in WALL_GROUPS:
                continue
            for tri in m.triangles:
                t = tuple(m.positions[i] for i in tri)
                if all(math.isfinite(c) and abs(c) < 1e5 for p in t for c in p):
                    out.append(t)
        break
    return out


def write_triangles(path, tris):
    weld = {}
    with open(path, "wb") as f:
        f.write(struct.pack("<i", len(tris)))
        for t in tris:
            f.write(struct.pack("<9f", *[c for p in t for c in p]))
            f.write(struct.pack("<3i", *[weld.setdefault(p, len(weld)) for p in t]))


def write_targets(path, targets):
    """targets.bin: int32 meshlets; each int32 flags, int32 triangles, 9 float32 a triangle"""
    with open(path, "wb") as f:
        f.write(struct.pack("<i", len(targets)))
        for opaque, far, tris in targets:
            f.write(struct.pack("<ii", (1 if opaque else 0) | (2 if far else 0), len(tris)))
            for t in tris:
                f.write(struct.pack("<9f", *[c for p in t for c in p]))


def write_inputs(xmap, out_dir, original=None):
    """the prover's inputs for a trimmed map (and the original map it was trimmed from, for the walls); a summary"""
    targets = targets_of(xmap)
    os.makedirs(out_dir, exist_ok=True)
    write_targets(os.path.join(out_dir, "targets.bin"), targets)
    occ = [t for opaque, far, tris in targets if opaque and not far for t in tris]
    write_triangles(os.path.join(out_dir, "occluders.bin"), occ)
    walls = walls_of(original) if original else [t for opaque, far, tris in targets if not far for t in tris]
    write_triangles(os.path.join(out_dir, "walls.bin"), walls)
    floors = [t for t in walls if (front_normal(t) or (0, 0, 0))[2] >= FLOOR_NORMAL_Z]
    seeds = seeds_of(xmap)
    reach, seeded = reachable_floors(floors, seeds)
    with open(os.path.join(out_dir, "floors.bin"), "wb") as f:
        f.write(struct.pack("<i", len(reach)))
        for i in reach:
            f.write(struct.pack("<9f", *[c for p in floors[i] for c in p]))
    return dict(meshlets=len(targets), far=sum(1 for o, f, t in targets if f),
                opaque=sum(1 for o, f, t in targets if o), triangles=sum(len(t) for o, f, t in targets),
                occluders=len(occ), walls=len(walls), floors=len(floors), reachable=len(reach), seeds=len(seeds), seeded=seeded)


# ---------- phase HV4: the extras (an internal note): more targets, baked in a run of their own

# (the BSP's cluster portals and clusters, as split_plan.py reads them)
SBSP_CLUSTERS_AT, PORTALS_AT, PORTAL_SIZE, PORTAL_VERTICES_AT = 0x134, 0x154, 0x40, 0x34
TARGET_CONTEXT = 4          # (hv_prove.c: a target drawn for the eye points' visibility pass, not proven)


def portals_of(xmap):
    """the multiplayer BSP's cluster portals: [(cluster a, cluster b, [(x, y, z), ...])] in the BSP's order, and its
    cluster count. A portal that is no portal (a cluster beside itself, a cluster out of range, under 3 points) keeps its
    place with an empty point list"""
    reader, data = G.Reader(xmap), xmap.data
    region = 1
    file_offset, base, _ = reader.regions[region]
    root = file_offset + G.u32(data, file_offset) - base
    clusters = len(reader.block(region, root + SBSP_CLUSTERS_AT, 0x68))
    out = []
    for at in reader.block(region, root + PORTALS_AT, PORTAL_SIZE):
        a, b = struct.unpack_from("<hh", data, at)
        verts = [struct.unpack_from("<3f", data, v) for v in reader.block(region, at + PORTAL_VERTICES_AT, 12)]
        if a == b or not (0 <= a < clusters and 0 <= b < clusters) or len(verts) < 3:
            verts = []
        out.append((a, b, verts))
    return out, clusters


def two_sided_fan(verts):
    """a convex polygon's triangles in both windings (a portal is seen from either side); [] for a polygon of no area"""
    tris = [(verts[0], verts[i], verts[i + 1]) for i in range(1, len(verts) - 1)]
    tris = [t for t in tris if triangle_area(t) > 1e-9]
    return tris + [(t[0], t[2], t[1]) for t in tris]


def triangle_area(t):
    e1 = [t[1][k] - t[0][k] for k in range(3)]
    e2 = [t[2][k] - t[0][k] for k in range(3)]
    n = (e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0])
    return 0.5 * math.sqrt(sum(c * c for c in n))


def write_extras_targets(folder, groups):
    """targets_x.bin: the meshlets of targets.bin as context targets (flag 4: drawn for the eye points' visibility pass,
    never proven), then each group of the extras (a list of triangle lists, one target each, flags 0). The prover bakes
    these alone, over the same cells (the same floors, walls and occluders), so the meshlets' own bake stays as it is"""
    src = open(os.path.join(folder, "targets.bin"), "rb")
    n = struct.unpack("<i", src.read(4))[0]
    extras = [tris for group in groups for tris in group]
    with open(os.path.join(folder, "targets_x.bin"), "wb") as f:
        f.write(struct.pack("<i", n + len(extras)))
        for _ in range(n):
            flags, k = struct.unpack("<ii", src.read(8))
            f.write(struct.pack("<ii", flags | TARGET_CONTEXT, k))
            f.write(src.read(36 * k))
        for tris in extras:
            f.write(struct.pack("<ii", 0, len(tris)))
            for t in tris:
                f.write(struct.pack("<9f", *[c for p in t for c in p]))
    return n


def cluster_hidden(portal_hidden, portals, fans, clusters):
    """a byte a cluster, 1 = hidden: a cluster is hidden from a cell where each portal that touches it is. portal_hidden is a
    byte a portal (1 = hidden). A portal with points but no area (no fan) is never taken as hidden"""
    seen = [0] * clusters
    for hidden, (a, b, verts), fan in zip(portal_hidden, portals, fans):
        if not verts:
            continue
        if not hidden or not fan:
            seen[a] = seen[b] = 1
    return bytes(0 if v else 1 for v in seen)


def extras_stats(chosen, meshlets, extra):
    """per extra kind, the mean share of its bits a chosen cell hides (the bits' count is extra[kind]), over the chosen cells"""
    out, at = {}, meshlets
    for kind in EXTRA_KEYS:
        n = extra.get(kind, 0)
        if n and kind != "vw":
            hidden = sum(1 for bits in chosen.values() for i in range(at, at + n) if not bits[i >> 3] >> (i & 7) & 1)
            out[kind] = round(hidden / (n * len(chosen)), 3)
        elif n:
            out[kind] = round(sum(1 for bits in chosen.values() if not bits[at >> 3] >> (at & 7) & 1) / len(chosen), 3)
        at += n
    return out


def seed(folder, sets_path, subs_path, cache=None, extras=False):
    """file a finished bake (its inputs in folder, its sets and sub-boxes) in the HVIS plug-in's cache, as if the plug-in
    had baked it: a later conversion with the same inputs packs it without baking"""
    import shutil
    from pathlib import Path
    from .plugins import hvis
    folder = Path(folder)
    cache = Path(cache) if cache else hvis.main_checkout() / "build/hv-bake-cache"
    inputs = hvis.INPUTS_X if extras else hvis.INPUTS
    entry = cache / hvis.bake_key(folder, inputs)
    entry.mkdir(parents=True, exist_ok=True)
    shutil.copy(sets_path, entry / "sets.bin")
    shutil.copy(subs_path, entry / "subs.bin")
    for name in inputs:
        shutil.copy(folder / name, entry / name)
    return entry


def check(container_path):
    """decode a container's HVIS section whole: every block inflates within raw_max, its cells match its header, a lookup
    of each cell's centre in a baked quarter finds that cell"""
    from . import container
    c = container.read(open(container_path, "rb").read())
    out = {}
    for ident in (b"HVIS", b"HVPS"):
        if ident in c.sections:
            out[ident.decode()] = check_section(Hvis(c.sections[ident].payload, pieces=ident == b"HVPS"))
    return out


def check_section(h):
    cells = h.cells()
    checked = 0
    for (level, key), (mask, bits) in cells.items():
        size = h.size0 / (1 << level)
        q = next(i for i in range(64) if mask >> i & 1)
        eye = [key[a] * size + ((q >> (2 * a) & 3) + 0.5) * size / 4 for a in range(3)]
        if h.lookup(eye) != bits:
            raise ValueError(f"HVIS: the lookup of cell {level} {key} finds another set")
        checked += 1
    by = defaultdict(int)
    for level, key in cells:
        by[level] += 1
    return dict(meshlets=h.meshlets, blocks=len(h.blocks), cells=dict(by), checked=checked, raw_max=h.raw_max)


def main(argv):
    if len(argv) == 2 and argv[0] == "check":
        print(check(argv[1]))
        return 0
    if len(argv) == 4 and argv[0] == "seed":
        print(seed(argv[1], argv[2], argv[3]))
        return 0
    if len(argv) in (3, 4) and argv[0] == "pieces":
        # (phase HPB: the piece bake into the HVIS plug-in's cache ahead of a conversion, as the hvp plug-in would make it)
        import tempfile
        from pathlib import Path
        from .plugins import hvis
        jobs = int(argv[3]) if len(argv) == 4 else int(os.environ.get("HALO_HV_JOBS", "2"))
        cache = hvis.main_checkout() / "build/hv-bake-cache"
        xmap = XboxMap(argv[1])
        with tempfile.TemporaryDirectory() as tmp:
            print(xmap.name, write_inputs(xmap, tmp, XboxMap(argv[2])), flush=True)
            costs, counts, _ = write_piece_targets(tmp, xmap)
            print(f"{len(costs)} pieces of {sum(1 for n in counts if n)} meshlets; the meshlets' bake "
                  f"{hvis.bake_key(Path(tmp))}; the pieces' {hvis.bake_key(Path(tmp), hvis.INPUTS_P)}", flush=True)
            print(hvis.baked(Path(tmp), jobs, cache, pieces=True))
        return 0
    if len(argv) != 3:
        print("usage: hv_bake.py TRIMMED_MAP ORIGINAL_MAP OUT_DIR\n"
              "       hv_bake.py seed INPUTS_DIR SETS.bin SUBS.bin    (file a finished bake in the HVIS plug-in's cache)",
              file=sys.stderr)
        return 2
    xmap = XboxMap(argv[0])
    print(xmap.name, write_inputs(xmap, argv[2], XboxMap(argv[1])))
    return 0



# ---------- the HVIS section: the cell choice inside the budget, and the packing (FORMAT.md, "HVIS")

CELL_SIZES = (2.0, 1.0, 0.5)          # (levels 0, 1, 2)
SUB_BOX = 0.125                       # (the bake's eye sub-boxes)
BLOCK_SIDE = 4                        # (cells a side of a block)
HVIS_WINDOW_BITS = 12                 # (raw deflate, a 4 KB window: the console's zlib as dc_save_vmu.c runs it)
HVIS_HEADER = struct.Struct("<IIIIIIfI")
HVIS_BLOCK = struct.Struct("<BBhhhII")


def read_sets(path):
    """hv_prove --bake's sets: {level: {key: bytes, a byte a meshlet, 1 = proven hidden}}"""
    sets = {0: {}, 1: {}, 2: {}}
    with open(path, "rb") as f:
        while True:
            head = f.read(24)
            if len(head) < 24:
                return sets
            level, kx, ky, kz, n, hidden = struct.unpack("<6i", head)
            sets[level][(kx, ky, kz)] = f.read(n)


def read_sub_boxes(path):
    """the bake's eye sub-boxes' keys (0.125 wu cubes)"""
    out = []
    with open(path, "rb") as f:
        n = struct.unpack("<i", f.read(4))[0]
        for _ in range(n):
            out.append(struct.unpack("<3i", f.read(12)))
            f.read(24)
    return out


def meshlet_costs(targets_path):
    """each meshlet's cost when drawn, G1C's units (hv_count.py): 54 a position, 64 a triangle, two passes of 3,860"""
    out = []
    with open(targets_path, "rb") as f:
        n = struct.unpack("<i", f.read(4))[0]
        for _ in range(n):
            flags, k = struct.unpack("<ii", f.read(8))
            data = f.read(36 * k)
            positions = len(set(struct.unpack_from("<3f", data, 12 * j) for j in range(3 * k)))
            out.append(54 * positions + 64 * k + 3860 * 2.1)
    return out


def merge_sets(sets, groups):
    """(phase ML) {level: {key: bytes, a byte a meshlet, 1 = hidden}} of the unmerged meshlets as the merged meshlets' sets: a
    merged meshlet is hidden where every member is (it is drawn where any member may be)"""
    return {level: {key: bytes(1 if all(raw[i] for i in members) else 0 for members in groups) for key, raw in cells.items()}
            for level, cells in sets.items()}


def set_bits(hidden):
    """a set as the runtime reads it: a bit a meshlet (bit i & 7 of byte i >> 3), 1 = may be drawn, 0 = hidden"""
    out = bytearray((len(hidden) + 7) // 8)
    for i, h in enumerate(hidden):
        if not h:
            out[i >> 3] |= 1 << (i & 7)
    return bytes(out)


def quarter_masks(sub_boxes):
    """{(level, key): 64-bit mask} of each cell's baked quarter cubes (bit qx + 4 qy + 16 qz): a quarter cube is baked
    when it holds an eye sub-box"""
    masks = defaultdict(int)
    for k in sub_boxes:
        for level, size in enumerate(CELL_SIZES):
            per = round(size / SUB_BOX)               # (sub-boxes a cell side)
            quarter = per // 4
            key = tuple(c // per for c in k)
            q = [(c % per) // quarter for c in k]
            masks[(level, key)] |= 1 << (q[0] + 4 * q[1] + 16 * q[2])
    return masks


HVIS_EXTENDED = 0x80                    # (levels bit: the header is followed by a second, HV4's)
HVIS_EXT = struct.Struct("<IIIIIIII")   # (clusters, statics, units, vw, then four reserved)
EXTRA_KEYS = ("clusters", "statics", "units", "vw")


_DEFLATED = {}


def _deflate(raw):
    """a block's raw deflate, kept by its bytes (the choice packs the section again for each trial: most blocks unchanged)"""
    z = _DEFLATED.get(raw)
    if z is None:
        packer = zlib.compressobj(9, zlib.DEFLATED, -HVIS_WINDOW_BITS)
        z = _DEFLATED[raw] = packer.compress(raw) + packer.flush()
    return z


def _pack_blocks(chosen, masks):
    """the chosen cells in 4 x 4 x 4-cell blocks: (each block's (key, cells, offset, deflated size, occupied slots), the
    deflated data, the largest raw block, the levels' bits)"""
    blocks = defaultdict(dict)
    levels = 0
    for (level, key), bits in chosen.items():
        bkey = tuple(c // BLOCK_SIDE for c in key)
        slot = sum((key[a] % BLOCK_SIDE) * BLOCK_SIDE ** a for a in range(3))
        blocks[(level,) + bkey][slot] = struct.pack("<Q", masks.get((level, key), 0)) + bits
        levels |= 1 << level
    entries, data, raw_max = [], bytearray(), 0
    for bkey in sorted(blocks):
        cells = blocks[bkey]
        raw = struct.pack("<Q", sum(1 << s for s in cells)) + b"".join(cells[s] for s in sorted(cells))
        raw_max = max(raw_max, len(raw))
        z = _deflate(raw)
        entries.append((bkey, len(cells), len(data), len(z), sum(1 << s for s in cells)))
        data += z
    return entries, data, raw_max, levels


def pack(chosen, masks, meshlets, extra=None):
    """the HVIS payload for the chosen cells {(level, key): set bits}. extra (phase HV4): {"clusters": n, "statics": n,
    "units": n, "vw": 0 or 1}: more bits a set after the meshlets', in that order (a cluster's, a static's, a transparent
    unit's: bit 0 = hidden; the walk's: bit 0 = the cell is walk-free), the header extended"""
    rows, data, raw_max, levels = _pack_blocks(chosen, masks)
    entries = [HVIS_BLOCK.pack(k[0], cells, k[1], k[2], k[3], offset, size) for k, cells, offset, size, _ in rows]
    extra = {k: (extra or {}).get(k, 0) for k in EXTRA_KEYS} if extra else None
    set_bytes = (meshlets + (sum(extra.values()) if extra else 0) + 7) // 8
    blocks_at = HVIS_HEADER.size + (HVIS_EXT.size if extra else 0)
    data_at = blocks_at + HVIS_BLOCK.size * len(entries)
    if extra:
        levels |= HVIS_EXTENDED
    out = HVIS_HEADER.pack(meshlets, set_bytes, len(entries), blocks_at, data_at, raw_max, CELL_SIZES[0], levels)
    if extra:
        out += HVIS_EXT.pack(*[extra[k] for k in EXTRA_KEYS], 0, 0, 0, 0)
    out += b"".join(entries) + bytes(data)
    return out + bytes(-len(out) % 32)


# ---------- phase HPB: HVPS, the piece section (FORMAT.md, "HVPS"): HVIS's cells, blocks and sets, a bit a G1 piece

HVPS_TAIL = struct.Struct("<II24x")      # (after HVIS's header: the meshlets, the offset of their first bits' table)
HVPS_HEADER_SIZE = HVIS_HEADER.size + HVPS_TAIL.size
# (a block: HVIS's entry, then its occupied slots (u32 low, high): the runtime inflates only the block that holds the eye's cell)
HVPS_BLOCK = struct.Struct("<BBhhhIIII")
HVPS_VIEWS = 4                           # (the runtime's views, a buffer each of the largest raw block: dc_hv.c)


def pack_pieces(chosen, masks, firsts):
    """the HVPS payload: HVIS's header (its count the pieces', no extras), the meshlets' count and the table of each one's
    first piece bit (u16, one past the last meshlet's too), then the blocks (HVIS's entry and the block's occupied slots)
    and their data as HVIS's"""
    rows, data, raw_max, levels = _pack_blocks(chosen, masks)
    entries = [HVPS_BLOCK.pack(k[0], cells, k[1], k[2], k[3], offset, size, occupied & 0xFFFFFFFF, occupied >> 32)
               for k, cells, offset, size, occupied in rows]
    pieces = firsts[-1]
    table = struct.pack(f"<{len(firsts)}H", *firsts)
    table += bytes(-len(table) % 4)
    blocks_at = HVPS_HEADER_SIZE + len(table)
    data_at = blocks_at + HVPS_BLOCK.size * len(entries)
    out = HVIS_HEADER.pack(pieces, (pieces + 7) // 8, len(entries), blocks_at, data_at, raw_max, CELL_SIZES[0], levels)
    out += HVPS_TAIL.pack(len(firsts) - 1, HVPS_HEADER_SIZE) + table + b"".join(entries) + bytes(data)
    return out + bytes(-len(out) % 32)


def pieces_held(payload):
    """the memory an HVPS payload takes at run time: the section and the views' buffers (one a view, the largest raw block)"""
    raw_max = struct.unpack_from("<I", payload, 20)[0]
    return len(payload) + HVPS_VIEWS * ((raw_max + 7) & ~7)


def piece_gains(psets, sub_boxes, costs, hvis_payload, piece_lists):
    """(phase HPB) each piece cell's take beyond today's meshlet section, {level: {key: cost units}}: over every eye sub-box of
    the cell, the cost of the pieces its set hides that the meshlet section's set there (as the runtime finds it) does not
    hide whole. psets: {level: {key: hidden bytes, a byte a piece}}; piece_lists: each meshlet's pieces (HVIS's numbering)"""
    meshlet_section = Hvis(hvis_payload) if hvis_payload else None
    n = len(costs)
    # (a byte of the bit set at a time: the cost of each of its 256 values, at each byte position)
    tables = []
    for b in range(0, n, 8):
        row = [0.0] * 256
        for v in range(256):
            row[v] = sum(costs[b + i] for i in range(8) if v >> i & 1 and b + i < n)
        tables.append(row)

    def cost_of(x):
        total, b = 0.0, 0
        while x:
            total += tables[b][x & 255]
            x >>= 8
            b += 1
        return total

    def as_int(hidden):
        return int.from_bytes(set_bits([not h for h in hidden]), "little")
    # (the meshlet section's set at each sub-box: the pieces of the meshlets it hides; by 0.5 wu cell, its sets and their weights)
    shown_of = {}
    by_cell = defaultdict(lambda: defaultdict(int))
    for k in sub_boxes:
        bits = None
        if meshlet_section:
            eye = [(c + 0.5) * SUB_BOX for c in k]
            bits = meshlet_section.lookup(eye)
        if bits not in shown_of:
            hidden_pieces = 0
            if bits is not None:
                for m, pieces in enumerate(piece_lists):
                    if not bits[m >> 3] >> (m & 7) & 1:
                        for p in pieces:
                            hidden_pieces |= 1 << p
            shown_of[bits] = ~hidden_pieces
        by_cell[tuple(c // 4 for c in k)][bits] += 1
    out = {}
    for level, cells in psets.items():
        per = 1 << (2 - level)          # (0.5 wu cells a side of the level's cell)
        out[level] = {}
        groups = defaultdict(list)
        for q in by_cell:
            groups[tuple(c // per for c in q)].append(q)
        for key, hidden in cells.items():
            h = as_int(hidden)
            total = 0.0
            for q in groups.get(key, ()):
                for bits, weight in by_cell[q].items():
                    total += weight * cost_of(h & shown_of[bits])
            out[level][key] = total
    return out


def choose(sets, sub_boxes, costs, budget, extra=None, meshlets=None, gains=None, packer=None, measure=len):
    """the cells inside the budget, from the coarse end: 2 wu everywhere, then cells split into their eight children (2 into
    1 wu, 1 into 0.5 wu), the most gain a new cell first, while the packed section fits. A split's gain: the meshlet cost
    its children hide beyond the parent, each child weighted by its eye sub-boxes (the share of eye places in it). A split
    that gains nothing is not made. Returns (chosen, masks, report). Phase HPB: gains {level: {key: take}}, each cell's take
    over its eye places (a split's gain: its children's less its own), in place of the costs'; packer(chosen, masks) the
    section's payload, in place of pack's; measure(payload) what the budget holds it to (the bytes, or with its buffers)"""
    if packer is None:
        def packer(chosen_, masks_):
            return pack(chosen_, masks_, meshlets, extra)
    import heapq
    bits = {level: {k: set_bits(v) for k, v in sets[level].items()} for level in sets}
    masks = quarter_masks(sub_boxes)
    under = {level: defaultdict(int) for level in range(3)}
    for k in sub_boxes:
        for level, size in enumerate(CELL_SIZES):
            per = round(size / SUB_BOX)
            under[level][tuple(c // per for c in k)] += 1
    children = {level: defaultdict(list) for level in (0, 1)}
    for level in (1, 2):
        for k in sets[level]:
            children[level - 1][tuple(c // 2 for c in k)].append(k)
    hidden_cost = {level: {k: sum(c for c, x in zip(costs, h) if x) for k, h in sets[level].items()} for level in sets} \
        if gains is None else None

    def split_gain(level, k):
        kids = children[level].get(k, [])
        if not kids:
            return 0.0, kids
        if gains is not None:
            return sum(gains[level + 1][c] for c in kids) - gains[level][k], kids
        base = hidden_cost[level][k]
        return sum((hidden_cost[level + 1][c] - base) * under[level + 1].get(c, 0) for c in kids), kids
    chosen = {(0, k): bits[0][k] for k in sets[0]}
    heap = []
    for k in sets[0]:
        gain, kids = split_gain(0, k)
        if gain > 0:
            heapq.heappush(heap, (-gain / len(kids), 0, k))
    meshlets = len(costs) if meshlets is None else meshlets
    size = measure(packer(chosen, masks))
    made = {0: 0, 1: 0}
    total_gain = {0: 0.0, 1: 0.0}
    step = 64
    while heap:
        batch = [heapq.heappop(heap) for _ in range(min(step, len(heap)))]
        trial = dict(chosen)
        for _, level, k in batch:
            del trial[(level, k)]
            for c in children[level][k]:
                trial[(level + 1, c)] = bits[level + 1][c]
        trial_size = measure(packer(trial, masks))
        if trial_size > budget:
            if len(batch) == 1:
                break
            for item in batch:
                heapq.heappush(heap, item)
            step = max(1, len(batch) // 4)
            continue
        chosen, size = trial, trial_size
        for _, level, k in batch:
            made[level] += 1
            total_gain[level] += split_gain(level, k)[0]
            if level == 0:
                for c in children[0][k]:
                    gain, kids = split_gain(1, c)
                    if gain > 0:
                        heapq.heappush(heap, (-gain / len(kids), 1, c))
    full = {level: sum(max(0.0, split_gain(level, k)[0]) for k in sets[level]) for level in (0, 1)}
    report = dict(cells_2wu=sum(1 for level, k in chosen if level == 0), cells_1wu=sum(1 for level, k in chosen if level == 1),
                  cells_05wu=sum(1 for level, k in chosen if level == 2), split_2wu=made[0], split_1wu=made[1],
                  share_of_1wu_gain=round(total_gain[0] / full[0], 3) if full[0] else 1.0,
                  share_of_05wu_gain=round(total_gain[1] / full[1], 3) if full[1] else 1.0, bytes=size, budget=budget)
    return chosen, masks, report


class Hvis:
    """the HVIS section read as the runtime reads it (FORMAT.md): a block inflated when asked, a cell found 0.5 wu first"""

    def __init__(self, payload, pieces=False):
        (self.meshlets, self.set_bytes, count, blocks_at, self.data_at, self.raw_max, size0,
         self.levels) = HVIS_HEADER.unpack_from(payload, 0)
        self.extra = dict.fromkeys(EXTRA_KEYS, 0)
        if self.levels & HVIS_EXTENDED:
            self.extra = dict(zip(EXTRA_KEYS, HVIS_EXT.unpack_from(payload, HVIS_HEADER.size)[:4]))
            self.levels &= ~HVIS_EXTENDED
        self.payload, self.size0, self.cache = payload, size0, {}
        self.blocks = {}
        # (phase HPB: an HVPS payload has its meshlets' table after the header, and its block entries carry the occupied slots)
        self.pieces = pieces
        entry = HVPS_BLOCK if self.pieces else HVIS_BLOCK
        self.occupied = {}
        if self.pieces:
            meshlets = HVPS_TAIL.unpack_from(payload, HVIS_HEADER.size)[0]
            self.firsts = struct.unpack_from(f"<{meshlets + 1}H", payload, HVPS_HEADER_SIZE)
        for i in range(count):
            row = entry.unpack_from(payload, blocks_at + entry.size * i)
            level, cells, bx, by, bz, offset, size = row[:7]
            self.blocks[(level, bx, by, bz)] = (cells, offset, size)
            if self.pieces:
                self.occupied[(level, bx, by, bz)] = row[7] | row[8] << 32

    def block(self, key):
        if key not in self.cache:
            cells, offset, size = self.blocks[key]
            at = self.data_at + offset
            raw = zlib.decompressobj(-HVIS_WINDOW_BITS).decompress(self.payload[at:at + size])
            if len(raw) > self.raw_max:
                raise ValueError(f"HVIS block {key}: {len(raw)} bytes past raw_max {self.raw_max}")
            occupied = struct.unpack_from("<Q", raw, 0)[0]
            entries, at2 = {}, 8
            for slot in range(64):
                if occupied >> slot & 1:
                    entries[slot] = (struct.unpack_from("<Q", raw, at2)[0], raw[at2 + 8:at2 + 8 + self.set_bytes])
                    at2 += 8 + self.set_bytes
            if len(entries) != cells or at2 != len(raw) or (self.pieces and self.occupied[key] != occupied):
                raise ValueError(f"HVIS block {key}: its cells do not match its header")
            self.cache[key] = entries
        return self.cache[key]

    def cells(self):
        """every cell: {(level, key): (quarter mask, set bits)}"""
        out = {}
        for (level, bx, by, bz) in self.blocks:
            for slot, value in self.block((level, bx, by, bz)).items():
                s = (slot % 4, slot // 4 % 4, slot // 16)
                out[(level, (bx * 4 + s[0], by * 4 + s[1], bz * 4 + s[2]))] = value
        return out

    def lookup(self, eye):
        """the set for an eye (bits), or None (no cell, or its quarter cube not baked: draw as without the set)"""
        for level in (2, 1, 0):
            if not self.levels >> level & 1:
                continue
            size = self.size0 / (1 << level)
            key = tuple(math.floor(c / size) for c in eye)
            bkey = (level,) + tuple(k // BLOCK_SIDE for k in key)
            if bkey not in self.blocks:
                continue
            slot = sum((key[a] % BLOCK_SIDE) * BLOCK_SIDE ** a for a in range(3))
            entry = self.block(bkey).get(slot)
            if entry is None:
                continue
            q = [min(3, math.floor((eye[a] - key[a] * size) / (size / 4))) for a in range(3)]
            mask, bits = entry
            return bits if mask >> (q[0] + 4 * q[1] + 16 * q[2]) & 1 else None
        return None


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))

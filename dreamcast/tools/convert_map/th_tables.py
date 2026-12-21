"""The hidden transparent pieces' tables, written by the converter (phase CM4-T, an internal note
transparents.md, an internal note section 4.1 A2). Campaign maps only.

dc_transparent_hidden.c's th_make builds, at a BSP's first transparent draw, per transparent structure surface its unit
(surfaces joined by shared vertices), its cluster (from the subclusters' references) and per unit its bounding sphere,
triangle count and, for glass, its pane's pieces. They follow the BSP alone, so the converter writes them into the BSP
part, in the structure_bsp's `pathfinding_edges[]` block (nothing reads it: level_measure lists it as dropped) as a
byte block the runtime reads in place; the heap's copy goes (about 52 KB at b30 whole).

This is dc_transparent_hidden.c's code ported rule for rule: th_material_units (units by shared vertices, TH_CELL 0),
the spheres (a box's, a hair over), th_pane_make (phase GW's panes), and th_make's cluster pass. The floats are the
runtime's single-precision ops, each rounded to float (`f32`); the runtime checks them against its own build
(HALO_DC_PROBE_CM4T_CHECK).

The block (little endian, 4-aligned sections):
    u32 magic THT1, u32 flags (bit 0: panes are in it), u32 S surfaces, u32 U units, u32 P panes, u32 R ranges
    R x (u32 first surface, u32 count)          the transparent materials in th_make's order
    U x 4 float                                 the units' spheres (x, y, z, radius)
    P x (8 x 4 float, i32 count)                the panes' pieces' spheres (132 bytes a pane)
    S x i16                                     each surface's unit
    S x i16                                     each surface's cluster (-1 none, -3 shared)
    U x i16                                     each unit's pane (-1 none)
    U x u8                                      each unit's triangles (to 255)
    (padding to 4)
"""

import math
import struct

from . import geometry as G
from .glow_bake import CLUSTER_SIZE, CLUSTER_SUBCLUSTERS, SBSP_CLUSTERS, SUBCLUSTER_SIZE, SUBCLUSTER_SURFACES
from .xbox_map import group_name

MAGIC = 0x31544854          # "THT1"
FLAG_PANES = 1
SBSP_PATHFINDING_EDGES = 0x1F0
# (the tag schema's bound for the block, collision BSP edges: tag_schema_collision.c)
BLOCK_MAXIMUM = 262144

TRANSPARENT = {"schi", "scex", "sotr", "swat", "sgla", "smet", "spla"}
GLASS = {"sgla"}
TH_CLUSTERS = 1024
TH_PANE_PIECES = 8
UNITS_MOST = 0x7FFF

_F32_MAX = 3.4028235677973366e38


def f32(x: float) -> float:
    """x rounded to a single float (the runtime's float arithmetic: each operation rounded)"""
    if x != x:
        return x
    if abs(x) > _F32_MAX:
        return math.inf if x > 0 else -math.inf
    return struct.unpack("<f", struct.pack("<f", x))[0]


F_1E30 = f32(1e30)
F_1E6 = f32(1e-6)
F_HALF = f32(0.5)
F_1001 = f32(1.001)
F_0001 = f32(0.001)
F_PIECE = f32(1.5)


class Skip(Exception):
    """a BSP whose tables are not written (the runtime builds them)"""


def _mul(a, b):
    return f32(a * b)


def _sum3(a, b, c):
    return f32(f32(a + b) + c)


def _sphere_radius(dx, dy, dz):
    # (0.5f * sqrtf(dx * dx + dy * dy + dz * dz) * 1.001f + 0.001f)
    return f32(f32(f32(F_HALF * f32(math.sqrt(_sum3(_mul(dx, dx), _mul(dy, dy), _mul(dz, dz))))) * F_1001) + F_0001)


def _root(parent, a):
    while parent[a] != a:
        parent[a] = parent[parent[a]]
        a = parent[a]
    return a


def material_units(surfaces, positions, vertex_count):
    """th_material_units for one material: surfaces: the material's (v0, v1, v2) in order; positions: its vertices'
    (x, y, z) floats. Returns (owner: each surface's unit, local, units, spheres)"""
    count = len(surfaces)
    parent = list(range(count))
    owner_of_vertex = {}
    for s, triangle in enumerate(surfaces):
        for vertex in triangle:
            if vertex >= vertex_count:
                continue
            if vertex not in owner_of_vertex:
                owner_of_vertex[vertex] = s
            else:
                parent[_root(parent, s)] = _root(parent, owner_of_vertex[vertex])
    # (a unit: a joined piece; numbered in the order the surfaces first meet it; TH_CELL 0)
    unit_of_root = {}
    owner = []
    for s in range(count):
        root = _root(parent, s)
        if root not in unit_of_root:
            unit_of_root[root] = len(unit_of_root)
        owner.append(unit_of_root[root])
    units = len(unit_of_root)
    boxes = [[F_1E30, F_1E30, F_1E30, -F_1E30, -F_1E30, -F_1E30] for _ in range(units)]
    triangles = [0] * units
    for s, triangle in enumerate(surfaces):
        unit = owner[s]
        box = boxes[unit]
        if triangles[unit] < 255:
            triangles[unit] += 1
        for vertex in triangle:
            if vertex >= vertex_count:
                continue
            position = positions[vertex]
            for axis in range(3):
                if position[axis] < box[axis]:
                    box[axis] = position[axis]
                if position[axis] > box[axis + 3]:
                    box[axis + 3] = position[axis]
    spheres = []
    for box in boxes:
        dx, dy, dz = f32(box[3] - box[0]), f32(box[4] - box[1]), f32(box[5] - box[2])
        spheres.append((f32(F_HALF * f32(box[0] + box[3])), f32(F_HALF * f32(box[1] + box[4])),
                        f32(F_HALF * f32(box[2] + box[5])), _sphere_radius(dx, dy, dz)))
    return owner, units, spheres, triangles


def pane_make(surfaces, positions, vertex_count, owner, unit):
    """th_pane_make: the unit's pieces' spheres, [] where it makes none (its `return`s)"""
    first = next((s for s in range(len(surfaces)) if owner[s] == unit), None)
    if first is None:
        return []
    best, best_box, best_area = None, None, F_1E30
    for edge in range(3):
        p = []
        for corner in range(3):
            vertex = surfaces[first][corner]
            if vertex >= vertex_count:
                return []
            p.append(positions[vertex])
        e1 = [f32(p[(edge + 1) % 3][axis] - p[edge][axis]) for axis in range(3)]
        e2 = [f32(p[(edge + 2) % 3][axis] - p[edge][axis]) for axis in range(3)]
        n = [f32(_mul(e1[1], e2[2]) - _mul(e1[2], e2[1])), f32(_mul(e1[2], e2[0]) - _mul(e1[0], e2[2])),
             f32(_mul(e1[0], e2[1]) - _mul(e1[1], e2[0]))]
        length = f32(math.sqrt(_sum3(_mul(n[0], n[0]), _mul(n[1], n[1]), _mul(n[2], n[2]))))
        if length < F_1E6:
            return []
        n = [f32(c / length) for c in n]
        length = f32(math.sqrt(_sum3(_mul(e1[0], e1[0]), _mul(e1[1], e1[1]), _mul(e1[2], e1[2]))))
        if length < F_1E6:
            continue
        u = [f32(c / length) for c in e1]
        v = [f32(_mul(n[1], u[2]) - _mul(n[2], u[1])), f32(_mul(n[2], u[0]) - _mul(n[0], u[2])),
             f32(_mul(n[0], u[1]) - _mul(n[1], u[0]))]
        frame = [u, v, n]
        box = [F_1E30, F_1E30, F_1E30, -F_1E30, -F_1E30, -F_1E30]
        for s in range(len(surfaces)):
            if owner[s] != unit:
                continue
            for corner in range(3):
                vertex = surfaces[s][corner]
                if vertex >= vertex_count:
                    continue
                q = positions[vertex]
                for axis in range(3):
                    d = _sum3(_mul(frame[axis][0], q[0]), _mul(frame[axis][1], q[1]), _mul(frame[axis][2], q[2]))
                    box[axis] = d if d < box[axis] else box[axis]
                    box[axis + 3] = d if d > box[axis + 3] else box[axis + 3]
        area = _mul(f32(box[3] - box[0]), f32(box[4] - box[1]))
        if area < best_area:
            best_area = area
            best = [list(row) for row in frame]
            best_box = list(box)
    if best_area >= f32(1e29):
        return []
    extent = [f32(best_box[axis + 3] - best_box[axis]) for axis in range(3)]
    cells = []
    for axis in range(3):
        c = int(math.ceil(f32(extent[axis] / F_PIECE)))
        cells.append(c if c >= 1 else 1)
    while cells[0] * cells[1] * cells[2] > TH_PANE_PIECES:
        longest = (0 if cells[0] >= cells[2] else 2) if cells[0] >= cells[1] else (1 if cells[1] >= cells[2] else 2)
        cells[longest] -= 1
    pieces = []
    for i in range(cells[0]):
        for j in range(cells[1]):
            for k in range(cells[2]):
                index = (i, j, k)
                half = [f32(f32(F_HALF * extent[axis]) / float(cells[axis])) for axis in range(3)]
                local = [f32(best_box[axis] + _mul(f32(f32(2.0 * index[axis]) + 1.0), half[axis])) for axis in range(3)]
                sphere = [_sum3(_mul(best[0][axis], local[0]), _mul(best[1][axis], local[1]),
                                _mul(best[2][axis], local[2])) for axis in range(3)]
                radius = f32(f32(f32(math.sqrt(_sum3(_mul(half[0], half[0]), _mul(half[1], half[1]),
                                                     _mul(half[2], half[2])))) * F_1001) + F_0001)
                pieces.append((sphere[0], sphere[1], sphere[2], radius))
    return pieces


def bsp_tables(reader, region, with_panes=True):
    """the tables of one structure BSP (region: its index in the reader's), or None where it has no transparent
    material; raises Skip where the runtime must build them. Returns the block's bytes"""
    data = reader.data
    file_offset, base, _ = reader.regions[region]
    root = file_offset + G.u32(data, file_offset) - base
    surfaces_all = [struct.unpack_from("<3H", data, at) for at in reader.block(region, root + G.SBSP_SURFACES, 6)]
    ranges = []      # (first, count, offset)
    owners, clusters_of, spheres, triangles, pane_of, panes = [], [], [], [], [], []
    total = 0
    for lightmap in reader.block(region, root + G.SBSP_LIGHTMAPS, G.LIGHTMAP_SIZE):
        for material in reader.block(region, lightmap + G.LIGHTMAP_MATERIALS, G.MATERIAL_SIZE):
            shader = reader.tag(G.u32(data, material + G.MATERIAL_SHADER))
            group = group_name(shader.group) if shader else ""
            first, count = G.i32(data, material + G.MATERIAL_FIRST_SURFACE), G.i32(data, material + G.MATERIAL_SURFACE_COUNT)
            vertex_count = G.i32(data, material + G.MATERIAL_VERTICES + G.BUFFER_COUNT)
            if group not in TRANSPARENT or count <= 0 or vertex_count <= 0:
                continue
            if first < 0 or first + count > len(surfaces_all):
                raise Skip(f"a transparent material's surfaces {first}+{count} past the BSP's {len(surfaces_all)}")
            try:
                vertices_at = reader.buffer_data(region, material + G.MATERIAL_VERTICES)
            except ValueError as problem:
                raise Skip(str(problem))
            if vertices_at + 32 * vertex_count > len(data):
                raise Skip("a transparent material's vertices past the map")
            positions = [struct.unpack_from("<3f", data, vertices_at + 32 * index) for index in range(vertex_count)]
            surfaces = surfaces_all[first:first + count]
            owner, units, material_spheres, material_triangles = material_units(surfaces, positions, vertex_count)
            first_unit = len(spheres)
            if first_unit + units > UNITS_MOST:
                raise Skip(f"{first_unit + units} units, more than {UNITS_MOST}")
            ranges.append((first, count, total))
            owners += [first_unit + unit for unit in owner]
            spheres += material_spheres
            triangles += material_triangles
            pane_of += [-1] * units
            if with_panes and group in GLASS:
                for unit in range(units):
                    pieces = pane_make(surfaces, positions, vertex_count, owner, unit)
                    if pieces:
                        pane_of[first_unit + unit] = len(panes)
                        panes.append(pieces)
            total += count
    if not ranges:
        return None
    # (each surface's cluster, from the subclusters' references: th_make's pass)
    cluster = [-1] * total
    marked = False
    cluster_count = 0
    for cluster_index, cluster_at in enumerate(reader.block(region, root + SBSP_CLUSTERS, CLUSTER_SIZE)):
        cluster_count += 1
        if cluster_index >= TH_CLUSTERS:
            break
        for subcluster in reader.block(region, cluster_at + CLUSTER_SUBCLUSTERS, SUBCLUSTER_SIZE):
            for reference in reader.block(region, subcluster + SUBCLUSTER_SURFACES, 4):
                surface = struct.unpack_from("<i", data, reference)[0]
                if surface & 0x70000000:
                    # (the converter's marks on a reference: which the runtime reads depends on its build)
                    marked = True
                low, high = 0, len(ranges)
                while low < high:
                    middle = (low + high) // 2
                    if surface < ranges[middle][0]:
                        high = middle
                    elif surface >= ranges[middle][0] + ranges[middle][1]:
                        low = middle + 1
                    else:
                        slot = ranges[middle][2] + surface - ranges[middle][0]
                        old = cluster[slot]
                        cluster[slot] = -3 if (old >= 0 and old != cluster_index) or old == -3 else cluster_index
                        break
    if marked:
        raise Skip("a subcluster reference carries the converter's marks (bits 28-30)")
    out = bytearray()
    out += struct.pack("<6I", MAGIC, FLAG_PANES if with_panes else 0, total, len(spheres), len(panes), len(ranges))
    for first, count, _ in ranges:
        out += struct.pack("<II", first, count)
    for sphere in spheres:
        out += struct.pack("<4f", *sphere)
    for pane in panes:
        flat = [c for sphere in pane for c in sphere] + [0.0] * (4 * (TH_PANE_PIECES - len(pane)))
        out += struct.pack("<32fi", *flat, len(pane))
    out += struct.pack(f"<{total}h", *owners)
    out += struct.pack(f"<{total}h", *cluster)
    out += struct.pack(f"<{len(spheres)}h", *pane_of)
    out += bytes(triangles)
    out += bytes(-len(out) % 4)
    if len(out) > BLOCK_MAXIMUM:
        raise Skip(f"{len(out)} bytes, past the block's bound")
    return bytes(out)


def parse(block: bytes) -> dict:
    """a block's tables, for the checks and the reports"""
    magic, flags, total, units, panes, ranges = struct.unpack_from("<6I", block, 0)
    if magic != MAGIC:
        raise ValueError("not a THT1 block")
    at = 24
    out = {"flags": flags, "surfaces": total, "units": units, "panes": panes}
    out["ranges"] = [struct.unpack_from("<II", block, at + 8 * i) for i in range(ranges)]
    at += 8 * ranges
    out["spheres"] = [struct.unpack_from("<4f", block, at + 16 * i) for i in range(units)]
    at += 16 * units
    out["panes_table"] = []
    for i in range(panes):
        values = struct.unpack_from("<32fi", block, at + 132 * i)
        out["panes_table"].append([values[4 * j:4 * j + 4] for j in range(values[32])])
    at += 132 * panes
    out["unit"] = list(struct.unpack_from(f"<{total}h", block, at))
    at += 2 * total
    out["cluster"] = list(struct.unpack_from(f"<{total}h", block, at))
    at += 2 * total
    out["pane"] = list(struct.unpack_from(f"<{units}h", block, at))
    at += 2 * units
    out["tris"] = list(block[at:at + units])
    return out


def stage(xmap, rebuild, walk, log=print, panes=True):
    """a campaign map's BSPs: each one's block written into `pathfinding_edges[]` (an insert at the region's end, the
    block's count and address patched). Returns {region: bytes}"""
    reader = G.Reader(xmap)
    written = {}
    for region in range(1, len(reader.regions)):
        file_offset, base, size = reader.regions[region]
        root = file_offset + G.u32(xmap.data, file_offset) - base
        header = root + SBSP_PATHFINDING_EDGES
        if G.i32(xmap.data, header) != 0:
            log(f"trim: th tables: bsp {region - 1}: pathfinding_edges[] is not empty, none written")
            continue
        try:
            block = bsp_tables(reader, region, with_panes=panes)
        except Skip as problem:
            log(f"trim: th tables: bsp {region - 1}: none written ({problem})")
            continue
        if block is None:
            continue
        insert = rebuild.insert(region, walk.regions[region].size, block, alignment=4, why="th tables")
        at = header - file_offset
        rebuild.patch(region, at, struct.pack("<i", len(block)))
        rebuild.pointers.add((region, at + 4))
        rebuild.retarget(region, at + 4, insert, 0)
        written[region] = block
        parsed = parse(block)
        log(f"trim: th tables: bsp {region - 1}: {parsed['surfaces']} surfaces, {parsed['units']} units, "
            f"{parsed['panes']} panes, {len(block)} bytes")
    return written

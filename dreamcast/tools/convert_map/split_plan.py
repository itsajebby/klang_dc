"""Where each campaign BSP would have to be cut into smaller pieces to fit a
stock 16 MB Dreamcast, and what each cut would cross.

    convert_map split-plan MAP... [--budget MB ...] [--markdown] [--json OUT] [--trim-lod N] [--no-animations]

MAP is an Xbox map, packed as on the disc or unpacked. --budget is what a
piece's tag data and its loaded BSP share, in MiB (5.855 by default; several
may be given, and each gets its own plan).

The sizes are level_measure.py's best gameplay-neutral compression:
- the BSP: render vertices as 20-byte vertex chunks, the collision BSP
  packed exactly, the structure's other blocks narrowed (level_measure.best);
- the tag data: split_measure's trims (LOD low, 256 free script nodes, the
  encoded animations, no detail objects), then the sounds' slim
  permutations and streamed mouth data, the models' 16-byte vertices, the
  collision models packed, a per-piece scenario and tag names only where
  the game looks a tag up by name (level_measure.part_row).

**The model.** A BSP is its clusters, joined by its cluster portals. Each
cluster's compressed bytes are:
- render: the vertex chunks of the vertices its subclusters' surfaces use
  (a vertex two pieces use is in both);
- collision: the packed collision BSP's bytes, by the share of the
  collision surfaces its leaves reach (through each leaf's 2D BSPs);
- the rest of the structure (triangles, leaves, nodes, surface references,
  pathfinding and so on): by its share of the leaves.

A piece is a connected set of one BSP's clusters. Its tags are the closure,
through every tag reference the schemas list, of:
- the mission's floor: the globals (less matg's unread lists), the
  scenario and its references that aren't per placement, the ui\\ tags,
  the scripts anchored nowhere and the conversations no script starts;
- what is placed in its clusters: the palette entries of its placements
  and decals, the actors of the encounters whose squads' starting
  locations or firing positions are in it, the AI animations of the command
  lists whose points are, and the tags of the scripts (and their
  conversations) that name something in it;
- the BSP's own references, cut to the piece: the shaders of the materials
  its surfaces use and of the collision materials its collision surfaces
  use, its clusters' predicted resources and skies, and the BSP-wide ones
  (the lightmap bitmaps, fog, sound palettes, lens flares).

(split_measure's parts also root the scenario's structure_bsp references,
so every part carries every BSP's shaders and predicted resources. Here
only the piece's own BSP is rooted; the report gives both.)

Something placed is put to a cluster as split_measure puts it to a BSP:
its point in a leaf of the collision BSP (raised up to one world unit for
something on the floor), and the leaf's cluster. Something that names no
place (an encounter with no positions, a script that only switches BSP)
goes in every piece of its BSP; something in no BSP, in every piece.

**The cut.** The fewest pieces are found by merging clusters across the
portals that would be worst to cut first (a Kruskal merge under the
budget), over several orders, then by emptying the smallest piece into its
neighbours where they have room. How bad a portal is to cut:
- its area (a doorway is small, an open field large);
- the encounters with positions on both sides;
- vehicles: a portal a warthog fits through, in a BSP with vehicles;
- what each side sees of the other (the PVS), which a seamless cut must
  carry as overlap or hide behind a door.

For each cut it reports the portals' positions and sizes, what is near
them (trigger volumes, encounters, cutscene flags, doors and lifts,
scenery), and what would cross: vehicles, encounters, scripts naming both
sides, allies the scripts make follow, and whether the portal is a floor
or ceiling (a drop or a lift: possibly one way).
"""

import dataclasses
import json
import math
import random
import re
import struct
import time
from collections import Counter, defaultdict

from . import geometry
from . import level_measure as lm
from . import split_measure as sm
from .xbox_map import group_name

MB = 1048576.0
WORLD_UNIT_METRES = 3.048
DEFAULT_BUDGETS = (lm.DEFAULT_AVAILABLE / lm.MB,)       # 5.855 MiB
NEAR = 6.0                  # world units: what counts as near a cut (18 m)
TRIALS = 48
DETAIL_LIMIT = 12          # pieces past which a BSP's cuts aren't listed one by one

# HaloScript functions (hs.c's hs_function_table order; the Xbox's matches:
# switch_bsp is 264 in both, as split_measure reads it)
HS_FUNCTIONS = {
    32: "volume_test_objects", 33: "volume_test_objects_all", 34: "object_teleport", 38: "object_create",
    39: "object_destroy", 106: "unit_set_enterable_by_player", 107: "unit_enter_vehicle", 116: "vehicle_load_magic",
    117: "vehicle_unload", 139: "device_set_position", 158: "ai_attach", 161: "ai_place", 182: "ai_migrate",
    183: "ai_migrate_and_speak", 193: "ai_go_to_vehicle", 196: "ai_exit_vehicle", 207: "ai_command_list",
    230: "ai_follow_target_players", 231: "ai_follow_target_unit", 232: "ai_follow_target_ai",
    234: "ai_conversation", 246: "camera_set", 264: "switch_bsp", 294: "cinematic_start",
}
VEHICLE_FUNCTIONS = {34, 106, 107, 116, 117, 193, 196}
FOLLOW_FUNCTIONS = {158, 182, 183, 230, 231, 232}

# scenario blocks this module reads beyond split_measure's
OBJECT_NAMES, OBJECT_NAME_SIZE = 0x204, 0x24
PLAYERS, PLAYER_SIZE = 0x354, 0x34
FIRING_POSITIONS, FIRING_POSITION_SIZE = 0x98, 0x18
COMMAND_POINTS, COMMAND_POINT_SIZE = 0x3C, 0x14
ENCOUNTER_TEAM = 0x24
TEAMS = ["default", "player", "human", "covenant", "flood", "sentinel", "unused6", "unused7", "unused8", "unused9"]
ALLY_WORDS = ("marine", "keyes", "crewman", "pilot", "johnson", "captain", "bisenti", "mendoza", "jenkins")
# structure_bsp
SBSP_LEAVES, SBSP_CLUSTERS, SBSP_PORTALS = 0xE0, 0x134, 0x154
PORTAL_VERTICES = 0x34
CLUSTER_PREDICTED = 0x28
SUBCLUSTER_SIZE, SUBCLUSTER_SURFACES = lm.SUBCLUSTER_SIZE, lm.SUBCLUSTER_SURFACES
CHUNK_HEADER = 32
CHUNK_TABLE_ENTRY = 4


def mb(value) -> str:
    return f"{value / MB:.2f}"


def bits_of(value: int):
    while value:
        low = value & -value
        yield low.bit_length() - 1
        value ^= low


def bitset(items) -> int:
    out = 0
    for i in items:
        out |= 1 << i
    return out


def fmt_point(p) -> str:
    return f"({p[0]:.1f}, {p[1]:.1f}, {p[2]:.1f})"


def distance(a, b) -> float:
    return math.sqrt(sum((a[i] - b[i]) ** 2 for i in range(3)))


DRIVABLE = ("warthog", "rwarthog", "mp_warthog", "scorpion", "ghost", "banshee")


def drivable(row) -> bool:
    """a vehicle the player can drive across a cut: not a cinematic copy
    (its type says cinematic, or its name is a cutscene's: x10_..., c40_...)"""
    kind = leaf_name(row["type"]).lower()
    if "cinematic" in row["type"].lower() or kind not in DRIVABLE:
        return False
    return not re.match(r"^[xc]\d\d_", row["name"] or "")


def leaf_name(tag_name: str) -> str:
    parts = tag_name.split("\\")
    return parts[-1] if len(parts) < 2 or parts[-1] != parts[-2] else parts[-1]


# ---------- one BSP, as its clusters

class BspModel:
    """a structure BSP's clusters: what each costs compressed, its portals,
    PVS and extent"""

    def __init__(self, mission, index, region, blocks=None):
        self.index = index
        self.mission = mission
        self.region = region
        # phase 2's GEOM blocks of this BSP by material element (None: the
        # 10-17 vertex chunks), and the sources of the materials it has none for
        self.blocks = blocks
        data = mission.data
        self.data = data
        self.bm = lm.BspMeasure(data, region, lm.Octahedral())
        reader = self.bm.reader
        root = self.bm.root
        self.root = root
        # leaves to clusters
        count, start = reader.block(root + SBSP_LEAVES, 16)
        self.leaf_cluster = [struct.unpack_from("<h", data, start + i * 16 + 8)[0] for i in range(count)] \
            if count else []
        cluster_count, cluster_start = reader.block(root + SBSP_CLUSTERS, lm.CLUSTER_SIZE)
        self.cluster_count = cluster_count
        self.cluster_start = cluster_start
        self.leaves_per_cluster = Counter(self.leaf_cluster)
        self.materials = self.bm.materials()
        self._render()
        self._collision()
        self._portals()
        self.pvs = self.bm.pvs(cluster_count) if cluster_count else []
        self._predicted()
        self._best()

    # the render vertices, per cluster and material
    def _render(self):
        data, reader, materials = self.data, self.bm.reader, self.materials
        surface_count, surface_start = reader.block(self.root + lm.SBSP_SURFACES, lm.SURFACE_SIZE)
        self.surface_count = surface_count
        surfaces = list(struct.iter_unpack("<3H", data[surface_start:surface_start + surface_count * 6])) \
            if surface_count else []
        material_of = [-1] * surface_count
        stream = bytearray()
        stats = Counter()
        self.vertex_bytes = []          # per material: bytes a vertex takes in its chunks
        self.chunk_bytes = 0
        self.chunk_count = 0
        for mi, m in enumerate(materials):
            for s in range(m["first"], min(m["first"] + m["surfaces"], surface_count)):
                material_of[s] = mi
            at = m["at"]
            vb = data[at:at + m["vertices"] * lm.VERTEX.size] if at is not None else b""
            m["v"] = list(lm.VERTEX.iter_unpack(vb)) if vb else []
            if m["lightmap_vertices"] and at is not None:
                lm_at = at + m["vertices"] * lm.VERTEX.size
                m["l"] = list(lm.LIGHTMAP_VERTEX.iter_unpack(data[lm_at:lm_at + m["lightmap_vertices"] * 8]))
            else:
                m["l"] = None
            m["qp"] = [(lm.grid(v[0], lm.POSITION_STEP), lm.grid(v[1], lm.POSITION_STEP),
                        lm.grid(v[2], lm.POSITION_STEP)) for v in m["v"]]
            m["qt"] = [(lm.grid(v[6], lm.UV_STEP), lm.grid(v[7], lm.UV_STEP)) for v in m["v"]]
            n = len(m["v"])
            total = 0
            chunks = 0
            if self.blocks is None:
                for first in range(0, n, lm.MESHLET_VERTICES):
                    order = list(range(first, min(n, first + lm.MESHLET_VERTICES)))
                    before = len(stream)
                    self.bm.write(stream, m, mi, [], stats, order)
                    total += len(stream) - before
                    chunks += 1
                    del stream[:]
                self.chunk_bytes += total
                self.chunk_count += chunks
                self.vertex_bytes.append((total - CHUNK_HEADER * chunks) / n if n else 0)
            else:
                # the material without a block keeps the Xbox's compressed vertices
                self.vertex_bytes.append(m["size"] / n if n else 0)
        self.material_of = material_of
        # the materials phase 2's blocks cover: bytes a triangle (the block's
        # header, vertices, strips, surface list and vertex map spread over its
        # triangles), and which of the material's surfaces are triangles in it
        self.geom_material = {}
        if self.blocks is not None:
            for mi, m in enumerate(materials):
                block = self.blocks.get(m["element"])
                if block is not None and block.source.triangles:
                    self.geom_material[mi] = (len(block.data) / len(block.source.triangles),
                                              bitset(block.source.surfaces))
        # the clusters' surfaces (their subclusters'), and the vertices they use
        self.cluster_surfaces = []
        self.cluster_tris = []              # per cluster: {material: bitset of its surfaces (from the material's first)}
        self.cluster_vertices = []          # per cluster: {material: bitset of its vertices}
        self.cluster_points = []
        self.subcluster_indices = 0
        for c in range(self.cluster_count):
            cluster = self.cluster_start + c * lm.CLUSTER_SIZE
            seen = set()
            scount, sstart = self.bm.reader.block(cluster + lm.CLUSTER_SUBCLUSTERS, SUBCLUSTER_SIZE)
            for s in range(scount):
                icount, istart = self.bm.reader.block(sstart + s * SUBCLUSTER_SIZE + SUBCLUSTER_SURFACES, 4)
                self.subcluster_indices += icount
                if icount:
                    for (surface,) in struct.iter_unpack("<i", data[istart:istart + icount * 4]):
                        if 0 <= surface < surface_count and material_of[surface] >= 0:
                            seen.add(surface)
            per_material = defaultdict(set)
            per_surface = defaultdict(set)
            for surface in seen:
                mi = material_of[surface]
                per_surface[mi].add(surface - materials[mi]["first"])
                for v in surfaces[surface]:
                    if v < len(materials[mi]["v"]):
                        per_material[mi].add(v)
            self.cluster_surfaces.append(seen)
            self.cluster_tris.append({mi: bitset(ss) for mi, ss in per_surface.items()})
            self.cluster_vertices.append({mi: bitset(vs) for mi, vs in per_material.items()})
            points = [materials[mi]["v"][v][0:3] for mi, vs in per_material.items() for v in vs]
            self.cluster_points.append(points)
        self.cluster_box = []
        self.cluster_centre = []
        for points in self.cluster_points:
            if points:
                low = tuple(min(p[i] for p in points) for i in range(3))
                high = tuple(max(p[i] for p in points) for i in range(3))
            else:
                low = high = (0.0, 0.0, 0.0)
            self.cluster_box.append((low, high))
            self.cluster_centre.append(tuple((low[i] + high[i]) / 2 for i in range(3)))
        # free the vertex lists (the chunks are sized)
        for m in materials:
            m["qp"] = m["qt"] = None
            m["l"] = None

    # the collision surfaces each cluster's leaves reach
    def _collision(self):
        data, reader = self.data, self.bm.reader
        count, start = reader.block(self.root + lm.SBSP_COLLISION_BSP, lm.COLLISION_ELEMENT)
        self.collision_blocks = lm.pack_collision(data, reader, start) if count else {}
        self.collision_today = lm.collision_total(self.collision_blocks, "bytes") if count else 0
        self.collision_packed = lm.collision_total(self.collision_blocks, "packed") if count else 0
        self.cluster_collision = [0] * self.cluster_count
        self.collision_surface_count = 0
        self.collision_materials_of = []
        if not count:
            return
        lcount, lstart = reader.block(start + 0x18, 8)
        rcount, rstart = reader.block(start + 0x24, 8)
        ncount, nstart = reader.block(start + 0x30, 20)
        scount, sstart = reader.block(start + 0x3C, 12)
        self.collision_surface_count = scount
        self.collision_materials_of = [struct.unpack_from("<h", data, sstart + i * 12 + 10)[0] for i in range(scount)]
        nodes = [struct.unpack_from("<ii", data, nstart + i * 20 + 12) for i in range(ncount)]
        refs = [struct.unpack_from("<ii", data, rstart + i * 8) for i in range(rcount)]

        def reach(root, out):
            todo = [root]
            while todo:
                n = todo.pop()
                if n == -1:
                    continue
                if n < 0:
                    s = n & 0x7FFFFFFF
                    if s < scount:
                        out.add(s)
                    continue
                if n < ncount:
                    todo.extend(nodes[n])

        per_cluster = defaultdict(set)
        for leaf in range(lcount):
            _, ref_count, first = struct.unpack_from("<Hhi", data, lstart + leaf * 8)
            cluster = self.leaf_cluster[leaf] if leaf < len(self.leaf_cluster) else -1
            if cluster < 0:
                continue
            for r in range(first, first + max(0, ref_count)):
                if 0 <= r < rcount:
                    reach(refs[r][1], per_cluster[cluster])
        self.cluster_collision = [bitset(per_cluster.get(c, ())) for c in range(self.cluster_count)]

    def _portals(self):
        data, reader = self.data, self.bm.reader
        count, start = reader.block(self.root + SBSP_PORTALS, lm.CLUSTER_PORTAL_SIZE)
        self.portals = []
        for p in range(count):
            at = start + p * lm.CLUSTER_PORTAL_SIZE
            a, b = struct.unpack_from("<hh", data, at)
            vcount, vstart = reader.block(at + PORTAL_VERTICES, 12)
            vertices = [struct.unpack_from("<3f", data, vstart + i * 12) for i in range(vcount)]
            if not (0 <= a < self.cluster_count and 0 <= b < self.cluster_count) or a == b or not vertices:
                continue
            centre = tuple(sum(v[i] for v in vertices) / len(vertices) for i in range(3))
            # Newell's normal: its length is twice the polygon's area
            nx = ny = nz = 0.0
            for i, v in enumerate(vertices):
                w = vertices[(i + 1) % len(vertices)]
                nx += (v[1] - w[1]) * (v[2] + w[2])
                ny += (v[2] - w[2]) * (v[0] + w[0])
                nz += (v[0] - w[0]) * (v[1] + w[1])
            length = math.sqrt(nx * nx + ny * ny + nz * nz)
            area = length / 2
            normal = (nx / length, ny / length, nz / length) if length else (0.0, 0.0, 1.0)
            # its width (horizontal, in the plane) and height (the rest)
            if abs(normal[2]) > 0.9:
                xs = [v[0] for v in vertices]
                ys = [v[1] for v in vertices]
                width, height = max(xs) - min(xs), max(ys) - min(ys)
            else:
                across = (-normal[1], normal[0], 0.0)
                size = math.sqrt(across[0] ** 2 + across[1] ** 2) or 1.0
                across = (across[0] / size, across[1] / size, 0.0)
                ws = [v[0] * across[0] + v[1] * across[1] for v in vertices]
                zs = [v[2] for v in vertices]
                width, height = max(ws) - min(ws), max(zs) - min(zs)
            self.portals.append({"index": p, "clusters": (a, b), "centre": centre, "area": area, "normal": normal,
                                 "width": width, "height": height, "horizontal": abs(normal[2]) > 0.7})

    def _predicted(self):
        """the BSP's tag references, by which cluster (or material, or
        collision material) holds each: offsets in the BSP's region"""
        data, reader = self.data, self.bm.reader
        self.predicted_ranges = []      # (start, end, cluster) in region offsets
        for c in range(self.cluster_count):
            cluster = self.cluster_start + c * lm.CLUSTER_SIZE
            pcount, pstart = reader.block(cluster + CLUSTER_PREDICTED, 8)
            if pcount:
                begin = pstart - self.region.file_offset
                self.predicted_ranges.append((begin, begin + pcount * 8, c))
        self.material_ranges = []
        count, start = reader.block(self.root + lm.SBSP_LIGHTMAPS, lm.LIGHTMAP_SIZE)
        mi = 0
        for l in range(count):
            mcount, mstart = reader.block(start + l * lm.LIGHTMAP_SIZE + lm.LIGHTMAP_MATERIALS, lm.MATERIAL_SIZE)
            for k in range(mcount):
                begin = mstart + k * lm.MATERIAL_SIZE - self.region.file_offset
                self.material_ranges.append((begin, begin + lm.MATERIAL_SIZE, mi))
                mi += 1
        ccount, cstart = reader.block(self.root + 0xA4, 0x14)
        self.collision_material_ranges = []
        for k in range(ccount):
            begin = cstart + k * 0x14 - self.region.file_offset
            self.collision_material_ranges.append((begin, begin + 0x14, k))
        self.skies = [self.mission.u16(self.cluster_start + c * lm.CLUSTER_SIZE) for c in range(self.cluster_count)]

    def _best(self):
        """level_measure.best's numbers for the whole BSP, with the vertex
        chunks as the render layout"""
        labels = Counter()
        for claim in self.mission.walk.claims:
            if claim.region == self.region.index:
                label = claim.label
                if label.startswith("collision_bsp"):
                    label = "collision_bsp"
                labels[label] += claim.size
        row = {"by_block": dict(labels), "collision": self.collision_blocks,
               "narrowing": self.bm.other_blocks(self.surface_count), "triangles": self.surface_count,
               "subcluster_surface_indices": self.subcluster_indices, "meshlet_bytes": 1 << 60,
               "directory_bytes": 0, "crossing_window": 1 << 60,
               "chunks": {"bytes": self.chunk_bytes, "chunks": self.chunk_count, "directory_bytes": 0,
                          "crossing_window": 1 << 60}}
        self.today = self.mission.bsp_size(self.index)
        lm.best(row, self.today, 0, self.mission.geometry_bytes[self.index + 1] if self.blocks is not None else None)
        self.best_resident = row["best_resident"]
        self.render_resident = row["render_resident"]
        self.rest = self.best_resident - self.render_resident - self.collision_packed
        self.leaves_total = max(1, len(self.leaf_cluster))

    # ---------- a piece's BSP bytes
    def piece_bytes(self, clusters) -> dict:
        per_material = defaultdict(int)
        per_surface = defaultdict(int)
        collision = 0
        leaves = 0
        for c in clusters:
            for mi, bits in self.cluster_vertices[c].items():
                per_material[mi] |= bits
            for mi, bits in self.cluster_tris[c].items():
                per_surface[mi] |= bits
            collision |= self.cluster_collision[c]
            leaves += self.leaves_per_cluster.get(c, 0)
        render = 0
        for mi, bits in per_material.items():
            if mi in self.geom_material:
                per_triangle, valid = self.geom_material[mi]
                render += (per_surface[mi] & valid).bit_count() * per_triangle
            elif self.blocks is not None:
                render += bits.bit_count() * self.vertex_bytes[mi]
            else:
                n = bits.bit_count()
                chunks = (n + 255) // 256
                render += n * self.vertex_bytes[mi] + chunks * (CHUNK_HEADER + CHUNK_TABLE_ENTRY)
        coll = self.collision_packed * collision.bit_count() / max(1, self.collision_surface_count)
        coll_xbox = self.collision_today * collision.bit_count() / max(1, self.collision_surface_count)
        rest = self.rest * leaves / self.leaves_total
        return {"render": render, "collision": coll, "collision_xbox": coll_xbox, "rest": rest,
                "total": render + coll + rest, "materials": set(per_material), "collision_surfaces": collision}

    def exact_render(self, clusters) -> int:
        """the piece's render data as the converter would make it for the
        piece alone: each GEOM material's block built from the piece's
        triangles (the vertices renumbered, the meshlets made again, on the
        BSP's position grid), the other materials' Xbox vertices it uses.
        What piece_bytes' render estimates"""
        per_material = defaultdict(set)
        for c in clusters:
            for s in self.cluster_surfaces[c]:
                mi = self.material_of[s]
                per_material[mi].add(s - self.materials[mi]["first"])
        total = 0
        for mi, wanted in per_material.items():
            if mi not in self.geom_material:
                used = 0
                for c in clusters:
                    used |= self.cluster_vertices[c].get(mi, 0)
                total += used.bit_count() * self.vertex_bytes[mi]
                continue
            block = self.blocks[self.materials[mi]["element"]]
            source = block.source
            keep = [i for i, s in enumerate(source.surfaces) if s in wanted]
            if not keep:
                continue
            triangles = [source.triangles[i] for i in keep]
            used = sorted({v for triangle in triangles for v in triangle})
            renumber = {v: n for n, v in enumerate(used)}
            piece = dataclasses.replace(
                source, vertex_count=len(used), positions=[source.positions[v] for v in used],
                uvs=[source.uvs[v] for v in used], lightmap_uvs=[source.lightmap_uvs[v] for v in used],
                normals=[source.normals[v] for v in used] if source.normals is not None else None,
                triangles=[tuple(renumber[v] for v in triangle) for triangle in triangles],
                surfaces=[source.surfaces[i] for i in keep])
            meshlets = geometry.build_meshlets(piece.triangles, piece.surfaces, piece.positions)
            total += len(geometry.encode(piece, meshlets, block.position_step).data)
        return total

    def visible_bytes(self, seen_from, other) -> float:
        """the render bytes of the clusters of other that clusters seen_from
        see (their PVS)"""
        visible = set()
        for c in seen_from:
            if c < len(self.pvs):
                visible |= self.pvs[c] & set(other)
        return self.piece_bytes(visible)["render"] if visible else 0.0, visible


# ---------- a mission, put to clusters

class Plan:
    def __init__(self, path, options):
        began = time.time()
        keep = {}
        self.report = sm.measure(path, options, keep)
        self.mission = mission = keep["mission"]
        self.xmap, self.walk = keep["xmap"], keep["walk"]
        self.keep = keep
        self.options = options
        self.name = self.report["map"]
        self.bsp_names = self.report["bsps"]
        self.geometry = getattr(options, "geometry", True)
        self.blocks = None
        if self.geometry:
            # phase 2's GEOM blocks of each BSP's materials, as the trim makes them
            self.blocks = defaultdict(dict)
            made, self.refused = geometry.blocks_of(self.xmap, structure=True, models=False)
            for block in made:
                self.blocks[block.source.region][block.source.element] = block
        self.models = [BspModel(mission, b, region, self.blocks[b + 1] if self.blocks is not None else None)
                       for b, region in enumerate(self.walk.regions[1:])]
        self.locate()
        self.script_details()
        self.tag_costs()
        self.scenario_elements()
        self.timings = {"model": time.time() - began}

    # ---------- where things are, by cluster
    def keys_of_point(self, point):
        mission = self.mission
        for lift in (0.0, 0.1, 0.3, 1.0):
            p = (point[0], point[1], point[2] + lift)
            found = set()
            for b, bsp in enumerate(mission.bsp3d):
                if not bsp:
                    continue
                leaf = mission.leaf(bsp, p)
                if leaf is not None:
                    clusters = self.models[b].leaf_cluster
                    c = clusters[leaf] if leaf < len(clusters) else -1
                    found.add((b, c if c >= 0 else None))
            if found:
                return found
        return {(b, None) for b in mission.bsps_of_point(point)}

    def locate(self):
        """split_measure's placements, put to (BSP, cluster) keys; (b, None)
        is somewhere in BSP b"""
        mission, data = self.mission, self.mission.data
        sizes = mission._element_sizes()
        self.object_names = []
        for e in mission.scenario_block(OBJECT_NAMES, OBJECT_NAME_SIZE):
            self.object_names.append(mission.name(e))
        palettes = {}
        for kind, (_, palette_block) in sm.PLACEMENTS.items():
            palettes[kind] = [mission.tag_index(struct.unpack_from("<I", data, e + 0xC)[0])
                              for e in mission.scenario_block(palette_block, sm.PALETTE_ENTRY_SIZE)]
        self.palettes = palettes
        objects, placed = [], []
        for kind, (block, _) in sm.PLACEMENTS.items():
            for element in mission.scenario_block(block, sizes[kind]):
                palette, name = struct.unpack_from("<hh", data, element)
                point = mission.point(element + 8)
                keys = self.keys_of_point(point)
                objects.append((kind, palette, name, keys))
                tag = palettes[kind][palette] if 0 <= palette < len(palettes[kind]) else None
                placed.append({"kind": kind, "palette": tag, "type": self.xmap.tags[tag].name if tag is not None else "",
                               "name": self.object_names[name] if 0 <= name < len(self.object_names) else "",
                               "name_index": name,
                               "point": point, "keys": keys, "element": element})
        mission.objects = objects
        self.placed = placed
        mission.object_by_name = {}
        for kind, palette, name, keys in objects:
            if name >= 0:
                mission.object_by_name.setdefault(name, set()).update(keys)
        volumes = []
        self.volume_rows = []
        for element in mission.scenario_block(sm.TRIGGER_VOLUMES, sm.TRIGGER_VOLUME_SIZE):
            forward = mission.point(element + 0x30)
            up = mission.point(element + 0x3C)
            position = mission.point(element + 0x48)
            extents = mission.point(element + 0x54)
            left = (up[1] * forward[2] - up[2] * forward[1], up[2] * forward[0] - up[0] * forward[2],
                    up[0] * forward[1] - up[1] * forward[0])
            centre = tuple(position[i] + forward[i] * extents[0] / 2 + left[i] * extents[1] / 2 + up[i] * extents[2] / 2
                           for i in range(3))
            keys = self.keys_of_point(centre)
            volumes.append((mission.name(element + 4), keys))
            self.volume_rows.append({"name": mission.name(element + 4), "point": centre, "keys": keys,
                                     "extents": extents})
        mission.volumes = volumes
        self.switch_volumes = []
        for element in mission.scenario_block(sm.BSP_SWITCH_VOLUMES, 8):
            volume, source, destination, _ = struct.unpack_from("<hhhh", data, element)
            if 0 <= volume < len(volumes):
                self.switch_volumes.append({"volume": volume, "name": volumes[volume][0], "source": source,
                                            "destination": destination, "point": self.volume_rows[volume]["point"]})
        self.flag_rows = []
        for e in mission.scenario_block(sm.CUTSCENE_FLAGS, sm.CUTSCENE_FLAG_SIZE):
            point = mission.point(e + 0x24)
            self.flag_rows.append({"name": mission.name(e + 4), "point": point, "keys": self.keys_of_point(point)})
        mission.flags = [row["keys"] for row in self.flag_rows]
        self.camera_rows = []
        for e in mission.scenario_block(sm.CAMERA_POINTS, sm.CAMERA_POINT_SIZE):
            point = mission.point(e + 0x28)
            self.camera_rows.append({"name": mission.name(e + 4), "point": point, "keys": self.keys_of_point(point)})
        mission.cameras = [row["keys"] for row in self.camera_rows]
        mission.decals = [(mission.u16(e), self.keys_of_point(mission.point(e + 4)))
                          for e in mission.scenario_block(sm.DECALS, sm.DECAL_SIZE)]
        actor_tags = [mission.tag_index(struct.unpack_from("<I", data, e + 0xC)[0])
                      for e in mission.scenario_block(sm.ACTOR_PALETTE, 0x10)]
        encounters = []
        self.encounter_rows = []
        for element in mission.scenario_block(sm.ENCOUNTERS, sm.ENCOUNTER_SIZE):
            bsp = mission.u16(element + 0x7E)
            actors = set()
            points = []
            for squad in self.xmap.block(element + sm.SQUADS, sm.SQUAD_SIZE):
                actors.add(mission.u16(squad + 0x20))
                for start in self.xmap.block(squad + sm.STARTING_LOCATIONS, sm.STARTING_LOCATION_SIZE):
                    actors.add(mission.u16(start + 0x18))
                    points.append(("start", mission.point(start)))
            for fp in self.xmap.block(element + FIRING_POSITIONS, FIRING_POSITION_SIZE):
                points.append(("firing", mission.point(fp)))
            keys = set()
            point_keys = []
            for kind, p in points:
                k = {key for key in self.keys_of_point(p) if key[0] == bsp} if 0 <= bsp < mission.bsp_count \
                    else self.keys_of_point(p)
                if not k and 0 <= bsp < mission.bsp_count:
                    k = {(bsp, None)}
                point_keys.append((kind, p, k))
                keys |= k
            if not keys and 0 <= bsp < mission.bsp_count:
                keys = {(bsp, None)}
            actors = {a for a in actors if a >= 0}
            names = [self.xmap.tags[actor_tags[a]].name for a in actors if a < len(actor_tags) and actor_tags[a] is not None]
            team = mission.u16(element + ENCOUNTER_TEAM)
            ally = team in (1, 2) or (team == 0 and any(w in n.lower() for n in names for w in ALLY_WORDS)
                                      and not any("flood" in n.lower() for n in names))
            encounters.append((mission.name(element), keys, actors))
            self.encounter_rows.append({"name": mission.name(element), "keys": keys, "bsp": bsp, "points": point_keys,
                                        "actors": sorted({leaf_name(n) for n in names}), "team": team, "ally": ally})
        mission.encounters = encounters
        command_lists = []
        self.command_rows = []
        for element in mission.scenario_block(sm.COMMAND_LISTS, sm.COMMAND_LIST_SIZE):
            bsp = mission.u16(element + 0x2E)
            animations = {mission.u16(c + 0x10) for c in self.xmap.block(element + sm.COMMANDS, sm.COMMAND_SIZE)}
            keys = set()
            points = []
            for p in self.xmap.block(element + COMMAND_POINTS, COMMAND_POINT_SIZE):
                point = mission.point(p)
                points.append(point)
                k = {key for key in self.keys_of_point(point) if not (0 <= bsp < mission.bsp_count) or key[0] == bsp}
                keys |= k
            if not keys and 0 <= bsp < mission.bsp_count:
                keys = {(bsp, None)}
            command_lists.append((keys, {a for a in animations if a >= 0}))
            self.command_rows.append({"name": mission.name(element), "keys": keys, "points": points})
        mission.command_lists = command_lists
        self.players = []
        for e in mission.scenario_block(PLAYERS, PLAYER_SIZE):
            point = mission.point(e)
            self.players.append({"point": point, "keys": self.keys_of_point(point)})
        # the scripts, again, with these keys
        mission.scripts()
        mission.conversations()
        for row in mission.script_rows:
            row["bsps"] = {k if isinstance(k, tuple) else (k, None) for k in row["bsps"]}
            row["anchors"] = {k if isinstance(k, tuple) else (k, None) for k in row["anchors"]}

    # ---------- the scripts' calls, for what crosses a cut
    def script_details(self):
        """per script: the functions it calls of HS_FUNCTIONS, each with the
        encounters and objects in its arguments"""
        mission, data = self.mission, self.mission.data
        self.script_calls = defaultdict(list)       # script name: [(function, encounters, objects)]
        if not hasattr(mission, "hs_array"):
            return
        array, element_size = mission.hs_array, mission.hs_element_size
        maximum = struct.unpack_from("<h", data, array + 32)[0]
        nodes = array + sm.DATA_ARRAY_HEADER

        def node(index):
            return sm.HS_NODE.unpack_from(data, nodes + (index & 0xFFFF) * element_size)

        def collect(first):
            encounters, objects = set(), set()
            todo, seen = [first], set()
            while todo:
                index = todo.pop()
                while index not in (-1, sm.NONE) and (index & 0xFFFF) < maximum and (index & 0xFFFF) not in seen:
                    seen.add(index & 0xFFFF)
                    n = node(index)
                    _, fn, value_type, flags, nxt, _, value = n
                    if not flags & sm.HS_PRIMITIVE:
                        todo.append(value)
                    elif not flags & sm.HS_VARIABLE and not flags & sm.HS_SCRIPT_CALL:
                        short = value & 0xFFFF
                        if value_type == sm.HS_AI and value != -1 and short < len(mission.encounters):
                            encounters.add(short)
                        elif value_type in sm.HS_OBJECT_NAME_TYPES and short < len(self.object_names):
                            objects.add(short)
                    index = nxt
            return encounters, objects

        scripts = mission.scenario_block(sm.HS_SCRIPTS, sm.HS_SCRIPT_SIZE)
        for s in scripts:
            name = mission.name(s)
            root = struct.unpack_from("<i", data, s + 0x24)[0]
            todo, seen = [root], set()
            while todo:
                index = todo.pop()
                while index not in (-1, sm.NONE) and (index & 0xFFFF) < maximum and (index & 0xFFFF) not in seen:
                    seen.add(index & 0xFFFF)
                    n = node(index)
                    _, fn, _, flags, nxt, _, value = n
                    if not flags & sm.HS_PRIMITIVE:
                        if not flags & sm.HS_SCRIPT_CALL and fn in HS_FUNCTIONS:
                            first_argument = node(value)[4]
                            encounters, objects = collect(first_argument)
                            self.script_calls[name].append((fn, encounters, objects))
                        todo.append(value)
                    index = nxt

    # ---------- the tags, by key
    def tag_costs(self):
        mission, xmap = self.mission, self.xmap
        level = {}
        self.sounds = lm.sound_rows(mission)
        # (with the geometry trim the models' GEOM blocks are in the tag sizes)
        models = {} if self.geometry else lm.model_measure(mission, self.options, lm.Octahedral())[0]
        collision_models = lm.collision_model_rows(mission)
        names = lm.name_rows(mission)
        named = {t.index for t in xmap.tags if t.name.startswith(lm.NAMED_PREFIXES)} | {mission.scenario.index}
        self.tag_best = [0] * len(xmap.tags)
        self.tag_mouth = [0] * len(xmap.tags)
        self.tag_mouth_max = [0] * len(xmap.tags)
        for instance in xmap.tags:
            t = instance.index
            group = group_name(instance.group)
            if instance.offset < 0 or group == "sbsp":
                continue
            size = mission.tag_size(t)
            if t in self.sounds:
                s = self.sounds[t]
                size -= s["permutations"] * (lm.PERMUTATION_SIZE - lm.PERMUTATION_SLIM) + s["mouth_bytes"]
                self.tag_mouth[t] = s["mouth_bytes"]
                self.tag_mouth_max[t] = s["mouth_max"]
            if t in models:
                size -= models[t]["vertex_bytes"] - models[t]["meshlet_bytes"]
            if t in collision_models:
                size -= collision_models[t]["bytes"] - collision_models[t]["packed"]
            if t not in named and group != "scnr":
                size -= names.get(t, 0)
            self.tag_best[t] = size
        self.closures = {}
        # the floor's roots: split_measure's, less the structure BSPs
        globals_tags = [t.index for t in xmap.tags if group_name(t.group) == "matg"]
        floor = set(globals_tags) | {mission.scenario.index}
        floor |= {t.index for t in xmap.tags if t.name.startswith("ui\\")}
        for label, target, _ in mission.scenario_references:
            if label.startswith("structure_bsp_references"):
                continue
            if not any(marker in label for marker in sm.PER_PART_LABELS):
                floor.add(target)
        floor |= mission.unscripted_conversation_tags
        self.floor_roots = floor
        # each element's roots, and its keys
        roots_by_key = defaultdict(set)         # key -> roots; key () is everywhere
        data = mission.data
        for kind, palette, name, keys in mission.objects:
            if 0 <= palette < len(self.palettes[kind]) and self.palettes[kind][palette] is not None:
                for k in keys or [()]:
                    roots_by_key[k].add(self.palettes[kind][palette])
        decal_palette = [mission.tag_index(struct.unpack_from("<I", data, e + 0xC)[0])
                         for e in mission.scenario_block(sm.DECAL_PALETTE, 0x10)]
        for palette, keys in mission.decals:
            if 0 <= palette < len(decal_palette) and decal_palette[palette] is not None:
                for k in keys or [()]:
                    roots_by_key[k].add(decal_palette[palette])
        actors = [mission.tag_index(struct.unpack_from("<I", data, e + 0xC)[0])
                  for e in mission.scenario_block(sm.ACTOR_PALETTE, 0x10)]
        # (the encounters' actors are added last, after a copy of what else is
        # rooted: --stream-characters treats only them as streamable)
        animations = [mission.tag_index(struct.unpack_from("<I", data, e + 0x20 + 0xC)[0])
                      for e in mission.scenario_block(sm.AI_ANIMATIONS, sm.AI_ANIMATION_SIZE)]
        for keys, used in mission.command_lists:
            for k in keys or [()]:
                roots_by_key[k].update(animations[a] for a in used if a < len(animations) and animations[a] is not None)
        for row in mission.script_rows:
            tags = set(row["tags"])
            for conversation in row["conversations"]:
                tags |= mission.conversation_tags.get(conversation, set())
            for k in row["bsps"] or [()]:
                roots_by_key[k].update(t for t in tags if t is not None)
        # the BSPs' own references, by cluster, material or collision material
        skies = [mission.tag_index(struct.unpack_from("<I", data, e + 0xC)[0])
                 for e in mission.scenario_block(sm.SKIES, 0x10)]
        self.material_roots = [defaultdict(set) for _ in self.models]
        self.collision_material_roots = [defaultdict(set) for _ in self.models]
        bsp_of_tag = {tag: b for b, tag in enumerate(mission.bsp_tags)}
        material_roots = defaultdict(set)       # (b, c) -> the shaders its surfaces use
        for tag, label, datum, region, offset in self.walk.references:
            b = bsp_of_tag.get(tag)
            if b is None:
                continue
            target = mission.tag_index(datum)
            if target is None:
                continue
            model = self.models[b]
            if label.startswith("clusters[].predicted_resources"):
                for begin, end, c in model.predicted_ranges:
                    if begin <= offset < end:
                        roots_by_key[(b, c)].add(target)
                        break
            elif label.startswith("lightmaps[].materials[]"):
                for begin, end, mi in model.material_ranges:
                    if begin <= offset < end:
                        self.material_roots[b][mi].add(target)
                        break
            elif label.startswith("collision_materials[]"):
                for begin, end, k in model.collision_material_ranges:
                    if begin <= offset < end:
                        self.collision_material_roots[b][k].add(target)
                        break
            else:
                roots_by_key[(b, None)].add(target)
        for b, model in enumerate(self.models):
            for c, sky in enumerate(model.skies):
                if 0 <= sky < len(skies) and skies[sky] is not None:
                    roots_by_key[(b, c)].add(skies[sky])
            # the materials and collision materials each cluster uses
            for c in range(model.cluster_count):
                for mi in model.cluster_vertices[c]:
                    roots_by_key[(b, c)].update(self.material_roots[b].get(mi, ()))
                    material_roots[(b, c)].update(self.material_roots[b].get(mi, ()))
                used = {model.collision_materials_of[s] for s in bits_of(model.cluster_collision[c])}
                for k in used:
                    roots_by_key[(b, c)].update(self.collision_material_roots[b].get(k, ()))
        self.roots_other = {k: set(v) for k, v in roots_by_key.items()}
        self.actor_roots_by_key = defaultdict(set)
        for name, keys, used in mission.encounters:
            for k in keys or [()]:
                found = {actors[a] for a in used if a < len(actors) and actors[a] is not None}
                roots_by_key[k] |= found
                if k != ():
                    self.actor_roots_by_key[k] |= found
        self.roots_by_key = roots_by_key
        self.material_bits_by_key = {k: self.closure_bits(v) for k, v in material_roots.items()}
        everywhere = self.closure_bits(floor | roots_by_key.get((), set()))
        self.floor_bits = everywhere
        self.key_bits = {k: self.closure_bits(v) & ~everywhere for k, v in roots_by_key.items() if k != ()}
        self.floor_bytes = sum(self.tag_best[t] for t in bits_of(everywhere))
        self.floor_mouth = sum(self.tag_mouth[t] for t in bits_of(everywhere))
        self.floor_mouth_max = max((self.tag_mouth_max[t] for t in bits_of(everywhere)), default=0)
        self.floor_count = everywhere.bit_count()

    # ---------- characters streamed from disc (stream_measure.py)
    stream_n = None
    stream_layout = "union"        # "union": the stream_n largest closures, summed;
    #   "slots": stream_n slots, each the largest pack (a pack is self-contained);
    #   "shared": as slots, the tags two of the piece's packs hold resident once, outside

    def prepare_stream(self):
        """the closures --stream-characters needs, after the tag edges changed:
        each key's other roots, each actor root's closure and its bytes"""
        everywhere = self.floor_bits
        self.other_bits = {k: self.closure_bits(v) & ~everywhere for k, v in self.roots_other.items() if k != ()}
        self.actor_bits, self.actor_bytes = {}, {}
        for roots in self.actor_roots_by_key.values():
            for r in roots:
                if r not in self.actor_bits:
                    self.actor_bits[r] = self.closure_bits({r}) & ~everywhere
                    self.actor_bytes[r] = sum(self.tag_best[t] for t in bits_of(self.actor_bits[r]))

    def streamed_set(self, keys):
        """of the actors in these keys, the stream_n largest are resident; the
        others come from disc when their encounter spawns"""
        roots = set()
        for k in keys:
            roots |= self.actor_roots_by_key.get(k, set())
        order = sorted(roots, key=lambda r: -self.actor_bytes[r])
        return order[:self.stream_n], order[self.stream_n:]

    def closure_bits(self, roots) -> int:
        out = 0
        for root in roots:
            if root is None:
                continue
            hit = self.closures.get(root)
            if hit is None:
                hit = bitset(t for t in self.mission.closure({root}) if t not in self.mission.bsp_tags)
                self.closures[root] = hit
            out |= hit
        return out

    # ---------- the scenario, cut per piece
    def scenario_elements(self):
        """level_measure.scenario_cut, element by element: each removable
        element's bytes and keys, and the script nodes by key"""
        mission = self.mission
        sizes = mission._element_sizes()
        elements = []           # (bytes, keys)
        index = 0
        for kind, (block, _) in sm.PLACEMENTS.items():
            for element in mission.scenario_block(block, sizes[kind]):
                keys = mission.objects[index][3]
                index += 1
                elements.append((lm.descendants_bytes(mission, element, sizes[kind]), keys))
        for _, keys in mission.decals:
            elements.append((sm.DECAL_SIZE, keys))
        for element, (_, keys, _) in zip(mission.scenario_block(sm.ENCOUNTERS, sm.ENCOUNTER_SIZE), mission.encounters):
            elements.append((lm.descendants_bytes(mission, element, sm.ENCOUNTER_SIZE), keys))
        for element, (keys, _) in zip(mission.scenario_block(sm.COMMAND_LISTS, sm.COMMAND_LIST_SIZE),
                                      mission.command_lists):
            elements.append((lm.descendants_bytes(mission, element, sm.COMMAND_LIST_SIZE), keys))
        for keys in mission.flags:
            elements.append((sm.CUTSCENE_FLAG_SIZE, keys))
        for keys in mission.cameras:
            elements.append((sm.CAMERA_POINT_SIZE, keys))
        scripts = [row for row in mission.script_rows if row["kind"] == "script"]
        for row in scripts:
            elements.append((sm.HS_SCRIPT_SIZE, row["bsps"]))
        # conversations: kept if no script starts them, or a kept one does
        starters = defaultdict(list)
        for row in scripts:
            for c in row["conversations"]:
                starters[c].append(row["bsps"])
        for k, element in enumerate(mission.scenario_block(sm.CONVERSATIONS, sm.CONVERSATION_SIZE)):
            if k not in starters:
                continue
            keys = set()
            anywhere = False
            for where in starters[k]:
                if not where:
                    anywhere = True
                keys |= where
            elements.append((lm.descendants_bytes(mission, element, sm.CONVERSATION_SIZE), set() if anywhere else keys))
        self.elements = elements
        self.element_total = sum(size for size, keys in elements if keys)
        self.element_bits = defaultdict(int)
        always = 0
        for i, (size, keys) in enumerate(elements):
            if not keys:
                always |= 1 << i
            for k in keys:
                self.element_bits[k] |= 1 << i
        self.element_always = always
        # script nodes
        self.node_bits = defaultdict(int)
        node_always = 0
        for row in mission.script_rows:
            bits = bitset(row["nodes"])
            if row["kind"] == "global" or not row["bsps"]:
                node_always |= bits
            else:
                for k in row["bsps"]:
                    self.node_bits[k] |= bits
        self.node_always = node_always
        self.hs_count = getattr(mission, "hs_count", 0)
        self.hs_element_size = getattr(mission, "hs_element_size", 0)
        self.strings = sum(c.size for c in self.walk.claims
                           if c.region == 0 and c.group == "scnr" and c.label == "hs_string_constants")

    def scenario_saving(self, keys) -> int:
        kept = self.element_always
        nodes = self.node_always
        for k in keys:
            kept |= self.element_bits.get(k, 0)
            nodes |= self.node_bits.get(k, 0)
        removed = sum(self.elements[i][0] for i in range(len(self.elements)) if not kept >> i & 1)
        if self.hs_count:
            share = min(nodes.bit_count(), self.hs_count)
            removed += (self.hs_count - share) * self.hs_element_size
            removed += int(self.strings * (1 - share / self.hs_count))
        return removed

    # ---------- a piece's cost
    def piece_keys(self, b, clusters):
        return {(b, c) for c in clusters} | {(b, None)}

    def piece_cost(self, b, clusters, overlap=False) -> dict:
        """a piece's bytes; with overlap, also the render geometry (and its
        shaders) of the other clusters its own see (their PVS), which a
        seamless cut must carry"""
        model = self.models[b]
        keys = self.piece_keys(b, clusters)
        extra = 0
        stream = None
        arena = pack_tags = 0
        if self.stream_n is None:
            for k in keys:
                extra |= self.key_bits.get(k, 0)
        else:
            for k in keys:
                extra |= self.other_bits.get(k, 0)
            resident, away = self.streamed_set(keys)
            if self.stream_layout == "union" or not away:
                for r in resident:
                    extra |= self.actor_bits[r]
                stream = (len(away), sum(self.actor_bytes[r] for r in away),
                          max((self.actor_bytes[r] for r in away), default=0), 0)
            else:
                roots = resident + away
                packs = {r: self.actor_bits[r] & ~extra for r in roots}
                shared = 0
                if self.stream_layout == "shared":
                    once = 0
                    for r in roots:
                        shared |= once & packs[r]
                        once |= packs[r]
                    extra |= shared
                    packs = {r: b & ~shared for r, b in packs.items()}
                weight = {r: sum(self.tag_best[t] for t in bits_of(b)) for r, b in packs.items()}
                slot = max(weight.values())
                arena = self.stream_n * slot
                everything = 0
                for pack in packs.values():
                    everything |= pack
                if arena >= sum(self.tag_best[t] for t in bits_of(everything)):
                    # (slots as big as the packs together: nothing is gained, keep them all resident)
                    extra |= everything
                    arena = 0
                    stream = (0, 0, 0, 0)
                else:
                    pack_tags = everything
                    stream = (len(roots), sum(weight.values()), slot,
                              sum(self.tag_best[t] for t in bits_of(shared)) if shared else 0)
        seen = set()
        if overlap:
            for c in clusters:
                if c < len(model.pvs):
                    seen |= model.pvs[c]
            seen -= set(clusters)
            for c in seen:
                extra |= self.material_bits_by_key.get((b, c), 0)
        extra &= ~self.floor_bits
        tag_bytes = self.floor_bytes
        mouth, mouth_max = self.floor_mouth, self.floor_mouth_max
        for t in bits_of(extra):
            tag_bytes += self.tag_best[t]
            mouth += self.tag_mouth[t]
            if self.tag_mouth_max[t] > mouth_max:
                mouth_max = self.tag_mouth_max[t]
        tag_bytes += min(mouth, lm.MOUTH_WINDOW * mouth_max)
        if getattr(self, "shared_groups", None):
            # (tag_diet: data two of the piece's tags hold the same, kept once)
            from .tag_diet import shared_saving
            tag_bytes -= shared_saving(self, extra | self.floor_bits)
        # (a slot layout: the arena, and the packs' tags still have instances in the table)
        tag_bytes += arena
        count = self.floor_count + extra.bit_count() + pack_tags.bit_count() + 1
        tag_bytes += sm.TAG_HEADER_SIZE + sm.TAG_INSTANCE_SIZE * count + self.mission.unowned_small
        scenario_saving = self.scenario_saving(keys)
        tag_bytes -= scenario_saving
        bsp = model.piece_bytes(clusters)
        extra_render = model.piece_bytes(set(clusters) | seen)["render"] - bsp["render"] if seen else 0.0
        return {"tags": tag_bytes, "bsp": bsp["total"], "render": bsp["render"], "collision": bsp["collision"],
                "rest": bsp["rest"], "collision_xbox": bsp["collision_xbox"], "overlap": extra_render, "overlap_clusters": len(seen),
                "total": tag_bytes + bsp["total"] + extra_render, "tag_count": count,
                "own_tags": extra.bit_count(), "scenario_saving": scenario_saving, "extra_bits": extra,
                "streamed": stream}


# ---------- the cut

class Cutter:
    """one BSP cut into the fewest connected pieces that fit"""

    def __init__(self, plan, b, budget, overlap=False):
        self.plan, self.b, self.budget, self.overlap = plan, b, budget, overlap
        self.model = model = plan.models[b]
        self.n = model.cluster_count
        self.memo = {}
        # the cluster graph: portals, and pseudo-edges joining separate areas
        self.portals_between = defaultdict(list)
        for p in model.portals:
            a, c = p["clusters"]
            self.portals_between[(min(a, c), max(a, c))].append(p)
        self.adjacent = defaultdict(set)
        for a, c in self.portals_between:
            self.adjacent[a].add(c)
            self.adjacent[c].add(a)
        self.pseudo = set()
        components = self.components(set(range(self.n)))
        if len(components) > 1:
            main = max(components, key=len)
            for comp in components:
                if comp is main:
                    continue
                best = min(((distance(model.cluster_centre[x], model.cluster_centre[y]), x, y)
                            for x in comp for y in main), default=None)
                if best:
                    _, x, y = best
                    self.pseudo.add((min(x, y), max(x, y)))
                    self.adjacent[x].add(y)
                    self.adjacent[y].add(x)
        self.bonds = self.bond_weights()

    def cost(self, clusters):
        key = frozenset(clusters)
        hit = self.memo.get(key)
        if hit is None:
            hit = self.plan.piece_cost(self.b, key, self.overlap)
            self.memo[key] = hit
        return hit

    def components(self, nodes):
        nodes = set(nodes)
        out = []
        while nodes:
            start = nodes.pop()
            comp, todo = {start}, [start]
            while todo:
                x = todo.pop()
                for y in self.adjacent.get(x, ()):
                    if y in nodes:
                        nodes.discard(y)
                        comp.add(y)
                        todo.append(y)
            out.append(comp)
        return out

    def bond_weights(self):
        """how bad cutting between two clusters would be"""
        plan, model, b = self.plan, self.model, self.b
        areas = sorted(sum(p["area"] for p in ps) for ps in self.portals_between.values())
        median = areas[len(areas) // 2] if areas else 1.0
        median = median or 1.0
        enc_clusters = []
        for row in plan.encounter_rows:
            cs = {c for (bb, c) in row["keys"] if bb == b and c is not None}
            if len(cs) > 1:
                enc_clusters.append(cs)
        vehicles = any(p["kind"] == "vehicles" and drivable(p) and any(k[0] == b for k in p["keys"]) for p in plan.placed)
        bonds = {}
        for pair in set(self.portals_between) | self.pseudo:
            a, c = pair
            ps = self.portals_between.get(pair, [])
            area = sum(p["area"] for p in ps)
            term = area / median
            encounters = sum(1 for cs in enc_clusters if a in cs and c in cs)
            passable = any(p["width"] >= 0.8 and p["height"] >= 0.7 and not p["horizontal"] for p in ps)
            sees = len(model.pvs[a]) + len(model.pvs[c]) if a < len(model.pvs) and c < len(model.pvs) else 0
            bonds[pair] = term + 3.0 * encounters + (2.0 if passable and vehicles else 0.0) + 0.05 * sees
            if pair in self.pseudo:
                bonds[pair] = 0.01
        return bonds

    def fits(self, clusters):
        return self.cost(clusters)["total"] <= self.budget

    def solve(self):
        n = self.n
        if n == 0:
            return [[]]
        whole = set(range(n))
        if self.fits(whole):
            return [sorted(whole)]
        oversize = {c for c in range(n) if not self.fits({c})}
        best = None
        rng = random.Random(1)
        edges = sorted(self.bonds, key=lambda e: -self.bonds[e])
        for trial in range(TRIALS):
            if trial == 0:
                order = edges
            else:
                noise = 0.5 if trial < TRIALS // 2 else 1.5
                order = sorted(edges, key=lambda e: -self.bonds[e] * math.exp(rng.gauss(0, noise)))
            pieces = self.kruskal(order, oversize)
            pieces = self.empty_smallest(pieces, oversize)
            score = (len(pieces), self.cut_cost(pieces))
            if best is None or score < best[0]:
                best = (score, pieces)
        return [sorted(p) for p in best[1]]

    def kruskal(self, order, oversize):
        owner = {c: c for c in range(self.n)}
        sets = {c: {c} for c in range(self.n)}

        def find(x):
            while owner[x] != x:
                owner[x] = owner[owner[x]]
                x = owner[x]
            return x

        changed = True
        while changed:
            changed = False
            for a, c in order:
                ra, rc = find(a), find(c)
                if ra == rc or ra in oversize or rc in oversize:
                    continue
                if sets[ra] & oversize or sets[rc] & oversize:
                    continue
                merged = sets[ra] | sets[rc]
                if self.fits(merged):
                    owner[rc] = ra
                    sets[ra] = merged
                    del sets[rc]
                    changed = True
        return list(sets.values())

    def empty_smallest(self, pieces, oversize):
        """try to give each small piece's clusters to its neighbours"""
        pieces = [set(p) for p in pieces]
        improved = True
        while improved and len(pieces) > 1:
            improved = False
            for piece in sorted(pieces, key=lambda p: self.cost(p)["total"]):
                if piece & oversize:
                    continue
                others = [p for p in pieces if p is not piece]
                trial = [set(p) for p in others]
                remaining = set(piece)
                progress = True
                while remaining and progress:
                    progress = False
                    for x in sorted(remaining):
                        for target in sorted(trial, key=lambda p: self.cost(p)["total"]):
                            if target & oversize or not (self.adjacent.get(x, set()) & target):
                                continue
                            if self.fits(target | {x}):
                                target.add(x)
                                remaining.discard(x)
                                progress = True
                                break
                if not remaining:
                    pieces = trial
                    improved = True
                    break
        return pieces

    def cut_cost(self, pieces):
        owner = {}
        for i, p in enumerate(pieces):
            for c in p:
                owner[c] = i
        return sum(w for (a, c), w in self.bonds.items() if owner.get(a) != owner.get(c))


# ---------- describing a piece and a cut

def near_things(plan, b, centre, clusters, radius=NEAR):
    """what is near a point, in these clusters or within radius world units"""
    out = defaultdict(list)

    def close(point, keys):
        d = distance(point, centre)
        in_clusters = any(k[0] == b and k[1] in clusters for k in keys)
        return d if (d <= radius or (in_clusters and d <= 3 * radius)) else None

    for row in plan.volume_rows:
        d = close(row["point"], row["keys"])
        if d is not None:
            out["trigger volumes"].append((d, row["name"], row["point"]))
    for row in plan.flag_rows:
        d = close(row["point"], row["keys"])
        if d is not None:
            out["cutscene flags"].append((d, row["name"], row["point"]))
    for row in plan.camera_rows:
        d = close(row["point"], row["keys"])
        if d is not None:
            out["camera points"].append((d, row["name"], row["point"]))
    for row in plan.encounter_rows:
        best = None
        for kind, p, keys in row["points"]:
            d = distance(p, centre)
            if d <= radius and (best is None or d < best[0]):
                best = (d, p)
        if best:
            out["encounters"].append((best[0], row["name"], best[1]))
    for row in plan.placed:
        if row["kind"] not in ("machines", "controls", "vehicles", "scenery"):
            continue
        d = close(row["point"], row["keys"])
        if d is None:
            continue
        label = leaf_name(row["type"]) + (f" '{row['name']}'" if row["name"] else "")
        group = {"machines": "devices (doors, lifts)", "controls": "controls", "vehicles": "vehicles",
                 "scenery": "scenery"}[row["kind"]]
        out[group].append((d, label, row["point"]))
    for row in plan.switch_volumes:
        if row["source"] == b or row["destination"] == b:
            d = distance(row["point"], centre)
            if d <= 3 * radius:
                out["BSP switches"].append((d, f"{row['name']} ({row['source']} → {row['destination']})",
                                            row["point"]))
    for key in out:
        out[key] = sorted(row for row in out[key] if row[1])
    return out


def describe_piece(plan, b, clusters):
    keys = set((b, c) for c in clusters)
    out = {}
    out["encounters"] = []
    for row in plan.encounter_rows:
        mine = [p for kind, p, k in row["points"] if k & keys]
        if mine:
            share = len(mine) / max(1, len(row["points"]))
            out["encounters"].append((row["name"], share, row["ally"], row["actors"]))
    out["trigger volumes"] = [row["name"] for row in plan.volume_rows if row["keys"] & keys]
    out["cutscene flags"] = [row["name"] for row in plan.flag_rows if row["keys"] & keys]
    out["camera points"] = [row["name"] for row in plan.camera_rows if row["keys"] & keys]
    out["devices"] = sorted({leaf_name(r["type"]) + (f" '{r['name']}'" if r["name"] else "")
                             for r in plan.placed if r["kind"] in ("machines", "controls") and r["keys"] & keys})
    out["vehicles"] = [leaf_name(r["type"]) + (f" '{r['name']}'" if r["name"] else "") + " " + fmt_point(r["point"])
                       for r in plan.placed if r["kind"] == "vehicles" and r["keys"] & keys]
    out["BSP switches"] = [f"{r['name']} ({r['source']} → {r['destination']})" for r in plan.switch_volumes
                           if (r["source"] == b or r["destination"] == b)
                           and plan.volume_rows[r["volume"]]["keys"] & keys]
    out["player starts"] = [fmt_point(p["point"]) for p in plan.players if p["keys"] & keys]
    return out


def describe_cut(plan, b, pieces, i, j, cutter):
    model = plan.models[b]
    a_set, b_set = set(pieces[i]), set(pieces[j])
    portals = []
    for (x, y), ps in cutter.portals_between.items():
        if (x in a_set and y in b_set) or (x in b_set and y in a_set):
            portals.extend(ps)
    pseudo = [(x, y) for (x, y) in cutter.pseudo if (x in a_set and y in b_set) or (x in b_set and y in a_set)]
    out = {"pieces": (i, j), "portals": [], "pseudo": bool(pseudo) and not portals}
    if portals:
        total = sum(p["area"] for p in portals)
        centre = tuple(sum(p["centre"][k] * p["area"] for p in portals) / (total or 1) for k in range(3))
    elif pseudo:
        x, y = pseudo[0]
        centre = tuple((model.cluster_centre[x][k] + model.cluster_centre[y][k]) / 2 for k in range(3))
    else:
        centre = (0.0, 0.0, 0.0)
    out["centre"] = centre
    for p in sorted(portals, key=lambda p: -p["area"]):
        out["portals"].append({"centre": p["centre"], "area": p["area"], "width": p["width"], "height": p["height"],
                               "horizontal": p["horizontal"], "clusters": p["clusters"]})
    border = {c for p in portals for c in p["clusters"]}
    out["near"] = near_things(plan, b, centre, border)
    # what crosses
    keys_a = {(b, c) for c in a_set}
    keys_b = {(b, c) for c in b_set}
    out["encounters spanning"] = []
    for row in plan.encounter_rows:
        if row["keys"] & keys_a and row["keys"] & keys_b:
            na = sum(1 for _, _, k in row["points"] if k & keys_a)
            nb = sum(1 for _, _, k in row["points"] if k & keys_b)
            out["encounters spanning"].append((row["name"], na, nb, row["ally"]))
    out["scripts spanning"] = sorted(r["name"] for r in plan.mission.script_rows
                                     if r["kind"] == "script" and r["anchors"] & keys_a and r["anchors"] & keys_b)
    out["command lists spanning"] = sorted(r["name"] for r in plan.command_rows if r["keys"] & keys_a and r["keys"] & keys_b)
    # vehicles placed on either side, near the cut or anywhere in the two pieces
    vehicles = []
    for r in plan.placed:
        if r["kind"] != "vehicles":
            continue
        side = "A" if r["keys"] & keys_a else "B" if r["keys"] & keys_b else None
        if side:
            vehicles.append((distance(r["point"], centre), side, leaf_name(r["type"]), r["name"], r["point"],
                             drivable(r)))
    vehicles.sort()
    out["vehicles"] = vehicles
    out["passable"] = any(p["width"] >= 0.8 and p["height"] >= 0.7 and not p["horizontal"] for p in portals)
    # scripts that move vehicles or make allies follow, naming things on either side
    named_side = {}
    for r in plan.placed:
        if r["name_index"] >= 0:
            name_index = r["name_index"]
            if r["keys"] & keys_a:
                named_side.setdefault(name_index, set()).add("A")
            if r["keys"] & keys_b:
                named_side.setdefault(name_index, set()).add("B")
    encounter_side = {}
    for e, row in enumerate(plan.encounter_rows):
        sides = set()
        if row["keys"] & keys_a:
            sides.add("A")
        if row["keys"] & keys_b:
            sides.add("B")
        if sides:
            encounter_side[e] = sides
    vehicle_scripts, follow_scripts = [], []
    for script, calls in plan.script_calls.items():
        for fn, encounters, objects in calls:
            sides = set()
            for o in objects:
                sides |= named_side.get(o, set())
            for e in encounters:
                sides |= encounter_side.get(e, set())
            if not sides:
                continue
            what = [plan.object_names[o] for o in objects if o < len(plan.object_names)] + \
                   [plan.encounter_rows[e]["name"] for e in encounters if e < len(plan.encounter_rows)]
            if fn in VEHICLE_FUNCTIONS:
                vehicle_scripts.append((script, HS_FUNCTIONS[fn], ", ".join(sorted(set(what)))[:80], "".join(sorted(sides))))
            if fn in FOLLOW_FUNCTIONS:
                allies = [plan.encounter_rows[e]["name"] for e in encounters
                          if e < len(plan.encounter_rows) and plan.encounter_rows[e]["ally"]]
                if allies or fn == 230:
                    follow_scripts.append((script, HS_FUNCTIONS[fn], ", ".join(sorted(set(what)))[:80],
                                           "".join(sorted(sides))))
    out["vehicle scripts"] = sorted(set(vehicle_scripts))
    out["follow scripts"] = sorted(set(follow_scripts))
    allies = []
    for e, row in enumerate(plan.encounter_rows):
        if row["ally"] and e in encounter_side:
            allies.append((row["name"], "".join(sorted(encounter_side[e]))))
    out["allies"] = allies
    # sight across, and which way
    seen_ab, vis_b = model.visible_bytes(border & a_set or a_set, b_set)
    seen_ba, vis_a = model.visible_bytes(border & b_set or b_set, a_set)
    out["visible"] = (seen_ab, len(vis_b), seen_ba, len(vis_a))
    horizontal = [p for p in portals if p["horizontal"]]
    if portals and len(horizontal) == len(portals):
        out["direction"] = "floor or ceiling portals only: a drop, shaft or lift; possibly one way"
    elif horizontal:
        out["direction"] = "two way (walkable portals), with a floor or ceiling portal too"
    elif portals:
        out["direction"] = "two way (walkable portals)"
    else:
        out["direction"] = "no portal: separate areas joined only by sight or a teleport"
    return out


# ---------- a mission's plan

def plan_mission(path, options, budgets, plan=None):
    if plan is None:
        plan = Plan(path, options)
        if getattr(options, "diet", False):
            from . import tag_diet
            tag_diet.apply(plan, tag_diet.Diet(plan))
    out = {"map": plan.name, "bsps": [], "budgets": list(budgets), "floor_bytes": plan.floor_bytes,
           "volume_switches": plan.report["volume_switches"], "script_switches": plan.report["script_switches"],
           "timings": plan.timings}
    switched_by_volume = {x for pair in plan.report["volume_switches"] for x in pair}
    level_singles = plan.keep["singles"]
    for b, model in enumerate(plan.models):
        whole = plan.piece_cost(b, set(range(model.cluster_count)))
        cinematic = b not in switched_by_volume
        row = {"index": b, "name": plan.bsp_names[b], "clusters": model.cluster_count, "portals": len(model.portals),
               "best_resident": model.best_resident, "whole": whole, "cinematic": cinematic,
               "split_measure_tag_bytes": level_singles[b]["tag_bytes"], "plans": {}}
        smallest = min((plan.piece_cost(b, {c})["total"] for c in range(model.cluster_count)), default=whole["total"])
        row["smallest_cluster_total"] = smallest
        for budget in budgets:
            limit = int(budget * MB)
            for variant in VARIANTS:
                key = plan_key(budget, variant)
                if whole["total"] <= limit:
                    row["plans"][key] = {"fits": True, "pieces": [], "cuts": []}
                    continue
                overlap = variant == "seamless"
                cutter = Cutter(plan, b, limit, overlap)
                pieces = cutter.solve()
                pieces = order_pieces(plan, b, pieces, cutter)
                piece_rows = []
                for k, piece in enumerate(pieces):
                    cost = cutter.cost(piece)
                    seen = cost if overlap else plan.piece_cost(b, set(piece), True)
                    exact = model.exact_render(piece) if plan.geometry else None
                    piece_rows.append({"clusters": piece, "cost": cost, "fits": cost["total"] <= limit,
                                       "render_exact": exact,
                                       "overlap": seen["overlap"], "overlap_clusters": seen["overlap_clusters"],
                                       "fits_with_overlap": seen["total"] <= limit,
                                       "describe": describe_piece(plan, b, piece),
                                       "box": piece_box(model, piece)})
                owner = {c: k for k, p in enumerate(pieces) for c in p}
                pairs = sorted({(min(owner[a], owner[c]), max(owner[a], owner[c]))
                                for (a, c) in cutter.bonds if owner[a] != owner[c]})
                cuts = [describe_cut(plan, b, pieces, i, j, cutter) for i, j in pairs]
                for cut in cuts:
                    i, j = cut["pieces"]
                    a_set, b_set = set(pieces[i]), set(pieces[j])
                    cut["bond"] = sum(w for (x, y), w in cutter.bonds.items()
                                      if (x in a_set and y in b_set) or (x in b_set and y in a_set))
                problems = problems_of(plan, b, row, piece_rows, cuts, limit, cinematic)
                row["plans"][key] = {"fits": False, "pieces": piece_rows, "cuts": cuts, "problems": problems,
                                     "evaluations": len(cutter.memo)}
        out["bsps"].append(row)
    return out, plan


VARIANTS = ("doors", "seamless")


def plan_key(budget, variant):
    return f"{budget}" if variant == "doors" else f"{budget} {variant}"


def piece_box(model, piece):
    boxes = [model.cluster_box[c] for c in piece if model.cluster_points[c]]
    if not boxes:
        return None
    low = tuple(min(b[0][i] for b in boxes) for i in range(3))
    high = tuple(max(b[1][i] for b in boxes) for i in range(3))
    return low, high


def order_pieces(plan, b, pieces, cutter):
    """the pieces in the order the player likely meets them: from the one
    holding the switch into this BSP (or a player start), breadth first"""
    owner = {c: k for k, p in enumerate(pieces) for c in p}
    start = None
    entries = [r for r in plan.switch_volumes if r["destination"] == b]
    entries.sort(key=lambda r: r["source"])
    for r in entries:
        keys = plan.volume_rows[r["volume"]]["keys"]
        for k in keys:
            if k[0] == b and k[1] is not None:
                start = owner.get(k[1])
                break
        if start is not None:
            break
    if start is None:
        for p in plan.players:
            for k in p["keys"]:
                if k[0] == b and k[1] is not None:
                    start = owner.get(k[1])
                    break
            if start is not None:
                break
    if start is None:
        start = 0
    neighbours = defaultdict(set)
    for (a, c) in cutter.bonds:
        if owner[a] != owner[c]:
            neighbours[owner[a]].add(owner[c])
            neighbours[owner[c]].add(owner[a])
    order, seen, todo = [], {start}, [start]
    while todo:
        k = todo.pop(0)
        order.append(k)
        for n in sorted(neighbours[k]):
            if n not in seen:
                seen.add(n)
                todo.append(n)
    order += [k for k in range(len(pieces)) if k not in seen]
    return [pieces[k] for k in order]


def problems_of(plan, b, row, pieces, cuts, limit, cinematic):
    out = []
    for k, piece in enumerate(pieces):
        if not piece["fits"]:
            if len(piece["clusters"]) == 1:
                out.append((k, f"piece {k + 1} is one cluster and still {mb(piece['cost']['total'] - limit)} MB over: "
                               f"an area too big alone (its tag data {mb(piece['cost']['tags'])} MB, "
                               f"its BSP {mb(piece['cost']['bsp'])} MB)"))
            else:
                out.append((k, f"piece {k + 1} doesn't fit ({mb(piece['cost']['total'] - limit)} MB over)"))
    if cinematic:
        out.append((None, "a cutscene set: the scripts switch to this BSP, no trigger volume does; a cut means a "
                          "load in the middle of a cutscene"))
    for cut in cuts:
        i, j = cut["pieces"]
        label = f"cut {i + 1}–{j + 1}"
        driven = [v for v in cut["vehicles"] if v[5]]
        if cut["passable"] and (driven or cut["vehicle scripts"]):
            out.append(((i, j), f"{label}: a vehicle section (a warthog fits through; {len(driven)} drivable "
                                f"vehicle{'s' if len(driven) != 1 else ''} placed in the two pieces, {len(cut['vehicle scripts'])} script calls "
                                f"moving vehicles or putting units in them)"))
        if cut["encounters spanning"]:
            names = ", ".join(n for n, _, _, _ in cut["encounters spanning"][:4])
            out.append(((i, j), f"{label}: encounters on both sides ({names})"))
        if cut["follow scripts"]:
            out.append(((i, j), f"{label}: allies a script makes follow or migrates "
                                f"({', '.join(sorted({s for s, _, _, _ in cut['follow scripts']}))[:90]})"))
    return out


# ---------- output

def summary_text(result) -> str:
    out = [f"{result['map']}: floor (tags every piece carries) {mb(result['floor_bytes'])} MB"]
    for row in result["bsps"]:
        w = row["whole"]
        out.append(f"  {row['index']} {row['name']}: {row['clusters']} clusters, {row['portals']} portals; "
                   f"whole BSP {mb(w['bsp'])} + tags {mb(w['tags'])} = {mb(w['total'])} MB "
                   f"(split-measure's part tags {mb(row['split_measure_tag_bytes'])} before compression); "
                   f"smallest single cluster {mb(row['smallest_cluster_total'])}")
        for budget, p in row["plans"].items():
            if p["fits"]:
                out.append(f"    @{budget}: fits whole")
                continue
            out.append(f"    @{budget}: {len(p['pieces'])} pieces, {len(p['cuts'])} cuts")
            for k, piece in enumerate(p["pieces"]):
                c = piece["cost"]
                enc = ", ".join(e[0] for e in piece["describe"]["encounters"][:6])
                out.append(f"      piece {k + 1}: {len(piece['clusters'])} clusters, BSP {mb(c['bsp'])} "
                           f"tags {mb(c['tags'])} = {mb(c['total'])} {'fits' if piece['fits'] else 'OVER'}; {enc}")
            for cut in p["cuts"]:
                i, j = cut["pieces"]
                port = cut["portals"][0] if cut["portals"] else None
                out.append(f"      cut {i + 1}-{j + 1} at {fmt_point(cut['centre'])}: {len(cut['portals'])} portals"
                           + (f", largest {port['width']:.1f} x {port['height']:.1f} wu" if port else "")
                           + f"; {cut['direction']}")
            for _, text in p["problems"]:
                out.append(f"      ! {text}")
    return "\n".join(out)


def md_list(items, limit=8):
    items = list(items)
    if not items:
        return "none"
    text = ", ".join(items[:limit])
    if len(items) > limit:
        text += f", and {len(items) - limit} more"
    return text


def markdown_mission(result, budget, detail_limit=DETAIL_LIMIT) -> str:
    """a mission's plan at one budget: its BSPs; for each over the budget,
    its pieces and (up to detail_limit pieces) each cut, what is near it and
    what would cross it"""
    key = str(budget)
    limit = int(budget * MB)
    out = [f"### {result['map']} at {budget} MB", ""]
    out.append("| BSP | Clusters | BSP, best | Its tags, best | Total | Fits? | Pieces | Cuts | Pieces, seamless |")
    out.append("|---|---:|---:|---:|---:|---|---:|---:|---:|")
    for row in result["bsps"]:
        w = row["whole"]
        p = row["plans"][key]
        q = row["plans"][plan_key(budget, "seamless")]
        tag = " (cutscene set)" if row["cinematic"] else ""
        out.append(f"| {row['index']} {row['name']}{tag} | {row['clusters']} | {mb(w['bsp'])} | {mb(w['tags'])} | "
                   f"**{mb(w['total'])}** | {'yes' if p['fits'] else 'no'} | {1 if p['fits'] else len(p['pieces'])} | "
                   f"{0 if p['fits'] else len(p['cuts'])} | {1 if q['fits'] else len(q['pieces'])} |")
    out.append("")
    for row in result["bsps"]:
        p = row["plans"][key]
        if p["fits"]:
            continue
        w = row["whole"]
        over = [k for k, piece in enumerate(p["pieces"]) if not piece["fits"]]
        out.append(f"#### {result['map']} {row['index']} {row['name']} at {budget} MB: {len(p['pieces'])} "
                   f"piece{'s' if len(p['pieces']) != 1 else ''}, {len(p['cuts'])} cut{'s' if len(p['cuts']) != 1 else ''}" + (f", {len(over)} still over" if over else ""))
        out.append("")
        out.append(f"Whole: {mb(w['total'])} MB, {mb(w['total'] - limit)} over. The smallest single cluster, with "
                   f"the tags it needs: {mb(row['smallest_cluster_total'])} MB.")
        out.append("")
        out.append("| Piece | Clusters | BSP | Tags | Total | Fits? | + sees of neighbours | What is in it |")
        out.append("|---|---:|---:|---:|---:|---|---:|---|")
        for k, piece in enumerate(p["pieces"]):
            c = piece["cost"]
            d = piece["describe"]
            encounters = [f"{n}{'*' if ally else ''}{'' if share > 0.99 else f' ({share:.0%})'}"
                          for n, share, ally, _ in d["encounters"]]
            what = [f"encounters {md_list(encounters, 6)}"] if encounters else []
            if d["BSP switches"]:
                what.append("switch " + md_list(d["BSP switches"], 2))
            named_devices = [x for x in d["devices"] if "'" in x]
            if named_devices:
                what.append("devices " + md_list(named_devices, 3))
            if d["vehicles"]:
                what.append(f"{len(d['vehicles'])} vehicles ({md_list(sorted({v.split(' (')[0].split(' ')[0] for v in d['vehicles']}), 3)})")
            if d["cutscene flags"] and not encounters:
                what.append("flags " + md_list(d["cutscene flags"], 3))
            if d["player starts"]:
                what.append("player start")
            if not what and d["trigger volumes"]:
                what.append("volumes " + md_list(d["trigger volumes"], 3))
            box = piece["box"]
            if box:
                what.append(f"x {box[0][0]:.0f}..{box[1][0]:.0f}, y {box[0][1]:.0f}..{box[1][1]:.0f}, "
                            f"z {box[0][2]:.0f}..{box[1][2]:.0f}")
            out.append(f"| {k + 1} | {len(piece['clusters'])} | {mb(c['bsp'])} | {mb(c['tags'])} | **{mb(c['total'])}** | "
                       f"{'yes' if piece['fits'] else '**no**'} | {mb(piece['overlap'])}"
                       f"{'' if piece['fits_with_overlap'] else ' (then over)'} | {'; '.join(what) or 'nothing named'} |")
        out.append("")
        if len(p["pieces"]) > detail_limit:
            kinds = Counter()
            for cut in p["cuts"]:
                if cut["encounters spanning"]:
                    kinds["through an encounter"] += 1
                if cut["passable"] and any(v[5] for v in cut["vehicles"]):
                    kinds["where vehicles drive"] += 1
                if cut["follow scripts"]:
                    kinds["with allies following"] += 1
            out.append(f"Too many pieces to review cut by cut ({len(p['cuts'])} cuts: "
                       + (", ".join(f"{v} {k}" for k, v in kinds.most_common()) or "none flagged")
                       + "). The JSON (`--json`) has every cut.")
            out.append("")
        else:
            out.append("| Cut | Where (portal centre; size, wu) | Near it | What crosses | Which way |")
            out.append("|---|---|---|---|---|")
            for cut in p["cuts"]:
                i, j = cut["pieces"]
                if cut["portals"]:
                    q = cut["portals"][0]
                    where = (f"{fmt_point(q['centre'])}; {q['width']:.1f} × {q['height']:.1f}"
                             + (f" (+{len(cut['portals']) - 1} more portals)" if len(cut["portals"]) > 1 else ""))
                elif cut["pseudo"]:
                    where = f"{fmt_point(cut['centre'])}; no portal (separate areas)"
                else:
                    where = fmt_point(cut["centre"])
                near = cut["near"]
                bits = []
                for group, short in (("trigger volumes", "volumes"), ("BSP switches", "switch"),
                                     ("encounters", "encounters"), ("cutscene flags", "flags"),
                                     ("devices (doors, lifts)", "devices"), ("controls", "controls"),
                                     ("scenery", "scenery")):
                    names = list(dict.fromkeys(name for _, name, _ in near.get(group, []) if name))
                    if names:
                        bits.append(f"{short}: {md_list(names, 3)}")
                crossing = []
                driven = [v for v in cut["vehicles"] if v[5]]
                if driven:
                    crossing.append(f"{len(driven)} drivable vehicle{'s' if len(driven) > 1 else ''} in the two pieces (nearest "
                                    f"{driven[0][2]} {driven[0][0]:.0f} wu), "
                                    + ("a warthog fits through" if cut["passable"] else "too small to drive through"))
                if cut["vehicle scripts"]:
                    crossing.append("vehicle scripts " + md_list(sorted({s for s, _, _, _ in cut["vehicle scripts"]}), 3))
                if cut["encounters spanning"]:
                    crossing.append("encounters on both sides " + md_list(
                        [f"{n}{'*' if ally else ''} ({na}/{nb})" for n, na, nb, ally in cut["encounters spanning"]], 4))
                if cut["follow scripts"]:
                    crossing.append("allies follow/migrate: " + md_list(
                        sorted({f"{s} ({fn})" for s, fn, _, _ in cut["follow scripts"]}), 3))
                if cut["scripts spanning"]:
                    crossing.append(f"{len(cut['scripts spanning'])} script{'s' if len(cut['scripts spanning']) > 1 else ''} name both sides "
                                    f"({md_list(cut['scripts spanning'], 3)})")
                seen_ab, nb, seen_ba, na = cut["visible"]
                crossing.append(f"in view across {mb(max(seen_ab, seen_ba))} MB")
                way = ("possibly one way (floor or ceiling portal: a drop, shaft or lift)"
                       if cut["direction"].startswith("floor") else
                       "separate areas" if cut["direction"].startswith("no portal") else "two way")
                out.append(f"| {i + 1}–{j + 1} | {where} | {'; '.join(bits) or 'nothing named'} | "
                           f"{'; '.join(crossing)} | {way} |")
            out.append("")
        if p["problems"]:
            text = [t for _, t in p["problems"]]
            out.append("Can't be cut cleanly: " + " ".join(f"({n + 1}) {t}." for n, t in enumerate(text[:12]))
                       + (f" And {len(text) - 12} more." if len(text) > 12 else ""))
            out.append("")
    return "\n".join(out)


def mission_summary_row(result, budget, variant="doors"):
    key = plan_key(budget, variant)
    pieces = cuts = 0
    over = []
    hard = []
    for row in result["bsps"]:
        p = row["plans"][key]
        if p["fits"]:
            pieces += 1
            continue
        pieces += len(p["pieces"])
        cuts += len(p["cuts"])
        bad = [k for k, piece in enumerate(p["pieces"]) if not piece["fits"]]
        if bad:
            over.append(f"{row['name']} ({len(bad)} piece{'s' if len(bad) > 1 else ''} too big)")
        kinds = Counter()
        for _, text in p["problems"]:
            if "vehicle section" in text:
                kinds["vehicles"] += 1
            elif "encounters on both sides" in text:
                kinds["encounters"] += 1
            elif "cutscene set" in text:
                kinds["cutscene"] += 1
            elif "follow" in text:
                kinds["allies"] += 1
            elif "sightline" in text:
                kinds["sightlines"] += 1
        if kinds:
            hard.append(f"{row['name']}: " + ", ".join(f"{k} {v}" for k, v in kinds.most_common()))
    return {"bsps": len(result["bsps"]), "pieces": pieces, "cuts": cuts, "over": over, "hard": hard}


def summary_table(results, budget) -> str:
    out = ["| Mission | BSPs | Pieces | New load points | Pieces still over | Hard cuts (count) | "
           "Pieces, seamless | Load points, seamless |", "|---|---:|---:|---:|---|---|---:|---:|"]
    for result in results:
        s = mission_summary_row(result, budget)
        t = mission_summary_row(result, budget, "seamless")
        out.append(f"| {result['map']} | {s['bsps']} | {s['pieces']} | {s['cuts']} | {md_list(s['over'], 6)} | "
                   f"{'; '.join(s['hard']) or 'none'} | {t['pieces']} | {t['cuts']} |")
    return "\n".join(out)


def run(options) -> int:
    budgets = options.budget or list(DEFAULT_BUDGETS)
    results = []
    for path in options.maps:
        began = time.time()
        result, _ = plan_mission(path, options, budgets)
        result["timings"] = {"total": time.time() - began}
        print(summary_text(result), flush=True)
        results.append(result)
    if options.markdown:
        for budget in budgets:
            print(f"\n## At {budget} MB\n")
            print(summary_table(results, budget))
            for result in results:
                print()
                print(markdown_mission(result, budget))
    if options.json:
        options.json.write_text(json.dumps(results, indent=1, default=json_default))
    return 0


def json_default(value):
    if isinstance(value, (set, frozenset)):
        return sorted(value, key=str)
    if isinstance(value, int):
        return value
    return str(value)

"""A campaign mission written as one floor and its pieces (phase CPF; the design: an internal note,
the file: FORMAT.md "DCCP").

    convert_map campaign-pieces MAP -o OUT.dccp [--budget MB] [--planner doors|split] [--level exact|visual|timing]
                                [--gate-area A] [--lose S] [--lod N] [--json OUT]

Campaign only: nothing here runs in `convert`, and no multiplayer map's container changes.

1. **The cut.** split_plan's model of the mission, with door_plan's planner (cuts only at gates, `--gate-area`, fights
   losing at most `--lose`) or split_plan's, at `--budget` (a piece's tags and its BSP part: the campaign's tag cache)
   and the tag diet's `--level`. The level chooses the cut only: the diet is measured, not built, so a piece's bytes
   below are what the converter builds today.
2. **The tags.** The map's tag data trimmed as split_measure measures it (LOD cap, compressed prefixes, 256 free
   script nodes, no detail objects, GEOM blocks, encoded animations), then laid out once per piece (tag_rebuild's
   layout hook): the **head** (the tag data header, the instance table, every tag's name, the bytes no tag owns), the
   **floor** (the closure of the planner's floor roots), then, from a 32-byte boundary, the **piece's own tags** (the
   closure of what its clusters hold, less the floor). Every tag absent from a piece has its table address 0. The
   floor's bytes come out the same in every piece (checked), so they load once a mission; the table and the
   scenario's BSP words (the fix-ups) are written at each load.
3. **The BSP part.** The piece's BSP, linked at the top of the tag cache (its base and the tags' end on `--align`
   bytes, 32 by default: the GD-ROM's DMA; CPF had 4 KB), with each natively drawn material's GEOM block rebuilt
   from the piece's clusters' triangles alone, on the BSP's grid and in its vertex and surface numbering (cluster,
   render surface and vertex indices stay the BSP's). Phase CPF2's cuts (piece_cut.py): the collision BSP's other
   clusters' leaves emptied and what only they reach dropped and renumbered (`--no-collision-cut` keeps it whole),
   the leaves' surface references and the other clusters' subclusters and predicted resources (`--no-bsp-cut`).
4. **The checker** (always run): each piece's floor, tags and BSP within the tag cache; the floor identical across
   pieces; every tag the piece's clusters root and every tag a resident tag (or the piece's BSP, through its own
   clusters' materials and resources) references hard is resident; with the collision cut, piece_cut's check (the
   game's point and ray tests on the whole and the cut collision, every kept leaf's trees, the kept surfaces'
   topology) and the built BSP's collision blocks read back.
"""

import bisect
import json
import struct
import time
import zlib
from collections import Counter, defaultdict
from dataclasses import replace as dc_replace

from . import geometry, piece_cut, tag_rebuild, tag_walk, th_tables
from . import level_measure as lm
from . import split_measure as sm
from . import split_plan as sp
from .plugins import trim as trim_plugin
from .xbox_map import group_name

MAGIC = b"DCCP"
VERSION_MAJOR, VERSION_MINOR = 1, 1
TAG_CACHE_TOP = 0x8CFF0000          # HALO_PORT_TAG_CACHE_BASE_ADDRESS + its size: the top of RAM's tag cache (D124)
HEAD, FLOOR, OWN = 0, 1, 2          # the layout's classes of tag data bytes
OWN_ALIGNMENT = 32
INSTANCE_ADDRESS = 0x14
SCENARIO_STRUCTURE_BSPS, STRUCTURE_BSP_SIZE = 0x5A4, 0x20
HEADER_SIZE, PIECE_SIZE, GATE_SIZE, FIXUP_SIZE = 96, 64, 32, 8
HEADER_FORMAT = "<4sHH15I"           # 68 bytes, padded to HEADER_SIZE
NONE32 = 0xFFFFFFFF
FIT_BUDGETS = (5.128, 5.5, 5.977, 6.25, 6.5, 7.0)   # MiB: CM1's first heap peak on a10 leaves 5.128 (2026-12-03)
FLAG_RENDER_CUT = 0x1               # a piece's BSP part draws only its clusters' triangles
FLAG_COLLISION_CUT = 0x2            # its collision BSP cut to its clusters' leaves (piece_cut.py)
FLAG_BSP_CUT = 0x4                  # its BSP's other blocks cut to its clusters (piece_cut.py)


def align(value, step):
    return value + (-value % step)


# ---------- the cut

def plan_pieces(options):
    """the Plan and, per BSP, its pieces (lists of clusters) and its cuts (plan_mission's rows)"""
    from . import door_plan, tag_diet
    if options.planner == "doors":
        sp.Cutter = door_plan.GateCutter
    sp.VARIANTS = ("doors",)
    options.trim_lod = options.lod
    plan = sp.Plan(options.map, options)
    diet = tag_diet.Diet(plan, coarse=True)
    plan.best_before_diet = list(plan.tag_best)
    for level in tag_diet.LEVELS:
        tag_diet.apply(plan, diet, level)
        if level == options.level:
            break
    plan.gates = {"area": options.gate_area, "devices": False, "lose": options.lose}
    result, _ = sp.plan_mission(options.map, options, [options.budget], plan=plan)
    key = sp.plan_key(options.budget, "doors")
    bsps = []
    for b, row in enumerate(result["bsps"]):
        p = row["plans"][key]
        if p["fits"]:
            bsps.append({"name": row["name"], "pieces": [list(range(plan.models[b].cluster_count))],
                         "planned": [row["whole"]], "cuts": []})
        else:
            bsps.append({"name": row["name"], "pieces": [q["clusters"] for q in p["pieces"]],
                         "planned": [q["cost"] for q in p["pieces"]], "cuts": p["cuts"]})
    return plan, bsps


# ---------- which tags each piece holds

class Tags:
    """the reference graph as the bytes have it (before any diet), hard and soft"""

    def __init__(self, plan):
        self.plan = plan
        xmap, mission = plan.xmap, plan.mission
        self.count = len(xmap.tags)
        self.bsp_tags = set(mission.bsp_tags)
        self.scenario = mission.scenario.index
        self.globals = {t.index for t in xmap.tags if group_name(t.group) == "matg"}
        self.edges = defaultdict(set)           # hard: tag -> targets
        self.soft = Counter()                   # (from group, label) -> references a piece may leave absent
        self.bsp_refs = []                      # (b, label, offset, target): the BSP regions' references
        bsp_of_tag = {tag: b for b, tag in enumerate(mission.bsp_tags)}
        for tag, label, datum, region, offset in plan.walk.references:
            target = mission.tag_index(datum)
            if target is None or tag < 0 or target in self.bsp_tags:
                continue
            if region != 0:
                b = bsp_of_tag.get(tag)
                if b is not None:
                    self.bsp_refs.append((b, label, offset, target))
                continue
            if self.is_soft(tag, label):
                continue
            self.edges[tag].add(target)

    def is_soft(self, tag, label):
        """a reference the campaign may leave absent in a piece: the scenario's per-placement palettes and lists
        (an entry only a placement elsewhere uses), its BSP references, the globals' lists the campaign never reads"""
        if tag == self.scenario and (label.startswith("structure_bsp") or
                                     any(m in label for m in sm.PER_PART_LABELS)):
            return True
        return tag in self.globals and label.startswith(sm.GLOBALS_UNREAD)

    def closure(self, roots):
        seen, todo = set(), [r for r in roots if r is not None and r not in self.bsp_tags]
        while todo:
            t = todo.pop()
            if t in seen:
                continue
            seen.add(t)
            todo.extend(self.edges.get(t, ()))
        return seen

    def floor(self):
        plan = self.plan
        return self.closure(set(plan.floor_roots) | plan.roots_by_key.get((), set()))

    def piece_roots(self, b, clusters):
        roots = set()
        for k in self.plan.piece_keys(b, clusters):
            roots |= self.plan.roots_by_key.get(k, set())
        return roots

    def bsp_hard_targets(self, b, clusters):
        """the BSP's references a piece's clusters use: their predicted resources and skies, the shaders of the
        materials their surfaces use, the collision materials their leaves reach, and the BSP-wide ones"""
        model = self.plan.models[b]
        materials, collision = set(), set()
        for c in clusters:
            materials |= set(model.cluster_vertices[c])
            collision |= {model.collision_materials_of[s] for s in sp.bits_of(model.cluster_collision[c])}
        clusters = set(clusters)
        out = set()

        def within(ranges, offset):
            for begin, end, k in ranges:
                if begin <= offset < end:
                    return k
            return None

        for bb, label, offset, target in self.bsp_refs:
            if bb != b:
                continue
            if label.startswith("clusters[].predicted_resources"):
                if within(model.predicted_ranges, offset) in clusters:
                    out.add(target)
            elif label.startswith("lightmaps[].materials[]"):
                if within(model.material_ranges, offset) in materials:
                    out.add(target)
            elif label.startswith("collision_materials[]"):
                if within(model.collision_material_ranges, offset) in collision:
                    out.add(target)
            else:
                out.add(target)
        return out


# ---------- the layout

class PieceRebuild(tag_rebuild.Rebuild):
    """Rebuild whose kept ranges are also cut where a tag's bytes begin and end (so a tag moves alone)"""

    def __init__(self, xmap, walk):
        super().__init__(xmap, walk)
        self.splits = {}

    def _pieces(self, region):
        pieces = super()._pieces(region)
        cuts = self.splits.get(region.index)
        if not cuts:
            return pieces
        out = []
        for piece in pieces:
            if piece.data is not None:
                out.append(piece)
                continue
            low = bisect.bisect_right(cuts, piece.start)
            high = bisect.bisect_left(cuts, piece.end)
            position = piece.start
            for at in cuts[low:high]:
                out.append(tag_rebuild.Piece(position, at))
                position = at
            out.append(tag_rebuild.Piece(position, piece.end))
        return out


def owners(plan, rebuild):
    """the tag data cut into (start, end, owner) intervals: a tag's index, or -1 for the head (the header, the
    instance table, the names, what no tag owns)"""
    walk, xmap = plan.walk, plan.xmap
    tags = walk.regions[0]
    data = xmap.data
    rows = []
    for claim in walk.claims:
        if claim.region != 0:
            continue
        if claim.kind == "names" or claim.kind in ("header", "table"):
            rows.append((claim.offset, claim.offset + claim.size, -1))
        elif claim.tag >= 0:
            rows.append((claim.offset, claim.offset + claim.size, claim.tag))
    # the models' buffer objects and their vertex and index data, put to each model (split_measure's sizes)
    ranges = tag_walk.buffer_ranges(walk, rebuild.gaps)
    for instance in xmap.tags_of("mode"):
        for g in xmap.block(instance.offset + trim_plugin.MODEL_GEOMETRIES, trim_plugin.GEOMETRY_SIZE):
            for part in xmap.block(g + trim_plugin.GEOMETRY_PARTS, trim_plugin.PART_SIZE):
                for field in (trim_plugin.PART_VERTEX_BUFFER_OBJECT, trim_plugin.PART_TRIANGLE_BUFFER_OBJECT):
                    buffer_object = struct.unpack_from("<I", data, part + field)[0] - tags.base
                    if not 0 <= buffer_object < tags.size:
                        continue
                    rows.append((buffer_object, buffer_object + trim_plugin.BUFFER_SIZE, instance.index))
                    address = struct.unpack_from("<I", data, tags.file_offset + buffer_object + 4)[0]
                    span = ranges.get((0, address - tags.base))
                    if span:
                        rows.append((span[0], span[1], instance.index))
    rows.sort()
    out, end = [], 0
    for start, stop, owner in rows:
        if stop <= end:
            continue
        start = max(start, end)
        if start > end:
            # (bytes no claim names: the previous tag's unread blocks, or the head's)
            out.append((end, start, out[-1][2] if out else -1))
        out.append((start, stop, owner))
        end = stop
    if end < tags.size:
        out.append((end, tags.size, out[-1][2] if out else -1))
    # merge neighbours of one owner
    merged = []
    for row in out:
        if merged and merged[-1][2] == row[2] and merged[-1][1] == row[0]:
            merged[-1] = (merged[-1][0], row[1], row[2])
        else:
            merged.append(row)
    return merged


def new_offset(pieces, offset):
    """where an original offset went in a built region (None: dropped)"""
    for piece in pieces:
        if piece.start <= offset < piece.end:
            if piece.data is not None:
                return piece.new_start if offset == piece.start else None
            return piece.new_start + offset - piece.start
    return None


# ---------- the build

class Builder:
    def __init__(self, plan, bsps, options):
        self.plan, self.bsps, self.options = plan, bsps, options
        self.xmap, self.walk = plan.xmap, plan.walk
        self.cache_size = int(options.budget * sp.MB) & ~0xFFF
        self.cache_base = TAG_CACHE_TOP - self.cache_size
        self.tags = Tags(plan)
        began = time.time()
        rebuild = self.rebuild = PieceRebuild(self.xmap, self.walk)
        trimmer = trim_plugin.Trimmer(self.xmap, self.walk, rebuild)
        if options.lod is not None and options.lod < 4:
            trimmer.lod(options.lod, True)
        trimmer.compressed_prefix(True)
        trimmer.script_nodes(256, True)
        trimmer.detail_objects(True)
        trimmer.geometry({"structure", "models"}, True)
        if options.animations:
            trimmer.animations(sm.animation_options(), True)
        self.timings = {"trims": time.time() - began}
        self.owner_rows = owners(plan, rebuild)
        self.owner_starts = [row[0] for row in self.owner_rows]
        rebuild.splits = {0: sorted({row[0] for row in self.owner_rows} | {row[1] for row in self.owner_rows})}
        self.tag_extent = defaultdict(list)
        for start, end, owner in self.owner_rows:
            if owner >= 0:
                self.tag_extent[owner].append((start, end))
        tags = self.walk.regions[0]
        data = self.xmap.data
        instances = struct.unpack_from("<I", data, tags.file_offset)[0] - tags.base
        self.table = (instances, instances + len(self.xmap.tags) * 0x20)
        # the scenario's structure BSP words (file offset, size, address), set by the loader from the piece
        scenario = self.plan.mission.scenario
        self.bsp_words = [o - tags.file_offset for o in self.xmap.block(scenario.offset + SCENARIO_STRUCTURE_BSPS,
                                                                       STRUCTURE_BSP_SIZE)]
        for at in self.bsp_words:
            rebuild.patch(0, at, bytes(12))
        # the structure materials' blocks and sources, by BSP region and element
        self.blocks = plan.blocks
        self.floor = self.tags.floor()
        # the BSP cuts' bookkeeping
        self.collisions, self.cut_maps = {}, {}
        self.block_claims, self.claims_by_pointer_region = {}, defaultdict(list)
        for claim in self.walk.claims:
            if claim.pointer and claim.region > 0:
                self.block_claims[claim.pointer] = claim
                self.claims_by_pointer_region[claim.pointer[0]].append(claim)

    def owner_of(self, offset):
        i = bisect.bisect_right(self.owner_starts, offset) - 1
        return self.owner_rows[i][2] if i >= 0 else -1

    def layout(self, region, piece):
        if region != 0:
            return None
        owner = self.owner_of(piece.start)
        cls = HEAD if owner < 0 else FLOOR if owner in self.floor else OWN
        return (cls, piece.start)

    def piece_block(self, block, surfaces):
        """a structure material's block with only the triangles on these BSP surfaces"""
        source = block.source
        keep = [i for i, s in enumerate(source.surfaces) if source.first_surface + s in surfaces]
        if len(keep) == len(source.triangles):
            return block.data
        triangles = [source.triangles[i] for i in keep]
        material_surfaces = [source.surfaces[i] for i in keep]
        piece = dc_replace(source, triangles=triangles, surfaces=material_surfaces)
        meshlets = geometry.build_meshlets(triangles, material_surfaces, source.positions) if triangles else []
        return geometry.encode(piece, meshlets, block.position_step).data

    def build_piece(self, b, clusters, resident):
        rebuild = self.rebuild
        region = b + 1
        saved_dropped = {k: list(v) for k, v in rebuild.dropped.items()}
        saved_replaced = {k: dict(v) for k, v in rebuild.replaced.items()}
        saved_patches = dict(rebuild.patches)
        try:
            # the absent tags' bytes, and every other BSP
            for t, extent in self.tag_extent.items():
                if t not in resident:
                    for start, end in extent:
                        rebuild.drop(0, start, end - start)
            for r in self.walk.regions[1:]:
                if r.index != region:
                    rebuild.drop(r.index, 0, r.size)
            # absent tags' table addresses
            for t in range(len(self.xmap.tags)):
                if t not in resident and self.xmap.tags[t].offset >= 0:
                    rebuild.patch(0, self.table[0] + t * 0x20 + INSTANCE_ADDRESS, bytes(4))
            # the BSP's materials drawn by the piece's clusters only
            model = self.plan.models[b]
            surfaces = set()
            for c in clusters:
                surfaces |= model.cluster_surfaces[c]
            render = 0
            for element, block in self.blocks.get(region, {}).items():
                source = block.source
                data = self.piece_block(block, surfaces)
                if source.data_offset in rebuild.replaced[region]:
                    end = rebuild.replaced[region][source.data_offset][0]
                    rebuild.replaced[region][source.data_offset] = (end, data)
                    rebuild.patch(region, element + geometry.MATERIAL_COMPRESSED_DATA, struct.pack("<i", len(data)))
                render += len(data)
            cut = {}
            if self.options.collision_cut:
                cut["collision"] = self.cut_collision(b, clusters, region)
            if self.options.bsp_cut:
                cut["other"] = self.cut_other(b, clusters, region)
            # patches of bytes now dropped
            cuts = {}
            for r, rows in rebuild.dropped.items():
                merged = []
                for s, e in sorted(rows):
                    if merged and s <= merged[-1][1]:
                        merged[-1][1] = max(merged[-1][1], e)
                    else:
                        merged.append([s, e])
                cuts[r] = merged
            for (r, offset) in list(rebuild.patches):
                rows = cuts.get(r, [])
                i = bisect.bisect_right(rows, [offset, 1 << 62]) - 1
                if i >= 0 and rows[i][0] <= offset < rows[i][1]:
                    del rebuild.patches[(r, offset)]
            rebuild.layout = self.layout
            rebuild.class_alignment = {OWN: OWN_ALIGNMENT}
            top = self.cache_base + self.cache_size

            def bases(index, size):
                if index == 0:
                    return self.cache_base
                return (top - size) & -self.options.align if index == region else 0

            built = rebuild.build(bases)
        finally:
            rebuild.dropped, rebuild.replaced, rebuild.patches = saved_dropped, saved_replaced, saved_patches
            rebuild.layout = None
        image = built.regions[0]
        pieces = built.pieces[0]
        floor_end = 0
        for piece in pieces:
            owner = self.owner_of(piece.start)
            if owner < 0 or owner in self.floor:
                size = len(piece.data) if piece.data is not None else piece.end - piece.start
                floor_end = max(floor_end, piece.new_start + size)
        floor_end = align(floor_end, OWN_ALIGNMENT)
        table = (new_offset(pieces, self.table[0]), new_offset(pieces, self.table[0]) + self.table[1] - self.table[0])
        fixups = [new_offset(pieces, at) for at in self.bsp_words]
        return {"image": image, "floor_end": floor_end, "table": table, "fixups": fixups,
                "bsp": built.regions[region], "bsp_base": built.bases[region], "render": render,
                "pointers": built.moved, "cut": cut, "bsp_pieces": built.pieces[region]}

    # ---------- the BSP cuts (piece_cut.py)

    def keep_leaves(self, b, clusters):
        """the BSP's leaves the piece keeps: its clusters', and any of no cluster"""
        model = self.plan.models[b]
        clusters = set(clusters)
        return {leaf for leaf, c in enumerate(model.leaf_cluster)
                if c in clusters or not 0 <= c < model.cluster_count}

    def collision(self, b):
        if b not in self.collisions:
            model = self.plan.models[b]
            self.collisions[b] = piece_cut.Collision(model.data, model.bm.reader, model.root)
        return self.collisions[b]

    def edit_range(self, region, start, end):
        """refuses an edit of bytes another edit already took"""
        rebuild = self.rebuild
        for s, e in rebuild.dropped[region]:
            if s < end and start < e:
                raise ValueError(f"region {region} {start:#x}..{end:#x}: already dropped ({s:#x}..{e:#x})")
        for s, (e, _) in rebuild.replaced[region].items():
            if s < end and start < e:
                raise ValueError(f"region {region} {start:#x}..{end:#x}: already replaced ({s:#x}..{e:#x})")

    def replace_block(self, region, header, start, old_size, data, element_size):
        """a tag block's elements replaced by data (a whole number of elements): its count patched"""
        rebuild = self.rebuild
        file_offset = self.walk.regions[region].file_offset
        if start is None:
            if data:
                raise ValueError("new elements for an empty block")
            return
        offset = start - file_offset
        self.edit_range(region, offset, offset + old_size)
        rebuild.replace(region, offset, old_size, data)
        rebuild.patch(region, header - file_offset, struct.pack("<i", len(data) // element_size))

    def empty_block(self, region, header):
        """a tag block emptied: its bytes and everything only they lead to dropped, count and address 0"""
        rebuild = self.rebuild
        file_offset = self.walk.regions[region].file_offset
        at = header - file_offset
        claim = self.block_claims.get((region, at + 4))
        if struct.unpack_from("<i", self.xmap.data, header)[0] <= 0 or claim is None:
            return 0
        dropped = 0
        for c in [claim] + self.claim_descendants(claim):
            rebuild.drop(region, c.offset, c.size)
            dropped += c.size
        rebuild.patch(region, at, bytes(8))
        return dropped

    def claim_descendants(self, claim):
        out, todo = [], [claim]
        while todo:
            current = todo.pop()
            for other in self.claims_by_pointer_region.get(current.region, []):
                if current.offset <= other.pointer[1] < current.offset + current.size and other is not current:
                    out.append(other)
                    todo.append(other)
        return out

    def cut_collision(self, b, clusters, region):
        model = self.plan.models[b]
        coll = self.collision(b)
        if coll.element is None:
            return None
        keep = self.keep_leaves(b, clusters)
        blocks, maps = piece_cut.cut_collision(coll, keep)
        before = sum(coll.block_bytes().values())
        for name, data in blocks.items():
            field, size, _ = piece_cut.COLLISION[name]
            self.replace_block(region, coll.element + field, coll.starts[name], len(coll.rows[name]) * size,
                               data, size)
        # the blocks indexed by collision surface and edge
        data, reader = model.data, model.bm.reader
        surfaces = sorted(maps["surfaces"])
        edges = sorted(maps["edges"])
        follow = 0
        for header, order, total in ((piece_cut.SBSP_PATHFINDING_SURFACES, surfaces, len(coll.surfaces)),
                                     (piece_cut.SBSP_PATHFINDING_EDGES, edges, len(coll.edges))):
            count, start = reader.block(model.root + header, 1)
            if (header == piece_cut.SBSP_PATHFINDING_EDGES and count >= 4 and
                    struct.unpack_from("<I", data, start)[0] == th_tables.MAGIC):
                # (phase CM4-T: the hidden transparent pieces' tables, not a collision edge's bytes: kept whole)
                continue
            if count and count == total:
                self.replace_block(region, model.root + header, start, count, bytes(data[start + i] for i in order), 1)
                follow += count - len(order)
            elif count:
                raise ValueError(f"BSP {b}: {count} pathfinding bytes for {total} collision elements")
        for element in self.breakable_elements(model):
            old = struct.unpack_from("<i", data, element + piece_cut.BREAKABLE_COLLISION_SURFACE)[0]
            self.rebuild.patch(region, element + piece_cut.BREAKABLE_COLLISION_SURFACE - model.region.file_offset,
                               struct.pack("<i", maps["surfaces"].get(old, piece_cut.NONE)))
        after = sum(len(d) for d in blocks.values()) + sum(
            len(coll.rows[name]) * piece_cut.COLLISION[name][1] for name in coll.rows if name not in blocks)
        self.cut_maps[(b, tuple(clusters))] = (blocks, maps, keep)
        return {"before": before, "after": after, "pathfinding_saved": follow,
                "surfaces": len(surfaces), "of_surfaces": len(coll.surfaces),
                "leaf_surfaces": len(maps["leaf_surfaces"])}

    def breakable_elements(self, model):
        count, start = model.bm.reader.block(model.root + piece_cut.SBSP_BREAKABLE_SURFACES,
                                             piece_cut.BREAKABLE_SURFACE_SIZE)
        return [start + i * piece_cut.BREAKABLE_SURFACE_SIZE for i in range(count)] if count else []

    def cut_other(self, b, clusters, region):
        model = self.plan.models[b]
        data, reader = model.data, model.bm.reader
        keep = self.keep_leaves(b, clusters)
        saved = Counter()
        leaves, references, leaves_size, references_size = piece_cut.leaf_surface_references(
            data, reader, model.root, keep)
        count, start = reader.block(model.root + lm.SBSP_LEAVES, piece_cut.LEAF_SIZE)
        self.replace_block(region, model.root + lm.SBSP_LEAVES, start, leaves_size, leaves, piece_cut.LEAF_SIZE)
        count, start = reader.block(model.root + lm.SBSP_SURFACE_REFERENCES, piece_cut.SURFACE_REFERENCE_SIZE)
        self.replace_block(region, model.root + lm.SBSP_SURFACE_REFERENCES, start, references_size, references,
                           piece_cut.SURFACE_REFERENCE_SIZE)
        saved["surface_references"] = references_size - len(references)
        clusters = set(clusters)
        for c in range(model.cluster_count):
            if c in clusters:
                continue
            element = model.cluster_start + c * lm.CLUSTER_SIZE
            for name, field in (("predicted_resources", piece_cut.CLUSTER_PREDICTED_RESOURCES),
                                ("subclusters", piece_cut.CLUSTER_SUBCLUSTERS),
                                ("surface_indices", piece_cut.CLUSTER_SURFACE_INDICES)):
                saved[name] += self.empty_block(region, element + field)
        return dict(saved)

    def tag_gap(self, resident, planned, built):
        """the built tags against the planner's: what each lever the plan counts and the converter does not build
        yet is worth in this piece"""
        plan, mission = self.plan, self.plan.mission
        planned_set = set(sp.bits_of(planned["extra_bits"] | plan.floor_bits))
        size = {t: mission.tag_size(t) for t in resident}
        trimmed = sum(size.values())
        return {"built": built, "head_and_padding": built - trimmed,
                "per_tag_levers": sum(size[t] - plan.best_before_diet[t] for t in resident),
                "diet": sum(plan.best_before_diet[t] - plan.tag_best[t] for t in resident & planned_set),
                "diet_closure": sum(plan.best_before_diet[t] for t in resident - planned_set),
                "diet_closure_tags": len(resident - planned_set),
                "scenario_cut": round(planned["scenario_saving"]), "planned": round(planned["tags"])}

    def bsp_labels(self, b):
        """the BSP's bytes by block, as the Xbox has them (its largest)"""
        labels = Counter()
        for c in self.walk.claims:
            if c.region == b + 1:
                labels[c.label.split(".")[0].split("[")[0]] += c.size
        return dict(labels.most_common(12))

    def bsp_composition(self, b, size, render, cut):
        collision = sum(c.size for c in self.walk.claims if c.region == b + 1 and c.label.startswith("collision_bsp"))
        if cut.get("collision"):
            collision -= cut["collision"]["before"] - cut["collision"]["after"]
        return {"render": render, "collision": collision, "rest": size - render - collision}

    def run(self):
        out = {"pieces": [], "floor": None}
        floor_image = None
        index = 0
        self.records = []
        for b, row in enumerate(self.bsps):
            for k, clusters in enumerate(row["pieces"]):
                began = time.time()
                own = self.tags.closure(self.tags.piece_roots(b, clusters)
                                        | self.tags.bsp_hard_targets(b, clusters)) - self.floor
                resident = self.floor | own
                built = self.build_piece(b, clusters, resident)
                image, floor_end, table = built["image"], built["floor_end"], built["table"]
                masked = bytearray(image[:floor_end])
                masked[table[0]:table[1]] = bytes(table[1] - table[0])
                if floor_image is None:
                    floor_image = bytes(masked)
                    out["floor"] = {"bytes": floor_end, "table": table[1] - table[0], "tags": len(self.floor),
                                    "head": None}
                problems = []
                if bytes(masked) != floor_image:
                    first = next(i for i in range(min(len(masked), len(floor_image)))
                                 if masked[i] != floor_image[i]) if len(masked) == len(floor_image) else -1
                    problems.append(f"the floor differs from the first piece's (first byte {first:#x})")
                own_bytes = len(image) - floor_end
                tags_end = align(len(image), self.options.align)
                bsp = built["bsp"]
                total = tags_end + (self.cache_base + self.cache_size - built["bsp_base"])
                if self.cache_base + tags_end > built["bsp_base"]:
                    problems.append("the tags run into the BSP")
                problems += self.check(b, clusters, resident)
                checked = self.check_cut(b, clusters, built)
                if checked and (checked["differences"] or checked["topology_differences"] or
                                checked["leaf_differences"] or checked["read_back"]):
                    problems.append(f"the cut collision differs: {checked['differences']} tests, "
                                    f"{checked['leaf_differences']} leaves, {checked['topology_differences']} surfaces, "
                                    f"{checked['read_back']} blocks read back")
                planned = row["planned"][k]
                gap = self.tag_gap(resident, planned, floor_end + own_bytes)
                record = {"index": index, "bsp": b, "bsp_name": row["name"], "piece": k, "clusters": clusters,
                          "own_tags": len(own), "own_bytes": own_bytes, "bsp_bytes": len(bsp),
                          "bsp_parts": self.bsp_composition(b, len(bsp), built["render"], built["cut"]),
                          "resident": floor_end + own_bytes + len(bsp), "tag_cache": total,
                          "fits": total <= self.cache_size, "over": max(0, total - self.cache_size),
                          "planned": {"total": round(planned["total"]), "tags": round(planned["tags"]),
                                      "bsp": round(planned["bsp"]), "render": round(planned["render"]),
                                      "collision": round(planned["collision"]), "rest": round(planned["rest"]),
                                      "collision_xbox": round(planned["collision_xbox"]),
                                      "scenario_saving": round(planned["scenario_saving"])},
                          "tag_gap": gap, "read": (table[1] - table[0]) + own_bytes + len(bsp),
                          "problems": problems, "seconds": round(time.time() - began, 1),
                          "cut": built["cut"], "collision_check": checked}
                self.records.append((record, image[floor_end:], image[table[0]:table[1]], bsp, built))
                out["pieces"].append(record)
                print(f"{row['name']} {k}: own {own_bytes / sp.MB:.2f} + bsp {len(bsp) / sp.MB:.2f} "
                      f"= {total / sp.MB:.2f} MiB of {self.cache_size / sp.MB:.3f} "
                      f"(planned {planned['total'] / sp.MB:.2f}){' PROBLEMS: ' + '; '.join(problems) if problems else ''}",
                      flush=True)
                index += 1
        self.floor_image = floor_image
        self.fixups = self.records[0][4]["fixups"]
        self.table_at = self.records[0][4]["table"]
        return out

    def check_cut(self, b, clusters, built):
        """the cut collision against the whole BSP's (piece_cut.check_collision), and the built BSP part's blocks
        read back against the cut's"""
        key = (b, tuple(clusters))
        if key not in self.cut_maps:
            return None
        blocks, maps, keep = self.cut_maps.pop(key)
        model = self.plan.models[b]
        whole = self.collision(b)
        cut = piece_cut.CutCollision(whole, blocks)
        inside = set(clusters)
        gates = [p for p in model.portals if (p["clusters"][0] in inside) != (p["clusters"][1] in inside)]
        counts, differences = piece_cut.check_collision(whole, cut, maps, keep, model.leaf_cluster, clusters, model,
                                                        gates, seed=b * 1000 + len(clusters),
                                                        points=self.options.check_points)
        counts["gates"] = len(gates)
        # the BSP part as built holds the cut's blocks
        bsp, base = built["bsp"], built["bsp_base"]
        counts["read_back"] = self.read_back(b, bsp, base, blocks, built["bsp_pieces"])
        if differences:
            counts["first_differences"] = [str(d) for d in differences[:5]]
        return counts

    def read_back(self, b, bsp, base, blocks, pieces):
        """the built BSP's collision blocks (found through its pointers) against the cut's bytes: problems"""
        model = self.plan.models[b]
        root = new_offset(pieces, model.root - model.region.file_offset)
        problems = 0
        count, address = struct.unpack_from("<iI", bsp, root + lm.SBSP_COLLISION_BSP)
        element = address - base
        for name, data in blocks.items():
            field, size, _ = piece_cut.COLLISION[name]
            n, at = struct.unpack_from("<iI", bsp, element + field)
            got = bsp[at - base:at - base + n * size] if n else b""
            problems += got != data or n * size != len(data)
        return problems

    def check(self, b, clusters, resident):
        """every tag the piece's clusters root, and every hard reference of a resident tag or of the piece's BSP
        through its own clusters, is resident"""
        problems = []
        missing_roots = {t for t in self.tags.piece_roots(b, clusters) | self.floor
                         if t is not None and t not in resident and t not in self.tags.bsp_tags}
        if missing_roots:
            problems.append(f"{len(missing_roots)} rooted tags absent")
        missing = set()
        for t in resident:
            missing |= {x for x in self.tags.edges.get(t, ()) if x not in resident}
        missing |= {x for x in self.tags.bsp_hard_targets(b, clusters) if x not in resident}
        if missing:
            names = ", ".join(self.xmap.tags[x].name for x in sorted(missing)[:4])
            problems.append(f"{len(missing)} referenced tags absent ({names})")
        return problems

    # ---------- the file

    def write(self, path):
        pieces = self.records
        gates = []
        bsp_piece = {}
        first_piece = {}
        for record, *_ in pieces:
            first_piece.setdefault(record["bsp"], record["index"])
            for c in record["clusters"]:
                bsp_piece[(record["bsp"], c)] = record["index"]
        doors = [r for r in self.plan.placed if r["kind"] in ("machines", "controls")
                 and any(w in r["type"].lower() for w in ("door", "lift", "elevator", "gate", "hatch"))]
        gate_rows = []
        for b, row in enumerate(self.bsps):
            for cut in row["cuts"]:
                i, j = cut["pieces"]
                pi, pj = first_piece[b] + i, first_piece[b] + j
                centre = cut.get("centre") or (0.0, 0.0, 0.0)
                near = min(((sp.distance(centre, r["point"]), r) for r in doors
                            if any(k[0] == b for k in r["keys"])), default=(None, None), key=lambda x: x[0] or 0)
                door = near[1]["element"] if near[1] is not None and near[0] <= 6.0 else None
                door_index = NONE32
                if door is not None:
                    door_index = self.door_index(door)
                area = sum(p["area"] for p in cut.get("portals", []))
                for a, c in ((pi, pj), (pj, pi)):
                    gate_rows.append((a, c, centre, area, door_index))
        by_piece = defaultdict(list)
        for row in gate_rows:
            by_piece[row[0]].append(row)
        blob = bytearray(HEADER_SIZE)
        piece_table = len(blob)
        blob += bytes(PIECE_SIZE * len(pieces))
        # the floor: loaded once a mission at the tag cache's base
        blob += bytes(-len(blob) % 0x800)
        floor_at = len(blob)
        blob += self.floor_image
        fixups_at = align(len(blob), 32)
        blob += bytes(fixups_at - len(blob))
        for b, at in enumerate(self.fixups):
            blob += struct.pack("<II", at, b)
        cluster_maps = {}
        for b, row in enumerate(self.bsps):
            cluster_maps[b] = len(blob)
            n = self.plan.models[b].cluster_count
            blob += struct.pack(f"<{n}H", *[bsp_piece.get((b, c), 0xFFFF) for c in range(n)])
            blob += bytes(-len(blob) % 4)
        gates_at = {}
        for p in range(len(pieces)):
            gates_at[p] = len(blob)
            for a, c, centre, area, door in by_piece.get(p, []):
                blob += struct.pack("<HH3ffII4x", c, pieces[c][0]["bsp"], *centre, area, door, 0)
        for record, own, table, bsp, built in pieces:
            p = record["index"]
            at = {}
            for name, part in (("table", table), ("tags", own), ("bsp", bsp)):
                blob += bytes(-len(blob) % 0x800)
                at[name] = len(blob)
                blob += part
            crc = zlib.crc32(table + own + bsp) & NONE32
            struct.pack_into("<HHIIIIIIIIIIHH16x", blob, piece_table + p * PIECE_SIZE,
                             record["bsp"], record["piece"], at["table"], at["tags"], len(own),
                             at["bsp"], len(bsp), built["bsp_base"], gates_at[p], len(by_piece.get(p, [])),
                             cluster_maps[record["bsp"]], crc, len(record["clusters"]), 0)
        blob += bytes(-len(blob) % 0x800)
        struct.pack_into(HEADER_FORMAT, blob, 0, MAGIC, VERSION_MAJOR, VERSION_MINOR, len(blob),
                         self.xmap.tag_checksum & NONE32, self.cache_base, self.cache_size, floor_at,
                         len(self.floor_image), self.table_at[0], self.table_at[1] - self.table_at[0],
                         len(pieces), piece_table, len(self.bsps), len(self.xmap.tags), len(self.fixups), fixups_at,
                         FLAG_RENDER_CUT | (FLAG_COLLISION_CUT if self.options.collision_cut else 0) |
                         (FLAG_BSP_CUT if self.options.bsp_cut else 0))
        path.write_bytes(bytes(blob))
        return {"file": len(blob), "floor_at": floor_at, "gates": len(gate_rows)}

    def door_index(self, element):
        """a door's index in the scenario's machines (the order the game creates them)"""
        machines = [r["element"] for r in self.plan.placed if r["kind"] == "machines"]
        return machines.index(element) if element in machines else NONE32


def read(path):
    """the container's header and piece table, as a loader reads them"""
    data = path.read_bytes()
    fields = struct.unpack_from(HEADER_FORMAT, data, 0)
    names = ("magic", "major", "minor", "file_size", "tag_checksum", "tag_cache_base", "tag_cache_size", "floor_offset",
             "floor_size", "table_offset", "table_size", "piece_count", "piece_table", "bsp_count", "tag_count",
             "fixup_count", "fixup_offset", "flags")
    head = dict(zip(names, fields))
    pieces = []
    for p in range(head["piece_count"]):
        row = struct.unpack_from("<HHIIIIIIIIIIHH", data, head["piece_table"] + p * PIECE_SIZE)
        pieces.append(dict(zip(("bsp", "piece", "table_offset", "tags_offset", "tags_size", "bsp_offset", "bsp_size",
                                "bsp_base", "gates_offset", "gate_count", "cluster_map", "crc32", "clusters",
                                "reserved"), row)))
    return head, pieces, data


def verify_file(path, builder):
    """the file read back: each piece's image (floor, table, own tags; the BSP) as a load would lay it out,
    against the build's"""
    head, pieces, data = read(path)
    problems = []
    if head["magic"] != MAGIC or head["major"] != VERSION_MAJOR:
        problems.append("header")
    for p, (record, own, table, bsp, built) in zip(pieces, builder.records):
        image = bytearray(data[head["floor_offset"]:head["floor_offset"] + head["floor_size"]])
        image[head["table_offset"]:head["table_offset"] + head["table_size"]] = \
            data[p["table_offset"]:p["table_offset"] + head["table_size"]]
        image += data[p["tags_offset"]:p["tags_offset"] + p["tags_size"]]
        if bytes(image) != built["image"]:
            problems.append(f"piece {record['index']}: the tag image read back differs")
        if data[p["bsp_offset"]:p["bsp_offset"] + p["bsp_size"]] != bsp:
            problems.append(f"piece {record['index']}: the BSP read back differs")
        crc = zlib.crc32(data[p["table_offset"]:p["table_offset"] + head["table_size"]] +
                         data[p["tags_offset"]:p["tags_offset"] + p["tags_size"]] +
                         data[p["bsp_offset"]:p["bsp_offset"] + p["bsp_size"]]) & NONE32
        if crc != p["crc32"]:
            problems.append(f"piece {record['index']}: crc")
    return problems


def run(options) -> int:
    began = time.time()
    plan, bsps = plan_pieces(options)
    planned = time.time() - began
    builder = Builder(plan, bsps, options)
    report = builder.run()
    written = builder.write(options.output)
    problems = verify_file(options.output, builder)
    pieces = report["pieces"]
    names = [t for t in range(len(plan.xmap.tags))]
    floor_tags_bytes = report["floor"]["bytes"]
    out = {"map": plan.name, "budget": options.budget, "tag_cache_size": builder.cache_size,
           "tag_cache_base": builder.cache_base, "planner": options.planner, "level": options.level,
           "gate_area": options.gate_area, "lose": options.lose, "floor": report["floor"], "pieces": pieces,
           "load_points": sum(len(row["cuts"]) for row in bsps), "file": written,
           "read_problems": problems, "seconds": {"plan": round(planned), "all": round(time.time() - began)},
           "fit": sum(r["fits"] for r in pieces), "tag_count": len(names),
           "fit_at": {str(mb): sum(r["tag_cache"] <= int(mb * sp.MB) & ~0xFFF for r in pieces) for mb in FIT_BUDGETS},
           "mean": sum(r["tag_cache"] for r in pieces) / len(pieces), "worst": max(r["tag_cache"] for r in pieces),
           "levers": {"collision_cut": options.collision_cut, "bsp_cut": options.bsp_cut, "align": options.align},
           "collision_check": {k: sum((r["collision_check"] or {}).get(k, 0) for r in pieces)
                               for k in ("points", "rays", "gate_points", "gate_rays", "hits", "beyond", "differences",
                                         "leaves", "leaf_differences", "topology", "topology_differences",
                                         "read_back")},
           "bsp_labels": {row["name"]: builder.bsp_labels(b) for b, row in enumerate(bsps)}}
    over = [r for r in pieces if not r["fits"]]
    bad = [r for r in pieces if r["problems"]]
    print(f"{plan.name}: {len(pieces)} pieces, {out['load_points']} load points; floor {floor_tags_bytes / sp.MB:.3f} MiB "
          f"({report['floor']['tags']} tags, table {report['floor']['table'] / 1024:.0f} KB); "
          f"{out['fit']} fit {builder.cache_size / sp.MB:.3f} MiB, {len(over)} over; file {written['file'] / sp.MB:.1f} MiB; "
          f"checker: {len(bad)} pieces with problems, read-back {len(problems)} problems")
    print("fit at " + ", ".join(f"{mb} MiB {n}" for mb, n in out["fit_at"].items()) +
          f"; mean {out['mean'] / sp.MB:.2f}, worst {out['worst'] / sp.MB:.2f} MiB")
    if options.collision_cut:
        c = out["collision_check"]
        print(f"collision check: {c['points'] + c['gate_points']} points, {c['rays'] + c['gate_rays']} rays "
              f"({c['beyond']} stopped in another piece), {c['leaves']} leaves, {c['topology']} surfaces: "
              f"{c['differences'] + c['leaf_differences'] + c['topology_differences'] + c['read_back']} differences")
    if options.json:
        options.json.write_text(json.dumps(out, indent=1, default=str))
    return 1 if bad or problems else 0

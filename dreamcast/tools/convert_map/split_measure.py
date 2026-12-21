"""What a campaign mission would need resident if it were cut into smaller
maps at its structure BSP switches.

    convert_map split-measure MAP... [--json OUT] [--markdown] [--trim-lod N] [--no-animations]

MAP is an Xbox map, packed as on the disc or unpacked (unpack_map.py).

A scenario has several structure BSPs and the tag cache holds one at a
time. What switches between them:
- the scenario's BSP switch trigger volumes (a source BSP, a destination,
  a trigger volume): the player walking into one switches the BSP
  (players.c, player_position_switches_bsp);
- the scripts' switch_bsp calls (cinematics mostly).

Which BSP each thing belongs to:
- an object placement (scenery, bipeds, vehicles, equipment, weapons,
  machines, controls, light fixtures, sound scenery) and a decal, cutscene
  flag, camera point or trigger volume: the BSPs whose collision BSP has its
  position in a leaf (bsp3d_test_point, as the game finds the player's
  leaf), raised a little if it sits on the floor;
- an encounter: its runtime_structure_bsp_reference_index, which Bungie's
  tools stored in the map; a command list likewise;
- a script: the BSPs of what it names (trigger volumes, objects, encounters,
  cutscene flags and camera points) and of the switch_bsp calls it makes; a
  script that names nothing spatial takes its callers' BSPs; one nobody
  anchors belongs to every part.

A part is a BSP, or a run of BSPs the player moves between both ways (a
strongly connected component of the trigger volumes' switch graph, so a
part can be cut from the next only where the switch is one way; a
script's switch runs once, so it is one way). Its tags are the closure,
through every tag reference the schemas list (tag_walk.references), of:
- the globals (matg, less its cheats' and multiplayer's lists, which the
  campaign never reads), and the scenario's own references that are not
  per placement (HUD messages, starting profiles, skies, ...);
- the palette entries the part's placements use, the actor variants of
  its encounters, the AI animation graphs of its command lists, and the
  dialogue of conversations its scripts start;
- the tags its scripts name (sounds, effects, animation graphs, ...);
- what its BSPs reference (shaders, lens flares, weather, sounds).

Sizes are the trim plug-in's (plugins/trim.py), applied to the whole map
and then put to each tag: the LOD cap (--trim-lod, 1 by default), the
script nodes (256 free), the encoded animations, and no detail objects.
A part's resident size is its tags' bytes, the tag table and header, and
its largest BSP. (It is for the campaign: a multiplayer map's netgame
equipment, whose item collections the schemas don't list, is not
followed, so its weapons are left out.) The meshlet estimate is half of the kept models' vertex
bytes and half of the BSP's render vertices, as an internal note
estimates them.
"""

import bisect
import json
import struct
import time
import zlib
from collections import Counter, defaultdict
from pathlib import Path

from . import tag_walk
from .plugins import trim as trim_plugin
from .xbox_map import HEADER_SIZE, XboxMap, group_name

MB = 1048576.0
NONE = 0xFFFFFFFF
# what fits: bloodgulch's tag cache (halo_port_capacity.h, 0x570000) with
# bloodgulch's heap
DEFAULT_BUDGET = 0x570000
TAG_HEADER_SIZE = 0x24
TAG_INSTANCE_SIZE = 0x20

# struct scenario (scenario_definitions.h; offsets as tag_schema_scenario.c's)
PLACEMENTS = {  # name: (placements block, palette block)
    "scenery": (0x210, 0x21C), "bipeds": (0x228, 0x234), "vehicles": (0x240, 0x24C),
    "equipment": (0x258, 0x264), "weapons": (0x270, 0x27C), "machines": (0x294, 0x2A0),
    "controls": (0x2AC, 0x2B8), "light_fixtures": (0x2C4, 0x2D0), "sound_scenery": (0x2DC, 0x2E8),
}
PALETTE_ENTRY_SIZE = 0x30
TRIGGER_VOLUMES, TRIGGER_VOLUME_SIZE = 0x360, 0x60
BSP_SWITCH_VOLUMES = 0x39C
DECALS, DECAL_SIZE = 0x3A8, 0x10
DECAL_PALETTE = 0x3B4
ACTOR_PALETTE = 0x420
ENCOUNTERS, ENCOUNTER_SIZE = 0x42C, 0xB0
COMMAND_LISTS, COMMAND_LIST_SIZE = 0x438, 0x60
AI_ANIMATIONS, AI_ANIMATION_SIZE = 0x444, 0x3C
CONVERSATIONS, CONVERSATION_SIZE = 0x468, 0x74
HS_SYNTAX_DATA, HS_SCRIPTS, HS_SCRIPT_SIZE = 0x474, 0x49C, 0x5C
HS_GLOBALS, HS_GLOBAL_SIZE = 0x4A8, 0x5C
CUTSCENE_FLAGS, CUTSCENE_FLAG_SIZE = 0x4E4, 0x5C
CAMERA_POINTS, CAMERA_POINT_SIZE = 0x4F0, 0x68
SKIES = 0x30
STRUCTURE_BSPS = 0x5A4
SQUADS, SQUAD_SIZE = 0x80, 0xE8
STARTING_LOCATIONS, STARTING_LOCATION_SIZE = 0xD0, 0x1C
COMMANDS, COMMAND_SIZE = 0x30, 0x20
# structure_bsp (structure_bsp_definitions.h)
SBSP_COLLISION_BSP, SBSP_CLUSTERS, CLUSTER_SIZE = 0xB0, 0x134, 0x68
COLLISION_NODES, COLLISION_PLANES, COLLISION_VERTICES = 0x00, 0x0C, 0x54
# the labels of the scenario's references that a part takes only some of
PER_PART_LABELS = ("_palette[].", "ai_actor_palette[]", "ai_animation_references[]", "ai_conversations[]",
                   "hs_references[]", "sky_references[]", "decal_palette[]", "detail_object_collection_palette[]")
# matg's lists the campaign never reads: the cheats' (cheats.c) and the
# multiplayer game engine's (game_engine.c)
GLOBALS_UNREAD = ("weapon_list[]", "cheat_powerups[]", "multiplayer_information[]")

# HaloScript (hs.h; the Xbox's function table, hs.c's hs_function_table)
HS_PRIMITIVE, HS_SCRIPT_CALL, HS_VARIABLE = 1, 2, 4
HS_SWITCH_BSP = 264
HS_TRIGGER_VOLUME, HS_CUTSCENE_FLAG, HS_CAMERA_POINT = 11, 12, 13
HS_AI, HS_AI_COMMAND_LIST, HS_CONVERSATION = 17, 18, 20
HS_TAG_TYPES = range(24, 32)        # sound .. object_definition
HS_OBJECT_NAME_TYPES = range(43, 49)
# the size of a node array element, and the data array header before them
HS_NODE = struct.Struct("<hhhhiii")
DATA_ARRAY_HEADER = 56

CATEGORIES = [
    ("animations", {"antr"}),
    ("models", {"mode", "mod2"}),
    ("collision", {"coll"}),
    ("sounds", {"snd!", "lsnd", "snde", "sndl"}),
    ("effects", {"effe", "part", "pctl", "cont", "jpt!", "ligh", "glw!", "deca", "lens", "rain", "wind", "fog ",
                 "mgs2", "elec", "pphy", "foot", "lifi", "dobc", "metr", "spla"}),
    ("shaders", {"shdr", "senv", "soso", "schi", "scex", "swat", "sgla", "smet", "sotr", "spla"}),
    ("bitmaps", {"bitm"}),
    ("AI", {"actr", "actv", "flag"}),
    ("objects", {"bipd", "vehi", "weap", "eqip", "scen", "mach", "ctrl", "ssce", "garb", "proj", "obje", "unit",
                 "item", "devi", "plac", "itmc"}),
    ("HUD and interface", {"hudg", "wphi", "unhi", "grhi", "hud#", "font", "colo", "str#", "ustr", "hmt ", "DeLa",
                           "Soul", "tagc", "trak"}),
    ("scenario", {"scnr"}),
    ("globals", {"matg"}),
]


def category_of(group: str) -> str:
    for name, groups in CATEGORIES:
        if group in groups:
            return name
    return "other"


def load_map(path: Path) -> XboxMap:
    """an Xbox map, unpacked in memory if it is packed (as unpack_map.py
    unpacks it)"""
    data = Path(path).read_bytes()
    file_length = struct.unpack_from("<I", data, 8)[0]
    if len(data) != file_length:
        data = data[:HEADER_SIZE] + zlib.decompress(data[HEADER_SIZE:])
        if len(data) != file_length:
            raise ValueError(f"{path}: unpacked to {len(data):#x} bytes, not the header's {file_length:#x}")
    xmap = XboxMap(path, data)
    if xmap.relinked:
        raise ValueError(f"{path}: relinked for the Dreamcast; the walk needs the map as the Xbox linked it")
    return xmap


class Recorder:
    """stands in for tag_rebuild.Rebuild under trim.Trimmer: records what
    each trim takes out instead of laying the map out again"""

    def __init__(self, walk):
        self.walk = walk
        self.gaps = tag_walk.classify_gaps(walk, tag_walk.coverage(walk))
        self.snap = set()
        self.removed = []           # (region, start, bytes saved, why)
        self.blocks = []            # (region, start, bytes of a block put in place of the Xbox's): the geometry trim's
        self.pointers = {}          # (the trims that follow pointers are not run here)
        self._by_pointer = None

    def drop(self, region, start, size, why=""):
        if size > 0:
            self.removed.append((region, start, size, why))

    def replace(self, region, start, size, data, why=""):
        self.removed.append((region, start, size - len(data), why))
        if why == "geometry":
            self.blocks.append((region, start, len(data)))

    def retarget(self, *args):
        pass

    def patch(self, region, offset, data):
        pass

    def descendants(self, claim):
        """the claims only claim's bytes lead to (Rebuild.descendants, with
        the claims indexed by where their pointer is)"""
        if self._by_pointer is None:
            self._by_pointer = defaultdict(list)
            for other in self.walk.claims:
                if other.pointer:
                    self._by_pointer[other.pointer[0]].append(other)
            for rows in self._by_pointer.values():
                rows.sort(key=lambda c: c.pointer[1])
            self._keys = {region: [c.pointer[1] for c in rows] for region, rows in self._by_pointer.items()}
        out, todo = [], [claim]
        while todo:
            current = todo.pop()
            rows = self._by_pointer.get(current.region, [])
            keys = self._keys.get(current.region, [])
            low = bisect.bisect_left(keys, current.offset)
            high = bisect.bisect_left(keys, current.offset + current.size)
            for other in rows[low:high]:
                if other is not current:
                    out.append(other)
                    todo.append(other)
        return out


class Mission:
    def __init__(self, xmap: XboxMap, walk, options):
        self.xmap, self.walk, self.options = xmap, walk, options
        self.data = xmap.data
        self.tags = walk.regions[0]
        self.scenario = xmap.tags[xmap.scenario_index & 0xFFFF]
        self.bsp_tags = []
        for offset in xmap.block(self.scenario.offset + STRUCTURE_BSPS, 0x20):
            self.bsp_tags.append(struct.unpack_from("<I", self.data, offset + 0x1C)[0] & 0xFFFF)
        self.bsp_count = len(self.bsp_tags)

    # ---------- reading

    def u16(self, offset):
        return struct.unpack_from("<h", self.data, offset)[0]

    def point(self, offset):
        return struct.unpack_from("<3f", self.data, offset)

    def name(self, offset):
        return self.data[offset:offset + 32].split(b"\0")[0].decode("latin-1")

    def scenario_block(self, field, size):
        return self.xmap.block(self.scenario.offset + field, size)

    def tag_index(self, datum):
        if datum == NONE or datum == -1:
            return None
        index = datum & 0xFFFF
        return index if index < len(self.xmap.tags) else None

    def region_block(self, region, offset, size):
        """the file offsets of a block's elements in a BSP region"""
        count, address = struct.unpack_from("<iI", self.data, region.file_offset + offset)
        if count <= 0 or not region.contains(address, count * size):
            return []
        start = region.file_offset + address - region.base
        return [start + index * size for index in range(count)]

    # ---------- sizes, by tag, after the trims

    def sizes(self):
        walk, data, tags = self.walk, self.data, self.tags
        intervals = []        # (start, end, tag) in the tag data
        names = {}
        for claim in walk.claims:
            if claim.region != 0:
                continue
            if claim.kind == "names":
                if claim.label == "tag name" or claim.offset not in names:
                    names[claim.offset] = (claim.offset + claim.size, claim.tag)
            elif claim.tag >= 0:
                intervals.append((claim.offset, claim.offset + claim.size, claim.tag))
        intervals += [(start, end, tag) for start, (end, tag) in names.items()]
        # the models' vertex and index data and buffer objects, put to each model
        recorder = Recorder(walk)
        ranges = tag_walk.buffer_ranges(walk, recorder.gaps)
        self.vertex_bytes = Counter()
        vertex_spans = {}
        for instance in self.xmap.tags_of("mode"):
            for geometry in self.xmap.block(instance.offset + trim_plugin.MODEL_GEOMETRIES, trim_plugin.GEOMETRY_SIZE):
                for part in self.xmap.block(geometry + trim_plugin.GEOMETRY_PARTS, trim_plugin.PART_SIZE):
                    for field, kind in ((trim_plugin.PART_VERTEX_BUFFER_OBJECT, "vertex"),
                                        (trim_plugin.PART_TRIANGLE_BUFFER_OBJECT, "index")):
                        buffer_object = struct.unpack_from("<I", data, part + field)[0] - tags.base
                        if not 0 <= buffer_object < tags.size:
                            continue
                        intervals.append((buffer_object, buffer_object + trim_plugin.BUFFER_SIZE, instance.index))
                        data_address = struct.unpack_from("<I", data, tags.file_offset + buffer_object + 4)[0]
                        span = ranges.get((0, data_address - tags.base))
                        if span:
                            intervals.append((span[0], span[1], instance.index))
                            if kind == "vertex":
                                vertex_spans[span[0]] = (instance.index, span[1] - span[0])
                                self.vertex_bytes[instance.index] += span[1] - span[0]
        intervals = sorted(set(intervals))
        self.recorder, self.vertex_spans = recorder, vertex_spans
        self.owned = Counter()
        cleaned, end = [], -1
        for start, stop, tag in intervals:
            if start < end:            # (an overlap: counted once, to the first)
                if stop <= end:
                    continue
                start = end
            cleaned.append((start, stop, tag))
            self.owned[tag] += stop - start
            end = stop
        self.unowned = tags.size - sum(self.owned.values())
        starts = [row[0] for row in cleaned]

        def owner(offset):
            index = bisect.bisect_right(starts, offset) - 1
            if index >= 0 and cleaned[index][0] <= offset < cleaned[index][1]:
                return cleaned[index][2]
            return None

        # the BSPs: by what each is, and what the trims take
        self.bsp_rows = []
        for region in walk.regions[1:]:
            row = Counter(size=region.size)
            for claim in walk.claims:
                if claim.region == region.index:
                    if claim.label.startswith("lightmaps[].materials[].compressed_vertex_data"):
                        row["render vertices"] += claim.size
                    elif claim.label.startswith(("collision_bsp", "collision_materials")):
                        row["collision"] += claim.size
                    elif claim.label.startswith("detail_object_data"):
                        row["detail objects"] += claim.size
            self.bsp_rows.append(row)

        # the trims, applied to the whole map and put to their tags
        self.saved = Counter()
        self.saved_by = Counter()
        self.vertex_saved = Counter()
        self.bsp_saved = Counter()
        trimmer = trim_plugin.Trimmer(self.xmap, walk, recorder)
        began = time.time()
        if self.options.trim_lod is not None and self.options.trim_lod < 4:
            trimmer.lod(self.options.trim_lod, True)
        trimmer.compressed_prefix(True)
        trimmer.script_nodes(256, True)
        trimmer.detail_objects(True)
        self.timings = {"lod, script nodes, detail objects": time.time() - began}
        self.geometry_bytes = Counter()
        if getattr(self.options, "geometry", True):
            # phase 2's GEOM blocks in place of the Xbox's vertex and index data
            # (the 10-17 tables assumed estimates of them: --no-geometry)
            began = time.time()
            trimmer.geometry({"structure", "models"}, True)
            self.timings["geometry"] = time.time() - began
            for region, start, size in recorder.blocks:
                self.geometry_bytes[region] += size
        if self.options.animations:
            began = time.time()
            trimmer.animations(animation_options(), True)
            self.timings["animations"] = time.time() - began
        for region, start, size, why in recorder.removed:
            kind = why.split(":")[0]
            if region == 0:
                tag = owner(start)
                if tag is None:
                    self.saved_by["(no tag)"] += size
                    continue
                self.saved[tag] += size
                self.saved_by[kind] += size
                if start in vertex_spans and why == "lod: buffer data":
                    self.vertex_saved[tag] += size
            else:
                self.bsp_saved[region - 1] += size
                self.saved_by[kind] += size

    def tag_size(self, tag):
        return self.owned[tag] - self.saved[tag]

    def bsp_size(self, index):
        return self.bsp_rows[index]["size"] - self.bsp_saved[index]

    # ---------- the reference graph

    def references(self):
        self.edges = defaultdict(set)
        self.scenario_references = []           # (label, tag)
        self.globals_unread = set()
        globals_tags = {t.index for t in self.xmap.tags if group_name(t.group) == "matg"}
        for tag, label, datum, region, offset in self.walk.references:
            target = self.tag_index(datum)
            if target is None or tag < 0:
                continue
            if tag == self.scenario.index:
                self.scenario_references.append((label, target, offset))
            elif tag in globals_tags and label.startswith(GLOBALS_UNREAD):
                self.globals_unread.add(target)
            else:
                self.edges[tag].add(target)

    def closure(self, roots):
        seen = set()
        todo = [root for root in roots if root is not None]
        while todo:
            tag = todo.pop()
            if tag in seen:
                continue
            seen.add(tag)
            todo.extend(self.edges.get(tag, ()))
        return seen

    # ---------- where things are

    def locate(self):
        """each BSP's collision bsp3d, to test points against"""
        self.bsp3d = []
        for region in self.walk.regions[1:]:
            base = struct.unpack_from("<I", self.data, region.file_offset)[0] - region.base
            root = region.file_offset + base
            collision = self.region_block(region, base + SBSP_COLLISION_BSP, 0x60)
            if not collision:
                self.bsp3d.append(None)
                continue
            at = collision[0] - region.file_offset
            nodes = [struct.unpack_from("<iii", self.data, o) for o in self.region_block(region, at + COLLISION_NODES, 12)]
            planes = [struct.unpack_from("<4f", self.data, o) for o in self.region_block(region, at + COLLISION_PLANES, 16)]
            vertices = [struct.unpack_from("<3f", self.data, o) for o in self.region_block(region, at + COLLISION_VERTICES, 16)]
            bounds = None
            if vertices:
                bounds = [tuple(min(v[i] for v in vertices) for i in range(3)),
                          tuple(max(v[i] for v in vertices) for i in range(3))]
            skies = set()
            for cluster in self.region_block(region, base + SBSP_CLUSTERS, CLUSTER_SIZE):
                sky = self.u16(cluster)
                if sky >= 0:
                    skies.add(sky)
            self.bsp3d.append((nodes, planes, bounds, skies, root))

    def leaf(self, bsp, point):
        nodes, planes = bsp[0], bsp[1]
        index, depth = 0, 0
        while True:
            if index < 0 or index >= len(nodes) or depth > 128:
                return None
            depth += 1
            plane_index, back, front = nodes[index]
            i, j, k, d = planes[plane_index & 0x7FFFFFFF]
            distance = i * point[0] + j * point[1] + k * point[2] - d
            if plane_index < 0:
                distance = -distance
            index = front if distance >= 0 else back
            if index < 0:
                return None if index == -1 else index & 0x7FFFFFFF

    def bsps_of_point(self, point):
        """the BSPs with point in a leaf (raised up to 1 world unit, for a
        point on the floor); else those whose bounds hold it; else none"""
        for lift in (0.0, 0.1, 0.3, 1.0):
            p = (point[0], point[1], point[2] + lift)
            found = {index for index, bsp in enumerate(self.bsp3d) if bsp and self.leaf(bsp, p) is not None}
            if found:
                return found
        inside = set()
        for index, bsp in enumerate(self.bsp3d):
            if bsp and bsp[2]:
                low, high = bsp[2]
                if all(low[i] - 1 <= point[i] <= high[i] + 1 for i in range(3)):
                    inside.add(index)
        return inside

    def placements(self):
        """per object placement: its kind, palette index, name index and BSPs"""
        self.objects = []
        self.unplaced = Counter()
        sizes = self._element_sizes()
        for kind, (block, _) in PLACEMENTS.items():
            for element in self.scenario_block(block, sizes[kind]):
                palette, name = struct.unpack_from("<hh", self.data, element)
                bsps = self.bsps_of_point(self.point(element + 8))
                if not bsps:
                    self.unplaced[kind] += 1
                self.objects.append((kind, palette, name, bsps))
        self.object_by_name = {}
        for kind, palette, name, bsps in self.objects:
            if name >= 0:
                self.object_by_name.setdefault(name, set()).update(bsps)
        self.volumes = []
        for element in self.scenario_block(TRIGGER_VOLUMES, TRIGGER_VOLUME_SIZE):
            forward = self.point(element + 0x30)
            up = self.point(element + 0x3C)
            position = self.point(element + 0x48)
            extents = self.point(element + 0x54)
            left = (up[1] * forward[2] - up[2] * forward[1], up[2] * forward[0] - up[0] * forward[2],
                    up[0] * forward[1] - up[1] * forward[0])
            centre = tuple(position[i] + forward[i] * extents[0] / 2 + left[i] * extents[1] / 2 + up[i] * extents[2] / 2
                           for i in range(3))
            self.volumes.append((self.name(element + 4), self.bsps_of_point(centre)))
        self.flags = [self.bsps_of_point(self.point(e + 0x24))
                      for e in self.scenario_block(CUTSCENE_FLAGS, CUTSCENE_FLAG_SIZE)]
        self.cameras = [self.bsps_of_point(self.point(e + 0x28))
                        for e in self.scenario_block(CAMERA_POINTS, CAMERA_POINT_SIZE)]
        self.decals = [(self.u16(e), self.bsps_of_point(self.point(e + 4)))
                       for e in self.scenario_block(DECALS, DECAL_SIZE)]
        self.encounters = []
        for element in self.scenario_block(ENCOUNTERS, ENCOUNTER_SIZE):
            bsp = self.u16(element + 0x7E)
            actors = set()
            for squad in self.xmap.block(element + SQUADS, SQUAD_SIZE):
                actors.add(self.u16(squad + 0x20))
                for start in self.xmap.block(squad + STARTING_LOCATIONS, STARTING_LOCATION_SIZE):
                    actors.add(self.u16(start + 0x18))
            self.encounters.append((self.name(element), {bsp} if 0 <= bsp < self.bsp_count else set(),
                                    {a for a in actors if a >= 0}))
        self.command_lists = []
        for element in self.scenario_block(COMMAND_LISTS, COMMAND_LIST_SIZE):
            bsp = self.u16(element + 0x2E)
            animations = {self.u16(c + 0x10) for c in self.xmap.block(element + COMMANDS, COMMAND_SIZE)}
            self.command_lists.append(({bsp} if 0 <= bsp < self.bsp_count else set(),
                                       {a for a in animations if a >= 0}))

    def _element_sizes(self):
        sizes = {}
        schema = self.walk_schema
        root = schema["definitions"][schema["groups"]["scnr"]["definition"]]
        for f in root["fields"]:
            if f["type"] == "block":
                sizes[f["name"]] = schema["definitions"][f["definition"]]["size"]
        return sizes

    # ---------- the scripts

    def scripts(self):
        data = self.data
        size, = struct.unpack_from("<i", data, self.scenario.offset + HS_SYNTAX_DATA)
        address, = struct.unpack_from("<I", data, self.scenario.offset + HS_SYNTAX_DATA + 12)
        self.script_rows = []
        self.switch_edges = set()
        if size <= 0:
            return
        array = self.xmap.offset(address)
        maximum, element_size = struct.unpack_from("<hh", data, array + 32)
        self.hs_array, self.hs_element_size = array, element_size
        self.hs_count = struct.unpack_from("<h", data, array + 46)[0]
        nodes = array + DATA_ARRAY_HEADER

        def node(index):
            return HS_NODE.unpack_from(data, nodes + (index & 0xFFFF) * element_size)

        def walk_tree(root):
            out, todo, seen = [], [root], set()
            while todo:
                index = todo.pop()
                while index not in (-1, NONE) and (index & 0xFFFF) < maximum and (index & 0xFFFF) not in seen:
                    seen.add(index & 0xFFFF)
                    n = node(index)
                    out.append(n)
                    if not n[3] & HS_PRIMITIVE:
                        todo.append(n[6])
                    index = n[4]
            return out, seen

        scripts = self.scenario_block(HS_SCRIPTS, HS_SCRIPT_SIZE)
        names = [self.name(s) for s in scripts]
        roots = [("script", names[i], struct.unpack_from("<h2xi", data, s + 0x20)) for i, s in enumerate(scripts)]
        for g in self.scenario_block(HS_GLOBALS, HS_GLOBAL_SIZE):
            roots.append(("global", self.name(g), (-1, struct.unpack_from("<i", data, g + 0x28)[0])))
        conversations = len(self.scenario_block(CONVERSATIONS, CONVERSATION_SIZE))
        for kind, name, (script_type, root) in roots:
            tree, node_indices = walk_tree(root)
            anchors, tags, calls, switches, convs = set(), set(), set(), [], set()
            for _, index, value_type, flags, _, _, value in tree:
                if not flags & HS_PRIMITIVE:
                    if flags & HS_SCRIPT_CALL:
                        calls.add(index)
                    elif index == HS_SWITCH_BSP:
                        argument = node(node(value)[4])
                        bsp = argument[6] & 0xFFFF
                        if bsp < self.bsp_count:
                            switches.append(bsp)
                    continue
                if flags & HS_VARIABLE:
                    continue
                if flags & HS_SCRIPT_CALL:
                    calls.add(index)
                    continue
                short = value & 0xFFFF
                if value_type in HS_TAG_TYPES:
                    tag = self.tag_index(value & 0xFFFFFFFF)
                    if tag is not None:
                        tags.add(tag)
                elif value_type == HS_TRIGGER_VOLUME and short < len(self.volumes):
                    anchors |= self.volumes[short][1]
                elif value_type == HS_CUTSCENE_FLAG and short < len(self.flags):
                    anchors |= self.flags[short]
                elif value_type == HS_CAMERA_POINT and short < len(self.cameras):
                    anchors |= self.cameras[short]
                elif value_type == HS_AI and value != -1 and short < len(self.encounters):
                    anchors |= self.encounters[short][1]
                elif value_type == HS_AI_COMMAND_LIST and short < len(self.command_lists):
                    anchors |= self.command_lists[short][0]
                elif value_type == HS_CONVERSATION and short < conversations:
                    convs.add(short)
                elif value_type in HS_OBJECT_NAME_TYPES and short in self.object_by_name:
                    anchors |= self.object_by_name[short]
            for a, b in zip(switches, switches[1:]):
                if a != b:
                    self.switch_edges.add((a, b, name))
            self.script_rows.append({"kind": kind, "name": name, "type": script_type, "anchors": anchors,
                                     "switches": switches, "tags": tags, "calls": calls, "conversations": convs,
                                     "nodes": node_indices})
        # a script that names nothing spatial takes its callers' BSPs
        callers = defaultdict(set)
        for i, row in enumerate(self.script_rows):
            for callee in row["calls"]:
                callers[callee].add(i)
        for row in self.script_rows:
            row["bsps"] = set(row["anchors"]) | set(row["switches"])
        changed = True
        while changed:
            changed = False
            for i, row in enumerate(self.script_rows):
                if row["anchors"] or row["kind"] != "script":
                    continue
                inherited = set().union(*(self.script_rows[c]["bsps"] for c in callers.get(i, ()))) \
                    if callers.get(i) else set()
                if not inherited <= row["bsps"]:
                    row["bsps"] |= inherited
                    changed = True

    # ---------- the parts

    def graph(self):
        self.volume_edges = set()
        for element in self.scenario_block(BSP_SWITCH_VOLUMES, 8):
            volume, source, destination, _ = struct.unpack_from("<hhhh", self.data, element)
            if 0 <= source < self.bsp_count and 0 <= destination < self.bsp_count and source != destination:
                self.volume_edges.add((source, destination))
        edges = defaultdict(set)
        for a, b in self.volume_edges:
            edges[a].add(b)
        # (a script's switches are one way: a cinematic runs once. A BSP that
        # cinematics at both ends of a mission use goes into both parts, as
        # a copy, and needs no edge here)
        # strongly connected components (Tarjan's)
        index_of, low, stack, on_stack, components = {}, {}, [], set(), []
        counter = [0]

        def visit(v):
            index_of[v] = low[v] = counter[0]
            counter[0] += 1
            stack.append(v)
            on_stack.add(v)
            for w in sorted(edges[v]):
                if w not in index_of:
                    visit(w)
                    low[v] = min(low[v], low[w])
                elif w in on_stack:
                    low[v] = min(low[v], index_of[w])
            if low[v] == index_of[v]:
                component = set()
                while True:
                    w = stack.pop()
                    on_stack.discard(w)
                    component.add(w)
                    if w == v:
                        break
                components.append(sorted(component))

        for v in range(self.bsp_count):
            if v not in index_of:
                visit(v)
        self.components = sorted(components)
        self.edges_graph = edges

    def part_tags(self, bsps: set):
        """the tags a part of these BSPs needs, and why each root is there"""
        roots = defaultdict(set)
        globals_tags = [t.index for t in self.xmap.tags if group_name(t.group) == "matg"]
        roots["globals"].update(globals_tags)
        roots["globals"].add(self.scenario.index)
        # the interface the game loads by name (the pause menu, its strings)
        roots["globals"].update(t.index for t in self.xmap.tags if t.name.startswith("ui\\"))
        palettes = {}
        for kind, (_, palette_block) in PLACEMENTS.items():
            palettes[kind] = [self.tag_index(struct.unpack_from("<I", self.data, e + 0xC)[0])
                              for e in self.scenario_block(palette_block, PALETTE_ENTRY_SIZE)]
        for kind, palette, name, where in self.objects:
            if (where & bsps or not where) and 0 <= palette < len(palettes[kind]):
                roots["placements"].add(palettes[kind][palette])
        decal_palette = [self.tag_index(struct.unpack_from("<I", self.data, e + 0xC)[0])
                         for e in self.scenario_block(DECAL_PALETTE, 0x10)]
        for palette, where in self.decals:
            if (where & bsps or not where) and 0 <= palette < len(decal_palette):
                roots["placements"].add(decal_palette[palette])
        actors = [self.tag_index(struct.unpack_from("<I", self.data, e + 0xC)[0])
                  for e in self.scenario_block(ACTOR_PALETTE, 0x10)]
        for name, where, used in self.encounters:
            if where & bsps or not where:
                roots["encounters"].update(actors[a] for a in used if a < len(actors))
        animations = [self.tag_index(struct.unpack_from("<I", self.data, e + 0x20 + 0xC)[0])
                      for e in self.scenario_block(AI_ANIMATIONS, AI_ANIMATION_SIZE)]
        for where, used in self.command_lists:
            if where & bsps or not where:
                roots["encounters"].update(animations[a] for a in used if a < len(animations))
        for row in self.script_rows:
            if row["bsps"] & bsps or not row["bsps"]:
                roots["scripts"].update(row["tags"])
                for conversation in row["conversations"]:
                    roots["scripts"].update(self.conversation_tags.get(conversation, ()))
        skies = [self.tag_index(struct.unpack_from("<I", self.data, e + 0xC)[0])
                 for e in self.scenario_block(SKIES, 0x10)]
        for bsp in bsps:
            roots["bsp"].add(self.bsp_tags[bsp])
            if self.bsp3d[bsp]:
                roots["bsp"].update(skies[s] for s in self.bsp3d[bsp][3] if s < len(skies))
        for label, target, _ in self.scenario_references:
            if not any(marker in label for marker in PER_PART_LABELS):
                roots["globals"].add(target)
        # conversations no script starts (by distance): every part
        roots["scripts"].update(self.unscripted_conversation_tags)
        roots = {key: {r for r in value if r is not None} for key, value in roots.items()}
        everything = self.closure(set().union(*roots.values()))
        return everything, roots

    def conversations(self):
        self.conversation_tags = defaultdict(set)
        for index, element in enumerate(self.scenario_block(CONVERSATIONS, CONVERSATION_SIZE)):
            lines = self.xmap.block(element + 0x5C, 0x7C)
            for line in lines:
                for k in range(6):
                    tag = self.tag_index(struct.unpack_from("<I", self.data, line + 0x1C + k * 0x10 + 0xC)[0])
                    if tag is not None:
                        self.conversation_tags[index].add(tag)
        started = set()
        for row in self.script_rows:
            started |= row["conversations"]
        self.unscripted_conversation_tags = set()
        for index, tags in self.conversation_tags.items():
            if index not in started:
                self.unscripted_conversation_tags |= tags

    # ---------- measuring

    def measure(self, bsps: list) -> dict:
        tags, roots = self.part_tags(set(bsps))
        in_tag_data = [t for t in tags if self.xmap.tags[t].offset >= 0 and group_name(self.xmap.tags[t].group) != "sbsp"]
        tag_bytes = sum(self.tag_size(t) for t in in_tag_data)
        overhead = TAG_HEADER_SIZE + TAG_INSTANCE_SIZE * len(tags) + self.unowned_small
        bsp_sizes = {b: self.bsp_size(b) for b in bsps}
        largest = max(bsp_sizes, key=bsp_sizes.get)
        model_vertices = sum(self.vertex_bytes[t] - self.vertex_saved[t] for t in in_tag_data)
        bsp_render = self.bsp_rows[largest]["render vertices"]
        resident = tag_bytes + overhead + bsp_sizes[largest]
        meshlets = resident - model_vertices // 2 - bsp_render // 2
        # with the BSP's render vertices streamed by cluster (a window for
        # the visible clusters not counted) and model meshlets
        streamed = resident - model_vertices // 2 - bsp_render
        by_category = Counter()
        for t in in_tag_data:
            by_category[category_of(group_name(self.xmap.tags[t].group))] += self.tag_size(t)
        return {"bsps": bsps, "tags": len(tags), "tag_bytes": tag_bytes + overhead, "largest_bsp": largest,
                "bsp_bytes": bsp_sizes[largest], "bsp_collision": self.bsp_rows[largest]["collision"],
                "bsp_render_vertices": bsp_render, "resident": resident, "meshlets": meshlets,
                "streamed": streamed,
                "model_vertices": model_vertices, "by_category": dict(by_category),
                "tag_set": sorted(in_tag_data)}


def animation_options():
    from .plugins import animations
    import argparse
    parser = argparse.ArgumentParser()
    animations.Animations.add_arguments(parser)
    return parser.parse_args([])


def measure(path: Path, options, keep: dict | None = None) -> dict:
    """a mission's parts measured; keep, if given, is handed the Mission and
    the single-BSP parts' rows with their tag sets (level_measure.py)"""
    began = time.time()
    xmap = load_map(path)
    from . import tag_schema
    schema = tag_schema.load()
    walk = tag_walk.walk(xmap, schema)
    mission = Mission(xmap, walk, options)
    mission.walk_schema = schema
    walked = time.time() - began
    mission.sizes()
    # the bytes no tag owns: the header, the table, the buffers' bookkeeping
    # and what the schemas leave out. A part keeps its own header and table
    # (counted per tag) and, conservatively, all of the rest
    table = len(xmap.tags) * TAG_INSTANCE_SIZE + TAG_HEADER_SIZE
    mission.unowned_small = max(0, mission.unowned - table)
    mission.references()
    mission.locate()
    mission.placements()
    mission.scripts()
    mission.conversations()
    mission.graph()

    whole = mission.measure(list(range(mission.bsp_count)))
    singles = [mission.measure([b]) for b in range(mission.bsp_count)]
    components = [mission.measure(c) for c in mission.components]
    if keep is not None:
        keep.update(mission=mission, xmap=xmap, walk=walk, whole=whole, singles=singles, components=components)
    shared = set.intersection(*(set(s["tag_set"]) for s in singles)) if singles else set()
    shared_by_category = Counter()
    shared_top = Counter()
    for t in shared:
        shared_by_category[category_of(group_name(xmap.tags[t].group))] += mission.tag_size(t)
    # the largest shared tags, by name, with what they reach
    for t in shared:
        shared_top[t] = mission.tag_size(t)
    # the floor: what a part needs whatever its BSPs (the globals, the
    # scenario, the scripts anchored nowhere)
    floor_tags, _ = mission.part_tags(set())
    floor = Counter()
    for t in floor_tags:
        if xmap.tags[t].offset >= 0 and group_name(xmap.tags[t].group) != "sbsp":
            floor[category_of(group_name(xmap.tags[t].group))] += mission.tag_size(t)
    globals_only = mission.closure({t.index for t in xmap.tags if group_name(t.group) == "matg"})
    globals_bytes = sum(mission.tag_size(t) for t in globals_only if xmap.tags[t].offset >= 0)
    unread_globals = mission.closure(mission.globals_unread) - set().union(*(set(s["tag_set"]) for s in singles))
    # tags no part reaches: loaded by name, or reached through fields the
    # schemas don't list
    reached = set(whole["tag_set"])
    orphans = Counter()
    orphan_names = []
    for instance in xmap.tags:
        if instance.offset >= 0 and instance.index not in reached and group_name(instance.group) != "sbsp":
            orphans[group_name(instance.group)] += mission.tag_size(instance.index)
            orphan_names.append((mission.tag_size(instance.index), instance.name, group_name(instance.group)))
    orphan_names.sort(reverse=True)
    spanning = [row["name"] for row in mission.script_rows
                if row["kind"] == "script" and len({mission_component(mission, b)
                                                    for b in row["anchors"] | set(row["switches"])}) > 1]
    unanchored = [row["name"] for row in mission.script_rows if row["kind"] == "script" and not row["bsps"]]
    names = [xmap.tags[t].name.split("\\")[-1] for t in mission.bsp_tags]
    report = {
        "map": xmap.name, "bsps": names, "bsp_sizes": [mission.bsp_rows[i]["size"] for i in range(mission.bsp_count)],
        "bsp_trimmed": [mission.bsp_size(i) for i in range(mission.bsp_count)],
        "bsp_render_vertices": [mission.bsp_rows[i]["render vertices"] for i in range(mission.bsp_count)],
        "bsp_collision": [mission.bsp_rows[i]["collision"] for i in range(mission.bsp_count)],
        "volume_switches": sorted(mission.volume_edges),
        "script_switches": sorted({(a, b) for a, b, _ in mission.switch_edges}),
        "script_switch_calls": {row["name"]: row["switches"] for row in mission.script_rows if row["switches"]},
        "components": mission.components,
        "whole": strip(whole), "singles": [strip(s) for s in singles], "parts": [strip(c) for c in components],
        "shared_bytes": sum(shared_top.values()), "shared_by_category": dict(shared_by_category),
        "shared_top": [(xmap.tags[t].name, group_name(xmap.tags[t].group), size)
                       for t, size in shared_top.most_common(12)],
        "globals_closure_bytes": globals_bytes,
        "floor_bytes": sum(floor.values()), "floor_by_category": dict(floor),
        "globals_unread_bytes": sum(mission.tag_size(t) for t in unread_globals if xmap.tags[t].offset >= 0),
        "unplaced_objects": dict(mission.unplaced), "objects": len(mission.objects),
        "encounters_by_bsp": dict(Counter(min(e[1]) if e[1] else -1 for e in mission.encounters)),
        "scripts": len([r for r in mission.script_rows if r["kind"] == "script"]),
        "scripts_spanning_parts": spanning, "scripts_unanchored": len(unanchored),
        "trim_saved": dict(mission.saved_by), "tag_data": xmap.tag_data_size,
        "trimmed_tag_data": sum(mission.owned.values()) - sum(mission.saved.values()) + mission.unowned,
        "timings": {"walk": walked, **mission.timings, "total": time.time() - began},
        "walk_problems": walk.problems[:10],
        "orphans": dict(orphans), "orphan_bytes": sum(orphans.values()), "orphan_top": orphan_names[:15],
    }
    return report


def mission_component(mission, bsp):
    for index, component in enumerate(mission.components):
        if bsp in component:
            return index
    return -1


def strip(row):
    return {k: v for k, v in row.items() if k != "tag_set"}


def mb(value) -> str:
    return f"{value / MB:.2f}"


def verdict(row, budget) -> str:
    if row["resident"] <= budget:
        return "yes"
    if row["meshlets"] <= budget:
        return "with meshlets"
    if row["streamed"] <= budget:
        return "streamed"
    return "no"


def rows_of(report):
    rows = [("whole", report["whole"])]
    rows += [(f"bsp {b} {report['bsps'][b]}", s) for b, s in enumerate(report["singles"])]
    rows += [("bsps " + ",".join(map(str, p["bsps"])), p) for p in report["parts"] if len(p["bsps"]) > 1]
    return rows


def summary(report: dict, budget: int) -> str:
    out = [f"{report['map']}: {len(report['bsps'])} BSPs ({', '.join(report['bsps'])})"]
    out.append(f"  switches by trigger volume: {report['volume_switches']}; by script: {report['script_switches']}")
    out.append(f"  parts that can be cut cleanly (one-way switches between them): {report['components']}")
    out.append(f"  floor (globals, scenario, unanchored scripts) {mb(report['floor_bytes'])} MB: " + ", ".join(
        f"{k} {mb(v)}" for k, v in sorted(report["floor_by_category"].items(), key=lambda kv: -kv[1])
        if v >= 0.05 * MB))
    out.append(f"  scripts naming BSPs of more than one part: {', '.join(report['scripts_spanning_parts'][:12])}")
    out.append(f"  globals' closure {mb(report['globals_closure_bytes'])} MB; shared by every BSP's part "
               f"{mb(report['shared_bytes'])} MB: " + ", ".join(
                   f"{k} {mb(v)}" for k, v in sorted(report["shared_by_category"].items(), key=lambda kv: -kv[1])))
    out.append(f"  {'part':<22} tags  tag data  BSP (coll, render)  resident  meshlets  streamed  fits "
               f"{mb(budget)} MB")
    for name, row in rows_of(report):
        out.append(f"  {name:<22} {row['tags']:>4}  {mb(row['tag_bytes']):>8}  {mb(row['bsp_bytes']):>5} "
                   f"({mb(row['bsp_collision'])}, {mb(row['bsp_render_vertices'])})  {mb(row['resident']):>8}"
                   f"  {mb(row['meshlets']):>8}  {mb(row['streamed']):>8}  {verdict(row, budget)}")
        out.append("      " + ", ".join(f"{k} {mb(v)}" for k, v in
                                       sorted(row["by_category"].items(), key=lambda kv: -kv[1]) if v >= 0.05 * MB))
    out.append(f"  objects {report['objects']} (not in any BSP: {report['unplaced_objects'] or 'none'}); "
               f"scripts {report['scripts']}, spanning parts {len(report['scripts_spanning_parts'])}, "
               f"anchored nowhere (every part) {report['scripts_unanchored']}")
    out.append("  largest shared tags: " + ", ".join(f"{name} ({group}) {mb(size)}"
                                                     for name, group, size in report["shared_top"][:8]))
    out.append(f"  tag data trimmed {mb(report['trimmed_tag_data'])} MB of {mb(report['tag_data'])}; "
               f"reached by no part {mb(report['orphan_bytes'])} MB; matg's unread lists "
               f"{mb(report['globals_unread_bytes'])} MB")
    out.append(f"  timings {', '.join(f'{k} {v:.0f} s' for k, v in report['timings'].items())}")
    return "\n".join(out)


def markdown(reports: list, budget: int) -> str:
    out = ["| Map | Part (BSPs) | Tags | Tag data | BSP (collision, render vertices) | Resident | With meshlets | "
           "Render streamed | Fits |", "|---|---|---|---|---|---|---|---|---|"]
    for report in reports:
        for name, row in rows_of(report):
            out.append(f"| {report['map']} | {name} | {row['tags']} | {mb(row['tag_bytes'])} | "
                       f"{mb(row['bsp_bytes'])} ({mb(row['bsp_collision'])}, {mb(row['bsp_render_vertices'])}) | "
                       f"**{mb(row['resident'])}** | {mb(row['meshlets'])} | {mb(row['streamed'])} | "
                       f"{verdict(row, budget)} |")
    return "\n".join(out)


def run(options) -> int:
    reports = []
    for path in options.maps:
        report = measure(path, options)
        print(summary(report, options.budget), flush=True)
        reports.append(report)
    if options.markdown:
        print(markdown(reports, options.budget))
    if options.json:
        options.json.write_text(json.dumps(reports, indent=1, default=sorted))
    return 0

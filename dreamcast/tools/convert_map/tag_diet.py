"""How far a campaign mission's resident tag data can shrink: what each
character type brings (its animations, models, dialogue, weapons and
effects), what the floor every piece carries holds, and what each
reduction would change.

    convert_map tag-diet MAP... [--budget MB ...] [--json OUT] [--markdown] [--no-plan] [--coarse]

It builds split_plan's model of the mission (the tags each piece needs,
at level_measure's best gameplay-neutral compression) and measures, per
tag:

**Animations** (already encoded, animation_codec):
- **unreachable** (exact). An animation graph's animations are reached
  only through:
  - its index tables: the object overlays, weapon, vehicle, device,
    damage and first-person blocks, kept whole; and the unit seats. A seat
    is chosen by label (units.c, unit_set_or_test_seat_and_weapon_label):
    the base seats (asleep, alert, stand, crouch, flee, flaming) or a
    seat of a unit (vehicle or biped) in the map. Within a seat, a weapon
    type is chosen by the held weapon's label, "" when unarmed, or the
    first type of each class (the fallback with no label). A class is kept
    if any of its types is;
  - a name: animation_graph_get_animation_by_name, from the scripts
    (custom_animation, scenery and camera animations, emotions) and the
    AI's animation references (action_obey, action_alert). Every string
    constant in the scenario's scripts and every animation reference's
    name is taken as a name in every graph;
  - the permutation lists from those (next_animation_index, and the
    parent).
  Everything else no mission state can select: the weapon types of
  weapons the map doesn't hold, the seats of vehicles it doesn't have.
- **duplicates** (exact): animations whose frames, default data and
  frame info are byte for byte the same, in one graph or across graphs
  (the marines, the crewmen and Keyes share a skeleton). Sharing one copy
  is a pointer in the converter. Across graphs it saves only in a piece
  holding both, so split-plan counts it per piece.
- **coarse** (visual): the non-player characters' animations encoded
  again with coarser steps (--coarse; rotation 2^-9, translation 2^-9;
  and 2^-8), with the worst rotation error in degrees.
- **stream** (load timing): the graphs only scripts and AI references
  name (the cinematics' graphs), and the animations of character graphs
  reached only by name, if they came from disc when their cutscene
  starts. A window of the largest is kept resident.

**Models**: the characters' models at the lowest level of detail (visual:
the super-low model at every distance), and parts whose vertex data is
the same in two models (exact).

**Dialogue**: the sounds the dialogue tags reach, what each line keeps
resident after level_measure's slim permutations and streamed mouth data,
and what loading a line's header with its samples would save (timing).

**Weapons and effects**: the projectiles' material responses (an effect
per material the projectile hits, projectiles.c) for material types no
surface in the mission has (exact): the BSPs' collision materials, the
fog planes, the collision models' materials and shields.

**The floor**: the globals by field, the interface references the game
never reads (exact), and the scenario's script nodes, whose source offset
only the console's compiler reads (exact, 16 bytes a node instead of 20).

With --budget it re-runs split-plan with the exact reductions applied
(split_plan.apply_diet) and reports each mission's pieces and load points.
"""

import hashlib
import json
import struct
import time
from collections import Counter, defaultdict

from . import animation_codec as codec
from . import split_measure as sm
from . import split_plan as sp
from . import xbox_animations
from .plugins import trim as trim_plugin
from .xbox_map import group_name

MB = 1048576.0

# ---------- the animation graph (model_animation_definitions.h; the schema's offsets)
ANTR_OVERLAYS, OVERLAY_SIZE = 0x00, 0x14
ANTR_SEATS, SEAT_SIZE = 0x0C, 0x64
SEAT_ANIMATIONS, SEAT_CLASSES = 0x40, 0x58
CLASS_SIZE, CLASS_ANIMATIONS, CLASS_TYPES = 0xBC, 0x98, 0xB0
TYPE_SIZE, TYPE_ANIMATIONS = 0x3C, 0x30
ANTR_WEAPON, WEAPON_ANIMATIONS_SIZE, WEAPON_ANIMATIONS = 0x18, 0x1C, 0x10
ANTR_VEHICLE, VEHICLE_SIZE, VEHICLE_ANIMATIONS, VEHICLE_SUSPENSIONS = 0x24, 0x74, 0x5C, 0x68
SUSPENSION_SIZE = 0x14
ANTR_DEVICE, DEVICE_SIZE, DEVICE_ANIMATIONS = 0x30, 0x60, 0x54
ANTR_DAMAGE = 0x3C
ANTR_FIRST_PERSON, FIRST_PERSON_SIZE, FIRST_PERSON_ANIMATIONS = 0x48, 0x1C, 0x10
ANTR_NODES, NODE_SIZE = 0x68, 0x40
ANTR_ANIMATIONS, ANIMATION_SIZE = 0x74, 0xB4
ANIMATION_NEXT, ANIMATION_PARENT, ANIMATION_FRAME_INFO = 0x38, 0x42, 0x48
BASE_SEATS = ("asleep", "alert", "stand", "crouch", "flee", "flaming")

# ---------- objects
WEAPON_LABEL = 0x30C                 # weapon_definition: weapon.label
UNIT_SEATS, UNIT_SEAT_SIZE = 0x2E4, 0x11C
UNIT_DIALOGUE_VARIANTS, DIALOGUE_VARIANT_SIZE = 0x2B4, 0x18
OBJECT_MODEL = 0x28
OBJECT_ANIMATION_GRAPH = 0x38
ACTOR_VARIANT_UNIT = 0x14
PLAYER_UNIT_GROUPS = ("bipd",)

# ---------- materials
PROJECTILE_RESPONSES, RESPONSE_SIZE = 0x240, 0xA0
COLL_SHIELD_MATERIAL, COLL_MATERIALS, COLL_MATERIAL_SIZE, COLL_MATERIAL_TYPE = 0xD2, 0x234, 0x48, 0x24
SBSP_COLLISION_MATERIALS, COLLISION_MATERIAL_SIZE = 0xA4, 0x14
SBSP_FOG_PLANES, FOG_PLANE_SIZE = 0x178, 0x20
SHADER_MATERIAL_TYPE = 0x22

# the interface references nothing in the game reads (interface.c's
# interface_get_tag_index callers): the system font and the editor's colours
SOUND_DEFINITION_UNUSED = 36       # sound_definition's unused0..2
SOUND_PITCH_RANGE_SIZE, SOUND_PITCH_RANGE_NAME = 0x48, 32
DIALOGUE_SIZE, DIALOGUE_VOCALIZATIONS = 0x1010, 166
DIALOGUE_STUB = 16                 # a line's class, gain, flags and samples' place, if the rest streams

INTERFACE_UNREAD = ("_interface_font_system]", "_interface_color_table_editor]")

COARSE_LEVELS = (("coarse 2^-9", 9, 9), ("coarser 2^-8", 8, 8))

EFFECT_GROUPS = {"effe", "part", "pctl", "cont", "jpt!", "ligh", "glw!", "deca", "lens", "elec", "pphy", "foot",
                 "mgs2", "lifi", "spla", "metr"}


def category(group: str, dialogue: bool) -> str:
    if dialogue and group in ("snd!", "udlg"):
        return "dialogue"
    if group == "antr":
        return "animations"
    if group in ("mode", "mod2"):
        return "models"
    if group == "coll":
        return "collision"
    if group in ("snd!", "lsnd", "snde", "sndl"):
        return "sounds"
    if group in EFFECT_GROUPS:
        return "effects"
    if group in ("weap", "proj", "eqip", "garb"):
        return "weapons"
    if group in ("bitm",) or group in sm.CATEGORIES[5][1]:
        return "shaders and bitmaps"
    if group in ("actr", "actv", "bipd", "vehi", "flag"):
        return "characters and AI"
    return "other"


CATEGORY_ORDER = ("animations", "models", "collision", "dialogue", "sounds", "weapons", "effects",
                  "shaders and bitmaps", "characters and AI", "other")


def cstring(data, offset, size=32) -> str:
    return data[offset:offset + size].split(b"\0")[0].decode("latin-1")


def leaf(name: str) -> str:
    return name.split("\\")[-1]


class Diet:
    """the measurements for one mission, from its split_plan.Plan"""

    def __init__(self, plan, coarse=False):
        self.plan = plan
        self.mission = plan.mission
        self.xmap = plan.xmap
        self.data = plan.xmap.data
        self.timings = {}
        began = time.time()
        self.floor_tags = set(sp.bits_of(plan.floor_bits))
        self.everything = self.mission.closure(set().union(*plan.roots_by_key.values()) | plan.floor_roots)
        self.everything = {t for t in self.everything if self.xmap.tags[t].offset >= 0
                           and group_name(self.xmap.tags[t].group) != "sbsp"}
        self.dialogue_tags = self._dialogue_tags()
        self.names = self._names()
        self.weapon_labels, self.seat_labels = self._labels()
        self._encoded_sizes()
        self.graphs = {t.index: self._graph(t) for t in self.xmap.tags_of("antr")}
        self._reach()
        self._duplicates()
        self._streaming()
        self.timings["animations"] = time.time() - began
        began = time.time()
        self.coarse = self._coarse() if coarse else {}
        self.timings["coarse"] = time.time() - began
        began = time.time()
        self._models()
        self._materials()
        self._floor()
        self._sounds()
        self._dialogue()
        self._windows()
        self._characters()
        self.timings["rest"] = time.time() - began

    # ---------- reading
    def block(self, offset, size):
        return self.xmap.block(offset, size)

    def indices(self, offset):
        return [struct.unpack_from("<h", self.data, e)[0] for e in self.block(offset, 2)]

    def group(self, t):
        return group_name(self.xmap.tags[t].group)

    def best(self, t):
        return self.plan.tag_best[t]

    # ---------- what the mission can select
    def _names(self):
        """every string the scripts hold and every AI animation reference's
        name: the names a graph can be asked for (lower case, as _stricmp)"""
        names = set()
        mission = self.mission
        for claim in mission.walk.claims:
            if claim.region == 0 and claim.tag == mission.scenario.index and claim.label == "hs_string_constants":
                at = mission.walk.regions[0].file_offset + claim.offset
                for text in self.data[at:at + claim.size].split(b"\0"):
                    if text:
                        names.add(text.decode("latin-1").lower())
        for e in mission.scenario_block(sm.AI_ANIMATIONS, sm.AI_ANIMATION_SIZE):
            names.add(cstring(self.data, e).lower())
        return names

    def _labels(self):
        weapons = {cstring(self.data, t.offset + WEAPON_LABEL).lower() for t in self.xmap.tags_of("weap")}
        seats = set(BASE_SEATS)
        for group in ("bipd", "vehi"):
            for t in self.xmap.tags_of(group):
                for e in self.block(t.offset + UNIT_SEATS, UNIT_SEAT_SIZE):
                    seats.add(cstring(self.data, e + 4).lower())
        return weapons, seats

    def _dialogue_tags(self):
        out = set()
        for t in self.xmap.tags_of("udlg"):
            out |= self.mission.closure({t.index})
        return {t for t in out if self.group(t) in ("snd!", "udlg")}

    # ---------- the animations
    def _encoded_sizes(self):
        """each animation's frame data as encoded: the Xbox size less what
        the trim's animations candidate saved there"""
        saved = {}
        base = self.xmap.tag_data_offset
        for region, start, size, why in self.mission.recorder.removed:
            if region == 0 and why in ("animations", "compressed-prefix"):
                saved[start + base] = saved.get(start + base, 0) + size
        self.encoded_saved = saved

    def _graph(self, tag):
        data, at = self.data, tag.offset
        animations = []
        for index, e in enumerate(self.block(at + ANTR_ANIMATIONS, ANIMATION_SIZE)):
            name = cstring(data, e)
            nxt = struct.unpack_from("<h", data, e + ANIMATION_NEXT)[0]
            parent = struct.unpack_from("<h", data, e + ANIMATION_PARENT)[0]
            frame_info = max(0, struct.unpack_from("<i", data, e + ANIMATION_FRAME_INFO)[0])
            default = max(0, struct.unpack_from("<i", data, e + 0x8C)[0])
            frames, address = struct.unpack_from("<i8xI", data, e + 0xA0)
            frames = max(0, frames)
            offset = self.xmap.offset(address) if frames and self.xmap.contains(address) else -1
            encoded = frames - self.encoded_saved.get(offset, 0)
            digest = None
            if frames or default:
                h = hashlib.blake2b(data[e + 0x20:e + 0x38] + data[e + 0x5C:e + 0x8C], digest_size=16)
                for size, field in ((frame_info, 0x48 + 0xC), (default, 0x8C + 0xC), (frames, 0xA0 + 0xC)):
                    addr = struct.unpack_from("<I", data, e + field)[0]
                    if size and self.xmap.contains(addr, size):
                        o = self.xmap.offset(addr)
                        h.update(data[o:o + size])
                    h.update(struct.pack("<i", size))
                digest = h.digest()
            animations.append({"name": name, "next": nxt, "parent": parent, "frame_info": frame_info,
                               "default": default, "frames": frames, "encoded": encoded, "digest": digest,
                               "bytes": ANIMATION_SIZE + frame_info + default + encoded,
                               "data_bytes": frame_info + default + encoded})
        tables = []                          # (kind, [indices])
        for e in self.block(at + ANTR_OVERLAYS, OVERLAY_SIZE):
            tables.append(("overlays", [struct.unpack_from("<h", data, e)[0]]))
        seats = []
        for e in self.block(at + ANTR_SEATS, SEAT_SIZE):
            classes = []
            for c in self.block(e + SEAT_CLASSES, CLASS_SIZE):
                types = [(cstring(data, w).lower(), self.indices(w + TYPE_ANIMATIONS))
                         for w in self.block(c + CLASS_TYPES, TYPE_SIZE)]
                classes.append((cstring(data, c).lower(), self.indices(c + CLASS_ANIMATIONS), types))
            seats.append((cstring(data, e).lower(), self.indices(e + SEAT_ANIMATIONS), classes))
        for e in self.block(at + ANTR_WEAPON, WEAPON_ANIMATIONS_SIZE):
            tables.append(("weapon", self.indices(e + WEAPON_ANIMATIONS)))
        for e in self.block(at + ANTR_VEHICLE, VEHICLE_SIZE):
            tables.append(("vehicle", self.indices(e + VEHICLE_ANIMATIONS)))
            for s in self.block(e + VEHICLE_SUSPENSIONS, SUSPENSION_SIZE):
                tables.append(("vehicle", [struct.unpack_from("<h", data, s + 2)[0]]))
        for e in self.block(at + ANTR_DEVICE, DEVICE_SIZE):
            tables.append(("device", self.indices(e + DEVICE_ANIMATIONS)))
        tables.append(("damage", self.indices(at + ANTR_DAMAGE)))
        for e in self.block(at + ANTR_FIRST_PERSON, FIRST_PERSON_SIZE):
            tables.append(("first person", self.indices(e + FIRST_PERSON_ANIMATIONS)))
        nodes = tuple(cstring(data, e).lower() for e in self.block(at + ANTR_NODES, NODE_SIZE))
        return {"tag": tag.index, "name": tag.name, "animations": animations, "tables": tables, "seats": seats,
                "nodes": nodes}

    def _reach(self):
        """each graph's animations, by how they can be reached: 'table' (a
        behaviour table the mission can select), 'name' (only by a name the
        scripts or the AI hold), or unreachable"""
        self.unreachable = {}        # tag: bytes
        self.unreachable_rows = {}   # tag: Counter(reason: bytes)
        self.reach = {}
        for t, graph in self.graphs.items():
            animations = graph["animations"]
            count = len(animations)
            table = set()
            for kind, entries in graph["tables"]:
                table.update(i for i in entries if 0 <= i < count)
            for label, entries, classes in graph["seats"]:
                seat_entries = set(i for i in entries if 0 <= i < count)
                class_entries = set()
                for class_index, (class_label, class_animations, types) in enumerate(classes):
                    kept = [k for k, (type_label, _) in enumerate(types)
                            if k == 0 or type_label == "" or type_label in self.weapon_labels]
                    if kept:
                        class_entries.update(i for i in class_animations if 0 <= i < count)
                        for k in kept:
                            class_entries.update(i for i in types[k][1] if 0 <= i < count)
                if label in self.seat_labels:
                    table |= seat_entries | class_entries
            named = {i for i, a in enumerate(animations) if a["name"].lower() in self.names}

            def chain(roots):
                seen, todo = set(), list(roots)
                while todo:
                    i = todo.pop()
                    if i in seen or not 0 <= i < count:
                        continue
                    seen.add(i)
                    todo.append(animations[i]["next"])
                    todo.append(animations[i]["parent"])
                return seen

            by_table = chain(table)
            by_name = chain(named) - by_table
            reach = ["table" if i in by_table else "name" if i in by_name else None for i in range(count)]
            self.reach[t] = reach
            # why the rest is out: the seat or weapon type it sits in
            why = {}
            for label, entries, classes in graph["seats"]:
                for i in entries:
                    if 0 <= i < count and reach[i] is None:
                        why.setdefault(i, f"seat {label}")
                for class_label, class_animations, types in classes:
                    for i in class_animations:
                        if 0 <= i < count and reach[i] is None:
                            why.setdefault(i, f"seat {label}" if label not in self.seat_labels
                                           else f"weapon class {class_label}")
                    for type_label, type_animations in types:
                        for i in type_animations:
                            if 0 <= i < count and reach[i] is None:
                                why.setdefault(i, f"seat {label}" if label not in self.seat_labels
                                               else f"weapon type {type_label}")
            rows = Counter()
            for i, a in enumerate(animations):
                if reach[i] is None:
                    rows[why.get(i, "in no table")] += a["bytes"]
            self.unreachable[t] = sum(rows.values())
            self.unreachable_rows[t] = rows

    def _duplicates(self):
        """the reachable animations whose data is byte for byte another's:
        within a graph, a saving for the graph; across graphs, a group of
        graphs that saves in a piece holding more than one"""
        copies = defaultdict(list)                  # digest: [(tag, index)]
        for t, graph in self.graphs.items():
            for i, a in enumerate(graph["animations"]):
                if a["digest"] is not None and self.reach[t][i] is not None and a["data_bytes"] > 0:
                    copies[a["digest"]].append((t, i))
        self.duplicate_in_graph = Counter()         # tag: bytes
        groups = Counter()                          # frozenset(tags): bytes saved per extra graph present
        for digest, where in copies.items():
            if len(where) < 2:
                continue
            size = self.graphs[where[0][0]]["animations"][where[0][1]]["data_bytes"]
            per_tag = Counter(t for t, _ in where)
            for t, n in per_tag.items():
                if n > 1:
                    self.duplicate_in_graph[t] += (n - 1) * size
            if len(per_tag) > 1:
                groups[frozenset(per_tag)] += size
        self.duplicate_groups = dict(groups)
        # skeletons the graphs share
        skeletons = defaultdict(list)
        for t, graph in self.graphs.items():
            if graph["nodes"]:
                skeletons[graph["nodes"]].append(t)
        self.shared_skeletons = [sorted(v) for v in skeletons.values() if len(v) > 1]

    def _streaming(self):
        """graphs no object, unit or weapon reaches (only scripts and AI
        references name them), and the name-only animations of the others"""
        mission = self.mission
        referrers = defaultdict(set)
        for source, targets in mission.edges.items():
            for target in targets:
                referrers[target].add(source)
        object_reached = set()
        for t in self.everything:
            if self.group(t) == "antr" and referrers.get(t):
                object_reached.add(t)
        self.script_only_graphs = {t for t in self.graphs if t in self.everything and t not in object_reached}
        self.name_only = Counter()
        for t, graph in self.graphs.items():
            if t in self.script_only_graphs:
                continue
            for i, a in enumerate(graph["animations"]):
                if self.reach[t][i] == "name":
                    self.name_only[t] += a["bytes"]

    def _coarse(self):
        """the non-player characters' reachable animations encoded again at
        coarser steps: per graph, the bytes saved against today's encoding,
        and the worst rotation error"""
        from .check_animations import frame_errors
        out = {}
        player = self._player_graphs()
        by_key = {(a.tag_index, a.index): a for a in xbox_animations.animations_of(self.xmap)}
        for name, rotation, translation in COARSE_LEVELS:
            options = codec.Options(rotation_shift=rotation, translation_shift_max=translation)
            rows = {}
            for t, graph in self.graphs.items():
                if t in player or t not in self.everything or not graph["name"].startswith("characters\\"):
                    continue
                saved, worst, translation_worst = 0, 0.0, 0.0
                for i, a in enumerate(graph["animations"]):
                    if self.reach[t][i] is None:
                        continue
                    animation = by_key.get((t, i))
                    if animation is None or xbox_animations.encodable(animation):
                        continue
                    frames = xbox_animations.read_frames(self.xmap, animation)
                    blob = codec.encode(animation, frames, options)
                    if len(blob) >= a["encoded"]:
                        continue
                    saved += a["encoded"] - len(blob)
                    decoder = codec.Decoder(blob)
                    for frame in range(0, animation.frame_count, max(1, animation.frame_count // 8)):
                        r, tr, _ = frame_errors(xbox_animations.frame_bytes(self.xmap, animation, frame),
                                                decoder.frame_bytes(frame), animation.channels)
                        worst = max(worst, r)
                        translation_worst = max(translation_worst, tr)
                rows[t] = {"saved": saved, "rotation_degrees": worst, "translation": translation_worst}
            out[name] = rows
        return out

    def _player_graphs(self):
        """the player's graphs: the globals' player unit's, and the first
        person ones"""
        player = set()
        for t in self.floor_tags:
            if self.group(t) == "antr" and ("cyborg" in self.xmap.tags[t].name or "\\fp\\" in self.xmap.tags[t].name
                                            or self.xmap.tags[t].name.endswith("\\fp")):
                player.add(t)
        return player

    # ---------- models
    def _models(self):
        """per model: the bytes its geometries keep at LOD low and at the
        lowest LOD (vertex data as 16-byte meshlet vertices); and the parts
        whose vertex data another model has too"""
        xmap, data = self.xmap, self.data
        tags = self.mission.walk.regions[0]
        from . import tag_walk
        ranges = tag_walk.buffer_ranges(self.mission.walk, self.mission.recorder.gaps)
        cap = self.plan.options.trim_lod if self.plan.options.trim_lod is not None else 1
        self.lod_saving = {}
        self.lod_rows = {}
        part_hash = defaultdict(set)
        part_bytes = {}

        def span_of(part, field):
            obj = struct.unpack_from("<I", data, part + field)[0] - tags.base
            if not 0 <= obj < tags.size:
                return None
            address = struct.unpack_from("<I", data, tags.file_offset + obj + 4)[0]
            return ranges.get((0, address - tags.base))

        for instance in xmap.tags_of("mode"):
            geometry_bytes = []
            geometries = xmap.block(instance.offset + trim_plugin.MODEL_GEOMETRIES, trim_plugin.GEOMETRY_SIZE)
            for g, geometry in enumerate(geometries):
                total = trim_plugin.GEOMETRY_SIZE
                for part in xmap.block(geometry + trim_plugin.GEOMETRY_PARTS, trim_plugin.PART_SIZE):
                    total += trim_plugin.PART_SIZE + 2 * trim_plugin.BUFFER_SIZE
                    vertex = span_of(part, trim_plugin.PART_VERTEX_BUFFER_OBJECT)
                    index = span_of(part, trim_plugin.PART_TRIANGLE_BUFFER_OBJECT)
                    if vertex:
                        total += (vertex[1] - vertex[0]) // 2
                    if index:
                        total += index[1] - index[0]
                    if vertex:
                        blob = data[tags.file_offset + vertex[0]:tags.file_offset + vertex[1]]
                        if index:
                            blob += data[tags.file_offset + index[0]:tags.file_offset + index[1]]
                        digest = hashlib.blake2b(blob, digest_size=16).digest()
                        part_hash[digest].add((instance.index, g))
                        part_bytes[digest] = (vertex[1] - vertex[0]) // 2 + (index[1] - index[0] if index else 0)
                geometry_bytes.append(total)

            def kept(c):
                out = set()
                for region in xmap.block(instance.offset + trim_plugin.MODEL_REGIONS, trim_plugin.REGION_SIZE):
                    for permutation in xmap.block(region + trim_plugin.REGION_PERMUTATIONS,
                                                  trim_plugin.PERMUTATION_SIZE):
                        indices = struct.unpack_from("<5h", data, permutation + trim_plugin.PERMUTATION_GEOMETRY_INDICES)
                        out.update(i for i in indices[:c + 1] if 0 <= i < len(geometries))
                return out

            today, lowest = kept(cap), kept(0)
            saving = sum(geometry_bytes[g] for g in today - lowest)
            self.lod_saving[instance.index] = saving
            self.lod_rows[instance.index] = {"kept": len(today), "lowest": len(lowest),
                                             "bytes": sum(geometry_bytes[g] for g in today)}
        # identical parts across models (each model's kept geometries)
        groups = Counter()
        for digest, where in part_hash.items():
            models = {t for t, g in where}
            if len(models) > 1:
                groups[frozenset(models)] += part_bytes[digest]
        self.shared_part_groups = dict(groups)

    def character_models(self):
        """the models of the bipeds the actor variants use, but the player's"""
        out = set()
        player = self.player_unit()
        for t in self.xmap.tags_of("bipd"):
            if t.index == player:
                continue
            model = self.mission.tag_index(struct.unpack_from("<I", self.data, t.offset + OBJECT_MODEL + 0xC)[0])
            if model is not None:
                out.add(model)
        return out

    def player_unit(self):
        for tag, label, datum, region, offset in self.mission.walk.references:
            if label.startswith("player_information[].player_unit"):
                return self.mission.tag_index(datum)
        return None

    # ---------- weapons and effects: material responses
    def _materials(self):
        data, mission = self.data, self.mission
        present = set()
        self.material_check = Counter()     # (runtime type, shader's type): count
        for region in mission.walk.regions[1:]:
            base = struct.unpack_from("<I", data, region.file_offset)[0] - region.base
            for e in mission.region_block(region, base + SBSP_COLLISION_MATERIALS, COLLISION_MATERIAL_SIZE):
                kind = struct.unpack_from("<h", data, e + 0x12)[0]
                shader = mission.tag_index(struct.unpack_from("<I", data, e + 0xC)[0])
                if shader is not None and self.xmap.tags[shader].offset >= 0:
                    shader_kind = struct.unpack_from("<h", data, self.xmap.tags[shader].offset + SHADER_MATERIAL_TYPE)[0]
                    present.add(shader_kind)
                    self.material_check[(kind, shader_kind)] += 1
                present.add(kind)
            for e in mission.region_block(region, base + SBSP_FOG_PLANES, FOG_PLANE_SIZE):
                present.add(struct.unpack_from("<h", data, e + 2)[0])
        for t in self.xmap.tags_of("coll"):
            present.add(struct.unpack_from("<h", data, t.offset + COLL_SHIELD_MATERIAL)[0])
            for e in self.block(t.offset + COLL_MATERIALS, COLL_MATERIAL_SIZE):
                present.add(struct.unpack_from("<h", data, e + COLL_MATERIAL_TYPE)[0])
        present.discard(-1)
        self.materials_present = present
        # the projectiles' responses for absent materials: the edges they add
        self.absent_edges = defaultdict(set)    # proj tag: targets reached only from absent responses
        kept_targets = defaultdict(set)
        absent_targets = defaultdict(set)
        for tag, label, datum, region, offset in mission.walk.references:
            if tag < 0 or self.group(tag) != "proj":
                continue
            target = mission.tag_index(datum)
            if target is None:
                continue
            if "material_responses[]" in label:
                index = self._response_index(tag, offset)
                if index is not None and index not in present:
                    absent_targets[tag].add(target)
                    continue
            kept_targets[tag].add(target)
        for tag, targets in absent_targets.items():
            self.absent_edges[tag] = targets - kept_targets[tag]

    def _response_index(self, tag, offset):
        data = self.data
        file_offset = self.mission.walk.regions[0].file_offset + offset
        for k, e in enumerate(self.block(self.xmap.tags[tag].offset + PROJECTILE_RESPONSES, RESPONSE_SIZE)):
            if e <= file_offset < e + RESPONSE_SIZE:
                return k
        return None

    def material_saving(self, tags, exclude=frozenset()):
        """the bytes of the tags only absent responses lead to from these
        roots (less exclude)"""
        mission = self.mission
        edges = mission.edges
        saved = {}
        for t, removed in self.absent_edges.items():
            if removed:
                edges[t] = edges[t] - removed
        try:
            after = mission.closure(tags)
        finally:
            for t, removed in self.absent_edges.items():
                if removed:
                    edges[t] = edges[t] | removed
        before = mission.closure(tags)
        gone = {t for t in before - after - exclude if self.xmap.tags[t].offset >= 0}
        return sum(self.best(t) for t in gone), gone

    # ---------- the floor
    def _floor(self):
        mission, plan = self.mission, self.plan
        globals_tag = next(t.index for t in self.xmap.tags if group_name(t.group) == "matg")
        by_label = defaultdict(set)
        unread = set()
        for tag, label, datum, region, offset in mission.walk.references:
            target = mission.tag_index(datum)
            if tag != globals_tag or target is None:
                continue
            if label.startswith(sm.GLOBALS_UNREAD):
                continue
            key = label.split("[")[0]
            if key == "interface_tag_references":
                key = "interface: " + label.split("[_interface_")[-1].rstrip("]")
                if any(label.endswith(u) for u in INTERFACE_UNREAD):
                    unread.add((label, target))
            by_label[key].add(target)
        closures = {k: mission.closure(v) for k, v in by_label.items()}
        rows = {}
        for k, tags in closures.items():
            others = set().union(*(c for kk, c in closures.items() if kk != k))
            rows[k] = {"bytes": sum(self.best(t) for t in tags if self.xmap.tags[t].offset >= 0),
                       "own": sum(self.best(t) for t in tags - others if self.xmap.tags[t].offset >= 0)}
        self.globals_rows = rows
        # the unread interface references: the tags only they reach
        floor_without = set(plan.floor_roots)
        edges = mission.edges
        saved_edges = set(edges[globals_tag])
        for label, target in unread:
            still = any(mission.tag_index(d) == target for tg, lb, d, r, o in mission.walk.references
                        if tg == globals_tag and lb != label and not lb.startswith(sm.GLOBALS_UNREAD))
            if not still:
                edges[globals_tag].discard(target)
        everywhere = mission.closure(floor_without | set().union(*(v for k, v in plan.roots_by_key.items() if k == ())))
        edges[globals_tag] = saved_edges
        before = self.floor_tags
        gone = {t for t in before - everywhere if self.xmap.tags[t].offset >= 0}
        # (a tag a placement or encounter also reaches stays)
        reached_elsewhere = mission.closure(set().union(*(v for k, v in plan.roots_by_key.items() if k != ())))
        gone -= reached_elsewhere
        self.interface_unread = gone
        self.interface_unread_bytes = sum(self.best(t) for t in gone)
        # the script nodes: 16 bytes instead of 20 (the source offset is the
        # console compiler's)
        self.node_saving = plan.hs_count * 4 if plan.hs_element_size == 20 else 0
        # the scenario's recorded animations (cutscene unit control), a
        # stream candidate
        self.recorded_animations = sum(c.size for c in mission.walk.claims
                                       if c.region == 0 and c.tag == mission.scenario.index
                                       and c.label.startswith("recorded_animations"))
        self.floor_rows = Counter()
        for t in self.floor_tags:
            self.floor_rows[category(self.group(t), t in self.dialogue_tags)
                            if self.group(t) != "scnr" else "scenario"] += self.best(t)

    # ---------- sounds: the definitions' and pitch ranges' unread bytes
    def _sounds(self):
        """per sound: the definition's 36 unused bytes (sound_definitions.h's
        unused0..2) and each pitch range's name (read only in two error
        messages); per dialogue tag: its 166 vocalizations as tag indices
        (unit_dialogue.c reads only their .index) instead of a 0x1010-byte
        definition of 16-byte references and padding"""
        pitch = Counter()
        for claim in self.mission.walk.claims:
            if claim.region == 0 and claim.group == "snd!" and claim.label == "pitch_ranges[]":
                pitch[claim.tag] += claim.size // SOUND_PITCH_RANGE_SIZE
        self.sound_slim = {}
        for t in self.xmap.tags_of("snd!"):
            if t.offset >= 0:
                self.sound_slim[t.index] = SOUND_DEFINITION_UNUSED + SOUND_PITCH_RANGE_NAME * pitch[t.index]
        self.dialogue_slim = {t.index: DIALOGUE_SIZE - DIALOGUE_VOCALIZATIONS * 4
                              for t in self.xmap.tags_of("udlg") if t.offset >= 0}

    def _windows(self):
        """what streaming leaves resident: the graphs (or name-only
        animations) one script and the scripts it calls name at once, the
        largest recorded animation, and four dialogue lines"""
        rows = self.mission.script_rows
        stream_bytes = {t: self.best(t) for t in self.script_only_graphs}
        for t, v in self.name_only.items():
            stream_bytes[t] = stream_bytes.get(t, 0) + v
        by_name = {}
        for i, row in enumerate(rows):
            by_name.setdefault(row["name"], i)
        names = [row["name"] for row in rows]
        window = 0
        for i, row in enumerate(rows):
            seen, todo, tags = set(), [i], set()
            while todo:
                k = todo.pop()
                if k in seen or not 0 <= k < len(rows):
                    continue
                seen.add(k)
                tags |= rows[k]["tags"]
                todo.extend(rows[k]["calls"])
            window = max(window, sum(stream_bytes.get(t, 0) for t in tags))
        self.stream_window = window
        recorded = [c.size for c in self.mission.walk.claims
                    if c.region == 0 and c.tag == self.mission.scenario.index
                    and c.label == "recorded_animations[].event_stream"]
        self.recorded_window = max(recorded, default=0)
        lines = [self.best(t) for t in self.dialogue_tags if self.group(t) == "snd!"]
        self.dialogue_window = 4 * max(lines, default=0)

    # ---------- dialogue
    def _dialogue(self):
        """what each dialogue line keeps resident"""
        mission = self.mission
        sounds = [t for t in self.dialogue_tags if self.group(t) == "snd!" and t in self.everything]
        rows = Counter()
        for t in sounds:
            rows["sounds"] += 1
            rows["bytes"] += self.best(t)
            s = self.plan.sounds.get(t, {})
            rows["permutations"] += s.get("permutations", 0)
            rows["mouth"] += s.get("mouth_bytes", 0)
            rows["subtitle"] += s.get("subtitle_bytes", 0)
        pitch = 0
        for claim in mission.walk.claims:
            if claim.region == 0 and claim.tag in self.dialogue_tags and claim.label == "pitch_ranges[]":
                pitch += claim.size // 0x48
        rows["pitch_ranges"] = pitch
        rows["udlg"] = sum(self.best(t) for t in self.dialogue_tags if self.group(t) == "udlg" and t in self.everything)
        # per line: the definition (0xA4), its pitch ranges (0x48), slim
        # permutations (level_measure.PERMUTATION_SLIM), the tag instance
        from . import level_measure as lm
        rows["definition_bytes"] = rows["sounds"] * 0xA4
        rows["pitch_range_bytes"] = pitch * 0x48
        rows["slim_permutation_bytes"] = rows["permutations"] * lm.PERMUTATION_SLIM
        rows["instance_bytes"] = rows["sounds"] * sm.TAG_INSTANCE_SIZE
        # a stub per line (its class, gain, flags and the samples' place on
        # disc: 16 bytes) if the rest came with the samples
        rows["header_with_samples_saving"] = rows["bytes"] - rows["sounds"] * DIALOGUE_STUB
        rows["slim_definitions"] = sum(self.sound_slim.get(t, 0) for t in sounds)
        rows["udlg_as_indices"] = sum(self.dialogue_slim.get(t, 0) for t in self.dialogue_tags
                                      if self.group(t) == "udlg" and t in self.everything)
        self.dialogue_rows = rows

    # ---------- the characters
    def _characters(self):
        """per character type (the biped an actor variant drives): what it
        brings beyond the floor, by category, and what each reduction saves"""
        mission, data = self.mission, self.data
        floor = self.floor_tags
        by_unit = defaultdict(set)
        for t in self.xmap.tags_of("actv"):
            unit = mission.tag_index(struct.unpack_from("<I", data, t.offset + ACTOR_VARIANT_UNIT + 0xC)[0])
            if t.index in self.everything:
                by_unit[unit].add(t.index)
        coarse = self.coarse.get(COARSE_LEVELS[0][0], {})
        coarser = self.coarse.get(COARSE_LEVELS[1][0], {}) if len(COARSE_LEVELS) > 1 else {}
        character_models = self.character_models()
        rows = {}
        for unit, variants in by_unit.items():
            tags = mission.closure(variants) - floor
            tags = {t for t in tags if self.xmap.tags[t].offset >= 0 and self.group(t) != "sbsp"}
            row = Counter()
            for t in tags:
                row[category(self.group(t), t in self.dialogue_tags)] += self.best(t)
            graphs = [t for t in tags if self.group(t) == "antr"]
            row["- unreachable animations"] = sum(self.unreachable.get(t, 0) for t in graphs)
            row["- duplicate animations (in graph)"] = sum(self.duplicate_in_graph.get(t, 0) for t in graphs)
            row["- name-only animations (stream)"] = sum(self.name_only.get(t, 0) for t in graphs)
            row["- coarse animations"] = sum(coarse.get(t, {}).get("saved", 0) for t in graphs)
            row["- coarser animations"] = sum(coarser.get(t, {}).get("saved", 0) for t in graphs)
            row["- lowest LOD"] = sum(self.lod_saving.get(t, 0) for t in tags if t in character_models)
            row["- absent materials"] = self.material_saving(variants, floor)[0]
            row["- slim sounds and dialogue tables"] = sum(self.sound_slim.get(t, 0) + self.dialogue_slim.get(t, 0)
                                                         for t in tags)
            voices = []
            if unit is not None:
                for e in self.block(self.xmap.tags[unit].offset + UNIT_DIALOGUE_VARIANTS, DIALOGUE_VARIANT_SIZE):
                    number = struct.unpack_from("<h", data, e)[0]
                    dialogue = mission.tag_index(struct.unpack_from("<I", data, e + 0x8 + 0xC)[0])
                    if dialogue is not None:
                        voices.append((number, dialogue))
            voice_rows = []
            closures = {d: mission.closure({d}) - floor for _, d in voices}
            for number, d in voices:
                others = set().union(*(c for k, c in closures.items() if k != d))
                voice_rows.append((number, leaf(self.xmap.tags[d].name),
                                   sum(self.best(t) for t in closures[d] - others)))
            name = leaf(self.xmap.tags[unit].name) if unit is not None else "(none)"
            rows[name] = {"variants": sorted(leaf(self.xmap.tags[v].name) for v in variants),
                          "unit": self.xmap.tags[unit].name if unit is not None else "", "row": dict(row),
                          "voices": voice_rows,
                          "total": sum(v for k, v in row.items() if not k.startswith("-"))}
        self.character_rows = rows

    def roots(self):
        plan = self.plan
        return set(plan.floor_roots) | set().union(*plan.roots_by_key.values())

    # ---------- the mission's summary
    def category_rows(self):
        """the mission's whole tag set (every piece's union) and the floor,
        by category, with each reduction"""
        tags = self.everything
        today = Counter()
        for t in tags:
            g = self.group(t)
            today["scenario" if g == "scnr" else category(g, t in self.dialogue_tags)] += self.best(t)
        graphs = [t for t in tags if self.group(t) == "antr"]
        coarse = self.coarse.get(COARSE_LEVELS[0][0], {})
        coarser = self.coarse.get(COARSE_LEVELS[1][0], {}) if len(COARSE_LEVELS) > 1 else {}
        shared = sum(v for k, v in self.duplicate_groups.items()
                     if len(k & set(graphs)) > 1) if self.duplicate_groups else 0
        character_models = self.character_models()
        reductions = {
            "animations: unreachable (exact)": sum(self.unreachable.get(t, 0) for t in graphs),
            "animations: duplicates in a graph (exact)": sum(self.duplicate_in_graph.get(t, 0) for t in graphs),
            "animations: duplicates across graphs, all present (exact)": shared,
            "animations: script-only graphs streamed (timing)": sum(self.best(t) for t in self.script_only_graphs),
            "animations: name-only animations streamed (timing)": sum(self.name_only.get(t, 0) for t in graphs),
            "animations: coarse 2^-9 (visual)": sum(coarse.get(t, {}).get("saved", 0) for t in graphs),
            "animations: coarser 2^-8 (visual)": sum(coarser.get(t, {}).get("saved", 0) for t in graphs),
            "models: characters at the lowest LOD (visual)": sum(self.lod_saving.get(t, 0) for t in tags
                                                                 if t in character_models),
            "models: identical parts shared (exact)": sum(v for k, v in self.shared_part_groups.items()
                                                          if len(k & tags) > 1),
            "sounds: slim definitions and pitch ranges (exact)": sum(self.sound_slim.get(t, 0) for t in tags),
            "dialogue: vocalization tables as tag indices (exact)": sum(self.dialogue_slim.get(t, 0) for t in tags),
            "dialogue: headers with the samples (timing)": self.dialogue_rows["header_with_samples_saving"],
            "effects: absent materials' responses (exact)": self.material_saving(self.roots())[0],
            "floor: unread interface references (exact)": self.interface_unread_bytes,
            "floor: script nodes at 16 bytes (exact)": self.node_saving,
            "floor: recorded animations streamed (timing)": self.recorded_animations,
        }
        return dict(today), reductions

    def report(self):
        today, reductions = self.category_rows()
        xmap = self.xmap
        top_unreachable = sorted(((v, xmap.tags[t].name, dict(self.unreachable_rows[t].most_common(4)))
                                  for t, v in self.unreachable.items() if t in self.everything and v), reverse=True)[:12]
        graph_rows = []
        for t, graph in self.graphs.items():
            if t not in self.everything:
                continue
            reach = self.reach[t]
            graph_rows.append({"graph": graph["name"], "animations": len(graph["animations"]),
                               "table": reach.count("table"), "name_only": reach.count("name"),
                               "unreachable": reach.count(None), "bytes": self.best(t),
                               "unreachable_bytes": self.unreachable[t],
                               "duplicate_in_graph": self.duplicate_in_graph.get(t, 0),
                               "name_only_bytes": self.name_only.get(t, 0),
                               "script_only": t in self.script_only_graphs,
                               "floor": t in self.floor_tags})
        graph_rows.sort(key=lambda r: -r["bytes"])
        return {
            "map": self.plan.name, "today": today, "reductions": reductions,
            "floor": dict(self.floor_rows), "floor_bytes": sum(self.floor_rows.values()),
            "globals": self.globals_rows,
            "interface_unread": sorted(xmap.tags[t].name for t in self.interface_unread),
            "dialogue": dict(self.dialogue_rows),
            "characters": self.character_rows,
            "graphs": graph_rows, "top_unreachable": top_unreachable,
            "shared_skeletons": [[leaf(xmap.tags[t].name) + " " + xmap.tags[t].name.split("\\")[1]
                                  if "\\" in xmap.tags[t].name else xmap.tags[t].name for t in g]
                                 for g in self.shared_skeletons],
            "duplicate_groups": [([xmap.tags[t].name for t in sorted(k)], v)
                                 for k, v in sorted(self.duplicate_groups.items(), key=lambda kv: -kv[1])[:10]],
            "shared_parts": [([xmap.tags[t].name for t in sorted(k)], v)
                             for k, v in sorted(self.shared_part_groups.items(), key=lambda kv: -kv[1])[:10]],
            "script_only_graphs": sorted((self.best(t), xmap.tags[t].name) for t in self.script_only_graphs)[::-1],
            "materials_present": sorted(self.materials_present),
            "windows": {"stream": self.stream_window, "recorded": self.recorded_window,
                        "dialogue": self.dialogue_window},
            "coarse": {name: {"saved": sum(r["saved"] for r in rows.values()),
                              "rotation_degrees": max((r["rotation_degrees"] for r in rows.values()), default=0),
                              "translation": max((r["translation"] for r in rows.values()), default=0)}
                       for name, rows in self.coarse.items()},
            "timings": self.timings,
        }


# ---------- the reductions, applied to a Plan
LEVELS = ("exact", "visual", "timing")


def apply(plan, diet, level="exact"):
    """split_plan's Plan with one level of reductions in place (call them
    in order: each adds to the last).

    exact: tag_best less the unreachable and in-graph duplicate animations
    and the sounds' and dialogue tables' unread bytes; the projectiles'
    absent-material edges and the unread interface references cut (their
    tags leave the closures); the script nodes at 16 bytes; and the
    duplicate animations and model parts across tags counted per piece.

    visual: the characters' animations at 2^-9 and their models at the
    lowest LOD.

    timing: the script-only graphs and name-only animations, the recorded
    animations and the dialogue lines' headers streamed, each with its
    window kept resident."""
    mission = plan.mission
    if level == "exact":
        for t, saving in diet.unreachable.items():
            plan.tag_best[t] -= saving
        for t, saving in diet.duplicate_in_graph.items():
            plan.tag_best[t] -= saving
        for t, saving in diet.sound_slim.items():
            plan.tag_best[t] -= saving
        for t, saving in diet.dialogue_slim.items():
            plan.tag_best[t] -= saving
        for t, removed in diet.absent_edges.items():
            if removed:
                mission.edges[t] = mission.edges[t] - removed
        globals_tag = next(t.index for t in plan.xmap.tags if group_name(t.group) == "matg")
        for t in diet.interface_unread:
            mission.edges[globals_tag].discard(t)
        plan.floor_roots = set(plan.floor_roots) - diet.interface_unread
        if plan.hs_element_size == 20:
            plan.tag_best[mission.scenario.index] -= plan.hs_count * 4
            plan.hs_element_size = 16
        # the shared groups: (bitset of tags, bytes saved per extra one present)
        groups = Counter()
        for k, v in list(diet.duplicate_groups.items()) + list(diet.shared_part_groups.items()):
            groups[sp.bitset(k)] += v
        plan.shared_groups = [(bits, v) for bits, v in groups.items()]
    elif level == "visual":
        for t, row in diet.coarse.get(COARSE_LEVELS[0][0], {}).items():
            plan.tag_best[t] -= row["saved"]
        for t in diet.character_models():
            plan.tag_best[t] -= diet.lod_saving.get(t, 0)
    elif level == "timing":
        for t in diet.script_only_graphs:
            plan.tag_best[t] = 0
        for t, v in diet.name_only.items():
            if t not in diet.script_only_graphs:
                plan.tag_best[t] -= v
        plan.tag_best[mission.scenario.index] -= diet.recorded_animations - diet.recorded_window
        for t in diet.dialogue_tags:
            if diet.group(t) == "snd!":
                plan.tag_best[t] = min(plan.tag_best[t], DIALOGUE_STUB)
        # the windows: on the scenario, which every piece has
        plan.tag_best[mission.scenario.index] += diet.stream_window + diet.dialogue_window
    recompute(plan)
    plan.diet = level


def recompute(plan):
    """split_plan.tag_costs' closures and floor again, after the edges
    changed"""
    plan.closures = {}
    mission = plan.mission
    material_bits = {}
    for b, model in enumerate(plan.models):
        for c in range(model.cluster_count):
            roots = set()
            for mi in model.cluster_vertices[c]:
                roots.update(plan.material_roots[b].get(mi, ()))
            if roots:
                material_bits[(b, c)] = plan.closure_bits(roots)
    plan.material_bits_by_key = material_bits
    everywhere = plan.closure_bits(plan.floor_roots | plan.roots_by_key.get((), set()))
    plan.floor_bits = everywhere
    plan.key_bits = {k: plan.closure_bits(v) & ~everywhere for k, v in plan.roots_by_key.items() if k != ()}
    plan.floor_bytes = sum(plan.tag_best[t] for t in sp.bits_of(everywhere))
    plan.floor_mouth = sum(plan.tag_mouth[t] for t in sp.bits_of(everywhere))
    plan.floor_mouth_max = max((plan.tag_mouth_max[t] for t in sp.bits_of(everywhere)), default=0)
    plan.floor_count = everywhere.bit_count()
    plan.floor_shared = shared_saving(plan, everywhere)


def shared_saving(plan, bits) -> int:
    saved = 0
    for mask, size in getattr(plan, "shared_groups", ()):
        n = (bits & mask).bit_count()
        if n > 1:
            saved += (n - 1) * size
    return saved


# ---------- the command
def mb(value) -> str:
    return f"{value / MB:.2f}"


def summary_text(report) -> str:
    today, reductions = report["today"], report["reductions"]
    lines = [f"{report['map']}: tag data {mb(sum(today.values()))} MB over every piece, floor {mb(report['floor_bytes'])}"]
    for k in CATEGORY_ORDER + ("scenario",):
        if today.get(k):
            lines.append(f"  {k:24} {mb(today[k]):>6}")
    for k, v in reductions.items():
        lines.append(f"  - {k:60} {mb(v):>6}")
    for name, row in sorted(report["characters"].items(), key=lambda kv: -kv[1]["total"]):
        r = row["row"]
        lines.append(f"  {name:28} {mb(row['total']):>5}  anim {mb(r.get('animations', 0))} "
                     f"(-{mb(r.get('- unreachable animations', 0))} unreachable) models {mb(r.get('models', 0))} "
                     f"dialogue {mb(r.get('dialogue', 0))} weapons {mb(r.get('weapons', 0))} "
                     f"effects {mb(r.get('effects', 0))}")
    return "\n".join(lines)


def run(options) -> int:
    budgets = options.budget or [sp.DEFAULT_BUDGETS[0], 6.1, 6.4]
    reports = []
    for path in options.maps:
        began = time.time()
        plan = sp.Plan(path, options)
        diet = Diet(plan, coarse=options.coarse)
        report = diet.report()
        if options.plan:
            report["plans"] = {}
            for level in ("today",) + (LEVELS if options.coarse else LEVELS[:1]):
                if level != "today":
                    apply(plan, diet, level)
                result, _ = sp.plan_mission(path, options, budgets, plan=plan)
                report["plans"][level] = {
                    "floor_bytes": plan.floor_bytes - shared_saving(plan, plan.floor_bits),
                    "doors": {str(b): sp.mission_summary_row(result, b) for b in budgets},
                    "seamless": {str(b): sp.mission_summary_row(result, b, "seamless") for b in budgets},
                    "bsps": pieces_of(result, budgets)}
        report["timings"]["total"] = time.time() - began
        print(summary_text(report), flush=True)
        for level, row in report.get("plans", {}).items():
            print(f"  {level}: floor {mb(row['floor_bytes'])} MB; " + "; ".join(
                f"{b} MB {row['doors'][str(b)]['pieces']} pieces {row['doors'][str(b)]['cuts']} load points"
                + (f" ({len(row['doors'][str(b)]['over'])} BSPs with pieces over)" if row['doors'][str(b)]['over'] else "")
                for b in budgets), flush=True)
        reports.append(report)
        if options.json:
            options.json.write_text(json.dumps(reports, indent=1, default=json_default))
    if options.markdown:
        print(markdown(reports, budgets if options.plan else []))
    return 0


def pieces_of(result, budgets):
    out = {}
    for row in result["bsps"]:
        entry = {}
        for b in budgets:
            p = row["plans"][sp.plan_key(b, "doors")]
            entry[str(b)] = {"pieces": 1 if p["fits"] else len(p["pieces"]), "cuts": 0 if p["fits"] else len(p["cuts"]),
                             "over": 0 if p["fits"] else sum(not q["fits"] for q in p["pieces"]),
                             "largest_tags": max((q["cost"]["tags"] for q in p["pieces"]), default=row["whole"]["tags"])}
        entry["whole_tags"] = row["whole"]["tags"]
        entry["whole_total"] = row["whole"]["total"]
        entry["smallest_cluster_total"] = row["smallest_cluster_total"]
        out[row["name"]] = entry
    return out


def json_default(value):
    if isinstance(value, (set, frozenset)):
        return sorted(value, key=str)
    if isinstance(value, bytes):
        return value.hex()
    return str(value)


def markdown(reports, budgets) -> str:
    out = []
    keys = list(reports[0]["reductions"]) if reports else []
    out.append("| Mission | Tag data today (all pieces) | Floor | " + " | ".join(keys) + " |")
    out.append("|---|---:|---:|" + "---:|" * len(keys))
    for r in reports:
        out.append(f"| {r['map']} | {mb(sum(r['today'].values()))} | {mb(r['floor_bytes'])} | "
                   + " | ".join(mb(r["reductions"][k]) for k in keys) + " |")
    if budgets and reports and "plans" in reports[0]:
        for level in reports[0]["plans"]:
            out.append("")
            out.append(f"{level}:")
            out.append("")
            out.append("| Mission | Floor | " + " | ".join(f"Pieces at {b} | Load points at {b}" for b in budgets) + " |")
            out.append("|---|---:|" + "---:|---:|" * len(budgets))
            for r in reports:
                row = r["plans"][level]
                out.append(f"| {r['map']} | {mb(row['floor_bytes'])} | " + " | ".join(
                    f"{row['doors'][str(b)]['pieces']} | {row['doors'][str(b)]['cuts']}" for b in budgets) + " |")
    return "\n".join(out)

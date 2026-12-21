"""What a campaign mission's converted textures take in video memory, and
what a view of it needs at once.

    convert_map texture-measure MAP CONTAINER [MAP CONTAINER ...] [--json OUT] [--markdown]

MAP is an Xbox map, packed as on the disc or unpacked (unpack_map.py), as
the Xbox linked it; CONTAINER the bitmaps plug-in's container converted
from it (convert --only bitmaps), whose records give each texture's bytes.
A texture's bytes are its data's, rounded to 32 as video memory takes them,
and a texture whose data another record shares is counted once in a set.

Per mission:
- the converted bytes by class, and by owner: each BSP's own (the closure of
  its structure tag through the schemas' references, tag_walk.references:
  its shaders, lightmaps, lens flares, weather, and its skies), the objects
  placed in it and the actors of its encounters (the closure of their
  palette tags), the globals (matg, the HUD, the first-person models), and
  what the scripts name;
- a view's working set, per cluster of each BSP (the camera's cluster):
  - the structure: the cluster's predicted resources, the bitmaps Bungie's
    tools listed for it and observer.c precaches when the camera enters it,
    and its sky's closure;
  - the objects: those placed in, and the actors starting in, the clusters
    its potentially visible set (cluster_data) holds, each drawn with the
    bitmaps of its definition's predicted resources (objects.c precaches
    them when it is made); an actor variant by its unit's and weapons';
  - the player: the first-person hands and the starting profiles' weapons'
    first-person models, and the HUD (the weapons', the grenades' and the
    unit's HUD interfaces, the HUD globals and the motion sensor).
  The median, 90th percentile and largest over the clusters, the BSP's
  structure set alone, and the union over the whole BSP (everything any
  of its views could need);
- the same, "native": less the bitmaps only maps the native paths don't
  draw reference (NOT_DRAWN_NATIVELY: a model's multipurpose, detail and
  reflection maps, the environment's bump, secondary and micro detail and
  reflection maps), which only a draw that falls back to the device loads;
  and "near": native, with only the objects in the camera's own cluster
  (the potentially visible set's objects are an upper bound, the own
  cluster's a lower one).

It reads the map as split_measure.py does, and places a point in a cluster
as it does in a BSP: the collision BSP's leaf, whose structure leaf names
the cluster.
"""

import json
import struct
from collections import Counter, defaultdict
from pathlib import Path

from . import container, tag_schema, tag_walk
from . import split_measure as sm
from .plugins import bitmaps as bitmaps_plugin
from .xbox_map import group_name

KB = 1024.0
ALIGNMENT = 32
PREDICTED_BITMAP = 0
# struct object_definition (object_definitions.h): its predicted resources
OBJECT_PREDICTED_RESOURCES = 0x170
PREDICTED_RESOURCE_SIZE = 8
# struct structure_bsp, struct structure_cluster, struct structure_leaf
SBSP_LEAVES, LEAF_SIZE, LEAF_CLUSTER = 0xE0, 0x10, 0x08
SBSP_CLUSTER_DATA = 0x140
CLUSTER_SKY, CLUSTER_PREDICTED_RESOURCES = 0x00, 0x28
SQUAD_ACTOR, LOCATION_ACTOR = 0x20, 0x18
# the maps the native paths do not draw (dc_xbox_native.c: a model's base
# map only; the environment's lightmap, base and primary detail maps): a
# bitmap only these reference is sampled only by a draw that falls back to
# the device
NOT_DRAWN_NATIVELY = {("soso", "multipurpose_map"), ("soso", "detail_map"), ("soso", "reflection_cube_map"),
                      ("senv", "secondary_detail_map"), ("senv", "micro_detail_map"), ("senv", "bump_map"),
                      ("senv", "reflection_cube_map")}
OBJECT_GROUPS = {"bipd", "vehi", "weap", "eqip", "scen", "mach", "ctrl", "lifi", "ssce", "garb", "obje", "unit",
                 "item", "devi", "plac", "proj"}


def textures_of(container_path: Path) -> dict:
    """(tag index, bitmap index) -> [(data offset, bytes, class, record)] for
    each layer"""
    found = container.read(Path(container_path).read_bytes())
    payload = found.sections[bitmaps_plugin.Bitmaps.section_id].payload
    count, record_size, records_offset = bitmaps_plugin.HEADER.unpack_from(payload, 0)[:3]
    out = defaultdict(list)
    for index in range(count):
        record = bitmaps_plugin.RECORD.unpack_from(payload, records_offset + index * record_size)
        (tag_index, _, bitmap_index, layer, kind, word, width, height, offset, size, _, _, levels, _, flags) = record
        out[(tag_index, bitmap_index)].append({
            "offset": offset, "bytes": (size + ALIGNMENT - 1) // ALIGNMENT * ALIGNMENT,
            "class": bitmaps_plugin.CLASSES[kind][0], "vq": bool(flags & bitmaps_plugin.FLAG_VQ),
            "mipmapped": bool(flags & bitmaps_plugin.FLAG_MIPMAPPED), "size": (width, height)})
    return out


class TextureMission:
    def __init__(self, map_path: Path, container_path: Path):
        self.xmap = sm.load_map(map_path)
        self.schema = tag_schema.load()
        self.walk = tag_walk.walk(self.xmap, self.schema)
        mission = sm.Mission(self.xmap, self.walk, None)
        mission.walk_schema = self.schema
        mission.references()
        mission.locate()
        mission.placements()
        mission.scripts()
        mission.conversations()
        self.mission = mission
        self.data = self.xmap.data
        self.textures = textures_of(container_path)
        self.by_tag = defaultdict(list)
        for (tag, bitmap), rows in self.textures.items():
            self.by_tag[tag].append(bitmap)
        self.labelled = defaultdict(list)       # tag -> [(label, target)]
        for tag, label, datum, _, _ in self.walk.references:
            target = mission.tag_index(datum)
            if tag >= 0 and target is not None:
                self.labelled[tag].append((label, target))
        # each bitmap tag's roles: how the shaders and effects reference it
        roles = defaultdict(set)
        for tag, rows in self.labelled.items():
            group = self.group(tag)
            if group == "bitm":
                continue
            for label, target in rows:
                if self.group(target) == "bitm" and "predicted_resources" not in label:
                    roles[target].add((group, label))
        self.roles = roles
        self.undrawn = {tag for tag, found in roles.items() if found and found <= NOT_DRAWN_NATIVELY}

    # ---------- sets of textures

    def group(self, tag):
        return group_name(self.xmap.tags[tag].group)

    def bitmap_keys(self, tags) -> set:
        """every bitmap of the bitm tags among tags"""
        return {(tag, bitmap) for tag in tags if self.group(tag) == "bitm" for bitmap in self.by_tag.get(tag, ())}

    def closure_keys(self, roots) -> set:
        return self.bitmap_keys(self.mission.closure(set(roots)))

    def native(self, keys) -> set:
        """those the native paths draw"""
        return {key for key in keys if key[0] not in self.undrawn}

    def size(self, keys) -> int:
        """bytes in video memory, each distinct texture once"""
        seen = {}
        for key in keys:
            for row in self.textures.get(key, ()):
                seen[row["offset"]] = row["bytes"]
        return sum(seen.values())

    def by_class(self, keys) -> Counter:
        seen = {}
        for key in keys:
            for row in self.textures.get(key, ()):
                seen[row["offset"]] = (row["class"], row["bytes"])
        out = Counter()
        for kind, size in seen.values():
            out[kind] += size
        return out

    def predicted(self, file_offsets) -> set:
        """the bitmaps of predicted-resource elements"""
        out = set()
        for element in file_offsets:
            kind, resource = struct.unpack_from("<hh", self.data, element)
            tag = self.mission.tag_index(struct.unpack_from("<I", self.data, element + 4)[0])
            if kind == PREDICTED_BITMAP and tag is not None and self.group(tag) == "bitm":
                if (tag, resource) in self.textures:
                    out.add((tag, resource))
        return out

    def object_draw(self, tag, depth=0) -> set:
        """an object's bitmaps as it is drawn: its definition's predicted
        resources (its model's closure if it has none); an actor variant's
        unit's and weapons'"""
        if tag is None or depth > 4:
            return set()
        group = self.group(tag)
        instance = self.xmap.tags[tag]
        if group == "actv":
            out = set()
            for label, target in self.labelled[tag]:
                if label in ("unit_reference", "ranged_combat.reference", "major_upgrade_reference"):
                    out |= self.object_draw(target, depth + 1)
            return out
        if group not in OBJECT_GROUPS or instance.offset < 0:
            return set()
        out = self.predicted(self.xmap.block(instance.offset + OBJECT_PREDICTED_RESOURCES, PREDICTED_RESOURCE_SIZE))
        if not out:
            models = [t for label, t in self.labelled[tag] if label == "object.model"]
            out = self.closure_keys(models)
        # what it carries (a biped's weapon is placed or listed separately)
        return out

    # ---------- where things are

    def bsp_regions(self):
        for index, region in enumerate(self.walk.regions[1:]):
            base = struct.unpack_from("<I", self.data, region.file_offset)[0] - region.base
            yield index, region, base

    def cluster_of(self, bsp, point):
        """(BSP, cluster) of a point, or None"""
        located = self.mission.bsp3d[bsp]
        if not located:
            return None
        leaves = self.leaves[bsp]
        for lift in (0.0, 0.1, 0.3, 1.0):
            leaf = self.mission.leaf(located, (point[0], point[1], point[2] + lift))
            if leaf is not None and leaf < len(leaves):
                return leaves[leaf]
        return None

    def locate_clusters(self):
        m = self.mission
        self.leaves, self.clusters, self.visible = [], [], []
        for index, region, base in self.bsp_regions():
            leaves = [struct.unpack_from("<h", self.data, e + LEAF_CLUSTER)[0]
                      for e in m.region_block(region, base + SBSP_LEAVES, LEAF_SIZE)]
            self.leaves.append(leaves)
            clusters = m.region_block(region, base + sm.SBSP_CLUSTERS, sm.CLUSTER_SIZE)
            rows = []
            for element in clusters:
                at = element - region.file_offset
                rows.append({"sky": m.u16(element + CLUSTER_SKY),
                             "predicted": self.predicted(m.region_block(region, at + CLUSTER_PREDICTED_RESOURCES,
                                                                        PREDICTED_RESOURCE_SIZE))})
            self.clusters.append(rows)
            # the potentially visible set: a bit vector of clusters per cluster
            count = len(clusters)
            words = (count + 31) // 32
            size, _, _, address = struct.unpack_from("<iiII", self.data, region.file_offset + base + SBSP_CLUSTER_DATA)
            visible = [set(range(count)) for _ in range(count)]
            if count and size >= count * words * 4 and region.contains(address, size):
                start = region.file_offset + address - region.base
                for c in range(count):
                    bits = struct.unpack_from(f"<{words}I", self.data, start + c * words * 4)
                    visible[c] = {d for d in range(count) if bits[d >> 5] >> (d & 31) & 1} | {c}
            self.visible.append(visible)

    def placed(self):
        """(BSP, cluster) -> [object or actor variant tag]"""
        m = self.mission
        sizes = m._element_sizes()
        out = defaultdict(list)
        self.unlocated = 0
        for kind, (block, palette_block) in sm.PLACEMENTS.items():
            palette = [m.tag_index(struct.unpack_from("<I", self.data, e + 0xC)[0])
                       for e in m.scenario_block(palette_block, sm.PALETTE_ENTRY_SIZE)]
            for element in m.scenario_block(block, sizes[kind]):
                index = m.u16(element)
                if not 0 <= index < len(palette) or palette[index] is None:
                    continue
                self._place(out, m.point(element + 8), palette[index])
        actors = [m.tag_index(struct.unpack_from("<I", self.data, e + 0xC)[0])
                  for e in m.scenario_block(sm.ACTOR_PALETTE, 0x10)]
        for element in m.scenario_block(sm.ENCOUNTERS, sm.ENCOUNTER_SIZE):
            for squad in self.xmap.block(element + sm.SQUADS, sm.SQUAD_SIZE):
                squad_actor = m.u16(squad + SQUAD_ACTOR)
                for start in self.xmap.block(squad + sm.STARTING_LOCATIONS, sm.STARTING_LOCATION_SIZE):
                    actor = m.u16(start + LOCATION_ACTOR)
                    actor = actor if actor >= 0 else squad_actor
                    if 0 <= actor < len(actors) and actors[actor] is not None:
                        self._place(out, m.point(start), actors[actor])
        return out

    def _place(self, out, point, tag):
        found = False
        for bsp in self.mission.bsps_of_point(point):
            cluster = self.cluster_of(bsp, point)
            if cluster is not None and cluster >= 0:
                out[(bsp, cluster)].append(tag)
                found = True
        if not found:
            self.unlocated += 1

    # ---------- the player

    def player(self):
        """(first-person keys, HUD keys, weapons' other keys)"""
        globals_tags = [t.index for t in self.xmap.tags if self.group(t.index) == "matg"]
        scenario = self.mission.scenario.index
        weapons = {t for label, t in self.labelled[scenario] if label.startswith("starting_profiles[]")}
        fp_roots, hud_roots = set(), set()
        for tag in globals_tags:
            for label, target in self.labelled[tag]:
                if label.startswith("first_person_interface[].hands"):
                    fp_roots.add(target)
                elif label.startswith("grenades[].hud_interface"):
                    hud_roots.add(target)
                elif label.startswith("interface_tag_references[]") and any(
                        word in label for word in ("hud_globals", "hud_digits", "motion")):
                    hud_roots.add(target)
                elif label.startswith("player_information[].player_unit"):
                    for unit_label, unit_target in self.labelled[target]:
                        if "hud_interface" in unit_label:
                            hud_roots.add(unit_target)
        for weapon in weapons:
            for label, target in self.labelled[weapon]:
                if label.endswith("first_person_model"):
                    fp_roots.add(target)
                elif label.endswith("hud_interface"):
                    hud_roots.add(target)
        fp = self.closure_keys(fp_roots)
        hud = self.closure_keys(hud_roots)
        rest = self.closure_keys(weapons) - fp - hud
        return fp, hud, rest, weapons

    # ---------- the measurement

    def measure(self) -> dict:
        m = self.mission
        xmap = self.xmap
        self.locate_clusters()
        placed = self.placed()
        everything = set(self.textures)
        report = {"map": xmap.name, "bytes": self.size(everything), "by_class": dict(self.by_class(everything)),
                  "textures": sum(len(v) for v in self.textures.values())}

        # by owner
        fp, hud, weapon_rest, weapons = self.player()
        skies = [m.tag_index(struct.unpack_from("<I", self.data, e + 0xC)[0]) for e in m.scenario_block(sm.SKIES, 0x10)]
        globals_tags = {t.index for t in xmap.tags if self.group(t.index) == "matg"}
        globals_keys = self.closure_keys(globals_tags)
        ui_keys = self.closure_keys({t.index for t in xmap.tags if t.name.startswith("ui\\")})
        report["player"] = {"first_person": self.size(fp), "hud": self.size(hud), "weapons_other": self.size(weapon_rest),
                            "first_person_and_hud": self.size(fp | hud),
                            "starting_weapons": sorted(xmap.tags[w].name for w in weapons)}
        report["globals"] = self.size(globals_keys)
        report["not_drawn_natively"] = self.size({k for k in everything if k[0] in self.undrawn})
        report["not_drawn_by_role"] = {}
        for group, label in sorted(NOT_DRAWN_NATIVELY):
            tags = {t for t, found in self.roles.items() if (group, label) in found and t in self.undrawn}
            report["not_drawn_by_role"][f"{group} {label}"] = self.size(self.bitmap_keys(tags))
        report["ui"] = self.size(ui_keys)

        bsps = []
        for index, region, base in self.bsp_regions():
            tag = m.bsp_tags[index]
            located = m.bsp3d[index]
            bsp_skies = {skies[s] for s in (located[3] if located else ()) if s < len(skies)}
            structure = self.closure_keys({tag} | bsp_skies)
            part, roots = m.part_tags({index})
            objects = self.closure_keys(roots.get("placements", set()) | roots.get("encounters", set()))
            scripts = self.closure_keys(roots.get("scripts", set()))
            whole = self.bitmap_keys(part)
            clusters = self.clusters[index]
            views = []
            union_view = set()
            for c, row in enumerate(clusters):
                sky = {skies[row["sky"]]} if 0 <= row["sky"] < len(skies) and skies[row["sky"]] is not None else set()
                structure_view = row["predicted"] | self.closure_keys(sky)
                object_view = set()
                for d in self.visible[index][c]:
                    for obj in placed.get((index, d), ()):
                        object_view |= self.object_draw(obj)
                view = structure_view | object_view | fp | hud
                union_view |= view
                near_objects = set()
                for obj in placed.get((index, c), ()):
                    near_objects |= self.object_draw(obj)
                near = self.native(structure_view | near_objects | fp | hud)
                views.append({"structure": self.size(structure_view), "objects": self.size(object_view - structure_view),
                              "player": self.size((fp | hud) - structure_view - object_view), "total": self.size(view),
                              "native": self.size(self.native(view)), "native_near": self.size(near),
                              "native_structure": self.size(self.native(structure_view)),
                              "visible_clusters": len(self.visible[index][c])})
            totals = sorted(v["total"] for v in views) or [0]

            def pick(fraction):
                return totals[min(len(totals) - 1, int(fraction * len(totals)))]
            natives = sorted(v["native"] for v in views) or [0]
            worst = max(views, key=lambda v: v["total"]) if views else {}
            bsps.append({
                "bsp": xmap.tags[tag].name.split("\\")[-1], "clusters": len(clusters),
                "structure": self.size(structure), "structure_by_class": dict(self.by_class(structure)),
                "objects": self.size(objects - structure), "scripts": self.size(scripts - structure - objects),
                "part": self.size(whole),
                "view_median": pick(0.5), "view_p90": pick(0.9), "view_max": totals[-1], "view_worst": worst,
                "view_union": self.size(union_view),
                "native_median": natives[len(natives) // 2],
                "native_p90": natives[min(len(natives) - 1, int(0.9 * len(natives)))],
                "native_max": natives[-1], "native_union": self.size(self.native(union_view)),
                "near_median": sorted(v["native_near"] for v in views)[len(views) // 2] if views else 0,
                "near_max": max((v["native_near"] for v in views), default=0),
                "native_structure_median": sorted(v["native_structure"] for v in views)[len(views) // 2] if views else 0,
                "native_structure_max": max((v["native_structure"] for v in views), default=0),
                "view_structure_median": sorted(v["structure"] for v in views)[len(views) // 2] if views else 0,
                "view_objects_median": sorted(v["objects"] for v in views)[len(views) // 2] if views else 0,
            })
        report["bsps"] = bsps
        report["unlocated"] = self.unlocated
        return report


def kb(value) -> str:
    return f"{value / KB:,.0f}"


def summary(report) -> str:
    lines = [f"{report['map']}: {report['textures']} textures, {kb(report['bytes'])} KB converted; "
             + ", ".join(f"{k} {kb(v)}" for k, v in sorted(report["by_class"].items(), key=lambda x: -x[1])),
             f"  player: first person {kb(report['player']['first_person'])} KB, HUD {kb(report['player']['hud'])} KB "
             f"(together {kb(report['player']['first_person_and_hud'])}), the weapons' other "
             f"{kb(report['player']['weapons_other'])} KB; globals' closure {kb(report['globals'])} KB, ui\\ "
             f"{kb(report['ui'])} KB; {report['unlocated']} placements in no cluster",
             f"  not drawn natively {kb(report['not_drawn_natively'])} KB: "
             + ", ".join(f"{k} {kb(v)}" for k, v in report["not_drawn_by_role"].items() if v),
             f"  {'BSP':14} {'clus':>4} {'struct':>7} {'objects':>7} {'scripts':>7} {'part':>7} "
             f"{'view med':>8} {'p90':>6} {'max':>6} {'union':>6} {'native med':>10} {'p90':>6} {'max':>6} "
             f"{'near med':>8} {'max':>6} {'str med':>7} {'max':>6}"]
    for row in report["bsps"]:
        lines.append(f"  {row['bsp'][:14]:14} {row['clusters']:4} {kb(row['structure']):>7} {kb(row['objects']):>7} "
                     f"{kb(row['scripts']):>7} {kb(row['part']):>7} {kb(row['view_median']):>8} "
                     f"{kb(row['view_p90']):>6} {kb(row['view_max']):>6} {kb(row['view_union']):>6} "
                     f"{kb(row['native_median']):>10} {kb(row['native_p90']):>6} {kb(row['native_max']):>6} "
                     f"{kb(row['near_median']):>8} {kb(row['near_max']):>6} {kb(row['native_structure_median']):>7} "
                     f"{kb(row['native_structure_max']):>6}")
    return "\n".join(lines)


def run(options) -> int:
    pairs = options.paths
    if len(pairs) % 2:
        raise SystemExit("texture-measure: MAP CONTAINER pairs")
    reports = []
    for map_path, container_path in zip(pairs[::2], pairs[1::2]):
        report = TextureMission(Path(map_path), Path(container_path)).measure()
        print(summary(report), flush=True)
        reports.append(report)
    if options.json:
        Path(options.json).write_text(json.dumps(reports, indent=1, default=list))
    return 0

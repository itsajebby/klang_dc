"""The trim plug-in's checker: the trimmed tag data and BSPs (the TTAG
section) against the map's, through the schemas, by a walk of both side by
side that knows nothing of how the rebuild laid them out.

1. The trimmed tags are put back into the map as the loader would read them
   and walked (tag_walk.py): every block, data and name must lie inside the
   tag data or its BSP.
2. Every tag's root, and every block element and data under it, is compared
   with the original's, byte for byte, except:
   - the words that are pointers (the schemas', and the strays the rebuild
     took for pointers): there, what each points at must be the same (the
     same bytes at its target, or the same name);
   - the edits the chosen trims make, each allowed only where that trim
     makes it (a level-of-detail index, a geometry's emptied parts, an
     animation's size and flags, the script nodes' maximum, a BSP's size).
   A block that a trim emptied must be empty; any other count must match,
   but a model's geometries, to which the far trim adds (its first
   elements compared as any).
3. Each model part's vertex and index data (behind its buffer objects) must
   be the original's (a first-person part the fp-triangles trim simplified:
   its strip must name only its vertices and draw no more triangles, and
   each vertex must be one of the original part's), and each animation a trim replaced must decode back
   within the animations checker's limits (Xbox-compressed ones: the
   original's keyframes, exactly).
4. Each geometry the far trim added: every part a GEOM block of its own
   (check-geometry decodes it), its buffer objects in the tag header's
   tables (the game registers only those), and every permutation's levels
   naming a geometry the model has.
"""

import struct

from . import geometry, animation_codec, check_animations, container, mesh_simplify, tag_schema, tag_walk, xbox_animations
from .plugins import trim as plugin
from .tag_rebuild import Rebuild
from .xbox_map import XboxMap

COMPARE_TARGET_BYTES = 16


class Side:
    def __init__(self, xmap):
        self.xmap = xmap
        self.walk = tag_walk.walk(xmap)
        self.rebuild = Rebuild(xmap, self.walk)
        self.pointers = self.rebuild.pointers
        self.data = xmap.data

    def file_offset(self, region: int, offset: int) -> int:
        return self.walk.regions[region].file_offset + offset

    def word(self, region: int, offset: int) -> int:
        return struct.unpack_from("<I", self.data, self.file_offset(region, offset))[0]

    def target(self, region: int, offset: int):
        value = self.word(region, offset)
        target = self.walk.target_of(region, offset, value)
        return (target.index, value - target.base) if target else None


def rebuild_image(xmap, section) -> tuple:
    """the trimmed map as the loader reads it, and its tag cache base"""
    base, header_offset, header_size, tag_data, tag_data_size, bsp_count, table, chosen = \
        plugin.HEADER.unpack_from(section, 0)
    image = bytearray(xmap.data)
    image[:header_size] = section[header_offset:header_offset + header_size]
    image[0x18:0x1C] = bytes(4)
    image[xmap.tag_data_offset:xmap.tag_data_offset + xmap.tag_data_size] = bytes(xmap.tag_data_size)
    image[xmap.tag_data_offset:xmap.tag_data_offset + tag_data_size] = section[tag_data:tag_data + tag_data_size]
    for index in range(bsp_count):
        data_offset, size, bsp_base, file_offset = plugin.BSP.unpack_from(section, table + index * plugin.BSP.size)
        old = xmap.structure_bsps()[index]
        image[file_offset:file_offset + old.size] = bytes(old.size)
        image[file_offset:file_offset + size] = section[data_offset:data_offset + size]
    return bytes(image), base, chosen


class Comparison:
    def __init__(self, old: Side, new: Side, chosen: int, schema: dict):
        self.old, self.new, self.chosen, self.schema = old, new, chosen, schema
        self.definitions = schema["definitions"]
        self.failures = []
        self.allowed = {}
        self.compared = 0
        self.seen = set()
        self.stray = set(old.rebuild.stray)
        # (a buffer object is 12 bytes: what follows it is another one, which a trim may drop)
        self.buffer_objects = {(c.region, c.offset + i) for c in old.walk.claims if c.kind == "buffers"
                               for i in range(0, c.size, 12)}

        def field_offset(group, name):
            definition = self.definitions[schema["groups"][group]["definition"]]
            return next(f["offset"] for f in definition["fields"] if f["name"] == name)

        self.syntax_data_size = field_offset("scnr", "hs_syntax_data")
        self.detail_objects = field_offset("sbsp", "detail_object_data")

    def fail(self, message: str) -> None:
        if len(self.failures) < 40:
            self.failures.append(message)
        else:
            self.failures.append(None)

    def allow(self, why: str) -> None:
        self.allowed[why] = self.allowed.get(why, 0) + 1

    def trim(self, name: str) -> bool:
        return bool(self.chosen & plugin.TRIM_BITS[name])

    def edit_allowed(self, group: str, path: str, offset: int, tag: int = -1) -> str:
        """the trim that may change the word at offset of a structure"""
        if (self.trim("tier-models") and group == "mode" and path == "geometries[].parts[]" and
                offset in (plugin.PART_TRIANGLE_COUNT, plugin.PART_VERTEX_COUNT)):
            return "tier-models: a part's counts"
        if self.trim("geometry"):
            if group == "sbsp" and path == "lightmaps[].materials[]" and offset == geometry.MATERIAL_VERTICES:
                return "geometry: a material's vertex buffer marked"
            if group == "sbsp" and path == "lightmaps[].materials[]" and offset == geometry.MATERIAL_COMPRESSED_DATA:
                return "geometry: a material's compressed data's size, its block's"
            if group == "mode" and path == "geometries[].parts[]" and offset in (
                    geometry.PART_VERTEX_BUFFER, geometry.PART_TRIANGLE_BUFFER + geometry.TRIANGLE_BUFFER_COUNT):
                return "geometry: a part's vertex buffer marked, its device strip's count"
        if (self.trim("fp-triangles") and group == "mode" and path == "geometries[].parts[]" and
                offset in (plugin.PART_TRIANGLE_COUNT, plugin.PART_VERTEX_COUNT) and 0 <= tag and
                plugin.FIRST_PERSON.search(self.old.xmap.tags[tag].name)):
            return "fp-triangles: a part's counts"
        if self.trim("far") and group == "mode" and path == "":
            if 0x8 <= offset < 0x1C:
                return "far: a model's detail cutoffs"
            if offset == plugin.MODEL_GEOMETRIES:
                return "far: a model's geometries added"
        if self.trim("lod"):
            if group == "mode" and path == "regions[].permutations[]" and 0x40 <= offset < 0x4C:
                return "lod: geometry indices"
            if group == "mode" and path == "geometries[]" and offset in (0x24, 0x28):
                return "lod: emptied geometry"
        if group == "antr" and path == "animations[]":
            if offset == 0x38 and self.trim("animations"):
                return "animations: encoded flag"
            if offset == 0xA0 and (self.trim("animations") or self.trim("compressed-prefix")):
                return "animations: data size"
            if offset == 0x88 and self.trim("compressed-prefix"):
                return "compressed-prefix: offset"
        if group == "scnr" and path == "" and offset == self.syntax_data_size and self.trim("script-nodes"):
            return "script-nodes: size"
        if group == "scnr" and path == "structure_bsp_references[]" and offset == 4:
            return "BSP size"
        if group == "sbsp" and path == "" and offset == self.detail_objects and self.trim("detail-objects"):
            return "detail-objects: emptied"
        return ""

    def simplified_index_data(self, group, path, offset, tag, new_region, new_offset) -> bool:
        """a first-person part's triangle_buffer address, whose index data the
        fp-triangles trim replaced, the same as its buffer object's (the
        data itself is checked with the part's)"""
        if not (self.trim("fp-triangles") and group == "mode" and path == "geometries[].parts[]" and
                offset == plugin.PART_TRIANGLE_BUFFER_OBJECT - 4 and 0 <= tag and
                plugin.FIRST_PERSON.search(self.old.xmap.tags[tag].name)):
            return False
        address = self.new.word(new_region, new_offset + offset)
        buffer_object = self.new.target(new_region, new_offset + plugin.PART_TRIANGLE_BUFFER_OBJECT)
        return buffer_object is not None and address == self.new.word(buffer_object[0], buffer_object[1] + 4)

    def same_target(self, old_region, old_offset, new_region, new_offset) -> bool:
        a = self.old.target(old_region, old_offset)
        b = self.new.target(new_region, new_offset)
        if a is None or b is None:
            return a == b
        oa = self.old.file_offset(*a)
        ob = self.new.file_offset(*b)
        # (the words at the target that are pointers themselves are skipped:
        # a buffer object's Data, a BSP header's addresses)
        for offset in range(0, 12 if a in self.buffer_objects else COMPARE_TARGET_BYTES, 4):
            if (a[0], a[1] + offset) in self.old.pointers:
                continue
            if self.old.data[oa + offset:oa + offset + 4] != self.new.data[ob + offset:ob + offset + 4]:
                return a[1] + offset >= self.old.walk.regions[a[0]].size   # (past the region's end: nothing)
        return True

    def structure(self, name: str, old_region: int, old_offset: int, new_region: int, new_offset: int,
                  group: str, path: str, tag: int) -> None:
        key = (old_region, old_offset, name)
        if key in self.seen:
            return
        self.seen.add(key)
        definition = self.definitions[name]
        size = definition["size"]
        self.compared += 1
        old_at = self.old.file_offset(old_region, old_offset)
        new_at = self.new.file_offset(new_region, new_offset)
        for offset in range(0, size - size % 4, 4):
            a = self.old.data[old_at + offset:old_at + offset + 4]
            b = self.new.data[new_at + offset:new_at + offset + 4]
            if (old_region, old_offset + offset) in self.old.walk.pointers:
                continue        # a block's, data's or name's: its field is followed below
            if (old_region, old_offset + offset) in self.stray:
                if self.same_target(old_region, old_offset + offset, new_region, new_offset + offset):
                    pass
                elif self.simplified_index_data(group, path, offset, tag, new_region, new_offset):
                    self.allow("fp-triangles: a part's index data, as its buffer's")
                elif self.trim("geometry") and ((group == "mode" and path == "geometries[].parts[]") or
                                                (group == "sbsp" and path == "lightmaps[].materials[]")):
                    self.allow("geometry: a buffer's data is its block")
                else:
                    self.fail(f"{self.label(tag, group, path)}+{offset:#x}: points elsewhere")
                continue
            if a != b:
                why = self.edit_allowed(group, path, offset, tag)
                if why:
                    self.allow(why)
                else:
                    self.fail(f"{self.label(tag, group, path)}+{offset:#x}: {a.hex()} became {b.hex()}")
        for field in definition["fields"]:
            for index in range(field["count"]):
                at = field["offset"] + index * field["size"]
                label = f"{path}.{field['name']}" if path else field["name"]
                self.field(field, label, old_region, old_offset + at, new_region, new_offset + at, group, tag)

    def field(self, field, label, old_region, old_at, new_region, new_at, group, tag) -> None:
        kind = field["type"]
        if kind == "struct":
            self.structure(field["definition"], old_region, old_at, new_region, new_at, group, label, tag)
        elif kind == "block":
            old_count = struct.unpack_from("<i", self.old.data, self.old.file_offset(old_region, old_at))[0]
            new_count = struct.unpack_from("<i", self.new.data, self.new.file_offset(new_region, new_at))[0]
            if old_count <= 0 and new_count <= 0:
                return
            if new_count == 0 and self.emptied(group, label):
                self.allow(f"emptied {group} {label}")
                return
            if old_count < new_count and self.trim("far") and group == "mode" and label == "geometries":
                self.allow("far: geometries added")
            elif old_count != new_count:
                self.fail(f"{self.label(tag, group, label)}: {old_count} elements became {new_count}")
                return
            a = self.old.target(old_region, old_at + 4)
            b = self.new.target(new_region, new_at + 4)
            element = self.definitions[field["definition"]]["size"]
            for index in range(old_count):
                self.structure(field["definition"], a[0], a[1] + index * element, b[0], b[1] + index * element,
                               group, label + "[]", tag)
        elif kind == "data":
            old_size = struct.unpack_from("<i", self.old.data, self.old.file_offset(old_region, old_at))[0]
            new_size = struct.unpack_from("<i", self.new.data, self.new.file_offset(new_region, new_at))[0]
            if old_size <= 0 and new_size <= 0:
                return
            a = self.old.target(old_region, old_at + 12)
            b = self.new.target(new_region, new_at + 12)
            old_bytes = self.old.data[self.old.file_offset(*a):self.old.file_offset(*a) + old_size]
            new_bytes = self.new.data[self.new.file_offset(*b):self.new.file_offset(*b) + new_size]
            if old_bytes == new_bytes:
                return
            if group == "antr" and label == "animations[].data":
                self.allow("animations: data replaced (checked below)")
                self.replaced_animations.append((old_region, old_at - 0xA0, new_region, new_at - 0xA0))
                return
            if group == "sbsp" and label == "lightmaps[].materials[].compressed_vertex_data" and \
                    self.trim("geometry") and new_bytes[:4] == geometry.MAGIC:
                try:
                    header, _ = geometry.decode(new_bytes)
                    self.allow("geometry: a material's block (check-geometry checks it)")
                    return
                except ValueError:
                    pass
            if group == "scnr" and label == "hs_syntax_data" and self.trim("script-nodes"):
                if new_bytes[:32] == old_bytes[:32] and new_bytes[34:] == old_bytes[34:len(new_bytes)]:
                    self.allow("script-nodes: shortened")
                    return
            self.fail(f"{self.label(tag, group, label)}: {old_size} bytes differ ({new_size} now)")
        elif kind == "reference":
            if self.old.word(old_region, old_at + 4):
                if not self.same_target(old_region, old_at + 4, new_region, new_at + 4):
                    self.fail(f"{self.label(tag, group, label)}: its name differs")

    def emptied(self, group: str, label: str) -> bool:
        return ((self.trim("lod") and group == "mode" and label == "geometries[].parts") or
                (self.trim("detail-objects") and group == "sbsp" and label == "detail_object_data"))

    def label(self, tag: int, group: str, path: str) -> str:
        name = self.old.xmap.tags[tag].name if 0 <= tag < len(self.old.xmap.tags) else ""
        return f"{group} {name.split(chr(92))[-1]} {path}"


def check(options) -> int:
    xmap = XboxMap(options.source)
    found = container.read(options.container.read_bytes())
    if found.tag_checksum != xmap.tag_checksum:
        print("the container was made from another map")
        return 1
    section = found.sections.get(plugin.Trim.section_id)
    if section is None:
        print("no trimmed tags section")
        return 1
    image, base, chosen = rebuild_image(xmap, section.payload)
    return compare(xmap, image, base, chosen, options.container)


def check_relinked(options) -> int:
    """a map relink_map.py relinked against the map it was unpacked as
    (nothing trimmed: every structure the same but for its pointers'
    values)"""
    xmap = XboxMap(options.source)
    relinked = XboxMap(options.relinked)
    if xmap.relinked or not relinked.relinked:
        print("check-relink takes the map unrelinked, then relinked")
        return 1
    if relinked.tag_checksum != xmap.tag_checksum or relinked.file_length != xmap.file_length:
        print("the relinked map was made from another map")
        return 1
    image = bytearray(relinked.data)
    image[0x18:0x1C] = bytes(4)
    return compare(xmap, bytes(image), relinked.tag_base, 0, options.relinked)


def simplified_part(xmap, new_map, image: bytes, p_old: int, p_new: int, counts: list) -> str:
    """what is wrong with a part the fp-triangles trim simplified, or "": its
    strip names only its vertices, draws no more triangles than it did, and
    each vertex is one of the original part's, byte for byte"""
    def buffers(xbox, data, part, triangle_count, vertex_count):
        out = []
        for field, size in ((plugin.PART_TRIANGLE_BUFFER_OBJECT, (triangle_count + 2) * 2),
                            (plugin.PART_VERTEX_BUFFER_OBJECT, vertex_count * mesh_simplify.VERTEX_SIZE)):
            buffer_object = struct.unpack_from("<I", data, part + field)[0]
            address = struct.unpack_from("<I", data, xbox.offset(buffer_object) + 4)[0]
            if not xbox.contains(address, size):
                return None
            out.append(data[xbox.offset(address):xbox.offset(address) + size])
        return out

    (old_triangles, old_vertices), (new_triangles, new_vertices) = counts
    old = buffers(xmap, xmap.data, p_old, old_triangles, old_vertices)
    new = buffers(new_map, image, p_new, new_triangles, new_vertices)
    if old is None or new is None:
        return "has buffers outside the tag data"
    old_strip = struct.unpack(f"<{old_triangles + 2}H", old[0])
    new_strip = struct.unpack(f"<{new_triangles + 2}H", new[0])
    if max(new_strip) >= new_vertices:
        return "names a vertex past its buffer"
    if len(mesh_simplify.strip_triangles(new_strip)) > len(mesh_simplify.strip_triangles(old_strip)):
        return "draws more triangles"
    size = mesh_simplify.VERTEX_SIZE
    originals = {old[1][i * size:(i + 1) * size] for i in range(old_vertices)}
    if any(new[1][i * size:(i + 1) * size] not in originals for i in range(new_vertices)):
        return "has a vertex the original hasn't"
    return ""


def compare(xmap, image: bytes, base: int, chosen: int, label) -> int:
    """the map's tags against image's (the map trimmed or relinked, its tag
    data linked at base), through the schemas"""
    new_map = XboxMap(xmap.path, image, tag_base=base)
    old, new = Side(xmap), Side(new_map)
    failures = []
    if new.walk.problems != [p for p in old.walk.problems]:
        failures += [f"walk: {p}" for p in new.walk.problems if p not in old.walk.problems]

    schema = tag_schema.load()
    comparison = Comparison(old, new, chosen, schema)
    comparison.replaced_animations = []
    if len(xmap.tags) != len(new_map.tags):
        failures.append(f"{len(xmap.tags)} tags became {len(new_map.tags)}")
    bsp_tags = {}
    for index, instance in enumerate(xmap.tags):
        group = tag_walk.group_name(instance.group)
        entry = schema["groups"].get(group)
        new_instance = new_map.tags[index]
        if instance.name != new_instance.name or instance.group != new_instance.group:
            failures.append(f"tag {index}: its name or group differs")
            continue
        if group == "sbsp" or instance.offset < 0 or not entry or not entry["definition"]:
            continue
        comparison.structure(entry["definition"], 0, instance.address - old.walk.regions[0].base, 0,
                             new_instance.address - new.walk.regions[0].base, group, "", index)
    sbsp = schema["groups"]["sbsp"]["definition"]
    for old_region, new_region in zip(old.walk.regions[1:], new.walk.regions[1:]):
        a = old.word(old_region.index, 0) - old_region.base
        b = new.word(new_region.index, 0) - new_region.base
        comparison.structure(sbsp, old_region.index, a, new_region.index, b, "sbsp", "", -1)

    # the parts' vertex and index data
    old_ranges = tag_walk.buffer_ranges(old.walk, old.rebuild.gaps)
    parts_checked = simplified = 0
    for old_tag, new_tag in zip(xmap.tags_of("mode"), new_map.tags_of("mode")):
        for g_old, g_new in zip(xmap.block(old_tag.offset + plugin.MODEL_GEOMETRIES, plugin.GEOMETRY_SIZE),
                                new_map.block(new_tag.offset + plugin.MODEL_GEOMETRIES, plugin.GEOMETRY_SIZE)):
            new_parts = new_map.block(g_new + plugin.GEOMETRY_PARTS, plugin.PART_SIZE)
            for p_old, p_new in zip(xmap.block(g_old + plugin.GEOMETRY_PARTS, plugin.PART_SIZE), new_parts):
                counts = [(struct.unpack_from("<i", data, part + plugin.PART_TRIANGLE_COUNT)[0],
                           struct.unpack_from("<i", data, part + plugin.PART_VERTEX_COUNT)[0])
                          for data, part in ((xmap.data, p_old), (image, p_new))]
                if chosen & plugin.TRIM_BITS["geometry"] and \
                        struct.unpack_from("<H", image, p_new + geometry.PART_VERTEX_BUFFER + 2)[0] == geometry.MARK_GEOM:
                    # (a part's block: check-geometry decodes it against the Xbox's)
                    new_object = struct.unpack_from("<I", image, p_new + plugin.PART_VERTEX_BUFFER_OBJECT)[0]
                    new_data = struct.unpack_from("<I", image, new_map.offset(new_object) + 4)[0]
                    if image[new_map.offset(new_data):new_map.offset(new_data) + 4] != geometry.MAGIC:
                        failures.append(f"{old_tag.name}: a marked part's buffer is no block")
                    parts_checked += 1
                    continue
                if counts[0] != counts[1] and chosen & plugin.TRIM_BITS["fp-triangles"] and \
                        plugin.FIRST_PERSON.search(old_tag.name):
                    problem = simplified_part(xmap, new_map, image, p_old, p_new, counts)
                    if problem:
                        failures.append(f"{old_tag.name}: a simplified part {problem}")
                    simplified += 1
                    continue
                for field in (plugin.PART_VERTEX_BUFFER_OBJECT, plugin.PART_TRIANGLE_BUFFER_OBJECT):
                    old_object = struct.unpack_from("<I", xmap.data, p_old + field)[0]
                    new_object = struct.unpack_from("<I", image, p_new + field)[0]
                    old_data = struct.unpack_from("<I", xmap.data, xmap.offset(old_object) + 4)[0]
                    new_data = struct.unpack_from("<I", image, new_map.offset(new_object) + 4)[0]
                    span = old_ranges.get((0, old_data - xmap.tag_base))
                    if not span:
                        continue
                    length = span[1] - span[0]
                    if xmap.data[xmap.offset(old_data):xmap.offset(old_data) + length] != \
                            image[new_map.offset(new_data):new_map.offset(new_data) + length]:
                        failures.append(f"{old_tag.name}: a part's buffer data differs")
                    parts_checked += 1

    # the geometries the far trim added
    added = 0
    header = new_map.tag_data_offset
    tables = [(struct.unpack_from("<I", image, header + field)[0],
               struct.unpack_from("<i", image, header + count)[0] * plugin.BUFFER_SIZE)
              for field, count in ((plugin.TAG_HEADER_VERTEX_BUFFERS, plugin.TAG_HEADER_VERTEX_COUNT),
                                   (plugin.TAG_HEADER_INDEX_BUFFERS, plugin.TAG_HEADER_INDEX_COUNT))]
    for old_tag, new_tag in zip(xmap.tags_of("mode"), new_map.tags_of("mode")):
        old_count = len(xmap.block(old_tag.offset + plugin.MODEL_GEOMETRIES, plugin.GEOMETRY_SIZE))
        geometries = new_map.block(new_tag.offset + plugin.MODEL_GEOMETRIES, plugin.GEOMETRY_SIZE)
        for region in new_map.block(new_tag.offset + plugin.MODEL_REGIONS, plugin.REGION_SIZE):
            for permutation in new_map.block(region + plugin.REGION_PERMUTATIONS, plugin.PERMUTATION_SIZE):
                levels = struct.unpack_from("<5h", image, permutation + plugin.PERMUTATION_GEOMETRY_INDICES)
                if any(level >= len(geometries) for level in levels):
                    failures.append(f"{old_tag.name}: a level names geometry {max(levels)} of {len(geometries)}")
        for g_new in geometries[old_count:]:
            parts = new_map.block(g_new + plugin.GEOMETRY_PARTS, plugin.PART_SIZE)
            if not parts:
                failures.append(f"{old_tag.name}: an added geometry has no parts")
            for p_new in parts:
                if struct.unpack_from("<H", image, p_new + geometry.PART_VERTEX_BUFFER + 2)[0] != geometry.MARK_GEOM:
                    failures.append(f"{old_tag.name}: an added part is not marked")
                    continue
                for field, (table, size) in zip((plugin.PART_VERTEX_BUFFER_OBJECT, plugin.PART_TRIANGLE_BUFFER_OBJECT),
                                                tables):
                    new_object = struct.unpack_from("<I", image, p_new + field)[0]
                    new_data = struct.unpack_from("<I", image, new_map.offset(new_object) + 4)[0]
                    if not table <= new_object < table + size:
                        failures.append(f"{old_tag.name}: an added part's buffer object is in no table")
                    if image[new_map.offset(new_data):new_map.offset(new_data) + 4] != geometry.MAGIC:
                        failures.append(f"{old_tag.name}: an added part's buffer is no block")
                added += 1

    # the replaced animations
    animations_checked = 0
    old_animations = {a.offset: a for a in xbox_animations.animations_of(xmap)}
    new_animations = {a.offset: a for a in xbox_animations.animations_of(new_map)}
    for old_region, old_element, new_region, new_element in comparison.replaced_animations:
        a = old_animations.get(old.file_offset(old_region, old_element))
        b = new_animations.get(new.file_offset(new_region, new_element))
        if a is None or b is None:
            failures.append("a replaced animation can't be found")
            continue
        blob = image[b.data_offset:b.data_offset + b.data_size]
        if a.compressed:
            if blob != xmap.data[a.data_offset + a.compressed_data_offset:a.data_offset + a.data_size]:
                failures.append(f"{a.tag_name} {a.name}: its keyframes differ")
        else:
            decoder = animation_codec.Decoder(blob)
            for frame in range(a.frame_count):
                errors = check_animations.frame_errors(xbox_animations.frame_bytes(xmap, a, frame),
                                                       decoder.frame_bytes(frame), a.channels)
                if errors[0] > check_animations.ROTATION_LIMIT_DEGREES or \
                        errors[1] > check_animations.TRANSLATION_LIMIT:
                    failures.append(f"{a.tag_name} {a.name}: frame {frame} decodes outside the limits")
                    break
        animations_checked += 1

    failures += [f for f in comparison.failures if f]
    extra = sum(1 for f in comparison.failures if f is None)
    names = [name for name, bit in plugin.TRIM_BITS.items() if chosen & bit]
    print(f"{label}: trims {', '.join(names) or 'none'}; tag data {xmap.tag_data_size:,} -> "
          f"{len(new_map.data) and struct.unpack_from('<i', image, 0x14)[0]:,} bytes, linked at {base:#x}")
    print(f"compared {comparison.compared:,} structures, {parts_checked} part buffers, "
          f"{simplified} simplified parts, {added} added parts, {animations_checked} replaced animations")
    for why, count in sorted(comparison.allowed.items()):
        print(f"  allowed: {why} x{count}")
    for failure in failures[:30]:
        print(f"  FAIL {failure}")
    total = len(failures) + extra
    print(f"{total} failures")
    return 1 if total else 0

"""Every byte and every pointer of a map's tag data and structure BSPs,
found by walking each tag through OpenCE's schemas (tag_schema.py).

A walk gives:
- claims: what each range of bytes is. A tag's root, a block's elements or
  a data's bytes, each labelled by its group and its path from the root
  ("antr animations[].data"), and the header, the tag table, the names,
  and the vertex and index buffers' objects. What's left is unclaimed: the
  vertex and index data that the buffers point at, and the blocks the game
  never reads, which the schemas leave out (tag_schema_scenario.c: the
  editor's data, the scenario's comments and child scenarios, ...).
- pointers: where each pointer is. The schemas name every block's and
  data's address, and the walk adds the header's, the tag table's and the
  buffers'. Pointers inside fields the schemas don't list (a model part's
  vertex_buffer, a block the game never reads) are found by value: an
  aligned word inside the tag data's range or a BSP's. Those are listed apart (value_pointers), so a plug-in
  can tell a pointer the schema vouches for from one only guessed.
- file data: the bitmaps' pixels and sounds' samples, which are in the map
  file, not the tag data (they stream).
- references: every tag reference and tag index field, with the datum it
  holds (NONE for an empty one), so a plug-in can follow what a tag needs.

A region is the tag data or one BSP. Offsets are from the region's start.
"""

import struct
from collections import defaultdict
from dataclasses import dataclass, field

from . import tag_schema
from .xbox_map import group_name

TAG_HEADER = struct.Struct("<IiIiiIiII")          # cache_file_tag_header, 0x24
BSP_HEADER = struct.Struct("<IiIiII")             # cache_file_structure_bsp_header, 0x18
BUFFER_SIZE = 12                                  # a D3D buffer object: Common, Data, Lock
TAG_INSTANCE_SIZE = 0x20
TAG_DATA_SIZE = 20


@dataclass
class Region:
    index: int
    name: str             # "tags" or "bsp N"
    base: int             # the address it is linked to
    file_offset: int
    size: int

    def contains(self, address: int, size: int = 1) -> bool:
        return self.base <= address and address + size <= self.base + self.size


@dataclass
class Claim:
    region: int
    offset: int
    size: int
    group: str            # the tag's group, or "" for the header's own
    label: str            # what it is
    tag: int = -1         # the tag's index, if it is a tag's
    element_size: int = 0
    kind: str = ""        # root, block, data, names, header, table, buffers
    pointer: tuple = None  # (region, offset) of the pointer to it, for a block's or data's


@dataclass
class Walk:
    regions: list
    claims: list = field(default_factory=list)
    pointers: set = field(default_factory=set)         # (region, offset): the schema's
    value_pointers: set = field(default_factory=set)   # (region, offset): by value only
    file_data: list = field(default_factory=list)      # (group, label, size, tag)
    buffers: list = field(default_factory=list)        # (region, data offset, kind)
    problems: list = field(default_factory=list)
    data: bytes = b""                                   # the map file's bytes
    targets: dict = field(default_factory=dict)         # (region, offset) -> the region a pointer is into
    references: list = field(default_factory=list)      # (tag, label, datum, region, offset): every tag reference

    def region_of(self, address: int, size: int = 1, prefer: int = 0):
        """the region a pointer in region prefer points into: its own, or the
        tag data. (Every BSP is linked to the top of the tag cache, so their
        ranges overlap: only the scenario's references point into one, and
        say which: target_of.)"""
        for index in (prefer, 0):
            if self.regions[index].contains(address, size):
                return self.regions[index]
        return None

    def target_of(self, region: int, offset: int, value: int):
        index = self.targets.get((region, offset))
        if index is not None:
            return self.regions[index] if self.regions[index].contains(value) else None
        return self.region_of(value, 1, region)


def walk(xmap, schema: dict | None = None, bsps: bool = True) -> Walk:
    schema = schema or tag_schema.load()
    definitions = schema["definitions"]
    data = xmap.data
    regions = [Region(0, "tags", xmap.tag_base, xmap.tag_data_offset, xmap.tag_data_size)]
    if bsps:
        for index, bsp in enumerate(xmap.structure_bsps()):
            regions.append(Region(index + 1, f"bsp {index}", bsp.address, bsp.file_offset, bsp.size))
    result = Walk(regions, data=data)
    claims, pointers = result.claims, result.pointers

    def word(region: Region, offset: int) -> int:
        return struct.unpack_from("<I", data, region.file_offset + offset)[0]

    def pointer_to(region: Region, offset: int, target_size: int, label: str):
        """the region and offset a pointer at region+offset points to, and
        the pointer recorded; None if it points nowhere in the map"""
        address = word(region, offset)
        target = result.region_of(address, max(target_size, 1), region.index)
        if target is None:
            result.problems.append(f"{region.name}+{offset:#x} {label}: {address:#010x} is outside the map")
            return None
        pointers.add((region.index, offset))
        return target, address - target.base

    def string_claim(region: Region, offset: int, group: str, label: str, tag: int):
        target = pointer_to(region, offset, 1, label)
        if target:
            target_region, at = target
            start = target_region.file_offset + at
            end = data.index(b"\0", start)
            claims.append(Claim(target_region.index, at, end - start + 1, group, "names", tag, kind="names",
                                pointer=(region.index, offset)))

    def walk_definition(region: Region, name: str, offset: int, group: str, path: str, tag: int, depth: int = 0):
        if depth > 32:
            result.problems.append(f"{path}: too deep")
            return
        definition = definitions[name]
        for f in definition["fields"]:
            kind = f["type"]
            for index in range(f["count"]):
                at = offset + f["offset"] + index * f["size"]
                label = f"{path}.{f['name']}" if path else f["name"]
                if kind == "block":
                    count = struct.unpack_from("<i", data, region.file_offset + at)[0]
                    if count <= 0:
                        continue
                    element = definitions[f["definition"]]
                    target = pointer_to(region, at + 4, count * element["size"], label)
                    if not target:
                        continue
                    target_region, start = target
                    claims.append(Claim(target_region.index, start, count * element["size"], group, label + "[]",
                                        tag, element["size"], "block", (region.index, at + 4)))
                    for element_index in range(count):
                        walk_definition(target_region, f["definition"], start + element_index * element["size"],
                                        group, label + "[]", tag, depth + 1)
                elif kind == "data":
                    size = struct.unpack_from("<i", data, region.file_offset + at)[0]
                    if size <= 0:
                        continue
                    target = pointer_to(region, at + 12, size, label)
                    if target:
                        claims.append(Claim(target[0].index, target[1], size, group, label, tag, kind="data",
                                            pointer=(region.index, at + 12)))
                elif kind == "file_data":
                    size = struct.unpack_from("<i", data, region.file_offset + at)[0]
                    if size > 0:
                        result.file_data.append((group, label, size, tag))
                elif kind == "reference":
                    if word(region, at + 4):
                        string_claim(region, at + 4, group, label, tag)
                    result.references.append((tag, label, word(region, at + 12), region.index, at))
                elif kind == "tag_index":
                    result.references.append((tag, label, word(region, at), region.index, at))
                elif kind == "struct":
                    walk_definition(region, f["definition"], at, group, label, tag, depth + 1)

    tags = regions[0]
    header = TAG_HEADER.unpack_from(data, tags.file_offset)
    instances, _, _, tag_count, vertex_count, vertex_buffers, index_count, index_buffers, _ = header
    claims.append(Claim(0, 0, TAG_HEADER.size, "", "header", kind="header"))
    for offset in (0, 0x14, 0x1C):
        if word(tags, offset):
            pointers.add((0, offset))

    def buffer_objects(region: Region, address: int, count: int, kind: str):
        if count <= 0:
            return
        start = address - region.base
        claims.append(Claim(region.index, start, count * BUFFER_SIZE, "", f"{kind} buffer objects", kind="buffers"))
        for index in range(count):
            target = pointer_to(region, start + index * BUFFER_SIZE + 4, 1, kind)
            if target:
                result.buffers.append((target[0].index, target[1], kind))

    buffer_objects(tags, vertex_buffers, vertex_count, "vertex")
    buffer_objects(tags, index_buffers, index_count, "index")
    table = instances - tags.base
    claims.append(Claim(0, table, tag_count * TAG_INSTANCE_SIZE, "", "tag table", kind="table"))
    for index, instance in enumerate(xmap.tags):
        entry = table + index * TAG_INSTANCE_SIZE
        group = group_name(instance.group)
        if word(tags, entry + 0x10):
            string_claim(tags, entry + 0x10, group, "tag name", index)
        entry_schema = schema["groups"].get(group)
        if group == "sbsp":
            continue   # walked in its BSP, below (its table entry's address is the BSP's)
        if instance.offset < 0:
            continue
        pointers.add((0, entry + 0x14))
        if not entry_schema or not entry_schema["definition"]:
            result.problems.append(f"tag {index} {instance.name}: group {group!r} has no schema")
            continue
        root = definitions[entry_schema["definition"]]
        claims.append(Claim(0, instance.address - tags.base, root["size"], group, "root", index, kind="root",
                            pointer=(0, entry + 0x14)))
        walk_definition(tags, entry_schema["definition"], instance.address - tags.base, group, "", index)

    if bsps:
        bsp_tags = {}
        scenario = xmap.tags[xmap.scenario_index & 0xFFFF]
        for index, offset in enumerate(xmap.block(scenario.offset + 0x5A4, 0x20)):
            bsp_tags[index] = struct.unpack_from("<i", data, offset + 0x1C)[0] & 0xFFFF
            # (the reference's address is where its BSP is loaded: a pointer into that BSP)
            if index + 1 < len(regions):
                reference = offset - tags.file_offset + 8
                result.targets[(0, reference)] = index + 1
                pointers.add((0, reference))
        sbsp = definitions[schema["groups"]["sbsp"]["definition"]]
        for region in regions[1:]:
            base_address, vertex_count, vertex_buffers, light_count, light_buffers, _ = BSP_HEADER.unpack_from(
                data, region.file_offset)
            claims.append(Claim(region.index, 0, BSP_HEADER.size, "", "bsp header", kind="header"))
            for offset in (0, 8, 16):
                if word(region, offset):
                    pointers.add((region.index, offset))
            buffer_objects(region, vertex_buffers, vertex_count, "bsp vertex")
            buffer_objects(region, light_buffers, light_count, "bsp lightmap vertex")
            tag = bsp_tags.get(region.index - 1, -1)
            claims.append(Claim(region.index, base_address - region.base, sbsp["size"], "sbsp", "root", tag,
                                kind="root", pointer=(region.index, 0)))
            walk_definition(region, schema["groups"]["sbsp"]["definition"], base_address - region.base, "sbsp", "",
                            tag)

    # pointers by value: aligned words inside a region's range, where the
    # schema has none
    for region in regions:
        view = memoryview(data)[region.file_offset:region.file_offset + region.size - region.size % 4].cast("I")
        ranges = [(r.base, r.base + r.size) for r in {region.index: region, 0: regions[0]}.values()]
        for index, value in enumerate(view):
            for first, end in ranges:
                if first <= value < end:
                    if (region.index, index * 4) not in pointers:
                        result.value_pointers.add((region.index, index * 4))
                    break
    return result


def coverage(result: Walk) -> dict:
    """per region: claimed bytes (overlaps counted once), the buffers'
    data, and the rest; and the unclaimed ranges"""
    out = {}
    for region in result.regions:
        intervals = sorted((c.offset, c.offset + c.size) for c in result.claims if c.region == region.index)
        merged = []
        for start, end in intervals:
            if merged and start <= merged[-1][1]:
                merged[-1][1] = max(merged[-1][1], end)
            else:
                merged.append([start, end])
        claimed = sum(end - start for start, end in merged)
        gaps = []
        position = 0
        for start, end in merged:
            if start > position:
                gaps.append((position, start))
            position = max(position, end)
        if position < region.size:
            gaps.append((position, region.size))
        out[region.index] = {"claimed": claimed, "merged": merged, "gaps": gaps}
    return out


def classify_gaps(result: Walk, cover: dict) -> dict:
    """each unclaimed range: buffer data (a buffer's Data points into it),
    padding (zeros, under 32 bytes), or unread (what the schemas leave out:
    a block the game never reads, small or large). Returns
    {region: [(start, end, kind)]}"""
    starts = defaultdict(list)
    for region, offset, kind in result.buffers:
        starts[region].append((offset, kind))
    out = {}
    for region, entry in cover.items():
        buffer_starts = sorted(starts[region])
        rows = []
        for start, end in entry["gaps"]:
            inside = [kind for offset, kind in buffer_starts if start <= offset < end]
            if inside:
                rows.append((start, end, "index data" if all("index" in k for k in inside) else
                             ("lightmap vertex data" if all("lightmap" in k for k in inside) else "vertex data")))
            elif end - start < 32 and not any(result.data[result.regions[region].file_offset + start:
                                                              result.regions[region].file_offset + end]):
                rows.append((start, end, "padding"))
            else:
                rows.append((start, end, "unread"))
        out[region] = rows
    return out


def buffer_ranges(walk, gaps) -> dict:
    """{(region, buffer object offset): (start, end)}: the bytes each buffer's
    Data points at, to the next buffer's data or the end of the gap"""
    out = {}
    data_starts = defaultdict(list)
    for region, offset, kind in walk.buffers:
        data_starts[region].append(offset)
    for region in data_starts:
        data_starts[region].sort()
    by_data = {}
    for region, rows in gaps.items():
        starts = data_starts.get(region, [])
        for start, end, kind in rows:
            inside = [s for s in starts if start <= s < end]
            for index, s in enumerate(inside):
                by_data[(region, s)] = (s, inside[index + 1] if index + 1 < len(inside) else end)
    return by_data

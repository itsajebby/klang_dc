"""TTAG: the tag data and structure BSPs with what the Dreamcast build
doesn't read taken out, every pointer fixed (tag_rebuild.py), linked to the
Dreamcast's tag cache when they fit it.

Each trim is a candidate the report measures whether or not it is chosen:

- compressed-prefix (on): an Xbox-compressed animation keeps its
  uncompressed frames before its keyframes (compressed_data_offset), which
  the game never reads while compression is on
  (hs_model_animation_compression_enabled, TRUE, and nothing on the
  Dreamcast turns it off). Lossless. None in a multiplayer map.
- lod=N (off): every region permutation draws its level-N geometry at the
  levels above N (0 super low to 4 super high), and the geometries no
  level draws any more lose their parts, their vertex and index buffers
  and the buffers' data. What the game draws up close is level N's.
- script-nodes=N (off): the scenario's script nodes are a data array of
  19,001 (380 KB) whatever the scenario uses; a multiplayer scenario uses
  none. This keeps the used ones and N free for the console's expressions.
  The game takes an array of any count up to that, its maximum count the
  nodes its size holds (hs.c's port: hunk, hs_scenario_syntax_data_valid).
  Console expressions take nodes that aren't given back: N bounds how many
  a map's game can compile.
- detail-objects (off): the BSPs' detail objects (grass and the like): up
  to 1.2 MB a campaign BSP, a few bytes a multiplayer one.
- animations (off): each animation the animations plug-in encodes gets its
  blob in place of its frame data, and dc_animations.h's flag. The game
  reads them through animation_get_frame_data (the
  model_animation_definitions.c's port: hunk, dc_animations.c).
- fp-triangles=RATIO (off): the first-person models' parts (the weapons'
  and arms', under an fp folder: they have one level of detail, so lod
  leaves them) simplified to RATIO of their triangles by quadric edge
  collapse and stripped again (mesh_simplify.py): each part's vertex and
  index data replaced by the vertices it keeps (the original's bytes) and
  the new strip, and its triangle and vertex counts set. A part stops short
  of RATIO where a collapse would move it more than --trim-fp-max-error of
  the size of its piece (mesh_simplify.py). Nothing in the game changes:
  a part is drawn from its buffers.
- tier-effects (a tier's, tiers.py's EFFECTS): particle_counts, each
  effect's particle blocks make that share of their counts (the block's
  count bounds scaled; at least one where the Xbox made one, so every
  flash, impact and puff keeps a particle; the counts are drawn with the
  game's local random, which no gameplay reads); reflections baked or
  off, each environment shader's reflection brightness 0, which the
  structure's reflection pass reads as none to draw (dc_xbox_native.c: the
  cube map's tint added over the material), and, baked, the tint the pass
  would have added written into the shader's reflection padding for the
  bitmaps plug-in to bake into its base map (reflection_bake.py). What is
  drawn changes, nothing else.
- far (off; tier B, tiers.py): --trim-far, lod 1's levels with each
  model's far geometry (its super low welded and collapsed to 20% at 5% of
  the part's size) as a new geometry, its level 0, and the model's level 1
  cutoff at 40 pixels; --trim-fp-quarter, each first-person model's second
  geometry (25% at 3%) as its level 0, drawn in views under 360 pixels
  high. A new geometry is new bytes in the rebuild (tag_rebuild.py's
  insert): its element after the model's geometries, its parts, a vertex
  and an index buffer object a part at the end of the tag header's tables,
  and a GEOM block a part (the geometry trim makes it). The game chooses
  them by its own level of detail (models.c); first_person_weapons.c passes
  the view's height.
- glow-bake (phase N69): --trim-glow-invisible (the multiplayer scenes'
  default since 2026-11-05, the project plan D53), each additive
  transparent piece of the structure whose shader adds black at every texel
  (the light emitters for the lightmaps) marked left out (bit 29), the same
  picture; --trim-glow-bake, each additive transparent
  piece of the structure that lies on a wall and does not move baked into
  the wall's lightmap (pixel patches, over the reflection bake's), and its
  surfaces' references in the subclusters marked baked (bit 30: the game
  skips them as no surface; glow_bake.py). What is drawn changes.
- fold-fixtures (phase FS; off): --trim-fold-fixtures, after the lightmap
  atlas, each light fixture nothing in the game can find (no script name, no
  device group) whose parts are environment or transparent shaders drawn as
  structure: its lamp lit by the lightmap of the wall it hangs on (cut tier
  2), its cone a transparent piece, its placement marked; the game leaves a
  marked fixture out of the rendered objects (fixtures_fold.py)
- static-sway (phase AS; off): --trim-static-sway, each scenery that sways by the animation scenery_new starts by itself
  (a graph with animations: trees, plants) loses its animation graph reference, so the game's resting skip takes it, and
  its model becomes one node where nothing else uses the nodes (no collision geometry past the first node, no marker);
  its vertices all on node 0, in the pose they are in (static_sway.py; cut tier 2, the user's call of 2026-11-18)
- lightmap-atlas (on, 512, since 2026-11-09; phase N70): --lightmap-atlas
  SIZE (0 off), before every other trim, each BSP's lightmap pages packed
  into atlases of at most SIZE a side and each shader's materials on one
  atlas merged into one
  (lightmap_atlas.py), after the lightmaps' bakes, which then add nothing
  more: the map the other trims read is an ordinary one with fewer pages
  and materials. The same places sampled; a VQ atlas's pages share one
  codebook (each at the 30 dB floor): cut tier 2. --lightmap-atlas exact
  (phase N81; the multiplayer conversion's default since 2026-11-10, in
  bench.py's multiplayer trim arguments, the project plan D88): every atlas 16-bit, at most 512 a side; the pages'
  texels exact (tier 1) where, the BSP's lightmaps grown by no more than
  --lightmap-atlas-allowance KB against the VQ atlas, they merge as far as
  halved pages would; else the pages halved, each 2x2's mean (tier 2),
  within the allowance; else the VQ atlas.

The section is laid out as TAGS is (FORMAT.md), with a trims word in its
header's last field. --trim-write-map also writes the result as an
unpacked map the game's loader reads as it is (the same length, its tag
data and BSPs shorter in place).
"""

import argparse
import re
import struct
from pathlib import Path

from .. import fp_dark, fp_pose, fp_unseen, geometry, glow_bake, materials, mesh_simplify, reflection_bake, tag_walk, tiers, xbox_animations
from ..container import align, pad
from ..registry import Plugin, Result, register
from ..tag_rebuild import Rebuild
from .. import xbox_map
from ..xbox_map import HEADER_SIZE, XBOX_TAG_CACHE, capacity_value, group_name
from . import animations as animations_plugin

def _atlas_size(text):
    """--lightmap-atlas's SIZE: a side, or exact (phase N81)"""
    return text if text == "exact" else int(text)


HEADER = struct.Struct("<8I")
BSP = struct.Struct("<4I")
XBOX_TAG_CACHE_SIZE = 0x1600000
TRIM_BITS = {"compressed-prefix": 1, "lod": 2, "script-nodes": 4, "detail-objects": 8, "animations": 16,
             "fp-triangles": 32, "geometry": 64, "tier-models": 128, "tier-effects": 256, "far": 512,
             "glow-bake": 1024, "lightmap-atlas": 2048}

# struct model and its blocks (model_definitions.h, tag_schema_models.c)
MODEL_REGIONS, MODEL_GEOMETRIES = 0xC4, 0xD0
REGION_SIZE, REGION_PERMUTATIONS = 0x4C, 0x40
PERMUTATION_SIZE, PERMUTATION_GEOMETRY_INDICES = 0x58, 0x40
GEOMETRY_SIZE, GEOMETRY_PARTS = 0x30, 0x24
PART_SIZE, PART_TRIANGLE_BUFFER_OBJECT, PART_VERTEX_BUFFER_OBJECT = 0x68, 0x50, 0x64
# (struct model_geometry_part: its triangle_buffer's count, its strip's
# indices less 2, and its vertex_buffer's)
PART_TRIANGLE_COUNT, PART_VERTEX_COUNT = 0x48, 0x58
# (its previous_part_index and next_part_index, chars: the transparent parts' drawing order, models.c)
PART_LINKS = 0x06
# struct effect_definition's events, struct effect_event_definition's
# particles, and struct effect_particles_definition's count bounds
# (effects.c, effect_definitions.h)
EFFECT_EVENTS, EVENT_SIZE, EVENT_PARTICLES = 0x34, 0x44, 0x38
PARTICLES_SIZE, PARTICLES_COUNT_BOUNDS = 0xE8, 0x6C
# struct shader_environment's reflection brightness, perpendicular and
# parallel (geometry.py reads them too)
ENVIRONMENT_REFLECTION_BRIGHTNESS = 0x2F4
# the first-person models: weapons\*\fp\fp, characters\cyborg\fp\fp
FIRST_PERSON = re.compile(r"(^|\\)fp\\")
FP_MINIMUM_TRIANGLES = 64      # a part with fewer is left as it is
TAG_HEADER_VERTEX_COUNT, TAG_HEADER_VERTEX_BUFFERS = 0x10, 0x14
TAG_HEADER_INDEX_COUNT, TAG_HEADER_INDEX_BUFFERS = 0x18, 0x1C
BUFFER_SIZE = 12
# struct animation
ANIMATION_FLAGS, ANIMATION_COMPRESSED_OFFSET, ANIMATION_DATA = 0x3A, 0x88, 0xA0
ENCODED_FLAG = 1 << 3
# struct data_array (memory/data.h) and struct hs_syntax_node
DATA_ARRAY_SIZE, DATA_ARRAY_MAXIMUM_COUNT, DATA_ARRAY_COUNT = 56, 32, 46
SCENARIO_STRUCTURE_BSPS = 0x5A4


def u32(data, offset: int) -> int:
    return struct.unpack_from("<I", data, offset)[0]


class Trimmer:
    """the candidates, each measured, and applied to a Rebuild"""

    def __init__(self, xmap, walk, rebuild: Rebuild):
        self.xmap, self.walk, self.rebuild = xmap, walk, rebuild
        self.tags = walk.regions[0]
        # what the geometry trim reads parts as, after the others: the parts
        # lod dropped (their elements' file offsets), and the first-person
        # parts fp-triangles simplified (their vertex bytes, count and strip)
        self.dropped_parts = set()
        # bytes of the map file outside the tag data written over in the
        # trimmed map (the reflection bake's lightmap texels): (offset, bytes)
        self.pixel_patches = []
        self.simplified_parts = {}
        # the parts add_geometries made, for the geometry trim, and their
        # buffer objects (one vertex and one index buffer each)
        self.added_parts = []
        self.added_buffers = 0
        # (--trim-cut-weapons: the file offsets of the models only the cut weapons reach; lod leaves out every
        # geometry of each, tiers.far_geometry makes none for them)
        self.cut_models = set()
        # (a model's added geometries' insert and count: add_geometries)
        self.geometry_inserts = {}
        # (the lightmap atlas baked the lightmaps' texels before it packed them:
        # the bakes then patch no pixels)
        self.lightmaps_prebaked = False
        # (phase P1: {shader tag index: (base map tag index, the tint its BAKE record carries)}, for base_mean.py)
        self.base_bakes = {}

    def tag_offset(self, file_offset: int) -> int:
        return file_offset - self.xmap.tag_data_offset

    # ---------- compressed-prefix

    def compressed_prefix(self, apply: bool) -> int:
        saved = 0
        data = self.xmap.data
        for animation in xbox_animations.animations_of(self.xmap):
            if not animation.compressed or animation.compressed_data_offset <= 0 or animation.data_offset < 0:
                continue
            prefix = animation.compressed_data_offset
            if prefix >= animation.data_size:
                continue
            saved += prefix
            if apply:
                start = self.tag_offset(animation.data_offset)
                kept = data[animation.data_offset + prefix:animation.data_offset + animation.data_size]
                self.rebuild.replace(0, start, animation.data_size, kept, "compressed-prefix")
                element = self.tag_offset(animation.offset)
                self.rebuild.patch(0, element + ANIMATION_COMPRESSED_OFFSET, struct.pack("<i", 0))
                self.rebuild.patch(0, element + ANIMATION_DATA, struct.pack("<i", len(kept)))
        return saved

    # ---------- lod

    def lod(self, cap: int, apply: bool, levels=None) -> int:
        """levels: a function of (model, permutation's indices) to its new
        indices, in place of cap's (the far geometry: tiers.py)"""
        xmap, data = self.xmap, self.xmap.data
        gaps = self.rebuild.gaps
        ranges = tag_walk.buffer_ranges(self.walk, gaps)
        parts_claims = {(c.region, c.offset): c for c in self.walk.claims
                        if c.group == "mode" and c.label == "geometries[].parts[]"}
        header = self.tags.file_offset
        vertex_buffers = u32(data, header + TAG_HEADER_VERTEX_BUFFERS) - self.tags.base
        index_buffers = u32(data, header + TAG_HEADER_INDEX_BUFFERS) - self.tags.base
        dropped_vertex = dropped_index = 0
        saved = 0
        for instance in xmap.tags_of("mode"):
            geometries = xmap.block(instance.offset + MODEL_GEOMETRIES, GEOMETRY_SIZE)
            referenced = set()
            for region in xmap.block(instance.offset + MODEL_REGIONS, REGION_SIZE):
                for permutation in xmap.block(region + REGION_PERMUTATIONS, PERMUTATION_SIZE):
                    indices = list(struct.unpack_from("<5h", data, permutation + PERMUTATION_GEOMETRY_INDICES))
                    new = levels(instance, indices) if levels else indices[:cap + 1] + [indices[cap]] * (4 - cap)
                    referenced.update(i for i in new if i >= 0)
                    if apply and new != indices:
                        self.rebuild.patch(0, self.tag_offset(permutation + PERMUTATION_GEOMETRY_INDICES),
                                           struct.pack("<5hH", *new, struct.unpack_from(
                                               "<H", data, permutation + PERMUTATION_GEOMETRY_INDICES + 10)[0]))
            if instance.offset in self.cut_models:
                referenced = set()
            for index, geometry in enumerate(geometries):
                if index in referenced:
                    continue
                count, address = struct.unpack_from("<iI", data, geometry + GEOMETRY_PARTS)
                if count <= 0:
                    continue
                parts_offset = address - self.tags.base
                claim = parts_claims.get((0, parts_offset))
                for part in range(count):
                    element = self.tags.file_offset + parts_offset + part * PART_SIZE
                    if apply:
                        self.dropped_parts.add(element)
                    for field, base, kind in ((PART_VERTEX_BUFFER_OBJECT, vertex_buffers, "vertex"),
                                              (PART_TRIANGLE_BUFFER_OBJECT, index_buffers, "index")):
                        buffer_object = u32(data, element + field) - self.tags.base
                        data_address = u32(data, self.tags.file_offset + buffer_object + 4)
                        span = ranges.get((0, data_address - self.tags.base))
                        if span:
                            saved += span[1] - span[0]
                            if apply:
                                self.rebuild.drop(0, span[0], span[1] - span[0], "lod: buffer data")
                        saved += BUFFER_SIZE
                        if apply:
                            self.rebuild.drop(0, buffer_object, BUFFER_SIZE, "lod: buffer objects")
                        if kind == "vertex":
                            dropped_vertex += 1
                        else:
                            dropped_index += 1
                if claim:
                    saved += claim.size
                    if apply:
                        self.rebuild.drop(0, claim.offset, claim.size, "lod: parts")
                        for child in self.rebuild.descendants(claim):
                            self.rebuild.drop(child.region, child.offset, child.size, "lod: parts' blocks")
                if apply:
                    self.rebuild.patch(0, self.tag_offset(geometry + GEOMETRY_PARTS), struct.pack("<iI", 0, 0))
        if apply and (dropped_vertex or dropped_index or self.added_buffers):
            self.rebuild.patch(0, TAG_HEADER_VERTEX_COUNT, struct.pack(
                "<i", u32(data, header + TAG_HEADER_VERTEX_COUNT) - dropped_vertex + self.added_buffers))
            self.rebuild.patch(0, TAG_HEADER_INDEX_COUNT, struct.pack(
                "<i", u32(data, header + TAG_HEADER_INDEX_COUNT) - dropped_index + self.added_buffers))
            self.rebuild.snap.update({(0, TAG_HEADER_VERTEX_BUFFERS), (0, TAG_HEADER_INDEX_BUFFERS)})
        return saved

    # ---------- geometries added (the far geometry, the quarter-view first person: tiers.py)

    def copied(self, file_offset: int, size: int, aimed: dict) -> tuple:
        """a structure's bytes and its pointers for an insert: aimed's words
        (offset in it: target) where given, the rest at what they pointed
        at in the map"""
        data, region = self.xmap.data, self.tags
        start = file_offset - region.file_offset
        pointers = []
        for offset in range(0, size, 4):
            if offset in aimed:
                pointers.append((offset, aimed[offset]))
            elif (0, start + offset) in self.rebuild.pointers:
                value = u32(data, file_offset + offset)
                target = self.walk.target_of(0, start + offset, value)
                if target is not None:
                    pointers.append((offset, ("map", target.index, value - target.base)))
        return bytearray(data[file_offset:file_offset + size]), pointers

    def add_geometries(self, instance, geometries: list) -> int:
        """new geometries at the end of a model's geometries block, each a
        list of its parts: (the part it was made from's file offset, its
        vertex bytes, vertex count and strip[, its shader index, where not
        that part's]). Each part gets its own buffer
        objects (at the end of the tag header's tables) and a GEOM block,
        made by the geometry trim (added_parts). The first new geometry's
        index"""
        data, base = self.xmap.data, self.tags.file_offset
        header = base
        original = len(self.xmap.block(instance.offset + MODEL_GEOMETRIES, GEOMETRY_SIZE))
        # (a model given geometries before (phase WM, W5r's third person after its far geometry; the cover twin): these
        # go after those, in the same insert, and the count is all of them)
        earlier = self.geometry_inserts.get(instance.offset)
        first = original + (earlier[1] if earlier else 0)
        tables = [u32(data, header + field) - self.tags.base + u32(data, header + count) * BUFFER_SIZE
                  for field, count in ((TAG_HEADER_VERTEX_BUFFERS, TAG_HEADER_VERTEX_COUNT),
                                       (TAG_HEADER_INDEX_BUFFERS, TAG_HEADER_INDEX_COUNT))]
        elements, element_pointers = bytearray(), []
        for parts in geometries:
            part_bytes, part_pointers, added = bytearray(), [], []
            # (a part's links to the part drawn before and after it (previous_part_index, next_part_index: the
            # needler's glass after its glowing core, models.c's sort filth) name parts of its own geometry by index:
            # each is moved to where that part is in the new geometry, none where it is not in it. A geometry that
            # leaves a part out (phase FPR4: a redesign keeps only the other shaders' parts) otherwise linked the
            # needler's core to itself, and its glass drew before it)
            new_index = {at: k for k, (at, *_) in reversed(list(enumerate(parts)))}
            for at, vertex_bytes, vertex_count, strip, *shader in parts:
                # (the block: filled by the geometry trim, 32-byte aligned as its data is)
                block = self.rebuild.insert(0, self.tags.size, bytes(32), alignment=32, why="far: blocks")
                buffer_objects = []
                for field, table in zip((PART_VERTEX_BUFFER_OBJECT, PART_TRIANGLE_BUFFER_OBJECT), tables):
                    buffer_object = u32(data, at + field) - self.tags.base
                    object_bytes, _ = self.copied(base + buffer_object, BUFFER_SIZE, {})
                    buffer_objects.append(self.rebuild.insert(0, table, bytes(object_bytes), [(4, (block, 0))],
                                                              why="far: buffer objects"))
                aimed = {PART_VERTEX_BUFFER_OBJECT: (buffer_objects[0], 0),
                         PART_TRIANGLE_BUFFER_OBJECT: (buffer_objects[1], 0)}
                if (0, at - base + geometry.PART_TRIANGLE_BUFFER + 8) in self.rebuild.pointers:
                    aimed[geometry.PART_TRIANGLE_BUFFER + 8] = (block, 0)
                one, pointers = self.copied(at, PART_SIZE, aimed)
                struct.pack_into("<i", one, PART_VERTEX_COUNT, vertex_count)
                struct.pack_into("<i", one, PART_TRIANGLE_COUNT, len(strip) - 2)
                if shader:
                    struct.pack_into("<h", one, geometry.PART_SHADER_INDEX, shader[0])
                links = struct.unpack_from("<bb", one, PART_LINKS)
                if links != (-1, -1):
                    source_parts = self.xmap.block(self.geometry_of(instance, at) + GEOMETRY_PARTS, PART_SIZE)
                    struct.pack_into("<bb", one, PART_LINKS,
                                     *(new_index.get(source_parts[link], -1) if 0 <= link < len(source_parts) else -1
                                       for link in links))
                part_pointers += [(len(part_bytes) + offset, target) for offset, target in pointers]
                added.append({"model": instance.offset, "source": at, "mesh": (vertex_bytes, vertex_count, strip),
                              "block": block, "part_at": len(part_bytes)})
                part_bytes += one
            parts_insert = self.rebuild.insert(0, self.tags.size, bytes(part_bytes), part_pointers, why="far: parts")
            for entry in added:
                entry["parts"] = parts_insert
            self.added_parts += added
            self.added_buffers += len(parts)
            # (its other fields the geometry's its first part came from)
            element, pointers = self.copied(self.geometry_of(instance, parts[0][0]), GEOMETRY_SIZE,
                                            {GEOMETRY_PARTS + 4: (parts_insert, 0)})
            struct.pack_into("<i", element, GEOMETRY_PARTS, len(parts))
            element_pointers += [(len(elements) + offset, target) for offset, target in pointers]
            elements += element
        geometries_at = u32(data, instance.offset + MODEL_GEOMETRIES + 4) - self.tags.base
        # (after the block's last element: the block grows in place)
        if earlier:
            insert = earlier[0]
            shift = len(insert.data)
            insert.data += elements
            insert.pointers += [(shift + offset, target) for offset, target in element_pointers]
        else:
            insert = self.rebuild.insert(0, geometries_at + original * GEOMETRY_SIZE, bytes(elements), element_pointers,
                                         why="far: geometries")
        self.geometry_inserts[instance.offset] = (insert, first + len(geometries) - original)
        self.rebuild.patch(0, self.tag_offset(instance.offset + MODEL_GEOMETRIES),
                           struct.pack("<i", first + len(geometries)))
        return first

    def geometry_of(self, instance, part: int) -> int:
        """the file offset of the model's geometry a part is in"""
        for geometry_at in self.xmap.block(instance.offset + MODEL_GEOMETRIES, GEOMETRY_SIZE):
            if part in self.xmap.block(geometry_at + GEOMETRY_PARTS, PART_SIZE):
                return geometry_at
        raise ValueError(f"{instance.name}: a part in none of its geometries")

    # ---------- script-nodes

    def script_nodes(self, reserve: int, apply: bool) -> int:
        data = self.xmap.data
        for claim in self.walk.claims:
            if claim.group == "scnr" and claim.label == "hs_syntax_data" and claim.region == 0:
                at = self.tags.file_offset + claim.offset
                maximum, size = struct.unpack_from("<hh", data, at + DATA_ARRAY_MAXIMUM_COUNT)
                count = struct.unpack_from("<h", data, at + DATA_ARRAY_COUNT)[0]
                keep = min(maximum, count + reserve)
                new_size = DATA_ARRAY_SIZE + keep * size
                if new_size >= claim.size:
                    return 0
                if apply:
                    blob = bytearray(data[at:at + new_size])
                    struct.pack_into("<h", blob, DATA_ARRAY_MAXIMUM_COUNT, keep)
                    self.rebuild.replace(0, claim.offset, claim.size, bytes(blob), "script-nodes")
                    self.rebuild.patch(claim.pointer[0], claim.pointer[1] - 12, struct.pack("<i", new_size))
                return claim.size - new_size
        return 0

    # ---------- detail-objects

    def detail_objects(self, apply: bool) -> int:
        saved = 0
        for claim in self.walk.claims:
            if claim.group == "sbsp" and claim.label == "detail_object_data[]" and claim.pointer:
                children = self.rebuild.descendants(claim)
                saved += claim.size + sum(child.size for child in children)
                if apply:
                    self.rebuild.drop(claim.region, claim.offset, claim.size, "detail-objects")
                    for child in children:
                        self.rebuild.drop(child.region, child.offset, child.size, "detail-objects")
                    self.rebuild.patch(claim.pointer[0], claim.pointer[1] - 4, struct.pack("<iI", 0, 0))
        return saved

    # ---------- tier-effects

    def effect_particle_counts(self, ratio: float, apply: bool, stats: dict) -> int:
        """each effect's particle blocks' count bounds at ratio of theirs, a
        bound of one or more kept at one or more; the particles the blocks
        could make at most, before and after, in stats. Bytes saved: none"""
        data = self.xmap.data
        before = after = blocks = 0
        for tag in self.xmap.tags_of("effe"):
            for event in self.xmap.block(tag.offset + EFFECT_EVENTS, EVENT_SIZE):
                for particles in self.xmap.block(event + EVENT_PARTICLES, PARTICLES_SIZE):
                    lower, upper = struct.unpack_from("<hh", data, particles + PARTICLES_COUNT_BOUNDS)
                    new_upper = max(1, round(upper * ratio)) if upper >= 1 else upper
                    new_lower = min(new_upper, max(1, round(lower * ratio)) if lower >= 1 else lower)
                    before += max(upper, 0)
                    after += max(new_upper, 0)
                    blocks += 1
                    if apply and (new_lower, new_upper) != (lower, upper):
                        self.rebuild.patch(0, self.tag_offset(particles + PARTICLES_COUNT_BOUNDS),
                                           struct.pack("<hh", new_lower, new_upper))
        stats.update({"ratio": ratio, "blocks": blocks, "most_particles": [before, after]})
        return 0

    def reflections_off(self, apply: bool, stats: dict, baked: bool = False, strength: float = 1.0) -> int:
        """each environment shader's reflection brightness 0 (the structure's
        reflection pass draws none), and, baked, its tint's record for the
        bitmaps plug-in (reflection_bake.py); the shaders that had one, and
        the records, in stats"""
        data = self.xmap.data
        reflective = 0
        tints = reflection_bake.bakes(self.xmap, with_lightmap_share=True) if baked else {}
        self.pixel_patches = reflection_bake.lightmap_patches(self.xmap, strength) \
            if baked and apply and not self.lightmaps_prebaked else []
        for tag in self.xmap.tags_of("senv"):
            brightness = struct.unpack_from("<ff", data, tag.offset + ENVIRONMENT_REFLECTION_BRIGHTNESS)
            if brightness[0] > 0 or brightness[1] > 0:
                reflective += 1
                if apply:
                    self.rebuild.patch(0, self.tag_offset(tag.offset + ENVIRONMENT_REFLECTION_BRIGHTNESS),
                                       struct.pack("<ff", 0.0, 0.0))
                    if tag.index in tints:
                        self.rebuild.patch(0, self.tag_offset(tag.offset + reflection_bake.BAKE_OFFSET),
                                           reflection_bake.record([k * strength for k in tints[tag.index][1]]))
                        # (phase P1: the tint the base map takes, for base_mean.py)
                        self.base_bakes[tag.index & 0xFFFF] = (tints[tag.index][0],
                                                               tuple(k * strength for k in tints[tag.index][1]))
        stats["reflections_off"] = reflective
        if baked:
            stats["reflections_baked"] = {self.xmap.tags[index].name: [round(v, 3) for v in k]
                                          for index, (_, k) in tints.items()}
            stats["lightmaps_baked"] = len(self.pixel_patches)
        return 0

    # ---------- glow-bake

    def glow_bake(self, apply: bool, stats: dict, hide: str = "", bake: bool = True, beams: bool = False,
                  invisible: bool = False) -> int:
        """the static glows on walls baked into the lightmaps and left out
        (glow_bake.py; bake), the cones drawn as beams (beams), and (sizing
        only) the classes in hide left out unbaked ("a" the wall pieces; "c"
        the rest; "hue" the bake's clamp keeping the glow's hue): the
        classes, the texels and the clamped share in stats. Bytes saved:
        none"""
        from collections import defaultdict
        glow_bake.CLAMP = "hue" if "hue" in hide.split(",") else "channel"
        hide = tuple(kind for kind in hide.split(",") if kind and kind != "hue")
        if invisible and "i" not in hide:
            hide = hide + ("i",)
        rows, walled, walls, hidden = glow_bake.classify(self.xmap, tuple(k for k in hide if k != "a") or ("-",))
        bits = defaultdict(dict)

        def mark(pieces, bit):
            for region, entries in pieces.items():
                for tris, _ in entries:
                    for tri in tris:
                        bits[region][tri.surface] = bits[region].get(tri.surface, 0) | bit

        bake_stats = {}
        if bake or "a" in hide:
            mark(walled, glow_bake.MARK_WALL)
        mark(hidden, glow_bake.MARK_AIR)
        pages = glow_bake.bake(self.xmap, walled, walls, stats=bake_stats) if bake else {}
        patches = glow_bake.lightmap_patches(self.xmap, pages, self.pixel_patches, bake_stats)
        beam_patches = []
        if beams:
            beam_patches, left = glow_bake.beam_patches(self.xmap, glow_bake.materials_of(self.xmap), bake_stats)
            for region, surfaces in left.items():
                for surface in surfaces:
                    bits[region][surface] = bits[region].get(surface, 0) | glow_bake.MARK_BEAM
        marks = glow_bake.marks_of(self.xmap, bits)
        if apply:
            # (phase G1: the marks every reference to these surfaces will carry, for the pieces' signatures)
            self.surface_marks = {region: dict(by) for region, by in bits.items()}
            self.pixel_patches = self.pixel_patches + patches
            for region, offset, data in marks + beam_patches:
                self.rebuild.patch(region, offset, data)
        stats["glow_bake"] = dict(bake_stats, references=len(marks), classes=glow_bake.report(self.xmap, rows))
        for line in stats["glow_bake"]["classes"]:
            print(f"trim: glow: {line}")
        if "beams" in bake_stats:
            print(f"trim: glow: {bake_stats['beams']} cones as beams, triangles {bake_stats['beam_triangles']}")
        print(f"trim: glow: {bake_stats.get('texels', 0)} lightmap texels in {bake_stats.get('pages', 0)} pages, "
              f"{round(100 * bake_stats.get('clamped', 0))}% of the light clamped; {len(marks)} surface references "
              f"marked")
        return 0

    # ---------- animations

    def animations(self, options, apply: bool) -> int:
        encoded, _ = animations_plugin.encode_all(self.xmap, options)
        saved = 0
        data = self.xmap.data
        for animation, blob in encoded:
            saved += animation.data_size - len(blob)
            if apply:
                self.rebuild.replace(0, self.tag_offset(animation.data_offset), animation.data_size, blob,
                                     "animations")
                element = self.tag_offset(animation.offset)
                self.rebuild.patch(0, element + ANIMATION_DATA, struct.pack("<i", len(blob)))
                flags = struct.unpack_from("<H", data, animation.offset + ANIMATION_FLAGS)[0]
                word = bytearray(data[animation.offset + 0x38:animation.offset + 0x3C])
                struct.pack_into("<H", word, 2, flags | ENCODED_FLAG)
                self.rebuild.patch(0, element + 0x38, bytes(word))
        return saved

    # ---------- fp-triangles

    def first_person_parts(self, first_person: bool = True):
        """each first-person model part (or, first_person FALSE, each other
        model's part lod kept): its model, its file offset, and its index and
        vertex data's offsets in the tag data"""
        data = self.xmap.data
        for instance in self.xmap.tags_of("mode"):
            if bool(FIRST_PERSON.search(instance.name)) != first_person:
                continue
            for geometry in self.xmap.block(instance.offset + MODEL_GEOMETRIES, GEOMETRY_SIZE):
                for part in self.xmap.block(geometry + GEOMETRY_PARTS, PART_SIZE):
                    if part in self.dropped_parts:
                        continue
                    buffers = []
                    for field in (PART_TRIANGLE_BUFFER_OBJECT, PART_VERTEX_BUFFER_OBJECT):
                        buffer_object = u32(data, part + field) - self.tags.base
                        buffers.append(u32(data, self.tags.file_offset + buffer_object + 4) - self.tags.base)
                    yield instance, part, buffers[0], buffers[1]

    def fp_triangles(self, ratio: float, max_error: float, apply: bool, stats: dict = None,
                     first_person: bool = True) -> int:
        """the first-person parts (or, first_person FALSE, every other
        model's: a tier's, tiers.py) simplified to ratio of their triangles"""
        why = "fp-triangles" if first_person else "tier-models"
        data = self.xmap.data
        ranges = tag_walk.buffer_ranges(self.walk, self.rebuild.gaps)
        base = self.tags.file_offset
        saved = 0
        seen = set()
        for instance, part, index_data, vertex_data in self.first_person_parts(first_person):
            triangle_count = struct.unpack_from("<i", data, part + PART_TRIANGLE_COUNT)[0]
            vertex_count = struct.unpack_from("<i", data, part + PART_VERTEX_COUNT)[0]
            index_span, vertex_span = ranges.get((0, index_data)), ranges.get((0, vertex_data))
            # (a part whose buffers aren't its own, or don't hold its counts, is left)
            if (not index_span or not vertex_span or index_data in seen or vertex_data in seen or
                    triangle_count <= 0 or vertex_count <= 0 or
                    (triangle_count + 2) * 2 > index_span[1] - index_span[0] or
                    vertex_count * mesh_simplify.VERTEX_SIZE > vertex_span[1] - vertex_span[0]):
                continue
            seen.update((index_data, vertex_data))
            indices = list(struct.unpack_from(f"<{triangle_count + 2}H", data, base + index_data))
            if len(mesh_simplify.strip_triangles(indices)) < FP_MINIMUM_TRIANGLES or max(indices) >= vertex_count:
                continue
            vertices = data[base + vertex_data:base + vertex_data + vertex_count * mesh_simplify.VERTEX_SIZE]
            new_vertices, new_vertex_count, strip, part_stats = mesh_simplify.simplify_part(
                vertices, vertex_count, indices, ratio, max_error)
            if len(strip) >= len(indices) and new_vertex_count >= vertex_count:
                continue
            index_bytes = struct.pack(f"<{len(strip)}H", *strip)
            index_bytes += bytes(-len(index_bytes) % 4)
            saved += (index_span[1] - index_span[0] + vertex_span[1] - vertex_span[0] -
                      len(index_bytes) - len(new_vertices))
            if stats is not None:
                entry = stats.setdefault(instance.name, {"parts": 0, "triangles": [0, 0], "strip": [0, 0],
                                                         "vertices": [0, 0], "short_of_ratio": 0})
                entry["parts"] += 1
                for key in ("triangles", "strip", "vertices"):
                    entry[key][0] += part_stats[key][0]
                    entry[key][1] += part_stats[key][1]
                entry["short_of_ratio"] += part_stats["stopped"] != "target"
            if apply:
                self.simplified_parts[part] = (new_vertices, new_vertex_count, strip)
                self.rebuild.replace(0, index_span[0], index_span[1] - index_span[0], index_bytes, why)
                self.rebuild.replace(0, vertex_span[0], vertex_span[1] - vertex_span[0], new_vertices, why)
                self.rebuild.patch(0, self.tag_offset(part + PART_TRIANGLE_COUNT), struct.pack("<i", len(strip) - 2))
                self.rebuild.patch(0, self.tag_offset(part + PART_VERTEX_COUNT), struct.pack("<i", new_vertex_count))
        return saved


    # ---------- geometry

    def geometry(self, kinds: set, apply: bool, stats: dict = None) -> int:
        """each natively drawn structure material's (and model part's) GEOM
        block in place of its Xbox buffers' data (geometry.py, FORMAT.md
        "GEOM"): the buffers' objects point at the block, and the vertex
        buffer's pad word marks it"""
        if self.added_parts and "models" not in kinds:
            raise ValueError("the added geometries (the far geometry) need --trim-geometry models")
        extra = [(added["model"], added["source"], added["mesh"], added) for added in self.added_parts]
        # (an added part's baked twin, the A/B disc's: --trim-fp-baked twin)
        extra += [(added["model"], added["source"], added["twin"], {"twin_of": added, "fit": added["twin_fit"]})
                  for added in self.added_parts if "twin" in added]
        blocks, refused = geometry.blocks_of(self.xmap, structure="structure" in kinds, models="models" in kinds,
                                             skip=self.dropped_parts, overrides=self.simplified_parts, extra=extra)
        for source in refused:
            if source.extra:
                raise ValueError(f"{source.name}: an added part has no block ({source.reason})")
        ranges = tag_walk.buffer_ranges(self.walk, self.rebuild.gaps)
        saved = 0
        twins = {id(block.source.extra["twin_of"]): block for block in blocks
                 if block.source.extra and "twin_of" in block.source.extra}
        for block in blocks:
            source = block.source
            if source.extra and "twin_of" in source.extra:
                continue
            if source.extra:
                # (an added part: its block in its insert, its counts and mark in its element; a
                # baked twin after it, its offset in the header)
                added = source.extra
                twin = twins.get(id(added))
                if twin is not None:
                    data = bytearray(block.data)
                    struct.pack_into("<I", data, geometry.HEADER_TWIN, len(data))
                    added["block"].data[:] = bytes(data) + twin.data + bytes(-len(twin.data) % 4)
                else:
                    added["block"].data[:] = block.data + bytes(-len(block.data) % 4)
                part = added["parts"].data
                at = added["part_at"]
                strip_length = struct.unpack_from("<I", block.data, 36)[0]
                struct.pack_into("<i", part, at + geometry.PART_TRIANGLE_BUFFER + geometry.TRIANGLE_BUFFER_COUNT,
                                 strip_length - 2)
                buffer_type = struct.unpack_from("<H", part, at + geometry.PART_VERTEX_BUFFER)[0]
                struct.pack_into("<HH", part, at + geometry.PART_VERTEX_BUFFER, buffer_type, geometry.MARK_GEOM)
                if stats is not None:
                    entry = stats.setdefault("added", {"blocks": 0, "geom": 0, "triangles": 0})
                    entry["blocks"] += 1
                    entry["triangles"] += len(source.triangles)
                    entry["geom"] += len(block.data) + (len(twin.data) if twin is not None else 0)
                    # (each first-person model's bytes by where they come from, for dropping the meshes a redesign
                    # replaced: phase FPR7)
                    if "level" in added:
                        kind = ("redesign " if added.get("redesign") else "") + added["level"] + \
                            (" live" if added.get("live") else "")
                        by = stats.setdefault("fp_models", {}).setdefault(source.name, {})
                        by[kind] = by.get(kind, 0) + len(block.data) + (len(twin.data) if twin is not None else 0)
                continue
            region = source.region
            base = self.walk.regions[region].file_offset
            data = self.xmap.data
            saved += source.data_size + source.index_size - len(block.data)
            if stats is not None:
                entry = stats.setdefault("structure" if source.kind == geometry.KIND_STRUCTURE else "models",
                                         {"blocks": 0, "xbox": 0, "geom": 0, "triangles": 0})
                entry["blocks"] += 1
                entry["triangles"] += len(source.triangles)
                entry["xbox"] += source.data_size + source.index_size
                entry["geom"] += len(block.data)
                if source.kind != geometry.KIND_STRUCTURE and source.name.endswith("\\fp\\fp"):
                    by = stats.setdefault("fp_models", {}).setdefault(source.name, {})
                    by["xbox's own"] = by.get("xbox's own", 0) + len(block.data)
            if not apply:
                continue
            element = source.element
            if source.kind == geometry.KIND_STRUCTURE:
                vertices = element + geometry.MATERIAL_VERTICES
                lightmaps = element + geometry.MATERIAL_LIGHTMAP_VERTICES
                # (the compressed vertex data, both buffers', becomes the block)
                self.rebuild.replace(region, source.data_offset, source.data_size, block.data, "geometry")
                self.rebuild.patch(region, element + geometry.MATERIAL_COMPRESSED_DATA,
                                   struct.pack("<i", len(block.data)))
                lightmap_object = u32(data, base + lightmaps + geometry.BUFFER_OBJECT) - \
                    self.walk.regions[region].base
                self.rebuild.retarget(region, lightmap_object + 4, region, source.data_offset)
            else:
                vertices = element + geometry.PART_VERTEX_BUFFER
                strip_object = u32(data, base + element + geometry.PART_TRIANGLE_BUFFER +
                                   geometry.TRIANGLE_BUFFER_OBJECT) - self.walk.regions[region].base
                # (the buffers' whole data, as the walk bounds it: a part's
                # data may be longer than its counts, and fp-triangles' shorter)
                vertex_span = ranges.get((0, source.data_offset), (source.data_offset,
                                                                   source.data_offset + source.data_size))
                index_span = ranges.get((0, source.index_offset), (source.index_offset,
                                                                   source.index_offset + source.index_size))
                self.rebuild.replace(region, vertex_span[0], vertex_span[1] - vertex_span[0], block.data, "geometry")
                self.rebuild.drop(region, index_span[0], index_span[1] - index_span[0], "geometry: strips")
                self.rebuild.retarget(region, strip_object + 4, region, source.data_offset)
                # (and the triangle buffer's own base_address, where it is a pointer)
                base_address = element + geometry.PART_TRIANGLE_BUFFER + 8
                if (region, base_address) in self.rebuild.pointers:
                    self.rebuild.retarget(region, base_address, region, source.data_offset)
                strip_length = struct.unpack_from("<I", block.data, 36)[0]
                self.rebuild.patch(region, element + geometry.PART_TRIANGLE_BUFFER + geometry.TRIANGLE_BUFFER_COUNT,
                                   struct.pack("<i", strip_length - 2))
            # (the vertex buffer's type and pad word: the mark)
            buffer_type = struct.unpack_from("<H", data, base + vertices)[0]
            self.rebuild.patch(region, vertices, struct.pack("<HH", buffer_type, geometry.MARK_GEOM))
        return saved


def cut_weapon_models(xmap, walk, names: list) -> list:
    """(--trim-cut-weapons) the model tags only the named weapons reach: the tags the scenario and the globals reach
    with the weapons, less those they reach without them (each tag's references read from its own claims)"""
    by_index = {tag.index: tag for tag in xmap.tags}
    tags = walk.regions[0]
    data = xmap.data
    references = {}
    for claim in walk.claims:
        if claim.region != 0 or claim.tag < 0:
            continue
        found = references.setdefault(claim.tag, set())
        at = tags.file_offset + claim.offset
        for p in range(at - at % 4, at + claim.size - 15, 4):
            group, datum = struct.unpack_from("<I", data, p)[0], struct.unpack_from("<I", data, p + 12)[0]
            target = by_index.get(datum & 0xFFFF)
            if target is not None and target.datum == datum and target.group == group and target.index != claim.tag:
                found.add(target.index)
    cut = {tag.index for tag in xmap.tags_of("weap")
           if len(tag.name.split("\\")) > 1 and tag.name.split("\\")[1] in names}
    roots = [tag.index for tag in xmap.tags if group_name(tag.group) in ("scnr", "matg")]

    def reach(blocked):
        seen, stack = set(), list(roots)
        while stack:
            index = stack.pop()
            if index in seen or index in blocked:
                continue
            seen.add(index)
            stack.extend(references.get(index, ()))
        return seen

    every = reach(set())
    only = every - reach(cut)
    return [by_index[index] for index in sorted(only) if group_name(by_index[index].group) == "mode"]


def baked_lightmap_patches(xmap, options) -> list:
    """the pixel patches the trims' bakes make to the lightmap pages, on the
    map as it is (the lightmap atlas packs the baked texels)"""
    effects = tiers.effects(options)
    patches = []
    if effects["reflections"] == "baked":
        patches = reflection_bake.lightmap_patches(xmap, effects["bake_strength"])
    # (N69's glow bake adds its pixel patches over these here)
    return patches


def needs(sizes: list) -> int:
    """the tag cache the tag data and its largest BSP need: each BSP is
    placed at the top on a 4 KB boundary below it (link), so the tag data's
    end counts rounded up to one"""
    return ((sizes[0] + 0xFFF) & ~0xFFF) + max(sizes[1:], default=0)


def link(xmap, walk, sizes: list, tag_cache: int, tag_cache_size: int) -> list:
    """the new base of each region: the tag data at the tag cache, each BSP
    at its top, if they fit; otherwise the Xbox's tag cache"""
    base, size = (tag_cache, tag_cache_size) if needs(sizes) <= tag_cache_size else (XBOX_TAG_CACHE,
                                                                                  XBOX_TAG_CACHE_SIZE)
    out = [base]
    for bsp_size in sizes[1:]:
        out.append((base + size - bsp_size) & ~0xFFF)
    return out


def trimmed_map(xmap, walk, built, patches=()) -> bytes:
    """the unpacked map with its tag data and BSPs replaced in place, and
    the bitmaps' bytes patches change (file offset, bytes)"""
    out = bytearray(xmap.data)
    for offset, data in patches:
        out[offset:offset + len(data)] = data
    tags = walk.regions[0]
    out[tags.file_offset:tags.file_offset + tags.size] = built.regions[0] + bytes(tags.size - len(built.regions[0]))
    struct.pack_into("<i", out, 0x14, len(built.regions[0]))
    out[0x18:0x1C] = b"DCRL" if built.bases[0] != XBOX_TAG_CACHE else bytes(4)
    for region, data in zip(walk.regions[1:], built.regions[1:]):
        out[region.file_offset:region.file_offset + region.size] = data + bytes(region.size - len(data))
    # port: (phase FS) a BSP a stage moved past the tag data (fixtures_fold.py: it grew) goes right after the
    # trimmed tag data, and the file ends there: the tag data's unused tail and the BSP's old bytes are dropped,
    # so the map stays within its cache file (cache_files_windows.c, 0x2F00000 for multiplayer)
    tail = tags.file_offset + tags.size
    moved = sorted((r for r in walk.regions[1:] if r.file_offset >= tail), key=lambda r: r.file_offset)
    if moved:
        tag_bytes = built.regions[0]
        end = tags.file_offset + len(tag_bytes)
        # port: (phase BAE) the pixels stages appended after the tag data (the lightmap atlas's, the far versions'
        # bakes, the first-person redesign's atlases), before or after the moved BSP: their bitmaps name their file
        # offsets, so the file is kept as it is, the BSP in place (within the multiplayer cache file)
        last = max(r.file_offset + r.size for r in moved)
        if (moved[0].file_offset > tail and any(out[tail:moved[0].file_offset])) or any(out[last:]):
            if len(out) > 0x2F00000 and not any(out[last:]):
                # port: (phase G1F) past the cache file: the moved BSPs (the file's last bytes, after the pixels)
                # into the tag data's unused tail, which the trim cleared, and the file ends at the pixels
                at = end
                for r in moved:
                    data = bytes(out[r.file_offset:r.file_offset + r.size])
                    at += -at % 0x800
                    if at + len(data) > tail:
                        raise ValueError(f"the map is {len(out)} bytes, past the cache file's 0x2F00000, and {r.name} "
                                         f"({len(data)} bytes) does not fit the tag data's unused tail")
                    hits = [i for i in range(0, len(tag_bytes) - 7, 4)
                            if tag_bytes[i:i + 8] == struct.pack("<ii", r.file_offset, len(built.regions[r.index]))]
                    if len(hits) != 1:
                        raise ValueError(f"{r.name}: {len(hits)} scenario references to its file offset, not 1")
                    out[at:at + len(data)] = data
                    struct.pack_into("<i", out, tags.file_offset + hits[0], at)
                    at += len(data)
                del out[moved[0].file_offset:]
                out += bytes(-len(out) % 0x800)
                struct.pack_into("<I", out, 8, len(out))
                return bytes(out)
            # port: (phase BD279) a moved BSP kept in place with pixels appended after it may pass the cache file's size:
            # the pixels are the container step's input and the stripped map holds none (D149), so the file's size is no
            # line. Boarding Action's far versions' grown BSP (BAE) with every redesign's atlases stored at a8r8g8b8
            # (FPR7R: 7.1 MB against DXT1's 0.9) came to 55.0 MB; it raised here
            moved = []
    if moved:
        body = [bytes(out[r.file_offset:r.file_offset + r.size]) for r in moved]
        del out[end:]
        for r, data in zip(moved, body):
            # (the reference holds the rebuilt BSP's size: Trim.convert patches it)
            hits = [i for i in range(0, len(tag_bytes) - 7, 4)
                    if tag_bytes[i:i + 8] == struct.pack("<ii", r.file_offset, len(built.regions[r.index]))]
            if len(hits) != 1:
                raise ValueError(f"{r.name}: {len(hits)} scenario references to its file offset, not 1")
            out += bytes(-len(out) % 0x800)
            struct.pack_into("<i", out, tags.file_offset + hits[0], len(out))
            out += data
        out += bytes(-len(out) % 0x800)
        struct.pack_into("<I", out, 8, len(out))
    return bytes(out)


@register
class Trim(Plugin):
    name = "trim"
    section_id = b"TTAG"
    version = 2
    order = 5
    default = False

    @classmethod
    def add_arguments(cls, parser) -> None:
        group = parser.add_argument_group("trim")
        group.add_argument("--trim-lod", type=int, choices=range(5), default=None, metavar="N",
                           help="draw level N's geometry at every level above it, and drop what nothing draws")
        group.add_argument("--trim-far", action="store_true",
                           help="lod 1's levels, and each model's far geometry its level 0, drawn below 40 pixels "
                                "(tiers.py's FAR: tier B)")
        group.add_argument("--trim-fp-quarter", action="store_true",
                           help="each first-person model's second geometry its level 0, drawn in views under 360 "
                                "pixels high (tiers.py's FP_QUARTER: tier B)")
        group.add_argument("--trim-fp-coarse", choices=("15", "10", "350"), default=None, metavar="SIZE",
                           help="PICTURES ONLY (phase N61 step 2): the quarter-view first person coarser, 15 or 10%% "
                                "of its triangles or about 350 a model, its normal seams welded (tiers.py's FP_COARSE)")
        group.add_argument("--trim-script-nodes", type=int, default=None, metavar="FREE",
                           help="keep the scenario's used script nodes and FREE more")
        group.add_argument("--trim-detail-objects", action="store_true", help="drop the BSPs' detail objects")
        group.add_argument("--trim-tp-redesign", default="", metavar="STEM:VARIANT",
                           help="phase WM (W5r): a redesign's variant lit by the game drawn as its weapon's third person "
                                "above tier B's far geometry (fp_redesign.third_person: 'rocket_launcher:D_live'), in "
                                "place of the Xbox's levels, which nothing then draws")
        group.add_argument("--trim-cut-weapons", default="", metavar="NAMES",
                           help="phase WM (an internal note, W4): the weapons the port never makes "
                                "(game_engine_remap_weapon turns them into rocket launchers), comma-separated by their "
                                "folder, an underscore for a space ('flamethrower,gravity_rifle'): every geometry of each model only they reach "
                                "left out (their tags stay, so the globals' weapon list still finds them)")
        group.add_argument("--trim-animations", action="store_true",
                           help="encoded animations in place of their frames")
        group.add_argument("--trim-fp-triangles", type=float, default=None, metavar="RATIO",
                           help="simplify the first-person models' parts to RATIO of their triangles")
        group.add_argument("--trim-fp-max-error", type=float, default=0.01, metavar="FRACTION",
                           help="the most a collapse may move a first-person part, as a fraction of the size of its piece "
                                "(0.01: the rifle keeps the knob beside its barrel, which 0.02 flattened)")
        group.add_argument("--trim-sky-meshlet-vertices", type=int, default=None, metavar="N",
                           help="A/B CANDIDATE: the sky models' meshlets at most N vertices (geometry.py)")
        group.add_argument("--trim-sky-subdivide", type=float, default=10.0, metavar="DEGREES",
                           help="phase MF6 (the project plan D196, on by default since 2026-11-20, the menu's map only; 0 off): "
                                "a sky part whose largest triangle edge spans more than twice DEGREES from the eye is "
                                "cut into a grid, its edges DEGREES at most, so the console's fixed sky depth (whose "
                                "texturing is affine) no longer bends it: the menu's planet, one quad of 85-degree edges, "
                                "was drawn as a smeared finger (geometry.py subdivide_sky)")
        group.add_argument("--trim-sky-disc-edge", action=argparse.BooleanOptionalAction, default=False,
                           help="phase MPB (off; the menu's map only): a sky part drawn with a disc's texture (the planet "
                                "and moon) cut to the circle of its alpha (sky_disc.py), for --sky-disc-opaque")
        group.add_argument("--trim-geom-pieces", default="damnation,prisoner,boardingaction,hangemhigh", metavar="MAPS",
                           help="phase G1 (tier 1, exact): on these maps (names, comma-separated, all, or none; "
                                "default damnation since 2026-11-12, the project plan D115; with prisoner, boardingaction and "
                                "hangemhigh since 2026-11-15, D161), each "
                                "structure meshlet's triangles grouped by their surfaces' subcluster signatures, each "
                                "group stripped on its own, and a table of the groups (geometry.py), so the game walks "
                                "and transforms only the shown groups (dc_xbox_native.c, build.py --no-geom-pieces "
                                "bisects). Per map, where much of a drawn meshlet is masked: N104's G, Damnation")
        group.add_argument("--trim-meshlet-merge", action="store_true",
                           help="phase ML (tier 1, exact; off; an internal note): each structure block's "
                                "meshlets merged by nearness (union at most 128 vertices, 256 triangles, 512 strip indices, "
                                "32 pieces; spheres within 2 wu, the merged radius at most twice the larger member's; "
                                "strips kept as they are), so a map draws fewer, larger meshlets (meshlet_merge.py). "
                                "Needs --with hv's bake to read the table the blocks carry (hv_bake.py)")
        group.add_argument("--geom-shared-positions", action="store_true",
                           help="the structure's GEOM blocks as version 2: each meshlet's positions once, for the "
                                "floor kernels to transform once (geometry.py; phase N33)")
        group.add_argument("--trim-fp-baked", choices=("on", "twin", "off"), default=None,
                           help="with --trim-fp-quarter: its light baked into the vertices and its normal seams merged "
                                "(fp_bake.py; on, the default since 2026-11-02: disc 181, the project plan D36), today's blocks "
                                "each with a baked twin for the A/B disc (twin), or today's blocks alone (off: the "
                                "bisect; build.py --no-fp-baked goes with it)")
        group.add_argument("--trim-standins", choices=("on", "off"), default="off",
                           help="phase DAM1 (cut tier 3; off): the map's hand-made stand-ins for structure above the "
                                "players' reach, from convert_map/standins/<map>.json (standins.py; a map with no file "
                                "is unchanged)")
        group.add_argument("--trim-fold-fixtures", action="store_true",
                           help="phase FS (cut tier 2; off): the light fixtures nothing can find drawn as structure, "
                                "the lamp lit by its wall's lightmap, the cone a transparent piece, the placement "
                                "marked for the game to leave out of the rendered objects (fixtures_fold.py)")
        group.add_argument("--trim-far-versions", action="store_true",
                           help="phase BAE (cut tier 2-4; off): a map's far versions from convert_map/far_versions/"
                                "<map>.json, each part merged, collapsed outward within a pixel of its eye box and "
                                "re-baked under a tiling pattern, drawn in place of the part by a view whose eye is in "
                                "the box (far_versions.py, build.py --far-versions; a map with no file is unchanged)")
        group.add_argument("--trim-far-versions-back", action="store_true",
                           help="phase BAE2 (cut tier 1; off): with --trim-far-versions, a far version's triangles that "
                                "face away from every eye in its box left out (the structure's back faces are culled: "
                                "no view that draws the version draws them; far_versions.py's drop_back)")
        group.add_argument("--trim-far-versions-pixels", type=float, default=0.0, metavar="PIXELS",
                           help="phase BAE2's T4 (cut tier 4; off: 0, the map file's): with --trim-far-versions, the "
                                "collapse's tolerance in 2-view pixels at each point's distance from the eye box (8: 4 "
                                "pixels at 4 views, the user's yes of 2026-11-23); still outward only")
        group.add_argument("--trim-far-versions-one-pass", action="store_true",
                           help="phase BAE2's F (cut tier 4; off): with --trim-far-versions, a far version drawn by its "
                                "lightmap pass alone, its bake the light times each shader's colour and base map's mean "
                                "(the pattern pass goes, as G1F's far structure; record FAR1 in place of FARV)")
        group.add_argument("--trim-far-versions-strips", action="store_true",
                           help="phase BFS (cut tier 4; off; the prototype for the user's pictures): with "
                                "--trim-far-versions, the map file's kept shaders (Boarding Action's small light strips, "
                                "204 triangles a ship) merged into the far version and baked into its texture, not drawn "
                                "as they are: their holes no longer lock the collapse (far_versions.py's keep emptied)")
        group.add_argument("--trim-far-structure", type=float, default=0.0, metavar="DISTANCE",
                           help="phase G1F (cut tier 2-4; off: 0): every map's far structure, a version a subcluster: its "
                                "own triangles merged, collapsed outward within a 2-view pixel at DISTANCE wu from its box "
                                "and re-baked into one texture, drawn in one pass in place of its originals by a view past "
                                "that distance (far_versions.apply_zones, build.py --far-structure). Replaces "
                                "--trim-far-versions' file on a map that has one")
        group.add_argument("--trim-fold-cones", choices=("one", "each"), default="one",
                           help="with --trim-fold-fixtures: the folded cones of a shader in one structure material, a "
                                "group a view (one: phase FS's B1, the default), or a material each (each)")
        group.add_argument("--trim-far-cover", choices=("on", "twin", "off"), default=None,
                           help="with --trim-far: a scenery model big enough to hide a player gets a cover-safe far "
                                "geometry, its opaque parts' outlines never moved in (far_hull.py; the far-scenery "
                                "task). twin: tier B's kept as its level 1 for the A/B disc (build.py "
                                "--far-cover-ab). On by default with --trim-far since 2026-11-04 (the user's yes; "
                                "off: the bisect)")
        group.add_argument("--trim-pine-far", action="store_true",
                           help="with --trim-far: a see-through tree (an upright scenery model of 40 or more separate "
                                "alpha-tested two-sided cards; Sidewinder's snow pines, Beaver Creek's pine) gets a "
                                "far level of six crossed planes carrying one baked picture of the tree, drawn under a "
                                "cutoff of its own (convert_map/pine_far.py; phase PF2, the user's pick \"L2\", "
                                "2026-11-15: the project plan D160). Cut tier 2")
        group.add_argument("--trim-fp-facing", action="store_true",
                           help="the first-person models' triangles facing away from the eye's usual place in "
                                "meshlets of their own, marked for the runtime's facing test (geometry.py, "
                                "fp_pose.py; phase N61's F1)")
        group.add_argument("--trim-fp-dark", action="store_true",
                           help="the first-person models' meshlets that draw nothing in any pose of a state "
                                "animation (facing away or beyond the view, every frame, the overlays' mixtures "
                                "too), marked by animation in a table after each part's GEOM block for the "
                                "runtime to skip (geometry.py, fp_dark.py; phase FP1; off: the blocks are "
                                "main's byte for byte)")
        group.add_argument("--trim-fp-unseen", choices=("on", "count", "count-frames"), nargs="?", const="on", default=None,
                           help="the first-person models' triangles that no pose of any state animation shows "
                                "(facing away under the cull, hidden behind others, or outside the widest view, in "
                                "every frame, midpoint and overlay mixture; with the arms in the same buffer) left "
                                "out of their GEOM blocks (geometry.py, fp_unseen.py; phase FPS; count: only counted "
                                "and reported; off: the blocks are main's byte for byte)")
        group.add_argument("--trim-geometry", default="structure,models", metavar="KINDS",
                           help="GEOM blocks in place of these kinds' Xbox vertex data: structure, models, both "
                                "(structure,models) or none (geometry.py)")
        group.add_argument("--trim-no-compressed-prefix", dest="trim_compressed_prefix", action="store_false",
                           help="keep Xbox-compressed animations' unread uncompressed frames")
        group.add_argument("--trim-tag-cache-size", type=lambda text: int(text, 0), default=None,
                           help="link to a tag cache of this size (halo_port_capacity.h's by default)")
        group.add_argument("--trim-fp-eighth", action="store_true",
                           help="with --trim-fp-quarter: each first-person model also gets a third, coarser mesh (15% at 6%, "
                                "welded) for 3 and 4 views (tiers.py's EIGHTH_PIXELS; cuts-3-4-views-1106.md cut 5)")
        group.add_argument("--trim-fp-coarse-see-through", action="store_true",
                           help="with --trim-fp-eighth: the first person's see-through parts (other shaders: the needler's "
                                "glass needles) take the third mesh's simplification at 2 views and in a redesign's 1-view "
                                "variant too (tiers.py; phase FPR4; on in the shipping trim arguments since 2026-11-15, "
                                "the project plan D157)")
        group.add_argument("--trim-fp-redesign", action="store_true",
                           help="with --trim-fp-quarter and the bake on: the first-person models modelled again by hand "
                                "(convert_map/fp_redesign/: the assault rifle, the pistol), a variant at each view count with its own "
                                "atlas, in place of today's meshes (fp_redesign.py, tiers.py; phase FPR; on in the shipping "
                                "trim arguments since 2026-11-12, the project plan D117)")
        group.add_argument("--trim-fp-arms", choices=("off", "234", "all"), default="off",
                           help="with --trim-fp-redesign: the first-person arms modelled again by hand too (phase FPR2, "
                                "fp_redesign/cyborg_arms.json: rigid pieces, the light in their atlas, the near-plane "
                                "triangles a part of their own): 234 C at 2 views and D at 3-4 (today's 1-view arms "
                                "kept), all A at 1 view as well; off (the default) today's arms")
        group.add_argument("--trim-fp-redesign-live-1view", nargs="?", const="on", default=None, choices=("on", "twin"),
                           help="with --trim-fp-redesign: at 1 view the redesigns' live variants (phase FPR2: their own "
                                "normals and a light-free atlas, lit by the game per vertex as today's 1-view first "
                                "person is) in place of their baked ones (on); or both (twin: the live one in the model's "
                                "levels 3 and 4, past tiers.LIVE_PIXELS, which build.py's --fp-live-1view reaches); 2 and "
                                "3-4 views stay baked")
        group.add_argument("--trim-fp-redesign-xbox-parts", action="store_true",
                           help="with --trim-fp-redesign: at 1 view a design's \"1_xbox\" variant, whose \"xbox_parts\" are the "
                                "Xbox's own faces drawn beside it from the Xbox's own part, its shader, texture coordinates "
                                "and normals, lit live (phase FPR4: the needler's sockets; tiers.py; on in the shipping trim "
                                "arguments since 2026-11-15, the project plan D158)")
        group.add_argument("--trim-fp-screens-opaque", default="", metavar="STEM[:LEVELS][,...]",
                           help="with --trim-fp-redesign: a redesign's transparent screens (the assault rifle's counter: "
                                "its data, icons, two digits and compass, additive chicago parts) drawn as one opaque "
                                "part of its own composite texture, the panel under them baked in, at the levels named "
                                "(1, 2, 34 joined by '+'; 34+2 by default): fp_screens.py, phase FPS. Needs the "
                                "game's build.py --fp-screens-opaque, which picks each digit's cell; off by default")
        group.add_argument("--trim-fp-redesign-1view-alt", default="", metavar="NAME",
                           help="with --trim-fp-redesign: at 1 view a design's \"1_NAME\" variant, its 1-view variant with "
                                "another atlas (phase FPR7R, an internal note: r the light "
                                "calibrated again with its contrast kept, r512 that at twice the side)")
        group.add_argument("--trim-fp-redesign-range", action="store_true",
                           help="with --trim-fp-redesign: each baked variant's atlas stored at its full range, its vertex "
                                "shade lowered to match and its parts flagged so the runtime clamps their light at half: "
                                "the same pixels from texels with more steps (phase FPR7R; fp_redesign.range_shade)")
        group.add_argument("--trim-fp-redesign-store", choices=("dxt1", "a8r8g8b8"), default=None,
                           help="with --trim-fp-redesign: every redesign's atlases stored in the trimmed map so, over its "
                                "design's own \"store\" (phase FPR7R: a8r8g8b8 leaves out DXT1's loss before the "
                                "plug-in's VQ; since D149 the disc's map holds no pixels)")
        group.add_argument("--trim-fp-redesign-skip", default="", metavar="NAMES",
                           help="BISECTING: the designs of fp_redesign/ left out by file name, comma-separated "
                                "(e.g. pistol: today's first-person pistol with the rifle's redesign kept)")
        group.add_argument("--no-trim-fp-redesign", action="store_true",
                           help="BISECTING: --trim-fp-redesign off (today's first-person meshes)")
        group.add_argument("--trim-static-sway", action="store_true",
                           help="phase AS (off; cut tier 2, the user's call of 2026-11-18): scenery that sways by the "
                                "animation scenery_new starts by itself (trees, plants) made static: its animation graph "
                                "dropped from the definition, so N39's resting skip takes it, and its model one node where "
                                "nothing else (collision geometry past the first node, markers) uses the nodes "
                                "(static_sway.py)")
        group.add_argument("--trim-detail-mean", action="store_true",
                           help="each environment shader's detail map's mean multiplier into its tag's padding (the 3-4-view "
                                "cut that leaves the detail pass out folds it into the base pass; detail_mean.py)")
        group.add_argument("--trim-vertex-light", action="store_true",
                           help="phase P1's equivalent (an internal note): each structure vertex's "
                                "pad word the drawn lightmap's colour at its lightmap coordinate times its shader's material "
                                "colour (P1K: 1RRRRRGGGGGBBBBB), its block flagged (0x80), for build.py "
                                "--far-vertex-light. Off: the pad words 0, as today")
        group.add_argument("--trim-base-mean", action="store_true",
                           help="phase P1 (an internal note): each environment shader's base map's "
                                "mean (with the effects tier's baked reflection tint) into its tag's second padding word, "
                                "for build.py --far-pass's far lightmap pass (base_mean.py). Off: no word; --far-pass then "
                                "draws every meshlet as today")
        group.add_argument("--trim-glow-bake", action="store_true",
                           help="the structure's static additive glows on walls baked into the lightmaps and left out "
                                "(glow_bake.py; phase N69)")
        group.add_argument("--trim-glow-invisible", action="store_true",
                           help="the structure's transparent pieces whose additive shader adds black at every texel "
                                "of its maps (the light emitters for the lightmaps: Carousel's and Damnation's cones, "
                                "the black and green lights) left out: the same picture (glow_bake.py; phase N69)")
        group.add_argument("--trim-glow-beams", action="store_true",
                           help="each still additive cone of the structure (two rings of 8 or more corners) drawn "
                                "as a frustum of every other corner, its rings' area kept: Carousel's 48 triangles "
                                "a cone 20 (glow_bake.py; phase N69)")
        group.add_argument("--trim-glow-hide", default=None, metavar="CLASSES",
                           help="SIZING ONLY (phase N69): these classes' pieces left out unbaked, comma-separated: a the "
                                "wall pieces, c those in the air, i the invisible, b the animated, v those seen by angle; hue, the "
                                "bake's clamp "
                                "keeping the glow's hue (PICTURES; glow_bake.py)")
        group.add_argument("--lightmap-atlas", type=_atlas_size, default=512, choices=(0, 64, 128, 256, 512, "exact"),
                           metavar="SIZE",
                           help="phase N70: each BSP's lightmap pages packed into atlases of at most SIZE a side, "
                                "each shader's materials on one atlas merged into one (lightmap_atlas.py; 512, the "
                                "default since 2026-11-09, the user's tier-2 choice; 0 off). exact (phase N81): "
                                "16-bit atlases of at most 512, no shared codebook: the pages at full size where, "
                                "the lightmaps grown by no more than --lightmap-atlas-allowance against the VQ "
                                "atlas, they merge as far as halved pages would; else halved")
        group.add_argument("--lightmap-atlas-allowance", type=int, default=136, metavar="KB",
                           help="phase N81: with --lightmap-atlas exact, the KB a BSP's lightmap video memory may "
                                "grow by against the VQ atlas (default 136)")
        group.add_argument("--lightmap-atlas-keep", type=float, default=None, metavar="DB",
                           help="phase N70: each page in a VQ atlas within DB of its own VQ's PSNR (default: only the "
                                "30 dB floor)")
        group.add_argument("--no-campaign-surface-masks", action="store_true",
                           help="BISECTING (phase CM4-M): a campaign map's subclusters keep their surface indices; by "
                                "default their masks are written in their place (surface_masks.py), and the campaign "
                                "program (build.py --campaign-surface-masks) reads them. Needs the build's "
                                "--no-campaign-surface-masks too")
        group.add_argument("--no-trim-th-tables", action="store_true",
                           help="BISECTING (phase CM4-T): a campaign BSP's hidden transparent pieces' tables are not "
                                "written into its pathfinding_edges[] block (th_tables.py; on by default for campaign "
                                "maps, never written for multiplayer ones)")
        group.add_argument("--trim-write-map", type=Path, default=None, metavar="OUT.map",
                           help="also write the trimmed map, for the game's loader as it is")

    def convert(self, xmap, options) -> Result:
        if xmap.relinked:
            # (the walk needs the map as the Xbox linked it)
            from ..xbox_map import XboxMap
            xmap = XboxMap(xmap.path)
        # port: (phase BLD) the map a tree without the redesigns' atlases bakes them from (fp_redesign.atlas_file)
        from .. import fp_redesign as _fp_redesign
        _fp_redesign.use_map(xmap.path)
        atlas_report = None
        far_spec = None
        if getattr(options, "trim_far_versions", False):
            from .. import far_versions
            far_spec = far_versions.load(xmap.name)
            if far_spec is not None and getattr(options, "trim_far_versions_back", False):
                far_spec = dict(far_spec, drop_back=True)
            if far_spec is not None and getattr(options, "trim_far_versions_pixels", 0.0) > 0:
                far_spec = dict(far_spec, pixels=options.trim_far_versions_pixels)
            if far_spec is not None and getattr(options, "trim_far_versions_one_pass", False):
                far_spec = dict(far_spec, one_pass=True)
            if far_spec is not None and getattr(options, "trim_far_versions_strips", False):
                far_spec = dict(far_spec, keep=[])
        if getattr(options, "trim_far_structure", 0.0) > 0:
            from .. import far_versions
            far_spec = dict(far_versions.ZONES_SPEC, distance=options.trim_far_structure)
        if getattr(options, "trim_far_versions", False) or getattr(options, "trim_far_structure", 0.0) > 0:
            from .. import far_versions
            far_versions.FAR_RECORDS.clear()
            far_versions.FAR_SURFACES.clear()
            # (the lightmap tags' bitmap slots as the Xbox linked them: the atlas leaves the ones it frees)
            far_capacity = {tag.index: struct.unpack_from("<i", xmap.data, tag.offset + 0x60)[0]
                            for tag in xmap.tags_of("bitm")}
        if options.lightmap_atlas:
            from .. import lightmap_atlas
            exact = options.lightmap_atlas == "exact"
            xmap, atlas_report = lightmap_atlas.apply(xmap, 512 if exact else options.lightmap_atlas,
                                                      baked_lightmap_patches(xmap, options),
                                                      log=lambda line: print(f"trim: {line}"),
                                                      keep=options.lightmap_atlas_keep, exact=exact,
                                                      allowance=options.lightmap_atlas_allowance * 1024)
        if getattr(options, "trim_fold_fixtures", False):
            # (phase FS: after the atlas, whose lightmap coordinates the lamps take; before the walk)
            from .. import fixtures_fold
            xmap, _ = fixtures_fold.fold(xmap, log=lambda line: print(f"trim: {line}"),
                                         cones_together=options.trim_fold_cones == "one")
        far_report = None
        if far_spec and far_spec.get("mode") != "zones":
            # (phase BAE: after the atlas and the fixtures, whose lightmaps the bake samples; before the walk)
            xmap, far_report = far_versions.apply(xmap, far_spec, far_capacity, log=lambda line: print(f"trim: {line}"))
        redesign_atlases = {}
        if options.no_trim_fp_redesign:
            options.trim_fp_redesign = False
        if options.trim_fp_redesign:
            # (phase FPR: the redesigned first persons' atlases' pixels in the map, before the walk: fp_redesign.py)
            from .. import fp_redesign
            if not options.trim_fp_quarter or (options.trim_fp_baked or "on") != "on":
                raise SystemExit("--trim-fp-redesign needs --trim-fp-quarter and the bake on")
            xmap, redesign_atlases = fp_redesign.stage(xmap, fp_redesign.load(options.trim_fp_arms,
                                                                             options.trim_fp_redesign_skip,
                                                                             options.trim_fp_redesign_live_1view,
                                                                             options.trim_fp_redesign_xbox_parts,
                                                                             options.trim_fp_redesign_1view_alt,
                                                                             options.trim_fp_redesign_range),
                                                       fp_redesign.LEVELS if options.trim_fp_eighth else ("1", "2"),
                                                       options.trim_fp_redesign_store)
        screens = {}
        if options.trim_fp_redesign and options.trim_fp_screens_opaque:
            # (phase FPS: each redesign's screens' composite texture, its pixels in the map as the atlases' are)
            from .. import fp_redesign, fp_screens
            screens = fp_screens.plan(xmap, fp_redesign.load(options.trim_fp_arms, options.trim_fp_redesign_skip,
                                                             options.trim_fp_redesign_live_1view,
                                                             options.trim_fp_redesign_xbox_parts,
                                                             options.trim_fp_redesign_1view_alt,
                                                             options.trim_fp_redesign_range),
                                      fp_screens.parse(options.trim_fp_screens_opaque),
                                      fp_redesign.LEVELS if options.trim_fp_eighth else ("1", "2"))
            xmap, screens_atlases = fp_screens.stage(xmap, screens)
            for model, entry in screens.items():
                entry["atlases"] = {level: screens_atlases[(model, level)] for level in entry["levels"]}
        tp_entries, tp_atlases = [], {}
        if options.trim_tp_redesign:
            # (phase WM, W5r: the third person's atlases' pixels in the map, before the walk)
            from .. import fp_redesign
            tp_entries = fp_redesign.third_person(options.trim_tp_redesign)
            xmap, tp_atlases = fp_redesign.stage_third_person(xmap, tp_entries)
        sway_plan = None
        if getattr(options, "trim_static_sway", False):
            # (phase AS: the swaying scenery's animation dropped, and its model one node where nothing else uses the
            # nodes, in the map's bytes before the walk: static_sway.py)
            from .. import static_sway
            xmap, sway_plan = static_sway.stage(xmap, log=print)
        pine_plan = None
        if getattr(options, "trim_pine_far", False):
            # (phase PF2: the pines' far-level picture in the map, before the walk: pine_far.py)
            from .. import pine_far
            if not options.trim_far:
                raise SystemExit("--trim-pine-far needs --trim-far")
            xmap, pine_plan = pine_far.stage(xmap, log=print)
        if far_spec and far_spec.get("mode") == "zones":
            # (phase G1F: after the stages that append pixels too, so the BSP it moves is the file's last bytes and
            # trimmed_map can put it in the tag data's unused tail when the file would pass the cache file's size)
            xmap, far_report = far_versions.apply(xmap, far_spec, far_capacity, log=lambda line: print(f"trim: {line}"))
        walk = tag_walk.walk(xmap)
        rebuild = Rebuild(xmap, walk)
        trimmer = Trimmer(xmap, walk, rebuild)
        cut_stats = None
        if options.trim_cut_weapons:
            cut = cut_weapon_models(xmap, walk, [name.replace("_", " ") for name in options.trim_cut_weapons.split(",") if name])
            trimmer.cut_models = {model.offset for model in cut}
            cut_stats = sorted(model.name for model in cut)
        if atlas_report and any("atlases" in entry for entry in atlas_report["bsps"]):
            trimmer.lightmaps_prebaked = True
        candidates = {
            "compressed-prefix": trimmer.compressed_prefix(False),
            "lod=2 (medium)": trimmer.lod(2, False),
            "lod=3 (high)": trimmer.lod(3, False),
            "script-nodes=256": trimmer.script_nodes(256, False),
            "detail-objects": trimmer.detail_objects(False),
            "animations": trimmer.animations(options, False),
        }
        chosen = TRIM_BITS["lightmap-atlas"] if trimmer.lightmaps_prebaked else 0
        if options.trim_compressed_prefix:
            trimmer.compressed_prefix(True)
            chosen |= TRIM_BITS["compressed-prefix"]
        far_stats = {}
        far, fp_quarter = tiers.far_settings(options)
        if fp_quarter and fp_quarter.get("redesign"):
            fp_quarter = dict(fp_quarter, redesign_atlases=redesign_atlases, screens=screens)
        if far and tp_entries:
            far = dict(far, third_person={entry["model"]: (entry, tp_atlases.get((entry["model"], entry["variant"])))
                                          for entry in tp_entries})
        if far and pine_plan:
            far = dict(far, pine=pine_plan)
        if far or fp_quarter:
            tiers.far_geometry(trimmer, far, fp_quarter, far_stats)
            chosen |= TRIM_BITS["lod"] | TRIM_BITS["far"]
        elif options.trim_lod is not None and options.trim_lod < 4:
            trimmer.lod(options.trim_lod, True)
            chosen |= TRIM_BITS["lod"]
        if options.trim_script_nodes is not None:
            trimmer.script_nodes(options.trim_script_nodes, True)
            chosen |= TRIM_BITS["script-nodes"]
        if options.trim_detail_objects:
            trimmer.detail_objects(True)
            chosen |= TRIM_BITS["detail-objects"]
        if options.trim_animations:
            trimmer.animations(options, True)
            chosen |= TRIM_BITS["animations"]
        fp_stats, tier_stats = {}, {}
        tier_ratio = tiers.model_ratio(getattr(options, "model_tier", None) or getattr(options, "tier", "xbox"))
        if tier_ratio:
            candidates[f"tier-models={tier_ratio:g}"] = trimmer.fp_triangles(
                tier_ratio, getattr(options, "model_max_error", None) or tiers.MODEL_MAX_ERROR, True, tier_stats,
                first_person=False)
            chosen |= TRIM_BITS["tier-models"]
        if tiers.far_trim(trimmer, options, far_stats):
            chosen |= TRIM_BITS["tier-models"]
        effects_stats = {}
        effects = tiers.effects(options)
        if effects["particle_counts"]:
            trimmer.effect_particle_counts(effects["particle_counts"], True, effects_stats)
            chosen |= TRIM_BITS["tier-effects"]
        if effects["reflections"] != "pass":
            trimmer.reflections_off(True, effects_stats, baked=effects["reflections"] == "baked",
                                    strength=effects["bake_strength"])
            chosen |= TRIM_BITS["tier-effects"]
        # (phase VIS: each model shader's masks over its own triangles, measured here on the source map and kept in
        # its reserved bytes for the materials plug-in: materials.py, measure_model_masks)
        masks = materials.measure_model_masks(trimmer.xmap)
        for index, (third, fourth) in masks.items():
            trimmer.rebuild.patch(0, trimmer.tag_offset(trimmer.xmap.tags[index].offset + materials.MASKS_OFFSET),
                                  materials.masks_record(third, fourth))
        effects_stats["model_masks"] = len(masks)
        if options.trim_glow_bake or options.trim_glow_hide or options.trim_glow_beams or options.trim_glow_invisible:
            trimmer.glow_bake(True, effects_stats, options.trim_glow_hide or "", bake=options.trim_glow_bake,
                              beams=options.trim_glow_beams, invisible=options.trim_glow_invisible)
            chosen |= TRIM_BITS["glow-bake"]
        if options.trim_fp_triangles is not None and 0 < options.trim_fp_triangles < 1:
            # (measured only when chosen: the simplification takes seconds)
            candidates[f"fp-triangles={options.trim_fp_triangles:g}"] = trimmer.fp_triangles(
                options.trim_fp_triangles, options.trim_fp_max_error, True, fp_stats)
            chosen |= TRIM_BITS["fp-triangles"]

        geometry_stats = {}
        kinds = {kind for kind in options.trim_geometry.split(",") if kind and kind != "none"}
        geometry.SKY_MESHLET_VERTICES = options.trim_sky_meshlet_vertices
        geometry.SKY_SUBDIVIDE = options.trim_sky_subdivide
        geometry.SKY_DISC_EDGE = options.trim_sky_disc_edge
        geometry.SHARED_POSITIONS = options.geom_shared_positions
        geometry.VERTEX_LIGHT = options.trim_vertex_light
        geometry.FP_FACING = fp_pose.typical_eyes(xmap) if options.trim_fp_facing else None
        geometry.FP_DARK = fp_dark.Marker(xmap) if options.trim_fp_dark else None
        geometry.FP_UNSEEN = fp_unseen.Unseen(xmap, options.trim_fp_unseen == "on", options.trim_fp_unseen == "count-frames") if options.trim_fp_unseen else None
        if geometry.FP_UNSEEN is None and options.trim_fp_redesign:
            # (phase FPR: the redesigned weapons' triangles no pose shows left out, theirs only: fp_unseen.py)
            geometry.FP_UNSEEN = fp_unseen.Unseen(xmap, only_redesign=True)
        geometry.MERGE = getattr(options, "trim_meshlet_merge", False)
        geometry.MERGE_STATS.clear()
        geometry.PIECES = None
        pieces_maps = {name for name in options.trim_geom_pieces.split(",") if name and name != "none"}
        if pieces_maps and ("all" in pieces_maps or xmap.name in pieces_maps) and "structure" in kinds:
            marks = getattr(trimmer, "surface_marks", None)
            # (phase BAE: a far version's replaced surfaces are shown or not on their own, by the view's eye: each
            # version's a mark of its own in the signatures, so no piece holds them with others)
            from .. import far_versions
            far_marks = far_versions.signature_marks()
            if far_marks:
                marks = {region: dict(by) for region, by in (marks or {}).items()}
                for region, by in far_marks.items():
                    into = marks.setdefault(region, {})
                    for surface, bit in by.items():
                        into[surface] = into.get(surface, 0) | bit
            signatures, surface_counts = geometry.subcluster_signatures(trimmer.xmap, marks)
            # (phase BAE: a far version's surfaces are in no subcluster, so the walk never meets them)
            from .. import far_versions
            surface_counts = {region: count - far_versions.FAR_SURFACES.get(region, 0)
                              for region, count in surface_counts.items()}
            geometry.PIECES = {region: by for region, by in signatures.items()
                               if surface_counts[region] <= geometry.PIECES_SURFACES_MOST}
            geometry.PIECES_STATS.clear()
            for region, count in surface_counts.items():
                print(f"trim: geom-pieces: {xmap.name} bsp {region - 1}: {count} surfaces, "
                      f"{len(set(signatures[region].values()))} signatures"
                      f"{'' if region in geometry.PIECES else ' (over the view limit: not cut)'}")
        from .. import standins
        standins.STANDINS = standins.load(xmap.name) if options.trim_standins == "on" else {}
        if standins.STANDINS:
            print(f"trim: stand-ins: {xmap.name}: {len(standins.STANDINS['touched'])} triangles, "
                  f"{len(standins.STANDINS['collapses'])} collapses (standins/{xmap.name}.json)")
        if kinds:
            candidates["geometry"] = trimmer.geometry(kinds, True, geometry_stats)
            chosen |= TRIM_BITS["geometry"]
            if geometry.SKY_SUBDIVIDE_STATS:
                geometry_stats["sky_subdivide"] = dict(geometry.SKY_SUBDIVIDE_STATS)
                print("trim: sky subdivided: " + "; ".join(
                    f"{name.split(chr(92))[-1]} {before} -> {after} triangles ({largest} degrees, n {n})"
                    for name, (before, after, largest, n) in geometry.SKY_SUBDIVIDE_STATS.items()))
            if geometry.SKY_DISC_EDGE and geometry.SKY_DISC_STATS:
                geometry_stats["sky_disc_edge"] = dict(geometry.SKY_DISC_STATS)
                print("trim: sky disc edge: " + "; ".join(
                    f"{name.split(chr(92))[-1]} {before} -> {after} triangles"
                    for name, (before, after) in geometry.SKY_DISC_STATS.items()))
            if geometry.FP_UNSEEN:
                print("trim: " + geometry.FP_UNSEEN.summary())
                geometry_stats["fp_unseen"] = geometry.FP_UNSEEN.rows
            if geometry.FP_DARK:
                stats = geometry.FP_DARK.stats
                print(f"trim: fp dark: {stats['marked_parts']} of {stats['parts']} first-person blocks marked, "
                      f"{stats['rows']} (graph, animation) rows, {stats['marked_meshlets']} dark meshlets; "
                      f"{fp_dark.TOTALS['tables']} tables, {fp_dark.TOTALS['bytes']} bytes")
            if geometry.MERGE and geometry.MERGE_STATS:
                stats = geometry.MERGE_STATS
                # (blocks_of ran once to measure and once to apply when the trim's stats ask: the counts are the last run's)
                geometry_stats["meshlet_merge"] = dict(stats)
                print(f"trim: meshlet-merge: {xmap.name}: {stats['before']} meshlets -> {stats['after']}, vertices "
                      f"{stats['vertices_before']} -> {stats['vertices_after']}")
            if geometry.PIECES is not None:
                piece_stats = dict(geometry.PIECES_STATS)
                geometry_stats["pieces"] = piece_stats
                print(f"trim: geom-pieces: {xmap.name}: {piece_stats.get('meshlets', 0)} meshlets: "
                      f"{piece_stats.get('cut', 0)} cut, {piece_stats.get('whole', 0)} of one signature, "
                      f"{piece_stats.get('kept_most', 0) + piece_stats.get('kept_room', 0)} kept whole "
                      f"(over {geometry.PIECES_MOST} pieces {piece_stats.get('kept_most', 0)}, the room "
                      f"{piece_stats.get('kept_room', 0)}); {piece_stats.get('pieces', 0)} pieces; strip indices "
                      f"{piece_stats.get('indices_before', 0)} -> {piece_stats.get('indices_after', 0)}; the tables "
                      f"{piece_stats.get('table_bytes', 0)} bytes")

        th_written = {}
        if xmap.map_type == xbox_map.MAP_TYPE_CAMPAIGN and not options.no_trim_th_tables:
            # (phase CM4-T: the campaign's BSPs carry the hidden transparent pieces' tables, in pathfinding_edges[]:
            # th_tables.py; on by default, --no-trim-th-tables bisects. Multiplayer maps are converted as before)
            from .. import th_tables
            th_written = th_tables.stage(trimmer.xmap, rebuild, walk, log=lambda line: print(line))

        # (phase CM4-M: a campaign map's subclusters' surface masks, the last edit of its BSPs; a glow bake's marked
        # references are the multiplayer scenes', so a map trimmed with one is left alone)
        masks_report = None
        if (getattr(xmap, "map_type", None) == xbox_map.MAP_TYPE_CAMPAIGN and not getattr(options, "no_campaign_surface_masks", False) and
                not (options.trim_glow_bake or options.trim_glow_hide or options.trim_glow_beams or
                     options.trim_glow_invisible)):
            from .. import surface_masks
            masks_report = surface_masks.apply(rebuild, log=lambda line: print(f"trim: {line}"))
        tag_cache_size = options.trim_tag_cache_size or capacity_value("HALO_PORT_TAG_CACHE_SIZE")
        tag_cache = xbox_map.tag_cache_base(tag_cache_size)
        # laid out once to learn the sizes; then the scenario's BSP references
        # get the BSPs' new sizes, and it is linked
        sizes = [len(region) for region in rebuild.build(lambda index, size: 0).regions]
        scenario = xmap.tags[xmap.scenario_index & 0xFFFF]
        for index, reference in enumerate(xmap.block(scenario.offset + SCENARIO_STRUCTURE_BSPS, 0x20)):
            rebuild.patch(0, reference + 4 - xmap.tag_data_offset, struct.pack("<i", sizes[index + 1]))
        # (each sky's mean colour into the padding of its tag: the game never reads struct sky's offsets 0x20..0x57;
        # sky_mean.py, render_sky.c's clear where the rays left a view's sky out)
        from .. import sky_mean
        sky_lines = []
        for sky, word, line in sky_mean.sky_means(xmap):
            if word:
                rebuild.patch(0, sky.offset - xmap.tag_data_offset + sky_mean.SKY_MEAN_OFFSET, struct.pack("<I", word))
            sky_lines.append(line)
        for line in sky_lines:
            print(f"trim: sky mean colour: {line}")
        if options.trim_detail_mean:
            # (each environment shader's detail map's mean into its tag's padding: the 3-4-view cut that leaves the
            # detail pass out, an internal note cut 3; detail_mean.py)
            from .. import detail_mean
            for shader, word, line in detail_mean.detail_means(xmap):
                if word:
                    rebuild.patch(0, shader.offset - xmap.tag_data_offset + detail_mean.SENV_DETAIL_MEAN_OFFSET,
                                  struct.pack("<I", word))
                print(f"trim: detail mean: {line}")
        if options.trim_base_mean:
            # (phase P1: each environment shader's base map's mean into its tag's second padding word; base_mean.py)
            from .. import base_mean
            for shader, word, line in base_mean.base_means(xmap, trimmer.base_bakes):
                if word:
                    rebuild.patch(0, shader.offset - xmap.tag_data_offset + base_mean.SENV_BASE_MEAN_OFFSET,
                                  struct.pack("<I", word))
                print(f"trim: base mean: {line}")
        bases = link(xmap, walk, sizes, tag_cache, tag_cache_size)
        built = rebuild.build(lambda index, size: bases[index])

        table_offset = HEADER.size
        offset = align(table_offset + BSP.size * (len(built.regions) - 1))
        blobs = []

        def place(data: bytes) -> int:
            nonlocal offset
            at = offset
            blobs.append((at, data))
            offset = align(offset + len(data))
            return at

        header_data = bytearray(xmap.data[:HEADER_SIZE])
        struct.pack_into("<i", header_data, 0x14, len(built.regions[0]))
        cache_header = place(bytes(header_data))
        tag_data = place(built.regions[0])
        table = bytearray()
        for region, data, base in zip(walk.regions[1:], built.regions[1:], built.bases[1:]):
            table += BSP.pack(place(data), len(data), base, region.file_offset)
        out = bytearray(HEADER.pack(built.bases[0], cache_header, HEADER_SIZE, tag_data, len(built.regions[0]),
                                    len(built.regions) - 1, table_offset, chosen))
        out += table
        for at, data in blobs:
            out += bytes(at - len(out))
            out += data
        if options.trim_write_map:
            options.trim_write_map.write_bytes(trimmed_map(xmap, walk, built, trimmer.pixel_patches))

        before = walk.regions[0].size + max((r.size for r in walk.regions[1:]), default=0)
        after = len(built.regions[0]) + max((len(r) for r in built.regions[1:]), default=0)
        report = {
            "tag_data": [walk.regions[0].size, len(built.regions[0])],
            "bsps": [[r.size, len(d)] for r, d in zip(walk.regions[1:], built.regions[1:])],
            "resident": [before, after], "needs": needs([len(region) for region in built.regions]),
            "linked_to": built.bases[0], "tag_cache": [tag_cache, tag_cache_size],
            "pointers_moved": built.moved, "sky_means": sky_lines,
            "stray_pointers": len(rebuild.stray), "candidates": candidates, "chosen": chosen,
        }
        if atlas_report:
            report["lightmap_atlas"] = atlas_report
        if sway_plan:
            report["static_sway"] = {
                "sceneries": [scenery.name for scenery, _, _ in sway_plan["sceneries"]],
                "one_node": [model.name for model, _ in sway_plan["one_node"].values()],
                "kept_nodes": sway_plan["kept_nodes"], "refused": sway_plan["refused"],
                "vertices": sway_plan["vertices"]}
        if far_report:
            report["far_versions"] = far_report
        if masks_report:
            report["surface_masks"] = masks_report
        if cut_stats is not None:
            report["cut_weapons"] = cut_stats
        if fp_stats:
            report["fp_triangles"] = fp_stats
        if geometry_stats:
            report["geometry"] = geometry_stats
        if far_stats:
            report["far_models"] = far_stats
        if tier_stats:
            report["tier_models"] = tier_stats
            report["tier"] = options.tier
        if effects_stats:
            report["tier_effects"] = dict(effects_stats, effects_tier=effects["name"])
        names = [name for name, bit in TRIM_BITS.items() if chosen & bit]
        if fp_stats:
            totals = [sum(entry[key][side] for entry in fp_stats.values())
                      for key in ("triangles", "strip", "vertices") for side in (0, 1)]
            names[names.index("fp-triangles")] = (
                f"fp-triangles ({len(fp_stats)} models: triangles {totals[0]} -> {totals[1]}, strip indices "
                f"{totals[2]} -> {totals[3]}, vertices {totals[4]} -> {totals[5]})")
        return Result(pad(out), count=len(built.regions) - 1, flags=chosen, report=report,
                      summary=f"{', '.join(names) or 'nothing'} trimmed: resident {before / 1048576:.2f} -> "
                              f"{after / 1048576:.2f} MB, linked at {built.bases[0]:#x}, {built.moved} pointers; "
                              "candidates (MB): " + ", ".join(f"{k} {v / 1048576:.2f}" for k, v in candidates.items()))

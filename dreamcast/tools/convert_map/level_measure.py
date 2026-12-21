"""How small a campaign mission's BSPs and tag data can get with compression
that doesn't change gameplay: each compression encoded, decoded back and
checked, and its size measured.

    convert_map level-measure MAP... [--json OUT] [--markdown] [--trim-lod N] [--no-animations]
                                     [--available BYTES]

MAP is an Xbox map, packed as on the disc or unpacked. The parts and their
tags are split_measure.py's (the trims applied: the LOD cap, 256 free script
nodes, the encoded animations, no detail objects). On top of them, per BSP:

1. **Render vertices, quantised**, in two layouts:
   - cluster meshlets: each cluster's surfaces, material by material, in
     runs of up to 256 vertices with their own 8-bit triangles;
   - vertex chunks: each material's vertices in their own order, 256 to a
     chunk (vertex i is chunk i >> 8), the triangles left as the
     structure's surfaces.
   A vertex is 20 bytes (12 without a lightmap): its position as three
   16-bit offsets on a 2^-10 world unit grid from the run's origin (the same
   grid everywhere, so a shared position lands on the same point: no
   cracks), the normal octahedral in 8+8 bits, the texture coordinates as
   two 16-bit offsets on a 2^-12 grid (2^-11 or 2^-10 for a run whose span
   needs it), the lightmap coordinates (already 16-bit: kept exactly) and
   the incident radiosity vector (kept exactly: object_lights.c reads it).
   Binormal and tangent are dropped: only the device's vertex programs read
   them (bump, specular, dynamic lights). A run whose positions or
   coordinates don't fit keeps floats for them. Every run is written to
   bytes and read back, and each vertex (each triangle corner, for the
   meshlets) compared with the map's.
2. **Render streaming.** Each cluster's render bytes (its meshlets, or the
   distinct chunks its surfaces use); the largest potentially visible set
   (over a cluster's PVS row) and the largest union of two neighbouring
   clusters' sets (a portal crossing: what a cache holds while it moves),
   and what stays resident.
3. **Collision, exactly.** Every block of the collision BSP, column by
   column, each index at the narrowest whole-byte width its count allows
   (flag bit and NONE kept), the planes' and 2D planes' normals through a
   palette when that is smaller (each plane keeps its own index: the
   collision code compares plane indices, so planes with equal values are
   not merged). Every block is packed, unpacked, re-laid as the game's
   struct and compared byte for byte with the map's.
4. **The rest of the BSP**, block by block, with what reads each one and
   what narrows exactly.

Per part (split_measure's single-BSP parts) the tag data reductions:
- sounds: the permutations slimmed to the fields the game reads (52 of
  124 bytes), and the lip-sync (mouth) data out of resident memory, read
  with the samples (a window of four of the largest kept);
- models: the kept geometry's vertices at 16 bytes (16-bit positions in the
  model's box, octahedral normals; texture coordinates, nodes and weights
  exact), measured per model;
- collision models: the same exact packing as the BSPs' collision;
- the scenario cut to the part's placements, encounters, command lists,
  scripts, conversations, cutscene flags and camera points, and its script
  nodes to those its scripts reach (scripts spanning parts stay);
- tag names: kept only for the tags the game looks up by name.
"""

import json
import math
import struct
import time
from collections import Counter, defaultdict

from . import split_measure, tag_walk
from .plugins import trim as trim_plugin
from .xbox_map import group_name

MB = 1048576.0
# What a campaign mission's tag data and loaded BSP share on a stock 16 MB
# console (an internal note, "The campaign's tag budget, re-derived
# (2026-10-20)"): the campaign program's tag cache starts at 0x8C755000
# (its image ends at 0x8C41E8A8, its game state 0x32D000 at 0x8C428000) and
# the KOS heap and the 64 KB kernel stack fill the rest to 0x8D000000, so
# 0x8CFF0000 - 0x8C755000 = 9,023,488 bytes less the heap of 2.75 MiB.
CAMPAIGN_TAG_CACHE_BASE, CAMPAIGN_HEAP_END = 0x8C755000, 0x8CFF0000
CAMPAIGN_HEAP = int(2.75 * MB)
DEFAULT_AVAILABLE = CAMPAIGN_HEAP_END - CAMPAIGN_TAG_CACHE_BASE - CAMPAIGN_HEAP   # 5.86 MiB
OLD_AVAILABLE = int(5.51 * MB)           # 2026-10-17's: the image and fixed base before the two discs split

# ---------- structure_bsp (structure_bsp_definitions.h)
SBSP_COLLISION_BSP = 0xB0
SBSP_SURFACES, SURFACE_SIZE = 0xF8, 6
SBSP_LIGHTMAPS, LIGHTMAP_SIZE, LIGHTMAP_MATERIALS = 0x104, 0x20, 0x14
MATERIAL_SIZE = 0x100
MATERIAL_FIRST_SURFACE, MATERIAL_SURFACE_COUNT = 0x14, 0x18
MATERIAL_VERTEX_COUNT, MATERIAL_LIGHTMAP_VERTEX_COUNT = 0xB4, 0xC8
MATERIAL_UNCOMPRESSED, MATERIAL_COMPRESSED = 0xD8, 0xEC
SBSP_CLUSTERS, CLUSTER_SIZE = 0x134, 0x68
CLUSTER_SUBCLUSTERS, SUBCLUSTER_SIZE, SUBCLUSTER_SURFACES = 0x34, 0x24, 0x18
SBSP_CLUSTER_DATA = 0x140
SBSP_CLUSTER_PORTALS, CLUSTER_PORTAL_SIZE = 0x154, 0x40
SBSP_LEAVES, SBSP_SURFACE_REFERENCES = 0xE0, 0xEC
VERTEX = struct.Struct("<3f3I2f")         # environment_vertex_compressed, 32
LIGHTMAP_VERTEX = struct.Struct("<Ihh")   # environment_lightmap_vertex_compressed, 8

# ---------- collision_bsp (collision_bsp_definitions.h, bsp3d.h, bsp2d.h)
# name, field, element size, layout; each column: kind (index, unsigned,
# float, raw)
COLLISION_BLOCKS = [
    ("bsp3d nodes", 0x00, 12, "<iii", ("index", "index", "index")),
    ("planes", 0x0C, 16, "<4I", ("float", "float", "float", "float")),
    ("leaves", 0x18, 8, "<Hhi", ("unsigned", "index", "index")),
    ("bsp2d references", 0x24, 8, "<ii", ("index", "index")),
    ("bsp2d nodes", 0x30, 20, "<3Iii", ("float", "float", "float", "index", "index")),
    ("surfaces", 0x3C, 12, "<iiBBh", ("index", "index", "unsigned", "unsigned", "index")),
    ("edges", 0x48, 24, "<6i", ("index",) * 6),
    ("vertices", 0x54, 16, "<3Ii", ("float", "float", "float", "index")),
]
COLLISION_ELEMENT = 0x60

# ---------- models (model_definitions.h; trim.py's offsets)
MODEL_VERTEX = struct.Struct("<3f3I2h2Bh")    # model_vertex_compressed, 32
MODEL_MESHLET_VERTEX = 16                    # 3 x int16, oct 8:8, 2 x int16 uv, 2 nodes, int16 weight
MODEL_HEADER = 16                            # per part: its origin on the model's grid, the grid's exponent

# ---------- sounds (sound_definitions.h)
PERMUTATION_SIZE = 0x7C
# what the game reads of one: skip_fraction, gain, compression,
# next_permutation_index, the sound cache's runtime words (unknown0..3 and
# sample_buffer_size: xbox_sound_cache.c, dc_aica_sound.c), the samples'
# size, flags and file offset, the mouth data's size and address. Not read:
# the name (error messages only) and the subtitle data
PERMUTATION_SLIM = 4 + 4 + 2 + 2 + 20 + 12 + 8
MOUTH_WINDOW = 4          # speakers whose mouth data is loaded at once

# ---------- meshlets
POSITION_STEP = 2.0 ** -10        # world units (1 = 3.048 m): 2.98 mm, at most 1.49 mm off
UV_STEP = 2.0 ** -12
UV_SHIFTS = 2                     # a span too wide for 2^-12 tries 2^-11, then 2^-10
MESHLET_VERTICES = 256
MESHLET_HEADER = 32               # origin 3 x int32, uv origin 2 x int32, counts, material, flags, offset
SPAN = 65535
DIRECTORY_ENTRY = 8               # per cluster and material: first meshlet, count

# the game's readers of each BSP block, and what is done with it
BSP_BLOCKS = {
    "lightmaps[].materials[].compressed_vertex_data": (
        "renderer (dc_xbox_native.c environment path: position, normal, texcoord, lightmap uv; the device's "
        "vertex programs: all); structure_visibility.c, structures.c, object_lights.c (position, normal, "
        "texcoord, lightmap uv, incident radiosity)", "meshlets"),
    "collision_bsp": ("collision_bsp.c, bsp3d.c, bsp2d.c, collision_features.c, breakable_surfaces.c, "
                      "collisions.c (every block)", "packed exactly"),
    "collision_materials[]": ("collisions.c, physics.c, breakable_surfaces.c", "kept"),
    "surface_references[]": ("structures.c (object lighting: the surface under a point), structure_visibility.c "
                             "(structure_visibility_build_surfaces: dynamic lights, shadows)", "narrowed"),
    "leaves[]": ("players.c, objects.c, bipeds.c, scenario.c, aim_assist.c, collisions.c, structure_visibility.c, "
                 "structures.c (leaf to cluster)", "narrowed"),
    "nodes[]": ("structure_visibility.c (byte bounds per bsp3d node: dynamic lights, shadows)", "kept"),
    "surfaces[]": ("renderer, structure_visibility.c, structures.c, object_lights.c (the triangles)", "kept"),
    "clusters[].subclusters[].surface_indices[]": ("structure_visibility.c (the subclusters' surfaces)",
                                                   "narrowed"),
    "clusters[].subclusters[]": ("structure_visibility.c", "kept"),
    "clusters[]": ("structure_visibility.c, structures.c, scenario.c, sound code", "kept"),
    "clusters[].predicted_resources[]": ("predicted_resources.c, structures.c (texture and sound prefetch)",
                                         "kept"),
    "clusters[].portal_indices[]": ("structure_visibility.c, structures.c", "kept"),
    "clusters[].mirrors[]": ("structure_visibility.c, structure_render.c", "kept"),
    "clusters[].mirrors[].points[]": ("structure_visibility.c", "kept"),
    "cluster_data": ("the PVS: structure_bsp_get_cluster_pvs (visibility, players.c, objects.c, AI)", "kept"),
    "cluster_portals[]": ("structure_visibility.c, structures.c", "kept"),
    "cluster_portals[].vertices[]": ("structure_visibility.c", "kept"),
    "pathfinding_surfaces[]": ("ai/path.c, path_structure_bsp.c, path_smoothing.c", "kept"),
    "pathfinding_edges[]": ("no reader in the game", "dropped"),
    "lightmaps[].materials[]": ("renderer, structure_visibility.c, object_lights.c", "kept"),
    "lightmaps[]": ("renderer, object_lights.c", "kept"),
    "bsp vertex buffer objects": ("the device (D3D buffer objects)", "replaced by meshlets"),
    "bsp lightmap vertex buffer objects": ("the device (D3D buffer objects)", "replaced by meshlets"),
    "sound_cluster_data": ("structure_bsp_definitions.c (AI and game_sound.c sound distances)", "kept"),
    "weather_palette[]": ("weather_particle_systems.c", "kept"),
    "weather_polyhedra[]": ("weather_particle_systems.c", "kept"),
    "fog_planes[]": ("structures.c, collisions.c, scenario.c", "kept"),
    "fog_planes[].vertices[]": ("structures.c", "kept"),
    "fog_regions[]": ("structures.c", "kept"),
    "fog_palette[]": ("structures.c", "kept"),
    "background_sound_palette[]": ("sound code", "kept"),
    "sound_environment_palette[]": ("sound code", "kept"),
    "runtime_decals[]": ("structure_runtime_decals.c", "kept"),
    "lens_flares[]": ("rasterizer_lights.c, structure_lens_flares.c", "kept"),
    "lens_flare_markers[]": ("rasterizer_lights.c", "kept"),
    "breakable_surfaces[]": ("breakable_surfaces.c, collision_bsp.c, AI", "kept"),
    "markers[]": ("scripts", "kept"),
    "detail_object_data[]": ("dropped by the trim", "dropped"),
}


def u32(data, offset):
    return struct.unpack_from("<I", data, offset)[0]


class Reader:
    """a region's (the tag data's or a BSP's) addresses to file offsets"""

    def __init__(self, data, region):
        self.data, self.region = data, region

    def at(self, address, size=1):
        if not self.region.contains(address, max(size, 1)):
            return None
        return self.region.file_offset + address - self.region.base

    def block(self, header, element_size):
        count, address = struct.unpack_from("<iI", self.data, header)
        if count <= 0:
            return 0, None
        start = self.at(address, count * element_size)
        return (count, start) if start is not None else (0, None)

    def tag_data(self, header):
        size, = struct.unpack_from("<i", self.data, header)
        address = u32(self.data, header + 12)
        if size <= 0:
            return 0, None
        start = self.at(address, size)
        return (size, start) if start is not None else (0, None)


def bsp_root(data, region):
    return region.file_offset + u32(data, region.file_offset) - region.base


# ---------- exact column packing

def width_of(values, kind):
    """the narrowest whole-byte width and the coding that holds every value
    of a column exactly: 'u' plain (all-ones is NONE when the column has
    one), 'f' the flag bit kept (a leaf or a negated plane)"""
    if kind == "unsigned":
        top = max(values, default=0)
        for w in (1, 2, 3, 4):
            if top < 1 << (8 * w):
                return w, "u"
    flagged = any(v < -1 for v in values)
    top = max((v & 0x7FFFFFFF for v in values if v != -1), default=0)
    for w in (1, 2, 3):
        limit = (1 << (8 * w - 1)) - 1 if flagged else (1 << (8 * w)) - 1
        if top < limit:
            return w, "f" if flagged else "u"
    return 4, "raw"


def encode_column(values, w, coding):
    if coding == "raw":
        return struct.pack(f"<{len(values)}i", *values) if values and isinstance(values[0], int) else b""
    out = bytearray()
    full = (1 << (8 * w)) - 1
    for v in values:
        if v == -1:
            code = full
        elif coding == "f":
            code = (v & 0x7FFFFFFF) | ((1 << (8 * w - 1)) if v < 0 else 0)
        else:
            code = v
        out += code.to_bytes(w, "little")
    return bytes(out)


def decode_column(blob, count, w, coding, unsigned=False):
    if coding == "raw":
        return list(struct.unpack(f"<{count}i", blob[:count * 4]))
    full = (1 << (8 * w)) - 1
    sign = 1 << (8 * w - 1)
    out = []
    for i in range(count):
        code = int.from_bytes(blob[i * w:(i + 1) * w], "little")
        if code == full and not unsigned:
            out.append(-1)
        elif coding == "f" and code & sign:
            out.append((code & ~sign) - 0x80000000)
        else:
            out.append(code)
    return out


def align4(n):
    return (n + 3) & ~3


def pack_rows(rows, fmt, kinds, palette_groups=()):
    """rows (tuples of the layout fmt) packed column by column; the float
    columns raw (their bits), or, for palette_groups (column index tuples),
    through a palette of the distinct tuples with an index column. Returns
    (bytes, decode()) where decode gives the rows back"""
    count = len(rows)
    columns = list(zip(*rows)) if rows else [()] * len(kinds)
    parts, plan = [], []
    grouped = {i for group in palette_groups for i in group}
    for group in palette_groups:
        keys = [tuple(row[i] for i in group) for row in rows]
        palette = {}
        index = [palette.setdefault(k, len(palette)) for k in keys]
        w, coding = width_of(index, "unsigned")
        table = b"".join(struct.pack(f"<{len(group)}I", *k) for k in palette)
        blob = encode_column(index, w, coding)
        parts += [table, blob]
        plan.append(("palette", group, len(palette), w, coding, len(table), len(blob)))
    for i, kind in enumerate(kinds):
        if i in grouped:
            continue
        values = list(columns[i])
        if kind == "float":
            blob = struct.pack(f"<{count}I", *values)
            plan.append(("float", i, 4, len(blob)))
        else:
            w, coding = width_of(values, kind)
            if coding == "raw":
                blob = struct.pack(f"<{count}i", *values)
            else:
                blob = encode_column(values, w, coding)
            plan.append(("column", i, w, coding, kind, len(blob)))
        parts.append(blob)
    packed = b"".join(p + b"\0" * (align4(len(p)) - len(p)) for p in parts)

    def decode():
        out_columns = [None] * len(kinds)
        at = 0
        for step in plan:
            if step[0] == "palette":
                _, group, entries, w, coding, table_size, blob_size = step
                table = list(struct.iter_unpack(f"<{len(group)}I", packed[at:at + table_size]))
                at += align4(table_size)
                index = decode_column(packed[at:at + blob_size], count, w, coding, unsigned=True)
                at += align4(blob_size)
                for j, column in enumerate(group):
                    out_columns[column] = [table[k][j] for k in index]
            elif step[0] == "float":
                _, column, _, size = step
                out_columns[column] = list(struct.unpack(f"<{count}I", packed[at:at + size]))
                at += align4(size)
            else:
                _, column, w, coding, kind, size = step
                out_columns[column] = decode_column(packed[at:at + size], count, w, coding,
                                                    unsigned=kind == "unsigned")
                at += align4(size)
        return list(zip(*out_columns)) if count else []

    return packed, decode, plan


def pack_collision(data, reader, element):
    """one collision_bsp packed exactly: per block its count, bytes in the
    map, bytes packed, how, and whether it unpacked to the same bytes"""
    out = {}
    for name, field, size, fmt, kinds in COLLISION_BLOCKS:
        count, start = reader.block(element + field, size)
        original = data[start:start + count * size] if count else b""
        rows = list(struct.iter_unpack(fmt, original)) if count else []
        options = [()]
        if name == "planes":
            options.append(((0, 1, 2),))
        elif name == "bsp2d nodes":
            options.append(((0, 1),))
        best = None
        for groups in options:
            packed, decode, plan = pack_rows(rows, fmt, kinds, groups)
            if best is None or len(packed) < len(best[0]):
                best = (packed, decode, plan)
        packed, decode, plan = best
        rebuilt = b"".join(struct.pack(fmt, *row) for row in decode())
        row = {"count": count, "bytes": len(original), "packed": len(packed), "exact": rebuilt == original,
               "how": describe_plan(plan)}
        if name == "planes" and rows:
            row["duplicate_planes"] = count - len(set(rows))
        if name == "vertices" and rows:
            row["fixed_point_exact"] = fixed_point_share(rows)
        out[name] = row
    return out


def describe_plan(plan):
    words = []
    for step in plan:
        if step[0] == "palette":
            words.append(f"palette {step[2]} x {4 * len(step[1])} B + {step[3]} B index")
        elif step[0] == "float":
            words.append("f32")
        else:
            words.append(f"{step[2]} B")
    return ", ".join(words)


def fixed_point_share(rows):
    """the share of the vertices whose three coordinates are exactly a
    24-bit fixed point number with 8 fractional bits (what a 3-byte
    coordinate could hold exactly)"""
    hits = 0
    for row in rows:
        ok = True
        for bits in row[:3]:
            x = struct.unpack("<f", struct.pack("<I", bits))[0]
            scaled = x * 256.0
            if not (math.isfinite(scaled) and scaled == math.floor(scaled) and abs(scaled) < 1 << 23):
                ok = False
                break
        hits += ok
    return hits / len(rows)


def collision_total(blocks, key):
    return sum(row[key] for row in blocks.values())


# ---------- normals

def unpack_normal(packed):
    """rasterizer_geometry.c's 11:11:10 (dc_xbox_native.c normal_unpack)"""
    x = ((packed & 0x7FF) ^ 0x400) - 0x400
    y = (((packed >> 11) & 0x7FF) ^ 0x400) - 0x400
    z = (((packed >> 22) & 0x3FF) ^ 0x200) - 0x200
    return ((x * 2 + 1) / 2047.0, (y * 2 + 1) / 2047.0, (z * 2 + 1) / 1023.0)


def normalize(v):
    length = math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])
    return (v[0] / length, v[1] / length, v[2] / length) if length > 0 else (0.0, 0.0, 1.0)


def oct_decode(a, b):
    x = a / 127.5 - 1.0
    y = b / 127.5 - 1.0
    z = 1.0 - abs(x) - abs(y)
    if z < 0:
        x, y = (1.0 - abs(y)) * (1 if x >= 0 else -1), (1.0 - abs(x)) * (1 if y >= 0 else -1)
    return normalize((x, y, z))


class Octahedral:
    """normals to 8+8 bit octahedral codes (the best of the four nearest),
    remembered by their packed word"""

    def __init__(self):
        self.codes = {}
        self.max_error = 0.0
        self.error_sum = 0.0
        self.count = 0

    def encode(self, packed):
        hit = self.codes.get(packed)
        if hit is None:
            n = normalize(unpack_normal(packed))
            s = abs(n[0]) + abs(n[1]) + abs(n[2])
            x, y = n[0] / s, n[1] / s
            if n[2] < 0:
                x, y = (1.0 - abs(y)) * (1 if x >= 0 else -1), (1.0 - abs(x)) * (1 if y >= 0 else -1)
            fa, fb = (x + 1.0) * 127.5, (y + 1.0) * 127.5
            best = None
            for a in {min(255, max(0, math.floor(fa))), min(255, max(0, math.ceil(fa)))}:
                for b in {min(255, max(0, math.floor(fb))), min(255, max(0, math.ceil(fb)))}:
                    d = oct_decode(a, b)
                    dot = max(-1.0, min(1.0, d[0] * n[0] + d[1] * n[1] + d[2] * n[2]))
                    if best is None or dot > best[0]:
                        best = (dot, a, b)
            angle = math.degrees(math.acos(best[0]))
            hit = (best[1], best[2], angle, n)
            self.codes[packed] = hit
        self.max_error = max(self.max_error, hit[2])
        self.error_sum += hit[2]
        self.count += 1
        return hit[0], hit[1]

    def check(self, packed, a, b):
        n = self.codes[packed][3]
        d = oct_decode(a, b)
        return math.degrees(math.acos(max(-1.0, min(1.0, d[0] * n[0] + d[1] * n[1] + d[2] * n[2]))))


FAR = 1 << 40           # a value no 16-bit offset reaches (kept as a float)


def grid(value, step):
    if not math.isfinite(value) or abs(value / step) > 1 << 30:
        return FAR
    return math.floor(value / step + 0.5)


# ---------- the structure BSP

class BspMeasure:
    def __init__(self, data, region, octahedral):
        self.data, self.region, self.oct = data, region, octahedral
        self.reader = Reader(data, region)
        self.root = bsp_root(data, region)

    def materials(self):
        out = []
        count, start = self.reader.block(self.root + SBSP_LIGHTMAPS, LIGHTMAP_SIZE)
        for l in range(count):
            lightmap = start + l * LIGHTMAP_SIZE
            mcount, mstart = self.reader.block(lightmap + LIGHTMAP_MATERIALS, MATERIAL_SIZE)
            for m in range(mcount):
                material = mstart + m * MATERIAL_SIZE
                first, surfaces = struct.unpack_from("<ii", self.data, material + MATERIAL_FIRST_SURFACE)
                vertices, = struct.unpack_from("<i", self.data, material + MATERIAL_VERTEX_COUNT)
                lightmap_vertices, = struct.unpack_from("<i", self.data, material + MATERIAL_LIGHTMAP_VERTEX_COUNT)
                size, at = self.reader.tag_data(material + MATERIAL_COMPRESSED)
                usize, _ = self.reader.tag_data(material + MATERIAL_UNCOMPRESSED)
                out.append({"lightmap": l, "material": m, "element": material - self.region.file_offset,
                            "first": first, "surfaces": surfaces,
                            "vertices": vertices, "lightmap_vertices": lightmap_vertices, "size": size,
                            "at": at, "uncompressed": usize})
        return out

    def measure(self):
        data = self.data
        materials = self.materials()
        surface_count, surface_start = self.reader.block(self.root + SBSP_SURFACES, SURFACE_SIZE)
        surfaces = list(struct.iter_unpack("<3H", data[surface_start:surface_start + surface_count * 6])) \
            if surface_count else []
        material_of = [-1] * surface_count
        layout_ok = True
        for index, m in enumerate(materials):
            if m["size"] != m["vertices"] * VERTEX.size + m["lightmap_vertices"] * LIGHTMAP_VERTEX.size:
                layout_ok = False
            if m["lightmap_vertices"] not in (0, m["vertices"]):
                layout_ok = False
            for s in range(m["first"], min(m["first"] + m["surfaces"], surface_count)):
                material_of[s] = index
            at = m["at"]
            vertex_bytes = data[at:at + m["vertices"] * VERTEX.size] if at is not None else b""
            m["v"] = list(VERTEX.iter_unpack(vertex_bytes)) if vertex_bytes else []
            if m["lightmap_vertices"] and at is not None:
                lm_at = at + m["vertices"] * VERTEX.size
                m["l"] = list(LIGHTMAP_VERTEX.iter_unpack(data[lm_at:lm_at + m["lightmap_vertices"] * 8]))
            else:
                m["l"] = None
            m["qp"] = [(grid(v[0], POSITION_STEP), grid(v[1], POSITION_STEP), grid(v[2], POSITION_STEP))
                       for v in m["v"]]
            m["qt"] = [(grid(v[6], UV_STEP), grid(v[7], UV_STEP)) for v in m["v"]]

        # the clusters' surfaces, in the subclusters' order
        cluster_count, cluster_start = self.reader.block(self.root + SBSP_CLUSTERS, CLUSTER_SIZE)
        cluster_surfaces = []
        drawn = set()
        subcluster_index_count = 0
        for c in range(cluster_count):
            cluster = cluster_start + c * CLUSTER_SIZE
            ordered, seen = [], set()
            scount, sstart = self.reader.block(cluster + CLUSTER_SUBCLUSTERS, SUBCLUSTER_SIZE)
            for s in range(scount):
                icount, istart = self.reader.block(sstart + s * SUBCLUSTER_SIZE + SUBCLUSTER_SURFACES, 4)
                subcluster_index_count += icount
                if icount:
                    for (surface,) in struct.iter_unpack("<i", data[istart:istart + icount * 4]):
                        if 0 <= surface < surface_count and surface not in seen and material_of[surface] >= 0:
                            seen.add(surface)
                            ordered.append(surface)
            drawn |= seen
            cluster_surfaces.append(ordered)
        undrawn = [s for s in range(surface_count) if s not in drawn and material_of[s] >= 0]
        stats = Counter()

        # meshlets, per cluster and material
        stream = bytearray()
        meshlets = []           # (cluster, material, offset, size, vertex count, triangle count, triangles)
        for c, ordered in enumerate(cluster_surfaces + [undrawn]):
            cluster = c if c < cluster_count else -1
            by_material = defaultdict(list)
            for s in ordered:
                mi = material_of[s]
                if max(surfaces[s]) < len(materials[mi]["v"]):
                    by_material[mi].append(s)
                else:
                    stats["triangles past the vertices"] += 1
            for mi, run in by_material.items():
                for chunk in self.split(materials[mi], [surfaces[s] for s in run]):
                    offset = len(stream)
                    vcount, tcount = self.write(stream, materials[mi], mi, chunk, stats)
                    meshlets.append((cluster, mi, offset, len(stream) - offset, vcount, tcount, chunk))
        # read every meshlet back and compare each corner
        errors = self.verify(stream, meshlets, materials)

        cluster_bytes = [0] * cluster_count
        groups = set()
        for cluster, mi, offset, size, vcount, tcount, _ in meshlets:
            if cluster >= 0:
                cluster_bytes[cluster] += size
                groups.add((cluster, mi))
        undrawn_bytes = sum(m[3] for m in meshlets if m[0] < 0)
        pvs = self.pvs(cluster_count)
        windows = []
        for c in range(cluster_count):
            visible = pvs[c] | {c}
            windows.append(sum(cluster_bytes[k] for k in visible))
        neighbours = self.portal_pairs(cluster_count)
        crossing = 0
        for a, b in neighbours:
            union = pvs[a] | pvs[b] | {a, b}
            crossing = max(crossing, sum(cluster_bytes[k] for k in union))
        today_render = sum(m["size"] for m in materials)
        result = {
            "materials": len(materials), "vertices": sum(m["vertices"] for m in materials),
            "largest_material_vertices": max((m["vertices"] for m in materials), default=0),
            "lightmap_vertices": sum(m["lightmap_vertices"] for m in materials),
            "uncompressed_vertex_data": sum(m["uncompressed"] for m in materials),
            "layout_ok": layout_ok, "triangles": surface_count, "undrawn_triangles": len(undrawn),
            "render_bytes": today_render,
            "meshlets": len(meshlets), "meshlet_bytes": len(stream),
            "meshlet_vertex_bytes": stats["vertex bytes"], "meshlet_triangle_bytes": stats["triangle bytes"],
            "meshlet_header_bytes": len(meshlets) * MESHLET_HEADER,
            "meshlet_vertices": stats["vertices"], "float_position_meshlets": stats["float positions"],
            "float_uv_meshlets": stats["float uvs"],
            "errors": errors,
            "clusters": cluster_count, "cluster_bytes_max": max(cluster_bytes, default=0),
            "cluster_bytes_mean": sum(cluster_bytes) / cluster_count if cluster_count else 0,
            "pvs_window": max(windows, default=0), "pvs_window_mean": sum(windows) / len(windows) if windows else 0,
            "pvs_mean_clusters": sum(len(p | {i}) for i, p in enumerate(pvs)) / cluster_count if cluster_count else 0,
            "crossing_window": max(crossing, max(windows, default=0)),
            "directory_bytes": len(groups) * DIRECTORY_ENTRY + cluster_count * 4,
            "undrawn_meshlet_bytes": undrawn_bytes,
            "triangles_past_vertices": stats["triangles past the vertices"],
            "subcluster_surface_indices": subcluster_index_count,
            "meshlet_triangles": sum(m[5] for m in meshlets),
            "non_finite_values": stats["non-finite"],
            "meshlet_uv_steps": {k: v for k, v in stats.items() if k.startswith("uv ")},
        }
        result["chunks"] = self.chunks(materials, cluster_surfaces, surfaces, material_of, pvs, neighbours)
        result["collision"] = self.collision()
        result["narrowing"] = self.other_blocks(surface_count)
        return result

    def chunks(self, materials, cluster_surfaces, surfaces, material_of, pvs, neighbours):
        """the other layout: each material's vertices in their own order, in
        chunks of 256 (vertex i is chunk i >> 8, entry i & 255), so every
        reader keeps indexing them as today and the triangles stay the
        structure's surfaces. Written, read back and compared; and, for
        streaming, the distinct chunks each cluster's PVS needs"""
        stream = bytearray()
        sizes = {}
        stats = Counter()
        worst = Counter()
        for mi, material in enumerate(materials):
            n = len(material["v"])
            for first in range(0, n, MESHLET_VERTICES):
                order = list(range(first, min(n, first + MESHLET_VERTICES)))
                offset = len(stream)
                self.write(stream, material, mi, [], stats, order)
                sizes[(mi, first >> 8)] = len(stream) - offset
                worst = self.verify_chunk(stream, offset, material, order, worst)
        cluster_chunks = []
        for ordered in cluster_surfaces:
            touched = set()
            for surface in ordered:
                mi = material_of[surface]
                for v in surfaces[surface]:
                    if v < len(materials[mi]["v"]):
                        touched.add((mi, v >> 8))
            cluster_chunks.append(touched)
        windows = []
        for c, row in enumerate(pvs):
            union = set().union(*(cluster_chunks[k] for k in row | {c}))
            windows.append(sum(sizes[k] for k in union))
        crossing = max(windows, default=0)
        for a, b in neighbours:
            union = set().union(*(cluster_chunks[k] for k in pvs[a] | pvs[b] | {a, b}))
            crossing = max(crossing, sum(sizes[k] for k in union))
        per_cluster = [sum(sizes[k] for k in row) for row in cluster_chunks]
        return {"chunks": len(sizes), "bytes": len(stream), "vertex_bytes": stats["vertex bytes"],
                "float_position_chunks": stats["float positions"], "float_uv_chunks": stats["float uvs"],
                "uv_steps": {k: v for k, v in stats.items() if k.startswith("uv ")},
                "errors": dict(worst), "cluster_bytes_max": max(per_cluster, default=0),
                "pvs_window": max(windows, default=0),
                "pvs_window_mean": sum(windows) / len(windows) if windows else 0, "crossing_window": crossing,
                "directory_bytes": len(sizes) * 4 + sum(len(row) for row in cluster_chunks) * 2 +
                len(cluster_chunks) * 4}

    def verify_chunk(self, stream, offset, material, order, worst):
        header = struct.unpack_from("<3i2iHHHHI", stream, offset)
        origin, uv_origin = header[0:3], header[3:5]
        count, _, _, flags, vertex_offset = header[5:10]
        vertex_size, has_lm = vertex_layout(flags)
        assert count == len(order)
        for k, v in enumerate(order):
            p = offset + vertex_offset + k * vertex_size
            if flags & 1:
                pos = struct.unpack_from("<3f", stream, p); p += 12
            else:
                q = struct.unpack_from("<3H", stream, p); p += 6
                pos = tuple((origin[i] + q[i]) * POSITION_STEP for i in range(3))
            a, b = stream[p], stream[p + 1]; p += 2
            if flags & 2:
                uv = struct.unpack_from("<2f", stream, p); p += 8
            else:
                q = struct.unpack_from("<2H", stream, p); p += 4
                uv = ((uv_origin[0] + q[0]) * (UV_STEP * (1 << (flags >> 4))),
                      (uv_origin[1] + q[1]) * (UV_STEP * (1 << (flags >> 4))))
            original = material["v"][v]
            worst["position_max"] = max(worst["position_max"], *(abs(pos[i] - original[i]) for i in range(3)))
            worst["uv_max"] = max(worst["uv_max"], 0, *(abs(uv[i] - original[6 + i]) for i in range(2)
                                                          if math.isfinite(original[6 + i])))
            worst["normal_max_degrees"] = max(worst["normal_max_degrees"], self.oct.check(original[3], a, b))
            worst["vertices"] += 1
            if has_lm:
                lm = struct.unpack_from("<hhI", stream, p)
                o = material["l"][v]
                worst["lightmap_mismatches"] += (lm[0], lm[1], lm[2]) != (o[1], o[2], o[0])
        return worst

    def split(self, material, triangles):
        """the triangles in runs of at most 256 vertices whose positions and
        coordinates span 16 bits; a run that can't (one triangle too large)
        keeps floats for that attribute"""
        qp, qt = material["qp"], material["qt"]
        out, current, local = [], [], set()
        bounds = None

        def extent(box):
            return max(box[3] - box[0], box[4] - box[1], box[5] - box[2]), max(box[8] - box[6], box[9] - box[7])

        for tri in triangles:
            new = [v for v in set(tri) if v not in local]
            box = list(bounds) if bounds else None
            for v in new:
                p, t = qp[v], qt[v]
                if box is None:
                    box = [p[0], p[1], p[2], p[0], p[1], p[2], t[0], t[1], t[0], t[1]]
                else:
                    box[0] = min(box[0], p[0]); box[1] = min(box[1], p[1]); box[2] = min(box[2], p[2])
                    box[3] = max(box[3], p[0]); box[4] = max(box[4], p[1]); box[5] = max(box[5], p[2])
                    box[6] = min(box[6], t[0]); box[7] = min(box[7], t[1])
                    box[8] = max(box[8], t[0]); box[9] = max(box[9], t[1])
            pos_span, uv_span = extent(box) if box else (0, 0)
            if current and (len(local) + len(new) > MESHLET_VERTICES or pos_span > SPAN or uv_span > SPAN):
                out.append(current)
                current, local, bounds = [], set(), None
                box = None
                for v in set(tri):
                    p, t = qp[v], qt[v]
                    if box is None:
                        box = [p[0], p[1], p[2], p[0], p[1], p[2], t[0], t[1], t[0], t[1]]
                    else:
                        box[0] = min(box[0], p[0]); box[1] = min(box[1], p[1]); box[2] = min(box[2], p[2])
                        box[3] = max(box[3], p[0]); box[4] = max(box[4], p[1]); box[5] = max(box[5], p[2])
                        box[6] = min(box[6], t[0]); box[7] = min(box[7], t[1])
                        box[8] = max(box[8], t[0]); box[9] = max(box[9], t[1])
            current.append(tri)
            local.update(tri)
            bounds = box
        if current:
            out.append(current)
        return out

    def write(self, stream, material, mi, triangles, stats, order=None):
        """one meshlet to the stream: header, vertices, local triangles (or,
        given the order, a chunk of vertices alone)"""
        local = {}
        if order is None:
            order = []
            for tri in triangles:
                for v in tri:
                    if v not in local:
                        local[v] = len(order)
                        order.append(v)
        qp, qt, verts, lm = material["qp"], material["qt"], material["v"], material["l"]
        origin = [min(qp[v][i] for v in order) for i in range(3)]
        float_pos = any(qp[v][i] - origin[i] > SPAN for v in order for i in range(3)) or max(origin) >= FAR
        if float_pos:
            origin = [0, 0, 0]
        # the coordinates: on the 2^-12 grid, or one or two steps coarser
        # (2^-11, 2^-10) when their span needs it, else floats
        float_uv = True
        for shift in range(UV_SHIFTS + 1):
            unit = UV_STEP * (1 << shift)
            q = qt if shift == 0 else {v: (grid(verts[v][6], unit), grid(verts[v][7], unit)) for v in order}
            uv_origin = [min(q[v][i] for v in order) for i in range(2)]
            if max(uv_origin) < FAR and all(q[v][i] - uv_origin[i] <= SPAN for v in order for i in range(2)):
                float_uv = False
                break
        if float_uv:
            uv_origin, shift = [0, 0], 0
        stats[f"uv shift {shift}" if not float_uv else "uv floats"] += len(order)
        stats["non-finite"] += sum(not math.isfinite(x) for v in order for x in verts[v][0:3] + verts[v][6:8])
        flags = (1 if float_pos else 0) | (2 if float_uv else 0) | (4 if lm is not None else 0) | shift << 4
        stats["float positions"] += float_pos
        stats["float uvs"] += float_uv
        header_at = len(stream)
        stream += struct.pack("<3i2iHHHHI", *origin, *uv_origin, len(order), len(triangles), mi, flags, 0)
        start = len(stream)
        for v in order:
            vertex = verts[v]
            if float_pos:
                stream += struct.pack("<3f", *vertex[0:3])
            else:
                stream += struct.pack("<3H", *(qp[v][i] - origin[i] for i in range(3)))
            stream += bytes(self.oct.encode(vertex[3]))
            if float_uv:
                stream += struct.pack("<2f", vertex[6], vertex[7])
            else:
                stream += struct.pack("<2H", q[v][0] - uv_origin[0], q[v][1] - uv_origin[1])
            if lm is not None:
                stream += struct.pack("<hhI", lm[v][1], lm[v][2], lm[v][0])
            stream += b"\0" * ((-(len(stream) - start)) % 4)
        vertex_size = vertex_layout(flags)[0]
        assert len(stream) - start == vertex_size * len(order)
        stats["vertex bytes"] += vertex_size * len(order)
        stats["vertices"] += len(order)
        tri_start = len(stream)
        for tri in triangles:
            stream += bytes(local[v] for v in tri)
        stream += b"\0" * ((-len(stream)) % 4)
        stats["triangle bytes"] += len(stream) - tri_start
        struct.pack_into("<I", stream, header_at + 28, start - header_at)
        return len(order), len(triangles)

    def verify(self, stream, meshlets, materials):
        """every meshlet read back from the bytes; each corner against the
        map's vertex: positions and coordinates within half a step, normals
        by angle, lightmap coordinates and radiosity exactly, and the
        triangles' corners the same vertices"""
        worst = Counter()
        corners = mismatched = 0
        for cluster, mi, offset, size, vcount, tcount, triangles in meshlets:
            header = struct.unpack_from("<3i2iHHHHI", stream, offset)
            origin, uv_origin = header[0:3], header[3:5]
            count, tris, material_index, flags, vertex_offset = header[5:10]
            material = materials[material_index]
            vertex_size, has_lm = vertex_layout(flags)
            at = offset + vertex_offset
            decoded = []
            for k in range(count):
                p = at + k * vertex_size
                if flags & 1:
                    pos = struct.unpack_from("<3f", stream, p); p += 12
                else:
                    q = struct.unpack_from("<3H", stream, p); p += 6
                    pos = tuple((origin[i] + q[i]) * POSITION_STEP for i in range(3))
                a, b = stream[p], stream[p + 1]; p += 2
                if flags & 2:
                    uv = struct.unpack_from("<2f", stream, p); p += 8
                else:
                    q = struct.unpack_from("<2H", stream, p); p += 4
                    uv = ((uv_origin[0] + q[0]) * (UV_STEP * (1 << (flags >> 4))),
                      (uv_origin[1] + q[1]) * (UV_STEP * (1 << (flags >> 4))))
                lm = struct.unpack_from("<hhI", stream, p) if has_lm else None
                decoded.append((pos, (a, b), uv, lm))
            t_at = at + count * vertex_size
            for t, tri in enumerate(triangles):
                for corner in range(3):
                    local = stream[t_at + t * 3 + corner]
                    pos, (a, b), uv, lm = decoded[local]
                    original = material["v"][tri[corner]]
                    corners += 1
                    worst["position"] = max(worst["position"], *(abs(pos[i] - original[i]) for i in range(3)))
                    worst["uv"] = max(worst["uv"], *(abs(uv[i] - original[6 + i]) for i in range(2)
                                                      if math.isfinite(original[6 + i])))
                    worst["normal"] = max(worst["normal"], self.oct.check(original[3], a, b))
                    if has_lm:
                        o = material["l"][tri[corner]]
                        if (lm[0], lm[1], lm[2]) != (o[1], o[2], o[0]):
                            mismatched += 1
        return {"corners": corners, "position_max": worst["position"], "uv_max": worst["uv"],
                "normal_max_degrees": worst["normal"], "lightmap_mismatches": mismatched}

    def pvs(self, cluster_count):
        size, at = self.reader.tag_data(self.root + SBSP_CLUSTER_DATA)
        words = (cluster_count + 31) // 32
        out = []
        for c in range(cluster_count):
            row = set()
            start = at + c * words * 4 if at is not None else None
            if start is not None and (c + 1) * words * 4 <= size:
                for w in range(words):
                    bits = u32(self.data, start + w * 4)
                    while bits:
                        low = bits & -bits
                        k = w * 32 + low.bit_length() - 1
                        if k < cluster_count:
                            row.add(k)
                        bits ^= low
            else:
                row = set(range(cluster_count))
            out.append(row)
        return out

    def portal_pairs(self, cluster_count):
        count, start = self.reader.block(self.root + SBSP_CLUSTER_PORTALS, CLUSTER_PORTAL_SIZE)
        pairs = set()
        for p in range(count):
            a, b = struct.unpack_from("<hh", self.data, start + p * CLUSTER_PORTAL_SIZE)
            if 0 <= a < cluster_count and 0 <= b < cluster_count and a != b:
                pairs.add((min(a, b), max(a, b)))
        return pairs

    def collision(self):
        count, start = self.reader.block(self.root + SBSP_COLLISION_BSP, COLLISION_ELEMENT)
        if not count:
            return {}
        return pack_collision(self.data, self.reader, start)

    def other_blocks(self, surface_count):
        """the exact narrowings of the structure's own blocks"""
        data, reader = self.data, self.reader
        narrowing = {}
        collision_count, collision_start = reader.block(self.root + SBSP_COLLISION_BSP, COLLISION_ELEMENT)
        node_count = 0
        reference_total = 0
        if collision_count:
            node_count, _ = reader.block(collision_start, 12)
        # leaves: byte bounds (6), pad (2), cluster, reference count, first reference
        count, start = reader.block(self.root + SBSP_LEAVES, 16)
        if count:
            rows = list(struct.iter_unpack("<6BHhhi", data[start:start + count * 16]))
            firsts = [r[9] for r in rows]
            w, _ = width_of(firsts, "index")
            cw, _ = width_of([r[7] for r in rows], "index")
            nw, _ = width_of([r[8] for r in rows], "index")
            narrowing["leaves[]"] = (count * 16, count * (6 + cw + nw + w), f"bounds 6 B, cluster {cw} B, "
                                     f"count {nw} B, first {w} B (the pad dropped)")
        count, start = reader.block(self.root + SBSP_SURFACE_REFERENCES, 8)
        if count:
            rows = list(struct.iter_unpack("<ii", data[start:start + count * 8]))
            sw, _ = width_of([r[0] for r in rows], "index")
            nw, _ = width_of([r[1] for r in rows], "index")
            narrowing["surface_references[]"] = (count * 8, count * (sw + nw), f"surface {sw} B, node {nw} B")
        return narrowing


def vertex_layout(flags):
    size = (12 if flags & 1 else 6) + 2 + (8 if flags & 2 else 4) + (8 if flags & 4 else 0)
    return align4(size), bool(flags & 4)


# ---------- models

def model_measure(mission, options, octahedral):
    """per model: the kept geometry's vertex bytes today and as 16-byte
    vertices, with the errors"""
    xmap, walk, data = mission.xmap, mission.walk, mission.data
    tags = walk.regions[0]
    ranges = tag_walk.buffer_ranges(walk, mission.recorder.gaps)
    cap = options.trim_lod if options.trim_lod is not None and options.trim_lod < 4 else 4
    out = {}
    worst = Counter()
    for instance in xmap.tags_of("mode"):
        referenced = set()
        for region in xmap.block(instance.offset + trim_plugin.MODEL_REGIONS, trim_plugin.REGION_SIZE):
            for permutation in xmap.block(region + trim_plugin.REGION_PERMUTATIONS, trim_plugin.PERMUTATION_SIZE):
                indices = list(struct.unpack_from("<5h", data, permutation + trim_plugin.PERMUTATION_GEOMETRY_INDICES))
                new = indices[:cap + 1] + [indices[cap]] * (4 - cap) if cap < 4 else indices
                referenced.update(i for i in new if i >= 0)
        parts = []
        for index, geometry in enumerate(xmap.block(instance.offset + trim_plugin.MODEL_GEOMETRIES,
                                                    trim_plugin.GEOMETRY_SIZE)):
            if index not in referenced:
                continue
            for part in xmap.block(geometry + trim_plugin.GEOMETRY_PARTS, trim_plugin.PART_SIZE):
                buffer_object = u32(data, part + trim_plugin.PART_VERTEX_BUFFER_OBJECT) - tags.base
                if not 0 <= buffer_object < tags.size:
                    continue
                address = u32(data, tags.file_offset + buffer_object + 4)
                span = ranges.get((0, address - tags.base))
                if not span:
                    continue
                blob = data[tags.file_offset + span[0]:tags.file_offset + span[1]]
                rows = list(MODEL_VERTEX.iter_unpack(blob[:len(blob) // 32 * 32]))
                if rows:
                    parts.append(rows)
        if not parts:
            continue
        everything = [v for rows in parts for v in rows]
        extent = max(max(v[i] for v in everything) - min(v[i] for v in everything) for i in range(3))
        # one power-of-two grid for the whole model (its parts' shared
        # vertices land on the same point), as fine as the model's extent
        # allows in 16 bits, and no coarser than the BSP's
        exponent = min(-10, math.ceil(math.log2(extent / SPAN))) if extent > 0 else -10
        step = 2.0 ** exponent
        blob = bytearray()
        layouts = []
        for rows in parts:
            q = [[grid(v[i], step) for i in range(3)] for v in rows]
            origin = [min(r[i] for r in q) for i in range(3)]
            floats = any(r[i] - origin[i] > SPAN for r in q for i in range(3))
            layouts.append((len(blob), floats))
            blob += struct.pack("<3ib3x", *origin, exponent)
            for v, r in zip(rows, q):
                a, b = octahedral.encode(v[3])
                if floats:
                    blob += struct.pack("<3f2B2h2Bh2x", v[0], v[1], v[2], a, b, v[6], v[7], v[8], v[9], v[10])
                else:
                    blob += struct.pack("<3H2B2h2Bh", *(r[i] - origin[i] for i in range(3)), a, b,
                                        v[6], v[7], v[8], v[9], v[10])
        # read back: positions within half a step, the rest exact
        error = normal = 0.0
        exact = True
        float_parts = 0
        for rows, (at, floats) in zip(parts, layouts):
            origin = struct.unpack_from("<3ib", blob, at)
            unit = 2.0 ** origin[3]
            at += MODEL_HEADER
            float_parts += floats
            for v in rows:
                if floats:
                    row = struct.unpack_from("<3f2B2h2Bh", blob, at)
                    pos = row[0:3]
                    at += 24
                else:
                    row = struct.unpack_from("<3H2B2h2Bh", blob, at)
                    pos = [(origin[i] + row[i]) * unit for i in range(3)]
                    at += MODEL_MESHLET_VERTEX
                error = max(error, *(abs(pos[i] - v[i]) for i in range(3)))
                normal = max(normal, octahedral.check(v[3], row[3], row[4]))
                exact &= tuple(row[5:10]) == tuple(v[6:11])
        out[instance.index] = {"vertex_bytes": len(everything) * 32, "meshlet_bytes": len(blob), "parts": len(parts),
                               "float_parts": float_parts, "position_error": error, "normal_degrees": normal,
                               "exact_rest": exact, "extent": extent, "step": step}
        worst["position"] = max(worst["position"], error)
        worst["normal"] = max(worst["normal"], normal)
        worst["float_parts"] += float_parts
        worst["parts"] += len(parts)
        worst["inexact"] += not exact
    return out, dict(worst)


# ---------- sounds, collision models, names, the scenario: per tag

def sound_rows(mission):
    rows = defaultdict(Counter)
    for claim in mission.walk.claims:
        if claim.region != 0 or claim.group not in ("snd!",):
            continue
        if claim.label == "pitch_ranges[].permutations[]":
            rows[claim.tag]["permutations"] += claim.size // PERMUTATION_SIZE
            rows[claim.tag]["permutation_bytes"] += claim.size
        elif claim.label == "pitch_ranges[].permutations[].mouth_data":
            rows[claim.tag]["mouth_bytes"] += claim.size
            rows[claim.tag]["mouth_max"] = max(rows[claim.tag]["mouth_max"], claim.size)
        elif claim.label == "pitch_ranges[].permutations[].subtitle_data":
            rows[claim.tag]["subtitle_bytes"] += claim.size
    return rows


def collision_model_rows(mission):
    reader = Reader(mission.data, mission.walk.regions[0])
    out = {}
    for claim in mission.walk.claims:
        if claim.region == 0 and claim.group == "coll" and claim.label == "nodes[].bsps[]":
            row = out.setdefault(claim.tag, Counter())
            for k in range(claim.size // COLLISION_ELEMENT):
                element = reader.region.file_offset + claim.offset + k * COLLISION_ELEMENT
                blocks = pack_collision(mission.data, reader, element)
                row["bytes"] += collision_total(blocks, "bytes")
                row["packed"] += collision_total(blocks, "packed")
                row["inexact"] += sum(not b["exact"] for b in blocks.values())
    return out


# the tags the game looks up by name (tag_loaded): the interface's and
# its sounds, and the scenario and globals (game_state.c compares the
# scenario's name)
NAMED_PREFIXES = ("ui\\", "sound\\sfx\\ui\\", "sound\\music\\title1", "globals\\")


def name_rows(mission):
    """each tag's name string (in the names the tag table points at)"""
    return Counter({t.index: len(t.name.encode("latin-1")) + 1 for t in mission.xmap.tags if t.name})


def descendants_bytes(mission, file_offset, size):
    claim = tag_walk.Claim(0, file_offset - mission.walk.regions[0].file_offset, size, "scnr", "element")
    return size + sum(child.size for child in mission.recorder.descendants(claim))


def scenario_cut(mission, bsps):
    """what a part's own scenario leaves out: the placements, encounters,
    command lists, scripts, conversations, cutscene flags and camera points
    of other parts, and the script nodes its scripts don't reach"""
    sm = split_measure
    removed = Counter()
    sizes = mission._element_sizes()
    index = 0
    for kind, (block, _) in sm.PLACEMENTS.items():
        for element in mission.scenario_block(block, sizes[kind]):
            where = mission.objects[index][3]
            index += 1
            if where and not where & bsps:
                removed["placements"] += descendants_bytes(mission, element, sizes[kind])
    for element, (_, where) in zip(mission.scenario_block(sm.DECALS, sm.DECAL_SIZE), mission.decals):
        if where and not where & bsps:
            removed["placements"] += sm.DECAL_SIZE
    for element, (_, where, _) in zip(mission.scenario_block(sm.ENCOUNTERS, sm.ENCOUNTER_SIZE), mission.encounters):
        if where and not where & bsps:
            removed["encounters"] += descendants_bytes(mission, element, sm.ENCOUNTER_SIZE)
    for element, (where, _) in zip(mission.scenario_block(sm.COMMAND_LISTS, sm.COMMAND_LIST_SIZE),
                                   mission.command_lists):
        if where and not where & bsps:
            removed["command lists"] += descendants_bytes(mission, element, sm.COMMAND_LIST_SIZE)
    for element, where in zip(mission.scenario_block(sm.CUTSCENE_FLAGS, sm.CUTSCENE_FLAG_SIZE), mission.flags):
        if where and not where & bsps:
            removed["cutscene flags and camera points"] += sm.CUTSCENE_FLAG_SIZE
    for element, where in zip(mission.scenario_block(sm.CAMERA_POINTS, sm.CAMERA_POINT_SIZE), mission.cameras):
        if where and not where & bsps:
            removed["cutscene flags and camera points"] += sm.CAMERA_POINT_SIZE
    scripts = [row for row in mission.script_rows if row["kind"] == "script"]
    kept_nodes = set()
    started = set()
    for element, row in zip(mission.scenario_block(sm.HS_SCRIPTS, sm.HS_SCRIPT_SIZE), scripts):
        if row["bsps"] and not row["bsps"] & bsps:
            removed["scripts"] += sm.HS_SCRIPT_SIZE
        else:
            kept_nodes |= row["nodes"]
            started |= row["conversations"]
    for row in mission.script_rows:
        if row["kind"] == "global":
            kept_nodes |= row["nodes"]
    unscripted = set(range(len(mission.scenario_block(sm.CONVERSATIONS, sm.CONVERSATION_SIZE))))
    for row in mission.script_rows:
        unscripted -= row["conversations"]
    for k, element in enumerate(mission.scenario_block(sm.CONVERSATIONS, sm.CONVERSATION_SIZE)):
        if k not in started and k not in unscripted:
            removed["conversations"] += descendants_bytes(mission, element, sm.CONVERSATION_SIZE)
    count = getattr(mission, "hs_count", 0)
    if count:
        node_share = min(len(kept_nodes), count)
        removed["script nodes"] += (count - node_share) * mission.hs_element_size
        strings = sum(c.size for c in mission.walk.claims
                      if c.region == 0 and c.group == "scnr" and c.label == "hs_string_constants")
        removed["script strings (by the nodes' share)"] += int(strings * (1 - node_share / count))
    return removed


# ---------- a mission

def measure(path, options) -> dict:
    began = time.time()
    keep = {}
    report = split_measure.measure(path, options, keep)
    mission, xmap, walk = keep["mission"], keep["xmap"], keep["walk"]
    data = xmap.data
    octahedral = Octahedral()
    bsps = []
    for b, region in enumerate(walk.regions[1:]):
        row = BspMeasure(data, region, octahedral).measure()
        row["name"] = report["bsps"][b]
        row["today"] = report["bsp_trimmed"][b]
        bsps.append(row)
    labels = [Counter() for _ in bsps]
    for claim in walk.claims:
        if claim.region >= 1:
            label = claim.label
            if label.startswith("collision_bsp"):
                label = "collision_bsp"
            labels[claim.region - 1][label] += claim.size
    geometry = getattr(options, "geometry", True)
    for b, row in enumerate(bsps):
        row["by_block"] = dict(labels[b])
        # (with the geometry trim the BSP's render data is phase 2's GEOM
        # blocks, already in its trimmed size: best() does not subtract it)
        best(row, report["bsp_trimmed"][b], options.available,
             mission.geometry_bytes[b + 1] if geometry else None)
    if geometry:
        # (the models' vertex and index data are phase 2's GEOM blocks in the
        # trimmed tag sizes; the 16-byte vertex estimate would count them twice)
        models, model_worst = {}, {"geom_blocks_in_tag_sizes": mission.geometry_bytes[0]}
    else:
        models, model_worst = model_measure(mission, options, Octahedral())
        # (the kept vertex bytes, against split_measure's own count of them)
        model_worst["kept_vertex_bytes"] = sum(m["vertex_bytes"] for m in models.values())
        model_worst["split_measure_kept_vertex_bytes"] = sum(
            mission.vertex_bytes[t] - mission.vertex_saved[t] for t in mission.vertex_bytes)
        model_worst["meshlet_bytes"] = sum(m["meshlet_bytes"] for m in models.values())
    sounds = sound_rows(mission)
    collision_models = collision_model_rows(mission)
    names = name_rows(mission)
    named = {t.index for t in xmap.tags if t.name.startswith(NAMED_PREFIXES)} | {mission.scenario.index}
    parts = []
    for b, single in enumerate(keep["singles"]):
        parts.append(part_row(mission, {b}, single, bsps[b], models, sounds, collision_models, names, named))
    # the whole mission, uncut: its largest BSPs, compressed
    largest = max(bsps, key=lambda r: r["best_resident"])
    largest_streamed = max(bsps, key=lambda r: r["best_streamed"])
    whole = part_row(mission, set(range(len(bsps))), keep["whole"], largest, models, sounds, collision_models,
                     names, named, largest_streamed)
    whole["name"] = "whole mission"
    whole["largest_bsp"] = largest["name"]
    report.update({
        "level": {"bsps": [strip_bsp(r) for r in bsps], "parts": parts, "whole": whole,
                  "model_worst": model_worst, "normal_mean_degrees": octahedral.error_sum / max(1, octahedral.count),
                  "available": options.available, "timings_total": time.time() - began,
                  "collision_models": {xmap.tags[t].name: dict(v) for t, v in collision_models.items()},
                  "block_readers": BSP_BLOCKS},
    })
    return report


def best(row, today, available, geometry_bytes=None):
    """the BSP's best non-breaking resident size, with the render data
    resident (meshlets) and streamed (the crossing window); geometry_bytes:
    the BSP's GEOM blocks (the trim's, in today's size already), which then
    are the render data and are not streamed"""
    blocks = row["by_block"]
    render = blocks.get("lightmaps[].materials[].compressed_vertex_data", 0)
    buffers = blocks.get("bsp vertex buffer objects", 0) + blocks.get("bsp lightmap vertex buffer objects", 0)
    collision = collision_total(row["collision"], "bytes") if row["collision"] else 0
    row["collision_exact"] = all(b["exact"] for b in row["collision"].values())
    packed = collision_total(row["collision"], "packed") if row["collision"] else 0
    other = 0
    notes = {}
    for label, (before, after, how) in row["narrowing"].items():
        other += before - after
        notes[label] = {"bytes": before, "narrowed": after, "how": how}
    # the subclusters' surface indices: 4 bytes to the width the surface count needs
    w = 2 if row["triangles"] < 0xFFFF else 3 if row["triangles"] < 0xFFFFFF else 4
    indices = blocks.get("clusters[].subclusters[].surface_indices[]", 0)
    narrowed = row["subcluster_surface_indices"] * w
    other += indices - narrowed
    notes["clusters[].subclusters[].surface_indices[]"] = {"bytes": indices, "narrowed": narrowed, "how": f"{w} B"}
    dropped = blocks.get("pathfinding_edges[]", 0)
    other += dropped
    notes["pathfinding_edges[]"] = {"bytes": dropped, "narrowed": 0, "how": "no reader"}
    row["notes"] = notes
    row["render_today"] = render
    row["collision_today"] = collision
    row["collision_packed"] = packed
    row["other_saving"] = other
    row["rest_today"] = today - render - collision
    chunks = row["chunks"]
    # the render data resident: the cluster meshlets (their own triangles,
    # the structure's surfaces kept for the other readers) or the vertex
    # chunks (a 4-byte table entry each), whichever is smaller; streamed:
    # the directory and the largest crossing window of either
    resident_options = {"cluster meshlets": row["meshlet_bytes"], "vertex chunks": chunks["bytes"] + 4 * chunks["chunks"]}
    streamed_options = {"cluster meshlets": row["directory_bytes"] + row["crossing_window"],
                        "vertex chunks": chunks["directory_bytes"] + chunks["crossing_window"]}
    row["render_resident_layout"] = min(resident_options, key=resident_options.get)
    row["render_streamed_layout"] = min(streamed_options, key=streamed_options.get)
    row["render_resident"] = resident_options[row["render_resident_layout"]]
    row["render_streamed"] = streamed_options[row["render_streamed_layout"]]
    if geometry_bytes is not None:
        row["render_resident_layout"] = row["render_streamed_layout"] = "GEOM blocks"
        row["render_resident"] = row["render_streamed"] = geometry_bytes
        row["render_today"] = geometry_bytes
        row["rest_today"] = today - geometry_bytes - collision
        base = today - geometry_bytes - (collision - packed) - other
    else:
        base = today - render - buffers - (collision - packed) - other
    resident = base + row["render_resident"]
    streamed = base + row["render_streamed"]
    row["best_resident"] = resident
    row["best_streamed"] = streamed
    row["budget_resident"] = available - resident
    row["budget_streamed"] = available - streamed


def strip_bsp(row):
    return {k: v for k, v in row.items() if k not in ("blocks",)}


def part_row(mission, bsps, single, bsp, models, sounds, collision_models, names, named, streamed_bsp=None):
    """a part's (or, given every BSP, the whole mission's) tag data today and
    with each reduction; its budget is what its largest BSP leaves"""
    streamed_bsp = streamed_bsp or bsp
    tags = set(single["tag_set"])
    saving = Counter()
    mouth_max = 0
    for t in tags:
        group = group_name(mission.xmap.tags[t].group)
        if t in sounds:
            s = sounds[t]
            saving["sounds: slim permutations"] += s["permutations"] * (PERMUTATION_SIZE - PERMUTATION_SLIM)
            saving["sounds: mouth data out"] += s["mouth_bytes"]
            mouth_max = max(mouth_max, s["mouth_max"])
        if t in models:
            m = models[t]
            saving["models: meshlet vertices"] += m["vertex_bytes"] - m["meshlet_bytes"]
        if t in collision_models:
            c = collision_models[t]
            saving["collision models: packed"] += c["bytes"] - c["packed"]
        if t not in named and group != "scnr":
            saving["tag names"] += names.get(t, 0)
    saving["sounds: mouth data out"] = max(0, saving["sounds: mouth data out"] - MOUTH_WINDOW * mouth_max)
    for kind, value in scenario_cut(mission, set(bsps)).items():
        saving["scenario: " + kind] += value
    today = single["tag_bytes"]
    best_tags = today - sum(saving.values())
    return {"bsps": sorted(bsps), "name": bsp["name"], "tag_bytes": today, "by_category": single["by_category"],
            "savings": dict(saving), "best_tag_bytes": best_tags,
            "budget_resident": bsp["budget_resident"], "budget_streamed": streamed_bsp["budget_streamed"],
            "gap_resident": best_tags - bsp["budget_resident"],
            "gap_streamed": best_tags - streamed_bsp["budget_streamed"],
            "today_resident": single["resident"]}


# ---------- output

def mb(value) -> str:
    return f"{value / MB:.2f}"


def summary(report) -> str:
    level = report["level"]
    out = [f"{report['map']}: {len(level['bsps'])} BSPs"]
    out.append(f"  {'bsp':<14} today  render: meshlets chunks →res (err mm, deg, uv)  coll→packed  rest−   "
               f"best res  streamed (window)  budget res/str")
    for row in level["bsps"]:
        e = row["chunks"]["errors"]
        out.append(
            f"  {row['name']:<14} {mb(row['today']):>5}  {mb(row['render_today'])}: {mb(row['meshlet_bytes'])} "
            f"{mb(row['chunks']['bytes'])} →{mb(row['render_resident'])}"
            f" ({e.get('position_max', 0) * 3048:.2f}, {e.get('normal_max_degrees', 0):.2f}, {e.get('uv_max', 0):.1e})"
            f"  {mb(row['collision_today'])}→{mb(row['collision_packed'])}{'' if row['collision_exact'] else ' INEXACT'}"
            f"  {mb(row['other_saving'])}   {mb(row['best_resident'])}  {mb(row['best_streamed'])} "
            f"({mb(row['render_streamed'])})  {mb(row['budget_resident'])}/{mb(row['budget_streamed'])}")
    out.append(f"  {'part':<14} tags  best  gap res/str   savings")
    for row in level["parts"] + [level["whole"]]:
        out.append(f"  {row['name']:<14} {mb(row['tag_bytes'])}  {mb(row['best_tag_bytes'])}  "
                   f"{mb(row['gap_resident'])}/{mb(row['gap_streamed'])}   " +
                   ", ".join(f"{k} {mb(v)}" for k, v in sorted(row["savings"].items(), key=lambda kv: -kv[1])
                             if abs(v) >= 0.01 * MB))
    out.append(f"  models: {level['model_worst']}; normals mean {level['normal_mean_degrees']:.2f} deg; "
               f"{level['timings_total']:.0f} s")
    return "\n".join(out)


def markdown(reports) -> str:
    out = ["| Mission | BSP | Today | Render vertices → resident (layout) | Collision → packed | Rest narrowed | "
           "Best resident | Streamed (render window) | Tag budget resident / streamed |",
           "|---|---|---:|---|---|---:|---:|---|---|"]
    for report in reports:
        for row in report["level"]["bsps"]:
            out.append(f"| {report['map']} | {row['name']} | {mb(row['today'])} | {mb(row['render_today'])} → "
                       f"{mb(row['render_resident'])} ({row['render_resident_layout']}) | "
                       f"{mb(row['collision_today'])} → {mb(row['collision_packed'])} | "
                       f"−{mb(row['other_saving'])} | **{mb(row['best_resident'])}** | {mb(row['best_streamed'])} "
                       f"({mb(row['render_streamed'])}) | {mb(row['budget_resident'])} / "
                       f"{mb(row['budget_streamed'])} |")
    out += ["", "| Mission | Part | Tag data today | Best | Gap (resident BSP) | Gap (streamed) |",
            "|---|---|---:|---:|---:|---:|"]
    for report in reports:
        for row in report["level"]["parts"] + [report["level"]["whole"]]:
            out.append(f"| {report['map']} | {row['name']} | {mb(row['tag_bytes'])} | **{mb(row['best_tag_bytes'])}** "
                       f"| {mb(row['gap_resident'])} | {mb(row['gap_streamed'])} |")
    return "\n".join(out)


def run(options) -> int:
    reports = []
    for path in options.maps:
        report = measure(path, options)
        print(summary(report), flush=True)
        reports.append(report)
    if options.markdown:
        print(markdown(reports))
    if options.json:
        options.json.write_text(json.dumps(reports, indent=1, default=sorted))
    return 0

"""GEOM: the structure's and the models' geometry in the layout the
Dreamcast's frame reads once (FORMAT.md, "GEOM").

Each structure material the native path draws (every environment
shader's, alpha tested or not), and each model part it
draws, becomes one block of meshlets: at most 128 vertices each, their
triangles as strips of 8-bit local indices (an end-of-strip bit on each
sub-strip's last), int16 positions on a grid (the dequantisation is a
scale and an origin the runtime folds into its matrix), int16 texture
coordinates with Halo's (v*2 + 1)/65535 decode folded into a step and an
origin, int8 normals where the runtime lights or reflects per vertex, and
for a model part each vertex's two nodes and weight. A structure meshlet
keeps each triangle's surface, so the game's visibility stays per surface.

The trim plug-in (plugins/trim.py, --trim-geometry) puts each block in the
tag data in place of the Xbox buffers' data; what reads them by an Xbox
index (the game's lighting under objects, the planar fog's pass) reads a
block back through each vertex's Xbox index (dc_xbox_native.c).
check_geometry.py decodes every block back against the Xbox vertices.

Version 2 (convert --geom-shared-positions; phase N33,
an internal note): a structure meshlet's
vertices ordered with the first of each distinct (quantised) position
first, and a byte a strip index naming its position (bit 7 as the index
byte's), so the floor kernels transform each position once. Every vertex
record and every strip stays version 1's: a version-1 reader of a
version-2 block draws it as it was. The models' blocks stay version 1.

Facing (convert --trim-fp-facing; phase N61's F1, an internal note
first-person.md): a first-person model part's triangles that face away from
where the eye usually is (fp_pose.py) in meshlets of their own, one node
each, each marked with its node (FLAG_FACING; the meshlet's last u16); the
others grouped as before. The runtime tests a marked meshlet's triangles
against the eye in its node's space and leaves it untransformed when every
one faces away (dc_xbox_native.c). A reader that doesn't know the flag
draws the block as it was.

Dark (convert --trim-fp-dark; phase FP1, an internal note
dark-meshlets.md): a first-person model part's meshlets that draw nothing in
any pose of a first-person animation (fp_dark.py), as a table of masks for
each (animation graph, animation) after the block's data (FLAG_DARK, its
offset in the header). The meshlets are the block's own: none split, none
added. A reader that ignores the flag draws the block as it was.
"""

import math
import struct
from collections import defaultdict
from dataclasses import dataclass, field

from . import fp_dark
from .fp_pose import FIRST_PERSON
from .xbox_map import MAP_TYPE_MENU, group_name

MAGIC = b"GEOM"
VERSION = 1
VERSION_SHARED = 2                               # (the structure's, with SHARED_POSITIONS)
# convert --geom-shared-positions: the structure's blocks version 2
SHARED_POSITIONS = False
# phase P1's equivalent (an internal note; the trim's --trim-vertex-light): each structure vertex's pad
# word the drawn lightmap's colour at its lightmap coordinate (bilinear on the page, as the PVR samples it) times its
# shader's material colour, the block flagged FLAG_LIT, for build.py --far-vertex-light (the far structure lit at its
# vertices, its lightmap pass left out). Since phase P1K (an internal note) the word is
# 1RRRRRGGGGGBBBBB: the floor kernel's emission expands it with no table (bit 15 sign-extends into the alpha byte, and
# five bits a channel take one shift for the bits' replication) and the material colour, the game's channel_byte of
# its floats, is folded here instead of a multiply a vertex
VERTEX_LIGHT = False
SENV_MATERIAL_COLOR = 0x10C                     # (glow_bake.py's: the diffuse properties' material colour, three floats)
FLAG_LIT = 0x80
KIND_STRUCTURE, KIND_MODEL = 0, 1
FLAG_NORMALS, FLAG_NODES, FLAG_FACING, FLAG_SHADED, FLAG_DARK = 1, 2, 4, 8, 0x20   # (0x10: FLAG_PIECES, the structure's)
# (phase FPS, --trim-fp-screens-opaque: a first-person part that is a redesign's screens drawn opaque (fp_screens.py):
# shaded, drawn unlit, its slots' vertices moved to their frame's cell by the game; a model's, as 0x40 is the
# structure's FLAG_FAR)
FLAG_SCREENS = 0x80
FLAG_SHADE_HALF = 0x40          # (phase FPR7R: a shaded part whose light the runtime clamps at half: fp_redesign.range_shade)
# (a model part's header, past HEADER: FLAG_SHADED's tint fit, four floats, and
# the offset from the block to its baked twin, 0 for none: fp_bake.py)
# (a first-person model part's FLAG_DARK table: its offset from the block in 4-byte units, the u16 at 10, the header's
# reserved word; the block's own field, apart from HEADER_PIECES' u32 at 60, which the structure's FLAG_PIECES uses)
HEADER_FIT, HEADER_TWIN, HEADER_DARK = 40, 56, 10
NO_NODE = 0xFFFF
# convert --trim-fp-facing: {a first-person model's name: {node: [the eye, ...]}}
# (fp_pose.typical_eyes), or None
FP_FACING = None
# convert --trim-fp-dark: fp_dark.Marker (a map's first-person models' dark meshlets by animation), or None
FP_DARK = None
# convert --trim-fp-unseen: fp_unseen.Unseen (the first person's triangles no pose shows, left out of the blocks;
# phase FPS), or None
FP_UNSEEN = None
# a triangle faces away when, from every eye its node has, the sine of the
# angle between its plane and the ray to its centre is at least this (the
# eye moves a little in play: the grazing ones stay with the front)
FACING_AWAY = 0.2
# and from at least this share of them (the arms have an eye a weapon: on
# Blood Gulch's quarter mesh three quarters let the rifle's pose skip 375 of
# the arms' vertices a view, against 264 for every weapon's)
FACING_SHARE = 0.75
# a facing-away meshlet's vertices at most (smaller: fewer of them turn
# toward the eye as it moves)
FACING_MESHLET_VERTICES = 64
HEADER = struct.Struct("<4sBBBBHHII2fIII")      # 40 bytes, padded to 64
HEADER_SIZE = 64
MESHLET = struct.Struct("<4f3f2fIIIIHHHHHH")      # 64 bytes
MESHLET_SIZE = MESHLET.size
MESHLET_VERTICES = 128
# the runtime's room for a meshlet (dc_xbox_native.c): its triangles, and
# its indices expanded to 16 bits with each sub-strip begun on an even one
MESHLET_TRIANGLES, MESHLET_INDICES = 256, 512
END_OF_STRIP = 0x80
NO_SURFACE = 0xFFFF
# the decode of a Halo int16 coordinate, (v*2 + 1)/65535, as a step and an origin
XBOX_UV_STEP, XBOX_UV_ORIGIN = 2.0 / 65535.0, 1.0 / 65535.0

# the Xbox's vertex formats (rasterizer_geometry.c)
ENVIRONMENT_VERTEX = struct.Struct("<3f3I2f")    # 32: position, normal, binormal, tangent, texcoord
LIGHTMAP_VERTEX = struct.Struct("<I2h")         # 8: incident radiosity, lightmap u, v
MODEL_VERTEX = struct.Struct("<3f3I2h2Bh")      # 32: ..., texcoord (int16), nodes (x3), node weight

# tag layouts (the Dreamcast's, tag_schema.json; checked by the schemas' sizes)
MATERIAL_SIZE = 256
MATERIAL_SHADER = 0x0C                          # the reference's datum
MATERIAL_FIRST_SURFACE, MATERIAL_SURFACE_COUNT = 0x14, 0x18
MATERIAL_VERTICES, MATERIAL_LIGHTMAP_VERTICES = 0xB0, 0xC4   # struct vertex_buffer (20 bytes)
MATERIAL_COMPRESSED_DATA = 0xEC                 # struct tag_data: size, flags, offset, address, definition
BUFFER_TYPE, BUFFER_PAD, BUFFER_COUNT, BUFFER_OBJECT = 0, 2, 4, 16
LIGHTMAP_SIZE, LIGHTMAP_MATERIALS = 32, 0x14
MODEL_GEOMETRIES, MODEL_SHADERS, MODEL_NODES = 0xD0, 0xDC, 0xB8
GEOMETRY_SIZE, GEOMETRY_PARTS = 0x30, 0x24
PART_SIZE, PART_SHADER_INDEX = 0x68, 0x04
PART_TRIANGLE_BUFFER, PART_VERTEX_BUFFER = 0x44, 0x54
TRIANGLE_BUFFER_TYPE, TRIANGLE_BUFFER_COUNT, TRIANGLE_BUFFER_OBJECT = 0, 4, 12
SHADER_REFERENCE_SIZE = 32
ENVIRONMENT_FLAGS = 0x28                        # shader_environment's flags (bit 0: alpha tested)
ENVIRONMENT_REFLECTION_PERPENDICULAR, ENVIRONMENT_REFLECTION_PARALLEL = 0x2F4, 0x2F8
ENVIRONMENT_CUBE_MAP = 0x330
MODEL_SHADER_FLAGS = 0x28                       # shader_model's flags
MODEL_ALPHA_BLENDED_DECAL, MODEL_TRUE_ATMOSPHERIC_FOG = 1 << 3, 1 << 4
ENVIRONMENT_TRUE_ATMOSPHERIC_FOG = 1 << 2
SBSP_SURFACES, SBSP_LIGHTMAPS = 0xF8, 0x104
VERTEX_TYPE_ENVIRONMENT, VERTEX_TYPE_LIGHTMAP, VERTEX_TYPE_MODEL = 1, 3, 5
TRIANGLE_BUFFER_STRIP = 1
# the vertex buffer's pad word, set by the trim where a block is in place
# of the buffer's data
MARK_GEOM = 0x4547                               # "GE"


def u32(data, offset: int) -> int:
    return struct.unpack_from("<I", data, offset)[0]


def i32(data, offset: int) -> int:
    return struct.unpack_from("<i", data, offset)[0]


# ---------- what is read from the map

@dataclass
class Source:
    """one block's input: triangles (each wound as drawn) over vertices"""
    kind: int
    name: str
    region: int                 # 0 the tag data, n BSP n - 1
    element: int                # the material's or part's offset in its region
    vertex_count: int
    positions: list
    uvs: list                   # structure: floats; model: the Xbox's int16 pair
    lightmap_uvs: list = None   # structure: the Xbox's int16 pair
    light: object = None        # structure, VERTEX_LIGHT: (lu, lv) -> its pad word there (light_sampler's)
    normals: list = None        # unit vectors, when the block keeps them
    skins: list = None          # model: (node 0, node 1, weight byte)
    triangles: list = field(default_factory=list)
    surfaces: list = None       # structure: each triangle's surface in its material
    data_offset: int = 0        # the Xbox data's offset in its region (the first buffer's)
    data_size: int = 0          # the bytes of it the block replaces (structure: both buffers)
    index_offset: int = None    # model: the index data's offset
    index_size: int = 0
    first_surface: int = 0
    reason: str = ""            # why it has no block, if it has none
    extra: object = None        # model: a part another trim added (Reader.models)
    shader: object = None       # model: the part's shader tag (phase FPS: fp_unseen.py)
    geometry: object = None     # model: ("g", index) its geometry in the Xbox model, ("a", offset) one the trim added


def normal_unpack(packed: int) -> tuple:
    """11, 11 and 10 signed bits, as rasterizer_geometry.c unpacks them (not
    normalised: the runtime lit them as they are)"""
    def signed(value, bits):
        return value - (1 << bits) if value & (1 << (bits - 1)) else value
    return ((signed(packed & 0x7FF, 11) * 2 + 1) / 2047.0, (signed((packed >> 11) & 0x7FF, 11) * 2 + 1) / 2047.0,
            (signed((packed >> 22) & 0x3FF, 10) * 2 + 1) / 1023.0)


def strip_triangles(indices) -> list:
    """a strip's triangles, each wound as the game draws it; joins left out"""
    out = []
    for k in range(2, len(indices)):
        a, b, c = indices[k - 2], indices[k - 1], indices[k]
        if a == b or b == c or a == c:
            continue
        out.append((b, a, c) if k & 1 else (a, b, c))
    return out


class Reader:
    """the map's structure materials and model parts, as Sources"""

    def __init__(self, xmap):
        self.xmap, self.data = xmap, xmap.data
        self.regions = [(xmap.tag_data_offset, xmap.tag_base, xmap.tag_data_size)]
        for bsp in xmap.structure_bsps():
            self.regions.append((bsp.file_offset, bsp.address, bsp.size))

    def file(self, region: int, address: int) -> int:
        file_offset, base, size = self.regions[region]
        if not base <= address < base + size:
            raise ValueError(f"{address:#x} is outside region {region}")
        return file_offset + address - base

    def block(self, region: int, at: int, size: int) -> list:
        count, address = struct.unpack_from("<iI", self.data, at)
        if count <= 0:
            return []
        start = self.file(region, address)
        return [start + index * size for index in range(count)]

    def tag(self, datum: int):
        if datum == 0xFFFFFFFF:
            return None
        return self.xmap.tags[datum & 0xFFFF]

    def buffer_data(self, region: int, buffer_at: int, object_field: int = BUFFER_OBJECT) -> int:
        """a vertex or triangle buffer's data: its buffer object's Data"""
        hardware = u32(self.data, buffer_at + object_field)
        return self.file(region, u32(self.data, self.file(region, hardware) + 4))

    # ---------- the structure

    def structure(self):
        data = self.data
        for region in range(1, len(self.regions)):
            file_offset, base, _ = self.regions[region]
            root = file_offset + u32(data, file_offset) - base
            surfaces_at = self.block(region, root + SBSP_SURFACES, 6)
            surfaces = [struct.unpack_from("<3H", data, at) for at in surfaces_at]
            bitmaps = struct.unpack_from("<i", data, root + 12)[0]
            for lightmap in self.block(region, root + SBSP_LIGHTMAPS, LIGHTMAP_SIZE):
                page = struct.unpack_from("<h", data, lightmap)[0]
                for material in self.block(region, lightmap + LIGHTMAP_MATERIALS, MATERIAL_SIZE):
                    source = self.material(region, material, surfaces)
                    if VERTEX_LIGHT and source.lightmap_uvs and bitmaps != -1 and page >= 0:
                        source.light = self.light_sampler(bitmaps & 0xFFFF, page, self.material_bytes(material))
                    yield source

    def material_bytes(self, at: int) -> tuple:
        """(phase P1K) a structure material's shader's material colour as the game's bytes (dc_xbox_native.c's
        channel_byte of the floats: x 255 + 0.5, clamped); white where the shader is not an environment shader"""
        shader = self.tag(u32(self.data, at + MATERIAL_SHADER))
        if not shader or group_name(shader.group) != "senv":
            return (255, 255, 255)
        floats = struct.unpack_from("<3f", self.data, shader.offset + SENV_MATERIAL_COLOR)
        return tuple(min(255, max(0, int(c * 255.0 + 0.5))) for c in floats)

    def light_sampler(self, tag_index: int, bitmap_index: int, material: tuple = (255, 255, 255)):
        """(phase P1's equivalent) (lu, lv) -> the pad word at the Xbox's int16 lightmap coordinate ((2q + 1) / 65535,
        as the game decodes it): the lightmap page bilinear between texel centres, clamped as the lightmap pass, times
        the material colour's bytes / 255, five bits a channel under bit 15 set (P1K's 1RRRRRGGGGGBBBBB)"""
        from .xbox_bitmaps import bitmaps_of, decode_level
        if not hasattr(self, "light_pages"):
            self.light_pages = {}
        key = (tag_index, bitmap_index)
        if key not in self.light_pages:
            page = None
            for bitmap in bitmaps_of(self.xmap):
                if (bitmap.tag_index, bitmap.bitmap_index) == key and not bitmap.problem(len(self.data)):
                    page = decode_level(self.data, bitmap, 0)
                    break
            self.light_pages[key] = page
        page = self.light_pages[key]
        if page is None:
            return None
        width, height, texels = page

        def texel(x, y):
            return texels[min(max(y, 0), height - 1) * width + min(max(x, 0), width - 1)]

        def sample(lu, lv):
            fx, fy = (2 * lu + 1) / 65535.0 * width - 0.5, (2 * lv + 1) / 65535.0 * height - 0.5
            x0, y0 = int(fx // 1), int(fy // 1)
            ax, ay = fx - x0, fy - y0
            out = 1
            for shift, m in ((16, material[0]), (8, material[1]), (0, material[2])):
                c = [(texel(x, y) >> shift) & 0xFF for x, y in ((x0, y0), (x0 + 1, y0), (x0, y0 + 1), (x0 + 1, y0 + 1))]
                value = ((c[0] * (1 - ax) + c[1] * ax) * (1 - ay) + (c[2] * (1 - ax) + c[3] * ax) * ay) * m / 255.0
                out = out << 5 | min(31, int(value * 31 / 255.0 + 0.5))
            return out
        return sample

    def material(self, region: int, at: int, surfaces: list) -> Source:
        data = self.data
        element = at - self.regions[region][0]
        shader = self.tag(u32(data, at + MATERIAL_SHADER))
        first, count = i32(data, at + MATERIAL_FIRST_SURFACE), i32(data, at + MATERIAL_SURFACE_COUNT)
        vertex_type = struct.unpack_from("<h", data, at + MATERIAL_VERTICES + BUFFER_TYPE)[0]
        vertex_count = i32(data, at + MATERIAL_VERTICES + BUFFER_COUNT)
        source = Source(KIND_STRUCTURE, shader.name if shader else "(no shader)", region, element, vertex_count,
                        [], [], first_surface=first)
        group = group_name(shader.group) if shader else ""
        if group != "senv":
            source.reason = f"its shader is {group or 'missing'} (the device draws it)"
            return source
        # (an alpha-tested shader's too, since phase 3: the material type
        # environment alpha tested, dc_xbox_native.c)
        lightmap_type = struct.unpack_from("<h", data, at + MATERIAL_LIGHTMAP_VERTICES + BUFFER_TYPE)[0]
        lightmap_count = i32(data, at + MATERIAL_LIGHTMAP_VERTICES + BUFFER_COUNT)
        if (vertex_type != VERTEX_TYPE_ENVIRONMENT or lightmap_type != VERTEX_TYPE_LIGHTMAP or vertex_count <= 0 or
                lightmap_count < vertex_count or count <= 0):
            source.reason = "its buffers are not the compressed environment and lightmap vertices"
            return source
        vertices = self.buffer_data(region, at + MATERIAL_VERTICES)
        lightmaps = self.buffer_data(region, at + MATERIAL_LIGHTMAP_VERTICES)
        # (the material's compressed data holds both buffers, one after the other)
        compressed_size = i32(data, at + MATERIAL_COMPRESSED_DATA)
        compressed = self.file(region, u32(data, at + MATERIAL_COMPRESSED_DATA + 12)) if compressed_size else -1
        if compressed != vertices or lightmaps != vertices + vertex_count * 32 or \
                compressed_size < vertex_count * 40:
            source.reason = "its buffers are not its compressed vertex data"
            return source
        source.data_offset = vertices - self.regions[region][0]
        source.data_size = compressed_size
        reflective = (u32(data, shader.offset + ENVIRONMENT_CUBE_MAP) != 0xFFFFFFFF and
                      (struct.unpack_from("<f", data, shader.offset + ENVIRONMENT_REFLECTION_PERPENDICULAR)[0] > 0 or
                       struct.unpack_from("<f", data, shader.offset + ENVIRONMENT_REFLECTION_PARALLEL)[0] > 0))
        if reflective:
            source.normals = []
        source.lightmap_uvs = []
        for index in range(vertex_count):
            x, y, z, normal, _, _, u, v = ENVIRONMENT_VERTEX.unpack_from(data, vertices + index * 32)
            source.positions.append((x, y, z))
            source.uvs.append((u, v))
            if reflective:
                source.normals.append(normal_unpack(normal))
            source.lightmap_uvs.append(LIGHTMAP_VERTEX.unpack_from(data, lightmaps + index * 8)[1:])
        source.surfaces = []
        for index in range(count):
            a, b, c = surfaces[first + index]
            if a == b or b == c or a == c:
                continue
            if max(a, b, c) >= vertex_count:
                source.reason = "a surface names a vertex past its buffer"
                return source
            source.triangles.append((a, b, c))
            source.surfaces.append(index)
        return source

    # ---------- the models

    def models(self, skip=frozenset(), overrides=None, extra=()):
        """skip: parts' file offsets to leave out; overrides: {part's file
        offset: (vertex bytes, vertex count, strip)} for parts another trim
        changed; extra: parts another trim added, (the model's file offset,
        the part it was made from's, (vertex bytes, vertex count, strip),
        key), each a source with its key as .extra"""
        data = self.data
        self.overrides = overrides or {}
        for instance in self.xmap.tags_of("mode"):
            if instance.offset < 0:
                continue
            shaders = self.block(0, instance.offset + MODEL_SHADERS, SHADER_REFERENCE_SIZE)
            seen = set()
            for geometry_index, geometry in enumerate(self.block(0, instance.offset + MODEL_GEOMETRIES, GEOMETRY_SIZE)):
                for part in self.block(0, geometry + GEOMETRY_PARTS, PART_SIZE):
                    if part in skip:
                        continue
                    source = self.part(instance, part, shaders, seen)
                    if source is not None:
                        source.geometry = ("g", geometry_index)
                        yield source
            added = []
            for model, at, override, key in extra:
                if model == instance.offset:
                    source = self.part(instance, at, shaders, set(), override)
                    source.extra = key
                    # (phase FPS: an added geometry's parts share the insert their block was made in; the
                    # geometries in the order they were added)
                    if isinstance(key, dict) and "parts" in key:
                        if not any(key["parts"] is other for other in added):
                            added.append(key["parts"])
                        source.geometry = ("a", next(k for k, other in enumerate(added) if other is key["parts"]))
                    yield source

    def part(self, instance, at: int, shaders: list, seen: set, override=None):
        data = self.data
        element = at - self.regions[0][0]
        vertex_type = struct.unpack_from("<h", data, at + PART_VERTEX_BUFFER + BUFFER_TYPE)[0]
        vertex_count = i32(data, at + PART_VERTEX_BUFFER + BUFFER_COUNT)
        strip_type = struct.unpack_from("<h", data, at + PART_TRIANGLE_BUFFER + TRIANGLE_BUFFER_TYPE)[0]
        triangle_count = i32(data, at + PART_TRIANGLE_BUFFER + TRIANGLE_BUFFER_COUNT)
        source = Source(KIND_MODEL, instance.name, 0, element, vertex_count, [], [])
        shader_index = struct.unpack_from("<h", data, at + PART_SHADER_INDEX)[0]
        shader = (self.tag(u32(data, shaders[shader_index] + 12)) if 0 <= shader_index < len(shaders) else None)
        # (every part, whatever its shader: the native paths draw most from
        # the block, dc_xbox_native.c's transparent path its transparent
        # shaders', and the device reads it back for the rest)
        if not shader:
            source.reason = "its shader is missing"
            return source
        if (vertex_type != VERTEX_TYPE_MODEL or strip_type != TRIANGLE_BUFFER_STRIP or vertex_count <= 0 or
                triangle_count <= 0):
            source.reason = "its buffers are not a precompiled strip of model_compressed vertices"
            return source
        vertices = self.buffer_data(0, at + PART_VERTEX_BUFFER)
        indices_at = self.buffer_data(0, at + PART_TRIANGLE_BUFFER, TRIANGLE_BUFFER_OBJECT)
        if (vertices, indices_at) in seen:
            source.reason = "its buffers are another part's"
            return source
        seen.add((vertices, indices_at))
        source.data_offset = vertices - self.regions[0][0]
        source.data_size = vertex_count * 32
        source.index_offset = indices_at - self.regions[0][0]
        source.index_size = (triangle_count + 2) * 2
        override = override or getattr(self, "overrides", {}).get(at)
        if override:
            # (as another trim left it: its vertices are bytes of the original's)
            vertex_bytes, vertex_count, indices = override
            data, vertices = vertex_bytes, 0
            source.vertex_count = vertex_count
        else:
            indices = struct.unpack_from(f"<{triangle_count + 2}H", data, indices_at)
        if max(indices) >= vertex_count:
            source.reason = "its strip names a vertex past its buffer"
            return source
        source.shader = shader
        source.normals, source.skins = [], []
        for index in range(vertex_count):
            x, y, z, normal, _, _, u, v, node0, node1, weight = MODEL_VERTEX.unpack_from(data, vertices + index * 32)
            source.positions.append((x, y, z))
            source.uvs.append((u, v))
            source.normals.append(normal_unpack(normal))
            # (the weight as the NV2A reads it, NORMSHORT1: not the low byte
            # rasterizer_geometry.c's decompressor takes)
            source.skins.append((node0 // 3, node1 // 3, max(0, min(255, round(weight * 255.0 / 32767.0)))))
        source.triangles = strip_triangles(indices)
        return source


# ---------- meshlets

@dataclass
class Meshlet:
    vertices: list              # the source's vertex indices, in the meshlet's order
    strips: list                # sub-strips of local indices
    surfaces: list              # each strip triangle's surface (structure), in strip order
    positions: list = None      # (version 2) each local vertex's position, 0..its count - 1
    facing_node: int = NO_NODE  # (facing) the one node of a meshlet facing away from the eye
    pieces: list = None         # (phase G1) each piece's (a surface of it, its first strip), or None
    members: list = None        # (phase ML, meshlet_merge.py) [(original number, strips, origin in steps)] of the meshlets merged


def share_positions(meshlet: Meshlet, quantised: list) -> None:
    """(version 2) the meshlet's vertices ordered with the first of each
    distinct quantised position first (in their order), then the others (in
    theirs), the strips renumbered; meshlet.positions each vertex's
    position, the first ones their own"""
    first = {}
    for local, q in enumerate(quantised):
        first.setdefault(q, local)
    order = sorted(range(len(quantised)), key=lambda local: (first[quantised[local]] != local, local))
    renumber = {old: new for new, old in enumerate(order)}
    meshlet.vertices = [meshlet.vertices[old] for old in order]
    meshlet.strips = [[renumber[x] for x in strip] for strip in meshlet.strips]
    meshlet.positions = [renumber[first[quantised[old]]] for old in order]


def build_meshlets(triangles: list, surfaces: list = None, positions: list = None,
                   budget: int = MESHLET_VERTICES, admit=None) -> list:
    """the triangles (each wound as drawn) as meshlets of at most budget
    vertices, each a set of sub-strips. A meshlet grows from the free
    triangle with the fewest free neighbours; each strip is grown greedily
    across edges, each rotation of its first triangle tried, within the
    meshlet's vertices; the next strip of a meshlet starts at a free
    triangle beside it (fewest free neighbours first), so a meshlet stays
    in one piece"""
    by_edge = {}
    for t, (a, b, c) in enumerate(triangles):
        for x, y in ((a, b), (b, c), (c, a)):
            by_edge.setdefault((x, y), t)      # (a second triangle on an edge: not a manifold, the first kept)
    by_vertex = defaultdict(list)
    for t, triangle in enumerate(triangles):
        for x in triangle:
            by_vertex[x].append(t)
    used = [False] * len(triangles)

    def neighbours(t):
        a, b, c = triangles[t]
        out = []
        for x, y in ((a, b), (b, c), (c, a)):
            s = by_edge.get((y, x))
            if s is not None and s != t:
                out.append(s)
        return out

    free = [len(neighbours(t)) for t in range(len(triangles))]

    def use(t):
        used[t] = True
        for s in neighbours(t):
            if free[s]:
                free[s] -= 1

    def across(position, x, y):
        """the free triangle continuing a strip that ends x, y with its next
        index at position (odd: wound s[k-1], s[k-2], s[k], the edge y -> x),
        and its third vertex"""
        s = by_edge.get((y, x) if position & 1 else (x, y))
        if s is None or used[s] or (admit is not None and not admit(seed_now[0], s)):
            return None
        return s, (set(triangles[s]) - {x, y}).pop()

    def trial(t, rotation, members, room_triangles, room_indices):
        """a strip from t's rotation, grown while its vertices, triangles and
        indices fit: its indices and triangles (not used yet)"""
        a, b, c = triangles[t]
        corners = ((a, b, c), (b, c, a), (c, a, b))[rotation]
        strip = list(corners)
        taken = [t]
        fresh = set(corners) - members
        if len(members) + len(fresh) > budget or room_triangles < 1 or room_indices < 4:
            return None
        seen = {t}
        while len(taken) < room_triangles and len(strip) + 2 <= room_indices:
            found = across(len(strip), strip[-2], strip[-1])
            if not found or found[0] in seen:
                break
            s, z = found
            if z not in members and z not in fresh:
                if len(members) + len(fresh) + 1 > budget:
                    break
                fresh.add(z)
            seen.add(s)
            taken.append(s)
            strip.append(z)
        return strip, taken, fresh

    order = sorted(range(len(triangles)), key=lambda t: (free[t], t))
    cursor = 0
    seed_now = [None]
    meshlets = []
    # (the triangles in the Morton order of their centres, for the free
    # triangle nearest a meshlet when none touches it: a meshlet takes the
    # nearby pieces of a material, not only the one it began in)
    centres = None
    if positions is not None:
        centres = [tuple(sum(positions[x][axis] for x in triangle) / 3 for axis in range(3)) for triangle in triangles]
        low = [min(c[axis] for c in centres) for axis in range(3)]
        size = max(max(c[axis] for c in centres) - low[axis] for axis in range(3)) or 1.0

        def morton(c):
            code = 0
            cells = [min(1023, int((c[axis] - low[axis]) / size * 1023)) for axis in range(3)]
            for bit in range(10):
                for axis in range(3):
                    code |= ((cells[axis] >> bit) & 1) << (bit * 3 + axis)
            return code
        spatial = sorted(range(len(triangles)), key=lambda t: morton(centres[t]))
        spatial_position = {t: index for index, t in enumerate(spatial)}

    def nearest_free(around, center):
        if centres is None:
            return None
        middle = spatial_position[around]
        best = None
        for index in range(max(0, middle - 128), min(len(spatial), middle + 129)):
            t = spatial[index]
            if not used[t] and (admit is None or admit(seed_now[0], t)):
                distance = math.dist(centres[t], center)
                if best is None or distance < best[0]:
                    best = (distance, t)
        return best[1] if best else None

    while True:
        while cursor < len(order) and used[order[cursor]]:
            cursor += 1
        if cursor >= len(order):
            break
        # the seed: the free triangle with the fewest free neighbours now
        seed = min((t for t in order[cursor:cursor + 4096] if not used[t]), key=lambda t: (free[t], t))
        seed_now[0] = seed
        members = set()
        vertex_order = []
        strips, strip_surfaces = [], []
        candidates = {seed}
        last = seed
        meshlet_triangles_count = meshlet_indices = 0
        while True:
            if not candidates:
                # none beside it: the free triangle nearest it
                if len(members) + 3 > budget:
                    break
                center = tuple(sum(positions[x][axis] for x in members) / len(members) for axis in range(3)) \
                    if centres is not None and members else None
                found = nearest_free(last, center) if center else None
                if found is None:
                    break
                candidates.add(found)
            start = min(candidates, key=lambda t: (free[t], t))
            candidates.discard(start)
            if used[start]:
                continue
            best = None
            for rotation in range(3):
                result = trial(start, rotation, members, MESHLET_TRIANGLES - meshlet_triangles_count,
                               MESHLET_INDICES - meshlet_indices)
                if result and (best is None or len(result[1]) > len(best[1]) or
                               (len(result[1]) == len(best[1]) and len(result[2]) < len(best[2]))):
                    best = result
            if best is None:
                continue
            strip, taken, fresh = best
            last = start
            meshlet_triangles_count += len(taken)
            meshlet_indices += len(strip) + 1        # (and the pad that may begin the next on an even index)
            for x in strip:
                if x not in members:
                    members.add(x)
                    vertex_order.append(x)
            for t in taken:
                use(t)
            strips.append(strip)
            if surfaces is not None:
                strip_surfaces.append([surfaces[t] for t in taken])
            if len(members) >= budget or meshlet_triangles_count >= MESHLET_TRIANGLES or \
                    meshlet_indices + 4 > MESHLET_INDICES:
                break
            # the next: free triangles beside the meshlet (sharing a vertex)
            for x in strip:
                for t in by_vertex[x]:
                    if not used[t] and (admit is None or admit(seed, t)):
                        candidates.add(t)
        local = {x: index for index, x in enumerate(vertex_order)}
        meshlets.append(Meshlet(vertex_order, [[local[x] for x in strip] for strip in strips],
                                [s for row in strip_surfaces for s in row] if surfaces is not None else []))
    return meshlets


# ---------- phase G1: a structure meshlet's subcluster pieces

# convert --trim-geom-pieces MAPS (an internal note; N104's G): {region: {a BSP
# surface: its signature's number}} for the BSPs whose structure meshlets are cut into pieces, or None. A surface's
# signature is the set of (subcluster, the marks on its reference) that name it (subcluster_signatures): the game's
# surface flags are the OR of its shown subclusters' surfaces less the marked ones a window leaves out
# (structure_visibility.c), so two surfaces of one signature are always shown together
PIECES = None
# (a meshlet's pieces at most: the runtime's shown pieces are one word)
PIECES_MOST = 32
FLAG_PIECES = 16
# (a structure block's header, FLAG_PIECES: the offset from the block to its pieces' table)
HEADER_PIECES = 60
# (phase BAE: a structure block that is a far version, far_versions.py: FLAG_FAR, and at HEADER_FAR the offset from
# the block to its record: "FARV", its eye box's low and high corners, the count of the runs of the surfaces it
# replaces and a pad word, then each run's first surface and count, u32 each)
FLAG_FAR = 0x40
HEADER_FAR = 56
# (phase ML, meshlet_merge.py: a structure block whose meshlets were merged: at HEADER_MERGE the offset from the block to
# its table, u32 a meshlet count, then each meshlet's u16 member count and each member's u16 original number, u16 strips
# and i32 x 3 origin (position steps). The game ignores it; the HVIS bake reads the unmerged meshlets through it)
HEADER_MERGE = 44
MERGE = False
MERGE_STATS = {}
PIECE = struct.Struct("<HHHBB")                  # 8: surface, first index byte, first triangle, positions low, high
# (the game sets its surface flags one at a time past this many in a view: a BSP of more surfaces than it could be
# cut mid-subcluster, and its signatures not hold. render.h's multiplayer MAXIMUM_RENDERED_ENVIRONMENT_SURFACES)
PIECES_SURFACES_MOST = 9216
PIECES_STATS = {}
SURFACE_INDEX_MASK = 0x0FFFFFFF                  # (a subcluster's surface reference: bits 28-30 the converter's marks)


def subcluster_signatures(xmap, marks: dict = None) -> tuple:
    """each BSP's surfaces' signatures, {region: {surface: number}}, and each
    BSP's surface count {region: count}. marks: {region: {surface: bits}},
    the marks the trim will put on every reference to those surfaces
    (glow_bake.marks_of's); a reference's own high bits count too"""
    from .glow_bake import SBSP_CLUSTERS, CLUSTER_SIZE, CLUSTER_SUBCLUSTERS, SUBCLUSTER_SIZE, SUBCLUSTER_SURFACES
    reader, data = Reader(xmap), xmap.data
    out, counts = {}, {}
    for region in range(1, len(reader.regions)):
        file_offset, base, _ = reader.regions[region]
        root = file_offset + u32(data, file_offset) - base
        counts[region] = len(reader.block(region, root + SBSP_SURFACES, 6))
        named = defaultdict(set)
        bits = (marks or {}).get(region, {})
        number = 0
        for cluster in reader.block(region, root + SBSP_CLUSTERS, CLUSTER_SIZE):
            for subcluster in reader.block(region, cluster + CLUSTER_SUBCLUSTERS, SUBCLUSTER_SIZE):
                for reference in reader.block(region, subcluster + SUBCLUSTER_SURFACES, 4):
                    index = struct.unpack_from("<i", data, reference)[0]
                    surface = index & SURFACE_INDEX_MASK
                    named[surface].add((number, (index & ~SURFACE_INDEX_MASK & 0xFFFFFFFF) | bits.get(surface, 0)))
                number += 1
        numbers = {}
        out[region] = {surface: numbers.setdefault(frozenset(pairs), len(numbers)) for surface, pairs in named.items()}
    return out, counts


def strip_triangles_wound(strip) -> list:
    """a sub-strip's triangles as the walk draws them (the odd ones turned),
    each (a, b, c) of local indices"""
    return [(strip[t + 1], strip[t], strip[t + 2]) if t & 1 else (strip[t], strip[t + 1], strip[t + 2])
            for t in range(len(strip) - 2)]


def piece_meshlets(source: Source, meshlets: list, signatures: dict, stats: dict) -> None:
    """(phase G1) each of a structure source's meshlets with its triangles
    grouped by their surfaces' signatures, each group stripped again on its
    own (build_meshlets', within the meshlet's vertices), the groups in the
    order the meshlet first met them; meshlet.pieces each group's (a surface
    of it, its first strip). A meshlet whose groups do not fit the runtime's
    room (indices, PIECES_MOST) is kept as it was, without pieces"""
    for meshlet in meshlets:
        stats["meshlets"] = stats.get("meshlets", 0) + 1
        stats["indices_before"] = stats.get("indices_before", 0) + sum(len(s) for s in meshlet.strips)
        triangles, surfaces = [], []
        for strip in meshlet.strips:
            triangles += strip_triangles_wound(strip)
        surfaces = list(meshlet.surfaces)
        groups = {}
        for t, surface in enumerate(surfaces):
            # (no surface, or one no subcluster names: a signature of its own)
            key = signatures.get(source.first_surface + surface) if surface != NO_SURFACE else None
            groups.setdefault(("s", surface) if key is None else key, []).append(t)
        if len(groups) == 1:
            meshlet.pieces = [(surfaces[0], 0)]
            stats["whole"] = stats.get("whole", 0) + 1
            stats["pieces"] = stats.get("pieces", 0) + 1
            stats["indices_after"] = stats.get("indices_after", 0) + sum(len(s) for s in meshlet.strips)
            continue
        if len(groups) > PIECES_MOST:
            stats["kept_most"] = stats.get("kept_most", 0) + 1
            stats["indices_after"] = stats.get("indices_after", 0) + sum(len(s) for s in meshlet.strips)
            continue
        strips, strip_surfaces, pieces = [], [], []
        for members in groups.values():
            chosen = [tuple(meshlet.vertices[x] for x in triangles[t]) for t in members]
            built = build_meshlets(chosen, [surfaces[t] for t in members], source.positions, MESHLET_VERTICES)
            pieces.append((surfaces[members[0]], len(strips)))
            for sub in built:
                strips += [[sub.vertices[x] for x in strip] for strip in sub.strips]
                strip_surfaces += sub.surfaces
        # (the vertices by the pieces that use their position: the first, then the last, then as met; so a
        # piece's positions are its own, after the ones it shares with the pieces before it, and before the ones
        # it shares with the pieces after it: each piece's range of positions is short)
        users = {}
        met = {}
        piece_of_strip = []
        for number, (_, first) in enumerate(pieces):
            end = pieces[number + 1][1] if number + 1 < len(pieces) else len(strips)
            piece_of_strip += [number] * (end - first)
        for strip, number in zip(strips, piece_of_strip):
            for x in strip:
                key = tuple(source.positions[x])
                low, high = users.get(key, (number, number))
                users[key] = (min(low, number), max(high, number))
                met.setdefault(x, len(met))
        order = sorted(met, key=lambda x: (*users[tuple(source.positions[x])], met[x]))
        if sorted(order) != sorted(meshlet.vertices) or sum(len(s) + 1 for s in strips) > MESHLET_INDICES or \
                len(strip_surfaces) != len(surfaces):
            stats["kept_room"] = stats.get("kept_room", 0) + 1
            stats["indices_after"] = stats.get("indices_after", 0) + sum(len(s) for s in meshlet.strips)
            continue
        local = {x: index for index, x in enumerate(order)}
        meshlet.vertices = order
        meshlet.strips = [[local[x] for x in strip] for strip in strips]
        meshlet.surfaces = strip_surfaces
        meshlet.pieces = pieces
        stats["cut"] = stats.get("cut", 0) + 1
        stats["pieces"] = stats.get("pieces", 0) + len(pieces)
        stats["indices_after"] = stats.get("indices_after", 0) + sum(len(s) for s in strips)


def triangle_node(skins: list, triangle) -> int:
    """the one node a triangle's vertices follow, NO_NODE where any is
    blended or two follow different nodes"""
    nodes = set()
    for x in triangle:
        node0, node1, weight = skins[x]
        if not (node0 == node1 or weight == 255):
            return NO_NODE
        nodes.add(node0)
    return nodes.pop() if len(nodes) == 1 else NO_NODE


def facing_away(positions: list, triangle, eye, least: float = 0.0) -> bool:
    """the triangle (wound as drawn) faces away from the eye: its outward
    normal (the winding's opposite: the Xbox's vertex normals point that
    way) and the ray from the eye to its centre at an angle whose cosine is
    more than least"""
    a, b, c = (positions[x] for x in triangle)
    u = (b[0] - a[0], b[1] - a[1], b[2] - a[2])
    v = (c[0] - a[0], c[1] - a[1], c[2] - a[2])
    n = (u[2] * v[1] - u[1] * v[2], u[0] * v[2] - u[2] * v[0], u[1] * v[0] - u[0] * v[1])
    ray = tuple((a[k] + b[k] + c[k]) / 3 - eye[k] for k in range(3))
    size = math.sqrt(sum(x * x for x in n) * sum(x * x for x in ray))
    return size > 0.0 and sum(n[k] * ray[k] for k in range(3)) > least * size


def facing_meshlets(source: Source, eyes: dict) -> list:
    """(facing) the part's meshlets: its triangles facing away from most eyes
    of their one node (eyes: {node: [eye, ...]}) in meshlets of one node,
    each marked with it, and the rest as build_meshlets groups them"""
    away = []
    for triangle in source.triangles:
        node = triangle_node(source.skins, triangle)
        seen = eyes.get(node) if node != NO_NODE else None
        away.append(node if seen and sum(facing_away(source.positions, triangle, eye, FACING_AWAY)
                                         for eye in seen) >= FACING_SHARE * len(seen) else None)
    front = [t for t, node in zip(source.triangles, away) if node is None]
    back = [(t, node) for t, node in zip(source.triangles, away) if node is not None]
    meshlets = build_meshlets(front, None, source.positions) if front else []
    if back:
        triangles, nodes = [t for t, _ in back], [node for _, node in back]
        marked = build_meshlets(triangles, None, source.positions, FACING_MESHLET_VERTICES,
                                admit=lambda a, b: nodes[a] == nodes[b])
        for meshlet in marked:
            meshlet.facing_node = triangle_node(source.skins, [meshlet.vertices[x] for x in meshlet.strips[0][:3]])
        meshlets += marked
    return meshlets


def group_by_node(meshlets: list, skins: list) -> None:
    """a model's meshlets' vertices in runs of one node (the runtime draws a
    run of one node's vertices through that node's matrix, and skins only
    the blended ones): ordered by their node, the blended last, and the
    strips renumbered"""
    for meshlet in meshlets:
        def key(local):
            node0, node1, weight = skins[meshlet.vertices[local]]
            single = node0 == node1 or weight == 255
            return (0, node0, 0) if single else (1, node0, node1)
        order = sorted(range(len(meshlet.vertices)), key=key)
        renumber = {old: new for new, old in enumerate(order)}
        meshlet.vertices = [meshlet.vertices[old] for old in order]
        meshlet.strips = [[renumber[x] for x in strip] for strip in meshlet.strips]


def meshlet_triangles(meshlet: Meshlet) -> list:
    """its triangles in the source's vertices, each wound as drawn"""
    out = []
    for strip in meshlet.strips:
        for triangle in strip_triangles(strip):
            out.append(tuple(meshlet.vertices[x] for x in triangle))
    return out


def device_strip(meshlets: list) -> list:
    """a model part's meshlets as one strip in the block's vertex numbering
    (its meshlets' vertices one after another), its sub-strips joined by
    degenerate triangles, each begun on an even index: what the device draws
    a GEOM part from (dc_xbox_pvr.c reads the block back into the Xbox's
    format for the draws it still makes: camouflage, a shield's modifier
    shader), and the length the trim sets the part's triangle buffer's count
    from"""
    out = []
    base = 0
    for meshlet in meshlets:
        for strip in meshlet.strips:
            mapped = [base + x for x in strip]
            if out:
                out += [out[-1], mapped[0]]
                if len(out) & 1:
                    out.append(mapped[0])
            out += mapped
        base += len(meshlet.vertices)
    return out


# ---------- quantisation

def grid_step(extent: float, limit: int = 32767) -> float:
    """the smallest power of two step that holds +-extent in limit steps"""
    step = 2.0 ** -16
    while extent / step > limit:
        step *= 2.0
    return step


def sphere_of(points: list) -> tuple:
    """a bounding sphere: the box's centre and the farthest point's distance"""
    xs, ys, zs = zip(*points)
    center = ((min(xs) + max(xs)) / 2, (min(ys) + max(ys)) / 2, (min(zs) + max(zs)) / 2)
    radius = max(math.dist(center, p) for p in points)
    return center, radius


def f32(value: float) -> float:
    return struct.unpack("<f", struct.pack("<f", value))[0]


def clamp16(value: int) -> int:
    if not -32768 <= value <= 32767:
        raise ValueError(f"{value} doesn't fit 16 bits")
    return value


def snap8(value: float) -> int:
    return max(-127, min(127, round(value * 127.0)))


# ---------- a block

@dataclass
class Block:
    source: Source
    meshlets: list
    data: bytes
    position_step: float
    uv_step: float
    error: dict = field(default_factory=dict)


def half_extent(points: list) -> float:
    xs, ys, zs = zip(*points)
    return max(max(xs) - min(xs), max(ys) - min(ys), max(zs) - min(zs)) / 2


def position_grid(sources: list) -> float:
    """one step for every block of a BSP or model: shared vertices on the
    seams between blocks and between meshlets land on the same grid points.
    A structure meshlet's positions are about its own origin; a model part's
    about the part's (its nodes' matrices take the part's dequantisation
    once, not a meshlet's)"""
    extent = 0.0
    for source, meshlets in sources:
        if source.kind == KIND_MODEL:
            extent = max(extent, half_extent(source.positions))
            continue
        for meshlet in meshlets:
            extent = max(extent, half_extent([source.positions[x] for x in meshlet.vertices]))
    return grid_step(extent * 1.001 + 2.0 ** -12)


def structure_uv_step(source: Source, meshlets: list) -> float:
    """a structure block's base-coordinate step: the grid that holds its meshlets' largest half extent"""
    extent = 0.0
    for meshlet in meshlets:
        us, vs = zip(*(source.uvs[x] for x in meshlet.vertices))
        extent = max(extent, (max(us) - min(us)) / 2, (max(vs) - min(vs)) / 2)
    return grid_step(extent * 1.001 + 1e-6)


def encode(source: Source, meshlets: list, position_step: float, fit=None, dark=None, screens=False, shade_half=False,
           uv_step=None) -> Block:
    """fit: a baked first-person part's tint fit (fp_bake.py): its normals
    are its shades. dark: {(animation graph's tag index, animation): the
    bits of the meshlets that draw nothing} (fp_dark.py)"""
    dark_table = fp_dark.encode_table(dark, len(meshlets)) if dark and source.kind == KIND_MODEL else b""
    structure = source.kind == KIND_STRUCTURE
    from . import far_versions
    far_record = far_versions.FAR_RECORDS.get((source.region, source.first_surface)) if structure else None
    normals = source.normals is not None
    flags = (FLAG_NORMALS if normals else 0) | (FLAG_NODES if source.skins is not None else 0) | \
        (FLAG_FACING if any(meshlet.facing_node != NO_NODE for meshlet in meshlets) else 0) | \
        (FLAG_SHADED if fit else 0) | (FLAG_SHADE_HALF if fit and shade_half and not structure else 0) | (FLAG_DARK if dark_table else 0) | \
        (FLAG_PIECES if structure and any(meshlet.pieces for meshlet in meshlets) else 0) | \
        (FLAG_FAR if far_record else 0) | (FLAG_LIT if structure and source.light else 0) | \
        (FLAG_SCREENS if screens and not structure else 0)
    vertex_size = 16 + (4 if structure and normals else 0)
    # the structure's base coordinates on a grid of their own (a material's
    # coordinates never meet another's); a model's are the Xbox's int16 pair
    if structure:
        if uv_step is None:
            uv_step = structure_uv_step(source, meshlets)
    else:
        uv_step = XBOX_UV_STEP
    shared = structure and SHARED_POSITIONS
    records, vertex_bytes, index_bytes, surface_bytes = [], bytearray(), bytearray(), bytearray()
    position_bytes = bytearray()
    piece_rows = []                             # (phase G1) each meshlet's pieces' records
    part_origin = None
    if not structure:
        part_center, _ = sphere_of(source.positions)
        part_origin = tuple(round(c / position_step) for c in part_center)
    for meshlet in meshlets:
        points = [source.positions[x] for x in meshlet.vertices]
        center, radius = sphere_of(points)
        origin = part_origin or tuple(round(c / position_step) for c in center)
        if structure:
            us, vs = zip(*(source.uvs[x] for x in meshlet.vertices))
            uv_origin = (round((min(us) + max(us)) / 2 / uv_step), round((min(vs) + max(vs)) / 2 / uv_step))
            uv_origin_value = (uv_origin[0] * uv_step, uv_origin[1] * uv_step)
        else:
            uv_origin, uv_origin_value = (0, 0), (XBOX_UV_ORIGIN, XBOX_UV_ORIGIN)
        if shared:
            share_positions(meshlet, [tuple(round(c / position_step) - o for c, o in zip(source.positions[x], origin))
                                      for x in meshlet.vertices])
        vertex_offset = len(vertex_bytes)
        for x in meshlet.vertices:
            px, py, pz = source.positions[x]
            q = [clamp16(round(px / position_step) - origin[0]), clamp16(round(py / position_step) - origin[1]),
                 clamp16(round(pz / position_step) - origin[2])]
            u, v = source.uvs[x]
            if structure:
                quv = (clamp16(round(u / uv_step) - uv_origin[0]), clamp16(round(v / uv_step) - uv_origin[1]))
                lu, lv = source.lightmap_uvs[x]
                record = struct.pack("<3h2h2hH", *q, *quv, lu, lv, source.light(lu, lv) if source.light else 0)
                if normals:
                    n = source.normals[x]
                    record += struct.pack("<3bB", snap8(n[0]), snap8(n[1]), snap8(n[2]), 0)
            else:
                n = source.normals[x]
                node0, node1, weight = source.skins[x]
                record = struct.pack("<3h2h3b3B", *q, u, v, snap8(n[0]), snap8(n[1]), snap8(n[2]),
                                     node0, node1, weight)
            vertex_bytes += record
        index_offset = len(index_bytes)
        for strip in meshlet.strips:
            index_bytes += bytes(strip[:-1]) + bytes([strip[-1] | END_OF_STRIP])
        position_offset = len(position_bytes)
        if shared:
            for strip in meshlet.strips:
                named = [meshlet.positions[x] for x in strip]
                position_bytes += bytes(named[:-1]) + bytes([named[-1] | END_OF_STRIP])
        surface_offset = len(surface_bytes)
        triangle_count = sum(len(strip) - 2 for strip in meshlet.strips)
        if flags & FLAG_PIECES:
            piece_rows.append(piece_records(meshlet, shared))
        surface_low = surface_high = 0
        if structure:
            surface_bytes += struct.pack(f"<{len(meshlet.surfaces)}H", *meshlet.surfaces)
            real = [s for s in meshlet.surfaces if s != NO_SURFACE]
            surface_low, surface_high = (min(real), max(real)) if real else (0, 0)
        records.append([center, radius, tuple(o * position_step for o in origin), uv_origin_value, vertex_offset,
                        index_offset, surface_offset, len(meshlet.vertices), len(index_bytes) - index_offset,
                        triangle_count, surface_low, surface_high,
                        position_offset, len(set(meshlet.positions)) if shared else
                        meshlet.facing_node if flags & FLAG_FACING else 0])
    vertices_at = HEADER_SIZE + MESHLET_SIZE * len(meshlets)
    indices_at = vertices_at + len(vertex_bytes)
    surfaces_at = (indices_at + len(index_bytes) + 1) & ~1
    positions_at = surfaces_at + len(surface_bytes)
    map_at = ((positions_at + len(position_bytes) + 1) & ~1) if structure else 0
    block_vertices = sum(len(meshlet.vertices) for meshlet in meshlets)
    strip_length = len(device_strip(meshlets)) if not structure else 0
    out = bytearray(HEADER.pack(MAGIC, VERSION_SHARED if shared else VERSION, source.kind, vertex_size, flags,
                                len(meshlets), 0,
                                source.vertex_count, sum(r[9] for r in records), position_step, uv_step,
                                block_vertices, map_at, strip_length))
    out += bytes(HEADER_SIZE - len(out))
    if fit:
        struct.pack_into("<4f", out, HEADER_FIT, *fit)
    for (center, radius, origin, uv_origin, vertex_offset, index_offset, surface_offset, vertex_count, index_count,
         triangle_count, low, high, position_offset, position_count) in records:
        # (version 2: reserved0 the position bytes' offset, reserved1 the positions' count; a model
        # part's with FLAG_FACING: reserved1 the node of a meshlet facing away, NO_NODE for the others)
        out += MESHLET.pack(*center, radius, *origin, *uv_origin, vertices_at + vertex_offset,
                            indices_at + index_offset, surfaces_at + surface_offset if structure else 0,
                            positions_at + position_offset if shared else 0,
                            vertex_count, index_count, triangle_count, low, high, position_count)
    out += vertex_bytes + index_bytes
    out += bytes(surfaces_at - len(out)) + surface_bytes + position_bytes
    if structure:
        # each Xbox vertex's block vertex (its first, where meshlets share it):
        # the game's own reads of a material's vertices by a surface's
        # indices, and the device's, go through it
        out += bytes(map_at - len(out))
        reverse = [NO_SURFACE] * source.vertex_count
        base = 0
        for meshlet in meshlets:
            for local, x in enumerate(meshlet.vertices):
                # (a stand-in's new vertices, past the Xbox's, have no Xbox vertex: standins.py)
                if x < source.vertex_count and reverse[x] == NO_SURFACE:
                    reverse[x] = base + local
            base += len(meshlet.vertices)
        out += struct.pack(f"<{source.vertex_count}H", *reverse)
    if dark_table:
        out += bytes(-len(out) % 4)
        if len(out) // 4 > 0xFFFF:
            raise ValueError("a dark table past the header's u16 (in 4-byte units)")
        struct.pack_into("<H", out, HEADER_DARK, len(out) // 4)
        out += dark_table
    if flags & FLAG_PIECES:
        # (phase G1) the pieces' table: a u16 a meshlet, its first piece (and one past the last meshlet's), then
        # each piece's record (PIECE)
        out += bytes(-len(out) % 4)
        struct.pack_into("<I", out, HEADER_PIECES, len(out))
        firsts = [0]
        for rows in piece_rows:
            firsts.append(firsts[-1] + len(rows))
        out += struct.pack(f"<{len(firsts)}H", *firsts)
        out += bytes(-len(out) % 4)
        for rows in piece_rows:
            for row in rows:
                out += PIECE.pack(*row)
        PIECES_STATS["table_bytes"] = PIECES_STATS.get("table_bytes", 0) + len(out) - struct.unpack_from(
            "<I", out, HEADER_PIECES)[0]
    if structure and any(meshlet.members and len(meshlet.members) > 1 for meshlet in meshlets):
        # (phase ML) the merge's table
        out += bytes(-len(out) % 4)
        struct.pack_into("<I", out, HEADER_MERGE, len(out))
        out += struct.pack("<I", len(meshlets))
        for meshlet in meshlets:
            out += struct.pack("<H", len(meshlet.members))
            for number, strips, origin in meshlet.members:
                out += struct.pack("<HHiii", number, strips, *origin)
    if far_record:
        # (phase BAE) the far version's record (far_versions.py)
        out += bytes(-len(out) % 4)
        struct.pack_into("<I", out, HEADER_FAR, len(out))
        out += far_record
    out += bytes(-len(out) % 32)
    return Block(source, meshlets, bytes(out), position_step, uv_step)


def piece_records(meshlet: Meshlet, shared: bool) -> list:
    """(phase G1) a meshlet's pieces as PIECE records: a surface of it, its
    first index byte and triangle, and the positions its strips name, low
    and one past high (version 2's position bytes; version 1's vertices)"""
    if not meshlet.pieces:
        return []
    rows = []
    starts = [first for _, first in meshlet.pieces] + [len(meshlet.strips)]
    index = triangle = 0
    strip_number = 0
    for (surface, first), end in zip(meshlet.pieces, starts[1:]):
        assert first == strip_number
        named = [meshlet.positions[x] if shared else x for strip in meshlet.strips[first:end] for x in strip]
        rows.append((surface, index, triangle, min(named), max(named) + 1))
        for strip in meshlet.strips[first:end]:
            index += len(strip)
            triangle += len(strip) - 2
        strip_number = end
    return rows


# ---------- decoding (the runtime's reading, for the checker)

@dataclass
class DecodedMeshlet:
    center: tuple
    radius: float
    origin: tuple
    uv_origin: tuple
    positions: list
    uvs: list
    lightmap_uvs: list
    normals: list
    skins: list
    strips: list
    surfaces: list
    surface_range: tuple
    position_count: int = 0     # (version 2) its distinct positions
    position_strips: list = None  # (version 2) the strips by position
    facing_node: int = NO_NODE  # (a model part's, FLAG_FACING) the node of a meshlet facing away


def decode(blob: bytes) -> tuple:
    """a block's header fields and its meshlets, decoded as the runtime
    reads them (float32 arithmetic)"""
    magic, version, kind, vertex_size, flags, meshlet_count, _, vertex_count, triangle_count, position_step, \
        uv_step, block_vertices, map_at, strip_length = HEADER.unpack_from(blob, 0)
    if magic != MAGIC or version not in (VERSION, VERSION_SHARED):
        raise ValueError("not a GEOM block of this version")
    header = {"version": version, "kind": kind, "vertex_size": vertex_size, "flags": flags, "meshlets": meshlet_count,
              "vertices": vertex_count, "triangles": triangle_count, "position_step": position_step,
              "uv_step": uv_step, "block_vertices": block_vertices, "strip_length": strip_length,
              "xbox_map": list(struct.unpack_from(f"<{vertex_count}H", blob, map_at)) if map_at else []}
    if flags & FLAG_DARK:
        header["dark"] = fp_dark.decode_table(blob[4 * struct.unpack_from("<H", blob, HEADER_DARK)[0]:])
    if flags & FLAG_PIECES:
        at = struct.unpack_from("<I", blob, HEADER_PIECES)[0]
        firsts = struct.unpack_from(f"<{meshlet_count + 1}H", blob, at)
        records_at = (at + 2 * (meshlet_count + 1) + 3) & ~3
        header["pieces"] = [[PIECE.unpack_from(blob, records_at + PIECE.size * k) for k in range(a, b)]
                            for a, b in zip(firsts, firsts[1:])]
    if kind == KIND_STRUCTURE and struct.unpack_from("<I", blob, HEADER_MERGE)[0]:
        at = struct.unpack_from("<I", blob, HEADER_MERGE)[0]
        count = struct.unpack_from("<I", blob, at)[0]
        at += 4
        table = []
        for _ in range(count):
            n = struct.unpack_from("<H", blob, at)[0]
            at += 2
            members = []
            for _ in range(n):
                members.append(struct.unpack_from("<HHiii", blob, at))
                at += 16
            table.append([(number, strips, (ox, oy, oz)) for number, strips, ox, oy, oz in members])
        header["merge"] = table
    out = []
    for index in range(meshlet_count):
        (cx, cy, cz, radius, ox, oy, oz, uo, vo, vertices_at, indices_at, surfaces_at, positions_at, count, index_count,
         triangles, low, high, position_count) = MESHLET.unpack_from(blob, HEADER_SIZE + index * MESHLET_SIZE)
        positions, uvs, lightmap_uvs, normals, skins = [], [], [], [], []
        for v in range(count):
            at = vertices_at + v * vertex_size
            qx, qy, qz, qu, qv = struct.unpack_from("<5h", blob, at)
            positions.append((f32(ox + f32(qx * position_step)), f32(oy + f32(qy * position_step)),
                              f32(oz + f32(qz * position_step))))
            uvs.append((f32(uo + f32(qu * uv_step)), f32(vo + f32(qv * uv_step))))
            if kind == KIND_STRUCTURE:
                lightmap_uvs.append(struct.unpack_from("<2h", blob, at + 10))
                if flags & FLAG_NORMALS:
                    normals.append(tuple(n / 127.0 for n in struct.unpack_from("<3b", blob, at + 16)))
            else:
                normals.append(tuple(n / 127.0 for n in struct.unpack_from("<3b", blob, at + 10)))
                skins.append(struct.unpack_from("<3B", blob, at + 13))
        strips, strip = [], []
        for byte in blob[indices_at:indices_at + index_count]:
            strip.append(byte & 0x7F)
            if byte & END_OF_STRIP:
                strips.append(strip)
                strip = []
        if strip:
            raise ValueError("a meshlet's indices end inside a strip")
        surfaces = list(struct.unpack_from(f"<{triangles}H", blob, surfaces_at)) if surfaces_at else []
        position_strips = None
        if version == VERSION_SHARED:
            position_strips, strip = [], []
            for byte in blob[positions_at:positions_at + index_count]:
                strip.append(byte & 0x7F)
                if byte & END_OF_STRIP:
                    position_strips.append(strip)
                    strip = []
            if strip:
                raise ValueError("a meshlet's positions end inside a strip")
        facing_node = position_count if kind == KIND_MODEL and flags & FLAG_FACING else NO_NODE
        out.append(DecodedMeshlet((cx, cy, cz), radius, (ox, oy, oz), (uo, vo), positions, uvs, lightmap_uvs,
                                  normals, skins, strips, surfaces, (low, high),
                                  0 if kind == KIND_MODEL else position_count, position_strips, facing_node))
    return header, out


def unmerge(header: dict, meshlets: list) -> list:
    """(phase ML) a block's meshlets as they were before meshlet_merge.py: each merged meshlet cut back into its members, in
    their original order, with the positions each member's own origin gave them (what the unmerged conversion decodes to,
    bit for bit: positions, strips, surfaces, so the HVIS bake's inputs are the unmerged map's). A block without a
    table is returned as it is"""
    table = header.get("merge")
    if not table:
        return meshlets
    step = header["position_step"]
    out = {}
    for merged, members in zip(meshlets, table):
        absolute = []
        merged_origin = tuple(round(o / step) for o in merged.origin)
        for p in merged.positions:
            index = tuple(round(c / step) for c in p)
            again = tuple(f32(f32(o * step) + f32((i - o) * step)) for i, o in zip(index, merged_origin))
            if again != tuple(p):
                raise ValueError("a merged meshlet's position is not on its grid (an index past 2^24 steps?)")
            absolute.append(index)
        at = 0
        triangles_at = 0
        for number, strips, origin in members:
            mine = merged.strips[at:at + strips]
            triangles = sum(len(strip) - 2 for strip in mine)
            positions = [tuple(f32(f32(o * step) + f32((i - o) * step)) for i, o in zip(index, origin)) for index in absolute]
            out[number] = DecodedMeshlet(merged.center, merged.radius, tuple(f32(o * step) for o in origin), merged.uv_origin,
                                         positions, merged.uvs, merged.lightmap_uvs, merged.normals, merged.skins, mine,
                                         merged.surfaces[triangles_at:triangles_at + triangles], merged.surface_range)
            at += strips
            triangles_at += triangles
    return [out[number] for number in sorted(out)]


# ---------- the whole map

# CONSOLE A/B CANDIDATE (convert --trim-sky-meshlet-vertices N; the internal notes/
# technique-audit.md): the sky models' meshlets at most N vertices, so that
# more lie wholly in front of the eye (strips, not clipped a triangle at a
# time) or wholly behind it. Flycast measured it slower (Blood Gulch's sky
# layers 2.48 -> 2.79 ms at 24); a converter choice, so a disc pair, not a
# runtime switch. None: MESHLET_VERTICES
SKY_MESHLET_VERTICES = None

# phase MF6 (trim --trim-sky-subdivide DEGREES, the project plan D196; the menu's map only): the console draws every sky draw
# at one fixed depth (dc_pvr.c SKY_DEPTH, so the sky's layers keep the game's order), and the PVR's perspective
# correction is that depth (1/w): a sky's textures are drawn affinely. On the menu the planet is one quad whose edges
# span 85 degrees from the eye, and its disc bent along the quad's diagonal into a smeared finger. A sky part whose
# largest triangle edge spans more than twice DEGREES is cut into an n x n grid of each triangle (n its largest
# edge / DEGREES, rounded up; every triangle of the part the same n, so no edge is cut twice differently), so the
# affine error, about the square of a triangle's angle, falls n^2 times. 0: off
SKY_SUBDIVIDE = 0.0
SKY_SUBDIVIDE_MOST = 16
SKY_SUBDIVIDE_STATS = {}
# phase MPB (trim --trim-sky-disc-edge, off; the menu's map only): a sky part drawn with a disc's texture (sky_disc.py: the
# planet and the moon) cut to the circle, so its texture can be opaque
SKY_DISC_EDGE = False
SKY_DISC_STATS = {}


def _edge_degrees(a, b) -> float:
    la = math.sqrt(sum(c * c for c in a))
    lb = math.sqrt(sum(c * c for c in b))
    if not la or not lb:
        return 0.0
    return math.degrees(math.acos(max(-1.0, min(1.0, sum(x * y for x, y in zip(a, b)) / la / lb))))


def subdivide_sky(source: Source, degrees: float) -> int:
    """a sky part's triangles cut into an n x n grid each (SKY_SUBDIVIDE), its vertices interpolated (positions, the
    Xbox's int16 uvs, normals; each new vertex the first corner's skin, a sky's parts one node); n, 1 if left whole"""
    if not source.triangles or degrees <= 0:
        return 1
    largest = max(_edge_degrees(source.positions[t[i]], source.positions[t[(i + 1) % 3]])
                  for t in source.triangles for i in range(3))
    if largest <= 2 * degrees:
        return 1
    n = min(SKY_SUBDIVIDE_MOST, math.ceil(largest / degrees))
    positions, uvs, normals, skins = [], [], [], []
    found = {}

    def vertex(t, i, j):
        a, b, c = t
        wa, wb, wc = (n - i - j) / n, i / n, j / n
        if wb == 0 and wc == 0:
            key = ("v", a)
        elif wa == 0 and wc == 0:
            key = ("v", b)
        elif wa == 0 and wb == 0:
            key = ("v", c)
        else:
            # (a point on an edge or inside: the same point from either triangle of an edge, keyed by its corners'
            # indices and their weights in n-ths)
            weights = tuple(sorted(((a, n - i - j), (b, i), (c, j))))
            key = ("p",) + tuple(w for w in weights if w[1])
        if key in found:
            return found[key]
        pa, pb, pc = source.positions[a], source.positions[b], source.positions[c]
        ua, ub, uc = source.uvs[a], source.uvs[b], source.uvs[c]
        na, nb, nc = source.normals[a], source.normals[b], source.normals[c]
        position = tuple(wa * pa[k] + wb * pb[k] + wc * pc[k] for k in range(3))
        uv = tuple(int(round(wa * ua[k] + wb * ub[k] + wc * uc[k])) for k in range(2))
        normal = [wa * na[k] + wb * nb[k] + wc * nc[k] for k in range(3)]
        length = math.sqrt(sum(v * v for v in normal)) or 1.0
        found[key] = len(positions)
        positions.append(position)
        uvs.append(uv)
        normals.append(tuple(v / length for v in normal))
        skins.append(source.skins[a] if source.skins else None)
        return found[key]

    triangles = []
    for t in source.triangles:
        for i in range(n):
            for j in range(n - i):
                p00, p10, p01 = vertex(t, i, j), vertex(t, i + 1, j), vertex(t, i, j + 1)
                triangles.append((p00, p10, p01))
                if i + j + 1 < n:
                    triangles.append((p10, vertex(t, i + 1, j + 1), p01))
    SKY_SUBDIVIDE_STATS[source.shader.name if source.shader else source.name] = \
        (len(source.triangles), len(triangles), round(largest, 1), n)
    source.positions, source.uvs, source.normals = positions, uvs, normals
    source.skins = skins if source.skins else None
    source.triangles = triangles
    source.vertex_count = len(positions)
    return n


def sky_models(xmap) -> set:
    """the names of the models the scenario's skies draw (struct sky's
    model reference, its first field)"""
    names = set()
    for sky in xmap.tags_of("sky "):
        index = struct.unpack_from("<i", xmap.data, sky.offset + 12)[0]
        if index != -1:
            names.add(xmap.tags[index & 0xFFFF].name)
    return names


# phase N70 (lightmap_atlas.py): a merged structure material's members, {(region, first surface): [each member's
# surface count]}: its meshlets are made member by member, as each member's own were, so none spans two (a
# meshlet is transformed whole when any of its surfaces is seen)
STRUCTURE_MEMBERS = {}


def member_meshlets(source: Source, budget: int) -> list:
    """a merged structure material's meshlets, each member's triangles alone"""
    out, start = [], 0
    for count in STRUCTURE_MEMBERS[(source.region, source.first_surface)]:
        chosen = [t for t, surface in enumerate(source.surfaces) if start <= surface < start + count]
        if chosen:
            out += build_meshlets([source.triangles[t] for t in chosen], [source.surfaces[t] for t in chosen],
                                  source.positions, budget)
        start += count
    return out


def blocks_of(xmap, structure: bool = True, models: bool = True, skip=frozenset(), overrides=None,
              extra=()) -> tuple:
    """every block, and the sources that have none (with why); skip,
    overrides and extra: the parts other trims dropped, changed or added
    (Reader.models)"""
    reader = Reader(xmap)
    blocks, refused = [], []
    groups = defaultdict(list)          # a BSP's or a model's sources share a position grid
    if structure:
        from . import standins
        for source in reader.structure():
            if source.reason:
                refused.append(source)
            else:
                groups[("bsp", source.region)].append(source)
        # (phase DAM1: a map's hand-made stand-ins above reach, over each BSP's materials as they are now: trim's
        # --trim-standins; none by default)
        if standins.STANDINS:
            for group_key, sources in groups.items():
                report = standins.splice(sources)
                if report:
                    print(f"stand-ins: bsp {group_key[1]}: {report}")
    if models:
        for source in reader.models(skip, overrides, extra):
            if source.reason:
                refused.append(source)
            else:
                groups[("model", source.name)].append(source)
    if FP_UNSEEN is not None and models:
        FP_UNSEEN.process(groups)
    skies = sky_models(xmap) if SKY_MESHLET_VERTICES or SKY_SUBDIVIDE or SKY_DISC_EDGE else set()
    if SKY_SUBDIVIDE and xmap.map_type == MAP_TYPE_MENU:
        for key, sources in groups.items():
            if key[0] == "model" and key[1] in skies:
                for source in sources:
                    subdivide_sky(source, SKY_SUBDIVIDE)
    if SKY_DISC_EDGE and xmap.map_type == MAP_TYPE_MENU:
        from . import sky_disc
        by_shader = sky_disc.find(xmap)[1]
        SKY_DISC_STATS.clear()
        for key, sources in groups.items():
            if key[0] == "model" and key[1] in skies:
                scales = sky_disc.uv_scales(xmap, key[1])
                for source in sources:
                    disc = by_shader.get(source.shader.index) if source.shader and source.triangles else None
                    if disc:
                        whole = source.shader.name not in SKY_SUBDIVIDE_STATS
                        SKY_DISC_STATS[source.shader.name] = sky_disc.clip(
                            source, disc, *scales, sky_disc.SMALL_SEGMENTS if whole else sky_disc.SEGMENTS)
    for key, sources in groups.items():
        budget = SKY_MESHLET_VERTICES if SKY_MESHLET_VERTICES and key[0] == "model" and key[1] in skies else \
            MESHLET_VERTICES
        facing = FP_FACING.get(key[1]) if FP_FACING and key[0] == "model" else None
        built = [(source, facing_meshlets(source, facing) if facing else
                  member_meshlets(source, budget) if (source.region, source.first_surface) in STRUCTURE_MEMBERS else
                  build_meshlets(source.triangles, source.surfaces, source.positions, budget))
                 for source in sources]
        for source, meshlets in built:
            if source.skins is not None:
                group_by_node(meshlets, source.skins)
            # (phase G1: --trim-geom-pieces's BSPs)
            if PIECES is not None and source.kind == KIND_STRUCTURE and source.region in PIECES:
                piece_meshlets(source, meshlets, PIECES[source.region], PIECES_STATS)
        step = position_grid(built)
        if MERGE:
            # (phase ML: the grids are the unmerged meshlets'; meshlet_merge.py keeps each merged meshlet inside them)
            from . import far_versions, meshlet_merge
            merged = []
            for source, meshlets in built:
                if source.kind == KIND_STRUCTURE and not far_versions.FAR_RECORDS.get((source.region, source.first_surface)):
                    uv_step = structure_uv_step(source, meshlets)
                    meshlets = meshlet_merge.merge(source, meshlets, step, uv_step, MERGE_STATS)
                    source.extra_uv_step = uv_step
                merged.append((source, meshlets))
            built = merged
        for source, meshlets in built:
            fit = source.extra.get("fit") if isinstance(source.extra, dict) else None
            dark = None
            if FP_DARK and key[0] == "model" and FIRST_PERSON.search(key[1]) and source.skins is not None:
                dark = FP_DARK.marks(key[1], fp_dark.Part(source, meshlets, meshlet_triangles))
            screens = bool(source.extra.get("screens")) if isinstance(source.extra, dict) else False
            shade_half = bool(source.extra.get("shade_half")) if isinstance(source.extra, dict) else False
            blocks.append(encode(source, meshlets, step, fit, dark, screens, shade_half,
                                 getattr(source, 'extra_uv_step', None) if MERGE else None))
    return blocks, refused

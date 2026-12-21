"""Lightmap atlases: each BSP's lightmap pages packed into a few larger
pages, and each shader's structure materials on one atlas merged into one
(phase N70, N68's lever A: an internal note).

A structure material is a (shader, lightmap page) pair, and the game draws
each as its own run: the indoor maps lit into many small pages (Boarding
Action 25 pages, 131 drawn materials from 8 shaders), and each draw costs
about 60 us at 4 views beyond its vertices (N68). Packed, the same places
are sampled by fewer, larger materials. A 16-bit atlas holds its pages'
texels exactly; a VQ atlas's pages share its one codebook where each had
its own, each kept at the floor but up to about 5 dB under its own VQ (a
slight shift of tint here and there: cut tier 2, an internal note
lightmap-atlas-n70.md).

The trim plug-in runs this first (convert --lightmap-atlas SIZE), on the
map as the Xbox linked it, after the lightmap texels are baked (the
reflection bake's unlit share, and N69's glows: their pixel patches are
applied to the pages first, and the trims after it bake nothing more into
the lightmaps). It returns a new XboxMap whose BSPs are ordinary BSPs with
fewer pages and materials, so every later trim (the GEOM blocks, the
glows' marks, the hidden test's units) and every later plug-in (MATL's
records, BITM) reads them as it reads any map. Nothing in the game changes.

The packing (per BSP, pages largest first, each into the first atlas with
room; a power-of-two page in a slot aligned to its size, guillotine
splits, so a 2x2 VQ block never straddles two pages):
- a page joins only if it is RGB565, swizzled, one level, at most SIZE a
  side, drawn by one lightmap, and every lightmap vertex of it at least
  half a texel inside it (Halo's lightmapper leaves a texel's margin: a
  bilinear sample there reads none of the neighbour's texels, so the
  picture is the page's own; no border is needed);
- a page whose own VQ texture misses the floor (VQ_FLOOR, the bitmaps
  plug-in's lightmap floor: it is 16-bit today) goes into 16-bit atlases,
  the same texels; the others into VQ atlases, one codebook an atlas,
  accepted only if every page in it keeps the floor against its Xbox
  texels (a small page's blocks weighted up while it misses: a shared
  codebook otherwise starves it). The atlas's texels are the codebook's
  decode, so the bitmaps plug-in's VQ of it is exact;
- an atlas is the smallest power-of-two rectangle (at most SIZE a side,
  PLAIN_SIZE for a 16-bit one) holding its pages, its unused texels black;
- each atlas side from 64 to SIZE is tried, and the packing with the
  fewest drawn materials kept, among those whose textures take no more
  video memory than the pages do today (then the least video memory).

Each atlas is a bitmap of the BSP's lightmap tag (its pixels appended to
the map file, RGB565 swizzled, no mipmaps: no page had any), marked in its
registration point (MARKER, MARKER_VQ or MARKER_PLAIN) so the bitmaps
plug-in keeps the packing's choice; the pages it replaces leave the tag's
bitmaps block (renumbered: atlases first, then the pages kept), so they
are neither converted nor loaded. The BSP (rebuilt with tag_rebuild.py,
every pointer fixed):
- one lightmap an atlas, its materials one a (shader, permutation) of the
  pages' environment materials (not breakable, its buffers the compressed
  environment and lightmap vertices), the rest each its own; a merged
  material's vertices are its members' in turn, its lightmap vertices'
  (u, v) rewritten into the atlas (the Xbox's int16, 1/32767 of the atlas:
  0.008 texel at 256), its surfaces its members' with their vertex indices
  offset; its other fields (centroid, plane, lighting: read for
  transparent draws only) its first member's;
- the surfaces renumbered so each lightmap's materials' surfaces are
  contiguous and ascending (structure_bsp_find_material_for_surface's
  search), and every reference through the permutation: the leaves'
  surface references, each cluster's and subcluster's surface indices
  (their bits above SURFACE_INDEX_MASK kept), the materials' first surface;
- the clusters' predicted lightmap pages renamed to their atlases.
"""

import dataclasses
import struct
from collections import defaultdict
from dataclasses import dataclass, field

from . import geometry as G
from . import images, pvr, results, tag_walk, vq
from .tag_rebuild import Rebuild
from .xbox_bitmaps import (BITMAP_DATA_SIZE, BITMAP_GROUP_BITMAPS_OFFSET, FLAG_POWER_OF_TWO, FLAG_SWIZZLED,
                           bitmaps_of, decode_level, swizzle_masks, _expand5, _expand6, _spread_table)
from .xbox_map import XboxMap, group_name

# (phase BLD: the code a carried result is this code's: results.py)
CODE = results.code(__file__)

# struct structure_bsp (structure_bsp_definitions.h; tag_schema.json's offsets)
SBSP_LIGHTMAP_GROUP_INDEX = 0x0C
SBSP_SURFACE_REFERENCES, SBSP_SURFACES, SBSP_LIGHTMAPS, SBSP_CLUSTERS = 0xEC, 0xF8, 0x104, 0x134
SURFACE_REFERENCE_SIZE, SURFACE_SIZE = 8, 6
CLUSTER_SIZE, CLUSTER_PREDICTED, CLUSTER_SUBCLUSTERS, CLUSTER_SURFACE_INDICES = 104, 40, 52, 68
SUBCLUSTER_SIZE, SUBCLUSTER_SURFACE_INDICES = 36, 24
PREDICTED_SIZE = 8
LIGHTMAP_SIZE, LIGHTMAP_MATERIALS = G.LIGHTMAP_SIZE, G.LIGHTMAP_MATERIALS
MATERIAL_SIZE = G.MATERIAL_SIZE
MATERIAL_PERMUTATION, MATERIAL_BREAKABLE = 0x10, 0xAC
MATERIAL_UNCOMPRESSED_DATA, MATERIAL_COMPRESSED_DATA = 0xD8, G.MATERIAL_COMPRESSED_DATA
BUFFER_OFFSET = 12                         # struct vertex_buffer's file offset word (not a pointer)
DATA_ADDRESS = 12                          # struct tag_data's address
VERTEX_TYPE_LIGHTMAP = G.VERTEX_TYPE_LIGHTMAP
# the bits of a surface index the port marks (N69's glows: bits 28-30)
SURFACE_INDEX_MASK = 0x0FFFFFFF
# bitmap_data (xbox_bitmaps.py)
BITMAP_WIDTH, BITMAP_FORMAT, BITMAP_FLAGS, BITMAP_REGISTRATION = 0x04, 0x0C, 0x0E, 0x10
BITMAP_MIPMAPS, BITMAP_PIXELS = 0x14, 0x18
FORMAT_R5G6B5 = 6
BITMAP_GROUP_SEQUENCES, SEQUENCE_SIZE, SEQUENCE_FIRST = 0x54, 0x40, 0x20
# an atlas's registration point (never read for a lightmap): MARKER, then
# MARKER_VQ (the bitmaps plug-in makes it VQ, which is exact) or MARKER_PLAIN
# (16-bit)
MARKER, MARKER_VQ, MARKER_PLAIN = 0x4C41, 1, 2       # "AL"
VQ_FLOOR = 30.0                            # the bitmaps plug-in's (VQ_MINIMUM_PSNR)
VQ_SIZE_RATIO = 0.6                        # its VQ_MAXIMUM_SIZE_RATIO
WEIGHT_ROUNDS = 4                          # a starved page's blocks weighted up at most so many times
MARGIN = 0.5                               # texels a lightmap vertex must be inside its page
# a halved page's (phase N81): Halo's one-texel margin is half a halved texel,
# less the int16 (u, v)'s rounding (1/65535 of the page); a bilinear sample
# there reads at most 1.6% of the neighbour's texel
HALVED_MARGIN = 0.5 - 1 / 64
PIXEL_ALIGNMENT = 0x1000
# a 16-bit atlas's largest side: its pages are 16-bit today, and a larger one
# costs video memory beyond their own (256: today's lightmap cap)
PLAIN_SIZE = 256
# --lightmap-atlas exact (phase N81): the video memory a BSP's lightmaps may
# grow by, against the VQ atlas (the task's 130 KB, raised to 136 so that
# Chill Out's full-size atlas, +132.1 KB, qualifies as the count meant: it had
# measured Chill Out against its pages, not its VQ atlas; no other map's
# full-size atlas lies between 130 and 330 KB)
EXACT_ALLOWANCE = 136 * 1024


def u32(data, at):
    return struct.unpack_from("<I", data, at)[0]


def i32(data, at):
    return struct.unpack_from("<i", data, at)[0]


def i16(data, at):
    return struct.unpack_from("<h", data, at)[0]


# ---------- what a BSP has

@dataclass
class Material:
    at: int                     # file offset of its element
    shader: int                 # datum
    permutation: int
    first: int
    count: int
    vertex_count: int
    mergeable: bool
    data_offset: int = -1       # file offsets of its vertices and lightmap vertices
    lightmap_offset: int = -1
    objects: tuple = ()         # region offsets of its two buffer objects


@dataclass
class Lightmap:
    at: int
    bitmap: int
    materials: list
    materials_at: int           # region offset of its materials array (-1: none)


@dataclass
class Page:
    bitmap: object              # XboxBitmap
    lightmap: int               # index of the lightmap that draws it
    texels: list
    vq: bool = True             # its own VQ keeps the floor
    psnr: float = 0.0
    bytes: int = 0              # its texture's today (the bitmaps plug-in's choice)
    floor: float = VQ_FLOOR     # the least PSNR it may have in a VQ atlas
    why: str = ""               # why it stays alone ("": it may join)
    halved: bool = False        # at half each side in its atlas (--lightmap-atlas exact, halved)


@dataclass
class Atlas:
    kind: str                   # "vq" or "plain"
    size: int
    free: list = field(default_factory=list)
    pages: list = field(default_factory=list)      # (bitmap index, x, y)
    weights: dict = field(default_factory=dict)    # bitmap index -> block weight
    texels: list = None
    width: int = 0
    height: int = 0
    psnr: dict = field(default_factory=dict)       # bitmap index -> PSNR against its Xbox texels
    bytes: int = 0


class Bsp:
    def __init__(self, xmap, reader, region):
        self.region = region
        data = xmap.data
        self.file_offset, self.base, self.size = reader.regions[region]
        self.root = self.file_offset + u32(data, self.file_offset) - self.base
        self.lightmap_tag = i32(data, self.root + SBSP_LIGHTMAP_GROUP_INDEX)
        self.surfaces_at = reader.block(region, self.root + SBSP_SURFACES, SURFACE_SIZE)
        surfaces = [struct.unpack_from("<3H", data, at) for at in self.surfaces_at]
        self.lightmaps = []
        for at in reader.block(region, self.root + SBSP_LIGHTMAPS, LIGHTMAP_SIZE):
            materials = []
            for m in reader.block(region, at + LIGHTMAP_MATERIALS, MATERIAL_SIZE):
                materials.append(self.material(xmap, reader, m, surfaces))
            count, address = struct.unpack_from("<iI", data, at + LIGHTMAP_MATERIALS)
            self.lightmaps.append(Lightmap(at, i16(data, at), materials,
                                           address - self.base if count > 0 else -1))

    def material(self, xmap, reader, at, surfaces):
        data = xmap.data
        source = reader.material(self.region, at, surfaces)
        shader = u32(data, at + G.MATERIAL_SHADER)
        vertex_count = i32(data, at + G.MATERIAL_VERTICES + G.BUFFER_COUNT)
        material = Material(at, shader, i16(data, at + MATERIAL_PERMUTATION),
                            i32(data, at + G.MATERIAL_FIRST_SURFACE), i32(data, at + G.MATERIAL_SURFACE_COUNT),
                            vertex_count, False)
        lightmap_type = i16(data, at + G.MATERIAL_LIGHTMAP_VERTICES + G.BUFFER_TYPE)
        lightmap_count = i32(data, at + G.MATERIAL_LIGHTMAP_VERTICES + G.BUFFER_COUNT)
        if lightmap_type == VERTEX_TYPE_LIGHTMAP and lightmap_count > 0 and \
                i32(data, at + MATERIAL_UNCOMPRESSED_DATA) == 0:
            try:
                material.lightmap_offset = reader.buffer_data(self.region, at + G.MATERIAL_LIGHTMAP_VERTICES)
                material.data_offset = reader.buffer_data(self.region, at + G.MATERIAL_VERTICES)
            except ValueError:
                material.lightmap_offset = -1
        material.objects = tuple(u32(data, at + buffer + G.BUFFER_OBJECT) - self.base
                                 for buffer in (G.MATERIAL_VERTICES, G.MATERIAL_LIGHTMAP_VERTICES))
        material.mergeable = (not source.reason and i16(data, at + MATERIAL_BREAKABLE) == -1 and
                              material.lightmap_offset == material.data_offset + vertex_count * 32)
        return material


# ---------- the packing

def _uvs(data, material):
    out = []
    for index in range(i32(data, material.at + G.MATERIAL_LIGHTMAP_VERTICES + G.BUFFER_COUNT)):
        u, v = struct.unpack_from("<2h", data, material.lightmap_offset + index * 8 + 4)
        out.append(((u * 2 + 1) / 65535.0, (v * 2 + 1) / 65535.0))
    return out


def _vq_encode(width, height, texels, weights=None):
    """(PSNR, bytes, decoded texels) of the bitmaps plug-in's VQ of the
    texels; weights: {(x0, y0, w, h): k} regions whose blocks count k times"""
    blocks = pvr.vq_blocks(width, height, texels)
    # (phase CPF3: a region weighted k counts its blocks k times. It used to append the region k - 1 more times to the
    # block list, which at the weights a starved page reaches (4096 on a 256 x 256 page: 67 million entries, a few
    # copies of them live at once) filled 8 GB and more on a campaign map; the counts are the same numbers, added
    # directly, so the codebook and indices are bit for bit as before)
    repeats = {}
    if weights:
        index_of = _block_index(width, height)
        for (x0, y0, w, h), k in weights.items():
            if k <= 1:
                continue
            for y in range(0, h, 2):
                for x in range(0, w, 2):
                    block = blocks[index_of[(x0 + x) // 2 + ((y0 + y) // 2) * (width // 2)]]
                    repeats[block] = repeats.get(block, 0) + k - 1
    codebook, indices = vq.quantize(blocks, pvr.RGB565, repeats=repeats)
    data, skip = pvr.encode_vq(codebook, [indices], pvr.RGB565)
    decoded = pvr.decode(data, pvr.texture_word(pvr.RGB565, True, False), width, height, skip)[0][2]
    return images.psnr(decoded, texels, False), len(data), decoded


_block_indices = {}


def _block_index(width, height):
    """{block x + block y * blocks a row: its index in vq_blocks' order}"""
    key = (width, height)
    if key not in _block_indices:
        cells = list(range((width // 2) * (height // 2)))
        texels = [(y // 2) * (width // 2) + x // 2 for y in range(height) for x in range(width)]
        blocks = pvr.vq_blocks(width, height, texels)
        _block_indices[key] = {block[0]: number for number, block in enumerate(blocks)}
        assert len(_block_indices[key]) == len(cells)
    return _block_indices[key]


def _region_psnr(width, decoded, page, x0, y0):
    w, h = page.bitmap.width, page.bitmap.height
    region = [decoded[(y0 + y) * width + x0 + x] for y in range(h) for x in range(w)]
    return images.psnr(region, page.texels, False)


def _power_of_two(value):
    return 1 << max(value - 1, 0).bit_length()


def _compose(atlas, pages):
    width = _power_of_two(max(x + pages[b].bitmap.width for b, x, _ in atlas.pages))
    height = _power_of_two(max(y + pages[b].bitmap.height for b, _, y in atlas.pages))
    width, height = max(width, 8), max(height, 8)
    texels = [0xFF000000] * (width * height)
    for b, x0, y0 in atlas.pages:
        page = pages[b]
        w, h = page.bitmap.width, page.bitmap.height
        for y in range(h):
            texels[(y0 + y) * width + x0:(y0 + y) * width + x0 + w] = page.texels[y * w:(y + 1) * w]
    return width, height, texels


def _encode_atlas(atlas, pages, floor):
    """the atlas's texels (VQ: the codebook's decode), and whether every
    page keeps the floor"""
    width, height, texels = _compose(atlas, pages)
    atlas.width, atlas.height = width, height
    if atlas.kind == "plain":
        atlas.texels, atlas.bytes = texels, width * height * 2
        atlas.psnr = {b: 99.0 for b, _, _ in atlas.pages}
        return True
    weights = {b: atlas.weights.get(b, 1) for b, _, _ in atlas.pages}
    for _ in range(WEIGHT_ROUNDS + 1):
        regions = {(x, y, pages[b].bitmap.width, pages[b].bitmap.height): weights[b] for b, x, y in atlas.pages}
        _, size, decoded = _vq_encode(width, height, texels, regions)
        psnr = {b: _region_psnr(width, decoded, pages[b], x, y) for b, x, y in atlas.pages}
        starved = [b for b in psnr if psnr[b] < max(floor, pages[b].floor)]
        if not starved:
            atlas.texels, atlas.bytes, atlas.psnr, atlas.weights = decoded, size, psnr, weights
            return True
        for b in starved:
            weights[b] *= 4
    return False


def _take(free, index, w, h):
    fx, fy, fw, fh = free.pop(index)
    if fw - w:
        free.append((fx + w, fy, fw - w, h))
    if fh - h:
        free.append((fx, fy + h, fw, fh - h))
    free.sort(key=lambda r: (r[2] * r[3], r[1], r[0]))
    return fx, fy


def pack(pages: dict, size: int, floor: float = VQ_FLOOR, plain_size: int = PLAIN_SIZE, shape=None) -> list:
    """the atlases of the pages that may join ({bitmap index: Page}),
    largest page first, each into the first atlas of its kind that keeps
    the floor; shape: a 16-bit atlas's (width, height), if not square"""
    atlases = []
    for b in sorted(pages, key=lambda b: (-pages[b].bitmap.width * pages[b].bitmap.height, b)):
        page = pages[b]
        w, h = page.bitmap.width, page.bitmap.height
        kind = "vq" if page.vq else "plain"
        placed = False
        for atlas in atlases:
            if atlas.kind != kind:
                continue
            fitting = [index for index, (fx, fy, fw, fh) in enumerate(atlas.free) if w <= fw and h <= fh]
            if not fitting:
                continue
            index = fitting[0]
            if kind == "plain" and plain_size > PLAIN_SIZE:
                # (--lightmap-atlas exact's 16-bit atlases, phase N81: the free place that keeps the atlas's
                # power-of-two rectangle smallest, as its bytes are; the first fitting otherwise sprawls along
                # the top row)
                def grown(i):
                    fx, fy, _, _ = atlas.free[i]
                    width = max([fx + w] + [x + pages[b].bitmap.width for b, x, _ in atlas.pages])
                    height = max([fy + h] + [y + pages[b].bitmap.height for b, _, y in atlas.pages])
                    return _power_of_two(width) * _power_of_two(height), max(width, height), i
                index = min(fitting, key=grown)
            trial = Atlas(kind, size, list(atlas.free), list(atlas.pages), dict(atlas.weights))
            x, y = _take(trial.free, index, w, h)
            trial.pages.append((b, x, y))
            if atlas.kind == "plain" and max(_compose(trial, pages)[:2]) > plain_size:
                continue
            if _encode_atlas(trial, pages, floor):
                atlas.__dict__.update(trial.__dict__)
                placed = True
                break
        if not placed:
            side = min(size, plain_size) if kind == "plain" else size
            atlas = Atlas(kind, side, [(0, 0) + (shape if kind == "plain" and shape else (side, side))])
            x, y = _take(atlas.free, 0, w, h)
            atlas.pages.append((b, x, y))
            _encode_atlas(atlas, pages, floor)
            atlases.append(atlas)
    return atlases


def _outside(data, bsp, lightmap, width, height, margin=MARGIN) -> str:
    """why a page of this size may not join an atlas by its lightmap
    vertices ("": every one at least margin texels inside it)"""
    for material in bsp.lightmaps[lightmap].materials:
        if material.lightmap_offset < 0:
            return "a material's lightmap vertices are not compressed ones"
        for u, v in _uvs(data, material):
            if not (margin <= u * width <= width - margin and margin <= v * height <= height - margin):
                return f"a lightmap vertex at ({u:.4f}, {v:.4f}), within half a texel of its edge"
    return ""


def pages_of(xmap, bsp, size, floor=VQ_FLOOR, keep=None):
    """the BSP's lightmap pages ({bitmap index: Page}), each with why it
    may not join an atlas"""
    data = xmap.data
    found = {b.bitmap_index: b for b in bitmaps_of(xmap) if b.tag_index == bsp.lightmap_tag & 0xFFFF}
    drawn = defaultdict(list)
    for index, lightmap in enumerate(bsp.lightmaps):
        if lightmap.bitmap >= 0:
            drawn[lightmap.bitmap].append(index)
    pages = {}
    for b, bitmap in sorted(found.items()):
        if b not in drawn:
            continue
        page = Page(bitmap, drawn[b][0], [])
        if len(drawn[b]) > 1:
            page.why = "drawn by two lightmaps"
        elif bitmap.format != FORMAT_R5G6B5 or not bitmap.flags & FLAG_SWIZZLED or bitmap.linear or \
                bitmap.levels != 1 or bitmap.type != 0 or bitmap.width & (bitmap.width - 1) or \
                bitmap.height & (bitmap.height - 1):
            page.why = f"{bitmap.format_name}, {bitmap.levels} levels, flags {bitmap.flags:#x}"
        elif bitmap.width > size or bitmap.height > size:
            page.why = f"{bitmap.width}x{bitmap.height}, larger than the atlas"
        else:
            page.why = _outside(data, bsp, page.lightmap, bitmap.width, bitmap.height)
        plain_bytes = bitmap.width * bitmap.height * 2
        page.bytes = plain_bytes
        if bitmap.format == FORMAT_R5G6B5 and bitmap.levels == 1 and not bitmap.linear:
            _, _, page.texels = decode_level(data, bitmap, 0)
            # (phase BLD: the page's own VQ's quality and size carried, results.py)
            k = results.key("lightmap_page", CODE, bitmap.width, bitmap.height,
                            struct.pack(f"<{len(page.texels)}I", *page.texels))
            found = results.get("lightmap_page", k)
            if found is not None:
                psnr, vq_bytes = found
            else:
                psnr, vq_bytes, _ = _vq_encode(bitmap.width, bitmap.height, page.texels)
                results.put("lightmap_page", k, [psnr, vq_bytes])
            page.psnr = psnr
            page.vq = psnr >= floor
            # (keep: each page within so many dB of its own VQ's quality, not only the floor)
            page.floor = max(floor, min(psnr, 99.0) - keep) if keep is not None else floor
            if page.vq and vq_bytes <= VQ_SIZE_RATIO * plain_bytes:
                page.bytes = vq_bytes
        pages[b] = page
    return pages


def _fits(page, side, height=None) -> bool:
    """the page shares an atlas of this side (or width and height) with another"""
    w, h = page.bitmap.width, page.bitmap.height
    height = side if height is None else height
    return w <= side and h <= height and not (w == side and h == height)


def _draws(bsp, pages, atlases) -> int:
    """the BSP's environment materials with these atlases"""
    in_atlas = {pages[b].lightmap for atlas in atlases for b, _, _ in atlas.pages}
    out = sum(1 for i, l in enumerate(bsp.lightmaps) if i not in in_atlas for m in l.materials if m.mergeable)
    return out + sum(len({(m.shader, m.permutation) for b, _, _ in atlas.pages
                          for m in bsp.lightmaps[pages[b].lightmap].materials if m.mergeable}) for atlas in atlases)


def _video_memory(pages, atlases) -> int:
    """the lightmap textures' bytes with these atlases"""
    joined = {b for atlas in atlases for b, _, _ in atlas.pages}
    return sum(a.bytes for a in atlases) + sum(page.bytes for b, page in pages.items() if b not in joined)


def _pages_key(pages) -> list:
    out = []
    for b in sorted(pages):
        page = pages[b]
        out.append([b, page.bitmap.width, page.bitmap.height, page.lightmap, page.vq, page.psnr, page.bytes, page.floor,
                    page.why, page.halved, struct.pack(f"<{len(page.texels)}I", *page.texels) if page.texels else b""])
    return out


def _search(bsp, pages, size, floor, plain_size=PLAIN_SIZE, today=None):
    """_search_atlases's, its outcome carried (phase BLD, results.py: the side, each atlas's places and weights, no
    texel); applied by encoding each chosen atlas once at its weights"""
    k = results.key("lightmap_search", CODE, size, floor, plain_size, today, _pages_key(pages),
                    [[[m.shader, m.permutation, m.mergeable] for m in lightmap.materials] for lightmap in bsp.lightmaps])
    found = results.get("lightmap_search", k)
    if found is not None:
        score, side, carried = found
        atlases = []
        for kind, atlas_size, free, placed, weights in carried:
            atlas = Atlas(kind, atlas_size, [tuple(f) for f in free], [tuple(p) for p in placed],
                          {int(b): w for b, w in weights})
            if not _encode_atlas(atlas, pages, floor):
                raise ValueError("a carried lightmap atlas does not keep its floor")
            atlases.append(atlas)
        return tuple(score), side, atlases
    best = _search_atlases(bsp, pages, size, floor, plain_size, today)
    score, side, trial = best
    results.put("lightmap_search", k, [list(score), side, [[a.kind, a.size, [list(f) for f in a.free],
                                                             [list(p) for p in a.pages], sorted(a.weights.items())]
                                                            for a in trial]])
    return best


def _search_atlases(bsp, pages, size, floor, plain_size=PLAIN_SIZE, today=None):
    """(score, side, atlases): each atlas side from 64 to size tried (a
    smaller one can pack better), the fewest drawn materials kept, then the
    least video memory; with today, a side whose textures would take more
    video memory than today (a limit: exact's, the VQ atlas's and the
    allowance) is used only if none takes less"""
    best = None
    side = 64
    while side <= size:
        # (exact's 16-bit atlases, phase N81: half as tall too, as their bytes are their rectangle's)
        for shape in ((side, side), (side, side // 2)) if plain_size > PLAIN_SIZE else ((side, side),):
            joining = {b: page for b, page in pages.items() if not page.why and _fits(page, *shape)}
            trial = [atlas for atlas in pack(joining, side, floor, plain_size,
                                             shape if plain_size > PLAIN_SIZE else None) if len(atlas.pages) > 1]
            memory = _video_memory(pages, trial)
            score = (today is not None and memory > today, _draws(bsp, pages, trial), memory)
            if best is None or score < best[0]:
                best = (score, side, trial)
        side *= 2
    return best


def halve_texels(width, height, texels) -> tuple:
    """(width, height, texels) at half each side: each 2x2's mean, rounded to
    RGB565 and expanded as decode_level expands it (so a 16-bit atlas of
    them holds them exactly)"""
    w, h = width // 2, height // 2
    out = []
    for y in range(h):
        r0 = 2 * y * width
        r1 = r0 + width
        for x in range(w):
            quad = (texels[r0 + 2 * x], texels[r0 + 2 * x + 1], texels[r1 + 2 * x], texels[r1 + 2 * x + 1])
            red = sum(t >> 16 & 0xFF for t in quad) / 4.0
            green = sum(t >> 8 & 0xFF for t in quad) / 4.0
            blue = sum(t & 0xFF for t in quad) / 4.0
            out.append(0xFF000000 | _expand5(round(red * 31 / 255)) << 16 | _expand6(round(green * 63 / 255)) << 8 |
                       _expand5(round(blue * 31 / 255)))
    return w, h, out


def _halved(data, bsp, page):
    """the page at half each side, for a 16-bit atlas; as it is if it may not
    join, is under 16 a side, or a lightmap vertex of it would sit within half
    a halved texel of its edge"""
    w, h = page.bitmap.width, page.bitmap.height
    if page.why or min(w, h) < 16 or _outside(data, bsp, page.lightmap, w // 2, h // 2, HALVED_MARGIN):
        return page
    hw, hh, texels = halve_texels(w, h, page.texels)
    return dataclasses.replace(page, bitmap=dataclasses.replace(page.bitmap, width=hw, height=hh), texels=texels,
                               halved=True)


# ---------- the rewrite

def _swizzled_565(width, height, texels) -> bytes:
    mask_x, mask_y, _ = swizzle_masks(width, height, 1)
    xs, ys = _spread_table(width, mask_x), _spread_table(height, mask_y)
    out = bytearray(width * height * 2)
    for y in range(height):
        row = y * width
        for x in range(width):
            t = texels[row + x]
            struct.pack_into("<H", out, (ys[y] + xs[x]) * 2,
                             (t >> 19 & 0x1F) << 11 | (t >> 10 & 0x3F) << 5 | (t >> 3 & 0x1F))
    return bytes(out)


def _atlas_uv(value, page_size, offset, atlas_size):
    s = (value * 2 + 1) / 65535.0
    t = (offset + s * page_size) / atlas_size
    return max(-32768, min(32767, round((t * 65535.0 - 1) / 2)))


def _copy_element(rebuild, walk, region, at_region, size, data, base_offset):
    """an element's bytes and its pointers as an insert's: (bytes, [(offset,
    target)]), each pointer aimed where the original's was"""
    out = bytearray(data[base_offset:base_offset + size])
    pointers = []
    for offset in range(0, size, 4):
        if (region, at_region + offset) not in rebuild.pointers:
            continue
        value = u32(data, base_offset + offset)
        target = walk.target_of(region, at_region + offset, value)
        if target is not None:
            pointers.append([offset, ("map", target.index, value - target.base)])
    return out, pointers


def _set_pointer(pointers, offset, target):
    for entry in pointers:
        if entry[0] == offset:
            entry[1] = target
            return
    pointers.append([offset, target])


def rewrite(xmap, bsps, plans, pixels_at, merged=None) -> bytes:
    """the map's bytes with each planned BSP rebuilt and its lightmap tag's
    bitmaps renumbered; plans: {region: (atlases, pages)}; pixels_at:
    {(region, atlas number): file offset of its pixels}"""
    walk = tag_walk.walk(xmap)
    rebuild = Rebuild(xmap, walk)
    data = xmap.data
    tags = walk.regions[0]
    merged = {} if merged is None else merged
    new_bitmap_counts = {}
    for bsp in bsps:
        if bsp.region not in plans:
            continue
        atlases, pages = plans[bsp.region]
        region = bsp.region
        fo = bsp.file_offset
        # which atlas each page went to, and where
        placed = {}
        for number, atlas in enumerate(atlases):
            for b, x, y in atlas.pages:
                placed[b] = (number, x, y)
        # the tag's new bitmaps: the atlases, then the pages kept
        tag = xmap.tags[bsp.lightmap_tag & 0xFFFF]
        elements = xmap.block(tag.offset + BITMAP_GROUP_BITMAPS_OFFSET, BITMAP_DATA_SIZE)
        kept_pages = [b for b in range(len(elements)) if b not in placed]
        bitmap_of_atlas = {number: number for number in range(len(atlases))}
        bitmap_of_page = {b: len(atlases) + index for index, b in enumerate(kept_pages)}
        for b, (number, _, _) in placed.items():
            bitmap_of_page[b] = number
        for number, atlas in enumerate(atlases):
            template = bytearray(data[elements[atlas.pages[0][0]]:elements[atlas.pages[0][0]] + BITMAP_DATA_SIZE])
            struct.pack_into("<hhh", template, BITMAP_WIDTH, atlas.width, atlas.height, 1)
            # (the page's flags kept: _bitmap_cached_bit, bit 7, says its pixels are the cache file's)
            flags = struct.unpack_from("<H", template, BITMAP_FLAGS)[0]
            struct.pack_into("<hH", template, BITMAP_FORMAT, FORMAT_R5G6B5, flags | FLAG_POWER_OF_TWO | FLAG_SWIZZLED)
            struct.pack_into("<hh", template, BITMAP_REGISTRATION, MARKER,
                             MARKER_VQ if atlas.kind == "vq" else MARKER_PLAIN)
            struct.pack_into("<h", template, BITMAP_MIPMAPS, 0)
            struct.pack_into("<ii", template, BITMAP_PIXELS, pixels_at[(region, number)], atlas.width * atlas.height * 2)
            rebuild.patch(0, elements[number] - tags.file_offset, bytes(template))
        for index, b in enumerate(kept_pages):
            rebuild.patch(0, elements[len(atlases) + index] - tags.file_offset,
                          bytes(data[elements[b]:elements[b] + BITMAP_DATA_SIZE]))
        # (the tag's sequences, a page each: renamed with their pages)
        for sequence in xmap.block(tag.offset + BITMAP_GROUP_SEQUENCES, SEQUENCE_SIZE):
            first, count = struct.unpack_from("<hh", data, sequence + SEQUENCE_FIRST)
            if count > 0 and first in bitmap_of_page:
                rebuild.patch(0, sequence + SEQUENCE_FIRST - tags.file_offset,
                              struct.pack("<hh", bitmap_of_page[first], 1))
        new_bitmap_counts[bsp.lightmap_tag & 0xFFFF] = len(atlases) + len(kept_pages)
        rebuild.patch(0, tag.offset + BITMAP_GROUP_BITMAPS_OFFSET - tags.file_offset,
                      struct.pack("<i", len(atlases) + len(kept_pages)))

        # the new lightmaps: in the order of each one's first old lightmap
        order, atlas_seen = [], set()
        for index, lightmap in enumerate(bsp.lightmaps):
            if lightmap.bitmap in placed:
                number = placed[lightmap.bitmap][0]
                if number not in atlas_seen:
                    atlas_seen.add(number)
                    order.append(("atlas", number))
            else:
                order.append(("kept", index))
        # each new lightmap's materials: groups of (old lightmap, material) whose surfaces it draws in turn
        new_surfaces = []           # (old surface index, vertex offset)
        surface_map = {}
        lightmap_inserts = []
        dropped_arrays = set()
        for kind, key in order:
            if kind == "kept":
                lightmap = bsp.lightmaps[key]
                for material in lightmap.materials:
                    first = len(new_surfaces)
                    for s in range(material.first, material.first + material.count):
                        surface_map[s] = len(new_surfaces)
                        new_surfaces.append((s, 0))
                    rebuild.patch(region, material.at - fo + G.MATERIAL_FIRST_SURFACE, struct.pack("<i", first))
                element, pointers = _copy_element(rebuild, walk, region, lightmap.at - fo, LIGHTMAP_SIZE, data,
                                                  lightmap.at)
                struct.pack_into("<h", element, 0, bitmap_of_page.get(lightmap.bitmap, lightmap.bitmap)
                                 if lightmap.bitmap >= 0 else lightmap.bitmap)
                lightmap_inserts.append((element, pointers, None))
                continue
            atlas = atlases[key]
            members = [(b, x, y) for b, x, y in atlas.pages]
            groups, order_keys = defaultdict(list), []
            for b, x, y in members:
                lightmap = bsp.lightmaps[pages[b].lightmap]
                if lightmap.materials_at >= 0:
                    dropped_arrays.add((lightmap.materials_at, len(lightmap.materials)))
                for material in lightmap.materials:
                    group = ("merge", material.shader, material.permutation) if material.mergeable else \
                        ("alone", material.at)
                    if group not in groups:
                        order_keys.append(group)
                    groups[group].append((material, pages[b], x, y))
            # (a merged material's vertex count fits its surfaces' u16 indices)
            split_keys = []
            for group in order_keys:
                chunk, count = [], 0
                for entry in groups[group]:
                    if chunk and count + entry[0].vertex_count > 0xFFFF:
                        split_keys.append(chunk)
                        chunk, count = [], 0
                    chunk.append(entry)
                    count += entry[0].vertex_count
                split_keys.append(chunk)
            material_bytes = bytearray()
            material_pointers = []
            data_inserts = []
            for chunk in split_keys:
                first_material = chunk[0][0]
                element, pointers = _copy_element(rebuild, walk, region, first_material.at - fo, MATERIAL_SIZE,
                                                  data, first_material.at)
                first = len(new_surfaces)
                vertex_base = 0
                for material, page, x, y in chunk:
                    for s in range(material.first, material.first + material.count):
                        surface_map[s] = len(new_surfaces)
                        new_surfaces.append((s, vertex_base))
                    vertex_base += material.vertex_count
                struct.pack_into("<ii", element, G.MATERIAL_FIRST_SURFACE, first, len(new_surfaces) - first)
                if len(chunk) > 1:
                    merged[(region, first)] = [material.count for material, _, _, _ in chunk]
                # the lightmap vertices into the atlas: in place for one, joined for a merged material
                vertices, lightmap_vertices = bytearray(), bytearray()
                for material, page, x, y in chunk:
                    n = material.vertex_count
                    lightmap_count = i32(data, material.at + G.MATERIAL_LIGHTMAP_VERTICES + G.BUFFER_COUNT)
                    lm = bytearray(data[material.lightmap_offset:material.lightmap_offset + lightmap_count * 8])
                    for index in range(lightmap_count):
                        u, v = struct.unpack_from("<2h", lm, index * 8 + 4)
                        struct.pack_into("<2h", lm, index * 8 + 4,
                                         _atlas_uv(u, page.bitmap.width, x, atlas.width),
                                         _atlas_uv(v, page.bitmap.height, y, atlas.height))
                    if len(chunk) == 1:
                        rebuild.patch(region, material.lightmap_offset - fo, bytes(lm))
                    else:
                        vertices += data[material.data_offset:material.data_offset + n * 32]
                        lightmap_vertices += lm
                if len(chunk) > 1:
                    total = vertex_base
                    blob = bytes(vertices + lightmap_vertices)
                    blob += bytes(-len(blob) % 4)
                    inserted = rebuild.insert(region, chunk[0][0].data_offset - fo, blob, alignment=16,
                                              why="lightmap atlas: merged vertices")
                    data_inserts.append(inserted)
                    for buffer in (G.MATERIAL_VERTICES, G.MATERIAL_LIGHTMAP_VERTICES):
                        struct.pack_into("<i", element, buffer + G.BUFFER_COUNT, total)
                    struct.pack_into("<I", element, G.MATERIAL_LIGHTMAP_VERTICES + BUFFER_OFFSET,
                                     u32(element, G.MATERIAL_VERTICES + BUFFER_OFFSET) + total * 32)
                    struct.pack_into("<i", element, MATERIAL_COMPRESSED_DATA, total * 40)
                    _set_pointer(pointers, MATERIAL_COMPRESSED_DATA + DATA_ADDRESS, (inserted, 0))
                    # every member's buffer objects at the joined data (the first's are the merged
                    # material's: its vertices, then its lightmap vertices; the others' no material
                    # reads, aimed at its start so a later replacement of it keeps them whole)
                    for index, (material, _, _, _) in enumerate(chunk):
                        vertex_object, lightmap_object = material.objects
                        rebuild.retarget(region, vertex_object + 4, inserted, 0)
                        rebuild.retarget(region, lightmap_object + 4, inserted, total * 32 if index == 0 else 0)
                        rebuild.drop(region, material.data_offset - fo, n_bytes(data, material),
                                     "lightmap atlas: vertices joined")
                at = len(material_bytes)
                material_bytes += element
                material_pointers += [(at + offset, target) for offset, target in pointers]
            materials_insert = rebuild.insert(region, bsp.lightmaps[pages[members[0][0]].lightmap].materials_at,
                                              bytes(material_bytes), material_pointers, alignment=4,
                                              why="lightmap atlas: materials")
            template = bsp.lightmaps[pages[members[0][0]].lightmap]
            element, pointers = _copy_element(rebuild, walk, region, template.at - fo, LIGHTMAP_SIZE, data,
                                              template.at)
            struct.pack_into("<h", element, 0, bitmap_of_atlas[key])
            struct.pack_into("<i", element, LIGHTMAP_MATERIALS, len(split_keys))
            _set_pointer(pointers, LIGHTMAP_MATERIALS + 4, (materials_insert, 0))
            lightmap_inserts.append((element, pointers, materials_insert))
        if len(new_surfaces) != len(bsp.surfaces_at) or len(surface_map) != len(bsp.surfaces_at):
            raise ValueError(f"bsp {region}: {len(new_surfaces)} surfaces renumbered of {len(bsp.surfaces_at)}")
        for start, count in dropped_arrays:
            rebuild.drop(region, start, count * MATERIAL_SIZE, "lightmap atlas: old materials")
        # the lightmaps block anew
        lightmaps_count, lightmaps_address = struct.unpack_from("<iI", data, bsp.root + SBSP_LIGHTMAPS)
        old_lightmaps = lightmaps_address - bsp.base
        blob, blob_pointers = bytearray(), []
        for element, pointers, _ in lightmap_inserts:
            at = len(blob)
            blob += element
            blob_pointers += [(at + offset, target) for offset, target in pointers]
        lightmaps_insert = rebuild.insert(region, old_lightmaps, bytes(blob), blob_pointers, alignment=4,
                                          why="lightmap atlas: lightmaps")
        rebuild.drop(region, old_lightmaps, lightmaps_count * LIGHTMAP_SIZE, "lightmap atlas: old lightmaps")
        rebuild.patch(region, bsp.root - fo + SBSP_LIGHTMAPS, struct.pack("<i", len(lightmap_inserts)))
        rebuild.retarget(region, bsp.root - fo + SBSP_LIGHTMAPS + 4, lightmaps_insert, 0)
        # the surfaces in their new order
        surfaces = bytearray()
        for old, vertex_base in new_surfaces:
            a, b, c = struct.unpack_from("<3H", data, bsp.surfaces_at[old])
            surfaces += struct.pack("<3H", a + vertex_base, b + vertex_base, c + vertex_base)
        rebuild.patch(region, bsp.surfaces_at[0] - fo, bytes(surfaces))

        def renumbered(value):
            index = value & SURFACE_INDEX_MASK
            if value < 0 or index not in surface_map:
                return value
            return (value & ~SURFACE_INDEX_MASK) | surface_map[index]

        reader = G.Reader(xmap)
        for at in reader.block(region, bsp.root + SBSP_SURFACE_REFERENCES, SURFACE_REFERENCE_SIZE):
            rebuild.patch(region, at - fo, struct.pack("<i", renumbered(i32(data, at))))
        for cluster in reader.block(region, bsp.root + SBSP_CLUSTERS, CLUSTER_SIZE):
            lists = [cluster + CLUSTER_SURFACE_INDICES]
            lists += [sub + SUBCLUSTER_SURFACE_INDICES
                      for sub in reader.block(region, cluster + CLUSTER_SUBCLUSTERS, SUBCLUSTER_SIZE)]
            for list_at in lists:
                for at in reader.block(region, list_at, 4):
                    rebuild.patch(region, at - fo, struct.pack("<i", renumbered(i32(data, at))))
            for at in reader.block(region, cluster + CLUSTER_PREDICTED, PREDICTED_SIZE):
                kind, resource, tag_index = struct.unpack_from("<hhi", data, at)
                if tag_index == bsp.lightmap_tag and resource in bitmap_of_page:
                    rebuild.patch(region, at - fo, struct.pack("<hh", kind, bitmap_of_page[resource]))
    built = rebuild.build(lambda index, size: walk.regions[index].base)
    out = bytearray(data)
    if len(built.regions[0]) != tags.size:
        raise ValueError(f"the tag data rebuilt is {len(built.regions[0])} bytes, not {tags.size}")
    out[tags.file_offset:tags.file_offset + tags.size] = built.regions[0]
    scenario = xmap.tags[xmap.scenario_index & 0xFFFF]
    references = xmap.block(scenario.offset + 0x5A4, 0x20)
    for index, (r, new) in enumerate(zip(walk.regions[1:], built.regions[1:])):
        if len(new) > r.size:
            raise ValueError(f"{r.name}: rebuilt {len(new)} bytes, more than its {r.size}")
        out[r.file_offset:r.file_offset + r.size] = new + bytes(r.size - len(new))
        struct.pack_into("<i", out, references[index] + 4, len(new))
    return bytes(out)


def n_bytes(data, material) -> int:
    return i32(data, material.at + MATERIAL_COMPRESSED_DATA)


# ---------- the whole step

def apply(xmap, size: int, pixel_patches=(), floor: float = VQ_FLOOR, log=print, keep=None, exact=False,
          allowance: int = EXACT_ALLOWANCE):
    """(the map with its lightmaps in atlases, its report); pixel_patches:
    the bakes' (file offset, bytes) of the lightmap pages, applied first.

    exact (--lightmap-atlas exact, phase N81): every atlas 16-bit (each page's
    texels exact, no shared codebook), at most SIZE a side. A BSP takes its
    pages at full size when, with its lightmaps' video memory grown by no
    more than allowance against the VQ atlas (today's), they merge into as
    few materials as its pages halved (each 2x2's mean) would; otherwise its
    pages halved, within the same allowance; otherwise the VQ atlas. One rule
    for every map."""
    data = bytearray(xmap.data)
    for offset, patch in pixel_patches:
        data[offset:offset + len(patch)] = patch
    baked = XboxMap(xmap.path, data)
    reader = G.Reader(baked)
    bsps = [Bsp(baked, reader, region) for region in range(1, len(reader.regions))]
    plans, report = {}, {"size": size, "floor": floor, "keep": keep, "bsps": []}
    if exact:
        report.update(exact=True, allowance=allowance)
    tags_seen = defaultdict(int)
    for bsp in bsps:
        tags_seen[bsp.lightmap_tag] += 1
    appended = bytearray()
    pixels_at = {}
    end = len(data) + (-len(data) % PIXEL_ALIGNMENT)
    for bsp in bsps:
        entry = {"region": bsp.region}
        report["bsps"].append(entry)
        if bsp.lightmap_tag == -1 or tags_seen[bsp.lightmap_tag] > 1:
            entry["why"] = "no lightmap tag of its own"
            continue
        pages = pages_of(baked, bsp, size, floor, keep)
        today = sum(page.bytes for page in pages.values())
        # (the VQ atlas: no map's video memory grows)
        (_, _, vq_memory), chosen_side, atlases = _search(bsp, pages, size, floor, today=today)
        form = "vq"
        if exact:
            # (the exact atlas, 16-bit at most SIZE a side: the pages at full size within the allowance, else halved)
            plain = {b: dataclasses.replace(page, vq=False) for b, page in pages.items()}
            limit = vq_memory + allowance
            (_, full_draws, full_memory), full_side, full = _search(bsp, plain, size, floor, plain_size=size,
                                                                    today=limit)
            halved = {b: _halved(baked.data, bsp, page) for b, page in plain.items()}
            (_, half_draws, half_memory), half_side, half = _search(bsp, halved, size, floor, plain_size=size,
                                                                    today=limit)
            entry["exact"] = {"vq_atlas": vq_memory, "vq_draws": _draws(bsp, pages, atlases),
                              "full": [full_draws, full_memory, full_memory - vq_memory],
                              "halved": [half_draws, half_memory, half_memory - vq_memory]}
            # (full size where, within the allowance, it merges as far as the halved pages do)
            if full_memory <= limit and full_draws <= half_draws:
                pages, chosen_side, atlases, form = plain, full_side, full, "exact"
            else:
                if half_memory <= limit:
                    pages, chosen_side, atlases, form = halved, half_side, half, "exact-halved"
                else:
                    log(f"lightmap atlas: bsp {bsp.region}: the exact atlas grows its lightmaps by "
                        f"{(full_memory - vq_memory) // 1024} KB full size and {(half_memory - vq_memory) // 1024} KB "
                        f"halved, past the allowance's {allowance // 1024}: the VQ atlas kept")
        entry["form"] = form
        for page in pages.values():
            if not page.why and not _fits(page, chosen_side):
                page.why = f"{page.bitmap.width}x{page.bitmap.height}: fills or passes a {chosen_side} atlas"
        if not atlases:
            entry["why"] = "no two pages share an atlas"
            continue
        plans[bsp.region] = (atlases, pages)
        for number, atlas in enumerate(atlases):
            pixels_at[(bsp.region, number)] = end + len(appended)
            appended += _swizzled_565(atlas.width, atlas.height, atlas.texels)
            appended += bytes(-len(appended) % PIXEL_ALIGNMENT)
        materials_before = sum(len(l.materials) for l in bsp.lightmaps)
        drawn_before = sum(1 for l in bsp.lightmaps for m in l.materials if m.mergeable)
        in_atlas = {pages[b].lightmap for atlas in atlases for b, _, _ in atlas.pages}
        drawn_after = sum(1 for i, l in enumerate(bsp.lightmaps) if i not in in_atlas for m in l.materials
                          if m.mergeable)
        alone = sum(1 for i in in_atlas for m in bsp.lightmaps[i].materials if not m.mergeable)
        merged = sum(len({(m.shader, m.permutation) for b, _, _ in atlas.pages
                          for m in bsp.lightmaps[pages[b].lightmap].materials if m.mergeable}) for atlas in atlases)
        drawn_after += merged
        entry.update({
            "atlas_size": chosen_side,
            "video_memory": [sum(page.bytes for page in pages.values()), _video_memory(pages, atlases)],
            "pages": len(pages), "pages_joined": sum(len(a.pages) for a in atlases),
            "lightmaps": [len(bsp.lightmaps), len(bsp.lightmaps) - len(in_atlas) + len(atlases)],
            "materials": [materials_before, materials_before - sum(len(bsp.lightmaps[i].materials) for i in in_atlas)
                          + merged + alone],
            "environment_materials": [drawn_before, drawn_after],
            "atlases": [{"kind": a.kind, "size": [a.width, a.height], "pages": [b for b, _, _ in a.pages],
                         "at": [[x, y] for _, x, y in a.pages],
                         "bytes": a.bytes, "worst_psnr": round(min(a.psnr.values()), 2),
                         "psnr": [round(a.psnr[b], 2) for b, _, _ in a.pages],
                         "weighted": sorted(b for b, k in a.weights.items() if k > 1),
                         "page_sizes": [[pages[b].bitmap.width, pages[b].bitmap.height] for b, _, _ in a.pages],
                         "halved": [b for b, _, _ in a.pages if pages[b].halved]} for a in atlases],
            "left": {b: page.why for b, page in pages.items() if page.why},
            "pages_psnr": {b: round(page.psnr, 2) for b, page in pages.items() if not page.why},
        })
        log(f"lightmap atlas: bsp {bsp.region}: {form}: {entry['pages_joined']} of {len(pages)} pages in "
            f"{len(atlases)} atlases ({', '.join(f'{a.kind} {a.width}x{a.height} {len(a.pages)}p' for a in atlases)}); "
            f"lightmaps {entry['lightmaps'][0]} -> {entry['lightmaps'][1]}, environment materials "
            f"{drawn_before} -> {drawn_after}, lightmap video memory {entry['video_memory'][0]} -> "
            f"{entry['video_memory'][1]} bytes")
    if not plans:
        return xmap, report
    data += bytes(end - len(data)) + appended
    struct.pack_into("<I", data, 8, len(data))
    staged = XboxMap(xmap.path, data)
    bsps = [Bsp(staged, G.Reader(staged), region) for region in range(1, len(reader.regions))]
    members = {}
    out = rewrite(staged, bsps, plans, pixels_at, members)
    # (each merged material's members, for its meshlets: geometry.STRUCTURE_MEMBERS)
    report["members"] = {f"{region}:{first}": counts for (region, first), counts in members.items()}
    G.STRUCTURE_MEMBERS.clear()
    G.STRUCTURE_MEMBERS.update(members)
    return XboxMap(xmap.path, out), report


def markers(xmap) -> dict:
    """{(tag index, bitmap index): MARKER_VQ or MARKER_PLAIN} of the atlases
    in the map (the bitmaps plug-in's)"""
    out = {}
    for tag in xmap.tags_of("bitm"):
        for index, at in enumerate(xmap.block(tag.offset + BITMAP_GROUP_BITMAPS_OFFSET, BITMAP_DATA_SIZE)):
            marker, kind = struct.unpack_from("<hh", xmap.data, at + BITMAP_REGISTRATION)
            if marker == MARKER and kind in (MARKER_VQ, MARKER_PLAIN):
                out[(tag.index, index)] = kind
    return out

"""check_atlas.py: a map's lightmap atlas (lightmap_atlas.py) against the
map as it was: every surface reference (the leaves', each cluster's and
subcluster's) names the same triangle, at the same positions and texture
coordinates, in a material of the same shader and permutation, whose
lightmap vertices sample the same texels (within TOLERANCE of a texel, in
the page's place in its atlas); a 16-bit atlas's texels are its pages'
exactly, a VQ atlas's each page's within the floor; and the game's search
for a surface's material (structure_bsp_find_material_for_surface) finds it.

    python3 -m convert_map.check_atlas MAP [SIZE | exact [ALLOWANCE_KB]]      (exit 1 on a mismatch)

With exact (phase N81), a halved page's texels are checked against its
2x2 means (halve_texels), and its lightmap vertices at half the scale.
"""

import struct
import sys
from pathlib import Path

from . import geometry as G
from . import images
from . import lightmap_atlas as A
from .xbox_bitmaps import bitmaps_of, decode_level

TOLERANCE = 0.01


def triangles(xmap, bsp):
    """{surface index: (shader, permutation, positions and texcoords, lightmap
    texel coordinates, bitmap index)}"""
    data = xmap.data
    out = {}
    found = {b.bitmap_index: b for b in bitmaps_of(xmap) if b.tag_index == bsp.lightmap_tag & 0xFFFF}
    for lightmap_index, lightmap in enumerate(bsp.lightmaps):
        bitmap = found.get(lightmap.bitmap)
        for material in lightmap.materials:
            for s in range(material.first, material.first + material.count):
                a, b, c = struct.unpack_from("<3H", data, bsp.surfaces_at[s])
                corners, texels = [], []
                for v in (a, b, c):
                    if material.data_offset >= 0 and v < material.vertex_count:
                        x, y, z, _, _, _, u, w = G.ENVIRONMENT_VERTEX.unpack_from(data, material.data_offset + v * 32)
                        corners.append((x, y, z, u, w))
                    if material.lightmap_offset >= 0 and bitmap and v < material.vertex_count:
                        lu, lv = struct.unpack_from("<2h", data, material.lightmap_offset + v * 8 + 4)
                        texels.append(((lu * 2 + 1) / 65535 * bitmap.width, (lv * 2 + 1) / 65535 * bitmap.height))
                out[s] = (material.shader, material.permutation, corners, texels, lightmap.bitmap, lightmap_index)
    return out


def references(xmap, bsp):
    reader = G.Reader(xmap)
    data = xmap.data
    out = [struct.unpack_from("<i", data, at)[0]
           for at in reader.block(bsp.region, bsp.root + A.SBSP_SURFACE_REFERENCES, A.SURFACE_REFERENCE_SIZE)]
    for cluster in reader.block(bsp.region, bsp.root + A.SBSP_CLUSTERS, A.CLUSTER_SIZE):
        lists = [cluster + A.CLUSTER_SURFACE_INDICES]
        lists += [sub + A.SUBCLUSTER_SURFACE_INDICES
                  for sub in reader.block(bsp.region, cluster + A.CLUSTER_SUBCLUSTERS, A.SUBCLUSTER_SIZE)]
        for at in lists:
            out += [struct.unpack_from("<i", data, e)[0] for e in reader.block(bsp.region, at, 4)]
    return out


def find_material(bsp, surface):
    """structure_bsp_find_material_for_surface's binary searches"""
    lo, hi = 0, len(bsp.lightmaps) - 1
    while lo <= hi:
        mid = (lo + hi) // 2
        materials = bsp.lightmaps[mid].materials
        if not materials or surface < materials[0].first:
            hi = mid - 1
        elif surface >= materials[-1].first + materials[-1].count:
            lo = mid + 1
        else:
            for index, m in enumerate(materials):
                if m.first <= surface < m.first + m.count:
                    return mid, index
            return None
    return None


def check(before, after, report=None) -> list:
    problems = []
    rb, ra = G.Reader(before), G.Reader(after)
    for region in range(1, len(rb.regions)):
        b, a = A.Bsp(before, rb, region), A.Bsp(after, ra, region)
        tb, ta = triangles(before, b), triangles(after, a)
        refs_b, refs_a = references(before, b), references(after, a)
        if len(refs_b) != len(refs_a):
            problems.append(f"bsp {region}: {len(refs_b)} references, now {len(refs_a)}")
            continue
        # (each atlas's texels against its pages': a 16-bit atlas's exactly, a VQ one's within the floor)
        old_bitmaps = {x.bitmap_index: x for x in bitmaps_of(before) if x.tag_index == b.lightmap_tag & 0xFFFF}
        new_bitmaps = {x.bitmap_index: x for x in bitmaps_of(after) if x.tag_index == a.lightmap_tag & 0xFFFF}
        marks = A.markers(after)
        for entry in (report or {}).get("bsps", []):
            if entry.get("region") != region:
                continue
            for number, atlas in enumerate(entry.get("atlases", [])):
                bitmap = new_bitmaps[number]
                width, height, texels = decode_level(after.data, bitmap, 0)
                kind = marks.get((bitmap.tag_index, number))
                sizes = atlas.get("page_sizes") or [None] * len(atlas["pages"])
                for page, (x0, y0), size in zip(atlas["pages"], atlas["at"], sizes):
                    old = old_bitmaps[page]
                    if old.flags & ~bitmap.flags:
                        problems.append(f"bsp {region}: atlas {number}'s flags {bitmap.flags:#x} lack page {page}'s "
                                        f"{old.flags:#x}")
                    _, _, page_texels = decode_level(before.data, old, 0)
                    w, h = size or (old.width, old.height)
                    if (w, h) != (old.width, old.height):
                        # (a halved page, phase N81: its 2x2 means, exactly)
                        if (w * 2, h * 2) != (old.width, old.height):
                            problems.append(f"bsp {region}: page {page} {old.width}x{old.height} drawn {w}x{h}")
                            continue
                        _, _, page_texels = A.halve_texels(old.width, old.height, page_texels)
                    best = images.psnr([texels[(y0 + y) * width + x0 + x] for y in range(h)
                                        for x in range(w)], page_texels, False)
                    floor = 99.0 if kind == A.MARKER_PLAIN else A.VQ_FLOOR
                    if best is None or best < min(floor, 99.0) - 1e-6:
                        problems.append(f"bsp {region}: page {page} in atlas {number} ({atlas['kind']}) at {best} dB")
        mapping = {}
        for old, new in zip(refs_b, refs_a):
            if old < 0 or new < 0:
                if old != new:
                    problems.append(f"bsp {region}: reference {old} became {new}")
                continue
            if (old & ~A.SURFACE_INDEX_MASK) != (new & ~A.SURFACE_INDEX_MASK):
                problems.append(f"bsp {region}: reference {old:#x}'s mark bits became {new:#x}'s")
            old &= A.SURFACE_INDEX_MASK
            new &= A.SURFACE_INDEX_MASK
            if mapping.setdefault(old, new) != new:
                problems.append(f"bsp {region}: surface {old} named as {mapping[old]} and {new}")
        where, scale = {}, {}
        for entry in (report or {}).get("bsps", []):
            if entry.get("region") == region:
                for number, atlas in enumerate(entry.get("atlases", [])):
                    sizes = atlas.get("page_sizes") or [None] * len(atlas["pages"])
                    for page, (x0, y0), size in zip(atlas["pages"], atlas["at"], sizes):
                        where[page] = (number, x0, y0)
                        if size:
                            scale[page] = size[0] / old_bitmaps[page].width, size[1] / old_bitmaps[page].height
        worst = 0.0
        for old, (shader, perm, corners, texels, bitmap, _) in tb.items():
            new = mapping.get(old)
            if new is None:
                continue
            n_shader, n_perm, n_corners, n_texels, n_bitmap, n_lightmap = ta[new]
            if (shader, perm) != (n_shader, n_perm) or corners != n_corners:
                problems.append(f"bsp {region}: surface {old} -> {new}: not the same triangle")
                continue
            if find_material(a, new) is None or a.lightmaps[find_material(a, new)[0]].materials[
                    find_material(a, new)[1]].first > new:
                problems.append(f"bsp {region}: surface {new}: the game's search finds no material")
            if len(texels) != len(n_texels):
                problems.append(f"bsp {region}: surface {old}: lightmap vertices {len(texels)} -> {len(n_texels)}")
                continue
            if texels:
                # (a halved page's texel coordinates at half each side)
                sx, sy = scale.get(bitmap, (1.0, 1.0))
                texels = [(u * sx, v * sy) for u, v in texels]
                dx = n_texels[0][0] - texels[0][0]
                dy = n_texels[0][1] - texels[0][1]
                # (the page's offset in its atlas: whole texels)
                ox, oy = round(dx), round(dy)
                expected = where.get(bitmap)
                if expected and ((n_bitmap, ox, oy) != expected):
                    problems.append(f"bsp {region}: surface {old}: page {bitmap} drawn from bitmap {n_bitmap} at "
                                    f"({ox}, {oy}), not its place {expected}")
                elif not expected and (ox, oy) != (0, 0):
                    problems.append(f"bsp {region}: surface {old}: a page kept moved ({ox}, {oy})")
                for (u, v), (nu, nv) in zip(texels, n_texels):
                    worst = max(worst, abs(nu - u - ox), abs(nv - v - oy))
        if worst > TOLERANCE:
            problems.append(f"bsp {region}: a lightmap vertex moved {worst:.4f} texels")
        print(f"check_atlas: bsp {region}: {len(mapping)} surfaces referenced, {len(refs_a)} references, "
              f"lightmaps {len(b.lightmaps)} -> {len(a.lightmaps)}, materials "
              f"{sum(len(l.materials) for l in b.lightmaps)} -> {sum(len(l.materials) for l in a.lightmaps)}, "
              f"worst lightmap vertex {worst:.4f} texels")
    return problems


def main(argv=None):
    from .xbox_map import XboxMap
    from . import reflection_bake
    argv = argv if argv is not None else sys.argv[1:]
    before = XboxMap(Path(argv[0]))
    size = argv[1] if len(argv) > 1 else "256"
    exact = size == "exact"
    allowance = int(argv[2]) * 1024 if len(argv) > 2 else A.EXACT_ALLOWANCE
    patches = reflection_bake.lightmap_patches(before, 0.75)
    after, report = A.apply(before, 512 if exact else int(size), patches, exact=exact, allowance=allowance)
    # (the pages as the atlas packed them: baked)
    data = bytearray(before.data)
    for offset, patch in patches:
        data[offset:offset + len(patch)] = patch
    before = XboxMap(before.path, data)
    problems = check(before, after, report)
    for line in problems[:20]:
        print("check_atlas:", line)
    print(f"check_atlas: {len(problems)} problems")
    sys.exit(1 if problems else 0)


if __name__ == "__main__":
    main()

"""The structure's reflection tint, baked into the base maps (the effects
tier's reflections "baked": tiers.py; the project plan section 3, "keep the look,
simplify the technique").

The console's reflection pass (dc_xbox_native.c, the structure's
reflections) adds, over a reflective material, its cube map's mean as a
tint:

    R = C(f) x (L x (1 - m) + m)

where L is the lightmap, m the shader's lightmap brightness scale, and
C(f) = (cube^4 + (cube - cube^4) x tint(f)) x brightness(f), the tint and
brightness lerped from the parallel to the perpendicular ones by f, the
square of the cosine between the normal and the eye. The material is
drawn L x material colour x base x detail (the detail's neutral 1), so the
two shares of R are baked where they belong:

- the lit share, C x (1 - m), into the base map: K = C (1 - m) / material
  colour, which the lightmap multiplies as it multiplies the pass's;
- the unlit share, C x m, into the lightmap's texels the material's
  triangles cover: C m / (material colour x the base map's mean), which the
  base map multiplies (so its detail stays) but the light's colour does
  not (lightmap_patches; the trim writes them into the map it writes). A
  first version (32501ac) put this share in the base map too, by the
  material's mean lightmap: it took the light's colour, bluer on
  Damnation's floors and greener by its green lights (10 degrees of hue
  from the pass's lavender in the reflective areas).

Both at the one angle F. What a bake cannot keep: the tint's change with
the angle a surface is seen at.

The bitmaps plug-in adds K to each texel in proportion to its brightness
(the base map's mean brightness taking K itself), so dark texels stay dark
and the texture's detail is kept: a uniform add (1e68c38) lifted
Damnation's darks and read as a flat surface. None of the multiplayer
maps' reflective shaders masks its reflection by its bump map (the
environment flag "bump map is specular mask"); on the Xbox the
reflection's texture comes from the bump map's normals bending the cube
map's lookup, which the console's pass never drew either.

The trim (tier-effects) computes K from the map as the Xbox linked it and
writes it into the shader's reflection padding (BAKE_OFFSET: 16 bytes the
game never reads, zero in every multiplayer map), then sets the
reflection's brightness to 0 so the console draws no pass. The bitmaps
plug-in reads the records back from the trimmed map and adds K to each
base map's texels before it encodes them (a base map several reflective
shaders share takes their mean).
"""

import struct

# struct shader_environment (by offset in the tag's root; geometry.py and
# trim.py read the same fields)
REFLECTION_LIGHTMAP_SCALE = 0x2D4
REFLECTION_BRIGHTNESS = 0x2F4          # perpendicular, parallel
REFLECTION_CUBE_MAP = 0x324            # a tag reference
SPECULAR_PERPENDICULAR_COLOR, SPECULAR_PARALLEL_COLOR = 0x2A8, 0x2B4
DIFFUSE_BASE_MAP = 0x88                # a tag reference
DIFFUSE_MATERIAL_COLOR = 0x10C
TAG_REFERENCE_INDEX = 12
# the record the trim writes for the bitmaps plug-in
BAKE_OFFSET = 0x2FC
BAKE = struct.Struct("<4s3f")
BAKE_MAGIC = b"BAKE"
# the structure BSP's lightmap bitmaps (its root's first field), and each
# lightmap's bitmap index (geometry.py's SBSP_LIGHTMAPS, LIGHTMAP_SIZE)
SBSP_LIGHTMAP_BITMAPS = 0x00
SBSP_SURFACES, SBSP_LIGHTMAPS, LIGHTMAP_SIZE, LIGHTMAP_MATERIALS = 0xF8, 0x104, 32, 0x14
MATERIAL_SIZE, MATERIAL_SHADER = 256, 0x0C

# the angle the bake stands for: f = cos^2 of the normal to the eye, 1 a
# wall seen straight on, 0 a floor or a corridor's wall seen far ahead.
# Measured against the pass in its reflective areas (Flycast, Damnation's
# and Carousel's spawns): with the unlit share in the lightmaps, 45 degrees
# (0.5) is within 1 degree of its hue and Delta E 0.6-0.8 of its colour;
# grazing (0) gave 58% of its level. (32501ac's one-map bake took 0, the
# mean lightmap's division having made up the level, and the hue with it)
VIEW_F = 0.5
# a material's mean lightmap is taken as no darker than this (the m share)
LIGHTMAP_FLOOR = 0.1


def _index(data, offset):
    return struct.unpack_from("<i", data, offset + TAG_REFERENCE_INDEX)[0]


def _means(xmap, wanted: set) -> dict:
    """(tag index, bitmap index) -> the RGB mean of that bitmap's smallest
    level, for the tags wanted"""
    from .xbox_bitmaps import bitmaps_of, decode_level
    means = {}
    for bitmap in bitmaps_of(xmap):
        if bitmap.tag_index not in wanted or bitmap.problem(len(xmap.data)):
            continue
        key = (bitmap.tag_index, bitmap.bitmap_index)
        if key in means:
            continue
        try:
            _, _, texels = decode_level(xmap.data, bitmap, bitmap.levels - 1)
        except (ValueError, IndexError):
            continue
        count = max(len(texels), 1)
        means[key] = [sum((t >> shift) & 0xFF for t in texels) / count / 255.0 for shift in (16, 8, 0)]
    return means


def _shader_lightmaps(xmap) -> dict:
    """shader tag index -> [(lightmap bitmap tag index, bitmap index)] of the
    lightmaps its structure materials are drawn with"""
    from .geometry import Reader
    reader, data = Reader(xmap), xmap.data
    result = {}
    for region in range(1, len(reader.regions)):
        file_offset, base, _ = reader.regions[region]
        root = file_offset + struct.unpack_from("<I", data, file_offset)[0] - base
        bitmaps = _index(data, root + SBSP_LIGHTMAP_BITMAPS)
        if bitmaps == -1:
            continue
        for lightmap in reader.block(region, root + SBSP_LIGHTMAPS, LIGHTMAP_SIZE):
            bitmap_index = struct.unpack_from("<h", data, lightmap)[0]
            for material in reader.block(region, lightmap + LIGHTMAP_MATERIALS, MATERIAL_SIZE):
                shader = struct.unpack_from("<I", data, material + MATERIAL_SHADER)[0]
                if shader != 0xFFFFFFFF and bitmap_index >= 0:
                    result.setdefault(shader & 0xFFFF, []).append((bitmaps & 0xFFFF, bitmap_index))
    return result


def bakes(xmap, with_lightmap_share: bool = False) -> dict:
    """shader tag index -> (base map tag index, K as RGB) for each
    reflective environment shader, from the map as the Xbox linked it: K the
    lit share only when with_lightmap_share (the unlit share then goes into
    the lightmaps: lightmap_patches), else both shares (32501ac's)"""
    data = xmap.data
    shaders = [t for t in xmap.tags_of("senv")
               if max(struct.unpack_from("<ff", data, t.offset + REFLECTION_BRIGHTNESS)) > 0 and
               _index(data, t.offset + REFLECTION_CUBE_MAP) != -1]
    if not shaders:
        return {}
    lightmaps = _shader_lightmaps(xmap)
    wanted = {_index(data, t.offset + REFLECTION_CUBE_MAP) & 0xFFFF for t in shaders}
    wanted |= {tag for pages in lightmaps.values() for tag, _ in pages}
    means = _means(xmap, wanted)
    result = {}
    for tag in shaders:
        at = tag.offset
        base = _index(data, at + DIFFUSE_BASE_MAP)
        if base == -1:
            continue
        cube = means.get((_index(data, at + REFLECTION_CUBE_MAP) & 0xFFFF, 0))
        if not cube:
            continue
        perpendicular, parallel = struct.unpack_from("<ff", data, at + REFLECTION_BRIGHTNESS)
        tint_perpendicular = struct.unpack_from("<3f", data, at + SPECULAR_PERPENDICULAR_COLOR)
        tint_parallel = struct.unpack_from("<3f", data, at + SPECULAR_PARALLEL_COLOR)
        scale = min(max(struct.unpack_from("<f", data, at + REFLECTION_LIGHTMAP_SCALE)[0], 0.0), 1.0)
        material = struct.unpack_from("<3f", data, at + DIFFUSE_MATERIAL_COLOR)
        brightness = parallel + (perpendicular - parallel) * VIEW_F
        pages = [means[page] for page in lightmaps.get(tag.index & 0xFFFF, []) if page in means]
        light = [max(sum(p[c] for p in pages) / len(pages), LIGHTMAP_FLOOR) if pages else 0.5 for c in range(3)]
        k = []
        for c in range(3):
            fourth = cube[c] ** 4
            tint = tint_parallel[c] + (tint_perpendicular[c] - tint_parallel[c]) * VIEW_F
            color = (fourth + (cube[c] - fourth) * tint) * brightness
            unlit = 0.0 if with_lightmap_share else color * scale / light[c]
            k.append((color * (1.0 - scale) + unlit) / max(material[c], 0.05))
        result[tag.index & 0xFFFF] = (base & 0xFFFF, tuple(k))
    return result


def record(k) -> bytes:
    return BAKE.pack(BAKE_MAGIC, *k)


def base_tints(xmap) -> dict:
    """base map tag index -> RGB tint to add, from the trimmed map's records
    (the mean where several shaders share a base map)"""
    data, sums, plain = xmap.data, {}, set()
    for tag in xmap.tags_of("senv"):
        magic, *k = BAKE.unpack_from(data, tag.offset + BAKE_OFFSET)
        base = _index(data, tag.offset + DIFFUSE_BASE_MAP)
        if base == -1:
            continue
        if magic != BAKE_MAGIC:
            plain.add(base & 0xFFFF)
            continue
        entry = sums.setdefault(base & 0xFFFF, [0.0, 0.0, 0.0, 0])
        for c in range(3):
            entry[c] += k[c]
        entry[3] += 1
    # (a base map an unreflective shader draws too is left as it is)
    return {base: tuple(entry[c] / entry[3] for c in range(3)) for base, entry in sums.items() if base not in plain}


def lightmap_patches(xmap, strength: float) -> list:
    """the unlit share of each reflective material's tint, C x m / (material
    colour x its base map's mean), added to the lightmap texels its
    triangles cover (with a texel's margin, for the bilinear filter's
    edges): (file offset, bytes) of each lightmap bitmap so changed, its
    16-bit texels swizzled as the Xbox's are. A texel two materials cover
    takes the larger tint"""
    from .geometry import Reader
    from .xbox_bitmaps import bitmaps_of, decode_level, swizzle_masks, _spread_table
    data, reader = xmap.data, Reader(xmap)
    shaders = {}
    for tag in xmap.tags_of("senv"):
        at = tag.offset
        if max(struct.unpack_from("<ff", data, at + REFLECTION_BRIGHTNESS)) <= 0 or \
                _index(data, at + REFLECTION_CUBE_MAP) == -1:
            continue
        scale = min(max(struct.unpack_from("<f", data, at + REFLECTION_LIGHTMAP_SCALE)[0], 0.0), 1.0)
        if scale > 0:
            shaders[tag.index & 0xFFFF] = scale
    if not shaders:
        return []
    cubes = {_index(data, xmap.tags[i].offset + REFLECTION_CUBE_MAP) & 0xFFFF for i in shaders}
    bases = {_index(data, xmap.tags[i].offset + DIFFUSE_BASE_MAP) & 0xFFFF for i in shaders
             if _index(data, xmap.tags[i].offset + DIFFUSE_BASE_MAP) != -1}
    means = _means(xmap, cubes | bases)
    adds = {}
    for index, scale in shaders.items():
        at = xmap.tags[index].offset
        cube = means.get((_index(data, at + REFLECTION_CUBE_MAP) & 0xFFFF, 0))
        base = means.get((_index(data, at + DIFFUSE_BASE_MAP) & 0xFFFF, 0), [0.5, 0.5, 0.5])
        if not cube:
            continue
        perpendicular, parallel = struct.unpack_from("<ff", data, at + REFLECTION_BRIGHTNESS)
        tint_perpendicular = struct.unpack_from("<3f", data, at + SPECULAR_PERPENDICULAR_COLOR)
        tint_parallel = struct.unpack_from("<3f", data, at + SPECULAR_PARALLEL_COLOR)
        material = struct.unpack_from("<3f", data, at + DIFFUSE_MATERIAL_COLOR)
        brightness = parallel + (perpendicular - parallel) * VIEW_F
        add = []
        for c in range(3):
            fourth = cube[c] ** 4
            tint = tint_parallel[c] + (tint_perpendicular[c] - tint_parallel[c]) * VIEW_F
            color = (fourth + (cube[c] - fourth) * tint) * brightness
            add.append(strength * color * scale / (max(material[c], 0.05) * max(base[c], 0.05)))
        adds[index] = add
    pages = {}
    for region in range(1, len(reader.regions)):
        file_offset, base_address, _ = reader.regions[region]
        root = file_offset + struct.unpack_from("<I", data, file_offset)[0] - base_address
        bitmaps = _index(data, root + SBSP_LIGHTMAP_BITMAPS)
        if bitmaps == -1:
            continue
        surfaces = [struct.unpack_from("<3H", data, at) for at in reader.block(region, root + SBSP_SURFACES, 6)]
        for lightmap in reader.block(region, root + SBSP_LIGHTMAPS, LIGHTMAP_SIZE):
            bitmap_index = struct.unpack_from("<h", data, lightmap)[0]
            if bitmap_index < 0:
                continue
            for material in reader.block(region, lightmap + LIGHTMAP_MATERIALS, MATERIAL_SIZE):
                shader = struct.unpack_from("<I", data, material + MATERIAL_SHADER)[0]
                if shader == 0xFFFFFFFF or (shader & 0xFFFF) not in adds:
                    continue
                source = reader.material(region, material, surfaces)
                if source.reason or not source.lightmap_uvs:
                    continue
                pages.setdefault((bitmaps & 0xFFFF, bitmap_index), []).append((source, adds[shader & 0xFFFF]))
    found = {(b.tag_index, b.bitmap_index): b for b in bitmaps_of(xmap)}
    patches = []
    for key, covering in pages.items():
        bitmap = found.get(key)
        if not bitmap or bitmap.format_name != "r5g6b5" or bitmap.linear or bitmap.compressed:
            continue
        width, height, texels = decode_level(data, bitmap, 0)
        extra = [[0.0, 0.0, 0.0] for _ in range(width * height)]
        for source, add in covering:
            uvs = [((u * 2 + 1) / 65535.0 * width, (v * 2 + 1) / 65535.0 * height) for u, v in source.lightmap_uvs]
            for a, b, c in source.triangles:
                _cover(uvs[a], uvs[b], uvs[c], width, height, extra, add)
        mask_x, mask_y, _ = swizzle_masks(width, height, 1)
        xs, ys = _spread_table(width, mask_x), _spread_table(height, mask_y)
        offset = next(o for f, level, o, s in bitmap.layout() if f == 0 and level == 0)
        out = bytearray(data[offset:offset + width * height * 2])
        changed = False
        for y in range(height):
            for x in range(width):
                e = extra[y * width + x]
                if not (e[0] or e[1] or e[2]):
                    continue
                t = texels[y * width + x]
                r = min(255, (t >> 16 & 0xFF) + round(255 * e[0]))
                g = min(255, (t >> 8 & 0xFF) + round(255 * e[1]))
                b = min(255, (t & 0xFF) + round(255 * e[2]))
                struct.pack_into("<H", out, (ys[y] + xs[x]) * 2, (r >> 3) << 11 | (g >> 2) << 5 | b >> 3)
                changed = True
        if changed:
            patches.append((offset, bytes(out)))
    return patches


def _cover(a, b, c, width, height, extra, add):
    """the texels a triangle (in texels) covers, and those within a texel of
    it, each taking add (the larger, where another did already)"""
    x0, x1 = int(max(min(a[0], b[0], c[0]) - 1, 0)), int(min(max(a[0], b[0], c[0]) + 1, width - 1))
    y0, y1 = int(max(min(a[1], b[1], c[1]) - 1, 0)), int(min(max(a[1], b[1], c[1]) + 1, height - 1))
    area = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
    if area == 0:
        return

    def edge(p, q, x, y):
        return ((q[0] - p[0]) * (y - p[1]) - (q[1] - p[1]) * (x - p[0])) / area

    for y in range(y0, y1 + 1):
        for x in range(x0, x1 + 1):
            px, py = x + 0.5, y + 0.5
            for dx, dy in ((0, 0), (-0.75, 0), (0.75, 0), (0, -0.75), (0, 0.75)):
                w0, w1, w2 = edge(b, c, px + dx, py + dy), edge(c, a, px + dx, py + dy), edge(a, b, px + dx, py + dy)
                if (w0 >= 0 and w1 >= 0 and w2 >= 0) or (w0 <= 0 and w1 <= 0 and w2 <= 0):
                    e = extra[y * width + x]
                    for channel in range(3):
                        e[channel] = max(e[channel], add[channel])
                    break

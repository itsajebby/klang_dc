"""A sky's mean colour, from its own shaders' bitmaps (phase N17's rays' equivalent: where the rays leave a view's
sky out, the view is cleared to this colour, not the fog's: render_sky.c, dc_xbox_pvr.c).

The sky's model's shaders, in the model's order: a shader_model's base map is an opaque layer (the mean of the opaque
layers is the backdrop; with none, the sky's outdoor fog colour, the clear the layers are drawn over), then each
transparent (generic, chicago) layer composited over it by its blend (alpha blend by the first map's mean alpha, add,
multiply, alpha multiply add). A bitmap's mean is its smallest level's: the 1 x 1 level is the mean by construction.

The word goes into the sky tag's first padding bytes (HEK's `pad 24` after the animation graph: offsets 0x20..0x37
of struct sky; the game reads the tag's model (0x00), animation graph (0x10), fogs (0x58..0x97), indoor fog screen
(0x98), render model regions, animations and lights (0xAC..); never 0x20..0x57): the container's layout and version
are the same. 0 means none: the clear stays the fog's."""

import struct

from .materials import (CHICAGO_MAP_BITMAP, CHICAGO_MAP_SIZE, GENERIC_MAP_BITMAP, GENERIC_MAP_SIZE, SOSO_MULTIPURPOSE_MAP,
                        TAG_REFERENCE_INDEX, TRANSPARENT_MAPS, read_transparent)
from .xbox_map import group_name

SKY_MEAN_OFFSET = 0x20          # in struct sky: the padding after the animation graph
SKY_OUTDOOR_FOG_COLOR = 0x58    # real_rgb_color of struct sky_atmospheric_fog
MODEL_SHADERS = 0xDC            # geometry.py's
SHADER_REFERENCE_SIZE = 32
SOSO_BASE_MAP = SOSO_MULTIPURPOSE_MAP - 0x10   # shader_model: the base map precedes the multipurpose map


def bitmap_mean(xmap, tag_index: int, cache: dict):
    """(r, g, b, a) in 0..1 of a bitmap tag's first bitmap's smallest level, or None"""
    if tag_index in cache:
        return cache[tag_index]
    from .xbox_bitmaps import bitmaps_of, decode_level
    mean = None
    for bitmap in bitmaps_of(xmap):
        if bitmap.tag_index == tag_index and not bitmap.bitmap_index and not bitmap.problem(len(xmap.data)):
            try:
                _, _, texels = decode_level(xmap.data, bitmap, bitmap.levels - 1)
                count = max(len(texels), 1)
                mean = tuple(sum((t >> shift) & 0xFF for t in texels) / count / 255.0 for shift in (16, 8, 0, 24))
            except (ValueError, IndexError):
                mean = None
            break
    cache[tag_index] = mean
    return mean


def reference(xmap, offset: int) -> int:
    """the tag index a tag reference at offset holds, -1 if empty"""
    value = struct.unpack_from("<i", xmap.data, offset + TAG_REFERENCE_INDEX)[0]
    return -1 if value in (-1, 0xFFFFFFFF) else value & 0xFFFF


def layers_of(xmap, shader_tag, cache: dict):
    """a shader's layers: [("opaque", rgb)] or [(blend, rgb, alpha)]; none for what a sky does not draw"""
    group = group_name(shader_tag.group)
    o = shader_tag.offset
    if group == "soso":
        bitmap = reference(xmap, o + SOSO_BASE_MAP)
        mean = bitmap_mean(xmap, bitmap, cache) if bitmap != -1 else None
        return [("opaque", mean[:3])] if mean else []
    if group in ("sotr", "schi", "scex"):
        import sys
        from . import materials
        sys.path.insert(0, str(materials.ROOT / "dreamcast/tools"))
        import nv2a_combiners as nv2a
        shader = read_transparent(xmap, shader_tag, group == "sotr")
        config = (materials.generic_config(xmap, shader, False)[0] if group == "sotr"
                  else materials.chicago_config(xmap, shader, shader_tag))
        texels = []
        for stage in range(4):
            bitmap = shader.maps[stage] if stage < len(shader.maps) else -1
            mean = bitmap_mean(xmap, bitmap & 0xFFFF, cache) if bitmap not in (-1, 0xFFFFFFFF) else None
            texels.append(list(mean) if mean else [0.0, 0.0, 0.0, 0.0])
        # (the pixel shader at the maps' means: the vertex colour white, as the sky is lit, the specular none)
        out = nv2a.evaluate(config, [1.0, 1.0, 1.0, 1.0], [0.0, 0.0, 0.0, 1.0], texels)
        return [(shader.blend, tuple(out[:3]), out[3])]
    return []


def composite(backdrop, opaque, layers):
    """the colour of a sky: its opaque layers' mean (else the backdrop), the transparent layers drawn over it"""
    out = list(sum(c) / len(opaque) for c in zip(*opaque)) if opaque else list(backdrop)
    for blend, rgb, alpha in layers:
        if blend == 0:                       # alpha blend
            out = [d * (1 - alpha) + s * alpha for d, s in zip(out, rgb)]
        elif blend == 1:                     # multiply
            out = [d * s for d, s in zip(out, rgb)]
        elif blend == 2:                     # double multiply
            out = [min(d * s * 2, 1.0) for d, s in zip(out, rgb)]
        elif blend == 3:                     # add
            out = [min(d + s, 1.0) for d, s in zip(out, rgb)]
        elif blend == 4:                     # subtract
            out = [max(d - s, 0.0) for d, s in zip(out, rgb)]
        elif blend == 7:                     # alpha multiply add
            out = [min(s + d * (1 - alpha), 1.0) for d, s in zip(out, rgb)]
    return out


def sky_means(xmap) -> list:
    """[(the sky tag, its mean as an ARGB word or 0, a line for the log)] for each sky tag of the map"""
    cache = {}
    result = []
    for sky in xmap.tags_of("sky "):
        o = sky.offset
        backdrop = struct.unpack_from("<3f", xmap.data, o + SKY_OUTDOOR_FOG_COLOR)
        model_index = reference(xmap, o)
        word, line = 0, f"{sky.name}: no model"
        if model_index != -1 and xmap.tags[model_index].offset >= 0:
            model = xmap.tags[model_index]
            opaque, layers, names = [], [], []
            for shader in xmap.block(model.offset + MODEL_SHADERS, SHADER_REFERENCE_SIZE):
                index = reference(xmap, shader)
                if index == -1 or xmap.tags[index].offset < 0:
                    continue
                for layer in layers_of(xmap, xmap.tags[index], cache):
                    if layer[0] == "opaque":
                        opaque.append(layer[1])
                    else:
                        layers.append(layer)
                    names.append(xmap.tags[index].name.rsplit("\\", 1)[-1])
            if opaque or layers:
                rgb = composite(backdrop, opaque, layers)
                word = 0xFF000000 | sum(min(max(int(round(c * 255)), 0), 255) << shift for c, shift in zip(rgb, (16, 8, 0)))
                line = (f"{sky.name}: mean {word & 0xFFFFFF:06X} from {len(opaque)} opaque and {len(layers)} blended layers "
                        f"({', '.join(names)}), backdrop {tuple(round(c, 2) for c in backdrop)}")
            else:
                line = f"{sky.name}: no layers"
        result.append((sky, word, line))
    return result

"""A structure material's detail map's mean, for the 3-4-view cut that leaves the detail pass out (the internal notes/
cuts-3-4-views-1106.md, cut 3; N46's equivalent: "the detail map's mean folded into the base map's tint").

A shader_environment's primary detail map multiplies the lightmap-and-base-map colour near the eye (the Xbox's
"double biased multiply" is dest x 2 x detail, "multiply" dest x detail). Drawn without it, the surface is off by that
map's mean. The game, at 3 and 4 views, multiplies the base pass's material colour by the mean instead (dc_xbox_native.c).

The mean is a bitmap's smallest level (the 1 x 1 level, as sky_mean.py): the multiplier per channel (x2 for the doubled
function), at most 1 because the material colour only darkens. The word goes into the shader tag's first padding bytes
(HEK's `pad 24` after the base map: struct shader_environment_diffuse_properties' reserved2C, at 0x6C + 0x2C; the game's
tag definition never reads it): the container's layout and version are the same. 0 means none (no detail map, the
add function, or a mean within 1.5% of neutral in every channel): the pass is left out and nothing else changes."""

import struct

from .sky_mean import bitmap_mean, reference

SENV_DIFFUSE = 0x6C
SENV_DETAIL_FUNCTION = SENV_DIFFUSE + 0x44      # short: 0 double biased multiply, 1 multiply, 2 double biased add
SENV_DETAIL_MAP = SENV_DIFFUSE + 0x4C           # tag reference
SENV_DETAIL_MEAN_OFFSET = SENV_DIFFUSE + 0x2C   # four padding bytes: ARGB, alpha 0xFF when set
NEUTRAL = 0.015


def detail_means(xmap) -> list:
    """[(the shader tag, its detail multiplier as an ARGB word or 0, a line for the log)] for each environment shader"""
    cache = {}
    result = []
    for shader in xmap.tags_of("senv"):
        o = shader.offset
        function = struct.unpack_from("<h", xmap.data, o + SENV_DETAIL_FUNCTION)[0]
        bitmap = reference(xmap, o + SENV_DETAIL_MAP)
        if bitmap == -1 or function == 2:
            continue
        mean = bitmap_mean(xmap, bitmap, cache)
        if not mean:
            result.append((shader, 0, f"{shader.name}: detail map's mean unreadable"))
            continue
        factor = 2.0 if function == 0 else 1.0
        rgb = tuple(min(1.0, c * factor) for c in mean[:3])
        if all(abs(c - 1.0) <= NEUTRAL for c in rgb) or all(abs(c * factor - 1.0) <= NEUTRAL for c in mean[:3]):
            result.append((shader, 0, f"{shader.name}: neutral ({', '.join(f'{c * factor:.3f}' for c in mean[:3])})"))
            continue
        word = 0xFF000000 | sum(int(round(c * 255.0)) << shift for c, shift in zip(rgb, (16, 8, 0)))
        result.append((shader, word, f"{shader.name}: x{factor:.0f} mean " +
                       ", ".join(f"{c * factor:.3f}" for c in mean[:3]) + f" -> {word:#010x}"))
    return result

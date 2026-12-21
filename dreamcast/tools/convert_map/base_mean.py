"""A structure material's base map's mean, for phase P1's far lightmap pass (an internal note,
an internal note section 4): past a distance a structure meshlet is drawn by its lightmap pass alone,
the material colour times this mean in place of the base map's pass.

The mean is a bitmap's smallest level (as sky_mean.py and detail_mean.py), plus the tint the effects tier's baked
reflection adds to that base map (reflection_bake.py: the bitmaps plug-in adds it to each texel in proportion to its
brightness, so the texture's mean takes the tint itself), clamped to 1, so the far pass's colour is the drawn base
map's mean. The word goes into the shader tag's second padding word (HEK's `pad 24` after the base map: struct
shader_environment_diffuse_properties' reserved2C, its bytes 4..7, at 0x6C + 0x30; the first four are detail_mean.py's;
the game's tag definition never reads either): the container's layout and version are the same. ARGB, alpha 0xFF when
set; 0 means none (no base map, or its mean unreadable): the material keeps its base pass at every distance."""

import struct

from .sky_mean import bitmap_mean, reference

SENV_DIFFUSE = 0x6C
SENV_BASE_MAP = SENV_DIFFUSE + 0x1C             # tag reference
SENV_BASE_MEAN_OFFSET = SENV_DIFFUSE + 0x30     # four padding bytes: ARGB, alpha 0xFF when set


def base_means(xmap, bakes: dict = None) -> list:
    """[(the shader tag, its base map's mean as an ARGB word or 0, a line for the log)] for each environment shader;
    bakes {shader tag index: (base map tag index, tint RGB)}: the reflection records the trim writes"""
    bakes = bakes or {}
    cache = {}
    shaders = list(xmap.tags_of("senv"))
    # (reflection_bake.base_tints's rule: a base map's tint the mean of its shaders' records, none if an unbaked shader
    # draws it too)
    sums, plain = {}, set()
    for shader in shaders:
        bitmap = reference(xmap, shader.offset + SENV_BASE_MAP)
        if bitmap == -1:
            continue
        baked = bakes.get(shader.index & 0xFFFF)
        if not baked:
            plain.add(bitmap)
            continue
        entry = sums.setdefault(bitmap, [0.0, 0.0, 0.0, 0])
        for c in range(3):
            entry[c] += baked[1][c]
        entry[3] += 1
    tints = {bitmap: tuple(e[c] / e[3] for c in range(3)) for bitmap, e in sums.items() if bitmap not in plain}
    result = []
    for shader in shaders:
        bitmap = reference(xmap, shader.offset + SENV_BASE_MAP)
        if bitmap == -1:
            result.append((shader, 0, f"{shader.name}: no base map"))
            continue
        mean = bitmap_mean(xmap, bitmap, cache)
        if not mean:
            result.append((shader, 0, f"{shader.name}: base map's mean unreadable"))
            continue
        tint = tints.get(bitmap, (0.0, 0.0, 0.0))
        rgb = tuple(min(1.0, max(0.0, m + t)) for m, t in zip(mean[:3], tint))
        word = 0xFF000000 | sum(int(round(c * 255.0)) << shift for c, shift in zip(rgb, (16, 8, 0)))
        line = f"{shader.name}: mean " + ", ".join(f"{c:.3f}" for c in mean[:3])
        if any(tint):
            line += " + tint " + ", ".join(f"{c:.3f}" for c in tint)
        result.append((shader, word, line + f" -> {word:#010x}"))
    return result

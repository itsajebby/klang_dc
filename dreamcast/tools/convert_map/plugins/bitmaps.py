"""BITM: every bitmap of the map's bitmap tags as a PVR-native texture,
twiddled, ready to copy into video memory.

For each bitmap (each face of a cube map, each slice of a 3D texture):
- its class (surface, detail, bump, light map, sprite, interface, cube map,
  volume) sets a size cap and whether it may have mipmaps or be VQ;
- the largest Xbox level within the cap is decoded (texture_size), and
  resampled to powers of two when it isn't (a linear bitmap, or a side
  under 8);
- its alpha picks the format: none RGB565, 0 or 1 ARGB1555, else ARGB4444;
- a square power-of-two bitmap whose class allows it, with mipmaps on the
  Xbox, gets the PVR's whole chain (the Xbox's own levels, then halvings);
- an opaque or 1-bit-alpha colour map is VQ (vq.py) where the VQ texture is
  well under the 16-bit one's size and close enough to the source
  (--vq-min-psnr); otherwise it is 16-bit. ARGB4444 ones (the menus' art,
  smooth alpha) are tried as VQ too, under the same PSNR floor: 6x smaller
  on ui.map where they stayed 16-bit (--no-vq-alpha keeps them 16-bit).
  An ARGB4444 world texture from 8 bits a channel is dithered by error
  diffusion first (DITHER_XBOX_FORMATS): bloodgulch's sky blue, rounded to
  4 bits, banded in rings of other hues (--no-dither rounds);
Identical textures are stored once.

A self-illumination map (an environment shader's, and nothing else's) with
--self-illumination-red has its red copied to green and blue: the Xbox's
combiners read its red as the primary colour's mask (green the secondary's,
alpha the plasma's; blue never), and the native path draws its texture
times the primary colour (rasterizer_xbox_environment.c's lightmap pass,
dc_xbox_native.c's glow pass), so red alone is the Xbox's primary term.
Without it the texture's own colours were drawn: magenta where a map's red
and blue were set (Damnation's circuit panels).

With --self-illumination-plasma, a self-illumination map whose shader has
a plasma (its on or off colour not black) gets a second texture, its record
at layer PLASMA_LAYER: PAL8, one level, each texel's index its alpha's 4
bits then its blue's (the plasma's phase and its intensity mask: the
Xbox's combiners compare the phase with the plasma's animated value and
weigh the plasma's colour by the mask; a DXT3 map's alpha is 4 bits). The
runtime fills a palette bank with each index's plasma colour once a frame
and draws the texture added over the glow.

A base map whose environment shader's reflection the trim baked (the
effects tier's reflections "baked": reflection_bake.py) has the tint the
reflection pass would have added added to its texels first, each texel's
share by its brightness (the mean texel takes the tint), so the texture's
contrast is kept.

A multiplayer map (the cache header's type) has a surface VQ floor of 26.5
dB, the campaign's (user, 2026-10-21, from build/vq-floor's comparison):
its large surface textures that missed 30 dB by 1-3 dB were 16-bit and
filled video memory (Blood Gulch: twelve of 128-682 KB, 4.7 MB of 4.8),
and the route read them from the disc in its frames. Below 26.5 a texture
stays 16-bit (the video noise, 22 dB). --vq-min-psnr-class surface=30
keeps the old floor.

Phase TQ (an internal note), two switches, on by
default for a multiplayer map since 2026-11-16 (the project plan D179, the user's
yes to the sheet), each at no more bytes than the encoding before them
(--no-base-maps-opaque and --vq-refine off bisect):
- --base-maps-opaque: a bitmap only environment shaders' base maps
  reference (colour_only_tags) drops its alpha, the Xbox's specular mask,
  which nothing on the console draws: RGB565 VQ where it was ARGB4444 VQ.
  The b30 metals, the grounds of Blood Gulch and Sidewinder, Damnation's
  covenant metal: 4 bits a channel were their blotches (+2 to +13 dB);
- --vq-refine sky|structure|all: vq.REFINE's fuller fit (24 passes, 2
  refits after the rounding) for the baked sky, also the structure's base
  maps, or every texture; the pure-Python path (the build machine has no
  numpy) was 4 passes, stuck on the skies' gradients (Damnation's +2.4 dB).
Either encodes today's texture first and caps the new codebook at its
entries, keeping today's where the new one would still be larger.

Phase VQF (an internal note): the baked skies are encoded by vq.quantize_fit with --sky-vq-fit fit (the project plan D195;
off by default, so main's maps stay the base disc's, and on in the next base disc's convert arguments; legacy is the default), a k-means++ fit that takes the gradient skies +4 to +5 dB at the same
entry count. The fit is host/vq_fit.c (phase BLD; it was numpy's); each bake's encoding is made once and kept beside it.
--sky-half (built, off) makes the skies 1024 x 256, 65 KB of video memory a map less. No other texture's encoding
changes.

--campaign is the campaign's policy (an internal note, "The campaign's
video memory"): a mission's view needs 3-6 MB of textures as they are
converted for the menus and multiplayer, against about 4 MB of video memory.
It sets:
- the VQ floor to 26.5 dB for every class but interface (30 dB: the HUD's
  art, drawn near 1:1). VQ at full size is both smaller and closer to the
  source than the 16-bit texture at half the size (20-29 dB on a10's
  largest);
- the masks (--masks-cap 256, --masks-vq-min-psnr 0): a bitmap only the
  shaders' maps that dc_xbox_native.c doesn't draw reference (a model's
  multipurpose, detail and reflection maps; the environment's bump,
  secondary and micro detail and reflection maps: MASK_ROLES, found through
  tag_walk.references), sampled only by a draw that falls back to the
  device, is capped to 256 and VQ whatever its PSNR;
- the bump maps' cap to 64 (no native path draws them).
Each of its settings is also an option of its own, which overrides it.
"""

import argparse
import math
import hashlib
import os
import struct
import types
from concurrent.futures import ProcessPoolExecutor

from .. import fp_redesign, lightmap_atlas, reflection_bake, tiers
from ..xbox_map import MAP_TYPE_MULTIPLAYER, MAP_TYPE_MENU
from .. import ctl_pad, images, live_header, menu_art, plasma_pattern, pvr, sky_deck, sky_disc, sky_panorama, sky_ring, vq, water_ripple
from ..container import align, pad
from ..registry import Plugin, Result, register
from ..xbox_bitmaps import (GROUP_CUBE, GROUP_INTERFACE, GROUP_SPRITES, TYPE_3D, TYPE_CUBE, USAGE_DETAIL,
                            USAGE_HEIGHT, USAGE_LIGHT, USAGE_VECTOR, bitmaps_of, decode_level)

HEADER = struct.Struct("<8I")                 # 32 bytes
RECORD = struct.Struct("<HHHBBIHHIIHHBBH")   # 32 bytes

# classes: (name, default cap, mipmaps allowed, VQ allowed)
CLASSES = (
    # (1024: the 3D textures at the Xbox's own size, the ring's detail; chosen
    # over 256 and 512 after comparing the menu: 232 KB more video memory)
    ("surface", 1024, True, True),
    ("detail", 128, True, True),
    ("bump", 128, True, False),
    ("lightmap", 256, True, True),
    ("sprite", 256, False, True),
    # (512: the menus' logo and art at their own resolution, chosen over
    # 256 after comparing them: ui.map's textures 4.5 MB rather than 3.0)
    ("interface", 512, False, True),
    ("cubemap", 64, False, True),
    ("volume", 32, False, False),
    # (phase N65: the baked sky's texture, sky_panorama.py's records; no Xbox bitmap is of it)
    ("sky", 1024, False, True),
    # (phase WPB's W3: a water shader's baked ripple tile, water_ripple.py's records; keyed to the shader's tag)
    ("ripple", 128, False, True),
    # (phase SF: a plasma shader's baked lacework tile, plasma_pattern.py's records; keyed to the shader's tag)
    ("plasma", 128, False, False),
)
CLASS_INDEX = {name: index for index, (name, _, _, _) in enumerate(CLASSES)}

# record flags
FLAG_LINEAR = 1 << 0          # the Xbox addressed it in texels (a linear texture)
FLAG_ALPHA = 1 << 1           # has alpha
FLAG_ALPHA_BINARY = 1 << 2    # alpha only 0 or 1
FLAG_SHARED = 1 << 3          # its data is another record's too
FLAG_REDUCED = 1 << 4         # a smaller level than the Xbox's largest (the size cap)
FLAG_RESAMPLED = 1 << 5       # resampled to the PVR's sizes
FLAG_VQ = 1 << 6
FLAG_MIPMAPPED = 1 << 7
FLAG_SKY_ONLY = 1 << 8        # only a baked sky's shaders use it: the dome leaves it undrawn (sky_panorama.owned_bitmap_tags)
FLAG_FP_VIEWS_SHIFT = 9       # bits 9-11: a redesigned first person's atlas, the view counts that draw it (1, 2, 3-4;
                              # fp_redesign.py): the map-start preload leaves it out at the others
FLAG_LEVEL_SHIFT = 12         # bits 12-15: the Xbox level it was made from

VQ_MAXIMUM_SIZE_RATIO = 0.6
VQ_MINIMUM_PSNR = 30.0
# an ARGB4444 texture from 8 bits a channel (A8R8G8B8, A8: gradients, which
# rounding to 4 bits bands) is dithered before it is encoded, plain or VQ,
# in the world's classes, drawn magnified and filtered, where the grain
# averages out (not the menus' and HUD's art, drawn near 1:1, nor bump, cube
# or volume maps). The limit on its size keeps the pure-Python pass short
DITHER_XBOX_FORMATS = ("a8r8g8b8", "a8")
DITHER_CLASSES = ("surface", "detail", "lightmap")
DITHER_MAXIMUM_TEXELS = 512 * 512

# the shaders' maps the native paths don't draw (dc_xbox_native.c: a model's
# base map; the environment's lightmap, base and primary detail maps): a
# bitmap only these reference is a mask (--masks-cap)
MASK_ROLES = {("soso", "multipurpose_map"), ("soso", "detail_map"), ("soso", "reflection_cube_map"),
              ("senv", "secondary_detail_map"), ("senv", "micro_detail_map"), ("senv", "bump_map"),
              ("senv", "reflection_cube_map")}
# the HUD's art (ui\hud\): drawn 1:1 over every frame, where VQ's blocks show
# (the ammo meters' bullets at 32 dB, notched and blotched): a bitmap of it
# is VQ only at this PSNR or above, else 16-bit. Not the scopes' masks, soft
# vignettes VQ draws well (the sniper's is 512x256). Bloodgulch: 10 bitmaps,
# about 385 KB more in the textures' budget when all are drawn (the meters,
# ammo icons and reticle warnings always are; the pickup prompts' icons
# while shown). A simpler HUD of the port's own is the later answer
# (the log, the project log, "Rendering on the Dreamcast")
HUD_VQ_MIN_PSNR = 37.0
HUD_PREFIX = "ui\\hud\\"
HUD_VQ_EXEMPT = "scope_mask"
# a multiplayer map's own class floors (the module's text)
MULTIPLAYER_CLASS_VQ_MIN_PSNR = {"surface": 26.5}
# --campaign
CAMPAIGN_VQ_MIN_PSNR = 26.5
CAMPAIGN_CLASS_VQ_MIN_PSNR = {"interface": 30.0}
CAMPAIGN_CAPS = {"bump": 64}
CAMPAIGN_MASKS_CAP = 256
CAMPAIGN_MASKS_VQ_MIN_PSNR = 0.0


def mask_tags(xmap) -> set:
    """the bitmap tags only MASK_ROLES reference (by tag index)"""
    from .. import tag_walk
    from ..xbox_map import group_name

    walk = tag_walk.walk(xmap, bsps=False)
    roles = {}
    for tag, label, datum, _, _ in walk.references:
        target = datum & 0xFFFF
        if tag < 0 or datum == 0xFFFFFFFF or target >= len(xmap.tags) or "predicted_resources" in label:
            continue
        if group_name(xmap.tags[target].group) != "bitm" or group_name(xmap.tags[tag].group) == "bitm":
            continue
        roles.setdefault(target, set()).add((group_name(xmap.tags[tag].group), label))
    return {tag for tag, found in roles.items() if found <= MASK_ROLES}


def sky_bitmap_tags(xmap) -> set:
    """(phase MF6, --sky-unsquared) the bitmap tags a sky draws: its tag's references, theirs (the sky's model, lens
    flares), and theirs (the model's shaders), to the bitmaps (by tag index)"""
    from .. import tag_walk
    from ..xbox_map import group_name

    walk = tag_walk.walk(xmap, bsps=False)
    targets = {}
    for tag, label, datum, _, _ in walk.references:
        if tag < 0 or datum == 0xFFFFFFFF or (datum & 0xFFFF) >= len(xmap.tags) or "predicted_resources" in label:
            continue
        targets.setdefault(tag, set()).add(datum & 0xFFFF)
    found, frontier = set(), {sky.index for sky in xmap.tags_of("sky ")}
    for _ in range(3):
        frontier = {target for tag in frontier for target in targets.get(tag, ())} - found
        found |= frontier
    return {tag for tag in found if group_name(xmap.tags[tag].group) == "bitm"}


def glow_tags(xmap) -> set:
    """the bitmap tags only environment shaders' self-illumination maps
    reference (by tag index)"""
    from .. import tag_walk
    from ..xbox_map import group_name

    walk = tag_walk.walk(xmap, bsps=False)
    roles = {}
    for tag, label, datum, _, _ in walk.references:
        target = datum & 0xFFFF
        if tag < 0 or datum == 0xFFFFFFFF or target >= len(xmap.tags) or "predicted_resources" in label:
            continue
        if group_name(xmap.tags[target].group) != "bitm" or group_name(xmap.tags[tag].group) == "bitm":
            continue
        roles.setdefault(target, set()).add((group_name(xmap.tags[tag].group), label))
    return {tag for tag, found in roles.items() if found == {("senv", "self_illumination_map")}}


def colour_only_tags(xmap) -> set:
    """the bitmap tags only environment shaders' base maps reference (by tag
    index): their alpha is the Xbox's specular mask (and a blended shader's
    detail blend), which nothing on the console draws (the structure's
    specular pass is left out, dc_xbox_native.c's SL; an alpha-tested
    shader's cutout is its bump map's alpha; the native paths draw only the
    primary detail map), so --base-maps-opaque converts them without it"""
    from .. import tag_walk
    from ..xbox_map import group_name

    walk = tag_walk.walk(xmap, bsps=True)
    roles = {}
    for tag, label, datum, _, _ in walk.references:
        target = datum & 0xFFFF
        if datum == 0xFFFFFFFF or target >= len(xmap.tags) or "predicted_resources" in label:
            continue
        if group_name(xmap.tags[target].group) != "bitm":
            continue
        # (a referrer the walk cannot name keeps the alpha)
        found = (group_name(xmap.tags[tag].group), label) if tag >= 0 else ("?", label)
        if found[0] != "bitm":
            roles.setdefault(target, set()).add(found)
    return {tag for tag, found in roles.items() if found == {("senv", "base_map")}}


def opaque(texels: list) -> list:
    return [t | 0xFF000000 for t in texels]


# (phase MPB, --sky-dither-4444 ordered: sky_panorama's 4 x 4 Bayer matrix at one 4-bit step, 17 levels, so a gradient keeps
# its mean over four texels where plain rounding bands it; the alpha is the texel's own)
ORDERED_AMPLITUDE = 17.0


def ordered_4444(width: int, texels: list, amplitude: float) -> list:
    pattern = [[(sky_panorama.BAYER4[y][x] / 16 - 15 / 32) * amplitude for x in range(4)] for y in range(4)]
    out = []
    for i, texel in enumerate(texels):
        offset = pattern[(i // width) % 4][(i % width) % 4]
        word = texel & 0xFF000000
        for shift in (16, 8, 0):
            level = min(15, max(0, round(((texel >> shift & 255) + offset) / 17)))
            word |= level * 17 << shift
        out.append(word)
    return out


# the plasma texture's record's layer (no cube map or 3D slice reaches it)
PLASMA_LAYER = 0x80
# (an environment shader's self-illumination: map at SENV_SELF_ILLUMINATION_MAP;
# its plasma's on colour 0x40 before it, the off colour after that)
SELF_ILLUMINATION_PLASMA_ON = 0x94 - 0xD4


def plasma_tags(xmap) -> set:
    """the bitmap tags an environment shader with a plasma has as its
    self-illumination map (by tag index)"""
    from ..xbox_map import group_name
    from ..materials import SENV_SELF_ILLUMINATION_MAP, TAG_REFERENCE_INDEX

    found = set()
    for tag in xmap.tags:
        if group_name(tag.group) != "senv" or tag.offset < 0:
            continue
        at = tag.offset + SENV_SELF_ILLUMINATION_MAP
        reference = struct.unpack_from("<i", xmap.data, at + TAG_REFERENCE_INDEX)[0]
        on_and_off = struct.unpack_from("<6f", xmap.data, at + SELF_ILLUMINATION_PLASMA_ON)
        if reference != -1 and any(on_and_off):
            found.add(reference & 0xFFFF)
    return found


def plasma_indices(texels: list) -> list:
    """each texel's alpha's 4 bits, then its blue's"""
    return [(round((t >> 24 & 0xFF) * 15 / 255) << 4) | round((t & 0xFF) * 15 / 255) for t in texels]


def red_replicated(texels: list) -> list:
    """each texel's red in its green and blue too, its alpha kept"""
    return [t & 0xFF000000 | (t >> 16 & 0xFF) * 0x010101 for t in texels]


def classify(bitmap) -> int:
    if bitmap.type == TYPE_CUBE or bitmap.group_type == GROUP_CUBE:
        return CLASS_INDEX["cubemap"]
    if bitmap.type == TYPE_3D:
        return CLASS_INDEX["volume"]
    if bitmap.usage in (USAGE_VECTOR, USAGE_HEIGHT):
        return CLASS_INDEX["bump"]
    if bitmap.usage == USAGE_LIGHT:
        return CLASS_INDEX["lightmap"]
    if bitmap.usage == USAGE_DETAIL:
        return CLASS_INDEX["detail"]
    if bitmap.group_type == GROUP_SPRITES:
        return CLASS_INDEX["sprite"]
    # the menus' and HUD's art: interface bitmaps, and 2D textures under ui\
    if bitmap.group_type == GROUP_INTERFACE or bitmap.tag_name.lower().startswith("ui\\"):
        return CLASS_INDEX["interface"]
    return CLASS_INDEX["surface"]


def _power_of_two_at_least(value: int) -> int:
    result = pvr.MINIMUM_SIZE
    while result < value and result < pvr.MAXIMUM_SIZE:
        result <<= 1
    return result


def texture_size(bitmap, cap: int) -> tuple:
    """(Xbox level, PVR width, height): the largest level whose texels are
    within cap * cap, at powers of two from 8 to 1024 (halved, both sides
    while the shorter can be, if it is still too large)"""
    level = 0
    while level + 1 < bitmap.levels:
        width, height, _ = bitmap.level_size(level)
        if width * height <= cap * cap and max(width, height) <= pvr.MAXIMUM_SIZE:
            break
        level += 1
    width, height, _ = bitmap.level_size(level)
    out_width, out_height = _power_of_two_at_least(width), _power_of_two_at_least(height)
    while out_width * out_height > cap * cap and max(out_width, out_height) > pvr.MINIMUM_SIZE:
        if min(out_width, out_height) > pvr.MINIMUM_SIZE:
            out_width, out_height = out_width // 2, out_height // 2
        elif out_width > out_height:
            out_width //= 2
        else:
            out_height //= 2
    return level, out_width, out_height


# (phase VIS, D181) an elongated surface texture made square, so the PVR can mipmap it
SQUARE_LEAST_ASPECT = 2
SQUARE_LEAST_SIDE = 32


def square_size(bitmap, cap: int, width: int, height: int):
    """(Xbox level, side) for a surface bitmap with the Xbox's mipmaps whose PVR size (width x height) is not square
    (two to one or longer, its shorter side 32 or more): a square of about the Xbox's own texel count (the power of
    two nearest the root of its level 0's, a tie up), within the cap, from the Xbox level nearest that size. The PVR
    mipmaps squares only: the menu ring's inner band, 2048x128, went as 1024x64 with none, aliased and shimmered at
    distance (VIS item 6). None: as before"""
    if bitmap.levels < 2 or width == height or min(width, height) < SQUARE_LEAST_SIDE or \
            max(width, height) < SQUARE_LEAST_ASPECT * min(width, height):
        return None
    source_width, source_height, _ = bitmap.level_size(0)
    side = 1 << int(math.log2(math.sqrt(source_width * source_height)) + 0.5)
    side = max(pvr.MINIMUM_SIZE, min(side, cap, pvr.MAXIMUM_SIZE))
    level = 0
    while level + 1 < bitmap.levels and min(bitmap.level_size(level + 1)[:2]) >= side:
        level += 1
    while level + 1 < bitmap.levels and max(bitmap.level_size(level)[:2]) > 2 * pvr.MAXIMUM_SIZE:
        level += 1
    return level, side


def reference_levels(data: bytes, bitmap, layer: int, level: int, width: int, height: int, count: int,
                     axes: bool = False) -> list:
    """the Xbox's texels at the PVR's sizes, largest first: its own levels
    where they are the size, else the last one halved (or resampled)"""
    source_width, source_height, texels = decode_level(data, bitmap, level, layer)
    if (source_width, source_height) != (width, height):
        texels = (images.resample_axes if axes else images.resample)(source_width, source_height, texels, width,
                                                                     height)
    levels = [(width, height, texels)]
    for index in range(1, count):
        w, h = max(width >> index, 1), max(height >> index, 1)
        xbox_level = level + index
        if xbox_level < bitmap.levels and bitmap.level_size(xbox_level)[:2] == (w, h):
            levels.append(decode_level(data, bitmap, xbox_level, layer))
        else:
            levels.append(images.box_half(*levels[-1]))
    return levels


def luminance(texel: int) -> float:
    return 0.299 * (texel >> 16 & 0xFF) + 0.587 * (texel >> 8 & 0xFF) + 0.114 * (texel & 0xFF)


def tinted(texels: list, tint, mean_luminance: float) -> list:
    """each texel with the tint (0-1 a channel) added in proportion to its
    brightness, the texture's mean brightness getting the tint itself (so
    the mean added is the tint, and dark texels, a crevice or a seam, stay
    dark), clamped"""
    if mean_luminance <= 0:
        return texels
    scale = [255 * value / mean_luminance for value in tint]
    out = []
    for t in texels:
        weight = luminance(t)
        out.append(t & 0xFF000000 | min(255, round((t >> 16 & 0xFF) + scale[0] * weight)) << 16 |
                   min(255, round((t >> 8 & 0xFF) + scale[1] * weight)) << 8 |
                   min(255, round((t & 0xFF) + scale[2] * weight)))
    return out


# ---------- one texture (in a worker process)

_map_data = None


def _load_map(path: str) -> None:
    global _map_data
    with open(path, "rb") as source:
        _map_data = source.read()


def convert_one(job: dict) -> dict:
    bitmap, layer, settings = job["bitmap"], job["layer"], job["settings"]
    name, cap, mipmaps_allowed, vq_allowed = settings["class"]
    if settings.get("plasma"):
        return convert_plasma(bitmap, cap)
    level, width, height = texture_size(bitmap, cap)
    square = square_size(bitmap, cap, width, height) if settings.get("square") and name == "surface" else None
    if square:
        level, width = square
        height = width
    mipmapped = (mipmaps_allowed and bitmap.levels > 1 and width == height)
    count = width.bit_length() if mipmapped else 1
    if settings.get("art"):
        # (phase DCA: the port's own picture in the bitmap's place, menu_art.py; the same size as the Xbox's)
        source_width, source_height, texels = menu_art.read_png(settings["art"][0])
        if (source_width, source_height) != (width, height):
            texels = images.resample(source_width, source_height, texels, width, height)
        levels = [(width, height, texels)]
        while len(levels) < count:
            levels.append(images.box_half(*levels[-1]))
    else:
        levels = reference_levels(_map_data, bitmap, layer, level, width, height, count, square is not None)
    if settings.get("glow_red"):
        levels = [(w, h, red_replicated(texels)) for w, h, texels in levels]
    if settings.get("tint"):
        top = levels[0][2]
        mean_luminance = sum(map(luminance, top)) / max(len(top), 1)
        levels = [(w, h, tinted(texels, settings["tint"], mean_luminance)) for w, h, texels in levels]
    if settings.get("opaque") or settings.get("refine") or settings.get("fit"):
        # (phase TQ: never more bytes than today's encoding, whose codebook's
        # entries are the cap; today's own result where it is still smaller)
        today = _encode(levels, settings, bitmap, name, width, height, mipmapped)
        entries = pvr.CODEBOOK_ENTRIES - today["skip"] if today["word"] & pvr.WORD_VQ else pvr.CODEBOOK_ENTRIES
        if settings.get("opaque"):
            levels = [(w, h, opaque(texels)) for w, h, texels in levels]
        result = _encode(levels, settings, bitmap, name, width, height, mipmapped, entries,
                         bool(settings.get("refine")), bool(settings.get("fit")))
        # (the refit alone, at the same format, kept only where it measures better: Carousel's sky lost 0.4 dB)
        if len(result["data"]) > len(today["data"]) or \
                (not settings.get("opaque") and result["psnr"] < today["psnr"]):
            result = today
    else:
        result = _encode(levels, settings, bitmap, name, width, height, mipmapped)
    use_alpha, alpha = result.pop("use_alpha"), result.pop("alpha")
    flags = (FLAG_LINEAR if bitmap.linear else 0) | (FLAG_ALPHA if use_alpha else 0) | \
        (FLAG_ALPHA_BINARY if alpha == "binary" else 0) | (FLAG_REDUCED if level > 0 else 0) | \
        (FLAG_RESAMPLED if bitmap.level_size(level)[:2] != (width, height) else 0) | \
        (FLAG_VQ if result["word"] & pvr.WORD_VQ else 0) | (FLAG_MIPMAPPED if mipmapped else 0) | level << FLAG_LEVEL_SHIFT
    result.update(width=width, height=height, levels=count, flags=flags, xbox_level=level)
    return result


def _encode(levels, settings, bitmap, name, width, height, mipmapped, entries=pvr.CODEBOOK_ENTRIES,
            refine=False, fit=False) -> dict:
    """the texture's word, data and measures: 16-bit, or VQ where it keeps the floor (convert_one)"""
    vq_allowed = settings["class"][3]
    alpha = images.alpha_kind([t for _, _, texels in levels[:1] for t in texels])
    fmt = {"opaque": pvr.RGB565, "binary": pvr.ARGB1555, "alpha": pvr.ARGB4444}[alpha]
    use_alpha = alpha != "opaque"

    # (the texels encoded: dithered, or the reference's, which the PSNRs are
    # measured against either way)
    encoded = levels
    dithered = (fmt == pvr.ARGB4444 and settings["dither"] and bitmap.format_name in DITHER_XBOX_FORMATS and
                name in DITHER_CLASSES and width * height <= DITHER_MAXIMUM_TEXELS)
    if dithered:
        encoded = [(w, h, images.dither_4444(w, h, texels)) for w, h, texels in levels]
    elif fmt == pvr.ARGB4444 and settings.get("ordered"):
        encoded = [(w, h, ordered_4444(w, texels, settings["ordered"])) for w, h, texels in levels]

    plain = pvr.encode_plain(encoded, fmt)
    result = {"word": pvr.texture_word(fmt, False, mipmapped), "data": plain, "skip": 0,
              "psnr": _psnr(plain, pvr.texture_word(fmt, False, mipmapped), width, height, 0, levels[0][2], use_alpha),
              "plain_bytes": len(plain), "dithered": dithered}

    atlas = settings.get("atlas")
    if vq_allowed and settings["vq"] and (fmt != pvr.ARGB4444 or settings["vq_alpha"]) and \
            atlas != lightmap_atlas.MARKER_PLAIN:
        blocks = [pvr.vq_blocks(w, h, texels) for w, h, texels in encoded]
        index_bytes = sum(len(b) for b in blocks)
        distinct = len(set(block for level_blocks in blocks for block in level_blocks))
        if index_bytes + pvr.CODEBOOK_ENTRY_BYTES * min(distinct, 256) <= VQ_MAXIMUM_SIZE_RATIO * len(plain):
            flat = [block for level_blocks in blocks for block in level_blocks]
            repeats = None
            if settings.get("weight"):
                # (phase CTL: a region's blocks weighted in the fit: ctl_pad.WEIGHT_REGION)
                x0, y0, x1, y1, more = settings["weight"]
                order = pvr.twiddle_order(levels[0][0], levels[0][1])
                repeats = {}
                for k, block in enumerate(blocks[0]):
                    first = order[4 * k]
                    if x0 <= first % levels[0][0] < x1 and y0 <= first // levels[0][0] < y1:
                        repeats[block] = repeats.get(block, 0) + more
            codebook, indices = vq.quantize_fit(flat, fmt, entries) if fit else \
                vq.quantize(flat, fmt, entries, repeats=repeats, **(vq.REFINE if refine else {}))
            level_indices, at = [], 0
            for level_blocks in blocks:
                level_indices.append(indices[at:at + len(level_blocks)])
                at += len(level_blocks)
            data, skip = pvr.encode_vq(codebook, level_indices, fmt)
            word = pvr.texture_word(fmt, True, mipmapped)
            quality = _psnr(data, word, width, height, skip, levels[0][2], use_alpha)
            result["vq_psnr"] = quality
            if (quality >= settings["vq_min_psnr"] and len(data) <= VQ_MAXIMUM_SIZE_RATIO * len(plain)) or \
                    atlas == lightmap_atlas.MARKER_VQ:
                result.update(word=word, data=data, skip=skip, psnr=quality)
    result.update(use_alpha=use_alpha, alpha=alpha)
    return result


def convert_plasma(bitmap, cap: int) -> dict:
    """the plasma texture of a self-illumination map: PAL8, one level"""
    level, width, height = texture_size(bitmap, cap)
    (_, _, texels), = reference_levels(_map_data, bitmap, 0, level, width, height, 1)
    data = bytes(pvr.twiddle(width, height, plasma_indices(texels)))
    flags = (FLAG_LINEAR if bitmap.linear else 0) | (FLAG_REDUCED if level > 0 else 0) | \
        (FLAG_RESAMPLED if bitmap.level_size(level)[:2] != (width, height) else 0) | level << FLAG_LEVEL_SHIFT
    return {"word": pvr.texture_word(pvr.PAL8, False, False), "data": data, "skip": 0, "psnr": 0.0,
            "plain_bytes": len(data), "dithered": False, "width": width, "height": height, "levels": 1,
            "flags": flags, "xbox_level": level}


def _psnr(data, word, width, height, skip, reference, use_alpha) -> float:
    base = pvr.decode(data, word, width, height, skip)[0][2]
    return images.psnr(base, reference, use_alpha)


# ---------- the plug-in

@register
class Bitmaps(Plugin):
    name = "bitmaps"
    section_id = b"BITM"
    version = 1
    order = 10

    @classmethod
    def add_arguments(cls, parser) -> None:
        group = parser.add_argument_group("bitmaps")
        group.add_argument("--cap", action="append", default=[], metavar="CLASS=SIZE",
                           help="a class's size cap: at most SIZE*SIZE texels "
                                f"({', '.join(f'{n} {c}' for n, c, _, _ in CLASSES)})")
        group.add_argument("--no-vq", action="store_true", help="16-bit textures only")
        group.add_argument("--keep-fp-xbox-maps", action="store_true",
                           help="BISECTING (phase WM, W3; the project plan D148): convert the Xbox's own bitmaps of a redesign's "
                                "base-map tag that nothing draws (fp_redesign.unused_xbox_bitmaps), which are left out "
                                "of the container by default")
        group.add_argument("--square-mipmaps", choices=("off", "ui", "all"), default="ui",
                           help="an elongated surface texture with the Xbox's mipmaps (two to one or longer, its shorter "
                                "side 32 or more) made square at about its texel count, so the PVR mipmaps it "
                                "(square_size): on the menu's map (ui, the default since 2026-11-16, the project plan D181: its "
                                "six ring and sky textures, 295 KB less video memory), on every map (all: about +400 KB "
                                "a multiplayer map, not yet measured on the console), or off")
        group.add_argument("--sky-unsquared", choices=("on", "off"), default="on",
                           help="phase MF6 (the project plan D197, on by default since 2026-11-20): a sky's bitmaps are left out "
                                "of --square-mipmaps: kept at their own shape without mipmaps (a sky's texture is never "
                                "drawn small: the menu's galaxy, 1024x256 on the Xbox, was squared to 512x512, half its "
                                "texels along it); off squares them as D181 did")
        group.add_argument("--fp-1view-plain", action="store_true",
                           help="phase FPR7R: a redesigned first person's atlas drawn at 1 view only kept 16-bit, not VQ "
                                "(the VQ codebook's 256 entries for the whole atlas crushed the dark guns' colours; "
                                "an internal note)")
        group.add_argument("--no-dither", action="store_true",
                           help="round ARGB4444 textures' channels, never dither them (DITHER_XBOX_FORMATS)")
        group.add_argument("--vq-alpha", action=argparse.BooleanOptionalAction, default=True,
                           help="try VQ for textures with alpha (ARGB4444) too (default on)")
        group.add_argument("--vq-min-psnr", type=float, default=VQ_MINIMUM_PSNR,
                           help="the least PSNR (dB) a VQ texture may have against its source (default %(default)s)")
        group.add_argument("--vq-min-psnr-class", action="append", default=[], metavar="CLASS=DB",
                           help="a class's own VQ floor, over --vq-min-psnr")
        group.add_argument("--masks-cap", type=int, metavar="SIZE",
                           help="cap the bitmaps only the maps the native paths don't draw reference (MASK_ROLES) "
                                "to SIZE*SIZE texels (default off)")
        group.add_argument("--masks-vq-min-psnr", type=float, metavar="DB",
                           help="those masks' VQ floor (default --vq-min-psnr)")
        group.add_argument("--self-illumination-red", action=argparse.BooleanOptionalAction, default=True,
                           help="an environment shader's self-illumination map with its red in green and blue too "
                                "(the Xbox's primary mask; default on since 2026-11-04, the project plan D47)")
        group.add_argument("--self-illumination-plasma", action=argparse.BooleanOptionalAction, default=True,
                           help="a self-illumination map whose shader has a plasma: a PAL8 texture of its alpha and "
                                "blue (the plasma's phase and mask) beside it, at layer 0x80 (default on since "
                                "2026-11-04, the project plan D47)")
        group.add_argument("--base-maps-opaque", action=argparse.BooleanOptionalAction, default=None,
                           help="phase TQ: a bitmap only environment shaders' base maps reference "
                                "(colour_only_tags) converted without its alpha, which nothing on the console "
                                "draws: RGB565 (5-6-5 bits) where it was ARGB4444 (4-4-4), at the same bytes "
                                "(default on for a multiplayer map since 2026-11-16, the project plan D179; else off)")
        group.add_argument("--vq-refine", choices=("off", "sky", "structure", "all"), default=None,
                           help="phase TQ: VQ with vq.REFINE_PASSES of Lloyd's passes and vq.REFINE_REFITS refits "
                                "after the 16-bit rounding, never with more codebook entries (so never more bytes) "
                                "than today's: for the baked sky (cached beside the bake, once), the sky and the "
                                "structure's base maps (colour_only_tags), or every texture (a conversion several "
                                "times slower); default structure for a multiplayer map since 2026-11-16 (the project plan "
                                "D179), else off")
        group.add_argument("--vq-fit", choices=("off", "structure", "all"), default="off",
                           help="phase VQF, a measure and a switch kept off (the user: the baked skies only): "
                                "vq.quantize_fit's k-means++ fit (numpy) at today's codebook size, never more bytes, "
                                "for the structure's base maps (colour_only_tags) or every texture; it replaces "
                                "--vq-refine's fit where on. an internal note has the measure")
        group.add_argument("--campaign", action="store_true",
                           help=f"the campaign's policy: VQ floor {CAMPAIGN_VQ_MIN_PSNR:g} dB (interface 30), masks "
                                f"capped to {CAMPAIGN_MASKS_CAP} and VQ, bump maps capped to 64")
        group.add_argument("--jobs", type=int, default=os.cpu_count() or 1, help="worker processes")
        group.add_argument("--sky-panorama-width", type=int, default=1024, choices=(0, 1024, 2048),
                           help="phase N65: the baked sky's texture width, from sky_bake.py's bakes (maps/sky/); "
                                "0 for none (default %(default)s: the user's pick of 2026-11-02, 2048 by this switch)")
        group.add_argument("--sky-disc-opaque", action=argparse.BooleanOptionalAction, default=False,
                           help="phase MPB (off; with trim's --trim-sky-disc-edge): a sky bitmap whose alpha is one "
                                "filled disc (the menu's planet and moon, sky_disc.py) converted opaque, RGB565, in "
                                "place of ARGB4444: the 4-bit colour bands its dark side, 565's 5-6-5 bits do not as much")
        group.add_argument("--sky-dither-4444", choices=("off", "ordered"), default="off",
                           help="phase MPB (off): the ARGB4444 bitmaps a sky draws (the menu's planet and moon) get a 4 x 4 "
                                "ordered dither on their colour before the 4-bit rounding, as --sky-vq-fit fit-dither's "
                                "(sky_panorama.BAYER4), at the 4-bit step (17 levels)")
        group.add_argument("--sky-vq-fit", choices=("fit", "fit-dither", "fit-dither-strong", "legacy"), default="legacy",
                           help="phase VQF: the baked skies' VQ encoding: 'fit', vq.quantize_fit's k-means++ fit at the "
                                "same entry count (+4 to +5 dB on the gradient skies; cached beside each bake by "
                                "sky_vq_fit.py, since it needs numpy), or 'legacy', TQ's encoding (the "
                                "--vq-refine sky one), the default until the next base disc, whose convert arguments turn "
                                "'fit' on (an internal note; the project plan D195); 'fit-dither' is 'fit' with a "
                                "light 4 x 4 ordered dither on the bake before the VQ (SQ's option B, built for the user's "
                                "pick: finer gradients, the same bytes; off), 'fit-dither-strong' the same at twice the amplitude (+-2.8 levels)")
        group.add_argument("--sky-half", action="store_true",
                           help="phase VQF's D, built and off: the baked skies as 1024 x 256 (each ring band's rows "
                                "rescaled, sky_dome.HALF_ROWS), 65 KB of video memory a map less, at about the "
                                "same look (Boarding Action 2 dB softer); the console's dome takes the half's v "
                                "values from the record's height. Kept ready for a memory need")
        group.add_argument("--trim-sky-ring-strip", "--sky-ring-strip", action="store_true", dest="sky_ring_strip",
                           help="phase SRB (the project plan D203), built and off: a baked sky whose model has a ring the game "
                                "draws (the afternoon sky, Sidewinder's) has the ring taken out of its bake and drawn "
                                "as a record of its own, a strip of about 48 vertices over the dome with its own "
                                "256 x 256 ARGB4444 VQ texture (maps/sky/ring/, made once by sky_ring_strip.py). Read "
                                "in the convert step, so it belongs in CONVERT_ARGS (named trim for what it takes out "
                                "of the bake); the game's --sky-ring-strip draws it, and without it the ring is not "
                                "drawn at all")
        group.add_argument("--water-ripple", action=argparse.BooleanOptionalAction, default=False,
                           help="phase WPB's W3 (the project plan D201; off: the next base disc turns it on): each water shader "
                                "with a reflection and ripples gets its ripple tile baked (the reflection cube off the "
                                "ripples' bump at rest, 128 x 128 RGB565 VQ, about 6 KB), a record keyed to the "
                                "shader's tag (water_ripple.py), which the game's --water-ripple draws twice, drifting")
        group.add_argument("--plasma-pattern", action=argparse.BooleanOptionalAction, default=True,
                           help="phase SF (ON BY DEFAULT since 2026-12-12; --no-plasma-pattern leaves it out): each plasma shader (the shield's "
                                "flare) with two a8y8 3D noise maps gets its lacework tile baked (the Xbox's "
                                "two-noise compare over one periodic cell, 64 x 64 RGB565, 8 KB), a record keyed to "
                                "the shader's tag (plasma_pattern.py), which the game's --plasma-pattern draws "
                                "scrolled over the model, in the shield's colours, in place of the flat colour")
        group.add_argument("--sky-cloud-deck", action=argparse.BooleanOptionalAction, default=False,
                           help="phase CLB (the project plan D204; off: the next base disc turns it on): a baked sky whose "
                                "model has a sliding cloud layer (the afternoon sky's five maps) is baked without it "
                                "(sky_bake.py --clouds, <model>-still-<width>.png), its cloud deck, 29 vertices and the "
                                "mask and clouds textures' parameters, kept as a record (sky_deck.py) which the game's "
                                "--sky-cloud-deck draws over the dome, the clouds moving; the mask and clouds bitmaps "
                                "are loaded at the map's start (not left out as the dome's other sky bitmaps are)")
        group.add_argument("--live-header", action=argparse.BooleanOptionalAction, default=False,
                           help="phase LUI (the project plan D239; off: the next base disc's CONVERT_ARGS_ui turns it on): "
                                "ui.map gets Dreamcast Live's title, DREAMCAST LIVE, as one header picture composed from "
                                "its own header pictures (live_header.py), a record keyed to SYSTEM LINK GAMES' header "
                                "tag, bitmap_index 1, which the one program draws whole in place of its run-time slices; "
                                "a map without the four header pictures is unchanged")
        group.add_argument("--ctl-pad-frames", action=argparse.BooleanOptionalAction, default=False,
                           help="phase CTL (off; ui.map's recipe turns it on, the project plan D-next (CTL)): the Controller Setup "
                                "screen's two pictures of the standard Dreamcast pad (ctl_pad.py), records 9 and 10 of "
                                "config_controller, from dreamcast/assets/menu_art/ (or --dc-menu-art-dir); a map "
                                "without that tag is unchanged")
        group.add_argument("--dc-menu-art", action=argparse.BooleanOptionalAction, default=False,
                           help="phase DCA (off; the next base disc's CONVERT_ARGS_ui turns it on, D248): ui.map's console box, controller icons and "
                                "A/B/X/Y button glyphs replaced in place by the port's own Dreamcast-like art "
                                "(dreamcast/assets/menu_art/, a PNG a frame, the bitmap's own size; menu_art.py); a frame "
                                "without its PNG, and every other map, unchanged")
        group.add_argument("--dc-menu-art-dir", metavar="DIR", default=None,
                           help="phase DCA: --dc-menu-art's PNGs from DIR instead of dreamcast/assets/menu_art/ (a take "
                                "for a picture sheet; convert_cache.py keys the map by DIR's files)")
        group.add_argument("--sky-panorama-clouds", action="store_true",
                           help="phase N65: the bakes without the sky's moving layers (sky_bake.py --clouds), for "
                                "build.py --sky-panorama-clouds, which draws them over the dome")

    def convert(self, xmap, options) -> Result:
        classes = [list(entry) for entry in CLASSES]
        vq_min_psnr = options.vq_min_psnr
        class_floors = {}
        masks_cap, masks_floor = options.masks_cap, options.masks_vq_min_psnr
        caps = tiers.caps(getattr(options, "tier", "xbox")) + list(options.cap)
        if options.campaign:
            if vq_min_psnr == VQ_MINIMUM_PSNR:
                vq_min_psnr = CAMPAIGN_VQ_MIN_PSNR
            class_floors.update(CAMPAIGN_CLASS_VQ_MIN_PSNR)
            caps = [f"{name}={size}" for name, size in CAMPAIGN_CAPS.items()] + caps
            masks_cap = CAMPAIGN_MASKS_CAP if masks_cap is None else masks_cap
            masks_floor = CAMPAIGN_MASKS_VQ_MIN_PSNR if masks_floor is None else masks_floor
        if not options.campaign and getattr(xmap, "map_type", None) == MAP_TYPE_MULTIPLAYER:
            class_floors.update(MULTIPLAYER_CLASS_VQ_MIN_PSNR)
        for setting in caps:
            name, _, size = setting.partition("=")
            if name not in CLASS_INDEX or not size.isdigit():
                raise SystemExit(f"--cap {setting}: CLASS=SIZE, CLASS one of {', '.join(CLASS_INDEX)}")
            classes[CLASS_INDEX[name]][1] = int(size)
        for setting in options.vq_min_psnr_class:
            name, _, value = setting.partition("=")
            try:
                class_floors[name] = float(value)
            except ValueError:
                name = None
            if name not in CLASS_INDEX:
                raise SystemExit(f"--vq-min-psnr-class {setting}: CLASS=DB, CLASS one of {', '.join(CLASS_INDEX)}")
        masks = mask_tags(xmap) if masks_cap or masks_floor is not None else set()
        tints = reflection_bake.base_tints(xmap)
        glows = glow_tags(xmap) if options.self_illumination_red else set()
        # (phase TQ: on by default for a multiplayer map, the project plan D179)
        shipping = not options.campaign and getattr(xmap, "map_type", None) == MAP_TYPE_MULTIPLAYER
        base_maps_opaque = shipping if options.base_maps_opaque is None else options.base_maps_opaque
        vq_refine = options.vq_refine or ("structure" if shipping else "off")
        vq_fit = options.vq_fit
        structure_maps = colour_only_tags(xmap) if base_maps_opaque or vq_refine == "structure" or vq_fit == "structure" \
            else set()
        colour_only = structure_maps if base_maps_opaque else set()
        plasmas = plasma_tags(xmap) if options.self_illumination_plasma else set()
        # (phase MF6, D197: a sky's bitmaps kept at their own shape where elongated ones are squared)
        squaring = options.square_mipmaps == "all" or (options.square_mipmaps == "ui" and
                                                         getattr(xmap, "map_type", None) == MAP_TYPE_MENU)
        sky_bitmaps = sky_bitmap_tags(xmap) if squaring and options.sky_unsquared == "on" else set()
        # (phase MPB: the sky's disc bitmaps drawn opaque, and the sky's 4-bit bitmaps ordered-dithered; both off)
        sky_discs = sky_disc.find(xmap)[0] if options.sky_disc_opaque and xmap.map_type == MAP_TYPE_MENU else {}
        sky_dithered = sky_bitmap_tags(xmap) if options.sky_dither_4444 == "ordered" and \
            xmap.map_type == MAP_TYPE_MENU else set()

        # (phase CLB: the skies with a cloud deck, by model tag index)
        decks = sky_panorama.deck_models(xmap, options.sky_panorama_width) if options.sky_cloud_deck else {}
        sky_only = sky_panorama.owned_bitmap_tags(xmap, options.sky_panorama_width, options.sky_panorama_clouds, decks)
        fp_views = fp_redesign.markers(xmap)
        # (phase WM, W3: the Xbox's own bitmaps under a redesign's atlases that nothing draws, left out)
        unused = set() if options.keep_fp_xbox_maps else fp_redesign.unused_xbox_bitmaps(xmap)
        left_out = []

        bitmaps = bitmaps_of(xmap)
        art = menu_art.frames(bitmaps, options.dc_menu_art_dir) if getattr(options, "dc_menu_art", False) else {}
        # (phase N70's lightmap atlases: VQ or 16-bit as the packing chose, at their own size)
        atlases = lightmap_atlas.markers(xmap)
        jobs, problems, keys = [], [], {}
        for bitmap in bitmaps:
            problem = bitmap.problem(len(xmap.data))
            if problem:
                problems.append(f"{bitmap.tag_name}[{bitmap.bitmap_index}]: {problem}")
                continue
            if (bitmap.tag_index, bitmap.bitmap_index) in unused:
                left_out.append(f"{bitmap.tag_name}[{bitmap.bitmap_index}]")
                continue
            kind = classify(bitmap)
            layers = bitmap.layers
            pixels = xmap.data[bitmap.pixels_offset:bitmap.pixels_offset + bitmap.total_bytes()]
            settings_class = tuple(classes[kind])
            floor = class_floors.get(settings_class[0], vq_min_psnr)
            if bitmap.tag_name.lower().startswith(HUD_PREFIX) and HUD_VQ_EXEMPT not in bitmap.tag_name.lower():
                floor = max(floor, HUD_VQ_MIN_PSNR)
            atlas = atlases.get((bitmap.tag_index, bitmap.bitmap_index))
            if atlas:
                settings_class = (settings_class[0], max(settings_class[1], bitmap.width, bitmap.height)) + \
                    settings_class[2:]
            mask = bitmap.tag_index in masks
            if mask:
                if masks_cap:
                    settings_class = (settings_class[0], min(settings_class[1], masks_cap)) + settings_class[2:]
                if masks_floor is not None:
                    floor = masks_floor
            for layer in range(layers):
                settings = {"class": settings_class, "vq": not options.no_vq,
                            "vq_alpha": options.vq_alpha, "vq_min_psnr": floor,
                            "dither": not options.no_dither,
                            "square": (options.square_mipmaps == "all" or
                                       (options.square_mipmaps == "ui" and xmap.map_type == MAP_TYPE_MENU)) and
                            bitmap.tag_index not in sky_bitmaps}
                if atlas:
                    settings["atlas"] = atlas
                elif options.fp_1view_plain and fp_views.get((bitmap.tag_index, bitmap.bitmap_index)) == \
                        fp_redesign.VIEWS["1"]:
                    settings["atlas"] = lightmap_atlas.MARKER_PLAIN
                if (bitmap.tag_index, bitmap.bitmap_index) in art and layer == 0:
                    settings["art"] = art[(bitmap.tag_index, bitmap.bitmap_index)]
                if bitmap.tag_index in tints:
                    settings["tint"] = tints[bitmap.tag_index]
                if bitmap.tag_index in glows:
                    settings["glow_red"] = True
                if bitmap.tag_index in colour_only or bitmap.tag_index in sky_discs:
                    settings["opaque"] = True
                if bitmap.tag_index in sky_dithered:
                    settings["ordered"] = ORDERED_AMPLITUDE
                if vq_refine == "all" or (vq_refine == "structure" and bitmap.tag_index in structure_maps):
                    settings["refine"] = True
                if vq_fit == "all" or (vq_fit == "structure" and bitmap.tag_index in structure_maps):
                    settings["fit"] = True
                # identical pixels, described alike, are converted once
                key = hashlib.sha1(pixels + repr((bitmap.width, bitmap.height, bitmap.depth, bitmap.type,
                                                  bitmap.format, bitmap.flags, bitmap.mipmap_count, layer,
                                                  settings)).encode()).digest()
                jobs.append({"bitmap": bitmap, "layer": layer, "class": kind, "key": key, "settings": settings,
                             "mask": mask})
                keys.setdefault(key, len(keys))
            # (the plasma's texture: its first bitmap's, at most 256 a side)
            if bitmap.tag_index in plasmas and bitmap.bitmap_index == 0 and layers == 1:
                settings = {"class": (settings_class[0], min(settings_class[1], 256), False, False), "plasma": True}
                key = hashlib.sha1(pixels + repr(("plasma", bitmap.width, bitmap.height, bitmap.format,
                                                  settings)).encode()).digest()
                jobs.append({"bitmap": bitmap, "layer": PLASMA_LAYER, "class": kind, "key": key,
                             "settings": settings, "mask": False})

        unique_jobs = {}
        for job in jobs:
            unique_jobs.setdefault(job["key"], job)
        results = {}
        work = list(unique_jobs.values())
        # largest first, so the long ones start early
        work.sort(key=lambda job: -job["bitmap"].width * job["bitmap"].height)
        if options.jobs > 1 and len(work) > 1:
            with ProcessPoolExecutor(options.jobs, initializer=_load_map, initargs=(str(options.source),)) as pool:
                for job, result in zip(work, pool.map(convert_one, work, chunksize=1)):
                    results[job["key"]] = result
        else:
            _load_map(str(options.source))
            for job in work:
                results[job["key"]] = convert_one(job)

        # the data, each distinct texture once, 32-byte aligned
        data, placed = bytearray(), {}
        records, report = [], []
        for job in jobs:
            bitmap, result = job["bitmap"], results[job["key"]]
            digest = hashlib.sha1(result["data"] + struct.pack("<IHHB", result["word"], result["width"],
                                                               result["height"], result["skip"])).digest()
            shared = digest in placed
            if not shared:
                placed[digest] = len(data)
                data += pad(result["data"])
            flags = result["flags"] | (FLAG_SHARED if shared else 0) | (FLAG_SKY_ONLY if bitmap.tag_index in sky_only else 0)
            flags |= fp_views.get((bitmap.tag_index, bitmap.bitmap_index), 0) << FLAG_FP_VIEWS_SHIFT
            records.append(RECORD.pack(bitmap.tag_index, bitmap.tag_datum >> 16 & 0xFFFF, bitmap.bitmap_index,
                                       job["layer"], job["class"], result["word"], result["width"], result["height"],
                                       placed[digest], len(result["data"]), bitmap.width, bitmap.height,
                                       result["levels"], result["skip"], flags))
            report.append({
                "tag": bitmap.tag_name, "tag_index": bitmap.tag_index, "bitmap": bitmap.bitmap_index,
                "layer": job["layer"], "class": CLASSES[job["class"]][0], "xbox_format": bitmap.format_name,
                "xbox_size": [bitmap.width, bitmap.height, bitmap.depth], "xbox_level": result["xbox_level"],
                "pvr_format": pvr.FORMAT_NAMES[pvr.word_format(result["word"])], "vq": bool(flags & FLAG_VQ),
                "mipmapped": bool(flags & FLAG_MIPMAPPED), "size": [result["width"], result["height"]],
                "bytes": len(result["data"]), "plain_bytes": result["plain_bytes"], "shared": shared,
                "entries": pvr.CODEBOOK_ENTRIES - result["skip"] if flags & FLAG_VQ else 0,
                "psnr": round(result["psnr"], 2), "vq_psnr": round(result.get("vq_psnr", 0.0), 2),
                "dithered": result["dithered"], "mask": job["mask"],
                "tint": job["settings"].get("tint"),
            })
        # (phase N65: the baked skies, keyed to their models' tags: sky_panorama.py)
        for index, salt, layer, word, texture, skip, quality, source_width, name, sky_height in \
                sky_panorama.records(xmap, options.sky_panorama_width, options.sky_panorama_clouds,
                                     vq_refine != "off", options.sky_vq_fit in ("fit", "fit-dither", "fit-dither-strong"), options.sky_half,
                                     {"fit-dither": sky_panorama.DITHER_AMPLITUDE,
                                      "fit-dither-strong": sky_panorama.DITHER_STRONG}.get(options.sky_vq_fit, 0.0),
                                     options.sky_ring_strip, decks):
            placed[hashlib.sha1(texture).digest() + bytes([layer])] = len(data)
            records.append(RECORD.pack(index, salt, 0, layer, CLASS_INDEX["sky"], word, sky_panorama.HALF_WIDTH,
                                       sky_height, len(data), len(texture), source_width,
                                       sky_height, 1, skip, FLAG_VQ))
            data += pad(texture)
            report.append({"tag": name, "tag_index": index, "bitmap": 0, "layer": layer, "class": "sky",
                           "xbox_format": "", "xbox_size": [source_width, sky_panorama.HEIGHT, 1], "xbox_level": 0,
                           "pvr_format": "RGB565", "vq": True, "mipmapped": False,
                           "size": [sky_panorama.HALF_WIDTH, sky_height], "bytes": len(texture),
                           "plain_bytes": sky_panorama.HALF_WIDTH * sky_height * 2, "shared": False,
                           "psnr": round(quality, 2), "vq_psnr": round(quality, 2), "dithered": False,
                           "mask": False, "tint": None})
        # (phase CLB: each cloud deck, keyed to its sky model's tag: bitmap_index 2, a placeholder 8 x 8 texture the
        # preload skips (SKY_ONLY) and the deck's block, which the game reads from the file; sky_deck.py)
        for index, salt, deck_block, name in sky_panorama.deck_records(xmap, decks):
            word = pvr.texture_word(pvr.ARGB4444, False, False)
            texture = bytes(sky_deck.PLACEHOLDER_SIZE * sky_deck.PLACEHOLDER_SIZE * 2) + deck_block
            placed[hashlib.sha1(texture).digest() + b"deck"] = len(data)
            records.append(RECORD.pack(index, salt, sky_deck.DECK_BITMAP_INDEX, 0, CLASS_INDEX["sky"], word,
                                       sky_deck.PLACEHOLDER_SIZE, sky_deck.PLACEHOLDER_SIZE, len(data), len(texture),
                                       sky_deck.PLACEHOLDER_SIZE, sky_deck.PLACEHOLDER_SIZE, 1, 0, FLAG_SKY_ONLY))
            data += pad(texture)
            report.append({"tag": name, "tag_index": index, "bitmap": sky_deck.DECK_BITMAP_INDEX, "layer": 0,
                           "class": "sky", "xbox_format": "", "xbox_size": [1, 1, 1], "xbox_level": 0,
                           "pvr_format": "ARGB4444", "vq": False, "mipmapped": False,
                           "size": [sky_deck.PLACEHOLDER_SIZE, sky_deck.PLACEHOLDER_SIZE], "bytes": len(texture),
                           "plain_bytes": len(texture), "shared": False, "psnr": 99.0, "vq_psnr": 99.0,
                           "dithered": False, "mask": False, "tint": None})
        # (phase SRB: each ring strip, beside its dome's records: bitmap_index 1, data = the texture then the geometry)
        if options.sky_ring_strip:
            for index, salt, word, texture, skip, quality, name in sky_panorama.strip_records(
                    xmap, options.sky_panorama_width):
                size = sky_ring.STRIP_SIZE
                placed[hashlib.sha1(texture).digest() + b"strip"] = len(data)
                records.append(RECORD.pack(index, salt, sky_ring.STRIP_BITMAP_INDEX, 0, CLASS_INDEX["sky"], word, size,
                                           size, len(data), len(texture), size, size, 1, skip,
                                           FLAG_VQ | FLAG_ALPHA))
                data += pad(texture)
                report.append({"tag": name, "tag_index": index, "bitmap": sky_ring.STRIP_BITMAP_INDEX, "layer": 0,
                               "class": "sky", "xbox_format": "dxt3", "xbox_size": [512, 512, 1], "xbox_level": 0,
                               "pvr_format": "ARGB4444", "vq": True, "mipmapped": False, "size": [size, size],
                               "bytes": len(texture), "plain_bytes": size * size * 2, "shared": False,
                               "psnr": round(quality, 2), "vq_psnr": round(quality, 2), "dithered": False,
                               "mask": False, "tint": None})
        # (phase WPB's W3: the water shaders' ripple tiles, keyed to the shaders' tags: water_ripple.py)
        if getattr(options, "water_ripple", False):
            for index, salt, word, texture, skip, quality, name in water_ripple.records(xmap):
                placed[hashlib.sha1(texture).digest() + b"ripple"] = len(data)
                records.append(RECORD.pack(index, salt, 0, 0, CLASS_INDEX["ripple"], word, water_ripple.SIZE,
                                           water_ripple.SIZE, len(data), len(texture), water_ripple.SIZE,
                                           water_ripple.SIZE, 1, skip, FLAG_VQ))
                data += pad(texture)
                report.append({"tag": name, "tag_index": index, "bitmap": 0, "layer": 0, "class": "ripple",
                               "xbox_format": "", "xbox_size": [water_ripple.SIZE, water_ripple.SIZE, 1],
                               "xbox_level": 0, "pvr_format": "RGB565", "vq": True, "mipmapped": False,
                               "size": [water_ripple.SIZE, water_ripple.SIZE], "bytes": len(texture),
                               "plain_bytes": water_ripple.SIZE * water_ripple.SIZE * 2, "shared": False,
                               "psnr": round(quality, 2), "vq_psnr": round(quality, 2), "dithered": False,
                               "mask": False, "tint": None})
        # (phase SF: the plasma shaders' lacework tiles, keyed to the shaders' tags: plasma_pattern.py)
        if getattr(options, "plasma_pattern", False):
            for index, salt, word, texture, skip, quality, name in plasma_pattern.records(xmap):
                placed[hashlib.sha1(texture).digest() + b"plasma"] = len(data)
                records.append(RECORD.pack(index, salt, 0, 0, CLASS_INDEX["plasma"], word, plasma_pattern.SIZE,
                                           plasma_pattern.SIZE, len(data), len(texture), plasma_pattern.SIZE,
                                           plasma_pattern.SIZE, 1, skip, 0))
                data += pad(texture)
                report.append({"tag": name, "tag_index": index, "bitmap": 0, "layer": 0, "class": "plasma",
                               "xbox_format": "", "xbox_size": [plasma_pattern.SIZE, plasma_pattern.SIZE, 1],
                               "xbox_level": 0, "pvr_format": "RGB565", "vq": False, "mipmapped": False,
                               "size": [plasma_pattern.SIZE, plasma_pattern.SIZE], "bytes": len(texture),
                               "plain_bytes": plasma_pattern.SIZE * plasma_pattern.SIZE * 2, "shared": False,
                               "psnr": round(quality, 2), "vq_psnr": round(quality, 2), "dithered": False,
                               "mask": False, "tint": None})
        # (phase LUI: Dreamcast Live's title as one header picture, keyed to SYSTEM LINK GAMES' header tag, bitmap_index
        # 1: live_header.py; an interface texture as the header pictures are, 16-bit or VQ by their floor)
        made = live_header.texels(xmap) if getattr(options, "live_header", False) else None
        if made:
            source, width, height, texels = made
            settings = {"class": tuple(classes[CLASS_INDEX["interface"]]), "vq": not options.no_vq,
                        "vq_alpha": options.vq_alpha, "dither": False,
                        "vq_min_psnr": class_floors.get("interface", vq_min_psnr)}
            result = _encode([(width, height, texels)], settings, types.SimpleNamespace(format_name=""), "interface",
                             width, height, False)
            flags = (FLAG_ALPHA if result["use_alpha"] else 0) | \
                (FLAG_ALPHA_BINARY if result["alpha"] == "binary" else 0) | \
                (FLAG_VQ if result["word"] & pvr.WORD_VQ else 0)
            placed[hashlib.sha1(result["data"]).digest() + b"live"] = len(data)
            records.append(RECORD.pack(source.tag_index, source.tag_datum >> 16 & 0xFFFF, live_header.BITMAP_INDEX, 0,
                                       CLASS_INDEX["interface"], result["word"], width, height, len(data),
                                       len(result["data"]), width, height, 1, result["skip"], flags))
            data += pad(result["data"])
            report.append({"tag": source.tag_name, "tag_index": source.tag_index, "bitmap": live_header.BITMAP_INDEX,
                           "layer": 0, "class": "interface", "xbox_format": "", "xbox_size": [width, height, 1],
                           "xbox_level": 0, "pvr_format": pvr.FORMAT_NAMES[pvr.word_format(result["word"])],
                           "vq": bool(flags & FLAG_VQ), "mipmapped": False, "size": [width, height],
                           "bytes": len(result["data"]), "plain_bytes": result["plain_bytes"], "shared": False,
                           "entries": pvr.CODEBOOK_ENTRIES - result["skip"] if flags & FLAG_VQ else 0,
                           "psnr": round(result["psnr"], 2), "vq_psnr": round(result.get("vq_psnr", 0.0), 2),
                           "dithered": False, "mask": False, "tint": None})
        # (phase CTL: the standard Dreamcast pad's two pictures of the Controller Setup screen, records 9 and 10 of
        # config_controller: ctl_pad.py; interface textures as the header pictures are, the face buttons' blocks weighted)
        for source, index, width, height, texels in (ctl_pad.frames(xmap, options.dc_menu_art_dir)
                                                     if getattr(options, "ctl_pad_frames", False) else []):
            settings = {"class": tuple(classes[CLASS_INDEX["interface"]]), "vq": not options.no_vq,
                        "vq_alpha": options.vq_alpha, "dither": False,
                        "vq_min_psnr": class_floors.get("interface", vq_min_psnr),
                        "weight": ctl_pad.WEIGHT_REGION + (ctl_pad.WEIGHT,)}
            result = _encode([(width, height, texels)], settings, types.SimpleNamespace(format_name=""), "interface",
                             width, height, False)
            flags = (FLAG_ALPHA if result["use_alpha"] else 0) | \
                (FLAG_ALPHA_BINARY if result["alpha"] == "binary" else 0) | \
                (FLAG_VQ if result["word"] & pvr.WORD_VQ else 0)
            placed[hashlib.sha1(result["data"]).digest() + b"ctl%d" % index] = len(data)
            records.append(RECORD.pack(source.tag_index, source.tag_datum >> 16 & 0xFFFF, index, 0,
                                       CLASS_INDEX["interface"], result["word"], width, height, len(data),
                                       len(result["data"]), width, height, 1, result["skip"], flags))
            data += pad(result["data"])
            report.append({"tag": source.tag_name, "tag_index": source.tag_index, "bitmap": index,
                           "layer": 0, "class": "interface", "xbox_format": "", "xbox_size": [width, height, 1],
                           "xbox_level": 0, "pvr_format": pvr.FORMAT_NAMES[pvr.word_format(result["word"])],
                           "vq": bool(flags & FLAG_VQ), "mipmapped": False, "size": [width, height],
                           "bytes": len(result["data"]), "plain_bytes": result["plain_bytes"], "shared": False,
                           "entries": pvr.CODEBOOK_ENTRIES - result["skip"] if flags & FLAG_VQ else 0,
                           "psnr": round(result["psnr"], 2), "vq_psnr": round(result.get("vq_psnr", 0.0), 2),
                           "dithered": False, "mask": False, "tint": None})
        order = sorted(range(len(records)), key=lambda i: struct.unpack_from("<HxxHB", records[i]))
        records = [records[i] for i in order]
        report = [report[i] for i in order]

        xbox_bytes = sum({b.pixels_offset: b.pixels_size for b in bitmaps}.values())
        records_offset = HEADER.size
        data_offset = align(records_offset + RECORD.size * len(records))
        out = bytearray(HEADER.pack(len(records), RECORD.size, records_offset, data_offset, len(data),
                                    len(placed), xbox_bytes, 0))
        out += b"".join(records)
        out += bytes(data_offset - len(out))
        out += data
        vq_count = sum(1 for entry in report if entry["vq"])
        summary = (f"{len(records)} textures from {len(bitmaps)} bitmaps ({len(placed)} distinct, {vq_count} VQ, "
                   f"{sum(1 for e in report if e['mipmapped'])} mipmapped): Xbox {xbox_bytes} bytes, PVR {len(data)} bytes")
        if problems:
            summary += f"; {len(problems)} not converted"
        if left_out:
            summary += f"; {len(left_out)} first-person Xbox bitmaps nothing draws left out"
        return Result(pad(out), count=len(records),
                      report={"xbox_bytes": xbox_bytes, "pvr_bytes": len(data), "textures": report,
                              "problems": problems, "left_out": left_out},
                      summary=summary)

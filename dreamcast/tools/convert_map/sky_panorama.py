"""The baked sky's textures as BITM records (phase N65; FORMAT.md, BITM, "The sky panorama").

Each sky model the map draws, when sky_bake.py has baked it (maps/sky/<model>-<width>.png), becomes one or two
records keyed to the sky's model tag (not a bitmap tag: its index is no bitmap's): bitmap_index 0, layer k the k-th
1024 x 512 half of the dome's texture (convert_map/sky_dome.py), class sky, RGB565 VQ, not mipmapped. The console's
--sky-panorama draws the dome with them (dc_sky_dome.c). A sky not baked has none: the game's sky is drawn.

The VQ encoding is slow in pure Python (131,072 blocks a half), so each half's encoding is kept beside the bake
(<png>.pvr, keyed by the PNG's SHA-1). With refine (phase TQ, the bitmaps plug-in's --vq-refine sky) the encoder runs
vq.REFINE_PASSES Lloyd passes and vq.REFINE_REFITS refits after the rounding, and its encoding is kept apart
(<png>-tq.pvr): the bakes' folder is shared by every checkout.

Phase VQF (an internal note; the converter's --sky-vq-fit, "fit" from the next base disc, default "legacy" until then) encodes them with vq.quantize_fit,
a k-means++ fit at the same entry count (+4 to +5 dB on the gradient skies; the encoder's median-cut start and its
neighbour-limited passes were the posterized look). Since phase BLD (2026-12-02) the fit is the C host tool
host/vq_fit.c (no numpy); each encoding is made once per bake and kept in maps/sky/vqf/ (<png>-vqf.pvr): sky_soft.py
makes the shipping recipe's, the conversion any other it reads. "legacy" is TQ's encoding, for bisecting. The converter's
--sky-half (D, built and off) makes the texture 1024 x 256 (sky_dome.HALF_ROWS: each ring band's rows rescaled, the
dome exact), 65 KB of video memory a map less, encoded with the same fit (vqf/<png>-vqf-half.pvr); dc_sky_dome.c takes
the half's ring v values when a record's texture is 256 high."""

import hashlib
import os
import struct
from pathlib import Path

from . import images, pvr, vq
from .materials import ROOT
from . import sky_dome
from .sky_mean import reference

# (HALO_SKY_DIR: another folder of bakes, for a sheet made from a re-bake (phase VQF's 8-bit one) without touching the shared one; the
# convert cache's key does not hold it, so use it with HALO_CONVERT_CACHE=off)
SKY_DIR = Path(os.environ.get("HALO_SKY_DIR") or ROOT / "maps" / "sky")
HALF_WIDTH, HEIGHT = 1024, 512
CACHE_MAGIC = b"SKYV"
DITHER_MAGIC = b"SKD1"    # (phase VQF's fit-dither: the amplitude and pattern below are in it: change them, change this)
FIT_MAGIC = b"SKF1"       # (phase VQF's encodings: a new fit changes this, so its caches are made again)


def slug(name: str) -> str:
    import re
    return re.sub(r"[^a-z0-9]+", "_", name.lower()).strip("_")


def _read_rgb(path: Path) -> tuple:
    import sys
    sys.path.insert(0, str(ROOT / "dreamcast/tools"))
    from image_diff import read_png
    width, height, channels, rows = read_png(path)
    texels = []
    for row in rows:
        for x in range(width):
            r, g, b = row[x * channels], row[x * channels + 1], row[x * channels + 2]
            texels.append(0xFF000000 | r << 16 | g << 8 | b)
    return width, height, texels


# phase VQF's fit-dither (SQ's option B): a light 4 x 4 ordered dither on the bake before the VQ, in 8-bit levels (red and blue
# +-1.4, green +-0.7: the 565 steps are 8 / 4 / 8 levels), so a smooth gradient's texels round to the two 565 levels either side
# of it in a fine pattern, which the bilinear magnification (3-4 pixels a texel) blends, in place of one flat band to the next
BAYER4 = ((0, 8, 2, 10), (12, 4, 14, 6), (3, 11, 1, 9), (15, 7, 13, 5))
DITHER_AMPLITUDE = 3.0            # --sky-vq-fit fit-dither
DITHER_STRONG = 6.0               # --sky-vq-fit fit-dither-strong: the 565 step's 8 levels are about +-3 of it, the model's best low-pass
DITHER_SUFFIX = {DITHER_AMPLITUDE: "vqfd", DITHER_STRONG: "vqfds"}
DITHER_CHANNELS = (1.0, 0.5, 1.0)


def dithered(texels: list, width: int, amplitude: float = DITHER_AMPLITUDE) -> list:
    """the texels (raster order, `width` across) with the ordered dither added, rounded (half to even) and clipped to 8
    bits; plain Python since phase BLD (numpy's sums, in the same order)"""
    pattern = [[(BAYER4[y][x] / 16 - 15 / 32) * amplitude for x in range(4)] for y in range(4)]
    out = []
    for i, texel in enumerate(texels):
        row = pattern[(i // width) % 4]
        offset = row[(i % width) % 4]
        word = 0xFF000000
        for shift, weight in zip((16, 8, 0), DITHER_CHANNELS):
            value = round((texel >> shift & 255) + offset * weight)
            word |= (0 if value < 0 else 255 if value > 255 else value) << shift
        out.append(word)
    return out


def _encode_half(texels: list, refine: bool = False, fit: bool = False, height: int = HEIGHT,
                 dither: float = 0.0) -> tuple:
    """(word, data, skip, psnr) of a 1024-wide half, `height` high, as RGB565 VQ (dither: of the texels dithered, the
    psnr still against the bake's)"""
    blocks = pvr.vq_blocks(HALF_WIDTH, height, dithered(texels, HALF_WIDTH, dither) if dither else texels)
    word = pvr.texture_word(pvr.RGB565, True, False)

    def encoded(codebook, indices):
        data, skip = pvr.encode_vq(codebook, [indices], pvr.RGB565)
        decoded = pvr.decode(data, word, HALF_WIDTH, height, skip)[0][2]
        return word, data, skip, images.psnr(decoded, texels, False)

    if fit:
        return encoded(*vq.quantize_fit(blocks, pvr.RGB565))
    codebook, indices = vq.quantize(blocks, pvr.RGB565)
    out = encoded(codebook, indices)
    if refine:
        # (never more entries, so never more bytes, than today's encoding; kept where it measures better)
        refined = encoded(*vq.quantize(blocks, pvr.RGB565, len(codebook), **vq.REFINE))
        if refined[3] > out[3]:
            out = refined
    return out


def _half_rows(texels: list) -> list:
    """a 1024 x 512 half's texels as 1024 x sky_dome.HALF_HEIGHT: each new row the area average of the old rows its v
    span covers, the ring bands' rows rescaled (sky_dome.HALF_ROWS); numpy"""
    import numpy
    packed = numpy.asarray(texels, dtype=numpy.int64).reshape(HEIGHT, HALF_WIDTH)
    source = numpy.stack([packed >> 16 & 255, packed >> 8 & 255, packed & 255], -1).astype(numpy.float64)
    rings = range(len(sky_dome.ELEVATIONS) - 1, -1, -1)         # the pole first
    new_knots = [sky_dome.half_v_of_ring(ring) for ring in rings]
    old_knots = [sky_dome.v_of(sky_dome.ELEVATIONS[ring]) for ring in rings]
    edges = numpy.interp(numpy.arange(sky_dome.HALF_HEIGHT + 1) / sky_dome.HALF_HEIGHT, new_knots, old_knots) * HEIGHT
    total = numpy.concatenate([numpy.zeros((1,) + source.shape[1:]), numpy.cumsum(source, axis=0)])

    def upto(y: float):
        row = min(int(y), HEIGHT - 1)
        return total[row] + (y - row) * source[row]

    out = numpy.empty((sky_dome.HALF_HEIGHT,) + source.shape[1:])
    for row in range(sky_dome.HALF_HEIGHT):
        out[row] = (upto(edges[row + 1]) - upto(edges[row])) / max(edges[row + 1] - edges[row], 1e-9)
    rgb = numpy.clip(numpy.rint(out), 0, 255).astype(numpy.int64)
    return (0xFF000000 | rgb[..., 0] << 16 | rgb[..., 1] << 8 | rgb[..., 2]).reshape(-1).tolist()


def cache_path(path: Path, refine: bool = False, fit: bool = False, half: bool = False, dither: float = 0.0) -> Path:
    if fit and dither:
        return path.parent / "vqf" / (path.stem + f"-{DITHER_SUFFIX[dither]}" + ("-half.pvr" if half else ".pvr"))
    if fit:
        # (a folder of its own: the convert cache's key and the base disc's alias read every file in maps/sky/, and a
        # new file there ends every checkout's cache hits; these are made from the PNGs and this code, both keyed)
        return path.parent / "vqf" / (path.stem + ("-vqf-half.pvr" if half else "-vqf.pvr"))
    return path.with_name(path.stem + "-tq.pvr") if refine else path.with_suffix(".pvr")


def _halves(path: Path, refine: bool = False, fit: bool = False, half: bool = False, dither: float = 0.0) -> list:
    """[(word, data, skip, psnr)] for each 1024-wide half of the bake, from the cache when it is the PNG's"""
    if half and not fit:
        raise SystemExit("--sky-half is encoded with the fit: it needs --sky-vq-fit fit")
    digest = hashlib.sha1(path.read_bytes() + (repr(dither).encode() if dither else b"")).digest()
    cache = cache_path(path, refine, fit, half, dither)
    magic = DITHER_MAGIC if dither else FIT_MAGIC if fit else CACHE_MAGIC
    if cache.exists():
        blob = cache.read_bytes()
        if blob[:4] == magic and blob[4:24] == digest:
            out, at = [], 28
            for _ in range(struct.unpack_from("<I", blob, 24)[0]):
                word, skip, psnr, size = struct.unpack_from("<IIfI", blob, at)
                out.append((word, blob[at + 16:at + 16 + size], skip, psnr))
                at += 16 + size
            return out
    width, height, texels = _read_rgb(path)
    if height != HEIGHT or width % HALF_WIDTH:
        raise ValueError(f"{path}: {width} x {height}, not 1024 or 2048 by 512")
    out = []
    for column in range(width // HALF_WIDTH):
        part = [texels[y * width + column * HALF_WIDTH + x] for y in range(HEIGHT) for x in range(HALF_WIDTH)]
        if half:
            out.append(_encode_half(_half_rows(part), fit=True, height=sky_dome.HALF_HEIGHT, dither=dither))
        else:
            out.append(_encode_half(part, refine, fit, dither=dither))
    blob = bytearray(magic + digest + struct.pack("<I", len(out)))
    for word, data, skip, psnr in out:
        blob += struct.pack("<IIfI", word, skip, psnr, len(data)) + data
    cache.parent.mkdir(parents=True, exist_ok=True)
    cache.write_bytes(bytes(blob))
    return out


DECK_DIR = SKY_DIR / "deck"


def deck_bake(model_name: str, width: int) -> Path:
    """the cloudless bake a sky with a cloud deck is drawn from: maps/sky/deck/<slug>-still-<width>.png where it is (VQF's
    8-bit re-bake of the afternoon sky, from the Xbox's own textures: no ARGB4444 bands; a folder of its own, as ring/ is:
    the sky folder's files are in every conversion's key and the base disc's alias), else sky_bake.py --clouds's, in
    maps/sky/ (the capture, with the old bands). Its fit encodings are kept beside it, in vqf/"""
    name = f"{slug(model_name)}-still-{width}.png"
    return DECK_DIR / name if (DECK_DIR / name).exists() else SKY_DIR / name


def deck_models(xmap, width: int) -> dict:
    """{sky model tag index: its cloud deck (sky_deck.find)} for each baked sky of the map that has one and whose
    cloudless bake (sky_bake.py --clouds, <model>-still-<width>.png) is made (phase CLB, --sky-cloud-deck)"""
    from . import sky_deck
    out = {}
    if not width:
        return out
    widths = None
    for sky in xmap.tags_of("sky "):
        index = reference(xmap, sky.offset)
        if index == -1 or index in out:
            continue
        model = xmap.tags[index]
        if not (SKY_DIR / f"{slug(model.name)}-{width}.png").exists():
            continue
        deck = sky_deck.find(xmap, index)
        if deck:
            if not deck_bake(model.name, width).exists():
                raise SystemExit(f"--sky-cloud-deck: {model.name} has a cloud deck and no cloudless bake "
                                 f"({slug(model.name)}-still-{width}.png: sky_bake.py --clouds)")
            out[index] = deck
    return out


def records(xmap, width: int, still: bool = False, refine: bool = False, fit: bool = False, half: bool = False,
            dither: float = 0.0, ring_strip: bool = False, decks: dict = None) -> list:
    """[(model tag index, salt, layer, word, data, skip, psnr, source_width, name, height)] for the map's baked skies;
    ring_strip (phase SRB): a sky whose model has a ring the game draws is its bake without the ring
    (maps/sky/ring/, sky_ring_strip.py's, whose encodings by the fit, the fit-dither and the half it makes too), the ring
    a record of its own (strip_records); decks (phase CLB: deck_models): a sky with a cloud deck is its cloudless bake
    (deck_bake: the deck draws the clouds), and with the ring strip its ring-less one"""
    if not width:
        return []
    if ring_strip and (still or width != 1024):
        raise SystemExit("--trim-sky-ring-strip: the 1024 bake with its clouds only (not --sky-panorama-clouds, not 2048)")
    out, seen = [], set()
    for sky in xmap.tags_of("sky "):
        index = reference(xmap, sky.offset)
        if index == -1 or index in seen:
            continue
        seen.add(index)
        model = xmap.tags[index]
        # (still: the bake without the moving layers, which --sky-panorama-clouds draws over the dome)
        path = deck_bake(model.name, width) if decks and index in decks else \
            SKY_DIR / f"{slug(model.name)}{'-still' if still else ''}-{width}.png"
        if not path.exists():
            continue
        if ring_strip:
            from . import sky_ring
            found = sky_ring.strip_for(model.name, width, bool(decks and index in decks))
            if found:
                path = found[4]
        # (phase SKV: a sky reaching below the dome's lowest ring is baked on the sphere (sky_soft.py), and its first
        # record ends with the layout, which dc_sky_dome.c reads; the hemisphere's records are as before. The layout is
        # the bake's own (its PNG says it): an older bake is the hemisphere's, drawn as before)
        layout = sky_dome.png_layout(path)
        if layout is sky_dome.HEMISPHERE and sky_dome.layout_of_model(xmap, index) is not sky_dome.HEMISPHERE:
            print(f"sky_panorama: {model.name}: its bake is the hemisphere's, made before phase SKV; the view down shows "
                  f"its lowest row (sky_soft.py draws the sphere)", flush=True)
        if layout is not sky_dome.HEMISPHERE and (half or width != 1024):
            raise SystemExit(f"{model.name}: the sphere's dome is the 1024 x 512 texture only (not --sky-half, not 2048)")
        for layer, (word, data, skip, psnr) in enumerate(_halves(path, refine, fit, half, dither)):
            if layer == 0 and layout is not sky_dome.HEMISPHERE:
                data = data + bytes(-len(data) % 32) + sky_dome.layout_block(layout)
            out.append((index, model.datum >> 16 & 0xFFFF, layer, word, data, skip, psnr, width, model.name,
                        sky_dome.HALF_HEIGHT if half else HEIGHT))
    return out


def deck_records(xmap, decks: dict) -> list:
    """[(model tag index, salt, block, name)] for each cloud deck (phase CLB, sky_deck.py's block)"""
    from . import sky_deck
    return [(index, xmap.tags[index].datum >> 16 & 0xFFFF, sky_deck.block(xmap, deck), xmap.tags[index].name)
            for index, deck in decks.items()]




def strip_records(xmap, width: int) -> list:
    """[(model tag index, salt, word, data, skip, psnr, name)] for each baked sky whose model has a ring the game draws
    (phase SRB, --trim-sky-ring-strip): the ring strip's record, the texture and its geometry (sky_ring.py)"""
    from . import sky_ring
    if not width:
        return []
    out, seen = [], set()
    for sky in xmap.tags_of("sky "):
        index = reference(xmap, sky.offset)
        if index == -1 or index in seen:
            continue
        seen.add(index)
        model = xmap.tags[index]
        if not (SKY_DIR / f"{slug(model.name)}-{width}.png").exists():
            continue
        found = sky_ring.strip_for(model.name, width)
        if found:
            word, skip, data, psnr, _ = found
            out.append((index, model.datum >> 16 & 0xFFFF, word, data, skip, psnr, model.name))
    return out


def owned_bitmap_tags(xmap, width: int, still: bool = False, decks: dict = None) -> set:
    """the bitmap tags (by tag index) only the map's baked skies use, which the dome leaves undrawn: the tags the
    sky models reach through their shaders, less any a tag outside the skies also reaches (a shader the structure
    shares, a reference the walk cannot place). The console's map-start preload skips their records (BITM flag
    0x100) while the dome is drawn and the clouds are not."""
    from collections import defaultdict
    from . import tag_walk
    from .xbox_map import group_name

    if not width:
        return set()
    roots, models = set(), set()
    for sky in xmap.tags_of("sky "):
        index = reference(xmap, sky.offset)
        if index == -1:
            continue
        model = xmap.tags[index]
        if (deck_bake(model.name, width) if decks and index in decks else
                SKY_DIR / f"{slug(model.name)}{'-still' if still else ''}-{width}.png").exists():
            roots.add(sky.index)
            models.add(index)
    if not models:
        return set()
    out, referrers = defaultdict(set), defaultdict(set)
    for tag, label, datum, _, _ in tag_walk.walk(xmap, bsps=True).references:
        target = datum & 0xFFFF
        if datum == 0xFFFFFFFF or target >= len(xmap.tags) or "predicted_resources" in label:
            continue
        referrers[target].add(tag)          # (tag < 0: a referrer the walk cannot name, so never the skies')
        if tag >= 0:
            out[tag].add(target)
    reached, stack = set(models), list(models)
    while stack:
        for target in out[stack.pop()]:
            if target not in reached:
                reached.add(target)
                stack.append(target)
    owned = reached | roots
    changed = True
    while changed:
        changed = False
        for tag in list(owned):
            if tag not in roots and not referrers[tag] <= owned:
                owned.discard(tag)
                changed = True
    # (phase CLB: a cloud deck's two textures are drawn with, so the preload loads them)
    drawn = {b for deck in (decks or {}).values() for b in deck["bitmaps"]}
    return {tag for tag in owned if group_name(xmap.tags[tag].group) == "bitm" and tag not in drawn}

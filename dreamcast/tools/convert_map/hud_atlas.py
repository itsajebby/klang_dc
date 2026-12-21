"""The native HUD's art (phase N6, FORMAT.md "HUDA"): every multiplayer HUD
bitmap (ui\\hud\\, less the scope masks, which the zoom mask draws as
before) cropped to its texels of any alpha and packed into one 4-bit
palettized PVR texture, its grey art in four 16-colour palettes (banks of
the PVR's palette memory) chosen from its texels, the bitmap tags grouped
where that costs least (the project plan's 30 dB for the HUD: the worst 30.3 on
Blood Gulch), a bitmap of colour with its own; the meters'
cut positions (each meter bitmap's rows in bands, each band's sweep by
column, so the console draws a meter's lit run as one quad); and the motion
sensor's trail streak, made here.

The HUD draws premultiplied (the game's alpha_multiply_add: ONE,
INV_SRC_ALPHA), its art tinted by each element's colour: an entry is
(alpha, intensity) for the grey art, (alpha, red, green, blue) for a bitmap
of any colour, its intensity the texel's own (glows baked, as the Xbox's
art has them). A meter bitmap's texels are its coverage alone (its colour
is the meter's, by sweep: the console's).
"""

import struct
from dataclasses import dataclass, field

from . import results
from .xbox_map import group_name

CODE = results.code(__file__)

HUD_PREFIX = "ui\\hud\\"
HUD_EXEMPT = "scope_mask"
# drawn whole (the sweep's circle reaches its corners): not cropped
UNCROPPED = ("hud_sweeper",)
MAGIC = 0x41445548                                 # "HUDA"
HEADER = struct.Struct("<IHHHHIIIIHH")             # 32 bytes
RECORD = struct.Struct("<HHHHHHHHHBB")             # 20 bytes
METER = struct.Struct("<HHHHHHI")                  # 16 bytes
SEQUENCES_OFFSET = 0x54                            # bitmap_group.sequences
SEQUENCE_SIZE, SPRITES_OFFSET, SPRITE_SIZE = 0x40, 0x34, 0x20
BAND = struct.Struct("<HHHHBBBB")                  # 12 bytes, then its sweeps
ATLAS_WIDTH = 1024
ATLAS_MAXIMUM_HEIGHT = 1024
PADDING = 1
# clear texels kept round a crop (phase HR): the PVR's bilinear filter spreads a 1-texel line over two
# pixels, one of which lies a texel outside the crop: with the quad cut to the crop's rectangle that
# pixel was never drawn, and the line's far edge lost half its strength (the shotgun's ring, whose
# extremes are 1 texel wide, broke on the console). The border is of clear texels the quad now covers.
BORDER = 1
STREAK = 0xFFFF                                    # the streak's record's tag index
STREAK_SIZE = (32, 16)
FLAG_METER = 1
FLAG_COLOUR = 2
FLAG_INTERFACE = 4                                 # an interface bitmap's: the game's clips are in its texels
INTERFACE_BITMAPS = 4                              # bitmap_group.type
# the grey art's palette banks (each a polygon header where the HUD's
# elements change from one to another)
GREY_BANKS = 4
# a texel is of colour when its channels differ by more than this (of 255)
COLOUR_SPREAD = 24


@dataclass
class Piece:
    tag_index: int
    tag_salt: int
    bitmap_index: int
    x0: int
    y0: int
    width: int
    height: int
    texels: list                      # ARGB8888, width x height, in rows
    meter: bool = False
    colour: bool = False
    interface: bool = False
    bank: int = 0
    atlas_x: int = 0
    atlas_y: int = 0
    indices: list = field(default_factory=list)
    sprites: list = field(default_factory=list)     # (x0, y0, x1, y1) in the bitmap's texels


def meter_tags(xmap) -> set:
    """the bitmap tags a HUD meter draws (materials.meters' set)"""
    from . import tag_walk
    tags = set()
    for _, label, datum, _, _ in tag_walk.walk(xmap, bsps=False).references:
        target = datum & 0xFFFF
        if label.endswith("meter_bitmap") and datum != 0xFFFFFFFF and target < len(xmap.tags) and \
                group_name(xmap.tags[target].group) == "bitm":
            tags.add(target)
    return tags


def pieces_of(xmap) -> tuple:
    """the HUD's bitmaps, each cropped to its texels of any alpha (and BORDER clear texels round them); and what
    was left out, and why"""
    from .xbox_bitmaps import bitmaps_of, decode_level
    meters = meter_tags(xmap)
    pieces, skipped = [], []
    for bitmap in bitmaps_of(xmap):
        if not bitmap.tag_name.startswith(HUD_PREFIX) or HUD_EXEMPT in bitmap.tag_name:
            continue
        problem = bitmap.problem(len(xmap.data))
        if problem or bitmap.layers != 1:
            skipped.append((bitmap.tag_name, bitmap.bitmap_index, problem or "layers"))
            continue
        width, height, texels = decode_level(xmap.data, bitmap, 0, 0)
        lit = [i for i, texel in enumerate(texels) if texel >> 24]
        if not lit:
            continue
        x0, x1 = min(i % width for i in lit), max(i % width for i in lit)
        y0, y1 = min(i // width for i in lit), max(i // width for i in lit)
        if any(name in bitmap.tag_name for name in UNCROPPED):
            x0, y0, x1, y1 = 0, 0, width - 1, height - 1
            lit_box = None
        elif bitmap.tag_index not in meters:
            # (the bitmap's own edge is as far as the game's quad goes: no border past it)
            lit_box = (x0, y0, x1, y1)
            x0, y0, x1, y1 = max(x0 - BORDER, 0), max(y0 - BORDER, 0), min(x1 + BORDER, width - 1), min(y1 + BORDER, height - 1)
        else:
            lit_box = None
        crop = [texels[y * width + x] for y in range(y0, y1 + 1) for x in range(x0, x1 + 1)]
        if lit_box:
            # (the border's texels are clear whole: no stray colour under no alpha)
            lx0, ly0, lx1, ly1 = lit_box
            crop = [t if lx0 <= x <= lx1 and ly0 <= y <= ly1 else 0
                    for y in range(y0, y1 + 1) for x in range(x0, x1 + 1) for t in (texels[y * width + x],)]
        piece = Piece(bitmap.tag_index, bitmap.tag_datum >> 16 & 0xFFFF, bitmap.bitmap_index, x0, y0,
                      x1 - x0 + 1, y1 - y0 + 1, crop, meter=bitmap.tag_index in meters,
                      interface=bitmap.group_type == INTERFACE_BITMAPS)
        piece.colour = not piece.meter and any(
            max(c >> 16 & 255, c >> 8 & 255, c & 255) - min(c >> 16 & 255, c >> 8 & 255, c & 255) > COLOUR_SPREAD
            for c in crop if c >> 24)
        if piece.meter:
            piece.sprites = sprites_of(xmap, bitmap) or [(0, 0, width, height)]
        pieces.append(piece)
    return pieces, skipped


def sprites_of(xmap, bitmap) -> list:
    """the bitmap's sprites' rectangles, in its texels (each sequence's)"""
    tag = xmap.tags[bitmap.tag_index]
    result = []
    for sequence in xmap.block(tag.offset + SEQUENCES_OFFSET, SEQUENCE_SIZE):
        for sprite in xmap.block(sequence + SPRITES_OFFSET, SPRITE_SIZE):
            index, _, _, left, right, top, bottom = xmap.unpack("hhi4f", sprite)
            if index != bitmap.bitmap_index:
                continue
            rect = (round(left * bitmap.width), round(top * bitmap.height),
                    round(right * bitmap.width), round(bottom * bitmap.height))
            if rect not in result:
                result.append(rect)
    return result


def streak() -> Piece:
    """the sensor's trail: a soft line, faded in at both ends, bright down
    its middle (the console fades it head to tail by its vertices)"""
    width, height = STREAK_SIZE
    texels = []
    for y in range(height):
        across = abs((y + 0.5) / height * 2.0 - 1.0)
        for x in range(width):
            along = min(1.0, (x + 0.5) / 4.0, (width - x - 0.5) / 4.0)
            value = round(255 * max(0.0, 1.0 - across * across) ** 1.5 * along)
            texels.append(value << 24 | value << 16 | value << 8 | value)
    return Piece(STREAK, 0, 0, 0, 0, width, height, texels)


# ---------- the palettes

def _channels(texel: int, colour: bool) -> tuple:
    a = texel >> 24 & 255
    if colour:
        return (a, texel >> 16 & 255, texel >> 8 & 255, texel & 255)
    return (a, (299 * (texel >> 16 & 255) + 587 * (texel >> 8 & 255) + 114 * (texel & 255)) // 1000)


def _kmeans(histogram: dict, count: int) -> list:
    """count centres for the weighted points of histogram (point: weight),
    by Lloyd's iterations from the heaviest points spread apart; (phase BLD)
    the centres carried, keyed to the histogram (results.py: colour values)"""
    points = sorted(histogram.items(), key=lambda item: -item[1])
    if len(points) <= count:
        return [point for point, _ in points]
    k = results.key("hud_kmeans", CODE, count, [[list(p), w] for p, w in histogram.items()])
    found = results.get("hud_kmeans", k)
    if found is not None:
        return [tuple(c) for c in found]
    centres = _kmeans_search(points, count)
    results.put("hud_kmeans", k, [list(c) for c in centres])
    return centres


def _kmeans_search(points: list, count: int) -> list:
    centres = [points[0][0]]
    while len(centres) < count:
        # (the farthest point, weighted, from the centres so far)
        best = max(points, key=lambda item: item[1] ** 0.5 * min(
            sum((p - c) ** 2 for p, c in zip(item[0], centre)) for centre in centres))
        centres.append(best[0])
    for _ in range(12):
        sums = [[0.0] * len(centres[0]) for _ in centres]
        weights = [0.0] * len(centres)
        for point, weight in points:
            nearest = min(range(len(centres)), key=lambda k: sum((p - c) ** 2 for p, c in zip(point, centres[k])))
            weights[nearest] += weight
            for axis, value in enumerate(point):
                sums[nearest][axis] += value * weight
        moved = [tuple(s / w for s in total) if w else centre for total, w, centre in zip(sums, weights, centres)]
        if moved == centres:
            break
        centres = moved
    return centres


def _entry(centre: tuple, colour: bool) -> int:
    def q(v): return max(0, min(15, int(v / 17.0 + 0.5)))
    if colour:
        a, r, g, b = centre
    else:
        a, r = centre
        g = b = r
    return q(a) << 12 | q(r) << 8 | q(g) << 4 | q(b)


def _decode_entry(entry: int, colour: bool) -> tuple:
    a, r, g, b = (entry >> 12) * 17, (entry >> 8 & 15) * 17, (entry >> 4 & 15) * 17, (entry & 15) * 17
    return (a, r, g, b) if colour else (a, r)


def _histogram(members: list, colour: bool) -> dict:
    """the texels' channels by count (fully clear left out: it is always
    entry 0, the crop's gaps and the padding)"""
    histogram = {}
    for piece in members:
        for texel in piece.texels:
            key = _channels(texel, colour)
            histogram[key] = histogram.get(key, 0) + 1
    histogram.pop((0,) * (4 if colour else 2), None)
    return histogram


def _error(histogram: dict) -> float:
    """the squared error of the histogram's points against their 15 centres"""
    centres = _kmeans(histogram, 15)
    return sum(weight * min(sum((p - c) ** 2 for p, c in zip(point, centre)) for centre in centres)
               for point, weight in histogram.items())


def _grey_groups(by_tag: dict) -> dict:
    """the grey bitmap tags merged into GREY_BANKS banks, the pair whose
    merge adds least error first (each bank a polygon header of the HUD's
    quads where elements of its tags follow one another); a bitmap of
    colour keeps its own"""
    groups = {key: members for key, members in by_tag.items() if key[1]}
    grey = [(members, _histogram(members, False)) for key, members in sorted(by_tag.items()) if not key[1]]
    errors = [_error(h) for _, h in grey]
    while len(grey) > GREY_BANKS:
        best = None
        for i in range(len(grey)):
            for j in range(i + 1, len(grey)):
                merged = dict(grey[i][1])
                for point, weight in grey[j][1].items():
                    merged[point] = merged.get(point, 0) + weight
                cost = _error(merged) - errors[i] - errors[j]
                if best is None or cost < best[0]:
                    best = (cost, i, j, merged)
        _, i, j, merged = best
        grey[i] = (grey[i][0] + grey[j][0], merged)
        errors[i] = _error(merged)
        del grey[j], errors[j]
    for index, (members, _) in enumerate(grey):
        groups[(-1 - index, False)] = members
    return groups


def ramp() -> list:
    """the streak's bank: coverage alone, white premultiplied"""
    return [i << 12 | i << 8 | i << 4 | i for i in range(16)]


def meter_ramp() -> list:
    """the meters' bank: white premultiplied by coverage, alpha whole where
    there is any. The game's meter shader kills a texel of no alpha and
    gives any other the meter's alpha as the frame's factor, whatever its
    coverage (dc_xbox_native.c's meter_texel): the ramp's alpha, scaled by
    coverage, let a meter's half-clear insides show the frame through more
    than the Xbox does (the health meter pink over Blood Gulch's sand)"""
    return [(15 if i else 0) << 12 | i << 8 | i << 4 | i for i in range(16)]


def _meter_index(alpha: int) -> int:
    """a meter texel's entry: its coverage to the nearest sixteenth, and 1
    for any coverage at all (the Xbox kills only a texel of none)"""
    return 0 if not alpha else max(1, min(15, int(alpha / 17.0 + 0.5)))


def palettes(pieces: list) -> list:
    """each bitmap tag's bank (its pieces' bank set), as ARGB4444 entries;
    bank 0 is the streak's ramp, bank 1 the meters'"""
    banks = [ramp(), meter_ramp()]
    by_tag = {}
    for piece in pieces:
        if piece.meter or piece.tag_index == STREAK:
            piece.bank = 1 if piece.meter else 0
            piece.indices = [_meter_index(texel >> 24) if piece.meter else texel >> 28 for texel in piece.texels]
            continue
        by_tag.setdefault((piece.tag_index, piece.colour), []).append(piece)
    groups = _grey_groups(by_tag)
    for (tag_index, colour), members in sorted(groups.items()):
        histogram = _histogram(members, colour)
        centres = _kmeans(histogram, 15)
        entries = [0] + [_entry(centre, colour) for centre in centres]
        entries += [0] * (16 - len(entries))
        decoded = [_decode_entry(entry, colour) for entry in entries]
        bank = len(banks)
        banks.append(entries)
        cache = {}
        for piece in members:
            piece.bank = bank
            indices = []
            for texel in piece.texels:
                key = _channels(texel, colour)
                if key not in cache:
                    cache[key] = 0 if not key[0] and not any(key[1:]) else min(
                        range(16), key=lambda k: sum((p - c) ** 2 for p, c in zip(key, decoded[k])))
                indices.append(cache[key])
            piece.indices = indices
    if len(banks) > 64:
        raise ValueError(f"{len(banks)} palette banks: the PVR has 64 of 16 entries")
    return banks


# ---------- the atlas

def pack(pieces: list) -> int:
    """each piece's place (shelves, tallest first), PADDING clear texels
    round it; the atlas's height"""
    x = y = shelf = 0
    for piece in sorted(pieces, key=lambda p: (-p.height, -p.width)):
        w, h = piece.width + 2 * PADDING, piece.height + 2 * PADDING
        if x + w > ATLAS_WIDTH:
            x, y, shelf = 0, y + shelf, 0
        piece.atlas_x, piece.atlas_y = x + PADDING, y + PADDING
        x += w
        shelf = max(shelf, h)
    used = y + shelf
    height = 8
    while height < used:
        height *= 2
    if height > ATLAS_MAXIMUM_HEIGHT:
        raise ValueError(f"the HUD's atlas needs {used} rows: more than {ATLAS_MAXIMUM_HEIGHT}")
    return height


def texels_4bpp(pieces: list, height: int) -> bytes:
    """the atlas twiddled, two texels a byte (the first in the low nibble)"""
    from .pvr import twiddle_order
    plane = [0] * (ATLAS_WIDTH * height)
    for piece in pieces:
        for row in range(piece.height):
            at = (piece.atlas_y + row) * ATLAS_WIDTH + piece.atlas_x
            plane[at:at + piece.width] = piece.indices[row * piece.width:(row + 1) * piece.width]
    order = twiddle_order(ATLAS_WIDTH, height)
    out = bytearray(len(order) // 2)
    for place in range(0, len(order), 2):
        out[place // 2] = plane[order[place]] | plane[order[place + 1]] << 4
    return bytes(out)


# ---------- the meters' cut positions

@dataclass
class Band:
    y0: int
    y1: int
    x0: int
    sweeps: list
    decreasing: bool


def bands_of(piece: Piece, rect: tuple) -> tuple:
    """the meter's rows in bands of the same sweep by column (where a texel
    has any alpha), each band's sweep by column made monotonic (a clear
    column takes its neighbour's); and the texels whose sweep a band does
    not keep (0: exact)"""
    width = piece.width
    # (the rectangle within the crop)
    rx0, ry0 = max(rect[0] - piece.x0, 0), max(rect[1] - piece.y0, 0)
    rx1, ry1 = min(rect[2] - piece.x0, piece.width), min(rect[3] - piece.y0, piece.height)
    if rx1 <= rx0 or ry1 <= ry0:
        return [], 0
    rows = []
    for y in range(ry0, ry1):
        rows.append([piece.texels[y * width + x] & 255 if piece.texels[y * width + x] >> 24 else None
                     for x in range(rx0, rx1)])
    bands = []
    start = 0
    while start < len(rows):
        merged = list(rows[start])
        end = start + 1
        while end < len(rows) and all(a is None or b is None or a == b for a, b in zip(merged, rows[end])):
            merged = [a if a is not None else b for a, b in zip(merged, rows[end])]
            end += 1
        bands.append((start, end, merged))
        start = end
    result, wrong = [], 0
    for y0, y1, merged in bands:
        for first, sweeps in _runs(merged):
            decreasing = sweeps[0] > sweeps[-1]
            ordered = sweeps[::-1] if decreasing else sweeps
            running = []
            for value in ordered:
                if running and value < running[-1]:
                    wrong += (y1 - y0)
                    value = running[-1]
                running.append(value)
            sweeps = running[::-1] if decreasing else running
            result.append(Band(piece.y0 + ry0 + y0, piece.y0 + ry0 + y1, piece.x0 + rx0 + first, sweeps,
                               decreasing))
    return result, wrong


def _runs(merged: list) -> list:
    """a band's columns in runs, each monotonic in its sweep (a clear
    column within a run takes its neighbour's; two or more clear columns
    end it): (first column, sweeps)"""
    runs, current, first, direction, gap = [], [], 0, 0, 0
    for x, value in enumerate(merged + [None, None]):
        if value is None:
            gap += 1
            if gap >= 2 and current:
                runs.append((first, current))
                current, direction = [], 0
            continue
        if not current:
            current, first, direction, gap = [value], x, 0, 0
            continue
        fill = [current[-1]] * gap
        step = (value > current[-1]) - (value < current[-1])
        if step and direction and step != direction:
            runs.append((first, current))
            current, first, direction, gap = [value], x, 0, 0
            continue
        direction = direction or step
        current += fill + [value]
        gap = 0
    return runs


# ---------- the section

def payload(pieces: list, banks: list, height: int, records_order: list) -> bytes:
    records = bytearray()
    for piece in records_order:
        flags = (FLAG_METER if piece.meter else 0) | (FLAG_COLOUR if piece.colour else 0) | \
            (FLAG_INTERFACE if piece.interface else 0)
        records += RECORD.pack(piece.tag_index, piece.tag_salt, piece.bitmap_index, piece.x0, piece.y0,
                               piece.width, piece.height, piece.atlas_x, piece.atlas_y, piece.bank, flags)
    palette = b"".join(struct.pack("<16H", *bank) for bank in banks)
    meters = [(index, piece) for index, piece in enumerate(records_order) if piece.meter]
    meter_table = bytearray()
    band_data = bytearray()
    band_lists = []
    for index, piece in meters:
        for rect in piece.sprites:
            bands, _ = bands_of(piece, rect)
            band_lists.append((index, rect, bands))
    records_offset = 32
    palettes_offset = records_offset + len(records)
    meters_offset = (palettes_offset + len(palette) + 3) & ~3
    bands_base = meters_offset + METER.size * len(band_lists)
    for index, rect, bands in band_lists:
        meter_table += METER.pack(index, len(bands), *rect, bands_base + len(band_data))
        for band in bands:
            band_data += BAND.pack(band.y0, band.y1, band.x0, len(band.sweeps), int(band.decreasing), 0, 0, 0)
            band_data += bytes(band.sweeps)
            band_data += bytes(-len(band_data) & 3)
    texels_offset = (bands_base + len(band_data) + 31) & ~31
    texels = texels_4bpp(pieces, height)
    header = HEADER.pack(MAGIC, ATLAS_WIDTH, height, len(records_order), len(banks), records_offset,
                         palettes_offset, texels_offset, meters_offset if band_lists else 0, len(band_lists),
                         next((i for i, p in enumerate(records_order) if p.tag_index == STREAK), 0xFFFF))
    out = bytearray(header) + bytes(32 - len(header))
    out += records
    out += palette
    out += bytes(meters_offset - len(out))
    out += meter_table
    out += band_data
    out += bytes(texels_offset - len(out))
    out += texels
    return bytes(out)


def convert(xmap) -> tuple:
    """the section's payload, and the report"""
    pieces, skipped = pieces_of(xmap)
    if not pieces:
        return b"", {"pieces": 0}
    pieces.append(streak())
    banks = palettes(pieces)
    height = pack(pieces)
    order = sorted(pieces, key=lambda p: (p.tag_index, p.bitmap_index))
    data = payload(pieces, banks, height, order)
    meter_report = []
    for piece in pieces:
        if piece.meter:
            for rect in piece.sprites:
                bands, wrong = bands_of(piece, rect)
                meter_report.append({"tag": xmap.tags[piece.tag_index].name, "bitmap": piece.bitmap_index,
                                     "sprite": rect, "bands": len(bands), "texels_not_kept": wrong})
    texels = sum(p.width * p.height for p in pieces)
    report = {
        "pieces": len(pieces), "banks": len(banks), "atlas": [ATLAS_WIDTH, height], "texels": texels,
        "colour": sorted({xmap.tags[p.tag_index].name for p in pieces if p.colour}),
        "skipped": [{"tag": t, "bitmap": b, "why": w} for t, b, w in skipped],
        "meters": meter_report,
    }
    return data, report

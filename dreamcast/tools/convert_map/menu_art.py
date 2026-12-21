"""The menus' console, controller and button pictures as a Dreamcast's (phase DCA; the converter's --dc-menu-art).

ui.map's pictures of the Xbox (the lobby's console box, its controller icons, the button bar's A/B/X/Y glyphs) are
replaced in place by the port's own art: PNGs in dreamcast/assets/menu_art/, one a frame, named
<the tag's last name>_<bitmap index>.png (console_grafix_1.png), each the bitmap's own size (straight alpha, 8-bit RGBA
or RGB). The bitmaps plug-in converts them in the bitmap's place, through the same encoder and the same class floors as
the texels they replace: the records, their keys and the frame counts are unchanged, so the program needs nothing.

The menus' text draws its button icons ("Press A to Join") from the HUD globals' button icons, white glyphs tinted by a
colour each in the tag (A green, B red, X blue, Y yellow): with the switch the tags plug-in moves those four colours to
the Dreamcast pad's (A red, B blue, X yellow, Y green: the Xbox's own four, moved round), and rewrites STRINGS in place (the Multiplayer menu's System Link description), in
the TAGS section's tag data (edited_tag_data); the game reads the tag data from the disc's map, so strip_map.py copies
those ranges from the TAGS section into it (edits_from_container: without the switch they are the map's own, no change). The switch is ui.map's alone (CONVERT_ARGS_ui): the game's maps keep their HUD's colours.

Only the tags in TAGS are looked up; a frame without its PNG keeps the Xbox's. The art lives outside convert_map/, so
that it is in neither the map stamp's sources nor the convert cache's converter digest while the switch is off;
convert_cache.py adds the art's files to a map's key when its converter arguments name --dc-menu-art (a changed PNG is a
new conversion).
"""

import hashlib
import struct
import zlib
from pathlib import Path

ART = Path(__file__).resolve().parents[2] / "assets/menu_art"
TAGS = (
    "ui\\shell\\bitmaps\\console_grafix",       # 2 frames, 128 x 64: 0 another console, 1 this one
    "ui\\shell\\bitmaps\\controller_graphix",   # 15 frames, 64 x 64: empty, no teams, players 1-4 x neutral/blue/red
    "ui\\shell\\bitmaps\\a_butn", "ui\\shell\\bitmaps\\b_butn", "ui\\shell\\bitmaps\\x_butn",
    "ui\\shell\\bitmaps\\y_butn", "ui\\shell\\bitmaps\\a_butn_sm", "ui\\shell\\bitmaps\\b_butn_sm",
    # (the multiplayer menu's pictures, 4 frames of 512 x 256: 0-2 Dreamcast-like (two players, four, system link); 3, the
    # Spartan, has no PNG and stays the game's)
    "ui\\shell\\main_menu\\multiplayer_type_select\\mp_options",
)


def read_png(path) -> tuple:
    """(width, height, texels as 0xAARRGGBB): an 8-bit RGBA or RGB PNG, not interlaced"""
    data = Path(path).read_bytes()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise SystemExit(f"{path}: not a PNG")
    at, idat, width, height, kind = 8, b"", 0, 0, -1
    while at < len(data):
        length, = struct.unpack_from(">I", data, at)
        chunk, body = data[at + 4:at + 8], data[at + 8:at + 8 + length]
        if chunk == b"IHDR":
            width, height, depth, kind, _, _, interlace = struct.unpack(">IIBBBBB", body)
            if depth != 8 or kind not in (2, 6) or interlace:
                raise SystemExit(f"{path}: an 8-bit RGBA or RGB PNG, not interlaced, is needed")
        elif chunk == b"IDAT":
            idat += body
        at += 12 + length
    raw, step = zlib.decompress(idat), 4 if kind == 6 else 3
    stride, previous, texels, at = width * step, bytearray(width * step), [], 0
    for _ in range(height):
        kind_filter, line = raw[at], bytearray(raw[at + 1:at + 1 + stride])
        at += 1 + stride
        for x in range(stride):
            a = line[x - step] if x >= step else 0
            b = previous[x]
            c = previous[x - step] if x >= step else 0
            if kind_filter == 1:
                line[x] = (line[x] + a) & 255
            elif kind_filter == 2:
                line[x] = (line[x] + b) & 255
            elif kind_filter == 3:
                line[x] = (line[x] + (a + b) // 2) & 255
            elif kind_filter == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[x] = (line[x] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        previous = line
        for x in range(width):
            r, g, b = line[x * step:x * step + 3]
            alpha = line[x * step + 3] if step == 4 else 255
            texels.append(alpha << 24 | r << 16 | g << 8 | b)
    return width, height, texels


def frames(bitmaps, folder=None) -> dict:
    """{(tag_index, bitmap_index): (path, sha1 of its bytes)} for every frame of TAGS with a PNG in FOLDER (default
    dreamcast/assets/menu_art/); a PNG not the bitmap's size stops the conversion"""
    folder = Path(folder) if folder else ART
    found = {}
    for bitmap in bitmaps:
        if bitmap.tag_name.lower() not in TAGS:
            continue
        path = folder / f"{bitmap.tag_name.split(chr(92))[-1]}_{bitmap.bitmap_index}.png"
        if not path.is_file():
            continue
        width, height, _ = read_png(path)
        if (width, height) != (bitmap.width, bitmap.height):
            raise SystemExit(f"{path}: {width} x {height}, the bitmap is {bitmap.width} x {bitmap.height}")
        found[(bitmap.tag_index, bitmap.bitmap_index)] = (str(path), hashlib.sha1(path.read_bytes()).hexdigest())
    return found


# (hud_globals_definition: messaging.button_icons, a block of icon_hud_element_definition (16 bytes: sequence index,
# width offset, offset, colour at 8, ...); the first four are A, B, X and Y (ui_widget.c, hud_definitions.h)
HUD_BUTTON_ICONS = 0xC4
ICON_SIZE, ICON_COLOUR = 16, 8
# (each icon's new colour is the Xbox's colour of this icon: A takes B's red, B X's blue, X Y's yellow, Y A's green)
ICON_COLOUR_FROM = {0: 1, 1: 2, 2: 3, 3: 0}


# (the menus' text the switch changes: (unicode string list tag, string index, its Xbox text, the new text). The user,
# 2026-12-01: the Multiplayer menu's System Link description names consoles, not Xbox video game systems; every other
# string that names the Xbox is left as it is)
STRINGS = [
    ("ui\\shell\\main_menu\\multiplayer_type_select\\multiplayer_option_descriptions", 2,
     "Connect up to four Xbox video \r\ngame systems for a total of \r\nup to sixteen players.",
     "Connect up to four consoles \r\nfor a total of up to \r\nsixteen players."),
]
TAG_DATA_SIZE = 20     # (a tag data reference: size, flags, stream position, address, definition)


def _strings(xmap) -> list:
    """[(the string's data reference's file offset, the string's file offset, its size, new bytes)] for STRINGS whose
    text is the Xbox's"""
    found = []
    tags = {t.name.lower(): t for t in xmap.tags_of("ustr")}
    for name, index, old, new in STRINGS:
        tag = tags.get(name.lower())
        elements = xmap.block(tag.offset, TAG_DATA_SIZE) if tag else []
        if index >= len(elements):
            continue
        size, _, _, address = xmap.unpack("iiiI", elements[index])
        at = xmap.offset(address)
        if xmap.data[at:at + size] != (old + "\0").encode("utf-16-le"):
            continue
        new_bytes = (new + "\0").encode("utf-16-le")
        if len(new_bytes) <= size:
            found.append((elements[index], at, size, new_bytes))
    return found


def edited_ranges(xmap) -> list:
    """[(file offset, length)]: the tag data's bytes the switch may change (the icon tints, the strings and their sizes)"""
    ranges = []
    for tag in xmap.tags_of("hudg"):
        ranges += [(at + ICON_COLOUR, 4) for at in xmap.block(tag.offset + HUD_BUTTON_ICONS, ICON_SIZE)[:4]]
    for reference, at, size, _ in _strings(xmap):
        ranges += [(reference, 4), (at, size)]
    return ranges


def edited_tag_data(xmap) -> bytes:
    """the map's tag data with the switch's edits: every HUD globals tag's A/B/X/Y button icon colours moved to the
    Dreamcast pad's, and STRINGS rewritten in place (the new text and its size; the rest of the old one zeroed)"""
    data = bytearray(xmap.data[xmap.tag_data_offset:xmap.tag_data_offset + xmap.tag_data_size])
    base = xmap.tag_data_offset
    for tag in xmap.tags_of("hudg"):
        icons = xmap.block(tag.offset + HUD_BUTTON_ICONS, ICON_SIZE)
        if len(icons) < 4:
            continue
        colours = [xmap.unpack("I", icons[i] + ICON_COLOUR)[0] for i in range(4)]
        for i, source in ICON_COLOUR_FROM.items():
            struct.pack_into("<I", data, icons[i] + ICON_COLOUR - base, colours[source])
    for reference, at, size, new_bytes in _strings(xmap):
        data[at - base:at - base + size] = new_bytes + bytes(size - len(new_bytes))
        struct.pack_into("<i", data, reference - base, len(new_bytes))
    return bytes(data)


def edits_from_container(xmap, data: bytearray, tags_payload: bytes) -> int:
    """copy the switch's edited ranges (edited_ranges) from the container's TAGS section (the tags plug-in: its header's
    tag data offset and size) into DATA, the map's bytes; the number of ranges that changed (0 without the switch)"""
    tag_data_at, tag_data_size = struct.unpack_from("<II", tags_payload, 12)
    if tag_data_size != xmap.tag_data_size:
        return 0
    changed = 0
    for at, length in edited_ranges(xmap):
        source = tags_payload[tag_data_at + at - xmap.tag_data_offset:][:length]
        if bytes(data[at:at + length]) != source:
            data[at:at + length] = source
            changed += 1
    return changed

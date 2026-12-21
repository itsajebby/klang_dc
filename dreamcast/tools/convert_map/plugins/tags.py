"""TAGS: the map's cache file header, tag data and structure BSPs, passed
through as they are, relinked to the Dreamcast's tag cache as relink_map.py
does (the converter relinks a map it is given unrelinked). Later plug-ins
will take groups out of it as they convert them."""

import struct

from .. import menu_art
from ..container import align, pad
from ..registry import Plugin, Result, register
from ..xbox_map import HEADER_SIZE

HEADER = struct.Struct("<8I")      # 32 bytes
BSP = struct.Struct("<4I")         # 16 bytes


@register
class Tags(Plugin):
    name = "tags"
    section_id = b"TAGS"
    version = 1
    order = 0

    def convert(self, xmap, options) -> Result:
        bsps = xmap.structure_bsps()
        table_offset = HEADER.size
        offset = align(table_offset + BSP.size * len(bsps))
        blobs = []

        def place(data: bytes) -> int:
            nonlocal offset
            at = offset
            blobs.append((at, data))
            offset = align(offset + len(data))
            return at

        cache_header = place(xmap.data[:HEADER_SIZE])
        # (phase DCA: with --dc-menu-art (ui.map's), the menus' A/B/X/Y text icons in the Dreamcast pad's colours and
        # the System Link description's text: menu_art.edited_tag_data)
        tag_data = place(menu_art.edited_tag_data(xmap) if getattr(options, "dc_menu_art", False)
                         else xmap.data[xmap.tag_data_offset:xmap.tag_data_offset + xmap.tag_data_size])
        table = bytearray()
        for bsp in bsps:
            at = place(xmap.data[bsp.file_offset:bsp.file_offset + bsp.size])
            table += BSP.pack(at, bsp.size, bsp.address, bsp.file_offset)
        out = bytearray(HEADER.pack(xmap.tag_base, cache_header, HEADER_SIZE, tag_data, xmap.tag_data_size,
                                    len(bsps), table_offset, 0))
        out += table
        for at, data in blobs:
            out += bytes(at - len(out))
            out += data
        payload = pad(out)
        return Result(payload, count=len(bsps),
                      report={"tag_data": xmap.tag_data_size, "bsps": [bsp.size for bsp in bsps]},
                      summary=f"tag data {xmap.tag_data_size} bytes at {xmap.tag_base:#x}, {len(bsps)} BSPs")

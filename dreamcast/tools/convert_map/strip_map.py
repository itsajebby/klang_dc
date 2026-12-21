"""The map file the disc carries, without the bytes the game never reads (phase WM, W1:
an internal note; the project plan D149).

    python3 -I dreamcast/tools/convert_map strip TRIMMED.map CONTAINER.dcm -o DISC.map

The game draws a map's bitmaps from its container ("the texture cache reads none of their Xbox texels",
dc_xbox_pvr.c) and reads a converted sound's samples from it (dc_sounds_redirect, found by the samples' offset and size
in the map). So a trimmed map's pixels and samples are carried only to fill the multiplayer cache slot (47 MB,
cache_files_windows.c): about 38 MB of Sidewinder's 48.7.

The disc's map is the header, the structure BSPs, the pixels of each bitmap the container lacks and the samples of
each sound it lacks (moved, their offsets patched), and the tag data, in that order, each 0x800-aligned. The header's
file length and tag data offset and the scenario's BSP references are patched; the bitmaps' and converted sounds'
offsets are left as they are (never read: a converted sound is still found by its old offset and size). The
container's Xbox file length (which dc_sounds_open checks against the map's header) is set to the new length.
Standard library only.
"""

import struct

from . import container as container_format
from . import menu_art
from .plugins import bitmaps as bitmaps_plugin
from .plugins import sounds as sounds_plugin
from .xbox_bitmaps import bitmaps_of, BITMAP_DATA_SIZE, BITMAP_GROUP_BITMAPS_OFFSET
from .xbox_map import HEADER_SIZE, SCENARIO_STRUCTURE_BSPS_OFFSET, STRUCTURE_BSP_REFERENCE_SIZE, XboxMap
from .xbox_sounds import permutations_of

SECTOR = 0x800
CONTAINER_XBOX_FILE_LENGTH = 24     # container.HEADER's xbox_file_length
BITMAP_PIXELS_OFFSET = 0x18         # bitmap_data's pixels offset (xbox_bitmaps.bitmaps_of)
SOUND_SAMPLES_OFFSET = 72           # a permutation's samples' file offset (xbox_sounds.permutations_of: +64 size, flags,
                                    # offset)


def _converted(dcm: bytes) -> tuple:
    """({(bitmap tag index, bitmap index)}, {(samples' file offset, size)}) the game reads from the container"""
    c = container_format.read(dcm)
    bitmaps, sounds = set(), set()
    section = c.sections.get(bitmaps_plugin.Bitmaps.section_id)
    if section:
        count, size, records = bitmaps_plugin.HEADER.unpack_from(section.payload, 0)[:3]
        for i in range(count):
            r = bitmaps_plugin.RECORD.unpack_from(section.payload, records + i * size)
            bitmaps.add((r[0], r[2]))
    section = c.sections.get(sounds_plugin.Sounds.section_id)
    if section:
        count, size, records = sounds_plugin.HEADER.unpack_from(section.payload, 0)[:3]
        for i in range(count):
            r = sounds_plugin.RECORD.unpack_from(section.payload, records + i * size)
            # (dc_sounds_redirect serves only samples no larger converted than on the Xbox: a tiny sound whose AICA
            # samples grew is read from the map)
            if r[7] <= r[5]:
                sounds.add((r[4], r[5]))
    return bitmaps, sounds


def strip(map_bytes: bytes, dcm: bytes) -> tuple:
    """(the disc's map, the container with its Xbox file length set, report)"""
    xmap = _xmap(map_bytes)
    data = bytearray(map_bytes)
    bitmaps, sounds = _converted(dcm)

    # what is kept besides the tag data: the BSPs, and the bytes of what the container lacks
    bsp_refs = [at for at in xmap.block(xmap.tags[xmap.scenario_index & 0xFFFF].offset + SCENARIO_STRUCTURE_BSPS_OFFSET,
                                        STRUCTURE_BSP_REFERENCE_SIZE)]
    kept_pixels = [b for b in bitmaps_of(xmap) if (b.tag_index, b.bitmap_index) not in bitmaps and b.pixels_size > 0]
    kept_samples = [p for p in permutations_of(xmap) if (p.file_offset, p.size) not in sounds and p.size > 0]

    out = bytearray(data[:HEADER_SIZE])

    def place(blob: bytes) -> int:
        out.extend(bytes(-len(out) % SECTOR))
        at = len(out)
        out.extend(blob)
        return at

    # (the patches go into the tag data's bytes, copied last)
    for ref in bsp_refs:
        file_offset, size = struct.unpack_from("<ii", data, ref)
        struct.pack_into("<i", data, ref, place(bytes(data[file_offset:file_offset + size])))
    moved_bitmaps = 0
    for bitmap in kept_pixels:
        at = place(bytes(data[bitmap.pixels_offset:bitmap.pixels_offset + bitmap.pixels_size]))
        struct.pack_into("<i", data, _bitmap_element(xmap, bitmap) + BITMAP_PIXELS_OFFSET, at)
        moved_bitmaps += bitmap.pixels_size
    moved_samples, seen = 0, {}
    for permutation in kept_samples:
        key = (permutation.file_offset, permutation.size)
        if key not in seen:
            seen[key] = place(bytes(data[permutation.file_offset:permutation.file_offset + permutation.size]))
            moved_samples += permutation.size
        for at in _sample_fields(xmap, permutation):
            struct.pack_into("<i", data, at, seen[key])
    # (phase DCA: the menus' A/B/X/Y text icon colours and the System Link description as the container's TAGS section
    # has them: --dc-menu-art changes them there (ui.map's); without it they are the map's own and nothing changes)
    tags_section = container_format.read(dcm).sections.get(b"TAGS")
    icon_words = menu_art.edits_from_container(xmap, data, tags_section.payload) if tags_section else 0
    tag_data = bytes(data[xmap.tag_data_offset:xmap.tag_data_offset + xmap.tag_data_size])
    tag_at = place(tag_data)
    out.extend(bytes(-len(out) % SECTOR))
    struct.pack_into("<I", out, 8, len(out))
    struct.pack_into("<i", out, 0x10, tag_at)

    patched = bytearray(dcm)
    struct.pack_into("<I", patched, CONTAINER_XBOX_FILE_LENGTH, len(out))
    report = {"before": len(map_bytes), "after": len(out), "bsps": len(bsp_refs),
              "bitmaps_kept": [len(kept_pixels), moved_bitmaps], "samples_kept": [len(seen), moved_samples],
              "menu_art_edits": icon_words}
    return bytes(out), bytes(patched), report


def _xmap(map_bytes: bytes):
    from pathlib import Path
    return XboxMap(Path("strip"), data=map_bytes)


def _bitmap_element(xmap, bitmap) -> int:
    tag = xmap.tags[bitmap.tag_index]
    return xmap.block(tag.offset + BITMAP_GROUP_BITMAPS_OFFSET, BITMAP_DATA_SIZE)[bitmap.bitmap_index]


def _sample_fields(xmap, permutation) -> list:
    """the file offsets of the samples' offset field of every permutation sharing these samples' tag position"""
    from .xbox_sounds import PERMUTATION_SIZE, PITCH_RANGE_SIZE
    tag = xmap.tags[permutation.tag_index]
    pitch_range = xmap.block(tag.offset + 152, PITCH_RANGE_SIZE)[permutation.pitch_range]
    return [xmap.block(pitch_range + 60, PERMUTATION_SIZE)[permutation.index] + SOUND_SAMPLES_OFFSET]


def main(args) -> None:
    map_bytes = args.map.read_bytes()
    dcm = args.container.read_bytes()
    if args.keep:
        # (the bisecting switch, make_disc.sh's MAP_STRIP=0: the map as the trim wrote it, the container's length its)
        patched = bytearray(dcm)
        struct.pack_into("<I", patched, CONTAINER_XBOX_FILE_LENGTH, len(map_bytes))
        args.container.write_bytes(patched)
        args.output.write_bytes(map_bytes)
        print(f"strip: {args.output.name}: kept whole ({len(map_bytes):,} bytes)")
        return
    out, patched, report = strip(map_bytes, dcm)
    args.container.write_bytes(patched)
    args.output.write_bytes(out)
    print(f"strip: {args.output.name}: {report['before']:,} -> {report['after']:,} bytes "
          f"({(report['before'] - report['after']) / 1048576:.1f} MB left out; {report['bsps']} BSPs; kept for what the "
          f"container lacks: {report['bitmaps_kept'][0]} bitmaps, {report['bitmaps_kept'][1]:,} bytes, "
          f"{report['samples_kept'][0]} samples, {report['samples_kept'][1]:,} bytes)")

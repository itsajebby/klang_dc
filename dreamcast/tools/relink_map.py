#!/usr/bin/env python3
"""Relink an unpacked Xbox Halo map's tag data to the Dreamcast's tag cache.

    relink_map.py MAP

An Xbox map's tag data is read whole into the tag cache, and the pointers in
it are absolute: linked to the Xbox's tag cache at 0x803A6000 (OpenCE keeps
its tag cache there). Each structure BSP is linked to its own place at the
top of that 22 MB cache, where it is read when it is loaded (its scenario
reference's base_address). The Dreamcast's RAM is at 0x8C000000, so its tag
cache is elsewhere and smaller (dreamcast/include/halo_port_capacity.h).
This moves the tag data to the Dreamcast's tag cache, and each BSP to the
top of it, and rewrites every pointer in the tag data and the BSPs, in
place.

The pointers are the ones the schemas name (convert_map/tag_rebuild.py, a
rebuild with nothing taken out): a word is not taken for one by its value
alone, so vertex data and animation frames that look like addresses are
left as they are. The map's header records that it was relinked
(reserved18), so the tool does not move it twice.
"""

import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from convert_map import tag_walk  # noqa: E402
from convert_map.plugins.trim import link, trimmed_map  # noqa: E402
from convert_map.tag_rebuild import Rebuild  # noqa: E402
from convert_map.xbox_map import XBOX_TAG_CACHE, XboxMap, capacity_value, tag_cache_base  # noqa: E402

RELINKED_MARK = b"DCRL"  # in the header's reserved18


def relink(data: bytearray, name: str = "map", tag_cache_size: int | None = None) -> str:
    """relinks an unpacked Xbox map in memory (the header's mark is set);
    what it did, said in a line. dreamcast/tools/convert_map does the same
    to a map it is given unrelinked. (tag_cache_size: a tag cache of
    another size, for a test of a map that doesn't fit the port's.)"""
    tag_cache_size = tag_cache_size or capacity_value("HALO_PORT_TAG_CACHE_SIZE")
    tag_cache = tag_cache_base(tag_cache_size)
    signature, version, file_length = struct.unpack_from("<III", data, 0)
    if signature != 0x68656164 or len(data) != file_length:
        raise ValueError(f"{name}: not an unpacked Xbox cache file")
    if data[0x18:0x1C] == RELINKED_MARK:
        return f"{name}: already relinked"

    xmap = XboxMap(Path(name), data)
    walk = tag_walk.walk(xmap)
    sizes = [region.size for region in walk.regions]
    if sizes[0] > tag_cache_size:
        raise ValueError(f"{name}: {sizes[0]:#x} bytes of tag data do not fit the {tag_cache_size:#x} byte tag cache")
    bases = link(xmap, walk, sizes, tag_cache, tag_cache_size)
    if bases[0] == XBOX_TAG_CACHE or min(bases[1:], default=tag_cache + tag_cache_size) < tag_cache + sizes[0]:
        raise ValueError(f"{name}: the tag data and its largest BSP ({max(sizes[1:]):#x} bytes) "
                         "do not fit the tag cache")
    rebuild = Rebuild(xmap, walk)
    built = rebuild.build(lambda index, size: bases[index])
    data[:] = trimmed_map(xmap, walk, built)
    return (f"{name}: tag data at {tag_cache:#x}, {len(sizes) - 1} BSPs at the top of the tag cache; "
            f"{built.moved} pointers moved ({len(rebuild.stray)} not named by the schemas, "
            f"{len(rebuild.look_alikes)} look-alikes left)")


def main() -> None:
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    path = Path(sys.argv[1])
    data = bytearray(path.read_bytes())
    try:
        message = relink(data, str(path))
    except ValueError as error:
        sys.exit(str(error))
    if not message.endswith("already relinked"):
        path.write_bytes(bytes(data))
    print(message)


if __name__ == "__main__":
    main()

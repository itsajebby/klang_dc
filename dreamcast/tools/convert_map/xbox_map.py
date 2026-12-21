"""An unpacked Xbox Halo map, read for the converter's plug-ins.

An unpacked map (unpack_map.py) is the 0x800-byte cache file header and
everything after it, as the Xbox's hard disk holds it. Its tag data begins
with a cache_file_tag_header whose pointers are absolute: linked to the
Xbox's tag cache at 0x803A6000, or to the Dreamcast's once relink_map.py
has moved it (the header's reserved18 then says "DCRL"). A tag instance is
0x20 bytes: group tag, two parent groups, its datum (salt << 16 | index),
its name's address and its data's address.
"""

import os
import re
import struct
from dataclasses import dataclass
from pathlib import Path

HEADER_SIZE = 0x800
HEAD, FOOT = 0x68656164, 0x666F6F74  # 'head', 'foot'
XBOX_TAG_CACHE = 0x803A6000
RELINKED_MARK = b"DCRL"
TAG_INSTANCE_SIZE = 0x20
# (the tag data's header: the tag instances' pointer, the scenario, the checksum, the count, ...; the instances follow it)
TAG_DATA_HEADER_SIZE = 0x24
SCENARIO_STRUCTURE_BSPS_OFFSET = 0x5A4
STRUCTURE_BSP_REFERENCE_SIZE = 0x20

TOOLS_DIR = Path(__file__).resolve().parent.parent
CAPACITY_HEADER = TOOLS_DIR.parent / "include/halo_port_capacity.h"


def capacity_value(name: str) -> int:
    """a value of halo_port_capacity.h, the build's own where it has one, as
    make_disc.sh says in the environment: build.py --network's (its
    HALO_DC_NETWORK_ one) when HALO_DC_NETWORK is set, otherwise the disc's,
    HALO_DC_DISC's (build.py --disc: its HALO_DC_CAMPAIGN_ or
    HALO_DC_MULTIPLAYER_ one; multiplayer when unset). The fixed regions'
    addresses are computed, not defined: tag_cache_base"""
    if name in ("HALO_PORT_TAG_CACHE_BASE_ADDRESS", "HALO_PORT_GAME_STATE_BASE_ADDRESS", "HALO_DC_FIXED_BASE"):
        raise ValueError(f"{name}: computed from the tag cache's size (tag_cache_base)")
    text = CAPACITY_HEADER.read_text()
    prefix = "HALO_DC_NETWORK_" if os.environ.get("HALO_DC_NETWORK") else \
        f"HALO_DC_{(os.environ.get('HALO_DC_DISC') or 'multiplayer').upper()}_"
    own = re.search(rf"^#define {prefix}{re.sub('^HALO_(DC|PORT)_', '', name)} (0x[0-9A-Fa-f]+)", text, re.M)
    if own:
        return int(own.group(1), 16)
    return int(re.search(rf"^#define {name} (0x[0-9A-Fa-f]+)", text, re.M).group(1), 16)


def tag_cache_base(size: int) -> int:
    """the address a tag cache of this size is linked to: at the top of RAM,
    HALO_DC_FIXED_TOP less its size, whatever the program (phase DISC2: the
    split-screen and network programs share one set of maps;
    halo_port_capacity.h). convert_raised.py raises the top for a
    --ram32-layout build"""
    return capacity_value("HALO_DC_FIXED_TOP") - size


def group_tag(name: str) -> int:
    return struct.unpack(">I", name.encode("latin-1"))[0]


def group_name(tag: int) -> str:
    return struct.pack(">I", tag).decode("latin-1")


@dataclass
class TagInstance:
    index: int        # in the tag instance table
    datum: int        # salt << 16 | index, as the game's tag_index holds it
    group: int
    name: str
    address: int      # of its data, as linked
    offset: int       # of its data in the file

    @property
    def salt(self) -> int:
        return (self.datum >> 16) & 0xFFFF


MAP_TYPE_CAMPAIGN, MAP_TYPE_MULTIPLAYER, MAP_TYPE_MENU = 0, 1, 2


@dataclass
class StructureBsp:
    file_offset: int
    size: int
    address: int


class XboxMap:
    def __init__(self, path: Path, data: bytes | bytearray | None = None, tag_base: int | None = None):
        self.path = Path(path)
        self.data = bytes(data) if data is not None else self.path.read_bytes()
        d = self.data
        signature, self.version, self.file_length = struct.unpack_from("<III", d, 0)
        self.tag_data_offset, self.tag_data_size = struct.unpack_from("<ii", d, 0x10)
        if signature != HEAD or self.file_length != len(d):
            raise ValueError(f"{self.path}: not an unpacked Xbox cache file (unpack_map.py makes one)")
        self.name = d[0x20:0x40].split(b"\0")[0].decode("latin-1")
        # (the cache header's map type: MAP_TYPE_CAMPAIGN, _MULTIPLAYER or _MENU)
        self.map_type = struct.unpack_from("<H", d, 0x60)[0]
        self.relinked = d[0x18:0x1C] == RELINKED_MARK
        instances, self.scenario_index, self.tag_checksum, tag_count = struct.unpack_from("<IiIi", d, self.tag_data_offset)
        # (a relinked map's address, from its tag instances' pointer, which follows the tag data's 0x24-byte header:
        # the tag cache's address depends on its size since DISC2, which the map need not be told again)
        self.tag_base = tag_base if tag_base is not None else (
            instances - TAG_DATA_HEADER_SIZE if self.relinked else XBOX_TAG_CACHE)
        self.tags = []
        for index in range(tag_count):
            group, _, _, datum, name_address, address = struct.unpack_from(
                "<IIIiII", d, self.offset(instances) + index * TAG_INSTANCE_SIZE)
            name = self.string(name_address) if self.contains(name_address) else ""
            offset = self.offset(address) if self.contains(address) else -1
            self.tags.append(TagInstance(index, datum & 0xFFFFFFFF, group, name, address, offset))

    # ---------- addresses

    def contains(self, address: int, size: int = 1) -> bool:
        return self.tag_base <= address and address + size <= self.tag_base + self.tag_data_size

    def offset(self, address: int) -> int:
        """the file offset of a tag data address"""
        if not self.contains(address):
            raise ValueError(f"{self.path}: {address:#010x} is outside the tag data")
        return self.tag_data_offset + address - self.tag_base

    def string(self, address: int) -> str:
        start = self.offset(address)
        return self.data[start:self.data.index(b"\0", start)].decode("latin-1")

    def unpack(self, fmt: str, offset: int):
        return struct.unpack_from("<" + fmt, self.data, offset)

    def block(self, offset: int, element_size: int) -> list:
        """the file offsets of a tag block's elements (its count and address at offset)"""
        count, address = self.unpack("iI", offset)
        if count <= 0:
            return []
        start = self.offset(address)
        if not self.contains(address, count * element_size):
            raise ValueError(f"{self.path}: a block of {count} at {address:#010x} runs past the tag data")
        return [start + index * element_size for index in range(count)]

    def tags_of(self, group: str) -> list:
        tag = group_tag(group)
        return [instance for instance in self.tags if instance.group == tag and instance.offset >= 0]

    # ---------- the scenario's structure BSPs

    def structure_bsps(self) -> list:
        scenario = self.tags[self.scenario_index & 0xFFFF]
        result = []
        for offset in self.block(scenario.offset + SCENARIO_STRUCTURE_BSPS_OFFSET, STRUCTURE_BSP_REFERENCE_SIZE):
            file_offset, size, address = self.unpack("iiI", offset)
            result.append(StructureBsp(file_offset, size, address))
        return result

"""The Dreamcast map container (FORMAT.md): a header, a table of sections
(one a plug-in), and the sections, each 32-byte aligned. Little-endian."""

import struct
import zlib
from dataclasses import dataclass

MAGIC = b"DCMP"
VERSION_MAJOR, VERSION_MINOR = 1, 0
ALIGNMENT = 32
HEADER = struct.Struct("<4sHHIIIIII")          # 32 bytes
SECTION = struct.Struct("<4sIIIIIII")          # 32 bytes
FLAG_TAGS_RELINKED = 1


def align(value: int, alignment: int = ALIGNMENT) -> int:
    return -(-value // alignment) * alignment


def pad(data: bytes | bytearray, alignment: int = ALIGNMENT) -> bytes:
    return bytes(data) + bytes(align(len(data), alignment) - len(data))


@dataclass
class Section:
    id: bytes            # four characters
    version: int         # the plug-in's own format version
    payload: bytes
    count: int = 0       # the plug-in's entries
    flags: int = 0
    offset: int = 0      # filled in as it is written or read


def write(sections: list, tag_checksum: int, xbox_file_length: int, flags: int) -> bytes:
    table_offset = HEADER.size
    offset = align(table_offset + SECTION.size * len(sections))
    for section in sections:
        section.offset = offset
        offset = align(offset + len(section.payload))
    file_size = offset
    out = bytearray(HEADER.pack(MAGIC, VERSION_MAJOR, VERSION_MINOR, len(sections), table_offset, file_size,
                                tag_checksum, xbox_file_length, flags))
    for section in sections:
        out += SECTION.pack(section.id, section.version, section.offset, len(section.payload), section.count,
                            section.flags, zlib.crc32(section.payload), 0)
    for section in sections:
        out += bytes(section.offset - len(out))
        out += section.payload
    out += bytes(file_size - len(out))
    return bytes(out)


@dataclass
class Container:
    version: tuple
    tag_checksum: int
    xbox_file_length: int
    flags: int
    sections: dict       # id -> Section
    data: bytes


def read(data: bytes) -> Container:
    magic, major, minor, count, table_offset, file_size, checksum, xbox_length, flags = HEADER.unpack_from(data, 0)
    if magic != MAGIC:
        raise ValueError("not a Dreamcast map container")
    if major != VERSION_MAJOR:
        raise ValueError(f"container version {major}.{minor}; this reads {VERSION_MAJOR}.x")
    if file_size != len(data):
        raise ValueError(f"container is {len(data)} bytes; its header says {file_size}")
    sections = {}
    for index in range(count):
        ident, version, offset, size, entries, section_flags, crc, _ = SECTION.unpack_from(
            data, table_offset + index * SECTION.size)
        payload = data[offset:offset + size]
        if offset % ALIGNMENT or zlib.crc32(payload) != crc:
            raise ValueError(f"section {ident!r}: misaligned or its CRC does not match")
        sections[ident] = Section(ident, version, payload, entries, section_flags, offset)
    return Container((major, minor), checksum, xbox_length, flags, sections, data)

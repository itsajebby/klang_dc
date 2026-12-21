"""The map stamp (an internal note, "The base disc"): what a map was made with, in 32 bytes.

A dcload base disc holds maps made once; the programs sent over the network are built later. The
stamp says whether a program's maps are the disc's. The converter writes it into every container
(a section `STMP`, 32 bytes, no change to the header or the section table: a reader that does not
know the id skips it, FORMAT.md), the game compares it at boot (dc_dcmap.c, `--dcload-console`
builds with `--dcload-stamp`), and `dcload_run.py` compares it before sending.

Eight little-endian u32 words:

| word | field |
|---|---|
| 0 | stamp format (1) |
| 1 | the combined stamp: CRC-32 of words 2 to 7 |
| 2 | the trim arguments (CRC-32 of the words, in order, one space between) |
| 3 | the convert arguments (the same, less `--jobs N`, which does not change the output) |
| 4 | the converter's sources (first 4 bytes of a SHA-256 over the files below) |
| 5 | the tag cache size the maps are relinked to |
| 6 | the container version (major << 16 | minor) |
| 7 | the script nodes the trim leaves (TRIM_SCRIPT_NODES) |

Its text form, which the program carries and the disc's STAMP file holds, is the words 1 to 7 in
hex, a dash between: `COMBINED-TRIM-CONVERT-SOURCES-CACHE-VERSION-NODES`.

The sources: every `.py` under convert_map, unpack_map.py, relink_map.py and the host tools' C files
(the material compiler). A change to any of them is a new stamp, even a comment. That alone does not
remake the base disc: validity follows the converter's OUTPUT (an internal note, "When the converter
changes"). `dcload_base.py verify` converts the reference maps with the converter as it is and compares their
bytes (every section but this one) with what the disc holds; when they are the same the new sources are
recorded as equivalent and programs are built with the disc's own stamp (`dcload_base.py program_stamp`).
Only an edit that changes the reference maps' bytes, or a trim argument, the tag cache size or the container
version, means a new disc.
"""

import hashlib
import re
import struct
import zlib
from pathlib import Path

from . import container

SECTION_ID = b"STMP"
SECTION_VERSION = 1
FIELDS = ("trim arguments", "convert arguments", "converter sources", "tag cache size", "container version",
          "script nodes")
TOOLS = Path(__file__).resolve().parent.parent
MARKER = "HALO-MAP-STAMP:"


def normal(arguments: str, drop_jobs: bool = False) -> str:
    """the arguments as words, one space between (and without --jobs N for the convert arguments)"""
    words = (arguments or "").split()
    if drop_jobs:
        kept, skip = [], False
        for word in words:
            if skip:
                skip = False
            elif word == "--jobs":
                skip = True
            elif not word.startswith("--jobs="):
                kept.append(word)
        words = kept
    return " ".join(words)


def crc(text: str) -> int:
    return zlib.crc32(text.encode()) & 0xFFFFFFFF


def sources_digest() -> int:
    files = sorted((TOOLS / "convert_map").rglob("*.py"))
    files += [TOOLS / "unpack_map.py", TOOLS / "relink_map.py"] + sorted((TOOLS / "host").glob("*.c"))
    digest = hashlib.sha256()
    for path in files:
        if "__pycache__" in path.parts or not path.is_file():
            continue
        digest.update(path.relative_to(TOOLS).as_posix().encode() + b"\0")
        digest.update(path.read_bytes() + b"\0")
    return struct.unpack("<I", digest.digest()[:4])[0]


def words(trim_args: str, convert_args: str, tag_cache_size: int, script_nodes: int = 256) -> list:
    """the eight words"""
    rest = [crc(normal(trim_args)), crc(normal(convert_args, True)), sources_digest(), tag_cache_size & 0xFFFFFFFF,
            container.VERSION_MAJOR << 16 | container.VERSION_MINOR, script_nodes]
    combined = zlib.crc32(struct.pack("<6I", *rest)) & 0xFFFFFFFF
    return [SECTION_VERSION, combined] + rest


def payload(trim_args: str, convert_args: str, tag_cache_size: int, script_nodes: int = 256) -> bytes:
    return struct.pack("<8I", *words(trim_args, convert_args, tag_cache_size, script_nodes))


def text_of(word_list: list) -> str:
    return "-".join(f"{word:08x}" for word in word_list[1:])


def text(trim_args: str, convert_args: str, tag_cache_size: int, script_nodes: int = 256) -> str:
    return text_of(words(trim_args, convert_args, tag_cache_size, script_nodes))


def parse(stamp_text: str) -> list:
    """the text form back to the eight words (format 1)"""
    parts = stamp_text.strip().split("-")
    if len(parts) != 7 or not all(re.fullmatch(r"[0-9a-f]{8}", part) for part in parts):
        raise ValueError(f"not a map stamp: {stamp_text!r}")
    return [SECTION_VERSION] + [int(part, 16) for part in parts]


def of_container(data: bytes) -> list | None:
    """a container's stamp words, or None when it has none"""
    found = container.read(data).sections.get(SECTION_ID)
    if not found or len(found.payload) < 32:
        return None
    return list(struct.unpack_from("<8I", found.payload))


def differences(have: list, want: list) -> list:
    """what differs between two stamps, by name (empty when they are the same)"""
    if have[1] == want[1]:
        return []
    return [f"{name} ({have[2 + index]:08x} on the disc, {want[2 + index]:08x} in the program)"
            for index, name in enumerate(FIELDS) if have[2 + index] != want[2 + index]]

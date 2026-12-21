#!/usr/bin/env python3
"""Unpack Xbox Halo maps as the Xbox does when it copies one from the DVD to
its hard disk: the Dreamcast reads its maps unpacked from the disc
(game/source/cache/cache_files_windows.c).

    unpack_map.py DESTINATION MAP...

An Xbox map is a 0x800-byte header and one zlib stream of the rest; the
unpacked file is the header and the stream's contents, as long as the
header's file_length says.
"""

import struct
import sys
import zlib
from pathlib import Path

HEADER_SIZE = 0x800
HEAD = 0x68656164


def unpack(source: Path, destination: Path) -> int:
    with open(source, "rb") as packed:
        header = packed.read(HEADER_SIZE)
        signature, version, file_length = struct.unpack_from("<III", header, 0)
        if len(header) != HEADER_SIZE or signature != HEAD:
            sys.exit(f"{source}: not an Xbox cache file")
        inflater = zlib.decompressobj()
        written = HEADER_SIZE
        with open(destination, "wb") as out:
            out.write(header)
            while True:
                chunk = packed.read(1 << 22)
                if not chunk:
                    break
                data = inflater.decompress(chunk)
                out.write(data)
                written += len(data)
            data = inflater.flush()
            out.write(data)
            written += len(data)
    if written != file_length:
        destination.unlink()
        sys.exit(f"{source}: unpacked to {written:#x} bytes, not the header's {file_length:#x}")
    return written


def main() -> None:
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    destination = Path(sys.argv[1])
    destination.mkdir(parents=True, exist_ok=True)
    for name in sys.argv[2:]:
        source = Path(name)
        size = unpack(source, destination / source.name)
        print(f"{size:12d}  {destination / source.name}")


if __name__ == "__main__":
    main()

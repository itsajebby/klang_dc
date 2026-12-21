"""An Xbox disc image's files (XDVDFS), read in place: standard library only.

The images read:
  - an XISO (extract-xiso's, or any image whose file system starts at the image's start: *.iso, *.xiso, *.xiso.iso);
  - a full disc dump (redump's .iso, about 7.3 GB): the game partition at its XGD1 offset (0x18300000; Halo is an
    XGD1 disc), or XGD2's / XGD3's for another game's image (then the version check refuses it).

XDVDFS: 2048-byte sectors; the volume descriptor in sector 32 of the partition ("MICROSOFT*XBOX*MEDIA", the root
directory's sector and size); a directory is a table of entries in a binary tree (left and right offsets in 4-byte
units within the table, the file's sector and size, its attributes, its name), entries never crossing a sector, the
rest of a sector padded with 0xFF.
"""

import os
import struct

SECTOR = 2048
MAGIC = b"MICROSOFT*XBOX*MEDIA"
# (where the game partition starts in a full dump: XGD1, XGD2, XGD3; 0 for an XISO)
PARTITIONS = (0, 0x18300000, 0xFD90000, 0x2080000)
DIRECTORY = 0x10


class NotXbox(Exception):
    """the file is not an Xbox disc image this reader knows"""


class Image:
    def __init__(self, path):
        self.path = os.fspath(path)
        self.handle = open(self.path, "rb")
        self.size = os.fstat(self.handle.fileno()).st_size
        self.base = None
        for base in PARTITIONS:
            if base + 33 * SECTOR > self.size:
                continue
            head = self.read_at(base + 32 * SECTOR, SECTOR)
            if head[:20] == MAGIC and head[0x7EC:0x7EC + 20] == MAGIC:
                self.base = base
                self.root_sector, self.root_size = struct.unpack_from("<II", head, 20)
                break
        if self.base is None:
            self.handle.close()
            raise NotXbox(f"{self.path} is not an Xbox disc image (no XDVDFS volume at any known place)")

    def close(self):
        self.handle.close()

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    def read_at(self, offset: int, size: int) -> bytes:
        self.handle.seek(offset)
        return self.handle.read(size)

    def listing(self, sector: int, size: int) -> dict:
        """a directory's entries: {name: (sector, size, is_directory)}"""
        if size == 0:
            return {}
        table = self.read_at(self.base + sector * SECTOR, size)
        found, pending, seen = {}, [0], set()
        while pending:
            at = pending.pop()
            if at in seen or at + 14 > len(table):
                continue
            seen.add(at)
            left, right, start, length, attributes, name_length = struct.unpack_from("<HHIIBB", table, at)
            if left == 0xFFFF and right == 0xFFFF:
                continue                                   # (padding)
            name = table[at + 14:at + 14 + name_length].decode("latin-1")
            found[name] = (start, length, bool(attributes & DIRECTORY))
            for child in (left, right):
                if child and child != 0xFFFF:
                    pending.append(child * 4)
        return found

    def find(self, path: str):
        """(sector, size, is_directory) of a path like "maps/bloodgulch.map" (any case), or None"""
        sector, size, directory = self.root_sector, self.root_size, True
        for part in [p for p in path.replace("\\", "/").split("/") if p]:
            if not directory:
                return None
            entries = {name.lower(): value for name, value in self.listing(sector, size).items()}
            if part.lower() not in entries:
                return None
            sector, size, directory = entries[part.lower()]
        return sector, size, directory

    def files(self, path: str) -> dict:
        """a directory's files: {name: (sector, size)}"""
        found = self.find(path)
        if not found or not found[2]:
            return {}
        return {name: (s, n) for name, (s, n, d) in self.listing(found[0], found[1]).items() if not d}

    def copy(self, sector: int, size: int, destination, progress=None) -> None:
        """a file's bytes to destination (progress(bytes_done) now and then)"""
        offset = self.base + sector * SECTOR
        if offset + size > self.size:
            raise NotXbox(f"{self.path} is cut short: a file runs past the image's end (an incomplete dump?)")
        done = 0
        self.handle.seek(offset)
        with open(destination, "wb") as out:
            while done < size:
                block = self.handle.read(min(1 << 22, size - done))
                if not block:
                    raise NotXbox(f"{self.path}: read failed at {offset + done}")
                out.write(block)
                done += len(block)
                if progress:
                    progress(done)

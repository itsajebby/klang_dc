"""A map's tag data and structure BSPs rebuilt with ranges dropped or
replaced, every pointer fixed, and linked to a new tag cache.

A relink that moves the tag data whole and finds pointers by value (every
aligned word inside the tag data's or a BSP's range, as relink_map.py did)
cannot take bytes out (nothing says which words point into them), and it
moves words that only look like pointers: in bloodgulch, 4,429 words of model vertex data,
386 of BSP vertex data and 248 of animation frames fall in the Xbox tag
cache's range and would be rewritten. This rebuild knows each pointer from
the schemas instead (tag_walk.py):

- every block's, data's and reference name's address, the header's, the tag
  table's and the vertex buffers' (the schemas' and the walk's own);
- the words inside a root or block element that point into the map but
  aren't a field the schemas list (a model part's vertex_buffer, a
  scenario's structure BSP address, a block the game never reads): found
  by value, but only in structures;
- the words inside the bytes the schemas leave out (the blocks the game
  never reads), also by value.
Words in a data's bytes, in vertex and index data and in the buffer
objects' bookkeeping are never pointers.

A plug-in asks for edits (drop, replace, patch) by offsets in the original
regions; build() lays the kept bytes out again, each piece where its offset
modulo 4 was, and rewrites every pointer to where its target went. With no
edits, it is relink_map.py's relink.

New bytes (insert) go in before the kept bytes at an original offset: a
structure the map hasn't (a model's far geometry, its parts and buffers:
tiers.py), whose pointers the plug-in names, each aimed at an original
offset or at new bytes; and a pointer of the map's may be aimed at new
bytes (retarget).
"""

import bisect
import struct
from dataclasses import dataclass, field

from .tag_walk import Walk, classify_gaps, coverage

# each kept piece keeps its offset modulo this: words stay aligned, and an
# array an element was dropped from stays contiguous
ALIGNMENT = 4


@dataclass
class Piece:
    start: int            # in the original region
    end: int
    new_start: int = 0
    data: bytes = None    # a replacement's bytes (None: the original's)


@dataclass(eq=False)
class Insert:
    region: int
    at: int               # in the original region: the new bytes go before what was there
    data: bytearray
    pointers: list        # (offset in data, target): ("map", region, offset) or (Insert, offset in its data)
    alignment: int = 4
    new_start: int = 0


@dataclass
class Built:
    regions: list         # bytes of each region, rebuilt
    bases: list           # each region's new base address
    pieces: list          # per region, its pieces (for the checker)
    moved: int = 0        # pointers rewritten
    value_pointers: dict = field(default_factory=dict)   # what the by-value pointers were, by where


class Rebuild:
    def __init__(self, xmap, walk: Walk):
        self.xmap, self.walk = xmap, walk
        self.regions = walk.regions
        self.dropped = {region.index: [] for region in self.regions}
        self.replaced = {region.index: {} for region in self.regions}   # start -> (end, bytes)
        self.patches = {}                                               # (region, offset) -> bytes
        self.log = []                                                   # what each edit was, for the report
        self.snap = set()      # pointers that, aimed at dropped bytes, move to the next kept ones (an array's start)
        self.retargets = {}    # (region, offset) -> (region, offset) or (Insert, offset): a pointer aimed elsewhere
        self.inserted = {region.index: [] for region in self.regions}
        self.cover = coverage(walk)
        self.gaps = classify_gaps(walk, self.cover)
        self.pointers = self._pointer_set()
        # (phase CPF, campaign_pieces.py: the order the kept bytes are laid out in. None keeps the map's own order,
        # as every multiplayer conversion does; else a function of (region index, Piece) -> a sort key, or None for
        # a region kept in order, and class_alignment {key[0]: alignment} where the key's first item changes)
        self.layout = None
        self.class_alignment = {}

    # ---------- which words are pointers

    def _pointer_set(self) -> set:
        walk = self.walk
        never = {region.index: [] for region in self.regions}       # ranges where no word is a pointer
        structures = {region.index: [] for region in self.regions}  # ranges whose stray pointers count
        for claim in walk.claims:
            if claim.kind in ("data", "names"):
                never[claim.region].append((claim.offset, claim.offset + claim.size))
            elif claim.kind == "buffers":
                never[claim.region].append((claim.offset, claim.offset + claim.size))
            elif claim.kind in ("root", "block", "header", "table"):
                structures[claim.region].append((claim.offset, claim.offset + claim.size))
        for region, rows in self.gaps.items():
            for start, end, kind in rows:
                (structures if kind == "unread" else never)[region].append((start, end))
        def union(ranges):
            merged = []
            for start, end in sorted(ranges):
                if merged and start <= merged[-1][1]:
                    merged[-1][1] = max(merged[-1][1], end)
                else:
                    merged.append([start, end])
            return [tuple(r) for r in merged]

        sorted_never = {r: union(v) for r, v in never.items()}
        sorted_structures = {r: union(v) for r, v in structures.items()}

        def inside(ranges, offset):
            index = bisect.bisect_right(ranges, (offset, 1 << 62)) - 1
            return index >= 0 and ranges[index][0] <= offset < ranges[index][1]

        # a stray word is taken for a pointer if it points into the bytes the
        # schemas leave out (a block the game never reads, the meters' tags),
        # at a name, or if it is one of the pointer fields the schemas don't
        # list: a model part's triangle and vertex buffers (their data's
        # base_address and their buffer object, hardware_format), a BSP
        # material's two vertex buffers'
        names = {(claim.region, claim.offset) for claim in walk.claims if claim.kind == "names"}
        fields = {("mode", "geometries[].parts[]"): {76, 80, 96, 100},
                  ("sbsp", "lightmaps[].materials[]"): {188, 192, 208, 212}}
        elements = {region.index: [] for region in self.regions}
        for claim in walk.claims:
            if claim.kind == "block" and (claim.group, claim.label) in fields:
                elements[claim.region].append((claim.offset, claim.offset + claim.size, claim))
        for rows in elements.values():
            rows.sort(key=lambda row: row[0])
        unread = {region: union([(s, e) for s, e, kind in rows if kind == "unread"])
                  for region, rows in self.gaps.items()}

        def listed_field(region, offset):
            rows = elements[region]
            index = bisect.bisect_right(rows, offset, key=lambda row: row[0]) - 1
            if index < 0 or not rows[index][0] <= offset < rows[index][1]:
                return False
            claim = rows[index][2]
            return (offset - claim.offset) % claim.element_size in fields[(claim.group, claim.label)]

        # (a pointer is a word at a multiple of 4 in its structure: a word that
        # straddles two elements of 6 bytes, a BSP's nodes', is never one)
        structural = {region.index: [] for region in self.regions}
        for claim in walk.claims:
            if claim.kind in ("root", "block", "header", "table"):
                structural[claim.region].append((claim.offset, claim.offset + claim.size, claim.element_size))
        for rows in structural.values():
            rows.sort()
        structural_starts = {region: [row[0] for row in rows] for region, rows in structural.items()}

        def aligned_in_structure(region, offset):
            rows = structural[region]
            index = bisect.bisect_right(structural_starts[region], offset) - 1
            for row in rows[max(0, index - 64):index + 1]:
                start, end, element = row
                if start <= offset < end and (element % 4 or (offset - start) % (element or 4) % 4):
                    return False
            return True

        out = set(walk.pointers)
        self.stray, self.look_alikes = [], []
        data = self.xmap.data
        for region, offset in walk.value_pointers:
            if inside(sorted_never[region], offset):
                continue
            if not inside(sorted_structures[region], offset) or not aligned_in_structure(region, offset):
                continue
            value = struct.unpack_from("<I", data, self.regions[region].file_offset + offset)[0]
            target = walk.target_of(region, offset, value)
            if target is None:
                continue
            target_offset = value - target.base
            if (inside(unread[target.index], target_offset) or (target.index, target_offset) in names or
                    listed_field(region, offset)):
                out.add((region, offset))
                self.stray.append((region, offset))
            else:
                self.look_alikes.append((region, offset))
        return out

    # ---------- edits

    def drop(self, region: int, start: int, size: int, why: str = "") -> None:
        if size > 0:
            self.dropped[region].append((start, start + size))
            if why:
                self.log.append((why, size))

    def replace(self, region: int, start: int, size: int, data: bytes, why: str = "") -> None:
        """the size bytes at start become data (a data's bytes: pointers to
        its start follow it; nothing may point inside it)"""
        self.replaced[region][start] = (start + size, bytes(data))
        if why:
            self.log.append((why, size - len(data)))

    def patch(self, region: int, offset: int, data: bytes) -> None:
        """bytes written over kept bytes before pointers are fixed; a pointer
        word patched is left as patched"""
        for index in range(0, len(data), 4):
            self.patches[(region, offset + index)] = data[index:index + 4]

    def retarget(self, region: int, offset: int, target_region: int, target_offset: int) -> None:
        """the pointer at offset points at target_offset (in the original
        region) instead of where it pointed: a pointer into bytes a
        replacement takes, moved to the replacement's start. target_region
        may be an Insert: the pointer aims at its new bytes"""
        self.retargets[(region, offset)] = (target_region, target_offset)

    def insert(self, region: int, at: int, data: bytes, pointers=(), alignment: int = 4, why: str = "") -> Insert:
        """new bytes before the original's at offset at (its length a
        multiple of 4); pointers: the words in it that point, each at
        ("map", region, offset) or (another Insert, offset in it). Its data
        may be changed until build()"""
        if len(data) % 4 or alignment % 4:
            raise ValueError("an insert's length and alignment must be multiples of 4")
        inserted = Insert(region, at, bytearray(data), list(pointers), alignment)
        self.inserted[region].append(inserted)
        if why:
            self.log.append((why, -len(data)))
        return inserted

    def word(self, region: int, offset: int) -> int:
        patched = self.patches.get((region, offset))
        if patched is not None and len(patched) == 4:
            return struct.unpack("<I", patched)[0]
        r = self.regions[region]
        return struct.unpack_from("<I", self.xmap.data, r.file_offset + offset)[0]

    def descendants(self, claim) -> list:
        """the claims only claim's bytes lead to: those whose pointer lies
        inside it, and theirs"""
        by_pointer = {}
        for other in self.walk.claims:
            if other.pointer:
                by_pointer.setdefault(other.pointer[0], []).append(other)
        out, todo = [], [claim]
        while todo:
            current = todo.pop()
            for other in by_pointer.get(current.region, []):
                if current.offset <= other.pointer[1] < current.offset + current.size and other is not current:
                    out.append(other)
                    todo.append(other)
        return out

    # ---------- the layout

    def _pieces(self, region) -> list:
        cuts = sorted(self.dropped[region.index])
        merged = []
        for start, end in cuts:
            if merged and start <= merged[-1][1]:
                merged[-1][1] = max(merged[-1][1], end)
            else:
                merged.append([start, end])
        replaced = self.replaced[region.index]
        boundaries = []
        position = 0
        for start, end in merged:
            if start > position:
                boundaries.append((position, start))
            position = max(position, end)
        if position < region.size:
            boundaries.append((position, region.size))
        cuts = {insert.at for insert in self.inserted[region.index]}
        for start, (end, _) in replaced.items():
            if any(start < at < end for at in cuts):
                raise ValueError(f"{region.name}+{start:#x}: an insert inside a replacement")
        pieces = []
        for start, end in boundaries:
            # split kept ranges around replacements, and where bytes are inserted
            position = start
            for replace_start in sorted(s for s in replaced if start <= s < end):
                replace_end, data = replaced[replace_start]
                for at in sorted(at for at in cuts if position < at < replace_start):
                    pieces.append(Piece(position, at))
                    position = at
                if replace_start > position:
                    pieces.append(Piece(position, replace_start))
                pieces.append(Piece(replace_start, replace_end, data=data))
                position = replace_end
            for at in sorted(at for at in cuts if position < at < end):
                pieces.append(Piece(position, at))
                position = at
            if position < end:
                pieces.append(Piece(position, end))
        return pieces

    def build(self, bases) -> Built:
        """bases: a function of (region index, new size) -> its new base
        address, called for the tag data (0) first"""
        laid_out, new_bases, all_pieces = [], [], []
        for region in self.regions:
            pieces = self._pieces(region)
            inserts = sorted(self.inserted[region.index], key=lambda insert: insert.at)
            position = 0

            def place(insert):
                nonlocal position
                position += -position % insert.alignment
                insert.new_start = position
                position += len(insert.data)

            order = pieces
            keys = [self.layout(region.index, piece) for piece in pieces] if self.layout is not None else []
            if any(key is not None for key in keys):
                if inserts:
                    raise ValueError(f"{region.name}: a layout with inserted bytes")
                order = [piece for _, piece in sorted(zip(keys, pieces), key=lambda row: row[0])]
                key_of = {id(piece): key for key, piece in zip(keys, pieces)}
            last_class = None
            for piece in order:
                while inserts and inserts[0].at <= piece.start:
                    place(inserts.pop(0))
                if order is not pieces:
                    piece_class = key_of[id(piece)][0]
                    if piece_class != last_class:
                        position += -position % self.class_alignment.get(piece_class, 4)
                        last_class = piece_class
                if piece.data is None:
                    position += (piece.start - position) % ALIGNMENT
                else:
                    position += -position % 4
                piece.new_start = position
                position += len(piece.data) if piece.data is not None else piece.end - piece.start
            for insert in inserts:
                place(insert)
            all_pieces.append(pieces)
            new_bases.append(bases(region.index, position))
            laid_out.append(position)

        starts = [[piece.start for piece in pieces] for pieces in all_pieces]

        def remap(region: int, offset: int, snap: bool = False):
            pieces = all_pieces[region]
            index = bisect.bisect_right(starts[region], offset) - 1
            if snap and (index < 0 or offset >= pieces[index].end) and index + 1 < len(pieces):
                return pieces[index + 1].new_start
            if index < 0:
                return None
            piece = pieces[index]
            if piece.data is not None:
                return piece.new_start if offset == piece.start else None
            if offset < piece.end:
                return piece.new_start + offset - piece.start
            if offset == piece.end:      # an address just past a block (an empty block's)
                return piece.new_start + offset - piece.start
            return None

        out = []
        moved = 0
        problems = []
        for region in self.regions:
            data = bytearray(laid_out[region.index])
            source = self.xmap.data
            for piece in all_pieces[region.index]:
                if piece.data is not None:
                    data[piece.new_start:piece.new_start + len(piece.data)] = piece.data
                else:
                    data[piece.new_start:piece.new_start + piece.end - piece.start] = \
                        source[region.file_offset + piece.start:region.file_offset + piece.end]
            for insert in self.inserted[region.index]:
                data[insert.new_start:insert.new_start + len(insert.data)] = insert.data
                for at, target in insert.pointers:
                    if isinstance(target[0], Insert):
                        new_target = new_bases[target[0].region] + target[0].new_start + target[1]
                    else:
                        found = remap(target[1], target[2])
                        if found is None:
                            problems.append(f"{region.name}: new bytes point at {target[1]}+{target[2]:#x}, "
                                            "which was dropped")
                            continue
                        new_target = new_bases[target[1]] + found
                    struct.pack_into("<I", data, insert.new_start + at, new_target & 0xFFFFFFFF)
                    moved += 1
            for (patch_region, offset), value in self.patches.items():
                if patch_region == region.index:
                    new = remap(region.index, offset)
                    if new is None:
                        problems.append(f"{region.name}+{offset:#x}: a patch of dropped bytes")
                        continue
                    data[new:new + len(value)] = value
            for pointer_region, offset in self.pointers:
                if pointer_region != region.index or (pointer_region, offset) in self.patches:
                    continue
                new = remap(region.index, offset)
                if new is None:
                    continue        # the pointer itself was dropped
                if all_pieces[region.index][bisect.bisect_right(starts[region.index], offset) - 1].data is not None:
                    continue        # inside a replacement's bytes
                value = struct.unpack_from("<I", source, region.file_offset + offset)[0]
                aimed = self.retargets.get((pointer_region, offset))
                if aimed and isinstance(aimed[0], Insert):
                    struct.pack_into("<I", data, new, (new_bases[aimed[0].region] + aimed[0].new_start + aimed[1]) &
                                     0xFFFFFFFF)
                    moved += 1
                    continue
                if (pointer_region, offset) in self.retargets:
                    target_index, target_offset = self.retargets[(pointer_region, offset)]
                    target = self.regions[target_index]
                    value = target.base + target_offset
                else:
                    target = self.walk.target_of(region.index, offset, value)
                if target is None:
                    continue
                new_target = remap(target.index, value - target.base, (pointer_region, offset) in self.snap)
                if new_target is None:
                    problems.append(f"{region.name}+{offset:#x}: points at {value:#010x}, which was dropped")
                    continue
                struct.pack_into("<I", data, new, (new_bases[target.index] + new_target) & 0xFFFFFFFF)
                moved += 1
            out.append(bytes(data))
        if problems:
            raise ValueError(f"{len(problems)} dangling pointers: " + "; ".join(problems[:8]))
        return Built(out, new_bases, all_pieces, moved)

"""The subclusters' surface masks, written by the campaign conversion (phase CM4-M, an internal note
4.1 A1; campaign maps only, `--no-campaign-surface-masks` leaves a map as it was).

Each structure BSP's subcluster names its surfaces as a block of surface indices (a long each, the tag's). The runtime
(structure_visibility.c, subcluster_masks_build) turned them, once a BSP, into (word, bits) masks of the surface flags:
its indices sorted, the ones that are no surface left out, a mask for each 32-surface word named. Here the converter
writes those masks into the subcluster's own block in their place:

    block, `count` longs: [valid] [word|0<<16, bits] ...        count = 1 + 2 * masks

- valid: the surfaces the subcluster names that are surfaces (an index in 0..surface count; duplicates counted, as the
  runtime counted them: subcluster_surfaces[]), the walk's limit check;
- a mask: the 16-bit word index of the surface flags, 16 bits of zero, and the 32 bits of the surfaces it holds (the
  runtime's `struct subcluster_mask`, one an 8-byte pair, ascending words);
- a subcluster with no valid surface has an empty block (count 0).

The tag block stays a tag block, so the rebuild relinks it and the piece cut empties the other clusters' as it empties
them today. The BSP is marked: its first cluster's `unused[0]` (a field the game never reads) holds MARK. A BSP with a
marked reference (glow_bake.py's marks, bits 28-30: the runtime's A/B reads them back) is left as it was, and the
runtime builds its masks as before; so is a BSP with no cluster.

The surfaces one at a time, where the runtime still takes them (a subcluster that could reach the frame's limit, the
structure's surface search), now come in ascending order, not the tag's: the tag's lists are all unsorted (a10 and b30,
every subcluster), the set is the same.
"""

import struct

from . import level_measure as lm

MARK = 0x4D534B31               # 'MSK1'
CLUSTER_MARK_AT = 0x10          # cluster.unused[0]
MARKS = 0x70000000              # glow_bake.py's MARK_* bits on a surface reference
HEADER_COUNT = 0                # a tag block's header: count, address


def encode(references: list, surface_count: int) -> tuple:
    """(the block's bytes, its count in longs) for a subcluster's references"""
    valid = [r for r in references if 0 <= r < surface_count]
    if not valid:
        return b"", 0
    words = {}
    for r in valid:
        words[r >> 5] = words.get(r >> 5, 0) | (1 << (r & 31))
    out = bytearray(struct.pack("<I", len(valid)))
    for word in sorted(words):
        out += struct.pack("<HHI", word, 0, words[word])
    return bytes(out), len(out) // 4


def decode(block: bytes, count: int) -> tuple:
    """(valid surface count, [(word, bits)]) from a written block (count longs)"""
    if count <= 0:
        return 0, []
    valid, = struct.unpack_from("<I", block, 0)
    masks = [struct.unpack_from("<HxxI", block, 4 + 8 * i) for i in range((count - 1) // 2)]
    return valid, masks


def apply(rebuild, log=print) -> dict:
    """the masks into the rebuild's BSPs (replacing each subcluster's surface indices; patches each count and each
    BSP's mark); the report: per BSP, its subclusters, references, masks and bytes before and after"""
    xmap, data = rebuild.xmap, rebuild.xmap.data
    report = {"bsps": []}
    for region in rebuild.regions[1:]:
        reader = lm.Reader(data, region)
        root = lm.bsp_root(data, region)
        surface_count, _ = reader.block(root + lm.SBSP_SURFACES, lm.SURFACE_SIZE)
        cluster_count, cluster_start = reader.block(root + lm.SBSP_CLUSTERS, lm.CLUSTER_SIZE)
        row = {"bsp": region.name, "clusters": cluster_count, "surfaces": surface_count, "masked": False}
        report["bsps"].append(row)
        if not cluster_count:
            row["why"] = "no cluster"
            continue
        subclusters = []
        for c in range(cluster_count):
            count, start = reader.block(cluster_start + c * lm.CLUSTER_SIZE + lm.CLUSTER_SUBCLUSTERS, lm.SUBCLUSTER_SIZE)
            for s in range(count):
                at = start + s * lm.SUBCLUSTER_SIZE + lm.SUBCLUSTER_SURFACES
                refs, refs_at = reader.block(at, 4)
                subclusters.append((at, refs, refs_at))
        marked = False
        for _, refs, refs_at in subclusters:
            if refs and any(r & MARKS for r in struct.unpack_from(f"<{refs}i", data, refs_at) if r > 0):
                marked = True
                break
        if marked:
            row["why"] = "a marked reference"
            log(f"surface masks: {xmap.name} {region.name}: left as it was (a marked reference)")
            continue
        references = before = after = masks = 0
        for at, refs, refs_at in subclusters:
            if not refs:
                continue
            indices = list(struct.unpack_from(f"<{refs}i", data, refs_at))
            block, longs = encode(indices, surface_count)
            references += refs
            before += refs * 4
            after += len(block)
            masks += max(0, (longs - 1) // 2)
            rebuild.replace(region.index, refs_at - region.file_offset, refs * 4, block)
            rebuild.patch(region.index, at - region.file_offset + HEADER_COUNT, struct.pack("<i", longs))
        rebuild.patch(region.index, cluster_start - region.file_offset + CLUSTER_MARK_AT, struct.pack("<I", MARK))
        row.update({"masked": True, "subclusters": len(subclusters), "references": references, "masks": masks,
                    "bytes_before": before, "bytes_after": after})
        log(f"surface masks: {xmap.name} {region.name}: {len(subclusters)} subclusters, {references} references -> "
            f"{masks} masks, {before} -> {after} bytes")
    return report

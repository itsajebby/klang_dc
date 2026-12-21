"""The renderer's per-BSP heap blocks counted per cluster (phase CM3, an internal note).

    python3 -I -m convert_map.renderer_state_measure MAP [--pieces PIECES.json] [--json OUT]

Measurement only. For each structure BSP of a campaign map, per cluster, the inputs of the blocks the runtime builds
from the BSP at its load (each the runtime's own sizing, read from its code):
- the subclusters' surface masks (structure_visibility.c subcluster_masks_build): a mask (word index, 32 bits; 8 bytes)
  for each 32-surface word a subcluster names, a long per subcluster twice, a long per cluster;
- the hidden transparent pieces (dc_transparent_hidden.c th_make): per transparent surface its unit, cluster, sphere,
  triangle count and pane (23 bytes), per unit its views' slots (14 bytes a view) and three words;
- the structure masks (dc_xbox_native.c structure_mask_of): 3 bytes a natively drawn triangle of a block drawn;
- the subclusters' surface references the tag keeps (4 bytes each) and the visibility kernel's portal records
  (dc_visibility.c records_build: 12 bytes a portal vertex, a portal 40, a link 8, a cluster 4).
With --pieces (campaign_pieces.py's --json), each piece's share by its clusters.
"""

import argparse
import json
import struct
import sys
from collections import defaultdict
from pathlib import Path

from . import level_measure as lm
from . import surface_masks
from .tag_walk import Region
from .xbox_map import XboxMap, group_name

TRANSPARENT = {"schi", "scex", "sotr", "swat", "sgla", "smet", "spla"}
TH_SURFACE_BYTES = 23
TH_UNIT_BYTES_A_VIEW = 14
TH_UNIT_WORDS = 7
MASK_BYTES = 8
STRUCTURE_MASK_BYTES = 3


def bsp_counts(xmap, b, bsp):
    data = xmap.data
    region = Region(b + 1, f"bsp {b}", bsp.address, bsp.file_offset, bsp.size)
    reader = lm.Reader(data, region)
    root = lm.bsp_root(data, region)
    # materials: surface ranges and whether transparent
    material_of = {}
    lcount, lstart = reader.block(root + lm.SBSP_LIGHTMAPS, lm.LIGHTMAP_SIZE)
    ranges = []
    for li in range(lcount):
        mcount, mstart = reader.block(lstart + li * lm.LIGHTMAP_SIZE + lm.LIGHTMAP_MATERIALS, lm.MATERIAL_SIZE)
        for mi in range(mcount):
            at = mstart + mi * lm.MATERIAL_SIZE
            group, _, _, datum = struct.unpack_from("<IIIi", data, at)
            first, count = struct.unpack_from("<ii", data, at + lm.MATERIAL_FIRST_SURFACE)
            gname = group_name(group) if group else ""
            if datum != -1 and 0 <= (datum & 0xFFFF) < len(xmap.tags):
                gname = group_name(xmap.tags[datum & 0xFFFF].group)
            vertices, = struct.unpack_from("<i", data, at + lm.MATERIAL_VERTEX_COUNT)
            # (th_make's test: a transparent shader with surfaces and vertices)
            ranges.append((first, count, gname in TRANSPARENT and vertices > 0, gname == "sgla"))
    transparent = set()
    opaque = set()
    glass = set()
    for first, count, t, g in ranges:
        (transparent if t else opaque).update(range(first, first + count))
        if g:
            glass.update(range(first, first + count))
    ccount, cstart = reader.block(root + lm.SBSP_CLUSTERS, lm.CLUSTER_SIZE)
    clusters = []
    # (phase CM4-M: a BSP the campaign conversion marked holds each subcluster's masks in place of its references)
    marked = ccount and struct.unpack_from("<I", data, cstart + surface_masks.CLUSTER_MARK_AT)[0] == surface_masks.MARK
    for c in range(ccount):
        at = cstart + c * lm.CLUSTER_SIZE
        scount, sstart = reader.block(at + lm.CLUSTER_SUBCLUSTERS, lm.SUBCLUSTER_SIZE)
        refs = masks = nonempty = 0
        surfaces = set()
        for s in range(scount):
            rcount, rstart = reader.block(sstart + s * lm.SUBCLUSTER_SIZE + lm.SUBCLUSTER_SURFACES, 4)
            if not rcount:
                continue
            nonempty += 1
            if marked:
                valid, pairs = surface_masks.decode(data[rstart:rstart + rcount * 4], rcount)
                refs += valid
                masks += len(pairs)
                for word, bits in pairs:
                    surfaces.update((word << 5) + b for b in range(32) if bits >> b & 1)
                continue
            idx = struct.unpack_from(f"<{rcount}i", data, rstart)
            refs += rcount
            masks += len({i >> 5 for i in idx if i >= 0})
            surfaces.update(i for i in idx if i >= 0)
        pcount, _ = reader.block(at + 0x5C, 2) if False else (0, None)
        sky, = struct.unpack_from("<h", data, at)
        clusters.append({"subclusters": scount, "references": refs, "masks": masks, "sky": sky, "nonempty": nonempty,
                         "marked": bool(marked),
                         "glass_surfaces": len(surfaces & glass),
                         "_transparent": surfaces & transparent, "_opaque": surfaces & opaque})
    # portals (whole BSP: kept whole in every piece)
    pcount, pstart = reader.block(root + lm.SBSP_CLUSTER_PORTALS, lm.CLUSTER_PORTAL_SIZE)
    vertices = 0
    for p in range(pcount):
        vcount, _ = reader.block(pstart + p * lm.CLUSTER_PORTAL_SIZE + 0x34, 12)
        vertices += vcount
    return clusters, {"portals": pcount, "portal_vertices": vertices}


def block_bytes(cl, views=1, th_surfaces_per_unit=8.8):
    """the heap blocks' bytes for a set of clusters' counts"""
    subs = sum(c["subclusters"] for c in cl)
    masks = sum(c["masks"] for c in cl)
    refs = sum(c["references"] for c in cl)
    ts = len(set().union(*(c["_transparent"] for c in cl))) if cl else 0
    os_ = len(set().union(*(c["_opaque"] for c in cl))) if cl else 0
    units = ts / th_surfaces_per_unit
    return {
        "subcluster_masks": masks * MASK_BYTES + subs * 8 + len(cl) * 4,
        "subcluster_references_tag": refs * 4,
        # (phase CM4-M: what the tag block holds with the converter's masks: a long and 8 bytes a mask a subcluster; the
        # heap then holds a long a cluster)
        "subcluster_masks_tag": masks * MASK_BYTES + sum(c.get("nonempty", 0) for c in cl) * 4,
        "subcluster_masks_in_place_heap": len(cl) * 4,
        "th_static": ts * TH_SURFACE_BYTES + units * 6,
        "th_slots": units * TH_UNIT_BYTES_A_VIEW * views,
        "structure_masks_all": os_ * STRUCTURE_MASK_BYTES,
        "masks": masks, "references": refs, "transparent_surfaces": ts, "opaque_surfaces": os_,
    }


def main(argv=None):
    parser = argparse.ArgumentParser()
    parser.add_argument("map")
    parser.add_argument("--pieces")
    parser.add_argument("--json")
    args = parser.parse_args(argv)
    from .split_measure import load_map
    xmap = load_map(Path(args.map))
    out = {"map": xmap.name, "bsps": []}
    for b, bsp in enumerate(xmap.structure_bsps()):
        clusters, portals = bsp_counts(xmap, b, bsp)
        whole = block_bytes(clusters, views=4)
        out["bsps"].append({"clusters": clusters, "portals": portals, "whole_4_views": whole,
                            "whole_1_view": block_bytes(clusters, views=1),
                            "visibility_records": portals["portal_vertices"] * 12 + portals["portals"] * 49
                            + len(clusters) * 4})
        print(f"bsp {b}: {len(clusters)} clusters, " + ", ".join(
            f"{k} {v}" if k in ("masks", "references", "transparent_surfaces", "opaque_surfaces")
            else f"{k} {v / 1024:.1f} KB" for k, v in whole.items()) + f"; portals {portals}")
    if args.pieces:
        pieces = json.load(open(args.pieces))
        out["pieces"] = pieces_share(out, pieces)
    for bsp in out["bsps"]:
        for c in bsp["clusters"]:
            c.pop("_transparent", None)
            c.pop("_opaque", None)
    if args.json:
        json.dump(out, open(args.json, "w"), indent=1)
    return 0


def pieces_share(out, pieces):
    rows = []
    for p in pieces_list(pieces):
        b, cl = p["bsp"], p["clusters"]
        counts = [out["bsps"][b]["clusters"][c] for c in cl]
        row = {"piece": p["name"], "bsp": b, "clusters": len(cl), "bytes": p.get("bytes"),
               "glass": sum(c["glass_surfaces"] for c in counts), "sky": any(c["sky"] >= 0 for c in counts)}
        row.update(block_bytes(counts, views=1))
        rows.append(row)
    return rows


def pieces_list(pieces):
    """campaign_pieces.py --json's pieces: their BSP, clusters, bytes resident and the budget's fit"""
    for p in pieces["pieces"]:
        yield {"name": f'{p["bsp_name"]} {p["piece"]}', "bsp": p["bsp"], "clusters": p["clusters"],
               "bytes": p["tag_cache"]}


if __name__ == "__main__":
    sys.exit(main())

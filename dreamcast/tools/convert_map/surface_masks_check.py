"""Phase CM4-M's check of the converter's masks against the runtime's own build, mask for mask (no console, no Flycast).

    python3 -I -m convert_map.surface_masks_check BEFORE.map AFTER.map [--json OUT]

BEFORE is a campaign map's trimmed map with its surface indices (`--no-campaign-surface-masks`, or the cache's earlier
trim), AFTER the same map with the masks written. For every BSP, cluster and subcluster the runtime's build
(structure_visibility.c subcluster_masks_build: the indices that are surfaces, sorted, a mask a 32-surface word, the
count of the valid ones) is run on BEFORE's indices, and AFTER's block is read back the way the runtime reads it in place;
the two must be equal, and the marks and the rest of the BSP must be what the writer says. Also checked:
- the tag data's bytes are equal (the step touches the BSPs only);
- the BSPs' other blocks: each cluster's and subcluster's fields but the one block, the surfaces' count;
- the BSP is marked, and BEFORE's is not.
"""

import argparse
import json
import struct
import sys
from pathlib import Path

from . import level_measure as lm
from . import surface_masks
from .tag_walk import Region
from .xbox_map import XboxMap


def runtime_build(refs, surface_count):
    """subcluster_masks_build's result for one subcluster: (valid surfaces, [(word, bits)] ascending)"""
    valid = sorted(r for r in refs if 0 <= r < surface_count)
    masks = []
    for r in valid:
        word = r >> 5
        if not masks or masks[-1][0] != word:
            masks.append([word, 0])
        masks[-1][1] |= 1 << (r & 31)
    return len(valid), [tuple(m) for m in masks]


def bsp_view(xmap, b, bsp):
    data = xmap.data
    region = Region(b + 1, f"bsp {b}", bsp.address, bsp.file_offset, bsp.size)
    reader = lm.Reader(data, region)
    root = lm.bsp_root(data, region)
    surfaces, _ = reader.block(root + lm.SBSP_SURFACES, lm.SURFACE_SIZE)
    ccount, cstart = reader.block(root + lm.SBSP_CLUSTERS, lm.CLUSTER_SIZE)
    return data, reader, root, surfaces, ccount, cstart


def check(before_path: Path, after_path: Path) -> dict:
    before, after = XboxMap(before_path), XboxMap(after_path)
    out = {"bsps": [], "problems": []}
    # (the tag data but the scenario's BSP references, whose sizes and addresses follow the BSPs' new sizes)
    from .xbox_map import SCENARIO_STRUCTURE_BSPS_OFFSET, STRUCTURE_BSP_REFERENCE_SIZE
    scenario = before.tags[before.scenario_index & 0xFFFF]
    skip = [(o - before.tag_data_offset, o - before.tag_data_offset + STRUCTURE_BSP_REFERENCE_SIZE)
            for o in before.block(scenario.offset + SCENARIO_STRUCTURE_BSPS_OFFSET, STRUCTURE_BSP_REFERENCE_SIZE)]
    x = before.data[before.tag_data_offset:before.tag_data_offset + before.tag_data_size]
    y = after.data[after.tag_data_offset:after.tag_data_offset + after.tag_data_size]
    tags_equal = len(x) == len(y) and all(x[a:b] == y[a:b] for a, b in zip([0] + [s[1] for s in skip],
                                                                           [s[0] for s in skip] + [len(x)]))
    out["tag_data_equal"] = tags_equal
    if not tags_equal:
        out["problems"].append("the tag data differs (outside the scenario's BSP references)")
    b_bsps, a_bsps = before.structure_bsps(), after.structure_bsps()
    if len(b_bsps) != len(a_bsps):
        out["problems"].append("a different number of BSPs")
        return out
    for b, (bb, ab) in enumerate(zip(b_bsps, a_bsps)):
        bd, br, _, bsurf, bcc, bcs = bsp_view(before, b, bb)
        ad, ar, _, asurf, acc, acs = bsp_view(after, b, ab)
        row = {"bsp": b, "clusters": bcc, "surfaces": bsurf, "subclusters": 0, "masks": 0, "references": 0,
               "subclusters_differ": 0, "bytes_before": 0, "bytes_after": 0}
        out["bsps"].append(row)
        if (bsurf, bcc) != (asurf, acc):
            out["problems"].append(f"bsp {b}: surfaces or clusters differ ({bsurf}, {bcc}) vs ({asurf}, {acc})")
            continue
        marked = bcc and struct.unpack_from("<I", ad, acs + surface_masks.CLUSTER_MARK_AT)[0] == surface_masks.MARK
        unmarked = bcc and struct.unpack_from("<I", bd, bcs + surface_masks.CLUSTER_MARK_AT)[0] != surface_masks.MARK
        row["marked"], row["before_unmarked"] = bool(marked), bool(unmarked)
        if not marked or not unmarked:
            out["problems"].append(f"bsp {b}: marked {marked}, before unmarked {unmarked}")
            continue
        for c in range(bcc):
            bc = bcs + c * lm.CLUSTER_SIZE
            ac = acs + c * lm.CLUSTER_SIZE
            # (the cluster's own bytes but its mark, the subclusters block's address, and the other blocks' addresses)
            bn, bstart = br.block(bc + lm.CLUSTER_SUBCLUSTERS, lm.SUBCLUSTER_SIZE)
            an, astart = ar.block(ac + lm.CLUSTER_SUBCLUSTERS, lm.SUBCLUSTER_SIZE)
            if bn != an:
                out["problems"].append(f"bsp {b} cluster {c}: {bn} subclusters, then {an}")
                continue
            for s in range(bn):
                row["subclusters"] += 1
                bsub = bstart + s * lm.SUBCLUSTER_SIZE
                asub = astart + s * lm.SUBCLUSTER_SIZE
                if bd[bsub:bsub + lm.SUBCLUSTER_SURFACES] != ad[asub:asub + lm.SUBCLUSTER_SURFACES]:
                    out["problems"].append(f"bsp {b} cluster {c} subcluster {s}: its bounds differ")
                rcount, rstart = br.block(bsub + lm.SUBCLUSTER_SURFACES, 4)
                refs = list(struct.unpack_from(f"<{rcount}i", bd, rstart)) if rcount else []
                expected = runtime_build(refs, bsurf)
                count, = struct.unpack_from("<i", ad, asub + lm.SUBCLUSTER_SURFACES)
                if expected[0] == 0:
                    got = (0, [])
                    if count != 0:
                        got = None
                else:
                    _, address = struct.unpack_from("<iI", ad, asub + lm.SUBCLUSTER_SURFACES)
                    at = ar.at(address, count * 4)
                    got = surface_masks.decode(ad[at:at + count * 4], count) if at is not None and count else None
                row["references"] += rcount
                row["bytes_before"] += rcount * 4
                row["bytes_after"] += max(count, 0) * 4
                row["masks"] += len(expected[1])
                if got is None or (got[0], list(got[1])) != (expected[0], expected[1]):
                    row["subclusters_differ"] += 1
                    if row["subclusters_differ"] <= 5:
                        out["problems"].append(f"bsp {b} cluster {c} subcluster {s}: differs")
    out["subclusters"] = sum(r["subclusters"] for r in out["bsps"])
    out["masks"] = sum(r["masks"] for r in out["bsps"])
    out["differ"] = sum(r["subclusters_differ"] for r in out["bsps"])
    return out


def main(argv=None):
    parser = argparse.ArgumentParser()
    parser.add_argument("before", type=Path)
    parser.add_argument("after", type=Path)
    parser.add_argument("--json", type=Path)
    args = parser.parse_args(argv)
    result = check(args.before, args.after)
    for row in result["bsps"]:
        print(f"bsp {row['bsp']}: {row['clusters']} clusters, {row['subclusters']} subclusters, {row['references']} "
              f"references -> {row['masks']} masks, {row['bytes_before']} -> {row['bytes_after']} bytes; "
              f"{row['subclusters_differ']} subclusters differ")
    print(f"tag data equal: {result['tag_data_equal']}; {result.get('subclusters', 0)} subclusters, "
          f"{result.get('differ', 0)} differ; problems: {len(result['problems'])}")
    for problem in result["problems"][:20]:
        print("  " + problem)
    if args.json:
        args.json.write_text(json.dumps(result, indent=1))
    return 1 if result["problems"] or result.get("differ") else 0


if __name__ == "__main__":
    sys.exit(main())

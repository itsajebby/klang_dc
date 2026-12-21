"""Where to build the gates a blocked BSP lacks.

    convert_map gate-sites MAP... [--bsp NAME ...] [--lose S] [--seeds N] [--level L] [--lod N] [--coarser] [--json OUT]

gate-study found how wide a gate each blocked BSP needs. This looks for the
actual sites: the partitions of the BSP into pieces that all fit with the
shortest cuts at ground level, by gate_study's planner (every portal a
possible gate, the bond between clusters their portals' ground width, a
merge of the widest first in 48 orders and a move-one-room-at-a-time
refinement), run under many random seeds: the distinct partitions found,
fewest pieces first, then the shortest total line, are the candidate plans.
Fights: an encounter keeps the clusters that hold all but the share S
(--lose, 0.25) of its positions in one piece; the rest may sit across a gate.

For the best plan, and the best by the longest single cut, each cut is
described as gate_study describes it: where, the line at ground level, the
largest portal, what is near, the fights and positions that cross, vehicles
within 30 units; and each piece's weight (tag data and BSP, MiB).
"""

import json
import time

from . import door_plan, gate_study, split_plan as sp, tag_diet
from .tag_diet import LEVELS


def plan_description(plan, b, cutter, pieces):
    owner = {c: k for k, p in enumerate(pieces) for c in p}
    costs = [round(cutter.cost(set(p))["total"]) for p in pieces]
    pairs = set()
    for (x, y) in cutter.portals_between:
        if owner[x] != owner[y]:
            pairs.add((min(owner[x], owner[y]), max(owner[x], owner[y])))
    cuts = []
    for i, j in sorted(pairs):
        cut = sp.describe_cut(plan, b, pieces, i, j, cutter)
        d = gate_study.describe(cut, costs)
        d["line_m"] = round(d["wall"]["line"] * sp.WORLD_UNIT_METRES)
        d["pieces"] = (i, j)
        cuts.append(d)
    pieces_d = [sp.describe_piece(plan, b, p) for p in pieces]
    return {"pieces": len(pieces), "piece_totals": costs, "clusters": [len(p) for p in pieces], "cuts": cuts,
            "over": sum(c > plan_budget(cutter) for c in costs),
            "lines_m": sorted(c["line_m"] for c in cuts), "total_line_m": sum(c["line_m"] for c in cuts),
            "longest_m": max((c["line_m"] for c in cuts), default=0),
            "lost": door_plan.lost_positions(plan, b, pieces), "described": [
                {"encounters": [(e[0], round(e[1], 2)) for e in d["encounters"]][:12], "volumes": d["trigger volumes"][:6],
                 "flags": d["cutscene flags"][:6], "devices": d["devices"][:5], "vehicles": d["vehicles"][:5],
                 "switches": d["BSP switches"], "starts": d["player starts"]} for d in pieces_d]}


def plan_budget(cutter):
    return cutter.budget


def run(options) -> int:
    budget = options.budget or sp.DEFAULT_BUDGETS[0]
    sp.VARIANTS = ("doors",)
    options.trim_lod = options.lod
    if options.coarser:
        tag_diet.COARSE_LEVELS = tuple(reversed(tag_diet.COARSE_LEVELS))
    out = []
    for path in options.maps:
        began = time.time()
        plan = sp.Plan(path, options)
        diet = tag_diet.Diet(plan, coarse=True)
        for level in LEVELS:
            tag_diet.apply(plan, diet, level)
            if level == options.level:
                break
        report = {"map": plan.name, "lose": options.lose, "bsps": {}}
        for b, name in enumerate(plan.bsp_names):
            if options.bsp and name not in options.bsp:
                continue
            plan.gates = {"area": 1e9, "devices": False, "lose": options.lose}
            cutter = gate_study.GroundCutter(plan, b, int(budget * sp.MB))
            seen = {}
            for seed in range(options.seeds):
                cutter.seed = seed + 1
                pieces = tuple(sorted(tuple(p) for p in cutter.solve()))
                if pieces in seen:
                    continue
                over = sum(cutter.cost(set(p))["total"] > budget * sp.MB for p in pieces)
                lines = sorted(gate_study_line(plan, b, cutter, pieces))
                seen[pieces] = (over, len(pieces), sum(lines), max(lines, default=0))
            ranked = sorted(seen.items(), key=lambda kv: kv[1][:3])
            by_longest = sorted(seen.items(), key=lambda kv: (kv[1][0], kv[1][1], kv[1][3], kv[1][2]))
            row = {"whole": round(cutter.cost(set(range(cutter.n)))["total"]), "distinct": len(seen),
                   "best": plan_description(plan, b, cutter, [list(p) for p in ranked[0][0]]) if ranked else None}
            if by_longest and by_longest[0][0] != ranked[0][0]:
                row["best_longest"] = plan_description(plan, b, cutter, [list(p) for p in by_longest[0][0]])
            report["bsps"][name] = row
            bst = row["best"]
            print(report["map"], name, "pieces", bst["pieces"], [round(x / 1048576, 1) for x in bst["piece_totals"]],
                  "lines m", bst["lines_m"], "lost", bst["lost"][1], "distinct", len(seen), flush=True)
        report["seconds"] = time.time() - began
        out.append(report)
        if options.json:
            options.json.write_text(json.dumps(out, indent=1, default=str))
    return 0


def gate_study_line(plan, b, cutter, pieces):
    owner = {c: k for k, p in enumerate(pieces) for c in p}
    sums = {}
    for (x, y), portals in cutter.portals_between.items():
        if owner[x] != owner[y]:
            key = (min(owner[x], owner[y]), max(owner[x], owner[y]))
            sums[key] = sums.get(key, 0.0) + sum(p["width"] for p in portals if not p["horizontal"]) * sp.WORLD_UNIT_METRES
    return list(sums.values())

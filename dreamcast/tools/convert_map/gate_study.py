"""Where a gate could be made in the BSPs that doorway-only cutting cannot cut.

    convert_map gate-study MAP... [--budget MB] [--lod N] [--coarser] [--level L] [--json OUT]

door-plan (door_plan.py) calls a BSP blocked when a room bound by its
doorway-sized portals and its fights is over the budget. For each such BSP
it looks for the partition into pieces that all fit with the **shortest
ground line**: the cut's vertical portals' widths summed (what a gate would
have to wall off at ground level; a portal facing up or down is a floor,
shaft or ledge and counts its own side, sqrt(area)), merging the widest
first under the budget (the planner's Kruskal in 48 orders, bonds the ground
width). First with fights losing at most 10% of their positions, then, if
that cannot make every piece fit, with any fight cut. It describes each cut
as the place a gate would have to be made:

- where (the portals' centre), the **ground line** a gate there would have
  to close and how many portals make it, the largest portal's width and
  height, how many face up or down, whether a Warthog fits;
- what each side weighs (the pieces' tag data and BSP, MiB);
- what it passes near (the scenario's trigger volumes, encounters, devices,
  scenery) and what it crosses (encounters with positions on both sides,
  scripts naming both, vehicles within 30 units, allies that follow).

One world unit is 3.048 m; a wall of 100 units squared is 930 m^2. A BSP that
no gate size makes fit has one piece over budget whatever is cut.
"""

import json
import math
import time

from . import door_plan, split_plan as sp, tag_diet
from .tag_diet import LEVELS

BASE_CUTTER = sp.Cutter           # (run() puts the others in sp.Cutter)
AREAS = (16.0, 40.0, 80.0, 160.0, 320.0, 640.0, 1280.0, 2560.0, 5000.0, 1e9)


def ground_width(portal) -> float:
    return math.sqrt(portal["area"]) if portal["horizontal"] else portal["width"]


def wall_of(cut):
    portals = cut["portals"]
    big = max(portals, key=lambda p: p["area"], default=None)
    return {"ground_line": sum(ground_width(p) for p in portals), "line": sum(p["width"] for p in portals if not p["horizontal"]),
            "area": sum(p["area"] for p in portals),
            "portals": len(portals),
            "up_down": sum(1 for p in portals if p["horizontal"]),
            "largest": (round(big["width"], 1), round(big["height"], 1)) if big else None,
            "warthog": cut["passable"]}


def describe(cut, pieces_cost):
    i, j = cut["pieces"]
    near = []
    for kind, rows in cut["near"].items():
        for row in rows[:3]:
            near.append(f"{kind}: {row[1]}")
    return {"centre": [round(v, 1) for v in cut["centre"]], "wall": wall_of(cut), "sides": [pieces_cost[i], pieces_cost[j]],
            "near": near[:10],
            "fights spanning": [(n, a, b) for n, a, b, _ in cut["encounters spanning"]],
            "scripts spanning": len(cut["scripts spanning"]),
            "vehicles within 30": [(round(d), side, t, name) for d, side, t, name, _, drivable in cut["vehicles"]
                                   if d <= 30 and drivable][:6],
            "allies": [a for a, _ in cut["allies"]][:6], "follow scripts": [s for s, *_ in cut["follow scripts"]][:4]}


class GroundCutter(door_plan.GateCutter):
    """GateCutter with every portal a gate and the bond between two clusters
    the ground width of the portals between them: the cut it finds is the
    shortest line at ground level that makes every piece fit"""

    def __init__(self, plan, b, budget, overlap=False):
        super().__init__(plan, b, budget, overlap)
        for pair, portals in self.portals_between.items():
            self.bonds[pair] = sum(ground_width(p) for p in portals) + 1e-3 * sum(p["area"] for p in portals)


    def solve(self):
        pieces = super().solve()
        if len(pieces) < 2:
            return pieces
        return [sorted(p) for p in self.refine([set(p) for p in pieces])]

    def refine(self, pieces):
        """move whole atoms between neighbouring pieces while the cut gets
        shorter and every piece still fits and stays in one piece"""
        for _ in range(400):
            before = self.cut_cost(pieces)
            best = None
            for i, piece in enumerate(pieces):
                for index in sorted({self.atom_of[c] for c in piece}):
                    atom = self.atoms[index]
                    if not atom <= piece or len(atom) == len(piece):
                        continue
                    reach = set()
                    for c in atom:
                        reach |= self.adjacent.get(c, set())
                    for j, other in enumerate(pieces):
                        if i == j or not (reach & other):
                            continue
                        left, joined = piece - atom, other | atom
                        if len(self.components(left)) != 1 or not self.fits(left) or not self.fits(joined):
                            continue
                        trial = [set(q) for q in pieces]
                        trial[i], trial[j] = left, joined
                        gain = before - self.cut_cost(trial)
                        if gain > 1e-6 and (best is None or gain > best[0]):
                            best = (gain, trial)
            if best is None:
                break
            pieces = best[1]
        return pieces


WIDTHS = (6.0, 12.0, 25.0, 50.0, 100.0, 200.0, 400.0, 1e9)     # metres of ground line


class WidthCutter(GroundCutter):
    """rooms bound by every portal pair wider than plan.gates["metres"] (a pair's width: the ground widths of its portals summed)"""

    def __init__(self, plan, b, budget, overlap=False):
        BASE_CUTTER.__init__(self, plan, b, budget, overlap)
        limit = plan.gates["metres"] / sp.WORLD_UNIT_METRES
        self.door_pairs = {pair for pair, ps in self.portals_between.items() if sum(ground_width(p) for p in ps) <= limit}
        self.door_pairs |= set(self.pseudo)
        self.make_atoms(plan, b)

    def make_atoms(self, plan, b):
        parent = list(range(self.n))

        def find(x):
            while parent[x] != x:
                parent[x] = parent[parent[x]]
                x = parent[x]
            return x

        for pair in self.portals_between:
            if pair not in self.door_pairs:
                parent[find(pair[0])] = find(pair[1])
        lose = plan.gates["lose"]
        if lose < 1.0:
            for row in plan.encounter_rows:
                counts = door_plan.Counter()
                for kind, point, keys in row["points"]:
                    for key in keys:
                        if key[0] == b and key[1] is not None:
                            counts[key[1]] += 1
                if len(counts) < 2:
                    continue
                need = (1.0 - lose) * sum(counts.values())
                core, held = [], 0
                for c, n in counts.most_common():
                    if held >= need - 1e-9:
                        break
                    core.append(c)
                    held += n
                for c in core[1:]:
                    parent[find(c)] = find(core[0])
        groups = door_plan.defaultdict(set)
        for c in range(self.n):
            groups[find(c)].add(c)
        self.atoms = [frozenset(a) for a in groups.values()]
        self.atom_of = {c: i for i, a in enumerate(self.atoms) for c in a}


def chokes(plan, b, budget, lose):
    """the rooms a BSP falls into as the widest gate allowed grows"""
    rows = []
    for metres in WIDTHS:
        plan.gates = {"metres": metres}
        plan.gates["lose"] = lose
        cutter = WidthCutter(plan, b, int(budget * sp.MB))
        costs = sorted(((cutter.cost(a)["total"], len(a)) for a in cutter.atoms), reverse=True)
        rows.append({"metres": metres, "rooms": len(cutter.atoms), "largest": [(round(c), n) for c, n in costs[:4]],
                     "gates": len([pr for pr in cutter.door_pairs if pr in cutter.portals_between
                                   and cutter.atom_of[pr[0]] != cutter.atom_of[pr[1]]])})
    return rows


def run(options) -> int:
    budget = options.budget or sp.DEFAULT_BUDGETS[0]
    sp.VARIANTS = ("doors",)
    options.trim_lod = options.lod
    if options.coarser:
        tag_diet.COARSE_LEVELS = tuple(reversed(tag_diet.COARSE_LEVELS))
    key = sp.plan_key(budget, "doors")
    out = []
    for path in options.maps:
        began = time.time()
        plan = sp.Plan(path, options)
        diet = tag_diet.Diet(plan, coarse=True)
        for level in LEVELS:
            tag_diet.apply(plan, diet, level)
            if level == options.level:
                break
        names = plan.bsp_names
        # the BSPs doorways cannot cut (door-plan's rules: gates up to 40 units squared, fights losing 10%)
        sp.Cutter = door_plan.GateCutter
        plan.gates = {"area": 40.0, "devices": False, "lose": 0.1}
        result, _ = sp.plan_mission(path, options, [budget], plan=plan)
        blocked = [b for b, row in enumerate(result["bsps"])
                   if not row["plans"][key]["fits"] and any(not q["fits"] for q in row["plans"][key]["pieces"])]
        report = {"map": plan.name, "blocked": [names[b] for b in blocked], "bsps": {}}
        todo = set(blocked)
        sp.Cutter = GroundCutter
        for lose in (0.1, 1.0):
            if not todo:
                break
            plan.gates = {"area": 1e9, "devices": False, "lose": lose}
            door_plan.GateCutter.registry.clear()
            result, _ = sp.plan_mission(path, options, [budget], plan=plan)
            for b in sorted(todo):
                p = result["bsps"][b]["plans"][key]
                whole = result["bsps"][b]["whole"]["total"]
                if p["fits"] or any(not q["fits"] for q in p["pieces"]):
                    continue
                costs = [round(q["cost"]["total"]) for q in p["pieces"]]
                cuts = [describe(c, costs) for c in p["cuts"]]
                report["bsps"][names[b]] = {
                    "pieces_described": [{"clusters": len(q["clusters"]), "box": q["box"], "describe": q["describe"]}
                                         for q in p["pieces"]],
                    "lose": lose, "whole": round(whole), "pieces": len(p["pieces"]), "piece_totals": costs, "cuts": cuts,
                    "ground_line": sum(c["wall"]["ground_line"] for c in cuts),
                    "positions_lost": door_plan.lost_positions(plan, b, [q["clusters"] for q in p["pieces"]])[1]}
                todo.discard(b)
        report["chokes"] = {names[b]: {str(lose): chokes(plan, b, budget, lose) for lose in (0.1, 1.0)} for b in blocked}
        report["never"] = [names[b] for b in sorted(todo)]
        report["seconds"] = time.time() - began
        out.append(report)
        print(report["map"], "blocked", report["blocked"], "->",
              {n: (v["lose"], v["pieces"], round(v["ground_line"] * 3.048)) for n, v in report["bsps"].items()},
              "never:", report["never"], flush=True)
        if options.json:
            options.json.write_text(json.dumps(out, indent=1, default=str))
    return 0

"""Cutting the campaign only at doorways, with every encounter whole.

    convert_map door-plan MAP... [--gate-area A ...] [--devices] [--lose S ...] [--level exact|visual|timing]
                                 [--lod N] [--coarser] [--budget MB ...] [--json OUT]

split-plan cuts wherever a cut is cheapest, which in open ground is across
a field. Here a cut may cross only a **gate**: the cluster pairs whose
portals together are no larger than A world units squared (one world unit
is 3.048 m; a door is 3 to 8, a double door or a hangar's door 15 to 25),
and, with --devices, that also have a door, lift or similar machine within
3 world units of a portal. Every other portal binds its two clusters into
one **room**, and (unless --lose says otherwise) so does every encounter: the
clusters holding all but the share S of its starting locations and firing
positions that it may lose stay in one piece (S = 0: no fight is cut; 1: any may be). A piece is
then whole rooms; the planner merges rooms across gates, under the budget,
as split-plan does. A room that does not fit alone is reported (its size,
what it holds) and stays one piece over the budget: that is a place the
level cannot be cut at a door.

What it does not do: carry allies who follow the player across a gate (an
ai_migrate or follow script), vehicles in transit, or the game state of a
piece left behind (backtracking reloads it). Every gate is two-way: the
player can walk back through it and the load happens again.
"""

import json
import time
from collections import Counter, defaultdict

from . import split_plan as sp
from . import tag_diet
from .tag_diet import LEVELS

DOOR_WORDS = ("door", "lift", "elevator", "gate", "hatch")
DEVICE_RADIUS = 3.0          # world units from a portal's centre


class GateCutter(sp.Cutter):
    """split_plan.Cutter with cuts only at gates and encounters whole"""

    registry = {}            # (BSP, budget) -> the cutter, for the report

    def __init__(self, plan, b, budget, overlap=False):
        super().__init__(plan, b, budget, overlap)
        gates = plan.gates
        model = self.model
        doors = [(r["point"], r) for r in plan.placed
                 if r["kind"] in ("machines", "controls") and any(w in r["type"].lower() for w in DOOR_WORDS)
                 and any(k[0] == b for k in r["keys"])]
        self.door_pairs = set()
        for pair, portals in self.portals_between.items():
            area = sum(p["area"] for p in portals)
            if area > gates["area"]:
                continue
            if gates["devices"]:
                near = any(sp.distance(p["centre"], point) <= DEVICE_RADIUS for p in portals for point, _ in doors)
                if not near:
                    continue
            self.door_pairs.add(pair)
        self.door_pairs |= set(self.pseudo)           # (areas joined only by sight or a teleport)
        parent = list(range(self.n))

        def find(x):
            while parent[x] != x:
                parent[x] = parent[parent[x]]
                x = parent[x]
            return x

        def union(x, y):
            parent[find(x)] = find(y)

        for pair in self.portals_between:
            if pair not in self.door_pairs:
                union(*pair)
        lose = gates["lose"]
        if lose < 1.0:
            for row in plan.encounter_rows:
                counts = Counter()
                for kind, point, keys in row["points"]:
                    for key in keys:
                        if key[0] == b and key[1] is not None:
                            counts[key[1]] += 1
                if len(counts) < 2:
                    continue
                # the clusters holding all but the share an encounter may lose stay together
                need = (1.0 - lose) * sum(counts.values())
                core, held = [], 0
                for c, n in counts.most_common():
                    if held >= need - 1e-9:
                        break
                    core.append(c)
                    held += n
                for c in core[1:]:
                    union(core[0], c)
        atoms = defaultdict(set)
        for c in range(self.n):
            atoms[find(c)].add(c)
        self.atoms = [frozenset(a) for a in atoms.values()]
        self.atom_of = {c: i for i, a in enumerate(self.atoms) for c in a}
        GateCutter.registry[(b, budget)] = self

    def solve(self):
        n = self.n
        if n == 0:
            return [[]]
        whole = set(range(n))
        if self.fits(whole):
            return [sorted(whole)]
        oversize = set()
        for atom in self.atoms:
            if not self.fits(atom):
                oversize |= atom
        self.oversize_atoms = [a for a in self.atoms if a & oversize]
        best = None
        rng = sp.random.Random(getattr(self, "seed", 1))
        edges = sorted((e for e in self.bonds if e in self.door_pairs), key=lambda e: -self.bonds[e])
        for trial in range(sp.TRIALS):
            if trial == 0:
                order = edges
            else:
                noise = 0.5 if trial < sp.TRIALS // 2 else 1.5
                order = sorted(edges, key=lambda e: -self.bonds[e] * sp.math.exp(rng.gauss(0, noise)))
            pieces = self.kruskal(order, oversize)
            pieces = self.empty_smallest(pieces, oversize)
            score = (len(pieces), self.cut_cost(pieces))
            if best is None or score < best[0]:
                best = (score, pieces)
        return [sorted(p) for p in best[1]]

    def kruskal(self, order, oversize):
        owner = {}
        sets = {}
        for i, atom in enumerate(self.atoms):
            for c in atom:
                owner[c] = i
            sets[i] = set(atom)

        rep = {i: i for i in sets}              # atom -> the set it is in

        def root(i):
            while rep[i] != i:
                rep[i] = rep[rep[i]]
                i = rep[i]
            return i

        changed = True
        while changed:
            changed = False
            for a, c in order:
                ra, rc = root(self.atom_of[a]), root(self.atom_of[c])
                if ra == rc or sets[ra] & oversize or sets[rc] & oversize:
                    continue
                merged = sets[ra] | sets[rc]
                if self.fits(merged):
                    rep[rc] = ra
                    sets[ra] = merged
                    del sets[rc]
                    changed = True
        return list(sets.values())

    def empty_smallest(self, pieces, oversize):
        pieces = [set(p) for p in pieces]
        improved = True
        while improved and len(pieces) > 1:
            improved = False
            for piece in sorted(pieces, key=lambda p: self.cost(p)["total"]):
                if piece & oversize:
                    continue
                others = [p for p in pieces if p is not piece]
                trial = [set(p) for p in others]
                remaining = {self.atom_of[c] for c in piece}
                progress = True
                while remaining and progress:
                    progress = False
                    for i in sorted(remaining):
                        atom = self.atoms[i]
                        reach = set()
                        for c in atom:
                            reach |= self.adjacent.get(c, set())
                        for target in sorted(trial, key=lambda p: self.cost(p)["total"]):
                            if target & oversize or not (reach & target):
                                continue
                            if self.fits(target | atom):
                                target |= atom
                                remaining.discard(i)
                                progress = True
                                break
                if not remaining:
                    pieces = trial
                    improved = True
                    break
        return pieces


def category(name: str, group: str) -> str:
    """what a tag in a room is, for the room's composition"""
    if group == "scnr":
        return "scenario"
    if name.startswith("characters\\"):
        return "characters"
    if name.startswith("weapons\\"):
        return "weapons"
    if name.startswith("vehicles\\"):
        return "vehicles"
    if group in ("effe", "jpt!", "part", "pctl", "cont", "ligh", "lens", "decs", "pphy", "foot", "snde", "lsnd", "snd!"):
        return "effects and sounds"
    if name.startswith("ui\\") or name.startswith("old tags\\") or group in ("font", "unic", "hmt "):
        return "interface"
    if name.startswith("scenery\\") or name.startswith("levels\\") or group in ("scen", "mach", "ctrl", "lifi", "ssce", "devi"):
        return "scenery and devices"
    if group in ("bitm", "shdr", "senv", "soso", "schi", "scex", "sotr", "swat", "sgla", "smet", "spla", "sbsp"):
        return "shaders and bitmaps"
    return "other"


def composition(plan, b, clusters):
    """a room's bytes by what they are: the floor, the tags the room itself
    brings, the BSP"""
    cost = plan.piece_cost(b, set(clusters))
    floor_bits = plan.floor_bits
    out = defaultdict(float)
    for t in sp.bits_of(floor_bits):
        inst = plan.xmap.tags[t]
        out["floor: " + category(inst.name, sp.group_name(inst.group))] += plan.tag_best[t]
    for t in sp.bits_of(cost["extra_bits"] & ~floor_bits):
        inst = plan.xmap.tags[t]
        out[category(inst.name, sp.group_name(inst.group))] += plan.tag_best[t]
    out["scenario cut for this room"] = -cost["scenario_saving"]
    out["BSP: render"] = cost["render"]
    out["BSP: collision"] = cost["collision"]
    out["BSP: the rest"] = cost["rest"]
    out["total"] = cost["total"]
    return {k: round(v) for k, v in out.items()}


def lost_positions(plan, b, pieces):
    """of the encounters of BSP b, how many a plan cuts, and the share of their
    starting locations and firing positions that are not in the piece holding most"""
    cut = lost = total = 0
    owner = {c: k for k, piece in enumerate(pieces) for c in piece}
    for row in plan.encounter_rows:
        counts = Counter()
        for kind, point, keys in row["points"]:
            for key in keys:
                if key[0] == b and key[1] is not None:
                    counts[owner.get(key[1], -1)] += 1
        n = sum(counts.values())
        if not n:
            continue
        best = max(counts.values())
        total += n
        lost += n - best
        cut += best < n
    return cut, lost, total


def rooms_of(plan, b, budget):
    """the rooms (atoms) of BSP b: how many, and the largest ones' cost"""
    cutter = GateCutter.registry.get((b, budget))
    if cutter is None:
        return None
    costs = sorted(((cutter.cost(a)["total"], len(a)) for a in cutter.atoms), reverse=True)
    big = max(cutter.atoms, key=lambda a: cutter.cost(a)["total"])
    return {"rooms": len(cutter.atoms), "largest": [(round(t), n) for t, n in costs[:4]],
            "doors": len(cutter.door_pairs & set(cutter.portals_between)),
            "composition": composition(plan, b, big) if costs and costs[0][0] > budget else None}


def run(options) -> int:
    budgets = options.budget or [sp.DEFAULT_BUDGETS[0]]
    areas = options.gate_area or [8.0]
    loses = options.lose if options.lose is not None else ([0.0, 1.0] if options.compare_relaxed else
                                                          [1.0 if options.relaxed else 0.0])
    sp.Cutter = GateCutter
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
        report = {"map": plan.name, "level": options.level, "runs": {}}
        for area in areas:
            for lose in loses:
                plan.gates = {"area": area, "devices": options.devices, "lose": lose}
                GateCutter.registry.clear()
                result, _ = sp.plan_mission(path, options, budgets, plan=plan)
                for b in budgets:
                    row = sp.mission_summary_row(result, b)
                    key = sp.plan_key(b, "doors")
                    bsps = {}
                    cut = lost = total = 0
                    for i, bsp in enumerate(result["bsps"]):
                        p = bsp["plans"][key]
                        rooms = rooms_of(plan, i, int(b * sp.MB))
                        pieces = [q["clusters"] for q in p["pieces"]] if not p["fits"] else [list(range(plan.models[i].cluster_count))]
                        c_, l_, t_ = lost_positions(plan, i, pieces)
                        cut += c_; lost += l_; total += t_
                        bsps[bsp["name"]] = {
                            "pieces": 1 if p["fits"] else len(p["pieces"]), "cuts": 0 if p["fits"] else len(p["cuts"]),
                            "over": 0 if p["fits"] else sum(not q["fits"] for q in p["pieces"]),
                            "totals": [round(q["cost"]["total"]) for q in p.get("pieces", [])] or [round(bsp["whole"]["total"])],
                            "rooms": rooms, "encounters_cut": c_, "positions_lost": l_, "positions": t_}
                    report["runs"][f"{area} lose{lose} {b}"] = {
                        "pieces": row["pieces"], "cuts": row["cuts"], "over": row["over"], "bsps": bsps,
                        "encounters_cut": cut, "positions_lost": lost, "positions": total}
        report["seconds"] = time.time() - began
        out.append(report)
        s = ", ".join(f"{k}: {v['pieces']}p {v['cuts']}c" + (f" ({len(v['over'])} over)" if v["over"] else "")
                      + f" cut {v['encounters_cut']} enc, lost {v['positions_lost']}/{v['positions']}"
                      for k, v in report["runs"].items())
        print(report["map"], s, flush=True)
        if options.json:
            options.json.write_text(json.dumps(out, indent=1, default=str))
    return 0

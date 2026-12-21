"""What the campaign's floor is, what could move out of it, and what a
mission-wide tag layout that keeps the floor resident across loads would save.

    convert_map floor-study MAP... [--budget MB] [--json OUT]

The floor is what every piece of a mission carries (split_plan.py): the
globals' closure, the scenario tag and its references that are not per
placement, the ui tags, the conversations no script starts, and what is
anchored to no place. It is 1.9-3.6 MiB of a 5.855 MiB budget. This command
runs at the timing level of tag_diet's reductions, at one budget, doors
closed, and reports for each mission:

1. **Anatomy.** The floor by what pulls it in (globals, the scenario, its
   references, ui, unstarted conversations, anchored nowhere; the bytes only
   that source pulls in and the bytes it shares), by kind (the scenario tag,
   the player's animations, other characters', first-person weapons, other
   weapons, fonts, effects, sounds, the rest) and its largest tags; and the
   scenario tag's own parts (what is cut per piece, what stays whatever the
   piece).
2. **Moving a class out of the floor, piece by piece.** The class's tags
   leave the floor; a piece carries one only if the closure of what is
   placed in that piece reaches it. What no piece's closure reaches is
   dropped (the bytes are reported: a gameplay change if the game would have
   used them, as a script naming no place or a weapon carried across a
   load). Re-planned: pieces and load points.
   Classes: the debug font; every font; weapons; characters other than the
   player; and all of those together. A bound, not a lever: the scenario tag
   at zero (with no per-piece cut).
3. **A mission-wide layout** in which the floor (and tag indices) stay
   resident across loads: the bytes a load point reads (the arriving
   piece's tags above the floor and its BSP, against the whole piece, and
   against the tags it does not share with the piece it comes from), the
   disc bytes of the pieces as separate maps against one floor and the
   pieces' own tags, and the tag table a mission-wide index needs resident
   (every tag of the mission, 32 bytes each) against the piece's own.
"""

import json
import re
import time
from collections import defaultdict

from . import split_measure as sm
from . import split_plan as sp
from . import tag_diet
from .tag_diet import LEVELS
from .xbox_map import group_name

MB = 1048576.0


def kind_of(name: str, group: str) -> str:
    if group == "scnr":
        return "the scenario tag"
    if group == "font":
        return "debug font" if name == "old tags\\internal system plain" else "fonts"
    if name.startswith("characters\\cyborg"):
        return "the player: animations" if group == "antr" else "the player: the rest"
    if name.startswith("weapons\\") and "\\fp\\" in name:
        return "first-person weapons"
    if name.startswith("weapons\\"):
        return "weapons: the rest"
    if name.startswith("characters\\"):
        return "other characters: animations" if group == "antr" else "other characters: the rest"
    if group in ("effe", "jpt!", "pphy", "snd!", "lsnd", "foot", "snde", "part", "pctl", "cont", "ligh", "lens", "decs"):
        return "effects and sounds"
    if name.startswith("ui\\") or name.startswith("old tags\\"):
        return "interface"
    return "the rest"


class State:
    """the parts of a Plan a class of floor tags moves, to restore"""
    FIELDS = ("floor_bits", "key_bits", "floor_bytes", "floor_mouth", "floor_mouth_max", "floor_count", "floor_shared",
              "tag_best")

    def __init__(self, plan):
        self.saved = {f: (list(getattr(plan, f)) if f == "tag_best" else getattr(plan, f)) for f in self.FIELDS
                      if hasattr(plan, f)}
        self.saving = plan.__dict__.get("scenario_saving")

    def restore(self, plan):
        for f, v in self.saved.items():
            setattr(plan, f, list(v) if f == "tag_best" else v)
        if self.saving is None:
            plan.__dict__.pop("scenario_saving", None)
        else:
            plan.scenario_saving = self.saving


def move_out(plan, class_tags):
    """the class's tags leave the floor: a piece has one only if its own roots
    reach it. Returns the bytes that left the floor, the bytes some piece's
    closure still reaches, and the bytes no piece reaches"""
    bits = sp.bitset(t for t in class_tags if plan.floor_bits >> t & 1)
    before = plan.floor_bytes
    everywhere = plan.floor_bits & ~bits
    plan.floor_bits = everywhere
    plan.key_bits = {k: plan.closure_bits(v) & ~everywhere for k, v in plan.roots_by_key.items() if k != ()}
    plan.floor_bytes = sum(plan.tag_best[t] for t in sp.bits_of(everywhere))
    plan.floor_mouth = sum(plan.tag_mouth[t] for t in sp.bits_of(everywhere))
    plan.floor_mouth_max = max((plan.tag_mouth_max[t] for t in sp.bits_of(everywhere)), default=0)
    plan.floor_count = everywhere.bit_count()
    reached = 0
    for k, v in plan.key_bits.items():
        reached |= v & bits
    return {"left": before - plan.floor_bytes, "reached": sum(plan.tag_best[t] for t in sp.bits_of(reached)),
            "dropped": sum(plan.tag_best[t] for t in sp.bits_of(bits & ~reached)), "tags": bits.bit_count()}


def anatomy(plan, budget):
    xmap, mission = plan.xmap, plan.mission
    floor_tags = list(sp.bits_of(plan.floor_bits))
    by_kind = defaultdict(int)
    for t in floor_tags:
        inst = xmap.tags[t]
        by_kind[kind_of(inst.name, group_name(inst.group))] += plan.tag_best[t]
    # what pulls the floor in
    sources = {"globals": {t.index for t in xmap.tags if group_name(t.group) == "matg"},
               "the scenario": {mission.scenario.index},
               "scenario references": set(),
               "ui tags": {t.index for t in xmap.tags if t.name.startswith("ui\\")},
               "unstarted conversations": set(mission.unscripted_conversation_tags),
               "anchored nowhere": {r for r in plan.roots_by_key.get((), set()) if r is not None}}
    for label, target, _ in mission.scenario_references:
        if label.startswith("structure_bsp_references"):
            continue
        if not any(marker in label for marker in sm.PER_PART_LABELS):
            sources["scenario references"].add(target)
    bits = {name: plan.closure_bits(roots) & plan.floor_bits for name, roots in sources.items()}
    total = sum(plan.tag_best[t] for t in floor_tags)
    pulled = {}
    for name, b in bits.items():
        others = 0
        for other, ob in bits.items():
            if other != name:
                others |= ob
        pulled[name] = {"total": sum(plan.tag_best[t] for t in sp.bits_of(b)),
                        "only": sum(plan.tag_best[t] for t in sp.bits_of(b & ~others))}
    top = sorted(((plan.tag_best[t], xmap.tags[t].name, group_name(xmap.tags[t].group)) for t in floor_tags),
                 reverse=True)[:25]
    # the scenario tag's parts
    scn = mission.scenario.index
    elements_total = sum(size for size, keys in plan.elements)
    always = sum(size for size, keys in plan.elements if not keys)
    keyed = sum(size for size, keys in plan.elements if keys)
    nodes = plan.hs_count * plan.hs_element_size
    scenario = {"tag_best": plan.tag_best[scn], "elements": elements_total, "elements_in_every_piece": always,
                "elements_in_some_pieces": keyed, "script_nodes": nodes, "strings": plan.strings,
                "fixed": plan.tag_best[scn] - elements_total - nodes - plan.strings}
    return {"floor": plan.floor_bytes, "tags": len(floor_tags), "by_kind": dict(by_kind), "pulled_by": pulled,
            "top": top, "scenario": scenario}


def run_plan(path, options, plan, budget):
    result, _ = sp.plan_mission(path, options, [budget], plan=plan)
    return result


def layout(plan, result, budget):
    """what a mission-wide layout would read at each load point, store on the
    disc and keep as a tag table"""
    key = sp.plan_key(budget, "doors")
    M = MB
    floor_bits = plan.floor_bits
    instance = sm.TAG_INSTANCE_SIZE
    reads_floor, reads_delta, reads_whole = [], [], []
    disc_pieces = disc_own = 0
    table_extra = []
    count = len(plan.xmap.tags)
    for b, row in enumerate(result["bsps"]):
        p = row["plans"][key]
        model = plan.models[b]
        if p["fits"]:
            clusters = [set(range(model.cluster_count))]
            costs = [plan.piece_cost(b, clusters[0])]
            cuts = []
        else:
            clusters = [set(q["clusters"]) for q in p["pieces"]]
            costs = [plan.piece_cost(b, c) for c in clusters]
            cuts = [c["pieces"] for c in p["cuts"]]
        for cost in costs:
            disc_pieces += cost["tags"] + cost["bsp"]
            above = sum(plan.tag_best[t] for t in sp.bits_of(cost["extra_bits"] & ~floor_bits))
            disc_own += above + cost["bsp"]
            table_extra.append(max(0, count - cost["tag_count"]) * instance)
        for i, j in cuts:
            for a, c in ((i, j), (j, i)):
                arriving, leaving = costs[c], costs[a]
                above = sum(plan.tag_best[t] for t in sp.bits_of(arriving["extra_bits"] & ~floor_bits))
                delta = sum(plan.tag_best[t] for t in sp.bits_of(arriving["extra_bits"] & ~floor_bits &
                                                                   ~leaving["extra_bits"]))
                reads_whole.append(arriving["tags"] + arriving["bsp"])
                reads_floor.append(above + arriving["bsp"])
                reads_delta.append(delta + arriving["bsp"])
    floor = plan.floor_bytes - tag_diet.shared_saving(plan, plan.floor_bits)

    def stat(values):
        return {"mean": sum(values) / len(values) if values else 0, "max": max(values, default=0), "n": len(values)}

    return {"reads_whole": stat(reads_whole), "reads_above_floor": stat(reads_floor),
            "reads_delta": stat(reads_delta), "disc_pieces_separate": disc_pieces,
            "disc_floor_once_plus_pieces": disc_own + floor, "pieces": len(table_extra),
            "table_extra_mean": sum(table_extra) / len(table_extra) if table_extra else 0,
            "mission_tags": count}


CLASSES = ("debug font", "fonts", "weapons", "other characters", "all of those", "the scenario tag (bound)")


def class_tags(plan, name):
    out = set()
    for t in sp.bits_of(plan.floor_bits):
        inst = plan.xmap.tags[t]
        kind = kind_of(inst.name, group_name(inst.group))
        if name == "debug font" and kind == "debug font":
            out.add(t)
        elif name == "fonts" and kind in ("debug font", "fonts"):
            out.add(t)
        elif name == "weapons" and kind in ("first-person weapons", "weapons: the rest"):
            out.add(t)
        elif name == "other characters" and kind.startswith("other characters"):
            out.add(t)
        elif name == "all of those" and kind in ("debug font", "fonts", "first-person weapons", "weapons: the rest") \
                or name == "all of those" and kind.startswith("other characters"):
            out.add(t)
    return out


def run(options) -> int:
    budget = options.budget or sp.DEFAULT_BUDGETS[0]
    sp.VARIANTS = ("doors",)
    out = []
    for path in options.maps:
        began = time.time()
        plan = sp.Plan(path, options)
        diet = tag_diet.Diet(plan, coarse=True)
        for level in LEVELS:
            tag_diet.apply(plan, diet, level)
        plan.prepare_stream()
        report = {"map": plan.name, "budget": budget}
        report["anatomy"] = anatomy(plan, budget)
        base = State(plan)
        result = run_plan(path, options, plan, budget)
        report["base"] = sp.mission_summary_row(result, budget)
        report["layout"] = layout(plan, result, budget)
        report["moves"] = {}
        for name in CLASSES:
            base.restore(plan)
            if name.startswith("the scenario tag"):
                scn = plan.mission.scenario.index
                left = plan.tag_best[scn]
                plan.tag_best[scn] = 0
                plan.scenario_saving = lambda keys: 0
                tag_diet.recompute(plan)
                info = {"left": left, "reached": 0, "dropped": left, "tags": 1}
            else:
                tags = class_tags(plan, name)
                info = move_out(plan, tags)
            result = run_plan(path, options, plan, budget)
            info.update(sp.mission_summary_row(result, budget))
            report["moves"][name] = info
        base.restore(plan)
        report["seconds"] = time.time() - began
        out.append(report)
        row = ", ".join(f"{n}: {v['pieces']}/{v['cuts']}" for n, v in report["moves"].items())
        print(f"{report['map']} base {report['base']['pieces']}/{report['base']['cuts']}; {row}", flush=True)
        if options.json:
            options.json.write_text(json.dumps(out, indent=1, default=str))
    return 0

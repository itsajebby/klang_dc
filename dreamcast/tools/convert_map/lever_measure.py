"""More levers on the campaign's pieces, and where the load points fall.

    convert_map lever-measure MAP... [--lod N] [--coarser] [--no-dialogue] [--budget MB] [--levels exact visual timing] [--json OUT]

The same plan as tag-diet (split-plan with tag_diet's reductions applied in
turn), at one budget, with levers that cost the player more than the
timing reductions do, each a measurement option:
- --lod N: every character, vehicle and prop model at LOD N and below
  (trim_lod; 1 is the baseline's "low", 0 "super low");
- --coarser: the characters' animations at 2^-8 in place of 2^-9 (the
  visual level's), about 0.5 degrees worst error;
- --no-dialogue: no spoken dialogue (the marines', pilots', elites' lines:
  their sound tags' headers and samples' places), subtitles only.
--move-out CLASS...: floor_study's classes (debug font, fonts, weapons, other characters) leave the floor.
--scale-floor F: the floor's tags at F of their size.
--zero own|floor|all: a bound, not a lever: every tag above the floor (own), the floor's tags
(floor), or every tag (all) costs nothing, so the floor and the BSP, the own tags and the BSP,
or the BSP alone decide the pieces.
For each level it records the pieces and load points, per BSP, every
piece's tag bytes above the mission's floor and its BSP's bytes (what
a load point past the floor would read), and the stock game's BSP
switches (the scenario's trigger volumes and scripts) for comparison.
"""

import json
import time

from . import split_plan as sp
from . import tag_diet
from .tag_diet import LEVELS


def run(options) -> int:
    budget = (options.budget or sp.DEFAULT_BUDGETS[0])
    levels = options.levels or ["exact", "timing"]
    if options.coarser:
        tag_diet.COARSE_LEVELS = tuple(reversed(tag_diet.COARSE_LEVELS))
    sp.VARIANTS = ("doors",)
    options.trim_lod = options.lod
    out = []
    for path in options.maps:
        began = time.time()
        plan = sp.Plan(path, options)
        diet = tag_diet.Diet(plan, coarse=True)
        report = {"map": plan.name, "budget": budget, "variant": {"lod": options.lod, "coarser": options.coarser,
                                                                  "no_dialogue": options.no_dialogue, "zero": options.zero, "scale_floor": options.scale_floor, "move_out": options.move_out},
                  "bsps": plan.bsp_names, "bsp_xbox": plan.report["bsp_sizes"],
                  "stock_volume_switches": plan.report["volume_switches"],
                  "stock_script_switches": plan.report["script_switches"], "levels": {}}
        for level in LEVELS:
            tag_diet.apply(plan, diet, level)
            if level not in levels:
                continue
            if options.no_dialogue:
                for t in diet.dialogue_tags:
                    if diet.group(t) == "snd!":
                        plan.tag_best[t] = 0
                tag_diet.recompute(plan)
            for name in options.move_out or []:
                # (floor_study.py: the class leaves the floor; a piece carries it only if its own roots reach it)
                from . import floor_study
                floor_study.move_out(plan, floor_study.class_tags(plan, name.replace("_", " ")))
            if options.scale_floor is not None:
                # (a bound: the floor's tags shrunk by this factor, as if made smaller or moved out of the floor)
                for t in sp.bits_of(plan.floor_bits):
                    plan.tag_best[t] = int(plan.tag_best[t] * options.scale_floor)
                tag_diet.recompute(plan)
            if options.zero:
                # (a bound, not a lever: tags above the floor cost nothing, or no tag costs anything)
                floor = set(sp.bits_of(plan.floor_bits))
                for t in range(len(plan.tag_best)):
                    if options.zero == "all" or (t in floor) == (options.zero == "floor"):
                        plan.tag_best[t] = 0
                tag_diet.recompute(plan)
            result, _ = sp.plan_mission(path, options, [budget], plan=plan)
            floor = plan.floor_bytes - tag_diet.shared_saving(plan, plan.floor_bits)
            key = sp.plan_key(budget, "doors")
            row = {"floor": floor, "summary": sp.mission_summary_row(result, budget), "per_bsp": {}}
            for b in result["bsps"]:
                p = b["plans"][key]
                if p["fits"]:
                    pieces = [{"tags": b["whole"]["tags"], "bsp": b["whole"]["bsp"], "clusters": b["clusters"]}]
                    cuts = 0
                else:
                    pieces = [{"tags": q["cost"]["tags"], "bsp": q["cost"]["bsp"], "clusters": len(q["clusters"]),
                               "fits": q["fits"]} for q in p["pieces"]]
                    cuts = len(p["cuts"])
                row["per_bsp"][b["name"]] = {"pieces": pieces, "cuts": cuts, "clusters": b["clusters"]}
            report["levels"][level] = row
        report["seconds"] = time.time() - began
        out.append(report)
        s = report["levels"][levels[-1]]["summary"]
        print(report["map"], levels[-1], f"{s['pieces']} pieces / {s['cuts']} load points", s["over"], flush=True)
        if options.json:
            options.json.write_text(json.dumps(out, indent=1, default=str))
    return 0

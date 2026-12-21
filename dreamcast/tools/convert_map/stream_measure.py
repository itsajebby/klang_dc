"""What streaming the characters from disc would buy the campaign: a piece
carries the tags of only a few character types at once, and the others are
read when their encounter spawns.

    convert_map stream-measure MAP... [--budget MB ...] [--counts N ...] [--layouts union|slots|shared ...]
                                       [--levels exact|visual|timing ...] [--json OUT]

split-plan's piece carries the closure of every encounter with a position
in it: each actor variant's characters, their animations, weapons, effects
and dialogue. Here the actor variants of a piece's encounters are sorted by
the bytes their closures add over the mission's floor, the N largest stay
resident (the worst case for N characters in play together), and the rest
are streamed: they cost no resident bytes, and a read of their closure
(the largest of them is the stall when its encounter spawns). Everything
else a piece carries is resident as before: placed scenery, vehicles and
bipeds, scripts' tags, the BSP's references, the floor. An actor named by
a script as well (not only by an encounter) stays resident.

--layouts: union (the N largest packs' bytes summed: the first measurement), slots
(an arena of N slots, each the size of the piece's largest pack, a pack
self-contained: a tag two packs hold is in both) and shared (as slots, with
the tags two of the piece's packs share held resident once, outside the
slots). Each level of tag_diet's reductions is applied in turn (exact, visual,
timing) and the plan run for each N; N = "all" is the unstreamed plan. What
it does not measure: the read's time, whether an encounter's characters can
be known early enough to start it (predicted resources name them per
cluster), and a character that persists after its encounter (a squad that
follows the player stays resident while it does).
"""

import json
import time

from . import split_plan as sp
from . import tag_diet
from .tag_diet import LEVELS

DEFAULT_COUNTS = (4, 3, 2, 1)
LAYOUTS = ("union", "slots", "shared")


def stats_of(result, budget):
    """pieces, load points, BSPs over, and the streaming's volume for one run"""
    key = sp.plan_key(budget, "doors")
    pieces = cuts = over = 0
    swap = 0
    streamed_total = streamed_max_piece = shared_max = packs_max = 0
    count = 0
    for row in result["bsps"]:
        plan = row["plans"][key]
        if plan["fits"]:
            pieces += 1
            count += 1
            continue
        pieces += len(plan["pieces"])
        cuts += len(plan["cuts"])
        over += any(not p["fits"] for p in plan["pieces"])
        for p in plan["pieces"]:
            s = p["cost"].get("streamed")
            if s:
                swap = max(swap, s[2])
                streamed_total += s[1]
                shared_max = max(shared_max, s[3])
                packs_max = max(packs_max, s[0])
                streamed_max_piece = max(streamed_max_piece, s[1])
                count += 1
    return {"pieces": pieces, "cuts": cuts, "over": over, "largest_swap": swap,
            "streamed_mean": streamed_total / count if count else 0, "streamed_max": streamed_max_piece,
            "shared_max": shared_max, "packs_max": packs_max}


def run(options) -> int:
    budgets = options.budget or [sp.DEFAULT_BUDGETS[0]]
    counts = list(options.counts or DEFAULT_COUNTS)
    layouts = options.layouts or ["union"]
    levels = options.levels or ["exact", "timing"]
    sp.VARIANTS = ("doors",)
    reports = []
    for path in options.maps:
        began = time.time()
        plan = sp.Plan(path, options)
        diet = tag_diet.Diet(plan, coarse=True)
        report = {"map": plan.name, "budgets": budgets, "runs": {}}
        for level in ("today",) + LEVELS:
            if level != "today":
                tag_diet.apply(plan, diet, level)
            if level not in levels:
                continue
            plan.prepare_stream()
            runs = [(None, "union")] + [(n, layout) for layout in layouts for n in counts]
            for n, layout in runs:
                plan.stream_n, plan.stream_layout = n, layout
                result, _ = sp.plan_mission(path, options, budgets, plan=plan)
                for b in budgets:
                    report["runs"][f"{level} {'all' if n is None else n} {layout if n else '-'} {b}"] = stats_of(result, b)
            plan.stream_n, plan.stream_layout = None, "union"
        report["seconds"] = time.time() - began
        reports.append(report)
        row = report["runs"]
        b = budgets[0]
        print(report["map"], " ".join(
            f"{level}:all " + f"{row[f'{level} all - {b}']['pieces']}p{row[f'{level} all - {b}']['cuts']}c " + " ".join(
                f"{layout[:2]}{n}=" + f"{row[f'{level} {n} {layout} {b}']['pieces']}p{row[f'{level} {n} {layout} {b}']['cuts']}c"
                for layout in layouts for n in counts) for level in levels), flush=True)
        if options.json:
            options.json.write_text(json.dumps(reports, indent=1))
    return 0

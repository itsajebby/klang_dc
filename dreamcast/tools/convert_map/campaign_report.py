"""The campaign tables of phase C, from tag-diet's JSON (one file per mission).

    convert_map campaign-report DIET_JSON... [--markdown]

tag-diet MAP --coarse --budget 5.51 5.855 6.1 6.4 --json OUT.json runs
split-plan at each budget with the geometry as phase 2's GEOM blocks (the
meshlets), the per-piece tag set and the packed collision, then with the
exact tag diet, then with the visual reductions on top, then the timing
ones (tag_diet.LEVELS). This reads those runs and prints, per budget:
pieces and load points for each level, side by side, and the pieces still
over. Measurement only.
"""

import json
from pathlib import Path

LEVELS = ("today", "exact", "visual", "timing")
HEADINGS = {"today": "meshlets, per-piece tags, packed collision", "exact": "+ exact tag diet",
            "visual": "+ visual", "timing": "+ timing"}


def load(paths):
    reports = []
    for path in paths:
        reports.extend(json.loads(Path(path).read_text()))
    order = ["a10", "a30", "a50", "b30", "b40", "c10", "c20", "c40", "d20", "d40"]
    reports.sort(key=lambda r: order.index(r["map"]) if r["map"] in order else 99)
    return reports


def budgets_of(reports):
    keys = list(reports[0]["plans"]["today"]["doors"])
    return sorted(keys, key=float)


def cell(row):
    over = len(row["over"])
    return f"{row['pieces']} / {row['cuts']}" + (f" ({over} BSPs over)" if over else "")


def table(reports, budget, variant="doors") -> str:
    out = [f"| Mission | BSPs | " + " | ".join(HEADINGS[level] for level in LEVELS) + " |",
           "|---|---:|" + "---:|" * len(LEVELS)]
    totals = {level: [0, 0, 0] for level in LEVELS}
    bsps = 0
    for r in reports:
        row = [r["plans"][level][variant][budget] for level in LEVELS]
        out.append(f"| {r['map']} | {row[0]['bsps']} | " + " | ".join(cell(x) for x in row) + " |")
        bsps += row[0]["bsps"]
        for level, x in zip(LEVELS, row):
            totals[level][0] += x["pieces"]
            totals[level][1] += x["cuts"]
            totals[level][2] += len(x["over"])
    out.append(f"| **all ten** | {bsps} | " + " | ".join(
        f"**{totals[level][0]} / {totals[level][1]}**" + (f" ({totals[level][2]} BSPs over)" if totals[level][2] else "")
        for level in LEVELS) + " |")
    return "\n".join(out)


def floors(reports) -> str:
    out = ["| Mission | Floor today | exact | visual | timing |", "|---|---:|---:|---:|---:|"]
    for r in reports:
        out.append(f"| {r['map']} | " + " | ".join(
            f"{r['plans'][level]['floor_bytes'] / 1048576:.2f}" for level in LEVELS) + " |")
    return "\n".join(out)


def markdown(reports) -> str:
    out = []
    for budget in budgets_of(reports):
        out.append(f"### {float(budget):.3f} MiB, doors closed behind the player (pieces / load points)")
        out.append("")
        out.append(table(reports, budget))
        out.append("")
    for budget in budgets_of(reports):
        out.append(f"### {float(budget):.3f} MiB, seamless (a cut carries what each side sees of the other)")
        out.append("")
        out.append(table(reports, budget, "seamless"))
        out.append("")
    out.append("### The floor every piece carries, MiB")
    out.append("")
    out.append(floors(reports))
    return "\n".join(out)


def run(options) -> int:
    reports = load(options.files)
    print(markdown(reports))
    return 0

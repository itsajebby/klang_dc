"""HVIS: the visibility set baked per cell (phase HV1; an internal note; FORMAT.md, "HVIS").

Run on the trimmed map (its GEOM blocks: the targets and the occluders) with the original map beside it
(--hv-original: its solid structure bounds the eye region). The bake is dreamcast/tools/host/hv_prove.c, compiled on
demand to build/hv_prove; it takes hours on the open maps, so its output is kept in its own cache
(<main checkout>/build/hv-bake-cache/<key>/), keyed by the bake's inputs (the four files hv_bake.py writes), its options
and HV_BAKE_VERSION, never by the converter's other sources: a conversion that changes something else packs the cached
sets again in seconds. A bake whose sampled check sees a meshlet a set drops fails the conversion.

Off unless named (--with hv): nothing reads the section until HV2's runtime."""
import hashlib
import os
import shutil
import subprocess
import struct
import tempfile
import time
from pathlib import Path

from .. import hv_bake
from ..registry import Plugin, Result, register
from ..xbox_map import XboxMap

ROOT = Path(__file__).resolve().parents[4]
SOURCE = ROOT / "dreamcast/tools/host/hv_prove.c"
TOOL = ROOT / "build/hv_prove"
# (the bake: every 2, 1 and 0.5 wu cell's set, proven down to 0.0625 wu boxes, the sampled check from 8 eye points a cell)
BAKE_OPTIONS = ["--out-level", "2", "--leaf-level", "5", "--check-points", "8"]
INPUTS = ("targets.bin", "occluders.bin", "walls.bin", "floors.bin")
# (phase HV4's extras bake: the same inputs, the meshlets as context targets, then the extras' targets)
INPUTS_X = ("targets_x.bin", "occluders.bin", "walls.bin", "floors.bin")
# (phase HPB's piece bake: the same inputs, a target a G1 piece)
INPUTS_P = ("targets_p.bin", "occluders.bin", "walls.bin", "floors.bin")


def main_checkout() -> Path:
    common = subprocess.run(["git", "-C", str(ROOT), "rev-parse", "--path-format=absolute", "--git-common-dir"],
                            capture_output=True, text=True).stdout.strip()
    return Path(common).parent if common else ROOT


def tool() -> Path:
    if not (TOOL.exists() and TOOL.stat().st_mtime >= SOURCE.stat().st_mtime):
        TOOL.parent.mkdir(parents=True, exist_ok=True)
        subprocess.run(["cc", "-O2", str(SOURCE), "-o", str(TOOL), "-lm"], check=True)
    return TOOL


def bake_key(folder: Path, inputs=INPUTS) -> str:
    version = subprocess.run([str(tool()), "--version"], capture_output=True, text=True, check=True).stdout.strip()
    digest = hashlib.sha256(f"hv-bake {version} {' '.join(BAKE_OPTIONS)}\n".encode())
    for name in inputs:
        digest.update(name.encode() + b"\0" + (folder / name).read_bytes())
    return digest.hexdigest()[:40]


def baked(folder: Path, jobs: int, cache: Path, extras: bool = False, pieces: bool = False) -> Path:
    """the cache entry holding sets.bin and subs.bin for these inputs, baked now if missing (extras: phase HV4's bake of the
    extra targets, targets_x.bin, over the same cells; pieces: phase HPB's, a target a G1 piece, targets_p.bin)"""
    inputs = INPUTS_X if extras else INPUTS_P if pieces else INPUTS
    entry = cache / bake_key(folder, inputs)
    if (entry / "sets.bin").exists() and (entry / "subs.bin").exists():
        return entry
    # port: (phase BD288) HALO_HV_NO_BAKE=1 refuses a bake that is not cached (a base disc's gate and conversion must
    # reuse the bakes; a missing one is reported, not baked for hours unasked). An environment word: no key or stamp change.
    if os.environ.get("HALO_HV_NO_BAKE") == "1":
        raise RuntimeError(f"hv: no cached bake {entry.name} for {folder} ({inputs[0]}), and HALO_HV_NO_BAKE=1")
    work =Path(tempfile.mkdtemp(dir=cache, prefix=".bake-"))
    try:
        log = work / "bake.txt"
        try:
            with open(log, "w") as out:
                subprocess.run([str(tool()), "--bake", str(folder / "occluders.bin"),
                                str(folder / inputs[0]),
                                str(folder / "floors.bin"), str(work / "sets.bin"), "--walls", str(folder / "walls.bin"),
                                "--subs-out", str(work / "subs.bin"), "--jobs", str(jobs)] + BAKE_OPTIONS,
                               stdout=out, stderr=subprocess.STDOUT, check=True)
            text = log.read_text()
            if "CHECK FAIL" in text:
                raise RuntimeError(f"hv: the bake's sampled check saw a meshlet a set drops (see {log})")
        except BaseException:
            # port: (phase BD285) a failed bake's log is kept (BFS lost one with its work folder)
            kept = cache / f"failed-{entry.name[:12]}-{int(time.time())}.txt"
            if log.exists():
                shutil.copy(log, kept)
            print(f"hv: the bake failed; its log is kept at {kept}", flush=True)
            raise
        for name in inputs:
            shutil.copy(folder / name, work / name)
        os.replace(work, entry)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    return entry


@register
class HvisPlugin(Plugin):
    name = "hv"
    section_id = b"HVIS"
    version = 1
    order = 50
    default = False

    @classmethod
    def add_arguments(cls, parser) -> None:
        group = parser.add_argument_group("hv (HVIS: the visibility set baked per cell)")
        group.add_argument("--hv-original", type=Path, default=None,
                           help="the original (untrimmed) unpacked map: its solid structure bounds the eye region")
        group.add_argument("--hv-budget", type=float, default=192.0, help="the section's size at most, KB (192)")
        # port: (phase BD285) HALO_HV_JOBS sets the default, so an overnight bake can use more workers without changing the
        # convert arguments (--hv-jobs would change the convert cache's key and the stamp's words)
        group.add_argument("--hv-jobs", type=int, default=int(os.environ.get("HALO_HV_JOBS", "2")),
                           help="the bake's workers when it is not cached (2; HALO_HV_JOBS)")
        group.add_argument("--hv-cache", type=Path, default=None,
                           help="the bake cache (default <main checkout>/build/hv-bake-cache)")
        group.add_argument("--hv-vw", choices=("all", "none"), default="none",
                           help="with --hv-extras ...,vw: which cells the walk's bit marks walk-free (VW): all of them, or none. "
                                "The per-cell rule (the rectangles' worth against the walk's cost) is not designed: the internal notes/"
                                "phase-hv4-cell-extras.md, Result")
        group.add_argument("--hv-extras", default="", metavar="LIST",
                           help="phase HV4 (an internal note): more bits a cell, baked in a run of their own "
                                "over the same cells (its own cache entry; the meshlets' bake is not redone), a comma list of "
                                "clusters (C1: the clusters one of whose portals an eye of the cell can see), vw (the walk's bit, with clusters). The header is "
                                "extended (FORMAT.md, HVIS); a map without them reads as before. Default: none")

    def extras(self, xmap, folder, wanted, meshlets, jobs, cache, vw_all=False):
        """phase HV4: the extras' bits a cell, from a bake of their targets over the same cells. Returns (the counts a set
        holds after the meshlets', their costs for the choice, {level: {key: hidden bytes}}); the bytes in the order of
        hv_bake.EXTRA_KEYS: clusters, statics, units, vw"""
        for w in wanted:
            if w not in ("clusters", "vw"):
                raise SystemExit(f"hv: --hv-extras {w}: not built (clusters, vw)")
        if "vw" in wanted and "clusters" not in wanted:
            raise SystemExit("hv: --hv-extras vw needs clusters (VW renders the cell's clusters)")
        portals, nclusters = hv_bake.portals_of(xmap)
        fans = [hv_bake.two_sided_fan(v) if v else [] for _, _, v in portals]
        listed = [i for i, fan in enumerate(fans) if fan]
        context = hv_bake.write_extras_targets(folder, [[fans[i] for i in listed]])
        assert context == meshlets, (context, meshlets)
        entry = baked(folder, jobs, cache, extras=True)
        sets_x = hv_bake.read_sets(entry / "sets.bin")
        out = {}
        for level in sets_x:
            out[level] = {}
            for key, raw in sets_x[level].items():
                hidden = [0] * len(portals)
                for slot, i in enumerate(listed):
                    hidden[i] = raw[context + slot]
                out[level][key] = hv_bake.cluster_hidden(hidden, portals, fans, nclusters) + (
                    bytes([1 if vw_all else 0]) if "vw" in wanted else b"")
        # (the cost of a cluster a view need not walk: N117's per-cluster work, G1C's cycles: 0.3 ms at 200,000 cycles a ms)
        extra = dict(clusters=nclusters)
        if "vw" in wanted:
            extra["vw"] = 1
        return extra, [60000.0] * nclusters + ([0.0] if "vw" in wanted else []), out

    def convert(self, xmap, options) -> Result:
        if options.hv_original is None:
            raise SystemExit("hv: --hv-original names the original map (its solid structure bounds the eye region)")
        cache = options.hv_cache or main_checkout() / "build/hv-bake-cache"
        cache.mkdir(parents=True, exist_ok=True)
        wanted = [w for w in options.hv_extras.split(",") if w]
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            # (phase ML: a map converted with --trim-meshlet-merge is baked as its unmerged meshlets, so the cached bake serves,
            # and each merged meshlet is hidden where all its members are)
            merge = hv_bake.merge_groups(xmap)
            inputs = hv_bake.write_inputs(xmap, folder, XboxMap(str(options.hv_original)))
            entry = baked(folder, options.hv_jobs, cache)
            sets = hv_bake.read_sets(entry / "sets.bin")
            subs = hv_bake.read_sub_boxes(entry / "subs.bin")
            costs = hv_bake.meshlet_costs(folder / "targets.bin")
            unmerged_count = len(costs)
            if merge:
                assert merge[0] == unmerged_count, (merge[0], unmerged_count)
                hv_bake.write_targets(folder / "targets_merged.bin", hv_bake.targets_of(xmap, unmerged=False))
                costs = hv_bake.meshlet_costs(folder / "targets_merged.bin")
                sets = hv_bake.merge_sets(sets, merge[1])
                inputs["unmerged_meshlets"] = unmerged_count
            extra, extra_costs = None, []
            if wanted:
                extra, extra_costs, extra_bytes = self.extras(xmap, folder, wanted, unmerged_count, options.hv_jobs, cache, options.hv_vw == "all")
                for level in sets:
                    if set(sets[level]) != set(extra_bytes[level]):
                        raise RuntimeError(f"hv: the extras' bake has other cells than the meshlets' at level {level}")
                    for key in sets[level]:
                        sets[level][key] = sets[level][key] + extra_bytes[level][key]
        chosen, masks, report = hv_bake.choose(sets, subs, costs + extra_costs, options.hv_budget * 1024, extra, len(costs))
        payload = hv_bake.pack(chosen, masks, len(costs), extra)
        report.update(inputs=inputs, bake=entry.name, extra=extra,
                      extra_hidden=hv_bake.extras_stats(chosen, len(costs), extra) if extra else None)
        return Result(payload, count=len(chosen), flags=sum(1 << level for level in {lv for lv, key in chosen}), report=report,
                      summary=f"{len(costs)} meshlets{' + ' + str(extra) if extra else ''}; {report['cells_2wu']} cells at 2 wu, "
                              f"{report['cells_1wu']} at 1 wu, {report['cells_05wu']} at 0.5 wu; {len(payload)} bytes "
                              f"(bake {entry.name[:12]})")


def cap_of(text: str, name: str) -> float:
    """(phase HPB) --hv-pieces-cap's figure for the map named, KB (0: none)"""
    text = text.strip()
    if not text:
        return 0.0
    if "=" not in text:
        return float(text)
    for word in text.split(","):
        key, _, value = word.partition("=")
        if key.strip().lower() == name.lower():
            return float(value)
    return 0.0


@register
class HvPiecesPlugin(Plugin):
    """HVPS (phase HPB, an internal note; design an internal note section 6):
    HV's sets a bit a G1 piece, beside HVIS's a bit a meshlet: the runtime draws a piece only where its meshlet's bit and its
    own are both set. Baked by the same prover over the same cells (its own cache entry, keyed by targets_p.bin: HVIS's bake
    is not redone); the cells chosen by HV1's chooser, each cell's take counted beyond what HVIS's own set there hides, inside
    a cap on the section and the views' buffers together (--hv-pieces-cap, a figure a map). A map without
    pieces, or no cap, gets no section (an older program skips HVPS: the container's major version stays).

    Off unless named (--with hv,hvp): HVIS (hv) is needed beside it."""
    name = "hvp"
    section_id = b"HVPS"
    version = 1
    order = 51
    default = False

    @classmethod
    def add_arguments(cls, parser) -> None:
        group = parser.add_argument_group("hvp (HVPS: HV's sets by G1 piece)")
        group.add_argument("--hv-pieces-cap", default="", metavar="KB|MAP=KB,...",
                           help="the piece section and the views' buffers (4 views, a buffer each) at most, KB: one figure, or "
                                "a figure a map by its name (prisoner=384,damnation=288,hangemhigh=192,boardingaction=160: "
                                "N156's caps, half each map's heap room at most); a map with none (the default): no section")

    def convert(self, xmap, options) -> Result:
        cap = cap_of(options.hv_pieces_cap, xmap.name) * 1024
        order = hv_bake.piece_order(xmap)
        count = sum(len(p) for p in order)
        if cap <= 0 or not count:
            return Result(None, summary=f"no section ({'no cap' if cap <= 0 else 'no pieces'})")
        if "hv" not in options.with_ and "hv" not in (options.only or []):
            raise SystemExit("hvp: HVPS needs HVIS beside it (--with hv,hvp)")
        if options.hv_original is None:
            raise SystemExit("hvp: --hv-original names the original map (its solid structure bounds the eye region)")
        cache = options.hv_cache or main_checkout() / "build/hv-bake-cache"
        cache.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            hv_bake.write_inputs(xmap, folder, XboxMap(str(options.hv_original)))
            costs_u, counts, tri_u = hv_bake.write_piece_targets(folder, xmap)
            entry = baked(folder, options.hv_jobs, cache, pieces=True)
            psets_u = hv_bake.read_sets(entry / "sets.bin")
            subs = hv_bake.read_sub_boxes(entry / "subs.bin")
        # (the chooser's cost of a piece: its own positions and triangles, and its share of its meshlet's passes by triangles)
        costs_c, at = [], 0
        for n in counts:
            total = sum(tri_u[at:at + n]) or 1
            costs_c += [costs_u[at + i] + 3860 * 2.1 * tri_u[at + i] / total for i in range(n)]
            at += n
        # (the runtime's order: HVIS's meshlets, merged or not, each one's pieces)
        flat = [p for pieces in order for p in pieces]
        assert sorted(flat) == list(range(len(costs_u))), "hvp: the pieces' order is not the bake's"
        psets = {level: {key: bytes(raw[p] for p in flat) for key, raw in cells.items()} for level, cells in psets_u.items()}
        costs = [costs_c[p] for p in flat]
        lists, at = [], 0
        for pieces in order:
            lists.append(list(range(at, at + len(pieces))))
            at += len(pieces)
        firsts = [0]
        for pieces in lists:
            firsts.append(firsts[-1] + len(pieces))
        hvis_payload = HvisPlugin().convert(xmap, options).payload
        gains = hv_bake.piece_gains(psets, subs, costs, hvis_payload, lists)
        chosen, masks, report = hv_bake.choose(psets, subs, costs, cap, gains=gains,
                                               packer=lambda c, m: hv_bake.pack_pieces(c, m, firsts),
                                               measure=hv_bake.pieces_held)
        payload = hv_bake.pack_pieces(chosen, masks, firsts)
        held = hv_bake.pieces_held(payload)
        if held > cap:
            return Result(None, report=dict(report, held=held, cap=cap),
                          summary=f"no section: its 2 wu cells alone hold {held} bytes, over the cap {int(cap)}")
        take = sum(gains[level][key] for level, key in chosen)
        full = sum(gains[2].values())
        report.update(bake=entry.name, pieces=count, meshlets=len(order), held=held, cap=cap,
                      share_of_05wu=round(take / full, 3) if full else 1.0,
                      raw_max=struct.unpack_from("<I", payload, 20)[0])
        return Result(payload, count=len(chosen), flags=sum(1 << level for level in {lv for lv, key in chosen}), report=report,
                      summary=f"{count} pieces of {len(order)} meshlets; {report['cells_2wu']} cells at 2 wu, "
                              f"{report['cells_1wu']} at 1 wu, {report['cells_05wu']} at 0.5 wu; {len(payload)} bytes, "
                              f"{held} with the views' buffers (cap {int(cap)}); {100 * report['share_of_05wu']:.0f}% of "
                              f"the 0.5 wu take beyond HVIS (bake {entry.name[:12]})")

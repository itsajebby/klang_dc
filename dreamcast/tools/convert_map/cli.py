"""The converter's command line.

    convert_map convert MAP [-o OUT] [--only NAME,...] [--with NAME,...] [--report JSON] [plug-in options]
    convert_map check MAP CONTAINER [--worst N] [--dump DIR]
    convert_map check-sounds MAP CONTAINER [--worst N] [--json OUT]
    convert_map check-animations MAP CONTAINER [--worst N]
    convert_map check-trim MAP CONTAINER
    convert_map check-relink MAP RELINKED
    convert_map strip TRIMMED CONTAINER -o DISC_MAP
    convert_map texture-measure MAP CONTAINER [MAP CONTAINER ...] [--json OUT]
    convert_map split-measure MAP... [--json OUT] [--markdown] [--trim-lod N] [--no-animations] [--budget BYTES]
    convert_map level-measure MAP... [--json OUT] [--markdown] [--trim-lod N] [--no-animations] [--available BYTES]
    convert_map split-plan MAP... [--budget MB ...] [--markdown] [--json OUT] [--trim-lod N] [--no-animations] [--diet]
    convert_map tag-diet MAP... [--budget MB ...] [--no-plan] [--coarse] [--markdown] [--json OUT]
    convert_map campaign-report DIET_JSON...
    convert_map gate-sites MAP... [--bsp NAME ...] [--lose S] [--seeds N] [--level L] [--lod N] [--coarser] [--json OUT]
    convert_map gate-study MAP... [--budget MB] [--lod N] [--coarser] [--level L] [--json OUT]
    convert_map door-plan MAP... [--gate-area A ...] [--devices] [--lose S ...] [--level L] [--lod N] [--coarser] [--budget MB ...] [--json OUT]
    convert_map floor-study MAP... [--budget MB] [--json OUT]
    convert_map campaign-pieces MAP -o OUT.dccp [--budget MB] [--planner doors|split] [--level L] [--gate-area A] [--lose S] [--lod N] [--no-collision-cut] [--no-bsp-cut] [--align 32|4096] [--check-points N] [--json OUT]
    convert_map lever-measure MAP... [--lod N] [--coarser] [--no-dialogue] [--budget MB] [--levels ...] [--json OUT]
    convert_map stream-measure MAP... [--budget MB ...] [--counts N ...] [--layouts ...] [--levels ...] [--json OUT]
    convert_map materials MAP... [--json OUT] [--entries]

convert reads an unpacked Xbox map (unpack_map.py; relinked by
relink_map.py or not) and writes the Dreamcast map container beside it
(MAP with .dcm for .map) or to OUT. check decodes the container's
textures back to RGBA and compares each with the Xbox's decode: PSNR per
texture, the worst ones, and the Xbox's bytes against the PVR's.
check-sounds does the same for the sounds (check_sounds.py): SNR of the
AICA's decode against the Xbox's, and the Xbox's bytes against the AICA's.
check-animations decodes every encoded
animation and measures its error against the Xbox frames; check-trim
checks the trimmed tag data against the map's (check_trim.py), and
check-relink a map relink_map.py relinked against the map unrelinked.
split-measure measures a mission cut into parts at its BSP switches: each
part's tags, through the schemas' references, and its trimmed resident
size (split_measure.py).

level-measure measures how small each BSP and each single-BSP part's tag data
get with the compressions that don't change gameplay, each encoded and
decoded back (level_measure.py).

split-plan finds where each BSP over the budget would be cut into smaller
pieces (connected sets of its clusters) to fit, and describes each cut in
the level's own terms (split_plan.py); --diet applies tag_diet's exact
reductions first.

materials is the material classifier's coverage report (materials.py):
every shader tag of each map by material type, the approximations by
reason, and the shaders left unclassified (the runtime's placeholder).

tag-diet measures what each character type and the floor bring to a
piece, and what each reduction (exact, visual or timing) saves, then
re-runs split-plan with the exact ones (tag_diet.py).
"""

import argparse
import json
import sys
import time
from pathlib import Path

from . import container, stamp, tiers
from .registry import discover


def relinked_map(path: Path):
    """the map, relinked to the Dreamcast's tag cache in memory if it isn't
    (as it was, if its tag data does not fit the tag cache)"""
    from .xbox_map import XboxMap
    data = bytearray(path.read_bytes())
    if data[0x18:0x1C] != b"DCRL":
        sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
        from relink_map import relink
        try:
            print(relink(data, str(path)))
        except ValueError as error:
            print(f"{error}: its tag data passes through linked to the Xbox's tag cache")
            data = bytearray(path.read_bytes())
    return XboxMap(path, data)


def convert(options, plugins) -> None:
    started = time.time()
    xmap = relinked_map(options.source)
    chosen = [plugin for plugin in plugins
              if (plugin.name in options.only if options.only else plugin.default or plugin.name in options.with_)]
    sections, report = [], {"map": xmap.name, "source": str(options.source), "sections": {}}
    for plugin in chosen:
        began = time.time()
        result = plugin().convert(xmap, options)
        report["sections"][plugin.name] = result.report
        print(f"{plugin.name}: {result.summary} ({time.time() - began:.1f} s)")
        if result.payload is None:
            # (phase HPB: a plug-in that makes no section for this map, as hvp for a map without pieces)
            continue
        sections.append(container.Section(plugin.section_id, plugin.version, result.payload, result.count, result.flags))
    # (the map stamp, stamp.py: what this map was made with, 32 bytes, a section a reader may skip)
    sections.append(container.Section(stamp.SECTION_ID, stamp.SECTION_VERSION, stamp.payload(
        options.stamp_trim_args, options.stamp_convert_args, options.stamp_tag_cache_size, options.stamp_script_nodes), 1, 0))
    out = container.write(sections, xmap.tag_checksum, xmap.file_length,
                          container.FLAG_TAGS_RELINKED if xmap.relinked else 0)
    target = options.output or options.source.with_suffix(".dcm")
    target.write_bytes(out)
    print(f"{target}: {len(out)} bytes, {len(sections)} sections ({time.time() - started:.1f} s)")
    from . import results
    if results.COUNTS:
        print(f"results: {results.summary()}")
    if options.report:
        options.report.write_text(json.dumps(report, indent=1))


def main(argv=None) -> None:
    plugins = discover()
    parser = argparse.ArgumentParser(prog="convert_map", description=__doc__.splitlines()[0])
    commands = parser.add_subparsers(dest="command", required=True)
    convert_parser = commands.add_parser("convert", help="an Xbox map to a Dreamcast map container")
    convert_parser.add_argument("source", type=Path, metavar="MAP")
    convert_parser.add_argument("-o", "--output", type=Path)
    convert_parser.add_argument("--tier", choices=tiers.NAMES, default="xbox",
                                help="the textures' caps, the models' triangles and the effects, sized down together (tiers.py)")
    convert_parser.add_argument("--effects-tier", choices=tiers.EFFECTS_NAMES, default=None,
                                help="the effects alone at this tier (tiers.py's EFFECTS; default: --tier's)")
    convert_parser.add_argument("--model-tier", choices=tiers.NAMES, default=None,
                                help="the models alone at this tier (its triangles; textures and effects --tier's)")
    convert_parser.add_argument("--model-max-error", type=float, default=None, metavar="FRACTION",
                                help="a model tier's collapse refused past this share of its piece's size "
                                     "(default tiers.MODEL_MAX_ERROR; 0.02 in a quarter view is 0.01's pixels)")
    convert_parser.add_argument("--only", type=lambda text: text.split(","), default=[],
                                help=f"only these plug-ins ({', '.join(p.name for p in plugins)})")
    convert_parser.add_argument("--with", dest="with_", type=lambda text: text.split(","), default=[],
                                help="also these plug-ins, which run only when named ("
                                     + ", ".join(p.name for p in plugins if not p.default) + ")")
    convert_parser.add_argument("--report", type=Path, help="write what each plug-in did as JSON")
    # (the map stamp, stamp.py: make_disc.sh passes what the converter cannot see, the trim and convert arguments it ran
    # with and the tag cache size; the form --stamp-trim-args=... keeps argparse from reading their dashes as options)
    convert_parser.add_argument("--stamp-trim-args", default="", metavar="ARGS", help="the stamp's trim arguments")
    convert_parser.add_argument("--stamp-convert-args", default="", metavar="ARGS", help="the stamp's convert arguments")
    convert_parser.add_argument("--stamp-tag-cache-size", type=lambda text: int(text, 0), default=0, metavar="BYTES")
    convert_parser.add_argument("--stamp-script-nodes", type=int, default=256, metavar="N")
    for plugin in plugins:
        plugin.add_arguments(convert_parser)
    check_parser = commands.add_parser("check", help="a container's textures against the Xbox map's")
    check_parser.add_argument("source", type=Path, metavar="MAP")
    check_parser.add_argument("container", type=Path, metavar="CONTAINER")
    check_parser.add_argument("--worst", type=int, default=12, help="how many of the worst to list")
    check_parser.add_argument("--dump", type=Path, help="write each texture and its reference as PNGs here")
    check_parser.add_argument("--json", type=Path, help="write every texture's measurements as JSON")
    sounds_parser = commands.add_parser("check-sounds", help="a container's sounds against the Xbox map's")
    sounds_parser.add_argument("source", type=Path, metavar="MAP")
    sounds_parser.add_argument("container", type=Path, metavar="CONTAINER")
    sounds_parser.add_argument("--worst", type=int, default=12, help="how many of the worst to list")
    sounds_parser.add_argument("--json", type=Path, help="write every sound's measurements as JSON")
    animations_parser = commands.add_parser("check-animations", help="a container's animations against the map's")
    animations_parser.add_argument("source", type=Path, metavar="MAP")
    animations_parser.add_argument("container", type=Path, metavar="CONTAINER")
    animations_parser.add_argument("--worst", type=int, default=12, help="how many of the worst to list")
    trim_parser = commands.add_parser("check-trim", help="a container's trimmed tag data against the map's")
    trim_parser.add_argument("source", type=Path, metavar="MAP")
    trim_parser.add_argument("container", type=Path, metavar="CONTAINER")
    texture_parser = commands.add_parser("texture-measure",
                                         help="a mission's converted textures by class, BSP and view (texture_measure.py)")
    texture_parser.add_argument("paths", nargs="+", metavar="MAP CONTAINER",
                                help="pairs: an Xbox map and the container converted from it")
    texture_parser.add_argument("--json", type=Path, help="write the measurements as JSON")
    geometry_parser = commands.add_parser("check-geometry", help="every GEOM block against the Xbox vertices")
    geometry_parser.add_argument("source", type=Path, metavar="MAP")
    geometry_parser.add_argument("--json", type=Path, help="write every block's measurements as JSON")
    geometry_parser.add_argument("--geom-shared-positions", action="store_true",
                                 help="the structure's blocks as version 2 (geometry.py), checked against version 1's")
    geometry_parser.add_argument("--trim-fp-facing", action="store_true",
                                 help="the first person's facing meshlets, marked (geometry.py, fp_pose.py; phase N61)")
    geometry_parser.add_argument("--trim-fp-dark", action="store_true",
                                 help="the first person's dark meshlets, marked by animation (fp_dark.py; phase FP1)")
    geometry_parser.add_argument("--trim-fp-unseen", choices=("on", "count", "count-frames"), nargs="?", const="on", default=None,
                                 help="the first person's never-seen triangles left out (fp_unseen.py; phase FPS)")
    geometry_parser.add_argument("--trim-standins", choices=("on", "off"), default="off",
                                 help="the map's stand-ins above reach spliced in first (standins.py; phase DAM1)")
    geometry_parser.add_argument("--trim-fold-fixtures", action="store_true",
                                 help="the light fixtures folded into the structure first (fixtures_fold.py; phase FS)")
    geometry_parser.add_argument("--trim-meshlet-merge", action="store_true",
                                 help="the structure's meshlets merged by nearness, checked (meshlet_merge.py; phase ML)")
    geometry_parser.add_argument("--trim-geom-pieces", action="store_true",
                                 help="the structure's meshlets in subcluster pieces with their tables, checked "
                                      "(geometry.py; phase G1)")
    report_parser = commands.add_parser("campaign-report", help="phase C's tables from tag-diet's JSON, one file a mission")
    report_parser.add_argument("files", nargs="+", metavar="DIET_JSON")
    sites_parser = commands.add_parser("gate-sites", help="the narrowest places to build the gates a blocked BSP lacks (gate_sites.py)")
    sites_parser.add_argument("maps", type=Path, nargs="+", metavar="MAP", help="packed or unpacked")
    sites_parser.add_argument("--bsp", nargs="+", metavar="NAME")
    sites_parser.add_argument("--lose", type=float, default=0.25, help="the share of a fight's positions a gate may separate (0.25)")
    sites_parser.add_argument("--seeds", type=int, default=12, help="random orders of the planner's merge (12)")
    sites_parser.add_argument("--budget", type=float, help="MiB (5.855)")
    sites_parser.add_argument("--level", choices=("exact", "visual", "timing"), default="visual")
    sites_parser.add_argument("--lod", type=int, choices=range(5), default=1, metavar="N")
    sites_parser.add_argument("--coarser", action="store_true")
    sites_parser.add_argument("--json", type=Path)
    sites_parser.add_argument("--no-animations", dest="animations", action="store_false")
    sites_parser.add_argument("--no-geometry", dest="geometry", action="store_false")
    gate_parser = commands.add_parser("gate-study", help="where a gate could be made in the BSPs doorways cannot cut (gate_study.py)")
    gate_parser.add_argument("maps", type=Path, nargs="+", metavar="MAP", help="packed or unpacked")
    gate_parser.add_argument("--budget", type=float, help="MiB (5.855)")
    gate_parser.add_argument("--level", choices=("exact", "visual", "timing"), default="visual")
    gate_parser.add_argument("--lod", type=int, choices=range(5), default=1, metavar="N")
    gate_parser.add_argument("--coarser", action="store_true")
    gate_parser.add_argument("--json", type=Path)
    gate_parser.add_argument("--no-animations", dest="animations", action="store_false")
    gate_parser.add_argument("--no-geometry", dest="geometry", action="store_false")
    door_parser = commands.add_parser("door-plan", help="cut only at doorways, with every encounter whole (door_plan.py)")
    door_parser.add_argument("maps", type=Path, nargs="+", metavar="MAP", help="packed or unpacked")
    door_parser.add_argument("--gate-area", type=float, nargs="+", metavar="A", help="largest total portal area of a gate, world units squared (8)")
    door_parser.add_argument("--devices", action="store_true", help="a gate also needs a door, lift or the like within 3 units")
    door_parser.add_argument("--relaxed", action="store_true", help="an encounter may be cut (--lose 1)")
    door_parser.add_argument("--lose", type=float, nargs="+", metavar="S",
                             help="the share of an encounter's positions a cut may separate from the rest (0: none)")
    door_parser.add_argument("--compare-relaxed", action="store_true", help="run strict and relaxed")
    door_parser.add_argument("--level", choices=("exact", "visual", "timing"), default="visual")
    door_parser.add_argument("--lod", type=int, choices=range(5), default=1, metavar="N")
    door_parser.add_argument("--coarser", action="store_true")
    door_parser.add_argument("--budget", type=float, nargs="+", metavar="MB")
    door_parser.add_argument("--json", type=Path)
    door_parser.add_argument("--no-animations", dest="animations", action="store_false")
    door_parser.add_argument("--no-geometry", dest="geometry", action="store_false")
    pieces_parser = commands.add_parser("campaign-pieces", help="a campaign mission written as one floor and its pieces (campaign_pieces.py; campaign only)")
    pieces_parser.add_argument("map", type=Path, metavar="MAP", help="the Xbox map, packed or unpacked")
    pieces_parser.add_argument("-o", "--output", type=Path, required=True, help="the mission's file (.dccp)")
    pieces_parser.add_argument("--budget", type=float, default=5.977, metavar="MB",
                               help="a piece's tags and BSP part: the campaign's tag cache, MiB (5.977)")
    pieces_parser.add_argument("--planner", choices=("doors", "split"), default="doors")
    pieces_parser.add_argument("--level", choices=("exact", "visual", "timing"), default="exact",
                               help="the tag diet's level the cut is planned at (the diet itself is not built)")
    pieces_parser.add_argument("--gate-area", type=float, default=40.0, metavar="A")
    pieces_parser.add_argument("--lose", type=float, default=0.1, metavar="S")
    pieces_parser.add_argument("--lod", type=int, choices=range(5), default=1, metavar="N")
    pieces_parser.add_argument("--coarser", action="store_true")
    pieces_parser.add_argument("--no-animations", dest="animations", action="store_false")
    pieces_parser.add_argument("--json", type=Path)
    pieces_parser.add_argument("--no-collision-cut", dest="collision_cut", action="store_false",
                               help="keep each piece's collision BSP whole (piece_cut.py's collision cut is on)")
    pieces_parser.add_argument("--no-bsp-cut", dest="bsp_cut", action="store_false",
                               help="keep the BSP's other blocks whole (its leaves' surface references, the other "
                                    "clusters' subclusters, surface indices and predicted resources)")
    pieces_parser.add_argument("--align", type=int, choices=(32, 4096), default=32, metavar="BYTES",
                               help="the tags' end and the BSP part's base aligned to this (32; CPF's was 4096)")
    pieces_parser.add_argument("--check-points", type=int, default=3000, metavar="N",
                               help="points sampled in each piece's clusters for the collision checker (3000)")
    floor_parser = commands.add_parser("floor-study", help="the floor of a mission's pieces, what could leave it, a mission-wide layout")
    floor_parser.add_argument("maps", type=Path, nargs="+", metavar="MAP", help="packed or unpacked")
    floor_parser.add_argument("--budget", type=float, help="MiB (5.855)")
    floor_parser.add_argument("--json", type=Path)
    floor_parser.add_argument("--trim-lod", type=int, choices=range(5), default=1, metavar="N")
    floor_parser.add_argument("--no-animations", dest="animations", action="store_false")
    floor_parser.add_argument("--no-geometry", dest="geometry", action="store_false")
    lever_parser = commands.add_parser("lever-measure", help="more levers on the pieces, and where the load points fall")
    lever_parser.add_argument("maps", type=Path, nargs="+", metavar="MAP", help="packed or unpacked")
    lever_parser.add_argument("--lod", type=int, choices=range(5), default=1, metavar="N")
    lever_parser.add_argument("--coarser", action="store_true", help="animations at 2^-8 in the visual level")
    lever_parser.add_argument("--no-dialogue", action="store_true", help="no spoken dialogue")
    lever_parser.add_argument("--zero", choices=("own", "floor", "all"), help="a bound: tags above the floor (own), the floor's, or all tags cost nothing")
    lever_parser.add_argument("--move-out", nargs="+", choices=("debug_font", "fonts", "weapons", "other_characters"),
                              help="classes of floor tags that leave the floor (floor_study.py)")
    lever_parser.add_argument("--scale-floor", type=float, help="a bound: the floor's tags at this fraction of their size")
    lever_parser.add_argument("--budget", type=float, help="MiB (5.855)")
    lever_parser.add_argument("--levels", nargs="+", choices=("exact", "visual", "timing"))
    lever_parser.add_argument("--json", type=Path)
    lever_parser.add_argument("--no-animations", dest="animations", action="store_false")
    lever_parser.add_argument("--no-geometry", dest="geometry", action="store_false")
    stream_parser = commands.add_parser("stream-measure",
                                        help="a mission's pieces with only N character types resident (stream_measure.py)")
    stream_parser.add_argument("maps", type=Path, nargs="+", metavar="MAP", help="packed or unpacked")
    stream_parser.add_argument("--budget", type=float, nargs="+", metavar="MB", help="in MiB (5.855)")
    stream_parser.add_argument("--counts", type=int, nargs="+", metavar="N", help="resident character types (4 3 2 1)")
    stream_parser.add_argument("--layouts", nargs="+", choices=("union", "slots", "shared"), help="(union)")
    stream_parser.add_argument("--levels", nargs="+", choices=("exact", "visual", "timing"), help="(exact timing)")
    stream_parser.add_argument("--json", type=Path)
    stream_parser.add_argument("--trim-lod", type=int, choices=range(5), default=1, metavar="N")
    stream_parser.add_argument("--no-animations", dest="animations", action="store_false")
    stream_parser.add_argument("--no-geometry", dest="geometry", action="store_false")
    strip_parser = commands.add_parser("strip", help="the disc's map without the pixels and samples its container "
                                                     "holds (strip_map.py; phase WM, W1)")
    strip_parser.add_argument("map", type=Path, metavar="TRIMMED")
    strip_parser.add_argument("container", type=Path, metavar="CONTAINER",
                              help="its container, whose Xbox file length is set to the new map's")
    strip_parser.add_argument("-o", "--output", type=Path, required=True, metavar="DISC_MAP")
    strip_parser.add_argument("--keep", action="store_true",
                              help="BISECTING: the map whole, the container's length set back to it")
    relink_parser = commands.add_parser("check-relink", help="a relinked map's tag data against the map's")
    relink_parser.add_argument("source", type=Path, metavar="MAP")
    relink_parser.add_argument("relinked", type=Path, metavar="RELINKED")
    split_parser = commands.add_parser("split-measure", help="a mission's parts, cut at its BSP switches, measured")
    split_parser.add_argument("maps", type=Path, nargs="+", metavar="MAP", help="packed or unpacked")
    split_parser.add_argument("--json", type=Path, help="write every part's measurements as JSON")
    split_parser.add_argument("--markdown", action="store_true", help="also print the parts as a markdown table")
    split_parser.add_argument("--trim-lod", type=int, choices=range(5), default=1, metavar="N",
                              help="the LOD cap the sizes assume (1, low)")
    split_parser.add_argument("--no-animations", dest="animations", action="store_false",
                              help="leave the animations unencoded (faster; sizes then larger)")
    split_parser.add_argument("--no-geometry", dest="geometry", action="store_false",
                   help="size the models and the BSPs as the Xbox's buffers, not phase 2's GEOM blocks "
                        "(the trim's geometry plug-in applied: 2026-10-20 onward; without, the 10-17 estimates)")
    split_parser.add_argument("--budget", type=lambda text: int(text, 0), default=0x570000,
                              help="the tag cache a part must fit (bloodgulch's 0x570000)")
    level_parser = commands.add_parser("level-measure", help="each BSP and part, compressed without changing gameplay")
    level_parser.add_argument("maps", type=Path, nargs="+", metavar="MAP", help="packed or unpacked")
    level_parser.add_argument("--json", type=Path, help="write every BSP's and part's measurements as JSON")
    level_parser.add_argument("--markdown", action="store_true", help="also print markdown tables")
    level_parser.add_argument("--trim-lod", type=int, choices=range(5), default=1, metavar="N",
                              help="the LOD cap the sizes assume (1, low)")
    level_parser.add_argument("--no-animations", dest="animations", action="store_false",
                              help="leave the animations unencoded (faster; sizes then larger)")
    level_parser.add_argument("--no-geometry", dest="geometry", action="store_false",
                   help="size the models and the BSPs as the Xbox's buffers, not phase 2's GEOM blocks "
                        "(the trim's geometry plug-in applied: 2026-10-20 onward; without, the 10-17 estimates)")
    level_parser.add_argument("--available", type=lambda text: int(text, 0), default=6139904,
                              help="what a mission's tag data and BSP share (the campaign program's 5.86 MiB)")
    plan_parser = commands.add_parser("split-plan", help="where each BSP over the budget would be cut into pieces")
    plan_parser.add_argument("maps", type=Path, nargs="+", metavar="MAP", help="packed or unpacked")
    plan_parser.add_argument("--budget", type=float, nargs="+", metavar="MB",
                             help="what a piece's tag data and BSP share, in MiB (5.855, the campaign program's: level_measure.DEFAULT_AVAILABLE); several give several plans")
    plan_parser.add_argument("--json", type=Path, help="write every plan as JSON")
    plan_parser.add_argument("--markdown", action="store_true", help="also print the plans as markdown")
    plan_parser.add_argument("--trim-lod", type=int, choices=range(5), default=1, metavar="N",
                             help="the LOD cap the sizes assume (1, low)")
    plan_parser.add_argument("--no-animations", dest="animations", action="store_false",
                             help="leave the animations unencoded (faster; sizes then larger)")
    plan_parser.add_argument("--no-geometry", dest="geometry", action="store_false",
                  help="size the models and the BSPs as the Xbox's buffers, not phase 2's GEOM blocks "
                       "(the trim's geometry plug-in applied: 2026-10-20 onward; without, the 10-17 estimates)")
    plan_parser.add_argument("--diet", action="store_true",
                             help="with tag_diet's exact reductions applied (unreachable and duplicate animations, "
                                  "absent materials' effects, unread interface references, 16-byte script nodes)")
    diet_parser = commands.add_parser("tag-diet", help="what each character and the floor bring, and how far it shrinks")
    diet_parser.add_argument("maps", type=Path, nargs="+", metavar="MAP", help="packed or unpacked")
    diet_parser.add_argument("--budget", type=float, nargs="+", metavar="MB",
                             help="re-run split-plan with the exact reductions at these budgets (5.855 6.1 6.4)")
    diet_parser.add_argument("--no-plan", dest="plan", action="store_false", help="measure only; don't re-run split-plan")
    diet_parser.add_argument("--coarse", action="store_true",
                             help="also encode the characters' animations at coarser steps (slow)")
    diet_parser.add_argument("--json", type=Path, help="write every mission's measurements as JSON")
    diet_parser.add_argument("--markdown", action="store_true", help="also print markdown tables")
    diet_parser.add_argument("--trim-lod", type=int, choices=range(5), default=1, metavar="N",
                             help="the LOD cap the sizes assume (1, low)")
    diet_parser.add_argument("--no-animations", dest="animations", action="store_false",
                             help="leave the animations unencoded (faster; sizes then larger)")
    diet_parser.add_argument("--no-geometry", dest="geometry", action="store_false",
                  help="size the models and the BSPs as the Xbox's buffers, not phase 2's GEOM blocks "
                       "(the trim's geometry plug-in applied: 2026-10-20 onward; without, the 10-17 estimates)")
    materials_parser = commands.add_parser("materials", help="every shader by material type: the coverage report")
    materials_parser.add_argument("maps", type=Path, nargs="+", metavar="MAP", help="packed or unpacked")
    materials_parser.add_argument("--json", type=Path, help="write each map's report as JSON")
    materials_parser.add_argument("--entries", action="store_true", help="also list every shader")
    materials_parser.add_argument("--composite", action="store_true",
                                  help="plan each sampled transparent shader's composite (--transparent-composite)")
    options = parser.parse_args(argv)
    if options.command == "materials":
        from .materials import run
        sys.exit(run(options))
    if options.command == "convert":
        convert(options, plugins)
    elif options.command == "check-sounds":
        from .check_sounds import check
        sys.exit(check(options))
    elif options.command == "check-animations":
        from .check_animations import check
        sys.exit(check(options))
    elif options.command == "texture-measure":
        from .texture_measure import run
        sys.exit(run(options))
    elif options.command == "check-geometry":
        from .check_geometry import check
        sys.exit(check(options))
    elif options.command == "strip":
        from .strip_map import main as strip_main
        strip_main(options)
    elif options.command == "check-relink":
        from .check_trim import check_relinked
        sys.exit(check_relinked(options))
    elif options.command == "level-measure":
        from .level_measure import run
        sys.exit(run(options))
    elif options.command == "split-plan":
        from .split_plan import run
        sys.exit(run(options))
    elif options.command == "gate-sites":
        from .gate_sites import run
        sys.exit(run(options))
    elif options.command == "gate-study":
        from .gate_study import run
        sys.exit(run(options))
    elif options.command == "door-plan":
        from .door_plan import run
        sys.exit(run(options))
    elif options.command == "campaign-pieces":
        from .campaign_pieces import run
        sys.exit(run(options))
    elif options.command == "floor-study":
        from .floor_study import run
        sys.exit(run(options))
    elif options.command == "lever-measure":
        from .lever_measure import run
        sys.exit(run(options))
    elif options.command == "stream-measure":
        from .stream_measure import run
        sys.exit(run(options))
    elif options.command == "campaign-report":
        from .campaign_report import run
        sys.exit(run(options))
    elif options.command == "tag-diet":
        from .tag_diet import run
        sys.exit(run(options))
    elif options.command == "split-measure":
        from .split_measure import run
        sys.exit(run(options))
    elif options.command == "check-trim":
        from .check_trim import check
        sys.exit(check(options))
    else:
        from .check import check
        sys.exit(check(options))

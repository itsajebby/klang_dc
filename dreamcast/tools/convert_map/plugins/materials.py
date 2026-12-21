"""MATL: every shader tag of the map as one of the console's material types,
with the PowerVR passes of the transparent ones compiled offline
(convert_map/materials.py; FORMAT.md, "MATL").

The report is the coverage report: the shaders by type, the approximations
by reason, and any shader left unclassified (drawn as the runtime's
magenta placeholder). Version 2 adds the HUD meters' sweep planes (the
material type meter: materials.meters). Version 3 adds the effects tier's
record (tiers.py's EFFECTS: the particle budget per view, the decals'
range), which the console reads with the map. With --transparent-composite,
an entry's last field is its composite's record (FORMAT.md, "MATL"), in the
same version: an older reader leaves the field alone.
"""

import argparse

from .. import materials, tiers
from ..registry import Plugin, Result, register


@register
class MaterialsPlugin(Plugin):
    name = "materials"
    section_id = b"MATL"
    version = 3
    order = 40

    @classmethod
    def add_arguments(cls, parser) -> None:
        group = parser.add_argument_group("materials")
        group.add_argument("--transparent-composite", action=argparse.BooleanOptionalAction, default=True,
                           help="each sampled transparent shader's maps planned as a composite the console renders "
                                "once a frame (materials.composites_plan; its record in the entry; default on since "
                                "2026-11-04, the project plan D48)")
        group.add_argument("--shield-band", action=argparse.BooleanOptionalAction, default=False,
                           help="phase WPB's B: each shield-type shader whose colour has the band form (the "
                                "teleporter shield, the needler's core) planned as a band composite, a CMPB record the "
                                "console renders once a frame (materials.band_plan; the project plan D200; off: the next base "
                                "disc turns it on)")
        group.add_argument("--glass-cut-many-views", action=argparse.BooleanOptionalAction, default=False,
                           help="phase GT (the project plan D287; the user, 2026-12-12: \"Cut the glass on carousel\"): the map's "
                                "structure glass not drawn at 3 and 4 views, bit 0 of the effects record's flags (FORMAT.md, "
                                "MATL); a map's own converter words (convert_cache.py RECIPE_MAP_ARGS), never every map's; "
                                "without it the console draws A1's flat tint (D285)")

    def convert(self, xmap, options) -> Result:
        entries = materials.classify(xmap, getattr(options, "transparent_composite", False),
                                     getattr(options, "shield_band", False))
        report = materials.report(entries, xmap.name)
        meters = sorted(materials.meters(xmap) + materials.gradients(xmap), key=lambda m: (m.tag_index, m.bitmap_index))
        effects = tiers.effects(options)
        if getattr(options, "glass_cut_many_views", False):
            effects["flags"] = effects.get("flags", 0) | materials.MATL_EFFECTS_GLASS_CUT_MANY_VIEWS
        data = materials.payload(entries, meters, effects)
        unclassified = len(report["unclassified"])
        report["meters"] = [{"tag": xmap.tags[m.tag_index].name, "bitmap": m.bitmap_index,
                             "crop": [m.x0, m.y0, m.crop_width, m.crop_height]} for m in meters if not m.kind]
        report["gradients"] = [{"tag": xmap.tags[m.tag_index].name, "bitmap": m.bitmap_index, "points": m.crop_width}
                               for m in meters if m.kind]
        report["effects"] = effects
        return Result(data, len(entries), 0, report,
                      f"{len(entries)} shaders, {unclassified} unclassified, {len(meters)} meter bitmaps, "
                      f"effects tier {effects['name']}{', glass cut at 3-4 views' if effects.get('flags') else ''}, "
                      f"{len(data)} bytes")

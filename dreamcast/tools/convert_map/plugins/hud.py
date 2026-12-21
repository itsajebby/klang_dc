"""HUDA: the native HUD's art (phase N6; convert_map/hud_atlas.py;
FORMAT.md, "HUDA"): one 4-bit palettized atlas of the HUD's bitmaps, four
palette banks for its grey art and one for each bitmap of colour, each
bitmap's place in it, the meters' cut
positions and the motion sensor's trail streak. The console draws the HUD
from it unless build.py --no-native-hud; with it, nothing reads it.
"""

from .. import hud_atlas
from ..registry import Plugin, Result, register


@register
class HudPlugin(Plugin):
    name = "hud"
    section_id = b"HUDA"
    version = 1
    order = 45

    def convert(self, xmap, options) -> Result:
        data, report = hud_atlas.convert(xmap)
        if not data:
            return Result(b"", 0, 0, report, "no HUD bitmaps")
        width, height = report["atlas"]
        return Result(data, report["pieces"], 0, report,
                      f"{report['pieces']} HUD bitmaps in a {width}x{height} 4-bit atlas, {report['banks']} "
                      f"palette banks, {len(report['meters'])} meters, {len(report['colour'])} of colour, "
                      f"{len(data)} bytes")

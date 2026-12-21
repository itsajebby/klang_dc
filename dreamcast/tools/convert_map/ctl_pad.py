"""The profile's Controller Setup screen's pictures of the standard Dreamcast pad (phase CTL, an internal note
screen.md; the converter's --ctl-pad-frames).

ui.map's `config_controller` has 9 frames of 512 x 512 (the Xbox pad, its labels baked in: 0-3 the thumbstick row's, 4-8
the button row's). The standard Dreamcast pad's own layout is two more, bitmap indexes 9 (moving and looking: the thumbstick
row) and 10 (the buttons: the button row), drawn by dca_menu_art.swift into dreamcast/assets/menu_art/config_controller_9.png
and _10.png. Like --live-header's title they are records of the tag the game's own bitmaps do not have: the program draws
them through texture_cache_port_converted_extra where the player holds a standard pad, and the Xbox frames where it holds
a pad with two sticks (ui_widget.c, "phase CTL").

The 2x2 blocks under the four face buttons are weighted in the VQ fit (vq.quantize's `repeats`, as lightmap_atlas weights
its regions): the letters on the buttons are a darker shade of the button, which one 256-entry codebook for the whole
picture otherwise averages away.
"""

from pathlib import Path

from . import menu_art
from .xbox_bitmaps import bitmaps_of

TAG = ("ui\\shell\\main_menu\\settings_select\\player_setup\\player_profile_edit\\controller_edit\\config_controller")
FRAMES = {9: "config_controller_9.png", 10: "config_controller_10.png"}
SIZE = 512
# (the face buttons' box in the frames, and the extra count of each block in it for the fit)
WEIGHT_REGION = (300, 70, 370, 140)
WEIGHT = 40


def frames(xmap, folder=None) -> list:
    """[(config_controller's bitmap 0 (its tag), bitmap index, width, height, ARGB8888 texels)] for each of FRAMES whose
    PNG is in FOLDER (default dreamcast/assets/menu_art/); empty for a map without the tag (every map but ui.map)"""
    folder = Path(folder) if folder else menu_art.ART
    source = next((b for b in bitmaps_of(xmap) if b.tag_name.lower() == TAG and b.bitmap_index == 0), None)
    if source is None:
        return []
    found = []
    for index, name in FRAMES.items():
        path = folder / name
        if not path.is_file():
            continue
        width, height, texels = menu_art.read_png(path)
        if (width, height) != (SIZE, SIZE):
            raise SystemExit(f"{path}: {width} x {height}, the frame is {SIZE} x {SIZE}")
        found.append((source, index, width, height, texels))
    return found

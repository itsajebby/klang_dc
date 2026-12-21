"""Dreamcast Live's title as one header picture (phase LUI, the project plan D239; the converter's --live-header, off).

The one program's Dreamcast Live screen is System Link Games' with its title, DREAMCAST LIVE, in place of SYSTEM LINK
GAMES. ui.map has no such picture, and the run time (ui_widget.c, ui_widget_port_live_title) sets slices of four header
pictures side by side: each brings its source's backing and its neighbours' glow, so seams show round the letters.
This composes it the way the header pictures were made, from ui.map's own pictures (no new art):

- the backing: the header pictures' blurred box, SYSTEM LINK GAMES' own: a letter-free column of it (its word gap,
  texels 159-172: every column there is the same) times the box's shape along a letter-free row (58), its fade in as
  there and its fade out anchored to the last letter's end as there;
- each letter on it as its own shape only: the letter's colour and alpha recovered from its source picture by
  taking that picture's backing out (the backing is the same column profile in every header picture), cut at the
  midpoints to its source neighbours, then laid over the backing.

The bitmaps plug-in stores it as a record of its own, keyed to SYSTEM LINK GAMES' header tag, bitmap_index 1 (the tag
has one bitmap; nothing else reads index 1), an interface texture as the header pictures are. The program draws it
whole where the map has it, and its slices where not. dreamcast/tools/lui_header.py writes it as a PNG beside the
game's headers at 3x.
"""

from .xbox_bitmaps import bitmaps_of, decode_level

BITMAP_INDEX = 1
GAMES, DIFFICULTY, LEVEL, MULTIPLAYER = "header_found_games", "header_choose_difficulty", "header_load_level", \
    "header_multiplayer"
GAMES_TAG = "ui\\shell\\main_menu\\multiplayer_type_select\\connected\\server_list\\header_found_games"
# (ui_widget.c's ui_port_live_title_letters: the picture and the letter's ink columns; None the word space)
LETTERS = [(DIFFICULTY, 174, 193), (MULTIPLAYER, 227, 246), (GAMES, 113, 130), (GAMES, 275, 297),
           (GAMES, 134, 158), (DIFFICULTY, 30, 48), (GAMES, 275, 297), (GAMES, 30, 50), (GAMES, 93, 111), None,
           (GAMES, 174, 188), (GAMES, 191, 195), (LEVEL, 162, 183), (DIFFICULTY, 141, 158)]
# (every letter's ink columns in its picture, for the midpoints to its neighbours there)
INK = {
    GAMES: [(30, 50), (51, 70), (71, 91), (93, 111), (113, 130), (134, 158), (174, 188), (191, 195), (201, 219),
            (224, 241), (254, 274), (275, 297), (299, 323), (327, 344), (347, 367)],
    DIFFICULTY: [(30, 48), (51, 68), (72, 92), (95, 115), (118, 138), (141, 158), (174, 193), (197, 201), (206, 223),
                 (226, 243), (247, 251), (255, 272), (276, 294), (299, 350)],
    LEVEL: [(31, 45), (47, 67), (69, 91), (93, 112), (128, 142), (143, 160), (162, 183), (185, 202), (206, 220)],
    MULTIPLAYER: [(32, 55), (60, 78), (83, 97), (98, 116), (119, 123), (127, 146), (150, 205), (206, 223), (227, 246)],
}
BACKING_COLUMN = 165
GAP, SPACE = 2, 16


def pictures_of(xmap, names=(GAMES, DIFFICULTY, LEVEL, MULTIPLAYER)) -> dict:
    """the header pictures by short name: (bitmap, width, height, rows of (r, g, b, a)); a name ui.map lacks is left
    out"""
    pictures = {}
    for bitmap in bitmaps_of(xmap):
        name = bitmap.tag_name.split("\\")[-1]
        if bitmap.bitmap_index == 0 and name in names and name not in pictures:
            w, h, px = decode_level(xmap.data, bitmap, 0)
            pictures[name] = (bitmap, w, h, [[((p >> 16) & 255, (p >> 8) & 255, p & 255, (p >> 24) & 255) for p in
                                               px[y * w:(y + 1) * w]] for y in range(h)])
    return pictures


def over(top, bottom):
    """straight-alpha top over bottom"""
    ta, ba = top[3] / 255, bottom[3] / 255
    a = ta + ba * (1 - ta)
    if a <= 0:
        return (0, 0, 0, 0)
    return tuple(int(round((top[i] * ta + bottom[i] * ba * (1 - ta)) / a)) for i in range(3)) + (int(round(a * 255)),)


def unbacked(pixel, backing):
    """the layer that, over the backing, gives the pixel (straight alpha)"""
    a, b = pixel[3] / 255, backing[3] / 255
    if b >= 1:
        return pixel
    la = max(0.0, min(1.0, 1 - (1 - a) / (1 - b)))
    if la <= 0.004:
        return (0, 0, 0, 0)
    rgb = tuple(max(0, min(255, int(round((pixel[i] * a - backing[i] * b * (1 - la)) / la)))) for i in range(3))
    return rgb + (int(round(la * 255)),)


def compose(pictures) -> tuple:
    """DREAMCAST LIVE as SYSTEM LINK GAMES' size: (width, height, rows of (r, g, b, a))"""
    _, w, h, games = pictures[GAMES]
    backing = [games[y][BACKING_COLUMN] for y in range(h)]
    canvas = [[(0, 0, 0, 0)] * w for _ in range(h)]
    # (the letters' places: as ui_widget.c sets them, from 30)
    places, cursor = [], 30
    for letter in LETTERS:
        if letter is None:
            cursor += SPACE - GAP
            continue
        places.append((letter, cursor))
        cursor += letter[2] - letter[1] + GAP
    end = cursor - GAP
    # (the backing: a blurred box in every header picture, the same on every row up to a factor: SYSTEM LINK GAMES'
    # letter-free column (its word gap) times the box's shape along a letter-free row (58, under the letters), its
    # fade in as SYSTEM LINK GAMES' (the letters start at 30 in both) and its fade out anchored to the last letter's
    # end as there (its last S ends at 367; the fade runs from about 13 before to 30 after))
    plateau = games[58][BACKING_COLUMN][3]
    for y in range(h):
        for x in range(w):
            if x < 60:
                shape = games[58][x][3] / plateau
            elif x > end - 20:
                source = x + (367 - end)
                shape = games[58][source][3] / plateau if source < w else 0.0
            else:
                shape = 1.0
            a = int(round(backing[y][3] * min(1.0, shape)))
            canvas[y][x] = backing[y][:3] + (a,) if a else (0, 0, 0, 0)
    # (the letters, each its own shape, from the midpoint to its source neighbours)
    for (picture, x0, x1), at in places:
        pixels = pictures[picture][3]
        ink = INK[picture]
        index = ink.index((x0, x1))
        # (half the gap to its neighbours there, at most 6: none of a neighbour's antialiased edge)
        left = x0 - min(6, (x0 - ink[index - 1][1] - 1) // 2) if index > 0 else x0 - 6
        right = x1 + min(6, (ink[index + 1][0] - x1 - 1) // 2) if index + 1 < len(ink) else x1 + 6
        for y in range(h):
            for sx in range(left, right + 1):
                dx = at + (sx - x0)
                if 0 <= dx < w:
                    layer = unbacked(pixels[y][sx], backing[y])
                    if layer[3]:
                        canvas[y][dx] = over(layer, canvas[y][dx])
    return w, h, canvas


def texels(xmap):
    """the record's source: (SYSTEM LINK GAMES' bitmap, width, height, ARGB8888 texels), or None for a map without
    the four header pictures (every map but ui.map)"""
    pictures = pictures_of(xmap)
    if len(pictures) < 4 or pictures[GAMES][0].tag_name.lower() != GAMES_TAG:
        return None
    w, h, canvas = compose(pictures)
    return pictures[GAMES][0], w, h, [a << 24 | r << 16 | g << 8 | b for row in canvas for r, g, b, a in row]

"""The first-person weapons modelled again by hand (phase FPR,
an internal note; --trim-fp-redesign).

Each design (fp_redesign/NAME.json, made by blender/fpr_rifle.py and
fpr_bake.py) names a first-person model, its variants and which level each
takes: "1" today's (one view), "2" the quarter-view mesh (two views), "34"
the third mesh (three and four views, --trim-fp-eighth; a map without it
draws the "2" variant there). A variant is one opaque part, its light baked
in its own atlas (fp_redesign/NAME_V.png, RGB), each vertex a position, a
texture coordinate (v from the top row) and a node.

The atlases ride in the map as bitmaps of the model's base map's bitmap tag,
after its own (stage: their pixels appended to the map as A8R8G8B8, swizzled,
no mipmaps; add_atlases: the tag's bitmaps block grown by them). The game
picks a model part's base map by its shader reference's permutation (the
bitmap of index permutation % count: rasterizer_set_texture), so each
variant's part takes a shader reference of its own, the head part's with the
permutation of its atlas, at the end of the model's shaders block. A map
where another shader reference or object would then pick another bitmap
(its permutation not 0) keeps the Xbox's first person (refused).

The bitmaps plug-in converts the atlases as any surface bitmap (VQ where it
keeps the floor). Standard library only.
"""

import json
import struct
import zlib
from pathlib import Path

from . import geometry, mesh_simplify
from .xbox_map import group_name
from .xbox_bitmaps import BITMAP_DATA_SIZE, BITMAP_GROUP_BITMAPS_OFFSET, DXT1, FLAG_COMPRESSED, FLAG_POWER_OF_TWO, \
    FLAG_SWIZZLED, _spread_table, swizzle_masks

DIRECTORY = Path(__file__).resolve().parent / "fp_redesign"
_SOURCE_MAP = None
_REBAKED = {}


def use_map(path) -> None:
    """(phase BLD) the map a tree without the atlases bakes them from: the trim's unpacked map"""
    global _SOURCE_MAP
    _SOURCE_MAP = Path(path)


def atlas_file(name: str) -> Path:
    """port: (phase BLD) a design's atlas: the committed file (the port's tree, the recipes' reference), else the one
    baked from the trim's map by its recipe (a tree without them, as a public one is; builder/fp_pack.py), byte for byte
    the same, made once for every map (the weapons are the same in each) and kept in the convert cache"""
    path = DIRECTORY / name
    if path.exists():
        return path
    if _SOURCE_MAP is None:
        raise SystemExit(f"fp_redesign: {name} is not in this tree and no map was given to bake it from")
    if _REBAKED.get(_SOURCE_MAP) is None:
        # (once a process: the key needs the map's weapons' scenes)
        import sys
        sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "builder"))
        import fp_pack
        _REBAKED[_SOURCE_MAP] = fp_pack.rebaked(_SOURCE_MAP)
    return _REBAKED[_SOURCE_MAP] / name
LEVELS = ("1", "2", "34")
SHADE = 2.0                     # each vertex's shade (fp_bake.shade_byte): the light is the atlas's
# bitmap_data (xbox_bitmaps.py)
BITMAP_WIDTH, BITMAP_TYPE, BITMAP_FORMAT, BITMAP_FLAGS, BITMAP_REGISTRATION, BITMAP_MIPMAPS, BITMAP_PIXELS = \
    0x04, 0x0A, 0x0C, 0x0E, 0x10, 0x14, 0x18
# an atlas's registration point (never read for a 2D texture): MARKER, then the view counts that draw it (VIEWS'
# bits), which the bitmaps plug-in puts in its record's flags so the map-start preload leaves out the others
MARKER = 0x5046                 # "FP"
VIEWS = {"1": 1, "2": 2, "34": 4, "1_live": 1}
FORMAT_A8R8G8B8 = 11
PIXEL_ALIGNMENT = 0x1000
SHADER_MODEL_BASE_MAP = 0xA4    # struct shader_model_definition's base_map (its datum at +12)
SHADER_REFERENCE_PERMUTATION = 16
OBJECT_MODEL = 0x28             # struct _object_definition's model reference (its datum at +12)
OBJECT_FORCED_PERMUTATION = 0x13E
OBJECT_GROUPS = ("obje", "bipd", "vehi", "weap", "eqip", "garb", "proj", "scen", "mach", "ctrl", "lifi", "plac",
                 "ssce")


def load(arms: str = "off", skip: str = "", live=None, xbox_parts: bool = False, alt: str = "",
         full_range: bool = False) -> list:
    """every design: {"model", "levels": {level: variant}, "variants": {variant: {"vertices", "triangles",
    "atlas"[, "near"]}}}. A design with "switch": "arms" (the arms, phase FPR2) only with --trim-fp-arms: "234" its
    2- and 3-4-view variants (today's 1-view arms kept), "all" every level. skip: designs left out by their file's
    name ("pistol": --trim-fp-redesign-skip, for bisecting and A/Bs)"""
    out = []
    skipped = {name for name in skip.split(",") if name}
    for path in sorted(DIRECTORY.glob("*.json")):
        if path.stem in skipped:
            continue
        design = json.loads(path.read_text())
        # (phase FPR2, --trim-fp-redesign-live-1view: a design's "1_live" variant, lit by the game per vertex, at 1 view
        # in place of its baked one)
        # (twin: both, the live one its own level "1_live", in the model's levels 3 and 4: tiers.py)
        # (--trim-fp-redesign-xbox-parts: a design's "1_xbox" variant at 1 view in place of its "1": one whose
        # "xbox_parts" name the Xbox's own faces drawn beside it from the Xbox's part, lit live (tiers.py); off, the
        # variant is not read)
        # (phase FPR7R, --trim-fp-redesign-1view-alt NAME: a design's "1_NAME" variant at 1 view, its 1-view variant
        # with another atlas (r: the light calibrated again, contrast kept; r512: that at twice the side); a design
        # without one keeps its own; the others are not read)
        alts = {level[2:]: design["levels"].pop(level) for level in list(design["levels"])
                if level.startswith("1_") and level not in ("1_live", "1_xbox")}
        if alt and alt in alts:
            design["levels"]["1"] = alts[alt]
        xbox_variant = design["levels"].pop("1_xbox", None)
        if xbox_parts and xbox_variant:
            design["levels"]["1"] = xbox_variant
        live_variant = design["levels"].pop("1_live", None)
        if live == "twin" and live_variant:
            design["levels"]["1_live"] = live_variant
        elif live and live_variant:
            design["levels"]["1"] = live_variant
        if full_range:
            for variant in design["variants"].values():
                if not variant.get("live"):
                    variant["shade_byte"] = range_shade(variant)
        if design.get("switch") == "arms":
            if arms == "off":
                continue
            if arms == "234":
                design["levels"] = {level: v for level, v in design["levels"].items() if level != "1"}
        out.append(design)
    return out


def range_shade(variant: dict) -> int:
    """(phase FPR7R, --trim-fp-redesign-range) a baked variant's vertex shade byte when its atlas is stored at its full
    range: the atlas is baked at half (fpr_bake.STORE, the vertex shade 2 doubling it back), so its brightest channel
    sits near 128-150; stage() stretches it by 64 / s and the vertices carry s in place of 64, the runtime clamping such
    a part's light at half (geometry FLAG_SHADE_HALF, dc_xbox_native.c's shade_tint_of), so each pixel is drawn as
    before from a texel with that many more steps (the dark guns' colours were a few 16-bit steps)"""
    from . import fp_bake
    _, _, texels = read_png(atlas_file(variant["atlas"]))
    brightest = max(max(t >> 16 & 255, t >> 8 & 255, t & 255) for t in texels)
    full = fp_bake.shade_byte(SHADE)
    return max(1, min(full, -(-full * brightest // 255)))


def read_png(path: Path) -> tuple:
    """(width, height, [0xAARRGGBB a texel, rows from the top]) of an 8-bit RGB or RGBA PNG"""
    data = path.read_bytes()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError(f"{path}: not a PNG")
    at, chunks, header = 8, bytearray(), None
    while at < len(data):
        length, kind = struct.unpack_from(">I4s", data, at)
        body = data[at + 8:at + 8 + length]
        if kind == b"IHDR":
            header = struct.unpack(">IIBBBBB", body)
        elif kind == b"IDAT":
            chunks += body
        at += 12 + length
    width, height, depth, colour, _, _, interlace = header
    if depth != 8 or colour not in (2, 6) or interlace:
        raise ValueError(f"{path}: only 8-bit RGB or RGBA, not interlaced")
    step = 3 if colour == 2 else 4
    raw, stride = zlib.decompress(bytes(chunks)), width * step
    rows, previous = [], bytearray(stride)
    for y in range(height):
        kind, line = raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for x in range(stride):
            left = line[x - step] if x >= step else 0
            up, corner = previous[x], previous[x - step] if x >= step else 0
            if kind == 1:
                line[x] = (line[x] + left) & 255
            elif kind == 2:
                line[x] = (line[x] + up) & 255
            elif kind == 3:
                line[x] = (line[x] + (left + up) // 2) & 255
            elif kind == 4:
                p = left + up - corner
                pa, pb, pc = abs(p - left), abs(p - up), abs(p - corner)
                line[x] = (line[x] + (left if pa <= pb and pa <= pc else up if pb <= pc else corner)) & 255
        rows.append(line)
        previous = line
    texels = []
    for line in rows:
        for x in range(width):
            r, g, b = line[x * step:x * step + 3]
            a = line[x * step + 3] if step == 4 else 255
            texels.append(a << 24 | r << 16 | g << 8 | b)
    return width, height, texels


def swizzled_argb(width: int, height: int, texels: list) -> bytes:
    """the Xbox's A8R8G8B8, swizzled"""
    mask_x, mask_y, _ = swizzle_masks(width, height, 1)
    xs, ys = _spread_table(width, mask_x), _spread_table(height, mask_y)
    out = bytearray(width * height * 4)
    for y in range(height):
        for x in range(width):
            struct.pack_into("<I", out, (ys[y] + xs[x]) * 4, texels[y * width + x])
    return bytes(out)


def dxt1(width: int, height: int, texels: list) -> bytes:
    """(phase FPR2: a design's "store": "dxt1") the Xbox's DXT1, 4x4 blocks in rows (not swizzled), each block's two
    colours the ends of its texels' spread along their main axis (four-colour mode), each texel its nearest of the four.
    A trimmed map holds the atlases' pixels until the bitmaps plug-in makes them VQ, and the multiplayer cache slot
    (cache_files_windows.c's MULTIPLAYER_CACHE_FILE_MAXIMUM_SIZE, 47 MB) is within half a megabyte of Damnation's and
    Sidewinder's maps: an eighth of A8R8G8B8's bytes"""
    def pack(c):
        r, g, b = (max(0, min(255, int(round(v)))) for v in c)
        return (r * 31 + 127) // 255 << 11 | (g * 63 + 127) // 255 << 5 | (b * 31 + 127) // 255

    def unpack(v):
        r, g, b = v >> 11, v >> 5 & 63, v & 31
        return (r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2)
    out = bytearray()
    for by in range(0, height, 4):
        for bx in range(0, width, 4):
            block = []
            for y in range(4):
                for x in range(4):
                    t = texels[min(by + y, height - 1) * width + min(bx + x, width - 1)]
                    block.append((t >> 16 & 255, t >> 8 & 255, t & 255))
            mean = [sum(c[k] for c in block) / 16.0 for k in range(3)]
            # (the main axis: a few steps of the power method on the block's covariance)
            cov = [[sum((c[i] - mean[i]) * (c[j] - mean[j]) for c in block) for j in range(3)] for i in range(3)]
            axis = [1.0, 1.0, 1.0]
            for _ in range(4):
                axis = [sum(cov[i][j] * axis[j] for j in range(3)) for i in range(3)]
                norm = max(abs(a) for a in axis) or 1.0
                axis = [a / norm for a in axis]
            length = sum(a * a for a in axis) ** 0.5 or 1.0
            axis = [a / length for a in axis]
            proj = [sum((c[k] - mean[k]) * axis[k] for k in range(3)) for c in block]
            lo, hi = min(proj), max(proj)
            c0 = pack([mean[k] + hi * axis[k] for k in range(3)])
            c1 = pack([mean[k] + lo * axis[k] for k in range(3)])
            if c0 < c1:
                c0, c1 = c1, c0
            bits = 0
            if c0 != c1:
                p0, p1 = unpack(c0), unpack(c1)
                palette = [p0, p1, tuple((2 * a + b) // 3 for a, b in zip(p0, p1)),
                           tuple((a + 2 * b) // 3 for a, b in zip(p0, p1))]
                for index, c in enumerate(block):
                    best = min(range(4), key=lambda k: sum((c[i] - palette[k][i]) ** 2 for i in range(3)))
                    bits |= best << (2 * index)
            out += struct.pack("<HHI", c0, c1, bits)
    return bytes(out)


def mesh(variant: dict, which=None) -> tuple:
    """(vertex bytes, count, strip) of a variant's part (which: its triangles' indices, all by default; only the
    vertices they use), model_compressed vertices, its shade baked"""
    from . import fp_bake
    normal = fp_bake.normal_pack((variant.get("shade_byte", fp_bake.shade_byte(SHADE)) / 127.0, 0.0, 0.0))
    chosen = [variant["triangles"][k] for k in which] if which is not None else variant["triangles"]
    used = sorted({x for t in chosen for x in t}) if which is not None else range(len(variant["vertices"]))
    local = {old: new for new, old in enumerate(used)}
    records = bytearray()
    normals = variant.get("normals")
    for old in used:
        x, y, z, u, v, node = variant["vertices"][old]
        uu, vv = (max(-32768, min(32767, int(round((c * 65535.0 - 1.0) / 2.0)))) for c in (u, v))
        # (a live variant: its own normal, lit by the game; else the baked shade in the normal's place)
        packed = fp_bake.normal_pack(tuple(normals[old])) if normals else normal
        records += mesh_simplify.VERTEX.pack(x, y, z, packed, 0, 0, uu, vv, 3 * node, 3 * node, 32767)
    # (Blender's winding turned over: the game's)
    triangles = [(local[a], local[c], local[b]) for a, b, c in chosen]
    return bytes(records), len(used), mesh_simplify.stripify(triangles)


def meshes(variant: dict) -> list:
    """a variant's parts: one, or (phase FPR2, FPX's near rule: a variant naming its "near" triangles, those that
    cross the eye's near plane in the common poses) the rest, then the near triangles as a part of their own, so the
    meshlets of the rest leave the runtime's near path"""
    near = variant.get("near")
    if not near:
        return [mesh(variant)]
    far = sorted(set(range(len(variant["triangles"]))) - set(near))
    return [mesh(variant, far), mesh(variant, sorted(near))]


def stage(xmap, designs: list, levels=LEVELS, store=None):
    """(the map with the atlases' pixels of every design's variants at levels appended, {(model, variant): (file
    offset, width, height)}). store: every design's atlases stored so ("dxt1" or "a8r8g8b8"), over its own "store"
    (phase FPR7R, --trim-fp-redesign-store: since D149 the disc's map holds no pixels, so the trimmed map's size is no
    longer a line, and DXT1 was a second lossy step before the plug-in's VQ)"""
    from .xbox_map import XboxMap
    names = {instance.name for instance in xmap.tags_of("mode")}
    data = bytearray(xmap.data)
    data += bytes(-len(data) % PIXEL_ALIGNMENT)
    placed = {}
    for design in designs:
        if design["model"] not in names:
            continue
        for name in sorted({design["levels"][level] for level in tuple(levels) + ("1_live",) if level in design["levels"]}):
            width, height, texels = read_png(atlas_file(design["variants"][name]["atlas"]))
            if "shade_byte" in design["variants"][name]:
                # (--trim-fp-redesign-range: the texels at full range, range_shade's)
                from . import fp_bake
                gain = fp_bake.shade_byte(SHADE) / design["variants"][name]["shade_byte"]
                texels = [t & 0xFF000000 | sum(min(255, int((t >> c & 255) * gain + 0.5)) << c for c in (16, 8, 0))
                          for t in texels]
            kind = store or design.get("store", "a8r8g8b8")
            placed[(design["model"], name)] = (len(data), width, height, DXT1 if kind == "dxt1" else FORMAT_A8R8G8B8)
            data += dxt1(width, height, texels) if kind == "dxt1" else swizzled_argb(width, height, texels)
            data += bytes(-len(data) % PIXEL_ALIGNMENT)
    if not placed:
        return xmap, placed
    struct.pack_into("<I", data, 8, len(data))
    return XboxMap(xmap.path, data), placed


def third_person(spec: str) -> list:
    """(phase WM, W5r: --trim-tp-redesign STEM:VARIANT[,...]) [{"model": the weapon's third-person model, "design",
    "variant"}]: a design's variant lit by the game (its normals, an unlit atlas: FPR6's D_live) drawn as the third
    person, above tier B's far geometry. The third person keeps its own nodes (the variant's, by name: checked at the
    trim), markers and collision"""
    out = []
    for item in [entry for entry in spec.split(",") if entry]:
        stem, variant = item.split(":")
        if not (DIRECTORY / f"{stem}.json").exists():
            # (a design not in this tree yet: its third person stays the Xbox's)
            print(f"trim: --trim-tp-redesign {item}: no fp_redesign/{stem}.json; the third person stays its own")
            continue
        design = json.loads((DIRECTORY / f"{stem}.json").read_text())
        if variant not in design["variants"] or not design["variants"][variant].get("normals"):
            raise SystemExit(f"--trim-tp-redesign {item}: no variant {variant} with normals in {stem}.json")
        folder = design["model"].rsplit("\\", 2)[0]                  # weapons\rocket launcher
        out.append({"model": f"{folder}\\{folder.rsplit(chr(92), 1)[1]}", "design": design, "variant": variant,
                    "fp_model": design["model"]})
    return out


def stage_third_person(xmap, entries: list):
    """(the map with each third person's atlas pixels appended, {(model, variant): (file offset, width, height,
    format)}), as stage does for the first person's"""
    from .xbox_map import XboxMap
    names = {instance.name for instance in xmap.tags_of("mode")}
    data = bytearray(xmap.data)
    data += bytes(-len(data) % PIXEL_ALIGNMENT)
    placed = {}
    for entry in entries:
        if entry["model"] not in names:
            continue
        design, name = entry["design"], entry["variant"]
        width, height, texels = read_png(atlas_file(design["variants"][name]["atlas"]))
        store = design.get("store", "a8r8g8b8")
        placed[(entry["model"], name)] = (len(data), width, height, DXT1 if store == "dxt1" else FORMAT_A8R8G8B8)
        data += dxt1(width, height, texels) if store == "dxt1" else swizzled_argb(width, height, texels)
        data += bytes(-len(data) % PIXEL_ALIGNMENT)
    if not placed:
        return xmap, placed
    struct.pack_into("<I", data, 8, len(data))
    return XboxMap(xmap.path, data), placed


def _datum_tag(xmap, at: int):
    datum = struct.unpack_from("<I", xmap.data, at + 12)[0]
    index = datum & 0xFFFF
    return None if datum == 0xFFFFFFFF or index >= len(xmap.tags) or xmap.tags[index].offset < 0 else xmap.tags[index]


def refusal(xmap, bitmap_tag, count: int):
    """why growing a bitmap tag to count bitmaps would change what another draw picks (None: it would not): a
    model shader reference to a shader of that base map, or an object drawing such a model, whose permutation
    picks another bitmap modulo count than today's"""
    old = len(xmap.block(bitmap_tag.offset + BITMAP_GROUP_BITMAPS_OFFSET, BITMAP_DATA_SIZE))
    shaders = {tag.index for tag in xmap.tags_of("soso")
               if (_datum_tag(xmap, tag.offset + SHADER_MODEL_BASE_MAP) or tag).index == bitmap_tag.index}
    models = set()
    for instance in xmap.tags_of("mode"):
        for at in xmap.block(instance.offset + geometry.MODEL_SHADERS, geometry.SHADER_REFERENCE_SIZE):
            shader = _datum_tag(xmap, at)
            if shader is None or shader.index not in shaders:
                continue
            models.add(instance.index)
            permutation = struct.unpack_from("<h", xmap.data, at + SHADER_REFERENCE_PERMUTATION)[0]
            if permutation % old != permutation % count:
                return f"{instance.name}'s {shader.name} at permutation {permutation}"
    for group in OBJECT_GROUPS:
        for tag in xmap.tags_of(group):
            model = _datum_tag(xmap, tag.offset + OBJECT_MODEL)
            forced = struct.unpack_from("<h", xmap.data, tag.offset + OBJECT_FORCED_PERMUTATION)[0]
            if model is not None and model.index in models and forced and forced % old != forced % count:
                return f"{tag.name} forces permutation {forced}"
    return None


def views_mask(levels) -> int:
    """the VIEWS bits of view counts that draw at these levels ("1", "2", "34"; "2" with "34" where the model has no
    third mesh)"""
    return sum(VIEWS[level] for level in set(levels))


def markers(xmap) -> dict:
    """{(bitmap tag's index, bitmap index): its VIEWS bits} of the atlases add_atlases added"""
    out = {}
    for tag in xmap.tags_of("bitm"):
        for index, at in enumerate(xmap.block(tag.offset + BITMAP_GROUP_BITMAPS_OFFSET, BITMAP_DATA_SIZE)):
            marker, views = struct.unpack_from("<hh", xmap.data, at + BITMAP_REGISTRATION)
            if marker == MARKER and 0 < views < 8:
                out[(tag.index, index)] = views
    return out


def unused_xbox_bitmaps(xmap) -> set:
    """(phase WM, W3: an internal note) {(bitmap tag's index, bitmap index)} of the Xbox's own bitmaps
    in a bitmap tag that holds a redesign's atlases which nothing draws in the trimmed map: no drawn model part's shader
    reference picks it (a base map by its permutation, as rasterizer_set_texture does), no other shader reference of a
    drawn part reads the tag, and no tag but a model or a shader references the tag or a shader reading it (an effect,
    a decal, the HUD). The bitmaps plug-in leaves these out of the container; a bitmap left out that is drawn after all
    is decoded from the map's Xbox texels, as any bitmap the container lacks"""
    from . import tag_walk
    from .plugins import trim
    atlas_tags = {tag_index for tag_index, _ in markers(xmap)}
    if not atlas_tags:
        return set()
    data = xmap.data
    by_index = {tag.index: tag for tag in xmap.tags}
    walk = tag_walk.walk(xmap, bsps=False)
    tags = walk.regions[0]
    referenced_by = {}
    for claim in walk.claims:
        if claim.region != 0 or claim.tag < 0:
            continue
        at = tags.file_offset + claim.offset
        for p in range(at - at % 4, at + claim.size - 15, 4):
            group, datum = struct.unpack_from("<II", data, p)[0], struct.unpack_from("<I", data, p + 12)[0]
            target = by_index.get(datum & 0xFFFF)
            if target is not None and target.datum == datum and target.group == group and target.index != claim.tag:
                referenced_by.setdefault(target.index, set()).add(claim.tag)
    # every drawn part's shader reference: (shader tag, permutation)
    drawn = {}
    for model in xmap.tags_of("mode"):
        refs = xmap.block(model.offset + geometry.MODEL_SHADERS, geometry.SHADER_REFERENCE_SIZE)
        used = set()
        for region in xmap.block(model.offset + trim.MODEL_REGIONS, trim.REGION_SIZE):
            for permutation in xmap.block(region + trim.REGION_PERMUTATIONS, trim.PERMUTATION_SIZE):
                used.update(struct.unpack_from("<5h", data, permutation + trim.PERMUTATION_GEOMETRY_INDICES))
        for index, at in enumerate(xmap.block(model.offset + trim.MODEL_GEOMETRIES, trim.GEOMETRY_SIZE)):
            if index not in used:
                continue
            for part in xmap.block(at + trim.GEOMETRY_PARTS, trim.PART_SIZE):
                k = struct.unpack_from("<h", data, part + geometry.PART_SHADER_INDEX)[0]
                if 0 <= k < len(refs):
                    shader = _datum_tag(xmap, refs[k])
                    if shader is not None:
                        drawn.setdefault(shader.index, set()).add(
                            struct.unpack_from("<h", data, refs[k] + SHADER_REFERENCE_PERMUTATION)[0])
    models = {"mode", "mod2"}
    out = set()
    for tag_index in atlas_tags:
        tag = by_index[tag_index]
        elements = xmap.block(tag.offset + BITMAP_GROUP_BITMAPS_OFFSET, BITMAP_DATA_SIZE)
        atlas_bitmaps = {index for (t, index) in markers(xmap) if t == tag_index}
        for index in range(len(elements)):
            if index in atlas_bitmaps:
                continue
            read = False
            for user in referenced_by.get(tag_index, ()):
                group = group_name(by_index[user].group)
                if group in models:
                    continue
                if group not in SHADER_GROUPS:
                    read = True
                    break
                # (a shader: read by a non-model tag, or drawn and picking this bitmap)
                if any(group_name(by_index[u].group) not in models for u in referenced_by.get(user, ())):
                    read = True
                    break
                perms = drawn.get(user, set())
                base = _datum_tag(xmap, by_index[user].offset + SHADER_MODEL_BASE_MAP) \
                    if group == "soso" else None
                is_base = base is not None and base.index == tag_index
                if perms and (not is_base or any(p % len(elements) == index for p in perms)):
                    read = True
                    break
            if not read:
                out.add((tag_index, index))
    return out


SHADER_GROUPS = {"shad", "senv", "soso", "sotr", "schi", "scex", "swat", "sgla", "smet", "spla"}


def add_atlases(trimmer, instance, head_shader: int, atlases: list) -> tuple:
    """the atlases (each (file offset, width, height, format, VIEWS bits[, mipmap levels past the first])) as bitmaps
    at the end of the base map's bitmap tag of the model's shader reference head_shader, and a shader reference each at the end of the model's shaders block (the
    head's, its permutation the atlas's bitmap): (the new references' indices in order, None) or (None, why not)"""
    first, why = add_bitmaps(trimmer, instance, head_shader, atlases)
    if first is None:
        return None, why
    return add_shader_references(trimmer, instance, head_shader, first, len(atlases)), None


def add_bitmaps(trimmer, instance, head_shader: int, atlases: list) -> tuple:
    """(the first new bitmap's index in the base map's bitmap tag, None) or (None, why not): the first half of
    add_atlases (phase PF2 calls it once for a bitmap tag its models share)"""
    xmap, data, rebuild = trimmer.xmap, trimmer.xmap.data, trimmer.rebuild
    references = xmap.block(instance.offset + geometry.MODEL_SHADERS, geometry.SHADER_REFERENCE_SIZE)
    shader = _datum_tag(xmap, references[head_shader])
    bitmap_tag = _datum_tag(xmap, shader.offset + SHADER_MODEL_BASE_MAP) if shader else None
    if bitmap_tag is None or group_name(bitmap_tag.group) != "bitm":
        return None, "its part's shader has no base map"
    elements = xmap.block(bitmap_tag.offset + BITMAP_GROUP_BITMAPS_OFFSET, BITMAP_DATA_SIZE)
    if not elements:
        return None, f"{bitmap_tag.name} has no bitmaps"
    # (phase WM, W5r: a tag a model before this one grew, the rocket launcher's first and third person sharing their
    # base map: the atlases go after that model's, in the same insert)
    earlier = getattr(trimmer, "atlas_inserts", {}).get(bitmap_tag.index)
    first = len(elements) + (earlier[1] if earlier else 0)
    why = refusal(xmap, bitmap_tag, first + len(atlases))
    if why:
        return None, f"{bitmap_tag.name} would grow under {why}"
    added, pointers = bytearray(), []
    for atlas in atlases:
        # (phase FPS: a screens composite's mipmap levels past the first after it, as a sixth field)
        pixels, width, height, fmt, views = atlas[:5]
        mipmaps = atlas[5] if len(atlas) > 5 else 0
        element, aimed = trimmer.copied(elements[0], BITMAP_DATA_SIZE, {})
        pointers += [(len(added) + offset, target) for offset, target in aimed]
        struct.pack_into("<hhhh", element, BITMAP_WIDTH, width, height, 1, 0)
        flags = struct.unpack_from("<H", element, BITMAP_FLAGS)[0] & ~0x1F
        flags |= FLAG_POWER_OF_TWO | (FLAG_COMPRESSED if fmt == DXT1 else FLAG_SWIZZLED)
        struct.pack_into("<hH", element, BITMAP_FORMAT, fmt, flags)
        struct.pack_into("<hh", element, BITMAP_REGISTRATION, MARKER, views)
        struct.pack_into("<h", element, BITMAP_MIPMAPS, mipmaps)
        size = sum(max(width >> k, 4) * max(height >> k, 4) // 2 if fmt == DXT1 else (width >> k) * (height >> k) * 4
                   for k in range(mipmaps + 1))
        struct.pack_into("<ii", element, BITMAP_PIXELS, pixels, size)
        added += element
    # (after each block's last element: the blocks grow in place)
    bitmaps_at = struct.unpack_from("<I", data, bitmap_tag.offset + BITMAP_GROUP_BITMAPS_OFFSET + 4)[0] - \
        trimmer.tags.base
    if earlier:
        insert, _ = earlier
        base = len(insert.data)
        insert.data += added
        insert.pointers += [(base + offset, target) for offset, target in pointers]
    else:
        insert = rebuild.insert(0, bitmaps_at + first * BITMAP_DATA_SIZE, bytes(added), pointers,
                                why="fp redesign: atlases")
    if not hasattr(trimmer, "atlas_inserts"):
        trimmer.atlas_inserts = {}
    trimmer.atlas_inserts[bitmap_tag.index] = (insert, first + len(atlases) - len(elements))
    rebuild.patch(0, trimmer.tag_offset(bitmap_tag.offset + BITMAP_GROUP_BITMAPS_OFFSET),
                  struct.pack("<i", first + len(atlases)))
    return first, None


def add_shader_references(trimmer, instance, head_shader: int, first: int, count: int) -> list:
    """count shader references at the end of the model's shaders block, each the head's with the permutation of
    one of the bitmaps first, first + 1, ...: their indices"""
    xmap, data, rebuild = trimmer.xmap, trimmer.xmap.data, trimmer.rebuild
    references = xmap.block(instance.offset + geometry.MODEL_SHADERS, geometry.SHADER_REFERENCE_SIZE)
    # (phase FPS: a model given references before (its atlases', then its screens' composites'): these go after those,
    # in the same insert, and the count is all of them)
    earlier = getattr(trimmer, "shader_inserts", {}).get(instance.offset)
    shaders_first = len(references) + (earlier[1] if earlier else 0)
    added, pointers = bytearray(), []
    for k in range(count):
        element, aimed = trimmer.copied(references[head_shader], geometry.SHADER_REFERENCE_SIZE, {})
        pointers += [(len(added) + offset, target) for offset, target in aimed]
        struct.pack_into("<h", element, SHADER_REFERENCE_PERMUTATION, first + k)
        added += element
    shaders_at = struct.unpack_from("<I", data, instance.offset + geometry.MODEL_SHADERS + 4)[0] - trimmer.tags.base
    if earlier:
        insert, _ = earlier
        base = len(insert.data)
        insert.data += added
        insert.pointers += [(base + offset, target) for offset, target in pointers]
    else:
        insert = rebuild.insert(0, shaders_at + shaders_first * geometry.SHADER_REFERENCE_SIZE, bytes(added), pointers,
                                why="fp redesign: shader references")
    if not hasattr(trimmer, "shader_inserts"):
        trimmer.shader_inserts = {}
    trimmer.shader_inserts[instance.offset] = (insert, shaders_first + count - len(references))
    rebuild.patch(0, trimmer.tag_offset(instance.offset + geometry.MODEL_SHADERS),
                  struct.pack("<i", shaders_first + count))
    return [shaders_first + k for k in range(count)]

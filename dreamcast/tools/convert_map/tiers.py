"""The converter's tiers (the project plan section 3, A 8): presets that size a map's
textures and models down together, chosen at conversion, so the disc can
ship on whichever tier the budgets allow. `convert --tier xbox|half|quarter`;
xbox, the default, changes nothing.

- textures: each class's size cap (the bitmaps plug-in's --cap), halved or
  quartered; the interface class keeps its cap (the HUD stays readable:
  the fidelity floor), and so does a class already at its floor;
- models: every part but the first person's (which fp-triangles sizes)
  simplified to the tier's share of its triangles by quadric edge collapse
  (mesh_simplify.py, as fp-triangles does it), a collapse refused where it
  would move the part more than MODEL_MAX_ERROR of its piece's size: the
  measured error bound, so a tier never takes a silhouette apart to reach
  its share;
- the structure is not simplified: its triangles are the BSP's surfaces,
  which visibility and the lightmaps name (a tier of its own is
  Deferred in an internal note);
- effects (EFFECTS below; an internal note): what the console
  draws of the particles, decals and the other effects, by class, never by
  tag or map. What can be decided offline is (the trim edits the effects'
  tags); what must be decided per frame (a particle budget per view) the
  converter writes into the MATL section's effects record, which the
  console reads with the map. `--effects-tier` picks the effects
  dimension alone (the pictures compare it with xbox's).
`--model-tier` picks the models dimension alone (phase N's split-view model
tier, measured against full detail).
--cap and --trim-fp-triangles given as well take precedence.
"""

import math
import struct

TIERS = {
    "xbox": {"caps": {}, "model_ratio": None, "effects": "xbox"},
    "half": {"caps": {"surface": 512, "detail": 64, "bump": 64, "lightmap": 128, "sprite": 128, "cubemap": 32,
                      "volume": 16},
             "model_ratio": 0.5, "effects": "half"},
    "quarter": {"caps": {"surface": 256, "detail": 32, "bump": 32, "lightmap": 64, "sprite": 64, "cubemap": 16,
                         "volume": 8},
                "model_ratio": 0.25, "effects": "quarter"},
}
NAMES = tuple(TIERS)

# The effects dimension (the project plan section 3: particles a budget per view at
# birth; muzzle flashes, impacts and vehicle dust in some form). xbox is
# what the console drew before the tiers (the budget at birth of
# 2026-10-19, D10: global, not per view; decals by range); it changes
# nothing. Each lower tier moves a class toward the floor:
# - particles_maximum, particles_thinning, particles_minimum_pixels: the
#   budget at birth (particles.c): none alive past the maximum, every other
#   one past the thinning, none under the minimum pixels across from every
#   view. A local player's first-person weapon's (the muzzle) is exempt;
# - per_view: the maximum and thinning are for one view, and n views share
#   VIEW_SHARE[n - 1] of them (the project plan section 4's effects line: 3 ms a
#   frame for one view, 2 x 2 for two, 4 x 1 for four: a view's particles
#   cost in proportion to its share);
# - particle_counts: an effect's particle blocks make this share of their
#   counts (the trim edits each block's count bounds), at least one where
#   the Xbox makes one: every flash, impact and puff keeps a particle;
# - decal_range_per_radius, decal_nearest, decal_farthest: a decal is drawn
#   within range_per_radius times its size of the eye, clamped to the two
#   (world units; dc_xbox_native.c's decals);
# - reflections: "pass", the structure's reflection pass (its cube map's
#   mean as a tint added over the material, a pass of its own); "baked", no
#   pass, the same tint at one viewing angle baked into the material's base
#   map by the converter (reflection_bake.py: the project plan section 3, "keep the
#   look, simplify the technique"); "off", no pass and no tint. Either of
#   the last two: the trim sets each environment shader's reflection
#   brightness to 0. (The models' and glass's reflections are left out at
#   every tier: materials.py.)
#   bake_strength: the share of the measured tint baked (each texel's share
#   by its brightness: reflection_bake.py); 0.75 the user's pick
#   (2026-10-22, from 50, 75 and 100%). The tint's unlit share goes into
#   the lightmaps, its lit share into the base maps.
# half-cut is half with the tint cut, not baked: the comparison the bake is
# shown against (the working rules, "an equivalent before a cut").
EFFECTS = {
    "xbox": {"particles_maximum": 160, "particles_thinning": 80, "particles_minimum_pixels": 2.0,
             "per_view": False, "particle_counts": None,
             "decal_range_per_radius": 150.0, "decal_nearest": 6.0, "decal_farthest": 120.0, "reflections": "pass", "bake_strength": 0.0},
    "half": {"particles_maximum": 120, "particles_thinning": 60, "particles_minimum_pixels": 3.0,
             "per_view": True, "particle_counts": 0.5,
             "decal_range_per_radius": 100.0, "decal_nearest": 5.0, "decal_farthest": 80.0, "reflections": "baked", "bake_strength": 0.75},
    "quarter": {"particles_maximum": 80, "particles_thinning": 40, "particles_minimum_pixels": 4.0,
                "per_view": True, "particle_counts": 0.25,
                "decal_range_per_radius": 60.0, "decal_nearest": 4.0, "decal_farthest": 50.0, "reflections": "baked", "bake_strength": 0.75},
}
EFFECTS["half-cut"] = dict(EFFECTS["half"], reflections="off")
EFFECTS_NAMES = tuple(EFFECTS)
# the share of one view's particle budget each view gets with 1 to 4 views
VIEW_SHARE = (1.0, 2.0 / 3.0, 0.5, 1.0 / 3.0)


def effects(options) -> dict:
    """the effects dimension the options choose: --effects-tier, else the
    tier's"""
    name = getattr(options, "effects_tier", None) or TIERS[getattr(options, "tier", "xbox")]["effects"]
    return dict(EFFECTS[name], name=name)


# the most a collapse may move a part, as a fraction of its piece's size
# (fp-triangles' default: the rifle's knob kept)
MODEL_MAX_ERROR = 0.01
# a part of fewer triangles is left as it is
MODEL_MINIMUM_TRIANGLES = 64


def caps(tier: str) -> list:
    """the tier's caps as --cap settings"""
    return [f"{name}={size}" for name, size in TIERS[tier]["caps"].items()]


def model_ratio(tier: str):
    return TIERS[tier]["model_ratio"]


# ---------- the far geometry (phase N8's design, an internal note)
#
# A model's geometry for when it is small on the screen: the Xbox's own
# levels of detail end at "low" for most multiplayer models (the trim keeps
# low and super low: --trim-lod 1), and their low-poly meshes are mostly
# seams (the cyborg's super low: 507 vertices for 310 triangles), which
# mesh_simplify's collapses keep. Below a few dozen pixels a seam is not
# seen, so the far geometry welds each point's copies first (one vertex a
# point and skin: its first copy's texture coordinate, the copies' normals
# averaged) and then collapses, its error measured against the whole part,
# not a piece of it. Chosen by the game's own level-of-detail code (the
# model's size on the screen against its cutoffs): a view of 320x240 picks
# it at twice the distance a full-screen view does, so it costs no picture
# at any player count when its cutoff is 1 / the error pixels.
#
# FAR_TIERS make the design's pictures (convert --tier NAME; bench.py SCENE
# --tier NAME): the "size" tiers through far_geometry, which tier B (below)
# builds; the others, the cuts they were shown against, by far_trim (design
# only). The discs take tier B by --trim-far and --trim-fp-quarter.

FAR_TIERS = {
    # name: the share of a part's triangles asked, the most a collapse may
    # move it (a fraction of the part's size); which parts take it ("own":
    # only a model's own super-low geometry, which the game already draws
    # below its Xbox cutoff; "all": every model's, at every distance, the
    # cut the design's cutoff avoids; "size", below); and the
    # first-person parts' (ratio, error) in a quarter view, None to leave
    # them as the scene trims them
    "far-a": {"ratio": 0.35, "error": 0.03, "scope": "own", "fp": (0.25, 0.02)},
    "far-b": {"ratio": 0.2, "error": 0.05, "scope": "all", "fp": (0.25, 0.03)},
    "far-c": {"ratio": 0.1, "error": 0.08, "scope": "all", "fp": (0.15, 0.05)},
    # "size": the design itself. Each model's far geometry is its level 0,
    # and the model's level 1 cutoff becomes pixels / error (its super low,
    # where it has its own, between that and the Xbox's low cutoff): the
    # game's own choice by size on the screen (models.c's render_model)
    # draws it only there (far_geometry); the first person's in views under
    # 360 pixels high
    "size-3": {"ratio": 0.35, "error": 0.03, "scope": "size", "fp": (0.25, 0.02)},
    "size-5": {"ratio": 0.2, "error": 0.05, "scope": "size", "fp": (0.25, 0.03)},
    "size-8": {"ratio": 0.1, "error": 0.08, "scope": "size", "fp": (0.15, 0.05)},
    # (the same at two pixels: the cutoffs twice as far out)
    "size-5x2": {"ratio": 0.2, "error": 0.05, "scope": "size", "pixels": 2.0, "fp": (0.25, 0.03)},
}
for _name, _far in FAR_TIERS.items():
    # (each a tier of its own for the pictures: bench.py SCENE --tier far-a;
    # textures as xbox's, effects as the console's discs, half)
    TIERS[_name] = {"caps": {}, "model_ratio": None, "effects": "half", "far": _far}
NAMES = tuple(TIERS)


def _normal_pack(normal) -> int:
    """mesh_simplify.normal_unpack's inverse: 11, 11 and 10 signed bits"""
    def field(value, bits):
        top = (1 << (bits - 1)) - 1
        scaled = max(-top - 1, min(top, int(round((value * ((1 << bits) - 1) - 1) / 2))))
        return scaled & ((1 << bits) - 1)
    return field(normal[0], 11) | (field(normal[1], 11) << 11) | (field(normal[2], 10) << 22)


def far_part(vertex_bytes: bytes, vertex_count: int, indices: list, ratio: float, max_error: float):
    """a part's far geometry: its vertex bytes, count and strip, and what was
    done (mesh_simplify.simplify_part's shape)"""
    from . import mesh_simplify as ms
    records = [bytearray(vertex_bytes[i * ms.VERTEX_SIZE:(i + 1) * ms.VERTEX_SIZE]) for i in range(vertex_count)]
    decoded = [ms.VERTEX.unpack(bytes(r)) for r in records]
    triangles = ms.strip_triangles(indices)
    # one vertex a point and skin
    first, weld = {}, []
    for index, v in enumerate(decoded):
        key = (v[0:3], v[8], v[9], v[10] & 0xFF if v[8] != v[9] else 0)
        weld.append(first.setdefault(key, index))
    welded = []
    for a, b, c in triangles:
        t = (weld[a], weld[b], weld[c])
        if len(set(t)) == 3:
            welded.append(t)
    used = sorted({x for t in welded for x in t})
    compact = {old: new for new, old in enumerate(used)}
    # each kept vertex's normal: its copies' normals summed by their triangles
    sums = {x: [0.0, 0.0, 0.0] for x in used}
    for a, b, c in triangles:
        for x in (a, b, c):
            n = ms.normal_unpack(decoded[x][3])
            s = sums[weld[x]] if weld[x] in sums else None
            if s is not None:
                s[0] += n[0]; s[1] += n[1]; s[2] += n[2]
    normals = []
    for x in used:
        s = sums[x]
        length = math.sqrt(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]) or 1.0
        normals.append((s[0] / length, s[1] / length, s[2] / length))
        struct.pack_into("<I", records[x], 12, _normal_pack(normals[-1]))
    positions = [tuple(decoded[x][0:3]) for x in used]
    skins = [ms.skin_of(decoded[x][8], decoded[x][9], decoded[x][10]) for x in used]
    local = [(compact[a], compact[b], compact[c]) for a, b, c in welded]
    target = max(1, int(math.ceil(len(triangles) * ratio)))
    # (the error against the whole part: every piece's size counted as the part's)
    floor, ms.PIECE_FLOOR = ms.PIECE_FLOOR, 1.0
    try:
        simplifier = ms.Simplifier(positions, normals, skins, local)
        kept = simplifier.run(target, max_error ** 2)
    finally:
        ms.PIECE_FLOOR = floor
    strip = ms.stripify(kept)
    if not ms.check_strip(strip, kept):
        raise ValueError("the strip doesn't draw the far triangles")
    kept_vertices = sorted({x for t in kept for x in t})
    remap = {old: new for new, old in enumerate(kept_vertices)}
    new_vertices = b"".join(bytes(records[used[x]]) for x in kept_vertices)
    return new_vertices, len(kept_vertices), [remap[x] for x in strip], {
        "triangles": [len(triangles), len(kept)], "strip": [len(indices), len(strip)],
        "vertices": [vertex_count, len(kept_vertices)], "welded": len(used), "stopped": simplifier.stopped}


def far_trim(trimmer, options, stats: dict) -> bool:
    """DESIGN ONLY (the pictures): the tier's far geometry in place of the
    parts its scope names, and its first person; FALSE for a tier without
    one. The trim's own part replacement does the work (fp_triangles, with
    far_part in place of mesh_simplify's)"""
    far = TIERS.get(getattr(options, "tier", "xbox"), {}).get("far")
    if not far:
        return False
    if far["scope"] == "size":
        # (far_geometry made them, and the quarter-view first person)
        return False
    from . import mesh_simplify
    from .plugins import trim
    if far["fp"]:
        options.trim_fp_triangles, options.trim_fp_max_error = far["fp"]
    data = trimmer.xmap.data
    chosen = None
    if far["scope"] == "own":
        # (the parts of each model's super-low geometry where it is not its low one)
        chosen = set()
        for instance in trimmer.xmap.tags_of("mode"):
            geometries = trimmer.xmap.block(instance.offset + trim.MODEL_GEOMETRIES, trim.GEOMETRY_SIZE)
            for region in trimmer.xmap.block(instance.offset + trim.MODEL_REGIONS, trim.REGION_SIZE):
                for permutation in trimmer.xmap.block(region + trim.REGION_PERMUTATIONS, trim.PERMUTATION_SIZE):
                    low, *rest = struct.unpack_from("<5h", data, permutation + trim.PERMUTATION_GEOMETRY_INDICES)
                    if 0 <= low < len(geometries) and low not in rest:
                        chosen.update(trimmer.xmap.block(geometries[low] + trim.GEOMETRY_PARTS, trim.PART_SIZE))
    parts, simplify = trimmer.first_person_parts, mesh_simplify.simplify_part

    def far_parts(first_person=True):
        return (p for p in parts(first_person) if chosen is None or p[1] in chosen)

    trimmer.first_person_parts = far_parts
    mesh_simplify.simplify_part = far_part
    try:
        trimmer.fp_triangles(far["ratio"], far["error"], True, stats, first_person=False)
    finally:
        trimmer.first_person_parts, mesh_simplify.simplify_part = parts, simplify
    return True


# ---------- tier B, built (the user's pick, 2026-10-28: the project plan section 3's geometry row)
#
# --trim-far (the multiplayer discs, in place of --trim-lod 1): lod 1's
# levels, and each model's far geometry (far_part at FAR's share and bound,
# from its super-low geometry) as a new geometry, its level 0, drawn below
# FAR["pixels"] / FAR["error"] pixels (40): the game's own choice by size
# on the screen (models.c's render_model), so at no view count is a point
# more than 2 pixels from where it was. The model's cutoffs become [the
# Xbox's, 40 (or the Xbox's low cutoff, if lower and the model has a super
# low of its own), the Xbox's low, ...]. Every model but the first person
# and the sky; none where the far geometry keeps over FAR_MOST_KEPT of the
# vertices (it would cost its memory for nothing).
# --trim-fp-quarter: each first-person model's second geometry
# (mesh_simplify at FP_QUARTER's share and bound), its level 0, drawn in a
# view under FP_QUARTER["pixels"] high (first_person_weapons.c's port: hunk
# passes the view's height): 240-high views (2, 3 and 4 players) draw it,
# a 480-high one today's mesh. 25% at 3% of a piece's size is, at 240
# pixels, about the error in pixels 45% at 1% (the discs' fp-triangles)
# has at 480.
FAR = {"ratio": 0.2, "error": 0.05, "pixels": 2.0}
FP_QUARTER = {"ratio": 0.25, "error": 0.03, "pixels": 360.0}
# --trim-fp-eighth (cuts-3-4-views-1106.md, cut 5): the first person's third mesh, FP_COARSE["15"]'s (15% at 6%), chosen
# at 3 and 4 views only: first_person_weapons.c passes a view's pixels (240 high) times 0.4 there, 96, under this
# cutoff; 2 views (240) stay on the quarter-view mesh, 1 view (480) on today's
EIGHTH_PIXELS = 150.0
# --trim-fp-redesign-live-1view twin (phase FPR2): the redesigns' live-lit 1-view geometry in the model's levels 3 and 4,
# past this cutoff, which no view reaches: the game's --fp-live-1view raises a 1-view first person's pixels past it
LIVE_PIXELS = 100000.0
# PICTURES ONLY until the user picks (phase N61 step 2, an internal note
# first-person.md; the project plan section 3's geometry row): --trim-fp-coarse SIZE,
# a coarser quarter-view first person, its vertices of one position, texture
# coordinate and skin welded first (their normals averaged: the hard edges'
# normal seams go, the texture's seams stay) so the collapses reach their
# share: 15% at 6% of a piece, 10% at 10%, or about 350 triangles a model
# (Halo 64's budget), never more than today's 25%. Parts under trim.FP_MINIMUM_TRIANGLES (the
# rifle's ammunition counter, the screens) are left as they are
FP_COARSE = {
    "15": {"ratio": 0.15, "error": 0.06, "pixels": 360.0, "weld": True},
    "10": {"ratio": 0.10, "error": 0.10, "pixels": 360.0, "weld": True},
    "350": {"ratio": None, "budget": 350, "error": 0.25, "pixels": 360.0, "weld": True},
}
FAR_MOST_KEPT = 0.9
# --trim-fp-baked on|twin|off (phase N61, the user's pick of 2026-11-02: the project plan
# section 3's first-person row): the quarter-view first person's light
# baked into its vertices and its normal seams merged (fp_bake.py). on: its
# blocks are the baked ones; twin (the A/B disc): today's, each with its
# baked twin after it (geometry.py's header twin offset), the runtime's
# switch choosing; off: today's blocks alone. on is the default with
# --trim-fp-quarter since 2026-11-02 (disc 181)


# --trim-far-cover on|twin|off (the far-scenery task, an internal note; on by
# default with --trim-far since 2026-11-04, the user's yes: the project plan section 3's geometry row; off is the
# bisect): with --trim-far, the far geometry of a scenery model big enough to hide a
# player is made cover-safe. Its opaque parts are far_hull.simplify's (outward-only collapses, seams
# welded as far_part welds them, within FAR["error"] of the object's bounding diameter: tier B's 2 pixels
# at its 40), which never uncover what the original covers; far_part's collapse moved a rock's outline in
# by up to 50 pixels' worth at 40 (the user's cover rule, 2026-11-03). A see-through part (leaves: an
# alpha-tested base map with holes, a transparent shader) keeps far_part's. twin (the A/B disc): tier B's
# far geometry also, as level 1, which the cutoffs never choose; the model's COVER_TWIN_FLAG tells the
# runtime's A/B window "off" to draw it in place of level 0 (models.c)
COVER_SMALLEST = 0.30          # a scenery object under this across (world units) hides no player (N38's class)
COVER_TWIN_FLAG = 1 << 31      # (struct model's flags: unused by the Xbox's)
SCENERY_MODEL = 0x28 + 0x0C    # an object definition's model reference's datum
OBJECT_BOUNDING_RADIUS = 0x04
SHADER_MODEL_BASE_MAP = 164
SEE_THROUGH_SHARE = 0.002      # an alpha-tested base map with more of its texels under half alpha has holes


def cover_models(xmap) -> dict:
    """the scenery models big enough to hide a player: {model's file
    offset: the largest bounding diameter of the scenery drawing it}"""
    out = {}
    for tag in xmap.tags_of("scen"):
        datum = struct.unpack_from("<I", xmap.data, tag.offset + SCENERY_MODEL)[0]
        index = datum & 0xFFFF
        if datum == 0xFFFFFFFF or index >= len(xmap.tags) or xmap.tags[index].offset < 0:
            continue
        diameter = 2 * struct.unpack_from("<f", xmap.data, tag.offset + OBJECT_BOUNDING_RADIUS)[0]
        if diameter >= COVER_SMALLEST:
            model = xmap.tags[index].offset
            out[model] = max(out.get(model, 0.0), diameter)
    return out


def see_through(xmap, shader, cache: dict) -> bool:
    """a part's shader lets a player be seen through it: not a model shader
    (a transparent one), or alpha-tested with holes in its base map"""
    from . import geometry, materials, xbox_bitmaps
    if shader is None:
        return False
    if shader.index in cache:
        return cache[shader.index]
    found = geometry.group_name(shader.group) != "soso"
    if not found and not materials.u16(xmap.data, shader.offset + materials.SOSO_FLAGS) & materials.SOSO_NOT_ALPHA_TESTED:
        datum = struct.unpack_from("<I", xmap.data, shader.offset + SHADER_MODEL_BASE_MAP + 12)[0]
        bitmap = next((b for b in xbox_bitmaps.bitmaps_of(xmap) if b.tag_index == datum & 0xFFFF and not b.bitmap_index),
                      None) if datum != 0xFFFFFFFF else None
        if bitmap is not None and not bitmap.problem(len(xmap.data)):
            texels = xbox_bitmaps.decode_level(xmap.data, bitmap, 0)[2]
            found = sum(1 for t in texels if (t >> 24) < 0x80) > SEE_THROUGH_SHARE * len(texels)
    cache[shader.index] = found
    return found


def far_settings(options) -> tuple:
    """the far geometry's and the quarter-view first person's settings the
    options choose (each None when not chosen): --trim-far and
    --trim-fp-quarter, or a "size" tier's (the design's pictures)"""
    far = TIERS.get(getattr(options, "tier", "xbox"), {}).get("far")
    if far and far["scope"] == "size":
        return ({"ratio": far["ratio"], "error": far["error"], "pixels": far.get("pixels", 1.0)},
                dict(zip(("ratio", "error"), far["fp"]), pixels=FP_QUARTER["pixels"]) if far["fp"] else None)
    coarse = getattr(options, "trim_fp_coarse", None)
    quarter = FP_QUARTER if getattr(options, "trim_fp_quarter", False) else None
    baked = getattr(options, "trim_fp_baked", None) or "on"
    if quarter and baked != "off":
        quarter = dict(FP_QUARTER, bake=baked)
    if quarter and getattr(options, "trim_fp_eighth", False) and not coarse:
        # (cuts-3-4-views-1106.md, cut 5: a third mesh, FP_COARSE["15"]'s, for the 3-4-view views)
        quarter = dict(quarter, eighth=FP_COARSE["15"])
    if quarter and quarter.get("eighth") and getattr(options, "trim_fp_coarse_see_through", False):
        # (phase FPR4, the project plan D157: the first person's see-through parts (other shaders: the needler's glass needles)
        # take the third mesh's simplification in the quarter-view level too, so 2 views and a redesign's 1 view)
        quarter = dict(quarter, coarse_see_through=True)
    if quarter and getattr(options, "trim_fp_redesign", False) and quarter.get("bake") == "on":
        # (phase FPR: first-person models modelled again by hand, a variant a level: fp_redesign.py)
        from . import fp_redesign
        quarter = dict(quarter, redesign={design["model"]: design
                                          for design in fp_redesign.load(getattr(options, "trim_fp_arms", "off"),
                                                                         getattr(options, "trim_fp_redesign_skip", ""),
                                                                         getattr(options, "trim_fp_redesign_live_1view",
                                                                                 False),
                                                                         getattr(options, "trim_fp_redesign_xbox_parts", False),
                                                                         getattr(options, "trim_fp_redesign_1view_alt", ""),
                                                                         getattr(options, "trim_fp_redesign_range", False))},
                       redesign_range=getattr(options, "trim_fp_redesign_range", False))
    far = FAR if getattr(options, "trim_far", False) else None
    cover = getattr(options, "trim_far_cover", None) or "on"
    if far and cover != "off":
        far = dict(FAR, cover=cover)
    return far, FP_COARSE[coarse] if coarse else quarter


# --trim-fp-redesign (phase FPR, an internal note): with --trim-fp-quarter and
# the bake on, each first-person model fp_redesign.py has a design for draws a variant modelled again by hand at each
# level its design names, in place of today's mesh at one view ("1", a new geometry: today's is then dropped), the
# quarter-view mesh ("2") and the third mesh ("34", --trim-fp-eighth): its opaque part (one, its light in its own atlas,
# each vertex's shade fp_redesign.SHADE) in the place of the level's largest model-shader part, with a shader reference
# of its own that picks its atlas; the parts of other shaders (the counter's screens) kept, the other model-shader parts
# (the display, in the atlas) left out.


def redesign_head(xmap, instance, geometry_at: int):
    """(--trim-fp-redesign) the shader index of a geometry's largest model-shader part (None: it has none)"""
    from . import geometry, mesh_simplify
    from .plugins import trim
    shaders = xmap.block(instance.offset + geometry.MODEL_SHADERS, geometry.SHADER_REFERENCE_SIZE)
    best = None
    for part in xmap.block(geometry_at + trim.GEOMETRY_PARTS, trim.PART_SIZE):
        index = struct.unpack_from("<h", xmap.data, part + geometry.PART_SHADER_INDEX)[0]
        datum = struct.unpack_from("<I", xmap.data, shaders[index] + 12)[0] if 0 <= index < len(shaders) else 0xFFFFFFFF
        if datum == 0xFFFFFFFF or geometry.group_name(xmap.tags[datum & 0xFFFF].group) != "soso":
            continue
        triangles = struct.unpack_from("<i", xmap.data, part + trim.PART_TRIANGLE_COUNT)[0]
        if best is None or triangles > best[0]:
            best = (triangles, index)
    return best[1] if best else None


def redesigned(parts: list, baked: list, meshes: list) -> tuple:
    """(--trim-fp-redesign) a level's parts and baked meshes with the redesign's parts (fp_redesign.meshes) in place
    of its model-shader parts (first): each its header one of theirs, largest first (the arms' near part takes the
    armour's), the other shaders' parts (None in baked) kept. A design with more parts than the level has
    model-shader parts is refused (None)"""
    from . import mesh_simplify
    shaded = [k for k, m in enumerate(baked) if m is not None]
    if not shaded:
        return parts, baked
    heads = sorted(shaded, key=lambda k: -len(mesh_simplify.strip_triangles(parts[k][3])))
    if len(meshes) > len(heads):
        raise ValueError(f"a redesign of {len(meshes)} parts in a level of {len(heads)} model-shader parts")
    kept = [k for k, m in enumerate(baked) if m is None]
    return ([(parts[head][0],) + tuple(m) for head, m in zip(heads, meshes)] + [parts[k] for k in kept],
            [tuple(m) for m in meshes] + [None] * len(kept))


def xbox_parts(xmap, instance, raw: list, variant: dict) -> list:
    """(--trim-fp-redesign-xbox-parts) a redesign variant's "xbox_parts" ([{"texture": the Xbox part's base map's
    name as fpr2_scene.py writes it, "box": [[low, high] x 3] (metres), "up": the least height of a face's outward
    normal, "node"}]) as parts of the Xbox's own: in each source part of that texture, its triangles on that node whose
    centres lie in the box and whose outward normals rise at least so far, its vertices' records (texture coordinates,
    normals, nodes) as they are, its header the Xbox part's (its shader): (part offset, vertex bytes, count, strip)
    each. The region is applied to the converter's own trimmed mesh (today's 1-view geometry)"""
    from . import geometry, mesh_simplify
    if not variant.get("xbox_parts"):
        return []
    data = xmap.data
    references = xmap.block(instance.offset + geometry.MODEL_SHADERS, geometry.SHADER_REFERENCE_SIZE)
    out = []
    for wanted in variant["xbox_parts"]:
        box, up = wanted["box"], wanted.get("up", -1.0)
        for part, vertex_bytes, vertex_count, strip in raw:
            index = struct.unpack_from("<h", data, part + geometry.PART_SHADER_INDEX)[0]
            datum = struct.unpack_from("<I", data, references[index] + 12)[0] if 0 <= index < len(references) else 0
            shader = xmap.tags[datum & 0xFFFF] if datum != 0xFFFFFFFF and (datum & 0xFFFF) < len(xmap.tags) else None
            if shader is None or shader.name.split("\\")[-1].replace(" ", "_") + ".png" != wanted["texture"]:
                continue
            records = [vertex_bytes[i * mesh_simplify.VERTEX_SIZE:(i + 1) * mesh_simplify.VERTEX_SIZE]
                       for i in range(vertex_count)]
            decoded = [mesh_simplify.VERTEX.unpack(r) for r in records]
            chosen = []
            for t in mesh_simplify.strip_triangles(strip):
                p = [decoded[x][0:3] for x in t]
                if decoded[t[0]][8] // 3 != wanted["node"]:
                    continue
                centre = [sum(q[c] for q in p) / 3.0 for c in range(3)]
                if not all(box[c][0] <= centre[c] <= box[c][1] for c in range(3)):
                    continue
                # (outward: the game's winding turned, fpr2_scene.py's)
                u = [p[1][c] - p[0][c] for c in range(3)]
                v = [p[2][c] - p[0][c] for c in range(3)]
                n = [-(u[1] * v[2] - u[2] * v[1]), -(u[2] * v[0] - u[0] * v[2]), -(u[0] * v[1] - u[1] * v[0])]
                size = math.sqrt(sum(c * c for c in n))
                if size <= 0.0 or n[2] / size < up:
                    continue
                chosen.append(t)
            if not chosen:
                continue
            used = sorted({x for t in chosen for x in t})
            remap = {old: new for new, old in enumerate(used)}
            out.append((part, b"".join(records[x] for x in used), len(used),
                        mesh_simplify.stripify([tuple(remap[x] for x in t) for t in chosen])))
    return out


def near_small_parts(meshes: list):
    """(FP_COARSE) locked(position) for mesh_simplify: TRUE near a part too
    small to simplify (the rifle's ammunition counter, a screen): within its
    box widened by a quarter of its diagonal, so the faces it lies on keep
    their place and do not cover it (2026-11-02: the rifle's counter housing
    moved in front of the counter at every coarse size). Only a part small
    beside the model's (a tenth of its diagonal): the plasma weapons' glow
    strips and the needler's needles run along the whole gun, and locking
    around them left those meshes larger than today's"""
    from . import mesh_simplify as ms
    from .plugins import trim
    boxes, everything = [], []
    for vertex_bytes, vertex_count, strip in meshes:
        points = [ms.VERTEX.unpack_from(vertex_bytes, i * ms.VERTEX_SIZE)[0:3] for i in range(vertex_count)]
        everything += points
        if len(ms.strip_triangles(strip)) >= trim.FP_MINIMUM_TRIANGLES:
            continue
        low = [min(p[k] for p in points) for k in range(3)]
        high = [max(p[k] for p in points) for k in range(3)]
        boxes.append((low, high))
    if not everything:
        return None
    size = math.dist([min(p[k] for p in everything) for k in range(3)], [max(p[k] for p in everything) for k in range(3)])
    widened = []
    for low, high in boxes:
        diagonal = math.dist(low, high)
        if diagonal <= 0.1 * size:
            margin = max(diagonal * 0.25, 1e-3)
            widened.append(([c - margin for c in low], [c + margin for c in high]))
    boxes = widened

    def locked(position):
        return any(all(low[k] <= position[k] <= high[k] for k in range(3)) for low, high in boxes)
    return locked if boxes else None


def coarse_part(vertex_bytes: bytes, vertex_count: int, indices: list, ratio: float, settings: dict, locked):
    """(FP_COARSE) the part welded and simplified, or today's quarter-view
    part where that has fewer triangles (a coarse size is never more than
    today's): mesh_simplify.simplify_part's shape"""
    from . import mesh_simplify as ms
    welded = normal_weld(vertex_bytes, vertex_count, indices)
    coarse = ms.simplify_part(*welded, ratio, settings["error"], locked)
    today = ms.simplify_part(vertex_bytes, vertex_count, indices, FP_QUARTER["ratio"], FP_QUARTER["error"])
    return coarse if len(coarse[2]) <= len(today[2]) else today


def normal_weld(vertex_bytes: bytes, vertex_count: int, indices: list) -> tuple:
    """(FP_COARSE) the part's vertices of one position, texture coordinate
    and skin welded into one, its normal its copies' summed over their
    triangles: its vertex bytes, count and strip"""
    from . import mesh_simplify as ms
    records = [bytearray(vertex_bytes[i * ms.VERTEX_SIZE:(i + 1) * ms.VERTEX_SIZE]) for i in range(vertex_count)]
    decoded = [ms.VERTEX.unpack(bytes(r)) for r in records]
    first, weld = {}, []
    for index, v in enumerate(decoded):
        key = (v[0:3], v[6], v[7], v[8], v[9], v[10] & 0xFF if v[8] != v[9] else 0)
        weld.append(first.setdefault(key, index))
    triangles = ms.strip_triangles(indices)
    welded = [t for t in ((weld[a], weld[b], weld[c]) for a, b, c in triangles) if len(set(t)) == 3]
    sums = {x: [0.0, 0.0, 0.0] for t in welded for x in t}
    for triangle in triangles:
        for x in triangle:
            if weld[x] in sums:
                n = ms.normal_unpack(decoded[x][3])
                for k in range(3):
                    sums[weld[x]][k] += n[k]
    used = sorted(sums)
    for x in used:
        s = sums[x]
        length = math.sqrt(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]) or 1.0
        struct.pack_into("<I", records[x], 12, _normal_pack((s[0] / length, s[1] / length, s[2] / length)))
    remap = {old: new for new, old in enumerate(used)}
    strip = ms.stripify([(remap[a], remap[b], remap[c]) for a, b, c in welded])
    return b"".join(bytes(records[x]) for x in used), len(used), strip


def third_person_geometry(trimmer, instance, geometries: list, indices: list, tp: tuple, mesh):
    """(--trim-tp-redesign, phase WM W5r) a third-person model's geometry made from a redesign's variant lit by the
    game: the level-1 geometry's parts with the variant in place of its model-shader parts (redesigned), its shader
    reference a new one picking the variant's atlas (fp_redesign.add_atlases, the atlas drawn at every view count);
    the variant's nodes the first person's, which must be this model's by name. Its index, or None (said)"""
    from . import fp_redesign, geometry
    from .plugins import trim
    xmap, data = trimmer.xmap, trimmer.xmap.data
    entry, atlas = tp
    variant = entry["design"]["variants"][entry["variant"]]
    level1 = {idx[1] for idx in indices if 0 <= idx[1] < len(geometries)}
    if len(level1) != 1 or atlas is None:
        print(f"trim: --trim-tp-redesign: {instance.name} keeps its own: "
              f"{'its atlas is not in the map' if atlas is None else 'not one level-1 geometry'}")
        return None
    source = level1.pop()

    def node_names(model):
        return [data[at:at + 32].split(b"\0")[0] for at in xmap.block(model.offset + geometry.MODEL_NODES, 156)]
    fp_model = next((m for m in xmap.tags_of("mode") if m.name == entry["fp_model"]), None)
    used = sorted({v[5] for v in variant["vertices"]})
    ours, theirs = node_names(instance), node_names(fp_model) if fp_model else []
    if any(n >= len(ours) or n >= len(theirs) or ours[n] != theirs[n] for n in used):
        print(f"trim: --trim-tp-redesign: {instance.name} keeps its own: the variant's nodes are not its own")
        return None
    parts, shaded = [], []
    for part in xmap.block(geometries[source] + trim.GEOMETRY_PARTS, trim.PART_SIZE):
        found = mesh(part)
        if found is None:
            return None
        k = struct.unpack_from("<h", data, part + geometry.PART_SHADER_INDEX)[0]
        refs = xmap.block(instance.offset + geometry.MODEL_SHADERS, geometry.SHADER_REFERENCE_SIZE)
        shader = fp_redesign._datum_tag(xmap, refs[k]) if 0 <= k < len(refs) else None
        parts.append((part,) + tuple(found))
        shaded.append((0,) if shader is not None and geometry.group_name(shader.group) == "soso" else None)
    head = redesign_head(xmap, instance, geometries[source])
    shaders, why = (None, "no model-shader part") if head is None else \
        fp_redesign.add_atlases(trimmer, instance, head, [atlas + (fp_redesign.VIEWS["1"] | fp_redesign.VIEWS["2"] |
                                                                  fp_redesign.VIEWS["34"],)])
    if why:
        print(f"trim: --trim-tp-redesign: {instance.name} keeps its own: {why}")
        return None
    variant_meshes = fp_redesign.meshes(variant)
    parts, _ = redesigned(parts, shaded, variant_meshes)
    for k in range(len(variant_meshes)):
        parts[k] = parts[k][:4] + (shaders[0],)
    return trimmer.add_geometries(instance, [parts])


def far_geometry(trimmer, far, fp, stats: dict) -> None:
    """the far geometries and the first person's quarter-view ones added
    (Trimmer.add_geometries), and lod 1 with each model's new levels and
    cutoffs (above)"""
    from . import far_hull, fp_bake, fp_redesign, geometry, mesh_simplify, pine_far
    from .plugins import trim
    xmap, data = trimmer.xmap, trimmer.xmap.data
    base = trimmer.tags.file_offset
    pine_plan = far.get("pine") if far else None      # (--trim-pine-far, pine_far.stage's)
    pine_bitmaps = {}                                  # a leaf shader's index: the atlas's bitmap in its base map's tag
    skies = geometry.sky_models(xmap)
    made = {}                   # a model's offset: {source geometry: its new geometry}
    made8 = {}                  # (cut 5) a first-person model's offset: {source geometry: its third mesh's geometry}
    made1 = {}                  # (--trim-fp-redesign) a first-person model's offset: {source: its 1-view variant's}
    made1live = {}              # (--trim-fp-redesign-live-1view twin) a model's offset: {source: its live 1-view variant's}
    twins = {}                  # (--trim-far-cover twin) a model's offset: {source geometry: tier B's, its level 1}
    made_tp = {}                # (--trim-tp-redesign, phase WM W5r) a third person's offset: its redesign's geometry
    cover = far.get("cover") if far else None
    covers = cover_models(xmap) if cover else {}
    shader_cache = {}
    bake = fp and fp.get("bake")
    poses = fp_bake.idle_poses(xmap) if bake else {}
    reader = geometry.Reader(xmap) if bake else None

    def mesh(part):
        """a part's vertex bytes, count and strip, or None where they aren't
        a strip over its own vertices"""
        triangle_count = struct.unpack_from("<i", data, part + trim.PART_TRIANGLE_COUNT)[0]
        vertex_count = struct.unpack_from("<i", data, part + trim.PART_VERTEX_COUNT)[0]
        if triangle_count <= 0 or vertex_count <= 0:
            return None
        found = []
        for field in (trim.PART_TRIANGLE_BUFFER_OBJECT, trim.PART_VERTEX_BUFFER_OBJECT):
            buffer_object = trim.u32(data, part + field) - trimmer.tags.base
            found.append(trim.u32(data, base + buffer_object + 4) - trimmer.tags.base)
        strip = list(struct.unpack_from(f"<{triangle_count + 2}H", data, base + found[0]))
        if max(strip) >= vertex_count:
            return None
        return data[base + found[1]:base + found[1] + vertex_count * mesh_simplify.VERTEX_SIZE], vertex_count, strip

    for instance in xmap.tags_of("mode"):
        first_person = bool(trim.FIRST_PERSON.search(instance.name))
        settings = fp if first_person else far
        if instance.offset < 0 or instance.name in skies or not settings:
            continue
        if instance.offset in trimmer.cut_models:
            # (--trim-cut-weapons: lod leaves out every geometry of it)
            continue
        geometries = xmap.block(instance.offset + trim.MODEL_GEOMETRIES, trim.GEOMETRY_SIZE)
        permutations = [p for region in xmap.block(instance.offset + trim.MODEL_REGIONS, trim.REGION_SIZE)
                        for p in xmap.block(region + trim.REGION_PERMUTATIONS, trim.PERMUTATION_SIZE)]
        indices = [struct.unpack_from("<5h", data, p + trim.PERMUTATION_GEOMETRY_INDICES) for p in permutations]
        # (the far geometry from the super low; the first person's from what it draws)
        sources = sorted({idx[1 if first_person else 0] for idx in indices
                          if 0 <= idx[1 if first_person else 0] < len(geometries)})
        new, entry = [], {"parts": 0, "triangles": [0, 0], "vertices": [0, 0]}
        ratio = settings["ratio"]
        if ratio is None:
            # (a budget of triangles a model: its simplified parts' share of it)
            big = sum(len(mesh_simplify.strip_triangles(found[2])) for source in sources
                      for part in xmap.block(geometries[source] + trim.GEOMETRY_PARTS, trim.PART_SIZE)
                      for found in [mesh(part)] if found)
            ratio = min(FP_QUARTER["ratio"], settings["budget"] / max(big, 1))
        locked = None
        diameter = covers.get(instance.offset) if not first_person else None
        shaders = xmap.block(instance.offset + geometry.MODEL_SHADERS, geometry.SHADER_REFERENCE_SIZE) \
            if diameter else []
        twin_new = []
        # (--trim-fp-redesign: the model's design, and each of its variants' shader reference, picking its atlas)
        design = (settings.get("redesign") or {}).get(instance.name) if first_person and bake == "on" and \
            poses.get(instance.name) else None
        redesign_shaders, new1, new1live = {}, [], []
        # (phase FPS, --trim-fp-screens-opaque: the model's screens' plan, fp_screens.plan's, and its levels' shaders)
        screens = (settings.get("screens") or {}).get(instance.name) if design else None
        if design:
            levels_used = [level for level in fp_redesign.LEVELS if level != "34" or settings.get("eighth")]
            if "1_live" in design["levels"]:
                levels_used.append("1_live")
            variants = sorted({design["levels"][level] for level in levels_used if level in design["levels"]})
            head = redesign_head(xmap, instance, geometries[sources[0]]) if len(sources) == 1 else None
            # (each atlas marked with the view counts that draw it: the preload leaves out the others)
            drawn = {v: fp_redesign.views_mask([level for level in levels_used if design["levels"].get(level) == v] +
                                               (["34"] if not settings.get("eighth") and
                                                design["levels"].get("2") == v else []))
                     for v in variants}
            atlases = [settings["redesign_atlases"].get((instance.name, v)) for v in variants]
            atlases = [a + (drawn[v],) if a else None for a, v in zip(atlases, variants)]
            shader_indices, why = (None, "not one geometry with a model-shader part") if head is None else \
                (None, "its atlases are not in the map") if None in atlases else \
                fp_redesign.add_atlases(trimmer, instance, head, atlases)
            if shader_indices is not None and screens:
                # (phase FPS: each level's screens' composite a bitmap after the atlases, a shader reference of the
                # head's picking it, marked with the view counts that draw it)
                composites = [screens["atlases"][level][:4] + (fp_redesign.views_mask(
                    [level] + (["34"] if level == "2" and not settings.get("eighth") else [])),
                    screens["atlases"][level][4]) for level in sorted(screens["levels"])]
                screen_shaders, why = fp_redesign.add_atlases(trimmer, instance, head, composites)
                if screen_shaders is None:
                    print(f"trim: --trim-fp-screens-opaque: {instance.name} keeps its screens: {why}")
                    screens = None
                else:
                    screens = dict(screens, shaders=dict(zip(sorted(screens["levels"]), screen_shaders)))
            if shader_indices is None:
                print(f"trim: --trim-fp-redesign: {instance.name} keeps today's first person: {why}")
                design = None
            else:
                redesign_shaders = {v: (fp_redesign.meshes(design["variants"][v]), shader,
                                        bool(design["variants"][v].get("live")))
                                    for v, shader in zip(variants, shader_indices)}
                entry["redesign"] = {level: [design["levels"][level],
                                             sum(len(mesh_simplify.strip_triangles(m[2]))
                                                 for m in redesign_shaders[design["levels"][level]][0]),
                                             sum(m[1] for m in redesign_shaders[design["levels"][level]][0]),
                                             len(redesign_shaders[design["levels"][level]][0])]
                                     for level in levels_used if level in design["levels"]}

        def variant_of(level):
            return redesign_shaders.get(design["levels"].get(level)) if design else None

        def as_variant(parts, baked, variant, level=None):
            """a level's parts with the variant in place of its model-shader parts, baked, its shader reference
            the variant's; (phase FPS) its screens one opaque part where the level's are"""
            parts, baked = redesigned(parts, baked, variant[0])
            parts = [(p[0],) + m if m else p for p, m in zip(parts, baked)]
            for k in range(len(variant[0])):
                parts[k] = parts[k][:4] + (variant[1],)
            if screens and level in screens.get("shaders", {}):
                from . import fp_screens
                parts, baked = fp_screens.swap(parts, baked, screens, level, screens["shaders"][level])
                entry.setdefault("screens opaque", []).append(level)
            return parts, baked

        coarse_glass, coarse_glass_on = None, False
        if first_person and settings.get("coarse_see_through"):
            # (near_small_parts' locks: None when no part is small beside the model's (the needler's needles run along
            # the whole gun), as the third mesh takes them)
            coarse_glass_on = True
            # (--trim-fp-coarse-see-through: each other-shader part's index, and the third mesh's locks)
            fp_shaders = xmap.block(instance.offset + geometry.MODEL_SHADERS, geometry.SHADER_REFERENCE_SIZE)
            coarse_glass = near_small_parts([found for source in sources
                                             for part in xmap.block(geometries[source] + trim.GEOMETRY_PARTS,
                                                                    trim.PART_SIZE)
                                             for found in [mesh(part)] if found])

            def glass(part):
                index = struct.unpack_from("<h", data, part + geometry.PART_SHADER_INDEX)[0]
                datum = struct.unpack_from("<I", data, fp_shaders[index] + 12)[0] \
                    if 0 <= index < len(fp_shaders) else 0xFFFFFFFF
                return datum != 0xFFFFFFFF and (datum & 0xFFFF) < len(xmap.tags) and \
                    geometry.group_name(xmap.tags[datum & 0xFFFF].group) != "soso"
        if first_person and settings.get("weld"):
            locked = near_small_parts([found for source in sources
                                       for part in xmap.block(geometries[source] + trim.GEOMETRY_PARTS, trim.PART_SIZE)
                                       for found in [mesh(part)] if found])
        # (--trim-pine-far: a see-through tree's far level, its planes over the atlas bitmap added once to the cards'
        # base map's bitmap tag, a shader reference of its own to it)
        pine = pine_plan["models"].get(instance.name) if pine_plan and not first_person else None
        pine_shader = None
        if pine:
            key = pine["bitmap"].index
            if key not in pine_bitmaps:
                atlas = pine_plan["atlas"]
                pine_bitmaps[key], why = fp_redesign.add_bitmaps(trimmer, instance, pine["head"], [atlas + (7,)])
                if pine_bitmaps[key] is None:
                    print(f"trim: --trim-pine-far: {instance.name} keeps today's model: {why}")
            if pine_bitmaps[key] is None:
                pine = None
            else:
                pine_shader = fp_redesign.add_shader_references(trimmer, instance, pine["head"], pine_bitmaps[key], 1)[0]
        for source in sources:
            parts, counts, twin_parts, raw = [], [0, 0, 0, 0], [], []
            for part in xmap.block(geometries[source] + trim.GEOMETRY_PARTS, trim.PART_SIZE):
                found = mesh(part)
                if found is None:
                    parts = None
                    break
                raw.append((part,) + found)
                vertex_bytes, vertex_count, strip = found
                triangles = len(mesh_simplify.strip_triangles(strip))
                twin = None
                if pine and part == pine["leaf"]:
                    # (the cards: the planes, their shader reference's own)
                    planes_bytes, planes_count, planes_strip = pine_far.vertices(pine)
                    parts.append((part, planes_bytes, planes_count, planes_strip, pine_shader))
                    twin_parts.append((part, planes_bytes, planes_count, planes_strip))
                    counts = [counts[0] + triangles, counts[1] + len(mesh_simplify.strip_triangles(planes_strip)),
                              counts[2] + found[1], counts[3] + planes_count]
                    entry["pine far"] = True
                    continue
                if triangles >= trim.FP_MINIMUM_TRIANGLES and diameter:
                    # (a cover-sized scenery model's opaque part: its far geometry cover-safe; tier B's kept as
                    # its twin for the A/B disc)
                    shader_index = struct.unpack_from("<h", data, part + geometry.PART_SHADER_INDEX)[0]
                    datum = struct.unpack_from("<I", data, shaders[shader_index] + 12)[0] \
                        if 0 <= shader_index < len(shaders) else 0xFFFFFFFF
                    shader = xmap.tags[datum & 0xFFFF] if datum != 0xFFFFFFFF and (datum & 0xFFFF) < len(xmap.tags) \
                        else None
                    twin = far_part(vertex_bytes, vertex_count, strip, settings["ratio"], settings["error"])[:3]
                    if see_through(xmap, shader, shader_cache):
                        vertex_bytes, vertex_count, strip = twin
                    else:
                        vertex_bytes, vertex_count, strip, _ = far_hull.simplify(
                            vertex_bytes, vertex_count, strip, settings["error"] * diameter, weld=True)
                        entry["cover parts"] = entry.get("cover parts", 0) + 1
                elif triangles >= trim.FP_MINIMUM_TRIANGLES and coarse_glass_on and glass(part):
                    vertex_bytes, vertex_count, strip, _ = coarse_part(vertex_bytes, vertex_count, strip,
                                                                       settings["eighth"]["ratio"], settings["eighth"],
                                                                       coarse_glass)
                    # (the report: the see-through parts made coarse, their vertices before and after)
                    seen = entry.setdefault("coarse see-through", [0, 0, 0])
                    entry["coarse see-through"] = [seen[0] + 1, seen[1] + found[1], seen[2] + vertex_count]
                elif triangles >= trim.FP_MINIMUM_TRIANGLES:
                    if first_person and settings.get("weld"):
                        vertex_bytes, vertex_count, strip, _ = coarse_part(vertex_bytes, vertex_count, strip, ratio,
                                                                           settings, locked)
                    else:
                        simplify = mesh_simplify.simplify_part if first_person else far_part
                        vertex_bytes, vertex_count, strip, _ = simplify(vertex_bytes, vertex_count, strip,
                                                                        ratio if first_person else settings["ratio"],
                                                                        settings["error"])
                parts.append((part, vertex_bytes, vertex_count, strip))
                twin_parts.append((part,) + (twin or (vertex_bytes, vertex_count, strip)))
                counts = [counts[0] + triangles, counts[1] + len(mesh_simplify.strip_triangles(strip)),
                          counts[2] + found[1], counts[3] + vertex_count]
            if not parts or counts[3] > FAR_MOST_KEPT * counts[2]:
                continue
            twin_new.append((source, twin_parts))
            baked, fit = [None] * len(parts), None
            if first_person and bake and poses.get(instance.name):
                baked, fit = fp_bake.bake_model(xmap, reader, instance, parts, poses[instance.name])
                entry.setdefault("baked vertices", [0, 0])
                entry["baked vertices"] = [entry["baked vertices"][0] + sum(p[2] for p in parts),
                                           entry["baked vertices"][1] + sum((m or p[1:])[1] for p, m in zip(parts, baked))]
                if variant_of("1"):
                    parts1, baked1 = as_variant(parts, baked, variant_of("1"), "1")
                    # (--trim-fp-redesign-xbox-parts: the variant's "xbox_parts", the Xbox's own faces from its own
                    # part, its header (shader), texture coordinates and normals kept, unbaked: lit live)
                    extra = xbox_parts(xmap, instance, raw, design["variants"][design["levels"]["1"]])
                    parts1, baked1 = parts1 + extra, baked1 + [None] * len(extra)
                    entry["xbox parts"] = [sum(len(mesh_simplify.strip_triangles(e[3])) for e in extra),
                                           sum(e[2] for e in extra)] if extra else None
                    if variant_of("1")[2]:
                        # (--trim-fp-redesign-live-1view: drawn unbaked, lit by the game as today's 1-view mesh)
                        new1.append((source, parts1, [None] * len(parts1), None))
                    else:
                        new1.append((source, parts1, baked1, fit))
                if variant_of("1_live"):
                    # (the twin: the live-lit 1-view variant too, unbaked, its own geometry)
                    parts1l, _ = as_variant(parts, baked, variant_of("1_live"))
                    new1live.append((source, parts1l, [None] * len(parts1l), None))
                if variant_of("2"):
                    parts, baked = as_variant(parts, baked, variant_of("2"), "2")
                elif bake == "on":
                    parts = [(p[0],) + m if m else p for p, m in zip(parts, baked)]
            new.append((source, parts, baked, fit))
            entry["parts"] += len(parts)
            entry["triangles"] = [entry["triangles"][0] + counts[0], entry["triangles"][1] + counts[1]]
            entry["vertices"] = [entry["vertices"][0] + counts[2], entry["vertices"][1] + counts[3]]
        if not new:
            continue
        # (cut 5, cuts-3-4-views-1106.md: first person's third mesh for the 3-4-view views, 15% at 6% welded as
        # FP_COARSE's, each model's second geometry made again at that share and baked as the quarter-view one is;
        # a source whose coarse parts keep over FAR_MOST_KEPT of the quarter's vertices has none)
        new8 = []
        if first_person and settings.get("eighth"):
            coarse8 = settings["eighth"]
            locked8 = near_small_parts([found for source in sources
                                        for part in xmap.block(geometries[source] + trim.GEOMETRY_PARTS, trim.PART_SIZE)
                                        for found in [mesh(part)] if found])
            for source in sources:
                parts8 = []
                for part in xmap.block(geometries[source] + trim.GEOMETRY_PARTS, trim.PART_SIZE):
                    found = mesh(part)
                    if found is None:
                        parts8 = None
                        break
                    vertex_bytes, vertex_count, strip = found
                    if len(mesh_simplify.strip_triangles(strip)) >= trim.FP_MINIMUM_TRIANGLES:
                        vertex_bytes, vertex_count, strip, _ = coarse_part(vertex_bytes, vertex_count, strip,
                                                                           coarse8["ratio"], coarse8, locked8)
                    parts8.append((part, vertex_bytes, vertex_count, strip))
                if not parts8:
                    continue
                baked8, fit8 = [None] * len(parts8), None
                if bake and poses.get(instance.name):
                    baked8, fit8 = fp_bake.bake_model(xmap, reader, instance, parts8, poses[instance.name])
                    if variant_of("34"):
                        parts8, baked8 = as_variant(parts8, baked8, variant_of("34"), "34")
                    elif bake == "on":
                        parts8 = [(p[0],) + m if m else p for p, m in zip(parts8, baked8)]
                new8.append((source, parts8, baked8, fit8))
            entry["eighth"] = [sum(len(mesh_simplify.strip_triangles(p[3])) for _, parts, _, _ in new for p in parts),
                               sum(len(mesh_simplify.strip_triangles(p[3])) for _, parts, _, _ in new8 for p in parts)]
        first = trimmer.add_geometries(instance, [parts for _, parts, _, _ in new + new8 + new1 + new1live])
        # (each added part, in order: a baked one's fit, and on the A/B disc its baked twin)
        added = trimmer.added_parts[-sum(len(parts) for _, parts, _, _ in new + new8 + new1 + new1live):]
        # (each added first-person part's level, for fp_unseen.py; and whether it is a redesign's)
        if first_person:
            roles = [("quarter", parts) for _, parts, _, _ in new] + [("eighth", parts) for _, parts, _, _ in new8] + \
                [("today", parts) for _, parts, _, _ in new1] + [("today", parts) for _, parts, _, _ in new1live]
            for one, (role, part) in zip(added, [(role, part) for role, parts in roles for part in parts]):
                one["level"] = role
                one["redesign"] = len(part) > 4
            # (the 1-view live twins, for the trim's report of each model's bytes: phase FPR7)
            for one in added[len(added) - sum(len(parts) for _, parts, _, _ in new1live):]:
                one["live"] = True
        for one, (baked_mesh, fit) in zip(added, [(m, f) for _, _, meshes, f in new + new8 + new1 + new1live
                                                  for m in meshes]):
            if baked_mesh is not None and bake == "twin":
                one["twin"], one["twin_fit"] = baked_mesh, fit
            elif baked_mesh is not None:
                one["fit"] = fit
                # (--trim-fp-redesign-range: a redesign's baked part, its atlas at full range: the runtime clamps its
                # light at half)
                if settings.get("redesign_range") and one.get("redesign"):
                    one["shade_half"] = True
        if screens and screens.get("shaders"):
            # (phase FPS: a screens' composite part, its block marked (geometry.FLAG_SCREENS: drawn unlit, its slots'
            # cells picked by the game) and shaded, so its normals are read as shades)
            composite = set(screens["shaders"].values())
            for one, part in zip(added, [part for _, parts, _, _ in new + new8 + new1 + new1live for part in parts]):
                if len(part) > 4 and part[4] in composite:
                    one["screens"] = True
                    one.setdefault("fit", None)
                    one["fit"] = one["fit"] or (0.0, 0.0, 0.0, 0.0)
                    one.pop("twin", None)
                    one.pop("shade_half", None)     # (drawn unlit: FPR7R's half-light clamp never applies to it)
        made[instance.offset] = {source: first + k for k, (source, *_) in enumerate(new)}
        if new8:
            made8[instance.offset] = {source: first + len(new) + k for k, (source, *_) in enumerate(new8)}
        if new1:
            made1[instance.offset] = {source: first + len(new) + len(new8) + k for k, (source, *_) in enumerate(new1)}
        if new1live:
            made1live[instance.offset] = {source: first + len(new) + len(new8) + len(new1) + k
                                          for k, (source, *_) in enumerate(new1live)}
        if cover == "twin" and entry.get("cover parts") and all(idx[0] == idx[1] for idx in indices):
            twin_first = trimmer.add_geometries(instance, [parts for _, parts in twin_new])
            twins[instance.offset] = {source: twin_first + k for k, (source, _) in enumerate(twin_new)}
            flags = struct.unpack_from("<I", data, instance.offset)[0]
            trimmer.rebuild.patch(0, trimmer.tag_offset(instance.offset), struct.pack("<I", flags | COVER_TWIN_FLAG))
            entry["twin"] = True
        tp = None if first_person else (settings.get("third_person") or {}).get(instance.name)
        if tp and new:
            # (phase WM, W5r: a redesign's variant lit by the game drawn as this third person above the far geometry,
            # in the place of the level-1 geometry's model-shader parts, its other shaders' parts kept; the Xbox's
            # levels are then drawn by nothing and lod leaves them out)
            made_tp_geometry = third_person_geometry(trimmer, instance, geometries, indices, tp, mesh)
            if made_tp_geometry is not None:
                made_tp[instance.offset] = made_tp_geometry
                entry["third person"] = tp[0]["variant"]
        # the cutoffs: below threshold, the new geometry
        cut = list(struct.unpack_from("<5f", data, instance.offset + 8))
        threshold = settings["pixels"] / (1.0 if first_person else settings["error"])
        if pine:
            threshold = pine["cutoff"]       # (--trim-pine-far: the planes under the cutoff of its own)
        if first_person and instance.offset in made8:
            # (levels [eighth, quarter, today's x3]: a view's pixels, which first_person_weapons.c scales by 0.4 at 3
            # and 4 views, choose the eighth under EIGHTH_PIXELS, the quarter-view mesh under the threshold)
            new_cut = [cut[0], EIGHTH_PIXELS] + [threshold] * 3
        elif first_person:
            new_cut = [cut[0]] + [threshold] * 4
        elif any(idx[0] != idx[1] for idx in indices):
            new_cut = [cut[0], min(threshold, cut[1])] + [cut[1]] * 3
        else:
            new_cut = [cut[0]] + [threshold] * 4
        if instance.offset in made_tp:
            # (W5r: the far geometry below the threshold, the redesign above it)
            new_cut = [cut[0]] + [threshold] * 4
        if first_person and instance.offset in made1live:
            # (the twin: levels 3 and 4 the live-lit 1-view variant, past a cutoff no view reaches)
            new_cut[3] = new_cut[4] = LIVE_PIXELS
        trimmer.rebuild.patch(0, trimmer.tag_offset(instance.offset + 8), struct.pack("<5f", *new_cut))
        entry["cutoffs"] = [cut, new_cut]
        entry["geometries"] = {source: first + k for k, (source, *_) in enumerate(new)}
        stats[instance.name] = entry

    def levels(instance, idx):
        low = idx[1]
        added = made.get(instance.offset, {})
        if trim.FIRST_PERSON.search(instance.name):
            # (--trim-fp-redesign: the 1-view variant in place of today's mesh, which nothing then draws)
            one = made1.get(instance.offset, {}).get(low, low)
            # (--trim-fp-redesign-live-1view twin: levels 3 and 4 the live-lit 1-view variant)
            live = made1live.get(instance.offset, {}).get(low, one)
            if low in added and low in made8.get(instance.offset, {}):
                return [made8[instance.offset][low], added[low], one, live, live]
            return [added[low], one, one, live, live] if low in added else idx[:2] + [low] * 3
        if instance.offset in made_tp and idx[0] in added:
            return [added[idx[0]]] + [made_tp[instance.offset]] * 4
        twin = twins.get(instance.offset, {})
        if idx[0] in twin:
            # (level 1, tier B's twin: the cutoffs [Xbox's, 40, 40, 40, 40] never choose it)
            return [added[idx[0]], twin[idx[0]], low, low, low]
        return [added[idx[0]], idx[0], low, low, low] if idx[0] in added else idx[:2] + [low] * 3

    trimmer.lod(1, True, levels)

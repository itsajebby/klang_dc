"""The first person's dark meshlets: for each first-person animation, the
meshlets of a model part that draw nothing in any pose it can have (phase
FP1, an internal note; N105's design,
an internal note).

A first-person weapon or arms model, posed by its weapon's animation graph
(fp_pose.py: the camera's frame times the graph's node matrices times each
model node's default inverse), has meshlets whose every triangle faces away
from the eye or lies outside the view in every frame of an animation: the
walk culls each of them, after the meshlet has been transformed, lit and
walked. This finds them offline, per animation, and the converter writes
them as masks the runtime reads (FORMAT.md, "Dark").

What the pose can be while a state animation plays. The state animation's
frame is the base (first_person_weapon_build_node_matrices); over it the game
lays, in this order: the ammunition counter's animation (a frame from the
rounds loaded), the moving animation (the walk's sway, while the player's
throttle is over 0.1), the overcharge jitter, and the 9-frame overlay
animation's frames at scales of up to 1 (the player's sideways and forward
motion, the turning, the firing push-back), each a rotation, a translation
and a scale blended in by its scale. The frame drawn is also the pose
between two ticks (render_interpolation.c), so the midpoint of two frames is
a pose too. So the poses tried for each frame of an animation are: the frame
alone; with the moving animation at a frame; with each overlay frame at a
scale; and mixtures of those, at scales 0, a half and 1. A mixture is one of
a fixed set made by a fixed generator (no randomness that changes between
runs). The runtime draws a meshlet marked for an animation unmarked when the
animation is blending in (first_person_weapon's interpolation) or has just
changed (a pose between two animations is none of these).

A triangle is dark in a pose when, with the corners in the camera's frame
(x forward, y left, z up, the eye at the origin; the corners skinned by their
two nodes' matrices as the game skins them), it faces away by a margin (the
walk's back face under the counter-clockwise cull, which the runtime applies
only where the draw's cull is that), or lies wholly beyond one of the view's
planes, drawn wider than any view. A meshlet is dark for an animation when
every triangle of it is dark in every pose of every frame. (The proof's
shortcut: a meshlet whose every vertex lies beyond one plane, tested on the
corners of its vertices' boxes in each node's space, is dark without the
triangles being tested; any other is tested a triangle at a time.)
"""

import math
import re
import struct
import types

from . import fp_pose, results, xbox_animations

# (phase BLD: the code a carried result is this code's: results.py)
CODE = results.code(__file__, fp_pose.__file__, xbox_animations.__file__)

# the slots of the weapon's first_person_weapon_animations block (weapons.h)
SLOT_MOVING, SLOT_OVERLAYS, SLOT_OVERCHARGED_JITTER, SLOT_AMMUNITION = 3, 4, 15, 17
# struct animation_graph's first_person_weapon_animations: its block, the element's animations block, an index
GRAPH_FIRST_PERSON_ANIMATIONS, FIRST_PERSON_ANIMATIONS_ELEMENT, FIRST_PERSON_ANIMATIONS_BLOCK = 0x48, 0x1C, 0x10
BASE, OVERLAY = 0, 1
OVERLAY_SLOTS = (SLOT_MOVING, SLOT_OVERLAYS, SLOT_OVERCHARGED_JITTER, SLOT_AMMUNITION)

# a triangle faces away when the cosine of the angle between its plane and the ray to its corner is at least this
# (the runtime's own test would use 1e-3; the poses are sampled, so a margin of 2% of the grazing angle)
AWAY_COSINE = 0.02
# the view's planes, wider than any a player has: the camera's vertical half-tangent is the unit's field of view
# (70 degrees) x 0.85 x 0.75, 0.446, and the window's horizontal one 0.595 at 4:3 (render_cameras.c); every
# split-screen view is a crop of the window's frustum (render_camera_build_frustum_bounds), and a zoom narrows it.
# The port has no setting that widens it (view_fov.c reads display.fov, which the Dreamcast's config leaves unset).
# These are 20% wider across and 23% higher; the margin beyond a plane is in model units
VIEW_HALF_TANGENT_X, VIEW_HALF_TANGENT_Z, VIEW_MARGIN = 0.72, 0.55, 0.002
# base poses' midpoints (the pose between two ticks) at these fractions of the way to the next frame
MIDPOINTS = (0.5,)
# the mixtures tried over each base pose, besides the pose alone and the pose with each single overlay
MIXTURES = 4
SCALES = (0.0, 0.5, 1.0)
IDENTITY_QUATERNION = (0.0, 0.0, 0.0, 1.0)


# ---------- orientations: [i, j, k, w, tx, ty, tz, scale], the game's real_orientation

def quaternion_multiply(a: tuple, b: tuple) -> tuple:
    """quaternions_multiply(a, b) (real_math.c)"""
    return (a[1] * b[2] + a[0] * b[3] + a[3] * b[0] - a[2] * b[1],
            a[3] * b[1] + a[1] * b[3] + a[2] * b[0] - a[0] * b[2],
            a[2] * b[3] + a[0] * b[1] + a[3] * b[2] - a[1] * b[0],
            a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2])


def quaternion_interpolate(a: tuple, b: tuple, t: float) -> tuple:
    """quaternions_interpolate(a, b, t): not normalised, the shorter way"""
    v = 1.0 - t
    if sum(x * y for x, y in zip(a, b)) < 0.0:
        t = -t
    return tuple(x * v + y * t for x, y in zip(a, b))


def normalise(q: tuple) -> tuple:
    n = math.sqrt(sum(c * c for c in q)) or 1.0
    return tuple(c / n for c in q)


def orientations_of(node_count: int, animation, values: dict) -> list:
    """a frame's orientation a node: its channel's value where the frame (or
    the animation's default data) has one, the identity where not"""
    out = []
    for node in range(node_count):
        q = values.get((xbox_animations.ROTATION, node))
        t = values.get((xbox_animations.TRANSLATION, node), (0.0, 0.0, 0.0))
        s = values.get((xbox_animations.SCALE, node), (1.0,))[0]
        q = IDENTITY_QUATERNION if q is None else normalise(tuple(c / 32767.0 for c in q))
        out.append([q[0], q[1], q[2], q[3], t[0], t[1], t[2], s])
    return out


def orientations_blend(a: list, b: list, t: float) -> list:
    """orientations_interpolate: between two ticks' poses, a node at a time"""
    out = []
    for x, y in zip(a, b):
        q = normalise(quaternion_interpolate(tuple(x[:4]), tuple(y[:4]), t))
        out.append([*q] + [x[k] * (1.0 - t) + y[k] * t for k in range(4, 8)])
    return out


def apply_overlay(orientations: list, animation, frame_values: list, scale: float) -> None:
    """overlay_animation_apply_scaled (and overlay_animation_apply at scale
    1): the animation's flagged nodes' rotations, translations and scales
    laid over the orientations"""
    for (kind, node), value in zip(animation.channels, frame_values):
        if node >= len(orientations):
            continue
        o = orientations[node]
        if kind == xbox_animations.ROTATION:
            q = tuple(c / 32767.0 for c in value)
            r = quaternion_interpolate(IDENTITY_QUATERNION, q, scale)
            o[0:4] = quaternion_multiply(r, tuple(o[0:4]))
        elif kind == xbox_animations.TRANSLATION:
            o[4] += value[0] * scale
            o[5] += value[1] * scale
            o[6] += value[2] * scale
        else:
            o[7] *= value[0] * scale + (1.0 - scale)


def copy_orientations(orientations: list) -> list:
    return [list(o) for o in orientations]


# ---------- the graph and its models

class Rig:
    """one weapon's first-person animation graph: its nodes in the order the
    game poses them, its animations' frames, and the slots of its overlays"""

    def __init__(self, xmap, graph):
        self.xmap = xmap
        self.graph = graph
        self.nodes = fp_pose.graph_nodes(xmap, graph)
        self.by_name = {name: index for index, (name, *_) in enumerate(self.nodes)}
        self.order = []
        queue, read = [0], 0
        while read < len(queue) and queue:
            index = queue[read]
            read += 1
            self.order.append(index)
            _, sibling, child, _ = self.nodes[index]
            for following in (sibling, child):
                if 0 <= following < len(self.nodes) and len(queue) < 256:
                    queue.append(following)
        self.animations = {}
        for animation in xbox_animations.animations_of(xmap):
            if animation.tag_name == graph.name:
                self.animations[animation.index] = animation
        self.slots = self.slot_indices()
        self._frames = {}
        self._defaults = {}

    def fingerprint(self) -> str:
        """(phase BLD, results.py) a key of everything the poses are made from: the graph's nodes, its slots and each
        animation's fields, default data and frame data (not where they lie in the map)"""
        if getattr(self, "_fingerprint", None) is None:
            data = self.xmap.data
            parts = [self.nodes, sorted(self.slots.items())]
            for index, a in sorted(self.animations.items()):
                parts.append([index, a.name, a.type, a.frame_count, a.frame_size, a.node_count, a.flags, a.rotation_flags,
                              a.translation_flags, a.scale_flags, a.compressed_data_offset, a.default_size, a.data_size,
                              a.default_offset >= 0, a.data_offset >= 0])
                parts.append(bytes(data[a.default_offset:a.default_offset + a.default_size]) if a.default_offset >= 0
                             else b"")
                parts.append(bytes(data[a.data_offset:a.data_offset + a.data_size]) if a.data_offset >= 0 else b"")
            self._fingerprint = results.key(*parts)
        return self._fingerprint

    def slot_indices(self) -> dict:
        """the weapon animations block's animation index a slot"""
        xmap = self.xmap
        elements = xmap.block(self.graph.offset + GRAPH_FIRST_PERSON_ANIMATIONS, FIRST_PERSON_ANIMATIONS_ELEMENT)
        if not elements:
            return {}
        out = {}
        for slot, at in enumerate(xmap.block(elements[0] + FIRST_PERSON_ANIMATIONS_BLOCK, 2)):
            index = xmap.unpack("h", at)[0]
            if index >= 0:
                out[slot] = index
        return out

    def usable(self, animation) -> bool:
        return (animation is not None and not animation.compressed and animation.data_offset >= 0 and
                animation.frame_count > 0)

    def frames(self, index: int):
        if index not in self._frames:
            animation = self.animations[index]
            self._frames[index] = xbox_animations.read_frames(self.xmap, animation)
            self._defaults[index] = fp_pose.default_channels(self.xmap, animation)
        return self._frames[index], self._defaults[index]

    def base_orientations(self, index: int) -> list:
        """each frame's orientations of a state animation"""
        animation = self.animations[index]
        frames, defaults = self.frames(index)
        out = []
        for frame in frames:
            values = dict(defaults)
            values.update(zip(animation.channels, frame))
            out.append(orientations_of(len(self.nodes), animation, values))
        return out

    def matrices(self, orientations: list) -> list:
        """each graph node's matrix, the camera's frame the identity (fp_pose.pose's, from orientations)"""
        count = len(self.nodes)
        matrices = [None] * count
        for index in self.order:
            o = orientations[index]
            local = fp_pose.matrix_from_orientation(tuple(o[0:4]), tuple(o[4:7]), o[7])
            parent = self.nodes[index][3]
            above = fp_pose.IDENTITY if not index or not 0 <= parent < count or matrices[parent] is None else \
                matrices[parent]
            matrices[index] = fp_pose.multiply(above, local)
        return matrices


# a small deterministic generator (the same mixtures on every run and every machine)
class Lcg:
    def __init__(self, seed: int):
        self.state = (seed * 2654435761 + 12345) & 0xFFFFFFFF

    def next(self, n: int) -> int:
        self.state = (self.state * 1664525 + 1013904223) & 0xFFFFFFFF
        return (self.state >> 8) % n


def pose_orientations(rig: Rig, state_index: int):
    """every pose a state animation can have, as lists of orientations: the
    frames and their midpoints, each alone, with each single overlay, with
    the moving animation, and with mixtures (module docstring)"""
    bases = rig.base_orientations(state_index)
    poses = []
    count = len(bases)
    for index, base in enumerate(bases):
        poses.append(base)
        for t in MIDPOINTS:
            poses.append(orientations_blend(base, bases[(index + 1) % count], t))
    overlays = rig.animations.get(rig.slots.get(SLOT_OVERLAYS, -1))
    moving = rig.animations.get(rig.slots.get(SLOT_MOVING, -1))
    ammunition = rig.animations.get(rig.slots.get(SLOT_AMMUNITION, -1))
    jitter = rig.animations.get(rig.slots.get(SLOT_OVERCHARGED_JITTER, -1))
    overlay_frames = rig.frames(overlays.index)[0] if rig.usable(overlays) else []
    moving_frames = rig.frames(moving.index)[0] if rig.usable(moving) else []
    ammunition_frames = rig.frames(ammunition.index)[0] if rig.usable(ammunition) else []
    jitter_frames = rig.frames(jitter.index)[0] if rig.usable(jitter) else []
    generator = Lcg(state_index + 1)
    out = list(poses)
    for number, base in enumerate(poses):
        def laid(overlay_choices, moving_frame, ammunition_frame, jitter_frame):
            o = copy_orientations(base)
            if ammunition_frame is not None:
                apply_overlay(o, ammunition, ammunition_frames[ammunition_frame], 1.0)
            if moving_frame is not None:
                apply_overlay(o, moving, moving_frames[moving_frame], 1.0)
            if jitter_frame is not None:
                apply_overlay(o, jitter, jitter_frames[jitter_frame], 1.0)
            for frame, scale in overlay_choices:
                apply_overlay(o, overlays, overlay_frames[frame], scale)
            return o

        if moving_frames:
            out.append(laid([], number % len(moving_frames), None, None))
        if overlay_frames:
            # (the single overlays, one frame of nine a base pose, at full scale: each frame has its turn)
            out.append(laid([(number % len(overlay_frames), 1.0)], None, None, None))
        for _ in range(MIXTURES):
            choices = []
            if overlay_frames:
                # (the overlay animation's frames come in opposed pairs, 0/1 and so on: both signs of an axis are
                # never at once; four axes and the push-back, each at a scale)
                for first in (0, 2, 4, 6):
                    scale = SCALES[generator.next(3)]
                    if scale and first + 1 < len(overlay_frames):
                        choices.append((first + generator.next(2), scale))
                scale = SCALES[generator.next(3)]
                if scale and len(overlay_frames) > 8:
                    choices.append((8, scale))
            out.append(laid(choices,
                            generator.next(len(moving_frames)) if moving_frames and generator.next(2) else None,
                            generator.next(len(ammunition_frames)) if ammunition_frames and generator.next(2) else None,
                            generator.next(len(jitter_frames)) if jitter_frames and generator.next(2) else None))
    return out


class ModelRig:
    """a first-person model under a graph: each model node's graph node and
    default inverse, and its parts' vertices skinned in a pose"""

    def __init__(self, rig: Rig, model_nodes: list):
        self.rig = rig
        self.nodes = []
        for name, default_inverse in model_nodes:
            self.nodes.append((rig.by_name.get(name), default_inverse))

    def node_matrices(self, graph_matrices: list) -> list:
        """each model node's matrix (a graph node's times its default inverse); None where the graph has no
        such node"""
        return [None if index is None else fp_pose.multiply(graph_matrices[index], default_inverse)
                for index, default_inverse in self.nodes]


def skinned(matrices: list, skin: tuple, p: tuple):
    """a vertex in the camera's frame: its two nodes' matrices, blended by the weight"""
    node0, node1, weight = skin
    if node0 >= len(matrices) or matrices[node0] is None:
        return None
    a = fp_pose.transform(matrices[node0], p)
    if node0 == node1 or weight == 255:
        return a
    if node1 >= len(matrices) or matrices[node1] is None:
        return None
    m1 = matrices[node1]
    b = fp_pose.transform(m1, p)
    w = weight / 255.0
    return (a[0] * w + b[0] * (1.0 - w), a[1] * w + b[1] * (1.0 - w), a[2] * w + b[2] * (1.0 - w))


def triangle_dark(a: tuple, b: tuple, c: tuple) -> bool:
    """with corners in the camera's frame, wound as drawn: it faces away
    from the eye by the margin (the runtime's test: a . (b x c) below zero
    under the counter-clockwise cull) or lies wholly beyond one view plane"""
    # outside: all three beyond one plane (x forward; y left; z up)
    if (a[0] < -VIEW_MARGIN and b[0] < -VIEW_MARGIN and c[0] < -VIEW_MARGIN) or \
            (a[1] - VIEW_HALF_TANGENT_X * a[0] > VIEW_MARGIN and b[1] - VIEW_HALF_TANGENT_X * b[0] > VIEW_MARGIN and
             c[1] - VIEW_HALF_TANGENT_X * c[0] > VIEW_MARGIN) or \
            (-a[1] - VIEW_HALF_TANGENT_X * a[0] > VIEW_MARGIN and -b[1] - VIEW_HALF_TANGENT_X * b[0] > VIEW_MARGIN and
             -c[1] - VIEW_HALF_TANGENT_X * c[0] > VIEW_MARGIN) or \
            (a[2] - VIEW_HALF_TANGENT_Z * a[0] > VIEW_MARGIN and b[2] - VIEW_HALF_TANGENT_Z * b[0] > VIEW_MARGIN and
             c[2] - VIEW_HALF_TANGENT_Z * c[0] > VIEW_MARGIN) or \
            (-a[2] - VIEW_HALF_TANGENT_Z * a[0] > VIEW_MARGIN and -b[2] - VIEW_HALF_TANGENT_Z * b[0] > VIEW_MARGIN and
             -c[2] - VIEW_HALF_TANGENT_Z * c[0] > VIEW_MARGIN):
        return True
    ux, uy, uz = b[0] - a[0], b[1] - a[1], b[2] - a[2]
    vx, vy, vz = c[0] - a[0], c[1] - a[1], c[2] - a[2]
    nx, ny, nz = uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx
    triple = nx * a[0] + ny * a[1] + nz * a[2]
    if triple >= 0.0:
        return False
    return triple * triple > AWAY_COSINE * AWAY_COSINE * (nx * nx + ny * ny + nz * nz) * (
        a[0] * a[0] + a[1] * a[1] + a[2] * a[2])


# ---------- the proof: a meshlet dark in every pose

# the view's planes as (a, b, c): a point (x, y, z) in the camera's frame is beyond one when a x + b y + c z exceeds
# the margin. The near plane is the eye's own (x < 0); the others are the widest view's (the window's, which every
# split-screen view crops: the vertical field of view is fixed by the unit and the horizontal widens with a view's
# aspect, a crop of the window's)
def planes() -> list:
    return [(-1.0, 0.0, 0.0), (-VIEW_HALF_TANGENT_X, 1.0, 0.0), (-VIEW_HALF_TANGENT_X, -1.0, 0.0),
            (-VIEW_HALF_TANGENT_Z, 0.0, 1.0), (-VIEW_HALF_TANGENT_Z, 0.0, -1.0)]


class Part:
    """one model part's (block's) meshlets, ready for the proof: each
    meshlet's triangles (the source's vertex indices, wound as drawn) and,
    for each node its vertices follow, the corners of the box of those
    vertices in the node's space (a blended vertex is in both nodes' boxes:
    its position is a blend of the two, so beyond a plane if each of the two
    is)"""

    def __init__(self, source, meshlets, meshlet_triangles):
        self.source = source
        self.meshlets = meshlets
        self.triangles = [meshlet_triangles(m) for m in meshlets]
        self.boxes = []
        for meshlet in meshlets:
            lows, highs = {}, {}
            for x in meshlet.vertices:
                n0, n1, weight = source.skins[x]
                p = source.positions[x]
                for node in ((n0,) if n0 == n1 or weight == 255 else (n0, n1)):
                    low = lows.setdefault(node, list(p))
                    high = highs.setdefault(node, list(p))
                    for k in range(3):
                        low[k] = min(low[k], p[k])
                        high[k] = max(high[k], p[k])
            self.boxes.append({node: [(lows[node][0] if i & 1 == 0 else highs[node][0],
                                       lows[node][1] if i & 2 == 0 else highs[node][1],
                                       lows[node][2] if i & 4 == 0 else highs[node][2]) for i in range(8)]
                               for node in lows})

    def beyond_a_plane(self, mi: int, matrices: list, view_planes: list) -> bool:
        """every vertex of the meshlet beyond one view plane in this pose"""
        corners = []
        for node, box in self.boxes[mi].items():
            if node >= len(matrices) or matrices[node] is None:
                return False
            m = matrices[node]
            corners += [fp_pose.transform(m, c) for c in box]
        for a, b, c in view_planes:
            for x, y, z in corners:
                if a * x + b * y + c * z <= VIEW_MARGIN:
                    break
            else:
                return True
        return False

    def all_triangles_dark(self, mi: int, matrices: list) -> bool:
        """the exact test: each triangle faces away or lies beyond a plane in this pose"""
        source, cache = self.source, {}
        for t in self.triangles[mi]:
            points = []
            for x in t:
                p = cache.get(x)
                if p is None:
                    p = skinned(matrices, source.skins[x], source.positions[x])
                    cache[x] = p if p is not None else False
                if not p:
                    return False
                points.append(p)
            if not triangle_dark(*points):
                return False
        return True


def part_dark_mask(part: Part, poses: list) -> int:
    """the bit of each meshlet of the part that is dark in every pose (poses:
    each a list of model-node matrices)"""
    view_planes = planes()
    alive = list(range(len(part.meshlets)))
    for matrices in poses:
        if not alive:
            break
        alive = [mi for mi in alive
                 if part.beyond_a_plane(mi, matrices, view_planes) or part.all_triangles_dark(mi, matrices)]
    return sum(1 << mi for mi in alive)


class Marker:
    """a map's first-person models' marks: for each model part, a mask of its
    dark meshlets for each (animation graph tag index, state animation)"""

    def __init__(self, xmap):
        self.xmap = xmap
        self.models = {model.name: model for model in xmap.tags_of("mode")}
        self.arms = {model.name for model in self.models.values()
                     if fp_pose.FIRST_PERSON.search(model.name) and model.name.startswith("characters\\")}
        self.rigs = []                  # (weapon's first-person model's name, the Rig of its graph)
        for weapon in xmap.tags_of("weap"):
            model = fp_pose.reference(xmap, weapon.offset + fp_pose.WEAPON_FIRST_PERSON_MODEL)
            graph = fp_pose.reference(xmap, weapon.offset + fp_pose.WEAPON_FIRST_PERSON_ANIMATIONS)
            if model is None or graph is None or model.offset < 0 or graph.offset < 0:
                continue
            self.rigs.append((model.name, Rig(xmap, graph)))
        self._poses = {}                # (graph tag, animation, model name) -> each pose's model-node matrices
        self.stats = {"parts": 0, "marked_parts": 0, "marked_meshlets": 0, "rows": 0}

    def graph_key(self, rig: Rig) -> int:
        return rig.graph.datum & 0xFFFF

    def states(self, rig: Rig) -> list:
        """the animations the first person can play as its state: those the weapon's block names for a slot
        that is a state (not the moving, overlay, jitter and ammunition animations, laid over a state)"""
        named = {index for slot, index in rig.slots.items() if slot not in OVERLAY_SLOTS}
        return [index for index, animation in sorted(rig.animations.items())
                if index in named and animation.type == BASE and rig.usable(animation)]

    def poses_of(self, rig: Rig, animation: int, model_name: str) -> list:
        key = (self.graph_key(rig), animation, model_name)
        if key not in self._poses:
            model_rig = ModelRig(rig, fp_pose.model_nodes(self.xmap, self.models[model_name]))
            self._poses[key] = [model_rig.node_matrices(rig.matrices(o)) for o in pose_orientations(rig, animation)]
        return self._poses[key]

    def marks(self, model_name: str, part: Part) -> dict:
        """{(graph tag index, animation index): mask}, only the nonzero"""
        out = {}
        self.stats["parts"] += 1
        rigs = [rig for weapon_model, rig in self.rigs if model_name == weapon_model or model_name in self.arms]
        # (phase BLD: carried, keyed to the part's vertices and meshlets and each rig's animations; results.py)
        source = part.source
        k = results.key("fp_dark", CODE, model_name, [list(p) for p in source.positions], [list(s) for s in source.skins],
                        [[list(t) for t in triangles] for triangles in part.triangles],
                        fp_pose.model_nodes(self.xmap, self.models[model_name]),
                        [[rig.graph.name, rig.fingerprint(), self.states(rig)] for rig in rigs])
        found = results.get("fp_dark", k)
        if found is not None:
            by_name = {rig.graph.name: self.graph_key(rig) for rig in rigs}
            for graph_name, animation, mask in found:
                out[(by_name[graph_name], animation)] = mask
        else:
            for rig in rigs:
                for animation in self.states(rig):
                    mask = part_dark_mask(part, self.poses_of(rig, animation, model_name))
                    if mask:
                        out[(self.graph_key(rig), animation)] = mask
            names = {self.graph_key(rig): rig.graph.name for rig in rigs}
            results.put("fp_dark", k, [[names[g], a, m] for (g, a), m in sorted(out.items())])
        if out:
            self.stats["marked_parts"] += 1
            union = 0
            for mask in out.values():
                union |= mask
            self.stats["marked_meshlets"] += bin(union).count("1")
            self.stats["rows"] += len(out)
        return out


    def rig_of(self, graph_key: int):
        for _, rig in self.rigs:
            if self.graph_key(rig) == graph_key:
                return rig
        return None

    def verify(self, model_name: str, decoded: list, table: dict, meshlet_triangles) -> list:
        """problems found in a decoded block's table: a mask bit past the
        meshlets, a graph or animation the map does not have, and a marked
        meshlet that draws something in a pose, tested exactly (no box
        shortcut) on the block's own quantised positions"""
        problems = []
        positions, skins, meshlets = [], [], []
        for d in decoded:
            base = len(positions)
            positions += d.positions
            skins += [tuple(s) for s in d.skins]
            meshlets.append(types.SimpleNamespace(vertices=list(range(base, base + len(d.positions))),
                                                  strips=d.strips))
        part = Part(types.SimpleNamespace(positions=positions, skins=skins), meshlets, meshlet_triangles)
        for (graph, animation), mask in table.items():
            rig = self.rig_of(graph)
            if rig is None or animation not in rig.animations:
                problems.append(f"a mark names graph {graph} animation {animation}, which the map lacks")
                continue
            if mask >> len(meshlets):
                problems.append("a mark names a meshlet the block lacks")
            poses = self.poses_of(rig, animation, model_name)
            for mi in range(len(meshlets)):
                if mask >> mi & 1 and not all(part.all_triangles_dark(mi, matrices) for matrices in poses):
                    problems.append(f"meshlet {mi} marked for graph {graph} animation {animation} draws in a pose")
                    break
        return problems


# ---------- the table in a GEOM block (FORMAT.md, "Dark")

# what the tables written so far hold (the trim reports it)
TOTALS = {"tables": 0, "bytes": 0}


def encode_table(marks: dict, meshlet_count: int) -> bytes:
    """u8 rows, u8 mask bytes, u16 0; each graph's row: u16 graph tag index, u8 first animation, u8 count, count
    masks, padded to 4"""
    width = 1 if meshlet_count <= 8 else 2 if meshlet_count <= 16 else 4
    if meshlet_count > 32:
        return b""
    TOTALS["tables"] += 1
    by_graph = {}
    for (graph, animation), mask in marks.items():
        by_graph.setdefault(graph, {})[animation] = mask
    out = bytearray([len(by_graph), width, 0, 0])
    for graph in sorted(by_graph):
        row = by_graph[graph]
        first, last = min(row), max(row)
        out += struct.pack("<HBB", graph, first, last - first + 1)
        for animation in range(first, last + 1):
            out += row.get(animation, 0).to_bytes(width, "little")
        out += bytes(-len(out) % 4)
    TOTALS["bytes"] += len(out)
    return bytes(out)


def decode_table(table: bytes) -> dict:
    """{(graph, animation): mask}, the runtime's reading"""
    rows, width = table[0], table[1]
    out, at = {}, 4
    for _ in range(rows):
        graph, first, count = struct.unpack_from("<HBB", table, at)
        for k in range(count):
            mask = int.from_bytes(table[at + 4 + k * width:at + 4 + (k + 1) * width], "little")
            if mask:
                out[(graph, first + k)] = mask
        at += (4 + count * width + 3) & ~3
    return out

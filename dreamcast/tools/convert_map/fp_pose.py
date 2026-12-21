"""Where the eye usually is in each first-person model node's space, from
the weapons' first-person animations (phase N61, F1: the converter's
facing meshlets, geometry.py).

The game poses the first person as the camera's frame times its animation
graph's nodes (first_person_weapons.c: animation_graph_node_matrices_from_
orientations with the camera's position, forward and up), each model node
taking its graph node's matrix by name (model_remap_node_matrices_to_match_
animation_graph), and skins a vertex by that matrix times the node's
default inverse (models.c's relative node matrices). So the eye, the
camera's origin, is in a model node's space at the inverse of that product
applied to the origin, whatever the camera does: only the animation moves
it. This reads every frame of the graph's base animations the way
model_animations.c composes them (each node's orientation from the frame,
or from the animation's default data where its flags don't set it; the
root under the camera's frame, every other node under its parent) and
averages, node by node, the eye over the frames of the poses a player
mostly sees: idle, posing and firing.

A weapon's first-person model is posed by its own graph; the arms
(characters\\cyborg\\fp\\fp) by every weapon's, so an arms node has an eye
a weapon. The runtime's test is exact whatever these say: they only choose
which meshlets are worth testing, and how the triangles are grouped.
"""

import re
import struct

from . import xbox_animations

FIRST_PERSON = re.compile(r"(^|\\)fp\\")
# struct weapon_definition's interface: the first-person model and animations
WEAPON_FIRST_PERSON_MODEL, WEAPON_FIRST_PERSON_ANIMATIONS = 1116, 1132
# struct animation_graph's nodes, struct animation_graph_node
GRAPH_NODES, GRAPH_NODE_SIZE = 104, 64
# struct model's nodes, struct model_node (its runtime default inverse, which the map keeps)
MODEL_NODES, MODEL_NODE_SIZE, MODEL_NODE_DEFAULT_INVERSE = 184, 156, 104
BASE_ANIMATION = 0
TYPICAL = re.compile(r"(idle|posing|fir(e|ing))")
IDENTITY = (1.0, (1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0), (0.0, 0.0, 0.0))


# ---------- Halo's matrix4x3: (scale, forward, left, up, position), p -> s (f px + l py + u pz) + position

def matrix_from_orientation(q: tuple, translation: tuple, scale: float) -> tuple:
    """matrix4x3_from_orientation (matrix4x3_rotation_from_quaternion's
    arithmetic)"""
    i, j, k, w = q
    n = i * i + j * j + k * k + w * w
    s = 2.0 / n if n else 0.0
    x, y, z = s * i, s * j, s * k
    wx, wy, wz = w * x, w * y, w * z
    xx, xy, xz = i * x, i * y, i * z
    yy, yz, zz = j * y, j * z, k * z
    return (scale, (1.0 - (yy + zz), xy - wz, xz + wy), (xy + wz, 1.0 - (xx + zz), yz - wx),
            (xz - wy, yz + wx, 1.0 - (xx + yy)), tuple(translation))


def rotate(m: tuple, v: tuple) -> tuple:
    _, f, l, u, _ = m
    return tuple(f[c] * v[0] + l[c] * v[1] + u[c] * v[2] for c in range(3))


def transform(m: tuple, p: tuple) -> tuple:
    r = rotate(m, p)
    return tuple(m[0] * r[c] + m[4][c] for c in range(3))


def multiply(a: tuple, b: tuple) -> tuple:
    """matrix4x3_multiply(a, b)"""
    return (a[0] * b[0], rotate(a, b[1]), rotate(a, b[2]), rotate(a, b[3]), transform(a, b[4]))


def inverse_transform(m: tuple, p: tuple) -> tuple:
    """the point m takes to p (Cramer's rule: m's axes need not be
    orthonormal)"""
    s, f, l, u, t = m
    d = [(p[c] - t[c]) / s for c in range(3)]

    def det(a, b, c):
        return (a[0] * (b[1] * c[2] - b[2] * c[1]) - b[0] * (a[1] * c[2] - a[2] * c[1]) +
                c[0] * (a[1] * b[2] - a[2] * b[1]))
    whole = det(f, l, u)
    return (det(d, l, u) / whole, det(f, d, u) / whole, det(f, l, d) / whole)


# ---------- the map's graphs, models and animations

def reference(xmap, offset: int):
    datum = struct.unpack_from("<I", xmap.data, offset + 12)[0]
    return None if datum == 0xFFFFFFFF else xmap.tags[datum & 0xFFFF]


def graph_nodes(xmap, graph) -> list:
    """(name, next sibling, first child, parent) a node"""
    out = []
    for at in xmap.block(graph.offset + GRAPH_NODES, GRAPH_NODE_SIZE):
        name = xmap.data[at:at + 32].split(b"\0")[0].decode("latin-1")
        out.append((name, *struct.unpack_from("<3h", xmap.data, at + 32)))
    return out


def model_nodes(xmap, model) -> list:
    """(name, default inverse matrix) a node"""
    out = []
    for at in xmap.block(model.offset + MODEL_NODES, MODEL_NODE_SIZE):
        name = xmap.data[at:at + 32].split(b"\0")[0].decode("latin-1")
        v = struct.unpack_from("<13f", xmap.data, at + MODEL_NODE_DEFAULT_INVERSE)
        out.append((name, (v[0], v[1:4], v[4:7], v[7:10], v[10:13])))
    return out


def default_channels(xmap, animation) -> dict:
    """the channels an animation's flags don't set, from its default data:
    node by node, rotation, translation and scale, each where unset"""
    values, at = {}, animation.default_offset
    if at < 0:
        return values
    for node in range(animation.node_count):
        for kind, flags, fmt in ((xbox_animations.ROTATION, animation.rotation_flags, "<4h"),
                                 (xbox_animations.TRANSLATION, animation.translation_flags, "<3f"),
                                 (xbox_animations.SCALE, animation.scale_flags, "<f")):
            if not flags >> node & 1:
                values[(kind, node)] = struct.unpack_from(fmt, xmap.data, at)
                at += struct.calcsize(fmt)
    return values


def pose(nodes: list, animation, frame: list, defaults: dict) -> list:
    """each graph node's matrix, the camera's frame the identity (model_
    animations.c's breadth-first order: a node's siblings, then its
    children)"""
    values = dict(defaults)
    values.update(zip(animation.channels, frame))
    count = len(nodes)
    matrices = [None] * count
    queue, read = [0], 0
    while read < len(queue):
        index = queue[read]
        read += 1
        _, sibling, child, parent = nodes[index]
        q = values.get((xbox_animations.ROTATION, index), (0, 0, 0, 32767))
        local = matrix_from_orientation(tuple(c / 32767.0 for c in q),
                                        values.get((xbox_animations.TRANSLATION, index), (0.0, 0.0, 0.0)),
                                        values.get((xbox_animations.SCALE, index), (1.0,))[0])
        above = IDENTITY if not index or not 0 <= parent < count or matrices[parent] is None else matrices[parent]
        matrices[index] = multiply(above, local)
        for following in (sibling, child):
            if 0 <= following < count and len(queue) < 256:
                queue.append(following)
    return matrices


def typical_eyes(xmap) -> dict:
    """{first-person model's name: {node: [eye, ...]}}: a node's eye in the
    model's space, averaged over its graph's idle, posing and firing frames
    (all its base animations' where it has none of those), one a graph that
    poses it"""
    by_graph = {}
    for animation in xbox_animations.animations_of(xmap):
        if animation.type == BASE_ANIMATION and not animation.compressed and animation.data_offset >= 0 and \
                animation.frame_count > 0:
            by_graph.setdefault(animation.tag_name, []).append(animation)
    arms = [model for model in xmap.tags_of("mode")
            if FIRST_PERSON.search(model.name) and model.name.startswith("characters\\")]
    out = {}
    for weapon in xmap.tags_of("weap"):
        model = reference(xmap, weapon.offset + WEAPON_FIRST_PERSON_MODEL)
        graph = reference(xmap, weapon.offset + WEAPON_FIRST_PERSON_ANIMATIONS)
        if model is None or graph is None or model.offset < 0 or graph.offset < 0:
            continue
        nodes = graph_nodes(xmap, graph)
        by_name = {name: index for index, (name, *_) in enumerate(nodes)}
        animations = by_graph.get(graph.name, [])
        typical = [a for a in animations if TYPICAL.search(a.name)] or animations
        poses = []
        for animation in typical:
            defaults = default_channels(xmap, animation)
            poses += [pose(nodes, animation, frame, defaults) for frame in xbox_animations.read_frames(xmap, animation)]
        if not poses:
            continue
        for posed in [model] + arms:
            eyes = out.setdefault(posed.name, {})
            for node, (name, default_inverse) in enumerate(model_nodes(xmap, posed)):
                index = by_name.get(name)
                if index is None:
                    continue
                points = [inverse_transform(multiply(matrices[index], default_inverse), (0.0, 0.0, 0.0))
                          for matrices in poses]
                eyes.setdefault(node, []).append(tuple(sum(p[c] for p in points) / len(points) for c in range(3)))
    return out

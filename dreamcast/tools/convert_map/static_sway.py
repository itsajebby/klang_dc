"""Swaying scenery made static (phase AS, an internal note; --trim-static-sway; cut tier 2,
the user's call of 2026-11-18: "Make trees static, keep CTF beacons for now").

A scenery definition qualifies by what it is (a rule, not a name): its look reads the game's time only through the
animation scenery_new starts by itself (an animation graph with animations: the object animates automatically, its
frame the object's index plus the game's time), that is

- the definition's animation graph has animations and nothing else (no unit seats, weapon, vehicle, device, damage
  or first-person animations, no sounds);
- it has no function (nothing else reads the time), no attachment, no widget and no physics model;
- every animation of the graph is an uncompressed base animation of the model's own nodes whose first frame is the
  model's default pose (the pose a model without a graph is drawn in: a lean at the first frame would be another tree).

Done before the walk, to every such definition (stage()):

1. its animation graph reference is made NONE: scenery_new starts no animation, the object does not animate
   automatically, N39's resting skip (dc_resting.c) takes it, and still_nodes_eligible takes its node matrices.
   (Phase AS, the converter half of lever AS.)
2. where nothing else uses its model's nodes, the model is one node (lever AS+): its nodes block one element (the
   root) and every vertex of every part of the model, at every level, on node 0. The vertices are in the model's
   default pose already (a node's matrix is the identity there), so no vertex moves; the rest pose is the model's
   default pose. The model qualifies for the bake when
   - no marker is on it (the model's and its permutations');
   - its collision model (if any) has no collision geometry on a node past the first, and no pathfinding sphere on
     one: the collision model's nodes ARE the model's, and a collision BSP on node 1 (the upper trunk of Sidewinder's
     snow pine, Beaver Creek's pine and tall plant) would be lost: that is a change of what collides, not a look;
   - every object definition that draws the model is one of the sceneries above (or a scenery without a graph).
   A tree that fails the bake still has its animation dropped (1).

The pose a tree is drawn in is the model's default; the animation moved the needles by a pixel or two (G2's sheet,
an internal picture folder).
"""

import math
import struct

from .xbox_animations import ANIMATION_SIZE

# struct object_definition (the scenery's own fields follow it)
OBJECT_MODEL = 0x28                   # tag reference: group, name, name length, datum
OBJECT_GRAPH = 0x38
OBJECT_COLLISION = 0x70
OBJECT_PHYSICS = 0x80
OBJECT_ATTACHMENTS, OBJECT_WIDGETS, OBJECT_FUNCTIONS = 0x140, 0x14C, 0x158
# struct animation_graph
GRAPH_OVERLAYS = 0x00
GRAPH_OTHER_BLOCKS = (0x0C, 0x18, 0x24, 0x30, 0x3C, 0x48, 0x54)
GRAPH_ANIMATIONS = 0x74
# struct animation
ANIMATION_NODE_COUNT = 0x2C
ANIMATION_TYPE_FRAMES = 0x20         # type, frame count, frame size (shorts)
ANIMATION_FLAGS = 0x3A
ANIMATION_DEFAULT_DATA, ANIMATION_DATA = 0x8C, 0xA0
# struct model
MODEL_MARKERS, MODEL_NODES = 0xAC, 0xB8
NODE_SIZE = 0x9C
NODE_TRANSLATION, NODE_ROTATION = 0x28, 0x34
# struct collision_model: its pathfinding spheres and nodes
COLLISION_SPHERES, COLLISION_NODES = 0x280, 0x28C
SPHERE_SIZE = 0x20
COLLISION_NODE_SIZE, COLLISION_NODE_BSPS = 0x40, 0x34
MODEL_GEOMETRIES = 0xD0
VERTEX_NODES = 28            # a model vertex's two node bytes (3 x the node), after the texture coordinates
REGION_SIZE, REGION_PERMUTATIONS, PERMUTATION_SIZE, PERMUTATION_MARKERS = 0x4C, 0x40, 0x58, 0x4C
OBJECT_GROUPS = ("obje", "bipd", "vehi", "weap", "eqip", "garb", "proj", "scen", "mach", "ctrl", "lifi", "ssce", "devi")

POSE_ROTATION_DOT = 0.9995
POSE_TRANSLATION = 0.002


def _count(data, at):
    return struct.unpack_from("<i", data, at)[0]


def _datum(data, at):
    return struct.unpack_from("<I", data, at + 12)[0]


def _tag(xmap, datum):
    index = datum & 0xFFFF
    if datum == 0xFFFFFFFF or index >= len(xmap.tags) or xmap.tags[index].offset < 0:
        return None
    return xmap.tags[index]


def _first_frame_pose(xmap, animation):
    """[(rotation (i, j, k, w), translation, scale)] of the animation's first frame, each node's, or None where it
    is compressed or its data is not there"""
    data = xmap.data
    flags = struct.unpack_from("<H", data, animation + ANIMATION_FLAGS)[0]
    nodes = struct.unpack_from("<h", data, animation + ANIMATION_NODE_COUNT)[0]
    kind, frames, frame_size = struct.unpack_from("<3h", data, animation + ANIMATION_TYPE_FRAMES)
    if flags & 1 or frames <= 0 or kind != 0 or nodes <= 0 or nodes > 64:
        return None
    default_size, default_address = struct.unpack_from("<i8xI", data, animation + ANIMATION_DEFAULT_DATA)
    data_size, data_address = struct.unpack_from("<i8xI", data, animation + ANIMATION_DATA)
    if not (xmap.contains(default_address) and xmap.contains(data_address)) or data_size < frame_size:
        return None
    translation = struct.unpack_from("<Q", data, animation + 0x5C)[0]
    rotation = struct.unpack_from("<Q", data, animation + 0x6C)[0]
    scale = struct.unpack_from("<Q", data, animation + 0x7C)[0]
    frame, default = xmap.offset(data_address), xmap.offset(default_address)
    pose = []
    for node in range(nodes):
        if rotation >> node & 1:
            value, frame = struct.unpack_from("<4h", data, frame), frame + 8
        else:
            value, default = struct.unpack_from("<4h", data, default), default + 8
        rot = tuple(v / 32767.0 for v in value)
        if translation >> node & 1:
            trans, frame = struct.unpack_from("<3f", data, frame), frame + 12
        else:
            trans, default = struct.unpack_from("<3f", data, default), default + 12
        if scale >> node & 1:
            size, frame = struct.unpack_from("<f", data, frame)[0], frame + 4
        else:
            size, default = struct.unpack_from("<f", data, default)[0], default + 4
        pose.append((rot, trans, size))
    return pose


def _pose_differs(xmap, model, pose):
    """why the first frame's pose is not the model's default pose, or ''"""
    data = xmap.data
    nodes = xmap.block(model + MODEL_NODES, NODE_SIZE)
    if len(nodes) != len(pose):
        return "its animation moves another number of nodes than the model has"
    for index, (node, (rot, trans, size)) in enumerate(zip(nodes, pose)):
        default_rot = struct.unpack_from("<4f", data, node + NODE_ROTATION)
        default_trans = struct.unpack_from("<3f", data, node + NODE_TRANSLATION)
        norm = math.sqrt(sum(v * v for v in rot)) or 1.0
        dot = abs(sum(a * b for a, b in zip(rot, default_rot)) / norm)
        if dot < POSE_ROTATION_DOT:
            return f"its first frame turns node {index} off the model's default"
        if any(abs(a - b) > POSE_TRANSLATION for a, b in zip(trans, default_trans)):
            return f"its first frame moves node {index} off the model's default"
        if abs(size - 1.0) > 0.001:
            return f"its first frame scales node {index}"
    return ""


def _why_not(xmap, scenery):
    """(why this scenery definition does not sway, or '' if it does; its graph; its model)"""
    data = xmap.data
    graph = _tag(xmap, _datum(data, scenery.offset + OBJECT_GRAPH))
    model = _tag(xmap, _datum(data, scenery.offset + OBJECT_MODEL))
    if graph is None or model is None:
        return "no graph or no model", None, None
    if any(_count(data, graph.offset + at) for at in GRAPH_OTHER_BLOCKS):
        return "its graph has more than animations", None, None
    if any(_count(data, scenery.offset + at) for at in (OBJECT_FUNCTIONS, OBJECT_ATTACHMENTS, OBJECT_WIDGETS)):
        return "it has a function, an attachment or a widget", None, None
    if _datum(data, scenery.offset + OBJECT_PHYSICS) != 0xFFFFFFFF:
        return "it has a physics model", None, None
    animations = xmap.block(graph.offset + GRAPH_ANIMATIONS, ANIMATION_SIZE)
    if not animations:
        return "its graph has no animation (scenery_new starts none)", None, None
    for animation in animations:
        pose = _first_frame_pose(xmap, animation)
        if pose is None:
            return "an animation is not an uncompressed base animation", None, None
        why = _pose_differs(xmap, model.offset, pose)
        if why:
            return why, None, None
    return "", graph, model


def _why_not_one_node(xmap, scenery, model):
    """why this swaying scenery's model must keep its nodes, or ''"""
    data = xmap.data
    if _count(data, model.offset + MODEL_MARKERS) > 0:
        return "its model has markers"
    for region in xmap.block(model.offset + 0xC4, REGION_SIZE):
        for permutation in xmap.block(region + REGION_PERMUTATIONS, PERMUTATION_SIZE):
            if _count(data, permutation + PERMUTATION_MARKERS) > 0:
                return "its model has markers"
    collision = _tag(xmap, _datum(data, scenery.offset + OBJECT_COLLISION))
    if collision is not None:
        for index, node in enumerate(xmap.block(collision.offset + COLLISION_NODES, COLLISION_NODE_SIZE)):
            if index and _count(data, node + COLLISION_NODE_BSPS) > 0:
                return f"its collision model has geometry on node {index} (what collides would change)"
        for sphere in xmap.block(collision.offset + COLLISION_SPHERES, SPHERE_SIZE):
            if struct.unpack_from("<h", data, sphere)[0] > 0:
                return "a pathfinding sphere is on another node"
    return ""


def plan(xmap) -> dict:
    """{"sceneries": [(tag, graph, model)] (their graph reference made NONE), "one_node": {model file offset: (model
    tag, node count)} (their nodes made one), "refused": [(tag name, why)], "kept_nodes": [(model name, why)]}"""
    data = xmap.data
    found, refused = [], []
    for scenery in xmap.tags_of("scen"):
        if _tag(xmap, _datum(data, scenery.offset + OBJECT_GRAPH)) is None:
            continue
        why, graph, model = _why_not(xmap, scenery)
        if why:
            refused.append((scenery.name, why))
        else:
            found.append((scenery, graph, model))
    # (a model every definition drawing it is one of those, or a scenery with no graph, and not one that keeps its
    # nodes for the collision model: the models of the definitions that stay)
    chosen = {scenery.index for scenery, _, _ in found}
    sharing = {}
    for group in OBJECT_GROUPS:
        for tag in xmap.tags_of(group):
            if tag.index in chosen:
                continue
            drawn = _tag(xmap, _datum(data, tag.offset + OBJECT_MODEL))
            if drawn is not None and not (group == "scen" and _tag(xmap, _datum(data, tag.offset + OBJECT_GRAPH)) is None):
                sharing[drawn.offset] = tag.name
    one_node, kept = {}, []
    for scenery, _, model in found:
        why = _why_not_one_node(xmap, scenery, model)
        if not why and model.offset in sharing:
            why = f"{sharing[model.offset]} draws it too"
        if why:
            kept.append((model.name, why))
            one_node.pop(model.offset, None)
            sharing[model.offset] = scenery.name       # (a model refused once is refused for every scenery drawing it)
        elif model.offset not in sharing:
            one_node[model.offset] = (model, _count(data, model.offset + MODEL_NODES))
    return {"sceneries": found, "one_node": {k: v for k, v in one_node.items() if v[1] > 1}, "refused": refused,
            "kept_nodes": sorted(set(kept))}


def stage(xmap, log=print):
    """(the map with the plan's changes made, the plan), or (xmap, None) where no scenery sways. Before the walk, like
    pine_far.stage: the tag data's own bytes"""
    from . import geometry
    from .xbox_map import XboxMap
    made = plan(xmap)
    if not made["sceneries"]:
        return xmap, None
    data = bytearray(xmap.data)
    for scenery, graph, _ in made["sceneries"]:
        # (a reference to no tag: the group stays, its name pointer, name length and datum are NONE's)
        struct.pack_into("<III", data, scenery.offset + OBJECT_GRAPH + 4, 0, 0, 0xFFFFFFFF)
    reader = geometry.Reader(xmap)
    from .plugins import trim
    vertices = 0
    for offset, (model, nodes) in made["one_node"].items():
        done = set()
        for geometry_at in xmap.block(offset + MODEL_GEOMETRIES, trim.GEOMETRY_SIZE):
            for part in xmap.block(geometry_at + trim.GEOMETRY_PARTS, trim.PART_SIZE):
                count = struct.unpack_from("<i", xmap.data, part + geometry.PART_VERTEX_BUFFER + geometry.BUFFER_COUNT)[0]
                at = reader.buffer_data(0, part + geometry.PART_VERTEX_BUFFER)
                if at in done or count <= 0:
                    continue
                done.add(at)
                for vertex in range(count):
                    data[at + vertex * 32 + VERTEX_NODES:at + vertex * 32 + VERTEX_NODES + 2] = b"\0\0"
                vertices += count
        struct.pack_into("<i", data, offset + MODEL_NODES, 1)
    for scenery, _, model in made["sceneries"]:
        one = model.offset in made["one_node"]
        log(f"trim: --trim-static-sway: {scenery.name}: animation dropped"
            + (f", model {model.name} {made['one_node'][model.offset][1]} nodes -> 1" if one else ""))
    for name, why in made["kept_nodes"]:
        log(f"trim: --trim-static-sway: {name} keeps its nodes: {why}")
    for name, why in made["refused"]:
        log(f"trim: --trim-static-sway: {name} stays animated: {why}")
    made["vertices"] = vertices
    return XboxMap(xmap.path, bytes(data)), made

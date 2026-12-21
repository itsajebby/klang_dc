#!/usr/bin/env python3
"""The meshes and poses fpr_pictures.py draws (phase FPR, step 4:
an internal note).

    python3 -I dreamcast/tools/fpr_scene.py XBOX_MAP OUT.json

Writes, from the unpacked Xbox map: the assault rifle's first-person model
as the Xbox draws it (its second geometry, "source"), as today's 3-4-view
mesh draws it ("eighth": tiers.FP_COARSE["15"], the trim's own simplifier)
and the arms at both, each part's positions, normals, texture coordinates,
node a vertex, triangles (outward, Blender's winding) and base map; and the
node matrices of the poses the sheet shows (fp_pose.py's, as the game poses
them, in the camera's frame): idle, firing, and two reload frames, where
the magazine is farthest out and where the operating handle (the bolt) is
farthest back. Base maps go beside OUT.json as PNG files. Standard library
only; game data stays under build/.

    python3 -I dreamcast/tools/fpr_scene.py XBOX_MAP OUT.json --all-poses

writes instead the rifle's node matrices at every frame of every
first-person animation ({animation: [[matrix or null a node] a frame]}),
for fpr_seen.py.
"""

import argparse
import json
import math
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import fp_pictures  # noqa: E402
from convert_map import fp_pose, geometry, xbox_animations  # noqa: E402
from convert_map.xbox_map import XboxMap  # noqa: E402


def model_parts(scene, model, size, out_dir, textures):
    out = []
    for positions, normals, uvs, skins, triangles, shader in scene.parts(model, size):
        texture = None
        if shader is not None and geometry.group_name(shader.group) == "soso":
            texture = shader.name.split("\\")[-1].replace(" ", "_") + ".png"
            if texture not in textures:
                tw, th, texels = scene.texture(shader)
                fp_pictures.png(out_dir / texture, tw, th, [((t >> 16) & 255, (t >> 8) & 255, t & 255) for t in texels])
                textures.add(texture)
        out.append({"positions": [list(p) for p in positions], "normals": [list(n) for n in normals],
                    "uvs": [list(u) for u in uvs], "nodes": [s[0] for s in skins],
                    # (the game's winding turned over: outward, as Blender's)
                    "triangles": [[a, c, b] for a, b, c in triangles],
                    "texture": texture, "shader": shader.name if shader else None})
    return out


def pose_at(scene, graph, model, name, fraction):
    animations = [a for a in scene.animations.get(graph.name, [])
                  if a.type == fp_pose.BASE_ANIMATION and not a.compressed and a.data_offset >= 0 and a.frame_count]
    chosen = next(a for a in animations if a.name.endswith(name))
    nodes = fp_pose.graph_nodes(scene.xmap, graph)
    by_name = {n: i for i, (n, *_) in enumerate(nodes)}
    frames = xbox_animations.read_frames(scene.xmap, chosen)
    frame = min(len(frames) - 1, int(fraction * len(frames)))
    matrices = fp_pose.pose(nodes, chosen, frames[frame], fp_pose.default_channels(scene.xmap, chosen))
    out = []
    for node_name, default_inverse in fp_pose.model_nodes(scene.xmap, model):
        index = by_name.get(node_name)
        m = fp_pose.multiply(matrices[index], default_inverse) if index is not None else None
        out.append(rows(m) if m else None)
    return out, frame, len(frames)


def rows(m):
    s, f, l, u, t = m
    return [[s * f[0], s * l[0], s * u[0], t[0]], [s * f[1], s * l[1], s * u[1], t[1]],
            [s * f[2], s * l[2], s * u[2], t[2]], [0.0, 0.0, 0.0, 1.0]]


def offset(a, b, point):
    """how far a pose moves a point of a node from another pose (units)"""
    pa = [sum(a[r][c] * point[c] for c in range(3)) + a[r][3] for r in range(3)]
    pb = [sum(b[r][c] * point[c] for c in range(3)) + b[r][3] for r in range(3)]
    return math.dist(pa, pb)


def all_poses(scene, graph, model):
    """{animation name: [[node matrix rows or None, ...] a frame]}"""
    xmap = scene.xmap
    nodes = fp_pose.graph_nodes(xmap, graph)
    by_name = {n: i for i, (n, *_) in enumerate(nodes)}
    out = {}
    for animation in scene.animations.get(graph.name, []):
        if animation.type != fp_pose.BASE_ANIMATION or animation.compressed or animation.data_offset < 0 \
                or not animation.frame_count:
            continue
        channels = fp_pose.default_channels(xmap, animation)
        frames = []
        for frame in xbox_animations.read_frames(xmap, animation):
            matrices = fp_pose.pose(nodes, animation, frame, channels)
            frames.append([rows(fp_pose.multiply(matrices[by_name[name]], inverse)) if name in by_name else None
                           for name, inverse in fp_pose.model_nodes(xmap, model)])
        out[animation.name] = frames
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("map", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--all-poses", action="store_true")
    options = parser.parse_args()
    xmap = XboxMap(options.map)
    scene = fp_pictures.Scene(xmap)
    _, weapon, rifle, graph = fp_pictures.first_person_weapons(xmap, ["assault rifle"])[0]
    if options.all_poses:
        poses = all_poses(scene, graph, rifle)
        options.out.write_text(json.dumps(poses))
        for name, frames in poses.items():
            print(name, len(frames), "frames")
        return
    arms = next(m for m in xmap.tags_of("mode") if fp_pose.FIRST_PERSON.search(m.name) and m.name.startswith("characters\\"))
    out_dir = options.out.parent
    textures = set()
    meshes = {}
    for key, model in (("rifle", rifle), ("arms", arms)):
        for size, label in (("today", "quarter"), ("15", "eighth")):
            meshes[f"{key} {label}"] = model_parts(scene, model, size, out_dir, textures)
    # (the Xbox's own: the quarter's source before the simplifier, as fp_blender.py exports it)
    source = json.loads((out_dir / "rifle-source.json").read_text())
    parts = []
    for part in source["parts"]:
        positions = [v[0:3] for v in part["vertices"]]
        parts.append({"positions": positions,
                      "normals": [list(geometry.normal_unpack(v[3] & 0xFFFFFFFF)) for v in part["vertices"]],
                      "uvs": [[(v[6] * 2 + 1) / 65535.0, (v[7] * 2 + 1) / 65535.0] for v in part["vertices"]],
                      "nodes": [v[8] // 3 for v in part["vertices"]],
                      "triangles": [[a, c, b] for a, b, c in part["triangles"]],
                      "texture": {"gun": "gun.png", "grip": "grip.png", "display": "display.png"}.get(
                          (part["shader"] or "").split("\\")[-1]), "shader": part["shader"]})
    meshes["rifle source"] = parts
    poses = {}
    for key, model in (("rifle", rifle), ("arms", arms)):
        poses[key] = {}
        poses[key]["idle"] = pose_at(scene, graph, model, "idle", 0.0)[0]
        poses[key]["firing"] = pose_at(scene, graph, model, "firing", 0.1)[0]
    # (the reload frames: the magazine farthest from its idle place, the operating handle farthest back)
    idle = poses["rifle"]["idle"]
    names = [n for n, _ in fp_pose.model_nodes(xmap, rifle)]
    mag, bolt = names.index("frame magazine"), names.index("frame ophandle")
    best = {"magazine": (0, 0.0), "bolt": (0, 0.0)}
    for k in range(1, 40):
        fraction = k / 40
        matrices, frame, count = pose_at(scene, graph, rifle, "reload-full", fraction)
        gun = matrices[0]
        # (each node's place relative to the gun: the magazine out of its well, the handle back along it)
        d_mag = offset(matrices[mag], gun, (-0.05, 0.0, 0.0)) - offset(idle[mag], idle[0], (-0.05, 0.0, 0.0))
        d_bolt = offset(matrices[bolt], gun, (0.012, 0.009, 0.059)) - offset(idle[bolt], idle[0], (0.012, 0.009, 0.059))
        # (the magazine on the screen: its centre within the view)
        centre = [sum(matrices[mag][r][c] * (-0.05, 0.0, 0.015)[c] for c in range(3)) + matrices[mag][r][3]
                  for r in range(3)]
        seen = centre[0] > 0.02 and abs(centre[1] / centre[0]) < fp_pictures.HALF_TANGENT * 0.9 and \
            abs(centre[2] / centre[0]) < fp_pictures.HALF_TANGENT * 0.7
        if seen and abs(d_mag) > best["magazine"][1]:
            best["magazine"] = (fraction, abs(d_mag))
        if abs(d_bolt) > best["bolt"][1]:
            best["bolt"] = (fraction, abs(d_bolt))
    for label in ("magazine", "bolt"):
        fraction = best[label][0]
        for key, model in (("rifle", rifle), ("arms", arms)):
            poses[key][f"reload ({label})"] = pose_at(scene, graph, model, "reload-full", fraction)[0]
        print(f"reload ({label}): fraction {fraction:.3f}, moved {best[label][1] * 1000:.1f} mm")
    options.out.write_text(json.dumps({"meshes": meshes, "poses": poses,
                                       "half_tangent": fp_pictures.HALF_TANGENT,
                                       "reload_fractions": {k: v[0] for k, v in best.items()}}))
    for name, parts in meshes.items():
        print(name, sum(len(p["triangles"]) for p in parts), "triangles", sum(len(p["positions"]) for p in parts),
              "vertices", len(parts), "parts")


if __name__ == "__main__":
    main()

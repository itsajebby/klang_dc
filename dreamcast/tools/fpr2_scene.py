#!/usr/bin/env python3
"""The meshes and poses the arms' redesign is drawn and checked with (phase
FPR2: an internal note).

    python3 -I dreamcast/tools/fpr2_scene.py XBOX_MAP OUT.json [--weapons "assault rifle,pistol"]

Writes, from the unpacked Xbox map:
- the arms' first-person model (characters\\cyborg\\fp\\fp) at four levels:
  the Xbox's own ("source"), today's 1-view mesh ("today": fp-triangles 0.45
  at 1%, the discs'), the 2-view mesh ("quarter": tiers.FP_QUARTER) and the
  3-4-view mesh ("eighth": tiers.FP_COARSE["15"]); each part's positions,
  normals, texture coordinates, its skin (node 0, node 1, node 0's weight
  0..1), triangles (outward, Blender's winding) and base map (a PNG beside
  OUT.json);
- each named weapon's first-person model at the same four levels;
- the node matrices (skinning matrices in the eye's frame, fp_pose.py's) of
  the arms and the weapon, under the weapon's own graph: the named poses
  (idle, firing, two reload frames) and every third frame of every state
  animation ("all").

fp_pictures.Scene draws the arms rigid (node 0); here the skin is whole, so
the joints bend as the game bends them. Standard library only; game data stays
under build/.
"""

import argparse
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import fp_pictures  # noqa: E402
import fpr_scene  # noqa: E402
from convert_map import geometry, mesh_simplify, tiers  # noqa: E402
from convert_map.xbox_map import XboxMap  # noqa: E402

ARMS = "characters\\cyborg\\fp\\fp"
TODAY = (0.45, 0.01)                        # the discs' --trim-fp-triangles 0.45 at --trim-fp-max-error 0.01
LEVELS = ("source", "today", "quarter", "eighth")
# (the sheet's poses: a label, the animations that may hold it (the weapons name them differently; the shotgun's
# reload is its reload-empty), the fraction)
NAMED = (("idle", (" idle",), 0.0), ("firing", (" firing", " fire-1"), 0.1),
         ("reload", (" reload-full", " reload-empty"), 0.35), ("reload late", (" reload-full", " reload-empty"), 0.65),
         ("melee", (" melee",), 0.4), ("grenade", (" throw-grenade",), 0.45),
         # (the plasma rifle's vents open: the gun at its closest to the eye)
         ("overheated", (" overheated",), 0.5),
         # (the plasma pistol held charged: the glow at its tip; phase FPR7)
         ("charged", (" overcharged",), 0.5))


def level_parts(scene, model, level, out_dir, textures):
    """fp_pictures.Scene.parts at a level, the skin whole"""
    out = []
    for positions, normals, uvs, skins, triangles, shader in parts_at(scene, model, level):
        texture = None
        if shader is not None and geometry.group_name(shader.group) == "soso":
            texture = shader.name.split("\\")[-1].replace(" ", "_") + ".png"
            if texture not in textures:
                tw, th, texels = scene.texture(shader)
                fp_pictures.png(out_dir / texture, tw, th, [((t >> 16) & 255, (t >> 8) & 255, t & 255) for t in texels])
                if decal_shader(scene, shader):
                    # (an alpha-blended decal (the rocket launcher's lettering): its shape is in the alpha, beside it)
                    fp_pictures.png(out_dir / texture.replace(".png", "_alpha.png"), tw, th,
                                    [((t >> 24) & 255,) * 3 for t in texels])
                textures.add(texture)
        out.append({"positions": [list(p) for p in positions], "normals": [list(n) for n in normals],
                    "uvs": [list(u) for u in uvs],
                    "skins": [[a, b, round(w / 255.0, 4)] for a, b, w in skins],
                    "nodes": [s[0] for s in skins],
                    "triangles": [[a, c, b] for a, b, c in triangles],
                    "texture": texture, "shader": shader.name if shader else None})
        if texture and decal_shader(scene, shader):
            out[-1]["decal"] = texture.replace(".png", "_alpha.png")
    return out


SHADER_MODEL_FLAGS = 0x28
SHADER_MODEL_ALPHA_BLENDED_DECAL = 0x8


def decal_shader(scene, shader):
    """a model shader drawn as an alpha-blended decal over the surface under it (its flag 3): the rocket launcher's
    lettering, white texels whose alpha holds the letters (FPR6)"""
    import struct
    return bool(struct.unpack_from("<H", scene.data, shader.offset + SHADER_MODEL_FLAGS)[0] &
                SHADER_MODEL_ALPHA_BLENDED_DECAL)


def parts_at(scene, model, level):
    """(positions, normals, uvs, skins, triangles, shader) a part at the level"""
    import struct
    from convert_map.plugins import trim
    data, reader = scene.data, scene.reader
    geometries = scene.xmap.block(model.offset + trim.MODEL_GEOMETRIES, trim.GEOMETRY_SIZE)
    permutations = [p for region in scene.xmap.block(model.offset + trim.MODEL_REGIONS, trim.REGION_SIZE)
                    for p in scene.xmap.block(region + trim.REGION_PERMUTATIONS, trim.PERMUTATION_SIZE)]
    drawn = sorted({struct.unpack_from("<5h", data, p + trim.PERMUTATION_GEOMETRY_INDICES)[1] for p in permutations})
    shaders = reader.block(0, model.offset + geometry.MODEL_SHADERS, geometry.SHADER_REFERENCE_SIZE)
    raw = []
    for index in drawn:
        for at in scene.xmap.block(geometries[index] + trim.GEOMETRY_PARTS, trim.PART_SIZE):
            source = reader.part(model, at, shaders, set())
            if source is None or source.reason:
                continue
            vertex_bytes = data[scene.base + source.data_offset:scene.base + source.data_offset +
                                source.vertex_count * 32]
            strip = list(struct.unpack_from(f"<{source.index_size // 2}H", data, scene.base + source.index_offset))
            shader_index = struct.unpack_from("<h", data, at + geometry.PART_SHADER_INDEX)[0]
            shader = reader.tag(struct.unpack_from("<I", data, shaders[shader_index] + 12)[0]) \
                if 0 <= shader_index < len(shaders) else None
            raw.append((at, vertex_bytes, source.vertex_count, strip, len(source.triangles), shader))
    locked = None
    settings = None
    if level in ("quarter", "eighth"):
        settings = tiers.FP_QUARTER if level == "quarter" else tiers.FP_COARSE["15"]
        if settings.get("weld"):
            locked = tiers.near_small_parts([(r[1], r[2], r[3]) for r in raw])
    out = []
    for at, vertex_bytes, vertex_count, strip, triangle_count, shader in raw:
        if level != "source" and triangle_count >= trim.FP_MINIMUM_TRIANGLES:
            if level == "today":
                done = mesh_simplify.simplify_part(vertex_bytes, vertex_count, strip, *TODAY)
                if done is not None:
                    vertex_bytes, vertex_count, strip, _ = done
            elif settings.get("weld"):
                vertex_bytes, vertex_count, strip, _ = tiers.coarse_part(vertex_bytes, vertex_count, strip,
                                                                         settings["ratio"], settings, locked)
            else:
                vertex_bytes, vertex_count, strip, _ = mesh_simplify.simplify_part(
                    vertex_bytes, vertex_count, strip, settings["ratio"], settings["error"])
        source = reader.part(model, at, shaders, set(), (vertex_bytes, vertex_count, strip))
        uvs = [((u * 2 + 1) / 65535.0, (v * 2 + 1) / 65535.0) for u, v in source.uvs]
        out.append((source.positions, source.normals, uvs, source.skins, source.triangles, shader))
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("map", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--weapons", default="assault rifle,pistol")
    parser.add_argument("--every", type=int, default=3, help="every Nth frame of each animation in 'all'")
    options = parser.parse_args()
    xmap = XboxMap(options.map)
    scene = fp_pictures.Scene(xmap)
    arms = next(m for m in xmap.tags_of("mode") if m.name == ARMS)
    out_dir = options.out.parent
    textures = set()
    out = {"half_tangent": fp_pictures.HALF_TANGENT, "arms": {}, "weapons": {}}
    for level in LEVELS:
        out["arms"][level] = level_parts(scene, arms, level, out_dir, textures)
        parts = out["arms"][level]
        print("arms", level, sum(len(p["triangles"]) for p in parts), "triangles",
              sum(len(p["positions"]) for p in parts), "vertices")
    from convert_map import fp_pose
    out["arms_nodes"] = [name for name, _ in fp_pose.model_nodes(xmap, arms)]
    for name in options.weapons.split(","):
        found = fp_pictures.first_person_weapons(xmap, [name])
        _, weapon, model, graph = next(f for f in found if f[1].name.split("\\")[-1] == name)
        entry = {"meshes": {}, "poses": {}, "all": {}}
        for level in LEVELS:
            entry["meshes"][level] = level_parts(scene, model, level, out_dir, textures)
        entry["nodes"] = [n for n, _ in fp_pose.model_nodes(xmap, model)]
        for key, which in (("weapon", model), ("arms", arms)):
            entry["poses"][key] = {}
            for label, animations, fraction in NAMED:
                for animation in animations:
                    try:
                        entry["poses"][key][label] = fpr_scene.pose_at(scene, graph, which, animation, fraction)[0]
                        break
                    except StopIteration:
                        continue
            poses = fpr_scene.all_poses(scene, graph, which)
            entry["all"][key] = {a: frames[::options.every] for a, frames in poses.items()}
        out["weapons"][name] = entry
        print(name, {lv: sum(len(p["triangles"]) for p in entry["meshes"][lv]) for lv in LEVELS},
              sum(len(f) for f in entry["all"]["arms"].values()), "poses")
    options.out.write_text(json.dumps(out))


if __name__ == "__main__":
    main()

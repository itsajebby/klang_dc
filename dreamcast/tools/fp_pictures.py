#!/usr/bin/env python3
"""The first person drawn offline at a 240-high view, for phase N61's
picture page (an internal note, step 2): each weapon
with the arms, posed by its first-person animation graph as the game poses
it (convert_map/fp_pose.py: the camera's frame times the graph's nodes
times each model node's default inverse), at today's quarter-view mesh and
at each coarser size (convert_map/tiers.py's FP_QUARTER and FP_COARSE, the
trim's own simplifiers), in three poses: idle, firing and reloading.

What it shows is the geometry exactly (the same triangles, positions and
pose as the console's), shaded simply: the base map at the vertices'
texture coordinates, times a light from above and behind the eye computed
at the vertices (Gouraud, as the console lights models), on a grey ground.
The console's passes (the detail and multipurpose maps, the reflection)
are not drawn. Rendered at 640x480 and averaged down to 320x240, about as
the PVR's edges look.

    python3 -I dreamcast/tools/fp_pictures.py MAP OUT_DIR [--weapons NAME ...]

Writes OUT_DIR/<weapon>-<pose>-<size>.png and OUT_DIR/sizes.json (each
size's triangles and vertices a weapon, with the arms'). Standard library
only.
"""

import argparse
import json
import math
import struct
import sys
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from convert_map import fp_bake, fp_pose, geometry, mesh_simplify, tiers, xbox_animations, xbox_bitmaps  # noqa: E402
from convert_map.fp_bake import seam_key  # noqa: E402
from convert_map.plugins import trim  # noqa: E402
from convert_map.xbox_map import XboxMap  # noqa: E402

WIDTH, HEIGHT, SUPER = 320, 240, 2
# the player's view: 70 degrees, its tangent times 0.85 (render_cameras.c's
# render_camera_get_adjusted_field_of_view_tangent), across a 4:3 view
HALF_TANGENT = math.tan(math.radians(35.0)) * 0.85
SHADER_MODEL_BASE_MAP = 164
SIZES = ("today", "15", "10", "350")
POSES = {"idle": (fp_pose.re.compile(r"idle$"), 0.0),
         "firing": (fp_pose.re.compile(r"fir(e-1|ing)$"), 0.1),
         "reloading": (fp_pose.re.compile(r"reload-(full|empty)$"), 0.6)}
LIGHT = (-0.45, 0.35, 0.82)             # toward the light, in the camera's frame (x forward, y left, z up)
# step 3's light sets (the camera's frame; colours 0-1): (ambient, [(toward the light, colour), ...]).
# "one" keeps the strongest and folds each other's colour, times half (its mean over the lit half of
# the normals toward the eye), into the ambient: the console's three light slots against one
LIGHT_SETS = {
    "flash": ((0.20, 0.20, 0.22), [((0.30, -0.20, 0.93), (1.00, 0.62, 0.28)),     # the muzzle flash, at the muzzle
                                   ((-0.45, 0.50, 0.74), (0.62, 0.60, 0.55)),     # the sun
                                   ((0.0, 0.0, 1.0), (0.16, 0.20, 0.28))]),       # the sky
    "corridor": ((0.07, 0.07, 0.08), [((-0.20, 0.90, 0.40), (0.30, 0.36, 0.46)),  # a cool panel beside
                                      ((0.60, -0.30, -0.74), (0.26, 0.16, 0.08)),  # a warm one below, ahead
                                      ((0.0, 0.0, 1.0), (0.10, 0.10, 0.12))]),
}


def light_set(name: str, one: bool) -> tuple:
    ambient, lights = LIGHT_SETS[name]
    lights = [(unit(d), c) for d, c in lights]
    if not one:
        return ambient, lights
    strongest = max(lights, key=lambda l: sum(l[1]))
    folded = tuple(ambient[k] + sum(0.5 * c[k] for d, c in lights if (d, c) != strongest) for k in range(3))
    return folded, [strongest]


# the bake (N61, the user's pick of 2026-11-02): convert_map/fp_bake.py's,
# drawn times its tint. Shades this close (of a mean of 1) are one, for the
# counts of vertices that differ only by their normal
MERGE_STEP = 0.04
TURN_ELEVATION = 20.0
# the pictures' light (the camera's frame): Blood Gulch's sun, step 3's dark corridor and muzzle flash, and
# a strong light the player turns past (from behind the eye round to ahead and right)
SCENES = {
    "sun": ((0.24, 0.26, 0.31), [((-0.30, 0.45, 0.84), (0.85, 0.79, 0.66)),
                                 ((0.0, 0.0, 1.0), (0.12, 0.15, 0.22))]),
    "corridor": LIGHT_SETS["corridor"],
    "flash": LIGHT_SETS["flash"],
    **{f"turn{angle}": ((0.08, 0.08, 0.09), [((math.cos(math.radians(TURN_ELEVATION)) * math.cos(math.radians(angle)),
                                               math.cos(math.radians(TURN_ELEVATION)) * math.sin(math.radians(angle)),
                                               math.sin(math.radians(TURN_ELEVATION))), (1.0, 0.92, 0.78))])
       for angle in (180, 120, 60, 0, -60)},
}
SCENE_POSES = {"flash": "firing"}


class Bake(fp_bake.Bake):
    """fp_bake.Bake over the parts of a model shader"""

    def __init__(self, parts, poses: list):
        super().__init__(parts, poses, set(drawn_parts(parts)))


def drawn_parts(parts) -> list:
    """the parts the base map draws (not the counter's or a screen's)"""
    return [index for index, part in enumerate(parts)
            if part[5] is not None and geometry.group_name(part[5].group) == "soso"]


def merged(parts, values) -> dict:
    """the vertices and strip indices today, with the vertices that differ
    only by their normal merged where their shades are within MERGE_STEP
    (the bake in the vertices, the look kept), and with all of them merged
    (the bake in the base map; in the vertices, their shades averaged), and
    the shades so averaged"""
    out = {"today": [0, 0], "kept": [0, 0], "all": [0, 0]}
    welded = []
    for part, shades in zip(parts, values):
        triangles = part[4]
        keys, everything, kept, clusters = {}, [], [], {}
        for vertex in range(len(part[0])):
            key = seam_key(part, vertex)
            everything.append(keys.setdefault(key, len(keys)))
            group = clusters.setdefault(key, [])
            for value, number in group:
                if abs(value - shades[vertex]) <= MERGE_STEP:
                    kept.append(number)
                    break
            else:
                number = len(set(kept))
                group.append((shades[vertex], number))
                kept.append(number)
        sums = {}
        for vertex, number in enumerate(everything):
            total = sums.setdefault(number, [0.0, 0])
            total[0] += shades[vertex]
            total[1] += 1
        welded.append([sums[number][0] / sums[number][1] for number in everything])
        for name, remap, count in (("today", list(range(len(part[0]))), len(part[0])),
                                   ("kept", kept, len(set(kept))), ("all", everything, len(keys))):
            mapped = [(remap[a], remap[b], remap[c]) for a, b, c in triangles]
            mapped = [t for t in mapped if len(set(t)) == 3]
            out[name][0] += count
            out[name][1] += len(mesh_simplify.stripify(mapped))
    out["welded"] = welded
    return out


def uv_overlap(scene, parts, values, size: int = 128) -> dict:
    """the base map's texels the parts cover (at size x size, wrapped), the
    share covered more than once, and the share whose shades there differ
    by more than twice MERGE_STEP (where a bake into the base map would be
    wrong)"""
    out = {"covered": 0, "overlapped": 0, "conflicting": 0, "outside": 0}
    by_shader = {}
    for index in drawn_parts(parts):
        by_shader.setdefault(parts[index][5].index, []).append(index)
    for indices in by_shader.values():
        cells = {}
        for index in indices:
            _, _, uvs, _, triangles, _ = parts[index]
            for a, b, c in triangles:
                shade = (values[index][a] + values[index][b] + values[index][c]) / 3.0
                (u0, v0), (u1, v1), (u2, v2) = ((u * size, v * size) for u, v in (uvs[a], uvs[b], uvs[c]))
                if min(u0, u1, u2) < -0.5 or max(u0, u1, u2) > size + 0.5 or \
                        min(v0, v1, v2) < -0.5 or max(v0, v1, v2) > size + 0.5:
                    out["outside"] += 1
                area = (u1 - u0) * (v2 - v0) - (u2 - u0) * (v1 - v0)
                if area == 0.0:
                    continue
                for y in range(int(math.floor(min(v0, v1, v2))), int(math.ceil(max(v0, v1, v2))) + 1):
                    for x in range(int(math.floor(min(u0, u1, u2))), int(math.ceil(max(u0, u1, u2))) + 1):
                        px, py = x + 0.5, y + 0.5
                        l0 = ((u1 - px) * (v2 - py) - (u2 - px) * (v1 - py)) / area
                        l1 = ((u2 - px) * (v0 - py) - (u0 - px) * (v2 - py)) / area
                        if l0 < 0 or l1 < 0 or l0 + l1 > 1:
                            continue
                        cell = cells.setdefault((x % size, y % size), [shade, shade, 0])
                        cell[0], cell[1], cell[2] = min(cell[0], shade), max(cell[1], shade), cell[2] + 1
        out["covered"] += len(cells)
        out["overlapped"] += sum(1 for cell in cells.values() if cell[2] > 1)
        out["conflicting"] += sum(1 for cell in cells.values() if cell[1] - cell[0] > 2 * MERGE_STEP)
    return out


def unit(v):
    length = math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]) or 1.0
    return (v[0] / length, v[1] / length, v[2] / length)


def png(path: Path, width: int, height: int, rgb: list) -> None:
    raw = b"".join(b"\0" + bytes(c for pixel in rgb[y * width:(y + 1) * width] for c in pixel)
                   for y in range(height))

    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body) & 0xffffffff)
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">2I5B", width, height, 8, 2, 0, 0, 0)) +
                     chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


class Scene:
    def __init__(self, xmap):
        self.xmap, self.data = xmap, xmap.data
        self.reader = geometry.Reader(xmap)
        self.base = self.reader.regions[0][0]
        self.bitmaps = {}
        for bitmap in xbox_bitmaps.bitmaps_of(xmap):
            self.bitmaps.setdefault(bitmap.tag_index, bitmap)
        self.textures = {}
        self.animations = {}
        for animation in xbox_animations.animations_of(xmap):
            self.animations.setdefault(animation.tag_name, []).append(animation)

    def texture(self, shader):
        """the shader's base map's first level (or a grey texel)"""
        key = shader.index if shader else None
        if key not in self.textures:
            texels = (1, 1, [0xFF808080])
            if shader is not None and geometry.group_name(shader.group) == "soso":
                bitmap_tag = fp_pose.reference(self.xmap, shader.offset + SHADER_MODEL_BASE_MAP)
                bitmap = self.bitmaps.get(bitmap_tag.index) if bitmap_tag else None
                if bitmap is not None and not bitmap.problem(len(self.data)):
                    texels = xbox_bitmaps.decode_level(self.data, bitmap, 0)
            self.textures[key] = texels
        return self.textures[key]

    def parts(self, model, size: str) -> list:
        """the model's drawn (second) geometry's parts at a size: (positions,
        normals, uvs, skins, triangles, shader)"""
        data, reader = self.data, self.reader
        geometries = self.xmap.block(model.offset + trim.MODEL_GEOMETRIES, trim.GEOMETRY_SIZE)
        permutations = [p for region in self.xmap.block(model.offset + trim.MODEL_REGIONS, trim.REGION_SIZE)
                        for p in self.xmap.block(region + trim.REGION_PERMUTATIONS, trim.PERMUTATION_SIZE)]
        drawn = sorted({struct.unpack_from("<5h", data, p + trim.PERMUTATION_GEOMETRY_INDICES)[1]
                        for p in permutations})
        shaders = reader.block(0, model.offset + geometry.MODEL_SHADERS, geometry.SHADER_REFERENCE_SIZE)
        raw = []
        for index in drawn:
            for at in self.xmap.block(geometries[index] + trim.GEOMETRY_PARTS, trim.PART_SIZE):
                source = reader.part(model, at, shaders, set())
                if source is None or source.reason:
                    continue
                vertex_bytes = data[self.base + source.data_offset:self.base + source.data_offset +
                                    source.vertex_count * 32]
                strip = list(struct.unpack_from(f"<{source.index_size // 2}H", data, self.base + source.index_offset))
                shader_index = struct.unpack_from("<h", data, at + geometry.PART_SHADER_INDEX)[0]
                shader = reader.tag(struct.unpack_from("<I", data, shaders[shader_index] + 12)[0]) \
                    if 0 <= shader_index < len(shaders) else None
                raw.append((model, at, shaders, vertex_bytes, source.vertex_count, strip, len(source.triangles),
                            shader))
        settings = tiers.FP_QUARTER if size == "today" else tiers.FP_COARSE[size]
        ratio = settings.get("ratio")
        if ratio is None:
            ratio = min(tiers.FP_QUARTER["ratio"], settings["budget"] / max(sum(r[6] for r in raw), 1))
        locked = tiers.near_small_parts([(r[3], r[4], r[5]) for r in raw]) if settings.get("weld") else None
        out = []
        for model_, at, shaders_, vertex_bytes, vertex_count, strip, triangle_count, shader in raw:
            if triangle_count >= trim.FP_MINIMUM_TRIANGLES:
                if settings.get("weld"):
                    vertex_bytes, vertex_count, strip, _ = tiers.coarse_part(vertex_bytes, vertex_count, strip, ratio,
                                                                             settings, locked)
                else:
                    vertex_bytes, vertex_count, strip, _ = mesh_simplify.simplify_part(
                        vertex_bytes, vertex_count, strip, ratio, settings["error"])
            source = reader.part(model_, at, shaders_, set(), (vertex_bytes, vertex_count, strip))
            uvs = [((u * 2 + 1) / 65535.0, (v * 2 + 1) / 65535.0) for u, v in source.uvs]
            out.append((source.positions, source.normals, uvs, source.skins, source.triangles, shader))
        return out


def posed_matrices(scene, graph, model, pose_name):
    """each model node's skinning matrix in the pose (None where the graph
    lacks the node), the camera's frame the identity"""
    pattern, fraction = POSES[pose_name]
    animations = [a for a in scene.animations.get(graph.name, [])
                  if a.type == fp_pose.BASE_ANIMATION and not a.compressed and a.data_offset >= 0 and a.frame_count]
    chosen = next((a for a in animations if pattern.search(a.name)), None) or \
        next((a for a in animations if POSES["idle"][0].search(a.name)), None)
    if chosen is None:
        return None
    nodes = fp_pose.graph_nodes(scene.xmap, graph)
    by_name = {name: index for index, (name, *_) in enumerate(nodes)}
    frames = xbox_animations.read_frames(scene.xmap, chosen)
    matrices = fp_pose.pose(nodes, chosen, frames[min(len(frames) - 1, int(fraction * len(frames)))],
                            fp_pose.default_channels(scene.xmap, chosen))
    out = []
    for name, default_inverse in fp_pose.model_nodes(scene.xmap, model):
        index = by_name.get(name)
        out.append(fp_pose.multiply(matrices[index], default_inverse) if index is not None else None)
    return out


def render(scene, items, path: Path, lighting=None) -> None:
    """items: (parts, node matrices) for the weapon and the arms, or (parts,
    node matrices, each part's shade a vertex) for a baked one; lighting:
    (ambient, [(toward the light, colour), ...]), or one grey light"""
    w, h = WIDTH * SUPER, HEIGHT * SUPER
    focal = (w / 2) / HALF_TANGENT
    colour = [(118, 124, 132)] * (w * h)
    depth = [0.0] * (w * h)                     # 1/x; nearer is larger
    light = unit(LIGHT)
    for parts, matrices, *baked in items:
        for part_index, part in enumerate(parts):
            positions, normals, uvs, skins, triangles, shader = part
            tw, th, texels = scene.texture(shader)
            # (a part of another shader, the ammunition counter's or a screen's,
            # drawn over the model's as the game's later pass is, in a flat glow)
            display = shader is None or geometry.group_name(shader.group) != "soso"
            if display:
                tw, th, texels = 1, 1, [0xFF5FB8E0]
            screen, shade = [], []
            for vertex, (q, nn) in enumerate(zip(*fp_bake.posed(part, matrices))):
                x = max(q[0], 1e-4)
                screen.append((w / 2 - focal * q[1] / x, h / 2 - focal * q[2] / x, 1.0 / x, q))
                if baked:
                    shade.append(baked[0][part_index][vertex])
                elif lighting is None:
                    shade.append(0.38 + 0.62 * max(0.0, nn[0] * light[0] + nn[1] * light[1] + nn[2] * light[2]))
                else:
                    ambient, lights = lighting
                    shade.append(tuple(min(2.0, ambient[k] + sum(c[k] * max(0.0, nn[0] * d[0] + nn[1] * d[1] +
                                                                            nn[2] * d[2]) for d, c in lights))
                                       for k in range(3)))
            for a, b, c in triangles:
                qa, qb, qc = screen[a][3], screen[b][3], screen[c][3]
                normal = mesh_simplify.cross(mesh_simplify.sub(qb, qa), mesh_simplify.sub(qc, qa))
                if mesh_simplify.dot(normal, qa) <= 0.0 or min(qa[0], qb[0], qc[0]) < 0.01:
                    continue            # (facing away: the winding's normal points inward)
                (x0, y0, z0, _), (x1, y1, z1, _), (x2, y2, z2, _) = screen[a], screen[b], screen[c]
                area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0)
                if area == 0.0:
                    continue
                left, right = max(0, int(min(x0, x1, x2))), min(w - 1, int(max(x0, x1, x2)) + 1)
                top, bottom = max(0, int(min(y0, y1, y2))), min(h - 1, int(max(y0, y1, y2)) + 1)
                (u0, v0), (u1, v1), (u2, v2) = uvs[a], uvs[b], uvs[c]
                s0, s1, s2 = shade[a], shade[b], shade[c]
                for y in range(top, bottom + 1):
                    py = y + 0.5
                    for x in range(left, right + 1):
                        px = x + 0.5
                        l0 = ((x1 - px) * (y2 - py) - (x2 - px) * (y1 - py)) / area
                        l1 = ((x2 - px) * (y0 - py) - (x0 - px) * (y2 - py)) / area
                        l2 = 1.0 - l0 - l1
                        if l0 < 0 or l1 < 0 or l2 < 0:
                            continue
                        z = l0 * z0 + l1 * z1 + l2 * z2
                        at = y * w + x
                        if z * (1.0005 if display else 1.0) <= depth[at]:
                            continue
                        depth[at] = z
                        k0, k1, k2 = l0 * z0 / z, l1 * z1 / z, l2 * z2 / z
                        u = (k0 * u0 + k1 * u1 + k2 * u2) % 1.0
                        v = (k0 * v0 + k1 * v1 + k2 * v2) % 1.0
                        texel = texels[min(th - 1, int(v * th)) * tw + min(tw - 1, int(u * tw))]
                        if lighting is None and not baked:
                            s = 1.0 if display else (k0 * s0 + k1 * s1 + k2 * s2) * 1.15
                            s = (s, s, s)
                        else:
                            s = (1.0, 1.0, 1.0) if display else tuple(
                                (k0 * s0[i] + k1 * s1[i] + k2 * s2[i]) * 1.6 for i in range(3))
                        colour[at] = (min(255, int(((texel >> 16) & 255) * s[0])),
                                      min(255, int(((texel >> 8) & 255) * s[1])), min(255, int((texel & 255) * s[2])))
    out = []
    for y in range(HEIGHT):
        for x in range(WIDTH):
            samples = [colour[(y * SUPER + j) * w + x * SUPER + i] for j in range(SUPER) for i in range(SUPER)]
            out.append(tuple(sum(s[k] for s in samples) // len(samples) for k in range(3)))
    png(path, WIDTH, HEIGHT, out)


def first_person_weapons(xmap, wanted=None) -> list:
    """(file name, weapon tag, its first-person model, its graph) for each
    weapon with a first person"""
    out = []
    for weapon in xmap.tags_of("weap"):
        model = fp_pose.reference(xmap, weapon.offset + fp_pose.WEAPON_FIRST_PERSON_MODEL)
        graph = fp_pose.reference(xmap, weapon.offset + fp_pose.WEAPON_FIRST_PERSON_ANIMATIONS)
        if model is None or graph is None or wanted and not any(w in weapon.name for w in wanted):
            continue
        out.append((weapon.name.split("\\")[-1].replace(" ", "-"), weapon, model, graph))
    return out


def base_maps_shared(xmap, scene, models) -> dict:
    """each of these models' base maps: its size, and whether a model
    outside the first person draws it too (a bake into it needs a copy)"""
    reader = scene.reader

    def base_maps(model):
        found = set()
        for at in reader.block(0, model.offset + geometry.MODEL_SHADERS, geometry.SHADER_REFERENCE_SIZE):
            shader = reader.tag(struct.unpack_from("<I", scene.data, at + 12)[0])
            if shader is not None and geometry.group_name(shader.group) == "soso":
                bitmap = fp_pose.reference(xmap, shader.offset + SHADER_MODEL_BASE_MAP)
                if bitmap is not None:
                    found.add(bitmap.index)
        return found
    others = set()
    for model in xmap.tags_of("mode"):
        if not fp_pose.FIRST_PERSON.search(model.name):
            others |= base_maps(model)
    out = {}
    for model in models:
        for index in base_maps(model):
            bitmap = scene.bitmaps.get(index)
            out[index] = {"size": f"{bitmap.width}x{bitmap.height} {bitmap.format_name}" if bitmap else "?",
                          "shared": index in others, "model": model.name}
    return out


def bake_main(options, xmap, scene, arms) -> int:
    """the bake's pictures (each weapon in each scene, lit as today and
    baked; the sun's also with every seam merged) and bake.json"""
    weapons = first_person_weapons(xmap)
    arms_parts = scene.parts(arms, "today")
    arms_poses = {name: posed_matrices(scene, graph, arms, "idle") for name, _, _, graph in weapons}
    arms_bake = Bake(arms_parts, [m for m in arms_poses.values() if m is not None])
    report = {"arms": {"fit": arms_bake.fit, "fit_error": arms_bake.fit_error,
                       **{k: v for k, v in merged(arms_parts, arms_bake.values).items() if k != "welded"},
                       "uv": uv_overlap(scene, arms_parts, arms_bake.values)}}
    arms_welded = merged(arms_parts, arms_bake.values)["welded"]
    for name, weapon, model, graph in weapons:
        parts = scene.parts(model, "today")
        idle = posed_matrices(scene, graph, model, "idle")
        if idle is None:
            continue
        bake = Bake(parts, [idle])
        counts = merged(parts, bake.values)
        report[name] = {"fit": bake.fit, "fit_error": bake.fit_error,
                        **{k: v for k, v in counts.items() if k != "welded"},
                        "uv": uv_overlap(scene, parts, bake.values)}
        print(name, report[name], flush=True)
        if options.weapons and not any(w in weapon.name for w in options.weapons):
            continue
        for scene_name in options.scenes:
            lighting = SCENES[scene_name]
            pose_name = SCENE_POSES.get(scene_name, "idle")
            weapon_nodes = posed_matrices(scene, graph, model, pose_name)
            arms_nodes = posed_matrices(scene, graph, arms, pose_name)
            looks = {"today": [(parts, weapon_nodes), (arms_parts, arms_nodes)],
                     "baked": [(parts, weapon_nodes, bake.shades(lighting)),
                               (arms_parts, arms_nodes, arms_bake.shades(lighting))]}
            if scene_name == "sun":
                looks["welded"] = [(parts, weapon_nodes, bake.shades(lighting, counts["welded"])),
                                   (arms_parts, arms_nodes, arms_bake.shades(lighting, arms_welded))]
            for look, items in looks.items():
                path = options.out / f"{name}-{scene_name}-{look}.png"
                render(scene, items, path, lighting)
                print(path, flush=True)
    report["base maps"] = {str(k): v for k, v in base_maps_shared(
        xmap, scene, [arms] + [model for _, _, model, _ in weapons]).items()}
    (options.out / "bake.json").write_text(json.dumps(report, indent=1))
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("map", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--weapons", nargs="*", help="weapon tags whose name holds one of these")
    parser.add_argument("--sizes", nargs="*", default=list(SIZES))
    parser.add_argument("--poses", nargs="*", default=list(POSES))
    parser.add_argument("--lights", action="store_true",
                        help="step 3: today's mesh under each light set, its three lights and one (LIGHT_SETS)")
    parser.add_argument("--bake", action="store_true",
                        help="the bake: today's mesh in each of SCENES, lit as today and baked; and bake.json")
    parser.add_argument("--scenes", nargs="*", default=list(SCENES))
    options = parser.parse_args()
    xmap = XboxMap(options.map)
    scene = Scene(xmap)
    options.out.mkdir(parents=True, exist_ok=True)
    arms = next(m for m in xmap.tags_of("mode") if fp_pose.FIRST_PERSON.search(m.name) and
                m.name.startswith("characters\\"))
    if options.bake:
        return bake_main(options, xmap, scene, arms)
    counts = {}
    for weapon in xmap.tags_of("weap"):
        if options.weapons and not any(w in weapon.name for w in options.weapons):
            continue
        model = fp_pose.reference(xmap, weapon.offset + fp_pose.WEAPON_FIRST_PERSON_MODEL)
        graph = fp_pose.reference(xmap, weapon.offset + fp_pose.WEAPON_FIRST_PERSON_ANIMATIONS)
        if model is None or graph is None:
            continue
        name = weapon.name.split("\\")[-1].replace(" ", "-")
        for size in options.sizes:
            weapon_parts, arms_parts = scene.parts(model, size), scene.parts(arms, size)
            counts.setdefault(name, {})[size] = {
                "weapon": [sum(len(p[4]) for p in weapon_parts), sum(len(p[0]) for p in weapon_parts)],
                "arms": [sum(len(p[4]) for p in arms_parts), sum(len(p[0]) for p in arms_parts)]}
            for pose_name in options.poses:
                weapon_nodes = posed_matrices(scene, graph, model, pose_name)
                arms_nodes = posed_matrices(scene, graph, arms, pose_name)
                if weapon_nodes is None:
                    continue
                items = [(weapon_parts, weapon_nodes), (arms_parts, arms_nodes)]
                if options.lights:
                    for set_name in LIGHT_SETS:
                        for one in (False, True):
                            path = options.out / f"{name}-{pose_name}-{size}-{set_name}-{'one' if one else 'three'}.png"
                            render(scene, items, path, light_set(set_name, one))
                            print(path, flush=True)
                    continue
                path = options.out / f"{name}-{pose_name}-{size}.png"
                render(scene, items, path)
                print(path, flush=True)
    (options.out / "sizes.json").write_text(json.dumps(counts, indent=1))
    return 0


if __name__ == "__main__":
    sys.exit(main())

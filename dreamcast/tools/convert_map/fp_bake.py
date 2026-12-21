"""The 2-4-view first person's light baked (phase N61, the user's pick of
2026-11-02: "Yes with softened edges for 2-4p"; the project plan section 3).

Each vertex's shade is worked out here from a fixed key and fill in the
camera's frame (the weapon is fixed to the camera, so its normals there
are the animation's alone: fp_pose.py), from the model posed as at idle (a
weapon by its own graph, the arms by every weapon's, the shades averaged),
and divided by its mean over what the eye sees (each vertex's share of the
front faces' area on the screen), so a model's mean shade is 1. The
vertices that differ only by their normal (one position, texture
coordinate and skin) are then merged, their shades averaged: the hard
edges soften. The shade takes the vertex's normal bytes (nx = shade x
SHADE_STEP; ny, nz 0) and the block is marked (geometry.py's FLAG_SHADED).

The runtime draws a shaded vertex's colour as its shade times one tint a
model a view: the ambient, plus each light's colour times max(0, a + b . d)
(d toward the light, in the camera's frame), (a, b) fitted here to the
mean of max(0, n . d) over the visible faces, so a lamp the weapon's seen
side faces brightens it more than one behind it, and a muzzle flash (a
point light in a light slot) warms it. The shading no longer moves with
the light's direction: that is the cut (tier 2).

fp_pictures.py --bake draws the same.
"""

import math
import struct

from . import fp_pose, geometry, mesh_simplify, xbox_animations

KEY = (-0.45, 0.35, 0.82)               # toward the key: above, behind and left of the eye
FILL = (0.30, -0.80, -0.30)             # toward the fill: right, a little below and ahead
BAKE_WEIGHTS = (0.30, 0.85, 0.30)       # ambient, key, fill, before the model's mean is made 1
SHADE_STEP = 32                         # nx = round(shade x SHADE_STEP), 0..127 (dc_xbox_native.c's table)
IDLE = fp_pose.re.compile(r"idle$")


def unit(v):
    length = math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]) or 1.0
    return (v[0] / length, v[1] / length, v[2] / length)


def dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def cross(a, b):
    return a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]


def sub(a, b):
    return a[0] - b[0], a[1] - b[1], a[2] - b[2]


def idle_poses(xmap) -> dict:
    """{first-person model's name: [each model node's skinning matrix (None
    where the graph lacks it), ...]}: a weapon's model at its graph's idle
    (its first frame), the arms at every weapon's"""
    by_graph = {}
    for animation in xbox_animations.animations_of(xmap):
        if animation.type == fp_pose.BASE_ANIMATION and not animation.compressed and animation.data_offset >= 0 and \
                animation.frame_count > 0:
            by_graph.setdefault(animation.tag_name, []).append(animation)
    arms = [model for model in xmap.tags_of("mode")
            if fp_pose.FIRST_PERSON.search(model.name) and model.name.startswith("characters\\")]
    out = {}
    for weapon in xmap.tags_of("weap"):
        model = fp_pose.reference(xmap, weapon.offset + fp_pose.WEAPON_FIRST_PERSON_MODEL)
        graph = fp_pose.reference(xmap, weapon.offset + fp_pose.WEAPON_FIRST_PERSON_ANIMATIONS)
        if model is None or graph is None or model.offset < 0 or graph.offset < 0:
            continue
        idle = next((a for a in by_graph.get(graph.name, []) if IDLE.search(a.name)), None)
        if idle is None:
            continue
        nodes = fp_pose.graph_nodes(xmap, graph)
        by_name = {name: index for index, (name, *_) in enumerate(nodes)}
        matrices = fp_pose.pose(nodes, idle, xbox_animations.read_frames(xmap, idle)[0],
                                fp_pose.default_channels(xmap, idle))
        for posed in [model] + arms:
            out.setdefault(posed.name, []).append(
                [fp_pose.multiply(matrices[by_name[name]], default_inverse) if name in by_name else None
                 for name, default_inverse in fp_pose.model_nodes(xmap, posed)])
    return out


def decode(vertex_bytes: bytes, vertex_count: int, strip: list) -> tuple:
    """a part's Xbox vertices as (positions, normals, uvs, skins, triangles),
    as geometry.py's reader takes them"""
    positions, normals, uvs, skins = [], [], [], []
    for index in range(vertex_count):
        x, y, z, normal, _, _, u, v, node0, node1, weight = geometry.MODEL_VERTEX.unpack_from(vertex_bytes, index * 32)
        positions.append((x, y, z))
        normals.append(geometry.normal_unpack(normal))
        uvs.append((u, v))
        skins.append((node0 // 3, node1 // 3, max(0, min(255, round(weight * 255.0 / 32767.0)))))
    return positions, normals, uvs, skins, geometry.strip_triangles(strip)


def posed(part, matrices) -> tuple:
    """a part's vertices in the camera's frame: positions and unit normals,
    each skinned by its two nodes as the game does"""
    positions, normals, _, skins = part[:4]
    out_positions, out_normals = [], []
    for p, n, (a, b, weight) in zip(positions, normals, skins):
        ma, mb = matrices[a] if a < len(matrices) else None, matrices[b] if b < len(matrices) else None
        ma = ma or mb or fp_pose.IDENTITY
        mb = mb or ma
        t = weight / 255.0
        pa, pb = fp_pose.transform(ma, p), fp_pose.transform(mb, p)
        out_positions.append(tuple(pa[k] * t + pb[k] * (1 - t) for k in range(3)))
        na, nb = fp_pose.rotate(ma, n), fp_pose.rotate(mb, n)
        out_normals.append(unit(tuple(na[k] * t + nb[k] * (1 - t) for k in range(3))))
    return out_positions, out_normals


def screen_weights(triangles, positions) -> list:
    """each vertex's share of the part's area on the screen: a third of each
    triangle that faces the eye"""
    weights = [0.0] * len(positions)
    for a, b, c in triangles:
        qa, qb, qc = positions[a], positions[b], positions[c]
        if dot(cross(sub(qb, qa), sub(qc, qa)), qa) <= 0.0 or min(qa[0], qb[0], qc[0]) < 0.01:
            continue
        (ya, za), (yb, zb), (yc, zc) = ((q[1] / q[0], q[2] / q[0]) for q in (qa, qb, qc))
        area = abs((yb - ya) * (zc - za) - (yc - ya) * (zb - za)) / 6.0
        for vertex in (a, b, c):
            weights[vertex] += area
    return weights


def bake_value(normal) -> float:
    ambient, key, fill = BAKE_WEIGHTS
    return ambient + key * max(0.0, dot(normal, unit(KEY))) + fill * max(0.0, dot(normal, unit(FILL)))


def solve(matrix: list, vector: list) -> list:
    """Gaussian elimination with partial pivoting"""
    n = len(vector)
    rows = [list(matrix[i]) + [vector[i]] for i in range(n)]
    for column in range(n):
        pivot = max(range(column, n), key=lambda r: abs(rows[r][column]))
        rows[column], rows[pivot] = rows[pivot], rows[column]
        for r in range(n):
            if r != column and rows[column][column]:
                factor = rows[r][column] / rows[column][column]
                rows[r] = [x - factor * y for x, y in zip(rows[r], rows[column])]
    return [rows[i][n] / rows[i][i] if rows[i][i] else 0.0 for i in range(n)]


class Bake:
    """a model's bake over its poses: each part's shade a vertex (a mean of
    1 over what the eye sees of the drawn parts, those of a model shader)
    and its tint's fit: a light toward d counts its colour times
    max(0, a + b . d)"""

    def __init__(self, parts: list, poses: list, drawn: set):
        totals = [[0.0] * len(part[0]) for part in parts]
        samples = []
        for matrices in poses:
            for index, part in enumerate(parts):
                positions, normals = posed(part, matrices)
                weights = screen_weights(part[4], positions) if index in drawn else [0.0] * len(positions)
                for vertex, normal in enumerate(normals):
                    totals[index][vertex] += bake_value(normal) / len(poses)
                    if weights[vertex] > 0.0:
                        samples.append((weights[vertex], normal))
        weight = sum(w for w, _ in samples) or 1.0
        mean = sum(w * bake_value(n) for w, n in samples) / weight or 1.0
        self.values = [[value / mean for value in part] for part in totals]
        directions = []
        for k in range(64):
            z = 1.0 - (2 * k + 1) / 64.0
            r, angle = math.sqrt(1.0 - z * z), k * math.pi * (3.0 - math.sqrt(5.0))
            directions.append((r * math.cos(angle), r * math.sin(angle), z))
        target = [sum(w * max(0.0, dot(n, d)) for w, n in samples) / weight for d in directions]
        rows = [(1.0,) + d for d in directions]
        normal_matrix = [[sum(r[i] * r[j] for r in rows) for j in range(4)] for i in range(4)]
        self.fit = solve(normal_matrix, [sum(r[i] * t for r, t in zip(rows, target)) for i in range(4)])
        self.fit_error = max(abs(self.weigh(d) - t) for d, t in zip(directions, target))

    def weigh(self, toward) -> float:
        a, *b = self.fit
        return max(0.0, a + dot(b, toward))

    def tint(self, lighting) -> tuple:
        ambient, lights = lighting
        return tuple(ambient[k] + sum(c[k] * self.weigh(unit(d)) for d, c in lights) for k in range(3))

    def shades(self, lighting, values=None) -> list:
        tint = self.tint(lighting)
        return [[tuple(min(2.0, tint[k] * value) for k in range(3)) for value in part]
                for part in (values or self.values)]


def seam_key(part, vertex: int) -> tuple:
    """what a vertex is but for its normal: its position, texture coordinate and skin"""
    positions, _, uvs, skins = part[:4]
    a, b, weight = skins[vertex]
    return positions[vertex], uvs[vertex], (a, b, weight) if a != b else (a,)


def welded_values(part, values: list) -> list:
    """each vertex's shade averaged over the vertices that differ from it
    only by their normal"""
    sums = {}
    for vertex, value in enumerate(values):
        total = sums.setdefault(seam_key(part, vertex), [0.0, 0])
        total[0] += value
        total[1] += 1
    return [sums[seam_key(part, vertex)][0] / sums[seam_key(part, vertex)][1] for vertex in range(len(values))]


def shade_byte(value: float) -> int:
    return max(0, min(127, round(value * SHADE_STEP)))


def baked_mesh(vertex_bytes: bytes, vertex_count: int, strip: list, values: list) -> tuple:
    """a part's mesh with the vertices that differ only by their normal
    merged (their shades averaged) and each one's shade in its normal
    (x = byte / 127, as geometry.py's snap8 reads it back): its vertex
    bytes, count and strip"""
    part = decode(vertex_bytes, vertex_count, strip)
    shades = welded_values(part, values)
    first, merged = {}, []
    for vertex in range(vertex_count):
        merged.append(first.setdefault(seam_key(part, vertex), vertex))
    triangles = [t for t in ((merged[a], merged[b], merged[c]) for a, b, c in part[4]) if len(set(t)) == 3]
    used = sorted({x for t in triangles for x in t})
    remap = {old: new for new, old in enumerate(used)}
    out = bytearray()
    for x in used:
        record = bytearray(vertex_bytes[x * 32:(x + 1) * 32])
        struct.pack_into("<I", record, 12, normal_pack((shade_byte(shades[x]) / 127.0, 0.0, 0.0)))
        out += record
    return bytes(out), len(used), mesh_simplify.stripify([(remap[a], remap[b], remap[c]) for a, b, c in triangles])


def normal_pack(normal) -> int:
    """geometry.normal_unpack's inverse: 11, 11 and 10 signed bits"""
    def field(value, bits):
        top = (1 << (bits - 1)) - 1
        scaled = max(-top - 1, min(top, int(round((value * ((1 << bits) - 1) - 1) / 2))))
        return scaled & ((1 << bits) - 1)
    return field(normal[0], 11) | (field(normal[1], 11) << 11) | (field(normal[2], 10) << 22)


def bake_model(xmap, reader, instance, parts: list, poses: list) -> tuple:
    """a first-person model's quarter-view parts ((part, vertex bytes,
    count, strip), as tiers.far_geometry makes them) baked: each part's
    baked mesh (None for a part not of a model shader: its passes aren't
    lit at the vertices), and the tint's fit"""
    data = xmap.data
    shaders = reader.block(0, instance.offset + geometry.MODEL_SHADERS, geometry.SHADER_REFERENCE_SIZE)
    decoded, drawn = [], set()
    for index, (at, vertex_bytes, vertex_count, strip) in enumerate(parts):
        decoded.append(decode(vertex_bytes, vertex_count, strip))
        shader_index = struct.unpack_from("<h", data, at + geometry.PART_SHADER_INDEX)[0]
        shader = reader.tag(struct.unpack_from("<I", data, shaders[shader_index] + 12)[0]) \
            if 0 <= shader_index < len(shaders) else None
        if shader is not None and geometry.group_name(shader.group) == "soso":
            drawn.add(index)
    bake = Bake(decoded, poses, drawn)
    meshes = [baked_mesh(vertex_bytes, vertex_count, strip, bake.values[index]) if index in drawn else None
              for index, (_, vertex_bytes, vertex_count, strip) in enumerate(parts)]
    return meshes, bake.fit

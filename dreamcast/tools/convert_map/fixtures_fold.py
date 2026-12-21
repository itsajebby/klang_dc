"""Light fixtures folded into the structure (phase FS, an internal note; trim's
--trim-fold-fixtures, off by default).

A light fixture the game can never find, move, power or destroy (a placement with no script name and no device group)
whose parts are all environment (senv) or transparent shaders is drawn as structure instead of as an object:
- its parts put in world space as the game places the object (matrix4x3_rotation_from_angles of the placement's yaw,
  pitch and roll, the model's base map scale: its vertices are in its default pose), their normals, binormals and
  tangents turned
  with them;
- the lamp's environment parts become structure materials, one a (page, shader), in a new lightmap of the page of the
  structure triangle nearest the lamp: each vertex's lightmap coordinate is that triangle's at its nearest point to the
  vertex (clamped inside it, so every sample lies in its chart), as the wall the lamp hangs on is lit (cut tier 2);
- each transparent part becomes a transparent material of its own (as Bungie's tool makes the map's own light cones)
  in a new lightmap with no page and no lightmap vertices;
- the new surfaces go after the BSP's last (no surface is renumbered); a new triangle joins, in each cluster one of its
  corners or its centre is in (the collision BSP's leaf), a new subcluster of that cluster's, one a fixture, bounded by
  its triangles there (the cluster's own subclusters stay as they were);
- the placement is marked: its unused word FOLD_MARK. The game leaves a marked fixture out of the views' rendered
  objects (render_objects.c); it is still placed, collides, ticks and lights.

Like the lightmap atlas, a stage that returns an ordinary map (the BSP rebuilt by tag_rebuild.py, every pointer
fixed, and moved to the file's end, since it grows), run after the atlas and before the walk, so every later stage
reads the fixtures as structure. The trim runs it after the atlas: the lamp's lightmap coordinates are the atlas's.
"""

import math
import struct
from collections import defaultdict

from . import geometry as G
from . import lightmap_atlas as LA
from . import tag_walk
from .tag_rebuild import Rebuild
from .xbox_map import XboxMap, group_name

FOLD_MARK = 0x444C4F46                  # b"FOLD": a folded placement's unused word (scenario_object_datum + 36)
PLACEMENT_UNUSED = 36
# struct scenario (tag_schema.json)
SCENARIO_LIGHT_FIXTURES, SCENARIO_LIGHT_FIXTURE_PALETTE = 708, 720
LIGHT_FIXTURE_SIZE, PALETTE_ENTRY_SIZE = 88, 0x30
SCENARIO_BSPS, SCENARIO_BSP_SIZE = 0x5A4, 0x20
# struct _object_definition
OBJECT_MODEL, OBJECT_WIDGETS = 40, 332
# struct model
MODEL_BASE_MAP_SCALE, MODEL_NODE_SIZE = 0x30, 156
# struct structure_bsp
SBSP_COLLISION_BSP, SBSP_LEAVES = 0xB0, 0xE0
COLLISION_BSP_SIZE, COLLISION_NODES, COLLISION_PLANES = 0x60, 0x00, 0x0C
LEAF_SIZE, LEAF_CLUSTER = 16, 8
BSP_HEADER_VERTEX_COUNT, BSP_HEADER_VERTEX_TABLE, BSP_HEADER_LIGHT_COUNT, BSP_HEADER_LIGHT_TABLE = 4, 8, 12, 16
BUFFER_OBJECT_SIZE = 12
# struct structure_material
MATERIAL_FLAGS, MATERIAL_CENTROID = 0x12, 0x1C
FILE_ALIGNMENT = 0x800
FOLDED_GROUPS = ("senv", "sotr", "schi", "scex")
TRANSPARENT_GROUPS = ("sotr", "schi", "scex")


def _u32(data, at):
    return struct.unpack_from("<I", data, at)[0]


def _i32(data, at):
    return struct.unpack_from("<i", data, at)[0]


def _i16(data, at):
    return struct.unpack_from("<h", data, at)[0]


def _sub(a, b): return (a[0] - b[0], a[1] - b[1], a[2] - b[2])
def _add(a, b): return (a[0] + b[0], a[1] + b[1], a[2] + b[2])
def _scale(a, s): return (a[0] * s, a[1] * s, a[2] * s)
def _dot(a, b): return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
def _cross(a, b): return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def _unit(a):
    length = math.sqrt(_dot(a, a))
    return _scale(a, 1.0 / length) if length > 1e-12 else a


# ---------- the game's maths

def rotation_from_angles(yaw, pitch, roll):
    """matrix4x3_rotation_from_angles (matrix_math.c): (forward, left, up)"""
    cr, sr, cp, sp, cy, sy = math.cos(roll), math.sin(roll), math.cos(pitch), math.sin(pitch), math.cos(yaw), \
        math.sin(yaw)
    forward = (cy * cp, sy * cr - cy * sp * sr, cy * sp * cr + sy * sr)
    left = (-(sy * cp), sy * sp * sr + cy * cr, cy * sr - sy * sp * cr)
    up = (-sp, -(cp * sr), cp * cr)
    return forward, left, up


def _apply(basis, origin, p):
    f, l, u = basis
    return (origin[0] + p[0] * f[0] + p[1] * l[0] + p[2] * u[0],
            origin[1] + p[0] * f[1] + p[1] * l[1] + p[2] * u[1],
            origin[2] + p[0] * f[2] + p[1] * l[2] + p[2] * u[2])


def _turn(basis, v):
    return _apply(basis, (0.0, 0.0, 0.0), v)


def _pack_normal(n):
    """the inverse of geometry.normal_unpack (11, 11 and 10 signed bits)"""
    def field(value, bits):
        top = (1 << (bits - 1)) - 1
        q = max(-top - 1, min(top, round((value * ((1 << bits) - 1) - 1) / 2)))
        return q & ((1 << bits) - 1)
    return field(n[0], 11) | (field(n[1], 11) << 11) | (field(n[2], 10) << 22)


def _closest_on_triangle(p, a, b, c):
    """the barycentric weights of the point of triangle abc nearest p (Ericson's)"""
    ab, ac, ap = _sub(b, a), _sub(c, a), _sub(p, a)
    d1, d2 = _dot(ab, ap), _dot(ac, ap)
    if d1 <= 0 and d2 <= 0:
        return (1.0, 0.0, 0.0)
    bp = _sub(p, b)
    d3, d4 = _dot(ab, bp), _dot(ac, bp)
    if d3 >= 0 and d4 <= d3:
        return (0.0, 1.0, 0.0)
    vc = d1 * d4 - d3 * d2
    if vc <= 0 and d1 >= 0 and d3 <= 0:
        v = d1 / (d1 - d3)
        return (1 - v, v, 0.0)
    cp = _sub(p, c)
    d5, d6 = _dot(ab, cp), _dot(ac, cp)
    if d6 >= 0 and d5 <= d6:
        return (0.0, 0.0, 1.0)
    vb = d5 * d2 - d1 * d6
    if vb <= 0 and d2 >= 0 and d6 <= 0:
        w = d2 / (d2 - d6)
        return (1 - w, 0.0, w)
    va = d3 * d6 - d5 * d4
    if va <= 0 and (d4 - d3) >= 0 and (d5 - d6) >= 0:
        w = (d4 - d3) / ((d4 - d3) + (d5 - d6))
        return (0.0, 1 - w, w)
    denominator = 1.0 / (va + vb + vc)
    v, w = vb * denominator, vc * denominator
    return (1 - v - w, v, w)


def _distance(p, a, b, c):
    w = _closest_on_triangle(p, a, b, c)
    q = _add(_add(_scale(a, w[0]), _scale(b, w[1])), _scale(c, w[2]))
    d = _sub(p, q)
    return math.sqrt(_dot(d, d))


# ---------- what is folded

class Part:
    """one model part in world space: its shader, vertices (position, normal, binormal, tangent, uv) and triangles"""

    def __init__(self, shader, group, shader_reference_at, vertices, triangles):
        self.shader, self.group, self.shader_reference_at = shader, group, shader_reference_at
        self.vertices, self.triangles = vertices, triangles


def _model_parts(xmap, reader, model):
    """[(shader tag, group, file offset of its tag reference, [vertex], [triangle])] of a one-node model's parts in
    model space; None when the model is not one this stage folds"""
    data = xmap.data
    nodes = xmap.block(model.offset + G.MODEL_NODES, MODEL_NODE_SIZE)
    geometries = xmap.block(model.offset + G.MODEL_GEOMETRIES, G.GEOMETRY_SIZE)
    if len(nodes) != 1 or len(geometries) != 1:
        return None, f"{len(nodes)} nodes, {len(geometries)} geometries"
    shaders = xmap.block(model.offset + G.MODEL_SHADERS, G.SHADER_REFERENCE_SIZE)
    parts = []
    for part in xmap.block(geometries[0] + G.GEOMETRY_PARTS, G.PART_SIZE):
        shader_index = _i16(data, part + G.PART_SHADER_INDEX)
        if not 0 <= shader_index < len(shaders):
            return None, "a part has no shader"
        datum = _u32(data, shaders[shader_index] + 12)
        shader = xmap.tags[datum & 0xFFFF]
        group = group_name(shader.group)
        if group not in FOLDED_GROUPS:
            return None, f"its shader {shader.name.split(chr(92))[-1]} is {group}"
        vertex_type = _i16(data, part + G.PART_VERTEX_BUFFER + G.BUFFER_TYPE)
        vertex_count = _i32(data, part + G.PART_VERTEX_BUFFER + G.BUFFER_COUNT)
        strip_type = _i16(data, part + G.PART_TRIANGLE_BUFFER + G.TRIANGLE_BUFFER_TYPE)
        index_count = _i32(data, part + G.PART_TRIANGLE_BUFFER + G.TRIANGLE_BUFFER_COUNT) + 2
        if vertex_type != G.VERTEX_TYPE_MODEL or strip_type != G.TRIANGLE_BUFFER_STRIP:
            return None, "a part's buffers are not a strip of model vertices"
        vertices_at = reader.buffer_data(0, part + G.PART_VERTEX_BUFFER)
        indices_at = reader.buffer_data(0, part + G.PART_TRIANGLE_BUFFER, G.TRIANGLE_BUFFER_OBJECT)
        indices = struct.unpack_from(f"<{index_count}H", data, indices_at)
        vertices = []
        for index in range(vertex_count):
            x, y, z, normal, binormal, tangent, u, v, _, _, _ = G.MODEL_VERTEX.unpack_from(data, vertices_at + index * 32)
            vertices.append(((x, y, z), G.normal_unpack(normal), G.normal_unpack(binormal), G.normal_unpack(tangent),
                             (u, v)))
        parts.append((shader, group, shaders[shader_index], vertices, G.strip_triangles(indices)))
    return parts, ""


def placements(xmap):
    """[(file offset of the placement, its palette's lifi tag, why it is not folded or "")]"""
    data = xmap.data
    scenario = xmap.tags[xmap.scenario_index & 0xFFFF].offset
    palette = []
    for at in xmap.block(scenario + SCENARIO_LIGHT_FIXTURE_PALETTE, PALETTE_ENTRY_SIZE):
        datum = _u32(data, at + 12)
        palette.append(xmap.tags[datum & 0xFFFF] if datum != 0xFFFFFFFF else None)
    out = []
    for at in xmap.block(scenario + SCENARIO_LIGHT_FIXTURES, LIGHT_FIXTURE_SIZE):
        palette_index, name_index = struct.unpack_from("<hh", data, at)
        power, position = struct.unpack_from("<hh", data, at + 40)
        tag = palette[palette_index] if 0 <= palette_index < len(palette) else None
        why = ""
        if tag is None:
            why = "no palette entry"
        elif name_index != -1:
            why = "a script name"
        elif power != -1 or position != -1:
            why = "a device group"
        elif xmap.block(tag.offset + OBJECT_WIDGETS, 32):
            why = "widgets"
        out.append((at, tag, why))
    return out


def _world_parts(xmap, reader, at, tag, cache):
    """the placement's parts in world space, or (None, why)"""
    data = xmap.data
    datum = _u32(data, tag.offset + OBJECT_MODEL + 12)
    if datum == 0xFFFFFFFF:
        return None, "no model"
    model = xmap.tags[datum & 0xFFFF]
    if model.index not in cache:
        cache[model.index] = _model_parts(xmap, reader, model) + (model,)
    parts, why, model = cache[model.index]
    if parts is None:
        return None, why
    # (a model's vertices are in its default pose: the game draws a part with each node's matrix times the node's
    # runtime_default_inverse_matrix, which for a still one-node object in its default pose is the object's matrix)
    scale_u, scale_v = struct.unpack_from("<2f", data, model.offset + MODEL_BASE_MAP_SCALE)
    position = struct.unpack_from("<3f", data, at + 8)
    yaw, pitch, roll = struct.unpack_from("<3f", data, at + 20)
    basis = rotation_from_angles(yaw, pitch, roll)
    out = []
    for shader, group, reference_at, vertices, triangles in parts:
        world = []
        for p, n, b, t, (u, v) in vertices:
            p = _apply(basis, position, p)
            n, b, t = (_unit(_turn(basis, x)) for x in (n, b, t))
            uv = ((u * 2 + 1) / 65535.0 * scale_u, (v * 2 + 1) / 65535.0 * scale_v)
            world.append((p, n, b, t, uv))
        out.append(Part(shader, group, reference_at, world, triangles))
    return out, ""


# ---------- the BSP

class Structure:
    """one BSP's structure triangles with a lightmap page, its clusters' subclusters, and its point -> cluster test"""

    def __init__(self, xmap, reader, region):
        data = xmap.data
        self.bsp = LA.Bsp(xmap, reader, region)
        bsp = self.bsp
        self.triangles = []     # (lightmap index, material, (p0, p1, p2), (lightmap record at0, at1, at2))
        surfaces = [struct.unpack_from("<3H", data, at) for at in bsp.surfaces_at]
        for lightmap_index, lightmap in enumerate(bsp.lightmaps):
            if lightmap.bitmap < 0:
                continue
            for material in lightmap.materials:
                if material.lightmap_offset < 0 or material.data_offset < 0:
                    continue
                shader = reader.tag(_u32(data, material.at + G.MATERIAL_SHADER))
                if not shader or group_name(shader.group) != "senv":
                    continue
                for s in range(material.first, material.first + material.count):
                    tri = surfaces[s]
                    if max(tri) >= material.vertex_count or len(set(tri)) < 3:
                        continue
                    points = tuple(struct.unpack_from("<3f", data, material.data_offset + x * 32) for x in tri)
                    records = tuple(material.lightmap_offset + x * 8 for x in tri)
                    self.triangles.append((lightmap_index, material, points, records))
        root = bsp.root
        collision = reader.block(region, root + SBSP_COLLISION_BSP, COLLISION_BSP_SIZE)
        self.nodes, self.planes = [], []
        if collision:
            self.nodes = [struct.unpack_from("<iii", data, o) for o in
                          reader.block(region, collision[0] + COLLISION_NODES, 12)]
            self.planes = [struct.unpack_from("<4f", data, o) for o in
                           reader.block(region, collision[0] + COLLISION_PLANES, 16)]
        self.leaf_clusters = [_i16(data, o + LEAF_CLUSTER) for o in reader.block(region, root + SBSP_LEAVES, LEAF_SIZE)]
        self.clusters = reader.block(region, root + LA.SBSP_CLUSTERS, LA.CLUSTER_SIZE)
        self.subclusters = [reader.block(region, c + LA.CLUSTER_SUBCLUSTERS, LA.SUBCLUSTER_SIZE)
                            for c in self.clusters]

    def cluster_of(self, point):
        index, depth = 0, 0
        while 0 <= index < len(self.nodes) and depth < 256:
            depth += 1
            plane_index, back, front = self.nodes[index]
            i, j, k, d = self.planes[plane_index & 0x7FFFFFFF]
            distance = i * point[0] + j * point[1] + k * point[2] - d
            if plane_index < 0:
                distance = -distance
            index = front if distance >= 0 else back
            if index < 0:
                if index == -1:
                    return None
                leaf = index & 0x7FFFFFFF
                return self.leaf_clusters[leaf] if leaf < len(self.leaf_clusters) else None
        return None

    def nearest(self, points):
        """the structure triangle nearest any of points, and that distance"""
        best, best_distance = None, float("inf")
        low = tuple(min(p[i] for p in points) - 4.0 for i in range(3))
        high = tuple(max(p[i] for p in points) + 4.0 for i in range(3))
        for entry in self.triangles:
            tri = entry[2]
            if any(min(q[i] for q in tri) > high[i] or max(q[i] for q in tri) < low[i] for i in range(3)):
                continue
            for p in points:
                d = _distance(p, *tri)
                if d < best_distance:
                    best, best_distance = entry, d
        return best, best_distance


# ---------- the rebuild

def _environment_vertex(p, n, b, t, uv):
    return G.ENVIRONMENT_VERTEX.pack(p[0], p[1], p[2], _pack_normal(n), _pack_normal(b), _pack_normal(t), uv[0], uv[1])


def fold(xmap, log=print, cones_together=True):
    """(the map with its foldable light fixtures in its structure, a report); the map as it is when none folds"""
    reader = G.Reader(xmap)
    data = xmap.data
    report = {"placements": [], "folded": 0, "materials": 0, "surfaces": 0, "bytes": 0}
    if len(reader.regions) != 2:
        report["why"] = "not one BSP"
        return xmap, report
    region = 1
    cache = {}
    folded = []         # (placement at, [Part])
    for at, tag, why in placements(xmap):
        parts = None
        if not why:
            parts, why = _world_parts(xmap, reader, at, tag, cache)
        name = tag.name.split("\\")[-1] if tag else "?"
        report["placements"].append({"type": name, "folded": not why, "why": why})
        if not why:
            folded.append((at, parts))
    if not folded:
        return xmap, report
    structure = Structure(xmap, reader, region)
    bsp = structure.bsp
    fo = bsp.file_offset

    # each lamp's page and lightmap coordinates; the new materials' vertices and surfaces
    body = defaultdict(lambda: {"vertices": bytearray(), "lightmap": bytearray(), "triangles": [], "count": 0,
                                "template": None, "reference": None, "owners": []})
    cones = []          # [{vertices, triangles, count, reference, centroid}]
    worst_mount = 0.0
    for owner, (at, parts) in enumerate(folded):
        lamp_points = [v[0] for part in parts if part.group == "senv" for v in part.vertices]
        if lamp_points:
            entry, mount = structure.nearest(lamp_points)
            if entry is None:
                raise ValueError(f"fixture at {at:#x}: no lit structure triangle near it")
            worst_mount = max(worst_mount, mount)
            lightmap_index, material, tri, records = entry
            lm = [struct.unpack_from("<I2h", data, r) for r in records]
        for part in parts:
            if part.group == "senv":
                key = (lightmap_index, part.shader.index)
                target = body[key]
                if target["template"] is None:
                    target["template"], target["reference"] = material, part.shader_reference_at
                base = target["count"]
                for p, n, b, t, uv in part.vertices:
                    w = _closest_on_triangle(p, *tri)
                    u = sum(w[k] * lm[k][1] for k in range(3))
                    v = sum(w[k] * lm[k][2] for k in range(3))
                    radiosity = lm[max(range(3), key=lambda k: w[k])][0]
                    target["vertices"] += _environment_vertex(p, n, b, t, uv)
                    target["lightmap"] += struct.pack("<I2h", radiosity, round(u), round(v))
                target["triangles"] += [(a + base, b + base, c + base) for a, b, c in part.triangles]
                target["owners"] += [owner] * len(part.triangles)
                target["count"] += len(part.vertices)
            else:
                vertices = bytearray()
                for p, n, b, t, uv in part.vertices:
                    vertices += _environment_vertex(p, n, b, t, uv)
                centroid = tuple(sum(v[0][i] for v in part.vertices) / len(part.vertices) for i in range(3))
                cones.append({"vertices": vertices, "triangles": list(part.triangles), "count": len(part.vertices),
                              "reference": part.shader_reference_at, "centroid": centroid,
                              "owners": [owner] * len(part.triangles),
                              "positions": [v[0] for v in part.vertices]})
    report["worst_mount_distance"] = round(worst_mount, 3)

    walk = tag_walk.walk(xmap)
    rebuild = Rebuild(xmap, walk)
    tags = walk.regions[0]
    bsp_region = walk.regions[region]
    end = bsp_region.size
    first_surface = len(bsp.surfaces_at)
    new_surfaces = bytearray()
    new_triangles = []          # (surface index, world points)

    # the buffer objects: one vertex and one lightmap object a new material, after each table's last
    header = fo
    vertex_count = _i32(data, header + BSP_HEADER_VERTEX_COUNT)
    light_count = _i32(data, header + BSP_HEADER_LIGHT_COUNT)
    vertex_table = _u32(data, header + BSP_HEADER_VERTEX_TABLE) - bsp.base
    light_table = _u32(data, header + BSP_HEADER_LIGHT_TABLE) - bsp.base
    template_object = bytes(data[fo + vertex_table:fo + vertex_table + BUFFER_OBJECT_SIZE])
    new_materials = []          # (lightmap key, element bytes, pointers)
    vertex_objects, light_objects = bytearray(), []
    vertex_object_pointers, light_object_pointers = [], []

    def name_target(reference_at):
        name = _u32(data, reference_at + 4)
        return ("map", 0, name - tags.base)

    def material(template, reference_at, vertices: bytes, lightmap: bytes, count: int, triangles, centroid, points,
                 owners):
        nonlocal new_surfaces
        element, pointers = LA._copy_element(rebuild, walk, region, template.at - fo, LA.MATERIAL_SIZE, data,
                                              template.at)
        # (the shader's reference as the model's part names it)
        element[0:16] = data[reference_at:reference_at + 16]
        pointers = [p for p in pointers if p[0] not in (4,)]
        if _u32(data, reference_at + 4):
            pointers.append([4, name_target(reference_at)])
        first = first_surface + len(new_surfaces) // 6
        for (a, b, c), owner in zip(triangles, owners):
            new_triangles.append((first_surface + len(new_surfaces) // 6, (points[a], points[b], points[c]), owner))
            new_surfaces += struct.pack("<3H", a, b, c)
        struct.pack_into("<hHii", element, LA.MATERIAL_PERMUTATION, 0, 0, first, len(triangles))
        struct.pack_into("<3f", element, MATERIAL_CENTROID, *centroid)
        struct.pack_into("<h", element, LA.MATERIAL_BREAKABLE, -1)
        blob = bytes(vertices) + bytes(lightmap)
        blob += bytes(-len(blob) % 4)
        inserted = rebuild.insert(region, end, blob, alignment=16, why="fixtures fold: vertices")
        report["bytes"] += len(blob)
        struct.pack_into("<hhi", element, G.MATERIAL_VERTICES, G.VERTEX_TYPE_ENVIRONMENT, 0, count)
        struct.pack_into("<hhi", element, G.MATERIAL_LIGHTMAP_VERTICES, G.VERTEX_TYPE_LIGHTMAP, 0,
                         count if lightmap else 0)
        struct.pack_into("<I", element, G.MATERIAL_LIGHTMAP_VERTICES + LA.BUFFER_OFFSET,
                         _u32(element, G.MATERIAL_VERTICES + LA.BUFFER_OFFSET) + count * 32)
        struct.pack_into("<i", element, LA.MATERIAL_UNCOMPRESSED_DATA, 0)
        struct.pack_into("<iI", element, G.MATERIAL_COMPRESSED_DATA, len(vertices) + len(lightmap), 0)
        pointers = [p for p in pointers if p[0] not in (LA.MATERIAL_UNCOMPRESSED_DATA + LA.DATA_ADDRESS,)]
        struct.pack_into("<I", element, LA.MATERIAL_UNCOMPRESSED_DATA + LA.DATA_ADDRESS, 0)
        LA._set_pointer(pointers, G.MATERIAL_COMPRESSED_DATA + LA.DATA_ADDRESS, (inserted, 0))
        # (its buffer objects, each table's next: their Data words at its vertices and lightmap vertices)
        k = len(vertex_objects) // BUFFER_OBJECT_SIZE
        vertex_objects.extend(template_object)
        vertex_object_pointers.append([k * BUFFER_OBJECT_SIZE + 4, (inserted, 0)])
        light_objects.append((inserted, count * 32))
        report["materials"] += 1
        return element, pointers, k

    vertex_insert_holder, light_insert_holder = [], []
    lightmap_elements = []      # (template lightmap element at, bitmap index, [(element, pointers, k)])
    by_page = defaultdict(list)
    for key in sorted(body):
        by_page[key[0]].append(body[key])
    for lightmap_index, targets in sorted(by_page.items()):
        entries = []
        for target in targets:
            points = [struct.unpack_from("<3f", target["vertices"], i * 32) for i in range(target["count"])]
            centroid = tuple(sum(p[i] for p in points) / len(points) for i in range(3))
            entries.append(material(target["template"], target["reference"], target["vertices"], target["lightmap"],
                                    target["count"], target["triangles"], centroid, points, target["owners"]))
        lightmap_elements.append((bsp.lightmaps[lightmap_index], bsp.lightmaps[lightmap_index].bitmap, entries))
    if cones and cones_together:
        # (phase FS's B1: every folded cone of a shader in one material, so a view draws them as one group, sorted by
        # their mean centre: cut tier 1-2, alpha-blended cones that seldom overlap; trim's --trim-fold-cones one)
        joined = {}
        for cone in cones:
            into = joined.get(cone["reference"])
            if into is None:
                joined[cone["reference"]] = dict(cone, vertices=bytearray(cone["vertices"]),
                                                 triangles=list(cone["triangles"]), owners=list(cone["owners"]),
                                                 positions=list(cone["positions"]), centres=[cone["centroid"]])
                continue
            base = into["count"]
            into["vertices"] += cone["vertices"]
            into["triangles"] += [(a + base, b + base, c + base) for a, b, c in cone["triangles"]]
            into["owners"] += cone["owners"]
            into["positions"] += cone["positions"]
            into["centres"].append(cone["centroid"])
            into["count"] += cone["count"]
        cones = list(joined.values())
        for cone in cones:
            cone["centroid"] = tuple(sum(c[i] for c in cone["centres"]) / len(cone["centres"]) for i in range(3))
    if cones:
        template = next((m for l in bsp.lightmaps if l.bitmap < 0 for m in l.materials), None)
        if template is None:
            template = bsp.lightmaps[0].materials[0]
        entries = [material(template, cone["reference"], cone["vertices"], b"", cone["count"], cone["triangles"],
                            cone["centroid"], cone["positions"], cone["owners"]) for cone in cones]
        lightmap_template = next((l for l in bsp.lightmaps if l.bitmap < 0), bsp.lightmaps[-1])
        lightmap_elements.append((lightmap_template, -1, entries))

    # the tables' new objects, each after its table's last
    vertex_insert = rebuild.insert(region, vertex_table + vertex_count * BUFFER_OBJECT_SIZE, bytes(vertex_objects),
                                   vertex_object_pointers, alignment=4, why="fixtures fold: vertex objects")
    light_bytes, light_pointers = bytearray(), []
    for k, (inserted, offset) in enumerate(light_objects):
        light_bytes += template_object
        light_pointers.append([k * BUFFER_OBJECT_SIZE + 4, (inserted, offset)])
    light_insert = rebuild.insert(region, light_table + light_count * BUFFER_OBJECT_SIZE, bytes(light_bytes),
                                  light_pointers, alignment=4, why="fixtures fold: lightmap objects")
    added = len(light_objects)
    rebuild.patch(region, BSP_HEADER_VERTEX_COUNT, struct.pack("<i", vertex_count + added))
    rebuild.patch(region, BSP_HEADER_LIGHT_COUNT, struct.pack("<i", light_count + added))

    # the new lightmaps, after the last
    lightmaps_count, lightmaps_address = struct.unpack_from("<iI", data, bsp.root + LA.SBSP_LIGHTMAPS)
    lightmaps_end = lightmaps_address - bsp.base + lightmaps_count * LA.LIGHTMAP_SIZE
    blob, blob_pointers = bytearray(), []
    for lightmap, bitmap, entries in lightmap_elements:
        materials_blob, materials_pointers = bytearray(), []
        for element, pointers, k in entries:
            base = len(materials_blob)
            LA._set_pointer(pointers, G.MATERIAL_VERTICES + G.BUFFER_OBJECT, (vertex_insert, k * BUFFER_OBJECT_SIZE))
            LA._set_pointer(pointers, G.MATERIAL_LIGHTMAP_VERTICES + G.BUFFER_OBJECT,
                            (light_insert, k * BUFFER_OBJECT_SIZE))
            materials_blob += element
            materials_pointers += [(base + offset, target) for offset, target in pointers]
        materials_insert = rebuild.insert(region, end, bytes(materials_blob), materials_pointers, alignment=4,
                                          why="fixtures fold: materials")
        element, pointers = LA._copy_element(rebuild, walk, region, lightmap.at - fo, LA.LIGHTMAP_SIZE, data,
                                             lightmap.at)
        struct.pack_into("<h", element, 0, bitmap)
        struct.pack_into("<i", element, LA.LIGHTMAP_MATERIALS, len(entries))
        LA._set_pointer(pointers, LA.LIGHTMAP_MATERIALS + 4, (materials_insert, 0))
        at = len(blob)
        blob += element
        blob_pointers += [(at + offset, target) for offset, target in pointers]
    rebuild.insert(region, lightmaps_end, bytes(blob), blob_pointers, alignment=4, why="fixtures fold: lightmaps")
    rebuild.patch(region, bsp.root - fo + LA.SBSP_LIGHTMAPS,
                  struct.pack("<i", lightmaps_count + len(lightmap_elements)))

    # the surfaces, the old ones and the new, as one block anew
    old_surfaces = bytes(data[bsp.surfaces_at[0]:bsp.surfaces_at[0] + first_surface * 6])
    surfaces_blob = old_surfaces + bytes(new_surfaces)
    surfaces_blob += bytes(-len(surfaces_blob) % 4)
    surfaces_insert = rebuild.insert(region, end, surfaces_blob, alignment=4, why="fixtures fold: surfaces")
    rebuild.drop(region, bsp.surfaces_at[0] - fo, first_surface * 6, "fixtures fold: surfaces moved")
    rebuild.patch(region, bsp.root - fo + LA.SBSP_SURFACES,
                  struct.pack("<i", first_surface + len(new_surfaces) // 6))
    rebuild.retarget(region, bsp.root - fo + LA.SBSP_SURFACES + 4, surfaces_insert, 0)
    report["surfaces"] = len(new_surfaces) // 6

    # each new triangle in each cluster one of its corners or its centre is in (a corner inside a wall is in no
    # cluster: a triangle none of whose points is in one takes its fixture's), in a new subcluster of that cluster's,
    # one a fixture, its bounds the fixture's triangles there: the cluster's own subclusters' bounds stay as they were,
    # so the views' tests of them do not change
    found, by_owner = [], defaultdict(set)
    for surface, points, owner in new_triangles:
        centre = tuple(sum(p[i] for p in points) / 3 for i in range(3))
        clusters = {c for c in (structure.cluster_of(p) for p in points + (centre,)) if c is not None and c >= 0}
        found.append(clusters)
        by_owner[owner] |= clusters
    unplaced = 0
    pieces = defaultdict(lambda: {"surfaces": [], "low": [float("inf")] * 3, "high": [float("-inf")] * 3})
    for (surface, points, owner), clusters in zip(new_triangles, found):
        if not clusters:
            clusters = by_owner[owner]
        if not clusters:
            unplaced += 1
            continue
        for cluster in clusters:
            piece = pieces[(cluster, owner)]
            piece["surfaces"].append(surface)
            for i in range(3):
                piece["low"][i] = min(piece["low"][i], min(p[i] for p in points))
                piece["high"][i] = max(piece["high"][i], max(p[i] for p in points))
    report["unplaced_triangles"] = unplaced
    report["unplaced_fixtures"] = sum(1 for owner in range(len(folded)) if not by_owner[owner])
    if unplaced:
        raise ValueError(f"fixtures fold: {unplaced} triangles of {report['unplaced_fixtures']} fixtures in no cluster")
    by_cluster = defaultdict(list)
    for (cluster, owner), piece in sorted(pieces.items()):
        by_cluster[cluster].append(piece)
    for cluster, added in sorted(by_cluster.items()):
        cluster_at = structure.clusters[cluster]
        count, address = struct.unpack_from("<iI", data, cluster_at + LA.CLUSTER_SUBCLUSTERS)
        blob, blob_pointers = bytearray(), []
        for sub_at in structure.subclusters[cluster]:
            element, pointers = LA._copy_element(rebuild, walk, region, sub_at - fo, LA.SUBCLUSTER_SIZE, data, sub_at)
            at = len(blob)
            blob += element
            blob_pointers += [(at + offset, target) for offset, target in pointers]
        for piece in added:
            surfaces = b"".join(struct.pack("<i", s) for s in piece["surfaces"])
            listed = rebuild.insert(region, end, surfaces, alignment=4, why="fixtures fold: surface lists")
            box = [v for i in range(3) for v in (piece["low"][i], piece["high"][i])]
            at = len(blob)
            blob += struct.pack("<6fiII", *box, len(piece["surfaces"]), 0, 0)
            blob_pointers.append((at + LA.SUBCLUSTER_SURFACE_INDICES + 4, (listed, 0)))
        inserted = rebuild.insert(region, end, bytes(blob), blob_pointers, alignment=4,
                                  why="fixtures fold: subclusters")
        if count > 0:
            rebuild.drop(region, address - bsp.base, count * LA.SUBCLUSTER_SIZE, "fixtures fold: subclusters moved")
        rebuild.patch(region, cluster_at - fo + LA.CLUSTER_SUBCLUSTERS, struct.pack("<i", len(blob) // LA.SUBCLUSTER_SIZE))
        rebuild.pointers.add((region, cluster_at - fo + LA.CLUSTER_SUBCLUSTERS + 4))
        rebuild.retarget(region, cluster_at - fo + LA.CLUSTER_SUBCLUSTERS + 4, inserted, 0)
    report["subclusters"] = len(pieces)

    # the placements marked
    for at, _ in folded:
        rebuild.patch(0, at - tags.file_offset + PLACEMENT_UNUSED, struct.pack("<I", FOLD_MARK))
    report["folded"] = len(folded)

    built = rebuild.build(lambda index, size: walk.regions[index].base)
    if len(built.regions[0]) != tags.size:
        raise ValueError(f"the tag data rebuilt is {len(built.regions[0])} bytes, not {tags.size}")
    out = bytearray(data)
    out[tags.file_offset:tags.file_offset + tags.size] = built.regions[0]
    new_bsp = built.regions[region]
    # (the BSP grows: it moves to the file's end; its old bytes are no region's)
    bsp_at = len(out) + (-len(out) % FILE_ALIGNMENT)
    out += bytes(bsp_at - len(out)) + new_bsp
    out += bytes(-len(out) % FILE_ALIGNMENT)
    scenario = xmap.tags[xmap.scenario_index & 0xFFFF]
    reference = xmap.block(scenario.offset + SCENARIO_BSPS, SCENARIO_BSP_SIZE)[0]
    struct.pack_into("<ii", out, reference, bsp_at, len(new_bsp))
    struct.pack_into("<I", out, 8, len(out))
    report["bsp_bytes"] = [bsp_region.size, len(new_bsp)]
    log(f"fixtures fold: {len(folded)} of {len(report['placements'])} light fixtures into the structure: "
        f"{report['materials']} materials, {report['surfaces']} surfaces, BSP {bsp_region.size} -> {len(new_bsp)} "
        f"bytes; the lamps at most {report['worst_mount_distance']} from their wall; {unplaced} triangles in no "
        f"cluster")
    return XboxMap(xmap.path, bytes(out)), report

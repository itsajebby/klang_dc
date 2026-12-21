"""The geometry's checker: every GEOM block of a map decoded back as the
runtime reads it and compared with the Xbox vertices it was made from.

- positions within half the block's grid step on each axis (the bound);
- the structure's base coordinates within half their step; a model's and
  the lightmap's are the Xbox's int16 pairs, exactly;
- normals within an int8's rounding, nodes and weights exactly;
- every triangle drawn exactly once, wound as the Xbox draws it, and each
  structure triangle carrying its own surface (visibility stays per
  surface); no meshlet over 128 vertices, every vertex inside its
  meshlet's sphere;
- strip efficiency: TA vertices a triangle, against the runtime's own
  stripifier (dc_xbox_native.c's environment_strip_build, ported below) for
  the structure and against the Xbox's precompiled strips for the models;
- bytes: the blocks against the Xbox data they replace;
- version 2 (--geom-shared-positions): each meshlet's first position_count
  vertices one a distinct quantised position, the others repeating one of
  them; each strip index's position byte naming the vertex's position, with
  the index byte's end-of-strip bit; and the strips, by Xbox vertex, version
  1's index for index (the same TA vertices in the same order);
- facing (--trim-fp-facing): a marked meshlet's node is every one of its
  vertices' one node (the runtime skins it by that node alone), and only
  first-person parts have marks; the marked meshlets and vertices counted.

    convert_map check-geometry MAP [--json OUT.json] [--geom-shared-positions] [--trim-fp-facing] [--trim-fp-dark]
"""

import json
import math
import struct
from collections import Counter, defaultdict

from . import geometry
from .xbox_map import XboxMap

NORMAL_BOUND = 0.5 / 127.0 + 1e-6


def canonical(triangle) -> tuple:
    a, b, c = triangle
    return min((a, b, c), (b, c, a), (c, a, b))


# ---------- the runtime's stripifier (dc_xbox_native.c, environment_strip_build)

def runtime_strip_vertices(triangles: list) -> int:
    """the TA vertices one pass of the runtime's strip of these triangles
    sends with every triangle visible: each sub-strip a TA strip of its own
    (environment_runs_find), one more where it begins on an odd index"""
    count = len(triangles)
    table = {}
    used = [False] * count
    for t, (a, b, c) in enumerate(triangles):
        if a == b or b == c or c == a:
            used[t] = True
            continue
        for x, y in ((a, b), (b, c), (c, a)):
            table.setdefault((x, y), t)

    def find(x, y):
        t = table.get((x, y))
        return None if t is None or used[t] else t

    free = [0 if used[t] else sum(find(y, x) is not None for x, y in
                                  ((triangles[t][0], triangles[t][1]), (triangles[t][1], triangles[t][2]),
                                   (triangles[t][2], triangles[t][0]))) for t in range(count)]

    def use(t):
        used[t] = True
        a, b, c = triangles[t]
        for x, y in ((a, b), (b, c), (c, a)):
            n = find(y, x)
            if n is not None and free[n]:
                free[n] -= 1

    def third(t, a, b):
        for x in triangles[t]:
            if x != a and x != b:
                return x
        return triangles[t][0]

    def trial_length(b, c):
        p, q, length, seen = b, c, 1, set()
        while True:
            n = find(q, p) if length & 1 else find(p, q)
            if n is None or n in seen:
                return length
            seen.add(n)
            p, q = q, third(n, p, q)
            length += 1

    indices, sub_strips, first_unused = [], [], 0
    while True:
        while first_unused < count and used[first_unused]:
            first_unused += 1
        fewest, start = 4, None
        for candidate in range(first_unused, count):
            if not fewest:
                break
            if not used[candidate] and free[candidate] < fewest:
                fewest, start = free[candidate], candidate
        if start is None:
            break
        corners = triangles[start]
        use(start)
        longest, best = 0, (0, 1, 2)
        for rotation in range(3):
            length = trial_length(corners[(rotation + 1) % 3], corners[(rotation + 2) % 3])
            if length > longest:
                longest, best = length, (rotation, (rotation + 1) % 3, (rotation + 2) % 3)
        a, b, c = (corners[i] for i in best)
        if indices:
            last = indices[-1]
            indices += [last, a]
            if (len(indices) - 1) & 1:
                indices.append(a)
        else:
            indices.append(a)
        begin = len(indices) - 1
        indices += [b, c]
        while True:
            k = len(indices) - 2
            p, q = indices[-2], indices[-1]
            n = find(q, p) if (k - begin) & 1 else find(p, q)
            if n is None:
                break
            use(n)
            indices.append(third(n, p, q))
        sub_strips.append((begin, len(indices) - begin))
    return sum(length + (begin & 1) for begin, length in sub_strips)


# ---------- the checker

def check_block(block) -> dict:
    source, meshlets = block.source, block.meshlets
    header, decoded = geometry.decode(block.data)
    structure = source.kind == geometry.KIND_STRUCTURE
    problems = []
    position_error = uv_error = normal_error = 0.0
    position_bound = header["position_step"] / 2 * (1 + 1e-4) + 1e-6
    uv_bound = header["uv_step"] / 2 * (1 + 1e-4) + 1e-6
    drawn = []
    ta_vertices = 0
    facing = [0, 0]
    pieces = [0, 0, 0]  # (phase G1) meshlets with pieces, pieces, the table's bytes
    if header["meshlets"] != len(meshlets):
        problems.append("meshlet count")
    for number, (meshlet, out) in enumerate(zip(meshlets, decoded)):
        if len(meshlet.vertices) > geometry.MESHLET_VERTICES:
            problems.append(f"a meshlet of {len(meshlet.vertices)} vertices")
        expanded = sum(len(strip) + 1 for strip in meshlet.strips)
        if sum(len(strip) - 2 for strip in meshlet.strips) > geometry.MESHLET_TRIANGLES or \
                expanded > geometry.MESHLET_INDICES:
            problems.append("a meshlet over the runtime's room for triangles or indices")
        if out.strips != meshlet.strips:
            problems.append("a meshlet's strips decode differently")
        for local, x in enumerate(meshlet.vertices):
            p, q = source.positions[x], out.positions[local]
            position_error = max(position_error, *(abs(a - b) for a, b in zip(p, q)))
            if math.dist(q, out.center) > out.radius * (1 + 1e-5) + position_bound * 2:
                problems.append("a vertex outside its meshlet's sphere")
            if structure:
                uv_error = max(uv_error, *(abs(a - b) for a, b in zip(source.uvs[x], out.uvs[local])))
                if tuple(out.lightmap_uvs[local]) != tuple(source.lightmap_uvs[x]):
                    problems.append("a lightmap coordinate differs")
            else:
                for raw, value in zip(source.uvs[x], out.uvs[local]):
                    uv_error = max(uv_error, abs((raw * 2 + 1) / 65535.0 - value))
                if tuple(out.skins[local]) != tuple(source.skins[x]):
                    problems.append("a vertex's nodes or weight differ")
            if source.normals is not None:
                normal_error = max(normal_error, *(abs(a - b) for a, b in zip(source.normals[x], out.normals[local])))
        triangle_index = 0
        for strip in out.strips:
            ta_vertices += len(strip)
            for triangle in geometry.strip_triangles(strip):
                drawn.append((tuple(meshlet.vertices[v] for v in triangle),
                              out.surfaces[triangle_index] if structure else None))
                triangle_index += 1
        if structure and triangle_index != len(out.surfaces):
            problems.append("a meshlet's surfaces don't match its triangles")
        if out.facing_node != meshlet.facing_node:
            problems.append("a meshlet's facing node decodes differently")
        if out.facing_node != geometry.NO_NODE:
            facing[0] += 1
            facing[1] += len(out.positions)
            if structure or not geometry.FIRST_PERSON.search(source.name):
                problems.append("a facing mark outside the first person")
            if any(not (n0 == n1 or weight == 255) or n0 != out.facing_node for n0, n1, weight in out.skins):
                problems.append("a facing meshlet's vertices don't all follow its node")
        if header["version"] == geometry.VERSION_SHARED and structure:
            problems += check_shared(block, number, meshlet, out)
        if structure and out.surfaces:
            if min(out.surfaces) < out.surface_range[0] or max(out.surfaces) > out.surface_range[1]:
                problems.append("a meshlet's surface range doesn't hold its surfaces")
        if structure and "pieces" in header:
            problems += check_pieces(source, header, number, out, pieces)
    dark = [0, 0]
    if header.get("dark"):
        if structure or not geometry.FIRST_PERSON.search(source.name):
            problems.append("a dark table outside the first person")
        elif geometry.FP_DARK:
            problems += geometry.FP_DARK.verify(source.name, decoded, header["dark"], geometry.meshlet_triangles)
        dark = [len(header["dark"]), sum(bin(mask).count("1") for mask in header["dark"].values())]
    sources = [x for meshlet in meshlets for x in meshlet.vertices]
    if structure:
        # (each Xbox vertex a surface names maps to a block vertex made from it)
        named = {x for t in source.triangles for x in t if x < source.vertex_count}   # (not a stand-in's new ones)
        xbox_map = header["xbox_map"]
        if len(xbox_map) != source.vertex_count or any(
                xbox_map[x] >= len(sources) or sources[xbox_map[x]] != x for x in named):
            problems.append("the Xbox vertices' map is wrong")
    else:
        strip = [sources[x] for x in geometry.device_strip(meshlets)]
        if header["strip_length"] != len(strip) or \
                Counter(map(canonical, geometry.strip_triangles(strip))) != Counter(map(canonical, source.triangles)):
            problems.append("the device's strip doesn't draw the part's triangles")
    expected = Counter((canonical(t), source.surfaces[i] if structure else None)
                       for i, t in enumerate(source.triangles))
    got = Counter((canonical(t), s) for t, s in drawn)
    if expected != got:
        missing = sum((expected - got).values())
        extra = sum((got - expected).values())
        problems.append(f"triangles: {missing} missing or wound otherwise, {extra} extra")
    if position_error > position_bound:
        problems.append(f"position error {position_error:.6f} over {position_bound:.6f}")
    if uv_error > (uv_bound if structure else 1e-6):
        problems.append(f"texture coordinate error {uv_error:.7f}")
    if normal_error > NORMAL_BOUND:
        problems.append(f"normal error {normal_error:.5f}")
    # (a model's reference, its Xbox strip, is set by check())
    reference = runtime_strip_vertices(source.triangles) if structure else 0
    return {"name": source.name, "kind": "structure" if structure else "model", "region": source.region,
            "triangles": len(source.triangles), "vertices": source.vertex_count, "meshlets": len(meshlets),
            "block_vertices": header["block_vertices"],
            "ta_vertices": ta_vertices, "reference_ta_vertices": reference, "bytes": len(block.data),
            "xbox_bytes": source.data_size + source.index_size,
            "facing_meshlets": facing[0], "facing_vertices": facing[1], "dark_rows": dark[0], "dark_bits": dark[1],
            "piece_meshlets": pieces[0], "pieces": pieces[1],
            "position_step": header["position_step"], "position_error": position_error,
            "uv_step": header["uv_step"], "uv_error": uv_error, "normal_error": normal_error,
            "problems": problems}


def check_pieces(source, header, number: int, out, pieces: list) -> list:
    """(phase G1) a meshlet's pieces: each a run of whole sub-strips, in
    order, together every triangle; every triangle of a piece of its
    surface's signature (the one its record names); every position its
    strips name within its record's range"""
    problems = []
    rows = header["pieces"][number]
    if not rows:
        return problems
    pieces[0] += 1
    pieces[1] += len(rows)
    if len(rows) > geometry.PIECES_MOST:
        problems.append("a meshlet of more pieces than the runtime's word")
    signatures = (geometry.PIECES or {}).get(source.region, {})
    strips = out.position_strips if out.position_strips is not None else out.strips
    starts, index = {}, 0
    for k, strip in enumerate(strips):
        starts[index] = k
        index += len(strip)
    ends = [row[1] for row in rows[1:]] + [index]
    triangle = 0
    for (surface, first_index, first_triangle, low, high), end in zip(rows, ends):
        if first_index not in starts or (end != index and end not in starts) or end <= first_index:
            problems.append("a piece that is not whole sub-strips in order")
            break
        if first_triangle != triangle:
            problems.append("a piece's first triangle is wrong")
        want = signatures.get(source.first_surface + surface, ("s", surface))
        for strip in strips[starts[first_index]:starts.get(end, len(strips))]:
            for _ in range(len(strip) - 2):
                s = out.surfaces[triangle]
                if signatures.get(source.first_surface + s, ("s", s)) != want:
                    problems.append("a piece's triangle of another signature")
                triangle += 1
            if any(not low <= x < high for x in strip):
                problems.append("a piece's position outside its range")
    if triangle != len(out.surfaces):
        problems.append("the pieces don't hold every triangle")
    return problems


def check_shared(block, number: int, meshlet, out) -> list:
    """a version-2 meshlet's positions (see the module's doc)"""
    data, size = block.data, geometry.decode(block.data)[0]["vertex_size"]
    problems = []
    vertices_at = geometry.MESHLET.unpack_from(data, geometry.HEADER_SIZE + number * geometry.MESHLET_SIZE)[9]
    quantised = [struct.unpack_from("<3h", data, vertices_at + v * size) for v in range(len(meshlet.vertices))]
    count = out.position_count
    if len(set(quantised[:count])) != count or set(quantised[count:]) - set(quantised[:count]):
        problems.append("a meshlet's first vertices aren't one a position")
    if out.position_strips is None or [len(s) for s in out.position_strips] != [len(s) for s in out.strips]:
        return problems + ["a meshlet's position strips don't match its strips"]
    for strip, named in zip(out.strips, out.position_strips):
        for v, p in zip(strip, named):
            if p >= count or quantised[p] != quantised[v] or (v < count and p != v):
                return problems + ["a strip index's position is wrong"]
    return problems


def check(options) -> int:
    xmap = XboxMap(options.source)
    if getattr(options, "trim_fold_fixtures", False):
        from . import fixtures_fold
        xmap, _ = fixtures_fold.fold(xmap)
    if getattr(options, "trim_standins", "off") == "on":
        from . import standins
        standins.STANDINS = standins.load(xmap.name)
        print(f"stand-ins: {len(standins.STANDINS.get('collapses', ()))} collapses")
    if getattr(options, "trim_fp_facing", False):
        from . import fp_pose
        geometry.FP_FACING = fp_pose.typical_eyes(xmap)
    if getattr(options, "trim_fp_dark", False):
        from . import fp_dark
        geometry.FP_DARK = fp_dark.Marker(xmap)
    if getattr(options, "trim_fp_unseen", None):
        from . import fp_unseen
        geometry.FP_UNSEEN = fp_unseen.Unseen(xmap, options.trim_fp_unseen == "on", options.trim_fp_unseen == "count-frames")
    if getattr(options, "trim_geom_pieces", False):
        # (phase G1: the pieces' signatures from the map's own subclusters, without the trim's marks)
        signatures, counts = geometry.subcluster_signatures(xmap)
        geometry.PIECES = {region: by for region, by in signatures.items()
                           if counts[region] <= geometry.PIECES_SURFACES_MOST}
        geometry.PIECES_STATS.clear()
    if getattr(options, "geom_shared_positions", False):
        # (version 2's strips, by Xbox vertex, version 1's index for index)
        geometry.SHARED_POSITIONS = False
        before = [[[meshlet.vertices[x] for x in strip] for meshlet in block.meshlets for strip in meshlet.strips]
                  for block in geometry.blocks_of(xmap)[0]]
        geometry.SHARED_POSITIONS = True
    geometry.PIECES_STATS.clear()
    geometry.MERGE = getattr(options, "trim_meshlet_merge", False)
    geometry.MERGE_STATS.clear()
    blocks, refused = geometry.blocks_of(xmap)
    if geometry.MERGE:
        print(f"meshlet-merge: {geometry.MERGE_STATS}")
    if getattr(options, "geom_shared_positions", False):
        after = [[[meshlet.vertices[x] for x in strip] for meshlet in block.meshlets for strip in meshlet.strips]
                 for block in blocks]
        if before != after:
            print("FAIL version 2's strips are not version 1's")
            return 1
        shared = [block for block in blocks if block.source.kind == geometry.KIND_STRUCTURE]
        wedges = sum(len(m.vertices) for b in shared for m in b.meshlets)
        positions = sum(len(set(m.positions)) for b in shared for m in b.meshlets)
        print(f"version 2: {positions} positions for {wedges} structure vertices ({1 - positions / max(wedges, 1):.1%} "
              f"transformed no more)")
    rows = []
    for block in blocks:
        row = check_block(block)
        if row["kind"] == "model":
            # the Xbox's precompiled strip, one TA strip with its joins
            row["reference_ta_vertices"] = block.source.index_size // 2
        rows.append(row)
    failures = [row for row in rows if row["problems"]]
    for kind in ("structure", "model"):
        mine = [row for row in rows if row["kind"] == kind]
        if not mine:
            continue
        triangles = sum(row["triangles"] for row in mine)
        ta = sum(row["ta_vertices"] for row in mine)
        reference = sum(row["reference_ta_vertices"] for row in mine)
        print(f"{kind}: {len(mine)} blocks, {triangles} triangles, {sum(r['meshlets'] for r in mine)} meshlets; "
              f"TA vertices a triangle {ta / max(triangles, 1):.3f} (the runtime's "
              f"{'stripifier' if kind == 'structure' else 'Xbox strips'}: {reference / max(triangles, 1):.3f}); "
              f"worst position error {max(r['position_error'] for r in mine):.5f} (step "
              f"{max(r['position_step'] for r in mine):.5f}), uv {max(r['uv_error'] for r in mine):.6f}, "
              f"normal {max(r['normal_error'] for r in mine):.4f}")
        print(f"  bytes: blocks {sum(r['bytes'] for r in mine) / 1024:.1f} KB in place of "
              f"{sum(r['xbox_bytes'] for r in mine) / 1024:.1f} KB of Xbox data")
        if geometry.PIECES is not None and kind == "structure":
            stats = geometry.PIECES_STATS
            print(f"  pieces: {sum(r['piece_meshlets'] for r in mine)} meshlets with a table, "
                  f"{sum(r['pieces'] for r in mine)} pieces; the tables {stats.get('table_bytes', 0)} bytes; "
                  f"cut {stats.get('cut', 0)}, one signature {stats.get('whole', 0)}, kept whole "
                  f"{stats.get('kept_most', 0) + stats.get('kept_room', 0)}; strip indices "
                  f"{stats.get('indices_before', 0)} -> {stats.get('indices_after', 0)}")
        if geometry.FP_FACING and kind == "model":
            first_person = [r for r in mine if geometry.FIRST_PERSON.search(r["name"])]
            print(f"  facing: {sum(r['facing_meshlets'] for r in mine)} meshlets marked, "
                  f"{sum(r['facing_vertices'] for r in mine)} of the first person's "
                  f"{sum(r['block_vertices'] for r in first_person)} vertices, "
                  f"{sum(r['meshlets'] for r in first_person)} meshlets")
    if geometry.FP_DARK:
        first_person = [r for r in rows if r["kind"] == "model" and geometry.FIRST_PERSON.search(r["name"])]
        print(f"  dark: {sum(1 for r in first_person if r['dark_rows'])} of {len(first_person)} first-person blocks "
              f"marked, {sum(r['dark_rows'] for r in first_person)} (graph, animation) rows, "
              f"{sum(r['dark_bits'] for r in first_person)} meshlet bits")
    reasons = Counter(source.reason for source in refused)
    for reason, count in reasons.most_common():
        print(f"  no block ({count}): {reason}")
    for row in failures[:20]:
        print(f"FAIL {row['kind']} {row['name']}: {'; '.join(row['problems'][:4])}")
    if options.json:
        options.json.write_text(json.dumps({"blocks": rows, "refused": dict(reasons)}, indent=1))
    print(f"{len(rows) - len(failures)} of {len(rows)} blocks decode within their bounds")
    return 1 if failures else 0

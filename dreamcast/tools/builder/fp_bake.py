#!/usr/bin/env python3
"""The first-person redesigns' atlases baked again from the player's own Xbox map, in plain Python (phase BLD; the maintainer's
pick, 2026-12-02: the textures re-baked from the player's disc by recipe, option B).

fpr2_bake.py's bake (FPR's method: each texel of the redesign's atlas takes the Xbox surface under it, a ray along the
redesign's face normal; there the Xbox's base map and its smooth normal's light), its dilation and halving, then the
recipe's calibration (a 1-view atlas's gain by luminance, a live atlas's linear factor), operation for operation as the
numpy tools do them, so that the builder's atlases are the port's: builder/fp_pack.py proves them byte for byte against
the committed atlases (fp_redesign/*.png) and carries the few texels whose last bit a float's order turned.

What is the player's: the Xbox meshes, their base maps and the idle pose (fpr2_scene.py's scene, from the map). What
is the port's (fp_pack.py's recipes): the designs (positions, texture coordinates, nodes, pieces and their bake
annotations), the bake's options, the calibration's gain tables and factors, and the corrections.

numpy's order is kept where it decides a value: a ray's nearest face (ties to the lowest face, as the face-by-face loop
leaves them), np.add.at's sample order, dilate's eight neighbours' order, halve's four, rint's ties to even; sums over
many faces as numpy's pairwise sum."""

import math
import zlib
import struct
from pathlib import Path

KEY = (-0.45, 0.35, 0.82)
FILL = (0.30, -0.80, -0.30)
WEIGHTS = (0.30, 0.85, 0.30)
STORE = 0.5
REACH = 0.012


# ---------- small vectors

def dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def norm(a):
    return math.sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2])


def unit(a):
    n = norm(a)
    return (a[0] / n, a[1] / n, a[2] / n)


def normalised(a, floor=1e-12):
    n = max(floor, norm(a))
    return (a[0] / n, a[1] / n, a[2] / n)


def rotate(r, v):
    """v @ r.T for a 3x3 r (rows), one vector: numpy's plain sums"""
    return (v[0] * r[0][0] + v[1] * r[0][1] + v[2] * r[0][2], v[0] * r[1][0] + v[1] * r[1][1] + v[2] * r[1][2],
            v[0] * r[2][0] + v[1] * r[2][1] + v[2] * r[2][2])


# (numpy's own order for the bake's products of three terms, measured on the numpy the atlases were baked with (Blender's
# 2.3.4, arm64; builder/fp_fit.py's notes): einsum "ij,ij->i" and "nij,nj->ni" fma(a2, b2, a0 b0) + a1 b1; einsum
# "ij,ijk->ik", "ij,jk->ik" and a product with a C-ordered 3x3 the fused chain a0 b0, then + a1 b1, then + a2 b2; a
# product with a pose's [:3, :3].T the fused chain for each pair of rows and plain sums for an odd last row; a product
# with one vector, plain sums)

def edot(a, b):
    return math.fma(a[2], b[2], a[0] * b[0]) + a[1] * b[1]


def chain(a, b):
    return math.fma(a[2], b[2], math.fma(a[1], b[1], a[0] * b[0]))


def rotate_rows(vectors, m):
    """[v @ m[:3, :3].T for v in vectors], as numpy multiplies the rows together"""
    n = len(vectors)
    rows = (m[0][:3], m[1][:3], m[2][:3])
    out = []
    for i, v in enumerate(vectors):
        if n % 2 and i == n - 1:
            out.append((dot(v, rows[0]), dot(v, rows[1]), dot(v, rows[2])))
        else:
            out.append((chain(v, rows[0]), chain(v, rows[1]), chain(v, rows[2])))
    return out


def weighted(w, a, b, c):
    """einsum("ij,ijk->ik"): w over three points"""
    return tuple(chain(w, (a[j], b[j], c[j])) for j in range(len(a)))


def pairwise_sum(values):
    """numpy's add.reduce over a contiguous float64 vector (pairwise, eight accumulators below 128)"""
    n = len(values)
    if n < 8:
        out = 0.0
        for x in values:
            out += x
        return out if n else 0.0
    if n <= 128:
        r = list(values[:8])
        i = 8
        while i < n - (n % 8):
            for k in range(8):
                r[k] += values[i + k]
            i += 8
        out = ((r[0] + r[1]) + (r[2] + r[3])) + ((r[4] + r[5]) + (r[6] + r[7]))
        while i < n:
            out += values[i]
            i += 1
        return out
    half = n // 2
    half -= half % 8
    return pairwise_sum(values[:half]) + pairwise_sum(values[half:])


KEY_U, FILL_U = unit(KEY), unit(FILL)


def shade_of(n):
    return WEIGHTS[0] + WEIGHTS[1] * max(0.0, dot(n, KEY_U)) + WEIGHTS[2] * max(0.0, dot(n, FILL_U))


# ---------- textures (fpr_bake.load_png: the RGB as floats), PNG out (fpr_bake.write_png)

class Texture:
    __slots__ = ("w", "h", "c", "px")

    def __init__(self, w, h, c, px):
        self.w, self.h, self.c, self.px = w, h, c, px      # px: floats, row-major, c channels


def load_png(path, channels=3):
    from image_diff import read_png
    width, height, ch, rows = read_png(Path(path))
    px = []
    for row in rows:
        row = bytes(row)
        for x in range(width):
            px.extend(float(v) for v in row[x * ch:x * ch + channels])
    return Texture(width, height, channels, px)


def sample(t, u, v):
    """fpr_bake.sample: bilinear, wrapping, v from the top row; the channels as a list"""
    w, h, c, px = t.w, t.h, t.c, t.px
    x = (u % 1.0) * w - 0.5
    y = (v % 1.0) * h - 0.5
    x0 = math.floor(x)
    y0 = math.floor(y)
    fx, fy = x - x0, y - y0
    x0, y0 = x0 % w, y0 % h
    x1, y1 = (x0 + 1) % w, (y0 + 1) % h
    a, b, cc, d = (y0 * w + x0) * c, (y0 * w + x1) * c, (y1 * w + x0) * c, (y1 * w + x1) * c
    gx, gy = 1 - fx, 1 - fy
    return [px[a + k] * gx * gy + px[b + k] * fx * gy + px[cc + k] * gx * fy + px[d + k] * fx * fy for k in range(c)]


def rint(x):
    return float(round(x))


def write_png(path, atlas):
    """atlas: Atlas; clip(rint) to bytes, filter 0, zlib 9 (fpr_bake.write_png)"""
    raw = bytearray()
    w = atlas.w
    for y in range(atlas.h):
        raw.append(0)
        base = y * w * 3
        raw.extend(min(255, max(0, int(round(v)))) for v in atlas.px[base:base + w * 3])

    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF)
    data = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, atlas.h, 8, 2, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(bytes(raw), 9)) + chunk(b"IEND", b""))
    Path(path).write_bytes(data)
    return data


class Atlas:
    """an RGB float image, row-major"""
    __slots__ = ("w", "h", "px")

    def __init__(self, w, h, px=None):
        self.w, self.h, self.px = w, h, px if px is not None else [0.0] * (w * h * 3)


def dilate(atlas, covered, steps=16):
    """fpr_bake.dilate: the islands' edge texels spread outward (each step, an uncovered texel with covered neighbours
    takes their mean, the neighbours summed in fpr_bake's order of the eight)"""
    w, h, px = atlas.w, atlas.h, list(atlas.px)
    cov = bytearray(covered)
    order = ((0, 1), (0, -1), (1, 0), (-1, 0), (1, 1), (1, -1), (-1, 1), (-1, -1))
    # (np.roll(x, d) puts x[i - d] at i: the neighbour read at (y - dy, x - dx), wrapping)
    frontier = set()
    for i in range(w * h):
        if cov[i]:
            y, x = divmod(i, w)
            for dy, dx in order:
                j = ((y + dy) % h) * w + (x + dx) % w
                if not cov[j]:
                    frontier.add(j)
    for _ in range(steps):
        grown = []
        for i in sorted(frontier):
            y, x = divmod(i, w)
            total = [0.0, 0.0, 0.0]
            n = 0.0
            for dy, dx in order:
                j = ((y - dy) % h) * w + (x - dx) % w
                if cov[j]:
                    total[0] += px[3 * j]
                    total[1] += px[3 * j + 1]
                    total[2] += px[3 * j + 2]
                    n += 1.0
                else:
                    total[0] += 0.0
                    total[1] += 0.0
                    total[2] += 0.0
            if n > 0:
                grown.append((i, total[0] / n, total[1] / n, total[2] / n))
        nxt = set()
        for i, r, g, b in grown:
            px[3 * i], px[3 * i + 1], px[3 * i + 2] = r, g, b
        for i, *_ in grown:
            cov[i] = 1
        for i, *_ in grown:
            y, x = divmod(i, w)
            for dy, dx in order:
                j = ((y + dy) % h) * w + (x + dx) % w
                if not cov[j]:
                    nxt.add(j)
        frontier = nxt
    return Atlas(w, h, px)


def halve(atlas):
    """fpr_bake.halve: ((top-left + bottom-left) + top-right) + bottom-right, over 4"""
    w, h, px = atlas.w, atlas.h, atlas.px
    out = []
    for y in range(0, h, 2):
        for x in range(0, w, 2):
            a, b, c, d = (y * w + x) * 3, ((y + 1) * w + x) * 3, (y * w + x + 1) * 3, ((y + 1) * w + x + 1) * 3
            for k in range(3):
                out.append((px[a + k] + px[b + k] + px[c + k] + px[d + k]) / 4.0)
    return Atlas(w // 2, h // 2, out)


def quantise(atlas):
    """write_png then load_png: clip(rint) as floats"""
    return Atlas(atlas.w, atlas.h, [float(min(255, max(0, int(round(v))))) for v in atlas.px])


# ---------- the Xbox side (fpr2_bake.source, from fpr2_scene.py's scene)

def limb(name):
    parts = name.split()
    side = parts[1]
    rest = "".join(parts[2:])
    for finger in ("index", "middle", "ring", "pinky", "thumb"):
        if rest.startswith(finger):
            return f"{side} {finger}"
    return f"{side} arm"


class Source:
    def __init__(self, scene, folder, weapon=None, decal_faces=False):
        """decal_faces: the weapon's alpha-blended decal parts are surfaces the rays may take (fpr2_bake.py before FPR6:
        the sniper rifle's atlases)"""
        textures, index = [], {}
        pos, nor, uvs, skins, tris, tex = [], [], [], [], [], []
        if weapon:
            parts = [p for p in scene["weapons"][weapon]["meshes"]["source"]
                     if p["texture"] and (decal_faces or not p.get("decal"))]
        else:
            parts = scene["arms"]["source"]
        for part in parts:
            if part["texture"] not in index:
                index[part["texture"]] = len(textures)
                textures.append(load_png(Path(folder) / part["texture"]))
            base = len(pos)
            pos += [tuple(p) for p in part["positions"]]
            nor += [tuple(n) for n in part["normals"]]
            uvs += [tuple(u) for u in part["uvs"]]
            skins += [tuple(s) for s in part["skins"]]
            tris += [(base + a, base + b, base + c) for a, b, c in part["triangles"]]
            tex += [index[part["texture"]]] * len(part["triangles"])
        if weapon:
            limb_of_node = list(range(len(scene["weapons"][weapon]["nodes"])))
        else:
            names = scene["arms_nodes"]
            limbs = sorted({limb(n) for n in names if n.startswith("frame l") or n.startswith("frame r")})
            limb_of_node = [limbs.index(limb(n)) if n.split()[1] in ("l", "r") else -1 for n in names]
        self.pos, self.nor, self.uvs, self.skins, self.tris, self.tex = pos, nor, uvs, skins, tris, tex
        self.textures, self.limb_of_node = textures, limb_of_node
        self.n0 = [int(s[0]) for s in skins]


def matrices_of(rows):
    return [m for m in rows]


def skinned(pos, skins, matrices):
    """fpr2_draw.skinned"""
    fallback = next(m for m in matrices if m is not None)
    stack = [m if m is not None else fallback for m in matrices]
    count = len(stack)
    out = []
    for p, s in zip(pos, skins):
        n0, n1, w = int(s[0]), int(s[1]), s[2]
        n0 = n0 if n0 < count else 0
        n1 = n1 if n1 < count else n0
        ma, mb = stack[n0], stack[n1]
        a = [edot(ma[i], p) + ma[i][3] for i in range(3)]
        b = [edot(mb[i], p) + mb[i][3] for i in range(3)]
        out.append(tuple(a[i] * w + b[i] * (1.0 - w) for i in range(3)))
    return out


def posed_normals(nor, n0, matrices):
    """fpr2_bake.posed_normals: each node's vertices turned together"""
    out = [(0.0, 0.0, 0.0)] * len(nor)
    groups = {}
    for i, node in enumerate(n0):
        groups.setdefault(node, []).append(i)
    for node, members in groups.items():
        m = matrices[node] if node < len(matrices) and matrices[node] is not None else None
        if m is None:
            continue
        for i, r in zip(members, rotate_rows([nor[i] for i in members], m)):
            out[i] = r
    return [normalised(v) for v in out]


def mean_shade(src, idle):
    """fpr2_bake.mean_shade"""
    p = skinned(src.pos, src.skins, idle)
    n = posed_normals(src.nor, src.n0, idle)
    sw, w_all = [], []
    for a, b, c in src.tris:
        q = (p[a], p[b], p[c])
        fn = cross(sub(q[1], q[0]), sub(q[2], q[0]))
        centre = tuple((q[0][k] + q[1][k] + q[2][k]) / 3.0 for k in range(3))
        front = edot(fn, centre) < 0 and min(q[0][0], q[1][0], q[2][0]) > 0.01
        sx = [q[i][1] / q[i][0] for i in range(3)]
        sy = [q[i][2] / q[i][0] for i in range(3)]
        inside = any(abs(x) < 0.6 for x in sx) and any(abs(y) < 0.45 for y in sy)
        area = 0.5 * abs((sx[1] - sx[0]) * (sy[2] - sy[0]) - (sx[2] - sx[0]) * (sy[1] - sy[0]))
        m = tuple((n[a][k] + n[b][k] + n[c][k]) / 3.0 for k in range(3))
        s = shade_of(normalised(m, 0.0) if norm(m) else m)
        w = area * front * inside
        w_all.append(w)
        sw.append(s * w)
    total = pairwise_sum(w_all)
    return pairwise_sum(sw) / total if total > 0 else 1.0


# ---------- the design's texels (fpr2_bake.rasterise)

def rasterise(design, size):
    """[(x, y, triangle, (l0, l1, l2))] in fpr2_bake's order: triangle by triangle, rows of the box, x within a row"""
    out = []
    verts = design["vertices"]
    for k, t in enumerate(design["triangles"]):
        a, b, c = ((verts[i]["uv"][0] * size, verts[i]["uv"][1] * size) for i in t["corners"])
        lo = (math.floor(min(min(a[0], b[0]), c[0])), math.floor(min(min(a[1], b[1]), c[1])))
        hi = (math.ceil(max(max(a[0], b[0]), c[0])), math.ceil(max(max(a[1], b[1]), c[1])))
        det = (b[1] - c[1]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[1] - c[1])
        if abs(det) < 1e-9:
            continue
        slack = -0.75 / max(1.0, math.sqrt(abs(det)))
        for gy in range(lo[1], hi[1] + 1):
            py = gy + 0.5
            for gx in range(lo[0], hi[0] + 1):
                px = gx + 0.5
                l0 = ((b[1] - c[1]) * (px - c[0]) + (c[0] - b[0]) * (py - c[1])) / det
                l1 = ((c[1] - a[1]) * (px - c[0]) + (a[0] - c[0]) * (py - c[1])) / det
                l2 = 1 - l0 - l1
                if l0 >= slack and l1 >= slack and l2 >= slack and gx >= 0 and gy >= 0 and gx < size and gy < size:
                    out.append((gx, gy, k, (l0, l1, l2)))
    return out


def section_x(triangles, x):
    """fpr2_arms.section across the plane x = const: the crossing points"""
    out = []
    for i in range(3):
        j = (i + 1) % 3
        for t in triangles:
            a, b = t[i], t[j]
            da, db = a[0] - x, b[0] - x
            if (da < 0) != (db < 0):
                f = da / (da - db)
                out.append((a[0] + (b[0] - a[0]) * f, a[1] + (b[1] - a[1]) * f, a[2] + (b[2] - a[2]) * f))
    return out


def glow_kept(design, src, samples, point, texture_names):
    """fpr2_bake.glow_kept: (outside a sample, banned a face) or (None, None)"""
    import json as _json
    asks = [t.get("glow_under") for t in design["triangles"]]
    if not any(asks):
        return None, None
    outside = [False] * len(samples)
    banned = [False] * len(src.tris)
    centres = [tuple(((src.pos[a][k] + src.pos[b][k] + src.pos[c][k]) / 3.0) * 1000.0 for k in range(3))
               for a, b, c in src.tris]
    keys = [_json.dumps(a, sort_keys=True) if a else None for a in asks]
    for spec in {k for k in keys if k}:
        d = _json.loads(spec)
        if "texture" in d and texture_names and d["texture"] in texture_names:
            ti = texture_names.index(d["texture"])
            for f, t in enumerate(src.tex):
                if t == ti:
                    banned[f] = True
        for box in d.get("boxes", ()):
            for f, ce in enumerate(centres):
                if all(box[k][0] <= ce[k] <= box[k][1] for k in range(3)):
                    banned[f] = True
        mine = [keys[s[2]] == spec for s in samples]
        if not d["nodes"]:
            for i, m in enumerate(mine):
                if m:
                    outside[i] = True
            continue
        cover = [tuple(src.pos[v] for v in t) for t in src.tris if src.n0[t[0]] in d["nodes"]]
        lo = min(min(p[0] for p in t) for t in cover)
        hi = max(max(p[0] for p in t) for t in cover)
        # (np.arange: its length ceil((stop - start) / step), its values start + i * (the second minus the first))
        count = max(0, math.ceil((hi + 1e-4 - lo) / 0.00025))
        delta = (lo + 0.00025) - lo
        grid = [lo + i * delta for i in range(count)]
        margin = d.get("margin", 0.5) / 1000.0
        top = d.get("margin_top", d.get("margin", 0.5)) / 1000.0
        zr = []
        for x in grid:
            pts = section_x(cover, x)
            zr.append((min(p[2] for p in pts) + margin, max(p[2] for p in pts) - top) if pts else (math.nan, math.nan))
        for i, m in enumerate(mine):
            if not m:
                continue
            p = point[i]
            g = min(max(round((p[0] - lo) / 0.00025), 0), len(grid) - 1)
            under = lo <= p[0] <= hi and zr[g][0] <= p[2] <= zr[g][1]
            if not under:
                outside[i] = True
    return outside, banned


class FaceGrid:
    """the Xbox faces by space: a point's candidates, every face within reach of it (a superset; tested in face order)"""

    def __init__(self, src, reach):
        self.cell = 2 * reach
        self.cells = {}
        margin = reach + 0.001
        for f, (a, b, c) in enumerate(src.tris):
            p = (src.pos[a], src.pos[b], src.pos[c])
            lo = [math.floor((min(q[k] for q in p) - margin) / self.cell) for k in range(3)]
            hi = [math.floor((max(q[k] for q in p) + margin) / self.cell) for k in range(3)]
            for x in range(lo[0], hi[0] + 1):
                for y in range(lo[1], hi[1] + 1):
                    for z in range(lo[2], hi[2] + 1):
                        self.cells.setdefault((x, y, z), []).append(f)

    def near(self, p):
        return self.cells.get((math.floor(p[0] / self.cell), math.floor(p[1] / self.cell), math.floor(p[2] / self.cell)), ())


def ray_search_python(n, point, fn, texel_limb, src, face_n, tri_limb, outside, banned, skip_of):
    """the bake's ray search in Python (the C's reference): (best face, its barycentrics) a sample, -1 for none"""
    best_t = [math.inf] * n
    best_face = [-1] * n
    best_bary = [(0.0, 0.0)] * n
    for facing, reach in ((0.25, REACH), (-0.1, 2 * REACH)):
        grid = FaceGrid(src, reach)
        todo = [f < 0 for f in best_face]
        for i in range(n):
            if not todo[i]:
                continue
            p, d, lm = point[i], fn[i], texel_limb[i]
            for f in grid.near(p):
                if outside is not None and banned[f] and outside[i]:
                    continue
                tf = src.tex[f]
                if tf in skip_of and skip_of[tf][i]:
                    continue
                if tri_limb[f] != lm or not dot(d, face_n[f]) > facing:
                    continue
                ia, ib, ic = src.tris[f]
                a = src.pos[ia]
                e1, e2 = sub(src.pos[ib], a), sub(src.pos[ic], a)
                h = cross(d, e2)
                det = dot(h, e1)
                if not abs(det) > 1e-14:
                    continue
                inv = 1.0 / det
                s_ = sub(p, a)
                u = inv * edot(s_, h)
                q = cross(s_, e1)
                v = inv * edot(d, q)
                t = inv * dot(q, e2)
                if u >= -1e-4 and v >= -1e-4 and u + v <= 1 + 1e-4 and abs(t) <= reach and abs(t) < best_t[i]:
                    best_t[i] = abs(t)
                    best_face[i] = f
                    best_bary[i] = (u, v)
    return best_face, best_bary


_rays = None


def ray_search(n, point, fn, texel_limb, src, face_n, tri_limb, outside, banned, skip_of):
    """ray_search_python's, by host/fp_rays.c"""
    global _rays
    import ctypes
    from array import array
    if _rays is None:
        from convert_map import host_tool
        _rays = ctypes.CDLL(str(host_tool.built("fp_rays")))
        _rays.fp_rays_pass.restype = ctypes.c_int
        v, i, d = ctypes.c_void_p, ctypes.c_int, ctypes.c_double
        _rays.fp_rays_pass.argtypes = [i, v, v, v, i, v, v, v, v, v, v, v, i, v, v, d, d, v, v, v, v]
    flat = lambda rows: array("d", [c for r in rows for c in r])
    points, normals, faces_n, positions = flat(point), flat(fn), flat(face_n), flat(src.pos)
    limbs, tris = array("i", texel_limb), array("i", [x for t in src.tris for x in t])
    tex, tri_limbs = array("i", src.tex), array("i", tri_limb)
    outside_b = bytes(bool(x) for x in outside) if outside is not None else None
    banned_b = bytes(bool(x) for x in banned) if outside is not None else None
    skip_tex = array("i", list(skip_of))
    skip_flags = bytes(bool(x) for k in skip_of for x in skip_of[k])
    best_face = array("i", [-1] * n)
    best_t, best_u, best_v = array("d", [math.inf] * n), array("d", [0.0] * n), array("d", [0.0] * n)
    address = lambda a: a.buffer_info()[0] if len(a) else None
    for facing, reach in ((0.25, REACH), (-0.1, 2 * REACH)):
        if _rays.fp_rays_pass(ctypes.c_int(n), address(points), address(normals), address(limbs), ctypes.c_int(len(src.tris)),
                              address(tris), address(tex), address(tri_limbs), address(faces_n), address(positions),
                              outside_b, banned_b, ctypes.c_int(len(skip_tex)), address(skip_tex), skip_flags or None,
                              ctypes.c_double(facing), ctypes.c_double(reach), address(best_face), address(best_t),
                              address(best_u), address(best_v)):
            raise MemoryError("fp_rays_pass")
    return list(best_face), [(u, v) if f >= 0 else (0.0, 0.0) for f, u, v in zip(best_face, best_u, best_v)]


def bake(design, src, idle, size, source_textures=None, texture_names=None, decal_parts=None, bake_skip=True):
    """fpr2_bake.bake: (atlas, covered); bake_skip False: the design's bake_skip pieces as an older bake ignored them"""
    verts = design["vertices"]
    vp = [tuple(v["position"]) for v in verts]
    vnode = [int(v["skin"][0]) for v in verts]
    rt = [tuple(t["corners"]) for t in design["triangles"]]
    samples = rasterise(design, size)
    n = len(samples)
    point, fn, texel_limb, bb = [], [], [], []
    for x, y, k, bary in samples:
        c0, c1, c2 = (vp[i] for i in rt[k])
        b = [min(max(v, 0.0), 1.0) for v in bary]
        s = b[0] + b[1] + b[2]
        w = (b[0] / s, b[1] / s, b[2] / s)
        bb.append(w)
        point.append(weighted(w, c0, c1, c2))
        fn.append(normalised(cross(sub(c1, c0), sub(c2, c0))))
        texel_limb.append(src.limb_of_node[vnode[rt[k][0]]])
    face_n = []
    for a, b, c in src.tris:
        face_n.append(normalised(cross(sub(src.pos[b], src.pos[a]), sub(src.pos[c], src.pos[a]))))
    tri_limb = [src.limb_of_node[src.n0[t[0]]] for t in src.tris]
    best_t = [math.inf] * n
    best_face = [-1] * n
    best_bary = [(0.0, 0.0)] * n
    outside, banned = glow_kept(design, src, samples, point, texture_names)
    skips = [t.get("bake_skip") if bake_skip else None for t in design["triangles"]]
    skip_of = {}
    for name in {nm for s in skips if s for nm in s}:
        if texture_names and name in texture_names:
            skip_of[texture_names.index(name)] = [bool(skips[s[2]]) and name in skips[s[2]] for s in samples]
    # (the ray search: host/fp_rays.c, the loop below's doubles in its order; ray_search_python is its reference)
    best_face, best_bary = ray_search(n, point, fn, texel_limb, src, face_n, tri_limb, outside, banned, skip_of)
    vertex_limb = [src.limb_of_node[x] for x in src.n0]
    first_face = {}
    for f, t in enumerate(src.tris):
        for j in t:
            first_face.setdefault(j, f)
    for i in range(n):
        if best_face[i] >= 0:
            continue
        lm = texel_limb[i]
        cand = [j for j in range(len(src.pos)) if vertex_limb[j] == lm and dot(src.nor[j], fn[i]) > 0.0]
        if not cand:
            cand = [j for j in range(len(src.pos)) if vertex_limb[j] == lm]
        p = point[i]
        # (the nearest, the first of equals: min keeps the first; cand is in order)
        j = min(cand, key=lambda j: norm(sub(src.pos[j], p)))
        f = first_face[j]
        corner = list(src.tris[f]).index(j)
        best_face[i] = f
        best_bary[i] = ((1.0 if corner == 1 else 0.0), (1.0 if corner == 2 else 0.0))
    colour, shade, tns, by_node = [], [1.0] * n, [], {}
    for i in range(n):
        f = best_face[i]
        w1, w2 = best_bary[i]
        w0 = 1 - w1 - w2
        ia, ib, ic = src.tris[f]
        ua, ub, uc = src.uvs[ia], src.uvs[ib], src.uvs[ic]
        tu = ua[0] * w0 + ub[0] * w1 + uc[0] * w2
        tv = ua[1] * w0 + ub[1] * w1 + uc[1] * w2
        colour.append(sample(src.textures[src.tex[f]], tu, tv))
        na, nb, nc = src.nor[ia], src.nor[ib], src.nor[ic]
        tns.append(normalised(tuple(na[k] * w0 + nb[k] * w1 + nc[k] * w2 for k in range(3))))
        by_node.setdefault(src.n0[ia], []).append(i)
    # (fpr2_bake: for each node in np.unique's order, its samples' normals turned together)
    for node in sorted(by_node):
        if idle[node] is None:
            continue
        members = by_node[node]
        for i, r in zip(members, rotate_rows([tns[i] for i in members], idle[node])):
            shade[i] = shade_of(r)
    sourced = [k for k, t in enumerate(design["triangles"]) if "source" in t]
    if sourced and source_textures is not None:
        by_tri = {}
        for i, s in enumerate(samples):
            by_tri.setdefault(s[2], []).append(i)
        for k in sourced:
            st = design["triangles"][k]["source"]
            m = idle[vnode[rt[k][0]]]
            members = by_tri.get(k, [])
            sns = []
            for i in members:
                w = bb[i]
                su, sv = weighted(w, *st["uv"])
                colour[i] = sample(source_textures[st["texture"]], su, sv)
                sns.append(normalised(weighted(w, *st["normal"])))
            if m is not None:
                for i, r in zip(members, rotate_rows(sns, m)):
                    shade[i] = shade_of(r)
    if decal_parts:
        lay_decals(colour, point, fn, [vnode[rt[s[2]][0]] for s in samples], decal_parts)
    lit = [k for k, t in enumerate(design["triangles"]) if t.get("light")]
    if lit:
        def fn_of(k):
            a, b, c = (vp[i] for i in rt[k])
            return normalised(cross(sub(b, a), sub(c, a)))
        corners_at = {}
        for k in lit:
            for c in design["triangles"][k]["corners"]:
                corners_at.setdefault(tuple(round(x, 6) for x in vp[c]), []).append(k)
        smooth = {}
        for k in lit:
            t = design["triangles"][k]
            if t["light"] != "smooth":
                continue
            own = fn_of(k)
            for c in t["corners"]:
                acc = (0.0, 0.0, 0.0)
                for j in corners_at[tuple(round(x, 6) for x in vp[c])]:
                    nj = fn_of(j)
                    if dot(nj, own) > 0.5:
                        acc = (acc[0] + nj[0], acc[1] + nj[1], acc[2] + nj[2])
                smooth[(k, c)] = normalised(acc)
        by_tri = {}
        for i, s in enumerate(samples):
            by_tri.setdefault(s[2], []).append(i)
        for k in lit:
            t = design["triangles"][k]
            m = idle[vnode[rt[k][0]]]
            members = by_tri.get(k, [])
            if not members:
                continue
            if t["light"] == "smooth":
                ns = [smooth[(k, c)] for c in t["corners"]]
                # (bb[m] @ ns: a C-ordered 3x3, the fused chain)
                sns = [normalised(weighted(bb[i], ns[0], ns[1], ns[2])) for i in members]
            else:
                sns = [fn_of(k)] * len(members)
            if m is not None:
                for i, r in zip(members, rotate_rows(sns, m)):
                    shade[i] = shade_of(r)
    store = STORE
    if "normal" in verts[0]:
        vn = [tuple(v["normal"]) for v in verts]
        dns, by_texel_node = [], {}
        for i, (x, y, k, bary) in enumerate(samples):
            a, b, c = (vn[j] for j in rt[k])
            dns.append(normalised(weighted(bb[i], a, b, c)))
            by_texel_node.setdefault(vnode[rt[k][0]], []).append(i)
        smooth_s = [1.0] * n
        for node in sorted(by_texel_node):
            if idle[node] is None:
                continue
            members = by_texel_node[node]
            for i, r in zip(members, rotate_rows([dns[i] for i in members], idle[node])):
                smooth_s[i] = shade_of(r)
        shade = [min(max(shade[i] / max(smooth_s[i], 1e-3), 0.6), 1.4) for i in range(n)]
        store = 1.0
    else:
        mean = mean_shade(src, idle)
        shade = [s / mean for s in shade]
    atlas = Atlas(size, size)
    count = [0.0] * (size * size)
    px = atlas.px
    for i, (x, y, k, bary) in enumerate(samples):
        j = y * size + x
        c = colour[i]
        px[3 * j] += c[0] * shade[i] * store
        px[3 * j + 1] += c[1] * shade[i] * store
        px[3 * j + 2] += c[2] * shade[i] * store
        count[j] += 1.0
    covered = bytearray(1 if c > 0 else 0 for c in count)
    for j in range(size * size):
        if count[j] > 0:
            px[3 * j] /= count[j]
            px[3 * j + 1] /= count[j]
            px[3 * j + 2] /= count[j]
    return atlas, covered


def lay_decals(colour, point, fn, texel_node, decal_parts, reach=0.003):
    """fpr2_bake.lay_decals (each decal face over the texels under it, blended by its alpha), face by face"""
    for pos, uvs, tris, nodes, rgba in decal_parts:
        for f, (ia, ib, ic) in enumerate(tris):
            a, b, c = pos[ia], pos[ib], pos[ic]
            e1, e2 = sub(b, a), sub(c, a)
            nrm = normalised(cross(e1, e2))
            for i in range(len(point)):
                if texel_node[i] != nodes[f] or not dot(fn[i], nrm) > 0.25:
                    continue
                d = fn[i]
                h = cross(d, e2)
                det = dot(h, e1)
                if not abs(det) > 1e-14:
                    continue
                inv = 1.0 / det
                s_ = sub(point[i], a)
                u = inv * edot(s_, h)
                q = cross(s_, e1)
                v = inv * edot(d, q)
                t = inv * dot(q, e2)
                if u >= 0 and v >= 0 and u + v <= 1 and abs(t) <= reach:
                    w0 = 1 - u - v
                    tu = uvs[ia][0] * w0 + uvs[ib][0] * u + uvs[ic][0] * v
                    tv = uvs[ia][1] * w0 + uvs[ib][1] * u + uvs[ic][1] * v
                    texel = sample(rgba, tu, tv)
                    alpha = texel[3] / 255.0
                    colour[i] = [colour[i][k] * (1 - alpha) + texel[k] * alpha for k in range(3)]


def decals(scene, folder, weapon):
    """fpr2_bake.decals: [(positions, uvs, triangles, node a triangle, RGBA texture)]"""
    out = []
    for part in scene["weapons"][weapon]["meshes"]["source"]:
        if part.get("decal"):
            rgb = load_png(Path(folder) / part["texture"])
            alpha = load_png(Path(folder) / part["decal"], channels=1)
            px = []
            for i in range(rgb.w * rgb.h):
                px.extend(rgb.px[3 * i:3 * i + 3])
                px.append(alpha.px[i])
            tris = [tuple(t) for t in part["triangles"]]
            out.append(([tuple(p) for p in part["positions"]], [tuple(u) for u in part["uvs"]], tris,
                        [part["skins"][t[0]][0] for t in tris], Texture(rgb.w, rgb.h, 4, px)))
    return out


# ---------- the recipe: an atlas from its design and the player's scene (builder/fp/recipes.json; fp_pack.py)

def lum_keys(atlas, key):
    """each texel's gain key: "lumsum" the channels' sum (an integer, the atlas quantised); "l601/N" the BT.601
    luminance's bin of width 1/N"""
    px = atlas.px
    if key == "lumsum":
        return [int(px[3 * i] + px[3 * i + 1] + px[3 * i + 2]) for i in range(atlas.w * atlas.h)]
    n = int(key.split("/")[1])
    return [math.floor((px[3 * i] * 0.299 + px[3 * i + 1] * 0.587 + px[3 * i + 2] * 0.114) * n) for i in range(atlas.w * atlas.h)]


def piece_texels(design, names, height, width, grow=True):
    """fpr2_calibrate.piece_texels: the texels the named pieces' triangles cover (PIECE@+z: the faces turned that way)"""
    mask = bytearray(height * width)
    vertices = design["vertices"]
    wanted = {}
    for name in names:
        piece, _, facing = name.partition("@")
        wanted[piece] = (("+-".index(facing[0]), "xyz".index(facing[1])) if facing else None)
    for t in design["triangles"]:
        if t.get("piece") not in wanted:
            continue
        if wanted[t["piece"]]:
            sign, axis = wanted[t["piece"]]
            p = [vertices[c]["position"] for c in t["corners"]]
            n = cross(sub(p[1], p[0]), sub(p[2], p[0]))
            if (1 - 2 * sign) * n[axis] < 0.7 * norm(n):
                continue
        q = [(vertices[c]["uv"][0] * width, vertices[c]["uv"][1] * height) for c in t["corners"]]
        x0, y0 = math.floor(min(a[0] for a in q)), math.floor(min(a[1] for a in q))
        x1, y1 = math.ceil(max(a[0] for a in q)) + 1, math.ceil(max(a[1] for a in q)) + 1
        d = (q[1][0] - q[0][0]) * (q[2][1] - q[0][1]) - (q[2][0] - q[0][0]) * (q[1][1] - q[0][1])
        if abs(d) < 1e-9:
            continue
        for y in range(max(y0, 0), min(y1, height)):
            sy = y + 0.5
            for x in range(max(x0, 0), min(x1, width)):
                sx = x + 0.5
                a = ((q[1][0] - sx) * (q[2][1] - sy) - (q[2][0] - sx) * (q[1][1] - sy)) / d
                b = ((q[2][0] - sx) * (q[0][1] - sy) - (q[0][0] - sx) * (q[2][1] - sy)) / d
                if a >= -0.02 and b >= -0.02 and 1 - a - b >= -0.02:
                    mask[y * width + x] = 1
    if not grow:
        return mask
    grown = bytearray(mask)
    # (fpr2_calibrate: shifted copies, no wrap: grown[1:] |= mask[:-1] ...)
    for y in range(height):
        for x in range(width):
            i = y * width + x
            if (y > 0 and mask[i - width]) or (y < height - 1 and mask[i + width]) or \
                    (x > 0 and mask[i - 1]) or (x < width - 1 and mask[i + 1]):
                grown[i] = 1
    return grown


def pieces_mask(design, names, size, grow):
    """the texels the bake's rasteriser gives the named pieces (keep_screen.py's), grown by one texel all round (wrapping:
    np.roll)"""
    mask = bytearray(size * size)
    for x, y, k, _ in rasterise(design, size):
        if design["triangles"][k].get("piece") in names:
            mask[y * size + x] = 1
    if not grow:
        return mask
    grown = bytearray(mask)
    for y in range(size):
        for x in range(size):
            if mask[y * size + x]:
                for dy in (-1, 0, 1):
                    for dx in (-1, 0, 1):
                        grown[((y + dy) % size) * size + (x + dx) % size] = 1
    return grown


def region_mask(design, spec, size):
    """a recipe's region: {"pieces": [...], "kind": "calibrate" (fpr2_calibrate's --piece-curve: the named texels grown,
    less every other piece's grown) | "keep" (keep_screen.py's: the rasteriser's texels grown, wrapping)}"""
    if spec["kind"] == "keep":
        return pieces_mask(design, set(spec["pieces"]), size, True)
    mask = piece_texels(design, set(spec["pieces"]), size, size)
    others = {t.get("piece") for t in design["triangles"]} - {n.partition("@")[0] for n in spec["pieces"]}
    other = piece_texels(design, others, size, size)
    return bytearray(1 if m and not o else 0 for m, o in zip(mask, other))


def gain(atlas, design, step):
    """the calibration's gain: x = clip(x * g, 0, 255), g from the step's tables (by key) or its factor"""
    w = atlas.w
    if "factor" in step:
        f = step["factor"]
        return Atlas(w, atlas.h, [min(max(v * f, 0.0), 255.0) for v in atlas.px])
    keys = lum_keys(atlas, step["key"])
    regions = [(region_mask(design, r["region"], w) if r.get("region") else None,
                {int(k): v for k, v in r.get("table", {}).items()}, r.get("factor")) for r in step["tables"]]
    px, out = atlas.px, []
    for i, k in enumerate(keys):
        g = 1.0
        for mask, table, factor in regions:
            if mask is None or mask[i]:
                g = factor if factor is not None else table.get(k, 1.0)
        out.extend((min(max(px[3 * i] * g, 0.0), 255.0), min(max(px[3 * i + 1] * g, 0.0), 255.0),
                    min(max(px[3 * i + 2] * g, 0.0), 255.0)))
    return Atlas(w, atlas.h, out)


def run(recipe, design, scene, folder, size_out, until_gain=False):
    """an atlas (quantised, before corrections) from its recipe's steps; until_gain: (the atlas the first gain step
    takes, the steps after it) for fp_fit.py"""
    model = recipe.get("model")
    src = Source(scene, folder, model, decal_faces=recipe.get("decals") == "ray")
    idle = scene["weapons"][model]["poses"]["weapon"]["idle"] if model else \
        scene["weapons"][recipe.get("idle_weapon", "assault rifle")]["poses"]["arms"]["idle"]
    texture_names = None
    if model:
        texture_names = []
        for part in scene["weapons"][model]["meshes"]["source"]:
            if part["texture"] and part["texture"] not in texture_names:
                texture_names.append(part["texture"])
    names = {t["source"]["texture"] for t in design["triangles"] if "source" in t}
    source_textures = {n: load_png(Path(folder) / n) for n in names}
    decal_parts = decals(scene, folder, model) if model and recipe.get("decals") == "lay" else None
    atlas, covered = bake(design, src, idle, recipe["bake"], source_textures, texture_names, decal_parts,
                          bake_skip=recipe.get("bake_skip", True))
    atlas = dilate(atlas, covered, 16)
    for step in recipe["steps"]:
        kind = step["do"] if isinstance(step, dict) else step
        if kind == "quantise":
            atlas = quantise(atlas)
        elif kind == "halve":
            atlas = halve(atlas)
        elif kind == "export":
            while atlas.w > size_out:
                atlas = halve(atlas)
            atlas = quantise(atlas)
        elif kind == "gain":
            if until_gain:
                return atlas, recipe["steps"][recipe["steps"].index(step) + 1:]
            atlas = gain(atlas, design, step)
        else:
            raise ValueError(f"fp_bake: unknown step {kind}")
    return quantise(atlas)


def correct(atlas, corrections):
    """the carried corrections: [(texel, channel, delta)]"""
    px = list(atlas.px)
    for i, c, d in corrections:
        px[3 * i + c] += d
    return Atlas(atlas.w, atlas.h, px)

"""The first person's triangles that no animation frame ever shows (phase FPS,
an internal note; FPR's fpr_seen.py found the
idea on the redesigned rifle).

Every first-person weapon and the arms, at each of their levels (today's mesh,
the quarter-view mesh, the 3-4-view mesh), is drawn through the player's eye in
every pose fp_dark.py's proof uses (each state animation's frames, the
midpoints between ticks, the overlays' mixtures: fp_dark.pose_orientations)
into a buffer of nearest depths. A triangle is *seen* when, in any pose, a
sample of it is the nearest or within a hair of it. The rest (facing away
under the draw's cull, hidden behind other triangles, or outside the view in
every pose) are never shown, and the converter leaves them out of the block
(geometry.py's blocks_of; the meshlets are rebuilt from what is left).

Conservative on every side (a triangle is left out only when no sample of it
is seen):
- the weapon and the arms are drawn in the one buffer under the weapon's own
  graph, each level of the weapon with the arms' same level;
- the view is the widest a player has: tangents 0.72 across and 0.55 up (20%
  wider than the window's frustum, fp_dark.py's planes), sampled three times a
  640 x 480 pixel each way (so every 640 x 480 pixel centre is a sample point;
  a 320 x 240 view's lie between samples, so a candidate's coverage is dilated
  by half a sample);
- a triangle facing away is dropped only by a margin (the same 2% of the
  grazing angle as fp_dark.AWAY_COSINE), and only from a part whose shader is
  one-sided; a two-sided shader's parts are drawn from behind too;
- only opaque, one-sided or two-sided, shader_model parts hide anything: a
  transparent shader, an alpha-blended decal and a part whose base map has a
  texel under the alpha reference (0x7F) with the shader alpha tested do not;
- a triangle is hidden only when a nearer surface covers it by more than 1% of
  its distance;
- a triangle with a corner nearer than 1 cm to the eye, or a vertex whose node
  the pose lacks, counts as seen.

The rasteriser is C (compiled on first use with the system compiler).
"""

import ctypes
import hashlib
import math
import os
import struct
import subprocess
import tempfile
from array import array
from collections import defaultdict

from . import fp_dark, fp_pose, results, xbox_bitmaps

# the sample grid (module docstring): the 640 x 480 window plus the margin for 0.72 x 0.55
SAMPLES = 3
MARGIN_X, MARGIN_Y = 67, 56
HALF_TANGENT = 0.5951764074782533           # tan(35 degrees) x 0.85, across 4:3
HIDDEN_BY = 0.01                            # a nearer surface hides a triangle by more than this share of its distance
NEAR = 0.01
MODEL_BASE_MAP = 164                        # shader_model's base map reference
ALPHA_REFERENCE = 0x7F

C_SOURCE = r"""
#include <math.h>
#include <string.h>

#define SS %(SS)d
#define BW ((640 + 2 * %(MX)d) * SS)
#define BH ((480 + 2 * %(MY)d) * SS)
#define FOCAL (320.0f / %(HT)sf)
#define MAXV 20000
#define MAXT 40000

static float zbuf[BW * BH];
static float cam[MAXV][3], scr[MAXV][3];
static unsigned char bad[MAXV], near_[MAXV];

typedef struct { int x0, y0, x1, y1; } rect;

/* a triangle's samples: area, the inside distances and the depth plane */
typedef struct { float u0, v0, z0, gx, gy, a[3], b[3], c[3], sign; int x0, y0, x1, y1; } tri_t;

static int setup(tri_t *t, const float *p0, const float *p1, const float *p2, rect r)
{
	float area = (p1[0] - p0[0]) * (p2[1] - p0[1]) - (p2[0] - p0[0]) * (p1[1] - p0[1]);
	const float *p[3] = { p0, p1, p2 };
	float minu = p0[0], maxu = p0[0], minv = p0[1], maxv = p0[1];
	int k;
	if (fabsf(area) < 1e-6f) return 0;
	for (k = 1; k < 3; k++) {
		if (p[k][0] < minu) minu = p[k][0];
		if (p[k][0] > maxu) maxu = p[k][0];
		if (p[k][1] < minv) minv = p[k][1];
		if (p[k][1] > maxv) maxv = p[k][1];
	}
	t->x0 = (int)floorf(minu - 1.0f); t->x1 = (int)ceilf(maxu + 1.0f);
	t->y0 = (int)floorf(minv - 1.0f); t->y1 = (int)ceilf(maxv + 1.0f);
	if (t->x0 < r.x0) t->x0 = r.x0;
	if (t->y0 < r.y0) t->y0 = r.y0;
	if (t->x1 > r.x1) t->x1 = r.x1;
	if (t->y1 > r.y1) t->y1 = r.y1;
	if (t->x0 > t->x1 || t->y0 > t->y1) return 0;
	t->sign = area > 0 ? 1.0f : -1.0f;
	for (k = 0; k < 3; k++) {
		const float *a = p[k], *b = p[(k + 1) %% 3];
		float dx = b[0] - a[0], dy = b[1] - a[1], len = sqrtf(dx * dx + dy * dy);
		if (len < 1e-9f) return 0;
		/* distance inside = sign * ((b - a) x (q - a)) / len */
		t->a[k] = -t->sign * dy / len;
		t->b[k] = t->sign * dx / len;
		t->c[k] = -(t->a[k] * a[0] + t->b[k] * a[1]);
	}
	t->u0 = p0[0]; t->v0 = p0[1]; t->z0 = p0[2];
	t->gx = ((p1[2] - p0[2]) * (p2[1] - p0[1]) - (p2[2] - p0[2]) * (p1[1] - p0[1])) / area;
	t->gy = ((p2[2] - p0[2]) * (p1[0] - p0[0]) - (p1[2] - p0[2]) * (p2[0] - p0[0])) / area;
	return 1;
}

static inline int inside(const tri_t *t, float x, float y, float tol)
{
	return t->a[0] * x + t->b[0] * y + t->c[0] >= -tol && t->a[1] * x + t->b[1] * y + t->c[1] >= -tol &&
		t->a[2] * x + t->b[2] * y + t->c[2] >= -tol;
}

/* seen: bytes a triangle, updated. flags: bit 0 the triangle hides what is behind it (opaque), bit 1 both sides
count (two-sided or transparent). skin: node 0, node 1, weight a vertex. mats: 12 floats a node (a 3 x 3 with the
scale folded, row by row, then the translation). valid: a byte a node. Returns the triangles newly seen, or -1 */
int fps_pose(int nv, const float *pos, const int *skin, int nn, const float *mats, const unsigned char *valid,
	int nt, const int *tri, const unsigned char *flags, unsigned char *seen, unsigned char *faced)
{
	int v, t, found = 0, any = 0;
	rect all, r;
	if (nv > MAXV || nt > MAXT) return -1;
	all.x0 = 0; all.y0 = 0; all.x1 = BW - 1; all.y1 = BH - 1;
	for (v = 0; v < nv; v++) {
		int n0 = skin[3 * v], n1 = skin[3 * v + 1], w = skin[3 * v + 2];
		float a[3], b[3], s;
		const float *p = pos + 3 * v, *m;
		bad[v] = 0;
		if (n0 < 0 || n0 >= nn || !valid[n0]) { bad[v] = 1; continue; }
		m = mats + 12 * n0;
		a[0] = m[0] * p[0] + m[1] * p[1] + m[2] * p[2] + m[9];
		a[1] = m[3] * p[0] + m[4] * p[1] + m[5] * p[2] + m[10];
		a[2] = m[6] * p[0] + m[7] * p[1] + m[8] * p[2] + m[11];
		if (n1 != n0 && w != 255) {
			if (n1 < 0 || n1 >= nn || !valid[n1]) { bad[v] = 1; continue; }
			m = mats + 12 * n1;
			b[0] = m[0] * p[0] + m[1] * p[1] + m[2] * p[2] + m[9];
			b[1] = m[3] * p[0] + m[4] * p[1] + m[5] * p[2] + m[10];
			b[2] = m[6] * p[0] + m[7] * p[1] + m[8] * p[2] + m[11];
			s = w / 255.0f;
			a[0] = a[0] * s + b[0] * (1.0f - s);
			a[1] = a[1] * s + b[1] * (1.0f - s);
			a[2] = a[2] * s + b[2] * (1.0f - s);
		}
		cam[v][0] = a[0]; cam[v][1] = a[1]; cam[v][2] = a[2];
		near_[v] = a[0] < %(NEAR)sf;
		if (!near_[v]) {
			scr[v][0] = (320.0f - FOCAL * a[1] / a[0] + %(MX)d) * SS;
			scr[v][1] = (240.0f - FOCAL * a[2] / a[0] + %(MY)d) * SS;
			scr[v][2] = 1.0f / a[0];
		}
	}
	/* the candidates' rectangle, and the ones decided without drawing */
	r.x0 = BW; r.y0 = BH; r.x1 = -1; r.y1 = -1;
	for (t = 0; t < nt; t++) {
		int a = tri[3 * t], b = tri[3 * t + 1], c = tri[3 * t + 2];
		float *ca, *cb, *cc, nx, ny, nz, triple, len;
		float minu, maxu, minv, maxv;
		if (seen[t]) continue;
		if (bad[a] || bad[b] || bad[c] || near_[a] || near_[b] || near_[c]) { seen[t] = 1; found++; continue; }
		ca = cam[a]; cb = cam[b]; cc = cam[c];
		nx = (cb[1] - ca[1]) * (cc[2] - ca[2]) - (cb[2] - ca[2]) * (cc[1] - ca[1]);
		ny = (cb[2] - ca[2]) * (cc[0] - ca[0]) - (cb[0] - ca[0]) * (cc[2] - ca[2]);
		nz = (cb[0] - ca[0]) * (cc[1] - ca[1]) - (cb[1] - ca[1]) * (cc[0] - ca[0]);
		triple = nx * ca[0] + ny * ca[1] + nz * ca[2];
		len = sqrtf((nx * nx + ny * ny + nz * nz) * (ca[0] * ca[0] + ca[1] * ca[1] + ca[2] * ca[2]));
		if (!(flags[t] & 2) && triple < -0.02f * len) continue;
		faced[t] = 1;
		minu = maxu = scr[a][0]; minv = maxv = scr[a][1];
		if (scr[b][0] < minu) minu = scr[b][0]; if (scr[b][0] > maxu) maxu = scr[b][0];
		if (scr[c][0] < minu) minu = scr[c][0]; if (scr[c][0] > maxu) maxu = scr[c][0];
		if (scr[b][1] < minv) minv = scr[b][1]; if (scr[b][1] > maxv) maxv = scr[b][1];
		if (scr[c][1] < minv) minv = scr[c][1]; if (scr[c][1] > maxv) maxv = scr[c][1];
		if (maxu < 0 || minv > BH || minu > BW || maxv < 0) continue;
		if ((int)minu - 1 < r.x0) r.x0 = (int)minu - 1;
		if ((int)minv - 1 < r.y0) r.y0 = (int)minv - 1;
		if ((int)maxu + 2 > r.x1) r.x1 = (int)maxu + 2;
		if ((int)maxv + 2 > r.y1) r.y1 = (int)maxv + 2;
		any = 1;
	}
	if (!any) return found;
	if (r.x0 < 0) r.x0 = 0;
	if (r.y0 < 0) r.y0 = 0;
	if (r.x1 > BW - 1) r.x1 = BW - 1;
	if (r.y1 > BH - 1) r.y1 = BH - 1;
	{
		int y;
		for (y = r.y0; y <= r.y1; y++) memset(&zbuf[y * BW + r.x0], 0, (r.x1 - r.x0 + 1) * sizeof(float));
	}
	/* the depth of every surface that hides: facing the eye (or two-sided), exactly covered samples */
	for (t = 0; t < nt; t++) {
		int a = tri[3 * t], b = tri[3 * t + 1], c = tri[3 * t + 2];
		float *ca, *cb, *cc, nx, ny, nz, triple;
		tri_t T;
		int x, y;
		if (!(flags[t] & 1)) continue;
		if (bad[a] || bad[b] || bad[c] || near_[a] || near_[b] || near_[c]) continue;
		ca = cam[a]; cb = cam[b]; cc = cam[c];
		if (!(flags[t] & 2)) {
			nx = (cb[1] - ca[1]) * (cc[2] - ca[2]) - (cb[2] - ca[2]) * (cc[1] - ca[1]);
			ny = (cb[2] - ca[2]) * (cc[0] - ca[0]) - (cb[0] - ca[0]) * (cc[2] - ca[2]);
			nz = (cb[0] - ca[0]) * (cc[1] - ca[1]) - (cb[1] - ca[1]) * (cc[0] - ca[0]);
			triple = nx * ca[0] + ny * ca[1] + nz * ca[2];
			if (triple < 0.0f) continue;
		}
		if (!setup(&T, scr[a], scr[b], scr[c], r)) continue;
		for (y = T.y0; y <= T.y1; y++)
			for (x = T.x0; x <= T.x1; x++) {
				float px = x + 0.5f, py = y + 0.5f, z;
				if (!inside(&T, px, py, 1e-4f)) continue;
				z = T.z0 + T.gx * (px - T.u0) + T.gy * (py - T.v0);
				if (z > zbuf[y * BW + x]) zbuf[y * BW + x] = z;
			}
	}
	/* the candidates: seen when a sample (the coverage dilated by half a sample) is nearest or nearly */
	for (t = 0; t < nt; t++) {
		int a = tri[3 * t], b = tri[3 * t + 1], c = tri[3 * t + 2];
		float *ca, *cb, *cc, nx, ny, nz, triple, len;
		tri_t T;
		int x, y, hit = 0;
		if (seen[t]) continue;
		ca = cam[a]; cb = cam[b]; cc = cam[c];
		nx = (cb[1] - ca[1]) * (cc[2] - ca[2]) - (cb[2] - ca[2]) * (cc[1] - ca[1]);
		ny = (cb[2] - ca[2]) * (cc[0] - ca[0]) - (cb[0] - ca[0]) * (cc[2] - ca[2]);
		nz = (cb[0] - ca[0]) * (cc[1] - ca[1]) - (cb[1] - ca[1]) * (cc[0] - ca[0]);
		triple = nx * ca[0] + ny * ca[1] + nz * ca[2];
		len = sqrtf((nx * nx + ny * ny + nz * nz) * (ca[0] * ca[0] + ca[1] * ca[1] + ca[2] * ca[2]));
		if (!(flags[t] & 2) && triple < -0.02f * len) continue;
		if (!setup(&T, scr[a], scr[b], scr[c], r)) continue;
		for (y = T.y0; y <= T.y1 && !hit; y++)
			for (x = T.x0; x <= T.x1; x++) {
				float px = x + 0.5f, py = y + 0.5f, z;
				if (!inside(&T, px, py, 0.5f)) continue;
				z = T.z0 + T.gx * (px - T.u0) + T.gy * (py - T.v0);
				if (z >= zbuf[y * BW + x] * (1.0f - %(HIDE)sf)) { hit = 1; break; }
			}
		if (hit) { seen[t] = 1; found++; }
	}
	return found;
}
"""

_library = None


# port: (phase BLD) no fused multiply-adds: the rasteriser's floats decide which faces are never seen, and clang on arm64
# fuses by default where gcc on x86-64 does not (a map's first person differed by 2.4 KB): every system the same
FLAGS = ["-O2", "-ffp-contract=off"]


def source_text() -> tuple:
    """(the library's name, its C source): the flags are in the source, so a build with others is another library"""
    source = f"/* cc {' '.join(FLAGS)} */\n" + C_SOURCE % {"SS": SAMPLES, "MX": MARGIN_X, "MY": MARGIN_Y,
                                                            "HT": repr(HALF_TANGENT), "NEAR": repr(NEAR),
                                                            "HIDE": repr(HIDDEN_BY)}
    return f"fps_{hashlib.sha1(source.encode()).hexdigest()[:12]}", source


def library():
    global _library
    if _library is None:
        name, source = source_text()
        digest = name[len("fps_"):]
        directory = os.path.join(tempfile.gettempdir(), "halo_fp_unseen")
        os.makedirs(directory, exist_ok=True)
        path = os.path.join(directory, f"fps_{digest}.so")
        if not os.path.exists(path):
            c_path = os.path.join(directory, f"fps_{digest}.c")
            with open(c_path, "w") as handle:
                handle.write(source)
            subprocess.run(["cc", *FLAGS, "-shared", "-fPIC", "-o", path + ".tmp", c_path, "-lm"], check=True)
            os.replace(path + ".tmp", path)
        lib = ctypes.CDLL(path)
        lib.fps_pose.restype = ctypes.c_int
        lib.fps_pose.argtypes = [ctypes.c_int, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_int, ctypes.c_void_p,
                                 ctypes.c_void_p, ctypes.c_int, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p]
        _library = lib
    return _library


def address(buffer) -> int:
    return buffer.buffer_info()[0]




# ---------- the scene: the parts of a weapon's level and the arms' same level

class Scene:
    """the vertices and triangles of several models' parts in one buffer, the first model's nodes first"""

    def __init__(self, models: list):
        """models: [(sources, node count, materials a source)] in the order of their nodes"""
        self.pos, self.skin, self.tri, self.flags = array("f"), array("i"), array("i"), array("B")
        self.ranges = []                # (model number, source, first triangle)
        self.node_count = sum(count for _, count, _ in models)
        base_node, base_vertex = 0, 0
        for number, (sources, count, material_of) in enumerate(models):
            for source in sources:
                self.ranges.append((number, source, len(self.tri) // 3))
                for x, y, z in source.positions:
                    self.pos.extend((x, y, z))
                for n0, n1, weight in source.skins:
                    self.skin.extend((base_node + n0, base_node + n1, weight))
                opaque, two_sided = material_of(source)
                for a, b, c in source.triangles:
                    self.tri.extend((base_vertex + a, base_vertex + b, base_vertex + c))
                    self.flags.append((1 if opaque else 0) | (2 if two_sided or not opaque else 0))
                base_vertex += len(source.positions)
            base_node += count
        self.vertex_count = base_vertex
        self.triangle_count = len(self.tri) // 3
        self.seen = array("B", bytes(self.triangle_count))
        self.faced = array("B", bytes(self.triangle_count))
        self.poses = 0

    def run(self, mats: array, valid: array) -> int:
        self.poses += 1
        return library().fps_pose(self.vertex_count, address(self.pos), address(self.skin), self.node_count,
                                  address(mats), address(valid), self.triangle_count, address(self.tri),
                                  address(self.flags), address(self.seen), address(self.faced))


def flat_matrices(models: list) -> tuple:
    """(12 floats a node, a validity byte a node) for the model-node matrices (fp_pose's tuples or None) of each
    model in turn"""
    mats, valid = array("f"), array("B")
    for matrices in models:
        for m in matrices:
            if m is None:
                mats.extend((0.0,) * 12)
                valid.append(0)
                continue
            s, f, l, u, t = m
            mats.extend((s * f[0], s * l[0], s * u[0], s * f[1], s * l[1], s * u[1], s * f[2], s * l[2], s * u[2],
                         t[0], t[1], t[2]))
            valid.append(1)
    return mats, valid


# ---------- what hides: the part's shader

class Materials:
    """each part's (hides what is behind it, both sides count) from its shader_model: a transparent shader and an
    alpha-blended decal hide nothing; an alpha-tested one only where its base map has no texel under the reference"""

    def __init__(self, xmap):
        self.xmap = xmap
        self.bitmaps = {}
        for bitmap in xbox_bitmaps.bitmaps_of(xmap):
            self.bitmaps.setdefault(bitmap.tag_index, bitmap)
        self.solid = {}

    def base_map_solid(self, shader) -> bool:
        if shader.index not in self.solid:
            ok = False
            tag = fp_pose.reference(self.xmap, shader.offset + MODEL_BASE_MAP)
            bitmap = self.bitmaps.get(tag.index) if tag else None
            if bitmap is not None and not bitmap.problem(len(self.xmap.data)):
                _, _, texels = xbox_bitmaps.decode_level(self.xmap.data, bitmap, 0)
                ok = all((t >> 24) > ALPHA_REFERENCE for t in texels)
            self.solid[shader.index] = ok
        return self.solid[shader.index]

    def of(self, source) -> tuple:
        shader = source.shader
        if shader is None or geometry_group(shader) != "soso":
            return (False, True)
        flags = struct.unpack_from("<H", self.xmap.data, shader.offset + 0x28)[0]
        two_sided = bool(flags & 2)
        if flags & 8:                           # an alpha-blended decal
            return (False, True)
        if flags & 4:                           # not alpha tested
            return (True, two_sided)
        return (self.base_map_solid(shader), two_sided)


def geometry_group(shader) -> str:
    from . import geometry
    return geometry.group_name(shader.group)


# ---------- the converter's hook

class Unseen:
    """convert --trim-fp-unseen: each first-person model's levels, the triangles no pose shows, left out of the
    sources (apply) or only counted"""

    def __init__(self, xmap, apply: bool = True, frames_only: bool = False, only_redesign: bool = False):
        self.xmap = xmap
        self.apply = apply
        # (phase FPR, --trim-fp-redesign: only the redesigned weapons' parts are cut, the arms drawn with them as they
        # hide; the other weapons are not drawn)
        self.only_redesign = only_redesign
        # (a diagnostic, count-frames: each state animation's frames alone, as FPR's fpr_seen.py drew them)
        self.frames_only = frames_only
        self.marker = fp_dark.Marker(xmap)
        self.materials = Materials(xmap)
        self.rows = []                  # one per (model, role, part): the counts
        self.poses = 0

    def node_count(self, name: str) -> int:
        return len(fp_pose.model_nodes(self.xmap, self.marker.models[name]))

    @staticmethod
    def roles(levels: dict) -> dict:
        """a model's geometries by role. Added geometries (keys ("a", offset), in the order they were added): the
        quarter-view mesh first, then the 3-4-view one when there is one; the original is today's"""
        original = sorted(k for k in levels if k[0] == "g")
        added = sorted(k for k in levels if k[0] == "a")
        out = {}
        if original:
            out["today"] = original[0]
        if added:
            out["quarter"] = added[0]
        if len(added) > 1:
            out["eighth"] = added[-1]
        return out

    def process(self, groups: dict) -> None:
        """groups: {("model", name): [sources]} as blocks_of builds it"""
        models = {}
        for (kind, name), sources in groups.items():
            if kind != "model" or name not in self.marker.models or not fp_pose.FIRST_PERSON.search(name):
                continue
            levels = defaultdict(list)
            for source in sources:
                if source.skins is not None and source.geometry is not None and \
                        not (isinstance(source.extra, dict) and "twin_of" in source.extra):
                    levels[source.geometry].append(source)
            if levels:
                # (phase FPR: the trim names each added geometry's level where the order alone does not tell it, a
                # redesigned weapon's 1-view variant being an added geometry too: tiers.py's far_geometry)
                named = {}
                for key, found in levels.items():
                    level = next((source.extra.get("level") for source in found
                                  if isinstance(source.extra, dict) and source.extra.get("level")), None)
                    if level:
                        named[level] = key
                roles = self.roles(levels)
                if named:
                    roles = dict({"today": roles["today"]} if "today" in roles and "today" not in named else {},
                                 **named)
                models[name] = {role: levels[key] for role, key in roles.items()}
        arms = next((name for name in models if name in self.marker.arms), None)
        if self.only_redesign:
            models = {name: by_role for name, by_role in models.items() if name == arms or any(
                isinstance(source.extra, dict) and source.extra.get("redesign")
                for sources in by_role.values() for source in sources)}
        scenes = {}                     # (weapon model, role) -> Scene
        for name, by_role in models.items():
            if name in self.marker.arms or not any(model == name for model, _ in self.marker.rigs):
                continue
            for role, sources in by_role.items():
                parts = [(sources, self.node_count(name), self.materials.of)]
                if arms and role in models[arms]:
                    parts.append((models[arms][role], self.node_count(arms), self.materials.of))
                scenes[(name, role)] = Scene(parts)
        for name in {name for name, _ in scenes}:
            for model, rig in self.marker.rigs:
                if model == name:
                    self.run_rig(rig, name, arms, {role: s for (n, role), s in scenes.items() if n == name})
        self.collect(models, scenes, arms)

    def run_rig(self, rig, name: str, arms, scenes: dict) -> None:
        # (phase BLD: carried, keyed to the scenes' buffers and seen-so-far, the models' nodes and the rig's animations;
        # results.py)
        roles = sorted(scenes)
        k = results.key("fp_unseen", fp_dark.CODE, results.code(__file__), source_text()[1], name, arms, self.frames_only,
                        rig.fingerprint(), fp_pose.model_nodes(self.xmap, self.marker.models[name]),
                        fp_pose.model_nodes(self.xmap, self.marker.models[arms]) if arms else None,
                        [[role, scenes[role].node_count, scenes[role].pos.tobytes(), scenes[role].skin.tobytes(),
                          scenes[role].tri.tobytes(), scenes[role].flags.tobytes(), scenes[role].seen.tobytes(),
                          scenes[role].faced.tobytes()] for role in roles])
        found = results.get("fp_unseen", k)
        if found is not None:
            poses, by_role = found
            for role in roles:
                seen, faced = by_role[role]
                scenes[role].seen = array("B", bytes.fromhex(seen))
                scenes[role].faced = array("B", bytes.fromhex(faced))
            self.poses += poses
            return
        before = self.poses
        self.run_rig_search(rig, name, arms, scenes)
        results.put("fp_unseen", k, [self.poses - before, {role: [scenes[role].seen.tobytes().hex(),
                                                                  scenes[role].faced.tobytes().hex()] for role in roles}])

    def run_rig_search(self, rig, name: str, arms, scenes: dict) -> None:
        weapon_rig = fp_dark.ModelRig(rig, fp_pose.model_nodes(self.xmap, self.marker.models[name]))
        arms_rig = fp_dark.ModelRig(rig, fp_pose.model_nodes(self.xmap, self.marker.models[arms])) if arms else None
        for animation in self.marker.states(rig):
            poses = rig.base_orientations(animation) if self.frames_only else fp_dark.pose_orientations(rig, animation)
            for orientations in poses:
                graph = rig.matrices(orientations)
                weapon = weapon_rig.node_matrices(graph)
                both = [weapon] + ([arms_rig.node_matrices(graph)] if arms_rig else [])
                with_arms = flat_matrices(both)
                alone = flat_matrices([weapon]) if arms_rig else with_arms
                for scene in scenes.values():
                    scene.run(*(with_arms if scene.node_count == with_arms[1].buffer_info()[1] else alone))
                self.poses += 1

    def collect(self, models: dict, scenes: dict, arms) -> None:
        """the unseen triangles counted and (apply) left out of the sources. The arms' triangle is seen when any
        weapon's scene sees it"""
        arms_seen = {}                  # (role, id of source) -> list of flags
        weapon_seen = {}
        for (name, role), scene in scenes.items():
            bounds = [first for _, _, first in scene.ranges] + [scene.triangle_count]
            for k, (number, source, first) in enumerate(scene.ranges):
                count = len(source.triangles)
                seen = list(scene.seen[first:first + count])
                faced = list(scene.faced[first:first + count])
                if name in self.marker.arms or number == 1:
                    old = arms_seen.get((role, id(source)))
                    if old is None:
                        arms_seen[(role, id(source))] = [seen, faced, source, name]
                    else:
                        old[0] = [a | b for a, b in zip(old[0], seen)]
                        old[1] = [a | b for a, b in zip(old[1], faced)]
                else:
                    weapon_seen[(name, role, id(source))] = (seen, faced, source)
        for (name, role, _), (seen, faced, source) in weapon_seen.items():
            self.apply_to(name, role, source, seen, faced)
        for (role, _), (seen, faced, source, name) in arms_seen.items():
            self.apply_to(arms, role, source, seen, faced)

    def apply_to(self, name: str, role: str, source, seen: list, faced: list) -> None:
        triangles = source.triangles
        before_vertices = len({v for t in triangles for v in t})
        kept = [t for t, s in zip(triangles, seen) if s]
        after_vertices = len({v for t in kept for v in t})
        away = sum(1 for s, f in zip(seen, faced) if not s and not f)
        self.rows.append({"model": name, "role": role, "part": source.element, "triangles": len(triangles),
                          "kept": len(kept), "away": away, "hidden": len(triangles) - len(kept) - away,
                          "vertices": before_vertices, "vertices_kept": after_vertices,
                          "material": list(self.materials.of(source))})
        if self.apply and (not self.only_redesign or (isinstance(source.extra, dict) and source.extra.get("redesign"))):
            source.triangles = kept

    def summary(self) -> str:
        totals = defaultdict(lambda: [0, 0, 0, 0, 0, 0])
        for row in self.rows:
            t = totals[row["role"]]
            for k, key in enumerate(("triangles", "kept", "away", "hidden", "vertices", "vertices_kept")):
                t[k] += row[key]
        lines = [f"fp-unseen: {self.poses} poses"]
        for role, t in totals.items():
            lines.append(f"  {role}: {t[0]} triangles, {t[0] - t[1]} never seen ({t[2]} facing away in every pose, "
                         f"{t[3]} hidden or outside the view), vertices {t[4]} -> {t[5]}")
        return "\n".join(lines)

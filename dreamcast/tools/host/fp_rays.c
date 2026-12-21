/* The first-person atlas bake's ray search (builder/fp_bake.py's bake: each texel's point cast along its face's normal
into the Xbox weapon's faces, the nearest hit within reach) in C (phase BLD: 70% of the atlases' 21 CPU-minutes). The
same doubles in the same order as the Python (its sums left to right, its edot's fused multiply-add, the faces of a
cell in face order, the first of equal distances kept), proved atlas by atlas (fp_pack.py check); a shared library
loaded by ctypes (convert_map/host_tool.py), built without contraction. */

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

struct entry { int64_t x, y, z; int face; };

static int entry_order(const void *a, const void *b)
{
	const struct entry *p = a, *q = b;
	if (p->x != q->x) return p->x < q->x ? -1 : 1;
	if (p->y != q->y) return p->y < q->y ? -1 : 1;
	if (p->z != q->z) return p->z < q->z ? -1 : 1;
	return p->face < q->face ? -1 : p->face > q->face;
}

static double dot(const double *a, const double *b)
{
	return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static double edot(const double *a, const double *b)
{
	return fma(a[2], b[2], a[0] * b[0]) + a[1] * b[1];
}

static void cross(const double *a, const double *b, double *out)
{
	out[0] = a[1] * b[2] - a[2] * b[1];
	out[1] = a[2] * b[0] - a[0] * b[2];
	out[2] = a[0] * b[1] - a[1] * b[0];
}

static void sub(const double *a, const double *b, double *out)
{
	out[0] = a[0] - b[0];
	out[1] = a[1] - b[1];
	out[2] = a[2] - b[2];
}

/* one pass (facing, reach) over the samples not yet found: FaceGrid's cells, then each sample's candidates.
skip: skip_count textures (skip_tex) each with n flags (skip_flags, row by row); outside (n) and banned (faces) or NULL */
int fp_rays_pass(int n, const double *point, const double *fn, const int *texel_limb,
	int faces, const int *tris, const int *tex, const int *tri_limb, const double *face_n, const double *pos,
	const uint8_t *outside, const uint8_t *banned, int skip_count, const int *skip_tex, const uint8_t *skip_flags,
	double facing, double reach, int *best_face, double *best_t, double *best_u, double *best_v)
{
	double cell = 2 * reach, margin = reach + 0.001;
	struct entry *entries = NULL;
	size_t count = 0, room = 0;
	uint8_t *todo = malloc((size_t)n + 1);
	int f, i, k;
	if (!todo)
		return -1;
	for (f = 0; f < faces; f++)
	{
		const double *p[3] = { pos + 3 * tris[3 * f], pos + 3 * tris[3 * f + 1], pos + 3 * tris[3 * f + 2] };
		int64_t lo[3], hi[3], x, y, z;
		for (k = 0; k < 3; k++)
		{
			double low = p[0][k], high = p[0][k];
			if (p[1][k] < low) low = p[1][k];
			if (p[2][k] < low) low = p[2][k];
			if (p[1][k] > high) high = p[1][k];
			if (p[2][k] > high) high = p[2][k];
			lo[k] = (int64_t)floor((low - margin) / cell);
			hi[k] = (int64_t)floor((high + margin) / cell);
		}
		for (x = lo[0]; x <= hi[0]; x++)
			for (y = lo[1]; y <= hi[1]; y++)
				for (z = lo[2]; z <= hi[2]; z++)
				{
					if (count == room)
					{
						room = room ? room * 2 : 4096;
						entries = realloc(entries, room * sizeof(*entries));
						if (!entries)
							return -1;
					}
					entries[count].x = x, entries[count].y = y, entries[count].z = z, entries[count].face = f;
					count++;
				}
	}
	qsort(entries, count, sizeof(*entries), entry_order);
	for (i = 0; i < n; i++)
		todo[i] = best_face[i] < 0;
	for (i = 0; i < n; i++)
	{
		const double *pt = point + 3 * i, *d = fn + 3 * i;
		struct entry key;
		size_t lo = 0, hi = count, at;
		if (!todo[i])
			continue;
		key.x = (int64_t)floor(pt[0] / cell);
		key.y = (int64_t)floor(pt[1] / cell);
		key.z = (int64_t)floor(pt[2] / cell);
		key.face = -1;
		while (lo < hi)
		{
			size_t mid = (lo + hi) / 2;
			if (entry_order(&entries[mid], &key) < 0)
				lo = mid + 1;
			else
				hi = mid;
		}
		for (at = lo; at < count && entries[at].x == key.x && entries[at].y == key.y && entries[at].z == key.z; at++)
		{
			const double *a;
			double e1[3], e2[3], h[3], s[3], q[3], det, inverse, u, v, t;
			int skipped = 0;
			f = entries[at].face;
			if (outside && banned[f] && outside[i])
				continue;
			for (k = 0; k < skip_count; k++)
				if (skip_tex[k] == tex[f])
				{
					skipped = skip_flags[(size_t)k * n + i];
					break;
				}
			if (skipped)
				continue;
			if (tri_limb[f] != texel_limb[i] || !(dot(d, face_n + 3 * f) > facing))
				continue;
			a = pos + 3 * tris[3 * f];
			sub(pos + 3 * tris[3 * f + 1], a, e1);
			sub(pos + 3 * tris[3 * f + 2], a, e2);
			cross(d, e2, h);
			det = dot(h, e1);
			if (!(fabs(det) > 1e-14))
				continue;
			inverse = 1.0 / det;
			sub(pt, a, s);
			u = inverse * edot(s, h);
			cross(s, e1, q);
			v = inverse * edot(d, q);
			t = inverse * dot(q, e2);
			if (u >= -1e-4 && v >= -1e-4 && u + v <= 1 + 1e-4 && fabs(t) <= reach && fabs(t) < best_t[i])
			{
				best_t[i] = fabs(t);
				best_face[i] = f;
				best_u[i] = u;
				best_v[i] = v;
			}
		}
	}
	free(entries);
	free(todo);
	return 0;
}

/* hv_prove.c (phases HV and HV1): a conservative proof that a set of target triangles is hidden from every point of an
axis box by the opaque structure, and the bake of a map's visibility sets per cell (an internal note,
an internal note). Portable C99 and POSIX (fork, wait): macOS, Linux, WSL2.

  hv_prove OCCLUDERS.bin  < queries  > answers           (the prototype's query mode: HV1's self-check)
  hv_prove --bake OCCLUDERS.bin TARGETS.bin FLOORS.bin OUT.bin [options]   (the bake: see bake_main)

The prover is the prototype's (v9) argument; HV1 made it faster without changing an answer (the 82 failing leaves and
Damnation's 4,083 replay queries answer bit for bit as v9): each edge's stamp made once a prove, the dead per-face work
gone, a sheet with no free edge stamping a pixel passing it at once, an edge out of reach skipped whole. HV_FAST (the
bake's mode) stops a prove at its first failing pixel: the same answer, other reason counts. HV1b (design section 10)
loosens four steps that were stricter than the argument, each a switch: back faces in E with sign -1 (g_back), the sweep
cut to the edge's plane's strip (g_plane), a boundary edge counted once (g_once), a failed triangle proven again only
over its failing pixels (g_clip); with all four off (HV_BACK=0 HV_PLANE=0 HV_ONCE=0 HV_CLIP=0) the answers are v9's.

OCCLUDERS.bin: int32 n, then n records of 9 float32 (a triangle's corners, wound as drawn: the front is the side the
winding's normal points away from) and 3 int32 (its corners' welded position numbers).

A query line: "Q lox loy loz hix hiy hiz M x0 y0 z0 x1 ... (9M floats)". The answer line: "R CODE N_E N_FREE PX\n":
CODE 1 hidden (proven), 2 hidden (every target triangle faces away from the whole box), 0 not proven, with a reason
code 3 the targets behind or too wide from the box's centre, 4 a free edge within the box's reach, 5 the count short.

The proof (an internal note, section 2):
- E: the opaque triangles whose plane has the whole box strictly in front and every target vertex strictly behind.
  A segment from a box point to a target point crosses each E plane once, front to back, between its ends.
- From the box's centre a, N(a,x) = the E triangles the segment [a,x] crosses. It changes, as x or a moves, only where
  the segment passes a free edge of E (an edge no other E triangle shares; two E triangles that share an edge both face
  every box point, so they cannot fold over each other).
- Moving a to any box point p (|p-a| <= delta), a free edge point e at distance r from a can only be crossed by the
  swept segments if its direction from a is within asin(delta/r) of x's (the stamp). Within one pixel, N can also
  change across a free edge's own projection (K0).
- Hidden if, at every pixel q of the targets' projection, N_centre(q) - K0(q) - Kd(q) >= 1. */
/* HV_BAKE_VERSION: bumped whenever a change would alter a bake's output (its sets or its sub-boxes). The HVIS plug-in's
bake cache is keyed by the bake's inputs, its options and this number, not by this file's text, so a change that leaves
the output alone (a comment, a faster path proven to give the same sets) keeps the baked maps. */
#define HV_BAKE_VERSION 3      /* 2: a separating face needs every target behind it (a whole-set proof could cover a target by its own face);
                                  3: HV1b's proof (back faces in E, the sweep by the edge's plane, an edge counted once, target splits by the
                                  failing pixels; design section 10) */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

typedef struct { double p[3][3]; int id[3]; double f[3]; double d; double lo[3], hi[3]; } Tri;

static Tri *tris; static int ntris;
static int *grid_start, *grid_items; static int gnx, gny, gnz; static double glo[3], gcell = 2.0;
static int *stamp; static int query_id;
static int prove_id;     /* (each prove's number: the per-prove caches' stamp) */

static double dot(const double *a, const double *b) { return a[0]*b[0] + a[1]*b[1] + a[2]*b[2]; }
static void sub(double *o, const double *a, const double *b) { o[0]=a[0]-b[0]; o[1]=a[1]-b[1]; o[2]=a[2]-b[2]; }
static void cross(double *o, const double *a, const double *b)
{ o[0]=a[1]*b[2]-a[2]*b[1]; o[1]=a[2]*b[0]-a[0]*b[2]; o[2]=a[0]*b[1]-a[1]*b[0]; }
static void norm(double *a) { double l = sqrt(dot(a,a)); if (l > 0) { a[0]/=l; a[1]/=l; a[2]/=l; } }

static void load(const char *path)
{
	FILE *f = fopen(path, "rb"); int32_t n; float v[9]; int32_t ids[3]; int i, k, c;
	double hi[3];
	if (!f || fread(&n, 4, 1, f) != 1) { fprintf(stderr, "bad occluders\n"); exit(2); }
	ntris = n; tris = calloc(n, sizeof(Tri));
	for (k = 0; k < 3; k++) { glo[k] = 1e30; hi[k] = -1e30; }
	for (i = 0; i < n; i++) {
		Tri *t = &tris[i]; double e1[3], e2[3];
		if (fread(v, 4, 9, f) != 9 || fread(ids, 4, 3, f) != 3) { fprintf(stderr, "short\n"); exit(2); }
		for (c = 0; c < 3; c++) { for (k = 0; k < 3; k++) t->p[c][k] = v[c*3+k]; t->id[c] = ids[c]; }
		sub(e1, t->p[1], t->p[0]); sub(e2, t->p[2], t->p[0]); cross(t->f, e1, e2);
		t->f[0] = -t->f[0]; t->f[1] = -t->f[1]; t->f[2] = -t->f[2]; norm(t->f);
		t->d = dot(t->f, t->p[0]);
		for (k = 0; k < 3; k++) {
			t->lo[k] = fmin(t->p[0][k], fmin(t->p[1][k], t->p[2][k]));
			t->hi[k] = fmax(t->p[0][k], fmax(t->p[1][k], t->p[2][k]));
			if (t->lo[k] < glo[k]) glo[k] = t->lo[k];
			if (t->hi[k] > hi[k]) hi[k] = t->hi[k];
		}
	}
	fclose(f);
	gnx = (int)((hi[0]-glo[0])/gcell)+1; gny = (int)((hi[1]-glo[1])/gcell)+1; gnz = (int)((hi[2]-glo[2])/gcell)+1;
	{
		long cells = (long)gnx*gny*gnz, total = 0, ci; int *count = calloc(cells+1, sizeof(int));
		int x, y, z;
		for (i = 0; i < n; i++) {
			Tri *t = &tris[i];
			int x0=(int)((t->lo[0]-glo[0])/gcell), x1=(int)((t->hi[0]-glo[0])/gcell);
			int y0=(int)((t->lo[1]-glo[1])/gcell), y1=(int)((t->hi[1]-glo[1])/gcell);
			int z0=(int)((t->lo[2]-glo[2])/gcell), z1=(int)((t->hi[2]-glo[2])/gcell);
			for (x=x0;x<=x1;x++) for (y=y0;y<=y1;y++) for (z=z0;z<=z1;z++) { count[((long)x*gny+y)*gnz+z]++; total++; }
		}
		grid_start = calloc(cells+1, sizeof(int)); grid_items = malloc(sizeof(int)*(total+1));
		for (ci = 0; ci < cells; ci++) grid_start[ci+1] = grid_start[ci] + count[ci];
		memset(count, 0, sizeof(int)*cells);
		for (i = 0; i < n; i++) {
			Tri *t = &tris[i];
			int x0=(int)((t->lo[0]-glo[0])/gcell), x1=(int)((t->hi[0]-glo[0])/gcell);
			int y0=(int)((t->lo[1]-glo[1])/gcell), y1=(int)((t->hi[1]-glo[1])/gcell);
			int z0=(int)((t->lo[2]-glo[2])/gcell), z1=(int)((t->hi[2]-glo[2])/gcell);
			for (x=x0;x<=x1;x++) for (y=y0;y<=y1;y++) for (z=z0;z<=z1;z++) {
				long c2 = ((long)x*gny+y)*gnz+z; grid_items[grid_start[c2] + count[c2]++] = i; }
		}
		free(count);
	}
	stamp = calloc(n, sizeof(int));
}

/* ---- the query */
#define GMAX 64
/* (the game's near clip, 0.0625 wu, over the cosine of a 4-view frustum's corner, about 41 degrees: a separating face
this far from every eye of the box is never clipped where it hides the target) */
#define NEAR_MARGIN 0.085
#define MAXT 4096
static double T[MAXT][3][3]; static int nT;
static int keepT[MAXT];
static int E[200000]; static int nE;
/* HV1b (g_back): E's back faces. A face whose plane has the whole box strictly behind it and every target point strictly
in front is crossed once by every segment too, from its back: it joins E with sign -1. N, the signed count (front
crossings less back ones), changes only where a segment passes the boundary of the oriented surface; a fold between a
front and a back face (a post's or a slab's silhouette, seen from the box) is no boundary: on its near side the segment
crosses both (+1 - 1), on its far side neither. N >= 1 means a front face is crossed. A covered pixel's count then
needs every coverer: a pixel with more than MAXCOV fails. */
static int g_back = 1; static signed char Esg[200000];
static double SP[GMAX*GMAX][3];
#define MAXCOV 24
#define MAXFREE 2048
static int cov[GMAX*GMAX][MAXCOV], ncov[GMAX*GMAX], covovf[GMAX*GMAX];
static int edge_target_plane[600000];
/* (E's sheets: faces joined by shared edges, and each sheet's free edges; a sheet none of whose free edges stamps a
pixel holds there: a patch inside it has no boundary edge stamping the pixel) */
static int uf[200000], sheet_of[200000], sh_first[200001], sh_fill[200001], *sh_items, sh_items_cap, sh_done[200000], sh_kill[200000];
static long sh_off[200000];
static int find(int x) { while (uf[x] != x) { uf[x] = uf[uf[x]]; x = uf[x]; } return x; }
static int face_edge[200000][3], edge_free[600000], nfree, visited[200000], visit_id, stack[200000];
/* (each free edge's stamps over its pixel rectangle only, from a pool: bit 1 its own projection, bit 2 the sweep; a
killed edge stamps every pixel) */
typedef struct { int pid, kill, x0, y0, x1, y1; long off; double n[3]; } FreeStamp;
static FreeStamp fst[600000];   /* (by edge) */
static unsigned char *pool; static long pool_size, pool_used;
static unsigned char *pool_take(long n)
{
	if (pool_used + n > pool_size) {
		/* (a prove's stamps never outgrow GMAX*GMAX a stamp: grow once, keep) */
		long want = pool_size ? pool_size * 2 : (1 << 22); while (want < pool_used + n) want *= 2;
		pool = realloc(pool, want); pool_size = want;
	}
	pool_used += n; return pool + pool_used - n;
}
static int dump_ok = 1;
static int env_dump, env_dump_edges, env_trace;
/* the bake's fast mode: a prove stops at its first failing pixel (a pixel no E face covers is found before any stamp
is made), and a free edge's stamp is made only when a patch meets it. The answer (hidden or not) is the same; the
reason counts (dbg) are not */
static int g_fast;
/* the grid across the targets' projection, at most GMAX pixels (the bake tries coarse grids first: each prove is
conservative at any grid; a finer one fails less) */
static int g_grid = GMAX;
static int PT[GMAX*GMAX], NC[GMAX*GMAX], K0[GMAX*GMAX], KD[GMAX*GMAX];
static int W, H; static double u0, v0, pix;
static double A[3], U[3], V[3], D[3];
static int dbg[5];
/* HV1b: a failed prove's failing pixels (g_collect: no early stop), their rectangle and the frame they were counted in */
static double f_axis[3];    /* (the failing pixels' sweeping edges: each axis's share of their motion) */
static int g_collect, fbx0, fby0, fbx1, fby1, fcount; static double f_u0, f_v0, f_pix, fA[3], fD[3], fU[3], fV[3];
static int target_plane_ok; static double tf[3], td; 

static int proj(const double *x, double *g)   /* 0 when not in front */
{
	double r[3], z; sub(r, x, A); z = dot(r, D);
	if (z <= 1e-9) return 0;
	g[0] = dot(r, U) / z; g[1] = dot(r, V) / z; return 1;
}

/* edge function of the 2D segment a->b at point p */
static double ef(const double *a, const double *b, double px, double py) { return (b[0]-a[0])*(py-a[1]) - (b[1]-a[1])*(px-a[0]); }

/* the targets' projection, outer-conservative */
static void raster_target(double g[3][2])
{
	double area = ef(g[0], g[1], g[2][0], g[2][1]);
	int i, j, x0, x1, y0, y1, e;
	double lo[2] = { fmin(g[0][0], fmin(g[1][0], g[2][0])), fmin(g[0][1], fmin(g[1][1], g[2][1])) };
	double hi[2] = { fmax(g[0][0], fmax(g[1][0], g[2][0])), fmax(g[0][1], fmax(g[1][1], g[2][1])) };
	x0 = (int)floor((lo[0]-u0)/pix); x1 = (int)floor((hi[0]-u0)/pix);
	y0 = (int)floor((lo[1]-v0)/pix); y1 = (int)floor((hi[1]-v0)/pix);
	if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (x1 >= W) x1 = W-1; if (y1 >= H) y1 = H-1;
	for (j = y0; j <= y1; j++) for (i = x0; i <= x1; i++) {
		int ok = 1;
		if (fabs(area) > 1e-18) {
			double s = area > 0 ? 1 : -1;
			for (e = 0; e < 3 && ok; e++) {
				double *a = g[e], *b = g[(e+1)%3], best = -1e300; int cx, cy;
				for (cx = 0; cx < 2; cx++) for (cy = 0; cy < 2; cy++) {
					double v = s * ef(a, b, u0 + (i+cx)*pix, v0 + (j+cy)*pix); if (v > best) best = v; }
				if (best < 0) ok = 0;
			}
		}
		if (ok) PT[j*W+i] = 1;
	}
}

/* clip a triangle to the half-space z >= zc in front of A: a polygon of up to 4 corners */
static int clip_front(double in[3][3], double out[4][3], double zc)
{
	int n = 0, c; double z[3];
	for (c = 0; c < 3; c++) { double r[3]; sub(r, in[c], A); z[c] = dot(r, D) - zc; }
	for (c = 0; c < 3; c++) {
		int d = (c+1)%3;
		if (z[c] >= 0) { memcpy(out[n++], in[c], sizeof(double)*3); }
		if ((z[c] >= 0) != (z[d] >= 0)) {
			double t = z[c] / (z[c]-z[d]); int k;
			for (k = 0; k < 3; k++) out[n][k] = in[c][k] + t*(in[d][k]-in[c][k]);
			n++;
		}
	}
	return n;
}

typedef struct { int a, b; int count; int sign; int e0, e1, j1; } Edge;   /* (e0: the first face's E place, e1: its corner; j1: a second face's) */
static Edge edges[600000]; static int nedges;
static int *hash, *hash_gen; static int hash_size;

static int edge_add(int ia, int ib, const double *pa, const double *pb, int tri, int c)
{
	int a = ia < ib ? ia : ib, b = ia < ib ? ib : ia, sign = ia < ib ? 1 : -1;
	unsigned h = ((unsigned)a * 2654435761u ^ (unsigned)b * 40503u) & (hash_size-1);
	(void)pa; (void)pb;
	while (hash_gen[h] == prove_id) {
		Edge *e = &edges[hash[h]];
		if (e->a == a && e->b == b) { e->count++; e->sign += sign; e->j1 = tri; return hash[h]; }
		h = (h+1) & (hash_size-1);
	}
	hash_gen[h] = prove_id; hash[h] = nedges; edges[nedges].a = a; edges[nedges].b = b; edges[nedges].count = 1; edges[nedges].sign = sign;
	edges[nedges].e0 = tri; edges[nedges].e1 = c; edges[nedges].j1 = tri; nedges++;
	return nedges - 1;
}

/* the pixel rectangle a capsule (the 2D segment g0-g1, radius R) visits, clipped to the grid: 0 when empty */
static int capsule_rect(const double *g0, const double *g1, double R, int *r)
{
	double lo0 = fmin(g0[0], g1[0]) - R, hi0 = fmax(g0[0], g1[0]) + R;
	double lo1 = fmin(g0[1], g1[1]) - R, hi1 = fmax(g0[1], g1[1]) + R;
	int x0 = (int)floor((lo0-u0)/pix), x1 = (int)floor((hi0-u0)/pix);
	int y0 = (int)floor((lo1-v0)/pix), y1 = (int)floor((hi1-v0)/pix);
	if (x1 < 0 || y1 < 0 || x0 >= W || y0 >= H) return 0;
	if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (x1 >= W) x1 = W-1; if (y1 >= H) y1 = H-1;
	r[0] = x0; r[1] = y0; r[2] = x1; r[3] = y1; return 1;
}

/* stamp a capsule (the 2D segment g0-g1, radius R) with bit over the targets' pixels, into a rectangle's buffer
(its corner bx0, by0, its width bw) */
static void capsule(const double *g0, const double *g1, double R, unsigned char *buf, int bx0, int by0, int bw, int bit,
	const double *line, double Rn)
{
	int r[4], i, j;
	double half = pix * 0.7072, dx = g1[0]-g0[0], dy = g1[1]-g0[1], L2 = dx*dx+dy*dy;
	if (!capsule_rect(g0, g1, R, r)) return;
	for (j = r[1]; j <= r[3]; j++) for (i = r[0]; i <= r[2]; i++) {
		double cx = u0 + (i+0.5)*pix, cy = v0 + (j+0.5)*pix, t = 0, ex, ey;
		if (!PT[j*W+i]) continue;
		if (L2 > 0) { t = ((cx-g0[0])*dx + (cy-g0[1])*dy) / L2; if (t < 0) t = 0; if (t > 1) t = 1; }
		ex = g0[0] + t*dx - cx; ey = g0[1] + t*dy - cy;
		if (ex*ex + ey*ey > (R + half)*(R + half)) continue;
		if (line && fabs(line[0] + line[1]*cx + line[2]*cy) > Rn + half) continue;   /* (outside the plane's strip) */
		buf[(j-by0)*bw + (i-bx0)] |= bit;
	}
}

static double angle_from_axis(const double *x)
{
	double r[3], l, c; sub(r, x, A); l = sqrt(dot(r,r)); if (l <= 0) return 0;
	c = dot(r, D) / l; if (c > 1) c = 1; if (c < -1) c = -1; return acos(c);
}

static double seg_dist(const double *p, const double *a, const double *b)
{
	double ab[3], ap[3], t, q[3]; sub(ab, b, a); sub(ap, p, a);
	t = dot(ab,ab) > 0 ? dot(ap,ab)/dot(ab,ab) : 0; if (t < 0) t = 0; if (t > 1) t = 1;
	q[0] = a[0]+t*ab[0]-p[0]; q[1] = a[1]+t*ab[1]-p[1]; q[2] = a[2]+t*ab[2]-p[2]; return sqrt(dot(q,q));
}

static double g_delta, g_thetaT, rxmax;
/* HV1b: the sweep by the edge's own plane (g_plane). An eye p = a + Delta of the box sees a target point x across the
edge's line L only where x lies on the plane through p and L; that plane turns about L from Pi_a (through a and L, unit
normal n). With x = e + s (e - p) for the crossing point e (|e - a| >= r), x - a = (1+s) ((e - a) - lambda Delta),
lambda = s/(1+s): n.(x - a) is (1+s)(-lambda n.Delta), so the sine of x's angle from Pi_a is at most
lambda delta_n / (r - lambda delta), delta_n = sum |n_k| h_k (the box's half sizes h), and |x - a| <= r_T bounds
lambda <= (r_T - r) / (r_T - delta). In the gnomonic plane Pi_a is the edge's projected line l: the sweep's stamp lies
in a strip about l as well as in the capsule (its ends keep the capsule's bound). The strip's half width at a direction
w (|w| = 1/cos of its angle from D) is that sine times |w| / |n_uv| (n_uv: n's part in the image plane). */
static int g_plane = 1; static double g_h[3];
/* HV1b: a boundary edge stamping a pixel counts once (g_once), not twice, and an edge within the box's reach counts once,
not as a failure. The path from (a, x0) to (p, x) has two legs: x moves inside the pixel along a line in T (a fixed),
then p moves along a line from a (x fixed). The segment's side of the edge's line, the sign of det[e0 - p, e1 - p, x - p],
is linear in x on the first leg and in p on the second (the terms in p squared vanish), so each leg crosses the line at
most once; F, the patch's face on the edge, lies on one fixed side (every eye of the box in front of F's plane, every
target point behind it), so the two crossings, if both lie on the edge, leave and enter F in turn: the edge changes the
patch's count by -1 at most over the whole path, however near the box it lies. */
static int g_once = 1;
/* the edge's plane: the gnomonic line's coefficients (dist = |l0 + l1 gx + l2 gy|) and delta_n; 0 when the plane faces
the image (no strip) */
static int edge_plane(const double *e0, const double *e1, double *l, double *dn)
{
	double t[3], r[3], n[3], nuv;
	if (!g_plane) return 0;
	sub(t, e1, e0); sub(r, e0, A); cross(n, t, r);
	if (dot(n, n) < 1e-30) return 0;
	norm(n);
	nuv = sqrt(dot(n, U)*dot(n, U) + dot(n, V)*dot(n, V));
	if (nuv < 1e-6) return 0;
	l[0] = dot(n, D) / nuv; l[1] = dot(n, U) / nuv; l[2] = dot(n, V) / nuv;
	*dn = fabs(n[0])*g_h[0] + fabs(n[1])*g_h[1] + fabs(n[2])*g_h[2];
	l[3] = nuv; l[4] = n[0]; l[5] = n[1]; l[6] = n[2];
	return 1;
}
/* a piece's strip half width (r: its least distance from a; phw: a bound of the stamped directions' angle from D) */
static double strip_width(double r, double dn, double nuv, double phw)
{
	double lam = (rxmax - r) / (rxmax - g_delta), s;
	if (rxmax <= g_delta) return 1e30;
	if (lam < 0) lam = 0;
	if (lam > 1) lam = 1;
	if (r - lam*g_delta <= 1e-12) return 1e30;
	s = lam * dn / (r - lam*g_delta);
	if (s >= 1) return 1e30;
	return s / (cos(phw) * nuv);
}
/* every piece of the edge e0-e1 (rmin from the box's centre, cut in pieces) would be skipped as out of the targets'
reach: a lower bound of each piece's (phmin - rho) past thetaT + 2 pix (the piece loop's own test), with a margin */
static int edge_out_of_reach(const double *e0, const double *e1, double len, double rmin, int pieces)
{
	double mid[3], lb, rho; int k;
	for (k = 0; k < 3; k++) mid[k] = 0.5*(e0[k] + e1[k]);
	/* (any point of the edge lies within 2 atan(len / 2 rmin) of the midpoint's direction) */
	lb = angle_from_axis(mid) - 2*atan(len/(2*rmin)) - 2*asin(fmin(1.0, len/pieces/(2*rmin)));
	rho = asin(fmin(1.0, g_delta * (1 - fmax(0, rmin - g_delta) / rxmax) / rmin));
	return lb - rho > g_thetaT + 2*pix + 1e-9;
}
/* a shared edge's stamp (its own projection and the box's sweep, within slack of a pixel's centre), made once a prove
the first time a patch asks for it: unbounded, or its pixels over a rectangle (the same pieces and the same test, a
pixel at a time, as the stamp was asked at each pixel) */
typedef struct { int pid, unb, x0, y0, x1, y1; long off; } SharedStamp;
static SharedStamp sst[600000];
static void shared_stamp(int ei, double slack)
{
	SharedStamp *s = &sst[ei];
	Edge *ed = &edges[ei]; Tri *t = &tris[E[ed->e0]];
	double *e0 = t->p[ed->e1], *e1 = t->p[(ed->e1+1)%3], len, rmin, r3[3];
	static double cg[512][4], cR[512], cRn[512];
	int pieces, q, k, nc = 0, x, y, c, w, has_l; double phn, ln[7], dn = 0;
	s->pid = prove_id; s->unb = 0; s->x0 = 0; s->y0 = 0; s->x1 = -1; s->y1 = -1; s->off = 0;
	sub(r3, e1, e0); len = sqrt(dot(r3, r3));
	rmin = seg_dist(A, e0, e1);
	if (rmin <= g_delta * 1.0001) { s->unb = 1; return; }
	has_l = edge_plane(e0, e1, ln, &dn);
	pieces = (int)ceil(len / (0.05 * rmin)); if (pieces < 1) pieces = 1; if (pieces > 512) pieces = 512;
	if (edge_out_of_reach(e0, e1, len, rmin, pieces)) return;
	{ double a0[3]; for (k = 0; k < 3; k++) a0[k] = e0[k] + (e1[k]-e0[k])*0/pieces; phn = angle_from_axis(a0); }
	for (q = 0; q < pieces; q++) {
		double a[3], b[3], r, rho, ph0, ph1, phmax, phmin, ga[2], gb[2], ra[3], rb[3];
		for (k = 0; k < 3; k++) { a[k] = e0[k] + (e1[k]-e0[k])*q/pieces; b[k] = e0[k] + (e1[k]-e0[k])*(q+1)/pieces; }
		r = seg_dist(A, a, b);
		rho = asin(fmin(1.0, g_delta * (1 - fmax(0, r - g_delta) / rxmax) / r));
		ph0 = phn; ph1 = phn = angle_from_axis(b);
		phmax = fmax(ph0, ph1); phmin = fmin(ph0, ph1) - 2*asin(fmin(1.0, len/pieces/(2*r)));
		sub(ra, a, A); sub(rb, b, A);
		if (phmin - rho > g_thetaT + 2*pix) continue;
		if (dot(ra, D) <= 1e-6 || dot(rb, D) <= 1e-6 || phmax + rho >= 89.0*M_PI/180) { s->unb = 1; return; }
		proj(a, ga); proj(b, gb);
		cg[nc][0] = ga[0]; cg[nc][1] = ga[1]; cg[nc][2] = gb[0]; cg[nc][3] = gb[1];
		cRn[nc] = has_l ? strip_width(r, dn, ln[3], phmax + rho) + slack : 1e30;
		cR[nc] = sin(rho) / (cos(phmax + rho) * cos(phmax)) + slack; nc++;
	}
	/* (the rectangle: every pixel whose centre can lie within R of a piece, a pixel to spare each side) */
	{
		int rx0 = W, ry0 = H, rx1 = -1, ry1 = -1;
		for (c = 0; c < nc; c++) {
			double R = cR[c];
			int xa = (int)floor((fmin(cg[c][0], cg[c][2]) - R - u0)/pix - 0.5) - 1, xb = (int)ceil((fmax(cg[c][0], cg[c][2]) + R - u0)/pix - 0.5) + 1;
			int ya = (int)floor((fmin(cg[c][1], cg[c][3]) - R - v0)/pix - 0.5) - 1, yb = (int)ceil((fmax(cg[c][1], cg[c][3]) + R - v0)/pix - 0.5) + 1;
			if (xb < 0 || yb < 0 || xa >= W || ya >= H) continue;
			if (xa < 0) xa = 0; if (ya < 0) ya = 0; if (xb >= W) xb = W-1; if (yb >= H) yb = H-1;
			if (xa < rx0) rx0 = xa; if (ya < ry0) ry0 = ya; if (xb > rx1) rx1 = xb; if (yb > ry1) ry1 = yb;
		}
		if (rx1 < 0) return;
		w = rx1 - rx0 + 1;
		{
			unsigned char *buf; long off = pool_used;
			pool_take((long)w * (ry1 - ry0 + 1)); buf = pool + off;
			memset(buf, 0, (size_t)w * (ry1 - ry0 + 1));
			/* (each piece over its own pixels: the same test a pixel at a time) */
			for (c = 0; c < nc; c++) {
				double *ga = cg[c], *gb = cg[c] + 2, R = cR[c], dx, dy, L2, tt, ex, ey;
				int xa = (int)floor((fmin(ga[0], gb[0]) - R - u0)/pix - 0.5) - 1, xb = (int)ceil((fmax(ga[0], gb[0]) + R - u0)/pix - 0.5) + 1;
				int ya = (int)floor((fmin(ga[1], gb[1]) - R - v0)/pix - 0.5) - 1, yb = (int)ceil((fmax(ga[1], gb[1]) + R - v0)/pix - 0.5) + 1;
				if (xa < rx0) xa = rx0; if (ya < ry0) ya = ry0; if (xb > rx1) xb = rx1; if (yb > ry1) yb = ry1;
				dx = gb[0]-ga[0]; dy = gb[1]-ga[1]; L2 = dx*dx+dy*dy;
				for (y = ya; y <= yb; y++) for (x = xa; x <= xb; x++) {
					double qx = u0 + (x+0.5)*pix, qy = v0 + (y+0.5)*pix;
					if (buf[(y-ry0)*w + (x-rx0)]) continue;
					tt = L2 > 0 ? ((qx-ga[0])*dx + (qy-ga[1])*dy) / L2 : 0; if (tt < 0) tt = 0; if (tt > 1) tt = 1;
					ex = ga[0]+tt*dx-qx; ey = ga[1]+tt*dy-qy;
					if (ex*ex+ey*ey > R*R) continue;
					if (has_l && fabs(ln[0] + ln[1]*qx + ln[2]*qy) > cRn[c]) continue;   /* (outside the plane's strip) */
					buf[(y-ry0)*w + (x-rx0)] = 1;
				}
			}
			s->x0 = rx0; s->y0 = ry0; s->x1 = rx1; s->y1 = ry1; s->off = off;
		}
	}
}

/* does shared edge ei's stamp reach pixel (x, y)? */
static int edge_hits(int ei, int x, int y, double slack)
{
	SharedStamp *s = &sst[ei];
	if (s->pid != prove_id) shared_stamp(ei, slack);
	if (s->unb) return 1;
	if (x < s->x0 || x > s->x1 || y < s->y0 || y > s->y1) return 0;
	return pool[s->off + (long)(y - s->y0)*(s->x1 - s->x0 + 1) + (x - s->x0)];
}

static void free_stamp(int j);
/* free edge f's stamps at pixel (x, y): bit 1 its projection, bit 2 the sweep (3 when killed) */
static int free_marks(int f, int x, int y)
{
	FreeStamp *s = &fst[f];
	if (s->pid != prove_id) free_stamp(f);
	if (s->kill) return 3;
	if (x < s->x0 || x > s->x1 || y < s->y0 || y > s->y1) return 0;
	return pool[s->off + (long)(y - s->y0)*(s->x1 - s->x0 + 1) + (x - s->x0)];
}

/* free edge j's stamps (its own pixels, and the box's sweep) over their rectangle */
static void free_stamp(int j)
{
	Edge *ed = &edges[j]; int pieces, q, k, kill = 0, nc = 0; double *e0, *e1, len, rmin, delta = g_delta, phn = 0;
	static double cg[512][2][2], cR[512], cRn[512]; double ln[7], dn = 0; int has_l;
	Tri *t = &tris[E[ed->e0]];
	FreeStamp *fs = &fst[j];
	e0 = t->p[ed->e1]; e1 = t->p[(ed->e1+1)%3];
	has_l = edge_plane(e0, e1, ln, &dn);
	{ double r[3]; sub(r, e1, e0); len = sqrt(dot(r,r)); }
	rmin = seg_dist(A, e0, e1);
	if (rmin <= delta * 1.0001) kill = 1;   /* (within the box's reach: its stamp can be anything) */
	pieces = (int)ceil(len / (0.05 * rmin)); if (pieces < 1) pieces = 1; if (pieces > 512) pieces = 512;
	if (!kill && edge_out_of_reach(e0, e1, len, rmin, pieces)) pieces = 0;
	if (pieces) { double a0[3]; for (k = 0; k < 3; k++) a0[k] = e0[k] + (e1[k]-e0[k])*0/pieces; phn = angle_from_axis(a0); }
	for (q = 0; q < pieces && !kill; q++) {
		double a[3], b[3], r, rho, ph0, ph1, phmax, phmin, za, zb, ra[3], rb[3];
		for (k = 0; k < 3; k++) { a[k] = e0[k] + (e1[k]-e0[k])*q/pieces; b[k] = e0[k] + (e1[k]-e0[k])*(q+1)/pieces; }
		r = seg_dist(A, a, b);
		rho = asin(fmin(1.0, delta * (1 - fmax(0, r - delta) / rxmax) / r));
		ph0 = phn; ph1 = phn = angle_from_axis(b);
		phmax = fmax(ph0, ph1); phmin = fmin(ph0, ph1) - 2*asin(fmin(1.0, len/pieces/(2*r)));
		sub(ra, a, A); sub(rb, b, A); za = dot(ra, D); zb = dot(rb, D);
		if (phmin - rho > g_thetaT + 2*pix) continue;            /* its stamp cannot reach the targets */
		if (za <= 1e-6 || zb <= 1e-6 || phmax + rho >= 89.0*M_PI/180) { kill = 1; break; }
		proj(a, cg[nc][0]); proj(b, cg[nc][1]);
		cRn[nc] = has_l ? strip_width(r, dn, ln[3], phmax + rho) : 1e30;
		cR[nc] = sin(rho) / (cos(phmax + rho) * cos(phmax)); nc++;
	}
	fs->pid = prove_id; fs->kill = kill; fs->x0 = 0; fs->y0 = 0; fs->x1 = -1; fs->y1 = -1; fs->off = 0;
	if (has_l) { fs->n[0] = ln[4]; fs->n[1] = ln[5]; fs->n[2] = ln[6]; } else fs->n[0] = fs->n[1] = fs->n[2] = 0.57735;
	{
		int rx0 = W, ry0 = H, rx1 = -1, ry1 = -1, r[4], c, w;
		for (c = 0; c < nc; c++) {
			if (capsule_rect(cg[c][0], cg[c][1], 0.0, r)) { if (r[0] < rx0) rx0 = r[0]; if (r[1] < ry0) ry0 = r[1]; if (r[2] > rx1) rx1 = r[2]; if (r[3] > ry1) ry1 = r[3]; }
			if (capsule_rect(cg[c][0], cg[c][1], cR[c], r)) { if (r[0] < rx0) rx0 = r[0]; if (r[1] < ry0) ry0 = r[1]; if (r[2] > rx1) rx1 = r[2]; if (r[3] > ry1) ry1 = r[3]; }
		}
		if (rx1 >= 0) {
			long off; unsigned char *buf;
			w = rx1 - rx0 + 1; off = pool_used; pool_take((long)w * (ry1 - ry0 + 1)); buf = pool + off;
			memset(buf, 0, (size_t)w * (ry1 - ry0 + 1));
			for (c = 0; c < nc; c++) { capsule(cg[c][0], cg[c][1], 0.0, buf, rx0, ry0, w, 1, 0, 0); capsule(cg[c][0], cg[c][1], cR[c], buf, rx0, ry0, w, 2, has_l ? ln : 0, cRn[c]); }
			fs->x0 = rx0; fs->y0 = ry0; fs->x1 = rx1; fs->y1 = ry1; fs->off = off;
		}
	}
}

/* does no free edge of sheet r stamp pixel (x, y)? (its stamps' union made once a prove) */
static int sheet_clear(int r, int x, int y)
{
	if (sh_done[r] != prove_id) {
		int q, kill = 0; long off;
		sh_done[r] = prove_id;
		off = pool_used; pool_take((long)W*H); memset(pool + off, 0, (size_t)W*H);
		for (q = sh_first[r]; q < sh_first[r+1] && !kill; q++) {
			int ei = sh_items[q]; FreeStamp *fs = &fst[ei]; int xx, yy, w;
			if (fs->pid != prove_id) free_stamp(ei);
			if (fs->kill) { kill = 1; break; }
			w = fs->x1 - fs->x0 + 1;
			for (yy = fs->y0; yy <= fs->y1; yy++) for (xx = fs->x0; xx <= fs->x1; xx++) if (pool[fs->off + (long)(yy-fs->y0)*w + (xx-fs->x0)]) pool[off + yy*W + xx] = 1;
		}
		sh_kill[r] = kill; sh_off[r] = off;
	}
	return !sh_kill[r] && !pool[sh_off[r] + y*W + x];
}

static int prove(const double *lo, const double *hi, int *nE_out, int *nfree_out, int *px_out)
{
	double corners[8][3], delta, cent[3] = {0,0,0}, tanmax = 0, thetaT, sh_lo[3], sh_hi[3];
	int c, i, k, n = 0, j;
	*nE_out = *nfree_out = *px_out = 0;
	prove_id++; pool_used = 0; fcount = -1;
	for (c = 0; c < 8; c++) for (k = 0; k < 3; k++) corners[c][k] = (c >> k & 1) ? hi[k] : lo[k];
	for (k = 0; k < 3; k++) A[k] = 0.5*(lo[k]+hi[k]);
	delta = 0.5*sqrt((hi[0]-lo[0])*(hi[0]-lo[0]) + (hi[1]-lo[1])*(hi[1]-lo[1]) + (hi[2]-lo[2])*(hi[2]-lo[2]));
	for (k = 0; k < 3; k++) g_h[k] = 0.5*(hi[k]-lo[k]);
	/* targets that can face some box point */
	for (i = 0; i < nT; i++) {
		double e1[3], e2[3], f[3], d; keepT[i] = 0;
		sub(e1, T[i][1], T[i][0]); sub(e2, T[i][2], T[i][0]); cross(f, e1, e2);
		f[0] = -f[0]; f[1] = -f[1]; f[2] = -f[2]; d = dot(f, T[i][0]);
		for (c = 0; c < 8; c++) if (dot(f, corners[c]) - d > -1e-9) { keepT[i] = 1; break; }
		if (keepT[i]) { n++; for (c = 0; c < 3; c++) for (k = 0; k < 3; k++) cent[k] += T[i][c][k]; }
	}
	if (!n) return 2;
	for (k = 0; k < 3; k++) cent[k] /= 3*n;
	sub(D, cent, A); if (dot(D,D) < 1e-12) return 3; norm(D);
	{ double h[3] = {0,0,0}; h[fabs(D[0]) < 0.6 ? 0 : fabs(D[1]) < 0.6 ? 1 : 2] = 1; cross(U, D, h); norm(U); cross(V, D, U); }
	/* project the targets */
	{
		double glo2[2] = {1e30,1e30}, ghi2[2] = {-1e30,-1e30};
		for (i = 0; i < nT; i++) if (keepT[i]) for (c = 0; c < 3; c++) {
			double g[2], r[3]; sub(r, T[i][c], A);
			if (dot(r, D) < 0.02) return 3;
			proj(T[i][c], g);
			for (k = 0; k < 2; k++) { if (g[k] < glo2[k]) glo2[k] = g[k]; if (g[k] > ghi2[k]) ghi2[k] = g[k]; }
			if (sqrt(g[0]*g[0]+g[1]*g[1]) > tanmax) tanmax = sqrt(g[0]*g[0]+g[1]*g[1]);
		}
		if (tanmax > tan(60.0*M_PI/180)) return 3;
		pix = fmax(ghi2[0]-glo2[0], ghi2[1]-glo2[1]) / (g_grid-2);
		if (pix < 1e-7) pix = 1e-7;
		u0 = glo2[0] - pix; v0 = glo2[1] - pix;
		W = (int)ceil((ghi2[0]-u0)/pix) + 1; H = (int)ceil((ghi2[1]-v0)/pix) + 1;
		if (W > g_grid) W = g_grid; if (H > g_grid) H = g_grid;
		memset(PT, 0, sizeof(int)*W*H);
		for (i = 0; i < nT; i++) if (keepT[i]) {
			double g[3][2]; for (c = 0; c < 3; c++) proj(T[i][c], g[c]); raster_target(g); }
	}
	thetaT = atan(tanmax);
	rxmax = 0;
	for (i = 0; i < nT; i++) if (keepT[i]) for (c = 0; c < 3; c++) { double r[3]; sub(r, T[i][c], A); if (sqrt(dot(r,r)) > rxmax) rxmax = sqrt(dot(r,r)); }
	/* E: the separating opaque triangles in the shaft's box */
	for (k = 0; k < 3; k++) { sh_lo[k] = lo[k]; sh_hi[k] = hi[k]; }
	for (i = 0; i < nT; i++) if (keepT[i]) for (c = 0; c < 3; c++) for (k = 0; k < 3; k++) {
		if (T[i][c][k] < sh_lo[k]) sh_lo[k] = T[i][c][k]; if (T[i][c][k] > sh_hi[k]) sh_hi[k] = T[i][c][k]; }
	query_id++; nE = 0;
	{
		/* (quick bounds before the exact tests: the box's nearest corner to a plane is its centre less the half sizes
		along |f|; the targets' corners lie in their box. Only a margin past the exact test's threshold decides) */
		double bh[3], tlo[3] = {1e30,1e30,1e30}, thi[3] = {-1e30,-1e30,-1e30}, tc[3], th[3];
		for (k = 0; k < 3; k++) bh[k] = 0.5*(hi[k]-lo[k]);
		for (i = 0; i < nT; i++) if (keepT[i]) for (c = 0; c < 3; c++) for (k = 0; k < 3; k++) { if (T[i][c][k] < tlo[k]) tlo[k] = T[i][c][k]; if (T[i][c][k] > thi[k]) thi[k] = T[i][c][k]; }
		for (k = 0; k < 3; k++) { tc[k] = 0.5*(tlo[k]+thi[k]); th[k] = 0.5*(thi[k]-tlo[k]); }
		int x0=(int)floor((sh_lo[0]-glo[0])/gcell), x1=(int)floor((sh_hi[0]-glo[0])/gcell);
		int y0=(int)floor((sh_lo[1]-glo[1])/gcell), y1=(int)floor((sh_hi[1]-glo[1])/gcell);
		int z0=(int)floor((sh_lo[2]-glo[2])/gcell), z1=(int)floor((sh_hi[2]-glo[2])/gcell), x, y, z;
		if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (z0 < 0) z0 = 0;
		if (x1 >= gnx) x1 = gnx-1; if (y1 >= gny) y1 = gny-1; if (z1 >= gnz) z1 = gnz-1;
		for (x=x0;x<=x1;x++) for (y=y0;y<=y1;y++) for (z=z0;z<=z1;z++) {
			long cc = ((long)x*gny+y)*gnz+z; int s;
			for (s = grid_start[cc]; s < grid_start[cc+1]; s++) {
				int ti = grid_items[s]; Tri *t = &tris[ti]; int ok = 1;
				if (stamp[ti] == query_id) continue;
				stamp[ti] = query_id;
				for (k = 0; k < 3; k++) if (t->hi[k] < sh_lo[k] || t->lo[k] > sh_hi[k]) ok = 0;
				if (!ok) continue;
				{
					double sb_ = fabs(t->f[0])*bh[0] + fabs(t->f[1])*bh[1] + fabs(t->f[2])*bh[2], near_ = dot(t->f, A) - t->d - sb_;
					double st_ = fabs(t->f[0])*th[0] + fabs(t->f[1])*th[1] + fabs(t->f[2])*th[2], tcd = dot(t->f, tc) - t->d;
					if (g_back && dot(t->f, A) - t->d + sb_ < -1e-4 - 1e-9 && tcd - st_ > 1e-4 + 1e-9) {
						/* (a back face: every box corner behind, every target corner in front, by 1e-4) */
						int bk = 1;
						for (c = 0; c < 8 && bk; c++) if (dot(t->f, corners[c]) - t->d >= -1e-4) bk = 0;
						for (i = 0; i < nT && bk; i++) if (keepT[i]) for (c = 0; c < 3; c++) if (dot(t->f, T[i][c]) - t->d <= 1e-4) bk = 0;
						if (bk && nE < (int)(sizeof(E)/sizeof(E[0]))) { Esg[nE] = -1; E[nE++] = ti; }
						continue;
					}
					if (near_ <= NEAR_MARGIN - 1e-9) continue;            /* (a corner within the margin) */
					if (tcd - st_ > 1e-4 + 1e-9) continue;                 /* (every target corner in front) */
				}
				for (c = 0; c < 8 && ok; c++) if (dot(t->f, corners[c]) - t->d <= NEAR_MARGIN) ok = 0;
				{
					/* every target on or behind the plane, and EACH target with a corner strictly behind it: a face
					some target lies in (within the margin) is not a separating face for that target, so not for a set
					of targets either (the prototype's whole-set mode asked one corner of the set: a target could then
					be covered by its own coplanar face while another target lay behind it) */
					for (i = 0; i < nT && ok; i++) if (keepT[i]) {
						int behind = 0;
						for (c = 0; c < 3 && ok; c++) {
							double dd = dot(t->f, T[i][c]) - t->d;
							if (dd > 1e-4) ok = 0; else if (dd < -1e-4) behind = 1; }
						if (!behind) ok = 0;
					}
				}
				if (ok && nE < (int)(sizeof(E)/sizeof(E[0]))) { Esg[nE] = 1; E[nE++] = ti; }
			}
		}
	}
	*nE_out = nE;
	/* N at each target pixel's centre, or (one target) at the target's point nearest it within the pixel, nudged
	inside the target: the E triangles the ray crosses (strictly inside) */
	memset(NC, 0, sizeof(int)*W*H);
	{
	double g[3][2], area = 0, s2 = 1;
	if (nT == 1) { for (c = 0; c < 3; c++) proj(T[0][c], g[c]); area = ef(g[0], g[1], g[2][0], g[2][1]); s2 = area > 0 ? 1 : -1; }
	for (i = 0; i < W*H; i++) {
		double cx = u0 + (i%W+0.5)*pix, cy = v0 + (i/W+0.5)*pix;
		SP[i][0] = cx; SP[i][1] = cy; SP[i][2] = 1;
		if (!PT[i] || nT != 1) continue;
		{
			double best[2], bd = 1e300, gc[2]; int e, inside = 1;
			if (fabs(area) < 1e-18) continue;
			for (e = 0; e < 3; e++) if (s2 * ef(g[e], g[(e+1)%3], cx, cy) < 0) inside = 0;
			if (inside) continue;
			for (e = 0; e < 3; e++) {
				double *a = g[e], *b = g[(e+1)%3], dx = b[0]-a[0], dy = b[1]-a[1], tt, qx, qy, dd;
				tt = ((cx-a[0])*dx + (cy-a[1])*dy) / (dx*dx+dy*dy); if (tt < 0) tt = 0; if (tt > 1) tt = 1;
				qx = a[0]+tt*dx; qy = a[1]+tt*dy; dd = (qx-cx)*(qx-cx)+(qy-cy)*(qy-cy);
				if (dd < bd) { bd = dd; best[0] = qx; best[1] = qy; }
			}
			if (fabs(best[0]-cx) > 0.5*pix || fabs(best[1]-cy) > 0.5*pix) { SP[i][2] = 0; continue; }  /* (not the target's pixel) */
			gc[0] = (g[0][0]+g[1][0]+g[2][0])/3; gc[1] = (g[0][1]+g[1][1]+g[2][1])/3;
			{
				/* (into the target, still within the pixel: a quarter pixel or half way to the centroid) */
				double dx = gc[0]-best[0], dy = gc[1]-best[1], l = sqrt(dx*dx+dy*dy), step = fmin(0.25*pix, 0.5*l);
				if (l > 0) { SP[i][0] = best[0] + dx/l*step; SP[i][1] = best[1] + dy/l*step; } else { SP[i][0] = best[0]; SP[i][1] = best[1]; }
				if (fabs(SP[i][0]-cx) > 0.5*pix || fabs(SP[i][1]-cy) > 0.5*pix) { SP[i][0] = best[0]; SP[i][1] = best[1]; }
			}
		}
	}
	}
	/* (one target triangle: its plane, and whether the whole box is strictly in front of it) */
	target_plane_ok = 0;
	if (nT == 1) {
		double e1[3], e2[3]; sub(e1, T[0][1], T[0][0]); sub(e2, T[0][2], T[0][0]); cross(tf, e1, e2);
		tf[0] = -tf[0]; tf[1] = -tf[1]; tf[2] = -tf[2]; norm(tf); td = dot(tf, T[0][0]);
		target_plane_ok = 1;
		for (c = 0; c < 8; c++) if (dot(tf, corners[c]) - td <= 1e-4) target_plane_ok = 0;
	}
	/* E's edges, and its sheets: E triangles joined by shared edges (opposite windings) */
	nedges = 0;
	{
		int need = 1; while (need < 6*nE + 16) need <<= 1;
		if (need > hash_size) { free(hash); free(hash_gen); hash = malloc(sizeof(int)*need); hash_gen = calloc(need, sizeof(int)); hash_size = need; }
	}
	for (j = 0; j < nE; j++) { Tri *t = &tris[E[j]]; for (c = 0; c < 3; c++) face_edge[j][c] = edge_add(t->id[c], t->id[(c+1)%3], t->p[c], t->p[(c+1)%3], j, c); }
	memset(NC, 0, sizeof(int)*W*H); memset(K0, 0, sizeof(int)*W*H); memset(KD, 0, sizeof(int)*W*H); memset(ncov, 0, sizeof(int)*W*H); memset(covovf, 0, sizeof(int)*W*H);
	/* each E face: its projected box, its stamp radius bound, its edges; each target pixel's covering faces */
	for (j = 0; j < nE; j++) {
		Tri *t = &tris[E[j]]; double poly[4][3], g[4][2], lo2[2] = {1e30,1e30}, hi2[2] = {-1e30,-1e30}, area = 0, s, el[4];
		int m = clip_front(t->p, poly, 1e-3), x0, x1, y0, y1, xx, yy, e;
		if (m < 3) continue;
		for (c = 0; c < m; c++) { proj(poly[c], g[c]); for (k = 0; k < 2; k++) { if (g[c][k] < lo2[k]) lo2[k] = g[c][k]; if (g[c][k] > hi2[k]) hi2[k] = g[c][k]; } }
		for (c = 0; c < m; c++) area += g[c][0]*g[(c+1)%m][1] - g[(c+1)%m][0]*g[c][1];
		for (e = 0; e < m; e++) el[e] = sqrt((g[(e+1)%m][0]-g[e][0])*(g[(e+1)%m][0]-g[e][0]) + (g[(e+1)%m][1]-g[e][1])*(g[(e+1)%m][1]-g[e][1]));
		if (fabs(area) < 1e-18) continue;
		s = area > 0 ? 1 : -1;
		x0 = (int)floor((lo2[0]-u0)/pix - 0.5); x1 = (int)ceil((hi2[0]-u0)/pix - 0.5);
		y0 = (int)floor((lo2[1]-v0)/pix - 0.5); y1 = (int)ceil((hi2[1]-v0)/pix - 0.5);
		if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (x1 >= W) x1 = W-1; if (y1 >= H) y1 = H-1;
		for (yy = y0; yy <= y1; yy++) for (xx = x0; xx <= x1; xx++) {
			double cx, cy; int in = 1, q = yy*W+xx;
			if (!PT[q] || SP[q][2] == 0) continue;
			cx = SP[q][0]; cy = SP[q][1];
			/* (a front face covers a point open, a back face closed: a point on an edge two faces share is counted at
			most once for the front and at least once for the back, so the count never exceeds the truth; v9 was closed
			for both, and two front faces sharing an edge through the point counted twice) */
			for (e = 0; e < m && in; e++)
				if (s * ef(g[e], g[(e+1)%m], cx, cy) < (Esg[j] > 0 && g_back ? 1e-9 : -1e-9) * el[e]) in = 0;
			if (in) { if (Esg[j] > 0) NC[q]++; if (ncov[q] < MAXCOV) cov[q][ncov[q]++] = j; else covovf[q] = 1; }
		}
	}
	if (g_fast && !g_collect) for (i = 0; i < W*H; i++) if (PT[i] && SP[i][2] != 0 && !NC[i]) { dbg[0] = 1; return 5; }
	if (env_dump_edges) fclose(fopen(getenv("HV_DUMP_EDGES"), "w"));
	g_delta = delta; g_thetaT = thetaT;
	for (j = 0; j < nedges; j++) {
		Tri *t = &tris[E[edges[j].e0]]; double *e0 = t->p[edges[j].e1], *e1 = t->p[(edges[j].e1+1)%3];
		edge_target_plane[j] = target_plane_ok && fabs(dot(tf, e0) - td) < 1e-4 && fabs(dot(tf, e1) - td) < 1e-4;
	}
	/* each free edge's stamps (its own pixels, and the box's sweep), kept by edge */
	nfree = 0;
	for (j = 0; j < nedges; j++) {
		Edge *ed = &edges[j]; Tri *t = &tris[E[ed->e0]]; double *e0, *e1;
		edge_free[j] = -1;
		if (ed->count == 2 && ed->sign == 0) continue;           /* shared, opposite windings: interior */
		e0 = t->p[ed->e1]; e1 = t->p[(ed->e1+1)%3];
		if (target_plane_ok && fabs(dot(tf, e0) - td) < 1e-4 && fabs(dot(tf, e1) - td) < 1e-4) continue;
		edge_free[j] = j;
		if (g_fast) continue;                                    /* (its stamp when a patch meets it) */
		if (nfree >= MAXFREE) return 6;
		(*nfree_out)++;
		free_stamp(j);
		{
			FreeStamp *fs = &fst[j]; int x, y, w = fs->x1 - fs->x0 + 1;
			for (y = fs->y0; y <= fs->y1; y++) for (x = fs->x0; x <= fs->x1; x++) { int m = pool[fs->off + (y-fs->y0)*w + (x-fs->x0)]; K0[y*W+x] += m & 1; KD[y*W+x] += m >> 1 & 1; }
		}
		if (env_dump_edges) {
			int hit = 0, kill = fst[j].kill; double rmin = seg_dist(A, e0, e1); for (i = 0; i < W*H; i++) hit += free_marks(j, i%W, i/W) && PT[i];
			if (hit || kill) { FILE *f = fopen(getenv("HV_DUMP_EDGES"), "a");
				fprintf(f, "F %g %g %g  %g %g %g count %d sign %d r %g px %d kill %d faces %d %d\n", e0[0], e0[1], e0[2], e1[0], e1[1], e1[2], ed->count, ed->sign, rmin, hit, kill, ed->e0, ed->j1); fclose(f); }
		}
		nfree++;
	}
	/* E's sheets and their free edges */
	for (j = 0; j < nE; j++) uf[j] = j;
	for (j = 0; j < nedges; j++) if (edges[j].count == 2 && edges[j].sign == 0) { int ra = find(edges[j].e0), rb = find(edges[j].j1); if (ra != rb) uf[ra] = rb; }
	for (j = 0; j <= nE; j++) sh_first[j] = 0;
	for (j = 0; j < nE; j++) { sheet_of[j] = find(j); for (c = 0; c < 3; c++) if (edge_free[face_edge[j][c]] >= 0) sh_first[sheet_of[j] + 1]++; }
	for (j = 0; j < nE; j++) sh_first[j+1] += sh_first[j];
	if (sh_first[nE] > sh_items_cap) { sh_items_cap = sh_first[nE] * 2 + 64; sh_items = realloc(sh_items, sizeof(int)*sh_items_cap); }
	for (j = 0; j < nE; j++) sh_fill[j] = sh_first[j];
	for (j = 0; j < nE; j++) for (c = 0; c < 3; c++) if (edge_free[face_edge[j][c]] >= 0) sh_items[sh_fill[sheet_of[j]]++] = face_edge[j][c];
	/* a pixel passes when some face its ray crosses lies in a patch of E, grown only as far as any stamp could reach
	the pixel, with no free edge of the patch stamping the pixel */
	{
		int fails = 0, nc0 = 0, ncs = 0, k0s = 0, kds = 0;
		fbx0 = W; fby0 = H; fbx1 = -1; fby1 = -1; fcount = 0; f_axis[0] = f_axis[1] = f_axis[2] = 0;
		for (i = 0; i < W*H; i++) if (PT[i] && SP[i][2] != 0) {
			int ok = 0, cc, why0 = 0;
			int px = i%W, py = i/W; double slack = pix * 0.7072;
			(*px_out)++;
			/* (two arguments a pixel, either enough: mode 0 the signed count over E's front and back faces, mode 1 v9's
			count over the front faces alone, an edge shared with a back face then a boundary like a free edge. Mode 0
			loses where a segment pierces a solid E closes (+1 in, -1 out); mode 1 never does worse than v9) */
			int mode;
			for (mode = 0; mode < (g_back ? 2 : 1) && !ok; mode++)
			for (cc = 0; cc < ncov[i] && !ok; cc++) {
				int sp = 0, bad = 0, hits = 0, why = 0;
				if (mode == 0 && covovf[i] && g_back) break;
				if (mode == 1 && Esg[cov[i][cc]] < 0) continue;
				if (mode == 0 && sheet_clear(sheet_of[cov[i][cc]], px, py)) {
					int sn = 0, c2;
					for (c2 = 0; c2 < ncov[i]; c2++) if (sheet_of[cov[i][c2]] == sheet_of[cov[i][cc]]) sn += Esg[cov[i][c2]];
					if (sn >= 1) { ok = 1; continue; }
				}
				visit_id++;
				stack[sp++] = cov[i][cc]; visited[cov[i][cc]] = visit_id;
				while (sp && !bad) {
					int f = stack[--sp], e;
					for (e = 0; e < 3 && !bad; e++) {
						int ei = face_edge[f][e], fe = -1; Edge *ed = &edges[ei];
						if (edge_target_plane[ei]) continue;            /* (never crossed strictly between) */
						if (edge_free[ei] >= 0) fe = edge_free[ei];
						else if (mode == 1 && ed->count == 2 && ed->sign == 0 && Esg[ed->e0 == f ? ed->j1 : ed->e0] < 0) fe = ei;
						if (fe >= 0) { int m = free_marks(fe, px, py); if (m) {
							if (g_once) hits++;
							else { hits += fst[fe].kill ? 1000 : (m & 1) + (m >> 1 & 1); if (hits >= 1000) bad = 2; }
							if (g_collect && (m >> 1 & 1)) { int k2; for (k2 = 0; k2 < 3; k2++) f_axis[k2] += fabs(fst[fe].n[k2]) * g_h[k2]; }
							why = (m & 1) ? 2 : 1;
							if (env_trace && !fails) { Tri *tt = &tris[E[ed->e0]]; double *p0 = tt->p[ed->e1], *p1 = tt->p[(ed->e1+1)%3];
								fprintf(stderr, "pixel %d mode %d coverer %d (E %d) visited-from %d: free edge %g %g %g - %g %g %g count %d sign %d kill %d\n", i, mode, cc, E[cov[i][cc]], f, p0[0], p0[1], p0[2], p1[0], p1[1], p1[2], ed->count, ed->sign, fst[fe].kill); } }
							continue; }
						if (ed->count == 2 && ed->sign == 0) {
							int g = ed->e0 == f ? ed->j1 : ed->e0;
							if (visited[g] == visit_id) continue;
							/* (the patch stops at a shared edge whose own stamp misses the pixel: as the patch's
							boundary it changes nothing here) */
							if (!edge_hits(ei, px, py, slack)) continue;
							visited[g] = visit_id; stack[sp++] = g;
						}
					}
				}
				if (!bad) {
					int inpatch = 0, c2;
					for (c2 = 0; c2 < ncov[i]; c2++) if (visited[cov[i][c2]] == visit_id && (mode == 0 || Esg[cov[i][c2]] > 0)) inpatch += Esg[cov[i][c2]];
					if (inpatch - hits >= 1) ok = 1;
					if (env_trace && !fails) { int nv = 0, j2; for (j2 = 0; j2 < nE; j2++) nv += visited[j2] == visit_id;
						fprintf(stderr, "pixel %d mode %d coverer %d: patch %d faces, covers in it %d of %d, hits %d\n", i, mode, cc, nv, inpatch, ncov[i], hits); }
				}
				if (!ok && (why == 2 || bad == 2)) why0 = 1;
			}
			if (!ok) { fails++; if (!NC[i]) nc0++; else if (why0) k0s++; else kds++; ncs += NC[i];
				if (px < fbx0) fbx0 = px; if (px > fbx1) fbx1 = px; if (py < fby0) fby0 = py; if (py > fby1) fby1 = py;
				if (g_fast && !g_collect) break; }
		}
		dbg[0] = fails; dbg[1] = nc0; dbg[2] = ncs; dbg[3] = k0s; dbg[4] = kds;
		fcount = fails;
		if (fails) { f_u0 = u0; f_v0 = v0; f_pix = pix; memcpy(fA, A, sizeof fA); memcpy(fD, D, sizeof fD); memcpy(fU, U, sizeof fU); memcpy(fV, V, sizeof fV); }
		if (fails && env_dump && dump_ok) {
			FILE *f = fopen(getenv("HV_DUMP"), "w"); int x, y;
			fprintf(f, "A %g %g %g delta %g D %g %g %g U %g %g %g V %g %g %g W %d H %d pix %g u0 %g v0 %g\n", A[0], A[1], A[2], delta,
				D[0], D[1], D[2], U[0], U[1], U[2], V[0], V[1], V[2], W, H, pix, u0, v0);
			for (j = 0; j < nE; j++) { Tri *t = &tris[E[j]]; fprintf(f, "E %d", E[j]); for (c = 0; c < 3; c++) fprintf(f, " %g %g %g %d", t->p[c][0], t->p[c][1], t->p[c][2], t->id[c]); fprintf(f, "\n"); }
			for (i = 0; i < nT; i++) if (keepT[i]) { fprintf(f, "T"); for (c = 0; c < 3; c++) fprintf(f, " %g %g %g", T[i][c][0], T[i][c][1], T[i][c][2]); fprintf(f, "\n"); }
			for (y = 0; y < H; y++) { fprintf(f, "P"); for (x = 0; x < W; x++) { int q = y*W+x; if (!PT[q] || SP[q][2] == 0) fprintf(f, "    ."); else fprintf(f, " %d/%d/%d", NC[q], K0[q], KD[q]); } fprintf(f, "\n"); }
			for (i = 0; i < W*H; i++) if (PT[i] && SP[i][2] != 0 && NC[i] == 0) {
				double dir[3]; for (k = 0; k < 3; k++) dir[k] = D[k] + SP[i][0]*U[k] + SP[i][1]*V[k];
				fprintf(f, "Z %d %g %g %g\n", i, dir[0], dir[1], dir[2]);
			}
			fprintf(f, "B %g %g %g %g %g %g\n", lo[0], lo[1], lo[2], hi[0], hi[1], hi[2]);
			fclose(f);
			exit(0);
		}
		if (fails) return 5;
	}
	return 1;
}

static int grids[4], n_grids;   /* (the bake's grids for a triangle, coarse first; none: GMAX) */
/* HV1b: a failed triangle is proven again only where its pixels failed (g_clip): the pixels that held hold for every
target point inside them (the count at a pixel is an argument about the segments to those points alone), so the rest of
the triangle is the part inside the cone, from the failed prove's box centre, over the failing pixels' rectangle. That
part (the triangle clipped by the cone's four planes, a polygon of up to 7 corners, cut in a fan) is proven on its own:
its own frame and grid, its own separating faces (a face whose plane cuts the whole triangle may clear the part). The
rectangle is grown by a hundredth of a pixel against rounding. When the part is most of the triangle, or its proof fails,
the triangle is split in four as before. */
static int g_clip = 1, g_want_axis;
static int clip_poly(double (*in)[3], int n, double (*out)[3], const double *pl, double c)
{
	/* (keep pl . (x - fA) >= c (x - fA) . fD, pl a frame axis: the cone's side) */
	int i, m = 0; double f[8];
	for (i = 0; i < n; i++) { double r[3]; sub(r, in[i], fA); f[i] = dot(pl, r) - c * dot(fD, r); }
	for (i = 0; i < n; i++) {
		int j = (i+1) % n;
		if (f[i] >= 0) { memcpy(out[m++], in[i], sizeof(double)*3); }
		if ((f[i] >= 0) != (f[j] >= 0)) { double t = f[i] / (f[i] - f[j]); int k; for (k = 0; k < 3; k++) out[m][k] = in[i][k] + t*(in[j][k] - in[i][k]); m++; }
	}
	return m;
}
static double tri_area(double t[3][3]) { double e1[3], e2[3], c[3]; sub(e1, t[1], t[0]); sub(e2, t[2], t[0]); cross(c, e1, e2); return 0.5*sqrt(dot(c, c)); }
static long n_clip, n_clip_held;
static int prove_split(const double *lo, const double *hi, double t[3][3], int depth, int *ne, int *nf, int *px)
{
	int code, c, k, q, collect = g_collect;
	double m[3][3], sub4[4][3][3];
	memcpy(T[0], t, sizeof(double)*9); nT = 1;
	dump_ok = depth <= 0;
	g_collect = (g_clip && depth > 0) || g_want_axis;
	if (n_grids) {
		int g;
		for (g = 0; g < n_grids; g++) { g_grid = grids[g]; memcpy(T[0], t, sizeof(double)*9); nT = 1; code = prove(lo, hi, ne, nf, px); if (code == 1 || code == 2) break; }
		g_grid = GMAX;
	} else
	code = prove(lo, hi, ne, nf, px);
	g_collect = collect;
	if (code == 1 || code == 2 || depth <= 0 || code == 4) return code;
	if (g_clip && code == 5 && fcount > 0) {
		/* (the failing pixels' cone: four planes through the box centre) */
		double poly[2][8][3], gx0 = f_u0 + (fbx0 - 0.01)*f_pix, gx1 = f_u0 + (fbx1 + 1.01)*f_pix;
		double gy0 = f_v0 + (fby0 - 0.01)*f_pix, gy1 = f_v0 + (fby1 + 1.01)*f_pix, nu[3], nv[3], area = 0, whole = tri_area(t);
		int n = 3, b = 0, i;
		for (k = 0; k < 3; k++) { nu[k] = -fU[k]; nv[k] = -fV[k]; }
		memcpy(poly[0], t, sizeof(double)*9);
		n = clip_poly(poly[b], n, poly[!b], fU, gx0); b = !b;
		if (n >= 3) { n = clip_poly(poly[b], n, poly[!b], nu, -gx1); b = !b; }
		if (n >= 3) { n = clip_poly(poly[b], n, poly[!b], fV, gy0); b = !b; }
		if (n >= 3) { n = clip_poly(poly[b], n, poly[!b], nv, -gy1); b = !b; }
		if (n < 3) return 1;   /* (no part of the triangle in the failing pixels: cannot happen, the pixels hold a target point) */
		for (i = 1; i + 1 < n; i++) { double f3[3][3]; memcpy(f3[0], poly[b][0], sizeof(double)*3); memcpy(f3[1], poly[b][i], sizeof(double)*3); memcpy(f3[2], poly[b][i+1], sizeof(double)*3); area += tri_area(f3); }
		if (area < 0.7 * whole) {
			int held = 1;
			n_clip++;
			for (i = 1; i + 1 < n && held; i++) {
				double f3[3][3];
				memcpy(f3[0], poly[b][0], sizeof(double)*3); memcpy(f3[1], poly[b][i], sizeof(double)*3); memcpy(f3[2], poly[b][i+1], sizeof(double)*3);
				if (tri_area(f3) < 1e-12) continue;
				code = prove_split(lo, hi, f3, depth - 1, ne, nf, px);
				if (code != 1 && code != 2) held = 0;
			}
			if (held) { n_clip_held++; return 1; }
			/* (the part failed: the split in four as before, so the clip never loses a proof the fours would make) */
		}
	}
	for (c = 0; c < 3; c++) for (k = 0; k < 3; k++) m[c][k] = 0.5*(t[c][k] + t[(c+1)%3][k]);
	/* (corners 0-1-2, midpoints m0 = 01, m1 = 12, m2 = 20; the same winding) */
	for (k = 0; k < 3; k++) {
		sub4[0][0][k] = t[0][k]; sub4[0][1][k] = m[0][k]; sub4[0][2][k] = m[2][k];
		sub4[1][0][k] = m[0][k]; sub4[1][1][k] = t[1][k]; sub4[1][2][k] = m[1][k];
		sub4[2][0][k] = m[2][k]; sub4[2][1][k] = m[1][k]; sub4[2][2][k] = t[2][k];
		sub4[3][0][k] = m[0][k]; sub4[3][1][k] = m[1][k]; sub4[3][2][k] = m[2][k];
	}
	for (q = 0; q < 4; q++) {
		code = prove_split(lo, hi, sub4[q], depth - 1, ne, nf, px);
		if (code != 1 && code != 2) return code;
	}
	return 1;
}

/* HV1b: a box that fails is split in two, not in eight, across the axis that moves the failing pixels' sweeping edges
most (each edge's share: |n_k| h_k, n its plane's normal; the strip's width goes with their sum); the halves must both
hold. bdepth such splits at most, only for boxes no wider than g_bsplit_max */
static int g_bsplit; static double g_bsplit_max = 0.13;
static long n_bsplit;
static int prove_tri_box(const double *lo, const double *hi, double t[3][3], int tdepth, int bdepth, int *ne, int *nf, int *px)
{
	int code, k, ax = 0; double w[3], a[3], b[3], mid;
	g_want_axis = bdepth > 0;
	code = prove_split(lo, hi, t, tdepth, ne, nf, px);
	g_want_axis = 0;
	if (code == 1 || code == 2 || bdepth <= 0 || (code != 5 && code != 3)) return code;
	for (k = 0; k < 3; k++) if (hi[k] - lo[k] > g_bsplit_max + 1e-9) return code;
	for (k = 0; k < 3; k++) w[k] = f_axis[k];
	if (code != 5 || w[0] + w[1] + w[2] <= 0) for (k = 0; k < 3; k++) w[k] = hi[k] - lo[k];
	for (k = 1; k < 3; k++) if (w[k] > w[ax]) ax = k;
	n_bsplit++;
	mid = 0.5*(lo[ax] + hi[ax]);
	memcpy(a, lo, sizeof a); memcpy(b, hi, sizeof b); b[ax] = mid;
	code = prove_tri_box(a, b, t, tdepth, bdepth - 1, ne, nf, px);
	if (code != 1 && code != 2) return code;
	memcpy(a, lo, sizeof a); memcpy(b, hi, sizeof b); a[ax] = mid;
	return prove_tri_box(a, b, t, tdepth, bdepth - 1, ne, nf, px);
}

/* HV_SAMPLE=n: the aggressive check instead: rays from an n x n x n grid of the box to points of each target triangle
(its corners pulled 2% in, its centroid and edge midpoints); 0 if any ray reaches its target point before a
front-facing occluder (a ray's hit within 1e-3 of the end is the target itself) */
static int ray_hits(const double *o, const double *e, const int *cand, int ncand)
{
	double dir[3], len; int i;
	sub(dir, e, o); len = sqrt(dot(dir, dir)); if (len <= 0) return 0;
	for (i = 0; i < ncand; i++) {
		Tri *t = &tris[cand[i]]; double e1[3], e2[3], pv[3], tv[3], qv[3], det, u, v, tt;
		if (dot(t->f, o) - t->d <= 0) continue;        /* (the ray's start behind it: its back, not drawn) */
		sub(e1, t->p[1], t->p[0]); sub(e2, t->p[2], t->p[0]); cross(pv, dir, e2); det = dot(e1, pv);
		if (fabs(det) < 1e-14) continue;
		sub(tv, o, t->p[0]); u = dot(tv, pv) / det; if (u < 0 || u > 1) continue;
		cross(qv, tv, e1); v = dot(dir, qv) / det; if (v < 0 || u + v > 1) continue;
		tt = dot(e2, qv) / det; if (tt > 1e-9 && tt < 1 - 1e-3 / len) return 1;
	}
	return 0;
}

static int sample(const double *lo, const double *hi, int n)
{
	double sh_lo[3], sh_hi[3]; int i, c, k, a, b, d, j;
	static int cand[200000]; int ncand = 0;
	for (k = 0; k < 3; k++) { sh_lo[k] = lo[k]; sh_hi[k] = hi[k]; }
	for (i = 0; i < nT; i++) for (c = 0; c < 3; c++) for (k = 0; k < 3; k++) {
		if (T[i][c][k] < sh_lo[k]) sh_lo[k] = T[i][c][k]; if (T[i][c][k] > sh_hi[k]) sh_hi[k] = T[i][c][k]; }
	query_id++;
	{
		int x0=(int)floor((sh_lo[0]-glo[0])/gcell), x1=(int)floor((sh_hi[0]-glo[0])/gcell);
		int y0=(int)floor((sh_lo[1]-glo[1])/gcell), y1=(int)floor((sh_hi[1]-glo[1])/gcell);
		int z0=(int)floor((sh_lo[2]-glo[2])/gcell), z1=(int)floor((sh_hi[2]-glo[2])/gcell), x, y, z;
		if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (z0 < 0) z0 = 0;
		if (x1 >= gnx) x1 = gnx-1; if (y1 >= gny) y1 = gny-1; if (z1 >= gnz) z1 = gnz-1;
		for (x=x0;x<=x1;x++) for (y=y0;y<=y1;y++) for (z=z0;z<=z1;z++) {
			long cc = ((long)x*gny+y)*gnz+z; int s;
			for (s = grid_start[cc]; s < grid_start[cc+1]; s++) { int ti = grid_items[s]; if (stamp[ti] != query_id) { stamp[ti] = query_id; cand[ncand++] = ti; } }
		}
	}
	for (i = 0; i < nT; i++) {
		double pts[64][3], e1[3], e2[3], f[3], dd; int np = 0;
		sub(e1, T[i][1], T[i][0]); sub(e2, T[i][2], T[i][0]); cross(f, e1, e2); f[0] = -f[0]; f[1] = -f[1]; f[2] = -f[2];
		dd = dot(f, T[i][0]);
		{
			/* (a barycentric grid of HV_TPTS steps, pulled 1% inside) */
			int st = getenv("HV_TPTS") ? atoi(getenv("HV_TPTS")) : 2, aa, bb;
			np = 0;
			for (aa = 0; aa <= st; aa++) for (bb = 0; bb <= st - aa; bb++) {
				double wa = (double)aa/st, wb = (double)bb/st, wc = 1 - wa - wb, pull = getenv("HV_PULL") ? atof(getenv("HV_PULL")) : 0.01;
				wa = pull/3 + (1-pull)*wa; wb = pull/3 + (1-pull)*wb; wc = pull/3 + (1-pull)*wc;
				if (np < 64) { for (k = 0; k < 3; k++) pts[np][k] = wa*T[i][0][k] + wb*T[i][1][k] + wc*T[i][2][k]; np++; }
			}
		}
		for (a = 0; a < n; a++) for (b = 0; b < n; b++) for (d = 0; d < n; d++) {
			double o[3] = { lo[0] + (hi[0]-lo[0])*(n > 1 ? (double)a/(n-1) : 0.5), lo[1] + (hi[1]-lo[1])*(n > 1 ? (double)b/(n-1) : 0.5),
				lo[2] + (hi[2]-lo[2])*(n > 1 ? (double)d/(n-1) : 0.5) };
			if (dot(f, o) - dd <= 0) continue;   /* (the target faces away from this point) */
			for (j = 0; j < np; j++) if (!ray_hits(o, pts[j], cand, ncand)) {
				if (getenv("HV_SAMPLE_PRINT")) {
					/* (the seen ray, and the occluders it nearly hits: the least barycentric miss) */
					int q2, best[4] = {-1,-1,-1,-1}; double bm[4] = {1e9,1e9,1e9,1e9};
					fprintf(stderr, "SEEN target %d eye %.6f %.6f %.6f point %.6f %.6f %.6f\n", i, o[0], o[1], o[2], pts[j][0], pts[j][1], pts[j][2]);
					for (q2 = 0; q2 < ncand; q2++) {
						Tri *t = &tris[cand[q2]]; double e1[3], e2[3], pv[3], tv[3], qv[3], det, u, v, tt, dir[3], miss;
						if (dot(t->f, o) - t->d <= 0) continue;
						sub(dir, pts[j], o); sub(e1, t->p[1], t->p[0]); sub(e2, t->p[2], t->p[0]); cross(pv, dir, e2); det = dot(e1, pv);
						if (fabs(det) < 1e-14) continue;
						sub(tv, o, t->p[0]); u = dot(tv, pv) / det; cross(qv, tv, e1); v = dot(dir, qv) / det; tt = dot(e2, qv) / det;
						if (tt <= 0 || tt >= 1) continue;
						miss = fmax(fmax(-u, -v), u + v - 1);
						{ int z; for (z = 0; z < 4; z++) if (miss < bm[z]) { int y2; for (y2 = 3; y2 > z; y2--) { bm[y2] = bm[y2-1]; best[y2] = best[y2-1]; } bm[z] = miss; best[z] = cand[q2]; break; } }
					}
					{ int z; for (z = 0; z < 4; z++) if (best[z] >= 0) { Tri *t = &tris[best[z]]; fprintf(stderr, "  near occluder %d miss %.3g ids %d %d %d: %.4f %.4f %.4f / %.4f %.4f %.4f / %.4f %.4f %.4f\n", best[z], bm[z], t->id[0], t->id[1], t->id[2], t->p[0][0], t->p[0][1], t->p[0][2], t->p[1][0], t->p[1][1], t->p[1][2], t->p[2][0], t->p[2][1], t->p[2][2]); } }
				}
				return 0; }
		}
	}
	return 1;
}

/* ======================================================================== the bake (HV1)

  hv_prove --bake OCCLUDERS.bin TARGETS.bin FLOORS.bin OUT.bin [--sample N --seed S] [--jobs J] [--tri-level L]
               [--vis-res R] [--check] [--cells-out FILE]

The eye region: over each reachable floor, columns 1/16 wu apart, from 0.15 to 2.0 wu above it, under the first surface
above (less 0.125), at points at least 0.125 wu from every opaque surface; each point's 0.125 wu sub-box takes its
bounds (the column's half step in x and y, the run's half step in z, never past the sub-box's cube).

The cells: an octree of cubes, 2 wu (level 0), 1 wu (1), 0.5 wu (2), 0.25 (3), the sub-boxes 0.125 (4), and each
sub-box's eighths (5, the leaves). A node's box is the union of its sub-boxes' bounds. Levels 0-2 are the cells whose
sets are written.

For each 2 wu cell and each target meshlet M, hide(node, pending triangles):
- a cell node (levels 0-2) from whose eye points (an id cube map each) M is seen: M is in its set, no proof (its child
  cells are still asked);
- the whole of pending at once (one prove); then each pending triangle on its own (levels >= tri-level, split as the
  prototype), the proven ones dropped for the node and everything under it (a proof for a box holds for any box
  inside it);
- else the children: a cell node asks every child (each child cell's own answer), a smaller node stops at the first
  child that fails. A leaf that fails: M is in the set. */

#define SUBE 0.125
#define STEPC (1.0/16)
#define EYE_LOW 0.15
#define EYE_HIGH 2.0
#define WALL 0.125
#define LEVELS 6                 /* 2, 1, 0.5, 0.25, 0.125 (sub-boxes), eighths */
static const double LSIZE[5] = { 2.0, 1.0, 0.5, 0.25, 0.125 };

typedef struct { int ntri, flags; double (*t)[3][3]; int *group; int ngroup; int *perm; } Target;
static Target *tg; static int ntg;

typedef struct { long k[3]; double lo[3], hi[3]; int used; } SubBox;
static SubBox *sb; static long sb_cap, sb_n;
static unsigned long sb_hash(const long *k) { return ((unsigned long)k[0] * 73856093u) ^ ((unsigned long)k[1] * 19349663u) ^ ((unsigned long)k[2] * 83492791u); }
static SubBox *sb_get(const long *k)
{
	unsigned long h;
	if (sb_n * 2 >= sb_cap) {
		SubBox *old = sb; long oc = sb_cap, i;
		sb_cap = sb_cap ? sb_cap * 2 : 1 << 16; sb = calloc(sb_cap, sizeof(SubBox)); sb_n = 0;
		for (i = 0; i < oc; i++) if (old[i].used) { SubBox *n = sb_get(old[i].k); *n = old[i]; }
		free(old);
	}
	h = sb_hash(k) & (sb_cap - 1);
	while (sb[h].used) { if (sb[h].k[0] == k[0] && sb[h].k[1] == k[1] && sb[h].k[2] == k[2]) return &sb[h]; h = (h + 1) & (sb_cap - 1); }
	sb[h].used = 1; memcpy(sb[h].k, k, sizeof(long)*3); sb_n++;
	sb[h].lo[0] = sb[h].lo[1] = sb[h].lo[2] = 1e30; sb[h].hi[0] = sb[h].hi[1] = sb[h].hi[2] = -1e30;
	return &sb[h];
}

static double tri_z_on(double t[3][3], double x, double y, double tol, int *ok)
{
	double det = (t[1][0]-t[0][0])*(t[2][1]-t[0][1]) - (t[2][0]-t[0][0])*(t[1][1]-t[0][1]), a, b;
	*ok = 0; if (fabs(det) < 1e-12) return 0;
	a = ((x-t[0][0])*(t[2][1]-t[0][1]) - (t[2][0]-t[0][0])*(y-t[0][1])) / det;
	b = ((t[1][0]-t[0][0])*(y-t[0][1]) - (x-t[0][0])*(t[1][1]-t[0][1])) / det;
	if (a < -tol || b < -tol || a + b > 1 + tol) return 0;
	*ok = 1; return t[0][2] + a*(t[1][2]-t[0][2]) + b*(t[2][2]-t[0][2]);
}

static double point_tri_dist2(const double *p, double t[3][3])
{
	/* (Ericson's closest point on a triangle) */
	double *a = t[0], *b = t[1], *c = t[2], ab[3], ac[3], ap[3], bp[3], cp[3], q[3], d1, d2, d3, d4, d5, d6, va, vb, vc, v, w, den;
	int k;
	sub(ab, b, a); sub(ac, c, a); sub(ap, p, a); d1 = dot(ab, ap); d2 = dot(ac, ap);
	if (d1 <= 0 && d2 <= 0) { memcpy(q, a, sizeof q); goto done; }
	sub(bp, p, b); d3 = dot(ab, bp); d4 = dot(ac, bp);
	if (d3 >= 0 && d4 <= d3) { memcpy(q, b, sizeof q); goto done; }
	vc = d1*d4 - d3*d2;
	if (vc <= 0 && d1 >= 0 && d3 <= 0) { v = d1/(d1-d3); for (k = 0; k < 3; k++) q[k] = a[k] + v*ab[k]; goto done; }
	sub(cp, p, c); d5 = dot(ab, cp); d6 = dot(ac, cp);
	if (d6 >= 0 && d5 <= d6) { memcpy(q, c, sizeof q); goto done; }
	vb = d5*d2 - d1*d6;
	if (vb <= 0 && d2 >= 0 && d6 <= 0) { w = d2/(d2-d6); for (k = 0; k < 3; k++) q[k] = a[k] + w*ac[k]; goto done; }
	va = d3*d6 - d5*d4;
	if (va <= 0 && (d4-d3) >= 0 && (d5-d6) >= 0) { w = (d4-d3)/((d4-d3)+(d5-d6)); for (k = 0; k < 3; k++) q[k] = b[k] + w*(c[k]-b[k]); goto done; }
	den = 1.0/(va+vb+vc); v = vb*den; w = vc*den; for (k = 0; k < 3; k++) q[k] = a[k] + ab[k]*v + ac[k]*w;
done:
	{ double r[3]; sub(r, p, q); return dot(r, r); }
}

/* (a 2D grid of the occluders by xy, for the ceiling over a column) */
#define CB 1.0
static int *cb_start, *cb_items, cbx0, cby0, cbnx, cbny;
static void build_columns(void)
{
	double lo[2] = {1e30, 1e30}, hi[2] = {-1e30, -1e30}; int i, x, y, *cnt; long total = 0;
	for (i = 0; i < ntris; i++) { int k; for (k = 0; k < 2; k++) { if (tris[i].lo[k] < lo[k]) lo[k] = tris[i].lo[k]; if (tris[i].hi[k] > hi[k]) hi[k] = tris[i].hi[k]; } }
	cbx0 = (int)floor(lo[0]/CB); cby0 = (int)floor(lo[1]/CB); cbnx = (int)floor(hi[0]/CB) - cbx0 + 1; cbny = (int)floor(hi[1]/CB) - cby0 + 1;
	cnt = calloc((long)cbnx*cbny + 1, sizeof(int)); cb_start = calloc((long)cbnx*cbny + 1, sizeof(int));
	for (i = 0; i < ntris; i++) for (x = (int)floor(tris[i].lo[0]/CB); x <= (int)floor(tris[i].hi[0]/CB); x++) for (y = (int)floor(tris[i].lo[1]/CB); y <= (int)floor(tris[i].hi[1]/CB); y++) { cnt[(long)(x-cbx0)*cbny + (y-cby0)]++; total++; }
	for (i = 0; i < cbnx*cbny; i++) cb_start[i+1] = cb_start[i] + cnt[i];
	cb_items = malloc(sizeof(int)*(total+1)); memset(cnt, 0, sizeof(int)*cbnx*cbny);
	for (i = 0; i < ntris; i++) for (x = (int)floor(tris[i].lo[0]/CB); x <= (int)floor(tris[i].hi[0]/CB); x++) for (y = (int)floor(tris[i].lo[1]/CB); y <= (int)floor(tris[i].hi[1]/CB); y++) { long c = (long)(x-cbx0)*cbny + (y-cby0); cb_items[cb_start[c] + cnt[c]++] = i; }
	free(cnt);
}

static int clear_of_walls(const double *p)
{
	int x0 = (int)floor((p[0]-WALL-glo[0])/gcell), x1 = (int)floor((p[0]+WALL-glo[0])/gcell);
	int y0 = (int)floor((p[1]-WALL-glo[1])/gcell), y1 = (int)floor((p[1]+WALL-glo[1])/gcell);
	int z0 = (int)floor((p[2]-WALL-glo[2])/gcell), z1 = (int)floor((p[2]+WALL-glo[2])/gcell), x, y, z, s, k;
	if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (z0 < 0) z0 = 0;
	if (x1 >= gnx) x1 = gnx-1; if (y1 >= gny) y1 = gny-1; if (z1 >= gnz) z1 = gnz-1;
	for (x = x0; x <= x1; x++) for (y = y0; y <= y1; y++) for (z = z0; z <= z1; z++) {
		long cc = ((long)x*gny+y)*gnz+z;
		for (s = grid_start[cc]; s < grid_start[cc+1]; s++) {
			Tri *t = &tris[grid_items[s]]; int far = 0;
			for (k = 0; k < 3; k++) if (p[k] < t->lo[k] - WALL || p[k] > t->hi[k] + WALL) far = 1;
			if (far) continue;
			if (point_tri_dist2(p, t->p) < WALL*WALL) return 0;
		}
	}
	return 1;
}

static int no_seam_fix;
static void eye_region(const char *floors_path)
{
	FILE *f = fopen(floors_path, "rb"); int32_t n; int i;
	if (!f || fread(&n, 4, 1, f) != 1) { fprintf(stderr, "bad floors\n"); exit(2); }
	build_columns();
	for (i = 0; i < n; i++) {
		float v[9]; double t[3][3], lo[2], hi[2]; long ix, iy; int c, k;
		if (fread(v, 4, 9, f) != 9) { fprintf(stderr, "short floors\n"); exit(2); }
		for (c = 0; c < 3; c++) for (k = 0; k < 3; k++) t[c][k] = v[c*3+k];
		for (k = 0; k < 2; k++) { lo[k] = fmin(t[0][k], fmin(t[1][k], t[2][k])); hi[k] = fmax(t[0][k], fmax(t[1][k], t[2][k])); }
		for (ix = (long)floor(lo[0]/STEPC - 0.5); ix <= (long)ceil(hi[0]/STEPC); ix++)
		for (iy = (long)floor(lo[1]/STEPC - 0.5); iy <= (long)ceil(hi[1]/STEPC); iy++) {
			double x = (ix + 0.5)*STEPC, y = (iy + 0.5)*STEPC, fz, ceiling = 1e30, bottom, top, z; int ok;
			fz = tri_z_on(t, x, y, 1e-9, &ok); if (!ok) continue;
			{
				int bx = (int)floor(x/CB) - cbx0, by = (int)floor(y/CB) - cby0, s;
				if (bx >= 0 && by >= 0 && bx < cbnx && by < cbny) {
					long cc = (long)bx*cbny + by;
					for (s = cb_start[cc]; s < cb_start[cc+1]; s++) { int ok2; double zz = tri_z_on(tris[cb_items[s]].p, x, y, 1e-9, &ok2);
						if (ok2 && zz > fz + 1e-3 && zz < ceiling) ceiling = zz; }
				}
			}
			bottom = fz + EYE_LOW; top = fmin(fz + EYE_HIGH, ceiling - fmax(0.05, WALL));
			for (z = bottom; z <= top + 1e-9; z += STEPC) {
				double p[3] = { x, y, z }, zl = fmax(bottom, z - STEPC/2), zh = fmin(top, z + STEPC/2); long key[3], kz;
				if (!clear_of_walls(p)) continue;
				key[0] = (long)floor(x/SUBE); key[1] = (long)floor(y/SUBE);
				/* (the point's half step in z goes to every sub-box cube it reaches: a run's points do not line up with
				the cubes' faces, and a reach clipped to the point's own cube leaves an unbaked slice at each face) */
				if (no_seam_fix) { long k0 = (long)floor(z/SUBE); zl = fmax(zl, k0*SUBE); zh = fmin(zh, (k0+1)*SUBE); }
				for (kz = (long)floor(zl/SUBE); kz <= (long)floor(zh/SUBE); kz++) {
					SubBox *b; key[2] = kz;
					if (kz*SUBE >= zh) continue;
					b = sb_get(key);
					if (x < b->lo[0]) b->lo[0] = x; if (x > b->hi[0]) b->hi[0] = x;
					if (y < b->lo[1]) b->lo[1] = y; if (y > b->hi[1]) b->hi[1] = y;
					if (fmax(zl, kz*SUBE) < b->lo[2]) b->lo[2] = fmax(zl, kz*SUBE);
					if (fmin(zh, (kz+1)*SUBE) > b->hi[2]) b->hi[2] = fmin(zh, (kz+1)*SUBE);
				}
			}
		}
	}
	fclose(f);
	{
		long i2; for (i2 = 0; i2 < sb_cap; i2++) if (sb[i2].used) { SubBox *b = &sb[i2]; int k;
			b->lo[0] -= STEPC/2; b->lo[1] -= STEPC/2; b->hi[0] += STEPC/2; b->hi[1] += STEPC/2;
			for (k = 0; k < 3; k++) { double base = b->k[k]*SUBE; if (b->lo[k] < base) b->lo[k] = base; if (b->hi[k] > base + SUBE) b->hi[k] = base + SUBE; } }
	}
}

static void load_targets(const char *path)
{
	FILE *f = fopen(path, "rb"); int32_t n, hd[2]; int i, j, c, k;
	if (!f || fread(&n, 4, 1, f) != 1) { fprintf(stderr, "bad targets\n"); exit(2); }
	ntg = n; tg = calloc(n, sizeof(Target));
	for (i = 0; i < n; i++) {
		if (fread(hd, 4, 2, f) != 2) exit(2);
		tg[i].flags = hd[0]; tg[i].ntri = hd[1]; tg[i].t = malloc(sizeof(double)*9*(hd[1] ? hd[1] : 1));
		for (j = 0; j < hd[1]; j++) { float v[9]; if (fread(v, 4, 9, f) != 9) exit(2); for (c = 0; c < 3; c++) for (k = 0; k < 3; k++) tg[i].t[j][c][k] = v[c*3+k]; }
	}
	fclose(f);
}

/* each meshlet's patches: its triangles joined across shared corners where coplanar (normals within 0.999, each
corner within 1e-3 of the other's plane), a patch of more than GROUP_MAX cut at its centroids' median along its widest
axis; a patch is proven at once before its triangles one by one */
#define GROUP_MAX 64
static int group_max = GROUP_MAX;
static double group_dot = 0.9;     /* (two triangles join a patch when their normals agree this well; any set is proven soundly) */
static void split_group(Target *g, int *idx, int n, int *next)
{
	double lo[3] = {1e30,1e30,1e30}, hi[3] = {-1e30,-1e30,-1e30}; int i, k, ax = 0;
	if (n <= group_max) { for (i = 0; i < n; i++) g->group[idx[i]] = *next; (*next)++; return; }
	for (i = 0; i < n; i++) for (k = 0; k < 3; k++) { double c = (g->t[idx[i]][0][k] + g->t[idx[i]][1][k] + g->t[idx[i]][2][k])/3; if (c < lo[k]) lo[k] = c; if (c > hi[k]) hi[k] = c; }
	for (k = 1; k < 3; k++) if (hi[k]-lo[k] > hi[ax]-lo[ax]) ax = k;
	/* (sort by the centroid on that axis, then halve) */
	for (i = 1; i < n; i++) { int v = idx[i], j = i - 1; double cv = g->t[v][0][ax]+g->t[v][1][ax]+g->t[v][2][ax];
		while (j >= 0 && g->t[idx[j]][0][ax]+g->t[idx[j]][1][ax]+g->t[idx[j]][2][ax] > cv) { idx[j+1] = idx[j]; j--; } idx[j+1] = v; }
	split_group(g, idx, n/2, next); split_group(g, idx + n/2, n - n/2, next);
}
static void bisect(Target *g, int *idx, int n)
{
	double lo[3] = {1e30,1e30,1e30}, hi[3] = {-1e30,-1e30,-1e30}; int i, k, ax = 0;
	if (n <= 1) return;
	for (i = 0; i < n; i++) for (k = 0; k < 3; k++) { double c = g->t[idx[i]][0][k] + g->t[idx[i]][1][k] + g->t[idx[i]][2][k]; if (c < lo[k]) lo[k] = c; if (c > hi[k]) hi[k] = c; }
	for (k = 1; k < 3; k++) if (hi[k]-lo[k] > hi[ax]-lo[ax]) ax = k;
	for (i = 1; i < n; i++) { int v = idx[i], j = i - 1; double cv = g->t[v][0][ax]+g->t[v][1][ax]+g->t[v][2][ax];
		while (j >= 0 && g->t[idx[j]][0][ax]+g->t[idx[j]][1][ax]+g->t[idx[j]][2][ax] > cv) { idx[j+1] = idx[j]; j--; } idx[j+1] = v; }
	bisect(g, idx, n/2); bisect(g, idx + n/2, n - n/2);
}
static void make_groups(void)
{
	int m, i, j, c, d, k;
	for (m = 0; m < ntg; m++) {
		tg[m].perm = malloc(sizeof(int)*(tg[m].ntri+1));
		for (i = 0; i < tg[m].ntri; i++) tg[m].perm[i] = i;
		bisect(&tg[m], tg[m].perm, tg[m].ntri);
	}
	for (m = 0; m < ntg; m++) {
		Target *g = &tg[m]; int n = g->ntri, *par = malloc(sizeof(int)*(n+1)), *idx = malloc(sizeof(int)*(n+1)), next = 0, r;
		double (*nn)[3] = malloc(sizeof(double)*3*(n+1)), *dd = malloc(sizeof(double)*(n+1));
		g->group = malloc(sizeof(int)*(n+1));
		for (i = 0; i < n; i++) { double e1[3], e2[3]; sub(e1, g->t[i][1], g->t[i][0]); sub(e2, g->t[i][2], g->t[i][0]); cross(nn[i], e1, e2); norm(nn[i]); dd[i] = dot(nn[i], g->t[i][0]); par[i] = i; }
		for (i = 0; i < n; i++) for (j = i+1; j < n; j++) {
			int share = 0, ok = 1;
			if (dot(nn[i], nn[j]) < group_dot) continue;
			for (c = 0; c < 3 && !share; c++) for (d = 0; d < 3; d++) if (g->t[i][c][0] == g->t[j][d][0] && g->t[i][c][1] == g->t[j][d][1] && g->t[i][c][2] == g->t[j][d][2]) { share = 1; break; }
			if (!share) continue;
			if (group_dot >= 0.999) for (c = 0; c < 3; c++) if (fabs(dot(nn[i], g->t[j][c]) - dd[i]) > 1e-3 || fabs(dot(nn[j], g->t[i][c]) - dd[j]) > 1e-3) ok = 0;
			if (!ok) continue;
			{ int a = i, b = j; while (par[a] != a) a = par[a]; while (par[b] != b) b = par[b]; if (a != b) par[a] = b; }
		}
		for (r = 0; r < n; r++) {
			int root = r, cnt = 0; while (par[root] != root) root = par[root];
			if (root != r) continue;
			for (i = 0; i < n; i++) { int q = i; while (par[q] != q) q = par[q]; if (q == root) idx[cnt++] = i; }
			split_group(g, idx, cnt, &next);
		}
		g->ngroup = next;
		(void)k;
		free(par); free(idx); free(nn); free(dd);
	}
}

/* ---- the tree of one 2 wu cell */
typedef struct Node { int level; long key[3]; double lo[3], hi[3]; int child[8], nchild; int sub; unsigned char *hid, *vis; } Node;
static Node *nodes; static int nnodes, nodes_cap;
static int new_node(int level, const long *key)
{
	Node *n;
	if (nnodes == nodes_cap) { nodes_cap = nodes_cap ? nodes_cap*2 : 1024; nodes = realloc(nodes, sizeof(Node)*nodes_cap); }
	n = &nodes[nnodes]; memset(n, 0, sizeof *n); n->level = level; memcpy(n->key, key, sizeof(long)*3); n->sub = -1;
	n->lo[0] = n->lo[1] = n->lo[2] = 1e30; n->hi[0] = n->hi[1] = n->hi[2] = -1e30;
	return nnodes++;
}
/* (subs[a..b) are the node's sub-boxes) */
static int build_node(int level, const long *key, SubBox **subs, int count)
{
	int id = new_node(level, key), i, k;
	for (i = 0; i < count; i++) for (k = 0; k < 3; k++) { if (subs[i]->lo[k] < nodes[id].lo[k]) nodes[id].lo[k] = subs[i]->lo[k]; if (subs[i]->hi[k] > nodes[id].hi[k]) nodes[id].hi[k] = subs[i]->hi[k]; }
	if (level == 4) { nodes[id].sub = (int)(subs[0] - sb); return id; }
	{
		/* (group the sub-boxes by their child cube) */
		SubBox **grp[8]; int gn[8] = {0}, c; long ck[8][3];
		double size = LSIZE[level+1];
		for (c = 0; c < 8; c++) grp[c] = malloc(sizeof(SubBox*)*count);
		for (i = 0; i < count; i++) {
			int idx = 0; for (k = 0; k < 3; k++) { long q = (long)floor((subs[i]->k[k] + 0.5)*SUBE/size); if (q - key[k]*2 > 0) idx |= 1 << k; }
			for (k = 0; k < 3; k++) ck[idx][k] = key[k]*2 + (idx >> k & 1);
			grp[idx][gn[idx]++] = subs[i];
		}
		for (c = 0; c < 8; c++) {
			if (gn[c]) { int ch = build_node(level+1, ck[c], grp[c], gn[c]); nodes[id].child[nodes[id].nchild++] = ch; }
			free(grp[c]);
		}
	}
	return id;
}

/* ---- visible from a point: an id cube map (the targets' triangles, the opaque ones depth-tested and writing depth,
the others tested only), near-clipped */
static int vis_res = 64, cube_dbg = -1, cube_dbg_t[512*512];
static float *zb; static int *ib;
static void cube_visible(const double *o, unsigned char *seen)
{
	static const int ax[6][3][3] = {
		{{1,0,0},{0,1,0},{0,0,1}}, {{-1,0,0},{0,-1,0},{0,0,1}}, {{0,1,0},{-1,0,0},{0,0,1}},
		{{0,-1,0},{1,0,0},{0,0,1}}, {{0,0,1},{1,0,0},{0,1,0}}, {{0,0,-1},{1,0,0},{0,-1,0}} };
	int face, pass, m, j, i, R = vis_res;
	if (!zb) { zb = malloc(sizeof(float)*R*R); ib = malloc(sizeof(int)*R*R); }
	for (face = 0; face < 6; face++) {
		for (i = 0; i < R*R; i++) { zb[i] = 1e30f; ib[i] = -1; }
		for (pass = 0; pass < 2; pass++) for (m = 0; m < ntg; m++) {
			int occl = (tg[m].flags & 1) && !(tg[m].flags & 2);
			if (occl != (pass == 0)) continue;
			for (j = 0; j < tg[m].ntri; j++) {
				double (*p)[3] = tg[m].t[j], v[3][3], e1[3], e2[3], nn[3], poly[8][3], s[8][2];
				int k, a, np = 0, x0, x1, y0, y1, x, y, q;
				sub(e1, p[1], p[0]); sub(e2, p[2], p[0]); cross(nn, e1, e2);
				{ double r[3]; sub(r, o, p[0]); if (dot(nn, r) >= 0) continue; }   /* (the front faces away from the winding's normal) */
				for (k = 0; k < 3; k++) { double r[3]; sub(r, p[k], o); for (a = 0; a < 3; a++) v[k][a] = r[0]*ax[face][a][0] + r[1]*ax[face][a][1] + r[2]*ax[face][a][2]; }
				/* (clip to forward >= 0.01) */
				for (k = 0; k < 3; k++) {
					double *c0 = v[k], *c1 = v[(k+1)%3];
					if (c0[0] >= 0.01) { memcpy(poly[np++], c0, sizeof(double)*3); }
					if ((c0[0] >= 0.01) != (c1[0] >= 0.01)) { double t = (0.01 - c0[0])/(c1[0]-c0[0]); for (a = 0; a < 3; a++) poly[np][a] = c0[a] + t*(c1[a]-c0[a]); np++; }
				}
				if (np < 3) continue;
				for (k = 0; k < np; k++) { s[k][0] = (poly[k][1]/poly[k][0]*0.5 + 0.5)*R; s[k][1] = (poly[k][2]/poly[k][0]*0.5 + 0.5)*R; }
				for (q = 1; q + 1 < np; q++) {
					double *A0 = s[0], *A1 = s[q], *A2 = s[q+1], det;
					double z0 = poly[0][0], z1 = poly[q][0], z2 = poly[q+1][0];
					x0 = (int)floor(fmin(A0[0], fmin(A1[0], A2[0]))); x1 = (int)ceil(fmax(A0[0], fmax(A1[0], A2[0])));
					y0 = (int)floor(fmin(A0[1], fmin(A1[1], A2[1]))); y1 = (int)ceil(fmax(A0[1], fmax(A1[1], A2[1])));
					if (x1 < 0 || y1 < 0 || x0 >= R || y0 >= R) continue;
					if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (x1 >= R) x1 = R-1; if (y1 >= R) y1 = R-1;
					det = (A1[0]-A0[0])*(A2[1]-A0[1]) - (A2[0]-A0[0])*(A1[1]-A0[1]);
					if (fabs(det) < 1e-12) continue;
					for (y = y0; y <= y1; y++) for (x = x0; x <= x1; x++) {
						double px = x + 0.5, py = y + 0.5, l1, l2, l0, z;
						l1 = ((px-A0[0])*(A2[1]-A0[1]) - (A2[0]-A0[0])*(py-A0[1])) / det;
						l2 = ((A1[0]-A0[0])*(py-A0[1]) - (px-A0[0])*(A1[1]-A0[1])) / det;
						l0 = 1 - l1 - l2;
						/* (an occluder covers its edges' pixels with a hair to spare: the eye points and the
						corners lie on fine grids, so a pixel's centre often falls exactly on a shared edge, where
						rounding would open a crack between two triangles that the proof joins) */
						if (occl ? (l0 < -1e-7 || l1 < -1e-7 || l2 < -1e-7) : (l0 < 0 || l1 < 0 || l2 < 0)) continue;
						/* (depth: 1/z is linear on the screen) */
						z = 1.0 / (l0/z0 + l1/z1 + l2/z2);
						if (occl) { if (z < zb[y*R+x]) { zb[y*R+x] = (float)z; ib[y*R+x] = m; if (m == cube_dbg) cube_dbg_t[y*R+x] = j; } }
						else if (z < zb[y*R+x] * (1 - 1e-6)) { seen[m] = 1; if (m == cube_dbg) fprintf(stderr, "CUBE far m %d tri %d face %d px %d %d z %.6f zb %.6f (owner %d) eye %.5f %.5f %.5f\n", m, j, face, x, y, z, zb[y*R+x], ib[y*R+x], o[0], o[1], o[2]); }
					}
				}
			}
		}
		for (i = 0; i < R*R; i++) if (ib[i] >= 0) { seen[ib[i]] = 1; if (ib[i] == cube_dbg) fprintf(stderr, "CUBE near m %d tri %d face %d px %d %d z %.6f eye %.5f %.5f %.5f\n", ib[i], cube_dbg_t[i], face, i % R, i / R, zb[i], o[0], o[1], o[2]); }
	}
}

/* ---- the proof over the tree */
static int tri_level = 3, split_depth = 2;
/* the finest cells written (0 = 2 wu, 1 = 1 wu, 2 = 0.5 wu) and the smallest boxes proven (4 = the 0.125 wu sub-boxes,
5 = their eighths) */
static int out_level = 2, leaf_level = 5;
static long n_whole, n_tri, n_hidden[3], n_cells[3], n_vis[3];
static long lv_w[6], lv_ws[6], lv_t[6], lv_ts[6], lv_g[6], lv_gs[6]; static double lv_wt[6], lv_tt[6], lv_gt[6];
static int use_groups = 1;
/* (each meshlet's last failing leaf: a node's children are asked nearest it first, so a pair that fails fails early;
the answer is the same in any order) */
static double (*hot)[3]; static unsigned char *has_hot;
static double out_t[2]; static long out_n[2], n_check_fail;
/* (above the leaves a triangle gets the inner grids and splits: a failure there is asked again in the smaller boxes) */
static int inner_split = 0, inner_grids[4] = {16}, n_inner_grids = 1, full_from = 4;
static double now_s(void);
static int *pend_pool[LEVELS + 2];
static void mark_hidden(int id, int m)
{
	int c; Node *n = &nodes[id];
	if (n->level > out_level) return;
	n->hid[m] = 1;
	for (c = 0; c < n->nchild; c++) mark_hidden(n->child[c], m);
}
/* the triangle tree's prove: the pending triangles of perm[a..b) at once (not at the top: the whole meshlet was tried),
else its halves; a single triangle with splits. The ones that fail go to tr_out (at a leaf box the first fails all) */
static void dbg_proof(const char *kind, int level, const double *lo, const double *hi, int m, const int *tri, int n);
static const double *tr_lo, *tr_hi; static int tr_m, tr_leaf, tr_full, tr_level, *tr_out, tr_nout; static unsigned char *tr_pf;
static int use_tree = 0, tree_min = 2;
static int tree_prove(int a, int b, int top)
{
	Target *g = &tg[tr_m]; int i, c = 0, last = -1, ne, nf, px, mid;
	for (i = a; i < b; i++) if (tr_pf[g->perm[i]]) { c++; last = g->perm[i]; }
	if (!c) return 1;
	if (c == 1) {
		int code; double t = now_s(); n_tri++;
		if (!tr_full) { memcpy(grids, inner_grids, sizeof grids); n_grids = n_inner_grids; }
		code = prove_tri_box(tr_lo, tr_hi, g->t[last], tr_full ? split_depth : inner_split, tr_leaf ? g_bsplit : 0, &ne, &nf, &px);
		lv_t[tr_level]++; lv_tt[tr_level] += now_s() - t;
		if (code == 1 || code == 2) { lv_ts[tr_level]++; dbg_proof("tri", tr_level, tr_lo, tr_hi, tr_m, &last, 1); return 1; }
		tr_out[tr_nout++] = last; return 0;
	}
	if (!top && c >= tree_min) {
		int held = 0, gg, k = 0; double t = now_s();
		for (i = a; i < b; i++) if (tr_pf[g->perm[i]]) memcpy(T[k++], g->t[g->perm[i]], sizeof(double)*9);
		lv_g[tr_level]++;
		for (gg = 0; gg < (n_grids ? n_grids : 1) && !held; gg++) { int code; g_grid = n_grids ? grids[gg] : GMAX; nT = c; code = prove(tr_lo, tr_hi, &ne, &nf, &px); held = code == 1 || code == 2; }
		g_grid = GMAX;
		lv_gt[tr_level] += now_s() - t;
		if (held) { int q2 = 0, ids[MAXT]; for (i = a; i < b; i++) if (tr_pf[g->perm[i]]) ids[q2++] = g->perm[i]; lv_gs[tr_level]++; dbg_proof("group", tr_level, tr_lo, tr_hi, tr_m, ids, q2); return 1; }
	}
	mid = a + (b - a)/2;
	{
		int r1 = tree_prove(a, mid, 0), r2;
		if (!r1 && tr_leaf) return 0;
		r2 = tree_prove(mid, b, 0);
		return r1 && r2;
	}
}

static int dbg_m = -1; static double dbg_p[3];
static FILE *proof_log;    /* (HV_LOG_PROOFS=FILE: every proof of more than one triangle, as a query line, for checking) */
static void dbg_proof(const char *kind, int level, const double *lo, const double *hi, int m, const int *tri, int n)
{
	int k, i, c;
	if (proof_log && (n > 1 || getenv("HV_LOG_ALL"))) {
		fprintf(proof_log, "Q %.6f %.6f %.6f %.6f %.6f %.6f %d", lo[0], lo[1], lo[2], hi[0], hi[1], hi[2], n);
		for (i = 0; i < n; i++) for (c = 0; c < 3; c++) for (k = 0; k < 3; k++) fprintf(proof_log, " %.6f", tg[m].t[tri[i]][c][k]);
		fprintf(proof_log, " # %d %s\n", m, kind);
	}
	if (m != dbg_m) return;
	for (k = 0; k < 3; k++) if (dbg_p[k] < lo[k] || dbg_p[k] > hi[k]) return;
	/* (the query line the prototype reads, to replay it) */
	fprintf(stderr, "PROVEN %s level %d: Q %.6f %.6f %.6f %.6f %.6f %.6f %d", kind, level, lo[0], lo[1], lo[2], hi[0], hi[1], hi[2], n);
	for (i = 0; i < n; i++) for (c = 0; c < 3; c++) for (k = 0; k < 3; k++) fprintf(stderr, " %.6f", tg[m].t[tri[i]][c][k]);
	fprintf(stderr, "\n");
}
static int prove_box_whole(const double *lo, const double *hi, int m, const int *pend, int np)
{
	int i, ne, nf, px, code;
	if (np > MAXT) return 0;
	for (i = 0; i < np; i++) memcpy(T[i], tg[m].t[pend[i]], sizeof(double)*9);
	nT = np; n_whole++;
	code = prove(lo, hi, &ne, &nf, &px);
	if (code == 1 || code == 2) dbg_proof("whole", -1, lo, hi, m, pend, np);
	return code == 1 || code == 2;
}
/* the level-5 leaves: a sub-box's eighths */
static int hide(int id, int m, const int *pend, int np, int depth);
static int H_box(const double *lo, const double *hi, int level, int id, int m, const int *pend, int np, int depth)
{
	int *mine = pend_pool[depth], nm = 0, i, ne, nf, px;
	if (np == 0) return 1;
	{ double t = now_s(); int r = prove_box_whole(lo, hi, m, pend, np); lv_w[level]++; lv_wt[level] += now_s() - t; if (r) { lv_ws[level]++; return 1; } }
	if (level >= tri_level && use_tree) {
		int leaf = level == leaf_level, full = level >= full_from || leaf, sg[4], sn = n_grids, r;
		static unsigned char *pf; static int pf_cap;
		if (pf_cap < tg[m].ntri + 1) { pf_cap = tg[m].ntri * 2 + 16; pf = realloc(pf, pf_cap); }
		memset(pf, 0, tg[m].ntri);
		for (i = 0; i < np; i++) pf[pend[i]] = 1;
		memcpy(sg, grids, sizeof sg);
		tr_lo = lo; tr_hi = hi; tr_m = m; tr_leaf = leaf; tr_full = full; tr_level = level; tr_pf = pf; tr_out = mine; tr_nout = 0;
		r = tree_prove(0, tg[m].ntri, 1);
		memcpy(grids, sg, sizeof sg); n_grids = sn;
		nm = tr_nout;
		if (r) return 1;
		if (leaf) { int k; for (k = 0; k < 3; k++) hot[m][k] = 0.5*(lo[k]+hi[k]); has_hot[m] = 1; return 0; }
		{ int a2, b2; for (a2 = 1; a2 < nm; a2++) { int v = mine[a2]; b2 = a2 - 1; while (b2 >= 0 && mine[b2] > v) { mine[b2+1] = mine[b2]; b2--; } mine[b2+1] = v; } }
	} else if (level >= tri_level) {
		int leaf = level == leaf_level, full = level >= full_from || leaf, g0 = 0;
		/* (the pending triangles by patch: pend is in triangle order, a patch's triangles gathered) */
		static int *bypatch; static int bp_cap; int nb = 0;
		if (bp_cap < tg[m].ntri + 1) { bp_cap = tg[m].ntri * 2 + 16; bypatch = realloc(bypatch, sizeof(int)*bp_cap); }
		for (g0 = 0; g0 < tg[m].ngroup; g0++) {
			int start = nb, held = 0;
			for (i = 0; i < np; i++) if (tg[m].group[pend[i]] == g0) bypatch[nb++] = pend[i];
			if (nb - start == 0) continue;
			if (nb - start > 1 && use_groups) {
				int q; double t = now_s();
				for (q = start; q < nb; q++) memcpy(T[q-start], tg[m].t[bypatch[q]], sizeof(double)*9);
				nT = nb - start; lv_g[level]++;
				{ int gg; for (gg = 0; gg < (n_grids ? n_grids : 1) && !held; gg++) { int code; g_grid = n_grids ? grids[gg] : GMAX; nT = nb - start; code = prove(lo, hi, &ne, &nf, &px); held = code == 1 || code == 2; } g_grid = GMAX; }
				lv_gt[level] += now_s() - t; if (held) { lv_gs[level]++; dbg_proof("patch", level, lo, hi, m, bypatch + start, nb - start); }
			}
			if (held) { nb = start; continue; }
			{
				int q, mark = start, sg[4], sn = n_grids;
				memcpy(sg, grids, sizeof sg);
				if (!full) { memcpy(grids, inner_grids, sizeof grids); n_grids = n_inner_grids; }
				for (q = start; q < nb; q++) {
					int code; double t = now_s(); n_tri++;
					code = prove_tri_box(lo, hi, tg[m].t[bypatch[q]], full ? split_depth : inner_split, leaf ? g_bsplit : 0, &ne, &nf, &px);
					lv_t[level]++; lv_tt[level] += now_s() - t;
					if (code == 1 || code == 2) dbg_proof("tri", level, lo, hi, m, bypatch + q, 1);
					if (code != 1 && code != 2) { mine[nm++] = bypatch[q]; if (leaf) { int k; memcpy(grids, sg, sizeof sg); n_grids = sn; for (k = 0; k < 3; k++) hot[m][k] = 0.5*(lo[k]+hi[k]); has_hot[m] = 1;
						if (m == dbg_m) { fprintf(stderr, "LEAFFAIL level %d box %.4f %.4f %.4f %.4f %.4f %.4f tri %d of %d pending; Q %.6f %.6f %.6f %.6f %.6f %.6f 1", level, lo[0], lo[1], lo[2], hi[0], hi[1], hi[2], bypatch[q], np, lo[0], lo[1], lo[2], hi[0], hi[1], hi[2]); { int c2, k2; for (c2 = 0; c2 < 3; c2++) for (k2 = 0; k2 < 3; k2++) fprintf(stderr, " %.6f", tg[m].t[bypatch[q]][c2][k2]); } fprintf(stderr, "\n"); }
						return 0; } } else lv_ts[level]++;
				}
				memcpy(grids, sg, sizeof sg); n_grids = sn;
				nb = mark;
			}
		}
		if (!nm) return 1;
		/* (pending stays in triangle order) */
		{ int a2, b2; for (a2 = 1; a2 < nm; a2++) { int v = mine[a2]; b2 = a2 - 1; while (b2 >= 0 && mine[b2] > v) { mine[b2+1] = mine[b2]; b2--; } mine[b2+1] = v; } }
	} else { memcpy(mine, pend, sizeof(int)*np); nm = np; }
	if (level == leaf_level) { int k; for (k = 0; k < 3; k++) hot[m][k] = 0.5*(lo[k]+hi[k]); has_hot[m] = 1; return 0; }
	if (level == 4) {
		/* (the sub-box's eighths) */
		int c, k;
		for (c = 0; c < 8; c++) {
			double a[3], b[3];
			for (k = 0; k < 3; k++) { double mid = 0.5*(lo[k]+hi[k]); a[k] = (c >> k & 1) ? mid : lo[k]; b[k] = (c >> k & 1) ? hi[k] : mid; }
			if (!H_box(a, b, 5, -1, m, mine, nm, depth+1)) return 0;
		}
		return 1;
	}
	{
		Node *n = &nodes[id]; int c, all = 1, order[8];
		for (c = 0; c < n->nchild; c++) order[c] = n->child[c];
		if (n->level >= out_level && has_hot[m]) {
			double dd[8]; int a2, b2, k;
			for (c = 0; c < n->nchild; c++) { Node *q = &nodes[order[c]]; dd[c] = 0; for (k = 0; k < 3; k++) { double v = 0.5*(q->lo[k]+q->hi[k]) - hot[m][k]; dd[c] += v*v; } }
			for (a2 = 1; a2 < n->nchild; a2++) { int v = order[a2]; double dv = dd[a2]; b2 = a2 - 1; while (b2 >= 0 && dd[b2] > dv) { order[b2+1] = order[b2]; dd[b2+1] = dd[b2]; b2--; } order[b2+1] = v; dd[b2+1] = dv; }
		}
		for (c = 0; c < n->nchild; c++) {
			int r = hide(order[c], m, mine, nm, depth+1);
			if (!r) { all = 0; if (n->level >= out_level) break; }
		}
		return all;
	}
}
static int hide(int id, int m, const int *pend, int np, int depth)
{
	Node *n = &nodes[id];
	if (n->level <= out_level && n->hid[m]) return 1;
	if (n->level <= 2 && n->vis[m]) {
		/* (seen from a point of it: not hidden; a cell's child cells still answer for themselves) */
		int c;
		if (n->level < out_level) for (c = 0; c < n->nchild; c++) hide(n->child[c], m, pend, np, depth+1);
		return 0;
	}
	{
		double t = now_s(); int r = H_box(n->lo, n->hi, n->level, id, m, pend, np, depth);
		if (n->level == out_level) { out_t[r] += now_s() - t; out_n[r]++; }
		if (r) { if (n->level <= out_level) mark_hidden(id, m); return 1; }
	}
	return 0;
}

/* up to want eye points of a cell node: its sub-boxes' centres, the extremes in each axis first, then spread */
static int cell_points(int id, int want, double (*pts)[3])
{
	static int stack2[8192], subs[8192]; int sp = 0, ns = 0, k, s, best[6], pick[520], np = 0;
	stack2[sp++] = id;
	while (sp) { int q = stack2[--sp]; if (nodes[q].level == 4) subs[ns++] = nodes[q].sub; else for (k = 0; k < nodes[q].nchild; k++) stack2[sp++] = nodes[q].child[k]; }
	if (!ns) return 0;
	if (want > 512) want = 512;
	for (k = 0; k < 6; k++) best[k] = 0;
	for (s = 0; s < ns; s++) for (k = 0; k < 3; k++) {
		double cs = sb[subs[s]].lo[k]+sb[subs[s]].hi[k], c0 = sb[subs[best[2*k]]].lo[k]+sb[subs[best[2*k]]].hi[k], c1 = sb[subs[best[2*k+1]]].lo[k]+sb[subs[best[2*k+1]]].hi[k];
		if (cs < c0) best[2*k] = s; if (cs > c1) best[2*k+1] = s; }
	for (k = 0; k < 6 && np < want; k++) { int s2, dup = 0; for (s2 = 0; s2 < np; s2++) if (pick[s2] == best[k]) dup = 1; if (!dup) pick[np++] = best[k]; }
	if (want > np && ns > np) { int stride = (ns + want - np - 1) / (want - np), s2, s3; if (stride < 1) stride = 1;
		for (s2 = 0; s2 < ns && np < want; s2 += stride) { int dup = 0; for (s3 = 0; s3 < np; s3++) if (pick[s3] == s2) dup = 1; if (!dup) pick[np++] = s2; } }
	for (s = 0; s < np; s++) for (k = 0; k < 3; k++) pts[s][k] = 0.5*(sb[subs[pick[s]]].lo[k] + sb[subs[pick[s]]].hi[k]);
	return np;
}

static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec*1e-9; }

static int cmp_key3(const void *a, const void *b)
{
	const long *x = a, *y = b; int k;
	for (k = 0; k < 3; k++) if (x[k] != y[k]) return x[k] < y[k] ? -1 : 1;
	return 0;
}

static int cmp_sub2(const void *a, const void *b)
{
	const SubBox *x = *(SubBox *const *)a, *y = *(SubBox *const *)b; int k;
	for (k = 0; k < 3; k++) { long p = (long)floor(x->k[k]*SUBE/2.0), q = (long)floor(y->k[k]*SUBE/2.0); if (p != q) return p < q ? -1 : 1; }
	return 0;
}

/* "16,64": up to four grids, each 8..GMAX (a prove's pixel size is its extent over grid - 2) */
static int parse_grids(const char *text, int *out, int *n)
{
	const char *q = text; char *end;
	*n = 0;
	while (*q) {
		long v = strtol(q, &end, 10);
		if (end == q || v < 8 || v > GMAX || *n == 4) { fprintf(stderr, "bad grids: %s (each 8..%d, at most four)\n", text, GMAX); return 0; }
		out[(*n)++] = (int)v; q = end;
		if (*q == ',') q++; else if (*q) { fprintf(stderr, "bad grids: %s\n", text); return 0; }
	}
	return *n > 0;
}

static int bake_main(int argc, char **argv)
{
	const char *occ = argv[2], *targets = argv[3], *floors = argv[4], *out = argv[5];
	const char *subs_out = 0, *cells_file = 0, *walls = 0;
	int sample = 0, seed = 1, check = 0, jobs = 1, i, m, vis_points = 6, check_points = 8, only = 0; long only_k[3] = {0,0,0};
	long a, ncells2 = 0; SubBox **all; int *starts; double t0 = now_s(), t_region, t_vis = 0, t_prove = 0, t_check = 0;
	FILE *fo;
	for (i = 6; i < argc; i++) {
		if (!strcmp(argv[i], "--sample")) sample = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--seed")) seed = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--tri-level")) tri_level = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--split")) split_depth = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--vis-res")) vis_res = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--vis-points")) vis_points = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--check")) check = 1;
		else if (!strcmp(argv[i], "--check-points")) { check = 1; check_points = atoi(argv[++i]); }
		else if (!strcmp(argv[i], "--no-groups")) use_groups = 0;
		else if (!strcmp(argv[i], "--inner-split")) inner_split = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--full-from")) full_from = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--out-level")) out_level = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--leaf-level")) leaf_level = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--inner-grids")) { if (!parse_grids(argv[++i], inner_grids, &n_inner_grids)) return 2; }
		else if (!strcmp(argv[i], "--group-max")) group_max = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--group-dot")) group_dot = atof(argv[++i]);
		else if (!strcmp(argv[i], "--tree")) use_tree = 1;
		else if (!strcmp(argv[i], "--subs-out")) subs_out = argv[++i];
		else if (!strcmp(argv[i], "--cube-debug")) cube_dbg = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--trace")) { dbg_m = atoi(argv[++i]); dbg_p[0] = atof(argv[++i]); dbg_p[1] = atof(argv[++i]); dbg_p[2] = atof(argv[++i]); }
		else if (!strcmp(argv[i], "--cells")) cells_file = argv[++i];
		else if (!strcmp(argv[i], "--walls")) walls = argv[++i];
		else if (!strcmp(argv[i], "--no-seam-fix")) no_seam_fix = 1;
		else if (!strcmp(argv[i], "--only")) { only = 1; only_k[0] = atol(argv[++i]); only_k[1] = atol(argv[++i]); only_k[2] = atol(argv[++i]); }
		else if (!strcmp(argv[i], "--tree-min")) tree_min = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--box-splits")) g_bsplit = atoi(argv[++i]);     /* (HV1b: a failing leaf box's halvings) */
		else if (!strcmp(argv[i], "--no-clip")) g_clip = 0;                      /* (HV1b: target splits in fours only) */
		else if (!strcmp(argv[i], "--no-plane")) g_plane = 0;                    /* (HV1b: the isotropic sweep only) */
		else if (!strcmp(argv[i], "--no-back")) g_back = 0;                      /* (HV1b: front faces only) */
		else if (!strcmp(argv[i], "--no-once")) g_once = 0;                      /* (HV1b: an edge counted twice, a near edge fatal) */
		else if (!strcmp(argv[i], "--grids")) { if (!parse_grids(argv[++i], grids, &n_grids)) return 2; }
		else if (!strcmp(argv[i], "--jobs")) jobs = atoi(argv[++i]);
	}
	(void)jobs;
	g_fast = 1;
	if (getenv("HV_LOG_PROOFS")) proof_log = fopen(getenv("HV_LOG_PROOFS"), "w");
	if (!n_grids) { grids[0] = 16; n_grids = 1; }
	if (walls) {
		/* (the eye region from the walls: the original structure, what a player walks on and bumps into; then the
		occluders for the proof: what the game draws) */
		load(walls); eye_region(floors);
		free(tris); free(grid_start); free(grid_items); free(stamp); free(cb_start); free(cb_items);
		load(occ);
	} else { load(occ); eye_region(floors); }
	load_targets(targets); make_groups();
	hot = calloc(ntg, sizeof(double)*3); has_hot = calloc(ntg, 1);
	t_region = now_s() - t0;
	for (i = 0; i <= LEVELS + 1; i++) pend_pool[i] = malloc(sizeof(int)*MAXT*2);
	/* the sub-boxes, by 2 wu cell */
	all = malloc(sizeof(SubBox*)*(sb_n+1)); { long j = 0; for (a = 0; a < sb_cap; a++) if (sb[a].used) all[j++] = &sb[a]; }
	qsort(all, sb_n, sizeof(SubBox*), cmp_sub2);
	starts = malloc(sizeof(int)*(sb_n+2));
	for (a = 0; a < sb_n; a++) if (a == 0 || cmp_sub2(&all[a-1], &all[a])) starts[ncells2++] = (int)a;
	starts[ncells2] = (int)sb_n;
	fprintf(stderr, "bake: %d targets, %d occluders; eye region %.1f s: %ld sub-boxes in %ld 2 wu cells\n", ntg, ntris, t_region, sb_n, ncells2);
	{
		/* (the map's cells at 1 and 0.5 wu: the distinct cubes holding sub-boxes) */
		long l, n1 = 0, n05 = 0; long *k1 = malloc(sizeof(long)*3*(sb_n+1)), *k05 = malloc(sizeof(long)*3*(sb_n+1));
		for (l = 0; l < sb_n; l++) { int k; for (k = 0; k < 3; k++) { k1[3*l+k] = (long)floor(all[l]->k[k]*SUBE/1.0); k05[3*l+k] = (long)floor(all[l]->k[k]*SUBE/0.5); } }
		/* (all is sorted by 2 wu cell; count distinct keys with a sort) */
		qsort(k1, sb_n, sizeof(long)*3, cmp_key3); qsort(k05, sb_n, sizeof(long)*3, cmp_key3);
		for (l = 0; l < sb_n; l++) { if (!l || memcmp(k1+3*l, k1+3*(l-1), sizeof(long)*3)) n1++; if (!l || memcmp(k05+3*l, k05+3*(l-1), sizeof(long)*3)) n05++; }
		fprintf(stderr, "bake: cells: 2 wu %ld, 1 wu %ld, 0.5 wu %ld\n", ncells2, n1, n05);
		if (subs_out) {
			/* (each eye sub-box: its 0.125 wu key and its bounds, int32 x 3 and float32 x 6) */
			FILE *fs = fopen(subs_out, "wb"); int32_t cnt = (int32_t)sb_n;
			fwrite(&cnt, 4, 1, fs);
			for (l = 0; l < sb_n; l++) { int32_t kk[3] = { (int32_t)all[l]->k[0], (int32_t)all[l]->k[1], (int32_t)all[l]->k[2] }; float bb[6]; int k;
				for (k = 0; k < 3; k++) { bb[k] = (float)all[l]->lo[k]; bb[3+k] = (float)all[l]->hi[k]; }
				fwrite(kk, 4, 3, fs); fwrite(bb, 4, 6, fs); }
			fclose(fs);
		}
		free(k1); free(k05);
	}
	{
		/* (a sample: N of the 2 wu cells at random) */
		int *order = malloc(sizeof(int)*ncells2), n = (int)ncells2, c;
		for (c = 0; c < n; c++) order[c] = c;
		if (cells_file) {
			/* (the 2 wu cells listed, "x y z" a line) */
			FILE *fc = fopen(cells_file, "r"); long kx, ky, kz; n = 0;
			while (fc && fscanf(fc, "%ld %ld %ld", &kx, &ky, &kz) == 3)
				for (c = 0; c < (int)ncells2; c++) { long kk[3]; int k; for (k = 0; k < 3; k++) kk[k] = (long)floor(all[starts[c]]->k[k]*SUBE/2.0); if (kk[0] == kx && kk[1] == ky && kk[2] == kz) order[n++] = c; }
			if (fc) fclose(fc);
		} else if (only) { n = 0; for (c = 0; c < (int)ncells2; c++) { long kk[3]; int k; for (k = 0; k < 3; k++) kk[k] = (long)floor(all[starts[c]]->k[k]*SUBE/2.0); if (kk[0] == only_k[0] && kk[1] == only_k[1] && kk[2] == only_k[2]) order[n++] = c; } }
		else if (sample && sample < n) { srand(seed); for (c = n-1; c > 0; c--) { int r = rand() % (c+1), tmp = order[c]; order[c] = order[r]; order[r] = tmp; } n = sample; }
		{
			/* (jobs: J workers, worker j the cells c = j mod J, each its own part file, joined in order of worker) */
			int jw = 0, wk;
			char part[4096];
			if (jobs > 1) {
				for (wk = 0; wk < jobs; wk++) { pid_t pid = fork(); if (pid == 0) { jw = wk; break; } if (pid < 0) { perror("fork"); return 2; } }
				if (wk == jobs) {
					/* (the parent: wait, join, report) */
					int st, bad = 0; struct rusage ru; FILE *fj = fopen(out, "wb");
					while (wait(&st) > 0) if (!WIFEXITED(st) || WEXITSTATUS(st)) bad = 1;
					for (wk = 0; wk < jobs; wk++) {
						FILE *fp; char buf[1 << 16]; size_t got;
						snprintf(part, sizeof part, "%s.part%d", out, wk); fp = fopen(part, "rb");
						if (!fp) { bad = 1; continue; }
						while ((got = fread(buf, 1, sizeof buf, fp)) > 0) fwrite(buf, 1, got, fj);
						fclose(fp); remove(part);
					}
					fclose(fj);
					getrusage(RUSAGE_CHILDREN, &ru);
					fprintf(stderr, "bake: %d jobs, wall %.1f s, CPU %.1f s (workers)\n", jobs, now_s() - t0, ru.ru_utime.tv_sec + ru.ru_utime.tv_usec*1e-6 + ru.ru_stime.tv_sec + ru.ru_stime.tv_usec*1e-6);
					return bad ? 1 : 0;
				}
				snprintf(part, sizeof part, "%s.part%d", out, jw); fo = fopen(part, "wb");
			} else fo = fopen(out, "wb");
		for (c = jw; c < n; c += jobs) {
			int ci = order[c], root, nsub = starts[ci+1] - starts[ci], id; long key[3]; double tc = now_s(), tp, cpu0 = (double)clock() / CLOCKS_PER_SEC;
			long w0 = n_whole, t0n = n_tri;
			unsigned char *seen = calloc(ntg, 1);
			nnodes = 0;
			for (i = 0; i < 3; i++) key[i] = (long)floor(all[starts[ci]]->k[i]*SUBE/2.0);
			root = build_node(0, key, all + starts[ci], nsub);
			for (id = 0; id < nnodes; id++) if (nodes[id].level <= 2) { nodes[id].hid = calloc(ntg, 1); nodes[id].vis = calloc(ntg, 1); if (nodes[id].level <= out_level) n_cells[nodes[id].level]++; }
			/* the 0.5 wu cells' eye points: their sub-boxes' centres, the extremes in each axis first */
			for (id = 0; id < nnodes; id++) if (nodes[id].level == 2) {
				static double pts[520][3]; int np = cell_points(id, vis_points, pts), q; double tv = now_s();
				for (q = 0; q < np; q++) cube_visible(pts[q], nodes[id].vis);
				t_vis += now_s() - tv;
			}
			/* (a cell is seen-in where any of its 0.5 wu cells is) */
			for (id = nnodes-1; id >= 0; id--) if (nodes[id].level < 2) { int k, q; for (k = 0; k < nodes[id].nchild; k++) if (nodes[nodes[id].child[k]].level <= 2) for (q = 0; q < ntg; q++) nodes[id].vis[q] |= nodes[nodes[id].child[k]].vis[q]; }
			tp = now_s();
			for (m = 0; m < ntg; m++) {
				int *pend = pend_pool[LEVELS + 1], np = 0, j;
				/* (flag 4: a context target, drawn for the eye points' visibility pass like any other but not proven: phase HV4's
				extras bake names the meshlets so, and proves only its own targets) */
				if (tg[m].flags & 4) continue;
				for (j = 0; j < tg[m].ntri; j++) pend[np++] = j;
				hide(root, m, pend, np, 0);
			}
			t_prove += now_s() - tp;
			if (check) {
				/* the sampled check (design 7.1): from more eye points of each 0.5 wu cell (every sub-box's centre), a
				meshlet the set drops must not be seen */
				double tk = now_s();
				for (id = 0; id < nnodes; id++) if (nodes[id].level == out_level) {
					static double pts[520][3]; int np = cell_points(id, check_points, pts), q, k2;
					for (k2 = 0; k2 < np; k2++) {
						memset(seen, 0, ntg); cube_visible(pts[k2], seen);
						for (q = 0; q < ntg; q++) if (seen[q] && nodes[id].hid[q]) { n_check_fail++; fprintf(stderr, "CHECK FAIL: meshlet %d seen from %.4f %.4f %.4f, dropped by cell %d %ld %ld %ld\n", q, pts[k2][0], pts[k2][1], pts[k2][2], nodes[id].level, nodes[id].key[0], nodes[id].key[1], nodes[id].key[2]); }
					}
				}
				t_check += now_s() - tk;
			}
			for (id = 0; id < nnodes; id++) if (nodes[id].level <= 2 && nodes[id].level > out_level) { free(nodes[id].hid); free(nodes[id].vis); }
			for (id = 0; id < nnodes; id++) if (nodes[id].level <= out_level) {
				int32_t rec[6]; int hidden = 0, vis = 0, q;
				for (q = 0; q < ntg; q++) { hidden += nodes[id].hid[q]; vis += nodes[id].vis[q]; }
				n_hidden[nodes[id].level] += hidden; n_vis[nodes[id].level] += vis;
				rec[0] = nodes[id].level; rec[1] = (int32_t)nodes[id].key[0]; rec[2] = (int32_t)nodes[id].key[1]; rec[3] = (int32_t)nodes[id].key[2]; rec[4] = ntg; rec[5] = hidden;
				fwrite(rec, 4, 6, fo); fwrite(nodes[id].hid, 1, ntg, fo);
				free(nodes[id].hid); free(nodes[id].vis);
			}
			free(seen);
			fprintf(stderr, "cell %ld %ld %ld: %d sub-boxes, %.2f s, CPU %.3f s (%ld whole, %ld triangle proves)\n", key[0], key[1], key[2], nsub, now_s() - tc, (double)clock() / CLOCKS_PER_SEC - cpu0, n_whole - w0, n_tri - t0n);
		}
		fclose(fo);
		}
		{
			long nsub_done = 0; for (c = 0; c < n; c++) nsub_done += starts[order[c]+1] - starts[order[c]];
			fprintf(stderr, "bake: CPU %.1f s; sampled check: %ld meshlets seen that a set drops\n", (double)clock() / CLOCKS_PER_SEC, n_check_fail);
			fprintf(stderr, "bake: %d of %ld 2 wu cells (%ld of %ld sub-boxes), %.1f s: eye region %.1f, visible %.1f, proofs %.1f, check %.1f; "
				"%ld whole and %ld triangle proves\n", n, ncells2, nsub_done, sb_n, now_s() - t0, t_region, t_vis, t_prove, t_check, n_whole, n_tri);
			fprintf(stderr, "  the finest cells' own proofs (after their parents'): hidden %ld in %.1f s, not proven %ld in %.1f s\n", out_n[1], out_t[1], out_n[0], out_t[0]);
			for (i = 0; i < 6; i++) fprintf(stderr, "  level %d: whole %ld (%ld held) %.1f s; patches %ld (%ld held) %.1f s; triangles %ld (%ld held) %.1f s\n", i, lv_w[i], lv_ws[i], lv_wt[i], lv_g[i], lv_gs[i], lv_gt[i], lv_t[i], lv_ts[i], lv_tt[i]);
			for (i = 0; i <= out_level; i++) fprintf(stderr, "  level %d (%.1f wu): %ld cells, a cell sees %.1f meshlets from its points, hides %.1f of %d\n", i, LSIZE[i], n_cells[i],
				n_cells[i] ? (double)n_vis[i]/n_cells[i] : 0, n_cells[i] ? (double)n_hidden[i]/n_cells[i] : 0, ntg);
		}
	}
	return 0;
}

int main(int argc, char **argv)
{
	static char line[1 << 22];
	if (argc >= 2 && !strcmp(argv[1], "--version")) { printf("%d\n", HV_BAKE_VERSION); return 0; }
	if (argc >= 7 && !strcmp(argv[1], "--bake")) return bake_main(argc, argv);
	if (argc < 2) { fprintf(stderr, "usage: hv_prove OCCLUDERS.bin\n"); return 2; }
	load(argv[1]);
	g_fast = getenv("HV_FAST") != 0;
	if (getenv("HV_PLANE")) g_plane = atoi(getenv("HV_PLANE"));
	if (getenv("HV_CLIP")) g_clip = atoi(getenv("HV_CLIP"));
	if (getenv("HV_ONCE")) g_once = atoi(getenv("HV_ONCE"));
	if (getenv("HV_BACK")) g_back = atoi(getenv("HV_BACK"));
	if (getenv("HV_BSPLIT")) g_bsplit = atoi(getenv("HV_BSPLIT"));
	if (getenv("HV_BSPLIT_MAX")) g_bsplit_max = atof(getenv("HV_BSPLIT_MAX"));
	env_dump = getenv("HV_DUMP") != 0; env_dump_edges = getenv("HV_DUMP_EDGES") != 0; env_trace = getenv("HV_TRACE") != 0;
	while (fgets(line, sizeof(line), stdin)) {
		double lo[3], hi[3]; int m, i, c, k, ne, nf, px, code; char *s = line;
		if (line[0] != 'Q') continue;
		s++;
		for (k = 0; k < 3; k++) lo[k] = strtod(s, &s);
		for (k = 0; k < 3; k++) hi[k] = strtod(s, &s);
		m = (int)strtol(s, &s, 10); if (m > MAXT) m = MAXT;
		for (i = 0; i < m; i++) for (c = 0; c < 3; c++) for (k = 0; k < 3; k++) T[i][c][k] = strtod(s, &s);
		memset(dbg, 0, sizeof(dbg));
		if (getenv("HV_SAMPLE")) { nT = m; code = sample(lo, hi, atoi(getenv("HV_SAMPLE"))); ne = nf = px = 0; }
		else if (getenv("HV_WHOLE")) { nT = m; code = prove(lo, hi, &ne, &nf, &px); }
		else {
			/* (each target triangle on its own, split in four up to HV_SPLIT times where it is not proven) */
			static double all[MAXT][3][3]; int maxd = getenv("HV_SPLIT") ? atoi(getenv("HV_SPLIT")) : 2;
			memcpy(all, T, sizeof(double)*9*m);
			code = 1;
			for (i = 0; i < m && (code == 1 || code == 2); i++) code = prove_tri_box(lo, hi, all[i], maxd, g_bsplit, &ne, &nf, &px);
			if (code == 2) code = 1;
		}
		printf("R %d %d %d %d %d %d %d %d %d\n", code, ne, nf, px, dbg[0], dbg[1], dbg[2], dbg[3], dbg[4]);
		fflush(stdout);
	}
	return 0;
}

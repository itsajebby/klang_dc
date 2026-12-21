/* The sky's bake drawn in software (phase BLD, the user's pick 2026-12-02: "let's try our own software renderer for the sky
bake"): the sky model's parts ray-cast from the eye into the dome's texture, each part's maps sampled and its pixel shader
evaluated (nv2a_combiners.py's evaluate), blended over the frame in the model's order and rounded to 8 bits a layer, as the
game's draw into the framebuffer is. dreamcast/tools/sky_soft.py writes the scene (the parts, their maps' levels, their
shaders) and reads the result.

    sky_render dome SCENE OUT.rgb WIDTH HEIGHT SU SV CLEAR_R CLEAR_G CLEAR_B PARTS [LAYOUT]
        the dome's texture (sky_dome.py's (u, v)), WIDTH x HEIGHT RGB bytes: each texel the mean of SU x SV directions
        (sky_bake.py's), each of those the mean of four rays half a shot pixel apart (the shots' bilinear sample); PARTS
        the comma list of the parts drawn, in order; CLEAR the frame's colour behind them (0-255); LAYOUT hemisphere
        (the default) or sphere (phase SKV: sky_dome.SPHERE, down to the pole straight down)
    sky_render strip SCENE OUT.rgba PART GEOMETRY
        the ring strip's 256 x 256 texture (sky_ring_strip.py's bake_strip and fill_transparent): GEOMETRY holds the
        ribbon's corner directions (u32 count, then count x 3 f64) and its column bounds (u32 count, count x i32)

Every result is the same on every system: doubles, no fused multiply-adds (built with -ffp-contract=off), no function
of the C library but sqrt and floor (the dome's corners are constants), every sum in one order. */

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_LEVELS 16
#define STRIP 256

struct level { int w, h; unsigned char *rgba; };
struct texture { int count; struct level levels[MAX_LEVELS]; };
struct map { int texture, clamp_u, clamp_v; double us, vs, uo, vo; };
struct config {
	uint32_t count, abcd, efg, fc0, fc1;
	uint32_t rgb_in[8], rgb_out[8], a_in[8], a_out[8], c0[8], c1[8];
};
struct triangle { double p[3][3], uv[3][2], e1[3], e2[3], n[3], centre[3], cosine; };
struct part { int blend; struct map maps[4]; struct config config; int count; struct triangle *triangles; };

static struct texture *textures;
static int texture_count;
static struct part *parts;
static int part_count;

/* ---------- reading the scene */

static FILE *scene;

static void fail(char const *why)
{
	fprintf(stderr, "sky_render: %s\n", why);
	exit(1);
}

static uint32_t u32(void)
{
	unsigned char b[4];
	if (fread(b, 1, 4, scene) != 4)
		fail("the scene is short");
	return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
}

static double f64(void)
{
	unsigned char b[8];
	uint64_t bits = 0;
	double value;
	int i;
	if (fread(b, 1, 8, scene) != 8)
		fail("the scene is short");
	for (i = 7; i >= 0; i--)
		bits = bits << 8 | b[i];
	memcpy(&value, &bits, 8);
	return value;
}

static void sub3(double const *a, double const *b, double *out)
{
	out[0] = a[0] - b[0];
	out[1] = a[1] - b[1];
	out[2] = a[2] - b[2];
}

static double dot3(double const *a, double const *b)
{
	return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static void cross3(double const *a, double const *b, double *out)
{
	out[0] = a[1] * b[2] - a[2] * b[1];
	out[1] = a[2] * b[0] - a[0] * b[2];
	out[2] = a[0] * b[1] - a[1] * b[0];
}

static void unit3(double *a)
{
	double length = sqrt(dot3(a, a));
	if (length > 0.0)
	{
		a[0] = a[0] / length;
		a[1] = a[1] / length;
		a[2] = a[2] / length;
	}
}

static void read_scene(char const *path)
{
	int t, l, p, k, i;
	scene = fopen(path, "rb");
	if (!scene)
		fail("cannot open the scene");
	if (u32() != 0x31534B53u) /* 'SKS1' */
		fail("not a scene");
	texture_count = (int)u32();
	textures = calloc((size_t)texture_count + 1, sizeof(*textures));
	for (t = 0; t < texture_count; t++)
	{
		textures[t].count = (int)u32();
		if (textures[t].count < 1 || textures[t].count > MAX_LEVELS)
			fail("a texture's levels");
		for (l = 0; l < textures[t].count; l++)
		{
			struct level *level = &textures[t].levels[l];
			size_t size;
			level->w = (int)u32();
			level->h = (int)u32();
			size = (size_t)level->w * (size_t)level->h * 4;
			level->rgba = malloc(size);
			if (fread(level->rgba, 1, size, scene) != size)
				fail("the scene is short");
		}
	}
	part_count = (int)u32();
	parts = calloc((size_t)part_count + 1, sizeof(*parts));
	for (p = 0; p < part_count; p++)
	{
		struct part *part = &parts[p];
		part->blend = (int)u32();
		for (k = 0; k < 4; k++)
		{
			struct map *map = &part->maps[k];
			map->texture = (int)(int32_t)u32();
			map->clamp_u = (int)u32();
			map->clamp_v = (int)u32();
			map->us = f64();
			map->vs = f64();
			map->uo = f64();
			map->vo = f64();
		}
		part->config.count = u32();
		part->config.abcd = u32();
		part->config.efg = u32();
		part->config.fc0 = u32();
		part->config.fc1 = u32();
		for (i = 0; i < 8; i++)
		{
			part->config.rgb_in[i] = u32();
			part->config.rgb_out[i] = u32();
			part->config.a_in[i] = u32();
			part->config.a_out[i] = u32();
			part->config.c0[i] = u32();
			part->config.c1[i] = u32();
		}
		part->count = (int)u32();
		part->triangles = calloc((size_t)part->count + 1, sizeof(struct triangle));
		for (t = 0; t < part->count; t++)
		{
			struct triangle *tri = &part->triangles[t];
			double corner[3];
			for (k = 0; k < 3; k++)
			{
				tri->p[k][0] = f64();
				tri->p[k][1] = f64();
				tri->p[k][2] = f64();
				tri->uv[k][0] = f64();
				tri->uv[k][1] = f64();
			}
			sub3(tri->p[1], tri->p[0], tri->e1);
			sub3(tri->p[2], tri->p[0], tri->e2);
			cross3(tri->e1, tri->e2, tri->n);
			/* (a cone round the triangle's directions from the eye: a ray outside it cannot hit; its corners'
			directions' sum, and the least cosine to a corner, less a margin) */
			tri->centre[0] = tri->centre[1] = tri->centre[2] = 0.0;
			for (k = 0; k < 3; k++)
			{
				memcpy(corner, tri->p[k], sizeof(corner));
				unit3(corner);
				tri->centre[0] += corner[0];
				tri->centre[1] += corner[1];
				tri->centre[2] += corner[2];
			}
			unit3(tri->centre);
			tri->cosine = 1.0;
			for (k = 0; k < 3; k++)
			{
				double c;
				memcpy(corner, tri->p[k], sizeof(corner));
				unit3(corner);
				c = dot3(corner, tri->centre);
				if (c < tri->cosine)
					tri->cosine = c;
			}
			tri->cosine = tri->cosine - 0.01;
		}
	}
	fclose(scene);
}

/* ---------- the maps */

/* a level's texel (0-255 a channel), bilinear: texel centres at (i + 0.5) / size, wrapped or clamped */
static void bilinear(struct level const *level, double u, double v, int clamp_u, int clamp_v, double *out)
{
	double x = u * level->w - 0.5, y = v * level->h - 0.5, fx, fy;
	int x0, y0, x1, y1, c;
	unsigned char const *t00, *t01, *t10, *t11;
	if (clamp_u)
		x = x < 0.0 ? 0.0 : x > level->w - 1 ? level->w - 1 : x;
	if (clamp_v)
		y = y < 0.0 ? 0.0 : y > level->h - 1 ? level->h - 1 : y;
	fx = floor(x);
	fy = floor(y);
	x0 = (int)fx;
	y0 = (int)fy;
	fx = x - fx;
	fy = y - fy;
	if (clamp_u)
		x1 = x0 + 1 < level->w ? x0 + 1 : level->w - 1;
	else
	{
		x0 = ((x0 % level->w) + level->w) % level->w;
		x1 = (x0 + 1) % level->w;
	}
	if (clamp_v)
		y1 = y0 + 1 < level->h ? y0 + 1 : level->h - 1;
	else
	{
		y0 = ((y0 % level->h) + level->h) % level->h;
		y1 = (y0 + 1) % level->h;
	}
	t00 = level->rgba + ((size_t)y0 * level->w + x0) * 4;
	t01 = level->rgba + ((size_t)y0 * level->w + x1) * 4;
	t10 = level->rgba + ((size_t)y1 * level->w + x0) * 4;
	t11 = level->rgba + ((size_t)y1 * level->w + x1) * 4;
	for (c = 0; c < 4; c++)
		out[c] = (t00[c] * (1.0 - fx) + t01[c] * fx) * (1.0 - fy) + (t10[c] * (1.0 - fx) + t11[c] * fx) * fy;
}

/* the level nearest log2(rho) (rho the texels a pixel spans), by rho squared against 2^(2k+1): no logarithm */
static int level_of(struct texture const *texture, double rho2)
{
	int k = 0;
	while (k + 1 < texture->count && rho2 >= ldexp(1.0, 2 * k + 1))
		k++;
	return k;
}

/* ---------- the pixel shader (nv2a_combiners.py's evaluate) */

static void unpack(uint32_t word, double *out)
{
	out[0] = ((word >> 16) & 0xFF) / 255.0;
	out[1] = ((word >> 8) & 0xFF) / 255.0;
	out[2] = (word & 0xFF) / 255.0;
	out[3] = ((word >> 24) & 0xFF) / 255.0;
}

static double clampd(double x, double lo, double hi)
{
	return x < lo ? lo : x > hi ? hi : x;
}

static double maxd(double a, double b)
{
	return a > b ? a : b;
}

static double input_map(double v, int mapping)
{
	switch (mapping)
	{
	case 0x00: return maxd(v, 0.0);
	case 0x20: return 1.0 - clampd(v, 0.0, 1.0);
	case 0x40: return 2.0 * maxd(v, 0.0) - 1.0;
	case 0x60: return 1.0 - 2.0 * maxd(v, 0.0);
	case 0x80: return maxd(v, 0.0) - 0.5;
	case 0xA0: return 0.5 - maxd(v, 0.0);
	case 0xC0: return v;
	default: return -v;
	}
}

static double output_map(double v, int flags)
{
	switch (flags & 0x38)
	{
	case 0x08: v = v - 0.5; break;
	case 0x10: v = v * 2.0; break;
	case 0x18: v = (v - 0.5) * 2.0; break;
	case 0x20: v = v * 4.0; break;
	case 0x30: v = v * 0.5; break;
	default: break;
	}
	return clampd(v, -1.0, 1.0);
}

/* a combiner input: n values (3 for rgb, 1 for alpha) */
static int combiner_input(double reg[16][4], int byte, int alpha, double *out)
{
	double const *source = reg[byte & 0x0F];
	int alpha_channel = (byte & 0x10) != 0, i;
	if (alpha)
	{
		out[0] = input_map(alpha_channel ? source[3] : source[2], byte & 0xE0);
		return 1;
	}
	for (i = 0; i < 3; i++)
		out[i] = input_map(alpha_channel ? source[3] : source[i], byte & 0xE0);
	return 3;
}

static double final_input(double reg[16][4], int byte, int component)
{
	double const *source = reg[byte & 0x0F];
	double value = clampd(byte & 0x10 ? source[3] : source[component], 0.0, 1.0);
	return byte & 0x20 ? 1.0 - value : value;
}

static void evaluate(struct config const *config, double const textures_in[4][4], double *out)
{
	double reg[16][4];
	int count = (int)(config->count & 0xFF), stage, portion, i;
	int unique_c0 = (config->count & 0x1000) != 0, unique_c1 = (config->count & 0x10000) != 0;
	int mux_msb = (config->count & 0x100) != 0;
	if (count > 8)
		count = 8;
	memset(reg, 0, sizeof(reg));
	reg[0x3][3] = 1.0;                                  /* fog: none */
	reg[0x4][0] = reg[0x4][1] = reg[0x4][2] = reg[0x4][3] = 1.0;   /* v0: white, as the sky is lit */
	reg[0x5][3] = 1.0;                                  /* v1: no specular */
	for (i = 0; i < 4; i++)
		memcpy(reg[0x8 + i], textures_in[i], sizeof(reg[0]));
	reg[0xC][3] = textures_in[0][3];
	for (stage = 0; stage < count; stage++)
	{
		double results[2][3][3];
		int flags_of[2];
		uint32_t outputs_of[2];
		unpack(config->c0[unique_c0 ? stage : 0], reg[0x1]);
		unpack(config->c1[unique_c1 ? stage : 0], reg[0x2]);
		for (portion = 0; portion < 2; portion++)
		{
			uint32_t inputs = portion ? config->a_in[stage] : config->rgb_in[stage];
			uint32_t outputs = portion ? config->a_out[stage] : config->rgb_out[stage];
			int flags = (int)(outputs >> 12), n;
			double a[3], b[3], c[3], d[3], ab[3], cd[3], s[3];
			n = combiner_input(reg, (int)(inputs >> 24) & 0xFF, portion, a);
			combiner_input(reg, (int)(inputs >> 16) & 0xFF, portion, b);
			combiner_input(reg, (int)(inputs >> 8) & 0xFF, portion, c);
			combiner_input(reg, (int)inputs & 0xFF, portion, d);
			for (i = 0; i < n; i++)
			{
				ab[i] = a[i] * b[i];
				cd[i] = c[i] * d[i];
			}
			if (!portion && (flags & 0x02))
				ab[0] = ab[1] = ab[2] = a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
			if (!portion && (flags & 0x01))
				cd[0] = cd[1] = cd[2] = c[0] * d[0] + c[1] * d[1] + c[2] * d[2];
			if (flags & 0x04)
			{
				int select_cd = mux_msb ? reg[0xC][3] >= 0.5 : (((int)floor(reg[0xC][3] * 255.0 + 0.5)) & 1) != 0;
				for (i = 0; i < n; i++)
					s[i] = select_cd ? cd[i] : ab[i];
			}
			else
			{
				for (i = 0; i < n; i++)
					s[i] = ab[i] + cd[i];
			}
			for (i = 0; i < n; i++)
			{
				results[portion][0][i] = output_map(ab[i], flags);
				results[portion][1][i] = output_map(cd[i], flags);
				results[portion][2][i] = output_map(s[i], flags);
			}
			flags_of[portion] = flags;
			outputs_of[portion] = outputs;
		}
		for (portion = 0; portion < 2; portion++)
		{
			uint32_t outputs = outputs_of[portion];
			int flags = flags_of[portion], which;
			int destinations[3] = { (int)(outputs >> 4) & 0xF, (int)outputs & 0xF, (int)(outputs >> 8) & 0xF };
			for (which = 0; which < 3; which++)
			{
				int destination = destinations[which];
				if (!(destination == 4 || destination == 5 || (destination >= 8 && destination <= 13)))
					continue;
				if (portion)
					reg[destination][3] = results[1][which][0];
				else
				{
					reg[destination][0] = results[0][which][0];
					reg[destination][1] = results[0][which][1];
					reg[destination][2] = results[0][which][2];
					if ((which == 0 && (flags & 0x80)) || (which == 1 && (flags & 0x40)))
						reg[destination][3] = results[0][which][2];
				}
			}
		}
	}
	if (config->abcd == 0 && config->efg == 0)
	{
		for (i = 0; i < 4; i++)
			out[i] = clampd(reg[0xC][i], 0.0, 1.0);
		return;
	}
	unpack(config->fc0, reg[0x1]);
	unpack(config->fc1, reg[0x2]);
	{
		int settings = (int)(config->efg & 0xFF);
		double ef[4], v1r0[4];
		for (i = 0; i < 3; i++)
		{
			double v1_term = clampd(reg[0x5][i], 0.0, 1.0), r0_term = clampd(reg[0xC][i], 0.0, 1.0), total;
			ef[i] = final_input(reg, (int)(config->efg >> 24) & 0xFF, i) * final_input(reg, (int)(config->efg >> 16) & 0xFF, i);
			total = (settings & 0x40 ? 1.0 - v1_term : v1_term) + (settings & 0x20 ? 1.0 - r0_term : r0_term);
			v1r0[i] = settings & 0x80 ? clampd(total, 0.0, 1.0) : total;
		}
		ef[3] = v1r0[3] = 0.0;
		memcpy(reg[0xF], ef, sizeof(ef));
		memcpy(reg[0xE], v1r0, sizeof(v1r0));
		for (i = 0; i < 3; i++)
		{
			double a = final_input(reg, (int)(config->abcd >> 24) & 0xFF, i);
			double b = final_input(reg, (int)(config->abcd >> 16) & 0xFF, i);
			double c = final_input(reg, (int)(config->abcd >> 8) & 0xFF, i);
			double d = final_input(reg, (int)config->abcd & 0xFF, i);
			out[i] = clampd(a * b + (1.0 - a) * c + d, 0.0, 1.0);
		}
		out[3] = clampd(final_input(reg, (int)(config->efg >> 8) & 0xFF, 2), 0.0, 1.0);
	}
}

/* ---------- a ray */

/* where the ray d hits the triangle: its barycentrics (b1, b2 on e1, e2) and its distance; 0 if it misses */
static int hit(struct triangle const *tri, double const *d, double *b1, double *b2, double *distance)
{
	double p[3], q[3], s[3], det, inverse;
	if (dot3(d, tri->centre) < tri->cosine)
		return 0;
	cross3(d, tri->e2, p);
	det = dot3(p, tri->e1);
	if (fabs(det) <= 1e-12)
		return 0;
	inverse = 1.0 / det;
	s[0] = -tri->p[0][0];
	s[1] = -tri->p[0][1];
	s[2] = -tri->p[0][2];
	*b1 = dot3(p, s) * inverse;
	cross3(s, tri->e1, q);
	*b2 = dot3(d, q) * inverse;
	*distance = dot3(q, tri->e2) * inverse;
	return *b1 >= 0.0 && *b2 >= 0.0 && *b1 + *b2 <= 1.0 && *distance > 0.0;
}

/* the texture coordinate where the ray d meets the triangle's plane */
static void uv_on_plane(struct triangle const *tri, double const *d, double *uv)
{
	double t = dot3(tri->p[0], tri->n) / dot3(d, tri->n), point[3], x, y, d11, d12, d22, p1, p2, den;
	point[0] = d[0] * t - tri->p[0][0];
	point[1] = d[1] * t - tri->p[0][1];
	point[2] = d[2] * t - tri->p[0][2];
	d11 = dot3(tri->e1, tri->e1);
	d12 = dot3(tri->e1, tri->e2);
	d22 = dot3(tri->e2, tri->e2);
	p1 = dot3(point, tri->e1);
	p2 = dot3(point, tri->e2);
	den = d11 * d22 - d12 * d12;
	x = (p1 * d22 - p2 * d12) / den;
	y = (p2 * d11 - p1 * d12) / den;
	uv[0] = tri->uv[0][0] + x * (tri->uv[1][0] - tri->uv[0][0]) + y * (tri->uv[2][0] - tri->uv[0][0]);
	uv[1] = tri->uv[0][1] + x * (tri->uv[1][1] - tri->uv[0][1]) + y * (tri->uv[2][1] - tri->uv[0][1]);
}

static double round255(double x)
{
	return floor(clampd(x, 0.0, 1.0) * 255.0 + 0.5) / 255.0;
}

/* one ray's colour: the parts drawn in order over the clear, each layer rounded to 8 bits; t1, t2 the screen's axes a
pixel long, for each map's level */
static void shade(double const *d, double const *t1, double const *t2, int const *drawn, int drawn_count,
	double const *clear, double *frame)
{
	int i, t, k, c;
	frame[0] = clear[0];
	frame[1] = clear[1];
	frame[2] = clear[2];
	for (i = 0; i < drawn_count; i++)
	{
		struct part const *part = &parts[drawn[i]];
		for (t = 0; t < part->count; t++)
		{
			struct triangle const *tri = &part->triangles[t];
			double b1, b2, distance, base[2], du[2], dv[2], along[3], texels[4][4], out[4];
			if (!hit(tri, d, &b1, &b2, &distance))
				continue;
			uv_on_plane(tri, d, base);
			for (c = 0; c < 3; c++)
				along[c] = d[c] + t1[c];
			uv_on_plane(tri, along, du);
			for (c = 0; c < 3; c++)
				along[c] = d[c] + t2[c];
			uv_on_plane(tri, along, dv);
			du[0] = du[0] - base[0];
			du[1] = du[1] - base[1];
			dv[0] = dv[0] - base[0];
			dv[1] = dv[1] - base[1];
			for (k = 0; k < 4; k++)
			{
				struct map const *map = &part->maps[k];
				struct texture const *texture;
				double w0, h0, x1, y1, x2, y2, rho2a, rho2b;
				int level;
				if (map->texture < 0)
				{
					texels[k][0] = texels[k][1] = texels[k][2] = texels[k][3] = 0.0;
					continue;
				}
				texture = &textures[map->texture];
				w0 = texture->levels[0].w;
				h0 = texture->levels[0].h;
				x1 = du[0] * map->us * w0;
				y1 = du[1] * map->vs * h0;
				x2 = dv[0] * map->us * w0;
				y2 = dv[1] * map->vs * h0;
				rho2a = x1 * x1 + y1 * y1;
				rho2b = x2 * x2 + y2 * y2;
				level = level_of(texture, rho2a > rho2b ? rho2a : rho2b);
				bilinear(&texture->levels[level], base[0] * map->us + map->uo, base[1] * map->vs + map->vo,
					map->clamp_u, map->clamp_v, texels[k]);
				for (c = 0; c < 4; c++)
					texels[k][c] = texels[k][c] / 255.0;
			}
			evaluate(&part->config, (double const (*)[4])texels, out);
			for (c = 0; c < 3; c++)
			{
				double source = out[c], destination = frame[c], value = 0.0;
				switch (part->blend)
				{
				case 0: value = source * out[3] + destination * (1.0 - out[3]); break;      /* alpha blend */
				case 1: value = destination * source; break;                                  /* multiply */
				case 2: value = destination * source * 2.0; break;                            /* double multiply */
				case 3: value = destination + source; break;                                  /* add */
				case 4: value = destination - source; break;                                  /* subtract */
				case 7: value = source + destination * (1.0 - out[3]); break;                 /* alpha multiply add */
				default: fail("a blend the sky's draw does not have");
				}
				frame[c] = round255(value);
			}
		}
	}
}

/* ---------- the dome (sky_dome.py) */

#define SEGMENTS 12
#define RINGS 6
static const double ELEVATIONS[RINGS] = { -30.0, -5.0, 15.0, 40.0, 65.0, 90.0 };
static const double CORNER[SEGMENTS + 1][RINGS][3] = {
	/* (sky_dome.corner's directions, (cos e cos a, cos e sin a, sin e) at heading i x 30 degrees and each elevation,
	computed once and kept as hex, so that no system's library rounds them differently) */
	{ { 0x1.bb67ae8584cabp-1, 0x0.0p+0, -0x1.fffffffffffffp-2 },
		{ 0x1.fe0d3b41815a2p-1, 0x0.0p+0, -0x1.64fd6b8c28102p-4 },
		{ 0x1.ee8dd4748bf15p-1, 0x0.0p+0, 0x1.0907dc1930690p-2 },
		{ 0x1.8836fa2cf5039p-1, 0x0.0p+0, 0x1.491b7523c161cp-1 },
		{ 0x1.b0c2d77379853p-2, 0x0.0p+0, 0x1.d0079302dd767p-1 },
		{ 0x1.1a62633145c07p-54, 0x0.0p+0, 0x1.0000000000000p+0 } },
	{ { 0x1.8000000000001p-1, 0x1.bb67ae8584caap-2, -0x1.fffffffffffffp-2 },
		{ 0x1.b9b7bc4a1af58p-1, 0x1.fe0d3b41815a1p-2, -0x1.64fd6b8c28102p-4 },
		{ 0x1.ac4bdd6e3fd71p-1, 0x1.ee8dd4748bf14p-2, 0x1.0907dc1930690p-2 },
		{ 0x1.53aafe3631109p-1, 0x1.8836fa2cf5038p-2, 0x1.491b7523c161cp-1 },
		{ 0x1.76c8381fd3727p-2, 0x1.b0c2d77379852p-3, 0x1.d0079302dd767p-1 },
		{ 0x1.e91a9fbe538a6p-55, 0x1.1a62633145c06p-55, 0x1.0000000000000p+0 } },
	{ { 0x1.bb67ae8584cadp-2, 0x1.8000000000000p-1, -0x1.fffffffffffffp-2 },
		{ 0x1.fe0d3b41815a4p-2, 0x1.b9b7bc4a1af57p-1, -0x1.64fd6b8c28102p-4 },
		{ 0x1.ee8dd4748bf17p-2, 0x1.ac4bdd6e3fd70p-1, 0x1.0907dc1930690p-2 },
		{ 0x1.8836fa2cf503bp-2, 0x1.53aafe3631109p-1, 0x1.491b7523c161cp-1 },
		{ 0x1.b0c2d77379855p-3, 0x1.76c8381fd3726p-2, 0x1.d0079302dd767p-1 },
		{ 0x1.1a62633145c08p-55, 0x1.e91a9fbe538a5p-55, 0x1.0000000000000p+0 } },
	{ { 0x1.e91a9fbe538a6p-55, 0x1.bb67ae8584cabp-1, -0x1.fffffffffffffp-2 },
		{ 0x1.194f4cfc107e4p-54, 0x1.fe0d3b41815a2p-1, -0x1.64fd6b8c28102p-4 },
		{ 0x1.10c326f9dfea1p-54, 0x1.ee8dd4748bf15p-1, 0x1.0907dc1930690p-2 },
		{ 0x1.b0a34c9a0b3eap-55, 0x1.8836fa2cf5039p-1, 0x1.491b7523c161cp-1 },
		{ 0x1.dd5cf39a5297fp-56, 0x1.b0c2d77379853p-2, 0x1.d0079302dd767p-1 },
		{ 0x1.377ce858a5d48p-108, 0x1.1a62633145c07p-54, 0x1.0000000000000p+0 } },
	{ { -0x1.bb67ae8584ca8p-2, 0x1.8000000000001p-1, -0x1.fffffffffffffp-2 },
		{ -0x1.fe0d3b418159fp-2, 0x1.b9b7bc4a1af58p-1, -0x1.64fd6b8c28102p-4 },
		{ -0x1.ee8dd4748bf12p-2, 0x1.ac4bdd6e3fd71p-1, 0x1.0907dc1930690p-2 },
		{ -0x1.8836fa2cf5037p-2, 0x1.53aafe3631109p-1, 0x1.491b7523c161cp-1 },
		{ -0x1.b0c2d77379850p-3, 0x1.76c8381fd3727p-2, 0x1.d0079302dd767p-1 },
		{ -0x1.1a62633145c05p-55, 0x1.e91a9fbe538a6p-55, 0x1.0000000000000p+0 } },
	{ { -0x1.8000000000001p-1, 0x1.bb67ae8584caap-2, -0x1.fffffffffffffp-2 },
		{ -0x1.b9b7bc4a1af58p-1, 0x1.fe0d3b41815a1p-2, -0x1.64fd6b8c28102p-4 },
		{ -0x1.ac4bdd6e3fd71p-1, 0x1.ee8dd4748bf14p-2, 0x1.0907dc1930690p-2 },
		{ -0x1.53aafe3631109p-1, 0x1.8836fa2cf5038p-2, 0x1.491b7523c161cp-1 },
		{ -0x1.76c8381fd3727p-2, 0x1.b0c2d77379852p-3, 0x1.d0079302dd767p-1 },
		{ -0x1.e91a9fbe538a6p-55, 0x1.1a62633145c06p-55, 0x1.0000000000000p+0 } },
	{ { -0x1.bb67ae8584cabp-1, 0x1.e91a9fbe538a6p-54, -0x1.fffffffffffffp-2 },
		{ -0x1.fe0d3b41815a2p-1, 0x1.194f4cfc107e4p-53, -0x1.64fd6b8c28102p-4 },
		{ -0x1.ee8dd4748bf15p-1, 0x1.10c326f9dfea1p-53, 0x1.0907dc1930690p-2 },
		{ -0x1.8836fa2cf5039p-1, 0x1.b0a34c9a0b3eap-54, 0x1.491b7523c161cp-1 },
		{ -0x1.b0c2d77379853p-2, 0x1.dd5cf39a5297fp-55, 0x1.d0079302dd767p-1 },
		{ -0x1.1a62633145c07p-54, 0x1.377ce858a5d48p-107, 0x1.0000000000000p+0 } },
	{ { -0x1.8000000000000p-1, -0x1.bb67ae8584cadp-2, -0x1.fffffffffffffp-2 },
		{ -0x1.b9b7bc4a1af57p-1, -0x1.fe0d3b41815a4p-2, -0x1.64fd6b8c28102p-4 },
		{ -0x1.ac4bdd6e3fd70p-1, -0x1.ee8dd4748bf17p-2, 0x1.0907dc1930690p-2 },
		{ -0x1.53aafe3631109p-1, -0x1.8836fa2cf503bp-2, 0x1.491b7523c161cp-1 },
		{ -0x1.76c8381fd3726p-2, -0x1.b0c2d77379855p-3, 0x1.d0079302dd767p-1 },
		{ -0x1.e91a9fbe538a5p-55, -0x1.1a62633145c08p-55, 0x1.0000000000000p+0 } },
	{ { -0x1.bb67ae8584cb2p-2, -0x1.7fffffffffffep-1, -0x1.fffffffffffffp-2 },
		{ -0x1.fe0d3b41815aap-2, -0x1.b9b7bc4a1af55p-1, -0x1.64fd6b8c28102p-4 },
		{ -0x1.ee8dd4748bf1dp-2, -0x1.ac4bdd6e3fd6ep-1, 0x1.0907dc1930690p-2 },
		{ -0x1.8836fa2cf503fp-2, -0x1.53aafe3631107p-1, 0x1.491b7523c161cp-1 },
		{ -0x1.b0c2d7737985ap-3, -0x1.76c8381fd3725p-2, 0x1.d0079302dd767p-1 },
		{ -0x1.1a62633145c0bp-55, -0x1.e91a9fbe538a3p-55, 0x1.0000000000000p+0 } },
	{ { -0x1.6ed3f7cebea7cp-53, -0x1.bb67ae8584cabp-1, -0x1.fffffffffffffp-2 },
		{ -0x1.a5f6f37a18bd5p-53, -0x1.fe0d3b41815a2p-1, -0x1.64fd6b8c28102p-4 },
		{ -0x1.9924ba76cfdf1p-53, -0x1.ee8dd4748bf15p-1, 0x1.0907dc1930690p-2 },
		{ -0x1.447a7973886efp-53, -0x1.8836fa2cf5039p-1, 0x1.491b7523c161cp-1 },
		{ -0x1.6605b6b3bdf1fp-54, -0x1.b0c2d77379853p-2, 0x1.d0079302dd767p-1 },
		{ -0x1.d33b5c84f8becp-107, -0x1.1a62633145c07p-54, 0x1.0000000000000p+0 } },
	{ { 0x1.bb67ae8584cadp-2, -0x1.8000000000000p-1, -0x1.fffffffffffffp-2 },
		{ 0x1.fe0d3b41815a4p-2, -0x1.b9b7bc4a1af57p-1, -0x1.64fd6b8c28102p-4 },
		{ 0x1.ee8dd4748bf17p-2, -0x1.ac4bdd6e3fd70p-1, 0x1.0907dc1930690p-2 },
		{ 0x1.8836fa2cf503bp-2, -0x1.53aafe3631109p-1, 0x1.491b7523c161cp-1 },
		{ 0x1.b0c2d77379855p-3, -0x1.76c8381fd3726p-2, 0x1.d0079302dd767p-1 },
		{ 0x1.1a62633145c08p-55, -0x1.e91a9fbe538a5p-55, 0x1.0000000000000p+0 } },
	{ { 0x1.7fffffffffffep-1, -0x1.bb67ae8584cb2p-2, -0x1.fffffffffffffp-2 },
		{ 0x1.b9b7bc4a1af55p-1, -0x1.fe0d3b41815aap-2, -0x1.64fd6b8c28102p-4 },
		{ 0x1.ac4bdd6e3fd6ep-1, -0x1.ee8dd4748bf1dp-2, 0x1.0907dc1930690p-2 },
		{ 0x1.53aafe3631107p-1, -0x1.8836fa2cf503fp-2, 0x1.491b7523c161cp-1 },
		{ 0x1.76c8381fd3725p-2, -0x1.b0c2d7737985ap-3, 0x1.d0079302dd767p-1 },
		{ 0x1.e91a9fbe538a3p-55, -0x1.1a62633145c0bp-55, 0x1.0000000000000p+0 } },
	{ { 0x1.bb67ae8584cabp-1, -0x1.e91a9fbe538a6p-53, -0x1.fffffffffffffp-2 },
		{ 0x1.fe0d3b41815a2p-1, -0x1.194f4cfc107e4p-52, -0x1.64fd6b8c28102p-4 },
		{ 0x1.ee8dd4748bf15p-1, -0x1.10c326f9dfea1p-52, 0x1.0907dc1930690p-2 },
		{ 0x1.8836fa2cf5039p-1, -0x1.b0a34c9a0b3eap-53, 0x1.491b7523c161cp-1 },
		{ 0x1.b0c2d77379853p-2, -0x1.dd5cf39a5297fp-54, 0x1.d0079302dd767p-1 },
		{ 0x1.1a62633145c07p-54, -0x1.377ce858a5d48p-106, 0x1.0000000000000p+0 } },
};
/* (phase SKV: the sphere layout's ring at -60 degrees, sky_dome.SPHERE, the same way) */
static const double CORNER_60[SEGMENTS + 1][3] = {
	{ 0x1.0000000000001p-1, 0x0.0p+0, -0x1.bb67ae8584caap-1 },
	{ 0x1.bb67ae8584cadp-2, 0x1.0000000000000p-2, -0x1.bb67ae8584caap-1 },
	{ 0x1.0000000000002p-2, 0x1.bb67ae8584cacp-2, -0x1.bb67ae8584caap-1 },
	{ 0x1.1a62633145c08p-55, 0x1.0000000000001p-1, -0x1.bb67ae8584caap-1 },
	{ -0x1.fffffffffffffp-3, 0x1.bb67ae8584cadp-2, -0x1.bb67ae8584caap-1 },
	{ -0x1.bb67ae8584cadp-2, 0x1.0000000000000p-2, -0x1.bb67ae8584caap-1 },
	{ -0x1.0000000000001p-1, 0x1.1a62633145c08p-54, -0x1.bb67ae8584caap-1 },
	{ -0x1.bb67ae8584cacp-2, -0x1.0000000000002p-2, -0x1.bb67ae8584caap-1 },
	{ -0x1.0000000000005p-2, -0x1.bb67ae8584caap-2, -0x1.bb67ae8584caap-1 },
	{ -0x1.a79394c9e8a0cp-54, -0x1.0000000000001p-1, -0x1.bb67ae8584caap-1 },
	{ 0x1.0000000000002p-2, -0x1.bb67ae8584cacp-2, -0x1.bb67ae8584caap-1 },
	{ 0x1.bb67ae8584caap-2, -0x1.0000000000005p-2, -0x1.bb67ae8584caap-1 },
	{ 0x1.0000000000001p-1, -0x1.1a62633145c08p-53, -0x1.bb67ae8584caap-1 },
};
/* the dome's layout (sky_dome.Layout): its rings, each CORNER's elevation (-60: CORNER_60), the last the pole straight
up, and each one's v; below the lowest ring a fan to the pole straight down at v 1. The hemisphere's v are
(90 - e) / 120, the sphere's sky_dome.SPHERE_ROWS' (exact in binary: rows over 512) */
#define MAX_RINGS 8
static int layout_rings = RINGS;
static double layout_elevation[MAX_RINGS], layout_v[MAX_RINGS];

static void set_layout(char const *name)
{
	static const double SPHERE_ELEVATIONS[7] = { -60.0, -30.0, -5.0, 15.0, 40.0, 65.0, 90.0 };
	static const double SPHERE_V[7] = { 472.0 / 512.0, 400.0 / 512.0, 316.0 / 512.0, 252.0 / 512.0, 168.0 / 512.0,
		84.0 / 512.0, 0.0 };
	int j;
	if (!strcmp(name, "hemisphere"))
	{
		layout_rings = RINGS;
		for (j = 0; j < RINGS; j++)
		{
			layout_elevation[j] = ELEVATIONS[j];
			layout_v[j] = (90.0 - ELEVATIONS[j]) / (90.0 - ELEVATIONS[0]);
		}
		return;
	}
	if (strcmp(name, "sphere"))
		fail("a layout other than hemisphere or sphere");
	layout_rings = 7;
	for (j = 0; j < 7; j++)
	{
		layout_elevation[j] = SPHERE_ELEVATIONS[j];
		layout_v[j] = SPHERE_V[j];
	}
}

/* (a shot's pixel at its centre, radians: 2 tan(35 degrees) / 640) */
static const double PIXEL = 0x1.1ece14fb3cc62p-9;

/* vertex (i, j) of the layout: j its ring, -1 the pole straight down */
static void corner(int i, int j, double *p, double *u, double *v)
{
	int k;
	*u = (double)i / SEGMENTS;
	if (j < 0)
	{
		p[0] = 0.0;
		p[1] = 0.0;
		p[2] = -1.0;
		*v = 1.0;
		return;
	}
	*v = layout_v[j];
	if (layout_elevation[j] == -60.0)
	{
		memcpy(p, CORNER_60[i], sizeof(double) * 3);
		return;
	}
	for (k = 0; k < RINGS; k++)
		if (ELEVATIONS[k] == layout_elevation[j])
		{
			memcpy(p, CORNER[i][k], sizeof(double) * 3);
			return;
		}
	fail("a ring the corners' table does not have");
}

/* sky_dome.direction: the texel (u, v)'s point on its facet, by its barycentrics in (u, v), made unit */
static void direction(double u, double v, double *out)
{
	int i = (int)(u * SEGMENTS), j, tri, c;
	double best = 0.0;
	double pts[4][3], us[4], vs[4];
	int have = 0;
	if (i < 0)
		i = 0;
	if (i > SEGMENTS - 1)
		i = SEGMENTS - 1;
	/* (the band: j its lower ring, -1 the fan to the pole straight down) */
	j = layout_rings - 2;
	while (j >= 0 && v > layout_v[j])
		j--;
	corner(i, j, pts[0], &us[0], &vs[0]);           /* 00 */
	corner(i + 1, j, pts[1], &us[1], &vs[1]);       /* 10 */
	corner(i, j + 1, pts[2], &us[2], &vs[2]);       /* 01 */
	corner(i + 1, j + 1, pts[3], &us[3], &vs[3]);   /* 11 */
	if (j + 1 == layout_rings - 1)
		us[2] = us[3] = (i + 0.5) / SEGMENTS;
	if (j < 0)
		us[0] = us[1] = (i + 0.5) / SEGMENTS;
	for (tri = 0; tri < 2; tri++)
	{
		/* (00, 10, 11) and (00, 11, 01) */
		int ia = 0, ib = tri ? 3 : 1, ic = tri ? 2 : 3;
		double den = (vs[ib] - vs[ic]) * (us[ia] - us[ic]) + (us[ic] - us[ib]) * (vs[ia] - vs[ic]);
		double ba, bb, bc, err;
		if (fabs(den) < 1e-12)
			continue;
		ba = ((vs[ib] - vs[ic]) * (u - us[ic]) + (us[ic] - us[ib]) * (v - vs[ic])) / den;
		bb = ((vs[ic] - vs[ia]) * (u - us[ic]) + (us[ia] - us[ic]) * (v - vs[ic])) / den;
		bc = 1.0 - ba - bb;
		err = maxd(maxd(-ba, -bb), maxd(-bc, 0.0));
		if (!have || err < best)
		{
			have = 1;
			best = err;
			for (c = 0; c < 3; c++)
				out[c] = ba * pts[ia][c] + bb * pts[ib][c] + bc * pts[ic][c];
		}
	}
	unit3(out);
}

static int dome(int argc, char **argv)
{
	int width, height, su, sv, x, y, i, j, k, c, drawn_count = 0, *drawn;
	double clear[3];
	unsigned char *rgb;
	char *list, *word;
	FILE *out;
	static const double OFFSETS[4][2] = { { -0.5, -0.5 }, { 0.5, -0.5 }, { -0.5, 0.5 }, { 0.5, 0.5 } };
	if (argc != 12 && argc != 13)
		fail("dome SCENE OUT WIDTH HEIGHT SU SV CLEAR_R CLEAR_G CLEAR_B PARTS [LAYOUT]");
	set_layout(argc == 13 ? argv[12] : "hemisphere");
	read_scene(argv[2]);
	width = atoi(argv[4]);
	height = atoi(argv[5]);
	su = atoi(argv[6]);
	sv = atoi(argv[7]);
	for (c = 0; c < 3; c++)
		clear[c] = atoi(argv[8 + c]) / 255.0;
	drawn = calloc((size_t)part_count + 1, sizeof(int));
	list = argv[11];
	for (word = strtok(list, ","); word; word = strtok(NULL, ","))
	{
		int p = atoi(word);
		if (p < 0 || p >= part_count)
			fail("a part the scene does not have");
		drawn[drawn_count++] = p;
	}
	rgb = malloc((size_t)width * height * 3);
	for (y = 0; y < height; y++)
	{
		for (x = 0; x < width; x++)
		{
			double total[3] = { 0.0, 0.0, 0.0 };
			for (j = 0; j < sv; j++)
			{
				for (i = 0; i < su; i++)
				{
					double u = (x + (i + 0.5) / su) / width, v = (y + (j + 0.5) / sv) / height;
					double d[3], up[3] = { 0.0, 0.0, 1.0 }, t1[3], t2[3];
					direction(u, v, d);
					cross3(d, up, t1);
					unit3(t1);
					cross3(t1, d, t2);
					for (k = 0; k < 4; k++)
					{
						double dd[3], a1[3], a2[3], frame[3];
						for (c = 0; c < 3; c++)
							dd[c] = d[c] + (t1[c] * OFFSETS[k][0] + t2[c] * OFFSETS[k][1]) * PIXEL;
						unit3(dd);
						for (c = 0; c < 3; c++)
						{
							a1[c] = t1[c] * PIXEL;
							a2[c] = t2[c] * PIXEL;
						}
						shade(dd, a1, a2, drawn, drawn_count, clear, frame);
						for (c = 0; c < 3; c++)
							total[c] = total[c] + frame[c];
					}
				}
			}
			for (c = 0; c < 3; c++)
			{
				double value = floor(total[c] / (su * sv * 4) * 255.0 + 0.5);
				rgb[((size_t)y * width + x) * 3 + c] = (unsigned char)(value < 0.0 ? 0.0 : value > 255.0 ? 255.0 : value);
			}
		}
	}
	out = fopen(argv[3], "wb");
	if (!out || fwrite(rgb, 1, (size_t)width * height * 3, out) != (size_t)width * height * 3 || fclose(out))
		fail("cannot write the result");
	return 0;
}

/* ---------- the ring strip (sky_ring_strip.py's bake_strip, fill_transparent) */

/* the ring part's colour and alpha along d: the nearest triangle hit, its map's first level, clamped bilinear (no
shader: the ring's map as it is, straight alpha); alpha 0 where nothing is hit */
static void ring_rgba(struct part const *part, double const *d, double *rgb, double *alpha)
{
	int t, best = -1;
	double depth = 0.0, uv[2] = { 0.0, 0.0 }, texel[4];
	for (t = 0; t < part->count; t++)
	{
		struct triangle const *tri = &part->triangles[t];
		double den, at, q[3], d00, d01, d11, d20, d21, dn, bv, bw, bu;
		if (dot3(d, tri->centre) < tri->cosine)
			continue;
		den = dot3(d, tri->n);
		if (den == 0.0)
			continue;
		at = dot3(tri->p[0], tri->n) / den;
		q[0] = d[0] * at - tri->p[0][0];
		q[1] = d[1] * at - tri->p[0][1];
		q[2] = d[2] * at - tri->p[0][2];
		d00 = dot3(tri->e1, tri->e1);
		d01 = dot3(tri->e1, tri->e2);
		d11 = dot3(tri->e2, tri->e2);
		d20 = dot3(q, tri->e1);
		d21 = dot3(q, tri->e2);
		dn = d00 * d11 - d01 * d01;
		bv = (d11 * d20 - d01 * d21) / dn;
		bw = (d00 * d21 - d01 * d20) / dn;
		bu = 1.0 - bv - bw;
		if (at > 0.0 && bu >= 0.0 && bv >= 0.0 && bw >= 0.0 && (best < 0 || at < depth))
		{
			best = t;
			depth = at;
			uv[0] = bu * tri->uv[0][0] + bv * tri->uv[1][0] + bw * tri->uv[2][0];
			uv[1] = bu * tri->uv[0][1] + bv * tri->uv[1][1] + bw * tri->uv[2][1];
		}
	}
	bilinear(&textures[part->maps[0].texture].levels[0], uv[0], uv[1], 1, 1, texel);
	rgb[0] = texel[0];
	rgb[1] = texel[1];
	rgb[2] = texel[2];
	*alpha = best >= 0 ? texel[3] / 255.0 : 0.0;
}

static int strip(int argc, char **argv)
{
	enum { SAMPLES = 3 };
	struct part const *part;
	uint32_t corners, bound_count;
	double (*points)[3];
	int32_t *bounds;
	static double colour[STRIP][STRIP][3], alpha[STRIP][STRIP];
	static unsigned char have[STRIP][STRIP], grown[STRIP][STRIP];
	static double next[STRIP][STRIP][3];
	unsigned char *rgba;
	int x, y, i, j, c, round_, section;
	FILE *out;
	if (argc != 6)
		fail("strip SCENE OUT PART GEOMETRY");
	read_scene(argv[2]);
	part = &parts[atoi(argv[4])];
	scene = fopen(argv[5], "rb");
	if (!scene)
		fail("cannot open the geometry");
	corners = u32();
	points = calloc(corners + 1, sizeof(*points));
	for (i = 0; i < (int)corners; i++)
		for (c = 0; c < 3; c++)
			points[i][c] = f64();
	bound_count = u32();
	bounds = calloc(bound_count + 1, sizeof(*bounds));
	for (i = 0; i < (int)bound_count; i++)
		bounds[i] = (int32_t)u32();
	fclose(scene);
	/* (each texel the mean of SAMPLES x SAMPLES points of its facet, premultiplied; columns along the ribbon by the
	section bounds, rows across it) */
	for (y = 0; y < STRIP; y++)
	{
		for (x = 0; x < STRIP; x++)
		{
			double premultiplied[3] = { 0.0, 0.0, 0.0 }, total_alpha = 0.0;
			for (j = 0; j < SAMPLES; j++)
			{
				for (i = 0; i < SAMPLES; i++)
				{
					double u = (x + (i + 0.5) / SAMPLES) / STRIP, t = (y + (j + 0.5) / SAMPLES) / STRIP, s, w[4];
					double point[3], rgb[3], a;
					int index[4], k;
					section = 0;
					while (section + 2 < (int)bound_count && u >= (double)bounds[section + 1] / STRIP)
						section++;
					s = (u - (double)bounds[section] / STRIP) /
						((double)(bounds[section + 1] - bounds[section]) / STRIP);
					if (s + t <= 1.0)
					{
						w[0] = 1.0 - s - t;
						w[1] = t;
						w[2] = s;
						w[3] = 0.0;
					}
					else
					{
						w[0] = 0.0;
						w[1] = 1.0 - s;
						w[2] = 1.0 - t;
						w[3] = s + t - 1.0;
					}
					index[0] = 2 * section;
					index[1] = 2 * section + 1;
					index[2] = 2 * section + 2;
					index[3] = 2 * section + 3;
					for (c = 0; c < 3; c++)
					{
						point[c] = 0.0;
						for (k = 0; k < 4; k++)
							point[c] = point[c] + w[k] * points[index[k]][c];
					}
					unit3(point);
					ring_rgba(part, point, rgb, &a);
					for (c = 0; c < 3; c++)
						premultiplied[c] = premultiplied[c] + rgb[c] * a;
					total_alpha = total_alpha + a;
				}
			}
			for (c = 0; c < 3; c++)
				premultiplied[c] = premultiplied[c] / (SAMPLES * SAMPLES);
			total_alpha = total_alpha / (SAMPLES * SAMPLES);
			for (c = 0; c < 3; c++)
				colour[y][x][c] = total_alpha > 1e-4 ? premultiplied[c] / total_alpha : 0.0;
			alpha[y][x] = total_alpha * 255.0;
		}
	}
	/* (fill_transparent: a texel with no alpha takes the mean of its neighbours that have colour, a ring at a time) */
	for (y = 0; y < STRIP; y++)
		for (x = 0; x < STRIP; x++)
			have[y][x] = alpha[y][x] >= 1.0;
	for (round_ = 0; round_ < 64; round_++)
	{
		int all = 1;
		for (y = 0; y < STRIP && all; y++)
			for (x = 0; x < STRIP; x++)
				if (!have[y][x])
				{
					all = 0;
					break;
				}
		if (all)
			break;
		for (y = 0; y < STRIP; y++)
		{
			for (x = 0; x < STRIP; x++)
			{
				double total[3] = { 0.0, 0.0, 0.0 };
				int count = 0, dy, dx;
				grown[y][x] = 0;
				if (have[y][x])
					continue;
				for (dy = -1; dy <= 1; dy++)
				{
					for (dx = -1; dx <= 1; dx++)
					{
						int yy = (y - dy + STRIP) % STRIP, xx = (x - dx + STRIP) % STRIP;
						if ((dy || dx) && have[yy][xx])
						{
							for (c = 0; c < 3; c++)
								total[c] = total[c] + colour[yy][xx][c];
							count++;
						}
					}
				}
				if (count)
				{
					grown[y][x] = 1;
					for (c = 0; c < 3; c++)
						next[y][x][c] = total[c] / count;
				}
			}
		}
		for (y = 0; y < STRIP; y++)
			for (x = 0; x < STRIP; x++)
				if (grown[y][x])
				{
					memcpy(colour[y][x], next[y][x], sizeof(colour[0][0]));
					have[y][x] = 1;
				}
	}
	rgba = malloc(STRIP * STRIP * 4);
	for (y = 0; y < STRIP; y++)
	{
		for (x = 0; x < STRIP; x++)
		{
			for (c = 0; c < 3; c++)
				rgba[(y * STRIP + x) * 4 + c] = (unsigned char)clampd(floor(colour[y][x][c] + 0.5), 0.0, 255.0);
			rgba[(y * STRIP + x) * 4 + 3] = (unsigned char)clampd(floor(alpha[y][x] + 0.5), 0.0, 255.0);
		}
	}
	out = fopen(argv[3], "wb");
	if (!out || fwrite(rgba, 1, STRIP * STRIP * 4, out) != STRIP * STRIP * 4 || fclose(out))
		fail("cannot write the result");
	return 0;
}

int main(int argc, char **argv)
{
	if (argc > 1 && !strcmp(argv[1], "dome"))
		return dome(argc, argv);
	if (argc > 1 && !strcmp(argv[1], "strip"))
		return strip(argc, argv);
	fail("sky_render dome ... | strip ...");
	return 1;
}

/*
DC_MATERIALS.C

The material compiler (dc_materials.h): the NV2A's register combiners,
evaluated symbolically, turned into PowerVR passes.

How a configuration compiles (an internal note, section 3):
1. The combiners run on polynomials in place of numbers (poly_*): every
   register channel is a sum of terms, each a coefficient times a product
   of variables, which are the texels' channels (t0-t3) and the vertex
   colors' (v0, v1). Constants are folded in. Each value keeps bounds
   (poly_bounds: each variable's range, exact at the corners of independent
   groups of terms), so a clamp or an input mapping the NV2A applies is
   proven inactive, or made a derived value where only the vertex's values
   feed it (computed exactly at each vertex: derived_new), or noted (the
   recipe then approximates "unclamped"). A mux on a constant is resolved,
   on the vertex's values a derived value; on a texel it is "unknown",
   exact again only if multiplied by zero later (the logo's wipe with its
   plasma off).
2. The result's terms are grouped by the stages each reads in its own
   channel (groups_make); a texel read in another channel (t2.g in red),
   or a cube map's, can only be sampled at the vertices (approximate).
3. Plans make passes (compile_recipe tries them, and keeps the best:
   exact, then fewest sampled terms, then fewest passes):
   - plan_single: one pass, the main stage's terms modulating its texture,
     the texture-free terms as offset color;
   - plan_additive: and one pass for each other stage added on the same
     surface, where the framebuffer's blending allows a sum in parts;
   - plan_secondary: the sum built in the PVR's secondary accumulation
     buffer (a product of textures, sums, a difference), then blended into
     the frame; built in the frame itself where the blending replaces it
     (an alpha blend whose alpha is 1), or, for an alpha blend of single
     stages' colors, with the alpha in the frame's (plan_destination_alpha);
   - plan_accumulator: the combiners' own stage order with r0 in the
     secondary buffer (or the frame, as plan_secondary's), each write of r0
     matched to a PVR blend (exact where every write matches, the buffer
     clamping as the NV2A does);
   - and once more plan_single with one stage per pixel and the others
     sampled, every per-vertex clamp and mux exact at the vertex: the
     device's emulation, compiled.
4. Recipes are cached by the whole input's hash, packed in an arena; every
   configuration is counted in the coverage log.
*/

#include "dc_materials.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#define EPSILON 1.0e-6f
#define POLY_TERMS 32
#define FACTORS DC_MATERIAL_TERM_FACTORS
#define CACHE_ENTRIES 32
#define CACHE_ARENA 12288
#define COVERAGE_ENTRIES 64

/* variables: texels (stage * 4 + channel), v0 and v1, the secondary
buffer's color in the accumulator plan (R), and derived values: the same
numbers as the recipe's factors, a texel being a sample there */
enum
{
	VARIABLE_TEXEL = 0,
	VARIABLE_V0 = 16,
	VARIABLE_V1 = 20,
	VARIABLE_R = 24,
	VARIABLE_DERIVED = DC_MATERIAL_FACTOR_DERIVED,
	VARIABLE_COUNT = DC_MATERIAL_FACTOR_COUNT,
};

/* combiner registers */
enum
{
	REGISTER_ZERO = 0,
	REGISTER_C0 = 1,
	REGISTER_C1 = 2,
	REGISTER_FOG = 3,
	REGISTER_V0 = 4,
	REGISTER_V1 = 5,
	REGISTER_T0 = 8,
	REGISTER_R0 = 12,
	REGISTER_R1 = 13,
	REGISTER_V1R0_SUM = 14,
	REGISTER_EF_PRODUCT = 15,
	REGISTER_COUNT = 16,
};

/* ---------- polynomials */

struct term
{
	float c;
	unsigned char n;
	unsigned char f[FACTORS];
};

struct poly
{
	unsigned char n;
	/* a value polynomials cannot hold: only its bounds are known */
	unsigned char unknown;
	/* a clamp or mapping was taken as inactive without proof
	(INEXACT_CLAMP); or only a clamp to a range holding 0-1 that is still
	the value's last operation (INEXACT_PENDING), which the final clamp to
	0-1 makes exact where one pass draws the result */
	unsigned char inexact;
	float lo, hi;
	struct term t[POLY_TERMS];
};

/* a derived value as the evaluation made it (dc_material_derived): its
parts' terms in compile.derived_terms */
struct derived_definition
{
	unsigned char operation;
	float lo, hi;
	unsigned short first[3];
	unsigned char count[3];
};

#define DERIVED_TERMS 160

/* the registers that hold values (v0, v1, t0-t3, r0, r1, and the final
combiner's two), each a slot */
enum
{
	SLOT_COUNT = 10,
};

static const signed char register_slots[REGISTER_COUNT] =
{
	-1, -1, -1, -1, 0, 1, -1, -1, 2, 3, 4, 5, 6, 7, 8, 9,
};

#define REG(r) compile.slots[register_slots[r]]

static struct
{
	const struct dc_material_input *input;
	/* why the configuration has no recipe (NULL: it has) */
	const char *failure;
	struct poly slots[SLOT_COUNT][4];
	struct poly output[4];
	/* stages the PVR can draw (2D), and those the evaluation keeps per pixel
	(the others' texels are taken at the vertices, as samples) */
	unsigned char drawable[4];
	unsigned char native;
	/* each variable's range */
	float variable_lo[VARIABLE_COUNT], variable_hi[VARIABLE_COUNT];
	int derived_count, derived_term_count;
	struct derived_definition derived[DC_MATERIAL_MAXIMUM_DERIVED];
	struct term derived_terms[DERIVED_TERMS];
} compile;

static void fail(const char *reason)
{
	if (!compile.failure)
		compile.failure = reason;
}

/* a copy of the terms in use only */
static void poly_copy(struct poly *out, const struct poly *p)
{
	if (out != p)
		memcpy(out, p, offsetof(struct poly, t) + p->n * sizeof(p->t[0]));
}

enum
{
	INEXACT_CLAMP = 1,
	INEXACT_PENDING = 2,
};

/* a value's inexactness once arithmetic is done on it: a pending clamp no
longer the last operation */
static unsigned char inexact_used(unsigned char inexact)
{
	return inexact ? INEXACT_CLAMP : 0;
}

static void poly_zero(struct poly *p)
{
	p->n = 0;
	p->unknown = 0;
	p->inexact = 0;
	p->lo = p->hi = 0.0f;
}

static void poly_constant(struct poly *p, float value)
{
	poly_zero(p);
	if (fabsf(value) > EPSILON)
	{
		p->n = 1;
		p->t[0].c = value;
		p->t[0].n = 0;
	}
}

static void poly_variable(struct poly *p, int variable)
{
	poly_zero(p);
	p->n = 1;
	p->t[0].c = 1.0f;
	p->t[0].n = 1;
	p->t[0].f[0] = (unsigned char)variable;
}

static void poly_unknown(struct poly *p, float lo, float hi, int inexact)
{
	poly_zero(p);
	p->unknown = 1;
	p->inexact = (unsigned char)inexact;
	p->lo = lo;
	p->hi = hi;
}

#define BOUNDS_CORNER_VARIABLES 8

/* a term's range: its coefficient times its factors' ranges */
static void term_bounds(const struct term *t, float *lo, float *hi)
{
	float tlo = t->c, thi = t->c;
	int factor;

	for (factor = 0; factor < t->n; factor++)
	{
		float vlo = compile.variable_lo[t->f[factor]], vhi = compile.variable_hi[t->f[factor]];
		float a = tlo * vlo, b = tlo * vhi, c = thi * vlo, d = thi * vhi;

		tlo = a < b ? a : b;
		tlo = c < tlo ? c : tlo;
		tlo = d < tlo ? d : tlo;
		thi = a > b ? a : b;
		thi = c > thi ? c : thi;
		thi = d > thi ? d : thi;
	}
	*lo = tlo;
	*hi = thi;
}

/* the true bounds of a polynomial whose variables are each of degree 1 in
every term: its terms split into groups that share no variable (whose
bounds add), each group's at the corners of its variables' box where it has
up to BOUNDS_CORNER_VARIABLES of them, else its terms' ranges added */
static void poly_bounds_corners(const struct poly *p, float *lo, float *hi)
{
	unsigned char group[POLY_TERMS];
	int index, factor, k, other, changed;

	for (index = 0; index < p->n; index++)
	{
		group[index] = (unsigned char)index;
		for (factor = 1; factor < p->t[index].n; factor++)
		{
			if (p->t[index].f[factor] == p->t[index].f[factor - 1])
				return;
		}
	}
	/* (terms that share a variable: one group, to a fixed point) */
	do
	{
		changed = 0;
		for (index = 0; index < p->n; index++)
		{
			for (other = index + 1; other < p->n; other++)
			{
				const struct term *a = &p->t[index], *b = &p->t[other];
				int shares = 0, i, j;

				if (group[index] == group[other])
					continue;
				for (i = 0; i < a->n && !shares; i++)
				{
					for (j = 0; j < b->n && !shares; j++)
						shares = a->f[i] == b->f[j];
				}
				if (shares)
				{
					unsigned char from = group[other], to = group[index];

					for (k = 0; k < p->n; k++)
					{
						if (group[k] == from)
							group[k] = to;
					}
					changed = 1;
				}
			}
		}
	} while (changed);
	*lo = *hi = 0.0f;
	for (index = 0; index < p->n; index++)
	{
		unsigned char variables[BOUNDS_CORNER_VARIABLES];
		unsigned long masks[POLY_TERMS], corner;
		int count = 0, members = 0, too_many = 0;
		float best_lo = 0.0f, best_hi = 0.0f;

		/* (each group once: at its first term) */
		for (other = 0; other < index && group[other] != group[index]; other++)
			;
		if (other < index)
			continue;
		for (other = index; other < p->n; other++)
		{
			const struct term *t = &p->t[other];

			if (group[other] != group[index])
				continue;
			members++;
			masks[other] = 0;
			for (factor = 0; factor < t->n && !too_many; factor++)
			{
				for (k = 0; k < count && variables[k] != t->f[factor]; k++)
					;
				if (k == count)
				{
					if (count == BOUNDS_CORNER_VARIABLES)
					{
						too_many = 1;
						break;
					}
					variables[count++] = t->f[factor];
				}
				masks[other] |= 1UL << k;
			}
		}
		if (too_many || members == 1)
		{
			for (other = index; other < p->n; other++)
			{
				float tlo, thi;

				if (group[other] != group[index])
					continue;
				term_bounds(&p->t[other], &tlo, &thi);
				*lo += tlo;
				*hi += thi;
			}
			continue;
		}
		for (corner = 0; corner < (1UL << count); corner++)
		{
			float value = 0.0f;

			for (other = index; other < p->n; other++)
			{
				float product;

				if (group[other] != group[index])
					continue;
				product = p->t[other].c;
				for (k = 0; k < count; k++)
				{
					if (masks[other] & (1UL << k))
						product *= (corner & (1UL << k)) ? compile.variable_hi[variables[k]] : compile.variable_lo[variables[k]];
				}
				value += product;
			}
			if (!corner || value < best_lo)
				best_lo = value;
			if (!corner || value > best_hi)
				best_hi = value;
		}
		*lo += best_lo;
		*hi += best_hi;
	}
}

static void poly_bounds(const struct poly *p, float *lo, float *hi)
{
	int index;

	if (p->unknown)
	{
		*lo = p->lo;
		*hi = p->hi;
		return;
	}
	*lo = *hi = 0.0f;
	for (index = 0; index < p->n; index++)
	{
		float tlo, thi;

		term_bounds(&p->t[index], &tlo, &thi);
		*lo += tlo;
		*hi += thi;
	}
	/* beyond what a clamp or the PVR allows: its true bounds, where they can
	be had (poly_bounds_corners) */
	if (*lo < -EPSILON || *hi > 1.0f + EPSILON)
		poly_bounds_corners(p, lo, hi);
}

/* the value, when it is a constant */
static int poly_is_constant(const struct poly *p, float *value)
{
	if (p->unknown)
		return 0;
	if (!p->n)
	{
		*value = 0.0f;
		return 1;
	}
	if (p->n == 1 && !p->t[0].n)
	{
		*value = p->t[0].c;
		return 1;
	}
	return 0;
}

static int poly_is_zero(const struct poly *p)
{
	return !p->unknown && !p->n;
}

static int term_same(const struct term *a, const struct term *b)
{
	return a->n == b->n && !memcmp(a->f, b->f, a->n);
}

static void poly_add_term(struct poly *p, const struct term *t, float scale)
{
	float c = t->c * scale;
	int index;

	if (fabsf(c) <= EPSILON)
		return;
	for (index = 0; index < p->n; index++)
	{
		if (term_same(&p->t[index], t))
		{
			p->t[index].c += c;
			if (fabsf(p->t[index].c) <= EPSILON)
				p->t[index] = p->t[--p->n];
			return;
		}
	}
	if (p->n >= POLY_TERMS)
	{
		fail("too many terms");
		return;
	}
	p->t[p->n] = *t;
	p->t[p->n].c = c;
	p->n++;
}

static int poly_equal(const struct poly *a, const struct poly *b)
{
	int i, j;

	if (a->unknown || b->unknown || a->n != b->n)
		return 0;
	for (i = 0; i < a->n; i++)
	{
		for (j = 0; j < b->n; j++)
		{
			if (term_same(&a->t[i], &b->t[j]))
				break;
		}
		if (j == b->n || fabsf(a->t[i].c - b->t[j].c) > 1.0e-5f)
			return 0;
	}
	return 1;
}

/* out = a * sa + b * sb (out may be either) */
static void poly_combine(struct poly *out, const struct poly *a, float sa, const struct poly *b, float sb)
{
	static struct poly result;
	int index;

	if ((a->unknown && sa != 0.0f) || (b->unknown && sb != 0.0f))
	{
		float alo, ahi, blo, bhi, lo, hi;

		poly_bounds(a, &alo, &ahi);
		poly_bounds(b, &blo, &bhi);
		lo = (sa >= 0.0f ? alo * sa : ahi * sa) + (sb >= 0.0f ? blo * sb : bhi * sb);
		hi = (sa >= 0.0f ? ahi * sa : alo * sa) + (sb >= 0.0f ? bhi * sb : blo * sb);
		poly_unknown(out, lo, hi, a->inexact | b->inexact);
		return;
	}
	poly_zero(&result);
	if (sb == 0.0f || poly_is_zero(b))
		result.inexact = sa == 1.0f ? a->inexact : sa != 0.0f ? inexact_used(a->inexact) : 0;
	else if (sa == 0.0f || poly_is_zero(a))
		result.inexact = sb == 1.0f ? b->inexact : inexact_used(b->inexact);
	else
		result.inexact = inexact_used((unsigned char)(a->inexact | b->inexact));
	for (index = 0; index < a->n && sa != 0.0f; index++)
		poly_add_term(&result, &a->t[index], sa);
	for (index = 0; index < b->n && sb != 0.0f; index++)
		poly_add_term(&result, &b->t[index], sb);
	poly_copy(out, &result);
}

static void poly_add_constant(struct poly *p, float value)
{
	struct term t;

	if (p->unknown)
	{
		p->lo += value;
		p->hi += value;
		return;
	}
	t.c = 1.0f;
	t.n = 0;
	poly_add_term(p, &t, value);
	if (value != 0.0f)
		p->inexact = inexact_used(p->inexact);
}

static void poly_scale(struct poly *p, float scale)
{
	int index;

	if (p->unknown)
	{
		float lo = p->lo * scale, hi = p->hi * scale;

		p->lo = lo < hi ? lo : hi;
		p->hi = lo < hi ? hi : lo;
		return;
	}
	if (fabsf(scale) <= EPSILON)
	{
		unsigned char inexact = p->inexact;

		poly_zero(p);
		p->inexact = inexact;
		return;
	}
	for (index = 0; index < p->n; index++)
		p->t[index].c *= scale;
	if (scale != 1.0f)
		p->inexact = inexact_used(p->inexact);
}

/* out = a * b (out may be either) */
static void poly_multiply(struct poly *out, const struct poly *a, const struct poly *b)
{
	static struct poly result;
	int i, j;

	if (poly_is_zero(a) || poly_is_zero(b))
	{
		poly_zero(out);
		return;
	}
	if (a->unknown || b->unknown)
	{
		float alo, ahi, blo, bhi, p[4], lo, hi;
		int k;

		poly_bounds(a, &alo, &ahi);
		poly_bounds(b, &blo, &bhi);
		p[0] = alo * blo;
		p[1] = alo * bhi;
		p[2] = ahi * blo;
		p[3] = ahi * bhi;
		lo = hi = p[0];
		for (k = 1; k < 4; k++)
		{
			lo = p[k] < lo ? p[k] : lo;
			hi = p[k] > hi ? p[k] : hi;
		}
		poly_unknown(out, lo, hi, a->inexact | b->inexact);
		return;
	}
	poly_zero(&result);
	result.inexact = inexact_used((unsigned char)(a->inexact | b->inexact));
	for (i = 0; i < a->n; i++)
	{
		for (j = 0; j < b->n; j++)
		{
			const struct term *x = &a->t[i], *y = &b->t[j];
			struct term t;
			int xi = 0, yi = 0;

			if (x->n + y->n > FACTORS)
			{
				fail("too many factors in a term");
				return;
			}
			t.c = x->c * y->c;
			t.n = 0;
			/* (the factors kept sorted, so equal terms compare equal) */
			while (xi < x->n || yi < y->n)
			{
				if (yi >= y->n || (xi < x->n && x->f[xi] <= y->f[yi]))
					t.f[t.n++] = x->f[xi++];
				else
					t.f[t.n++] = y->f[yi++];
			}
			poly_add_term(&result, &t, 1.0f);
		}
	}
	poly_copy(out, &result);
}

/* the value is the vertex's alone: v0, v1, derived values, and texels of
stages not drawn per pixel */
static int poly_vertex_only(const struct poly *p)
{
	int index, factor;

	if (p->unknown)
		return 0;
	for (index = 0; index < p->n; index++)
	{
		for (factor = 0; factor < p->t[index].n; factor++)
		{
			int variable = p->t[index].f[factor];

			if (variable < VARIABLE_V0 && (compile.native & (1 << (variable / 4))))
				return 0;
			if (variable >= VARIABLE_R && variable < VARIABLE_DERIVED)
				return 0;
		}
	}
	return 1;
}

/* does a derived value's part hold these terms? */
static int derived_part_same(const struct derived_definition *d, int part, const struct poly *p)
{
	int count = p ? p->n : 0, index;

	if (d->count[part] != count)
		return 0;
	for (index = 0; index < count; index++)
	{
		const struct term *t = &compile.derived_terms[d->first[part] + index];

		if (!term_same(t, &p->t[index]) || fabsf(t->c - p->t[index].c) > 1.0e-6f)
			return 0;
	}
	return 1;
}

/* a derived value (operation on x, b and c, with the clamp's bounds lo and
hi; its value within range_lo-range_hi): its variable, or -1 (no room). An
identical one already made is reused: the combiners compute the same value
for each channel they replicate (the logo's wipe: r0.rgb from alpha), and
the evaluation would otherwise run out of derived values */
static int derived_new(unsigned char operation, float lo, float hi, float range_lo, float range_hi, const struct poly *x,
	const struct poly *b, const struct poly *c)
{
	struct derived_definition *d;
	int variable;

	const struct poly *parts[3];
	int part, index;

	parts[0] = x;
	parts[1] = b;
	parts[2] = c;
	for (index = 0; index < compile.derived_count; index++)
	{
		d = &compile.derived[index];
		if (d->operation == operation && d->lo == lo && d->hi == hi && derived_part_same(d, 0, x) &&
			derived_part_same(d, 1, b) && derived_part_same(d, 2, c))
			return VARIABLE_DERIVED + index;
	}
	if (compile.derived_count >= DC_MATERIAL_MAXIMUM_DERIVED ||
		compile.derived_term_count + x->n + (b ? b->n : 0) + (c ? c->n : 0) > DERIVED_TERMS)
		return -1;
	d = &compile.derived[compile.derived_count];
	variable = VARIABLE_DERIVED + compile.derived_count++;
	d->operation = operation;
	d->lo = lo;
	d->hi = hi;
	for (part = 0; part < 3; part++)
	{
		d->first[part] = (unsigned short)compile.derived_term_count;
		d->count[part] = (unsigned char)(parts[part] ? parts[part]->n : 0);
		for (index = 0; index < d->count[part]; index++)
			compile.derived_terms[compile.derived_term_count++] = parts[part]->t[index];
	}
	compile.variable_lo[variable] = range_lo;
	compile.variable_hi[variable] = range_hi;
	return variable;
}

/* a clamp to [lo, hi]: none when the bounds prove it inactive, a constant
when they prove it saturates, a derived value where the vertex's values
alone give it, else noted as inexact */
static void poly_clamp(struct poly *p, float lo, float hi)
{
	float plo, phi;

	poly_bounds(p, &plo, &phi);
	if (phi <= lo + EPSILON && (plo < lo - EPSILON || phi < lo - EPSILON) && !p->unknown)
	{
		unsigned char inexact = p->inexact;

		poly_constant(p, lo);
		p->inexact = inexact;
		return;
	}
	if (plo >= hi - EPSILON && phi > hi + EPSILON && !p->unknown)
	{
		unsigned char inexact = p->inexact;

		poly_constant(p, hi);
		p->inexact = inexact;
		return;
	}
	if (p->unknown)
	{
		p->lo = p->lo < lo ? lo : p->lo > hi ? hi : p->lo;
		p->hi = p->hi < lo ? lo : p->hi > hi ? hi : p->hi;
		return;
	}
	if (plo < lo - 1.0e-4f || phi > hi + 1.0e-4f)
	{
		int variable = poly_vertex_only(p) ? derived_new(DC_MATERIAL_DERIVED_CLAMP, lo, hi, plo < lo ? lo : plo,
			phi > hi ? hi : phi, p, NULL, NULL) : -1;

		if (variable >= 0)
			poly_variable(p, variable);
		else
			p->inexact |= lo <= 0.0f && hi >= 1.0f ? INEXACT_PENDING : INEXACT_CLAMP;
	}
}

/* ---------- the combiners on polynomials */

static float color_channel(uint32_t color, int channel)
{
	static const int shifts[4] = { 16, 8, 0, 24 };

	return ((color >> shifts[channel]) & 0xff) / 255.0f;
}

/* a register's channel as the stage reads it (constants made on the fly):
stage < 0 for the final combiner's */
static void register_read(struct poly *out, int reg, int channel, int stage)
{
	const struct dc_material_input *input = compile.input;

	switch (reg)
	{
	case REGISTER_C0:
	case REGISTER_C1:
	{
		uint32_t color;

		if (stage < 0)
			color = reg == REGISTER_C0 ? input->final_combiner_constant_0 : input->final_combiner_constant_1;
		else if (reg == REGISTER_C0)
			color = input->constant_0[(input->combiner_count & 0x1000) ? stage : 0];
		else
			color = input->constant_1[(input->combiner_count & 0x10000) ? stage : 0];
		poly_constant(out, color_channel(color, channel));
		return;
	}
	case REGISTER_FOG:
		poly_constant(out, channel == 3 ? 1.0f : color_channel(input->fog_color, channel));
		return;
	case REGISTER_V0:
	case REGISTER_V1:
	case 8: case 9: case 10: case 11:
	case REGISTER_R0:
	case REGISTER_R1:
		poly_copy(out, &REG(reg)[channel]);
		return;
	case REGISTER_V1R0_SUM:
	case REGISTER_EF_PRODUCT:
		if (stage < 0)
		{
			poly_copy(out, &REG(reg)[channel]);
			return;
		}
		poly_zero(out);
		return;
	default:
		poly_zero(out);
		return;
	}
}

/* an input mapping (the NV2A's, nv2a_psh.c combiner_input) */
static void input_map(struct poly *p, unsigned long mapping)
{
	float lo, hi;

	poly_bounds(p, &lo, &hi);
	/* max(x, 0) for all but the signed mappings */
	if (mapping != 0xc0 && mapping != 0xe0 && mapping != 0x20)
		poly_clamp(p, 0.0f, 1.0e9f);
	switch (mapping)
	{
	case 0x00:
		break;
	case 0x20:
		poly_clamp(p, 0.0f, 1.0f);
		poly_scale(p, -1.0f);
		poly_add_constant(p, 1.0f);
		break;
	case 0x40:
		poly_scale(p, 2.0f);
		poly_add_constant(p, -1.0f);
		break;
	case 0x60:
		poly_scale(p, -2.0f);
		poly_add_constant(p, 1.0f);
		break;
	case 0x80:
		poly_add_constant(p, -0.5f);
		break;
	case 0xa0:
		poly_scale(p, -1.0f);
		poly_add_constant(p, 0.5f);
		break;
	case 0xc0:
		break;
	default:
		poly_scale(p, -1.0f);
		break;
	}
}

/* one input byte: three channels (rgb) or one (alpha) */
static void combiner_input(struct poly *out, unsigned long input, int alpha_portion, int stage)
{
	int reg = (int)(input & 0x0f), channel;
	int alpha_channel = (input & 0x10) != 0;

	if (alpha_portion)
	{
		register_read(&out[0], reg, alpha_channel ? 3 : 2, stage);
		input_map(&out[0], input & 0xe0);
		return;
	}
	for (channel = 0; channel < 3; channel++)
	{
		register_read(&out[channel], reg, alpha_channel ? 3 : channel, stage);
		input_map(&out[channel], input & 0xe0);
	}
}

static void output_map(struct poly *p, unsigned long flags)
{
	switch (flags & 0x38)
	{
	case 0x08: poly_add_constant(p, -0.5f); break;
	case 0x10: poly_scale(p, 2.0f); break;
	case 0x18: poly_add_constant(p, -0.5f); poly_scale(p, 2.0f); break;
	case 0x20: poly_scale(p, 4.0f); break;
	case 0x30: poly_scale(p, 0.5f); break;
	default: break;
	}
	poly_clamp(p, -1.0f, 1.0f);
}

static int writable(unsigned long reg)
{
	return reg == REGISTER_V0 || reg == REGISTER_V1 || (reg >= 8 && reg <= REGISTER_R1);
}

/* scratch polynomials, of phases that never run nested: a combiner stage,
the final combiner, and the accumulator plan's matching (whose calls of
combiner_stage and final_combiner come between its own uses) */
static union
{
	struct
	{
		struct poly in[4][3], results[2][3][3], dot, product;
	} stage;
	struct
	{
		struct poly a, b, c, d, e, f, ab, ac;
	} final;
	struct
	{
		struct poly channels[4], x[4], u[4], v[4], white[4], plus[4], minus[4], p[4];
		struct poly d, du, sf, df, predicted, r, check, sum, a, product;
	} accumulator;
} scratch;

static void combiner_stage(int stage)
{
	const struct dc_material_input *input = compile.input;
	struct poly (*in)[3] = scratch.stage.in, (*results)[3][3] = scratch.stage.results;
	int mux_msb = (input->combiner_count & 0x100) != 0;
	int portion, channel, which;

	for (portion = 0; portion < 2 && !compile.failure; portion++)
	{
		int alpha = portion == 1;
		uint32_t inputs = alpha ? input->alpha_inputs[stage] : input->rgb_inputs[stage];
		uint32_t outputs = alpha ? input->alpha_outputs[stage] : input->rgb_outputs[stage];
		unsigned long flags = outputs >> 12;
		int count = alpha ? 1 : 3;
		struct poly *ab = results[portion][0], *cd = results[portion][1], *sum = results[portion][2];

		combiner_input(in[0], (inputs >> 24) & 0xff, alpha, stage);
		combiner_input(in[1], (inputs >> 16) & 0xff, alpha, stage);
		combiner_input(in[2], (inputs >> 8) & 0xff, alpha, stage);
		combiner_input(in[3], inputs & 0xff, alpha, stage);
		for (channel = 0; channel < count; channel++)
		{
			poly_multiply(&ab[channel], &in[0][channel], &in[1][channel]);
			poly_multiply(&cd[channel], &in[2][channel], &in[3][channel]);
		}
		if (!alpha && (flags & 0x02))
		{
			struct poly *dot = &scratch.stage.dot, *product = &scratch.stage.product;

			poly_zero(dot);
			for (channel = 0; channel < 3; channel++)
			{
				poly_multiply(product, &in[0][channel], &in[1][channel]);
				poly_combine(dot, dot, 1.0f, product, 1.0f);
			}
			poly_copy(&ab[0], dot);
			poly_copy(&ab[1], dot);
			poly_copy(&ab[2], dot);
		}
		if (!alpha && (flags & 0x01))
		{
			struct poly *dot = &scratch.stage.dot, *product = &scratch.stage.product;

			poly_zero(dot);
			for (channel = 0; channel < 3; channel++)
			{
				poly_multiply(product, &in[2][channel], &in[3][channel]);
				poly_combine(dot, dot, 1.0f, product, 1.0f);
			}
			poly_copy(&cd[0], dot);
			poly_copy(&cd[1], dot);
			poly_copy(&cd[2], dot);
		}
		for (channel = 0; channel < count; channel++)
		{
			if (flags & 0x04)
			{
				const struct poly *r0a = &REG(REGISTER_R0)[3];
				float value;

				if (poly_is_constant(r0a, &value))
				{
					int select_cd = mux_msb ? value >= 0.5f : (((int)(value * 255.0f + 0.5f)) & 1) != 0;

					poly_copy(&sum[channel], select_cd ? &cd[channel] : &ab[channel]);
				}
				else if (poly_equal(&ab[channel], &cd[channel]))
				{
					poly_copy(&sum[channel], &ab[channel]);
				}
				else
				{
					float alo, ahi, clo, chi;
					int variable = -1;

					poly_bounds(&ab[channel], &alo, &ahi);
					poly_bounds(&cd[channel], &clo, &chi);
					/* a mux on a value of the vertex's, between values of the
					vertex's: a derived value; on a texel: unknown */
					if (poly_vertex_only(r0a) && poly_vertex_only(&ab[channel]) && poly_vertex_only(&cd[channel]))
						variable = derived_new(mux_msb ? DC_MATERIAL_DERIVED_SELECT_MSB : DC_MATERIAL_DERIVED_SELECT_LSB,
							0.0f, 0.0f, alo < clo ? alo : clo, ahi > chi ? ahi : chi, r0a, &cd[channel], &ab[channel]);
					if (variable >= 0)
						poly_variable(&sum[channel], variable);
					else
						poly_unknown(&sum[channel], alo < clo ? alo : clo, ahi > chi ? ahi : chi,
							ab[channel].inexact | cd[channel].inexact);
				}
			}
			else
			{
				poly_combine(&sum[channel], &ab[channel], 1.0f, &cd[channel], 1.0f);
			}
			output_map(&ab[channel], flags);
			output_map(&cd[channel], flags);
			output_map(&sum[channel], flags);
		}
	}
	if (compile.failure)
		return;

	/* written back only after both portions have read their inputs */
	for (portion = 0; portion < 2; portion++)
	{
		int alpha = portion == 1;
		uint32_t outputs = alpha ? input->alpha_outputs[stage] : input->rgb_outputs[stage];
		unsigned long flags = outputs >> 12;
		unsigned long destinations[3] = { (outputs >> 4) & 0x0f, outputs & 0x0f, (outputs >> 8) & 0x0f };

		for (which = 0; which < 3; which++)
		{
			unsigned long destination = destinations[which];

			if (!writable(destination))
				continue;
			if (alpha)
			{
				poly_copy(&REG(destination)[3], &results[1][which][0]);
				continue;
			}
			for (channel = 0; channel < 3; channel++)
				poly_copy(&REG(destination)[channel], &results[0][which][channel]);
			if ((which == 0 && (flags & 0x80)) || (which == 1 && (flags & 0x40)))
				poly_copy(&REG(destination)[3], &results[0][which][2]);
		}
	}
}

static void final_input(struct poly *out, unsigned long input, int channel)
{
	register_read(out, (int)(input & 0x0f), (input & 0x10) ? 3 : channel, -1);
	poly_clamp(out, 0.0f, 1.0f);
	if (input & 0x20)
	{
		poly_scale(out, -1.0f);
		poly_add_constant(out, 1.0f);
	}
}

static void final_combiner(void)
{
	const struct dc_material_input *input = compile.input;
	uint32_t abcd = input->final_combiner_inputs_abcd, efg = input->final_combiner_inputs_efg;
	unsigned long settings = efg & 0xff;
	struct poly *a = &scratch.final.a, *b = &scratch.final.b, *c = &scratch.final.c, *d = &scratch.final.d;
	struct poly *e = &scratch.final.e, *f = &scratch.final.f, *ab = &scratch.final.ab, *ac = &scratch.final.ac;
	int channel;

	if (!abcd && !efg)
	{
		for (channel = 0; channel < 4; channel++)
		{
			poly_copy(&compile.output[channel], &REG(REGISTER_R0)[channel]);
			poly_clamp(&compile.output[channel], 0.0f, 1.0f);
		}
		return;
	}
	for (channel = 0; channel < 3; channel++)
	{
		struct poly *sum = &REG(REGISTER_V1R0_SUM)[channel];

		final_input(e, (efg >> 24) & 0xff, channel);
		final_input(f, (efg >> 16) & 0xff, channel);
		poly_multiply(&REG(REGISTER_EF_PRODUCT)[channel], e, f);
		poly_copy(a, &REG(REGISTER_V1)[channel]);
		poly_clamp(a, 0.0f, 1.0f);
		if (settings & 0x40)
		{
			poly_scale(a, -1.0f);
			poly_add_constant(a, 1.0f);
		}
		poly_copy(b, &REG(REGISTER_R0)[channel]);
		poly_clamp(b, 0.0f, 1.0f);
		if (settings & 0x20)
		{
			poly_scale(b, -1.0f);
			poly_add_constant(b, 1.0f);
		}
		poly_combine(sum, a, 1.0f, b, 1.0f);
		if (settings & 0x80)
			poly_clamp(sum, 0.0f, 1.0f);
	}
	poly_zero(&REG(REGISTER_EF_PRODUCT)[3]);
	poly_zero(&REG(REGISTER_V1R0_SUM)[3]);
	for (channel = 0; channel < 3 && !compile.failure; channel++)
	{
		final_input(a, (abcd >> 24) & 0xff, channel);
		final_input(b, (abcd >> 16) & 0xff, channel);
		final_input(c, (abcd >> 8) & 0xff, channel);
		final_input(d, abcd & 0xff, channel);
		/* a*b + (1-a)*c + d */
		poly_multiply(ab, a, b);
		poly_multiply(ac, a, c);
		poly_combine(ab, ab, 1.0f, ac, -1.0f);
		poly_combine(ab, ab, 1.0f, c, 1.0f);
		poly_combine(&compile.output[channel], ab, 1.0f, d, 1.0f);
		poly_clamp(&compile.output[channel], 0.0f, 1.0f);
	}
	/* G: blue or alpha, of the alpha portion */
	final_input(&compile.output[3], (efg >> 8) & 0xff, 2);
}

/* the stages' texture registers: a texel of a stage that fetches one
(projected 2D, 3D, cube map; the PVR draws only the 2D ones), else 0 */
static void textures_begin(void)
{
	const struct dc_material_input *input = compile.input;
	int stage, channel;

	for (stage = 0; stage < 4; stage++)
	{
		unsigned long mode = (input->texture_modes >> (5 * stage)) & 0x1f;

		compile.drawable[stage] = 0;
		for (channel = 0; channel < 4; channel++)
			poly_zero(&REG(REGISTER_T0 + stage)[channel]);
		if (!mode || !input->texture_bound[stage])
			continue;
		if (mode == 0x01 || mode == 0x02 || mode == 0x03)
		{
			compile.drawable[stage] = mode != 0x03;
			for (channel = 0; channel < 4; channel++)
			{
				/* (a channel the texture is known to hold at 1: a constant) */
				if (channel == 3 ? input->texture_opaque[stage] : input->texture_white[stage])
					poly_constant(&REG(REGISTER_T0 + stage)[channel], 1.0f);
				else
					poly_variable(&REG(REGISTER_T0 + stage)[channel], VARIABLE_TEXEL + stage * 4 + channel);
			}
			continue;
		}
		/* (dot products, bump environment maps, pass-through coordinates,
		clip planes: texture addressing the PVR does not have) */
		fail("texture mode");
	}
}

static void combiners_evaluate_begin(unsigned char native)
{
	int reg, channel, variable, stage;

	for (variable = 0; variable < VARIABLE_COUNT; variable++)
	{
		compile.variable_lo[variable] = 0.0f;
		compile.variable_hi[variable] = 1.0f;
	}
	compile.derived_count = 0;
	compile.derived_term_count = 0;

	for (reg = 0; reg < SLOT_COUNT; reg++)
	{
		for (channel = 0; channel < 4; channel++)
			poly_zero(&compile.slots[reg][channel]);
	}
	for (channel = 0; channel < 4; channel++)
	{
		poly_variable(&REG(REGISTER_V0)[channel], VARIABLE_V0 + channel);
		poly_variable(&REG(REGISTER_V1)[channel], VARIABLE_V1 + channel);
	}
	textures_begin();
	compile.native = 0;
	for (stage = 0; stage < 4; stage++)
	{
		if (compile.drawable[stage] && (native & (1 << stage)))
			compile.native |= (unsigned char)(1 << stage);
	}
	poly_copy(&REG(REGISTER_R0)[3], &REG(REGISTER_T0)[3]);
}

static void combiners_evaluate(unsigned char native)
{
	const struct dc_material_input *input = compile.input;
	int stage, count = (int)(input->combiner_count & 0xff);

	combiners_evaluate_begin(native);
	if (count > 8)
		count = 8;
	for (stage = 0; stage < count && !compile.failure; stage++)
		combiner_stage(stage);
	if (!compile.failure)
		final_combiner();
}

/* ---------- families */

static int family_of(const struct dc_material_input *input)
{
	if (input->rgb_inputs[0] == 0x08010902 && input->rgb_outputs[0] == 0x89 && input->rgb_inputs[1] == 0x0A010804)
	{
		if ((input->combiner_count & 0xff) >= 6 && input->alpha_inputs[3] == 0x1C1C0C0C)
			return DC_MATERIAL_FAMILY_SCREEN_MIN;
		return DC_MATERIAL_FAMILY_SCREEN;
	}
	if (input->rgb_inputs[0] == 0x1120E820 && input->alpha_inputs[0] == 0x12081208)
		return DC_MATERIAL_FAMILY_METER;
	if (input->texture_modes == 0x18421 && input->rgb_inputs[0] == 0x0A020A01)
		return DC_MATERIAL_FAMILY_MODEL;
	if (input->rgb_inputs[0] == 0x08200000 && input->alpha_inputs[0] == 0x18200000)
		return DC_MATERIAL_FAMILY_TRANSPARENT;
	if ((input->texture_modes & 0x18000) == 0x18000 || input->texture_modes == 0x8421)
		return DC_MATERIAL_FAMILY_ENVIRONMENT;
	return DC_MATERIAL_FAMILY_GENERIC;
}

/* ---------- recipes from the polynomials */

/* the framebuffer's blending, as the first pass draws it */
struct framebuffer
{
	unsigned char list, source, destination;
	/* a constant the source factor multiplies the color by (folded into
	the terms), per channel */
	float source_scale[4];
	/* what further passes may do: add (ONE, ONE), add times the alpha
	(SOURCE_ALPHA, ONE: the alpha must then be the same in each pass), or
	nothing (a product with the frame, or the alpha test) */
	unsigned char additive, additive_alpha;
	unsigned char approximate;
};

static int pvr_source_factor(unsigned char factor, unsigned char *out)
{
	switch (factor)
	{
	case DC_MATERIAL_BLEND_ZERO: *out = DC_PVR_BLEND_ZERO; return 1;
	case DC_MATERIAL_BLEND_ONE: *out = DC_PVR_BLEND_ONE; return 1;
	case DC_MATERIAL_BLEND_SOURCE_ALPHA: *out = DC_PVR_BLEND_SOURCE_ALPHA; return 1;
	case DC_MATERIAL_BLEND_INVERSE_SOURCE_ALPHA: *out = DC_PVR_BLEND_INVERSE_SOURCE_ALPHA; return 1;
	case DC_MATERIAL_BLEND_DESTINATION_ALPHA: *out = DC_PVR_BLEND_DESTINATION_ALPHA; return 1;
	case DC_MATERIAL_BLEND_INVERSE_DESTINATION_ALPHA: *out = DC_PVR_BLEND_INVERSE_DESTINATION_ALPHA; return 1;
	case DC_MATERIAL_BLEND_DESTINATION_COLOR: *out = DC_PVR_BLEND_OTHER_COLOR; return 1;
	case DC_MATERIAL_BLEND_INVERSE_DESTINATION_COLOR: *out = DC_PVR_BLEND_INVERSE_OTHER_COLOR; return 1;
	case DC_MATERIAL_BLEND_SOURCE_ALPHA_SATURATE: *out = DC_PVR_BLEND_SOURCE_ALPHA; return 0;
	default: *out = DC_PVR_BLEND_ONE; return 0;
	}
}

static int pvr_destination_factor(unsigned char factor, unsigned char *out)
{
	switch (factor)
	{
	case DC_MATERIAL_BLEND_ZERO: *out = DC_PVR_BLEND_ZERO; return 1;
	case DC_MATERIAL_BLEND_ONE: *out = DC_PVR_BLEND_ONE; return 1;
	case DC_MATERIAL_BLEND_SOURCE_COLOR: *out = DC_PVR_BLEND_OTHER_COLOR; return 1;
	case DC_MATERIAL_BLEND_INVERSE_SOURCE_COLOR: *out = DC_PVR_BLEND_INVERSE_OTHER_COLOR; return 1;
	case DC_MATERIAL_BLEND_SOURCE_ALPHA: *out = DC_PVR_BLEND_SOURCE_ALPHA; return 1;
	case DC_MATERIAL_BLEND_INVERSE_SOURCE_ALPHA: *out = DC_PVR_BLEND_INVERSE_SOURCE_ALPHA; return 1;
	case DC_MATERIAL_BLEND_DESTINATION_ALPHA: *out = DC_PVR_BLEND_DESTINATION_ALPHA; return 1;
	case DC_MATERIAL_BLEND_INVERSE_DESTINATION_ALPHA: *out = DC_PVR_BLEND_INVERSE_DESTINATION_ALPHA; return 1;
	case DC_MATERIAL_BLEND_DESTINATION_COLOR: *out = DC_PVR_BLEND_ONE; return 0;
	default: *out = DC_PVR_BLEND_ZERO; return 0;
	}
}

static void framebuffer_make(const struct dc_material_input *input, struct framebuffer *fb)
{
	unsigned char source = input->source_blend, destination = input->destination_blend;
	int channel;

	memset(fb, 0, sizeof(*fb));
	for (channel = 0; channel < 4; channel++)
		fb->source_scale[channel] = 1.0f;
	if (!input->blend_enable || (source == DC_MATERIAL_BLEND_ONE && destination == DC_MATERIAL_BLEND_ZERO &&
		input->blend_operation == DC_MATERIAL_BLEND_OPERATION_ADD))
	{
		fb->list = input->alpha_test ? DC_PVR_LIST_PUNCH_THROUGH : DC_PVR_LIST_OPAQUE;
		fb->source = input->alpha_test ? DC_PVR_BLEND_SOURCE_ALPHA : DC_PVR_BLEND_ONE;
		fb->destination = input->alpha_test ? DC_PVR_BLEND_INVERSE_SOURCE_ALPHA : DC_PVR_BLEND_ZERO;
		fb->additive = !input->alpha_test;
		return;
	}
	fb->list = DC_PVR_LIST_TRANSLUCENT;
	/* a constant source factor: folded into the color */
	if (source == DC_MATERIAL_BLEND_CONSTANT_COLOR || source == DC_MATERIAL_BLEND_INVERSE_CONSTANT_COLOR ||
		source == DC_MATERIAL_BLEND_CONSTANT_ALPHA || source == DC_MATERIAL_BLEND_INVERSE_CONSTANT_ALPHA)
	{
		for (channel = 0; channel < 4; channel++)
		{
			float k = color_channel(input->blend_color,
				(source == DC_MATERIAL_BLEND_CONSTANT_ALPHA || source == DC_MATERIAL_BLEND_INVERSE_CONSTANT_ALPHA) ? 3 : channel);

			fb->source_scale[channel] = (source == DC_MATERIAL_BLEND_INVERSE_CONSTANT_COLOR ||
				source == DC_MATERIAL_BLEND_INVERSE_CONSTANT_ALPHA) ? 1.0f - k : k;
		}
		/* (the alpha the destination factor may read stays the source's) */
		fb->source_scale[3] = 1.0f;
		fb->source = DC_PVR_BLEND_ONE;
	}
	else if (!pvr_source_factor(source, &fb->source))
		fb->approximate = 1;
	if (!pvr_destination_factor(destination, &fb->destination))
		fb->approximate = 1;
	switch (input->blend_operation)
	{
	case DC_MATERIAL_BLEND_OPERATION_ADD:
		break;
	case DC_MATERIAL_BLEND_OPERATION_REVERSE_SUBTRACT:
		/* the frame less the source: the frame times (1 - the source) */
		fb->source = DC_PVR_BLEND_ZERO;
		fb->destination = DC_PVR_BLEND_INVERSE_OTHER_COLOR;
		fb->approximate = 1;
		return;
	case DC_MATERIAL_BLEND_OPERATION_MIN:
		/* the smaller: the product, which is it where either is 0 or 1 */
		fb->source = DC_PVR_BLEND_OTHER_COLOR;
		fb->destination = DC_PVR_BLEND_ZERO;
		fb->approximate = 1;
		return;
	default:
		/* (the larger, and the source less the frame: added) */
		fb->source = DC_PVR_BLEND_ONE;
		fb->destination = DC_PVR_BLEND_ONE;
		fb->approximate = 1;
		return;
	}
	if (fb->destination == DC_PVR_BLEND_ONE && fb->source == DC_PVR_BLEND_ONE)
		fb->additive = 1;
	else if (fb->destination == DC_PVR_BLEND_INVERSE_SOURCE_ALPHA && fb->source == DC_PVR_BLEND_ONE)
		fb->additive = 1;
	else if (fb->source == DC_PVR_BLEND_SOURCE_ALPHA &&
		(fb->destination == DC_PVR_BLEND_ONE || fb->destination == DC_PVR_BLEND_INVERSE_SOURCE_ALPHA))
		fb->additive_alpha = 1;
}

/* the result's terms, per channel, by the stages each reads in its own
channel (a bit set of stages): with those factors removed, so a term's
remaining texel factors are samples */
struct group_term
{
	unsigned char signature;
	struct term t;
};

static struct
{
	struct group_term terms[4][POLY_TERMS];
	int count[4];
} groups;

static void groups_make(const struct poly *channels)
{
	int channel, index, factor;

	for (channel = 0; channel < 4; channel++)
	{
		const struct poly *p = &channels[channel];

		groups.count[channel] = 0;
		for (index = 0; index < p->n; index++)
		{
			const struct term *t = &p->t[index];
			struct group_term *g = &groups.terms[channel][groups.count[channel]++];

			g->signature = 0;
			g->t.c = t->c;
			g->t.n = 0;
			for (factor = 0; factor < t->n; factor++)
			{
				int variable = t->f[factor];

				if (variable < VARIABLE_V0)
				{
					int stage = variable / 4;

					if ((variable & 3) == channel && compile.drawable[stage] && (compile.native & (1 << stage)) &&
						!(g->signature & (1 << stage)))
					{
						g->signature |= (unsigned char)(1 << stage);
						continue;
					}
				}
				g->t.f[g->t.n++] = (unsigned char)variable;
			}
		}
	}
}

/* a recipe under construction */
static struct dc_material_recipe building;

/* the combiners' result as one evaluation gives it, for plans 1-3 (plan 4
evaluates them again, stage by stage) */
static struct poly result_polys[4];

static int stage_count(unsigned char signature)
{
	int count = 0;

	while (signature)
	{
		count += signature & 1;
		signature >>= 1;
	}
	return count;
}

static int lowest_stage(unsigned char signature)
{
	int stage;

	for (stage = 0; stage < 4; stage++)
	{
		if (signature & (1 << stage))
			return stage;
	}
	return -1;
}

/* a term into the recipe, its remaining texel factors marked sampled */
static int recipe_term(struct dc_material_recipe *recipe, const struct term *t, float scale, unsigned char extra_sampled)
{
	struct dc_material_term *out;
	int factor;

	if (recipe->term_count >= DC_MATERIAL_MAXIMUM_TERMS)
	{
		fail("too many terms in the recipe");
		return 0;
	}
	if (t->n + stage_count(extra_sampled) > DC_MATERIAL_TERM_FACTORS)
	{
		fail("too many factors in a recipe term");
		return 0;
	}
	out = &recipe->terms[recipe->term_count++];
	out->coefficient = t->c * scale;
	out->factor_count = 0;
	for (factor = 0; factor < t->n; factor++)
	{
		int variable = t->f[factor];

		out->factors[out->factor_count++] = (unsigned char)variable;
		if (variable < VARIABLE_V0)
		{
			recipe->samples |= (unsigned char)(1 << (variable / 4));
			recipe->quality |= DC_MATERIAL_APPROXIMATE_SAMPLED;
		}
		else if (variable >= VARIABLE_V1 && variable < VARIABLE_R)
			recipe->reads_v1 = 1;
	}
	return 1;
}

/* the extra texel factors a term in a pass of the given stage needs: the
signature's other stages, sampled in the term's channel */
static void term_with_samples(const struct group_term *g, int channel, int pass_stage, struct term *out)
{
	int stage;

	*out = g->t;
	for (stage = 0; stage < 4; stage++)
	{
		if (!(g->signature & (1 << stage)) || stage == pass_stage)
			continue;
		if (out->n >= FACTORS)
		{
			fail("too many factors in a sampled term");
			return;
		}
		out->f[out->n++] = (unsigned char)(stage * 4 + channel);
	}
}

/* a color's channel: the terms of the groups selected (select(signature)),
times scale; a term's other stages sampled */
typedef int (*group_select)(unsigned char signature, void *context);

static void color_channel_add(struct dc_material_recipe *recipe, struct dc_material_color *color, int channel,
	group_select select, void *context, int pass_stage, float scale)
{
	int index;

	color->first[channel] = recipe->term_count;
	color->count[channel] = 0;
	for (index = 0; index < groups.count[channel]; index++)
	{
		const struct group_term *g = &groups.terms[channel][index];
		struct term t;

		if (!select(g->signature, context))
			continue;
		term_with_samples(g, channel, pass_stage, &t);
		if (compile.failure || !recipe_term(recipe, &t, scale, 0))
			return;
		color->count[channel]++;
	}
}

static void color_empty(struct dc_material_recipe *recipe, struct dc_material_color *color)
{
	int channel;

	for (channel = 0; channel < 4; channel++)
	{
		color->first[channel] = recipe->term_count;
		color->count[channel] = 0;
	}
}

/* a constant color into the recipe */
static void color_constant(struct dc_material_recipe *recipe, struct dc_material_color *color, const float *value)
{
	int channel;

	for (channel = 0; channel < 4; channel++)
	{
		struct term t;

		color->first[channel] = recipe->term_count;
		color->count[channel] = 0;
		if (value[channel] == 0.0f)
			continue;
		t.c = value[channel];
		t.n = 0;
		if (recipe_term(recipe, &t, 1.0f, 0))
			color->count[channel] = 1;
	}
}

/* the bounds of a color's channel: is it within the PVR's 0-1? */
static void color_bounds(const struct dc_material_recipe *recipe, const struct dc_material_color *color, int channel,
	float *lo, float *hi)
{
	int index;

	*lo = *hi = 0.0f;
	for (index = 0; index < color->count[channel]; index++)
	{
		const struct dc_material_term *t = &recipe->terms[color->first[channel] + index];

		if (!t->factor_count)
		{
			*lo += t->coefficient;
			*hi += t->coefficient;
		}
		else if (t->coefficient > 0.0f)
			*hi += t->coefficient;
		else
			*lo += t->coefficient;
	}
}

static void colors_check(struct dc_material_recipe *recipe, const struct dc_material_pass *pass)
{
	int channel;

	for (channel = 0; channel < 4; channel++)
	{
		float lo, hi;

		color_bounds(recipe, &pass->color, channel, &lo, &hi);
		if (lo < -1.0e-4f || hi > 1.0f + 1.0e-4f)
			recipe->quality |= DC_MATERIAL_APPROXIMATE_UNCLAMPED;
		if (channel < 3)
		{
			color_bounds(recipe, &pass->offset_color, channel, &lo, &hi);
			if (lo < -1.0e-4f || hi > 1.0f + 1.0e-4f)
				recipe->quality |= DC_MATERIAL_APPROXIMATE_UNCLAMPED;
		}
	}
}

static struct dc_material_pass *pass_new(struct dc_material_recipe *recipe)
{
	struct dc_material_pass *pass;

	if (recipe->pass_count >= DC_MATERIAL_MAXIMUM_PASSES)
	{
		fail("too many passes");
		return NULL;
	}
	pass = &recipe->passes[recipe->pass_count++];
	memset(pass, 0, sizeof(*pass));
	pass->stage = -1;
	color_empty(recipe, &pass->color);
	color_empty(recipe, &pass->offset_color);
	return pass;
}

static int select_signature_has(unsigned char signature, void *context)
{
	return (signature & *(unsigned char *)context) != 0;
}

static int select_signature_none(unsigned char signature, void *context)
{
	(void)context;
	return signature == 0;
}

static int select_signature_lacks(unsigned char signature, void *context)
{
	return (signature & *(unsigned char *)context) == 0;
}

static int select_signature_is(unsigned char signature, void *context)
{
	return signature == *(unsigned char *)context;
}

/* the stage that draws best as a pass's own: weighted by the terms it is
the only texture of */
static int primary_stage_choose(void)
{
	float weights[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	int channel, index, stage, best = -1;

	for (channel = 0; channel < 4; channel++)
	{
		for (index = 0; index < groups.count[channel]; index++)
		{
			const struct group_term *g = &groups.terms[channel][index];
			float weight = fabsf(g->t.c) * (channel == 3 ? 0.5f : 1.0f);

			for (stage = 0; stage < 4; stage++)
			{
				if (g->signature & (1 << stage))
					weights[stage] += stage_count(g->signature) == 1 ? 2.0f * weight : weight;
			}
		}
	}
	for (stage = 0; stage < 4; stage++)
	{
		if (weights[stage] > 0.0f && (best < 0 || weights[stage] > weights[best] + EPSILON))
			best = stage;
	}
	return best;
}

static void pass_first_state(struct dc_material_pass *pass, const struct framebuffer *fb)
{
	pass->list = fb->list;
	pass->source_blend = fb->source;
	pass->destination_blend = fb->destination;
	pass->alpha_test = compile.input->alpha_test;
	pass->depth = DC_MATERIAL_DEPTH_DRAW;
}

/* the alpha of a pass drawn with the given stage: its terms of the stage
times its texel's alpha, or (none of them reading it) all its terms with
the texture's alpha unused */
static void pass_alpha(struct dc_material_recipe *recipe, struct dc_material_pass *pass, int stage,
	const float *scale)
{
	unsigned char bit = (unsigned char)(stage >= 0 ? 1 << stage : 0);
	int index, uses = 0, others = 0;

	for (index = 0; index < groups.count[3]; index++)
	{
		if (bit && (groups.terms[3][index].signature & bit))
			uses = 1;
		else
			others = 1;
	}
	if (uses)
	{
		pass->texture_alpha = 1;
		color_channel_add(recipe, &pass->color, 3, select_signature_has, &bit, stage, scale[3]);
		if (others)
		{
			/* (alpha = texel * X + Y: the PVR has only the product) */
			int first = pass->color.first[3], count = pass->color.count[3];

			color_channel_add(recipe, &pass->color, 3, select_signature_lacks, &bit, stage, scale[3]);
			pass->color.first[3] = (unsigned short)first;
			pass->color.count[3] = (unsigned char)(count + pass->color.count[3]);
			recipe->quality |= DC_MATERIAL_APPROXIMATE_OTHER;
		}
	}
	else
	{
		static unsigned char everything = 0x0f;

		pass->texture_alpha = 0;
		color_channel_add(recipe, &pass->color, 3, select_signature_lacks, &everything, -1, scale[3]);
		{
			/* (the terms of other stages' alpha: sampled) */
			int first = pass->color.first[3], count = pass->color.count[3];

			color_channel_add(recipe, &pass->color, 3, select_signature_has, &everything, -1, scale[3]);
			pass->color.first[3] = (unsigned short)first;
			pass->color.count[3] = (unsigned char)(count + pass->color.count[3]);
		}
	}
}

/* plan 1: one pass, the primary stage's terms modulating its texture, the
texture-free terms as offset color; every other texture sampled */
static void single_pass_colors(struct dc_material_recipe *recipe, struct dc_material_pass *pass, const float *scale)
{
	int stage = primary_stage_choose(), channel;
	unsigned char bit = (unsigned char)(stage >= 0 ? 1 << stage : 0);

	pass->stage = (signed char)stage;
	for (channel = 0; channel < 3; channel++)
	{
		if (stage >= 0)
		{
			color_channel_add(recipe, &pass->color, channel, select_signature_has, &bit, stage, scale[channel]);
			color_channel_add(recipe, &pass->offset_color, channel, select_signature_lacks, &bit, -1, scale[channel]);
		}
		else
		{
			static unsigned char everything = 0x0f;

			color_channel_add(recipe, &pass->color, channel, select_signature_lacks, &everything, -1, scale[channel]);
		}
		if (pass->offset_color.count[channel])
			pass->offset = 1;
	}
	pass_alpha(recipe, pass, stage, scale);
	colors_check(recipe, pass);
	/* a color or offset color outside 0-1 (a clamp of the texel's the NV2A
	applies between stages): drawn through its values at texels 0 and 1 */
	for (channel = 0; channel < 3 && stage >= 0; channel++)
	{
		float lo, hi, olo, ohi;

		color_bounds(recipe, &pass->color, channel, &lo, &hi);
		color_bounds(recipe, &pass->offset_color, channel, &olo, &ohi);
		if (lo < -1.0e-4f || hi > 1.0f + 1.0e-4f || olo < -1.0e-4f || ohi > 1.0f + 1.0e-4f)
			pass->secant = 1;
	}
}

static void plan_single(struct dc_material_recipe *recipe, const struct framebuffer *fb)
{
	struct dc_material_pass *pass;

	groups_make(result_polys);
	pass = pass_new(recipe);

	if (!pass)
		return;
	pass_first_state(pass, fb);
	single_pass_colors(recipe, pass, fb->source_scale);
}

/* plan 2: the primary stage's pass as plan 1 (with the texture-free terms),
then a pass for each other stage, added on the same surface: where the
framebuffer adds (fb->additive), or adds times the alpha and the alpha
reads no texture (fb->additive_alpha) */
static void plan_additive(struct dc_material_recipe *recipe, const struct framebuffer *fb)
{
	struct dc_material_pass *pass;
	int stage, channel, other, alpha_textured = 0, index;
	unsigned char done;

	groups_make(result_polys);
	pass = pass_new(recipe);
	stage = primary_stage_choose();

	if (!pass)
		return;
	if (stage < 0)
	{
		fail("no texture");
		return;
	}
	for (index = 0; index < groups.count[3]; index++)
	{
		if (groups.terms[3][index].signature)
			alpha_textured = 1;
	}
	if (!fb->additive && !(fb->additive_alpha && !alpha_textured))
	{
		fail("blending cannot be drawn in parts");
		return;
	}
	pass_first_state(pass, fb);
	pass->stage = (signed char)stage;
	done = (unsigned char)(1 << stage);
	for (channel = 0; channel < 3; channel++)
	{
		color_channel_add(recipe, &pass->color, channel, select_signature_has, &done, stage, fb->source_scale[channel]);
		color_channel_add(recipe, &pass->offset_color, channel, select_signature_none, NULL, -1, fb->source_scale[channel]);
		if (pass->offset_color.count[channel])
			pass->offset = 1;
	}
	pass_alpha(recipe, pass, stage, fb->source_scale);
	colors_check(recipe, pass);

	/* the others, by their lowest stage not drawn yet */
	for (other = 0; other < 4 && !compile.failure; other++)
	{
		unsigned char bit = (unsigned char)(1 << other);
		int any = 0;

		if (done & bit)
			continue;
		for (channel = 0; channel < 3; channel++)
		{
			for (index = 0; index < groups.count[channel]; index++)
			{
				unsigned char signature = groups.terms[channel][index].signature;

				if ((signature & bit) && !(signature & done))
					any = 1;
			}
		}
		if (!any)
			continue;
		pass = pass_new(recipe);
		if (!pass)
			return;
		pass->stage = (signed char)other;
		pass->list = DC_PVR_LIST_TRANSLUCENT;
		pass->depth = DC_MATERIAL_DEPTH_SAME_SURFACE;
		pass->condition = DC_MATERIAL_WHEN_COLOR;
		for (channel = 0; channel < 3; channel++)
		{
			unsigned char select = bit;

			/* (the terms with this stage and none drawn already) */
			{
				int first = recipe->term_count, count = 0;

				for (index = 0; index < groups.count[channel]; index++)
				{
					const struct group_term *g = &groups.terms[channel][index];
					struct term t;

					if (!(g->signature & select) || (g->signature & done))
						continue;
					term_with_samples(g, channel, other, &t);
					if (compile.failure || !recipe_term(recipe, &t, fb->source_scale[channel], 0))
						return;
					count++;
				}
				pass->color.first[channel] = (unsigned short)first;
				pass->color.count[channel] = (unsigned char)count;
			}
		}
		if (fb->additive)
		{
			pass->source_blend = DC_PVR_BLEND_ONE;
			pass->destination_blend = DC_PVR_BLEND_ONE;
			pass->texture_alpha = 0;
		}
		else
		{
			static unsigned char everything = 0x0f;

			/* the same alpha as the first pass: it reads no texture */
			pass->source_blend = DC_PVR_BLEND_SOURCE_ALPHA;
			pass->destination_blend = DC_PVR_BLEND_ONE;
			pass->texture_alpha = 0;
			color_channel_add(recipe, &pass->color, 3, select_signature_lacks, &everything, -1, fb->source_scale[3]);
		}
		colors_check(recipe, pass);
		done |= bit;
	}
}

static int result_pending;

/* plan 3, without the secondary buffer, for an alpha blend whose alpha is
one stage's (or none) and whose color is a sum of single stages' (a layer
whose color is another map's than its alpha: the sky's clouds, an A8 mask
over a cloud map): the frame's own alpha holds the alpha. Its alpha cleared
(untextured (1, 1, 1, 0), the frame times it); the alpha's pass, its color
black (ONE, INVERSE_SOURCE_ALPHA: the frame times 1 - alpha, and its alpha
the alpha); then each stage's color, alpha 0, added times the frame's alpha
(DESTINATION_ALPHA, ONE). The frame's alpha is a pixel's: interleaved, as
the secondary buffer. FALSE: it does not apply */
static int plan_destination_alpha(struct dc_material_recipe *recipe, const struct framebuffer *fb)
{
	static const float clear[4] = { 1.0f, 1.0f, 1.0f, 0.0f };
	unsigned char alpha_signature = 0, signatures[16];
	int signature_count = 0, channel, index, sig, any_alpha = 0;
	struct dc_material_pass *pass;

	if (fb->source != DC_PVR_BLEND_SOURCE_ALPHA || fb->destination != DC_PVR_BLEND_INVERSE_SOURCE_ALPHA ||
		fb->approximate)
	{
		return 0;
	}
	/* the alpha: one signature of at most one stage, positive */
	for (index = 0; index < groups.count[3]; index++)
	{
		const struct group_term *g = &groups.terms[3][index];

		if (stage_count(g->signature) > 1 || g->t.c <= 0.0f || (any_alpha && g->signature != alpha_signature))
			return 0;
		alpha_signature = g->signature;
		any_alpha = 1;
	}
	/* the color: single stages' terms, positive */
	for (channel = 0; channel < 3; channel++)
	{
		for (index = 0; index < groups.count[channel]; index++)
		{
			const struct group_term *g = &groups.terms[channel][index];
			int known = 0, k;

			if (stage_count(g->signature) > 1 || g->t.c <= 0.0f)
				return 0;
			for (k = 0; k < signature_count; k++)
				known |= signatures[k] == g->signature;
			if (!known)
				signatures[signature_count++] = g->signature;
		}
	}
	if (!signature_count)
		return 0;

	/* the frame's alpha cleared */
	pass = pass_new(recipe);
	if (!pass)
		return 1;
	pass->source_blend = DC_PVR_BLEND_ZERO;
	pass->destination_blend = DC_PVR_BLEND_OTHER_COLOR;
	pass->depth = DC_MATERIAL_DEPTH_DRAW_NO_WRITE;
	color_constant(recipe, &pass->color, clear);

	/* the alpha's pass */
	pass = pass_new(recipe);
	if (!pass)
		return 1;
	pass->stage = (signed char)lowest_stage(alpha_signature);
	pass->texture_alpha = pass->stage >= 0;
	pass->source_blend = DC_PVR_BLEND_ONE;
	pass->destination_blend = DC_PVR_BLEND_INVERSE_SOURCE_ALPHA;
	pass->depth = DC_MATERIAL_DEPTH_SAME_SURFACE;
	color_channel_add(recipe, &pass->color, 3, select_signature_is, &alpha_signature, pass->stage, 1.0f);
	if (compile.failure)
		return 1;
	colors_check(recipe, pass);

	/* each stage's color, times the frame's alpha (the last with the draw's
	depth write) */
	for (sig = 0; sig < signature_count && !compile.failure; sig++)
	{
		pass = pass_new(recipe);
		if (!pass)
			return 1;
		pass->stage = (signed char)lowest_stage(signatures[sig]);
		pass->texture_alpha = 0;
		pass->source_blend = DC_PVR_BLEND_DESTINATION_ALPHA;
		pass->destination_blend = DC_PVR_BLEND_ONE;
		pass->depth = sig + 1 < signature_count ? DC_MATERIAL_DEPTH_SAME_SURFACE : DC_MATERIAL_DEPTH_DRAW;
		for (channel = 0; channel < 3 && !compile.failure; channel++)
			color_channel_add(recipe, &pass->color, channel, select_signature_is, &signatures[sig], pass->stage, 1.0f);
		colors_check(recipe, pass);
	}
	for (index = 0; index < recipe->pass_count; index++)
		recipe->passes[index].list = DC_PVR_LIST_TRANSLUCENT;
	/* (several colors' sum clamps where the frame's does, not as a whole) */
	if (signature_count > 1 && result_pending)
		recipe->quality |= DC_MATERIAL_APPROXIMATE_UNCLAMPED;
	recipe->interleave = 1;
	return 1;
}

/* plan 3: the color built in the secondary accumulation buffer, then blended
into the frame by the framebuffer's blending: a product of textures first
(its first stage's pass, then each other stage's multiplying), then each
group's pass added; a difference (negative terms) as 1 - (1 - P + N).
Where the blending replaces the frame (an alpha blend whose alpha is 1: the
sky's base layer, its maps opaque), the same passes build the color in the
frame itself; and an alpha blend of single stages' colors keeps its alpha in
the frame's (plan_destination_alpha). Neither needs the secondary buffer,
which Flycast honours only in its sorted translucent list (KOS's is
presorted), so they are made first */
static void plan_secondary(struct dc_material_recipe *recipe, const struct framebuffer *fb)
{
	unsigned char product = 0, signatures[16];
	int signature_count = 0, channel, index, negative = 0, first_pass = 1, sig, in_frame;
	struct dc_material_pass *pass;
	float alpha;

	groups_make(result_polys);

	if (!(compile.input->flags & DC_MATERIAL_ALLOW_SECONDARY))
	{
		fail("secondary buffer not allowed");
		return;
	}
	if (compile.input->alpha_test)
	{
		fail("alpha test with the secondary buffer");
		return;
	}
	if (plan_destination_alpha(recipe, fb))
		return;
	in_frame = fb->source == DC_PVR_BLEND_SOURCE_ALPHA && fb->destination == DC_PVR_BLEND_INVERSE_SOURCE_ALPHA &&
		!fb->approximate && poly_is_constant(&result_polys[3], &alpha) && fabsf(alpha - 1.0f) < EPSILON;
	/* the signatures present, and their signs */
	for (channel = 0; channel < 4; channel++)
	{
		for (index = 0; index < groups.count[channel]; index++)
		{
			const struct group_term *g = &groups.terms[channel][index];
			int known = 0, k;

			for (k = 0; k < signature_count; k++)
				known |= signatures[k] == g->signature;
			if (!known)
				signatures[signature_count++] = g->signature;
			if (stage_count(g->signature) >= 2)
			{
				if (product && product != g->signature)
				{
					fail("two products of textures");
					return;
				}
				product = g->signature;
			}
			if (g->t.c < 0.0f)
				negative = 1;
		}
	}

	/* the product: its lowest stage's pass, with its terms, then the others
	multiplying */
	if (product)
	{
		int stage = lowest_stage(product), other;

		pass = pass_new(recipe);
		if (!pass)
			return;
		pass->stage = (signed char)stage;
		pass->texture_alpha = 1;
		pass->destination_secondary = 1;
		pass->source_blend = DC_PVR_BLEND_ONE;
		pass->destination_blend = DC_PVR_BLEND_ZERO;
		pass->depth = DC_MATERIAL_DEPTH_DRAW_NO_WRITE;
		for (channel = 0; channel < 4; channel++)
		{
			int first = recipe->term_count, count = 0;

			for (index = 0; index < groups.count[channel]; index++)
			{
				const struct group_term *g = &groups.terms[channel][index];
				struct term t;

				if (g->signature != product || g->t.c < 0.0f)
					continue;
				t = g->t;
				if (!recipe_term(recipe, &t, 1.0f, 0))
					return;
				count++;
			}
			pass->color.first[channel] = (unsigned short)first;
			pass->color.count[channel] = (unsigned char)count;
		}
		colors_check(recipe, pass);
		first_pass = 0;
		for (other = stage + 1; other < 4; other++)
		{
			static const float white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };

			if (!(product & (1 << other)))
				continue;
			pass = pass_new(recipe);
			if (!pass)
				return;
			pass->stage = (signed char)other;
			pass->texture_alpha = 1;
			pass->destination_secondary = 1;
			pass->source_blend = DC_PVR_BLEND_OTHER_COLOR;
			pass->destination_blend = DC_PVR_BLEND_ZERO;
			pass->depth = DC_MATERIAL_DEPTH_SAME_SURFACE;
			color_constant(recipe, &pass->color, white);
		}
	}

	/* the sums: each other signature's pass (texture-free last: an untextured
	pass), positive terms only */
	for (sig = 0; sig < signature_count && !compile.failure; sig++)
	{
		unsigned char signature = signatures[sig];
		int stage = lowest_stage(signature), any = 0;

		if (signature == product && product)
			continue;
		for (channel = 0; channel < 4; channel++)
		{
			for (index = 0; index < groups.count[channel]; index++)
			{
				if (groups.terms[channel][index].signature == signature && groups.terms[channel][index].t.c > 0.0f)
					any = 1;
			}
		}
		if (!any)
			continue;
		pass = pass_new(recipe);
		if (!pass)
			return;
		pass->stage = (signed char)stage;
		pass->texture_alpha = stage >= 0;
		pass->destination_secondary = 1;
		pass->source_blend = DC_PVR_BLEND_ONE;
		pass->destination_blend = first_pass ? DC_PVR_BLEND_ZERO : DC_PVR_BLEND_ONE;
		pass->depth = first_pass ? DC_MATERIAL_DEPTH_DRAW_NO_WRITE : DC_MATERIAL_DEPTH_SAME_SURFACE;
		first_pass = 0;
		for (channel = 0; channel < 4; channel++)
		{
			int first = recipe->term_count, count = 0;

			for (index = 0; index < groups.count[channel]; index++)
			{
				const struct group_term *g = &groups.terms[channel][index];
				struct term t;

				if (g->signature != signature || g->t.c <= 0.0f)
					continue;
				term_with_samples(g, channel, stage, &t);
				if (compile.failure || !recipe_term(recipe, &t, 1.0f, 0))
					return;
				count++;
			}
			pass->color.first[channel] = (unsigned short)first;
			pass->color.count[channel] = (unsigned char)count;
		}
		colors_check(recipe, pass);
	}
	if (first_pass)
	{
		static const float black[4] = { 0.0f, 0.0f, 0.0f, 0.0f };

		/* (nothing positive: black) */
		pass = pass_new(recipe);
		if (!pass)
			return;
		pass->destination_secondary = 1;
		pass->source_blend = DC_PVR_BLEND_ONE;
		pass->destination_blend = DC_PVR_BLEND_ZERO;
		pass->depth = DC_MATERIAL_DEPTH_DRAW_NO_WRITE;
		color_constant(recipe, &pass->color, black);
	}

	/* the negative terms: 1 - (1 - P + N), where P (the positive terms) stays
	within 1: the buffer holds it clamped */
	if (negative)
	{
		for (channel = 0; channel < 4; channel++)
		{
			float sum = 0.0f;

			for (index = 0; index < groups.count[channel]; index++)
			{
				if (groups.terms[channel][index].t.c > 0.0f)
					sum += groups.terms[channel][index].t.c;
			}
			if (sum > 1.0f + 1.0e-4f)
			{
				fail("a difference of a sum that saturates");
				return;
			}
		}
	}
	if (negative)
	{
		static const float white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };

		pass = pass_new(recipe);
		if (!pass)
			return;
		pass->destination_secondary = 1;
		pass->source_blend = DC_PVR_BLEND_INVERSE_OTHER_COLOR;
		pass->destination_blend = DC_PVR_BLEND_ZERO;
		pass->depth = DC_MATERIAL_DEPTH_SAME_SURFACE;
		color_constant(recipe, &pass->color, white);
		for (sig = 0; sig < signature_count && !compile.failure; sig++)
		{
			unsigned char signature = signatures[sig];
			int stage = lowest_stage(signature), any = 0;

			if (signature == product && product)
			{
				fail("a negative product");
				return;
			}
			for (channel = 0; channel < 4; channel++)
			{
				for (index = 0; index < groups.count[channel]; index++)
				{
					if (groups.terms[channel][index].signature == signature && groups.terms[channel][index].t.c < 0.0f)
						any = 1;
				}
			}
			if (!any)
				continue;
			pass = pass_new(recipe);
			if (!pass)
				return;
			pass->stage = (signed char)stage;
			pass->texture_alpha = stage >= 0;
			pass->destination_secondary = 1;
			pass->source_blend = DC_PVR_BLEND_ONE;
			pass->destination_blend = DC_PVR_BLEND_ONE;
			pass->depth = DC_MATERIAL_DEPTH_SAME_SURFACE;
			for (channel = 0; channel < 4; channel++)
			{
				int first = recipe->term_count, count = 0;

				for (index = 0; index < groups.count[channel]; index++)
				{
					const struct group_term *g = &groups.terms[channel][index];
					struct term t;

					if (g->signature != signature || g->t.c >= 0.0f)
						continue;
					term_with_samples(g, channel, stage, &t);
					if (compile.failure || !recipe_term(recipe, &t, -1.0f, 0))
						return;
					count++;
				}
				pass->color.first[channel] = (unsigned short)first;
				pass->color.count[channel] = (unsigned char)count;
			}
			colors_check(recipe, pass);
		}
		pass = pass_new(recipe);
		if (!pass)
			return;
		pass->destination_secondary = 1;
		pass->source_blend = DC_PVR_BLEND_INVERSE_OTHER_COLOR;
		pass->destination_blend = DC_PVR_BLEND_ZERO;
		pass->depth = DC_MATERIAL_DEPTH_SAME_SURFACE;
		color_constant(recipe, &pass->color, white);
		/* (exact only where the positive part stays within 0-1: noted by
		its pass's bounds) */
	}

	/* (a sum of passes clamps as the whole only where its terms are all
	positive; noted as before for the secondary buffer's own recipes) */
	if (result_pending && (negative || !in_frame))
		recipe->quality |= DC_MATERIAL_APPROXIMATE_UNCLAMPED;

	/* built in the frame: its last pass with the draw's depth write */
	if (in_frame)
	{
		for (index = 0; index < recipe->pass_count; index++)
		{
			recipe->passes[index].destination_secondary = 0;
			recipe->passes[index].list = DC_PVR_LIST_TRANSLUCENT;
		}
		recipe->passes[recipe->pass_count - 1].depth = DC_MATERIAL_DEPTH_DRAW;
		recipe->interleave = 1;
		return;
	}

	/* into the frame, by the framebuffer's blending */
	pass = pass_new(recipe);
	if (!pass)
		return;
	pass->source_secondary = 1;
	pass->list = DC_PVR_LIST_TRANSLUCENT;
	pass->source_blend = fb->source;
	pass->destination_blend = fb->destination;
	pass->depth = DC_MATERIAL_DEPTH_DRAW;
	if (fb->source_scale[0] != 1.0f || fb->source_scale[1] != 1.0f || fb->source_scale[2] != 1.0f)
	{
		/* (a constant source factor: the PVR's source is the buffer's color
		itself, which cannot be scaled) */
		recipe->quality |= DC_MATERIAL_APPROXIMATE_OTHER;
	}
	for (index = 0; index < recipe->pass_count; index++)
		recipe->passes[index].list = DC_PVR_LIST_TRANSLUCENT;
	recipe->interleave = 1;
}

/* plan 4: the combiners' own order, with r0 in the secondary buffer (the
"accumulator"; or in the frame, where the draw replaces it: an alpha blend
whose alpha is 1). r0's first write is drawn into the buffer as a pass; from
then on r0 is variables (R: VARIABLE_R + channel) and each stage that
writes it again is matched to the PVR's blending of the buffer with a
pass's color X: X * source factor + R * destination factor, X derived for
each blending tried and the blend checked by computing it back. A stage
can also be a product then a sum (two passes), or a difference (R - Y as
1 - (1 - R + Y), three). The final combiner is one more such write, then
the buffer is blended into the frame. The NV2A clamps r0 at every stage
as the buffer does, so where every stage matches, the recipe is exact
(but for r0 going below 0 between stages). */

static int poly_reads(const struct poly *p, int first, int count)
{
	int index, factor;

	if (p->unknown)
		return 1;
	for (index = 0; index < p->n; index++)
	{
		for (factor = 0; factor < p->t[index].n; factor++)
		{
			if (p->t[index].f[factor] >= first && p->t[index].f[factor] < first + count)
				return 1;
		}
	}
	return 0;
}

/* d p / d variable */
static void poly_derivative(struct poly *out, const struct poly *p, int variable)
{
	static struct poly result;
	int index, factor;

	poly_zero(&result);
	for (index = 0; index < p->n; index++)
	{
		const struct term *t = &p->t[index];
		struct term d;
		int occurrences = 0, removed = 0;

		d.c = t->c;
		d.n = 0;
		for (factor = 0; factor < t->n; factor++)
		{
			if (t->f[factor] == variable)
			{
				occurrences++;
				if (!removed)
				{
					removed = 1;
					continue;
				}
			}
			d.f[d.n++] = t->f[factor];
		}
		if (occurrences)
			poly_add_term(&result, &d, (float)occurrences);
	}
	poly_copy(out, &result);
}

/* p with the variables [first, first + count) set to 0 */
static void poly_at_zero(struct poly *out, const struct poly *p, int first, int count)
{
	static struct poly result;
	int index, factor;

	poly_zero(&result);
	for (index = 0; index < p->n; index++)
	{
		int reads = 0;

		for (factor = 0; factor < p->t[index].n; factor++)
			reads |= p->t[index].f[factor] >= first && p->t[index].f[factor] < first + count;
		if (!reads)
			poly_add_term(&result, &p->t[index], 1.0f);
	}
	poly_copy(out, &result);
}

/* p / divisor, the divisor a single term whose factors every term of p has */
static int poly_divide(struct poly *out, const struct poly *p, const struct poly *divisor)
{
	static struct poly result;
	const struct term *d;
	int index, factor, k;

	if (divisor->unknown || !divisor->n || p->unknown)
		return 0;
	if (divisor->n > 1)
	{
		/* p a constant times the divisor (a lerp's 0.5 (1 - v0.a) over 1 - v0.a) */
		float ratio;

		for (index = 0; index < divisor->n && !term_same(&divisor->t[index], &p->t[0]); index++)
			;
		if (!p->n || index == divisor->n || fabsf(divisor->t[index].c) <= EPSILON)
			return 0;
		ratio = p->t[0].c / divisor->t[index].c;
		poly_copy(&result, divisor);
		poly_scale(&result, ratio);
		if (!poly_equal(&result, p))
			return 0;
		poly_constant(out, ratio);
		return 1;
	}
	if (fabsf(divisor->t[0].c) <= EPSILON)
		return 0;
	d = &divisor->t[0];
	poly_zero(&result);
	for (index = 0; index < p->n; index++)
	{
		struct term t = p->t[index];

		for (factor = 0; factor < d->n; factor++)
		{
			for (k = 0; k < t.n && t.f[k] != d->f[factor]; k++)
				;
			if (k == t.n)
				return 0;
			memmove(&t.f[k], &t.f[k + 1], (size_t)(t.n - k - 1));
			t.n--;
		}
		poly_add_term(&result, &t, 1.0f / d->c);
	}
	poly_copy(out, &result);
	return 1;
}

/* r0.a read after the stage (by a stage's input, a mux, or the final
combiner), or the result's alpha used */
static int r0_alpha_read_after(int stage, int alpha_used)
{
	const struct dc_material_input *input = compile.input;
	int count = (int)(input->combiner_count & 0xff), later, shift;
	uint32_t abcd = input->final_combiner_inputs_abcd, efg = input->final_combiner_inputs_efg;

	if (count > 8)
		count = 8;
	for (later = stage + 1; later < count; later++)
	{
		for (shift = 0; shift < 32; shift += 8)
		{
			if (((input->rgb_inputs[later] >> shift) & 0x1f) == 0x1c || ((input->alpha_inputs[later] >> shift) & 0x1f) == 0x1c)
				return 1;
		}
		if (((input->rgb_outputs[later] | input->alpha_outputs[later]) >> 12) & 0x04)
			return 1;
	}
	if (!abcd && !efg)
		return alpha_used;
	for (shift = 0; shift < 32; shift += 8)
	{
		if (((abcd >> shift) & 0x1f) == 0x1c)
			return 1;
		if (shift >= 16 && ((efg >> shift) & 0x1f) == 0x1c)
			return 1;
	}
	return alpha_used && ((efg >> 8) & 0x0f) == REGISTER_R0;
}

/* r0 read at all after the stage */
static int r0_read_after(int stage)
{
	const struct dc_material_input *input = compile.input;
	int count = (int)(input->combiner_count & 0xff), later, shift;

	if (count > 8)
		count = 8;
	for (later = stage + 1; later < count; later++)
	{
		for (shift = 0; shift < 32; shift += 8)
		{
			if (((input->rgb_inputs[later] >> shift) & 0x0f) == REGISTER_R0 ||
				((input->alpha_inputs[later] >> shift) & 0x0f) == REGISTER_R0)
				return 1;
		}
	}
	return 0;
}

/* a pass of color X (rgba, no R) into the buffer, its colors as plan_single
makes them; alpha_free: the pass's alpha is not needed */
static int accumulator_pass(struct dc_material_recipe *recipe, const struct poly *x, unsigned char source,
	unsigned char destination, int alpha_free, int first)
{
	static const float ones[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
	struct poly *channels = scratch.accumulator.channels;
	struct dc_material_pass *pass;
	int channel;

	for (channel = 0; channel < 4; channel++)
	{
		if (poly_reads(&x[channel], VARIABLE_R, 4))
			return 0;
		poly_copy(&channels[channel], &x[channel]);
	}
	if (alpha_free)
		poly_constant(&channels[3], 1.0f);
	pass = pass_new(recipe);
	if (!pass)
		return 0;
	pass->list = DC_PVR_LIST_TRANSLUCENT;
	pass->destination_secondary = 1;
	pass->source_blend = source;
	pass->destination_blend = destination;
	pass->depth = first ? DC_MATERIAL_DEPTH_DRAW_NO_WRITE : DC_MATERIAL_DEPTH_SAME_SURFACE;
	groups_make(channels);
	single_pass_colors(recipe, pass, ones);
	return !compile.failure;
}

static void poly_inverse(struct poly *p)
{
	poly_scale(p, -1.0f);
	poly_add_constant(p, 1.0f);
}

/* a blending's factor, for a channel, as a polynomial of X and R */
static void blend_factor_poly(struct poly *out, unsigned char factor, int source_side, const struct poly *x, int channel)
{
	switch (factor)
	{
	case DC_PVR_BLEND_ZERO:
		poly_constant(out, 0.0f);
		return;
	case DC_PVR_BLEND_ONE:
		poly_constant(out, 1.0f);
		return;
	case DC_PVR_BLEND_OTHER_COLOR:
	case DC_PVR_BLEND_INVERSE_OTHER_COLOR:
		if (source_side)
			poly_variable(out, VARIABLE_R + channel);
		else
			*out = x[channel];
		if (factor == DC_PVR_BLEND_INVERSE_OTHER_COLOR)
			poly_inverse(out);
		return;
	case DC_PVR_BLEND_SOURCE_ALPHA:
	case DC_PVR_BLEND_INVERSE_SOURCE_ALPHA:
		*out = x[3];
		if (factor == DC_PVR_BLEND_INVERSE_SOURCE_ALPHA)
			poly_inverse(out);
		return;
	default:
		poly_variable(out, VARIABLE_R + 3);
		if (factor == DC_PVR_BLEND_INVERSE_DESTINATION_ALPHA)
			poly_inverse(out);
		return;
	}
}

static const unsigned char accumulator_blends[][2] =
{
	{ DC_PVR_BLEND_ONE, DC_PVR_BLEND_ZERO },
	{ DC_PVR_BLEND_ONE, DC_PVR_BLEND_ONE },
	{ DC_PVR_BLEND_ZERO, DC_PVR_BLEND_OTHER_COLOR },
	{ DC_PVR_BLEND_OTHER_COLOR, DC_PVR_BLEND_OTHER_COLOR },
	{ DC_PVR_BLEND_SOURCE_ALPHA, DC_PVR_BLEND_INVERSE_SOURCE_ALPHA },
	{ DC_PVR_BLEND_ONE, DC_PVR_BLEND_INVERSE_OTHER_COLOR },
	{ DC_PVR_BLEND_INVERSE_OTHER_COLOR, DC_PVR_BLEND_ZERO },
	{ DC_PVR_BLEND_ZERO, DC_PVR_BLEND_INVERSE_OTHER_COLOR },
	{ DC_PVR_BLEND_ZERO, DC_PVR_BLEND_SOURCE_ALPHA },
	{ DC_PVR_BLEND_DESTINATION_ALPHA, DC_PVR_BLEND_INVERSE_DESTINATION_ALPHA },
	{ DC_PVR_BLEND_INVERSE_DESTINATION_ALPHA, DC_PVR_BLEND_DESTINATION_ALPHA },
	{ DC_PVR_BLEND_INVERSE_OTHER_COLOR, DC_PVR_BLEND_ONE },
	{ DC_PVR_BLEND_ZERO, DC_PVR_BLEND_DESTINATION_ALPHA },
};

static int blend_reads_source_alpha(unsigned char source, unsigned char destination)
{
	return source == DC_PVR_BLEND_SOURCE_ALPHA || source == DC_PVR_BLEND_INVERSE_SOURCE_ALPHA ||
		destination == DC_PVR_BLEND_SOURCE_ALPHA || destination == DC_PVR_BLEND_INVERSE_SOURCE_ALPHA;
}

/* X for a blending, from P (the stage's new r0, in R): 0 if it cannot be */
static int accumulator_derive(const struct poly *p, unsigned char source, unsigned char destination, int alpha_live,
	struct poly *x)
{
	struct poly *d = &scratch.accumulator.d, *u = &scratch.accumulator.du;
	int channel, reference = alpha_live ? 3 : 0;

	if (source == DC_PVR_BLEND_ZERO && destination == DC_PVR_BLEND_SOURCE_ALPHA)
	{
		/* R * X.a: X.a = d P / d R */
		for (channel = 0; channel < 3; channel++)
			poly_zero(&x[channel]);
		poly_derivative(&x[3], &p[reference], VARIABLE_R + reference);
		return 1;
	}
	if (source == DC_PVR_BLEND_SOURCE_ALPHA)
	{
		/* X X.a + R (1 - X.a): 1 - X.a = d P / d R, X = P(R = 0) / X.a */
		if (destination != DC_PVR_BLEND_INVERSE_SOURCE_ALPHA)
			return 0;
		poly_derivative(u, &p[reference], VARIABLE_R + reference);
		poly_inverse(u);
		for (channel = 0; channel < 3; channel++)
		{
			poly_at_zero(d, &p[channel], VARIABLE_R, 4);
			if (poly_is_zero(d))
				poly_zero(&x[channel]);
			else if (!poly_divide(&x[channel], d, u))
				return 0;
		}
		x[3] = *u;
		return 1;
	}
	for (channel = 0; channel < 4; channel++)
	{
		struct poly *xc = &x[channel], r;

		if (channel == 3 && !alpha_live)
		{
			poly_constant(xc, 1.0f);
			continue;
		}
		switch (source)
		{
		case DC_PVR_BLEND_ONE:
		case DC_PVR_BLEND_INVERSE_OTHER_COLOR:
		case DC_PVR_BLEND_INVERSE_DESTINATION_ALPHA:
			/* (at R = 0 the source factor is 1) */
			poly_at_zero(xc, &p[channel], VARIABLE_R, 4);
			continue;
		case DC_PVR_BLEND_DESTINATION_ALPHA:
			/* X R.a + R (1 - R.a): d/dR.a is X - R (a color channel), X + 1 - 2 R.a (alpha) */
			poly_derivative(d, &p[channel], VARIABLE_R + 3);
			poly_variable(&r, VARIABLE_R + channel);
			poly_combine(xc, d, 1.0f, &r, channel == 3 ? 2.0f : 1.0f);
			if (channel == 3)
				poly_add_constant(xc, -1.0f);
			continue;
		default:
			break;
		}
		/* source factor 0 or the buffer's color: from the destination factor */
		poly_derivative(d, &p[channel], VARIABLE_R + channel);
		switch (destination)
		{
		case DC_PVR_BLEND_OTHER_COLOR:
			poly_copy(xc, d);
			if (source == DC_PVR_BLEND_OTHER_COLOR)
				poly_scale(xc, 0.5f);
			break;
		case DC_PVR_BLEND_INVERSE_OTHER_COLOR:
			poly_copy(xc, d);
			poly_inverse(xc);
			break;
		case DC_PVR_BLEND_DESTINATION_ALPHA:
			poly_constant(xc, channel == 3 ? 1.0f : 0.0f);
			break;
		default:
			return 0;
		}
	}
	return 1;
}

/* does X with the blending give P? */
static int accumulator_check(const struct poly *p, const struct poly *x, unsigned char source, unsigned char destination,
	int alpha_live)
{
	struct poly *sf = &scratch.accumulator.sf, *df = &scratch.accumulator.df;
	struct poly *predicted = &scratch.accumulator.predicted, *r = &scratch.accumulator.r;
	int channel;

	for (channel = 0; channel < 4; channel++)
	{
		if (poly_reads(&x[channel], VARIABLE_R, 4))
			return 0;
		if (channel == 3 && !alpha_live)
			continue;
		blend_factor_poly(sf, source, 1, x, channel);
		blend_factor_poly(df, destination, 0, x, channel);
		poly_multiply(sf, sf, &x[channel]);
		poly_variable(r, VARIABLE_R + channel);
		poly_multiply(df, df, r);
		poly_combine(predicted, sf, 1.0f, df, 1.0f);
		if (compile.failure || !poly_equal(predicted, &p[channel]))
			return 0;
	}
	return 1;
}

/* the PVR's colors are 0-1: X's bounds */
static int accumulator_x_in_range(const struct poly *x, int alpha_needed)
{
	int channel;

	for (channel = 0; channel < 4; channel++)
	{
		float lo, hi;

		if (channel == 3 && !alpha_needed)
			continue;
		poly_bounds(&x[channel], &lo, &hi);
		if (lo < -1.0e-4f || hi > 1.0f + 1.0e-4f)
			return 0;
	}
	return 1;
}

/* a write of r0 (P, in R) as passes into the buffer */
static int accumulator_write(struct dc_material_recipe *recipe, const struct poly *p, int alpha_live)
{
	struct poly *x = scratch.accumulator.x, *u = scratch.accumulator.u, *v = scratch.accumulator.v;
	int index, channel, identity = 1;

	for (channel = 0; channel < 4; channel++)
	{
		struct poly r;

		if (p[channel].unknown)
			return 0;
		if (channel == 3 && !alpha_live)
			continue;
		poly_variable(&r, VARIABLE_R + channel);
		identity &= poly_equal(&p[channel], &r);
	}
	if (identity)
		return 1;
	for (index = 0; index < (int)(sizeof(accumulator_blends) / sizeof(accumulator_blends[0])); index++)
	{
		unsigned char source = accumulator_blends[index][0], destination = accumulator_blends[index][1];
		int reads_alpha = blend_reads_source_alpha(source, destination);

		compile.failure = NULL;
		if (!accumulator_derive(p, source, destination, alpha_live, x) || compile.failure)
			continue;
		if (!accumulator_check(p, x, source, destination, alpha_live) ||
			!accumulator_x_in_range(x, alpha_live || reads_alpha))
			continue;
		return accumulator_pass(recipe, x, source, destination, !alpha_live && !reads_alpha, 0);
	}
	compile.failure = NULL;

	/* R U + V: a product (U), then a sum (V), or a difference (V <= 0) */
	for (channel = 0; channel < 4; channel++)
	{
		if (channel == 3 && !alpha_live)
		{
			poly_constant(&u[3], 1.0f);
			poly_zero(&v[3]);
			continue;
		}
		poly_derivative(&u[channel], &p[channel], VARIABLE_R + channel);
		poly_at_zero(&v[channel], &p[channel], VARIABLE_R, 4);
		if (poly_reads(&u[channel], VARIABLE_R, 4) || poly_reads(&v[channel], VARIABLE_R, 4))
			return 0;
		/* (and nothing else: P = R U + V) */
		{
			struct poly *r = &scratch.accumulator.r, *check = &scratch.accumulator.check;

			poly_variable(r, VARIABLE_R + channel);
			poly_multiply(check, r, &u[channel]);
			poly_combine(check, check, 1.0f, &v[channel], 1.0f);
			if (!poly_equal(check, &p[channel]))
				return 0;
		}
	}
	{
		struct poly *white = scratch.accumulator.white, *plus = scratch.accumulator.plus;
		struct poly *minus = scratch.accumulator.minus, *sum = &scratch.accumulator.sum, *r = &scratch.accumulator.r;
		int unit = 1, zero = 1, has_minus = 0, has_plus = 0, halve = 0, index;
		float value, lo, hi;

		/* V's positive terms and its negative ones (negated) apart */
		for (channel = 0; channel < 4; channel++)
		{
			unit &= poly_is_constant(&u[channel], &value) && fabsf(value - 1.0f) <= 1.0e-5f;
			zero &= poly_is_zero(&v[channel]);
			poly_zero(&plus[channel]);
			poly_zero(&minus[channel]);
			for (index = 0; index < v[channel].n; index++)
			{
				if (v[channel].t[index].c > 0.0f)
					poly_add_term(&plus[channel], &v[channel].t[index], 1.0f);
				else
					poly_add_term(&minus[channel], &v[channel].t[index], -1.0f);
			}
			has_plus |= !poly_is_zero(&plus[channel]);
			has_minus |= !poly_is_zero(&minus[channel]);
			poly_constant(&white[channel], 1.0f);
			/* (R U + the positive part: the buffer holds it clamped, so where it
			can pass 1 before the negative part comes off, all is halved first
			and doubled at the end) */
			if (has_minus && !(channel == 3 && !alpha_live))
			{
				poly_variable(r, VARIABLE_R + channel);
				poly_multiply(sum, r, &u[channel]);
				poly_combine(sum, sum, 1.0f, &plus[channel], 1.0f);
				poly_bounds(sum, &lo, &hi);
				halve |= hi > 1.0f + 1.0e-4f;
			}
		}
		if (zero && unit)
			return 1;
		if (halve)
		{
			for (channel = 0; channel < 4; channel++)
			{
				poly_scale(&u[channel], 0.5f);
				poly_scale(&plus[channel], 0.5f);
				poly_scale(&minus[channel], 0.5f);
			}
		}
		if (!accumulator_x_in_range(u, alpha_live) || !accumulator_x_in_range(plus, alpha_live) ||
			!accumulator_x_in_range(minus, alpha_live))
			return 0;
		if ((!unit || halve) && !accumulator_pass(recipe, u, DC_PVR_BLEND_ZERO, DC_PVR_BLEND_OTHER_COLOR, 0, 0))
			return 0;
		if (has_plus && !accumulator_pass(recipe, plus, DC_PVR_BLEND_ONE, DC_PVR_BLEND_ONE, 0, 0))
			return 0;
		if (has_minus && !(accumulator_pass(recipe, white, DC_PVR_BLEND_INVERSE_OTHER_COLOR, DC_PVR_BLEND_ZERO, 0, 0) &&
			accumulator_pass(recipe, minus, DC_PVR_BLEND_ONE, DC_PVR_BLEND_ONE, 0, 0) &&
			accumulator_pass(recipe, white, DC_PVR_BLEND_INVERSE_OTHER_COLOR, DC_PVR_BLEND_ZERO, 0, 0)))
			return 0;
		/* (doubled: the buffer's color as the source, added to itself) */
		if (halve && !accumulator_pass(recipe, white, DC_PVR_BLEND_OTHER_COLOR, DC_PVR_BLEND_ONE, 0, 0))
			return 0;
		return 1;
	}
}

static int alpha_used_by(const struct framebuffer *fb)
{
	return blend_reads_source_alpha(fb->source, fb->destination) || (compile.input->color_write & 0x08);
}

static void plan_accumulator(struct dc_material_recipe *recipe, const struct framebuffer *fb)
{
	const struct dc_material_input *input = compile.input;
	int count = (int)(input->combiner_count & 0xff), stage, channel, committed = 0, alpha_used = alpha_used_by(fb);
	unsigned char quality = fb->approximate ? DC_MATERIAL_APPROXIMATE_OTHER : DC_MATERIAL_EXACT;
	struct dc_material_pass *pass;
	float alpha;
	/* (an alpha blend whose alpha is 1 replaces the frame: r0 is built in
	the frame itself, as plan_secondary's in_frame) */
	int in_frame = fb->source == DC_PVR_BLEND_SOURCE_ALPHA && fb->destination == DC_PVR_BLEND_INVERSE_SOURCE_ALPHA &&
		!fb->approximate && poly_is_constant(&result_polys[3], &alpha) && fabsf(alpha - 1.0f) < EPSILON;

	if (!(input->flags & DC_MATERIAL_ALLOW_SECONDARY))
	{
		fail("secondary buffer not allowed");
		return;
	}
	if (input->alpha_test)
	{
		fail("alpha test with the secondary buffer");
		return;
	}
	recipe->quality = quality;
	if (count > 8)
		count = 8;
	combiners_evaluate_begin(0x0f);
	for (stage = 0; stage < count && !compile.failure; stage++)
	{
		uint32_t outputs[2] = { input->rgb_outputs[stage], input->alpha_outputs[stage] };
		int writes_r0 = 0, portion, which, alpha_live = r0_alpha_read_after(stage, alpha_used);
		struct poly *p = scratch.accumulator.p;

		combiner_stage(stage);
		if (compile.failure)
			return;
		for (portion = 0; portion < 2; portion++)
		{
			for (which = 0; which < 3; which++)
			{
				unsigned long destination = (outputs[portion] >> (which == 0 ? 4 : which == 1 ? 0 : 8)) & 0x0f;

				if (!writable(destination))
					continue;
				if (destination == REGISTER_R0)
				{
					writes_r0 = 1;
					continue;
				}
				/* (another register: it must not hold r0 once r0 is in the buffer) */
				for (channel = 0; channel < 4; channel++)
				{
					if (committed && poly_reads(&REG(destination)[channel], VARIABLE_R, 4))
					{
						fail("a register other than r0 holds r0");
						return;
					}
				}
			}
		}
		if (!writes_r0)
			continue;
		for (channel = 0; channel < 4; channel++)
			poly_copy(&p[channel], &REG(REGISTER_R0)[channel]);
		if (!committed)
		{
			if (!accumulator_x_in_range(p, alpha_live) ||
				!accumulator_pass(recipe, p, DC_PVR_BLEND_ONE, DC_PVR_BLEND_ZERO, !alpha_live, 1))
			{
				/* (not one pass yet: kept as polynomials) */
				compile.failure = NULL;
				recipe->pass_count = 0;
				recipe->term_count = 0;
				recipe->quality = quality;
				recipe->samples = 0;
				continue;
			}
			committed = 1;
		}
		else if (!accumulator_write(recipe, p, alpha_live))
		{
			fail("a stage's write of r0 has no blending");
			return;
		}
		for (channel = 0; channel < 4; channel++)
		{
			float lo, hi;

			poly_bounds(&p[channel], &lo, &hi);
			if (lo < -1.0e-4f && r0_read_after(stage))
				recipe->quality |= DC_MATERIAL_APPROXIMATE_UNCLAMPED;
			poly_variable(&REG(REGISTER_R0)[channel], VARIABLE_R + channel);
		}
	}
	if (!committed)
	{
		fail("r0 is never one pass");
		return;
	}
	final_combiner();
	if (compile.failure)
		return;
	{
		struct poly *r = &scratch.accumulator.r, *a = &scratch.accumulator.a, *product = &scratch.accumulator.product;
		int weighted = fb->source == DC_PVR_BLEND_ONE && alpha_used;

		/* rgb = r0 * r0.a, alpha r0.a, blended with a source factor of 1:
		the buffer blended by its own alpha */
		poly_variable(a, VARIABLE_R + 3);
		for (channel = 0; channel < 4 && weighted; channel++)
		{
			poly_variable(r, VARIABLE_R + channel);
			if (channel < 3)
			{
				poly_multiply(product, r, a);
				weighted &= poly_equal(product, &compile.output[channel]);
			}
			else
				weighted &= poly_equal(r, &compile.output[3]);
		}
		if (!weighted && !accumulator_write(recipe, compile.output, alpha_used))
		{
			fail("the final combiner has no blending");
			return;
		}
		if (in_frame)
		{
			/* built in the frame: its last pass with the draw's depth write */
			for (stage = 0; stage < recipe->pass_count; stage++)
			{
				recipe->passes[stage].destination_secondary = 0;
				recipe->passes[stage].list = DC_PVR_LIST_TRANSLUCENT;
			}
			recipe->passes[recipe->pass_count - 1].depth = DC_MATERIAL_DEPTH_DRAW;
			recipe->interleave = 1;
			return;
		}
		pass = pass_new(recipe);
		if (!pass)
			return;
		pass->source_secondary = 1;
		pass->list = DC_PVR_LIST_TRANSLUCENT;
		pass->source_blend = weighted ? DC_PVR_BLEND_SOURCE_ALPHA : fb->source;
		pass->destination_blend = fb->destination;
		pass->depth = DC_MATERIAL_DEPTH_DRAW;
		if (fb->source_scale[0] != 1.0f || fb->source_scale[1] != 1.0f || fb->source_scale[2] != 1.0f)
			recipe->quality |= DC_MATERIAL_APPROXIMATE_OTHER;
	}
	for (stage = 0; stage < recipe->pass_count; stage++)
		recipe->passes[stage].list = DC_PVR_LIST_TRANSLUCENT;
	recipe->interleave = 1;
}

/* ---------- compiling */

/* FNV over the bytes a 32-bit word at a time (the rest a byte at a time):
the compiler's cache keys are hashed at every draw, and a byte at a time
was all of dc_material_compile's cost (about 2% of bloodgulch's frame) */
static unsigned long hash_bytes(unsigned long hash, const void *data, unsigned long size)
{
	const unsigned char *bytes = data;
	unsigned long index = 0;

	for (; index + 4 <= size; index += 4)
	{
		uint32_t word;

		memcpy(&word, bytes + index, 4);
		hash = (hash ^ word) * 16777619UL;
		hash ^= hash >> 15;
	}
	for (; index < size; index++)
		hash = (hash ^ bytes[index]) * 16777619UL;
	return hash;
}

/* the configuration without its constants: what the coverage log counts */
static unsigned long structure_hash(const struct dc_material_input *input)
{
	unsigned long hash = 0x811c9dc5UL;

	hash = hash_bytes(hash, input->alpha_inputs, sizeof(input->alpha_inputs));
	hash = hash_bytes(hash, input->alpha_outputs, sizeof(input->alpha_outputs));
	hash = hash_bytes(hash, input->rgb_inputs, sizeof(input->rgb_inputs));
	hash = hash_bytes(hash, input->rgb_outputs, sizeof(input->rgb_outputs));
	hash = hash_bytes(hash, &input->final_combiner_inputs_abcd, sizeof(input->final_combiner_inputs_abcd));
	hash = hash_bytes(hash, &input->final_combiner_inputs_efg, sizeof(input->final_combiner_inputs_efg));
	hash = hash_bytes(hash, &input->combiner_count, sizeof(input->combiner_count));
	hash = hash_bytes(hash, &input->texture_modes, sizeof(input->texture_modes));
	hash = hash_bytes(hash, &input->blend_enable, 4);
	hash = hash_bytes(hash, &input->alpha_test, 1);
	hash = hash_bytes(hash, input->texture_bound, sizeof(input->texture_bound));
	return hash;
}

struct coverage_entry
{
	unsigned long key;
	unsigned long draws;
	uint32_t texture_modes, combiner_count, rgb_inputs0, final_abcd;
	unsigned char family, quality, passes, matched;
	const char *reason;
};

static struct coverage_entry coverage[COVERAGE_ENTRIES];
static unsigned long coverage_overflow;

/* the configuration's coverage entry, its draw counted; its index (-1:
the table is full) */
static int coverage_note(const struct dc_material_input *input, unsigned long key, int family,
	const struct dc_material_recipe *recipe, const char *reason)
{
	int index;

	for (index = 0; index < COVERAGE_ENTRIES; index++)
	{
		struct coverage_entry *entry = &coverage[index];

		if (entry->draws && entry->key != key)
			continue;
		if (!entry->draws)
		{
			entry->key = key;
			entry->texture_modes = input->texture_modes;
			entry->combiner_count = input->combiner_count;
			entry->rgb_inputs0 = input->rgb_inputs[0];
			entry->final_abcd = input->final_combiner_inputs_abcd;
			entry->family = (unsigned char)family;
		}
		entry->draws++;
		entry->matched = recipe != NULL;
		entry->quality = recipe ? recipe->quality : 0;
		entry->passes = recipe ? recipe->pass_count : 0;
		entry->reason = reason;
		return index;
	}
	coverage_overflow++;
	return -1;
}

static const char *const family_names[DC_MATERIAL_FAMILY_COUNT] =
{
	"generic", "screen", "screen min", "meter", "model", "transparent", "environment",
};

void dc_material_coverage_report(void (*print)(const char *format, ...))
{
	int index;

	print("materials: %-11s %-6s %-8s %-8s %-8s %8s  %s", "family", "modes", "count", "rgb0", "final", "draws",
		"recipe");
	for (index = 0; index < COVERAGE_ENTRIES; index++)
	{
		const struct coverage_entry *entry = &coverage[index];

		if (!entry->draws)
			continue;
		if (entry->matched)
		{
			print("materials: %-11s %05lx  %08lx %08lx %08lx %8lu  %u passes%s%s%s%s", family_names[entry->family],
				(unsigned long)entry->texture_modes, (unsigned long)entry->combiner_count,
				(unsigned long)entry->rgb_inputs0, (unsigned long)entry->final_abcd, entry->draws, entry->passes,
				entry->quality ? ", approximate:" : ", exact",
				(entry->quality & DC_MATERIAL_APPROXIMATE_SAMPLED) ? " sampled" : "",
				(entry->quality & DC_MATERIAL_APPROXIMATE_UNCLAMPED) ? " unclamped" : "",
				(entry->quality & DC_MATERIAL_APPROXIMATE_OTHER) ? " other" : "");
		}
		else
		{
			print("materials: %-11s %05lx  %08lx %08lx %08lx %8lu  none: %s", family_names[entry->family],
				(unsigned long)entry->texture_modes, (unsigned long)entry->combiner_count,
				(unsigned long)entry->rgb_inputs0, (unsigned long)entry->final_abcd, entry->draws,
				entry->reason ? entry->reason : "?");
		}
	}
	if (coverage_overflow)
		print("materials: %lu draws of configurations past the log's %d", coverage_overflow, COVERAGE_ENTRIES);
}

void dc_material_coverage_counts(unsigned long *matched, unsigned long *unmatched)
{
	int index;

	*matched = *unmatched = 0;
	for (index = 0; index < COVERAGE_ENTRIES; index++)
	{
		if (!coverage[index].draws)
			continue;
		if (coverage[index].matched)
			(*matched)++;
		else
			(*unmatched)++;
	}
}

/* how good a plan's recipe is: fewer approximations first, then fewer passes */
static int term_sampled(const struct dc_material_term *term)
{
	int factor;

	for (factor = 0; factor < term->factor_count; factor++)
	{
		if (term->factors[factor] < VARIABLE_V0)
			return 1;
	}
	return 0;
}

static int recipe_cost(const struct dc_material_recipe *recipe)
{
	int cost = recipe->pass_count, pass, channel, index;

	/* (the more sampled terms the worse; an alpha sampled the most, for the
	alpha test and the blending read it) */
	for (pass = 0; pass < recipe->pass_count; pass++)
	{
		const struct dc_material_pass *p = &recipe->passes[pass];

		for (channel = 0; channel < 4; channel++)
		{
			for (index = 0; index < p->color.count[channel]; index++)
				cost += term_sampled(&recipe->terms[p->color.first[channel] + index]) * (channel == 3 ? 4 : 1);
			for (index = 0; index < p->offset_color.count[channel]; index++)
				cost += term_sampled(&recipe->terms[p->offset_color.first[channel] + index]);
		}
	}

	if (recipe->quality & DC_MATERIAL_APPROXIMATE_SAMPLED)
		cost += 100;
	if (recipe->quality & DC_MATERIAL_APPROXIMATE_UNCLAMPED)
		cost += 40;
	if (recipe->quality & DC_MATERIAL_APPROXIMATE_OTHER)
		cost += 200;
	return cost;
}

static int quality_allowed(unsigned char quality, unsigned long flags)
{
	if ((quality & DC_MATERIAL_APPROXIMATE_SAMPLED) && !(flags & DC_MATERIAL_ALLOW_SAMPLED))
		return 0;
	if ((quality & DC_MATERIAL_APPROXIMATE_UNCLAMPED) && !(flags & DC_MATERIAL_ALLOW_UNCLAMPED))
		return 0;
	if ((quality & DC_MATERIAL_APPROXIMATE_OTHER) && !(flags & DC_MATERIAL_ALLOW_APPROXIMATE))
		return 0;
	return 1;
}

/* the output's unknown values (what polynomials cannot hold), taken as 0 */
/* the result is clamped to 0-1 only as its last operation (INEXACT_PENDING):
exact drawn in one pass, whose sum the PVR clamps as the NV2A does, not
split over several (result_pending, above) */

static unsigned char unknowns_drop(void)
{
	unsigned char quality = 0;
	int channel;

	result_pending = 0;
	for (channel = 0; channel < 4; channel++)
	{
		struct poly *p = &compile.output[channel];

		if (p->unknown)
		{
			poly_zero(p);
			quality |= DC_MATERIAL_APPROXIMATE_OTHER;
		}
		if (p->inexact & INEXACT_CLAMP)
			quality |= DC_MATERIAL_APPROXIMATE_UNCLAMPED;
		if (p->inexact & INEXACT_PENDING)
			result_pending = 1;
	}
	return quality;
}

/* the derived values a recipe's terms read (and those they read), into the
recipe: from the evaluation its plan was made from */
static int recipe_derived_emit(struct dc_material_recipe *recipe)
{
	unsigned long used = 0;
	int k, index, factor, part;

	for (index = 0; index < recipe->term_count; index++)
	{
		for (factor = 0; factor < recipe->terms[index].factor_count; factor++)
		{
			if (recipe->terms[index].factors[factor] >= VARIABLE_DERIVED)
				used |= 1UL << (recipe->terms[index].factors[factor] - VARIABLE_DERIVED);
		}
	}
	/* (a derived value reads only earlier ones: from the last down) */
	for (k = compile.derived_count - 1; k >= 0; k--)
	{
		const struct derived_definition *d = &compile.derived[k];

		if (!(used & (1UL << k)))
			continue;
		for (part = 0; part < 3; part++)
		{
			for (index = 0; index < d->count[part]; index++)
			{
				const struct term *t = &compile.derived_terms[d->first[part] + index];

				for (factor = 0; factor < t->n; factor++)
				{
					if (t->f[factor] >= VARIABLE_DERIVED)
						used |= 1UL << (t->f[factor] - VARIABLE_DERIVED);
				}
			}
		}
	}
	recipe->derived_count = 0;
	for (k = 0; k < compile.derived_count; k++)
	{
		const struct derived_definition *d = &compile.derived[k];
		struct dc_material_derived *out = &recipe->derived[k];

		memset(out, 0, sizeof(*out));
		if (!(used & (1UL << k)))
			continue;
		out->operation = d->operation;
		out->lo = d->lo;
		out->hi = d->hi;
		for (part = 0; part < 3; part++)
		{
			out->first[part] = recipe->term_count;
			for (index = 0; index < d->count[part]; index++)
			{
				if (!recipe_term(recipe, &compile.derived_terms[d->first[part] + index], 1.0f, 0))
					return 0;
			}
			out->count[part] = d->count[part];
		}
		recipe->derived_count = (unsigned char)(k + 1);
	}
	return !compile.failure;
}

/* (for the host's checks: the plans tried, and what each came to) */
static unsigned plan_mask = ~0u;
static const char *plan_notes[5];

typedef void (*plan_function)(struct dc_material_recipe *, const struct framebuffer *);

/* the combiners evaluated for plans 1-3, with the stages in native drawn
per pixel (the others sampled at the vertices) */
static int evaluate_for(const struct framebuffer *fb, unsigned char native, unsigned char *base_quality,
	const char **reason)
{
	const struct dc_material_input *input = compile.input;
	int channel;

	compile.failure = NULL;
	combiners_evaluate(native);
	if (compile.failure)
	{
		*reason = compile.failure;
		return 0;
	}
	for (channel = 0; channel < 4; channel++)
	{
		if (compile.output[channel].unknown && !(input->flags & DC_MATERIAL_ALLOW_APPROXIMATE))
		{
			*reason = "a mux on a texel";
			return 0;
		}
	}
	/* the result's alpha, where nothing reads it (the blending, the alpha
	test, a write of the frame's alpha): none */
	if (!input->alpha_test && !blend_reads_source_alpha(fb->source, fb->destination) && !(input->color_write & 0x08))
		poly_zero(&compile.output[3]);
	*base_quality = unknowns_drop();
	if (fb->approximate)
		*base_quality |= DC_MATERIAL_APPROXIMATE_OTHER;
	memcpy(result_polys, compile.output, sizeof(result_polys));
	return 1;
}

static struct
{
	struct dc_material_recipe best;
	int have_best;
} choice;

/* a plan tried: its recipe kept if it is the best so far; whether it made
one the flags allow */
static int plan_try(int index, plan_function plan, const struct framebuffer *fb, unsigned char base_quality,
	int family, const char **reason)
{
	plan_notes[index] = "not tried";
	if (!(plan_mask & (1u << index)))
		return 0;
	memset(&building, 0, offsetof(struct dc_material_recipe, terms));
	building.family = (unsigned char)family;
	building.quality = base_quality;
	/* (a sum of passes clamps where the NV2A clamps only the whole; plan 3
	notes it itself: built in the frame, terms that are all positive clamp
	as the whole) */
	if (plan != plan_single && plan != plan_secondary && result_pending)
		building.quality |= DC_MATERIAL_APPROXIMATE_UNCLAMPED;
	compile.failure = NULL;
	plan(&building, fb);
	if (!compile.failure)
		recipe_derived_emit(&building);
	plan_notes[index] = compile.failure ? compile.failure : "made";
	if (compile.failure)
	{
		if (!*reason)
			*reason = compile.failure;
		return 0;
	}
	if (!quality_allowed(building.quality, compile.input->flags))
	{
		plan_notes[index] = "approximation not allowed";
		*reason = "approximation not allowed";
		return 0;
	}
	if (!choice.have_best || recipe_cost(&building) < recipe_cost(&choice.best))
	{
		memcpy(&choice.best, &building, offsetof(struct dc_material_recipe, terms) +
			building.term_count * sizeof(building.terms[0]));
		choice.have_best = 1;
	}
	return 1;
}

static int compile_recipe(const struct dc_material_input *input, struct dc_material_recipe *out, const char **reason)
{
	static const plan_function plans[] = { plan_single, plan_additive, plan_secondary, plan_accumulator };
	struct framebuffer fb;
	unsigned char base_quality, candidates[2] = { 0xff, 0xff };
	int plan, channel, stage, family = family_of(input);

	compile.input = input;
	compile.failure = NULL;
	choice.have_best = 0;
	*reason = NULL;
	if ((input->color_write & 0x07) != 0x07)
	{
		*reason = "color writes masked";
		return 0;
	}
	for (channel = 0; channel < 4; channel++)
	{
		if (input->alpha_kill[channel])
		{
			*reason = "alpha kill";
			return 0;
		}
	}
	framebuffer_make(input, &fb);

	/* every stage per pixel: plans 1-4 */
	if (evaluate_for(&fb, 0x0f, &base_quality, reason))
	{
		groups_make(result_polys);
		candidates[0] = (unsigned char)primary_stage_choose();
		for (plan = 0; plan < (int)(sizeof(plans) / sizeof(plans[0])); plan++)
		{
			/* (plan 4 evaluates again, stage by stage: plans 1-3 are made from
			this evaluation first) */
			if (plan == 3 && choice.have_best && choice.best.quality == DC_MATERIAL_EXACT)
				break;
			plan_try(plan, plans[plan], &fb, base_quality, family, reason);
		}
	}
	/* one stage per pixel, the others sampled at the vertices (as the
	emulation takes them): plan 1, with what the vertex alone gives as
	derived values */
	if ((!choice.have_best || choice.best.quality != DC_MATERIAL_EXACT) && (input->flags & DC_MATERIAL_ALLOW_SAMPLED))
	{
		/* the most detailed texture per pixel, when the sizes are known: its
		resolution is what shows (a widget's art), the others are masks and
		glows the vertices carry well enough */
		int detailed = -1, order[4], order_count = 0, i, j, made;

		/* each 2D stage with a known size, the most detailed first (on a tie,
		the later stage: a widget's art is its last map), until one draws */
		for (stage = 3; stage >= 0; stage--)
		{
			unsigned long mode = (input->texture_modes >> (5 * stage)) & 0x1f;

			if ((mode == 0x01 || mode == 0x02) && input->texture_bound[stage] && input->texture_detail[stage])
				order[order_count++] = stage;
		}
		/* (the stage named, alone: the device's own; a recipe of plans 1-3
		that samples, drawing the stage primary_stage_choose takes, gives way
		to it) */
		if (input->pixel_stage)
		{
			stage = input->pixel_stage - 1;
			order_count = 0;
			if (input->texture_bound[stage])
				order[order_count++] = stage;
			if (choice.have_best && (choice.best.quality & DC_MATERIAL_APPROXIMATE_SAMPLED))
				choice.have_best = 0;
		}
		for (i = 1; i < order_count; i++)
		{
			for (j = i; j > 0 && input->texture_detail[order[j]] > input->texture_detail[order[j - 1]]; j--)
			{
				int swap = order[j];

				order[j] = order[j - 1];
				order[j - 1] = swap;
			}
		}
		if (order_count)
			detailed = order[0];
		/* (the first that compiles: beside an approximation of another plan's,
		which is kept only if it is better) */
		for (i = 0, made = 0; i < order_count && !made; i++)
		{
			if (evaluate_for(&fb, (unsigned char)(1 << order[i]), &base_quality, reason))
				made = plan_try(4, plan_single, &fb, base_quality, family, reason);
		}
		for (stage = 0; detailed < 0 && stage < 4; stage++)
		{
			unsigned long mode = (input->texture_modes >> (5 * stage)) & 0x1f;

			if ((mode == 0x01 || mode == 0x02) && input->texture_bound[stage])
			{
				candidates[1] = (unsigned char)stage;
				break;
			}
		}
		for (plan = 0; plan < 2 && detailed < 0; plan++)
		{
			if (candidates[plan] > 3 || (plan == 1 && candidates[1] == candidates[0]))
				continue;
			if (evaluate_for(&fb, (unsigned char)(1 << candidates[plan]), &base_quality, reason))
				plan_try(4, plan_single, &fb, base_quality, family, reason);
		}
	}
	if (!choice.have_best)
		return 0;
	memcpy(out, &choice.best, offsetof(struct dc_material_recipe, terms) +
		choice.best.term_count * sizeof(choice.best.terms[0]));
	*reason = NULL;
	return 1;
}

/* the compiled recipes, packed (their passes, derived values and terms as
many as they have) in an arena, the oldest overwritten; a recipe is
unpacked into one struct for the caller */
struct cache_entry
{
	unsigned long key;
	unsigned long used;
	unsigned short offset, size;
	unsigned char valid, matched;
	/* its configuration's coverage entry (-1: none), found when compiled */
	short coverage;
	const char *reason;
};

static struct cache_entry cache[CACHE_ENTRIES];
static unsigned long cache_clock, cache_next;
static union
{
	float align;
	unsigned char bytes[CACHE_ARENA];
} cache_arena;
static struct dc_material_recipe current;
static unsigned long current_key;
static int current_valid;
/* the entry the last call found (a draw of the same material as the last
skips the search) */
static struct cache_entry *last_entry;

static unsigned long recipe_packed_size(const struct dc_material_recipe *recipe)
{
	unsigned long size = offsetof(struct dc_material_recipe, passes) + recipe->pass_count * sizeof(recipe->passes[0]) +
		recipe->derived_count * sizeof(recipe->derived[0]) + recipe->term_count * sizeof(recipe->terms[0]);

	return (size + 3) & ~3UL;
}

static void recipe_pack(const struct dc_material_recipe *recipe, unsigned char *out)
{
	unsigned long size;

	size = offsetof(struct dc_material_recipe, passes);
	memcpy(out, recipe, size);
	out += size;
	size = recipe->pass_count * sizeof(recipe->passes[0]);
	memcpy(out, recipe->passes, size);
	out += size;
	size = recipe->derived_count * sizeof(recipe->derived[0]);
	memcpy(out, recipe->derived, size);
	out += size;
	memcpy(out, recipe->terms, recipe->term_count * sizeof(recipe->terms[0]));
}

static void recipe_unpack(const unsigned char *in, struct dc_material_recipe *recipe)
{
	unsigned long size;

	size = offsetof(struct dc_material_recipe, passes);
	memcpy(recipe, in, size);
	in += size;
	size = recipe->pass_count * sizeof(recipe->passes[0]);
	memcpy(recipe->passes, in, size);
	in += size;
	size = recipe->derived_count * sizeof(recipe->derived[0]);
	memcpy(recipe->derived, in, size);
	in += size;
	memcpy(recipe->terms, in, recipe->term_count * sizeof(recipe->terms[0]));
}

const struct dc_material_recipe *dc_material_compile(const struct dc_material_input *input)
{
	unsigned long key = hash_bytes(0x811c9dc5UL, input, sizeof(*input));
	struct cache_entry *entry = NULL, *oldest = &cache[0];
	int index;

	cache_clock++;
	/* port: the same material as the last draw's: its entry, its recipe
	still unpacked. (Per draw, the coverage report's own hash and search
	were most of this function: they are made once, when a configuration
	is compiled, and a draw only counts) */
	if (last_entry && last_entry->valid && last_entry->key == key)
	{
		last_entry->used = cache_clock;
		if (last_entry->coverage >= 0)
			coverage[last_entry->coverage].draws++;
		if (last_entry->matched && (!current_valid || current_key != key))
			recipe_unpack(cache_arena.bytes + last_entry->offset, &current);
		current_key = key;
		current_valid = last_entry->matched;
		return last_entry->matched ? &current : NULL;
	}
	for (index = 0; index < CACHE_ENTRIES; index++)
	{
		if (cache[index].valid && cache[index].key == key)
		{
			entry = &cache[index];
			break;
		}
		if (!cache[index].valid || (oldest->valid && cache[index].used < oldest->used))
			oldest = &cache[index];
	}
	if (entry)
	{
		if (entry->coverage >= 0)
			coverage[entry->coverage].draws++;
		if (entry->matched && (!current_valid || current_key != key))
			recipe_unpack(cache_arena.bytes + entry->offset, &current);
	}
	else
	{
		/* compiled, and packed into the arena (the entries it overwrites gone) */
		entry = oldest;
		entry->key = key;
		entry->valid = 1;
		entry->size = 0;
		entry->matched = (unsigned char)compile_recipe(input, &current, &entry->reason);
		entry->coverage = (short)coverage_note(input, structure_hash(input), family_of(input),
			entry->matched ? &current : NULL, entry->reason);
		if (entry->matched)
		{
			unsigned long size = recipe_packed_size(&current);

			if (cache_next + size > CACHE_ARENA)
				cache_next = 0;
			for (index = 0; index < CACHE_ENTRIES; index++)
			{
				struct cache_entry *other = &cache[index];

				if (other != entry && other->valid && other->size && other->offset < cache_next + size &&
					cache_next < (unsigned long)other->offset + other->size)
					other->valid = 0;
			}
			entry->offset = (unsigned short)cache_next;
			entry->size = (unsigned short)size;
			recipe_pack(&current, cache_arena.bytes + cache_next);
			cache_next += size;
		}
	}
	entry->used = cache_clock;
	current_key = key;
	current_valid = entry->matched;
	last_entry = entry;
	return entry->matched ? &current : NULL;
}

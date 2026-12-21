/*
DC_MATERIAL_PASSES.C

A material recipe drawn (dc_materials.h): each pass's PVR state, and its
vertex colors from the vertex's values (v0, v1, the sampled stages'
texels, the derived values). The recipes are the material compiler's
(dc_materials.c), compiled offline for each map's transparent shaders and
packed in its MATL section (convert_map/materials.py); this is what of the
compiler the console keeps. The host's compiler (materials_host.c) includes
it too.
*/

#include "dc_materials.h"

#include <stddef.h>
#include <string.h>

/* a recipe as a MATL section packs it (the compiler's recipe_pack: the head
up to passes, then the passes, derived values and terms, unpadded) */
void dc_material_recipe_unpack(const void *packed, struct dc_material_recipe *recipe)
{
	const unsigned char *in = (const unsigned char *)packed;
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

/* the size of a packed recipe (4-byte aligned), from its head */
unsigned long dc_material_recipe_packed_size(const void *packed)
{
	struct dc_material_recipe head;

	memcpy(&head, packed, offsetof(struct dc_material_recipe, passes));
	return (offsetof(struct dc_material_recipe, passes) + head.pass_count * sizeof(head.passes[0]) +
		head.derived_count * sizeof(head.derived[0]) + head.term_count * sizeof(head.terms[0]) + 3) & ~3UL;
}

/* ---------- drawing a recipe */

void dc_material_pass_state(const struct dc_material_recipe *recipe, int pass_index, const struct dc_pvr_state *draw,
	struct dc_pvr_state *out)
{
	const struct dc_material_pass *pass = &recipe->passes[pass_index];

	*out = *draw;
	out->list = pass->list;
	out->source_blend = pass->source_blend;
	out->destination_blend = pass->destination_blend;
	out->source_secondary = pass->source_secondary;
	out->destination_secondary = pass->destination_secondary;
	out->offset_color = pass->offset;
	out->texture_alpha = pass->texture_alpha;
	if (pass->stage < 0)
		memset(&out->texture, 0, sizeof(out->texture));
	switch (pass->depth)
	{
	case DC_MATERIAL_DEPTH_DRAW_NO_WRITE:
		out->depth_write = 0;
		break;
	case DC_MATERIAL_DEPTH_SAME_SURFACE:
		out->depth_write = 0;
		if (draw->depth_compare != DC_PVR_DEPTH_ALWAYS)
			out->depth_compare = DC_PVR_DEPTH_GREATER_EQUAL;
		break;
	default:
		break;
	}
}

/* the sum of count terms from term, each its coefficient times its factors
in order */
static float terms_sum(const struct dc_material_term *term, int count, const float *values)
{
	float sum = 0.0f;
	int index, factor;

	for (index = 0; index < count; index++, term++)
	{
		float product = term->coefficient;

		for (factor = 0; factor < term->factor_count; factor++)
			product *= values[term->factors[factor]];
		sum += product;
	}
	return sum;
}

/* derived value k, from its terms (terms[d->first[part]] on) and the values
before it */
static float derived_value(const struct dc_material_term *terms, const struct dc_material_derived *d,
	const float *values)
{
	float sums[3];
	int part;

	for (part = 0; part < 3; part++)
		sums[part] = terms_sum(&terms[d->first[part]], d->count[part], values);
	switch (d->operation)
	{
	case DC_MATERIAL_DERIVED_SELECT_MSB:
		return sums[0] >= 0.5f ? sums[1] : sums[2];
	case DC_MATERIAL_DERIVED_SELECT_LSB:
		return (((int)(sums[0] * 255.0f + 0.5f)) & 1) ? sums[1] : sums[2];
	default:
		return sums[0] < d->lo ? d->lo : sums[0] > d->hi ? d->hi : sums[0];
	}
}

static float clamp01(float x)
{
	return x < 0.0f ? 0.0f : x > 1.0f ? 1.0f : x;
}

/* (the NV2A saturates the vertex colors) */
static void vertex_colors_store(const float *v0, const float *v1, float *values)
{
	int index;

	for (index = 0; index < 4; index++)
	{
		values[DC_MATERIAL_FACTOR_V0 + index] = clamp01(v0[index]);
		values[DC_MATERIAL_FACTOR_V1 + index] = v1 ? clamp01(v1[index]) : 0.0f;
	}
}

void dc_material_vertex_values(const struct dc_material_recipe *recipe, const float *v0, const float *v1,
	const float (*samples)[4], float *values)
{
	int index, k;

	for (index = 0; index < 16; index++)
		values[index] = (recipe->samples & (1 << (index / 4))) ? samples[index / 4][index & 3] : 0.0f;
	vertex_colors_store(v0, v1, values);
	for (k = 0; k < recipe->derived_count; k++)
		values[DC_MATERIAL_FACTOR_DERIVED + k] = derived_value(recipe->terms, &recipe->derived[k], values);
}

/* a color's sums, unclamped */
static void color_sums(const struct dc_material_term *terms, const struct dc_material_color *color,
	const float *values, float *out)
{
	int channel;

	for (channel = 0; channel < 4; channel++)
		out[channel] = terms_sum(&terms[color->first[channel]], color->count[channel], values);
}

static void color_clamped(const struct dc_material_term *terms, const struct dc_material_color *color,
	const float *values, float *out)
{
	int channel;

	color_sums(terms, color, values, out);
	for (channel = 0; channel < 4; channel++)
		out[channel] = clamp01(out[channel]);
}

void dc_material_color_from_values(const struct dc_material_recipe *recipe, const struct dc_material_color *color,
	const float *values, float *out)
{
	color_clamped(recipe->terms, color, values, out);
}

static uint32_t argb_make(const float *color)
{
	return ((uint32_t)(color[3] * 255.0f + 0.5f) << 24) | ((uint32_t)(color[0] * 255.0f + 0.5f) << 16) |
		((uint32_t)(color[1] * 255.0f + 0.5f) << 8) | (uint32_t)(color[2] * 255.0f + 0.5f);
}

/* a pass's colour and offset colour from its colour's and offset colour's
sums (offset read only for a secant pass or one with an offset) */
static void pass_colors_from_sums(const struct dc_material_pass *pass, float *base, float *offset, uint32_t *argb,
	uint32_t *offset_argb)
{
	int channel;

	if (pass->secant)
	{
		/* (an offset below 0 the PVR cannot add: the line through its values
		at 0 and 1, the texel's 0 then black; else the color and offset as
		they are, the PVR clamping their sum as the NV2A does) */
		for (channel = 0; channel < 3; channel++)
		{
			if (offset[channel] < 0.0f)
			{
				base[channel] = clamp01(base[channel] + offset[channel]);
				offset[channel] = 0.0f;
			}
			else
			{
				base[channel] = clamp01(base[channel]);
				offset[channel] = clamp01(offset[channel]);
			}
		}
		base[3] = clamp01(base[3]);
		offset[3] = 0.0f;
		*argb = argb_make(base);
		*offset_argb = argb_make(offset);
		return;
	}
	for (channel = 0; channel < 4; channel++)
		base[channel] = clamp01(base[channel]);
	*argb = argb_make(base);
	if (pass->offset)
	{
		for (channel = 0; channel < 3; channel++)
			offset[channel] = clamp01(offset[channel]);
		offset[3] = 0.0f;
		*offset_argb = argb_make(offset);
	}
	else
	{
		*offset_argb = 0;
	}
}

static void pass_colors(const struct dc_material_term *terms, const struct dc_material_pass *pass, const float *values,
	uint32_t *argb, uint32_t *offset_argb)
{
	float base[4], offset[4];

	color_sums(terms, &pass->color, values, base);
	if (pass->secant || pass->offset)
		color_sums(terms, &pass->offset_color, values, offset);
	pass_colors_from_sums(pass, base, offset, argb, offset_argb);
}

void dc_material_pass_colors(const struct dc_material_recipe *recipe, int pass_index, const float *values,
	uint32_t *argb, uint32_t *offset_argb)
{
	pass_colors(recipe->terms, &recipe->passes[pass_index], values, argb, offset_argb);
}

/* ---------- a recipe made ready for a draw

What of a recipe's sums is the same at every vertex of a draw is worked out
once: the sampled stages (the draw's means), and v0's and v1's channels the
caller says are fixed. A term's leading fixed factors are multiplied into
its coefficient (in their order: the same products), a term with a fixed 0
among them is left out (it adds 0), a sum of fixed terms is made once (in
its order: the same sum), and a derived value of fixed sums once. So each
vertex sums only what varies, and its colours are bit for bit
dc_material_vertex_values' and dc_material_pass_colors'. A vertex whose
varying inputs are the last vertex's takes its colours */

/* a term's factors after its leading fixed ones folded into product; FALSE:
it multiplies to 0 (and adds nothing) */
static int term_fold(const struct dc_material_term *term, const float *values, uint64_t fixed,
	struct dc_material_term *out)
{
	float product = term->coefficient;
	int factor = 0, kept = 0;

	while (factor < term->factor_count && (fixed >> term->factors[factor] & 1))
	{
		product *= values[term->factors[factor]];
		factor++;
	}
	if (product == 0.0f)
		return 0;
	out->coefficient = product;
	for (; factor < term->factor_count; factor++)
		out->factors[kept++] = term->factors[factor];
	out->factor_count = (unsigned char)kept;
	return 1;
}

/* count terms from source into the ready recipe's, folded: their first and
count there. Fixed: every factor was (the sum made once, one term) */
static void terms_fold(struct dc_material_ready *ready, const struct dc_material_term *source, int count,
	uint64_t fixed, unsigned short *first, unsigned char *made, int *all_fixed)
{
	int index, constant = 1;

	*first = ready->term_count;
	for (index = 0; index < count; index++)
	{
		struct dc_material_term *out = &ready->terms[ready->term_count];

		if (ready->term_count == DC_MATERIAL_READY_TERMS)
		{
			/* (more than it holds: the recipe is summed as it is) */
			ready->whole = 1;
			break;
		}
		if (!term_fold(&source[index], ready->values, fixed, out))
			continue;
		if (out->factor_count)
			constant = 0;
		ready->term_count++;
	}
	*made = (unsigned char)(ready->term_count - *first);
	if (constant && *made > 1)
	{
		/* (the sum in order: as terms_sum makes it at a vertex) */
		float sum = terms_sum(&ready->terms[*first], *made, ready->values);

		ready->term_count = *first;
		ready->terms[ready->term_count].coefficient = sum;
		ready->terms[ready->term_count].factor_count = 0;
		ready->term_count++;
		*made = 1;
	}
	*all_fixed = constant;
}

static void color_fold(struct dc_material_ready *ready, const struct dc_material_recipe *recipe,
	const struct dc_material_color *color, uint64_t fixed, struct dc_material_color *out, int *all_fixed)
{
	int channel, constant;

	*all_fixed = 1;
	for (channel = 0; channel < 4; channel++)
	{
		terms_fold(ready, &recipe->terms[color->first[channel]], color->count[channel], fixed,
			&out->first[channel], &out->count[channel], &constant);
		*all_fixed = *all_fixed && constant;
	}
}

void dc_material_ready_make(struct dc_material_ready *ready, const struct dc_material_recipe *recipe,
	const float (*samples)[4], const float *v0, const float *v1, unsigned varying)
{
	/* (bits by factor: the samples, then v0's and v1's fixed channels, then
	the fixed derived values) */
	uint64_t fixed = 0xffffULL;
	int index, k, pass, constant, part;

	ready->recipe = recipe;
	ready->term_count = 0;
	ready->last_valid = 0;
	ready->whole = 0;
	ready->varying = varying;
	for (index = 0; index < 16; index++)
		ready->values[index] = (recipe->samples & (1 << (index / 4))) ? samples[index / 4][index & 3] : 0.0f;
	vertex_colors_store(v0, v1, ready->values);
	ready->varying_count = 0;
	for (index = 0; index < 8; index++)
	{
		if (!(varying >> index & 1))
			fixed |= 1ULL << (DC_MATERIAL_FACTOR_V0 + index);
		else
			ready->varying_list[ready->varying_count++] = (unsigned char)index;
	}
	for (k = 0; k < recipe->derived_count; k++)
	{
		struct dc_material_derived *d = &ready->derived[k];
		unsigned short mark = ready->term_count;

		*d = recipe->derived[k];
		constant = 1;
		for (part = 0; part < 3; part++)
		{
			int part_fixed;

			terms_fold(ready, &recipe->terms[recipe->derived[k].first[part]], recipe->derived[k].count[part], fixed,
				&d->first[part], &d->count[part], &part_fixed);
			constant = constant && part_fixed;
		}
		ready->derived_fixed[k] = (unsigned char)constant;
		if (constant)
		{
			/* (fixed: its value now, as at a vertex; its terms not kept) */
			ready->values[DC_MATERIAL_FACTOR_DERIVED + k] = derived_value(ready->terms, d, ready->values);
			ready->term_count = mark;
			fixed |= 1ULL << (DC_MATERIAL_FACTOR_DERIVED + k);
		}
	}
	for (pass = 0; pass < recipe->pass_count; pass++)
	{
		int color_fixed, offset_fixed;

		ready->passes[pass] = recipe->passes[pass];
		color_fold(ready, recipe, &recipe->passes[pass].color, fixed, &ready->passes[pass].color, &color_fixed);
		color_fold(ready, recipe, &recipe->passes[pass].offset_color, fixed, &ready->passes[pass].offset_color,
			&offset_fixed);
		ready->pass_fixed[pass] = (unsigned char)(color_fixed && offset_fixed);
		if (ready->pass_fixed[pass])
			pass_colors(ready->terms, &ready->passes[pass], ready->values, &ready->argb[pass][0], &ready->argb[pass][1]);
	}
}

void dc_material_ready_vertex(struct dc_material_ready *ready, const float *v0, const float *v1, uint32_t *colors,
	unsigned long pass_stride, unsigned long offset_stride)
{
	const struct dc_material_recipe *recipe = ready->recipe;
	float inputs[8];
	int index, k, pass, same;

	if (ready->whole)
	{
		for (index = 0; index < 4; index++)
		{
			inputs[index] = clamp01(v0[index]);
			inputs[4 + index] = v1 ? clamp01(v1[index]) : 0.0f;
		}
		/* (summed as dc_material_vertex_values and dc_material_pass_colors do) */
		memcpy(&ready->values[DC_MATERIAL_FACTOR_V0], inputs, sizeof(inputs));
		for (k = 0; k < recipe->derived_count; k++)
			ready->values[DC_MATERIAL_FACTOR_DERIVED + k] = derived_value(recipe->terms, &recipe->derived[k], ready->values);
		for (pass = 0; pass < recipe->pass_count; pass++)
			pass_colors(recipe->terms, &recipe->passes[pass], ready->values, &colors[pass * pass_stride],
				&colors[pass * pass_stride + offset_stride]);
		return;
	}
	/* (the varying channels alone: the fixed ones are in values already) */
	same = ready->last_valid;
	for (k = 0; k < ready->varying_count; k++)
	{
		float input;

		index = ready->varying_list[k];
		input = index < 4 ? clamp01(v0[index]) : v1 ? clamp01(v1[index - 4]) : 0.0f;
		if (input != ready->last[index])
			same = 0;
		ready->last[index] = input;
		ready->values[DC_MATERIAL_FACTOR_V0 + index] = input;
	}
	if (!same)
	{
		for (k = 0; k < recipe->derived_count; k++)
		{
			if (!ready->derived_fixed[k])
				ready->values[DC_MATERIAL_FACTOR_DERIVED + k] = derived_value(ready->terms, &ready->derived[k],
					ready->values);
		}
		for (pass = 0; pass < recipe->pass_count; pass++)
		{
			if (!ready->pass_fixed[pass])
				pass_colors(ready->terms, &ready->passes[pass], ready->values, &ready->argb[pass][0], &ready->argb[pass][1]);
		}
		ready->last_valid = 1;
	}
	for (pass = 0; pass < recipe->pass_count; pass++)
	{
		colors[pass * pass_stride] = ready->argb[pass][0];
		colors[pass * pass_stride + offset_stride] = ready->argb[pass][1];
	}
}

void dc_material_vertex_colors(const struct dc_material_recipe *recipe, int pass_index, const float *v0, const float *v1,
	const float (*samples)[4], uint32_t *argb, uint32_t *offset_argb)
{
	float values[DC_MATERIAL_FACTOR_COUNT];

	dc_material_vertex_values(recipe, v0, v1, samples, values);
	dc_material_pass_colors(recipe, pass_index, values, argb, offset_argb);
}

/* ---------- a draw's vertices at once

dc_material_ready_vertex's sums made for a batch of vertices at a time:
each term's products over the batch, then added to its sum, so a recipe's
terms are walked once a batch and each loop over the vertices is a few
instructions. A recipe walked a vertex at a time ran through more code than
the SH-4's 8 KB instruction cache holds: the console's transparent path
missed it 63-78 times a vertex (2026-10-23, the stall breakdown) */
enum
{
	READY_BATCH = 32,
};

/* count vertices' sums of term_count terms: each factor a column of the
batch's (columns[factor]: what varies) or one value (values[factor]) */
static void terms_sum_batch(const struct dc_material_term *term, int term_count, const float *const *columns,
	const float *values, unsigned long count, float *sum)
{
	float product[READY_BATCH];
	unsigned long vertex;
	int index, factor;

	for (vertex = 0; vertex < count; vertex++)
		sum[vertex] = 0.0f;
	for (index = 0; index < term_count; index++, term++)
	{
		for (vertex = 0; vertex < count; vertex++)
			product[vertex] = term->coefficient;
		for (factor = 0; factor < term->factor_count; factor++)
		{
			const float *column = columns[term->factors[factor]];

			if (column)
			{
				for (vertex = 0; vertex < count; vertex++)
					product[vertex] *= column[vertex];
			}
			else
			{
				float value = values[term->factors[factor]];

				for (vertex = 0; vertex < count; vertex++)
					product[vertex] *= value;
			}
		}
		for (vertex = 0; vertex < count; vertex++)
			sum[vertex] += product[vertex];
	}
}

static void color_sums_batch(const struct dc_material_term *terms, const struct dc_material_color *color,
	const float *const *columns, const float *values, unsigned long count, float (*out)[READY_BATCH])
{
	int channel;

	for (channel = 0; channel < 4; channel++)
		terms_sum_batch(&terms[color->first[channel]], color->count[channel], columns, values, count, out[channel]);
}

void dc_material_ready_vertices(struct dc_material_ready *ready, const float *const *inputs, unsigned long count,
	uint32_t *colors, unsigned long pass_stride, unsigned long offset_stride)
{
	const struct dc_material_recipe *recipe = ready->recipe;
	const float *columns[DC_MATERIAL_FACTOR_COUNT];
	float channels[8][READY_BATCH], derived[DC_MATERIAL_MAXIMUM_DERIVED][READY_BATCH];
	float sums[3][READY_BATCH], base[4][READY_BATCH], offset[4][READY_BATCH];
	unsigned long first, batch, vertex;
	int k, pass, part, channel;

	if (ready->whole)
	{
		/* (more terms than the ready recipe holds: a vertex at a time) */
		for (vertex = 0; vertex < count; vertex++)
		{
			float v[8];

			memcpy(v, &ready->values[DC_MATERIAL_FACTOR_V0], sizeof(v));
			for (k = 0; k < ready->varying_count; k++)
				v[ready->varying_list[k]] = inputs[k][vertex];
			dc_material_ready_vertex(ready, v, v + 4, colors + vertex, pass_stride, offset_stride);
		}
		return;
	}
	for (pass = 0; pass < recipe->pass_count; pass++)
	{
		if (!ready->pass_fixed[pass])
			continue;
		for (vertex = 0; vertex < count; vertex++)
		{
			colors[pass * pass_stride + vertex] = ready->argb[pass][0];
			colors[pass * pass_stride + offset_stride + vertex] = ready->argb[pass][1];
		}
	}
	memset(columns, 0, sizeof(columns));
	for (k = 0; k < recipe->derived_count; k++)
	{
		if (!ready->derived_fixed[k])
			columns[DC_MATERIAL_FACTOR_DERIVED + k] = derived[k];
	}
	for (k = 0; k < ready->varying_count; k++)
		columns[DC_MATERIAL_FACTOR_V0 + ready->varying_list[k]] = channels[k];
	for (first = 0; first < count; first += batch)
	{
		batch = count - first < READY_BATCH ? count - first : READY_BATCH;
		/* (the NV2A saturates the vertex colors) */
		for (k = 0; k < ready->varying_count; k++)
		{
			const float *input = inputs[k] + first;

			for (vertex = 0; vertex < batch; vertex++)
				channels[k][vertex] = clamp01(input[vertex]);
		}
		for (k = 0; k < recipe->derived_count; k++)
		{
			const struct dc_material_derived *d = &ready->derived[k];

			if (ready->derived_fixed[k])
				continue;
			for (part = 0; part < 3; part++)
				terms_sum_batch(&ready->terms[d->first[part]], d->count[part], columns, ready->values, batch, sums[part]);
			for (vertex = 0; vertex < batch; vertex++)
			{
				switch (d->operation)
				{
				case DC_MATERIAL_DERIVED_SELECT_MSB:
					derived[k][vertex] = sums[0][vertex] >= 0.5f ? sums[1][vertex] : sums[2][vertex];
					break;
				case DC_MATERIAL_DERIVED_SELECT_LSB:
					derived[k][vertex] = (((int)(sums[0][vertex] * 255.0f + 0.5f)) & 1) ? sums[1][vertex] :
						sums[2][vertex];
					break;
				default:
					derived[k][vertex] = sums[0][vertex] < d->lo ? d->lo : sums[0][vertex] > d->hi ? d->hi :
						sums[0][vertex];
					break;
				}
			}
		}
		for (pass = 0; pass < recipe->pass_count; pass++)
		{
			const struct dc_material_pass *material_pass = &ready->passes[pass];
			uint32_t *argb = colors + pass * pass_stride + first;

			if (ready->pass_fixed[pass])
				continue;
			color_sums_batch(ready->terms, &material_pass->color, columns, ready->values, batch, base);
			if (material_pass->secant || material_pass->offset)
				color_sums_batch(ready->terms, &material_pass->offset_color, columns, ready->values, batch, offset);
			for (vertex = 0; vertex < batch; vertex++)
			{
				float color[4], offset_color[4];

				for (channel = 0; channel < 4; channel++)
					color[channel] = base[channel][vertex];
				if (material_pass->secant || material_pass->offset)
				{
					for (channel = 0; channel < 4; channel++)
						offset_color[channel] = offset[channel][vertex];
				}
				pass_colors_from_sums(material_pass, color, offset_color, &argb[vertex], &argb[offset_stride + vertex]);
			}
		}
	}
	/* (the next dc_material_ready_vertex makes its colours anew) */
	ready->last_valid = 0;
}

/* ---------- a draw's vertices by the ready recipe's shape (phase N4)

The transparent path's ready recipes are short: at 4 views at the spawn
63% of their vertices' passes are all fixed and the rest's channels one or
two terms of one varying channel (2026-10-28, the census). Batched, each
term was three loops over a meshlet of some 15 vertices: 256 cycles a
vertex in Flycast. Here the channels the colours read are clamped once a
vertex and each pass's eight channels are two products added, as the
batch sums them: a term's coefficient times its factors in order, the
terms added from 0 in order (a missing one a product of 0, which adds
nothing: the sign of a zero, all it could change, the clamp makes
alike). Contracted or reassociated it would not be the batch's, so the
loop is compiled without either */

unsigned dc_material_ready_reads(const struct dc_material_ready *ready)
{
	const struct dc_material_recipe *recipe = ready->recipe;
	unsigned reads = 0;
	int pass, k, part, channel, term, factor;

	if (ready->whole)
		return ready->varying;
	for (pass = 0; pass < recipe->pass_count; pass++)
	{
		const struct dc_material_pass *material_pass = &ready->passes[pass];

		if (ready->pass_fixed[pass])
			continue;
		for (channel = 0; channel < 8; channel++)
		{
			const struct dc_material_color *color = channel < 4 ? &material_pass->color : &material_pass->offset_color;

			if (channel >= 4 && !(material_pass->secant || material_pass->offset))
				break;
			for (term = 0; term < color->count[channel & 3]; term++)
			{
				const struct dc_material_term *t = &ready->terms[color->first[channel & 3] + term];

				for (factor = 0; factor < t->factor_count; factor++)
				{
					if (t->factors[factor] >= DC_MATERIAL_FACTOR_V0 && t->factors[factor] < DC_MATERIAL_FACTOR_V0 + 8)
						reads |= 1U << (t->factors[factor] - DC_MATERIAL_FACTOR_V0);
				}
			}
		}
	}
	for (k = 0; k < recipe->derived_count; k++)
	{
		const struct dc_material_derived *d = &ready->derived[k];

		if (ready->derived_fixed[k])
			continue;
		for (part = 0; part < 3; part++)
		{
			for (term = 0; term < d->count[part]; term++)
			{
				const struct dc_material_term *t = &ready->terms[d->first[part] + term];

				for (factor = 0; factor < t->factor_count; factor++)
				{
					if (t->factors[factor] >= DC_MATERIAL_FACTOR_V0 && t->factors[factor] < DC_MATERIAL_FACTOR_V0 + 8)
						reads |= 1U << (t->factors[factor] - DC_MATERIAL_FACTOR_V0);
				}
			}
		}
	}
	return reads & ready->varying;
}

/* (a channel's byte in a packed colour: red, green, blue, alpha) */
static const unsigned char channel_shifts[4] = { 16, 8, 0, 24 };

/* shape pass at's channels by kind: those that read a varying channel (not
the offset's alpha, which no pass keeps), and the others' sums and, for a
pass not secant, their bytes (as pass_colors_from_sums packs them) */
#if defined(__GNUC__) && !defined(__clang__)
__attribute__((optimize("no-associative-math", "fp-contract=off")))
#endif
static void linear_kinds_make(struct dc_material_linear *linear, int at, const struct dc_material_pass *pass)
{
	int channel;

	linear->varying_count[at] = 0;
	linear->fixed_argb[at][0] = linear->fixed_argb[at][1] = 0;
	for (channel = 0; channel < (linear->offsets[at] ? 8 : 4); channel++)
	{
		const struct dc_material_linear_channel *c = &linear->channels[at][channel];
		/* (the kernel's products and sum, of factors 1) */
		float sum = c->coefficient[0] * 1.0f * 1.0f + c->coefficient[1] * 1.0f * 1.0f;

		linear->fixed_sums[at][channel] = sum;
		if (channel == 7)
			continue;
		if (c->factor[0][0] || c->factor[0][1] || c->factor[1][0] || c->factor[1][1])
		{
			linear->varying_list[at][linear->varying_count[at]++] = (unsigned char)channel;
			continue;
		}
		if (!pass->secant)
			linear->fixed_argb[at][channel >> 2] |= (uint32_t)(clamp01(sum) * 255.0f + 0.5f) <<
				channel_shifts[channel & 3];
	}
}

int dc_material_linear_make(const struct dc_material_ready *ready, struct dc_material_linear *linear)
{
	const struct dc_material_recipe *recipe = ready->recipe;
	int pass, k, channel, term, factor;

	memset(linear, 0, sizeof(*linear));
	if (ready->whole)
		return 0;
	for (k = 0; k < recipe->derived_count; k++)
	{
		if (!ready->derived_fixed[k])
			return 0;
	}
	linear->reads = dc_material_ready_reads(ready);
	for (k = 0; k < ready->varying_count; k++)
	{
		if (linear->reads >> ready->varying_list[k] & 1)
			linear->read_list[linear->read_count++] = (unsigned char)k;
	}
	for (pass = 0; pass < recipe->pass_count; pass++)
	{
		const struct dc_material_pass *material_pass = &ready->passes[pass];
		int at = linear->pass_count;

		if (ready->pass_fixed[pass])
			continue;
		linear->passes[at] = (unsigned char)pass;
		linear->offsets[at] = (unsigned char)(material_pass->secant || material_pass->offset);
		for (channel = 0; channel < 8; channel++)
		{
			const struct dc_material_color *color = channel < 4 ? &material_pass->color : &material_pass->offset_color;
			struct dc_material_linear_channel *out = &linear->channels[at][channel];

			if (channel >= 4 && !linear->offsets[at])
				break;
			if (color->count[channel & 3] > DC_MATERIAL_LINEAR_TERMS)
				return 0;
			for (term = 0; term < color->count[channel & 3]; term++)
			{
				const struct dc_material_term *t = &ready->terms[color->first[channel & 3] + term];

				if (t->factor_count > 2)
					return 0;
				out->coefficient[term] = t->coefficient;
				for (factor = 0; factor < t->factor_count; factor++)
				{
					int index = t->factors[factor] - DC_MATERIAL_FACTOR_V0;

					/* (a varying channel's value: the k-th, value k + 1) */
					for (k = 0; k < ready->varying_count && ready->varying_list[k] != index; k++)
						;
					if (index < 0 || index >= 8 || k == ready->varying_count)
						return 0;
					out->factor[term][factor] = (unsigned char)(k + 1);
				}
			}
		}
		linear_kinds_make(linear, at, material_pass);
		linear->pass_count++;
	}
	return 1;
}

#if defined(__GNUC__) && !defined(__clang__)
__attribute__((optimize("no-associative-math", "fp-contract=off")))
#endif
void dc_material_linear_vertices(struct dc_material_ready *ready, const struct dc_material_linear *linear,
	const float *const *inputs, unsigned long count, uint32_t *colors, unsigned long pass_stride,
	unsigned long offset_stride)
{
	const struct dc_material_recipe *recipe = ready->recipe;
	/* (value 0 is 1, a missing factor's; k + 1 the k-th varying channel's) */
	float values[9];
	unsigned long vertex;
	int pass, k, channel;

	for (pass = 0; pass < recipe->pass_count; pass++)
	{
		uint32_t argb = ready->argb[pass][0], offset_argb = ready->argb[pass][1];
		uint32_t *out = colors + pass * pass_stride;

		if (!ready->pass_fixed[pass])
			continue;
		for (vertex = 0; vertex < count; vertex++)
		{
			out[vertex] = argb;
			out[offset_stride + vertex] = offset_argb;
		}
	}
	values[0] = 1.0f;
	for (vertex = 0; linear->pass_count && vertex < count; vertex++)
	{
		for (k = 0; k < linear->read_count; k++)
		{
			int at = linear->read_list[k];

			values[at + 1] = clamp01(inputs[at][vertex]);
		}
		for (k = 0; k < linear->pass_count; k++)
		{
			const struct dc_material_linear_channel *c = linear->channels[k];
			uint32_t *argb = colors + linear->passes[k] * pass_stride + vertex;
			float sums[8];

			for (channel = 0; channel < (linear->offsets[k] ? 8 : 4); channel++, c++)
			{
				float first = c->coefficient[0] * values[c->factor[0][0]] * values[c->factor[0][1]];
				float second = c->coefficient[1] * values[c->factor[1][0]] * values[c->factor[1][1]];

				sums[channel] = first + second;
			}
			pass_colors_from_sums(&ready->passes[linear->passes[k]], sums, sums + 4, argb, argb + offset_stride);
		}
	}
	/* (the next dc_material_ready_vertex makes its colours anew) */
	ready->last_valid = 0;
}

#if defined(__GNUC__) && !defined(__clang__)
__attribute__((optimize("no-associative-math", "fp-contract=off")))
#endif
void dc_material_linear_kinds_vertices(struct dc_material_ready *ready, const struct dc_material_linear *linear,
	const float *const *inputs, unsigned long count, uint32_t *colors, unsigned long pass_stride,
	unsigned long offset_stride, int fill_fixed)
{
	const struct dc_material_recipe *recipe = ready->recipe;
	/* (value 0 is 1, a missing factor's; k + 1 the k-th varying channel's) */
	float values[9];
	unsigned long vertex;
	int pass, k, n;

	for (pass = 0; fill_fixed && pass < recipe->pass_count; pass++)
	{
		uint32_t argb = ready->argb[pass][0], offset_argb = ready->argb[pass][1];
		uint32_t *out = colors + pass * pass_stride;

		if (!ready->pass_fixed[pass])
			continue;
		for (vertex = 0; vertex < count; vertex++)
		{
			out[vertex] = argb;
			out[offset_stride + vertex] = offset_argb;
		}
	}
	values[0] = 1.0f;
	for (vertex = 0; linear->pass_count && vertex < count; vertex++)
	{
		for (k = 0; k < linear->read_count; k++)
		{
			int at = linear->read_list[k];

			values[at + 1] = clamp01(inputs[at][vertex]);
		}
		for (k = 0; k < linear->pass_count; k++)
		{
			const struct dc_material_pass *material_pass = &ready->passes[linear->passes[k]];
			uint32_t *argb = colors + linear->passes[k] * pass_stride + vertex;

			if (material_pass->secant)
			{
				/* (a secant pass's colour and offset are made together: its
				fixed sums, its varying ones, then packed as the batch packs) */
				float sums[8];

				memcpy(sums, linear->fixed_sums[k], sizeof(sums));
				for (n = 0; n < linear->varying_count[k]; n++)
				{
					int channel = linear->varying_list[k][n];
					const struct dc_material_linear_channel *c = &linear->channels[k][channel];
					float first = c->coefficient[0] * values[c->factor[0][0]] * values[c->factor[0][1]];
					float second = c->coefficient[1] * values[c->factor[1][0]] * values[c->factor[1][1]];

					sums[channel] = first + second;
				}
				pass_colors_from_sums(material_pass, sums, sums + 4, argb, argb + offset_stride);
				continue;
			}
			{
				/* (each channel its own byte: the varying ones' bytes added to
				the fixed ones') */
				uint32_t packed[2];

				packed[0] = linear->fixed_argb[k][0];
				packed[1] = linear->fixed_argb[k][1];
				for (n = 0; n < linear->varying_count[k]; n++)
				{
					int channel = linear->varying_list[k][n];
					const struct dc_material_linear_channel *c = &linear->channels[k][channel];
					float first = c->coefficient[0] * values[c->factor[0][0]] * values[c->factor[0][1]];
					float second = c->coefficient[1] * values[c->factor[1][0]] * values[c->factor[1][1]];

					packed[channel >> 2] |= (uint32_t)(clamp01(first + second) * 255.0f + 0.5f) << channel_shifts[channel & 3];
				}
				argb[0] = packed[0];
				argb[offset_stride] = packed[1];
			}
		}
	}
	/* (the next dc_material_ready_vertex makes its colours anew) */
	ready->last_valid = 0;
}

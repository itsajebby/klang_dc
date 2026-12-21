/*
MATERIALS_HOST.C

The material compiler (dreamcast/tools/host/dc_materials.c) on the host,
for verify_materials.py and the converter's classifier (convert_map/
materials.py). It reads requests on stdin, one a line:

	config NAME=VALUE ...     a configuration (dc_material_input's fields;
	                          arrays as name0..name7, e.g. rgb_inputs2=0x0c090000)
	point V0 V1 S             a vertex: v0 and v1 (4 floats each) and the
	                          four stages' samples (16 floats)
	end                       compile, and print the result

and prints, for each, one line of JSON: the recipe (or why there is none),
packed as a map's MATL section holds it (convert_map/materials.py), and
each pass's vertex color and offset color at each point, as the device
would send them (8 bits a channel).

	cc -O1 -Idreamcast/include dreamcast/tools/host/materials_host.c -o build/materials_host

(dc_materials.c, the compiler, and dc_material_passes.c, the passes drawn,
both included)
*/

#include "dc_materials.c"
#include "../../src/dc_material_passes.c"

#include <stdarg.h>
#include <stdlib.h>
#include <time.h>

static void printf_line(const char *format, ...)
{
	va_list arguments;

	va_start(arguments, format);
	vprintf(format, arguments);
	va_end(arguments);
	putchar('\n');
}

static struct dc_material_input input;
static float points[64][24];
static int point_count;

static void set_field(const char *name, unsigned long value)
{
	static const struct
	{
		const char *name;
		uint32_t *array;
	} arrays[] =
	{
		{ "alpha_inputs", input.alpha_inputs }, { "alpha_outputs", input.alpha_outputs },
		{ "rgb_inputs", input.rgb_inputs }, { "rgb_outputs", input.rgb_outputs },
		{ "constant_0", input.constant_0 }, { "constant_1", input.constant_1 },
	};
	static const struct
	{
		const char *name;
		uint32_t *word;
	} words[] =
	{
		{ "final_combiner_inputs_abcd", &input.final_combiner_inputs_abcd },
		{ "final_combiner_inputs_efg", &input.final_combiner_inputs_efg },
		{ "final_combiner_constant_0", &input.final_combiner_constant_0 },
		{ "final_combiner_constant_1", &input.final_combiner_constant_1 },
		{ "combiner_count", &input.combiner_count }, { "texture_modes", &input.texture_modes },
		{ "dot_mapping", &input.dot_mapping }, { "input_texture", &input.input_texture },
		{ "compare_mode", &input.compare_mode }, { "fog_color", &input.fog_color },
		{ "blend_color", &input.blend_color },
	};
	static const struct
	{
		const char *name;
		unsigned char *byte;
	} bytes[] =
	{
		{ "blend_enable", &input.blend_enable }, { "source_blend", &input.source_blend },
		{ "destination_blend", &input.destination_blend }, { "blend_operation", &input.blend_operation },
		{ "alpha_test", &input.alpha_test }, { "alpha_reference", &input.alpha_reference },
		{ "color_write", &input.color_write },
	};
	size_t index, length;

	for (index = 0; index < sizeof(words) / sizeof(words[0]); index++)
	{
		if (!strcmp(name, words[index].name))
		{
			*words[index].word = (uint32_t)value;
			return;
		}
	}
	for (index = 0; index < sizeof(bytes) / sizeof(bytes[0]); index++)
	{
		if (!strcmp(name, bytes[index].name))
		{
			*bytes[index].byte = (unsigned char)value;
			return;
		}
	}
	if (!strcmp(name, "flags"))
	{
		input.flags = value;
		return;
	}
	if (!strncmp(name, "texture_bound", 13))
	{
		input.texture_bound[atoi(name + 13) & 3] = (unsigned char)value;
		return;
	}
	if (!strncmp(name, "texture_detail", 14))
	{
		input.texture_detail[atoi(name + 14) & 3] = (unsigned char)value;
		return;
	}
	if (!strncmp(name, "alpha_kill", 10))
	{
		input.alpha_kill[atoi(name + 10) & 3] = (unsigned char)value;
		return;
	}
	if (!strncmp(name, "texture_opaque", 14))
	{
		input.texture_opaque[atoi(name + 14) & 3] = (unsigned char)value;
		return;
	}
	if (!strcmp(name, "pixel_stage"))
	{
		input.pixel_stage = (unsigned char)value;
		return;
	}
	if (!strncmp(name, "texture_white", 13))
	{
		input.texture_white[atoi(name + 13) & 3] = (unsigned char)value;
		return;
	}
	for (index = 0; index < sizeof(arrays) / sizeof(arrays[0]); index++)
	{
		length = strlen(arrays[index].name);
		if (!strncmp(name, arrays[index].name, length) && name[length] >= '0' && name[length] <= '7' && !name[length + 1])
		{
			arrays[index].array[name[length] - '0'] = (uint32_t)value;
			return;
		}
	}
	fprintf(stderr, "materials_host: no field %s\n", name);
	exit(1);
}

static void color_print(const struct dc_material_recipe *recipe, const struct dc_material_color *color)
{
	int channel, index, factor;

	printf("[");
	for (channel = 0; channel < 4; channel++)
	{
		printf("%s[", channel ? "," : "");
		for (index = 0; index < color->count[channel]; index++)
		{
			const struct dc_material_term *t = &recipe->terms[color->first[channel] + index];

			printf("%s[%.6g", index ? "," : "", t->coefficient);
			for (factor = 0; factor < t->factor_count; factor++)
				printf(",%d", t->factors[factor]);
			printf("]");
		}
		printf("]");
	}
	printf("]");
}

static void argb_print(uint32_t argb)
{
	printf("[%.6f,%.6f,%.6f,%.6f]", ((argb >> 16) & 0xff) / 255.0, ((argb >> 8) & 0xff) / 255.0, (argb & 0xff) / 255.0,
		(argb >> 24) / 255.0);
}

static void compile_and_print(void)
{
	const struct dc_material_recipe *recipe = dc_material_compile(&input);
	int pass, point;

	if (!recipe)
	{
		const char *reason = NULL;
		int index;

		for (index = 0; index < CACHE_ENTRIES; index++)
		{
			if (cache[index].valid && cache[index].key == hash_bytes(0x811c9dc5UL, &input, sizeof(input)))
				reason = cache[index].reason;
		}
		printf("{\"matched\":false,\"family\":%d,\"reason\":\"%s\",\"plans\":[\"%s\",\"%s\",\"%s\",\"%s\",\"%s\"]}\n",
			family_of(&input), reason ? reason : "?", plan_notes[0], plan_notes[1], plan_notes[2], plan_notes[3],
			plan_notes[4]);
		return;
	}
	printf("{\"matched\":true,\"family\":%d,\"quality\":%d,\"interleave\":%d,\"samples\":%d,"
		"\"derived\":%d,\"plans\":[\"%s\",\"%s\",\"%s\",\"%s\",\"%s\"],\"passes\":[", recipe->family, recipe->quality,
		recipe->interleave, recipe->samples, recipe->derived_count, plan_notes[0], plan_notes[1], plan_notes[2],
		plan_notes[3], plan_notes[4]);
	for (pass = 0; pass < recipe->pass_count; pass++)
	{
		const struct dc_material_pass *p = &recipe->passes[pass];

		printf("%s{\"stage\":%d,\"texture_alpha\":%d,\"offset\":%d,\"list\":%d,\"source\":%d,\"destination\":%d,"
			"\"source_secondary\":%d,\"destination_secondary\":%d,\"depth\":%d,\"alpha_test\":%d,\"condition\":%d,"
			"\"secant\":%d,\"color\":", pass ? "," : "", p->stage, p->texture_alpha, p->offset, p->list, p->source_blend,
			p->destination_blend, p->source_secondary, p->destination_secondary, p->depth, p->alpha_test, p->condition,
			p->secant);
		color_print(recipe, &p->color);
		printf(",\"offset_color\":");
		color_print(recipe, &p->offset_color);
		printf("}");
	}
	{
		/* the recipe as the console reads it from a map's MATL section
		(recipe_pack's layout: the head, then its passes, derived values
		and terms) */
		static unsigned char packed[sizeof(struct dc_material_recipe)];
		unsigned long size = recipe_packed_size(recipe), index;

		memset(packed, 0, sizeof(packed));
		recipe_pack(recipe, packed);
		printf("],\"packed\":\"");
		for (index = 0; index < size; index++)
			printf("%02x", packed[index]);
		printf("\"");
	}
	{
		/* the console's ready recipe on these points (samples point 0's): its
		colours a batch at a time (dc_material_ready_vertices) against a
		vertex at a time (dc_material_ready_vertex), and by its shape where it
		has one (dc_material_linear_vertices, phase N4; by its channels' kinds,
		dc_material_linear_kinds_vertices, part 3) against the batch, for
		each set of varying channels the transparent kinds use; colours that
		differ */
		static const unsigned varyings[] = { 0xff, 0xf8, 0xf0, 0x08, 0x00 };
		static struct dc_material_ready ready;
		static float columns[8][64];
		static uint32_t one[DC_MATERIAL_MAXIMUM_PASSES * 2 * 64], batch[DC_MATERIAL_MAXIMUM_PASSES * 2 * 64];
		static uint32_t shaped[DC_MATERIAL_MAXIMUM_PASSES * 2 * 64];
		static struct dc_material_linear linear;
		unsigned long linear_made = 0;
		const float *inputs[8];
		unsigned long differ = 0;
		int v, k, index;

		for (v = 0; v < (int)(sizeof(varyings) / sizeof(varyings[0])) && point_count; v++)
		{
			dc_material_ready_make(&ready, recipe, (const float (*)[4])(points[0] + 8), points[0], points[0] + 4,
				varyings[v]);
			for (point = 0; point < point_count; point++)
			{
				float v0[4], v1[4];

				/* (the fixed channels the draw's: point 0's) */
				for (index = 0; index < 4; index++)
				{
					v0[index] = varyings[v] >> index & 1 ? points[point][index] : points[0][index];
					v1[index] = varyings[v] >> (4 + index) & 1 ? points[point][4 + index] : points[0][4 + index];
				}
				dc_material_ready_vertex(&ready, v0, v1, one + point, 2 * 64, 64);
				for (k = 0; k < ready.varying_count; k++)
				{
					index = ready.varying_list[k];
					columns[k][point] = index < 4 ? v0[index] : v1[index - 4];
				}
			}
			for (k = 0; k < 8; k++)
				inputs[k] = columns[k];
			dc_material_ready_vertices(&ready, inputs, (unsigned long)point_count, batch, 2 * 64, 64);
			for (pass = 0; pass < recipe->pass_count; pass++)
			{
				for (point = 0; point < point_count; point++)
				{
					differ += one[pass * 128 + point] != batch[pass * 128 + point];
					differ += one[pass * 128 + 64 + point] != batch[pass * 128 + 64 + point];
				}
			}
			if (!dc_material_linear_make(&ready, &linear))
				continue;
			linear_made++;
			dc_material_linear_vertices(&ready, &linear, inputs, (unsigned long)point_count, shaped, 2 * 64, 64);
			for (pass = 0; pass < recipe->pass_count; pass++)
			{
				for (point = 0; point < point_count; point++)
				{
					differ += shaped[pass * 128 + point] != batch[pass * 128 + point];
					differ += shaped[pass * 128 + 64 + point] != batch[pass * 128 + 64 + point];
				}
			}
			/* (and by its channels' kinds, part 3) */
			dc_material_linear_kinds_vertices(&ready, &linear, inputs, (unsigned long)point_count, shaped, 2 * 64, 64, 1);
			for (pass = 0; pass < recipe->pass_count; pass++)
			{
				for (point = 0; point < point_count; point++)
				{
					differ += shaped[pass * 128 + point] != batch[pass * 128 + point];
					differ += shaped[pass * 128 + 64 + point] != batch[pass * 128 + 64 + point];
				}
			}
		}
		printf(",\"ready_differ\":%lu,\"linear_made\":%lu", differ, linear_made);
	}
	printf(",\"points\":[");
	for (point = 0; point < point_count; point++)
	{
		printf("%s[", point ? "," : "");
		for (pass = 0; pass < recipe->pass_count; pass++)
		{
			uint32_t argb, offset;

			dc_material_vertex_colors(recipe, pass, points[point], points[point] + 4,
				(const float (*)[4])(points[point] + 8), &argb, &offset);
			printf("%s[", pass ? "," : "");
			argb_print(argb);
			printf(",");
			argb_print(offset);
			printf("]");
		}
		printf("]");
	}
	printf("]}\n");
}

int main(void)
{
	static char line[16384];

	while (fgets(line, sizeof(line), stdin))
	{
		char *token = strtok(line, " \t\r\n");

		if (!token)
			continue;
		if (!strcmp(token, "config"))
		{
			memset(&input, 0, sizeof(input));
			input.color_write = 0x0f;
			point_count = 0;
			while ((token = strtok(NULL, " \t\r\n")))
			{
				char *equals = strchr(token, '=');

				if (!equals)
					continue;
				*equals = 0;
				set_field(token, strtoul(equals + 1, NULL, 0));
			}
		}
		else if (!strcmp(token, "point"))
		{
			int index;

			for (index = 0; index < 24 && (token = strtok(NULL, " \t\r\n")); index++)
				points[point_count][index] = (float)atof(token);
			if (point_count < 63)
				point_count++;
		}
		else if (!strcmp(token, "end"))
		{
			compile_and_print();
			fflush(stdout);
		}
		else if (!strcmp(token, "plans"))
		{
			token = strtok(NULL, " \t\r\n");
			plan_mask = token ? (unsigned)strtoul(token, NULL, 0) : ~0u;
			memset(cache, 0, sizeof(cache));
			current_valid = 0;
		}
		else if (!strcmp(token, "bench"))
		{
			/* the configuration compiled again and again, uncached: the time a compile */
			int count, index;
			clock_t start;

			token = strtok(NULL, " \t\r\n");
			count = token ? atoi(token) : 100;
			start = clock();
			for (index = 0; index < count; index++)
			{
				memset(cache, 0, sizeof(cache));
				current_valid = 0;
				dc_material_compile(&input);
			}
			printf("{\"bench_us\":%.2f}\n", (double)(clock() - start) * 1.0e6 / CLOCKS_PER_SEC / count);
			fflush(stdout);
		}
		else if (!strcmp(token, "coverage"))
		{
			dc_material_coverage_report(printf_line);
		}
	}
	return 0;
}

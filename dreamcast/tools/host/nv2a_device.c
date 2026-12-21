/*
NV2A_DEVICE.C

The Direct3D device's emulation of the NV2A, as the Dreamcast's device
(dreamcast/src/dc_xbox_pvr.c) ran it until phase 3 (the project plan D1): the
vertex program interpreter (each instruction decoded as nv2a_vsh.c decodes
it, run on the CPU for a vertex) and the register combiners (each stage of
the pixel shader evaluated for a vertex's colors and texels, as nv2a_psh.c
defines them). The console draws by material types now
(dreamcast/include/dc_material_types.h); this stays as a host tool: the
oracle the generated vertex programs and the native paths' vertex math are
checked against (dreamcast/tools/test_vertex_programs.py builds and runs
it), beside the material compiler (dc_materials.c here) and its verifier.

Plain C on the host: the device's state it reads is its own (device:
constants and attributes; D3D__RenderState for the pixel shader's render
states, at the XDK's indices).

	cc -c -std=gnu99 -Idreamcast/include dreamcast/tools/host/nv2a_device.c
*/

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint32_t DWORD;
typedef int BOOL;
#define TRUE 1
#define FALSE 0
#define XGPU_VERTEX_ATTRIBUTE_COUNT 16
#define XGPU_VERTEX_CONSTANT_COUNT 192
#define XGPU_VERTEX_CONSTANT_BIAS 96

/* the XDK's render states the combiners read (xdk_pdb.h's indices) */
enum
{
	D3DRS_PSALPHAINPUTS0 = 0,
	D3DRS_PSFINALCOMBINERINPUTSABCD = 8,
	D3DRS_PSFINALCOMBINERINPUTSEFG = 9,
	D3DRS_PSCONSTANT0_0 = 10,
	D3DRS_PSCONSTANT1_0 = 18,
	D3DRS_PSALPHAOUTPUTS0 = 26,
	D3DRS_PSRGBINPUTS0 = 34,
	D3DRS_PSFINALCOMBINERCONSTANT0 = 43,
	D3DRS_PSFINALCOMBINERCONSTANT1 = 44,
	D3DRS_PSRGBOUTPUTS0 = 45,
	D3DRS_PSCOMBINERCOUNT = 53,
	D3DRS_FOGCOLOR = 118,
	D3DRS_MAX = 144,
};

/* the vertex attribute types the element reader knows (the XDK's) */
enum
{
	D3DVSDT_FLOAT1 = 0x12, D3DVSDT_FLOAT2 = 0x22, D3DVSDT_FLOAT3 = 0x32, D3DVSDT_FLOAT4 = 0x42,
	D3DVSDT_D3DCOLOR = 0x40, D3DVSDT_SHORT1 = 0x15, D3DVSDT_SHORT2 = 0x25, D3DVSDT_SHORT3 = 0x35,
	D3DVSDT_SHORT4 = 0x45, D3DVSDT_NORMSHORT1 = 0x11, D3DVSDT_NORMSHORT2 = 0x21, D3DVSDT_NORMSHORT3 = 0x31,
	D3DVSDT_NORMSHORT4 = 0x41, D3DVSDT_NORMPACKED3 = 0x16, D3DVSDT_PBYTE1 = 0x14, D3DVSDT_PBYTE2 = 0x24,
	D3DVSDT_PBYTE3 = 0x34, D3DVSDT_PBYTE4 = 0x44, D3DVSDT_FLOAT2H = 0x72,
};

DWORD D3D__RenderState[D3DRS_MAX];

static void color_to_vec4(DWORD color, float *out)
{
	out[0] = ((color >> 16) & 0xff) / 255.0f;
	out[1] = ((color >> 8) & 0xff) / 255.0f;
	out[2] = (color & 0xff) / 255.0f;
	out[3] = ((color >> 24) & 0xff) / 255.0f;
}

static float clamp01(float value)
{
	return value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
}

/* the device's state the emulation reads: 256 constants (a program's
constant field is 8 bits) and the attribute registers */
struct
{
	float constants[256][4];
	float attributes[XGPU_VERTEX_ATTRIBUTE_COUNT][4];
} device;

/* ---------- vertex programs, decoded once */

#define VERTEX_SHADER_SIGNATURE 0x76736864UL /* 'vshd' */
#define VERTEX_PROGRAM_SLOTS 136
#define ATTRIBUTE_COUNT XGPU_VERTEX_ATTRIBUTE_COUNT
#define CONSTANT_COUNT XGPU_VERTEX_CONSTANT_COUNT
#define CONSTANT_BIAS XGPU_VERTEX_CONSTANT_BIAS

enum
{
	_mac_nop, _mac_mov, _mac_mul, _mac_add, _mac_mad, _mac_dp3, _mac_dph, _mac_dp4,
	_mac_dst, _mac_min, _mac_max, _mac_slt, _mac_sge, _mac_arl,
};

enum
{
	_ilu_nop, _ilu_mov, _ilu_rcp, _ilu_rcc, _ilu_rsq, _ilu_exp, _ilu_log, _ilu_lit,
};

enum
{
	_mux_unknown, _mux_temporary, _mux_input, _mux_constant,
};

/* the outputs (o[]) the device reads */
enum
{
	_output_position = 0,
	_output_d0 = 3,
	_output_d1 = 4,
	_output_fog = 5,
	_output_t0 = 9,
	OUTPUT_COUNT = 13,
};

struct operand
{
	unsigned char mux, index, negate;
	unsigned char swizzle[4];
};

struct instruction
{
	unsigned char mac, ilu;
	unsigned char mac_mask, ilu_mask, temporary;
	unsigned char output_mask, output_is_register, output_address, output_from_ilu;
	unsigned char relative, input, captures_clip, final;
	unsigned short constant;
	struct operand a, b, c;
};

struct vertex_element
{
	unsigned char reg;
	unsigned char stream;
	unsigned char type;
	unsigned char bytes;
	unsigned short offset;
};

struct vertex_shader_object
{
	unsigned long signature;
	unsigned long id;
	/* the program's words (the game's vertex_shader_table, static), and
	their instructions decoded, made when the interpreter first runs them
	(program_instructions): most programs are generated or never reach the
	device, and the 67 decoded at once held 79 KB of a 16 MB console's heap */
	const DWORD *words;
	struct instruction *instructions;
	unsigned long instruction_count;
	struct vertex_element elements[ATTRIBUTE_COUNT];
	unsigned long element_count;
};

static unsigned long field(const DWORD *instruction, int word, int low_bit, int bit_count)
{
	return (instruction[word] >> low_bit) & ((1UL << bit_count) - 1);
}

static void operand_decode(const DWORD *instruction, char which, struct operand *operand)
{
	switch (which)
	{
	case 'A':
		operand->negate = (unsigned char)field(instruction, 1, 8, 1);
		operand->swizzle[0] = (unsigned char)field(instruction, 1, 6, 2);
		operand->swizzle[1] = (unsigned char)field(instruction, 1, 4, 2);
		operand->swizzle[2] = (unsigned char)field(instruction, 1, 2, 2);
		operand->swizzle[3] = (unsigned char)field(instruction, 1, 0, 2);
		operand->index = (unsigned char)field(instruction, 2, 28, 4);
		operand->mux = (unsigned char)field(instruction, 2, 26, 2);
		break;
	case 'B':
		operand->negate = (unsigned char)field(instruction, 2, 25, 1);
		operand->swizzle[0] = (unsigned char)field(instruction, 2, 23, 2);
		operand->swizzle[1] = (unsigned char)field(instruction, 2, 21, 2);
		operand->swizzle[2] = (unsigned char)field(instruction, 2, 19, 2);
		operand->swizzle[3] = (unsigned char)field(instruction, 2, 17, 2);
		operand->index = (unsigned char)field(instruction, 2, 13, 4);
		operand->mux = (unsigned char)field(instruction, 2, 11, 2);
		break;
	default:
		operand->negate = (unsigned char)field(instruction, 2, 10, 1);
		operand->swizzle[0] = (unsigned char)field(instruction, 2, 8, 2);
		operand->swizzle[1] = (unsigned char)field(instruction, 2, 6, 2);
		operand->swizzle[2] = (unsigned char)field(instruction, 2, 4, 2);
		operand->swizzle[3] = (unsigned char)field(instruction, 2, 2, 2);
		operand->index = (unsigned char)((field(instruction, 2, 0, 2) << 2) | field(instruction, 3, 30, 2));
		operand->mux = (unsigned char)field(instruction, 3, 28, 2);
		break;
	}
}

static void program_decode(struct vertex_shader_object *object)
{
	const DWORD *words = object->words;
	unsigned long index, count = object->instruction_count;

	object->instructions = calloc(count ? count : 1, sizeof(struct instruction));
	if (!object->instructions)
		return;
	for (index = 0; index < count; index++)
	{
		const DWORD *word = words + index * 4;
		struct instruction *instruction = &object->instructions[index];

		instruction->mac = (unsigned char)field(word, 1, 21, 4);
		instruction->ilu = (unsigned char)field(word, 1, 25, 3);
		instruction->mac_mask = (unsigned char)field(word, 3, 24, 4);
		instruction->temporary = (unsigned char)field(word, 3, 20, 4);
		instruction->ilu_mask = (unsigned char)field(word, 3, 16, 4);
		instruction->output_mask = (unsigned char)field(word, 3, 12, 4);
		instruction->output_is_register = (unsigned char)field(word, 3, 11, 1);
		instruction->output_address = (unsigned char)field(word, 3, 3, 8);
		instruction->output_from_ilu = (unsigned char)field(word, 3, 2, 1);
		instruction->relative = (unsigned char)field(word, 3, 1, 1);
		instruction->final = (unsigned char)field(word, 3, 0, 1);
		instruction->input = (unsigned char)field(word, 1, 9, 4);
		instruction->constant = (unsigned short)field(word, 1, 13, 8);
		operand_decode(word, 'A', &instruction->a);
		operand_decode(word, 'B', &instruction->b);
		operand_decode(word, 'C', &instruction->c);
		/* the screen-space conversion takes the reciprocal of the clip-space
		position's w (rcc of r12.w): the position it converts is kept */
		instruction->captures_clip = instruction->ilu == _ilu_rcc &&
			instruction->c.mux == _mux_temporary && instruction->c.index == 12;
	}
}

/* a program's decoded instructions, decoded the first time (NULL: no memory) */
static const struct instruction *program_instructions(const struct vertex_shader_object *program)
{
	if (!program->instructions && program->words)
		program_decode((struct vertex_shader_object *)program);
	return program->instructions;
}

/* ---------- the vertex program, run on the CPU */

struct program_outputs
{
	float o[OUTPUT_COUNT][4];
	float clip[4];
	BOOL clip_captured;
};

static inline void operand_read(const struct operand *operand, const struct instruction *instruction,
	const float (*inputs)[4], const float (*r)[4], const float *position, int a0, float *out)
{
	static const float zero[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	const float *source = zero;
	float sign = operand->negate ? -1.0f : 1.0f;

	switch (operand->mux)
	{
	case _mux_temporary:
		/* r12 reads back the position output */
		source = operand->index == 12 ? position : operand->index < 12 ? r[operand->index] : zero;
		break;
	case _mux_input:
		source = inputs[instruction->input];
		break;
	case _mux_constant:
	{
		long index = instruction->constant;

		if (instruction->relative)
		{
			index += a0;
			index = index < 0 ? 0 : index >= CONSTANT_COUNT ? CONSTANT_COUNT - 1 : index;
		}
		source = device.constants[index];
		break;
	}
	default:
		break;
	}
	out[0] = sign * source[operand->swizzle[0]];
	out[1] = sign * source[operand->swizzle[1]];
	out[2] = sign * source[operand->swizzle[2]];
	out[3] = sign * source[operand->swizzle[3]];
}

static void masked_write(float *destination, const float *value, unsigned long mask)
{
	/* bit 3 is x */
	if (mask & 8) destination[0] = value[0];
	if (mask & 4) destination[1] = value[1];
	if (mask & 2) destination[2] = value[2];
	if (mask & 1) destination[3] = value[3];
}

static float reciprocal_clamped(float x)
{
	float r = 1.0f / x;

	if (r > 0.0f)
		return r < 5.42101e-20f ? 5.42101e-20f : r > 1.884467e+19f ? 1.884467e+19f : r;
	return r > -5.42101e-20f ? -5.42101e-20f : r < -1.884467e+19f ? -1.884467e+19f : r;
}

static void vertex_program_run(const struct vertex_shader_object *program, const float (*inputs)[4],
	struct program_outputs *outputs)
{
	float r[12][4];
	float *position = outputs->o[_output_position];
	const struct instruction *instructions;
	int a0 = 0;
	unsigned long index;

	memset(r, 0, sizeof(r));
	for (index = 0; index < OUTPUT_COUNT; index++)
	{
		outputs->o[index][0] = outputs->o[index][1] = outputs->o[index][2] = 0.0f;
		outputs->o[index][3] = 1.0f;
	}
	outputs->o[_output_fog][0] = outputs->o[_output_fog][1] = outputs->o[_output_fog][2] = 1.0f;
	outputs->clip_captured = FALSE;

	instructions = program_instructions(program);
	for (index = 0; instructions && index < program->instruction_count; index++)
	{
		const struct instruction *instruction = &instructions[index];
		float a[4], b[4], c[4], mac[4] = { 0 }, ilu[4] = { 0 };

		operand_read(&instruction->a, instruction, inputs, (const float (*)[4])r, position, a0, a);
		operand_read(&instruction->b, instruction, inputs, (const float (*)[4])r, position, a0, b);
		operand_read(&instruction->c, instruction, inputs, (const float (*)[4])r, position, a0, c);

		switch (instruction->mac)
		{
		case _mac_mov: case _mac_arl:
			memcpy(mac, a, sizeof(mac));
			break;
		case _mac_mul:
			mac[0] = a[0] * b[0]; mac[1] = a[1] * b[1]; mac[2] = a[2] * b[2]; mac[3] = a[3] * b[3];
			break;
		case _mac_add:
			mac[0] = a[0] + c[0]; mac[1] = a[1] + c[1]; mac[2] = a[2] + c[2]; mac[3] = a[3] + c[3];
			break;
		case _mac_mad:
			mac[0] = a[0] * b[0] + c[0]; mac[1] = a[1] * b[1] + c[1];
			mac[2] = a[2] * b[2] + c[2]; mac[3] = a[3] * b[3] + c[3];
			break;
		case _mac_dp3:
			mac[0] = mac[1] = mac[2] = mac[3] = a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
			break;
		case _mac_dph:
			mac[0] = mac[1] = mac[2] = mac[3] = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + b[3];
			break;
		case _mac_dp4:
			mac[0] = mac[1] = mac[2] = mac[3] = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
			break;
		case _mac_dst:
			mac[0] = 1.0f; mac[1] = a[1] * b[1]; mac[2] = a[2]; mac[3] = b[3];
			break;
		case _mac_min:
			mac[0] = a[0] < b[0] ? a[0] : b[0]; mac[1] = a[1] < b[1] ? a[1] : b[1];
			mac[2] = a[2] < b[2] ? a[2] : b[2]; mac[3] = a[3] < b[3] ? a[3] : b[3];
			break;
		case _mac_max:
			mac[0] = a[0] > b[0] ? a[0] : b[0]; mac[1] = a[1] > b[1] ? a[1] : b[1];
			mac[2] = a[2] > b[2] ? a[2] : b[2]; mac[3] = a[3] > b[3] ? a[3] : b[3];
			break;
		case _mac_slt:
			mac[0] = a[0] < b[0]; mac[1] = a[1] < b[1]; mac[2] = a[2] < b[2]; mac[3] = a[3] < b[3];
			break;
		case _mac_sge:
			mac[0] = a[0] >= b[0]; mac[1] = a[1] >= b[1]; mac[2] = a[2] >= b[2]; mac[3] = a[3] >= b[3];
			break;
		default:
			break;
		}
		switch (instruction->ilu)
		{
		case _ilu_mov:
			memcpy(ilu, c, sizeof(ilu));
			break;
		case _ilu_rcp:
			ilu[0] = ilu[1] = ilu[2] = ilu[3] = 1.0f / c[0];
			break;
		case _ilu_rcc:
			ilu[0] = ilu[1] = ilu[2] = ilu[3] = reciprocal_clamped(c[0]);
			break;
		case _ilu_rsq:
			ilu[0] = ilu[1] = ilu[2] = ilu[3] = 1.0f / sqrtf(fabsf(c[0]));
			break;
		case _ilu_exp:
			ilu[0] = exp2f(floorf(c[0]));
			ilu[1] = c[0] - floorf(c[0]);
			ilu[2] = exp2f(c[0]);
			ilu[3] = 1.0f;
			break;
		case _ilu_log:
		{
			float x = fabsf(c[0]);

			if (x == 0.0f)
			{
				ilu[0] = ilu[2] = -1.0e30f;
				ilu[1] = ilu[3] = 1.0f;
			}
			else
			{
				float exponent = floorf(log2f(x));

				ilu[0] = exponent;
				ilu[1] = x / exp2f(exponent);
				ilu[2] = log2f(x);
				ilu[3] = 1.0f;
			}
			break;
		}
		case _ilu_lit:
		{
			float power = c[3] < -127.9961f ? -127.9961f : c[3] > 127.9961f ? 127.9961f : c[3];

			ilu[0] = 1.0f;
			ilu[1] = c[0] > 0.0f ? c[0] : 0.0f;
			ilu[2] = c[0] > 0.0f ? powf(c[1] > 0.0f ? c[1] : 0.0f, power) : 0.0f;
			ilu[3] = 1.0f;
			break;
		}
		default:
			break;
		}
		if (instruction->captures_clip)
		{
			memcpy(outputs->clip, position, sizeof(outputs->clip));
			outputs->clip_captured = TRUE;
		}

		/* results are written only after both units have read their inputs */
		if (instruction->mac == _mac_arl)
		{
			a0 = (int)floorf(mac[0] + 0.001f);
		}
		else if (instruction->mac != _mac_nop && instruction->mac_mask)
		{
			masked_write(instruction->temporary == 12 ? position :
				r[instruction->temporary < 12 ? instruction->temporary : 0], mac, instruction->mac_mask);
		}
		if (instruction->ilu != _ilu_nop && instruction->ilu_mask)
		{
			unsigned long temporary = instruction->mac != _mac_nop ? 1 : instruction->temporary;

			masked_write(temporary == 12 ? position : r[temporary < 12 ? temporary : 0], ilu, instruction->ilu_mask);
		}
		if (instruction->output_mask && instruction->output_is_register &&
			(instruction->output_from_ilu ? instruction->ilu : instruction->mac) != 0 &&
			instruction->output_address < OUTPUT_COUNT)
		{
			masked_write(outputs->o[instruction->output_address],
				instruction->output_from_ilu ? ilu : mac, instruction->output_mask);
		}
		if (instruction->final)
			break;
	}
}

/* ---------- vertex attributes */

static float read_float(const unsigned char *source)
{
	float value;

	memcpy(&value, source, sizeof(value));
	return value;
}

static float read_short(const unsigned char *source)
{
	return (float)(short)(source[0] | (source[1] << 8));
}

/* an element of a vertex as the attribute register sees it */
static void element_read(const struct vertex_element *element, const unsigned char *source, float *out)
{
	unsigned long index;

	out[0] = out[1] = out[2] = 0.0f;
	out[3] = 1.0f;
	switch (element->type)
	{
	case D3DVSDT_FLOAT1: case D3DVSDT_FLOAT2: case D3DVSDT_FLOAT3: case D3DVSDT_FLOAT4: case D3DVSDT_FLOAT2H:
		for (index = 0; index < element->bytes / 4u; index++)
			out[index] = read_float(source + index * 4);
		break;
	case D3DVSDT_D3DCOLOR:
		out[0] = source[2] / 255.0f;
		out[1] = source[1] / 255.0f;
		out[2] = source[0] / 255.0f;
		out[3] = source[3] / 255.0f;
		break;
	case D3DVSDT_SHORT1: case D3DVSDT_SHORT2: case D3DVSDT_SHORT3: case D3DVSDT_SHORT4:
		for (index = 0; index < element->bytes / 2u; index++)
			out[index] = read_short(source + index * 2);
		break;
	case D3DVSDT_NORMSHORT1: case D3DVSDT_NORMSHORT2: case D3DVSDT_NORMSHORT3: case D3DVSDT_NORMSHORT4:
		for (index = 0; index < element->bytes / 2u; index++)
			out[index] = read_short(source + index * 2) / 32767.0f;
		break;
	case D3DVSDT_NORMPACKED3:
	{
		uint32_t packed = (uint32_t)source[0] | ((uint32_t)source[1] << 8) | ((uint32_t)source[2] << 16) |
			((uint32_t)source[3] << 24);

		out[0] = (float)((int32_t)(packed << 21) >> 21) / 1023.0f;
		out[1] = (float)((int32_t)(packed << 10) >> 21) / 1023.0f;
		out[2] = (float)((int32_t)packed >> 22) / 511.0f;
		break;
	}
	case D3DVSDT_PBYTE1: case D3DVSDT_PBYTE2: case D3DVSDT_PBYTE3: case D3DVSDT_PBYTE4:
		for (index = 0; index < element->bytes; index++)
			out[index] = source[index] / 255.0f;
		break;
	default:
		break;
	}
}

/* the attribute registers of vertex `vertex` of the streams */
/* ---------- the register combiners, run for a vertex */

enum
{
	_register_zero = 0,
	_register_c0 = 1,
	_register_c1 = 2,
	_register_fog = 3,
	_register_v0 = 4,
	_register_v1 = 5,
	_register_t0 = 8,
	_register_r0 = 12,
	_register_r1 = 13,
	_register_v1r0_sum = 14,
	_register_ef_product = 15,
	REGISTER_COUNT = 16,
};

static float input_map(float value, unsigned long mapping)
{
	switch (mapping)
	{
	case 0x00: return value > 0.0f ? value : 0.0f;
	case 0x20: return 1.0f - clamp01(value);
	case 0x40: return 2.0f * (value > 0.0f ? value : 0.0f) - 1.0f;
	case 0x60: return 1.0f - 2.0f * (value > 0.0f ? value : 0.0f);
	case 0x80: return (value > 0.0f ? value : 0.0f) - 0.5f;
	case 0xa0: return 0.5f - (value > 0.0f ? value : 0.0f);
	case 0xc0: return value;
	default: return -value;
	}
}

/* one input byte of a combiner: three components (rgb) or one (alpha);
the mapping chosen once for them (it is the hot path of every vertex) */
static inline void combiner_input(float (*registers)[4], unsigned long input, BOOL alpha_portion, float *out)
{
	const float *source = registers[input & 0x0f];
	BOOL alpha_channel = (input & 0x10) != 0;
	float values[3];
	int count = alpha_portion ? 1 : 3, component;

	if (alpha_portion)
		values[0] = alpha_channel ? source[3] : source[2];
	else if (alpha_channel)
		values[0] = values[1] = values[2] = source[3];
	else
	{
		values[0] = source[0];
		values[1] = source[1];
		values[2] = source[2];
	}
	switch (input & 0xe0)
	{
	case 0x00:
		for (component = 0; component < count; component++)
			out[component] = values[component] > 0.0f ? values[component] : 0.0f;
		break;
	case 0x20:
		for (component = 0; component < count; component++)
			out[component] = 1.0f - clamp01(values[component]);
		break;
	case 0xc0:
		for (component = 0; component < count; component++)
			out[component] = values[component];
		break;
	default:
		for (component = 0; component < count; component++)
			out[component] = input_map(values[component], input & 0xe0);
		break;
	}
}

static float output_map(float value, unsigned long flags)
{
	switch (flags & 0x38)
	{
	case 0x08: value -= 0.5f; break;
	case 0x10: value *= 2.0f; break;
	case 0x18: value = (value - 0.5f) * 2.0f; break;
	case 0x20: value *= 4.0f; break;
	case 0x30: value *= 0.5f; break;
	default: break;
	}
	return value < -1.0f ? -1.0f : value > 1.0f ? 1.0f : value;
}

static void combiner_stage(const DWORD *state, int stage, float (*registers)[4])
{
	DWORD combiner_count = state[D3DRS_PSCOMBINERCOUNT];
	BOOL mux_msb = (combiner_count & 0x100) != 0;
	float results[2][3][3]; /* portion, (AB, CD, SUM), component */
	int portion, component, count;

	for (portion = 0; portion < 2; portion++)
	{
		BOOL alpha = portion == 1;
		DWORD inputs = alpha ? state[D3DRS_PSALPHAINPUTS0 + stage] : state[D3DRS_PSRGBINPUTS0 + stage];
		DWORD outputs = alpha ? state[D3DRS_PSALPHAOUTPUTS0 + stage] : state[D3DRS_PSRGBOUTPUTS0 + stage];
		unsigned long flags = outputs >> 12;
		float a[3], b[3], c[3], d[3], ab[3], cd[3], sum[3];
		BOOL mux_cd;

		combiner_input(registers, (inputs >> 24) & 0xff, alpha, a);
		combiner_input(registers, (inputs >> 16) & 0xff, alpha, b);
		combiner_input(registers, (inputs >> 8) & 0xff, alpha, c);
		combiner_input(registers, inputs & 0xff, alpha, d);
		count = alpha ? 1 : 3;
		for (component = 0; component < count; component++)
		{
			ab[component] = a[component] * b[component];
			cd[component] = c[component] * d[component];
		}
		if (!alpha && (flags & 0x02))
			ab[0] = ab[1] = ab[2] = a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
		if (!alpha && (flags & 0x01))
			cd[0] = cd[1] = cd[2] = c[0] * d[0] + c[1] * d[1] + c[2] * d[2];
		mux_cd = mux_msb ? registers[_register_r0][3] >= 0.5f :
			(((int)(registers[_register_r0][3] * 255.0f + 0.5f)) & 1) != 0;
		for (component = 0; component < count; component++)
		{
			sum[component] = (flags & 0x04) ? (mux_cd ? cd[component] : ab[component]) : ab[component] + cd[component];
			results[portion][0][component] = output_map(ab[component], flags);
			results[portion][1][component] = output_map(cd[component], flags);
			results[portion][2][component] = output_map(sum[component], flags);
		}
	}

	/* written back only after both portions have read their inputs */
	for (portion = 0; portion < 2; portion++)
	{
		BOOL alpha = portion == 1;
		DWORD outputs = alpha ? state[D3DRS_PSALPHAOUTPUTS0 + stage] : state[D3DRS_PSRGBOUTPUTS0 + stage];
		unsigned long flags = outputs >> 12;
		unsigned long destinations[3] = { (outputs >> 4) & 0x0f, outputs & 0x0f, (outputs >> 8) & 0x0f };
		int which;

		for (which = 0; which < 3; which++)
		{
			unsigned long destination = destinations[which];

			if (destination < _register_v0 || destination == 6 || destination == 7 || destination > _register_r1)
				continue;
			if (alpha)
			{
				registers[destination][3] = results[1][which][0];
			}
			else
			{
				registers[destination][0] = results[0][which][0];
				registers[destination][1] = results[0][which][1];
				registers[destination][2] = results[0][which][2];
				if ((which == 0 && (flags & 0x80)) || (which == 1 && (flags & 0x40)))
					registers[destination][3] = results[0][which][2];
			}
		}
	}
}

/* A pixel shader's stages compiled once for a draw (combiners_compile), so
that each vertex runs them without decoding the render states: each input
as clamp(x, lo, hi) * scale + offset (its mapping), each output as
(x + bias) * scale clamped to [-1, 1]; the same arithmetic as
combiner_stage's, so the same results. Each stage also knows the registers
it reads and writes (combiners_run_lanes) */
struct combiner_operand
{
	unsigned char reg;
	/* 0 the color (or, of an alpha portion, blue), 1 alpha */
	unsigned char alpha_channel;
	float lo, hi, scale, offset;
};

struct combiner_portion
{
	struct combiner_operand inputs[4];
	unsigned char dot_ab, dot_cd, mux, ab_blue_to_alpha, cd_blue_to_alpha;
	/* AB, CD, SUM: a register, or 0 for none */
	unsigned char destinations[3];
	float bias, scale;
};

struct combiner_program
{
	int stage_count;
	BOOL mux_msb;
	struct combiner_portion portions[8][2];
	/* the registers each stage reads and writes, as bits of their color
	(blue among it) and of their alpha */
	unsigned reads_rgb[8], reads_alpha[8], written_rgb[8], written_alpha[8];
};

static void combiner_operand_compile(unsigned long input, struct combiner_operand *operand)
{
	static const float huge = 1.0e30f;

	operand->reg = (unsigned char)(input & 0x0f);
	operand->alpha_channel = (input & 0x10) != 0;
	operand->lo = 0.0f;
	operand->hi = huge;
	operand->scale = 1.0f;
	operand->offset = 0.0f;
	switch (input & 0xe0)
	{
	case 0x00: break;
	case 0x20: operand->hi = 1.0f; operand->scale = -1.0f; operand->offset = 1.0f; break;
	case 0x40: operand->scale = 2.0f; operand->offset = -1.0f; break;
	case 0x60: operand->scale = -2.0f; operand->offset = 1.0f; break;
	case 0x80: operand->offset = -0.5f; break;
	case 0xa0: operand->scale = -1.0f; operand->offset = 0.5f; break;
	case 0xc0: operand->lo = -huge; break;
	default: operand->lo = -huge; operand->scale = -1.0f; break;
	}
}

static void combiners_compile(const DWORD *state, struct combiner_program *program)
{
	DWORD combiner_count = state[D3DRS_PSCOMBINERCOUNT];
	int stage, portion, which;

	program->stage_count = (int)(combiner_count & 0xff) > 8 ? 8 : (int)(combiner_count & 0xff);
	program->mux_msb = (combiner_count & 0x100) != 0;
	for (stage = 0; stage < program->stage_count; stage++)
	{
		program->reads_rgb[stage] = program->reads_alpha[stage] = 0;
		program->written_rgb[stage] = program->written_alpha[stage] = 0;
		/* (each portion's AB/CD mux reads r0's alpha) */
		program->reads_alpha[stage] |= 1u << _register_r0;
		for (portion = 0; portion < 2; portion++)
		{
			struct combiner_portion *compiled = &program->portions[stage][portion];
			DWORD inputs = portion ? state[D3DRS_PSALPHAINPUTS0 + stage] : state[D3DRS_PSRGBINPUTS0 + stage];
			DWORD outputs = portion ? state[D3DRS_PSALPHAOUTPUTS0 + stage] : state[D3DRS_PSRGBOUTPUTS0 + stage];
			unsigned long flags = outputs >> 12;
			unsigned long destinations[3] = { (outputs >> 4) & 0x0f, outputs & 0x0f, (outputs >> 8) & 0x0f };

			for (which = 0; which < 4; which++)
			{
				unsigned long input = (inputs >> (24 - 8 * which)) & 0xff;

				combiner_operand_compile(input, &compiled->inputs[which]);
				if (input & 0x10)
					program->reads_alpha[stage] |= 1u << (input & 0x0f);
				else
					program->reads_rgb[stage] |= 1u << (input & 0x0f);
			}
			compiled->dot_ab = !portion && (flags & 0x02);
			compiled->dot_cd = !portion && (flags & 0x01);
			compiled->mux = (flags & 0x04) != 0;
			compiled->ab_blue_to_alpha = !portion && (flags & 0x80);
			compiled->cd_blue_to_alpha = !portion && (flags & 0x40);
			switch (flags & 0x38)
			{
			case 0x08: compiled->bias = -0.5f; compiled->scale = 1.0f; break;
			case 0x10: compiled->bias = 0.0f; compiled->scale = 2.0f; break;
			case 0x18: compiled->bias = -0.5f; compiled->scale = 2.0f; break;
			case 0x20: compiled->bias = 0.0f; compiled->scale = 4.0f; break;
			case 0x30: compiled->bias = 0.0f; compiled->scale = 0.5f; break;
			default: compiled->bias = 0.0f; compiled->scale = 1.0f; break;
			}
			for (which = 0; which < 3; which++)
			{
				unsigned long destination = destinations[which];

				if (destination < _register_v0 || destination == 6 || destination == 7 || destination > _register_r1)
					destination = 0;
				compiled->destinations[which] = (unsigned char)destination;
				if (!destination)
					continue;
				if (portion)
				{
					program->written_alpha[stage] |= 1u << destination;
				}
				else
				{
					program->written_rgb[stage] |= 1u << destination;
					if ((which == 0 && compiled->ab_blue_to_alpha) || (which == 1 && compiled->cd_blue_to_alpha))
						program->written_alpha[stage] |= 1u << destination;
				}
			}
		}
	}
}

static inline float combiner_operand_value(const struct combiner_operand *operand, float value)
{
	value = value < operand->lo ? operand->lo : value > operand->hi ? operand->hi : value;
	return value * operand->scale + operand->offset;
}

static inline float combiner_output_value(const struct combiner_portion *portion, float value)
{
	value = (value + portion->bias) * portion->scale;
	return value < -1.0f ? -1.0f : value > 1.0f ? 1.0f : value;
}

/* a compiled stage (combiner_stage's work) */
static void combiner_stage_compiled(const struct combiner_program *program, int stage, float (*registers)[4])
{
	const struct combiner_portion *rgb = &program->portions[stage][0], *alpha = &program->portions[stage][1];
	float a[3], b[3], c[3], d[3], ab[3], cd[3], rgb_results[3][3], alpha_results[3];
	float alpha_ab, alpha_cd, alpha_sum;
	float r0_alpha = registers[_register_r0][3];
	BOOL mux_cd = program->mux_msb ? r0_alpha >= 0.5f : (((int)(r0_alpha * 255.0f + 0.5f)) & 1) != 0;
	int component, which;

	{
		const struct combiner_operand *operands = rgb->inputs;
		float *values[4] = { a, b, c, d };

		for (which = 0; which < 4; which++)
		{
			const struct combiner_operand *operand = &operands[which];
			const float *source = registers[operand->reg];
			float *out = values[which];

			if (operand->alpha_channel)
			{
				out[0] = out[1] = out[2] = combiner_operand_value(operand, source[3]);
			}
			else
			{
				out[0] = combiner_operand_value(operand, source[0]);
				out[1] = combiner_operand_value(operand, source[1]);
				out[2] = combiner_operand_value(operand, source[2]);
			}
		}
	}
	for (component = 0; component < 3; component++)
	{
		ab[component] = a[component] * b[component];
		cd[component] = c[component] * d[component];
	}
	if (rgb->dot_ab)
		ab[0] = ab[1] = ab[2] = a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
	if (rgb->dot_cd)
		cd[0] = cd[1] = cd[2] = c[0] * d[0] + c[1] * d[1] + c[2] * d[2];
	for (component = 0; component < 3; component++)
	{
		float sum = rgb->mux ? (mux_cd ? cd[component] : ab[component]) : ab[component] + cd[component];

		rgb_results[0][component] = combiner_output_value(rgb, ab[component]);
		rgb_results[1][component] = combiner_output_value(rgb, cd[component]);
		rgb_results[2][component] = combiner_output_value(rgb, sum);
	}
	{
		float values[4];

		for (which = 0; which < 4; which++)
		{
			const struct combiner_operand *operand = &alpha->inputs[which];

			values[which] = combiner_operand_value(operand, registers[operand->reg][operand->alpha_channel ? 3 : 2]);
		}
		alpha_ab = values[0] * values[1];
		alpha_cd = values[2] * values[3];
		alpha_sum = alpha->mux ? (mux_cd ? alpha_cd : alpha_ab) : alpha_ab + alpha_cd;
		alpha_results[0] = combiner_output_value(alpha, alpha_ab);
		alpha_results[1] = combiner_output_value(alpha, alpha_cd);
		alpha_results[2] = combiner_output_value(alpha, alpha_sum);
	}

	/* written back only after both portions have read their inputs: the
	color portion's, then the alpha portion's */
	for (which = 0; which < 3; which++)
	{
		unsigned destination = rgb->destinations[which];

		if (!destination)
			continue;
		registers[destination][0] = rgb_results[which][0];
		registers[destination][1] = rgb_results[which][1];
		registers[destination][2] = rgb_results[which][2];
		if ((which == 0 && rgb->ab_blue_to_alpha) || (which == 1 && rgb->cd_blue_to_alpha))
			registers[destination][3] = rgb_results[which][2];
	}
	for (which = 0; which < 3; which++)
	{
		unsigned destination = alpha->destinations[which];

		if (destination)
			registers[destination][3] = alpha_results[which];
	}
}

static float final_input(float (*registers)[4], unsigned long input, int component)
{
	const float *source = registers[input & 0x0f];
	float value = clamp01(source[(input & 0x10) ? 3 : component]);

	return (input & 0x20) ? 1.0f - value : value;
}

/* the pixel shader's constant colors as floats: the eight stages' c0 and
c1, the final combiner's two, and the fog color; converted again only when
the render states change (they are read for every vertex) */
enum
{
	CONSTANT_COLOR_COUNT = 8 + 8 + 2 + 1,
};

/* (draw_prepare's count: the constants can't change within a draw, so
within one they are the last call's) */
static unsigned long draw_serial;

static const float (*constant_colors(const DWORD *state))[4]
{
	static DWORD words[CONSTANT_COLOR_COUNT];
	static float colors[CONSTANT_COLOR_COUNT][4];
	static BOOL valid;
	static unsigned long serial;
	DWORD current[CONSTANT_COLOR_COUNT];
	int index;

	if (valid && serial == draw_serial && state == D3D__RenderState)
		return (const float (*)[4])colors;
	serial = draw_serial;

	memcpy(current, &state[D3DRS_PSCONSTANT0_0], 8 * sizeof(DWORD));
	memcpy(current + 8, &state[D3DRS_PSCONSTANT1_0], 8 * sizeof(DWORD));
	current[16] = state[D3DRS_PSFINALCOMBINERCONSTANT0];
	current[17] = state[D3DRS_PSFINALCOMBINERCONSTANT1];
	current[18] = D3D__RenderState[D3DRS_FOGCOLOR];
	if (!valid || memcmp(current, words, sizeof(words)))
	{
		memcpy(words, current, sizeof(words));
		for (index = 0; index < CONSTANT_COLOR_COUNT; index++)
			color_to_vec4(words[index], colors[index]);
		colors[18][3] = 1.0f;
		valid = TRUE;
	}
	return (const float (*)[4])colors;
}

/* the combiners' registers before the first stage, for a vertex's colors and
the textures' texels */
static void combiners_setup(const float (*constants)[4], const float *v0, const float *v1,
	const float (*textures)[4], float (*registers)[4])
{
	memset(registers[_register_zero], 0, sizeof(registers[0]));
	memset(registers[6], 0, 2 * sizeof(registers[0]));
	memset(registers[_register_r0], 0, 4 * sizeof(registers[0]));
	memcpy(registers[_register_fog], constants[18], sizeof(registers[0]));
	memcpy(registers[_register_v0], v0, sizeof(registers[0]));
	memcpy(registers[_register_v1], v1, sizeof(registers[0]));
	memcpy(registers[_register_t0], textures, 4 * sizeof(registers[0]));
	registers[_register_r0][3] = textures[0][3];
}

/* a stage's constant registers */
static void combiners_stage_constants(const DWORD *state, const float (*constants)[4], int stage,
	float (*registers)[4])
{
	BOOL unique_c0 = (state[D3DRS_PSCOMBINERCOUNT] & 0x1000) != 0;
	BOOL unique_c1 = (state[D3DRS_PSCOMBINERCOUNT] & 0x10000) != 0;

	memcpy(registers[_register_c0], constants[unique_c0 ? stage : 0], sizeof(registers[0]));
	memcpy(registers[_register_c1], constants[8 + (unique_c1 ? stage : 0)], sizeof(registers[0]));
}

/* the final combiner, after the stages */
static void combiners_final(const DWORD *state, const float (*constants)[4], float (*registers)[4],
	float *result)
{
	DWORD final_abcd = state[D3DRS_PSFINALCOMBINERINPUTSABCD];
	DWORD final_efg = state[D3DRS_PSFINALCOMBINERINPUTSEFG];
	unsigned long settings = final_efg & 0xff;
	int component;

	if (final_abcd == 0 && final_efg == 0)
	{
		memcpy(result, registers[_register_r0], sizeof(registers[0]));
		return;
	}
	memcpy(registers[_register_c0], constants[16], sizeof(registers[0]));
	memcpy(registers[_register_c1], constants[17], sizeof(registers[0]));
	for (component = 0; component < 3; component++)
	{
		float v1_term = clamp01(registers[_register_v1][component]);
		float r0_term = clamp01(registers[_register_r0][component]);
		float sum = ((settings & 0x40) ? 1.0f - v1_term : v1_term) + ((settings & 0x20) ? 1.0f - r0_term : r0_term);

		registers[_register_ef_product][component] = final_input(registers, (final_efg >> 24) & 0xff, component) *
			final_input(registers, (final_efg >> 16) & 0xff, component);
		registers[_register_v1r0_sum][component] = (settings & 0x80) ? clamp01(sum) : sum;
	}
	registers[_register_ef_product][3] = registers[_register_v1r0_sum][3] = 0.0f;
	for (component = 0; component < 3; component++)
	{
		float a = final_input(registers, (final_abcd >> 24) & 0xff, component);
		float b = final_input(registers, (final_abcd >> 16) & 0xff, component);
		float c = final_input(registers, (final_abcd >> 8) & 0xff, component);
		float d = final_input(registers, final_abcd & 0xff, component);

		result[component] = a * b + (1.0f - a) * c + d;
	}
	/* G: blue or alpha, of the alpha portion */
	result[3] = final_input(registers, (final_efg >> 8) & 0xff, 2);
}

static unsigned long combiners_stage_count(const DWORD *state)
{
	unsigned long count = state[D3DRS_PSCOMBINERCOUNT] & 0xff;

	return count > 8 ? 8 : count;
}

/* the pixel shader's color for a vertex's colors and the textures' texels */
static void combiners_run(const DWORD *state, const float *v0, const float *v1, const float (*textures)[4],
	float *result)
{
	float registers[REGISTER_COUNT][4];
	const float (*constants)[4] = constant_colors(state);
	unsigned long combiner_count = combiners_stage_count(state);
	int stage;

	combiners_setup(constants, v0, v1, textures, registers);
	for (stage = 0; stage < (int)combiner_count; stage++)
	{
		combiners_stage_constants(state, constants, stage, registers);
		combiner_stage(state, stage, registers);
	}
	combiners_final(state, constants, registers, result);
}

/* the combiners' results for the texels with stage `varied` as the PVR's
texture would vary them (vertex_shade): lane 0 its color black, lane 1
white, both of the alpha `textures[varied]` holds (the texture's at the
vertex: the structure's base map blends its detail maps by it), and lane 2
(when `lanes` is 3) white and opaque, for a draw whose alpha is the
texture's. The same as a run for each, but the lanes share each stage
that reads nothing that differs between them yet (a stage before the
varied texture is read, or one of the vertex colors alone), which runs
once and is copied */
static void combiners_run_lanes(const struct combiner_program *program, const DWORD *state, const float *v0,
	const float *v1, const float (*textures)[4], int varied, int lanes, float (*results)[4])
{
	float registers[3][REGISTER_COUNT][4];
	const float (*constants)[4] = constant_colors(state);
	float alpha = textures[varied][3];
	unsigned dirty_rgb = 1u << (_register_t0 + varied), dirty_alpha = 0;
	int stage, lane;

	combiners_setup(constants, v0, v1, textures, registers[0]);
	for (lane = 1; lane < lanes; lane++)
		memcpy(registers[lane], registers[0], sizeof(registers[0]));
	for (lane = 0; lane < lanes; lane++)
	{
		float *texel = registers[lane][_register_t0 + varied];

		texel[0] = texel[1] = texel[2] = lane ? 1.0f : 0.0f;
		texel[3] = lane == 2 ? 1.0f : alpha;
		registers[lane][_register_r0][3] = registers[lane][_register_t0][3];
	}
	if (lanes == 3 && alpha != 1.0f)
	{
		dirty_alpha = 1u << (_register_t0 + varied);
		if (varied == 0)
			dirty_alpha |= 1u << _register_r0;
	}
	for (stage = 0; stage < program->stage_count; stage++)
	{
		unsigned written_rgb = program->written_rgb[stage], written_alpha = program->written_alpha[stage];

		combiners_stage_constants(state, constants, stage, registers[0]);
		combiner_stage_compiled(program, stage, registers[0]);
		if ((program->reads_rgb[stage] & dirty_rgb) || (program->reads_alpha[stage] & dirty_alpha))
		{
			for (lane = 1; lane < lanes; lane++)
			{
				combiners_stage_constants(state, constants, stage, registers[lane]);
				combiner_stage_compiled(program, stage, registers[lane]);
			}
			dirty_rgb |= written_rgb;
			dirty_alpha |= written_alpha;
		}
		else
		{
			unsigned reg;

			for (lane = 1; lane < lanes; lane++)
			{
				for (reg = _register_v0; reg <= _register_r1; reg++)
				{
					if (written_rgb & (1u << reg))
					{
						registers[lane][reg][0] = registers[0][reg][0];
						registers[lane][reg][1] = registers[0][reg][1];
						registers[lane][reg][2] = registers[0][reg][2];
					}
					if (written_alpha & (1u << reg))
						registers[lane][reg][3] = registers[0][reg][3];
				}
			}
			dirty_rgb &= ~written_rgb;
			dirty_alpha &= ~written_alpha;
		}
	}
	for (lane = 0; lane < lanes; lane++)
		combiners_final(state, constants, registers[lane], results[lane]);
}

/* a draw of no texture's colors: combiners_run, compiled */
static void combiners_run_compiled(const struct combiner_program *program, const DWORD *state, const float *v0,
	const float *v1, const float (*textures)[4], float *result)
{
	float registers[REGISTER_COUNT][4];
	const float (*constants)[4] = constant_colors(state);
	int stage;

	combiners_setup(constants, v0, v1, textures, registers);
	for (stage = 0; stage < program->stage_count; stage++)
	{
		combiners_stage_constants(state, constants, stage, registers);
		combiner_stage_compiled(program, stage, registers);
	}
	combiners_final(state, constants, registers, result);
}


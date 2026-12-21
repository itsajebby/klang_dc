/*
DC_XBOX_MATERIALS.C

(Kept for reference since phase 3, not built: the console no longer
compiles pixel shaders, the project plan D1. The converter builds the compiler's
input from each shader tag instead: convert_map/materials.py.)

The material compiler's input from the Direct3D device's state
(dc_materials.h): the pixel shader render states, the framebuffer's
blending, alpha test and color writes, and the texture stages' alpha kill,
as dc_xbox_pvr.c holds them in D3D__RenderState and D3D__TextureState. A
dc_xbox_* unit: it builds with the XDK stand-ins, which dc_materials.c (plain
C, also built on the host) never includes.
*/

#include "xgpu.h"
#include "dc_materials.h"

#include <string.h>

static unsigned char blend_factor(DWORD blend)
{
	switch (blend)
	{
	case D3DBLEND_ZERO: return DC_MATERIAL_BLEND_ZERO;
	case D3DBLEND_ONE: return DC_MATERIAL_BLEND_ONE;
	case D3DBLEND_SRCCOLOR: return DC_MATERIAL_BLEND_SOURCE_COLOR;
	case D3DBLEND_INVSRCCOLOR: return DC_MATERIAL_BLEND_INVERSE_SOURCE_COLOR;
	case D3DBLEND_SRCALPHA: return DC_MATERIAL_BLEND_SOURCE_ALPHA;
	case D3DBLEND_INVSRCALPHA: return DC_MATERIAL_BLEND_INVERSE_SOURCE_ALPHA;
	case D3DBLEND_DESTALPHA: return DC_MATERIAL_BLEND_DESTINATION_ALPHA;
	case D3DBLEND_INVDESTALPHA: return DC_MATERIAL_BLEND_INVERSE_DESTINATION_ALPHA;
	case D3DBLEND_DESTCOLOR: return DC_MATERIAL_BLEND_DESTINATION_COLOR;
	case D3DBLEND_INVDESTCOLOR: return DC_MATERIAL_BLEND_INVERSE_DESTINATION_COLOR;
	case D3DBLEND_SRCALPHASAT: return DC_MATERIAL_BLEND_SOURCE_ALPHA_SATURATE;
	case D3DBLEND_CONSTANTCOLOR: return DC_MATERIAL_BLEND_CONSTANT_COLOR;
	case D3DBLEND_INVCONSTANTCOLOR: return DC_MATERIAL_BLEND_INVERSE_CONSTANT_COLOR;
	case D3DBLEND_CONSTANTALPHA: return DC_MATERIAL_BLEND_CONSTANT_ALPHA;
	case D3DBLEND_INVCONSTANTALPHA: return DC_MATERIAL_BLEND_INVERSE_CONSTANT_ALPHA;
	default: return DC_MATERIAL_BLEND_ONE;
	}
}

static unsigned char blend_operation(DWORD operation)
{
	switch (operation)
	{
	case D3DBLENDOP_SUBTRACT: return DC_MATERIAL_BLEND_OPERATION_SUBTRACT;
	case D3DBLENDOP_REVSUBTRACT: return DC_MATERIAL_BLEND_OPERATION_REVERSE_SUBTRACT;
	case D3DBLENDOP_MIN: return DC_MATERIAL_BLEND_OPERATION_MIN;
	case D3DBLENDOP_MAX: return DC_MATERIAL_BLEND_OPERATION_MAX;
	default: return DC_MATERIAL_BLEND_OPERATION_ADD;
	}
}

const struct dc_material_recipe *dc_xbox_material_compile(const unsigned char *texture_bound, unsigned long flags)
{
	return dc_xbox_material_compile_detailed(texture_bound, NULL, flags);
}

const struct dc_material_recipe *dc_xbox_material_compile_detailed(const unsigned char *texture_bound,
	const unsigned char *texture_detail, unsigned long flags)
{
	return dc_xbox_material_compile_known(texture_bound, texture_detail, NULL, NULL, flags);
}

const struct dc_material_recipe *dc_xbox_material_compile_known(const unsigned char *texture_bound,
	const unsigned char *texture_detail, const unsigned char *texture_opaque, const unsigned char *texture_white,
	unsigned long flags)
{
	return dc_xbox_material_compile_staged(texture_bound, texture_detail, texture_opaque, texture_white, -1, flags);
}

const struct dc_material_recipe *dc_xbox_material_compile_staged(const unsigned char *texture_bound,
	const unsigned char *texture_detail, const unsigned char *texture_opaque, const unsigned char *texture_white,
	int pixel_stage, unsigned long flags)
{
	static struct dc_material_input input;
	const DWORD *state = D3D__RenderState;
	DWORD writes = state[D3DRS_COLORWRITEENABLE];
	int index;

	/* (all of it: the compiler's cache hashes the whole structure) */
	memset(&input, 0, sizeof(input));
	for (index = 0; index < 8; index++)
	{
		input.alpha_inputs[index] = (uint32_t)state[D3DRS_PSALPHAINPUTS0 + index];
		input.alpha_outputs[index] = (uint32_t)state[D3DRS_PSALPHAOUTPUTS0 + index];
		input.rgb_inputs[index] = (uint32_t)state[D3DRS_PSRGBINPUTS0 + index];
		input.rgb_outputs[index] = (uint32_t)state[D3DRS_PSRGBOUTPUTS0 + index];
		input.constant_0[index] = (uint32_t)state[D3DRS_PSCONSTANT0_0 + index];
		input.constant_1[index] = (uint32_t)state[D3DRS_PSCONSTANT1_0 + index];
	}
	input.final_combiner_inputs_abcd = (uint32_t)state[D3DRS_PSFINALCOMBINERINPUTSABCD];
	input.final_combiner_inputs_efg = (uint32_t)state[D3DRS_PSFINALCOMBINERINPUTSEFG];
	input.final_combiner_constant_0 = (uint32_t)state[D3DRS_PSFINALCOMBINERCONSTANT0];
	input.final_combiner_constant_1 = (uint32_t)state[D3DRS_PSFINALCOMBINERCONSTANT1];
	input.combiner_count = (uint32_t)state[D3DRS_PSCOMBINERCOUNT];
	input.texture_modes = (uint32_t)state[D3DRS_PSTEXTUREMODES];
	input.dot_mapping = (uint32_t)state[D3DRS_PSDOTMAPPING];
	input.input_texture = (uint32_t)state[D3DRS_PSINPUTTEXTURE];
	input.compare_mode = (uint32_t)state[D3DRS_PSCOMPAREMODE];
	input.fog_color = (uint32_t)state[D3DRS_FOGCOLOR];

	input.blend_enable = state[D3DRS_ALPHABLENDENABLE] != 0;
	input.source_blend = blend_factor(state[D3DRS_SRCBLEND]);
	input.destination_blend = blend_factor(state[D3DRS_DESTBLEND]);
	input.blend_operation = blend_operation(state[D3DRS_BLENDOP]);
	input.blend_color = (uint32_t)state[D3DRS_BLENDCOLOR];
	input.alpha_test = state[D3DRS_ALPHATESTENABLE] && state[D3DRS_ALPHAFUNC] != D3DCMP_ALWAYS;
	input.alpha_reference = (unsigned char)(state[D3DRS_ALPHAREF] & 0xff);
	input.color_write = (unsigned char)(((writes & D3DCOLORWRITEENABLE_BLUE) ? 0x01 : 0) |
		((writes & D3DCOLORWRITEENABLE_GREEN) ? 0x02 : 0) | ((writes & D3DCOLORWRITEENABLE_RED) ? 0x04 : 0) |
		((writes & D3DCOLORWRITEENABLE_ALPHA) ? 0x08 : 0));
	for (index = 0; index < 4; index++)
	{
		input.texture_bound[index] = texture_bound[index] != 0;
		input.texture_detail[index] = texture_detail ? texture_detail[index] : 0;
		input.alpha_kill[index] = D3D__TextureState[index][D3DTSS_ALPHAKILL] == D3DTALPHAKILL_ENABLE;
		input.texture_opaque[index] = texture_opaque ? texture_opaque[index] != 0 : 0;
		input.texture_white[index] = texture_white ? texture_white[index] != 0 : 0;
	}
	input.pixel_stage = (unsigned char)(pixel_stage >= 0 && pixel_stage < 4 ? pixel_stage + 1 : 0);
	input.flags = flags;
	return dc_material_compile(&input);
}

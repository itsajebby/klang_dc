/*
RASTERIZER_XBOX_TRANSPARENT_GEOMETRY.C

symbols in this file:
00163B40 01b0:
	_code_00163b40 (0000)
00163CF0 0050:
	_code_00163cf0 (0000)
00163D40 0020:
	_IDirect3DDevice8_CreateVertexBuffer@24 (0000)
00163D60 0180:
	_rasterizer_transparent_geometry_group_draw__internal (0000)
00163EE0 0220:
	_code_00163ee0 (0000)
00164100 0060:
	_code_00164100 (0000)
00164160 0010:
	_code_00164160 (0000)
00164170 0010:
	_code_00164170 (0000)
00164180 0010:
	_IDirect3DDevice8_BeginVisibilityTest@4 (0000)
00164190 0010:
	_IDirect3DDevice8_EndVisibilityTest@8 (0000)
001641A0 0010:
	_IDirect3DDevice8_GetVisibilityTestResult@16 (0000)
001641B0 0010:
	_D3DVertexBuffer_Unlock@4 (0000)
001641C0 0010:
	_IDirect3DVertexBuffer8_Release@4 (0000)
001641D0 0020:
	_IDirect3DVertexBuffer8_Lock@20 (0000)
001641F0 0010:
	_IDirect3DVertexBuffer8_Unlock@4 (0000)
00164200 01b0:
	_rasterizer_transparent_geometry_groups_end (0000)
001643B0 0030:
	_subtract_vectors4d (0000)
001643E0 0040:
	_offset_vector4d (0000)
00164420 00f0:
	_rasterizer_transparent_geometry_initialize_aux_buffer (0000)
00164510 0020:
	_rasterizer_transparent_geometry_dispose_aux_buffer (0000)
00164530 0030:
	_rasterizer_transparent_geometry_groups_begin (0000)
00164560 3b10:
	_rasterizer_transparent_geometry_group_draw (0000)
00292CF0 0030:
	??_C@_0DA@COBMAJBI@group?9?$DOtriangle_count?$DN?$DNvertices_@ (0000)
00292D20 000e:
	??_C@_0O@MKIGFILJ@?$CBhas_lightmap?$AA@ (0000)
00292D30 0046:
	??_C@_0EG@MGBFGMKK@c?3?2halo?2SOURCE?2rasterizer?2xbox?2r@ (0000)
00292D78 003e:
	??_C@_0DO@HNCJICHK@?$CD?$CD?$CD?5ERROR?5rasterizer_transparent@ (0000)
00292DB8 0006:
	??_C@_05IDMOFOMC@?$CF?402f?$AA@ (0000)
00292DC0 0003:
	??_C@_02FLHDKHAB@hr?$AA@ (0000)
00292DC4 003d:
	??_C@_0DN@KFMAMEG@IDirect3DDevice8_EndVisibilityTe@ (0000)
00292E04 002d:
	??_C@_0CN@MKPFLBON@?$CD?$CD?$CD?5ERROR?5failed?5to?5allocate?5tex@ (0000)
00292E38 00bb:
	??_C@_0LL@MPPGICGO@IDirect3DVertexBuffer8_Lock?$CIrast@ (0000)
00292EF8 00f7:
	??_C@_0PH@NENLLNM@IDirect3DDevice8_CreateVertexBuf@ (0000)
00292FF0 003c:
	??_C@_0DM@KCHMKPAC@?$CD?$CD?$CD?5ERROR?5rasterizer_transparent@ (0000)
0029302C 0007:
	??_C@_06GACNCAPN@?$CBdirty?$AA@ (0000)
00293034 0022:
	??_C@_0CC@BMOKPLKC@?$CD?$CD?$CD?5ERROR?5unsupported?5shader?5typ@ (0000)
00293058 005a:
	??_C@_0FK@JJJJNNKB@reflection_type?$DO?$DN0?5?$CG?$CG?5reflection@ (0000)
002930B4 003b:
	??_C@_0DL@EGPBHLCN@type?$DO?$DN0?5?$CG?$CG?5type?$DMNUMBER_OF_SHADER@ (0000)
002930F0 00c2:
	??_C@_0MC@HFAHGKIF@?$CBTEST_FLAG?$CIshader_transparent_ch@ (0000)
002931B4 003b:
	??_C@_0DL@BJELFOGH@constant_color0?4blue?5?$DO?$DN0?40f?5?$CG?$CG?5c@ (0000)
002931F0 003b:
	??_C@_0DL@HNJBBLJI@constant_color0?4green?$DO?$DN0?40f?5?$CG?$CG?5c@ (0000)
0029322C 0039:
	??_C@_0DJ@EMPIAIDC@constant_color0?4red?5?$DO?$DN0?40f?5?$CG?$CG?5co@ (0000)
00293268 002e:
	??_C@_0CO@NNMDDBLI@stage?9?$DOconstant_color0_animation@ (0000)
00293298 002c:
	??_C@_0CM@NLPJEHHH@?$CD?$CD?$CD?5ERROR?5unsupported?5framebuffe@ (0000)
002932C8 0094:
	??_C@_0JE@HDBOEKDA@IDirect3DDevice8_SetVertexShader@ (0000)
00293360 0091:
	??_C@_0JB@BKNCAMGA@IDirect3DDevice8_SetVertexShader@ (0000)
002933F4 003b:
	??_C@_0DL@NHKIEDLC@type?$DO?$DN0?5?$CG?$CG?5type?$DMNUMBER_OF_SHADER@ (0000)
00293430 00c2:
	??_C@_0MC@PDFLODDB@?$CBTEST_FLAG?$CIshader_transparent_ge@ (0000)
002934F8 007d:
	??_C@_0HN@NGBJCHJM@IDirect3DDevice8_SetStreamSource@ (0000)
00293578 0091:
	??_C@_0JB@KCBKPHDD@IDirect3DDevice8_SetVertexShader@ (0000)
0029360C 0004:
	__real@4b7fffff (0000)
00293610 0004:
	__real@7149f2ca (0000)
00293618 0076:
	??_C@_0HG@HBDJNJMC@IDirect3DDevice8_SetVertexShader@ (0000)
00293690 0091:
	??_C@_0JB@JFCPBDMI@IDirect3DDevice8_SetVertexShader@ (0000)
00293724 003d:
	??_C@_0DN@FLJIIOKP@?$CD?$CD?$CD?5ERROR?5unsupported?5model?5effe@ (0000)
00293764 0006:
	??_C@_05ICAMDEPF@?$CF?403f?$AA@ (0000)
0029376C 0027:
	??_C@_0CH@EGNMKNCN@color?4blue?5?$DO?$DN0?40f?5?$CG?$CG?5color?4blue?5@ (0000)
00293794 0027:
	??_C@_0CH@MEAOFMIG@color?4green?$DO?$DN0?40f?5?$CG?$CG?5color?4green@ (0000)
002937BC 0025:
	??_C@_0CF@PKCJOKKO@color?4red?5?$DO?$DN0?40f?5?$CG?$CG?5color?4red?5?$DM?$DN@ (0000)
002937E4 0004:
	__real@3e3851ec (0000)
002937E8 0027:
	??_C@_0CH@FDCPMIOG@vertex_shader_table?$FLvertex_type?$FN@ (0000)
00293810 0040:
	??_C@_0EA@EGBNPDLH@vertex_type?$DO?$DN0?5?$CG?$CG?5vertex_type?$DMNU@ (0000)
004662D8 0010:
	_rasterizer_xbox_transparent_geometry_globals (0000)
*/

/* ---------- headers */

#include "cseries.h"
#include "cseries/errors.h"
#include "main/main.h"
void halo_dc_print_queue(const char *format, ...); /* port: dc_bench.c (phase DH's DPQ) */
#include "real_math.h"
#include "rasterizer/rasterizer.h"
#include "rasterizer/rasterizer_console_vars.h"
#include "rasterizer/rasterizer_active_camouflage.h"
#include "rasterizer/rasterizer_geometry.h"
/* port: vertex layouts for conservative world-space model bounds. */
#include "rasterizer/rasterizer_model_types.h"
/* port: use the model's node limit when validating skinning. */
#include "models/model_definitions.h"
#include "rasterizer/rasterizer_transparent_geometry.h"
#include "rasterizer/xbox/rasterizer_xbox_internal.h"
#include "render/render.h"
#include "render/render_debug.h"
#include "shaders/shader_definitions.h"
#include "shaders/shaders.h"
#include "rasterizer/xbox/rasterizer_xbox_draw_primitives.h"
#include "rasterizer/common/rasterizer_common.h"
#include "text/draw_string.h"
#include "interface/hud.h"
#include "interface/hud_definitions.h"
#include "interface/hud_draw.h"
#include "bitmaps/bitmap_color_conversion.h"
#include "bitmaps/bitmap_group.h"
#include "effects/decals.h"
#include "game/game_globals.h"
#include "math/periodic_functions.h"
#include "tag_files/tag_groups.h"

/* January retains the stock XDK D3DINLINE out-of-line wrappers emitted by
 * the real device calls below. Keep the stock definitions intact. */
#include <xtl.h>
#include "interface/progress_bar_internal.h"
#ifdef HALO_DREAMCAST
/* port: the native paths' material types (dreamcast/src/dc_xbox_native.c) */
#include "dc_xbox_native.h"
#endif
#if defined(HALO_DC_FP_SCREEN) || defined(HALO_DC_FP_SCREEN_AB) || defined(HALO_DC_FP_STENCIL) || \
	defined(HALO_DC_FP_STENCIL_AB)
/* port: (phase N67's TF, build.py --fp-screen) DC_FP_SCREEN; (--fp-stencil) DC_FP_STENCIL */
#include "dc_bench.h"
#endif
#if defined(HALO_DC_TRANSPARENT_SHORT) || defined(HALO_DC_TRANSPARENT_SHORT_AB) || \
	defined(HALO_DC_TRANSPARENT_SHORT_CHECK) || defined(HALO_DC_TRANSPARENT_SHORT_PARITY)
/* port: (phase N74, build.py --transparent-short) DC_TRANSPARENT_SHORT */
#include "dc_bench.h"
#endif
#ifdef HALO_DC_SMALL_GLASS_PASS
/* port: (phase SGP, build.py --small-glass-pass) DC_SMALL_GLASS_BUILT; its print's material entries */
#include "dc_bench.h"
#include "dc_material_types.h"
#endif
#include "rasterizer/xbox/rasterizer_xbox.h"
#include "rasterizer/xbox/rasterizer_xbox_pixel_shader.h"
#include "rasterizer/xbox/rasterizer_xbox_plasma_energy.h"
#include "rasterizer/xbox/rasterizer_xbox_water.h"
#include "rasterizer/xbox/shader_transparent_chicago_preprocessor.h"

#ifdef HALO_DC_SETUP_ONCE
/* port: (phase N35, --setup-once-a-frame: a prototype) a map's texture
animation kept for the frame: each view evaluated each transparent item's
again, with the same inputs (the game's time, the item's function values,
its scales and offsets: nothing of the camera). A slot an animation, by
its address; kept with every input it reads, word for word, so a later
view's whose inputs are the same takes its transforms.
--setup-once-check evaluates again and compares */
#define ANIMATION_SLOTS 64

unsigned long dc_pvr_frames(void); /* dc_pvr.c */
#if defined(HALO_DC_SMALL_WINS_4_AB)
#include "dc_bench.h"
#define SETUP_ONCE_ON (DC_AB3(DC_AB3_SETUP_ONCE) != 0)
#elif defined(HALO_DC_SETUP_ONCE_AB)
extern int dc_setup_once_on; /* dc_xbox_pvr.c: odd frames on */
#define SETUP_ONCE_ON dc_setup_once_on
#else
#define SETUP_ONCE_ON 1
#endif

static struct
{
	struct
	{
		struct shader_texture_animation const *animation;
		unsigned long frame;
		real inputs[9];
		real_vector4d u, v;
		unsigned long pad[5];
	} slots[ANIMATION_SLOTS] __attribute__((aligned(32)));
	unsigned long hits, misses, wrong, told;
} animation_kept;

static void animation_kept_evaluate(
	struct shader_texture_animation const *texture_animation,
	struct render_animation const *render_animation,
	real u_scale,
	real v_scale,
	real u_offset,
	real v_offset,
	real r_offset,
	real time_value,
	real_vector4d *u_transform_reference,
	real_vector4d *v_transform_reference)
{
	unsigned long slot = ((unsigned long)texture_animation >> 2 ^ (unsigned long)texture_animation >> 9) &
		(ANIMATION_SLOTS - 1), frame = dc_pvr_frames(), index;
	real inputs[9];
	unsigned long const *a = (unsigned long const *)inputs, *b = (unsigned long const *)animation_kept.slots[slot].inputs;

	if (!SETUP_ONCE_ON)
	{
		shader_texture_animation_evaluate(texture_animation, render_animation, u_scale, v_scale, u_offset, v_offset,
			r_offset, time_value, u_transform_reference, v_transform_reference);
		return;
	}
	/* (the function values it reads, as it reads them: 1 for none) */
	inputs[0] = render_animation && texture_animation->u_source ?
		render_animation->values[texture_animation->u_source - 1] : 1.0f;
	inputs[1] = render_animation && texture_animation->v_source ?
		render_animation->values[texture_animation->v_source - 1] : 1.0f;
	inputs[2] = render_animation && texture_animation->r_source ?
		render_animation->values[texture_animation->r_source - 1] : 1.0f;
	inputs[3] = u_scale;
	inputs[4] = v_scale;
	inputs[5] = u_offset;
	inputs[6] = v_offset;
	inputs[7] = r_offset;
	inputs[8] = time_value;
	if (animation_kept.slots[slot].animation == texture_animation && animation_kept.slots[slot].frame == frame)
	{
		for (index = 0; index < 9 && a[index] == b[index]; index++)
			;
		if (index == 9)
		{
			animation_kept.hits++;
#ifdef HALO_DC_SETUP_ONCE_CHECK
			shader_texture_animation_evaluate(texture_animation, render_animation, u_scale, v_scale, u_offset, v_offset,
				r_offset, time_value, u_transform_reference, v_transform_reference);
			if ((memcmp(u_transform_reference, &animation_kept.slots[slot].u, sizeof(real_vector4d)) ||
				memcmp(v_transform_reference, &animation_kept.slots[slot].v, sizeof(real_vector4d))) &&
				animation_kept.wrong++ < 8)
			{
				printf("halo: setup once: a kept texture animation differs (%p)\n", (void const *)texture_animation);
			}
#endif
			*u_transform_reference = animation_kept.slots[slot].u;
			*v_transform_reference = animation_kept.slots[slot].v;
			return;
		}
	}
	animation_kept.misses++;
	if (animation_kept.told != frame)
	{
		animation_kept.told = frame;
		if (frame % 300 == 0)
			halo_dc_print_queue("halo: setup once: texture animations %lu kept, %lu evaluated (%lu wrong)\n", animation_kept.hits,
				animation_kept.misses, animation_kept.wrong);
	}
	shader_texture_animation_evaluate(texture_animation, render_animation, u_scale, v_scale, u_offset, v_offset,
		r_offset, time_value, u_transform_reference, v_transform_reference);
	animation_kept.slots[slot].animation = texture_animation;
	animation_kept.slots[slot].frame = frame;
	memcpy(animation_kept.slots[slot].inputs, inputs, sizeof(inputs));
	animation_kept.slots[slot].u = *u_transform_reference;
	animation_kept.slots[slot].v = *v_transform_reference;
}
#define shader_texture_animation_evaluate animation_kept_evaluate
#endif

/* ---------- constants */

enum
{
	RASTERIZER_TRANSPARENT_GEOMETRY_TEXCOORD_STREAM_SIZE = 8192,
	RASTERIZER_STATIC_BUFFER_USAGE = D3DUSAGE_WRITEONLY,
	RASTERIZER_STATIC_BUFFER_POOL = D3DPOOL_MANAGED,
	RASTERIZER_TRANSPARENT_GEOMETRY_VISIBILITY_TEST_INDEX = 0xfff,
};

enum
{
	_rasterizer_geometry_no_sort_bit = 0,
	_rasterizer_geometry_no_queue_bit,
	_rasterizer_geometry_no_fog_bit,
	_rasterizer_geometry_no_zbuffer_bit,
	_rasterizer_geometry_sky_bit,
	_rasterizer_geometry_viewspace_bit,
	_rasterizer_geometry_atmospheric_fog_but_no_planar_fog_bit,
	_rasterizer_geometry_first_person_bit,
	_rasterizer_geometry_parts_define_local_nodes_bit,
	NUMBER_OF_RASTERIZER_GEOMETRY_FLAGS
};

enum
{
	_shader_type_screen = 0,
	_shader_type_effect,
	_shader_type_decal,
	_shader_type_environment,
	_shader_type_model,
	_shader_type_transparent_generic,
	_shader_type_transparent_chicago,
	_shader_type_transparent_water,
	_shader_type_transparent_glass,
	_shader_type_transparent_meter,
	_shader_type_transparent_plasma,
	NUMBER_OF_SHADER_TYPES
};

enum
{
	_shader_effect_uses_nonlinear_tint_bit = 1,
	_shader_effect_flags_dont_overdraw_first_person_weapon_bit,
};

enum
{
	_shader_effect_map_point_sampled_bit = 0,
	_shader_effect_map_u_clamp_bit,
	_shader_effect_map_v_clamp_bit,
};

enum
{
	_shader_effect_secondary_map_anchor_zsprite = 2,
};

enum
{
	_render_model_effect_type_none = 0,
	_render_model_effect_type_active_camouflage,
	_render_model_effect_type_cortana,
	NUMBER_OF_RENDER_MODEL_EFFECT_TYPES
};

enum
{
	RASTERIZER_STENCIL_MODE_NONE = 0,
	RASTERIZER_STENCIL_MODE_REJECT = 2,
	RASTERIZER_STENCIL_MODE_ACCEPT = 3,
};

enum
{
	RASTERIZER_TRANSPARENT_GEOMETRY_MAXIMUM_PASSES = 2,
	RASTERIZER_TRANSPARENT_GEOMETRY_ALL_GROUPS_INDEX = 1000,
	RASTERIZER_TRANSPARENT_GEOMETRY_CAMERA_CONSTANT_INDEX = 88,
};

enum
{
	VSH_CONSTANTS__TEXSCALE_OFFSET = -0x54,
	VSH_CONSTANTS__TEXSCALE_COUNT = 3,
	VSH_CONSTANTS__TEXANIM_OFFSET = -0x51,
	VSH_CONSTANTS__TEXANIM_COUNT = 8,
	VSH_CONSTANTS__INVERSE_OFFSET = 0x58,
	VSH_CONSTANTS__INVERSE_COUNT = 3,
	VSH_CONSTANTS__ZSPRITE_OFFSET = -0x3F,
	VSH_CONSTANTS__ZSPRITE_COUNT = 2,
};

enum
{
	NUMBER_OF_SHADER_TRANSPARENT_MAPS = 4
};

enum
{
	/* port: the stages a generic shader has room for, one combiner of the 8
	kept for the fog stage after them (the tag's own maximum; retail has 7 at
	most) */
	MAXIMUM_SHADER_TRANSPARENT_GENERIC_STAGES = 7,
	/* port: how deep extra layers may nest (a map's layer can name its own
	shader, which never ended); retail's layers have no layers of their own */
	MAXIMUM_TRANSPARENT_GEOMETRY_LAYER_DEPTH = 4
};

enum
{
	_shader_radiosity_FILTHY_transparent_lit_bit = 2
};

enum
{
	_shader_transparent_generic_type_2d_map = 0,
	NUMBER_OF_SHADER_TRANSPARENT_GENERIC_TYPES = 4
};

enum
{
	_shader_transparent_chicago_type_2d_map = 0,
	NUMBER_OF_SHADER_TRANSPARENT_CHICAGO_TYPES = 4
};

enum
{
	_shader_transparent_map_flag_unfiltered_bit = 0,
	_shader_transparent_map_flag_u_clamped_bit,
	_shader_transparent_map_flag_v_clamped_bit,
};

enum
{
	_shader_transparent_chicago_map_flag_u_clamped_bit = 2,
	_shader_transparent_chicago_map_flag_v_clamped_bit = 3,
};

enum
{
	_shader_transparent_flag_alpha_tested_bit = 0,
	_shader_transparent_flag_decal_bit,
	_shader_transparent_flag_two_sided_bit,
	_shader_transparent_flag_first_map_is_in_screenspace_bit,
	_shader_transparent_flag_draw_before_water_bit,
	_shader_transparent_flag_ignore_effect_bit,
	_shader_transparent_flag_scale_first_map_with_distance_bit,
	_shader_transparent_flag_numeric_bit,
};

enum
{
	_shader_transparent_chicago_extra_flag_dont_fade_active_camouflage_bit = 0,
	_shader_transparent_chicago_extra_flag_numeric_countdown_timer_bit,
};

enum
{
	_shader_transparent_glass_flag_alpha_tested_bit = 0,
	_shader_transparent_glass_flag_decal_bit,
	_shader_transparent_glass_flag_two_sided_bit,
	_shader_transparent_glass_flag_bump_map_is_specular_mask_bit,
};

enum
{
	_shader_transparent_glass_reflection_type_bumped_cube_map = 0,
	_shader_transparent_glass_reflection_type_flat_cube_map,
	_shader_transparent_glass_reflection_type_dynamic_mirror,
	NUMBER_OF_SHADER_TRANSPARENT_GLASS_REFLECTION_TYPES
};

enum
{
	_shader_transparent_meter_flag_decal_bit = 0,
	_shader_transparent_meter_flag_two_sided_bit,
	_shader_transparent_meter_flag_flash_color_is_negative_bit,
	_shader_transparent_meter_flag_tint_mode_2_bit,
	_shader_transparent_meter_flag_unfiltered_bit,
};

enum
{
	_shader_transparent_generic_stage_flag_a_out_controls_color0_animation_bit = 2
};

enum
{
	_framebuffer_fade_mode_none = 0,
	_framebuffer_fade_mode_fade_when_perpendicular,
	_framebuffer_fade_mode_fade_when_parallel,
	NUMBER_OF_FRAMEBUFFER_FADE_MODES
};

enum
{
	_framebuffer_blend_function_alpha_blend = 0,
	_framebuffer_blend_function_multiply,
	_framebuffer_blend_function_double_multiply,
	_framebuffer_blend_function_add,
	_framebuffer_blend_function_subtract,
	_framebuffer_blend_function_component_min,
	_framebuffer_blend_function_component_max,
	_framebuffer_blend_function_alpha_multiply_add,
	NUMBER_OF_FRAMEBUFFER_BLEND_FUNCTIONS
};

enum
{
	NUMBER_OF_SHADER_ANIMATION_FUNCTIONS = 4,
	NUMBER_OF_SHADER_ANIMATION_SOURCES = 5
};

enum
{
	TRANSPARENT_GEOMETRY_VERTEX_SHADER_EFFECT = 65,
	TRANSPARENT_GEOMETRY_VERTEX_SHADER_GENERIC = 24,
	TRANSPARENT_GEOMETRY_VERTEX_SHADER_GLASS_TINT = 46,
	TRANSPARENT_GEOMETRY_VERTEX_SHADER_GLASS_REFLECTION = 43,
	TRANSPARENT_GEOMETRY_VERTEX_SHADER_GLASS_DIFFUSE = 25,
	TRANSPARENT_GEOMETRY_VERTEX_SHADER_METER = 22
};

/* ---------- macros */

/* ---------- structures */

/* the transparent shader tag layouts January reads here; the same file-local
 * form SHADER_TRANSPARENT_GENERIC_PREPROCESSOR.C and
 * SHADER_TRANSPARENT_CHICAGO_PREPROCESSOR.C use, extended with the fields this
 * file touches */

struct shader_transparent_generic_map
{
	word flags;
	word pad02;
	real map_u_scale;
	real map_v_scale;
	real map_u_offset;
	real map_v_offset;
	real map_rotation;
	real mipmap_bias;
	struct tag_reference map;
	struct shader_texture_animation map_animation;
};

typedef char shader_transparent_generic_map_size_assert[
	sizeof(struct shader_transparent_generic_map) == 0x64 ? 1 : -1];
typedef char shader_transparent_generic_map_animation_offset_assert[
	offsetof(struct shader_transparent_generic_map, map_animation) == 0x2C ? 1 : -1];

struct shader_transparent_generic_stage
{
	word flags;
	short pad02;
	short constant_color0_animation_source;
	short constant_color0_animation_function;
	real constant_color0_animation_period;
	real_argb_color constant_color0;
	real_argb_color constant_color1;
	byte reserved_after_constant_color1[68];
};

typedef char shader_transparent_generic_stage_size_assert[
	sizeof(struct shader_transparent_generic_stage) == 0x70 ? 1 : -1];

struct shader_transparent_generic
{
	byte numeric_counter_limit;
	byte flags;
	short type;
	short framebuffer_blend_function;
	short framebuffer_fade_mode;
	short framebuffer_fade_source;
	short pad32;
	real lens_flare_spacing;
	struct tag_reference lens_flare;
	struct tag_block extra_layers;
	struct tag_block maps;
	struct tag_block stages;
};

struct shader_transparent_generic_definition
{
	struct shader_base shader;
	struct shader_transparent_generic generic;
};

typedef char shader_transparent_generic_maps_offset_assert[
	offsetof(struct shader_transparent_generic_definition, generic.maps) == 0x54 ? 1 : -1];

struct shader_transparent_chicago_map
{
	word flags;
	byte reserved_before_functions[42];
	short color_function;
	short alpha_function;
	byte reserved_before_map_u_scale[36];
	real map_u_scale;
	real map_v_scale;
	real map_u_offset;
	real map_v_offset;
	real map_rotation;
	real mipmap_bias;
	struct tag_reference map;
	byte reserved_after_map[40];
	struct shader_texture_animation map_animation;
};

typedef char shader_transparent_chicago_map_size_assert[
	sizeof(struct shader_transparent_chicago_map) == 0xDC ? 1 : -1];
typedef char shader_transparent_chicago_map_u_scale_offset_assert[
	offsetof(struct shader_transparent_chicago_map, map_u_scale) == 0x54 ? 1 : -1];

struct shader_transparent_chicago
{
	byte numeric_counter_limit;
	byte flags;
	short type;
	short framebuffer_blend_function;
	short framebuffer_fade_mode;
	short framebuffer_fade_source;
	short pad32;
	real lens_flare_spacing;
	struct tag_reference lens_flare;
	struct tag_block extra_layers;
	struct tag_block maps;
	word extra_flags;
	word pad62;
};

struct shader_transparent_chicago_definition
{
	struct shader_base shader;
	struct shader_transparent_chicago chicago;
};

typedef char shader_transparent_chicago_extra_flags_offset_assert[
	offsetof(struct shader_transparent_chicago_definition, chicago.extra_flags) == 0x60 ? 1 : -1];

struct shader_transparent_glass_definition
{
	struct shader shader;
	word flags;
	short pad2A;
	byte reserved_before_tint_color[40];
	real_rgb_color tint_color;
	real tint_map_scale;
	struct tag_reference tint_map;
	byte reserved_before_reflection_flags[20];
	word reflection_flags;
	short reflection_type;
	real_argb_color reflection_view_perpendicular_color;
	real_argb_color reflection_view_parallel_color;
	struct tag_reference reflection_map;
	real reflection_bump_map_scale;
	struct tag_reference reflection_bump_map;
	byte reserved_before_diffuse_flags[128];
	word diffuse_flags;
	word pad152;
	real diffuse_map_scale;
	struct tag_reference diffuse_map;
	real diffuse_detail_map_scale;
	struct tag_reference diffuse_detail_map;
	byte reserved_after_diffuse_detail_map[100];
};

typedef char shader_transparent_glass_reflection_type_offset_assert[
	offsetof(struct shader_transparent_glass_definition, reflection_type) == 0x8A ? 1 : -1];
typedef char shader_transparent_glass_diffuse_detail_map_offset_assert[
	offsetof(struct shader_transparent_glass_definition, diffuse_detail_map) == 0x16C ? 1 : -1];

struct shader_transparent_meter_definition
{
	struct shader shader;
	word flags;
	short pad2A;
	byte reserved_before_map[32];
	struct tag_reference map;
	byte reserved_before_gradient_min_color[32];
	real_rgb_color gradient_min_color;
	real_rgb_color gradient_max_color;
	real_rgb_color background_color;
	real_rgb_color flash_color;
	real_rgb_color tint_color;
	real meter_transparency;
	real background_transparency;
	byte reserved_before_meter_brightness_source[24];
	short meter_brightness_source;
	short flash_brightness_source;
	short value_source;
	short gradient_source;
	short flash_extension_source;
	word padE2;
	byte reserved_after_flash_extension_source[32];
};

typedef char shader_transparent_meter_gradient_min_color_offset_assert[
	offsetof(struct shader_transparent_meter_definition, gradient_min_color) == 0x7C ? 1 : -1];
typedef char shader_transparent_meter_brightness_source_offset_assert[
	offsetof(struct shader_transparent_meter_definition, meter_brightness_source) == 0xD8 ? 1 : -1];

struct transparent_geometry_group
{
	unsigned long geometry_flags;
	long object_index;
	long source_object_index;
	struct shader *shader;
	short shader_permutation_index;
	short pad12;
	short effect_type;
	short pad16;
	real effect_intensity;
	byte reserved1C[0x20];
	real_vector2d model_base_map_scale;
	long dynamic_triangle_buffer_index;
	/* a NULL shader marks a widget group: rasterizer_xbox_widgets.c stores
	 * render_proc here and its two arguments in the next two fields */
	union
	{
		struct triangle_buffer const *triangle_buffer;
		void (*render_proc)(
			long object_index,
			long widget_index);
	};
	long first_triangle_index;
	long triangle_count;
	long dynamic_vertex_buffer_index;
	struct vertex_buffer const *vertex_buffer;
	struct bitmap_data const *lightmap;
	void const *node_matrices;
	short node_matrix_count;
	word pad66;
	struct render_lighting const *lighting;
	struct render_animation const *animation;
	real z_sort;
	real_point3d centroid;
	real_plane3d plane;
	long sorted_index;
	short previous_group_presorted_index;
	short next_group_presorted_index;
	long active_camouflage_transparent_source_object_index;
	byte reserved9C;
	boolean cortana_hack;
	byte reserved9E[2];
};

typedef char transparent_geometry_group_size_assert[
	sizeof(struct transparent_geometry_group) == 0xA0 ? 1 : -1];
typedef char transparent_geometry_group_triangle_buffer_offset_assert[
	offsetof(struct transparent_geometry_group, triangle_buffer) == 0x48 ? 1 : -1];
typedef char transparent_geometry_group_vertex_buffer_offset_assert[
	offsetof(struct transparent_geometry_group, vertex_buffer) == 0x58 ? 1 : -1];
typedef char transparent_geometry_group_effect_type_offset_assert[
	offsetof(struct transparent_geometry_group, effect_type) == 0x14 ? 1 : -1];
typedef char transparent_geometry_group_effect_intensity_offset_assert[
	offsetof(struct transparent_geometry_group, effect_intensity) == 0x18 ? 1 : -1];
typedef char transparent_geometry_group_node_matrices_offset_assert[
	offsetof(struct transparent_geometry_group, node_matrices) == 0x60 ? 1 : -1];
typedef char transparent_geometry_group_lighting_offset_assert[
	offsetof(struct transparent_geometry_group, lighting) == 0x68 ? 1 : -1];
typedef char transparent_geometry_group_centroid_offset_assert[
	offsetof(struct transparent_geometry_group, centroid) == 0x74 ? 1 : -1];
typedef char transparent_geometry_group_sorted_index_offset_assert[
	offsetof(struct transparent_geometry_group, sorted_index) == 0x90 ? 1 : -1];
typedef char transparent_geometry_group_active_camouflage_offset_assert[
	offsetof(struct transparent_geometry_group,
		active_camouflage_transparent_source_object_index) == 0x98 ? 1 : -1];

struct rasterizer_xbox_transparent_geometry_globals
{
	long last_source_object_index;
	D3DVertexBuffer *texcoord_stream;
	boolean test_no_more_active_camo;
	byte reserved09[3];
	unsigned long transparent_pixel_count;
};

typedef char rasterizer_xbox_transparent_geometry_globals_size_assert[
	sizeof(struct rasterizer_xbox_transparent_geometry_globals) == 16 ? 1 : -1];

/* ---------- prototypes */

static void transparent_geometry_layer_draw(
	struct transparent_geometry_group *layer_group,
	boolean dirty);

/* ---------- globals */

static struct rasterizer_xbox_transparent_geometry_globals
	rasterizer_xbox_transparent_geometry_globals = { 0 };

/* port: how many extra layers deep the draw is */
static short transparent_geometry_layer_depth = 0;

/* ---------- public code */

boolean rasterizer_transparent_geometry_initialize_aux_buffer(
	void)
{
	byte *vertices = NULL;
	boolean success;
	long result = IDirect3DDevice8_CreateVertexBuffer(
		global_d3d_device,
		RASTERIZER_TRANSPARENT_GEOMETRY_TEXCOORD_STREAM_SIZE*(2*sizeof(byte)),
		RASTERIZER_STATIC_BUFFER_USAGE,
		0,
		RASTERIZER_STATIC_BUFFER_POOL,
		&rasterizer_xbox_transparent_geometry_globals.texcoord_stream);

	if (result >= 0)
	{
		success = TRUE;
	}
	else
	{
		success = FALSE;
		rasterizer_error(
			result,
			"IDirect3DDevice8_CreateVertexBuffer(global_d3d_device, RASTERIZER_TRANSPARENT_GEOMETRY_TEXCOORD_STREAM_SIZE*(2*sizeof(byte)), RASTERIZER_STATIC_BUFFER_USAGE, 0, RASTERIZER_STATIC_BUFFER_POOL, &rasterizer_xbox_transparent_geometry_texcoord_stream)");
	}

	rasterizer_globals.current_lock_operation = _rasterizer_lock_vertexbuffer_new;
	if (IDirect3DVertexBuffer8_Lock(
		rasterizer_xbox_transparent_geometry_globals.texcoord_stream,
		0,
		RASTERIZER_TRANSPARENT_GEOMETRY_TEXCOORD_STREAM_SIZE*(2*sizeof(byte)),
		&vertices,
		0) >= 0 && success)
	{
		success = TRUE;
	}
	else
	{
		success = FALSE;
		rasterizer_error(
			0,
			"IDirect3DVertexBuffer8_Lock(rasterizer_xbox_transparent_geometry_texcoord_stream, 0, RASTERIZER_TRANSPARENT_GEOMETRY_TEXCOORD_STREAM_SIZE*(2*sizeof(byte)), (unsigned char**)&vertices, 0)");
	}
	rasterizer_globals.current_lock_operation = _rasterizer_lock_none;

	if (success && vertices)
	{
		char quad_texcoords[8] = { 0, 0, 0, -1, -1, -1, -1, 0 };
		long quad_index;

		for (quad_index = 0;
			quad_index < RASTERIZER_TRANSPARENT_GEOMETRY_TEXCOORD_STREAM_SIZE/8;
			quad_index++)
		{
			csmemcpy(vertices, quad_texcoords, sizeof(quad_texcoords));
			vertices += sizeof(quad_texcoords);
		}
		IDirect3DVertexBuffer8_Unlock(
			rasterizer_xbox_transparent_geometry_globals.texcoord_stream);

		success = TRUE;
	}
	else
	{
		success = FALSE;
		error(_error_silent, "### ERROR failed to allocate texcoord stream");
	}

	return success;
}

void rasterizer_transparent_geometry_groups_begin(
	void)
{
	rasterizer_xbox_transparent_geometry_globals.last_source_object_index = 0;
	rasterizer_xbox_transparent_geometry_globals.test_no_more_active_camo = FALSE;
	if (rasterizer_debug_options.transparent_pixel_counter_active &&
		rasterizer_debug_options.transparent_pixel_counter &&
		global_window_parameters.window_index != NONE)
	{
		IDirect3DDevice8_BeginVisibilityTest(global_d3d_device);
	}

	return;
}

void rasterizer_transparent_geometry_groups_end(
	void)
{
	if (rasterizer_debug_options.transparent_pixel_counter_active &&
		rasterizer_debug_options.transparent_pixel_counter)
	{
		long index = RASTERIZER_TRANSPARENT_GEOMETRY_VISIBILITY_TEST_INDEX;
		unsigned long pixel_count = NONE;
		ULONGLONG timestamp;
		boolean success;
		HRESULT result;

		if (global_window_parameters.window_index == 0)
			rasterizer_xbox_transparent_geometry_globals.transparent_pixel_count = 0;

		result = IDirect3DDevice8_EndVisibilityTest(
			global_d3d_device,
			index);
		if (result >= 0)
		{
			success = TRUE;
		}
		else
		{
			success = FALSE;
			rasterizer_error(
				result,
				"IDirect3DDevice8_EndVisibilityTest(global_d3d_device, index)");
		}

		do
		{
			result = IDirect3DDevice8_GetVisibilityTestResult(
				global_d3d_device,
				index,
				&pixel_count,
				&timestamp);
		}
		while (result == D3DERR_TESTINCOMPLETE);

		if (success && result >= 0)
		{
			success = TRUE;
		}
		else
		{
			success = FALSE;
			rasterizer_error(
				result,
				"hr");
		}

		rasterizer_xbox_transparent_geometry_globals.transparent_pixel_count += pixel_count;

		if (global_window_parameters.window_index == main_get_window_count()-1)
		{
			long font_index = hud_globals->messaging.single_player_font.index;

			if (font_index != NONE)
			{
				char string[256];
				rectangle2d bounds = global_window_parameters.camera.window_bounds;
				short window_width = global_window_parameters.camera.viewport_bounds.x1 -
					global_window_parameters.camera.viewport_bounds.x0;
				short window_height = global_window_parameters.camera.viewport_bounds.y1 -
					global_window_parameters.camera.viewport_bounds.y0;
				long window_area = window_width*window_height;

				sprintf(
					string,
					"%.02f",
					(real)rasterizer_xbox_transparent_geometry_globals.transparent_pixel_count/window_area);
				bounds.x0 = bounds.x1 - 160;
				bounds.y0 = bounds.y1 - 50;
				bounds.x1 -= 50;
				draw_string_set_format(
					NONE,
					1,
					0);
				draw_string_set_color(global_real_argb_yellow);
				draw_string_set_font(font_index);
				rasterizer_set_stencil_mode(0);
				rasterizer_draw_string(
					&bounds,
					NULL,
					NULL,
					0,
					string);
			}
		}

		if (!success)
			error(_error_silent, "### ERROR rasterizer_transparent_geometry_groups_begin failed");
	}

	return;
}

void rasterizer_transparent_geometry_dispose_aux_buffer(
	void)
{
	if (rasterizer_xbox_transparent_geometry_globals.texcoord_stream)
	{
		IDirect3DVertexBuffer8_Release(
			rasterizer_xbox_transparent_geometry_globals.texcoord_stream);
		rasterizer_xbox_transparent_geometry_globals.texcoord_stream = NULL;
	}

	return;
}

#ifdef HALO_DREAMCAST
#include "dc_bench.h" /* port: (DC_FIXTURES_CENSUS_BUILT) */
#endif
#ifdef DC_FIXTURES_CENSUS_BUILT
/* port: phase LDB's census (device_light_fixtures.c): 1 an environment shader (it reads no object function), 2 a
transparent generic shader that reads no function of its object (no fade source, no map animation by a source, no stage
colour by a source or by A out, not numeric, no extra layers), 0 any other */
int rasterizer_shader_port_fixture_kind(
	struct shader const *shader)
{
	struct shader_transparent_generic_definition const *generic;
	long k;

	if (!shader)
		return 0;
	if (shader->base.type == 3) /* (_shader_type_environment) */
		return 1;
	if (shader->base.type != _shader_type_transparent_generic)
		return 0;
	generic = (struct shader_transparent_generic_definition const *)shader;
	if (generic->generic.framebuffer_fade_source != 0 || generic->generic.extra_layers.count != 0 ||
		(generic->generic.flags & FLAG(_shader_transparent_flag_numeric_bit)))
		return 0;
	for (k = 0; k < generic->generic.maps.count; k++)
	{
		struct shader_texture_animation const *animation = &TAG_BLOCK_GET_ELEMENT(&generic->generic.maps, k,
			struct shader_transparent_generic_map)->map_animation;

		if (animation->u_source != 0 || animation->v_source != 0 || animation->r_source != 0)
			return 0;
	}
	for (k = 0; k < generic->generic.stages.count; k++)
	{
		struct shader_transparent_generic_stage const *stage = TAG_BLOCK_GET_ELEMENT(&generic->generic.stages, k,
			struct shader_transparent_generic_stage);

		if (stage->constant_color0_animation_source != 0 ||
			TEST_FLAG(stage->flags, _shader_transparent_generic_stage_flag_a_out_controls_color0_animation_bit))
			return 0;
	}
	return 2;
}
#endif

/* ---------- private code */

/* port: mesh and material checks run only when model tags load. */
#include "rasterizer/rasterizer_transparent_enclosure.h"

boolean rasterizer_transparent_geometry_is_enclosure(
	struct shader const *glass, struct vertex_buffer const *outer,
	struct triangle_buffer const *triangles,
	struct shader const *energy, struct vertex_buffer const *inner)
{
	struct shader_transparent_glass_definition const *shell = (void const *)glass;
	struct shader_transparent_generic const *core;
	byte *outer_data = NULL, *inner_data = NULL, *index_data = NULL;
	boolean result;

	if (!glass || !energy || glass->base.type != _shader_type_transparent_glass ||
		energy->base.type != _shader_type_transparent_generic)
	{
		return FALSE;
	}
	core = &((struct shader_transparent_generic_definition const *)energy)->generic;
	if (!TEST_FLAG(shell->flags, _shader_transparent_glass_flag_two_sided_bit) ||
		TEST_FLAG(shell->flags, _shader_transparent_glass_flag_decal_bit) ||
		shell->reflection_type == _shader_transparent_glass_reflection_type_dynamic_mirror ||
		core->flags != FLAG(_shader_transparent_flag_two_sided_bit) ||
		TEST_FLAG(energy->base.radiosity.flags, _shader_radiosity_FILTHY_transparent_lit_bit) ||
		core->framebuffer_blend_function != _framebuffer_blend_function_add ||
		core->framebuffer_fade_mode != _framebuffer_fade_mode_none ||
		core->extra_layers.count || core->lens_flare.index != NONE ||
		!outer || !inner || !triangles || !outer->hardware_format || !inner->hardware_format ||
		!triangles->hardware_format || outer->offset || inner->offset ||
		(outer->type != _rasterizer_vertex_type_model_compressed &&
			outer->type != _rasterizer_vertex_type_model_uncompressed) ||
		(inner->type != _rasterizer_vertex_type_model_compressed &&
			inner->type != _rasterizer_vertex_type_model_uncompressed) ||
		(triangles->type != _triangle_buffer_type_triangles &&
			triangles->type != _triangle_buffer_type_precompiled_strip))
	{
		return FALSE;
	}
	IDirect3DVertexBuffer8_Lock(outer->hardware_format, 0, 0, &outer_data, D3DLOCK_READONLY);
	IDirect3DVertexBuffer8_Lock(inner->hardware_format, 0, 0, &inner_data, D3DLOCK_READONLY);
	IDirect3DIndexBuffer8_Lock(triangles->hardware_format, 0, 0, &index_data, D3DLOCK_READONLY);
	result = rasterizer_transparent_encloses(outer_data, outer->count,
		rasterizer_geometry_get_vertex_size(outer->type), (word const *)index_data,
		triangles->count, triangles->type == _triangle_buffer_type_precompiled_strip,
		inner_data, inner->count, rasterizer_geometry_get_vertex_size(inner->type));
	IDirect3DIndexBuffer8_Unlock(triangles->hardware_format);
	IDirect3DVertexBuffer8_Unlock(inner->hardware_format);
	IDirect3DVertexBuffer8_Unlock(outer->hardware_format);
	return result;
}

/* port: an extra layer's draw, no deeper than the layers may nest (a map's
layers could name each other in a loop); said once */
static void transparent_geometry_layer_draw(
	struct transparent_geometry_group *layer_group,
	boolean dirty)
{
	static boolean reported = FALSE;

	if (transparent_geometry_layer_depth<MAXIMUM_TRANSPARENT_GEOMETRY_LAYER_DEPTH)
	{
		transparent_geometry_layer_depth++;
		rasterizer_transparent_geometry_group_draw(layer_group, dirty);
		transparent_geometry_layer_depth--;
	}
	else if (!reported)
	{
		error(_error_silent, "### ERROR a transparent shader's extra layers nest too deep; the deeper ones are not drawn");
		reported = TRUE;
	}

	return;
}

#if defined(HALO_DC_TRANSPARENT_EMPTY) || defined(HALO_DC_TRANSPARENT_EMPTY_AB) || defined(HALO_DC_TRANSPARENT_EMPTY_CHECK)
/* port: (--transparent-empty: N67's T0) a structure group of a generic or
chicago shader whose triangles would send nothing (dc_native_transparent_
empty: each hidden in the view, behind the near plane or facing away),
found before its set-up:
the structure's (no object, nodes, animation or chain), its triangles a
list from a dynamic buffer, with no extra layer (whose shader has its own
cull) and not first person, the sky, view space or without the z-buffer.
Its cull is the shader's: none where two-sided, else counterclockwise, as
its set-up makes it */
boolean rasterizer_transparent_geometry_group_empty(
	struct transparent_geometry_group const *group)
{
	struct shader const *shader = group->shader;
	char const *bytes = (char const *)shader;
	short const *triangles;
	long first = 0;
	boolean glass = FALSE;

	if (!shader)
		return FALSE;
#ifdef DC_GLASS_PANES_RAYS_BUILT
	/* port: (phase GW, build.py --glass-panes-rays) a structure glass pane too, not a mirror: its three sub-draws
	cull alike (none where two-sided, else counterclockwise, by its flags' word) and its native draws test the same */
	glass = DC_GLASS_PANES_RAYS && shader->base.type == _shader_type_transparent_glass &&
		((struct shader_transparent_glass_definition const *)shader)->reflection_type !=
			_shader_transparent_glass_reflection_type_dynamic_mirror;
#endif
	if (!glass && shader->base.type != _shader_type_transparent_generic &&
		shader->base.type != _shader_type_transparent_chicago)
	{
		return FALSE;
	}
	if (group->object_index || group->source_object_index || group->effect_type || group->node_matrices ||
		group->animation || !group->vertex_buffer || group->triangle_buffer || group->dynamic_triangle_buffer_index < 0 ||
		group->previous_group_presorted_index != NONE || group->next_group_presorted_index != NONE ||
		group->active_camouflage_transparent_source_object_index || group->cortana_hack)
	{
		return FALSE;
	}
	if (group->geometry_flags & (FLAG(_rasterizer_geometry_first_person_bit) | FLAG(_rasterizer_geometry_no_queue_bit) |
		FLAG(_rasterizer_geometry_sky_bit) | FLAG(_rasterizer_geometry_viewspace_bit) |
		FLAG(_rasterizer_geometry_no_zbuffer_bit)))
	{
		return FALSE;
	}
	if (glass)
	{
		triangles = rasterizer_dynamic_triangles_range(group->dynamic_triangle_buffer_index,
			group->first_triangle_index, group->triangle_count, &first);
		return dc_native_transparent_empty(triangles, first, group->triangle_count, group->vertex_buffer,
			TEST_FLAG(((struct shader_transparent_glass_definition const *)shader)->flags,
				_shader_transparent_glass_flag_two_sided_bit) != 0);
	}
	/* (the transparent shaders' common head: its flags at 0x29, its extra
	layers at 0x48; numeric shaders draw their own way) */
	if (((struct tag_block const *)(bytes + 0x48))->count ||
		(*(byte const *)(bytes + 0x29) & FLAG(_shader_transparent_flag_numeric_bit)))
	{
		return FALSE;
	}
	triangles = rasterizer_dynamic_triangles_range(group->dynamic_triangle_buffer_index, group->first_triangle_index,
		group->triangle_count, &first);
	return dc_native_transparent_empty(triangles, first, group->triangle_count, group->vertex_buffer,
		(*(byte const *)(bytes + 0x29) & FLAG(_shader_transparent_flag_two_sided_bit)) != 0);
}
#endif

#ifdef DC_TRANSPARENT_BATCH_BUILT
/* port: (--transparent-batch: N67's lever T) a run's groups of one shader,
the first drawing them all (rasterizer_transparent_geometry.h) */
struct transparent_geometry_group const *rasterizer_transparent_batch[TRANSPARENT_BATCH_MOST];
long rasterizer_transparent_batch_count;

/* a group whose place among its run's does not change its pixels: the
structure's (no object, no skinning, no animation, triangles of the
structure's buffer), a generic or chicago shader whose blend adds (the sum
the same in any order: the PVR's saturating adds of 8-bit colours), with no
extra layer, not lit, its maps by neither the screen nor the distance, not
a counter, and not first person, the sky, view space or without the z-buffer */
boolean rasterizer_transparent_geometry_batch_free(
	struct transparent_geometry_group const *group)
{
	struct shader const *shader = group->shader;
	char const *bytes = (char const *)shader;

	if (!shader || (shader->base.type != _shader_type_transparent_generic &&
		shader->base.type != _shader_type_transparent_chicago))
	{
		return FALSE;
	}
	if (group->object_index || group->source_object_index || group->effect_type || group->node_matrices ||
		group->animation || !group->vertex_buffer || group->triangle_buffer || group->dynamic_triangle_buffer_index < 0 ||
		group->previous_group_presorted_index != NONE || group->next_group_presorted_index != NONE ||
		group->active_camouflage_transparent_source_object_index || group->cortana_hack)
	{
		return FALSE;
	}
	if (group->geometry_flags & (FLAG(_rasterizer_geometry_first_person_bit) | FLAG(_rasterizer_geometry_no_queue_bit) |
		FLAG(_rasterizer_geometry_sky_bit) | FLAG(_rasterizer_geometry_viewspace_bit) |
		FLAG(_rasterizer_geometry_no_zbuffer_bit)))
	{
		return FALSE;
	}
	/* (the transparent shaders' common head: its flags at 0x29, its blend at
	0x2C, its extra layers at 0x48) */
	if (*(short const *)(bytes + 0x2C) != 3 ||
		(*(byte const *)(bytes + 0x29) & (FLAG(_shader_transparent_flag_first_map_is_in_screenspace_bit) |
		FLAG(_shader_transparent_flag_scale_first_map_with_distance_bit) | FLAG(_shader_transparent_flag_numeric_bit))) ||
		((struct tag_block const *)(bytes + 0x48))->count ||
		TEST_FLAG(shader->base.radiosity.flags, _shader_radiosity_FILTHY_transparent_lit_bit))
	{
		return FALSE;
	}
	return TRUE;
}

/* two such groups drawn by one set-up: the same shader, permutation,
lightmap, flags and triangle buffer */
boolean rasterizer_transparent_geometry_batch_same(
	struct transparent_geometry_group const *a,
	struct transparent_geometry_group const *b)
{
	return a->shader == b->shader && a->shader_permutation_index == b->shader_permutation_index &&
		a->lightmap == b->lightmap && a->geometry_flags == b->geometry_flags &&
		a->dynamic_triangle_buffer_index == b->dynamic_triangle_buffer_index;
}

/* port: (--unlit-runs: phase DUDP's DU) a dynamic unlit draw's group
(_rasterizer_dynamic_unlit_geometry_draw's: an effect shader, dynamic
vertices, no object, skinning or animation), not the first person's (its
two passes and stencil), the sky's, unqueued or without the z-buffer */
boolean rasterizer_transparent_geometry_unlit_run(
	struct transparent_geometry_group const *group)
{
	struct shader const *shader = group->shader;

	if (!shader || shader->base.type != _shader_type_effect)
		return FALSE;
	if (group->object_index || group->source_object_index || group->effect_type || group->node_matrices ||
		group->animation || group->lighting || group->vertex_buffer || group->triangle_buffer ||
		group->dynamic_vertex_buffer_index < 0 || group->previous_group_presorted_index != NONE ||
		group->next_group_presorted_index != NONE || group->active_camouflage_transparent_source_object_index ||
		group->cortana_hack || group->model_base_map_scale.i != 1.0f || group->model_base_map_scale.j != 1.0f)
	{
		return FALSE;
	}
	if (group->geometry_flags & (FLAG(_rasterizer_geometry_first_person_bit) | FLAG(_rasterizer_geometry_no_queue_bit) |
		FLAG(_rasterizer_geometry_sky_bit) | FLAG(_rasterizer_geometry_no_zbuffer_bit)))
	{
		return FALSE;
	}
	return TRUE;
}

/* two such groups drawn by one set-up: the same shader (its maps, blend and
states), primary bitmap (stage 0, from the group), permutation, flags (view
space, fog), and primitive (quads, or triangles of a buffer of their own) */
boolean rasterizer_transparent_geometry_unlit_same(
	struct transparent_geometry_group const *a,
	struct transparent_geometry_group const *b)
{
	return a->shader == b->shader && a->lightmap == b->lightmap &&
		a->shader_permutation_index == b->shader_permutation_index && a->geometry_flags == b->geometry_flags &&
		(a->dynamic_triangle_buffer_index < 0 ? a->dynamic_triangle_buffer_index == b->dynamic_triangle_buffer_index :
			b->dynamic_triangle_buffer_index >= 0);
}

/* one whose blend adds (_framebuffer_blend_function_add: the PVR's
saturating adds of 8-bit colours, the same sum in any order), with no
nonlinear tint */
boolean rasterizer_transparent_geometry_unlit_free(
	struct transparent_geometry_group const *group)
{
	struct shader_effect_definition const *effect;

	if (!rasterizer_transparent_geometry_unlit_run(group))
		return FALSE;
	effect = (struct shader_effect_definition const *)shader_get_and_verify_type(group->shader, _shader_type_effect);
	return effect->framebuffer_blend_function == _framebuffer_blend_function_add &&
		!TEST_FLAG(effect->flags, _shader_effect_uses_nonlinear_tint_bit);
}

static void transparent_geometry_group_draw_one(
	struct transparent_geometry_group const *group,
	boolean has_lightmap);

void rasterizer_transparent_geometry_group_draw__internal(
	struct transparent_geometry_group const *group,
	boolean has_lightmap)
{
	long part;

	if (rasterizer_transparent_batch_count > 1 && rasterizer_transparent_batch[0] == group)
	{
		for (part = 0; part < rasterizer_transparent_batch_count; part++)
		{
			dc_native_transparent_batch(part ? 2 : 1);
			transparent_geometry_group_draw_one(rasterizer_transparent_batch[part], has_lightmap);
		}
		dc_native_transparent_batch(0);
	}
	else
	{
		transparent_geometry_group_draw_one(group, has_lightmap);
	}
}

static void transparent_geometry_group_draw_one(
	struct transparent_geometry_group const *group,
	boolean has_lightmap)
#else
void rasterizer_transparent_geometry_group_draw__internal(
	struct transparent_geometry_group const *group,
	boolean has_lightmap)
#endif
{
	match_assert(
		"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_transparent_geometry.c",
		109,
		group);

	if (group->triangle_buffer)
	{
		match_assert(
			"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_transparent_geometry.c",
			113,
			!has_lightmap);

		if (group->vertex_buffer)
		{
			rasterizer_draw_static_triangles_static_vertices(
				group->triangle_buffer,
				group->first_triangle_index,
				group->triangle_count,
				group->vertex_buffer);
		}
		else
		{
			rasterizer_draw_static_triangles_dynamic_vertices(
				group->triangle_buffer,
				group->first_triangle_index,
				group->triangle_count,
				group->dynamic_vertex_buffer_index);
		}
	}
	else if (group->vertex_buffer)
	{
		if (has_lightmap)
		{
			rasterizer_draw_dynamic_triangles_static_vertices2(
				group->dynamic_triangle_buffer_index,
				group->first_triangle_index,
				group->triangle_count,
				group->vertex_buffer,
				group->vertex_buffer+1);
		}
		else
		{
			rasterizer_draw_dynamic_triangles_static_vertices(
				group->dynamic_triangle_buffer_index,
				group->first_triangle_index,
				group->triangle_count,
				group->vertex_buffer);
		}
	}
	else
	{
		match_assert(
			"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_transparent_geometry.c",
			156,
			!has_lightmap);

		if (group->dynamic_triangle_buffer_index >= 0)
		{
			rasterizer_draw_dynamic_triangles_dynamic_vertices(
				group->dynamic_triangle_buffer_index,
				group->first_triangle_index,
				group->triangle_count,
				group->dynamic_vertex_buffer_index);
		}
		else
		{
			short vertices_per_primitive = (short)-group->dynamic_triangle_buffer_index;
			short primitive_count;

			if (vertices_per_primitive == 3 || vertices_per_primitive == 4)
			{
				primitive_count = (short)(group->triangle_count/(vertices_per_primitive-2));
			}
			else
			{
				primitive_count = 1;
				match_assert(
					"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_transparent_geometry.c",
					180,
					group->triangle_count==vertices_per_primitive-2);
			}

			rasterizer_draw_dynamic_vertices(
				0,
				primitive_count,
				group->dynamic_vertex_buffer_index,
				vertices_per_primitive);
		}
	}

	return;
}

real_vector4d *subtract_vectors4d(
	real_vector4d const *a,
	real_vector4d const *b,
	real_vector4d *result)
{
	result->i = a->i-b->i;
	result->j = a->j-b->j;
	result->k = a->k-b->k;
	result->l = a->l-b->l;

	return result;
}

real_vector4d *offset_vector4d(
	real_vector4d const *base,
	real_vector4d const *vector,
	real scale,
	real_vector4d *result)
{
	result->i = vector->i*scale + base->i;
	result->j = vector->j*scale + base->j;
	result->k = vector->k*scale + base->k;
	result->l = vector->l*scale + base->l;

	return result;
}

#if defined(DC_TRANSPARENT_SHORT_BUILT) && defined(DC_ITEM_RECORDS_BUILT)
/* port: (phase N74's S2, build.py --transparent-short; an internal note
transparent-draws-n74.md) a structure item's group (a generic or chicago
shader's dynamic triangle list of the structure's vertices, no animation,
no nodes, no effect: N38's item records) drawn by a short function, not the
group draw's 17.8 KB body. The facts of its shader the body finds every
draw (the item records' eligibility, whether its maps are time-free, its
vertex-shader permutation, decal and water-decal flags, its material entry)
are found once, kept by the shader's address while the map's materials are
open (dc_native_materials_generation). The function makes the body's calls
for such a group in the body's order: the camouflage's copy, the depth
states, the material's begin, the item rows, the skinning and lighting, the
rows' constants and the draw, the material's end; where the record has no
rows for it (dc_native_item_rows_ready), the group goes the long way. The
check build finds the facts the body's way each draw and compares */
#define TRANSPARENT_SHORT_SHADERS 64

static struct transparent_short_shader
{
	struct shader const *shader;
	unsigned long generation;
	struct dc_material_entry const *entry;
	short permutation;
	unsigned char eligible, time_free, decal, water_decal;
} transparent_short_shaders[TRANSPARENT_SHORT_SHADERS];

#ifdef HALO_DC_TRANSPARENT_SHORT_CHECK
static struct
{
	unsigned long groups, short_ready, facts_differ, told;
} transparent_short_check;
#endif

/* (the body's eligibility, word for word: item_eligible, item_time_free) */
static void transparent_short_facts(
	struct shader const *shader,
	struct transparent_short_shader *facts)
{
	short item_map, item_maps;
	unsigned long item_flags, item_radiosity;
	long item_layers;
	boolean item_free = TRUE;

	if (shader->base.type == _shader_type_transparent_generic)
	{
		struct shader_transparent_generic_definition const *item_shader =
			(struct shader_transparent_generic_definition *)
				shader_get_and_verify_type(shader, _shader_type_transparent_generic);

		item_layers = item_shader->generic.extra_layers.count;
		item_flags = item_shader->generic.flags;
		item_radiosity = item_shader->shader.radiosity.flags;
		item_maps = item_shader->generic.maps.count;
		for (item_map = 0; item_map < item_maps && item_free; item_map++)
		{
			struct shader_texture_animation const *item_animation =
				&TAG_BLOCK_GET_ELEMENT(&item_shader->generic.maps, item_map,
					struct shader_transparent_generic_map)->map_animation;

			item_free = item_animation->u_scale == 0.0f && item_animation->v_scale == 0.0f &&
				item_animation->r_scale == 0.0f;
		}
	}
	else
	{
		struct shader_transparent_chicago_definition const *item_shader =
			(struct shader_transparent_chicago_definition *)
				shader_get_and_verify_type(shader, _shader_type_transparent_chicago);

		item_layers = item_shader->chicago.extra_layers.count;
		item_flags = item_shader->chicago.flags;
		item_radiosity = item_shader->shader.radiosity.flags;
		item_maps = item_shader->chicago.maps.count;
		for (item_map = 0; item_map < item_maps && item_free; item_map++)
		{
			struct shader_texture_animation const *item_animation =
				&TAG_BLOCK_GET_ELEMENT(&item_shader->chicago.maps, item_map,
					struct shader_transparent_chicago_map)->map_animation;

			item_free = item_animation->u_scale == 0.0f && item_animation->v_scale == 0.0f &&
				item_animation->r_scale == 0.0f;
		}
	}
	facts->eligible = item_layers == 0 &&
		!TEST_FLAG(item_radiosity, _shader_radiosity_FILTHY_transparent_lit_bit) &&
		(item_flags &
			(FLAG(_shader_transparent_flag_numeric_bit) |
			FLAG(_shader_transparent_flag_scale_first_map_with_distance_bit) |
			FLAG(_shader_transparent_flag_first_map_is_in_screenspace_bit))) == 0;
	facts->time_free = facts->eligible && item_free;
	facts->permutation = shader_get_vertex_shader_permutation(shader);
	facts->decal = shader_is_decal((struct shader *)shader) != 0;
	facts->water_decal = shader_is_water_decal((struct shader *)shader) != 0;
	facts->entry = dc_native_material(shader);
}

/* TRUE: the group drawn (its pending status already cleared) */
static boolean __attribute__((noinline)) transparent_short_group(
	struct transparent_geometry_group *group)
{
	struct shader const *shader = group->shader;
	struct transparent_short_shader *facts;
	struct render_skinning skinning;
	float item_rows[11][4];
	float const item_time = global_frame_parameters.game_time_sec;
	short vertex_type;

	/* (the body's test for an item, less the shader's: a group of no queue
	is the long way's too, as is a target other than the screen) */
	if (!shader ||
		(shader->base.type != _shader_type_transparent_generic && shader->base.type != _shader_type_transparent_chicago) ||
		!group->vertex_buffer || group->triangle_buffer || group->dynamic_triangle_buffer_index < 0 ||
		group->animation || group->node_matrices || group->effect_type != 0 ||
		group->model_base_map_scale.i != 1.0f || group->model_base_map_scale.j != 1.0f ||
		!rasterizer_debug_options.draw_environment_fog || global_window_parameters.rasterizer_target != 0 ||
		(group->geometry_flags &
			(FLAG(_rasterizer_geometry_sky_bit) | FLAG(_rasterizer_geometry_first_person_bit) |
			FLAG(_rasterizer_geometry_no_zbuffer_bit) | FLAG(_rasterizer_geometry_viewspace_bit) |
			FLAG(_rasterizer_geometry_no_queue_bit))) != 0)
	{
		return FALSE;
	}
	facts = &transparent_short_shaders[((unsigned long)shader >> 4) & (TRANSPARENT_SHORT_SHADERS - 1)];
	if (facts->shader != shader || facts->generation != dc_native_materials_generation)
	{
		transparent_short_facts(shader, facts);
		if (!facts->entry)
		{
			facts->shader = NULL;
			return FALSE;
		}
		facts->shader = shader;
		facts->generation = dc_native_materials_generation;
	}
#ifdef HALO_DC_TRANSPARENT_SHORT_CHECK
	{
		/* (the facts found the body's way now, against the kept) */
		struct transparent_short_shader now;

		transparent_short_check.groups++;
		transparent_short_facts(shader, &now);
		if ((now.eligible != facts->eligible || now.time_free != facts->time_free ||
			now.permutation != facts->permutation || now.decal != facts->decal ||
			now.water_decal != facts->water_decal || now.entry != facts->entry) &&
			transparent_short_check.facts_differ++ < 8)
		{
			printf("halo: transparent short check: a shader's kept facts differ\n");
		}
	}
#endif
	if (!facts->eligible)
		return FALSE;
	vertex_type = rasterizer_transparent_geometry_get_primary_vertex_type(group);
	if (!dc_native_item_rows_ready(shader, facts->entry, vertex_type, facts->permutation,
		group->shader_permutation_index, item_time, facts->time_free))
	{
		return FALSE;
	}
#ifdef HALO_DC_TRANSPARENT_SHORT_CHECK
	/* (the check: ready, and drawn the long way) */
	transparent_short_check.short_ready++;
	if (!(transparent_short_check.groups & 4095))
		printf("halo: transparent short check: %lu groups, %lu ready, %lu facts differ\n",
			transparent_short_check.groups, transparent_short_check.short_ready, transparent_short_check.facts_differ);
	return FALSE;
#endif
	if (!DC_TRANSPARENT_SHORT)
		return FALSE;
	/* (the body's, for a generic or chicago shader: its multipass test is a
	model's alone) */
	if (!rasterizer_debug_options.active_camouflage_multipass_enabled && !facts->water_decal)
		rasterizer_active_camouflage_cache_primary_render_target();
	SetRenderStateSmart(D3DRS_ZENABLE, TRUE);
	SetRenderStateSmart(D3DRS_ZWRITEENABLE, FALSE);
	SetRenderStateSmart(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
	SetRenderStateSmart(D3DRS_ZBIAS, facts->decal ? rasterizer_debug_options.zbias : 0);
	dc_native_material_draw_begin_entry(shader, facts->entry);
	if (!dc_native_item_rows(vertex_type, facts->permutation, group->shader_permutation_index, 0, item_time,
		facts->time_free, item_rows))
	{
		/* (a texture not as kept: the long way, which makes the same calls
		again, as they were) */
		dc_native_material_draw_end();
		return FALSE;
	}
	skinning.node_matrix_count = 1;
	skinning.node_matrices = global_identity4x3;
	rasterizer_set_model_skinning(&skinning);
	if (group->lighting)
		rasterizer_set_model_lighting(group->lighting);
#ifdef HALO_DC_TRANSPARENT_COMPOSITE
	dc_native_transparent_base_map_scale[0] = group->model_base_map_scale.i;
	dc_native_transparent_base_map_scale[1] = group->model_base_map_scale.j;
#endif
	IDirect3DDevice8_SetVertexShaderConstant(global_d3d_device, VSH_CONSTANTS__TEXSCALE_OFFSET, item_rows, 11);
	rasterizer_transparent_geometry_group_draw__internal(group, FALSE);
	dc_native_material_draw_end();
#ifdef HALO_DC_FP_STENCIL_BUILT
	if (DC_FP_STENCIL)
		dc_native_fp_transparent_depth(DC_FP_DEPTH_MODEL);
#endif
	return TRUE;
}
#endif

#ifdef DC_GLASS_SHORT_BUILT
/* port: (phase GL, build.py --glass-short) a structure glass pane whose shader's first pane of the frame kept its
sub-draws' set-up, by a function of its own, not the group draw's 17.8 KB body: the body's calls for such a group in
its order (the camouflage's copy, the skinning and lighting, the depth states, the material's begin, the glass
case's one draw call, the material's end); a pane with no kept set-up goes the long way, which keeps one. The check
build compares the case's draw (below), so takes the long way */
static boolean glass_pane_eligible(
	struct transparent_geometry_group const *group,
	boolean dirty)
{
	struct shader_transparent_glass_definition const *glass =
		(struct shader_transparent_glass_definition const *)group->shader;

	/* (a structure pane: the structure's vertices, a dynamic list; port: (phase GW, --model-glass-short) or a model's
	group: its part's strips, skinned by its node matrices) */
	boolean structure = !group->triangle_buffer && group->dynamic_triangle_buffer_index >= 0 && !group->node_matrices &&
		!group->animation;

#ifdef DC_MODEL_GLASS_SHORT_BUILT
	/* (a model's: its object's functions, which no glass sub-draw reads) */
	if (DC_MODEL_GLASS_SHORT && group->triangle_buffer && group->dynamic_triangle_buffer_index < 0)
		structure = TRUE;
#endif
	return group->vertex_buffer && structure && group->effect_type == 0 &&
		!group->active_camouflage_transparent_source_object_index && !dirty &&
		((group->model_base_map_scale.i == 1.0f && group->model_base_map_scale.j == 1.0f) || group->triangle_buffer) &&
		glass->reflection_type != _shader_transparent_glass_reflection_type_dynamic_mirror &&
		global_window_parameters.rasterizer_target == 0 &&
		(group->geometry_flags &
			(FLAG(_rasterizer_geometry_sky_bit) | FLAG(_rasterizer_geometry_first_person_bit) |
			FLAG(_rasterizer_geometry_no_zbuffer_bit) | FLAG(_rasterizer_geometry_viewspace_bit) |
			FLAG(_rasterizer_geometry_no_queue_bit))) == 0;
}

/* port: (phase GW) a pane's extra key: a model's, its base map scale (the tint's and diffuse's maps by it, which the
keep holds); 0 for the structure's */
static unsigned long glass_pane_key(
	struct transparent_geometry_group const *group)
{
	unsigned long const *words = (unsigned long const *)&group->model_base_map_scale;
	unsigned long const *forward = (unsigned long const *)&global_window_parameters.camera.forward;
	unsigned long hash;

	if (!group->triangle_buffer)
		return 0;
	hash = (((2166136261UL ^ words[0]) * 16777619UL) ^ words[1]) * 16777619UL;
	/* (port: phase MG: and the view's forward, which a model's reflection sub-draw puts in its pixel shader's colour
	(the view direction's, unbumped), kept in its set-up: a keep made in one view is not another's. The structure's
	reflection sends nothing natively (GL)) */
	hash = (((((hash ^ forward[0]) * 16777619UL) ^ forward[1]) * 16777619UL) ^ forward[2]) * 16777619UL;
	return (hash | 1) & ~(4UL | 8UL | 16UL);
}

#ifndef HALO_DC_GLASS_SHORT_CHECK
/* TRUE: the pane drawn (its pending status already cleared) */
static boolean __attribute__((noinline)) glass_short_group(
	struct transparent_geometry_group *group)
{
	struct shader const *shader = group->shader;
	struct render_skinning skinning;
	short vertex_type;

	if (!DC_GLASS_SHORT || !shader || shader->base.type != _shader_type_transparent_glass ||
		group->previous_group_presorted_index != NONE || group->next_group_presorted_index != NONE ||
		!glass_pane_eligible(group, FALSE))
	{
		return FALSE;
	}
#ifdef DC_GLASS_FLAT_BUILT
	/* port: (phase GT's A1 and A2, build.py --glass-flat, --glass-off; the user, 2026-12-10: "Carousel glass as a plain tint
	should be fine"; cut tier 2-3, A2 4) at 3 and 4 views a structure pane (the structure's vertices, a dynamic list) drawn as one
	flat colour, its shader's (dc_native_glass_flat_draw), no sub-draw set up; or (A2) not drawn. Its first pane of a shader goes
	the long way, which notes the colour; one the flat draw declines too. 1 and 2 views as before. (the project plan D287, --glass-cut-maps;
	the user, 2026-12-12: "Cut the glass on carousel") a map whose converter marked it (the MATL effects record's flags: Carousel's
	own converter words) takes A2 in place of A1. (the project plan D285, GT-2V, the user, 2026-12-16: "Both glass maps") A1 reads at 2 views
	too (DC_GLASS_FLAT_VIEWS); A2 and the map cut keep 3 and 4 (DC_GLASS_CUT_VIEWS) */
	if (((DC_GLASS_FLAT && main_get_window_count() >= DC_GLASS_FLAT_VIEWS) ||
		(DC_GLASS_OFF && main_get_window_count() >= DC_GLASS_CUT_VIEWS)) && !group->triangle_buffer && group->vertex_buffer &&
		group->dynamic_triangle_buffer_index >= 0 &&
		!(rasterizer_transparent_batch_count > 1 && rasterizer_transparent_batch[0] == group))
	{
		if (((DC_GLASS_OFF || DC_GLASS_CUT_MAP) && main_get_window_count() >= DC_GLASS_CUT_VIEWS) ||
			(DC_GLASS_FLAT && rasterizer_draw_dynamic_triangles_flat(group->dynamic_triangle_buffer_index,
				group->first_triangle_index, group->triangle_count, group->vertex_buffer, group->shader)))
		{
			rasterizer_xbox_transparent_geometry_globals.last_source_object_index = group->source_object_index;
			return TRUE;
		}
	}
#endif
	vertex_type = rasterizer_transparent_geometry_get_primary_vertex_type(group);
	dc_native_material_draw_begin(group->shader, FALSE);
	dc_native_glass_key(glass_pane_key(group));
	if (!dc_native_glass_ready(shader, group->shader_permutation_index, group->lightmap, group->geometry_flags,
		vertex_type))
	{
		dc_native_material_draw_end();
		return FALSE;
	}
	/* (the body's: its camouflage's copy, for a shader not water's) */
	if (!rasterizer_debug_options.active_camouflage_multipass_enabled && !shader_is_water_decal(group->shader))
		rasterizer_active_camouflage_cache_primary_render_target();
	/* (the body's skinning: a model's node matrices; port: phase GW) */
	if (group->node_matrices && group->node_matrix_count)
	{
		skinning.node_matrix_count = group->node_matrix_count;
		skinning.node_matrices = group->node_matrices;
	}
	else
	{
		skinning.node_matrix_count = 1;
		skinning.node_matrices = global_identity4x3;
	}
	rasterizer_set_model_skinning(&skinning);
	if (group->lighting)
		rasterizer_set_model_lighting(group->lighting);
	SetRenderStateSmart(D3DRS_ZENABLE, TRUE);
	SetRenderStateSmart(D3DRS_ZWRITEENABLE, FALSE);
	SetRenderStateSmart(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
	SetRenderStateSmart(D3DRS_ZBIAS, shader_is_decal(group->shader) ? rasterizer_debug_options.zbias : 0);
#ifdef HALO_DC_TRANSPARENT_COMPOSITE
	dc_native_transparent_base_map_scale[0] = group->model_base_map_scale.i;
	dc_native_transparent_base_map_scale[1] = group->model_base_map_scale.j;
#endif
	dc_native_glass_key(glass_pane_key(group));
	/* (port: phase TG: a structure pane's set-up reads no time or object: its keep may serve later frames) */
	dc_native_glass_carry(!group->triangle_buffer);
	if (dc_native_glass_begin(shader, group->shader_permutation_index, group->lightmap, group->geometry_flags,
		vertex_type) == 2)
	{
#ifdef DC_GLASS_PANE_WHOLE_BUILT
		/* port: (phase GP, --glass-pane-whole) a structure pane's draw straight to the native draw, the device's
		chain (draw__internal's, the stream and index binds) skipped: what draw__internal calls for it, a dynamic list
		of the structure's vertices, not batched */
		if (!(DC_GLASS_PANE_WHOLE && !group->triangle_buffer && group->vertex_buffer &&
			group->dynamic_triangle_buffer_index >= 0 &&
			!(rasterizer_transparent_batch_count > 1 && rasterizer_transparent_batch[0] == group) &&
			rasterizer_draw_dynamic_triangles_native(group->dynamic_triangle_buffer_index, group->first_triangle_index,
				group->triangle_count, group->vertex_buffer)))
#endif
		rasterizer_transparent_geometry_group_draw__internal(group, FALSE);
	}
	dc_native_glass_end();
	dc_native_material_draw_end();
#ifdef HALO_DC_FP_STENCIL_BUILT
	if (DC_FP_STENCIL)
		dc_native_fp_transparent_depth(DC_FP_DEPTH_MODEL);
#endif
	rasterizer_xbox_transparent_geometry_globals.last_source_object_index = group->source_object_index;
	return TRUE;
}
#endif
#endif

#ifdef DC_SMALL_GLASS_BUILT
/* port: (phase SGP, build.py --small-glass-pass; an internal note section 4; cut tier 2) a transparent part of an object
under 32 px in this view (no device, no first person: render_objects.c noted it in the group at the submit) as one flat pass,
its shader's own colour and blend (dc_native_small_glass_draw): the glass's three sub-draws and the over shield's layers are not
set up. TRUE: drawn (its pending status already cleared). A part it declines (no noted colour yet: the long way notes it; a
shader of another kind; a linked or effect group) goes the long way as before */
static boolean small_glass_group(
	struct transparent_geometry_group *group)
{
	struct shader const *shader = group->shader;
	struct render_skinning skinning;

#ifdef HALO_DC_SMALL_GLASS_PRINT
	/* (pictures and checks: each shader of a small object's part told the first time, its name, type, triangles and what
	stands in the way) */
	if (group->reserved9E[0] && shader)
	{
		extern char const *halo_dc_probe_tag_name_of(void const *data); /* (needs --probe-define HALO_DC_PROBE_TP_NAMES) */
		static void const *told[24];
		int k;

		for (k = 0; k < 24 && told[k] && told[k] != shader; k++)
			;
		if (k < 24 && !told[k])
		{
			told[k] = shader;
			printf("halo: small glass group: %s type %d triangles %ld tb %d dyn %ld effect %d camo %ld prev %d next %d flags %lx\n",
				halo_dc_probe_tag_name_of(shader), (int)shader->base.type, group->triangle_count, group->triangle_buffer != NULL,
				group->dynamic_triangle_buffer_index, (int)group->effect_type,
				group->active_camouflage_transparent_source_object_index, (int)group->previous_group_presorted_index,
				(int)group->next_group_presorted_index, (unsigned long)group->geometry_flags);
			if (shader->base.type == _shader_type_transparent_generic &&
				((struct shader_transparent_generic_definition const *)shader)->generic.extra_layers.count)
			{
				struct tag_block const *layers = &((struct shader_transparent_generic_definition const *)shader)->generic.extra_layers;
				short layer;

				for (layer = 0; layer < layers->count; layer++)
				{
					long index = TAG_BLOCK_GET_ELEMENT(layers, layer, struct tag_reference)->index;
					struct shader const *layer_shader = index == NONE ? NULL : shader_definition_get(index);
					struct dc_material_entry const *entry = layer_shader ? dc_native_material(layer_shader) : NULL;

					printf("halo: small glass layer %d: %s type %d material %d means %08lx %08lx %08lx %08lx\n", (int)layer,
						layer_shader ? halo_dc_probe_tag_name_of(layer_shader) : "-", layer_shader ? (int)layer_shader->base.type : -1,
						entry ? (int)entry->type : -1, entry ? (unsigned long)entry->means[0] : 0UL,
						entry ? (unsigned long)entry->means[1] : 0UL, entry ? (unsigned long)entry->means[2] : 0UL,
						entry ? (unsigned long)entry->means[3] : 0UL);
				}
			}
		}
	}
#endif
	if (!group->reserved9E[0] || !shader || !group->triangle_buffer || !group->vertex_buffer ||
		group->dynamic_triangle_buffer_index >= 0 || group->effect_type != 0 ||
		group->active_camouflage_transparent_source_object_index || group->cortana_hack ||
		group->previous_group_presorted_index != NONE || group->next_group_presorted_index != NONE ||
		global_window_parameters.rasterizer_target != 0 ||
		(shader->base.type != _shader_type_transparent_glass && shader->base.type != _shader_type_transparent_generic &&
			shader->base.type != _shader_type_transparent_chicago) ||
		(group->geometry_flags &
			(FLAG(_rasterizer_geometry_sky_bit) | FLAG(_rasterizer_geometry_first_person_bit) |
			FLAG(_rasterizer_geometry_no_zbuffer_bit) | FLAG(_rasterizer_geometry_viewspace_bit) |
			FLAG(_rasterizer_geometry_no_queue_bit))) != 0)
	{
		return FALSE;
	}
	if (group->node_matrices && group->node_matrix_count)
	{
		skinning.node_matrix_count = group->node_matrix_count;
		skinning.node_matrices = group->node_matrices;
	}
	else
	{
		skinning.node_matrix_count = 1;
		skinning.node_matrices = global_identity4x3;
	}
	rasterizer_set_model_skinning(&skinning);
	if (!dc_native_small_glass_draw(shader, group->triangle_buffer, group->first_triangle_index, group->triangle_count,
		group->vertex_buffer))
	{
		return FALSE;
	}
	rasterizer_xbox_transparent_geometry_globals.last_source_object_index = group->source_object_index;
	return TRUE;
}
#endif

#ifdef DC_MODEL_TRANSPARENT_SHORT_BUILT
/* port: (phase GW, build.py --model-transparent-short; the maintainer's FO1-T and CAR's FC) a model's generic or chicago
group by GL's keep: its shader's first such group of the frame (by its permutation, flags, vertex type, the fade, and
its model's base map scale and its object's function values and colours, which its set-up reads) drawn the whole way
and its set-up kept, a later one
one draw call from the kept set-up. Its part's strips, skinned (or, an immediate group, as its model left them); no
extra layer, not numeric or lit, its first map by neither the screen nor the distance, no effect, first person, sky,
view space or no z-buffer */
static boolean model_transparent_eligible(
	struct transparent_geometry_group const *group,
	boolean dirty)
{
	struct shader const *shader = group->shader;
	char const *bytes = (char const *)shader;
	int reason = 0;

	if (!DC_MODEL_TRANSPARENT_SHORT || !shader || (shader->base.type != _shader_type_transparent_generic &&
		shader->base.type != _shader_type_transparent_chicago))
	{
		return FALSE;
	}
	if (!group->triangle_buffer || group->dynamic_triangle_buffer_index >= 0)
	{
#ifdef HALO_DC_GLASS_SHORT_COUNT
		/* (port: phase MG's count: an object's group not of its part's strips) */
		if (group->node_matrices || group->animation)
			dc_native_glass_refused(11);
#endif
		return FALSE;
	}
	if (dirty || !group->vertex_buffer || group->effect_type != 0 || group->active_camouflage_transparent_source_object_index ||
		group->cortana_hack)
		reason = 1;
	else if (group->previous_group_presorted_index != NONE || group->next_group_presorted_index != NONE)
		reason = 2;
	else if (global_window_parameters.rasterizer_target != 0)
		reason = 4;
	else if (group->geometry_flags & (FLAG(_rasterizer_geometry_first_person_bit) | FLAG(_rasterizer_geometry_sky_bit) |
		FLAG(_rasterizer_geometry_viewspace_bit) | FLAG(_rasterizer_geometry_no_zbuffer_bit)))
		reason = 5;
	/* (the transparent shaders' common head: its flags at 0x29, its extra layers at 0x48. port: (phase MG) with
	--model-transparent-layers a shader with extra layers too (its layers drawn by their own group draws first, as the
	body draws them; its own draw from its keep after them), with --model-transparent-numeric a numeric one (its
	digit in the key) and with --model-transparent-lit a lit one (its lighting set as the body sets it, which its
	native draw does not read)) */
	else if (((struct tag_block const *)(bytes + 0x48))->count && !DC_MODEL_TRANSPARENT_LAYERS)
		reason = 6;
	else if (*(byte const *)(bytes + 0x29) & (FLAG(_shader_transparent_flag_first_map_is_in_screenspace_bit) |
		FLAG(_shader_transparent_flag_scale_first_map_with_distance_bit)))
		reason = 7;
	else if ((*(byte const *)(bytes + 0x29) & FLAG(_shader_transparent_flag_numeric_bit)) && !DC_MODEL_TRANSPARENT_NUMERIC)
		reason = 10;
	else if (TEST_FLAG(shader->base.radiosity.flags, _shader_radiosity_FILTHY_transparent_lit_bit) &&
		!DC_MODEL_TRANSPARENT_LIT)
		reason = 8;
	/* (the set-up writes the fade's row only with the environment's fog drawn, as in play) */
	else if (!rasterizer_debug_options.draw_environment_fog)
		reason = 9;
#ifdef HALO_DC_GLASS_SHORT_COUNT
	if (reason)
		dc_native_glass_refused(reason);
#endif
	return reason == 0;
}

/* (the shader's fade source, 1-4, or 0: its fade a function value of the group's object (a light fixture's cone, by
its power), which its set-up writes to c[-82].z alone) */
static short model_transparent_fade_source(
	struct transparent_geometry_group const *group)
{
	short source;

	if (!group->animation || !group->animation->values)
		return 0;
	source = group->shader->base.type == _shader_type_transparent_chicago ?
		((struct shader_transparent_chicago_definition const *)group->shader)->chicago.framebuffer_fade_source :
		((struct shader_transparent_generic_definition const *)group->shader)->generic.framebuffer_fade_source;
	return source > 0 && source < NUMBER_OF_SHADER_ANIMATION_SOURCES ? source : 0;
}

/* (a function value a map's animation or a stage reads, into the hash) */
static unsigned long model_transparent_hash_source(
	unsigned long hash,
	struct transparent_geometry_group const *group,
	short source)
{
	if (source > 0 && source < NUMBER_OF_SHADER_ANIMATION_SOURCES && group->animation->values)
		return (hash ^ ((unsigned long const *)group->animation->values)[source - 1]) * 16777619UL;
	return (hash ^ (unsigned long)(unsigned short)source) * 16777619UL;
}

/* port: (phase MG) the shader's extra layers (0 without --model-transparent-layers: refused) */
static long model_transparent_layers(
	struct shader const *shader)
{
	return ((struct tag_block const *)((char const *)shader + 0x48))->count;
}

/* port: (phase MG, --model-transparent-numeric) a numeric shader's digit, the map sequence its set-up binds, as the
body finds it; a shader not numeric, its permutation (which the keep's slot holds already) */
static short model_transparent_digit(
	struct transparent_geometry_group const *group)
{
	struct shader const *shader = group->shader;
	short sequence = group->shader_permutation_index;
	short frame_count, function_index, counter_limit, counter_value, digit_index;
	struct bitmap_group const *bitmap_group;

	if (!(*((byte const *)shader + 0x29) & FLAG(_shader_transparent_flag_numeric_bit)) || !group->animation)
		return sequence;
	if (shader->base.type == _shader_type_transparent_chicago)
	{
		struct shader_transparent_chicago_definition const *chicago =
			(struct shader_transparent_chicago_definition const *)shader;

		if (chicago->chicago.maps.count <= 0)
			return sequence;
		if (TEST_FLAG(chicago->chicago.extra_flags, _shader_transparent_chicago_extra_flag_numeric_countdown_timer_bit))
			return numeric_countdown_timer_get(group->shader_permutation_index);
		bitmap_group = bitmap_group_get(TAG_BLOCK_GET_ELEMENT(&chicago->chicago.maps, 0,
			struct shader_transparent_chicago_map)->map.index);
		counter_limit = chicago->chicago.numeric_counter_limit;
	}
	else
	{
		struct shader_transparent_generic_definition const *generic =
			(struct shader_transparent_generic_definition const *)shader;

		if (generic->generic.maps.count <= 0)
			return sequence;
		bitmap_group = bitmap_group_get(TAG_BLOCK_GET_ELEMENT(&generic->generic.maps, 0,
			struct shader_transparent_generic_map)->map.index);
		counter_limit = generic->generic.numeric_counter_limit;
	}
	frame_count = (short)bitmap_group->bitmaps.count;
	if (frame_count <= 0)
		return sequence;
	function_index = frame_count == 8 ? 3 : 0;
	counter_value = PIN(fast_ftol(floor(counter_limit*group->animation->values[function_index] + 0.5f)), 0, counter_limit);
	for (digit_index = 0; digit_index < group->shader_permutation_index; digit_index++)
		counter_value /= frame_count;
#ifdef HALO_DC_FP_SCREENS_OPAQUE_CHECK
	/* port: (phase FPS's check: the frame bound, against the opaque path's) */
	if (TEST_FLAG(group->geometry_flags, _rasterizer_geometry_first_person_bit))
		dc_native_fp_screens_check_group(group->animation->values, shader, group->shader_permutation_index,
			counter_value%frame_count);
#endif
	return counter_value%frame_count;
}

/* port: (phase CM4-L) dc_fp_numeric_chicago_frame is models.c's, not the model keep's: it was inside the keep's #ifdef, so a
build with --no-glass-short (which takes the keep off) did not link. The keep's block closes here and opens again after it */
#endif

#ifdef HALO_DC_FP_SCREENS_OPAQUE_BUILT
/* port: (phase FPS: models.c's first-person screens' frames) a numeric chicago shader's frame at this permutation (the
digit's place) and these function values, as the group draw binds it: -1, not a numeric chicago shader */
int dc_fp_numeric_chicago_frame(
	struct shader const *shader,
	short permutation,
	real const *values)
{
	struct shader_transparent_chicago_definition const *chicago;
	struct bitmap_group const *bitmap_group;
	short frame_count, function_index, counter_limit, counter_value, digit_index;

	if (shader->base.type != _shader_type_transparent_chicago ||
		!(*((byte const *)shader + 0x29) & FLAG(_shader_transparent_flag_numeric_bit)))
		return -1;
	chicago = (struct shader_transparent_chicago_definition const *)shader;
	if (chicago->chicago.maps.count <= 0)
		return 0;
	if (TEST_FLAG(chicago->chicago.extra_flags, _shader_transparent_chicago_extra_flag_numeric_countdown_timer_bit))
		return numeric_countdown_timer_get(permutation);
	bitmap_group = bitmap_group_get(TAG_BLOCK_GET_ELEMENT(&chicago->chicago.maps, 0,
		struct shader_transparent_chicago_map)->map.index);
	frame_count = (short)bitmap_group->bitmaps.count;
	if (frame_count <= 0 || !values)
		return 0;
	function_index = frame_count == 8 ? 3 : 0;
	counter_limit = chicago->chicago.numeric_counter_limit;
	counter_value = PIN(fast_ftol(floor(counter_limit*values[function_index] + 0.5f)), 0, counter_limit);
	for (digit_index = 0; digit_index < permutation; digit_index++)
		counter_value /= frame_count;
	return counter_value%frame_count;
}
#endif

#ifdef DC_MODEL_TRANSPARENT_SHORT_BUILT
/* (the group's own inputs its set-up reads, hashed: its model's base map scale (the maps' coordinates), the function
values its maps' animations read, and a generic shader's stages' (a stage's colour by the A function, or by an
object colour); its fade's value is not in the key: the short function writes it and the replay reads it, each
group's own, bit 2 of the key saying so) */
#ifdef DC_MODEL_TRANSPARENT_ROWS_BUILT
/* (port: phase N159's LI-T: bit 4 of the key's second byte (16): its maps' rows written per group, the replay reads
them; else clear) */
static int model_transparent_time(struct transparent_geometry_group const *group);
#define MODEL_TRANSPARENT_ROWS_BIT(group, hash) (model_transparent_time(group) == 1 ? (hash) | 16 : (hash) & ~16UL)
#else
#define MODEL_TRANSPARENT_ROWS_BIT(group, hash) (hash)
#endif
static unsigned long model_transparent_key(
	struct transparent_geometry_group const *group)
{
	unsigned long hash = 2166136261UL;
	unsigned long const *words = (unsigned long const *)&group->model_base_map_scale;
	int k;

	hash = (hash ^ words[0]) * 16777619UL;
	hash = (hash ^ words[1]) * 16777619UL;
	/* (port: phase MG: a numeric shader's digit, the map its set-up binds; a shader of extra layers, bit 3: its own
	draw after its layers', which leave no shader's entry drawing) */
	hash = (hash ^ (unsigned long)(unsigned short)model_transparent_digit(group)) * 16777619UL;
	if (model_transparent_layers(group->shader))
		hash |= 8;
	else
		hash &= ~8UL;
	hash = MODEL_TRANSPARENT_ROWS_BIT(group, hash);
	if (!group->animation)
		return (hash | 1) & ~4UL;
	if (group->shader->base.type == _shader_type_transparent_chicago)
	{
		struct shader_transparent_chicago_definition const *chicago =
			(struct shader_transparent_chicago_definition const *)group->shader;

		for (k = 0; k < chicago->chicago.maps.count; k++)
		{
			struct shader_texture_animation const *animation = &TAG_BLOCK_GET_ELEMENT(&chicago->chicago.maps, k,
				struct shader_transparent_chicago_map)->map_animation;

			hash = model_transparent_hash_source(hash, group, animation->u_source);
			hash = model_transparent_hash_source(hash, group, animation->v_source);
			hash = model_transparent_hash_source(hash, group, animation->r_source);
		}
	}
	else
	{
		struct shader_transparent_generic_definition const *generic =
			(struct shader_transparent_generic_definition const *)group->shader;

		for (k = 0; k < generic->generic.maps.count; k++)
		{
			struct shader_texture_animation const *animation = &TAG_BLOCK_GET_ELEMENT(&generic->generic.maps, k,
				struct shader_transparent_generic_map)->map_animation;

			hash = model_transparent_hash_source(hash, group, animation->u_source);
			hash = model_transparent_hash_source(hash, group, animation->v_source);
			hash = model_transparent_hash_source(hash, group, animation->r_source);
		}
		for (k = 0; k < generic->generic.stages.count && k < MAXIMUM_SHADER_TRANSPARENT_GENERIC_STAGES; k++)
		{
			struct shader_transparent_generic_stage const *stage = TAG_BLOCK_GET_ELEMENT(&generic->generic.stages, k,
				struct shader_transparent_generic_stage);
			short source = stage->constant_color0_animation_source;

			if (TEST_FLAG(stage->flags, _shader_transparent_generic_stage_flag_a_out_controls_color0_animation_bit))
				hash = model_transparent_hash_source(hash, group, 1);
			if (source > 0 && source < NUMBER_OF_SHADER_ANIMATION_SOURCES && group->animation->colors)
			{
				unsigned long const *color = (unsigned long const *)&group->animation->colors[source - 1];

				hash = (hash ^ color[0]) * 16777619UL;
				hash = (hash ^ color[1]) * 16777619UL;
				hash = (hash ^ color[2]) * 16777619UL;
			}
		}
	}
	hash = MODEL_TRANSPARENT_ROWS_BIT(group, hash);
	return model_transparent_fade_source(group) ? (hash | 1) | 4 : (hash | 1) & ~4UL;
}

#ifdef DC_MODEL_TRANSPARENT_CARRY_BUILT
/* port: (phase N159's SH, --model-transparent-carry) a map's animation that reads no time: each of u, v and r a constant
function (one or zero: periodic_function_evaluate's 1 and 0) or no scale; its object's function values, which it may
read, are in the keep's key */
static boolean model_transparent_animation_timeless(
	struct shader_texture_animation const *animation)
{
	return (animation->u_function <= 1 || animation->u_scale == 0.0f) &&
		(animation->v_function <= 1 || animation->v_scale == 0.0f) &&
		(animation->r_function <= 1 || animation->r_scale == 0.0f);
}

/* port: (phase N159's SH) what of time the group's set-up reads: 0 none, so its keep (the key holding what it reads of
its object) is the same set-up in a later frame while its maps are as kept (TG's carry, dc_xbox_native.c
glass_slot_current): every map's animation timeless, a generic shader's every stage's colour by A out (in the key), by
a constant function or equal at both ends; no extra layers, not numeric (the countdown reads the clock). 1 (LI-T,
--model-transparent-rows): time only in its maps' animations, their rows (c[-81..-74]) written per group by its short
function (model_transparent_rows) and read by the replay; -1 any other */
static int model_transparent_time(
	struct transparent_geometry_group const *group)
{
	struct shader const *shader = group->shader;
	int time = 0;
	long k;

	if (model_transparent_layers(shader) || (*((byte const *)shader + 0x29) & FLAG(_shader_transparent_flag_numeric_bit)))
		return -1;
	if (shader->base.type == _shader_type_transparent_chicago)
	{
		struct shader_transparent_chicago_definition const *chicago =
			(struct shader_transparent_chicago_definition const *)shader;

		for (k = 0; k < chicago->chicago.maps.count; k++)
		{
			if (!model_transparent_animation_timeless(&TAG_BLOCK_GET_ELEMENT(&chicago->chicago.maps, k,
				struct shader_transparent_chicago_map)->map_animation))
				time = 1;
		}
		return time;
	}
	else
	{
		struct shader_transparent_generic_definition const *generic =
			(struct shader_transparent_generic_definition const *)shader;

		for (k = 0; k < generic->generic.maps.count; k++)
		{
			if (!model_transparent_animation_timeless(&TAG_BLOCK_GET_ELEMENT(&generic->generic.maps, k,
				struct shader_transparent_generic_map)->map_animation))
				time = 1;
		}
		for (k = 0; k < generic->generic.stages.count; k++)
		{
			struct shader_transparent_generic_stage const *stage = TAG_BLOCK_GET_ELEMENT(&generic->generic.stages, k,
				struct shader_transparent_generic_stage);

			if (!TEST_FLAG(stage->flags, _shader_transparent_generic_stage_flag_a_out_controls_color0_animation_bit) &&
				stage->constant_color0_animation_function > 1 &&
				memcmp(&stage->constant_color0, &stage->constant_color1, sizeof(stage->constant_color0)) != 0)
				return -1;
		}
		return time;
	}
}
#ifdef DC_MODEL_TRANSPARENT_ROWS_BUILT
/* port: (phase N159's LI-T, --model-transparent-rows) a time-animated group's maps' rows, c[-81..-74], as its set-up
writes them (the generic and chicago cases of the group draw: a map past the first, or a 2D first map, by its
animation at the frame's time; any other identity; the first map's screen space and distance scale are refused) */
static void model_transparent_rows(
	struct transparent_geometry_group const *group)
{
	struct shader const *shader = group->shader;
	boolean chicago = shader->base.type == _shader_type_transparent_chicago;
	struct tag_block const *maps = chicago ? &((struct shader_transparent_chicago_definition const *)shader)->chicago.maps :
		&((struct shader_transparent_generic_definition const *)shader)->generic.maps;
	boolean flat = chicago ?
		((struct shader_transparent_chicago_definition const *)shader)->chicago.type == _shader_transparent_chicago_type_2d_map :
		((struct shader_transparent_generic_definition const *)shader)->generic.type == _shader_transparent_generic_type_2d_map;
	real vsh_constants__texanim[8][4];
	short map_index;

	for (map_index = 0; map_index < NUMBER_OF_SHADER_TRANSPARENT_MAPS; map_index++)
	{
		if (map_index < maps->count && (map_index > 0 || flat))
		{
			struct shader_texture_animation const *animation;
			real_vector2d map_scale;
			real u_offset, v_offset, rotation;

			if (chicago)
			{
				struct shader_transparent_chicago_map const *map = TAG_BLOCK_GET_ELEMENT(maps, map_index,
					struct shader_transparent_chicago_map);

				map_scale.i = map->map_u_scale;
				map_scale.j = map->map_v_scale;
				u_offset = map->map_u_offset;
				v_offset = map->map_v_offset;
				rotation = map->map_rotation;
				animation = &map->map_animation;
			}
			else
			{
				struct shader_transparent_generic_map const *map = TAG_BLOCK_GET_ELEMENT(maps, map_index,
					struct shader_transparent_generic_map);

				map_scale.i = map->map_u_scale;
				map_scale.j = map->map_v_scale;
				u_offset = map->map_u_offset;
				v_offset = map->map_v_offset;
				rotation = map->map_rotation;
				animation = &map->map_animation;
			}
			map_scale.i *= group->model_base_map_scale.i;
			map_scale.j *= group->model_base_map_scale.j;
			shader_texture_animation_evaluate(animation, group->animation, map_scale.i, map_scale.j, u_offset, v_offset,
				rotation, global_frame_parameters.game_time_sec, (real_vector4d *)vsh_constants__texanim[map_index*2],
				(real_vector4d *)vsh_constants__texanim[map_index*2+1]);
		}
		else
		{
			vsh_constants__texanim[map_index*2][0] = 1.0f;
			vsh_constants__texanim[map_index*2][1] = 0.0f;
			vsh_constants__texanim[map_index*2][2] = 0.0f;
			vsh_constants__texanim[map_index*2+1][0] = 0.0f;
			vsh_constants__texanim[map_index*2+1][1] = 1.0f;
			vsh_constants__texanim[map_index*2+1][2] = 0.0f;
			vsh_constants__texanim[map_index*2][3] = 0.0f;
			vsh_constants__texanim[map_index*2+1][3] = 0.0f;
		}
	}
	IDirect3DDevice8_SetVertexShaderConstant(global_d3d_device, VSH_CONSTANTS__TEXANIM_OFFSET, vsh_constants__texanim,
		VSH_CONSTANTS__TEXANIM_COUNT);
}
#define MODEL_TRANSPARENT_ROWS_ON 1
#else
#define MODEL_TRANSPARENT_ROWS_ON 0
#endif
#define MODEL_TRANSPARENT_CARRY(group) dc_native_glass_carry(model_transparent_time(group) == 0 || \
	(MODEL_TRANSPARENT_ROWS_ON && model_transparent_time(group) == 1))
#else
#define MODEL_TRANSPARENT_CARRY(group) ((void)0)
#endif

#ifdef DC_MODEL_GROUP_LEAN_BUILT
/* port: (phase TPX's LMG, build.py --model-group-lean; N191, an internal note section 5) a shader's facts the
model group's short function reads every group, found once a shader (by its address, for the map's materials): its
material entry, its extra layers, numeric flag, time (model_transparent_time) and fade source, and the function values
and colours its key reads, in the key's order (model_transparent_key). The key made from them is the same hash */
void rasterizer_model_part_skinning(struct vertex_buffer const *vertex_buffer); /* (rasterizer_xbox.c) */

#define MODEL_LEAN_SHADERS 32
#define MODEL_LEAN_SOURCES 48

static struct model_lean_shader
{
	struct shader const *shader;
	unsigned long generation;
	struct dc_material_entry const *entry;
	signed char time;
	boolean layers, numeric, sources_whole;
	short fade_source, source_count;
	short sources[MODEL_LEAN_SOURCES];
	unsigned char colour[MODEL_LEAN_SOURCES]; /* (1: a stage's object colour of that source; 0: a function value) */
} model_lean_shaders[MODEL_LEAN_SHADERS];

static void model_lean_source(
	struct model_lean_shader *facts,
	short source,
	boolean colour)
{
	if (facts->source_count >= MODEL_LEAN_SOURCES)
	{
		facts->sources_whole = FALSE;
		return;
	}
	facts->sources[facts->source_count] = source;
	facts->colour[facts->source_count] = (unsigned char)colour;
	facts->source_count++;
}

static struct model_lean_shader *model_lean_facts(
	struct transparent_geometry_group const *group)
{
	struct shader const *shader = group->shader;
	struct model_lean_shader *facts = &model_lean_shaders[((unsigned long)shader >> 4) & (MODEL_LEAN_SHADERS - 1)];
	long k;

	if (facts->shader == shader && facts->generation == dc_native_materials_generation)
		return facts;
	facts->shader = shader;
	facts->generation = dc_native_materials_generation;
	facts->entry = dc_native_material(shader);
	facts->layers = model_transparent_layers(shader) != 0;
	facts->numeric = (*((byte const *)shader + 0x29) & FLAG(_shader_transparent_flag_numeric_bit)) != 0;
#ifdef DC_MODEL_TRANSPARENT_CARRY_BUILT
	facts->time = (signed char)model_transparent_time(group); /* (it reads the group's shader alone) */
#else
	facts->time = 0;
#endif
	facts->source_count = 0;
	facts->sources_whole = TRUE;
	if (shader->base.type == _shader_type_transparent_chicago)
	{
		struct shader_transparent_chicago_definition const *chicago =
			(struct shader_transparent_chicago_definition const *)shader;

		facts->fade_source = chicago->chicago.framebuffer_fade_source;
		for (k = 0; k < chicago->chicago.maps.count; k++)
		{
			struct shader_texture_animation const *animation = &TAG_BLOCK_GET_ELEMENT(&chicago->chicago.maps, k,
				struct shader_transparent_chicago_map)->map_animation;

			model_lean_source(facts, animation->u_source, FALSE);
			model_lean_source(facts, animation->v_source, FALSE);
			model_lean_source(facts, animation->r_source, FALSE);
		}
	}
	else
	{
		struct shader_transparent_generic_definition const *generic =
			(struct shader_transparent_generic_definition const *)shader;

		facts->fade_source = generic->generic.framebuffer_fade_source;
		for (k = 0; k < generic->generic.maps.count; k++)
		{
			struct shader_texture_animation const *animation = &TAG_BLOCK_GET_ELEMENT(&generic->generic.maps, k,
				struct shader_transparent_generic_map)->map_animation;

			model_lean_source(facts, animation->u_source, FALSE);
			model_lean_source(facts, animation->v_source, FALSE);
			model_lean_source(facts, animation->r_source, FALSE);
		}
		for (k = 0; k < generic->generic.stages.count && k < MAXIMUM_SHADER_TRANSPARENT_GENERIC_STAGES; k++)
		{
			struct shader_transparent_generic_stage const *stage = TAG_BLOCK_GET_ELEMENT(&generic->generic.stages, k,
				struct shader_transparent_generic_stage);

			if (TEST_FLAG(stage->flags, _shader_transparent_generic_stage_flag_a_out_controls_color0_animation_bit))
				model_lean_source(facts, 1, FALSE);
			model_lean_source(facts, stage->constant_color0_animation_source, TRUE);
		}
	}
	return facts;
}

#ifdef DC_MODEL_TRANSPARENT_ROWS_BUILT
#define MODEL_LEAN_ROWS_BIT(facts, hash) ((facts)->time == 1 ? (hash) | 16 : (hash) & ~16UL)
#else
#define MODEL_LEAN_ROWS_BIT(facts, hash) (hash)
#endif

/* (model_transparent_key's hash, from the shader's facts) */
static unsigned long model_lean_key(
	struct transparent_geometry_group const *group,
	struct model_lean_shader const *facts)
{
	unsigned long hash = 2166136261UL;
	unsigned long const *words = (unsigned long const *)&group->model_base_map_scale;
	short k;

	hash = (hash ^ words[0]) * 16777619UL;
	hash = (hash ^ words[1]) * 16777619UL;
	hash = (hash ^ (unsigned long)(unsigned short)(facts->numeric ? model_transparent_digit(group) :
		group->shader_permutation_index)) * 16777619UL;
	if (facts->layers)
		hash |= 8;
	else
		hash &= ~8UL;
	hash = MODEL_LEAN_ROWS_BIT(facts, hash);
	if (!group->animation)
		return (hash | 1) & ~4UL;
	for (k = 0; k < facts->source_count; k++)
	{
		short source = facts->sources[k];

		if (!facts->colour[k])
		{
			hash = model_transparent_hash_source(hash, group, source);
		}
		else if (source > 0 && source < NUMBER_OF_SHADER_ANIMATION_SOURCES && group->animation->colors)
		{
			unsigned long const *color = (unsigned long const *)&group->animation->colors[source - 1];

			hash = (hash ^ color[0]) * 16777619UL;
			hash = (hash ^ color[1]) * 16777619UL;
			hash = (hash ^ color[2]) * 16777619UL;
		}
	}
	hash = MODEL_LEAN_ROWS_BIT(facts, hash);
	return group->animation->values && facts->fade_source > 0 && facts->fade_source < NUMBER_OF_SHADER_ANIMATION_SOURCES ?
		(hash | 1) | 4 : (hash | 1) & ~4UL;
}
#endif

/* port: (phase GW; MG: a function, called again after a shader's extra layers) the body's keep of a model group's
set-up: 0 none, 1 its draw kept (or, the check, drawn from the keep and now the whole way), -1 drawn from the keep
(the check build's short function compiled out: the body's own draw of a later group) */
static int model_transparent_keep(
	struct transparent_geometry_group *group,
	boolean dirty,
	short vertex_type)
{
	int keep;

	if (!model_transparent_eligible(group, dirty))
		return 0;
	dc_native_glass_key(model_transparent_key(group));
	MODEL_TRANSPARENT_CARRY(group);
#if defined(HALO_DC_GLASS_SHORT_COUNT) && defined(DC_MODEL_TRANSPARENT_CARRY_BUILT)
	{
		/* (--glass-short-count: a keep's time (model_transparent_time), once a shader) */
		static void const *told[32];
		int k;

		for (k = 0; k < 32 && told[k] && told[k] != group->shader; k++)
			;
		if (k < 32 && !told[k])
		{
			told[k] = group->shader;
			printf("halo: glass short count: keep's time %d key %08lx shader %p fade source %d\n",
				model_transparent_time(group), model_transparent_key(group), (void const *)group->shader,
				model_transparent_fade_source(group));
		}
	}
#endif
#ifdef DC_MODEL_TRANSPARENT_ROWS_BUILT
	if (model_transparent_time(group) == 1)
		model_transparent_rows(group);
#endif
	keep = dc_native_glass_begin(group->shader, group->shader_permutation_index, NULL, group->geometry_flags,
		vertex_type);
	if (keep == 2)
	{
		rasterizer_transparent_geometry_group_draw__internal(group, FALSE);
		keep = dc_native_glass_end();
		if (!keep)
			return -1;
	}
	return keep;
}

#ifndef HALO_DC_GLASS_SHORT_CHECK
/* TRUE: the group drawn from its shader's kept set-up (its pending status already cleared) */
#ifdef HALO_DC_PROBE_LN
/* PROBE (phase LN): an inert fixture's cone through this short function, timed by step (dc_bench_now's us), every 300
frames: 0-1 the eligibility, facts and key, 1-2 the material's begin and the ready, 2-3 the skinning, lighting and
states, 3-4 the layers and rows, 4-5 the replay (or begin and body), 5-6 the ends */
unsigned long long dc_bench_now(void);
boolean light_fixture_port_inert(long object_index);
static unsigned long long ln_t[8], ln_sum[8];
static unsigned long ln_calls, ln_frames, ln_last_frame, ln_not;
#define LN_T(n) (ln_t[n] = dc_bench_now())
static void ln_done(struct transparent_geometry_group const *group)
{
	extern unsigned long dc_pvr_frames(void);
	int k;

	if (light_fixture_port_inert(group->object_index))
	{
		for (k = 0; k < 6; k++)
			ln_sum[k] += ln_t[k + 1] - ln_t[k];
		ln_calls++;
	}
	else
		ln_not++;
	if (dc_pvr_frames() != ln_last_frame)
	{
		ln_last_frame = dc_pvr_frames();
		if (++ln_frames % 300 == 0 && ln_calls)
		{
			printf("lncone: frame=%lu calls=%.2f others=%.2f us a cone: %.1f %.1f %.1f %.1f %.1f %.1f\n", ln_last_frame,
				ln_calls / 300.0, ln_not / 300.0, ln_sum[0] / (double)ln_calls, ln_sum[1] / (double)ln_calls,
				ln_sum[2] / (double)ln_calls, ln_sum[3] / (double)ln_calls, ln_sum[4] / (double)ln_calls,
				ln_sum[5] / (double)ln_calls);
			memset(ln_sum, 0, sizeof(ln_sum));
			ln_calls = ln_not = 0;
		}
	}
}
#else
#define LN_T(n) ((void)0)
#define ln_done(group) ((void)0)
#endif
static boolean __attribute__((noinline)) model_transparent_short_group(
	struct transparent_geometry_group *group)
{
	struct render_skinning skinning;
	short vertex_type;
	unsigned long key;
	boolean queued = !TEST_FLAG(group->geometry_flags, _rasterizer_geometry_no_queue_bit);

#ifdef DC_MODEL_GROUP_LEAN_BUILT
	struct model_lean_shader const *lean = NULL;
#endif

	LN_T(0);
	if (!model_transparent_eligible(group, FALSE))
		return FALSE;
	vertex_type = rasterizer_transparent_geometry_get_primary_vertex_type(group);
#ifdef DC_MODEL_GROUP_LEAN_BUILT
	/* (phase TPX's LMG: the shader's facts found once; a shader of extra layers, and the facts' sources not whole, the
	way before) */
	if (DC_MODEL_GROUP_LEAN)
	{
		lean = model_lean_facts(group);
		if (lean->layers || !lean->sources_whole)
			lean = NULL;
	}
	if (lean)
	{
		key = model_lean_key(group, lean);
#ifdef HALO_DC_MODEL_GROUP_LEAN_CHECK
		{
			/* (the check: the key both ways) */
			static unsigned long keys, keys_differ;
			unsigned long whole_key = model_transparent_key(group);

			keys++;
			if (whole_key != key && keys_differ++ < 8)
				printf("halo: model group lean check: key %08lx, the whole way's %08lx (shader %p)\n", key, whole_key,
					(void const *)group->shader);
			if (!(keys & 4095))
				printf("halo: model group lean check: %lu keys compared, %lu differ\n", keys, keys_differ);
		}
#endif
		dc_native_material_draw_begin_entry(group->shader, lean->entry);
	}
	else
#endif
	{
		key = model_transparent_key(group);
		dc_native_material_draw_begin(group->shader, FALSE);
	}
	dc_native_glass_key(key);
	LN_T(1);
	if (!dc_native_glass_ready(group->shader, group->shader_permutation_index, NULL, group->geometry_flags,
		vertex_type))
	{
		dc_native_material_draw_end();
		return FALSE;
	}
	LN_T(2);
	if (queued)
	{
		/* (the body's: its camouflage's copy, for a shader not water's; the skinning and the lighting) */
		if (!rasterizer_debug_options.active_camouflage_multipass_enabled && !shader_is_water_decal(group->shader))
			rasterizer_active_camouflage_cache_primary_render_target();
		if (group->node_matrices && group->node_matrix_count)
		{
			skinning.node_matrix_count = group->node_matrix_count;
			skinning.node_matrices = group->node_matrices;
		}
		else
		{
			skinning.node_matrix_count = 1;
			skinning.node_matrices = global_identity4x3;
		}
		rasterizer_set_model_skinning(&skinning);
		if (group->lighting)
			rasterizer_set_model_lighting(group->lighting);
	}
	SetRenderStateSmart(D3DRS_ZENABLE, TRUE);
	SetRenderStateSmart(D3DRS_ZWRITEENABLE, FALSE);
	SetRenderStateSmart(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
	SetRenderStateSmart(D3DRS_ZBIAS, shader_is_decal(group->shader) ? rasterizer_debug_options.zbias : 0);
	LN_T(3);
#ifdef HALO_DC_TRANSPARENT_COMPOSITE
	dc_native_transparent_base_map_scale[0] = group->model_base_map_scale.i;
	dc_native_transparent_base_map_scale[1] = group->model_base_map_scale.j;
#endif
	if (key & 8)
	{
		/* (port: phase MG: its extra layers first, each by its own group draw, as the body draws them before its own
		set-up: they leave no shader's entry drawing, which its kept set-up was made with. The keep's slot is held
		while they draw (dc_native_glass_hold): a layer's own keep takes another) */
		long layer_count = model_transparent_layers(group->shader);
		struct tag_block const *layers = group->shader->base.type == _shader_type_transparent_chicago ?
			&((struct shader_transparent_chicago_definition const *)group->shader)->chicago.extra_layers :
			&((struct shader_transparent_generic_definition const *)group->shader)->generic.extra_layers;
		short layer_index;

		dc_native_glass_hold(TRUE);
		for (layer_index = 0; layer_index < layer_count; layer_index++)
		{
			struct transparent_geometry_group layer_group;
			long layer_shader_index = TAG_BLOCK_GET_ELEMENT(layers, layer_index, struct tag_reference)->index;

			if (layer_shader_index == NONE)
				continue;
			csmemcpy(&layer_group, group, sizeof(layer_group));
			layer_group.sorted_index = NONE;
			layer_group.shader = shader_definition_get(layer_shader_index);
			transparent_geometry_layer_draw(&layer_group, FALSE);
		}
		dc_native_glass_hold(FALSE);
	}
	if (key & 4)
	{
		/* (a chicago shader's fade, the group's own: c[-84..-82] as its set-up writes them, no effect) */
		real texscale[3][4] = { { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f, 0.0f } };

		texscale[2][2] *= group->animation->values[model_transparent_fade_source(group) - 1];
		IDirect3DDevice8_SetVertexShaderConstant(global_d3d_device, VSH_CONSTANTS__TEXSCALE_OFFSET, texscale,
			VSH_CONSTANTS__TEXSCALE_COUNT);
	}
#ifdef DC_MODEL_TRANSPARENT_ROWS_BUILT
	/* (port: phase N159's LI-T: its maps' rows at this frame's time, c[-81..-74], which the replay reads) */
	if (key & 16)
		model_transparent_rows(group);
#endif
	LN_T(4);
#ifdef DC_MODEL_GROUP_LEAN_BUILT
	/* (phase TPX's LMG: the slot the ready found drawn by one call, the part's own nodes set as the game's draw call
	sets them; a group of a batch of parts, or one the call does not take, the way before) */
	if (lean &&
#ifdef DC_TRANSPARENT_BATCH_BUILT
		!(rasterizer_transparent_batch_count > 1 && rasterizer_transparent_batch[0] == group) &&
#endif
		(rasterizer_model_part_skinning(group->vertex_buffer),
		dc_native_glass_replay_found(group->triangle_buffer, group->first_triangle_index, group->triangle_count,
			group->vertex_buffer) >= 0))
	{
	}
	else
#endif
	{
		dc_native_glass_key(key);
		MODEL_TRANSPARENT_CARRY(group);
		if (dc_native_glass_begin(group->shader, group->shader_permutation_index, NULL, group->geometry_flags,
			vertex_type) == 2)
		{
			rasterizer_transparent_geometry_group_draw__internal(group, FALSE);
		}
	}
	LN_T(5);
	dc_native_glass_end();
	dc_native_material_draw_end();
#ifdef HALO_DC_FP_STENCIL_BUILT
	if (DC_FP_STENCIL)
		dc_native_fp_transparent_depth(DC_FP_DEPTH_MODEL);
#endif
	rasterizer_xbox_transparent_geometry_globals.last_source_object_index = group->source_object_index;
	LN_T(6);
	ln_done(group);
	return TRUE;
}
#endif
#endif

#if defined(HALO_DC_FP_LEAN_BUILT) && defined(HALO_DC_FP_SCREEN_BUILT) && defined(HALO_DC_FP_STENCIL_BUILT)
/* port: (phase S1, build.py --fp-lean; an internal note
screens-lean.md) a first-person chicago screen piece's group (the rifle's
counter: its digits, compass, icons and data) drawn by a short function, not
the group draw's body, and by the native lean draw (dc_native_fp_lean_draw),
not the record's take and transparent_draw, where its record's last long
draw kept its words. The function makes the body's calls for such a group
in the body's order, for its pass 1 (--fp-stencil leaves pass 0 out): the
camouflage's copy, the skinning and lighting, the depth states, the
material's begin, the stencil modes and depth test of its passes, the
digit's map (a numeric piece), the maps' rows and the texture scale, the
draw, the material's end. The facts of its shader the body finds every draw
are found once, by the shader's address, while the map's materials are
open. --fp-lean-check draws each such piece dry first and compares its
words with the long draw's */
#define FP_LEAN_SHADERS 16

static struct fp_lean_shader
{
	struct shader const *shader;
	unsigned long generation;
	struct dc_material_entry const *entry;
	short permutation;
	unsigned char eligible, numeric, decal;
} fp_lean_shaders[FP_LEAN_SHADERS];

/* TRUE: the group drawn (its pending status already cleared) */
static boolean __attribute__((noinline)) fp_lean_group(
	struct transparent_geometry_group *group)
{
	struct shader const *shader = group->shader;
	struct shader_transparent_chicago_definition const *chicago;
	struct fp_lean_shader *facts;
	struct render_skinning skinning;
	real vsh_constants__texanim[8][4];
	real vsh_constants__texscale[3][4];
	short vertex_type, map_index, bitmap_sequence_index = group->shader_permutation_index;
	short fade_source;
	int variant;
	boolean drawn;

	/* (the body's case for such a group: no camouflage, effect, sky, view space or z-buffer flag, the screen's
	target, the shader's own fog constants; the first person's are drawn as submitted, of no queue) */
	if (!DC_FP_LEAN || !DC_FP_SCREEN || !DC_FP_STENCIL || HALO_DC_FP_STENCIL_VARIANT != 0 || !shader ||
		shader->base.type != _shader_type_transparent_chicago || !group->vertex_buffer || !group->triangle_buffer ||
		group->effect_type != 0 ||
		(group->geometry_flags &
			(FLAG(_rasterizer_geometry_sky_bit) | FLAG(_rasterizer_geometry_first_person_bit) |
			FLAG(_rasterizer_geometry_no_zbuffer_bit) | FLAG(_rasterizer_geometry_viewspace_bit))) !=
			FLAG(_rasterizer_geometry_first_person_bit) ||
		global_window_parameters.rasterizer_target != 0 || !rasterizer_debug_options.draw_environment_fog)
	{
		return FALSE;
	}
	chicago = (struct shader_transparent_chicago_definition *)
		shader_get_and_verify_type(shader, _shader_type_transparent_chicago);
	facts = &fp_lean_shaders[((unsigned long)shader >> 4) & (FP_LEAN_SHADERS - 1)];
	if (facts->shader != shader || facts->generation != dc_native_materials_generation)
	{
		facts->shader = shader;
		facts->generation = dc_native_materials_generation;
		facts->entry = dc_native_material(shader);
		facts->permutation = shader_get_vertex_shader_permutation((struct shader *)shader);
		facts->decal = shader_is_decal((struct shader *)shader) != 0;
		facts->numeric = TEST_FLAG(chicago->chicago.flags, _shader_transparent_flag_numeric_bit) != 0;
		/* (no layers; a numeric shader's record taken by its digit: a 2D map's, as the body takes it; the first map
		not in screen space) */
		facts->eligible = facts->entry && chicago->chicago.extra_layers.count == 0 && chicago->chicago.maps.count > 0 &&
			VALID_INDEX(chicago->chicago.type, NUMBER_OF_SHADER_TRANSPARENT_CHICAGO_TYPES) &&
			(!facts->numeric || chicago->chicago.type == _shader_transparent_chicago_type_2d_map) &&
			!TEST_FLAG(chicago->chicago.flags, _shader_transparent_flag_first_map_is_in_screenspace_bit);
	}
#ifdef HALO_DC_FP_LEAN_CHECK
	{
		/* (the check's census: the first person's chicago pieces, by what the lean path made of them) */
		static unsigned long pieces, refused, unready;

		pieces++;
		refused += !facts->eligible || (facts->numeric && !group->animation);
		if (!(pieces & 4095))
			printf("halo: fp lean check: %lu first-person chicago pieces, %lu not eligible, %lu without kept words\n",
				pieces, refused, unready);
		if (facts->eligible && !(facts->numeric && !group->animation) &&
			!dc_native_fp_lean_ready(facts->entry, rasterizer_transparent_geometry_get_primary_vertex_type(group),
				facts->permutation, group->shader_permutation_index, 1 | 4 | (facts->numeric ? DC_FP_SCREEN_NUMERIC : 0)))
		{
			unready++;
		}
	}
#endif
	if (!facts->eligible || (facts->numeric && !group->animation))
		return FALSE;
	vertex_type = rasterizer_transparent_geometry_get_primary_vertex_type(group);
	/* (pass 1, the first person's: the record's variant the body takes) */
	variant = 1 | 4 | (facts->numeric ? DC_FP_SCREEN_NUMERIC : 0);
	if (!dc_native_fp_lean_ready(facts->entry, vertex_type, facts->permutation, group->shader_permutation_index,
		variant))
	{
		return FALSE;
	}

	/* (the body's calls, in its order; a group of no queue, drawn as its model submits it, has its model's skinning
	and lighting set already, and no camouflage copy) */
	if (!TEST_FLAG(group->geometry_flags, _rasterizer_geometry_no_queue_bit))
	{
		if (!rasterizer_debug_options.active_camouflage_multipass_enabled)
			rasterizer_active_camouflage_cache_primary_render_target();
		if (group->node_matrices && group->node_matrix_count)
		{
			skinning.node_matrix_count = group->node_matrix_count;
			skinning.node_matrices = group->node_matrices;
		}
		else
		{
			skinning.node_matrix_count = 1;
			skinning.node_matrices = global_identity4x3;
		}
		rasterizer_set_model_skinning(&skinning);
		if (group->lighting)
			rasterizer_set_model_lighting(group->lighting);
	}
	SetRenderStateSmart(D3DRS_ZENABLE, TRUE);
	SetRenderStateSmart(D3DRS_ZWRITEENABLE, FALSE);
	SetRenderStateSmart(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
	SetRenderStateSmart(D3DRS_ZBIAS, facts->decal ? rasterizer_debug_options.zbias : 0);
#ifdef HALO_DC_TRANSPARENT_COMPOSITE
	dc_native_transparent_base_map_scale[0] = group->model_base_map_scale.i;
	dc_native_transparent_base_map_scale[1] = group->model_base_map_scale.j;
#endif
	dc_native_material_draw_begin_entry(shader, facts->entry);
	/* (pass 0, left out by --fp-stencil; pass 1, its depth test off) */
	rasterizer_set_stencil_mode(RASTERIZER_STENCIL_MODE_ACCEPT);
	rasterizer_set_stencil_mode(RASTERIZER_STENCIL_MODE_REJECT);
	SetRenderStateSmart(D3DRS_ZENABLE, FALSE);
	if (facts->numeric)
	{
		/* (the digit, as the body finds it, and its map bound) */
		struct shader_transparent_chicago_map const *map =
			TAG_BLOCK_GET_ELEMENT(&chicago->chicago.maps, 0, struct shader_transparent_chicago_map);
		short frame_count = (short)bitmap_group_get(map->map.index)->bitmaps.count;

		if (TEST_FLAG(chicago->chicago.extra_flags, _shader_transparent_chicago_extra_flag_numeric_countdown_timer_bit))
		{
			bitmap_sequence_index = numeric_countdown_timer_get(group->shader_permutation_index);
		}
		else
		{
			short function_index = frame_count == 8 ? 3 : 0;
			short counter_limit = chicago->chicago.numeric_counter_limit;
			short counter_value = PIN(fast_ftol(floor(counter_limit*group->animation->values[function_index] + 0.5f)), 0,
				counter_limit);
			short digit_index;

			for (digit_index = 0; digit_index < group->shader_permutation_index; digit_index++)
				counter_value /= frame_count;
			bitmap_sequence_index = counter_value%frame_count;
		}
#ifdef HALO_DC_FP_SCREENS_OPAQUE_CHECK
		/* port: (phase FPS's check: the frame bound, against the opaque path's for this screen) */
		dc_native_fp_screens_check_group(group->animation->values, shader, group->shader_permutation_index,
			bitmap_sequence_index);
#endif
		rasterizer_set_texture(0, 0, 0, map->map.index, bitmap_sequence_index);
	}
	/* (the maps' rows: the body's, for a recorded draw) */
	for (map_index = 0; map_index < NUMBER_OF_SHADER_TRANSPARENT_MAPS; map_index++)
	{
		if (map_index < chicago->chicago.maps.count &&
			(map_index>0 || chicago->chicago.type==_shader_transparent_chicago_type_2d_map))
		{
			struct shader_transparent_chicago_map const *map =
				TAG_BLOCK_GET_ELEMENT(&chicago->chicago.maps, map_index, struct shader_transparent_chicago_map);
			real_vector2d map_scale;

			map_scale.i = map->map_u_scale;
			map_scale.j = map->map_v_scale;
			if (!map_index && TEST_FLAG(chicago->chicago.flags, _shader_transparent_flag_scale_first_map_with_distance_bit))
			{
				map_scale.i = -(map_scale.i*group->z_sort);
				map_scale.j = -(map_scale.j*group->z_sort);
			}
			map_scale.i *= group->model_base_map_scale.i;
			map_scale.j *= group->model_base_map_scale.j;
			shader_texture_animation_evaluate(
				&map->map_animation,
				group->animation,
				map_scale.i,
				map_scale.j,
				map->map_u_offset,
				map->map_v_offset,
				map->map_rotation,
				global_frame_parameters.game_time_sec,
				(real_vector4d *)vsh_constants__texanim[map_index*2],
				(real_vector4d *)vsh_constants__texanim[map_index*2+1]);
		}
		else
		{
			vsh_constants__texanim[map_index*2][0] = 1.0f;
			vsh_constants__texanim[map_index*2][1] = 0.0f;
			vsh_constants__texanim[map_index*2][2] = 0.0f;
			vsh_constants__texanim[map_index*2+1][0] = 0.0f;
			vsh_constants__texanim[map_index*2+1][1] = 1.0f;
			vsh_constants__texanim[map_index*2+1][2] = 0.0f;
			vsh_constants__texanim[map_index*2][3] = 0.0f;
			vsh_constants__texanim[map_index*2+1][3] = 0.0f;
		}
	}
	IDirect3DDevice8_SetVertexShaderConstant(global_d3d_device, VSH_CONSTANTS__TEXANIM_OFFSET, vsh_constants__texanim,
		VSH_CONSTANTS__TEXANIM_COUNT);
	/* (the texture scale: the fade's c[-82].z) */
	csmemset(vsh_constants__texscale, 0, sizeof(vsh_constants__texscale));
	vsh_constants__texscale[2][2] = 1.0f;
	fade_source = chicago->chicago.framebuffer_fade_source;
	if (fade_source > 0 && fade_source < NUMBER_OF_SHADER_ANIMATION_SOURCES && group->animation &&
		group->animation->values)
		vsh_constants__texscale[2][2] *= group->animation->values[fade_source-1];
	IDirect3DDevice8_SetVertexShaderConstant(global_d3d_device, VSH_CONSTANTS__TEXSCALE_OFFSET, vsh_constants__texscale,
		VSH_CONSTANTS__TEXSCALE_COUNT);
#ifdef HALO_DC_FP_LEAN_CHECK
	/* (the check: drawn dry, then the long way, whose words are compared; the body makes these calls again, the
	same) */
	dc_native_fp_lean_check(1);
	drawn = dc_native_fp_lean_draw(facts->entry, vertex_type, facts->permutation, group->shader_permutation_index,
		variant, group->triangle_buffer, group->first_triangle_index, group->vertex_buffer);
	dc_native_material_draw_end();
	dc_native_fp_lean_check(drawn ? 2 : 0);
	return FALSE;
#else
	drawn = dc_native_fp_lean_draw(facts->entry, vertex_type, facts->permutation, group->shader_permutation_index,
		variant, group->triangle_buffer, group->first_triangle_index, group->vertex_buffer);
	dc_native_material_draw_end();
	if (!drawn)
	{
		/* (not as kept: the long way, which makes the same calls again, as they were) */
		return FALSE;
	}
	dc_native_fp_transparent_depth(DC_FP_DEPTH_MODEL);
	return TRUE;
#endif
}
#endif

#ifdef DC_FP_GLASS_BUILT
/* port: (the first person's glass, dc_bench.h's DC_FP_GLASS_ONE_PASS: a, --fp-glass-one-pass) a first-person glass
draws its reflection's sub-draw alone, where it has one: the tint's and the diffuse's sub-draws (their set-ups and
draws) left out. Cut tier 2: the needler's needles keep their bright reflection, lose the tint's darkening and the
diffuse map */
#define FP_GLASS_SUB(k) (!fp_glass_one_pass || (k) == 1)

/* (a first-person group of a glass shader) */
static boolean fp_glass_group(
	struct transparent_geometry_group const *group)
{
	return group && TEST_FLAG(group->geometry_flags, _rasterizer_geometry_first_person_bit) && group->shader &&
		group->shader->base.type == _shader_type_transparent_glass;
}

/* (b, --fp-see-through-flat) TRUE when the group is drawn here: a first-person glass group at 3-4 views as one flat
colour (its reflection's colours at their mean, lightened toward white), or a part linked to one, not drawn */
static boolean fp_see_through_flat(
	struct transparent_geometry_group *group,
	boolean dirty)
{
	struct transparent_geometry_group *previous = group->previous_group_presorted_index != NONE ?
		rasterizer_transparent_geometry_get_group_from_presorted_index(group->previous_group_presorted_index) : NULL;
	struct transparent_geometry_group *next = group->next_group_presorted_index != NONE ?
		rasterizer_transparent_geometry_get_group_from_presorted_index(group->next_group_presorted_index) : NULL;
	struct shader_transparent_glass_definition const *glass;
	struct render_skinning skinning;
	real red, green, blue;

	if (dirty || main_get_window_count() < 3 || !TEST_FLAG(group->geometry_flags, _rasterizer_geometry_first_person_bit))
		return FALSE;
	/* (drawn already: by a link's draw) */
	if (!rasterizer_transparent_geometry_get_group_pending_status(group))
		return TRUE;
	if (!fp_glass_group(group))
	{
		if (!fp_glass_group(previous) && !fp_glass_group(next))
			return FALSE;
		/* (a part linked to a first-person glass: its links drawn, itself not) */
		rasterizer_transparent_geometry_set_group_pending_status(group, FALSE);
		if (previous && rasterizer_transparent_geometry_get_group_pending_status(previous))
			rasterizer_transparent_geometry_group_draw(previous, dirty);
		if (next && rasterizer_transparent_geometry_get_group_pending_status(next))
			rasterizer_transparent_geometry_group_draw(next, dirty);
		return TRUE;
	}
	if (!group->vertex_buffer || !group->triangle_buffer)
		return FALSE;
	rasterizer_transparent_geometry_set_group_pending_status(group, FALSE);
	if (previous && rasterizer_transparent_geometry_get_group_pending_status(previous))
		rasterizer_transparent_geometry_group_draw(previous, dirty);
	glass = (struct shader_transparent_glass_definition const *)group->shader;
	if (group->node_matrices && group->node_matrix_count)
	{
		skinning.node_matrix_count = group->node_matrix_count;
		skinning.node_matrices = group->node_matrices;
	}
	else
	{
		skinning.node_matrix_count = 1;
		skinning.node_matrices = global_identity4x3;
	}
	rasterizer_set_model_skinning(&skinning);
	red = 0.5f * (glass->reflection_view_perpendicular_color.red + glass->reflection_view_parallel_color.red);
	green = 0.5f * (glass->reflection_view_perpendicular_color.green +
		glass->reflection_view_parallel_color.green);
	blue = 0.5f * (glass->reflection_view_perpendicular_color.blue +
		glass->reflection_view_parallel_color.blue);
	/* (lightened toward white, as the reflection's highlights and the core's glow lighten today's needles) */
	red = 0.4f * red + 0.6f;
	green = 0.4f * green + 0.6f;
	blue = 0.4f * blue + 0.6f;
	dc_native_flat_model_draw(group->triangle_buffer, group->first_triangle_index, group->triangle_count,
		group->vertex_buffer,
		0xB0000000UL | (unsigned long)PIN(red * 255.0f, 0.0f, 255.0f) << 16 |
		(unsigned long)PIN(green * 255.0f, 0.0f, 255.0f) << 8 | (unsigned long)PIN(blue * 255.0f, 0.0f, 255.0f));
	rasterizer_xbox_transparent_geometry_globals.last_source_object_index = group->source_object_index;
	if (next && rasterizer_transparent_geometry_get_group_pending_status(next))
		rasterizer_transparent_geometry_group_draw(next, dirty);
	return TRUE;
}
#else
#define FP_GLASS_SUB(k) 1
#endif

#ifdef HALO_DC_PROBE_TG_GROUPS
/* PROBE (build.py --probe-define HALO_DC_PROBE_TG_GROUPS; phase TG's sizing, 2026-11-23): every transparent group
drawn, by shader: calls, triangles, the path that took it, and its exclusive time (a linked group's inside its own),
every 300 frames */
#include "dc_bench.h"
char const *dc_probe_tag_name_of(void const *address); /* cache_files.c */
static int tg_probe_path; /* 0 the long way, 1 item (S2), 2 glass, 3 model short, 4 first-person lean */
#define TG_PROBE_PATH(n) (tg_probe_path = (n))
static void group_draw_real(struct transparent_geometry_group *group, boolean dirty);
void rasterizer_transparent_geometry_group_draw(
	struct transparent_geometry_group *group,
	boolean dirty)
{
	extern unsigned long dc_pvr_frames(void);
	enum { ROWS = 96 };
	static struct
	{
		void const *shader; short type; unsigned char model, fp;
		unsigned long calls, triangles, paths[6]; unsigned long long us;
	} rows[ROWS];
	static unsigned long long nested_us;
	static unsigned long last_frame, frames;
	unsigned long long t0, spent, outer_nested = nested_us;
	void const *shader = group->shader;
	int i, path;

	tg_probe_path = 0;
	nested_us = 0;
	t0 = dc_bench_now();
	group_draw_real(group, dirty);
	spent = dc_bench_now() - t0;
	path = tg_probe_path;
	if (TEST_FLAG(group->geometry_flags, _rasterizer_geometry_sky_bit))
		path = 5;
	for (i = 0; i < ROWS && rows[i].shader && rows[i].shader != shader; i++)
		;
	if (i < ROWS && shader)
	{
		rows[i].shader = shader;
		rows[i].type = group->shader->base.type;
		rows[i].model = group->triangle_buffer != NULL;
		rows[i].fp = TEST_FLAG(group->geometry_flags, _rasterizer_geometry_first_person_bit) != 0;
		rows[i].calls++;
		rows[i].triangles += (unsigned long)group->triangle_count;
		rows[i].paths[path]++;
		rows[i].us += spent > nested_us ? spent - nested_us : 0;
	}
	nested_us = outer_nested + spent;
	if (dc_pvr_frames() != last_frame)
	{
		last_frame = dc_pvr_frames();
		if (++frames % 300 == 0)
		{
			for (i = 0; i < ROWS && rows[i].shader; i++)
			{
				char const *name = dc_probe_tag_name_of(rows[i].shader);

				if (!rows[i].calls)
					continue;
				printf("tgshader: frame=%lu type=%d model=%d fp=%d calls=%.2f tris=%.1f long=%.2f item=%.2f glass=%.2f "
					"mshort=%.2f fplean=%.2f sky=%.2f us=%.1f %s\n", last_frame, rows[i].type, rows[i].model, rows[i].fp,
					rows[i].calls / 300.0, (double)rows[i].triangles / rows[i].calls, rows[i].paths[0] / 300.0,
					rows[i].paths[1] / 300.0, rows[i].paths[2] / 300.0, rows[i].paths[3] / 300.0,
					rows[i].paths[4] / 300.0, rows[i].paths[5] / 300.0, rows[i].us / 300.0, name ? name : "?");
				memset(rows[i].paths, 0, sizeof(rows[i].paths));
				rows[i].calls = rows[i].triangles = 0;
				rows[i].us = 0;
			}
		}
	}
}
#define rasterizer_transparent_geometry_group_draw group_draw_real
static
#else
#define TG_PROBE_PATH(n) ((void)0)
#endif

#ifdef HALO_DC_PROBE_FP_SHADERS
/* PROBE (build.py --probe-define HALO_DC_PROBE_FP_SHADERS; the needles' sizing, 2026-11-23): the first person's
transparent groups timed by shader, top-level calls (a group's linked parts inside its time), every 300 frames */
#include "dc_bench.h"
static void group_draw_real(struct transparent_geometry_group *group, boolean dirty);
void rasterizer_transparent_geometry_group_draw(
	struct transparent_geometry_group *group,
	boolean dirty)
{
	extern unsigned long dc_pvr_frames(void);
	static int depth;
	static struct { void const *shader; short type; unsigned long calls; unsigned long long us; } rows[16];
	static unsigned long last_frame, frames;
	unsigned long long t0 = dc_bench_now();
	boolean fp = TEST_FLAG(group->geometry_flags, _rasterizer_geometry_first_person_bit);
	void const *shader = group->shader;
	short type = group->shader ? group->shader->base.type : -1;
	int i;

	depth++;
	group_draw_real(group, dirty);
	depth--;
	if (depth || !fp)
		return;
	for (i = 0; i < 16 && rows[i].shader && rows[i].shader != shader; i++)
		;
	if (i < 16)
	{
		rows[i].shader = shader;
		rows[i].type = type;
		rows[i].calls++;
		rows[i].us += dc_bench_now() - t0;
	}
	if (dc_pvr_frames() != last_frame)
	{
		last_frame = dc_pvr_frames();
		if (++frames % 300 == 0)
		{
			for (i = 0; i < 16 && rows[i].shader; i++)
			{
				printf("fpshader: frame=%lu shader=%p type=%d calls=%.2f us=%.1f\n", last_frame, rows[i].shader,
					rows[i].type, rows[i].calls / 300.0, rows[i].us / 300.0);
				rows[i].calls = 0;
				rows[i].us = 0;
			}
		}
	}
}
#define rasterizer_transparent_geometry_group_draw group_draw_real
static
#endif
#ifdef HALO_DC_PROBE_N136
/* PROBE (phase N136; never in a shipping build): each group's draws owned by its shader, for dc_pvr.c's owner drops:
the shader, its type and the group's kind, around the group's own draw (a linked group's by its own call) */
extern void const *halo_dc_n136_owner;
extern unsigned halo_dc_n136_flags;
static void n136_group_draw_real(struct transparent_geometry_group *group, boolean dirty);
void rasterizer_transparent_geometry_group_draw(
	struct transparent_geometry_group *group,
	boolean dirty)
{
	void const *owner = halo_dc_n136_owner;
	unsigned flags = halo_dc_n136_flags;

	halo_dc_n136_owner = group->shader;
	halo_dc_n136_flags = 0x100 | (group->shader ? (unsigned)group->shader->base.type & 0xff : 0xff) |
		(group->triangle_buffer ? 0x200 : 0) |
		(TEST_FLAG(group->geometry_flags, _rasterizer_geometry_first_person_bit) ? 0x400 : 0) |
		(TEST_FLAG(group->geometry_flags, _rasterizer_geometry_sky_bit) ? 0x800 : 0);
	n136_group_draw_real(group, dirty);
	halo_dc_n136_owner = owner;
	halo_dc_n136_flags = flags;
}
static void n136_group_draw_real(
#else
void rasterizer_transparent_geometry_group_draw(
#endif
	struct transparent_geometry_group *group,
	boolean dirty)
{
	boolean success = TRUE;
	boolean draw_active_camouflage_groups2 = FALSE;
#ifdef DC_FP_GLASS_BUILT
	/* port: (--fp-see-through-flat, b) at 3-4 views the first person's glass drawn as one flat colour by a short path,
	and the parts linked to it (the needler's glowing cores) not drawn: no sub-draw set up */
	if (DC_FP_SEE_THROUGH_FLAT && fp_see_through_flat(group, dirty))
		return;
#endif

	match_assert(
		"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_transparent_geometry.c",
		232,
		group);
	match_assert(
		"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_transparent_geometry.c",
		233,
		global_d3d_device);

	if ((!group->active_camouflage_transparent_source_object_index || dirty) &&
		rasterizer_transparent_geometry_get_group_pending_status(group))
	{
		rasterizer_transparent_geometry_set_group_pending_status(group, FALSE);

		if (group->previous_group_presorted_index != NONE)
			rasterizer_transparent_geometry_group_draw(
				rasterizer_transparent_geometry_get_group_from_presorted_index(
					group->previous_group_presorted_index),
				dirty);
#ifdef DC_LN_CONE_BUILT
		/* port: (phase LN's LN-C) the group's object, where it is an inert light fixture's (its cone): the fused body
		takes its prepared form (dc_xbox_native.c) */
		{
			extern long dc_ln_cone_object;
			boolean light_fixture_port_inert(long object_index);

			dc_ln_cone_object = DC_LN_CONE && group->object_index != NONE && light_fixture_port_inert(group->object_index) ?
				group->object_index : NONE;
		}
#endif

#ifdef DC_SMALL_GLASS_BUILT
		/* port: (phase SGP) a small object's part as one flat pass (above) */
		if (!dirty && !rasterizer_debug_options.debug_transparent_geometry_enabled && small_glass_group(group))
		{
			TG_PROBE_PATH(5);
			return;
		}
#endif
#if defined(DC_TRANSPARENT_SHORT_BUILT) && defined(DC_ITEM_RECORDS_BUILT)
		/* port: (phase N74's S2) a structure item's group by its short
		function (above): nothing after the body for such a group (its effect
		type is none, so no camouflage's second groups) */
		if (!dirty && !rasterizer_debug_options.debug_transparent_geometry_enabled && transparent_short_group(group))
		{
			TG_PROBE_PATH(1);
			return;
		}
#endif
#if defined(DC_GLASS_SHORT_BUILT) && !defined(HALO_DC_GLASS_SHORT_CHECK)
		/* port: (phase GL) a glass pane with a kept set-up by its short function (above) */
		if (!dirty && !rasterizer_debug_options.debug_transparent_geometry_enabled && glass_short_group(group))
		{
			TG_PROBE_PATH(2);
			return;
		}
#endif
#if defined(DC_MODEL_TRANSPARENT_SHORT_BUILT) && !defined(HALO_DC_GLASS_SHORT_CHECK)
		/* port: (phase GW) a model's small generic or chicago group with a kept set-up by its short function (above) */
		if (!dirty && !rasterizer_debug_options.debug_transparent_geometry_enabled &&
			model_transparent_short_group(group))
		{
			TG_PROBE_PATH(3);
			return;
		}
#endif
#if defined(HALO_DC_FP_LEAN_BUILT) && defined(HALO_DC_FP_SCREEN_BUILT) && defined(HALO_DC_FP_STENCIL_BUILT)
		/* port: (phase S1) a first-person screen piece by its short function; then the body's tail for it (its effect
		type is none: no camouflage's second groups) */
		if (!dirty && !rasterizer_debug_options.debug_transparent_geometry_enabled && fp_lean_group(group))
		{
			TG_PROBE_PATH(4);
			rasterizer_xbox_transparent_geometry_globals.last_source_object_index = group->source_object_index;
			if (group->next_group_presorted_index != NONE)
				rasterizer_transparent_geometry_group_draw(
					rasterizer_transparent_geometry_get_group_from_presorted_index(
						group->next_group_presorted_index),
					dirty);
			return;
		}
#endif

		if (rasterizer_debug_options.debug_transparent_geometry_enabled)
		{
			struct render_skinning skinning;

			if (!TEST_FLAG(group->geometry_flags, _rasterizer_geometry_no_queue_bit) &&
				group->shader &&
				group->sorted_index != NONE)
			{
				short vertex_shader_table[NUMBER_OF_RASTERIZER_VERTEX_TYPES] =
				{
					6, 6, 6, 6, 13, 13, 65, 65, NONE, NONE, NONE, NONE
				};
				short vertex_type =
					rasterizer_transparent_geometry_get_primary_vertex_type(group);
				boolean accumulate =
					rasterizer_debug_options.pad3 >=
						RASTERIZER_TRANSPARENT_GEOMETRY_ALL_GROUPS_INDEX ||
					rasterizer_debug_options.pad3 < 0;
				unsigned long seed;
				real_argb_color color;
				real minimum;
				real maximum;
				real scale;
				long component_index;

				match_assert(
					"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_transparent_geometry.c",
					280,
					vertex_type>=0 && vertex_type<NUMBER_OF_RASTERIZER_VERTEX_TYPES);
				match_assert(
					"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_transparent_geometry.c",
					281,
					vertex_shader_table[vertex_type]!=NONE);

				rasterizer_set_vertex_shader_permutation(
					vertex_shader_table[vertex_type],
					vertex_type,
					0);

				IDirect3DDevice8_SetRenderState(
					global_d3d_device,
					D3DRS_CULLMODE,
					D3DCULL_NONE);
				IDirect3DDevice8_SetRenderState(
					global_d3d_device,
					D3DRS_COLORWRITEENABLE,
					D3DCOLORWRITEENABLE_RED|D3DCOLORWRITEENABLE_GREEN|D3DCOLORWRITEENABLE_BLUE);
				IDirect3DDevice8_SetRenderState(
					global_d3d_device,
					D3DRS_ALPHABLENDENABLE,
					accumulate);
				IDirect3DDevice8_SetRenderState(
					global_d3d_device,
					D3DRS_SRCBLEND,
					D3DBLEND_ONE);
				IDirect3DDevice8_SetRenderState(
					global_d3d_device,
					D3DRS_DESTBLEND,
					D3DBLEND_ONE);
				IDirect3DDevice8_SetRenderState(
					global_d3d_device,
					D3DRS_BLENDOP,
					D3DBLENDOP_ADD);
				IDirect3DDevice8_SetRenderState(
					global_d3d_device,
					D3DRS_ALPHATESTENABLE,
					FALSE);
				IDirect3DDevice8_SetRenderState(
					global_d3d_device,
					D3DRS_ZENABLE,
					TRUE);
				IDirect3DDevice8_SetRenderState(
					global_d3d_device,
					D3DRS_ZWRITEENABLE,
					FALSE);
				IDirect3DDevice8_SetRenderState(
					global_d3d_device,
					D3DRS_ZFUNC,
					D3DCMP_LESSEQUAL);
				IDirect3DDevice8_SetRenderState(
					global_d3d_device,
					D3DRS_ZBIAS,
					0);

				csmemset(&pixel_shader, 0, sizeof(pixel_shader));

				seed = rasterizer_debug_options.pad3 +
					group->sorted_index;
				color.alpha = 1.0f;
				color.red = real_seed_random(&seed);
				color.green = real_seed_random(&seed);
				color.blue = real_seed_random(&seed);

				minimum = MIN(color.red, MIN(color.green, color.blue));
				maximum = MAX(color.red, MAX(color.green, color.blue));
				scale = 0.18f/(maximum-minimum);

				for (component_index = 0;
					component_index < NUMBEROF(color.rgb.n);
					component_index++)
					color.rgb.n[component_index] = (color.rgb.n[component_index]-minimum)*scale + 0.15f;

				if (accumulate)
				{
					real intensity = PIN(
						rasterizer_debug_options.pad3_scale, 0.0f, 1.0f);

					if (intensity == 0.0f)
						intensity = 0.03125f;

					if (rasterizer_debug_options.pad3 >=
						RASTERIZER_TRANSPARENT_GEOMETRY_ALL_GROUPS_INDEX)
					{
						color.red *= intensity;
						color.green *= intensity;
						color.blue *= intensity;
					}
					else
					{
						color.red= color.green= color.blue= intensity;
					}
				}

				match_assert(
					"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_transparent_geometry.c",
					342,
					color.red >=0.0f && color.red <=1.0f);
				match_assert(
					"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_transparent_geometry.c",
					343,
					color.green>=0.0f && color.green<=1.0f);
				match_assert(
					"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_transparent_geometry.c",
					344,
					color.blue >=0.0f && color.blue <=1.0f);

				pixel_shader.final_combiner_constant_0 =
					real_rgb_color_to_pixel32(&color.rgb);
				pixel_shader.combiner_count = 1;
				pixel_shader.final_combiner_inputs_abcd = 1;
				rasterizer_set_pixel_shader(&pixel_shader);

				if (group->node_matrices && group->node_matrix_count)
				{
					skinning.node_matrix_count = group->node_matrix_count;
					skinning.node_matrices = group->node_matrices;
				}
				else
				{
					skinning.node_matrix_count = 1;
					skinning.node_matrices = global_identity4x3;
				}
				rasterizer_set_model_skinning(&skinning);

				{
					real camera_transform[3][4] =
					{
						{ 1.0f, 0.0f, 0.0f, 0.0f },
						{ 0.0f, 1.0f, 0.0f, 0.0f },
						{ 0.0f, 0.0f, 1.0f, 0.0f }
					};

					if (TEST_FLAG(group->geometry_flags, _rasterizer_geometry_viewspace_bit))
					{
						camera_transform[0][0] =
							global_window_parameters.frustum.view_to_world.forward.i;
						camera_transform[0][1] =
							global_window_parameters.frustum.view_to_world.left.i;
						camera_transform[0][2] =
							global_window_parameters.frustum.view_to_world.up.i;
						camera_transform[0][3] =
							global_window_parameters.camera.position.x;
						camera_transform[1][0] =
							global_window_parameters.frustum.view_to_world.forward.j;
						camera_transform[1][1] =
							global_window_parameters.frustum.view_to_world.left.j;
						camera_transform[1][2] =
							global_window_parameters.frustum.view_to_world.up.j;
						camera_transform[1][3] =
							global_window_parameters.camera.position.y;
						camera_transform[2][0] =
							global_window_parameters.frustum.view_to_world.forward.k;
						camera_transform[2][1] =
							global_window_parameters.frustum.view_to_world.left.k;
						camera_transform[2][2] =
							global_window_parameters.frustum.view_to_world.up.k;
						camera_transform[2][3] =
							global_window_parameters.camera.position.z;
				}

				IDirect3DDevice8_SetVertexShaderConstant(
					global_d3d_device,
					RASTERIZER_TRANSPARENT_GEOMETRY_CAMERA_CONSTANT_INDEX,
					camera_transform,
					3);
				}

				success = TRUE;
				rasterizer_transparent_geometry_group_draw__internal(group, FALSE);

				if (!accumulate)
				{
					char string[256];

					sprintf(string, "%.03f", group->z_sort);
					color.red = PIN(color.red*3.0f, 0.0f, 1.0f);
					color.green = PIN(color.red*3.0f, 0.0f, 1.0f);
					color.blue = PIN(color.red*3.0f, 0.0f, 1.0f);
					render_debug_string_at_point(
						FALSE,
						&group->centroid,
						string,
						&color);
				}
			}
		}
		else
		{
			short pass;
			/* port: (phase N4 part 4) the pass's item set up from its record
			(dc_native_transparent_record_take): what its native draw never
			reads is skipped */
			boolean recorded = FALSE;
			/* port: (phase N67's TF, --fp-screen) a numeric shader's record taken
			by its digit */
			boolean numeric_taken = FALSE;
#ifdef DC_MODEL_TRANSPARENT_SHORT_BUILT
			/* port: (phase GW) a model's generic or chicago group's keep (1: kept as drawn; the check: 1 after its
			replay, the whole way next) */
			int model_keep = 0;
#endif
#ifdef HALO_DC_FP_STENCIL_BUILT
			/* port: (--fp-stencil) a first-person group's first pass drawn; and
			whether the game drew it at all (an effect that does not overdraw
			the weapon skips it) */
			boolean fp_first_drawn = FALSE, fp_first_overdraws = TRUE;
#endif

			if (group->effect_type == _render_model_effect_type_cortana)
			{
				long source_object_index = group->source_object_index;

				if (source_object_index != rasterizer_xbox_transparent_geometry_globals.last_source_object_index &&
					!dirty)
				{
					struct transparent_geometry_group *source_group = group;

					rasterizer_set_vertex_shader_permutation(
						13,
						rasterizer_transparent_geometry_get_primary_vertex_type(group),
						0);

					SetRenderStateSmart(D3DRS_CULLMODE, D3DCULL_NONE);
					SetRenderStateSmart(D3DRS_COLORWRITEENABLE, 0);
					SetRenderStateSmart(D3DRS_ALPHABLENDENABLE, FALSE);
					SetRenderStateSmart(D3DRS_ALPHATESTENABLE, FALSE);
					SetRenderStateSmart(D3DRS_ZENABLE, TRUE);
					SetRenderStateSmart(D3DRS_ZWRITEENABLE, TRUE);
					SetRenderStateSmart(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
					IDirect3DDevice8_SetRenderState(
						global_d3d_device,
						D3DRS_ZBIAS,
						0);

					csmemset(&pixel_shader, 0, sizeof(pixel_shader));
					pixel_shader.combiner_count = 1;
					rasterizer_set_pixel_shader(&pixel_shader);

					do
					{
						if (source_group->source_object_index != source_object_index ||
							source_group->effect_type != _render_model_effect_type_cortana)
							break;

						if (!shader_ignores_effect(source_group->shader))
						{
							struct render_skinning skinning;

							if (source_group->node_matrices && source_group->node_matrix_count)
							{
								skinning.node_matrix_count = source_group->node_matrix_count;
								skinning.node_matrices = source_group->node_matrices;
							}
							else
							{
								skinning.node_matrix_count = 1;
								skinning.node_matrices = global_identity4x3;
							}
							rasterizer_set_model_skinning(&skinning);

							if (group->lighting)
								rasterizer_set_model_lighting(source_group->lighting);

							rasterizer_transparent_geometry_group_draw__internal(
								source_group,
								FALSE);
						}
					}
					while (source_group = rasterizer_transparent_geometry_next_group(source_group));
				}
			}

			if (!TEST_FLAG(group->geometry_flags, _rasterizer_geometry_no_queue_bit) &&
				global_window_parameters.rasterizer_target == 0 &&
				!dirty)
			{
				if (rasterizer_debug_options.active_camouflage_multipass_enabled ?
					(group->shader &&
						group->shader->base.type == _shader_type_model &&
						group->effect_type == _render_model_effect_type_active_camouflage &&
						group->source_object_index !=
							rasterizer_xbox_transparent_geometry_globals.last_source_object_index) :
					(!group->shader ||
						(group->shader->base.type != _shader_type_transparent_water &&
							!shader_is_water_decal(group->shader))))
				{
					rasterizer_active_camouflage_cache_primary_render_target();
				}
			}

			if (!TEST_FLAG(group->geometry_flags, _rasterizer_geometry_no_queue_bit) &&
				global_window_parameters.rasterizer_target == 0 &&
				group->effect_type == _render_model_effect_type_active_camouflage &&
				group->shader &&
				group->shader->base.type == _shader_type_model &&
				!dirty)
			{
				struct transparent_geometry_group const *next_group =
					rasterizer_transparent_geometry_next_group(group);

				if (!next_group ||
					next_group->effect_type != _render_model_effect_type_active_camouflage ||
					next_group->source_object_index != group->source_object_index ||
					!next_group->shader ||
					next_group->shader->base.type != _shader_type_model)
					draw_active_camouflage_groups2 = TRUE;
			}

			if (!group->shader)
			{
				group->render_proc(
					group->first_triangle_index,
					group->triangle_count);
			}
			else
			{
				short shader_permutation_index =
					shader_get_vertex_shader_permutation(group->shader);
				short vertex_type =
					rasterizer_transparent_geometry_get_primary_vertex_type(group);
#ifdef HALO_DREAMCAST
				/* port: (phase N38 part 2, build.py --item-records) a structure
				generic item, a function of its shader, permutations and the game's
				time, drawn from its record's rows: the game's group draw replaced
				(dc_native_item_rows; the check build makes it the game's way and
				compares) */
				boolean item_eligible = FALSE, item_fast = FALSE, item_time_free = FALSE;
				float item_rows[11][4];
				float const item_time = global_frame_parameters.game_time_sec;

#ifdef DC_ITEM_RECORDS_BUILT
				if ((group->shader->base.type == _shader_type_transparent_generic ||
					group->shader->base.type == _shader_type_transparent_chicago) &&
					group->vertex_buffer && !group->triangle_buffer && group->dynamic_triangle_buffer_index >= 0 &&
					!group->animation && !group->node_matrices && !dirty && group->effect_type == 0 &&
					group->model_base_map_scale.i == 1.0f && group->model_base_map_scale.j == 1.0f &&
					rasterizer_debug_options.draw_environment_fog &&
					(group->geometry_flags &
						(FLAG(_rasterizer_geometry_sky_bit) | FLAG(_rasterizer_geometry_first_person_bit) |
						FLAG(_rasterizer_geometry_no_zbuffer_bit) | FLAG(_rasterizer_geometry_viewspace_bit))) == 0)
				{
					short item_map, item_maps;
					unsigned long item_flags, item_radiosity;
					long item_layers;
					boolean item_free = TRUE;
					unsigned char const *item_map_array = NULL;

					if (group->shader->base.type == _shader_type_transparent_generic)
					{
						struct shader_transparent_generic_definition const *item_shader =
							(struct shader_transparent_generic_definition *)
								shader_get_and_verify_type(group->shader, _shader_type_transparent_generic);

						item_layers = item_shader->generic.extra_layers.count;
						item_flags = item_shader->generic.flags;
						item_radiosity = item_shader->shader.radiosity.flags;
						item_maps = item_shader->generic.maps.count;
						for (item_map = 0; item_map < item_maps && item_free; item_map++)
						{
							struct shader_texture_animation const *item_animation =
								&TAG_BLOCK_GET_ELEMENT(&item_shader->generic.maps, item_map,
									struct shader_transparent_generic_map)->map_animation;

							item_free = item_animation->u_scale == 0.0f && item_animation->v_scale == 0.0f &&
								item_animation->r_scale == 0.0f;
						}
					}
					else
					{
						struct shader_transparent_chicago_definition const *item_shader =
							(struct shader_transparent_chicago_definition *)
								shader_get_and_verify_type(group->shader, _shader_type_transparent_chicago);

						item_layers = item_shader->chicago.extra_layers.count;
						item_flags = item_shader->chicago.flags;
						item_radiosity = item_shader->shader.radiosity.flags;
						item_maps = item_shader->chicago.maps.count;
						for (item_map = 0; item_map < item_maps && item_free; item_map++)
						{
							struct shader_texture_animation const *item_animation =
								&TAG_BLOCK_GET_ELEMENT(&item_shader->chicago.maps, item_map,
									struct shader_transparent_chicago_map)->map_animation;

							item_free = item_animation->u_scale == 0.0f && item_animation->v_scale == 0.0f &&
								item_animation->r_scale == 0.0f;
						}
					}
					(void)item_map_array;
					/* (a lit shader reads the group's lighting, which is not in the key) */
					item_eligible = item_layers == 0 &&
						!TEST_FLAG(item_radiosity, _shader_radiosity_FILTHY_transparent_lit_bit) &&
						(item_flags &
							(FLAG(_shader_transparent_flag_numeric_bit) |
							FLAG(_shader_transparent_flag_scale_first_map_with_distance_bit) |
							FLAG(_shader_transparent_flag_first_map_is_in_screenspace_bit))) == 0;
					/* (every map's animation scales 0: the rows do not read the time) */
					item_time_free = item_eligible && item_free;
				}
				if (item_eligible)
				{
					SetRenderStateSmart(D3DRS_ZENABLE, TRUE);
					SetRenderStateSmart(D3DRS_ZWRITEENABLE, FALSE);
					SetRenderStateSmart(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
					SetRenderStateSmart(D3DRS_ZBIAS, shader_is_decal(group->shader) ? rasterizer_debug_options.zbias : 0);
					dc_native_material_draw_begin(group->shader, FALSE);
					item_fast = dc_native_item_rows(vertex_type, shader_permutation_index, group->shader_permutation_index,
						0, item_time, item_time_free, item_rows);
				}
#endif
#endif

				if (!TEST_FLAG(group->geometry_flags, _rasterizer_geometry_no_queue_bit))
				{
					struct render_skinning skinning;

					if (group->node_matrices && group->node_matrix_count)
					{
						skinning.node_matrix_count = group->node_matrix_count;
						skinning.node_matrices = group->node_matrices;
					}
					else
					{
						skinning.node_matrix_count = 1;
						skinning.node_matrices = global_identity4x3;
					}
					rasterizer_set_model_skinning(&skinning);

					if (group->lighting)
						rasterizer_set_model_lighting(group->lighting);
				}

				if (item_fast)
				{
				}
				else if (TEST_FLAG(group->geometry_flags, _rasterizer_geometry_no_zbuffer_bit))
				{
					if (global_window_parameters.rasterizer_target == 0)
						rasterizer_set_frustum_z(0.00390625f, 1024.0f);

					SetRenderStateSmart(D3DRS_ZENABLE, FALSE);
					SetRenderStateSmart(D3DRS_ZBIAS, 0);
				}
				else
				{
					SetRenderStateSmart(D3DRS_ZENABLE, TRUE);
					SetRenderStateSmart(D3DRS_ZWRITEENABLE, FALSE);
					SetRenderStateSmart(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
					SetRenderStateSmart(
						D3DRS_ZBIAS,
						shader_is_decal(group->shader) ?
							rasterizer_debug_options.zbias :
							0);
				}

#ifdef HALO_DREAMCAST
				/* port: the group's shader, its material type (dc_material_types.h):
				the native paths its draws reach read it */
#ifdef HALO_DC_TRANSPARENT_COMPOSITE
				/* port: (--transparent-composite) the scale a composite is drawn through */
				dc_native_transparent_base_map_scale[0] = group->model_base_map_scale.i;
				dc_native_transparent_base_map_scale[1] = group->model_base_map_scale.j;
#endif
				if (!item_fast)
					dc_native_material_draw_begin(group->shader,
						TEST_FLAG(group->geometry_flags, _rasterizer_geometry_sky_bit));
				else
				{
					/* the record's rows, c[-84..-74], and the draw */
					IDirect3DDevice8_SetVertexShaderConstant(global_d3d_device, VSH_CONSTANTS__TEXSCALE_OFFSET,
						item_rows, 11);
					rasterizer_transparent_geometry_group_draw__internal(group, FALSE);
				}
#endif
#ifdef HALO_DC_FP_STENCIL_BUILT
				fp_first_drawn = FALSE;
				fp_first_overdraws = TRUE;
#endif
				for (pass = 0;
					pass < RASTERIZER_TRANSPARENT_GEOMETRY_MAXIMUM_PASSES && !item_fast;
					pass++)
				{
					recorded = FALSE;
					numeric_taken = FALSE;
#ifdef DC_MODEL_TRANSPARENT_SHORT_BUILT
					model_keep = 0;
#endif
#ifdef HALO_DC_FP_SCREEN_BUILT
					/* port: (phase N67's TF, --fp-screen) a first-person piece's
					second pass sent with its first by the native draw: the states
					it leaves set, and nothing drawn */
					if (pass > 0 && TEST_FLAG(group->geometry_flags, _rasterizer_geometry_first_person_bit) &&
						group->effect_type != _render_model_effect_type_active_camouflage &&
						dc_native_fp_screen_second_sent())
					{
						rasterizer_set_stencil_mode(RASTERIZER_STENCIL_MODE_REJECT);
						SetRenderStateSmart(D3DRS_ZENABLE, FALSE);
						continue;
					}
#endif
					if (TEST_FLAG(group->geometry_flags, _rasterizer_geometry_first_person_bit))
					{
						if (group->effect_type == _render_model_effect_type_active_camouflage)
						{
							if (pass > 0)
								break;

							rasterizer_set_frustum_z(
								rasterizer_globals.first_person_weapon_near_clip_distance,
								rasterizer_globals.first_person_weapon_far_clip_distance);
						}
						else if (!pass)
						{
							if (group->shader &&
								group->shader->base.type == _shader_type_effect &&
								TEST_FLAG(
									((struct shader_effect_definition *)
										shader_get_and_verify_type(
											group->shader,
											_shader_type_effect))->flags,
									_shader_effect_flags_dont_overdraw_first_person_weapon_bit))
							{
#ifdef HALO_DC_FP_STENCIL_BUILT
								fp_first_overdraws = FALSE;
#endif
								continue;
							}

							rasterizer_set_stencil_mode(RASTERIZER_STENCIL_MODE_ACCEPT);
#ifdef HALO_DC_FP_STENCIL_BUILT
							/* port: (--fp-stencil) the Xbox's stencil split of the two
							passes, without a stencil. There the first pass, on the
							weapon, is depth-tested in the world's z range against the
							weapon's own (_rasterizer_model_end put the world's back), and
							passes unless the piece is over 5 times as far as the weapon
							at that pixel: the piece is drawn once, the weapon not
							hiding it, on it and (the second pass) off it. So the first
							is left out and the second, depth test off, draws it all.
							(The picture page's others: variant 1 the first in the first
							person's z range, depth-tested, the second left out; variant
							2 the second left out) */
							if (DC_FP_STENCIL)
							{
								fp_first_overdraws = TRUE;
								if (HALO_DC_FP_STENCIL_VARIANT == 0)
									continue;
								fp_first_drawn = TRUE;
								if (HALO_DC_FP_STENCIL_VARIANT == 1)
									dc_native_fp_transparent_depth(DC_FP_DEPTH_FIRST_PERSON);
							}
#endif
						}
						else
						{
							rasterizer_set_stencil_mode(RASTERIZER_STENCIL_MODE_REJECT);
#ifdef HALO_DC_FP_STENCIL_BUILT
							/* port: (--fp-stencil) the second pass: left out where the
							first was drawn (variants 1 and 2); an effect that does not
							overdraw the weapon (its first pass skipped) drawn in the
							world's z range with the group's depth test, which fails on
							the weapon (1/w scaled by FIRST_PERSON_DEPTH_SCALE there):
							off it only, as the Xbox's stencil keeps it */
							if (DC_FP_STENCIL && fp_first_drawn)
							{
								SetRenderStateSmart(D3DRS_ZENABLE, FALSE);
								continue;
							}
							if (DC_FP_STENCIL && !fp_first_overdraws)
							{
								static boolean told;

								if (!told)
								{
									printf("halo: --fp-stencil: a first-person effect that does not overdraw the weapon: "
										"its second pass drawn off it by depth\n");
									told = TRUE;
								}
								dc_native_fp_transparent_depth(DC_FP_DEPTH_WORLD);
							}
							else
#endif
							SetRenderStateSmart(D3DRS_ZENABLE, FALSE);
						}
					}
					else if (pass > 0)
					{
						break;
					}

#ifdef DC_MODEL_TRANSPARENT_SHORT_BUILT
					/* port: (phase GW) a model's generic or chicago group: its set-up kept for the frame's later ones of
					its shader and inputs; or (the long way of a group with a keep: the check) drawn from it, then the
					whole way and compared */
					/* (port: phase MG: a shader of extra layers, after its layers, in its case below) */
					if (pass == 0 && ((group->shader->base.type != _shader_type_transparent_generic &&
						group->shader->base.type != _shader_type_transparent_chicago) ||
						!model_transparent_layers(group->shader)) &&
						(model_keep = model_transparent_keep(group, dirty, vertex_type)) < 0)
					{
						model_keep = 0;
						continue;
					}
#endif
					switch (group->shader->base.type)
					{
						case _shader_type_model:
							switch (group->effect_type)
							{
								case _render_model_effect_type_active_camouflage:
									if (rasterizer_xbox_transparent_geometry_globals.test_no_more_active_camo)
										return;

									rasterizer_active_camouflage_draw(group);
									break;

								default:
									match_vassert(
										"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_transparent_geometry.c",
										683,
										FALSE,
										"### ERROR unsupported model effect type in transparent group");
									break;
							}
							continue;

						case _shader_type_effect:
							{
								struct shader_effect_definition const *shader_effect =
									(struct shader_effect_definition *)
										shader_get_and_verify_type(
											group->shader,
											_shader_type_effect);
								boolean secondary_map_active =
									shader_effect->secondary_map.index != NONE &&
									shader_effect->secondary_map_anchor !=
										_shader_effect_secondary_map_anchor_zsprite;
								boolean uses_nonlinear_tint =
									TEST_FLAG(shader_effect->flags, _shader_effect_uses_nonlinear_tint_bit);
								real vsh_constants__inverse[3][4];
								real vsh_constants__texanim[4][4];
								short combiner_index;
								long result;

								/* stage 0 comes from the geometry group, not from the shader */
								rasterizer_set_texture_bitmap_data(0, group->lightmap);
								SetTextureStageStateSmart(0, D3DTSS_ADDRESSU,
									TEST_FLAG(shader_effect->primary_map_flags,
										_shader_effect_map_u_clamp_bit) ?
										D3DTADDRESS_CLAMP : D3DTADDRESS_WRAP);
								SetTextureStageStateSmart(0, D3DTSS_ADDRESSV,
									TEST_FLAG(shader_effect->primary_map_flags,
										_shader_effect_map_v_clamp_bit) ?
										D3DTADDRESS_CLAMP : D3DTADDRESS_WRAP);
								SetTextureStageStateSmart(0, D3DTSS_MAGFILTER,
									TEST_FLAG(shader_effect->primary_map_flags,
										_shader_effect_map_point_sampled_bit) ?
										D3DTEXF_POINT : D3DTEXF_LINEAR);
								SetTextureStageStateSmart(0, D3DTSS_MINFILTER,
									TEST_FLAG(shader_effect->primary_map_flags,
										_shader_effect_map_point_sampled_bit) ?
										D3DTEXF_POINT : D3DTEXF_LINEAR);
								SetTextureStageStateSmart(0, D3DTSS_MIPFILTER,
									TEST_FLAG(shader_effect->primary_map_flags,
										_shader_effect_map_point_sampled_bit) ?
										D3DTEXF_POINT : D3DTEXF_LINEAR);

								if (shader_effect->secondary_map.index != NONE)
								{
									rasterizer_set_texture(
										1,
										0,
										1,
										shader_effect->secondary_map.index,
										group->shader_permutation_index);
									SetTextureStageStateSmart(1, D3DTSS_ADDRESSU,
										TEST_FLAG(shader_effect->secondary_map_flags,
											_shader_effect_map_u_clamp_bit) ?
											D3DTADDRESS_CLAMP : D3DTADDRESS_WRAP);
									SetTextureStageStateSmart(1, D3DTSS_ADDRESSV,
										TEST_FLAG(shader_effect->secondary_map_flags,
											_shader_effect_map_v_clamp_bit) ?
											D3DTADDRESS_CLAMP : D3DTADDRESS_WRAP);
									SetTextureStageStateSmart(1, D3DTSS_MAGFILTER,
										TEST_FLAG(shader_effect->secondary_map_flags,
											_shader_effect_map_point_sampled_bit) ?
											D3DTEXF_POINT : D3DTEXF_LINEAR);
									SetTextureStageStateSmart(1, D3DTSS_MINFILTER,
										TEST_FLAG(shader_effect->secondary_map_flags,
											_shader_effect_map_point_sampled_bit) ?
											D3DTEXF_POINT : D3DTEXF_LINEAR);
									SetTextureStageStateSmart(1, D3DTSS_MIPFILTER,
										TEST_FLAG(shader_effect->secondary_map_flags,
											_shader_effect_map_point_sampled_bit) ?
											D3DTEXF_POINT : D3DTEXF_LINEAR);
								}

								SetRenderStateSmart(D3DRS_CULLMODE, D3DCULL_NONE);
								SetRenderStateSmart(
									D3DRS_COLORWRITEENABLE,
									D3DCOLORWRITEENABLE_RED|D3DCOLORWRITEENABLE_GREEN|D3DCOLORWRITEENABLE_BLUE);
								SetRenderStateSmart(D3DRS_ALPHABLENDENABLE, TRUE);
								SetRenderStateSmart(D3DRS_ALPHATESTENABLE, FALSE);
								rasterizer_set_framebuffer_blend_function(
									shader_effect->framebuffer_blend_function);
								rasterizer_set_vertex_shader_permutation(
									TRANSPARENT_GEOMETRY_VERTEX_SHADER_EFFECT,
									vertex_type,
									shader_permutation_index);

								vsh_constants__inverse[0][0] = 1.0f;
								vsh_constants__inverse[0][1] = 0.0f;
								vsh_constants__inverse[0][2] = 0.0f;
								vsh_constants__inverse[0][3] = 0.0f;
								vsh_constants__inverse[1][0] = 0.0f;
								vsh_constants__inverse[1][1] = 1.0f;
								vsh_constants__inverse[1][2] = 0.0f;
								vsh_constants__inverse[1][3] = 0.0f;
								vsh_constants__inverse[2][0] = 0.0f;
								vsh_constants__inverse[2][1] = 0.0f;
								vsh_constants__inverse[2][2] = 1.0f;
								vsh_constants__inverse[2][3] = 0.0f;
								vsh_constants__texanim[0][0] = 1.0f;
								vsh_constants__texanim[0][1] = 0.0f;
								vsh_constants__texanim[0][2] = 0.0f;
								vsh_constants__texanim[0][3] = 0.0f;
								vsh_constants__texanim[1][0] = 0.0f;
								vsh_constants__texanim[1][1] = 1.0f;
								vsh_constants__texanim[1][2] = 0.0f;
								vsh_constants__texanim[1][3] = 0.0f;
								vsh_constants__texanim[2][0] = 0.0f;
								vsh_constants__texanim[2][1] = 0.0f;
								vsh_constants__texanim[2][2] = 0.0f;
								vsh_constants__texanim[2][3] = 0.0f;
								vsh_constants__texanim[3][0] = 0.0f;
								vsh_constants__texanim[3][1] = 0.0f;
								vsh_constants__texanim[3][2] = 0.0f;
								vsh_constants__texanim[3][3] = 0.0f;

								if (TEST_FLAG(group->geometry_flags, _rasterizer_geometry_viewspace_bit))
								{
									vsh_constants__inverse[0][0] =
										global_window_parameters.frustum.view_to_world.forward.i;
									vsh_constants__inverse[0][1] =
										global_window_parameters.frustum.view_to_world.left.i;
									vsh_constants__inverse[0][2] =
										global_window_parameters.frustum.view_to_world.up.i;
									vsh_constants__inverse[0][3] =
										global_window_parameters.camera.position.x;
									vsh_constants__inverse[1][0] =
										global_window_parameters.frustum.view_to_world.forward.j;
									vsh_constants__inverse[1][1] =
										global_window_parameters.frustum.view_to_world.left.j;
									vsh_constants__inverse[1][2] =
										global_window_parameters.frustum.view_to_world.up.j;
									vsh_constants__inverse[1][3] =
										global_window_parameters.camera.position.y;
									vsh_constants__inverse[2][0] =
										global_window_parameters.frustum.view_to_world.forward.k;
									vsh_constants__inverse[2][1] =
										global_window_parameters.frustum.view_to_world.left.k;
									vsh_constants__inverse[2][2] =
										global_window_parameters.frustum.view_to_world.up.k;
									vsh_constants__inverse[2][3] =
										global_window_parameters.camera.position.z;
								}

								if (secondary_map_active)
								{
									shader_texture_animation_evaluate(
										&shader_effect->secondary_map_animation,
										group->animation,
										group->model_base_map_scale.i,
										group->model_base_map_scale.j,
										0.0f,
										0.0f,
										0.0f,
										global_frame_parameters.game_time_sec,
										(real_vector4d *)vsh_constants__texanim[2],
										(real_vector4d *)vsh_constants__texanim[3]);
								}

								result = IDirect3DDevice8_SetVertexShaderConstant(
									global_d3d_device,
									VSH_CONSTANTS__INVERSE_OFFSET,
									vsh_constants__inverse,
									VSH_CONSTANTS__INVERSE_COUNT);
								if (success && result >= 0)
								{
									success = TRUE;
								}
								else
								{
									success = FALSE;
									rasterizer_error(
										result,
										"IDirect3DDevice8_SetVertexShaderConstant(global_d3d_device, VSH_CONSTANTS__INVERSE_OFFSET, vsh_constants__inverse, VSH_CONSTANTS__INVERSE_COUNT)");
								}

								result = IDirect3DDevice8_SetVertexShaderConstant(
									global_d3d_device,
									VSH_CONSTANTS__TEXANIM_OFFSET,
									vsh_constants__texanim,
									4);
								if (success && result >= 0)
								{
									success = TRUE;
								}
								else
								{
									success = FALSE;
									rasterizer_error(
										result,
										"IDirect3DDevice8_SetVertexShaderConstant(global_d3d_device, VSH_CONSTANTS__TEXANIM_OFFSET, vsh_constants__texanim, 4)");
								}

								if (rasterizer_debug_options.zsprite_enabled &&
									shader_effect->secondary_map_anchor ==
										_shader_effect_secondary_map_anchor_zsprite &&
									shader_effect->secondary_map.index != NONE &&
									!TEST_FLAG(group->geometry_flags, _rasterizer_geometry_first_person_bit))
								{
									struct render_camera const *camera = &global_window_parameters.camera;
									real vsh_constants__zsprite[2][4];
									real radius_scale =
										shader_effect->secondary_map_zsprite_radius_scale != 0.0f ?
											shader_effect->secondary_map_zsprite_radius_scale : 1.0f;
									real depth_range =
										RASTERIZER_GLOBALS_FLOATING_POINT_ZBUFFER(rasterizer_globals) ?
										1.0e30f : 16777215.0f;
									real z_near = camera->z_near;
									real z_far = camera->z_far;

									vsh_constants__zsprite[0][0] = z_far*depth_range/(z_far - z_near);
									vsh_constants__zsprite[0][1] = -(vsh_constants__zsprite[0][0]*z_near);
									vsh_constants__zsprite[0][2] =
										radius_scale*shader_effect->secondary_map_radius;
									vsh_constants__zsprite[0][3] =
										camera->z_near + 0.01f;
									vsh_constants__zsprite[1][0] =
										camera->forward.i;
									vsh_constants__zsprite[1][1] =
										camera->forward.j;
									vsh_constants__zsprite[1][2] =
										camera->forward.k;
									vsh_constants__zsprite[1][3] = -dot_product3d(
										&camera->forward,
										(real_vector3d *)&camera->position);

									result = IDirect3DDevice8_SetVertexShaderConstant(
										global_d3d_device,
										VSH_CONSTANTS__ZSPRITE_OFFSET,
										vsh_constants__zsprite,
										VSH_CONSTANTS__ZSPRITE_COUNT);
									if (success && result >= 0)
									{
										success = TRUE;
									}
									else
									{
										success = FALSE;
										rasterizer_error(
											result,
											"IDirect3DDevice8_SetVertexShaderConstant(global_d3d_device, VSH_CONSTANTS__ZSPRITE_OFFSET, vsh_constants__zsprite, VSH_CONSTANTS__ZSPRITE_COUNT)");
									}
								}

								csmemset(&pixel_shader, 0, sizeof(pixel_shader));
								pixel_shader.alpha_inputs[0] = 0x18201415;
								pixel_shader.alpha_outputs[0] = 0x000000C4;
								pixel_shader.final_combiner_inputs_abcd = 0x0000000C;
								pixel_shader.final_combiner_inputs_efg = 0x00001C00;
								if (uses_nonlinear_tint)
								{
									pixel_shader.rgb_inputs[0] = 0x08080000;
									pixel_shader.rgb_outputs[0] = 0x000000C0;
									pixel_shader.rgb_inputs[1] = 0x0C0C0000;
									pixel_shader.rgb_outputs[1] = 0x000000C0;
									pixel_shader.rgb_inputs[2] = 0x250C0508;
									pixel_shader.rgb_outputs[2] = 0x00000C00;
									combiner_index = 3;
								}
								else
								{
									pixel_shader.rgb_inputs[0] = 0x08050000;
									pixel_shader.rgb_outputs[0] = 0x000000C0;
									combiner_index = 1;
								}

								if (secondary_map_active)
								{
									pixel_shader.alpha_inputs[combiner_index] = 0x1C190000;
									pixel_shader.alpha_outputs[combiner_index] = 0x000000C0;
									pixel_shader.rgb_inputs[combiner_index] = 0x0C090000;
									pixel_shader.rgb_outputs[combiner_index] = 0x000000C0;
									combiner_index++;
								}

								if (rasterizer_debug_options.zsprite_enabled &&
									shader_effect->secondary_map_anchor ==
										_shader_effect_secondary_map_anchor_zsprite &&
									shader_effect->secondary_map.index != NONE &&
									!TEST_FLAG(group->geometry_flags, _rasterizer_geometry_first_person_bit))
								{
									pixel_shader.texture_modes = 0x00054421;
									pixel_shader.input_texture = 0x00110000;
									pixel_shader.dot_mapping = 0;
									SetTextureStageStateSmart(1, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
									SetTextureStageStateSmart(1, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
									SetTextureStageStateSmart(1, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
									SetTextureStageStateSmart(1, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
									SetTextureStageStateSmart(1, D3DTSS_MIPFILTER, D3DTEXF_LINEAR);
									result = IDirect3DDevice8_SetStreamSource(
										global_d3d_device,
										1,
										rasterizer_xbox_transparent_geometry_globals.texcoord_stream,
										2*sizeof(byte));
									if (success && result >= 0)
									{
										success = TRUE;
									}
									else
									{
										success = FALSE;
										rasterizer_error(
											result,
											"IDirect3DDevice8_SetStreamSource(global_d3d_device, 1, rasterizer_xbox_transparent_geometry_texcoord_stream, 2*sizeof(byte))");
									}
									rasterizer_set_texture(
										1,
										0,
										0,
										shader_effect->secondary_map.index,
										group->shader_permutation_index);
								}
								else
								{
									pixel_shader.texture_modes = PS_TEXTUREMODES(
										PS_TEXTUREMODES_PROJECT2D,
										secondary_map_active ? PS_TEXTUREMODES_PROJECT2D : PS_TEXTUREMODES_NONE,
										PS_TEXTUREMODES_NONE,
										PS_TEXTUREMODES_NONE);
								}

								if (rasterizer_debug_options.draw_environment_fog &&
									!TEST_FLAG(group->geometry_flags, _rasterizer_geometry_no_fog_bit))
								{
									switch (shader_effect->framebuffer_blend_function)
									{
										case _framebuffer_blend_function_alpha_blend:
											pixel_shader.alpha_inputs[combiner_index] = 0x1C140000;
											pixel_shader.alpha_outputs[combiner_index] = 0x00000C00;
											break;

										case _framebuffer_blend_function_multiply:
										case _framebuffer_blend_function_component_min:
											pixel_shader.rgb_inputs[combiner_index] = 0x0C142034;
											pixel_shader.rgb_outputs[combiner_index] = 0x00000C00;
											break;

										case _framebuffer_blend_function_double_multiply:
											pixel_shader.rgb_inputs[combiner_index] = 0x0C14A034;
											pixel_shader.rgb_outputs[combiner_index] = 0x00000C00;
											break;

										case _framebuffer_blend_function_add:
										case _framebuffer_blend_function_subtract:
										case _framebuffer_blend_function_component_max:
											pixel_shader.rgb_inputs[combiner_index] = 0x0C140000;
											pixel_shader.rgb_outputs[combiner_index] = 0x00000C00;
											break;

										case _framebuffer_blend_function_alpha_multiply_add:
											pixel_shader.alpha_inputs[combiner_index] = 0x1C140000;
											pixel_shader.alpha_outputs[combiner_index] = 0x00000C00;
											pixel_shader.rgb_inputs[combiner_index] = 0x0C140000;
											pixel_shader.rgb_outputs[combiner_index] = 0x00000C00;
											break;

										default:
											match_vassert(
												"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_transparent_geometry.c",
												930,
												FALSE,
												"### ERROR unsupported framebuffer blend function");
											break;
									}
									combiner_index++;
								}
								pixel_shader.combiner_count = combiner_index;

							}
							break;

						case _shader_type_transparent_generic:
						{
							struct shader_transparent_generic_definition const *shader_transparent_generic =
								(struct shader_transparent_generic_definition *)
									shader_get_and_verify_type(
										group->shader,
										_shader_type_transparent_generic);
							short bitmap_sequence_index = group->shader_permutation_index;
							real vsh_constants__texanim[8][4];
							short layer_index;
							short map_index;
							short stage_index;
							long result;

							for (layer_index = 0;
								layer_index < shader_transparent_generic->generic.extra_layers.count;
								layer_index++)
							{
								struct transparent_geometry_group layer_group;
								long layer_shader_index = TAG_BLOCK_GET_ELEMENT(
									&shader_transparent_generic->generic.extra_layers,
									layer_index,
									struct tag_reference)->index;

								/* port: a layer of no shader (one a map's tags had
								wrong) is not drawn */
								if (layer_shader_index == NONE)
									continue;
								csmemcpy(&layer_group, group, sizeof(layer_group));
								layer_group.sorted_index = NONE;
								layer_group.shader = shader_definition_get(layer_shader_index);
								transparent_geometry_layer_draw(&layer_group, dirty);
							}
#ifdef DC_MODEL_TRANSPARENT_SHORT_BUILT
							/* port: (phase MG, --model-transparent-layers) a model group's shader of extra layers: its
							own draw's keep, or its draw from it, after its layers' draws */
							if (pass == 0 && shader_transparent_generic->generic.extra_layers.count &&
								(model_keep = model_transparent_keep(group, dirty, vertex_type)) < 0)
							{
								model_keep = 0;
								continue;
							}
#endif

							/* port: (phase N67's TF) the digit found before the record's take,
							which keys a numeric shader's by it */
							if (TEST_FLAG(shader_transparent_generic->generic.flags, _shader_transparent_flag_numeric_bit) &&
								group->animation &&
								shader_transparent_generic->generic.maps.count > 0)
							{
								struct bitmap_group const *bitmap_group =
									bitmap_group_get(TAG_BLOCK_GET_ELEMENT(
										&shader_transparent_generic->generic.maps,
										0,
										struct shader_transparent_generic_map)->map.index);
								short frame_count = (short)bitmap_group->bitmaps.count;
								short function_index = frame_count == 8 ? 3 : 0;
								short counter_limit = shader_transparent_generic->generic.numeric_counter_limit;
								short counter_value = PIN(fast_ftol(floor(counter_limit*
									group->animation->values[function_index] + 0.5f)), 0, counter_limit);
								short digit_index;

								for (digit_index = 0;
									digit_index < group->shader_permutation_index;
									digit_index++)
									counter_value /= frame_count;

								bitmap_sequence_index = counter_value%frame_count;
							}

#ifdef HALO_DREAMCAST
							/* port: (phase N4 part 4) the item's set-up from its record:
							its states and binds below, and the pixel shader, that its native
							draw never reads are skipped (dc_native_transparent_record_take;
							a draw of static vertices, which the native draw takes first, not a
							numeric shader; with --fp-screen a numeric 2D map's too, its digit's
							map bound first: the native draw takes it from the device) */
#ifdef HALO_DC_FP_SCREEN_BUILT
							numeric_taken = DC_FP_SCREEN &&
								TEST_FLAG(shader_transparent_generic->generic.flags, _shader_transparent_flag_numeric_bit) &&
								group->animation && shader_transparent_generic->generic.maps.count > 0 &&
								shader_transparent_generic->generic.type == _shader_transparent_generic_type_2d_map;
							if (numeric_taken && group->vertex_buffer)
								rasterizer_set_texture(0, 0, 0, TAG_BLOCK_GET_ELEMENT(&shader_transparent_generic->generic.maps, 0,
									struct shader_transparent_generic_map)->map.index, bitmap_sequence_index);
#endif
							recorded = group->vertex_buffer &&
								(numeric_taken ||
								!TEST_FLAG(shader_transparent_generic->generic.flags, _shader_transparent_flag_numeric_bit)) &&
								dc_native_transparent_record_take(vertex_type, shader_permutation_index,
									group->shader_permutation_index,
									pass | TEST_FLAG(group->geometry_flags, _rasterizer_geometry_no_zbuffer_bit) << 1 |
									TEST_FLAG(group->geometry_flags, _rasterizer_geometry_first_person_bit) << 2 |
									(numeric_taken ? DC_FP_SCREEN_NUMERIC : 0));
#endif
							if (!recorded)
							{
								rasterizer_set_vertex_shader_permutation(
									TRANSPARENT_GEOMETRY_VERTEX_SHADER_GENERIC,
									vertex_type,
									shader_permutation_index);

								SetRenderStateSmart(
									D3DRS_CULLMODE,
									TEST_FLAG(shader_transparent_generic->generic.flags, _shader_transparent_flag_two_sided_bit) ?
										D3DCULL_NONE : D3DCULL_CCW);
								SetRenderStateSmart(
									D3DRS_COLORWRITEENABLE,
									D3DCOLORWRITEENABLE_RED|D3DCOLORWRITEENABLE_GREEN|D3DCOLORWRITEENABLE_BLUE);
								SetRenderStateSmart(D3DRS_ALPHABLENDENABLE, TRUE);
								SetRenderStateSmart(
									D3DRS_ALPHATESTENABLE,
									TEST_FLAG(shader_transparent_generic->generic.flags, _shader_transparent_flag_alpha_tested_bit));
								SetRenderStateSmart(D3DRS_ALPHAREF, 0x7F);
								rasterizer_set_framebuffer_blend_function(
									shader_transparent_generic->generic.framebuffer_blend_function);
							}

#ifdef DC_NATIVE_SKY_BUILT
							/* port: (phase N38) a sky group's maps' rows, as the sky's records make
							them again once a frame (dc_native_sky_map) */
							if (TEST_FLAG(group->geometry_flags, _rasterizer_geometry_sky_bit))
							{
								dc_native_sky_maps_begin();
								if (TEST_FLAG(shader_transparent_generic->generic.flags, _shader_transparent_flag_numeric_bit))
									dc_native_sky_map_unkept();
							}
#endif
							if (shader_transparent_generic->generic.maps.count > 0)
							{
								for (map_index = 0;
									map_index < NUMBER_OF_SHADER_TRANSPARENT_MAPS;
									map_index++)
								{
									if (!recorded && map_index < shader_transparent_generic->generic.maps.count)
									{
										struct shader_transparent_generic_map const *map =
											TAG_BLOCK_GET_ELEMENT(
												&shader_transparent_generic->generic.maps,
												map_index,
												struct shader_transparent_generic_map);
										/* port: a type the tables below have (a map's) */
										short type = VALID_INDEX(shader_transparent_generic->generic.type, NUMBER_OF_SHADER_TRANSPARENT_GENERIC_TYPES) ?
											shader_transparent_generic->generic.type :
											_shader_transparent_generic_type_2d_map;
										short map_type_bitmap_type[NUMBER_OF_SHADER_TRANSPARENT_MAPS] =
										{
											0, 2, 2, 2
										};
										unsigned long map_type_address_mode[NUMBER_OF_SHADER_TRANSPARENT_MAPS] =
										{
											D3DTADDRESS_WRAP,
											D3DTADDRESS_CLAMP,
											D3DTADDRESS_CLAMP,
											D3DTADDRESS_CLAMP
										};
										short bitmap_type = map_index ? 0 :
											map_type_bitmap_type[type];
										unsigned long address_u;
										unsigned long address_v;

										match_assert(
											"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_transparent_geometry.c",
											1030,
											!TEST_FLAG(shader_transparent_generic->shader.radiosity.flags,
												_shader_radiosity_FILTHY_transparent_lit_bit) ||
												shader_transparent_generic->generic.type==_shader_transparent_generic_type_2d_map);
										match_assert(
											"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_transparent_geometry.c",
											1031,
											type>=0 && type<NUMBER_OF_SHADER_TRANSPARENT_GENERIC_TYPES);

										rasterizer_set_texture(
											map_index,
											bitmap_type,
											0,
											map->map.index,
											bitmap_sequence_index);

										if (!bitmap_type &&
											TEST_FLAG(map->flags, _shader_transparent_map_flag_u_clamped_bit))
											address_u = D3DTADDRESS_CLAMP;
										else if (map_index)
											address_u = D3DTADDRESS_WRAP;
										else
											address_u = map_type_address_mode[type];

										if (!bitmap_type &&
											TEST_FLAG(map->flags, _shader_transparent_map_flag_v_clamped_bit))
											address_v = D3DTADDRESS_CLAMP;
										else if (map_index)
											address_v = D3DTADDRESS_WRAP;
										else
											address_v = map_type_address_mode[type];

										SetTextureStageStateSmart(map_index, D3DTSS_ADDRESSU, address_u);
										SetTextureStageStateSmart(map_index, D3DTSS_ADDRESSV, address_v);
										SetTextureStageStateSmart(
											map_index,
											D3DTSS_ADDRESSW,
											map_index ? D3DTADDRESS_WRAP : map_type_address_mode[type]);
										IDirect3DDevice8_SetTextureStageState(
											global_d3d_device,
											map_index,
											D3DTSS_MAGFILTER,
											D3DTEXF_LINEAR);
										SetTextureStageStateSmart(
											map_index,
											D3DTSS_MINFILTER,
											TEST_FLAG(map->flags, _shader_transparent_map_flag_unfiltered_bit) ?
												D3DTEXF_POINT : D3DTEXF_LINEAR);
										SetTextureStageStateSmart(
											map_index,
											D3DTSS_MIPFILTER,
											TEST_FLAG(map->flags, _shader_transparent_map_flag_unfiltered_bit) ?
												D3DTEXF_POINT : D3DTEXF_LINEAR);
									}

									if (map_index < shader_transparent_generic->generic.maps.count &&
										(map_index>0 || shader_transparent_generic->generic.type==_shader_transparent_generic_type_2d_map))
									{
										struct shader_transparent_generic_map const *map =
											TAG_BLOCK_GET_ELEMENT(
												&shader_transparent_generic->generic.maps,
												map_index,
												struct shader_transparent_generic_map);
										real_vector2d map_scale;

										map_scale.i = map->map_u_scale;
										map_scale.j = map->map_v_scale;

										if (!map_index &&
											TEST_FLAG(shader_transparent_generic->generic.flags,
												_shader_transparent_flag_scale_first_map_with_distance_bit))
										{
											map_scale.i = -(map_scale.i*group->z_sort);
											map_scale.j = -(map_scale.j*group->z_sort);
										}

										if (map_index>0 ||
											!TEST_FLAG(shader_transparent_generic->generic.flags,
												_shader_transparent_flag_first_map_is_in_screenspace_bit))
										{
											map_scale.i *= group->model_base_map_scale.i;
											map_scale.j *= group->model_base_map_scale.j;
										}

										shader_texture_animation_evaluate(
											&map->map_animation,
											group->animation,
											map_scale.i,
											map_scale.j,
											map->map_u_offset,
											map->map_v_offset,
											map->map_rotation,
											global_frame_parameters.game_time_sec,
											(real_vector4d *)vsh_constants__texanim[map_index*2],
											(real_vector4d *)vsh_constants__texanim[map_index*2+1]);
#ifdef DC_NATIVE_SKY_BUILT
										if (TEST_FLAG(group->geometry_flags, _rasterizer_geometry_sky_bit))
										{
											if (!map_index &&
												TEST_FLAG(shader_transparent_generic->generic.flags,
													_shader_transparent_flag_scale_first_map_with_distance_bit))
												dc_native_sky_map_unkept();
											else
												dc_native_sky_map(map_index, &map->map_animation, group->animation, map_scale.i,
													map_scale.j, map->map_u_offset, map->map_v_offset, map->map_rotation);
										}
#endif
									}
									else if (map_index < shader_transparent_generic->generic.maps.count &&
										TEST_FLAG(shader_transparent_generic->generic.flags,
											_shader_transparent_flag_first_map_is_in_screenspace_bit))
									{
										vsh_constants__texanim[map_index*2][0] =
											global_window_parameters.frustum.view_to_world.forward.i;
										vsh_constants__texanim[map_index*2][1] =
											global_window_parameters.frustum.view_to_world.forward.j;
										vsh_constants__texanim[map_index*2][2] =
											global_window_parameters.frustum.view_to_world.forward.k;
										vsh_constants__texanim[map_index*2+1][0] =
											global_window_parameters.frustum.view_to_world.left.i;
										vsh_constants__texanim[map_index*2+1][1] =
											global_window_parameters.frustum.view_to_world.left.j;
										vsh_constants__texanim[map_index*2+1][2] =
											global_window_parameters.frustum.view_to_world.left.k;
										vsh_constants__texanim[map_index*2][3] = 0.0f;
										vsh_constants__texanim[map_index*2+1][3] = 0.0f;
#ifdef DC_NATIVE_SKY_BUILT
										if (TEST_FLAG(group->geometry_flags, _rasterizer_geometry_sky_bit))
											dc_native_sky_map_unkept();
#endif
									}
									else
									{
										vsh_constants__texanim[map_index*2][0] = 1.0f;
										vsh_constants__texanim[map_index*2][1] = 0.0f;
										vsh_constants__texanim[map_index*2][2] = 0.0f;
										vsh_constants__texanim[map_index*2+1][0] = 0.0f;
										vsh_constants__texanim[map_index*2+1][1] = 1.0f;
										vsh_constants__texanim[map_index*2+1][2] = 0.0f;
										vsh_constants__texanim[map_index*2][3] = 0.0f;
										vsh_constants__texanim[map_index*2+1][3] = 0.0f;
									}
							}

							result = IDirect3DDevice8_SetVertexShaderConstant(
								global_d3d_device,
								VSH_CONSTANTS__TEXANIM_OFFSET,
								vsh_constants__texanim,
								VSH_CONSTANTS__TEXANIM_COUNT);
							if (success && result >= 0)
							{
								success = TRUE;
							}
							else
							{
								success = FALSE;
								rasterizer_error(
									result,
									"IDirect3DDevice8_SetVertexShaderConstant(global_d3d_device, VSH_CONSTANTS__TEXANIM_OFFSET, vsh_constants__texanim, VSH_CONSTANTS__TEXANIM_COUNT)");
							}
							}

							success = success && (recorded || shader_transparent_generic_create(
								group->shader,
								&pixel_shader));

							if (rasterizer_debug_options.draw_environment_fog)
							{
								/* port: no more stages than the combiners hold (a map's
								count), as shader_transparent_generic_create has */
								short stage_count = FLOOR(
									MIN(shader_transparent_generic->generic.stages.count, MAXIMUM_SHADER_TRANSPARENT_GENERIC_STAGES),
									1);

								if (TEST_FLAG(group->geometry_flags, _rasterizer_geometry_sky_bit) &&
									shader_transparent_generic->generic.framebuffer_blend_function ==
										_framebuffer_blend_function_alpha_blend)
								{
									struct render_fog const *fog = &global_window_parameters.fog;
									struct render_camera const *camera = &global_window_parameters.camera;
									real plane_distance = plane3d_distance_to_point(
										&fog->plane,
										&camera->position);
									real planar_fog_density = PIN(
										-(plane_distance/fog->planar_maximum_depth), 0.0f, 1.0f)*
										fog->planar_maximum_density;

									pixel_shader.constant_0[stage_count] = real_a_rgb_color_to_pixel32(
										planar_fog_density,
										&fog->planar_color);
									pixel_shader.rgb_inputs[stage_count] = 0x310C1101;
									pixel_shader.rgb_outputs[stage_count] = 0xC00;
								}
								else
								{
									real vsh_constants__texscale[3][4];
									short fade_source = shader_transparent_generic->generic.framebuffer_fade_source;
									unsigned long combiner_constant = 0;

									vsh_constants__texscale[0][0] = 0.0f;
									vsh_constants__texscale[0][1] = 0.0f;
									vsh_constants__texscale[0][2] = 0.0f;
									vsh_constants__texscale[0][3] = 0.0f;
									vsh_constants__texscale[1][0] = 0.0f;
									vsh_constants__texscale[1][1] = 0.0f;
									vsh_constants__texscale[1][2] = 0.0f;
									vsh_constants__texscale[1][3] = 0.0f;
									vsh_constants__texscale[2][0] = 0.0f;
									vsh_constants__texscale[2][1] = 0.0f;
									vsh_constants__texscale[2][2] = 1.0f;
									vsh_constants__texscale[2][3] = 0.0f;

									if (group->effect_type ==
										_render_model_effect_type_active_camouflage)
										vsh_constants__texscale[2][2] *=
											PIN(1.0f-group->effect_intensity, 0.0f, 1.0f);

									/* port: and a source the animation has (a map's) */
									if (fade_source > 0 &&
										fade_source < NUMBER_OF_SHADER_ANIMATION_SOURCES &&
										group->animation &&
										group->animation->values)
										vsh_constants__texscale[2][2] *=
											group->animation->values[fade_source-1];

									result = IDirect3DDevice8_SetVertexShaderConstant(
										global_d3d_device,
										VSH_CONSTANTS__TEXSCALE_OFFSET,
										vsh_constants__texscale,
										VSH_CONSTANTS__TEXSCALE_COUNT);
									if (success && result >= 0)
									{
										success = TRUE;
									}
									else
									{
										success = FALSE;
										rasterizer_error(
											result,
											"IDirect3DDevice8_SetVertexShaderConstant(global_d3d_device, VSH_CONSTANTS__TEXSCALE_OFFSET, vsh_constants__texscale, VSH_CONSTANTS__TEXSCALE_COUNT)");
									}

									switch (shader_transparent_generic->generic.framebuffer_fade_mode)
									{
										case _framebuffer_fade_mode_none:
											combiner_constant = 0x14;
											break;

										case _framebuffer_fade_mode_fade_when_perpendicular:
											combiner_constant = 0x15;
											break;

										case _framebuffer_fade_mode_fade_when_parallel:
											combiner_constant = 0x05;
											break;

										default:
											match_vassert(
												"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_transparent_geometry.c",
												1185,
												FALSE,
												"### ERROR unsupported framebuffer fade mode");
											break;
									}

									switch (shader_transparent_generic->generic.framebuffer_blend_function)
									{
										case _framebuffer_blend_function_alpha_blend:
											pixel_shader.alpha_inputs[stage_count] =
												(combiner_constant|0x1C00)<<16;
											pixel_shader.alpha_outputs[stage_count] = 0xC00;
											break;

										case _framebuffer_blend_function_multiply:
										case _framebuffer_blend_function_component_min:
											pixel_shader.rgb_inputs[stage_count] =
												((combiner_constant^0x20)|(combiner_constant<<16))|0x0C002000;
											pixel_shader.rgb_outputs[stage_count] = 0xC00;
											break;

										case _framebuffer_blend_function_double_multiply:
											pixel_shader.rgb_inputs[stage_count] =
												((combiner_constant^0x20)|(combiner_constant<<16))|0x0C00A000;
											pixel_shader.rgb_outputs[stage_count] = 0xC00;
											break;

										case _framebuffer_blend_function_add:
										case _framebuffer_blend_function_subtract:
										case _framebuffer_blend_function_component_max:
											pixel_shader.rgb_inputs[stage_count] =
												(combiner_constant|0x0C00)<<16;
											pixel_shader.rgb_outputs[stage_count] = 0xC00;
											break;

										case _framebuffer_blend_function_alpha_multiply_add:
											pixel_shader.alpha_inputs[stage_count] =
												(combiner_constant|0x1C00)<<16;
											pixel_shader.alpha_outputs[stage_count] = 0xC00;
											pixel_shader.rgb_inputs[stage_count] =
												(combiner_constant|0x0C00)<<16;
											pixel_shader.rgb_outputs[stage_count] = 0xC00;
											break;

										default:
											match_vassert(
												"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_transparent_geometry.c",
												1216,
												FALSE,
												"### ERROR unsupported framebuffer blend function");
											break;
									}
								}
							}

							/* port: no more stages than the combiners hold (a map's
							count) */
							for (stage_index = 0;
								!recorded &&
								stage_index < shader_transparent_generic->generic.stages.count &&
									stage_index < MAXIMUM_SHADER_TRANSPARENT_GENERIC_STAGES;
								stage_index++)
							{
								struct shader_transparent_generic_stage const *stage =
									TAG_BLOCK_GET_ELEMENT(
										&shader_transparent_generic->generic.stages,
										stage_index,
										struct shader_transparent_generic_stage);
								real_argb_color constant_color0;
								real_argb_color color_delta;
								real function_value;
								long component_index;

								match_assert(
									"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_transparent_geometry.c",
									1235,
									stage->constant_color0_animation_period!=0.0f);

								if (group->animation &&
									TEST_FLAG(stage->flags,
										_shader_transparent_generic_stage_flag_a_out_controls_color0_animation_bit))
									function_value = group->animation->values[0];
								else
									function_value = periodic_function_evaluate(
										stage->constant_color0_animation_function,
										global_frame_parameters.game_time_sec/
											stage->constant_color0_animation_period);

								for (component_index = 0;
									component_index < NUMBEROF(color_delta.n);
									component_index++)
									color_delta.n[component_index] = stage->constant_color1.n[component_index]-stage->constant_color0.n[component_index];
								for (component_index = 0;
									component_index < NUMBEROF(constant_color0.n);
									component_index++)
									constant_color0.n[component_index] = function_value*color_delta.n[component_index] + stage->constant_color0.n[component_index];

								match_assert(
									"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_transparent_geometry.c",
									1256,
									constant_color0.red >=0.0f && constant_color0.red <=1.0f);
								match_assert(
									"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_transparent_geometry.c",
									1257,
									constant_color0.green>=0.0f && constant_color0.green<=1.0f);
								match_assert(
									"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_transparent_geometry.c",
									1258,
									constant_color0.blue >=0.0f && constant_color0.blue <=1.0f);

								if (stage->constant_color0_animation_source > 0 &&
									stage->constant_color0_animation_source <
										NUMBER_OF_SHADER_ANIMATION_SOURCES &&
									group->animation &&
									group->animation->colors)
								{
									real_rgb_color const *external_color =
										&group->animation->colors[
											stage->constant_color0_animation_source-1];

									match_assert(
										"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_transparent_geometry.c",
										1269,
										external_color->red >=0.0f && external_color->red <=1.0f);
									match_assert(
										"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_transparent_geometry.c",
										1270,
										external_color->green>=0.0f && external_color->green<=1.0f);
									match_assert(
										"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_transparent_geometry.c",
										1271,
										external_color->blue >=0.0f && external_color->blue <=1.0f);

									for (component_index = 0;
										component_index < NUMBEROF(external_color->n);
										component_index++)
										constant_color0.rgb.n[component_index] *= external_color->n[component_index];
								}

								pixel_shader.constant_0[stage_index] =
									real_argb_color_to_pixel32(&constant_color0);
							}
							break;
						}

						case _shader_type_transparent_chicago:
						{
							struct shader_transparent_chicago_definition const *shader_transparent_chicago =
								(struct shader_transparent_chicago_definition *)
									shader_get_and_verify_type(
										group->shader,
										_shader_type_transparent_chicago);
							short bitmap_sequence_index = group->shader_permutation_index;
							real vsh_constants__texanim[8][4];
							short layer_index;
							short map_index;
							long result;

							/* port: the next layer each time: January never advanced
							layer_index, so the loop never ended on a chicago shader with
							a layer (retail's have none) */
							for (layer_index = 0;
								layer_index < shader_transparent_chicago->chicago.extra_layers.count;
								layer_index++)
							{
								struct transparent_geometry_group layer_group;
								long layer_shader_index = TAG_BLOCK_GET_ELEMENT(
									&shader_transparent_chicago->chicago.extra_layers,
									layer_index,
									struct tag_reference)->index;

								/* port: a layer of no shader (one a map's tags had
								wrong) is not drawn */
								if (layer_shader_index == NONE)
									continue;
								csmemcpy(&layer_group, group, sizeof(layer_group));
								layer_group.sorted_index = NONE;
								layer_group.shader = shader_definition_get(layer_shader_index);
								transparent_geometry_layer_draw(&layer_group, dirty);
							}
#ifdef DC_MODEL_TRANSPARENT_SHORT_BUILT
							/* port: (phase MG, --model-transparent-layers) a model group's shader of extra layers: its
							own draw's keep, or its draw from it, after its layers' draws */
							if (pass == 0 && shader_transparent_chicago->chicago.extra_layers.count &&
								(model_keep = model_transparent_keep(group, dirty, vertex_type)) < 0)
							{
								model_keep = 0;
								continue;
							}
#endif

							/* port: (phase N67's TF) the digit found before the record's take,
							which keys a numeric shader's by it */
							if (TEST_FLAG(shader_transparent_chicago->chicago.flags, _shader_transparent_flag_numeric_bit) &&
								group->animation &&
								shader_transparent_chicago->chicago.maps.count > 0)
							{
								struct shader_transparent_chicago_map const *map =
									TAG_BLOCK_GET_ELEMENT(
										&shader_transparent_chicago->chicago.maps,
										0,
										struct shader_transparent_chicago_map);
								struct bitmap_group const *bitmap_group =
									bitmap_group_get(map->map.index);
								short frame_count = (short)bitmap_group->bitmaps.count;

								if (TEST_FLAG(shader_transparent_chicago->chicago.extra_flags,
									_shader_transparent_chicago_extra_flag_numeric_countdown_timer_bit))
								{
									bitmap_sequence_index = numeric_countdown_timer_get(
										group->shader_permutation_index);
								}
								else
								{
									short function_index = frame_count == 8 ? 3 : 0;
									short counter_limit = shader_transparent_chicago->chicago.numeric_counter_limit;
									short counter_value = PIN(fast_ftol(floor(counter_limit*
										group->animation->values[function_index] + 0.5f)), 0, counter_limit);
									short digit_index;

									for (digit_index = 0;
										digit_index < group->shader_permutation_index;
										digit_index++)
										counter_value /= frame_count;

									bitmap_sequence_index = counter_value%frame_count;
								}
#ifdef HALO_DC_FP_SCREENS_OPAQUE_CHECK
								/* port: (phase FPS's check: the frame bound, against the opaque path's) */
								if (TEST_FLAG(group->geometry_flags, _rasterizer_geometry_first_person_bit))
									dc_native_fp_screens_check_group(group->animation ? group->animation->values : NULL,
										group->shader, group->shader_permutation_index, bitmap_sequence_index);
#endif
							}

#ifdef HALO_DREAMCAST
							/* port: (phase N4 part 4) the item's set-up from its record:
							its states and binds below, and the pixel shader, that its native
							draw never reads are skipped (dc_native_transparent_record_take;
							a draw of static vertices, which the native draw takes first, not a
							numeric shader; with --fp-screen a numeric 2D map's too, its digit's
							map bound first: the native draw takes it from the device) */
#ifdef HALO_DC_FP_SCREEN_BUILT
							numeric_taken = DC_FP_SCREEN &&
								TEST_FLAG(shader_transparent_chicago->chicago.flags, _shader_transparent_flag_numeric_bit) &&
								group->animation && shader_transparent_chicago->chicago.maps.count > 0 &&
								shader_transparent_chicago->chicago.type == _shader_transparent_chicago_type_2d_map;
							if (numeric_taken && group->vertex_buffer)
								rasterizer_set_texture(0, 0, 0, TAG_BLOCK_GET_ELEMENT(&shader_transparent_chicago->chicago.maps, 0,
									struct shader_transparent_chicago_map)->map.index, bitmap_sequence_index);
#endif
							recorded = group->vertex_buffer &&
								(numeric_taken ||
								!TEST_FLAG(shader_transparent_chicago->chicago.flags, _shader_transparent_flag_numeric_bit)) &&
								dc_native_transparent_record_take(vertex_type, shader_permutation_index,
									group->shader_permutation_index,
									pass | TEST_FLAG(group->geometry_flags, _rasterizer_geometry_no_zbuffer_bit) << 1 |
									TEST_FLAG(group->geometry_flags, _rasterizer_geometry_first_person_bit) << 2 |
									(numeric_taken ? DC_FP_SCREEN_NUMERIC : 0));
#endif
							if (!recorded)
							{
								rasterizer_set_vertex_shader_permutation(
									TRANSPARENT_GEOMETRY_VERTEX_SHADER_GENERIC,
									vertex_type,
									shader_permutation_index);

								SetRenderStateSmart(
									D3DRS_CULLMODE,
									TEST_FLAG(shader_transparent_chicago->chicago.flags, _shader_transparent_flag_two_sided_bit) ?
										D3DCULL_NONE : D3DCULL_CCW);
								SetRenderStateSmart(
									D3DRS_COLORWRITEENABLE,
									D3DCOLORWRITEENABLE_RED|D3DCOLORWRITEENABLE_GREEN|D3DCOLORWRITEENABLE_BLUE);
								SetRenderStateSmart(D3DRS_ALPHABLENDENABLE, TRUE);
								SetRenderStateSmart(
									D3DRS_ALPHATESTENABLE,
									TEST_FLAG(shader_transparent_chicago->chicago.flags, _shader_transparent_flag_alpha_tested_bit));
								SetRenderStateSmart(D3DRS_ALPHAREF, 0x7F);
								rasterizer_set_framebuffer_blend_function(
									shader_transparent_chicago->chicago.framebuffer_blend_function);
							}

#ifdef DC_NATIVE_SKY_BUILT
							/* port: (phase N38) a sky group's maps' rows, as the sky's records make
							them again once a frame (dc_native_sky_map) */
							if (TEST_FLAG(group->geometry_flags, _rasterizer_geometry_sky_bit))
							{
								dc_native_sky_maps_begin();
								if (TEST_FLAG(shader_transparent_chicago->chicago.flags, _shader_transparent_flag_numeric_bit))
									dc_native_sky_map_unkept();
							}
#endif
							for (map_index = 0;
								map_index < NUMBER_OF_SHADER_TRANSPARENT_MAPS;
								map_index++)
							{
								if (!recorded && map_index < shader_transparent_chicago->chicago.maps.count)
								{
									struct shader_transparent_chicago_map const *map =
										TAG_BLOCK_GET_ELEMENT(
											&shader_transparent_chicago->chicago.maps,
											map_index,
											struct shader_transparent_chicago_map);
									/* port: a type the tables below have (a map's) */
									short type = VALID_INDEX(shader_transparent_chicago->chicago.type, NUMBER_OF_SHADER_TRANSPARENT_CHICAGO_TYPES) ?
										shader_transparent_chicago->chicago.type :
										_shader_transparent_chicago_type_2d_map;
									short map_type_bitmap_type[NUMBER_OF_SHADER_TRANSPARENT_MAPS] =
									{
										0, 2, 2, 2
									};
									unsigned long map_type_address_mode[NUMBER_OF_SHADER_TRANSPARENT_MAPS] =
									{
										D3DTADDRESS_WRAP,
										D3DTADDRESS_CLAMP,
										D3DTADDRESS_CLAMP,
										D3DTADDRESS_CLAMP
									};
									short bitmap_type = map_index ? 0 :
										map_type_bitmap_type[type];
									unsigned long address_u;
									unsigned long address_v;

									match_assert(
										"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_transparent_geometry.c",
										1383,
										!TEST_FLAG(shader_transparent_chicago->shader.radiosity.flags,
											_shader_radiosity_FILTHY_transparent_lit_bit) ||
											shader_transparent_chicago->chicago.type==_shader_transparent_chicago_type_2d_map);
									match_assert(
										"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_transparent_geometry.c",
										1384,
										type>=0 && type<NUMBER_OF_SHADER_TRANSPARENT_CHICAGO_TYPES);

									rasterizer_set_texture(
										map_index,
										bitmap_type,
										0,
										map->map.index,
										bitmap_sequence_index);

									if (!bitmap_type &&
										TEST_FLAG(map->flags,
											_shader_transparent_chicago_map_flag_u_clamped_bit))
										address_u = D3DTADDRESS_CLAMP;
									else if (map_index)
										address_u = D3DTADDRESS_WRAP;
									else
										address_u = map_type_address_mode[type];

									if (!bitmap_type &&
										TEST_FLAG(map->flags,
											_shader_transparent_chicago_map_flag_v_clamped_bit))
										address_v = D3DTADDRESS_CLAMP;
									else if (map_index)
										address_v = D3DTADDRESS_WRAP;
									else
										address_v = map_type_address_mode[type];

									IDirect3DDevice8_SetTextureStageState(
										global_d3d_device,
										map_index,
										D3DTSS_ADDRESSU,
										address_u);
									IDirect3DDevice8_SetTextureStageState(
										global_d3d_device,
										map_index,
										D3DTSS_ADDRESSV,
										address_v);
									IDirect3DDevice8_SetTextureStageState(
										global_d3d_device,
										map_index,
										D3DTSS_ADDRESSW,
										map_index ? D3DTADDRESS_WRAP : map_type_address_mode[type]);
									IDirect3DDevice8_SetTextureStageState(
										global_d3d_device,
										map_index,
										D3DTSS_MAGFILTER,
										D3DTEXF_LINEAR);
									IDirect3DDevice8_SetTextureStageState(
										global_d3d_device,
										map_index,
										D3DTSS_MINFILTER,
										TEST_FLAG(map->flags, _shader_transparent_map_flag_unfiltered_bit) ?
											D3DTEXF_POINT : D3DTEXF_LINEAR);
									IDirect3DDevice8_SetTextureStageState(
										global_d3d_device,
										map_index,
										D3DTSS_MIPFILTER,
										TEST_FLAG(map->flags, _shader_transparent_map_flag_unfiltered_bit) ?
											D3DTEXF_POINT : D3DTEXF_LINEAR);
								}

								if (map_index < shader_transparent_chicago->chicago.maps.count &&
									(map_index>0 || shader_transparent_chicago->chicago.type==_shader_transparent_chicago_type_2d_map))
								{
									struct shader_transparent_chicago_map const *map =
										TAG_BLOCK_GET_ELEMENT(
											&shader_transparent_chicago->chicago.maps,
											map_index,
											struct shader_transparent_chicago_map);
									real_vector2d map_scale;

									map_scale.i = map->map_u_scale;
									map_scale.j = map->map_v_scale;

									if (!map_index &&
										TEST_FLAG(shader_transparent_chicago->chicago.flags,
											_shader_transparent_flag_scale_first_map_with_distance_bit))
									{
										map_scale.i = -(map_scale.i*group->z_sort);
										map_scale.j = -(map_scale.j*group->z_sort);
									}

									if (map_index>0 ||
										!TEST_FLAG(shader_transparent_chicago->chicago.flags,
											_shader_transparent_flag_first_map_is_in_screenspace_bit))
									{
										map_scale.i *= group->model_base_map_scale.i;
										map_scale.j *= group->model_base_map_scale.j;
									}

									shader_texture_animation_evaluate(
										&map->map_animation,
										group->animation,
										map_scale.i,
										map_scale.j,
										map->map_u_offset,
										map->map_v_offset,
										map->map_rotation,
										global_frame_parameters.game_time_sec,
										(real_vector4d *)vsh_constants__texanim[map_index*2],
										(real_vector4d *)vsh_constants__texanim[map_index*2+1]);
#ifdef DC_NATIVE_SKY_BUILT
									if (TEST_FLAG(group->geometry_flags, _rasterizer_geometry_sky_bit))
									{
										if (!map_index &&
											TEST_FLAG(shader_transparent_chicago->chicago.flags,
												_shader_transparent_flag_scale_first_map_with_distance_bit))
											dc_native_sky_map_unkept();
										else
											dc_native_sky_map(map_index, &map->map_animation, group->animation, map_scale.i,
												map_scale.j, map->map_u_offset, map->map_v_offset, map->map_rotation);
									}
#endif
								}
								else if (map_index < shader_transparent_chicago->chicago.maps.count &&
									TEST_FLAG(shader_transparent_chicago->chicago.flags,
										_shader_transparent_flag_first_map_is_in_screenspace_bit))
								{
									vsh_constants__texanim[map_index*2][0] =
										global_window_parameters.frustum.view_to_world.forward.i;
									vsh_constants__texanim[map_index*2][1] =
										global_window_parameters.frustum.view_to_world.forward.j;
									vsh_constants__texanim[map_index*2][2] =
										global_window_parameters.frustum.view_to_world.forward.k;
									vsh_constants__texanim[map_index*2+1][0] =
										global_window_parameters.frustum.view_to_world.left.i;
									vsh_constants__texanim[map_index*2+1][1] =
										global_window_parameters.frustum.view_to_world.left.j;
									vsh_constants__texanim[map_index*2+1][2] =
										global_window_parameters.frustum.view_to_world.left.k;
									vsh_constants__texanim[map_index*2][3] = 0.0f;
									vsh_constants__texanim[map_index*2+1][3] = 0.0f;
#ifdef DC_NATIVE_SKY_BUILT
									if (TEST_FLAG(group->geometry_flags, _rasterizer_geometry_sky_bit))
										dc_native_sky_map_unkept();
#endif
								}
								else
								{
									vsh_constants__texanim[map_index*2][0] = 1.0f;
									vsh_constants__texanim[map_index*2][1] = 0.0f;
									vsh_constants__texanim[map_index*2][2] = 0.0f;
									vsh_constants__texanim[map_index*2+1][0] = 0.0f;
									vsh_constants__texanim[map_index*2+1][1] = 1.0f;
									vsh_constants__texanim[map_index*2+1][2] = 0.0f;
									vsh_constants__texanim[map_index*2][3] = 0.0f;
									vsh_constants__texanim[map_index*2+1][3] = 0.0f;
								}
							}

							result = IDirect3DDevice8_SetVertexShaderConstant(
								global_d3d_device,
								VSH_CONSTANTS__TEXANIM_OFFSET,
								vsh_constants__texanim,
								VSH_CONSTANTS__TEXANIM_COUNT);
							if (success && result >= 0)
							{
								success = TRUE;
							}
							else
							{
								success = FALSE;
								rasterizer_error(
									result,
									"IDirect3DDevice8_SetVertexShaderConstant(global_d3d_device, VSH_CONSTANTS__TEXANIM_OFFSET, vsh_constants__texanim, VSH_CONSTANTS__TEXANIM_COUNT)");
							}

							success = success && (recorded || shader_transparent_chicago_create(
								group->shader,
								&pixel_shader));

							if (rasterizer_debug_options.draw_environment_fog)
							{
								/* port: no more maps than the texture stages hold (a map's
								count), as shader_transparent_chicago_create has */
								short stage_count = (short)PIN(
									shader_transparent_chicago->chicago.maps.count,
									0,
									NUMBER_OF_SHADER_TRANSPARENT_MAPS);

								if (TEST_FLAG(group->geometry_flags, _rasterizer_geometry_sky_bit) &&
									shader_transparent_chicago->chicago.framebuffer_blend_function ==
										_framebuffer_blend_function_alpha_blend)
								{
									struct render_fog const *fog = &global_window_parameters.fog;
									struct render_camera const *camera = &global_window_parameters.camera;
									real plane_distance = plane3d_distance_to_point(
										&fog->plane,
										&camera->position);
									real planar_fog_density = PIN(
										-(plane_distance/fog->planar_maximum_depth), 0.0f, 1.0f)*
										fog->planar_maximum_density;

									pixel_shader.constant_0[stage_count] = real_a_rgb_color_to_pixel32(
										planar_fog_density,
										&fog->planar_color);
									pixel_shader.rgb_inputs[stage_count] = 0x310C1101;
									pixel_shader.rgb_outputs[stage_count] = 0xC00;
								}
								else
								{
									real vsh_constants__texscale[3][4];
									short fade_source = shader_transparent_chicago->chicago.framebuffer_fade_source;
									unsigned long combiner_constant = 0;

									vsh_constants__texscale[0][0] = 0.0f;
									vsh_constants__texscale[0][1] = 0.0f;
									vsh_constants__texscale[0][2] = 0.0f;
									vsh_constants__texscale[0][3] = 0.0f;
									vsh_constants__texscale[1][0] = 0.0f;
									vsh_constants__texscale[1][1] = 0.0f;
									vsh_constants__texscale[1][2] = 0.0f;
									vsh_constants__texscale[1][3] = 0.0f;
									vsh_constants__texscale[2][0] = 0.0f;
									vsh_constants__texscale[2][1] = 0.0f;
									vsh_constants__texscale[2][2] = 1.0f;
									vsh_constants__texscale[2][3] = 0.0f;

									if (group->effect_type ==
											_render_model_effect_type_active_camouflage &&
										!TEST_FLAG(shader_transparent_chicago->chicago.extra_flags,
											_shader_transparent_chicago_extra_flag_dont_fade_active_camouflage_bit))
										vsh_constants__texscale[2][2] *=
											PIN(1.0f-group->effect_intensity, 0.0f, 1.0f);

									/* port: and a source the animation has (a map's) */
									if (fade_source > 0 &&
										fade_source < NUMBER_OF_SHADER_ANIMATION_SOURCES &&
										group->animation &&
										group->animation->values)
										vsh_constants__texscale[2][2] *=
											group->animation->values[fade_source-1];

									result = IDirect3DDevice8_SetVertexShaderConstant(
										global_d3d_device,
										VSH_CONSTANTS__TEXSCALE_OFFSET,
										vsh_constants__texscale,
										VSH_CONSTANTS__TEXSCALE_COUNT);
									if (success && result >= 0)
									{
										success = TRUE;
									}
									else
									{
										success = FALSE;
										rasterizer_error(
											result,
											"IDirect3DDevice8_SetVertexShaderConstant(global_d3d_device, VSH_CONSTANTS__TEXSCALE_OFFSET, vsh_constants__texscale, VSH_CONSTANTS__TEXSCALE_COUNT)");
									}

									switch (shader_transparent_chicago->chicago.framebuffer_fade_mode)
									{
										case _framebuffer_fade_mode_none:
											combiner_constant = 0x14;
											break;

										case _framebuffer_fade_mode_fade_when_perpendicular:
											combiner_constant = 0x15;
											break;

										case _framebuffer_fade_mode_fade_when_parallel:
											combiner_constant = 0x05;
											break;

										default:
											match_vassert(
												"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_transparent_geometry.c",
												1539,
												FALSE,
												"### ERROR unsupported framebuffer fade mode");
											break;
									}

									switch (shader_transparent_chicago->chicago.framebuffer_blend_function)
									{
										case _framebuffer_blend_function_alpha_blend:
											pixel_shader.alpha_inputs[stage_count] =
												(combiner_constant|0x1C00)<<16;
											pixel_shader.alpha_outputs[stage_count] = 0xC00;
											break;

										case _framebuffer_blend_function_multiply:
										case _framebuffer_blend_function_component_min:
											pixel_shader.rgb_inputs[stage_count] =
												((combiner_constant^0x20)|(combiner_constant<<16))|0x0C002000;
											pixel_shader.rgb_outputs[stage_count] = 0xC00;
											break;

										case _framebuffer_blend_function_double_multiply:
											pixel_shader.rgb_inputs[stage_count] =
												((combiner_constant^0x20)|(combiner_constant<<16))|0x0C00A000;
											pixel_shader.rgb_outputs[stage_count] = 0xC00;
											break;

										case _framebuffer_blend_function_add:
										case _framebuffer_blend_function_subtract:
										case _framebuffer_blend_function_component_max:
											pixel_shader.rgb_inputs[stage_count] =
												(combiner_constant|0x0C00)<<16;
											pixel_shader.rgb_outputs[stage_count] = 0xC00;
											break;

										case _framebuffer_blend_function_alpha_multiply_add:
											pixel_shader.alpha_inputs[stage_count] =
												(combiner_constant|0x1C00)<<16;
											pixel_shader.alpha_outputs[stage_count] = 0xC00;
											pixel_shader.rgb_inputs[stage_count] =
												(combiner_constant|0x0C00)<<16;
											pixel_shader.rgb_outputs[stage_count] = 0xC00;
											break;

										default:
											match_vassert(
												"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_transparent_geometry.c",
												1570,
												FALSE,
												"### ERROR unsupported framebuffer blend function");
											break;
									}
								}
							}
							break;
						}

						case _shader_type_transparent_water:
							rasterizer_water_draw(group);
							continue;

						case _shader_type_transparent_glass:
						{
							struct shader_transparent_glass_definition const *glass =
								(struct shader_transparent_glass_definition *)
									shader_get_and_verify_type(
										group->shader,
										_shader_type_transparent_glass);
							short reflection_type = glass->reflection_type;
							long result;
#ifdef DC_GLASS_SHORT_BUILT
							/* port: (phase GL, build.py --glass-short; an internal note
							path.md) a structure pane (the structure's vertices, a dynamic list, no effect, no
							mirror, the screen, its maps at their scale; its lighting set by the body above, which
							the native glass draw does not read) whose shader's first pane of the frame
							kept its three sub-draws' set-up: one draw call, the native draw making the three
							from it (dc_native_glass_begin); or the first, its three kept as they are drawn */
							int glass_short = 0;

#ifdef HALO_DC_GLASS_SHORT_COUNT
							if (group->triangle_buffer && !glass_pane_eligible(group, dirty))
								dc_native_glass_refused(20);
#endif
							if (glass_pane_eligible(group, dirty))
							{
								dc_native_glass_key(glass_pane_key(group));
								/* (port: phase TG, as glass_short_group) */
								dc_native_glass_carry(!group->triangle_buffer);
								glass_short = dc_native_glass_begin(group->shader, group->shader_permutation_index,
									group->lightmap, group->geometry_flags, vertex_type);
							}
							if (glass_short == 2)
							{
								rasterizer_transparent_geometry_group_draw__internal(group, FALSE);
								/* (the check build: the pane the whole way too, compared at its end) */
								glass_short = dc_native_glass_end();
								if (!glass_short)
									continue;
							}
#endif
#ifdef DC_TRANSPARENT_SHORT_BUILT
							/* port: (phase N74's v2b, build.py --transparent-short) the glass's
							reflection and diffuse draws (its tint's not yet) from a record of its
							own (dc_native_transparent_record_take, variant (k + 1) << 5), but a
							mirror's (the frame's own texture) and an effect's (the camouflage's
							intensity in its pixel shader) */
							boolean glass_recorded = FALSE;
/* (a sub-draw that takes no record drops the one the sub-draw before took:
its draw would read it) */
#define GLASS_RECORD_TAKE(k, ok) ((DC_TRANSPARENT_SHORT && (ok) && group->vertex_buffer && group->effect_type == 0 && \
	reflection_type != _shader_transparent_glass_reflection_type_dynamic_mirror) ? \
	dc_native_transparent_record_take(vertex_type, shader_permutation_index, group->shader_permutation_index, \
		pass | TEST_FLAG(group->geometry_flags, _rasterizer_geometry_no_zbuffer_bit) << 1 | \
		TEST_FLAG(group->geometry_flags, _rasterizer_geometry_first_person_bit) << 2 | ((k) + 1) << 5) : \
	(DC_TRANSPARENT_SHORT ? (dc_native_transparent_record_drop(), FALSE) : FALSE))
#endif

							if (reflection_type ==
								_shader_transparent_glass_reflection_type_dynamic_mirror)
							{
								if (!global_window_parameters.has_mirror ||
									global_window_parameters.rasterizer_target != 0)
									continue;
							}
							else if (reflection_type ==
									_shader_transparent_glass_reflection_type_bumped_cube_map &&
								(TEST_FLAG(glass->flags,
										_shader_transparent_glass_flag_bump_map_is_specular_mask_bit) ||
									glass->reflection_bump_map.index == NONE))
							{
								reflection_type =
									_shader_transparent_glass_reflection_type_flat_cube_map;
							}

#ifdef DC_FP_GLASS_BUILT
							/* port: (a, --fp-glass-one-pass, above) */
							boolean fp_glass_one_pass = DC_FP_GLASS_ONE_PASS &&
								TEST_FLAG(group->geometry_flags, _rasterizer_geometry_first_person_bit) &&
								(glass->reflection_view_perpendicular_color.alpha > 0.0f ||
									glass->reflection_view_parallel_color.alpha > 0.0f) &&
								glass->reflection_map.index != NONE &&
								reflection_type != _shader_transparent_glass_reflection_type_dynamic_mirror;
#endif
							if (FP_GLASS_SUB(0) && (glass->tint_map.index != NONE ||
								glass->tint_color.red != 0.0f ||
								glass->tint_color.green != 0.0f ||
								glass->tint_color.blue != 0.0f))
							{
								real vsh_constants__texscale[3][4];
#ifdef DC_TRANSPARENT_SHORT_BUILT
								/* port: (N74's v2b) the sub-draw's record taken: its maps' binds,
								states, program and pixel shader, which its native draw does not
								read, skipped; its constants set and the draw made */
								/* (not the tint's: its record changed Carousel's structure glass,
								2,570 pixels by up to 52, with the reflection's and the diffuse's
								exact; not yet found why: the task's Deferred list) */
								glass_recorded = GLASS_RECORD_TAKE(0, FALSE);
								if (!glass_recorded)
#endif
								{

								rasterizer_set_texture(
									0,
									0,
									1,
									glass->tint_map.index,
									group->shader_permutation_index);
								SetTextureStageStateSmart(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
								SetTextureStageStateSmart(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
								SetTextureStageStateSmart(0, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
								SetTextureStageStateSmart(0, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
								SetTextureStageStateSmart(0, D3DTSS_MIPFILTER, D3DTEXF_LINEAR);
								SetRenderStateSmart(
									D3DRS_CULLMODE,
									TEST_FLAG(glass->flags,
										_shader_transparent_glass_flag_two_sided_bit) ?
										D3DCULL_NONE : D3DCULL_CCW);
								SetRenderStateSmart(
									D3DRS_COLORWRITEENABLE,
									D3DCOLORWRITEENABLE_RED|D3DCOLORWRITEENABLE_GREEN|D3DCOLORWRITEENABLE_BLUE);
								SetRenderStateSmart(D3DRS_ALPHABLENDENABLE, TRUE);
								SetRenderStateSmart(D3DRS_SRCBLEND, D3DBLEND_ZERO);
								SetRenderStateSmart(D3DRS_DESTBLEND, D3DBLEND_SRCCOLOR);
								SetRenderStateSmart(D3DRS_BLENDOP, D3DBLENDOP_ADD);
								SetRenderStateSmart(D3DRS_ALPHATESTENABLE, TRUE);
								SetRenderStateSmart(D3DRS_ALPHAREF, 0);
								rasterizer_set_vertex_shader_permutation(
									TRANSPARENT_GEOMETRY_VERTEX_SHADER_GLASS_TINT,
									vertex_type,
									shader_permutation_index);

								}
								vsh_constants__texscale[0][0] =
									group->model_base_map_scale.i*glass->tint_map_scale;
								vsh_constants__texscale[0][1] =
									group->model_base_map_scale.j*glass->tint_map_scale;
								vsh_constants__texscale[0][2] = 1.0f;
								vsh_constants__texscale[0][3] = 1.0f;
								vsh_constants__texscale[1][0] = 0.0f;
								vsh_constants__texscale[1][1] = 0.0f;
								vsh_constants__texscale[1][2] = 0.0f;
								vsh_constants__texscale[1][3] = 0.0f;
								vsh_constants__texscale[2][0] = 0.0f;
								vsh_constants__texscale[2][1] = 0.0f;
								vsh_constants__texscale[2][2] = 0.0f;
								vsh_constants__texscale[2][3] = 0.0f;

								result = IDirect3DDevice8_SetVertexShaderConstant(
									global_d3d_device,
									VSH_CONSTANTS__TEXSCALE_OFFSET,
									vsh_constants__texscale,
									VSH_CONSTANTS__TEXSCALE_COUNT);
								if (success && result >= 0)
								{
									success = TRUE;
								}
								else
								{
									success = FALSE;
									rasterizer_error(
										result,
										"IDirect3DDevice8_SetVertexShaderConstant(global_d3d_device, VSH_CONSTANTS__TEXSCALE_OFFSET, vsh_constants__texscale, VSH_CONSTANTS__TEXSCALE_COUNT)");
								}

								csmemset(&pixel_shader, 0, sizeof(pixel_shader));
								pixel_shader.texture_modes = 1;
								pixel_shader.combiner_count = 1;
								pixel_shader.constant_0[0] =
									real_rgb_color_to_pixel32(&glass->tint_color);
								pixel_shader.rgb_inputs[0] = 0x08010000;
								pixel_shader.rgb_outputs[0] = 0xC0;
								if (group->effect_type ==
									_render_model_effect_type_active_camouflage)
								{
									pixel_shader.constant_1[0] =
										real_alpha_to_pixel32(group->effect_intensity);
									pixel_shader.alpha_inputs[0] = 0x14320000;
									pixel_shader.alpha_outputs[0] = 0x40;
								}
								pixel_shader.final_combiner_inputs_abcd = 0x140C2000;
								pixel_shader.final_combiner_inputs_efg = 0x1400;
#ifdef DC_TRANSPARENT_SHORT_BUILT
								if (!glass_recorded)
#endif
								rasterizer_set_pixel_shader(&pixel_shader);
								rasterizer_transparent_geometry_group_draw__internal(group, FALSE);
							}

							if (FP_GLASS_SUB(1) && (glass->reflection_view_perpendicular_color.alpha > 0.0f ||
									glass->reflection_view_parallel_color.alpha > 0.0f) &&
								(glass->reflection_map.index != NONE ||
									reflection_type ==
										_shader_transparent_glass_reflection_type_dynamic_mirror))
							{
								real vsh_constants__texscale[3][4];
#ifdef DC_TRANSPARENT_SHORT_BUILT
								/* port: (N74's v2b) the sub-draw's record taken: its maps' binds,
								states, program and pixel shader, which its native draw does not
								read, skipped; its constants set and the draw made */
								glass_recorded = GLASS_RECORD_TAKE(1, TRUE);
								if (!glass_recorded)
#endif
								{

								match_assert(
									"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_transparent_geometry.c",
									1694,
									reflection_type>=0 &&
										reflection_type<NUMBER_OF_SHADER_TRANSPARENT_GLASS_REFLECTION_TYPES);

								rasterizer_set_texture(
									0,
									0,
									3,
									glass->reflection_bump_map.index,
									group->shader_permutation_index);
								SetTextureStageStateSmart(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
								SetTextureStageStateSmart(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
								SetTextureStageStateSmart(0, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
								SetTextureStageStateSmart(0, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
								SetTextureStageStateSmart(0, D3DTSS_MIPFILTER, D3DTEXF_LINEAR);
								rasterizer_set_texture_direct(
									1,
									global_rasterizer_data->vector_normalization.index,
									0);
								SetTextureStageStateSmart(1, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
								SetTextureStageStateSmart(1, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
								SetTextureStageStateSmart(1, D3DTSS_ADDRESSW, D3DTADDRESS_CLAMP);
								SetTextureStageStateSmart(1, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
								SetTextureStageStateSmart(1, D3DTSS_MINFILTER, D3DTEXF_POINT);
								SetTextureStageStateSmart(1, D3DTSS_MIPFILTER, D3DTEXF_POINT);
								rasterizer_set_texture_direct(
									2,
									global_rasterizer_data->vector_normalization.index,
									0);
								SetTextureStageStateSmart(2, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
								SetTextureStageStateSmart(2, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
								SetTextureStageStateSmart(2, D3DTSS_ADDRESSW, D3DTADDRESS_CLAMP);
								SetTextureStageStateSmart(2, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
								SetTextureStageStateSmart(2, D3DTSS_MINFILTER, D3DTEXF_POINT);
								SetTextureStageStateSmart(2, D3DTSS_MIPFILTER, D3DTEXF_POINT);

								if (reflection_type ==
									_shader_transparent_glass_reflection_type_dynamic_mirror)
								{
									rasterizer_set_target_as_texture(3, 1, FALSE);
									SetTextureStageStateSmart(3, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
									SetTextureStageStateSmart(3, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
									SetTextureStageStateSmart(3, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
									SetTextureStageStateSmart(3, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
									SetTextureStageStateSmart(3, D3DTSS_MIPFILTER, D3DTEXF_POINT);
								}
								else
								{
									rasterizer_set_texture(
										3,
										2,
										0,
										glass->reflection_map.index,
										group->shader_permutation_index);
									SetTextureStageStateSmart(3, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
									SetTextureStageStateSmart(3, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
									SetTextureStageStateSmart(3, D3DTSS_ADDRESSW, D3DTADDRESS_CLAMP);
									SetTextureStageStateSmart(3, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
									SetTextureStageStateSmart(3, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
									SetTextureStageStateSmart(3, D3DTSS_MIPFILTER, D3DTEXF_LINEAR);
								}

								SetRenderStateSmart(
									D3DRS_CULLMODE,
									TEST_FLAG(glass->flags,
										_shader_transparent_glass_flag_two_sided_bit) ?
										D3DCULL_NONE : D3DCULL_CCW);
								SetRenderStateSmart(
									D3DRS_COLORWRITEENABLE,
									D3DCOLORWRITEENABLE_RED|D3DCOLORWRITEENABLE_GREEN|D3DCOLORWRITEENABLE_BLUE);
								SetRenderStateSmart(D3DRS_ALPHABLENDENABLE, TRUE);
								SetRenderStateSmart(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
								SetRenderStateSmart(D3DRS_DESTBLEND, D3DBLEND_ONE);
								SetRenderStateSmart(D3DRS_BLENDOP, D3DBLENDOP_ADD);
								SetRenderStateSmart(D3DRS_ALPHATESTENABLE, FALSE);
								rasterizer_set_vertex_shader_permutation(
									TRANSPARENT_GEOMETRY_VERTEX_SHADER_GLASS_REFLECTION,
									vertex_type,
									reflection_type);

								}
								vsh_constants__texscale[0][0] = group->model_base_map_scale.i*
									glass->reflection_bump_map_scale;
								vsh_constants__texscale[0][1] = group->model_base_map_scale.j*
									glass->reflection_bump_map_scale;
								vsh_constants__texscale[0][2] = 320.0f;
								vsh_constants__texscale[0][3] = 240.0f;
								vsh_constants__texscale[1][0] = 0.0f;
								vsh_constants__texscale[1][1] = 0.0f;
								vsh_constants__texscale[1][2] = 0.0f;
								vsh_constants__texscale[1][3] = 0.0f;
								vsh_constants__texscale[2][0] = 0.0f;
								vsh_constants__texscale[2][1] = 0.0f;
								vsh_constants__texscale[2][2] = 0.0f;
								vsh_constants__texscale[2][3] = 0.0f;

								result = IDirect3DDevice8_SetVertexShaderConstant(
									global_d3d_device,
									VSH_CONSTANTS__TEXSCALE_OFFSET,
									vsh_constants__texscale,
									VSH_CONSTANTS__TEXSCALE_COUNT);
								if (success && result >= 0)
								{
									success = TRUE;
								}
								else
								{
									success = FALSE;
									rasterizer_error(
										result,
										"IDirect3DDevice8_SetVertexShaderConstant(global_d3d_device, VSH_CONSTANTS__TEXSCALE_OFFSET, vsh_constants__texscale, VSH_CONSTANTS__TEXSCALE_COUNT)");
								}

								csmemset(&pixel_shader, 0, sizeof(pixel_shader));
								switch (reflection_type)
								{
									case _shader_transparent_glass_reflection_type_bumped_cube_map:
										pixel_shader.texture_modes = 0x62E21;
										pixel_shader.input_texture = 0;
										pixel_shader.dot_mapping = 0x111;
										break;

									case _shader_transparent_glass_reflection_type_flat_cube_map:
										pixel_shader.texture_modes = 0x18C61;
										break;

									case _shader_transparent_glass_reflection_type_dynamic_mirror:
										pixel_shader.texture_modes = 0x8C61;
										break;

									default:
										match_vassert(
											"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_transparent_geometry.c",
											1799,
											FALSE,
											"### ERROR unsupported reflection type");
										break;
								}

								pixel_shader.combiner_count = 0x11005;
								if (reflection_type !=
										_shader_transparent_glass_reflection_type_bumped_cube_map &&
									glass->reflection_bump_map.index != NONE)
								{
									pixel_shader.rgb_inputs[0] = 0x49480B0B;
								}
								else
								{
									real_rgb_color view_direction_color;

									view_direction_color.red = PIN(0.5f -
										global_window_parameters.camera.forward.i*0.5f, 0.0f, 1.0f);
									view_direction_color.green = PIN(0.5f -
										global_window_parameters.camera.forward.j*0.5f, 0.0f, 1.0f);
									view_direction_color.blue = PIN(0.5f -
										global_window_parameters.camera.forward.k*0.5f, 0.0f, 1.0f);

									pixel_shader.constant_0[0] =
										real_rgb_color_to_pixel32(&view_direction_color);
									pixel_shader.rgb_inputs[0] = 0x4A410B0B;
								}

								pixel_shader.rgb_outputs[0] = 0x20CD;
								pixel_shader.rgb_inputs[1] = 0x0C0C0D0D;
								pixel_shader.rgb_outputs[1] = 0xCD;
								if (group->effect_type ==
									_render_model_effect_type_active_camouflage)
								{
									pixel_shader.constant_1[1] =
										real_alpha_to_pixel32(group->effect_intensity);
									pixel_shader.alpha_inputs[1] = 0x14320000;
									pixel_shader.alpha_outputs[1] = 0x40;
								}
								pixel_shader.rgb_inputs[2] = 0x0C0C0D0D;
								pixel_shader.rgb_outputs[2] = 0xD;
								pixel_shader.constant_0[3] = real_argb_color_to_pixel32(
									&glass->reflection_view_perpendicular_color);
								pixel_shader.constant_1[3] = real_argb_color_to_pixel32(
									&glass->reflection_view_parallel_color);
								pixel_shader.alpha_outputs[3] = 0xC00;
								pixel_shader.rgb_outputs[3] = 0xC00;
								pixel_shader.rgb_outputs[4] = 0xC00;
								pixel_shader.alpha_inputs[3] = 0x2C120C11;
								pixel_shader.rgb_inputs[3] = 0x2C020C01;
								pixel_shader.rgb_inputs[4] = 0x2C0D0C0B;
								pixel_shader.final_combiner_inputs_abcd = 0x0C0F0000;
								pixel_shader.final_combiner_inputs_efg =
									((TEST_FLAG(glass->flags,
										_shader_transparent_glass_flag_bump_map_is_specular_mask_bit) ?
										0x08 : 0x14)<<16) | 0x1C002000;
#ifdef DC_TRANSPARENT_SHORT_BUILT
								if (!glass_recorded)
#endif
								rasterizer_set_pixel_shader(&pixel_shader);
								rasterizer_transparent_geometry_group_draw__internal(group, FALSE);
							}

							if (FP_GLASS_SUB(2) && (glass->diffuse_map.index != NONE ||
								glass->diffuse_detail_map.index != NONE))
							{
								real vsh_constants__texscale[3][4];
#ifdef DC_TRANSPARENT_SHORT_BUILT
								/* port: (N74's v2b) the sub-draw's record taken: its maps' binds,
								states, program and pixel shader, which its native draw does not
								read, skipped; its constants set and the draw made */
								/* (not a group's lightmap at stage 2: the record's kept map
								and recipe, its mean, are one group's) */
								glass_recorded = GLASS_RECORD_TAKE(2, !group->lightmap);
								if (!glass_recorded)
#endif
								{

								rasterizer_set_texture(
									0,
									0,
									1,
									glass->diffuse_map.index,
									group->shader_permutation_index);
								SetTextureStageStateSmart(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
								SetTextureStageStateSmart(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
								SetTextureStageStateSmart(0, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
								SetTextureStageStateSmart(0, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
								SetTextureStageStateSmart(0, D3DTSS_MIPFILTER, D3DTEXF_LINEAR);
								rasterizer_set_texture(
									1,
									0,
									2,
									glass->diffuse_detail_map.index,
									group->shader_permutation_index);
								SetTextureStageStateSmart(1, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
								SetTextureStageStateSmart(1, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
								SetTextureStageStateSmart(1, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
								SetTextureStageStateSmart(1, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
								SetTextureStageStateSmart(1, D3DTSS_MIPFILTER, D3DTEXF_LINEAR);
								SetRenderStateSmart(
									D3DRS_CULLMODE,
									TEST_FLAG(glass->flags,
										_shader_transparent_glass_flag_two_sided_bit) ?
										D3DCULL_NONE : D3DCULL_CCW);
								SetRenderStateSmart(
									D3DRS_COLORWRITEENABLE,
									D3DCOLORWRITEENABLE_RED|D3DCOLORWRITEENABLE_GREEN|D3DCOLORWRITEENABLE_BLUE);
								SetRenderStateSmart(D3DRS_ALPHABLENDENABLE, TRUE);
								SetRenderStateSmart(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
								SetRenderStateSmart(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
								SetRenderStateSmart(D3DRS_BLENDOP, D3DBLENDOP_ADD);
								SetRenderStateSmart(D3DRS_ALPHATESTENABLE, TRUE);
								SetRenderStateSmart(D3DRS_ALPHAREF, 0);

								if (group->lightmap)
								{
									rasterizer_set_texture_bitmap_data(2, group->lightmap);
									SetTextureStageStateSmart(2, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
									SetTextureStageStateSmart(2, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
									SetTextureStageStateSmart(2, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
									SetTextureStageStateSmart(2, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
									SetTextureStageStateSmart(2, D3DTSS_MIPFILTER, D3DTEXF_LINEAR);
								}
								else
								{
									rasterizer_set_texture(2, 0, 0, NONE, 0);
									SetTextureStageStateSmart(2, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
									SetTextureStageStateSmart(2, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
									SetTextureStageStateSmart(2, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
									SetTextureStageStateSmart(2, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
									SetTextureStageStateSmart(2, D3DTSS_MIPFILTER, D3DTEXF_LINEAR);
								}

								rasterizer_set_vertex_shader_permutation(
									TRANSPARENT_GEOMETRY_VERTEX_SHADER_GLASS_DIFFUSE,
									vertex_type,
									shader_permutation_index);

								}
								vsh_constants__texscale[0][0] = glass->diffuse_map_scale*
									group->model_base_map_scale.i;
								vsh_constants__texscale[0][1] = glass->diffuse_map_scale*
									group->model_base_map_scale.j;
								vsh_constants__texscale[0][2] = glass->diffuse_detail_map_scale*
									group->model_base_map_scale.i;
								vsh_constants__texscale[0][3] = glass->diffuse_detail_map_scale*
									group->model_base_map_scale.j;
								vsh_constants__texscale[1][0] = 0.0f;
								vsh_constants__texscale[1][1] = 0.0f;
								vsh_constants__texscale[1][2] = 0.0f;
								vsh_constants__texscale[1][3] = 0.0f;
								vsh_constants__texscale[2][0] = 0.0f;
								vsh_constants__texscale[2][1] = 0.0f;
								vsh_constants__texscale[2][2] = 0.0f;
								vsh_constants__texscale[2][3] = 0.0f;

								result = IDirect3DDevice8_SetVertexShaderConstant(
									global_d3d_device,
									VSH_CONSTANTS__TEXSCALE_OFFSET,
									vsh_constants__texscale,
									VSH_CONSTANTS__TEXSCALE_COUNT);
								if (success && result >= 0)
								{
									success = TRUE;
								}
								else
								{
									success = FALSE;
									rasterizer_error(
										result,
										"IDirect3DDevice8_SetVertexShaderConstant(global_d3d_device, VSH_CONSTANTS__TEXSCALE_OFFSET, vsh_constants__texscale, VSH_CONSTANTS__TEXSCALE_COUNT)");
								}

								csmemset(&pixel_shader, 0, sizeof(pixel_shader));
								pixel_shader.texture_modes = 0x421;
								pixel_shader.combiner_count = 3;
								pixel_shader.alpha_inputs[0] = 0x18190000;
								pixel_shader.alpha_outputs[0] = 0xC0;
								pixel_shader.rgb_inputs[0] = 0x08090000;
								pixel_shader.rgb_outputs[0] = 0x100C0;
								pixel_shader.alpha_inputs[1] = 0x1C140000;
								pixel_shader.alpha_outputs[1] = 0xC0;
								pixel_shader.rgb_inputs[1] = 0x0A200420;
								pixel_shader.rgb_outputs[1] = 0xD00;
								pixel_shader.rgb_inputs[2] = 0x0C0D0000;
								pixel_shader.rgb_outputs[2] = 0xC0;
								pixel_shader.final_combiner_inputs_abcd = 0xC;
								pixel_shader.final_combiner_inputs_efg = 0x1C00;
#ifdef DC_TRANSPARENT_SHORT_BUILT
								if (!glass_recorded)
#endif
								rasterizer_set_pixel_shader(&pixel_shader);
								rasterizer_transparent_geometry_group_draw__internal(
									group,
									group->lightmap != NULL);
							}
#ifdef DC_GLASS_SHORT_BUILT
							if (glass_short)
								dc_native_glass_end();
#endif
							continue;
						}

						case _shader_type_transparent_meter:
						{
							struct shader_transparent_meter_definition const *meter =
								(struct shader_transparent_meter_definition *)
									shader_get_and_verify_type(
										group->shader,
										_shader_type_transparent_meter);
							real meter_brightness = 1.0f;
							real flash_brightness = 1.0f;
							real meter_value = 1.0f;
							real gradient_value = 1.0f;
							real flash_extension = 1.0f;
							real_rgb_color flash_color;
							real flash_alpha;
							pixel32 gradient_min_pixel;
							pixel32 gradient_max_pixel;
							pixel32 background_pixel;
							pixel32 flash_pixel;
							pixel32 tint_pixel;
							real vsh_constants__texscale[3][4];
							long result;

							if (group->animation && group->animation->values)
							{
								if (meter->meter_brightness_source>=1 && meter->meter_brightness_source<=NUMBER_OF_SHADER_ANIMATION_FUNCTIONS)
									meter_brightness = group->animation->values[
										meter->meter_brightness_source-1];
								if (meter->flash_brightness_source>=1 && meter->flash_brightness_source<=NUMBER_OF_SHADER_ANIMATION_FUNCTIONS)
									flash_brightness = group->animation->values[
										meter->flash_brightness_source-1];
								if (meter->value_source>=1 && meter->value_source<=NUMBER_OF_SHADER_ANIMATION_FUNCTIONS)
									meter_value = group->animation->values[
										meter->value_source-1];
								if (meter->gradient_source>=1 && meter->gradient_source<=NUMBER_OF_SHADER_ANIMATION_FUNCTIONS)
									gradient_value = group->animation->values[
										meter->gradient_source-1];
								if (meter->flash_extension_source>=1 && meter->flash_extension_source<=NUMBER_OF_SHADER_ANIMATION_FUNCTIONS)
									flash_extension = group->animation->values[
										meter->flash_extension_source-1];
							}

							if (rasterizer_debug_options.debug_meter_shader_enabled)
							{
								real debug_value = periodic_function_evaluate(
									2,
									global_frame_parameters.game_time_sec/
										rasterizer_debug_options.pad3_scale);

								meter_brightness =
									rasterizer_debug_options.f[0] >= 0.0f ?
										rasterizer_debug_options.f[0] : debug_value;
								flash_brightness =
									rasterizer_debug_options.f[1] >= 0.0f ?
										rasterizer_debug_options.f[1] : debug_value;
								meter_value =
									rasterizer_debug_options.f[2] >= 0.0f ?
										rasterizer_debug_options.f[2] : debug_value;
								gradient_value =
									rasterizer_debug_options.f[3] >= 0.0f ?
										rasterizer_debug_options.f[3] : debug_value;
								flash_extension =
									rasterizer_debug_options.f[4] >= 0.0f ?
										rasterizer_debug_options.f[4] : debug_value;
							}

							flash_color.red = flash_brightness*meter->flash_color.red;
							flash_color.green = flash_brightness*meter->flash_color.green;
							flash_color.blue = flash_brightness*meter->flash_color.blue;
							flash_alpha = 1.0f/MAX(gradient_value*8.0f, 1.0f);

							if (TEST_FLAG(meter->flags, _shader_transparent_meter_flag_tint_mode_2_bit))
							{
								real background_alpha = meter->background_transparency;
								real tint_alpha = meter->meter_transparency;
								real_rgb_color tint_color;

								tint_color.red = meter_brightness*meter->tint_color.red;
								tint_color.green = meter_brightness*meter->tint_color.green;
								tint_color.blue = meter_brightness*meter->tint_color.blue;
								gradient_min_pixel = real_a_rgb_color_to_pixel32(
									meter_value,
									&meter->gradient_min_color);
								gradient_max_pixel = real_a_rgb_color_to_pixel32(
									flash_alpha,
									&meter->gradient_max_color);
								background_pixel = real_a_rgb_color_to_pixel32(
									background_alpha,
									&meter->background_color);
								flash_pixel = real_a_rgb_color_to_pixel32(
									flash_extension,
									&flash_color);
								tint_pixel = real_a_rgb_color_to_pixel32(tint_alpha, &tint_color);
							}
							else
							{
								gradient_min_pixel = real_a_rgb_color_to_pixel32(
									meter_value,
									&meter->gradient_min_color);
								gradient_max_pixel = real_a_rgb_color_to_pixel32(
									flash_alpha,
									&meter->gradient_max_color);
								background_pixel = real_a_rgb_color_to_pixel32(
									0.0f,
									&meter->background_color);
								flash_pixel = real_a_rgb_color_to_pixel32(
									flash_extension,
									&flash_color);
								tint_pixel = real_a_rgb_color_to_pixel32(meter_brightness, &meter->tint_color);
							}

							rasterizer_set_texture(
								0,
								0,
								1,
								meter->map.index,
								group->shader_permutation_index);
							SetTextureStageStateSmart(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
							SetTextureStageStateSmart(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
							SetTextureStageStateSmart(
								0,
								D3DTSS_MAGFILTER,
								TEST_FLAG(meter->flags, _shader_transparent_meter_flag_unfiltered_bit) ?
									D3DTEXF_POINT : D3DTEXF_LINEAR);
							SetTextureStageStateSmart(
								0,
								D3DTSS_MINFILTER,
								TEST_FLAG(meter->flags, _shader_transparent_meter_flag_unfiltered_bit) ?
									D3DTEXF_POINT : D3DTEXF_LINEAR);
							SetTextureStageStateSmart(
								0,
								D3DTSS_MIPFILTER,
								TEST_FLAG(meter->flags, _shader_transparent_meter_flag_unfiltered_bit) ?
									D3DTEXF_POINT : D3DTEXF_LINEAR);
							SetRenderStateSmart(
								D3DRS_CULLMODE,
								TEST_FLAG(meter->flags, _shader_transparent_meter_flag_two_sided_bit) ?
									D3DCULL_NONE : D3DCULL_CCW);
							SetRenderStateSmart(
								D3DRS_COLORWRITEENABLE,
								D3DCOLORWRITEENABLE_RED|D3DCOLORWRITEENABLE_GREEN|D3DCOLORWRITEENABLE_BLUE);
							SetRenderStateSmart(D3DRS_ALPHABLENDENABLE, TRUE);
							SetRenderStateSmart(
								D3DRS_SRCBLEND,
								TEST_FLAG(meter->flags,
									_shader_transparent_meter_flag_tint_mode_2_bit) ?
									D3DBLEND_CONSTANTCOLOR : D3DBLEND_CONSTANTALPHA);
							SetRenderStateSmart(
								D3DRS_DESTBLEND,
								TEST_FLAG(meter->flags,
									_shader_transparent_meter_flag_tint_mode_2_bit) ?
									D3DBLEND_SRCALPHA : D3DBLEND_CONSTANTCOLOR);
							SetRenderStateSmart(D3DRS_BLENDCOLOR, tint_pixel);
							SetRenderStateSmart(D3DRS_BLENDOP, D3DBLENDOP_ADD);
							SetRenderStateSmart(D3DRS_ALPHATESTENABLE, FALSE);
							rasterizer_set_vertex_shader_permutation(
								TRANSPARENT_GEOMETRY_VERTEX_SHADER_METER,
								vertex_type,
								shader_permutation_index);

							vsh_constants__texscale[0][0] = 1.0f;
							vsh_constants__texscale[0][1] = 1.0f;
							vsh_constants__texscale[0][2] = 1.0f;
							vsh_constants__texscale[0][3] = 1.0f;
							vsh_constants__texscale[1][0] = group->model_base_map_scale.i;
							vsh_constants__texscale[1][1] = 0.0f;
							vsh_constants__texscale[1][2] = 0.0f;
							vsh_constants__texscale[1][3] = 0.0f;
							vsh_constants__texscale[2][0] = 0.0f;
							vsh_constants__texscale[2][1] = group->model_base_map_scale.j;
							vsh_constants__texscale[2][2] = 0.0f;
							vsh_constants__texscale[2][3] = 0.0f;

							result = IDirect3DDevice8_SetVertexShaderConstant(
								global_d3d_device,
								VSH_CONSTANTS__TEXSCALE_OFFSET,
								vsh_constants__texscale,
								VSH_CONSTANTS__TEXSCALE_COUNT);
							if (success && result >= 0)
							{
								success = TRUE;
							}
							else
							{
								success = FALSE;
								rasterizer_error(
									result,
									"IDirect3DDevice8_SetVertexShaderConstant(global_d3d_device, VSH_CONSTANTS__TEXSCALE_OFFSET, vsh_constants__texscale, VSH_CONSTANTS__TEXSCALE_COUNT)");
							}

							csmemset(&pixel_shader, 0, sizeof(pixel_shader));
							SetTextureStageStateSmart(0, D3DTSS_ALPHAKILL, D3DTALPHAKILL_ENABLE);
							pixel_shader.texture_modes = 1;
							pixel_shader.combiner_count = 0x11104;
							pixel_shader.constant_0[0] = flash_pixel;
							pixel_shader.constant_1[0] = gradient_max_pixel;
							pixel_shader.alpha_inputs[0] = 0x12081208;
							pixel_shader.alpha_outputs[0] = 0x20C00;
							pixel_shader.rgb_inputs[0] = 0x1120E820;
							pixel_shader.rgb_outputs[0] = 0x20C00;
							pixel_shader.constant_0[1] = gradient_min_pixel;
							pixel_shader.constant_1[1] = gradient_max_pixel;
							pixel_shader.alpha_inputs[1] = 0x6C200000;
							pixel_shader.alpha_outputs[1] = 0xC0;
							pixel_shader.rgb_inputs[1] = 0x3C011C02;
							pixel_shader.rgb_outputs[1] = 0xC00;
							pixel_shader.constant_0[2] = gradient_min_pixel;
							pixel_shader.constant_1[2] = flash_pixel;
							pixel_shader.alpha_inputs[2] = 0x0820B120;
							pixel_shader.alpha_outputs[2] = 0xC00;
							pixel_shader.rgb_inputs[2] = ((TEST_FLAG(meter->flags,
								_shader_transparent_meter_flag_flash_color_is_negative_bit) ?
								0xE0 : 0) + 2) | 0x0C201C00;
							pixel_shader.rgb_outputs[2] = 0xC00;
							pixel_shader.constant_0[3] = background_pixel;
							pixel_shader.constant_1[3] = tint_pixel;
							pixel_shader.alpha_inputs[3] = 0x12201120;
							pixel_shader.alpha_outputs[3] = 0x4C00;
							pixel_shader.rgb_inputs[3] = 0x0C200120;
							pixel_shader.rgb_outputs[3] = 0x4C00;
							pixel_shader.final_combiner_inputs_abcd = 0x0C180000;
							pixel_shader.final_combiner_inputs_efg = 0x1C00;

							if (rasterizer_debug_options.debug_meter_shader_enabled &&
								rasterizer_debug_options.pad3)
							{
								csmemset(&pixel_shader, 0, sizeof(pixel_shader));
								SetTextureStageStateSmart(0, D3DTSS_ALPHAKILL, D3DTALPHAKILL_DISABLE);
								SetRenderStateSmart(D3DRS_ALPHABLENDENABLE, FALSE);
								pixel_shader.texture_modes = 1;
								pixel_shader.combiner_count = 1;
								pixel_shader.final_combiner_inputs_abcd =
									(rasterizer_debug_options.pad3<=1 ?
										0 : 0x10) + 8;
							}

							rasterizer_set_pixel_shader(&pixel_shader);
							rasterizer_transparent_geometry_group_draw__internal(group, FALSE);
							SetTextureStageStateSmart(0, D3DTSS_ALPHAKILL, D3DTALPHAKILL_DISABLE);
							continue;
						}

						case _shader_type_transparent_plasma:
							rasterizer_plasma_energy_draw(
								(struct rasterizer_transparent_geometry_group_plasma const *)group);
							continue;

						default:
							error(_error_silent, "### ERROR unsupported shader type");
							success = FALSE;
							continue;
					}

					if (!recorded)
						rasterizer_set_pixel_shader(&pixel_shader);
					rasterizer_transparent_geometry_group_draw__internal(group, FALSE);
#ifdef DC_MODEL_TRANSPARENT_SHORT_BUILT
					if (model_keep)
					{
						dc_native_glass_end();
						model_keep = 0;
					}
#endif
				}
#ifdef HALO_DREAMCAST
				if (item_eligible && !item_fast)
					dc_native_item_rows_keep(vertex_type, shader_permutation_index, group->shader_permutation_index, 0,
						item_time, item_time_free);
				/* port: (the group's draws are over) */
				dc_native_material_draw_end();
#ifdef HALO_DC_FP_STENCIL_BUILT
				if (DC_FP_STENCIL)
					dc_native_fp_transparent_depth(DC_FP_DEPTH_MODEL);
#endif
#endif

				if (TEST_FLAG(group->geometry_flags, _rasterizer_geometry_no_zbuffer_bit) &&
					global_window_parameters.rasterizer_target == 0)
					rasterizer_set_frustum_z(0.0f, 0.0f);

				if (TEST_FLAG(group->geometry_flags, _rasterizer_geometry_first_person_bit) &&
					group->effect_type == _render_model_effect_type_active_camouflage)
					rasterizer_set_frustum_z(0.0f, 0.0f);
			}
		}

		if (!dirty)
			rasterizer_xbox_transparent_geometry_globals.last_source_object_index =
				group->source_object_index;

		if (group->next_group_presorted_index != NONE)
			rasterizer_transparent_geometry_group_draw(
				rasterizer_transparent_geometry_get_group_from_presorted_index(
					group->next_group_presorted_index),
				dirty);

		if (draw_active_camouflage_groups2)
		{
			short group_count;
			struct transparent_geometry_group *groups2 =
				rasterizer_transparent_geometry_get_groups2(&group_count);
			short group_index;

			match_assert(
				"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_transparent_geometry.c",
				2272,
				!dirty);

			for (group_index = 0; group_index < group_count; group_index++)
			{
				if (groups2[group_index].active_camouflage_transparent_source_object_index ==
						group->source_object_index &&
					groups2[group_index].effect_type ==
						_render_model_effect_type_active_camouflage)
				{
					rasterizer_transparent_geometry_group_draw(&groups2[group_index], TRUE);

					if (rasterizer_debug_options.pad3)
						rasterizer_xbox_transparent_geometry_globals.test_no_more_active_camo =
							TRUE;
				}
			}
		}

		if (!success)
			error(
				_error_silent,
				"### ERROR rasterizer_transparent_geometry_group_draw failed");
	}

	return;
}

/* port: use only a static BSP glass surface with a usable supplied plane. */
static boolean transparent_planar_glass(struct transparent_geometry_group const *surface)
{
	real const *normal = (real const *)&surface->plane.n;
	real length = 0;
	short k;

	if (!surface->shader || surface->shader->base.type != _shader_type_transparent_glass ||
		surface->object_index || surface->source_object_index || surface->node_matrix_count ||
		surface->effect_type || surface->active_camouflage_transparent_source_object_index ||
		surface->cortana_hack || surface->previous_group_presorted_index != NONE ||
		surface->next_group_presorted_index != NONE ||
		!TEST_FLAG(surface->geometry_flags, _rasterizer_geometry_no_sort_bit) ||
		(surface->geometry_flags & ~(FLAG(_rasterizer_geometry_no_sort_bit) | FLAG(_rasterizer_geometry_no_fog_bit) |
			FLAG(_rasterizer_geometry_atmospheric_fog_but_no_planar_fog_bit))) ||
		!(surface->plane.d > -1000000.0f && surface->plane.d < 1000000.0f))
	{
		return FALSE;
	}
	if (TEST_FLAG(((struct shader_transparent_glass_definition const *)surface->shader)->flags,
		_shader_transparent_glass_flag_decal_bit) ||
		((struct shader_transparent_glass_definition const *)surface->shader)->reflection_type ==
			_shader_transparent_glass_reflection_type_dynamic_mirror)
	{
		return FALSE;
	}
	for (k = 0; k < 3; ++k)
	{
		if (!(normal[k] >= -1.001f && normal[k] <= 1.001f))
		{
			return FALSE;
		}
		length += normal[k] * normal[k];
	}
	return length > 0.998f && length < 1.002f;
}

/* port: bound the actual skinned positions once per group, only when planar
   glass is queued. Unsupported or invalid geometry retains centroid sorting. */
static boolean transparent_model_world_bounds(
	struct transparent_geometry_group const *group, real bounds[2][3])
{
	struct vertex_buffer const *vertices = group->vertex_buffer;
	real_matrix4x3 const *matrices = group->node_matrices;
	byte *data = NULL;
	long i, k, stride;
	boolean valid = TRUE;

	if (!group->shader || !shader_type_is_transparent(group->shader->base.type) ||
		!shader_type_is_valid_for_model(group->shader->base.type) ||
		group->shader->base.type == _shader_type_transparent_water ||
		shader_is_water_decal(group->shader) || group->effect_type ||
		group->cortana_hack || group->active_camouflage_transparent_source_object_index ||
		(group->geometry_flags & ~(FLAG(_rasterizer_geometry_no_fog_bit) |
			FLAG(_rasterizer_geometry_atmospheric_fog_but_no_planar_fog_bit) |
			FLAG(_rasterizer_geometry_parts_define_local_nodes_bit))) ||
		!vertices || !vertices->hardware_format || vertices->offset || vertices->count <= 0 ||
		vertices->count > UNSIGNED_SHORT_MAX || !matrices || group->node_matrix_count <= 0 ||
		group->node_matrix_count > MAXIMUM_NODES_PER_MODEL ||
		(vertices->type != _rasterizer_vertex_type_model_compressed &&
			vertices->type != _rasterizer_vertex_type_model_uncompressed))
	{
		return FALSE;
	}
	stride = rasterizer_geometry_get_vertex_size(vertices->type);
	IDirect3DVertexBuffer8_Lock(vertices->hardware_format, 0, 0, &data, D3DLOCK_READONLY);
	if (!data)
	{
		valid = FALSE;
	}
	for (i = 0; valid && i < vertices->count; ++i)
	{
		real_point3d const *point = (real_point3d const *)(data + i * stride);
		real_point3d world;
		real const *p = (real const *)&world;
		if (group->node_matrix_count == 1)
		{
			matrix4x3_transform_point(matrices, point, &world);
		}
		else
		{
			short nodes[2], node;
			real weights[2];
			world.x = world.y = world.z = 0;
			if (vertices->type == _rasterizer_vertex_type_model_compressed)
			{
				struct model_vertex_compressed const *vertex = (void const *)point;
				nodes[0] = vertex->nodes[0] / 3;
				nodes[1] = vertex->nodes[1] / 3;
				/* The draw declaration reads v6 as NORMSHORT1. Match GPU
				   skinning rather than the legacy byte-based decompressor. */
				weights[0] = (real)vertex->node_weight * (1.0f / 32767.0f);
				weights[1] = 1.f - weights[0];
				if ((weights[0] > 0 && vertex->nodes[0] % 3) ||
					(weights[1] > 0 && vertex->nodes[1] % 3))
				{
					valid = FALSE;
				}
			}
			else
			{
				struct model_vertex_uncompressed const *vertex = (void const *)point;
				nodes[0] = vertex->nodes[0];
				nodes[1] = vertex->nodes[1];
				weights[0] = vertex->node_weights[0];
				weights[1] = vertex->node_weights[1];
				if (!(fabs(weights[0] + weights[1] - 1.f) < 0.00001f))
				{
					valid = FALSE;
				}
			}
			for (node = 0; valid && node < 2; ++node)
			{
				real_point3d transformed;
				if (!(weights[node] >= 0 && weights[node] <= 1))
				{
					valid = FALSE;
				}
				else if (weights[node] > 0)
				{
					if (!VALID_INDEX(nodes[node], group->node_matrix_count))
					{
						valid = FALSE;
						break;
					}
					matrix4x3_transform_point(matrices + nodes[node], point, &transformed);
					world.x += weights[node] * transformed.x;
					world.y += weights[node] * transformed.y;
					world.z += weights[node] * transformed.z;
				}
			}
		}
		for (k = 0; valid && k < 3; ++k)
		{
			if (!(p[k] > -1000000.0f && p[k] < 1000000.0f))
			{
				valid = FALSE;
				break;
			}
			bounds[0][k] = i ? MIN(bounds[0][k], p[k]) : p[k];
			bounds[1][k] = i ? MAX(bounds[1][k], p[k]) : p[k];
		}
	}
	IDirect3DVertexBuffer8_Unlock(vertices->hardware_format);
	return valid;
}

/* port: the whole model block must lie on one side. Touching the plane within
   float error is allowed; intersections and cameras on the plane are ambiguous. */
static short transparent_plane_model_order(
	struct transparent_geometry_group const *surface, real const bounds[2][3])
{
	real const *normal = (real const *)&surface->plane.n;
	real const *camera = (real const *)&global_window_parameters.camera.position;
	real low = -surface->plane.d, high = low, distance = low;
	real epsilon = 0.0001f + 0.0000005f * fabs(surface->plane.d);
	short side, k;

	for (k = 0; k < 3; ++k)
	{
		if (!(camera[k] > -1000000.0f && camera[k] < 1000000.0f))
		{
			return 0;
		}
		low += normal[k] * bounds[normal[k] < 0 ? 1 : 0][k];
		high += normal[k] * bounds[normal[k] < 0 ? 0 : 1][k];
		distance += normal[k] * camera[k];
	}
	side = low >= -epsilon && high > epsilon ? 1 : high <= epsilon && low < -epsilon ? -1 : 0;
	if (!side || !(fabs(distance) > epsilon))
	{
		return 0;
	}
	return (distance > 0) == (side > 0) ? -1 : 1;
}

/* port: native links dispatch a whole chain from either queued member. */
static short transparent_chain_root(short index, long count)
{
	long steps;
	for (steps = 0; steps < count; ++steps)
	{
		struct transparent_geometry_group const *group = rasterizer_transparent_geometry_get_group_from_presorted_index(index);
		short previous = group->previous_group_presorted_index;
		if (previous == NONE)
		{
			return index;
		}
		if (!VALID_INDEX(previous, count) ||
			((struct transparent_geometry_group *)rasterizer_transparent_geometry_get_group_from_presorted_index(previous))->next_group_presorted_index != index)
		{
			return NONE;
		}
		index = previous;
	}
	return NONE;
}

/* port: preserve the order of surfaces and unrelated groups. Move a model
   block immediately after its last required surface, or before its first.
   Stable gaps avoid the old topological sort moving a floor across other
   objects. Conflicting planes or malformed links leave the input untouched. */
void rasterizer_transparent_geometry_order_models(short *order, long count)
{
	short roots[RASTERIZER_MAXIMUM_TRANSPARENT_GEOMETRY_GROUPS];
	short units[RASTERIZER_MAXIMUM_TRANSPARENT_GEOMETRY_GROUPS];
	short surfaces[RASTERIZER_MAXIMUM_TRANSPARENT_GEOMETRY_GROUPS];
	short original_gap[RASTERIZER_MAXIMUM_TRANSPARENT_GEOMETRY_GROUPS];
	short target_gap[RASTERIZER_MAXIMUM_TRANSPARENT_GEOMETRY_GROUPS];
	short result[RASTERIZER_MAXIMUM_TRANSPARENT_GEOMETRY_GROUPS];
	boolean seen[RASTERIZER_MAXIMUM_TRANSPARENT_GEOMETRY_GROUPS] = {0};
	boolean unit_seen[RASTERIZER_MAXIMUM_TRANSPARENT_GEOMETRY_GROUPS] = {0};
	long i, j, gap, phase, unit_count = 0, surface_count = 0, emitted = 0;
	boolean changed = FALSE;

	if (count < 2 || count > RASTERIZER_MAXIMUM_TRANSPARENT_GEOMETRY_GROUPS)
	{
		return;
	}
	/* Avoid reading any model vertices in scenes without eligible BSP glass. */
	for (i = 0; i < count; ++i)
	{
		if (transparent_planar_glass(rasterizer_transparent_geometry_get_group_from_presorted_index((short)i)))
		{
			++surface_count;
		}
	}
	if (!surface_count)
	{
		return;
	}
	surface_count = 0;
	for (i = 0; i < count; ++i)
	{
		short root;
		if (!VALID_INDEX(order[i], count) || seen[order[i]])
		{
			return;
		}
		seen[order[i]] = TRUE;
		root = transparent_chain_root(order[i], count);
		if (root == NONE)
		{
			return;
		}
		roots[order[i]] = root;
		if (!unit_seen[root])
		{
			unit_seen[root] = TRUE;
			units[unit_count++] = root;
			original_gap[root] = target_gap[root] = (short)surface_count;
			if (transparent_planar_glass(rasterizer_transparent_geometry_get_group_from_presorted_index(root)))
			{
				surfaces[surface_count++] = root;
				original_gap[root] = target_gap[root] = NONE;
			}
		}
	}
	for (i = 0; i < unit_count; ++i)
	{
		short root = units[i], member = root;
		long steps = 0, k, lower = 0, upper = surface_count;
		real bounds[2][3], part_bounds[2][3];
		boolean valid = TRUE;
		if (original_gap[root] == NONE)
		{
			continue;
		}
		do
		{
			struct transparent_geometry_group const *group;
			if (!VALID_INDEX(member, count) || roots[member] != root || steps++ >= count)
			{
				return;
			}
			group = rasterizer_transparent_geometry_get_group_from_presorted_index(member);
			if (group->object_index != ((struct transparent_geometry_group *)rasterizer_transparent_geometry_get_group_from_presorted_index(root))->object_index)
			{
				valid = FALSE;
			}
			if (valid && !transparent_model_world_bounds(group, part_bounds))
			{
				valid = FALSE;
			}
			if (valid)
			{
				for (k = 0; k < 3; ++k)
				{
					bounds[0][k] = steps == 1 ? part_bounds[0][k] : MIN(bounds[0][k], part_bounds[0][k]);
					bounds[1][k] = steps == 1 ? part_bounds[1][k] : MAX(bounds[1][k], part_bounds[1][k]);
				}
			}
			member = group->next_group_presorted_index;
		}
		while (member != NONE);
		if (!valid)
		{
			continue;
		}
		for (j = 0; j < surface_count; ++j)
		{
			short relation = transparent_plane_model_order(
				rasterizer_transparent_geometry_get_group_from_presorted_index(surfaces[j]), bounds);
			if (relation < 0)
			{
				lower = MAX(lower, j + 1);
			}
			else if (relation > 0)
			{
				upper = MIN(upper, j);
			}
		}
		if (lower > upper)
		{
			return;
		}
		target_gap[root] = (short)PIN(original_gap[root], lower, upper);
		changed |= target_gap[root] != original_gap[root];
	}
	if (!changed)
	{
		return;
	}
	for (gap = 0; gap <= surface_count; ++gap)
	{
		/* Arrivals from earlier gaps, unchanged objects, arrivals from later
		   gaps: each category retains its original centroid order. */
		for (phase = -1; phase <= 1; ++phase)
		{
			for (i = 0; i < unit_count; ++i)
			{
				short root = units[i], member = root;
				long direction = original_gap[root] < target_gap[root] ? -1 :
					original_gap[root] > target_gap[root] ? 1 : 0;
				if (target_gap[root] != gap || direction != phase)
				{
					continue;
				}
				do
				{
					if (emitted >= count)
					{
						return;
					}
					result[emitted++] = member;
					member = ((struct transparent_geometry_group *)rasterizer_transparent_geometry_get_group_from_presorted_index(member))->next_group_presorted_index;
				}
				while (member != NONE);
			}
		}
		if (gap < surface_count)
		{
			if (emitted >= count)
			{
				return;
			}
			result[emitted++] = surfaces[gap];
		}
	}
	if (emitted == count)
	{
		memcpy(order, result, count * sizeof(*order));
	}
}

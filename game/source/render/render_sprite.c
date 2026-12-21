/*
RENDER_SPRITE.C

symbols in this file:
0017C760 0130:
	_code_0017c760 (0000)
0017C890 0070:
	_code_0017c890 (0000)
0017C900 0090:
	_build_sprite_prepare_for_window (0000)
0017C990 0180:
	_code_0017c990 (0000)
0017CB10 00a0:
	_build_sprites_begin (0000)
0017CBB0 0130:
	_build_sprites_end (0000)
0017CCE0 01e0:
	_code_0017cce0 (0000)
0017CEC0 0070:
	_build_sprite_compute_vertex_fade (0000)
0017CF30 0610:
	_build_sprite (0000)
0017D540 0280:
	_build_sprite_rotational (0000)
002A00F4 0004:
	_one_over_full_circle (0000)
002A00F8 001b:
	??_C@_0BL@MGMOMNLP@perpendicular?5to?5direction?$AA@ (0000)
002A0114 0016:
	??_C@_0BG@KINAGGNG@parallel?5to?5direction?$AA@ (0000)
002A012C 000e:
	??_C@_0O@GDBPHPAN@screen?5facing?$AA@ (0000)
002A013C 0019:
	??_C@_0BJ@NOODAMK@?$CBuntransformed_direction?$AA@ (0000)
002A0158 0016:
	??_C@_0BG@PMLDPFAJ@transformed_direction?$AA@ (0000)
002A0170 0013:
	??_C@_0BD@IDBJDPKL@transformed_origin?$AA@ (0000)
002A0184 0015:
	??_C@_0BF@ILAHHFNF@untransformed_origin?$AA@ (0000)
002A019C 0026:
	??_C@_0CG@EFAPFCGE@c?3?2halo?2SOURCE?2render?2render_spr@ (0000)
002A01C4 0022:
	??_C@_0CC@MKHFOGBB@?5?5?5coverage?3?5?$CF?41f?5big?5sprites?3?5?$CF@ (0000)
002A01E8 0031:
	??_C@_0DB@IJJJGION@build_sprite?5failed?5to?5allocate?5@ (0000)
002A021C 0010:
	??_C@_0BA@BMIFFLPI@group?9?$DOvertices?$AA@ (0000)
002A022C 003d:
	??_C@_0DN@EKFLFNFF@a?5build_sprites_begin?5call?5can?5a@ (0000)
002A026C 002c:
	??_C@_0CM@LNKKNFPA@?$CBTEST_FLAG?$CIflags?0?5_build_sprites@ (0000)
002A0298 0041:
	??_C@_0EB@NNMLIIBJ@?$CD?$CD?$CD?5ERROR?5sprites?5rendered?5with?5@ (0000)
002A02DC 0031:
	??_C@_0DB@ILMICBDJ@TEST_FLAG?$CIdata?9?$DOflags?0?5_build_sp@ (0000)
002A0310 003b:
	??_C@_0DL@OIGDNGND@build_sprite?5only?5supports?5norma@ (0000)
002A034C 0024:
	??_C@_0CE@EJDAIAFL@build_sprite?5sprite?5count?5exceed@ (0000)
002A0370 004c:
	??_C@_0EM@DGAJPPIN@the?5bitmap?5group?5?$CFs?5sequence?5?$CFd?5@ (0000)
002A03C0 0068:
	??_C@_0GI@GFCEGJMK@mode?$DN?$DN_build_sprite_normal?5?$HM?$HM?5?$CIu@ (0000)
002A0428 0004:
	__real@3ecf817a (0000)
002A042C 001f:
	??_C@_0BP@HLIODOFJ@untransformed_axis_of_rotation?$AA@ (0000)
0030E778 0018:
	_global_sprite_render_orientations_enum_strings (0000)
	_global_sprite_render_orientations_enum (000c)
004C0518 0001:
	_bss_004c0518 (0000)
*/

/* ---------- headers */

#include "cseries/cseries.h"
#include "bitmaps/bitmap_group.h"
#include "cseries/errors.h"
#include "interface/hud_draw.h"
#include "bitmaps/bitmap_color_conversion.h"
#include "math/real_math.h"
#include "rasterizer/rasterizer.h"
#include "render/render.h"
#include "render/render_cameras_internal.h"
#include "render/render_debug.h"
#include "render/render_sprite.h"
#include "cache/texture_cache.h"
#include "tag_files/tag_files.h"
#include "tag_files/tag_groups.h"
#include "custom_edition_cache.h" /* port: port/linux/game/custom_edition_cache.c */
#include "view_fov.h" /* port: port/linux/game/view_fov.c */
/* port: (phase N62) the sprite cull's switch */
#ifdef HALO_DREAMCAST
#include "dc_bench.h"
#endif
#ifdef HALO_DC_EFFECTS_CENSUS
#include "dc_effects_census.h"
#endif
#if defined(HALO_DC_SPRITE_CULL)
#define SPRITE_CULL 1
#elif defined(HALO_DC_SPRITE_CULL_AB)
#define SPRITE_CULL DC_AB2(DC_AB2_SPRITE_CULL)
#endif

/* ---------- constants */

enum build_sprites_internal_flags
{
	_build_sprites_valid_bit = NUMBER_OF_BUILD_SPRITES_FLAGS,
};

enum
{
	MAXIMUM_BUILD_SPRITE_GROUPS = 8,
};

enum
{
	_shader_effect_uses_nonlinear_tint_bit = 1,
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

/* ---------- macros */

/* ---------- structures */

struct build_sprite_vertex
{
	real_point3d point;
	real_point2d texture_coordinates;
	pixel32 color;
};

typedef char build_sprite_vertex_size_assert[
	sizeof(struct build_sprite_vertex) == 0x18 ? 1 : -1];

/* ---------- prototypes */

static void build_sprite_transform_origin_and_direction(
	struct build_sprite_data const *data,
	unsigned long flags,
	real_point3d const *untransformed_origin,
	real_vector3d const *untransformed_direction,
	real_point3d *transformed_origin,
	real_vector3d *transformed_direction);
static void build_sprite_compute_scale(
	struct build_sprite_data const *data,
	short mode,
	unsigned long flags,
	real_point3d const *origin,
	struct bitmap_data const *bitmap,
	real *scale);
static short build_sprite_get_group(
	struct build_sprite_data *data,
	struct bitmap_data *bitmap);
static void build_sprite_compute_basis(
	struct build_sprite_data const *data,
	short mode,
	unsigned long flags,
	real_point3d const *origin,
	real_vector3d const *transformed_direction,
	real_matrix4x3 *basis);

#ifdef HALO_DC_PROBE_N135_AB
extern int halo_dc_n135_no_submit; /* port: PROBE (phase N135, render_particles.c) */
#endif

/* ---------- globals */

boolean debug_sprites;
struct
{
	boolean initialized;
	boolean debug_flag;
	real screen_coverage;
	short big_sprite_count;
	real screen_area_scale;
	real_vector3d viewer_space_world_up;
	real_vector3d viewer_space_world_forward;
} build_sprite_globals;

typedef char build_sprite_globals_data_size_assert[
	sizeof(build_sprite_globals) == 0x28 ? 1 : -1];

/* name from the 2003 PC demo PDB and the HCEX PDB (file static char *[3]); January's three pointers
 * name the same strings in the same order, followed by the enum definition at +0xC as in the demo */
static char *global_sprite_render_orientations_enum_strings[NUMBER_OF_BUILD_SPRITE_ORIENTATIONS] =
{
	"screen facing",
	"parallel to direction",
	"perpendicular to direction",
};

struct tag_enum_definition global_sprite_render_orientations_enum =
{
	NUMBER_OF_BUILD_SPRITE_ORIENTATIONS,
	global_sprite_render_orientations_enum_strings,
	NULL,
};

real const one_over_full_circle = 1.f / (2.f*_pi);

/* ---------- public code */

void build_sprites_begin(
	struct build_sprite_data *data,
	short maximum_sprite_count,
	long bitmap_group_index,
	struct shader_effect_definition const *shader,
	unsigned long flags)
{
	match_assert("c:\\halo\\SOURCE\\render\\render_sprite.c", 335, shader);
	match_assert(
		"c:\\halo\\SOURCE\\render\\render_sprite.c",
		336,
		!TEST_FLAG(flags, _build_sprites_valid_bit));

	data->bitmap_group_index = bitmap_group_index;
	/* port: the first-person weapon's projection (view_fov.c) */
	if (TEST_FLAG(flags, _build_sprites_first_person_bit))
		viewmodel_projection_begin();
	data->flags = flags;
	data->shader = shader;
	data->group_count = 0;
	data->sprite_count = 0;
	data->maximum_sprite_count = maximum_sprite_count;
	data->centroid = *global_origin3d;
	SET_FLAG(data->flags, _build_sprites_valid_bit, TRUE);
	return;
}

void build_sprites_end(
	struct build_sprite_data *data)
{
	real one_over_sprite_count = 1.f / data->sprite_count;
	short group_index;

	match_assert(
		"c:\\halo\\SOURCE\\render\\render_sprite.c",
		358,
		TEST_FLAG(data->flags, _build_sprites_valid_bit));

	data->centroid.x *= one_over_sprite_count;
	data->centroid.y *= one_over_sprite_count;
	data->centroid.z *= one_over_sprite_count;
	matrix4x3_transform_point(&render.frustum.view_to_world, &data->centroid, &data->centroid);

	for (group_index = 0; group_index < data->group_count; group_index++)
	{
		struct build_sprite_group *group = &data->groups[group_index];

		if (group->sprite_count)
		{
			rasterizer_dynamic_vertices_unlock(group->vertex_buffer_index);
#ifdef HALO_DC_EFFECTS_CENSUS
			dc_effects_census_add(DC_EFFECTS_CENSUS_SPRITE_GROUPS, 1); /* port: DIAGNOSTIC (phase DUDP) */
#endif
			if (TEST_FLAG(data->flags, _build_sprites_screen_space_bit))
			{
				match_vassert(
					"c:\\halo\\SOURCE\\render\\render_sprite.c",
					377,
					FALSE,
					"### ERROR sprites rendered with screen geometry -- tell Bernie!!");
				rasterizer_dynamic_screen_geometry_draw(
					0,
					-NUMBER_OF_VERTICES_PER_QUADRILATERAL,
					group->vertex_buffer_index,
					2 * group->sprite_count);
			}
#ifdef HALO_DC_PROBE_N135_AB
			/* port: PROBE (phase N135: render_particles.c's window, its groups not submitted) */
			else if (halo_dc_n135_no_submit)
			{
			}
#endif
			else
			{
				unsigned long geometry_flags = FLAG(_rasterizer_geometry_viewspace_bit);

				SET_FLAG(
					geometry_flags,
					_rasterizer_geometry_first_person_bit,
					TEST_FLAG(data->flags, _build_sprites_first_person_bit));
				rasterizer_dynamic_unlit_geometry_draw(
					(struct shader const *)data->shader,
					group->bitmap,
					NULL,
					-NUMBER_OF_VERTICES_PER_QUADRILATERAL,
					group->vertex_buffer_index,
					2 * group->sprite_count,
					&data->centroid,
					geometry_flags);
			}
			rasterizer_dynamic_vertices_delete(group->vertex_buffer_index);
		}
	}

	SET_FLAG(data->flags, _build_sprites_valid_bit, FALSE);
	/* port: (view_fov.c) */
	if (TEST_FLAG(data->flags, _build_sprites_first_person_bit))
		viewmodel_projection_end();
	return;
}

void build_sprite_prepare_for_window(void)
{
	char string[512];

	if (debug_sprites)
	{
		sprintf(
			string,
			"   coverage: %.1f big sprites: %d",
			build_sprite_globals.screen_coverage,
			build_sprite_globals.big_sprite_count);
		render_debug_string(FALSE, string);
	}

	build_sprite_globals.screen_coverage = 0.f;
	build_sprite_globals.big_sprite_count = 0;
	matrix4x3_transform_normal(
		&render.frustum.world_to_view,
		global_up3d,
		&build_sprite_globals.viewer_space_world_up);
	matrix4x3_transform_normal(
		&render.frustum.world_to_view,
		global_left3d,
		&build_sprite_globals.viewer_space_world_forward);
	return;
}

real build_sprite_compute_vertex_fade(
	short fade_mode,
	real_point3d const *viewer_space_point,
	real_vector3d const *viewer_space_normal)
{
	real fade = 1.f;

	if (fade_mode)
	{
		fade = fabs(dot_product3d(viewer_space_normal, (real_vector3d const *)viewer_space_point) /
			magnitude3d((real_vector3d const *)viewer_space_point));

		if (fade_mode == 2)
			fade = 1.f - fade;
	}

	return fade;
}

#ifdef SPRITE_CULL
/* port: (phase N62, build.py --sprite-cull) a sprite's quad, its box in the
viewer's space (-z ahead), wholly behind the eye or wholly beyond an edge of
the view's projection (the box's corners' extremes, as
render_frustum_cube_view_fraction finds them, past -1 or 1 by a margin): it
covers none of the view's pixels. Not the first person's (the viewmodel's
own projection) */
static boolean build_sprite_outside_view(
	real_rectangle3d const *bounds)
{
	struct render_frustum const *frustum = &render.frustum;
	real projection_x = frustum->projection_matrix[0][0];
	real projection_offset_x = frustum->projection_matrix[2][0];
	real projection_y = frustum->projection_matrix[1][1];
	real projection_offset_y = frustum->projection_matrix[2][1];
	real const limit = 1.02f;
	real inverse_z0, inverse_z1, left, right, bottom, top;

	if (bounds->z1 >= 0.0f)
		return bounds->z0 >= 0.0f;
	inverse_z0 = -1.0f / bounds->z0;
	inverse_z1 = -1.0f / bounds->z1;
	left = MIN((bounds->z0 * projection_offset_x + bounds->x0 * projection_x) * inverse_z0,
		(bounds->z1 * projection_offset_x + bounds->x0 * projection_x) * inverse_z1);
	right = MAX((bounds->z0 * projection_offset_x + bounds->x1 * projection_x) * inverse_z0,
		(bounds->z1 * projection_offset_x + bounds->x1 * projection_x) * inverse_z1);
	bottom = MIN((bounds->z0 * projection_offset_y + bounds->y0 * projection_y) * inverse_z0,
		(bounds->z1 * projection_offset_y + bounds->y0 * projection_y) * inverse_z1);
	top = MAX((bounds->z0 * projection_offset_y + bounds->y1 * projection_y) * inverse_z0,
		(bounds->z1 * projection_offset_y + bounds->y1 * projection_y) * inverse_z1);
	return right < -limit || left > limit || top < -limit || bottom > limit;
}
#endif

void build_sprite(
	struct build_sprite_data *data,
	short mode,
	short sequence_index,
	short sprite_index,
	real_point3d const *untransformed_origin,
	real_vector3d const *untransformed_direction,
	real rotation,
	real scale,
	real_argb_color const *color,
	real fade,
	unsigned long flags)
{
	struct bitmap_group *bitmap_group = bitmap_group_get(data->bitmap_group_index);

	match_assert("c:\\halo\\SOURCE\\render\\render_sprite.c", 418, untransformed_origin);
	match_assert(
		"c:\\halo\\SOURCE\\render\\render_sprite.c",
		419,
		mode==_build_sprite_normal ||
			(untransformed_direction && magnitude_squared3d(untransformed_direction)));

	if (!color)
		color = global_real_argb_white;

	if (data->sprite_count<data->maximum_sprite_count)
	{
		if (sequence_index>=0 && sequence_index<bitmap_group->sequences.count)
		{
		struct bitmap_group_sequence *sequence = TAG_BLOCK_GET_ELEMENT(
			&bitmap_group->sequences,
			sequence_index,
			struct bitmap_group_sequence);

		if (sequence->first_bitmap_index!=NONE &&
			sprite_index>=0 && sprite_index<sequence->sprites.count)
		{
			struct bitmap_group_sprite *sprite = TAG_BLOCK_GET_ELEMENT(
				&sequence->sprites,
				sprite_index,
				struct bitmap_group_sprite);
			struct bitmap_data *bitmap;
			short group_index;

			match_vassert(
				"c:\\halo\\SOURCE\\render\\render_sprite.c",
				435,
				sprite->bitmap_index!=NONE,
				csprintf(
					temporary,
					"the bitmap group %s sequence %d sprite %d references bitmap -1 (tell matt).",
					tag_get_name(data->bitmap_group_index),
					sequence_index,
					sprite_index));

			bitmap = TAG_BLOCK_GET_ELEMENT(
				&bitmap_group->bitmaps,
				sprite->bitmap_index,
				struct bitmap_data);
			group_index = build_sprite_get_group(data, bitmap);
			if (group_index!=NONE)
			{
				struct build_sprite_group *group = &data->groups[group_index];

				if (group->sprite_count<data->maximum_sprite_count)
				{
					short vertex_index = NUMBER_OF_VERTICES_PER_QUADRILATERAL*group->sprite_count;
					real rotation_sine = 0.f;
					real rotation_cosine = 1.f;
					real_rectangle3d bounding_rectangle = *global_null_rectangle3d;
					real_point3d transformed_origin;
					real_vector3d direction;
					real_matrix4x3 basis;
					pixel32 pixel;
					real alpha;
					short vertex;

					if (rotation!=0.f)
					{
						rotation_sine = sine(rotation);
						rotation_cosine = cosine(rotation);
					}

					build_sprite_transform_origin_and_direction(
						data,
						flags,
						untransformed_origin,
						untransformed_direction,
						&transformed_origin,
						&direction);
					build_sprite_compute_basis(
						data,
						mode,
						flags,
						&transformed_origin,
						&direction,
						&basis);
					build_sprite_compute_scale(data, mode, flags, &transformed_origin, bitmap, &scale);

					if (data->shader &&
						data->shader->framebuffer_fade_mode &&
						mode!=_build_sprite_normal)
					{
						cross_product3d(&basis.forward, &basis.left, &basis.up);
						fade *= build_sprite_compute_vertex_fade(
							data->shader->framebuffer_fade_mode,
							&transformed_origin,
							&basis.up);
					}

					pixel = real_argb_color_to_pixel32(color);
					if (data->shader &&
						data->shader->framebuffer_blend_function &&
						!TEST_FLAG(
							data->shader->flags,
							_shader_effect_uses_nonlinear_tint_bit))
					{
						alpha = fade*255.f;
					}
					else
					{
						alpha = (real)(pixel>>24)*fade;
					}
					pixel = (pixel & 0x00ffffff) | ((unsigned long)(byte)alpha<<24);

					for (vertex = 0; vertex<NUMBER_OF_VERTICES_PER_QUADRILATERAL; vertex++)
					{
						real u = (((vertex>>1)^vertex)&1)
							? sprite->bounds.x1
							: sprite->bounds.x0;
						real v = (vertex&2) ? sprite->bounds.y0 : sprite->bounds.y1;
						real offset_x = u - (sprite->bounds.x0 + sprite->registration_point.x);
						real offset_y = (sprite->registration_point.y + sprite->bounds.y0) - v;
						real x = offset_x*rotation_cosine - offset_y*rotation_sine;
						real y = offset_y*rotation_cosine + offset_x*rotation_sine;

						if (TEST_FLAG(flags, _build_sprite_u_mirror_bit))
							x = -x;
						if (TEST_FLAG(flags, _build_sprite_v_mirror_bit))
							y = -y;

						if (TEST_FLAG(data->flags, _build_sprites_screen_space_bit))
						{
							struct dynamic_screen_vertex *screen_vertex =
								&((struct dynamic_screen_vertex *)group->vertices)[vertex_index];

							screen_vertex->position.x = x*scale + transformed_origin.x;
							screen_vertex->position.y = y*scale + transformed_origin.y;
							screen_vertex->texture_coordinates.x = u;
							screen_vertex->texture_coordinates.y = v;
							screen_vertex->color = pixel;
						}
						else
						{
							struct build_sprite_vertex *sprite_vertex =
								&((struct build_sprite_vertex *)group->vertices)[vertex_index];
							real_point3d point;

							point.x = (basis.forward.i*x + basis.left.i*y)*scale +
								transformed_origin.x;
							point.y = (basis.forward.j*x + basis.left.j*y)*scale +
								transformed_origin.y;
							point.z = (basis.forward.k*x + basis.left.k*y)*scale +
								transformed_origin.z;
							if (point.x<bounding_rectangle.x0)
								bounding_rectangle.x0 = point.x;
							if (point.x>bounding_rectangle.x1)
								bounding_rectangle.x1 = point.x;
							if (point.y<bounding_rectangle.y0)
								bounding_rectangle.y0 = point.y;
							if (point.y>bounding_rectangle.y1)
								bounding_rectangle.y1 = point.y;
							if (point.z<bounding_rectangle.z0)
								bounding_rectangle.z0 = point.z;
							if (point.z>bounding_rectangle.z1)
								bounding_rectangle.z1 = point.z;
							sprite_vertex->point = point;
							sprite_vertex->texture_coordinates.x = u;
							sprite_vertex->texture_coordinates.y = v;
							sprite_vertex->color = pixel;
						}
						vertex_index++;
					}

					data->centroid.x += transformed_origin.x;
					data->centroid.y += transformed_origin.y;
					data->centroid.z += transformed_origin.z;
#ifdef SPRITE_CULL
					/* port: (phase N62) a sprite off the view is not put in its group; the
					call's centroid and count, and the big sprites' count, are as today's,
					so the groups sort and drop as before */
					if (SPRITE_CULL && !TEST_FLAG(data->flags, _build_sprites_screen_space_bit) &&
						!TEST_FLAG(data->flags, _build_sprites_first_person_bit) &&
						build_sprite_outside_view(&bounding_rectangle))
					{
						real coverage = render_frustum_cube_view_fraction(&render.frustum, &bounding_rectangle);

						data->sprite_count++;
						build_sprite_globals.screen_coverage += coverage;
						if (coverage > 0.5f)
							build_sprite_globals.big_sprite_count++;
						return;
					}
#endif
					group->sprite_count++;
					data->sprite_count++;

					if (!TEST_FLAG(data->flags, _build_sprites_screen_space_bit))
					{
						real coverage = render_frustum_cube_view_fraction(&render.frustum, &bounding_rectangle);

						build_sprite_globals.screen_coverage += coverage;
						if (coverage>0.5f && build_sprite_globals.big_sprite_count++>10)
						{
							group->sprite_count--;
							data->sprite_count--;
						}

						if (debug_sprites)
						{
							struct build_sprite_vertex *vertices =
								(struct build_sprite_vertex *)group->vertices;
							real_point3d point0;
							real_point3d point1;
							real_point3d point2;
							real_point3d point3;

							matrix4x3_transform_point(
								&render.frustum.view_to_world,
								&vertices[vertex_index - 4].point,
								&point0);
							matrix4x3_transform_point(
								&render.frustum.view_to_world,
								&vertices[vertex_index - 3].point,
								&point1);
							matrix4x3_transform_point(
								&render.frustum.view_to_world,
								&vertices[vertex_index - 2].point,
								&point2);
							matrix4x3_transform_point(
								&render.frustum.view_to_world,
								&vertices[vertex_index - 1].point,
								&point3);
							rasterizer_debug_line(&point0, &point1, global_real_argb_white);
							rasterizer_debug_line(&point0, &point2, global_real_argb_white);
							rasterizer_debug_line(&point2, &point3, global_real_argb_white);
							rasterizer_debug_line(&point3, &point1, global_real_argb_white);
						}
					}
				}
			}
		}
		}
	}
	else
	{
		error(_error_silent, "build_sprite sprite count exceeded.");
	}
	return;
}

void build_sprite_rotational(
	struct build_sprite_data *data,
	unsigned long flags,
	short first_sequence_index,
	short sprite_index,
	real_point3d const *untransformed_origin,
	real_vector3d const *untransformed_axis_of_rotation,
	real rotation,
	real scale,
	real_argb_color const *color,
	real fade)
{
	real_point3d origin;
	real_vector3d axis_of_rotation;
	real const quarter_circle = _pi/2;
	real fraction;
	real angle;
	real sprite_rotation;

	match_assert("c:\\halo\\SOURCE\\render\\render_sprite.c", 646, data);
	match_assert("c:\\halo\\SOURCE\\render\\render_sprite.c", 647, untransformed_origin);
	match_assert(
		"c:\\halo\\SOURCE\\render\\render_sprite.c",
		648,
		untransformed_axis_of_rotation);

	if (!color)
		color = global_real_argb_white;

	build_sprite_transform_origin_and_direction(
		data,
		flags & FLAG(_build_sprite_rotational_viewer_space_bit),
		untransformed_origin,
		untransformed_axis_of_rotation,
		&origin,
		&axis_of_rotation);

	angle = angle_between_vectors3d(
		(real_vector3d const *)&origin,
		&axis_of_rotation) - quarter_circle;
	fraction = angle*angle/(quarter_circle*quarter_circle);
	fraction = PIN(fraction, 0.f, 1.f);
	/* port: the edge-on sprite is in the next sequence, which some Custom
	Edition bitmaps don't have; those always draw the face-on sprite */
	if (first_sequence_index+1 >= bitmap_group_get(data->bitmap_group_index)->sequences.count)
		fraction = 0.f;

	if (fraction>0.05f)
	{
		struct bitmap_group_sequence *sequence = TAG_BLOCK_GET_ELEMENT(
			&bitmap_group_get(data->bitmap_group_index)->sequences,
			first_sequence_index+1,
			struct bitmap_group_sequence);
		short sprite_count = (short)sequence->sprites.count;
		unsigned long edge_flags = FLAG(_build_sprite_viewer_space_bit);
		short edge_sprite_index;

		if (TEST_FLAG(flags, _build_sprite_rotational_sideways_rotation_animates_bit))
		{
			edge_sprite_index = (short)(fmod(
				sprite_count*one_over_full_circle*rotation + 0.5f,
				(real)sprite_count) + sprite_index);
			sprite_rotation = 0.f;
			if (angle<0.f)
				edge_sprite_index = sprite_count-sprite_index;
		}
		else
		{
			edge_sprite_index = sprite_index;
			sprite_rotation = rotation;
			if (angle<0.f)
				SET_FLAG(edge_flags, _build_sprite_u_mirror_bit, TRUE);
		}

		build_sprite(
			data,
			_build_sprite_normal,
			first_sequence_index+1,
			edge_sprite_index,
			&origin,
			NULL,
			sprite_rotation,
			scale,
			color,
			fraction*fade,
			edge_flags);
	}

	fraction = 1.f-fraction;
	if (fraction>0.05f)
	{
		struct bitmap_group_sequence *sequence = TAG_BLOCK_GET_ELEMENT(
			&bitmap_group_get(data->bitmap_group_index)->sequences,
			first_sequence_index,
			struct bitmap_group_sequence);
		short sprite_count = (short)sequence->sprites.count;

		build_sprite(
			data,
			_build_sprite_normal,
			first_sequence_index,
			(short)fmod(
				sprite_count*one_over_full_circle*rotation + 0.5f,
				(real)sprite_count),
			&origin,
			NULL,
			arctangent(
				axis_of_rotation.j,
				axis_of_rotation.i),
			scale,
			color,
			fraction*fade,
			FLAG(_build_sprite_viewer_space_bit));
	}
	return;
}

#if defined(DC_PARTICLE_NATIVE_BUILT) || defined(DC_PX_BUILT)
/* port: (phase PSK, build.py --particle-native: an internal note/) the
records particle_systems.c fills for a type, built in their order by one
loop: build_sprite_rotational's and build_sprite's work for a viewer-space
normal sprite, the same expressions (this file's flags: no contraction), the
same libm calls, with
- the colour's channels rounded by integer code: x times 255 is exact in
  33 bits; rounded half to even as rint, without the four double rint calls
  (any channel not a finite number below 2^23: the C function);
- fmod's sprite index by integer truncation (fmod(a, n) differs from a by a
  multiple of n: its truncation is trunc(a) mod n, less one where a is
  negative, not whole and the sum positive);
- the box in registers; the bitmap group looked up once a run of records;
- the colour's validity not asserted.
Any other sprite (parallel, perpendicular, screen space, the first person's,
not in viewer space) and debug sprites: build_sprite as before */

#ifdef DC_PSR_BUILT
/* port: (phase SW7's PSR, N197's probe code; build.py --psr; tier 1-2: the picture the same to under 1e-4 of a radian) a
rotational sprite's sine and cosine without the library's: the face's rotation is atan2(j, i), whose sine and cosine are
j/r and i/r (r the length of (i, j)): no arctangent, sine or cosine; the edge's by the FPU's fsca, the angle truncated to
1/65536 of a turn (up to 9.6e-5 radians). FALSE: an angle out of the integer's range (the library's then) */
#ifdef HALO_DC_PSR_CHECK
#include <stdio.h>
static void psr_check(int which, real const *given, real s, real c)
{
	static real most[2];
	static unsigned long counts[2];
	real d = fabsf(given[0] - s);

	if (fabsf(given[1] - c) > d)
		d = fabsf(given[1] - c);
	if (d > most[which])
		most[which] = d;
	if (!(++counts[which] & 4095))
		printf("psr check: %s sprites %lu most %.3g\n", which ? "face" : "edge", counts[which], (double)most[which]);
}
#endif

static __inline boolean psr_fsca(
	real radians,
	real *s,
	real *c)
{
	real turns = radians * 10430.378350470453f;
	register float sin_register __asm__("fr0");
	register float cos_register __asm__("fr1");
	long angle;

	if (!(turns > -2.0e9f && turns < 2.0e9f))
		return FALSE;
	angle = (long)turns;
	__asm__ __volatile__("lds %2,fpul\n\tfsca fpul,dr0" : "=f" (sin_register), "=f" (cos_register) : "r" (angle) : "fpul");
	*s = sin_register;
	*c = cos_register;
	return TRUE;
}
#endif

/* rint(x * 255.f) as HALO_RINT_PRODUCT makes it; FALSE: not taken */
static __inline boolean psk_rint255(
	real x,
	long *result)
{
	union { real f; unsigned long u; } bits;
	unsigned long product, q;
	long exponent, shift;

	bits.f = x;
	exponent = (long)((bits.u >> 23) & 0xff);
	if (exponent == 0)
	{
		/* (zero or a denormal: |x| x 255 under 2^-118) */
		*result = 0;
		return TRUE;
	}
	shift = 150 - exponent;
	if (shift < 1)
		return FALSE;
	product = ((bits.u & 0x7fffff) | 0x800000) * 255u;
	if (shift >= 33)
	{
		q = 0;
	}
	else if (shift == 32)
	{
		q = product > 0x80000000u ? 1 : 0;
	}
	else
	{
		unsigned long rest = product & ((1u << shift) - 1);
		unsigned long half = 1u << (shift - 1);

		q = product >> shift;
		if (rest > half || (rest == half && (q & 1)))
			q++;
	}
	*result = (bits.u & 0x80000000u) ? -(long)q : (long)q;
	return TRUE;
}

static __inline pixel32 psk_color_to_pixel32(
	real_argb_color const *color)
{
	long alpha, red, green, blue;

	if (psk_rint255(color->blue, &blue) && psk_rint255(color->green, &green) &&
		psk_rint255(color->red, &red) && psk_rint255(color->alpha, &alpha))
	{
		return (pixel32)(blue | (green << 8) | (red << 16) | (alpha << 24));
	}
	return real_argb_color_to_pixel32(color);
}
#endif

#ifdef DC_PARTICLE_NATIVE_BUILT
/* (short)(fmod(a, count) + add); FALSE: not taken (fmod's) */
static __inline boolean psk_sprite_index(
	real a,
	short count,
	short add,
	short *result)
{
	long whole, index;

	if (count <= 0 || !(a > -1073741824.f && a < 1073741824.f))
		return FALSE;
	whole = (long)a;
	index = whole % count + add;
	if (a < 0.f && (real)whole != a && index > 0)
		index--;
	*result = (short)index;
	return TRUE;
}

/* build_sprite for a normal sprite in viewer space (flags: its
_build_sprite_viewer_space_bit set), bitmap_group the data's */
static void psk_sprite(
	struct build_sprite_data *data,
	struct bitmap_group *bitmap_group,
	short sequence_index,
	short sprite_index,
	real_point3d const *origin,
	real rotation,
	real scale,
	real_argb_color const *color,
	real fade,
	unsigned long flags
#ifdef DC_PSR_BUILT
	, real const *given_sine_cosine /* (PSR: the rotation's sine and cosine, given; NULL: from rotation) */
#endif
	)
{
	if (data->sprite_count<data->maximum_sprite_count)
	{
		if (sequence_index>=0 && sequence_index<bitmap_group->sequences.count)
		{
		struct bitmap_group_sequence *sequence = TAG_BLOCK_GET_ELEMENT(
			&bitmap_group->sequences,
			sequence_index,
			struct bitmap_group_sequence);

		if (sequence->first_bitmap_index!=NONE &&
			sprite_index>=0 && sprite_index<sequence->sprites.count)
		{
			struct bitmap_group_sprite *sprite = TAG_BLOCK_GET_ELEMENT(
				&sequence->sprites,
				sprite_index,
				struct bitmap_group_sprite);
			struct bitmap_data *bitmap;
			short group_index;

			match_vassert(
				"c:\\halo\\SOURCE\\render\\render_sprite.c",
				435,
				sprite->bitmap_index!=NONE,
				csprintf(
					temporary,
					"the bitmap group %s sequence %d sprite %d references bitmap -1 (tell matt).",
					tag_get_name(data->bitmap_group_index),
					sequence_index,
					sprite_index));

			bitmap = TAG_BLOCK_GET_ELEMENT(
				&bitmap_group->bitmaps,
				sprite->bitmap_index,
				struct bitmap_data);
			group_index = build_sprite_get_group(data, bitmap);
			if (group_index!=NONE)
			{
				struct build_sprite_group *group = &data->groups[group_index];

				if (group->sprite_count<data->maximum_sprite_count)
				{
					short vertex_index = NUMBER_OF_VERTICES_PER_QUADRILATERAL*group->sprite_count;
					struct build_sprite_vertex *sprite_vertex =
						&((struct build_sprite_vertex *)group->vertices)[vertex_index];
					real rotation_sine = 0.f;
					real rotation_cosine = 1.f;
					real x0 = global_null_rectangle3d->x0, x1 = global_null_rectangle3d->x1;
					real y0 = global_null_rectangle3d->y0, y1 = global_null_rectangle3d->y1;
					real z0 = global_null_rectangle3d->z0, z1 = global_null_rectangle3d->z1;
					real_rectangle3d bounding_rectangle;
					real origin_x = origin->x, origin_y = origin->y, origin_z = origin->z;
					real bounds_x0 = sprite->bounds.x0, bounds_x1 = sprite->bounds.x1;
					real bounds_y0 = sprite->bounds.y0, bounds_y1 = sprite->bounds.y1;
					real registration_x = sprite->registration_point.x;
					real registration_y = sprite->registration_point.y;
					pixel32 pixel;
					real alpha;
					short vertex;

#ifdef DC_PSR_BUILT
					if (given_sine_cosine)
					{
						rotation_sine = given_sine_cosine[0];
						rotation_cosine = given_sine_cosine[1];
					}
					else
#endif
					if (rotation!=0.f)
					{
						rotation_sine = sine(rotation);
						rotation_cosine = cosine(rotation);
					}

					/* (build_sprite_compute_scale: normal mode, not screen space) */
					if (scale == 0.f)
						scale = -(origin_z / render.frustum.projection_world_to_screen.i);
					scale = bitmap->width * scale;

					pixel = psk_color_to_pixel32(color);
					if (data->shader &&
						data->shader->framebuffer_blend_function &&
						!TEST_FLAG(
							data->shader->flags,
							_shader_effect_uses_nonlinear_tint_bit))
					{
						alpha = fade*255.f;
					}
					else
					{
						alpha = (real)(pixel>>24)*fade;
					}
					pixel = (pixel & 0x00ffffff) | ((unsigned long)(byte)alpha<<24);

					for (vertex = 0; vertex<NUMBER_OF_VERTICES_PER_QUADRILATERAL; vertex++)
					{
						real u = (((vertex>>1)^vertex)&1)
							? bounds_x1
							: bounds_x0;
						real v = (vertex&2) ? bounds_y0 : bounds_y1;
						real offset_x = u - (bounds_x0 + registration_x);
						real offset_y = (registration_y + bounds_y0) - v;
						real x = offset_x*rotation_cosine - offset_y*rotation_sine;
						real y = offset_y*rotation_cosine + offset_x*rotation_sine;
						real_point3d point;

						if (TEST_FLAG(flags, _build_sprite_u_mirror_bit))
							x = -x;
						if (TEST_FLAG(flags, _build_sprite_v_mirror_bit))
							y = -y;

						/* (the normal basis: forward (1, 0, 0), left (0, 1, 0)) */
						point.x = (1.f*x + 0.f*y)*scale + origin_x;
						point.y = (0.f*x + 1.f*y)*scale + origin_y;
						point.z = (0.f*x + 0.f*y)*scale + origin_z;
						if (point.x<x0)
							x0 = point.x;
						if (point.x>x1)
							x1 = point.x;
						if (point.y<y0)
							y0 = point.y;
						if (point.y>y1)
							y1 = point.y;
						if (point.z<z0)
							z0 = point.z;
						if (point.z>z1)
							z1 = point.z;
						sprite_vertex->point = point;
						sprite_vertex->texture_coordinates.x = u;
						sprite_vertex->texture_coordinates.y = v;
						sprite_vertex->color = pixel;
						sprite_vertex++;
					}
					bounding_rectangle.x0 = x0;
					bounding_rectangle.x1 = x1;
					bounding_rectangle.y0 = y0;
					bounding_rectangle.y1 = y1;
					bounding_rectangle.z0 = z0;
					bounding_rectangle.z1 = z1;

					data->centroid.x += origin_x;
					data->centroid.y += origin_y;
					data->centroid.z += origin_z;
#ifdef SPRITE_CULL
					if (SPRITE_CULL && build_sprite_outside_view(&bounding_rectangle))
					{
						real coverage = render_frustum_cube_view_fraction(&render.frustum, &bounding_rectangle);

						data->sprite_count++;
						build_sprite_globals.screen_coverage += coverage;
						if (coverage > 0.5f)
							build_sprite_globals.big_sprite_count++;
						return;
					}
#endif
					group->sprite_count++;
					data->sprite_count++;
					{
						real coverage = render_frustum_cube_view_fraction(&render.frustum, &bounding_rectangle);

						build_sprite_globals.screen_coverage += coverage;
						if (coverage>0.5f && build_sprite_globals.big_sprite_count++>10)
						{
							group->sprite_count--;
							data->sprite_count--;
						}
					}
				}
			}
		}
		}
	}
	else
	{
		error(_error_silent, "build_sprite sprite count exceeded.");
	}
	return;
}

/* build_sprite_rotational, viewer space */
static void psk_rotational(
	struct build_sprite_data *data,
	struct bitmap_group *bitmap_group,
	struct build_sprite_record const *record)
{
	real_point3d origin = record->origin;
	real_vector3d axis_of_rotation = record->axis;
	unsigned long flags = (unsigned long)record->flags;
	short first_sequence_index = record->sequence_index;
	short sprite_index = record->sprite_index;
	real rotation = record->rotation;
	real const quarter_circle = _pi/2;
	real fraction;
	real angle;
	real sprite_rotation;

	angle = angle_between_vectors3d(
		(real_vector3d const *)&origin,
		&axis_of_rotation) - quarter_circle;
	fraction = angle*angle/(quarter_circle*quarter_circle);
	fraction = PIN(fraction, 0.f, 1.f);
	if (first_sequence_index+1 >= bitmap_group->sequences.count)
		fraction = 0.f;

	if (fraction>0.05f)
	{
		struct bitmap_group_sequence *sequence = TAG_BLOCK_GET_ELEMENT(
			&bitmap_group->sequences,
			first_sequence_index+1,
			struct bitmap_group_sequence);
		short sprite_count = (short)sequence->sprites.count;
		unsigned long edge_flags = FLAG(_build_sprite_viewer_space_bit);
		short edge_sprite_index;

		if (TEST_FLAG(flags, _build_sprite_rotational_sideways_rotation_animates_bit))
		{
			real a = sprite_count*one_over_full_circle*rotation + 0.5f;

			if (!psk_sprite_index(a, sprite_count, sprite_index, &edge_sprite_index))
				edge_sprite_index = (short)(fmod(a, (real)sprite_count) + sprite_index);
			sprite_rotation = 0.f;
			if (angle<0.f)
				edge_sprite_index = sprite_count-sprite_index;
		}
		else
		{
			edge_sprite_index = sprite_index;
			sprite_rotation = rotation;
			if (angle<0.f)
				SET_FLAG(edge_flags, _build_sprite_u_mirror_bit, TRUE);
		}

#ifdef DC_PSR_BUILT
		real psr_edge_sc[2];
		real const *psr_edge = NULL;

		if (DC_PSR && sprite_rotation != 0.f && psr_fsca(sprite_rotation, &psr_edge_sc[0], &psr_edge_sc[1]))
		{
			psr_edge = psr_edge_sc;
#ifdef HALO_DC_PSR_CHECK
			psr_check(0, psr_edge_sc, sine(sprite_rotation), cosine(sprite_rotation));
#endif
		}
#endif
		psk_sprite(
			data,
			bitmap_group,
			first_sequence_index+1,
			edge_sprite_index,
			&origin,
			sprite_rotation,
			record->scale,
			&record->color,
			fraction*record->fade,
			edge_flags
#ifdef DC_PSR_BUILT
			, psr_edge
#endif
			);
	}

	fraction = 1.f-fraction;
	if (fraction>0.05f)
	{
		struct bitmap_group_sequence *sequence = TAG_BLOCK_GET_ELEMENT(
			&bitmap_group->sequences,
			first_sequence_index,
			struct bitmap_group_sequence);
		short sprite_count = (short)sequence->sprites.count;
		real a = sprite_count*one_over_full_circle*rotation + 0.5f;
		short face_sprite_index;

		if (!psk_sprite_index(a, sprite_count, 0, &face_sprite_index))
			face_sprite_index = (short)fmod(a, (real)sprite_count);
#ifdef DC_PSR_BUILT
		/* (PSR: sin and cos of atan2(j, i) are j/r and i/r, r the length of (i, j)) */
		real psr_face_sc[2];
		real psr_r2 = axis_of_rotation.i*axis_of_rotation.i + axis_of_rotation.j*axis_of_rotation.j;

		if (DC_PSR && psr_r2 > 0.f)
		{
			real psr_inverse = 1.f / square_root(psr_r2);

			psr_face_sc[0] = axis_of_rotation.j*psr_inverse;
			psr_face_sc[1] = axis_of_rotation.i*psr_inverse;
#ifdef HALO_DC_PSR_CHECK
			{
				real psr_rotation = arctangent(axis_of_rotation.j, axis_of_rotation.i);

				psr_check(1, psr_face_sc, sine(psr_rotation), cosine(psr_rotation));
			}
#endif
			psk_sprite(data, bitmap_group, first_sequence_index, face_sprite_index, &origin, 1.f, record->scale,
				&record->color, fraction*record->fade, FLAG(_build_sprite_viewer_space_bit), psr_face_sc);
		}
		else
#endif
		psk_sprite(
			data,
			bitmap_group,
			first_sequence_index,
			face_sprite_index,
			&origin,
			arctangent(
				axis_of_rotation.j,
				axis_of_rotation.i),
			record->scale,
			&record->color,
			fraction*record->fade,
			FLAG(_build_sprite_viewer_space_bit)
#ifdef DC_PSR_BUILT
			, NULL
#endif
			);
	}
	return;
}

/* the record as build_sprite_rotational or build_sprite would have built it */
static void psk_record_c(
	struct build_sprite_record const *record)
{
	if (record->mode == BUILD_SPRITE_RECORD_ROTATIONAL)
	{
		build_sprite_rotational(record->data, (unsigned long)record->flags, record->sequence_index,
			record->sprite_index, &record->origin, &record->axis, record->rotation, record->scale, &record->color,
			record->fade);
	}
	else
	{
		build_sprite(record->data, record->mode, record->sequence_index, record->sprite_index, &record->origin,
			&record->axis, record->rotation, record->scale, &record->color, record->fade,
			(unsigned long)record->flags);
	}
}

static __inline boolean psk_record_native(
	struct build_sprite_record const *record)
{
	struct build_sprite_data const *data = record->data;

	if (debug_sprites ||
		TEST_FLAG(data->flags, _build_sprites_screen_space_bit) ||
		TEST_FLAG(data->flags, _build_sprites_first_person_bit))
	{
		return FALSE;
	}
	if (record->mode == BUILD_SPRITE_RECORD_ROTATIONAL)
		return TEST_FLAG(record->flags, _build_sprite_rotational_viewer_space_bit);
	return record->mode == _build_sprite_normal && TEST_FLAG(record->flags, _build_sprite_viewer_space_bit);
}

static void psk_record(
	struct build_sprite_record const *record,
	struct bitmap_group *bitmap_group)
{
	if (record->mode == BUILD_SPRITE_RECORD_ROTATIONAL)
	{
		psk_rotational(record->data, bitmap_group, record);
	}
	else
	{
		psk_sprite(record->data, bitmap_group, record->sequence_index, record->sprite_index, &record->origin,
			record->rotation, record->scale, &record->color, record->fade, (unsigned long)record->flags
#ifdef DC_PSR_BUILT
			, NULL
#endif
			);
	}
}

#ifdef HALO_DC_PARTICLE_NATIVE_CHECK
/* (--particle-native-check) a record built by C, what it left kept, its
counts put back, built by the loop, the two compared: the data's counts and
centroid, each group's count and its new vertices, the coverage's sum and
the big sprites' count */
enum
{
	PSK_CHECK_VERTICES = 2 * NUMBER_OF_VERTICES_PER_QUADRILATERAL,
};

static struct
{
	unsigned long records, sprites, differences;
} psk_check;

struct psk_state
{
	short sprite_count;
	real_point3d centroid;
	short group_count;
	short group_sprite_counts[8];
	struct build_sprite_vertex vertices[8][PSK_CHECK_VERTICES];
	real screen_coverage;
	short big_sprite_count;
};

static void psk_state_get(
	struct build_sprite_data const *data,
	short const *first_counts,
	struct psk_state *state)
{
	short group_index;

	memset(state, 0, sizeof(*state));
	state->sprite_count = data->sprite_count;
	state->centroid = data->centroid;
	state->group_count = data->group_count;
	for (group_index = 0; group_index < data->group_count; group_index++)
	{
		struct build_sprite_group const *group = &data->groups[group_index];
		short first = first_counts ? first_counts[group_index] : group->sprite_count;
		short count = group->sprite_count - first;

		state->group_sprite_counts[group_index] = group->sprite_count;
		if (first_counts && group->vertices && count > 0)
		{
			if (count > PSK_CHECK_VERTICES / NUMBER_OF_VERTICES_PER_QUADRILATERAL)
				count = PSK_CHECK_VERTICES / NUMBER_OF_VERTICES_PER_QUADRILATERAL;
			memcpy(state->vertices[group_index],
				&((struct build_sprite_vertex const *)group->vertices)[NUMBER_OF_VERTICES_PER_QUADRILATERAL * first],
				sizeof(struct build_sprite_vertex) * NUMBER_OF_VERTICES_PER_QUADRILATERAL * count);
		}
	}
	state->screen_coverage = build_sprite_globals.screen_coverage;
	state->big_sprite_count = build_sprite_globals.big_sprite_count;
}

static void psk_check_record(
	struct build_sprite_record const *record,
	struct bitmap_group *bitmap_group)
{
	struct build_sprite_data *data = record->data;
	static struct psk_state before, by_c, by_loop;
	short group_index;

	psk_state_get(data, NULL, &before);
	psk_record_c(record);
	psk_state_get(data, before.group_sprite_counts, &by_c);
	/* (put back: the groups C made stay, empty, found again by their bitmaps) */
	data->sprite_count = before.sprite_count;
	data->centroid = before.centroid;
	for (group_index = 0; group_index < data->group_count; group_index++)
		data->groups[group_index].sprite_count = group_index < before.group_count ?
			before.group_sprite_counts[group_index] : 0;
	build_sprite_globals.screen_coverage = before.screen_coverage;
	build_sprite_globals.big_sprite_count = before.big_sprite_count;
	psk_record(record, bitmap_group);
	psk_state_get(data, before.group_sprite_counts, &by_loop);
	psk_check.records++;
	psk_check.sprites += (unsigned long)(by_c.sprite_count - before.sprite_count);
	if (memcmp(&by_c, &by_loop, sizeof(by_c)))
	{
		if (psk_check.differences++ < 8)
		{
			printf("particle native: DIFFERENCE in a record (mode %d, sequence %d, sprite %d, rotation %f, scale %f): "
				"sprites %d / %d, centroid %f / %f, groups %d / %d, big %d / %d\n", record->mode,
				record->sequence_index, record->sprite_index, record->rotation, record->scale, by_c.sprite_count,
				by_loop.sprite_count, by_c.centroid.z, by_loop.centroid.z, by_c.group_count, by_loop.group_count,
				by_c.big_sprite_count, by_loop.big_sprite_count);
		}
	}
	if (psk_check.records % 2000 == 0)
		printf("particle native check: %lu records, %lu sprites compared, %lu differences\n", psk_check.records,
			psk_check.sprites, psk_check.differences);
}
#endif

void build_sprite_records(
	struct build_sprite_record const *records,
	short count)
{
	long bitmap_group_index = NONE;
	struct bitmap_group *bitmap_group = NULL;
	short index;

	for (index = 0; index < count; index++)
	{
		struct build_sprite_record const *record = &records[index];

		if (!psk_record_native(record))
		{
			psk_record_c(record);
			continue;
		}
		if (record->data->bitmap_group_index != bitmap_group_index)
		{
			bitmap_group_index = record->data->bitmap_group_index;
			bitmap_group = bitmap_group_get(bitmap_group_index);
		}
#ifdef HALO_DC_PARTICLE_NATIVE_CHECK
		psk_check_record(record, bitmap_group);
#else
		psk_record(record, bitmap_group);
#endif
	}
	return;
}
#endif

#ifdef DC_PX_BUILT
/* port: (phase PX, build.py --px-particles: an internal note) a
particle's normal sprite in world space as build_sprite builds it, in two
parts:
- what no view changes, once a frame at the particle's first build
  (build_sprite_px_make): the sprite's look-ups, the rotation's sine and
  cosine, the four corners' offsets rotated and mirrored, the colour
  (psk_color_to_pixel32, exact) and its alpha by the fade;
- each view's (build_sprite_px): the origin into the view, the scale, the
  corners, their box, the centroid, and D40's cull and the big-sprite rule
  from one set of the box's projections (build_sprite_outside_view's and
  render_frustum_cube_view_fraction's, which are the same products).
The same expressions (this file's flags: no contraction): build_sprite's
vertices, counts, centroid and coverage (the first person's groups not
culled, as build_sprite's). Not for screen space or debug sprites (the
caller's choice) */

void build_sprite_px_make(
	struct build_sprite_data const *data,
	struct build_sprite_px *px,
	short sequence_index,
	short sprite_index,
	real rotation,
	real_argb_color const *color,
	real fade,
	unsigned long flags)
{
	struct bitmap_group *bitmap_group = bitmap_group_get(data->bitmap_group_index);

	px->bitmap = NULL;
	if (sequence_index>=0 && sequence_index<bitmap_group->sequences.count)
	{
		struct bitmap_group_sequence *sequence = TAG_BLOCK_GET_ELEMENT(
			&bitmap_group->sequences,
			sequence_index,
			struct bitmap_group_sequence);

		if (sequence->first_bitmap_index!=NONE &&
			sprite_index>=0 && sprite_index<sequence->sprites.count)
		{
			struct bitmap_group_sprite *sprite = TAG_BLOCK_GET_ELEMENT(
				&sequence->sprites,
				sprite_index,
				struct bitmap_group_sprite);
			real rotation_sine = 0.f;
			real rotation_cosine = 1.f;
			real bounds_x0 = sprite->bounds.x0, bounds_x1 = sprite->bounds.x1;
			real bounds_y0 = sprite->bounds.y0, bounds_y1 = sprite->bounds.y1;
			real registration_x = sprite->registration_point.x;
			real registration_y = sprite->registration_point.y;
			pixel32 pixel;
			real alpha;
			short vertex;

			match_vassert(
				"c:\\halo\\SOURCE\\render\\render_sprite.c",
				435,
				sprite->bitmap_index!=NONE,
				csprintf(
					temporary,
					"the bitmap group %s sequence %d sprite %d references bitmap -1 (tell matt).",
					tag_get_name(data->bitmap_group_index),
					sequence_index,
					sprite_index));

			px->bitmap = TAG_BLOCK_GET_ELEMENT(
				&bitmap_group->bitmaps,
				sprite->bitmap_index,
				struct bitmap_data);
			px->bounds_x0 = bounds_x0;
			px->bounds_x1 = bounds_x1;
			px->bounds_y0 = bounds_y0;
			px->bounds_y1 = bounds_y1;

			if (rotation!=0.f)
			{
				rotation_sine = sine(rotation);
				rotation_cosine = cosine(rotation);
			}

			pixel = psk_color_to_pixel32(color ? color : global_real_argb_white);
			if (data->shader &&
				data->shader->framebuffer_blend_function &&
				!TEST_FLAG(
					data->shader->flags,
					_shader_effect_uses_nonlinear_tint_bit))
			{
				alpha = fade*255.f;
			}
			else
			{
				alpha = (real)(pixel>>24)*fade;
			}
			px->pixel = (pixel & 0x00ffffff) | ((unsigned long)(byte)alpha<<24);

			for (vertex = 0; vertex<NUMBER_OF_VERTICES_PER_QUADRILATERAL; vertex++)
			{
				real u = (((vertex>>1)^vertex)&1)
					? bounds_x1
					: bounds_x0;
				real v = (vertex&2) ? bounds_y0 : bounds_y1;
				real offset_x = u - (bounds_x0 + registration_x);
				real offset_y = (registration_y + bounds_y0) - v;
				real x = offset_x*rotation_cosine - offset_y*rotation_sine;
				real y = offset_y*rotation_cosine + offset_x*rotation_sine;

				if (TEST_FLAG(flags, _build_sprite_u_mirror_bit))
					x = -x;
				if (TEST_FLAG(flags, _build_sprite_v_mirror_bit))
					y = -y;
				px->corner_x[vertex] = x;
				px->corner_y[vertex] = y;
			}
		}
	}
	return;
}

/* build_sprite_outside_view (D40's cull, its limit) and
render_frustum_cube_view_fraction of the same box: the extremes of the box's
corners' projections are the same products in both (-1 / z is -(1 / z)) */
static __inline void build_sprite_px_view_box(
	real_rectangle3d const *bounds,
	boolean *outside,
	real *coverage)
{
	struct render_frustum const *frustum = &render.frustum;
	real projection_x = frustum->projection_matrix[0][0];
	real projection_offset_x = frustum->projection_matrix[2][0];
	real projection_y = frustum->projection_matrix[1][1];
	real projection_offset_y = frustum->projection_matrix[2][1];
	real const limit = 1.02f;
	real inverse_z0, inverse_z1, left, right, bottom, top, fraction;

	if (bounds->z1 >= 0.0f)
	{
		*outside = bounds->z0 >= 0.0f;
		*coverage = bounds->z0 >= 0.0f ? 0.0f : 1.0f;
		return;
	}
	inverse_z0 = -1.0f / bounds->z0;
	inverse_z1 = bounds->z1 == bounds->z0 ? inverse_z0 : -1.0f / bounds->z1;
	left = MIN((bounds->z0 * projection_offset_x + bounds->x0 * projection_x) * inverse_z0,
		(bounds->z1 * projection_offset_x + bounds->x0 * projection_x) * inverse_z1);
	right = MAX((bounds->z0 * projection_offset_x + bounds->x1 * projection_x) * inverse_z0,
		(bounds->z1 * projection_offset_x + bounds->x1 * projection_x) * inverse_z1);
	bottom = MIN((bounds->z0 * projection_offset_y + bounds->y0 * projection_y) * inverse_z0,
		(bounds->z1 * projection_offset_y + bounds->y0 * projection_y) * inverse_z1);
	top = MAX((bounds->z0 * projection_offset_y + bounds->y1 * projection_y) * inverse_z0,
		(bounds->z1 * projection_offset_y + bounds->y1 * projection_y) * inverse_z1);
	*outside = right < -limit || left > limit || top < -limit || bottom > limit;
	fraction = (MIN(right, 1.0f) - MAX(left, -1.0f)) * (MIN(top, 1.0f) - MAX(bottom, -1.0f)) * 0.25f;
	if (!(fraction > 0.0f))
		fraction = 0.0f;
	*coverage = fraction;
}

void build_sprite_px(
	struct build_sprite_data *data,
	struct build_sprite_px const *px,
	real_point3d const *untransformed_origin,
	real scale)
{
	if (data->sprite_count<data->maximum_sprite_count)
	{
		short group_index;

		if (!px->bitmap)
			return;
		group_index = build_sprite_get_group(data, px->bitmap);
		if (group_index!=NONE)
		{
			struct build_sprite_group *group = &data->groups[group_index];

			if (group->sprite_count<data->maximum_sprite_count)
			{
				struct build_sprite_vertex *sprite_vertex =
					&((struct build_sprite_vertex *)group->vertices)[NUMBER_OF_VERTICES_PER_QUADRILATERAL*group->sprite_count];
				real x0 = global_null_rectangle3d->x0, x1 = global_null_rectangle3d->x1;
				real y0 = global_null_rectangle3d->y0, y1 = global_null_rectangle3d->y1;
				real z0 = global_null_rectangle3d->z0, z1 = global_null_rectangle3d->z1;
				real_rectangle3d bounding_rectangle;
				real_point3d origin;
				pixel32 pixel = px->pixel;
				boolean outside;
				real coverage;
				short vertex;

				matrix4x3_transform_point(&render.frustum.world_to_view, untransformed_origin, &origin);
				/* (build_sprite_compute_scale: normal mode, not screen space) */
				if (scale == 0.f)
					scale = -(origin.z / render.frustum.projection_world_to_screen.i);
				scale = px->bitmap->width * scale;

				for (vertex = 0; vertex<NUMBER_OF_VERTICES_PER_QUADRILATERAL; vertex++)
				{
					real x = px->corner_x[vertex];
					real y = px->corner_y[vertex];
					real_point3d point;

					/* (the normal basis: forward (1, 0, 0), left (0, 1, 0)) */
					point.x = (1.f*x + 0.f*y)*scale + origin.x;
					point.y = (0.f*x + 1.f*y)*scale + origin.y;
					point.z = (0.f*x + 0.f*y)*scale + origin.z;
					if (point.x<x0)
						x0 = point.x;
					if (point.x>x1)
						x1 = point.x;
					if (point.y<y0)
						y0 = point.y;
					if (point.y>y1)
						y1 = point.y;
					if (point.z<z0)
						z0 = point.z;
					if (point.z>z1)
						z1 = point.z;
					sprite_vertex->point = point;
					sprite_vertex->texture_coordinates.x = (((vertex>>1)^vertex)&1) ? px->bounds_x1 : px->bounds_x0;
					sprite_vertex->texture_coordinates.y = (vertex&2) ? px->bounds_y0 : px->bounds_y1;
					sprite_vertex->color = pixel;
					sprite_vertex++;
				}
				bounding_rectangle.x0 = x0;
				bounding_rectangle.x1 = x1;
				bounding_rectangle.y0 = y0;
				bounding_rectangle.y1 = y1;
				bounding_rectangle.z0 = z0;
				bounding_rectangle.z1 = z1;

				data->centroid.x += origin.x;
				data->centroid.y += origin.y;
				data->centroid.z += origin.z;
				build_sprite_px_view_box(&bounding_rectangle, &outside, &coverage);
#ifdef SPRITE_CULL
				if (SPRITE_CULL && outside && !TEST_FLAG(data->flags, _build_sprites_first_person_bit))
				{
					data->sprite_count++;
					build_sprite_globals.screen_coverage += coverage;
					if (coverage > 0.5f)
						build_sprite_globals.big_sprite_count++;
					return;
				}
#endif
				group->sprite_count++;
				data->sprite_count++;
				build_sprite_globals.screen_coverage += coverage;
				if (coverage>0.5f && build_sprite_globals.big_sprite_count++>10)
				{
					group->sprite_count--;
					data->sprite_count--;
				}
			}
		}
	}
	else
	{
		error(_error_silent, "build_sprite sprite count exceeded.");
	}
	return;
}

#ifdef HALO_DC_PX_CHECK
/* (--px-particles-check) a sprite built by build_sprite as before (its
origin found as before), what it left kept, the counts put back, built by
build_sprite_px, the two compared: the data's counts and centroid, each
group's count and the sprite's vertices, the coverage's sum and the big
sprites' count */
static struct
{
	unsigned long sprites, differences;
} px_check;

struct px_state
{
	short sprite_count;
	real_point3d centroid;
	short group_count;
	short group_sprite_counts[MAXIMUM_BUILD_SPRITE_GROUPS];
	struct build_sprite_vertex vertices[MAXIMUM_BUILD_SPRITE_GROUPS][NUMBER_OF_VERTICES_PER_QUADRILATERAL];
	real screen_coverage;
	short big_sprite_count;
};

static void px_state_get(
	struct build_sprite_data const *data,
	short const *first_counts,
	struct px_state *state)
{
	short group_index;

	memset(state, 0, sizeof(*state));
	state->sprite_count = data->sprite_count;
	state->centroid = data->centroid;
	state->group_count = data->group_count;
	for (group_index = 0; group_index < data->group_count; group_index++)
	{
		struct build_sprite_group const *group = &data->groups[group_index];
		short first = first_counts ? first_counts[group_index] : group->sprite_count;

		state->group_sprite_counts[group_index] = group->sprite_count;
		if (first_counts && group->vertices && group->sprite_count > first)
		{
			memcpy(state->vertices[group_index],
				&((struct build_sprite_vertex const *)group->vertices)[NUMBER_OF_VERTICES_PER_QUADRILATERAL * first],
				sizeof(state->vertices[group_index]));
		}
	}
	state->screen_coverage = build_sprite_globals.screen_coverage;
	state->big_sprite_count = build_sprite_globals.big_sprite_count;
}

void build_sprite_px_check(
	struct build_sprite_data *data,
	struct build_sprite_px const *px,
	real_point3d const *px_origin,
	short sequence_index,
	short sprite_index,
	real_point3d const *origin,
	real_vector3d const *direction,
	real rotation,
	real scale,
	real_argb_color const *color,
	real fade,
	unsigned long flags)
{
	static struct px_state before, by_c, by_px;
	short group_index;

	px_state_get(data, NULL, &before);
	build_sprite(data, _build_sprite_normal, sequence_index, sprite_index, origin, direction, rotation, scale, color,
		fade, flags);
	px_state_get(data, before.group_sprite_counts, &by_c);
	data->sprite_count = before.sprite_count;
	data->centroid = before.centroid;
	for (group_index = 0; group_index < data->group_count; group_index++)
		data->groups[group_index].sprite_count = group_index < before.group_count ?
			before.group_sprite_counts[group_index] : 0;
	build_sprite_globals.screen_coverage = before.screen_coverage;
	build_sprite_globals.big_sprite_count = before.big_sprite_count;
	build_sprite_px(data, px, px_origin, scale);
	px_state_get(data, before.group_sprite_counts, &by_px);
	px_check.sprites++;
	if (memcmp(&by_c, &by_px, sizeof(by_c)))
	{
		if (px_check.differences++ < 8)
		{
			printf("px particles: DIFFERENCE in a sprite (sequence %d, sprite %d, rotation %f, scale %f): sprites %d / %d, "
				"centroid %f / %f, groups %d / %d, big %d / %d, coverage %f / %f\n", sequence_index, sprite_index,
				rotation, scale, by_c.sprite_count, by_px.sprite_count, by_c.centroid.z, by_px.centroid.z,
				by_c.group_count, by_px.group_count, by_c.big_sprite_count, by_px.big_sprite_count,
				by_c.screen_coverage, by_px.screen_coverage);
		}
	}
	if (px_check.sprites % 2000 == 0)
		printf("px particles check: %lu sprites compared, %lu differences\n", px_check.sprites, px_check.differences);
}
#endif
#endif

/* ---------- private code */

static void build_sprite_transform_origin_and_direction(
	struct build_sprite_data const *data,
	unsigned long flags,
	real_point3d const *untransformed_origin,
	real_vector3d const *untransformed_direction,
	real_point3d *transformed_origin,
	real_vector3d *transformed_direction)
{
	match_assert("c:\\halo\\SOURCE\\render\\render_sprite.c", 74, data);
	match_assert("c:\\halo\\SOURCE\\render\\render_sprite.c", 75, untransformed_origin);
	match_assert("c:\\halo\\SOURCE\\render\\render_sprite.c", 76, transformed_origin);
	match_assert("c:\\halo\\SOURCE\\render\\render_sprite.c", 77, transformed_direction);

	if (TEST_FLAG(data->flags, _build_sprites_screen_space_bit))
	{
		real_vector3d unused_view_vector;

		render_camera_screen_to_view(
			&render.camera,
			&render.frustum,
			(real_point2d const *)untransformed_origin,
			&unused_view_vector);
		match_assert("c:\\halo\\SOURCE\\render\\render_sprite.c", 84, !untransformed_direction);
	}
	else if (TEST_FLAG(flags, _build_sprite_viewer_space_bit))
	{
		*transformed_origin = *untransformed_origin;
		if (untransformed_direction)
			*transformed_direction = *untransformed_direction;
	}
	else
	{
		matrix4x3_transform_point(
			&render.frustum.world_to_view,
			untransformed_origin,
			transformed_origin);
		if (untransformed_direction)
			matrix4x3_transform_normal(
				&render.frustum.world_to_view,
				untransformed_direction,
				transformed_direction);
	}
	return;
}

static void build_sprite_compute_scale(
	struct build_sprite_data const *data,
	short mode,
	unsigned long flags,
	real_point3d const *origin,
	struct bitmap_data const *bitmap,
	real *scale)
{
	if (TEST_FLAG(data->flags, _build_sprites_screen_space_bit))
	{
		if (*scale == 0.f)
			*scale = 1.f;
	}
	else if (mode == _build_sprite_normal && *scale == 0.f)
	{
		*scale = -(origin->z / render.frustum.projection_world_to_screen.i);
	}

	*scale = bitmap->width * *scale;
	return;
}

static short build_sprite_get_group(
	struct build_sprite_data *data,
	struct bitmap_data *bitmap)
{
	/* Name, type and function scope from the 2003 PC demo PDB and the HCEX PDB (static local
	   unsigned char warned). Neither PDB records the block: placing it at the top of the function
	   is unattested. January corroborates: its one-byte .bss is referenced only here. */
	static boolean warned;
	short group_index;

	for (group_index = 0; group_index < data->group_count; group_index++)
	{
		if (data->groups[group_index].bitmap == bitmap)
			break;
	}

	/* port: a Halo PC map's particle may be drawn from more bitmaps than a
	call takes (beavercreek_rev_beta's fluid bursts have a bitmap a frame, up
	to 56), which halted a debug build: its sprites on the others are not
	drawn, as a release build already did, and it is logged once. The Xbox's
	maps' particles stay within the limit. */
	if (custom_edition_cache_tags_loaded())
	{
		static boolean logged;

		if (group_index >= data->group_count && data->group_count >= MAXIMUM_BUILD_SPRITE_GROUPS && !logged)
		{
			error(_error_silent, "%s: a particle's sprites on more than %d bitmaps; those past them are not drawn",
				tag_get_name(data->bitmap_group_index), MAXIMUM_BUILD_SPRITE_GROUPS);
			logged = TRUE;
		}
	}
	else
	{
		match_vassert(
			"c:\\halo\\SOURCE\\render\\render_sprite.c",
			275,
			group_index < data->group_count ||
				data->group_count < MAXIMUM_BUILD_SPRITE_GROUPS,
			csprintf(
				temporary,
				"a build_sprites_begin call can accomodate at most %d bitmaps",
				MAXIMUM_BUILD_SPRITE_GROUPS));
	}

	if (group_index < data->group_count ||
		data->group_count < MAXIMUM_BUILD_SPRITE_GROUPS)
	{
		if (group_index >= data->group_count)
		{
			struct build_sprite_group *group = &data->groups[group_index];

			data->group_count++;
			group->bitmap = bitmap;
			if (_texture_cache_bitmap_get_hardware_format(bitmap, FALSE, TRUE))
			{
				rasterizer_globals.current_lock_operation = _rasterizer_lock_sprite;
				group->vertex_buffer_index = rasterizer_dynamic_vertices_new(
					TEST_FLAG(data->flags, _build_sprites_screen_space_bit) ? 8 : 6,
					NUMBER_OF_VERTICES_PER_QUADRILATERAL*data->maximum_sprite_count);
				if (group->vertex_buffer_index != NONE)
				{
					group->vertices = rasterizer_dynamic_vertices_lock(
						group->vertex_buffer_index);
					match_assert(
						"c:\\halo\\SOURCE\\render\\render_sprite.c",
						294,
						group->vertices);
				}
				else
				{
					if (!warned)
					{
						error(
							_error_silent,
							"build_sprite failed to allocate dynamic vertices");
						warned = TRUE;
					}
					group->vertices = NULL;
				}
				rasterizer_globals.current_lock_operation = _rasterizer_lock_none;
			}
			else
			{
				group->vertices = NULL;
			}
			group->sprite_count = 0;
		}
	}
	else
	{
		group_index = NONE;
	}

	if (group_index != NONE && !data->groups[group_index].vertices)
	{
		group_index = NONE;
	}

	return group_index;
}

static void build_sprite_compute_basis(
	struct build_sprite_data const *data,
	short mode,
	unsigned long flags,
	real_point3d const *origin,
	real_vector3d const *transformed_direction,
	real_matrix4x3 *basis)
{
	match_assert("c:\\halo\\SOURCE\\render\\render_sprite.c", 116, data);
	match_assert("c:\\halo\\SOURCE\\render\\render_sprite.c", 117, origin);
	match_assert("c:\\halo\\SOURCE\\render\\render_sprite.c", 118, basis);

	if (TEST_FLAG(data->flags, _build_sprites_screen_space_bit))
	{
		match_vassert(
			"c:\\halo\\SOURCE\\render\\render_sprite.c",
			122,
			mode == _build_sprite_normal,
			"build_sprite only supports normal sprites in screen space.");
	}
	else if (mode == _build_sprite_normal)
	{
		basis->forward.i = 1.f;
		basis->forward.j = 0.f;
		basis->forward.k = 0.f;
		basis->left.i = 0.f;
		basis->left.j = 1.f;
		basis->left.k = 0.f;
	}
	else if (mode == _build_sprite_parallel)
	{
		basis->forward = *transformed_direction;
		normalize3d(&basis->forward);
		cross_product3d((real_vector3d const *)origin, &basis->forward, &basis->left);
		normalize3d(&basis->left);
	}
	else if (mode == _build_sprite_perpendicular)
	{
		real_vector3d const *reference = &build_sprite_globals.viewer_space_world_up;
		real dot = dot_product3d(transformed_direction, reference);

		if (dot*dot > magnitude_squared3d(transformed_direction)*0.99f)
			reference = &build_sprite_globals.viewer_space_world_forward;

		cross_product3d(transformed_direction, reference, &basis->forward);
		normalize3d(&basis->forward);
		basis->left = basis->forward;
		basis->up = *transformed_direction;
		normalize3d(&basis->up);
		rotate_vector_about_axis(&basis->left, &basis->up, -1.f, 0.f);
	}
	else
	{
		match_vassert("c:\\halo\\SOURCE\\render\\render_sprite.c", 172, FALSE, NULL);
	}
	return;
}

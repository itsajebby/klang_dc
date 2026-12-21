/*
GAME_ENGINE_KING.C

symbols in this file:
000A0030 0010:
	_king_engine_dispose (0000)
000A0040 0020:
	_point3d_to_point2d (0000)
000A0060 0350:
	_find_hill (0000)
000A03B0 0010:
	_king_engine_dispose_from_old_map (0000)
000A03C0 0020:
	_king_engine_player_added (0000)
000A03E0 0010:
	_king_engine_game_ending (0000)
000A03F0 0020:
	_king_engine_game_starting (0000)
000A0410 0010:
	_king_engine_statistics_append (0000)
000A0420 0010:
	_king_engine_handle_client_message (0000)
000A0430 0010:
	_king_engine_handle_server_message (0000)
000A0440 0010:
	_king_engine_pregame_post_rasterize (0000)
000A0450 0090:
	_player_inside_hill (0000)
000A04E0 0160:
	_king_engine_player_update (0000)
000A0640 01c0:
	_king_calculate_hill_state (0000)
000A0800 0010:
	_king_engine_player_damaged_player (0000)
000A0810 0010:
	_king_engine_player_killed_player (0000)
000A0820 0190:
	_king_engine_display_score (0000)
000A09B0 0010:
	_king_engine_prespawn_player_update (0000)
000A09C0 0040:
	_king_get_score (0000)
000A0A00 0090:
	_render_dynamic_quad_initialize (0000)
000A0A90 02b0:
	_render_dynamic_quad (0000)
000A0D40 0040:
	_king_get_score_string (0000)
000A0D80 0060:
	_king_get_score_header_string (0000)
000A0DE0 0030:
	_king_get_team_score_string (0000)
000A0E10 0020:
	_king_engine_goal_matches_player (0000)
000A0E30 0070:
	_find_next_hill (0000)
000A0EA0 0110:
	_king_engine_initialize_for_new_map (0000)
000A0FB0 03a0:
	_king_engine_post_rasterize (0000)
000A1350 0110:
	_king_engine_update (0000)
0025BDC0 000d:
	??_C@_0N@DGPCNCJC@NULL?5?$CB?$DN?5flag?$AA@ (0000)
0025BDD0 0027:
	??_C@_0CH@IHPMMFJJ@c?3?2halo?2SOURCE?2game?2game_engine_@ (0000)
0025BDF8 0023:
	??_C@_0CD@DHKICDEA@king_globals?4hill_point_count?5?$CB?$DN@ (0000)
0025BE1C 0014:
	??_C@_0BE@EEOONBNI@FAILED?5TO?5FIND?5HILL?$AA@ (0000)
0025BE30 000b:
	??_C@_0L@HEFOOJCG@crown_blue?$AA@ (0000)
0025BE3C 0038:
	??_C@_0DI@GPEOKAOO@failed?5to?5find?5hill?5?$CD?$CFd?5most?5lik@ (0000)
002DE488 0088:
	_king_engine (0000)
0043E948 0230:
	_king_globals (0000)
*/

/* ---------- headers */

#include "cseries/cseries.h"
#include "cseries/errors.h"
#include "game/game_globals.h"
#include "game/game_engine_king.h"
#include "game/game_engine_place.h"
#include "game/players.h"
#include "main/console.h"
#include "math/geometry.h"
#include "rasterizer/rasterizer.h"
#include "rasterizer/rasterizer_geometry.h"
#include "rasterizer/rasterizer_model_types.h"
#include "rasterizer/rasterizer_models.h"
#include "render/render.h"
#include "scenario/scenario.h"
#include "scenario/scenario_definitions.h"
#include "shaders/shader_definitions.h"
#include "shaders/shaders.h"
#include "tag_files/tag_groups.h"
#include "text/text_group.h"
#include "text/unicode.h"
#include "units/units.h"
#if defined(HALO_DC_KING_BATCH) || defined(HALO_DC_KING_BATCH_AB) || defined(HALO_DC_KING_FENCE_NATIVE) || \
	defined(HALO_DC_KING_FENCE_NATIVE_AB) || defined(HALO_DC_KING_FENCE_NATIVE_CHECK) || \
	defined(HALO_DC_KING_FENCE_NATIVE_PARITY)
#include "dc_bench.h"
#endif

/* ---------- constants */

enum
{
	/* port: king_globals' score slots follow the session player limit */
	MAXIMUM_KING_SCORE_SLOTS = HALO_PORT_MAXIMUM_NETWORK_PLAYERS,
	MAXIMUM_HILL_POINTS = 12,
	MAXIMUM_HILLS = 64,
	NUMBER_OF_DEFAULT_ANIMATION_VALUES = 4,

	HILL_MOVE_TIME = TICKS_PER_MINUTE,
	HILL_CONTROL_TIME = 10*TICKS_PER_SECOND,
	HILL_SCORE_SOUND_INTERVAL = 5*TICKS_PER_SECOND,
	HILL_30_SECOND_WARNING = 30*TICKS_PER_SECOND,
	HILL_60_SECOND_WARNING = TICKS_PER_MINUTE,
};

enum
{
	_multiplayer_sound_60_seconds = 0x2,
	_multiplayer_sound_30_seconds,
	_multiplayer_sound_red_60_seconds,
	_multiplayer_sound_red_30_seconds,
	_multiplayer_sound_blue_60_seconds,
	_multiplayer_sound_blue_30_seconds,
	_multiplayer_sound_hill_move = 0x1E,
	_multiplayer_sound_team_king = 0x20,
	_multiplayer_sound_king = 0x24,
	_multiplayer_sound_hill_contested = 0x27,
	_multiplayer_sound_hill_controlled,
	_multiplayer_sound_countdown_timer_end = 0x2A,
};

enum
{
	_string_place_score_seconds = 0x9B,
	_string_ally_name_is_on_the_hill_score_seconds,
	_string_enemy_name_is_on_the_hill_score_seconds,
	_string_time,
};

/* ---------- macros */

/* ---------- structures */

typedef char verify_model_vertex_uncompressed_size[
	sizeof(struct model_vertex_uncompressed) == 0x44 ? 1 : -1];
typedef char verify_model_vertex_compressed_size[
	sizeof(struct model_vertex_compressed) == 0x20 ? 1 : -1];

typedef char verify_rasterizer_model_begin_parameters_size[
	sizeof(struct rasterizer_model_begin_parameters) == 0xCC ? 1 : -1];

/* January scenario flag layout consumed by the King map scan. */
typedef char verify_scenario_netgame_flag_size[
	sizeof(struct scenario_netgame_flag) == 0x94 ? 1 : -1];
typedef char verify_scenario_netgame_flags_offset[
	offsetof(struct scenario, netgame_flags) == 0x378 ? 1 : -1];

/* ---------- prototypes */

static void point3d_to_point2d(
	real_point3d const *points,
	real_point2d *points2d,
	long point_count);
static void find_hill(
	void);
static long find_next_hill(
	long hill_id);
static boolean player_inside_hill(
	long player_index);
static void king_calculate_hill_state(
	void);
/* port: (build.py --king-batch) */
static boolean king_batch_on(
	void);
static void king_boundary_draw(
	struct model_vertex_uncompressed (*quads)[NUMBER_OF_VERTICES_PER_QUADRILATERAL],
	long quad_count,
	long shader_index,
	real u_scale);
static real king_boundary_make(
	struct model_vertex_uncompressed (*quads)[NUMBER_OF_VERTICES_PER_QUADRILATERAL],
	long hill_point_count);
static void king_boundary_sort(
	struct model_vertex_uncompressed (*quads)[NUMBER_OF_VERTICES_PER_QUADRILATERAL],
	long quad_count,
	short *order);
static void king_quads_centroid(
	struct model_vertex_uncompressed const *verts,
	short const *order,
	long quad_count,
	real_point3d *centroid);
static void render_dynamic_quads_submit(
	long triangle_buffer_index,
	long vertex_buffer_index,
	long triangle_count,
	long shader_index,
	real_point3d const *centroid,
	struct render_lighting const *lighting,
	struct render_animation const *animation,
	real u_scale,
	real v_scale);
static void render_dynamic_quads(
	struct model_vertex_uncompressed *verts,
	long quad_count,
	long shader_index,
	struct render_lighting const *lighting,
	struct render_animation const *animation,
	real u_scale,
	real v_scale);

/* ---------- globals */

/* Shared rasterizer defaults, named by the January image. */
real_rgb_color global_default_animation_colors[4];
real global_default_animation_values[4];

static struct king_globals king_globals = { 0 };
/* king_engine_num_hills: name from the 2003 PC demo PDB (file static short at king_globals+0x1AC),
 * corroborated by January: same .bss contribution offset, width and neighbours */
static short king_engine_num_hills = 0;
static short king_engine_hills[MAXIMUM_HILLS] = { 0 };

/* network_game_globals.c's */
boolean network_game_distributed_client(void);

/* ---------- public code */

static void king_engine_dispose(
	void)
{
	return;
}

static void king_engine_dispose_from_old_map(
	void)
{
	return;
}

static void king_engine_game_ending(
	void)
{
	return;
}

static void king_engine_statistics_append(
	long statistic)
{
	return;
}

static void king_engine_handle_client_message(
	void *message)
{
	return;
}

static void king_engine_handle_server_message(
	void *message)
{
	return;
}

static void king_engine_pregame_post_rasterize(
	void)
{
	return;
}

/* port: (build.py --king-batch, phase N6's follow-on for N31) the hill's
boundary is one render_dynamic_quad an edge, each its own transparent group
with its own shader set-up and draw, per view. Batched, the edges go in one
submit, in the order the groups' sort gave them: farthest first by the
group's z_sort, -forward . (centroid - camera), each edge's centroid made as
render_dynamic_quad makes it. What the batch does not keep is another
transparent group sorted between two edges (one inside the hill's ring): it
now draws before or after all of them, by the hill's centre. Off by default;
the console A/B's bit is DC_AB3_KING_BATCH */
#ifdef HALO_DC_TEST_KING_LOOK
/* port: DIAGNOSTIC (build.py --test-king-look, dc_game_test.c): the hill's
centre (its points' mean) and its farthest point's distance from it */
boolean king_engine_test_hill(
	real_point3d *centre,
	real *reach)
{
	long point_index;

	if (king_globals.hill_point_count <= 0)
		return FALSE;
	centre->x = centre->y = centre->z = 0.0f;
	for (point_index = 0; point_index < king_globals.hill_point_count; point_index++)
	{
		centre->x += king_globals.hill_points[point_index].x;
		centre->y += king_globals.hill_points[point_index].y;
		centre->z += king_globals.hill_points[point_index].z;
	}
	centre->x /= (real)king_globals.hill_point_count;
	centre->y /= (real)king_globals.hill_point_count;
	centre->z /= (real)king_globals.hill_point_count;
	*reach = 0.0f;
	for (point_index = 0; point_index < king_globals.hill_point_count; point_index++)
		*reach = MAX(*reach, distance3d(centre, &king_globals.hill_points[point_index]));
	return TRUE;
}
#endif

static boolean king_batch_on(
	void)
{
#if defined(HALO_DC_KING_BATCH_AB)
	return DC_AB3(DC_AB3_KING_BATCH) ? TRUE : FALSE;
#elif defined(HALO_DC_KING_BATCH)
	return TRUE;
#else
	return FALSE;
#endif
}

/* port: (build.py --king-batch) the edges' order as the sort ordered them:
farthest first by z_sort, -forward . (centroid - camera), an insertion, equal
ones keeping the edges' order; order[k] the k-th drawn edge's index */
static void king_boundary_sort(
	struct model_vertex_uncompressed (*quads)[NUMBER_OF_VERTICES_PER_QUADRILATERAL],
	long quad_count,
	short *order)
{
	real z_sorts[MAXIMUM_HILL_POINTS];
	long quad_index;

	for (quad_index = 0; quad_index < quad_count; quad_index++)
	{
		struct model_vertex_uncompressed const *quad = quads[quad_index];
		real_point3d centroid;
		real_vector3d relative_centroid;
		real z_sort;
		long slot;

		centroid.x = (quad[0].position.x + quad[1].position.x + quad[2].position.x + quad[3].position.x)*0.25f;
		centroid.y = (quad[0].position.y + quad[1].position.y + quad[2].position.y + quad[3].position.y)*0.25f;
		centroid.z = (quad[0].position.z + quad[1].position.z + quad[2].position.z + quad[3].position.z)*0.25f;
		vector_from_points3d(&global_window_parameters.camera.position, &centroid, &relative_centroid);
		z_sort = -dot_product3d(&global_window_parameters.camera.forward, &relative_centroid);
		/* (an insertion, ascending z_sort as the sort's; equal ones keep the
		edges' order) */
		for (slot = quad_index; slot > 0 && z_sorts[slot - 1] > z_sort; slot--)
		{
			z_sorts[slot] = z_sorts[slot - 1];
			order[slot] = order[slot - 1];
		}
		z_sorts[slot] = z_sort;
		order[slot] = (short)quad_index;
	}

	return;
}

static void king_boundary_draw(
	struct model_vertex_uncompressed (*quads)[NUMBER_OF_VERTICES_PER_QUADRILATERAL],
	long quad_count,
	long shader_index,
	real u_scale)
{
	struct model_vertex_uncompressed ordered[MAXIMUM_HILL_POINTS][NUMBER_OF_VERTICES_PER_QUADRILATERAL];
	short order[MAXIMUM_HILL_POINTS];
	long quad_index;

	king_boundary_sort(quads, quad_count, order);
	for (quad_index = 0; quad_index < quad_count; quad_index++)
		csmemcpy(ordered[quad_index], quads[order[quad_index]], sizeof(ordered[quad_index]));

	render_dynamic_quads(ordered[0], quad_count, shader_index, NULL, NULL, u_scale, 1.0f);

	return;
}

/* port: (build.py --king-batch, --king-fence-native) the hill's edges' quads, one a point: the vertices
king_engine_post_rasterize made an edge at a time, the same expressions; the texture's u scale, which the
group's shader reads, is returned */
static real king_boundary_make(
	struct model_vertex_uncompressed (*quads)[NUMBER_OF_VERTICES_PER_QUADRILATERAL],
	long hill_point_count)
{
	long point_index;
	real hill_perimeter;
	real accumulated_distance;
	real inverse_segment_count;
	real texels_per_unit;
	real previous_u;

	hill_perimeter = 0.0f;

	for (point_index = 0; point_index < king_globals.hill_point_count; point_index++)
	{
		hill_perimeter += distance3d(
			&king_globals.hill_points[point_index],
			&king_globals.hill_points[
				point_index + 1 == king_globals.hill_point_count ? 0 : point_index + 1]);
	}

	inverse_segment_count = (real)(1.0/floor(hill_perimeter + 0.5f));
	texels_per_unit = 1.0f/(inverse_segment_count*hill_perimeter);
	previous_u = 0.0f;
	accumulated_distance = 0.0f;

	for (point_index = 0; point_index < hill_point_count; point_index++)
	{
		struct model_vertex_uncompressed *vertices = quads[point_index];
		real_vector3d sides[2];
		real_vector3d normal;
		real edge_length = distance3d(
			&king_globals.hill_points[point_index],
			&king_globals.hill_points[
				point_index + 1 == hill_point_count ? 0 : point_index + 1]);
		real edge_end_u = (edge_length + accumulated_distance)*texels_per_unit;

		accumulated_distance = edge_length + accumulated_distance;
		csmemset(vertices, 0, sizeof(quads[point_index]));
		vertices[1].position = king_globals.hill_points[point_index];
		vertices[1].position.z += 0.8f;
		vertices[0].position = king_globals.hill_points[point_index];
		vertices[2].position = vertices[3].position = king_globals.hill_points[
			point_index + 1 == hill_point_count ? 0 : point_index + 1];
		vertices[2].position.z += 0.8f;

		vector_from_points3d(&vertices[0].position, &vertices[1].position, &sides[0]);
		vector_from_points3d(&vertices[1].position, &vertices[2].position, &sides[1]);
		cross_product3d(&sides[0], &sides[1], &normal);
		normalize3d(&normal);
		vertices[0].normal = vertices[1].normal = vertices[2].normal = vertices[3].normal = normal;

		vertices[0].texcoord.x = previous_u*inverse_segment_count;
		vertices[0].texcoord.y = 1.0f;
		vertices[1].texcoord.x = previous_u*inverse_segment_count;
		vertices[1].texcoord.y = 0.2f;
		vertices[2].texcoord.x = edge_end_u*inverse_segment_count;
		vertices[2].texcoord.y = 0.2f;
		vertices[3].texcoord.x = edge_end_u*inverse_segment_count;
		vertices[3].texcoord.y = 1.0f;
		previous_u = edge_end_u;
	}

	return 1.0f/inverse_segment_count;
}

#ifdef DC_KING_FENCE_NATIVE_BUILT
/* port: (build.py --king-fence-native, phase R1; an internal note) the hill's fence a
view, without what it costs for nothing. Made once a hill (its points, not each view): the edges' quads, their
vertices compressed, the compressed copy a view's buffer is filled from (rasterizer_geometry_compress_vertices
was 190 of the fence's 590 Flycast us a view: 24 vertices, three vectors packed each, with its asserts). Each
view: the edges in the sort's order (king_boundary_sort), the group's centroid from all of them as the batch
makes it (the group's place among the frame's transparent groups is the same), but only the edges the view's
frustum can see go in its buffers: an edge whose four corners are all beyond one side plane, or all nearer than
the near plane, draws no pixel (the game's own point flags, render_frustum_build_point_flags, and a margin).
Pixels are the same; the transparent path's vertices, colours and sends are of the edges in view only */
enum
{
	KING_FENCE_MARGIN_MILLIMETRES = 5 /* the planes' margin in 1/1000 world unit */
};

static struct
{
	boolean made;
	long point_count, shader_index;
	real_point3d points[MAXIMUM_HILL_POINTS];
	real u_scale;
	struct model_vertex_uncompressed quads[MAXIMUM_HILL_POINTS][NUMBER_OF_VERTICES_PER_QUADRILATERAL];
	struct model_vertex_compressed compressed[MAXIMUM_HILL_POINTS][NUMBER_OF_VERTICES_PER_QUADRILATERAL];
#ifdef HALO_DC_KING_FENCE_NATIVE_CHECK
	unsigned long views, quads_seen, quads_culled, views_empty, differ, told, remade;
#endif
} king_fence;

/* TRUE: the quad's four corners are beyond one of the view's side planes, or all nearer than its near plane,
by the margin: it covers no pixel of the view */
static boolean king_fence_quad_hidden(
	struct model_vertex_uncompressed const *quad)
{
	struct render_frustum const *frustum = &global_window_parameters.frustum;
	real margin = (real)KING_FENCE_MARGIN_MILLIMETRES*0.001f;
	long plane_index;

	for (plane_index = 0; plane_index < 5; plane_index++)
	{
		/* (planes 0-3 the sides, 4 the near; a positive distance is outside) */
		real_plane3d const *plane = &frustum->world_planes[plane_index];
		long corner;

		for (corner = 0; corner < NUMBER_OF_VERTICES_PER_QUADRILATERAL; corner++)
		{
			if (!(plane3d_distance_to_point(plane, &quad[corner].position) > margin))
				break;
		}
		if (corner == NUMBER_OF_VERTICES_PER_QUADRILATERAL)
			return TRUE;
	}

	return FALSE;
}

static void king_fence_native_draw(
	long shader_index)
{
	long hill_point_count = king_globals.hill_point_count;
	short order[MAXIMUM_HILL_POINTS];
	short visible[MAXIMUM_HILL_POINTS];
	long quad_index, visible_count = 0;
	long triangle_buffer_index;
	long vertex_buffer_index;
	real_point3d centroid;

	if (hill_point_count <= 0 || hill_point_count > MAXIMUM_HILL_POINTS)
		return;
	if (!king_fence.made || king_fence.point_count != hill_point_count || king_fence.shader_index != shader_index ||
		csmemcmp(king_fence.points, king_globals.hill_points, hill_point_count*sizeof(real_point3d)))
	{
		king_fence.u_scale = king_boundary_make(king_fence.quads, hill_point_count);
		rasterizer_geometry_compress_vertices(
			_rasterizer_vertex_type_model_uncompressed,
			NUMBER_OF_VERTICES_PER_QUADRILATERAL*hill_point_count,
			king_fence.compressed,
			NUMBER_OF_VERTICES_PER_QUADRILATERAL*hill_point_count*sizeof(struct model_vertex_compressed),
			king_fence.quads,
			NUMBER_OF_VERTICES_PER_QUADRILATERAL*hill_point_count*sizeof(struct model_vertex_uncompressed));
		csmemcpy(king_fence.points, king_globals.hill_points, hill_point_count*sizeof(real_point3d));
		king_fence.point_count = hill_point_count;
		king_fence.shader_index = shader_index;
		king_fence.made = TRUE;
#ifdef HALO_DC_KING_FENCE_NATIVE_CHECK
		king_fence.remade++;
#endif
	}
#ifdef HALO_DC_KING_FENCE_NATIVE_CHECK
	{
		/* (the check: today's vertices, made again from the hill's points, and their compressed copy, against the
		kept ones; every view) */
		struct model_vertex_uncompressed again[MAXIMUM_HILL_POINTS][NUMBER_OF_VERTICES_PER_QUADRILATERAL];
		struct model_vertex_compressed packed[MAXIMUM_HILL_POINTS][NUMBER_OF_VERTICES_PER_QUADRILATERAL];
		real again_scale = king_boundary_make(again, hill_point_count);
		boolean same;

		rasterizer_geometry_compress_vertices(
			_rasterizer_vertex_type_model_uncompressed,
			NUMBER_OF_VERTICES_PER_QUADRILATERAL*hill_point_count,
			packed,
			NUMBER_OF_VERTICES_PER_QUADRILATERAL*hill_point_count*sizeof(struct model_vertex_compressed),
			again,
			NUMBER_OF_VERTICES_PER_QUADRILATERAL*hill_point_count*sizeof(struct model_vertex_uncompressed));
		same = again_scale == king_fence.u_scale &&
			!csmemcmp(again, king_fence.quads, hill_point_count*sizeof(again[0])) &&
			!csmemcmp(packed, king_fence.compressed, hill_point_count*sizeof(packed[0]));
		if (!same)
		{
			king_fence.differ++;
			if (king_fence.told++ < 8)
				printf("halo: king fence native check: DIFFERENCE: the kept quads are not today's (%ld points)\n",
					hill_point_count);
		}
	}
#endif

	king_boundary_sort(king_fence.quads, hill_point_count, order);
	for (quad_index = 0; quad_index < hill_point_count; quad_index++)
	{
		if (!king_fence_quad_hidden(king_fence.quads[order[quad_index]]))
			visible[visible_count++] = order[quad_index];
	}
#ifdef HALO_DC_KING_FENCE_NATIVE_CHECK
	king_fence.views++;
	king_fence.quads_seen += (unsigned long)hill_point_count;
	king_fence.quads_culled += (unsigned long)(hill_point_count - visible_count);
	if (!visible_count)
		king_fence.views_empty++;
	if (king_fence.views == 16 || !(king_fence.views & 127))
		printf("halo: king fence native check: %lu views, %lu quads, %lu out of view, %lu views empty, %lu hills made, "
			"%lu different\n", king_fence.views, king_fence.quads_seen, king_fence.quads_culled,
			king_fence.views_empty, king_fence.remade, king_fence.differ);
#endif

	/* (the buffers as the batch asks for them, whole, whatever is in view: the dynamic triangle ring's next buffers
	start where they did, which a picture depends on: a ring shifted by a number of bytes that is not a multiple of 32
	changed 4,575 pixels of Damnation's frozen look in the beams and the weapon's outline, the fence's own edges
	untouched (the R1 task's Result). Only the edges in view are filled and drawn) */
	rasterizer_globals.current_lock_operation = _rasterizer_lock_koth;
	triangle_buffer_index = rasterizer_dynamic_triangles_new(2*hill_point_count);
	vertex_buffer_index = rasterizer_dynamic_vertices_new(
		_rasterizer_vertex_type_model_compressed, NUMBER_OF_VERTICES_PER_QUADRILATERAL*hill_point_count);
	if (visible_count && triangle_buffer_index != NONE && vertex_buffer_index != NONE)
	{
		struct model_vertex_compressed *vertices = rasterizer_dynamic_vertices_lock(vertex_buffer_index);
		short *triangles = rasterizer_dynamic_triangles_lock(triangle_buffer_index);
		long visible_index;

		for (visible_index = 0; visible_index < visible_count; visible_index++)
		{
			short *quad_triangles = triangles + 6*visible_index;
			short first = (short)(NUMBER_OF_VERTICES_PER_QUADRILATERAL*visible_index);

			csmemcpy(
				vertices + first,
				king_fence.compressed[visible[visible_index]],
				sizeof(king_fence.compressed[0]));
			quad_triangles[0] = first;
			quad_triangles[1] = first + 1;
			quad_triangles[2] = first + 2;
			quad_triangles[3] = first + 2;
			quad_triangles[4] = first + 3;
			quad_triangles[5] = first;
		}
		rasterizer_dynamic_triangles_unlock(triangle_buffer_index);
		rasterizer_dynamic_vertices_unlock(vertex_buffer_index);

		/* (the group's centroid from every edge, in the sort's order, as the batch makes it) */
		king_quads_centroid(&king_fence.quads[0][0], order, hill_point_count, &centroid);
		render_dynamic_quads_submit(
			triangle_buffer_index, vertex_buffer_index, 2*visible_count, shader_index, &centroid, NULL, NULL,
			king_fence.u_scale, 1.0f);
		rasterizer_dynamic_triangles_delete(triangle_buffer_index);
		rasterizer_dynamic_vertices_delete(vertex_buffer_index);
	}
	rasterizer_globals.current_lock_operation = _rasterizer_lock_none;

	return;
}
#endif

static void king_engine_post_rasterize(
	void)
{
	struct game_globals *game_globals;
	struct game_globals_multiplayer_information *multiplayer_information;
	long hill_point_count;
	long shader_index;
	long point_index;
	/* port: (build.py --king-batch) the edges' quads kept for one submit */
	struct model_vertex_uncompressed batch_vertices[MAXIMUM_HILL_POINTS][NUMBER_OF_VERTICES_PER_QUADRILATERAL];
	boolean batched = king_batch_on();
	real u_scale;

#ifdef HALO_DC_PROBE_NO_HILL
	/* port: PROBE (N120): the hill's boundary not drawn, to size its share
	of King's effects line */
	return;
#endif
	global_scenario_get();
	game_globals = scenario_get_game_globals();
	multiplayer_information = TAG_BLOCK_GET_ELEMENT(
		&game_globals->multiplayer_information,
		0,
		struct game_globals_multiplayer_information);
	shader_index = multiplayer_information->hill_shader.index;
	hill_point_count = king_globals.hill_point_count;

#ifdef DC_KING_FENCE_NATIVE_BUILT
	/* port: (build.py --king-fence-native) */
	if (batched && DC_KING_FENCE_NATIVE)
	{
		king_fence_native_draw(shader_index);
		return;
	}
#endif
	u_scale = king_boundary_make(batch_vertices, hill_point_count);

	if (batched)
	{
		/* port: (--king-batch) the boundary in one submit */
		if (hill_point_count > 0)
			king_boundary_draw(batch_vertices, hill_point_count, shader_index, u_scale);
	}
	else
	{
		for (point_index = 0; point_index < hill_point_count; point_index++)
		{
			render_dynamic_quad(
				batch_vertices[point_index],
				shader_index,
				NULL,
				NULL,
				u_scale,
				1.0f);
		}
	}

	return;
}

static void king_engine_player_damaged_player(
	long damaging_player_index,
	long dead_player_index,
	boolean damage_type)
{
	return;
}

static void king_engine_player_killed_player(
	long killing_player_index,
	long killing_object_index,
	long dead_player_index,
	boolean friendly_fire)
{
	return;
}

static void king_engine_prespawn_player_update(
	long player_index)
{
	return;
}

static void king_engine_player_added(
	long player_index)
{
	long slot = DATUM_INDEX_TO_ABSOLUTE_INDEX(player_index);

	/* port: not the time of a player who quit from the slot (as slayer's) */
	king_globals.on_the_hill[slot] = FALSE;
	if (!game_engine_has_teams())
	{
		king_globals.score[slot] = 0;
		king_globals.score_tick[slot] = 0;
	}

	return;
}

static void king_engine_game_starting(
	void)
{
	game_engine_play_multiplayer_sound(
		game_engine_has_teams() ?
			_multiplayer_sound_team_king :
			_multiplayer_sound_king);

	return;
}

static wchar_t *king_get_score_string(
	long player_index,
	wchar_t *buffer)
{
	struct player_datum *player = player_get(player_index);

	ticks_to_unicode_time_string(
		player->statistics.multiplayer_statistics.king_statistics.time_on_hill,
		256,
		buffer);

	return buffer;
}

static wchar_t *king_get_team_score_string(
	long team_index,
	wchar_t *buffer)
{
	ticks_to_unicode_time_string(
		king_globals.score[team_index],
		256,
		buffer);

	return buffer;
}

static boolean king_engine_initialize_for_new_map(
	void)
{
	struct scenario *scenario = global_scenario_get();
	/* port: a long counter, for a map's long count */
	long flag_index;

	csmemset(&king_globals, 0, sizeof(king_globals));
	king_engine_num_hills = 0;
	for (flag_index = 0; flag_index < scenario->netgame_flags.count; flag_index++)
	{
		struct scenario_netgame_flag *flag = TAG_BLOCK_GET_ELEMENT(
			&scenario->netgame_flags,
			flag_index,
			struct scenario_netgame_flag);

		if (flag->type == _netgame_flag_hill)
		{
			boolean found = FALSE;
			short hill_index;

			for (hill_index = 0; hill_index < king_engine_num_hills; hill_index++)
			{
				if (king_engine_hills[hill_index] == flag->team_index)
				{
					found = TRUE;
					break;
				}
			}
			/* port: no more hills than king_engine_hills holds (a map's
			flags; released maps have at most 14 hills) */
			if (!found && king_engine_num_hills >= MAXIMUM_HILLS)
			{
				error(_error_silent, "### ERROR more than %d king of the hill hills; the rest are ignored", MAXIMUM_HILLS);
				break;
			}
			if (!found)
				king_engine_hills[king_engine_num_hills++] = flag->team_index;
		}
	}

	king_globals.hill_id = 0;
	king_globals.hill_timer = HILL_MOVE_TIME;
	king_globals.hill_previous_controller = NONE;
	king_globals.hill_state = king_hill_uncontrolled;
	find_hill();
	match_assert(
		"c:\\halo\\SOURCE\\game\\game_engine_king.c",
		0x154,
		king_globals.hill_point_count != 0);

	render_dynamic_quad_initialize();

	return TRUE;
}

static void king_engine_player_update(
	long player_index)
{
	struct player_datum *player = player_get(player_index);

	game_engine_state_message(player_index, NONE, NONE);
	king_globals.on_the_hill[DATUM_INDEX_TO_ABSOLUTE_INDEX(player_index)] = FALSE;
	if (player->unit_index != NONE)
	{
		struct unit_datum *unit = unit_get(player->unit_index);

		if (game_engine_can_score() && player_inside_hill(player_index))
		{
			king_globals.on_the_hill[DATUM_INDEX_TO_ABSOLUTE_INDEX(player_index)] = TRUE;
			/* (a client of the distributed netcode has the host's scores,
			game_engine_king_read_network_state, and shows who is on the
			hill as it sees them) */
			if (!network_game_distributed_client())
				player->statistics.multiplayer_statistics.king_statistics.time_on_hill++;
			if (!network_game_distributed_client() &&
				king_globals.score_tick[player->team_index] < game_time_get())
			{
				long score_to_win;
				long score;

				king_globals.score[player->team_index]++;
				king_globals.score_tick[player->team_index] = game_time_get();
				score_to_win = game_engine_get_variant()->universal_variant.score_to_win*TICKS_PER_MINUTE;
				score = king_globals.score[player->team_index];
				if (score_to_win - score == HILL_30_SECOND_WARNING)
				{
					if (game_engine_has_teams())
					{
						game_engine_play_multiplayer_sound(
							player->team_index ?
								_multiplayer_sound_blue_30_seconds :
								_multiplayer_sound_red_30_seconds);
					}
					else
					{
						game_engine_play_multiplayer_sound(_multiplayer_sound_30_seconds);
					}
				}
				if (score_to_win - score == HILL_60_SECOND_WARNING)
				{
					if (game_engine_has_teams())
					{
						game_engine_play_multiplayer_sound(
							player->team_index ?
								_multiplayer_sound_blue_60_seconds :
								_multiplayer_sound_red_60_seconds);
					}
					else
					{
						game_engine_play_multiplayer_sound(_multiplayer_sound_60_seconds);
					}
				}
				if (king_globals.score[player->team_index] > 0 &&
					king_globals.score[player->team_index] % HILL_SCORE_SOUND_INTERVAL == 0 &&
					king_globals.score[player->team_index] < score_to_win)
				{
					game_engine_play_multiplayer_sound(_multiplayer_sound_countdown_timer_end);
				}
				if (score >= score_to_win)
					game_engine_end_game();
			}
			game_engine_state_message(player_index, king_message_you_are_on_the_hill, player_index);
		}
	}

	return;
}

static boolean king_engine_display_score(
	long player_index,
	long message,
	long message_player_index,
	wchar_t *buffer,
	long buffer_size)
{
	struct player_datum *player = player_get(player_index);
	boolean result = TRUE;
	long string_list_index;
	wchar_t *string;

	switch (message)
	{
	case king_message_enemy_on_the_hill:
	case king_message_ally_on_the_hill:
	case king_message_you_are_on_the_hill:
		{
			struct player_datum *other_player = player_get(message_player_index);
			long score = king_globals.score[other_player->team_index]/TICKS_PER_SECOND;

			if (message == king_message_you_are_on_the_hill)
			{
				wchar_t *place_name = get_place_name(
					game_engine_get_place(player_index, _get_score_team));

				string_list_index = tag_loaded('ustr', "ui\\multiplayer_game_text");
				if (string_list_index != NONE)
				{
					string = unicode_string_list_get_string(
						string_list_index,
						_string_place_score_seconds);
				}
				else
					string = L"";
				usnprintf(buffer, buffer_size, ustring_format_checked(string, "sd"), place_name, score);
			}
			else if (message == king_message_ally_on_the_hill)
			{
				string_list_index = tag_loaded('ustr', "ui\\multiplayer_game_text");
				if (string_list_index != NONE)
				{
					string = unicode_string_list_get_string(
						string_list_index,
						_string_ally_name_is_on_the_hill_score_seconds);
				}
				else
					string = L"";
				usnprintf(buffer, buffer_size, ustring_format_checked(string, "sd"), other_player->name, score);
			}
			else if (message == king_message_enemy_on_the_hill)
			{
				string_list_index = tag_loaded('ustr', "ui\\multiplayer_game_text");
				if (string_list_index != NONE)
				{
					string = unicode_string_list_get_string(
						string_list_index,
						_string_enemy_name_is_on_the_hill_score_seconds);
				}
				else
					string = L"";
				usnprintf(buffer, buffer_size, ustring_format_checked(string, "sd"), other_player->name, score);
			}
			else
			{
				match_assert(
					"c:\\halo\\SOURCE\\game\\game_engine_king.c",
					0x3A2,
					!"unreachable");
			}
		}
		break;

	default:
		result = FALSE;
		break;
	}

	return result;
}

static long king_get_score(
	long player_index,
	enum get_score_type score_type)
{
	struct player_datum *player = player_get(player_index);

	if (score_type == _get_score_individual)
		return player->statistics.multiplayer_statistics.king_statistics.time_on_hill;

	return king_globals.score[player->team_index];
}

void render_dynamic_quad_initialize(
	void)
{
	short i;

	global_default_animation_colors[0] = *global_real_rgb_white;
	global_default_animation_colors[1] = *global_real_rgb_white;
	global_default_animation_colors[2] = *global_real_rgb_white;
	global_default_animation_colors[3] = *global_real_rgb_white;
	for (i = 0; i < NUMBER_OF_DEFAULT_ANIMATION_VALUES; i++)
		global_default_animation_values[i] = 0.0f;

	return;
}

void render_dynamic_quad(
	struct model_vertex_uncompressed *verts,
	long shader_index,
	struct render_lighting const *lighting,
	struct render_animation const *animation,
	real u_scale,
	real v_scale)
{
	/* port: (build.py --king-batch) the body is render_dynamic_quads', one
	quad's the same as before */
	render_dynamic_quads(verts, 1, shader_index, lighting, animation, u_scale, v_scale);

	return;
}

/* port: (build.py --king-batch) the group's centroid for quad_count quads: the first quad's centre, the others'
added, divided by the count (one quad's: its own, as before). order, when given, the quads' sequence (the sort's);
NULL, as they lie (port: --king-fence-native: one function for the batch and the fence, the same arithmetic) */
static void king_quads_centroid(
	struct model_vertex_uncompressed const *verts,
	short const *order,
	long quad_count,
	real_point3d *centroid)
{
	struct model_vertex_uncompressed const *first = verts + NUMBER_OF_VERTICES_PER_QUADRILATERAL*(order ? order[0] : 0);
	long quad_index;

	centroid->x = (first[0].position.x + first[1].position.x + first[2].position.x + first[3].position.x)*0.25f;
	centroid->y = (first[0].position.y + first[1].position.y + first[2].position.y + first[3].position.y)*0.25f;
	centroid->z = (first[0].position.z + first[1].position.z + first[2].position.z + first[3].position.z)*0.25f;
	for (quad_index = 1; quad_index < quad_count; quad_index++)
	{
		struct model_vertex_uncompressed const *quad = verts +
			NUMBER_OF_VERTICES_PER_QUADRILATERAL*(order ? order[quad_index] : quad_index);

		centroid->x += (quad[0].position.x + quad[1].position.x + quad[2].position.x + quad[3].position.x)*0.25f;
		centroid->y += (quad[0].position.y + quad[1].position.y + quad[2].position.y + quad[3].position.y)*0.25f;
		centroid->z += (quad[0].position.z + quad[1].position.z + quad[2].position.z + quad[3].position.z)*0.25f;
	}
	if (quad_count > 1)
	{
		centroid->x /= (real)quad_count;
		centroid->y /= (real)quad_count;
		centroid->z /= (real)quad_count;
	}

	return;
}

/* port: (build.py --king-batch) render_dynamic_quad for quad_count quads in
one submit: one dynamic buffer, one transparent group, one shader set-up and
one draw. The group's centroid is the quads' centre (one quad's: its own, as
before) */
static void render_dynamic_quads(
	struct model_vertex_uncompressed *verts,
	long quad_count,
	long shader_index,
	struct render_lighting const *lighting,
	struct render_animation const *animation,
	real u_scale,
	real v_scale)
{
	long triangle_buffer_index;
	long vertex_buffer_index;

	rasterizer_globals.current_lock_operation = _rasterizer_lock_koth;
	triangle_buffer_index = rasterizer_dynamic_triangles_new(2*quad_count);
	vertex_buffer_index = rasterizer_dynamic_vertices_new(_rasterizer_vertex_type_model_compressed, 4*quad_count);
	if (triangle_buffer_index != NONE && vertex_buffer_index != NONE)
	{
		void *vertices = rasterizer_dynamic_vertices_lock(vertex_buffer_index);
		short *triangles = rasterizer_dynamic_triangles_lock(triangle_buffer_index);
		real_point3d centroid;
		long quad_index;

		rasterizer_geometry_compress_vertices(
			_rasterizer_vertex_type_model_uncompressed,
			4*quad_count,
			vertices,
			4*quad_count*sizeof(struct model_vertex_compressed),
			verts,
			4*quad_count*sizeof(struct model_vertex_uncompressed));
		for (quad_index = 0; quad_index < quad_count; quad_index++)
		{
			short *quad_triangles = triangles + 6*quad_index;
			short first = (short)(4*quad_index);

			quad_triangles[0] = first;
			quad_triangles[1] = first + 1;
			quad_triangles[2] = first + 2;
			quad_triangles[3] = first + 2;
			quad_triangles[4] = first + 3;
			quad_triangles[5] = first;
		}
		rasterizer_dynamic_triangles_unlock(triangle_buffer_index);
		rasterizer_dynamic_vertices_unlock(vertex_buffer_index);

		king_quads_centroid(verts, NULL, quad_count, &centroid);
		render_dynamic_quads_submit(
			triangle_buffer_index, vertex_buffer_index, 2*quad_count, shader_index, &centroid, lighting, animation,
			u_scale, v_scale);
		rasterizer_dynamic_triangles_delete(triangle_buffer_index);
		rasterizer_dynamic_vertices_delete(vertex_buffer_index);
	}
	rasterizer_globals.current_lock_operation = _rasterizer_lock_none;

	return;
}

/* port: (build.py --king-batch, --king-fence-native) the group of the buffers' triangles: the shader's set-up
parameters and the transparent submit (or the draw), as render_dynamic_quad made them */
static void render_dynamic_quads_submit(
	long triangle_buffer_index,
	long vertex_buffer_index,
	long triangle_count,
	long shader_index,
	real_point3d const *centroid,
	struct render_lighting const *lighting,
	struct render_animation const *animation,
	real u_scale,
	real v_scale)
{
	struct rasterizer_model_begin_parameters parameters;
	struct shader *shader;

	shader = shader_definition_get(shader_index);

	csmemset(&parameters, 0, sizeof(parameters));
	parameters.unique_identifier = 1;
	parameters.skinning.node_matrices = global_identity4x3;
	parameters.skinning.node_matrix_count = 1;
	if (lighting)
	{
		parameters.lighting = *lighting;
	}
	else
	{
		parameters.lighting.ambient_color = *global_real_rgb_white;
		parameters.lighting.distant_light_count = 0;
		parameters.lighting.point_light_count = 0;
		parameters.lighting.reflection_tint_color = *global_real_argb_white;
		parameters.lighting.shadow_vector.i = 0.0f;
		parameters.lighting.shadow_vector.j = 1.0f;
		parameters.lighting.shadow_vector.k = 0.0f;
		parameters.lighting.shadow_color = *global_real_rgb_black;
	}
	if (animation)
	{
		parameters.animation = *animation;
	}
	else
	{
		parameters.animation.colors = global_default_animation_colors;
		parameters.animation.values = global_default_animation_values;
	}
	parameters.centroid = *centroid;
	parameters.base_map_scale.i = u_scale;
	parameters.base_map_scale.j = v_scale;

	rasterizer_profile_enable(FALSE);
	rasterizer_models_begin(FALSE);
	rasterizer_model_begin(&parameters, TRUE);
	if (shader_type_is_transparent(shader->base.type))
	{
		rasterizer_model_transparent_geometry_submit(
			shader,
			0,
			NULL,
			triangle_buffer_index,
			triangle_count,
			NULL,
			vertex_buffer_index,
			&parameters.centroid,
			NULL);
	}
	else
	{
		rasterizer_model_draw(
			shader,
			0,
			NULL,
			triangle_buffer_index,
			triangle_count,
			NULL,
			vertex_buffer_index);
	}
	rasterizer_model_end();
	rasterizer_models_end();
	rasterizer_profile_enable(TRUE);

	return;
}

static wchar_t *king_get_score_header_string(
	wchar_t *buffer)
{
	long string_list_index = tag_loaded('ustr', "ui\\multiplayer_game_text");
	wchar_t const *string;

	if (string_list_index != NONE)
	{
		string = unicode_string_list_get_string(
			string_list_index,
			_string_time);
	}
	else
	{
		string = L"";
	}
	/* port: bounded (a map's text, into its callers' score_string[256]) */
	ustrncpy_terminated(buffer, string, 256);

	return buffer;
}

static boolean king_engine_goal_matches_player(
	long player_index,
	long goal_index)
{
	boolean matches = !king_globals.on_the_hill[DATUM_INDEX_TO_ABSOLUTE_INDEX(player_index)];

	return matches;
}

static void king_engine_update(
	void)
{
	short hill_tries;

	/* (a client of the distributed netcode has the host's hill) */
	if (!network_game_distributed_client() &&
		game_engine_can_score() &&
		game_engine_get_variant()->game_engine_variant.king.moving_hill &&
		--king_globals.hill_timer == 0)
	{
		king_globals.hill_timer = HILL_MOVE_TIME;
		king_globals.hill_id = find_next_hill(king_globals.hill_id);
		find_hill();
		game_engine_play_multiplayer_sound(_multiplayer_sound_hill_move);
		/* port: and no more tries than there are hills: a map whose hills
		have no area (two flags, or flags in a line) has none to find, and
		the next hill of one hill is itself */
		hill_tries = 0;
		while (king_globals.hill_point_count == 0)
		{
			error(2, "failed to find hill #%d most likely bad point placement", king_globals.hill_id);
			if (king_globals.hill_id == 0 || ++hill_tries >= MAXIMUM_HILLS)
				break;

			king_globals.hill_id = find_next_hill(king_globals.hill_id);
			find_hill();
			game_engine_play_multiplayer_sound(_multiplayer_sound_hill_move);
		}
	}

	if (king_globals.hill_point_count > 0)
	{
		real_point3d position = king_globals.hill_center;

		game_engine_set_goal_position(0, &position, 0.0f, "crown_blue", NONE, NONE, NONE);
	}
	else
	{
		console_printf(FALSE, "FAILED TO FIND HILL");
	}
	king_calculate_hill_state();

	return;
}


/* ---------- private code */

static void point3d_to_point2d(
	real_point3d const *points,
	real_point2d *points2d,
	long point_count)
{
	long i;

	for (i = 0; i < point_count; i++)
	{
		points2d[i].x = points[i].x;
		points2d[i].y = points[i].y;
	}

	return;
}

static void find_hill(
	void)
{
	struct scenario *scenario = global_scenario_get();
	long flag_indices[MAXIMUM_HILL_POINTS];
	real_point3d points[MAXIMUM_HILL_POINTS];
	real_point2d points2d[MAXIMUM_HILL_POINTS];
	short hull_indices[MAXIMUM_HILL_POINTS];
	real_point3d minimum, maximum;
	long point_count;
	short hull_point_count;
	long i;

	point_count = find_netgame_flags(
		NULL,
		0.0f,
		0.0f,
		_netgame_flag_hill,
		(short)king_globals.hill_id,
		MAXIMUM_HILL_POINTS,
		flag_indices);
	king_globals.hill_point_count = point_count;
	if (point_count)
	{
		for (i = 0; i < point_count; i++)
		{
			struct scenario_netgame_flag *flag = TAG_BLOCK_GET_ELEMENT(
				&scenario->netgame_flags,
				flag_indices[i],
				struct scenario_netgame_flag);

			match_assert(
				"c:\\halo\\SOURCE\\game\\game_engine_king.c",
				0xDE,
				NULL != flag);
			points[i] = flag->position;
		}
		if (point_count == 1)
		{
			points[1] = points[0];
			points[2] = points[0];
			points[3] = points[0];
			points[0].x -= 1.0f;
			points[0].y -= 1.0f;
			points[1].x += 1.0f;
			points[1].y -= 1.0f;
			points[2].x -= 1.0f;
			points[2].y += 1.0f;
			points[3].x += 1.0f;
			points[3].y += 1.0f;
			point_count = 4;
		}
		point3d_to_point2d(points, points2d, point_count);
		hull_point_count = convex_hull2d(point_count, points2d, hull_indices);
		for (i = 0; i < hull_point_count; i++)
		{
			king_globals.hill_points[i] = points[hull_indices[i]];
			king_globals.convex_hull[i] = points2d[hull_indices[i]];
		}
		king_globals.hill_point_count = hull_point_count;

		minimum = king_globals.hill_points[0];
		maximum = king_globals.hill_points[0];
		for (i = 0; i < hull_point_count; i++)
		{
			minimum.x = MIN(minimum.x, king_globals.hill_points[i].x);
			minimum.y = MIN(minimum.y, king_globals.hill_points[i].y);
			minimum.z = MIN(minimum.z, king_globals.hill_points[i].z);
			maximum.x = MAX(maximum.x, king_globals.hill_points[i].x);
			maximum.y = MAX(maximum.y, king_globals.hill_points[i].y);
			maximum.z = MAX(maximum.z, king_globals.hill_points[i].z);
		}
		king_globals.hill_bottom = minimum.z - 0.1f;
		king_globals.hill_top = maximum.z + 0.8f;
		king_globals.hill_center.x = (maximum.x + minimum.x)*0.5f;
		king_globals.hill_center.y = (maximum.y + minimum.y)*0.5f;
		king_globals.hill_center.z = (maximum.z + minimum.z)*0.5f;
	}

	return;
}

static boolean player_inside_hill(
	long player_index)
{
	boolean inside = FALSE;

	if (player_index != NONE)
	{
		struct player_datum *player = player_get(player_index);

		if (player->unit_index != NONE)
		{
			struct unit_datum *unit = unit_get(player->unit_index);
			real_point3d const *position = &unit->object.bounding_sphere_center;

			if (position->z >= king_globals.hill_bottom && position->z <= king_globals.hill_top)
			{
				real_point2d point;

				point.x = position->x;
				point.y = position->y;
				inside = convex_hull2d_test_point(
					king_globals.hill_point_count,
					king_globals.convex_hull,
					&point,
					0.0f);
			}
		}
	}

	return inside;
}

static void king_calculate_hill_state(
	void)
{
	struct player_datum *player;

	if (game_engine_has_teams())
	{
		struct data_iterator player_iterator;
		long red_count = 0;
		long blue_count = 0;

		data_iterator_new(&player_iterator, player_data);
		player = (struct player_datum *)data_iterator_next(&player_iterator);
		while (player)
		{
			if (king_globals.on_the_hill[DATUM_INDEX_TO_ABSOLUTE_INDEX(player_iterator.datum_index)])
			{
				if (player->team_index)
					blue_count++;
				else
					red_count++;
			}
			player = (struct player_datum *)data_iterator_next(&player_iterator);
		}

		if (blue_count)
		{
			if (red_count)
			{
				king_globals.hill_state = king_hill_contested;
				if (king_globals.hill_controlled_count > HILL_CONTROL_TIME)
					game_engine_play_multiplayer_sound(_multiplayer_sound_hill_contested);
				king_globals.hill_controlled_count = 0;
			}
			else
			{
				if (king_globals.hill_state == king_hill_controlled_blue)
					king_globals.hill_controlled_count++;
				else
					king_globals.hill_controlled_count = 0;
				king_globals.hill_state = king_hill_controlled_blue;
			}
		}
		else if (!red_count)
		{
			king_globals.hill_state = king_hill_uncontrolled;
			king_globals.hill_controlled_count = 0;
		}
		else
		{
			if (king_globals.hill_state == king_hill_controlled_red)
				king_globals.hill_controlled_count++;
			else
				king_globals.hill_controlled_count = 0;
			king_globals.hill_state = king_hill_controlled_red;
		}
	}
	else
	{
		struct data_iterator player_iterator;
		long player_count = 0;
		long controller;

		data_iterator_new(&player_iterator, player_data);
		player = (struct player_datum *)data_iterator_next(&player_iterator);
		while (player)
		{
			if (king_globals.on_the_hill[DATUM_INDEX_TO_ABSOLUTE_INDEX(player_iterator.datum_index)])
			{
				controller = player_iterator.datum_index;
				player_count++;
			}
			player = (struct player_datum *)data_iterator_next(&player_iterator);
		}

		if (player_count > 1)
		{
			king_globals.hill_state = king_hill_contested;
			if (king_globals.hill_controlled_count > HILL_CONTROL_TIME)
				game_engine_play_multiplayer_sound(_multiplayer_sound_hill_contested);
			king_globals.hill_controlled_count = 0;
			king_globals.hill_previous_controller = NONE;
		}
		else if (player_count)
		{
			if (king_globals.hill_state == king_hill_controlled &&
				controller == king_globals.hill_previous_controller)
			{
				king_globals.hill_controlled_count++;
			}
			else
			{
				king_globals.hill_controlled_count = 0;
				king_globals.hill_previous_controller = controller;
			}
			king_globals.hill_state = king_hill_controlled;
		}
		else
		{
			king_globals.hill_previous_controller = NONE;
			king_globals.hill_state = king_hill_uncontrolled;
			king_globals.hill_controlled_count = 0;
		}
	}

	if (king_globals.hill_controlled_count == HILL_CONTROL_TIME)
		game_engine_play_multiplayer_sound(_multiplayer_sound_hill_controlled);

	return;
}

static long find_next_hill(
	long hill_id)
{
	/* port: with no other hill (a map with one), the same hill. January left
	it unset, and king_engine_update could loop looking for a hill */
	long next_hill_id = hill_id;
	short start_index = random_range(0, king_engine_num_hills);
	short i;

	for (i = 0; i < king_engine_num_hills; i++)
	{
		short hill_index = (start_index + i)%king_engine_num_hills;

		if (hill_id != king_engine_hills[hill_index])
			return king_engine_hills[hill_index];
	}

	/* January and the later Xbox build both leave the no-candidate result
	 * undefined. The caller expects maps to provide at least two hill ids. */
	return next_hill_id;
}

/* ---------- engine table */

struct game_engine king_engine =
{
	"king",
	game_engine_king,
	king_engine_dispose,
	king_engine_initialize_for_new_map,
	king_engine_dispose_from_old_map,
	king_engine_player_added,
	king_engine_game_ending,
	king_engine_game_starting,
	king_engine_statistics_append,
	king_engine_handle_client_message,
	king_engine_handle_server_message,
	king_engine_pregame_post_rasterize,
	king_engine_post_rasterize,
	king_engine_player_update,
	NULL,
	NULL,
	NULL,
	king_engine_update,
	king_get_score,
	king_get_score_string,
	king_get_score_header_string,
	king_get_team_score_string,
	NULL,
	king_engine_player_damaged_player,
	king_engine_player_killed_player,
	king_engine_display_score,
	NULL,
	king_engine_prespawn_player_update,
	NULL,
	NULL,
	king_engine_goal_matches_player,
	NULL,
	NULL,
	NULL,
};

typedef char verify_king_network_state_size[
	sizeof(struct king_globals) <= GAME_ENGINE_MAXIMUM_NETWORK_STATE_SIZE ? 1 : -1];

/* the distributed netcode (port/linux/game/network_distributed.c): the game
type's state the host sends its clients */
long game_engine_king_write_network_state(
	byte *buffer,
	long size)
{
	if (size < (long)sizeof(king_globals))
		return 0;
	csmemcpy(buffer, &king_globals, sizeof(king_globals));
	return sizeof(king_globals);
}

/* a client: the sounds of a team's score passing from previous_score to
score (the host's as king_engine_player_update plays them each tick) */
static void king_client_score_sounds(
	long team_index,
	long previous_score,
	long score)
{
	long score_to_win = game_engine_get_variant()->universal_variant.score_to_win*TICKS_PER_MINUTE;

	if (score <= previous_score || previous_score < 0)
		return;
	if (previous_score < score_to_win - HILL_30_SECOND_WARNING &&
		score >= score_to_win - HILL_30_SECOND_WARNING)
	{
		if (game_engine_has_teams())
		{
			game_engine_play_multiplayer_sound(
				team_index ?
					_multiplayer_sound_blue_30_seconds :
					_multiplayer_sound_red_30_seconds);
		}
		else
		{
			game_engine_play_multiplayer_sound(_multiplayer_sound_30_seconds);
		}
	}
	if (previous_score < score_to_win - HILL_60_SECOND_WARNING &&
		score >= score_to_win - HILL_60_SECOND_WARNING)
	{
		if (game_engine_has_teams())
		{
			game_engine_play_multiplayer_sound(
				team_index ?
					_multiplayer_sound_blue_60_seconds :
					_multiplayer_sound_red_60_seconds);
		}
		else
		{
			game_engine_play_multiplayer_sound(_multiplayer_sound_60_seconds);
		}
	}
	if (score / HILL_SCORE_SOUND_INTERVAL > previous_score / HILL_SCORE_SOUND_INTERVAL &&
		score < score_to_win)
	{
		game_engine_play_multiplayer_sound(_multiplayer_sound_countdown_timer_end);
	}

	return;
}

/* a client takes the host's scores and which hill it is, and finds the
hill's points itself (not the host's count of them, which the hill's
drawing indexes by), and who is on the hill and the hill's state (which
king_calculate_hill_state keeps from what it sees, sounding as it changes) */
boolean game_engine_king_read_network_state(
	byte const *buffer,
	long size,
	boolean first)
{
	struct king_globals state;
	long team_index;

	if (size != (long)sizeof(state))
		return FALSE;
	csmemcpy(&state, buffer, sizeof(state));
	for (team_index = 0; team_index < (long)NUMBEROF(state.score); team_index++)
	{
		if (!first)
			king_client_score_sounds(team_index, king_globals.score[team_index], state.score[team_index]);
	}
	csmemcpy(king_globals.score, state.score, sizeof(king_globals.score));
	csmemcpy(king_globals.score_tick, state.score_tick, sizeof(king_globals.score_tick));
	king_globals.hill_timer = state.hill_timer;
	if (state.hill_id != king_globals.hill_id)
	{
		king_globals.hill_id = state.hill_id;
		find_hill();
		if (!first)
			game_engine_play_multiplayer_sound(_multiplayer_sound_hill_move);
	}
	return TRUE;
}

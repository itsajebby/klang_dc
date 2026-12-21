/*
MODELS.C

symbols in this file:
00112DB0 0430:
	_render_model_parts (0000)
001131E0 0110:
	_model_interpolate_node_orientations (0000)
001132F0 0090:
	_model_get_node_orientations (0000)
00113380 0140:
	_model_get_node_matrices (0000)
001134C0 0110:
	_model_node_matrices_from_orientations (0000)
001135D0 00a0:
	_model_find_marker (0000)
00113670 0030:
	_model_get_default_inverse_matrix (0000)
001136A0 0070:
	_model_find_node (0000)
00113710 0010:
	_model_geometry_part_build_tangent_matrices (0000)
00113720 0860:
	_render_model (0000)
00113F80 01d0:
	_model_get_marker_by_name (0000)
00114150 0070:
	_model_build_tangent_matrices (0000)
0027F98C 000d:
	??_C@_0N@PBHIAIOK@render_model?$AA@ (0000)
0027F9A0 0061:
	??_C@_0GB@CAHPCM@part?9?$DOcentroid_secondary_node_in@ (0000)
0027FA08 005d:
	??_C@_0FN@MLJHGCND@part?9?$DOcentroid_primary_node_inde@ (0000)
0027FA68 002c:
	??_C@_0CM@MBIKHGBC@?$CBTEST_FLAG?$CIflags?0?5_render_model_@ (0000)
0027FA94 001f:
	??_C@_0BP@PJEILNMK@c?3?2halo?2SOURCE?2models?2models?4c?$AA@ (0000)
0027FAB4 001e:
	??_C@_0BO@FFDGBNA@node?9?$DOparent_node_index?$CB?$DNNONE?$AA@ (0000)
0027FAD8 0064:
	??_C@_0GE@EAOMEKOC@?$CIactual_detail_level_index?5?$DO?$DN?50?$CJ@ (0000)
0027FB3C 001e:
	??_C@_0BO@INPHBEBB@actual_detail_level_index?5?$DO?50?$AA@ (0000)
0027FB60 0060:
	??_C@_0GA@CEBIGMGH@geometry_detail_level_index?$DO?$DN0?5?$CG@ (0000)
0027FBC0 0009:
	??_C@_08OEDKDIOB@lighting?$AA@ (0000)
0027FBD0 0073:
	??_C@_0HD@NKPBNIND@object_marker?9?$DOnode_index?$DO?$DN0?5?$CG?$CG?5@ (0000)
0027FC44 0008:
	??_C@_07LGFKJAB@markers?$AA@ (0000)
0027FC4C 000e:
	??_C@_0O@BKFGBDDJ@node_matrices?$AA@ (0000)
0030A390 05f8:
	_render_model_section (0000)
00456650 0088:
	_default_function_values (0000)
	_default_render_model_change_colors (0000)
	_default_render_model_effect (0000)
	_default_render_model_region_permutation_indices (0000)
*/

/* ---------- headers */

#include "cseries.h"
#include "cseries/errors.h"
#include "cseries/profile.h"
#include "models.h"

#include "model_definitions.h"

#include "game/game.h"
#include "math/real_math.h"
#include "objects/objects.h"
#include "rasterizer/rasterizer.h"
#include "rasterizer/rasterizer_geometry.h"
#include "render/render.h"
#include "render/render_debug.h"
#include "scenario/scenario.h"
#include "scenario/scenario_definitions.h"
#include "shaders/shader_definitions.h"
#include "shaders/shaders.h"
#include "rasterizer/rasterizer_console_vars.h"
#include "rasterizer/rasterizer_model_types.h"
/* port: model tags and static enclosure recognition at map initialization. */
#include "cache/cache_files.h"
#include "rasterizer/rasterizer_transparent_geometry.h"
#ifdef HALO_DREAMCAST
#include "dc_bench.h" /* port: (DC_PREP_COUNT, phase N7's probe) */
#else
#define DC_PREP_COUNT(item, amount) ((void)0)
#define DC_PREP_BEGIN(name) ((void)0)
#define DC_PREP_END(item, name) ((void)0)
#endif
#ifdef HALO_DC_MODEL_PARTS_COMPILED
#include "dc_xbox_native.h" /* port: (phase N22's part lists) */
#endif

/* ---------- constants */

enum
{
	NUMBER_OF_DETAIL_LEVELS_PER_MODEL = 5,
	CORTANA_MODEL_NODE_LIST_CHECKSUM = 124371095,
};

enum
{
	_scenario_cortana_hack_bit = 0,
	_scenario_demo_ui_bit,
	NUMBER_OF_SCENARIO_FLAGS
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
	_render_model_immediate_bit = 0,
	_render_model_shadow_bit,
	_render_model_no_planar_fog_bit,
	_render_model_first_person_bit,
	NUMBER_OF_RENDER_MODEL_FLAGS
};

enum
{
	_render_model_pass_solid = 0,
	_render_model_pass_decal,
	_render_model_pass_transparent,
	NUMBER_OF_RENDER_MODEL_PASSES
};

enum
{
	_model_geometry_part_stripped_bit = 0,
	_model_geometry_part_local_nodes_bit,
	NUMBER_OF_MODEL_GEOMETRY_PART_FLAGS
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
	_shader_model_detail_after_reflection_bit = 0,
	_shader_model_two_sided_bit,
	_shader_model_not_alpha_tested_bit,
	_shader_model_alpha_blended_decal_bit,
	_shader_model_true_atmospheric_fog_bit,
	_shader_model_nocull_two_sided_bit,
	NUMBER_OF_SHADER_MODEL_FLAGS
};

/* ---------- macros */

/* ---------- structures */

struct model_shader_reference
{
	struct tag_reference shader;
	short permutation_index;
	word pad;
	long unused[3];
};

struct model_geometry
{
	byte reserved[0x24];
	struct tag_block parts;
};

struct model_geometry_part
{
	unsigned long flags;
	short shader_index;
	char previous_part_index;
	char next_part_index;
	short centroid_primary_node_index;
	short centroid_secondary_node_index;
	real centroid_primary_node_weight;
	real centroid_secondary_node_weight;
	real_point3d centroid;
	struct tag_block uncompressed_vertices;
	struct tag_block compressed_vertices;
	struct tag_block triangles;
	struct triangle_buffer triangle_buffer;
	struct vertex_buffer vertex_buffer;
};

typedef char verify_model_shader_reference_size[sizeof(struct model_shader_reference) == 0x20 ? 1 : -1];
typedef char verify_model_geometry_part_size[sizeof(struct model_geometry_part) == 0x68 ? 1 : -1];

struct shader_model_definition
{
	struct shader shader;
	word flags;
	short type;
	byte reserved_before_translucency[0xC];
	real translucency;
};

struct render_sort_filth
{
	short *previous_group_presorted_index_reference;
	short *next_group_presorted_index_reference;
	short group_index;
	short next_part_index;
	short part_index;
	word pad;
};

typedef char verify_render_model_effect_size[sizeof(struct render_model_effect) == 0x28 ? 1 : -1];
typedef char verify_rasterizer_model_begin_parameters_size[sizeof(struct rasterizer_model_begin_parameters) == 0xCC ? 1 : -1];

/* ---------- prototypes */

#include "rasterizer/rasterizer_models.h"

static void render_model_parts(
	struct model const *model,
	char const *region_permutation_indices,
	short region_permutation_count,
	struct render_skinning const *skinning,
	long object_index,
	short geometry_detail_level_index,
	short forced_shader_permutation_index,
	long flags);
static void model_geometry_part_build_tangent_matrices(
	struct model_geometry_part *part);
static void model_data_error(
	struct model const *model,
	char const *problem);

/* ---------- globals */

extern boolean rasterizer_model_cortana_hack;

extern boolean render_model_nodes;
extern boolean render_model_markers;
extern boolean render_model_vertex_counts;
extern boolean render_model_index_counts;
extern boolean render_model_no_geometry;

static real default_function_values[MAXIMUM_FUNCTION_VALUES_PER_MODEL] = { 0 };
static real_rgb_color default_render_model_change_colors[MAXIMUM_CHANGE_COLORS_PER_MODEL] = { 0 };
static struct render_model_effect default_render_model_effect = { 0 };
static char default_render_model_region_permutation_indices[MAXIMUM_REGIONS_PER_MODEL] = { 0 };

static struct profile_section render_model_section = { "render_model", NONE, TRUE };

/* port: (lever S, N67) the next render_model call's relative node matrices, made by its caller (a static scenery
object's, once): used in place of those the call makes, which are the same */
static real_matrix4x3 const *render_model_kept_relative_matrices = NULL;

void render_model_use_relative_matrices(
	real_matrix4x3 const *relative_node_matrices)
{
	render_model_kept_relative_matrices = relative_node_matrices;
}

#if defined(HALO_DC_RELATIVE_ONCE) || defined(HALO_DC_N72_AB) || defined(HALO_DC_MATRIX_UNROLLED_AB)
/* port: a model's relative node matrices made once a frame (build.py
--relative-once; the A/B disc's window --n72-ab; N75's world blend, as
counted 2026-11-05): render_model makes each node's world matrix times its
default inverse for every view that draws the model, and none of it is the
camera's (at CTF 4p, 0.74 model ms a frame of matrix4x3_multiply in the
views' preparation). Kept for the frame by their inputs: a later draw of
the same model whose node matrices are the same bytes (wherever they are)
takes the products the first made. The same products */
#define RELATIVE_ONCE_BUILT 1
#if defined(HALO_DC_N72_AB) || defined(HALO_DC_MATRIX_UNROLLED_AB)
/* (N100's --matrix-unrolled-ab reads it too: its window "ro") */
extern unsigned int dc_ab_flags3;
#define RELATIVE_ONCE (dc_ab_flags3 & (1u << 2))
#else
#define RELATIVE_ONCE 1
#endif
enum
{
	/* (each kept draw's inputs, then its products: 7.8 KB, the heap's
	margin on the network disc's Damnation and on Sidewinder being small;
	a draw past it made as before) */
	RELATIVE_ARENA_MATRICES = 150,
	RELATIVE_ENTRIES = 40,
};

static struct relative_entry
{
	long model_index;
	real_matrix4x3 const *node_matrices;
	short node_count;
	short first;
} relative_entries[RELATIVE_ENTRIES];
static real_matrix4x3 relative_arena[RELATIVE_ARENA_MATRICES];
static unsigned long relative_frame = ~0UL;
static short relative_used, relative_entry_count;

static real_matrix4x3 const *relative_once(
	long model_index,
	struct model *model,
	real_matrix4x3 const *node_matrices,
	short node_count,
	real_matrix4x3 *products)
{
	/* (the game's time: the same for every view of a frame; the products
	are taken only for the same inputs, so a frame with no tick keeps them
	safely) */
	unsigned long frame = (unsigned long)game_time_get();
	short entry_index, node_index;

	if (frame != relative_frame)
	{
		relative_frame = frame;
		relative_used = 0;
		relative_entry_count = 0;
	}
	for (entry_index = 0; entry_index<relative_entry_count; entry_index++)
	{
		struct relative_entry const *entry = &relative_entries[entry_index];

		if (entry->model_index==model_index && entry->node_count==node_count &&
			!memcmp(&relative_arena[entry->first], node_matrices, node_count*sizeof(real_matrix4x3)))
		{
			return &relative_arena[entry->first+node_count];
		}
	}
	for (node_index = 0; node_index<node_count; node_index++)
	{
		struct model_node *node = TAG_BLOCK_GET_ELEMENT(&model->nodes, node_index, struct model_node);

		matrix4x3_multiply(
			&node_matrices[node_index],
			&node->runtime_default_inverse_matrix,
			&products[node_index]);
	}
	if (relative_entry_count<RELATIVE_ENTRIES && relative_used+2*node_count<=RELATIVE_ARENA_MATRICES)
	{
		struct relative_entry *entry = &relative_entries[relative_entry_count++];

		entry->model_index = model_index;
		entry->node_matrices = node_matrices;
		entry->node_count = node_count;
		entry->first = relative_used;
		memcpy(&relative_arena[relative_used], node_matrices, node_count*sizeof(real_matrix4x3));
		memcpy(&relative_arena[relative_used+node_count], products, node_count*sizeof(real_matrix4x3));
		relative_used += 2*node_count;
	}
	return products;
}
#endif

#if defined(HALO_DC_NODE_MATRICES_KEPT) || defined(HALO_DC_KS_AB)
/* port: (phase KS's RO2+, N205's: an internal note section 4; build.py --node-matrices-kept) a model's
relative node matrices (each node's world matrix times its default inverse) kept by object, model and frame: a later
view drawing the same object takes the products the first made, with no comparison of the inputs. The node matrices
are the tick's, and every view of a frame draws after it (the key's frame is the frames shown, dc_bench_frame). Not
the first person (its matrices are its own) nor a draw of no object. A frame past the table or the arena makes them as
before. --node-matrices-kept-check makes them again on every hit and compares the bytes */
#define NODE_MATRICES_KEPT_BUILT 1
extern volatile unsigned long halo_dc_frames_presented; /* (dc_bench.c) */
enum
{
	NMK_SLOTS = 128, /* (a power of two) */
	NMK_PROBES = 8,
	/* (the most a frame needed at the 4v fights' checks: 141; a frame past it makes the rest as before) */
	NMK_ARENA = 192,
};

static struct nmk_slot
{
	unsigned long frame;
	long object;
	long model_index;
	real_matrix4x3 const *node_matrices;
	short node_count;
	short first;
} nmk_slots[NMK_SLOTS];
static real_matrix4x3 nmk_arena[NMK_ARENA];
static unsigned long nmk_frame;
static short nmk_used;
#ifdef HALO_DC_NODE_MATRICES_KEPT_CHECK
static unsigned long nmk_hits, nmk_differ, nmk_made, nmk_full;
#endif

static void nmk_make(
	struct model *model,
	real_matrix4x3 const *node_matrices,
	short node_count,
	real_matrix4x3 *products)
{
	short node_index;

	for (node_index = 0; node_index<node_count; node_index++)
	{
		struct model_node *node = TAG_BLOCK_GET_ELEMENT(&model->nodes, node_index, struct model_node);

		MATRIX4X3_MULTIPLY_RENDER( /* port: (small-wins RX-F) */
			&node_matrices[node_index],
			&node->runtime_default_inverse_matrix,
			&products[node_index]);
	}
}

static real_matrix4x3 const *node_matrices_kept(
	long object,
	long model_index,
	struct model *model,
	real_matrix4x3 const *node_matrices,
	short node_count,
	real_matrix4x3 *products)
{
	/* (+1: a slot never written has frame 0) */
	unsigned long frame = halo_dc_frames_presented + 1;
	unsigned long slot = ((unsigned long)object * 2654435761UL ^ (unsigned long)model_index) & (NMK_SLOTS - 1);
	int probe;

	if (frame != nmk_frame)
	{
		nmk_frame = frame;
		nmk_used = 0;
	}
	for (probe = 0; probe<NMK_PROBES; probe++, slot = (slot + 1) & (NMK_SLOTS - 1))
	{
		struct nmk_slot *entry = &nmk_slots[slot];

		if (entry->frame!=frame)
		{
			if (nmk_used + node_count>NMK_ARENA)
				break;
			entry->frame = frame;
			entry->object = object;
			entry->model_index = model_index;
			entry->node_matrices = node_matrices;
			entry->node_count = node_count;
			entry->first = nmk_used;
			nmk_used += node_count;
			nmk_make(model, node_matrices, node_count, &nmk_arena[entry->first]);
#ifdef HALO_DC_NODE_MATRICES_KEPT_CHECK
			nmk_made++;
#endif
			return &nmk_arena[entry->first];
		}
		if (entry->object==object && entry->model_index==model_index && entry->node_matrices==node_matrices &&
			entry->node_count==node_count)
		{
#ifdef HALO_DC_NODE_MATRICES_KEPT_CHECK
			nmk_make(model, node_matrices, node_count, products);
			nmk_hits++;
			if (memcmp(products, &nmk_arena[entry->first], node_count*sizeof(real_matrix4x3)))
			{
				nmk_differ++;
				printf("node-matrices-kept-check: DIFFER object=%ld model=%ld frame=%lu\n", object, model_index,
					(unsigned long)halo_dc_frames_presented);
			}
			if ((nmk_hits & 4095)==1)
			{
				printf("node-matrices-kept-check: %lu hits compared, %lu differ (%lu made, %lu past the table, %d "
					"matrices this frame)\n", nmk_hits, nmk_differ, nmk_made, nmk_full, (int)nmk_used);
			}
#endif
			return &nmk_arena[entry->first];
		}
	}
#ifdef HALO_DC_NODE_MATRICES_KEPT_CHECK
	nmk_full++;
#endif
	nmk_make(model, node_matrices, node_count, products);
	return products;
}
#endif

/* ---------- private code */

#ifdef HALO_DC_MODEL_PARTS_COMPILED
/* port: phase N22 (an internal note): a
geometry's parts as render_model_parts walks them, listed at its first draw
and kept for the map (dc_xbox_native.h): each part's shader by its index, the
pass it is drawn in, the parts not drawn left out. The tags do not change
while the map is loaded */
static struct dc_model_part_list const *model_geometry_part_list(
	struct model const *model,
	struct model_geometry *geometry)
{
	struct dc_model_part_list *list = dc_model_part_list_find(geometry);
	short part_index, count = 0;

	if (list)
	{
		return list;
	}
	if (!(list = dc_model_part_list_new(geometry, (short)geometry->parts.count)))
	{
		return NULL;
	}
	for (part_index = 0; part_index<geometry->parts.count; part_index++)
	{
		struct model_geometry_part *part = TAG_BLOCK_GET_ELEMENT(&geometry->parts, part_index, struct model_geometry_part);
		struct model_shader_reference *shader_reference;
		struct dc_model_part *entry;
		struct shader *shader;

		if (!VALID_INDEX(part->shader_index, model->shaders.count))
		{
			model_data_error(model, "shader");
			continue;
		}
		shader_reference = TAG_BLOCK_GET_ELEMENT(&model->shaders, part->shader_index, struct model_shader_reference);
		shader = shader_definition_get(shader_reference->shader.index);
		if (!shader_type_is_valid_for_model(shader->base.type) || TEST_FLAG(part->flags, _model_geometry_part_stripped_bit))
		{
			continue;
		}
		entry = &list->parts[count++];
		entry->part = part;
		entry->shader = shader;
		entry->triangle_buffer = &part->triangle_buffer;
		entry->vertex_buffer = &part->vertex_buffer;
		entry->triangle_count = part->triangle_buffer.count;
		entry->permutation_index = shader_reference->permutation_index;
		entry->part_index = part_index;
		if (shader_type_is_transparent(shader->base.type))
		{
			entry->pass = DC_MODEL_PART_TRANSPARENT;
		}
		else if (shader->base.type==_shader_type_model &&
			TEST_FLAG(((struct shader_model_definition *)shader_get_and_verify_type(shader, _shader_type_model))->flags, _shader_model_alpha_blended_decal_bit))
		{
			entry->pass = DC_MODEL_PART_DECAL;
		}
		else
		{
			entry->pass = DC_MODEL_PART_SOLID;
		}
		list->pass_counts[entry->pass]++;
	}
	list->count = count;

	return list;
}

#ifdef DC_NATIVE_FIXTURES_BUILT
/* port: (phase LDB's LD3, render_model_static) set while an inert fixture's transparent parts are submitted: by
rasterizer_model_port_transparent_submit, for these parameters, without the Xbox begin */
static struct rasterizer_model_begin_parameters const *transparent_parts_lean;
struct transparent_geometry_group *rasterizer_model_port_transparent_submit(
	struct rasterizer_model_begin_parameters const *parameters, struct shader *shader, short shader_permutation_index,
	struct triangle_buffer const *triangle_buffer, long triangle_count, struct vertex_buffer const *vertex_buffer,
	real_point3d const *centroid);
boolean light_fixture_port_inert(long object_index); /* (device_light_fixtures.c) */

/* (phase LDB's LD3: a fixture's lists may hold transparent parts, not linked to another part and not decals) */
static boolean static_fixture_parts(
	struct dc_model_part_list const *list)
{
	short index;

	for (index = 0; index < list->count; index++)
	{
		struct dc_model_part const *entry = &list->parts[index];
		struct model_geometry_part const *part = entry->part;

		if (entry->pass == DC_MODEL_PART_TRANSPARENT && (!entry->shader || shader_is_decal(entry->shader) ||
			part->next_part_index > 0 || part->previous_part_index >= 0))
			return FALSE;
	}
	return TRUE;
}
#endif

/* port: (phase N22) render_model_parts' transparent pass over the lists: each transparent part submitted, its sort
links made; render_model_parts_compiled's, and (phase FO's O) render_model_lean's for a model with transparent parts */
static void render_model_transparent_parts(
	struct dc_model_part_list const *const *lists,
	short list_count,
	struct render_skinning const *skinning,
	short forced_shader_permutation_index,
	long flags)
{
	struct render_sort_filth sort_filth[MAXIMUM_PARTS_PER_MODEL_GEOMETRY];
	boolean immediate = TEST_FLAG(flags, _render_model_immediate_bit);
	short sort_filth_count = 0;
	short list_index, i, j;

	for (list_index = 0; list_index<list_count; list_index++)
	{
		struct dc_model_part_list const *list = lists[list_index];

		for (i = 0; i<list->count; i++)
		{
			struct dc_model_part const *entry = &list->parts[i];
			struct model_geometry_part const *part = entry->part;
			short centroid_node_index;
			real_point3d centroid;

			if (entry->pass!=DC_MODEL_PART_TRANSPARENT)
			{
				continue;
			}
#ifdef HALO_DC_FAR_TRANSPARENT_CUT
			/* port: (phase VL's FV3, --far-transparent-cut) a vehicle under 20 px in this view (render_objects.c sets
			its size; REAL_MAX for any other draw): its transparent parts (the Warthog's lights and windshield, a pixel or
			two there) not drawn */
			{
				extern real halo_dc_far_vehicle_pixels;

#ifdef HALO_DC_PROBE_VL
				if (DC_VL(DC_VL_FV) && halo_dc_far_vehicle_pixels < 20.0f)
#else
				if (halo_dc_far_vehicle_pixels < 20.0f)
#endif
					continue;
			}
#endif
			/* port: (FPX's probe window, --fp-parts-ab: the first person's screens left out) */
			if (DC_FP_PART_HIDE(DC_AB3_FP_HIDE_SCREENS) && TEST_FLAG(flags, _render_model_first_person_bit))
			{
				continue;
			}
#ifdef HALO_DC_PROBE_TP_NAMES
			/* PROBE (phase N128): each transparent part's shader, first person or not, its triangles and draws so
			far, every 1,000th draw and the first of each */
			{
				extern char const *halo_dc_probe_tag_name_of(void const *data);
				static struct { void const *shader; int fp; long draws; long triangles; } seen[48];
				static int seen_count;
				static long all;
				int k, fp = TEST_FLAG(flags, _render_model_first_person_bit) ? 1 : 0;

				for (k = 0; k < seen_count && (seen[k].shader != entry->shader || seen[k].fp != fp); k++)
					;
				if (k == seen_count && k < 48)
				{
					seen[k].shader = entry->shader;
					seen[k].fp = fp;
					seen_count++;
				}
				if (k < 48)
				{
					seen[k].draws++;
					seen[k].triangles += entry->triangle_count;
				}
				if (++all % 1000 == 0)
				{
					for (k = 0; k < seen_count; k++)
						printf("halo: tp: %s fp=%d draws=%ld triangles a draw=%ld\n",
							halo_dc_probe_tag_name_of(seen[k].shader), seen[k].fp, seen[k].draws,
							seen[k].draws ? seen[k].triangles / seen[k].draws : 0);
				}
			}
#endif
			centroid_node_index = VALID_INDEX(part->centroid_primary_node_index, skinning->node_matrix_count) ?
				part->centroid_primary_node_index :
				0;
			matrix4x3_transform_point(&skinning->node_matrices[centroid_node_index], &part->centroid, &centroid);
#ifdef DC_NATIVE_FIXTURES_BUILT
			if (transparent_parts_lean)
			{
				/* (phase LDB's LD3: a fixture's part, never linked to another: render_model_static) */
				rasterizer_model_port_transparent_submit(transparent_parts_lean, entry->shader,
					forced_shader_permutation_index ? forced_shader_permutation_index : entry->permutation_index,
					entry->triangle_buffer, entry->triangle_count, entry->vertex_buffer, &centroid);
				if (sort_filth_count<MAXIMUM_PARTS_PER_MODEL_GEOMETRY)
					sort_filth[sort_filth_count].group_index = NONE;
			}
			else
#endif
			rasterizer_model_transparent_geometry_submit(
				entry->shader,
				forced_shader_permutation_index ? forced_shader_permutation_index : entry->permutation_index,
				entry->triangle_buffer,
				NONE,
				entry->triangle_count,
				entry->vertex_buffer,
				NONE,
				&centroid,
				sort_filth_count<MAXIMUM_PARTS_PER_MODEL_GEOMETRY ? &sort_filth[sort_filth_count] : NULL);

			if (sort_filth_count<MAXIMUM_PARTS_PER_MODEL_GEOMETRY &&
				sort_filth[sort_filth_count].group_index!=NONE &&
				!immediate &&
				(part->next_part_index>0 || part->previous_part_index>=0))
			{
				sort_filth[sort_filth_count].part_index = entry->part_index;
				sort_filth[sort_filth_count].next_part_index = part->next_part_index;
				sort_filth_count++;
			}
		}
	}
	for (i = 0; i<sort_filth_count; i++)
	{
		for (j = 0; j<sort_filth_count; j++)
		{
			if (sort_filth[i].next_part_index==sort_filth[j].part_index && sort_filth[i].next_part_index>0)
			{
				*sort_filth[i].next_group_presorted_index_reference = sort_filth[j].group_index;
				*sort_filth[j].previous_group_presorted_index_reference = sort_filth[i].group_index;
				break;
			}
		}
	}
}

#ifdef HALO_DC_FP_SCREENS_OPAQUE_BUILT
/* port: phase FPS (build.py --fp-screens-opaque; dc_xbox_native.c's fp_screens): the frames of the first person's
numeric screens, each its model's k-th numeric chicago shader reference, as the transparent draw binds a numeric
group's map (rasterizer_xbox_transparent_geometry.c: the countdown's, or the counter's digit of its function, the
shader reference's permutation the digit's place), from the model's function values; for the converter's composite
part (--trim-fp-screens-opaque), which moves each screen's vertices to its frame's cell */
static void fp_screens_frames(
	struct model const *model,
	struct render_animation const *animation)
{
	unsigned char frames[DC_FP_SCREENS_SLOTS];
	int slot = 0;
	short k;

	csmemset(frames, 0, sizeof(frames));
	for (k = 0; k < model->shaders.count && slot < DC_FP_SCREENS_SLOTS; k++)
	{
		struct model_shader_reference *reference = TAG_BLOCK_GET_ELEMENT(&model->shaders, k,
			struct model_shader_reference);
		struct shader *shader;
		int frame;

		if (reference->shader.index == NONE)
			continue;
		shader = shader_definition_get(reference->shader.index);
		if (!shader || (frame = dc_fp_numeric_chicago_frame(shader, reference->permutation_index,
			animation ? animation->values : NULL)) < 0)
			continue;
		frames[slot++] = (unsigned char)frame;
#ifdef HALO_DC_FP_SCREENS_OPAQUE_CHECK
		dc_native_fp_screens_expect(animation ? animation->values : NULL, shader, reference->permutation_index, frame);
#endif
	}
	dc_native_fp_screens_frames(frames, slot);
}
#endif

/* port: phase N22: render_model_parts by the geometries' lists, its solid
and decal parts in one native call (dc_native_model_parts_draw), its
transparent ones submitted as before. FALSE: not taken (the switch off, a
shadow, a debug display, no memory), and nothing is drawn. (Phase FPS: the
model's animation, for the first person's screens' frames) */
static boolean render_model_parts_compiled(
	struct model const *model,
	char const *region_permutation_indices,
	short region_permutation_count,
	struct render_skinning const *skinning,
	short geometry_detail_level_index,
	short forced_shader_permutation_index,
	long flags,
	struct render_animation const *animation)
{
	struct dc_model_part_list const *lists[MAXIMUM_REGIONS_PER_MODEL];
	short region_count = (short)MIN(MIN(model->regions.count, region_permutation_count), MAXIMUM_REGIONS_PER_MODEL);
	short list_count = 0, transparent_count = 0;
	short region_index;

	if (!dc_model_parts_compiled || TEST_FLAG(flags, _render_model_shadow_bit) || render_model_no_geometry ||
		rasterizer_debug_options.debug_model_vertices_enabled)
	{
		return FALSE;
	}
	/* (render_model_parts' walk of the regions, its reports as it makes
	them) */
	for (region_index = 0; region_index<region_count; region_index++)
	{
		struct model_region *region = TAG_BLOCK_GET_ELEMENT(&model->regions, region_index, struct model_region);
		char permutation_index = region_permutation_indices[region_index];
		struct model_region_permutation *permutation;
		short geometry_index;

		if (permutation_index==NONE)
		{
			continue;
		}
		if (!VALID_INDEX(permutation_index, region->permutations.count))
		{
			model_data_error(model, "region permutation");
			continue;
		}
		permutation = TAG_BLOCK_GET_ELEMENT(&region->permutations, permutation_index, struct model_region_permutation);
		geometry_index = permutation->geometry_indices[geometry_detail_level_index];
		if (geometry_index==NONE)
		{
			continue;
		}
		if (!VALID_INDEX(geometry_index, model->geometries.count))
		{
			model_data_error(model, "geometry");
			continue;
		}
		if (!(lists[list_count] = model_geometry_part_list(model,
			TAG_BLOCK_GET_ELEMENT(&model->geometries, geometry_index, struct model_geometry))))
		{
			return FALSE;
		}
		transparent_count += lists[list_count]->pass_counts[DC_MODEL_PART_TRANSPARENT];
		list_count++;
	}

#ifdef HALO_DC_FP_SCREENS_OPAQUE_BUILT
	if (TEST_FLAG(flags, _render_model_first_person_bit))
		fp_screens_frames(model, animation);
#else
	(void)animation;
#endif
	dc_native_model_parts_draw(lists, list_count, forced_shader_permutation_index);

	if (!transparent_count)
	{
		return TRUE;
	}
	render_model_transparent_parts(lists, list_count, skinning, forced_shader_permutation_index, flags);

	return TRUE;
}
#endif

static void render_model_parts(
	struct model const *model,
	char const *region_permutation_indices,
	short region_permutation_count,
	struct render_skinning const *skinning,
	long object_index,
	short geometry_detail_level_index,
	short forced_shader_permutation_index,
	long flags)
{
	boolean immediate = TEST_FLAG(flags, _render_model_immediate_bit);
	short last_pass = TEST_FLAG(flags, _render_model_shadow_bit) ? _render_model_pass_solid : _render_model_pass_transparent;
	struct render_sort_filth sort_filth[MAXIMUM_PARTS_PER_MODEL_GEOMETRY];
	real_point3d centroid;
	short pass;

	for (pass = _render_model_pass_solid; pass<=last_pass; pass++)
	{
		short sort_filth_count = 0;
		short region_index;
		short i, j;
		/* port: no more regions than the permutations passed in hold: an
		object's MAXIMUM_REGIONS_PER_OBJECT, or the default's
		MAXIMUM_REGIONS_PER_MODEL (a map's count; retail models have 8 at
		most) */
		short region_count = (short)MIN(model->regions.count, region_permutation_count);

		for (region_index = 0; region_index<region_count; region_index++)
		{
			struct model_region *region = TAG_BLOCK_GET_ELEMENT(&model->regions, region_index, struct model_region);
			char permutation_index = region_permutation_indices[region_index];

			if (permutation_index!=NONE)
			{
				struct model_region_permutation *permutation;
				short geometry_index;

				/* port: a permutation the region has, and a geometry the model
				has (a map's indices); a bad one draws nothing */
				if (!VALID_INDEX(permutation_index, region->permutations.count))
				{
					model_data_error(model, "region permutation");
					continue;
				}
				permutation = TAG_BLOCK_GET_ELEMENT(
					&region->permutations,
					permutation_index,
					struct model_region_permutation);
				geometry_index = permutation->geometry_indices[geometry_detail_level_index];
				if (geometry_index!=NONE && !VALID_INDEX(geometry_index, model->geometries.count))
				{
					model_data_error(model, "geometry");
					continue;
				}

				if (!render_model_no_geometry && geometry_index!=NONE)
				{
					struct model_geometry *geometry = TAG_BLOCK_GET_ELEMENT(&model->geometries, geometry_index, struct model_geometry);
					short part_index;

					for (part_index = 0; part_index<geometry->parts.count; part_index++)
					{
						struct model_geometry_part *part = TAG_BLOCK_GET_ELEMENT(&geometry->parts, part_index, struct model_geometry_part);
						struct model_shader_reference *shader_reference;
						struct shader *shader;

						/* port: a shader the model has (a map's index); a part
						without one isn't drawn */
						if (!VALID_INDEX(part->shader_index, model->shaders.count))
						{
							model_data_error(model, "shader");
							continue;
						}
						shader_reference = TAG_BLOCK_GET_ELEMENT(
							&model->shaders,
							part->shader_index,
							struct model_shader_reference);
						shader = shader_definition_get(shader_reference->shader.index);

						if (shader_type_is_valid_for_model(shader->base.type) &&
							!TEST_FLAG(part->flags, _model_geometry_part_stripped_bit))
						{
							if (shader_type_is_transparent(shader->base.type))
							{
								if (pass==_render_model_pass_transparent)
								{
									/* port: the root's matrix for a node the model
									doesn't have (a map's index) */
									short centroid_node_index = VALID_INDEX(part->centroid_primary_node_index, skinning->node_matrix_count) ?
										part->centroid_primary_node_index :
										0;

									match_assert("c:\\halo\\SOURCE\\models\\models.c", 442, !TEST_FLAG(flags, _render_model_shadow_bit));
									match_assert(
										"c:\\halo\\SOURCE\\models\\models.c",
										445,
										part->centroid_primary_node_index>=0 && part->centroid_primary_node_index<model->nodes.count);
									match_assert(
										"c:\\halo\\SOURCE\\models\\models.c",
										446,
										part->centroid_secondary_node_index>=0 && part->centroid_secondary_node_index<model->nodes.count);

									matrix4x3_transform_point(
										&skinning->node_matrices[centroid_node_index],
										&part->centroid,
										&centroid);
									rasterizer_model_transparent_geometry_submit(
										shader,
										forced_shader_permutation_index ? forced_shader_permutation_index : shader_reference->permutation_index,
										&part->triangle_buffer,
										NONE,
										part->triangle_buffer.count,
										&part->vertex_buffer,
										NONE,
										&centroid,
										/* port: no sort record once all of sort_filth is
										used (it wrote one past it) */
										sort_filth_count<MAXIMUM_PARTS_PER_MODEL_GEOMETRY ? &sort_filth[sort_filth_count] : NULL);

									if (sort_filth_count<MAXIMUM_PARTS_PER_MODEL_GEOMETRY &&
										sort_filth[sort_filth_count].group_index!=NONE &&
										!immediate &&
										/* port: part zero can head a link
										(models_fix_transparent_part_links); no stock
										model's part has a previous part of 0 */
										(part->next_part_index>0 || part->previous_part_index>=0))
									{
										sort_filth[sort_filth_count].part_index = part_index;
										sort_filth[sort_filth_count].next_part_index = part->next_part_index;
										sort_filth_count++;
									}
								}
							}
							else if (shader->base.type==_shader_type_model &&
								TEST_FLAG(((struct shader_model_definition *)shader_get_and_verify_type(shader, _shader_type_model))->flags, _shader_model_alpha_blended_decal_bit))
							{
								if (pass==_render_model_pass_decal)
								{
									match_assert("c:\\halo\\SOURCE\\models\\models.c", 491, !TEST_FLAG(flags, _render_model_shadow_bit));

									rasterizer_model_draw(
										shader,
										forced_shader_permutation_index ? forced_shader_permutation_index : shader_reference->permutation_index,
										&part->triangle_buffer,
										NONE,
										part->triangle_buffer.count,
										&part->vertex_buffer,
										NONE);
								}
							}
							else if (pass==_render_model_pass_solid)
							{
								if (TEST_FLAG(flags, _render_model_shadow_bit))
								{
									rasterizer_environment_shadow_model_draw(
										shader,
										forced_shader_permutation_index ? forced_shader_permutation_index : shader_reference->permutation_index,
										&part->triangle_buffer,
										&part->vertex_buffer);
								}
								else
								{
									rasterizer_model_draw(
										shader,
										forced_shader_permutation_index ? forced_shader_permutation_index : shader_reference->permutation_index,
										&part->triangle_buffer,
										NONE,
										part->triangle_buffer.count,
										&part->vertex_buffer,
										NONE);
									rasterizer_debug_model_vertices(object_index, skinning, part);
								}
							}
						}
					}
				}
			}
		}

		for (i = 0; i<sort_filth_count; i++)
		{
			for (j = 0; j<sort_filth_count; j++)
			{
				if (sort_filth[i].next_part_index==sort_filth[j].part_index && sort_filth[i].next_part_index>0)
				{
					*sort_filth[i].next_group_presorted_index_reference = sort_filth[j].group_index;
					*sort_filth[j].previous_group_presorted_index_reference = sort_filth[i].group_index;
					break;
				}
			}
		}
	}

	return;
}

/* ---------- public code */

/* port: a pickup's energy inside its two-sided glass shell is drawn before
the shell with the engine's own part links (render_model_parts), as Halo CE
Restored's tags link them, so that the centroid sort cannot put it after the
glass; models with links of their own, skinned ones and those with other
transparent parts are left as they are */
static void model_geometry_fix_transparent_part_links(
	struct model const *model, struct model_geometry *geometry)
{
	short i, glass = NONE, energy = NONE, transparent_count = 0;
	struct model_geometry_part *parts = geometry->parts.address;

	if (model->nodes.count != 1 || geometry->parts.count < 2 ||
		geometry->parts.count > MAXIMUM_PARTS_PER_MODEL_GEOMETRY || !parts)
	{
		return;
	}
	for (i = 0; i < geometry->parts.count; ++i)
	{
		struct shader *shader;
		struct model_shader_reference const *reference;

		if (parts[i].flags || parts[i].previous_part_index != NONE || parts[i].next_part_index != NONE ||
			!VALID_INDEX(parts[i].shader_index, model->shaders.count))
		{
			return;
		}
		reference = TAG_BLOCK_GET_ELEMENT(&model->shaders, parts[i].shader_index, struct model_shader_reference);
		shader = shader_definition_get(reference->shader.index);
		if (shader_type_is_transparent(shader->base.type))
		{
			++transparent_count;
			if (shader->base.type == _shader_type_transparent_glass)
			{
				glass = i;
			}
			else if (shader->base.type == _shader_type_transparent_generic)
			{
				energy = i;
			}
		}
	}
	if (transparent_count == 2 && glass != NONE && energy != NONE &&
		rasterizer_transparent_geometry_is_enclosure(
			shader_definition_get(TAG_BLOCK_GET_ELEMENT(&model->shaders, parts[glass].shader_index, struct model_shader_reference)->shader.index),
			&parts[glass].vertex_buffer, &parts[glass].triangle_buffer,
			shader_definition_get(TAG_BLOCK_GET_ELEMENT(&model->shaders, parts[energy].shader_index, struct model_shader_reference)->shader.index),
			&parts[energy].vertex_buffer))
	{
		/* (a link to part zero is none: with the glass part zero, the two
		parts, which have no links of their own, change places) */
		if (glass == 0)
		{
			struct model_geometry_part swap = parts[glass];
			parts[glass] = parts[energy];
			parts[energy] = swap;
			glass = energy;
			energy = 0;
		}
		parts[energy].next_part_index = (char)glass;
		parts[glass].previous_part_index = (char)energy;
	}
}

/* port: the links of every model the map loaded (at its start: the meshes
do not change, and the next map's tags are loaded afresh) */
void models_fix_transparent_part_links(void)
{
	struct tag_iterator iterator;
	long index;

	tag_iterator_new(&iterator, MODELS_GROUP_TAG);
	while ((index = tag_iterator_next(&iterator)) != NONE)
	{
		struct model *model = model_definition_get(index);
		long geometry;
		for (geometry = 0; geometry < model->geometries.count; ++geometry)
		{
			model_geometry_fix_transparent_part_links(model,
				TAG_BLOCK_GET_ELEMENT(&model->geometries, geometry, struct model_geometry));
		}
	}
}

void model_interpolate_node_orientations(
	struct model const *model,
	struct real_orientation *original_node_orientations,
	struct real_orientation *target_node_orientations,
	short frame_index,
	short frame_count)
{
	real fraction = (real)(frame_index + 1) / (real)frame_count;
	real inverse_fraction = 1.f - fraction;
	short node_index;
	/* port: no more nodes than the engine's arrays hold (a map's count) */
	short node_count = (short)MIN(model->nodes.count, MAXIMUM_NODES_PER_MODEL);

	match_assert(
		"c:\\halo\\SOURCE\\models\\models.c",
		579,
		frame_count>0);
	match_assert(
		"c:\\halo\\SOURCE\\models\\models.c",
		580,
		frame_index<frame_count);

	for (node_index = 0; node_index < node_count; node_index++)
	{
		struct real_orientation *target = &target_node_orientations[node_index];
		struct real_orientation *original = &original_node_orientations[node_index];

		target->scale = original->scale * inverse_fraction + target->scale * fraction;
		quaternions_interpolate_and_normalize(
			&original->rotation,
			&target->rotation,
			fraction,
			&target->rotation);
		target->translation.x = original->translation.x * inverse_fraction + target->translation.x * fraction;
		target->translation.y = original->translation.y * inverse_fraction + target->translation.y * fraction;
		target->translation.z = original->translation.z * inverse_fraction + target->translation.z * fraction;
	}

	return;
}

void model_get_node_orientations(
	struct model const *model,
	real_orientation *node_orientations)
{
	short node_index;
	/* port: no more nodes than the engine's arrays hold (a map's count) */
	short node_count = (short)MIN(model->nodes.count, MAXIMUM_NODES_PER_MODEL);

	for (node_index = 0; node_index<node_count; node_index++)
	{
		struct model_node *node = TAG_BLOCK_GET_ELEMENT(&model->nodes, node_index, struct model_node);

		node_orientations[node_index].rotation = node->default_rotation;
		node_orientations[node_index].translation = node->default_translation;
		node_orientations[node_index].scale = 1.f;
	}

	return;
}

void model_get_node_matrices(
	struct model const *model,
	real_matrix4x3 *node_matrices,
	real_point3d const *origin,
	real_vector3d const *forward,
	real_vector3d const *up)
{
	short node_queue[MAXIMUM_NODES_PER_MODEL];
	short read_index, write_index;
	/* port: the nodes the queue and the matrices hold (a map's count) */
	short node_count = (short)MIN(model->nodes.count, MAXIMUM_NODES_PER_MODEL);

	/* port: a model without nodes has no matrices */
	if (node_count<=0)
	{
		return;
	}

	node_queue[0] = 0;
	read_index = 0;
	write_index = 1;

	while (read_index!=write_index)
	{
		short node_index = node_queue[read_index++];
		struct model_node *node = TAG_BLOCK_GET_ELEMENT(&model->nodes, node_index, struct model_node);
		real_matrix4x3 node_matrix;

		matrix4x3_from_point_and_quaternion(&node_matrix, &node->default_translation, &node->default_rotation);

		if (node_index == 0)
		{
			matrix4x3_from_point_and_vectors(
				&node_matrices[node_index],
				origin ? origin : global_origin3d,
				forward ? forward : global_forward3d,
				up ? up : global_up3d);
			matrix4x3_multiply(&node_matrices[node_index], &node_matrix, &node_matrices[node_index]);
		}
		else
		{
			short parent_node_index = node->parent_node_index;

			match_assert("c:\\halo\\SOURCE\\models\\models.c", 650, node->parent_node_index!=NONE);
			/* port: a parent the model doesn't have is the root (a map's index) */
			if (!VALID_INDEX(parent_node_index, node_count))
			{
				model_data_error(model, "node's parent");
				parent_node_index = 0;
			}
			matrix4x3_multiply(&node_matrices[parent_node_index], &node_matrix, &node_matrices[node_index]);
		}

		/* port: only nodes the model has, and no more than the queue holds (a
		map's links, which could go in a loop) */
		if (node->next_sibling_node_index!=NONE)
		{
			if (VALID_INDEX(node->next_sibling_node_index, node_count) && write_index<MAXIMUM_NODES_PER_MODEL)
			{
				node_queue[write_index++] = node->next_sibling_node_index;
			}
			else
			{
				model_data_error(model, "node's sibling");
			}
		}
		if (node->first_child_node_index!=NONE)
		{
			if (VALID_INDEX(node->first_child_node_index, node_count) && write_index<MAXIMUM_NODES_PER_MODEL)
			{
				node_queue[write_index++] = node->first_child_node_index;
			}
			else
			{
				model_data_error(model, "node's child");
			}
		}
	}

	return;
}

void model_node_matrices_from_orientations(
	struct model const *model,
	real_matrix4x3 *node_matrices,
	real_orientation const *node_orientations,
	real_point3d const *origin,
	real_vector3d const *forward,
	real_vector3d const *up)
{
	real_matrix4x3 root_matrix;
	/* port: the nodes the queue and the matrices hold (a map's count) */
	short node_count = (short)MIN(model->nodes.count, MAXIMUM_NODES_PER_MODEL);

	matrix4x3_from_point_and_vectors(&root_matrix, origin, forward, up);

	if (node_count>0)
	{
		short node_queue[MAXIMUM_NODES_PER_MODEL];
		short read_index = 0;
		short write_index = 1;

		node_queue[0] = 0;

		do
		{
			short node_index = node_queue[read_index++];
			struct model_node *node = TAG_BLOCK_GET_ELEMENT(&model->nodes, node_index, struct model_node);
			real_matrix4x3 const *parent_matrix = node_index==0 ? &root_matrix : &node_matrices[node->parent_node_index];
			real_matrix4x3 node_matrix;

			/* port: a parent the model doesn't have is the root (a map's index) */
			if (node_index!=0 && !VALID_INDEX(node->parent_node_index, node_count))
			{
				model_data_error(model, "node's parent");
				parent_matrix = &node_matrices[0];
			}

			matrix4x3_from_orientation(&node_matrix, &node_orientations[node_index]);
			matrix4x3_multiply(parent_matrix, &node_matrix, &node_matrices[node_index]);

			/* port: only nodes the model has, and no more than the queue holds
			(a map's links, which could go in a loop) */
			if (node->next_sibling_node_index!=NONE)
			{
				if (VALID_INDEX(node->next_sibling_node_index, node_count) && write_index<MAXIMUM_NODES_PER_MODEL)
				{
					node_queue[write_index++] = node->next_sibling_node_index;
				}
				else
				{
					model_data_error(model, "node's sibling");
				}
			}
			if (node->first_child_node_index!=NONE)
			{
				if (VALID_INDEX(node->first_child_node_index, node_count) && write_index<MAXIMUM_NODES_PER_MODEL)
				{
					node_queue[write_index++] = node->first_child_node_index;
				}
				else
				{
					model_data_error(model, "node's child");
				}
			}
		}
		while (read_index!=write_index);
	}

	return;
}

/* port: phase N58's E (build.py --marker-memo, or the A/B window of --small-wins-8-ab): the marker found by a model's
name kept for the next ask (the same model and name give the same index): a table of the last 32 asks, flushed when a map
is loaded or let go. --marker-memo-check searches again at each reuse and compares */
#if defined(HALO_DC_MARKER_MEMO) || defined(HALO_DC_MARKER_MEMO_CHECK)
#define MARKER_MEMO_BUILT 1
#define MARKER_MEMO 1
#elif defined(HALO_DC_SMALL_WINS_8_AB)
#include "dc_bench.h"
#define MARKER_MEMO_BUILT 1
#define MARKER_MEMO DC_AB3(DC_AB3_MARKER_MEMO)
#endif

#ifdef MARKER_MEMO_BUILT
enum
{
	MARKER_MEMO_ENTRIES = 32,
	MARKER_MEMO_NAME = 32,
};

struct marker_memo
{
	struct model const *model;
	short marker_index;
	char name[MARKER_MEMO_NAME];
};

static struct marker_memo marker_memos[MARKER_MEMO_ENTRIES];

void model_marker_memo_flush(
	void)
{
	memset(marker_memos, 0, sizeof(marker_memos));
}
#else
void model_marker_memo_flush(
	void)
{
}
#endif

static short model_find_marker_search(
	struct model *model,
	char const *name)
{
	{
		short lower_bound = 0;
		short upper_bound = (short)model->markers.count - 1;

		while (lower_bound <= upper_bound)
		{
			short marker_index = (short)((lower_bound + upper_bound) / 2);
			struct model_marker *marker = TAG_BLOCK_GET_ELEMENT(
				&model->markers,
				marker_index,
				struct model_marker);
			long comparison = _stricmp(name, marker->name);

			if (comparison == 0)
			{
				return marker_index;
			}
			if (comparison < 0)
			{
				upper_bound = marker_index - 1;
			}
			else
			{
				lower_bound = marker_index + 1;
			}
		}
	}

	return NONE;
}

short model_find_marker(
	long model_index,
	char const *name)
{
	if (model_index != NONE && name && *name)
	{
		struct model *model = model_definition_get(model_index);
#ifdef MARKER_MEMO_BUILT
		if (MARKER_MEMO)
		{
			struct marker_memo *memo = &marker_memos[(((unsigned long)model >> 4) + (unsigned char)name[0] * 31 +
				(unsigned char)name[1]) & (MARKER_MEMO_ENTRIES - 1)];
			short marker_index;

			if (memo->model == model && strcmp(memo->name, name) == 0)
			{
#ifdef HALO_DC_MARKER_MEMO_CHECK
				{
					static unsigned long reused, differences;

					if (model_find_marker_search(model, name) != memo->marker_index && differences++ < 8)
					{
						printf("marker-memo: DIFFERENCE for %s\n", name);
					}
					if (++reused % 500 == 1)
					{
						printf("marker-memo: %lu answers reused, %lu differences\n", reused, differences);
					}
				}
#endif
				return memo->marker_index;
			}
			marker_index = model_find_marker_search(model, name);
			if (strlen(name) < MARKER_MEMO_NAME)
			{
				memo->model = model;
				memo->marker_index = marker_index;
				strcpy(memo->name, name);
			}
			return marker_index;
		}
#endif
		return model_find_marker_search(model, name);
	}

	return NONE;
}

real_matrix4x3 *model_get_default_inverse_matrix(
	struct model *model,
	short node_index)
{
	struct model_node *node = TAG_BLOCK_GET_ELEMENT(&model->nodes, node_index, struct model_node);

	return &node->runtime_default_inverse_matrix;
}

short model_find_node(
	long model_index,
	char const *name)
{
	if (model_index!=NONE)
	{
		short node_index;
		struct model *model = model_definition_get(model_index);

		for (node_index = 0; node_index<model->nodes.count; node_index++)
		{
			struct model_node *node = TAG_BLOCK_GET_ELEMENT(&model->nodes, node_index, struct model_node);

			if (!csstrcmp(node->name, name))
			{
				return node_index;
			}
		}
	}

	return NONE;
}

short model_get_marker_by_name(
	long model_index,
	char const *name,
	byte const *region_permutations,
	short const *node_remapping_table,
	short node_count,
	real_matrix4x3 const *node_matrices,
	boolean mirrored_flag,
	struct object_marker *markers,
	short maximum_marker_count)
{
	short result = 0;
	short marker_index = model_find_marker(model_index, name);

	match_assert("c:\\halo\\SOURCE\\models\\models.c", 760, node_matrices);
	match_assert("c:\\halo\\SOURCE\\models\\models.c", 761, markers);

	if (marker_index!=NONE)
	{
		short i;

		struct model *model = model_definition_get(model_index);
		struct model_marker* marker = TAG_BLOCK_GET_ELEMENT(&model->markers, marker_index, struct model_marker);
		/* port: the nodes the matrices passed in hold (a map's counts) */
		short matrix_count = node_remapping_table ?
			(short)MIN(node_count, MAXIMUM_NODES_PER_MODEL) :
			(short)MIN(model->nodes.count, MAXIMUM_NODES_PER_MODEL);

		for (i =0; i<marker->instances.count; i++)
		{
			struct model_marker_instance* instance = TAG_BLOCK_GET_ELEMENT(&marker->instances, i, struct model_marker_instance);

			/* port: a marker on a region or node the model doesn't have is
			skipped (a map's indices); the permutations passed in are an
			object's (retail's markers are on regions 5 at most) */
			if ((region_permutations && instance->region_index>=MAXIMUM_REGIONS_PER_OBJECT) ||
				instance->node_index>=MIN(model->nodes.count, MAXIMUM_NODES_PER_MODEL))
			{
				model_data_error(model, "marker");
				continue;
			}

			if (!region_permutations ||
				region_permutations[instance->region_index]==instance->permutation_index)
			{
				struct object_marker *object_marker;
				short marker_node_index;

				if (result>=maximum_marker_count)
				{
					break;
				}

				marker_node_index = node_remapping_table ? node_remapping_table[instance->node_index] : instance->node_index;
				if (!VALID_INDEX(marker_node_index, matrix_count))
				{
					model_data_error(model, "marker");
					continue;
				}

				object_marker = &markers[result++];
				object_marker->node_index = marker_node_index;
				matrix4x3_from_point_and_quaternion(&object_marker->node_matrix, &instance->translation, &instance->rotation);
				match_assert(
					"c:\\halo\\SOURCE\\models\\models.c",
					785,
					object_marker->node_index>=0 && object_marker->node_index<(node_remapping_table ? node_count : model->nodes.count));
				
				matrix4x3_multiply(&node_matrices[object_marker->node_index], &object_marker->node_matrix, &object_marker->matrix);
				if (mirrored_flag)
				{
					negate_vector3d(&object_marker->matrix.left, &object_marker->matrix.left);
				}
			}
		}
	}

	return result;
}

void model_build_tangent_matrices(
	struct model *model)
{
	short geometry_index;

	for (geometry_index = 0; geometry_index < model->geometries.count; geometry_index++)
	{
		struct model_geometry *geometry = TAG_BLOCK_GET_ELEMENT(
			&model->geometries,
			geometry_index,
			struct model_geometry);
		short part_index;

		for (part_index = 0; part_index < geometry->parts.count; part_index++)
		{
			model_geometry_part_build_tangent_matrices(TAG_BLOCK_GET_ELEMENT(
				&geometry->parts,
				part_index,
				struct model_geometry_part));
		}
	}

	return;
}

static void model_geometry_part_build_tangent_matrices(
	struct model_geometry_part *part)
{
	return;
}

/* port: a map's model with an index past what it has */
static void model_data_error(
	struct model const *model,
	char const *problem)
{
	if (model_data_report_once(model))
	{
		error(
			_error_silent,
			"### ERROR a model (%ld nodes) has a bad %s index; it is skipped",
			model->nodes.count,
			problem);
	}

	return;
}

#if defined(HALO_DC_SCENERY_CULL) || defined(HALO_DC_SCENERY_CULL_AB) || defined(HALO_DC_SCENERY_CULL_LIST)
#include "bitmaps/bitmap_group.h"
/* port: (the scenery cull, build.py --scenery-cull) what a model is made of: the triangles of its parts that are
opaque and the triangles that are see-through (a transparent shader, or a model shader that is alpha tested and whose
base map has an alpha channel: a bitmap group made as explicit or interpolated alpha, 16 bit or 32 bit; a color-key
map, which an opaque texture is made as too, counts as opaque), over all its detail levels' geometries.
A part's triangles are counted as 1 when the converter left none. Returns the parts counted */
long model_see_through_census(
	long model_index,
	long *opaque_triangles,
	long *see_through_triangles)
{
	struct model const *model = model_definition_get(model_index);
	long geometry_index, parts = 0;

	*opaque_triangles = 0;
	*see_through_triangles = 0;
	for (geometry_index = 0; geometry_index < model->geometries.count; geometry_index++)
	{
		struct model_geometry *geometry = TAG_BLOCK_GET_ELEMENT(&model->geometries, geometry_index, struct model_geometry);
		long part_index;

		for (part_index = 0; part_index < geometry->parts.count; part_index++)
		{
			struct model_geometry_part *part = TAG_BLOCK_GET_ELEMENT(&geometry->parts, part_index, struct model_geometry_part);
			struct model_shader_reference const *reference;
			struct shader *shader;
			long triangles = part->triangle_buffer.count > 0 ? part->triangle_buffer.count : 1;
			boolean see_through;

			if (!VALID_INDEX(part->shader_index, model->shaders.count) || TEST_FLAG(part->flags, _model_geometry_part_stripped_bit))
			{
				continue;
			}
			reference = TAG_BLOCK_GET_ELEMENT(&model->shaders, part->shader_index, struct model_shader_reference);
			shader = shader_definition_get(reference->shader.index);
			see_through = shader_type_is_transparent(shader->base.type);
			if (!see_through && shader->base.type == _shader_type_model)
			{
				struct shader_model_definition const *shader_model =
					(struct shader_model_definition const *)shader_get_and_verify_type(shader, _shader_type_model);
				/* (the base map's reference: offset 0xB0, as dc_xbox_native.c asserts) */
				long base_map_index = *(long const *)((byte const *)shader_model + 0xB0);

				if (!TEST_FLAG(shader_model->flags, _shader_model_not_alpha_tested_bit) && base_map_index != NONE)
				{
					short format = bitmap_group_get(base_map_index)->format;

					see_through = format >= 1 && format <= 4;
				}
			}
			if (see_through)
				*see_through_triangles += triangles;
			else
				*opaque_triangles += triangles;
			parts++;
		}
	}

	return parts;
}
#endif

/* port: the frame budget's scale of a model's size on screen, for choosing
its geometry (render_model): 1 is the Xbox's choice (dreamcast/src/dc_pvr.c) */
extern float halo_dc_lod_scale;
#include "dc_bench.h" /* port: (DC_AB, tier B's A/B disc) */

#if defined(HALO_DC_LOD_HYSTERESIS) || defined(HALO_DC_FAR_COVER_AB)
/* port: (the far-scenery task, an internal note; build.py --lod-hysteresis, or the
A/B windows of --far-cover-ab) a model's geometry chosen with hysteresis, so it does not flip between two
levels at a cutoff from frame to frame: finer only above the cutoff times 1 + LOD_HYSTERESIS, coarser only
below it times 1 - LOD_HYSTERESIS. The level each object was drawn at last, a view's: a nibble an object (the
level plus one; 0 none yet). Only an object's own draw (not its shadow, the first person, the sky) */
#define LOD_HYSTERESIS 0.15f
#define LOD_VIEWS 4 /* (network_connection.h's MAXIMUM_NUMBER_OF_LOCAL_PLAYERS) */
static unsigned char lod_previous[LOD_VIEWS][HALO_PORT_MAXIMUM_OBJECTS_PER_MAP/2];

static short lod_level(struct model const *model, real pixels, short floor, real scale)
{
	short level = NUMBER_OF_DETAIL_LEVELS_PER_MODEL-1;

	while (level>floor && pixels<model->detail_cutoff_pixels[level]*scale)
	{
		level--;
	}
	return level;
}

static short lod_hysteresis(struct model const *model, real pixels, short floor, short level, long unique_identifier)
{
	long index = DATUM_INDEX_TO_ABSOLUTE_INDEX(unique_identifier);
	unsigned char *slot;
	int shift;
	short previous;

	if (unique_identifier==NONE || index>=HALO_PORT_MAXIMUM_OBJECTS_PER_MAP ||
		!VALID_INDEX(render.local_player_index, LOD_VIEWS))
	{
		return level;
	}
	slot = &lod_previous[render.local_player_index][index>>1];
	shift = (index&1)*4;
	previous = (short)((*slot>>shift)&15)-1;
	if (previous>=0)
	{
		/* (finer than the last only past the raised cutoffs, coarser only under the lowered ones) */
		short finest = lod_level(model, pixels, floor, 1.0f-LOD_HYSTERESIS);
		short coarsest = lod_level(model, pixels, floor, 1.0f+LOD_HYSTERESIS);

		level = PIN(previous, coarsest, finest);
	}
	*slot = (unsigned char)((*slot&~(15<<shift))|((level+1)<<shift));
	return level;
}
#endif

/* port: (--far-cover-ab, a map converted with --trim-far-cover twin) the model's level 1 is tier B's far geometry,
level 0's twin, which the cutoffs never choose: the A/B window "off" draws it in place of level 0
(convert_map/tiers.py's COVER_TWIN_FLAG) */
#define MODEL_FLAG_PORT_COVER_TWIN 0x80000000u

#ifdef HALO_DC_PROBE_N166_AB
/* PROBE (phase N166's B): a body whose relaxation is done (the A/B windows' draw and level items) */
#include "units/bipeds.h"
extern unsigned int dc_n166_flags;
static boolean n166_settled_body(long object_index)
{
	struct biped_datum const *biped;

	if (object_index == NONE || !dc_n166_flags)
		return FALSE;
	biped = (struct biped_datum const *)object_try_and_get_and_verify_type(object_index, _object_mask_biped);
	return biped && TEST_FLAG(biped->object.damage_flags, _object_dead_bit) &&
		!(TEST_FLAG(biped->biped.flags, _biped_limp_body_physics_active_bit) &&
			biped->biped.limp_body_current_relaxation_iterations < biped->biped.limp_body_max_relaxation_iterations);
}
#endif

#ifdef DC_OWN_BODY_LEAST_BUILT
#include "game/players.h" /* (phase GT's B) */
#endif
#if defined(HALO_DC_BODY_LEAST_LOD) || defined(HALO_DC_PROBE_SW1)
/* port: (phase BL0, N166's BL0; the user, 2026-12-07 "yes"; cut tier 2-4; build.py --body-least-lod, off until its console A/B) at 3 and 4
views a settled body (a dead biped whose limp-body relaxation is done: it no longer moves) is drawn at its least level of
detail, in place of the level its size chose. Rendering only: the game state is the same; 1 and 2 views as before. The key is the
object's own state (dead, relaxed), never a tag or a map */
#include "units/bipeds.h"
#include "game/players.h"
#define BODY_LEAST_ON (DC_SW1(DC_SW1_BODY_LEAST_LOD) && local_player_count() >= DC_N171_VIEWS(DC_N171_BL, 3))
static boolean body_settled(long object_index)
{
	struct biped_datum const *biped;

	if (object_index == NONE)
		return FALSE;
	/* port: (phase R2's step 1) the view's own body is left out: a player's death camera sits about a metre from it, so it
	keeps the level its size chose (the BL0 look bug: its least level, close up, while the respawn lasts) */
	if (VALID_INDEX(render.local_player_index, MAXIMUM_LOCAL_PLAYERS))
	{
		long own_player_index = local_player_get_player_index(render.local_player_index);

		if (own_player_index != NONE && player_get(own_player_index)->dead_unit_index == object_index)
			return FALSE;
	}
	biped = (struct biped_datum const *)object_try_and_get_and_verify_type(object_index, _object_mask_biped);
	return biped && TEST_FLAG(biped->object.damage_flags, _object_dead_bit) &&
		!(TEST_FLAG(biped->biped.flags, _biped_limp_body_physics_active_bit) &&
			biped->biped.limp_body_current_relaxation_iterations < biped->biped.limp_body_max_relaxation_iterations);
}
#endif

void render_model(
	long model_index,
	real level_of_detail_pixels,
	real_matrix4x3 const *node_matrices,
	char const *region_permutation_indices,
	real_rgb_color const *change_colors,
	real const *function_values,
	struct render_lighting const *lighting,
	real_point3d const *centroid,
	real radius,
	struct render_model_effect const *model_effect,
	long unique_identifier,
	short forced_shader_permutation_index,
	unsigned long flags)
{
	struct model *model = model_definition_get(model_index);
	DC_PREP_BEGIN(setup_start); /* port: (phase N7's probe) */
#ifdef HALO_DC_PROBE_N166_AB
	boolean n166_body = !TEST_FLAG(flags, _render_model_first_person_bit) && n166_settled_body(unique_identifier);

	if (n166_body && (dc_n166_flags & 2u))
		return; /* (the draw's bound) */
#endif
#ifdef HALO_DC_PROBE_N144
	/* PROBE (phase N144's stages, dc_bench.h): an item a biped holds is its own kind here (its set-up and records); the
	records keep the object and the view that made them (dc_xbox_native.c's cross-view count) */
	extern long dc_n144_object;
	extern int dc_n144_view;
	int n144_kind = !TEST_FLAG(flags, _render_model_first_person_bit) && !TEST_FLAG(flags, _render_model_shadow_bit) &&
		dc_kind_current == DC_KIND_BIPED && dc_kind_of_any(unique_identifier) == DC_KIND_WEAPON_HELD ?
		dc_kind_enter(DC_KIND_WEAPON_HELD) : -1;
	long n144_object = dc_n144_object;

	dc_n144_object = unique_identifier;
	dc_n144_view = render.local_player_index;
#endif

	profile_enter(render_model_section);

	match_assert("c:\\halo\\SOURCE\\models\\models.c", 82, lighting);
#ifdef HALO_DC_PROBE_N168
	/* PROBE (phase N168's ML, dc_bench.h): at 3-4 views no point light on a model but the first person's */
	struct render_lighting n168_lighting;

	if (DC_N140(DC_N168_MODEL_LIGHTS_OUT) && main_get_window_count() >= DC_N140_MIN_VIEWS &&
		!TEST_FLAG(flags, _render_model_first_person_bit) && lighting->point_light_count)
	{
		n168_lighting = *lighting;
		n168_lighting.point_light_count = 0;
		lighting = &n168_lighting;
	}
#endif

	if (model->node_list_checksum==CORTANA_MODEL_NODE_LIST_CHECKSUM &&
		TEST_FLAG(global_scenario_get()->flags, _scenario_cortana_hack_bit))
	{
		rasterizer_model_cortana_hack = TRUE;
	}
	else
	{
		rasterizer_model_cortana_hack = FALSE;
	}

	if (level_of_detail_pixels>=model->detail_cutoff_pixels[0] || TEST_FLAG(flags, _render_model_shadow_bit))
	{
		real_matrix4x3 relative_node_matrices[MAXIMUM_NODES_PER_MODEL];
		real_matrix4x3 const *relative_node_matrices_used = relative_node_matrices; /* port: (lever S) */
		struct rasterizer_model_begin_parameters model_parameters;
		short geometry_detail_level_index;
		short node_index;
		/* port: how many regions the permutations passed in hold (an
		object's; the default's otherwise) */
		short region_permutation_count = region_permutation_indices ?
			MAXIMUM_REGIONS_PER_OBJECT :
			MAXIMUM_REGIONS_PER_MODEL;
		/* port: no more nodes than relative_node_matrices holds (a map's count) */
		short node_count = (short)MIN(model->nodes.count, MAXIMUM_NODES_PER_MODEL);

		if (!region_permutation_indices)
		{
			region_permutation_indices = default_render_model_region_permutation_indices;
		}
		if (!model_effect)
		{
			model_effect = &default_render_model_effect;
		}
		if (!change_colors)
		{
			change_colors = default_render_model_change_colors;
		}
		if (!function_values)
		{
			function_values = default_function_values;
		}
		if (!centroid)
		{
			centroid = &node_matrices->position;
		}

		if (node_matrices && render_model_kept_relative_matrices)
		{
			/* port: (lever S, N67) a static scenery object's, made once */
			relative_node_matrices_used = render_model_kept_relative_matrices;
		}
		else if (node_matrices)
		{
			DC_PREP_BEGIN(matrices_start); /* port: (phase N7's probe) */
#ifdef NODE_MATRICES_KEPT_BUILT
			if (DC_NODE_MATRICES_KEPT && unique_identifier!=NONE && !TEST_FLAG(flags, _render_model_first_person_bit))
			{
				relative_node_matrices_used = node_matrices_kept(unique_identifier, model_index, model, node_matrices,
					node_count, relative_node_matrices);
			}
			else
#endif
#ifdef RELATIVE_ONCE_BUILT
			if (RELATIVE_ONCE)
			{
				relative_node_matrices_used = relative_once(model_index, model, node_matrices, node_count,
					relative_node_matrices);
			}
			else
#endif
			for (node_index = 0; node_index<node_count; node_index++)
			{
				struct model_node *node = TAG_BLOCK_GET_ELEMENT(&model->nodes, node_index, struct model_node);

				MATRIX4X3_MULTIPLY_RENDER( /* port: (small-wins RX-F) */
					&node_matrices[node_index],
					&node->runtime_default_inverse_matrix,
					&relative_node_matrices[node_index]);
			}
			DC_PREP_END(DC_PREP_NODE_MATRICES, matrices_start);
			DC_PREP_COUNT(DC_PREP_NODES, node_count);
		}
		else
		{
			for (node_index = 0; node_index<node_count; node_index++)
			{
				relative_node_matrices[node_index] = render.frustum.world_to_view;
			}
		}

		/* port: the geometry is chosen by the model's size on screen times
		halo_dc_lod_scale (below 1: the coarser geometries sooner), which the
		frame budget sets (dreamcast/src/dc_pvr.c, an internal note):
		a frame's TA data must fit the PVR's vertex buffer. Whether the model
		is drawn at all (detail_cutoff_pixels[0], above) stays the Xbox's */
		geometry_detail_level_index = NUMBER_OF_DETAIL_LEVELS_PER_MODEL-1;
		/* port: (tier B's A/B disc, build.py --tier-b-ab: tier B off is no
		level 0, which is the far and the quarter-view first person's
		geometry: today's levels, convert_map/tiers.py) */
		while (geometry_detail_level_index>(DC_AB2(DC_AB2_TIER_B_OFF) ? 1 : 0) &&
			level_of_detail_pixels*halo_dc_lod_scale<model->detail_cutoff_pixels[geometry_detail_level_index])
		{
			geometry_detail_level_index--;
		}
#if defined(HALO_DC_LOD_HYSTERESIS) || defined(HALO_DC_FAR_COVER_AB)
#ifdef HALO_DC_FAR_COVER_AB
		if (DC_AB3(DC_AB3_LOD_HYSTERESIS) &&
#else
		if (
#endif
			!(flags & ~FLAG(_render_model_no_planar_fog_bit)))
		{
			geometry_detail_level_index = lod_hysteresis(model, level_of_detail_pixels*halo_dc_lod_scale,
				DC_AB2(DC_AB2_TIER_B_OFF) ? 1 : 0, geometry_detail_level_index, unique_identifier);
		}
#endif
		if (rasterizer_debug_options.debug_model_lod!=NONE)
		{
			geometry_detail_level_index = PIN(rasterizer_debug_options.debug_model_lod, 0, NUMBER_OF_DETAIL_LEVELS_PER_MODEL-1);
		}
#if defined(HALO_DC_BODY_LEAST_LOD) || defined(HALO_DC_PROBE_SW1)
		if (BODY_LEAST_ON && !TEST_FLAG(flags, _render_model_first_person_bit) && body_settled(unique_identifier))
			geometry_detail_level_index = 0; /* (BL0: a settled body at its least level) */
#endif
#ifdef DC_DEAD_VIEW_BUILT
		/* port: (phase DV's DV-L, build.py --dead-view-lean; dc_bench.h) a lean dead view's objects at their least level */
		if (dc_dead_view_lean_now && !TEST_FLAG(flags, _render_model_first_person_bit))
			geometry_detail_level_index = 0;
#endif
#ifdef DC_OWN_BODY_LEAST_BUILT
		/* port: (phase GT's B, build.py --own-body-least; the user, 2026-12-10: "Own body low detail in death cam is fine"; cut
		tier 4) at 3 and 4 views the view's own dead body (the death camera's, about a metre away, relaxing or settled) at its
		least level: R2's own-body rule (body_settled) reversed there; 1 and 2 views keep it. Rendering only */
		if (DC_OWN_BODY_LEAST && unique_identifier != NONE && local_player_count() >= 3 &&
			!TEST_FLAG(flags, _render_model_first_person_bit) && VALID_INDEX(render.local_player_index, MAXIMUM_LOCAL_PLAYERS))
		{
			long own_player_index = local_player_get_player_index(render.local_player_index);

			if (own_player_index != NONE && player_get(own_player_index)->dead_unit_index == unique_identifier)
				geometry_detail_level_index = 0;
		}
#endif
#ifdef HALO_DC_PROBE_N166_AB
		if (n166_body && (dc_n166_flags & 4u) && geometry_detail_level_index > 2)
			geometry_detail_level_index = 2; /* (BL: a settled body's level at most 2) */
		if (n166_body && (dc_n166_flags & 8u))
			geometry_detail_level_index = 0; /* (BL0: a settled body at its least level) */
#endif
#if defined(HALO_DC_PROBE_N166) && defined(HALO_DC_PROBE_KINDS)
		/* PROBE (phase N166): a biped's and a body's level of detail, size and radius, by kind, printed each 300 frames */
		if (!TEST_FLAG(flags, _render_model_shadow_bit) && !TEST_FLAG(flags, _render_model_first_person_bit) &&
			(dc_kind_current == DC_KIND_BIPED || dc_kind_current == DC_KIND_BODY || dc_kind_current == DC_KIND_BODY_RELAX))
		{
			extern unsigned long dc_pvr_frames(void);
			static double n166_sum[3][4];
			static unsigned long n166_levels[3][NUMBER_OF_DETAIL_LEVELS_PER_MODEL], n166_frame;
			int k = dc_kind_current == DC_KIND_BIPED ? 0 : dc_kind_current == DC_KIND_BODY ? 1 : 2, j;
			unsigned long frame = dc_pvr_frames();

			if (k == 1 && level_of_detail_pixels > 200.0f)
			{
				static int near_prints;

				if (near_prints++ < 60)
					printf("n166-near: tick=%ld view=%d pixels=%.0f level=%d\n", (long)game_time_get(),
						(int)render.local_player_index, (double)level_of_detail_pixels, (int)geometry_detail_level_index);
			}
			n166_sum[k][0] += 1.0;
			n166_sum[k][1] += radius;
			n166_sum[k][2] += level_of_detail_pixels;
			n166_sum[k][3] += model->nodes.count;
			n166_levels[k][geometry_detail_level_index]++;
			if (frame >= n166_frame + 300)
			{
				n166_frame = frame;
				for (k = 0; k < 3; k++)
				{
					if (n166_sum[k][0] < 1.0)
						continue;
					printf("n166-lod: frame=%lu kind=%s views=%.0f radius=%.3f pixels=%.1f nodes=%.1f levels=", frame,
						k == 0 ? "biped" : k == 1 ? "body" : "body_relax", n166_sum[k][0], n166_sum[k][1] / n166_sum[k][0],
						n166_sum[k][2] / n166_sum[k][0], n166_sum[k][3] / n166_sum[k][0]);
					for (j = 0; j < NUMBER_OF_DETAIL_LEVELS_PER_MODEL; j++)
						printf("%lu%s", n166_levels[k][j], j + 1 < NUMBER_OF_DETAIL_LEVELS_PER_MODEL ? "," : "\n");
				}
				memset(n166_sum, 0, sizeof(n166_sum));
				memset(n166_levels, 0, sizeof(n166_levels));
			}
		}
#endif
#ifdef HALO_DC_PROBE_L2_POPS
		/* port: PROBE (phase L2, build.py --probe-define HALO_DC_PROBE_L2_POPS; never a play build): a model's geometry level
		turning between two frames, per object and view, counted over frames 300-700 and told once ("l2-pops:") per
		1000 model-views, as phase S16 counted its model/square flips */
		if (unique_identifier!=NONE && !TEST_FLAG(flags, _render_model_shadow_bit) &&
			VALID_INDEX(render.local_player_index, 4))
		{
			extern unsigned long dc_pvr_frames(void);
			static unsigned long seen_frame[4][2048];
			static unsigned char seen_level[4][2048];
			static unsigned long pops, views, drops, told;
			unsigned long frame = dc_pvr_frames();
			int view = render.local_player_index, slot = (int)(unique_identifier & 2047);

			if (frame >= 300 && frame < 700)
			{
				views++;
				if (seen_frame[view][slot]==frame-1 && seen_level[view][slot]!=(unsigned char)geometry_detail_level_index)
				{
					pops++;
				}
			}
			seen_frame[view][slot] = frame;
			seen_level[view][slot] = (unsigned char)geometry_detail_level_index;
			if (frame >= 700 && !told)
			{
				told = 1;
				printf("l2-pops: frames=400 pops=%lu model_views=%lu per1000=%.2f\n", pops, views,
					views ? 1000.0*(double)pops/(double)views : 0.0);
			}
		}
#endif
#if defined(HALO_DC_PROBE_VEHICLE_LOD_COUNT) || defined(HALO_DC_PROBE_VEHICLE_LOD_FAR)
		/* port: PROBE (phase VC, build.py --probe-define HALO_DC_PROBE_VEHICLE_LOD_*; an internal note),
		never a play build: the level each vehicle and each unit seated in one draws, counted and printed every 1200 such
		draws ("vc lod:"); FAR draws them with level 0, tier B's far geometry (made for under 40 pixels): what a lighter
		close mesh could buy at most. Levels 2-4 are all the Xbox's low geometry after the trim (tiers.py's levels) */
		if (unique_identifier!=NONE && !TEST_FLAG(flags, _render_model_shadow_bit))
		{
			struct object_datum *probe_object = object_try_and_get(unique_identifier);
			short kind = 0;

			if (probe_object && probe_object->object.type==_object_type_vehicle)
			{
				kind = 1;
			}
			else if (probe_object && TEST_FLAG(_object_mask_unit, FLAG(probe_object->object.type)) &&
				probe_object->object.parent_object_index!=NONE &&
				object_try_and_get_and_verify_type(probe_object->object.parent_object_index, _object_mask_vehicle))
			{
				kind = 2;
			}
			if (kind)
			{
				static unsigned long probe_draws[3][NUMBER_OF_DETAIL_LEVELS_PER_MODEL], probe_total;
				static real probe_pixels[3];

#ifdef HALO_DC_PROBE_VEHICLE_LOD_FAR
				geometry_detail_level_index = 0;
#endif
				probe_draws[kind][geometry_detail_level_index]++;
				probe_pixels[kind] += level_of_detail_pixels;
				if (++probe_total==1200)
				{
					printf("vc lod: vehicles %lu %lu %lu %lu %lu (pixels %.0f) riders %lu %lu %lu %lu %lu (pixels %.0f)\n",
						probe_draws[1][0], probe_draws[1][1], probe_draws[1][2], probe_draws[1][3], probe_draws[1][4],
						(double)(probe_pixels[1] / MAX(1, probe_draws[1][0] + probe_draws[1][1] + probe_draws[1][2] +
							probe_draws[1][3] + probe_draws[1][4])),
						probe_draws[2][0], probe_draws[2][1], probe_draws[2][2], probe_draws[2][3], probe_draws[2][4],
						(double)(probe_pixels[2] / MAX(1, probe_draws[2][0] + probe_draws[2][1] + probe_draws[2][2] +
							probe_draws[2][3] + probe_draws[2][4])));
					csmemset(probe_draws, 0, sizeof(probe_draws));
					probe_pixels[0] = probe_pixels[1] = probe_pixels[2] = 0.0f;
					probe_total = 0;
				}
			}
		}
#endif
#ifdef HALO_DC_FAR_COVER_AB
		if (geometry_detail_level_index==0 && (model->flags&MODEL_FLAG_PORT_COVER_TWIN) && !DC_AB3(DC_AB3_FAR_COVER))
		{
			geometry_detail_level_index = 1;
		}
#endif
		match_assert(
			"c:\\halo\\SOURCE\\models\\models.c",
			169,
			geometry_detail_level_index>=0 && geometry_detail_level_index<NUMBER_OF_DETAIL_LEVELS_PER_MODEL);

		if (!TEST_FLAG(flags, _render_model_shadow_bit))
		{
			if (render_model_nodes)
			{
				for (node_index = 0; node_index<node_count; node_index++)
				{
					struct model_node *node = TAG_BLOCK_GET_ELEMENT(&model->nodes, node_index, struct model_node);

					/* port: and the parent is one the model has (a map's index) */
					if (VALID_INDEX(node->parent_node_index, node_count))
					{
						render_debug_line(
							TRUE,
							&node_matrices[node_index].position,
							&node_matrices[node->parent_node_index].position,
							global_real_argb_white);
					}
					render_debug_matrix(TRUE, &node_matrices[node_index], 0.05f);
				}
			}

			if (render_model_markers)
			{
				short marker_index;

				for (marker_index = 0; marker_index<model->markers.count; marker_index++)
				{
					struct model_marker *marker = TAG_BLOCK_GET_ELEMENT(&model->markers, marker_index, struct model_marker);
					short instance_index;

					for (instance_index = 0; instance_index<marker->instances.count; instance_index++)
					{
						struct model_marker_instance *instance = TAG_BLOCK_GET_ELEMENT(
							&marker->instances,
							instance_index,
							struct model_marker_instance);

						/* port: and the region and node are ones the model has room
						for (a map's indices) */
						if (instance->region_index<region_permutation_count &&
							instance->node_index<node_count &&
							region_permutation_indices[instance->region_index]==instance->permutation_index)
						{
							real_matrix4x3 marker_matrix;

							matrix4x3_from_point_and_quaternion(&marker_matrix, &instance->translation, &instance->rotation);
							matrix4x3_multiply(&node_matrices[instance->node_index], &marker_matrix, &marker_matrix);
							render_debug_matrix(FALSE, &marker_matrix, 0.05f);
							render_debug_string_at_point(FALSE, &marker_matrix.position, marker->name, global_real_argb_white);
						}
					}
				}
			}

			if (render_model_vertex_counts || render_model_index_counts)
			{
				short maximum_actual_detail_level_index = geometry_detail_level_index;
				boolean has_unstripped_parts = FALSE;
				short vertex_count = 0;
				short index_count = 0;
				short region_index;
				real distance;

				/* port: the regions and permutations render_model_parts draws (a
				map's counts and indices) */
				for (region_index = 0; region_index<MIN(model->regions.count, region_permutation_count); region_index++)
				{
					struct model_region *region = TAG_BLOCK_GET_ELEMENT(&model->regions, region_index, struct model_region);
					char permutation_index = region_permutation_indices[region_index];

					if (VALID_INDEX(permutation_index, region->permutations.count))
					{
						struct model_region_permutation *permutation = TAG_BLOCK_GET_ELEMENT(
							&region->permutations,
							permutation_index,
							struct model_region_permutation);
						short actual_detail_level_index;
						short geometry_index;

						for (actual_detail_level_index = geometry_detail_level_index+1;
							actual_detail_level_index<NUMBER_OF_DETAIL_LEVELS_PER_MODEL;
							actual_detail_level_index++)
						{
							if (permutation->geometry_indices[actual_detail_level_index]!=
								permutation->geometry_indices[geometry_detail_level_index])
							{
								break;
							}
						}
						match_assert("c:\\halo\\SOURCE\\models\\models.c", 247, actual_detail_level_index > 0);
						actual_detail_level_index--;
						match_assert(
							"c:\\halo\\SOURCE\\models\\models.c",
							249,
							(actual_detail_level_index >= 0) && (actual_detail_level_index < NUMBER_OF_DETAIL_LEVELS_PER_MODEL));
						maximum_actual_detail_level_index = MAX(maximum_actual_detail_level_index, actual_detail_level_index);

						geometry_index = permutation->geometry_indices[geometry_detail_level_index];
						if (VALID_INDEX(geometry_index, model->geometries.count))
						{
							struct model_geometry *geometry = TAG_BLOCK_GET_ELEMENT(&model->geometries, geometry_index, struct model_geometry);
							short part_index;

							for (part_index = 0; part_index<geometry->parts.count; part_index++)
							{
								struct model_geometry_part *part = TAG_BLOCK_GET_ELEMENT(&geometry->parts, part_index, struct model_geometry_part);

								vertex_count+= part->vertex_buffer.count;
								switch (part->triangle_buffer.type)
								{
								case _triangle_buffer_type_triangles:
									index_count+= 3*part->triangle_buffer.count;
									has_unstripped_parts = TRUE;
									break;
								case _triangle_buffer_type_precompiled_strip:
									index_count+= part->triangle_buffer.count+2;
									break;
								default:
									match_assert("c:\\halo\\SOURCE\\models\\models.c", 276, !"unreachable");
								}
							}
						}
					}
				}

				distance = fabs(
					render.frustum.world_to_view.forward.k*centroid->x +
					render.frustum.world_to_view.left.k*centroid->y +
					render.frustum.world_to_view.up.k*centroid->z +
					render.frustum.world_to_view.position.z);
				level_of_detail_pixels = distance/render.frustum.projection_world_to_screen.j*level_of_detail_pixels*0.5f;
				if (level_of_detail_pixels>0.0001f)
				{
					real_argb_color const *detail_level_colors[NUMBER_OF_DETAIL_LEVELS_PER_MODEL];
					real_argb_color const *color;
					char string[256];
					real_point3d point;

					detail_level_colors[0] = global_real_argb_blue;
					detail_level_colors[1] = global_real_argb_green;
					detail_level_colors[2] = global_real_argb_yellow;
					detail_level_colors[3] = global_real_argb_orange;
					detail_level_colors[4] = global_real_argb_red;
					color = detail_level_colors[maximum_actual_detail_level_index];
					if (has_unstripped_parts && (game_time_get()+model_index)%30<15)
					{
						color = global_real_argb_white;
					}

					csstrcpy(string, "");
					if (render_model_vertex_counts)
					{
						_snprintf(string+csstrlen(string), sizeof(string)-csstrlen(string), "%d", vertex_count);
					}
					if (render_model_vertex_counts && render_model_index_counts)
					{
						_snprintf(string+csstrlen(string), sizeof(string)-csstrlen(string), "/");
					}
					if (render_model_index_counts)
					{
						_snprintf(string+csstrlen(string), sizeof(string)-csstrlen(string), "%d", index_count);
					}

					set_real_point3d(&point, centroid->x, centroid->y, centroid->z+level_of_detail_pixels);
					render_debug_string_at_point(FALSE, &point, string, color);
				}
			}
		}

		model_parameters.unique_identifier = unique_identifier;
		model_parameters.lighting = *lighting;
		model_parameters.centroid = *centroid;
		model_parameters.radius = radius;
		model_parameters.effect = *model_effect;
		model_parameters.animation.colors = change_colors;
		model_parameters.animation.values = function_values;
		model_parameters.skinning.node_matrices = relative_node_matrices_used;
		model_parameters.skinning.node_matrix_count = node_count;
		model_parameters.geometry_flags = 0;
		model_parameters.base_map_scale = model->base_map_scale;

		if (TEST_FLAG(flags, _render_model_immediate_bit))
		{
			model_parameters.geometry_flags = FLAG(_rasterizer_geometry_no_sort_bit) |
				FLAG(_rasterizer_geometry_no_queue_bit) |
				FLAG(_rasterizer_geometry_no_fog_bit) |
				FLAG(_rasterizer_geometry_no_zbuffer_bit) |
				FLAG(_rasterizer_geometry_sky_bit);
		}
		SET_FLAG(model_parameters.geometry_flags, _rasterizer_geometry_atmospheric_fog_but_no_planar_fog_bit, TEST_FLAG(flags, _render_model_no_planar_fog_bit));
		SET_FLAG(model_parameters.geometry_flags, _rasterizer_geometry_first_person_bit, TEST_FLAG(flags, _render_model_first_person_bit));

		if (TEST_FLAG(flags, _render_model_shadow_bit))
		{
			rasterizer_environment_shadow_model_begin(&model_parameters);
		}
		else
		{
			DC_PREP_END(DC_PREP_MODEL_SETUP, setup_start); /* port: (phase N7's probe) */
			rasterizer_model_begin(&model_parameters, FALSE);
		}
#ifdef HALO_DC_MODEL_PARTS_COMPILED
		/* port: (phase N22: the geometries' lists, the parts in one call) */
		if (!render_model_parts_compiled(
			model,
			region_permutation_indices,
			region_permutation_count,
			&model_parameters.skinning,
			geometry_detail_level_index,
			forced_shader_permutation_index,
			flags,
			&model_parameters.animation))
#endif
		render_model_parts(
			model,
			region_permutation_indices,
			region_permutation_count,
			&model_parameters.skinning,
			unique_identifier,
			geometry_detail_level_index,
			forced_shader_permutation_index,
			flags);
		if (TEST_FLAG(flags, _render_model_shadow_bit))
		{
			rasterizer_environment_shadow_model_end();
		}
		else
		{
			rasterizer_model_end();
		}
	}

	rasterizer_model_cortana_hack = FALSE;

	profile_exit(render_model_section);
#ifdef HALO_DC_PROBE_N144
	dc_n144_object = n144_object;
	dc_kind_leave(n144_kind);
#endif

	return;
}

#if defined(DC_LEAN_SMALL_BUILT) && defined(HALO_DC_MODEL_PARTS_COMPILED)
#include "rasterizer/xbox/rasterizer_xbox_models.h" /* port: (phase FO's O: _rasterizer_model_end) */
#ifdef HALO_DC_LEAN_SMALL_CHECK
extern unsigned long dc_lean_small_refused[20]; /* (dc_xbox_native.c: the check's counts) */
#define LEAN_MODEL_REFUSED(reason) (dc_lean_small_refused[reason]++)
#elif defined(HALO_DC_PROBE_N142)
extern int dc_n142_refused; /* (PROBE, phase N142's census: render_objects.c) */
#define LEAN_MODEL_REFUSED(reason) (dc_n142_refused = (reason))
#else
#define LEAN_MODEL_REFUSED(reason) ((void)0)
#endif
/* port: phase S (build.py --lean-small; an internal note): render_model's draw of a plain object's
model (render_objects.c's render_object_lean: no effect, no shadow, not immediate, not the first person), its
geometry chosen and its relative matrices made as render_model makes them, its parts drawn by
dc_native_model_lean. FALSE: not taken, nothing drawn (render_model draws it: a debug display on, a Cortana model,
a transparent or not plain part, a part list not made, the native path's fallbacks). (Phase G2B's U: the effect
render_object_list passes render_model, or NULL for none: its type none and its modifier at rest, the caller's tests;
render_model_lean_effect) */
boolean render_model_lean(
	long model_index,
	real level_of_detail_pixels,
	real_matrix4x3 const *node_matrices,
	char const *region_permutation_indices,
	real_rgb_color const *change_colors,
	real const *function_values,
	struct render_lighting const *lighting,
	real_point3d const *centroid,
	real radius,
	long unique_identifier,
	short forced_shader_permutation_index,
	unsigned long flags)
{
	return render_model_lean_effect(model_index, level_of_detail_pixels, node_matrices, region_permutation_indices,
		change_colors, function_values, lighting, centroid, radius, NULL, unique_identifier,
		forced_shader_permutation_index, flags);
}

boolean render_model_lean_effect(
	long model_index,
	real level_of_detail_pixels,
	real_matrix4x3 const *node_matrices,
	char const *region_permutation_indices,
	real_rgb_color const *change_colors,
	real const *function_values,
	struct render_lighting const *lighting,
	real_point3d const *centroid,
	real radius,
	struct render_model_effect const *model_effect,
	long unique_identifier,
	short forced_shader_permutation_index,
	unsigned long flags)
{
	struct model *model = model_definition_get(model_index);
	real_matrix4x3 relative_node_matrices[MAXIMUM_NODES_PER_MODEL];
	real_matrix4x3 const *relative_node_matrices_used = relative_node_matrices;
	struct dc_model_part_list const *lists[MAXIMUM_REGIONS_PER_MODEL];
	struct dc_native_lean_model lean;
	struct rasterizer_model_begin_parameters model_parameters;
	short region_count, list_count = 0, region_index, geometry_detail_level_index, node_index, node_count;
	short transparent_count = 0;
	/* (phase FO's O: a model with transparent parts taken too, its solid and decal parts lean and its transparent
	ones submitted as render_model submits them; not for an immediate, shadow or first-person draw) */
	boolean transparent_ok = DC_SMALL_OBJECTS_LEAN && !(flags & ~FLAG(_render_model_no_planar_fog_bit));
	boolean taken;

	if (render_model_nodes || render_model_markers || render_model_vertex_counts || render_model_index_counts ||
		render_model_no_geometry || rasterizer_debug_options.debug_model_vertices_enabled ||
		rasterizer_debug_options.debug_model_lod != NONE || !dc_model_parts_compiled || !node_matrices ||
		!region_permutation_indices ||
		(model->node_list_checksum == CORTANA_MODEL_NODE_LIST_CHECKSUM &&
			TEST_FLAG(global_scenario_get()->flags, _scenario_cortana_hack_bit)))
	{
		LEAN_MODEL_REFUSED(2);
		return FALSE;
	}
	/* (render_model's: under the model's least detail it is not drawn) */
	if (!(level_of_detail_pixels >= model->detail_cutoff_pixels[0]))
	{
		return TRUE;
	}

	/* the geometry (render_model's choice, as it makes it) */
	geometry_detail_level_index = NUMBER_OF_DETAIL_LEVELS_PER_MODEL-1;
	while (geometry_detail_level_index>(DC_AB2(DC_AB2_TIER_B_OFF) ? 1 : 0) &&
		level_of_detail_pixels*halo_dc_lod_scale<model->detail_cutoff_pixels[geometry_detail_level_index])
	{
		geometry_detail_level_index--;
	}
#if defined(HALO_DC_LOD_HYSTERESIS) || defined(HALO_DC_FAR_COVER_AB)
#ifdef HALO_DC_FAR_COVER_AB
	if (DC_AB3(DC_AB3_LOD_HYSTERESIS) &&
#else
	if (
#endif
		!(flags & ~FLAG(_render_model_no_planar_fog_bit)))
	{
		geometry_detail_level_index = lod_hysteresis(model, level_of_detail_pixels*halo_dc_lod_scale,
			DC_AB2(DC_AB2_TIER_B_OFF) ? 1 : 0, geometry_detail_level_index, unique_identifier);
	}
#endif
#ifdef HALO_DC_FAR_COVER_AB
	if (geometry_detail_level_index==0 && (model->flags&MODEL_FLAG_PORT_COVER_TWIN) && !DC_AB3(DC_AB3_FAR_COVER))
	{
		geometry_detail_level_index = 1;
	}
#endif

	/* its parts' lists (render_model_parts_compiled's walk of the regions; a region with a bad index is
	render_model's to report) */
	region_count = (short)MIN(MIN(model->regions.count, MAXIMUM_REGIONS_PER_OBJECT), MAXIMUM_REGIONS_PER_MODEL);
	for (region_index = 0; region_index<region_count; region_index++)
	{
		struct model_region *region = TAG_BLOCK_GET_ELEMENT(&model->regions, region_index, struct model_region);
		char permutation_index = region_permutation_indices[region_index];
		struct model_region_permutation *permutation;
		short geometry_index;

		if (permutation_index==NONE)
		{
			continue;
		}
		if (!VALID_INDEX(permutation_index, region->permutations.count))
		{
			LEAN_MODEL_REFUSED(3);
			return FALSE;
		}
		permutation = TAG_BLOCK_GET_ELEMENT(&region->permutations, permutation_index, struct model_region_permutation);
		geometry_index = permutation->geometry_indices[geometry_detail_level_index];
		if (geometry_index==NONE)
		{
			continue;
		}
		if (!VALID_INDEX(geometry_index, model->geometries.count) ||
			!(lists[list_count] = model_geometry_part_list(model,
				TAG_BLOCK_GET_ELEMENT(&model->geometries, geometry_index, struct model_geometry))) ||
			(lists[list_count]->pass_counts[DC_MODEL_PART_TRANSPARENT] && !transparent_ok))
		{
			LEAN_MODEL_REFUSED(4);
			return FALSE;
		}
		transparent_count += lists[list_count]->pass_counts[DC_MODEL_PART_TRANSPARENT];
		list_count++;
	}
	if (!dc_native_model_lean_parts(lists, list_count, transparent_count != 0))
	{
#ifdef HALO_DC_PROBE_N142
		if (!dc_n142_refused) /* (the native path's reason kept) */
#endif
		LEAN_MODEL_REFUSED(5);
		return FALSE;
	}
#ifdef HALO_DC_PROBE_N142
	/* PROBE (phase N142's census, render_objects.c; never a play build): the loose item's level, its parts' vertices
	(opaque and decal, transparent apart) and parts, its nodes */
	{
		extern int dc_n142_watch, dc_n142_level, dc_n142_nodes, dc_n142_parts, dc_n142_parts_t;
		extern unsigned long dc_n142_verts, dc_n142_verts_t;
		unsigned long dc_n142_part_vertices(struct dc_model_part const *part); /* (dc_xbox_native.c) */
		short k, p;

		if (dc_n142_watch)
		{
			dc_n142_level = geometry_detail_level_index;
			dc_n142_nodes = model->nodes.count;
			for (k = 0; k < list_count; k++)
				for (p = 0; p < lists[k]->count; p++)
				{
					struct dc_model_part const *part = &lists[k]->parts[p];
					unsigned long v = dc_n142_part_vertices(part);

					if (part->pass == DC_MODEL_PART_TRANSPARENT)
					{
						extern char const *dc_n142_tshader;
						extern int dc_n142_ttype;
						const char *tag_name_strip_path(char const *name); /* (tag_files.h) */
						short r;

						dc_n142_verts_t += v;
						dc_n142_parts_t++;
						dc_n142_ttype = part->shader ? part->shader->base.type : -1;
						for (r = 0; r < model->shaders.count; r++)
						{
							struct model_shader_reference *reference =
								TAG_BLOCK_GET_ELEMENT(&model->shaders, r, struct model_shader_reference);

							if (reference->shader.index != NONE &&
								shader_definition_get(reference->shader.index) == part->shader)
								dc_n142_tshader = tag_name_strip_path(tag_get_name(reference->shader.index));
						}
					}
					else
					{
						dc_n142_verts += v;
						dc_n142_parts++;
					}
				}
		}
	}
#endif

	/* the relative matrices (render_model's) */
	node_count = (short)MIN(model->nodes.count, MAXIMUM_NODES_PER_MODEL);
	if (render_model_kept_relative_matrices)
	{
		relative_node_matrices_used = render_model_kept_relative_matrices;
	}
	else
	{
		DC_PREP_BEGIN(matrices_start);
#ifdef NODE_MATRICES_KEPT_BUILT
		if (DC_NODE_MATRICES_KEPT && unique_identifier!=NONE && !TEST_FLAG(flags, _render_model_first_person_bit))
		{
			relative_node_matrices_used = node_matrices_kept(unique_identifier, model_index, model, node_matrices,
				node_count, relative_node_matrices);
		}
		else
#endif
#ifdef RELATIVE_ONCE_BUILT
		if (RELATIVE_ONCE)
		{
			relative_node_matrices_used = relative_once(model_index, model, node_matrices, node_count,
				relative_node_matrices);
		}
		else
#endif
		for (node_index = 0; node_index<node_count; node_index++)
		{
			struct model_node *node = TAG_BLOCK_GET_ELEMENT(&model->nodes, node_index, struct model_node);

			MATRIX4X3_MULTIPLY_RENDER( /* port: (small-wins RX-F) */
				&node_matrices[node_index],
				&node->runtime_default_inverse_matrix,
				&relative_node_matrices[node_index]);
		}
		DC_PREP_END(DC_PREP_NODE_MATRICES, matrices_start);
		DC_PREP_COUNT(DC_PREP_NODES, node_count);
	}

	lean.node_matrices = (struct real_matrix4x3 const *)relative_node_matrices_used;
	lean.lighting = lighting;
	lean.change_colors = change_colors ? change_colors : default_render_model_change_colors;
	lean.centroid = (union real_point3d const *)centroid;
	lean.radius = radius;
	lean.node_count = node_count;
	lean.forced_shader_permutation_index = forced_shader_permutation_index;
	lean.geometry_flags = TEST_FLAG(flags, _render_model_no_planar_fog_bit) ?
		FLAG(_rasterizer_geometry_atmospheric_fog_but_no_planar_fog_bit) : 0;
	lean.unique_identifier = unique_identifier;
	lean.parameters = NULL;
	lean.base_map_scale = &model->base_map_scale; /* (phase FO's E: an environment shader's part reads it) */
	if (transparent_count)
	{
		/* (render_model's parameters, as it makes them for this draw: no effect, not immediate or first person; phase
		G2B's U: the list's effect, of type none, its modifier at rest, as render_object_list passes it) */
		model_parameters.effect = model_effect ? *model_effect :
			default_render_model_effect; /* (none: render_object's, zeroed) */
		model_parameters.unique_identifier = unique_identifier;
		model_parameters.lighting = *lighting;
		model_parameters.centroid = *centroid;
		model_parameters.radius = radius;
		model_parameters.animation.colors = change_colors ? change_colors : default_render_model_change_colors;
		model_parameters.animation.values = function_values ? function_values : default_function_values;
		model_parameters.skinning.node_matrices = relative_node_matrices_used;
		model_parameters.skinning.node_matrix_count = node_count;
		model_parameters.geometry_flags = 0;
		model_parameters.base_map_scale = model->base_map_scale;
		SET_FLAG(model_parameters.geometry_flags, _rasterizer_geometry_atmospheric_fog_but_no_planar_fog_bit,
			TEST_FLAG(flags, _render_model_no_planar_fog_bit));
		lean.parameters = &model_parameters;
	}
	/* (the bench's objects line, as rasterizer_model_begin and _end charge it) */
	{
		int bench_line = dc_bench_line_claim(DC_BENCH_LINE_PREP, DC_BENCH_LINE_OBJECTS);

		taken = dc_native_model_lean(&lean, lists, list_count);
		if (taken && transparent_count)
		{
#ifdef DC_NATIVE_FIXTURES_BUILT
			/* port: (phase LDB's LD3) an inert fixture the static merge did not take: its transparent parts' groups
			submitted without the Xbox begin (render_model_static's, above) */
			if (DC_NATIVE_FIXTURES && light_fixture_port_inert(unique_identifier))
			{
				short k;

				transparent_parts_lean = &model_parameters;
				for (k = 0; k < list_count; k++)
				{
					if (!static_fixture_parts(lists[k]))
						transparent_parts_lean = NULL;
				}
			}
#endif
			/* (render_model_parts_compiled's transparent pass, then rasterizer_model_end's) */
			render_model_transparent_parts(lists, list_count, &model_parameters.skinning,
				forced_shader_permutation_index, (long)flags);
#ifdef DC_NATIVE_FIXTURES_BUILT
			transparent_parts_lean = NULL;
#endif
			if (!dc_native_model_end())
			{
				_rasterizer_model_end();
			}
		}
		dc_bench_line_leave(bench_line);
	}
	return taken;
}

#if defined(HALO_DC_STATIC_MERGE) || defined(HALO_DC_STATIC_MERGE_PARITY) || defined(HALO_DC_STATIC_MERGE_AB)
/* port: phase SB (an internal note): render_model_lean's geometry and part lists for each
member (a model of one node, its relative matrix the member's), then the native path's draw of them together. A
member render_model_lean would refuse is left undrawn for the caller (its own draw refuses it too, or takes it the
long way) */
static struct dc_native_static_member static_members[48];
#ifdef HALO_DC_PROBE_LN
extern unsigned long dc_ln_why[2][16]; /* (PROBE, phase LN: dc_xbox_native.c's) */
boolean light_fixture_port_inert(long object_index);
#define LN_STATIC_WHY(member, reason) (dc_ln_why[light_fixture_port_inert((member)->unique_identifier) ? 1 : 0][reason]++)
#else
#define LN_STATIC_WHY(member, reason) ((void)0)
#endif

#ifdef DC_NATIVE_FIXTURES_BUILT
/* (phase LDB's LD3: a fixture's transparent parts submitted as render_model_lean submits them: its parameters as it
makes them) */
static void static_fixture_transparent(
	struct render_model_static_member const *member,
	struct model const *model,
	struct dc_model_part_list const *const *lists,
	short list_count)
{
	struct rasterizer_model_begin_parameters parameters;

	parameters.effect = default_render_model_effect;
	parameters.unique_identifier = member->unique_identifier;
	parameters.lighting = *member->lighting;
	parameters.centroid = *(real_point3d const *)member->centroid;
	parameters.radius = member->radius;
	parameters.animation.colors = member->change_colors ? (real_rgb_color const *)member->change_colors :
		default_render_model_change_colors;
	parameters.animation.values = member->function_values ? member->function_values : default_function_values;
	parameters.skinning.node_matrices = (real_matrix4x3 const *)member->relative_node_matrices;
	parameters.skinning.node_matrix_count = 1;
	parameters.geometry_flags = 0;
	parameters.base_map_scale = model->base_map_scale;
	SET_FLAG(parameters.geometry_flags, _rasterizer_geometry_atmospheric_fog_but_no_planar_fog_bit,
		TEST_FLAG(member->flags, _render_model_no_planar_fog_bit));
	transparent_parts_lean = &parameters;
	render_model_transparent_parts(lists, list_count, &parameters.skinning, member->forced_shader_permutation_index,
		(long)member->flags);
	transparent_parts_lean = NULL;
}

/* (LD4: a double's lists, kept apart from the merged draw's) */
struct static_double
{
	short member_index;
	short list_count;
	struct dc_model_part_list const *lists[DC_NATIVE_STATIC_LISTS];
};
#endif

void render_model_static(
	struct render_model_static_member *members,
	short count)
{
	short member_index, taken = 0;
	short at[48];
#ifdef DC_NATIVE_FIXTURES_BUILT
	struct static_double doubles[8];
	short double_count = 0;
#endif

	if (render_model_nodes || render_model_markers || render_model_vertex_counts || render_model_index_counts ||
		render_model_no_geometry || rasterizer_debug_options.debug_model_vertices_enabled ||
		rasterizer_debug_options.debug_model_lod != NONE || !dc_model_parts_compiled)
	{
		return;
	}
	for (member_index = 0; member_index < count && taken < 48; member_index++)
	{
		struct render_model_static_member *member = &members[member_index];
		struct dc_native_static_member *native = &static_members[taken];
		struct model *model = model_definition_get(member->model_index);
		real level_of_detail_pixels = member->level_of_detail_pixels;
		short region_count, list_count = 0, region_index, geometry_detail_level_index;
		boolean refused = FALSE;

		if (model->node_list_checksum == CORTANA_MODEL_NODE_LIST_CHECKSUM &&
			TEST_FLAG(global_scenario_get()->flags, _scenario_cortana_hack_bit))
		{
			continue;
		}
		/* (render_model's: under the model's least detail it is not drawn) */
		if (!(level_of_detail_pixels >= model->detail_cutoff_pixels[0]))
		{
			member->drawn = TRUE;
			continue;
		}
		/* the geometry (render_model_lean's choice, as it makes it) */
		geometry_detail_level_index = NUMBER_OF_DETAIL_LEVELS_PER_MODEL-1;
		while (geometry_detail_level_index>(DC_AB2(DC_AB2_TIER_B_OFF) ? 1 : 0) &&
			level_of_detail_pixels*halo_dc_lod_scale<model->detail_cutoff_pixels[geometry_detail_level_index])
		{
			geometry_detail_level_index--;
		}
#if defined(HALO_DC_LOD_HYSTERESIS) || defined(HALO_DC_FAR_COVER_AB)
#ifdef HALO_DC_FAR_COVER_AB
		if (DC_AB3(DC_AB3_LOD_HYSTERESIS) &&
#else
		if (
#endif
			!(member->flags & ~FLAG(_render_model_no_planar_fog_bit)))
		{
			geometry_detail_level_index = lod_hysteresis(model, level_of_detail_pixels*halo_dc_lod_scale,
				DC_AB2(DC_AB2_TIER_B_OFF) ? 1 : 0, geometry_detail_level_index, member->unique_identifier);
		}
#endif
#ifdef HALO_DC_FAR_COVER_AB
		if (geometry_detail_level_index==0 && (model->flags&MODEL_FLAG_PORT_COVER_TWIN) && !DC_AB3(DC_AB3_FAR_COVER))
		{
			geometry_detail_level_index = 1;
		}
#endif
		region_count = (short)MIN(MIN(model->regions.count, MAXIMUM_REGIONS_PER_OBJECT), DC_NATIVE_STATIC_LISTS);
		if (model->regions.count > DC_NATIVE_STATIC_LISTS)
		{
			LN_STATIC_WHY(member, 9);
			continue;
		}
		for (region_index = 0; region_index<region_count && !refused; region_index++)
		{
			struct model_region *region = TAG_BLOCK_GET_ELEMENT(&model->regions, region_index, struct model_region);
			char permutation_index = member->region_permutation_indices[region_index];
			struct model_region_permutation *permutation;
			short geometry_index;

			if (permutation_index==NONE)
			{
				continue;
			}
			if (!VALID_INDEX(permutation_index, region->permutations.count))
			{
				refused = TRUE;
				break;
			}
			permutation = TAG_BLOCK_GET_ELEMENT(&region->permutations, permutation_index, struct model_region_permutation);
			geometry_index = permutation->geometry_indices[geometry_detail_level_index];
			if (geometry_index==NONE)
			{
				continue;
			}
			if (!VALID_INDEX(geometry_index, model->geometries.count) ||
				!(native->lists[list_count] = model_geometry_part_list(model,
					TAG_BLOCK_GET_ELEMENT(&model->geometries, geometry_index, struct model_geometry))) ||
#ifdef DC_NATIVE_FIXTURES_BUILT
				(member->fixture ? !static_fixture_parts(native->lists[list_count]) :
#endif
				native->lists[list_count]->pass_counts[DC_MODEL_PART_TRANSPARENT]
#ifdef DC_NATIVE_FIXTURES_BUILT
				)
#endif
				)
			{
				refused = TRUE;
				break;
			}
			list_count++;
		}
#ifdef DC_NATIVE_FIXTURES_BUILT
		if (refused || !dc_native_model_lean_parts(native->lists, list_count, member->fixture))
#else
		if (refused || !dc_native_model_lean_parts(native->lists, list_count, FALSE))
#endif
		{
			LN_STATIC_WHY(member, refused ? 10 : 11);
			continue;
		}
#ifdef DC_NATIVE_FIXTURES_BUILT
		if (member->fixture && member->double_of != NONE && double_count < (short)NUMBEROF(doubles))
		{
			/* (LD4: its opaque parts left to its partner's draw; its lists kept for its transparent parts) */
			doubles[double_count].member_index = member_index;
			doubles[double_count].list_count = list_count;
			csmemcpy(doubles[double_count].lists, native->lists, list_count * sizeof(native->lists[0]));
			double_count++;
			continue;
		}
#endif
		native->list_count = list_count;
		native->lean.node_matrices = (struct real_matrix4x3 const *)member->relative_node_matrices;
		native->lean.lighting = member->lighting;
		native->lean.change_colors = member->change_colors ? (void const *)member->change_colors :
			(void const *)default_render_model_change_colors;
		native->lean.centroid = member->centroid;
		native->lean.radius = member->radius;
		native->lean.node_count = 1;
#ifdef HALO_DC_PROBE_N166_STATUE
		{
			short dc_li_body_node_count(long object_index); /* (PROBE N166's statue, render_objects.c) */

			native->lean.node_count = dc_li_body_node_count(member->unique_identifier);
		}
#endif
		native->lean.forced_shader_permutation_index = member->forced_shader_permutation_index;
		native->lean.geometry_flags = TEST_FLAG(member->flags, _render_model_no_planar_fog_bit) ?
			FLAG(_rasterizer_geometry_atmospheric_fog_but_no_planar_fog_bit) : 0;
		native->lean.unique_identifier = member->unique_identifier;
		native->lean.parameters = NULL;
		native->lean.base_map_scale = &model->base_map_scale;
		native->drawn = FALSE;
		at[taken++] = member_index;
	}
	if (!taken)
	{
		return;
	}
	{
		int bench_line = dc_bench_line_claim(DC_BENCH_LINE_PREP, DC_BENCH_LINE_OBJECTS);

		dc_native_static_draw(static_members, taken);
#ifdef DC_NATIVE_FIXTURES_BUILT
		/* (LD3: each drawn fixture's transparent parts; LD4: a double's, its partner drawn) */
		for (member_index = 0; member_index < taken; member_index++)
		{
			struct render_model_static_member *member = &members[at[member_index]];
			short k;

			if (!member->fixture || !static_members[member_index].drawn)
				continue;
			static_fixture_transparent(member, model_definition_get(member->model_index),
				static_members[member_index].lists, static_members[member_index].list_count);
			for (k = 0; k < double_count; k++)
			{
				struct render_model_static_member *twin = &members[doubles[k].member_index];

				if (twin->double_of == member->unique_identifier && !twin->drawn)
				{
					static_fixture_transparent(twin, model_definition_get(twin->model_index), doubles[k].lists,
						doubles[k].list_count);
					twin->drawn = TRUE;
				}
			}
		}
#endif
		dc_bench_line_leave(bench_line);
	}
	for (member_index = 0; member_index < taken; member_index++)
	{
		if (static_members[member_index].drawn)
		{
			members[at[member_index]].drawn = TRUE;
		}
	}
}
#endif
#endif


#if (defined(HALO_DC_SMALL_PICKUPS) || defined(HALO_DC_SMALL_PICKUPS_AB)) && defined(HALO_DC_MODEL_PARTS_COMPILED)
/* port: phase FO3 (build.py --small-pickups): a model's colour as a pickup's square draws it, the mean of its model
and environment shaders' base maps' means (each texture's, kept at its load), then of their self-illuminations'
middle colours. FALSE: none (it is drawn as it is) */
boolean render_model_mean_color(
	long model_index,
	real color[6])
{
	struct model *model = model_definition_get(model_index);
	short index, count = 0;

	color[0] = color[1] = color[2] = color[3] = color[4] = color[5] = 0.0f;
	for (index = 0; index<model->shaders.count; index++)
	{
		struct model_shader_reference *reference =
			TAG_BLOCK_GET_ELEMENT(&model->shaders, index, struct model_shader_reference);
		float mean[4], glow[3];

		if (reference->shader.index!=NONE && dc_native_shader_mean(shader_definition_get(reference->shader.index), mean, glow))
		{
			color[0] += mean[0];
			color[1] += mean[1];
			color[2] += mean[2];
			color[3] += glow[0];
			color[4] += glow[1];
			color[5] += glow[2];
			count++;
		}
	}
	if (!count)
	{
		return FALSE;
	}
	color[0] /= (real)count;
	color[1] /= (real)count;
	color[2] /= (real)count;
	color[3] /= (real)count;
	color[4] /= (real)count;
	color[5] /= (real)count;
	return TRUE;
}
#endif

/* port: TRUE the first time a map's model, animation or other tag data is
found bad. The checks run every frame; the report goes out once. */
boolean model_data_report_once(
	void const *data)
{
	static void const *reported_data[32];
	static long next_reported_index = 0;
	/* (and no more than this many reports in all: with more bad tags than
	the list holds, each would push another out and be reported again
	every frame) */
	static long report_count = 0;
	long reported_index;

	for (reported_index = 0; reported_index<(long)NUMBEROF(reported_data); reported_index++)
	{
		if (reported_data[reported_index]==data)
		{
			return FALSE;
		}
	}
	if (report_count >= 4 * (long)NUMBEROF(reported_data))
	{
		return FALSE;
	}
	report_count++;
	reported_data[next_reported_index] = data;
	next_reported_index = (next_reported_index+1)%(long)NUMBEROF(reported_data);

	return TRUE;
}

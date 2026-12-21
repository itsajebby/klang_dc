/*
DC_VERTEX_FLOOR_TAGS.C

The vertex floor microbench's data (build.py --vertex-floor,
dc_vertex_floor.c): the converter's GEOM blocks of the map that is loaded,
found through its tags, against the game's headers as its units are. Three
sets: the structure BSP's materials, the first person's models (the arms and
the assault rifle) and a character's (the cyborg), each model's every
region at its first permutation's most detailed geometry.
*/

#ifdef HALO_DC_VERTEX_FLOOR

#include "cseries.h"
#include "tag_files/tag_files.h"
#include "tag_files/tag_groups.h"
#include "models/model_definitions.h"
#include "rasterizer/rasterizer_geometry.h"
#include "scenario/scenario.h"
#include "structures/structure_bsp_definitions.h"

#include "dc_geometry.h"
#include "dc_xbox_native.h"

/* (models.c's, which keeps them to itself) */
struct vertex_floor_model_geometry
{
	byte reserved[0x24];
	struct tag_block parts;
};

struct vertex_floor_model_part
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

typedef char verify_vertex_floor_model_geometry_size[sizeof(struct vertex_floor_model_geometry) == 0x30 ? 1 : -1];
typedef char verify_vertex_floor_model_part_size[sizeof(struct vertex_floor_model_part) == 0x68 ? 1 : -1];

static int model_blocks(char const *name, struct dc_geometry_header const **blocks, int count, int max)
{
	long tag_index = tag_loaded(MODELS_GROUP_TAG, name);
	struct model *model;
	long region_index;

	if (tag_index == NONE || !(model = model_definition_get(tag_index)))
		return count;
	for (region_index = 0; region_index < model->regions.count; region_index++)
	{
		struct model_region *region = TAG_BLOCK_GET_ELEMENT(&model->regions, region_index, struct model_region);
		struct model_region_permutation *permutation;
		struct vertex_floor_model_geometry *geometry;
		short geometry_index = NONE;
		long part_index;
		int level;

		if (!region || region->permutations.count < 1)
			continue;
		permutation = TAG_BLOCK_GET_ELEMENT(&region->permutations, 0, struct model_region_permutation);
		/* (super high first) */
		for (level = 4; permutation && level >= 0 && geometry_index == NONE; level--)
			geometry_index = permutation->geometry_indices[level];
		if (geometry_index == NONE || geometry_index >= model->geometries.count)
			continue;
		geometry = TAG_BLOCK_GET_ELEMENT(&model->geometries, geometry_index, struct vertex_floor_model_geometry);
		for (part_index = 0; geometry && part_index < geometry->parts.count && count < max; part_index++)
		{
			struct vertex_floor_model_part *part =
				TAG_BLOCK_GET_ELEMENT(&geometry->parts, part_index, struct vertex_floor_model_part);
			struct dc_geometry_header const *block = part ? dc_geometry_block(&part->vertex_buffer) : NULL;

			if (block && block->kind == DC_GEOMETRY_KIND_MODEL)
				blocks[count++] = block;
		}
	}
	return count;
}

/* set 0: the structure; 1: the first person's arms, 2 its assault rifle;
3: the character. The blocks found, at most max (0 before the map is
loaded) */
int halo_dc_vertex_floor_blocks(int set, struct dc_geometry_header const **blocks, int max)
{
	int count = 0;

	if (set == 0)
	{
		struct structure_bsp *bsp = global_structure_bsp_get();
		long lightmap_index, material_index;

		if (!bsp)
			return 0;
		for (lightmap_index = 0; lightmap_index < bsp->lightmaps.count; lightmap_index++)
		{
			struct structure_lightmap *lightmap =
				TAG_BLOCK_GET_ELEMENT(&bsp->lightmaps, lightmap_index, struct structure_lightmap);

			for (material_index = 0; lightmap && material_index < lightmap->materials.count && count < max;
				material_index++)
			{
				struct structure_material *material =
					TAG_BLOCK_GET_ELEMENT(&lightmap->materials, material_index, struct structure_material);
				struct dc_geometry_header const *block = material ? dc_geometry_block(&material->vertices) : NULL;

				if (block && block->kind == DC_GEOMETRY_KIND_STRUCTURE)
					blocks[count++] = block;
			}
		}
		return count;
	}
	if (set == 1)
		return model_blocks("characters\\cyborg\\fp\\fp", blocks, count, max);
	if (set == 2)
		return model_blocks("weapons\\assault rifle\\fp\\fp", blocks, count, max);
	return model_blocks("characters\\cyborg\\cyborg", blocks, count, max);
}

#endif

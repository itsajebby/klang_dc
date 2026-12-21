/*
DC_MATERIAL_TYPES.H

The console's material types (the project plan D1, phase 3): every draw is one of
these, classified offline. The converter (dreamcast/tools/convert_map/
materials.py, whose TYPES and REASONS lists are these in the same order)
gives each shader tag of a map its type in the map's MATL section
(FORMAT.md, "MATL"); the draws that are not a shader tag's (the HUD, text,
effects) are typed where the game makes them. dc_xbox_native.c draws each
type; a draw of a type it lacks, or of no type, is the flat magenta
placeholder, said once on the serial log.

A type is a family of the Xbox's shaders, not one shader. Each draws:
- ENVIRONMENT: the structure's lightmap times its base map, the primary
  detail map near the eye (D10: two passes); bump, the secondary and micro
  detail maps and the specular highlight left out; a reflective one's
  reflection as one added pass of its cube map's mean colour at the
  vertices (phase 2's: section 3's "baked tint"). _ALPHA_TESTED is cut out
  punch-through; _SELF_ILLUMINATED adds its self-illumination map times its
  animated colours.
- PLANAR_FOG: a fog plane's (and the atmospheric fog's) colour over the
  fogged surfaces by a density at each vertex, folded into their passes.
- MODEL: the base map times the lit colour (ambient, distant lights, point
  lights by their falloff at the model's centre, as distant lights), team
  colour as a tint of the whole part (D10), self-illumination at the
  vertices; opaque or punch-through.
- TRANSPARENT_ONE_MAP, _LAYERED: the transparent generic and chicago
  shaders, as passes the material compiler made from their combiners
  offline (a recipe in MATL): one map, or several (other maps at their
  average colour where a pass cannot hold them).
- GLASS (tint and diffuse; reflection left out), WATER (its base map;
  ripples and reflection left out), PLASMA (one noise map, coloured and
  added), CAMOUFLAGE (the model faint and alpha blended, brighter at its
  edges), SHIELD (the shield family's first map added over the model),
  METER (its sweep kept at 8 bits by the converter, the fill baked exact
  into a small texture when it changes).
- EFFECT_SPRITE, EFFECT_STRIP: particles, and contrails, light volumes
  and unlit geometry: a map times a tint and a fade, by blend function.
- DECAL, GLOW (sun glow, lens flares): a map times a colour, by blend.
- SCREEN_ONE_MAP, SCREEN_LAYERED, TEXT, SCREEN_FLAT: the HUD's and the
  menus' 2D draws. Layered: a widget's art without its overlays' glow
  (section 3, "fewer glows"); the motion sensor, its blips and sweep added
  within its quad, clipped to its mask's circle.
*/

#ifndef __HALO_DC_MATERIAL_TYPES_H
#define __HALO_DC_MATERIAL_TYPES_H

#include <stdint.h>

enum dc_material_type
{
	DC_MATERIAL_TYPE_PLACEHOLDER,
	DC_MATERIAL_TYPE_ENVIRONMENT,
	DC_MATERIAL_TYPE_ENVIRONMENT_ALPHA_TESTED,
	DC_MATERIAL_TYPE_ENVIRONMENT_SELF_ILLUMINATED,
	DC_MATERIAL_TYPE_PLANAR_FOG,
	DC_MATERIAL_TYPE_MODEL,
	DC_MATERIAL_TYPE_TRANSPARENT_ONE_MAP,
	DC_MATERIAL_TYPE_TRANSPARENT_LAYERED,
	DC_MATERIAL_TYPE_GLASS,
	DC_MATERIAL_TYPE_WATER,
	DC_MATERIAL_TYPE_PLASMA,
	DC_MATERIAL_TYPE_CAMOUFLAGE,
	DC_MATERIAL_TYPE_SHIELD,
	DC_MATERIAL_TYPE_METER,
	DC_MATERIAL_TYPE_EFFECT_SPRITE,
	DC_MATERIAL_TYPE_EFFECT_STRIP,
	DC_MATERIAL_TYPE_DECAL,
	DC_MATERIAL_TYPE_GLOW,
	DC_MATERIAL_TYPE_SCREEN_ONE_MAP,
	DC_MATERIAL_TYPE_SCREEN_LAYERED,
	DC_MATERIAL_TYPE_TEXT,
	DC_MATERIAL_TYPE_SCREEN_FLAT,
	NUMBER_OF_DC_MATERIAL_TYPES
};

/* an entry's flags */
enum
{
	DC_MATERIAL_FLAG_APPROXIMATE = 1 << 0,
	DC_MATERIAL_FLAG_ALPHA_TESTED = 1 << 1,
	DC_MATERIAL_FLAG_TWO_SIDED = 1 << 2,
	/* the recipe builds a colour in the PVR's secondary accumulation buffer */
	DC_MATERIAL_FLAG_SECONDARY = 1 << 3,
	/* its passes are drawn a triangle at a time (dc_materials.h, interleave) */
	DC_MATERIAL_FLAG_INTERLEAVE = 1 << 4,
	/* a stage's c0 animates: recipe and recipe_animated are the passes at a
	quarter and three quarters of its animation, the same but for their
	coefficients, lerped by the stage's function at the draw */
	DC_MATERIAL_FLAG_ANIMATED = 1 << 5,
	/* (bit 6 is the converter's own, FLAG_SKY) a model shader's third and fourth means are its masks over its own
	triangles (convert_map/materials.py model_masks): the third's alpha the change colour's share, its RGB the
	reflection's mean but for the lighting's tint; the fourth's RGB the base map's mean, its alpha 0xFF where the
	reflection outweighs the base (the part drawn untextured: the base's mean lit plus the reflection) */
	DC_MATERIAL_FLAG_MODEL_MASKS = 1 << 7,
};

/* why an entry approximates (its reason) */
enum
{
	DC_MATERIAL_REASON_NONE,
	DC_MATERIAL_REASON_SAMPLED,               /* maps sampled at their average colour */
	DC_MATERIAL_REASON_UNCLAMPED,             /* a clamp the PVR cannot apply */
	DC_MATERIAL_REASON_FRAMEBUFFER,           /* subtract, min, max: blends the PVR lacks */
	DC_MATERIAL_REASON_NO_FORM,               /* a mux on a texel, a dot product */
	DC_MATERIAL_REASON_ENVIRONMENT_MAPS,      /* bump, secondary and micro detail, specular */
	DC_MATERIAL_REASON_MODEL_MAPS,            /* detail, multipurpose masks, reflection */
	DC_MATERIAL_REASON_REFLECTION,            /* reflection left out */
	DC_MATERIAL_REASON_PLASMA,                /* the plasma's two-map compare as one map */
	DC_MATERIAL_REASON_FOG_DENSITY,           /* density at the vertices, not the maps */
	DC_MATERIAL_REASON_ANIMATION_FROZEN,      /* a stage's animated colour at rest */
	DC_MATERIAL_REASON_SELF_ILLUMINATION,     /* the plasma self-illumination's compare */
};

/* the shader groups, as an entry's group (materials.py SHADER_GROUPS) */
enum
{
	DC_MATERIAL_GROUP_ENVIRONMENT,       /* senv */
	DC_MATERIAL_GROUP_MODEL,             /* soso */
	DC_MATERIAL_GROUP_GENERIC,           /* sotr */
	DC_MATERIAL_GROUP_CHICAGO,           /* schi */
	DC_MATERIAL_GROUP_CHICAGO_EXTENDED,  /* scex */
	DC_MATERIAL_GROUP_GLASS,             /* sgla */
	DC_MATERIAL_GROUP_METER,             /* smet */
	DC_MATERIAL_GROUP_PLASMA,            /* spla */
	DC_MATERIAL_GROUP_WATER,             /* swat */
};

#define DC_MATERIAL_NO_RECIPE 0xFFFFu

/* the MATL section's header (32 bytes) */
struct dc_material_section_header
{
	uint32_t entry_count;
	uint32_t entries_offset;      /* from the section's start */
	uint32_t entry_size;          /* 36 */
	uint32_t recipes_offset;
	uint32_t recipes_size;
	uint32_t type_count;          /* NUMBER_OF_DC_MATERIAL_TYPES the converter knew */
	uint32_t reserved[2];
};

/* a shader tag's entry (36 bytes), sorted by tag index */
struct dc_material_entry
{
	uint16_t tag_index;
	uint16_t tag_salt;
	uint8_t type;                 /* DC_MATERIAL_TYPE_* */
	uint8_t flags;                /* DC_MATERIAL_FLAG_* */
	uint8_t reason;               /* DC_MATERIAL_REASON_* */
	uint8_t blend_function;       /* the tag's framebuffer blend function (transparent) */
	uint8_t fade_mode;            /* the tag's framebuffer fade mode (transparent) */
	uint8_t group;                /* DC_MATERIAL_GROUP_* */
	uint16_t recipe;              /* in 4-byte units from the recipes' start, or DC_MATERIAL_NO_RECIPE */
	uint16_t recipe_animated;     /* (DC_MATERIAL_FLAG_ANIMATED) */
	uint8_t animated_stage;       /* the stage whose c0 animates, or 0xFF */
	uint8_t pass_count;
	uint32_t means[4];            /* each stage's average texel (ARGB), for a sampled stage */
	uint16_t recipe_sky;          /* drawn as the sky (an alpha blend): the planar fog's stage in the fade's */
	uint16_t composite;           /* its composite's record (dc_material_composite), or 0xFFFF; 0 in older maps */
};

/* (convert_map --transparent-composite: FORMAT.md, "MATL", "Composites") a
transparent shader's maps composed once a frame into one texture, each map a
layer through its transform, combined by the PVR's blend; the shader then
drawn as one map, the composite, by its own recipe */
#define DC_MATERIAL_COMPOSITE_MAGIC 0x53504d43u /* "CMPS" */
#define DC_MATERIAL_COMPOSITE_ALPHA 0x01      /* ARGB4444, else RGB565 */
#define DC_MATERIAL_COMPOSITE_PERIODIC 0x02
#define DC_MATERIAL_COMPOSITE_INTERLEAVE 0x04
#define DC_MATERIAL_COMPOSITE_LAYERS 4
#define DC_MATERIAL_COMPOSITE_WHITE (-1)
struct dc_material_composite
{
	uint32_t magic;
	uint16_t recipe;              /* the shader drawn as one map, the composite at stage 0 */
	uint8_t pass_count;
	uint8_t flags;                /* DC_MATERIAL_COMPOSITE_* */
	uint8_t width_log2, height_log2;
	uint8_t layer_count;
	uint8_t type;                 /* the drawn recipe's DC_MATERIAL_TYPE_TRANSPARENT_ONE_MAP or _LAYERED */
	struct
	{
		int8_t map;               /* the shader's map index, or DC_MATERIAL_COMPOSITE_WHITE */
		uint8_t source, destination; /* the PVR's blend factors (PVR_BLEND_*) */
		uint8_t pad;
	} layers[DC_MATERIAL_COMPOSITE_LAYERS];
};

typedef char dc_material_composite_size_assert[sizeof(struct dc_material_composite) == 28 ? 1 : -1];

/* (phase WPB's B, the converter's --shield-band; FORMAT.md, "MATL") a band composite: the same 12 bytes as a CMPS
record to its type, then layer_count layers of 8 bytes (in place of the 4 x 4 above), each a map (or a flat layer, -1)
at a vertex colour: the shield family's band composed by the PVR's blends (materials.band_plan) */
#define DC_MATERIAL_COMPOSITE_BAND_MAGIC 0x42504d43u /* "CMPB" */
#define DC_MATERIAL_COMPOSITE_BAND_LAYERS 24
#define DC_MATERIAL_COMPOSITE_HEAD 12
struct dc_material_band_layer
{
	int8_t map;                   /* the shader's map index (its texture times the colour, its alpha used), or -1: the colour */
	uint8_t source, destination;  /* the PVR's blend factors (PVR_BLEND_*) */
	uint8_t pad;
	uint32_t argb;                /* the vertex colour */
};

typedef char dc_material_band_layer_size_assert[sizeof(struct dc_material_band_layer) == 8 ? 1 : -1];

/* the effects tier's record (32 bytes, version 3: between the header and
the entries, whose offset is then 64): what the console decides per frame
of the converter's effects tier (convert_map/tiers.py's EFFECTS) */
#define DC_MATERIAL_EFFECTS_MAGIC 0x52544645u /* "EFTR" */
struct dc_material_effects
{
	uint32_t magic;
	uint16_t particles_maximum;   /* alive at most (one view's, scaled by view_share) */
	uint16_t particles_thinning;  /* past this many alive, every other one */
	float particles_minimum_pixels; /* none smaller across from every view */
	uint8_t view_share[4];        /* the share of the budget with 1 to 4 views, in percent */
	float decal_range_per_radius; /* a decal drawn within this times its size of the eye, */
	float decal_nearest;          /* but at least this far, */
	float decal_farthest;         /* and no farther (world units) */
	uint32_t flags;               /* DC_MATERIAL_EFFECTS_* (0 in maps before 2026-12-12) */
};

/* port: (phase GT, the project plan D287; the user, 2026-12-12) the map's structure glass not drawn at 3 and 4 views: the converter's
--glass-cut-many-views, a map's own words (Carousel's); the console's --glass-cut-maps reads it */
#define DC_MATERIAL_EFFECTS_GLASS_CUT_MANY_VIEWS 0x1u

typedef char dc_material_effects_size_assert[sizeof(struct dc_material_effects) == 32 ? 1 : -1];
typedef char dc_material_entry_size_assert[sizeof(struct dc_material_entry) == 36 ? 1 : -1];
typedef char dc_material_section_header_size_assert[sizeof(struct dc_material_section_header) == 32 ? 1 : -1];

#endif

/*
DC_EFFECTS_CENSUS.H

DIAGNOSTIC (build.py --effects-census FRAMES): the effects line by class
(an internal note, step 1). render.c names the class of each
effect it draws; a transparent group drawn later in the sorted list is
charged to the class that made it. Every FRAMES frames the census prints
each class's milliseconds and TA parameters (KB, by dc_pvr.c's estimate) a
frame. Its clock reads cost time, so the effects line of a census build
is longer than a plain build's: read the shares, not the sum.
*/

#ifndef __HALO_DC_EFFECTS_CENSUS_H
#define __HALO_DC_EFFECTS_CENSUS_H

enum
{
	DC_EFFECTS_CENSUS_OUTSIDE,          /* not an effect: the frame's other work */
	DC_EFFECTS_CENSUS_SKY,
	DC_EFFECTS_CENSUS_LENS_FLARES,
	DC_EFFECTS_CENSUS_DECALS,
	DC_EFFECTS_CENSUS_STRUCTURE_TRANSPARENT,
	DC_EFFECTS_CENSUS_WEATHER,
	DC_EFFECTS_CENSUS_PARTICLES,
	DC_EFFECTS_CENSUS_PARTICLE_SYSTEMS,
	DC_EFFECTS_CENSUS_CONTRAILS,
	DC_EFFECTS_CENSUS_MODEL_TRANSPARENT, /* transparent groups made outside the classes above: models' */
	DC_EFFECTS_CENSUS_WIDGETS,          /* glows, light volumes, flags, antennas */
	DC_EFFECTS_CENSUS_WATER,
	DC_EFFECTS_CENSUS_DETAIL_OBJECTS,
	DC_EFFECTS_CENSUS_SORT,             /* the transparent list's sort, begin and end */
	DC_EFFECTS_CENSUS_SCREEN,           /* screen effects: the flash, the fog screen (other lines) */
	DC_EFFECTS_CENSUS_SKY_LAYERS,       /* the sky's transparent layers (within the sky) */
	/* PROBE (phase DUDP): the sorted draws of the groups these made, apart from their build */
	DC_EFFECTS_CENSUS_PARTICLE_SYSTEM_DRAWS,
	DC_EFFECTS_CENSUS_CONTRAIL_DRAWS,
	DC_EFFECTS_CENSUS_PS_SPRITES,       /* (within the particle systems' walk) their build_sprite calls */
	DC_EFFECTS_CENSUS_COUNT
};

/* counts a frame, beside the classes (what a class's draws did) */
enum
{
	DC_EFFECTS_CENSUS_STRUCTURE_PIECES,      /* the structure's transparent pieces (dc_xbox_native.c) */
	DC_EFFECTS_CENSUS_STRUCTURE_VERTICES,    /* their vertices, each coloured for every pass */
	DC_EFFECTS_CENSUS_STRUCTURE_BEHIND,      /* pieces wholly behind the near plane */
	DC_EFFECTS_CENSUS_STRUCTURE_OFF_SCREEN,  /* pieces wholly in front and off the screen */
	/* PROBE (phase N40, the fight): the decals' draw (rasterizer_xbox_decals.c) */
	DC_EFFECTS_CENSUS_DECAL_CLUSTERS,        /* a layer's cluster with a decal to draw */
	DC_EFFECTS_CENSUS_DECALS_DRAWN,          /* decals given to a batch */
	DC_EFFECTS_CENSUS_DECAL_QUADS,           /* their quads */
	DC_EFFECTS_CENSUS_DECAL_BATCHES,         /* batches drawn (a blend or bitmap change, or the layer's end) */
	/* PROBE (phase N65): the sky's draw (render_sky.c, dc_xbox_native.c) */
	DC_EFFECTS_CENSUS_SKY_VIEWS,             /* views whose sky is drawn from its records */
	DC_EFFECTS_CENSUS_SKY_HIDDEN,            /* views whose sky the hidden-sky walk or rays left out */
	DC_EFFECTS_CENSUS_SKY_PARTS,             /* its parts drawn */
	DC_EFFECTS_CENSUS_SKY_VERTICES,          /* their blocks' vertices */
	DC_EFFECTS_CENSUS_SKY_TRIANGLES,         /* their blocks' triangles */
	DC_EFFECTS_CENSUS_SKY_PASS_TRIANGLES,    /* triangles times passes */
	DC_EFFECTS_CENSUS_SKY_PART_US,           /* each part's draw, microseconds (parts 0-5, the last the rest) */
	DC_EFFECTS_CENSUS_SKY_PART_US_LAST = DC_EFFECTS_CENSUS_SKY_PART_US + 5,
	/* PROBE (phase DUDP): the particle systems' walk (particle_systems.c) and the sprites' groups */
	DC_EFFECTS_CENSUS_PS_WALKED,             /* particles walked, a view each */
	DC_EFFECTS_CENSUS_PS_VISIBLE,            /* of them in a visible cluster */
	DC_EFFECTS_CENSUS_PS_BUILDS,             /* build_sprites_begin calls (a particle's state or transition) */
	DC_EFFECTS_CENSUS_SPRITE_GROUPS,         /* sprite groups made (build_sprites_end), any class */
	DC_EFFECTS_CENSUS_UNLIT_GROUPS,          /* the sorted list's dynamic unlit draws (DU's) */
	DC_EFFECTS_CENSUS_UNLIT_FREE,            /* of them additive (order-free) */
	DC_EFFECTS_CENSUS_UNLIT_ADJACENT,        /* of them the same shader, bitmap and flags as the one before */
	DC_EFFECTS_CENSUS_COUNTER_COUNT
};

#ifdef HALO_DC_EFFECTS_CENSUS
/* class becomes the current class; the one it was is returned */
int dc_effects_census_enter(int class);
int dc_effects_census_current(void);
void dc_effects_census_add(int counter, unsigned long amount);
#define DC_EFFECTS_CENSUS(class) ((void)dc_effects_census_enter(DC_EFFECTS_CENSUS_##class))
#else
#define DC_EFFECTS_CENSUS(class) ((void)0)
#endif

#endif

/*
DC_SKY_DOME.H

Phase N65 (build.py --sky-panorama): the sky drawn as one baked texture on a
dome of a few dozen vertices (dc_sky_dome.c).
*/

#ifndef __HALO_DC_SKY_DOME_H
#define __HALO_DC_SKY_DOME_H

/* the sky whose model is model_tag_index, drawn round eye in the view being
drawn, from the map's baked texture (BITM records keyed to the model's tag:
FORMAT.md). 0: the map has no bake for that sky (the sky is drawn as
before) */
int dc_sky_dome_draw(long model_tag_index, float const eye[3]);

#if defined(HALO_DC_SKY_LEAN) || defined(HALO_DC_PROBE_SW4)
/* port: phase SW4's LS (dc_sky_dome.c): transformed vertices' outcodes, a triangle's verdict from its corners' */
struct dc_native_vertex;
#define DC_SKY_BEHIND 16
#define DC_SKY_FAILS(a, b, c) ((((a) | (b) | (c)) & DC_SKY_BEHIND) || ((a) & (b) & (c) & 15))
void dc_sky_outcodes(struct dc_native_vertex const *vertices, unsigned long count, float const low[2], float const high[2],
	unsigned char *codes);
#endif

#endif

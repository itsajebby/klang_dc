/*
DC_SKY_CLOUDS.H

Phase CLB (build.py --sky-cloud-deck; the project plan D204; an internal note): the afternoon sky's clouds drawn
moving over the baked dome (dc_sky_dome.c), on the Xbox's own 29-vertex cloud deck, in three passes of the PVR's
secondary accumulation buffer (dc_sky_clouds.c).
*/

#ifndef __HALO_DC_SKY_CLOUDS_H
#define __HALO_DC_SKY_CLOUDS_H

/* the cloud deck of the sky whose model is model_tag_index (a record the converter's --sky-cloud-deck made: FORMAT.md,
"The sky's cloud deck"), drawn round eye in the view being drawn, the clouds' texture slid to game_time_sec (the shader's
own period). 0: the map has no deck for that sky, or it could not be drawn (nothing is) */
int dc_sky_clouds_draw(long model_tag_index, float const eye[3], float game_time_sec);

#endif

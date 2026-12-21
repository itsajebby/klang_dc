/*
DC_XBOX_PVR.H

What the Direct3D device (dc_xbox_pvr.c) shares with the native paths
(dc_xbox_native.c; an internal note): the constants and textures
as the game set them, so that the two cannot drift.
*/

#ifndef __HALO_DC_XBOX_PVR_H
#define __HALO_DC_XBOX_PVR_H

#include "dc_pvr.h"

/* the 192 vertex constant registers (hardware numbering: Direct3D's -96 is 0) */
const float (*dc_xbox_pvr_constants(void))[4];
/* the frame the texture eviction counts by: every view of a frame has the same */
unsigned long dc_xbox_pvr_frame(void);

/* the texture bound to stage `stage`, in video memory (NULL for none): the
map container's PVR texture of a map's bitmap (VQ or mipmapped, as the
texture says), or one converted from Xbox texels. A linear texture's
coordinates are texels of its Xbox size: coordinate_scale takes them to
[0, 1] */
const struct dc_pvr_texture *dc_xbox_pvr_stage_texture(int stage, float coordinate_scale[2]);
/* (--self-illumination-plasma) a self-illumination map's plasma texture
(PAL8, its palette bank the caller's), or NULL */
const struct dc_pvr_texture *dc_xbox_pvr_plasma_texture(long bitmap_tag_index);
#if defined(HALO_DC_TRANSPARENT_COMPOSITE) || defined(HALO_DC_SKY_CLOUD_DECK) || defined(HALO_DC_PLASMA_PATTERN)
/* (--transparent-composite, --sky-cloud-deck) a bitmap tag's first bitmap's texture, and its
coordinates' scale; NULL: none */
const struct dc_pvr_texture *dc_xbox_pvr_bitmap_texture(long bitmap_tag_index, float coordinate_scale[2]);
#endif
/* (phase N18) the header bound to a stage; a converted bitmap's texture by
its header, as dc_xbox_pvr_stage_texture would find it bound (NULL: not a
converted bitmap's) */
const void *dc_xbox_pvr_stage_header(int stage);
const struct dc_pvr_texture *dc_xbox_pvr_header_texture(const void *header, float coordinate_scale[2]);
/* (phase DSQ) a converted bitmap's texel as A8R8G8B8, by its header; 0: not a converted bitmap */
int dc_xbox_pvr_header_texel(const void *header, unsigned long x, unsigned long y, uint32_t *pixel);
/* the map's converted texture of a BITM record (tag, bitmap, layer), loaded
as a draw loads one; NULL if the container has none (phase N65's sky
panorama, keyed to the sky model's tag: dc_sky_dome.c) */
const struct dc_pvr_texture *dc_xbox_pvr_record_texture(long tag_index, int bitmap_index, int layer);
/* port: phase SRB: the last bytes of a record's data (the sky ring strip's geometry) into buffer, 32-byte aligned */
int dc_xbox_pvr_record_tail(long tag_index, int bitmap_index, int layer, unsigned long bytes, void *buffer);
/* how many maps' containers have been opened (a reader that keeps a record's data tells a new map's) */
unsigned long dc_xbox_pvr_map_opens(void);

/* whether draws go to the back buffer (the native paths draw nothing else) */
int dc_xbox_pvr_drawing_back_buffer(void);

/* a native draw done: counted as the device's are (dc_bench) */
void dc_xbox_pvr_native_drawn(unsigned long triangles);

/* For a native path that draws what the game set up on the device (the
transparent shaders' draws, dc_xbox_native.c): */

/* the vertex program a draw would run: its number as the device's trace
gives it (vertex_shader_table's index plus one) and its instruction count;
0 for none */
unsigned long dc_xbox_pvr_program(unsigned long *instruction_count);
/* vertex `vertex` of the bound streams through that program, as the
device runs it (for checking a native path against it): its 13 output
registers, and the clip-space position when the return is nonzero */
int dc_xbox_pvr_program_reference(unsigned long vertex, float (*outputs)[4], float clip[4]);
/* the draw's polygon state from the render states, as the device makes
its own: list, blending, depth test, culling, and stage `stage`'s texture
and addressing (-1: none). FALSE: that stage's texture is not loaded, or no
color is written (the draw draws nothing) */
int dc_xbox_pvr_draw_state(int stage, struct dc_pvr_state *state, float coordinate_scale[2]);
/* (phase N45) the vertex registers a lens flare's sprite leaves behind, as its Begin/End draw would */
void dc_xbox_pvr_flare_attributes(float x, float y, float z, unsigned long color);
/* a translucent world draw with no depth test made tested, not written:
the first-person weapon in front of it (dc_xbox_pvr.c) */
void dc_xbox_pvr_world_translucent_depth(struct dc_pvr_state *state);
/* room in video memory for bytes more of a texture the native paths make
(a meter's bake): the game's least recently drawn textures freed, as the
texture cache makes room for its own. FALSE: there is none */
int dc_xbox_pvr_texture_room(unsigned long bytes);
/* the material compiler's recipe for the bound pixel shader
(dc_materials.h; flags DC_MATERIAL_ALLOW_*), or NULL */
struct dc_material_recipe;
const struct dc_material_recipe *dc_xbox_pvr_recipe(unsigned long flags);
/* the same; as_device: a recipe that samples maps at the vertices draws
the map per pixel that the device's emulation draws (vertex_shade), not
the most detailed, so it looks as the device's draw did */
const struct dc_material_recipe *dc_xbox_pvr_recipe_staged(unsigned long flags, int as_device);
/* a stage's texels at a vertex, as a recipe samples them (the texture's
grid of means): the sampler, NULL where there is none, then each sample */
const void *dc_xbox_pvr_stage_sampler(int stage);
void dc_xbox_pvr_sample(const void *sampler, int stage, const float *coordinates, float out[4]);
/* a stage's texture's mean texel, 0-1 (a cube map, as the emulation reads
one). FALSE: none is loaded */
int dc_xbox_pvr_stage_average(int stage, float out[4]);
/* (phase FO3) a bitmap tag's first bitmap's mean texel, 0-1, without binding it. FALSE: none */
int dc_xbox_pvr_bitmap_mean(long bitmap_tag_index, float out[4]);
/* the converted bitmap bound to stage `stage`: its tag's index and its
bitmap's, and its coordinates' scale to [0, 1] (a linear bitmap's are
texels), without loading its texture. FALSE: none, or an Xbox texture */
int dc_xbox_pvr_stage_source(int stage, unsigned *tag_index, unsigned *bitmap_index, float coordinate_scale[2]);
/* a stage's texel at (u, v), 0-1 clamped, bilinear, read back from video
memory (slow: for what is sampled once and kept); FALSE: none */
int dc_xbox_pvr_stage_fetch(int stage, float u, float v, float out[4]);

#endif

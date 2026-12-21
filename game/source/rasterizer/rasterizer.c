/*
RASTERIZER.C

symbols in this file:
0016BFE0 0040:
	_rasterizer_initialize (0000)
0016C020 0010:
	_rasterizer_reset_state (0000)
0016C030 00e0:
	_rasterizer_frame_begin (0000)
0016C110 0010:
	_rasterizer_windows_begin (0000)
0016C120 0010:
	_rasterizer_window_begin (0000)
0016C130 0010:
	_rasterizer_window_get_fog (0000)
0016C140 0010:
	_rasterizer_window_set_fog (0000)
0016C150 0010:
	_rasterizer_window_end (0000)
0016C160 0010:
	_rasterizer_windows_end (0000)
0016C170 0010:
	_rasterizer_frame_end (0000)
0016C180 0010:
	_rasterizer_present (0000)
0016C190 0010:
	_rasterizer_dispose (0000)
0016C1A0 0010:
	_rasterizer_set_vblank_callback (0000)
0016C1B0 0010:
	_rasterizer_profile_enable (0000)
0016C1C0 0010:
	_rasterizer_dynamic_triangles_new (0000)
0016C1D0 0010:
	_rasterizer_dynamic_triangles_lock (0000)
0016C1E0 0010:
	_rasterizer_dynamic_triangles_unlock (0000)
0016C1F0 0010:
	_rasterizer_dynamic_triangles_delete (0000)
0016C200 0010:
	_rasterizer_dynamic_vertices_new (0000)
0016C210 0010:
	_rasterizer_dynamic_vertices_get_type (0000)
0016C220 0010:
	_rasterizer_dynamic_vertices_lock (0000)
0016C230 0010:
	_rasterizer_dynamic_vertices_unlock (0000)
0016C240 0010:
	_rasterizer_dynamic_vertices_delete (0000)
0016C250 0010:
	_rasterizer_debug_immediate_begin (0000)
0016C260 0010:
	_rasterizer_debug_immediate_line (0000)
0016C270 0010:
	_rasterizer_debug_immediate_triangle (0000)
0016C280 0010:
	_rasterizer_debug_immediate_end (0000)
0016C290 0010:
	_rasterizer_debug_immediate_begin_screenspace (0000)
0016C2A0 0010:
	_rasterizer_debug_immediate_line_screenspace (0000)
0016C2B0 0010:
	_rasterizer_debug_immediate_linestrip_screenspace (0000)
0016C2C0 0010:
	_rasterizer_debug_immediate_end_screenspace (0000)
0016C2D0 0010:
	_rasterizer_decals_initialize (0000)
0016C2E0 0010:
	_rasterizer_decals_update_function_pointers (0000)
0016C2F0 0010:
	_rasterizer_decals_initialize_for_new_map (0000)
0016C300 0010:
	_rasterizer_decals_dispose_from_old_map (0000)
0016C310 0010:
	_rasterizer_decals_flush (0000)
0016C320 0010:
	_rasterizer_decals_dispose (0000)
0016C330 0010:
	_rasterizer_decal_vertices_new (0000)
0016C340 0010:
	_rasterizer_decal_vertices_lock (0000)
0016C350 0010:
	_rasterizer_decal_vertices_unlock (0000)
0016C360 0010:
	_rasterizer_decal_vertices_delete (0000)
0016C370 0010:
	_rasterizer_decals_begin (0000)
0016C380 0010:
	_rasterizer_decals_draw (0000)
0016C390 0010:
	_rasterizer_decals_end (0000)
0016C3A0 0010:
	_rasterizer_detail_objects_begin (0000)
0016C3B0 0010:
	_rasterizer_detail_objects_rebuild_vertices (0000)
0016C3C0 0010:
	_rasterizer_detail_objects_draw (0000)
0016C3D0 0010:
	_rasterizer_detail_objects_end (0000)
0016C3E0 0010:
	_rasterizer_screen_effect (0000)
0016C3F0 0010:
	_rasterizer_screen_flash (0000)
0016C400 0010:
	_rasterizer_model_begin (0000)
0016C410 0010:
	_rasterizer_model_draw (0000)
0016C420 0010:
	_rasterizer_model_transparent_geometry_submit (0000)
0016C430 0010:
	_rasterizer_model_end (0000)
0016C440 0010:
	_rasterizer_models_end (0000)
0016C450 0010:
	_rasterizer_environment_lightmaps_begin (0000)
0016C460 0010:
	_rasterizer_environment_lightmap_begin (0000)
0016C470 0010:
	_rasterizer_environment_lightmap_draw (0000)
0016C480 0010:
	_rasterizer_environment_lightmap_end (0000)
0016C490 0010:
	_rasterizer_environment_lightmaps_end (0000)
0016C4A0 0010:
	_rasterizer_environment_diffuse_lights_begin (0000)
0016C4B0 0010:
	_rasterizer_environment_diffuse_light_begin (0000)
0016C4C0 0010:
	_rasterizer_environment_diffuse_light_draw (0000)
0016C4D0 0010:
	_rasterizer_environment_diffuse_light_end (0000)
0016C4E0 0010:
	_rasterizer_environment_diffuse_lights_end (0000)
0016C4F0 0010:
	_rasterizer_environment_shadows_begin (0000)
0016C500 0010:
	_rasterizer_environment_shadow_begin (0000)
0016C510 0010:
	_rasterizer_environment_shadow_model_begin (0000)
0016C520 0010:
	_rasterizer_environment_shadow_model_draw (0000)
0016C530 0010:
	_rasterizer_environment_shadow_model_end (0000)
0016C540 0010:
	_rasterizer_environment_shadow_draw (0000)
0016C550 0010:
	_rasterizer_environment_shadow_end (0000)
0016C560 0010:
	_rasterizer_environment_shadows_end (0000)
0016C570 0010:
	_rasterizer_environment_diffuse_textures_begin (0000)
0016C580 0010:
	_rasterizer_environment_diffuse_texture_draw (0000)
0016C590 0010:
	_rasterizer_environment_diffuse_textures_end (0000)
0016C5A0 0010:
	_rasterizer_environment_specular_lights_begin (0000)
0016C5B0 0010:
	_rasterizer_environment_specular_light_begin (0000)
0016C5C0 0010:
	_rasterizer_environment_specular_light_draw (0000)
0016C5D0 0010:
	_rasterizer_environment_specular_light_end (0000)
0016C5E0 0010:
	_rasterizer_environment_specular_lights_end (0000)
0016C5F0 0010:
	_rasterizer_environment_specular_lightmaps_begin (0000)
0016C600 0010:
	_rasterizer_environment_specular_lightmap_begin (0000)
0016C610 0010:
	_rasterizer_environment_specular_lightmap_draw (0000)
0016C620 0010:
	_rasterizer_environment_specular_lightmap_end (0000)
0016C630 0010:
	_rasterizer_environment_specular_lightmaps_end (0000)
0016C640 0010:
	_rasterizer_environment_reflection_lightmap_masks_begin (0000)
0016C650 0010:
	_rasterizer_environment_reflection_lightmap_mask_begin (0000)
0016C660 0010:
	_rasterizer_environment_reflection_lightmap_mask_draw (0000)
0016C670 0010:
	_rasterizer_environment_reflection_lightmap_mask_end (0000)
0016C680 0010:
	_rasterizer_environment_reflection_lightmap_masks_end (0000)
0016C690 0010:
	_rasterizer_environment_reflection_mirrors_begin (0000)
0016C6A0 0010:
	_rasterizer_environment_reflection_mirror_draw (0000)
0016C6B0 0010:
	_rasterizer_environment_reflection_mirrors_end (0000)
0016C6C0 0010:
	_rasterizer_environment_reflections_begin (0000)
0016C6D0 0010:
	_rasterizer_environment_reflection_draw (0000)
0016C6E0 0010:
	_rasterizer_environment_reflections_end (0000)
0016C6F0 0010:
	_rasterizer_environment_transparent_geometry_begin (0000)
0016C700 0010:
	_rasterizer_environment_transparent_geometry_submit (0000)
0016C710 0010:
	_rasterizer_environment_transparent_geometry_end (0000)
0016C720 0010:
	_rasterizer_environment_fog_begin (0000)
0016C730 0010:
	_rasterizer_environment_fog_draw (0000)
0016C740 0010:
	_rasterizer_environment_fog_end (0000)
0016C750 0010:
	_rasterizer_environment_fog_screen_wind_get_vector (0000)
0016C760 0010:
	_rasterizer_environment_fog_screen_begin (0000)
0016C770 0010:
	_rasterizer_environment_fog_screen_draw (0000)
0016C780 0010:
	_rasterizer_environment_fog_screen_end (0000)
0016C790 0010:
	_rasterizer_hud_begin (0000)
0016C7A0 0010:
	_rasterizer_hud_end (0000)
0016C7B0 0010:
	_rasterizer_dynamic_unlit_geometry_draw (0000)
0016C7C0 0010:
	_rasterizer_dynamic_lit_geometry_draw (0000)
0016C7D0 0010:
	_rasterizer_dynamic_screen_geometry_draw (0000)
0016C7E0 0010:
	_rasterizer_dynamic_screen_geometry_add_multitexture_params_to_base (0000)
0016C7F0 0010:
	_rasterizer_psuedo_dynamic_screen_quad_draw (0000)
0016C800 0010:
	_rasterizer_widget_submit (0000)
0016C810 0010:
	_rasterizer_widget_begin (0000)
0016C820 0010:
	_rasterizer_widget_set_texture (0000)
0016C830 0010:
	_rasterizer_widget_set_tint_factor (0000)
0016C840 0010:
	_rasterizer_widget_set_zbuffer_enable (0000)
0016C850 0010:
	_rasterizer_widget_draw_sprite2d (0000)
0016C860 0010:
	_rasterizer_widget_draw_sprite3d (0000)
0016C870 0010:
	_rasterizer_widget_end (0000)
0016C880 0010:
	_rasterizer_widget_submit_occlusion_test (0000)
0016C890 0010:
	_rasterizer_widget_get_occlusion_test_result (0000)
0016C8A0 0010:
	_rasterizer_hud_motion_sensor_blip_begin (0000)
0016C8B0 0010:
	_rasterizer_hud_motion_sensor_blip_draw (0000)
0016C8C0 0010:
	_rasterizer_hud_motion_sensor_blip_end (0000)
0016C8D0 00d0:
	_rasterizer_debug_immediate_point (0000)
0016C9A0 0050:
	_rasterizer_debug_immediate_vector (0000)
0016C9F0 0110:
	_rasterizer_models_begin (0000)
0016CB00 0640:
	_rasterizer_debug_model_vertices (0000)
0029D6DC 0010:
	_rasterizer_global_defaults (0000)
0029D6EC 0030:
	??_C@_0DA@KMFNEIAD@global_rasterizer_model_ambient_@ (0000)
0029D71C 0027:
	??_C@_0CH@FLEENNB@c?3?2halo?2SOURCE?2rasterizer?2raster@ (0000)
0029D744 0029:
	??_C@_0CJ@KNCEBLOJ@rasterizer?5model?5ambient?5reflect@ (0000)
0029D770 0004:
	__real@461c4000 (0000)
0029D774 0004:
	??_C@_03LDNPNKDL@?6V?$DN?$AA@ (0000)
0029D778 0005:
	??_C@_04PEOOHEKN@?$CFd?$CFc?$AA@ (0000)
0029D780 0003:
	??_C@_02BFBNNIBM@I?$DN?$AA@ (0000)
0029D784 0029:
	??_C@_0CJ@NGJFILME@node_weight0?$DO?$DN0?40f?5?$CG?$CG?5node_weigh@ (0000)
0029D7B0 0028:
	??_C@_0CI@MOEBMMIG@node_index1?$DMskinning?9?$DOnode_matri@ (0000)
0029D7D8 0028:
	??_C@_0CI@PCCBCPIO@node_index0?$DMskinning?9?$DOnode_matri@ (0000)
0029D800 0044:
	??_C@_0EE@KEGACHLN@part?9?$DOtriangle_buffer?4type?$DN?$DN_tri@ (0000)
0030D3D8 00f4:
	_rasterizer_globals (0000)
	_rasterizer_debug_options (0068)
004662EC 0008:
	_bss_004662ec (0000)
	_global_rasterizer_model_ambient_reflection_tint (0004)
*/

/* ---------- headers */

#include "cseries.h"
#include "physics/collisions.h"
#include "physics/collision_usage.h"
#include "real_math.h"
#include "rasterizer_widgets.h"
#include "rasterizer.h"
#include "rasterizer/rasterizer_console_vars.h"
#include "rasterizer/rasterizer_globals_internal.h"
#include "rasterizer_geometry.h"
#include "rasterizer_models.h"
#include <xtl.h>
#include "rasterizer/xbox/rasterizer_xbox.h"
#include "rasterizer/xbox/rasterizer_xbox_internal.h"
#include "rasterizer/xbox/rasterizer_xbox_models.h"
#include "rasterizer/xbox/rasterizer_xbox_dynavobgeom.h"
#include "render/render.h"
#include "render/render_debug.h"
#include "saved games/game_state.h"
#include "tag_files/tag_groups.h"
#ifdef HALO_DREAMCAST
/* port: the native rasterizer paths, tried before the Xbox's
(dreamcast/src/dc_xbox_native.c, an internal note) */
#include "dc_xbox_native.h"
#include "dc_pvr.h"
#include "dc_bench.h"
#ifdef HALO_DC_EFFECTS_CENSUS
#include "dc_effects_census.h" /* port: DIAGNOSTIC, the effects line by class */
#endif
/* port: the bench's objects line, a model's begin to its end when it is
drawn as part of the render preparation (not inside the sky's pass, which is
effects): the line it was claimed from, or -1 */
static int dc_model_bench_line = -1;
#endif

/* ---------- constants */

enum
{
#ifdef HALO_DREAMCAST
	/* port: the Dreamcast's debug model drawing keeps 256 vertices (2048
	took 128 KB); more are not drawn, as the count's bound already has it */
	MAXIMUM_RASTERIZER_DEBUG_MODEL_VERTICES = 256,
#else
	MAXIMUM_RASTERIZER_DEBUG_MODEL_VERTICES = 2048,
#endif
	MAXIMUM_RASTERIZER_DEBUG_MODEL_VERTEX_REFERENCES = 12,
};

/* ---------- macros */

#define rasterizer_model_obscurer_object_index bss_004662ec
#define rasterizer_debug_model_vertices_enabled rasterizer_debug_options.debug_model_vertices_enabled

/* ---------- structures */

struct rasterizer_model_vertex_compressed
{
	real_point3d position;
	unsigned long normal;
	unsigned long binormal;
	unsigned long tangent;
	point2d texture_coordinates;
	char node_indices[2];
	short node_weight;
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

struct rasterizer_debug_model_vertex
{
	real_point3d position;
	short triangle_vertex_indices[MAXIMUM_RASTERIZER_DEBUG_MODEL_VERTEX_REFERENCES];
	short model_vertex_indices[MAXIMUM_RASTERIZER_DEBUG_MODEL_VERTEX_REFERENCES];
	byte triangle_vertex_index_count;
	byte model_vertex_index_count;
	word pad;
};

/* ---------- prototypes */

long _rasterizer_dynamic_triangles_new(
	long triangle_count);
short *_rasterizer_dynamic_triangles_lock(
	long triangle_buffer_index);
void _rasterizer_dynamic_triangles_unlock(
	long triangle_buffer_index);
void _rasterizer_dynamic_triangles_delete(
	long triangle_buffer_index);
long _rasterizer_dynamic_vertices_new(
	short type,
	long vertex_count);
short _rasterizer_dynamic_vertices_get_type(
	long dynamic_vertex_buffer_index);
void *_rasterizer_dynamic_vertices_lock(
	long dynamic_vertex_buffer_index);
void _rasterizer_dynamic_vertices_unlock(
	long dynamic_vertex_buffer_index);
void _rasterizer_dynamic_vertices_delete(
	long dynamic_vertex_buffer_index);
void *_rasterizer_decal_vertices_lock(
	short cache_index,
	unsigned long cache_size);
long _rasterizer_decal_vertices_new(
	long size);
void _rasterizer_decal_vertices_delete(
	long decal_vertex_buffer_index);
void _rasterizer_decal_vertices_unlock(
	void);

void _rasterizer_decals_update_function_pointers(void);
void _rasterizer_decals_initialize(
	void);
void _rasterizer_decals_initialize_for_new_map(
	void);
void _rasterizer_decals_dispose_from_old_map(
	void);
void _rasterizer_decals_dispose(
	void);
void _rasterizer_decals_begin(
	short type);
void _rasterizer_decals_end(
	void);
void _rasterizer_decals_draw(
	short cluster_index);
void _rasterizer_decals_flush(
	void);
void _rasterizer_detail_objects_begin(
	void);
void _rasterizer_detail_objects_rebuild_vertices(
	struct detail_object_view_data const *detail_object_view_data);
void _rasterizer_detail_objects_draw(
	struct detail_object_view_data const *detail_object_view_data);
void _rasterizer_detail_objects_end(
	void);
void _rasterizer_screen_effect(
	struct rasterizer_cinematic_screen_effect_parameters *parameters);
void _rasterizer_hud_motion_sensor_blip_begin(
	void);
void _rasterizer_hud_motion_sensor_blip_draw(
	real_point2d const *position,
	real intensity,
	real size,
	real_rgb_color const *color,
	boolean large_blip);
void _rasterizer_hud_motion_sensor_blip_end(
	real_point2d const *center,
	real scale);
void _rasterizer_environment_lightmap_begin(
	struct bitmap_data const *lightmap_bitmap);
void _rasterizer_environment_lightmap_draw(
	struct shader const *shader,
	short bitmap_index,
	long dynamic_triangle_buffer_index,
	long first_triangle_index,
	long triangle_count,
	struct vertex_buffer const *vertex_buffer);
void _rasterizer_environment_lightmaps_begin(
	void);
void _rasterizer_environment_lightmap_end(
	void);
void _rasterizer_environment_lightmaps_end(
	void);
void _rasterizer_environment_diffuse_light_end(
	void);
void _rasterizer_environment_diffuse_lights_end(
	void);
void _rasterizer_environment_diffuse_lights_begin(
	void);
void _rasterizer_environment_diffuse_light_begin(
	long light_index);
void _rasterizer_environment_diffuse_light_draw(
	struct shader const *shader,
	short bitmap_index,
	long dynamic_triangle_buffer_index,
	long first_triangle_index,
	long triangle_count,
	struct vertex_buffer const *vertex_buffer);
void _rasterizer_environment_diffuse_textures_end(
	void);
void _rasterizer_environment_diffuse_textures_begin(
	void);
void _rasterizer_environment_diffuse_texture_draw(
	struct shader const *shader,
	short bitmap_index,
	long dynamic_triangle_buffer_index,
	long first_triangle_index,
	long triangle_count,
	struct vertex_buffer const *vertex_buffer);
void _rasterizer_environment_specular_light_end(
	void);
void _rasterizer_environment_specular_lights_end(
	void);
void _rasterizer_environment_specular_lights_begin(
	void);
void _rasterizer_environment_specular_light_begin(
	long light_index);
void _rasterizer_environment_specular_light_draw(
	struct shader const *shader,
	short bitmap_index,
	long dynamic_triangle_buffer_index,
	long first_triangle_index,
	long triangle_count,
	struct vertex_buffer const *vertex_buffer);
void _rasterizer_environment_specular_lightmap_end(
	void);
void _rasterizer_environment_specular_lightmaps_end(
	void);
void _rasterizer_environment_specular_lightmaps_begin(
	void);
void _rasterizer_environment_specular_lightmap_begin(
	struct bitmap_data const *lightmap_bitmap);
void _rasterizer_environment_specular_lightmap_draw(
	struct shader const *shader,
	short bitmap_index,
	long dynamic_triangle_buffer_index,
	long first_triangle_index,
	long triangle_count,
	struct vertex_buffer const *vertex_buffer);
void _rasterizer_environment_reflection_lightmap_mask_end(
	void);
void _rasterizer_environment_reflection_lightmap_mask_begin(
	struct bitmap_data const *lightmap_bitmap);
void _rasterizer_environment_reflection_lightmap_mask_draw(
	struct shader const *shader,
	short bitmap_index,
	long dynamic_triangle_buffer_index,
	long first_triangle_index,
	long triangle_count,
	struct vertex_buffer const *vertex_buffer);
void _rasterizer_environment_reflection_lightmap_masks_end(
	void);
void _rasterizer_environment_reflection_lightmap_masks_begin(
	void);
void _rasterizer_environment_transparent_geometry_begin(
	void);
void _rasterizer_environment_transparent_geometry_submit(
	struct shader const *shader,
	short shader_permutation_index,
	struct bitmap_data const *lightmap,
	long dynamic_triangle_buffer_index,
	long first_triangle_index,
	long triangle_count,
	struct vertex_buffer const *vertex_buffers,
	real_point3d const *centroid,
	real_plane3d const *plane,
	real_vector3d const *offset,
	void const *lighting,
	unsigned long geometry_flags);
void _rasterizer_environment_transparent_geometry_end(
	void);
void _rasterizer_environment_fog_begin(
	void);
void _rasterizer_environment_fog_end(
	void);
void _rasterizer_environment_fog_draw(
	struct shader const *shader,
	short bitmap_index,
	long dynamic_triangle_buffer_index,
	long first_triangle_index,
	long triangle_count,
	struct vertex_buffer const *vertex_buffer);
void _rasterizer_environment_fog_screen_wind_get_vector(
	short wind_index,
	real animation_time,
	real_vector3d *wind_vector);
void _rasterizer_environment_fog_screen_begin(
	boolean render_fog);
void _rasterizer_screen_flash(
	void);
/* ---------- globals */

const struct rasterizer_global_defaults rasterizer_global_defaults =
{
	0.0625f,
	1024.f,
	0.01171875f,
	1024.f
};
struct rasterizer_globals_definition rasterizer_globals =
{
	FALSE,
	0,
	0,
	{ 0 },
	0,
	0,
	{ 0 },
	{ 0 },
	{ 0 },
	768,
	0,
	FALSE,
	TRUE,
	FALSE,
	0,
	0,
	{ 0 },
	0.0625f,
	1024.f,
	0.01171875f,
	1024.f,
	NULL,
	NULL,
	NULL
};
struct rasterizer_debug_options rasterizer_debug_options =
{
	FALSE, /* fps_accumulation */
	0, /* pad01 */
	0, /* statistics_mode */
	0, /* drawing_mode */
	FALSE, /* wireframe_enabled */
	FALSE, /* debug_model_vertices_enabled */
	NONE, /* debug_model_lod */
	FALSE, /* debug_transparent_geometry_enabled */
	FALSE, /* debug_meter_shader_enabled */
	TRUE, /* draw_models */
	TRUE, /* draw_model_transparent_geometry */
	TRUE, /* draw_first_person_weapon_first */
	TRUE, /* stencil_mask_enabled */
	2, /* draw_environment */
	TRUE, /* draw_environment_lightmaps */
	TRUE, /* draw_environment_shadows */
	/* port: a Dreamcast rendering decision: no dynamic lights drawn on the
	structure (a muzzle flash's, a plasma bolt's, an explosion's), diffuse
	or specular. Each is a pass of the device over the lit material, every
	vertex of the material shaded through the light: firing from a Warthog
	over Blood Gulch's ground, one draw of 230 to 280 ms in Flycast. The
	models keep their lights. The script globals turn them on (the log, the project log,
	"Rendering on the Dreamcast") */
#ifdef HALO_DREAMCAST
	FALSE, /* draw_environment_diffuse_lights */
#else
	TRUE, /* draw_environment_diffuse_lights */
#endif
	TRUE, /* draw_environment_textures */
	TRUE, /* draw_environment_decals */
#ifdef HALO_DREAMCAST
	FALSE, /* draw_environment_specular_lights */
#else
	TRUE, /* draw_environment_specular_lights */
#endif
	TRUE, /* draw_environment_specular_lightmaps */
	TRUE, /* draw_environment_reflection_lightmap_masks */
	TRUE, /* draw_environment_reflection_mirrors */
	TRUE, /* draw_environment_reflections */
	TRUE, /* draw_environment_transparent_geometry */
	TRUE, /* draw_environment_fog */
	TRUE, /* draw_environment_fog_screen */
	TRUE, /* draw_water */
	TRUE, /* draw_lens_flares */
	TRUE, /* draw_dynamic_unlit_geometry */
	TRUE, /* draw_dynamic_lit_geometry */
	TRUE, /* draw_dynamic_screen_geometry */
	TRUE, /* draw_hud_motion_sensor */
	TRUE, /* draw_detail_objects */
	TRUE, /* draw_debug_geometry */
	FALSE, /* debug_geometry_multipass */
	TRUE, /* fog_atmospheric_enabled */
	TRUE, /* fog_planar_enabled */
	TRUE, /* bump_mapping_enabled */
	{ 0 }, /* pad2A[2] */
	1.0f, /* lightmap_ambient */
	0, /* _lightmap_mode */
	0, /* pad3 */
	TRUE, /* lightmap_incident_radiosity_enabled */
	TRUE, /* lightmap_filtering_enabled */
	{ 0 }, /* pad36[2] */
	0.0f, /* model_lighting_ambient */
	TRUE, /* environment_alpha_testing_enabled */
	TRUE, /* environment_specular_mask_enabled */
	TRUE, /* shadow_convolution_enabled */
	FALSE, /* shadow_debug_enabled */
	FALSE, /* water_mipmapping_enabled */
	TRUE, /* active_camouflage_enabled */
	TRUE, /* active_camouflage_multipass_enabled */
	TRUE, /* plasma_energy_enabled */
	TRUE, /* lens_flare_occlusion_enabled */
	FALSE, /* lens_flare_occlusion_debug */
	TRUE, /* lens_flare_sun_glow_enabled */
	TRUE, /* screen_flash_enabled */
	TRUE, /* screen_effects_enabled */
	FALSE, /* DXTC_noise_enabled */
	FALSE, /* soft_filter_enabled */
	FALSE, /* secondary_render_target_debug_enabled */
	FALSE, /* profile_log_enabled */
	{ 0 }, /* pad4D[3] */
	0.4f, /* detail_object_screen_facing_offset_multiplier */
	8, /* zbias */
	1.0f / 256.0f, /* zoffset */
	FALSE, /* force_all_player_views_to_default_player */
	FALSE, /* safe_frame_bounds_adjust_enabled */
	0, /* freeze_flying_camera */
	TRUE, /* zsprite_enabled */
	TRUE, /* filthy_decal_fog_hack_enabled */
	TRUE, /* smart_states_enabled */
	FALSE, /* splitscreen_VB_optimization_enabled */
	FALSE, /* profile_print_locks */
	{ 0 }, /* pad65[3] */
	0.0f, /* profile_objectlock_time */
	1.0f, /* pad3_scale */
	{ 0 }, /* f[6] */
	FALSE, /* transparent_pixel_counter_active */
	FALSE, /* transparent_pixel_counter */
	{ 0 }, /* pad8A[2] */
};
/* No PDB name survives for this target-owned BSS symbol. */
#ifndef HALO_ARM64_GUEST /* Mach-O section names differ; the default is .bss anyway */
#pragma bss_seg(".bss")
#endif
static long bss_004662ec;
real_argb_color *global_rasterizer_model_ambient_reflection_tint;
#ifndef HALO_ARM64_GUEST
#pragma bss_seg()
#endif

/* ---------- public code */

boolean rasterizer_initialize(
	void)
{
	global_rasterizer_model_ambient_reflection_tint = game_state_malloc(
		"rasterizer model ambient reflection tint",
		NULL,
		sizeof(*global_rasterizer_model_ambient_reflection_tint));
	match_assert(
		"c:\\halo\\SOURCE\\rasterizer\\rasterizer.c",
		289,
		global_rasterizer_model_ambient_reflection_tint);
#ifdef HALO_DREAMCAST
	/* port: the objects' shadows off on the Dreamcast: each is the model
	drawn again into a texture of the game's own, a render target the PVR
	path doesn't keep (dc_xbox_pvr.c drops the draws), then laid on the
	ground from it: the models skinned and lit a second time for nothing
	seen. 15 players more: 70.9 ms a frame to 67.8 in Flycast. Blob or
	modifier-volume shadows come in phase 5 (the project plan section 3; the log,
	the project log, "Rendering on the Dreamcast"); the script global render_shadows turns them on */
	{
		extern boolean render_shadows; /* render_objects.c */

		render_shadows = FALSE;
	}
#endif
	return _rasterizer_initialize();
}

void rasterizer_reset_state(
	void)
{
	_rasterizer_reset_state();
	return;
}

void rasterizer_frame_begin(
	struct rasterizer_frame_begin_parameters const *parameters)
{
	if (rasterizer_debug_options.draw_environment <= 1)
	{
		rasterizer_debug_options.draw_environment_fog = rasterizer_debug_options.draw_environment;
		rasterizer_debug_options.draw_environment_transparent_geometry = rasterizer_debug_options.draw_environment;
		rasterizer_debug_options.draw_environment_reflections = rasterizer_debug_options.draw_environment;
		rasterizer_debug_options.draw_environment_reflection_mirrors = rasterizer_debug_options.draw_environment;
		rasterizer_debug_options.draw_environment_reflection_lightmap_masks = rasterizer_debug_options.draw_environment;
		rasterizer_debug_options.draw_environment_specular_lightmaps = rasterizer_debug_options.draw_environment;
		rasterizer_debug_options.draw_environment_specular_lights = rasterizer_debug_options.draw_environment;
		rasterizer_debug_options.draw_environment_decals = rasterizer_debug_options.draw_environment;
		rasterizer_debug_options.draw_environment_textures = rasterizer_debug_options.draw_environment;
		rasterizer_debug_options.draw_environment_shadows = rasterizer_debug_options.draw_environment;
		rasterizer_debug_options.draw_environment_diffuse_lights = rasterizer_debug_options.draw_environment;
		rasterizer_debug_options.draw_environment_lightmaps = rasterizer_debug_options.draw_environment;
		rasterizer_debug_options.draw_environment_fog_screen = rasterizer_debug_options.draw_environment;
		rasterizer_debug_options.draw_environment = 2;
	}

	if (rasterizer_globals.near_clip_distance == 0.f)
		rasterizer_globals.near_clip_distance = rasterizer_global_defaults.near_clip_distance;
	if (rasterizer_globals.far_clip_distance == 0.f)
		rasterizer_globals.far_clip_distance = rasterizer_global_defaults.far_clip_distance;
	if (rasterizer_globals.first_person_weapon_near_clip_distance == 0.f)
		rasterizer_globals.first_person_weapon_near_clip_distance = rasterizer_global_defaults.first_person_weapon_near_clip_distance;
	if (rasterizer_globals.first_person_weapon_far_clip_distance == 0.f)
		rasterizer_globals.first_person_weapon_far_clip_distance = rasterizer_global_defaults.first_person_weapon_far_clip_distance;

	_rasterizer_frame_begin(parameters);
	return;
}

void rasterizer_present(
	struct bitmap_data *screenshot_bitmap,
	point2d const *screenshot_index)
{
	_rasterizer_present(screenshot_bitmap, screenshot_index);
	return;
}

void rasterizer_window_get_fog(
	struct render_fog *fog)
{
	_rasterizer_window_get_fog(fog);
	return;
}

void rasterizer_window_set_fog(
	struct render_fog const *fog)
{
	_rasterizer_window_set_fog(fog);
	return;
}

void rasterizer_set_vblank_callback(
	void (*callback)(unsigned long))
{
	_rasterizer_set_vblank_callback(callback);
	return;
}

long rasterizer_dynamic_triangles_new(
	long triangle_count)
{
	return _rasterizer_dynamic_triangles_new(triangle_count);
}

short *rasterizer_dynamic_triangles_lock(
	long triangle_buffer_index)
{
	return _rasterizer_dynamic_triangles_lock(triangle_buffer_index);
}

void rasterizer_dynamic_triangles_unlock(
	long triangle_buffer_index)
{
	_rasterizer_dynamic_triangles_unlock(triangle_buffer_index);
	return;
}

void rasterizer_dynamic_triangles_delete(
	long triangle_buffer_index)
{
	_rasterizer_dynamic_triangles_delete(triangle_buffer_index);
	return;
}

long rasterizer_dynamic_vertices_new(
	short type,
	long vertex_count)
{
	return _rasterizer_dynamic_vertices_new(type, vertex_count);
}

short rasterizer_dynamic_vertices_get_type(
	long dynamic_vertex_buffer_index)
{
	return _rasterizer_dynamic_vertices_get_type(dynamic_vertex_buffer_index);
}

void *rasterizer_dynamic_vertices_lock(
	long dynamic_vertex_buffer_index)
{
	return _rasterizer_dynamic_vertices_lock(dynamic_vertex_buffer_index);
}

void rasterizer_dynamic_vertices_unlock(
	long dynamic_vertex_buffer_index)
{
	_rasterizer_dynamic_vertices_unlock(dynamic_vertex_buffer_index);
	return;
}

void rasterizer_dynamic_vertices_delete(
	long dynamic_vertex_buffer_index)
{
	_rasterizer_dynamic_vertices_delete(dynamic_vertex_buffer_index);
	return;
}

#ifdef HALO_DC_PROBE_HITCH
/* port: PROBE (phase WH): rasterizer_decal_vertices_new's time, inclusive (dc_bench.c's hitch, slot 11) */
unsigned long long halo_dc_probe_part_begin(int slot);
void halo_dc_probe_part_end(int slot, unsigned long long start);
static long rasterizer_decal_vertices_new_untimed(long size);
long rasterizer_decal_vertices_new(long size)
{
	unsigned long long probe_t = halo_dc_probe_part_begin(11);
	long probe_r = rasterizer_decal_vertices_new_untimed(size);

	halo_dc_probe_part_end(11, probe_t);
	return probe_r;
}
#define rasterizer_decal_vertices_new rasterizer_decal_vertices_new_untimed
#endif
long rasterizer_decal_vertices_new(
	long size)
{
	return _rasterizer_decal_vertices_new(size);
}
#ifdef HALO_DC_PROBE_HITCH
#undef rasterizer_decal_vertices_new
#endif

void rasterizer_decal_vertices_delete(
	long decal_vertex_buffer_index)
{
	_rasterizer_decal_vertices_delete(decal_vertex_buffer_index);
	return;
}

void rasterizer_debug_immediate_line(
	real_point3d const *p0,
	real_point3d const *p1,
	real_rgb_color const *color0,
	real_rgb_color const *color1)
{
	_rasterizer_debug_immediate_line(p0, p1, color0, color1);
	return;
}

void rasterizer_debug_immediate_triangle(
	real_point3d const *p0,
	real_point3d const *p1,
	real_point3d const *p2,
	real_rgb_color const *color0,
	real_rgb_color const *color1,
	real_rgb_color const *color2)
{
	_rasterizer_debug_immediate_triangle(p0, p1, p2, color0, color1, color2);
	return;
}

void rasterizer_debug_immediate_line_screenspace(
	point2d const *p0,
	point2d const *p1,
	real_rgb_color const *color0,
	real_rgb_color const *color1)
{
	_rasterizer_debug_immediate_line_screenspace(p0, p1, color0, color1);
	return;
}

void rasterizer_debug_immediate_linestrip_screenspace(
	point2d const *points,
	short point_count,
	real_rgb_color const *color)
{
	_rasterizer_debug_immediate_linestrip_screenspace(points, point_count, color);
	return;
}

#ifdef HALO_DC_PROBE_HITCH
/* port: PROBE (phase WH): rasterizer_decal_vertices_lock's time, inclusive (dc_bench.c's hitch, slot 14) */
unsigned long long halo_dc_probe_part_begin(int slot);
void halo_dc_probe_part_end(int slot, unsigned long long start);
static void *rasterizer_decal_vertices_lock_untimed(short cache_index, unsigned long cache_size);
void *rasterizer_decal_vertices_lock(short cache_index, unsigned long cache_size)
{
	unsigned long long probe_t = halo_dc_probe_part_begin(14);
	void *probe_r = rasterizer_decal_vertices_lock_untimed(cache_index, cache_size);

	halo_dc_probe_part_end(14, probe_t);
	return probe_r;
}
#define rasterizer_decal_vertices_lock rasterizer_decal_vertices_lock_untimed
#endif
void *rasterizer_decal_vertices_lock(
	short cache_index,
	unsigned long cache_size)
{
	return _rasterizer_decal_vertices_lock(cache_index, cache_size);
}
#ifdef HALO_DC_PROBE_HITCH
#undef rasterizer_decal_vertices_lock
#endif

#ifdef HALO_DC_PROBE_HITCH
/* port: PROBE (phase WH): rasterizer_decal_vertices_unlock's time, inclusive (dc_bench.c's hitch, slot 15) */
unsigned long long halo_dc_probe_part_begin(int slot);
void halo_dc_probe_part_end(int slot, unsigned long long start);
static void rasterizer_decal_vertices_unlock_untimed(void);
void rasterizer_decal_vertices_unlock(void)
{
	unsigned long long probe_t = halo_dc_probe_part_begin(15);

	rasterizer_decal_vertices_unlock_untimed();
	halo_dc_probe_part_end(15, probe_t);
}
#define rasterizer_decal_vertices_unlock rasterizer_decal_vertices_unlock_untimed
#endif
void rasterizer_decal_vertices_unlock(
	void)
{
	_rasterizer_decal_vertices_unlock();
	return;
}
#ifdef HALO_DC_PROBE_HITCH
#undef rasterizer_decal_vertices_unlock
#endif

void rasterizer_widget_end(
	void)
{
	_rasterizer_widget_end();
	return;
}

void rasterizer_decals_initialize(
	void)
{
	_rasterizer_decals_initialize();
	return;
}

void rasterizer_decals_update_function_pointers(void)
{
	_rasterizer_decals_update_function_pointers();
}

void rasterizer_decals_initialize_for_new_map(
	void)
{
	_rasterizer_decals_initialize_for_new_map();
	return;
}

void rasterizer_decals_dispose_from_old_map(
	void)
{
	_rasterizer_decals_dispose_from_old_map();
	return;
}

void rasterizer_decals_dispose(
	void)
{
	_rasterizer_decals_dispose();
	return;
}

void rasterizer_decals_begin(
	short type)
{
	_rasterizer_decals_begin(type);
	return;
}

void rasterizer_decals_end(
	void)
{
	_rasterizer_decals_end();
	return;
}

void rasterizer_decals_draw(
	short cluster_index)
{
	_rasterizer_decals_draw(cluster_index);
	return;
}

void rasterizer_decals_flush(
	void)
{
	_rasterizer_decals_flush();
	return;
}

void rasterizer_detail_objects_begin(
	void)
{
	_rasterizer_detail_objects_begin();
	return;
}

void rasterizer_detail_objects_rebuild_vertices(
	struct detail_object_view_data *view_data)
{
	_rasterizer_detail_objects_rebuild_vertices(view_data);
	return;
}

void rasterizer_detail_objects_draw(
	struct detail_object_view_data *view_data)
{
	_rasterizer_detail_objects_draw(view_data);
	return;
}

void rasterizer_detail_objects_end(
	void)
{
	_rasterizer_detail_objects_end();
	return;
}

void rasterizer_screen_effect(
	struct rasterizer_cinematic_screen_effect_parameters *parameters)
{
	_rasterizer_screen_effect(parameters);
	return;
}

void rasterizer_debug_immediate_begin(
	void)
{
	_rasterizer_debug_immediate_begin();
	return;
}

void rasterizer_debug_immediate_end(
	void)
{
	_rasterizer_debug_immediate_end();
	return;
}

void rasterizer_debug_immediate_begin_screenspace(
	void)
{
	_rasterizer_debug_immediate_begin_screenspace();
	return;
}

void rasterizer_debug_immediate_end_screenspace(
	void)
{
	_rasterizer_debug_immediate_end_screenspace();
	return;
}

void rasterizer_hud_begin(
	void)
{
	_rasterizer_hud_begin();
	return;
}

void rasterizer_hud_end(
	void)
{
	_rasterizer_hud_end();
	return;
}

void rasterizer_hud_motion_sensor_blip_begin(
	void)
{
	_rasterizer_hud_motion_sensor_blip_begin();
	return;
}

void rasterizer_hud_motion_sensor_blip_draw(
	real_point2d const *position,
	real intensity,
	real size,
	real_rgb_color const *color,
	boolean large_blip)
{
	_rasterizer_hud_motion_sensor_blip_draw(position, intensity, size, color, large_blip);
	return;
}

void rasterizer_hud_motion_sensor_blip_end(
	real_point2d const *center,
	real scale)
{
	_rasterizer_hud_motion_sensor_blip_end(center, scale);
	return;
}

#if defined(HALO_DC_MIP_DROP) || defined(HALO_DC_MIP_DROP_AB) || defined(HALO_DC_FP_MIP_BIAS)
/* port: (phase N82, build.py --mip-drop-3-4) a first-person model's draws, its begin to its end: the textures they
bind keep their largest mip level (dreamcast/src/dc_xbox_pvr.c). The bit is
rasterizer_transparent_geometry.c's _rasterizer_geometry_first_person_bit */
#include "rasterizer/rasterizer_model_types.h" /* (the begin's parameters) */
extern int dc_xbox_pvr_first_person;
#define DC_MIP_DROP_FIRST_PERSON_BIT 7
#endif

void rasterizer_model_begin(
	struct rasterizer_model_begin_parameters const *parameters,
	boolean is_dynamic)
{
#ifdef HALO_DREAMCAST
	/* port: (the bench's objects line, to rasterizer_model_end) */
	dc_model_bench_line = dc_bench_line_claim(DC_BENCH_LINE_PREP, DC_BENCH_LINE_OBJECTS);
#if defined(HALO_DC_MIP_DROP) || defined(HALO_DC_MIP_DROP_AB) || defined(HALO_DC_FP_MIP_BIAS)
	dc_xbox_pvr_first_person = TEST_FLAG(parameters->geometry_flags, DC_MIP_DROP_FIRST_PERSON_BIT) != 0;
#endif
	/* port: the native path takes the model when it can; its parts that it
	cannot take make the Xbox's state then (dc_native_model_draw) */
	if (dc_native_models_enabled && dc_native_model_begin(parameters, is_dynamic))
		return;
#endif
	_rasterizer_model_begin(parameters, is_dynamic);
	return;
}

void rasterizer_model_draw(
	struct shader *shader,
	short shader_permutation_index,
	struct triangle_buffer const *triangle_buffer,
	long dynamic_triangle_buffer_index,
	long triangle_count,
	struct vertex_buffer const *vertex_buffer,
	long dynamic_vertex_buffer_index)
{
#ifdef HALO_DREAMCAST
	/* port: the native path first; FALSE is a part for the Xbox's */
	if (dc_native_model_draw(
		shader,
		shader_permutation_index,
		triangle_buffer,
		dynamic_triangle_buffer_index,
		triangle_count,
		vertex_buffer,
		dynamic_vertex_buffer_index))
	{
		return;
	}
#endif
	_rasterizer_model_draw(
		shader,
		shader_permutation_index,
		triangle_buffer,
		dynamic_triangle_buffer_index,
		triangle_count,
		vertex_buffer,
		dynamic_vertex_buffer_index);
	return;
}

void rasterizer_model_transparent_geometry_submit(
	struct shader *shader,
	short shader_permutation_index,
	struct triangle_buffer const *triangle_buffer,
	long dynamic_triangle_buffer_index,
	long triangle_count,
	struct vertex_buffer const *vertex_buffer,
	long dynamic_vertex_buffer_index,
	real_point3d const *centroid,
	struct render_sort_filth *sort_filth)
{
#ifdef HALO_DREAMCAST
	/* port: the Xbox's model state, if the native path took the model */
	dc_native_model_xbox_begin();
#endif
	_rasterizer_model_transparent_geometry_submit(
		shader,
		shader_permutation_index,
		triangle_buffer,
		dynamic_triangle_buffer_index,
		triangle_count,
		vertex_buffer,
		dynamic_vertex_buffer_index,
		centroid,
		sort_filth);
	return;
}

void rasterizer_model_end(
	void)
{
#ifdef HALO_DREAMCAST
	/* port: (the bench's objects line, from rasterizer_model_begin) */
	int bench_line = dc_model_bench_line;

	dc_model_bench_line = -1;
#if defined(HALO_DC_MIP_DROP) || defined(HALO_DC_MIP_DROP_AB) || defined(HALO_DC_FP_MIP_BIAS)
	dc_xbox_pvr_first_person = 0;
#endif
	/* port: a model the native path drew wholly has nothing of the Xbox's
	to end */
	if (dc_native_model_end())
	{
		dc_bench_line_leave(bench_line);
		return;
	}
#endif
	_rasterizer_model_end();
#ifdef HALO_DREAMCAST
	dc_bench_line_leave(bench_line);
#endif
	return;
}

void rasterizer_models_end(
	void)
{
	_rasterizer_models_end();
	/* port: the sky's draws are over (rasterizer_models_begin) */
	dc_pvr_sky(FALSE);
	return;
}

void rasterizer_environment_lightmaps_begin(
	void)
{
#ifdef HALO_DREAMCAST
	/* port: the native structure path's pass begins */
	dc_native_environment_lightmaps_begin();
#endif
	_rasterizer_environment_lightmaps_begin();
	return;
}

void rasterizer_environment_lightmap_begin(
	struct bitmap_data const *lightmap_bitmap)
{
#ifdef HALO_DREAMCAST
	/* port: the native structure path draws with the lightmap too */
	dc_native_environment_lightmap_begin(lightmap_bitmap);
#endif
	_rasterizer_environment_lightmap_begin(lightmap_bitmap);
	return;
}

void rasterizer_environment_lightmap_draw(
	struct shader const *shader,
	short bitmap_index,
	long dynamic_triangle_buffer_index,
	long first_triangle_index,
	long triangle_count,
	struct vertex_buffer const *vertex_buffer)
{
#ifdef HALO_DREAMCAST
	/* port: the native path first (its strips, culled by surface); FALSE is
	a material for the Xbox's */
	if (dc_native_environment_lightmap_draw(shader, bitmap_index, dynamic_triangle_buffer_index, first_triangle_index,
		triangle_count, vertex_buffer))
	{
		return;
	}
#endif
	_rasterizer_environment_lightmap_draw(shader, bitmap_index, dynamic_triangle_buffer_index, first_triangle_index, triangle_count, vertex_buffer);
	return;
}

void rasterizer_environment_lightmap_end(
	void)
{
	_rasterizer_environment_lightmap_end();
	return;
}

void rasterizer_environment_lightmaps_end(
	void)
{
#ifdef HALO_DREAMCAST
	/* port: the native structure path's pass ends (its batch drawn) */
	dc_native_environment_lightmaps_end();
#endif
	_rasterizer_environment_lightmaps_end();
	return;
}

void rasterizer_environment_diffuse_light_end(
	void)
{
	_rasterizer_environment_diffuse_light_end();
	return;
}

void rasterizer_environment_diffuse_lights_end(
	void)
{
	_rasterizer_environment_diffuse_lights_end();
	return;
}

void rasterizer_environment_diffuse_lights_begin(
	void)
{
	_rasterizer_environment_diffuse_lights_begin();
	return;
}

void rasterizer_environment_diffuse_light_begin(
	long light_index)
{
	_rasterizer_environment_diffuse_light_begin(light_index);
	return;
}

void rasterizer_environment_diffuse_light_draw(
	struct shader const *shader,
	short bitmap_index,
	long dynamic_triangle_buffer_index,
	long first_triangle_index,
	long triangle_count,
	struct vertex_buffer const *vertex_buffer)
{
	/* port: its switch honoured here too (only the light's begin read it, so
	switched off its triangles were drawn with the last state) */
	if (!rasterizer_debug_options.draw_environment_diffuse_lights)
		return;
	_rasterizer_environment_diffuse_light_draw(shader, bitmap_index, dynamic_triangle_buffer_index, first_triangle_index, triangle_count, vertex_buffer);
	return;
}

void rasterizer_environment_shadows_begin(
	void)
{
	_rasterizer_environment_shadows_begin();
	return;
}

boolean rasterizer_environment_shadow_begin(
	long object_index,
	real_matrix4x3 const *shadow_matrix,
	real_rgb_color const *shadow_color,
	real object_bounding_radius,
	real *shadow_volume_bounding_radius)
{
	return _rasterizer_environment_shadow_begin(
		object_index,
		shadow_matrix,
		shadow_color,
		object_bounding_radius,
		shadow_volume_bounding_radius);
}

void rasterizer_environment_shadow_model_begin(
	struct rasterizer_model_begin_parameters const *parameters)
{
	_rasterizer_environment_shadow_model_begin(parameters);
	return;
}

void rasterizer_environment_shadow_model_draw(
	struct shader const *shader,
	short bitmap_index,
	struct triangle_buffer const *triangle_buffer,
	struct vertex_buffer const *vertex_buffer)
{
	_rasterizer_environment_shadow_model_draw(
		shader,
		bitmap_index,
		triangle_buffer,
		vertex_buffer);
	return;
}

void rasterizer_environment_shadow_model_end(
	void)
{
	_rasterizer_environment_shadow_model_end();
	return;
}

void rasterizer_environment_shadow_end(
	void)
{
	_rasterizer_environment_shadow_end();
	return;
}

void rasterizer_environment_shadow_draw(
	struct shader const *shader,
	short bitmap_index,
	long dynamic_triangle_buffer_index,
	long first_triangle_index,
	long triangle_count,
	struct vertex_buffer const *vertex_buffer)
{
	_rasterizer_environment_shadow_draw(shader, bitmap_index, dynamic_triangle_buffer_index, first_triangle_index, triangle_count, vertex_buffer);
	return;
}

void rasterizer_environment_shadows_end(
	void)
{
	_rasterizer_environment_shadows_end();
	return;
}

void rasterizer_environment_diffuse_textures_end(
	void)
{
	_rasterizer_environment_diffuse_textures_end();
	return;
}

void rasterizer_environment_diffuse_textures_begin(
	void)
{
	_rasterizer_environment_diffuse_textures_begin();
	return;
}

void rasterizer_environment_diffuse_texture_draw(
	struct shader const *shader,
	short bitmap_index,
	long dynamic_triangle_buffer_index,
	long first_triangle_index,
	long triangle_count,
	struct vertex_buffer const *vertex_buffer)
{
#ifdef HALO_DREAMCAST
	/* port: a material the native path drew has its diffuse pass drawn */
	if (dc_native_environment_diffuse_texture_draw(vertex_buffer))
	{
		return;
	}
#endif
	_rasterizer_environment_diffuse_texture_draw(shader, bitmap_index, dynamic_triangle_buffer_index, first_triangle_index, triangle_count, vertex_buffer);
	return;
}

void rasterizer_environment_specular_light_end(
	void)
{
	_rasterizer_environment_specular_light_end();
	return;
}

void rasterizer_environment_specular_lights_end(
	void)
{
	_rasterizer_environment_specular_lights_end();
	return;
}

void rasterizer_environment_specular_lights_begin(
	void)
{
	_rasterizer_environment_specular_lights_begin();
	return;
}

void rasterizer_environment_specular_light_begin(
	long light_index)
{
	_rasterizer_environment_specular_light_begin(light_index);
	return;
}

void rasterizer_environment_specular_light_draw(
	struct shader const *shader,
	short bitmap_index,
	long dynamic_triangle_buffer_index,
	long first_triangle_index,
	long triangle_count,
	struct vertex_buffer const *vertex_buffer)
{
	/* port: (as the diffuse lights': its switch honoured) */
	if (!rasterizer_debug_options.draw_environment_specular_lights)
		return;
	_rasterizer_environment_specular_light_draw(shader, bitmap_index, dynamic_triangle_buffer_index, first_triangle_index, triangle_count, vertex_buffer);
	return;
}

void rasterizer_environment_specular_lightmap_end(
	void)
{
	_rasterizer_environment_specular_lightmap_end();
	return;
}

void rasterizer_environment_specular_lightmaps_end(
	void)
{
	_rasterizer_environment_specular_lightmaps_end();
	return;
}

void rasterizer_environment_specular_lightmaps_begin(
	void)
{
	_rasterizer_environment_specular_lightmaps_begin();
	return;
}

void rasterizer_environment_specular_lightmap_begin(
	struct bitmap_data const *lightmap_bitmap)
{
	_rasterizer_environment_specular_lightmap_begin(lightmap_bitmap);
	return;
}

void rasterizer_environment_specular_lightmap_draw(
	struct shader const *shader,
	short bitmap_index,
	long dynamic_triangle_buffer_index,
	long first_triangle_index,
	long triangle_count,
	struct vertex_buffer const *vertex_buffer)
{
	_rasterizer_environment_specular_lightmap_draw(shader, bitmap_index, dynamic_triangle_buffer_index, first_triangle_index, triangle_count, vertex_buffer);
	return;
}

void rasterizer_environment_reflection_lightmap_mask_end(
	void)
{
	_rasterizer_environment_reflection_lightmap_mask_end();
	return;
}

void rasterizer_environment_reflection_lightmap_masks_end(
	void)
{
	_rasterizer_environment_reflection_lightmap_masks_end();
	return;
}

void rasterizer_environment_reflection_lightmap_masks_begin(
	void)
{
	_rasterizer_environment_reflection_lightmap_masks_begin();
	return;
}

void rasterizer_environment_reflection_mirrors_begin(
	void)
{
	_rasterizer_environment_reflection_mirrors_begin();
	return;
}

void rasterizer_environment_reflection_mirror_draw(
	struct shader const *shader,
	short bitmap_index,
	long dynamic_triangle_buffer_index,
	long first_triangle_index,
	long triangle_count,
	struct vertex_buffer const *vertex_buffer)
{
	_rasterizer_environment_reflection_mirror_draw(shader, bitmap_index, dynamic_triangle_buffer_index, first_triangle_index, triangle_count, vertex_buffer);
	return;
}

void rasterizer_environment_reflection_mirrors_end(
	void)
{
	_rasterizer_environment_reflection_mirrors_end();
	return;
}

void rasterizer_environment_reflections_begin(
	void)
{
	_rasterizer_environment_reflections_begin();
	return;
}

void rasterizer_environment_reflection_draw(
	struct shader const *shader,
	short bitmap_index,
	long dynamic_triangle_buffer_index,
	long first_triangle_index,
	long triangle_count,
	struct vertex_buffer const *vertex_buffer)
{
#ifdef HALO_DREAMCAST
	/* port: a material the native path drew has its reflection drawn there,
	its mask folded in */
	if (dc_native_environment_reflection_draw(shader, bitmap_index, triangle_count, vertex_buffer))
		return;
#endif
	_rasterizer_environment_reflection_draw(shader, bitmap_index, dynamic_triangle_buffer_index, first_triangle_index, triangle_count, vertex_buffer);
	return;
}

void rasterizer_environment_reflections_end(
	void)
{
	_rasterizer_environment_reflections_end();
	return;
}

void rasterizer_environment_transparent_geometry_begin(
	void)
{
	_rasterizer_environment_transparent_geometry_begin();
	return;
}

void rasterizer_environment_transparent_geometry_submit(
	struct shader const *shader,
	short shader_permutation_index,
	struct bitmap_data const *lightmap,
	long dynamic_triangle_buffer_index,
	long first_triangle_index,
	long triangle_count,
	struct vertex_buffer const *vertex_buffers,
	real_point3d const *centroid,
	real_plane3d const *plane,
	real_vector3d const *offset,
	void const *lighting,
	unsigned long geometry_flags)
{
	_rasterizer_environment_transparent_geometry_submit(
		shader,
		shader_permutation_index,
		lightmap,
		dynamic_triangle_buffer_index,
		first_triangle_index,
		triangle_count,
		vertex_buffers,
		centroid,
		plane,
		offset,
		lighting,
		geometry_flags);
	return;
}

void rasterizer_environment_transparent_geometry_end(
	void)
{
	_rasterizer_environment_transparent_geometry_end();
	return;
}

void rasterizer_environment_reflection_lightmap_mask_begin(
	struct bitmap_data const *lightmap_bitmap)
{
	_rasterizer_environment_reflection_lightmap_mask_begin(lightmap_bitmap);
	return;
}

void rasterizer_environment_reflection_lightmap_mask_draw(
	struct shader const *shader,
	short bitmap_index,
	long dynamic_triangle_buffer_index,
	long first_triangle_index,
	long triangle_count,
	struct vertex_buffer const *vertex_buffer)
{
#ifdef HALO_DREAMCAST
	/* port: a material the native path drew has its mask folded into its
	reflection (the PVR's framebuffer has no alpha to mask with) */
	if (dc_native_environment_reflection_mask_draw(vertex_buffer))
		return;
#endif
	_rasterizer_environment_reflection_lightmap_mask_draw(shader, bitmap_index, dynamic_triangle_buffer_index, first_triangle_index, triangle_count, vertex_buffer);
	return;
}

void rasterizer_dynamic_screen_geometry_draw(
	long primitive_type,
	long vertex_type,
	long dynamic_vertex_buffer_index,
	long vertex_count)
{
	_rasterizer_dynamic_screen_geometry_draw(primitive_type, vertex_type, dynamic_vertex_buffer_index, vertex_count);
	return;
}

void rasterizer_dynamic_screen_geometry_add_multitexture_params_to_base(
	struct rasterizer_dynamic_screen_geometry_parameters *base,
	struct rasterizer_dynamic_screen_geometry_parameters const *multitex_params)
{
	_rasterizer_dynamic_screen_geometry_add_multitexture_params_to_base(base, multitex_params);
	return;
}

void rasterizer_profile_enable(
	boolean enable)
{
	_rasterizer_profile_enable(enable);
	return;
}

void rasterizer_screen_flash(
	void)
{
	_rasterizer_screen_flash();
	return;
}

void rasterizer_environment_fog_screen_begin(
	boolean render_fog)
{
	_rasterizer_environment_fog_screen_begin(render_fog);
	return;
}

void rasterizer_environment_fog_screen_wind_get_vector(
	short wind_index,
	real animation_time,
	real_vector3d *wind_vector)
{
	_rasterizer_environment_fog_screen_wind_get_vector(wind_index, animation_time, wind_vector);
	return;
}

void rasterizer_environment_fog_screen_draw(
	struct shader const *shader,
	short bitmap_index,
	long dynamic_triangle_buffer_index,
	long first_triangle_index,
	long triangle_count,
	struct vertex_buffer const *vertex_buffer)
{
	_rasterizer_environment_fog_screen_draw(shader, bitmap_index, dynamic_triangle_buffer_index, first_triangle_index, triangle_count, vertex_buffer);
	return;
}

void rasterizer_dynamic_lit_geometry_draw(
	void const *vertices,
	void const *parameters)
{
	_rasterizer_dynamic_lit_geometry_draw(vertices, parameters);
	return;
}

void rasterizer_dynamic_unlit_geometry_draw(
	struct shader const *shader,
	struct bitmap_data const *bitmap,
	struct render_animation const *animation,
	long dynamic_triangle_buffer_index,
	long dynamic_vertex_buffer_index,
	long vertex_count,
	real_point3d const *centroid,
	unsigned long geometry_flags)
{
	_rasterizer_dynamic_unlit_geometry_draw(shader, bitmap, animation, dynamic_triangle_buffer_index, dynamic_vertex_buffer_index, vertex_count, centroid, geometry_flags);
	return;
}

void rasterizer_psuedo_dynamic_screen_quad_draw(
	struct rasterizer_dynamic_screen_geometry_parameters *parameters,
	struct dynamic_screen_vertex *vertices)
{
	_rasterizer_psuedo_dynamic_screen_quad_draw(parameters, vertices);
	return;
}

void rasterizer_widget_submit(
	long object_index,
	long widget_index,
	real_point3d const *centroid,
	rasterizer_widget_render_proc render_proc)
{
#ifdef HALO_DC_EFFECTS_CENSUS
	/* port: DIAGNOSTIC, a widget's transparent group is the widgets' class */
	int census_class = dc_effects_census_enter(DC_EFFECTS_CENSUS_WIDGETS);
#endif
	_rasterizer_widget_submit(
		object_index,
		widget_index,
		centroid,
		render_proc);
#ifdef HALO_DC_EFFECTS_CENSUS
	dc_effects_census_enter(census_class);
#endif
	return;
}

void rasterizer_widget_begin(
	short type,
	word flags)
{
	_rasterizer_widget_begin(
		type,
		flags);
	return;
}

boolean rasterizer_widget_set_texture(
	short stage_index,
	long bitmap_group_index,
	short sequence_index)
{
	return _rasterizer_widget_set_texture(
		stage_index,
		bitmap_group_index,
		sequence_index);
}

void rasterizer_widget_set_tint_factor(
	real tint_factor)
{
	_rasterizer_widget_set_tint_factor(tint_factor);
	return;
}

void rasterizer_widget_set_zbuffer_enable(
	boolean zbuffer_enable)
{
	_rasterizer_widget_set_zbuffer_enable(zbuffer_enable);
	return;
}

void rasterizer_widget_draw_sprite2d(
	real_point2d const *point,
	real radius,
	real_vector2d const *scale,
	real_vector2d const *texture_scale,
	real rotation,
	unsigned long color)
{
	_rasterizer_widget_draw_sprite2d(
		point,
		radius,
		scale,
		texture_scale,
		rotation,
		color);
	return;
}

void rasterizer_widget_draw_sprite3d(
	real_point3d const *point,
	real radius,
	real_vector2d const *scale,
	real rotation,
	unsigned long color)
{
	_rasterizer_widget_draw_sprite3d(
		point,
		radius,
		scale,
		rotation,
		color);
	return;
}

long rasterizer_widget_submit_occlusion_test(
	real_point3d const *point,
	real radius,
	long index)
{
	return _rasterizer_widget_submit_occlusion_test(
		point,
		radius,
		index);
}

long rasterizer_widget_get_occlusion_test_result(
	long index)
{
	return _rasterizer_widget_get_occlusion_test_result(index);
}

void rasterizer_environment_fog_begin(
	void)
{
	_rasterizer_environment_fog_begin();
	return;
}

void rasterizer_environment_fog_end(
	void)
{
	_rasterizer_environment_fog_end();
	return;
}

void rasterizer_environment_fog_draw(
	struct shader const *shader,
	short bitmap_index,
	long dynamic_triangle_buffer_index,
	long first_triangle_index,
	long triangle_count,
	struct vertex_buffer const *vertex_buffer)
{
#ifdef HALO_DREAMCAST
	/* port: a material the native path drew has its atmospheric fog drawn
	there too */
	if (dc_native_environment_fog_draw(shader, triangle_count, vertex_buffer))
	{
		return;
	}
#endif
	_rasterizer_environment_fog_draw(shader, bitmap_index, dynamic_triangle_buffer_index, first_triangle_index, triangle_count, vertex_buffer);
	return;
}

void rasterizer_environment_fog_screen_end(
	void)
{
	_rasterizer_environment_fog_screen_end();
	return;
}

void rasterizer_dispose(void)
{
	_rasterizer_dispose();
}

void rasterizer_frame_end(void)
{
	_rasterizer_frame_end();
}

void rasterizer_window_begin(
	struct rasterizer_window_begin_parameters const *parameters)
{
	_rasterizer_window_begin(parameters);
	return;
}

void rasterizer_window_end(
	void)
{
	_rasterizer_window_end();
	return;
}

void rasterizer_windows_begin(
	void)
{
	_rasterizer_windows_begin();

	return;
}

void rasterizer_windows_end(void)
{
	_rasterizer_windows_end();
}

void rasterizer_models_begin(
	boolean skip_obscurer_test)
{
	struct collision_result collision;
	real_vector3d vector;

	/* port: the obscurer (the object straight ahead of the camera, up to
	10,000 world units) is read only by rasterizer_debug_model_vertices, and
	only while rasterizer_debug_model_vertices_enabled: its ray, cast once a
	view, is cast only then. The ray changes nothing else (the collision
	log's counters, which are a debug display's) */
	if (!skip_obscurer_test && rasterizer_debug_model_vertices_enabled)
	{
		match_assert(
			"c:\\halo\\SOURCE\\rasterizer\\rasterizer.c",
			740,
			global_current_collision_user_depth < MAXIMUM_COLLISION_USER_STACK_DEPTH);
		global_current_collision_users[global_current_collision_user_depth++] = 21;
		vector.i = global_window_parameters.camera.forward.i * 10000.f;
		vector.j = global_window_parameters.camera.forward.j * 10000.f;
		vector.k = global_window_parameters.camera.forward.k * 10000.f;
		if (collision_test_vector(
			0xFFF80,
			&global_window_parameters.camera.position,
			&vector,
			render.local_player_index,
			&collision))
		{
			rasterizer_model_obscurer_object_index = collision.object_index;
		}
		match_assert(
			"c:\\halo\\SOURCE\\rasterizer\\rasterizer.c",
			756,
			global_current_collision_user_depth > 1);
		--global_current_collision_user_depth;
	}
	else
	{
		rasterizer_model_obscurer_object_index = NONE;
	}
	_rasterizer_models_begin(skip_obscurer_test);
	/* port: render_sky alone skips the obscurer test: the PVR keeps the
	sky's draws in order, under the scene (dc_pvr.c) */
	dc_pvr_sky(skip_obscurer_test);
	return;
}

void rasterizer_debug_immediate_point(
	real_point3d const *point,
	real radius,
	real_rgb_color const *color)
{
	real_point3d p0;
	real_point3d p1;

	radius *= 0.5f;
	set_real_point3d(&p0, point->x - radius, point->y, point->z);
	set_real_point3d(&p1, point->x + radius, point->y, point->z);
	_rasterizer_debug_immediate_line(&p0, &p1, color, color);
	set_real_point3d(&p0, point->x, point->y - radius, point->z);
	set_real_point3d(&p1, point->x, point->y + radius, point->z);
	_rasterizer_debug_immediate_line(&p0, &p1, color, color);
	set_real_point3d(&p0, point->x, point->y, point->z - radius);
	set_real_point3d(&p1, point->x, point->y, point->z + radius);
	_rasterizer_debug_immediate_line(&p0, &p1, color, color);
	return;
}

void rasterizer_debug_immediate_vector(
	real_point3d const *point,
	real_vector3d const *vector,
	real scale,
	real_rgb_color const *color)
{
	real_point3d endpoint;

	endpoint.x = point->x + scale * vector->i;
	endpoint.y = point->y + scale * vector->j;
	endpoint.z = point->z + scale * vector->k;
	_rasterizer_debug_immediate_line(point, &endpoint, color, color);
	return;
}

void rasterizer_debug_model_vertices(
	long object_index,
	struct render_skinning const *skinning,
	struct model_geometry_part const *part)
{
	long debug_vertex_count;
	long closest_debug_vertex_index;
	real closest_debug_vertex_dot;
	short triangle_vertex_index;
	char model_vertex_string[256];
	char triangle_vertex_string[256];
	/* port: static. render_model calls this for each part it draws, and
	the compiler inlines it there: on the stack, the Windows build probed
	the 128 KB the debug display rarely uses a page at a time (_chkstk) for
	every model drawn */
	static struct rasterizer_debug_model_vertex debug_vertices[MAXIMUM_RASTERIZER_DEBUG_MODEL_VERTICES];

	match_assert(
		"c:\\halo\\SOURCE\\rasterizer\\rasterizer.c",
		830,
		part);

	if (rasterizer_debug_model_vertices_enabled &&
		object_index == rasterizer_model_obscurer_object_index)
	{
		debug_vertex_count = 0;
		closest_debug_vertex_index = NONE;
		closest_debug_vertex_dot = -1.f;
		match_assert(
			"c:\\halo\\SOURCE\\rasterizer\\rasterizer.c",
			857,
			part->triangle_buffer.type==_triangle_buffer_type_precompiled_strip);

		for (triangle_vertex_index = 0;
			triangle_vertex_index < part->triangle_buffer.count + 2;
			triangle_vertex_index++)
		{
			word model_vertex_index = ((word const *)part->triangles.address)[triangle_vertex_index];
			struct rasterizer_model_vertex_compressed const *vertex =
				&((struct rasterizer_model_vertex_compressed const *)part->compressed_vertices.address)[model_vertex_index];
			short node_index0;
			short node_index1;
			real node_weight0;
			real node_weight1;
			real_vector3d vertex_normal;
			real_point3d point;
			real_vector3d normal;

			node_index0 = vertex->node_indices[0] / 3;
			node_weight0 = (real)vertex->node_weight * (1.f / 32767.f);
			node_weight1 = 1.f - node_weight0;
			node_index1 = vertex->node_indices[1] / 3;
			{
				real_point3d node_point0 = { 0.f, 0.f, 0.f };
				real_vector3d node_normal0 = { 0.f, 0.f, 0.f };
				real_point3d node_point1 = { 0.f, 0.f, 0.f };
				real_vector3d node_normal1 = { 0.f, 0.f, 0.f };
				long debug_vertex_index;

			vertex_normal = uncompress_int32_to_real_vector3d(vertex->normal);
			match_assert(
				"c:\\halo\\SOURCE\\rasterizer\\rasterizer.c",
				878,
				node_index0<skinning->node_matrix_count);
			match_assert(
				"c:\\halo\\SOURCE\\rasterizer\\rasterizer.c",
				879,
				node_index1<skinning->node_matrix_count);
			match_assert(
				"c:\\halo\\SOURCE\\rasterizer\\rasterizer.c",
				880,
				node_weight0>=0.0f && node_weight0<=1.0f);

			if (node_index0 >= 0)
			{
				matrix4x3_transform_point(&skinning->node_matrices[node_index0], &vertex->position, &node_point0);
				matrix4x3_transform_vector(&skinning->node_matrices[node_index0], &vertex_normal, &node_normal0);
			}
			if (node_index1 >= 0)
			{
				matrix4x3_transform_point(&skinning->node_matrices[node_index1], &vertex->position, &node_point1);
				matrix4x3_transform_vector(&skinning->node_matrices[node_index1], &vertex_normal, &node_normal1);
			}

			point.x = node_point0.x * node_weight0 + node_point1.x * node_weight1;
			point.y = node_point0.y * node_weight0 + node_point1.y * node_weight1;
			point.z = node_point0.z * node_weight0 + node_point1.z * node_weight1;
			normal.i = node_normal0.i * node_weight0 + node_normal1.i * node_weight1;
			normal.j = node_normal0.j * node_weight0 + node_normal1.j * node_weight1;
			normal.k = node_normal0.k * node_weight0 + node_normal1.k * node_weight1;
			/* Preserve January VC7 scheduling: this inline self-copy is eliminated,
			 * but keeps the x87 result pop ahead of the loop-bound reload. */
			normalize3d(set_real_vector3d(
				&normal,
				normal.i,
				normal.j,
				normal.k));

			for (debug_vertex_index = 0; debug_vertex_index < debug_vertex_count; debug_vertex_index++)
			{
				struct rasterizer_debug_model_vertex *debug_vertex = &debug_vertices[debug_vertex_index];
				if (point.x == debug_vertex->position.x &&
					point.y == debug_vertex->position.y &&
					point.z == debug_vertex->position.z)
				{
					short reference_index;

					if (debug_vertex->triangle_vertex_index_count < MAXIMUM_RASTERIZER_DEBUG_MODEL_VERTEX_REFERENCES)
					{
						for (reference_index = 0;
							reference_index < debug_vertex->triangle_vertex_index_count &&
							debug_vertex->triangle_vertex_indices[reference_index] != triangle_vertex_index;
							reference_index++)
						{
						}
						if (reference_index == debug_vertex->triangle_vertex_index_count)
						{
							debug_vertex->triangle_vertex_indices[debug_vertex->triangle_vertex_index_count++] = triangle_vertex_index;
						}
					}

					if (debug_vertex->model_vertex_index_count < MAXIMUM_RASTERIZER_DEBUG_MODEL_VERTEX_REFERENCES)
					{
						for (reference_index = 0;
							reference_index < debug_vertex->model_vertex_index_count &&
							debug_vertex->model_vertex_indices[reference_index] != model_vertex_index;
							reference_index++)
						{
						}
						if (reference_index == debug_vertex->model_vertex_index_count)
						{
							debug_vertex->model_vertex_indices[debug_vertex->model_vertex_index_count++] = model_vertex_index;
						}
					}
					break;
				}
			}

			if (debug_vertex_index == debug_vertex_count &&
				debug_vertex_count < MAXIMUM_RASTERIZER_DEBUG_MODEL_VERTICES)
			{
				struct rasterizer_debug_model_vertex *debug_vertex = &debug_vertices[debug_vertex_count];
				real_vector3d camera_to_vertex;
				real camera_dot;

				debug_vertex->position = point;
				debug_vertex->triangle_vertex_indices[0] = triangle_vertex_index;
				debug_vertex->model_vertex_indices[0] = model_vertex_index;
				debug_vertex->triangle_vertex_index_count = 1;
				debug_vertex->model_vertex_index_count = 1;

				vector_from_points3d(
					&global_window_parameters.camera.position,
					&point,
					&camera_to_vertex);
				normalize3d(&camera_to_vertex);
				camera_dot = dot_product3d(
					&camera_to_vertex,
					&global_window_parameters.camera.forward);
				if ((dot_product3d(&camera_to_vertex, &normal) < 0.f &&
					closest_debug_vertex_dot < camera_dot) ||
					closest_debug_vertex_dot == -1.f)
				{
					closest_debug_vertex_index = debug_vertex_index;
					closest_debug_vertex_dot = camera_dot;
				}
				debug_vertex_count++;
			}
			}
		}

		{
			long debug_vertex_index;
			for (debug_vertex_index = 0; debug_vertex_index < debug_vertex_count; debug_vertex_index++)
			{
				struct rasterizer_debug_model_vertex *debug_vertex = &debug_vertices[debug_vertex_index];
				if (debug_vertex_index == closest_debug_vertex_index)
				{
					short reference_index;

					csstrcpy(temporary, "I=");
					for (reference_index = 0; reference_index < debug_vertex->triangle_vertex_index_count; reference_index++)
					{
						sprintf(
							triangle_vertex_string,
							"%d%c",
							debug_vertex->triangle_vertex_indices[reference_index],
							reference_index == debug_vertex->triangle_vertex_index_count - 1 ? ' ' : ',');
						csstrcat(temporary, triangle_vertex_string);
					}
					csstrcat(temporary, "\nV=");
					for (reference_index = 0; reference_index < debug_vertex->model_vertex_index_count; reference_index++)
					{
						sprintf(
							model_vertex_string,
							"%d%c",
							debug_vertex->model_vertex_indices[reference_index],
							reference_index == debug_vertex->model_vertex_index_count - 1 ? ' ' : ',');
						csstrcat(temporary, model_vertex_string);
					}
					render_debug_point(FALSE, &debug_vertex->position, 0.03125f, global_real_argb_red);
					render_debug_string_at_point(FALSE, &debug_vertex->position, temporary, global_real_argb_yellow);
				}
				else
				{
					render_debug_point(FALSE, &debug_vertex->position, 0.03125f, global_real_argb_white);
				}
			}
		}
	}
	return;
}

/* ---------- private code */

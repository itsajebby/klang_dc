/*
DC_XBOX_NATIVE.H

The native rasterizer paths as the game calls them (an internal note
§1, §7): the overlaid source/rasterizer/rasterizer.c tries these before the
Xbox's _rasterizer_* functions, which draw whatever they return FALSE for.
dreamcast/src/dc_xbox_native.c implements them, with dc_native.c's kernels.
*/

#ifndef __HALO_DC_XBOX_NATIVE_H
#define __HALO_DC_XBOX_NATIVE_H

struct bitmap_data;
struct rasterizer_model_begin_parameters;
struct shader;
struct triangle_buffer;
struct vertex_buffer;

/* ---------- the map's material types (dc_material_types.h, its MATL section)
Every shader tag's entry: its type, and a transparent shader's passes,
compiled offline (convert_map/materials.py). */
struct dc_material_entry;
/* the section's payload, malloc's, read with the map's container
(dc_xbox_pvr.c); kept and freed here. NULL: none (every draw a placeholder) */
void dc_native_materials_open(void *payload, unsigned long size);
void dc_native_materials_close(void);
/* a shader's entry, by its tag data; NULL for none */
struct dc_material_entry const *dc_native_material(struct shader const *shader);
/* the transparent geometry's draw of a group's shader, for the native paths
below it (rasterizer_xbox_transparent_geometry.c's port: hunk), and whether
the group is the sky's; ended before the next group */
void dc_native_material_draw_begin(struct shader const *shader, int sky);
#ifdef HALO_DC_TRANSPARENT_COMPOSITE
/* (build.py --transparent-composite) the group's model base map scale, set
before its draws; the composites the last frame drew, rendered as this
frame's first view is set (dc_pvr_frame_textures: dc_xbox_native.c,
composites) */
extern float dc_native_transparent_base_map_scale[2];
void dc_native_composites_render(void);
#endif
#if defined(HALO_DC_TRANSPARENT_BATCH) || defined(HALO_DC_TRANSPARENT_BATCH_AB) || defined(HALO_DC_UNLIT_RUNS) || \
	defined(HALO_DC_UNLIT_RUNS_AB) || defined(HALO_DC_UNLIT_RUNS_CHECK)
#define DC_NATIVE_BATCH_BUILT 1
/* (--transparent-batch; --unlit-runs, phase DUDP: an effect shader's run of
dynamic unlit draws too) the draws that follow: 1 a batch's first part (its
draw kept), 2 a later part (drawn by the kept), 0 none */
void dc_native_transparent_batch(int mode);
#endif
#if defined(HALO_DC_TRANSPARENT_EMPTY) || defined(HALO_DC_TRANSPARENT_EMPTY_AB) || defined(HALO_DC_TRANSPARENT_EMPTY_CHECK)
/* (--transparent-empty: N67's T0) TRUE: a structure transparent group's
triangles (a list's, the index buffer's from first_triangle: the view's
surfaces from it) would send nothing, hidden in the view, behind the near
plane or facing away, by the view's matrix and the shader's cull (two-sided:
none, else counterclockwise), found before its set-up (dc_xbox_native.c) */
struct vertex_buffer;
int dc_native_transparent_empty(short const *triangles, long first_triangle, long triangle_count,
	struct vertex_buffer const *vertex_buffer, int two_sided);
#ifdef HALO_DC_TRANSPARENT_EMPTY_CHECK
/* (the check: a group found empty drawn anyway, its draw begun (1) and ended (0)) */
void dc_native_transparent_empty_check(int phase);
#endif
#endif
void dc_native_material_draw_end(void);
/* the effects tier the map was converted at (its MATL section's effects
record: convert_map/tiers.py's EFFECTS), or xbox's when it has none: the
particle budget at birth (particles.c) and the decals' range */
struct dc_material_effects const *dc_native_effects(void);
int dc_native_glass_cut_many_views(void);

/* ---------- models (rasterizer_model_begin, _draw, _end)

The switch is read at each rasterizer_model_begin: 0 sends every model to
the Xbox path. Its default is 1, or 0 in a build made with
--no-native-models (dreamcast/build.py), for bisecting. */
extern int dc_native_models_enabled;

/* TRUE: the model is the native path's, and its parts are offered to
dc_native_model_draw; the Xbox's _rasterizer_model_begin is then called only
if one of them falls back (dc_native_model_xbox_begin). FALSE: the Xbox path
takes the whole model */
int dc_native_model_begin(struct rasterizer_model_begin_parameters const *parameters,
	int do_not_change_z_stencil_states);
/* TRUE: the part is drawn (or wholly behind the near plane). FALSE: the
Xbox's _rasterizer_model_draw draws it; its model state is made first */
int dc_native_model_draw(struct shader *shader, short shader_permutation_index,
	struct triangle_buffer const *triangle_buffer, long dynamic_triangle_buffer_index, long triangle_count,
	struct vertex_buffer const *vertex_buffer, long dynamic_vertex_buffer_index);
/* TRUE: the model is ended, with nothing of the Xbox's to end. FALSE: the
Xbox's _rasterizer_model_end ends it */
int dc_native_model_end(void);
/* the Xbox's model state (_rasterizer_model_begin), for a draw of the
model's that only the Xbox path makes (its transparent geometry); nothing if
the model is not the native path's or the state is made already */
void dc_native_model_xbox_begin(void);

/* ---------- a model's parts in one call (phase N22, build.py
--model-parts-compiled: an internal note)

A model geometry's parts as render_model_parts walks them (models.c), listed
at the geometry's first draw and kept for the map: each part's buffers, its
shader and permutation, and the pass it is drawn in, in the walk's order.
The native path keeps a record of its own beside each part (its block, its
base map's kept header, its texture transform when it is not animated),
made at the part's first draw. Lists and records are on the heap, freed
with the map's materials (dc_native_materials_close). */
enum
{
	DC_MODEL_PART_SOLID,
	DC_MODEL_PART_DECAL,
	DC_MODEL_PART_TRANSPARENT,
	NUMBER_OF_DC_MODEL_PART_PASSES
};

struct dc_model_part_record;

struct dc_model_part
{
	void const *part; /* (struct model_geometry_part) */
	struct shader *shader;
	struct triangle_buffer const *triangle_buffer;
	struct vertex_buffer const *vertex_buffer;
	long triangle_count;
	short permutation_index;
	short pass;
	short part_index; /* (in its geometry) */
	struct dc_model_part_record *record;
};

struct dc_model_part_list
{
	short count;
	short pass_counts[NUMBER_OF_DC_MODEL_PART_PASSES];
	struct dc_model_part parts[1]; /* (count of them) */
};

/* port: phase FPS (build.py --fp-screens-opaque; dc_xbox_native.c's fp_screens): the frames of the first person's
numeric screens (its model's numeric chicago shader references in order, at most DC_FP_SCREENS_SLOTS), as today's
transparent draw binds them, set by models.c before the model's parts are drawn; with --fp-screens-opaque-check,
each slot's frame by the weapon's function values, its shader and permutation, and each first-person numeric
transparent group's frame compared with it */
#if defined(HALO_DC_FP_SCREENS_OPAQUE) || defined(HALO_DC_FP_SCREENS_OPAQUE_CHECK)
#define HALO_DC_FP_SCREENS_OPAQUE_BUILT 1
#define DC_FP_SCREENS_SLOTS 4
void dc_native_fp_screens_frames(unsigned char const *frames, int count);
struct shader;
int dc_fp_numeric_chicago_frame(struct shader const *shader, short permutation, float const *values);
#ifdef HALO_DC_FP_SCREENS_OPAQUE_CHECK
void dc_native_fp_screens_expect(void const *values, void const *shader, short permutation, int frame);
void dc_native_fp_screens_check_group(void const *values, void const *shader, short permutation, int frame);
#endif
#endif

/* the switch: 1, or the A/B disc's window (dc_bench.h's DC_AB) */
#ifdef HALO_DC_MODEL_PARTS_COMPILED_AB
#define dc_model_parts_compiled DC_AB2(DC_AB2_MODEL_PARTS)
#else
#define dc_model_parts_compiled 1
#endif
/* a geometry's list (by its tag data), NULL until it is made */
struct dc_model_part_list *dc_model_part_list_find(void const *geometry);
/* room for a geometry's list of count parts, kept for the map; NULL: no
memory (the parts are walked as before) */
struct dc_model_part_list *dc_model_part_list_new(void const *geometry, short count);
/* a model's solid parts, then its decal parts, in the lists' order, each as
rasterizer_model_draw draws it (between rasterizer_model_begin and _end):
the native path's from their records, the rest through rasterizer_model_draw */
void dc_native_model_parts_draw(struct dc_model_part_list const *const *lists, short list_count,
	short forced_shader_permutation_index);

/* port: (phase S, build.py --lean-small; an internal note) a
plain object's draw in one short call: its model's solid and decal parts
from their records, set up as rasterizer_model_begin, dc_native_model_parts_draw
and rasterizer_model_end would (the same TA words), with none of the cases a
plain part does not have. FALSE: not taken, nothing done (the object is
drawn as before) */
#if defined(HALO_DC_LEAN_SMALL) || defined(HALO_DC_LEAN_SMALL_AB) || defined(HALO_DC_LEAN_SMALL_CHECK) || \
	defined(HALO_DC_LEAN_SMALL_PARITY)
#define DC_LEAN_SMALL_BUILT 1
union real_point3d;
struct real_matrix4x3;
struct render_lighting;
struct dc_native_lean_model
{
	struct real_matrix4x3 const *node_matrices; /* (relative: render_model's) */
	struct render_lighting const *lighting;
	void const *change_colors; /* (real_rgb_color: the object's, render_model's animation colours) */
	union real_point3d const *centroid;
	float radius;
	short node_count;
	short forced_shader_permutation_index;
	unsigned long geometry_flags;
	long unique_identifier;
	/* (phase FO's O, --small-objects-lean: render_model's whole rasterizer_model_begin_parameters for a model with
	transparent parts, left begun at the end for them (dc_native_model_end ends it); NULL: none) */
	void const *parameters;
	/* (phase FO's E, --small-objects-env: the model's base map scale (real_vector2d), which an environment shader's
	part reads as rasterizer_model_draw_environment_shader does) */
	void const *base_map_scale;
};
/* (TRUE: every solid and decal part of the lists plain, and none transparent unless transparent is set:
dc_native_model_lean can take them) */
int dc_native_model_lean_parts(struct dc_model_part_list const *const *lists, short list_count, int transparent);
int dc_native_model_lean(struct dc_native_lean_model const *lean, struct dc_model_part_list const *const *lists,
	short list_count);
/* (the switch: 1, the A/B disc's window, or the check build's odd frames) */
int dc_lean_small_on(void);
#if defined(HALO_DC_STATIC_MERGE) || defined(HALO_DC_STATIC_MERGE_PARITY) || defined(HALO_DC_STATIC_MERGE_AB)
/* port: (phase SB, build.py --static-merge; an internal note) a view's resting scenery
of one node (models.c's render_model_static), each member as dc_native_model_lean would take it, drawn together: its
begin made a member at a time, their parts a shader at a time by one set-up and one hand-off. drawn: set for each
member drawn (or wholly behind the near plane); the others are the caller's */
#define DC_NATIVE_STATIC_LISTS 8
struct dc_native_static_member
{
	struct dc_native_lean_model lean;
	struct dc_model_part_list const *lists[DC_NATIVE_STATIC_LISTS];
	short list_count;
	int drawn;
};
void dc_native_static_draw(struct dc_native_static_member *members, short count);
/* (the map's merged blocks let go: a map's end) */
void dc_native_static_forget(void);
#endif
#endif
#if defined(HALO_DC_SMALL_PICKUPS) || defined(HALO_DC_SMALL_PICKUPS_AB)
/* phase FO3 (build.py --small-pickups): a pickup under 8 pixels as a small square of its colour. A definition's
colour (its lit colour, then its glow): 0 not known yet, 1 known (color set), 2 drawn as it is; _keep sets it once */
int dc_native_small_pickup_color(long definition_index, float color[6]);
void dc_native_small_pickup_color_keep(long definition_index, int state, float const color[6]);
/* a model or environment shader's base map's mean texel (0-1), and its self-illumination's middle colour (a model
shader's, as dc_native_model_draw gives it; 0 for none); FALSE: another kind, or none */
struct shader;
int dc_native_shader_mean(struct shader *shader, float out[4], float glow[3]);
/* the square queued (TRUE), or FALSE: draw it as it is */
struct render_lighting;
int dc_native_small_pickup(union real_point3d const *centre, float radius, float pixels, float const color[6],
	struct render_lighting const *lighting);
/* the view's squares sent (at the end of its objects) */
void dc_native_small_pickups_flush(void);
#endif

/* ---------- the structure BSP (rasterizer_environment_lightmaps_begin,
_lightmap_begin, _lightmap_draw, _diffuse_texture_draw)

The switch is read at each draw: 0 sends the structure to the Xbox path. Its
default is 1, or 0 in a build made with --no-native-environment. */
extern int dc_native_environment_enabled;

/* a vertex buffer's GEOM block (dc_geometry.h), or NULL */
struct dc_geometry_header const *dc_geometry_block(struct vertex_buffer const *vertex_buffer);
/* port: a structure material's vertex by its Xbox index, in the Xbox's
compressed formats, read through its block when it has one (object_lights.c,
structures.c) */
struct structure_material;
void const *dc_geometry_environment_vertex(struct structure_material const *material, long index);
void const *dc_geometry_environment_lightmap_vertex(struct structure_material const *material, long index);

/* the structure's lightmap pass begins (each time the structure is drawn),
and each lightmap's materials: called before the Xbox's, which still run */
void dc_native_environment_lightmaps_begin(void);
void dc_native_environment_lightmap_begin(struct bitmap_data const *lightmap_bitmap);
/* and ends: the floor kernels' batch is drawn (build.py --floor-kernels) */
void dc_native_environment_lightmaps_end(void);
/* TRUE: the material's visible surfaces are drawn, the lightmap pass and the
diffuse texture pass both. FALSE: the Xbox's _rasterizer_environment_
lightmap_draw draws it */
int dc_native_environment_lightmap_draw(struct shader const *shader, short shader_permutation_index,
	long dynamic_triangle_buffer_index, long first_triangle_index, long triangle_count,
	struct vertex_buffer const *vertex_buffer);
/* TRUE: the material's diffuse texture pass was drawn with its lightmap pass,
and the Xbox's has nothing to draw */
int dc_native_environment_diffuse_texture_draw(struct vertex_buffer const *vertex_buffer);
/* TRUE: the material's atmospheric fog is drawn, folded into its passes (a
material whose lightmap pass was drawn natively, with no planar fog).
FALSE: the Xbox's _rasterizer_environment_fog_draw draws it */
int dc_native_environment_fog_draw(struct shader const *shader, long triangle_count,
	struct vertex_buffer const *vertex_buffer);
/* the structure's reflections (rasterizer_environment_reflection_lightmap_
mask_draw, _reflection_draw), for a material whose lightmap pass was drawn
natively: the mask is folded into the reflection, which is added as one
pass. TRUE: drawn (or nothing to draw). FALSE: the Xbox's draws it */
int dc_native_environment_reflection_mask_draw(struct vertex_buffer const *vertex_buffer);
int dc_native_environment_reflection_draw(struct shader const *shader, short bitmap_index, long triangle_count,
	struct vertex_buffer const *vertex_buffer);
/* the passes whose hooks have nothing to do for a material in this view,
once its lightmap pass is drawn (build.py --structure-empty-draws) */
enum
{
	DC_NATIVE_EMPTY_DIFFUSE = 1 << 0,
	DC_NATIVE_EMPTY_MASK = 1 << 1,
	DC_NATIVE_EMPTY_FOG = 1 << 2, /* (while dc_native_environment_fog_settled) */
	DC_NATIVE_EMPTY_REFLECTION = 1 << 3,
};
unsigned long dc_native_environment_empty_draws(struct shader const *shader,
	struct vertex_buffer const *vertex_buffer);
int dc_native_environment_fog_settled(void);
#ifdef HALO_DC_STRUCTURE_EMPTY_DRAWS_CHECK
extern unsigned long dc_native_reflections_past_early_outs;
#endif

/* ---------- transparent shaders on model geometry (rasterizer_draw_static_
triangles_static_vertices, from the transparent geometry's draws)

The switch is read at each draw: 0 sends them to the device. Its default is
1, or 0 in a build made with --no-native-transparent. */
extern int dc_native_transparent_enabled;
/* (SL, build.py --specular-skip: structure_render.c) whether this view's
specular lightmap pass would be left out, every draw of it; and the check
build's (--specular-skip-check) count of what it draws */
int dc_native_structure_specular_left_out(void);
extern int dc_native_specular_checking;
void dc_native_specular_check_end(void);

/* TRUE: the draw, set up on the device by the game (vertex program 47, its
constants, the pixel shader and maps), is drawn natively. FALSE: the
device draws it */
int dc_native_transparent_draw(struct triangle_buffer const *triangle_buffer, long first_triangle_index,
	long triangle_count, struct vertex_buffer const *vertex_buffer);
/* the same for a dynamic triangle buffer's list (the index buffer, its
triangles from first_index) over a static vertex buffer: the structure's
transparent surfaces, those visible (rasterizer_draw_dynamic_triangles_
static_vertices) */
int dc_native_transparent_triangles_draw(void *index_buffer, long first_index, long triangle_count,
	struct vertex_buffer const *vertex_buffer);
/* (phase N4 part 4, build.py --transparent-record) TRUE: the item the
game is about to set up (its shader's entry, begun by dc_native_material_
draw_begin; its vertex type and permutation, its group's permutation, and
its variant) has a record the next
draw takes, so the game skips the states and binds the native draw never
reads (its program, render and texture states, maps, pixel shader); it sets
the maps' rows, the fade and the skinning as ever. FALSE: the whole way (and
the draw keeps what it finds, for the next time) */
int dc_native_transparent_record_take(short vertex_type, short permutation, short sequence, int variant);
void dc_native_transparent_record_drop(void);
/* phase GL (build.py --glass-short; an internal note): a structure glass pane's group about to
be drawn (its shader, its group's permutation, lightmap and geometry flags, its vertex type), its shader's entry begun.
2: a set-up its shader's first pane of the frame kept: the game skips its three sub-draws' set-up and makes one draw
call, which draws all three from one geometry pass. 1: its sub-draws are made the whole way, and their native set-ups
kept for the next pane. 0: the whole way. Then dc_native_glass_end: 1 in the check build after a 2, where the pane is
drawn the whole way too and the TA words compared at its end; else 0 */
/* port: (--fp-see-through-flat) a model group's triangles drawn as one colour, its vertices skinned by the model's
node rows and shaded by their normals' angle to the eye: 1 drawn, 0 not (the caller goes the long way) */
int dc_native_flat_model_draw(void const *triangle_buffer, long first_triangle_index, long triangle_count,
	void const *vertex_buffer, unsigned long argb);
/* port: (phase SGP, build.py --small-glass-pass) a small object's transparent model group (a glass shader with its flat record
noted, or a shield-type one) as one flat pass, its skinned vertices drawn in the colour and blend its shader's own sum makes
(the long way's sub-draws and layers left out): 1 drawn, 0 not (the caller goes the long way, which notes the record) */
int dc_native_small_glass_draw(void const *shader, void const *triangle_buffer, long first_triangle_index,
	long triangle_count, void const *vertex_buffer);
/* port: (phase GT's A1, build.py --glass-flat) a structure glass pane's triangles (a dynamic list's indices into the
structure's vertices) drawn as one flat translucent colour, its shader's (the long way's first pane of the shader noted its
tint, reflection and diffuse means), shaded by the eye's angle and faded by distance: 1 drawn (or wholly hidden), 0 not
(no colour noted yet, more than a piece, or across the near plane: the caller goes the long way) */
int dc_native_glass_flat_draw(void *index_buffer, long first_index, long triangle_count, void const *vertex_buffer,
	void const *shader);
int dc_native_glass_begin(void const *shader, short permutation, void const *lightmap, unsigned long geometry_flags,
	short vertex_type);
int dc_native_glass_end(void);
/* (phase GW) the next ready's or begin's extra key (a model group's own inputs, hashed; 0 for glass) */
void dc_native_glass_key(unsigned long key);
/* (phase MG: the slot the last ready found held while a model group's extra layers draw, or let go) */
void dc_native_glass_hold(int hold);
/* (phase TG) the next begin's keep reads nothing of the game's time or an object (a glass shader's): it may be drawn
again in later frames while its maps are as kept */
void dc_native_glass_carry(int carry);
#ifdef HALO_DC_GLASS_SHORT_COUNT
void dc_native_glass_refused(int reason);
#endif
/* (the same pane: TRUE where its set-up is kept, nothing changed; its shader's entry begun) */
/* (phase TPX's LMG: a model group's draw from the slot dc_native_glass_ready found; -1 not taken) */
int dc_native_glass_replay_found(struct triangle_buffer const *triangle_buffer, long first_triangle_index,
	long triangle_count, struct vertex_buffer const *vertex_buffer);
int dc_native_glass_ready(void const *shader, short permutation, void const *lightmap, unsigned long geometry_flags,
	short vertex_type);
/* (phase N67's TF, build.py --fp-screen: a numeric record's take variant, and
whether the first person's piece just drawn sent its second pass: once) */
#define DC_FP_SCREEN_NUMERIC 16
int dc_native_fp_screen_second_sent(void);
/* (--fp-stencil: a first-person transparent group's draws in the first
person's z range, the world's, or as its model sets, the default) */
#define DC_FP_DEPTH_MODEL 0
#define DC_FP_DEPTH_FIRST_PERSON 1
#define DC_FP_DEPTH_WORLD 2
void dc_native_fp_transparent_depth(int range);
/* (phase S1, build.py --fp-lean; an internal note) a first-person chicago screen
piece's draw (its record's variant, the group's static triangles and vertices) from the words its record's last
long draw kept: the game has set its skinning, the maps' rows and the texture scale (and a numeric piece's digit's
map) as the long way sets them. TRUE: drawn; FALSE: nothing done, the long way draws it (and keeps the words).
dc_native_fp_lean_ready: whether such words are kept for the record, looked at without a side effect.
dc_native_fp_lean_check (--fp-lean-check): 1 before the dry lean draw (its words digested, nothing sent), 2 before
the group's long draw (its words digested and compared with the dry one's), 0 after */
struct triangle_buffer;
struct vertex_buffer;
struct dc_material_entry;
int dc_native_fp_lean_ready(struct dc_material_entry const *entry, short vertex_type, short permutation, short sequence,
	int variant);
int dc_native_fp_lean_draw(struct dc_material_entry const *entry, short vertex_type, short permutation, short sequence,
	int variant, struct triangle_buffer const *triangle_buffer, long first_triangle_index,
	struct vertex_buffer const *vertex_buffer);
void dc_native_fp_lean_check(int mode);
/* (phase N38 part 2, --item-records) a structure generic item's rows c[-84..-74] from its record for the game
time, 11 rows, after taking it (TRUE: the group draw may be replaced by setting them and drawing); and its draw
the game's way done, the rows kept (or checked) */
#if defined(HALO_DC_ITEM_RECORDS) || defined(HALO_DC_ITEM_RECORDS_AB) || defined(HALO_DC_ITEM_RECORDS_CHECK) || \
	defined(HALO_DC_ITEM_RECORDS_PARITY)
#define DC_ITEM_RECORDS_BUILT 1
#endif
int dc_native_item_rows(short vertex_type, short permutation, short sequence, int variant, float time,
	int time_free, float (*rows)[4]);
void dc_native_item_rows_keep(short vertex_type, short permutation, short sequence, int variant, float time,
	int time_free);
/* (time_free: no map of the shader animates, every scale of its maps' animations 0: its rows are the same at any
time, so a record's rows serve any frame) */
/* (phase N74's S2, build.py --transparent-short: whether dc_native_item_rows would give the item's rows, looked at
without a side effect; and the count of the map's materials closed, which keys the game's caches of a shader's facts) */
struct dc_material_entry;
int dc_native_item_rows_ready(struct shader const *shader, struct dc_material_entry const *entry, short vertex_type,
	short permutation, short sequence, float time, int time_free);
extern unsigned long dc_native_materials_generation;
/* (the shader's material entry, as dc_native_material_draw_begin finds it) and the draw begun with one found before */
void dc_native_material_draw_begin_entry(struct shader const *shader, struct dc_material_entry const *entry);

/* ---------- the sky's records (phase N38, an internal note
transparent-records.md; build.py --native-sky, off)

Each part of the scenario's sky, as its transparent draw drew it, kept: its
compiled recipe, passes' states, textures, coordinates' scale and the
constants its shader set; its maps' animation made again once a frame. Each
view (render_sky.c) sets the model's skinning as rasterizer_model_begin sets
it and draws the parts from their records, without the game's walk (the
model's parts, the group's states, the native draw's set-up). Where a sky has
no records, or a texture of them changed, the game's draw goes on and makes
them; a sky of any draw the records cannot be is the game's for the map. */
#if defined(HALO_DC_NATIVE_SKY) || defined(HALO_DC_NATIVE_SKY_AB) || defined(HALO_DC_NATIVE_SKY_CHECK) || \
	defined(HALO_DC_NATIVE_SKY_PARITY)
#define DC_NATIVE_SKY_BUILT 1

struct render_animation;
struct render_skinning;
struct shader_texture_animation;

/* what render_sky does with the view's sky (dc_native_sky_begin) */
enum
{
	DC_NATIVE_SKY_GAME,    /* the game's draw (making the records, where it may) */
	DC_NATIVE_SKY_DRAWN,   /* dc_native_sky_draw, alone */
	DC_NATIVE_SKY_CHECKED, /* (--native-sky-check) both: the records' sends compared with the game's */
};

/* (phase N65) which of the sky's parts dc_native_sky_draw draws: all; only its
moving layers (a part with a map of 128 texels or more that slides or turns:
the clouds, drawn over --sky-panorama's dome by --sky-panorama-clouds); or
only the others (--sky-look +32: the bake that leaves them out) */
enum
{
	DC_NATIVE_SKY_PARTS_ALL,
	DC_NATIVE_SKY_PARTS_MOVING,
	DC_NATIVE_SKY_PARTS_STILL,
};
extern int dc_native_sky_parts;
/* whether the sky's records could not be made (its draw is the game's) */
int dc_native_sky_refused(long model_index);

int dc_native_sky_begin(long model_index);
/* the records' draws (DC_NATIVE_SKY_DRAWN or _CHECKED), the model's skinning
set first as rasterizer_model_begin sets it */
void dc_native_sky_draw(struct render_skinning const *skinning);
void dc_native_sky_end(void);
/* (rasterizer_xbox_transparent_geometry.c, a sky group's transparent
shader) its maps' rows begin; a map's animation as the game evaluates it;
a map whose rows read the view (the screen's, or by distance) or a numeric
shader's: not kept */
void dc_native_sky_maps_begin(void);
void dc_native_sky_map(int map, struct shader_texture_animation const *animation,
	struct render_animation const *render_animation, float u_scale, float v_scale, float u_offset, float v_offset,
	float r_offset);
void dc_native_sky_map_unkept(void);
#endif

/* ---------- sprites (particles: render_sprite.c's quads, the effect
shader; rasterizer_xbox_draw_primitives.c's port: hunks)

TRUE: vertex_count of the bound dynamic vertex buffer's vertices from
first_vertex, quads of struct build_sprite_vertex (a view-space point,
texture coordinates, a color), drawn natively with the bound texture and
framebuffer blend. FALSE: the device draws them */
int dc_native_sprites_draw(void *vertex_buffer, long vertex_size, long first_vertex, long vertex_count);
/* the same for an effect shader's triangles (contrails, light volumes:
rasterizer_draw_dynamic_triangles_dynamic_vertices), the material type
effect strip: triangle_count triangles of the index buffer from first_index,
into vertex_count of the vertices from first_vertex */
int dc_native_effect_triangles_draw(void *vertex_buffer, long vertex_size, long first_vertex, long vertex_count,
	void *index_buffer, long first_index, long triangle_count);

/* ---------- the CTF flag's cloth as a model part (phase FL, build.py
--flag-draw-native; flags.c)

A cloth of columns x rows points (a column's rows together: point cx * rows
+ cy), its triangles a list of indices into them, made into a GEOM model
block once a frame for its owner (the flag) and step (its coarse cloth's 2,
its whole 1): the buffers a model part's draw takes (the native transparent
path's meshlets and fused body), kept until the next frame. NULL from
dc_native_cloth_kept where this frame's is not made; FALSE from
dc_native_cloth_make where the cloth does not fit a block (the caller draws
it as before) */
struct dc_native_cloth_point
{
	float position[3];
	float normal[3];
	float u, v;
};
struct vertex_buffer;
struct triangle_buffer;
/* (where to make a cloth: room for CLOTH_POINTS points and their triangles, allocated with the blocks; FALSE: none) */
int dc_native_cloth_scratch(struct dc_native_cloth_point **points, short **triangles);
int dc_native_cloth_kept(void const *owner, unsigned long owner_salt, int step,
	struct vertex_buffer const **vertex_buffer, struct triangle_buffer const **triangle_buffer, long *triangle_count);
int dc_native_cloth_make(void const *owner, unsigned long owner_salt, int step,
	struct dc_native_cloth_point const *points, int columns, int rows, short const *triangles, long triangle_count,
	struct vertex_buffer const **vertex_buffer, struct triangle_buffer const **triangle_buffer);

/* ---------- decals (rasterizer_xbox_decals.c's batch, its port: hunks)

A decal of the batch: its vertices (rasterizer_xbox_decals.c's struct
decal_vertex: a position of three floats, then its texture coordinates as
two normalized shorts; four a quad), how many, and its color (red, green,
blue, and 255 less its intensity: its fade). The layout of the batch's own
entries */
struct dc_native_decal
{
	void const *vertices;
	short vertex_count;
	unsigned char color[4];
};

/* 1: decals are drawn natively (one pass each, by their framebuffer blend
function; within a range that grows with their size). 0: by the device */
extern int dc_native_decals_enabled;

/* TRUE: the batch's decals, of the bound bitmap (stage 0) and the blend
function (rasterizer_xbox_decals.c's _shader_framebuffer_blend_function_*),
were drawn natively. FALSE: the device draws them */
int dc_native_decals_draw(short framebuffer_blend_function, short layer, struct dc_native_decal const *decals,
	long count);

/* phase N45 (build.py --native-flares): a lens flare's sprite, the quad of the widget's four corners (screen
coordinates, the sprite widget's constants: u, v at (0, 0), (1, 0), (1, 1), (0, 1)) and one depth, drawn as the glow
type draws the Begin/End fan of it, without the device's immediate vertices. TRUE: drawn (or, as that draw does,
left out for a texture the stage lacks). FALSE: the device draws it (the back buffer is not the target) */
int dc_native_flare_sprite(float const x[4], float const y[4], float z, unsigned long color);
/* phase PSK's LVK (build.py --light-volume-native): a light volume's batch of 3D sprites drawn by the glow type
natively; the layout of rasterizer_xbox_widgets.c's widget_sprite_batch */
struct dc_native_widget_sprite
{
	unsigned long color;
	struct
	{
		float x, y, z;
		short u, v;
	} vertices[4];
};
int dc_native_widget_sprites(struct dc_native_widget_sprite const *batch, unsigned long count);

/* ---------- the 2D draws (material types screen one map and text)
TRUE: drawn natively. FALSE: the device draws them (a layered widget or a
meter, until their types; or the device draws to a texture) */
struct rasterizer_dynamic_screen_geometry_parameters;
struct dynamic_screen_vertex;
/* a widget's quad (rasterizer_xbox_dynavobgeom.c, its maps and blending set) */
int dc_native_screen_quad_draw(struct rasterizer_dynamic_screen_geometry_parameters const *parameters,
	struct dynamic_screen_vertex const *vertices);
/* a batch of glyphs (rasterizer_xbox_text.c's: x, y, u, v and a colour each,
quads of four; its maps, blending and tint set) */
int dc_native_text_draw(void const *vertices, long vertex_count);
/* the screen effect's mask (rasterizer_xbox_screen_effect.c: the
pistol's scope): the frame darkened through stage 0's map, its rectangle
in clip space and its map's coordinates from the viewport's pixels
through c[-81] and c[-80], its blending set */
int dc_native_screen_mask_draw(float x0, float y0, float x1, float y1, short width, short height);
/* the screen flash (rasterizer_xbox_screen_effect.c: a hit, a pickup):
the viewport filled with argb as the game blends it, for the flash types
the PVR can blend; TRUE when the game need not draw it */
int dc_native_screen_flash_draw(int type, unsigned long argb);

#endif

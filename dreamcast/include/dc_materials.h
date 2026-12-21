/*
DC_MATERIALS.H

The material compiler (the log, the project log, "The optimisation framework", part 3):
the NV2A pixel shaders the game builds (an internal note), drawn as a
short list of PowerVR passes in place of the register combiners' emulation
in the Direct3D device (dc_xbox_pvr.c).

A pixel shader is compiled once per configuration (its render states, its
constants among them, and the framebuffer's blending) into a recipe:
- each pass draws the draw's triangles once more, with one texture stage
  (or none), its own blending, list and depth test;
- a pass's vertex color and offset color are sums of products over the
  vertex's colors (the vertex program's d0 and d1, v0 and v1 to the
  combiners), derived values (a clamp or a mux the NV2A applies to what
  the vertex alone gives, computed exactly at the vertex) and, where a
  recipe approximates, other stages' texels sampled at the vertex (a cube
  map's always); constants are folded in at compile time;
- a pass may write the PVR's secondary accumulation buffer (a second
  color register per pixel) and a later pass read it, which makes products
  and sums of several textures exact: the screen-geometry widgets' maps,
  r0 built there stage by stage.
No recipe (NULL) is the fallback: the emulation, as now. Every
configuration met is logged, matched or not (dc_material_coverage_report).

Plain C, as dc_pvr.h: the XDK stand-ins are not included, so the compiler
also builds on the host, where dreamcast/tools/verify_materials.py checks
its recipes against an exact port of the combiners (nv2a_combiners.py).
dc_xbox_materials.c fills the input from the device's render states.
*/

#ifndef __HALO_DC_MATERIALS_H
#define __HALO_DC_MATERIALS_H

#include <stdint.h>

#include "dc_pvr.h"

enum
{
	DC_MATERIAL_MAXIMUM_PASSES = 12,
	DC_MATERIAL_MAXIMUM_TERMS = 128,
	DC_MATERIAL_TERM_FACTORS = 7,
};

/* ---------- the input: a configuration */

/* blend factors and operations, as Direct3D names them (the integrator maps
D3DBLEND_* and D3DBLENDOP_* to these) */
enum
{
	DC_MATERIAL_BLEND_ZERO,
	DC_MATERIAL_BLEND_ONE,
	DC_MATERIAL_BLEND_SOURCE_COLOR,
	DC_MATERIAL_BLEND_INVERSE_SOURCE_COLOR,
	DC_MATERIAL_BLEND_SOURCE_ALPHA,
	DC_MATERIAL_BLEND_INVERSE_SOURCE_ALPHA,
	DC_MATERIAL_BLEND_DESTINATION_ALPHA,
	DC_MATERIAL_BLEND_INVERSE_DESTINATION_ALPHA,
	DC_MATERIAL_BLEND_DESTINATION_COLOR,
	DC_MATERIAL_BLEND_INVERSE_DESTINATION_COLOR,
	DC_MATERIAL_BLEND_SOURCE_ALPHA_SATURATE,
	DC_MATERIAL_BLEND_CONSTANT_COLOR,
	DC_MATERIAL_BLEND_INVERSE_CONSTANT_COLOR,
	DC_MATERIAL_BLEND_CONSTANT_ALPHA,
	DC_MATERIAL_BLEND_INVERSE_CONSTANT_ALPHA,
};

enum
{
	DC_MATERIAL_BLEND_OPERATION_ADD,
	DC_MATERIAL_BLEND_OPERATION_SUBTRACT,
	DC_MATERIAL_BLEND_OPERATION_REVERSE_SUBTRACT,
	DC_MATERIAL_BLEND_OPERATION_MIN,
	DC_MATERIAL_BLEND_OPERATION_MAX,
};

/* what the compiler may do (dc_material_input.flags) */
enum
{
	/* use the secondary accumulation buffer: its passes must be drawn in the
	translucent list, and a draw whose triangles overlap must be drawn
	triangle by triangle (dc_material_recipe.interleave) */
	DC_MATERIAL_ALLOW_SECONDARY = 1 << 0,
	/* approximate a texture that cannot be the pass's own (a second one in a
	product, another channel of one, a cube map) by its texel at each vertex,
	as the emulation does */
	DC_MATERIAL_ALLOW_SAMPLED = 1 << 1,
	/* ignore a clamp or saturation the NV2A applies between stages that the
	recipe cannot (a vertex color above 1, a sum of passes above 1) */
	DC_MATERIAL_ALLOW_UNCLAMPED = 1 << 2,
	/* approximate what has no form in passes at all (the screen geometry's
	"min" wipe, a mux on a texture) */
	DC_MATERIAL_ALLOW_APPROXIMATE = 1 << 3,
	DC_MATERIAL_ALLOW_ALL = 0x0f,
};

struct dc_material_input
{
	/* the pixel shader's render states, as the game's struct
	pixel_shader_definition holds them (rasterizer_xbox_pixel_shader.h) */
	uint32_t alpha_inputs[8], alpha_outputs[8];
	uint32_t rgb_inputs[8], rgb_outputs[8];
	uint32_t constant_0[8], constant_1[8];
	uint32_t final_combiner_inputs_abcd, final_combiner_inputs_efg;
	uint32_t final_combiner_constant_0, final_combiner_constant_1;
	uint32_t combiner_count, texture_modes, dot_mapping, input_texture, compare_mode;
	/* the fog register's color (D3DRS_FOGCOLOR); its alpha, the fog factor,
	is taken as 1, as the device has it */
	uint32_t fog_color;

	/* the framebuffer: blending (DC_MATERIAL_BLEND_*), the alpha test
	(enabled, and not "always"), and the color channels written (1 blue, 2
	green, 4 red, 8 alpha; dc_xbox_materials.c converts
	D3DCOLORWRITEENABLE_*). The depth test is the draw's, in the PVR state
	the device makes (dc_material_pass_state) */
	unsigned char blend_enable, source_blend, destination_blend, blend_operation;
	uint32_t blend_color;
	unsigned char alpha_test;
	unsigned char alpha_reference;
	unsigned char color_write;

	/* each stage: a texture is set (with texels), and alpha kill */
	unsigned char texture_bound[4];
	/* each stage's texture's detail, log2 of its texels (0 unknown): the
	sampled plan draws the most detailed per pixel first (the menu's
	highlight art, not the glow masks beside it) */
	unsigned char texture_detail[4];
	unsigned char alpha_kill[4];
	/* what each stage's texture is known to hold at every texel, as the
	PVR draws it (0 unknown): an alpha of 1 (a format without alpha), and a
	color of white (the Xbox's A8, white with alpha). A texel known is a
	constant to the combiners: a layer whose alpha is 1, or whose color is
	another stage's, then needs no secondary buffer (plan_secondary) */
	unsigned char texture_opaque[4];
	unsigned char texture_white[4];
	/* the stage the sampled plan draws per pixel, plus 1 (0: the most
	detailed, texture_detail): the device's emulation's own choice
	(dc_xbox_pvr.c textured_stage_choose), for a draw that must look as the
	device drew it, the menu's nebula (its t0 per pixel, not t2) */
	unsigned char pixel_stage;

	unsigned long flags;
};
/* (the compiler hashes the whole structure: zero it before filling it) */

/* ---------- the output: a recipe */

/* a color's factors: a stage's texel sampled at the vertex (stage * 4 +
channel: red, green, blue, alpha), a channel of the vertex's v0 or v1, or a
derived value (recipe->derived[index], computed at the vertex first) */
enum
{
	DC_MATERIAL_FACTOR_SAMPLE = 0,
	DC_MATERIAL_FACTOR_V0 = 16,
	DC_MATERIAL_FACTOR_V1 = 20,
	/* (24-27: the compiler's own) */
	DC_MATERIAL_FACTOR_DERIVED = 28,
	DC_MATERIAL_MAXIMUM_DERIVED = 16,
	DC_MATERIAL_FACTOR_COUNT = DC_MATERIAL_FACTOR_DERIVED + DC_MATERIAL_MAXIMUM_DERIVED,
};

/* a term: its coefficient times its factors */
struct dc_material_term
{
	float coefficient;
	unsigned char factor_count;
	unsigned char factors[DC_MATERIAL_TERM_FACTORS];
};

/* a vertex color: each channel (red, green, blue, alpha) the sum of its
terms, recipe->terms[first[channel]] on, clamped to 0-1 */
struct dc_material_color
{
	unsigned short first[4];
	unsigned char count[4];
};

/* a derived value: what the combiners compute from the vertex's values
alone but not as a sum of products (a clamp the NV2A applies, a mux on a
per-vertex value), computed exactly at each vertex: its terms' sum x
clamped to [lo, hi], or b and c's sums chosen by x (x >= 0.5, or x's 8-bit
value odd, as the NV2A's mux). A derived value reads earlier ones only */
enum
{
	DC_MATERIAL_DERIVED_CLAMP,
	DC_MATERIAL_DERIVED_SELECT_MSB,
	DC_MATERIAL_DERIVED_SELECT_LSB,
};

struct dc_material_derived
{
	unsigned char operation;
	unsigned char count[3];
	unsigned short first[3];
	float lo, hi;
};

/* a pass's depth test */
enum
{
	/* the draw's own: its comparison, and its depth write */
	DC_MATERIAL_DEPTH_DRAW,
	/* the draw's comparison, no write (the first of several passes that
	build a color in the secondary buffer) */
	DC_MATERIAL_DEPTH_DRAW_NO_WRITE,
	/* the surface an earlier pass drew: equal depth passes, no write */
	DC_MATERIAL_DEPTH_SAME_SURFACE,
};

/* when a pass is drawn */
enum
{
	DC_MATERIAL_WHEN_ALWAYS,
	/* not when its color and offset color are black at every vertex (an
	additive pass that adds nothing) */
	DC_MATERIAL_WHEN_COLOR,
};

struct dc_material_pass
{
	/* the texture stage drawn (its texture, its coordinates o[T0 + stage]
	and its addressing), or -1 for none */
	signed char stage;
	/* the texel's alpha is used; else the texture's alpha is taken as 1 */
	unsigned char texture_alpha;
	/* the offset color is added (dc_pvr_state.offset_color) */
	unsigned char offset;
	/* DC_PVR_LIST_* */
	unsigned char list;
	/* DC_PVR_BLEND_*; "other" is the destination's color for the source
	factor and the source's for the destination factor */
	unsigned char source_blend, destination_blend;
	/* the PVR's accumulation buffers (TSP SRC_SELECT and DST_SELECT): the
	source is the secondary buffer's color in place of the polygon's; the
	destination read and written is the secondary buffer */
	unsigned char source_secondary, destination_secondary;
	/* DC_MATERIAL_DEPTH_* */
	unsigned char depth;
	/* the punch-through list's alpha test, at the draw's reference */
	unsigned char alpha_test;
	/* DC_MATERIAL_WHEN_* */
	unsigned char condition;
	/* the colors are a line in the texel, color * texel + offset, whose
	values at a texel of 0 and of 1 are drawn (each clamped to 0-1, as the
	emulation's black and white): where its color or offset leaves 0-1 */
	unsigned char secant;
	struct dc_material_color color, offset_color;
};

/* families, for the coverage log and the report (an internal note) */
enum
{
	DC_MATERIAL_FAMILY_GENERIC,           /* any other configuration the compiler took */
	DC_MATERIAL_FAMILY_SCREEN,            /* screen geometry and text: maps 0-2 tinted, v0 */
	DC_MATERIAL_FAMILY_SCREEN_MIN,        /* screen geometry's "min" wipe (the logo) */
	DC_MATERIAL_FAMILY_METER,             /* HUD and transparent meters */
	DC_MATERIAL_FAMILY_MODEL,             /* models: base, detail, multipurpose and cube maps */
	DC_MATERIAL_FAMILY_TRANSPARENT,       /* transparent generic and chicago */
	DC_MATERIAL_FAMILY_ENVIRONMENT,       /* the structure: lightmaps, diffuse, specular, fog */
	DC_MATERIAL_FAMILY_COUNT
};

/* a recipe's quality: exact (to the PVR's 8 bits a channel), or what it
approximates (DC_MATERIAL_APPROXIMATE_* bits) */
enum
{
	DC_MATERIAL_EXACT = 0,
	DC_MATERIAL_APPROXIMATE_SAMPLED = 1 << 0,
	DC_MATERIAL_APPROXIMATE_UNCLAMPED = 1 << 1,
	DC_MATERIAL_APPROXIMATE_OTHER = 1 << 2,
};

struct dc_material_recipe
{
	unsigned char family;
	unsigned char quality;
	unsigned char pass_count;
	/* stages whose texels the colors sample at each vertex (bits) */
	unsigned char samples;
	/* the colors read v1 */
	unsigned char reads_v1;
	/* all passes of a triangle must be drawn before the next triangle's,
	where the draw's triangles overlap (the secondary buffer holds one
	color a pixel) */
	unsigned char interleave;
	/* the derived values the colors read: derived_count of them */
	unsigned char derived_count;
	unsigned short term_count;
	struct dc_material_pass passes[DC_MATERIAL_MAXIMUM_PASSES];
	struct dc_material_derived derived[DC_MATERIAL_MAXIMUM_DERIVED];
	struct dc_material_term terms[DC_MATERIAL_MAXIMUM_TERMS];
};

/* ---------- the compiler */

/* the recipe for a configuration, or NULL where it has none (or none the
flags allow): draw it by emulation. Compiled once and kept (a small cache
by the configuration's hash): the pointer stays valid until the next call */
const struct dc_material_recipe *dc_material_compile(const struct dc_material_input *input);

/* the same, from the Direct3D device's current state (dc_xbox_materials.c:
D3D__RenderState and D3D__TextureState): texture_bound has each stage's
texture set (with texels), flags is dc_material_input.flags */
const struct dc_material_recipe *dc_xbox_material_compile(const unsigned char *texture_bound, unsigned long flags);
/* the same, with each stage's texture detail (dc_material_input.texture_detail) */
const struct dc_material_recipe *dc_xbox_material_compile_detailed(const unsigned char *texture_bound,
	const unsigned char *texture_detail, unsigned long flags);
/* the same, with what each stage's texture is known to hold
(dc_material_input.texture_opaque and texture_white; NULL: nothing) */
const struct dc_material_recipe *dc_xbox_material_compile_known(const unsigned char *texture_bound,
	const unsigned char *texture_detail, const unsigned char *texture_opaque, const unsigned char *texture_white,
	unsigned long flags);
/* the same, the sampled plan drawing stage pixel_stage per pixel
(dc_material_input.pixel_stage; -1: the most detailed) */
const struct dc_material_recipe *dc_xbox_material_compile_staged(const unsigned char *texture_bound,
	const unsigned char *texture_detail, const unsigned char *texture_opaque, const unsigned char *texture_white,
	int pixel_stage, unsigned long flags);

/* ---------- drawing a recipe (dc_material_passes.c: the console's part) */

/* a recipe packed as a map's MATL section holds it (FORMAT.md), into a
whole structure; and a packed recipe's size */
void dc_material_recipe_unpack(const void *packed, struct dc_material_recipe *recipe);
unsigned long dc_material_recipe_packed_size(const void *packed);
/* a pass's PVR state, from the state the device made for the draw (state_make,
with the pass's stage's texture and addressing in it): the pass's list,
blending, accumulation buffers, depth test and texture alpha */
void dc_material_pass_state(const struct dc_material_recipe *recipe, int pass, const struct dc_pvr_state *draw,
	struct dc_pvr_state *out);

/* a vertex's values, once for all of a recipe's passes: v0 and v1 (r, g, b,
a) as the vertex program wrote them (d0, d1), samples the stages' texels at
the vertex (only recipe->samples' stages are read; NULL if it has none), as
0-1 floats; then the derived values. values has DC_MATERIAL_FACTOR_COUNT */
void dc_material_vertex_values(const struct dc_material_recipe *recipe, const float *v0, const float *v1,
	const float (*samples)[4], float *values);

/* a pass's vertex color and offset color, from the vertex's values */
void dc_material_pass_colors(const struct dc_material_recipe *recipe, int pass, const float *values,
	uint32_t *argb, uint32_t *offset_argb);

/* the two at once, for one pass */
void dc_material_vertex_colors(const struct dc_material_recipe *recipe, int pass, const float *v0, const float *v1,
	const float (*samples)[4], uint32_t *argb, uint32_t *offset_argb);

/* a recipe made ready for one draw (dc_material_passes.c): what of its
sums is the same at every vertex worked out once, from the draw's samples
and v0's and v1's channels not in varying (bits 0-3 v0's r, g, b, a; 4-7
v1's). Its colours are bit for bit dc_material_vertex_values' and
dc_material_pass_colors' */
enum
{
	/* (the maps' largest recipe has some 30 terms, 2026-10-24: one with
	more is summed whole, dc_material_ready_vertex) */
	DC_MATERIAL_READY_TERMS = 64,
};

struct dc_material_ready
{
	const struct dc_material_recipe *recipe;
	float values[DC_MATERIAL_FACTOR_COUNT];
	float last[8];
	unsigned varying;
	/* the varying channels (0-3 v0's, 4-7 v1's), varying_count of them */
	unsigned char varying_list[8], varying_count;
	unsigned char last_valid, whole;
	unsigned char derived_fixed[DC_MATERIAL_MAXIMUM_DERIVED];
	unsigned char pass_fixed[DC_MATERIAL_MAXIMUM_PASSES];
	uint32_t argb[DC_MATERIAL_MAXIMUM_PASSES][2];
	struct dc_material_pass passes[DC_MATERIAL_MAXIMUM_PASSES];
	struct dc_material_derived derived[DC_MATERIAL_MAXIMUM_DERIVED];
	unsigned short term_count;
	struct dc_material_term terms[DC_MATERIAL_READY_TERMS];
};

void dc_material_ready_make(struct dc_material_ready *ready, const struct dc_material_recipe *recipe,
	const float (*samples)[4], const float *v0, const float *v1, unsigned varying);
/* a vertex's colour and offset colour for each pass: colors[pass *
pass_stride] and colors[pass * pass_stride + offset_stride] */
void dc_material_ready_vertex(struct dc_material_ready *ready, const float *v0, const float *v1, uint32_t *colors,
	unsigned long pass_stride, unsigned long offset_stride);
/* count vertices' colours at once, as dc_material_ready_vertex makes each:
inputs[k] holds the vertices' value of the k-th varying channel
(ready->varying_list[k]: 0-3 v0's, 4-7 v1's), as the vertex program wrote
it; the fixed channels are the draw's */
void dc_material_ready_vertices(struct dc_material_ready *ready, const float *const *inputs, unsigned long count,
	uint32_t *colors, unsigned long pass_stride, unsigned long offset_stride);

/* a ready recipe's shape (phase N4): the passes it does not fix, each
channel of their colours and offset colours at most
DC_MATERIAL_LINEAR_TERMS terms of at most two factors, each a varying
channel; and the varying channels its colours read */
enum
{
	DC_MATERIAL_LINEAR_TERMS = 2,
};

struct dc_material_linear_channel
{
	float coefficient[DC_MATERIAL_LINEAR_TERMS];
	/* each term's factors: 0 for none (1), k + 1 for the k-th varying channel */
	unsigned char factor[DC_MATERIAL_LINEAR_TERMS][2];
};

struct dc_material_linear
{
	/* the varying channels the colours read (bits as dc_material_ready.varying),
	and their places k in its varying_list */
	unsigned reads;
	unsigned char read_count, read_list[8];
	/* the passes not fixed, whether each makes its offset colour, and their
	channels (red, green, blue, alpha; then the offset's) */
	unsigned char pass_count, passes[DC_MATERIAL_MAXIMUM_PASSES], offsets[DC_MATERIAL_MAXIMUM_PASSES];
	struct dc_material_linear_channel channels[DC_MATERIAL_MAXIMUM_PASSES][8];
	/* (part 3) each such pass's channels that read a varying channel, in
	order; the others' sums, made once; and, for a pass not secant, its
	colour and offset colour with the fixed channels' bytes in place */
	unsigned char varying_count[DC_MATERIAL_MAXIMUM_PASSES], varying_list[DC_MATERIAL_MAXIMUM_PASSES][8];
	float fixed_sums[DC_MATERIAL_MAXIMUM_PASSES][8];
	uint32_t fixed_argb[DC_MATERIAL_MAXIMUM_PASSES][2];
};

/* the varying channels a ready recipe's colours read (its varying where it
is summed whole) */
unsigned dc_material_ready_reads(const struct dc_material_ready *ready);
/* a ready recipe's shape: 0 where it has none (a derived value not fixed,
more terms or factors): drawn by dc_material_ready_vertices */
int dc_material_linear_make(const struct dc_material_ready *ready, struct dc_material_linear *linear);
/* count vertices' colours by the shape, bit for bit dc_material_ready_vertices'
(inputs as its; only the channels linear reads are read) */
void dc_material_linear_vertices(struct dc_material_ready *ready, const struct dc_material_linear *linear,
	const float *const *inputs, unsigned long count, uint32_t *colors, unsigned long pass_stride,
	unsigned long offset_stride);
/* the same, each pass's varying channels alone summed and packed (the
others' bytes made once); a fixed pass's colours filled only if fill_fixed
(else the caller draws them as constants, ready->argb) */
void dc_material_linear_kinds_vertices(struct dc_material_ready *ready, const struct dc_material_linear *linear,
	const float *const *inputs, unsigned long count, uint32_t *colors, unsigned long pass_stride,
	unsigned long offset_stride, int fill_fixed);

/* a color as floats (0-1, clamped), from the vertex's values */
void dc_material_color_from_values(const struct dc_material_recipe *recipe, const struct dc_material_color *color,
	const float *values, float *out);

/* ---------- coverage */

/* every configuration compiled so far: how many draws it had, its family
and quality, or why it has no recipe; written through print (printf-like) */
void dc_material_coverage_report(void (*print)(const char *format, ...));

/* compilations so far: recipes, and configurations without */
void dc_material_coverage_counts(unsigned long *matched, unsigned long *unmatched);

#endif

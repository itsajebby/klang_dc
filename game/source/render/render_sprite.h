/*
RENDER_SPRITE.H

header included in hcex build.
*/

#ifndef __RENDER_SPRITE_H
#define __RENDER_SPRITE_H
#pragma once

/* ---------- headers */

#include "math/real_math.h"
#include "shaders/shader_definitions.h"

/* ---------- constants */

enum build_sprites_flags
{
	_build_sprites_screen_space_bit = 0,
	_build_sprites_first_person_bit,
	NUMBER_OF_BUILD_SPRITES_FLAGS,
};

enum build_sprite_flags
{
	_build_sprite_viewer_space_bit = 0,
	_build_sprite_u_mirror_bit,
	_build_sprite_v_mirror_bit,
	NUMBER_OF_BUILD_SPRITE_FLAGS,
};

enum build_sprite_orientation
{
	_build_sprite_normal = 0,
	_build_sprite_parallel,
	_build_sprite_perpendicular,
	NUMBER_OF_BUILD_SPRITE_ORIENTATIONS,
};

enum build_sprite_rotational_flags
{
	_build_sprite_rotational_viewer_space_bit = 0,
	_build_sprite_rotational_sideways_rotation_animates_bit,
	NUMBER_OF_BUILD_SPRITE_ROTATIONAL_FLAGS,
};

/* ---------- structures */

struct bitmap_data;

struct build_sprite_group
{
	long vertex_buffer_index;
	void *vertices;
	short sprite_count;
	word pad0A;
	struct bitmap_data *bitmap;
};

typedef char build_sprite_group_size_assert[
	sizeof(struct build_sprite_group) == 0x10 ? 1 : -1];

struct build_sprite_data
{
	long bitmap_group_index;
	short maximum_sprite_count;
	short screen_space;
	struct shader_effect_definition const *shader;
	short sprite_count;
	word pad0E;
	unsigned long flags;
	real_point3d centroid;
	short group_count;
	word pad22;
	struct build_sprite_group groups[8];
};

typedef char build_sprite_data_size_assert[
	sizeof(struct build_sprite_data) == 0xA4 ? 1 : -1];

/* ---------- prototypes/RENDER_SPRITE.C */

void build_sprites_begin(
	struct build_sprite_data *data,
	short maximum_sprite_count,
	long bitmap_group_index,
	struct shader_effect_definition const *shader,
	unsigned long flags);
void build_sprite(
	struct build_sprite_data *data,
	short mode,
	short sequence_index,
	short sprite_index,
	real_point3d const *untransformed_origin,
	real_vector3d const *untransformed_direction,
	real rotation,
	real scale,
	real_argb_color const *color,
	real fade,
	unsigned long flags);
void build_sprites_end(
	struct build_sprite_data *data);
void build_sprite_prepare_for_window(
	void);
real build_sprite_compute_vertex_fade(
	short fade_mode,
	real_point3d const *viewer_space_point,
	real_vector3d const *viewer_space_normal);
void build_sprite_rotational(
	struct build_sprite_data *data,
	unsigned long flags,
	short first_sequence_index,
	short sprite_index,
	real_point3d const *untransformed_origin,
	real_vector3d const *untransformed_axis_of_rotation,
	real rotation,
	real scale,
	real_argb_color const *color,
	real fade);

/* port: (phase PSK, build.py --particle-native: an internal note/) a sprite
to build, as particle_systems.c would have called build_sprite_rotational
(mode BUILD_SPRITE_RECORD_ROTATIONAL) or build_sprite (mode its mode) with
these arguments; built in order by build_sprite_records: the same vertices,
counts and centroid */
enum
{
	BUILD_SPRITE_RECORD_ROTATIONAL = -1,
};

struct build_sprite_record
{
	struct build_sprite_data *data;
	real_point3d origin;
	real_vector3d axis;
	real rotation;
	real scale;
	real fade;
	real_argb_color color;
	short sequence_index;
	short sprite_index;
	short mode;
	short flags;
};

void build_sprite_records(
	struct build_sprite_record const *records,
	short count);

/* port: (phase PX, build.py --px-particles: an internal note) a
particle's normal sprite's view-independent part (build_sprite_px_make, once
a frame), built in a view by build_sprite_px: build_sprite's vertices, counts
and centroid for a normal sprite in world space (bitmap NULL: build_sprite
makes nothing) */
struct build_sprite_px
{
	struct bitmap_data *bitmap;
	real bounds_x0, bounds_x1, bounds_y0, bounds_y1;
	real corner_x[4], corner_y[4];
	pixel32 pixel;
};
void build_sprite_px_make(
	struct build_sprite_data const *data,
	struct build_sprite_px *px,
	short sequence_index,
	short sprite_index,
	real rotation,
	real_argb_color const *color,
	real fade,
	unsigned long flags);
void build_sprite_px(
	struct build_sprite_data *data,
	struct build_sprite_px const *px,
	real_point3d const *untransformed_origin,
	real scale);
void build_sprite_px_check(
	struct build_sprite_data *data,
	struct build_sprite_px const *px,
	real_point3d const *px_origin,
	short sequence_index,
	short sprite_index,
	real_point3d const *origin,
	real_vector3d const *direction,
	real rotation,
	real scale,
	real_argb_color const *color,
	real fade,
	unsigned long flags);

#endif // __RENDER_SPRITE_H

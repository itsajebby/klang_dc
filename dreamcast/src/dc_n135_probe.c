/*
DC_N135_PROBE.C

PROBE (phase N135, an internal note; off in every
build): what the effects line's particles and decals are, a view at a time.

--probe-define HALO_DC_PROBE_N135_COUNT: counts a frame, every 300 frames
(Flycast: counting only). render_particles' walk (particles alive, in a
visible cluster, built), each built particle's diameter in its view's
pixels before the definition's minimum_pixels raises it (render.c's
frustum), the sprite groups it makes, the definitions most built (by tag
name); the decal pass's emitted decals by the same diameter.

The A/B windows (HALO_DC_PROBE_N135_AB) are in dc_bench.c; this file holds
only the counts.
*/

#ifdef HALO_DC_PROBE_N135_COUNT

#include "cseries.h"
#include "math/real_math.h"
#include "render/render.h"
#include "render/render_cameras_internal.h"
#include "game/players.h"
#include "tag_files/tag_groups.h"

#include <stdio.h>
#include <string.h>

#include "dc_pvr.h"

#define N135_BUCKETS 7
#define N135_DEFINITIONS 24
#define N135_WINDOW 300

/* (diameter in pixels: under 1, 1-2, 2-3, 3-6, 6-12, 12-24, 24 and over) */
static const float bucket_top[N135_BUCKETS - 1] = { 1.0f, 2.0f, 3.0f, 6.0f, 12.0f, 24.0f };

static struct
{
	unsigned long frame, frames, views;
	unsigned long walked, visible, built, groups, raised, decals;
	unsigned long built_bucket[N135_BUCKETS], decal_bucket[N135_BUCKETS];
	long definition[N135_DEFINITIONS];
	unsigned long definition_built[N135_DEFINITIONS], definition_walked[N135_DEFINITIONS];
	unsigned long definition_small[N135_DEFINITIONS];
} n135;

static int bucket(float diameter)
{
	int b;

	for (b = 0; b < N135_BUCKETS - 1 && diameter >= bucket_top[b]; b++)
		;
	return b;
}

static void tell(void)
{
	char line[1400];
	int length = 0, b, d;
	double n = n135.frames ? (double)n135.frames : 1.0;

	length += snprintf(line + length, sizeof(line) - length,
		"halo: n135: frame %lu views %lu (a frame): walked=%.1f visible=%.1f built=%.1f groups=%.1f raised=%.1f "
		"decals=%.1f built-px", dc_pvr_frames(), (unsigned long)local_player_count(), n135.walked / n,
		n135.visible / n, n135.built / n, n135.groups / n, n135.raised / n, n135.decals / n);
	for (b = 0; b < N135_BUCKETS; b++)
		length += snprintf(line + length, sizeof(line) - length, "%c%.1f", b ? '/' : '=', n135.built_bucket[b] / n);
	length += snprintf(line + length, sizeof(line) - length, " decal-px");
	for (b = 0; b < N135_BUCKETS; b++)
		length += snprintf(line + length, sizeof(line) - length, "%c%.1f", b ? '/' : '=', n135.decal_bucket[b] / n);
	printf("%s\n", line);
	for (d = 0; d < N135_DEFINITIONS && n135.definition[d] != NONE; d++)
	{
		if (n135.definition_walked[d])
		{
			printf("halo: n135: definition %s walked=%.1f built=%.1f under3px=%.1f\n",
				tag_get_name(n135.definition[d]), n135.definition_walked[d] / n, n135.definition_built[d] / n,
				n135.definition_small[d] / n);
		}
	}
	memset(&n135.walked, 0, sizeof(n135) - ((char *)&n135.walked - (char *)&n135));
	for (d = 0; d < N135_DEFINITIONS; d++)
		n135.definition[d] = NONE;
	n135.frames = 0;
}

static void frame_check(void)
{
	unsigned long frame = dc_pvr_frames();

	if (frame != n135.frame)
	{
		if (!n135.frame)
		{
			int d;

			for (d = 0; d < N135_DEFINITIONS; d++)
				n135.definition[d] = NONE;
		}
		n135.frame = frame;
		if (++n135.frames >= N135_WINDOW)
			tell();
	}
}

static int definition_slot(long tag)
{
	int d;

	for (d = 0; d < N135_DEFINITIONS && n135.definition[d] != NONE && n135.definition[d] != tag; d++)
		;
	if (d == N135_DEFINITIONS)
		return -1;
	n135.definition[d] = tag;
	return d;
}

void halo_dc_n135_walked(long definition_tag, int visible)
{
	int d;

	frame_check();
	n135.walked++;
	n135.visible += visible ? 1 : 0;
	d = definition_slot(definition_tag);
	if (d >= 0)
		n135.definition_walked[d]++;
}

void halo_dc_n135_built(long definition_tag, float diameter, float minimum_pixels)
{
	int d;

	n135.built++;
	n135.built_bucket[bucket(diameter)]++;
	if (diameter < minimum_pixels)
		n135.raised++;
	d = definition_slot(definition_tag);
	if (d >= 0)
	{
		n135.definition_built[d]++;
		if (diameter < 3.0f)
			n135.definition_small[d]++;
	}
}

void halo_dc_n135_group(void)
{
	n135.groups++;
}

void halo_dc_n135_decal(float const *center, float radius)
{
	real_point3d point;

	frame_check();
	point.x = center[0];
	point.y = center[1];
	point.z = center[2];
	n135.decals++;
	n135.decal_bucket[bucket(render_frustum_sphere_diameter_in_pixels(&render.frustum, &point, radius))]++;
}

#endif

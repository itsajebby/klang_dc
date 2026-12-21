/*
DC_EFFECTS_CENSUS.C

DIAGNOSTIC: the effects line by class (dc_effects_census.h; build.py
--effects-census FRAMES). Each boundary reads the clock and the frame's TA
parameters sent so far (dc_pvr.c's estimate), and charges what passed to
the class it leaves. A view's scene starts its parameters again at 0, which
a boundary sees as a fall: what is sent after it is counted from 0.
*/

#ifdef HALO_DC_EFFECTS_CENSUS

#include <arch/timer.h>
#include <stdio.h>

#include "dc_effects_census.h"
#include "dc_pvr.h"

#ifdef HALO_DC_TEST_FIGHT
/* (PROBE, phase N40: what is alive, sampled each frame: dc_game_test.c) */
unsigned long halo_dc_fight_alive(int which);
#else
#define halo_dc_fight_alive(which) 0UL
#endif

static const char *const names[DC_EFFECTS_CENSUS_COUNT] = {
	"outside", "sky", "lens-flares", "decals", "structure-transparent", "weather", "particles",
	"particle-systems", "contrails", "model-transparent", "widgets", "water", "detail-objects", "sort",
	"screen", "sky-layers", "particle-system-draws", "contrail-draws", "ps-sprites"};

static struct
{
	int current;
	unsigned long long since;
	unsigned long parameters;
	unsigned long frame;
	unsigned long frames;
	unsigned long long us[DC_EFFECTS_CENSUS_COUNT];
	unsigned long long bytes[DC_EFFECTS_CENSUS_COUNT];
	unsigned long counts[DC_EFFECTS_CENSUS_COUNTER_COUNT];
	unsigned long entries[DC_EFFECTS_CENSUS_COUNT]; /* each class entered: a view's pass, or a sorted group */
	unsigned long alive[6];
} census;

static const char *const counter_names[DC_EFFECTS_CENSUS_COUNTER_COUNT] = {
	"structure-pieces", "structure-vertices", "structure-behind", "structure-off-screen", "decal-clusters",
	"decals-drawn", "decal-quads", "decal-batches", "sky-views", "sky-hidden", "sky-parts", "sky-vertices",
	"sky-triangles", "sky-pass-triangles", "sky-part0-us", "sky-part1-us", "sky-part2-us", "sky-part3-us",
	"sky-part4-us", "sky-part5-us", "ps-walked", "ps-visible", "ps-builds", "sprite-groups", "unlit-groups", "unlit-free", "unlit-adjacent"};
static const char *const alive_names[6] = {"decals", "particles", "contrails", "effects", "systems", "system-particles"};

static void census_tell(void)
{
	char line[1536];
	int length = 0, class;
	double effects_ms = 0.0;

	for (class = DC_EFFECTS_CENSUS_SKY; class < DC_EFFECTS_CENSUS_COUNT; class++)
	{
		double ms = (double)census.us[class] / 1000.0 / census.frames;

		if (class != DC_EFFECTS_CENSUS_SCREEN)
			effects_ms += ms;
		length += snprintf(line + length, sizeof(line) - length, " %s=%.2f/%lu", names[class], ms,
			(unsigned long)(census.bytes[class] / 1024 / census.frames));
		census.us[class] = 0;
		census.bytes[class] = 0;
	}
	printf("halo: effects census: frame %lu (ms/KB a frame):%s effects=%.2f\n", census.frame, line, effects_ms);
	length = 0;
	for (class = 0; class < DC_EFFECTS_CENSUS_COUNTER_COUNT; class++)
	{
		length += snprintf(line + length, sizeof(line) - length, " %s=%lu", counter_names[class],
			census.counts[class] / census.frames);
		census.counts[class] = 0;
	}
	for (class = DC_EFFECTS_CENSUS_SKY; class < DC_EFFECTS_CENSUS_COUNT; class++)
	{
		length += snprintf(line + length, sizeof(line) - length, " in-%s=%lu", names[class],
			census.entries[class] / census.frames);
		census.entries[class] = 0;
	}
	for (class = 0; class < 6; class++)
	{
		length += snprintf(line + length, sizeof(line) - length, " alive-%s=%lu", alive_names[class],
			census.alive[class] / census.frames);
		census.alive[class] = 0;
	}
	printf("halo: effects census: counts a frame:%s\n", line);
	census.frames = 0;
}

int dc_effects_census_enter(int class)
{
	int previous = census.current;
	unsigned long long now = timer_us_gettime64();
	unsigned long parameters = dc_pvr_parameters_sent();
	unsigned long frame = dc_pvr_frames();

	if (census.since)
	{
		census.us[previous] += now - census.since;
		census.bytes[previous] += parameters >= census.parameters ? parameters - census.parameters : parameters;
	}
	census.entries[class]++;
	if (frame != census.frame)
	{
		int index;

		for (index = 0; index < 6; index++)
			census.alive[index] += halo_dc_fight_alive(index);
		census.frame = frame;
		if (++census.frames >= HALO_DC_EFFECTS_CENSUS)
			census_tell();
	}
	census.current = class;
	census.since = now;
	census.parameters = parameters;
	return previous;
}

void dc_effects_census_add(int counter, unsigned long amount)
{
	census.counts[counter] += amount;
}

int dc_effects_census_current(void)
{
	return census.current;
}

#endif

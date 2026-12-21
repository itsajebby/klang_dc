/* dc_n164_probe.c: PROBE (phase N164, an internal note; --probe-define HALO_DC_PROBE_N164_CENSUS, never a
play build).

The fight's object-views by class and by stage of the lean path, on the console: a dropped item's (CB-D) and a
biped's (CB-B) front (level of detail, the light and render state, the occlusion test), its draw (render_object_draw:
the set-up, the model's kernels, its transparent parts), and how often each stage's inputs repeat: the item still
since its last view, the static light refreshed, the point lights found, the view point-lit. Frames 360 to 1400 at
3-4 views, one line a class at 1400 ("n164-census:"), means a frame over all views. */

#include <stdio.h>
#include <arch/timer.h>

#ifdef HALO_DC_PROBE_N164_CENSUS

#include "dc_n164_probe.h"

extern unsigned long dc_pvr_frames(void);
short main_get_window_count(void);

#define N164_FROM 360
#ifdef HALO_DC_PROBE_N164_SHORT
#define N164_TO 800 /* (Flycast's runs end at 840) */
#else
#define N164_TO 1400
#endif

static struct
{
	unsigned long views, still, lit, static_refreshes, dynamic_finds, occlusion_tests, hidden;
	unsigned long long ns[N164_STAGES];
} census[N164_CLASSES];
static int told;

#ifdef HALO_DC_PROBE_SW4_CENSUS
/* PROBE (phase SW4's OEV, an internal note): the same stages by object definition (a body apart from
its living biped: the key's top bit), and each occlusion call's outcome (dc_sw4_census_reason: render_objects.c's
_occlusion_reason_*; 0 hidden). render_objects.c sets dc_sw4_census_key before each census point */
long dc_sw4_census_key;
#define SW4_DEFS 160
static struct
{
	long key;
	unsigned long views, calls, hidden, reasons[8];
	unsigned long long ns[N164_STAGES];
} sw4_defs[SW4_DEFS];
static int sw4_def_count;

static int sw4_def(void)
{
	int d;

	for (d = 0; d < sw4_def_count && sw4_defs[d].key != dc_sw4_census_key; d++)
		;
	if (d == sw4_def_count)
	{
		if (sw4_def_count == SW4_DEFS)
			return SW4_DEFS - 1;
		sw4_defs[sw4_def_count++].key = dc_sw4_census_key;
	}
	return d;
}

void dc_sw4_census_reason(int reason)
{
	sw4_defs[sw4_def()].reasons[reason & 7]++;
}

static void sw4_print(double frames)
{
	extern char const *tag_get_name(long tag_index);
	int d, s;

	for (d = 0; d < sw4_def_count; d++)
	{
		char line[480];
		int at = snprintf(line, sizeof(line), "sw4-census: def=%08lx dead=%d name=%s views=%.2f calls=%.2f hidden=%.2f "
			"ray=%.2f own_r=%.2f merged_r=%.2f near=%.2f cache=%.2f skipped=%.2f", (unsigned long)(sw4_defs[d].key & 0x7fffffffL),
			sw4_defs[d].key < 0, tag_get_name(sw4_defs[d].key & 0x7fffffffL), sw4_defs[d].views / frames,
			sw4_defs[d].calls / frames, sw4_defs[d].hidden / frames, sw4_defs[d].reasons[1] / frames,
			sw4_defs[d].reasons[2] / frames, sw4_defs[d].reasons[3] / frames, sw4_defs[d].reasons[4] / frames,
			sw4_defs[d].reasons[5] / frames, sw4_defs[d].reasons[6] / frames);

		for (s = 0; s < N164_STAGES; s++)
			at += snprintf(line + at, sizeof(line) - at, " %d_us=%.1f", s, sw4_defs[d].ns[s] / 1000.0 / frames);
		printf("%s\n", line);
	}
}
#endif

int dc_n164_on(void)
{
	unsigned long frame = dc_pvr_frames();

	if (frame >= N164_TO && !told)
	{
		static const char *const classes[N164_CLASSES] = { "drop_weapon", "drop_equipment", "biped", "body",
			"held", "other" };
		static const char *const stages[N164_STAGES] = { "lod", "light", "occlusion", "draw", "static", "dynamic" };
		double frames = (double)(N164_TO - N164_FROM);
		int c, s;

		told = 1;
		for (c = 0; c < N164_CLASSES; c++)
		{
			char line[400];
			int at = snprintf(line, sizeof(line), "n164-census: class=%s views=%.2f still=%.2f lit=%.2f static=%.2f "
				"dynamic=%.2f occl=%.2f hidden=%.2f", classes[c], census[c].views / frames, census[c].still / frames,
				census[c].lit / frames, census[c].static_refreshes / frames, census[c].dynamic_finds / frames,
				census[c].occlusion_tests / frames, census[c].hidden / frames);

			for (s = 0; s < N164_STAGES; s++)
				at += snprintf(line + at, sizeof(line) - at, " %s_us=%.1f", stages[s], census[c].ns[s] / 1000.0 / frames);
			printf("%s\n", line);
		}
#ifdef HALO_DC_PROBE_SW4_CENSUS
		sw4_print(frames);
#endif
	}
	return frame >= N164_FROM && frame < N164_TO && main_get_window_count() >= 3;
}

unsigned long long dc_n164_clock(void)
{
	return timer_ns_gettime64();
}

void dc_n164_add(int class_index, int stage, unsigned long long since)
{
	unsigned long long ns = timer_ns_gettime64() - since;

	census[class_index].ns[stage] += ns;
#ifdef HALO_DC_PROBE_SW4_CENSUS
	sw4_defs[sw4_def()].ns[stage] += ns;
#endif
}

void dc_n164_count(int class_index, int what)
{
	switch (what)
	{
	case N164_VIEW: census[class_index].views++; break;
	case N164_STILL: census[class_index].still++; break;
	case N164_LIT: census[class_index].lit++; break;
	case N164_STATIC: census[class_index].static_refreshes++; break;
	case N164_DYNAMIC: census[class_index].dynamic_finds++; break;
	case N164_OCCLUSION: census[class_index].occlusion_tests++; break;
	case N164_HIDDEN: census[class_index].hidden++; break;
	}
#ifdef HALO_DC_PROBE_SW4_CENSUS
	if (what == N164_VIEW)
		sw4_defs[sw4_def()].views++;
	else if (what == N164_OCCLUSION)
		sw4_defs[sw4_def()].calls++;
	else if (what == N164_HIDDEN)
		sw4_defs[sw4_def()].hidden++;
#endif
}

#endif

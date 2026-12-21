/* dc_n164_probe.h: PROBE (phase N164, dc_n164_probe.c; HALO_DC_PROBE_N164_CENSUS, never a play build) */
#ifndef DC_N164_PROBE_H
#define DC_N164_PROBE_H

enum { N164_DROP_WEAPON, N164_DROP_EQUIPMENT, N164_BIPED, N164_BODY, N164_HELD, N164_OTHER, N164_CLASSES };
enum { N164_LOD, N164_LIGHT, N164_OCCLUSION_STAGE, N164_DRAW, N164_STATIC_STAGE, N164_DYNAMIC_STAGE, N164_STAGES };
enum { N164_VIEW, N164_STILL, N164_LIT, N164_STATIC, N164_DYNAMIC, N164_OCCLUSION, N164_HIDDEN };

int dc_n164_on(void);
unsigned long long dc_n164_clock(void);
void dc_n164_add(int class_index, int stage, unsigned long long since);
void dc_n164_count(int class_index, int what);

#ifdef HALO_DC_PROBE_SW4_CENSUS
/* (PROBE, phase SW4's OEV: the census by definition; a body's key has the top bit) */
extern long dc_sw4_census_key;
void dc_sw4_census_reason(int reason);
#define SW4_CENSUS_KEY(o) (dc_sw4_census_key = ((o)->definition_index & 0x7fffffffL) | \
	(TEST_FLAG((o)->object.damage_flags, _object_dead_bit) ? (long)0x80000000UL : 0L))
#else
#define SW4_CENSUS_KEY(o) ((void)0)
#endif

/* an object's class: a loose item (no parent) by type, a biped living or dead, an item held, the rest */
#define N164_CLASS(o) \
	(TEST_FLAG(_object_mask_item, (o)->object.type) ? \
		((o)->object.parent_object_index != NONE ? N164_HELD : \
		 TEST_FLAG(_object_mask_weapon, (o)->object.type) ? N164_DROP_WEAPON : N164_DROP_EQUIPMENT) : \
	 (o)->object.type == _object_type_biped ? \
		(TEST_FLAG((o)->object.flags, _object_dead_bit) ? N164_BODY : N164_BIPED) : N164_OTHER)

#endif

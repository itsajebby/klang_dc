/* The builder's HV region (phase BLD): the eye sub-boxes of hv_prove --bake, its first second of work, without the
   proofs. The builder carries each map's proven sets (builder/hv_pack.py) but not their cells: the cells are the cubes
   that hold these sub-boxes, made here from the player's own walls and floors (hv_bake.py's inputs).

     hv_region OCCLUDERS WALLS FLOORS OUT      OUT: int32 count, then int32 x 3 a sub-box key, sorted

   hv_prove.c is included unchanged (its own main renamed), so the region is its code, not a copy. */
#define main hv_prove_main
#include "../host/hv_prove.c"
#undef main

static int cmp_k3(const void *a, const void *b)
{
	const int32_t *x = a, *y = b; int k;
	for (k = 0; k < 3; k++) if (x[k] != y[k]) return x[k] < y[k] ? -1 : 1;
	return 0;
}

int main(int argc, char **argv)
{
	long a, j = 0; int32_t *keys, count; FILE *out;
	if (argc != 5) { fprintf(stderr, "usage: hv_region OCCLUDERS WALLS FLOORS OUT\n"); return 2; }
	(void)argv[1];
	/* (as bake_main with --walls: the eye region from the walls; the occluders are not read for it) */
	g_fast = 1;
	load(argv[2]); eye_region(argv[3]);
	keys = malloc(sizeof(int32_t)*3*(sb_n+1));
	for (a = 0; a < sb_cap; a++) if (sb[a].used) { int k; for (k = 0; k < 3; k++) keys[3*j+k] = (int32_t)sb[a].k[k]; j++; }
	qsort(keys, j, sizeof(int32_t)*3, cmp_k3);
	out = fopen(argv[4], "wb"); if (!out) { perror(argv[4]); return 2; }
	count = (int32_t)j; fwrite(&count, 4, 1, out); fwrite(keys, 4, 3*j, out); fclose(out);
	return 0;
}

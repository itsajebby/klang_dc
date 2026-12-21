/* The VQ codebook's fuller fit (convert_map/vq.py's quantize_fit; phase BLD, 2026-12-02: the skies' encodings made by
every builder and by the port alike, without numpy). On standard input (little endian):

    u32 format (pvr.py's: 0 ARGB1555, 1 RGB565, 2 ARGB4444), u32 count, u32 dimensions, u32 entries, u32 passes,
    u32 refits, u32 seed low, u32 seed high, then count x dimensions u16 (each distinct block's vector, vq._vector's),
    then count x u32 (each one's weight, how many blocks it stands for)

on standard output: u32 used, used x 4 u16 (the codebook: each entry's four packed texels, in order of first use), then
count x u16 (each distinct block's entry).

    vq_fit nearest: on standard input u32 count, u32 dimensions, u32 entries, count x dimensions u16 (the blocks),
    entries x dimensions u16 (the entries, decoded); on standard output count x u16: each block's nearest entry by
    squared distance, ties to the lower (vq.py's quantize, phase BLD: integers, exact on every system).

The fit: a k-means++ start over the distinct blocks weighted by their counts (a splitmix64 sequence from the seed), then
`passes` passes of Lloyd's with every block compared with every entry (an entry no block takes is given the block the
worst fit), then the entries rounded to the format and refitted `refits` times more (each block to its nearest rounded
entry, each entry the mean of its blocks), the last rounding the codebook, each block its nearest entry, the entries no
block takes dropped. Doubles, every sum in one order, ties to the lower index: the same bytes on every system. */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

#define MAX_DIMENSIONS 16
#define ALPHA_WEIGHT 510

static uint32_t format, count, dimensions, entries, passes, refits;
static uint64_t state;
static double *x, *w;

static void fail(char const *why)
{
	fprintf(stderr, "vq_fit: %s\n", why);
	exit(1);
}

static uint32_t read_u32(void)
{
	unsigned char b[4];
	if (fread(b, 1, 4, stdin) != 4)
		fail("the input is short");
	return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
}

static void write_u16(unsigned value)
{
	unsigned char b[2] = { (unsigned char)(value & 0xFF), (unsigned char)(value >> 8 & 0xFF) };
	fwrite(b, 1, 2, stdout);
}

static void write_u32(uint32_t value)
{
	unsigned char b[4] = { (unsigned char)value, (unsigned char)(value >> 8), (unsigned char)(value >> 16),
		(unsigned char)(value >> 24) };
	fwrite(b, 1, 4, stdout);
}

/* splitmix64: a double in [0, 1) */
static double next_random(void)
{
	uint64_t z = (state += 0x9E3779B97F4A7C15ull);
	z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
	z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
	z = z ^ (z >> 31);
	return (double)(z >> 11) * (1.0 / 9007199254740992.0);
}

static double distance(double const *a, double const *b)
{
	double total = 0.0, d;
	uint32_t i;
	for (i = 0; i < dimensions; i++)
	{
		d = a[i] - b[i];
		total = total + d * d;
	}
	return total;
}

/* each block's nearest entry (ties to the lower), and its distance */
static void nearest(double const *c, uint32_t *assignment, double *gap)
{
	uint32_t i, e, k;
	for (i = 0; i < count; i++)
	{
		double const *v = x + (size_t)i * dimensions;
		double best = 0.0;
		uint32_t found = 0;
		for (e = 0; e < entries; e++)
		{
			double const *centre = c + (size_t)e * dimensions;
			double total = 0.0, d;
			for (k = 0; k < dimensions; k++)
			{
				d = v[k] - centre[k];
				total = total + d * d;
				if (e && total >= best)
					break;
			}
			if (!e || total < best)
			{
				best = total;
				found = e;
			}
		}
		assignment[i] = found;
		if (gap)
			gap[i] = best;
	}
}

/* each entry the weighted mean of its blocks; 0 for an entry no block takes */
static int means(double *c, uint32_t const *assignment, unsigned char *live)
{
	double *totals = calloc(entries, sizeof(double)), *sums = calloc((size_t)entries * dimensions, sizeof(double));
	uint32_t i, k, e;
	int all = 1;
	for (i = 0; i < count; i++)
	{
		double const *v = x + (size_t)i * dimensions;
		double *s = sums + (size_t)assignment[i] * dimensions;
		totals[assignment[i]] = totals[assignment[i]] + w[i];
		for (k = 0; k < dimensions; k++)
			s[k] = s[k] + v[k] * w[i];
	}
	for (e = 0; e < entries; e++)
	{
		live[e] = totals[e] > 0.0;
		if (!live[e])
		{
			all = 0;
			continue;
		}
		for (k = 0; k < dimensions; k++)
			c[(size_t)e * dimensions + k] = sums[(size_t)e * dimensions + k] / totals[e];
	}
	free(totals);
	free(sums);
	return all;
}

static double *sort_key;

static int worst_first(void const *a, void const *b)
{
	uint32_t i = *(uint32_t const *)a, j = *(uint32_t const *)b;
	if (sort_key[i] != sort_key[j])
		return sort_key[i] > sort_key[j] ? -1 : 1;
	return i < j ? -1 : i > j;
}

/* ---------- the format (pvr.py's pack, unpack; vq.py's _round_entry) */

static unsigned round_bits(unsigned value, unsigned bits)
{
	unsigned top = (1u << bits) - 1;
	return (value * top + 127) / 255;
}

static unsigned e5(unsigned v)
{
	return v << 3 | v >> 2;
}

/* Python's round(): half to even */
static int round_even(double v)
{
	double r = floor(v), d = v - r;
	if (d > 0.5 || (d == 0.5 && ((long)r & 1)))
		r = r + 1.0;
	return (int)r;
}

/* an entry's four packed texels from its centroid, and their decoded vector */
static void round_entry(double const *centroid, unsigned *packed, double *decoded)
{
	unsigned stride = format == 1 ? 3 : 4, t, k;
	for (t = 0; t < 4; t++)
	{
		unsigned values[4], a, r, g, b, value, word;
		for (k = 0; k < stride; k++)
		{
			int v = round_even(centroid[t * stride + k]);
			values[k] = (unsigned)(v < 0 ? 0 : v > 255 ? 255 : v);
		}
		if (format == 0)
		{
			a = centroid[t * stride] >= ALPHA_WEIGHT / 2.0 ? 255 : 0;
			r = values[1], g = values[2], b = values[3];
			value = (a >= 128 ? 0x8000u : 0) | round_bits(r, 5) << 10 | round_bits(g, 5) << 5 | round_bits(b, 5);
			word = (value & 0x8000 ? 0xFF000000u : 0) | e5(value >> 10 & 31) << 16 | e5(value >> 5 & 31) << 8 |
				e5(value & 31);
			decoded[t * 4] = word >> 24 >= 128 ? ALPHA_WEIGHT : 0;
			decoded[t * 4 + 1] = word >> 16 & 255;
			decoded[t * 4 + 2] = word >> 8 & 255;
			decoded[t * 4 + 3] = word & 255;
		}
		else if (format == 1)
		{
			r = values[0], g = values[1], b = values[2];
			value = round_bits(r, 5) << 11 | round_bits(g, 6) << 5 | round_bits(b, 5);
			decoded[t * 3] = e5(value >> 11);
			decoded[t * 3 + 1] = (value >> 5 & 63) << 2 | (value >> 9 & 3);
			decoded[t * 3 + 2] = e5(value & 31);
		}
		else
		{
			a = values[0], r = values[1], g = values[2], b = values[3];
			value = round_bits(a, 4) << 12 | round_bits(r, 4) << 8 | round_bits(g, 4) << 4 | round_bits(b, 4);
			decoded[t * 4] = (value >> 12) * 0x11;
			decoded[t * 4 + 1] = (value >> 8 & 15) * 0x11;
			decoded[t * 4 + 2] = (value >> 4 & 15) * 0x11;
			decoded[t * 4 + 3] = (value & 15) * 0x11;
		}
		packed[t] = value;
	}
}

static int nearest_main(void)
{
	uint32_t n, d, e, i, k, j;
	uint16_t *blocks, *table;
	n = read_u32();
	d = read_u32();
	e = read_u32();
	if (!n || !d || d > MAX_DIMENSIONS || !e)
		fail("the input's header");
	blocks = malloc((size_t)n * d * sizeof(uint16_t));
	table = malloc((size_t)e * d * sizeof(uint16_t));
	for (i = 0; i < n * d + e * d; i++)
	{
		unsigned char b[2];
		if (fread(b, 1, 2, stdin) != 2)
			fail("the input is short");
		if (i < n * d)
			blocks[i] = (uint16_t)(b[0] | b[1] << 8);
		else
			table[i - n * d] = (uint16_t)(b[0] | b[1] << 8);
	}
	for (i = 0; i < n; i++)
	{
		uint16_t const *v = blocks + (size_t)i * d;
		uint64_t best = 0;
		uint32_t found = 0;
		for (j = 0; j < e; j++)
		{
			uint16_t const *c = table + (size_t)j * d;
			uint64_t total = 0;
			for (k = 0; k < d; k++)
			{
				int64_t diff = (int64_t)v[k] - (int64_t)c[k];
				total += (uint64_t)(diff * diff);
			}
			if (!j || total < best)
			{
				best = total;
				found = j;
			}
		}
		write_u16(found);
	}
	fflush(stdout);
	return 0;
}

int main(int argc, char **argv)
{
#ifdef _WIN32
	/* port: stdin and stdout carry binary data; the text mode of Windows turns 0x0A into 0x0D 0x0A and stops at 0x1A */
	_setmode(_fileno(stdin), _O_BINARY);
	_setmode(_fileno(stdout), _O_BINARY);
#endif
	if (argc > 1 && !strcmp(argv[1], "nearest"))
		return nearest_main();
	uint32_t i, k, e, pass, *assignment, *order, *renumber, used = 0;
	double *c, *gap, *decoded, total;
	unsigned *packed;
	unsigned char *live;
	format = read_u32();
	count = read_u32();
	dimensions = read_u32();
	entries = read_u32();
	passes = read_u32();
	refits = read_u32();
	state = read_u32();
	state = state | (uint64_t)read_u32() << 32;
	if (format > 2 || !count || dimensions != (format == 1 ? 12u : 16u) || !entries || entries > 256 || count <= entries)
		fail("the input's header");
	x = malloc((size_t)count * dimensions * sizeof(double));
	w = malloc((size_t)count * sizeof(double));
	for (i = 0; i < count * dimensions; i++)
	{
		unsigned char b[2];
		if (fread(b, 1, 2, stdin) != 2)
			fail("the input is short");
		x[i] = (double)(b[0] | b[1] << 8);
	}
	for (i = 0; i < count; i++)
		w[i] = (double)read_u32();
	c = malloc((size_t)entries * dimensions * sizeof(double));
	gap = malloc((size_t)count * sizeof(double));
	assignment = malloc((size_t)count * sizeof(uint32_t));
	order = malloc((size_t)count * sizeof(uint32_t));
	live = malloc(entries);
	decoded = malloc((size_t)entries * dimensions * sizeof(double));
	packed = malloc((size_t)entries * 4 * sizeof(unsigned));
	renumber = malloc((size_t)entries * sizeof(uint32_t));

	/* (the start: k-means++, each next centre drawn by its weight times its squared distance to the nearest so far) */
	total = 0.0;
	for (i = 0; i < count; i++)
		total = total + w[i];
	{
		double r = next_random() * total, run = 0.0;
		uint32_t pick = count - 1;
		for (i = 0; i < count; i++)
		{
			run = run + w[i];
			if (r < run)
			{
				pick = i;
				break;
			}
		}
		memcpy(c, x + (size_t)pick * dimensions, dimensions * sizeof(double));
		for (i = 0; i < count; i++)
			gap[i] = distance(x + (size_t)i * dimensions, c);
	}
	for (e = 1; e < entries; e++)
	{
		double r, run = 0.0;
		uint32_t pick = count - 1;
		total = 0.0;
		for (i = 0; i < count; i++)
			total = total + gap[i] * w[i];
		if (total > 0.0)
		{
			r = next_random() * total;
			for (i = 0; i < count; i++)
			{
				run = run + gap[i] * w[i];
				if (r < run)
				{
					pick = i;
					break;
				}
			}
		}
		else
		{
			pick = (uint32_t)(next_random() * count);
		}
		memcpy(c + (size_t)e * dimensions, x + (size_t)pick * dimensions, dimensions * sizeof(double));
		for (i = 0; i < count; i++)
		{
			double d = distance(x + (size_t)i * dimensions, c + (size_t)e * dimensions);
			if (d < gap[i])
				gap[i] = d;
		}
	}

	/* (Lloyd's passes; an entry no block takes gets the block the worst fit, worst first) */
	for (pass = 0; pass < passes; pass++)
	{
		nearest(c, assignment, gap);
		if (!means(c, assignment, live))
		{
			uint32_t next = 0;
			for (i = 0; i < count; i++)
			{
				order[i] = i;
				gap[i] = distance(x + (size_t)i * dimensions, c + (size_t)assignment[i] * dimensions) * w[i];
			}
			sort_key = gap;
			qsort(order, count, sizeof(uint32_t), worst_first);
			for (e = 0; e < entries; e++)
			{
				if (!live[e])
				{
					memcpy(c + (size_t)e * dimensions, x + (size_t)order[next] * dimensions, dimensions * sizeof(double));
					next++;
				}
			}
		}
	}

	/* (the entries rounded to the format, and refitted against the rounding) */
	for (pass = 0; pass <= refits; pass++)
	{
		for (e = 0; e < entries; e++)
			round_entry(c + (size_t)e * dimensions, packed + (size_t)e * 4, decoded + (size_t)e * dimensions);
		nearest(decoded, assignment, NULL);
		means(c, assignment, live);
	}
	for (e = 0; e < entries; e++)
		round_entry(c + (size_t)e * dimensions, packed + (size_t)e * 4, decoded + (size_t)e * dimensions);
	nearest(decoded, assignment, NULL);

	/* (the entries used, in order of first use) */
	for (e = 0; e < entries; e++)
		renumber[e] = 0xFFFFFFFFu;
	for (i = 0; i < count; i++)
		if (renumber[assignment[i]] == 0xFFFFFFFFu)
			renumber[assignment[i]] = used++;
	write_u32(used);
	for (e = 0; e < entries; e++)
	{
		uint32_t slot;
		for (slot = 0; slot < entries; slot++)
			if (renumber[slot] == e)
				break;
		if (slot == entries)
			break;
		for (k = 0; k < 4; k++)
			write_u16(packed[(size_t)slot * 4 + k]);
	}
	for (i = 0; i < count; i++)
		write_u16(renumber[assignment[i]]);
	fflush(stdout);
	return 0;
}

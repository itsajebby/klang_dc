/* The AICA's 4-bit Yamaha ADPCM, convert_map/aica_adpcm.py's encode, encode_trellis and decode in C (phase BLD: the
sounds were the builder's largest step left, 3 min of a map's CPU in plain Python). Integers only: the same nibbles as
the Python on every system, proved permutation by permutation (aica_adpcm.py keeps the Python as the reference). A
shared library, loaded by ctypes (convert_map/host_tool.py). */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static const int QUANT_FACTORS[8] = { 0x0E6, 0x0E6, 0x0E6, 0x0E6, 0x133, 0x199, 0x200, 0x266 };
enum { QUANT_MINIMUM = 127, QUANT_MAXIMUM = 24576 };

static int clamp16(long value)
{
	return value < -32768 ? -32768 : value > 32767 ? 32767 : (int)value;
}

static int next_quant(int quant, int factor)
{
	long q = ((long)quant * factor) >> 8;
	return q < QUANT_MINIMUM ? QUANT_MINIMUM : q > QUANT_MAXIMUM ? QUANT_MAXIMUM : (int)q;
}

/* the candidates (nibble, sample, quant after): the magnitudes nearest target, and the smallest step the other way */
static int candidates(int target, int previous, int quant, int *nibble, int *value, int *following)
{
	long difference = (long)target - previous, distance, t;
	int negative = difference < 0, magnitude, count = 0, k;
	int list[4][2];
	distance = negative ? -difference : difference;
	t = ((distance << 3) / quant) - 1;
	magnitude = t < 0 ? -1 : (int)(t >> 1);
	magnitude = magnitude < 0 ? 0 : magnitude > 7 ? 7 : magnitude;
	list[0][0] = magnitude - 1, list[0][1] = negative;
	list[1][0] = magnitude, list[1][1] = negative;
	list[2][0] = magnitude + 1, list[2][1] = negative;
	list[3][0] = 0, list[3][1] = !negative;
	for (k = 0; k < 4; k++)
	{
		int candidate = list[k][0], sign = list[k][1];
		long step;
		if (candidate < 0 || candidate > 7)
			continue;
		step = ((long)quant * (2 * candidate + 1)) >> 3;
		if (step > 0x7FFF)
			step = 0x7FFF;
		nibble[count] = candidate | (sign ? 8 : 0);
		value[count] = clamp16(sign ? previous - step : previous + step);
		following[count] = next_quant(quant, QUANT_FACTORS[candidate]);
		count++;
	}
	return count;
}

static void pack(const uint8_t *nibbles, long count, uint8_t *data)
{
	long index;
	memset(data, 0, (size_t)((count + 1) >> 1));
	for (index = 0; index < count; index++)
		data[index >> 1] |= (uint8_t)(nibbles[index] << ((index & 1) << 2));
}

/* each sample's nibble the one whose decode is nearest it (the first of equals) */
void aica_encode(const int16_t *samples, long count, int previous, int quant, uint8_t *data)
{
	uint8_t *nibbles = malloc((size_t)count + 1);
	long index;
	for (index = 0; index < count; index++)
	{
		int nibble[4], value[4], following[4], n, k, best = -1;
		long best_error = 0;
		n = candidates(samples[index], previous, quant, nibble, value, following);
		for (k = 0; k < n; k++)
		{
			long error = (long)value[k] - samples[index];
			if (error < 0)
				error = -error;
			if (best < 0 || error < best_error)
				best = k, best_error = error;
		}
		nibbles[index] = (uint8_t)nibble[best];
		previous = value[best];
		quant = following[best];
	}
	pack(nibbles, count, data);
	free(nibbles);
}

struct path { int64_t error; int value, quant, parent, nibble; };

static int path_less(const struct path *a, const struct path *b)
{
	if (a->error != b->error)
		return a->error < b->error;
	if (a->value != b->value)
		return a->value < b->value;
	if (a->quant != b->quant)
		return a->quant < b->quant;
	if (a->parent != b->parent)
		return a->parent < b->parent;
	return a->nibble < b->nibble;
}

/* the trellis: the survivors paths of least squared error so far (Python's: expanded in order, the first of equal
error kept a (sample, quant), sorted by (error, sample, quant, parent, nibble)) */
int aica_encode_trellis(const int16_t *samples, long count, int previous, int quant, int survivors, uint8_t *data)
{
	struct path paths[64], expanded[256];
	int path_count = 1, k;
	uint8_t *history = malloc((size_t)count * (size_t)survivors * 2 + 2), *nibbles = malloc((size_t)count + 1);
	long index;
	if (!history || !nibbles || survivors > 64 || survivors < 1)
		return -1;
	paths[0].error = 0, paths[0].value = previous, paths[0].quant = quant, paths[0].parent = -1, paths[0].nibble = 0;
	for (index = 0; index < count; index++)
	{
		int target = samples[index], expanded_count = 0, parent, i, j;
		for (parent = 0; parent < path_count; parent++)
		{
			int nibble[4], value[4], following[4], n;
			n = candidates(target, paths[parent].value, paths[parent].quant, nibble, value, following);
			for (k = 0; k < n; k++)
			{
				int64_t d = (int64_t)value[k] - target, total = paths[parent].error + d * d;
				for (i = 0; i < expanded_count; i++)
					if (expanded[i].value == value[k] && expanded[i].quant == following[k])
						break;
				if (i == expanded_count)
				{
					expanded_count++;
				}
				else if (!(total < expanded[i].error))
					continue;
				expanded[i].error = total, expanded[i].value = value[k], expanded[i].quant = following[k];
				expanded[i].parent = parent, expanded[i].nibble = nibble[k];
			}
		}
		/* (insertion sort: at most 32) */
		for (i = 1; i < expanded_count; i++)
		{
			struct path item = expanded[i];
			for (j = i; j > 0 && path_less(&item, &expanded[j - 1]); j--)
				expanded[j] = expanded[j - 1];
			expanded[j] = item;
		}
		path_count = expanded_count < survivors ? expanded_count : survivors;
		for (i = 0; i < path_count; i++)
		{
			paths[i] = expanded[i];
			history[((size_t)index * survivors + i) * 2] = (uint8_t)paths[i].parent;
			history[((size_t)index * survivors + i) * 2 + 1] = (uint8_t)paths[i].nibble;
		}
	}
	{
		int survivor = 0;
		for (index = count - 1; index >= 0; index--)
		{
			int parent = history[((size_t)index * survivors + survivor) * 2];
			nibbles[index] = history[((size_t)index * survivors + survivor) * 2 + 1];
			survivor = parent;
		}
	}
	pack(nibbles, count, data);
	free(history);
	free(nibbles);
	return 0;
}

/* frames nibbles of data from (previous, quant): the samples, the end state, and the state before every
seek_interval-th sample (seeks: room for frames / seek_interval + 1 pairs); the number of seek states */
long aica_decode(const uint8_t *data, long frames, int previous, int quant, long seek_interval, int16_t *out,
	int *end, int *seeks)
{
	long index, seek_count = 0;
	for (index = 0; index < frames; index++)
	{
		int nibble, magnitude;
		long step;
		if (seek_interval && index % seek_interval == 0)
		{
			seeks[seek_count * 2] = previous;
			seeks[seek_count * 2 + 1] = quant;
			seek_count++;
		}
		nibble = (data[index >> 1] >> ((index & 1) << 2)) & 0xF;
		magnitude = nibble & 7;
		step = ((long)quant * (2 * magnitude + 1)) >> 3;
		if (step > 0x7FFF)
			step = 0x7FFF;
		previous = clamp16(nibble & 8 ? previous - step : previous + step);
		quant = next_quant(quant, QUANT_FACTORS[magnitude]);
		out[index] = (int16_t)previous;
	}
	end[0] = previous;
	end[1] = quant;
	return seek_count;
}

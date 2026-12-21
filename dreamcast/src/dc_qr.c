/*
DC_QR.C

A QR code encoder (dc_qr.h): byte mode, level M, versions 1 to 13, as
ISO/IEC 18004 lays a code out. The construction follows Project Nayuki's
QR Code generator (MIT), simplified to what the bench line needs: the
data's codewords, Reed-Solomon's over GF(256) by blocks, interleaved; the
function patterns (finders, timing, alignment, format and version
information); the codewords placed in the zigzag; and of the eight masks
the one with the lowest penalty.
*/

#include "dc_qr.h"

#include <stdlib.h>
#include <string.h>

/* level M, by version (1 to 13) */
static const unsigned char ec_codewords_per_block[DC_QR_MAXIMUM_VERSION] = { 10, 16, 26, 18, 24, 16, 18, 22, 22, 26, 30, 22, 22 };
static const unsigned char block_count[DC_QR_MAXIMUM_VERSION] = { 1, 1, 1, 2, 2, 4, 4, 4, 5, 5, 5, 8, 9 };
static const unsigned short total_codewords[DC_QR_MAXIMUM_VERSION] = { 26, 44, 70, 100, 134, 172, 196, 242, 292, 346, 404, 466, 532 };
static const unsigned char alignment_positions[DC_QR_MAXIMUM_VERSION][3] =
{
	{ 0 }, { 6, 18 }, { 6, 22 }, { 6, 26 }, { 6, 30 }, { 6, 34 }, { 6, 22, 38 }, { 6, 24, 42 }, { 6, 26, 46 },
	{ 6, 28, 50 }, { 6, 30, 54 }, { 6, 32, 58 }, { 6, 34, 62 },
};
static const unsigned char alignment_count[DC_QR_MAXIMUM_VERSION] = { 0, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3 };

#define MAXIMUM_CODEWORDS 532
#define MAXIMUM_EC 30
#define MAXIMUM_BLOCKS 9

/* (its tables and the function map from the heap, at the first code: the
image has little room, and only a perf overlay build makes codes) */
static struct
{
	int size;
	unsigned char *modules;
	/* the function patterns' modules, which data and masks leave alone */
	unsigned char *function;
	unsigned char *exp, *log;
} qr;

/* ---------- GF(256), the polynomial 0x11D */

#if defined(HALO_DC_BUG_REPORT)
/* port (phase BR1, build.py --bug-report): the tables in the caller's workspace (DC_QR_WORKSPACE bytes), made again
for each code: the crash screen hands over memory the dead game no longer needs, a report its own for the moment */
static int field_initialize(unsigned char *workspace)
{
	int value = 1, index;

	qr.exp = workspace;
#else
static int field_initialize(void)
{
	int value = 1, index;

	qr.exp = malloc(512 + 256 + DC_QR_MAXIMUM_SIZE * DC_QR_MAXIMUM_SIZE);
#endif
	if (!qr.exp)
		return 0;
	qr.log = qr.exp + 512;
	qr.function = qr.log + 256;

	for (index = 0; index < 255; index++)
	{
		qr.exp[index] = (unsigned char)value;
		qr.log[value] = (unsigned char)index;
		value <<= 1;
		if (value & 0x100)
			value ^= 0x11d;
	}
	for (index = 255; index < 512; index++)
		qr.exp[index] = qr.exp[index - 255];
	return 1;
}

static unsigned char field_multiply(unsigned char a, unsigned char b)
{
	return a && b ? qr.exp[qr.log[a] + qr.log[b]] : 0;
}

/* the error-correction codewords of length data codewords: the remainder
of the data over the generator of degree degree */
static void reed_solomon(const unsigned char *data, int length, int degree, unsigned char *out)
{
	unsigned char generator[MAXIMUM_EC];
	unsigned char root = 1;
	int index, term;

	memset(generator, 0, sizeof(generator));
	generator[degree - 1] = 1;
	for (index = 0; index < degree; index++)
	{
		for (term = 0; term < degree; term++)
		{
			generator[term] = field_multiply(generator[term], root);
			if (term + 1 < degree)
				generator[term] ^= generator[term + 1];
		}
		root = field_multiply(root, 0x02);
	}
	memset(out, 0, degree);
	for (index = 0; index < length; index++)
	{
		unsigned char factor = data[index] ^ out[0];

		memmove(out, out + 1, degree - 1);
		out[degree - 1] = 0;
		for (term = 0; term < degree; term++)
			out[term] ^= field_multiply(generator[term], factor);
	}
}

/* ---------- the matrix */

static void module_set(int x, int y, int dark)
{
	qr.modules[y * qr.size + x] = (unsigned char)(dark != 0);
	qr.function[y * qr.size + x] = 1;
}

static void finder_draw(int cx, int cy)
{
	int dx, dy;

	for (dy = -4; dy <= 4; dy++)
	{
		for (dx = -4; dx <= 4; dx++)
		{
			int x = cx + dx, y = cy + dy;
			int distance = abs(dx) > abs(dy) ? abs(dx) : abs(dy);

			if (x >= 0 && x < qr.size && y >= 0 && y < qr.size)
				module_set(x, y, distance != 2 && distance != 4);
		}
	}
}

static void alignment_draw(int cx, int cy)
{
	int dx, dy;

	for (dy = -2; dy <= 2; dy++)
		for (dx = -2; dx <= 2; dx++)
			module_set(cx + dx, cy + dy, (abs(dx) > abs(dy) ? abs(dx) : abs(dy)) != 1);
}

/* the format information: level M (00) and the mask, BCH-coded, twice */
static void format_draw(int mask)
{
	int data = (0 << 3) | mask, remainder = data, bits, index;

	for (index = 0; index < 10; index++)
		remainder = (remainder << 1) ^ ((remainder >> 9) * 0x537);
	bits = ((data << 10) | remainder) ^ 0x5412;
	for (index = 0; index <= 5; index++)
		module_set(8, index, (bits >> index) & 1);
	module_set(8, 7, (bits >> 6) & 1);
	module_set(8, 8, (bits >> 7) & 1);
	module_set(7, 8, (bits >> 8) & 1);
	for (index = 9; index < 15; index++)
		module_set(14 - index, 8, (bits >> index) & 1);
	for (index = 0; index < 8; index++)
		module_set(qr.size - 1 - index, 8, (bits >> index) & 1);
	for (index = 8; index < 15; index++)
		module_set(8, qr.size - 15 + index, (bits >> index) & 1);
	module_set(8, qr.size - 8, 1); /* (the dark module) */
}

/* the version information, versions 7 and up: BCH-coded, twice */
static void version_draw(int version)
{
	long remainder = version, bits;
	int index;

	if (version < 7)
		return;
	for (index = 0; index < 12; index++)
		remainder = (remainder << 1) ^ ((remainder >> 11) * 0x1f25);
	bits = ((long)version << 12) | remainder;
	for (index = 0; index < 18; index++)
	{
		int dark = (int)((bits >> index) & 1);
		int a = qr.size - 11 + index % 3, b = index / 3;

		module_set(a, b, dark);
		module_set(b, a, dark);
	}
}

static void function_patterns_draw(int version)
{
	int index, row, column, count = alignment_count[version - 1];

	for (index = 0; index < qr.size; index++)
	{
		module_set(6, index, index % 2 == 0);
		module_set(index, 6, index % 2 == 0);
	}
	finder_draw(3, 3);
	finder_draw(qr.size - 4, 3);
	finder_draw(3, qr.size - 4);
	for (row = 0; row < count; row++)
	{
		for (column = 0; column < count; column++)
		{
			/* (not over the finders) */
			if ((row == 0 && column == 0) || (row == 0 && column == count - 1) || (row == count - 1 && column == 0))
				continue;
			alignment_draw(alignment_positions[version - 1][column], alignment_positions[version - 1][row]);
		}
	}
	format_draw(0);
	version_draw(version);
}

/* the codewords' bits in the zigzag, two columns at a time from the right,
up and down in turn, past the vertical timing pattern */
static void codewords_place(const unsigned char *codewords, int count)
{
	int bit = 0, right, vertical, offset;

	for (right = qr.size - 1; right >= 1; right -= 2)
	{
		if (right == 6)
			right = 5;
		for (vertical = 0; vertical < qr.size; vertical++)
		{
			for (offset = 0; offset < 2; offset++)
			{
				int x = right - offset;
				int upward = ((right + 1) & 2) == 0;
				int y = upward ? qr.size - 1 - vertical : vertical;

				if (!qr.function[y * qr.size + x] && bit < count * 8)
				{
					qr.modules[y * qr.size + x] = (codewords[bit >> 3] >> (7 - (bit & 7))) & 1;
					bit++;
				}
			}
		}
	}
}

static int mask_applies(int mask, int x, int y)
{
	switch (mask)
	{
	case 0: return (x + y) % 2 == 0;
	case 1: return y % 2 == 0;
	case 2: return x % 3 == 0;
	case 3: return (x + y) % 3 == 0;
	case 4: return (x / 3 + y / 2) % 2 == 0;
	case 5: return x * y % 2 + x * y % 3 == 0;
	case 6: return (x * y % 2 + x * y % 3) % 2 == 0;
	default: return ((x + y) % 2 + x * y % 3) % 2 == 0;
	}
}

static void mask_apply(int mask)
{
	int x, y;

	for (y = 0; y < qr.size; y++)
		for (x = 0; x < qr.size; x++)
			if (!qr.function[y * qr.size + x] && mask_applies(mask, x, y))
				qr.modules[y * qr.size + x] ^= 1;
}

/* the standard's penalty: runs of five or more, 2x2 blocks, finder-like
patterns, and the dark share's distance from half */
static long penalty(void)
{
	static const unsigned char pattern[2][11] =
	{
		{ 1, 0, 1, 1, 1, 0, 1, 0, 0, 0, 0 },
		{ 0, 0, 0, 0, 1, 0, 1, 1, 1, 0, 1 },
	};
	const unsigned char *m = qr.modules;
	int n = qr.size, x, y, axis, which, dark = 0;
	long result = 0;

	for (axis = 0; axis < 2; axis++)
	{
		for (y = 0; y < n; y++)
		{
			int run = 1;

			for (x = 1; x <= n; x++)
			{
				int here = x < n ? (axis ? m[x * n + y] : m[y * n + x]) : -1;
				int before = axis ? m[(x - 1) * n + y] : m[y * n + x - 1];

				if (here == before)
					run++;
				else
				{
					if (run >= 5)
						result += 3 + (run - 5);
					run = 1;
				}
			}
			for (x = 0; x + 11 <= n; x++)
			{
				for (which = 0; which < 2; which++)
				{
					int index;

					for (index = 0; index < 11; index++)
						if ((axis ? m[(x + index) * n + y] : m[y * n + x + index]) != pattern[which][index])
							break;
					if (index == 11)
						result += 40;
				}
			}
		}
	}
	for (y = 0; y + 1 < n; y++)
		for (x = 0; x + 1 < n; x++)
		{
			int value = m[y * n + x];

			if (value == m[y * n + x + 1] && value == m[(y + 1) * n + x] && value == m[(y + 1) * n + x + 1])
				result += 3;
		}
	for (y = 0; y < n * n; y++)
		dark += m[y];
	result += (long)((abs(dark * 20 - n * n * 10) + n * n - 1) / (n * n) - 1) * 10;
	return result;
}

#if defined(HALO_DC_BUG_REPORT)
/* port (phase BR1): the alphanumeric mode's value of a character (ISO/IEC 18004's 45), or -1 */
static int alphanumeric_value(char c)
{
	static const char set[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ $%*+-./:";
	const char *at = c ? strchr(set, c) : NULL;

	return at ? (int)(at - set) : -1;
}

int dc_qr_encode(const char *text, int length, unsigned char modules[DC_QR_MAXIMUM_SIZE * DC_QR_MAXIMUM_SIZE],
	int *size)
{
	static unsigned char *workspace;

	if (!workspace)
		workspace = malloc(DC_QR_WORKSPACE);
	return workspace ? dc_qr_encode_into(text, length, workspace, modules, size) : 0;
}

int dc_qr_encode_into(const char *text, int length, unsigned char *workspace,
	unsigned char modules[DC_QR_MAXIMUM_SIZE * DC_QR_MAXIMUM_SIZE], int *size)
#else
int dc_qr_encode(const char *text, int length, unsigned char modules[DC_QR_MAXIMUM_SIZE * DC_QR_MAXIMUM_SIZE],
	int *size)
#endif
{
	unsigned char data[MAXIMUM_CODEWORDS], interleaved[MAXIMUM_CODEWORDS];
	unsigned char ec[MAXIMUM_BLOCKS][MAXIMUM_EC];
	int version, data_codewords = 0, count_bits = 8, bits = 0, index, block, blocks, ec_count, short_length;
	int long_blocks, start[MAXIMUM_BLOCKS], lengths[MAXIMUM_BLOCKS], at, mask, best_mask = 0;
	long best = -1;
#if defined(HALO_DC_BUG_REPORT)
	/* (the alphanumeric mode when every character is in its set: 5.5 bits a character against 8) */
	int alphanumeric = length > 0;

	for (index = 0; index < length && alphanumeric; index++)
		alphanumeric = alphanumeric_value(text[index]) >= 0;
	if (!field_initialize(workspace))
		return 0;
	for (version = 1; version <= DC_QR_MAXIMUM_VERSION; version++)
	{
		data_codewords = total_codewords[version - 1] - ec_codewords_per_block[version - 1] * block_count[version - 1];
		count_bits = alphanumeric ? (version < 10 ? 9 : 11) : (version < 10 ? 8 : 16);
		if (4 + count_bits + (alphanumeric ? 11 * (length / 2) + 6 * (length % 2) : 8 * length) <= data_codewords * 8)
			break;
	}
#else
	if (!qr.exp && !field_initialize())
		return 0;
	for (version = 1; version <= DC_QR_MAXIMUM_VERSION; version++)
	{
		data_codewords = total_codewords[version - 1] - ec_codewords_per_block[version - 1] * block_count[version - 1];
		count_bits = version < 10 ? 8 : 16;
		if (4 + count_bits + 8 * length <= data_codewords * 8)
			break;
	}
#endif
	if (version > DC_QR_MAXIMUM_VERSION || length < 0)
		return 0;

	/* the data: byte mode (0100), the count, the bytes, the terminator, and
	the padding to the capacity */
	memset(data, 0, sizeof(data));
#define APPEND(value, width) \
	do { int bit_; for (bit_ = (width) - 1; bit_ >= 0; bit_--, bits++) \
		if (((value) >> bit_) & 1) data[bits >> 3] |= (unsigned char)(0x80 >> (bits & 7)); } while (0)
#if defined(HALO_DC_BUG_REPORT)
	APPEND(alphanumeric ? 2 : 4, 4);
	APPEND(length, count_bits);
	if (alphanumeric)
	{
		for (index = 0; index + 1 < length; index += 2)
			APPEND(alphanumeric_value(text[index]) * 45 + alphanumeric_value(text[index + 1]), 11);
		if (length & 1)
			APPEND(alphanumeric_value(text[length - 1]), 6);
	}
	else
	{
		for (index = 0; index < length; index++)
			APPEND((unsigned char)text[index], 8);
	}
#else
	APPEND(4, 4);
	APPEND(length, count_bits);
	for (index = 0; index < length; index++)
		APPEND((unsigned char)text[index], 8);
#endif
#undef APPEND
	bits += data_codewords * 8 - bits < 4 ? data_codewords * 8 - bits : 4;
	bits = (bits + 7) & ~7;
	for (index = bits / 8; index < data_codewords; index++)
		data[index] = (index - bits / 8) % 2 ? 0x11 : 0xec;

	/* the blocks' error correction, and the codewords interleaved */
	blocks = block_count[version - 1];
	ec_count = ec_codewords_per_block[version - 1];
	short_length = data_codewords / blocks;
	long_blocks = data_codewords % blocks;
	for (block = 0, at = 0; block < blocks; block++)
	{
		start[block] = at;
		lengths[block] = short_length + (block >= blocks - long_blocks);
		reed_solomon(data + at, lengths[block], ec_count, ec[block]);
		at += lengths[block];
	}
	at = 0;
	for (index = 0; index <= short_length; index++)
		for (block = 0; block < blocks; block++)
			if (index < lengths[block])
				interleaved[at++] = data[start[block] + index];
	for (index = 0; index < ec_count; index++)
		for (block = 0; block < blocks; block++)
			interleaved[at++] = ec[block][index];

	/* the matrix, and the mask with the least penalty */
	qr.size = 17 + 4 * version;
	qr.modules = modules;
	memset(modules, 0, (size_t)qr.size * qr.size);
	memset(qr.function, 0, (size_t)qr.size * qr.size);
	function_patterns_draw(version);
	codewords_place(interleaved, at);
	for (mask = 0; mask < 8; mask++)
	{
		long score;

		mask_apply(mask);
		format_draw(mask);
		score = penalty();
		if (best < 0 || score < best)
		{
			best = score;
			best_mask = mask;
		}
		mask_apply(mask);
	}
	mask_apply(best_mask);
	format_draw(best_mask);
	*size = qr.size;
	return version;
}

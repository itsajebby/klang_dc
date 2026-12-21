/*
DATA.H

header included in hcex build.
*/

#ifndef __DATA_H
#define __DATA_H
#pragma once

/* ---------- headers */

/* port: (its own types first: build.py force-includes an overlaid header
in the units beside it, before their cseries.h) */
#include "cseries.h"
#include "tag_files.h"

/* ---------- constants */

/* ---------- macros */

/* ---------- structures */

struct data_array
{
	char name[TAG_STRING_LENGTH+1];
	short maximum_count;
	short size;
	boolean valid;
	boolean identifier_zero_invalid;
	unsigned long signature;
	short first_free_absolute_index;
	short count;
	short actual_count;
	short next_identifier;
	void *data;
};

struct datum_header
{
	short identifier;
};

struct data_iterator
{
	struct data_array *data;
	short absolute_index;
	short pad;
	long datum_index;
	unsigned long signature;
};

typedef char data_iterator_size_assert[
	sizeof(struct data_iterator) == 0x10 ? 1 : -1];

/* ---------- prototypes/DATA.C */

long data_allocation_size(short maximum_count, short size);
void data_initialize(struct data_array *data, const char *name, short maximum_count, short size);
void *datum_try_and_get(struct data_array *data, long index);
void data_verify(struct data_array *data);
void *datum_get(struct data_array *data, long index);
struct data_array *data_new(const char *name, short maximum_count, short size);
void data_dispose(struct data_array *data);
void data_make_invalid(struct data_array *data);
long datum_new_at_index(struct data_array *data, long index);
long datum_new(struct data_array *data);
void datum_delete(struct data_array *data, long index);
void data_delete_all(struct data_array *data);
void data_iterator_new(struct data_iterator *iterator, struct data_array *data);
void *data_iterator_next(struct data_iterator *iterator);
long data_next_index(struct data_array *data, long index);
long data_prev_index(struct data_array *data, long index);
void data_compact(struct data_array *data);
void data_make_valid(struct data_array *data);

/* port: datum_get's usual case inline, in every unit but data.c (build.py
gives it HALO_DC_DATA_UNIT): a valid index of a valid array is its datum,
as datum_get finds it; anything else is datum_get's, its checks and its
messages. A call from every unit, thousands a frame, it was 3% of a
Dreamcast frame on bloodgulch (the build has no link-time inlining) */
#if defined(HALO_DREAMCAST) && !defined(HALO_DC_DATA_UNIT)
static __inline__ void *datum_get_inline(struct data_array *data, long index)
{
	short absolute_index = (short)index;
	short identifier = (short)(index >> 16);

	if (data->valid && absolute_index >= 0 && absolute_index < data->count &&
		(identifier || !data->identifier_zero_invalid))
	{
		struct datum_header *header = (struct datum_header *)((char *)data->data + data->size * absolute_index);

		if (header->identifier && (!identifier || identifier == header->identifier))
			return header;
	}
	return (datum_get)(data, index);
}
#define datum_get(data, index) datum_get_inline((data), (index))
#endif


/* ---------- globals */

/* ---------- public code */

#endif // __DATA_H

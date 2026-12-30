/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

VCDIFF.C: see vcdiff.h. Nothing in a delta is believed: every length and place is looked at first */

#include "vcdiff.h"

#include <stdlib.h>
#include <string.h>

enum
{
	PACKED = 1, OWN_TABLE = 2, HAS_TEXT = 4,		/* in the head */
	FROM_SOURCE = 1, FROM_MADE = 2, HAS_SUM = 4,	/* in a piece */
	NONE = 0, ADD, RUN, COPY, NEAR = 4, SAME = 3
};

typedef struct { const uint8_t *at, *end; int bad; } bytes;

typedef struct
{
	uint32_t from, from_size;	/* the part of the source, or of what is made already, that it copies from */
	uint32_t size, sum;
	int kind;
	bytes data, what, where;
} piece;

typedef struct { uint8_t what[2], size[2], mode[2]; } code;

static uint32_t left(const bytes *in) { return (uint32_t)(in->end - in->at); }

static uint8_t byte(bytes *in)
{
	if (in->at < in->end)
		return *in->at++;
	in->bad = 1;
	return 0;
}

/* 7 bits in each byte, the highest first */
static uint32_t number(bytes *in)
{
	uint32_t value = 0;
	uint8_t one;

	do
	{
		one = byte(in);
		if (value >> 25)
			in->bad = 1;
		value = value << 7 | (one & 127);
	}
	while (one & 128 && !in->bad);
	return in->bad ? 0 : value;
}

static bytes cut(bytes *in, uint32_t length)
{
	bytes part = { in->at, in->at, 0 };

	if (length > left(in))
		in->bad = 1;
	else
		part.end = in->at += length;
	return part;
}

static int head(bytes *in)
{
	int flags;

	if (left(in) < 5 || memcmp(in->at, "\xD6\xC3\xC4\0", 4))
		return 0;
	in->at += 4;
	flags = byte(in);
	if (flags & ~HAS_TEXT)
		return 0;
	if (flags & HAS_TEXT)
		cut(in, number(in));
	return !in->bad;
}

static int next_piece(bytes *in, piece *to)
{
	uint32_t data, what, where, i;
	bytes all;

	memset(to, 0, sizeof(*to));
	to->kind = byte(in);
	if (to->kind & ~(FROM_SOURCE | FROM_MADE | HAS_SUM) || (to->kind & 3) == 3)
		return 0;
	if (to->kind & 3)
	{
		to->from_size = number(in);
		to->from = number(in);
	}
	all = cut(in, number(in));
	to->size = number(&all);
	if (byte(&all))
		return 0;
	data = number(&all);
	what = number(&all);
	where = number(&all);
	for (i = 0; to->kind & HAS_SUM && i < 4; i++)
		to->sum = to->sum << 8 | byte(&all);
	to->data = cut(&all, data);
	to->what = cut(&all, what);
	to->where = cut(&all, where);
	return !in->bad && !all.bad && !left(&all);
}

/* how much it makes, 0 if it is no good */
static uint32_t whole_size(const uint8_t *delta, uint32_t length, uint32_t most, int *summed)
{
	bytes in = { delta, delta + length, 0 };
	uint32_t size = 0;
	piece one;

	*summed = 1;
	if (!head(&in))
		return 0;
	while (left(&in))
	{
		if (!next_piece(&in, &one) || one.size > most - size)
			return 0;
		size += one.size;
		*summed &= (one.kind & HAS_SUM) != 0;
	}
	return size;
}

int vcdiff_good(const uint8_t *delta, uint32_t length, uint32_t most)
{
	int summed;

	return whole_size(delta, length, most, &summed) ? 2 - summed : 0;
}

static code *set(code *to, int what, int size, int mode, int then, int then_size, int then_mode)
{
	to->what[0] = (uint8_t)what;
	to->size[0] = (uint8_t)size;
	to->mode[0] = (uint8_t)mode;
	to->what[1] = (uint8_t)then;
	to->size[1] = (uint8_t)then_size;
	to->mode[1] = (uint8_t)then_mode;
	return to + 1;
}

/* the table of the RFC, 5.6 */
static void make_table(code table[256])
{
	code *to = set(table, RUN, 0, 0, NONE, 0, 0);
	int mode, add, copy;

	for (add = 0; add <= 17; add++)
		to = set(to, ADD, add, 0, NONE, 0, 0);
	for (mode = 0; mode < 9; mode++)
	{
		to = set(to, COPY, 0, mode, NONE, 0, 0);
		for (copy = 4; copy <= 18; copy++)
			to = set(to, COPY, copy, mode, NONE, 0, 0);
	}
	for (mode = 0; mode < 9; mode++)
		for (add = 1; add <= 4; add++)
			for (copy = 4; copy <= (mode < 6 ? 6 : 4); copy++)
				to = set(to, ADD, add, 0, COPY, copy, mode);
	for (mode = 0; mode < 9; mode++)
		to = set(to, COPY, 4, mode, ADD, 1, 0);
}

static uint32_t sum_of(const uint8_t *data, uint32_t length)
{
	uint32_t a = 1, b = 0, some;

	while (length)
	{
		some = length < 5552 ? length : 5552;
		length -= some;
		while (some--)
		{
			a += *data++;
			b += a;
		}
		a %= 65521;
		b %= 65521;
	}
	return b << 16 | a;
}

/* one piece, to made. from is what it copies out of */
static int make_piece(const code table[256], piece *one, const uint8_t *from, uint8_t *made)
{
	uint32_t near[NEAR] = { 0 }, at = 0, size, where, here;
	static uint32_t same[SAME * 256];
	const code *now;
	int i, mode, next = 0;

	memset(same, 0, sizeof(same));
	while (left(&one->what))
	{
		now = &table[byte(&one->what)];
		for (i = 0; i < 2 && now->what[i] != NONE; i++)
		{
			size = now->size[i] ? now->size[i] : number(&one->what);
			if (one->what.bad || size > one->size - at)
				return 0;
			if (now->what[i] == ADD)
			{
				if (size > left(&one->data))
					return 0;
				memcpy(made + at, one->data.at, size);
				one->data.at += size;
				at += size;
			}
			else if (now->what[i] == RUN)
			{
				memset(made + at, byte(&one->data), size);
				at += size;
			}
			else
			{
				mode = now->mode[i];
				here = one->from_size + at;
				if (mode >= 2 + NEAR)
					where = same[(mode - 2 - NEAR) * 256 + byte(&one->where)];
				else
				{
					where = number(&one->where);
					if (mode == 1)
						where = here - where;
					else if (mode)
						where += near[mode - 2];
				}
				if (one->where.bad || where >= here)
					return 0;
				near[next] = where;
				next = (next + 1) % NEAR;
				same[where % (SAME * 256)] = where;
				/* (it can go on from the end of the one into the other, and into what it is making just now) */
				if (where < one->from_size && size <= one->from_size - where)
				{
					memcpy(made + at, from + where, size);
					at += size;
				}
				else
					for (; size; size--, where++, at++)
						made[at] = where < one->from_size ? from[where] : made[where - one->from_size];
			}
			if (one->data.bad)
				return 0;
		}
	}
	return at == one->size && !left(&one->data) && !left(&one->where) && (!(one->kind & HAS_SUM) || sum_of(made, at) == one->sum);
}

uint8_t *vcdiff_make(const uint8_t *delta, uint32_t length, const uint8_t *source, uint32_t source_size,
	uint32_t most, int sure, uint32_t *size)
{
	static code table[256];
	bytes in = { delta, delta + length, 0 };
	int summed;
	uint32_t all = whole_size(delta, length, most, &summed), at = 0, there;
	uint8_t *made = all && (summed || sure) ? malloc(all) : 0;
	int good = made && head(&in);
	piece one;

	make_table(table);
	while (good && left(&in))
	{
		good = next_piece(&in, &one);
		there = one.kind & FROM_MADE ? at : source_size;
		good = good && one.from <= there && one.from_size <= there - one.from
			&& make_piece(table, &one, (one.kind & FROM_MADE ? made : source) + one.from, made + at);
		at += good ? one.size : 0;
	}
	if (!good)
	{
		free(made);
		return 0;
	}
	*size = at;
	return made;
}

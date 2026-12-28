/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0 */

#include "unzip.h"
#include <stdlib.h>
#include <string.h>

static uint32_t two(const uint8_t *at) { return at[0] | (uint32_t)at[1] << 8; }
static uint32_t four(const uint8_t *at) { return two(at) | two(at + 2) << 16; }

/* ---------- what is in it: the list is at the end */

int unzip_list(file zip, int (*found)(void *with, const char *name, const unzip_entry *entry), void *with)
{
	uint32_t size = file_size(zip), length = size < 65557 ? size : 65557, at, count, i, name;
	uint8_t *end = malloc(length ? length : 1), *list = 0;
	char text[256];
	unzip_entry one;
	int good = 0;

	if (end && length >= 22 && file_seek(zip, size - length) && file_read(zip, end, length))
	{
		for (at = length - 22; at && memcmp(end + at, "PK\5\6", 4); at--)
			;
		if (!memcmp(end + at, "PK\5\6", 4))
		{
			count = two(end + at + 10);
			length = four(end + at + 12);
			at = four(end + at + 16);
			if (at < size && length <= size - at && length < 4 * 1024 * 1024 && (list = malloc(length + 1)))
				good = file_seek(zip, at) && file_read(zip, list, length);
			for (i = at = 0; good && i < count; i++)
			{
				if (length - at < 46 || memcmp(list + at, "PK\1\2", 4))
					good = 0;
				else
				{
					one.method = (int)two(list + at + 10);
					one.packed = four(list + at + 20);
					one.size = four(list + at + 24);
					name = two(list + at + 28);
					one.at = four(list + at + 42);
					if (name > length - at - 46)
						break;
					if (name < sizeof(text) && !(list[at + 8] & 1) && (one.method == 0 || one.method == 8))
					{
						memcpy(text, list + at + 46, name);
						text[name] = 0;
						if (!found(with, text, &one))
							break;
					}
					name += 46 + two(list + at + 30) + two(list + at + 32);
					if (name > length - at)
						break;
					at += name;
				}
			}
		}
	}
	free(end);
	free(list);
	return good;
}

/* ---------- deflate */

typedef struct
{
	const uint8_t *from, *end;
	uint8_t *to;
	uint32_t out, size, bits;
	int have, broken;
} stream;

typedef struct { uint16_t count[16], symbol[288]; } codes;

static int bit(stream *in, int count)
{
	int value;

	while (in->have < count)
	{
		if (in->from == in->end)
		{
			in->broken = 1;
			return 0;
		}
		in->bits |= (uint32_t)*in->from++ << in->have;
		in->have += 8;
	}
	value = (int)(in->bits & ((1u << count) - 1));
	in->bits >>= count;
	in->have -= count;
	return value;
}

static void make_codes(codes *to, const uint8_t *lengths, int count)
{
	uint16_t next[16];
	int i;

	memset(to, 0, sizeof(*to));
	for (i = 0; i < count; i++)
		to->count[lengths[i]]++;
	to->count[0] = 0;
	next[1] = 0;
	for (i = 1; i < 15; i++)
		next[i + 1] = next[i] + to->count[i];
	for (i = 0; i < count; i++)
		if (lengths[i])
			to->symbol[next[lengths[i]]++] = (uint16_t)i;
}

static int symbol(stream *in, const codes *from)
{
	int code = 0, first = 0, index = 0, length;

	for (length = 1; length < 16 && !in->broken; length++)
	{
		code |= bit(in, 1);
		if (code - first < from->count[length])
			return from->symbol[index + code - first];
		index += from->count[length];
		first = (first + from->count[length]) << 1;
		code <<= 1;
	}
	in->broken = 1;
	return 256;
}

static void block(stream *in, const codes *letters, const codes *backs)
{
	static const uint16_t length_at[] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59,
		67, 83, 99, 115, 131, 163, 195, 227, 258 };
	static const uint8_t length_more[] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4,
		5, 5, 5, 5, 0 };
	static const uint16_t back_at[] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513,
		769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
	int one = 256, length, back;

	while (!in->broken && in->out < in->size && (one = symbol(in, letters)) != 256)
	{
		if (one < 256)
		{
			in->to[in->out++] = (uint8_t)one;
			continue;
		}
		one -= 257;
		if (one >= 29)
			break;
		length = length_at[one] + bit(in, length_more[one]);
		one = symbol(in, backs);
		if (one >= 30)
			break;
		back = back_at[one] + bit(in, one < 4 ? 0 : one / 2 - 1);
		if ((uint32_t)back > in->out)
			break;
		for (; length && in->out < in->size; length--, in->out++)
			in->to[in->out] = in->to[in->out - back];
	}
	/* (left by a break: something that cannot be) */
	if (in->out < in->size && !in->broken && one != 256)
		in->broken = 1;
}

static int own_codes(stream *in, codes *letters, codes *backs)
{
	static const uint8_t order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
	uint8_t lengths[320] = { 0 };
	int count = bit(in, 5) + 257, distances = bit(in, 5) + 1, i, n = bit(in, 4) + 4, one, again;

	if (count > 286 || distances > 30)
		return 0;
	for (i = 0; i < n; i++)
		lengths[order[i]] = (uint8_t)bit(in, 3);
	make_codes(letters, lengths, 19);
	memset(lengths, 0, sizeof(lengths));
	for (i = 0; i < count + distances && !in->broken; )
	{
		one = symbol(in, letters);
		if (one < 16)
		{
			lengths[i++] = (uint8_t)one;
			continue;
		}
		if (one > 18 || (one == 16 && !i))
			return 0;
		again = one == 16 ? 3 + bit(in, 2) : one == 17 ? 3 + bit(in, 3) : 11 + bit(in, 7);
		if (i + again > count + distances)
			return 0;
		for (; again; again--, i++)
			lengths[i] = one == 16 ? lengths[i - 1] : 0;
	}
	make_codes(letters, lengths, count);
	make_codes(backs, lengths + count, distances);
	return !in->broken;
}

static int inflate(const uint8_t *from, uint32_t packed, uint8_t *to, uint32_t size)
{
	static codes letters, backs;
	uint8_t lengths[320];
	stream in = { from, from + packed, to, 0, size, 0, 0, 0 };
	uint32_t length;
	int last = 0, kind;

	while (!last && in.out < size && !in.broken)
	{
		last = bit(&in, 1);
		kind = bit(&in, 2);
		if (kind == 0)
		{
			in.bits = 0;
			in.have = 0;
			if (in.end - in.from < 4)
				return 0;
			length = two(in.from);
			if ((length ^ 0xFFFF) != two(in.from + 2))
				return 0;
			in.from += 4;
			if (length > size - in.out)
				length = size - in.out;
			if (length > (uint32_t)(in.end - in.from))
				return 0;
			memcpy(to + in.out, in.from, length);
			in.from += length;
			in.out += length;
		}
		else if (kind == 1)
		{
			memset(lengths, 8, 144);
			memset(lengths + 144, 9, 112);
			memset(lengths + 256, 7, 24);
			memset(lengths + 280, 8, 8);
			make_codes(&letters, lengths, 288);
			memset(lengths, 5, 30);
			make_codes(&backs, lengths, 30);
			block(&in, &letters, &backs);
		}
		else if (kind == 3 || !own_codes(&in, &letters, &backs))
			return 0;
		else
			block(&in, &letters, &backs);
	}
	return in.out == size;
}

int unzip_read(file zip, const unzip_entry *entry, uint8_t *to, uint32_t length)
{
	uint8_t head[30], *packed;
	uint32_t at, size = file_size(zip), need = entry->packed;
	int good;

	if (length > entry->size || size < 30 || entry->at > size - 30 || !file_seek(zip, entry->at)
		|| !file_read(zip, head, 30) || memcmp(head, "PK\3\4", 4))
		return 0;
	at = entry->at + 30 + two(head + 26) + two(head + 28);
	if (at > size || need > size - at)
		return 0;
	if (!entry->method)
		return entry->packed == entry->size && file_seek(zip, at) && file_read(zip, to, length);
	/* a piece at the start needs no more than so much of it, however badly it was packed */
	if (length < entry->size && need > length * 2 + 1024)
		need = length * 2 + 1024;
	if (!(packed = malloc(need ? need : 1)))
		return 0;
	good = file_seek(zip, at) && file_read(zip, packed, need) && inflate(packed, need, to, length);
	free(packed);
	return good;
}

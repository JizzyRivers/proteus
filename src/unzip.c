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
					one.sum = four(list + at + 16);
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

enum { WINDOW = 32 * 1024, ROOM = 2 * WINDOW, PIECE = 32 * 1024, QUICK = 9 };

/* quick: the next 9 bits say which one it is n how long, for all that are no longer than that. 0: it is longer */
typedef struct { uint16_t count[16], symbol[288], quick[1 << QUICK]; } codes;

/* out of memory into memory. Or with zip n file, from one file into the other: then from is a piece of what is packed,
n to the last 32 KB that came out with room behind it */
typedef struct
{
	const uint8_t *from, *end;
	uint8_t *to;
	uint32_t out, size, bits;
	int have, broken;
	codes letters, backs;
	file zip, file;
	uint8_t *piece;
	uint32_t left, saved, whole, sum;	/* packed bytes that are still in the zip, n where in to the unsaved ones begin */
	unzip_progress progress;
	void *with;
} stream;

static int refill(stream *in)
{
	uint32_t size = in->left < PIECE ? in->left : PIECE;

	if (!size || !file_read(in->zip, in->piece, size))
		return 0;
	in->left -= size;
	in->from = in->piece;
	in->end = in->piece + size;
	return 1;
}

static uint32_t sum_of(uint32_t sum, const uint8_t *data, uint32_t size)
{
	static uint32_t table[256];
	uint32_t i, j, one;

	/* (two threads that both make it make the same one, the last number says it is there) */
	if (!table[255])
		for (i = 0; i < 256; i++)
		{
			for (one = i, j = 0; j < 8; j++)
				one = one >> 1 ^ (one & 1 ? 0xEDB88320 : 0);
			table[i] = one;
		}
	for (sum = ~sum; size; size--)
		sum = sum >> 8 ^ table[(sum ^ *data++) & 255];
	return ~sum;
}

/* what came out goes in the file, n the last of it stays for who looks back */
static int save(stream *in)
{
	uint32_t size = in->out - in->saved, keep = in->out < WINDOW ? in->out : WINDOW;

	if (size && !file_write(in->file, in->to + in->saved, size))
		return 0;
	in->sum = sum_of(in->sum, in->to + in->saved, size);
	in->whole -= size;
	memmove(in->to, in->to + in->out - keep, keep);
	in->out = in->saved = keep;
	in->size = in->whole < ROOM - keep ? keep + in->whole : ROOM;
	return !in->progress || !in->progress(in->with, size);
}

/* is there room for one more? */
static int room(stream *in)
{
	if (in->out < in->size)
		return 1;
	if (!in->file || in->broken)
		return 0;
	if (!save(in))
		in->broken = 1;
	return !in->broken && in->out < in->size;
}

static int bit(stream *in, int count)
{
	int value;

	while (in->have < count)
	{
		if (in->from == in->end && !refill(in))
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
	int i, length, code = 0, at = 0, back, j;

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
	/* (the bits of a code come in with the first one lowest) */
	for (length = 1; length <= QUICK; length++, code <<= 1)
		for (i = 0; i < to->count[length] && code < 1 << length; i++, code++, at++)
		{
			for (back = j = 0; j < length; j++)
				back |= (code >> j & 1) << (length - 1 - j);
			for (; back < 1 << QUICK; back += 1 << length)
				to->quick[back] = (uint16_t)(to->symbol[at] << 4 | length);
		}
}

static int symbol(stream *in, const codes *from)
{
	int code = 0, first = 0, index = 0, length;
	uint16_t quick;

	while (in->have < QUICK && (in->from != in->end || (in->left && refill(in))))
	{
		in->bits |= (uint32_t)*in->from++ << in->have;
		in->have += 8;
	}
	quick = from->quick[in->bits & ((1 << QUICK) - 1)];
	if (quick && (quick & 15) <= in->have)
	{
		in->bits >>= quick & 15;
		in->have -= quick & 15;
		return quick >> 4;
	}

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

	while (!in->broken && room(in) && (one = symbol(in, letters)) != 256)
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
		for (; length && room(in); length--, in->out++)
			in->to[in->out] = in->to[in->out - back];
	}
	/* (left by a break: something that cannot be) */
	if (!in->broken && one != 256 && room(in))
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

static int inflate(stream *in)
{
	uint8_t lengths[320], head[4];
	uint32_t length, size;
	int last = 0, kind, i;

	while (!last && room(in) && !in->broken)
	{
		last = bit(in, 1);
		kind = bit(in, 2);
		if (kind == 0)
		{
			/* (whole bytes that were taken in already belong to it) */
			bit(in, in->have & 7);
			for (i = 0; i < 4; i++)
				head[i] = (uint8_t)bit(in, 8);
			length = two(head);
			if (in->broken || (length ^ 0xFFFF) != two(head + 2))
				return 0;
			for (; length && in->have && room(in); length--)
				in->to[in->out++] = (uint8_t)bit(in, 8);
			while (length && room(in))
			{
				if (in->from == in->end && !refill(in))
					return 0;
				size = in->size - in->out < length ? in->size - in->out : length;
				if (size > (uint32_t)(in->end - in->from))
					size = (uint32_t)(in->end - in->from);
				memcpy(in->to + in->out, in->from, size);
				in->from += size;
				in->out += size;
				length -= size;
			}
		}
		else if (kind == 1)
		{
			memset(lengths, 8, 144);
			memset(lengths + 144, 9, 112);
			memset(lengths + 256, 7, 24);
			memset(lengths + 280, 8, 8);
			make_codes(&in->letters, lengths, 288);
			memset(lengths, 5, 30);
			make_codes(&in->backs, lengths, 30);
			block(in, &in->letters, &in->backs);
		}
		else if (kind == 3 || !own_codes(in, &in->letters, &in->backs))
			return 0;
		else
			block(in, &in->letters, &in->backs);
	}
	return !room(in) && !in->broken;
}

/* where what is packed begins, 0 if the zip is broken */
static uint32_t begin(file zip, const unzip_entry *entry)
{
	uint8_t head[30];
	uint32_t at, size = file_size(zip);

	if (size < 30 || entry->at > size - 30 || !file_seek(zip, entry->at) || !file_read(zip, head, 30) || memcmp(head, "PK\3\4", 4))
		return 0;
	at = entry->at + 30 + two(head + 26) + two(head + 28);
	return at > size || entry->packed > size - at || !file_seek(zip, at) ? 0 : at;
}

int unzip_read(file zip, const unzip_entry *entry, uint8_t *to, uint32_t length)
{
	uint32_t need = entry->packed;
	uint8_t *packed;
	stream *in;
	int good;

	if (length > entry->size || !begin(zip, entry))
		return 0;
	if (!entry->method)
		return entry->packed == entry->size && file_read(zip, to, length);
	/* a piece at the start needs no more than so much of it, however badly it was packed */
	if (length < entry->size && need > length * 2 + 1024)
		need = length * 2 + 1024;
	packed = malloc(need ? need : 1);
	in = calloc(1, sizeof(*in));
	good = packed && in && file_read(zip, packed, need);
	if (good)
	{
		in->from = packed;
		in->end = packed + need;
		in->to = to;
		in->size = length;
		good = inflate(in);
	}
	free(packed);
	free(in);
	return good;
}

int unzip_save(file zip, const unzip_entry *entry, file to, unzip_progress progress, void *with)
{
	stream *in = calloc(1, sizeof(*in));
	uint8_t *memory = malloc(ROOM + PIECE);
	int good = in && memory && (entry->method || entry->packed == entry->size) && begin(zip, entry);

	if (good)
	{
		in->zip = zip;
		in->file = to;
		in->to = memory;
		in->piece = memory + ROOM;
		in->left = entry->packed;
		in->whole = entry->size;
		in->size = entry->size < ROOM ? entry->size : ROOM;
		in->progress = progress;
		in->with = with;
		if (entry->method)
			good = inflate(in);
		else
			while (good && room(in))
				if ((good = refill(in)))
				{
					/* (ROOM holds two pieces, n save leaves one of them free) */
					memcpy(in->to + in->out, in->piece, (uint32_t)(in->end - in->from));
					in->out += (uint32_t)(in->end - in->from);
				}
		good = good && !in->broken && !in->whole && in->sum == entry->sum;
	}
	free(memory);
	free(in);
	return good;
}

/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

TRAINER.C: see trainer.h. Both kinds have their numbers at the same places: where
the switches are, where the names are, which games it is for, and where it starts.
An .xbtf is scrambled, has two texts before that, and can ask for some functions. */

#include "trainer.h"
#include "trainer_code.h"

#include <string.h>

enum
{
	SWITCHES = 0x0A, NAMES = 0x0E, IDS = 0x12, START = 0x16, START_XBTF = 0x1A, HEAD = 0x1E,
	WANTED = 6, SECTION = 56, PAGE = 0x1000, BIG_NAME = 90,
	/* in an xbe */
	BASE = 0x104, HEADERS = 0x108, IMAGE = 0x10C, SECTIONS = 0x11C, TABLE = 0x120, ENTRY = 0x128,
	CERTIFICATE = 0x118, PATH = 0x14C, FILE_NAME = 0x150, UNICODE = 0x154, LIBRARIES = 0x164, KERNEL = 0x168, XAPI = 0x16C, LOGO = 0x170,
	/* marks in trainer.s */
	MARK = 0x5AFE0000, MARKS = 6
};

static uint32_t number(const uint8_t *at)
{
	return at[0] | (uint32_t)at[1] << 8 | (uint32_t)at[2] << 16 | (uint32_t)at[3] << 24;
}

static void put_number(uint8_t *at, uint32_t value)
{
	at[0] = (uint8_t)value, at[1] = (uint8_t)(value >> 8), at[2] = (uint8_t)(value >> 16), at[3] = (uint8_t)(value >> 24);
}

static uint32_t up(uint32_t value, uint32_t to) { return (value + to - 1) & ~(to - 1); }

/* a text that ends in time, or 0 */
static const char *text_at(const trainer *one, uint32_t at)
{
	uint32_t i;

	for (i = at; i < one->size && i - at < BIG_NAME; i++)
		if (!one->data[i])
			return (const char *)one->data + at;
	return 0;
}

static void unscramble(uint8_t *file, uint32_t length)
{
	uint32_t key = (uint8_t)(file[0x27] + file[0x2F] + file[0x37]) * 0xFFFFFFu, i, sum = 0;

	put_number(file, number(file) ^ key);
	for (i = 4; i < length; i++)
	{
		file[i] = (uint8_t)((file[i] ^ file[0]) - (uint8_t)sum);
		sum += 3 + (length - i);
	}
}

int trainer_read(trainer *to, uint8_t *file, uint32_t length, int xbtf)
{
	uint32_t names, ids, i, at, skip = 0;
	int k, count = 0;

	memset(to, 0, sizeof(*to));
	if (length < HEAD + 8 || length > TRAINER_MOST)
		return 0;
	file[length] = 0;
	if (xbtf)
	{
		if (length < 0x40)
			return 0;
		unscramble(file, length);
		if (file[4 + 6] != '-')
			return 0;
		/* the key it was made with, and a text that scrolled by */
		for (k = 0, skip = 4; k < 2; k++)
			skip += strlen((char *)file + skip) + 1;
		if (skip + HEAD + 8 > length)
			return 0;
	}
	to->data = file + skip;
	to->size = length - skip;
	to->switches = number(to->data + SWITCHES);
	names = number(to->data + NAMES);
	ids = number(to->data + IDS);
	to->start = number(to->data + START);
	/* (an .etm somebody only gave the other name has nothing there) */
	if (xbtf && number(to->data + START_XBTF))
	{
		to->wants = to->start;
		to->start = number(to->data + START_XBTF);
		if (to->wants > to->size || to->size - to->wants < WANTED * 4)
			return 0;
	}
	if (!to->start || to->start >= to->size || names >= to->size || to->switches >= names || ids > to->size - 4)
		return 0;
	/* up to three games. What is behind the last one can be anything */
	for (i = 0, k = 0; i < TRAINER_IDS && ids + i * 4 + 4 <= to->size; i++)
	{
		const uint8_t *id = to->data + ids + i * 4;

		if (id[3] < '0' || id[3] > 'Z' || id[2] < '0' || id[2] > 'Z' || ids + i * 4 == to->switches)
			break;
		to->title[k++] = number(id);
	}
	/* its name, who made it, and then the cheats */
	for (at = names; at + 4 <= to->size && number(to->data + at) && count < TRAINER_CHEATS + 2; at += 4, count++)
	{
		const char *text = text_at(to, number(to->data + at));

		if (!text)
			return 0;
		if (!count)
			to->name = text;
		else if (count == 1)
			to->by = text;
		else
			to->cheat[count - 2] = text;
	}
	to->cheats = count - 2;
	if (to->cheats > (int)(names - to->switches))
		to->cheats = names - to->switches;
	return k && to->cheats > 0;
}

/* ---------- a section for it */

/* the kernel wants to know this of every section: the length and what is in it */
static void sha1(const uint8_t *data, uint32_t size, uint8_t digest[20])
{
	uint32_t h[5] = { 0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0 }, all = size + 4, at, w[80], i;
	uint8_t length[4];

	put_number(length, size);
	for (at = 0; at < up(all + 9, 64); at += 64)
	{
		uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f, k, t;
		uint8_t block[64] = { 0 };

		for (i = 0; i < 64; i++)
			block[i] = at + i < 4 ? length[at + i] : at + i < all ? data[at + i - 4] : at + i == all ? 0x80 : 0;
		if (at + 64 >= all + 9)
			for (i = 0; i < 4; i++)
				block[60 + i] = (uint8_t)(all * 8 >> (24 - i * 8));
		for (i = 0; i < 80; i++)
		{
			t = i < 16 ? 0 : w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16];
			w[i] = i < 16 ? (uint32_t)block[i * 4] << 24 | block[i * 4 + 1] << 16 | block[i * 4 + 2] << 8 | block[i * 4 + 3] : t << 1 | t >> 31;
			f = i < 20 ? (b & c) | (~b & d) : i < 40 || i >= 60 ? b ^ c ^ d : (b & c) | (b & d) | (c & d);
			k = i < 20 ? 0x5A827999 : i < 40 ? 0x6ED9EBA1 : i < 60 ? 0x8F1BBCDC : 0xCA62C1D6;
			t = (a << 5 | a >> 27) + f + e + k + w[i];
			e = d, d = c, c = b << 30 | b >> 2, b = a, a = t;
		}
		h[0] += a, h[1] += b, h[2] += c, h[3] += d, h[4] += e;
	}
	for (i = 0; i < 20; i++)
		digest[i] = (uint8_t)(h[i / 4] >> (24 - i % 4 * 8));
}

/* in the section: our code, then the trainer */
static uint32_t trainer_at(void) { return up(sizeof(trainer_code), 16); }

uint32_t trainer_room(const trainer *one) { return 2 * PAGE + trainer_at() + one->size; }

/* The list of an xbe's sections has to be in one piece, n there is no room behind it: the
names, counters n versions are there. So the ones that are in the way of one more section
go somewhere else in the header: behind its end, or where the picture for the start of the
xbox is (only the one who starts it off a disc sees that one). `head` is a copy */
typedef struct
{
	uint8_t *head;
	uint32_t base, sections, table, headers;
	uint32_t at[2], end[2];		/* free places */
} header;

/* where the header points to in itself: field i, 0 = no more. *bytes = how long what is there is */
static uint32_t field(const header *of, uint32_t i, uint32_t *bytes)
{
	static const uint16_t fields[] = { CERTIFICATE, PATH, FILE_NAME, UNICODE, LIBRARIES, KERNEL, XAPI, LOGO };
	uint32_t at, to, length = 0, many = sizeof(fields) / sizeof(fields[0]);

	at = i < many ? fields[i] : of->table + (i - many) / 3 * SECTION + 20 + ((i - many) % 3) * 4 + ((i - many) % 3 ? 4 : 0);
	if (i >= many + of->sections * 3)
		return 0;
	to = number(of->head + at) - of->base;
	if (to < of->headers)
	{
		if (i >= many && (i - many) % 3)
			length = 2;
		else if (i >= many || at == PATH || at == FILE_NAME)
			for (length = 1; to + length < of->headers && of->head[to + length - 1]; length++)
				;
		else if (at == UNICODE)
			for (length = 2; to + length + 2 <= of->headers && (of->head[to + length - 2] || of->head[to + length - 1]); length += 2)
				;
		else
			length = at == LIBRARIES ? number(of->head + LIBRARIES - 4) * 16 : at == LOGO ? number(of->head + LOGO + 4)
				: at == CERTIFICATE ? number(of->head + to) : 16;
		if (length > of->headers - to)
			length = of->headers - to;
	}
	*bytes = length;
	return at;
}

static uint32_t take(header *of, uint32_t bytes, uint32_t line)
{
	int i;

	for (i = 0; i < 2; i++)
	{
		uint32_t at = up(of->at[i], line);

		if (at <= of->end[i] && bytes <= of->end[i] - at)
			return of->at[i] = at + bytes, at;
	}
	return 0;
}

/* the first one of what the header points to that is in from..end: its field, or 0 */
static uint32_t what_is_in(const header *of, uint32_t from, uint32_t end, uint32_t *to, uint32_t *bytes)
{
	uint32_t i, at;

	for (i = 0; (at = field(of, i, bytes)); i++)
		if (*bytes && (*to = number(of->head + at) - of->base) < end && *to + *bytes > from)
			return at;
	return 0;
}

static int one_more(header *of, uint32_t limit)
{
	uint32_t hole = of->table + of->sections * SECTION, at, to, bytes, i, j, place, other, length;
	uint8_t *head = of->head;

	if (hole + SECTION > limit)
		return 0;
	/* the free places. A patch can have put something of its own behind the header */
	of->at[0] = of->end[0] = hole + SECTION > of->headers ? hole + SECTION : of->headers;
	while (of->end[0] < limit && !head[of->end[0]])
		of->end[0]++;
	to = number(head + LOGO) - of->base, bytes = number(head + LOGO + 4);
	if (number(head + LOGO) && to >= 0x178 && to < of->headers && bytes <= of->headers - to)
	{
		if (bytes)
		{
			put_number(head + LOGO + 4, 0);
			if (what_is_in(of, to, to + bytes, &i, &j) || (to < hole && to + bytes > of->table))
				return 0;
			memset(head + to, 0, bytes);
		}
		of->at[1] = to;
		/* (it was taken out before: what is left of it) */
		while (!bytes && to < of->headers && !head[to] && !what_is_in(of, to, to + 1, &i, &j))
			to++;
		of->end[1] = to + bytes;
		if (of->at[1] < hole + SECTION && of->end[1] > hole)
			of->at[1] = hole + SECTION < of->end[1] ? hole + SECTION : of->end[1];
	}

	while ((at = what_is_in(of, hole, hole + SECTION, &to, &bytes)))
	{
		if (at == CERTIFICATE || to < hole || !(place = take(of, bytes, bytes == 2 ? 2 : 4)))
			return 0;
		memcpy(head + place, head + to, bytes);
		memset(head + to, 0, bytes);
		for (i = 0; (at = field(of, i, &length)); i++)
			if ((other = number(head + at) - of->base) >= to && other < to + bytes)
				put_number(head + at, place + other - to + of->base);
	}
	for (i = 0; i < SECTION; i++)
		if (head[hole + i])
			return 0;
	return 1;
}

int trainer_put(const trainer *one, const uint8_t *on, uint8_t *xbe, uint32_t *size, uint32_t room,
	int (*change)(void *with, uint32_t at, const uint8_t *data, uint32_t length), void *with)
{
	/* how the start is written in a normal one, and in one for a devkit */
	static const uint32_t keys[2] = { 0xA8FC57AB, 0x94859D4B };
	static const int places[WANTED] = { CODE_SMBUS, CODE_PATCHIT, CODE_HOOKIT, CODE_HOOKIGK, CODE_CLEAR, CODE_WRITE };
	static uint8_t head[8 * PAGE];
	uint32_t base, image, entry, limit, end, i, k, raw, whole, name, counters, words[MARKS];
	header of;
	uint8_t *put;

	if (*size < 0x178 || memcmp(xbe, "XBEH", 4))
		return 0;
	memset(&of, 0, sizeof(of));
	of.head = head;
	of.base = base = number(xbe + BASE), of.headers = number(xbe + HEADERS), image = number(xbe + IMAGE);
	of.sections = number(xbe + SECTIONS), of.table = number(xbe + TABLE) - base, entry = number(xbe + ENTRY);
	limit = sizeof(head) < *size ? sizeof(head) : *size;
	if (!of.sections || of.headers > limit || of.table < 0x178 || of.table > limit || of.sections > (limit - of.table) / SECTION)
		return 0;
	memcpy(head, xbe, limit);
	end = image;
	for (i = 0; i < of.sections; i++)
	{
		const uint8_t *section = head + of.table + i * SECTION;
		uint32_t address = number(section + 4) - base, bytes = number(section + 8);

		limit = address < limit ? address : limit;
		limit = number(section + 16) && number(section + 12) < limit ? number(section + 12) : limit;
		end = address + bytes > end ? address + bytes : end;
	}
	if (of.headers > limit || !one_more(&of, limit) || !(counters = take(&of, 4, 2)) || !(name = take(&of, 8, 4)))
		return 0;
	for (k = 0; k < 2 && (entry ^ keys[k]) - base >= image; k++)
		;
	if (k == 2)
		return 0;
	raw = up(*size, PAGE);
	whole = trainer_at() + one->size;
	if (raw + whole > room)
		return 0;
	end = base + up(end, PAGE);

	/* what goes in it */
	put = xbe + raw;
	memset(xbe + *size, 0, raw - *size);
	memcpy(put, trainer_code, sizeof(trainer_code));
	memset(put + sizeof(trainer_code), 0, trainer_at() - sizeof(trainer_code));
	memcpy(put + trainer_at(), one->data, one->size);
	for (i = 0; i < (uint32_t)one->cheats; i++)
		put[trainer_at() + one->switches + i] = !!on[i];
	words[0] = end + trainer_at(), words[1] = words[0] + one->start, words[2] = entry ^ keys[k];
	words[3] = end + CODE_KEYS, words[4] = end + CODE_MEMORY, words[5] = words[4] + 4;
	for (i = 0; i + 4 <= sizeof(trainer_code); i++)
		if (number(trainer_code + i) - MARK < MARKS)
			put_number(put + i, words[number(trainer_code + i) - MARK]);
	for (i = 0; one->wants && i < WANTED; i++)
		if (!number(put + trainer_at() + one->wants + i * 4))
			put_number(put + trainer_at() + one->wants + i * 4, end + places[i]);

	/* and that the xbe knows about it. The two counters are for the pages at its ends */
	put = head + of.table + of.sections * SECTION;
	put_number(put, 7);			/* can be written in, loaded at the start, code */
	put_number(put + 4, end);
	put_number(put + 8, whole);
	put_number(put + 12, raw);
	put_number(put + 16, whole);
	put_number(put + 20, base + name);
	put_number(put + 28, base + counters);
	put_number(put + 32, base + counters + 2);
	sha1(xbe + raw, whole, put + 36);
	memcpy(head + name, "trainer", 8);
	k = keys[k];
	/* (all that is used now is in the header) */
	put_number(head + HEADERS, of.at[0] > of.headers ? of.at[0] : of.headers);
	if (of.at[1])
		put_number(head + LOGO, base + of.at[1]);
	put_number(head + IMAGE, end + up(whole, PAGE) - base);
	put_number(head + SECTIONS, of.sections + 1);
	put_number(head + ENTRY, end ^ k);
	for (i = 0; i < limit; i = k)
	{
		for (; i < limit && head[i] == xbe[i]; i++)
			;
		for (k = i; k < limit && head[k] != xbe[k]; k++)
			;
		if (k > i && !change(with, i, head + i, k - i))
			return 0;
	}
	*size = raw + whole;
	return 1;
}

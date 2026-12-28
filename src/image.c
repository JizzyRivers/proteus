/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0 */

#include "image.h"
#include "sha256.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum
{
	VOLUME = 32,				/* the sector that says where the files are */
	WHOLE_DISC = 0x30600,		/* where the game starts after the dvd-video part */
	TABLE_LIMIT = 256 * 1024,	/* a folder's tree cannot point further */
	ENTRY = 14, FOLDER = 0x10, DEPTH = 16,
	CLUSTER = 64 * 1024
};

static uint32_t number(const uint8_t *at)
{
	return at[0] | (uint32_t)at[1] << 8 | (uint32_t)at[2] << 16 | (uint32_t)at[3] << 24;
}

static int same(const char *one, const char *two)
{
	for (; *one && *two; one++, two++)
		if ((*one | 32) != (*two | 32))
			return 0;
	return *one == *two;
}

/* ---------- the parts */

/* 0 no image, 1 a whole one, 2 the first of some parts */
static int kind_of(const char *name)
{
	size_t length = strlen(name);
	const char *end = name + length - 4;

	if (length < 5 || (!same(end, ".cci") && !same(end, ".iso")))
		return 0;
	if (length < 7 || end[-2] != '.' || end[-1] < '1' || end[-1] > '9')
		return 1;
	return end[-1] == '1' ? 2 : 0;
}

int image_name(const char *name) { return kind_of(name) != 0; }

static int open_part(image_part *part, const char *path, int change)
{
	uint8_t header[32];
	uint32_t size;

	memset(part, 0, sizeof(*part));
	if (!(part->from = change ? file_change(path) : file_open(path)))
		return 0;
	size = part->size = file_size(part->from);
	if (size >= 32 && file_read(part->from, header, 32) && !memcmp(header, "CCIM", 4))
	{
		uint64_t length = number(header + 8) | (uint64_t)number(header + 12) << 32;

		part->sectors = (uint32_t)(length / SECTOR);
		part->index = number(header + 16) | (uint64_t)number(header + 20) << 32;
		if (number(header + 4) == 32 && number(header + 24) == SECTOR && header[28] == 1
			&& header[29] == 2 && length % SECTOR == 0 && length >> 34 == 0 && part->sectors
			&& part->index >= 32 && part->index + ((uint64_t)part->sectors + 1) * 4 <= size)
			return 1;
	}
	else if (same(path + strlen(path) - 4, ".iso") && size >= SECTOR)
	{
		part->sectors = size / SECTOR;
		return 1;
	}
	file_close(part->from);
	return 0;
}

static void find_note(image *disc);

static int open_all(image *disc, const char *path, int change)
{
	static const uint32_t starts[2] = { 0, WHOLE_DISC };
	char name[PATH_SIZE];
	uint8_t volume[SECTOR];
	int kind = kind_of(path), i;

	disc->parts = 0;
	disc->index_part = -1;
	if (!kind || strlen(path) >= PATH_SIZE)
		return 0;
	strcpy(name, path);
	do
	{
		name[strlen(name) - 5] = kind == 2 ? (char)('1' + disc->parts) : name[strlen(name) - 5];
		if (disc->parts && !file_exists(name))
			break;
		if (!open_part(&disc->part[disc->parts], name, change))
		{
			image_close(disc);
			return 0;
		}
		disc->parts++;
	}
	while (kind == 2 && disc->parts < IMAGE_PARTS);

	for (i = 0; i < 2; i++)
	{
		disc->start = starts[i];
		if (image_read(disc, VOLUME, 1, volume) && !memcmp(volume, "MICROSOFT*XBOX*MEDIA", 20))
		{
			disc->root = number(volume + 20);
			disc->root_size = number(volume + 24);
			find_note(disc);
			return 1;
		}
	}
	image_close(disc);
	return 0;
}

int image_open(image *disc, const char *path) { return open_all(disc, path, 0); }
int image_change(image *disc, const char *path) { return open_all(disc, path, 1); }

void image_close(image *disc)
{
	while (disc->parts)
		file_close(disc->part[--disc->parts].from);
}

/* ---------- sectors */

/* one lz4 block that must come out as exactly one sector */
static int unpack_lz4(const uint8_t *from, uint32_t length, uint8_t *to)
{
	const uint8_t *end = from + length;
	uint32_t out = 0, count, back, more;
	int token;

	while (from < end)
	{
		token = *from++;
		count = token >> 4;
		if (count == 15)
			do
			{
				if (from == end)
					return 0;
				more = *from++;
				count += more;
			}
			while (more == 255);
		if (count > (uint32_t)(end - from) || count > SECTOR - out)
			return 0;
		memcpy(to + out, from, count);
		from += count;
		out += count;
		if (from == end)
			return out == SECTOR;
		if (end - from < 2)
			return 0;
		back = from[0] | from[1] << 8;
		from += 2;
		if (!back || back > out)
			return 0;
		count = token & 15;
		if (count == 15)
			do
			{
				if (from == end)
					return 0;
				more = *from++;
				count += more;
			}
			while (more == 255);
		count += 4;
		if (count > SECTOR - out)
			return 0;
		for (; count; count--, out++)
			to[out] = to[out - back];
	}
	return 0;
}

static int read_cci(image *disc, int which, uint32_t sector, uint32_t count, uint8_t *data)
{
	const image_part *part = &disc->part[which];
	const uint8_t *entry;
	uint64_t from, at, next;
	uint32_t i, span;

	if (disc->index_part != which || sector < disc->index_at
		|| sector + count > disc->index_at + disc->index_count)
	{
		disc->index_part = -1;
		disc->index_at = sector;
		disc->index_count = part->sectors - sector < IMAGE_INDEX ? part->sectors - sector : IMAGE_INDEX;
		if (!file_seek(part->from, part->index + (uint64_t)sector * 4)
			|| !file_read(part->from, disc->index, (disc->index_count + 1) * 4))
			return 0;
		disc->index_part = which;
	}
	entry = disc->index + (sector - disc->index_at) * 4;
	from = (uint64_t)(number(entry) & 0x7FFFFFFF) << 2;
	at = (uint64_t)(number(entry + count * 4) & 0x7FFFFFFF) << 2;
	if (from < 32 || at <= from || at - from > count * SECTOR || at > part->index
		|| !file_seek(part->from, from) || !file_read(part->from, disc->raw, (uint32_t)(at - from)))
		return 0;
	next = from;
	for (i = 0; i < count; i++, entry += 4, data += SECTOR)
	{
		const uint8_t *block = disc->raw + (next - from);

		at = next;
		next = (uint64_t)(number(entry + 4) & 0x7FFFFFFF) << 2;
		if (next <= at || next - from > count * SECTOR)
			return 0;
		span = (uint32_t)(next - at);
		if (number(entry) & 0x80000000)
		{
			if (block[0] > 3 || span < 2u + block[0]
				|| !unpack_lz4(block + 1, span - 1 - block[0], data))
				return 0;
		}
		else if (span != SECTOR)
			return 0;
		else
			memcpy(data, block, SECTOR);
	}
	return 1;
}

int image_read(image *disc, uint32_t sector, uint32_t count, uint8_t *data)
{
	uint32_t run;
	int which;

	if (sector + disc->start < sector)
		return 0;
	sector += disc->start;
	for (which = 0; which < disc->parts && sector >= disc->part[which].sectors; which++)
		sector -= disc->part[which].sectors;
	while (count)
	{
		if (which == disc->parts)
			return 0;
		run = disc->part[which].sectors - sector;
		if (run > count)
			run = count;
		if (run > IMAGE_RUN)
			run = IMAGE_RUN;
		if (disc->part[which].index ? !read_cci(disc, which, sector, run, data)
			: !file_seek(disc->part[which].from, (uint64_t)sector * SECTOR)
				|| !file_read(disc->part[which].from, data, run * SECTOR))
			return 0;
		data += run * SECTOR;
		count -= run;
		sector += run;
		if (sector == disc->part[which].sectors)
		{
			which++;
			sector = 0;
		}
	}
	return 1;
}

/* ---------- files: each folder is a table of entries that point left and right */

typedef struct
{
	uint32_t sector, size, place;
	int folder;
	char name[256];
} entry;

typedef struct
{
	uint8_t *table, *seen;
	uint16_t *todo;
	uint32_t size;
	int waiting;
} folder;

static void folder_close(folder *in) { free(in->table); }

static int folder_open(image *disc, uint32_t sector, uint32_t size, folder *in)
{
	uint32_t whole = (size + SECTOR - 1) / SECTOR * SECTOR, places = whole / 4;

	memset(in, 0, sizeof(*in));
	if (size > TABLE_LIMIT)
		return 0;
	in->size = size;
	if (!size)
		return 1;
	/* (an entry is looked at once, and puts two on the list at most) */
	in->table = calloc(1, whole + places + places * 2 + 8);
	if (!in->table)
		return 0;
	in->todo = (uint16_t *)(in->table + whole);
	in->seen = in->table + whole + places * 2 + 8;
	if (!image_read(disc, sector, whole / SECTOR, in->table))
	{
		folder_close(in);
		return 0;
	}
	in->waiting = 1;
	return 1;
}

/* 1 the next one, 0 no more, -1 broken */
static int folder_entry(folder *in, entry *out)
{
	const uint8_t *at;
	uint32_t place, side;
	int i, length;

	while (in->waiting)
	{
		place = in->todo[--in->waiting];
		if (place * 4 + ENTRY > in->size || in->seen[place])
			return -1;
		in->seen[place] = 1;
		at = in->table + place * 4;
		if (at[0] == 0xFF && at[1] == 0xFF)		/* an empty folder is filled with this */
			continue;
		length = at[13];
		if (!length || place * 4 + ENTRY + length > in->size)
			return -1;
		for (i = 2; i >= 0; i -= 2)
		{
			side = at[i] | at[i + 1] << 8;
			if (side && side != 0xFFFF)
				in->todo[in->waiting++] = (uint16_t)side;
		}
		out->place = place * 4;
		out->sector = number(at + 4);
		out->size = number(at + 8);
		out->folder = at[12] & FOLDER;
		memcpy(out->name, at + ENTRY, length);
		out->name[length] = 0;
		/* a name goes in a path: nothing in it may lead somewhere else */
		if ((int)strlen(out->name) != length || strpbrk(out->name, "/\\:")
			|| !strcmp(out->name, ".") || !strcmp(out->name, ".."))
			return -1;
		return 1;
	}
	return 0;
}

int image_find(image *disc, const char *name, uint32_t *sector, uint32_t *size)
{
	folder in;
	entry one;
	int found = 0;

	if (!folder_open(disc, disc->root, disc->root_size, &in))
		return 0;
	while (!found && folder_entry(&in, &one) > 0)
	{
		if (!one.folder && same(one.name, name))
		{
			*sector = one.sector;
			*size = one.size;
			found = 1;
		}
	}
	folder_close(&in);
	return found;
}

/* ---------- another default.xbe, at the end of the image */

/* the note: three sectors. The second is how the volume sector is stored when
the game is as it was, the third how it is with the other xbe */
enum
{
	NOTE = 3 * SECTOR, NOTE_NAME = 8, NOTE_SIZE = 48, NOTE_ROOT = 52, NOTE_CUSTOM = 56,
	NOTE_BLOCK = 60, NOTE_LENGTH = 64, NOTE_HEADER = 68, NOTE_AT = 100, NOTE_HASH = 2016,
	NOTE_ROOT_SIZE = 104, NOTE_CUSTOM_SIZE = 108,	/* 0 in older ones: the same */
	TAIL = 16,
	BIGGEST = 0xFFFF0000u		/* a file on the console's drive ends before 4 GB */
};
static const char magic[8] = { 'P', 'R', 'O', 'T', 'E', 'U', 'S', '1' };

static void set_number(uint8_t *to, uint32_t value)
{
	int i;

	for (i = 0; i < 4; i++)
		to[i] = (uint8_t)(value >> i * 8);
}

static uint32_t sectors_for(uint32_t length) { return length / SECTOR + (length % SECTOR != 0); }

static void note_hash(const uint8_t *note, uint8_t digest[32])
{
	sha256 hash;

	sha256_begin(&hash);
	sha256_add(&hash, note, NOTE_HASH);
	sha256_add(&hash, note + SECTOR, NOTE - SECTOR);
	sha256_end(&hash, digest);
}

static int read_note(image *disc, uint64_t at)
{
	const image_part *last = &disc->part[disc->parts - 1];
	uint8_t digest[32];

	if (at + NOTE > last->size || !file_seek(last->from, at) || !file_read(last->from, disc->note, NOTE)
		|| memcmp(disc->note, magic, 8) || number(disc->note + NOTE_AT) != at)
		return 0;
	note_hash(disc->note, digest);
	return !memcmp(digest, disc->note + NOTE_HASH, 32) && number(disc->note + NOTE_SIZE) <= at
		&& number(disc->note + NOTE_LENGTH) <= SECTOR && !disc->note[NOTE_NAME + GROWN_NAME - 1];
}

static void find_note(image *disc)
{
	const image_part *last = &disc->part[disc->parts - 1];
	uint8_t tail[TAIL], header[32];
	uint32_t index;
	int whole;

	disc->grown = disc->on = disc->left_over = 0;
	whole = last->size > NOTE + TAIL && file_seek(last->from, last->size - TAIL)
		&& file_read(last->from, tail, TAIL) && !memcmp(tail, magic, 8)
		&& read_note(disc, number(tail + 8));
	if (whole && last->index)
	{
		if (!file_seek(last->from, 0) || !file_read(last->from, header, 32))
			return;
		whole = memcmp(header, disc->note + NOTE_HEADER, 32) != 0;
		disc->left_over = !whole;
	}
	else if (!whole && last->index)
	{
		/* the end did not get there, but the note is the first that did */
		index = (uint32_t)last->index;
		disc->left_over = read_note(disc, (uint64_t)index + (uint64_t)sectors_for((last->sectors + 1) * 4) * SECTOR);
	}
	if (!whole || (disc->root != number(disc->note + NOTE_ROOT) && disc->root != number(disc->note + NOTE_CUSTOM)))
		return;
	disc->grown = 1;
	disc->on = disc->root == number(disc->note + NOTE_CUSTOM);
}

const char *image_grown_name(const image *disc)
{
	return disc->grown ? (const char *)disc->note + NOTE_NAME : "";
}

void image_look(image *disc, int custom)
{
	uint32_t size = number(disc->note + (custom ? NOTE_CUSTOM_SIZE : NOTE_ROOT_SIZE));

	if (!disc->grown)
		return;
	disc->root = number(disc->note + (custom ? NOTE_CUSTOM : NOTE_ROOT));
	disc->root_size = size ? size : disc->root_size;
}

/* ---------- a sector in exactly as many bytes as it had: the ones behind it
stay where they are */

static uint32_t add_count(uint8_t *to, uint32_t at, uint32_t count)
{
	for (; count >= 255; count -= 255)
		to[at++] = 255;
	to[at++] = (uint8_t)count;
	return at;
}

/* one lz4 block. The first so many bytes are not looked for elsewhere, so more
of them makes it longer. 0 when it does not fit in room */
static uint32_t pack_lz4(const uint8_t *from, uint32_t plain, uint8_t *to, uint32_t room)
{
	uint32_t at = plain, done = 0, out = 0, best, back, i, length, count;

	for (;;)
	{
		/* the format wants the last match to begin 12 bytes before the end, and the last 5 plain */
		best = back = 0;
		for (; at + 12 <= SECTOR; at++)
		{
			for (i = 1; i <= at; i++)
			{
				for (length = 0; at + length < SECTOR - 5 && from[at + length] == from[at + length - i]; length++)
					;
				if (length > best)
				{
					best = length;
					back = i;
				}
			}
			if (best >= 4)
				break;
			best = 0;
		}
		if (!best)
			at = SECTOR;
		count = at - done;
		if (out + 1 + count + count / 255 + 1 + 2 + best / 255 + 1 > room)
			return 0;
		to[out++] = (uint8_t)((count < 15 ? count : 15) << 4 | (!best ? 0 : best - 4 < 15 ? best - 4 : 15));
		if (count >= 15)
			out = add_count(to, out, count - 15);
		memcpy(to + out, from + done, count);
		out += count;
		if (!best)
			return out;
		to[out++] = (uint8_t)back;
		to[out++] = (uint8_t)(back >> 8);
		if (best - 4 >= 15)
			out = add_count(to, out, best - 4 - 15);
		at += best;
		done = at;
	}
}

/* old: the block there is now, length bytes. made: the same length, for sector */
static int same_length(const uint8_t *old, uint32_t length, int packed, const uint8_t *sector,
	const uint8_t *was, uint32_t count, uint8_t *made)
{
	static uint8_t block[SECTOR + 64], test[SECTOR];
	uint32_t i, j, plain, size, pad;

	if (!packed)
	{
		memcpy(made, sector, SECTOR);
		return length == SECTOR;
	}
	/* mostly the bytes are just there as they are */
	for (i = 1; i + count <= length; i++)
	{
		if (memcmp(old + i, was + 20, count))
			continue;
		memcpy(made, old, length);
		for (j = 0; j < count; j++)
			made[i + j] = sector[20 + j];
		if (unpack_lz4(made + 1, length - 1 - made[0], test) && !memcmp(test, sector, SECTOR))
			return 1;
	}
	for (plain = 0; plain < 512; plain++)
	{
		size = pack_lz4(sector, plain, block, sizeof(block));
		if (!size || size + 1 > length || length - 1 - size > 3)
			continue;
		pad = length - 1 - size;
		memset(made, 0, length);
		made[0] = (uint8_t)pad;
		memcpy(made + 1, block, size);
		return unpack_lz4(made + 1, size, test) && !memcmp(test, sector, SECTOR);
	}
	return 0;
}

/* ---------- where everything goes */

typedef struct
{
	uint32_t size, index, sectors;		/* of the last part, as the player had it */
	uint32_t at, first, table, count, new_index, end;
	uint32_t root, xbe;
	uint32_t block_at, block_length;
	uint8_t header[32], block[2][SECTOR];
} plan;

/* extra: sectors of other files, between the note and the main folder, that is
root_size long then */
static int make_plan(image *disc, uint32_t length, uint32_t extra, uint32_t root_size, plan *to)
{
	const image_part *last = &disc->part[disc->parts - 1], *first = &disc->part[0];
	uint8_t pair[8], volume[SECTOR], other[SECTOR];
	uint64_t end, count;
	uint32_t before = 0, i, sector;
	int packed = 0;

	to->size = disc->grown || disc->left_over ? number(disc->note + NOTE_SIZE) : last->size;
	to->index = (uint32_t)last->index;
	to->sectors = last->sectors;
	memset(to->header, 0, 32);
	if (to->index)
	{
		if (disc->grown)
			memcpy(to->header, disc->note + NOTE_HEADER, 32);
		else if (!file_seek(last->from, 0) || !file_read(last->from, to->header, 32))
			return 0;
		to->index = number(to->header + 16);
		to->sectors = (uint32_t)((number(to->header + 8) | (uint64_t)number(to->header + 12) << 32) / SECTOR);
	}
	for (i = 0; i + 1 < (uint32_t)disc->parts; i++)
		before += disc->part[i].sectors;
	/* the old index gets sectors of its own that nobody reads, in the usual
	size: Cerbios stops at one that is as big as all of it */
	count = sectors_for(to->size - to->index);
	to->first = to->index ? to->sectors + (uint32_t)count : (uint32_t)count;
	to->table = to->first + NOTE / SECTOR;
	to->count = NOTE / SECTOR + extra + sectors_for(root_size) + sectors_for(length);
	end = to->index + count * SECTOR;
	if (extra > BIGGEST / SECTOR || end + (uint64_t)to->count * SECTOR > BIGGEST)
		return 0;
	to->at = (uint32_t)end;
	to->new_index = to->at + to->count * SECTOR;
	end = to->new_index + (to->index ? ((uint64_t)to->first + to->count + 1) * 4 : 0) + TAIL;
	if (end > BIGGEST || before + to->table < disc->start)
		return 0;
	to->end = (uint32_t)end;
	to->root = before + to->table - disc->start + extra;
	to->xbe = to->root + sectors_for(root_size);

	/* the volume sector, as it is stored */
	if (disc->grown)
	{
		to->block_at = number(disc->note + NOTE_BLOCK);
		to->block_length = number(disc->note + NOTE_LENGTH);
		memcpy(to->block[0], disc->note + SECTOR, SECTOR);
	}
	else
	{
		sector = disc->start + VOLUME;
		if (sector >= first->sectors)
			return 0;
		to->block_at = sector * SECTOR;
		to->block_length = SECTOR;
		if (first->index)
		{
			if (!file_seek(first->from, first->index + (uint64_t)sector * 4) || !file_read(first->from, pair, 8))
				return 0;
			packed = pair[3] >> 7;
			to->block_at = (number(pair) & 0x7FFFFFFF) << 2;
			to->block_length = ((number(pair + 4) & 0x7FFFFFFF) << 2) - to->block_at;
		}
		memset(to->block[0], 0, SECTOR);
		if (to->block_length < 8 || to->block_length > SECTOR
			|| !file_seek(first->from, to->block_at) || !file_read(first->from, to->block[0], to->block_length))
			return 0;
	}
	if (disc->grown)
		packed = to->block_length != SECTOR;
	if (!packed)
		memcpy(volume, to->block[0], SECTOR);
	else if (to->block[0][0] > 3 || to->block_length < 2u + to->block[0][0]
		|| !unpack_lz4(to->block[0] + 1, to->block_length - 1 - to->block[0][0], volume))
		return 0;
	memcpy(other, volume, SECTOR);
	set_number(other + 20, to->root);
	set_number(other + 24, root_size);
	memset(to->block[1], 0, SECTOR);
	return same_length(to->block[0], to->block_length, packed, other, volume, memcmp(other + 24, volume + 24, 4) ? 8 : 4,
		to->block[1]);
}

int image_fits(image *disc, uint32_t length)
{
	static plan where;

	return make_plan(disc, length, 0, disc->root_size, &where);
}

/* ---------- other files that go in with it */

typedef struct
{
	uint32_t sector, size;
	uint8_t *data;		/* a folder's table, or */
	char *path;			/* a file on the drive */
} extra;

typedef struct
{
	extra *all;
	int count, room;
	uint32_t next;		/* the next free sector */
	const char *over;	/* a folder with files that go before all others in the main folder, or 0 */
} extras;

static int is_in(const char *folder, const char *name)
{
	char path[PATH_SIZE];

	return folder && snprintf(path, PATH_SIZE, "%s%s%s", folder, SLASH, name) < PATH_SIZE && file_exists(path);
}

static void extras_free(extras *of)
{
	while (of->count)
	{
		free(of->all[--of->count].data);
		free(of->all[of->count].path);
	}
	free(of->all);
	of->all = 0;
}

/* it has data and path from now on */
static uint32_t add_extra(extras *to, uint32_t size, uint8_t *data, char *path)
{
	extra *more = to->all;
	uint32_t sector = to->next;

	if (to->count == to->room && (more = realloc(to->all, (to->room + 32) * sizeof(*more))))
	{
		to->all = more;
		to->room += 32;
	}
	if (!more || (!data && !path))
	{
		free(data);
		free(path);
		return 0;
	}
	more = &to->all[to->count++];
	more->sector = sector;
	more->size = size;
	more->data = data;
	more->path = path;
	to->next += sectors_for(size);
	return sector;
}

/* the order the console looks for names in */
static int order(const char *name, const uint8_t *entry_at)
{
	int i, one, two, length = entry_at[13];

	for (i = 0; ; i++)
	{
		one = (uint8_t)name[i];
		two = i < length ? entry_at[ENTRY + i] : 0;
		one = one >= 'a' && one <= 'z' ? one - 32 : one;
		two = two >= 'a' && two <= 'z' ? two - 32 : two;
		if (one != two || !one)
			return one - two;
	}
}

/* end: behind the last entry. The new one hangs on the branch where it will be looked for */
static uint8_t *add_entry(uint8_t *table, uint32_t *end, uint32_t room, const char *name, int kind)
{
	uint32_t length = (uint32_t)strlen(name), at = (*end + 3) / 4 * 4, place = 0, side, steps;
	uint8_t *entry_at;

	/* (no entry goes over the end of a sector) */
	if (at % SECTOR + ENTRY + length > SECTOR)
		at = (at + SECTOR - 1) / SECTOR * SECTOR;
	if (!length || length > 255 || at + ENTRY + length > room)
		return 0;
	for (steps = 0; *end; steps++)
	{
		if (place * 4 + ENTRY > *end || steps > room / ENTRY)
			return 0;
		entry_at = table + place * 4 + (order(name, table + place * 4) < 0 ? 0 : 2);
		side = entry_at[0] | entry_at[1] << 8;
		if (!side || side == 0xFFFF)
		{
			entry_at[0] = (uint8_t)(at / 4);
			entry_at[1] = (uint8_t)(at / 4 >> 8);
			break;
		}
		place = side;
	}
	entry_at = table + at;
	memset(entry_at, 0, ENTRY);
	entry_at[12] = (uint8_t)kind;
	entry_at[13] = (uint8_t)length;
	memcpy(entry_at + ENTRY, name, length);
	*end = at + ENTRY + length;
	return entry_at;
}

/* finds an entry by its name, 0 if there is none */
static uint8_t *find_entry(folder *in, uint8_t *table, const char *name, int is_folder)
{
	entry one;

	in->waiting = in->size ? 1 : 0;
	if (in->size)
	{
		in->todo[0] = 0;
		memset(in->seen, 0, (in->size + 3) / 4);
	}
	while (folder_entry(in, &one) > 0)
		if (!one.folder == !is_folder && same(one.name, name))
			return table + one.place;
	return 0;
}

/* a copy of one of the game's folders (size 0: a new one) with all in it that is
in path on the drive. 0 if it cannot be */
static uint8_t *merge(image *disc, uint32_t sector, uint32_t size, const char *path, int depth, extras *to, uint32_t *length)
{
	char *name = malloc(PATH_SIZE), *inside = malloc(PATH_SIZE);
	uint8_t *table = 0, *at, *child;
	uint32_t end = 0, room = 0, where, child_size, count = 0;
	folder in;
	entry one;
	void *state = 0;
	file from;
	const char *base;
	int files, pass, good = 0, more;

	memset(&in, 0, sizeof(in));
	if (name && inside && depth < DEPTH && folder_open(disc, sector, size, &in))
	{
		for (pass = 0; pass < 3; pass++)
			while ((base = pass < 2 ? path : depth ? 0 : to->over) && folder_next(&state, base, pass > 0, name, PATH_SIZE))
				count++;
		room = sectors_for(size) * SECTOR + (count * 2 * (ENTRY + 64) + SECTOR - 1) / SECTOR * SECTOR;
		room = room > TABLE_LIMIT ? TABLE_LIMIT : room < SECTOR ? SECTOR : room;
		good = (table = malloc(room)) != 0;
	}
	if (good)
	{
		memset(table, 0xFF, room);
		if (in.size)
			memcpy(table, in.table, sectors_for(size) * SECTOR);
		while ((more = folder_entry(&in, &one)) > 0)
			if (one.place + ENTRY + strlen(one.name) > end)
				end = one.place + ENTRY + (uint32_t)strlen(one.name);
		good = !more;
	}
	/* the folders, the files, and those of over */
	for (pass = 0; good && pass < 3; pass++)
	{
		files = pass > 0;
		while (good && (base = pass < 2 ? path : depth ? 0 : to->over) && folder_next(&state, base, files, name, PATH_SIZE))
		{
			if (files && !depth && (same(name, "default.xbe") || (pass == 1 && is_in(to->over, name))))
				continue;
			good = snprintf(inside, PATH_SIZE, "%s%s%s", base, SLASH, name) < PATH_SIZE;
			/* (what is there with that name but the other way around: a file is no folder) */
			if (!good || find_entry(&in, table, name, files))
			{
				good = 0;
				break;
			}
			at = find_entry(&in, table, name, !files);
			if (files)
			{
				char *copy_of = malloc(strlen(inside) + 1);

				if (copy_of)
					strcpy(copy_of, inside);
				from = file_open(inside);
				child_size = from ? file_size(from) : 0;
				if (from)
					file_close(from);
				if (!from)
				{
					free(copy_of);
					copy_of = 0;
				}
				where = add_extra(to, child_size, 0, copy_of);
			}
			else
			{
				child = merge(disc, at ? number(at + 4) : 0, at ? number(at + 8) : 0, inside, depth + 1, to, &child_size);
				where = child ? add_extra(to, child_size, child, 0) : 0;
			}
			if (!at)
				at = add_entry(table, &end, room, name, files ? 0x80 : FOLDER);
			good = where && at;
			if (good)
			{
				set_number(at + 4, where);
				set_number(at + 8, child_size);
			}
		}
		folder_stop(&state);
	}
	folder_close(&in);
	free(name);
	free(inside);
	if (!good)
	{
		free(table);
		return 0;
	}
	/* (an empty one has a sector with nothing in it) */
	*length = end > size ? sectors_for(end) * SECTOR : size ? size : SECTOR;
	return table;
}

/* one folder down the path at a time */
static int go_to(image *disc, const char *path, uint32_t *sector, uint32_t *size)
{
	char name[256];
	folder in;
	const uint8_t *at;
	size_t length;

	*sector = disc->root;
	*size = disc->root_size;
	while (*path)
	{
		length = strcspn(path, "/\\");
		if (length >= sizeof(name) || !folder_open(disc, *sector, *size, &in))
			return 0;
		memcpy(name, path, length);
		name[length] = 0;
		at = find_entry(&in, in.table, name, 1);
		if (at)
		{
			*sector = number(at + 4);
			*size = number(at + 8);
		}
		folder_close(&in);
		if (!at)
			return 0;
		path += length + (path[length] != 0);
	}
	return 1;
}

int image_list(image *disc, const char *path, int (*found)(void *with, const char *name, int folder, uint32_t size), void *with)
{
	uint32_t sector, size;
	folder in;
	entry one;
	int more;

	if (!go_to(disc, path, &sector, &size) || !folder_open(disc, sector, size, &in))
		return 0;
	while ((more = folder_entry(&in, &one)) > 0)
		if (!found(with, one.name, one.folder != 0, one.size))
			break;
	folder_close(&in);
	return more >= 0;
}

static int same_file(image *disc, uint32_t sector, uint32_t size, const char *path)
{
	file from = file_open(path);
	uint8_t *mine = malloc(IMAGE_RUN * SECTOR);
	uint32_t at, length;
	int good = from && mine && file_size(from) == size;

	for (at = 0; good && at < size; at += length)
	{
		length = size - at < IMAGE_RUN * SECTOR ? size - at : IMAGE_RUN * SECTOR;
		good = image_read(disc, sector + at / SECTOR, sectors_for(length), disc->data) && file_read(from, mine, length)
			&& !memcmp(mine, disc->data, length);
	}
	if (from)
		file_close(from);
	free(mine);
	return good;
}

static int has(image *disc, uint32_t sector, uint32_t size, const char *path, int depth, const char *over)
{
	char *name = malloc(PATH_SIZE), *inside = malloc(PATH_SIZE);
	const uint8_t *at;
	folder in;
	void *state = 0;
	int files, good;

	memset(&in, 0, sizeof(in));
	good = name && inside && depth < DEPTH && folder_open(disc, sector, size, &in);
	for (files = 0; good && files < 2; files++)
	{
		while (good && folder_next(&state, path, files, name, PATH_SIZE))
		{
			if (files && !depth && (same(name, "default.xbe") || is_in(over, name)))
				continue;
			at = find_entry(&in, in.table, name, !files);
			good = at && snprintf(inside, PATH_SIZE, "%s%s%s", path, SLASH, name) < PATH_SIZE
				&& (files ? same_file(disc, number(at + 4), number(at + 8), inside)
					: has(disc, number(at + 4), number(at + 8), inside, depth + 1, 0));
		}
		folder_stop(&state);
	}
	folder_close(&in);
	free(name);
	free(inside);
	return good;
}

int image_has(image *disc, const char *files, const char *over)
{
	return (!files || has(disc, disc->root, disc->root_size, files, 0, over))
		&& (!over || has(disc, disc->root, disc->root_size, over, 0, 0));
}

/* ---------- doing it */

int image_put(image *disc, const void *data, uint32_t length)
{
	file to = disc->part[disc->parts - 1].from;

	/* (the game is read from the same file in between) */
	if (!file_seek(to, disc->put) || !file_write(to, data, length))
		return 0;
	disc->put += length;
	return 1;
}

static int put_nothing(image *disc, uint32_t length)
{
	static const uint8_t nothing[SECTOR];

	return length < SECTOR && (!length || image_put(disc, nothing, length));
}

static int put_extra(image *disc, const extra *one)
{
	file from;
	uint32_t at, length;
	int good;

	if (one->data)
		return image_put(disc, one->data, sectors_for(one->size) * SECTOR);
	if (!(from = file_open(one->path)))
		return 0;
	good = file_size(from) == one->size;
	for (at = 0; good && at < one->size; at += length)
	{
		length = one->size - at < sizeof(disc->data) ? one->size - at : (uint32_t)sizeof(disc->data);
		good = file_read(from, disc->data, length) && image_put(disc, disc->data, length);
	}
	file_close(from);
	return good && put_nothing(disc, (SECTOR - one->size % SECTOR) % SECTOR);
}

int image_grow(image *disc, const char *name, uint32_t length, const char *files, const char *over)
{
	static plan where;
	extras more = { 0 };
	folder in;
	uint8_t *table = 0, *at;
	uint32_t base, size = disc->root_size;
	int good, i;

	if (disc->grown || disc->left_over || strlen(name) >= GROWN_NAME || !make_plan(disc, length, 0, size, &where)
		|| !folder_open(disc, disc->root, size, &in))
		return 0;
	base = more.next = where.root;
	more.over = over;
	if (files || over)
		table = merge(disc, disc->root, disc->root_size, files, 0, &more, &size);
	else if ((table = malloc(sectors_for(size) * SECTOR + 1)))
		memcpy(table, in.table, sectors_for(size) * SECTOR);
	at = table ? find_entry(&in, table, "default.xbe", 0) : 0;
	folder_close(&in);
	if (!at || !make_plan(disc, length, more.next - base, size, &where))
	{
		free(table);
		extras_free(&more);
		return 0;
	}
	set_number(at + 4, where.xbe);
	set_number(at + 8, length);
	memset(disc->note, 0, NOTE);
	memcpy(disc->note, magic, 8);
	strcpy((char *)disc->note + NOTE_NAME, name);
	set_number(disc->note + NOTE_SIZE, where.size);
	set_number(disc->note + NOTE_ROOT, disc->root);
	set_number(disc->note + NOTE_CUSTOM, where.root);
	set_number(disc->note + NOTE_ROOT_SIZE, disc->root_size);
	set_number(disc->note + NOTE_CUSTOM_SIZE, size);
	set_number(disc->note + NOTE_BLOCK, where.block_at);
	set_number(disc->note + NOTE_LENGTH, where.block_length);
	memcpy(disc->note + NOTE_HEADER, where.header, 32);
	set_number(disc->note + NOTE_AT, where.at);
	memcpy(disc->note + SECTOR, where.block, 2 * SECTOR);
	note_hash(disc->note, disc->note + NOTE_HASH);

	/* from here on there is something to clean up */
	disc->left_over = 1;
	disc->put = where.size;
	good = put_nothing(disc, where.at - where.size) && image_put(disc, disc->note, NOTE)
		&& file_flush(disc->part[disc->parts - 1].from);
	for (i = 0; good && i < more.count; i++)
		good = put_extra(disc, &more.all[i]);
	good = good && image_put(disc, table, sectors_for(size) * SECTOR);
	free(table);
	extras_free(&more);
	return good;
}

int image_finish(image *disc)
{
	image_part *last = &disc->part[disc->parts - 1];
	uint32_t first, at = number(disc->note + NOTE_AT), index = 0, count, i, j, new_index;
	uint64_t size;
	uint8_t header[32], tail[TAIL] = { 0 };

	if (!disc->left_over || !put_nothing(disc, (SECTOR - (uint32_t)(disc->put - at) % SECTOR) % SECTOR))
		return 0;
	new_index = (uint32_t)disc->put;
	if (last->index)
	{
		index = (uint32_t)last->index;
		first = last->sectors;
		/* the old one, without its end */
		for (i = 0; i < first; i += count)
		{
			count = first - i < sizeof(disc->data) / 4 ? first - i : sizeof(disc->data) / 4;
			if (!file_seek(last->from, index + (uint64_t)i * 4) || !file_read(last->from, disc->data, count * 4)
				|| !image_put(disc, disc->data, count * 4))
				return 0;
		}
		/* and what came after it: no sector of that is packed */
		size = (uint64_t)(new_index - index) / SECTOR + 1;
		for (i = 0; i < size; i += count)
		{
			count = size - i < sizeof(disc->data) / 4 ? (uint32_t)size - i : sizeof(disc->data) / 4;
			for (j = 0; j < count; j++)
				set_number(disc->data + j * 4, (index + (i + j) * SECTOR) >> 2);
			if (!image_put(disc, disc->data, count * 4))
				return 0;
		}
		memcpy(header, disc->note + NOTE_HEADER, 32);
		size = (first + size - 1) * SECTOR;
		set_number(header + 8, (uint32_t)size);
		set_number(header + 12, (uint32_t)(size >> 32));
		set_number(header + 16, new_index);
		set_number(header + 20, 0);
	}
	memcpy(tail, magic, 8);
	set_number(tail + 8, at);
	if (!image_put(disc, tail, TAIL) || !file_flush(last->from))
		return 0;
	return !last->index || (file_seek(last->from, 0) && file_write(last->from, header, 32)
		&& file_flush(last->from));
}

/* only the bytes that are different: four, nearly always */
int image_switch(image *disc, int custom)
{
	const uint8_t *now = disc->note + (disc->on ? 2 : 1) * SECTOR, *then = disc->note + (custom ? 2 : 1) * SECTOR;
	uint32_t from = 0, to = number(disc->note + NOTE_LENGTH);
	file first = disc->part[0].from;

	if (!disc->grown)
		return 0;
	if (disc->on == !!custom)
		return 1;
	while (from < to && now[from] == then[from])
		from++;
	while (to > from && now[to - 1] == then[to - 1])
		to--;
	if (!file_seek(first, number(disc->note + NOTE_BLOCK) + (uint64_t)from)
		|| !file_write(first, then + from, to - from) || !file_flush(first))
		return 0;
	disc->on = !!custom;
	image_look(disc, custom);
	return 1;
}

int image_shrink(image *disc)
{
	image_part *last = &disc->part[disc->parts - 1];
	uint8_t header[32];

	if (!disc->grown && !disc->left_over)
		return 1;
	if (disc->grown && !image_switch(disc, 0))
		return 0;
	if (last->index)
	{
		if (!file_seek(last->from, 0) || !file_read(last->from, header, 32))
			return 0;
		if (memcmp(header, disc->note + NOTE_HEADER, 32) && (!file_seek(last->from, 0)
			|| !file_write(last->from, disc->note + NOTE_HEADER, 32) || !file_flush(last->from)))
			return 0;
	}
	if (!file_cut(last->from, number(disc->note + NOTE_SIZE)) || !file_flush(last->from))
		return 0;
	disc->grown = disc->left_over = 0;
	return 1;
}

static int add_room(image *disc, uint32_t sector, uint32_t size, int depth, uint64_t *room)
{
	folder in;
	entry one;
	int more;

	if (depth == DEPTH || !folder_open(disc, sector, size, &in))
		return 0;
	*room += CLUSTER;
	while ((more = folder_entry(&in, &one)) > 0)
	{
		if (one.folder)
		{
			if (!add_room(disc, one.sector, one.size, depth + 1, room))
				break;
		}
		else
			*room += ((uint64_t)one.size + CLUSTER - 1) / CLUSTER * CLUSTER;
	}
	folder_close(&in);
	return !more;
}

uint64_t image_room(image *disc)
{
	uint64_t room = 0;

	return add_room(disc, disc->root, disc->root_size, 0, &room) ? room : 0;
}

/* ---------- unpacking */

typedef struct
{
	image *disc;
	progress_call progress;
	uint64_t done, room;
} job;

static int write_file(job *work, const entry *one, const char *path)
{
	uint32_t at, length;
	file to = file_create(path);
	int error = UNPACK_OK;

	if (!to)
		return UNPACK_CANT_WRITE;
	for (at = 0; !error && at < one->size; at += length)
	{
		length = one->size - at < IMAGE_RUN * SECTOR ? one->size - at : IMAGE_RUN * SECTOR;
		if (!image_read(work->disc, one->sector + at / SECTOR, (length + SECTOR - 1) / SECTOR,
			work->disc->data))
			error = UNPACK_BROKEN;
		else if (!file_write(to, work->disc->data, length))
			error = UNPACK_CANT_WRITE;
		work->done += length;
		if (work->progress && work->progress((int)(work->done * 100 / work->room), one->name))
			error = error ? error : UNPACK_STOPPED;
	}
	if (!file_close(to) && !error)
		error = UNPACK_CANT_WRITE;
	return error;
}

static int unpack_folder(job *work, uint32_t sector, uint32_t size, const char *path, int top)
{
	char *inside = malloc(PATH_SIZE);
	entry *one = malloc(sizeof(*one));
	folder in;
	int error = UNPACK_OK, more = 0;

	if (!inside || !one || !folder_open(work->disc, sector, size, &in))
		error = UNPACK_BROKEN;
	else
	{
		if (!folder_make(path))
			error = UNPACK_CANT_WRITE;
		while (!error && (more = folder_entry(&in, one)) > 0)
		{
			if (snprintf(inside, PATH_SIZE, "%s%s%s", path, SLASH, one->name) >= PATH_SIZE)
				error = UNPACK_CANT_WRITE;
			else if (one->folder)
				error = unpack_folder(work, one->sector, one->size, inside, 0);
			else if (!top || !same(one->name, "default.xbe"))
				error = write_file(work, one, inside);
		}
		if (more < 0)
			error = UNPACK_BROKEN;
		folder_close(&in);
	}
	free(inside);
	free(one);
	return error;
}

/* only what the image has, in case there is something else in the folder */
static void delete_folder(image *disc, uint32_t sector, uint32_t size, const char *path)
{
	char *inside = malloc(PATH_SIZE);
	entry *one = malloc(sizeof(*one));
	folder in;

	if (inside && one && folder_open(disc, sector, size, &in))
	{
		while (folder_entry(&in, one) > 0)
		{
			if (snprintf(inside, PATH_SIZE, "%s%s%s", path, SLASH, one->name) >= PATH_SIZE)
				continue;
			if (one->folder)
				delete_folder(disc, one->sector, one->size, inside);
			else
				file_delete(inside);
		}
		folder_close(&in);
		folder_remove(path);
	}
	free(inside);
	free(one);
}

int image_unpack(image *disc, const char *path, progress_call progress)
{
	char name[PATH_SIZE], half[PATH_SIZE];
	job work = { disc, progress, 0, 0 };
	entry one;
	int error;

	memset(&one, 0, sizeof(one));
	strcpy(one.name, "default.xbe");
	if (snprintf(name, sizeof(name), "%s%sdefault.xbe", path, SLASH) >= PATH_SIZE - 4)
		return UNPACK_CANT_WRITE;
	snprintf(half, sizeof(half), "%s.new", name);
	/* (add_room has been through every folder once: no loops, not too deep) */
	work.room = image_room(disc);
	if (!work.room || !image_find(disc, "default.xbe", &one.sector, &one.size))
		return UNPACK_BROKEN;
	if (file_exists(name))		/* a game already: never over somebody's own files */
		return UNPACK_CANT_WRITE;
	error = unpack_folder(&work, disc->root, disc->root_size, path, 1);
	if (!error)
		error = write_file(&work, &one, half);
	if (!error && !file_move(half, name))
		error = UNPACK_CANT_WRITE;
	if (error)
	{
		file_delete(half);
		delete_folder(disc, disc->root, disc->root_size, path);
	}
	return error;
}

/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0 */

#include "image.h"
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

static int open_part(image_part *part, const char *path)
{
	uint8_t header[32];
	uint32_t size;

	memset(part, 0, sizeof(*part));
	if (!(part->from = file_open(path)))
		return 0;
	size = file_size(part->from);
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

int image_open(image *disc, const char *path)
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
		if (!open_part(&disc->part[disc->parts], name))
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
			return 1;
		}
	}
	image_close(disc);
	return 0;
}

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
	uint32_t sector, size;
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

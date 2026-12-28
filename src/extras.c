/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0 */

#include "extras.h"
#include "image.h"
#include "patches.h"
#include "unzip.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { LONGEST_NAME = 42, DEEP = 6, PIECE = 64 * 1024, BIGGEST = 64 * 1024 * 1024 };

static image disc;
static int stays_open;		/* while it goes through all of the folders */

static int lower(int one) { return one >= 'A' && one <= 'Z' ? one | 32 : one; }

static int order(const char *one, const char *two)
{
	while (*one && lower(*one) == lower(*two))
		one++, two++;
	return lower((uint8_t)*one) - lower((uint8_t)*two);
}

static int ends_with(const char *name, const char *end)
{
	size_t length = strlen(name), size = strlen(end);

	return length > size && !order(name + length - size, end);
}

static int join(char *to, const char *folder, const char *name)
{
	int length = (int)strlen(folder), slash = length && folder[length - 1] != SLASH[0];

	return snprintf(to, PATH_SIZE, "%s%s%s", folder, slash ? SLASH : "", name) < PATH_SIZE;
}

/* ---------- the browser */

static int add(places *at, const char *name, int folder)
{
	if (at->rows == PLACES || strlen(name) >= PLACE_NAME)
		return at->rows < PLACES;
	strcpy(at->row[at->rows].name, name);
	at->row[at->rows++].folder = folder;
	return 1;
}

static int from_image(void *with, const char *name, int folder, uint32_t size)
{
	(void)size;
	return add(with, name, folder);
}

static int by_kind(const void *one, const void *two)
{
	const place *a = one, *b = two;

	return a->folder != b->folder ? b->folder - a->folder : order(a->name, b->name);
}

static int open_image(const recomp_install *install)
{
	char path[PATH_SIZE];

	if (!join(path, install->folder, install->image) || !image_open(&disc, path))
		return 0;
	image_look(&disc, 0);
	return 1;
}

int places_look(places *at)
{
	char name[PATH_SIZE];
	void *state = 0;
	int folder, good = 1;

	at->rows = 0;
	if (at->inside)
	{
		if (!stays_open && !open_image(at->install))
			return 0;
		good = image_list(&disc, at->path, from_image, at);
		if (!stays_open)
			image_close(&disc);
	}
#ifdef NXDK
	else if (!at->path[0])
	{
		for (name[0] = 'E', strcpy(name + 1, ":"); name[0] <= 'N'; name[0]++)
			if (drive_room(name))
				add(at, name, 1);
	}
#endif
	else
		for (folder = 1; folder >= 0; folder--)
		{
			while (folder_next(&state, at->path, !folder, name, sizeof(name)) && add(at, name, folder))
				;
			folder_stop(&state);
		}
	qsort(at->row, at->rows, sizeof(at->row[0]), by_kind);
	for (at->folders = 0; at->folders < at->rows && at->row[at->folders].folder; at->folders++)
		;
	return good;
}

/* the folder below path with that file. What it looks through is not on the
screen, so the list has only this use. found stays "" if there is none */
static void find(places *at, const char *path, const char *name, int depth, char *found)
{
	char (*folders)[PLACE_NAME], *inside;
	int i, count = 0;

	if (found[0])
		return;
	strcpy(at->path, path);
	if (!places_look(at))
		return;
	for (i = at->folders; i < at->rows; i++)
		if (!order(at->row[i].name, name))
		{
			/* (not "": that is not found) */
			snprintf(found, PATH_SIZE, "%s", path[0] ? path : ".");
			return;
		}
	if (!depth || !at->folders || !(folders = malloc(at->folders * PLACE_NAME)))
		return;
	for (count = 0; count < at->folders; count++)
		strcpy(folders[count], at->row[count].name);
	if ((inside = malloc(PATH_SIZE)))
		for (i = 0; i < count && !found[0]; i++)
			if (join(inside, path, folders[i]) && order(folders[i], PATCH_FILES_FOLDER))
				find(at, inside, name, depth - 1, found);
	free(inside);
	free(folders);
}

int places_start(places *at, const recomp_install *install, const char *name)
{
	char found[PATH_SIZE] = "";
	const char *top = install->image[0] ? "" : install->folder;

	at->install = install;
	at->inside = install->image[0] != 0;
	if (name[0] && (!at->inside || (stays_open = open_image(install))))
		find(at, top, name, DEEP, found);
	if (stays_open)
		image_close(&disc);
	stays_open = 0;
	strcpy(at->path, !found[0] ? top : !strcmp(found, ".") ? "" : found);
	return places_look(at);
}

int places_open(places *at, int row)
{
	char path[PATH_SIZE], was[PATH_SIZE];

	if (row < 0 || row >= at->folders || !join(path, at->path, at->row[row].name))
		return 0;
	strcpy(was, at->path);
	strcpy(at->path, path);
	if (places_look(at))
		return 1;
	strcpy(at->path, was);
	places_look(at);
	return 0;
}

int places_up(places *at)
{
	char *end = strrchr(at->path, SLASH[0]);

	if (!at->path[0])
		return 0;
	if (end)
		*end = 0;
	else
		at->path[0] = 0;
	return places_look(at);
}

/* ---------- what was fetched */

/* a name for each part that the console's drives can have, and nothing that leads
out of the folder. Makes the slashes the right ones */
static int good_path(char *path)
{
	int length = 0, dots = 1;

	for (; ; path++)
	{
		if (*path == '/' || *path == '\\' || !*path)
		{
			if (!length || length > LONGEST_NAME || dots)
				return 0;
			if (!*path)
				return 1;
			*path = SLASH[0];
			length = 0;
			dots = 1;
			continue;
		}
		if ((uint8_t)*path < 32 || (uint8_t)*path > 126 || strchr("<>:\"|?*+,;=", *path))
			return 0;
		dots = dots && *path == '.';
		length++;
	}
}

static int in_zip(void *with, const char *name, const unzip_entry *entry)
{
	extras_got *got = with;
	size_t length = strlen(name);

	if (!length || name[length - 1] == '/')
		return 1;
	if (got->count == GOT || length >= GOT_NAME)
	{
		got->left_out++;
		return 1;
	}
	strcpy(got->file[got->count].name, name);
	got->file[got->count].size = entry->size;
	if (good_path(got->file[got->count].name))
		got->count++;
	else
		got->left_out++;
	return 1;
}

int extras_open(extras_got *got, const char *path, const char *name)
{
	file from = file_open(path);
	uint8_t head[4];

	memset(got, 0, sizeof(*got));
	if (!from || strlen(path) >= PATH_SIZE || strlen(name) >= GOT_NAME)
	{
		if (from)
			file_close(from);
		return 0;
	}
	strcpy(got->path, path);
	if (file_size(from) > 4 && file_read(from, head, 4) && !memcmp(head, "PK\3\4", 4))
	{
		got->zip = 1;
		if (!unzip_list(from, in_zip, got))
			got->count = 0;
	}
	else
	{
		strcpy(got->file[0].name, name);
		got->file[0].size = file_size(from);
		got->count = got->file[0].size && !ends_with(name, ".zip") && good_path(got->file[0].name);
	}
	file_close(from);
	return got->count;
}

static int digit(char one)
{
	return one >= '0' && one <= '9' ? one - '0' : lower(one) >= 'a' && lower(one) <= 'f' ? lower(one) - 'a' + 10 : -1;
}

void extras_name(char *to, int size, const char *link)
{
	const char *from = strrchr(link, '/');
	int at = 0, one;

	size = size > LONGEST_NAME + 1 ? LONGEST_NAME + 1 : size;
	for (from = from ? from + 1 : link; *from && *from != '?' && *from != '#' && at < size - 1; from++)
	{
		one = (uint8_t)*from;
		if (one == '%' && digit(from[1]) >= 0 && digit(from[2]) >= 0)
		{
			one = digit(from[1]) << 4 | digit(from[2]);
			from += 2;
		}
		to[at++] = (char)(one < 32 || one > 126 || strchr("<>:\"|?*+,;=/\\", one) ? '_' : one);
	}
	to[at] = 0;
	if (!at || to[0] == '.')
		snprintf(to, size, "file");
}

/* all the folders on the way to it */
static int make_way(char *path)
{
	char *at;
	int good = 1;

	for (at = path + 1; good && *at; at++)
		if (*at == SLASH[0] && at[-1] != ':')
		{
			*at = 0;
			good = folder_make(path);
			*at = SLASH[0];
		}
	return good;
}

/* new_path is all there: it gets its real name */
static int in_place(const char *new_path, const char *path, int keep)
{
	char old[PATH_SIZE];
	const char *name = strrchr(path, SLASH[0]);

	/* the first one is what the game came with, later ones are not */
	if (keep && file_exists(path) && name && strlen(name + 1) + 4 <= LONGEST_NAME
		&& snprintf(old, sizeof(old), "%s.old", path) < PATH_SIZE && !file_exists(old) && !file_move(path, old))
		return 0;
	return file_move(new_path, path);
}

static int copy_file(const char *from_path, const char *to_path, progress_call progress)
{
	file from = file_open(from_path), to = from ? file_create(to_path) : 0;
	uint8_t *data = malloc(PIECE);
	uint32_t at, length, size = from ? file_size(from) : 0;
	int good = to && data;

	for (at = 0; good && at < size; at += length)
	{
		length = size - at < PIECE ? size - at : PIECE;
		good = file_read(from, data, length) && file_write(to, data, length);
		if (progress)
			progress((int)((uint64_t)at * 100 / size), "putting it there");
	}
	free(data);
	if (from)
		file_close(from);
	return (to ? file_close(to) : 0) && good;
}

typedef struct
{
	const extras_got *got;
	const char *root;
	int which, skip, error, done, keep, seen;
	file zip;
	progress_call progress;
} job;

static int no_use(const char *name)
{
	static const char *const ends[] = { ".png", ".jpg", ".jpeg", ".txt", ".rtf", ".doc", ".md", ".pdf", ".bat", ".exe", ".jmp", ".pf" };
	int i;

	for (i = 0; i < (int)(sizeof(ends) / sizeof(ends[0])); i++)
		if (ends_with(name, ends[i]))
			return 1;
	return 0;
}

static int unpack_one(void *with, const char *name, const unzip_entry *entry)
{
	job *work = with;
	char mine[GOT_NAME], *path, *new_path;
	const char *put;
	uint8_t *data = 0;
	file to;
	int good;

	if (!name[0] || strlen(name) >= GOT_NAME || name[strlen(name) - 1] == '/')
		return 1;
	strcpy(mine, name);
	if (!good_path(mine))
		return 1;
	if (work->which >= 0 ? strcmp(mine, work->got->file[work->which].name) != 0 : no_use(mine))
		return 1;
	put = strrchr(mine, SLASH[0]);
	put = work->which < 0 ? mine + work->skip : put ? put + 1 : mine;
	path = malloc(PATH_SIZE);
	new_path = malloc(PATH_SIZE);
	good = path && new_path && join(path, work->root, put) && snprintf(new_path, PATH_SIZE, "%s", path) < PATH_SIZE;
	if (good)
	{
		/* (a short name: the real one may be as long as it can be) */
		char *end = strrchr(new_path, SLASH[0]);

		good = end && end + 13 < new_path + PATH_SIZE;
		if (good)
			strcpy(end + 1, "proteus.new");
	}
	if (work->progress)
		work->progress(work->got->count ? work->seen * 100 / work->got->count : -1, put);
	work->seen++;
	work->error = RECOMP_CANT_WRITE;
	if (good && (entry->size > BIGGEST || !(data = malloc(entry->size + 1))))
		work->error = RECOMP_NO_MEMORY;
	else if (good && !unzip_read(work->zip, entry, data, entry->size))
		work->error = RECOMP_BAD_PATCH;
	else if (good && make_way(path) && (to = file_create(new_path)))
	{
		good = !entry->size || file_write(to, data, entry->size);
		if (file_close(to) && good && in_place(new_path, path, work->keep))
		{
			work->error = RECOMP_OK;
			work->done++;
		}
		else
			file_delete(new_path);
	}
	free(data);
	free(path);
	free(new_path);
	return !work->error;
}

/* one folder with everything in it: that one is not wanted. Its length */
static int common(const extras_got *got)
{
	const char *end, *first = 0;
	int i;

	for (i = 0; i < got->count; i++)
	{
		if (no_use(got->file[i].name))
			continue;
		if (!first)
			first = got->file[i].name;
		end = strchr(first, SLASH[0]);
		if (!end || strncmp(first, got->file[i].name, end + 1 - first))
			return 0;
	}
	return first ? (int)(strchr(first, SLASH[0]) + 1 - first) : 0;
}

const char *extras_like(const extras_got *got, int which)
{
	int i, skip = common(got);
	const char *name;

	for (i = 0; which < 0 && i < got->count; i++)
		if (!no_use(got->file[i].name))
		{
			name = got->file[i].name + skip;
			return strchr(name, SLASH[0]) ? "" : name;
		}
	if (which < 0 || which >= got->count)
		return "";
	name = strrchr(got->file[which].name, SLASH[0]);
	return name ? name + 1 : got->file[which].name;
}

int extras_put(const extras_got *got, int which, const places *at, progress_call progress)
{
	char root[PATH_SIZE], path[PATH_SIZE], new_path[PATH_SIZE];
	job work = { got, root, which, 0, RECOMP_OK, 0, !at->inside, 0, 0, progress };

	if (at->inside)
	{
		if (!join(path, at->install->folder, PATCH_FILES_FOLDER) || !join(root, path, at->path))
			return RECOMP_CANT_WRITE;
	}
	else if (!at->path[0])
		return RECOMP_CANT_WRITE;
	else
		strcpy(root, at->path);
	if (root[strlen(root) - 1] == SLASH[0])
		root[strlen(root) - 1] = 0;
	if (!got->zip)
	{
		if (!join(path, root, got->file[0].name) || !join(new_path, root, "proteus.new") || !make_way(path)
			|| !copy_file(got->path, new_path, progress) || !in_place(new_path, path, work.keep))
		{
			file_delete(new_path);
			return RECOMP_CANT_WRITE;
		}
		return RECOMP_OK;
	}
	if (which < 0)
		work.skip = common(got);
	if (!(work.zip = file_open(got->path)))
		return RECOMP_CANT_READ;
	unzip_list(work.zip, unpack_one, &work);
	file_close(work.zip);
	return work.error ? work.error : work.done ? RECOMP_OK : RECOMP_BAD_PATCH;
}

/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

MANAGER.C: see manager.h */

#include "manager.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { PIECE = 256 * 1024 };

/* (like the xbox: A and a are the same) */
static int compare(const char *a, const char *b)
{
	while (*a && tolower((unsigned char)*a) == tolower((unsigned char)*b))
		a++, b++;
	return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

static int by_name(const void *a, const void *b)
{
	const entry *one = a, *other = b;

	return one->folder != other->folder ? other->folder - one->folder : compare(one->name, other->name);
}

static void put(manager *all, const char *name, int folder, uint32_t size)
{
	uint32_t length = strlen(name) + 1;
	entry *one = &all->list[all->count];

	if (all->count == ENTRIES || all->used + length > ENTRY_LETTERS)
	{
		all->full = 1;
		return;
	}
	memcpy(all->letters + all->used, name, length);
	one->name = all->letters + all->used;
	one->folder = folder, one->size = size, one->marked = 0;
	all->used += length;
	all->count++;
}

static void empty(manager *all, const char *path)
{
	snprintf(all->path, sizeof(all->path), "%s", path);
	all->count = all->full = all->row = all->marked = 0;
	all->used = 0;
}

static void find(manager *all, const char *pick)
{
	int i;

	for (i = 0; pick && i < all->count; i++)
		if (!compare(all->list[i].name, pick))
			all->row = i;
}

void manager_drives(manager *all, const char *drives, const char *pick)
{
	char name[3] = " :";

	empty(all, "");
	for (; *drives; drives++)
	{
		name[0] = *drives;
		put(all, name, 1, 0);
	}
	find(all, pick);
}

int manager_open(manager *all, const char *path, const char *pick)
{
	char name[260], where[PATH_SIZE], picked[64];
	void *state = 0;
	int folder;
	uint32_t size;

	/* (both can be from the list that goes away now) */
	snprintf(where, sizeof(where), "%s", path);
	snprintf(picked, sizeof(picked), "%s", pick ? pick : "");
	if (strlen(where) > 2 && what_is(where) != 2)
		return 0;
	empty(all, where);
	while (folder_look(&state, where, name, sizeof(name), &folder, &size))
		put(all, name, folder, size);
	qsort(all->list, all->count, sizeof(entry), by_name);
	find(all, picked);
	return 1;
}

void manager_split(const char *path, char *folder, const char **name)
{
	const char *slash = strrchr(path, SLASH[0]);

	if (slash)
	{
		snprintf(folder, PATH_SIZE, "%.*s", (int)(slash - path), path);
		*name = slash + 1;
	}
	else
	{
		folder[0] = 0;
		*name = path;
	}
}

int manager_join(char *to, const char *folder, const char *name)
{
	/* (the xbox takes 250 letters for all of it) */
	return snprintf(to, PATH_SIZE, "%s" SLASH "%s", folder, name) < 250;
}

const char *manager_name(const char *name)
{
	const char *c;

	if (!*name || !strcmp(name, ".") || !strcmp(name, ".."))
		return "it needs a name";
	if (strlen(name) > NAME_MOST)
		return "42 letters is the most on the xbox";
	for (c = name; *c; c++)
		if ((unsigned char)*c < 32 || strchr("<>:\"|?*/\\", *c))
			return "the xbox does not take one of those letters";
	if (c[-1] == ' ' || *name == ' ')
		return "no space at the start or the end";
	return 0;
}

/* ---------- work */

work working;
static struct { char folder[PATH_SIZE], to[PATH_SIZE]; int count, what; uint32_t used; char names[ENTRY_LETTERS]; } taken;

int work_taken(void) { return taken.count; }
int work_taken_what(void) { return taken.what; }
void work_forget(void) { taken.count = 0; }

int work_take(const manager *from, int what)
{
	int i;

	if (working.running || !from->path[0] || !from->count)
		return 0;
	taken.count = 0;
	taken.used = 0;
	taken.what = what;
	strcpy(taken.folder, from->path);
	for (i = 0; i < from->count; i++)
		if (from->marked ? from->list[i].marked : i == from->row)
		{
			strcpy(taken.names + taken.used, from->list[i].name);
			taken.used += strlen(from->list[i].name) + 1;
			taken.count++;
		}
	return taken.count;
}

/* the path all the walks go through, one letter more or less at a time */
static char from_path[PATH_SIZE + 60], to_path[PATH_SIZE + 60];
static char *buffer;
static char last_file[PATH_SIZE + 60];

static int fail(const char *why, const char *name)
{
	if (!working.trouble[0])
		snprintf(working.trouble, sizeof(working.trouble), "%s: %.42s", why, name);
	return 0;
}

/* one name longer, 0 if that is too much. The old length to go back to is in was */
static int deeper(char *path, const char *name, int *was)
{
	*was = strlen(path);
	if (*was + 1 + strlen(name) >= 250)
		return 0;
	strcat(path, SLASH);
	strcat(path, name);
	return 1;
}

/* how much there is in from_path */
static int count(int folder, uint32_t size)
{
	char name[NAME_MOST * 2];
	void *state = 0;
	int was, good = 1;

	working.all_files++;
	if (!folder)
	{
		working.all_bytes += size;
		return 1;
	}
	while (good && !working.stop && folder_look(&state, from_path, name, sizeof(name), &folder, &size))
	{
		if (!deeper(from_path, name, &was))
			good = fail("the path gets too long", name);
		else
			good = count(folder, size);
		from_path[was] = 0;
	}
	folder_stop(&state);
	return good;
}

/* from_path goes away, with all that is in it */
static int wipe(int folder, int counted)
{
	char name[NAME_MOST * 2];
	int was, good = 1, inside;
	uint32_t size;

	while (folder && good)
	{
		void *state = 0;

		if (counted && working.stop)
			return 0;
		/* (always the first one: what is behind it moves when that goes) */
		if (!folder_look(&state, from_path, name, sizeof(name), &inside, &size))
			break;
		folder_stop(&state);
		if (!deeper(from_path, name, &was))
			return fail("the path is too long", name);
		good = wipe(inside, counted);
		from_path[was] = 0;
	}
	if (!good)
		return 0;
	if (!(folder ? folder_remove(from_path) : file_delete(from_path)))
		return fail("could not delete", strrchr(from_path, SLASH[0]) + 1);
	if (counted)
		working.files++;
	return 1;
}

static int copy_file(const char *name)
{
	file in = file_open(from_path), out;
	uint32_t left;
	int good = 1;

	if (!in)
		return fail("could not open", name);
	if (!(out = file_create(to_path)))
	{
		file_leave(in);
		return fail("could not make", name);
	}
	snprintf(last_file, sizeof(last_file), "%s", to_path);
	for (left = file_size(in); left && good; )
	{
		uint32_t part = left < PIECE ? left : PIECE;

		if (working.stop)
			good = 0;
		else if (!file_read(in, buffer, part))
			good = fail("could not read", name);
		else if (!file_write(out, buffer, part))
			good = fail("could not write, is the drive full?", name);
		left -= part;
		working.bytes += part;
	}
	file_leave(in);
	if (!file_leave(out) && good)
		good = fail("could not write", name);
	return good;
}

/* from_path to to_path, that is not there yet */
static int copy(int folder)
{
	char name[NAME_MOST * 2];
	void *state = 0;
	int was, to_was, good = 1, inside;
	uint32_t size;
	const char *last = strrchr(from_path, SLASH[0]) + 1;

	snprintf(working.name, sizeof(working.name), "%s", last);
	if (!folder)
		good = copy_file(last);
	else
	{
		if (!folder_make(to_path))
			return fail("could not make", last);
		while (good && !working.stop && folder_look(&state, from_path, name, sizeof(name), &inside, &size))
		{
			if (!deeper(from_path, name, &was))
				good = fail("the path gets too long", name);
			else
			{
				if (!deeper(to_path, name, &to_was))
					good = fail("the path gets too long there", name);
				else
					good = copy(inside);
				to_path[to_was] = 0;
			}
			from_path[was] = 0;
		}
		folder_stop(&state);
	}
	if (good && !working.stop)
		working.files++;
	return good && !working.stop;
}

int work_ready(const char *to)
{
	const char *name = taken.names;
	int i;

	if (working.running || !taken.count)
		return 0;
	memset(&working, 0, sizeof(working));
	working.what = taken.what;
	snprintf(taken.to, sizeof(taken.to), "%s", to ? to : "");
	for (i = 0; i < taken.count; i++, name += strlen(name) + 1)
	{
		if (!manager_join(from_path, taken.folder, name) || !what_is(from_path))
			return fail("its not there any more", name);
		if (taken.what == WORK_DELETE)
			continue;
		if (!to || !*to)
			return fail("not in here", name);
		if (!manager_join(to_path, to, name))
			return fail("the path gets too long there", name);
		/* (into itself it would never end) */
		if (!compare(to_path, from_path))
			return fail("its in here already", name);
		{
			char part[PATH_SIZE + 60];
			size_t length = strlen(from_path);

			snprintf(part, sizeof(part), "%.*s", (int)length, to);
			if (!compare(part, from_path) && (!to[length] || to[length] == SLASH[0]))
				return fail("it cant go into itself", name);
		}
		if (what_is(to_path))
			return fail("theres one w that name already", name);
	}
	working.running = 1;
	return 1;
}

void work_run(void)
{
	const char *name = taken.names;
	int i, good = 1, same = tolower((unsigned char)taken.folder[0]) == tolower((unsigned char)taken.to[0]) && taken.what == WORK_MOVE;

	last_file[0] = 0;
	buffer = taken.what == WORK_DELETE || same ? 0 : malloc(PIECE);
	if (!buffer && taken.what != WORK_DELETE && !same)
		good = fail("no memory left", name);
	/* on one drive only the name changes, thats done in a moment */
	for (i = 0; good && !same && i < taken.count; i++, name += strlen(name) + 1)
	{
		void *state = 0;
		char one[NAME_MOST * 2];
		int folder;
		uint32_t size = 0;

		manager_join(from_path, taken.folder, name);
		folder = what_is(from_path) == 2;
		if (!folder)
			while (folder_look(&state, taken.folder, one, sizeof(one), &folder, &size) && (folder || strcmp(one, name)))
				;
		folder_stop(&state);
		folder = what_is(from_path) == 2;
		good = count(folder, size) && !working.stop;
	}
	if (good && buffer && working.all_bytes > drive_room(taken.to))
		good = fail("not enough room there for", taken.names);
	for (i = 0, name = taken.names; good && i < taken.count; i++, name += strlen(name) + 1)
	{
		int folder;

		manager_join(from_path, taken.folder, name);
		folder = what_is(from_path) == 2;
		snprintf(working.name, sizeof(working.name), "%s", name);
		if (taken.what == WORK_DELETE)
		{
			good = wipe(folder, 1);
			continue;
		}
		manager_join(to_path, taken.to, name);
		if (same)
		{
			good = file_move(from_path, to_path) || fail("could not move", name);
			working.files++;
			continue;
		}
		good = copy(folder);
		if (good && last_file[0])
		{
			/* its really on the drive before the old one may go */
			file last = file_change(last_file);

			if (!last || !file_close(last))
				good = fail("could not write", name);
		}
		if (good && taken.what == WORK_MOVE)
			good = wipe(folder, 0);
		else if (!good)
		{
			/* half a game is no use to anybody. It was not there before, so its all ours */
			char kept[sizeof(working.trouble)];

			strcpy(kept, working.trouble);
			manager_join(from_path, taken.to, name);
			if (what_is(from_path))
				wipe(what_is(from_path) == 2, 0);
			strcpy(working.trouble, kept);
		}
	}
	free(buffer);
	buffer = 0;
	taken.count = 0;
	working.good = good && !working.stop;
	working.running = 0;
	working.done = 1;
}

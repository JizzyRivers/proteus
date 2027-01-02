/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

FILMS.C: see films.h */

#include "films.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FIRST_LINE "pharos films 1"
enum { DEEP = 5, NAME = 120 };

void films_begin(films *all) { all->count = all->full = 0, all->used = 0; }

static const char *keep(films *all, const char *words)
{
	uint32_t length = strlen(words) + 1;
	char *to = all->letters + all->used;

	if (length > FILM_LETTERS - all->used)
		return 0;
	memcpy(to, words, length);
	all->used += length;
	return to;
}

static void add(films *all, const char *file, const char *starts, const char *name, int kind)
{
	film *one = &all->list[all->count];
	uint32_t used = all->used;

	if (all->count == FILMS || !(one->folder = keep(all, file)) || !(one->starts = keep(all, starts)) || !(one->name = keep(all, name)))
	{
		all->used = used;
		all->full = 1;
		return;
	}
	one->kind = (uint8_t)kind;
	all->count++;
}

/* names are written in many ways: "Halo - Combat Evolved (Usa)" n "halo_combat evolved" are the same */
static void plain(char *to, int size, const char *folder)
{
	char name[PATH_SIZE];
	int length = 0, i;

	library_name(name, sizeof(name), folder);
	for (i = 0; name[i] && length < size - 1; i++)
		if (isalnum((unsigned char)name[i]) || (name[i] & 0x80))
			to[length++] = (char)tolower((unsigned char)name[i]);
	to[length] = 0;
}

/* the folder that a default.cfg talks about: "G:/Games/Carve (Usa-Pal)/Default.xbe" */
static void starts_of(char *to, int size, const char *cfg)
{
	file in = file_open(cfg);
	uint32_t length;
	char *last = 0;
	int i;

	to[0] = 0;
	if (!in)
		return;
	length = file_size(in);
	length = length < (uint32_t)size ? length : (uint32_t)size - 1;
	if (!file_read(in, to, length))
		length = 0;
	file_close(in);
	to[length] = 0;
	for (i = 0; to[i] && to[i] != '\r' && to[i] != '\n'; i++)
	{
		if (to[i] == '/' || to[i] == '\\')
		{
			to[i] = SLASH[0];
			last = to + i;
		}
		if ((unsigned char)to[i] < 32)
			break;
	}
	to[i] = 0;
	if (last && last < to + i)
		*last = 0;
	else
		to[0] = 0;
}

static int same(const char *a, const char *b)
{
	for (; *a && tolower((unsigned char)*a) == tolower((unsigned char)*b); a++, b++)
		;
	return !*a && !*b;
}

static int ends(const char *name, const char *with)
{
	int length = strlen(name), part = strlen(with);

	return length >= part && same(name + length - part, with);
}

static int kind_of(const char *top)
{
	return same(top, "Xbox") ? KIND_GAME : same(top, "OpenBOR") ? KIND_OPENBOR : same(top, "Homebrew") ? KIND_HOMEBREW : KIND_EMULATOR;
}

static void look(films *all, const char *folder, int kind, int deep, progress_call progress, int *stopped)
{
	char name[NAME], path[PATH_SIZE], found[NAME] = "", starts[PATH_SIZE] = "", letters[NAME];
	void *state = 0;
	uint32_t bytes;
	int is_folder;

	if (progress && progress(-1, folder))
		*stopped = 1;
	while (!*stopped && folder_look(&state, folder, name, sizeof(name), &is_folder, &bytes))
	{
		if (name[0] == '.' || snprintf(path, sizeof(path), "%s" SLASH "%s", folder, name) >= (int)sizeof(path))
			continue;
		if (is_folder && deep < DEEP)
			look(all, path, deep ? kind : kind_of(name), deep + 1, progress, stopped);
		else if (!is_folder && ends(name, ".xmv") && (!found[0] || same(name, "FolderArt.xmv")))
			strcpy(found, name);
		else if (!is_folder && same(name, "default.cfg"))
			starts_of(starts, sizeof(starts), path);
	}
	folder_stop(&state);
	if (!found[0] || !deep || snprintf(path, sizeof(path), "%s" SLASH "%s", folder, found) >= (int)sizeof(path))
		return;
	plain(letters, sizeof(letters), folder);
	add(all, path, starts, letters, kind);
}

void films_look(films *all, const char *root, progress_call progress, int *stopped) { look(all, root, KINDS, 0, progress, stopped); }

/* ---------- the list on the drive: a line for each, w tabs in between */

int films_save(const films *all, const char *path)
{
	char line[PATH_SIZE * 2 + NAME + 20];
	file out = file_create(path);
	int good = !!out, i;

	good = good && file_write(out, FIRST_LINE "\n", strlen(FIRST_LINE) + 1);
	for (i = 0; i < all->count && good; i++)
	{
		const film *one = &all->list[i];
		int length = snprintf(line, sizeof(line), "%d\t%s\t%s\t%s\n", one->kind, one->name, one->folder, one->starts);

		good = length < (int)sizeof(line) && file_write(out, line, length);
	}
	/* (without this line it is not whole) */
	good = good && file_write(out, "end\n", 4);
	if (out)
		good &= file_close(out);
	return good;
}

int films_load(films *all, const char *path)
{
	file in = file_open(path);
	uint32_t size = in ? file_size(in) : 0;
	char *text = size && size < 4 * 1024 * 1024 ? malloc(size + 1) : 0, *line, *next, *part[4];
	int good = text && file_read(in, text, size), whole = 0, i;

	films_begin(all);
	if (in)
		file_close(in);
	if (good)
	{
		text[size] = 0;
		good = !strncmp(text, FIRST_LINE "\n", strlen(FIRST_LINE) + 1);
	}
	for (line = good ? text + strlen(FIRST_LINE) + 1 : 0; line && *line && !whole; line = next)
	{
		if ((next = strchr(line, '\n')))
			*next++ = 0;
		if (!strcmp(line, "end"))
			whole = 1;
		for (i = 0; i < 4 && line; i++)
		{
			part[i] = line;
			if ((line = strchr(line, '\t')))
				*line++ = 0;
		}
		if (i == 4 && strlen(part[2]) < PATH_SIZE)
			add(all, part[2], part[3], part[1], atoi(part[0]));
	}
	free(text);
	if (!whole)
		films_begin(all);
	return whole;
}

/* ---------- */

static int beside(const char *folder, const char *more, char *path, int size)
{
	return snprintf(path, size, "%s" SLASH "%s", folder, more) < size && file_exists(path);
}

int films_find(const films *all, const char *folder, int kind, char *path, int size)
{
	char letters[NAME];
	const film *best = 0;
	int i, best_points = 0;

	if (beside(folder, "FolderArt.xmv", path, size) || beside(folder, "_resources" SLASH "media" SLASH "preview.xmv", path, size))
		return 1;
	path[0] = 0;
	if (!all)
		return 0;
	plain(letters, sizeof(letters), folder);
	for (i = 0; i < all->count; i++)
	{
		const film *one = &all->list[i];
		int points = one->starts[0] && same(one->starts, folder) ? 4 : 0;

		/* (a name alone is only enough for the same kind: there are games n emulators that r called the same) */
		if (!points && letters[0] && one->kind == kind && !strcmp(one->name, letters))
			points = 2;
		if (points && one->kind == kind)
			points++;
		if (points > best_points)
			best = one, best_points = points;
	}
	return best && snprintf(path, size, "%s", best->folder) < size;
}

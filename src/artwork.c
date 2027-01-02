/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

ARTWORK.C: see artwork.h */

#include "artwork.h"
#include "files.h"
#include "library.h"
#include "shop.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { NAME = 100, ALIKE = 85 };

int artwork_read(artwork *all, char *text)
{
	char *line, *next, *end, *name;

	all->count = 0;
	all->text = text;
	for (line = text; line && *line; line = next)
	{
		unsigned long id = 0;

		if ((next = strchr(line, '\n')))
			*next++ = 0;
		line[strcspn(line, "\r")] = 0;
		if (!(name = strchr(line, '|')))
			continue;
		/* ("n/a": only its name can say it) */
		end = name;
		if (name - line == 8)
			id = strtoul(line, &end, 16);
		/* (a name that leads somewhere else is none) */
		if (end != name++ || !strchr(name, '\\') || strstr(name, "..") || strchr(name, '/') || all->count == ARTWORK_ROWS)
			continue;
		all->row[all->count].id = (uint32_t)id;
		all->row[all->count++].name = name;
	}
	if (!all->count)
		artwork_free(all);
	return all->count;
}

void artwork_free(artwork *all)
{
	free(all->text);
	all->text = 0;
	all->count = 0;
}

int artwork_who(const char *xbe, uint32_t *id, char title[ARTWORK_TITLE])
{
	file from = file_open(xbe);
	uint32_t base, at;
	uint16_t wide[ARTWORK_TITLE - 1];
	char magic[4];
	int i, good;

	title[0] = 0;
	if (!from)
		return 0;
	good = file_read(from, magic, 4) && !memcmp(magic, "XBEH", 4) && file_seek(from, 0x104) && file_read(from, &base, 4) && file_seek(from, 0x118)
		&& file_read(from, &at, 4) && at > base && at - base < file_size(from) && file_seek(from, at - base + 8) && file_read(from, id, 4)
		&& file_read(from, wide, sizeof(wide));
	file_close(from);
	for (i = 0; good && i < ARTWORK_TITLE - 1 && wide[i]; i++)
		title[i] = wide[i] < 128 ? (char)wide[i] : ' ';
	if (good)
		title[i] = 0;
	return good;
}

/* only letters n digits, small */
static void plain(char *to, const char *name)
{
	char short_name[PATH_SIZE];
	int length = 0, i;

	library_name(short_name, sizeof(short_name), name);
	for (i = 0; short_name[i] && length < NAME - 1; i++)
		if (isalnum((unsigned char)short_name[i]))
			to[length++] = (char)tolower((unsigned char)short_name[i]);
	to[length] = 0;
}

/* how much of two names is the same, in percent */
static int alike(const char *a, const char *b)
{
	int row[NAME], x, y, before, above, wide = strlen(a), high = strlen(b), most = wide > high ? wide : high;

	if (!wide || !high)
		return 0;
	for (x = 0; x <= wide; x++)
		row[x] = x;
	for (y = 1; y <= high; y++)
	{
		before = row[0];
		row[0] = y;
		for (x = 1; x <= wide; x++)
		{
			int least = before + (a[x - 1] != b[y - 1]);

			above = row[x];
			least = above + 1 < least ? above + 1 : least;
			least = row[x - 1] + 1 < least ? row[x - 1] + 1 : least;
			row[x] = least;
			before = above;
		}
	}
	return (most - row[wide]) * 100 / most;
}

/* the parts of the world that a folder can say, n where that is on the server */
static int same_region(const char *folder, const char *row)
{
	static const struct { const char *says, *place; } parts[] = { { "pal", "pal\\" }, { "jpn", "jpn\\" }, { "jap", "jpn\\" }, { "usa", "ntsc\\" }, { "glo", "ntsc\\" } };
	const char *open = strrchr(folder, '(');
	unsigned i, k;

	for (i = 0; open && i < sizeof(parts) / sizeof(parts[0]); i++)
	{
		for (k = 0; k < 3 && tolower((unsigned char)open[1 + k]) == parts[i].says[k]; k++)
			;
		if (k == 3)
			return !strncmp(row, parts[i].place, strlen(parts[i].place));
	}
	return 0;
}

/* what was in a box in a shop */
static int of_shop(const char *row) { return !strncmp(row, "ntsc\\", 5) || !strncmp(row, "pal\\", 4) || !strncmp(row, "jpn\\", 4); }

int artwork_find(const artwork *all, uint32_t id, const char *folder, const char *title)
{
	char from_folder[NAME], from_title[NAME], from_row[NAME];
	/* (the ones that were sold have the letters of who made them in front. N the others took any number, often the same) */
	int sold = isupper(id >> 24) && isalnum(id >> 16 & 255), i, same = 0, last = -1, best = -1, best_points = 0;

	plain(from_folder, folder);
	plain(from_title, title);
	for (i = 0; i < all->count; i++)
	{
		const char *name = strchr(all->row[i].name, '\\') + 1;
		int points, other;

		plain(from_row, name);
		if (!id || all->row[i].id != id)
		{
			/* (one w the same name to the letter will do, when it is the same kind of thing) */
			if (best_points < 2 && from_row[0] && (!strcmp(from_row, from_folder) || !strcmp(from_row, from_title)) && of_shop(all->row[i].name) == sold)
				if ((points = 1 + same_region(folder, all->row[i].name)) > best_points)
					best = i, best_points = points;
			continue;
		}
		same++, last = i;
		points = alike(from_folder, from_row);
		other = alike(from_title, from_row);
		points = (points > other ? points : other) * 2;
		if (points < ALIKE * 2)
			continue;
		points += same_region(folder, all->row[i].name);
		if (points > best_points)
			best = i, best_points = points;
	}
	return best_points > 2 ? best : same == 1 && sold ? last : best;
}

int artwork_link(const artwork *all, int row, char *link, int size)
{
	static const char hex[] = "0123456789ABCDEF";
	int at = snprintf(link, size, "%s", ARTWORK_SITE);
	const char *from;

	for (from = all->row[row].name; *from && at < size - 4; from++)
	{
		unsigned char c = (unsigned char)*from;

		if (isalnum(c) || strchr("-._~", c))
			link[at++] = (char)c;
		else if (c == '\\')
			link[at++] = '/';
		else
			link[at++] = '%', link[at++] = hex[c >> 4], link[at++] = hex[c & 15];
	}
	return !*from && snprintf(link + at, size - at, "/_resources.zip") < size - at;
}

int artwork_missing(const char *folder)
{
	char path[PATH_SIZE];

	return snprintf(path, sizeof(path), "%s" SLASH "_resources", folder) < (int)sizeof(path) && !what_is(path);
}

const char *artwork_put(const char *zip, const char *folder)
{
	char work[PATH_SIZE], from[PATH_SIZE], to[PATH_SIZE];
	const char *wrong;

	if (snprintf(work, sizeof(work), "%s" SLASH "_art.tmp", folder) >= (int)sizeof(work) - 60)
		return "its path is too long";
	snprintf(from, sizeof(from), "%s" SLASH "_resources", work);
	snprintf(to, sizeof(to), "%s" SLASH "_resources", folder);
	/* (one that was broken off, by a restart or so) */
	if (what_is(work) == 2)
		shop_wipe(work);
	wrong = shop_unpack_extra(zip, work, 0);
	if (!wrong && what_is(from) != 2)
		wrong = "there was nothing in it";
	if (!wrong && (what_is(to) || !file_move(from, to)))
		wrong = "could not put it there";
	shop_wipe(work);
	return wrong;
}

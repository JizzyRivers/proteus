/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

LIBRARY.C: see library.h */

#include "library.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* where people keep them. Every folder in there with a default.xbe is one */
static const struct { const char *folder; int kind; } places_to_look[] =
{
	{ "Games", KIND_GAME }, { "Chihiro", KIND_GAME },
	{ "Emulators", KIND_EMULATOR }, { "Emulators (ReduX)", KIND_EMULATOR }, { "Emus", KIND_EMULATOR },
	{ "Homebrew", KIND_HOMEBREW }, { "Ports", KIND_HOMEBREW }, { "Demos", KIND_HOMEBREW },
	{ "OpenBOR", KIND_OPENBOR },
	{ "Apps", KIND_APP }, { "Applications", KIND_APP }, { "Dashboards", KIND_APP }
};
enum { PLACES_TO_LOOK = sizeof(places_to_look) / sizeof(places_to_look[0]) };

#define HEADER "proteus library 1\n"

static int same(char a, char b) { return tolower((unsigned char)a) == tolower((unsigned char)b); }

static int starts(const char *text, const char *with)
{
	while (*with)
		if (!same(*text++, *with++))
			return 0;
	return 1;
}

static int compare(const char *a, const char *b)
{
	while (*a && same(*a, *b))
		a++, b++;
	return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

static int contains(const char *text, const char *part)
{
	for (; *text; text++)
		if (starts(text, part))
			return 1;
	return !*part;
}

/* ---------- names */

static int is_region(const char *words, int length)
{
	static const char *const regions[] = { "usa", "europe", "japan", "world", "asia", "korea", "germany", "france",
		"spain", "italy", "uk", "australia", "ntsc", "pal", "ntsc-u", "ntsc-j", "region free", "en", "glo", "jpn",
		"usa-jpn", "usa-pal", "jpn-pal" };
	unsigned i;

	while (length > 0)
	{
		int part = 0, good = 0;

		while (part < length && words[part] != ',')
			part++;
		for (i = 0; i < sizeof(regions) / sizeof(regions[0]); i++)
			good |= (int)strlen(regions[i]) == part && starts(words, regions[i]);
		/* (languages: En,Fr,De) */
		if (!good && !(part == 2 && isalpha((unsigned char)words[0]) && isalpha((unsigned char)words[1])))
			return 0;
		words += part;
		length -= part;
		while (length > 0 && (*words == ',' || *words == ' '))
			words++, length--;
	}
	return 1;
}

void library_name(char *name, int size, const char *folder)
{
	const char *begin = strrchr(folder, SLASH[0]);
	int length = 0, joined = 0, i;

	begin = begin ? begin + 1 : folder;
	if (starts(begin, "Xbox_Xbrew_") || starts(begin, "XBOX_XBOR_"))
	{
		begin += starts(begin, "Xbox_Xbrew_") ? 11 : 10;
		joined = 1;
	}
	for (i = 0; begin[i] && length < size - 2; i++)
	{
		char c = begin[i] == '_' ? ' ' : begin[i], before = i ? begin[i - 1] : ' ', after = begin[i + 1];

		/* AlienVsPredator, ATaleOfVengeance, but not DNA or 3D */
		if (joined && i && isupper((unsigned char)c) && (islower((unsigned char)before)
			|| (isupper((unsigned char)before) && islower((unsigned char)after))
			|| (isdigit((unsigned char)before) && islower((unsigned char)after))))
			name[length++] = ' ';
		name[length++] = c;
	}
	name[length] = 0;
	while (length && name[length - 1] == ')')
	{
		char *open = strrchr(name, '(');

		if (!open || open == name || !is_region(open + 1, (int)(name + length - 1 - (open + 1))))
			break;
		length = (int)(open - name);
		while (length && name[length - 1] == ' ')
			length--;
		name[length] = 0;
	}
	if (!name[0])
		snprintf(name, size, "%s", folder);
}

/* ---------- finding them */

void library_begin(library *all)
{
	all->count = all->full = all->shown_count = 0;
	all->used = 0;
}

static const char *keep(library *all, const char *string)
{
	uint32_t length = (uint32_t)strlen(string) + 1;
	char *place = all->letters + all->used;

	if (length > sizeof(all->letters) - all->used)
		return 0;
	memcpy(place, string, length);
	all->used += length;
	return place;
}

void library_add(library *all, const char *folder, const char *name, int kind)
{
	program *one = &all->list[all->count];
	uint32_t before = all->used;

	if (all->count < PROGRAMS)
	{
		memset(one, 0, sizeof(*one));
		one->kind = (uint8_t)kind;
		if ((one->folder = keep(all, folder)) && (one->name = keep(all, name)))
		{
			all->count++;
			return;
		}
	}
	all->used = before;
	all->full = 1;
}

static void add(library *all, const char *folder, int kind)
{
	char name[PATH_SIZE];

	library_name(name, sizeof(name), folder);
	library_add(all, folder, name, kind);
}

static int startable(const char *folder)
{
	char xbe[PATH_SIZE + 16];

	snprintf(xbe, sizeof(xbe), "%s" SLASH "default.xbe", folder);
	return file_exists(xbe);
}

void library_look(library *all, const char *drive, int sure, progress_call progress, int *stopped)
{
	char root[PATH_SIZE], folder[PATH_SIZE], name[PATH_SIZE];
	int i;

	for (i = 0; i < PLACES_TO_LOOK && !*stopped; i++)
	{
		void *state = 0;

		snprintf(root, sizeof(root), "%s" SLASH "%s", drive, places_to_look[i].folder);
		while (folder_next(&state, root, 0, name, sizeof(name)))
		{
			/* (a path the Xbox could not start anyway) */
			if (name[0] == '.' || snprintf(folder, sizeof(folder), "%s" SLASH "%s", root, name) >= (int)sizeof(folder))
				continue;
			if (!sure || startable(folder))
				add(all, folder, places_to_look[i].kind);
			if (progress && progress(-1, root))
			{
				*stopped = 1;
				folder_stop(&state);
				break;
			}
		}
	}
}

static int by_name(const void *a, const void *b)
{
	const program *one = a, *other = b;
	int order = compare(one->name, other->name);

	return order ? order : compare(one->folder, other->folder);
}

void library_finish(library *all)
{
	qsort(all->list, all->count, sizeof(all->list[0]), by_name);
}

int library_check(const library *all, int which) { return startable(all->list[which].folder); }

int library_drop(library *all, const uint8_t *gone)
{
	int i, left = 0, had = all->count;

	for (i = 0; i < had; i++)
		if (!gone[i])
			all->list[left++] = all->list[i];
	all->count = left;
	all->shown_count = 0;
	return had - left;
}

/* ---------- the list on the drive: a line for each, "0F:\\Games\\That One" */

static char *read_all(const char *path, uint32_t *size)
{
	file from = file_exists(path) ? file_open(path) : 0;
	char *text = 0;

	if (!from)
		return 0;
	*size = file_size(from);
	if (*size < 4 * 1024 * 1024 && (text = malloc(*size + 1)))
	{
		if (file_read(from, text, *size))
			text[*size] = 0;
		else
		{
			free(text);
			text = 0;
		}
	}
	file_close(from);
	return text;
}

/* the next line, 0 at the end. A last one without its end was cut off */
static char *line(char **at)
{
	char *begin = *at, *end = strchr(begin, '\n');

	if (!end)
		return 0;
	*end = 0;
	if (end > begin && end[-1] == '\r')
		end[-1] = 0;
	*at = end + 1;
	return begin;
}

int library_load(library *all, const char *path)
{
	uint32_t size;
	char *text = read_all(path, &size), *at, *one;
	int count = -1, good;

	library_begin(all);
	if (!text)
		return 0;
	at = text;
	if (!strncmp(text, HEADER, strlen(HEADER)))
	{
		at += strlen(HEADER);
		/* how many there are: a list that is cut off is of no use */
		if ((one = line(&at)))
			count = atoi(one);
		while (count >= 0 && (one = line(&at)))
			if (one[0] >= '0' && one[0] < '0' + KINDS && one[1])
				add(all, one + 1, one[0] - '0');
	}
	free(text);
	good = count > 0 && all->count == count;
	if (!good)
		library_begin(all);
	else
		library_finish(all);
	return good;
}

/* first beside it, so there always is a whole one */
typedef struct { file to; int good; uint32_t length; char path[PATH_SIZE], beside[PATH_SIZE + 4], waiting[8192]; } writing;

static int begin_file(writing *out, const char *path)
{
	snprintf(out->path, sizeof(out->path), "%s", path);
	snprintf(out->beside, sizeof(out->beside), "%s.new", path);
	out->to = file_create(out->beside);
	out->good = out->to != 0;
	out->length = 0;
	return out->good;
}

static void write_waiting(writing *out)
{
	if (out->good && out->length)
		out->good = file_write(out->to, out->waiting, out->length);
	out->length = 0;
}

/* (every write is a turn of the drive: a list of 1500 took seconds, line by line) */
static void put(writing *out, const char *words)
{
	uint32_t length = (uint32_t)strlen(words);

	if (out->length + length > sizeof(out->waiting))
		write_waiting(out);
	memcpy(out->waiting + out->length, words, length);
	out->length += length;
}

static int end_file(writing *out)
{
	if (!out->to)
		return 0;
	write_waiting(out);
	out->good = file_close(out->to) && out->good && file_move(out->beside, out->path);
	if (!out->good)
		file_delete(out->beside);
	return out->good;
}

int library_save(const library *all, const char *path)
{
	writing out;
	char words[PATH_SIZE + 8];
	int i;

	if (!begin_file(&out, path))
		return 0;
	snprintf(words, sizeof(words), HEADER "%d\n", all->count);
	put(&out, words);
	for (i = 0; i < all->count; i++)
	{
		snprintf(words, sizeof(words), "%d%s\n", all->list[i].kind, all->list[i].folder);
		put(&out, words);
	}
	return end_file(&out);
}

/* ---------- favourites and the last ones: "*folder" and "+folder", newest first */

static program *with_folder(library *all, const char *folder)
{
	int i;

	for (i = 0; i < all->count; i++)
		if (!compare(all->list[i].folder, folder))
			return &all->list[i];
	return 0;
}

void library_load_marks(library *all, const char *path)
{
	uint32_t size;
	char *text = read_all(path, &size), *at = text, *one;
	program *found;
	int i, recent = 0;

	for (i = 0; i < all->count; i++)
		all->list[i].favourite = all->list[i].recent = 0;
	if (!text)
		return;
	while ((one = line(&at)))
	{
		if ((one[0] != '*' && one[0] != '+') || !(found = with_folder(all, one + 1)))
			continue;
		if (one[0] == '*')
			found->favourite = 1;
		else if (!found->recent && recent < RECENT)
			found->recent = (uint8_t)++recent;
	}
	free(text);
}

int library_save_marks(const library *all, const char *path)
{
	writing out;
	char words[PATH_SIZE + 8];
	int i, at;

	if (!begin_file(&out, path))
		return 0;
	for (i = 0; i < all->count; i++)
		if (all->list[i].favourite)
		{
			snprintf(words, sizeof(words), "*%s\n", all->list[i].folder);
			put(&out, words);
		}
	for (at = 1; at <= RECENT; at++)
		for (i = 0; i < all->count; i++)
			if (all->list[i].recent == at)
			{
				snprintf(words, sizeof(words), "+%s\n", all->list[i].folder);
				put(&out, words);
			}
	return end_file(&out);
}

void library_played(library *all, int which)
{
	int i, was = all->list[which].recent;

	for (i = 0; i < all->count; i++)
	{
		uint8_t *recent = &all->list[i].recent;

		if (*recent && (!was || *recent < was) && ++*recent > RECENT)
			*recent = 0;
	}
	all->list[which].recent = 1;
}

/* ---------- looking at them */

static int on_shelf(const program *one, int shelf)
{
	switch (shelf)
	{
	case SHELF_RECENT: return one->recent != 0;
	case SHELF_FAVOURITES: return one->favourite;
	case SHELF_ALL: return 1;
	default: return one->kind == shelf - SHELF_KIND;
	}
}

void library_show(library *all, int shelf, const char *search)
{
	int i, at;

	all->shown_count = 0;
	if (shelf == SHELF_RECENT)
	{
		for (at = 1; at <= RECENT; at++)
			for (i = 0; i < all->count; i++)
				if (all->list[i].recent == at && contains(all->list[i].name, search))
					all->shown[all->shown_count++] = (uint16_t)i;
		return;
	}
	for (i = 0; i < all->count; i++)
		if (on_shelf(&all->list[i], shelf) && contains(all->list[i].name, search))
			all->shown[all->shown_count++] = (uint16_t)i;
}

/* all numbers and signs count as one letter */
static int letter(const library *all, int row)
{
	int c = tolower((unsigned char)all->list[all->shown[row]].name[0]);

	return isalpha(c) ? c : '#';
}

int library_letter(const library *all, int row, int way)
{
	int last = all->shown_count - 1, now;

	if (last < 0)
		return 0;
	now = letter(all, row);
	while (row >= 0 && row <= last && letter(all, row) == now)
		row += way;
	if (way > 0)
		return row > last ? 0 : row;
	row = row < 0 ? last : row;
	while (row && letter(all, row - 1) == letter(all, row))
		row--;
	return row;
}

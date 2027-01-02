/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

SHOP.C: see shop.h */

#include "shop.h"
#include "unzip.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------- JSON, only as much as the store sends */

static const char *blanks(const char *at) { return at + strspn(at, " \t\r\n"); }

/* at is the first ", it says what is behind the last one */
static const char *over_text(const char *at)
{
	for (at++; *at && *at != '"'; at++)
		if (*at == '\\' && !*++at)
			return 0;
	return *at ? at + 1 : 0;
}

/* what is behind this value, 0 if it breaks off */
static const char *over(const char *at)
{
	int deep = 0;

	do
	{
		at = blanks(at);
		if (!*at)
			return 0;
		if (*at == '"')
		{
			if (!(at = over_text(at)))
				return 0;
		}
		else if (*at == '{' || *at == '[')
		{
			deep++;
			at++;
		}
		else if (*at == '}' || *at == ']')
		{
			if (--deep < 0)
				return 0;
			at++;
		}
		else if (*at == ',' || *at == ':')
			at++;
		else
			at += strcspn(at, " \t\r\n,:{}[]\"");
	} while (deep);
	return at;
}

/* the value of this key in an object, 0 if there is none */
static const char *member(const char *object, const char *key)
{
	size_t length = strlen(key);
	const char *at, *name;

	if (!object || *(at = blanks(object)) != '{')
		return 0;
	for (at = blanks(at + 1); *at == '"'; at = blanks(at + 1))
	{
		name = at + 1;
		if (!(at = over_text(at)) || *(at = blanks(at)) != ':')
			return 0;
		at = blanks(at + 1);
		if (!strncmp(name, key, length) && name[length] == '"')
			return at;
		if (!(at = over(at)) || *(at = blanks(at)) != ',')
			return 0;
	}
	return 0;
}

/* the first one in a list, n the one after that. 0: no more */
static const char *first(const char *list)
{
	const char *at = list ? blanks(list) : "";

	return *at == '[' && *(at = blanks(at + 1)) && *at != ']' ? at : 0;
}

static const char *next(const char *one)
{
	return (one = over(one)) && *(one = blanks(one)) == ',' ? blanks(one + 1) : 0;
}

static unsigned hex4(const char *at)
{
	unsigned value = 0;
	int i, c;

	for (i = 0; i < 4; i++)
	{
		c = tolower((unsigned char)at[i]);
		if (!isxdigit(c))
			return 0;
		value = value << 4 | (unsigned)(isdigit(c) ? c - '0' : c - 'a' + 10);
	}
	return value;
}

/* the letters the screens have: nearly all of what people write has one that is close */
static char plain(unsigned code)
{
	static const char latin[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";

	if (code < 127)
		return code < ' ' ? ' ' : (char)code;
	if (code >= 0xC0 && code <= 0xFF)
		return latin[code - 0xC0];
	if (code == 0xA0)
		return ' ';
	if (code == 0x2018 || code == 0x2019 || code == 0xB4)
		return '\'';
	if (code == 0x201C || code == 0x201D)
		return '"';
	if (code >= 0x2010 && code <= 0x2015)
		return '-';
	if (code == 0x2022 || code == 0xB7)
		return '*';
	return '?';
}

/* a text without its marks, every row of blanks as one. How long it is, "" if it is none */
static int text_of(const char *at, char *out, int size)
{
	int length = 0;
	unsigned code, more;
	char c;

	out[0] = 0;
	if (!at || *at != '"')
		return 0;
	for (at++; *at && *at != '"' && length < size - 1; at++)
	{
		code = (unsigned char)*at;
		if (code == '\\')
		{
			if (!*++at)
				break;
			code = *at == 'n' || *at == 'r' || *at == 't' || *at == 'b' || *at == 'f' ? ' ' : (unsigned char)*at;
			if (*at == 'u')
			{
				code = hex4(at + 1);
				if (!code)
					break;
				at += 4;
				/* (the second half of a letter that has two) */
				if (code >= 0xDC00 && code < 0xE000)
					continue;
			}
		}
		else if (code >= 0xC0)
		{
			more = code >= 0xF0 ? 3 : code >= 0xE0 ? 2 : 1;
			code &= 0x3F >> more;
			for (; more && ((unsigned char)at[1] & 0xC0) == 0x80; more--)
				code = code << 6 | ((unsigned char)*++at & 0x3F);
		}
		c = plain(code);
		/* (three dots that are one letter) */
		if (code == 0x2026)
			c = '.';
		if (c != ' ' || (length && out[length - 1] != ' '))
			out[length++] = c;
	}
	while (length && out[length - 1] == ' ')
		length--;
	out[length] = 0;
	return length;
}

static uint32_t number_of(const char *at)
{
	return at && isdigit((unsigned char)*at) && strspn(at, "0123456789") < 11 ? (uint32_t)strtoul(at, 0, 10) : 0;
}

static int is_id(const char *id)
{
	return *id && strspn(id, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") == strlen(id);
}

/* ---------- what there is */

static int compare(const char *one, const char *two)
{
	int a, b;

	do
	{
		a = tolower((unsigned char)*one++);
		b = tolower((unsigned char)*two++);
	} while (a && a == b);
	return a - b;
}

static int contains(const char *name, const char *search)
{
	size_t length = strlen(search), i;

	for (; ; name++)
	{
		for (i = 0; i < length && tolower((unsigned char)name[i]) == tolower((unsigned char)search[i]); i++)
			;
		if (i == length)
			return 1;
		if (!*name)
			return 0;
	}
}

void shop_begin(shop *all)
{
	all->count = all->kinds = all->shown_count = 0;
	all->used = 0;
}

static const char *keep(shop *all, const char *value)
{
	char *to = all->letters + all->used;

	all->used += (uint32_t)text_of(value, to, (int)(SHOP_LETTERS - all->used)) + 1;
	return to;
}

int shop_add(shop *all, const char *text)
{
	const char *one = blanks(text);
	char kind[24];
	shop_app *app;
	int count = 0, i;

	if (*one != '[')
		return -1;
	for (one = first(one); one; one = next(one), count++)
	{
		/* (the longest description there is has to fit in what is left) */
		if (all->count == SHOP_APPS || SHOP_LETTERS - all->used < 8192)
			break;
		app = &all->list[all->count];
		app->id = keep(all, member(one, "id"));
		app->name = keep(all, member(one, "name"));
		if (!is_id(app->id) || strlen(app->id) >= SHOP_ID || !app->name[0])
			continue;
		/* (somebody put one in while the pages came: the last one of the page before is there twice) */
		for (i = 0; i < all->count && strcmp(all->list[i].id, app->id); i++)
			;
		if (i < all->count)
			continue;
		app->maker = keep(all, member(one, "author"));
		app->newest = keep(all, member(one, "latest_version"));
		app->words = keep(all, member(one, "description"));
		text_of(member(one, "category"), kind, sizeof(kind));
		for (i = 0; i < all->kinds && strcmp(all->kind[i], kind); i++)
			;
		if (i == all->kinds && i < SHOP_KINDS)
			strcpy(all->kind[all->kinds++], kind);
		app->kind = (uint8_t)(i < SHOP_KINDS ? i : SHOP_KINDS - 1);
		app->here = SHOP_NOT_HERE;
		all->count++;
	}
	return count;
}

static int by_name(const void *one, const void *two)
{
	return compare(((const shop_app *)one)->name, ((const shop_app *)two)->name);
}

void shop_finish(shop *all)
{
	qsort(all->list, (size_t)all->count, sizeof(all->list[0]), by_name);
	shop_show(all, -1, "");
}

void shop_show(shop *all, int kind, const char *search)
{
	int i;

	all->shown_count = 0;
	for (i = 0; i < all->count; i++)
		if ((kind == -1 || (kind == -2 ? all->list[i].here != SHOP_NOT_HERE : all->list[i].kind == kind))
			&& (contains(all->list[i].name, search) || contains(all->list[i].maker, search)))
			all->shown[all->shown_count++] = (uint16_t)i;
}

/* ---------- one of them */

static int is_zip(const char *name)
{
	size_t length = strlen(name);

	return length > 4 && !compare(name + length - 4, ".zip");
}

int shop_newest(shop_version *to, const char *text, const char *kind)
{
	const char *one = first(member(text, "versions")), *file, *extra, *need;
	char name[200], type[16];
	uint32_t size;
	int i, length;

	memset(to, 0, sizeof(*to));
	to->which = -1;
	text_of(member(text, "id"), to->id, sizeof(to->id));
	if (!is_id(to->id) || !one)
		return 0;
	text_of(member(one, "id"), to->version_id, sizeof(to->version_id));
	if (!is_id(to->version_id))
		return 0;
	text_of(member(one, "version"), to->version, sizeof(to->version));
	text_of(member(one, "release_date"), to->date, sizeof(to->date));
	text_of(member(one, "changelog"), to->news, sizeof(to->news));
	/* what somebody has to have for it: "Halo: Combat Evolved (US), ..." */
	for (need = first(member(text, "requires")), length = 0; need && length < (int)sizeof(to->needs) - 1; need = next(need))
	{
		text_of(member(need, "name"), name, sizeof(name));
		if (!name[0])
			continue;
		length += snprintf(to->needs + length, sizeof(to->needs) - (size_t)length, "%s%s", length ? ", " : "", name);
		if (length < (int)sizeof(to->needs) - 1 && text_of(member(need, "versions"), name, sizeof(name)))
			length += snprintf(to->needs + length, sizeof(to->needs) - (size_t)length, " (%s)", name);
	}
	/* the biggest .zip: some have the source or an older one next to it */
	for (file = first(member(one, "downloads")), i = 0; file; file = next(file), i++)
	{
		text_of(member(file, "type"), type, sizeof(type));
		text_of(member(file, "url"), name, sizeof(name));
		size = number_of(member(file, "sizeBytes"));
		if (!strcmp(type, "LOCAL_FILE") && is_zip(name) && size > to->size)
		{
			to->which = i;
			to->size = size;
		}
	}
	extra = member(text, "resources");
	if (extra && *extra == '{')
	{
		text_of(member(extra, "url"), to->extra, sizeof(to->extra));
		to->extra_size = number_of(member(extra, "sizeBytes"));
		if (strncmp(to->extra, "/api/resources/", 15) || !is_id(to->extra + 15))
			to->extra[0] = 0;
	}
	if (!strcmp(kind, "Firmware"))
		strcpy(to->refuse, "thats for ur modchip or ur bios, get it on a pc");
	else if (member(one, "install") && *member(one, "install") == '{')
		strcpy(to->refuse, "its a part of another game, that game gets it itself");
	else if (to->which < 0)
		strcpy(to->refuse, "theres no .zip of it in the store, get it on a pc");
	return 1;
}

/* ---------- what is on the drives */

static char *read_all(const char *path, uint32_t most)
{
	file in = file_exists(path) ? file_open(path) : 0;
	uint32_t size;
	char *text = 0;

	if (!in)
		return 0;
	size = file_size(in);
	if (size <= most && (text = malloc(size + 1)))
	{
		text[size] = 0;
		if (!file_read(in, text, size))
		{
			free(text);
			text = 0;
		}
	}
	file_close(in);
	return text;
}

enum { RECORDS = 256 * 1024 };

/* cuts the next line up in its three words. 0: no more */
static int record(char **at, char *word[3])
{
	char *end;
	int i;

	while (**at)
	{
		word[0] = *at;
		end = *at + strcspn(*at, "\r\n");
		*at = end + strspn(end, "\r\n");
		*end = 0;
		for (i = 1; i < 3 && (end = strchr(word[i - 1], '\t')); i++)
		{
			*end = 0;
			word[i] = end + 1;
		}
		if (i == 3)
			return 1;
	}
	return 0;
}

static int is_there(const char *folder)
{
	char path[PATH_SIZE + 16];

	snprintf(path, sizeof(path), "%s" SLASH "default.xbe", folder);
	return file_exists(path);
}

void shop_look(shop *all, const char *records)
{
	char *text = read_all(records, RECORDS), *at = text, *word[3];
	int i;

	for (i = 0; i < all->count; i++)
		all->list[i].here = SHOP_NOT_HERE;
	while (text && record(&at, word))
		for (i = 0; i < all->count; i++)
			if (!strcmp(all->list[i].id, word[0]) && is_there(word[2]))
				all->list[i].here = !all->list[i].newest[0] || !strcmp(all->list[i].newest, word[1]) ? SHOP_HERE : SHOP_OLD;
	free(text);
}

int shop_where(const char *records, const char *id, char folder[PATH_SIZE])
{
	char *text = read_all(records, RECORDS), *at = text, *word[3];
	int found = 0;

	while (text && !found && record(&at, word))
		if (!strcmp(word[0], id) && strlen(word[2]) < PATH_SIZE && is_there(word[2]))
		{
			strcpy(folder, word[2]);
			found = 1;
		}
	free(text);
	return found;
}

int shop_record(const char *records, const char *id, const char *version_id, const char *folder)
{
	char *text = read_all(records, RECORDS), *at = text, *word[3], beside[PATH_SIZE + 8], line[PATH_SIZE + 2 * SHOP_ID + 8];
	file out;
	int good;

	snprintf(beside, sizeof(beside), "%s.new", records);
	if (!(out = file_create(beside)))
	{
		free(text);
		return 0;
	}
	snprintf(line, sizeof(line), "%s\t%s\t%s\n", id, version_id, folder);
	good = file_write(out, line, (uint32_t)strlen(line));
	while (text && good && record(&at, word))
		if (strcmp(word[0], id))
		{
			snprintf(line, sizeof(line), "%s\t%s\t%s\n", word[0], word[1], word[2]);
			good = file_write(out, line, (uint32_t)strlen(line));
		}
	good = file_close(out) && good && file_move(beside, records);
	if (!good)
		file_delete(beside);
	free(text);
	return good;
}

const char *shop_place(const char *kind)
{
	static const char *const places[][2] = { { "Games", "Games" }, { "Recomps", "Games" }, { "Emulators", "Emulators" },
		{ "Dashboards", "Dashboards" } };
	unsigned i;

	for (i = 0; i < sizeof(places) / sizeof(places[0]); i++)
		if (!strcmp(kind, places[i][0]))
			return places[i][1];
	return "Apps";
}

enum { FATX_NAME = 42 };

/* what the drive of an Xbox takes in a name */
static int fits(unsigned char c) { return c >= ' ' && !strchr("\"*+,/:;<=>?\\|", c); }

int shop_folder(char folder[PATH_SIZE], const char *place, const char *name)
{
	char safe[FATX_NAME + 1];
	int length = 0, i;

	for (; *name && length < FATX_NAME - 4; name++)
		if (fits((unsigned char)*name) && (*name != ' ' || (length && safe[length - 1] != ' ')))
			safe[length++] = *name;
		else if (!fits((unsigned char)*name) && *name != '?' && length && safe[length - 1] != ' ')
			safe[length++] = ' ';
	while (length && (safe[length - 1] == ' ' || safe[length - 1] == '.'))
		length--;
	safe[length] = 0;
	if (!length || safe[0] == '.')
		return 0;
	for (i = 1; i < 100; i++)
	{
		if (snprintf(folder, PATH_SIZE, i > 1 ? "%s" SLASH "%s %d" : "%s" SLASH "%s", place, safe, i) >= PATH_SIZE)
			return 0;
		if (!what_is(folder))
			return 1;
	}
	return 0;
}

/* ---------- unpacking */

typedef struct
{
	file zip;
	const char *folder;
	progress_call progress;
	shop_done *done;
	char program[256];		/* what becomes default.xbe, as it is in the zip */
	int deep, same;			/* how many folders it is in, n how many there are like it */
	int is_default, update, extra, now_the_program;
	size_t prefix;			/* of it, that all have in front */
	uint64_t size, out;
	const char *wrong, *what;
} unpacking;

static int is_slash(char c) { return c == '/' || c == '\\'; }

static const char *last_part(const char *name)
{
	const char *at = name;

	for (; *name; name++)
		if (is_slash(*name))
			at = name + 1;
	return at;
}

static int depth(const char *name)
{
	int count = 0;

	for (; *name; name++)
		count += is_slash(*name);
	return count;
}

/* which one starts it: the default.xbe that is the least deep, or else the only .xbe there is at that depth */
static int find_program(void *with, const char *name, const unzip_entry *entry)
{
	unpacking *work = with;
	const char *last = last_part(name);
	size_t length = strlen(last);
	int deep = depth(name), is_default = !compare(last, "default.xbe");

	if (length < 5 || compare(last + length - 4, ".xbe") || !entry->size)
		return 1;
	if (!work->program[0] || is_default > work->is_default || (is_default == work->is_default && deep < work->deep))
	{
		snprintf(work->program, sizeof(work->program), "%s", name);
		work->prefix = (size_t)(last - name);
		work->deep = deep;
		work->is_default = is_default;
		work->same = 1;
	}
	else if (is_default == work->is_default && deep == work->deep)
		work->same++;
	return 1;
}

/* where it goes: 0 if it is not for here. 2: it is, but the drive cannot have a name like that */
static int place_of(const unpacking *work, const char *name, char *path, size_t size)
{
	size_t length = (size_t)snprintf(path, size, "%s", work->folder), i;

	if (strncmp(name, work->program, work->prefix))
		return 0;
	name += work->prefix;
	if (!*name || is_slash(name[strlen(name) - 1]))
		return 0;
	/* (pictures n words: only into their own places, whatever else is in it) */
	if (work->extra && strncmp(name, "_resources", 10) && strchr(name, '/'))
		return 0;
	if (work->extra && !compare(last_part(name) + (strlen(last_part(name)) < 4 ? 0 : strlen(last_part(name)) - 4), ".xbe"))
		return 0;
	while (*name)
	{
		for (i = 0; name[i] && !is_slash(name[i]); i++)
			if (!fits((unsigned char)name[i]))
				return 2;
		/* (nothing leaves the folder) */
		if (!i || (i <= 2 && name[0] == '.' && (i == 1 || name[1] == '.')))
			return 2;
		if (i > FATX_NAME || length + i + 2 > size)
			return 2;
		path[length++] = SLASH[0];
		memcpy(path + length, name, i);
		length += i;
		path[length] = 0;
		name += i;
		if (*name)
		{
			/* (the folder is there from the file before, mostly) */
			if (!folder_make(path))
				return 2;
			name++;
		}
	}
	return 1;
}

static int count_one(void *with, const char *name, const unzip_entry *entry)
{
	unpacking *work = with;

	if (!strncmp(name, work->program, work->prefix))
		/* (the drive gives it whole pieces) */
		work->size += ((uint64_t)entry->size + 0x7FFF) & ~(uint64_t)0x7FFF;
	return 1;
}

static int further(void *with, uint32_t more)
{
	unpacking *work = with;

	work->out += more;
	if (work->progress && work->progress(work->size ? (int)(work->out * 100 / work->size) : -1, work->what))
		work->wrong = "stopped";
	return work->wrong != 0;
}

/* what somebody may have changed himself */
static int is_setting(const char *path)
{
	static const char *const ends[] = { ".ini", ".cfg", ".conf", ".config" };
	size_t length = strlen(path), i, size;

	for (i = 0; i < sizeof(ends) / sizeof(ends[0]); i++)
	{
		size = strlen(ends[i]);
		if (length > size && !compare(path + length - size, ends[i]))
			return 1;
	}
	return 0;
}

static int unpack_one(void *with, const char *name, const unzip_entry *entry)
{
	unpacking *work = with;
	char path[PATH_SIZE], beside[PATH_SIZE + 8];
	int is_program = !work->extra && !strcmp(name, work->program), place, good;
	file out;

	if (is_program != work->now_the_program)
		return 1;
	if (is_program)
		snprintf(path, sizeof(path), "%s" SLASH "default.xbe", work->folder);
	else
	{
		place = place_of(work, name, path, sizeof(path));
		if (place == 2)
			work->done->left_out++;
		if (place != 1)
			return 1;
	}
	if (work->update && is_setting(path) && file_exists(path) && strlen(last_part(path)) + 4 <= FATX_NAME)
	{
		snprintf(beside, sizeof(beside), "%s.old", path);
		file_move(path, beside);
	}
	/* (the one that was there stays till this one is whole) */
	snprintf(beside, sizeof(beside), "%s", path);
	if (is_program)
		snprintf(beside, sizeof(beside), "%s" SLASH "default.new", work->folder);
	work->what = last_part(name);
	if (!(out = file_create(beside)))
	{
		work->wrong = "could not write it to the drive";
		return 0;
	}
	good = unzip_save(work->zip, entry, out, further, work);
	/* (only the last one waits till it is all on the drive: there can be thousands) */
	good = (is_program ? file_close(out) : file_leave(out)) && good;
	if (good && is_program)
		good = file_move(beside, path);
	if (!good)
	{
		file_delete(beside);
		if (!work->wrong)
			work->wrong = "it broke while unpacking. is the drive full? try again";
		return 0;
	}
	work->done->files++;
	return 1;
}

/* a folder that was made here, with all that is in it */
static void wipe(const char *folder, int deep)
{
	char path[PATH_SIZE * 2], name[PATH_SIZE];
	void *state = 0;
	int is_folder, rounds;
	uint32_t size;

	if (deep > 20)
		return;
	/* (begin again after each one: what is being gone through must not change) */
	for (rounds = 0; rounds < 100000 && folder_look(&state, folder, name, sizeof(name), &is_folder, &size); rounds++)
	{
		folder_stop(&state);
		if (snprintf(path, sizeof(path), "%s" SLASH "%s", folder, name) >= PATH_SIZE)
			return;
		if (is_folder)
			wipe(path, deep + 1);
		else
			file_delete(path);
		if (what_is(path))
			return;
	}
	folder_remove(folder);
}

void shop_wipe(const char *folder) { wipe(folder, 0); }

static const char NOT_A_ZIP[] = "that file is broken. try again";

static const char *unpack(unpacking *work, const char *zip)
{
	char place[PATH_SIZE], *end;

	/* (F:\Games is not there on every drive) */
	snprintf(place, sizeof(place), "%s", work->folder);
	if ((end = strrchr(place, SLASH[0])))
		*end = 0;
	folder_make(place);
	if (!(work->zip = file_open(zip)))
		return NOT_A_ZIP;
	if (!work->extra && !unzip_list(work->zip, find_program, work))
		work->wrong = NOT_A_ZIP;
	else if (!work->extra && !work->program[0])
		work->wrong = "theres no program in it, get it on a pc";
	else if (!work->extra && !work->is_default && work->same > 1)
		work->wrong = "it has more than one program in it, get it on a pc";
	else if (!unzip_list(work->zip, count_one, work))
		work->wrong = NOT_A_ZIP;
	else if (drive_room(place) < work->size + 1024 * 1024)
		work->wrong = "theres not enough room on that drive";
	if (!work->wrong && !folder_make(work->folder))
		work->wrong = "could not make a folder for it";
	if (!work->wrong && !unzip_list(work->zip, unpack_one, work) && !work->wrong)
		work->wrong = NOT_A_ZIP;
	/* the program comes last: with it there all the rest is */
	work->now_the_program = 1;
	if (!work->wrong && !work->extra && !unzip_list(work->zip, unpack_one, work) && !work->wrong)
		work->wrong = NOT_A_ZIP;
	file_close(work->zip);
	return work->wrong;
}

const char *shop_unpack(const char *zip, const char *folder, int update, progress_call progress, shop_done *done)
{
	unpacking work = { .folder = folder, .progress = progress, .done = done, .update = update };

	memset(done, 0, sizeof(*done));
	if (!update && what_is(folder))
		return "theres something in that place already";
	unpack(&work, zip);
	done->more = work.same - 1;
	if (work.wrong && !update && what_is(folder) == 2)
		wipe(folder, 0);
	return work.wrong;
}

const char *shop_unpack_extra(const char *zip, const char *folder, progress_call progress)
{
	shop_done done = { 0, 0, 0 };
	unpacking work = { .folder = folder, .progress = progress, .done = &done, .extra = 1, .update = 1 };

	return unpack(&work, zip);
}

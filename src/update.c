/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

UPDATE.C: see update.h */

#include "update.h"

#include "files.h"
#include "newest.h"
#include "recomp.h"
#include "unzip.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* the same as recomp.c, for the ones it takes */
#define IN_RELEASE "release:"
enum { INI = 4096, ANSWER = 256 * 1024, NAME = 40, LINK = 700, WHERE = 200 };

typedef struct
{
	char repo[100], version[NEWEST_VERSION], file[NAME + 1];
	int patches, whole;
	int early;	/* its pre-releases count too: some people only make those */
	char patch[RECOMP_PATCHES][NAME + 1];
	char from[RECOMP_PATCHES][WHERE];	/* where that one is in the repo, "" for the release */
} about;

static int put(char *to, int size, const char *folder, const char *name)
{
	return snprintf(to, (size_t)size, "%s%s%s", folder, SLASH, name) < size;
}

/* all of a small file, for free() */
static char *all_of(const char *path, uint32_t most)
{
	file from = file_open(path);
	uint32_t size = from ? file_size(from) : 0;
	char *text = from && size < most ? malloc(size + 1) : 0;

	if (text && !file_read(from, text, size))
	{
		free(text);
		text = 0;
	}
	if (from)
		file_close(from);
	if (text)
		text[size] = 0;
	return text;
}

/* a name that stays in its folder */
static int plain(const char *name)
{
	size_t length = strlen(name);

	return length > 4 && length <= NAME && name[0] != '.' && strspn(name,
		"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-") == length;
}

/* who/what, and nothing that makes it another address */
static int is_repo(const char *repo)
{
	const char *bar = strchr(repo, '/');

	return bar && bar != repo && bar[1] && !strchr(bar + 1, '/') && !strstr(repo, "..") && strspn(repo,
		"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-/") == strlen(repo);
}

static int is_key(const char *line, const char *key, char *value, int size)
{
	size_t length = strlen(key);
	const char *end;

	line += strspn(line, " \t");
	if (strncmp(line, key, length) || !strchr(" \t=", line[length]) || !line[length])
		return 0;
	line += length;
	line += strspn(line, " \t");
	if (*line != '=')
		return 0;
	line++;
	line += strspn(line, " \t");
	for (end = line + strcspn(line, "\r\n"); end > line && (end[-1] == ' ' || end[-1] == '\t'); end--)
		;
	if (end - line >= size)
		return 0;
	memcpy(value, line, (size_t)(end - line));
	value[end - line] = 0;
	return 1;
}

static int read_about(about *to, const char *text)
{
	char value[300], *name;
	char from[RECOMP_PATCHES][300];
	int i, j, froms = 0;
	size_t length;

	memset(to, 0, sizeof(*to));
	for (; text; text = strchr(text, '\n'), text = text ? text + 1 : 0)
	{
		if (is_key(text, "repo", value, sizeof(value)) && strlen(value) < sizeof(to->repo))
			strcpy(to->repo, value);
		else if (is_key(text, "version", value, sizeof(value)) && strlen(value) < sizeof(to->version))
			strcpy(to->version, value);
		else if (is_key(text, "file", value, sizeof(value)) && strlen(value) <= NAME)
			strcpy(to->file, value);
		else if (is_key(text, "xbe", value, sizeof(value)))
			to->whole = 1;
		else if (is_key(text, "early", value, sizeof(value)))
			to->early = !strcmp(value, "yes");
		else if (is_key(text, "from", value, sizeof(value)) && froms < RECOMP_PATCHES)
			strcpy(from[froms++], value);
		else if (is_key(text, "patch", value, sizeof(value)))
		{
			if (to->patches == RECOMP_PATCHES || !plain(value))
				return 0;
			strcpy(to->patch[to->patches++], value);
		}
	}
	for (i = 0; i < froms; i++)
	{
		length = strcspn(from[i], " \t");
		if (!from[i][length])
			return 0;
		from[i][length] = 0;
		name = from[i] + length + 1;
		name += strspn(name, " \t");
		if (strstr(name, "..") || strlen(name) >= WHERE)
			return 0;
		for (j = 0; j < to->patches && strcmp(to->patch[j], from[i]); j++)
			;
		if (j < to->patches)
			strcpy(to->from[j], name);
	}
	return is_repo(to->repo) && to->file[0] && to->patches && !to->whole;
}

/* the lines a recomp.ini has to have for an update that is not there to have */
static int is_there(const about *is, const char *folder)
{
	char path[PATH_SIZE];
	int i;

	for (i = 0; i < is->patches; i++)
		if (!put(path, sizeof(path), folder, is->patch[i]) || !file_exists(path))
			return 0;
	return 1;
}

/* everything but letters, digits and the usual signs as %20 */
static int add_path(char *link, int size, const char *path)
{
	int at = (int)strlen(link);

	for (; *path; path++)
	{
		if (at + 4 > size)
			return 0;
		if (strchr("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-/", *path))
			link[at++] = *path;
		else
			at += snprintf(link + at, 4, "%%%02X", (unsigned char)*path);
	}
	link[at] = 0;
	return 1;
}

/* is that name what the pattern says? A * is any number of letters, also none */
static int fits(const char *name, const char *pattern)
{
	const char *star = 0, *from = 0;

	while (*name)
	{
		if (*pattern == '*')
		{
			star = pattern++;
			from = name;
		}
		else if (*pattern == *name)
		{
			pattern++;
			name++;
		}
		else if (star)
		{
			pattern = star + 1;
			name = ++from;
		}
		else
			return 0;
	}
	while (*pattern == '*')
		pattern++;
	return !*pattern;
}

/* the one file of the release that is called like that */
static int find_file(const char *answer, const char *pattern, char *name, int size)
{
	static const char key[] = "\"browser_download_url\"";
	const char *at = answer, *end, *last;
	int found = 0;

	while ((at = strstr(at, key)))
	{
		at += sizeof(key) - 1;
		at += strspn(at, " \t\r\n:");
		if (*at++ != '"')
			continue;
		end = at + strcspn(at, "\"");
		for (last = end; last > at && last[-1] != '/'; last--)
			;
		if (end - last >= size)
			continue;
		if (found)
		{
			/* (two of them: no telling which) */
			char other[WHERE];

			memcpy(other, last, (size_t)(end - last));
			other[end - last] = 0;
			if (fits(other, pattern))
				return 0;
			continue;
		}
		memcpy(name, last, (size_t)(end - last));
		name[end - last] = 0;
		found = name[0] && fits(name, pattern) && strspn(name,
			"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-") == strlen(name);
	}
	return found;
}

typedef struct { file zip; const char *pattern, *to; int found, good; } inside;

static int take_out(void *with, const char *name, const unzip_entry *entry)
{
	inside *work = with;
	uint8_t *data;
	file to;

	if (!fits(name, work->pattern) || work->found++)
		return 1;
	data = entry->size && entry->size <= 16 * 1024 * 1024 ? malloc(entry->size) : 0;
	if (data && unzip_read(work->zip, entry, data, entry->size) && (to = file_create(work->to)))
	{
		work->good = file_write(to, data, entry->size);
		work->good = file_close(to) && work->good;
	}
	free(data);
	return 1;
}

/* from = ... release:pattern or release:pattern|pattern inside. had is the .zip that is in new\zip.tmp already:
often there is one patch in it for each version of the game */
static int get_named(const about *is, const char *tag, const char *answer, const char *from, const char *new,
	const char *to, char had[WHERE], update_get get)
{
	char link[LINK], pattern[WHERE], name[WHERE], zip[PATH_SIZE], *in;
	inside work = { 0, 0, to, 0, 0 };

	strcpy(pattern, from + strlen(IN_RELEASE));
	if ((in = strchr(pattern, '|')))
		*in++ = 0;
	if (!find_file(answer, pattern, name, sizeof(name)))
		return 0;
	snprintf(link, sizeof(link), "https://github.com/%s/releases/download/%s/%s", is->repo, tag, name);
	if (!in)
		return get(link, to);
	if (!put(zip, sizeof(zip), new, "zip.tmp"))
		return 0;
	if (strcmp(had, name))
	{
		had[0] = 0;
		if (!get(link, zip))
			return 0;
		strcpy(had, name);
	}
	work.pattern = in;
	if (!(work.zip = file_open(zip)))
		return 0;
	if (!unzip_list(work.zip, take_out, &work))
		work.good = 0;
	file_close(work.zip);
	return work.good && work.found == 1;
}

static void throw_away(const char *folder)
{
	char name[PATH_SIZE], path[PATH_SIZE];
	void *state;
	int i;

	/* (one at a time: a folder that changes while it is read can leave some out) */
	for (i = 0; i < 40; i++)
	{
		state = 0;
		if (!folder_next(&state, folder, 1, name, sizeof(name)))
			break;
		folder_stop(&state);
		if (!put(path, sizeof(path), folder, name) || !file_delete(path))
			break;
	}
	folder_remove(folder);
}

/* the tag of the release, and the version in it */
static int read_tag(const char *answer, char tag[60], char version[NEWEST_VERSION])
{
	const char *at = strstr(answer, "\"tag_name\"");
	size_t length;

	if (!at || !(at = strchr(at + 10, ':')) || !(at = strchr(at, '"')))
		return 0;
	length = strcspn(++at, "\"");
	if (!length || length >= 60 || strspn(at, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-") != length)
		return 0;
	memcpy(tag, at, length);
	tag[length] = 0;
	at = tag + strcspn(tag, "0123456789");
	if (!*at || strlen(at) >= NEWEST_VERSION)
		return 0;
	strcpy(version, at);
	return 1;
}

static int has_file(const char *answer, const char *name)
{
	const char *at = answer;
	size_t length = strlen(name);

	while ((at = strstr(at, "\"name\"")))
	{
		at += 6;
		at += strspn(at, " \t\r\n:");
		if (*at == '"' && !strncmp(at + 1, name, length) && at[1 + length] == '"')
			return 1;
	}
	return 0;
}

/* its recomp.ini with the version and repo in it that it has to have */
static int write_ini(const char *path, const char *text, const char *version, const char *repo)
{
	char value[300];
	const char *end;
	file to = file_create(path);
	int good = to != 0, any = 0, length;

	for (; good && *text; text = end)
	{
		end = text + strcspn(text, "\n");
		end += *end == '\n';
		if (is_key(text, "version", value, sizeof(value)))
		{
			length = snprintf(value, sizeof(value), "version = %s\n", version);
			good = file_write(to, value, (uint32_t)length);
			continue;
		}
		any |= is_key(text, "repo", value, sizeof(value));
		good = file_write(to, text, (uint32_t)(end - text)) && (end[-1] == '\n' || file_write(to, "\n", 1));
	}
	if (good && !any)
	{
		length = snprintf(value, sizeof(value), "repo = %s\n", repo);
		good = file_write(to, value, (uint32_t)length);
	}
	return to && file_close(to) && good;
}

/* the version of a whole one that came an earlier time and nobody took yet, "" if there is none that is any use */
static void left_over(const char *new, const char *than, char version[NEWEST_VERSION])
{
	char path[PATH_SIZE], *text;
	about is;

	version[0] = 0;
	if (!put(path, sizeof(path), new, "recomp.ini") || !file_exists(path) || !(text = all_of(path, INI)))
		return;
	if (read_about(&is, text) && newest_newer(is.version, than) && recomp_good(new))
		strcpy(version, is.version);
	free(text);
}

/* 1: there is a whole new one in new */
static int fetch_one(const char *folder, update_get get)
{
	char path[PATH_SIZE], new[PATH_SIZE], link[LINK], tag[60], version[NEWEST_VERSION], left[NEWEST_VERSION] = "", had[WHERE] = "";
	char *mine, *theirs = 0, *answer = 0;
	about *old = malloc(sizeof(*old) * 2), *is = old ? old + 1 : 0;
	int i, good, missing;

	mine = put(path, sizeof(path), folder, "recomp.ini") ? all_of(path, INI) : 0;
	good = old && mine && read_about(old, mine) && put(new, sizeof(new), folder, "new");
	missing = good && !is_there(old, folder);
	if (good)
	{
		if (!missing)
			left_over(new, old->version, left);
		/* (half of one from the last time) */
		if (!left[0])
			throw_away(new);
		snprintf(link, sizeof(link), "https://api.github.com/repos/%s/releases%s", old->repo,
			old->early ? "?per_page=1" : "/latest");
		good = folder_make(new) && put(path, sizeof(path), new, "answer.tmp") && get(link, path)
			&& (answer = all_of(path, ANSWER)) && read_tag(answer, tag, version)
			&& (missing || newest_newer(version, old->version));
	}
	/* it is here already: that one, or there is no telling if it is still the newest */
	if (left[0] && (!good || !newest_newer(version, left)))
	{
		if (put(path, sizeof(path), new, "answer.tmp"))
			file_delete(path);
		free(old);
		free(mine);
		free(answer);
		return 1;
	}
	if (left[0])
	{
		throw_away(new);
		good = folder_make(new);
	}
	if (good && has_file(answer, "recomp.ini"))
	{
		snprintf(link, sizeof(link), "https://github.com/%s/releases/download/%s/recomp.ini", old->repo, tag);
		good = put(path, sizeof(path), new, "ini.tmp") && get(link, path) && (theirs = all_of(path, INI)) != 0;
	}
	/* the last thing it writes: without it, it is only half of one */
	good = good && put(path, sizeof(path), new, "ini.tmp") && write_ini(path, theirs ? theirs : mine, version, old->repo);
	free(theirs);
	theirs = good ? all_of(path, INI) : 0;
	/* (another name for its xbe would leave the old one in the game) */
	good = theirs && read_about(is, theirs) && !strcmp(is->file, old->file) && !strcmp(is->repo, old->repo);
	for (i = 0; good && i < is->patches; i++)
	{
		if (!strncmp(is->from[i], IN_RELEASE, strlen(IN_RELEASE)))
		{
			good = put(path, sizeof(path), new, is->patch[i])
				&& get_named(is, tag, answer, is->from[i], new, path, had, get);
			continue;
		}
		if (is->from[i][0])
		{
			snprintf(link, sizeof(link), "https://raw.githubusercontent.com/%s/%s/", is->repo, tag);
			good = add_path(link, sizeof(link), is->from[i]);
		}
		else
			snprintf(link, sizeof(link), "https://github.com/%s/releases/download/%s/%s", is->repo, tag, is->patch[i]);
		good = good && put(path, sizeof(path), new, is->patch[i]) && get(link, path);
	}
	if (good)
	{
		char last[PATH_SIZE];

		good = put(path, sizeof(path), new, "ini.tmp") && put(last, sizeof(last), new, "recomp.ini") && file_move(path, last);
		if (put(path, sizeof(path), new, "answer.tmp"))
			file_delete(path);
		if (had[0] && put(path, sizeof(path), new, "zip.tmp"))
			file_delete(path);
	}
	if (!good && old && mine)
		throw_away(new);
	free(old);
	free(mine);
	free(theirs);
	free(answer);
	return good;
}

/* the next folder of a game after count others */
static int nth(const char *folder, int count, char *path, int size)
{
	char name[PATH_SIZE];
	void *state = 0;
	int there = 0;

	while (count >= 0 && (there = folder_next(&state, folder, 0, name, sizeof(name))))
		count--;
	folder_stop(&state);
	return there && put(path, size, folder, name);
}

int update_fetch(const char *folder, update_get get)
{
	char path[PATH_SIZE];
	int i, count = 0;

	for (i = 0; i < RECOMPS && nth(folder, i, path, sizeof(path)); i++)
		count += fetch_one(path, get);
	return count;
}

static int take_one(const char *folder)
{
	char new[PATH_SIZE], path[PATH_SIZE], to[PATH_SIZE], *text;
	about is;
	int i, good;

	if (!put(new, sizeof(new), folder, "new") || !put(path, sizeof(path), new, "recomp.ini") || !file_exists(path))
		return 0;
	text = all_of(path, INI);
	good = text && read_about(&is, text);
	free(text);
	/* (a new game can be only its recomp.ini: the rest comes the next time) */
	if (good && !recomp_good(new))
		good = put(path, sizeof(path), folder, "recomp.ini") && !file_exists(path) && !is_there(&is, new);
	if (good && !put(path, sizeof(path), folder, "recomp.ini"))
		good = 0;
	/* its recomp.ini last: when the power goes out before that, the old version is what it says, and it gets it again */
	for (i = 0; good && i < is.patches; i++)
		good = put(path, sizeof(path), new, is.patch[i]) && put(to, sizeof(to), folder, is.patch[i])
			&& (!file_exists(path) || file_move(path, to));
	good = good && put(path, sizeof(path), new, "recomp.ini") && put(to, sizeof(to), folder, "recomp.ini") && file_move(path, to);
	throw_away(new);
	return good;
}

int update_take(const char *folder)
{
	char path[PATH_SIZE];
	int i, count = 0;

	for (i = 0; i < RECOMPS && nth(folder, i, path, sizeof(path)); i++)
		count += take_one(path);
	return count;
}

int update_waiting(const char *game, char name[UPDATE_NAME])
{
	char in[PATH_SIZE], play[48] = "", version[NEWEST_VERSION] = "", *text, *line;

	if (snprintf(in, sizeof(in), "%s%snew%srecomp.ini", game, SLASH, SLASH) >= (int)sizeof(in) || !file_exists(in)
		|| !(text = all_of(in, INI)))
		return 0;
	for (line = text; line; line = strchr(line, '\n'), line = line ? line + 1 : 0)
		if (!is_key(line, "play", play, sizeof(play)))
			is_key(line, "version", version, sizeof(version));
	free(text);
	snprintf(name, UPDATE_NAME, "%s %s", play, version);
	return 1;
}

/* ---------- the launcher itself */

#define SELF_ZIP "update.zip"
/* the version it has got: when that one says it is another, it does not get it again and again */
#define SELF_NOTE "updated.txt"

/* its zip in that release, and the version in the name of it. Nomad and pharos are in one release, and the tag is
only the version of nomad */
static int find_self(const char *answer, const char *name, char zip[80], char version[NEWEST_VERSION])
{
	char pattern[60];
	size_t before = strlen(name) + 1, length;

	if (snprintf(pattern, sizeof(pattern), "%s-*.zip", name) >= (int)sizeof(pattern) || !find_file(answer, pattern, zip, 80))
		return 0;
	length = strlen(zip) - before - 4;
	if (!length || length >= NEWEST_VERSION)
		return 0;
	memcpy(version, zip + before, length);
	version[length] = 0;
	return 1;
}

int update_fetch_self(const char *folder, const char *repo, const char *name, const char *version, update_get get)
{
	char path[PATH_SIZE], zip[PATH_SIZE], note[PATH_SIZE], link[LINK], tag[60], its[NEWEST_VERSION], is[80];
	char *answer = 0, *had;
	file to;
	int good;

	snprintf(link, sizeof(link), "https://api.github.com/repos/%s/releases/latest", repo);
	good = put(path, sizeof(path), folder, "update.tmp") && put(zip, sizeof(zip), folder, SELF_ZIP)
		&& put(note, sizeof(note), folder, SELF_NOTE);
	if (!good)
		return 0;
	good = get(link, path) && (answer = all_of(path, ANSWER)) && read_tag(answer, tag, its)
		&& find_self(answer, name, is, its) && newest_newer(its, version);
	if (good && (had = all_of(note, 100)))
	{
		good = strcmp(had, its) != 0;
		free(had);
		/* it is here since last time, he only never got to putting it in (that takes the zip away, however it goes) */
		if (!good && file_exists(zip))
		{
			free(answer);
			file_delete(path);
			return 1;
		}
	}
	free(answer);
	file_delete(path);
	if (!good)
		return 0;
	snprintf(link, sizeof(link), "https://github.com/%s/releases/download/%s/%s", repo, tag, is);
	file_delete(zip);
	good = get(link, path) && (to = file_create(note)) != 0;
	if (good)
	{
		good = file_write(to, its, (uint32_t)strlen(its));
		good = file_close(to) && good;
	}
	good = good && file_move(path, zip);
	if (!good)
	{
		file_delete(path);
		file_delete(note);
	}
	return good;
}

int update_waiting_self(const char *folder, char *version, int size)
{
	char path[PATH_SIZE], *text = put(path, sizeof(path), folder, SELF_NOTE) ? all_of(path, 100) : 0;

	snprintf(version, (size_t)size, "%s", text ? text : "");
	free(text);
	return version[0] != 0;
}

typedef struct { file zip; const char *folder; int xbe; } unpacking;

/* one file of it, to that path */
static int unpack_to(unpacking *work, const unzip_entry *entry, const char *path, int is_xbe)
{
	uint8_t *data = entry->size && entry->size < 32 * 1024 * 1024 ? malloc(entry->size) : 0;
	int good = data && unzip_read(work->zip, entry, data, entry->size);
	file to = 0;

	if (good && is_xbe)
		good = entry->size > 100000 && !memcmp(data, "XBEH", 4);
	good = good && (to = file_create(path)) != 0;
	if (good)
	{
		good = file_write(to, data, entry->size);
		good = file_close(to) && good;
	}
	free(data);
	return good;
}

/* recomps/<game>/<file> in its parts */
static int in_recomps(const char *name, char *game, const char **last)
{
	const char *bar;

	if (strncmp(name, "recomps/", 8) || !(bar = strchr(name + 8, '/')) || bar == name + 8 || bar - name - 8 > NAME
		|| strchr(bar + 1, '/') || !plain(bar + 1))
		return 0;
	memcpy(game, name + 8, (size_t)(bar - name - 8));
	game[bar - name - 8] = 0;
	*last = bar + 1;
	return game[0] != '.' && strspn(game, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-") == strlen(game);
}

/* first round: default.xbe, and the recomp.ini of the games it wants to have, in their folder new */
static int first_round(void *with, const char *name, const unzip_entry *entry)
{
	unpacking *work = with;
	char path[PATH_SIZE], game[NAME + 1], in[PATH_SIZE], new[PATH_SIZE], *text, *mine;
	const char *last;
	about is, old;
	int wanted;

	if (!strcmp(name, "default.xbe"))
	{
		work->xbe = put(path, sizeof(path), work->folder, "default.new") && unpack_to(work, entry, path, 1);
		return work->xbe;
	}
	if (!in_recomps(name, game, &last) || strcmp(last, "recomp.ini") || !put(in, sizeof(in), work->folder, "recomps"))
		return 1;
	folder_make(in);
	if (!put(path, sizeof(path), in, game) || !folder_make(path) || !put(new, sizeof(new), path, "new"))
		return 1;
	throw_away(new);
	mine = put(in, sizeof(in), path, "recomp.ini") ? all_of(in, INI) : 0;
	if (!folder_make(new) || !put(in, sizeof(in), new, "recomp.ini") || !unpack_to(work, entry, in, 0))
	{
		throw_away(new);
		free(mine);
		return 1;
	}
	text = all_of(in, INI);
	wanted = text && read_about(&is, text);
	if (wanted && mine)
	{
		/* (one from before there were repos gets the line at least) */
		wanted = !read_about(&old, mine) && !old.repo[0] && !old.whole
			? !newest_newer(old.version, is.version) : newest_newer(is.version, old.version);
	}
	free(text);
	free(mine);
	if (!wanted)
		throw_away(new);
	return 1;
}

static int second_round(void *with, const char *name, const unzip_entry *entry)
{
	unpacking *work = with;
	char path[PATH_SIZE], game[NAME + 1], in[PATH_SIZE], ini[PATH_SIZE];
	const char *last;

	if (in_recomps(name, game, &last) && strcmp(last, "recomp.ini") && snprintf(in, sizeof(in), "%s%srecomps%s%s%snew",
		work->folder, SLASH, SLASH, game, SLASH) < PATH_SIZE && put(ini, sizeof(ini), in, "recomp.ini") && file_exists(ini)
		&& put(path, sizeof(path), in, last))
		unpack_to(work, entry, path, 0);
	return 1;
}

int update_take_self(const char *folder)
{
	char zip[PATH_SIZE], new[PATH_SIZE], now[PATH_SIZE], old[PATH_SIZE], recomps[PATH_SIZE];
	unpacking work = { 0, folder, 0 };
	int good = put(zip, sizeof(zip), folder, SELF_ZIP) && put(new, sizeof(new), folder, "default.new")
		&& put(now, sizeof(now), folder, "default.xbe") && put(old, sizeof(old), folder, "default.old")
		&& put(recomps, sizeof(recomps), folder, "recomps");

	if (!good || !(work.zip = file_open(zip)))
		return 0;
	good = unzip_list(work.zip, first_round, &work) && work.xbe;
	if (good)
		unzip_list(work.zip, second_round, &work);
	file_close(work.zip);
	file_delete(zip);
	if (!good)
	{
		file_delete(new);
		return 0;
	}
	update_take(recomps);
	if (!file_move(now, old))
	{
		file_delete(new);
		return 0;
	}
	if (file_move(new, now))
		return 1;
	file_move(old, now);
	return 0;
}

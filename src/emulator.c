/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

EMULATOR.C: see emulator.h */

#include "emulator.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int same(const char *a, const char *b)
{
	while (*a && tolower((unsigned char)*a) == tolower((unsigned char)*b))
		a++, b++;
	return !*a && !*b;
}

static int ends(const char *text, const char *with)
{
	size_t length = strlen(text), end = strlen(with);

	return length >= end && same(text + length - end, with);
}

/* ---------- can it be told what to start: then this number is in its program */

static int knows_magic(const char *folder)
{
	enum { PIECE = 64 * 1024 };
	static const uint8_t magic[4] = { LAUNCH_MAGIC & 255, LAUNCH_MAGIC >> 8 & 255, LAUNCH_MAGIC >> 16 & 255, LAUNCH_MAGIC >> 24 };
	char path[PATH_SIZE + 16];
	uint8_t *piece;
	const uint8_t *at, *end;
	uint32_t left, length, kept = 0;
	int found = 0;
	file from;

	snprintf(path, sizeof(path), "%s" SLASH "default.xbe", folder);
	if (!(from = file_open(path)))
		return 0;
	/* (three more: it may lie over the edge of two pieces) */
	if ((piece = malloc(PIECE + 3)))
	{
		for (left = file_size(from); left && !found; left -= length)
		{
			length = left < PIECE ? left : PIECE;
			if (!file_read(from, piece + kept, length))
				break;
			end = piece + kept + length;
			for (at = piece; !found && (at = memchr(at, magic[0], end - at)); at++)
				found = end - at >= 4 && !memcmp(at, magic, 4);
			kept = kept + length < 3 ? kept + length : 3;
			memmove(piece, end - kept, kept);
		}
		free(piece);
	}
	file_close(from);
	return found;
}

/* ---------- the games */

/* how much a folder looks like the one with the games, 0 not at all. Some have
the roms of the machine itself in "roms" and the games on disks */
static int looks_like_games(const char *name)
{
	static const char *const sure[] = { "amigadisks", "stdisks", "x68kdisks", "appledisks", "dosfiles", "diskfiles",
		"specgames", "tigames", "psxcds" };
	unsigned i;

	for (i = 0; i < sizeof(sure) / sizeof(sure[0]); i++)
		if (same(name, sure[i]))
			return 4;
	if (same(name, "sysroms") || same(name, "customrom"))
		return 0;
	if (ends(name, "roms"))
		return 3;
	return same(name, "games") ? 2 : same(name, "gamebase") ? 1 : 0;
}

static int is_game(const char *name)
{
	static const char *const others[] = { ".txt", ".nfo", ".ini", ".cfg", ".xml", ".dat", ".db", ".jpg", ".png", ".tbn",
		".bmp", ".sav", ".srm", ".xbe", ".xbx", ".xmv", ".m3u", ".doc", ".htm", ".html", ".pdf", ".sub", ".img" };
	unsigned i;

	if (!strrchr(name, '.'))
		return 0;
	for (i = 0; i < sizeof(others) / sizeof(others[0]); i++)
		if (ends(name, others[i]))
			return 0;
	return 1;
}

/* 0: progress said stop */
static int walk(library *games, const char *folder, int deep, progress_call progress)
{
	char name[PATH_SIZE], path[PATH_SIZE], title[PATH_SIZE];
	void *state = 0;
	int cues = 0, go = 1;

	/* (a disc is a cue with its tracks: only the cue is a game) */
	while (!cues && folder_next(&state, folder, 1, name, sizeof(name)))
		cues = ends(name, ".cue");
	folder_stop(&state);
	while (go && folder_next(&state, folder, 1, name, sizeof(name)))
	{
		if (progress && progress(-1, folder))
			go = 0;
		else if ((cues ? ends(name, ".cue") : is_game(name))
			&& snprintf(path, sizeof(path), "%s" SLASH "%s", folder, name) < (int)sizeof(path))
		{
			snprintf(title, sizeof(title), "%s", name);
			*strrchr(title, '.') = 0;
			library_add(games, path, title, KIND_GAME);
		}
	}
	folder_stop(&state);
	while (go && deep && folder_next(&state, folder, 0, name, sizeof(name)))
		if (snprintf(path, sizeof(path), "%s" SLASH "%s", folder, name) < (int)sizeof(path))
			go = walk(games, path, deep - 1, progress);
	folder_stop(&state);
	return go;
}

/* ---------- the pictures */

/* the smaller, the earlier it comes */
static int rank(const char *kind)
{
	static const char *const best[] = { "3d boxart", "hyperspin 3d boxart", "box front", "boxart", "box back", "cart", "disc",
		"titles", "action" };
	unsigned i;

	for (i = 0; i < sizeof(best) / sizeof(best[0]); i++)
		if (same(kind, best[i]))
			return i;
	return i;
}

static int by_rank(const void *a, const void *b)
{
	int order = rank(a) - rank(b);

	return order ? order : strcmp(a, b);
}

int emulator_open(emulator *it, library *games, const char *folder, progress_call progress)
{
	char name[PATH_SIZE], best[PATH_SIZE] = "", path[PATH_SIZE * 2];
	void *state = 0;
	int most = 0;

	memset(it, 0, sizeof(*it));
	library_begin(games);
	snprintf(it->folder, sizeof(it->folder), "%s", folder);
	library_name(it->name, sizeof(it->name), folder);
	while (folder_next(&state, folder, 0, name, sizeof(name)))
		if (looks_like_games(name) > most)
		{
			most = looks_like_games(name);
			snprintf(best, sizeof(best), "%s", name);
		}
	if (!most || snprintf(path, sizeof(path), "%s" SLASH "%s", folder, best) >= PATH_SIZE || !walk(games, path, 3, progress))
		return 0;
	library_finish(games);
	it->direct = knows_magic(folder);
	snprintf(path, sizeof(path), "%s" SLASH "Media" SLASH "Artwork", folder);
	while (it->kinds < ART_KINDS && folder_next(&state, path, 0, name, sizeof(name)))
		if (strlen(name) < ART_NAME)
			strcpy(it->kind[it->kinds++], name);
	folder_stop(&state);
	qsort(it->kind, it->kinds, ART_NAME, by_rank);
	return games->count > 0;
}

/* the name of the game's file without what comes after the last dot */
static int stem(const char *game, const char **begin)
{
	const char *slash = strrchr(game, SLASH[0]), *dot;

	*begin = slash ? slash + 1 : game;
	dot = strrchr(*begin, '.');
	return dot ? (int)(dot - *begin) : (int)strlen(*begin);
}

int emulator_art(const emulator *it, int kind, const char *game, char *path, int size)
{
	static const char *const types[] = { "png", "jpg" };
	const char *begin;
	int length = stem(game, &begin), i;

	for (i = 0; i < 2; i++)
		if (snprintf(path, size, "%s" SLASH "Media" SLASH "Artwork" SLASH "%s" SLASH "%.*s.%s", it->folder, it->kind[kind], length, begin, types[i]) < size
			&& file_exists(path))
			return 1;
	return 0;
}

void emulator_about(const emulator *it, const char *game, about *words)
{
	char path[PATH_SIZE * 2];
	const char *begin;
	int length = stem(game, &begin);

	snprintf(path, sizeof(path), "%s" SLASH "Synopsis" SLASH "%.*s.txt", it->folder, length, begin);
	about_load_synopsis(words, path);
}

/* ---------- starting one */

/* where the fields of their struct are */
enum { AT_MAGIC = 0, AT_GAME = 4, AT_BACK = 304, AT_BACK_FOLDER = 404, AT_COUNTRY = 754, GAME_SIZE = 300, BACK_SIZE = 100, FOLDER_SIZE = 350 };

int emulator_launch(const emulator *it, const char *game, const char *back, uint8_t data[LAUNCH_SIZE])
{
	size_t inside = strlen(it->folder);
	const char *slash = strrchr(back, '\\');
	int i;

	memset(data, 0, LAUNCH_SIZE);
	for (i = 0; i < 4; i++)
		data[AT_MAGIC + i] = (uint8_t)(LAUNCH_MAGIC >> i * 8);
	/* its own folder is D: for it */
	if (strncmp(game, it->folder, inside) || game[inside] != SLASH[0] || !slash
		|| snprintf((char *)data + AT_GAME, GAME_SIZE, "D:%s", game + inside) >= GAME_SIZE
		|| snprintf((char *)data + AT_BACK, BACK_SIZE, "%s", slash + 1) >= BACK_SIZE
		|| snprintf((char *)data + AT_BACK_FOLDER, FOLDER_SIZE, "%.*s", (int)(slash - back), back) >= FOLDER_SIZE)
		return 0;
	return 1;
}

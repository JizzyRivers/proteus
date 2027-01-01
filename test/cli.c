/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

CLI.C: the launcher without its screen, for the tests:
   cli newest <answer> <name> <version>
   cli <recomps folder> <drive> [build | on | off | remove | unpack <folder>]
One line for each game it finds, and what came of it. */

#include "../src/extras.h"
#include "../src/newest.h"
#include "../src/patches.h"
#include "../src/recomp.h"
#include "../src/update.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* cli patches <patches folder> <drive> [<game> <switches: 1, 0 and - for as it is>] */
static int patches(int count, char **words)
{
	static patch_game games[PATCH_GAMES];
	static patch_sheet sheet;
	char why[100];
	int i, j, found, error;

	/* PATCHES_RECOMPS: the recomps folder, for both together */
	if (getenv("PATCHES_RECOMPS"))
	{
		static recomp list[RECOMPS];

		patches_with(list, recomps_load(list, RECOMPS, getenv("PATCHES_RECOMPS"), &i), words[2]);
	}
	printf("patches %d\n", patches_load(words[2], 0));
	found = getenv("PATCHES_LIST") ? patches_recall(games, PATCH_GAMES, getenv("PATCHES_LIST")) : -1;
	if (found >= 0)
		printf("recalled\n");
	else
	{
		found = patches_find(words[3], games, 0, PATCH_GAMES, 0);
		patches_sort(games, found);
		if (getenv("PATCHES_LIST"))
			patches_remember(games, found, getenv("PATCHES_LIST"));
	}
	for (i = 0; i < found; i++)
		printf("%08X|%s|%d|%s|%s\n", (unsigned)games[i].title, games[i].name, games[i].on, games[i].folder, games[i].image);
	/* rest <list>, awake <list> */
	if (count == 6 && !strcmp(words[4], "rest"))
	{
		for (i = 0; i < found; i++)
			printf("rest %d\n", patches_rest(&games[i], &sheet, words[5], 0));
		printf("resting %d\n", patches_resting(words[5]));
		return 0;
	}
	if (count == 6 && !strcmp(words[4], "awake"))
	{
		i = patches_awake(&sheet, words[5], &j, 0);
		printf("awake %d left %d resting %d\n", i, j, patches_resting(words[5]));
		return 0;
	}
	if (count < 5 || atoi(words[4]) >= found)
		return 0;
	error = patches_open(&games[atoi(words[4])], &sheet, 0);
	for (j = 0; j < 2; j++)
	{
		printf("%s %d crc %08X rows %d other %d unsure %d state %d on %d changed %d\n", j ? "after" : "open", error,
			(unsigned)sheet.crc, sheet.fit, sheet.other, sheet.unsure, sheet.install.state, sheet.install.on, sheet.changed);
		if (getenv("PATCHES_OUT"))
		{
			printf("%s\n", sheet.mine);
			for (i = sheet.fit; i < sheet.rows; i++)
				printf("no %s|%s\n", sheet.row[i].label, sheet.row[i].about);
			for (i = 0; i < sheet.fit; i++)
				if (sheet.row[i].link[0])
					printf("link %s\n", sheet.row[i].link);
		}
		for (i = 0; i < sheet.fit; i++)
			printf("%s%s%s%s|%s|%s\n", sheet.row[i].parent >= 0 ? "  " : "", sheet.row[i].on ? "[x] " : "[ ] ",
				sheet.row[i].label, sheet.row[i].partly ? " (partly)" : "", sheet.row[i].author, sheet.row[i].about);
		if (j || count < 6 || error)
			return 0;
		for (i = 0; words[5][i] && i < sheet.fit; i++)
			if (words[5][i] != '-' && sheet.row[i].on != (words[5][i] == '1'))
				patches_turn(&sheet, i);
		error = patches_apply(&sheet, why, sizeof(why), 0);
		if (why[0])
			printf("%s\n", why);
	}
	return 0;
}

/* cli extras <file> <name> <game folder> <image or -> <which, -1 all> [<folder to open, or ..> ...] */
static int extras(int count, char **words)
{
	static extras_got got;
	static places at;
	static recomp_install install;
	int i, j, good;

	good = extras_open(&got, words[2], words[3]);
	printf("got %d zip %d left out %d\n", good, got.zip, got.left_out);
	for (i = 0; i < got.count; i++)
		printf("- %s %u\n", got.file[i].name, (unsigned)got.file[i].size);
	strcpy(install.folder, words[4]);
	strcpy(install.image, words[5][0] == '-' ? "" : words[5]);
	good = places_start(&at, &install, got.zip && atoi(words[6]) < 0 ? "" : words[3]);
	for (i = 7; good && i < count; i++)
	{
		if (!strcmp(words[i], ".."))
			good = places_up(&at);
		else
		{
			for (j = 0; j < at.rows && strcmp(at.row[j].name, words[i]); j++)
				;
			good = places_open(&at, j);
		}
	}
	printf("at %d %s|", good, at.inside ? at.path : at.path + strlen(words[4]));
	for (i = 0; i < at.rows; i++)
		printf("%s%s ", at.row[i].name, at.row[i].folder ? "/" : "");
	printf("\n");
	if (good && got.count && atoi(words[6]) >= -1)
		printf("put %d\n", extras_put(&got, atoi(words[6]), &at, 0));
	return 0;
}

/* update <recomps folder>: from the folder UPDATE_WEB, the links are in it as names with _ for / : % and ? */
static int get(const char *link, const char *path)
{
	char from[1000], *at, text[4096];
	FILE *in, *out;
	size_t length;

	printf("get %s\n", link);
	snprintf(from, sizeof(from), "%s/%s", getenv("UPDATE_WEB"), link + 8);
	for (at = from + strlen(getenv("UPDATE_WEB")) + 1; *at; at++)
		if (strchr("/:%?", *at))
			*at = '_';
	if (!(in = fopen(from, "rb")))
		return 0;
	if (!(out = fopen(path, "wb")))
		return fclose(in), 0;
	while ((length = fread(text, 1, sizeof(text), in)))
		fwrite(text, 1, length, out);
	fclose(in);
	return !fclose(out);
}

int main(int count, char **words)
{
	static const char *const states[] = { "unknown", "retail", "old", "ready", "packed" };
	static recomp list[RECOMPS];
	static recomp_install installs[INSTALLS];
	int recomps, found, bad, i, error;

	/* newest <answer> <name> <version> */
	if (count == 5 && !strcmp(words[1], "newest"))
	{
		char version[NEWEST_VERSION];

		i = newest_find(words[2], words[3], words[4], version);
		printf("%d %s\n", i, version);
		return 0;
	}
	if (count == 3 && !strcmp(words[1], "update"))
	{
		if (getenv("UPDATE_SELF"))
		{
			printf("new %d\n", update_fetch_self(words[2], "some/launcher", "Launcher", getenv("UPDATE_SELF"), get));
			if (!getenv("UPDATE_LEAVE"))
				printf("taken %d\n", update_take_self(words[2]));
			return 0;
		}
		printf("new %d\n", update_fetch(words[2], get));
		if (getenv("UPDATE_LEAVE"))
		{
			char game[PATH_SIZE], name[UPDATE_NAME];

			snprintf(game, sizeof(game), "%s/test", words[2]);
			printf("waiting %s\n", update_waiting(game, name) ? name : "-");
		}
		if (!getenv("UPDATE_LEAVE"))
			printf("taken %d\n", update_take(words[2]));
		return 0;
	}
	if (count > 6 && !strcmp(words[1], "extras"))
		return extras(count, words);
	if (count > 3 && !strcmp(words[1], "patches"))
		return patches(count, words);
	if (count < 3)
		return 2;
	recomps = recomps_load(list, RECOMPS, words[1], &bad);
	printf("recomps %d bad %d\n", recomps, bad);
	if (getenv("PATCHES_FOLDER"))
		patches_with(list, recomps, getenv("PATCHES_FOLDER"));
	/* RECOMP_LIST: the file with what it found the last time */
	found = getenv("RECOMP_LIST") ? recomps_recall(list, recomps, installs, INSTALLS,
		getenv("RECOMP_LIST"), 0) : -1;
	printf("%s", found < 0 ? "" : "recalled\n");
	if (found < 0)
		found = recomps_find(list, recomps, words[2], getenv("RECOMP_THOROUGH") != 0,
			installs, 0, INSTALLS, 0);
	found = recomps_tidy(installs, found);
	if (getenv("RECOMP_LIST"))
		recomps_remember(list, recomps, installs, found, getenv("RECOMP_LIST"));
	/* RECOMP_LINES: what it says about itself */
	for (i = 0; i < recomps && getenv("RECOMP_LINES"); i++)
	{
		for (error = 0; error < list[i].features; error++)
			printf("feature %s\n", list[i].feature[error]);
		for (error = 0; error < list[i].nexts; error++)
			printf("next %s\n", list[i].next[error]);
	}
	for (i = 0; i < found; i++)
	{
		printf("%s|%s|%d|%s\n", states[installs[i].state], list[installs[i].recomp].name,
			installs[i].patch, installs[i].folder);
		if (count > 3 && !strcmp(words[3], "build"))
		{
			error = recomp_build(list, &installs[i], 0);
			printf("build %d %s", error, states[recomp_check(list, &installs[i], 0)]);
			printf("%s%s\n", installs[i].both ? " both" : "", error == RECOMP_CLASH ? recomp_error(error) : "");
		}
		else if (count > 3 && (!strcmp(words[3], "on") || !strcmp(words[3], "off")))
		{
			error = recomp_use(list, &installs[i], words[3][1] == 'n', 0);
			recomp_check(list, &installs[i], 0);
			printf("%s %d %s%s%s\n", words[3], error, states[installs[i].state], installs[i].on ? " on" : "", installs[i].both ? " both" : "");
		}
		else if (count > 4 && !strcmp(words[3], "unpack"))
		{
			unsigned long long room = recomp_room(&installs[i]);

			error = recomp_unpack(list, &installs[i], words[4], 0);
			printf("unpack %d %s %s %llu\n", error, states[installs[i].state], installs[i].folder, room);
		}
		else if (count > 3)
		{
			error = recomp_remove(list, &installs[i]);
			printf("remove %d %s\n", error, states[recomp_check(list, &installs[i], 0)]);
		}
	}
	return 0;
}

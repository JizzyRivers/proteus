/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

CLI.C: the launcher without its screen, for the tests:
   cli newest <answer> <name> <version>
   cli <recomps folder> <drive> [build | on | off | remove | unpack <folder>]
One line for each game it finds, and what came of it. */

#include "../src/newest.h"
#include "../src/recomp.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
	if (count < 3)
		return 2;
	recomps = recomps_load(list, RECOMPS, words[1], &bad);
	printf("recomps %d bad %d\n", recomps, bad);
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
			printf("build %d %s\n", error, states[recomp_check(list, &installs[i], 0)]);
		}
		else if (count > 3 && (!strcmp(words[3], "on") || !strcmp(words[3], "off")))
		{
			error = recomp_use(list, &installs[i], words[3][1] == 'n', 0);
			recomp_check(list, &installs[i], 0);
			printf("%s %d %s%s\n", words[3], error, states[installs[i].state], installs[i].on ? " on" : "");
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

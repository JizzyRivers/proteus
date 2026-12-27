/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

CLI.C: the launcher without its screen, for the tests:
   cli <recomps folder> <drive> [build | remove]
One line for each game it finds, and what came of it. */

#include "../src/recomp.h"
#include <stdio.h>
#include <string.h>

int main(int count, char **words)
{
	static const char *const states[] = { "unknown", "retail", "old", "ready" };
	static recomp list[RECOMPS];
	static recomp_install installs[INSTALLS];
	int recomps, found, bad, i, error;

	if (count < 3)
		return 2;
	recomps = recomps_load(list, RECOMPS, words[1], &bad);
	printf("recomps %d bad %d\n", recomps, bad);
	found = recomps_find(list, recomps, words[2], installs, 0, INSTALLS, 0);
	for (i = 0; i < found; i++)
	{
		printf("%s|%s|%d|%s\n", states[installs[i].state], list[installs[i].recomp].name,
			installs[i].patch, installs[i].folder);
		if (count > 3 && !strcmp(words[3], "build"))
		{
			error = recomp_build(list, &installs[i], 0);
			printf("build %d %s\n", error, states[recomp_check(list, &installs[i], 0)]);
		}
		else if (count > 3)
		{
			error = recomp_remove(list, &installs[i]);
			printf("remove %d %s\n", error, states[recomp_check(list, &installs[i], 0)]);
		}
	}
	return 0;
}

/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

FILMS.C: src/films.c for the tests: films ROOT LIST looks through ROOT, writes LIST, reads it again n then says for
every line "KIND FOLDER" that comes in which video it gets. ROOT "-": only LIST. */

#include "../src/films.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int count, char **word)
{
	films *all = malloc(sizeof(*all));
	char line[PATH_SIZE + 10], path[PATH_SIZE];
	int stopped = 0, good;

	if (count < 3)
		return 2;
	films_begin(all);
	if (strcmp(word[1], "-"))
	{
		films_look(all, word[1], 0, &stopped);
		if (!films_save(all, word[2]))
			printf("not saved\n");
	}
	good = films_load(all, word[2]);
	printf("%d %d\n", good, all->count);
	while (fgets(line, sizeof(line), stdin))
	{
		line[strcspn(line, "\n")] = 0;
		printf("%s\n", films_find(all, line + 2, atoi(line), path, sizeof(path)) ? path : "-");
	}
	free(all);
	return 0;
}

/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

ARTWORK.C: src/artwork.c for the tests:
  artwork find LIST < lines of ID|FOLDER|TITLE    artwork who XBE    artwork put ZIP FOLDER    artwork missing FOLDER */

#include "../src/artwork.h"
#include "../src/files.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int count, char **word)
{
	static artwork all;
	char line[600], link[400], title[ARTWORK_TITLE], *text, *folder, *name;
	const char *wrong;
	uint32_t id, size;
	file in;
	int row;

	if (count < 3)
		return 2;
	if (!strcmp(word[1], "who"))
		printf("%d\n", artwork_who(word[2], &id, title) && printf("%08x %s ", id, title));
	else if (!strcmp(word[1], "missing"))
		printf("%d\n", artwork_missing(word[2]));
	else if (!strcmp(word[1], "put"))
		printf("%s\n", (wrong = artwork_put(word[2], word[3])) ? wrong : "ok");
	else
	{
		in = file_open(word[2]);
		size = file_size(in);
		text = malloc(size + 1);
		text[file_read(in, text, size) ? size : 0] = 0;
		file_close(in);
		printf("%d\n", artwork_read(&all, text));
		while (fgets(line, sizeof(line), stdin))
		{
			line[strcspn(line, "\n")] = 0;
			folder = strchr(line, '|') + 1;
			name = strchr(folder, '|');
			*name++ = 0;
			row = artwork_find(&all, strtoul(line, 0, 16), folder, name);
			printf("%s\n", row < 0 ? "-" : artwork_link(&all, row, link, sizeof(link)) ? link : "too long");
		}
		artwork_free(&all);
	}
	return 0;
}

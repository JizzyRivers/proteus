/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

SHOP.C: src/shop.c for the tests:
  shop list PAGE... [-k KIND] [-s SEARCH] [-r RECORDS]     shop one PAGE KIND
  shop put ZIP FOLDER [update]     shop extra ZIP FOLDER     shop folder PLACE NAME
  shop record RECORDS ID VERSION FOLDER     shop where RECORDS ID
SHOP_STOP=n: progress says stop the n-th time. */

#include "../src/shop.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static shop all;

static int progress(int percent, const char *what)
{
	static int count, last;
	const char *stop = getenv("SHOP_STOP");

	if (percent < last || percent > 100 || !what)
		printf("percent %d after %d\n", percent, last);
	last = percent;
	return stop && ++count == atoi(stop);
}

static char *load(const char *path)
{
	file in = file_open(path);
	uint32_t size = file_size(in);
	char *text = malloc(size + 1);

	if (!file_read(in, text, size))
		exit(2);
	text[size] = 0;
	file_close(in);
	return text;
}

int main(int count, char **word)
{
	const char *wrong = 0, *search = "", *records = 0;
	char folder[PATH_SIZE] = "", *text;
	shop_version one;
	shop_done done = { 0, 0, 0 };
	int i, kind = -1;

	if (count > 2 && !strcmp(word[1], "list"))
	{
		shop_begin(&all);
		for (i = 2; i < count; i++)
			if (word[i][0] == '-' && i + 1 < count)
			{
				if (word[i][1] == 'k')
					kind = atoi(word[i + 1]);
				else if (word[i][1] == 's')
					search = word[i + 1];
				else
					records = word[i + 1];
				i++;
			}
			else
			{
				text = load(word[i]);
				printf("page %d\n", shop_add(&all, text));
				free(text);
			}
		shop_finish(&all);
		if (records)
			shop_look(&all, records);
		shop_show(&all, kind, search);
		for (i = 0; i < all.shown_count; i++)
		{
			const shop_app *app = &all.list[all.shown[i]];

			printf("%s|%s|%s|%s|%d|%s\n", app->id, app->name, app->maker, all.kind[app->kind], app->here, app->words);
		}
		return 0;
	}
	if (count == 4 && !strcmp(word[1], "one"))
	{
		text = load(word[2]);
		i = shop_newest(&one, text, word[3]);
		free(text);
		printf("%d|%s|%s|%s|%s|%d|%u|%s|%s|%s|%s\n", i, one.id, one.version_id, one.version, one.date, one.which, (unsigned)one.size,
			one.needs, one.extra, one.refuse, one.news);
		return 0;
	}
	if (count >= 4 && !strcmp(word[1], "put"))
		wrong = shop_unpack(word[2], word[3], count > 4, progress, &done);
	else if (count == 4 && !strcmp(word[1], "extra"))
		wrong = shop_unpack_extra(word[2], word[3], progress);
	else if (count == 4 && !strcmp(word[1], "folder"))
		wrong = shop_folder(folder, word[2], word[3]) ? folder : "none";
	else if (count == 6 && !strcmp(word[1], "record"))
		wrong = shop_record(word[2], word[3], word[4], word[5]) ? 0 : "no";
	else if (count == 4 && !strcmp(word[1], "where"))
		wrong = shop_where(word[2], word[3], folder) ? folder : "nowhere";
	printf("%s %d %d %d\n", wrong ? wrong : "good", done.files, done.left_out, done.more);
	return 0;
}

/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

HERE.C: a launcher's talk with the store, on a pc. test.py is the store, or a real one:
  here ID SECRET APP VERSION     then on stdin, one thing a line: start stop show hide
  leave, or ask. ask writes the path n the text w \n as |, n wants the status n the
  answer in the same way, n then it says what it knows */

#include "online/here.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void swap(char *text, char from, char to)
{
	for (; *text; text++)
		if (*text == from)
			*text = to;
}

int main(int count, char **words)
{
	static const char *const orders[] = { "", "start", "stop", "show", "hide" };
	static char text[HERE_TEXT + 10], line[HERE_TEXT + 10];
	uint8_t random[48];
	link_account account;
	here_client it;
	const char *path;
	int i, wait;

	if (count != 5)
		return 2;
	memset(&account, 0, sizeof(account));
	snprintf(account.id, sizeof(account.id), "%s", words[1]);
	snprintf(account.secret, sizeof(account.secret), "%s", words[2]);
	for (i = 0; i < 48; i++)
		random[i] = (uint8_t)(i * 7 + 1);
	here_start(&it, &account, words[3], words[4], random);
	while (fgets(line, sizeof(line), stdin))
	{
		line[strcspn(line, "\r\n")] = 0;
		for (i = 1; i < 5; i++)
			if (!strcmp(line, orders[i]))
				here_discord(&it, i);
		if (!strcmp(line, "leave"))
			here_leave(&it);
		if (strcmp(line, "ask"))
			continue;
		if (!here_ask(&it, text, HERE_TEXT, &path))
			return 3;
		swap(text, '\n', '|');
		printf("%s %s\n", path, text);
		fflush(stdout);
		if (!fgets(line, sizeof(line), stdin))
			return 4;
		line[strcspn(line, "\r\n")] = 0;
		swap(line, '|', '\n');
		/* (into memory of its own, so that reading past the end is seen) */
		{
			const char *answer = strchr(line, ' ');
			size_t length = answer ? strlen(answer + 1) : 0;
			char *own = malloc(length + 1);

			memcpy(own, answer ? answer + 1 : "", length + 1);
			wait = here_answer(&it, atoi(line), own);
			free(own);
		}
		printf("wait=%d live=%d gone=%d discord=%d shown=%d bot=%d name=%s code=%s words=%s on=%d unread=%d event=%s/%s/%d news=%s", wait, it.live, it.gone,
			it.seen.discord, it.seen.shown, it.seen.by_bot, it.seen.discord_name, it.seen.code, it.seen.words, it.seen.on, it.seen.unread,
			it.seen.event, it.seen.event_game, it.seen.event_minutes, it.news);
		for (i = 0; i < HERE_FRIENDS && i < it.seen.on; i++)
			printf(" friend=%s/%s/%s/%d", it.seen.friends[i].name, it.seen.friends[i].game, it.seen.friends[i].text, it.seen.friends[i].open);
		printf("\n");
		fflush(stdout);
		it.news[0] = 0;
	}
	return 0;
}

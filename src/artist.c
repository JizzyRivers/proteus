/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

ARTIST.C: see artist.h */

#include "artist.h"
#include "artwork.h"
#include "fetch.h"
#include "harbor.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#define LIST_FILE "E:\\artwork.tmp"
/* (make DEV=... with -DART_TEST: somebody who is not rocky5) */
#ifdef ART_TEST
#define LIST_LINK ART_TEST "info.txt"
#else
#define LIST_LINK ARTWORK_SITE "info.txt"
#endif
enum { BIGGEST_LIST = 1024 * 1024, BIGGEST_PACK = 32 * 1024 * 1024, ROOM = 300 * 1024 * 1024, TRIES = 3, GIVE_UP = 4 };

artist_state artist;
static volatile long stop;
static volatile int first_new, over;
static char first[PATH_SIZE];
static char *todo;
static artwork *all;

static int find_host(const char *host, int port, unsigned char address[4]) { return !stop && harbor_find(host, port, address); }

static void rest(int milliseconds)
{
	for (; milliseconds > 0 && !stop; milliseconds -= 50)
		Sleep(50);
}

/* 1 when it is not the moment, n it waited a bit */
static int wait_a_bit(void)
{
	if (!artist.pause)
		return 0;
	rest(500);
	return 1;
}

static int get_list(void)
{
	volatile int percent;
	const char *wrong = 0;
	char *text = 0;
	uint32_t size;
	file in;
	int i;

	for (i = 0; i < TRIES && !stop; i++)
	{
		if (!(wrong = fetch_most(LIST_LINK, LIST_FILE, BIGGEST_LIST, find_host, harbor_luck, &percent, &stop)))
			break;
		rest(5000);
	}
	artist.trouble = wrong;
	if (wrong || stop || !(in = file_open(LIST_FILE)))
		return 0;
	size = file_size(in);
	if ((text = malloc(size + 1)) && (all = malloc(sizeof(*all))))
	{
		text[file_read(in, text, size) ? size : 0] = 0;
		if (!artwork_read(all, text))
		{
			free(all);
			all = 0;
			artist.trouble = "that was not the list of the artwork";
		}
	}
	else
		free(text);
	file_close(in);
	file_delete(LIST_FILE);
	return !!all;
}

/* -1: the server did not do it */
static int one(const char *folder)
{
	char xbe[PATH_SIZE + 16], title[ARTWORK_TITLE], link[400], got[24];
	const char *name = strrchr(folder, '\\');
	volatile int percent;
	uint32_t id;
	int row;

	if (!artwork_missing(folder))
		return 0;
	snprintf(xbe, sizeof(xbe), "%s\\default.xbe", folder);
	if (!artwork_who(xbe, &id, title))
		return 0;
	if (!all && !get_list())
		return -1;
	if ((row = artwork_find(all, id, name ? name + 1 : folder, title)) < 0 || !artwork_link(all, row, link, sizeof(link)))
		return 0;
#ifdef ART_TEST
	memmove(link + strlen(ART_TEST), link + strlen(ARTWORK_SITE), strlen(link + strlen(ARTWORK_SITE)) + 1);
	memcpy(link, ART_TEST, strlen(ART_TEST));
#endif
	if (drive_room(folder) < ROOM)
		return 0;
	snprintf(got, sizeof(got), "%c:\\artwork.tmp", folder[0]);
	if (fetch_most(link, got, BIGGEST_PACK, find_host, harbor_luck, &percent, &stop))
	{
		file_delete(got);
		return stop ? 0 : -1;
	}
	if (!stop && !artwork_put(got, folder))
	{
		snprintf(artist.folder, sizeof(artist.folder), "%s", folder);
		artist.got++;
		artist.news++;
	}
	file_delete(got);
	return 1;
}

static DWORD WINAPI work(LPVOID nothing)
{
	char now[PATH_SIZE];
	const char *at = todo;
	int bad = 0, how;

	(void)nothing;
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
	while (!stop && bad < GIVE_UP)
	{
		if (wait_a_bit())
			continue;
		if (first_new)
		{
			first_new = 0;
			snprintf(now, sizeof(now), "%s", first);
		}
		else if (*at)
		{
			snprintf(now, sizeof(now), "%s", at);
			at += strlen(at) + 1;
			artist.looked++;
		}
		else
			break;
		if (!now[0])
			continue;
		how = one(now);
		/* (one that is not there is no reason to stop, but when it is the same with all of them it is) */
		bad = how < 0 ? bad + 1 : how > 0 ? 0 : bad;
		if (how)
			rest(300);
	}
	if (bad >= GIVE_UP && !artist.trouble)
		artist.trouble = "the artwork server does not answer";
	if (all)
	{
		artwork_free(all);
		free(all);
		all = 0;
	}
	free(todo);
	todo = 0;
	artist.busy = 0;
	return 0;
}

int artist_go(char *folders)
{
	HANDLE thread;

	if (artist.busy || over)
		return 0;
	stop = first_new = 0;
	todo = folders;
	artist.got = artist.looked = 0;
	artist.trouble = 0;
	artist.busy = 1;
	if (!(thread = CreateThread(NULL, 128 * 1024, work, NULL, 0, NULL)))
	{
		artist.busy = 0;
		return 0;
	}
	CloseHandle(thread);
	return 1;
}

void artist_first(const char *folder)
{
	if (first_new || !artist.busy)
		return;
	snprintf(first, sizeof(first), "%s", folder);
	first_new = 1;
}

void artist_stop(int for_good)
{
	over |= for_good;
	stop = 1;
}

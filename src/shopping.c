/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

SHOPPING.C: see shopping.h */

#include "shopping.h"
#include "fetch.h"
#include "harbor.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

/* (make DEV=... with -DSHOP_TEST: a store on that pc) */
#ifdef SHOP_TEST
#define SITE SHOP_TEST
#else
#define SITE SHOP_SITE
#endif

#define FOLDER "E:\\XboxHomebrew"
#define PAGE_FILE FOLDER "\\store.tmp"
#define COVER_FILE FOLDER "\\cover.tmp"
enum { BIGGEST_PAGE = 2 * 1024 * 1024, PAGES = SHOP_APPS / SHOP_PAGE };
static const uint32_t MOST = 0xF0000000;	/* (a file can be no bigger on these drives) */

shopping_state shopping;
static HANDLE thread;
static int with_cover, picked;

static int find_host(const char *host, int port, unsigned char address[4])
{
	return !shopping.stop && harbor_find(host, port, address);
}

static int progress(int percent, const char *what)
{
	shopping.percent = percent;
	if (what && strncmp(shopping.name, what, sizeof(shopping.name) - 1))
		snprintf(shopping.name, sizeof(shopping.name), "%s", what);
	return shopping.stop != 0;
}

/* an answer of the store as text, to be freed. 0: wrong says why */
static char *ask(const char *path, const char **wrong)
{
	volatile int percent;
	char link[200], *text = 0;
	uint32_t size;
	file in;

	snprintf(link, sizeof(link), SITE "%s", path);
	folder_make(FOLDER);
	if ((*wrong = fetch_most(link, PAGE_FILE, BIGGEST_PAGE, find_host, harbor_luck, &percent, &shopping.stop)))
		return 0;
	*wrong = "that was not the store. try again later";
	if ((in = file_open(PAGE_FILE)))
	{
		size = file_size(in);
		if ((text = malloc(size + 1)))
		{
			text[size] = 0;
			if (!file_read(in, text, size))
			{
				free(text);
				text = 0;
			}
		}
		file_close(in);
	}
	file_delete(PAGE_FILE);
	return text;
}

static const char *get_list(void)
{
	shop *all = shopping.all ? shopping.all : malloc(sizeof(*all));
	const char *wrong = 0;
	char path[80], *text;
	int page, count = SHOP_PAGE;

	shopping.step = "getting the list";
	if (!all)
		return "out of memory";
	shopping.all = 0;
	shop_begin(all);
	for (page = 0; page < PAGES && count == SHOP_PAGE && !wrong; page++)
	{
		snprintf(path, sizeof(path), "/api/apps?count=%d&offset=%d", SHOP_PAGE, page * SHOP_PAGE);
		if ((text = ask(path, &wrong)))
		{
			wrong = (count = shop_add(all, text)) < 0 ? "that was not the store. try again later" : 0;
			free(text);
		}
	}
	if (wrong || !all->count)
	{
		free(all);
		return wrong ? wrong : "theres nothing in the store right now";
	}
	shop_finish(all);
	shop_look(all, SHOP_RECORDS);
	shopping.all = all;
	return 0;
}

static void look_at_drives(const char *place)
{
	uint64_t room;
	char letter, path[24], was = shopping.drives ? shopping.on[shopping.drive].letter : 0;
	int best = 0, has, best_has = 0;

	shopping.drives = 0;
	for (letter = 'E'; letter <= 'N'; letter++)
	{
		if (!drive_size(letter, &room))
			continue;
		shopping.on[shopping.drives].letter = letter;
		shopping.on[shopping.drives].megabytes = (uint32_t)(room >> 20);
		/* (where theirs are already, n if that is on more than one, where there is the most room) */
		snprintf(path, sizeof(path), "%c:\\%s", letter, place);
		has = what_is(path) == 2;
		if (!shopping.drives || has > best_has || (has == best_has && shopping.on[shopping.drives].megabytes > shopping.on[best].megabytes))
		{
			best = shopping.drives;
			best_has = has;
		}
		shopping.drives++;
	}
	if (!picked)
		shopping.drive = best;
	else
		for (shopping.drive = 0; shopping.drive < shopping.drives - 1 && shopping.on[shopping.drive].letter != was; shopping.drive++)
			;
}

static const char *open_one(void)
{
	const shop_app *app = &shopping.all->list[shopping.chosen];
	const char *wrong, *kind = shopping.all->kind[app->kind];
	volatile int percent;
	char path[120], *text;
	int good;

	shopping.step = "asking the store";
	memset(&shopping.one, 0, sizeof(shopping.one));
	shopping.cover[0] = shopping.folder[0] = 0;
	snprintf(path, sizeof(path), "/api/apps/%s/versions", app->id);
	if (!(text = ask(path, &wrong)))
		return wrong;
	good = shop_newest(&shopping.one, text, kind);
	free(text);
	if (!good || strcmp(shopping.one.id, app->id))
		return "the store has no version of it";
	shop_where(SHOP_RECORDS, app->id, shopping.folder);
	look_at_drives(shop_place(kind));
	if (with_cover)
	{
		snprintf(path, sizeof(path), SITE "/api/Cover/%s?width=256&height=256&format=jpg", app->id);
		if (!fetch_most(path, COVER_FILE, BIGGEST_PAGE, find_host, harbor_luck, &percent, &shopping.stop))
			strcpy(shopping.cover, COVER_FILE);
	}
	return 0;
}

static const char *get_one(void)
{
	shop_app *app = &shopping.all->list[shopping.chosen];
	const shop_version *one = &shopping.one;
	const char *wrong;
	char link[200], folder[PATH_SIZE], place[24], got[24];
	uint64_t need = (uint64_t)one->size + one->extra_size + 2 * 1024 * 1024;
	shop_done done;
	int update = shop_where(SHOP_RECORDS, app->id, folder);

	if (one->refuse[0])
		return one->refuse;
	if (!update)
	{
		snprintf(place, sizeof(place), "%c:\\%s", shopping.on[shopping.drive].letter, shop_place(shopping.all->kind[app->kind]));
		if (!shop_folder(folder, place, app->name))
			return "could not make a folder for it";
	}
	/* (the file n what comes out of it are both there for a moment) */
	if (drive_room(folder) < need * 2)
		return "theres not enough room on that drive";
	snprintf(got, sizeof(got), "%c:\\store.tmp", folder[0]);
	shopping.step = "getting it";
	snprintf(link, sizeof(link), SITE "/api/Download/%s?fileIndex=%d", one->version_id, one->which);
	wrong = fetch_most(link, got, MOST, find_host, harbor_luck, &shopping.percent, &shopping.stop);
	if (!wrong)
	{
		shopping.step = "unpacking it";
		shopping.percent = 0;
		wrong = shop_unpack(got, folder, update, progress, &done);
	}
	file_delete(got);
	if (wrong)
		return shopping.stop ? "stopped" : wrong;
	shopping.can_stop = 0;
	strcpy(shopping.folder, folder);
	app->here = SHOP_HERE;
	if (!shop_record(SHOP_RECORDS, app->id, one->version_id, folder))
		snprintf(shopping.words, sizeof(shopping.words), "its in, but could not write that down on E:");
	else if (done.left_out)
		snprintf(shopping.words, sizeof(shopping.words), "its in. %d file%s had a name this drive cant have", done.left_out, done.left_out == 1 ? "" : "s");
	/* the pictures are extra: without them it is fine too */
	if (one->extra[0])
	{
		shopping.step = "getting its pictures";
		shopping.name[0] = 0;
		snprintf(link, sizeof(link), SITE "%s", one->extra);
		if (!fetch_most(link, got, MOST, find_host, harbor_luck, &shopping.percent, &shopping.stop))
			shop_unpack_extra(got, folder, progress);
		file_delete(got);
	}
	if (!shopping.words[0])
		snprintf(shopping.words, sizeof(shopping.words), "its in %.100s", folder);
	return 0;
}

static DWORD WINAPI work(LPVOID nothing)
{
	const char *wrong;

	(void)nothing;
	wrong = shopping.what == SHOPPING_LIST ? get_list() : shopping.what == SHOPPING_OPEN ? open_one() : get_one();
	shopping.good = !wrong;
	if (wrong)
		snprintf(shopping.words, sizeof(shopping.words), "%s", wrong);
	shopping.name[0] = 0;
	shopping.done = 1;
	shopping.busy = 0;
	return 0;
}

int shopping_go(int what, int chosen, int cover)
{
	if (shopping.busy || (what != SHOPPING_LIST && (!shopping.all || chosen < 0 || chosen >= shopping.all->count)))
		return 0;
	if (thread)
	{
		WaitForSingleObject(thread, INFINITE);
		CloseHandle(thread);
	}
	shopping.what = what;
	shopping.chosen = chosen;
	shopping.can_stop = 1;
	shopping.percent = -1;
	shopping.step = "";
	shopping.name[0] = shopping.words[0] = 0;
	shopping.stop = shopping.done = 0;
	with_cover = cover;
	shopping.busy = 1;
	thread = CreateThread(NULL, 128 * 1024, work, NULL, 0, NULL);
	if (!thread)
	{
		strcpy(shopping.words, "out of memory");
		shopping.good = shopping.busy = 0;
		shopping.done = 1;
	}
	return 1;
}

void shopping_pick(int way)
{
	if (shopping.busy || !shopping.drives)
		return;
	shopping.drive = (shopping.drive + shopping.drives + way) % shopping.drives;
	picked = 1;
}

void shopping_end(void)
{
	shopping.stop = 1;
	if (thread)
		WaitForSingleObject(thread, 25000);
}

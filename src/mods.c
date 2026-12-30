/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

MODS.C: see mods.h */

#include "mods.h"
#include "fetch.h"
#include "files.h"
#include "update.h"
#include "online/platform_nxdk.h"

#include <stdio.h>
#include <string.h>
#include <windows.h>

mods_state mods;
patch_sheet mods_sheet;

static recomp list[RECOMPS];
static int recomps, loaded, lucky;
static patch_game game;
static char folder[PATH_SIZE], name[PATCH_NAME], patches[PATH_SIZE];
static int of_update;
static uint8_t was[PATCH_ROWS];

static int progress(int percent, const char *what)
{
	mods.percent = percent;
	if (what)
		snprintf(mods.name, sizeof(mods.name), "%s", mods.step && !strcmp(what, mods.step) ? "" : what);
	return mods.can_stop && mods.stop;
}

/* "\Device\Harddisk0\Partition6\Apps\Proteus\default.xbe" is F:\Apps\Proteus */
static int folder_of_nomad(char *to, int size)
{
	static const char begin[] = "\\Device\\Harddisk0\\Partition";
	char text[PATH_SIZE + 40] = "", *slash;
	file in = file_open("E:\\XboxHomebrew\\proteus.txt");
	uint32_t length;
	int partition = 0;

	if (!in)
		return 0;
	length = file_size(in) < sizeof(text) - 1 ? file_size(in) : sizeof(text) - 1;
	if (!file_read(in, text, length))
		length = 0;
	text[length] = 0;
	file_close(in);
	if (strncmp(text, begin, sizeof(begin) - 1) || !(slash = strrchr(text, '\\')))
		return 0;
	*slash = 0;
	for (slash = text + sizeof(begin) - 1; *slash >= '0' && *slash <= '9'; slash++)
		partition = partition * 10 + *slash - '0';
	if (partition != 1 && partition < 6)
		return 0;
	return snprintf(to, size, "%c:%s\\patches", partition == 1 ? 'E' : 'F' + partition - 6, slash) < size;
}

static int anything_in(const char *path)
{
	char one[60];
	void *state = 0;
	int any = folder_next(&state, path, 1, one, sizeof(one)) || folder_next(&state, path, 0, one, sizeof(one));

	folder_stop(&state);
	return any;
}

static void load(void)
{
	int bad = 0;

	if (loaded)
		return;
	mods.step = "reading the patches";
	recomps = recomps_load(list, RECOMPS, MODS_RECOMPS, &bad);
	/* nobody needs them twice: nomad's do when there are none here */
	strcpy(patches, MODS_PATCHES);
	if (!anything_in(patches) && (!folder_of_nomad(patches, sizeof(patches)) || !anything_in(patches)))
		strcpy(patches, MODS_PATCHES);
	patches_with(list, recomps, patches);
	patches_load(patches, progress);
	mods.count = patches_load_more(MODS_TRAINERS, progress);
	loaded = !mods.stop;
}

static void keep(void)
{
	int i;

	for (i = 0; i < PATCH_ROWS; i++)
		was[i] = i < mods_sheet.rows && mods_sheet.row[i].on;
}

int mods_changed(void)
{
	int i;

	for (i = 0; i < mods_sheet.rows; i++)
		if (was[i] != !!mods_sheet.row[i].on)
			return 1;
	return mods_sheet.changed;
}

static const char *open_game(void)
{
	char path[PATH_SIZE];
	patch_game updates[4];
	int error, found;

	mods_sheet.rows = mods_sheet.fit = 0;
	load();
	if (mods.stop)
		return "stopped";
	if (!patches_game(folder, name, &game))
		return "it does not say which game it is";
	snprintf(path, sizeof(path), "E:\\TDATA\\%08x", (unsigned)game.title);
	found = patches_find(path, updates, 0, 4, 0);
	mods.update = found > 0;
	if (of_update && found)
		game = updates[found - 1];
	mods.step = "looking what fits";
	/* (stopped halfway it knows nothing) */
	mods.can_stop = 0;
	error = patches_open(&game, &mods_sheet, progress);
	if (error)
		mods_sheet.rows = mods_sheet.fit = 0;
	keep();
	return error ? recomp_error(error) : 0;
}

static const char *apply(void)
{
	static char why[100];
	int error, i, any = 0;

	mods.step = "putting it in";
	mods.can_stop = 0;
	why[0] = 0;
	error = patches_apply(&mods_sheet, why, sizeof(why), progress);
	if (error)
		return why[0] ? why : recomp_error(error);
	keep();
	for (i = 0; i < mods_sheet.rows; i++)
		any |= mods_sheet.row[i].on;
	snprintf(mods.words, sizeof(mods.words), "%s", why[0] ? why : any ? "its in, it starts like that from now on" : "all out, the game is as it was");
	return 0;
}

/* ---------- from the net */

static int find_host(const char *host, int port, unsigned char address[4])
{
	np_address found;

	if (mods.stop || !nxdk_find(host, (uint16_t)port, &found))
		return 0;
	memcpy(address, found.ip, 4);
	return 1;
}

static void luck(unsigned char *to, int size) { nxdk_random(NULL, to, size); }

void mods_stir(void) { nxdk_random_stir(); }

static volatile int fetched;

static int get(const char *link, const char *path) { return !fetch_file(link, path, find_host, luck, &fetched, &mods.stop); }

/* the percent is where fetch.c puts it, n mods.percent is an int like that */
static const char *fetch(const char *link, const char *path)
{
	return fetch_file(link, path, find_host, luck, (volatile int *)&mods.percent, &mods.stop);
}

/* Jay's whole collection. It replaces the one that was got before, and only when all of it is there */
static const char *get_jay(void)
{
	char part[PATH_SIZE + 10], whole[PATH_SIZE + 40];
	const char *wrong = 0;
	int count = 0, tries;

	mods.step = "getting jays patches";
	folder_make(patches);
	snprintf(part, sizeof(part), "%s\\new.tmp", patches);
	snprintf(whole, sizeof(whole), "%s\\" PATCHES_JAY_FILE, patches);
	/* (github makes the zip when somebody asks for it, and the first one to ask may not get all of it) */
	for (tries = 0; tries < 3 && !mods.stop && !count; tries++)
	{
		if (tries)
			Sleep(1000);
		mods.percent = -1;
		wrong = fetch(PATCHES_JAY, part);
		if (wrong && strncmp(wrong, "it broke off", 12))
			break;
		count = wrong ? 0 : patches_count(part);
	}
	if (!wrong && !count)
		wrong = "that was not the whole file. try again later";
	else if (!wrong && !file_move(part, whole))
		wrong = "could not write it. is the drive full?";
	file_delete(part);
	if (mods.stop)
		return "stopped";
	if (wrong)
		return wrong;
	loaded = 0;
	if ((wrong = open_game()))
		return wrong;
	snprintf(mods.words, sizeof(mods.words), "%d patches by jay n friends r in", count);
	return 0;
}

static const char *get_newer(void)
{
	const char *wrong;
	int count;

	mods.step = "asking for newer ones";
	mods.percent = -1;
	count = update_fetch(MODS_RECOMPS, get);
	if (mods.stop)
		return "stopped";
	count = count ? update_take(MODS_RECOMPS) : 0;
	if (count)
	{
		loaded = 0;
		if ((wrong = open_game()))
			return wrong;
		snprintf(mods.words, sizeof(mods.words), count == 1 ? "1 new version. put it in to use it" : "%d new versions. put them in to use them", count);
	}
	else
		strcpy(mods.words, "theres nothing newer, or no answer");
	return 0;
}

static DWORD WINAPI work(LPVOID nothing)
{
	const char *wrong;

	(void)nothing;
	mods.words[0] = 0;
	if (mods.what >= MODS_JAY && !lucky)
	{
		nxdk_random_start();
		lucky = 1;
	}
	wrong = mods.what == MODS_OPEN ? open_game() : mods.what == MODS_APPLY ? apply() : mods.what == MODS_JAY ? get_jay() : get_newer();
	if (wrong)
		snprintf(mods.words, sizeof(mods.words), "%s", wrong);
	mods.good = !wrong;
	mods.busy = 0;
	mods.done = 1;
	return 0;
}

int mods_go(int what, const char *in, const char *called, int update)
{
	HANDLE thread;

	if (mods.busy)
		return 0;
	if (what == MODS_OPEN)
	{
		snprintf(folder, sizeof(folder), "%s", in);
		snprintf(name, sizeof(name), "%s", called);
		of_update = update;
		mods.update = 0;
	}
	mods.what = what;
	mods.stop = mods.done = 0;
	mods.can_stop = what != MODS_APPLY;
	mods.percent = -1;
	mods.step = "one sec";
	mods.name[0] = 0;
	mods.busy = 1;
	/* (https n unpacking want more room than a thread gets by itself) */
	if (!(thread = CreateThread(NULL, 128 * 1024, work, NULL, 0, NULL)))
	{
		mods.busy = 0;
		return 0;
	}
	CloseHandle(thread);
	return 1;
}

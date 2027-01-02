/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

LINKING.C: see linking.h. A thread starts the network, asks the store for newer
versions, once when the launcher starts, and gets files. Without a cable or an
answer nobody hears about that. */

#include "linking.h"
#include "address.h"
#include "card.h"
#include "fetch.h"
#include "files.h"
#include "newest.h"
#include "update.h"
#include "online/http.h"

#include <nvnetdrv.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <xboxkrnl/xboxkrnl.h>

enum { CABLE = 1 };

static linking_state now;
static CRITICAL_SECTION lock;
static int have_lock, net_running;
static volatile int net_good;
/* under the lock: is the thread busy, and with asking for versions? */
static int running, asking;
static char newest[1000];
static int updates;
static const char *my_version;
static volatile LONG stop;
static char fetch_link[400], fetch_path[PATH_SIZE], fetch_words[80];
static int fetch_next;
static volatile int fetch_percent, update_percent;
static HANDLE thread;

void linking_get(linking_state *state)
{
	EnterCriticalSection(&lock);
	*state = now;
	state->got = update_percent;
	LeaveCriticalSection(&lock);
	harbor_get(&state->harbor);
}

/* 1 if it has to stop */
static int rest(int milliseconds)
{
	for (; milliseconds > 0 && !stop; milliseconds -= 100)
		Sleep(100);
	return stop != 0;
}

static const char NO_CABLE[] = "no network: the cable is not in";
static const char MONITOR[] = "no network: debug mode is using it";

static void trouble(const char *why)
{
	EnterCriticalSection(&lock);
	snprintf(now.trouble, sizeof(now.trouble), "%s", why);
	LeaveCriticalSection(&lock);
}

void linking_no_cable(void)
{
	trouble(monitor_there() ? MONITOR : NO_CABLE);
}

/* why there is none, or 0. "" when it had to stop */
static const char *start_net(void)
{
	int i;

	if (monitor_there())
	{
		trouble(MONITOR);
		return MONITOR;
	}
	if (!(PhyGetLinkState(TRUE) & CABLE))
	{
		trouble(NO_CABLE);
		return NO_CABLE;
	}
	if (!net_running)
	{
		if (!address_start())
		{
			trouble("no network: it did not start");
			return "no network: it did not start";
		}
		net_running = 1;
	}
	/* (no address yet: the cable may only just have gone in) */
	for (i = 0; !address_there(); i++)
	{
		if (rest(100))
			return "";
		if (i == 30 || i == 60)
			card_again(i == 60);
		/* (a laptop that shares its wifi can take its time) */
		if (i == 100 || i == 160 || i == 220)
			address_ask();
		if (i == 270)
		{
			trouble("no network: the router gave no address");
			return "no network: the router gave no address";
		}
	}
	address_check(&stop);
	if (stop)
		return "";
	/* ("no internet" stays till a name is found) */
	EnterCriticalSection(&lock);
	if (!strncmp(now.trouble, "no network", 10))
		now.trouble[0] = 0;
	LeaveCriticalSection(&lock);
	net_good = 1;
	return 0;
}

/* for harbor.h. The thread down there starts the network, so somebody who wants it starts that */
static const char *net(int wanted)
{
	static char why[sizeof(now.trouble)];
	int busy;

	if (monitor_there())
		return MONITOR;
	if (!(PhyGetLinkState(TRUE) & CABLE))
		return NO_CABLE;
	if (net_good && address_there())
		return 0;
	if (wanted && linking_ask_newest(my_version))
		return "";
	EnterCriticalSection(&lock);
	busy = running;
	snprintf(why, sizeof(why), "%s", now.trouble[0] ? now.trouble : "no network. try again in a bit");
	LeaveCriticalSection(&lock);
	return busy ? "" : why;
}

void linking_open(const char *version)
{
	if (!have_lock)
		InitializeCriticalSection(&lock);
	have_lock = 1;
	my_version = version;
	harbor_look();
	harbor_start("nomad", version, net);
}

static void ask_newest(void)
{
	static char answer[sizeof(newest)];
	char words[80], address[64];
	unsigned char store[4];

	if (start_net() || stop)
		return;
	if (!harbor_find(LINK_HOST, 80, store))
	{
		if (!stop)
		{
			address_words(address, sizeof(address));
			snprintf(words, sizeof(words), "no internet. ip %s", address);
			trouble(words);
		}
		return;
	}
	trouble("");
	if (stop)
		return;
	if (http_ask(store, 80, LINK_HOST, NEWEST_PATH, 0, answer, sizeof(answer)) != 200)
		return;
	EnterCriticalSection(&lock);
	memcpy(newest, answer, sizeof(newest));
	LeaveCriticalSection(&lock);
}

int linking_asking(void)
{
	int busy;

	EnterCriticalSection(&lock);
	busy = asking;
	LeaveCriticalSection(&lock);
	return busy;
}

int linking_updates(void)
{
	int there;

	EnterCriticalSection(&lock);
	there = updates;
	updates = 0;
	LeaveCriticalSection(&lock);
	return there;
}

int linking_newest(char *answer, int size)
{
	int there;

	EnterCriticalSection(&lock);
	there = newest[0] != 0;
	if (there)
		snprintf(answer, size, "%s", newest);
	newest[0] = 0;
	LeaveCriticalSection(&lock);
	return there;
}

static int find(const char *host, int port, unsigned char address[4])
{
	if (stop || !harbor_find(host, port, address))
		return 0;
	trouble("");
	return 1;
}

static void fetch_now(void)
{
	const char *wrong = start_net();

	if (!wrong)
		wrong = fetch_file(fetch_link, fetch_path, find, harbor_luck, &fetch_percent, &stop);
	EnterCriticalSection(&lock);
	snprintf(fetch_words, sizeof(fetch_words), "%s", wrong ? wrong : "");
	LeaveCriticalSection(&lock);
}

/* for update.c. Whoever pressed a button goes first, it looks again the next time */
static int get_update(const char *link, const char *path)
{
	static const char games[] = "D:\\recomps\\";
	const char *name = strrchr(link, '/');
	int busy, good;

	EnterCriticalSection(&lock);
	busy = stop || fetch_next;
	update_percent = -1;
	/* (asking what there is takes no time, and mostly there is nothing) */
	if (!busy && strncmp(link, "https://api.", 12))
	{
		if (!strncmp(path, games, sizeof(games) - 1))
			snprintf(now.getting, sizeof(now.getting), "%.*s", (int)strcspn(path + sizeof(games) - 1, "\\"), path + sizeof(games) - 1);
		else if (name && !strncmp(name, "/Proteus-", 9) && strlen(name) > 13)
			snprintf(now.getting, sizeof(now.getting), "proteus %.*s", (int)strlen(name) - 13, name + 9);
	}
	LeaveCriticalSection(&lock);
	good = !busy && !fetch_file(link, path, find, harbor_luck, &update_percent, &stop);
	return good;
}

static void look_for_updates(void)
{
	int what = 0;

	/* (a new launcher starts again, and gets the games then) */
	if (!stop && !start_net())
		what = update_fetch_self("D:", "JizzyRivers/proteus", "Proteus", my_version, get_update) ? UPDATED_ITSELF
			: update_fetch("D:\\recomps", get_update) ? UPDATED_GAMES : 0;
	EnterCriticalSection(&lock);
	updates = what;
	now.getting[0] = 0;
	LeaveCriticalSection(&lock);
}

static DWORD WINAPI work(LPVOID nothing)
{
	(void)nothing;
	if (asking)
	{
		ask_newest();
		look_for_updates();
	}
	EnterCriticalSection(&lock);
	asking = 0;
	while (fetch_next)
	{
		LeaveCriticalSection(&lock);
		fetch_now();
		EnterCriticalSection(&lock);
		fetch_next = 0;
	}
	running = 0;
	LeaveCriticalSection(&lock);
	return 0;
}

/* (under the lock) */
static int start_work(void)
{
	if (thread)
	{
		/* (it said it is done: this takes no time) */
		WaitForSingleObject(thread, INFINITE);
		CloseHandle(thread);
	}
	stop = 0;
	running = 1;
	thread = CreateThread(NULL, 64 * 1024, work, NULL, 0, NULL);
	if (!thread)
		running = 0;
	return running;
}

int linking_ask_newest(const char *version)
{
	int good;

	my_version = version;
	/* (looking for an address would only take time) */
	if (!(PhyGetLinkState(TRUE) & CABLE))
		return 0;
	EnterCriticalSection(&lock);
	good = !running;
	if (good)
	{
		asking = 1;
		if (!start_work())
			asking = 0;
	}
	LeaveCriticalSection(&lock);
	return good;
}

int linking_fetch(const char *link, const char *path)
{
	int good;

	if (!(PhyGetLinkState(TRUE) & CABLE))
		return -1;
	EnterCriticalSection(&lock);
	good = (!running || asking) && !fetch_next && strlen(link) < sizeof(fetch_link) && strlen(path) < sizeof(fetch_path);
	if (good)
	{
		strcpy(fetch_link, link);
		strcpy(fetch_path, path);
		strcpy(fetch_words, "out of memory");
		fetch_percent = -1;
		fetch_next = 1;
		if (!running && !start_work())
			good = fetch_next = 0;
	}
	LeaveCriticalSection(&lock);
	return good;
}

int linking_fetching(int *percent, char *words, int size)
{
	int busy;

	EnterCriticalSection(&lock);
	busy = fetch_next;
	*percent = fetch_percent;
	snprintf(words, size, "%s", busy ? "" : fetch_words);
	LeaveCriticalSection(&lock);
	return busy;
}

void linking_stop(void)
{
	EnterCriticalSection(&lock);
	if (fetch_next)
		stop = 1;
	LeaveCriticalSection(&lock);
}

void linking_shut_down(void)
{
	EnterCriticalSection(&lock);
	stop = 1;
	LeaveCriticalSection(&lock);
	harbor_stop();
	if (thread)
		WaitForSingleObject(thread, 25000);
	if (net_running)
		nvnetdrv_stop();
	net_running = net_good = 0;
}

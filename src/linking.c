/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

LINKING.C: see linking.h. What goes over the wire is in xboxgames-online's
LINKING.md. The same thread asks the store for newer versions, once when the
launcher starts: without a cable or an answer nobody hears about that. */

#include "linking.h"
#include "address.h"
#include "card.h"
#include "fetch.h"
#include "files.h"
#include "newest.h"
#include "update.h"
#include "store_key.h"
#include "online/http.h"
#include "online/link.h"
#include "online/platform_nxdk.h"

#include <nvnetdrv.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <xboxkrnl/xboxkrnl.h>

enum { MINUTES = 10, CABLE = 1 };

static linking_state now;
static CRITICAL_SECTION lock;
static int have_lock, net_running;
/* under the lock: is the thread busy, only with asking for versions, and has it to link after that? */
static int running, asking, link_next;
static char newest[1000];
static int updates;
static const char *my_version;
static volatile LONG stop;
static char fetch_link[400], fetch_path[PATH_SIZE], fetch_words[80];
static int fetch_next;
static volatile int fetch_percent, update_percent;
static HANDLE thread;

static void say(int step, const char *words)
{
	EnterCriticalSection(&lock);
	now.step = step;
	snprintf(now.words, sizeof(now.words), "%.70s", words);
	LeaveCriticalSection(&lock);
}

void linking_get(linking_state *state)
{
	EnterCriticalSection(&lock);
	*state = now;
	state->got = update_percent;
	LeaveCriticalSection(&lock);
}

/* (the font has ASCII only: one ? for each letter that is something else) */
static void ascii(char *to, int size, const char *from)
{
	int i;

	for (i = 0; *from && i < size - 1; from++)
		if ((*from & 0xC0) != 0x80)
			to[i++] = *from & 0x80 ? '?' : *from;
	to[i] = 0;
}

static void set_account(const link_account *account)
{
	EnterCriticalSection(&lock);
	ascii(now.user, sizeof(now.user), account->user[0] ? account->user : account->id);
	ascii(now.key, sizeof(now.key), account->id);
	LeaveCriticalSection(&lock);
}

/* what its owner calls it, in UTF-8 */
static void own_name(char *name, int size)
{
	static uint8_t names[LINK_NAMES_SIZE];
	file in = file_open(LINK_NAMES);

	name[0] = 0;
	if (!in)
		return;
	if (file_size(in) == sizeof(names) && file_read(in, names, sizeof(names)))
		link_name(names, sizeof(names), name, size);
	file_close(in);
}

void linking_look(void)
{
	link_account account;
	char text[256], name[100];
	file in;
	uint32_t size;

	if (!have_lock)
		InitializeCriticalSection(&lock);
	have_lock = 1;
	own_name(name, sizeof(name));
	EnterCriticalSection(&lock);
	ascii(now.name, sizeof(now.name), name);
	LeaveCriticalSection(&lock);
	in = file_open(LINK_FILE);
	if (!in)
		return;
	size = file_size(in);
	if (size >= sizeof(text))
		size = sizeof(text) - 1;
	text[size] = 0;
	if (file_read(in, text, size) && link_read(&account, text))
		set_account(&account);
	file_close(in);
	crypto_wipe(text, sizeof(text));
	crypto_wipe(&account, sizeof(account));
}

static int save(const link_account *account)
{
	char text[256];
	int length = link_write(account, text, sizeof(text)), good;
	file out;

	folder_make(LINK_FOLDER);
	out = file_create(LINK_FILE ".new");
	if (!out)
		return 0;
	good = length && file_write(out, text, (uint32_t)length);
	good = file_close(out) && good && file_move(LINK_FILE ".new", LINK_FILE);
	crypto_wipe(text, sizeof(text));
	return good;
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
		nxdk_random_start();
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
	return 0;
}

static int store_key(uint8_t key[32])
{
	unsigned value;
	int i;

	if (strlen(STORE_KEY) != 64)
		return 0;
	for (i = 0; i < 32; i++)
	{
		if (sscanf(&STORE_KEY[i * 2], "%2x", &value) != 1)
			return 0;
		key[i] = (uint8_t)value;
	}
	return 1;
}

/* why it did not work, or 0 */
static const char *link_up(link_try *link, link_account *account)
{
	static char answer[1024];
	np_address store;
	uint8_t key[32], random[32];
	char path[80], name[100];
	const char *wrong;
	DWORD start;
	int state;

	if (!store_key(key))
		return "this version cannot link yet, get the newest one";
	if ((wrong = start_net()))
		return wrong;
	if (stop)
		return 0;
	say(LINKING_BUSY, "asking harbor for a code");
	if (!nxdk_find(LINK_HOST, 80, &store))
		return "could not find harbor. is there internet?";
	nxdk_random(NULL, random, sizeof(random));
	own_name(name, sizeof(name));
	link_ask(link, random, key, name[0] ? name : "Xbox", answer, sizeof(answer));
	if (!http_ask(store.ip, store.port, LINK_HOST, LINK_START, answer, answer, sizeof(answer)))
		return "harbor does not answer. try again later";
	if (!link_answer(link, answer))
		return link_error(answer) ? link_error(answer) : "that was not harbor. nothing was linked";
	EnterCriticalSection(&lock);
	strcpy(now.code, link->code);
	now.step = LINKING_CODE;
	LeaveCriticalSection(&lock);

	snprintf(path, sizeof(path), LINK_POLL "%s", link->ticket);
	start = GetTickCount();
	while (GetTickCount() - start < MINUTES * 60 * 1000)
	{
		if (rest(LINK_WAIT * 1000))
			return 0;
		/* (no answer once is nothing: it asks again) */
		if (!http_ask(store.ip, store.port, LINK_HOST, path, 0, answer, sizeof(answer)))
			continue;
		state = link_poll(link, answer, account);
		if (state == LINK_DONE)
		{
			if (!save(account))
				return "could not write to E:";
			set_account(account);
			return 0;
		}
		/* (a web server's own page about being busy is not an answer) */
		if (state == LINK_BAD && link_error(answer))
			return link_error(answer);
	}
	return "nobody typed the code in. try again";
}

static void ask_newest(void)
{
	static char answer[sizeof(newest)];
	char words[80], address[64];
	np_address store;

	if (start_net() || stop)
		return;
	if (!nxdk_find(LINK_HOST, 80, &store))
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
	if (http_ask(store.ip, store.port, LINK_HOST, NEWEST_PATH, 0, answer, sizeof(answer)) != 200)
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

static void link_now(void)
{
	link_try link;
	link_account account;
	const char *wrong;

	wrong = link_up(&link, &account);
	crypto_wipe(&link, sizeof(link));
	crypto_wipe(&account, sizeof(account));
	say(wrong && !stop ? LINKING_FAILED : LINKING_IDLE, wrong && !stop ? wrong : "");
}

static int find_host(const char *host, int port, unsigned char address[4])
{
	np_address found;

	if (stop || !nxdk_find(host, (uint16_t)port, &found))
		return 0;
	trouble("");
	memcpy(address, found.ip, 4);
	return 1;
}

static void luck(unsigned char *to, int size)
{
	nxdk_random(NULL, to, size);
}

static void fetch_now(void)
{
	const char *wrong = start_net();

	if (!wrong)
		wrong = fetch_file(fetch_link, fetch_path, find_host, luck, &fetch_percent, &stop);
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
	busy = stop || fetch_next || link_next;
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
	good = !busy && !fetch_file(link, path, find_host, luck, &update_percent, &stop);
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
	while (link_next)
	{
		link_next = 0;
		LeaveCriticalSection(&lock);
		link_now();
		EnterCriticalSection(&lock);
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
		link_next = 0;
		if (!start_work())
			asking = 0;
	}
	LeaveCriticalSection(&lock);
	return good;
}

void linking_start(void)
{
	int good = 1;

	EnterCriticalSection(&lock);
	/* (still busy with stopping: the button has to be pressed again) */
	if (running && !asking)
	{
		LeaveCriticalSection(&lock);
		return;
	}
	link_next = 1;
	now.step = LINKING_BUSY;
	strcpy(now.words, "starting the network");
	if (!running)
		good = start_work();
	LeaveCriticalSection(&lock);
	if (!good)
		say(LINKING_FAILED, "out of memory");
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
	/* (it was still waiting for its turn) */
	if (asking && !fetch_next)
	{
		link_next = 0;
		now.step = LINKING_IDLE;
	}
	else
		stop = 1;
	LeaveCriticalSection(&lock);
}

void linking_shut_down(void)
{
	EnterCriticalSection(&lock);
	stop = 1;
	link_next = 0;
	LeaveCriticalSection(&lock);
	if (thread)
		WaitForSingleObject(thread, 25000);
	if (net_running)
		nvnetdrv_stop();
	net_running = 0;
}

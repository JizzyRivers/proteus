/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

HARBOR.C: see harbor.h. What goes over the wire for linking is in xboxgames-online's
LINKING.md, the rest in online/here.h */

#include "harbor.h"
#include "files.h"
#include "store_key.h"

static volatile long stop;
/* (nobody waits for a slow answer when a game starts) */
#define HTTP_STOPPED stop
#include "online/http.h"
#include "online/platform_nxdk.h"

enum { MINUTES = 10, AWAY = 15 * 60 * 1000 };

static harbor_state now;
static char news[HERE_NEWS];
static CRITICAL_SECTION lock, luck_lock;
static int have_locks, lucky;
static link_account account;		/* only the thread, once it runs */
static int linked;
static volatile int link_next, cancel;
static volatile int order;
static volatile DWORD touched;
static harbor_net net;
static char app[12], version[16];
static HANDLE thread;

/* ---------- for everybody */

static void locks(void)
{
	if (have_locks)
		return;
	InitializeCriticalSection(&lock);
	InitializeCriticalSection(&luck_lock);
	have_locks = 1;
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
#define ASCII(text) ascii(text, sizeof(text), text)

static void say(int step, const char *words)
{
	EnterCriticalSection(&lock);
	now.step = step;
	snprintf(now.words, sizeof(now.words), "%.70s", words);
	LeaveCriticalSection(&lock);
}

void harbor_get(harbor_state *state)
{
	locks();
	EnterCriticalSection(&lock);
	*state = now;
	LeaveCriticalSection(&lock);
}

int harbor_news(char *words, int size)
{
	int there;

	locks();
	EnterCriticalSection(&lock);
	there = news[0] != 0;
	if (there)
		snprintf(words, size, "%s", news);
	news[0] = 0;
	LeaveCriticalSection(&lock);
	return there;
}

int harbor_find(const char *host, int port, unsigned char address[4])
{
	np_address found;

	if (stop || !nxdk_find(host, (uint16_t)port, &found))
		return 0;
	memcpy(address, found.ip, 4);
	return 1;
}

void harbor_luck(unsigned char *to, int size)
{
	locks();
	EnterCriticalSection(&luck_lock);
	if (!lucky)
		nxdk_random_start();
	lucky = 1;
	nxdk_random(NULL, to, size);
	LeaveCriticalSection(&luck_lock);
}

void harbor_touch(void)
{
	touched = GetTickCount();
	/* (when somebody is at it right now, that stirs enough) */
	if (have_locks && lucky && TryEnterCriticalSection(&luck_lock))
	{
		nxdk_random_stir();
		LeaveCriticalSection(&luck_lock);
	}
}

/* ---------- whose Xbox it is */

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

static void set_account(void)
{
	EnterCriticalSection(&lock);
	ascii(now.user, sizeof(now.user), account.user[0] ? account.user : account.id);
	ascii(now.key, sizeof(now.key), account.id);
	now.gone = 0;
	memset(&now.seen, 0, sizeof(now.seen));
	news[0] = 0;
	LeaveCriticalSection(&lock);
	linked = 1;
}

void harbor_look(void)
{
	char text[256], name[100];
	file in;
	uint32_t size;

	locks();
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
		set_account();
	file_close(in);
	crypto_wipe(text, sizeof(text));
}

static int save(const link_account *what)
{
	char text[256];
	int length = link_write(what, text, sizeof(text)), good;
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

/* ---------- linking it */

/* 1 if it has to stop */
static int rest(int milliseconds)
{
	for (; milliseconds > 0 && !stop && !cancel; milliseconds -= 100)
		Sleep(100);
	return stop || cancel;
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
static const char *link_up(link_try *link, link_account *got, char *answer, int size)
{
	unsigned char store[4];
	uint8_t key[32], random[32];
	char path[80], name[100];
	const char *wrong;
	DWORD start;
	int state;

	if (!store_key(key))
		return "this version cannot link yet, get the newest one";
	for (wrong = net(1); wrong && !wrong[0]; wrong = net(0))
		if (rest(100))
			return 0;
	if (wrong)
		return wrong;
	say(HARBOR_BUSY, "asking harbor for a code");
	if (!harbor_find(LINK_HOST, 80, store))
		return "could not find harbor. is there internet?";
	harbor_luck(random, sizeof(random));
	own_name(name, sizeof(name));
	link_ask(link, random, key, name[0] ? name : "Xbox", answer, size);
	if (!http_ask(store, 80, LINK_HOST, LINK_START, answer, answer, size))
		return "harbor does not answer. try again later";
	if (!link_answer(link, answer))
		return link_error(answer) ? link_error(answer) : "that was not harbor. nothing was linked";
	if (cancel)
		return 0;
	EnterCriticalSection(&lock);
	strcpy(now.code, link->code);
	now.step = HARBOR_CODE;
	LeaveCriticalSection(&lock);

	snprintf(path, sizeof(path), LINK_POLL "%s", link->ticket);
	start = GetTickCount();
	while (GetTickCount() - start < MINUTES * 60 * 1000)
	{
		if (rest(LINK_WAIT * 1000))
			return 0;
		/* (no answer once is nothing: it asks again) */
		if (!http_ask(store, 80, LINK_HOST, path, 0, answer, size))
			continue;
		state = link_poll(link, answer, got);
		if (state == LINK_DONE)
		{
			if (!save(got))
				return "could not write to E:";
			account = *got;
			set_account();
			return 0;
		}
		/* (a web server's own page about being busy is not an answer) */
		if (state == LINK_BAD && link_error(answer))
			return link_error(answer);
	}
	return "nobody typed the code in. try again";
}

static void link_now(char *text, int size)
{
	link_try link;
	link_account got;
	const char *wrong;

	memset(&link, 0, sizeof(link));
	memset(&got, 0, sizeof(got));
	wrong = link_up(&link, &got, text, size);
	crypto_wipe(&link, sizeof(link));
	crypto_wipe(&got, sizeof(got));
	say(wrong && !stop && !cancel ? HARBOR_FAILED : HARBOR_IDLE, wrong && !stop && !cancel ? wrong : "");
}

/* ---------- being here */

static void show(here_client *me)
{
	here_seen seen = me->seen;
	int i;

	ASCII(seen.discord_name);
	ASCII(seen.words);
	ASCII(seen.code);
	ASCII(seen.event);
	ASCII(seen.event_game);
	for (i = 0; i < HERE_FRIENDS; i++)
	{
		ASCII(seen.friends[i].name);
		ASCII(seen.friends[i].game);
		ASCII(seen.friends[i].text);
	}
	EnterCriticalSection(&lock);
	now.seen = seen;
	now.gone = me->gone;
	/* (the one before is not shown yet: this one waits) */
	if (me->news[0] && !news[0])
	{
		ascii(news, sizeof(news), me->news);
		me->news[0] = 0;
	}
	LeaveCriticalSection(&lock);
}

static DWORD WINAPI work(LPVOID nothing)
{
	static char text[HERE_TEXT];
	static here_client me;
	unsigned char store[4], random[48];
	const char *path;
	DWORD due = 0;
	int started = 0, found = 0, away, status, wait;

	(void)nothing;
	while (!stop)
	{
		if (link_next)
		{
			link_next = 0;
			link_now(text, sizeof(text));
			/* (maybe with another account) */
			if (linked)
				started = 0;
			continue;
		}
		if (order)
		{
			if (started)
				here_discord(&me, order);
			order = HERE_NOTHING;
			due = GetTickCount();
		}
		away = GetTickCount() - touched > AWAY;
		if (!linked || (away && !(started && me.live)) || (started && (int)(GetTickCount() - due) < 0 && !away))
		{
			Sleep(100);
			continue;
		}
		if (net(0))
		{
			for (wait = 0; wait < 10 && !stop && !link_next; wait++)
				Sleep(100);
			continue;
		}
		if (!started)
		{
			harbor_luck(random, sizeof(random));
			here_start(&me, &account, app, version, random);
			started = 1;
		}
		if (away)
			here_leave(&me);
		if (!found && !(found = harbor_find(LINK_HOST, 80, store)))
		{
			due = GetTickCount() + 30000;
			rest(1000);
			continue;
		}
		if (!here_ask(&me, text, sizeof(text), &path))
			break;
		status = http_ask(store, 80, LINK_HOST, path, text, text, sizeof(text));
		/* (it may have moved) */
		if (!status)
			found = 0;
		wait = here_answer(&me, status, text);
		if (away)
		{
			/* (nobody is here to hear it twice) */
			me.live = me.leaving = 0;
			wait = 0;
		}
		due = GetTickCount() + wait * 1000;
		show(&me);
	}
	crypto_wipe(&me, sizeof(me));
	crypto_wipe(text, sizeof(text));
	return 0;
}

void harbor_start(const char *name, const char *its_version, harbor_net its_net)
{
	locks();
	if (thread)
		return;
	snprintf(app, sizeof(app), "%s", name);
	snprintf(version, sizeof(version), "%s", its_version);
	net = its_net;
	touched = GetTickCount();
	stop = 0;
	thread = CreateThread(NULL, 64 * 1024, work, NULL, 0, NULL);
}

void harbor_link(void)
{
	if (!thread)
	{
		say(HARBOR_FAILED, "out of memory");
		return;
	}
	if (now.step == HARBOR_BUSY || now.step == HARBOR_CODE)
		return;
	cancel = 0;
	say(HARBOR_BUSY, "starting the network");
	link_next = 1;
}

void harbor_cancel(void) { cancel = 1; }

void harbor_discord(int what) { order = what; }

void harbor_stop(void)
{
	stop = 1;
	if (thread)
	{
		WaitForSingleObject(thread, 25000);
		CloseHandle(thread);
	}
	thread = NULL;
}

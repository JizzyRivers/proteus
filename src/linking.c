/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

LINKING.C: see linking.h. What goes over the wire is in xboxgames-online's
LINKING.md. The network is only started when somebody wants to link: the
launcher works fine without a cable. */

#include "linking.h"
#include "files.h"
#include "store_key.h"
#include "online/http.h"
#include "online/link.h"
#include "online/platform_nxdk.h"

#include <nvnetdrv.h>
#include <nxdk/net.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

enum { MINUTES = 10 };

static linking_state now;
static CRITICAL_SECTION lock;
static int have_lock, net_running;
static volatile LONG stop;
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
	LeaveCriticalSection(&lock);
}

static void set_user(const char *user)
{
	int i;

	EnterCriticalSection(&lock);
	/* (the font has ASCII only: one ? for each letter that is something else) */
	for (i = 0; *user && i < (int)sizeof(now.user) - 1; user++)
		if ((*user & 0xC0) != 0x80)
			now.user[i++] = *user & 0x80 ? '?' : *user;
	now.user[i] = 0;
	LeaveCriticalSection(&lock);
}

void linking_look(void)
{
	link_account account;
	char text[256];
	file in;
	uint32_t size;

	if (!have_lock)
		InitializeCriticalSection(&lock);
	have_lock = 1;
	in = file_open(LINK_FILE);
	if (!in)
		return;
	size = file_size(in);
	if (size >= sizeof(text))
		size = sizeof(text) - 1;
	text[size] = 0;
	if (file_read(in, text, size) && link_read(&account, text))
		set_user(account.user[0] ? account.user : account.id);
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

static int start_net(void)
{
	int error, i;

	if (!net_running)
	{
		error = nxNetInit(NULL);
		if (error == -1)
			return 0;
		net_running = 1;
		nxdk_random_start();
	}
	/* (no address yet: the cable may only just have gone in) */
	for (i = 0; ip4_addr_isany_val(*netif_ip4_addr(g_pnetif)); i++)
		if (i == 50 || rest(100))
			return 0;
	return 1;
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
	char path[80];
	DWORD start;
	int state;

	if (!store_key(key))
		return "this version cannot link yet, get the newest one";
	if (!start_net())
		return "no network. is the cable in?";
	if (stop)
		return 0;
	say(LINKING_BUSY, "asking the store for a code");
	if (!nxdk_find(LINK_HOST, 80, &store))
		return "could not find the store. is there internet?";
	nxdk_random(NULL, random, sizeof(random));
	link_ask(link, random, key, "Xbox", answer, sizeof(answer));
	if (!http_ask(store.ip, store.port, LINK_HOST, LINK_START, answer, answer, sizeof(answer)))
		return "the store does not answer. try again later";
	if (!link_answer(link, answer))
		return link_error(answer) ? link_error(answer) : "that was not the store. nothing was linked";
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
			set_user(account->user);
			return 0;
		}
		/* (a web server's own page about being busy is not an answer) */
		if (state == LINK_BAD && link_error(answer))
			return link_error(answer);
	}
	return "nobody typed the code in. try again";
}

static DWORD WINAPI work(LPVOID nothing)
{
	link_try link;
	link_account account;
	const char *wrong;

	(void)nothing;
	wrong = link_up(&link, &account);
	crypto_wipe(&link, sizeof(link));
	crypto_wipe(&account, sizeof(account));
	say(wrong && !stop ? LINKING_FAILED : LINKING_IDLE, wrong && !stop ? wrong : "");
	return 0;
}

void linking_start(void)
{
	if (thread)
	{
		/* (still busy with stopping: the button has to be pressed again) */
		if (WaitForSingleObject(thread, 0) != WAIT_OBJECT_0)
			return;
		CloseHandle(thread);
	}
	stop = 0;
	say(LINKING_BUSY, "starting the network");
	thread = CreateThread(NULL, 64 * 1024, work, NULL, 0, NULL);
	if (!thread)
		say(LINKING_FAILED, "out of memory");
}

void linking_stop(void) { stop = 1; }

void linking_shut_down(void)
{
	stop = 1;
	if (thread)
		WaitForSingleObject(thread, 15000);
	if (net_running)
		nvnetdrv_stop();
	net_running = 0;
}

/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

RENEWAL.C: see renewal.h */

#include "renewal.h"
#include "fetch.h"
#include "harbor.h"
#include "update.h"

#include <windows.h>

renewal_state renewal;
static volatile long stop;
static volatile int percent;
static const char *version;

static int find_host(const char *host, int port, unsigned char address[4]) { return !stop && harbor_find(host, port, address); }

/* (the first thing it gets is the list of what is in the release) */
static int get(const char *link, const char *path)
{
	int good = !stop && !fetch_file(link, path, find_host, harbor_luck, &percent, &stop);

	renewal.answered |= good;
	return good;
}

static DWORD WINAPI work(LPVOID nothing)
{
	(void)nothing;
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
	if (update_fetch_self("D:", "JizzyRivers/proteus", "Pharos", version, get))
	{
		update_waiting_self("D:", renewal.version, sizeof(renewal.version));
		renewal.ready = 1;
	}
	renewal.busy = 0;
	return 0;
}

int renewal_look(const char *mine)
{
	HANDLE thread;

	if (renewal.busy || stop)
		return 0;
	version = mine;
	renewal.ready = renewal.answered = 0;
	renewal.busy = 1;
	/* (https wants more room than a thread gets by itself) */
	if (!(thread = CreateThread(NULL, 128 * 1024, work, NULL, 0, NULL)))
	{
		renewal.busy = 0;
		return 0;
	}
	CloseHandle(thread);
	return 1;
}

void renewal_stop(void) { stop = 1; }

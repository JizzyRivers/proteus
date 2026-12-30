/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

REMOTE.C: see remote.h. Port 7310, one line of words per connection:
  shot          the picture, 640 x 480 x 4 bytes
  press N       a button, by its SDL number
  put SIZE PATH then the bytes. Says ok
  get PATH      the file
  run PATH      starts it
  state         what the program says about itself
  free          memory that is left */

#ifdef DEV

#include "draw.h"
#include "files.h"
#include "remote.h"

#include <SDL.h>
#include <hal/xbox.h>
#include <lwip/netif.h>
#include <lwip/sockets.h>
#include <nxdk/net.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <xboxkrnl/xboxkrnl.h>

#define TEXT2(x) #x
#define TEXT(x) TEXT2(x)
enum { PORT = 7310, QUEUE = 16, CHUNK = 16384 };

extern struct netif *g_pnetif;
/* the buttons on their way. In debug mode there is no network for us, but the monitor
can write in here, n read the picture: tools/monitor.py finds it by its first 8 letters */
static struct { char magic[8]; volatile int queue[QUEUE], put_in, taken_out; uint8_t *volatile picture; volatile int wanted, busy; } box = { .magic = "PRREMOTE" };

static SDL_sem *painted;
static char chunk[CHUNK];
char remote_state[256];

void remote_painted(void)
{
	if (!box.wanted || (!box.picture && !(box.picture = malloc(sizeof(canvas)))))
		return;
	memcpy(box.picture, canvas, sizeof(canvas));
	box.wanted = 0;
	SDL_SemPost(painted);
}

static void (*before_leaving)(void);
void remote_quiet(void (*before)(void)) { before_leaving = before; }

void remote_busy(int busy) { box.busy = busy; }

int remote_button(void)
{
	int button;

	if (box.taken_out == box.put_in)
		return -1;
	button = box.queue[box.taken_out % QUEUE];
	box.taken_out++;
	return button;
}

static int send_all(int line, const void *data, int size)
{
	const char *from = data;
	int done;

	for (; size > 0; size -= done, from += done)
		if ((done = send(line, from, size > CHUNK ? CHUNK : size, 0)) <= 0)
			return 0;
	return 1;
}

static void say(int line, const char *words)
{
	send_all(line, words, strlen(words));
}

static void take_file(int line, const char *path, int size)
{
	file out = file_create(path);
	int got = 0, good = out != NULL;

	while (size > 0 && (got = recv(line, chunk, size > CHUNK ? CHUNK : size, 0)) > 0)
	{
		good = good && file_write(out, chunk, got);
		size -= got;
	}
	if (out)
		good = file_flush(out) & file_close(out) & good;
	say(line, good && !size ? "ok" : "no");
}

static void give_file(int line, const char *path)
{
	file in = file_open(path);
	uint32_t left, now;

	if (!in)
		return;
	for (left = file_size(in); left; left -= now)
	{
		now = left > CHUNK ? CHUNK : left;
		if (!file_read(in, chunk, now) || !send_all(line, chunk, now))
			break;
	}
	file_close(in);
}

static void serve(int line)
{
	char words[320];
	int length = 0, size, skip = 0;
	MM_STATISTICS memory;

	while (length < (int)sizeof(words) - 1 && recv(line, words + length, 1, 0) == 1 && words[length] != '\n')
		length++;
	words[length] = 0;
	if (!strcmp(words, "shot"))
	{
		box.wanted = 1;
		if (!SDL_SemWaitTimeout(painted, 3000))
			send_all(line, box.picture, sizeof(canvas));
	}
	else if (sscanf(words, "press %d", &size) == 1)
	{
		if (box.put_in - box.taken_out < QUEUE)
		{
			box.queue[box.put_in % QUEUE] = size;
			box.put_in++;
		}
		say(line, "ok");
	}
	else if (sscanf(words, "put %d %n", &size, &skip) == 1 && skip)
		take_file(line, words + skip, size);
	else if (!strncmp(words, "get ", 4))
		give_file(line, words + 4);
	else if (!strcmp(words, "state"))
		say(line, remote_state);
	else if (!strcmp(words, "free"))
	{
		memset(&memory, 0, sizeof(memory));
		memory.Length = sizeof(memory);
		MmQueryStatistics(&memory);
		snprintf(words, sizeof(words), "%lu kb free", (unsigned long)memory.AvailablePages * 4);
		say(line, words);
	}
	else if (!strncmp(words, "run ", 4))
	{
		say(line, "ok");
		shutdown(line, SHUT_RDWR);
		closesocket(line);
		Sleep(300);
		if (before_leaving)
			before_leaving();
		XLaunchXBE(words + 4);
	}
}

static int listener(void *own_net)
{
	struct sockaddr_in at = { 0 }, from;
	socklen_t size;
	int door, line;

	if (own_net)
		nxNetInit(NULL);
	while (!g_pnetif || ip4_addr_isany_val(*netif_ip4_addr(g_pnetif)))
		Sleep(200);
	at.sin_family = AF_INET;
	at.sin_port = htons(PORT);
	door = socket(AF_INET, SOCK_STREAM, 0);
	if (door < 0 || bind(door, (struct sockaddr *)&at, sizeof(at)) || listen(door, 2))
		return 0;
	for (;;)
	{
		size = sizeof(from);
		if ((line = accept(door, (struct sockaddr *)&from, &size)) < 0)
		{
			Sleep(100);
			continue;
		}
		if (from.sin_addr.s_addr == inet_addr(TEXT(DEV)))
			serve(line);
		shutdown(line, SHUT_RDWR);
		closesocket(line);
	}
}

void remote_start(int own_net)
{
	painted = SDL_CreateSemaphore(0);
	if (!monitor_there())
		SDL_CreateThread(listener, "remote", own_net ? (void *)1 : NULL);
}

#endif

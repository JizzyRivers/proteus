/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

PADS.C: see pads.h */

#include "pads.h"

#include <SDL.h>
#include <windows.h>

static volatile int ready;
volatile int pads_time;

static int start(void *unused)
{
	DWORD begin = GetTickCount();

	(void)unused;
	/* (it sleeps most of the time. Without this it waits for everybody else) */
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
	SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER);
	pads_time = GetTickCount() - begin;
	ready = 1;
	return 0;
}

void pads_start(void)
{
	SDL_Init(SDL_INIT_EVENTS);
	if (!SDL_CreateThread(start, "pads", NULL))
		start(0);
}

int pads_ready(void) { return ready; }

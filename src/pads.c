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

/* The chip would go on asking the controllers, n writing to memory, while the next game starts.
Halo then never got to see a controller on a real console, only after it was out n in again. In this
state it holds all of them in reset, thats the same as unplugged: the game finds em like after power on */
void pads_stop(void)
{
	volatile uint32_t *usb = (volatile uint32_t *)0xFED00000;	/* the ohci chip the 4 ports r on */
	int i;

	for (i = 0; i < 200 && !ready; i++)
		Sleep(10);
	usb[5] = 0x80000000;		/* HcInterruptDisable: all */
	usb[1] = 0;			/* HcControl: no lists, reset on the cable */
	Sleep(20);
	usb[2] = 1;			/* HcCommandStatus: the chip itself */
	for (i = 0; i < 20 && usb[2] & 1; i++)
		Sleep(1);
	usb[5] = 0x80000000;
	usb[1] = 0;			/* (it wakes up as suspended) */
	usb[6] = 0;			/* HcHCCA: no memory of ours */
	Sleep(60);
}

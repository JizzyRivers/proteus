/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

SOUND_XBOX.C: a thread that keeps some blocks of the tune ready for the sound
chip. It looks at how far the chip is by itself: SDL (and nxdk's callback) wait
for the digital output too, and in xemu that never moves. */

#include "sound.h"
#include "tune.h"

#include <SDL.h>
#include <hal/audio.h>
#include <string.h>
#include <windows.h>

enum { FRAMES = 1024, BLOCKS = 4, BLOCK_BYTES = FRAMES * 4, CHIP_SLOTS = 32 };

/* which of its 32 slots the analog output is playing */
#define CHIP_AT (*(volatile uint8_t *)0xFEC00114)

static int16_t *blocks[BLOCKS];
static SDL_Thread *thread;
static volatile int quiet, quit;

static void give_block(int number)
{
	static int16_t frames[FRAMES * 2];
	static int volume = 256;
	int i;

	if (quiet && !volume)
		memset(frames, 0, sizeof(frames));
	else
	{
		tune_render(frames, FRAMES);
		/* on and off without a click. (Off, the tune waits where it is) */
		if (quiet || volume < 256)
			for (i = 0; i < FRAMES; i++)
			{
				if (i % 4 == 0)
					volume += quiet ? (volume > 0 ? -1 : 0) : (volume < 256 ? 1 : 0);
				frames[i * 2] = frames[i * 2] * volume / 256;
				frames[i * 2 + 1] = frames[i * 2 + 1] * volume / 256;
			}
	}
	memcpy(blocks[number % BLOCKS], frames, BLOCK_BYTES);
	XAudioProvideSamples((unsigned char *)blocks[number % BLOCKS], BLOCK_BYTES, 0);
}

static int feed(void *unused)
{
	int given = 0;

	(void)unused;
	SDL_SetThreadPriority(SDL_THREAD_PRIORITY_TIME_CRITICAL);
	while (given < BLOCKS - 1)
		give_block(given++);
	XAudioPlay();
	while (!quit)
	{
		while (((given - 1 - CHIP_AT) & (CHIP_SLOTS - 1)) < BLOCKS - 1)
			give_block(given++);
		Sleep(5);
	}
	return 0;
}

void sound_start(int muted)
{
	int i;

	quiet = muted;
	tune_start();
	for (i = 0; i < BLOCKS; i++)
	{
		blocks[i] = MmAllocateContiguousMemoryEx(BLOCK_BYTES, 0, 0xFFFFFFFF, 0, PAGE_READWRITE | PAGE_WRITECOMBINE);
		if (!blocks[i])
			return;
	}
	XAudioInit(16, 2, NULL, NULL);
	thread = SDL_CreateThread(feed, "sound", NULL);
}

void sound_mute(int muted) { quiet = muted; }

void sound_stop(void)
{
	if (!thread)
		return;
	quit = 1;
	SDL_WaitThread(thread, NULL);
	thread = NULL;
	XAudioPause();
}

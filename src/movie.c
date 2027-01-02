/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

MOVIE.C: see movie.h. One thread reads n works out the pictures, a few ahead, so that the drive can take its
time now n then. Another one keeps the sound chip fed (like in sound_xbox.c). The clock is the one of the
console, n both of them go by it. */

#include "movie.h"
#include "files.h"
#include "xmv/xmv.h"

#include <hal/audio.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <xboxkrnl/xboxkrnl.h>


enum { SLOTS = 5, AHEAD = 60, LATE = 400, RATE = 48000 };
enum { FREE, READY, SHOWN };

/* ---------- the sound: a ring of it, n its places go on n on */

enum { RING = 1 << 17, FRAMES = 1024, BLOCKS = 4, BLOCK_BYTES = FRAMES * 4, CHIP_SLOTS = 32, CHIP_BEHIND = (BLOCKS - 1) * FRAMES };

/* which of its 32 slots the analog output is playing */
#define CHIP_AT (*(volatile uint8_t *)0xFEC00114)

static int16_t *ring, *blocks[BLOCKS];
static volatile uint32_t ring_in, ring_out;	/* in frames */
static volatile int sounding, sound_silent = 1, sound_on, quit;
static HANDLE sound_thread;

static void give_block(int number)
{
	static int volume;
	int16_t *to = blocks[number % BLOCKS];
	uint32_t at = ring_out;
	int i;

	for (i = 0; i < FRAMES; i++, at++)
	{
		const int16_t *from = ring + (at & (RING - 1)) * 2;
		int there = (int)(ring_in - at) > 0;

		/* (on n off without a click) */
		if (i % 4 == 0)
			volume += sounding ? volume < 256 : -(volume > 0);
		to[i * 2] = there ? (int16_t)(from[0] * volume >> 8) : 0;
		to[i * 2 + 1] = there ? (int16_t)(from[1] * volume >> 8) : 0;
	}
	if (sounding || volume)
		ring_out = at;
	sound_silent = !volume;
	XAudioProvideSamples((unsigned char *)to, BLOCK_BYTES, 0);
}

static DWORD WINAPI feed(LPVOID nothing)
{
	int given = 0;

	(void)nothing;
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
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

/* the first time that there is something to hear */
static void sound_start(void)
{
	int i;

	if (sound_on || quit || (!ring && !(ring = malloc(RING * 4))))
		return;
	for (i = 0; i < BLOCKS; i++)
		if (!blocks[i] && !(blocks[i] = MmAllocateContiguousMemoryEx(BLOCK_BYTES, 0, 0xFFFFFFFF, 0, PAGE_READWRITE | PAGE_WRITECOMBINE)))
			return;
	XAudioInit(16, 2, NULL, NULL);
	sound_on = !!(sound_thread = CreateThread(NULL, 32 * 1024, feed, NULL, 0, NULL));
}

/* ---------- the pictures */

static uint32_t *dots[SLOTS];
static struct { volatile int is; int number; uint32_t time; } slot[SLOTS];
static char wanted[PATH_SIZE];
static int want_wide, want_high, want_loud;
static volatile int want_number;
static volatile int playing_number, playing_wide, playing_high;
static volatile uint32_t clock_start;		/* when its time 0 was */
static HANDLE wake, thread;
static CRITICAL_SECTION door;
volatile int movie_busy;
#ifdef DEV
uint64_t paint_ticks;
uint32_t paints;
#endif

typedef struct
{
	xmv *video;
	file from;
	int number, rate, block, wide, high, running, slept;
	uint32_t base, part, step;		/* base: the time where this round began */
	uint32_t sound_at;			/* how much of the sound of this packet is in the ring */
	int16_t last[2];
#ifdef DEV
	uint64_t worked, showed, read;
	uint32_t pictures, shown, most_worked, shifts;
#endif
} player;

#ifdef DEV
static uint64_t ticks(void) { return KeQueryPerformanceCounter(); }
#endif

static int get(void *with, uint32_t at, void *to, uint32_t size)
{
	return file_seek(with, at) && file_read(with, to, size);
}

static int over(const player *it) { return quit || it->number != want_number; }

/* the sound of this packet, in the 48 kHz that the chip wants: as much as there is room for, the rest the next
time (some have almost 4 seconds in one packet, more than the ring). A second of what was heard stays in
there, one_picture() goes back to it. 0: not all of it yet */
static int give_sound(player *it)
{
	uint32_t size, most;
	const uint8_t *data = xmv_packet_sound(it->video, &size);
	int16_t samples[128];
	int count, i;

	if (!it->rate)
		return 1;
	/* (what one block can become) */
	most = (64u << 16) / (it->step ? it->step : 1) + 2;
	most = most < RING / 4 ? most : RING / 4;
	for (; it->sound_at < size; it->sound_at += it->block)
	{
		if ((int)(ring_in - ring_out) > (int)(RING - RATE - most))
			return 0;
		count = xmv_samples(it->video, data + it->sound_at, size - it->sound_at, samples);
		for (i = 0; i < count; i++)
		{
			for (; it->part < 0x10000; it->part += it->step)
			{
				int16_t *to = ring + (ring_in & (RING - 1)) * 2;
				int part = it->part >> 1;

				/* (only with a rate that nothing has) */
				if ((int)(ring_in - ring_out) >= RING - 2)
					continue;
				to[0] = (int16_t)(it->last[0] + ((samples[i * 2] - it->last[0]) * part >> 15));
				to[1] = (int16_t)(it->last[1] + ((samples[i * 2 + 1] - it->last[1]) * part >> 15));
				ring_in++;
			}
			it->part -= 0x10000;
			it->last[0] = samples[i * 2], it->last[1] = samples[i * 2 + 1];
		}
	}
	return 1;
}

/* n now it goes: what was worked out so far is for this moment n the ones after it */
static void run(player *it)
{
	/* (what goes to the chip now is heard when the blocks before it are over) */
	clock_start = GetTickCount() + (it->rate ? CHIP_BEHIND * 1000 / RATE : 0);
	if (it->rate)
		sounding = 1;
	playing_wide = it->wide, playing_high = it->high;
	playing_number = it->number;
	it->running = 1;
}

/* a place for the next one. -1: nobody wants it any more */
static int next_slot(player *it)
{
	int i;

	for (;;)
	{
		for (i = 0; i < SLOTS; i++)
			if (slot[i].is == FREE || (slot[i].is == READY && slot[i].number != it->number))
				return i;
		if (!it->running)
			run(it);
		if (over(it))
			return -1;
		it->slept = 1;
		Sleep(4);
	}
}

static void one_picture(player *it, uint32_t time)
{
	int late = it->running ? (int)(GetTickCount() - clock_start - time) : 0, i;

	/* (it can not keep up, or the drive was busy: everything a bit later then. N whoever paints gets a turn) */
	if (late > LATE)
	{
		Sleep(20);
		clock_start += late;
		ring_out -= it->rate ? late * (RATE / 1000) : 0;
#ifdef DEV
		it->shifts++;
#endif
		late = 0;
	}
	/* (its moment is over. But one of them has to be seen now n then) */
	if (late > 40 && ++it->slept < 4)
		return;
	if ((i = next_slot(it)) < 0)
		return;
	it->slept = 0;
	slot[i].is = FREE;
#ifdef DEV
	uint64_t begin = ticks();
#endif
	xmv_show(it->video, dots[i], it->wide, it->high);
#ifdef DEV
	it->showed += ticks() - begin;
#endif
	slot[i].number = it->number;
	slot[i].time = time;
	slot[i].is = READY;
#ifdef DEV
	it->shown++;
#endif
}

#ifdef DEV
/* how well it goes, for a pc that looks */
static void write_down(const player *it, const char *path)
{
	static char words[3000];
	static int length;
	uint32_t a = (uint32_t)(KeQueryPerformanceFrequency() / 1000), count = it->pictures ? it->pictures : 1;
	file out;

	if (length > (int)sizeof(words) - 500)
		length = 0;
	length += snprintf(words + length, sizeof(words) - length, "%s: %ux%u, %u pictures, %u shown, each %u us to work out (most %u), %u us to show, %u us to read, %u shifts. %u paints of %u us\r\n",
		path, it->wide, it->high, it->pictures, it->shown, (unsigned)(it->worked * 1000 / a / count), (unsigned)((uint64_t)it->most_worked * 1000 / a),
		(unsigned)(it->showed * 1000 / a / (it->shown ? it->shown : 1)), (unsigned)(it->read * 1000 / a / count), it->shifts, paints, (unsigned)(paint_ticks * 1000 / a / (paints ? paints : 1)));
	paints = 0, paint_ticks = 0;
	if ((out = file_create("D:\\movie.log")))
	{
		file_write(out, words, length);
		file_close(out);
	}
}
#define TIME(what, sum) do { uint64_t begin = ticks(); what; sum += ticks() - begin; } while (0)
#else
#define TIME(what, sum) what
#define write_down(it, path)
#endif

static void play(const char *path, int most_wide, int most_high, int loud, int number)
{
	player it = { .number = number };
	uint32_t time = 0;
	const char *why;
	int whole, got = 1, wide, high, i, pictures = 0;

	if (!(it.from = file_open(path)))
		return;
	if ((it.video = xmv_open(get, it.from, file_size(it.from), &why)))
	{
		/* (however many dots it has, they r all made for a 4:3 screen) */
		xmv_size(it.video, &wide, &high);
		it.wide = most_wide, it.high = most_wide * 3 / 4;
		if (it.high > most_high)
			it.high = most_high, it.wide = most_high * 4 / 3;
		it.rate = loud ? xmv_sound(it.video, &it.block) : 0;
		if (it.rate)
			sound_start();
		if (!sound_on)
			it.rate = 0;
		if (it.rate)
		{
			/* (the one before it has to be quiet first) */
			for (i = 0; i < 40 && !sound_silent; i++)
				Sleep(5);
			ring_in = ring_out = 0;
			it.step = ((uint32_t)it.rate << 16) / RATE;
		}
		while (!over(&it))
		{
			TIME(got = xmv_packet(it.video), it.read);
			if (got <= 0)
			{
				/* (one that is broken n gives no picture would go round n round for nothing) */
				if (!pictures)
					break;
				pictures = 0;
				xmv_again(it.video);
				/* the sound of it n its pictures r not the same length: both begin again at the same moment */
				it.base = time + AHEAD;
				if (it.rate && it.running)
				{
					while ((int)(it.base * (RATE / 1000) - ring_in) > 0 && (int)(ring_in - ring_out) < RING - 2)
					{
						ring[(ring_in & (RING - 1)) * 2] = ring[(ring_in & (RING - 1)) * 2 + 1] = 0;
						ring_in++;
					}
					ring_in = it.base * (RATE / 1000);
				}
				continue;
			}
			it.sound_at = 0;
			while (!over(&it) && xmv_picture(it.video, &time, &whole))
			{
				give_sound(&it);
#ifdef DEV
				uint64_t begin = ticks();
#endif
				xmv_work(it.video);
#ifdef DEV
				begin = ticks() - begin;
				it.worked += begin;
				it.most_worked = begin > it.most_worked ? (uint32_t)begin : it.most_worked;
				it.pictures++;
#endif
				time += it.base;
				one_picture(&it, time);
				pictures++;
			}
			/* (the next packet takes the place of this one) */
			while (!over(&it) && !give_sound(&it))
			{
				if (!it.running)
					run(&it);
				Sleep(4);
			}
		}
		/* (shorter than what it works out ahead) */
		if (!it.running && !over(&it) && pictures)
			run(&it);
		write_down(&it, path);
		xmv_close(it.video);
	}
	file_close(it.from);
}

static DWORD WINAPI work(LPVOID nothing)
{
	char path[PATH_SIZE];
	int wide, high, loud, number;

	(void)nothing;
	/* (it sleeps most of the time, n it has to be there in time) */
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
	for (;;)
	{
		WaitForSingleObject(wake, INFINITE);
		if (quit)
			return 0;
		EnterCriticalSection(&door);
		strcpy(path, wanted);
		wide = want_wide, high = want_high, loud = want_loud, number = want_number;
		movie_busy = !!path[0];
		LeaveCriticalSection(&door);
		if (path[0])
			play(path, wide, high, loud, number);
		sounding = 0;
		movie_busy = 0;
	}
}

void movie_want(const char *path, int most_wide, int most_high, int loud)
{
	int i;

	most_wide = most_wide > MOVIE_WIDE ? MOVIE_WIDE : most_wide, most_high = most_high > MOVIE_HIGH ? MOVIE_HIGH : most_high;
	if (quit || (!strcmp(path, wanted) && (!path[0] || (want_wide == most_wide && want_high == most_high && want_loud == loud))))
		return;
	if (!thread)
	{
		for (i = 0; i < SLOTS; i++)
			if (!dots[i] && !(dots[i] = malloc(MOVIE_WIDE * MOVIE_HIGH * 4)))
				return;
		InitializeCriticalSection(&door);
		wake = CreateEvent(NULL, FALSE, FALSE, NULL);
		if (!(thread = CreateThread(NULL, 128 * 1024, work, NULL, 0, NULL)))
			return;
	}
	EnterCriticalSection(&door);
	snprintf(wanted, sizeof(wanted), "%s", path);
	want_wide = most_wide, want_high = most_high, want_loud = loud;
	want_number++;
	sounding = 0;
	LeaveCriticalSection(&door);
	/* (nobody looks at the one before it any more) */
	for (i = 0; i < SLOTS; i++)
		if (slot[i].is == SHOWN)
			slot[i].is = FREE;
	SetEvent(wake);
}

const uint32_t *movie_picture(int *wide, int *high)
{
	int number = want_number, i, best = -1, was = -1;
	uint32_t now;

	if (!wanted[0] || playing_number != number)
		return 0;
	now = GetTickCount() - clock_start;
	for (i = 0; i < SLOTS; i++)
	{
		if (slot[i].is == SHOWN)
			was = i;
		else if (slot[i].is == READY && slot[i].number == number && (int)(now - slot[i].time) >= 0 && (best < 0 || (int)(slot[i].time - slot[best].time) > 0))
			best = i;
	}
	if (best >= 0)
	{
		/* (the ones that came too late for their moment) */
		for (i = 0; i < SLOTS; i++)
			if (i != best && slot[i].is == READY && slot[i].number == number && (int)(slot[best].time - slot[i].time) > 0)
				slot[i].is = FREE;
		slot[best].is = SHOWN;
		if (was >= 0)
			slot[was].is = FREE;
		was = best;
	}
	*wide = playing_wide, *high = playing_high;
	return was < 0 ? 0 : dots[was];
}

void movie_end(void)
{
	int i;

	want_number++;
	sounding = 0;
	for (i = 0; i < 300 && (movie_busy || (sound_on && !sound_silent)); i++)
		Sleep(10);
	quit = 1;
	if (thread)
		SetEvent(wake);
	if (sound_on)
	{
		WaitForSingleObject(sound_thread, 1000);
		XAudioPause();
	}
	sound_on = 0;
}

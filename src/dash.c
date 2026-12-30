/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

DASH.C: Proteus Pharos on the Xbox (nxdk): shows everything on the drives and
starts it. pharos.c has what it looks like, library.c what there is.

Three threads: this one takes the buttons and paints, one goes over the drives,
and one gets the picture of the picked game, so neither ever holds up the list. */

#include "draw.h"
#include "emulator.h"
#include "pharos.h"
#include "proteus.h"
#include "ftp.h"
#include "pads.h"
#include "remote.h"

#include <SDL.h>
#include <SDL_image.h>
#include <hal/video.h>
#include <hal/xbox.h>
#include <lwip/netif.h>
#include <nvnetdrv.h>
#include <nxdk/mount.h>
#include <nxdk/net.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <xboxkrnl/xboxkrnl.h>

#define VERSION "0.1"
#define LIST_FILE "D:\\library.txt"
#define MARKS_FILE "D:\\marks.txt"
/* which game of which emulator was started, to be there again after it */
#define PLACE_FILE "D:\\place.txt"
#define LOG_FILE "D:\\pharos.log"
/* its there when the ftp server has to stay closed, or when pcs may write on C: */
#define NO_FTP_FILE "D:\\noftp.txt"
#define OPEN_C_FILE "D:\\openc.txt"
enum { TRIGGER = 12000, SETTLE = 90, NOTICE_TIME = 3000, REPEAT_AFTER = 350, REPEAT_EVERY = 70 };

static const struct { char letter; int partition; } drives[] =
{
	{ 'E', 1 }, { 'F', 6 }, { 'G', 7 }, { 'H', 8 }, { 'I', 9 }, { 'J', 10 }, { 'K', 11 },
	{ 'L', 12 }, { 'M', 13 }, { 'N', 14 }
};
enum { DRIVES = sizeof(drives) / sizeof(drives[0]) };

static library drives_have, emulator_has;
static library *here = &drives_have;	/* what the list shows */
static emulator inside;
/* one file for the drives, one for every emulator */
static char marks_file[32] = MARKS_FILE;
static pharos_view now = { .all = &drives_have, .shelves = SHELVES, .version = VERSION, .what = "" };
static SDL_GameController *pad;
static int leaving;
static DWORD notice_since;

/* ---------- picture */

static uint8_t *buffers[2];

static void screen_start(void)
{
	int i;

	XVideoSetMode(WIDTH, HEIGHT, 32, REFRESH_DEFAULT);
	for (i = 0; i < 2; i++)
	{
		buffers[i] = MmAllocateContiguousMemoryEx(sizeof(canvas), 0, 0x01FFFFFF, 0x1000, PAGE_READWRITE | PAGE_WRITECOMBINE);
		if (!buffers[i])
			buffers[i] = i ? buffers[0] : XVideoGetFB();
	}
}

static void show(void)
{
	static int back = 1;

	memcpy(buffers[back], canvas, sizeof(canvas));
	XVideoFlushFB();
	XVideoSetFB((uint8_t *)((uint32_t)buffers[back] & 0x7FFFFFFF));
	back ^= 1;
}

static void notice(const char *words)
{
	snprintf(now.notice, sizeof(now.notice), "%s", words);
	notice_since = GetTickCount();
}

/* ---------- the drives: the first touch of a partition of 2 TB takes 5 seconds, the
kernel goes over the whole table of it. The list is on the screen before that */

static volatile int drives_ready;
static DWORD drives_time;

static int mounter(void *unused)
{
	DWORD start = GetTickCount();
	char device[40];
	int i;

	(void)unused;
	for (i = 0; i < DRIVES; i++)
	{
		snprintf(device, sizeof(device), "\\Device\\Harddisk0\\Partition%d\\", drives[i].partition);
		if (!nxIsDriveMounted(drives[i].letter))
			nxMountDrive(drives[i].letter, device);
	}
	/* (only for the ftp server) */
	if (!nxIsDriveMounted('C'))
		nxMountDrive('C', "\\Device\\Harddisk0\\Partition2\\");
	drives_time = GetTickCount() - start;
	drives_ready = 1;
	remote_busy(0);
	return 0;
}

/* (not for the main thread: that one says so and goes on) */
static void wait_for_drives(void)
{
	while (!drives_ready)
		Sleep(20);
}

/* ---------- the network, n how the console is */

extern struct netif *g_pnetif;
enum { CABLE = 1, SMC = 0x20, CPU_HEAT = 9, BOARD_HEAT = 10 };
static char ftp_drives[DRIVES + 2];
static volatile int net_there;
static int files_came;

/* the drives come first: both at once would only make both slow */
static int watcher(void *unused)
{
	ftp_settings settings = { .port = 21, .user = "xbox", .password = "xbox", .drives = ftp_drives };
	uint64_t all, left;
	ULONG heat;
	MM_STATISTICS memory;
	int i, count, turn = 0, asked = 0, serving = 0;

	(void)unused;
	wait_for_drives();
	for (i = -1, count = 0; i < DRIVES; i++)
		if (drive_size(i < 0 ? 'C' : drives[i].letter, &left))
			ftp_drives[count++] = i < 0 ? 'C' : drives[i].letter;
	if (monitor_there())
		now.trouble = "debug mode has it";
	for (;; Sleep(500), turn++)
	{
		if (!monitor_there())
		{
			if (!(PhyGetLinkState(TRUE) & CABLE))
			{
				net_there = 0;
				now.trouble = "the cable is not in";
			}
			else if (!asked)
			{
				now.trouble = "asking the router";
				/* (when that does not answer it goes on asking by itself) */
				nxNetInit(NULL);
				asked = 1;
			}
			else if (!(net_there = g_pnetif && !ip4_addr_isany_val(*netif_ip4_addr(g_pnetif))))
				now.trouble = "the router does not answer";
			if (net_there && !serving)
			{
				settings.locked = file_exists(OPEN_C_FILE) ? "" : "C";
				serving = ftp_start(&settings);
				if (serving && file_exists(NO_FTP_FILE))
					ftp_open(0);
				remote_start(0);
			}
		}
		if (!now.room || turn % 4)
			continue;
		/* (the 1.6 has no other way to ask than this chip, n the older ones have it too) */
		if (HalReadSMBusValue(SMC, CPU_HEAT, FALSE, &heat) >= 0)
			now.cpu = heat & 0xFF;
		if (HalReadSMBusValue(SMC, BOARD_HEAT, FALSE, &heat) >= 0)
			now.board = heat & 0xFF;
		memset(&memory, 0, sizeof(memory));
		memory.Length = sizeof(memory);
		MmQueryStatistics(&memory);
		now.memory = memory.AvailablePages / 256;
		for (i = count = 0; ftp_drives[i] && count < (int)(sizeof(now.drive) / sizeof(now.drive[0])); i++)
			if ((all = drive_size(ftp_drives[i], &left)))
			{
				now.drive[count].letter = ftp_drives[i];
				now.drive[count].free = left >> 20;
				now.drive[count++].all = all >> 20;
			}
		now.drives = count;
	}
}

static void network_now(void)
{
	ftp_state state;

	if (net_there)
		snprintf(now.address, sizeof(now.address), "%s", ip4addr_ntoa(netif_ip4_addr(g_pnetif)));
	else
		now.address[0] = 0;
	ftp_get(&state);
	now.ftp = net_there && state.running;
	now.ftp_people = state.people;
	now.ftp_busy = state.sending + state.getting;
	now.ftp_speed = state.speed / 1024;
	strcpy(now.ftp_last, state.last);
	if (state.getting)
		files_came = 1;
	else if (files_came && !state.people)
	{
		files_came = 0;
		if (!now.looking)
			notice("files came in. START n look for new things");
	}
}

/* 1 when nothing comes in, or when they press it once more anyway */
static int may_leave(void)
{
	static DWORD asked;
	ftp_state state;

	ftp_get(&state);
	if (!state.getting || (asked && GetTickCount() - asked < 5000))
		return 1;
	asked = GetTickCount();
	notice("a pc is still sending files. again to do it anyway");
	return 0;
}

/* ---------- the picture and the words of the picked one */

typedef struct { char folder[PATH_SIZE]; int wide, high, in_emulator; about it; uint32_t art[ART_WIDE * ART_HIGH]; } details;

static details shelf_card[2];		/* one is shown, the other one is filled */
static int shown_card;
static SDL_mutex *lock;
static SDL_sem *wanted_now;
static char wanted[PATH_SIZE];
static int wanted_in_emulator;
static volatile int card_ready;		/* the other one is what was wanted */

/* as big as it fits, every point the middle of what it covers. What can be seen
through (cases, discs) gets the color of the panel behind it */
static void shrink(const SDL_Surface *from, int most_wide, int most_high, uint32_t *out, int *out_wide, int *out_high)
{
	enum { BEHIND_R = INSET >> 16, BEHIND_G = INSET >> 8 & 255, BEHIND_B = INSET & 255 };
	int wide = most_wide, high = from->h * most_wide / from->w, x, y, i, j;

	if (high > most_high)
	{
		high = most_high;
		wide = from->w * most_high / from->h;
	}
	wide = wide < 1 ? 1 : wide;
	high = high < 1 ? 1 : high;
	for (y = 0; y < high; y++)
	{
		int top = y * from->h / high, bottom = (y + 1) * from->h / high;

		bottom = bottom > top ? bottom : top + 1;
		for (x = 0; x < wide; x++)
		{
			int left = x * from->w / wide, right = (x + 1) * from->w / wide;
			uint32_t r = 0, g = 0, b = 0, count;

			right = right > left ? right : left + 1;
			for (j = top; j < bottom; j++)
			{
				const uint32_t *row = (const uint32_t *)((const uint8_t *)from->pixels + j * from->pitch);

				for (i = left; i < right; i++)
				{
					uint32_t solid = row[i] >> 24, rest = 255 - solid;

					r += ((row[i] >> 16 & 255) * solid + BEHIND_R * rest) / 255;
					g += ((row[i] >> 8 & 255) * solid + BEHIND_G * rest) / 255;
					b += ((row[i] & 255) * solid + BEHIND_B * rest) / 255;
				}
			}
			count = (bottom - top) * (right - left);
			out[y * wide + x] = r / count << 16 | g / count << 8 | b / count;
		}
	}
	*out_wide = wide;
	*out_high = high;
}

static int load_picture(const char *path, int most_wide, int most_high, uint32_t *out, int *wide, int *high)
{
	SDL_Surface *raw, *flat;

	*wide = *high = 0;
	if (!file_exists(path) || !(raw = IMG_Load(path)))
		return 0;
	if (raw->w > 0 && raw->h > 0 && raw->w <= 2048 && raw->h <= 2048 && (flat = SDL_ConvertSurfaceFormat(raw, SDL_PIXELFORMAT_ARGB8888, 0)))
	{
		shrink(flat, most_wide, most_high, out, wide, high);
		SDL_FreeSurface(flat);
	}
	SDL_FreeSurface(raw);
	return *wide > 0;
}

static void load_card(details *card)
{
	/* (Boxfront.png: the ReduX emulators have those) */
	static const char *const names[] = { "default.tbn", "Boxfront.png", "icon.png", "default.jpg", "folder.jpg" };
	char path[PATH_SIZE + 20];
	unsigned i;

	card->wide = card->high = 0;
	if (card->in_emulator)
	{
		static emulator from;
		int kind;

		SDL_LockMutex(lock);
		from = inside;
		SDL_UnlockMutex(lock);
		emulator_about(&from, card->folder, &card->it);
		for (kind = 0; kind < from.kinds && !card->wide; kind++)
			if (emulator_art(&from, kind, card->folder, path, sizeof(path)))
				load_picture(path, ART_WIDE, ART_HIGH, card->art, &card->wide, &card->high);
		return;
	}
	about_load(&card->it, card->folder);
	for (i = 0; i < sizeof(names) / sizeof(names[0]) && !card->wide; i++)
	{
		snprintf(path, sizeof(path), "%s\\%s", card->folder, names[i]);
		load_picture(path, ART_WIDE, ART_HIGH, card->art, &card->wide, &card->high);
	}
}

/* ---------- the gallery: every kind of picture there is of it */

static const struct { const char *file, *caption; } kinds[] =
{
	{ "_resources\\artwork\\poster.jpg", "box" }, { "Boxfront.png", "box" }, { "default.tbn", "box" },
	{ "_resources\\artwork\\dual3d.png", "box n disc" }, { "_resources\\artwork\\opencase.png", "open case" },
	{ "_resources\\artwork\\cd.png", "disc" }, { "_resources\\artwork\\banner.png", "banner" },
	{ "_resources\\artwork\\fanart.jpg", "fan art" }, { "fanart.jpg", "fan art" },
	{ "_resources\\artwork\\synopsis.png", "back" }
};
enum { SHOTS = 16, PAGES = ART_KINDS + SHOTS + 1 };

static struct { char file[PATH_SIZE + 90]; const char *caption; } pages[PAGES];	/* no file: its words */
static uint32_t big[BIG_WIDE * BIG_HIGH];
static char big_path[PATH_SIZE + 90];
static volatile int big_wanted, big_done;
static int big_wide, big_high;

static void add_page(const char *path, const char *caption)
{
	snprintf(pages[now.pages].file, sizeof(pages[0].file), "%s", path);
	pages[now.pages++].caption = caption;
}

static void find_pages(const char *folder)
{
	char path[PATH_SIZE + 90], name[60];
	void *state = 0;
	int i;

	now.pages = now.page = 0;
	if (here == &emulator_has)
	{
		for (i = 0; i < inside.kinds; i++)
			if (emulator_art(&inside, i, folder, path, sizeof(path)))
				add_page(path, inside.kind[i]);
	}
	else
	{
		for (i = 0; i < (int)(sizeof(kinds) / sizeof(kinds[0])); i++)
		{
			snprintf(path, sizeof(path), "%s\\%s", folder, kinds[i].file);
			/* (the same kind twice is the same picture most of the time) */
			if (!(now.pages && !strcmp(pages[now.pages - 1].caption, kinds[i].caption)) && file_exists(path))
				add_page(path, kinds[i].caption);
		}
		snprintf(path, sizeof(path), "%s\\_resources\\screenshots", folder);
		for (i = 0; i < SHOTS && folder_next(&state, path, 1, name, sizeof(name)); i++)
		{
			char shot[PATH_SIZE + 90];

			if (snprintf(shot, sizeof(shot), "%s\\%s", path, name) < (int)sizeof(shot))
				add_page(shot, "screenshot");
		}
		folder_stop(&state);
	}
	if (now.it.words[0])
		add_page("", "about");
}

static void turn_page(int to)
{
	now.big_wide = now.reading = 0;
	if (!now.pages)
		return;
	now.page = (to + now.pages) % now.pages;
	now.caption = pages[now.page].caption;
	if (!pages[now.page].file[0])
	{
		now.reading = 1;
		return;
	}
	SDL_LockMutex(lock);
	snprintf(big_path, sizeof(big_path), "%s", pages[now.page].file);
	big_wanted++;
	SDL_UnlockMutex(lock);
	SDL_SemPost(wanted_now);
}

static void load_big(void)
{
	static uint32_t work[BIG_WIDE * BIG_HIGH];
	char path[sizeof(big_path)];
	int number, wide, high;

	SDL_LockMutex(lock);
	number = big_wanted;
	snprintf(path, sizeof(path), "%s", big_path);
	SDL_UnlockMutex(lock);
	load_picture(path, BIG_WIDE, BIG_HIGH, work, &wide, &high);
	SDL_LockMutex(lock);
	/* (somebody who went on already does not want this one) */
	if (number == big_wanted)
	{
		memcpy(big, work, wide * high * 4);
		big_wide = wide;
		big_high = high;
	}
	big_done = number;
	SDL_UnlockMutex(lock);
}

static int librarian(void *unused)
{
	(void)unused;
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
	wait_for_drives();
	for (;;)
	{
		details *card;

		SDL_SemWait(wanted_now);
		if (big_done != big_wanted)
		{
			load_big();
			continue;
		}
		/* (the main thread does not turn them round while card_ready is 0) */
		while (card_ready)
			Sleep(5);
		SDL_LockMutex(lock);
		card = &shelf_card[!shown_card];
		snprintf(card->folder, sizeof(card->folder), "%s", wanted);
		card->in_emulator = wanted_in_emulator;
		SDL_UnlockMutex(lock);
		load_card(card);
		card_ready = 1;
	}
	return 0;
}

static const program *picked(void)
{
	return now.row < here->shown_count ? &here->list[here->shown[now.row]] : 0;
}

/* asks for the picked one when the list stands still for a moment */
static void details_now(void)
{
	static char last[PATH_SIZE], asked[PATH_SIZE];
	static DWORD since;
	const program *one = picked();
	const details *card;

	if (card_ready)
	{
		shown_card ^= 1;
		card_ready = 0;
	}
	card = &shelf_card[shown_card];
	if (!one || now.looking)
		return;
	if (strcmp(last, one->folder))
	{
		snprintf(last, sizeof(last), "%s", one->folder);
		since = GetTickCount();
	}
	now.ready = !strcmp(card->folder, one->folder);
	now.art_wide = now.ready ? card->wide : 0;
	now.art_high = now.ready ? card->high : 0;
	now.art = card->art;
	if (now.ready)
		now.it = card->it;
	else
		memset(&now.it, 0, sizeof(now.it));
	if (!now.ready && strcmp(asked, one->folder) && GetTickCount() - since >= SETTLE)
	{
		SDL_LockMutex(lock);
		snprintf(wanted, sizeof(wanted), "%s", one->folder);
		wanted_in_emulator = here == &emulator_has;
		SDL_UnlockMutex(lock);
		snprintf(asked, sizeof(asked), "%s", one->folder);
		SDL_SemPost(wanted_now);
	}
	else if (now.ready)
		asked[0] = 0;
}

/* ---------- going over the drives */

static volatile int stop_looking, look_done;
static int looked_all;
static DWORD look_time;
/* the names of the folders are there in a moment, but to see what is in each of them
takes the drive 10 ms. So the list is there first, n this goes on behind it */
static volatile int checking, stop_checking, check_done;
static uint8_t gone[PROGRAMS];
static DWORD check_time;
static char look_where[PATH_SIZE];

static int look_progress(int percent, const char *what)
{
	(void)percent;
	if (what && strcmp(look_where, what))
		snprintf(look_where, sizeof(look_where), "%s", what);
	return stop_looking;
}

static int looker(void *unused)
{
	DWORD start;
	char drive[3] = "E:";
	int i, stopped = 0;

	(void)unused;
	if (!drives_ready)
		look_progress(-1, "waking up the drives");
	wait_for_drives();
	start = GetTickCount();
	library_begin(&drives_have);
	for (i = 0; i < DRIVES && !stopped; i++)
	{
		drive[0] = drives[i].letter;
		library_look(&drives_have, drive, 0, look_progress, &stopped);
	}
	library_finish(&drives_have);
	library_load_marks(&drives_have, MARKS_FILE);
	looked_all = !stopped;
	look_time = GetTickCount() - start;
	look_done = 1;
	return 0;
}

/* only reads the list: nobody changes the folders in it while this runs */
static int checker(void *unused)
{
	DWORD start = GetTickCount();
	int i;

	(void)unused;
	/* (all it does is wait for the drive: behind the drawing it would take twice as long) */
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
	for (i = 0; i < drives_have.count && !stop_checking; i++)
		gone[i] = !library_check(&drives_have, i);
	check_time = GetTickCount() - start;
	check_done = !stop_checking;
	checking = 0;
	return 0;
}

static void write_log(const char *words)
{
	file out = file_create(LOG_FILE);

	if (out)
	{
		file_write(out, words, strlen(words));
		file_close(out);
	}
}

static void refresh(void)
{
	library_show(here, now.shelf, now.search);
	if (now.row >= here->shown_count)
		now.row = here->shown_count ? here->shown_count - 1 : 0;
}

static void look(void)
{
	stop_checking = 1;
	while (checking)
		Sleep(1);
	check_done = 0;
	stop_looking = look_done = 0;
	look_where[0] = 0;
	now.what = look_where;
	now.looking = now.can_stop = 1;
	now.typing = 0;
	if (!SDL_CreateThread(looker, "looker", NULL))
		looker(0);
}

static void after_look(void)
{
	char words[80];

	look_done = 0;
	now.looking = now.can_stop = 0;
	snprintf(words, sizeof(words), "%d folders, %d ms, full %d\n", here->count, (int)look_time, here->full);
	write_log(words);
	refresh();
	memset(gone, 0, sizeof(gone));
	stop_checking = 0;
	checking = 1;
	if (!SDL_CreateThread(checker, "checker", NULL))
		checker(0);
}

/* ---------- starting one */

static void black(void)
{
	memset(canvas, 0, sizeof(canvas));
	show();
	show();
}

static int device_path(const char *path, char *device, int size)
{
	int i;

	if (path[0] == 'C')
		return snprintf(device, size, "\\Device\\Harddisk0\\Partition2%s", path + 2) < size;
	for (i = 0; i < DRIVES - 1 && drives[i].letter != path[0]; i++)
		;
	return snprintf(device, size, "\\Device\\Harddisk0\\Partition%d%s", drives[i].partition, path + 2) < size;
}

/* the emulators only listen when the title id is their own, so nxdk's XLaunchXBEEx does not do */
static uint32_t title_id(const char *xbe)
{
	uint32_t base, certificate, id = 0;
	file from = file_open(xbe);

	if (!from)
		return 0;
	if (!file_seek(from, 0x104) || !file_read(from, &base, 4) || !file_seek(from, 0x118) || !file_read(from, &certificate, 4)
		|| !file_seek(from, certificate - base + 8) || !file_read(from, &id, 4))
		id = 0;
	file_close(from);
	return id;
}

static void launch_with(const char *xbe, const uint8_t data[LAUNCH_SIZE])
{
	char device[PATH_SIZE + 60], *slash;
	uint32_t id = title_id(xbe);
	PLAUNCH_DATA_PAGE page;

	if (!device_path(xbe, device, sizeof(device)) || strlen(device) >= sizeof(page->Header.szLaunchPath))
		return;
	if (!LaunchDataPage)
		LaunchDataPage = MmAllocateContiguousMemory(0x1000);
	if (!(page = LaunchDataPage))
		return;
	black();
	MmPersistContiguousMemory(page, 0x1000, TRUE);
	memset(page, 0, 0x1000);
	page->Header.dwLaunchDataType = LDT_TITLE;
	page->Header.dwTitleId = id;
	slash = strrchr(device, '\\');
	*slash = ';';
	strcpy(page->Header.szLaunchPath, device);
	memcpy(page->LaunchData, data, LAUNCH_SIZE);
	HalReturnToFirmware(HalQuickRebootRoutine);
}

/* (one that is not whole would only leave a black screen) */
static int is_xbe(const char *path)
{
	char begin[4];
	file from = file_open(path);
	int good = from && file_read(from, begin, 4) && !memcmp(begin, "XBEH", 4);

	if (from)
		file_close(from);
	return good;
}

/* before: what is to be done when it really can be started */
static void start_folder(const char *folder, void (*before)(void))
{
	char path[PATH_SIZE + 20], device[PATH_SIZE + 60];

	snprintf(path, sizeof(path), "%s\\default.xbe", folder);
	if (!file_exists(path))
	{
		notice("its gone. START n look for new things");
		return;
	}
	if (!is_xbe(path))
	{
		notice("its default.xbe is broken");
		return;
	}
	if (device_path(path, device, sizeof(device)))
	{
		before();
		black();
		XLaunchXBE(device);
	}
	/* (only when it could not) */
	notice("the xbox did not want to start that one");
}

/* ---------- into an emulator and out again */

static emulator opening;
static volatile int open_done;
static int open_good;
static char open_folder[PATH_SIZE], back_to[PATH_SIZE];
static struct { int shelf, row; char search[SEARCH_SIZE]; } outside;

static int opener(void *unused)
{
	DWORD time = GetTickCount();

	(void)unused;
	if (!drives_ready)
		look_progress(-1, "waking up the drives");
	wait_for_drives();
	open_good = emulator_open(&opening, &emulator_has, open_folder, look_progress);
	look_time = GetTickCount() - time;
	open_done = 1;
	return 0;
}

/* game: the one to stand on then, "" for the first */
static void open_emulator(const program *one, const char *game)
{
	snprintf(open_folder, sizeof(open_folder), "%s", one->folder);
	snprintf(back_to, sizeof(back_to), "%s", game);
	stop_looking = open_done = 0;
	look_where[0] = 0;
	now.inside = one->name;
	now.what = look_where;
	now.looking = now.can_stop = 1;
	if (!SDL_CreateThread(opener, "opener", NULL))
		opener(0);
}

static program *drive_program(const char *folder)
{
	int i;

	for (i = 0; i < drives_have.count; i++)
		if (!strcmp(drives_have.list[i].folder, folder))
			return &drives_have.list[i];
	return 0;
}

static void mark_emulator(void)
{
	program *one = drive_program(open_folder);

	if (!one)
		return;
	library_played(&drives_have, one - drives_have.list);
	library_save_marks(&drives_have, MARKS_FILE);
}

static void after_open(void)
{
	char words[PATH_SIZE + 90];
	const char *c;
	uint32_t number = 2166136261u;
	int i;

	open_done = 0;
	now.looking = now.can_stop = 0;
	snprintf(words, sizeof(words), "%s: %d games, %d ms, direct %d, %d kinds of art\n", open_folder, emulator_has.count, (int)look_time, opening.direct, opening.kinds);
	write_log(words);
	if (stop_looking)
	{
		now.inside = 0;
		return;
	}
	/* one that has to be asked itself what to play */
	if (!open_good || !opening.direct)
	{
		now.inside = 0;
		if (back_to[0])
			return;
		start_folder(open_folder, mark_emulator);
		return;
	}
	SDL_LockMutex(lock);
	inside = opening;
	SDL_UnlockMutex(lock);
	for (c = open_folder; *c; c++)
		number = (number ^ (uint8_t)*c) * 16777619u;
	snprintf(marks_file, sizeof(marks_file), "D:\\marks-%08x.txt", (unsigned)number);
	library_load_marks(&emulator_has, marks_file);
	outside.shelf = now.shelf;
	outside.row = now.row;
	strcpy(outside.search, now.search);
	now.all = here = &emulator_has;
	now.shelves = SHELF_KIND;
	now.shelf = SHELF_ALL;
	now.search[0] = 0;
	now.row = 0;
	refresh();
	for (i = 0; back_to[0] && i < here->shown_count; i++)
		if (!strcmp(here->list[here->shown[i]].folder, back_to))
			now.row = i;
}

static void leave_emulator(void)
{
	now.inside = 0;
	now.all = here = &drives_have;
	now.shelves = SHELVES;
	strcpy(marks_file, MARKS_FILE);
	now.shelf = outside.shelf;
	now.row = outside.row;
	strcpy(now.search, outside.search);
	refresh();
}

static void play(const program *game)
{
	static uint8_t data[LAUNCH_SIZE];
	char xbe[PATH_SIZE + 20], me[PATH_SIZE + 60];
	file out;

	snprintf(xbe, sizeof(xbe), "%s\\default.xbe", inside.folder);
	snprintf(me, sizeof(me), "%.*s", (int)XeImageFileName->Length, XeImageFileName->Buffer);
	if (!file_exists(game->folder) || !file_exists(xbe))
	{
		notice("its gone. B n then A looks again");
		return;
	}
	if (!emulator_launch(&inside, game->folder, me, data))
	{
		notice("that name is too long for the emulator");
		return;
	}
	library_played(here, game - here->list);
	library_save_marks(here, marks_file);
	mark_emulator();
	if ((out = file_create(PLACE_FILE)))
	{
		file_write(out, inside.folder, strlen(inside.folder));
		file_write(out, "\n", 1);
		file_write(out, game->folder, strlen(game->folder));
		file_write(out, "\n", 1);
		file_close(out);
	}
	launch_with(xbe, data);
	notice("the xbox did not want to start that one");
}

/* after a game in an emulator: there again. Only when a program sent us here,
not when the Xbox was off in between */
static void back_to_place(int sent)
{
	char words[PATH_SIZE * 2 + 4] = "", *game, *end;
	file from = file_exists(PLACE_FILE) ? file_open(PLACE_FILE) : 0;
	uint32_t size;
	program *one;

	if (!from)
		return;
	size = file_size(from);
	if (size < sizeof(words) && !file_read(from, words, size))
		words[0] = 0;
	file_close(from);
	file_delete(PLACE_FILE);
	if (!sent || now.looking || !(game = strchr(words, '\n')) || !(end = strchr(game + 1, '\n')))
		return;
	*game++ = *end = 0;
	if ((one = drive_program(words)))
		open_emulator(one, game);
}

/* takes out what cannot be started, n stays on the one that was picked. That can be
while an emulator is open: then it is about the shelf behind it */
static void after_check(void)
{
	int in_front = here == &drives_have, shelf = in_front ? now.shelf : outside.shelf, i, dropped;
	int *row = in_front ? &now.row : &outside.row;
	const char *search = in_front ? now.search : outside.search, *stay = "";
	char words[160];

	check_done = 0;
	if (*row < drives_have.shown_count)
	{
		stay = drives_have.list[drives_have.shown[*row]].folder;
		/* (its pictures are on the screen, n it is not a program) */
		if (in_front && gone[drives_have.shown[*row]])
			now.gallery = 0;
	}
	dropped = library_drop(&drives_have, gone);
	/* (one that was stopped is not the whole list: next time it looks again) */
	if (looked_all && drives_have.count)
		library_save(&drives_have, LIST_FILE);
	library_show(&drives_have, shelf, search);
	for (i = 0; i < drives_have.shown_count && strcmp(drives_have.list[drives_have.shown[i]].folder, stay); i++)
		;
	if (i < drives_have.shown_count)
		*row = i;
	else if (*row >= drives_have.shown_count)
		*row = drives_have.shown_count ? drives_have.shown_count - 1 : 0;
	if (in_front && !now.notice[0])
	{
		snprintf(words, sizeof(words), "%d found%s", drives_have.count, drives_have.full ? ", n there is no room for more" : "");
		notice(words);
	}
	snprintf(words, sizeof(words), "%d programs, list %d ms, check %d ms, %d gone, full %d, pads %d ms, drives %d ms\n", drives_have.count, (int)look_time, (int)check_time, dropped, drives_have.full, pads_time, (int)drives_time);
	write_log(words);
}

static void mark_picked(void)
{
	library_played(here, picked() - here->list);
	library_save_marks(here, marks_file);
}

static void start(void)
{
	const program *one = picked();

	if (!one || !may_leave())
		return;
	if (here == &emulator_has)
		play(one);
	else if (one->kind == KIND_EMULATOR)
		open_emulator(one, "");
	else
	{
		start_folder(one->folder, mark_picked);
	}
}

/* ---------- buttons */

static void type(int key)
{
	int length = strlen(now.search);

	if (pharos_key(key) == '\b')
	{
		if (length)
			now.search[length - 1] = 0;
	}
	else if (length < SEARCH_SIZE - 1)
	{
		now.search[length] = pharos_key(key);
		now.search[length + 1] = 0;
	}
	now.row = 0;
	refresh();
}

static void move(int rows)
{
	if (here->shown_count)
		now.row = (now.row + rows + here->shown_count) % here->shown_count;
}

static void press_gallery(int button)
{
	program *one = &here->list[here->shown[now.row]];

	switch (button)
	{
	case SDL_CONTROLLER_BUTTON_DPAD_LEFT: turn_page(now.page - 1); break;
	case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: turn_page(now.page + 1); break;
	case SDL_CONTROLLER_BUTTON_A: now.gallery = 0; start(); break;
	case SDL_CONTROLLER_BUTTON_X:
		one->favourite ^= 1;
		library_save_marks(here, marks_file);
		break;
	case SDL_CONTROLLER_BUTTON_Y:
	case SDL_CONTROLLER_BUTTON_B: now.gallery = 0; break;
	}
}

/* a file that says yes by being there. 0: could not */
static int set_file(const char *path, int there)
{
	file out;

	if (!there)
		return DeleteFileA(path) || !file_exists(path);
	if (!(out = file_create(path)))
		return 0;
	file_close(out);
	return 1;
}

static void open_room(void)
{
	now.room = 1;
	now.room_row = 0;
	now.room_state[ROOM_FTP] = file_exists(NO_FTP_FILE) ? "off" : "on";
	now.room_state[ROOM_LOCK] = file_exists(OPEN_C_FILE) ? "open" : "locked";
}

static void press_room(int button)
{
	int on;

	switch (button)
	{
	case SDL_CONTROLLER_BUTTON_DPAD_UP: now.room_row = (now.room_row + ROOM_ROWS - 1) % ROOM_ROWS; return;
	case SDL_CONTROLLER_BUTTON_DPAD_DOWN: now.room_row = (now.room_row + 1) % ROOM_ROWS; return;
	case SDL_CONTROLLER_BUTTON_B:
	case SDL_CONTROLLER_BUTTON_START: now.room = 0; return;
	case SDL_CONTROLLER_BUTTON_A: break;
	default: return;
	}
	/* (never while the drives wake up, that can end in error 21) */
	if (now.room_row >= ROOM_RESTART && !drives_ready)
	{
		notice("one sec, the drives r still waking up");
		return;
	}
	if (now.room_row >= ROOM_RESTART && !may_leave())
		return;
	switch (now.room_row)
	{
	case ROOM_SCAN:
		now.room = 0;
		look();
		break;
	case ROOM_FTP:
		on = now.room_state[ROOM_FTP][1] == 'f';
		if (!set_file(NO_FTP_FILE, !on))
			notice("could not write that down, is this a disc?");
		ftp_open(on);
		now.room_state[ROOM_FTP] = on ? "on" : "off";
		break;
	case ROOM_LOCK:
		on = now.room_state[ROOM_LOCK][0] == 'l';
		if (!set_file(OPEN_C_FILE, on))
			notice("could not write that down, is this a disc?");
		ftp_lock(on ? "" : "C");
		now.room_state[ROOM_LOCK] = on ? "open" : "locked";
		break;
	case ROOM_RESTART:
		black();
		HalReturnToFirmware(HalRebootRoutine);
		break;
	case ROOM_OFF:
		black();
		HalInitiateShutdown();
		for (;;)
			Sleep(1000);
	}
}

/* what somebody asked for by ftp */
static void take_wish(void)
{
	char path[PATH_SIZE + 20], device[PATH_SIZE + 60];
	int what;

	if (!drives_ready || !(what = ftp_wish(path, sizeof(path))))
		return;
	/* (the answer goes out first) */
	Sleep(300);
	if (what == FTP_START && (!is_xbe(path) || !device_path(path, device, sizeof(device))))
		return;
	black();
	if (what == FTP_START)
		XLaunchXBE(device);
	else if (what == FTP_RESTART)
		HalReturnToFirmware(HalRebootRoutine);
	else
		HalInitiateShutdown();
}

static void press(int button)
{
	program *one;
	int keys = KEYS_WIDE * KEYS_HIGH;

	if (now.looking)
	{
		if (button == SDL_CONTROLLER_BUTTON_B)
			stop_looking = 1;
		return;
	}
	now.notice[0] = 0;
	if (now.gallery)
	{
		press_gallery(button);
		return;
	}
	if (now.room)
	{
		press_room(button);
		return;
	}
	if (now.typing)
	{
		switch (button)
		{
		case SDL_CONTROLLER_BUTTON_DPAD_UP: now.key = (now.key + keys - KEYS_WIDE) % keys; break;
		case SDL_CONTROLLER_BUTTON_DPAD_DOWN: now.key = (now.key + KEYS_WIDE) % keys; break;
		case SDL_CONTROLLER_BUTTON_DPAD_LEFT: now.key = (now.key + keys - 1) % keys; break;
		case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: now.key = (now.key + 1) % keys; break;
		case SDL_CONTROLLER_BUTTON_A: type(now.key); break;
		case SDL_CONTROLLER_BUTTON_X: type(keys - 1); break;
		case SDL_CONTROLLER_BUTTON_B:
		case SDL_CONTROLLER_BUTTON_START:
		case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: now.typing = 0; break;
		}
		return;
	}
	if (!drives_ready && (button == SDL_CONTROLLER_BUTTON_A || button == SDL_CONTROLLER_BUTTON_Y))
	{
		notice("one sec, the drives r still waking up");
		return;
	}
	switch (button)
	{
	case SDL_CONTROLLER_BUTTON_DPAD_UP: move(-1); break;
	case SDL_CONTROLLER_BUTTON_DPAD_DOWN: move(1); break;
	case SDL_CONTROLLER_BUTTON_DPAD_LEFT:
	case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:
		now.shelf = (now.shelf + (button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT ? 1 : now.shelves - 1)) % now.shelves;
		now.row = 0;
		refresh();
		break;
	case SDL_CONTROLLER_BUTTON_A: start(); break;
	case SDL_CONTROLLER_BUTTON_Y:
		if (picked())
		{
			find_pages(picked()->folder);
			now.gallery = 1;
			turn_page(0);
		}
		break;
	case SDL_CONTROLLER_BUTTON_X:
		if ((one = (program *)picked()))
		{
			one->favourite ^= 1;
			if (!library_save_marks(here, marks_file))
				notice("could not write that down, is this a disc?");
			if (now.shelf == SHELF_FAVOURITES)
				refresh();
		}
		break;
	case SDL_CONTROLLER_BUTTON_B:
		if (now.search[0])
		{
			now.search[0] = 0;
			now.row = 0;
			refresh();
		}
		else if (now.inside)
			leave_emulator();
		break;
	/* (SDL's names for the black and the white one) */
	case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: now.typing = 1; break;
	case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: now.row = library_letter(here, now.row, 1); break;
	case SDL_CONTROLLER_BUTTON_START:
		if (now.inside)
		{
			if (may_leave())
				start_folder(inside.folder, mark_emulator);
		}
		else
			open_room();
		break;
	case SDL_CONTROLLER_BUTTON_BACK:
		leaving = may_leave();
		if (!drives_ready)
			notice("one sec, the drives r still waking up");
		break;
	}
}

static void take_buttons(void)
{
	static int held = -1;
	static DWORD next;
	SDL_Event event;
	int button;

	while ((button = remote_button()) >= 0)
		press(button);
	while (pads_ready() && SDL_PollEvent(&event))
	{
		if (event.type == SDL_CONTROLLERDEVICEADDED && !pad)
			pad = SDL_GameControllerOpen(event.cdevice.which);
		else if (event.type == SDL_CONTROLLERDEVICEREMOVED && pad)
		{
			SDL_GameControllerClose(pad);
			pad = NULL;
			held = -1;
		}
		else if (event.type == SDL_CONTROLLERBUTTONUP && event.cbutton.button == held)
			held = -1;
		else if (event.type == SDL_CONTROLLERBUTTONDOWN)
		{
			press(event.cbutton.button);
			held = event.cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_UP || event.cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_DOWN
				? event.cbutton.button : -1;
			next = GetTickCount() + REPEAT_AFTER;
		}
	}
	if (held >= 0 && (int)(GetTickCount() - next) >= 0)
	{
		next = GetTickCount() + REPEAT_EVERY;
		press(held);
	}
}

/* L and R: faster and faster while they are held. It stops at the ends */
static void scroll(void)
{
	static DWORD since, last;
	static int way;
	int left = pad && SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > TRIGGER;
	int right = pad && SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > TRIGGER;
	DWORD time = GetTickCount();
	int step;

	if (now.looking || now.gallery || now.room || !here->shown_count || left == right)
	{
		way = 0;
		return;
	}
	if (way != right - left)
	{
		way = right - left;
		since = time;
	}
	else if (time - last < 50)
		return;
	last = time;
	step = time - since < 700 ? 1 : time - since < 1800 ? 4 : 12;
	now.row += way * step;
	now.row = now.row < 0 ? 0 : now.row >= here->shown_count ? here->shown_count - 1 : now.row;
}

/* the kernel needs all the time it can get for the drives: the screen is only drawn
again for a button, or 10 times a second */
static void leave_time(void)
{
	int i;

	for (i = 0; i < 6 && !drives_ready; i++)
	{
		if (pads_ready())
			SDL_PumpEvents();
		if (SDL_HasEvent(SDL_CONTROLLERBUTTONDOWN))
			return;
		Sleep(15);
	}
}

int main(void)
{
	const unsigned char *sent_data;
	unsigned long sent = LDT_FROM_DASHBOARD;

	XGetLaunchInfo(&sent, &sent_data);
	screen_start();
	pads_start();
	remote_busy(1);
	SDL_CreateThread(mounter, "mounter", NULL);
	IMG_Init(IMG_INIT_JPG | IMG_INIT_PNG);
	lock = SDL_CreateMutex();
	wanted_now = SDL_CreateSemaphore(0);
	SDL_CreateThread(watcher, "watcher", NULL);
	SDL_CreateThread(librarian, "librarian", NULL);
	if (library_load(here, LIST_FILE))
		library_load_marks(here, MARKS_FILE);
	else
		look();
	/* where people were the last time, or else the games */
	now.shelf = SHELF_RECENT;
	if (!now.looking)
		refresh();
	if (now.looking || !here->shown_count)
	{
		now.shelf = SHELF_KIND + KIND_GAME;
		if (!now.looking)
			refresh();
	}
	back_to_place(sent == LDT_TITLE);
	/* (a restart while the drives wake up ends in error 21, seen on a real one) */
	while (!leaving || !drives_ready)
	{
		take_buttons();
		scroll();
		network_now();
		/* (files that move get all the time they want, the screen takes what is left) */
		SetThreadPriority(GetCurrentThread(), now.ftp_busy ? THREAD_PRIORITY_BELOW_NORMAL : THREAD_PRIORITY_NORMAL);
		take_wish();
		if (now.looking)
			now.found = now.inside ? emulator_has.count : drives_have.count;
		if (look_done)
			after_look();
		if (open_done)
			after_open();
		if (check_done)
			after_check();
		if (now.notice[0] && GetTickCount() - notice_since > NOTICE_TIME)
			now.notice[0] = 0;
		details_now();
		/* (nothing writes in big while it shows: a new one is only wanted after big_wide is 0) */
		if (now.gallery && now.pages && !now.reading && !now.big_wide && big_done == big_wanted)
			now.big = big, now.big_wide = big_wide, now.big_high = big_high;
		pharos_draw(&now, GetTickCount());
		show();
		remote_painted();
		XVideoWaitForVBlank();
		leave_time();
	}
	XReboot();
	return 0;
}
